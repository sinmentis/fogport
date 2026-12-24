#include "Navigation/LDNavigationComponent.h"
#include "World/LDBreakableProp.h"
#include "Core/LDLog.h"
#include "Navigation/LDOrderRules.h"
#include "Navigation/LDPathSteering.h"
#include "Framework/LDCommandLiveness.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameMode.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatPreInput.h"
#include "Vision/LDVisionDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Region/LDMapRegistry.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"

ALDGameMode* ULDNavigationComponent::AuthorityMode() const
{ return GetWorld()?GetWorld()->GetAuthGameMode<ALDGameMode>():nullptr; }

// Authority order book: one current order per contender body, Navigation is its only writer.
namespace LDNavOrdersDetail
{
    // A kick order picks its own bag within this of the clicked point (the client clicks the bag's seen box).
    constexpr double KickPickCm=80.;
    // A kicked-at wall that moved this far from where the walk was planned to is walked to again.
    constexpr double KickReplanCm=40.;

    ELDOrderFailure FromWorld(ELDWorldQueryFailure Failure)
    {
        switch (Failure)
        {
        case ELDWorldQueryFailure::IncompletePath:
        case ELDWorldQueryFailure::SearchLimit:
        case ELDWorldQueryFailure::Unreachable:
        case ELDWorldQueryFailure::MissingNavigation:
        case ELDWorldQueryFailure::MissingWorld:
        case ELDWorldQueryFailure::StaleWorld:
            return ELDOrderFailure::NoCompletePath;
        default:
            return ELDOrderFailure::InvalidGround;
        }
    }

    ELDOrderFailure FromCommit(ELDCommitReject Reason)
    {
        switch (Reason)
        {
        case ELDCommitReject::StaleMatch: return ELDOrderFailure::StaleMatch;
        case ELDCommitReject::StaleLife:
        case ELDCommitReject::UnknownBody: return ELDOrderFailure::StaleLife;
        case ELDCommitReject::MatchClosed: return ELDOrderFailure::MatchEnded;
        default: return ELDOrderFailure::InvalidRequest;
        }
    }

    ELDOrderFailure FromCancel(ELDOrderCancelReason Reason)
    {
        switch (Reason)
        {
        case ELDOrderCancelReason::LifeEnded: return ELDOrderFailure::Dead;
        case ELDOrderCancelReason::MatchClosed: return ELDOrderFailure::MatchEnded;
        default: return ELDOrderFailure::Stopped;
        }
    }

    // Pursuit of a pinned unit: AttackUnit always, AttackMove while it holds an acquired target.
    bool IsChase(const FLDSpatialOrderRequest& Request, bool bPinned)
    {
        return Request.Kind==ELDSpatialOrderKind::AttackUnit || Request.Kind==ELDSpatialOrderKind::CastUnit
            || (Request.Kind==ELDSpatialOrderKind::AttackMove && bPinned);
    }

    FLDAggressiveIntent IntentOf(const FLDSpatialOrderRequest& Request)
    {
        FLDAggressiveIntent Intent;
        Intent.Kind=Request.Kind==ELDSpatialOrderKind::AttackUnit ? ELDAggressiveIntentKind::AttackUnit
            : Request.Kind==ELDSpatialOrderKind::CastUnit || Request.Kind==ELDSpatialOrderKind::CastPoint
                ? ELDAggressiveIntentKind::ActivateCharacter
            : ELDAggressiveIntentKind::AttackMove;
        Intent.Request.Origin=ELDAggressionOrigin::Navigation;
        Intent.Request.Sequence=Request.Identity.Order;
        Intent.Request.CancelEpoch=Request.Identity.Epoch;
        return Intent;
    }
}

void ULDNavigationComponent::ServerSubmitOrder_Implementation(const FLDSpatialOrderRequest& Request)
{
    FLDOrderCaller Caller;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ResolveOwnerCaller(Caller,Failure)) { Reply(Request,ELDOrderStatus::Rejected,Failure,false); return; }
    SubmitOrder(Caller,Request);
}

void ULDNavigationComponent::ServerQueueCombatAction_Implementation(const FLDCombatActionRequest& Request, bool bAimPoint,
    FVector_NetQuantize10 AimCm)
{
    FLDCombatActionRequest Incoming=Request;
    Incoming.Target.ServerBody={};
    FLDOrderCaller Caller;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    const FVector Aim=AimCm;
    FLDCombatActionReceipt Receipt;
    if (ResolveOwnerCaller(Caller,Failure)) { Receipt=QueueAction(Caller,Incoming,bAimPoint?&Aim:nullptr); }
    else
    {
        Receipt.Generation=Request.Generation;
        Receipt.Life=Request.Life;
        Receipt.DirectSequence=Request.DirectSequence;
        Receipt.Entry=Request.Entry;
        Receipt.Phase=ELDCombatPhase::Rejected;
        Receipt.Reject=Failure==ELDOrderFailure::MatchEnded?ELDCombatReject::MatchClosed
            : Failure==ELDOrderFailure::Dead?ELDCombatReject::Dead : ELDCombatReject::NotOwner;
    }
    if (auto* PC=Controller()) { PC->ClientCombatReceipt(Receipt); }
}

void ULDNavigationComponent::ServerSubmitCast_Implementation(const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest& Cast)
{
    FLDOrderCaller Caller;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ResolveOwnerCaller(Caller,Failure)) { Reply(Request,ELDOrderStatus::Rejected,Failure,false); return; }
    FLDCombatActionRequest Incoming=Cast;
    Incoming.Target.ServerBody={};
    SubmitCast(Caller,Request,Incoming);
}

void ULDNavigationComponent::ServerStop_Implementation(FLDMoveIdentity Identity)
{
    FLDOrderCaller Caller;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ResolveOwnerCaller(Caller,Failure))
    {
        FLDSpatialOrderRequest StopRequest;
        StopRequest.Identity=Identity;
        Reply(StopRequest,ELDOrderStatus::Rejected,Failure,false);
        return;
    }
    CancelOrder(Caller,Identity,ELDOrderCancelReason::Stop);
}

// Refreshes only the lease of the complete current accepted identity; it never creates or revives an order.
void ULDNavigationComponent::ServerHeartbeat_Implementation(FLDMoveIdentity Identity, uint32 Sequence)
{
    const auto* Mode=AuthorityMode();
    FLDOrderCaller Caller;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!Mode || !ActiveOrder || Identity!=ActiveOrder->Request.Identity || Sequence<=ActiveOrder->HeartbeatSequence
        || !ResolveOwnerCaller(Caller,Failure) || Caller.Body!=ActiveOrder->Body) { return; }
    ActiveOrder->HeartbeatSequence=Sequence;
    ActiveOrder->LastHeartbeat=Mode->GetAuthorityNowSeconds();
}

bool ULDNavigationComponent::ResolveOwnerCaller(FLDOrderCaller& Out, ELDOrderFailure& Failure) const
{
    Out={};
    auto* PC=Controller();
    const auto* Mode=AuthorityMode();
    if (!Mode || !PC || !Enabled()) { Failure=ELDOrderFailure::NotOwner; return false; }
    if (!Mode->IsGameplayWriteOpen(Mode->GetMatchContext())) { Failure=ELDOrderFailure::MatchEnded; return false; }
    const auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    if (!Body || Body->GetController()!=PC || !Mode->ReadBodyRef(*Body,Out.Body)) { Failure=ELDOrderFailure::Dead; return false; }
    Out.Match=Mode->GetMatchContext();
    Out.Controller=PC;
    Failure=ELDOrderFailure::None;
    return true;
}

bool ULDNavigationComponent::ValidateCaller(const FLDOrderCaller& Caller, const FLDMoveIdentity& Identity,
    ELDOrderFailure& Failure) const
{
    const auto* PC=Controller();
    const auto* Mode=AuthorityMode();
    if (!Mode || !PC || !Enabled() || Caller.Controller.Get()!=PC) { Failure=ELDOrderFailure::NotOwner; return false; }
    if (Caller.Match!=Mode->GetMatchContext() || Identity.Match!=Caller.Match.Generation)
    { Failure=ELDOrderFailure::StaleMatch; return false; }
    if (!Mode->IsGameplayWriteOpen(Caller.Match)) { Failure=ELDOrderFailure::MatchEnded; return false; }
    const auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    FLDCombatBodyRef Current;
    if (!Body || Body->GetController()!=PC || !Mode->ReadBodyRef(*Body,Current)) { Failure=ELDOrderFailure::Dead; return false; }
    if (Current.Victim.Kind!=ELDVictimKind::Contender) { Failure=ELDOrderFailure::NotOwner; return false; }
    if (Current!=Caller.Body || Identity.Life!=Current.Victim.Life) { Failure=ELDOrderFailure::StaleLife; return false; }
    Failure=ELDOrderFailure::None;
    return true;
}

FLDOrderReceipt ULDNavigationComponent::SubmitOrder(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request)
{
    // A cast order needs its Direct request (SubmitCast).
    if (Request.Kind==ELDSpatialOrderKind::CastUnit || Request.Kind==ELDSpatialOrderKind::CastPoint)
    { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::InvalidRequest,false); }
    return SubmitSpatial(Caller,Request,nullptr);
}

FLDOrderReceipt ULDNavigationComponent::SubmitCast(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request,
    const FLDCombatActionRequest& Cast)
{
    // A unit cast names the order's target; a point cast aims at the order's ground point (a point, or a direction).
    const bool bAim=Request.Kind==ELDSpatialOrderKind::CastUnit
        ? Cast.Target.Kind==ELDCombatTargetKind::Unit && Cast.Target.Observed==Request.Observed
            && Cast.Target.ObservationEpoch==Request.ObservationEpoch
        : Request.Kind==ELDSpatialOrderKind::CastPoint && !Request.SurfaceHint.IsNone()
            && (Cast.Target.Kind==ELDCombatTargetKind::Point || Cast.Target.Kind==ELDCombatTargetKind::Direction);
    const bool bShape=bAim && Cast.Generation==Request.Identity.Match && Cast.Life==Request.Identity.Life
        && Cast.DirectSequence!=0 && LDCombatPreInput::IsDirectEntry(Cast.Entry) && Cast.Entry!=ELDCombatEntry::Dash;
    if (!bShape) { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::InvalidRequest,false); }
    auto* Mode=AuthorityMode();
    auto* PC=Controller();
    FLDCombatCaller CombatCaller;
    FString Error;
    if (!Mode || !PC || !Mode->Combat || !Mode->Combat->ResolveControllerCaller(*PC,CombatCaller,Error))
    { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::NotOwner,false); }
    // The sequence must still be unseen by Combat and newer than every queued or running one.
    const bool bQueuedNewer=Queue.ContainsByPredicate([&Cast](const FQueuedStep& Step)
        {
            return (Step.bAction || Step.Order.Kind==ELDSpatialOrderKind::CastUnit || Step.Order.Kind==ELDSpatialOrderKind::CastPoint)
                && Step.Action.DirectSequence>=Cast.DirectSequence;
        });
    if (Mode->Combat->QueryActionReceipt(CombatCaller,Cast.DirectSequence).Reject!=ELDCombatReject::StaleRequest || bQueuedNewer
        || Cast.DirectSequence<=RunningQueuedAction
        || Mode->Combat->HasBufferedDirectSequence(Caller.Body.Victim.EntityId,Cast.DirectSequence))
    { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::StaleOrder,false); }
    return SubmitSpatial(Caller,Request,&Cast);
}

FLDOrderReceipt ULDNavigationComponent::SubmitSpatial(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request,
    const FLDCombatActionRequest* Cast)
{
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ValidateCaller(Caller,Request.Identity,Failure)) { return Reply(Request,ELDOrderStatus::Rejected,Failure,false); }
    if (!Request.HasValidShape()) { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::InvalidRequest,false); }
    EnsureBook(Request.Identity);
    if (const FOrderRecord* Existing=FindRecord(Request.Identity))
    {
        return !Existing->bStop && Existing->Request.SameTerms(Request) ? Replay(*Existing)
            : Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::RequestConflict,false);
    }
    if (Request.Identity.Order<=Book.Received.Order || Request.Identity.Epoch<Book.Received.Epoch)
    { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::StaleOrder,false); }
    if (!Request.bQueue && Cast)
    {
        // A cast whose skill could not start anyway (cooldown, momentum, control, empty slot) is refused here (2026-11-07
        // decision): the current order, the pending request and the shift queue stay as they were. The identity is
        // spent and the attempt still ends protection in the next Actions phase (APP_SPEC 7.1).
        double ReachCm=0;
        ELDOrderFailure Refused=ELDOrderFailure::None;
        // Phase 2E: a cast pressed into its cooldown's or a hard control's last moments joins the pre-input queue below instead
        // of being refused here.
        const bool bTail=AuthorityMode()->Combat && AuthorityMode()->Combat->PreInputTailHolds(Caller.Body.Victim.EntityId,Cast->Entry);
        if (!bTail && !CastReady(*AuthorityMode(),*Cast,Request.Kind==ELDSpatialOrderKind::CastUnit,ReachCm,Refused))
        {
            Book.Received=Request.Identity;
            AddRecord(Request,false);
            if (!QueueOwedAggression)
            { QueueOwedAggression=FOwedAggression{LDNavOrdersDetail::IntentOf(Request),Caller.Match,Caller.Body}; }
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_CAST_REFUSED_AT_RECEIPT order=%u failure=%u"),Request.Identity.Order,uint32(Refused));
            return Reply(Request,ELDOrderStatus::Rejected,Refused,true);
        }
        // Issue #329 §3.2: a Unit or GroundPoint cast pressed during an active ability windup joins the 2-step 450ms FIFO
        // pre-input queue instead of overwriting the active windup or wiping queued steps.
        if (bTail || (AuthorityMode()->Combat && AuthorityMode()->Combat->ShouldBufferPreInput(Caller.Body.Victim.EntityId,Cast->Entry)))
        {
            Book.Received=Request.Identity;
            AddRecord(Request,false);
            FPendingCombatIntent Buffered;
            Buffered.Entry=Cast->Entry;
            Buffered.CastMode=Request.Kind==ELDSpatialOrderKind::CastUnit ? ELDCombatPreInputMode::Unit : ELDCombatPreInputMode::GroundPoint;
            Buffered.TargetHandle=Request.Observed;
            Buffered.ObservationEpoch=Request.ObservationEpoch;
            Buffered.GroundPointCm=Request.GroundCm;
            Buffered.SurfaceHint=Request.SurfaceHint;
            Buffered.AimDirection=Cast->Target.Direction;
            Buffered.ExpiresAtMs=AuthorityMode()->GetAuthorityNowMs()+LDCombatPreInput::HoldWindowMs;
            Buffered.Action=*Cast;
            Buffered.SpatialOrder=Request;
            AuthorityMode()->Combat->BufferPreInputIntent(Caller.Body.Victim.EntityId,MoveTemp(Buffered));
            return Reply(Request,ELDOrderStatus::Queued,ELDOrderFailure::None,true);
        }
        // A ready cast drops the steps queued before it only once it is admitted (ActivatePending).
        const FLDOrderReceipt Receipt=Enqueue(Caller,Request,false,ELDOrderCancelReason::Stop,Cast);
        if (PendingOrder && PendingOrder->Request.Identity==Request.Identity) { PendingOrder->QueueCut=QueueStepSerial+1; }
        return Receipt;
    }
    if (!Request.bQueue)
    {
        // A non-Shift order replaces the current order and every step still waiting behind it.
        ClearQueue(ELDOrderFailure::Superseded);
        return Enqueue(Caller,Request,false,ELDOrderCancelReason::Stop,Cast);
    }
    if (Queue.Num()>=LDOrderRules::MaxQueuedSteps)
    { return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::QueueFull,false); }
    int64 NotBefore=0;
    FString Error;
    if (!AuthorityMode()->CaptureIncomingTime(NotBefore,Error))
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_INTENT_TIME_REJECTED %s"),*Error);
        return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::MatchEnded,false);
    }
    // The step waits behind the current order; it starts like any other request when its turn comes (AdvanceQueue).
    Book.Received=Request.Identity;
    FQueuedStep Step;
    Step.Order=Request;
    if (Cast) { Step.Action=*Cast; }
    Step.Match=Caller.Match;
    Step.Body=Caller.Body;
    Step.NotBeforeMs=NotBefore;
    Step.Serial=++QueueStepSerial;
    // A sent aggressive step ends protection in the next Actions phase, whatever later happens to it.
    if (Request.IsAggressive() && !QueueOwedAggression)
    { QueueOwedAggression=FOwedAggression{LDNavOrdersDetail::IntentOf(Request),Caller.Match,Caller.Body}; }
    Queue.Add(MoveTemp(Step));
    AddRecord(Request,false);
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_QUEUED order=%u epoch=%u kind=%u depth=%d"),Request.Identity.Order,
        Request.Identity.Epoch,uint32(Request.Kind),Queue.Num());
    return Reply(Request,ELDOrderStatus::Queued,ELDOrderFailure::None,true);
}

FLDCombatActionReceipt ULDNavigationComponent::QueueAction(const FLDOrderCaller& Caller, const FLDCombatActionRequest& Request,
    const FVector* AimCm)
{
    FLDCombatActionReceipt Receipt;
    Receipt.Generation=Request.Generation;
    Receipt.Life=Request.Life;
    Receipt.Origin=ELDCombatRequestOrigin::Direct;
    Receipt.DirectSequence=Request.DirectSequence;
    Receipt.Entry=Request.Entry;
    Receipt.Phase=ELDCombatPhase::Rejected;
    const auto Refuse=[&Receipt](ELDCombatReject Reason) { Receipt.Reject=Reason; return Receipt; };
    const FLDMoveIdentity Line{Request.Generation,Request.Life,0,0};
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ValidateCaller(Caller,Line,Failure))
    {
        return Refuse(Failure==ELDOrderFailure::StaleMatch?ELDCombatReject::StaleMatch
            : Failure==ELDOrderFailure::StaleLife?ELDCombatReject::StaleLife
            : Failure==ELDOrderFailure::MatchEnded?ELDCombatReject::MatchClosed
            : Failure==ELDOrderFailure::Dead?ELDCombatReject::Dead : ELDCombatReject::NotOwner);
    }
    if (!Request.DirectSequence || !LDCombatPreInput::IsDirectEntry(Request.Entry) || (AimCm && AimCm->ContainsNaN()))
    { return Refuse(ELDCombatReject::InvalidRequest); }
    auto* Mode=AuthorityMode();
    auto* PC=Controller();
    FLDCombatCaller CombatCaller;
    FString Error;
    if (!Mode->Combat || !Mode->Combat->ResolveControllerCaller(*PC,CombatCaller,Error)) { return Refuse(ELDCombatReject::NotOwner); }
    // The sequence must still be unseen by Combat and newer than every queued or running step: a late duplicate or a
    // replay is refused here instead of being judged twice when its turn comes.
    const FLDCombatActionReceipt Known=Mode->Combat->QueryActionReceipt(CombatCaller,Request.DirectSequence);
    const bool bQueuedNewer=Queue.ContainsByPredicate([&Request](const FQueuedStep& Step)
        { return Step.bAction && Step.Action.DirectSequence>=Request.DirectSequence; });
    if (Known.Reject!=ELDCombatReject::StaleRequest || bQueuedNewer || Request.DirectSequence<=RunningQueuedAction)
    { return Refuse(ELDCombatReject::StaleRequest); }
    if (Queue.Num()>=LDOrderRules::MaxQueuedSteps) { return Refuse(ELDCombatReject::CapacityUnavailable); }
    EnsureBook(Line);
    int64 NotBefore=0;
    if (!Mode->CaptureIncomingTime(NotBefore,Error))
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_INTENT_TIME_REJECTED %s"),*Error);
        return Refuse(ELDCombatReject::MatchClosed);
    }
    FQueuedStep Step;
    Step.bAction=true;
    Step.Action=Request;
    Step.bAimPoint=AimCm!=nullptr && Request.Target.Kind==ELDCombatTargetKind::Direction;
    Step.AimCm=AimCm?*AimCm:FVector::ZeroVector;
    Step.Match=Caller.Match;
    Step.Body=Caller.Body;
    Step.NotBeforeMs=NotBefore;
    Step.Serial=++QueueStepSerial;
    // Every Q/W attempt is an aggressive intent (the D dash is movement, APP_SPEC 7.1).
    if (Mode->Combat->IsAggressiveEntry(Caller.Body,Request.Entry) && !QueueOwedAggression)
    {
        FLDAggressiveIntent Intent;
        Intent.Kind=ELDAggressiveIntentKind::ActivateCharacter;
        Intent.Request={ELDAggressionOrigin::Combat,Request.DirectSequence,0};
        QueueOwedAggression=FOwedAggression{Intent,Caller.Match,Caller.Body};
    }
    Queue.Add(MoveTemp(Step));
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_QUEUED action sequence=%llu entry=%u depth=%d"),Request.DirectSequence,
        uint32(Request.Entry),Queue.Num());
    Receipt.Phase=ELDCombatPhase::Queued;
    Receipt.Reject=ELDCombatReject::None;
    return Receipt;
}

void ULDNavigationComponent::ClearQueue(ELDOrderFailure Failure, uint64 BeforeStep)
{
    if (Queue.IsEmpty()) { return; }
    TArray<FQueuedStep> Dropped;
    if (BeforeStep==MAX_uint64)
    {
        Dropped=MoveTemp(Queue);
        Queue.Reset();
    }
    else
    {
        // Steps keep their arrival order, so the ones sent before the cut are the leading ones.
        int32 Count=0;
        while (Count<Queue.Num() && Queue[Count].Serial<BeforeStep) { ++Count; }
        if (Count==0) { return; }
        for (int32 Index=0; Index<Count; ++Index) { Dropped.Add(MoveTemp(Queue[Index])); }
        Queue.RemoveAt(0,Count);
    }
    auto* PC=Controller();
    for (const FQueuedStep& Step : Dropped)
    {
        if (!Step.bAction) { Reply(Step.Order,ELDOrderStatus::Cancelled,Failure,true); continue; }
        FLDCombatActionReceipt Cancelled;
        Cancelled.Generation=Step.Action.Generation;
        Cancelled.Life=Step.Action.Life;
        Cancelled.Origin=ELDCombatRequestOrigin::Direct;
        Cancelled.DirectSequence=Step.Action.DirectSequence;
        Cancelled.Entry=Step.Action.Entry;
        Cancelled.Phase=ELDCombatPhase::Rejected;
        Cancelled.Reject=Failure==ELDOrderFailure::Dead?ELDCombatReject::Dead
            : Failure==ELDOrderFailure::MatchEnded?ELDCombatReject::MatchClosed
            : Failure==ELDOrderFailure::Taunted?ELDCombatReject::ControlBlocked : ELDCombatReject::Cancelled;
        if (PC && IsHumanOwner()) { PC->ClientCombatReceipt(Cancelled); }
    }
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_QUEUE_CLEARED steps=%d failure=%u"),Dropped.Num(),uint32(Failure));
}

bool ULDNavigationComponent::RefuseUnreadyDirect(const FLDCombatActionRequest& Request, FLDCombatActionReceipt& Out)
{
    // Nothing waits behind the current order: Combat judges the request as always (a Direct request never touches it).
    if (Queue.IsEmpty() || !Request.DirectSequence || !LDCombatPreInput::IsDirectEntry(Request.Entry)) { return false; }
    auto* Mode=AuthorityMode();
    auto* PC=Controller();
    FLDOrderCaller Caller;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    const FLDMoveIdentity Line{Request.Generation,Request.Life,0,0};
    if (!Mode || !PC || !Mode->Combat || !ResolveOwnerCaller(Caller,Failure) || !ValidateCaller(Caller,Line,Failure)) { return false; }
    EnsureBook(Line);
    FLDCombatCaller CombatCaller;
    FString Error;
    if (Queue.IsEmpty() || !Mode->Combat->ResolveControllerCaller(*PC,CombatCaller,Error)) { return false; }
    // A sequence Combat already knows keeps Combat's own answer (a replay or a conflict).
    if (Mode->Combat->QueryActionReceipt(CombatCaller,Request.DirectSequence).Reject!=ELDCombatReject::StaleRequest) { return false; }
    // The shift queue owns this sequence already: it runs once from there, never also as a Direct request.
    const bool bQueuedHere=Queue.ContainsByPredicate([&Request](const FQueuedStep& Step)
        {
            return (Step.bAction || Step.Order.Kind==ELDSpatialOrderKind::CastUnit || Step.Order.Kind==ELDSpatialOrderKind::CastPoint)
                && Step.Action.DirectSequence==Request.DirectSequence;
        });
    const ELDCombatReject Unavailable=bQueuedHere ? ELDCombatReject::RequestConflict
        : Mode->Combat->QueryAvailability(CombatCaller,Request.Entry).Unavailable;
    if (LDOrderRules::SkillRequestReady(Unavailable)) { return false; }
    // Recorded in Combat's receipt window without moving its high-water mark: a replay answers this same refusal and the
    // older queued sequences stay runnable.
    if (bQueuedHere || !Mode->Combat->RecordDirectRefusal(CombatCaller,Request,Unavailable,Out))
    {
        Out={};
        Out.Generation=Request.Generation;
        Out.Life=Request.Life;
        Out.Origin=ELDCombatRequestOrigin::Direct;
        Out.DirectSequence=Request.DirectSequence;
        Out.Entry=Request.Entry;
        Out.Phase=ELDCombatPhase::Rejected;
        Out.Reject=Unavailable;
    }
    if (bQueuedHere) { return true; }
    // Every Q/W attempt is an aggressive intent, refused or not (the D dash is movement, APP_SPEC 7.1).
    if (Mode->Combat->IsAggressiveEntry(Caller.Body,Request.Entry) && !QueueOwedAggression)
    {
        FLDAggressiveIntent Intent;
        Intent.Kind=ELDAggressiveIntentKind::ActivateCharacter;
        Intent.Request={ELDAggressionOrigin::Combat,Request.DirectSequence,0};
        QueueOwedAggression=FOwedAggression{Intent,Caller.Match,Caller.Body};
    }
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_DIRECT_REFUSED sequence=%llu entry=%u reject=%u queued=%d"),Request.DirectSequence,
        uint32(Request.Entry),uint32(Unavailable),Queue.Num());
    return true;
}

void ULDNavigationComponent::AwaitDirectVerdict(uint64 DirectSequence)
{
    if (!DirectSequence) { return; }
    constexpr int32 MaxPressCuts=8;
    if (PressCuts.Num()>=MaxPressCuts) { PressCuts.RemoveAt(0); }
    PressCuts.Add({DirectSequence,QueueStepSerial+1});
    if (Queue.IsEmpty()) { return; }
    // Combat judges a taken request in the next Actions phase; the bound only guards a verdict that never comes.
    constexpr int32 MaxAwaitedDirect=8;
    if (AwaitedDirect.Num()>=MaxAwaitedDirect) { AwaitedDirect.RemoveAt(0); }
    AwaitedDirect.Add({DirectSequence,QueueStepSerial+1});
}

void ULDNavigationComponent::SettleDirectVerdicts(ALDGameMode& Mode)
{
    if (AwaitedDirect.IsEmpty()) { return; }
    auto* PC=Controller();
    FLDCombatCaller CombatCaller;
    FString Error;
    if (!PC || !Mode.Combat || !Mode.Combat->ResolveControllerCaller(*PC,CombatCaller,Error))
    {
        AwaitedDirect.Reset();
        return;
    }
    for (int32 Index=0; Index<AwaitedDirect.Num();)
    {
        const FAwaitedDirect Awaited=AwaitedDirect[Index];
        const FLDCombatActionReceipt Verdict=Mode.Combat->QueryActionReceipt(CombatCaller,Awaited.Sequence);
        if (Verdict.Phase==ELDCombatPhase::Queued) { ++Index; continue; }
        AwaitedDirect.RemoveAt(Index);
        // Admitted: the steps sent before it could never run after it (Combat's Direct window has passed them). A refused
        // request leaves the queue as it was.
        if (Verdict.Phase!=ELDCombatPhase::Rejected) { ClearQueue(ELDOrderFailure::Superseded,Awaited.QueueCut); }
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_DIRECT_VERDICT sequence=%llu phase=%u reject=%u queued=%d"),Awaited.Sequence,
            uint32(Verdict.Phase),uint32(Verdict.Reject),Queue.Num());
    }
}

FLDOrderReceipt ULDNavigationComponent::CancelOrder(const FLDOrderCaller& Caller, const FLDMoveIdentity& Identity,
    ELDOrderCancelReason Reason)
{
    FLDSpatialOrderRequest StopRequest;
    StopRequest.Identity=Identity;
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ValidateCaller(Caller,Identity,Failure)) { return Reply(StopRequest,ELDOrderStatus::Rejected,Failure,false); }
    if (!Identity.Order || uint8(Reason)>uint8(ELDOrderCancelReason::MatchClosed))
    { return Reply(StopRequest,ELDOrderStatus::Rejected,ELDOrderFailure::InvalidRequest,false); }
    EnsureBook(Identity);
    if (const FOrderRecord* Existing=FindRecord(Identity))
    { return Existing->bStop ? Replay(*Existing) : Reply(StopRequest,ELDOrderStatus::Rejected,ELDOrderFailure::RequestConflict,false); }
    if (Identity.Order<=Book.Received.Order || Identity.Epoch<=Book.Received.Epoch)
    { return Reply(StopRequest,ELDOrderStatus::Rejected,ELDOrderFailure::StaleOrder,false); }
    // S drops the shift queue and buffered pre-inputs at once; the current order ends when the Stop activates.
    if (auto* Mode=AuthorityMode(); Mode && Mode->Combat)
    {
        Mode->Combat->ClearPreInputQueue(Caller.Body.Victim.EntityId,ELDCombatReject::Cancelled,LDNavOrdersDetail::FromCancel(Reason));
    }
    ClearQueue(LDNavOrdersDetail::FromCancel(Reason));
    return Enqueue(Caller,StopRequest,true,Reason);
}

FLDOrderReceipt ULDNavigationComponent::QueryOrder(const FLDOrderCaller& Caller, const FLDMoveIdentity& Identity) const
{
    FLDOrderReceipt Out;
    Out.Identity=Identity;
    Out.Status=ELDOrderStatus::Rejected;
    if (!ValidateCaller(Caller,Identity,Out.Failure)) { return Out; }
    if (const FOrderRecord* Record=FindRecord(Identity)) { return Record->Receipt; }
    Out.Failure=Book.IsBoundTo(Identity.Match,Identity.Life) && Identity.Order && Identity.Order<=Book.Received.Order
        ? ELDOrderFailure::Expired : ELDOrderFailure::InvalidRequest;
    return Out;
}

void ULDNavigationComponent::EnsureBook(const FLDMoveIdentity& Identity)
{
    if (Book.IsBoundTo(Identity.Match,Identity.Life)) { return; }
    if (PendingOrder || ActiveOrder || !Queue.IsEmpty() || RunningQueuedAction)
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_STALE_LIFE_ORDERS_ENDED match=%u life=%u"),Book.Match,Book.Life);
        EndLifeOrders(ELDOrderCancelReason::LifeEnded);
    }
    ResetBook();
    Book.Bind(Identity);
}

void ULDNavigationComponent::ResetBook()
{
    Records.Reset();
    Book.Reset();
    QueueOwedAggression.Reset();
}

void ULDNavigationComponent::ResetMatch()
{
    EndLifeOrders(ELDOrderCancelReason::MatchClosed);
    ResetBook();
    Content.Reset();
    // State stamped with the match-relative authority clock (which restarts at 0) never crosses into the next match.
    ForcedRetry.ResetMatch();
    KeptSwingTarget={};
}

void ULDNavigationComponent::TransferReconnectLedgerTo(ULDNavigationComponent& Next)
{
    TOptional<FOwedAggression> Owed=MoveTemp(QueueOwedAggression);
    QueueOwedAggression.Reset();
    if (!Owed && PendingOrder)
    {
        const auto& Pending=*PendingOrder;
        if (Pending.OwedAggression)
        { Owed=FOwedAggression{*Pending.OwedAggression,Pending.Match,Pending.Body}; }
        else if (!Pending.bStop && Pending.Request.IsAggressive())
        { Owed=FOwedAggression{LDNavOrdersDetail::IntentOf(Pending.Request),Pending.Match,Pending.Body}; }
    }
    // Cancel execution, not the same life's already accepted obligation to end protection.
    EndLifeOrders(ELDOrderCancelReason::Left);
    Next.QueueOwedAggression=MoveTemp(Owed);
    Next.Book=Book;
    Next.Records=Records;
    Next.NextReceiptSerial=NextReceiptSerial;
    Next.QueueStepSerial=QueueStepSerial;
    Next.ForcedSerial=ForcedSerial;
}

void ULDNavigationComponent::RestoreLocalOrderCursor(uint32 Order,uint32 CancelEpoch)
{
    Serial=FMath::Max(Serial,Order);
    Epoch=FMath::Max(Epoch,CancelEpoch);
}

// ResetLife on the authority: orders of an older life, or of a body the owner no longer holds, end here.
void ULDNavigationComponent::EndStaleServerOrders()
{
    const auto* Mode=AuthorityMode();
    const auto* PC=Controller();
    if (!Mode || !PC) { return; }
    const bool bOldBook=!Book.IsBoundTo(PC->OwnerState.Match,PC->OwnerState.Life);
    const FLDCombatBodyRef* Bound=ActiveOrder?&ActiveOrder->Body:PendingOrder?&PendingOrder->Body
        : !Queue.IsEmpty()?&Queue[0].Body:nullptr;
    const auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    FLDCombatBodyRef Current;
    const bool bBodyGone=Bound && (!Body || !Mode->ReadBodyRef(*Body,Current) || Current!=*Bound);
    if (bOldBook || bBodyGone) { EndLifeOrders(bOldBook?ELDOrderCancelReason::LifeEnded:ELDOrderCancelReason::Left); }
    if (bOldBook) { ResetBook(); }
}

auto ULDNavigationComponent::FindRecord(const FLDMoveIdentity& Identity) const -> const FOrderRecord*
{ return Records.FindByPredicate([&Identity](const FOrderRecord& Record) { return Record.Request.Identity==Identity; }); }

auto ULDNavigationComponent::FindRecord(const FLDMoveIdentity& Identity) -> FOrderRecord*
{ return Records.FindByPredicate([&Identity](const FOrderRecord& Record) { return Record.Request.Identity==Identity; }); }

// Bounded window: the pending, active and queued identities are never evicted; older identities answer Expired.
void ULDNavigationComponent::AddRecord(const FLDSpatialOrderRequest& Request, bool bStop)
{
    static_assert(LDOrderRules::MaxQueuedSteps+2<MaxOrderRecords,"The record window must outlast every live identity.");
    if (Records.Num()>=MaxOrderRecords)
    {
        const int32 Oldest=Records.IndexOfByPredicate([this](const FOrderRecord& Record)
        {
            return (!PendingOrder || Record.Request.Identity!=PendingOrder->Request.Identity)
                && (!ActiveOrder || Record.Request.Identity!=ActiveOrder->Request.Identity)
                && !Queue.ContainsByPredicate([&Record](const FQueuedStep& Step)
                    { return !Step.bAction && Step.Order.Identity==Record.Request.Identity; });
        });
        if (Oldest!=INDEX_NONE) { Records.RemoveAt(Oldest); }
    }
    FOrderRecord Record;
    Record.Request=Request;
    Record.bStop=bStop;
    Records.Add(MoveTemp(Record));
}

FLDOrderReceipt ULDNavigationComponent::Enqueue(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request,
    bool bStop, ELDOrderCancelReason Reason, const FLDCombatActionRequest* Cast)
{
    int64 NotBefore=0;
    FString Error;
    TOptional<FLDAggressiveIntent> Owed;
    if (!AuthorityMode()->CaptureIncomingTime(NotBefore,Error))
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_INTENT_TIME_REJECTED %s"),*Error);
        return Reply(Request,ELDOrderStatus::Rejected,ELDOrderFailure::MatchEnded,false);
    }
    if (PendingOrder)
    {
        const FPendingOrder Older=MoveTemp(PendingOrder.GetValue());
        PendingOrder.Reset();
        Reply(Older.Request,ELDOrderStatus::Cancelled,bStop?ELDOrderFailure::Stopped:ELDOrderFailure::Superseded,true);
        // A sent aggressive intent that is superseded before Actions still owes its protection removal.
        Owed=Older.OwedAggression.IsSet() ? Older.OwedAggression
            : Older.Request.IsAggressive() && !Older.bStop ? TOptional<FLDAggressiveIntent>(LDNavOrdersDetail::IntentOf(Older.Request))
            : TOptional<FLDAggressiveIntent>();
    }
    Book.Received=Request.Identity;
    FPendingOrder Next;
    Next.Request=Request;
    Next.Match=Caller.Match;
    Next.Body=Caller.Body;
    Next.NotBeforeMs=NotBefore;
    Next.bStop=bStop;
    Next.Reason=Reason;
    Next.OwedAggression=MoveTemp(Owed);
    if (Cast) { Next.Cast=*Cast; }
    PendingOrder=MoveTemp(Next);
    AddRecord(Request,bStop);
    return Reply(Request,ELDOrderStatus::Queued,ELDOrderFailure::None,true);
}

FLDOrderReceipt ULDNavigationComponent::Reply(const FLDSpatialOrderRequest& Request, ELDOrderStatus Outcome,
    ELDOrderFailure Failure, bool bStore, bool bProtectionRemoved, uint64 LifeRevision)
{
    FLDOrderReceipt Receipt;
    Receipt.Identity=Request.Identity;
    Receipt.Kind=Request.Kind;
    Receipt.Status=Outcome;
    Receipt.Failure=Failure;
    Receipt.bProtectionRemoved=bProtectionRemoved;
    Receipt.LifeRevision=LifeRevision;
    return Publish(Receipt,bStore);
}

// Same identity and terms: the existing result is sent again, nothing is executed twice.
FLDOrderReceipt ULDNavigationComponent::Replay(const FOrderRecord& Record)
{
    if (IsHumanOwner()) { ClientOrderReceipt(Record.Receipt); }
    return Record.Receipt;
}

FLDOrderReceipt ULDNavigationComponent::Publish(FLDOrderReceipt Receipt, bool bStore)
{
    if (NextReceiptSerial==MAX_uint64)
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_NAV_RECEIPT_SERIAL_EXHAUSTED order=%u"),Receipt.Identity.Order);
        return Receipt;
    }
    Receipt.ReceiptSerial=++NextReceiptSerial;
    if (bStore)
    {
        if (FOrderRecord* Record=FindRecord(Receipt.Identity)) { Record->Receipt=Receipt; }
    }
    if (IsHumanOwner()) { ClientOrderReceipt(Receipt); }
    return Receipt;
}

FLDOrderReceipt ULDNavigationComponent::MakeReceipt(const FActiveOrder& Order, ELDOrderStatus Outcome, ELDOrderFailure Failure) const
{
    const bool bChase=LDNavOrdersDetail::IsChase(Order.Request,Order.bPinned);
    FLDOrderReceipt Receipt;
    Receipt.Identity=Order.Request.Identity;
    Receipt.Kind=Order.Request.Kind;
    Receipt.Status=Outcome;
    Receipt.Failure=Failure;
    // Only a public ground goal or the approach point of a target this owner currently sees.
    Receipt.bHasGoal=bChase || !Order.Points.IsEmpty();
    Receipt.GoalCm=bChase?Order.TargetFoot:Order.Goal;
    // A pressing pursuit keeps walking inside the attack range, so the owner's prediction must not stop at its edge.
    Receipt.AcceptanceCm=bChase?float(Order.bPress?0.:Order.RangeCm):Order.Acceptance;
    Receipt.bEngaged=Order.bEngaged;
    if ((Order.Request.Kind==ELDSpatialOrderKind::AttackUnit || Order.Request.Kind==ELDSpatialOrderKind::AttackMove)
        && Order.Target.IsValid() && Order.TargetEpoch!=0)
    {
        Receipt.Target=Order.Target;
        Receipt.TargetEpoch=Order.TargetEpoch;
    }
    Receipt.bProtectionRemoved=Order.bProtectionRemoved;
    Receipt.LifeRevision=Order.LifeRevision;
    return Receipt;
}

void ULDNavigationComponent::PublishActive(ELDOrderStatus Outcome)
{
    auto& Order=ActiveOrder.GetValue();
    if (Order.bForced) { return; }
    const FLDOrderReceipt Receipt=MakeReceipt(Order,Outcome,ELDOrderFailure::None);
    Order.bSentGoal=Receipt.bHasGoal;
    Order.SentGoal=Receipt.GoalCm;
    Order.bSentEngaged=Receipt.bEngaged;
    Order.SentTarget=Receipt.Target;
    Order.SentTargetEpoch=Receipt.TargetEpoch;
    Publish(Receipt,true);
}

bool ULDNavigationComponent::LeaseFresh(const ALDGameMode& Mode, const FActiveOrder& Order) const
{ return !Order.bHumanLease || LDCommandLiveness::Fresh(Mode.GetAuthorityNowSeconds(),Order.LastHeartbeat); }

bool ULDNavigationComponent::AuthorizesMove(const FLDMoveIdentity& Identity) const
{
    const auto* Mode=AuthorityMode();
    if (!Mode || !ActiveOrder || Identity!=ActiveOrder->Request.Identity) { return false; }
    const FLDOrderCaller Caller{ActiveOrder->Match,ActiveOrder->Body,Controller()};
    ELDOrderFailure Failure=ELDOrderFailure::None;
    return ValidateCaller(Caller,Identity,Failure) && LeaseFresh(*Mode,*ActiveOrder);
}

FString ULDNavigationComponent::DescribeAuthorityOrder(FVector& OutPoint, bool& bOutHasPoint) const
{
    OutPoint=FVector::ZeroVector;
    bOutHasPoint=false;
    FString Text;
    if (!ActiveOrder) { Text=TEXT("none"); }
    else
    {
        const FActiveOrder& Order=*ActiveOrder;
        Text=Order.bForced ? FString(TEXT("Taunted"))
            : FString::Printf(TEXT("%s#%u"),*LDLog::EnumName(Order.Request.Kind),Order.Request.Identity.Order);
        if (Order.bEngaged) { Text+=TEXT(":engaged"); }
        const bool bTarget=Order.bForced || Order.Request.Kind==ELDSpatialOrderKind::AttackUnit
            || Order.Request.Kind==ELDSpatialOrderKind::CastUnit;
        OutPoint=bTarget ? Order.TargetFoot : Order.Destination;
        bOutHasPoint=!bTarget || Order.bPinned || Order.bEngaged;
    }
    if (PendingOrder) { Text+=TEXT("+pending"); }
    return Text;
}

void ULDNavigationComponent::EndLifeOrders(ELDOrderCancelReason Reason)
{
    const ELDOrderFailure Failure=LDNavOrdersDetail::FromCancel(Reason);
    ClearQueue(Failure);
    // A running queued action belongs to Combat, which ends it with the life or match; the queue only stops waiting.
    RunningQueuedAction=0;
    AwaitedDirect.Reset();
    PressCuts.Reset();
    if (PendingOrder)
    {
        const FPendingOrder Dropped=MoveTemp(PendingOrder.GetValue());
        PendingOrder.Reset();
        Reply(Dropped.Request,ELDOrderStatus::Cancelled,Failure,true);
    }
    EndActive(ELDOrderStatus::Cancelled,Failure,true);
}

void ULDNavigationComponent::EndActive(ELDOrderStatus Outcome, ELDOrderFailure Failure, bool bHalt)
{
    if (!ActiveOrder) { return; }
    const FLDOrderReceipt Receipt=MakeReceipt(*ActiveOrder,Outcome,Failure);
    const FActiveOrder Ended=MoveTemp(ActiveOrder.GetValue());
    ActiveOrder.Reset();
    ReleaseOrderLinks(Ended,true);
    if (auto* PC=bHalt?Controller():nullptr) { LDPathSteering::HaltLocomotion(Cast<ALDCharacter>(PC->GetPawn())); }
    // A forced taunt chase is not the owner's order: it has no record or receipt, and one that stopped by itself is
    // re-created only after an order query interval.
    if (Ended.bForced)
    {
        if (const auto* Mode=AuthorityMode()) { ForcedRetry.Hold(Mode->GetAuthorityNowSeconds(),OrderQueryIntervalSeconds); }
    }
    else
    {
        Publish(Receipt,true);
        SettleStep(Failure);
    }
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_END order=%u epoch=%u status=%u failure=%u"),Ended.Request.Identity.Order,
        Ended.Request.Identity.Epoch,uint32(Outcome),uint32(Failure));
}

void ULDNavigationComponent::SettleStep(ELDOrderFailure Failure)
{
    if (LDOrderRules::QueueAfter(Failure)==LDOrderRules::EQueueAfter::Clear) { ClearQueue(Failure); }
}

void ULDNavigationComponent::SettleQueuedAggression(ALDGameMode& Mode, const FLDGameplayWritePermit& Permit)
{
    if (!QueueOwedAggression) { return; }
    const FOwedAggression Owed=MoveTemp(QueueOwedAggression.GetValue());
    QueueOwedAggression.Reset();
    auto* PC=Controller();
    if (!PC) { return; }
    // An attempt the mode refuses unseen (a brawl countdown) owes nothing.
    if (!Mode.ModeActionsOpen(Owed.Body.Victim.EntityId)) { return; }
    // Removed or NotProtected both settle the debt; a stale life or closed match has nothing left to protect.
    const FLDProtectionReceipt Protection=Mode.EndProtectionForAggressiveIntent(*PC,Owed.Match,Owed.Body,Owed.Intent,Permit);
    if (Protection.Outcome==ELDProtectionOutcome::Rejected)
    { UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_QUEUED_PROTECTION_REJECTED reason=%u"),uint32(Protection.Reason)); }
}

bool ULDNavigationComponent::QueueContinuesWalking() const
{
    return !Queue.IsEmpty() && !Queue[0].bAction && (Queue[0].Order.Kind==ELDSpatialOrderKind::MoveGround
        || Queue[0].Order.Kind==ELDSpatialOrderKind::AttackMove || Queue[0].Order.Kind==ELDSpatialOrderKind::CastPoint);
}

void ULDNavigationComponent::AdvanceQueue(ALDGameMode& Mode)
{
    auto* PC=Controller();
    if (RunningQueuedAction)
    {
        FLDCombatCaller CombatCaller;
        FString Error;
        if (!PC || !Mode.Combat || !Mode.Combat->ResolveControllerCaller(*PC,CombatCaller,Error))
        {
            RunningQueuedAction=0;
            ClearQueue(ELDOrderFailure::NotOwner);
            return;
        }
        // Combat alone decides when the queued action is over: finished, refused, cancelled or expired.
        if (!LDOrderRules::QueuedActionSettled(Mode.Combat->QueryActionReceipt(CombatCaller,RunningQueuedAction).Phase)) { return; }
        RunningQueuedAction=0;
    }
    // Bounded: each pass starts at most the whole queue, and a spatial step waits for its own activation and end.
    for (int32 Guard=LDOrderRules::MaxQueuedSteps; Guard>0 && !Queue.IsEmpty()
        && LDOrderRules::QueueHeadDue(PendingOrder.IsSet(),ActiveOrder.IsSet(),RunningQueuedAction!=0); --Guard)
    {
        FQueuedStep Head=MoveTemp(Queue[0]);
        Queue.RemoveAt(0);
        if (Head.bAction)
        {
            StartQueuedAction(Mode,MoveTemp(Head));
            continue;
        }
        // The head becomes the one pending request and is admitted below exactly like a fresh order.
        FPendingOrder Next;
        Next.Request=Head.Order;
        Next.Cast=Head.Action;
        Next.Match=Head.Match;
        Next.Body=Head.Body;
        Next.NotBeforeMs=Head.NotBeforeMs;
        PendingOrder=MoveTemp(Next);
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_QUEUE_NEXT order=%u left=%d"),Head.Order.Identity.Order,Queue.Num());
    }
}

void ULDNavigationComponent::StartQueuedAction(ALDGameMode& Mode, FQueuedStep Step)
{
    auto* PC=Controller();
    FLDCombatCaller CombatCaller;
    FString Error;
    FLDCombatActionReceipt Receipt;
    if (!PC || !Mode.Combat || !Mode.Combat->ResolveControllerCaller(*PC,CombatCaller,Error))
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_QUEUED_ACTION_CALLER %s"),*Error);
        Receipt.Generation=Step.Action.Generation;
        Receipt.Life=Step.Action.Life;
        Receipt.DirectSequence=Step.Action.DirectSequence;
        Receipt.Entry=Step.Action.Entry;
        Receipt.Phase=ELDCombatPhase::Rejected;
        Receipt.Reject=ELDCombatReject::NotOwner;
        if (PC && IsHumanOwner()) { PC->ClientCombatReceipt(Receipt); }
        return;
    }
    FLDCombatActionRequest Request=Step.Action;
    // A direction step aims from where the body stands now toward its queued ground point; a point under the body
    // keeps the direction it was sent with.
    FVector Direction;
    const auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    if (Step.bAimPoint && Body && LDOrderRules::QueuedAimDirection(ALDCombatDirector::FootOf(*Body),Step.AimCm,Direction))
    { Request.Target.Direction=Direction; }
    // Navigation checked this sequence unseen when it was queued; a newer Direct request judged since does not expire it.
    Receipt=Mode.Combat->SubmitAction(CombatCaller,Request,true);
    if (IsHumanOwner()) { PC->ClientCombatReceipt(Receipt); }
    if (!LDOrderRules::QueuedActionSettled(Receipt.Phase)) { RunningQueuedAction=Request.DirectSequence; }
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_QUEUE_ACTION sequence=%llu entry=%u phase=%u reject=%u left=%d"),Request.DirectSequence,
        uint32(Request.Entry),uint32(Receipt.Phase),uint32(Receipt.Reject),Queue.Num());
}

void ULDNavigationComponent::ReleaseOrderLinks(const FActiveOrder& Order, bool bReleasePin)
{
    auto* Mode=AuthorityMode();
    if (!Mode) { return; }
    // A kick's unreleased swing is withdrawn with its order like an attack's (it is no aggressive intent of its own).
    if ((Order.Request.IsAggressive() || Order.Request.Kind==ELDSpatialOrderKind::KickBag) && Mode->Combat)
    { Mode->Combat->CancelNavAttack(Order.Body.Victim.EntityId,Order.Request.Identity,KeptSwingTarget); }
    if (!Order.bPinned || !bReleasePin) { return; }
    FString Error;
    auto* PC=Controller();
    if (!Mode->Vision || !PC || !Mode->Vision->ReleaseObservedOrder(*PC,Order.Request.Identity,Error))
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_PIN_RELEASE_REFUSED order=%u epoch=%u %s"),Order.Request.Identity.Order,
            Order.Request.Identity.Epoch,*Error);
    }
}

bool ULDNavigationComponent::ProcessAuthorityOrders(const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Mode=AuthorityMode();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None)
    { Error=TEXT("Order activation requires the current Actions permit."); return false; }
    SettleQueuedAggression(*Mode,Permit);
    // Combat judged this phase's Direct requests before any order; an admitted non-Shift one drops older queued steps.
    SettleDirectVerdicts(*Mode);
    {
        auto* Owner=Controller();
        auto* OwnBody=Owner?Cast<ALDCharacter>(Owner->GetPawn()):nullptr;
        FLDCombatBodyRef SelfRef, TaunterRef;
        const bool bOwnBody=OwnBody && OwnBody->GetController()==Owner && Mode->ReadBodyRef(*OwnBody,SelfRef);
        const bool bTaunted=bOwnBody && Mode->Combat && Mode->Combat->ReadTaunter(SelfRef,TaunterRef);
        // A knockback that landed since the last pass drops the current move or attack order (#112 §5).
        if (bOwnBody && Mode->Combat)
        {
            const uint64 Knocks=Mode->Combat->ReadKnockbackSerial(SelfRef);
            const bool bNew=KnockbackBody==SelfRef && Knocks!=SeenKnockbackSerial;
            KnockbackBody=SelfRef;
            SeenKnockbackSerial=Knocks;
            if (bNew && ActiveOrder && !ActiveOrder->bForced) { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::KnockedBack,true); }
        }
        const bool bForced=ActiveOrder.IsSet() && ActiveOrder->bForced;
        switch (LDOrderRules::ForcedOrderStep(bTaunted,bForced,bForced && ActiveOrder->ForcedTarget==TaunterRef))
        {
        case LDOrderRules::EForcedOrder::Begin:
        case LDOrderRules::EForcedOrder::Keep:
            return AdvanceForced(*Mode,*OwnBody,SelfRef,TaunterRef,Permit,Error);
        case LDOrderRules::EForcedOrder::End:
            // The taunt is over: control returns without resuming the order it replaced.
            EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,true);
            break;
        default:
            break;
        }
    }
    // The shift queue's head starts once the body is free of the pending request, the current order and a queued action,
    // and no non-Shift Direct request still waits for Combat's verdict on the steps sent before it.
    if (AwaitedDirect.IsEmpty()) { AdvanceQueue(*Mode); }
    // P1-A knockback hold: a held order waits while its body is off its feet from the push, then goes in the first pass after
    // it stands again, without the activation throttle. Its window is judged first: a held order past it is dropped with a
    // KnockedBack refusal (a refused step, so a queue behind it moves on), even on the step its body lands.
    bool bHeldAirborne=false;
    if (PendingOrder && PendingOrder->bAirborneHold)
    {
        const auto* Holder=Controller();
        const auto* HeldBody=Holder?Cast<ALDCharacter>(Holder->GetPawn()):nullptr;
        const auto* HeldMove=HeldBody?Cast<ULDCharacterMovementComponent>(HeldBody->GetCharacterMovement()):nullptr;
        const LDOrderRules::EAirborneOrder HeldStep=LDOrderRules::AirborneOrderStep(HeldMove && HeldMove->IsKnockbackAirborne(),
            PendingOrder->AirborneSinceMs,Mode->GetAuthorityNowMs());
        if (HeldStep==LDOrderRules::EAirborneOrder::Expired)
        {
            const FPendingOrder LateHeld=MoveTemp(PendingOrder.GetValue());
            PendingOrder.Reset();
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_KNOCKBACK_HOLD_EXPIRED order=%u kind=%u"),LateHeld.Request.Identity.Order,
                uint32(LateHeld.Request.Kind));
            Reply(LateHeld.Request,ELDOrderStatus::Rejected,ELDOrderFailure::KnockedBack,true);
            SettleStep(ELDOrderFailure::KnockedBack);
        }
        bHeldAirborne=HeldStep==LDOrderRules::EAirborneOrder::Hold;
    }
    if (PendingOrder && !bHeldAirborne && Mode->GetAuthorityNowMs()>=PendingOrder->NotBeforeMs
        && (PendingOrder->bStop || PendingOrder->bAirborneHold || Book.ActivationDue(Mode->GetAuthorityNowSeconds()))
        && !ActivatePending(*Mode,Permit,Error)) { return false; }
    if (!ActiveOrder) { return true; }
    auto* PC=Controller();
    auto* Body=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    FLDCombatBodyRef Current;
    if (!Body || Body->GetController()!=PC || !Mode->ReadBodyRef(*Body,Current) || Current!=ActiveOrder->Body
        || ActiveOrder->Match!=Mode->GetMatchContext())
    {
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::StaleLife,false);
        return true;
    }
    if (!LeaseFresh(*Mode,*ActiveOrder))
    {
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::Expired,true);
        return true;
    }
    if (!AdvanceActive(*Mode,*Body,Permit,Error)) { return false; }
    if (!ActiveOrder) { return true; }
    const FActiveOrder& Order=ActiveOrder.GetValue();
    const FLDOrderReceipt Latest=MakeReceipt(Order,ELDOrderStatus::Progress,ELDOrderFailure::None);
    if (Latest.bHasGoal!=Order.bSentGoal || Latest.bEngaged!=Order.bSentEngaged
        || Latest.Target!=Order.SentTarget || Latest.TargetEpoch!=Order.SentTargetEpoch
        || (Latest.bHasGoal && FVector::DistSquared2D(FVector(Latest.GoalCm),Order.SentGoal)>=FMath::Square(GoalShiftCm)))
    { PublishActive(ELDOrderStatus::Progress); }
    return true;
}

bool ULDNavigationComponent::AdvanceForced(ALDGameMode& Mode, ALDCharacter& Body, const FLDCombatBodyRef& Self,
    const FLDCombatBodyRef& Taunter, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const double Now=Mode.GetAuthorityNowSeconds();
    // Every own order (Stop included) is refused while taunted; the identity watermark already advanced at receipt.
    // The forced chase replaces the queue too: nothing queued resumes after the taunt.
    ClearQueue(ELDOrderFailure::Taunted);
    if (PendingOrder && Mode.GetAuthorityNowMs()>=PendingOrder->NotBeforeMs)
    {
        const FPendingOrder Refused=MoveTemp(PendingOrder.GetValue());
        PendingOrder.Reset();
        Reply(Refused.Request,ELDOrderStatus::Rejected,ELDOrderFailure::Taunted,true);
    }
    if (!ActiveOrder || !ActiveOrder->bForced || ActiveOrder->ForcedTarget!=Taunter || ActiveOrder->Body!=Self)
    {
        if (ActiveOrder)
        {
            TGuardValue<FLDCombatBodyRef> Keep(KeptSwingTarget,Taunter);
            EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::Taunted,true);
        }
        if (!ForcedRetry.IsDue(Now)) { return true; }
        if (ForcedSerial==MAX_uint32)
        {
            UE_LOG(LogLDNav,Error,TEXT("LD_NAV_TAUNT_SERIAL_EXHAUSTED"));
            return true;
        }
        FActiveOrder Forced;
        Forced.Request.Identity={Mode.GetMatchContext().Generation,Self.Victim.Life,0,++ForcedSerial};
        Forced.Request.Kind=ELDSpatialOrderKind::AttackUnit;
        Forced.Match=Mode.GetMatchContext();
        Forced.Body=Self;
        Forced.bForced=true;
        Forced.ForcedTarget=Taunter;
        Forced.Surface=GroundSurfaceHint();
        Forced.LastHeartbeat=Forced.LastProgress=Now;
        ActiveOrder=MoveTemp(Forced);
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_TAUNT_FORCED life=%u serial=%u"),Self.Victim.Life,ForcedSerial);
    }
    auto& Order=ActiveOrder.GetValue();
    auto* PC=Controller();
    FGuid Handle;
    uint32 HandleEpoch=0;
    FLDAuthorityTargetSample Sample;
    FString Diagnostic;
    // The taunter is chased only through this observer's own current interval: no hidden position is ever read.
    const ELDObservedResolve Resolved=PC && Mode.Vision && Mode.Vision->FindObservedHandle(*PC,Taunter,Handle,HandleEpoch)
        ? Mode.Vision->ResolveObservedUnit(*PC,Handle,HandleEpoch,ELDObservationPurpose::AttackStart,Sample,&Diagnostic)
        : ELDObservedResolve::TargetUnavailable;
    if (Resolved==ELDObservedResolve::AuthorityFault) { Error=TEXT("Taunt chase observation fault: ")+Diagnostic; return false; }
    if (Resolved!=ELDObservedResolve::Resolved || Sample.Target!=Taunter)
    {
        // Not yet in this observer's sampled view (or just lost): hold; Combat ends a taunt that lost observation.
        Order.bEngaged=false;
        Order.Points.Reset();
        return true;
    }
    if (Order.Target!=Handle || Order.TargetEpoch!=HandleEpoch)
    {
        Order.Target=Handle;
        Order.TargetEpoch=HandleEpoch;
        Order.bForceReplan=true;
    }
    return EngageTarget(Mode,Body,Sample,Permit,Error);
}

bool ULDNavigationComponent::ActivatePending(ALDGameMode& Mode, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const FPendingOrder Next=MoveTemp(PendingOrder.GetValue());
    PendingOrder.Reset();
    auto* PC=Controller();
    const FLDOrderCaller Caller{Next.Match,Next.Body,PC};
    ELDOrderFailure Failure=ELDOrderFailure::None;
    if (!ValidateCaller(Caller,Next.Request.Identity,Failure))
    {
        Reply(Next.Request,ELDOrderStatus::Rejected,Failure,true);
        SettleStep(Failure);
        return true;
    }
    if (Next.OwedAggression.IsSet() && Mode.ModeActionsOpen(Next.Body.Victim.EntityId))
    {
        // Same body and life as the validated newer request; Removed or NotProtected both settle the debt.
        const FLDProtectionReceipt Owed=Mode.EndProtectionForAggressiveIntent(*PC,Next.Match,Next.Body,
            Next.OwedAggression.GetValue(),Permit);
        if (Owed.Outcome==ELDProtectionOutcome::Rejected)
        { UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_OWED_PROTECTION_REJECTED reason=%u"),uint32(Owed.Reason)); }
    }
    if (Next.bStop)
    {
        const ELDOrderFailure Reason=LDNavOrdersDetail::FromCancel(Next.Reason);
        EndActive(ELDOrderStatus::Cancelled,Reason,true);
        Reply(Next.Request,ELDOrderStatus::Cancelled,Reason,true);
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_STOP order=%u epoch=%u"),Next.Request.Identity.Order,Next.Request.Identity.Epoch);
        return true;
    }
    if (!Next.bAirborneHold)
    {
        // P1-A knockback hold: an order arriving while a push carries the body is not admitted at all (admission would plan
        // and steer from mid-push); it waits for the landing, which Advance detects, within KnockbackOrderFreshMs.
        const auto* Pushed=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
        const auto* PushedMove=Pushed?Cast<ULDCharacterMovementComponent>(Pushed->GetCharacterMovement()):nullptr;
        if (PushedMove && PushedMove->IsKnockbackAirborne())
        {
            FPendingOrder Held;
            Held.Request=Next.Request;
            Held.Cast=Next.Cast;
            Held.Match=Next.Match;
            Held.Body=Next.Body;
            Held.NotBeforeMs=Mode.GetAuthorityNowMs()+1;
            Held.QueueCut=Next.QueueCut;
            Held.bAirborneHold=true;
            Held.AirborneSinceMs=Mode.GetAuthorityNowMs();
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_KNOCKBACK_HOLD order=%u kind=%u"),Next.Request.Identity.Order,uint32(Next.Request.Kind));
            PendingOrder=MoveTemp(Held);
            return true;
        }
    }
    else
    {
        // A held order goes in only within its window (Advance drops a late one first; this keeps admission to the same rule).
        const auto* Landed=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
        const auto* LandedMove=Landed?Cast<ULDCharacterMovementComponent>(Landed->GetCharacterMovement()):nullptr;
        if (LDOrderRules::AirborneOrderStep(LandedMove && LandedMove->IsKnockbackAirborne(),Next.AirborneSinceMs,Mode.GetAuthorityNowMs())
            ==LDOrderRules::EAirborneOrder::Expired)
        {
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_KNOCKBACK_HOLD_EXPIRED order=%u kind=%u"),Next.Request.Identity.Order,uint32(Next.Request.Kind));
            Reply(Next.Request,ELDOrderStatus::Rejected,ELDOrderFailure::KnockedBack,true);
            SettleStep(ELDOrderFailure::KnockedBack);
            return true;
        }
    }
    Book.ArmActivation(Mode.GetAuthorityNowSeconds(),OrderQueryIntervalSeconds);
    FActiveOrder Admitted;
    Admitted.Request=Next.Request;
    Admitted.Cast=Next.Cast;
    Admitted.Match=Next.Match;
    Admitted.Body=Next.Body;
    Admitted.bHumanLease=IsHumanOwner();
    Admitted.LastHeartbeat=Admitted.LastProgress=Mode.GetAuthorityNowSeconds();
    if (Next.Request.IsAggressive() && !Mode.ModeActionsOpen(Next.Body.Victim.EntityId))
    {
        Reply(Next.Request,ELDOrderStatus::Rejected,ELDOrderFailure::NotStarted,true);
        SettleStep(ELDOrderFailure::NotStarted);
        return true;
    }
    if (Next.Request.IsAggressive())
    {
        // An admitted aggressive intent ends protection before any target/path check; a later rejection keeps it ended.
        const FLDAggressiveIntent Intent=LDNavOrdersDetail::IntentOf(Next.Request);
        const FLDProtectionReceipt Protection=Mode.EndProtectionForAggressiveIntent(*PC,Next.Match,Next.Body,Intent,Permit);
        if (Protection.Outcome==ELDProtectionOutcome::Rejected)
        {
            const ELDOrderFailure Refused=LDNavOrdersDetail::FromCommit(Protection.Reason);
            Reply(Next.Request,ELDOrderStatus::Rejected,Refused,true);
            SettleStep(Refused);
            return true;
        }
        Admitted.bProtectionRemoved=Protection.bProtectionRemoved;
        Admitted.LifeRevision=Protection.LifeRevision;
    }
    ALDCharacter* PawnBody=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    if (!PawnBody)
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_NAV_ADMIT_MISSING_PAWN order=%u"),Next.Request.Identity.Order);
        Reply(Next.Request,ELDOrderStatus::Rejected,ELDOrderFailure::Dead,true,Admitted.bProtectionRemoved,Admitted.LifeRevision);
        SettleStep(ELDOrderFailure::Dead);
        return true;
    }
    if (!AdmitOrder(Mode,*PawnBody,Permit,Admitted,Failure,Error))
    {
        if (!Error.IsEmpty()) { return false; }
        const auto* Move=Cast<ULDCharacterMovementComponent>(PawnBody->GetCharacterMovement());
        const bool bPlanFailure=Failure==ELDOrderFailure::InvalidGround || Failure==ELDOrderFailure::NoCompletePath;
        const bool bVoluntaryDash=Move && Move->IsDashing() && !Move->IsKnockbackMotion();
        // P1-A knockback hold: under a push (its root motion, or the fall it left) the order waits for the landing instead of
        // being refused, at most LDOrderRules::KnockbackOrderFreshMs from its first refusal; nothing steers the body meanwhile.
        const int64 NowMs=Mode.GetAuthorityNowMs();
        const int64 HeldSinceMs=Next.bAirborneHold?Next.AirborneSinceMs:NowMs;
        const bool bAirborneHold=!bVoluntaryDash && Move && LDOrderRules::AirborneOrderStep(Move->IsKnockbackAirborne(),HeldSinceMs,NowMs)
            ==LDOrderRules::EAirborneOrder::Hold;
        if (bPlanFailure && (bVoluntaryDash || bAirborneHold))
        {
            // Retain spatial orders (including out-of-range AttackUnit/CastUnit whose Plan() maps to NoCompletePath)
            // issued mid-dash while traversing a ramp/step/obstacle; retry normal admission once the dash lands.
            FPendingOrder Retained;
            Retained.Request=Next.Request;
            Retained.Cast=Next.Cast;
            Retained.Match=Next.Match;
            Retained.Body=Next.Body;
            Retained.NotBeforeMs=NowMs+1;
            Retained.QueueCut=Next.QueueCut;
            Retained.bAirborneHold=bAirborneHold;
            Retained.AirborneSinceMs=bAirborneHold?HeldSinceMs:0;
            if (bAirborneHold && !Next.bAirborneHold)
            {
                UE_LOG(LogLDNav,Display,TEXT("LD_NAV_KNOCKBACK_HOLD order=%u kind=%u"),Next.Request.Identity.Order,uint32(Next.Request.Kind));
            }
            PendingOrder=MoveTemp(Retained);
            return true;
        }
        // The previous accepted order keeps running; the rejection still reports the protection change. A refused
        // queued step lets the next one follow.
        Reply(Next.Request,ELDOrderStatus::Rejected,Failure,true,Admitted.bProtectionRemoved,Admitted.LifeRevision);
        SettleStep(Failure);
        return true;
    }
    // An admitted non-Shift cast is the new command: the steps queued before it go now (a refused one kept them).
    if (Next.QueueCut) { ClearQueue(ELDOrderFailure::Superseded,Next.QueueCut); }
    if (ActiveOrder)
    {
        const FLDOrderReceipt Superseded=MakeReceipt(*ActiveOrder,ELDOrderStatus::Cancelled,ELDOrderFailure::Superseded);
        const FActiveOrder Previous=MoveTemp(ActiveOrder.GetValue());
        ActiveOrder.Reset();
        // Re-clicking the target being attacked keeps the unreleased swing (its cadence is already committed); any
        // other replacement still cancels it below.
        if (Admitted.Request.Kind==ELDSpatialOrderKind::AttackUnit && Admitted.bPinned && Previous.Request.IsAggressive()
            && Mode.Combat && Mode.Combat->AdoptNavAttack(Previous.Body.Victim.EntityId,Previous.Request.Identity,
                Admitted.Request.Identity,Admitted.Target,Admitted.TargetEpoch))
        { UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_SWING_KEPT order=%u from=%u"),Admitted.Request.Identity.Order,Previous.Request.Identity.Order); }
        // A newly bound pin already replaced the previous order's pin inside Vision.
        ReleaseOrderLinks(Previous,!Admitted.bPinned);
        Publish(Superseded,true);
    }
    ActiveOrder=MoveTemp(Admitted);
    PublishActive(ELDOrderStatus::Activated);
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_ACCEPT match=%u life=%u order=%u epoch=%u kind=%u goal=%s"),Next.Request.Identity.Match,
        Next.Request.Identity.Life,Next.Request.Identity.Order,Next.Request.Identity.Epoch,uint32(Next.Request.Kind),
        *ActiveOrder->Goal.ToString());
    return true;
}

bool ULDNavigationComponent::AdmitOrder(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit,
    FActiveOrder& Order, ELDOrderFailure& Failure, FString& Error)
{
    const FLDSpatialOrderRequest& Request=Order.Request;
    ELDWorldQueryFailure WorldFailure=ELDWorldQueryFailure::None;
    FString Detail;
    if (Request.Kind==ELDSpatialOrderKind::MoveGround || Request.Kind==ELDSpatialOrderKind::AttackMove)
    {
        FVector Projected;
        if (!Plan(Request.GroundCm,Request.SurfaceHint,LDPathSteering::EGoal::Ground,Order.Points,Projected,WorldFailure,Detail))
        {
            Failure=LDNavOrdersDetail::FromWorld(WorldFailure);
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_REJECT order=%u %s"),Request.Identity.Order,*Detail);
            return false;
        }
        Order.Surface=Request.SurfaceHint;
        Order.Goal=Order.Destination=Projected;
        Order.Acceptance=float(GoalAcceptanceCm);
    }
    else if (Request.Kind==ELDSpatialOrderKind::CastPoint)
    {
        double ReachCm=0;
        FLDCombatEntryView Entry;
        if (!CastReady(Mode,Order.Cast,false,ReachCm,Failure,&Entry)) { return false; }
        Order.Surface=Request.SurfaceHint;
        Order.Destination=Request.GroundCm;
        Order.RangeCm=ReachCm;
        Order.Acceptance=float(ReachCm);
        const FVector Foot=ALDCombatDirector::FootOf(Body);
        // P1-B 地面投掷超射程规则: a ground skill clicked beyond its reach that the sender's rule does not walk in
        // (LDOrderRules::GroundCastPlan, the preview's rule) casts now from where the body stands, on its range's rim toward
        // the click; Combat lands it on the legal ground back along that cast (the shore or a wall's foot, LDGroundLanding).
        ELDGroundOverreach Overreach=ELDGroundOverreach::Smart;
        LDOrderRules::ReadGroundOverreach(Request.GroundOverreach,Overreach);
        if (ELDDemoTargetMode(Entry.TargetMode)==ELDDemoTargetMode::GroundPoint
            && FVector::DistSquared2D(Foot,Request.GroundCm)>FMath::Square(ReachCm)
            && !LDOrderRules::GroundOverreachApproaches(Overreach,Entry.bPrecisePlacement))
        {
            const double RangeCm=FMath::Max(double(Entry.RangeCm),ReachCm);
            FVector Rim=Request.GroundCm;
            LDOrderRules::GroundCastPlan(Foot,Request.GroundCm,RangeCm,Overreach,Entry.bPrecisePlacement,Rim);
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_CAST_POINT_RIM order=%u overreach=%u from=%s to=%s"),Request.Identity.Order,
                uint32(Overreach),*LDLog::Cm(Request.GroundCm),*LDLog::Cm(Rim));
            Order.Destination=Rim;
            Order.RangeCm=RangeCm;
            Order.Points.Reset();
            Order.Goal=Foot;
            Order.Acceptance=float(LDPathSteering::WaypointToleranceCm);
            Order.PointIndex=0;
            Order.BestProgress=0;
            Order.bEngaged=true;
            return true;
        }
        // Already in reach: cast where the body stands (AdvanceCastPoint, this same pass). Otherwise walk toward the point
        // as a clicked ground goal: a point in a wall, on a roof or otherwise unreachable is approached through its nearest
        // reachable navmesh point, and Combat lands the skill on the legal ground back along the cast.
        if (FVector::DistSquared2D(Foot,Request.GroundCm)>FMath::Square(ReachCm))
        {
            FVector Projected;
            if (!Plan(Request.GroundCm,Request.SurfaceHint,LDPathSteering::EGoal::Ground,Order.Points,Projected,WorldFailure,Detail))
            {
                // CB-03: no route toward the point at all leaves the body as close as it gets, so it casts from where it
                // stands (AdvanceCastPoint with no path). Mid-dash it is refused and retried after landing as before.
                const auto* Move=Cast<ULDCharacterMovementComponent>(Body.GetCharacterMovement());
                const bool bNoRoute=WorldFailure==ELDWorldQueryFailure::Unreachable || WorldFailure==ELDWorldQueryFailure::IncompletePath;
                if (!bNoRoute || (Move && Move->IsDashing() && !Move->IsKnockbackMotion()))
                {
                    Failure=LDNavOrdersDetail::FromWorld(WorldFailure);
                    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_REJECT order=%u %s"),Request.Identity.Order,*Detail);
                    return false;
                }
                UE_LOG(LogLDNav,Display,TEXT("LD_NAV_CAST_POINT_IN_PLACE order=%u %s"),Request.Identity.Order,*Detail);
                Order.Points.Reset();
                Order.Goal=ALDCombatDirector::FootOf(Body);
                Order.Acceptance=float(LDPathSteering::WaypointToleranceCm);
                Order.PointIndex=0;
                Order.BestProgress=0;
                return true;
            }
            Order.Goal=Projected;
            // The owner's prediction stops within Acceptance of the projected Goal; the server stops within reach of the
            // requested point. Shrinking the circle by the projection's offset keeps the client from stopping short of
            // the server (both agree along the approach; at worst the client stops a little later).
            Order.Acceptance=float(FMath::Max(ReachCm-FVector::Dist2D(Projected,Request.GroundCm),LDPathSteering::WaypointToleranceCm));
        }
        else { Order.Goal=Request.GroundCm; }
    }
    else if (Request.Kind==ELDSpatialOrderKind::AttackProp)
    {
        ALDBreakableProp* Prop = ALDBreakableProp::FindAt(*GetWorld(), Request.GroundCm);
        const FVector Foot=ALDCombatDirector::FootOf(Body);
        const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
        if (!Prop || !Registry || !Mode.Vision)
        { Failure=ELDOrderFailure::TargetUnavailable; return false; }
        const FVector Near=Prop->NearestSide(Foot);
        const FVector ApproachSide=(Foot-Near).GetSafeNormal2D();
        const FVector Outside=Near+ApproachSide*8.;
        if (Mode.Vision->TraceSight(Foot,Outside,Registry->Revision())!=ELDSightResult::Visible || !Prop->HasClearAttack(Foot))
        { Failure=ELDOrderFailure::TargetUnavailable; return false; }
        FLDCombatBodyRead Read;
        if (!Mode.Combat || !Mode.Combat->ReadCombatBody(Order.Body,Read))
        { Failure=ELDOrderFailure::TargetUnavailable; return false; }
        Order.Prop=Prop;
        Order.PropSerial=Prop->BreakSerial();
        Order.Destination=Prop->AttackPoint();
        Order.TargetFoot=Near;
        Order.RangeCm=Read.AttackRangeCm;
        Order.Acceptance=float(LDPathSteering::WaypointToleranceCm);
        Order.Goal=Foot;
        Order.bEngaged=FVector::Dist2D(Foot,Near)<=Order.RangeCm;
        if (!Order.bEngaged)
        {
            Order.Surface=GroundSurfaceHint();
            const FVector WalkTo=Near+ApproachSide*(Body.GetCapsuleComponent()->GetScaledCapsuleRadius()+32.);
            if (!Plan(WalkTo,Order.Surface,LDPathSteering::EGoal::Body,Order.Points,Order.Goal,WorldFailure,Detail))
            { Failure=LDNavOrdersDetail::FromWorld(WorldFailure); return false; }
        }
    }
    else if (Request.Kind==ELDSpatialOrderKind::KickBag)
    {
        // Its own bag nearest the clicked point; the body walks into basic reach of it and kicks it.
        const FVector Foot=ALDCombatDirector::FootOf(Body);
        FLDCombatBodyRead Read;
        FVector Near;
        if (!Mode.Combat || !Mode.Combat->ReadCombatBody(Order.Body,Read)
            || !Mode.Combat->FindOwnBag(Order.Body.Victim.EntityId,Request.GroundCm,LDNavOrdersDetail::KickPickCm,Order.KickBag)
            || !Mode.Combat->OwnBagNearest(Order.Body.Victim.EntityId,Order.KickBag,Foot,Near))
        { Failure=ELDOrderFailure::TargetUnavailable; return false; }
        Order.Destination=Near;
        Order.TargetFoot=Near;
        Order.RangeCm=Read.AttackRangeCm;
        Order.Acceptance=float(LDPathSteering::WaypointToleranceCm);
        Order.Goal=Foot;
        // A kick admitted in reach may still replan (cover, a wall that slid away), so it keeps its surface either way.
        Order.Surface=GroundSurfaceHint();
        Order.bEngaged=FVector::Dist2D(Foot,Near)<=Order.RangeCm;
        if (!Order.bEngaged)
        {
            const FVector WalkTo=Near+(Foot-Near).GetSafeNormal2D()*(Body.GetCapsuleComponent()->GetScaledCapsuleRadius()+32.);
            if (!Plan(WalkTo,Order.Surface,LDPathSteering::EGoal::Body,Order.Points,Order.Goal,WorldFailure,Detail))
            { Failure=LDNavOrdersDetail::FromWorld(WorldFailure); return false; }
        }
    }
    else if (Request.Kind==ELDSpatialOrderKind::AttackUnit || Request.Kind==ELDSpatialOrderKind::CastUnit)
    {
        auto* PC=Controller();
        double CastReachCm=0;
        if (Request.Kind==ELDSpatialOrderKind::CastUnit && !CastReady(Mode,Order.Cast,true,CastReachCm,Failure)) { return false; }
        FLDAuthorityTargetSample Sample;
        FString Diagnostic;
        const ELDObservedResolve Resolved=Mode.Vision
            ? Mode.Vision->ResolveObservedUnit(*PC,Request.Observed,Request.ObservationEpoch,
                ELDObservationPurpose::NewAttackOrder,Sample,&Diagnostic)
            : ELDObservedResolve::ObserverUnavailable;
        if (Resolved==ELDObservedResolve::AuthorityFault) { Error=TEXT("Attack order observation fault: ")+Diagnostic; return false; }
        // Never falls back to ground or a nearby unit: an unresolved handle is only TargetUnavailable.
        if (Resolved!=ELDObservedResolve::Resolved || Sample.Target.Victim.EntityId==Order.Body.Victim.EntityId)
        { Failure=ELDOrderFailure::TargetUnavailable; return false; }
        FLDCombatBodyRead Read;
        if (!Mode.Combat || !Mode.Combat->ReadCombatBody(Order.Body,Read))
        { Error=TEXT("An admitted attacker has no Combat body read."); return false; }
        Order.Surface=GroundSurfaceHint();
        Order.Target=Request.Observed;
        Order.TargetEpoch=Request.ObservationEpoch;
        Order.TargetFoot=Order.Goal=Sample.FootCm;
        // An attack closes to the attack range, a cast to the skill's own reach.
        Order.RangeCm=Request.Kind==ELDSpatialOrderKind::CastUnit ? CastReachCm : Read.AttackRangeCm;
        Order.Acceptance=float(Order.RangeCm);
        Order.bEngaged=FVector::DistSquared2D(ALDCombatDirector::FootOf(Body),Sample.FootCm)<=FMath::Square(Order.RangeCm);
        if (!Order.bEngaged)
        {
            FVector Projected;
            // The target is a body: against a wall, another body or cutting a corner its foot can sit in Recast's
            // margin, so the chase plans to its nearest navmesh point within one capsule radius.
            if (!Plan(Sample.FootCm,Order.Surface,LDPathSteering::EGoal::Body,Order.Points,Projected,WorldFailure,Detail))
            {
                Failure=ELDOrderFailure::NoCompletePath;
                UE_LOG(LogLDNav,Display,TEXT("LD_NAV_REJECT order=%u %s"),Request.Identity.Order,*Detail);
                return false;
            }
            Order.Goal=Projected;
            Order.PlannedTargetFoot=Sample.FootCm;
            Order.NextChasePlan=Mode.GetAuthorityNowSeconds()+OrderQueryIntervalSeconds;
        }
        FString BindError;
        if (!Mode.Vision->BindObservedOrder(*PC,Request.Identity,Request.Observed,Request.ObservationEpoch,Permit,BindError))
        {
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_REJECT order=%u %s"),Request.Identity.Order,*BindError);
            Failure=ELDOrderFailure::TargetUnavailable;
            return false;
        }
        Order.bPinned=true;
    }
    else
    {
        Failure=ELDOrderFailure::InvalidRequest;
        return false;
    }
    Order.PointIndex=Order.Points.Num()>1?1:0;
    Order.BestProgress=LDPathSteering::AlongPath(Order.Points,Body.GetNavAgentLocation());
    return true;
}

bool ULDNavigationComponent::StartOrderAttack(ALDGameMode& Mode, const FLDGameplayWritePermit& Permit, ALDBreakableProp* Prop,
    const FGuid& KickBag, FLDCombatActionReceipt& Out)
{
    auto* PC=Controller();
    auto& Order=ActiveOrder.GetValue();
    FLDCombatCaller Caller;
    FString Detail;
    if (!PC || !Mode.Combat->ResolveControllerCaller(*PC,Caller,Detail) || Caller.EntityId!=Order.Body.Victim.EntityId)
    { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NotOwner,true); return false; }
    if (Order.AttackCycle==MAX_uint64)
    { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::SequenceExhausted,true); return false; }
    FLDCombatRequestKey Key;
    Key.Origin=ELDCombatRequestOrigin::Nav; Key.Generation=Order.Match.Generation; Key.Entity=Caller.EntityId;
    Key.Life=Order.Body.Victim.Life; Key.Move=Order.Request.Identity; Key.AttackCycle=++Order.AttackCycle;
    Out=Mode.Combat->StartNavAttack(Caller,Key,{},FGuid(),0,Permit,Prop,KickBag);
    return true;
}

bool ULDNavigationComponent::AdvanceActive(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    auto* PC=Controller();
    const ELDSpatialOrderKind Kind=ActiveOrder->Request.Kind;
    if (Kind==ELDSpatialOrderKind::MoveGround) { return true; }
    if (Kind==ELDSpatialOrderKind::CastPoint) { return AdvanceCastPoint(Mode,Body,Permit,Error); }
    if (Kind==ELDSpatialOrderKind::KickBag)
    {
        auto& Order=ActiveOrder.GetValue();
        const FVector Foot=ALDCombatDirector::FootOf(Body);
        FVector Near;
        FLDCombatBodyRead Read;
        if (!Mode.Combat || !Mode.Combat->ReadCombatBody(Order.Body,Read))
        { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NotOwner,true); return true; }
        // The accepted kick holds the order through its windup: it completes once the swing releases (or stops on its own).
        if (Order.bKicked)
        {
            if (!Read.bActionInProgress || Mode.GetAuthorityNowMs()>=Read.ActionReleaseAtMs)
            { EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,true); }
            return true;
        }
        if (!Mode.Combat->OwnBagNearest(Order.Body.Victim.EntityId,Order.KickBag,Foot,Near))
        { EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,true); return true; }
        Order.TargetFoot=Near;
        const bool bMoved=FVector::Dist2D(Near,Order.Destination)>LDNavOrdersDetail::KickReplanCm;
        const bool bArrived=LDPathSteering::AtGoal(Body,Order.Goal,Order.Acceptance);
        const auto WalkUp=[&](double StandoffCm)
        {
            const FVector WalkTo=Near+(Foot-Near).GetSafeNormal2D()*(Body.GetCapsuleComponent()->GetScaledCapsuleRadius()+StandoffCm);
            ELDWorldQueryFailure WorldFailure=ELDWorldQueryFailure::None;
            FString Detail;
            if (!Plan(WalkTo,Order.Surface,LDPathSteering::EGoal::Body,Order.Points,Order.Goal,WorldFailure,Detail)) { return false; }
            Order.Destination=Near;
            Order.PointIndex=Order.Points.Num()>1?1:0;
            Order.BestProgress=LDPathSteering::AlongPath(Order.Points,Body.GetNavAgentLocation());
            Order.LastProgress=Mode.GetAuthorityNowSeconds();
            return true;
        };
        // A wall that slid or rides a body is walked to afresh, even while closing in on it.
        if (bMoved) { Order.bCloseIn=false; }
        // A kick refused for cover walks up to the wall once (bCloseIn) and tries again only on arriving there.
        Order.bEngaged=FVector::Dist2D(Foot,Near)<=Read.AttackRangeCm && (!Order.bCloseIn || bArrived);
        if (!Order.bEngaged)
        {
            if (Order.bCloseIn && !bArrived) { return true; }
            Order.bCloseIn=false;
            // A route that ends short of the wall is planned again from here (the walk only fails when that plan does).
            if (bMoved || bArrived)
            {
                const bool bStuck=!bMoved && Order.bReplanned;
                if (bStuck || !WalkUp(32.)) { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NoCompletePath,true); return true; }
                Order.bReplanned=!bMoved;
            }
            return true;
        }
        if (!Read.bBasicAttackReady) { return true; }
        FLDCombatActionReceipt Kick;
        if (!StartOrderAttack(Mode,Permit,nullptr,Order.KickBag,Kick)) { return true; }
        Order.bKicked=Kick.Phase==ELDCombatPhase::Accepted;
        if (Kick.Phase==ELDCombatPhase::Rejected && Kick.Reject==ELDCombatReject::Blocked)
        {
            // Cover between the body and the wall: walk right up to it once; still covered there, the kick cannot happen.
            if (Order.bCloseIn || !WalkUp(8.)) { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::PathBlocked,true); return true; }
            Order.bCloseIn=true;
            Order.bReplanned=false;
            Order.bEngaged=false;
        }
        return true;
    }
    if (Kind==ELDSpatialOrderKind::AttackProp)
    {
        auto& Order=ActiveOrder.GetValue();
        auto* Prop=Order.Prop.Get();
        if (!Prop || Prop->IsBroken() || Prop->BreakSerial()!=Order.PropSerial)
        { EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,true); return true; }
        const FVector Foot=ALDCombatDirector::FootOf(Body);
        FLDCombatBodyRead Read;
        if (!Mode.Combat || !Mode.Combat->ReadCombatBody(Order.Body,Read))
        { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NotOwner,true); return true; }
        Order.bEngaged=FVector::Dist2D(Foot,Prop->NearestSide(Foot))<=Read.AttackRangeCm;
        if (!Order.bEngaged)
        {
            if (LDPathSteering::AtGoal(Body,Order.Goal,Order.Acceptance))
            { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NoCompletePath,true); }
            return true;
        }
        if (!Prop->HasClearAttack(Foot))
        { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::TargetUnavailable,true); return true; }
        if (Read.bBasicAttackReady)
        {
            FLDCombatActionReceipt Swing;
            StartOrderAttack(Mode,Permit,Prop,FGuid(),Swing);
        }
        return true;
    }
    if (!Mode.Vision || !Mode.Combat) { Error=TEXT("Attack orders require the current Vision and Combat owners."); return false; }
    if (ActiveOrder->bPinned)
    {
        FLDAuthorityTargetSample Sample;
        FString Diagnostic;
        const ELDObservedResolve Resolved=Mode.Vision->ResolveObservedUnit(*PC,ActiveOrder->Target,ActiveOrder->TargetEpoch,
            ELDObservationPurpose::AttackStart,Sample,&Diagnostic);
        if (Resolved==ELDObservedResolve::AuthorityFault) { Error=TEXT("Attack order observation fault: ")+Diagnostic; return false; }
        if (Resolved==ELDObservedResolve::Resolved)
        {
            return Kind==ELDSpatialOrderKind::CastUnit ? AdvanceCast(Mode,Body,Sample,Permit,Error)
                : EngageTarget(Mode,Body,Sample,Permit,Error);
        }
        FLDObservedTerminationFact Termination;
        const bool bDied=Mode.Vision->FindObservedTermination(*PC,ActiveOrder->Target,ActiveOrder->TargetEpoch,Termination);
        // A basic chase that lost sight (past VISION.SightGraceSec) walks on to where the target was last seen, like a ground
        // move: the lock and any windup end with it, and nothing resumes the attack there.
        // Human players only: an opponent AI reads the lost target from the failure and decides for itself.
        if (Kind==ELDSpatialOrderKind::AttackUnit && !bDied && !ActiveOrder->bForced && ActiveOrder->bHumanLease)
        {
            auto& Order=ActiveOrder.GetValue();
            const FVector LastSeen=Order.TargetFoot;
            ReleaseOrderLinks(Order,true);
            Order.bPinned=Order.bEngaged=Order.bCloseIn=Order.bForceReplan=Order.bProgressReplan=Order.bPress=false;
            Order.Target.Invalidate();
            Order.TargetEpoch=0;
            TArray<FVector> Path;
            FVector Projected;
            ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
            FString Detail;
            if (!Plan(LastSeen,Order.Surface,LDPathSteering::EGoal::Ground,Path,Projected,Failure,Detail))
            {
                UE_LOG(LogLDNav,Display,TEXT("LD_NAV_LAST_SEEN_REJECTED order=%u %s"),Order.Request.Identity.Order,*Detail);
                EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::TargetUnavailable,true);
                return true;
            }
            Order.Request.Kind=ELDSpatialOrderKind::MoveGround;
            Order.Destination=Projected;
            Order.Points=MoveTemp(Path);
            Order.PointIndex=Order.Points.Num()>1?1:0;
            Order.Goal=Projected;
            Order.Acceptance=float(GoalAcceptanceCm);
            Order.BestProgress=LDPathSteering::AlongPath(Order.Points,Body.GetNavAgentLocation());
            Order.LastProgress=Mode.GetAuthorityNowSeconds();
            Order.bReplanned=false;
            PublishActive(ELDOrderStatus::Progress);
            return true;
        }
        if (Kind==ELDSpatialOrderKind::AttackUnit || Kind==ELDSpatialOrderKind::CastUnit || !bDied)
        {
            // Lost sight cancels a cast lock, a dead target ends the pursuit. A windup at this target is cancelled with the
            // order: its release needs the target observed.
            EndActive(bDied?ELDOrderStatus::Completed:ELDOrderStatus::Cancelled,
                bDied?ELDOrderFailure::TargetDied:ELDOrderFailure::TargetUnavailable,true);
            return true;
        }
        // AttackMove saw its target die: drop it, then search again or continue to the fixed destination.
        auto& Order=ActiveOrder.GetValue();
        ReleaseOrderLinks(Order,true);
        Order.bPinned=Order.bEngaged=Order.bCloseIn=Order.bForceReplan=Order.bProgressReplan=false;
        Order.Target.Invalidate();
        Order.TargetEpoch=0;
        TArray<FVector> Path;
        FVector Projected;
        ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
        FString Detail;
        if (!Plan(Order.Destination,Order.Surface,LDPathSteering::EGoal::Ground,Path,Projected,Failure,Detail))
        {
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_RESUME_REJECTED order=%u %s"),Order.Request.Identity.Order,*Detail);
            EndActive(ELDOrderStatus::Cancelled,LDNavOrdersDetail::FromWorld(Failure),true);
            return true;
        }
        Order.Points=MoveTemp(Path);
        Order.PointIndex=Order.Points.Num()>1?1:0;
        Order.Goal=Projected;
        Order.Acceptance=float(GoalAcceptanceCm);
        Order.BestProgress=LDPathSteering::AlongPath(Order.Points,Body.GetNavAgentLocation());
        Order.LastProgress=Mode.GetAuthorityNowSeconds();
        Order.bReplanned=false;
    }
    if (Kind!=ELDSpatialOrderKind::AttackMove)
    {
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::TargetUnavailable,true);
        return true;
    }
    FLDAuthorityTargetSample Sample;
    bool bFound=false;
    if (!AcquireTarget(Mode,Body,Permit,Sample,bFound,Error)) { return false; }
    if (bFound) { return EngageTarget(Mode,Body,Sample,Permit,Error); }
    // Arriving with no current target completes the order; an attack-move is not a permanent attack toggle.
    if (LDPathSteering::AtGoal(Body,ActiveOrder->Goal,ActiveOrder->Acceptance))
    { EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,!QueueContinuesWalking()); }
    return true;
}

// Nearest currently visible candidate within min(vision, 2 x attack range); ties by the smaller observer handle.
bool ULDNavigationComponent::AcquireTarget(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit,
    FLDAuthorityTargetSample& Out, bool& bFound, FString& Error)
{
    bFound=false;
    auto& Order=ActiveOrder.GetValue();
    auto* PC=Controller();
    const auto* Loaded=DemoContent();
    FLDCombatBodyRead Read;
    if (!Loaded || !Mode.Combat->ReadCombatBody(Order.Body,Read))
    { Error=TEXT("Attack-move acquisition requires the approved content and the attacker's Combat body."); return false; }
    const auto& Vision=Loaded->Get().Parameters.VisionRadiusCm;
    const double VisionCm=Vision.Denominator>0?double(Vision.Numerator)/double(Vision.Denominator):0.;
    const double Radius=FMath::Min(VisionCm,2.*Read.AttackRangeCm);
    if (!(Radius>0) || !FMath::IsFinite(Radius))
    { Error=TEXT("Attack-move acquisition radius is not a positive approved distance."); return false; }
    FLDWorldView View;
    FString ViewError;
    if (!Mode.Vision->EnumerateVisibleUnits(*PC,ELDObservationPurpose::AttackMoveCandidate,View,ViewError))
    {
        // No authorized frame yet (for example right after a new life): no candidate this step.
        UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_ACQUIRE_NO_FRAME %s"),*ViewError);
        return true;
    }
    const FVector Foot=ALDCombatDirector::FootOf(Body);
    const int32 BestIndex=LDOrderRules::NearestCandidate(View.Units,Foot,Radius,Order.Body.Victim.EntityId);
    if (BestIndex==INDEX_NONE) { return true; }
    const FLDObservedUnitView* Best=&View.Units[BestIndex];
    FString Diagnostic;
    const ELDObservedResolve Resolved=Mode.Vision->ResolveObservedUnit(*PC,Best->Handle,Best->ObservationEpoch,
        ELDObservationPurpose::AttackMoveCandidate,Out,&Diagnostic);
    if (Resolved==ELDObservedResolve::AuthorityFault) { Error=TEXT("Attack-move candidate observation fault: ")+Diagnostic; return false; }
    FString BindError;
    if (Resolved!=ELDObservedResolve::Resolved || Out.Target.Victim.EntityId==Order.Body.Victim.EntityId
        || !Mode.Vision->BindObservedOrder(*PC,Order.Request.Identity,Best->Handle,Best->ObservationEpoch,Permit,BindError))
    {
        UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_ACQUIRE_SKIPPED %s %s"),*Diagnostic,*BindError);
        return true;
    }
    Order.bPinned=true;
    Order.Target=Best->Handle;
    Order.TargetEpoch=Best->ObservationEpoch;
    Order.bEngaged=Order.bCloseIn=Order.bReplanned=Order.bProgressReplan=false;
    Order.bForceReplan=true;
    Order.LastProgress=Mode.GetAuthorityNowSeconds();
    bFound=true;
    return true;
}

bool ULDNavigationComponent::EngageTarget(ALDGameMode& Mode, ALDCharacter& Body, const FLDAuthorityTargetSample& Sample,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto& Order=ActiveOrder.GetValue();
    FLDCombatBodyRead Read;
    if (!Mode.Combat->ReadCombatBody(Order.Body,Read)) { Error=TEXT("An attack order lost its attacker's Combat body read."); return false; }
    const FVector Foot=ALDCombatDirector::FootOf(Body);
    const FVector PreviousTargetFoot=Order.TargetFoot;
    Order.TargetFoot=Sample.FootCm;
    Order.RangeCm=Read.AttackRangeCm;
    const bool bInRange=FVector::DistSquared2D(Foot,Sample.FootCm)<=FMath::Square(Read.AttackRangeCm);
    if (!bInRange) { Order.bCloseIn=false; }
    bool bStarted=false;
    if (bInRange && Read.bBasicAttackReady)
    {
        FLDCombatCaller Caller;
        FString CallerError;
        if (!Mode.Combat->ResolveControllerCaller(*Controller(),Caller,CallerError) || Caller.EntityId!=Order.Body.Victim.EntityId)
        {
            UE_LOG(LogLDNav,Error,TEXT("LD_NAV_ATTACK_CALLER_UNRESOLVED %s"),*CallerError);
            EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NotOwner,true);
            return true;
        }
        if (Order.AttackCycle==MAX_uint64)
        {
            EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::SequenceExhausted,true);
            return true;
        }
        // Each repeat is a new Nav request of the same order; Combat alone allocates the action token.
        FLDCombatRequestKey AttackKey;
        AttackKey.Origin=ELDCombatRequestOrigin::Nav;
        AttackKey.Generation=Order.Match.Generation;
        AttackKey.Entity=Caller.EntityId;
        AttackKey.Life=Order.Body.Victim.Life;
        AttackKey.Move=Order.Request.Identity;
        AttackKey.AttackCycle=++Order.AttackCycle;
        const FLDCombatActionReceipt Attack=Mode.Combat->StartNavAttack(Caller,AttackKey,Sample.Target,Order.Target,Order.TargetEpoch,Permit);
        if (Attack.Phase!=ELDCombatPhase::Rejected) { bStarted=true; Order.bCloseIn=false; }
        else if (Attack.Reject==ELDCombatReject::OutOfRange || Attack.Reject==ELDCombatReject::Blocked)
        { Order.bCloseIn=Order.bForceReplan=true; }
    }
    // No idle gaps in a basic-attack chase (2026-11-07): a basic due now lands later in this Actions phase wherever the
    // target is, so only an action still winding up holds the body; in range while the beat is not ready yet, a target
    // walking away is pressed instead of waited for at the range edge (LDOrderRules::ActionHoldsChase / ChasePress).
    const bool bActing=bStarted || LDOrderRules::ActionHoldsChase(Read.bActionInProgress,Read.ActionEntry,Read.ActionReleaseAtMs,
        Mode.GetAuthorityNowMs());
    LDOrderRules::FChasePressInput Press;
    Press.bWasPressing=Order.bPress;
    Press.bInRange=bInRange;
    Press.bActing=bActing;
    Press.bAttackAllowed=Read.bAttackAllowed;
    Press.bBeatReady=Read.bBasicAttackReady;
    Press.bCloseIn=Order.bCloseIn;
    Press.AttackerFootCm=Foot;
    Press.PreviousTargetFootCm=PreviousTargetFoot;
    Press.TargetFootCm=Sample.FootCm;
    Order.bPress=LDOrderRules::ChasePress(Press);
    const bool bWasEngaged=Order.bEngaged;
    Order.bEngaged=bActing || (bInRange && !Order.bCloseIn && !Order.bPress);
    if (Order.bEngaged) { return true; }
    // Leaving a hold (windup, landed swing, in-range wait): the path predates the hold, so the pursuit plans afresh now
    // rather than walking the stale route until the target-moved/interval throttle allows a new plan.
    if (bWasEngaged) { Order.bForceReplan=true; }
    return ChaseTarget(Mode,Body,Sample,Error);
}

bool ULDNavigationComponent::AdvanceCast(ALDGameMode& Mode, ALDCharacter& Body, const FLDAuthorityTargetSample& Sample,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto& Order=ActiveOrder.GetValue();
    Order.TargetFoot=Sample.FootCm;
    const bool bInRange=FVector::DistSquared2D(ALDCombatDirector::FootOf(Body),Sample.FootCm)<=FMath::Square(Order.RangeCm);
    if (!bInRange) { Order.bCloseIn=false; }
    if (bInRange)
    {
        FLDCombatActionRequest Request=Order.Cast;
        Request.Target.Observed=Order.Target;
        Request.Target.ObservationEpoch=Order.TargetEpoch;
        bool bRetry=false;
        ELDCombatReject Reject=ELDCombatReject::None;
        if (!TryNavCast(Mode,Request,Permit,bRetry,Reject,Error)) { return false; }
        if (!bRetry) { return true; }
        // The own windup holds the cast in place; out of reach or sight closes in further.
        if (Reject==ELDCombatReject::Busy) { Order.bEngaged=true; return true; }
        Order.bCloseIn=Order.bForceReplan=true;
    }
    Order.bEngaged=bInRange && !Order.bCloseIn;
    if (Order.bEngaged) { return true; }
    return ChaseTarget(Mode,Body,Sample,Error);
}

bool ULDNavigationComponent::TryNavCast(ALDGameMode& Mode, const FLDCombatActionRequest& Request,
    const FLDGameplayWritePermit& Permit, bool& bRetry, ELDCombatReject& Reject, FString& Error)
{
    bRetry=false;
    Reject=ELDCombatReject::None;
    FLDCombatCaller Caller;
    FString CallerError;
    if (!Mode.Combat || !Mode.Combat->ResolveControllerCaller(*Controller(),Caller,CallerError)
        || Caller.EntityId!=ActiveOrder->Body.Victim.EntityId)
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_NAV_CAST_CALLER_UNRESOLVED %s"),*CallerError);
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NotOwner,true);
        return true;
    }
    FLDCombatActionReceipt Receipt;
    bool bFinal=false;
    if (!Mode.Combat->StartNavCast(Caller,Request,Permit,Receipt,bFinal,Error,ActiveOrder->Request.bQueue)) { return false; }
    Reject=Receipt.Reject;
    if (!bFinal)
    {
        bRetry=true;
        return true;
    }
    // Cast (or refused for good): the order ends and the body stands; a queue waits for the cast to settle.
    if (!LDOrderRules::QueuedActionSettled(Receipt.Phase)) { RunningQueuedAction=Request.DirectSequence; }
    const bool bCast=Receipt.Phase!=ELDCombatPhase::Rejected;
    UE_LOG(LogLDNav,Display,TEXT("LD_NAV_CAST order=%u sequence=%llu phase=%u reject=%u"),ActiveOrder->Request.Identity.Order,
        Request.DirectSequence,uint32(Receipt.Phase),uint32(Receipt.Reject));
    EndActive(bCast?ELDOrderStatus::Completed:ELDOrderStatus::Cancelled,bCast?ELDOrderFailure::None:ELDOrderFailure::CastRefused,true);
    return true;
}

bool ULDNavigationComponent::AdvanceCastPoint(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    auto& Order=ActiveOrder.GetValue();
    const FVector Foot=ALDCombatDirector::FootOf(Body);
    if (FVector::DistSquared2D(Foot,Order.Destination)>FMath::Square(Order.RangeCm))
    {
        // Still walking. CB-03: an arrival at the planned end still short of reach (no complete path into reach) is as
        // close as the body gets, so it casts from there toward the aimed point; Combat clamps a ground point to the
        // authored reach and a direction skill flies its own range.
        if (!Order.Points.IsEmpty() && !LDPathSteering::AtGoal(Body,Order.Goal,LDPathSteering::WaypointToleranceCm)) { return true; }
        if (!Order.bEngaged)
        {
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_CAST_POINT_SHORT order=%u short_by=%.0f"),Order.Request.Identity.Order,
                FVector::Dist2D(Foot,Order.Destination)-Order.RangeCm);
        }
    }
    // In reach (or as close as it gets): aim from where the body stands now at the aimed point.
    FLDCombatActionRequest Request=Order.Cast;
    FVector Direction;
    if (Request.Target.Kind==ELDCombatTargetKind::Point) { Request.Target.Point=Order.Destination; }
    else if (LDOrderRules::QueuedAimDirection(Foot,Order.Destination,Direction)) { Request.Target.Direction=Direction; }
    Order.bEngaged=true;
    bool bRetry=false;
    ELDCombatReject Reject=ELDCombatReject::None;
    if (!TryNavCast(Mode,Request,Permit,bRetry,Reject,Error)) { return false; }
    // Only the own windup (Busy) keeps a point cast waiting where it stands.
    if (bRetry && Reject!=ELDCombatReject::Busy)
    {
        UE_LOG(LogLDNav,Warning,TEXT("LD_NAV_CAST_POINT_RETRY order=%u reject=%u"),Order.Request.Identity.Order,uint32(Reject));
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::CastRefused,true);
    }
    return true;
}

bool ULDNavigationComponent::CastReady(ALDGameMode& Mode, const FLDCombatActionRequest& Cast, bool bUnit, double& OutReachCm,
    ELDOrderFailure& Failure, FLDCombatEntryView* OutEntry)
{
    OutReachCm=0;
    // Readiness first (2026-11-06 decision): a skill that could not be cast anyway never starts a walk. The own windup
    // (Busy) only delays the cast.
    FLDCombatCaller CombatCaller;
    FString CallerError;
    auto* PC=Controller();
    if (!PC || !Mode.Combat || !Mode.Combat->ResolveControllerCaller(*PC,CombatCaller,CallerError))
    {
        Failure=ELDOrderFailure::NotOwner;
        return false;
    }
    const FLDCombatEntryView Entry=Mode.Combat->QueryAvailability(CombatCaller,Cast.Entry);
    const ELDDemoTargetMode TargetMode=ELDDemoTargetMode(Entry.TargetMode);
    const bool bModeFits=bUnit ? TargetMode==ELDDemoTargetMode::Unit
        : (TargetMode==ELDDemoTargetMode::GroundPoint && Cast.Target.Kind==ELDCombatTargetKind::Point)
            || ((TargetMode==ELDDemoTargetMode::DirectionProjectile || TargetMode==ELDDemoTargetMode::DirectionCone
                    || TargetMode==ELDDemoTargetMode::DirectionLine)
                && Cast.Target.Kind==ELDCombatTargetKind::Direction);
    ELDCombatReject Refused=LDOrderRules::SkillRequestReady(Entry.Unavailable) ? ELDCombatReject::None : Entry.Unavailable;
    if (Refused==ELDCombatReject::None && (Entry.DefinitionId.IsNone() || Entry.RangeCm<=0 || !bModeFits))
    { Refused=ELDCombatReject::SourceUnavailable; }
    if (Refused!=ELDCombatReject::None)
    {
        RefuseCast(Cast,Refused);
        Failure=ELDOrderFailure::CastRefused;
        return false;
    }
    OutReachCm=FMath::Max(double(Entry.RangeCm)-CastMarginCm,1.);
    if (OutEntry) { *OutEntry=Entry; }
    return true;
}

void ULDNavigationComponent::RefuseCast(const FLDCombatActionRequest& Cast, ELDCombatReject Reason)
{
    FLDCombatActionReceipt Receipt;
    Receipt.Generation=Cast.Generation;
    Receipt.Life=Cast.Life;
    Receipt.Origin=ELDCombatRequestOrigin::Direct;
    Receipt.DirectSequence=Cast.DirectSequence;
    Receipt.Entry=Cast.Entry;
    Receipt.Phase=ELDCombatPhase::Rejected;
    Receipt.Reject=Reason;
    if (auto* PC=Controller(); PC && IsHumanOwner()) { PC->ClientCombatReceipt(Receipt); }
}

bool ULDNavigationComponent::ChaseTarget(ALDGameMode& Mode, ALDCharacter& Body, const FLDAuthorityTargetSample& Sample, FString& Error)
{
    auto& Order=ActiveOrder.GetValue();
    const double Now=Mode.GetAuthorityNowSeconds();
    const bool bTargetMoved=FVector::DistSquared2D(Sample.FootCm,Order.PlannedTargetFoot)>=FMath::Square(GoalShiftCm);
    if (!Order.bForceReplan && !Order.Points.IsEmpty() && !(bTargetMoved && Now>=Order.NextChasePlan)) { return true; }
    const bool bProgressReplan=Order.bProgressReplan;
    Order.bForceReplan=Order.bProgressReplan=false;
    Order.NextChasePlan=Now+OrderQueryIntervalSeconds;
    TArray<FVector> Path;
    FVector Projected;
    ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
    FString Detail;
    if (Plan(Sample.FootCm,Order.Surface,LDPathSteering::EGoal::Body,Path,Projected,Failure,Detail))
    {
        Order.Points=MoveTemp(Path);
        Order.PointIndex=Order.Points.Num()>1?1:0;
        Order.Goal=Projected;
        Order.PlannedTargetFoot=Sample.FootCm;
        Order.BestProgress=LDPathSteering::AlongPath(Order.Points,Body.GetNavAgentLocation());
        return true;
    }
    if (bProgressReplan || Order.Points.IsEmpty())
    {
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_CHASE_UNREACHABLE order=%u %s"),Order.Request.Identity.Order,*Detail);
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::NoCompletePath,true);
        return true;
    }
    UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_CHASE_REPLAN_DEFERRED order=%u %s"),Order.Request.Identity.Order,*Detail);
    return true;
}

// Voluntary steering only while the order is moving; engaged or arrived orders hold position.
FVector ULDNavigationComponent::AuthoritySteering(const ALDCharacter& Body)
{
    auto& Order=ActiveOrder.GetValue();
    if (Order.bEngaged || Order.Points.IsEmpty()) { return FVector::ZeroVector; }
    const FVector Foot=Body.GetNavAgentLocation();
    if (LDNavOrdersDetail::IsChase(Order.Request,Order.bPinned))
    {
        if (!Order.bCloseIn && !Order.bPress && FVector::DistSquared2D(Foot,Order.TargetFoot)<=FMath::Square(Order.RangeCm))
        { return FVector::ZeroVector; }
    }
    else if (Order.Request.Kind==ELDSpatialOrderKind::AttackMove && LDPathSteering::AtGoal(Body,Order.Goal,Order.Acceptance))
    { return FVector::ZeroVector; }
    else if (Order.Request.Kind==ELDSpatialOrderKind::CastPoint
        && FVector::DistSquared2D(Foot,Order.Destination)<=FMath::Square(Order.RangeCm))
    { return FVector::ZeroVector; }
    // P1-A: a wall raised on the walk's end since it was planned moves that end out beside the wall; the arrival follows it.
    const FVector PlannedEnd=Order.Points.Last();
    LDPathSteering::RouteAroundCreations(Order.Points,Order.PointIndex,Body);
    if ((Order.Request.Kind==ELDSpatialOrderKind::MoveGround || Order.Request.Kind==ELDSpatialOrderKind::AttackMove)
        && !Order.Points.Last().Equals(PlannedEnd,.01))
    {
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_END_OUT_OF_CREATION order=%u from=%s to=%s"),Order.Request.Identity.Order,
            *LDLog::Cm(PlannedEnd),*LDLog::Cm(Order.Points.Last()));
        Order.Goal=Order.Points.Last();
    }
    // Bodies pass each other while walking (soft collision), so the rest space needs no avoidance of other contenders.
    return LDPathSteering::Steering(Order.Points,Order.PointIndex,Body);
}

void ULDNavigationComponent::TrackProgress(const ALDCharacter& Body, double Now, bool bMoving)
{
    auto& Order=ActiveOrder.GetValue();
    // A ledge traversal can make vertical progress without planar progress. Keep the accepted route through
    // native falling; a new grounded route can only be planned after landing.
    if (Body.GetCharacterMovement()->IsFalling()) { Order.LastProgress=Now; return; }
    const FVector Foot=Body.GetNavAgentLocation();
    const bool bChase=LDNavOrdersDetail::IsChase(Order.Request,Order.bPinned);
    if (!bMoving || (bChase && FVector::DistSquared2D(Foot,Order.TargetFoot)<=FMath::Square(Order.RangeCm)))
    {
        Order.LastProgress=Now;
        return;
    }
    const double Progress=LDPathSteering::AlongPath(Order.Points,Foot);
    if (Progress>=Order.BestProgress+10) { Order.BestProgress=Progress; Order.LastProgress=Now; }
    if (Now-Order.LastProgress<OrderNoProgressSeconds) { return; }
    if (Order.bReplanned)
    {
        const auto* Capsule=Body.GetCapsuleComponent();
        FHitResult Obstacle;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(DemoBlockedOrder),false,&Body);
        const FVector Direction=Order.Points.IsValidIndex(Order.PointIndex)?
            (Order.Points[Order.PointIndex]-Foot).GetSafeNormal2D():FVector::ZeroVector;
        Body.GetWorld()->SweepSingleByChannel(Obstacle,Body.GetActorLocation(),
            Body.GetActorLocation()+Direction*Capsule->GetScaledCapsuleRadius()*2,FQuat::Identity,
            Capsule->GetCollisionObjectType(),Capsule->GetCollisionShape(),Query);
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_BLOCKED order=%u foot=%s goal=%s next=%s point=%d/%d floor=%s floor_actor=%s obstacle=%s obstacle_component=%s impact=%s normal=%s"),
            Order.Request.Identity.Order,*Foot.ToString(),*Order.Goal.ToString(),
            Order.Points.IsValidIndex(Order.PointIndex)?*Order.Points[Order.PointIndex].ToString():TEXT("missing"),
            Order.PointIndex,Order.Points.Num(),
            *GetNameSafe(Body.GetCharacterMovement()->CurrentFloor.HitResult.GetComponent()),
            *GetNameSafe(Body.GetCharacterMovement()->CurrentFloor.HitResult.GetActor()),
            *GetNameSafe(Obstacle.GetActor()),*GetNameSafe(Obstacle.GetComponent()),
            *Obstacle.ImpactPoint.ToString(),*Obstacle.ImpactNormal.ToString());
        EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::PathBlocked,true);
        return;
    }
    Order.bReplanned=true;
    Order.LastProgress=Now;
    ++Replans;
    if (LDPathSteering::TryBlockerDetour(Order.Points, Order.PointIndex, Body))
    {
        Order.BestProgress=LDPathSteering::AlongPath(Order.Points, Foot);
        return;
    }
    if (bChase)
    {
        // Pursuit replans toward the target's current authorized position in the next Actions phase.
        Order.bForceReplan=Order.bProgressReplan=true;
        return;
    }
    TArray<FVector> Path;
    FVector Projected;
    ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
    FString Detail;
    if (!Plan(Order.Goal,Order.Surface,LDPathSteering::EGoal::Ground,Path,Projected,Failure,Detail))
    {
        UE_LOG(LogLDNav,Display,TEXT("LD_NAV_REPLAN_REJECTED order=%u %s"),Order.Request.Identity.Order,*Detail);
        EndActive(ELDOrderStatus::Cancelled,LDNavOrdersDetail::FromWorld(Failure),true);
        return;
    }
    Order.Points=MoveTemp(Path);
    Order.PointIndex=Order.Points.Num()>1?1:0;
    Order.BestProgress=0;
}

// A ground walk arrives inside its acceptance radius, or quietly beside the bodies that already stand on its spot (#97).
bool ULDNavigationComponent::GroundArrived(const ALDCharacter& Body, const FActiveOrder& Order) const
{
    return LDPathSteering::AtGoal(Body,Order.Goal,Order.Acceptance) || LDPathSteering::BlockedAtHeldGoal(Body,Order.Goal);
}

bool ULDNavigationComponent::AdvanceAuthorityMotion(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Ref,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Mode=AuthorityMode();
    ALDCharacter* Body=nullptr;
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Motion)!=ELDCommitReject::None
        || Mode->ResolveBody(Step.Match,Ref,Body)!=ELDCommitReject::None || Body->GetController()!=Controller())
    { Error=TEXT("Ground motion requires the registered body's Motion permit."); return false; }
    if (ActiveOrder && (ActiveOrder->Body!=Ref || ActiveOrder->Match!=Step.Match))
    { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::StaleLife,true); }
    else if (ActiveOrder && !LeaseFresh(*Mode,*ActiveOrder))
    { EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::Expired,true); }
    // An arrival with a queued walk behind it keeps its momentum; the next step activates in the next Actions phase.
    if (ActiveOrder && ActiveOrder->Request.Kind==ELDSpatialOrderKind::MoveGround && GroundArrived(*Body,*ActiveOrder))
    { EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,!QueueContinuesWalking()); }
    // Rooted or stunned bodies get no voluntary input; committed root motion (dashes, jumps) still integrates natively.
    const bool bRooted=Mode->Combat && Mode->Combat->IsMoveBlocked(*Body);
    auto* Movement=Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
    if (!Movement)
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_NAV_MISSING_MOVEMENT body=%s"),*LDLog::Id(Ref.Victim.EntityId));
        Error=TEXT("Registered body is missing its Demo character movement component.");
        return false;
    }
    const bool bVoluntaryDashingBefore=Movement->IsDashing() && !Movement->IsKnockbackMotion();
    if (VoluntaryDashBody!=Ref)
    {
        VoluntaryDashBody=Ref;
        bWasVoluntaryDashing=false;
    }
    const FVector Input=ActiveOrder && !bRooted && !bVoluntaryDashingBefore ? AuthoritySteering(*Body) : FVector::ZeroVector;
    if (!Movement->AdvanceAuthorityMovement(Step,Ref,Input,Permit,Error)) { return false; }
    const bool bVoluntaryDashingAfter=Movement->IsDashing() && !Movement->IsKnockbackMotion();
    const bool bDashJustFinished=(bWasVoluntaryDashing || bVoluntaryDashingBefore) && !bVoluntaryDashingAfter;
    bWasVoluntaryDashing=bVoluntaryDashingAfter;
    if (!ActiveOrder) { return true; }
    if (bDashJustFinished)
    {
        auto& Order=ActiveOrder.GetValue();
        Order.LastProgress=Step.EndServerSeconds;
        if (LDNavOrdersDetail::IsChase(Order.Request,Order.bPinned))
        {
            Order.bForceReplan=true;
        }
        else if (Order.Request.Kind==ELDSpatialOrderKind::MoveGround || Order.Request.Kind==ELDSpatialOrderKind::AttackMove)
        {
            TArray<FVector> Path;
            FVector Projected;
            ELDWorldQueryFailure PlanFailure=ELDWorldQueryFailure::None;
            FString Detail;
            if (Plan(Order.Destination,Order.Surface,LDPathSteering::EGoal::Ground,Path,Projected,PlanFailure,Detail))
            {
                Order.Points=MoveTemp(Path);
                Order.PointIndex=Order.Points.Num()>1?1:0;
                Order.Goal=Projected;
                Order.BestProgress=LDPathSteering::AlongPath(Order.Points,Body->GetNavAgentLocation());
                Order.bReplanned=false;
                PublishActive(ELDOrderStatus::Progress);
            }
        }
    }
    if (ActiveOrder->Request.Kind==ELDSpatialOrderKind::MoveGround && GroundArrived(*Body,*ActiveOrder))
    {
        EndActive(ELDOrderStatus::Completed,ELDOrderFailure::None,!QueueContinuesWalking());
        return true;
    }
    if (bVoluntaryDashingAfter) { ActiveOrder->LastProgress=Step.EndServerSeconds; return true; }
    TrackProgress(*Body,Step.EndServerSeconds,!Input.IsNearlyZero());
    return true;
}

bool ULDNavigationComponent::ActivateBufferedCast(const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest& CastReq,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Mode=AuthorityMode();
    auto* PC=Controller();
    ALDCharacter* Body=PC?::Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    FLDCombatBodyRef Current;
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None
        || !PC || !Body || Body->GetController()!=PC || !Mode->ReadBodyRef(*Body,Current))
    {
        ReplyBufferedCastCancelled(Request,CastReq,ELDOrderFailure::Dead,ELDCombatReject::Dead);
        return true;
    }
    TOptional<FLDAggressiveIntent> Owed;
    if (PendingOrder)
    {
        const FPendingOrder Older=MoveTemp(PendingOrder.GetValue());
        PendingOrder.Reset();
        Reply(Older.Request,ELDOrderStatus::Cancelled,ELDOrderFailure::Superseded,true);
        Owed=Older.OwedAggression.IsSet() ? Older.OwedAggression
            : Older.Request.IsAggressive() && !Older.bStop ? TOptional<FLDAggressiveIntent>(LDNavOrdersDetail::IntentOf(Older.Request))
            : TOptional<FLDAggressiveIntent>();
    }
    FPendingOrder Next;
    Next.Request=Request;
    Next.Cast=CastReq;
    Next.Match=Mode->GetMatchContext();
    Next.Body=Current;
    Next.NotBeforeMs=Mode->GetAuthorityNowMs();
    Next.QueueCut=QueueStepSerial+1;
    Next.OwedAggression=MoveTemp(Owed);
    PendingOrder=MoveTemp(Next);
    if (!ActivatePending(*Mode,Permit,Error)) { return false; }
    if (!ActiveOrder || ActiveOrder->Request.Identity!=Request.Identity) { return true; }
    if (!AdvanceActive(*Mode,*Body,Permit,Error)) { return false; }
    if (ActiveOrder && ActiveOrder->Request.Identity==Request.Identity)
    {
        const FLDOrderReceipt Latest=MakeReceipt(*ActiveOrder,ELDOrderStatus::Progress,ELDOrderFailure::None);
        if (Latest.bHasGoal!=ActiveOrder->bSentGoal || Latest.bEngaged!=ActiveOrder->bSentEngaged
            || Latest.Target!=ActiveOrder->SentTarget || Latest.TargetEpoch!=ActiveOrder->SentTargetEpoch)
        {
            PublishActive(ELDOrderStatus::Progress);
        }
    }
    return true;
}

void ULDNavigationComponent::ReplyBufferedCastCancelled(const FLDSpatialOrderRequest& Request,
    const FLDCombatActionRequest& Cast, ELDOrderFailure OrderFailure, ELDCombatReject DirectReason)
{
    Reply(Request,ELDOrderStatus::Cancelled,OrderFailure,true);
    RefuseCast(Cast,DirectReason);
}

bool ULDNavigationComponent::ReadPinnedTargetFoot(FVector& OutFootCm) const
{
    if (!ActiveOrder || !ActiveOrder->bPinned || !ActiveOrder->Request.IsAggressive())
    {
        OutFootCm=FVector::ZeroVector;
        return false;
    }
    OutFootCm=ActiveOrder->TargetFoot;
    return true;
}

bool ULDNavigationComponent::IsActiveCastOrderInFlight() const
{
    return ActiveOrder.IsSet()
        && (ActiveOrder->Request.Kind==ELDSpatialOrderKind::CastUnit
            || ActiveOrder->Request.Kind==ELDSpatialOrderKind::CastPoint);
}

void ULDNavigationComponent::SupersedeCastOrder(uint64 DirectSequence)
{
    if (!IsActiveCastOrderInFlight()) { return; }
    const auto* PC=Controller();
    const auto* Body=PC?::Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    const auto* Move=Body?::Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement()):nullptr;
    // Like a newer non-Shift order, the press also replaces the Shift steps behind the walk: none starts while it winds up.
    // Only the steps sent before the press: one sent after it was meant to follow the press.
    const FAwaitedDirect* Press=DirectSequence?PressCuts.FindByPredicate([DirectSequence](const FAwaitedDirect& Each)
        {return Each.Sequence==DirectSequence;}):nullptr;
    ClearQueue(ELDOrderFailure::Superseded,Press?Press->QueueCut:MAX_uint64);
    EndActive(ELDOrderStatus::Cancelled,ELDOrderFailure::Superseded,!(Move && Move->IsDashing()));
}
