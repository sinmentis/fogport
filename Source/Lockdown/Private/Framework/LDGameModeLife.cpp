#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Combat/LDCombatBagBlocker.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Core/LDLog.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDNativeMotionTypes.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDCombatElements.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDCampDirector.h"
#include "World/LDSpawnPlacement.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"

// Life ending, return and protection semantics extracted from the d70211a ALDGameMode::EndContenderLife /
// ReturnDueContenders, retargeted to the Demo life ledger, the ten-anchor placement and authority milliseconds.

namespace LDGameModeLifeDetail
{
    bool IsSpawnBlocked(const FString& Error) { return Error.StartsWith(TEXT("SpawnBlocked")); }
    // While a final respawn is blocked its spawn choice stays open at least this long past the latest retry.
    constexpr int64 BlockedChoiceHoldMs = 1000;
}

int32 ALDGameMode::PhaseOrder(ELDCommitPhase Phase)
{
    switch (Phase)
    {
    case ELDCommitPhase::Motion: return 0;
    case ELDCommitPhase::Session: return 1;
    case ELDCommitPhase::Actions: return 2;
    case ELDCommitPhase::Effects: return 3;
    case ELDCommitPhase::DeathsAndRewards: return 4;
    case ELDCommitPhase::RespawnsAndWorld: return 5;
    case ELDCommitPhase::Transactions: return 6;
    case ELDCommitPhase::Capture: return 7;
    case ELDCommitPhase::Close: return 8;
    default: return INDEX_NONE;
    }
}

bool ALDGameMode::ExecuteAuthorityPhase(ALDCombatDirector& Driver, ELDCommitPhase Phase,
    TFunctionRef<bool(const FLDGameplayWritePermit&)> Execute, FString& Error)
{
    static const TCHAR* const PhaseScopes[] = { TEXT("LDPhase_Session"), TEXT("LDPhase_Motion"), TEXT("LDPhase_Actions"),
        TEXT("LDPhase_Effects"), TEXT("LDPhase_DeathsAndRewards"), TEXT("LDPhase_RespawnsAndWorld"), TEXT("LDPhase_Transactions"),
        TEXT("LDPhase_Capture"), TEXT("LDPhase_Close"), TEXT("LDPhase_Publish") };
    static_assert(UE_ARRAY_COUNT(PhaseScopes) == uint8(ELDCommitPhase::Publish) + 1);
    TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(PhaseScopes[uint8(Phase)]);
    const bool Initializing = MatchPhase == ELDMatchPhase::Starting && Phase == ELDCommitPhase::RespawnsAndWorld;
    if (Combat != &Driver || !HasAuthority() || ActiveWritePermit || (!bAuthorityStepOpen && !Initializing))
    {
        Error = TEXT("Authority phase has no driver-owned step or attempted a reentrant write.");
        return false;
    }
    if (!Initializing)
    {
        const int32 Order = PhaseOrder(Phase);
        if (Order == INDEX_NONE)
        {
            Error = FString::Printf(TEXT("Authority phase %u has no wired provider."), uint32(Phase));
            return false;
        }
        if (bSettlementStep && Phase != ELDCommitPhase::DeathsAndRewards && Phase != ELDCommitPhase::Close)
        {
            Error = TEXT("A settlement boundary only retries owed rewards and then closes.");
            return false;
        }
        const ELDCommitPhase First = bSettlementStep ? ELDCommitPhase::DeathsAndRewards : ELDCommitPhase::Motion;
        if (Phase == First ? bAuthorityPhaseExecuted
            : (!bAuthorityPhaseExecuted || Order <= PhaseOrder(LastAuthorityPhase)))
        {
            Error = TEXT("Authority phases run once each, Motion (or a settlement's DeathsAndRewards) first, then in contract order.");
            return false;
        }
    }
    const FLDGameplayWritePermit Permit(*this, AuthorityBoundary, Phase, GateRevision);
    TGuardValue<const FLDGameplayWritePermit*> Scope(ActiveWritePermit, &Permit);
    if (ValidateWritePermit(Permit, Phase) != ELDCommitReject::None)
    {
        Error = TEXT("Authority phase has a closed or stale write gate.");
        return false;
    }
    if (!Execute(Permit)) { return false; }
    if (!Initializing)
    {
        bAuthorityPhaseExecuted = true;
        LastAuthorityPhase = Phase;
        if (Phase == ELDCommitPhase::Motion)
        {
            for (const auto& Pair : Lives)
            {
                if (Pair.Value.Phase == ELDLifePhase::Alive && Pair.Value.CompletedMotionStep != AuthorityStep.StepSerial)
                {
                    Error = TEXT("Native motion did not cover every registered live body.");
                    return false;
                }
            }
            AuthorityNowSeconds = AuthorityStep.EndServerSeconds;
            AuthorityNowMs = AuthorityBoundary.AtMs;
        }
    }
    return true;
}

bool ALDGameMode::FinishAuthorityStep(ALDCombatDirector& Driver, FString& Error)
{
    // Close may lock the unique result inside this step; the step still completes its boundary.
    const bool bClosedHere = bResultLocked && LastAuthorityPhase == ELDCommitPhase::Close;
    if (Combat != &Driver || !bAuthorityStepOpen || ActiveWritePermit
        || (!IsGameplayWriteOpen(MatchContext) && !bClosedHere)
        || !bAuthorityPhaseExecuted || PhaseOrder(LastAuthorityPhase) < PhaseOrder(ELDCommitPhase::Actions)
        || (bSettlementStep && LastAuthorityPhase != ELDCommitPhase::Close))
    {
        Error = TEXT("Cannot finish a missing, active or closed authority step.");
        return false;
    }
    // A settlement boundary integrates no time, so no body has native motion to complete.
    for (const auto& Pair : Lives)
    {
        if (!bSettlementStep && Pair.Value.Phase == ELDLifePhase::Alive && Pair.Value.CompletedMotionStep != AuthorityStep.StepSerial)
        {
            Error = TEXT("A registered live body has not completed native motion for this step.");
            return false;
        }
    }
    AuthorityNowSeconds = AuthorityStep.EndServerSeconds;
    AuthorityNowMs = AuthorityBoundary.AtMs;
    bAuthorityStepOpen = false;
    bSettlementStep = false;
    return PublishAuthorityClock(Error);
}

ALDPlayerController* ALDGameMode::FindContenderController(const FGuid& ContenderId) const
{
    if (!ContenderId.IsValid()) { return nullptr; }
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.Session == ContenderId) { return Pair.Key.Get(); }
    }
    return nullptr;
}

bool ALDGameMode::IsContenderProtected(const FGuid& ContenderId) const
{
    const auto* Life = Lives.Find(ContenderId);
    return Life && Life->Kind == ELDVictimKind::Contender && Life->Phase == ELDLifePhase::Alive
        && (AuthorityNowMs < Life->ProtectedUntilMs || IsContenderParked(ContenderId));
}

int64 ALDGameMode::NextLifeDueMs() const
{
    int64 Due = MAX_int64;
    for (const auto& Pair : Lives)
    {
        const auto& Life = Pair.Value;
        if (Life.Kind != ELDVictimKind::Contender) { continue; }
        const int64 At = Life.Phase == ELDLifePhase::Alive ? Life.ProtectedUntilMs
            : Life.Phase == ELDLifePhase::Dead ? Life.RespawnAtMs : 0;
        if (At > AuthorityNowMs) { Due = FMath::Min(Due, At); }
    }
    // P4-B: a disconnect's settlement window ends on its exact boundary.
    for (const auto& Pair : ParkAtMs)
    {
        if (Pair.Value > AuthorityNowMs) { Due = FMath::Min(Due, Pair.Value); }
    }
    return Due;
}

bool ALDGameMode::PublishEligibility(const FLDGameplayWritePermit& Permit, const FLDCaptureEligibilityEvent& Event, FString& Error)
{
    const ELDCommitReject Reject = PublishCaptureEligibility(Permit, Event);
    if (Reject != ELDCommitReject::None)
    {
        Error = FString::Printf(TEXT("Capture refused life fact %u of %s (reject %u)."), uint32(Event.Change),
            *Event.Body.Victim.EntityId.ToString(), uint32(Reject));
        return false;
    }
    Error.Reset();
    return true;
}

void ALDGameMode::NotifyLife(const FLDCombatBodyRef& Body, ELDLifeChange Change, uint64 LifeRevision, int64 AtMs)
{
    FLDLifeNotice Notice;
    Notice.Match = MatchContext;
    Notice.Body = Body;
    Notice.Change = Change;
    Notice.LifeRevision = LifeRevision;
    Notice.OccurredAtMs = AtMs;
    NotifyLifeCommitted(Notice);
    if (Body.Victim.Kind != ELDVictimKind::Contender || (Change != ELDLifeChange::Joined && Change != ELDLifeChange::Respawned)) { return; }
    const FLDLifeRecord* Spawned = Lives.Find(Body.Victim.EntityId);
    if (!Spawned || Spawned->Body != Body || !Spawned->Actor.IsValid()) { return; }
    ForEachBodyFxViewer(Body, *Spawned->Actor.Get(), [Foot = Spawned->MotionLastFoot](ALDPlayerController& Recipient)
    { Recipient.ClientPlayerSpawnFx(Foot); });
}

void ALDGameMode::ShowPlayerDashFx(const ALDCharacter& Actor, const FVector& Direction)
{
    FLDCombatBodyRef Body;
    if (!ReadBodyRef(Actor, Body) || Body.Victim.Kind != ELDVictimKind::Contender) { return; }
    ForEachBodyFxViewer(Body, Actor, [Centre = Actor.GetActorLocation(), Direction](ALDPlayerController& Recipient)
    {
        Recipient.ClientPlayerDashFx(Centre, Direction);
    });
}

void ALDGameMode::ShowPlayerWallImpact(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, const FVector& Contact)
{
    if (Body.Victim.Kind != ELDVictimKind::Contender) { return; }
    ForEachBodyFxViewer(Body, Actor, [&Contact](ALDPlayerController& Recipient)
    {
        Recipient.ClientBodyHitFx(ELDObservedBodyHitFx::PlayerWallImpact, Contact, FGuid(), 0, 0);
    });
}

void ALDGameMode::ShowBodyHitFx(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, ELDObservedBodyHitFx Kind, const FGuid& ConsumedFlight)
{
    ForEachBodyFxViewer(Body, Actor, [this, &Body, &ConsumedFlight, Kind, Centre = Actor.GetActorLocation()](ALDPlayerController& Recipient)
    {
        const bool bOwn = Recipient.OwnerState.ContenderId == Body.Victim.EntityId;
        FGuid Handle;
        uint32 Epoch = 0;
        if (!bOwn && Vision) { Vision->FindObservedHandle(Recipient, Body, Handle, Epoch); }
        if (ConsumedFlight.IsValid() && Vision && Vision->SendConsumedImpact(Recipient, ConsumedFlight, Centre, Handle, Epoch, bOwn ? Body.Victim.Life : 0)) { return; }
        Recipient.ClientBodyHitFx(Kind, Centre, Handle, Epoch, bOwn ? Body.Victim.Life : 0);
    });
}

void ALDGameMode::ForEachBodyFxViewer(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, TFunctionRef<void(ALDPlayerController&)> Show)
{
    const ULDMapRegistry* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Recipient = Pair.Key.Get();
        const FLDContenderRecord& Member = Pair.Value;
        if (!Recipient || Member.Kind != ELDContenderKind::Human || Member.bLeft || Member.bDisconnected) { continue; }
        if (Member.Session != Body.Victim.EntityId)
        {
            const FLDLifeRecord* Viewer = Lives.Find(Member.Session);
            if (!Viewer || Viewer->Phase != ELDLifePhase::Alive || !Viewer->Actor.IsValid() || !Vision || !Registry
                || Combat->IsHiddenFrom(Member.Session, Body)
                || Vision->TraceObservation(ALDCombatDirector::FootOf(*Viewer->Actor.Get()), Actor, Registry->Revision()) != ELDSightResult::Visible)
            { continue; }
        }
        Show(*Recipient);
    }
}

bool ALDGameMode::KillCauseOf(const FLDCommittedDeath& Fact, ELDKillCause& OutCause, FGuid& OutCredit, FString& Error) const
{
    OutCause = ELDKillCause::Unowned;
    OutCredit.Invalidate();
    const FGuid& Victim = Fact.Key.Victim.EntityId;
    if (Fact.CreditOwner.IsValid() && Fact.CreditOwner != Victim)
    {
        for (const auto& Pair : Contenders)
        {
            if (Pair.Value.Session == Fact.CreditOwner)
            {
                OutCredit = Fact.CreditOwner;
                OutCause = ELDKillCause::Contender;
                Error.Reset();
                return true;
            }
        }
    }
    if (Fact.SourceBodyAtRelease.Victim.Kind == ELDVictimKind::CampMember)
    {
        // The killer's tier outlives its body through the persistent Combat record.
        const auto* Record = Combat ? Combat->FindRecord(Fact.SourceBodyAtRelease.Victim.EntityId) : nullptr;
        const FLDDemoMonsterDefinition* Monster = nullptr;
        if (!Record || !DemoContent || !DemoContent->FindMonsterByName(Record->MonsterAtLife(Fact.SourceBodyAtRelease.Victim.Life), Monster, Error))
        {
            if (Error.IsEmpty()) { Error = TEXT("A camp kill has no recorded monster definition."); }
            return false;
        }
        OutCause = LDCapture::CampKillCause(Monster->Tier);
    }
    Error.Reset();
    return true;
}

void ALDGameMode::ReleaseConsumedMotion()
{
    for (auto& Pair : Lives)
    {
        auto& Life = Pair.Value;
        if (Life.NativeMotion.IsEmpty()) { continue; }
        const auto& Last = Life.NativeMotion.Last();
        Life.MotionAckStep = Last->Step.StepSerial;
        Life.MotionAckSequence = Last->ThroughSequence;
        Life.NativeMotion.Reset();
    }
}

void ALDGameMode::CloseCombatMatch(const FLDMatchClosed& Closed)
{
    if (Closed.Match != MatchContext) { return; }
    // The gate is already closed: cancel only, no movement, cost or effect is committed here.
    for (const auto& Pair : Contenders)
    {
        if (auto* Controller = Pair.Key.Get(); Controller && Controller->Navigation)
        { Controller->Navigation->EndLifeOrders(ELDOrderCancelReason::MatchClosed); }
    }
    if (Combat) { Combat->EndMatchActions(); }
}

bool ALDGameMode::ResetCombatMatch(const FLDMatchReset& Reset, FString& Error)
{
    if (Reset.Old != MatchContext || !Reset.New.IsValid())
    {
        Error = TEXT("Combat reset names a match other than the one being retired.");
        return false;
    }
#if WITH_DEV_AUTOMATION_TESTS
    DevPeaceful.Reset();
    DevInvulnerable.Reset();
    DevRestoreResearchSpeed();
    for (const auto& Pair : Contenders)
    {
        if (auto* PC = Pair.Key.Get())
        {
            PC->bDevPeaceful = false;
            PC->bDevInvulnerable = false;
        }
    }
#endif
    for (const auto& Pair : Contenders)
    {
        auto* Controller = Pair.Key.Get();
        if (!Controller) { continue; }
        // The controller outlives the match while the authority clock restarts at 0: its orders and order book
        // (watermark, idempotency window, activation throttle) end with the old match.
        if (Controller->Navigation) { Controller->Navigation->ResetMatch(); }
        // A new-generation empty view replaces the old match's projection on the owner.
        FLDCombatOwnerView Cleared;
        Cleared.Generation = Reset.New.Generation;
        Controller->CombatView = Cleared;
        Controller->CombatReceipts.Clear();
        if (Controller->IsLocalController()) { Controller->OnRep_CombatView(); }
        Controller->ForceNetUpdate();
    }
    // The core keeps only contender lives across a reset; camp lives belong to the old match.
    for (auto It = Lives.CreateIterator(); It; ++It)
    {
        if (It.Value().Kind == ELDVictimKind::CampMember) { It.RemoveCurrent(); }
    }
    Error.Reset();
    return true;
}

FLDProtectionReceipt ALDGameMode::EndProtectionForAggressiveIntent(AController& Caller, const FLDMatchContext& Match,
    const FLDCombatBodyRef& Body, const FLDAggressiveIntent& Intent, const FLDGameplayWritePermit& Permit)
{
    FLDProtectionReceipt Receipt;
    Receipt.Generation = MatchContext.Generation;
    Receipt.Body = Body;
    Receipt.Request = Intent.Request;
    const auto Permission = ValidateWritePermit(Permit, ELDCommitPhase::Actions);
    if (Permission != ELDCommitReject::None) { Receipt.Reason = Permission; return Receipt; }
    if (Match != MatchContext) { Receipt.Reason = ELDCommitReject::StaleMatch; return Receipt; }
    auto* Controller = Cast<ALDPlayerController>(&Caller);
    const auto* Record = Controller ? Contenders.Find(Controller) : nullptr;
    auto* Life = Lives.Find(Body.Victim.EntityId);
    if (!Record || Record->Session != Body.Victim.EntityId || Body.Victim.Kind != ELDVictimKind::Contender
        || !Life || Life->Kind != ELDVictimKind::Contender)
    {
        Receipt.Reason = ELDCommitReject::NotAuthority;
        return Receipt;
    }
    if (Life->Phase != ELDLifePhase::Alive || Life->Life != Body.Victim.Life || Life->Body != Body)
    {
        Receipt.Reason = ELDCommitReject::StaleLife;
        return Receipt;
    }
    Receipt.LifeRevision = Life->Revision;
    Receipt.Reason = ELDCommitReject::None;
    if (AuthorityNowMs >= Life->ProtectedUntilMs)
    {
        Receipt.Outcome = ELDProtectionOutcome::NotProtected;
        return Receipt;
    }
    if (Life->Revision == MAX_uint64)
    {
        Receipt.Reason = ELDCommitReject::CounterExhausted;
        return Receipt;
    }
    FLDCaptureEligibilityEvent Ended;
    Ended.Body = Body;
    Ended.Change = ELDCaptureEligibilityChange::ProtectionEnded;
    FString Error;
    if (!FLDCaptureEventTime::FromMs(AuthorityNowMs, Ended.Time, Error) || !PublishEligibility(Permit, Ended, Error))
    {
        // The life and capture domains disagree about this protected body: an authority fault, not a refusal.
        FaultAuthority(Error);
        Receipt.Reason = ELDCommitReject::AuthorityFault;
        return Receipt;
    }
    // Removal is final for this life: a later action rejection never restores it.
    Life->ProtectedUntilMs = 0;
    ++Life->Revision;
    Receipt.LifeRevision = Life->Revision;
    Receipt.Outcome = ELDProtectionOutcome::Removed;
    Receipt.bProtectionRemoved = true;
    SyncOwner(Controller);
    NotifyLife(Body, ELDLifeChange::ProtectionEnded, Life->Revision, AuthorityNowMs);
    UE_LOG(LogLDMatch, Display, TEXT("LD_PROTECTION_REMOVED contender=%s life=%u intent=%u"),
        *Body.Victim.EntityId.ToString(), Body.Victim.Life, uint32(Intent.Kind));
    return Receipt;
}

bool ALDGameMode::ExpireProtections(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Session) != ELDCommitReject::None)
    {
        Error = TEXT("Protection expiry requires the current Session permit.");
        return false;
    }
    TArray<FGuid> Expired;
    for (const auto& Pair : Lives)
    {
        const auto& Life = Pair.Value;
        if (Life.Kind == ELDVictimKind::Contender && Life.Phase == ELDLifePhase::Alive
            && Life.ProtectedUntilMs != 0 && Life.ProtectedUntilMs <= AuthorityNowMs)
        {
            Expired.Add(Pair.Key);
        }
    }
    Expired.Sort();
    for (const FGuid& Id : Expired)
    {
        auto& Life = Lives.FindChecked(Id);
        if (Life.Revision == MAX_uint64)
        {
            Error = TEXT("Life revision exhausted at protection expiry.");
            return false;
        }
        // Half-open: the protection ends exactly at its deadline, which the driver made a boundary.
        FLDCaptureEligibilityEvent Ended;
        Ended.Body = Life.Body;
        Ended.Change = ELDCaptureEligibilityChange::ProtectionEnded;
        if (!FLDCaptureEventTime::FromMs(Life.ProtectedUntilMs, Ended.Time, Error) || !PublishEligibility(Permit, Ended, Error))
        {
            return false;
        }
        const int64 EndedAtMs = Life.ProtectedUntilMs;
        Life.ProtectedUntilMs = 0;
        ++Life.Revision;
        if (auto* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
        NotifyLife(Life.Body, ELDLifeChange::ProtectionEnded, Life.Revision, EndedAtMs);
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::EndContenderLife(const FLDCommittedDeath& Fact, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Life = Lives.Find(Fact.Key.Victim.EntityId);
    if (ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None || !Combat || !DemoContent
        || Fact.Key.Victim.Kind != ELDVictimKind::Contender || !Life || Life->Kind != ELDVictimKind::Contender
        || Life->Phase != ELDLifePhase::Alive || Life->Life != Fact.Key.Victim.Life || Life->Body != Fact.VictimBody)
    {
        Error = TEXT("A locked contender death must end exactly its current living body.");
        return false;
    }
    int64 RespawnAt = 0;
    // #198: a rest life has no field eligibility; it stands up again at once at its shared-room seat.
    // Spec §10.4: a field death waits 6 + 0.5 x level s; a final life waits TURF.RespawnSec, without limit (App Spec §2.2).
    const bool bRestLife = RestLives.Contains(Fact.Key.Victim.EntityId);
    const FGuid Id = Fact.Key.Victim.EntityId;
    const bool bFinal = !bRestLife && Showdown.bStarted;
    const FLDGrowthBuild* DeadBuild = Development ? Development->FindBuild(Id) : nullptr;
    const auto* TestMode = Cast<ALDVFXTestGameMode>(this);
    const bool bTestDummy = TestMode && TestMode->IsDummy(Id);
    // 淫人王: a field death waits BRAWL.RespawnSec, or stays down (the round's last seconds, the deciding round's last life).
    const bool bBrawlField = bBrawlMatch && !bRestLife;
    const int64 WaitMs = bTestDummy ? ALDVFXTestGameMode::DummyRespawnWaitMs : bRestLife ? 0 : bBrawlField ? Brawl.GetRules().RespawnMs : bFinal
        ? ShowdownRules.RespawnMs
        : TestMode ? TestMode->PracticeRespawnWaitMs(Id, FieldRespawnWaitMs(DeadBuild ? DeadBuild->Level : 1))
        : FieldRespawnWaitMs(DeadBuild ? DeadBuild->Level : 1);
    if (Life->Revision == MAX_uint64 || (!bRestLife && WaitMs <= 0)
        || !LDMatchLifecycle::AddDurationMs(AuthorityNowMs, WaitMs, RespawnAt, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Life revision exhausted or no approved respawn wait at death."); }
        return false;
    }
    FLDCaptureEligibilityEvent Died;
    Died.Body = Fact.VictimBody;
    Died.Change = ELDCaptureEligibilityChange::Died;
    Died.DeathKey = Fact.Key;
    if (!FLDCaptureEventTime::FromMs(Fact.OccurredAtMs, Died.Time, Error)
        || !KillCauseOf(Fact, Died.KillCause, Died.CreditContender, Error))
    {
        return false;
    }
    const bool bTrendingDeath = !bRestLife && LeaderNotice.IsTrending(Id);
    if (Died.KillCause == ELDKillCause::Contender)
    {
        Died.Assisters = Fact.Assisters;
        const ELDCombatSourceKind Kind = Fact.ReleasedSource.Kind;
        if (Kind == ELDCombatSourceKind::Basic || Kind == ELDCombatSourceKind::Learned || Kind == ELDCombatSourceKind::Innate)
        { Died.KillSource = Fact.ReleasedSource; }
        Died.KillReaction = Fact.FatalReaction < LDCombatReactionCount ? Fact.FatalReaction : 0;
        if (bTrendingDeath) { Died.CreatureName = TEXT("leader_bounty"); }
    }
    else if(Fact.SourceBodyAtRelease.Victim.Kind==ELDVictimKind::CampMember)
    {
        const auto* Source=Combat->FindRecord(Fact.SourceBodyAtRelease.Victim.EntityId);
        const auto* Name=Source?DemoContent->Get().Display.FindByPredicate([&](const auto& Row){return FName(*Row.Id)==Source->MonsterAtLife(Fact.SourceBodyAtRelease.Victim.Life);}):nullptr;
        if(!Name){Error=TEXT("Monster death notice has no approved creature name.");return false;}
        Died.CreatureName=Name->NameText;
    }
    if (!bRestLife && !PublishEligibility(Permit, Died, Error))
    {
        return false;
    }
    if (bBrawlField && !NoteBrawlDeath(Fact, Life->MotionLastFoot, Died)) { RespawnAt = 0; }
    auto* Controller = FindContenderController(Fact.Key.Victim.EntityId);
    // 接盘 on a field objective: a holder of the physique top tier takes a share of the progress of a contender he killed
    // inside the open mini flag or arena.
    if (!bRestLife && !bFinal && !bBrawlMatch && Died.KillCause == ELDKillCause::Contender && Died.CreditContender.IsValid()
        && Combat->MilestoneTierOf(Died.CreditContender, ELDMilestoneStat::Physique) >= LDMilestones::TopTier)
    {
        if (Objective.NoteTakeover(Id, Died.CreditContender, Life->MotionLastFoot, DemoContent->Get().Parameters.Milestone.TakeoverSprayBp))
        {
            ++ObjectiveTakeovers.FindOrAdd(Died.CreditContender);
            if (ALDPlayerController* Killer = FindContenderController(Died.CreditContender)) { SyncOwner(Killer); }
        }
        bPublicMatchDirty = true;
    }
    // TURF.DeliverKillAdvanceSec: a carrier reading at a gate who kills a contender standing in it advances his read.
    if (bFinal && Died.KillCause == ELDKillCause::Contender && Died.CreditContender.IsValid())
    {
        NoteDeliveryKill(Died.CreditContender, Id, Life->MotionLastFoot);
    }
    // Orders and unreleased actions die with the life; released independent effects keep running.
    if (Controller) { Controller->Navigation->EndLifeOrders(); }
    Combat->RemoveRegisteredBody(Life->Body);
    Life->Phase = ELDLifePhase::Dead;
    Life->RetiredThroughLife = Life->Life;
    ++Life->Revision;
    Life->ProtectedUntilMs = 0;
    Life->RespawnAtMs = RespawnAt;
    Life->RespawnDurationMs = RespawnAt > 0 ? WaitMs : 0;
    // The respawn instant is public (FLDPublicMatchView::Respawns).
    bPublicMatchDirty = true;
    if (bRestLife) { PendingPhasePlacement.Add(Fact.Key.Victim.EntityId); }
    // Spec §10.4: a field death chooses its next spot among the drawn candidates on the death screen.
    // App Spec §2.2: a final death chooses among the route respawns the same way.
    if (!TestMode && !bRestLife && !bBrawlMatch && RespawnAt > 0) { OpenSpawnChoice(Id, Life->Life, Fact.OccurredAtMs, RespawnAt); }
    // Spec §10.4: a trending contender's death pays its killer and assisters the bounty (latched before LeaderDied clears LeaderNotice).
    if (bTrendingDeath)
    {
        BountyDeaths.Add(Fact.Key);
        // Phase 2D: the pool this run saved latches with the death; the killer takes it (BountyPointsOf).
        BountyPools.Add(Fact.Key, BountyPoolOf(Id));
    }
    Life->Body = {};
    if (auto* Body = Life->Actor.Get())
    {
        const UCharacterMovementComponent* Movement = Body->GetCharacterMovement();
        const FVector Floor = Movement->GetActorFeetLocation();
        const FVector Normal = Movement->CurrentFloor.IsWalkableFloor()
            ? Movement->CurrentFloor.HitResult.ImpactNormal : FVector::UpVector;
        FVector Away = FVector::ZeroVector;
        const FLDLifeRecord* SourceLife = Lives.Find(Fact.SourceBodyAtRelease.Victim.EntityId);
        if (SourceLife && SourceLife != Life && SourceLife->Life == Fact.SourceBodyAtRelease.Victim.Life)
        {
            const ALDCharacter* Source = SourceLife->Actor.Get();
            Away = (Floor - (Source ? Source->GetActorLocation() : SourceLife->MotionLastFoot)).GetSafeNormal2D();
        }
        if (Controller && Controller->GetPawn() == Body) { Controller->UnPossess(); }
        Body->Destroy();
        if (ALDGameState* Public = GetGameState<ALDGameState>()) { Public->MulticastPlayerDeathFx(Floor, Normal, Away); }
    }
    Life->Actor.Reset();
    if (Controller) { SyncOwner(Controller); }
    // A rest life stands up again at once and has no death banner, so it gets no recap.
    if (!bRestLife) { SendDeathRecap(Fact); }
    NotifyLife(Fact.VictimBody, ELDLifeChange::Died, Life->Revision, Fact.OccurredAtMs);
    // Killer (credit owner), fatal source and assisters are appended after the original fields (docs/DEVELOPMENT.md).
    FString Assisters;
    for (const FGuid& Assister : Fact.Assisters) { Assisters += (Assisters.IsEmpty() ? TEXT("") : TEXT(",")) + LDLog::Id(Assister); }
    UE_LOG(LogLDMatch, Display, TEXT("LD_DEATH_RECEIPT contender=%s life=%u respawn_at_ms=%lld t=%lld killer=%s cause=%s fatal=%s fatal_body=%s assisters=%s no_reward=%s victim_level=%u"),
        *Fact.Key.Victim.EntityId.ToString(), Fact.Key.Victim.Life, RespawnAt, Fact.OccurredAtMs, *LDLog::Id(Fact.CreditOwner),
        *LDLog::EnumName(Died.KillCause), *LDLog::Source(Fact.ReleasedSource), *LDLog::Id(Fact.SourceBodyAtRelease.Victim.EntityId),
        Assisters.IsEmpty() ? TEXT("-") : *Assisters, *LDLog::EnumName(Fact.RewardBasis.NoRewardReason),
        uint32(Fact.RewardBasis.VictimLevelAtDeath));
    Error.Reset();
    return true;
}

bool ALDGameMode::EndCampMemberLife(const FLDCommittedDeath& Fact, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Life = Lives.Find(Fact.Key.Victim.EntityId);
    if (ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None || !Combat
        || Fact.Key.Victim.Kind != ELDVictimKind::CampMember || !Life || Life->Kind != ELDVictimKind::CampMember
        || Life->Phase != ELDLifePhase::Alive || Life->Life != Fact.Key.Victim.Life || Life->Body != Fact.VictimBody
        || Life->Revision == MAX_uint64)
    {
        Error = TEXT("A locked camp death must end exactly its current living member.");
        return false;
    }
    // The camp owner destroys its actor after consuming the fact; Core only retires the combat life.
    Combat->RemoveRegisteredBody(Life->Body);
    Life->Phase = ELDLifePhase::Dead;
    Life->RetiredThroughLife = Life->Life;
    ++Life->Revision;
    Life->Body = {};
    Life->Actor.Reset();
    UE_LOG(LogLDMatch, Log, TEXT("LD_CAMP_DEATH member=%s life=%u monster=%s t=%lld killer=%s fatal=%s no_reward=%s"),
        *LDLog::Id(Fact.Key.Victim.EntityId), Fact.Key.Victim.Life, *Fact.RewardBasis.RewardDefinitionId.ToString(), Fact.OccurredAtMs,
        *LDLog::Id(Fact.CreditOwner), *LDLog::Source(Fact.ReleasedSource), *LDLog::EnumName(Fact.RewardBasis.NoRewardReason));
    Error.Reset();
    return true;
}

bool ALDGameMode::RetireCampBody(const FLDCombatBodyRef& Body, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Life = Lives.Find(Body.Victim.EntityId);
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Combat
        || Body.Victim.Kind != ELDVictimKind::CampMember || !Life || Life->Kind != ELDVictimKind::CampMember
        || Life->Phase != ELDLifePhase::Alive || Life->Body != Body || Life->Revision == MAX_uint64)
    {
        Error = TEXT("A camp body leaves the field only as exactly its current living member.");
        return false;
    }
    // #198 outer §5 (the Boss leaving): its own unsettled effects end with the life; there is no death, kill credit or
    // reward. The camp owner destroys its actor after this.
    Combat->RetireBodyForPhase(Body);
    Life->Phase = ELDLifePhase::Dead;
    Life->RetiredThroughLife = Life->Life;
    ++Life->Revision;
    Life->Body = {};
    Life->Actor.Reset();
    // The next camp generation can spawn at this boundary. A closed life cannot carry its motion into the new one.
    if (!Life->NativeMotion.IsEmpty())
    {
        Life->MotionAckStep = Life->NativeMotion.Last()->Step.StepSerial;
        Life->MotionAckSequence = Life->NativeMotion.Last()->ThroughSequence;
        Life->NativeMotion.Reset();
    }
    UE_LOG(LogLDMatch, Log, TEXT("LD_CAMP_BODY_RETIRED member=%s life=%u"), *LDLog::Id(Body.Victim.EntityId), Body.Victim.Life);
    Error.Reset();
    return true;
}

void ALDGameMode::BeginLifeMotion(FLDLifeRecord& Life, const FLDCombatBodyRef& Ref, ALDCharacter& Body)
{
    auto* Movement = Body.GetCharacterMovement();
    Life.MotionStreamId = FGuid::NewGuid();
    Life.MotionBody = Ref;
    Life.MotionThroughSequence = 0;
    Life.MotionAckStep = 0;
    Life.MotionAckSequence = 0;
    Life.MotionLastFoot = Movement->GetActorFeetLocation();
    Life.MotionGrounded = true;
    Life.MotionFloor = Movement->CurrentFloor.HitResult.GetComponent();
    // A body committed inside a step did not exist during that step's Motion phase.
    Life.CompletedMotionStep = bAuthorityStepOpen ? AuthorityStep.StepSerial : 0;
}

bool ALDGameMode::RebaseBodyMotion(const FLDCombatBodyRef& Body, int64 AtMs, ELDCommitPhase Phase, FString& Error)
{
    FLDLifeRecord* Life = Lives.Find(Body.Victim.EntityId);
    ALDCharacter* Actor = Life ? Life->Actor.Get() : nullptr;
    UCharacterMovementComponent* Movement = Actor ? Actor->GetCharacterMovement() : nullptr;
    if (!Life || Life->MotionBody != Body || !Movement)
    {
        Error = TEXT("A moved body has no live motion stream to continue.");
        return false;
    }
    Movement->FindFloor(Actor->GetActorLocation(), Movement->CurrentFloor, false);
    Movement->SetBaseFromFloor(Movement->CurrentFloor);
    // The next native batch starts where the body now stands, with the support the capture will read there.
    Life->MotionLastFoot = Movement->GetActorFeetLocation();
    if (Combat) { Combat->ForgetCrossingFoot(Body.Victim.EntityId); }
    if (ArenaFenceFor(Body)) { Objective.NoteArenaEntry(Body.Victim.EntityId, Life->MotionLastFoot); }
    Life->MotionGrounded = Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor();
    Life->MotionFloor = Life->MotionGrounded ? Movement->CurrentFloor.HitResult.GetComponent() : nullptr;
    // A teleport is a discontinuity: presence changes at this boundary, never along the gap.
    const FGuid Contender = Body.Victim.EntityId;
    if (Body.Victim.Kind == ELDVictimKind::Contender && CaptureTracks.Contains(Contender) && CaptureReducer.IsActive()
        && CaptureReducer.IsCommittedAliveBody(Life->Body))
    {
        FLDCaptureEventTime At;
        At.Seconds = AuthorityStep.EndServerSeconds;
        At.BucketMs = AtMs;
        if (!RejudgeCapturePresence(Contender, Life->Body, Life->MotionLastFoot, {Life->MotionGrounded, Life->MotionFloor}, At,
            Phase, Error))
        { return false; }
    }
    Actor->ForceNetUpdate();
    Error.Reset();
    return true;
}

bool ALDGameMode::PlaceContenderBody(const FGuid& Contender, uint32 ProposedLife, const FLDGameplayWritePermit& Permit,
    FLDPlacedBody& Out, FString& Error, const FLDPlacementTarget& Target)
{
    Out = {};
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    auto* Life = Lives.Find(Contender);
    auto* Controller = FindContenderController(Contender);
    FCollisionShape Capsule;
    if (!Registry || !DemoContent || !Life || Life->Kind != ELDVictimKind::Contender || !Controller
        || Controller->GetPawn() || ProposedLife == 0 || ProposedLife != Life->Life + 1
        || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Placement requires a registered bodiless contender and its next life."); }
        return false;
    }
    if (Life->SpawnForLife != ProposedLife)
    {
        if (Life->SpawnSequence == MAX_uint64) { Error = TEXT("Spawn request sequence exhausted."); return false; }
        ++Life->SpawnSequence;
        Life->SpawnForLife = ProposedLife;
    }
    // The first body fixes the contender's public identity slot: its position in the locked start roster.
    if (Life->PresentationSlot == MAX_uint8)
    {
        const int32 Slot = RosterOrder.IndexOfByKey(Contender);
        if (Slot == INDEX_NONE || Slot >= LDMatchLifecycle::RosterLimit(IsVFXTestMode()))
        {
            Error = TEXT("A placed contender has no public identity slot in the locked roster.");
            return false;
        }
        // There are eight authored looks. In a full test field only the final two dummies share a look.
        Life->PresentationSlot = uint8(FMath::Min(Slot, ALDCharacter::ContenderPresentations - 1));
    }
    // A repeated request for the same life replays the original anchor instead of drawing again.
    const FLDSpawnRequestKey Request{MatchContext, Contender, ProposedLife, Life->SpawnSequence};
    TSharedPtr<const FLDSpawnSelection> Selection;
    Out.Contender = Contender;
    Out.Life = ProposedLife;
    Out.Controller = Controller;
    FRotator SpawnRotation = FRotator::ZeroRotator;
    if (const auto* TestMode = Cast<ALDVFXTestGameMode>(this))
    {
        const APlayerStart* Start = TestMode->SpawnFor(Contender);
        const FLDMapBinding* Site = Start ? Registry->Resolve(Start->PlayerStartTag, Registry->Generation) : nullptr;
        if (!Site) { Error = TEXT("The contender's VFX test spawn is unavailable."); return false; }
        SpawnRotation.Yaw = Start->GetActorRotation().Yaw;
        // P4-C 好友斗牛: a practice human stands again where his body fell (its start when that ground is taken).
        bool bReserved = false;
        if (TestMode->RespawnsInPlace(Contender) && !Life->MotionLastFoot.IsZero())
        {
            bReserved = Registry->ReserveSpawnAt(Request, Life->MotionLastFoot, Site->Surface, Capsule, Permit, Out.Reservation, Error);
            if (!bReserved) { Error.Reset(); }
        }
        if (!bReserved && !Registry->ReserveSpawnAt(Request, Site->Position, Site->Surface, Capsule, Permit, Out.Reservation, Error))
        { return false; }
    }
    else if (Target.Kind == FLDPlacementTarget::EKind::Exact)
    {
        if (!Registry->ReserveSpawnAt(Request, Target.FootCm, Target.Surface, Capsule, Permit, Out.Reservation, Error))
        {
            return false;
        }
    }
    else
    {
        const bool bSelected = Target.Kind == FLDPlacementTarget::EKind::Anchor
            ? Registry->SelectSpawnAnchor(Request, Target.Anchor, Permit, Selection, Error)
            : Registry->DrawSpawnAnchor(Request, SpawnRandom, Permit, Selection, Error);
        if (!bSelected || !Registry->ReserveSpawnPlacement(Selection, Capsule, Permit, Out.Reservation, Error))
        {
            return false;
        }
    }
    const FTransform Transform(SpawnRotation, Out.Reservation->BodyOrigin());
    auto* Body = GetWorld()->SpawnActorDeferred<ALDCharacter>(ALDCharacter::StaticClass(), Transform,
        Controller, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Body)
    {
        Error = TEXT("Prepared body allocation failed.");
        ReleasePlacedBody(Out);
        return false;
    }
    Out.Body = Body;
    Body->SetReplicates(false);
    Body->SetActorHiddenInGame(true);
    Body->SetActorTickEnabled(false);
    Body->PresentationKey = Life->PresentationSlot;
    if (!Body->ConfigureDemoMovement(*DemoContent, Error))
    {
        ReleasePlacedBody(Out);
        return false;
    }
    auto* Movement = Body->GetCharacterMovement();
    // PostInitializeComponents otherwise starts walking before we can check the reserved spawn transform.
    const bool bRunWithoutController = Movement->bRunPhysicsWithNoController;
    Movement->bRunPhysicsWithNoController = false;
    Body->FinishSpawning(Transform);
    if (!IsValid(Body))
    {
        Error = TEXT("Prepared body failed native construction.");
        ReleasePlacedBody(Out);
        return false;
    }
    Movement->bRunPhysicsWithNoController = bRunWithoutController;
    Movement->SetComponentTickEnabled(false);
    const FVector BeforeWalking = Body->GetActorLocation();
    Movement->SetMovementMode(MOVE_Walking);
    Movement->FindFloor(Body->GetActorLocation(), Movement->CurrentFloor, false, nullptr);
    Movement->SetBaseFromFloor(Movement->CurrentFloor);
    const FVector Delta = Body->GetActorLocation() - Out.Reservation->BodyOrigin();
    // Entering walking may adjust the native capsule's floor gap on a ramp.
    // Construction must still start at the reservation and walking must keep its XY and support.
    const bool bOnSupport = BeforeWalking.Equals(Out.Reservation->BodyOrigin(), .000001)
        && Movement->CurrentFloor.IsWalkableFloor() && !Movement->CurrentFloor.HitResult.bStartPenetrating
        && Registry->IsRegisteredSupport(Movement->CurrentFloor.HitResult.GetComponent(), Out.Reservation->Ground().Floor.Get());
    // 2026-12-20 accelerated telemetry: on a raised platform's edge entering walking settled the body 1.1 cm aside and 14.5 cm
    // up on its own registered support, which faulted the whole match. A settle on that support within a step (a few cm
    // aside, at most the step height up or down) is the same spawn; anything further is still a broken spawn.
    constexpr double SettleAsideCm = 5.;
    const bool bExact = FVector2D(Delta).IsNearlyZero(.000001) && FMath::Abs(Delta.Z) <= UCharacterMovementComponent::MAX_FLOOR_DIST;
    const bool bSettled = !bExact && FVector2D(Delta).Size() <= SettleAsideCm && FMath::Abs(Delta.Z) <= FMath::Max(Movement->MaxStepHeight, 0.f);
    if (bOnSupport && bSettled)
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_SPAWN_SETTLED contender=%s life=%u reserved=%s delta=(%.3f,%.3f,%.3f)"),
            *LDLog::Id(Contender), ProposedLife, *Out.Reservation->BodyOrigin().ToString(), Delta.X, Delta.Y, Delta.Z);
    }
    if (!bOnSupport || !(bExact || bSettled))
    {
        // A player's bag or wall standing on the spawn is a temporary obstruction, not a broken spawn: the life stays Dead
        // and the same placement is retried at the next boundary.
        if (Cast<ALDCombatBagBlocker>(Movement->CurrentFloor.HitResult.GetActor()))
        {
            Error = FString::Printf(TEXT("SpawnBlocked: a placed bag stands on the spawn of contender=%s life=%u at %s."),
                *LDLog::Id(Contender), ProposedLife, *Out.Reservation->BodyOrigin().ToString());
            ReleasePlacedBody(Out);
            return false;
        }
        Error = FString::Printf(TEXT("Prepared body does not occupy its registered support: contender=%s life=%u walkable=%d penetrating=%d floor=%s expected_floor=%s reserved=%s before_walking=%s delta=(%.9f,%.9f,%.9f)."),
            *LDLog::Id(Contender), ProposedLife, Movement->CurrentFloor.IsWalkableFloor(), Movement->CurrentFloor.HitResult.bStartPenetrating,
            *GetPathNameSafe(Movement->CurrentFloor.HitResult.GetComponent()), *GetPathNameSafe(Out.Reservation->Ground().Floor.Get()),
            *Out.Reservation->BodyOrigin().ToString(), *BeforeWalking.ToString(), Delta.X, Delta.Y, Delta.Z);
        ReleasePlacedBody(Out);
        return false;
    }
    Error.Reset();
    return true;
}

void ALDGameMode::ReleasePlacedBody(FLDPlacedBody& Placed)
{
    if (auto* Body = Placed.Body.Get()) { Body->Destroy(); }
    Placed.Body.Reset();
    if (Placed.Reservation)
    {
        FString CleanupError;
        auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
        if (!Registry || !Registry->ReleaseSpawnReservation(Placed.Reservation, CleanupError))
        {
            UE_LOG(LogLDMatch, Error, TEXT("LD_SPAWN_PREPARE_CLEANUP_FAILED %s"), *CleanupError);
        }
        Placed.Reservation.Reset();
    }
}

bool ALDGameMode::CommitPlacedLife(FLDPlacedBody& Placed, FLDBodyCombatState&& CombatState, int64 ProtectedUntilMs,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Body = Placed.Body.Get();
    auto* Life = Lives.Find(Placed.Contender);
    if (!Body || !Life || Life->Revision == MAX_uint64 || Life->Life + 1 != Placed.Life)
    {
        Error = TEXT("A prepared life lost its body or ledger record before commit.");
        return false;
    }
    FLDCombatBodyRef Ref;
    if (!Combat->InstallCombatBody(*Body, MoveTemp(CombatState), Permit, Ref, Error)) { return false; }
    Life->Life = Placed.Life;
    Life->Body = Ref;
    Life->Actor = Body;
    Life->Phase = ELDLifePhase::Alive;
    ++Life->Revision;
    Life->RespawnAtMs = 0;
    Life->RespawnDurationMs = 0;
    bPublicMatchDirty = true;
    Life->ProtectedUntilMs = ProtectedUntilMs;
    Life->SpawnAnchor = Placed.Reservation->AnchorId();
    Life->SpawnOffset = Placed.Reservation->OffsetIndex();
    BeginLifeMotion(*Life, Ref, *Body);
    Error.Reset();
    return true;
}

bool ALDGameMode::ActivatePlacedBody(FLDPlacedBody& Placed, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Body = Placed.Body.Get();
    auto* Controller = Placed.Controller.Get();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Body || !Controller || !Registry)
    {
        Error = TEXT("Committed life lost its body, controller or world before activation.");
        return false;
    }
    Body->SetReplicates(true);
    Controller->Possess(Body);
    if (!IsValid(Body) || Controller->GetPawn() != Body
        || !Registry->FinalizeSpawnPlacement(Placed.Reservation, Permit, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Committed life failed native possession/finalization."); }
        return false;
    }
    Body->SetActorHiddenInGame(false);
    Body->SetActorTickEnabled(true);
    SyncOwner(Controller);
    if (!Controller->IsLocalController()) { Controller->Navigation->ResetLife(); }
    Error.Reset();
    return true;
}

bool ALDGameMode::SpawnInitialContenders(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None
        || MatchPhase != ELDMatchPhase::Starting || !DemoContent || !Combat)
    {
        Error = TEXT("Initial spawn requires the current Starting permit and validated core providers.");
        return false;
    }
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Registry)
    {
        Error = TEXT("Initial spawn has no current world registry.");
        return false;
    }
    TArray<FGuid> Order = RosterOrder;
    Order.RemoveAll([&](const FGuid& Id) { return !IsMemberPresent(Id); });
    Order.Sort();
    if (Order.IsEmpty() || Order.Num() > LDMatchLifecycle::RosterLimit(IsVFXTestMode()))
    {
        Error = TEXT("Initial spawn requires a bounded registered contender roster.");
        return false;
    }
    struct FPrepared
    {
        FLDPlacedBody Placed;
        FLDBodyCombatState CombatState;
    };
    TArray<FPrepared> Prepared;
    Prepared.Reserve(Order.Num());
    bool CommitStarted = false;
    ON_SCOPE_EXIT
    {
        if (!CommitStarted)
        {
            for (auto& Entry : Prepared) { ReleasePlacedBody(Entry.Placed); }
        }
    };
    for (const auto& Id : Order)
    {
        const auto* Life = Lives.Find(Id);
        if (!Life || Life->Life != 0 || Life->Phase != ELDLifePhase::Unspawned || !Life->NativeMotion.IsEmpty())
        {
            Error = TEXT("The initial roster contains a stale, already spawned or unbound contender.");
            return false;
        }
    }
    // The match opens with the rest R0 on the city map: every first life stands at a planned, spread field spawn.
    TMap<FGuid, FLDLegalGround> Spots;
    if (!IsVFXTestMode() && !PlanStandSpots(0, Order, Spots, Error)) { return false; }
    for (const auto& Id : Order)
    {
        auto& Entry = Prepared.Emplace_GetRef();
        FLDPlacementTarget RestTarget;
        if (const FLDLegalGround* Spot = Spots.Find(Id))
        {
            RestTarget.Kind = FLDPlacementTarget::EKind::Exact;
            RestTarget.FootCm = Spot->FootCm;
            RestTarget.Surface = Spot->SurfaceId;
        }
        if (!PlaceContenderBody(Id, 1, Permit, Entry.Placed, Error, RestTarget)) { return false; }
        const FLDVictimKey Victim{ELDVictimKind::Contender, Id, 1};
        if (!Combat->PrepareContenderBody(*Entry.Placed.Body.Get(), Victim, Permit, Entry.CombatState, Error)) { return false; }
    }
    Combat->ReserveInitialBodyBatch(Prepared.Num());
    for (const auto& Entry : Prepared)
    {
        const auto* Life = Lives.Find(Entry.Placed.Contender);
        const auto* Controller = Entry.Placed.Controller.Get();
        if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None
            || !Life || Life->Life != 0 || Life->Phase != ELDLifePhase::Unspawned
            || !Controller || Controller->GetPawn() || !Entry.Placed.Body.IsValid()
            || !Registry->ValidateSpawnReservation(Entry.Placed.Reservation, Permit, Entry.Placed.Body.Get(), Error))
        {
            if (Error.IsEmpty()) { Error = TEXT("Prepared initial batch became stale before commit."); }
            return false;
        }
    }
    CommitStarted = true;
    // The opening spawn grants no protection; only a respawn does.
    for (auto& Entry : Prepared)
    {
        if (!CommitPlacedLife(Entry.Placed, MoveTemp(Entry.CombatState), 0, Permit, Error))
        {
            FaultAuthority(Error);
            return false;
        }
    }
    for (auto& Entry : Prepared)
    {
        if (!ActivatePlacedBody(Entry.Placed, Permit, Error))
        {
            FaultAuthority(Error);
            return false;
        }
    }
    // The capture roster is joined when R0 returns to the field (CommitFieldReturn); rest lives have no eligibility.
    for (const auto& Entry : Prepared)
    {
        const FLDLifeRecord& Life = Lives.FindChecked(Entry.Placed.Contender);
        const FLDCombatBodyRef Body = Life.Body;
        const uint64 Revision = Life.Revision;
        if (IsVFXTestMode())
        {
            FLDCaptureEligibilityEvent Joined;
            Joined.Body = Body;
            Joined.Change = ELDCaptureEligibilityChange::Joined;
            Joined.InitialFootCm = Life.MotionLastFoot;
            Joined.InitialSupport.Grounded = Life.MotionGrounded;
            Joined.InitialSupport.Floor = Life.MotionFloor;
            if (!FLDCaptureEventTime::FromMs(AuthorityNowMs, Joined.Time, Error) || !PublishEligibility(Permit, Joined, Error))
            { return false; }
        }
        else
        {
            RestLives.Add(Entry.Placed.Contender);
        }
        if (!IsVFXTestMode() && !Combat->SetRestIsolation(Body, true, Permit, Error))
        {
            FaultAuthority(Error);
            return false;
        }
        NotifyLife(Body, ELDLifeChange::Joined, Revision, AuthorityNowMs);
    }
    // The camps populate the world after every contender stands; a refusal aborts this start explicitly. In the test field
    // they are its monster dummies.
    if (!Camps)
    {
        Error = TEXT("The initial world has no camp owner for this match.");
        return false;
    }
    if (!Camps->SpawnInitialCamps(Permit, Error)) { return false; }
    // At a direct field start these Joined facts precede the first Motion boundary.
    if (IsVFXTestMode()) { return CaptureReducer.CloseBoundary(AuthorityNowMs, Error); }
    Error.Reset();
    return true;
}

bool ALDGameMode::RespawnDueContenders(const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None
        || !Combat || !DemoContent || !Registry)
    {
        Error = TEXT("Respawn requires the current RespawnsAndWorld permit and validated providers.");
        return false;
    }
    TArray<FGuid> Due;
    // #198: field respawn waits run only while a field segment runs; in a rest (and while a held entry waits for its
    // bodies) every contender is placed by the rest module.
    if (!IsFieldRunning())
    {
        Error.Reset();
        return true;
    }
    for (const auto& Pair : Lives)
    {
        const auto& Life = Pair.Value;
        if (Life.Kind == ELDVictimKind::Contender && Life.Phase == ELDLifePhase::Dead
            && Life.RespawnAtMs > 0 && Life.RespawnAtMs <= AuthorityNowMs && IsMemberPresent(Pair.Key)
            // #198: rest lives and lives waiting for a phase placement are placed by the rest module.
            && !RestLives.Contains(Pair.Key) && !PendingPhasePlacement.Contains(Pair.Key))
        {
            Due.Add(Pair.Key);
        }
    }
    if (Due.IsEmpty())
    {
        Error.Reset();
        return true;
    }
    Due.Sort();
    int64 ProtectedUntil = 0;
    // 淫人王: a respawn is protected BRAWL.RespawnProtectSec (any aggressive intent still ends it).
    const int64 ProtectionMs = bBrawlMatch ? Brawl.GetRules().RespawnProtectMs : DemoContent->Get().Parameters.ProtectionMs;
    if (!LDMatchLifecycle::AddDurationMs(AuthorityNowMs, ProtectionMs, ProtectedUntil, Error))
    {
        return false;
    }
    const auto* TestMode = Cast<ALDVFXTestGameMode>(this);
    for (const FGuid& Id : Due)
    {
        const auto& Life = Lives.FindChecked(Id);
        // The first attempt is at the due boundary; later boundaries retry the same request.
        const bool bFirstAttempt = Life.RespawnAtMs == AuthorityNowMs;
        if (!Life.NativeMotion.IsEmpty())
        {
            if (bFirstAttempt)
            {
                UE_LOG(LogLDMatch, Warning, TEXT("LD_DEMO_RESPAWN_WAITING contender=%s unconsumed_motion=%d"),
                    *Id.ToString(), Life.NativeMotion.Num());
            }
            continue;
        }
        if (Life.Life == MAX_uint32)
        {
            Error = TEXT("Contender life counter exhausted.");
            return false;
        }
        const uint32 NewLife = Life.Life + 1;
        FLDPlacedBody Placed;
        FLDBodyCombatState CombatState;
        FLDPlacementTarget Target;
        // App Spec §2.2: a final AI re-aims at the emblem's current public marker when it actually stands up.
        if (Showdown.bStarted)
        {
            // SHOWDOWN.RespawnGate*: the respawns offered now, judged at the instant it stands up.
            if (GuardFinalSpawnChoice(Id))
            {
                if (ALDPlayerController* GuardedPC = FindContenderController(Id)) { SyncOwner(GuardedPC); }
            }
            for (const auto& Pair : Contenders)
            {
                if (Pair.Value.State.ContenderId == Id && Pair.Value.Kind != ELDContenderKind::Human) { ChooseSpawnForAI(Id); }
            }
        }
        FLDLegalGround BrawlSpot;
        if (bBrawlMatch && BrawlRespawnSpot(Id, BrawlSpot))
        {
            // 淫人王: the ring point farthest from every living opponent.
            Target.Kind = FLDPlacementTarget::EKind::Exact;
            Target.FootCm = BrawlSpot.FootCm;
            Target.Surface = BrawlSpot.SurfaceId;
        }
        else if (const FLDSpawnChoice* Choice = SpawnChoices.Find(Id); Choice && Choice->Life == Life.Life && !Choice->Resolved().IsNone())
        {
            // Spec §10.4 and App Spec §2.2: the spot the dead contender chose on its death screen (else the first candidate).
            Target.Kind = FLDPlacementTarget::EKind::Anchor;
            Target.Anchor = Choice->Resolved();
        }
        if (!PlaceContenderBody(Id, NewLife, Permit, Placed, Error, Target)
            || !Combat->PrepareContenderBody(*Placed.Body.Get(), {ELDVictimKind::Contender, Id, NewLife}, Permit, CombatState, Error)
            || !Registry->ValidateSpawnReservation(Placed.Reservation, Permit, Placed.Body.Get(), Error))
        {
            ReleasePlacedBody(Placed);
            if (!LDGameModeLifeDetail::IsSpawnBlocked(Error)) { return false; }
            // The selected anchor is retried once per authority boundary while the life stays Dead. In the final the choice
            // stays open until the body actually stands up, so a blocked player can move to another respawn meanwhile: the
            // blocked request is withdrawn and the next attempt issues a new sequence for whatever is chosen then.
            if (Showdown.bStarted)
            {
                const FString Blocked = Error;
                if (!WithdrawPhaseRequest(Id, Permit, Error)) { return false; }
                Error = Blocked;
            }
            if (FLDSpawnChoice* Choice = SpawnChoices.Find(Id); Showdown.bStarted && Choice && Choice->Life == Life.Life
                && Choice->DeadlineMs < AuthorityNowMs + LDGameModeLifeDetail::BlockedChoiceHoldMs / 2)
            {
                Choice->DeadlineMs = AuthorityNowMs + LDGameModeLifeDetail::BlockedChoiceHoldMs;
                if (ALDPlayerController* DeadPC = FindContenderController(Id)) { SyncOwner(DeadPC); }
            }
            if (bFirstAttempt)
            {
                UE_LOG(LogLDMatch, Warning, TEXT("LD_DEMO_RESPAWN_BLOCKED contender=%s life=%u %s"), *Id.ToString(), NewLife, *Error);
            }
            continue;
        }
        // A returned practice target is ready for the very next hit.
        const int64 ProtectionEnd = TestMode && TestMode->IsDummy(Id) ? 0 : ProtectedUntil;
        if (!CommitPlacedLife(Placed, MoveTemp(CombatState), ProtectionEnd, Permit, Error)
            || !ActivatePlacedBody(Placed, Permit, Error))
        {
            return false;
        }
        // Respawned carries the final Alive state and its protection end in one fact.
        const auto& Committed = Lives.FindChecked(Id);
        FLDCaptureEligibilityEvent Respawned;
        Respawned.Body = Committed.Body;
        Respawned.Change = ELDCaptureEligibilityChange::Respawned;
        Respawned.ProtectedUntilMs = Committed.ProtectedUntilMs;
        Respawned.InitialFootCm = Committed.MotionLastFoot;
        Respawned.InitialSupport.Grounded = Committed.MotionGrounded;
        Respawned.InitialSupport.Floor = Committed.MotionFloor;
        if (!FLDCaptureEventTime::FromMs(AuthorityNowMs, Respawned.Time, Error) || !PublishEligibility(Permit, Respawned, Error))
        {
            return false;
        }
        NotifyLife(Committed.Body, ELDLifeChange::Respawned, Committed.Revision, AuthorityNowMs);
        UE_LOG(LogLDMatch, Display, TEXT("LD_RETURN_RECEIPT contender=%s life=%u protected_until_ms=%lld"),
            *Id.ToString(), NewLife, ProtectionEnd);
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::SpawnCampMembers(const TArray<FLDCampMemberSpawn>& Spawns, const FLDGameplayWritePermit& Permit,
    TArray<FLDCombatBodyRef>& OutBodies, FString& Error)
{
    OutBodies.Reset();
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Combat || Spawns.IsEmpty())
    {
        Error = TEXT("Camp members spawn only as a nonempty group inside the current RespawnsAndWorld permit.");
        return false;
    }
    TSet<FGuid> Seen;
    TArray<FLDBodyCombatState> Prepared;
    Prepared.Reserve(Spawns.Num());
    for (const auto& Spawn : Spawns)
    {
        bool bDuplicate = false;
        Seen.Add(Spawn.EntityId, &bDuplicate);
        const auto* Life = Lives.Find(Spawn.EntityId);
        auto* Body = Spawn.Body;
        if (!Spawn.EntityId.IsValid() || bDuplicate || !IsValid(Body) || Body->GetWorld() != GetWorld()
            || !Body->GetCharacterMovement()->CurrentFloor.IsWalkableFloor()
            || (Life && (Life->Kind != ELDVictimKind::CampMember || Life->Phase == ELDLifePhase::Alive
                || Life->Phase == ELDLifePhase::Left || Life->Life == MAX_uint32 || Life->Revision == MAX_uint64
                || !Life->NativeMotion.IsEmpty())))
        {
            const TCHAR* Why = !Spawn.EntityId.IsValid() ? TEXT("no id") : bDuplicate ? TEXT("duplicated")
                : !IsValid(Body) || Body->GetWorld() != GetWorld() ? TEXT("no body")
                : !Body->GetCharacterMovement()->CurrentFloor.IsWalkableFloor() ? TEXT("no walkable floor")
                : Life->Kind != ELDVictimKind::CampMember ? TEXT("not a camp entity")
                : Life->Phase == ELDLifePhase::Alive || Life->Phase == ELDLifePhase::Left ? TEXT("still alive or left")
                : !Life->NativeMotion.IsEmpty() ? TEXT("motion still pending") : TEXT("life counters exhausted");
            Error = FString::Printf(TEXT("A camp group member is duplicated, unplaced, still alive or not a camp entity (%s: %s at %s)."),
                Why, *LDLog::Id(Spawn.EntityId), IsValid(Body) ? *Body->GetActorLocation().ToString() : TEXT("-"));
            return false;
        }
        const FLDVictimKey Victim{ELDVictimKind::CampMember, Spawn.EntityId, (Life ? Life->Life : 0) + 1};
        if (!Combat->PrepareCampMemberBody(*Body, Victim, Spawn.MonsterId, Spawn.CampStage, Spawn.Affix, Spawn.bPeddler, Spawn.Cards, Permit, Prepared.Emplace_GetRef(), Error))
        {
            return false;
        }
    }
    // Every member is prepared: the whole group commits without a normal failure branch.
    for (int32 Index = 0; Index < Spawns.Num(); ++Index)
    {
        const auto& Spawn = Spawns[Index];
        const uint32 NewLife = Prepared[Index].Victim.Life;
        FLDCombatBodyRef Ref;
        if (!Combat->InstallCombatBody(*Spawn.Body, MoveTemp(Prepared[Index]), Permit, Ref, Error))
        {
            // Members before this one are already live: a broken group commit is an authority fault.
            FaultAuthority(Error);
            return false;
        }
        auto& Life = Lives.FindOrAdd(Spawn.EntityId);
        Life.Kind = ELDVictimKind::CampMember;
        Life.Life = NewLife;
        Life.Phase = ELDLifePhase::Alive;
        ++Life.Revision;
        Life.Body = Ref;
        Life.Actor = Spawn.Body;
        Life.RespawnAtMs = 0;
        Life.RespawnDurationMs = 0;
        bPublicMatchDirty = true;
        Life.ProtectedUntilMs = 0;
        BeginLifeMotion(Life, Ref, *Spawn.Body);
        OutBodies.Add(Ref);
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::ProjectLife(ALDPlayerController& Controller, FLDOwnerState& Out, FString& Error) const
{
    const auto* Record = Contenders.Find(&Controller);
    const auto* Life = Record ? Lives.Find(Record->Session) : nullptr;
    if (!Record || !Life)
    {
        Error = TEXT("The owner has no current contender/life projection.");
        return false;
    }
    const auto* State = Combat && Life->Actor.IsValid() ? Combat->StateFor(Life->Actor.Get()) : nullptr;
    if (Life->Phase == ELDLifePhase::Alive
        && (!State || !Life->Body.IsValid() || State->Identity != Life->Body.BodyIdentity
            || State->Victim != Life->Body.Victim || !State->Resources.Revision))
    {
        Error = TEXT("A living owner has no matching committed resource/body projection.");
        return false;
    }
    FLDOwnerState Candidate = Out;
    Candidate.ContenderId = Record->Session;
    Candidate.Life = Life->Life;
    Candidate.LifePhase = Life->Phase;
    Candidate.LifeRevision = Life->Revision;
    Candidate.BodyRef = Life->Body;
    Candidate.bActive = Life->Phase == ELDLifePhase::Alive;
    Candidate.RespawnAtMs = Life->RespawnAtMs;
    Candidate.ProtectedUntilMs = Life->ProtectedUntilMs;
    if (State)
    {
        Candidate.Hp = double(State->Resources.HpP2) / 100.;
        Candidate.MaxHp = double(State->Resources.MaxHpP2) / 100.;
        Candidate.Barrier = double(State->Resources.ShieldP2) / 100.;
    }
    else { Candidate.Hp = Candidate.Barrier = 0; }
    Out = MoveTemp(Candidate);
    Error.Reset();
    return true;
}

void ALDGameMode::RemoveLifeBinding(const FGuid& EntityId)
{
    auto* Life = Lives.Find(EntityId);
    if (!Life || Life->Phase == ELDLifePhase::Left) { return; }
    Life->Phase = ELDLifePhase::Left;
    // 淫人王: a seat that leaves keeps its score; in the deciding round it is out at once.
    if (bBrawlMatch && Life->Kind == ELDVictimKind::Contender) { Brawl.NoteLeft(EntityId, AuthorityNowMs); bPublicMatchDirty = true; }
    Life->RetiredThroughLife = Life->Life;
    if (Life->Revision == MAX_uint64) { FaultAuthority(TEXT("Life revision exhausted while leaving.")); }
    else { ++Life->Revision; }
    Life->ProtectedUntilMs = 0;
    Life->RespawnAtMs = 0;
    Life->RespawnDurationMs = 0;
    bPublicMatchDirty = true;
    // Native disconnect may already have destroyed the Pawn before Logout.
    // Retire Combat ownership by its stable binding, not weak-pointer liveness.
    if (Combat)
    {
        if (Life->Body.IsValid()) { Combat->RemoveRegisteredBody(Life->Body); }
        // Leaving cancels the entity's unsettled independent effects; earlier committed facts stay.
        Combat->CancelEntityEffects(EntityId);
    }
    if (auto* Body = Life->Actor.Get())
    {
        if (auto* Controller = Cast<ALDPlayerController>(Body->GetController()))
        {
            Controller->Navigation->ResetLife();
            Controller->UnPossess();
        }
        Body->Destroy();
    }
    Life->Body = {};
    Life->Actor.Reset();
}

bool ALDGameMode::ReadLivingBody(const FGuid& Contender, FLDCombatBodyRef& OutBody, FVector& OutFootCm) const
{
    const FLDLifeRecord* Life = Lives.Find(Contender);
    if (!Life || Life->Kind != ELDVictimKind::Contender || Life->Phase != ELDLifePhase::Alive || !Life->Body.IsValid())
    {
        return false;
    }
    OutBody = Life->Body;
    OutFootCm = Life->MotionLastFoot;
    return true;
}

const FLDNativeMotionBatch* ALDGameMode::ReadStepMotion(const FGuid& Contender) const
{
    const FLDLifeRecord* Life = Lives.Find(Contender);
    if (!bAuthorityStepOpen || !Life || Life->Phase != ELDLifePhase::Alive || Life->NativeMotion.IsEmpty()) { return nullptr; }
    const TSharedPtr<const FLDNativeMotionBatch>& Last = Life->NativeMotion.Last();
    return Last.IsValid() && Last->Step == AuthorityStep && Last->Body == Life->Body ? Last.Get() : nullptr;
}
