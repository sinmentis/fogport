#include "World/LDCampDirector.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Core/LDLog.h"
#include "World/LDCampMember.h"
#include "World/LDCampDecision.h"
#include "World/LDFieldPacing.h"
#include "World/LDSpawnPlacement.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDMatchProviders.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Misc/ScopeExit.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Navigation/LDPathSteering.h"
#include "Navigation/LDBodyUnstuck.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Components/CapsuleComponent.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDVisionDirector.h"

namespace
{
    // Path-following bookkeeping for camp bodies; engineering tolerances, not gameplay values.
    constexpr double CampGoalToleranceCm = LDPathSteering::WaypointToleranceCm;
    constexpr double CampReplanShiftCm = 50.;
    constexpr double CampStallSeconds = 2.;
    // A refused Boss walk is planned again no sooner than this.
    constexpr double BossPathRetrySeconds = .5;

    bool CampPositiveCm(const FLDDemoRational& Value, double& Out)
    {
        Out = Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0;
        return FMath::IsFinite(Out) && Out > 0;
    }

    bool IsCampWorldFault(ELDWorldQueryFailure Failure)
    {
        return Failure == ELDWorldQueryFailure::MissingWorld || Failure == ELDWorldQueryFailure::StaleWorld
            || Failure == ELDWorldQueryFailure::InvalidCapsule || Failure == ELDWorldQueryFailure::InvalidSurface
            || Failure == ELDWorldQueryFailure::InvalidPosition;
    }

    FLDMatchProviderHooks MakeCampProvider()
    {
        FLDMatchProviderHooks Hooks;
        Hooks.Prepare = [](ALDGameMode& Mode, const FLDMatchStartContext& Start, FString& Error)
        {
            if (Mode.Camps)
            {
                Error = TEXT("The previous match's camp director was not reset.");
                return false;
            }
            FActorSpawnParameters Spawn;
            Spawn.Owner = &Mode;
            ALDCampDirector* Director = Mode.GetWorld()->SpawnActor<ALDCampDirector>(Spawn);
            if (!Director)
            {
                Error = TEXT("The camp director could not be created.");
                return false;
            }
            Mode.Camps = Director;
            // #198: camp refresh, growth and the Boss count field progress T, which starts at 0.
            return Director->BeginMatch(Start.Match, 0, Error);
        };
        Hooks.MatchReset = [](ALDGameMode& Mode, const FLDMatchReset&, FString& Error)
        {
            if (ALDCampDirector* Director = Mode.Camps.Get())
            {
                Director->EndMatch();
                Director->Destroy();
            }
            Mode.Camps = nullptr;
            Error.Reset();
            return true;
        };
        return Hooks;
    }

    const LDMatchProviders::FRegistrar CampProviderRegistration(ELDMatchProvider::Camps, &MakeCampProvider);
}

ALDCampDirector::ALDCampDirector()
{
    SpeciesRandom.GenerateNewSeed();
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
}

void ALDCampDirector::EndPlay(const EEndPlayReason::Type Reason)
{
    EndMatch();
    Super::EndPlay(Reason);
}

ALDGameMode* ALDCampDirector::AuthorityMode() const
{
    auto* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
    return Mode && HasAuthority() && Mode->Camps == this ? Mode : nullptr;
}

#if WITH_DEV_AUTOMATION_TESTS
bool ALDCampDirector::DevRefreshCleared(const FLDGameplayWritePermit& Permit, int32& OutWaiting, FString& Error)
{
    OutWaiting = 0;
    if (!CheckPermit(Permit, ELDCommitPhase::Transactions, Error)) { return false; }
    OutWaiting = State.DevRefreshNow(AuthorityMode()->GetFieldNowMs());
    return true;
}
#endif

int64 ALDCampDirector::NextRefreshDueMs() const
{
    const ALDGameMode* Mode = AuthorityMode();
    if (!Mode || !Mode->IsFieldRunning() || bFinalCleared) { return MAX_int64; }
    const int64 DueT = FMath::Min(State.NextRespawnDueMs(), Boss.NextDueMs());
    return DueT == MAX_int64 ? MAX_int64 : Mode->FieldDueAuthorityMs(DueT);
}

bool ALDCampDirector::FreezeForRest(bool bTraining, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    // #198 outer §5: the rest that reaches the Boss's leave instant (R3 at T=540) ends its stay before anything freezes.
    if (!LeaveBossIfDue(Permit, Error)) { return false; }
    // The field's aggro never carries into the rest.
    Boss.Music = {};
    State.ForgetTargetsForRest(Mode->GetAuthorityNowSeconds());
    Returns.Reset();
    RestTrainees.Reset();
    PendingTrainees.Reset();
    RestEntry.End();
    RestEntryRetryFrame = MAX_uint64;
    FieldExit.End();
    bRestTraining = bTraining;
    int32 Frozen = 0;
    // Every registered world body of this director freezes first: no field member acts in the rest, and in a mid rest the
    // training groups only start once all of them stand (P3-F, AdvanceRestEntry).
    for (const auto& Pair : Bodies)
    {
        FLDCombatBodyRef Ref;
        const ALDCampMemberCharacter* Body = Pair.Value.Get();
        if (!Body || !Mode->ReadBodyRef(*Body, Ref)) { continue; }
        StopMotion(Pair.Key);
        if (!Mode->Combat->SetBodySuspended(Ref, true, Permit, Error)) { return false; }
        ++Frozen;
    }
    bRestFrozen = true;
    if (bTraining)
    {
        // Phase 2D: the training camps are the coming segment's active camps, as the public plan already shows them.
        ApplyCampPlan(Mode->GetTimeline().GetRestIndex());
        // P3-F: each camp retires its field members and stands its training group up suspended, in roster order, from the
        // next frame on within the per-frame budget; this boundary already moved every contender.
        RestEntry.Begin(State.NumCamps(), TransitionFrame());
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_WORLD_FROZEN bodies=%d training_camps=%d field_t_ms=%lld"), Frozen,
        bTraining ? State.NumCamps() : 0, Mode->GetFieldNowMs());
    Error.Reset();
    return true;
}

uint64 ALDCampDirector::TransitionFrame() const
{
    return GFrameCounter + DevTransitionFrameOffset;
}

bool ALDCampDirector::AdvanceRestEntry(const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    const uint64 Frame = TransitionFrame();
    while (RestEntry.MayRun(Frame))
    {
        const double SliceStarted = FPlatformTime::Seconds();
        const int32 Camp = RestEntry.NextUnit();
        // The old field members leave without a death or reward; their aggro and hostile sources go with them.
        if (!RetireCampForReset(Camp, Permit, Error)) { return false; }
        if (!State.IsDormant(Camp))
        {
            bool bBlocked = false;
            // Suspended: a blocked group stays pending and holds the barrier below until it stands.
            if (!StandResetGroup(Camp, Permit, bBlocked, Error)) { return false; }
            if (!bBlocked) { HoldTrainees(Camp); }
        }
        RestEntry.Ran(Frame, FPlatformTime::Seconds() - SliceStarted);
    }
    if (!RestEntry.MayRelease(Frame))
    {
        Error.Reset();
        return true;
    }
    // P4 A5: the barrier opens only once every training group stands. A group blocked at its slice retries here, at most
    // once per frame, while every other group stays frozen behind the barrier; its retired field members already left
    // without a death, reward or aggro.
    int32 Blocked = 0;
    // Phase 4R: past the hold's bound every retry stands on the deterministic fallback search (FindGround's bFallback), so
    // the blocked groups stand before the barrier opens.
    const bool bHoldExpired = RestEntry.HoldExpired(Frame);
    int32 Fallback = 0;
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        if (State.IsDormant(Camp) || !State.FindCamp(Camp)->bRespawnPending) { continue; }
        bool bBlocked = Frame == RestEntryRetryFrame;
        if (!bBlocked)
        {
            if (!StandResetGroup(Camp, Permit, bBlocked, Error, false, bHoldExpired)) { return false; }
            if (!bBlocked) { HoldTrainees(Camp); Fallback += bHoldExpired ? 1 : 0; }
        }
        if (bBlocked) { ++Blocked; }
    }
    RestEntryRetryFrame = Frame;
    // Only an engineering safety valve (twice the bound, with the fallback's last body-sharing stage on legal ground failing
    // every frame) ever releases the standing groups without a blocked one; it then trains from its own later stand.
    const bool bValve = Blocked > 0 && RestEntry.HeldFrames(Frame) >= 2 * FLDCampTransitionSlices::MaxBarrierHoldFrames;
    if (Blocked > 0 && !bValve)
    {
        Error.Reset();
        return true;
    }
    if (bHoldExpired)
    {
        if (Blocked > 0)
        {
            UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_TRANSITION_HOLD_EXPIRED kind=rest_entry fallback=%d blocked=%d held_frames=%d"),
                Fallback, Blocked, RestEntry.HeldFrames(Frame));
        }
        else
        {
            UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_TRANSITION_HOLD_EXPIRED kind=rest_entry fallback=%d blocked=0 held_frames=%d"),
                Fallback, RestEntry.HeldFrames(Frame));
        }
    }
    // The barrier: every training group joins the rest group in the same step.
    int32 Training = 0;
    for (const FLDCombatBodyRef& Trainee : PendingTrainees)
    {
        if (!State.FindLiving(Trainee)) { continue; }
        if (!Mode->Combat->SetRestIsolation(Trainee, true, Permit, Error)
            || !Mode->Combat->SetBodySuspended(Trainee, false, Permit, Error)) { return false; }
        RestTrainees.Add(Trainee.Victim.EntityId);
        ++Training;
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_TRANSITION kind=rest_entry camps=%d training=%d frames=%d field_t_ms=%lld held_frames=%d blocked=%d"),
        RestEntry.NumUnits(), Training, RestEntry.FramesUsed(), Mode->GetFieldNowMs(), RestEntry.HeldFrames(Frame), Blocked);
    PendingTrainees.Reset();
    RestEntry.End();
    RestEntryRetryFrame = MAX_uint64;
    Error.Reset();
    return true;
}

void ALDCampDirector::HoldTrainees(int32 Camp)
{
    for (const FLDCampMemberState& Member : State.FindCamp(Camp)->Members)
    {
        if (Member.bAlive) { PendingTrainees.Add(Member.Body); }
    }
}

bool ALDCampDirector::ResetForFieldSegment(uint8 SegmentIndex, const FLDGameplayWritePermit& Permit,
    bool& bReady, FString& Error)
{
    bReady = false;
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    if (SegmentIndex == 0)
    {
        if (!SpawnInitialBatch(MAX_int32, Permit, Error)) { return false; }
        bReady = !HasPendingInitialCamps();
        return true;
    }
    if (PreparedFieldSegment != SegmentIndex)
    {
        // A rest entry still standing its training groups gives way: the exit retires every camp anyway.
        RestEntry.End();
        PendingTrainees.Reset();
        CampAffixes.Reset();
        BlockedRefresh.Reset();
        // P3-F: nothing of the rest acts again. Training bodies remain in place until field entry, frozen from its first
        // step; then all retire before the new groups stand, sliced by the per-frame budget while the entry holds.
        for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
        {
            for (const FLDCampMemberState& Member : State.FindCamp(Camp)->Members)
            {
                if (!Member.bAlive) { continue; }
                StopMotion(Member.EntityId);
                if (!AuthorityMode()->Combat->SetBodySuspended(Member.Body, true, Permit, Error)) { return false; }
            }
        }
        RestTrainees.Reset();
        PreparedFieldSegment = SegmentIndex;
        bFieldExitReady = false;
        FieldExit.Begin(2 * State.NumCamps(), TransitionFrame());
        if (State.NumCamps() == 0) { ApplyCampPlan(SegmentIndex); }
    }
    const uint64 Frame = TransitionFrame();
    while (FieldExit.MayRun(Frame))
    {
        const double SliceStarted = FPlatformTime::Seconds();
        const int32 Unit = FieldExit.NextUnit();
        if (Unit < State.NumCamps())
        {
            if (!RetireCampForReset(Unit, Permit, Error)) { return false; }
        }
        else
        {
            // Phase 2D: only the segment's active camps stand up again; the dormant ones stay empty and unlisted.
            if (Unit == State.NumCamps()) { ApplyCampPlan(SegmentIndex); }
            const int32 Camp = Unit - State.NumCamps();
            if (State.FindCamp(Camp)->bRespawnPending && !State.IsDormant(Camp))
            {
                bool bBlocked = false;
                // A blocked group stays pending; the retries below run once every slice did.
                if (!StandResetGroup(Camp, Permit, bBlocked, Error)) { return false; }
            }
        }
        FieldExit.Ran(Frame, FPlatformTime::Seconds() - SliceStarted);
    }
    // The contenders' joint field placement never shares a frame with the camp slices.
    if (!FieldExit.MayRelease(Frame))
    {
        Error.Reset();
        return true;
    }
    bReady = true;
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        if (!State.FindCamp(Camp)->bRespawnPending || State.IsDormant(Camp)) { continue; }
        bool bBlocked = false;
        if (!StandResetGroup(Camp, Permit, bBlocked, Error)) { return false; }
        if (bBlocked) { bReady = false; }
    }
    if (bReady && !bFieldExitReady)
    {
        bFieldExitReady = true;
        UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_TRANSITION kind=rest_exit segment=%u units=%d frames=%d bodies=%d"),
            uint32(SegmentIndex), FieldExit.NumUnits(), FieldExit.FramesUsed(), Bodies.Num());
    }
    Error.Reset();
    return true;
}

void ALDCampDirector::ApplyCampPlan(uint8 Segment)
{
    const ALDGameMode* Mode = AuthorityMode();
    const TArray<FName>* Active = Mode && !bTestField ? Mode->ActiveCampsOf(Segment) : nullptr;
    const FLDCampRoster* Roster = State.GetRoster();
    if (!Active || !Roster)
    {
        State.SetDormant({});
        return;
    }
    TArray<bool> Dormant;
    for (const FLDCampSpec& Camp : Roster->Camps) { Dormant.Add(!Active->Contains(Camp.CampId)); }
    State.SetDormant(Dormant);
    UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_ACTIVE segment=%u active=%d dormant=%d"), uint32(Segment), Active->Num(),
        Dormant.FilterByPredicate([](bool bDormant) { return bDormant; }).Num());
}

bool ALDCampDirector::RetireCampForReset(int32 Camp, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    for (const FLDCampMemberState& Member : State.FindCamp(Camp)->Members)
    {
        if (!Member.bAlive) { continue; }
        if (!Mode->RetireCampBody(Member.Body, Permit, Error)) { return false; }
        StopMotion(Member.EntityId);
        if (ALDCampMemberCharacter* Actor = Bodies.FindRef(Member.EntityId).Get()) { Actor->Destroy(); }
        Bodies.Remove(Member.EntityId);
        Motion.Remove(Member.EntityId);
        Returns.Remove(Member.EntityId);
        Stranded.Remove(Member.EntityId);
        MemberAffixes.Remove(Member.EntityId);
        MemberCards.Remove(Member.EntityId);
        RestTrainees.Remove(Member.EntityId);
    }
    State.QueueFieldReset(Camp);
    return true;
}

bool ALDCampDirector::StandResetGroup(int32 Camp, const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error, bool bTraining,
    bool bFallback)
{
    bBlocked = !bFallback && DevBlockedStands.Contains(Camp);
    if (bBlocked) { Error = TEXT("rules test: the camp's reset placement is held blocked"); }
    else if (!SpawnGroup(Camp, Permit, bBlocked, Error, bFallback)) { return false; }
    if (bBlocked)
    {
        if (!BlockedRefresh.Contains(Camp))
        {
            UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_RESET_BLOCKED camp=%s %s"),
                *State.GetRoster()->Camps[Camp].CampId.ToString(), *Error);
            BlockedRefresh.Add(Camp);
        }
        Error.Reset();
        return true;
    }
    BlockedRefresh.Remove(Camp);
    for (const FLDCampMemberState& Member : State.FindCamp(Camp)->Members)
    {
        if (!Member.bAlive) { continue; }
        if (!AuthorityMode()->Combat->SetBodySuspended(Member.Body, !bTraining, Permit, Error)) { return false; }
        if (bTraining)
        {
            if (!AuthorityMode()->Combat->SetRestIsolation(Member.Body, true, Permit, Error)) { return false; }
            RestTrainees.Add(Member.EntityId);
        }
    }
    return true;
}

bool ALDCampDirector::ClearForFinal(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    const int32 Before = Bodies.Num();
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        if (!RetireCampForReset(Camp, Permit, Error)) { return false; }
    }
    // The Boss's leave instant lies before the final (T = 480 s), so it leaves here at the latest.
    if (!LeaveBossIfDue(Permit, Error)) { return false; }
    if (Boss.Phase == ELDBossPhase::Alive)
    {
        Error = TEXT("The Boss is still on the field at the final entry.");
        return false;
    }
    if (!RetirePeddler(Permit, Error)) { return false; }
    RestEntry.End();
    FieldExit.End();
    PendingTrainees.Reset();
    bRestFrozen = false;
    bRestTraining = false;
    bFinalCleared = true;
    Mode->MarkPublicMatchDirty();
    UE_LOG(LogLDWorld, Display, TEXT("LD_WORLD_CLEARED_FOR_FINAL bodies=%d"), Before - Bodies.Num());
    Error.Reset();
    return true;
}

bool ALDCampDirector::ThawAfterRest(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    // The field never opens on a partial world: initial camps still missing stand up (frozen) before the thaw.
    if (!SpawnInitialBatch(MAX_int32, Permit, Error)) { return false; }
    // A rest entry cut short (a dev skip) leaves its frozen groups to the ordinary thaw below.
    RestEntry.End();
    PendingTrainees.Reset();
    FieldExit.End();
    bRestFrozen = false;
    bRestTraining = false;
    // Members keep their HP and stand where they were frozen; they forget targets and paths and choose again. One beyond
    // its leash walks home by the ordinary field return.
    State.ForgetTargetsForRest(Mode->GetAuthorityNowSeconds());
    Returns.Reset();
    int32 Thawed = 0;
    for (const auto& Pair : Bodies)
    {
        FLDCombatBodyRef Ref;
        const ALDCampMemberCharacter* Body = Pair.Value.Get();
        if (!Body || !Mode->ReadBodyRef(*Body, Ref)) { continue; }
        StopMotion(Pair.Key);
        // A training member the field reset did not replace leaves the rest group with the rest.
        if (RestTrainees.Contains(Pair.Key) && !Mode->Combat->SetRestIsolation(Ref, false, Permit, Error)) { return false; }
        if (!Mode->Combat->SetBodySuspended(Ref, false, Permit, Error)) { return false; }
        ++Thawed;
    }
    RestTrainees.Reset();
    UE_LOG(LogLDWorld, Display, TEXT("LD_WORLD_THAWED bodies=%d field_t_ms=%lld"), Thawed, Mode->GetFieldNowMs());
    Error.Reset();
    return true;
}

bool ALDCampDirector::AdvanceRestTraining(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    // P3-F: a held rest exit owns every camp until the thaw; a rest entry trains nobody before its barrier opens.
    if (FieldExit.IsActive())
    {
        Error.Reset();
        return true;
    }
    if (RestEntry.IsActive())
    {
        if (!AdvanceRestEntry(Permit, Error)) { return false; }
        if (RestEntry.IsActive())
        {
            Error.Reset();
            return true;
        }
    }
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        if (bRestTraining && State.FindCamp(Camp)->bRespawnPending && !State.IsDormant(Camp))
        {
            bool bBlocked = false;
            if (!StandResetGroup(Camp, Permit, bBlocked, Error, true)) { return false; }
        }
        for (int32 Slot = 0; Slot < State.FindCamp(Camp)->Members.Num(); ++Slot)
        {
            const FLDCampMemberState& Member = State.FindCamp(Camp)->Members[Slot];
            if (Member.bAlive && RestTrainees.Contains(Member.EntityId) && Member.Brain.Phase == ELDCampBrainPhase::Returning
                && !TryReset(Camp, Slot, Permit, Error))
            {
                return false;
            }
        }
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::CheckPermit(const FLDGameplayWritePermit& Permit, ELDCommitPhase Phase, FString& Error) const
{
    const ALDGameMode* Mode = AuthorityMode();
    if (!Mode || Mode->ValidateWritePermit(Permit, Phase) != ELDCommitReject::None
        || !State.IsActive() || State.GetMatch() != Mode->GetMatchContext() || !Content)
    {
        Error = TEXT("Camp work requires the active camp match and the current core permit for its phase.");
        return false;
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::BeginMatch(const FLDMatchContext& Match, int64 StartedAtMs, FString& Error)
{
    if (!HasAuthority() || State.IsActive() || !Bodies.IsEmpty())
    {
        Error = TEXT("Camp match preparation needs a fresh server-side director.");
        return false;
    }
    TSharedPtr<const FLDDemoContentSnapshot> Loaded;
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const ALDGameMode* Mode = AuthorityMode();
    if (!Mode || !LDDemoEntry::LoadRuntimeContent(Loaded, Error) || !Registry || !Registry->Ensure(Error) || !Registry->GetGeometry())
    {
        if (Error.IsEmpty()) { Error = TEXT("Camps need the core, the approved content and the registered Demo world."); }
        return false;
    }
    FLDCampRoster Roster;
    bTestField = Mode->IsDirectFieldMode();
    if (!LDCamp::BuildMatchRoster(Loaded->Get(), *Registry->GetGeometry(), bTestField, Roster, Error)
        || !State.Begin(Match, MakeShared<const FLDCampRoster>(MoveTemp(Roster)), Error)
        || (!bTestField && !LDBoss::Resolve(*Loaded, *Registry->GetGeometry(), StartedAtMs, Boss, Error)))
    {
        return false;
    }
    Content = Loaded;
    Error.Reset();
    return true;
}

bool ALDCampDirector::SpawnInitialCamps(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    if (!Bodies.IsEmpty())
    {
        Error = TEXT("Camps already spawned for this match.");
        return false;
    }
    // 淫人王 plan v2: the brawl arena stands no camp and no dummy; its roster exists only for the scene bookkeeping.
    if (AuthorityMode() && AuthorityMode()->IsBrawlMode())
    {
        NextInitialCamp = State.NumCamps();
        Error.Reset();
        return true;
    }
    NextInitialCamp = 0;
    InitialBatchFrame = GFrameCounter;
    // Phase 2D: the first field segment's plan decides which camps stand at all.
    ApplyCampPlan(0);
    return SpawnInitialBatch(InitialGroupsPerFrame, Permit, Error);
}

bool ALDCampDirector::SpawnPendingInitialCamps(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!HasPendingInitialCamps() || InitialBatchFrame == GFrameCounter)
    {
        Error.Reset();
        return true;
    }
    InitialBatchFrame = GFrameCounter;
    return CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error) && SpawnInitialBatch(InitialGroupsPerFrame, Permit, Error);
}

bool ALDCampDirector::SpawnInitialBatch(int32 Count, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    if (!HasPendingInitialCamps())
    {
        Error.Reset();
        return true;
    }
    for (int32 Spawned = 0; Spawned < Count && HasPendingInitialCamps(); ++Spawned)
    {
        const int32 Camp = NextInitialCamp;
        if (State.IsDormant(Camp))
        {
            ++NextInitialCamp;
            --Spawned;
            continue;
        }
        bool bBlocked = false;
        if (!State.CanSpawnInitial(Camp, Error) || !SpawnGroup(Camp, Permit, bBlocked, Error)) { return false; }
        ++NextInitialCamp;
        if (bBlocked)
        {
            // An initial placement never waits: a blocked camp aborts the match explicitly. A test field dummy only
            // retries as a refresh, so one crowded spot never closes the test field.
            if (!bTestField) { return false; }
            UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_REFRESH_BLOCKED camp=%s %s"), *State.GetRoster()->Camps[Camp].CampId.ToString(), *Error);
            BlockedRefresh.Add(Camp);
            State.QueueFieldReset(Camp);
            Error.Reset();
            continue;
        }
        if (!bRestFrozen) { continue; }
        for (const FLDCampMemberState& Member : State.FindCamp(Camp)->Members)
        {
            // An empty teambuild slot (a spawn without the affix) has no body.
            if (!Member.bAlive) { continue; }
            FLDCombatBodyRef Ref;
            const TWeakObjectPtr<ALDCampMemberCharacter>* Body = Bodies.Find(Member.EntityId);
            if (!Body || !Body->IsValid() || !Mode->ReadBodyRef(*Body->Get(), Ref))
            {
                Error = TEXT("An initial camp member that appeared during the rest has no registered body to freeze.");
                return false;
            }
            StopMotion(Member.EntityId);
            if (!Mode->Combat->SetBodySuspended(Ref, true, Permit, Error)) { return false; }
        }
    }
    if (!HasPendingInitialCamps())
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_INITIAL_COMPLETE camps=%d bodies=%d at=%.3f"), State.NumCamps(), Bodies.Num(),
            Mode->GetAuthorityNowSeconds());
    }
    Error.Reset();
    return true;
}

namespace LDCampStanding
{
    // Standing still on walkable floor that is not its registered support (not falling or flung).
    bool OffSupport(const ACharacter* Body, bool bGrounded)
    {
        const UCharacterMovementComponent* Move = Body ? Body->GetCharacterMovement() : nullptr;
        return !bGrounded && Move && Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor();
    }
}

bool ALDCampDirector::ReadMember(const FLDCampSpec& Spec, const FLDCombatBodyRef& Ref, FMemberRead& Out, FString& Error) const
{
    return ReadBody(Spec.SurfaceId, Ref, Out, Error);
}

bool ALDCampDirector::ReadBody(FName SurfaceId, const FLDCombatBodyRef& Ref, FMemberRead& Out, FString& Error) const
{
    Out = {};
    ALDGameMode* Mode = AuthorityMode();
    ALDCampMemberCharacter* Body = Bodies.FindRef(Ref.Victim.EntityId).Get();
    ALDCharacter* Resolved = nullptr;
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const FLDCampMemberState* Member = State.FindLiving(Ref);
    if (!Mode || !Body || !Registry || (!Member && !Boss.IsBody(Ref) && Ref != PeddlerBody)
        || Mode->ResolveBody(State.GetMatch(), Ref, Resolved) != ELDCommitReject::None
        || Resolved != Body)
    {
        if (Error.IsEmpty()) { Error = TEXT("A living camp member is not the core's current registered body."); }
        return false;
    }
    const auto* Movement = Body->GetCharacterMovement();
    Out.Body = Body;
    Out.FootCm = Movement->GetActorFeetLocation();
    if (!Movement->IsMovingOnGround() || !Movement->CurrentFloor.IsWalkableFloor())
    {
        Error.Reset();
        return true;
    }
    FLDLegalGround Ground;
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    FString GroundError;
    if (Registry->QueryBodyGround(State.GetMatch(), Ref, Member ? Member->ResetThroughEpoch : 0, *Content,
        Out.FootCm, SurfaceId, Ground, Failure, GroundError))
    {
        Out.bGrounded = Registry->IsTerrainFloor(Movement->CurrentFloor.HitResult.GetComponent());
        Out.SurfaceId = Out.bGrounded ? Ground.SurfaceId : NAME_None;
    }
    else if (IsCampWorldFault(Failure))
    {
        Error = GroundError;
        return false;
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::BuildCandidates(const FLDCampMemberState& Member, const FMemberRead& Self, double NowSeconds,
    TArray<FLDAuthorityTargetSample>& Out, FString& Error) const
{
    Out.Reset();
    ALDGameMode* Mode = AuthorityMode();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Mode || !Mode->Combat || !Mode->Vision || !Registry)
    {
        Error = TEXT("Camp perception needs the core, the vision owner and the registered world.");
        return false;
    }
    // P4-C 陪练「木桩」: the practice room's camp members never pick a target.
    const auto* Practice = Cast<ALDVFXTestGameMode>(Mode);
    for (const FLDCombatBodyRef& Source : Member.HostileSources)
    {
        if (Practice && Practice->MonstersStandStill()) { break; }
#if WITH_DEV_AUTOMATION_TESTS
        if (Mode->IsDevPeaceful(Source.Victim.EntityId)) { continue; }
#endif
        FLDContenderLifeRead Life;
        if (!Mode->ReadContenderLife(State.GetMatch(), Source.Victim.EntityId, Life, Error)) { return false; }
        // A dead, departed or later life is no longer the recorded attacker.
        if (Life.Phase != ELDLifePhase::Alive || Life.Body != Source || Mode->Combat->IsRuneHidden(Source)) { continue; }
        ALDCharacter* Target = nullptr;
        if (Mode->ResolveBody(State.GetMatch(), Source, Target) != ELDCommitReject::None || !Target)
        {
            Error = TEXT("A living hostile contender has no current registered body.");
            return false;
        }
        const FVector TargetFoot = Target->GetCharacterMovement()->GetActorFeetLocation();
        // Camp perception uses the same sight rule as a contender's observation.
        switch (Mode->Vision->TraceObservation(Self.FootCm, *Target, Registry->Revision()))
        {
        case ELDSightResult::Visible:
            Out.Add({Source, TargetFoot, Registry->Revision(), NowSeconds, Mode->Vision->SightGroundZ(TargetFoot)});
            break;
        case ELDSightResult::OutOfRange:
        case ELDSightResult::Blocked:
            break;
        default:
            Error = TEXT("Camp perception hit an invalid point or a stale world in TraceSight.");
            return false;
        }
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::PlanPath(const FMemberRead& Self, FName SurfaceId, const FVector& Goal, double NowSeconds,
    FMotion& Out, FString& Error) const
{
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    FCollisionShape Capsule;
    if (!Registry || !ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("A camp member plans only in the registered world."); }
        return false;
    }
    FLDLegalGround BodyGround, From, GoalGround, To;
    FLDCompletePath Path;
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    // Contacts can leave a body inside Recast's agent margin. Both the member and a chased body plan from their
    // nearest navmesh point within one capsule radius (LDPathSteering::PlanStart); a goal already on the navmesh,
    // such as a member home, is returned unchanged.
    const auto Route = [&](const FLDLegalGround& Start)
    {
        return Registry->QueryGround(Registry->Revision(), Goal, Capsule, SurfaceId, GoalGround, Failure, Error)
            && LDPathSteering::PlanStart(*Registry, GoalGround, Capsule, To, Failure, Error)
            && Registry->QueryCompletePath(Registry->Revision(), Start, To, Capsule, Path, Failure, Error);
    };
    bool bPlanned = Self.bGrounded
        && Registry->QueryGround(Registry->Revision(), Self.FootCm, Capsule, SurfaceId, BodyGround, Failure, Error)
        && LDPathSteering::PlanStart(*Registry, BodyGround, Capsule, From, Failure, Error) && Route(From);
    // A push or a fight can leave a member standing on a prop, a ledge or a box top off the walking surface. As a contender
    // does (ULDNavigationComponent::PlanFromBody), it walks a short swept way back onto the terrain and plans from there.
    if (!bPlanned && Failure != ELDWorldQueryFailure::StaleWorld && Failure != ELDWorldQueryFailure::MissingWorld
        && Failure != ELDWorldQueryFailure::MissingNavigation && Self.Body
        && LDPathSteering::FindTerrainExit(*Registry, *Self.Body, Goal, SurfaceId, From) && Route(From))
    {
        if (!Path.Points[0].Equals(From.SurfaceCm, .01)) { Path.Points.Insert(From.SurfaceCm, 0); }
        Path.Points.Insert(Self.FootCm, 0);
        bPlanned = true;
    }
    if (!bPlanned)
    {
        if (!Self.bGrounded && Error.IsEmpty())
        {
            const UCharacterMovementComponent* Move = Self.Body ? Self.Body->GetCharacterMovement() : nullptr;
            Error = FString::Printf(TEXT("NotGrounded: a camp member off its registered support found no way back onto it; foot=%s mode=%d floor=%s walkable=%d."),
                *Self.FootCm.ToString(), Move ? int32(Move->MovementMode.GetValue()) : -1,
                Move ? *GetNameSafe(Move->CurrentFloor.HitResult.GetActor()) : TEXT("-"), Move && Move->CurrentFloor.IsWalkableFloor());
        }
        return false;
    }
    Out.Points = MoveTemp(Path.Points);
    Out.Index = Out.Points.Num() > 1 ? 1 : 0;
    Out.Goal = Goal;
    Out.bActive = true;
    Out.Progress.Start(Out.Points, Self.FootCm, NowSeconds);
    Error.Reset();
    return true;
}

void ALDCampDirector::StopMotion(const FGuid& EntityId)
{
    if (FMotion* Track = Motion.Find(EntityId))
    {
        Track->bActive = false;
        Track->Points.Reset();
        Track->Index = 0;
    }
    LDPathSteering::HaltLocomotion(Bodies.FindRef(EntityId).Get());
}

bool ALDCampDirector::AdvanceMemberMotion(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Ref,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::Motion, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    ALDCampMemberCharacter* Body = Bodies.FindRef(Ref.Victim.EntityId).Get();
    ALDCharacter* Resolved = nullptr;
    if ((!State.FindLiving(Ref) && !Boss.IsBody(Ref) && Ref != PeddlerBody && !IsRestDummy(Ref)) || !Body
        || Mode->ResolveBody(Step.Match, Ref, Resolved) != ELDCommitReject::None
        || Resolved != Body)
    {
        Error = TEXT("Camp motion was issued for a stale or unregistered camp body.");
        return false;
    }
    FMotion& Track = Motion.FindOrAdd(Ref.Victim.EntityId);
    if (Track.bActive && !Track.Points.IsEmpty())
    {
        // P1-A: a wall raised on a walk's end (a member's home included) moves that end out beside the wall; the walk arrives
        // there, and the home proof's arrival radius takes the member from there.
        const FVector PlannedEnd = Track.Points.Last();
        LDPathSteering::RouteAroundCreations(Track.Points, Track.Index, *Body);
        if (!Track.bChase && !Track.Points.Last().Equals(PlannedEnd, .01)) { Track.bEndMoved = true; }
    }
    FVector Input = Track.bActive ? LDPathSteering::Steering(Track.Points, Track.Index, *Body) : FVector::ZeroVector;
    // Bodies pass each other while walking (soft collision) and separate when they overlap, so a member walks its route
    // through camp mates instead of steering round them.
    auto* Movement = CastChecked<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
    if (Input.IsZero())
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_IdleCampMember);
        if (!Movement->AdvanceAuthorityMovement(Step, Ref, Input, Permit, Error)) { return false; }
    }
    else if (!Movement->AdvanceAuthorityMovement(Step, Ref, Input, Permit, Error)) { return false; }
    if (!Track.bActive) { return true; }
    if (LDPathSteering::AtGoal(*Body, Track.Goal, CampGoalToleranceCm) || (Track.bChase && LDPathSteering::BlockedAtHeldGoal(*Body, Track.Goal))
        || (Track.bEndMoved && !Track.Points.IsEmpty() && LDPathSteering::AtGoal(*Body, Track.Points.Last(), CampGoalToleranceCm)))
    {
        StopMotion(Ref.Victim.EntityId);
        return true;
    }
    if (Track.Progress.Observe(Track.Points, Body->GetNavAgentLocation(), Step.EndServerSeconds))
    {
        if (FLDCampReturnWatch* Watch = Returns.Find(Ref.Victim.EntityId)) { Watch->Progressed(Step.EndServerSeconds); }
        if (Track.bChase) { ChaseProgressAt.Add(Ref.Victim.EntityId, Step.EndServerSeconds); }
    }
    if (Step.EndServerSeconds - Track.Progress.LastSeconds >= CampStallSeconds)
    {
        if (!Track.bDetoured && LDPathSteering::TryBlockerDetour(Track.Points, Track.Index, *Body))
        {
            Track.bDetoured = true;
            Track.Progress.Start(Track.Points, Body->GetNavAgentLocation(), Step.EndServerSeconds);
            return true;
        }
        // What stops it: the first blocking thing a capsule sweep finds toward its next point.
        FHitResult Obstacle;
        if (Track.Points.IsValidIndex(Track.Index))
        {
            const FVector Ahead = (Track.Points[Track.Index] - Body->GetNavAgentLocation()).GetSafeNormal2D()
                * Body->GetCapsuleComponent()->GetScaledCapsuleRadius() * 2.;
            const FCollisionQueryParams Query(SCENE_QUERY_STAT(LDCampStall), false, Body);
            GetWorld()->SweepSingleByChannel(Obstacle, Body->GetActorLocation(), Body->GetActorLocation() + Ahead, FQuat::Identity,
                ECC_Pawn, Body->GetCapsuleComponent()->GetCollisionShape(), Query);
        }
        UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_PATH_STALLED member=%s foot=%s goal=%s next=%s point=%d/%d detoured=%d obstacle=%s normal=%s"),
            *Ref.Victim.EntityId.ToString(), *Body->GetNavAgentLocation().ToString(), *Track.Goal.ToString(),
            Track.Points.IsValidIndex(Track.Index) ? *Track.Points[Track.Index].ToString() : TEXT("missing"), Track.Index, Track.Points.Num(),
            Track.bDetoured ? 1 : 0, *GetNameSafe(Obstacle.GetActor()), *Obstacle.ImpactNormal.ToCompactString());
        StopMotion(Ref.Victim.EntityId);
    }
    return true;
}

bool ALDCampDirector::ProcessAuthorityIntents(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::Actions, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Mode->Combat || !Registry)
    {
        Error = TEXT("Camp intents need Combat and the registered world.");
        return false;
    }
    const double Now = Mode->GetAuthorityNowSeconds();
    const FLDDemoContentParameters& Parameters = Content->Get().Parameters;
    if (Parameters.CampReturnDeadEndPlans <= 0 || Parameters.CampReturnDeadEndPlans > MAX_int32 || Parameters.CampReturnDeadEndMs <= 0)
    {
        Error = TEXT("Approved CAMP.ReturnDeadEnd parameters are invalid.");
        return false;
    }
    const int32 DeadEndPlans = int32(Parameters.CampReturnDeadEndPlans);
    const double DeadEndSeconds = double(Parameters.CampReturnDeadEndMs) / 1000.;
    // APP_SPEC §2.1 野怪加班: every living contender an engaged member may hunt (out of the rest space, not respawn protected,
    // not rune-hidden); empty without the hotspot.
    TArray<FLDAuthorityTargetSample> OvertimePrey;
    if (!bRestFrozen && Mode->Vision && Mode->HasDaily(ELDDailyModifier::Overtime))
    {
        TArray<LDAirdrop::FCandidate> Feet;
        Mode->Combat->ReadLivingContenderFeet(Feet);
        for (const LDAirdrop::FCandidate& Foot : Feet)
        {
            if (Foot.bProtected || Mode->IsInRestSpace(Foot.Contender)) { continue; }
            FLDContenderLifeRead Life;
            if (!Mode->ReadContenderLife(State.GetMatch(), Foot.Contender, Life, Error)) { return false; }
            if (Life.Phase != ELDLifePhase::Alive || Mode->Combat->IsRuneHidden(Life.Body)) { continue; }
            OvertimePrey.Add({Life.Body, Foot.FootCm, Registry->Revision(), Now, Mode->Vision->SightGroundZ(Foot.FootCm)});
        }
    }
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        const FLDCampSpec& Spec = State.Lineup(Camp);
        for (int32 Slot = 0; Slot < Spec.Members.Num(); ++Slot)
        {
            const FLDCampMemberState& Member = State.FindCamp(Camp)->Members[Slot];
            if (!Member.bAlive) { continue; }
            const FLDCombatBodyRef Ref = Member.Body;
            const FGuid Entity = Ref.Victim.EntityId;
            // During rest, only the training members can act.
            if (bRestFrozen && !RestTrainees.Contains(Entity)) { continue; }
            // Spec §11.2 fridge affix: the member keeps one ice of its own under its feet.
            if (MemberAffixes.FindRef(Entity) == ELDCampAffix::Fridge
                && !Mode->Combat->EnsureAffixIce(Ref, Mode->GetAuthorityNowMs(), Error))
            {
                return false;
            }
            // An idle member decides nothing: LDCampDecision::Evaluate answers Hold with the same brain whatever it
            // could read, and only a consumed hostile contact engages it. Most of the map idles on every step, so it
            // holds here without the ground, sight and combat reads. Motion already proved this body current this step.
            if (Member.Brain.Phase == ELDCampBrainPhase::Idle && !Member.Brain.LostTargetSinceSeconds.IsSet())
            {
                StopMotion(Entity);
                continue;
            }
            FMemberRead Self;
            FLDCombatBodyRead Body;
            TArray<FLDAuthorityTargetSample> Candidates;
            if (!ReadMember(Spec, Ref, Self, Error) || !BuildCandidates(Member, Self, Now, Candidates, Error)) { return false; }
            if (!Mode->Combat->ReadCombatBody(Ref, Body))
            {
                Error = TEXT("Combat has no readable state for a living camp body.");
                return false;
            }
            FLDCampDecisionInput Input;
            Input.Match = State.GetMatch();
            Input.World = Registry->Revision();
            Input.Self = Ref;
            Input.NowSeconds = Now;
            Input.FootCm = Self.FootCm;
            Input.SightGroundZ = Mode->Vision->SightGroundZ(Self.FootCm);
            Input.Grounded = Self.bGrounded;
            Input.SurfaceId = Self.SurfaceId;
            Input.CampAnchorFootCm = Spec.AnchorCm;
            Input.MemberHome = {Input.World, Spec.Members[Slot].HomeCm, Spec.SurfaceId};
            Input.Brain = Member.Brain;
            Input.MonsterId = Spec.MemberSpecies(Slot, State.FindCamp(Camp)->SelectedSpecies);
            Input.AttackRangeCm = Body.AttackRangeCm;
            Input.bObservationComplete = true;
            Input.MovementAllowed = Body.bMovementAllowed && !Body.bActionInProgress;
            Input.AttackAllowed = Body.bAttackAllowed;
            Input.BasicAttackReady = Body.bBasicAttackReady;
            Input.bStrandedInPlace = Stranded.Contains(Entity);
            if (const double* ChaseAt = ChaseProgressAt.Find(Entity))
            { Input.bChaseStalled = Member.Brain.Phase == ELDCampBrainPhase::Engaged && Now - *ChaseAt >= DeadEndSeconds; }
            // The nearest prey, then the lower entity id, so the order of the inputs never decides.
            const FLDAuthorityTargetSample* Prey = nullptr;
            double PreyDistance = 0;
            for (const FLDAuthorityTargetSample& Sample : Member.Brain.Phase == ELDCampBrainPhase::Engaged
                ? TConstArrayView<FLDAuthorityTargetSample>(OvertimePrey) : TConstArrayView<FLDAuthorityTargetSample>())
            {
                const double Distance = FVector::DistSquared2D(Self.FootCm, Sample.FootCm);
                if (!Prey || Distance < PreyDistance
                    || (Distance == PreyDistance && Sample.Target.Victim.EntityId < Prey->Target.Victim.EntityId))
                {
                    Prey = &Sample;
                    PreyDistance = Distance;
                }
            }
            if (Prey)
            {
                Input.OvertimeTarget = *Prey;
                // The hunt ignores sight; the swing does not, so a wall between them keeps it walking round.
                ALDCharacter* PreyBody = nullptr;
                if (Mode->ResolveBody(State.GetMatch(), Prey->Target, PreyBody) != ELDCommitReject::None || !PreyBody)
                {
                    Error = TEXT("An overtime prey has no current registered body.");
                    return false;
                }
                switch (Mode->Vision->TraceObservation(Self.FootCm, *PreyBody, Registry->Revision()))
                {
                case ELDSightResult::Visible: Input.bOvertimeTargetVisible = true; break;
                case ELDSightResult::OutOfRange:
                case ELDSightResult::Blocked: break;
                default:
                    Error = TEXT("The overtime hunt hit an invalid point or a stale world in TraceSight.");
                    return false;
                }
            }
            FLDCampDecision Decision;
            bool bBeganReturn = false;
            if (!LDCampDecision::Evaluate(*Content, Spec.Members[Slot].DefinitionId, Input, Member.HostileSources, Candidates, Decision, Error)
                || !State.ApplyDecision(Ref, Decision, bBeganReturn, Error))
            {
                return false;
            }
            if (bBeganReturn)
            {
                if(!Mode->Combat->CancelCampWindup(Ref,Permit,Error)){return false;}
                UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_RETURN camp=%s slot=%d life=%u epoch=%llu"),
                    *Spec.CampId.ToString(), Slot, Ref.Victim.Life, State.FindLiving(Ref)->ReturnEpoch);
            }
            const uint64 Epoch = State.FindLiving(Ref)->ReturnEpoch;
            FLDCampReturnWatch* Watch = nullptr;
            if (Decision.NextBrain.Phase == ELDCampBrainPhase::Returning)
            {
                Watch = &Returns.FindOrAdd(Entity);
                Watch->Observe(Epoch, Now);
                // Control pauses the return (ReturnHome needs MovementAllowed): paused time is not a stall, and it does
                // not wipe the time already spent without progress either.
                Watch->Tick(Now, Decision.Intent == ELDCampIntent::ReturnHome);
            }
            auto DeadEnd = [&](const TCHAR* Cause)
            {
                StopMotion(Entity);
                UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_RETURN_DEAD_END camp=%s slot=%d epoch=%llu cause=%s refused=%d"),
                    *Spec.CampId.ToString(), Slot, Epoch, Cause, Watch->RefusedPlans);
            };
            // The chase clock runs only while it chases; anything else (an attack, a return) ends it.
            if (Decision.Intent != ELDCampIntent::Chase) { ChaseProgressAt.Remove(Entity); }
            else if (!ChaseProgressAt.Contains(Entity)) { ChaseProgressAt.Add(Entity, Now); }
            switch (Decision.Intent)
            {
            case ELDCampIntent::Chase:
            case ELDCampIntent::ReturnHome:
            {
                if (!Decision.GoalFootCm.IsSet())
                {
                    Error = TEXT("Camp movement intent has no goal.");
                    return false;
                }
                const FVector Goal = Decision.GoalFootCm.GetValue();
                const bool bReturn = Decision.Intent == ELDCampIntent::ReturnHome;
                FMotion& Track = Motion.FindOrAdd(Entity);
                if (bReturn && Watch->bDeadEnd)
                {
                    // Waiting for RespawnsAndWorld to reset it where it stands.
                    StopMotion(Entity);
                    break;
                }
                if (bReturn && Watch->Stalled(Now, DeadEndSeconds))
                {
                    DeadEnd(TEXT("no_progress"));
                    break;
                }
                // A chase held up by the group at its goal stays stopped until the group or the goal moves (AdvanceMemberMotion).
                if (!bReturn && Self.Body && LDPathSteering::BlockedAtHeldGoal(*Self.Body, Goal))
                {
                    ChaseProgressAt.Add(Entity, Now);
                    StopMotion(Entity);
                    break;
                }
                if (Track.bActive && FVector::DistSquared2D(Track.Goal, Goal) <= FMath::Square(CampReplanShiftCm)) { break; }
                if (bReturn && !Watch->MayPlan(Now)) { break; }
                FMotion Planned;
                FString PlanError;
                if (PlanPath(Self, Spec.SurfaceId, Goal, Now, Planned, PlanError))
                {
                    Planned.bChase = !bReturn;
                    Track = MoveTemp(Planned);
                    if (bReturn) { Watch->PlanAccepted(); }
                    break;
                }
                StopMotion(Entity);
                if (!bReturn)
                {
                    UE_LOG(LogLDWorld, Verbose, TEXT("LD_CAMP_CHASE_PATH_REJECTED camp=%s slot=%d %s"), *Spec.CampId.ToString(), Slot, *PlanError);
                    break;
                }
                if (!Watch->bWarned)
                {
                    Watch->bWarned = true;
                    UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_RETURN_BLOCKED camp=%s slot=%d epoch=%llu %s"),
                        *Spec.CampId.ToString(), Slot, Epoch, *PlanError);
                }
                // Refused plans are spaced by the stall interval, so the limit spans seconds rather than ticks. A member off its
                // registered support already failed the swept way back (PlanPath's terrain exit): it is a dead end at once, so
                // the reset moves it onto ground with a way home without seconds of standing stranded.
                if (LDCampStanding::OffSupport(Self.Body, Self.bGrounded)) { Watch->bDeadEnd = true; DeadEnd(TEXT("off_support")); }
                else if (Watch->PlanRefused(Now, DeadEndPlans, CampStallSeconds)) { DeadEnd(TEXT("refused_plans")); }
                break;
            }
            case ELDCampIntent::RequestBasicAttack:
            {
                StopMotion(Entity);
                uint64 Sequence = 0;
                if (!Decision.Target.IsSet() || !State.NextDirectSequence(Ref, Sequence, Error))
                {
                    if (Error.IsEmpty()) { Error = TEXT("Camp attack intent has no target."); }
                    return false;
                }
                FLDCombatCaller Caller;
                Caller.Match = State.GetMatch();
                Caller.Kind = ELDVictimKind::CampMember;
                Caller.EntityId = Entity;
                FLDCombatActionRequest Request;
                Request.Generation = State.GetMatch().Generation;
                Request.Life = Ref.Victim.Life;
                Request.DirectSequence = Sequence;
                Request.Entry = ELDCombatEntry::Basic;
                Request.Target.Kind = ELDCombatTargetKind::Unit;
                Request.Target.ServerBody = Decision.Target.GetValue();
                const FLDCombatActionReceipt Receipt = Mode->Combat->SubmitAction(Caller, Request);
                UE_LOG(LogLDWorld, Verbose, TEXT("LD_CAMP_ATTACK camp=%s slot=%d sequence=%llu phase=%u reject=%u"),
                    *Spec.CampId.ToString(), Slot, Sequence, uint8(Receipt.Phase), uint8(Receipt.Reject));
                break;
            }
            case ELDCampIntent::Hold:
            case ELDCampIntent::ResetReady:
                StopMotion(Entity);
                break;
            default:
                Error = TEXT("Camp decision returned an unknown intent.");
                return false;
            }
        }
    }
    // The Boss and the dealer stay frozen through a rest.
    if (bRestFrozen) { Error.Reset(); return true; }
    return ProcessBoss(Permit, Error) && ProcessPeddler(Permit, Error);
}

bool ALDCampDirector::ProcessBoss(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (Boss.Phase != ELDBossPhase::Alive)
    {
        Error.Reset();
        return true;
    }
    ALDGameMode* Mode = AuthorityMode();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Mode || !Mode->Combat || !Mode->Vision || !Mode->Development || !Registry)
    {
        Error = TEXT("The Boss needs Combat, vision, growth and the registered world.");
        return false;
    }
    const FLDCombatBodyRef Ref = Boss.Body;
    const FGuid Entity = Ref.Victim.EntityId;
    FMemberRead Self;
    FLDCombatBodyRead Body;
    if (!ReadBody(Boss.Rules.SurfaceId, Ref, Self, Error)) { return false; }
    if (!Mode->Combat->ReadCombatBody(Ref, Body))
    {
        Error = TEXT("Combat has no readable state for the living Boss.");
        return false;
    }
    // Every living contender, as the Boss sees it now (the same sight rule as a contender's observation).
    TArray<LDAirdrop::FCandidate> Feet;
    Mode->Combat->ReadLivingContenderFeet(Feet);
    TArray<LDBoss::FCandidate> Living;
    for (const LDAirdrop::FCandidate& Foot : Feet)
    {
        FLDContenderLifeRead Life;
        if (!Mode->ReadContenderLife(State.GetMatch(), Foot.Contender, Life, Error)) { return false; }
        ALDCharacter* Target = nullptr;
        if (Life.Phase != ELDLifePhase::Alive || Mode->Combat->IsRuneHidden(Life.Body)
            || Mode->ResolveBody(State.GetMatch(), Life.Body, Target) != ELDCommitReject::None || !Target)
        {
            continue;
        }
        LDBoss::FCandidate& Candidate = Living.AddDefaulted_GetRef();
        Candidate.Body = Life.Body;
        Candidate.FootCm = Foot.FootCm;
        // 老板巡街 reads the same committed level 上热搜 ranks by.
        const FLDGrowthBuild* Build = Mode->Development->FindBuild(Foot.Contender);
        Candidate.Level = Build ? Build->Level : 0;
        Candidate.RosterIndex = Mode->GetRosterOrder().IndexOfByKey(Foot.Contender);
        Candidate.SightGroundZ = Mode->Vision->SightGroundZ(Foot.FootCm);
        switch (Mode->Vision->TraceObservation(Self.FootCm, *Target, Registry->Revision()))
        {
        case ELDSightResult::Visible: Candidate.bVisible = true; break;
        case ELDSightResult::OutOfRange:
        case ELDSightResult::Blocked: break;
        default:
            Error = TEXT("Boss perception hit an invalid point or a stale world in TraceSight.");
            return false;
        }
    }
    const double Now = Mode->GetAuthorityNowSeconds();
    const FLDBossDecision Decision = Boss.Decide(Permit.GetBoundary().AtMs, Self.FootCm, Living,
        Body.bMovementAllowed && Self.bGrounded, Body.bAttackAllowed && Body.bBasicAttackReady, Mode->Vision->SightGroundZ(Self.FootCm),
        Mode->HasDaily(ELDDailyModifier::Patrol));
    FMotion& Track = Motion.FindOrAdd(Entity);
    auto Walk = [&](const FVector& Goal, const TCHAR* What)
    {
        if (Track.bActive && FVector::DistSquared2D(Track.Goal, Goal) <= FMath::Square(CampReplanShiftCm)) { return; }
        // A refused plan holds the Boss where it stands and is tried again only after BossPathRetrySeconds.
        if (!Track.bActive && Now < BossPathRetryAt) { return; }
        FMotion Planned;
        FString PlanError;
        if (PlanPath(Self, Boss.Rules.SurfaceId, Goal, Now, Planned, PlanError))
        {
            Track = MoveTemp(Planned);
            BossPathRefusal.Reset();
            BossPathRetryAt = 0;
            return;
        }
        StopMotion(Entity);
        BossPathRetryAt = Now + BossPathRetrySeconds;
        // One line per refusal, not per retry: again only once it changes or a plan succeeded in between.
        const FString Refusal = FString::Printf(TEXT("%s %s"), What, *PlanError);
        if (Refusal != BossPathRefusal)
        {
            BossPathRefusal = Refusal;
            UE_LOG(LogLDWorld, Warning, TEXT("LD_BOSS_PATH_REJECTED %s"), *Refusal);
        }
    };
    switch (Decision.Intent)
    {
    case ELDBossIntent::Patrol:
        // A reached waypoint hands over to the next one; the loop never ends while the Boss lives.
        if (LDPathSteering::AtGoal(*Self.Body, Boss.PatrolGoal(), CampGoalToleranceCm))
        {
            UE_LOG(LogLDWorld, Display, TEXT("LD_BOSS_WAYPOINT reached=%d at_ms=%lld"), Boss.Waypoint + 1, Permit.GetBoundary().AtMs);
            Boss.ReachedWaypoint();
        }
        Walk(Boss.PatrolGoal(), TEXT("patrol"));
        break;
    case ELDBossIntent::Hunt:
        Walk(Decision.GoalFootCm, TEXT("hunt"));
        break;
    case ELDBossIntent::Chase:
        Walk(Decision.GoalFootCm, TEXT("chase"));
        break;
    case ELDBossIntent::Attack:
    {
        StopMotion(Entity);
        FLDCombatCaller Caller;
        Caller.Match = State.GetMatch();
        Caller.Kind = ELDVictimKind::CampMember;
        Caller.EntityId = Entity;
        FLDCombatActionRequest Request;
        Request.Generation = State.GetMatch().Generation;
        Request.Life = Ref.Victim.Life;
        Request.DirectSequence = ++BossSequence;
        Request.Entry = ELDCombatEntry::Basic;
        Request.Target.Kind = ELDCombatTargetKind::Unit;
        Request.Target.ServerBody = Decision.Target;
        const FLDCombatActionReceipt Receipt = Mode->Combat->SubmitAction(Caller, Request);
        UE_LOG(LogLDWorld, Display, TEXT("LD_BOSS_ATTACK target=%s sequence=%llu phase=%u reject=%u"),
            *Decision.Target.Victim.EntityId.ToString(), Request.DirectSequence, uint8(Receipt.Phase), uint8(Receipt.Reject));
        break;
    }
    case ELDBossIntent::None:
    default:
        // In range but cooling down, or controlled: hold where it stands.
        StopMotion(Entity);
        break;
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::OnCombatHostileContact(const FLDCombatHostileContact& Fact, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::Effects, Error)) { return false; }
    if (Fact.VictimBody == PeddlerBody || RestDummyBodies.Contains(Fact.VictimBody))
    {
        Error.Reset();
        return true;
    }
    if (Boss.IsBody(Fact.VictimBody))
    {
        int64 AtMs = 0;
        if (!LDMatchLifecycle::DeadlineFromSeconds(Fact.OccurredAtSeconds, 0, AtMs, Error)) { return false; }
        Boss.NoteAttack(Fact.SourceBody, AtMs, Fact.bDamaging);
        Error.Reset();
        return true;
    }
    const ELDCampContactResult Result = State.ApplyContact({Fact.VictimBody, Fact.SourceBody, Fact.OccurredAtSeconds}, Error);
    if (Result == ELDCampContactResult::Rejected) { return false; }
    if (Result == ELDCampContactResult::Retaliating)
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_RETALIATE victim=%s source=%s life=%u at=%.3f"),
            *Fact.VictimBody.Victim.EntityId.ToString(), *Fact.SourceBody.Victim.EntityId.ToString(),
            Fact.SourceBody.Victim.Life, Fact.OccurredAtSeconds);
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::ConsumeMemberDeath(const FLDCommittedDeath& Fact, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::DeathsAndRewards, Error)) { return false; }
    // Phase 2B: a rest dummy holds full health; should one ever fall it simply leaves, paying nothing.
    if (RestDummyBodies.Contains(Fact.VictimBody))
    {
        if (ALDCampMemberCharacter* Body = Bodies.FindRef(Fact.VictimBody.Victim.EntityId).Get()) { Body->Destroy(); }
        Bodies.Remove(Fact.VictimBody.Victim.EntityId);
        RestDummyBodies.Remove(Fact.VictimBody);
        Error.Reset();
        return true;
    }
    if (PeddlerBody.IsValid() && Fact.VictimBody == PeddlerBody)
    {
        const FGuid Entity = Fact.VictimBody.Victim.EntityId;
        PeddlerBody = {};
        Motion.Remove(Entity);
        if (ALDCampMemberCharacter* Body = Bodies.FindRef(Entity).Get()) { Body->Destroy(); }
        Bodies.Remove(Entity);
        AuthorityMode()->MarkPublicMatchDirty();
        UE_LOG(LogLDWorld, Display, TEXT("LD_PEDDLER_DOWN killer=%s at_ms=%lld"), *Fact.CreditOwner.ToString(), Fact.OccurredAtMs);
        return RewardPeddlerKill(Fact.CreditOwner, Permit, Error);
    }
    if (Boss.IsBody(Fact.VictimBody))
    {
        const FGuid Entity = Fact.VictimBody.Victim.EntityId;
        Boss.Died(Fact.VictimBody, Fact.CreditOwner, AuthorityMode()->GetTimeline().FieldMsAt(Fact.OccurredAtMs));
        Motion.Remove(Entity);
        FVector FallCm = Boss.Rules.Waypoints.IsEmpty() ? FVector::ZeroVector : Boss.Rules.Waypoints[0];
        if (ALDCampMemberCharacter* Body = Bodies.FindRef(Entity).Get())
        {
            const UCharacterMovementComponent* Move = Body->GetCharacterMovement();
            FallCm = Move ? Move->GetActorFeetLocation() : Body->GetActorLocation();
            Body->Destroy();
        }
        Bodies.Remove(Entity);
        AuthorityMode()->MarkPublicMatchDirty();
        UE_LOG(LogLDWorld, Display, TEXT("LD_BOSS_DOWN killer=%s at_ms=%lld"), *Fact.CreditOwner.ToString(), Fact.OccurredAtMs);
        // Phase 2D: BOSS.OrbDelaySec after the fall its point orbs burst around where it fell, whoever dealt the last hit.
        const FLDDemoEconomyParameters& Economy = Content->Get().Parameters.Economy;
        AuthorityMode()->BurstPointOrbs(TEXT("boss"), 1, FallCm, Economy.BossOrbs, Economy.BossOrbPickLimit, Economy.BossOrbDelayMs);
        return RewardBossKill(Fact.CreditOwner, Permit, Error);
    }
    int32 Camp = INDEX_NONE;
    State.FindMember(Fact.Key.Victim.EntityId, &Camp);
    // #198: the clear instant and the refresh deadline are field progress T, so a rest neither runs nor skips them.
    const int64 FieldMs = AuthorityMode()->GetTimeline().FieldMsAt(Fact.OccurredAtMs);
    const ELDCampDeathResult Result = State.RecordDeath(Fact.Key, FieldMs, Error);
    if (Result == ELDCampDeathResult::Rejected) { return false; }
    if (Result == ELDCampDeathResult::Duplicate)
    {
        Error.Reset();
        return true;
    }
    for(const auto& Peer:State.FindCamp(Camp)->Members)
    {if(Peer.bAlive && !AuthorityMode()->Combat->CampPeerDied(Peer.Body,Permit,Error)){return false;}}
    const FGuid Entity = Fact.Key.Victim.EntityId;
    MemberAffixes.Remove(Entity);
    MemberCards.Remove(Entity);
    Motion.Remove(Entity);
    Returns.Remove(Entity);
    Stranded.Remove(Entity);
    const FLDCampSpec& Spec = State.Lineup(Camp);
    FVector LastFootCm = Spec.AnchorCm;
    if (ALDCampMemberCharacter* Body = Bodies.FindRef(Entity).Get())
    {
        if (const UCharacterMovementComponent* Move = Body->GetCharacterMovement()) { LastFootCm = Move->GetActorFeetLocation(); }
        else { LastFootCm = Body->GetActorLocation(); }
        Body->Destroy();
    }
    Bodies.Remove(Entity);
    UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_DEATH camp=%s life=%u owner=%s cleared=%d due_ms=%lld"),
        *Spec.CampId.ToString(), Fact.Key.Victim.Life, *Fact.CreditOwner.ToString(),
        Result == ELDCampDeathResult::CampCleared, State.FindCamp(Camp)->RespawnDueMs);
    // A test field dummy drops and pays nothing; it stands again after the test dummies' wait.
    if (bTestField)
    {
        if (Result == ELDCampDeathResult::CampCleared
            && !State.ScheduleRefresh(Camp, FieldMs + ALDVFXTestGameMode::DummyRespawnWaitMs))
        {
            Error = TEXT("A cleared test field dummy could not schedule its refresh.");
            return false;
        }
        Error.Reset();
        return true;
    }
    // #198 outer §5: the first clear of a marked camp takes its segment's marker; its affix pays its clear reward.
    if (Result == ELDCampDeathResult::CampCleared)
    {
        const ELDCampAffix Affix = CampAffixes.FindRef(Spec.CampId);
        CampAffixes.Remove(Spec.CampId);
        // A whole clear leaves a recovery orb where the last member fell: whoever touches it first heals and gains momentum.
        AuthorityMode()->DropCampPickups(LastFootCm, Spec.CampId, Spec.Tier);
        return PayAffixClear(Affix, Spec.Tier, Spec.CampId, Fact.CreditOwner, Permit, Error)
            && AuthorityMode()->ConsumeCampClear(Spec.CampId, Fact.CreditOwner, FieldMs, Permit, Error);
    }
    Error.Reset();
    return true;
}

void ALDCampDirector::ReadScoutCamps(TArray<FLDScoutCampView>& Out) const
{
    Out.Reset();
    const ALDGameMode* Mode = AuthorityMode();
    if (!State.IsActive() || !Mode || !Mode->Combat) { return; }
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        const FLDCampGroupState* Group = State.FindCamp(Camp);
        if (!Group || State.IsDormant(Camp)) { continue; }
        TArray<LDFieldPacing::FScoutMember> Members;
        for (const FLDCampMemberState& Member : Group->Members)
        {
            FLDCombatBodyRead Read;
            if (!Member.bAlive || !Mode->Combat->ReadCombatBody(Member.Body, Read)) { continue; }
            Members.Add({true, Read.HPP2, Read.MaxHPP2, Member.Brain.Phase == ELDCampBrainPhase::Engaged});
        }
        Out.Add(LDFieldPacing::ScoutCamp(State.Lineup(Camp).CampId, Members));
    }
}

bool ALDCampDirector::RelocateStranded(const FLDCampSpec& Spec, int32 Slot, const FLDCombatBodyRef& Ref, const FMemberRead& Self,
    const FLDGameplayWritePermit& Permit, bool& bOutMoved, FString& Error)
{
    bOutMoved = false;
    ALDGameMode* Mode = AuthorityMode();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    ALDCampMemberCharacter* Body = Self.Body;
    auto* Movement = Body ? Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement()) : nullptr;
    FCollisionShape Capsule;
    FString QueryError;
    if (!Registry || !Movement || !ULDMapRegistry::ContentCapsule(*Content, Capsule, QueryError)) { Error.Reset(); return true; }
    const FLDWorldRevision& Revision = Registry->Revision();
    FLDLegalGround Home;
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    if (!Registry->QueryGround(Revision, Spec.Members[Slot].HomeCm, Capsule, Spec.SurfaceId, Home, Failure, QueryError))
    { Error.Reset(); return true; }
    TArray<FVector> Others;
    for (const TPair<FGuid, TWeakObjectPtr<ALDCampMemberCharacter>>& Pair : Bodies)
    {
        if (Pair.Key != Ref.Victim.EntityId && Pair.Value.IsValid()) { Others.Add(Pair.Value->GetNavAgentLocation()); }
    }
    const FVector From = Self.FootCm;
    const auto Ground = [&](const FVector& Hint, FLDLegalGround& Out)
    {
        FVector Surface;
        FLDCompletePath Path;
        return Registry->ResolveWalkableGround(FVector2D(Hint), Surface, nullptr, false)
            && Registry->QueryGround(Revision, Surface, Capsule, Spec.SurfaceId, Out, Failure, QueryError)
            && FVector::DistSquared2D(Out.FootCm, From) > FMath::Square(LDPathSteering::WaypointToleranceCm)
            && Registry->QueryCompletePath(Revision, Out, Home, Capsule, Path, Failure, QueryError);
    };
    FLDLegalGround To;
    if (!LDBodyUnstuck::ChooseDestination(From, Others, {Spec.Members[Slot].HomeCm}, Ground, To)
        || !Body->TeleportTo(LDSpawnPlacement::StandingOrigin(To), Body->GetActorRotation(), false, true))
    {
        Error.Reset();
        return true;
    }
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Walking);
    if (!Mode->RebaseBodyMotion(Ref, Permit.GetBoundary().AtMs, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    StopMotion(Ref.Victim.EntityId);
    // The same return goes on from there with a fresh no-progress clock.
    Returns.Remove(Ref.Victim.EntityId);
    UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_RELOCATED camp=%s slot=%d from=%s to=%s"), *Spec.CampId.ToString(), Slot,
        *From.ToCompactString(), *To.FootCm.ToCompactString());
    bOutMoved = true;
    Error.Reset();
    return true;
}

bool ALDCampDirector::TryReset(int32 Camp, int32 Slot, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    const FLDCampSpec& Spec = State.Lineup(Camp);
    const FLDCombatBodyRef Ref = State.FindCamp(Camp)->Members[Slot].Body;
    double Arrival = 0;
    if (!CampPositiveCm(Content->Get().Parameters.CampResetArrivalRadiusCm, Arrival))
    {
        Error = TEXT("Approved camp reset arrival radius is invalid.");
        return false;
    }
    FMemberRead Self;
    if (!ReadMember(Spec, Ref, Self, Error)) { return false; }
    // HomeProof: true same-surface support within the approved arrival radius of the fixed home.
    const bool bHome = Self.bGrounded && Self.SurfaceId == Spec.SurfaceId
        && FVector::DistSquared2D(Self.FootCm, Spec.Members[Slot].HomeCm) <= Arrival * Arrival;
    // #28 dead end: a return with no legal way home first moves the member to nearby ground with a complete way home, and
    // otherwise resets where it stands, on real support only. A member stranded off its registered support (a ledge or a box
    // top beside the camp, a pier edge under the walking surface) is moved the same way rather than left there for good.
    const FLDCampReturnWatch* Watch = Returns.Find(Ref.Victim.EntityId);
    const bool bDeadEnd = !bHome && Watch && Watch->bDeadEnd && Watch->Epoch == State.FindCamp(Camp)->Members[Slot].ReturnEpoch;
    const bool bInPlace = bDeadEnd && Self.bGrounded;
    if (bInPlace || (bDeadEnd && LDCampStanding::OffSupport(Self.Body, Self.bGrounded)))
    {
        bool bMoved = false;
        if (!RelocateStranded(Spec, Slot, Ref, Self, Permit, bMoved, Error)) { return false; }
        if (bMoved) { return true; }
    }
    if (!bHome && !bInPlace)
    {
        Error.Reset();
        return true;
    }
    FLDCampResetKey Key;
    FLDCombatBodyRead Body;
    if (!State.ReadResetKey(Ref, Key, Error)) { return false; }
    if (!Mode->Combat->ReadCombatBody(Ref, Body))
    {
        Error = TEXT("Combat has no readable state for a returning camp body.");
        return false;
    }
    FLDCampResetInput Input;
    Input.Body = Ref;
    Input.ReturnEpoch = Key.ReturnEpoch;
    Input.HomeFootCm = Spec.Members[Slot].HomeCm;
    Input.bInPlace = bInPlace;
    Input.ExpectedResourceRevision = Body.ResourceRevision;
    Input.ExpectedStateRevision = Body.StateRevision;
    // 游斗: a member that a holder of the agility milestone fought returns with at most its share of HP regained.
    TArray<FGuid> LeashHolders;
    Input.RegainBp = Mode->Combat->LeashRegainBp(State.FindCamp(Camp)->Members[Slot].HostileSources, &LeashHolders);
    if (!LeashHolders.IsEmpty())
    {
        UE_LOG(LogLDWorld, Log, TEXT("LD_MILESTONE_LEASH camp=%s slot=%d holder=%s hp=%s"), *Spec.CampId.ToString(), Slot,
            *LDLog::Id(LeashHolders[0]), *LDLog::P2(Body.HPP2));
    }
    FLDCampResetPrepareResult Prepared = Mode->Combat->PrepareCampReset(Input, Permit);
    if (!Prepared.bAlreadyApplied)
    {
        if (!Prepared.Value.IsSet())
        {
            UE_LOG(LogLDWorld, Verbose, TEXT("LD_CAMP_RESET_DEFERRED camp=%s slot=%d epoch=%llu error=%u %s"),
                *Spec.CampId.ToString(), Slot, Key.ReturnEpoch, uint8(Prepared.Error), *Prepared.Message);
            Error.Reset();
            return true;
        }
        Mode->Combat->ApplyCampReset(MoveTemp(Prepared.Value.GetValue()), Permit);
        // The holders hear of a member that reached home short of its HP.
        FLDCombatBodyRead After;
        if (!LeashHolders.IsEmpty() && Mode->Combat->ReadCombatBody(Ref, After) && After.HPP2 < After.MaxHPP2)
        {
            Mode->Combat->NoteLeashHeld(LeashHolders);
        }
    }
    if (!State.CompleteReset(Key, Mode->GetAuthorityNowSeconds(), Error)) { return false; }
    StopMotion(Ref.Victim.EntityId);
    Returns.Remove(Ref.Victim.EntityId);
    // Only a reset at home ends the stranded hold; another in-place reset keeps it.
    if (bInPlace) { Stranded.Add(Ref.Victim.EntityId); } else { Stranded.Remove(Ref.Victim.EntityId); }
    UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_RESET camp=%s slot=%d life=%u epoch=%llu in_place=%d"),
        *Spec.CampId.ToString(), Slot, Ref.Victim.Life, Key.ReturnEpoch, bInPlace ? 1 : 0);
    return true;
}

bool ALDCampDirector::AdvanceCamps(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    if (bFinalCleared || (AuthorityMode() && AuthorityMode()->IsBrawlMode())) { Error.Reset(); return true; }
    ALDGameMode* Mode = AuthorityMode();
    if (!LeaveBossIfDue(Permit, Error)) { return false; }
#if WITH_DEV_AUTOMATION_TESTS
    if (bEvaluationClearPending && !HasPendingInitialCamps())
    {
        bEvaluationClearPending = false;
        int32 Groups = 0, Members = 0;
        for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
        {
            const int32 Living = State.FindCamp(Camp)->Members.FilterByPredicate([](const FLDCampMemberState& M) { return M.bAlive; }).Num();
            if (Living > 0)
            {
                if (!RetireCampForReset(Camp, Permit, Error)) { return false; }
                ++Groups;
                Members += Living;
            }
            State.DevHoldEmpty(Camp);
            BlockedRefresh.Remove(Camp);
        }
        UE_LOG(LogLDTest, Display, TEXT("LD_EVAL_CAMPS_CLEARED groups=%d members=%d field_t_ms=%lld"), Groups, Members, Mode->GetFieldNowMs());
    }
#endif
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        for (int32 Slot = 0; Slot < State.FindCamp(Camp)->Members.Num(); ++Slot)
        {
            const FLDCampMemberState& Member = State.FindCamp(Camp)->Members[Slot];
            if (Member.bAlive && Member.Brain.Phase == ELDCampBrainPhase::Returning
                && !TryReset(Camp, Slot, Permit, Error))
            {
                return false;
            }
        }
    }
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        if (!State.IsRespawnDue(Camp, Mode->GetFieldNowMs())) { continue; }
        bool bBlocked = false;
        if (!SpawnGroup(Camp, Permit, bBlocked, Error)) { return false; }
        if (!bBlocked)
        {
            BlockedRefresh.Remove(Camp);
            continue;
        }
        // The ticket stays pending on the same camp; refresh retries at its own local placements.
        if (!BlockedRefresh.Contains(Camp))
        {
            UE_LOG(LogLDWorld, Warning, TEXT("LD_CAMP_REFRESH_BLOCKED camp=%s %s"), *State.GetRoster()->Camps[Camp].CampId.ToString(), *Error);
            BlockedRefresh.Add(Camp);
        }
    }
    // APP_SPEC §2.1 老板巡街 summons a Boss still pending at once.
    if (Boss.IsSpawnDue(Mode->GetFieldNowMs(), Mode->HasDaily(ELDDailyModifier::Patrol)))
    {
        bool bBlocked = false;
        if (!SpawnBoss(Permit, bBlocked, Error)) { return false; }
        // A blocked appearance retries at the next boundary on the same waypoint.
        if (bBlocked && !bBossBlockedLogged)
        {
            UE_LOG(LogLDWorld, Warning, TEXT("LD_BOSS_SPAWN_BLOCKED %s"), *Error);
            bBossBlockedLogged = true;
        }
    }
    Error.Reset();
    return true;
}

bool ALDCampDirector::SpawnBoss(const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error)
{
    bBlocked = false;
    ALDGameMode* Mode = AuthorityMode();
    const FLDDemoMonsterDefinition* Monster = nullptr;
    if (!Mode || !Content->FindMonsterByName(Boss.Rules.MonsterId, Monster, Error) || !Monster)
    {
        if (Error.IsEmpty()) { Error = TEXT("The Boss spawn needs the core and its approved monster row."); }
        return false;
    }
    FLDLegalGround Ground;
    if (!FindGround(Boss.Rules.Waypoints[0], Boss.Rules.SurfaceId, TEXT("boss"), {}, Ground, bBlocked, Error)) { return false; }
    if (bBlocked) { return true; }
    ALDCampMemberCharacter* Body = nullptr;
    bool bCommitted = false;
    ON_SCOPE_EXIT { if (!bCommitted && IsValid(Body)) { Body->Destroy(); } };
    if (!CreateBody(Ground, *Monster, TEXT("boss"), Body, Error)) { return false; }
    TArray<FLDCombatBodyRef> Refs;
    if (!Mode->SpawnCampMembers({{Boss.EntityId, Body, Boss.Rules.MonsterId}}, Permit, Refs, Error)) { return false; }
    bCommitted = true;
    if (Refs.Num() != 1 || !Boss.Spawned(Refs[0], Mode->GetFieldNowMs(), Mode->HasDaily(ELDDailyModifier::Patrol)))
    {
        Error = TEXT("Core committed a Boss life that the Boss state refused.");
        return false;
    }
    Bodies.Add(Boss.EntityId, Body);
    Motion.Add(Boss.EntityId, {});
    Body->SetActorHiddenInGame(false);
    Mode->MarkPublicMatchDirty();
    UE_LOG(LogLDWorld, Display, TEXT("LD_BOSS_SPAWN life=%u at_ms=%lld waypoint=%s"), Refs[0].Victim.Life, Mode->GetAuthorityNowMs(),
        *Boss.Rules.Waypoints[0].ToString());
    Error.Reset();
    return true;
}

bool ALDCampDirector::RewardBossKill(const FGuid& Killer, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    FLDContenderLifeRead Life;
    // #198 outer §5: only a contender's last hit is rewarded, under the existing eligibility: a killer already dead by the
    // same step gets nothing. Its 300 XP is the ordinary kill reward of the Boss row; this adds one build reward draw.
    if (!Killer.IsValid() || !Mode->ReadContenderLife(State.GetMatch(), Killer, Life, Error) || Life.Phase != ELDLifePhase::Alive)
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_BOSS_REWARD_SKIPPED killer=%s"), *Killer.ToString());
        Error.Reset();
        return true;
    }
    if (!Mode->Development)
    {
        Error = TEXT("The boss final-mod reward requires the development domain.");
        return false;
    }
    return Mode->PayFieldReward(Killer, LDFieldRewardEvent::Boss, 1, 0, ELDFieldRewardKind::BossKill, Permit, Error);
}

bool ALDCampDirector::LeaveBossIfDue(const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    const int64 FieldMs = Mode->GetFieldNowMs();
    if (!Boss.IsLeaveDue(FieldMs))
    {
        Error.Reset();
        return true;
    }
    const bool bAlive = Boss.Phase == ELDBossPhase::Alive;
    if (bAlive)
    {
        const FGuid Entity = Boss.EntityId;
        if (!Mode->RetireCampBody(Boss.Body, Permit, Error)) { return false; }
        Motion.Remove(Entity);
        if (ALDCampMemberCharacter* Body = Bodies.FindRef(Entity).Get()) { Body->Destroy(); }
        Bodies.Remove(Entity);
    }
    if (!Boss.Leave(FieldMs))
    {
        Error = TEXT("The Boss state refused its due departure.");
        return false;
    }
    Mode->MarkPublicMatchDirty();
    UE_LOG(LogLDWorld, Display, TEXT("LD_BOSS_LEAVE alive=%d field_t_ms=%lld"), bAlive ? 1 : 0, FieldMs);
    Error.Reset();
    return true;
}

bool ALDCampDirector::FindPlacement(const FLDCampSpec& Spec, int32 Slot, const TArray<FVector>& Reserved,
    FLDLegalGround& Out, bool& bBlocked, FString& Error, bool bFallback) const
{
    return FindGround(Spec.Members[Slot].HomeCm, Spec.SurfaceId, FString::Printf(TEXT("camp %s member %d"), *Spec.CampId.ToString(), Slot),
        Reserved, Out, bBlocked, Error, bFallback);
}

bool ALDCampDirector::FindGround(const FVector& HomeCm, FName SurfaceId, const FString& Label, const TArray<FVector>& Reserved,
    FLDLegalGround& Out, bool& bBlocked, FString& Error, bool bFallback) const
{
    bBlocked = false;
    ALDGameMode* Mode = AuthorityMode();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    FCollisionShape Capsule;
    if (!Mode || !Geometry || Geometry->SpawnOffsetsCm.IsEmpty() || !ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Camp placement needs the registered Demo world and its local placement offsets."); }
        return false;
    }
    const double Separation = 2. * Capsule.GetCapsuleRadius();
    TArray<FString> PlacementRefusals;
    // The ordinary local placement offsets, or (bFallback) a deterministic search outwards: the same offsets (home spot
    // excluded) pushed out to 2x, 3x, 4x, 6x and 8x, in that order, each with every check; then, last, the ordinary offsets
    // (home spot included) on legal ground clear of static geometry and of this group's own reserved feet, sharing room with
    // other bodies (bodies ignore pawn collision), so a rest entry's expired hold always stands the group.
    struct FStage { double Scale; bool bShareBodies; };
    static constexpr FStage OrdinaryStages[] = {{1., false}};
    static constexpr FStage FallbackStages[] = {{2., false}, {3., false}, {4., false}, {6., false}, {8., false}, {1., true}};
    const TArrayView<const FStage> Stages = bFallback ? TArrayView<const FStage>(FallbackStages) : TArrayView<const FStage>(OrdinaryStages);
    for (const FStage& Stage : Stages)
    for (const FLDDemoWorldPoint& OffsetPoint : Geometry->SpawnOffsetsCm)
    {
        FVector Offset;
        if (!OffsetPoint.ToVector(Offset, Error)) { return false; }
        // The home spot itself (a zero offset) belongs to the ordinary placement and the last, body-sharing stage only.
        if (bFallback && !Stage.bShareBodies && Offset.SizeSquared2D() < 1.) { continue; }
        // Rules tests: the 2x and 3x rings count as taken (DevBlockedFallbackRings).
        if (bFallback && DevBlockedFallbackRings && !Stage.bShareBodies && Stage.Scale <= 3.)
        {
            PlacementRefusals.Add(FString::Printf(TEXT("scale=%g rules test: ring held"), Stage.Scale));
            continue;
        }
        const double Scale = Stage.Scale;
        const FVector Foot = HomeCm + FVector(Scale * Offset.X, Scale * Offset.Y, 0);
        FLDLegalGround Ground;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        FString GroundError;
        if (!Registry->QueryGround(Registry->Revision(), Foot, Capsule, SurfaceId, Ground, Failure, GroundError))
        {
            PlacementRefusals.Add(FString::Printf(TEXT("foot={%s} ground=%s"),*Foot.ToString(),*GroundError));
            if (IsCampWorldFault(Failure))
            {
                Error = GroundError;
                return false;
            }
            continue;
        }
        // Bodies ignore pawn collision, so local placement keeps every current registered body apart explicitly.
        const FVector Origin = LDSpawnPlacement::StandingOrigin(Ground);
        const bool StaticBlocked=LDSpawnPlacement::OverlapsStatic(*GetWorld(), Origin, Capsule);
        const bool ReservedBlocked=Reserved.ContainsByPredicate([&](const FVector& Other)
            { return FVector::DistSquared2D(Other, Foot) < Separation * Separation; });
        bool bClear = !StaticBlocked && !ReservedBlocked;
        FString OccupantName;
        for (TActorIterator<ALDCharacter> It(GetWorld()); bClear && !Stage.bShareBodies && It; ++It)
        {
            FLDCombatBodyRef Occupant;
            bClear = It->IsActorBeingDestroyed() || !Mode->ReadBodyRef(**It, Occupant)
                || FVector::DistSquared2D(It->GetCharacterMovement()->GetActorFeetLocation(), Foot) >= Separation * Separation;
            if (!bClear) { OccupantName=It->GetName()+TEXT(" ")+It->GetCharacterMovement()->GetActorFeetLocation().ToString(); }
        }
        if (bClear)
        {
            if (bFallback) { DevLastFallbackScale = Stage.bShareBodies ? 0. : Scale; }
            Out = MoveTemp(Ground);
            Error.Reset();
            return true;
        }
        PlacementRefusals.Add(FString::Printf(TEXT("foot={%s} origin={%s} static=%d reserved=%d occupant=%s"),
            *Foot.ToString(),*Origin.ToString(),StaticBlocked,ReservedBlocked,*OccupantName));
    }
    bBlocked = true;
    UE_LOG(LogLDWorld,Display,TEXT("LD_CAMP_PLACEMENT_DIAGNOSTIC %s home={%s} capsule=%g/%g %s"),
        *Label,*HomeCm.ToString(),Capsule.GetCapsuleRadius(),Capsule.GetCapsuleHalfHeight(),*FString::Join(PlacementRefusals,TEXT(" | ")));
    Error = FString::Printf(TEXT("SpawnBlocked: %s has no clear local placement."), *Label);
    return true;
}

bool ALDCampDirector::SpawnGroup(int32 Camp, const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error, bool bFallback)
{
    bBlocked = false;
    ALDGameMode* Mode = AuthorityMode();
    FCollisionShape Capsule;
    if (!Mode || !ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Camp spawn needs the core and the approved monster."); }
        return false;
    }
    // App Spec §5: the whole group stands as the lineup of the field segment of this spawn moment (an Elite or Ancient
    // camp as its stand-in tier before its tier opens, LDCampGrowth::StandInTier), like its growth stage.
    const uint8 Segment = LDCampGrowth::FieldSegment(Content->Get().Parameters, Mode->GetFieldNowMs());
    // One independent draw per tier pool; a blocked retry keeps the pending draw, so it consumes no new numbers.
    TArray<FName> Selected;
    TArray<int32> Draw;
    if (State.FindCamp(Camp)->PendingSpecies.IsEmpty())
    {
        for (const FLDCampSpeciesPool& Pool : State.GetRoster()->Lineup(Camp, Segment).Pools)
        { Draw.Add(SpeciesRandom.RandRange(0, Pool.Species.Num() - 1)); }
    }
    else { Draw.SetNumZeroed(State.Lineup(Camp).Pools.Num()); }
    if (!State.SelectSpecies(Camp, Segment, Draw, Selected, Error)) { return false; }
    const FLDCampSpec& Spec = State.Lineup(Camp);
    // Spec §11.2: each High, Upper, Elite or Ancient spawn may carry one affix. It is drawn
    // first because the teambuild affix decides whether the reserved last slot spawns.
    const int64 AffixRoll = SpeciesRandom.RandRange(0, 9999);
    const int32 AffixPick = SpeciesRandom.RandRange(0, LDPacing::CampAffixes - 1);
    const ELDCampAffix Affix = bTestField ? ELDCampAffix::None
        : LDPacing::RollAffix(Content->Get().Parameters, !LDCampGrowth::CarriesAffix(Spec.Tier), AffixRoll, AffixPick);
    // Camp cards: Mid, High, Upper, Elite and Ancient spawns carry their tier's count of distinct camp cards, drawn after
    // the affix from the same stream.
    TArray<FLDCampCard> Cards;
    if (!bTestField && !LDCampGrowth::RollCards(Content->Get(), Spec.Tier, SpeciesRandom, Cards, Error)) { return false; }
    const bool bTeambuildSlot = !Spec.Members.IsEmpty() && Spec.Members.Last().bTeambuild;
    const int32 SlotCount = Spec.Members.Num() - (bTeambuildSlot && Affix != ELDCampAffix::Teambuild ? 1 : 0);
    // Each slot wears its tier pool's draw (a High or Upper camp's teambuild member too); an Elite or Ancient teambuild member
    // wears its fixed High species.
    TArray<FName> SlotSpecies;
    TArray<const FLDDemoMonsterDefinition*> SlotMonsters;
    for (int32 Slot = 0; Slot < SlotCount; ++Slot)
    {
        const FLDDemoMonsterDefinition* SlotMonster = nullptr;
        const FName Species = Spec.MemberSpecies(Slot, Selected);
        if (Species.IsNone() || !Content->FindMonsterByName(Species, SlotMonster, Error) || !SlotMonster)
        {
            if (Error.IsEmpty()) { Error = TEXT("Camp spawn has no approved species for a member's tier pool."); }
            return false;
        }
        SlotSpecies.Add(Species);
        SlotMonsters.Add(SlotMonster);
    }
    TArray<FLDLegalGround> Grounds;
    TArray<FVector> Reserved;
    for (int32 Slot = 0; Slot < SlotCount; ++Slot)
    {
        FLDLegalGround Ground;
        if (!FindPlacement(Spec, Slot, Reserved, Ground, bBlocked, Error, bFallback)) { return false; }
        if (bBlocked) { return true; }
        Reserved.Add(Ground.FootCm);
        Grounds.Add(MoveTemp(Ground));
    }
    TArray<ALDCampMemberCharacter*> Spawned;
    bool bCommitted = false;
    ON_SCOPE_EXIT
    {
        if (!bCommitted)
        {
            for (ALDCampMemberCharacter* Prepared : Spawned)
            {
                if (IsValid(Prepared)) { Prepared->Destroy(); }
            }
        }
    };
    for (int32 Slot = 0; Slot < SlotCount; ++Slot)
    {
        ALDCampMemberCharacter* Body = nullptr;
        const bool bCreated = CreateBody(Grounds[Slot], *SlotMonsters[Slot],
            FString::Printf(TEXT("camp %s member %d"), *Spec.CampId.ToString(), Slot), Body, Error);
        if (Body) { Spawned.Add(Body); }
        if (!bCreated) { return false; }
    }
    // #97: the whole group takes the growth stage of this spawn moment and keeps it for these lives (test dummies: stage 0).
    const uint8 Stage = bTestField ? 0 : LDCampGrowth::Stage(Content->Get().Parameters, Mode->GetFieldNowMs());
    TArray<FLDCampMemberSpawn> Requests;
    for (int32 Slot = 0; Slot < Spawned.Num(); ++Slot)
    {
        Requests.Add({State.FindCamp(Camp)->Members[Slot].EntityId, Spawned[Slot], SlotSpecies[Slot], Stage, Affix, false, Cards});
    }
    TArray<FLDCombatBodyRef> Refs;
    if (!Mode->SpawnCampMembers(Requests, Permit, Refs, Error)) { return false; }
    bCommitted = true;
    if (!State.CommitSpawn(Camp, Refs, Mode->GetAuthorityNowSeconds(), Error))
    {
        Error = TEXT("Core committed camp lives that camp bookkeeping refused: ") + Error;
        return false;
    }
    CampAffixes.Add(Spec.CampId, Affix);
    for (int32 Slot = 0; Slot < Spawned.Num(); ++Slot)
    {
        MemberAffixes.Add(Refs[Slot].Victim.EntityId, Affix);
        MemberCards.Add(Refs[Slot].Victim.EntityId, Cards);
        Bodies.Add(Refs[Slot].Victim.EntityId, Spawned[Slot]);
        Motion.Add(Refs[Slot].Victim.EntityId, {});
        Spawned[Slot]->SetActorHiddenInGame(false);
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_SPAWN camp=%s generation=%u members=%d life=%u stage=%u tier=%u affix=%s at=%.3f"),
        *Spec.CampId.ToString(), State.FindCamp(Camp)->Generation, Spawned.Num(), Refs[0].Victim.Life, uint32(Stage),
        uint32(Spec.Tier), LDPacing::AffixId(Affix), Mode->GetAuthorityNowSeconds());
    Error.Reset();
    return true;
}

bool ALDCampDirector::CreateBody(const FLDLegalGround& Ground, const FLDDemoMonsterDefinition& Monster, const FString& Label,
    ALDCampMemberCharacter*& Out, FString& Error, bool* OutUnstable)
{
    Out = nullptr;
    if (OutUnstable) { *OutUnstable = false; }
    FCollisionShape Capsule;
    if (!ULDMapRegistry::ContentCapsule(*Content, Capsule, Error)) { return false; }
    const FVector Origin = LDSpawnPlacement::StandingOrigin(Ground);
    const FTransform Transform(FRotator::ZeroRotator, Origin);
    auto* Body = GetWorld()->SpawnActorDeferred<ALDCampMemberCharacter>(ALDCampMemberCharacter::StaticClass(), Transform,
        this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Body)
    {
        Error = TEXT("Camp body allocation failed.");
        return false;
    }
    Out = Body;
    Body->SetActorHiddenInGame(true);
    if (!Body->PrepareMonster(*Content, Monster, Error)) { return false; }
    Body->FinishSpawning(Transform);
    if (!IsValid(Body) || Body->IsActorBeingDestroyed())
    {
        Error = TEXT("Camp body failed native construction.");
        return false;
    }
    auto* Movement = Body->GetCharacterMovement();
    Movement->SetComponentTickEnabled(false);
    Movement->SetMovementMode(MOVE_Walking);
    Movement->FindFloor(Body->GetActorLocation(), Movement->CurrentFloor, false, nullptr);
    Movement->SetBaseFromFloor(Movement->CurrentFloor);
    const ULDMapRegistry* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Movement->CurrentFloor.IsWalkableFloor() || !Registry
        || !Registry->IsRegisteredSupport(Movement->CurrentFloor.HitResult.GetComponent(), Ground.Floor.Get())
        || !Body->GetActorLocation().Equals(Origin, .000001))
    {
        Error = FString::Printf(TEXT("Prepared body does not occupy its registered placement: %s walkable=%d floor=%s expected=%s location=%s origin=%s deltaXY=%.9f deltaZ=%.9f floorDist=%.9f penetrating=%d."),
            *Label, Movement->CurrentFloor.IsWalkableFloor(), *GetNameSafe(Movement->CurrentFloor.HitResult.GetComponent()),
            *GetPathNameSafe(Ground.Floor.Get()), *Body->GetActorLocation().ToString(), *Origin.ToString(),
            FVector::Dist2D(Body->GetActorLocation(),Origin),Body->GetActorLocation().Z-Origin.Z,
            Movement->CurrentFloor.GetDistanceToFloor(),Movement->CurrentFloor.HitResult.bStartPenetrating);
        if (OutUnstable) { *OutUnstable = true; }
        return false;
    }
    Error.Reset();
    return true;
}

void ALDCampDirector::EndMatch()
{
    for (const auto& Pair : Bodies)
    {
        if (ALDCampMemberCharacter* Body = Pair.Value.Get()) { Body->Destroy(); }
    }
    Bodies.Reset();
    Motion.Reset();
    Returns.Reset();
    Stranded.Reset();
    BlockedRefresh.Reset();
    bEvaluationClearPending = false;
    bTestField = false;
    BossPathRefusal.Reset();
    BossPathRetryAt = 0;
    Boss = {};
    CampAffixes.Reset();
    MemberAffixes.Reset();
    MemberCards.Reset();
    PeddlerEntity.Invalidate();
    PeddlerBody = {};
    RestDummyBodies.Reset();
    AuditPointsPaid.Reset();
    bBossBlockedLogged = false;
    BossSequence = 0;
    NextInitialCamp = MAX_int32;
    bRestFrozen = false;
    bRestTraining = false;
    InitialBatchFrame = MAX_uint64;
    PreparedFieldSegment = 0;
    RestEntry.End();
    FieldExit.End();
    bFieldExitReady = false;
    PendingTrainees.Reset();
    State.End();
    Content.Reset();
}

FLDBossMusicView ALDCampDirector::BossMusicView(int64 NowMs, const FVector& Listener) const
{
    FLDBossMusicView Out;
    if (Boss.Phase == ELDBossPhase::Alive && !bRestFrozen && Boss.Music.IsPlayingAt(NowMs))
    {
        if (const ALDCampMemberCharacter* Body = Bodies.FindRef(Boss.EntityId).Get())
        {
            if (!Listener.ContainsNaN()
                && FVector::DistSquared(Listener, Body->GetActorLocation()) < FMath::Square(FLDBossMusicView::OuterRadiusCm))
            {
                Out = Boss.Music;
                Out.Generation = State.GetMatch().Generation;
                Out.PositionCm = Body->GetActorLocation();
            }
        }
    }
    return Out;
}

bool ALDCampDirector::AppendObservedFacts(const FLDMatchContext& Match, const FLDCombatBodyRef& Body,
    FLDObservedPublicFacts& InOut, FString& Error) const
{
    if (!State.IsActive() || Match != State.GetMatch())
    {
        Error = TEXT("Observed camp facts were requested for another match.");
        return false;
    }
    // D26: the Boss publishes only its creature identity; it has no camp cue.
    if (Boss.IsBody(Body))
    {
        if (InOut.CreatureId != 0 && InOut.CreatureId != Boss.Rules.CreatureId)
        {
            Error = TEXT("Observed Boss facts conflict with another producer.");
            return false;
        }
        InOut.CreatureId = Boss.Rules.CreatureId;
        Error.Reset();
        return true;
    }
    // Phase 2B: a rest dummy shows the creature it wears, named as the owner's sandbag.
    if (RestDummyBodies.Contains(Body))
    {
        const FLDDemoMonsterDefinition* Monster = Content->Get().Monsters.FindByPredicate(
            [](const FLDDemoMonsterDefinition& M) { return M.Tier == ELDDemoCampTier::Low; });
        InOut.CreatureId = Monster ? Monster->NativeId : 0;
        InOut.bRestDummy = true;
        Error.Reset();
        return true;
    }
    // Spec §11.3: the dealer shows the creature it wears and its own name.
    if (PeddlerBody.IsValid() && Body == PeddlerBody)
    {
        const FLDDemoMonsterDefinition* Monster = Content->Get().Monsters.FindByPredicate(
            [](const FLDDemoMonsterDefinition& M) { return M.Tier == ELDDemoCampTier::Low; });
        InOut.CreatureId = Monster ? Monster->NativeId : 0;
        InOut.bPeddler = true;
        Error.Reset();
        return true;
    }
    if (!State.AppendObservedFacts(Body, InOut, Error)) { return false; }
    // Spec §11.2: a member's affix shows before its name.
    InOut.CampAffix = uint8(MemberAffixes.FindRef(Body.Victim.EntityId));
    // Its camp cards show beside the affix.
    if (const TArray<FLDCampCard>* Cards = MemberCards.Find(Body.Victim.EntityId))
    {
        for (const FLDCampCard& Card : *Cards)
        {
            const FLDDemoCardDefinition* Definition = nullptr;
            if (!Content->FindCardByName(Card.CardId, Definition, Error) || !Definition)
            {
                if (Error.IsEmpty()) { Error = TEXT("A camp member carries a card outside the approved catalog."); }
                return false;
            }
            InOut.CampCards.Add(Definition->NativeId);
            if (Card.Element != ELDDemoElement::None) { InOut.CampCardElement = uint8(Card.Element); }
        }
    }
    return true;
}

bool ALDCampDirector::SpawnPeddler(FName CampAnchor, double AngleRad, double OffsetCm, const FLDGameplayWritePermit& Permit,
    bool& bBlocked, FString& Error)
{
    bBlocked = false;
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const FLDMapBinding* Anchor = Registry ? Registry->Resolve(CampAnchor, Registry->Generation) : nullptr;
    // The dealer wears the first Low-tier species of the approved content; its HP and speed are its own (EXPLORE.Peddler*).
    const FLDDemoMonsterDefinition* Monster = Content->Get().Monsters.FindByPredicate(
        [](const FLDDemoMonsterDefinition& M) { return M.Tier == ELDDemoCampTier::Low; });
    if (!Mode || !Anchor || !Monster)
    {
        Error = TEXT("The dealer needs the core, its camp anchor and an approved Low-tier body.");
        return false;
    }
    if (!PeddlerEntity.IsValid()) { PeddlerEntity = FGuid::NewGuid(); }
    // The planned offset spot, else the camp anchor, else the same distance in the other directions around the anchor.
    TArray<FVector> Spots;
    FLDPeddlerPlan::Spots(Anchor->Position, AngleRad, OffsetCm, Spots);
    FLDLegalGround Ground;
    for (const FVector& Spot : Spots)
    {
        if (!FindGround(Spot, Anchor->Surface, TEXT("peddler"), {}, Ground, bBlocked, Error)) { return false; }
        if (!bBlocked) { break; }
    }
    // Every spot is taken: not a fault. The caller tries again on a later step of the dealer's window.
    if (bBlocked) { return true; }
    ALDCampMemberCharacter* Body = nullptr;
    bool bCommitted = false;
    ON_SCOPE_EXIT { if (!bCommitted && IsValid(Body)) { Body->Destroy(); } };
    if (!CreateBody(Ground, *Monster, TEXT("peddler"), Body, Error)) { return false; }
    FLDCampMemberSpawn Spawn{PeddlerEntity, Body, FName(*Monster->Id), 0, ELDCampAffix::None, true};
    TArray<FLDCombatBodyRef> Refs;
    if (!Mode->SpawnCampMembers({Spawn}, Permit, Refs, Error)) { return false; }
    bCommitted = true;
    if (Refs.Num() != 1)
    {
        Error = TEXT("Core committed a dealer life the dealer did not request.");
        return false;
    }
    PeddlerBody = Refs[0];
    PeddlerSurface = Anchor->Surface;
    Bodies.Add(PeddlerEntity, Body);
    Motion.Add(PeddlerEntity, {});
    Body->SetActorHiddenInGame(false);
    UE_LOG(LogLDWorld, Display, TEXT("LD_PEDDLER_SPAWN camp=%s life=%u at_ms=%lld"), *CampAnchor.ToString(), Refs[0].Victim.Life,
        Mode->GetAuthorityNowMs());
    Error.Reset();
    return true;
}

bool ALDCampDirector::RetirePeddler(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    if (!PeddlerBody.IsValid()) { Error.Reset(); return true; }
    ALDGameMode* Mode = AuthorityMode();
    if (!Mode->RetireCampBody(PeddlerBody, Permit, Error)) { return false; }
    Motion.Remove(PeddlerEntity);
    if (ALDCampMemberCharacter* Body = Bodies.FindRef(PeddlerEntity).Get()) { Body->Destroy(); }
    Bodies.Remove(PeddlerEntity);
    PeddlerBody = {};
    Mode->MarkPublicMatchDirty();
    UE_LOG(LogLDWorld, Display, TEXT("LD_PEDDLER_LEAVE at_ms=%lld"), Mode->GetAuthorityNowMs());
    Error.Reset();
    return true;
}

bool ALDCampDirector::SpawnRestDummy(const FGuid& Holder, const FLDLegalGround& Ground, const FLDGameplayWritePermit& Permit,
    FLDCombatBodyRef& Out, bool& bOutRefused, FString& Error)
{
    Out = {};
    bOutRefused = false;
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    // The sandbag wears the first Low-tier species of the approved content, like the dealer; it never acts.
    const FLDDemoMonsterDefinition* Monster = Content->Get().Monsters.FindByPredicate(
        [](const FLDDemoMonsterDefinition& M) { return M.Tier == ELDDemoCampTier::Low; });
    if (!Mode || !Mode->Combat || !Monster || !Holder.IsValid())
    {
        Error = TEXT("The rest dummy needs the core, Combat, its owner and an approved Low-tier body.");
        return false;
    }
    ALDCampMemberCharacter* Body = nullptr;
    bool bCommitted = false;
    ON_SCOPE_EXIT { if (!bCommitted && IsValid(Body)) { Body->Destroy(); } };
    bool bUnstable = false;
    if (!CreateBody(Ground, *Monster, TEXT("rest_dummy"), Body, Error, &bUnstable))
    {
        if (!bUnstable) { return false; }
        // An optional sandbag that would slide off its ground (a ledge or step edge) is never a fault of the match: the
        // prepared body goes (scope exit) and the owner's rest places it elsewhere on a later retry.
        UE_LOG(LogLDWorld, Display, TEXT("LD_REST_DUMMY_REFUSED owner=%s at=%s %s"), *LDLog::Id(Holder), *LDLog::Cm(Ground.FootCm), *Error);
        bOutRefused = true;
        Error.Reset();
        return true;
    }
    const FGuid Entity = FGuid::NewGuid();
    FLDCampMemberSpawn Spawn{Entity, Body, FName(*Monster->Id), 0, ELDCampAffix::None, false};
    TArray<FLDCombatBodyRef> Refs;
    if (!Mode->SpawnCampMembers({Spawn}, Permit, Refs, Error)) { return false; }
    bCommitted = true;
    if (Refs.Num() != 1 || !Mode->Combat->MarkRestDummy(Refs[0], Holder, Permit, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Core committed a rest dummy life the camp owner did not request."); }
        return false;
    }
    Out = Refs[0];
    RestDummyBodies.Add(Out);
    Bodies.Add(Entity, Body);
    Body->SetActorHiddenInGame(false);
    Error.Reset();
    return true;
}

bool ALDCampDirector::SpringRestDummy(const FLDCombatBodyRef& Ref, const FLDLegalGround& Home, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    ALDGameMode* Mode = AuthorityMode();
    ALDCampMemberCharacter* Body = RestDummyBodies.Contains(Ref) ? Bodies.FindRef(Ref.Victim.EntityId).Get() : nullptr;
    auto* Movement = Body ? Body->GetCharacterMovement() : nullptr;
    if (!Mode || !Body || !Movement)
    {
        Error = TEXT("Only a standing rest dummy springs back home.");
        return false;
    }
    // A blocked spring waits for the next reset rather than faulting the rest.
    if (!Body->TeleportTo(LDSpawnPlacement::StandingOrigin(Home), Body->GetActorRotation(), false, true)) { Error.Reset(); return true; }
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Walking);
    return Mode->RebaseBodyMotion(Ref, Permit.GetBoundary().AtMs, ELDCommitPhase::RespawnsAndWorld, Error);
}

bool ALDCampDirector::RetireRestDummy(const FLDCombatBodyRef& Ref, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!CheckPermit(Permit, ELDCommitPhase::RespawnsAndWorld, Error)) { return false; }
    if (!RestDummyBodies.Contains(Ref)) { Error.Reset(); return true; }
    ALDGameMode* Mode = AuthorityMode();
    if (!Mode->RetireCampBody(Ref, Permit, Error)) { return false; }
    if (ALDCampMemberCharacter* Body = Bodies.FindRef(Ref.Victim.EntityId).Get()) { Body->Destroy(); }
    Bodies.Remove(Ref.Victim.EntityId);
    RestDummyBodies.Remove(Ref);
    Error.Reset();
    return true;
}

bool ALDCampDirector::ReadRestDummyFoot(const FLDCombatBodyRef& Ref, FVector& OutFootCm) const
{
    const ALDCampMemberCharacter* Body = RestDummyBodies.Contains(Ref) ? Bodies.FindRef(Ref.Victim.EntityId).Get() : nullptr;
    const UCharacterMovementComponent* Movement = Body ? Body->GetCharacterMovement() : nullptr;
    if (!Movement) { return false; }
    OutFootCm = Movement->GetActorFeetLocation();
    return true;
}

bool ALDCampDirector::ProcessPeddler(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!PeddlerBody.IsValid()) { Error.Reset(); return true; }
    ALDGameMode* Mode = AuthorityMode();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Mode || !Mode->Combat || !Mode->Vision || !Registry)
    {
        Error = TEXT("The dealer needs Combat, vision and the registered world.");
        return false;
    }
    FMemberRead Self;
    if (!ReadBody(PeddlerSurface, PeddlerBody, Self, Error)) { return false; }
    // Spec §11.3: it runs from the nearest contender it sees.
    TArray<LDAirdrop::FCandidate> Feet;
    Mode->Combat->ReadLivingContenderFeet(Feet);
    const LDAirdrop::FCandidate* Nearest = nullptr;
    double NearestDistance = MAX_dbl;
    for (const LDAirdrop::FCandidate& Foot : Feet)
    {
        const double Distance = FVector::DistSquared2D(Foot.FootCm, Self.FootCm);
        if (Distance < NearestDistance && Mode->Vision->TraceSight(Self.FootCm, Foot.FootCm, Registry->Revision()) == ELDSightResult::Visible)
        {
            Nearest = &Foot;
            NearestDistance = Distance;
        }
    }
    const FGuid Entity = PeddlerBody.Victim.EntityId;
    if (!Nearest)
    {
        StopMotion(Entity);
        Error.Reset();
        return true;
    }
    const FVector Away = (Self.FootCm - Nearest->FootCm).GetSafeNormal2D();
    const FVector Goal = Self.FootCm + (Away.IsNearlyZero() ? FVector(1, 0, 0) : Away) * 800.;
    FMotion& Track = Motion.FindOrAdd(Entity);
    if (Track.bActive && FVector::DistSquared2D(Track.Goal, Goal) <= FMath::Square(CampReplanShiftCm)) { Error.Reset(); return true; }
    FMotion Planned;
    FString PlanError;
    if (PlanPath(Self, PeddlerSurface, Goal, Mode->GetAuthorityNowSeconds(), Planned, PlanError)) { Track = MoveTemp(Planned); }
    else { StopMotion(Entity); }
    Error.Reset();
    return true;
}

bool ALDCampDirector::RewardPeddlerKill(const FGuid& Killer, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    FLDContenderLifeRead Life;
    if (!Killer.IsValid() || !Mode->ReadContenderLife(State.GetMatch(), Killer, Life, Error) || Life.Phase != ELDLifePhase::Alive)
    {
        Error.Reset();
        return true;
    }
    return Mode->PayFieldReward(Killer, LDFieldRewardEvent::Peddler, 1, 0, ELDFieldRewardKind::PeddlerOffer, Permit, Error);
}

bool ALDCampDirector::PayAffixClear(ELDCampAffix Affix, ELDDemoCampTier Tier, FName CampId, const FGuid& Clearer,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* Mode = AuthorityMode();
    FLDContenderLifeRead Life;
    if (Affix == ELDCampAffix::None || !Clearer.IsValid() || !Mode->ReadContenderLife(State.GetMatch(), Clearer, Life, Error))
    {
        Error.Reset();
        return true;
    }
    const auto& P = Content->Get().Parameters;
    const uint64 Serial = uint64(State.FindCamp(State.GetRoster()->Camps.IndexOfByPredicate([&CampId](const FLDCampSpec& S) { return S.CampId == CampId; }))->Generation);
    const FName Event = LDFieldRewardEvent::CampAffix(Affix, CampId);
    UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_AFFIX_CLEAR camp=%s affix=%s owner=%s"), *CampId.ToString(), LDPacing::AffixId(Affix), *Clearer.ToString());
    switch (Affix)
    {
    case ELDCampAffix::Overtime:
        // Its attack speed is the whole affix; the clear pays nothing extra.
        return true;
    case ELDCampAffix::Teambuild:
        // Its +50% XP is paid on every member kill (LDGrowthDirector).
        return true;
    case ELDCampAffix::Fridge:
        return Mode->PayFieldReward(Clearer, Event, Serial, 0, ELDFieldRewardKind::FridgeOffer, Permit, Error);
    case ELDCampAffix::Bonus:
        return Mode->PayFieldReward(Clearer, Event, Serial, 0, ELDFieldRewardKind::BonusOffer, Permit, Error);
    case ELDCampAffix::Layoff:
        // Its stacking attack is the whole affix; the clear pays nothing extra.
        return true;
    case ELDCampAffix::Audit:
    {
        int32& Paid = AuditPointsPaid.FindOrAdd(Clearer);
        if (Paid >= P.Affix.AuditSkillPointsMax) { return true; }
        ++Paid;
        return Mode->PayFieldReward(Clearer, Event, Serial, 0, ELDFieldRewardKind::BuildCardOffer, Permit, Error);
    }
    default:
        return true;
    }
}
