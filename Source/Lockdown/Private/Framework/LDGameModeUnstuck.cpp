#include "Framework/LDGameMode.h"

#include "AI/LDOpponentController.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Engine/World.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDBodyUnstuck.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDViewTypes.h"
#include "World/LDSpawnPlacement.h"

namespace
{
    // The main connected navmesh is the one the field capture stands on: every field and final spawn is validated to
    // route there (ULDMapRegistry::ValidateFieldSpawnPaths).
    struct FMainReference
    {
        const FLDMapBinding* Binding = nullptr;
        FLDLegalGround Ground;
        FCollisionShape Capsule;
    };

    bool ReadMainReference(const ULDMapRegistry& Registry, const FLDDemoContentSnapshot& Content, FMainReference& Out)
    {
        FString Error;
        ELDWorldQueryFailure Failure;
        if (!Registry.Enabled() || !ULDMapRegistry::ContentCapsule(Content, Out.Capsule, Error)) { return false; }
        Out.Binding = Registry.Resolve(FName(*Content.Get().World.CaptureId), Registry.Generation);
        return Out.Binding && Registry.QueryGround(Registry.Revision(), Out.Binding->Position, Out.Capsule,
            Out.Binding->Surface, Out.Ground, Failure, Error);
    }
}

bool ALDGameMode::AdvanceBodyUnstuck(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None)
    {
        Error = TEXT("Body unstuck requires the current core RespawnsAndWorld permit.");
        return false;
    }
    if (IsDirectFieldMode() || !IsFieldRunning())
    {
        UnstuckTrackers.Reset();
        return true;
    }
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const int64 NowMs = Permit.GetBoundary().AtMs;
    for (auto It = UnstuckTrackers.CreateIterator(); It; ++It)
    {
        const FLDLifeRecord* Life = Lives.Find(It.Key());
        if (!Life || Life->Phase != ELDLifePhase::Alive || Life->Body != It.Value().Body) { It.RemoveCurrent(); }
    }
    TOptional<FMainReference> Reference;
    TArray<TPair<FGuid, FString>> Due;
    for (const auto& Entry : Lives)
    {
        const FGuid& Contender = Entry.Key;
        const FLDLifeRecord& Life = Entry.Value;
        if (Life.Kind != ELDVictimKind::Contender || Life.Phase != ELDLifePhase::Alive || !Life.Actor.IsValid()
            || RestLives.Contains(Contender) || PendingPhasePlacement.Contains(Contender)) { continue; }
        LDBodyUnstuck::FTracker* Tracker = UnstuckTrackers.Find(Contender);
        if (!Tracker)
        {
            // Bodies are probed on staggered instants, so one step never plans every contender's route.
            Tracker = &UnstuckTrackers.Add(Contender);
            Tracker->Body = Life.Body;
            Tracker->NextProbeAtMs = NowMs + int64(GetTypeHash(Contender) % uint32(LDBodyUnstuck::ProbeIntervalMs));
            continue;
        }
        if (!LDBodyUnstuck::ProbeDue(*Tracker, Life.Body, NowMs)) { continue; }
        ALDPlayerController* Controller = FindContenderController(Contender);
        const auto* Movement = Cast<ULDCharacterMovementComponent>(Life.Actor->GetCharacterMovement());
        LDBodyUnstuck::ERoute Route = LDBodyUnstuck::ERoute::Unknown;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        if (Registry && DemoContent && Controller && Controller->Navigation && Controller->GetPawn() == Life.Actor.Get()
            && Movement && !Movement->IsDashing() && !Movement->HasRootMotionSources() && !Life.Actor->HasAnyRootMotion())
        {
            if (!Reference.IsSet())
            {
                Reference.Emplace();
                if (!ReadMainReference(*Registry, *DemoContent, *Reference)) { Reference->Binding = nullptr; }
            }
            if (Reference->Binding)
            {
                FString ProbeError;
                const bool bPlanned = Controller->Navigation->ProbeRouteFromBody(Reference->Binding->Position,
                    Reference->Binding->Surface, Failure, ProbeError);
                Route = LDBodyUnstuck::ClassifyProbe(bPlanned, Failure);
            }
        }
        if (LDBodyUnstuck::Observe(*Tracker, Life.Body, Route, NowMs))
        {
            Due.Emplace(Contender, FString::Printf(TEXT("NoRoute:%s noRouteMs=%lld"), LDBodyUnstuck::FailureName(Failure),
                NowMs - Tracker->NoRouteSinceMs));
        }
    }
    for (int32 Index = 0; Index < Due.Num(); ++Index)
    {
        const TPair<FGuid, FString>& Stuck = Due[Index];
        if (Index >= LDBodyUnstuck::MaxRelocationsPerStep)
        {
            // Over this step's search budget: probe again next step, keeping the no-route run.
            if (LDBodyUnstuck::FTracker* Deferred = UnstuckTrackers.Find(Stuck.Key)) { Deferred->NextProbeAtMs = NowMs; }
            continue;
        }
        if (!RelocateStuckBody(Stuck.Key, Stuck.Value, Permit, Error)) { return false; }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::RelocateStuckBody(const FGuid& Contender, const FString& Reason, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    FLDLifeRecord* Life = Lives.Find(Contender);
    ALDCharacter* Body = Life ? Life->Actor.Get() : nullptr;
    auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    LDBodyUnstuck::FTracker* Tracker = UnstuckTrackers.Find(Contender);
    FMainReference Reference;
    if (!Life || !Body || !Registry || !DemoContent || !Tracker || !ReadMainReference(*Registry, *DemoContent, Reference))
    {
        // No world to judge against: wait for the next probe instead of moving the body blind.
        UE_LOG(LogLDNav, Warning, TEXT("LD_BODY_UNSTUCK_FAILED contender=%s reason=NoMainReference"),
            *Contender.ToString(EGuidFormats::Digits));
        return true;
    }
    auto* Movement = Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
    const FVector From = Body->GetNavAgentLocation();
    TArray<FVector> Others;
    for (const auto& Entry : Lives)
    {
        if (Entry.Key != Contender && Entry.Value.Phase == ELDLifePhase::Alive && Entry.Value.Actor.IsValid())
        { Others.Add(Entry.Value.Actor->GetNavAgentLocation()); }
    }
    TArray<FVector> Fallbacks;
    for (FName Anchor : Registry->FieldSpawnAnchors())
    {
        if (const FLDMapBinding* Binding = Registry->Resolve(Anchor, Registry->Generation)) { Fallbacks.Add(Binding->Position); }
    }
    const FLDWorldRevision& Revision = Registry->Revision();
    const auto MainGround = [&](const FVector& Hint, FLDLegalGround& Out)
    {
        FVector Surface;
        FString QueryError;
        ELDWorldQueryFailure Failure;
        FLDCompletePath Path;
        return Registry->ResolveWalkableGround(FVector2D(Hint), Surface, nullptr, false)
            && Registry->QueryGround(Revision, Surface, Reference.Capsule, Reference.Binding->Surface, Out, Failure, QueryError)
            && !ArenaBlocksTeleport(Life->Body, From, Out.FootCm)
            && Registry->QueryCompletePath(Revision, Out, Reference.Ground, Reference.Capsule, Path, Failure, QueryError);
    };
    FLDLegalGround To;
    if (!Movement || !LDBodyUnstuck::ChooseDestination(From, Others, Fallbacks, MainGround, To))
    {
        // The timer stays expired: the next probe retries.
        UE_LOG(LogLDNav, Warning, TEXT("LD_BODY_UNSTUCK_FAILED contender=%s from=%s reason=NoMainGround"),
            *Contender.ToString(EGuidFormats::Digits), *From.ToCompactString());
        return true;
    }
    if (!Body->TeleportTo(LDSpawnPlacement::StandingOrigin(To), Body->GetActorRotation(), false, true))
    {
        UE_LOG(LogLDNav, Warning, TEXT("LD_BODY_UNSTUCK_FAILED contender=%s from=%s to=%s reason=TeleportRefused"),
            *Contender.ToString(EGuidFormats::Digits), *From.ToCompactString(), *To.FootCm.ToCompactString());
        return true;
    }
    ALDPlayerController* Controller = FindContenderController(Contender);
    if (Controller && Controller->Navigation) { Controller->Navigation->EndLifeOrders(ELDOrderCancelReason::Stop); }
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Walking);
    // Same life, protection and native sequence; only the pose jumps, and capture presence is judged again there.
    if (!RebaseBodyMotion(Life->Body, Permit.GetBoundary().AtMs, ELDCommitPhase::RespawnsAndWorld, Error))
    {
        FaultAuthority(Error);
        return false;
    }
    LDBodyUnstuck::Reset(*Tracker);
    // CB-06: everyone who sees the body gets its public body event ("脱困"), not only its owner.
    if (Combat)
    {
        if (FLDBodyCombatState* Moved = Combat->FindBody(Life->Body))
        {
            Combat->CueBody(*Moved, LDObservation::EventRelocated, Permit.GetBoundary().AtMs);
        }
    }
    UE_LOG(LogLDNav, Log, TEXT("LD_BODY_UNSTUCK contender=%s from=%s to=%s reason=%s"),
        *Contender.ToString(EGuidFormats::Digits), *From.ToCompactString(), *To.FootCm.ToCompactString(), *Reason);
    if (Controller) { SyncOwner(Controller); }
    if (Controller && !Controller->IsA<ALDOpponentController>())
    {
        static const FString Notice = TEXT("已脱困：移回可通行地面");
        if (Controller->IsLocalController()) { Controller->PostIntentNotice(Notice); }
        else { Controller->ClientIntentResult(0, Notice); }
    }
    return true;
}
