#include "Combat/LDCombatDirector.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDCombatDuel.h"
#include "Framework/LDPacingTypes.h"
#include "World/LDBreakableProp.h"
#include "LDPropHits.h"
#include "Combat/LDCombatCues.h"
#include "Combat/LDGroundLanding.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatSourceRules.h"
#include "Navigation/LDOrderRules.h"
#include "Navigation/LDNavigationComponent.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDControlRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDSkillGrowth.h"
#include "Development/LDProgressionRules.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDCampDirector.h"
#include "Engine/World.h"

namespace LDCA
{
    constexpr int32 MaxRecentReceipts=32;
    constexpr int32 MaxPendingDirect=8;
    // A dash with no legal first segment is refused before any cost is paid.
    constexpr double DashProbeCm=20.;
    // CONTENT_AND_BALANCE monster Attack row: single-target melee at 1.0 AD. The monster
    // catalog row carries the AttackP2 value only, so the approved ratio is fixed here.
    constexpr int64 MonsterBasicADRatioBp=10000;

    double ToDouble(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    bool IsContenderEntry(ELDCombatEntry Entry)
    {
        return Entry==ELDCombatEntry::Q || Entry==ELDCombatEntry::W || Entry==ELDCombatEntry::E || Entry==ELDCombatEntry::Dash;
    }

    bool SameTerms(const FLDCombatActionRequest& A, const FLDCombatActionRequest& B)
    {
        return A.Generation==B.Generation && A.Life==B.Life && A.DirectSequence==B.DirectSequence && A.Entry==B.Entry
            && A.Target.Kind==B.Target.Kind && A.Target.Observed==B.Target.Observed
            && A.Target.ObservationEpoch==B.Target.ObservationEpoch
            && FVector(A.Target.Direction).Equals(FVector(B.Target.Direction),0.0001)
            && FVector(A.Target.Point).Equals(FVector(B.Target.Point),0.0001)
            && A.Target.ServerBody==B.Target.ServerBody && A.ExpectedSourceRevision==B.ExpectedSourceRevision;
    }

    bool ValidDirection(const FVector& Direction)
    {
        return !Direction.ContainsNaN() && FMath::Abs(Direction.Z)<=0.01
            && FMath::IsNearlyEqual(Direction.Size2D(),1.,0.02);
    }

    const FLDDemoEffectDefinition* FindEffect(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
    { return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==Op; }); }

    bool ValidPoint(const FVector& Point)
    { return !Point.ContainsNaN() && FMath::Abs(Point.X)<=1.e6 && FMath::Abs(Point.Y)<=1.e6 && FMath::Abs(Point.Z)<=1.e6; }

    // The authority facing turns to what an accepted action aims at; the rear-arc judgement reads this facing.
    void FaceToward(ALDCharacter& Actor, const FVector& Point)
    {
        const FVector Foot=ALDCombatDirector::FootOf(Actor);
        const FVector Planar(Point.X-Foot.X,Point.Y-Foot.Y,0);
        if (!Planar.ContainsNaN() && Planar.SizeSquared()>=1.) { Actor.SetFacing(Planar.Rotation().Yaw); }
    }

    void FaceAlong(ALDCharacter& Actor, const FVector& Direction)
    { if (!Direction.ContainsNaN() && !Direction.IsNearlyZero()) { Actor.SetFacing(Direction.Rotation().Yaw); } }
}

const FLDDemoStatPackage* SelfBuffPackage(const FLDBodyCombatState& Body, const FLDDemoEffectDefinition& Buff)
{
    if (Buff.ByStat.Num()!=int32(ELDMilestoneStat::Count)) { return nullptr; }
    const LDMilestones::FStatPoints& Points=Body.AttributeProjection.StatPoints;
    int32 Top=0;
    for (int32 Index=1;Index<Buff.ByStat.Num();++Index) { if (Points.Points[Index]>Points.Points[Top]) { Top=Index; } }
    return &Buff.ByStat[Top];
}

FLDCombatEntityRecord* ALDCombatDirector::FindRecord(const FGuid& Entity) { return Records.Find(Entity); }
const FLDCombatEntityRecord* ALDCombatDirector::FindRecord(const FGuid& Entity) const { return Records.Find(Entity); }

FLDBodyCombatState* ALDCombatDirector::FindBody(const FLDCombatBodyRef& Ref, ALDCharacter** OutActor)
{
    if (OutActor) { *OutActor=nullptr; }
    for (auto& Pair : Bodies)
    {
        if (Pair.Key.IsValid() && Pair.Value.Victim==Ref.Victim && Pair.Value.Identity==Ref.BodyIdentity)
        {
            if (OutActor) { *OutActor=Pair.Key.Get(); }
            return &Pair.Value;
        }
    }
    return nullptr;
}

const FLDBodyCombatState* ALDCombatDirector::FindBody(const FLDCombatBodyRef& Ref, ALDCharacter** OutActor) const
{ return const_cast<ALDCombatDirector*>(this)->FindBody(Ref,OutActor); }

FLDBodyCombatState* ALDCombatDirector::FindEntityBody(const FGuid& Entity, ALDCharacter** OutActor)
{
    if (OutActor) { *OutActor=nullptr; }
    for (auto& Pair : Bodies)
    {
        if (Pair.Key.IsValid() && Pair.Value.Victim.EntityId==Entity)
        {
            if (OutActor) { *OutActor=Pair.Key.Get(); }
            return &Pair.Value;
        }
    }
    return nullptr;
}

const FLDBodyCombatState* ALDCombatDirector::FindEntityBody(const FGuid& Entity, ALDCharacter** OutActor) const
{ return const_cast<ALDCombatDirector*>(this)->FindEntityBody(Entity,OutActor); }

bool ALDCombatDirector::ResolveControllerCaller(const AController& Controller, FLDCombatCaller& Out, FString& Error) const
{
    Out={};
    auto* Mode=Core();
    auto* PC=Cast<ALDPlayerController>(const_cast<AController*>(&Controller));
    const FGuid Contender=Mode && PC ? Mode->ContenderId(PC) : FGuid();
    if (!Contender.IsValid() || !Mode->IsMemberPresent(Contender) || !Records.Contains(Contender))
    {
        Error=TEXT("NotOwner: the controller is not a present contender of the current match.");
        return false;
    }
    Out={Mode->GetMatchContext(),ELDVictimKind::Contender,Contender,PC};
    Error.Reset();
    return true;
}

void ALDCombatDirector::StoreReceipt(FLDCombatEntityRecord& Record, const FLDCombatActionRequest& Request, FLDCombatActionReceipt Receipt)
{
    if (Record.ReceiptRevision==MAX_uint64) { return; }
    Receipt.ReceiptRevision=++Record.ReceiptRevision;
    if (auto* Existing=Record.Recent.FindByPredicate([&Request](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Request.DirectSequence; }))
    {
        // #198 §10: a request is refused once, when its receipt first turns Rejected.
        if (Existing->Receipt.Phase!=ELDCombatPhase::Rejected && Receipt.Phase==ELDCombatPhase::Rejected)
        { LedgerActionRefused(Record.Entity,Receipt.Reject); }
        Existing->Receipt=Receipt;
        return;
    }
    if (Receipt.Phase==ELDCombatPhase::Rejected) { LedgerActionRefused(Record.Entity,Receipt.Reject); }
    Record.Recent.Add({Request,Receipt});
    if (Record.Recent.Num()>LDCA::MaxRecentReceipts) { Record.Recent.RemoveAt(0,Record.Recent.Num()-LDCA::MaxRecentReceipts); }
}

void ALDCombatDirector::SendReceipt(const FLDCombatEntityRecord& Record, const FLDCombatActionReceipt& Receipt) const
{
    if (Record.Kind!=ELDVictimKind::Contender) { return; }
    const auto* Mode=Core();
    if (auto* PC=Mode?Mode->FindContenderController(Record.Entity):nullptr) { PC->ClientCombatReceipt(Receipt); }
}

void ALDCombatDirector::FinishAction(FLDBodyCombatState& Body, ELDCombatReject Reason, bool bReleased)
{
    if (!Body.Action.IsSet()) { return; }
    UE_LOG(LogLDCombat,Verbose,TEXT("LD_COMBAT_ACTION_END token=%llu released=%d reason=%u"),Body.Action->Token,bReleased,uint8(Reason));
    // A contender's basic windup cut before its release moment (a dash, a skill, S, control, a lost target) swung
    // nothing, so it gives back the cadence it committed at its start. A swing refused at its release spent it.
    const auto* Mode=Core();
    if (!bReleased && Body.Action->Kind==ELDCombatActionKind::Basic && !Body.Action->bMonsterSpecial && Mode
        && Mode->GetAuthorityNowMs()<Body.Action->ReleaseAtMs)
    {
        if (auto* Record=FindRecord(Body.Victim.EntityId); Record && Record->Kind==ELDVictimKind::Contender)
        { Record->NextAttackAtMs=FMath::Min(Record->NextAttackAtMs,Body.Action->StartedAtMs); }
    }
    // charge: the charging slow ends with its windup (the next temporary refresh drops it from the move speed).
    if (const FGuid ChargeSlow=Body.Action->ChargeSlowId; ChargeSlow.IsValid())
    { Body.Slows.RemoveAll([&ChargeSlow](const FLDCombatSlow& Row) { return Row.EffectId==ChargeSlow; }); }
    Body.Action.Reset();
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
}

void ALDCombatDirector::AbandonAction(FLDBodyCombatState& Body, ELDCombatReject Reason)
{
    if (!Body.Action.IsSet()) { return; }
    const FLDCombatAction Action=Body.Action.GetValue();
    FinishAction(Body,Reason,false);
    auto* Record=Action.Key.Origin==ELDCombatRequestOrigin::Direct ? FindRecord(Action.Key.Entity) : nullptr;
    const auto* Known=Record ? Record->Recent.FindByPredicate([&Action](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Action.Key.DirectSequence; }) : nullptr;
    // An expired window entry has nobody left to read it; the Nav origin reports through its order.
    if (!Known) { return; }
    FLDCombatActionReceipt Receipt=Known->Receipt;
    Receipt.CombatToken=Action.Token;
    Receipt.Phase=ELDCombatPhase::Rejected;
    Receipt.Reject=Reason;
    // The entry exists, so StoreReceipt updates it in place and Known stays valid.
    StoreReceipt(*Record,Known->Request,Receipt);
    SendReceipt(*Record,Known->Receipt);
}

bool ALDCombatDirector::DashCancelsOwnWindup(const FLDBodyCombatState& Body, ELDCombatEntry Entry, int64 NowMs) const
{
    return Body.Victim.Kind==ELDVictimKind::Contender && !Body.bPendingDeath && Body.Action.IsSet()
        && LDCombatPreInput::DashCancelsWindup(Entry,Body.Action->Kind==ELDCombatActionKind::Ability,Body.Action->Entry,
            Body.Action->ReleaseAtMs,NowMs);
}

void ALDCombatDirector::CancelWindupForDash(FLDCombatEntityRecord& Record, FLDBodyCombatState& Body, int64 NowMs)
{
    if (!Body.Action.IsSet()) { return; }
    const ELDCombatEntry Cancelled=Body.Action->Entry;
    const ELDCombatActionKind WindupKind=Body.Action->Kind;
    const FLDCombatAction Cut=Body.Action.GetValue();
    // Unreleased: nothing was paid; the receipt says it was cancelled.
    AbandonAction(Body,ELDCombatReject::Cancelled);
    PayDuelFeint(Record,Body,Cut,NowMs,TEXT("dash"));
    if (WindupKind!=ELDCombatActionKind::Ability || Record.bUnlimitedSkills) { return; }
    const FLDDemoContentSnapshot* Content=Catalog();
    FLDCombatTrack* Track=TrackFor(Record,Cancelled);
    if (!Content || !Track) { return; }
    // COMBAT.DashCancelRecastSec instead of the skill's cooldown (a cooldown already running stays).
    Track->ReadyAtMs=FMath::Max(Track->ReadyAtMs,NowMs+FMath::Max<int64>(Content->Get().Parameters.DashCancelRecastMs,0));
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DASH_CANCEL t=%lld src=%s entry=%u recast_ms=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        uint32(Cancelled),Content->Get().Parameters.DashCancelRecastMs);
}

// Every queued Direct request (held behind an own windup included) ends with a terminal receipt, never silently.
void ALDCombatDirector::ClosePending(ELDCombatReject Reason)
{
    for (auto& Pair : Records) { ClosePending(Pair.Value,Reason); }
}

void ALDCombatDirector::ClosePending(FLDCombatEntityRecord& Record, ELDCombatReject Reason)
{
    {
        const TArray<FLDCombatActionRequest> Pending=MoveTemp(Record.Pending);
        Record.Pending.Reset();
        for (const auto& Request : Pending)
        {
            FLDCombatActionReceipt Closed;
            Closed.Generation=Request.Generation;
            Closed.Life=Request.Life;
            Closed.DirectSequence=Request.DirectSequence;
            Closed.Entry=Request.Entry;
            Closed.Phase=ELDCombatPhase::Rejected;
            Closed.Reject=Reason;
            StoreReceipt(Record,Request,Closed);
            if (const auto* Stored=Record.Recent.FindByPredicate([&Request](const FLDCombatDirectEntry& Entry)
                { return Entry.Request.DirectSequence==Request.DirectSequence; }))
            { SendReceipt(Record,Stored->Receipt); }
        }
    }
    ClearPreInputQueue(Record.Entity,Reason,
        Reason==ELDCombatReject::Dead ? ELDOrderFailure::Dead
        : Reason==ELDCombatReject::MatchClosed ? ELDOrderFailure::MatchEnded
        : ELDOrderFailure::Stopped);
}

void ALDCombatDirector::EndMatchActions()
{
    RemoveBags([](const FLDCombatBag&) { return true; });
    Tapes.Reset();
    LinkFeet.Reset();
    GroundEffects.Reset();
    MonsterStrikes.Reset();
    ContactMotion.Reset();
    ClosePending(ELDCombatReject::MatchClosed);
    for (auto& Pair : Bodies)
    {
        AbandonAction(Pair.Value,ELDCombatReject::MatchClosed);
        Pair.Value.DashContact.Reset();
    }
}

FLDCombatActionReceipt ALDCombatDirector::SubmitAction(const FLDCombatCaller& Caller, const FLDCombatActionRequest& Request,
    bool bQueuedStep)
{
    FLDCombatActionReceipt Receipt;
    Receipt.Generation=Request.Generation;
    Receipt.Life=Request.Life;
    Receipt.Origin=ELDCombatRequestOrigin::Direct;
    Receipt.DirectSequence=Request.DirectSequence;
    Receipt.Entry=Request.Entry;
    const auto Refuse=[&Receipt](ELDCombatReject Reason) { Receipt.Phase=ELDCombatPhase::Rejected; Receipt.Reject=Reason; return Receipt; };
    auto* Mode=Core();
    if (!Mode || !Catalog()) { return Refuse(ELDCombatReject::AuthorityDataUnavailable); }
    if (Caller.Match!=Mode->GetMatchContext() || Request.Generation!=Caller.Match.Generation) { return Refuse(ELDCombatReject::StaleMatch); }
    if (!Mode->IsGameplayWriteOpen(Caller.Match)) { return Refuse(ELDCombatReject::MatchClosed); }
    auto* Record=FindRecord(Caller.EntityId);
    if (!Record || Record->Kind!=Caller.Kind) { return Refuse(ELDCombatReject::NotOwner); }
    const bool Camp=Caller.Kind==ELDVictimKind::CampMember;
    bool Shape=Request.DirectSequence!=0 && Request.Life!=0 && (Camp ? Request.Entry==ELDCombatEntry::Basic : LDCA::IsContenderEntry(Request.Entry));
    switch (Request.Target.Kind)
    {
    case ELDCombatTargetKind::Missing:
    case ELDCombatTargetKind::Self:
        // A self skill may carry the pointer's heading (a dash card on it heads there); none is zero.
        Shape&=!Camp && !Request.Target.Observed.IsValid() && !Request.Target.ObservationEpoch && !Request.Target.ServerBody.IsValid()
            && (FVector(Request.Target.Direction).IsZero() || LDCA::ValidDirection(Request.Target.Direction));
        break;
    case ELDCombatTargetKind::Unit:
        // A locked wall or tape may carry the line it lies along (the drag from the press); none is zero.
        Shape&=(Camp ? Request.Target.ServerBody.IsValid() && !Request.Target.Observed.IsValid()
            : Request.Target.Observed.IsValid() && Request.Target.ObservationEpoch!=0 && !Request.Target.ServerBody.IsValid())
            && (FVector(Request.Target.Direction).IsZero() || LDCA::ValidDirection(Request.Target.Direction));
        break;
    case ELDCombatTargetKind::Direction:
        Shape&=!Camp && LDCA::ValidDirection(Request.Target.Direction) && !Request.Target.ServerBody.IsValid();
        break;
    case ELDCombatTargetKind::Point:
    case ELDCombatTargetKind::Prop:
        Shape&=!Camp && LDCA::ValidPoint(Request.Target.Point) && !Request.Target.Observed.IsValid()
            && !Request.Target.ObservationEpoch && !Request.Target.ServerBody.IsValid();
        break;
    default:
        Shape=false;
    }
    if (!Shape) { return Refuse(ELDCombatReject::InvalidRequest); }
    const auto* Known=Record->Recent.FindByPredicate([&Request](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Request.DirectSequence; });
    switch (LDCombatSourceRules::DirectSequenceVerdict(Known!=nullptr,Known && LDCA::SameTerms(Known->Request,Request),
        Request.DirectSequence,Record->DirectHighWater,bQueuedStep))
    {
    case ELDDirectSequenceVerdict::Replay: return Known->Receipt;
    case ELDDirectSequenceVerdict::Conflict: return Refuse(ELDCombatReject::RequestConflict);
    case ELDDirectSequenceVerdict::Expired: return Refuse(ELDCombatReject::ReceiptExpired);
    default: break;
    }
    Record->DirectHighWater=FMath::Max(Record->DirectHighWater,Request.DirectSequence);
    if (Request.DirectSequence<=Record->CancelledThrough)
    {
        Refuse(ELDCombatReject::Cancelled);
        StoreReceipt(*Record,Request,Receipt);
        return Receipt;
    }
    const auto* Body=FindEntityBody(Caller.EntityId);
    if (!Body || Body->bPendingDeath || Body->Victim.Life!=Request.Life)
    {
        Refuse(!Body || Body->bPendingDeath ? ELDCombatReject::Dead : ELDCombatReject::StaleLife);
        StoreReceipt(*Record,Request,Receipt);
        return Receipt;
    }
    if (Record->Pending.Num()>=LDCA::MaxPendingDirect)
    {
        Refuse(ELDCombatReject::CapacityUnavailable);
        StoreReceipt(*Record,Request,Receipt);
        return Receipt;
    }
    Receipt.Phase=ELDCombatPhase::Queued;
    Receipt.Reject=ELDCombatReject::None;
    if (!bQueuedStep && ShouldBufferPreInput(Caller.EntityId,Request.Entry))
    {
        StoreReceipt(*Record,Request,Receipt);
        FPendingCombatIntent Buffered;
        Buffered.Entry=Request.Entry;
        Buffered.CastMode=ELDCombatPreInputMode::Direct;
        Buffered.AimDirection=Request.Target.Direction;
        Buffered.GroundPointCm=Request.Target.Point;
        Buffered.ExpiresAtMs=Mode->GetAuthorityNowMs()+LDCombatPreInput::HoldWindowMs;
        Buffered.Action=Request;
        BufferPreInputIntent(Caller.EntityId,MoveTemp(Buffered));
        const auto* Stored=Record->Recent.FindByPredicate([&Request](const FLDCombatDirectEntry& Entry)
            { return Entry.Request.DirectSequence==Request.DirectSequence; });
        return Stored ? Stored->Receipt : Receipt;
    }
    Record->Pending.Add(Request);
    StoreReceipt(*Record,Request,Receipt);
    return Record->Recent.Last().Receipt;
}

FLDCombatActionReceipt ALDCombatDirector::CancelAction(const FLDCombatCaller& Caller, const FLDCombatCancelRequest& Request)
{
    FLDCombatActionReceipt Receipt;
    Receipt.Generation=Request.Generation;
    Receipt.Life=Request.Life;
    Receipt.DirectSequence=Request.ThroughDirectSequence;
    Receipt.Phase=ELDCombatPhase::Rejected;
    auto* Mode=Core();
    auto* Record=FindRecord(Caller.EntityId);
    if (!Mode || Caller.Match!=Mode->GetMatchContext() || Request.Generation!=Caller.Match.Generation)
    { Receipt.Reject=ELDCombatReject::StaleMatch; return Receipt; }
    if (!Record || Record->Kind!=Caller.Kind || !Request.ThroughDirectSequence)
    { Receipt.Reject=!Record ? ELDCombatReject::NotOwner : ELDCombatReject::InvalidRequest; return Receipt; }
    auto* CurrentBody=FindEntityBody(Caller.EntityId);
    if (!CurrentBody || CurrentBody->Victim.Life!=Request.Life)
    { Receipt.Reject=ELDCombatReject::StaleLife; return Receipt; }
    Record->CancelledThrough=FMath::Max(Record->CancelledThrough,Request.ThroughDirectSequence);
    for (int32 Index=Record->Pending.Num()-1; Index>=0; --Index)
    {
        const auto Pending=Record->Pending[Index];
        if (Pending.DirectSequence>Record->CancelledThrough) { continue; }
        Record->Pending.RemoveAt(Index);
        FLDCombatActionReceipt Cancelled;
        Cancelled.Generation=Pending.Generation;
        Cancelled.Life=Pending.Life;
        Cancelled.DirectSequence=Pending.DirectSequence;
        Cancelled.Entry=Pending.Entry;
        Cancelled.Phase=ELDCombatPhase::Rejected;
        Cancelled.Reject=ELDCombatReject::Cancelled;
        StoreReceipt(*Record,Pending,Cancelled);
        SendReceipt(*Record,Record->Recent.Last().Receipt);
    }
    ClearPreInputQueue(Caller.EntityId,ELDCombatReject::Cancelled,ELDOrderFailure::Stopped);
    // Interruptible work only: an unreleased Direct windup at or below the stop bound ends without cost.
    if (auto* Body=FindEntityBody(Caller.EntityId); Body && Body->Action.IsSet()
        && Body->Action->Key.Origin==ELDCombatRequestOrigin::Direct
        && Body->Action->Key.DirectSequence<=Record->CancelledThrough)
    {
        const FLDCombatAction Cut=Body->Action.GetValue();
        AbandonAction(*Body,ELDCombatReject::Cancelled);
        PayDuelFeint(*Record,*Body,Cut,Mode->GetAuthorityNowMs(),TEXT("stop"));
    }
    Receipt.Phase=ELDCombatPhase::Finished;
    Receipt.Reject=ELDCombatReject::Cancelled;
    return Receipt;
}

FLDCombatActionReceipt ALDCombatDirector::QueryActionReceipt(const FLDCombatCaller& Caller, uint64 DirectSequence) const
{
    FLDCombatActionReceipt Receipt;
    Receipt.DirectSequence=DirectSequence;
    Receipt.Phase=ELDCombatPhase::Rejected;
    const auto* Mode=Core();
    const auto* Record=FindRecord(Caller.EntityId);
    if (!Mode || Caller.Match!=Mode->GetMatchContext() || !Record || Record->Kind!=Caller.Kind)
    { Receipt.Reject=ELDCombatReject::StaleMatch; return Receipt; }
    if (const auto* Known=Record->Recent.FindByPredicate([DirectSequence](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==DirectSequence; }))
    { return Known->Receipt; }
    Receipt.Reject=DirectSequence<=Record->DirectHighWater ? ELDCombatReject::ReceiptExpired : ELDCombatReject::StaleRequest;
    return Receipt;
}

bool ALDCombatDirector::ResolveUnitTarget(const FLDCombatEntityRecord& Record, const ALDCharacter& Actor,
    const FLDCombatTarget& Target, FLDCombatBodyRef& OutBody, FVector& OutFoot, ELDCombatReject& Reject) const
{
    OutBody={};
    OutFoot=FVector::ZeroVector;
    Reject=ELDCombatReject::TargetUnavailable;
    auto* Mode=Core();
    if (!Mode || Target.Kind!=ELDCombatTargetKind::Unit) { return false; }
    ALDCharacter* TargetActor=nullptr;
    if (Record.Kind==ELDVictimKind::Contender)
    {
        auto* PC=Mode->FindContenderController(Record.Entity);
        FLDAuthorityTargetSample Sample;
        if (!PC || !Mode->Vision || Mode->Vision->ResolveObservedUnit(*PC,Target.Observed,Target.ObservationEpoch,
            ELDObservationPurpose::AttackStart,Sample)!=ELDObservedResolve::Resolved)
        { return false; }
        OutBody=Sample.Target;
    }
    else
    {
        // Camp perception is the camp module's duty; Combat only checks the life is current and a contender.
        if (Target.ServerBody.Victim.Kind!=ELDVictimKind::Contender) { return false; }
        OutBody=Target.ServerBody;
    }
    const auto* TargetBody=FindBody(OutBody,&TargetActor);
    if (!TargetBody || !TargetActor || TargetBody->bPendingDeath || OutBody.Victim.EntityId==Record.Entity
        || IsIsolated(Record.Entity,*TargetBody) || IsRuneHidden(OutBody)) { return false; }
    OutFoot=FootOf(*TargetActor);
    Reject=ELDCombatReject::None;
    return true;
}

namespace LDCA
{
    bool ClearSight(const ALDGameMode& Mode, const UWorld& World, const FVector& From, const FVector& To, bool& bFault)
    {
        bFault=false;
        const auto* Registry=World.GetSubsystem<ULDMapRegistry>();
        if (!Mode.Vision || !Registry) { bFault=true; return false; }
        const ELDSightResult Sight=Mode.Vision->TraceSight(From,To,Registry->Revision());
        if (Sight==ELDSightResult::InvalidPoint || Sight==ELDSightResult::StaleWorld) { bFault=true; return false; }
        return Sight==ELDSightResult::Visible;
    }
    // A skill's reach to a body or a struck prop: walls only, never heights (APP_SPEC §3 技能不看高低).
    bool ClearReach(const ALDGameMode& Mode, const UWorld& World, const FVector& From, const FVector& To, bool& bFault,
        const AActor* TargetActor=nullptr)
    {
        bFault=false;
        const auto* Registry=World.GetSubsystem<ULDMapRegistry>();
        if (!Mode.Vision || !Registry) { bFault=true; return false; }
        const ELDSightResult Sight=Mode.Vision->TraceReach(From,To,Registry->Revision(),TargetActor);
        if (Sight==ELDSightResult::InvalidPoint || Sight==ELDSightResult::StaleWorld) { bFault=true; return false; }
        return Sight==ELDSightResult::Visible;
    }
}

FLDCombatActionReceipt ALDCombatDirector::StartNavAttack(const FLDCombatCaller& Caller, const FLDCombatRequestKey& Key,
    const FLDCombatBodyRef& Target, const FGuid& Observed, uint32 ObservationEpoch, const FLDGameplayWritePermit& Permit,
    ALDBreakableProp* Breakable, const FGuid& KickBag)
{
    FLDCombatActionReceipt Receipt;
    Receipt.Generation=Key.Generation;
    Receipt.Life=Key.Life;
    Receipt.Origin=ELDCombatRequestOrigin::Nav;
    Receipt.Entry=ELDCombatEntry::Basic;
    Receipt.Phase=ELDCombatPhase::Rejected;
    const auto Refuse=[&Receipt](ELDCombatReject Reason) { Receipt.Reject=Reason; return Receipt; };
    auto* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None
        || Caller.Match!=Mode->GetMatchContext() || Caller.Kind!=ELDVictimKind::Contender)
    { return Refuse(ELDCombatReject::MatchClosed); }
    auto* Record=FindRecord(Caller.EntityId);
    ALDCharacter* Actor=nullptr;
    auto* Body=FindEntityBody(Caller.EntityId,&Actor);
    if (!Record || !Body || !Actor || Body->bPendingDeath) { return Refuse(ELDCombatReject::Dead); }
    if (Key.Origin!=ELDCombatRequestOrigin::Nav || Key.Entity!=Caller.EntityId || Key.Life!=Body->Victim.Life
        || Key.Generation!=Caller.Match.Generation || Key.Move.Life!=Key.Life || Key.Move.Match!=Key.Generation)
    { return Refuse(ELDCombatReject::InvalidRequest); }
    if (!Mode->ModeActionsOpen(Caller.EntityId)) { return Refuse(ELDCombatReject::NotStarted); }
    if (IsActionBlocked(*Body,ELDCombatControlAction::Basic)) { return Refuse(ELDCombatReject::ControlBlocked); }
    if (Body->Action.IsSet()) { return Refuse(ELDCombatReject::Busy); }
    const int64 Now=Mode->GetAuthorityNowMs();
    if (!LDControl::TauntAllows(Body->Taunt,Now,true,Target)) { return Refuse(ELDCombatReject::ControlBlocked); }
    if (Now<Record->NextAttackAtMs) { return Refuse(ELDCombatReject::AttackNotReady); }
    ALDCharacter* TargetActor=nullptr;
    const auto* TargetBody=FindBody(Target,&TargetActor);
    const FVector Foot=FootOf(*Actor);
    // A kick: its own standing bag, at the point of it nearest the kicker.
    FVector KickAt=FVector::ZeroVector;
    if (KickBag.IsValid())
    {
        if (!OwnBagNearest(Caller.EntityId,KickBag,Foot,KickAt)) { return Refuse(ELDCombatReject::TargetUnavailable); }
    }
    else if (Breakable ? Breakable->IsBroken() || Breakable->GetWorld()!=GetWorld()
        : !TargetBody || !TargetActor || TargetBody->bPendingDeath || Target.Victim.EntityId==Caller.EntityId)
    { return Refuse(ELDCombatReject::TargetUnavailable); }
    const FVector TargetFoot=KickBag.IsValid() ? KickAt : Breakable ? Breakable->NearestSide(Foot) : FootOf(*TargetActor);
    if (FVector::Dist2D(Foot,TargetFoot)>LDCA::ToDouble(Body->AttributeProjection.Final.AttackRangeCm))
    { return Refuse(ELDCombatReject::OutOfRange); }
    bool bFault=false;
    // A kick needs the same clear sight of the wall's nearest point as a basic attack of a body (an own wall shows through cover).
    if (!(Breakable ? Breakable->HasClearAttack(Foot) : LDCA::ClearSight(*Mode,*GetWorld(),Foot,TargetFoot,bFault)))
    {
        if (bFault) { Mode->FaultAuthority(TEXT("Basic attack sight failed on a registered body.")); return Refuse(ELDCombatReject::AuthorityDataUnavailable); }
        return Refuse(ELDCombatReject::Blocked);
    }
    const auto& Parameters=Catalog()->Get().Parameters;
    FLDBasicTimingInput TimingInput;
    TimingInput.BaseAttackSpeed=Parameters.AttackSpeed.Base;
    TimingInput.CurrentAttackSpeed=Body->AttributeProjection.Final.AttackSpeed;
    TimingInput.BaseWindupMs=Parameters.BasicAttackWindupMs;
    const auto Timing=LDTactical::EvaluateBasicTiming(TimingInput,*Catalog());
    int64 ReleaseAt=0, NextAttack=0;
    FString Error;
    // C-09 S17 2B: an armed heavy empowered basic winds up longer (its interval stays).
    const int64 WindupScaleBp=LDCombatControl::EmpoweredWindupScaleBp(Body->Empowers,Now);
    const int64 WindupMs=Timing.IsSuccess() ? Timing.Value->WindupMs/10000*WindupScaleBp+Timing.Value->WindupMs%10000*WindupScaleBp/10000 : 0;
    if (!Timing.IsSuccess() || Record->NextToken==MAX_uint64
        || !LDMatchLifecycle::AddDurationMs(Now,WindupMs,ReleaseAt,Error)
        || !LDMatchLifecycle::AddDurationMs(Now,Timing.Value->IntervalMs,NextAttack,Error))
    { return Refuse(ELDCombatReject::AuthorityDataUnavailable); }
    FLDCombatAction Action;
    Action.Kind=ELDCombatActionKind::Basic;
    Action.Key=Key;
    Action.Token=Record->NextToken++;
    Action.Entry=ELDCombatEntry::Basic;
    Action.Source.Kind=ELDCombatSourceKind::Basic;
    Action.Target.Kind=ELDCombatTargetKind::Unit;
    Action.Target.Observed=Observed;
    Action.Target.ObservationEpoch=ObservationEpoch;
    Action.TargetBody=Target;
    if (Breakable)
    {
        Action.Breakable=Breakable;
        Action.BreakableSerial=Breakable->BreakSerial();
        Action.TargetPoint=TargetFoot;
    }
    if (KickBag.IsValid())
    {
        Action.KickBag=KickBag;
        Action.TargetPoint=TargetFoot;
    }
    Action.StartedAtMs=Now;
    Action.ReleaseAtMs=ReleaseAt;
    Action.bCommitWindup=WindupScaleBp>10000;
    // The combo advances from the last released basic; a windup cancelled before release never advances it.
    Action.ComboStep=LDMomentum::NextComboStep(Body->ComboStep,Body->ComboStartMs,Now,Parameters.Combo.ResetMs);
    // Auto-empower: a pending punch a fist skill paid for, else the basic host's own punch on a bar holding the threshold;
    // an empowered punch lands as a third step. A kick lands no punch (ReleaseBasic), so it leaves both for the next swing.
    if (!KickBag.IsValid() && Body->bEmpowerPunchPending && EmpowerTerms())
    {
        Body->bEmpowerPunchPending=false;
        Action.bEmpowered=Action.bEmpowerPrepaid=true;
        Action.EmpowerProcessor=ELDEmpowerProcessor::Fist;
    }
    else if (!KickBag.IsValid())
    {
        Action.EmpowerProcessor=AdmitEmpower(*Body,*Record,ELDCombatEntry::Basic,&Target,Now);
        Action.bEmpowered=Action.EmpowerProcessor!=ELDEmpowerProcessor::None;
    }
    if (Action.bEmpowered) { Action.ComboStep=3; }
    Action.BasicIntervalMs=Timing.Value->IntervalMs;
    Body->Action=Action;
    Body->LastAttackTarget=Target;
    Body->LastAttackTargetAtMs=Now;
    Body->BasicTiming=Timing.Value.GetValue();
    MarkEngaged(*Body,Now);
    ++Body->StateRevision;
    // #198: an accepted basic windup is a combat action of the build safe window.
    MarkBuildUnsafe(Caller.EntityId,Now);
    LDCA::FaceToward(*Actor,TargetFoot);
    // The cadence is committed now; a windup cut before its release gives it back (FinishAction).
    Record->NextAttackAtMs=NextAttack;
    MarkViewChanged(Caller.EntityId);
    Receipt.CombatToken=Action.Token;
    Receipt.Phase=ELDCombatPhase::Accepted;
    Receipt.Reject=ELDCombatReject::None;
    return Receipt;
}

bool ALDCombatDirector::StartNavCast(const FLDCombatCaller& Caller, const FLDCombatActionRequest& Request,
    const FLDGameplayWritePermit& Permit, FLDCombatActionReceipt& Out, bool& bFinal, FString& Error, bool bQueuedStep)
{
    bFinal=true;
    Out={};
    Out.Generation=Request.Generation;
    Out.Life=Request.Life;
    Out.Origin=ELDCombatRequestOrigin::Direct;
    Out.DirectSequence=Request.DirectSequence;
    Out.Entry=Request.Entry;
    Out.Phase=ELDCombatPhase::Rejected;
    auto* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None
        || Caller.Match!=Mode->GetMatchContext() || Caller.Kind!=ELDVictimKind::Contender)
    { Out.Reject=ELDCombatReject::MatchClosed; return true; }
    auto* Record=FindRecord(Caller.EntityId);
    if (!Record || Record->Kind!=Caller.Kind) { Out.Reject=ELDCombatReject::NotOwner; return true; }
    const FLDCombatTarget& Aim=Request.Target;
    const bool bUnit=Aim.Kind==ELDCombatTargetKind::Unit;
    const bool bAim=!Aim.ServerBody.IsValid() && (bUnit ? Aim.Observed.IsValid() && Aim.ObservationEpoch!=0
        : Aim.Kind==ELDCombatTargetKind::Point ? LDCA::ValidPoint(Aim.Point) && !Aim.Observed.IsValid() && !Aim.ObservationEpoch
        : Aim.Kind==ELDCombatTargetKind::Direction && LDCA::ValidDirection(Aim.Direction));
    const bool bShape=Request.DirectSequence!=0 && Request.Life!=0 && LDCA::IsContenderEntry(Request.Entry)
        && Request.Entry!=ELDCombatEntry::Dash && bAim;
    if (!bShape) { Out.Reject=ELDCombatReject::InvalidRequest; return true; }
    const bool bRecorded=Record->Recent.ContainsByPredicate([&Request](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Request.DirectSequence; });
    // A cast order judges its request once: any recorded or expired sequence is stale here.
    if (LDCombatSourceRules::DirectSequenceVerdict(bRecorded,false,Request.DirectSequence,Record->DirectHighWater,bQueuedStep)
        !=ELDDirectSequenceVerdict::Fresh)
    { Out.Reject=ELDCombatReject::StaleRequest; return true; }
    FLDCombatActionReceipt Judged;
    if (!ProcessDirect(*Record,Request,Permit,Judged,Error)) { return false; }
    if (Judged.Phase==ELDCombatPhase::Rejected && (Judged.Reject==ELDCombatReject::OutOfRange
        || (bUnit && Judged.Reject==ELDCombatReject::Blocked) || Judged.Reject==ELDCombatReject::Busy))
    {
        // Not yet: the order closes in (or waits for the own windup) and tries the same request again.
        Out=Judged;
        bFinal=false;
        return true;
    }
    Record=FindRecord(Caller.EntityId);
    if (!Record) { Out=Judged; return true; }
    Record->DirectHighWater=FMath::Max(Record->DirectHighWater,Request.DirectSequence);
    StoreReceipt(*Record,Request,Judged);
    Out=Record->Recent.Last().Receipt;
    SendReceipt(*Record,Out);
    return true;
}

bool ALDCombatDirector::RecordDirectRefusal(const FLDCombatCaller& Caller, const FLDCombatActionRequest& Request,
    ELDCombatReject Reject, FLDCombatActionReceipt& Out)
{
    Out={};
    Out.Generation=Request.Generation;
    Out.Life=Request.Life;
    Out.Origin=ELDCombatRequestOrigin::Direct;
    Out.DirectSequence=Request.DirectSequence;
    Out.Entry=Request.Entry;
    Out.Phase=ELDCombatPhase::Rejected;
    Out.Reject=Reject;
    const auto* Mode=Core();
    auto* Record=FindRecord(Caller.EntityId);
    if (!Mode || Caller.Match!=Mode->GetMatchContext() || !Record || Record->Kind!=Caller.Kind || !Request.DirectSequence
        || Reject==ELDCombatReject::None)
    { return false; }
    // Only a sequence the window has never seen: a recorded or expired one keeps Combat's own answer.
    const bool bRecorded=Record->Recent.ContainsByPredicate([&Request](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Request.DirectSequence; });
    if (LDCombatSourceRules::DirectSequenceVerdict(bRecorded,false,Request.DirectSequence,Record->DirectHighWater,false)
        !=ELDDirectSequenceVerdict::Fresh)
    { return false; }
    StoreReceipt(*Record,Request,Out);
    const auto* Stored=Record->Recent.FindByPredicate([&Request](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Request.DirectSequence; });
    if (!Stored) { return false; }
    Out=Stored->Receipt;
    return true;
}

void ALDCombatDirector::CancelNavAttack(const FGuid& Entity, const FLDMoveIdentity& Move, const FLDCombatBodyRef& Keep)
{
    auto* Body=FindEntityBody(Entity);
    if (!Body) { return; }
    const auto* Mode=Core();
    // Issue #335 §3.2: only an unreleased basic windup (< ReleaseAtMs) cancels; once ReleaseAtMs is reached, the due hit
    // lands this tick and movement immediately cancels any remaining post-release recovery cue without resetting NextAttackAtMs.
    if (Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Basic
        && Body->Action->Key.Origin==ELDCombatRequestOrigin::Nav && Body->Action->Key.Move==Move
        && !(Keep.IsValid() && Body->Action->TargetBody==Keep)
        && (!Mode || Mode->GetAuthorityNowMs()<Body->Action->ReleaseAtMs))
    {
        FinishAction(*Body,ELDCombatReject::Cancelled,false);
        return;
    }
    if (LDCombatCues::CancelReleasedBasic(Body->Cues))
    {
        ++Body->StateRevision;
        MarkViewChanged(Entity);
    }
}

bool ALDCombatDirector::ShouldBufferPreInput(const FGuid& Entity, ELDCombatEntry Entry) const
{
    const auto* Mode=Core();
    const auto* Record=FindRecord(Entity);
    const auto* Body=FindEntityBody(Entity);
    if (!Mode || !Record || !Body || Body->bPendingDeath || !LDCombatPreInput::IsDirectEntry(Entry)) { return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    if (Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Ability)
    {
        // D 冲刺取消: an available D cancels the own skill windup now (ProcessDirect) instead of waiting behind it.
        if (DashCancelsOwnWindup(*Body,Entry,Now) && EntryView(*Record,Body,Entry,Now).Unavailable==ELDCombatReject::None) { return false; }
        return LDCombatPreInput::ServerHolds(Entry,true,Body->Action->ReleaseAtMs,Now);
    }
    // Phase 2E: a press into the last moments of its cooldown or of a hard control waits and fires the moment it can.
    if (PreInputTailHolds(Entity,Entry)) { return true; }
    // CB-01: a walk into cast range never holds a press; the press goes now and, once accepted, replaces the walk.
    if (const auto* PC=Mode->FindContenderController(Entity); PC && PC->Navigation && PC->Navigation->IsActiveCastOrderInFlight())
    { return false; }
    return !Record->PreInputQueue.IsEmpty();
}

bool ALDCombatDirector::PreInputTailHolds(const FGuid& Entity, ELDCombatEntry Entry) const
{
    const auto* Mode=Core();
    const auto* Content=Catalog();
    const auto* Record=FindRecord(Entity);
    const auto* Body=FindEntityBody(Entity);
    if (!Mode || !Content || !Record || !Body || Body->bPendingDeath || !LDCombatPreInput::IsDirectEntry(Entry)) { return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    // Only a cooldown or a control stops it (a blink_back key or a ready slot is no tail press).
    const FLDCombatEntryView View=EntryView(*Record,Body,Entry,Now);
    if (View.Unavailable!=ELDCombatReject::Cooldown && View.Unavailable!=ELDCombatReject::ControlBlocked) { return false; }
    if (LDControl::IsTaunted(Body->Taunt,Now)) { return false; }
    const FLDDemoGrammarParameters& Terms=Content->Get().Parameters.Grammar;
    // The 2A-2 shortest reuse is in ReadyAtMs already; a charged track is ready once one charge is back.
    const int64 CooldownLeftMs=LDCombatPreInput::ChargeLeftMs(View.ReadyAtMs,Now,FMath::Max<int32>(View.Charges,1),View.CooldownMs);
    // The hard control is over within its tail when the same gate the release reads (cast, and displacement for a move)
    // no longer blocks at the tail's end; the exact moment does not matter, the queue re-checks every Actions phase.
    const ELDCombatSourceKind Kind=View.SourceKind;
    const auto Blocked=[this,Body,Kind,Entry](int64 AtMs)
    {
        return IsActionBlockedAt(*Body,ELDCombatControlAction::Cast,AtMs)
            || (Kind!=ELDCombatSourceKind::Innate && IsActionBlockedAt(*Body,ELDCombatControlAction::Skill,AtMs))
            || (Entry==ELDCombatEntry::Dash && IsActionBlockedAt(*Body,ELDCombatControlAction::Displacement,AtMs));
    };
    int64 ControlLeftMs=0;
    if (Blocked(Now)) { ControlLeftMs=Blocked(Now+Terms.PreInputControlTailMs) ? MAX_int64 : Terms.PreInputControlTailMs; }
    return LDCombatPreInput::HoldsForTail(CooldownLeftMs,ControlLeftMs,Terms.PreInputCooldownTailMs,Terms.PreInputControlTailMs);
}

void ALDCombatDirector::SupersedeCastWalk(const FGuid& Entity, const FLDCombatActionReceipt& Receipt)
{
    // A refused press leaves the walk running, like a refused cast order (APP_SPEC pre-input).
    const auto* Mode=Core();
    if (!Mode || Receipt.Phase==ELDCombatPhase::Rejected) { return; }
    if (auto* PC=Mode->FindContenderController(Entity); PC && PC->Navigation) { PC->Navigation->SupersedeCastOrder(Receipt.DirectSequence); }
}

bool ALDCombatDirector::HasBufferedDirectSequence(const FGuid& Entity, uint64 DirectSequence) const
{
    const auto* Record=FindRecord(Entity);
    return Record && Record->PreInputQueue.ContainsByPredicate([DirectSequence](const FPendingCombatIntent& Intent)
    {
        return Intent.Action.DirectSequence==DirectSequence;
    });
}

void ALDCombatDirector::BufferPreInputIntent(const FGuid& Entity, FPendingCombatIntent&& Intent)
{
    auto* Record=FindRecord(Entity);
    const auto* Mode=Core();
    if (!Record || !Mode) { return; }
    // P1-B 预输入上膛: the owner hears and sees the press chambered at once (a Queued receipt marked bBuffered, never stored,
    // so a cast order's Direct request is still unseen by Combat when it fires).
    FLDCombatActionReceipt Primed;
    Primed.Generation=Intent.Action.Generation;
    Primed.Life=Intent.Action.Life;
    Primed.DirectSequence=Intent.Action.DirectSequence;
    Primed.Entry=Intent.Action.Entry;
    Primed.Phase=ELDCombatPhase::Queued;
    Primed.Reject=ELDCombatReject::None;
    Primed.bBuffered=true;
    TOptional<FPendingCombatIntent> Evicted;
    LDCombatPreInput::EnqueueFIFO(Record->PreInputQueue,MoveTemp(Intent),Evicted);
    SendReceipt(*Record,Primed);
    if (Evicted.IsSet()) { DropBufferedIntent(*Record,Entity,Evicted.GetValue(),ELDCombatReject::Cancelled,ELDOrderFailure::Superseded); }
}

void ALDCombatDirector::DropBufferedIntent(FLDCombatEntityRecord& Record, const FGuid& Entity, const FPendingCombatIntent& Intent,
    ELDCombatReject Reason, ELDOrderFailure OrderFailure)
{
    if (Intent.CastMode==ELDCombatPreInputMode::Direct)
    {
        FLDCombatActionReceipt Cancelled;
        Cancelled.Generation=Intent.Action.Generation;
        Cancelled.Life=Intent.Action.Life;
        Cancelled.DirectSequence=Intent.Action.DirectSequence;
        Cancelled.Entry=Intent.Action.Entry;
        Cancelled.Phase=ELDCombatPhase::Rejected;
        Cancelled.Reject=Reason;
        StoreReceipt(Record,Intent.Action,Cancelled);
        if (const auto* Stored=Record.Recent.FindByPredicate([&Intent](const FLDCombatDirectEntry& Row)
            { return Row.Request.DirectSequence==Intent.Action.DirectSequence; }))
        {
            SendReceipt(Record,Stored->Receipt);
        }
        return;
    }
    const auto* Mode=Core();
    if (auto* PC=Mode?Mode->FindContenderController(Entity):nullptr; PC && PC->Navigation)
    {
        PC->Navigation->ReplyBufferedCastCancelled(Intent.SpatialOrder,Intent.Action,OrderFailure,Reason);
    }
}

void ALDCombatDirector::ClearPreInputQueue(const FGuid& Entity, ELDCombatReject DirectReason, ELDOrderFailure OrderFailure)
{
    auto* Record=FindRecord(Entity);
    if (!Record || Record->PreInputQueue.IsEmpty()) { return; }
    const TArray<FPendingCombatIntent> Dropped=MoveTemp(Record->PreInputQueue);
    Record->PreInputQueue.Reset();
    for (const FPendingCombatIntent& Intent : Dropped) { DropBufferedIntent(*Record,Entity,Intent,DirectReason,OrderFailure); }
}

bool ALDCombatDirector::FlushPreInputQueues(const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None)
    {
        Error=TEXT("Pre-input flush requires the current Actions permit.");
        return false;
    }
    const int64 Now=Mode->GetAuthorityNowMs();
    TArray<FGuid> Entities;
    Records.GetKeys(Entities);
    Entities.Sort();
    for (const FGuid& Entity : Entities)
    {
        for (int32 Pass=0; Pass<LDCombatPreInput::MaxBufferedSteps; ++Pass)
        {
            auto* Record=FindRecord(Entity);
            if (!Record || Record->PreInputQueue.IsEmpty()) { break; }
            auto* Body=FindEntityBody(Entity);
            if (!Body || Body->bPendingDeath)
            {
                ClearPreInputQueue(Entity,ELDCombatReject::Dead,ELDOrderFailure::Dead);
                break;
            }
            const int64 WindupEnd=Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Ability
                ? Body->Action->ReleaseAtMs : Now;
            int64 LongestHardControl=0;
            for (const FLDCombatRoot& Stun : Body->Stuns) { LongestHardControl=FMath::Max(LongestHardControl,Stun.ExpiresAtMs); }
            for (const FLDCombatRoot& Silence : Body->Silences) { LongestHardControl=FMath::Max(LongestHardControl,Silence.ExpiresAtMs); }
            if (LDCombatPreInput::ShouldClearForHardControl(LongestHardControl,WindupEnd))
            {
                ClearPreInputQueue(Entity,ELDCombatReject::ControlBlocked,ELDOrderFailure::Stopped);
                break;
            }
            while (!Record->PreInputQueue.IsEmpty() && Now>Record->PreInputQueue[0].ExpiresAtMs)
            {
                FPendingCombatIntent Expired=MoveTemp(Record->PreInputQueue[0]);
                Record->PreInputQueue.RemoveAt(0);
                // CB-01: an expired press is told to the player (a quiet Cancelled stays for S and replaced presses). A spatial
                // order's skill receipt explains it beside the slot; CastRefused keeps the order toast quiet.
                DropBufferedIntent(*Record,Entity,Expired,ELDCombatReject::PreInputExpired,ELDOrderFailure::CastRefused);
            }
            if (Record->PreInputQueue.IsEmpty()) { break; }
            if (Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Ability) { break; }
            // CB-01: a walk into cast range does not hold the next buffered step; that step replaces the walk.
            auto* PC=Mode->FindContenderController(Entity);
            // A step pressed before a walk an earlier buffered step started waits behind it instead of ending it unseen.
            if (LDCombatPreInput::FlushWaitsForWalk(Record->PreInputQueue[0].bBehindWalk,
                PC && PC->Navigation && PC->Navigation->IsActiveCastOrderInFlight())) { break; }
            // Phase 2E: a head still inside its cooldown's or hard control's tail fires the first Actions phase it can (its
            // expiry still bounds the wait).
            if (PreInputTailHolds(Entity,Record->PreInputQueue[0].Entry)) { break; }
            FPendingCombatIntent Head=MoveTemp(Record->PreInputQueue[0]);
            Record->PreInputQueue.RemoveAt(0);
            if (Head.CastMode==ELDCombatPreInputMode::Direct)
            {
                FLDCombatActionReceipt Receipt;
                if (!ProcessDirect(*Record,Head.Action,Permit,Receipt,Error)) { return false; }
                Record=FindRecord(Entity);
                if (!Record) { break; }
                StoreReceipt(*Record,Head.Action,Receipt);
                SendReceipt(*Record,Receipt);
                SupersedeCastWalk(Entity,Receipt);
            }
            else if (PC && PC->Navigation)
            {
                if (!PC->Navigation->ActivateBufferedCast(Head.SpatialOrder,Head.Action,Permit,Error)) { return false; }
                if (PC->Navigation->IsActiveCastOrderInFlight())
                {
                    if (auto* Waiting=FindRecord(Entity))
                    { for (FPendingCombatIntent& Behind : Waiting->PreInputQueue) { Behind.bBehindWalk=true; } }
                }
            }
            // Extend any second buffered step's expiry while the first popped step begins winding up or approaching.
            Record=FindRecord(Entity);
            Body=FindEntityBody(Entity);
            if (Record && !Record->PreInputQueue.IsEmpty())
            {
                const int64 Anchor=Body && Body->Action.IsSet() ? Body->Action->ReleaseAtMs : Now;
                Record->PreInputQueue[0].ExpiresAtMs=FMath::Max(Record->PreInputQueue[0].ExpiresAtMs,
                    Anchor+LDCombatPreInput::HoldWindowMs);
            }
        }
    }
    return true;
}

bool ALDCombatDirector::AdoptNavAttack(const FGuid& Entity, const FLDMoveIdentity& From, const FLDMoveIdentity& To,
    const FGuid& Observed, uint32 ObservationEpoch)
{
    auto* Body=FindEntityBody(Entity);
    if (!Body || Body->bPendingDeath || !Body->Action.IsSet() || !Observed.IsValid() || !ObservationEpoch) { return false; }
    FLDCombatAction& Action=Body->Action.GetValue();
    if (Action.Kind!=ELDCombatActionKind::Basic || Action.Key.Origin!=ELDCombatRequestOrigin::Nav || Action.Key.Move!=From
        || To==From || To.Match!=Action.Key.Generation || To.Life!=Action.Key.Life || To.Life!=Body->Victim.Life
        || Action.Target.Observed!=Observed || Action.Target.ObservationEpoch!=ObservationEpoch)
    { return false; }
    Action.Key.Move=To;
    UE_LOG(LogLDCombat,Verbose,TEXT("LD_COMBAT_SWING_ADOPTED token=%llu from_order=%u to_order=%u"),Action.Token,From.Order,To.Order);
    return true;
}

bool ALDCombatDirector::ProcessDirect(FLDCombatEntityRecord& Record, const FLDCombatActionRequest& Request,
    const FLDGameplayWritePermit& Permit, FLDCombatActionReceipt& Receipt, FString& Error)
{
    Receipt={};
    Receipt.Generation=Request.Generation;
    Receipt.Life=Request.Life;
    Receipt.Origin=ELDCombatRequestOrigin::Direct;
    Receipt.DirectSequence=Request.DirectSequence;
    Receipt.Entry=Request.Entry;
    Receipt.Phase=ELDCombatPhase::Rejected;
    const auto Refuse=[&Receipt](ELDCombatReject Reason) { Receipt.Phase=ELDCombatPhase::Rejected; Receipt.Reject=Reason; return true; };
    auto* Mode=Core();
    const auto* Content=Catalog();
    if (!Mode || !Content || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None)
    { Error=TEXT("Direct combat admission requires the current Actions permit."); return false; }
    if (Request.Generation!=Mode->GetMatchContext().Generation) { return Refuse(ELDCombatReject::StaleMatch); }
    if (Request.DirectSequence<=Record.CancelledThrough) { return Refuse(ELDCombatReject::Cancelled); }
    ALDCharacter* Actor=nullptr;
    auto* Body=FindEntityBody(Record.Entity,&Actor);
    if (!Body || !Actor || Body->bPendingDeath) { return Refuse(ELDCombatReject::Dead); }
    if (Body->Victim.Life!=Request.Life) { return Refuse(ELDCombatReject::StaleLife); }
    const int64 Now=Mode->GetAuthorityNowMs();
    const FLDCombatBodyRef SelfRef{Body->Victim,Body->Identity};
    // The mode's own closed moment (a brawl countdown): refused before the attempt could cost the protection.
    if (Record.Kind==ELDVictimKind::Contender && !Mode->ModeActionsOpen(Record.Entity)) { return Refuse(ELDCombatReject::NotStarted); }
    // The innate D dash is movement, not an aggressive intent (APP_SPEC 7.1: a protected body may move).
    if (Record.Kind==ELDVictimKind::Contender && IsAggressiveEntry(SelfRef,Request.Entry))
    {
        // Every admitted Q/W attempt is an aggressive intent: protection ends before the action is checked.
        auto* PC=Mode->FindContenderController(Record.Entity);
        if (!PC) { return Refuse(ELDCombatReject::NotOwner); }
        FLDAggressiveIntent Intent;
        Intent.Kind=ELDAggressiveIntentKind::ActivateCharacter;
        Intent.Request={ELDAggressionOrigin::Combat,Request.DirectSequence,0};
        const auto Protection=Mode->EndProtectionForAggressiveIntent(*PC,Mode->GetMatchContext(),SelfRef,Intent,Permit);
        if (Protection.Outcome==ELDProtectionOutcome::Rejected)
        { return Refuse(Protection.Reason==ELDCommitReject::StaleLife ? ELDCombatReject::StaleLife : ELDCombatReject::MatchClosed); }
        Receipt.bProtectionRemoved=Protection.bProtectionRemoved;
        Receipt.LifeRevision=Protection.LifeRevision;
        // A taunted body may only basic-attack its taunter: no ability until the taunt ends.
        if (LDControl::IsTaunted(Body->Taunt,Now)) { return Refuse(ELDCombatReject::ControlBlocked); }
    }
    if (Record.Kind==ELDVictimKind::CampMember)
    {
        // Registered camp basic attack: same body, cadence, range, sight and hit pipeline as contenders.
        if (IsActionBlocked(*Body,ELDCombatControlAction::Basic)) { return Refuse(ELDCombatReject::ControlBlocked); }
        if (Body->Action.IsSet()) { return Refuse(ELDCombatReject::Busy); }
        if (Now<Body->MonsterNextAttackAtMs) { return Refuse(ELDCombatReject::AttackNotReady); }
        FLDCombatBodyRef TargetRef;
        FVector TargetFoot;
        ELDCombatReject Reject;
        if (!ResolveUnitTarget(Record,*Actor,Request.Target,TargetRef,TargetFoot,Reject)) { return Refuse(Reject); }
        const FVector Foot=FootOf(*Actor);
        if (FVector::Dist2D(Foot,TargetFoot)>LDCA::ToDouble(Body->AttributeProjection.Final.AttackRangeCm))
        { return Refuse(ELDCombatReject::OutOfRange); }
        bool bFault=false;
        if (!LDCA::ClearSight(*Mode,*GetWorld(),Foot,TargetFoot,bFault))
        {
            if (bFault) { Error=TEXT("Camp attack sight failed on a registered body."); return false; }
            return Refuse(ELDCombatReject::Blocked);
        }
        const FLDDemoMonsterDefinition* Monster=nullptr;
        if(!Catalog()->FindMonsterByName(Body->MonsterId,Monster,Error)){return false;}
        const auto& Skill=Monster->Skill;
        bool Special=Skill.Pattern!=ELDMonsterPattern::Basic && Skill.Pattern!=ELDMonsterPattern::Enrage
            && Skill.Every>0 && (Body->MonsterAttackCount+1)%Skill.Every==0;
        double ChargeRange=LDCA::ToDouble(Skill.RangeCm);
        if(Special && Skill.Pattern==ELDMonsterPattern::Charge && Mode->Camps)
        {
            int32 Camp=INDEX_NONE;const auto& State=Mode->Camps->GetState();
            if(!State.FindLiving({Body->Victim,Body->Identity},&Camp)){Error=TEXT("Charge has no current camp member.");return false;}
            const FVector Offset=Foot-State.GetRoster()->Camps[Camp].AnchorCm;
            const double Leash=LDCA::ToDouble(Monster->LeashRadiusCm);
            if(Offset.SizeSquared2D()>Leash*Leash)
            {Special=false;} // A stranded member may strike, but cannot leave its hold-ground position.
            else
            {
                const double Along=FVector::DotProduct(Offset,(TargetFoot-Foot).GetSafeNormal2D());
                ChargeRange=FMath::Min(ChargeRange,FMath::Max(0.,-Along+FMath::Sqrt(FMath::Max(0.,Along*Along+Leash*Leash-Offset.SizeSquared2D()))));
                Special=ChargeRange>UE_KINDA_SMALL_NUMBER; // No legal forward prefix means a normal strike, never a zero-length warning.
            }
        }
        if(Special && (IsActionBlocked(*Body,ELDCombatControlAction::Cast)||IsActionBlocked(*Body,ELDCombatControlAction::Skill)))
        {return Refuse(ELDCombatReject::ControlBlocked);}
        int64 ReleaseAt=0, NextAttack=0;
        // Spec §11.2 audit affix: the camp's skill warning is AFFIX.AuditTelegraphCut shorter.
        const int64 SkillWindupMs=Body->CampAffix==ELDCampAffix::Audit
            ? FMath::Max<int64>(1,Skill.WindupMs*(10000-Catalog()->Get().Parameters.Affix.AuditTelegraphCutBp)/10000) : Skill.WindupMs;
        if (Record.NextToken==MAX_uint64 || !LDMatchLifecycle::AddDurationMs(Now,Special?SkillWindupMs:Body->BasicTiming.WindupMs,ReleaseAt,Error)
            || !LDMatchLifecycle::AddDurationMs(Now,Body->BasicTiming.IntervalMs,NextAttack,Error))
        { return false; }
        FLDCombatAction Action;
        Action.Kind=ELDCombatActionKind::Basic;
        Action.Key={ELDCombatRequestOrigin::Direct,Request.Generation,Record.Entity,Request.Life,Request.DirectSequence};
        Action.Token=Record.NextToken++;
        Action.Entry=ELDCombatEntry::Basic;
        Action.Source.Kind=ELDCombatSourceKind::Basic;
        Action.Target=Request.Target;
        Action.TargetBody=TargetRef;
        Action.StartedAtMs=Now;
        Action.ReleaseAtMs=ReleaseAt;
        Action.bMonsterSpecial=Special;
        if(Special){Action.Source.DefinitionId=Body->MonsterId;}
        Action.Direction=(TargetFoot-Foot).GetSafeNormal2D();
        Action.TargetPoint=TargetFoot;
        if(Special)
        {
            auto Areas=LDMonsterRules::Areas(Skill,Body->CampStage,Foot,TargetFoot);
            if(Skill.Pattern==ELDMonsterPattern::Charge){for(auto& Area:Areas){Area.Range=FMath::Min(Area.Range,ChargeRange);}}
            if(Areas.IsEmpty()){Error=TEXT("A monster special has no executable shape.");return false;}
            const int64 LastDelay=Areas.Last().DelayMs;
            int64 LastAt=0,RecoverAt=0;
            if(!LDMatchLifecycle::AddDurationMs(ReleaseAt,LastDelay,LastAt,Error)
                || !LDMatchLifecycle::AddDurationMs(LastAt,Skill.RecoveryMs,RecoverAt,Error)){return false;}
            NextAttack=FMath::Max(NextAttack,RecoverAt);
            Body->MonsterRecoverUntilMs=RecoverAt;
            for(const auto& Area:Areas)
            {
                FLDMonsterStrike Strike;
                Strike.Key=FGuid::NewGuid();Strike.Area=Area;Strike.Token=Action.Token;
                if(!LDMatchLifecycle::AddDurationMs(ReleaseAt,Area.DelayMs,Strike.AtMs,Error)){return false;}
                Strike.Payload.SourceBody={Body->Victim,Body->Identity};
                Strike.Payload.SourceEntity=Body->Victim.EntityId;
                MonsterStrikes.Add(Strike);
            }
        }
        Body->Action=Action;
        Body->MonsterNextAttackAtMs=NextAttack;
        Body->LastCombatAtMs=Now;
        ++Body->StateRevision;
        LDCA::FaceToward(*Actor,TargetFoot);
        Receipt.CombatToken=Action.Token;
        Receipt.Phase=ELDCombatPhase::Accepted;
        Receipt.Reject=ELDCombatReject::None;
        return true;
    }
    FLDCombatSourceRef Source;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    if (!ResolveEntry(Record,Request.Entry,Source,Ability)) { return Refuse(ELDCombatReject::SourceUnavailable); }
    if (Request.ExpectedSourceRevision!=Record.SourceRevision) { return Refuse(ELDCombatReject::StaleSource); }
    FLDCombatActiveTerms Terms;
    if (!ActiveOf(Record,Source,Ability,Terms)) { return Refuse(ELDCombatReject::SourceUnavailable); }
    ApplyArcaneRune(*Body, Source, Now, Terms);
    const FLDDemoAbilityValues* ValuesDef=&Terms.Values;
    const FLDDemoTargetDefinition* TargetDef=&Terms.Target;
    const int64 WindupMs=Terms.WindupMs;
    const auto* Track=TrackFor(Record,Request.Entry);
    if (!Track) { Error=TEXT("A held active source has no persistent cooldown track."); return false; }
    FLDActiveGateInput Gate;
    Gate.NowMs=Now;
    Gate.ReadyAtMs=Record.bUnlimitedSkills ? Now : Track->ReadyAtMs;
    // D05's dash charges ride on the D track too (ActiveChargesOf).
    if (!ActiveChargesOf(*Body,Source,Terms,Gate.Charges,Error)) { return false; }
    Gate.ChargeMs=Track->LastDurationMs;
    Gate.MomentumP2=Body->Resources.MomentumP2;
    // The release's own cost (ReleaseAbility, EffectiveMomentumCostP2): nothing for the innate dash or a K12 health payment;
    // 脑子转得快 (Phase 2E): inside its window another skill's release costs that much less (ReleaseAbility spends the window).
    const bool bInnateEntry=Source.Kind==ELDCombatSourceKind::Innate;
    Gate.MomentumCostP2=EffectiveMomentumCostP2(*Body,Source,Terms,Now);
    // 分期: a holder short of the cost starts the release; ReleaseAbility turns the shortfall into cooldown.
    if (InstallmentApplies(*Body,bInnateEntry,Terms.HPCostBpPerMomentum>0,Gate.MomentumCostP2)) { Gate.MomentumCostP2=Gate.MomentumP2; }
    // Only an action that displaces its caster is a dash for the root matrix (a ground zone is not).
    Gate.bDash=LDCombatSourceRules::DisplacesCaster(*ValuesDef);
    Gate.Roots=&Body->Roots;
    Gate.bControlBlocked=IsCastBlocked(*Body,Source.Kind);
    Gate.bDisplacementBlocked=IsActionBlocked(*Body,ELDCombatControlAction::Displacement);
    Gate.bCheckBusy=true;
    // D 冲刺取消: an available D pressed in the own unreleased skill windup is not busy; it cancels that windup below.
    const bool bDashCancel=Record.Kind==ELDVictimKind::Contender && bInnateEntry && DashCancelsOwnWindup(*Body,Request.Entry,Now);
    Gate.bAbilityInProgress=!bDashCancel && Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Ability;
    if (const ELDCombatReject Blocked=LDCombatSourceRules::ActiveGate(Gate,Content->Get().Policies); Blocked!=ELDCombatReject::None)
    {
        // blink_back: the skill's key pressed again while it cools down, inside its release's window, dashes the caster to
        // what that release left (no new key, no new cost).
        if (Blocked==ELDCombatReject::Cooldown && !Gate.bControlBlocked && !Gate.bDisplacementBlocked && !Gate.bAbilityInProgress
            && LDTactical::ActiveRootUntilMs(Body->Roots,Now)==0 && HasBlinkBack(*Body,Source,Now))
        {
            bool bBlinked=false;
            if (!TryBlinkBack(*Body,*Actor,Source,Now,bBlinked,Error)) { return false; }
            if (bBlinked)
            {
                Receipt.Phase=ELDCombatPhase::Finished;
                Receipt.Reject=ELDCombatReject::None;
                return true;
            }
        }
        return Refuse(Blocked);
    }
    FLDCombatAction Action;
    Action.Kind=ELDCombatActionKind::Ability;
    Action.Key={ELDCombatRequestOrigin::Direct,Request.Generation,Record.Entity,Request.Life,Request.DirectSequence};
    Action.Entry=Request.Entry;
    Action.Source=Source;
    Action.Target=Request.Target;
    Action.SourceRevision=Record.SourceRevision;
    Action.RunUp=Terms.RunUp;
    Action.bPinsGround=Terms.bHeavyCommit;
    // Auto-empower: the host's own release started on a bar holding the threshold; a strike adds its readable windup.
    Action.EmpowerProcessor=AdmitEmpower(*Body,Record,Request.Entry,nullptr,Now);
    Action.bEmpowered=Action.EmpowerProcessor!=ELDEmpowerProcessor::None;
    const int64 EmpowerWindupMs=Action.EmpowerProcessor==ELDEmpowerProcessor::Strike && EmpowerTerms() ? EmpowerTerms()->StrikeWindupMs : 0;
    switch (TargetDef->Mode)
    {
    case ELDDemoTargetMode::Self:
        Action.Target.Kind=ELDCombatTargetKind::Self;
        Action.TargetBody=SelfRef;
        // A self skill that moves its caster aims with the pointer heading it was pressed with (the body turns to it on
        // acceptance); without one it keeps the facing at its release.
        Action.Direction=LDCombatSourceRules::SelfReleaseAim(*ValuesDef,Request.Target.Direction);
        break;
    case ELDDemoTargetMode::Unit:
    {
        ELDCombatReject Reject;
        const FVector Foot=FootOf(*Actor);
        ALDBreakableProp* Prop=nullptr;
        if (Request.Target.Kind==ELDCombatTargetKind::Prop)
        {
            if (!LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Damage)) { return Refuse(ELDCombatReject::TargetUnavailable); }
            Prop=ALDBreakableProp::FindAt(*GetWorld(),Request.Target.Point);
            if (!Prop) { return Refuse(ELDCombatReject::TargetUnavailable); }
            Action.Breakable=Prop;
            Action.BreakableSerial=Prop->BreakSerial();
            Action.TargetPoint=Prop->NearestSide(Foot);
        }
        else if (!ResolveUnitTarget(Record,*Actor,Request.Target,Action.TargetBody,Action.TargetPoint,Reject)) { return Refuse(Reject); }
        // lock_break: an unlockable body cannot be locked.
        if (const FLDBodyCombatState* Locked=FindBody(Action.TargetBody); Locked && Locked->UnlockableUntilMs>Now)
        { return Refuse(ELDCombatReject::TargetUnlockable); }
        double RangeCm=0;
        if (!CastRangeCm(*Body,*TargetDef,RangeCm,Error)) { return false; }
        if (FVector::Dist2D(Foot,Action.TargetPoint)>RangeCm) { return Refuse(ELDCombatReject::OutOfRange); }
        bool bFault=false;
        if (!LDCA::ClearReach(*Mode,*GetWorld(),Foot,Action.TargetPoint,bFault,Prop))
        {
            if (bFault) { Error=TEXT("Ability sight failed on a registered body."); return false; }
            return Refuse(ELDCombatReject::Blocked);
        }
        break;
    }
    case ELDDemoTargetMode::GroundPoint:
        // A ground point: the release clamps a point beyond the authored reach toward it; it carries no facing. A dragged
        // release (tape, wall) may carry the planar line its creations lie along (Target.Direction; zero: none).
        if (Request.Target.Kind!=ELDCombatTargetKind::Point || !LDCA::ValidPoint(Request.Target.Point)
            || (!FVector(Request.Target.Direction).IsZero() && !LDCA::ValidDirection(Request.Target.Direction)))
        { return Refuse(ELDCombatReject::InvalidDirection); }
        Action.TargetPoint=Request.Target.Point;
        break;
    case ELDDemoTargetMode::DirectionProjectile:
    case ELDDemoTargetMode::DirectionCone:
    case ELDDemoTargetMode::DirectionLine:
    case ELDDemoTargetMode::DirectionDash:
        if (Request.Target.Kind!=ELDCombatTargetKind::Direction || !LDCA::ValidDirection(Request.Target.Direction))
        { return Refuse(ELDCombatReject::InvalidDirection); }
        Action.Direction=FVector(Request.Target.Direction).GetSafeNormal2D();
        if (TargetDef->Mode==ELDDemoTargetMode::DirectionDash)
        {
            auto* Movement=Cast<ULDCharacterMovementComponent>(Actor->GetCharacterMovement());
            if (!Movement || !Movement->CanStartDash(Action.Direction,LDCA::DashProbeCm)) { return Refuse(ELDCombatReject::Blocked); }
        }
        break;
    default:
        return Refuse(ELDCombatReject::SourceUnavailable);
    }
    if (Record.NextToken==MAX_uint64 || !LDMatchLifecycle::AddDurationMs(Now,WindupMs+EmpowerWindupMs,Action.ReleaseAtMs,Error)) { return false; }
    // C-12: a ground impact lands where the release would have landed it from here, and that landing is locked now.
    const FLDDemoEffectDefinition* LandingImpact=TargetDef->Mode==ELDDemoTargetMode::GroundPoint
        ? LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::GroundImpact) : nullptr;
    const auto* LandingRegistry=LandingImpact ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const auto* LandingGeometry=LandingRegistry ? LandingRegistry->GetGeometry() : nullptr;
    if (LandingRegistry && LandingRegistry->Enabled() && LandingGeometry && !LandingGeometry->Surfaces.IsEmpty())
    {
        double ReachCm=0;
        TOptional<FVector> Landed;
        if (!CastRangeCm(*Body,*TargetDef,ReachCm,Error)
            || !LDGroundLanding::Resolve(*LandingRegistry,FootOf(*Actor),Action.TargetPoint,ReachCm,
                Actor->GetCapsuleComponent()->GetCollisionShape(),Landed,Error)) { return false; }
        if (!Landed.IsSet()) { return Refuse(ELDCombatReject::Blocked); }
        FLDCombatLandingPreview& Landing=Action.Landing.Emplace();
        Landing.CentreCm=*Landed;
        // P1-C: the landing every observer sees is the impact the release lays (ReleaseGeometryOf, 越杀越大 included).
        const FLDReleaseGeometry ImpactGeometry=ReleaseGeometryOf(*Body,Terms);
        Landing.RadiusCm=ImpactGeometry.ImpactCm;
        Landing.InnerRadiusCm=ImpactGeometry.ImpactInnerCm;
        Landing.ObservedKey=FGuid::NewGuid();
        if (!LDMatchLifecycle::AddDurationMs(Action.ReleaseAtMs,LandingImpact->DelayMs,Landing.ImpactAtMs,Error)) { return false; }
        // 天女散花: each fanned landing is locked and warned with the aimed one (the spread the held aim previewed).
        if (const FLDDemoEffectDefinition* LandingFan=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ProjectileFan))
        {
            TArray<FVector> FanSpots;
            GroundFanSpots(FootOf(*Actor),*Landed,LandingFan,ReachCm,FanSpots);
            if (!LandFanSpots(*Actor,FanSpots,nullptr,Error)) { return false; }
            for (int32 Spot=1; Spot<FanSpots.Num(); ++Spot)
            {
                Landing.FanCentresCm.Add(FanSpots[Spot]);
                Landing.FanKeys.Add(FGuid::NewGuid());
            }
        }
    }
    Action.Token=Record.NextToken++;
    Action.StartedAtMs=Now;
    if (TargetDef->Mode==ELDDemoTargetMode::GroundPoint) { Action.AcceptFootCm=FootOf(*Actor); }
    // A new ability interrupts an unreleased basic windup; FinishAction gives its committed cadence back. An innate D cancels
    // the own unreleased skill windup (CancelWindupForDash: nothing paid, a short recast).
    if (bDashCancel) { CancelWindupForDash(Record,*Body,Now); }
    else if (Body->Action.IsSet()) { AbandonAction(*Body,ELDCombatReject::Cancelled); }
    Body->Action=Action;
    // charge: the windup is the charge; its caster moves SecondaryRatioBp slower until it releases. A stun or a knockback
    // in it abandons the action unpaid (CommitControl), which ends the slow too (FinishAction).
    if (const FLDDemoEffectDefinition* Charge=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Charge); Charge && Action.ReleaseAtMs>Now)
    {
        FLDCombatSlow Slow;
        Slow.EffectId=FGuid::NewGuid();
        Slow.SourceEntity=Record.Entity;
        Slow.RatioBp=Charge->SecondaryRatioBp;
        Slow.ExpiresAtMs=Action.ReleaseAtMs;
        if (LDTactical::ApplySlow(Body->Slows,Slow,Now)) { Body->Action->ChargeSlowId=Slow.EffectId; }
    }
    if (TargetDef->Mode==ELDDemoTargetMode::Unit || TargetDef->Mode==ELDDemoTargetMode::GroundPoint) { LDCA::FaceToward(*Actor,Action.TargetPoint); }
    else { LDCA::FaceAlong(*Actor,Action.Direction); }
    ++Body->StateRevision;
    MarkViewChanged(Record.Entity);
    Receipt.CombatToken=Action.Token;
    Receipt.Phase=ELDCombatPhase::Accepted;
    Receipt.Reject=ELDCombatReject::None;
    if (Action.ReleaseAtMs>Now) { return true; }
    ELDCombatReject Reject=ELDCombatReject::None;
    if (!ReleaseAbility(*Actor,*Body,Action,Reject,Error,&Receipt.MissCooldownMs)) { return false; }
    FinishAction(*Body,Reject,Reject==ELDCombatReject::None);
    if (Reject!=ELDCombatReject::None) { Receipt.Phase=ELDCombatPhase::Rejected; Receipt.Reject=Reject; }
    else { Receipt.Phase=ELDCombatPhase::Finished; }
    return true;
}

bool ALDCombatDirector::ReleaseDue(const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None)
    { Error=TEXT("Releases require the current Actions permit."); return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    TArray<TPair<FGuid,TWeakObjectPtr<ALDCharacter>>> Due;
    for (const auto& Pair : Bodies)
    {
        if (Pair.Key.IsValid() && !Pair.Value.bPendingDeath && Pair.Value.Action.IsSet() && Pair.Value.Action->ReleaseAtMs<=Now)
        { Due.Emplace(Pair.Value.Victim.EntityId,Pair.Key); }
    }
    Due.Sort([](const auto& A,const auto& B) { return A.Key<B.Key; });
    for (const auto& Entry : Due)
    {
        auto* Actor=Entry.Value.Get();
        auto* Body=Actor?Bodies.Find(Actor):nullptr;
        if (!Body || !Body->Action.IsSet() || Body->bPendingDeath) { continue; }
        const FLDCombatAction Action=Body->Action.GetValue();
        ELDCombatReject Reject=ELDCombatReject::None;
        // A released action stays visible for its cue window (LDCombatCues); a refused release shows nothing more.
        const auto Released=[this,Actor,&Action,Now]()
        {
            if (FLDBodyCombatState* After=Bodies.Find(Actor))
            {
                After->Cues.bReleasedBasic=Action.Kind==ELDCombatActionKind::Basic && !Action.bMonsterSpecial;
                After->Cues.ReleasedComboStep=After->Cues.bReleasedBasic ? Action.ComboStep : 0;
                After->Cues.ReleasedStartedAtMs=Action.StartedAtMs;
                After->Cues.ReleasedAtMs=Now;
                After->ReleasedSource=Action.Source;
                if (Action.Source.Kind!=ELDCombatSourceKind::Innate) { After->bRuneStealthBroken = true; }
                MarkViewChanged(After->Victim.EntityId);
            }
        };
        if (Action.Kind==ELDCombatActionKind::Basic)
        {
            if (!ReleaseBasic(*Actor,*Body,Action,Reject,Error)) { return false; }
            if (Reject==ELDCombatReject::None) { Released(); }
            // A Nav-origin basic reports through its order; only Direct requests own a combat receipt.
            if (Action.Key.Origin==ELDCombatRequestOrigin::Direct) { FinishDirectReceipt(Entry.Key,Action,Reject); }
            continue;
        }
        int64 MissCooldownMs=INDEX_NONE;
        if (!ReleaseAbility(*Actor,*Body,Action,Reject,Error,&MissCooldownMs)) { return false; }
        FinishAction(*Body,Reject,Reject==ELDCombatReject::None);
        if (Reject==ELDCombatReject::None) { Released(); }
        FinishDirectReceipt(Entry.Key,Action,Reject,MissCooldownMs);
    }
    return FlushPreInputQueues(Permit,Error);
}

void ALDCombatDirector::FinishDirectReceipt(const FGuid& Entity, const FLDCombatAction& Action, ELDCombatReject Reject,
    int64 MissCooldownMs)
{
    auto* Record=FindRecord(Entity);
    if (!Record) { return; }
    FLDCombatActionReceipt Receipt;
    Receipt.Generation=Action.Key.Generation;
    Receipt.Life=Action.Key.Life;
    Receipt.DirectSequence=Action.Key.DirectSequence;
    Receipt.Entry=Action.Entry;
    Receipt.CombatToken=Action.Token;
    Receipt.Phase=Reject==ELDCombatReject::None ? ELDCombatPhase::Finished : ELDCombatPhase::Rejected;
    Receipt.Reject=Reject;
    Receipt.MissCooldownMs=MissCooldownMs;
    if (const auto* Known=Record->Recent.FindByPredicate([&Action](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence==Action.Key.DirectSequence; }))
    {
        Receipt.bProtectionRemoved=Known->Receipt.bProtectionRemoved;
        Receipt.LifeRevision=Known->Receipt.LifeRevision;
        StoreReceipt(*Record,Known->Request,Receipt);
    }
    SendReceipt(*Record,Receipt);
}

bool ALDCombatDirector::ReleaseBasic(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
    ELDCombatReject& Outcome, FString& Error)
{
    Outcome=ELDCombatReject::None;
    auto* Mode=Core();
    const auto* Content=Catalog();
    auto* Record=FindRecord(Body.Victim.EntityId);
    if (!Mode || !Content || !Record) { Error=TEXT("Basic release lost its core, catalog or entity record."); return false; }
    // A started swing lands on its committed life however far it went (2026-11-07 user decision,
    // LDCombatSourceRules::BasicReleaseGate): range gates only the start (StartNavAttack / camp admission). The release
    // re-checks the attacker's own control, that the exact target life still stands, and (a later 2026-11-07 decision)
    // that it is still observed and in clear sight; the windup already spent the cadence.
    if(Action.bMonsterSpecial)
    {
        if(IsActionBlocked(Body,ELDCombatControlAction::Basic)||IsActionBlocked(Body,ELDCombatControlAction::Cast)||IsActionBlocked(Body,ELDCombatControlAction::Skill))
        {Outcome=ELDCombatReject::ControlBlocked;FinishAction(Body,Outcome,false);return true;}
        return ReleaseMonsterSkill(Actor,Body,Action,Outcome,Error);
    }
    // A kick: the swing sends its owner's bag off if it still stands; a basic on a bag deals no damage.
    if (Action.KickBag.IsValid())
    {
        FLDCombatBag* Bag=Bags.FindByPredicate([&Action](const FLDCombatBag& Each) { return Each.ObservedKey==Action.KickBag; });
        // The release re-checks clear sight of the wall's nearest point, as a basic on a body or a prop does: the wall may
        // have slid, or its kicker been pushed, behind cover during the windup.
        FVector KickAt=FVector::ZeroVector;
        bool bSight=false, bFault=false;
        if (Bag && Bag->HpP2>0 && Bag->Payload.SourceEntity==Body.Victim.EntityId
            && OwnBagNearest(Body.Victim.EntityId,Action.KickBag,FootOf(Actor),KickAt))
        {
            bSight=LDCA::ClearSight(*Mode,*GetWorld(),FootOf(Actor),KickAt,bFault);
            if (bFault) { Error=TEXT("Kick release sight failed on an own wall."); return false; }
        }
        if (IsActionBlocked(Body,ELDCombatControlAction::Basic)) { Outcome=ELDCombatReject::ControlBlocked; }
        else if (!Bag || Bag->HpP2<=0 || Bag->Payload.SourceEntity!=Body.Victim.EntityId) { Outcome=ELDCombatReject::TargetUnavailable; }
        else if (!bSight) { Outcome=ELDCombatReject::Blocked; }
        else
        {
            if (!KickOwnBag(*Bag,FootOf(Actor),Mode->GetAuthorityNowMs(),Error)) { return false; }
            Body.ComboStep=Action.ComboStep;
            Body.ComboStartMs=Action.StartedAtMs;
        }
        FinishAction(Body,Outcome,Outcome==ELDCombatReject::None);
        return true;
    }
    if (!Action.Breakable.IsExplicitlyNull())
    {
        ALDBreakableProp* Prop = Action.Breakable.Get();
        if (IsActionBlocked(Body, ELDCombatControlAction::Basic)) { Outcome = ELDCombatReject::ControlBlocked; }
        else if (!Prop || Prop->IsBroken() || Prop->BreakSerial()!=Action.BreakableSerial)
        { Outcome = ELDCombatReject::TargetUnavailable; }
        else if (!Prop->HasClearAttack(FootOf(Actor))) { Outcome = ELDCombatReject::Blocked; }
        else
        {
            Prop->AcceptDamage(FGuid::NewGuid(),false,Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid());
            Body.ComboStep=Action.ComboStep;
            Body.ComboStartMs=Action.StartedAtMs;
        }
        FinishAction(Body,Outcome,Outcome==ELDCombatReject::None);
        return true;
    }
    const FLDCombatBodyRef TargetRef=Action.TargetBody;
    ALDCharacter* TargetActor=nullptr;
    const FLDBodyCombatState* TargetBody=TargetRef.IsValid() ? FindBody(TargetRef,&TargetActor) : nullptr;
    // D 丝滑档: a swing at a body that dashed with its innate D after the swing started lost its lock and misses (the cadence it
    // committed stays spent).
    if (TargetBody && TargetBody->DashLockBrokenAtMs>0 && TargetBody->DashLockBrokenAtMs>=Action.StartedAtMs)
    {
        Outcome=ELDCombatReject::LockMissBroken;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_BASIC_RELEASE token=%llu outcome=refused reason=%u"),Action.Token,uint32(Outcome));
        if (Action.Key.Origin!=ELDCombatRequestOrigin::Direct) { LedgerActionRefused(Body.Victim.EntityId,Outcome); }
        if (Body.Victim.Kind==ELDVictimKind::Contender) { Body.Cues.LastMissAtMs=Mode->GetAuthorityNowMs(); }
        FinishAction(Body,Outcome,false);
        return true;
    }
    FLDBasicReleaseInput Gate;
    Gate.bAttackBlocked=IsActionBlocked(Body,ELDCombatControlAction::Basic);
    Gate.bTauntAllows=LDControl::TauntAllows(Body.Taunt,Mode->GetAuthorityNowMs(),true,TargetRef);
    Gate.Committed=TargetRef;
    if (TargetBody && TargetActor) { Gate.Current={TargetBody->Victim,TargetBody->Identity}; }
    Gate.bCurrentPendingDeath=TargetBody && TargetBody->bPendingDeath;
    Gate.bTargetPresent=TargetRef.Victim.Kind!=ELDVictimKind::Contender || Mode->IsMemberPresent(TargetRef.Victim.EntityId);
    Gate.bSelf=TargetRef.Victim.EntityId==Record->Entity;
    // Observation is resolved afresh for this release (contenders through Vision; camp attackers by server body).
    FLDCombatBodyRef Seen;
    FVector SeenFoot;
    ELDCombatReject SeenReject;
    Gate.bObserved=ResolveUnitTarget(*Record,Actor,Action.Target,Seen,SeenFoot,SeenReject) && Seen==TargetRef;
    if (Gate.bObserved)
    {
        bool bFault=false;
        Gate.bClearSight=LDCA::ClearSight(*Mode,*GetWorld(),FootOf(Actor),SeenFoot,bFault);
        if (bFault) { Error=TEXT("Basic release sight failed on a registered body."); return false; }
    }
    Outcome=LDCombatSourceRules::BasicReleaseGate(Gate);
    if (Outcome!=ELDCombatReject::None)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_BASIC_RELEASE token=%llu outcome=refused reason=%u"),Action.Token,uint32(Outcome));
        // A Direct swing's refusal is counted when its receipt turns Rejected (StoreReceipt); a Nav-origin one only here.
        if (Action.Key.Origin!=ELDCombatRequestOrigin::Direct) { LedgerActionRefused(Body.Victim.EntityId,Outcome); }
        // CB-05: a swing that lost sight of a standing target tells its owner it missed (owner-only cue).
        if (Body.Victim.Kind==ELDVictimKind::Contender && LDCombatSourceRules::BasicReleaseMissed(Gate))
        { Body.Cues.LastMissAtMs=Mode->GetAuthorityNowMs(); }
        FinishAction(Body,Outcome,false);
        return true;
    }
    UE_LOG(LogLDCombat,Verbose,TEXT("LD_COMBAT_BASIC_RELEASE token=%llu outcome=hit distance_cm=%.0f"),Action.Token,
        FVector::Dist2D(FootOf(Actor),FootOf(*TargetActor)));
    // 淫人王 step 2 (DUEL.BasicReach): a contender's swing at a contender misses when its target walked further than its range
    // plus DUEL.BasicSlack during the windup (the cadence stays spent).
    if (const FLDBrawlCombat& Duel=DuelRules(); Duel.bBasicReach && Body.Victim.Kind==ELDVictimKind::Contender
        && TargetBody && TargetBody->Victim.Kind==ELDVictimKind::Contender && TargetActor)
    {
        const double Distance=FVector::Dist2D(FootOf(Actor),FootOf(*TargetActor));
        const double Reach=LDCA::ToDouble(Body.AttributeProjection.Final.AttackRangeCm)+Duel.BasicSlackCm;
        if (Distance>Reach)
        {
            Outcome=ELDCombatReject::LockMissOutOfRange;
            UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_SWING t=%lld by=%s target=%s outcome=walked distance=%.0f reach=%.0f"),
                Mode->GetAuthorityNowMs(),*LDLog::Id(Body.Victim.EntityId),*LDLog::Id(TargetBody->Victim.EntityId),Distance,Reach);
            if (Action.Key.Origin!=ELDCombatRequestOrigin::Direct) { LedgerActionRefused(Body.Victim.EntityId,Outcome); }
            Body.Cues.LastMissAtMs=Mode->GetAuthorityNowMs();
            FinishAction(Body,Outcome,false);
            return true;
        }
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_SWING t=%lld by=%s target=%s outcome=landed distance=%.0f reach=%.0f step=%u"),
            Mode->GetAuthorityNowMs(),*LDLog::Id(Body.Victim.EntityId),*LDLog::Id(TargetBody->Victim.EntityId),Distance,Reach,
            uint32(Action.ComboStep));
    }
    return LandBasic(Actor,Body,Action,Error);
}

bool ALDCombatDirector::LandBasic(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action, FString& Error)
{
    auto* Mode=Core();
    const auto* Content=Catalog();
    if (!Mode || !Content || !Action.TargetBody.IsValid())
    { Error=TEXT("A landing basic lost its core, catalog or committed target."); return false; }
    const auto& Final=Body.AttributeProjection.Final;
    FLDCombatHit Hit;
    Hit.HitId=FGuid::NewGuid();
    Hit.EffectId=FGuid::NewGuid();
    Hit.Token=Action.Token;
    Hit.Target=Action.TargetBody;
    Hit.SourceBody={Body.Victim,Body.Identity};
    Hit.SourceEntity=Body.Victim.EntityId;
    Hit.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
    Hit.Source.Kind=ELDCombatSourceKind::Basic;
    Hit.HitClass=ELDCombatHitClass::BasicPrimary;
    Hit.ADRatioBp=Body.Victim.Kind==ELDVictimKind::Contender ? Content->Get().Character.BasicADRatioBp : LDCA::MonsterBasicADRatioBp;
    Hit.SourceADP2=Final.ADP2;
    if(Body.Victim.Kind==ELDVictimKind::CampMember)
    {
        const FLDDemoMonsterDefinition* Monster=nullptr;
        if(!Content->FindMonsterByName(Body.MonsterId,Monster,Error)){return false;}
        Body.MonsterAttackCount=Monster->Skill.Every>0?(Body.MonsterAttackCount+1)%Monster->Skill.Every:0;
        if(Body.bMonsterEnraged){Hit.ADRatioBp+=Body.CampStage>=Monster->Skill.EvolveStage?Monster->Skill.EvolvedPassiveBp:Monster->Skill.PassiveBp;}
    }
    Hit.SourceAPP2=Final.APP2;
    if (!SnapshotOnHit(Body,10000,Hit,Error)) { return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    // Mechanics phase 2 (PO-approved 2026-12-20): a melee basic swung at a body behind an enemy wall strikes the wall instead
    // (a flying basic meets it as any flight does).
    {
        TArray<FLDPassiveEffectRef> WallFlights;
        if (Body.Victim.Kind==ELDVictimKind::Contender
            && !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::BasicProjectile,{ELDCombatSourceKind::Basic,NAME_None},WallFlights,Error))
        { return false; }
        ALDCharacter* Swung=nullptr;
        FindBody(Action.TargetBody,&Swung);
        const int32 WallIndex=WallFlights.IsEmpty() && Swung ? EnemyWallNear(Body.Victim.EntityId,FootOf(Actor),FootOf(*Swung),0.) : INDEX_NONE;
        if (WallIndex!=INDEX_NONE && WallShields(FootOf(Actor),FootOf(*Swung)))
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_WALL_STRUCK t=%lld by=%s wall=%s kind=basic"),Now,*LDLog::Id(Body.Victim.EntityId),
                *LDLog::Id(Bags[WallIndex].Payload.SourceEntity));
            DamageBag(Bags[WallIndex],Hit,Now);
            return true;
        }
    }
    // Auto-empower: an empowered punch pays at its release on a bar holding the cost (else it lands as the ordinary step it
    // would have been); it lands as a third step without moving the combo.
    int32 EmpowerSerial=0;
    uint8 ComboStep=Action.ComboStep;
    if (Action.bEmpowered && Body.Victim.Kind==ELDVictimKind::Contender)
    {
        const FLDDemoEmpowerParameters* EmpowerP=EmpowerTerms();
        const FLDCombatEntityRecord* Record=FindRecord(Body.Victim.EntityId);
        const bool bApplied=EmpowerP && (Action.bEmpowerPrepaid || (Record && Record->bUnlimitedSkills)
            || LDAutoEmpower::CanPay(*EmpowerP,Body.Resources.MomentumP2));
        EmpowerSerial=PayEmpower(Body,Action,bApplied,Now);
        if (!EmpowerSerial)
        { ComboStep=LDMomentum::NextComboStep(Body.ComboStep,Body.ComboStartMs,Action.StartedAtMs,Content->Get().Parameters.Combo.ResetMs); }
    }
    // COMBO.StepRatios: the contender's combo step scales the basic's own raw package (not the merged empowered ones)
    // before its critical roll. The released step is the body's combo from now on.
    if (Body.Victim.Kind==ELDVictimKind::Contender && ComboStep>0)
    {
        const int64 ComboBp=LDMomentum::ComboRatioBp(Content->Get().Parameters.Combo,ComboStep);
        if (ComboBp<=0 || Hit.ADRatioBp>MAX_int64/ComboBp) { Error=TEXT("A combo step leaves the checked numeric domain."); return false; }
        Hit.ADRatioBp=Hit.ADRatioBp*ComboBp/10000;
        Hit.ComboStep=ComboStep;
        Hit.BasicIntervalMs=Action.BasicIntervalMs;
        if (!EmpowerSerial)
        {
            Body.ComboStep=ComboStep;
            Body.ComboStartMs=Action.StartedAtMs;
        }
    }
    Hit.EmpowerSerial=EmpowerSerial;
    // Spec §10.2: every live empowered package (one per source: S11, S17, B12) joins this one primary hit before its
    // critical roll, so the hit crits, heals and counts once.
    const int32 PendingBefore=Body.Empowers.Num();
    TArray<FLDCombatEmpower> Taken;
    int64 EmpowerP2=0;
    if (!LDCombatControl::ConsumeEmpowers(Body.Empowers,Now,Taken,EmpowerP2) || EmpowerP2>MAX_int64-Hit.BaseP2)
    { Error=TEXT("The empowered packages of a basic leave the checked numeric domain."); return false; }
    // B04 (numeric domain only): the primary hit's own share of the raw package must stay checkable beside the merged
    // packages (S11, S17, B12, C09); 揍人续命 heals from the puncher's max HP and reads no share of the hit.
    if (EmpowerP2>0)
    {
        const auto Part=[](int64 ValueP2, int64 Bp) { return ValueP2<=0 || Bp<=0 ? int64(0) : ValueP2/10000*Bp+ValueP2%10000*Bp/10000; };
        const int64 OwnP2=FMath::Max<int64>(Hit.BaseP2,0)+Part(Hit.SourceADP2,Hit.ADRatioBp)+Part(Hit.SourceAPP2,Hit.APRatioBp);
        if (OwnP2<0 || OwnP2>MAX_int64/10000-EmpowerP2)
        { Error=TEXT("The own share of an empowered basic leaves the checked numeric domain."); return false; }
    }
    Hit.BaseP2+=EmpowerP2;
    // Spec §6.5: a contender's basic opens its chain; every card its landing triggers (consumed packages, A04/A06/A07/A09/A11,
    // A08) is a step of it.
    TGuardValue<FGuid> ChainScope(CurrentChain,OpenChain(Body,Hit.EffectId,FGuid(),Now));
    if (EmpowerSerial>0) { MarkEmpoweredChain(); }
    bool bChargeBonusEnded=false;
    for (const FLDCombatEmpower& Package : Taken)
    {
        // A card's package (D03) is one trigger when a landed basic consumes it; arming it is none.
        if (Package.Source.Kind==ELDCombatSourceKind::Card) { LedgerCardTriggered(Body,Package.Source.DefinitionId); }
        // The stats held while charges remain end with the last charge.
        if (Package.Charges==0 && Package.bChargeBonus)
        {
            bChargeBonusEnded|=Body.TimedBonuses.RemoveAll([&Package](const FLDCombatTimedBonus& Row)
            { return Row.EffectId==Package.EffectId; })>0;
        }
    }
    if (bChargeBonusEnded && !RefreshTemporary(Body,&Actor,Now,Error)) { return false; }
    // One critical sample per AttackId, at the successful release only; 补刀 makes it certain on a nearly dead monster.
    Hit.bCritical=Final.CritChanceBp>0 && CritRandom.RandRange(0,9999)<Final.CritChanceBp;
    Hit.bCritical|=FinisherCrit(Body,Hit.Target);
    // 抢拍: a critical basic counts as the third combo step (its weight, its third-step cards and cue), then the combo starts over.
    if (Hit.bCritical && Body.Victim.Kind==ELDVictimKind::Contender && Hit.ComboStep>0 && Hit.ComboStep<3
        && HasMilestone(Body,ELDMilestoneStat::Strength,2))
    {
        const int64 FromBp=LDMomentum::ComboRatioBp(Content->Get().Parameters.Combo,Hit.ComboStep);
        const int64 ToBp=LDMomentum::ComboRatioBp(Content->Get().Parameters.Combo,3);
        if (FromBp<=0 || Hit.ADRatioBp>MAX_int64/FMath::Max<int64>(ToBp,1)) { Error=TEXT("A tempo third step leaves the checked numeric domain."); return false; }
        Hit.ADRatioBp=Hit.ADRatioBp*ToBp/FromBp;
        Hit.ComboStep=3;
        if (!EmpowerSerial) { Body.ComboStep=3; }
    }
    // The empowered packages' own terms add momentum, breach, a last-charge stun or a certain crit.
    for (const FLDCombatEmpower& Package : Taken)
    {
        Hit.bCritical|=Package.bAlwaysCrit;
        Hit.BreachStacks+=Package.BreachStacks;
        if (Package.MomentumP2>0) { GrantMomentum(Body,Package.MomentumP2,ELDMomentumBook::Skill); }
        if (Package.Charges==0 && Package.LastStunMs>0) { Hit.StunDurationMs=FMath::Max(Hit.StunDurationMs,Package.LastStunMs); }
    }
    // An A04 push leaves from the holder's foot (this one if the holder is gone when it lands).
    Hit.KnockbackAnchorCm=FootOf(Actor);
    // Cards of the landing basic: A04's push, A06/A09 strikes and A11 riders queue with it.
    TArray<FLDCombatHit> Extra;
    if (!OnBasicLanded(Body,Hit,Extra,Error)) { return false; }
    // A05: a contender's basic flies (below); an empowered flying punch pierces instead of striking a cone.
    TArray<FLDPassiveEffectRef> Flights;
    if (Body.Victim.Kind==ELDVictimKind::Contender
        && !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::BasicProjectile,{ELDCombatSourceKind::Basic,NAME_None},Flights,Error))
    { return false; }
    // Auto-empower: the empowered punch pushes its target and strikes the cone ahead (the copies above take neither).
    if (EmpowerSerial>0 && !EmpowerPunch(Actor,Body,Hit,Extra,!Flights.IsEmpty(),Error)) { return false; }
    // #345 card_spellblade_echo: after casting a skill, next charges of basics unleash an AP area wave carrying that skill's element.
    if (Body.SpellbladeCharges>0 && Now<Body.SpellbladeUntilMs)
    {
        TArray<FLDPassiveEffectRef> Echoes;
        if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::SpellbladeEcho,Echoes,Error)) { return false; }
        ALDCharacter* EchoTargetActor=nullptr;
        FindBody(Action.TargetBody,&EchoTargetActor);
        if (!Echoes.IsEmpty() && EchoTargetActor)
        {
            --Body.SpellbladeCharges;
            int64 EchoAPBp=0;
            for (const FLDPassiveEffectRef& Ref : Echoes) { EchoAPBp+=Ref.Effect.RatioBp; }
            const double EchoRadius=LDCA::ToDouble(Echoes[0].Effect.RadiusCm)*HulkingAreaScaleOf(Body);
            TArray<FLDCombatBodyRef> Around;
            if (EchoRadius>0 && CollectAreaTargets(FootOf(*EchoTargetActor),EchoRadius,&Body,Body.Victim.EntityId,Around,Error))
            {
                const FGuid EchoId=FGuid::NewGuid();
                for (const FLDCombatBodyRef& Enemy : Around)
                {
                    FLDCombatHit Blade;
                    Blade.HitId=FGuid::NewGuid();
                    Blade.EffectId=EchoId;
                    Blade.Target=Enemy;
                    Blade.SourceBody=Hit.SourceBody;
                    Blade.SourceEntity=Hit.SourceEntity;
                    Blade.CreditOwner=Hit.CreditOwner;
                    Blade.Source=Echoes[0].Source;
                    Blade.HitClass=ELDCombatHitClass::Ability;
                    Blade.APRatioBp=EchoAPBp;
                    Blade.SourceADP2=Final.ADP2;
                    Blade.SourceAPP2=Final.APP2;
                    if (Body.SpellbladeElement==ELDCombatElement::Fire) { Blade.BurnStacks=1; }
                    else if (Body.SpellbladeElement!=ELDCombatElement::None)
                    {
                        Blade.NativeElements|=LDCombatElements::Bit(Body.SpellbladeElement);
                    }
                    if (!StampElementSnapshot(Body,Blade,Error)) { return false; }
                    Extra.Add(MoveTemp(Blade));
                }
                if (!Around.IsEmpty()) { LedgerCardTriggered(Body,Echoes[0].Key); }
            }
        }
    }
    // A05: a contender's basic flies toward its target as a dodgeable projectile carrying its strikes and riders; it lands on
    // the first legal body in its way instead of the target for certain.
    ALDCharacter* TargetActor=nullptr;
    FindBody(Action.TargetBody,&TargetActor);
    if (!Flights.IsEmpty() && TargetActor)
    {
        const FLDDemoEffectDefinition& Flight=Flights[0].Effect;
        const auto Cm=[](const FLDDemoRational& V) { return V.Denominator>0 ? double(V.Numerator)/double(V.Denominator) : 0.; };
        FLDCombatProjectile Projectile;
        Projectile.EffectId=Hit.EffectId;
        Projectile.FlightId=FGuid::NewGuid();
        Projectile.Token=Action.Token;
        Projectile.SourceBody=Hit.SourceBody;
        Projectile.SourceEntity=Hit.SourceEntity;
        Projectile.CreditOwner=Hit.CreditOwner;
        Projectile.Source=Hit.Source;
        Projectile.OriginCm=FootOf(Actor);
        Projectile.Direction=(FootOf(*TargetActor)-Projectile.OriginCm).GetSafeNormal2D();
        Projectile.SpeedCmPerSec=Cm(Flight.ExtraDistanceCm);
        // It reaches as far as the holder's (card-extended) attack range plus the target's body.
        Projectile.RangeCm=Cm(Final.AttackRangeCm)+TargetActor->GetCapsuleComponent()->GetScaledCapsuleRadius();
        Projectile.RadiusCm=Cm(Flight.RadiusCm);
        Projectile.AdvancedThroughMs=Now;
        Projectile.Payload=Hit;
        Projectile.Riders=MoveTemp(Extra);
        // A08 waits for the flight to strike a body.
        Projectile.bComboCast=true;
        Projectile.ComboBasic=Action;
        // Auto-empower: the empowered punch flies through every body to the end of its reach; the others take its cone share.
        if (EmpowerSerial>0)
        {
            const FLDDemoEmpowerParameters* EmpowerP=EmpowerTerms();
            Projectile.bEmpowerPunch=true;
            Projectile.PierceRemaining=32;
            Projectile.PierceScaleBp=EmpowerP ? EmpowerP->FistConeRatioBp : 0;
        }
        if (Projectile.Direction.IsNearlyZero() || Projectile.SpeedCmPerSec<=0)
        { Error=TEXT("A flying basic has no direction or speed."); return false; }
        Projectiles.Add(MoveTemp(Projectile));
        LedgerCardTriggered(Body,Flights[0].Key);
    }
    else
    {
        PendingHits.Add(Hit);
        PendingHits.Append(MoveTemp(Extra));
        // A08: the third step also releases the Q skill (queued for the next authority step).
        if (!QueueComboCast(Body,Action,Hit,Now,Error)) { return false; }
    }
    LedgerEffectReleased(Body,Hit.EffectId,ELDBlueprintFact::BasicAttacks);
    if (!Taken.IsEmpty() || Body.Empowers.Num()!=PendingBefore)
    {
        ++Body.StateRevision;
        MarkViewChanged(Body.Victim.EntityId);
    }
    FinishAction(Body,ELDCombatReject::None,true);
    return true;
}

bool ALDCombatDirector::ReleaseAbility(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
    ELDCombatReject& Reject, FString& Error, int64* OutLockMissCooldownMs)
{
    Reject=ELDCombatReject::None;
    auto* Mode=Core();
    const auto* Content=Catalog();
    auto* Record=FindRecord(Body.Victim.EntityId);
    if (!Mode || !Content || !Record) { Error=TEXT("Ability release lost its core, catalog or entity record."); return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    // Re-check the exact source: a forgotten or replaced source cannot release (and pays nothing).
    FLDCombatSourceRef Source;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    if (!ResolveEntry(*Record,Action.Entry,Source,Ability) || Source!=Action.Source)
    { Reject=ELDCombatReject::SourceUnavailable; return true; }
    FLDCombatActiveTerms Terms;
    auto* Track=TrackFor(*Record,Action.Entry);
    if (!ActiveOf(*Record,Source,Ability,Terms,&Action.RunUp) || !Track)
    { Reject=ELDCombatReject::SourceUnavailable; return true; }
    // Auto-empower: an action admitted as empowered releases empowered while the bar still holds the cost (else normally).
    const FLDDemoEmpowerParameters* EmpowerP=EmpowerTerms();
    const bool bEmpowerAsked=Action.bEmpowered && !Action.bAutoRecast;
    const bool bEmpowered=bEmpowerAsked && EmpowerP && (Record->bUnlimitedSkills || LDAutoEmpower::CanPay(*EmpowerP,Body.Resources.MomentumP2));
    if (bEmpowered && !ApplyEmpowerTerms(Body,*Record,Ability,Action.EmpowerProcessor,Terms,Error)) { return false; }
    // home_turf: released from inside one of the caster's own creations, the skill grows.
    if (StandsInOwnCreation(Body,FootOf(Actor),Now)) { LDCombatSourceRules::ApplyHomeTurf(Terms); }
    // A08: a combo cast releases its whole effect at its share (damage and shields by ShareBp = 0.45, hard-control durations
    // by 0.50 per #330 §5.2.6); K06: a repeat releases at its share of the damage.
    if (Action.bAutoRecast && Action.bWholeEffectShare)
    {
        const int64 ShareBp=Action.AutoRecastScaleBp;
        const int64 HardControlShareBp=5000;
        if (!LDSkillGrowth::ScaleValues(Terms.Values,ShareBp,ShareBp))
        { Error=TEXT("A combo cast's share overflows its effect."); return false; }
        const auto Share=[ShareBp](int64& Value) { Value=Value/10000*ShareBp+Value%10000*ShareBp/10000; };
        const auto ShareHardControl=[HardControlShareBp](int64& Value)
        { Value=FMath::Max<int64>(1,Value/10000*HardControlShareBp+Value%10000*HardControlShareBp/10000); };
        for (FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            const ELDDemoEffectOp Op=Effect.GetOp();
            if (Effect.IsControl()) { ShareHardControl(Effect.DurationMs); }
            else if (Op==ELDDemoEffectOp::Slow || Op==ELDDemoEffectOp::Knockback) { Share(Effect.DurationMs); }
            if (int64* Composed=Effect.ComposedControlMs(); Composed && Composed!=&Effect.DurationMs) { ShareHardControl(*Composed); }
            // Amounts ScaleValues does not grow: a pull's meeting damage.
            if (Op==ELDDemoEffectOp::Pull) { Share(Effect.BaseP2); Share(Effect.ADRatioBp); }
        }
        // A pull a card carries outside the value set meets at its share too.
        if (Terms.PullTerms.IsSet()) { Share(Terms.PullTerms->BaseP2); Share(Terms.PullTerms->ADRatioBp); Share(Terms.PullTerms->DurationMs); }
    }
    else if (Action.bAutoRecast)
    {
        Terms.PackageScaleBp=Terms.PackageScaleBp/10000*Action.AutoRecastScaleBp+Terms.PackageScaleBp%10000*Action.AutoRecastScaleBp/10000;
        LDCombatSourceRules::ScaleReleaseEffects(Terms,Action.AutoRecastScaleBp,true);
    }
    ApplyArcaneRune(Body, Source, Now, Terms);
    // 脑子转得快 (Phase 2E): a release of another skill inside the window costs less momentum (spent once it pays below); the
    // same cut the admission and the owner read model priced (EffectiveMomentumCostP2).
    const int64 QuickCutBp=Action.bAutoRecast ? 0 : QuickWitCutBp(Body,Source,Now);
    Terms.Values.MomentumCostP2=LDCombatSourceRules::QuickWitCostP2(Terms.Values.MomentumCostP2,QuickCutBp);
    // 连珠炮 (Phase 2E): a barrage's follow-up shot is a derived copy without its push (BuildReleasePayload marks it).
    if (Action.BarrageShot>0)
    {
        Terms.Values.Effects.RemoveAll([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::Knockback || Effect.GetOp()==ELDDemoEffectOp::Pull; });
        Terms.Pull.Reset();
        Terms.PullTerms.Reset();
    }
    // Product decision 2026-12 (cast smoothness): only the pressed release moves its caster (build_bolt, build_vanish,
    // build_leap). A 再来一遍 repeat or a 连珠炮 follow-up releases where its caster stands: it never restarts the dash (its
    // root motion and its contact), so the walk the dash handed over flows on and a wall ahead never breaks the barrage.
    if (Action.bAutoRecast && !Action.bWholeEffectShare)
    {
        Terms.Values.Effects.RemoveAll([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::Dash || Effect.GetOp()==ELDDemoEffectOp::Leap; });
    }
    const FLDDemoAbilityValues* ValuesDef=&Terms.Values;
    const FLDDemoTargetDefinition& TargetDef=Terms.Target;
    // The caster's foot before any displacement of this release (areas, zones and pushes centre here).
    const FVector ReleaseFoot=FootOf(Actor);
    // The innate dash takes the approved character's dash terms (D19).
    const bool bInnate=Source.Kind==ELDCombatSourceKind::Innate;
    FLDInnateDashTerms Innate;
    if (bInnate && !InnateDashFor(Innate,Error)) { return false; }
    // K08 and D05 on D: its issued cooldown and dash distance follow the cards (Terms).
    if (bInnate) { LDCombatSourceRules::ScaleInnateDash(Innate,Terms); }
    // A stun or taunt that landed during the windup ends it (normally already abandoned at the hit).
    FLDActiveGateInput Gate;
    Gate.NowMs=Now;
    // A K06 repeat costs nothing and issues no cooldown.
    const bool bRecast=Action.bAutoRecast;
    // K12: the release pays health instead of momentum. Product decision 2026-12: it is never refused for health; its cost is
    // held at LDSkillCraft::MaxCastHealthBp of max health (with the craft_cost health below) and to the health past one whole
    // point the body keeps after that craft_cost health (LDSkillCraft::CastHealthCostP2), so it always casts and never kills.
    const bool bHealthCost=!bInnate && !bRecast && Terms.HPCostBpPerMomentum>0;
    // craft_cost: the health a build card binds to its release (never on a repeat or a recast), refused while the body
    // cannot pay it with the release's other health payments and live.
    const FLDDemoEffectDefinition* CraftBound=bInnate || bRecast ? nullptr : LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::CraftCost);
    const int64 CraftHealthP2=CraftBound ? LDSkillCraft::ShareP2(Body.Resources.MaxHpP2,CraftBound->RatioBp) : 0;
    const int64 HealthCostP2=bHealthCost ? LDSkillCraft::CastHealthCostP2(Body.Resources.MaxHpP2,Terms.HPCostBpPerMomentum,
        ValuesDef->MomentumCostP2,CraftBound ? CraftBound->RatioBp : 0,FMath::Max<int64>(Body.Resources.HpP2-CraftHealthP2,0)) : 0;
    // 分期: a holder short of the cost pays the whole bar; the shortfall becomes extra cooldown of this release.
    const bool bInstallment=InstallmentApplies(Body,bInnate,bRecast || bHealthCost,ValuesDef->MomentumCostP2);
    const int64 InstallmentMs=bInstallment ? LDMilestones::InstallmentMs(Content->Get().Parameters.Milestone,
        ValuesDef->MomentumCostP2-Body.Resources.MomentumP2) : 0;
    if (CraftHealthP2>0 && Body.Resources.HpP2<=CraftHealthP2+HealthCostP2)
    { Reject=ELDCombatReject::HealthShort; return true; }
    // 技能不要钱: every Q/W/E release (not a repeat or recast) pays DAILY.FreeSkillHPCost of max health, refused while the
    // body cannot pay it with the release's other health payments and live.
    const ILDLifeAuthority* DailyMode=Authority();
    const bool bFreeSkillDay=!bInnate && DailyMode && DailyMode->HasDaily(ELDDailyModifier::FreeSkills);
    const int64 FreeSkillHealthP2=bFreeSkillDay && !bRecast
        ? LDSkillCraft::ShareP2(Body.Resources.MaxHpP2,Content->Get().Parameters.Daily.FreeSkillHPCostBp) : 0;
    if (FreeSkillHealthP2>0 && Body.Resources.HpP2<=FreeSkillHealthP2+CraftHealthP2+HealthCostP2)
    { Reject=ELDCombatReject::HealthShort; return true; }
    Gate.ReadyAtMs=(bRecast || Record->bUnlimitedSkills) ? Now : Track->ReadyAtMs;
    if (!ActiveChargesOf(Body,Source,Terms,Gate.Charges,Error)) { return false; }
    Gate.ChargeMs=Track->LastDurationMs;
    Gate.MomentumP2=Body.Resources.MomentumP2;
    // The innate dash costs no momentum.
    Gate.MomentumCostP2=bInnate || bRecast || bHealthCost ? 0 : bInstallment ? Body.Resources.MomentumP2 : ValuesDef->MomentumCostP2;
    // Only an action that displaces its caster is a dash for the root matrix (a ground zone is not).
    Gate.bDash=LDCombatSourceRules::DisplacesCaster(*ValuesDef);
    Gate.Roots=&Body.Roots;
    Gate.bControlBlocked=IsCastBlocked(Body,Source.Kind,Action.bAutoRecast);
    Gate.bDisplacementBlocked=IsActionBlocked(Body,ELDCombatControlAction::Displacement);
    Reject=LDCombatSourceRules::ActiveGate(Gate,Content->Get().Policies);
    if (Reject!=ELDCombatReject::None) { return true; }
    FLDCombatBodyRef UnitTarget;
    FVector TargetFoot=FVector::ZeroVector;
    if (TargetDef.Mode==ELDDemoTargetMode::Unit)
    {
        const FVector Foot=FootOf(Actor);
        ALDBreakableProp* Prop=nullptr;
        if (Action.Target.Kind==ELDCombatTargetKind::Prop)
        {
            Prop=Action.Breakable.Get();
            if (!Prop || Prop->IsBroken() || Prop->BreakSerial()!=Action.BreakableSerial)
            { Reject=ELDCombatReject::TargetUnavailable; return true; }
            TargetFoot=Prop->NearestSide(Foot);
        }
        else if (!ResolveUnitTarget(*Record,Actor,Action.Target,UnitTarget,TargetFoot,Reject) || UnitTarget!=Action.TargetBody)
        { Reject=ELDCombatReject::TargetUnavailable; return true; }
        double RangeCm=0;
        if (!CastRangeCm(Body,TargetDef,RangeCm,Error)) { return false; }
        // A locked skill on a body: a target that left the reach (plus LockSlackCm) or the sight during the windup makes
        // the release miss. The miss pays half its momentum and its cooldown runs LockMissCooldownMs.
        const bool bLockedBody=!bInnate && !bRecast && !Prop;
        const FLDBrawlCombat& Duel=DuelRules();
        const double ReachCm=bLockedBody ? RangeCm+(Duel.bLock ? Duel.LockSlackCm : LockSlackCm)
            : Action.BarrageShot>0 && Action.BarrageBreakBp>0 ? RangeCm*double(Action.BarrageBreakBp)/10000. : RangeCm;
        bool bFault=false;
        // lock_break: a lock started before its target broke it misses.
        const FLDBodyCombatState* Locked=bLockedBody ? FindBody(UnitTarget) : nullptr;
        const bool bBroken=Locked && Locked->LockBrokenAtMs>0 && Locked->LockBrokenAtMs>=Action.StartedAtMs;
        const bool bInReach=!bBroken && FVector::Dist2D(Foot,TargetFoot)<=ReachCm;
        const bool bClear=bInReach && LDCA::ClearReach(*Mode,*GetWorld(),Foot,TargetFoot,bFault,Prop);
        if (bFault) { Error=TEXT("Ability release sight failed on a registered body."); return false; }
        if (!bInReach || !bClear)
        {
            Reject=bInReach ? ELDCombatReject::Blocked : ELDCombatReject::OutOfRange;
            if (bLockedBody)
            {
                // CB-04: the receipt says the release whiffed (and so paid), not that it never ran.
                Reject=bBroken ? ELDCombatReject::LockMissBroken : bInReach ? ELDCombatReject::LockMissBlocked : ELDCombatReject::LockMissOutOfRange;
                const int64 MissP2=FMath::Min(FMath::Max<int64>(Body.Resources.MomentumP2,0),(Gate.MomentumCostP2*LockMissMomentumShareBp+9999)/10000);
                if (MissP2>0) { GrantMomentum(Body,-MissP2,ELDMomentumBook::Spent); }
                int64 MissCooldownMs=0;
                if (!Record->bUnlimitedSkills)
                {
                    MissCooldownMs=IsRestContender(Body)
                        ? LDPacing::CutCooldownMs(LockMissCooldownMs,RestCooldownReductionBp) : LockMissCooldownMs;
                    Track->ReadyAtMs=FMath::Max(Track->ReadyAtMs,Now+MissCooldownMs);
                }
                if (OutLockMissCooldownMs) { *OutLockMissCooldownMs=MissCooldownMs; }
                ++Body.StateRevision;
                MarkViewChanged(Body.Victim.EntityId);
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LOCK_MISS t=%lld src=%s active=%s paid=%s"),Now,*LDLog::Id(Body.Victim.EntityId),
                    *Source.DefinitionId.ToString(),*LDLog::P2(MissP2));
                // 淫人王 step 2: a lock that missed is a whiff (its recovery and the cast telemetry).
                if (Duel.AnyOn() && Body.Victim.Kind==ELDVictimKind::Contender)
                {
                    const int32 Slot=Action.Entry==ELDCombatEntry::Q ? 0 : Action.Entry==ELDCombatEntry::W ? 1 : Action.Entry==ELDCombatEntry::E ? 2 : INDEX_NONE;
                    const int64 WhiffMs=LDCombatDuel::RecoverMs(Duel,Slot,0,false);
                    StartDuelRecovery(Body,Source,Action.Entry,0,false,Now);
                    UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_CAST t=%lld src=%s active=%s slot=%d face=targeted outcome=%s took_ms=0 whiff_ms=%lld gap_cm=%.0f"),
                        Now,*LDLog::Id(Body.Victim.EntityId),*Source.DefinitionId.ToString(),Slot,bBroken ? TEXT("dashed") : TEXT("walked"),WhiffMs,
                        FVector::Dist2D(Foot,TargetFoot));
                }
            }
            return true;
        }
    }
    auto* Movement=Cast<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
    const auto* DashEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Dash);
    // A ground, locked or self delivery has no aim of its own: its dash card heads for the point, the target, the pointer
    // heading it was pressed with or the facing; a backward card dashes straight away from that heading.
    const FVector DashHeading=DashEffect ? LDCombatSourceRules::CraftDashHeading(Action.Direction,TargetDef.Mode,FootOf(Actor),
        FVector(Action.TargetPoint),TargetFoot,Actor.GetActorForwardVector()) : FVector::ZeroVector;
    const FVector DashWay=DashEffect && !bInnate && DashEffect->bReverse ? -DashHeading : DashHeading;
    if (DashEffect && (!Movement || !Movement->CanStartDash(DashWay,LDCA::DashProbeCm)))
    { Reject=ELDCombatReject::Blocked; return true; }
    FLDCombatAction DeliveryAction=Action;
    if (DashEffect) { DeliveryAction.Direction=DashHeading; }
    // A locked release leaves its creations under its target's feet (rule C).
    if (TargetDef.Mode==ELDDemoTargetMode::Unit) { DeliveryAction.TargetPoint=TargetFoot; }
    // A locked leap lands beside its target on the caster's side, short of its body (rule D), on legal ground.
    TOptional<FVector> LeapBeside;
    if (TargetDef.Mode==ELDDemoTargetMode::Unit && LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Leap))
    {
        ALDCharacter* TargetActor=nullptr;
        const double TargetRadius=FindBody(UnitTarget,&TargetActor) && TargetActor
            ? TargetActor->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.;
        const FVector Foot=FootOf(Actor);
        FVector Back=FVector(Foot.X-TargetFoot.X,Foot.Y-TargetFoot.Y,0.).GetSafeNormal2D();
        if (Back.IsNearlyZero()) { Back=-Actor.GetActorForwardVector().GetSafeNormal2D(); }
        const FVector Beside=TargetFoot+Back*(TargetRadius+Actor.GetCapsuleComponent()->GetScaledCapsuleRadius());
        const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
        if (Registry && Registry->Enabled() && !LDGroundLanding::Resolve(*Registry,Foot,Beside,FVector::Dist2D(Foot,Beside)+1.,
            Actor.GetCapsuleComponent()->GetCollisionShape(),LeapBeside,Error)) { return false; }
        if (!LeapBeside.IsSet()) { LeapBeside=Beside; }
    }
    // Every ground-point skill lands on legal ground (LDGroundLanding): a wall, a roof or ground off the walk lands short,
    // back along the cast. An impact or trap with nowhere to land refuses; a zone without a registered map, or with no
    // landing, keeps its clamped point.
    TOptional<FVector> LandedPoint;
    double GroundReachCm=LDCA::ToDouble(TargetDef.RangeCm);
    const bool bNeedsGround=TargetDef.Mode==ELDDemoTargetMode::GroundPoint
        && (LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::GroundImpact) || LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ContactTrap));
    if (TargetDef.Mode==ELDDemoTargetMode::GroundPoint)
    {
        const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
        const auto* Geometry=Registry ? Registry->GetGeometry() : nullptr;
        const bool bRegistered=Registry && Registry->Enabled() && Geometry && !Geometry->Surfaces.IsEmpty();
        if (bNeedsGround && !bRegistered) { Error=TEXT("A ground skill requires the registered ground surface."); return false; }
        // The release range (U05 eagle stance included), the reach the order approached with.
        if (!CastRangeCm(Body,TargetDef,GroundReachCm,Error)) { return false; }
        if (Action.Landing.IsSet()) { LandedPoint=Action.Landing->CentreCm; }
        else if (bRegistered && !LDGroundLanding::Resolve(*Registry,ReleaseFoot,Action.TargetPoint,GroundReachCm,
            Actor.GetCapsuleComponent()->GetCollisionShape(),LandedPoint,Error)) { return false; }
        if (LandedPoint.IsSet()) { DeliveryAction.TargetPoint=*LandedPoint; }
        else if (bNeedsGround) { Reject=ELDCombatReject::Blocked; return true; }
    }
    // Hit effects name their targets before anything is paid: a unit, a projectile, or every legal body in a self area.
    const FLDDemoEffectDefinition* DamageEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Damage);
    const FLDDemoEffectDefinition* SlowEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Slow);
    const FLDDemoEffectDefinition* StunEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Stun);
    const FLDDemoEffectDefinition* AreaEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::SelfArea);
    // #147 build v7 payload of the hits and the release.
    const FLDDemoEffectDefinition* BreachEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Breach);
    const FLDDemoEffectDefinition* BurnEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Burn);
    // #198 elements and their riders on the same hits.
    const FLDDemoEffectDefinition* WetEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Wet);
    const FLDDemoEffectDefinition* ElectrifyEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Electrify);
    const FLDDemoEffectDefinition* RotEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Rot);
    const FLDDemoEffectDefinition* ChillEffect=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Chill);
    const bool bHostile=DamageEffect || SlowEffect || StunEffect
        || BreachEffect || BurnEffect || WetEffect || ElectrifyEffect || RotEffect || ChillEffect
        || LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Knockback)
        // An impact, bag or trap is placed by StartSkillDelivery even when its payload carries no damage (a crafted skill).
        || LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::GroundImpact) || LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Bag)
        || LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ContactTrap);
    const bool bAreaMode=TargetDef.Mode==ELDDemoTargetMode::Self;
    if (bHostile && bAreaMode && !AreaEffect)
    {
        Error=TEXT("A self action with hit effects has no self_area to name its targets.");
        return false;
    }
    TArray<FLDCombatBodyRef> AreaTargets;
    // The origin is the caster's foot at release, before any dash of the same action moves it.
    // The reshapes and the hulking presence add into one multiplier of the self area (P1-C: ReleaseGeometryOf, the radius the
    // owner's preview and every observer's look show).
    const double EffectiveSelfAreaRadiusCm=AreaEffect ? ReleaseGeometryOf(Body,Terms).SelfAreaCm : 0.;
    if (bHostile && bAreaMode && AreaEffect
        && !CollectAreaTargets(FootOf(Actor),EffectiveSelfAreaRadiusCm,&Body,Body.Victim.EntityId,AreaTargets,Error))
    { return false; }
    // The duration is fixed at the actual release moment.
    int64 DurationMs=0, ReadyAt=0;
    if (!AbilityCooldownMs(*Content,Body,bInnate,bInnate ? Innate.CooldownMs : ValuesDef->CooldownMs,DurationMs,Error))
    { return false; }
    // 分期: the shortfall's cooldown, hasted and cut by the free-skill day like the skill's own.
    int64 InstallmentExtraMs=0;
    if (InstallmentMs>0)
    {
        const ILDLifeAuthority* Life=Authority();
        int64 ExtraMs=0;
        if (!InstallmentCooldownMs(*Content,Body,InstallmentMs,Life && Life->HasDaily(ELDDailyModifier::FreeSkills),ExtraMs,Error))
        { return false; }
        DurationMs+=ExtraMs;
        InstallmentExtraMs=ExtraMs;
        UE_LOG(LogLDCombat,Log,TEXT("LD_MILESTONE_INSTALLMENT t=%lld src=%s active=%s short=%s extra_ms=%lld"),Now,
            *LDLog::Id(Body.Victim.EntityId),*Source.DefinitionId.ToString(),
            *LDLog::P2(ValuesDef->MomentumCostP2-Body.Resources.MomentumP2),ExtraMs);
    }
    // One charge spent: a single-charge track is ready (ReadyAt <= now) here, so this is now + duration; a charged track
    // with a recovery running queues this charge after it.
    // Phase 2A: a Q/W/E release never comes back sooner than its slot's shortest reuse (SKILL.<Q|W|E>MinReuseSec), however
    // much haste shortened it; the rest's sparring keeps its own fifth of the cooldown.
    const int64 MinReuseMs=bInnate || bRecast || IsRestContender(Body) ? 0 : LDCombatSourceRules::MinReuseMs(Content->Get(),Source.DefinitionId);
    if (MinReuseMs>0) { DurationMs=FMath::Max(DurationMs,MinReuseMs); }
    if (Record->bUnlimitedSkills)
    {
        ReadyAt=Now;
        DurationMs=0;
        InstallmentExtraMs=0;
    }
    else if (!LDCombatSourceRules::SpendCharge(Track->ReadyAtMs,Now,DurationMs,ReadyAt))
    { Error=TEXT("A release's cooldown end overflows the match clock."); return false; }
    // The release's locked damage factors (K09/K12/K16/K17), read from the track's real ReadyAt before this release issues
    // the next one (K16's wait restarts after it).
    TArray<FLDDamageFactor> ReleaseFactorsNow;
    if (!ReleaseFactors(Body,*Record,Source,Track,Now,ReleaseFactorsNow,Error)) { return false; }
    auto ReleaseCards=MakeShared<FLDReleaseCardSnapshot>();
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::ShieldDamage,Source,ReleaseCards->Strikes,Error)
        || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::ShieldSpend,Source,ReleaseCards->Spends,Error)
        || !HostedOn(Body.AttributeProjection,ELDDemoEffectOp::OverhealShield,Source,ReleaseCards->Guards,Error)
        || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::SkillLifesteal,Source,ReleaseCards->Leeches,Error)
        || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::HitHasteOther,Source,ReleaseCards->Hastes,Error)
        || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::SetupMark,Source,ReleaseCards->Setups,Error)
        || !HostedOn(Body.AttributeProjection,ELDDemoEffectOp::ProjectileFlightAmp,Source,ReleaseCards->Flights,Error)) { return false; }
    // Every fallible step is done: pay once and register the effects. all_in pays the whole bar and grows the package by the
    // paid share of the cost (at most its cap). Product decision 2026-12: beside 血契 the two settle independently: the cost
    // is paid in health and all_in still spends the whole bar on its growth.
    const FLDDemoEffectDefinition* AllIn=bInnate || bRecast || bInstallment ? nullptr : LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::AllIn);
    const int64 PaidP2=AllIn && (Gate.MomentumCostP2>0 || (bHealthCost && ValuesDef->MomentumCostP2>0))
        ? FMath::Max(Gate.MomentumCostP2,Body.Resources.MomentumP2)
        : Gate.MomentumCostP2;
    // all_in, charge, low_hp_amp and tally_double (LDCombatSourceRules::ReleaseGrowth, which the owner's skill popup reads too).
    // tally_double: the holder's basic punches reached the body card's count, so this skill release (any skill, never a repeat
    // or the innate dash) doubles and starts them over, whether it then strikes anything or not.
    LDCombatSourceRules::FLDReleaseGrowthInput GrowthIn;
    GrowthIn.bAllIn=AllIn!=nullptr;GrowthIn.bCharge=!bInnate && !bRecast;
    GrowthIn.PaidP2=PaidP2;GrowthIn.HpP2=Body.Resources.HpP2;GrowthIn.MaxHpP2=Body.Resources.MaxHpP2;
    const FLDBrawlBuild& BuildRules=Content->Get().Build;
    GrowthIn.CapBp=BuildRules.ReleaseGrowthCapBp;
    // 淫人王 build rules: a skill holding an amplifier spends its press's one amplifier on it; the body's tally then waits,
    // its count kept, for a press that may use it.
    TSharedPtr<FLDCombatPress> Press=Action.Press;
    if (!Press.IsValid())
    {
        Press=MakeShared<FLDCombatPress>();
        Press->bAmpUsed=BuildRules.AmpsPerRelease>0 && Source.Kind==ELDCombatSourceKind::Learned
            && LDCombatSourceRules::HoldsAmp(BuildRules,Body.AttributeProjection,Source.DefinitionId);
    }
    if (!bRecast && !bInnate && !(BuildRules.AmpsPerRelease>0 && Press->bAmpUsed))
    {
        TArray<FLDPassiveEffectRef> Tallies;
        if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::TallyDouble,Tallies,Error)) { return false; }
        // Each further copy lowers the count by one, at least three (as copies on one skill did).
        const int32 Need=Tallies.IsEmpty() ? 0 : FMath::Max(3,Tallies[0].Effect.Count-(Tallies.Num()-1));
        GrowthIn.bTallyDue=Need>0 && Body.TallyHits>=Need;
    }
    const LDCombatSourceRules::FLDReleaseGrowth Growth=LDCombatSourceRules::ReleaseGrowth(*ValuesDef,GrowthIn);
    if (GrowthIn.bAllIn && ValuesDef->MomentumCostP2>0)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_ALL_IN t=%lld src=%s active=%s paid=%s scale_bp=%lld"),Now,*LDLog::Id(Body.Victim.EntityId),
            *Source.DefinitionId.ToString(),*LDLog::P2(PaidP2),Growth.AllInBp);
    }
    if (Growth.bTallyDouble)
    {
        Body.TallyHits=0;
        Press->bAmpUsed=true;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TALLY_DOUBLE t=%lld src=%s active=%s"),Now,*LDLog::Id(Body.Victim.EntityId),
            *Source.DefinitionId.ToString());
    }
    // The damage evaluator's package domain ends at x10 (LDTacticalRules), so a stacked release settles at x10 instead of
    // failing the authority step.
    const int64 CompiledPackageBp=Terms.PackageScaleBp;
    if (LDCombatSourceRules::ApplyReleaseGrowth(Terms,Growth))
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PACKAGE_CLAMP t=%lld src=%s active=%s compiled_bp=%lld all_in_bp=%lld charge_bp=%lld amp_bp=%lld"),Now,
            *LDLog::Id(Body.Victim.EntityId),*Source.DefinitionId.ToString(),CompiledPackageBp,Growth.AllInBp,Growth.ChargeBp,Growth.AmpBp());
    }
    GrantMomentum(Body,-PaidP2,ELDMomentumBook::Spent);
    if (QuickCutBp>0)
    {
        Body.QuickWitUntilMs=0;
        Body.QuickWitBp=0;
        ++Body.StateRevision;
        LedgerCardTriggered(Body,Body.QuickWitCard,Source.DefinitionId);
    }
    if (Terms.bUsesRunUp && !bRecast) { Body.RunUp.Reset(); }
    const int32 EmpowerSerial=bEmpowerAsked ? PayEmpower(Body,Action,bEmpowered,Now) : 0;
    if (bHealthCost)
    {
        Body.Resources.HpP2-=HealthCostP2;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_HEALTH_COST t=%lld src=%s active=%s paid=%s"),Now,*LDLog::Id(Body.Victim.EntityId),
            *Source.DefinitionId.ToString(),*LDLog::P2(HealthCostP2));
    }
    if (CraftHealthP2>0)
    {
        Body.Resources.HpP2-=CraftHealthP2;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_CRAFT_HEALTH_COST t=%lld src=%s active=%s health=%s"),Now,
            *LDLog::Id(Body.Victim.EntityId),*Source.DefinitionId.ToString(),*LDLog::P2(CraftHealthP2));
    }
    if (FreeSkillHealthP2>0)
    {
        Body.Resources.HpP2-=FreeSkillHealthP2;
        UE_LOG(LogLDCombat,Log,TEXT("LD_DAILY_FREESKILL_COST t=%lld src=%s active=%s health=%s"),Now,
            *LDLog::Id(Body.Victim.EntityId),*Source.DefinitionId.ToString(),*LDLog::P2(FreeSkillHealthP2));
    }
    // 回本: the health this release paid stays reclaimable for a while.
    const int64 PaidHealthP2=HealthCostP2+CraftHealthP2+FreeSkillHealthP2;
    NoteHealthPaid(Body,PaidHealthP2,Now);
    // K05: the next skill takes the control bonus (its payload's knockback and control, below); K18: this release joins the
    // recent ones (repeats and recasts do not).
    const int64 ControlAmpBpNow=(Source.Kind==ELDCombatSourceKind::Learned && !Body.ControlAmpCard.IsNone()
        && Body.ControlAmpUntilMs>Now) ? FMath::Max<int64>(Body.ControlAmpBp,0) : 0;
    if (Source.Kind==ELDCombatSourceKind::Learned && !Body.ControlAmpCard.IsNone())
    {
        Body.ControlAmpCard=NAME_None;
        Body.ControlAmpBp=0;
        Body.ControlAmpUntilMs=0;
    }
    // K05: the slow its zones lay and the stun and slow its tape gives (here or where its flight lands, which keeps these
    // terms) last longer as its hits' controls do.
    if (ControlAmpBpNow>0)
    {
        const auto Amp=[ControlAmpBpNow](int64& Ms) { Ms+=Ms/10000*ControlAmpBpNow+Ms%10000*ControlAmpBpNow/10000; };
        for (FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            if (Effect.GetOp()==ELDDemoEffectOp::ZoneSlow) { Amp(Effect.DurationMs); }
            else if (Effect.GetOp()==ELDDemoEffectOp::Tape) { Amp(Effect.SecondaryDurationMs); Amp(Effect.ExtraDurationMs); }
        }
        // Its knockback goes farther (the payload, below), and so does a shove its moves make.
        Amp(Terms.PushScaleBp);
        Terms.PushAddCm+=Terms.PushAddCm*double(ControlAmpBpNow)/10000.;
    }
    if (Source.Kind==ELDCombatSourceKind::Learned && !bRecast)
    {
        Body.RecentCasts.RemoveAll([Now](const TPair<FName,int64>& Row) { return Now-Row.Value>10000; });
        Body.RecentCasts.Emplace(Source.DefinitionId,Now);
        // card_martial_scholar: casting a skill consumes any pending scholar skill bonus.
        Body.ScholarSkillUntilMs=0;
        // The release's element (ReleaseElement, independent of card order): element-card skills feed card_ice_trail and
        // spellblade_echo.
        const ELDCombatElement Elem=LDCombatSourceRules::ReleaseElement(*ValuesDef);
        // card_ice_trail: the dash trail follows the most recent element a skill of this body used; otherwise it defaults to ice.
        if (Elem!=ELDCombatElement::None) { Body.TrailElement=Elem; }
        // card_spellblade_echo: casting a learned skill arms Spellblade charges with this release's element.
        TArray<FLDPassiveEffectRef> Echoes;
        if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::SpellbladeEcho,Echoes,Error)) { return false; }
        if (!Echoes.IsEmpty())
        {
            Body.SpellbladeCharges=Echoes[0].Effect.Count;
            if (!LDMatchLifecycle::AddDurationMs(Now,Echoes[0].Effect.DurationMs,Body.SpellbladeUntilMs,Error)) { return false; }
            Body.SpellbladeElement=Elem;
        }
    }
    ++Body.Resources.Revision;
    // A recast keeps the first release's cooldown.
    if (!bRecast)
    {
        Track->ReadyAtMs=ReadyAt;
        Track->LastDurationMs=DurationMs;
        Track->LastInstallmentMs=InstallmentExtraMs;
        Track->ReuseFloorAtMs=Record->bUnlimitedSkills || MinReuseMs<=0 ? 0 : Now+MinReuseMs;
    }
    const auto& Final=Body.AttributeProjection.Final;
    const FGuid EffectId=FGuid::NewGuid();
    Track->LastEffectId=EffectId;
    // Spec §6.5: the release opens its chain (a free repeat continues the chain of the action that queued it).
    TGuardValue<FGuid> ChainScope(CurrentChain,OpenChain(Body,EffectId,Action.ChainId,Now));
    LastReleaseChain=CurrentChain;
    if (EmpowerSerial>0) { MarkEmpoweredChain(); }
    // The innate dash is no build ability: its hits still belong to the version, but it is not counted as a cast.
    LedgerEffectReleased(Body,EffectId,bInnate ? ELDBlueprintFact::Count : ELDBlueprintFact::AbilityCasts);
    auto CastLedger=MakeShared<FLDCombatCastLedger>();
    CastLedger->ReleaseCards=MoveTemp(ReleaseCards);
    CastLedger->Press=Press;
    CastLedger->PaidMomentumP2=PaidP2;
    // A free auto recast paid no momentum, so its riders refund none (it still steals from the target).
    CastLedger->RefundCapP2=Action.bAutoRecast || bInnate ? 0 : ValuesDef->MomentumCostP2;
    CastLedger->Factors=MoveTemp(ReleaseFactorsNow);
    if (!bInnate && Body.HasRune(ELDFieldPickupKind::Damage, Now))
    {
        CastLedger->RuneSpellAmpBp = Content->Get().Parameters.RuneDamageSpellAmpBp;
    }
    CastLedger->bAutoRecast=Action.bAutoRecast;
    CastLedger->EmpowerSerial=EmpowerSerial;
    // hp_paid_damage: the health this release paid becomes damage on its first native hit, converted once (extra copies
    // add their health cost, not their ratio: the largest copy's ratio counts). Only the paid health up to
    // LDSkillCraft::MaxPaidHealthDamageBp of max health converts.
    if (PaidHealthP2>0 && Source.Kind==ELDCombatSourceKind::Learned)
    {
        TArray<FLDPassiveEffectRef> Paid;
        if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::HpPaidDamage,Source,Paid,Error)) { return false; }
        int64 PaidBp=0;
        for (const FLDPassiveEffectRef& Ref : Paid) { PaidBp=FMath::Max(PaidBp,Ref.Effect.RatioBp); }
        if (PaidBp>0)
        {
            const int64 CountedP2=FMath::Min(PaidHealthP2,
                LDSkillCraft::ShareP2(Body.Resources.MaxHpP2,LDSkillCraft::MaxPaidHealthDamageBp));
            CastLedger->PaidHealthDamageP2=CountedP2/10000*PaidBp+CountedP2%10000*PaidBp/10000;
            CastLedger->PaidHealthCard=Paid[0].Source;
        }
    }
    const FLDCombatBodyRef SelfRef{Body.Victim,Body.Identity};
    CastLedger->Caster=SelfRef;
    CastLedger->Exit=Source;
    // 淫人王 step 2: a contender's damaging Q/W/E release is judged once its flight or landing has had time to strike.
    if (DuelRules().AnyOn() && !bInnate && !Action.bAutoRecast && Action.BarrageShot==0 && Source.Kind==ELDCombatSourceKind::Learned
        && Body.Victim.Kind==ELDVictimKind::Contender && LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Damage))
    {
        // ResolveMs: when its last blow can have landed (the telemetry's judgement). PassMs: when it reaches the rival, from
        // which an E's recovery counts.
        int64 ResolveMs=0, PassMs=0;
        const double GapCm=DuelGapCm(Body,Actor);
        double CastCm=0;
        FString RangeError;
        const double SpeedCm=LDCombatSourceRules::FlightSpeedCmPerSec(TargetDef,*ValuesDef);
        if ((TargetDef.Mode==ELDDemoTargetMode::DirectionProjectile || TargetDef.Mode==ELDDemoTargetMode::Unit) && SpeedCm>0.
            && CastRangeCm(Body,TargetDef,CastCm,RangeError))
        {
            PassMs=LDCombatDuel::PassMs(GapCm,CastCm,SpeedCm);
            ResolveMs=LDCombatDuel::PassMs(-1.,CastCm,SpeedCm);
            // A flight that comes back may strike on its way home.
            if (LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ProjectileReturn)) { ResolveMs*=2; }
        }
        for (const ELDDemoEffectOp Travel : {ELDDemoEffectOp::Leap,ELDDemoEffectOp::Dash})
        {
            if (const FLDDemoEffectDefinition* Move=LDCA::FindEffect(*ValuesDef,Travel)) { PassMs=FMath::Max(PassMs,Move->DurationMs); }
        }
        if (const FLDDemoEffectDefinition* Landing=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::GroundImpact))
        { PassMs=FMath::Max(PassMs,Landing->DelayMs); }
        if (Terms.BarrageShots>1) { PassMs+=Terms.BarrageWindowMs; ResolveMs+=Terms.BarrageWindowMs; }
        ResolveMs=FMath::Max(ResolveMs,PassMs)+150;
        const bool bLaid=LDCombatDuel::Lays(TargetDef.Mode,*ValuesDef);
        const int32 Slot=Action.Entry==ELDCombatEntry::Q ? 0 : Action.Entry==ELDCombatEntry::W ? 1 : Action.Entry==ELDCombatEntry::E ? 2 : INDEX_NONE;
        WatchDuelCast(Body,CastLedger,Action.Entry,Source.DefinitionId,TargetDef.Mode,Now,ResolveMs,
            LDCombatDuel::RecoverMs(DuelRules(),Slot,PassMs,bLaid),bLaid,GapCm);
        StartDuelRecovery(Body,Source,Action.Entry,PassMs,bLaid,Now);
    }
    // A ground or locked release may carry the line its tape or wall lies along (a drag from where it was pressed).
    if (TargetDef.Mode==ELDDemoTargetMode::GroundPoint || TargetDef.Mode==ELDDemoTargetMode::Unit)
    { CastLedger->LineAlong=FVector(Action.Target.Direction).GetSafeNormal2D(); }
    // The re-routing atoms read by the carriers they re-route (and, for the self yields, by the self effects below).
    for (const auto& Effect : ValuesDef->Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
        case ELDDemoEffectOp::ShareYield:
        case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab: case ELDDemoEffectOp::BlinkBack:
            CastLedger->Routes.Add(Effect);
            break;
        default:
            break;
        }
    }
    // A self-yield route snapshots the release's shield, heal and self buff for its baseline and later shares.
    const bool bYieldDeferred=CastLedger->SelfYieldRoute()!=nullptr;
    bool bDealsDamage=false;
    // Cleanses resolve before the release's other self effects.
    bool bTimedBonus=ApplyCleanses(Body,*ValuesDef,Now);
    for (const auto& Effect : ValuesDef->Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage:
            bDealsDamage=true;
            break;
        case ELDDemoEffectOp::Shield:
        {
            const int64 MaxHP=Body.Resources.MaxHpP2;
            const int64 Resist=Final.ResistP2;
            if (Effect.APRatioBp<0 || Final.APP2<0 || (Effect.APRatioBp>0 && Final.APP2>MAX_int64/Effect.APRatioBp)
                || Effect.ADRatioBp<0 || Final.ADP2<0 || (Effect.ADRatioBp>0 && Final.ADP2>MAX_int64/Effect.ADRatioBp)
                || Effect.MaxHPRatioBp<0 || MaxHP<0 || Effect.ResistRatioBp<0 || Resist<0)
            { Error=TEXT("Shield scaling overflowed."); return false; }
            // Base + AP share + AD share + own max-HP share + resist share, through the single shield entry (StackToLatestExpiry).
            int64 Amount=Effect.BaseP2+Effect.APRatioBp*Final.APP2/10000+Effect.ADRatioBp*Final.ADP2/10000
                +MaxHP/10000*Effect.MaxHPRatioBp+MaxHP%10000*Effect.MaxHPRatioBp/10000
                +Resist/10000*Effect.ResistRatioBp+Resist%10000*Effect.ResistRatioBp/10000;
            if (bYieldDeferred)
            {
                CastLedger->YieldShieldP2+=Amount;
                CastLedger->YieldShieldMs=FMath::Max(CastLedger->YieldShieldMs,Effect.DurationMs);
                break;
            }
            if (!GrantShieldTo(Body,Amount,Effect.DurationMs,EffectId,Body.Victim.EntityId,Now,Error,Source)) { return false; }
            // 护身 (Phase 2E): the host's guard_rebound binds to the shield this grant joined.
            if (!bInnate && !BindGuardRebound(Body,Source,EffectId,Error)) { return false; }
            // shield_store: the shield this grant joined holds a copy of the release payload; normal delivery still occurs.
            if (CastLedger->Route(ELDDemoEffectOp::ShieldStore) && Body.ShieldLive(Now) && Body.Shield->EffectId==EffectId)
            {
                StoreInShield(Body,EffectId,CastLedger);
                CastLedger->bStored=true;
            }
            break;
        }
        case ELDDemoEffectOp::DispelSlow:
        case ELDDemoEffectOp::Cleanse:
            // Resolved before this loop.
            break;
        case ELDDemoEffectOp::CraftCost:
            // The self slow a build card binds to its release (after this release's cleanses, so it holds).
            if (!bInnate && !bRecast && Effect.SecondaryRatioBp>0 && Effect.SecondaryDurationMs>0)
            {
                FLDCombatSlow Bound;
                Bound.EffectId=EffectId;
                Bound.SourceEntity=Body.Victim.EntityId;
                Bound.RatioBp=Effect.SecondaryRatioBp;
                if (!LDMatchLifecycle::AddDurationMs(Now,Effect.SecondaryDurationMs,Bound.ExpiresAtMs,Error)) { return false; }
                if (LDTactical::ApplySlow(Body.Slows,Bound,Now)) { ++Body.StateRevision; bTimedBonus=true; }
            }
            // The self vulnerability it binds: hits from other bodies deal more until it ends (ApplyHit).
            if (!bInnate && !bRecast && Effect.MultiplierBp>0 && Effect.ExtraDurationMs>0)
            {
                Body.Branch.ExposedBp=Body.Branch.ExposedUntilMs>Now ? FMath::Max(Body.Branch.ExposedBp,Effect.MultiplierBp) : Effect.MultiplierBp;
                Body.Branch.ExposedUntilMs=FMath::Max(Body.Branch.ExposedUntilMs,Now+Effect.ExtraDurationMs);
                ++Body.StateRevision;
            }
            break;
        case ELDDemoEffectOp::Heal:
        {
            // A build card's heal of the caster at release: base + AP share + own max-HP share, through the single heal entry.
            const int64 MaxHP=Body.Resources.MaxHpP2;
            if (Effect.BaseP2<0 || Effect.APRatioBp<0 || Final.APP2<0 || (Effect.APRatioBp>0 && Final.APP2>MAX_int64/Effect.APRatioBp)
                || Effect.MaxHPRatioBp<0 || MaxHP<0)
            { Error=TEXT("Heal scaling overflowed."); return false; }
            const int64 Amount=Effect.BaseP2+Effect.APRatioBp*Final.APP2/10000
                +MaxHP/10000*Effect.MaxHPRatioBp+MaxHP%10000*Effect.MaxHPRatioBp/10000;
            if (bYieldDeferred) { CastLedger->YieldHealP2+=Amount; break; }
            // 回春 (Phase 2E): RatioBp of it at once; the rest waits DurationMs and is lost to another contender's direct hit
            // (SettleMends, BreakMend).
            int64 First=Amount;
            if (Effect.RatioBp>0 && Effect.DurationMs>0 && !bRecast)
            {
                First=Amount/10000*Effect.RatioBp+Amount%10000*Effect.RatioBp/10000;
                Body.MendRestP2=Amount-First;
                if (!LDMatchLifecycle::AddDurationMs(Now,Effect.DurationMs,Body.MendUntilMs,Error)) { return false; }
                Body.MendSource=Source;
                Body.MendEffectId=EffectId;
                ++Body.StateRevision;
                ShowCardFx(Body,ELDObservedBodyHitFx::CardMend);
            }
            FString HealError;
            HealBody(Body,First,Source,nullptr,EffectId,&HealError);
            if (!HealError.IsEmpty()) { Error=HealError; return false; }
            break;
        }
        case ELDDemoEffectOp::Dash:
        {
            // The innate D dash or a skill's dash. Dash cards that read a contact of this dash (D01 reset, D02 cuts, D06 phase
            // strikes, D07 ram).
            TArray<FLDPassiveEffectRef> Resets, Hastes, Phases, Rams;
            if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::DashContactReset,Source,Resets,Error,true)
                || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::HitHasteOther,Source,Hastes,Error)
                || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::DashPhase,Source,Phases,Error,true)
                || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::DashRam,Source,Rams,Error,true))
            { return false; }
            double Distance=LDCA::ToDouble(bInnate ? Innate.DistanceCm : Effect.DistanceCm);
            // Spec §8.3: a dash from an enemy's ice goes GROUND.IceDisplacementScale as far.
            if (Body.bOnEnemyIce) { Distance*=double(Content->Get().Parameters.Ground.IceDisplacementScaleBp)/10000.; }
            // Auto-empower: an empowered move passes through the bodies it meets; so does a dash whose cards answer meeting a
            // body (穿人而过, 撞着就刷新, 闷头撞到底).
            const bool bEmpowerMove=EmpowerSerial>0 && Action.EmpowerProcessor==ELDEmpowerProcessor::Move;
            // D 丝滑档: the innate D runs its whole planned way however close an enemy stands (its moves pass through bodies;
            // an overlap where it ends is pushed apart), and breaks the locks enemies started on the caster (as 金蝉脱壳 does):
            // their locked skills and basic swings still winding up at it miss.
            if (bInnate)
            {
                Body.LockBrokenAtMs=Body.DashLockBrokenAtMs=Now;
                // 淫人王 step 2 (DUEL.DashGuard): nothing lands on the dasher for its first beat.
                if (const FLDBrawlCombat& Duel=DuelRules(); Duel.bDashGuard && Body.Victim.Kind==ELDVictimKind::Contender)
                {
                    Body.DuelGuardUntilMs=Now+Duel.DashGuardMs;
                    UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_DASH t=%lld body=%s guard_until=%lld"),Now,*LDLog::Id(Body.Victim.EntityId),
                        Body.DuelGuardUntilMs);
                }
                ++Body.StateRevision;
            }
            const bool bClampedZeroStop=Distance<=0.;
            int64 DashDurationMs=bClampedZeroStop ? 1 : Effect.DurationMs;
            if (!bClampedZeroStop)
            {
                const double Seconds=double(DashDurationMs)/1000.;
                // A backward dash card turns the dash against the aim.
                const FVector DashDirection=!bInnate && Effect.bReverse ? -DeliveryAction.Direction : DeliveryAction.Direction;
                if (!Movement->StartDemoDash(DashDirection,Distance,Seconds,Error)) { return false; }
                // D 丝滑档: the dash is over (orders, swings and the next press flow on) once its root motion released into
                // the walk (ApplyDashRootMotion), not after its slow tail.
                if (Movement->IsDashing())
                {
                    DashDurationMs=FMath::Clamp<int64>(FMath::CeilToInt64(Movement->DashSecondsLeft()*1000.-UE_KINDA_SMALL_NUMBER),1,DashDurationMs);
                }
            }
            if (!LDMatchLifecycle::AddDurationMs(Now,DashDurationMs,Body.DashUntilMs,Error)) { return false; }
            Body.DashContact.Reset();
            // B12: a voluntary dash that completes naturally arms DashComplete empowers.
            FLDCombatVoluntaryDash& Voluntary=Body.VoluntaryDash.Emplace();
            Voluntary.EffectId=EffectId;
            Voluntary.Source=Source;
            Voluntary.StartFootCm=ReleaseFoot;
            Voluntary.EndMs=Body.DashUntilMs;
            Voluntary.bClampedStop=bClampedZeroStop;
            // projectile_return (rule B): a skill's dash comes back along itself once it ends.
            if (!bInnate && LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ProjectileReturn)) { Voluntary.ReturnMs=DashDurationMs; }
            // projectile_pierce (rule B): a skill's dash strikes the release's payload on each body it passes (its payload is
            // set once the release builds it, below); 让子弹飞 without it crashes into the first body it meets and stops there.
            const bool bPierceDash=!bInnate && LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ProjectilePierce)!=nullptr;
            TArray<FLDPassiveEffectRef> FlightAmps;
            if (!bInnate && !bPierceDash && !HostedOn(Body.AttributeProjection,ELDDemoEffectOp::ProjectileFlightAmp,Source,FlightAmps,Error))
            { return false; }
            const bool bCrashDash=!FlightAmps.IsEmpty();
            FLDCombatShoveTerms Shove;
            if (!bInnate && !ShoveTermsOf(Body,Source,Shove,Error)) { return false; }
            Shove.PushScaleBp=Terms.PushScaleBp;
            Shove.PushAddCm=Terms.PushAddCm;
            const bool bCards=!Resets.IsEmpty() || !Hastes.IsEmpty() || !Phases.IsEmpty() || !Rams.IsEmpty() || !Shove.Shoves.IsEmpty();
            // 碰碰车: the innate D dash knocks the contenders it runs into (ResolveDashContacts).
            const bool bBumper=bInnate && Mode->HasDaily(ELDDailyModifier::Bumper);
            if (bCards || bEmpowerMove || bPierceDash || bCrashDash || bBumper)
            {
                Body.DashContact=MakeShared<FLDCombatDashContact>();
                Body.DashContact->EffectId=EffectId;
                Body.DashContact->Body=SelfRef;
                Body.DashContact->Source=Source;
                Body.DashContact->StartMs=Now;
                Body.DashContact->EndMs=Body.DashUntilMs;
                Body.DashContact->PaidMomentumP2=PaidP2;
                Body.DashContact->bCanDamage=bPierceDash || bCrashDash;
                Body.DashContact->bCrash=bCrashDash;
                Body.DashContact->bPhase=!Phases.IsEmpty();
                Body.DashContact->bReset=!Resets.IsEmpty();
                Body.DashContact->Direction=DeliveryAction.Direction;
                Body.DashContact->bEmpowered=bEmpowerMove;
                Body.DashContact->TravelCm=bPierceDash || bCrashDash ? Distance : 0.;
                Body.DashContact->Shove=MoveTemp(Shove);
                Body.DashContact->bBumper=bBumper;
            }
            break;
        }
        case ELDDemoEffectOp::EmpowerBasic:
        {
            // The package is fixed at release (spec §10.2).
            FLDCombatEmpower Armed;
            if (!MakeEmpower(Body,Source,Effect,EffectId,Now,Armed,Error)) { return false; }
            const TArray<FLDDemoStatBonus>& ChargeStats=Effect.Stats;
            // #147: several charges and the stats held while charges remain (they end with the last charge or the window).
            if (!ChargeStats.IsEmpty())
            {
                FLDCombatTimedBonus Bonus;
                Bonus.EffectId=EffectId;
                Bonus.SourceDefinition=Source.DefinitionId;
                Bonus.Stats=ChargeStats;
                Bonus.ExpiresAtMs=Armed.ExpiresAtMs;
                LDTactical::ApplyTimedBonus(Body.TimedBonuses,Bonus);
                Armed.bChargeBonus=true;
                bTimedBonus=true;
            }
            // A newer release of the same source replaces its unspent package; other sources' packages stay.
            LDCombatControl::ArmEmpower(Body.Empowers,Armed);
            break;
        }
        case ELDDemoEffectOp::SelfBuff:
        {
            // A build card's timed self buff: a damage cut on hits from other bodies (the strongest held; durations add) and
            // timed stats.
            if (bYieldDeferred) { CastLedger->YieldBuff=Effect; break; }
            if (Effect.RatioBp>0)
            {
                Body.Branch.GuardBp=Body.Branch.GuardUntilMs>Now ? FMath::Max(Body.Branch.GuardBp,Effect.RatioBp) : Effect.RatioBp;
                if (!LDMatchLifecycle::AddDurationMs(FMath::Max(Now,Body.Branch.GuardUntilMs),Effect.DurationMs,Body.Branch.GuardUntilMs,Error))
                { return false; }
                ++Body.StateRevision;
            }
            const FLDDemoStatPackage* Package=SelfBuffPackage(Body,Effect);
            if (Package && Package->ReceiveBp>0)
            {
                const bool bLive=Body.Branch.ReceiveUntilMs>Now;
                Body.Branch.ReceiveBp=bLive ? FMath::Max(Body.Branch.ReceiveBp,Package->ReceiveBp) : Package->ReceiveBp;
                if (!LDMatchLifecycle::AddDurationMs(Now,Effect.DurationMs,Body.Branch.ReceiveUntilMs,Error)) { return false; }
                ++Body.StateRevision;
            }
            if (!Effect.Stats.IsEmpty() || (Package && !Package->Stats.IsEmpty()))
            {
                FLDCombatTimedBonus Bonus;
                Bonus.EffectId=FGuid::NewGuid();
                Bonus.SourceDefinition=Source.DefinitionId;
                Bonus.Stats=Effect.Stats;
                if (Package) { Bonus.Stats.Append(Package->Stats); }
                if (!LDMatchLifecycle::AddDurationMs(Now,Effect.DurationMs,Bonus.ExpiresAtMs,Error)) { return false; }
                LDTactical::ApplyTimedBonus(Body.TimedBonuses,Bonus);
                bTimedBonus=true;
            }
            break;
        }
        case ELDDemoEffectOp::ProjectilePierce:
        case ELDDemoEffectOp::Breach:
        case ELDDemoEffectOp::Burn:
        case ELDDemoEffectOp::Wet:
        case ELDDemoEffectOp::Electrify:
        case ELDDemoEffectOp::Rot:
        case ELDDemoEffectOp::Chill:
        case ELDDemoEffectOp::ChainBounce:
        // A build card's share of the struck body's health rides the hit payload; its swap rides the release's riders.
        case ELDDemoEffectOp::HpDamage:
        case ELDDemoEffectOp::Swap:
            // Carried by the hit payload below.
            break;
        case ELDDemoEffectOp::Bag:
            // N4's bag stands at the target point (StartSkillDelivery).
            break;
        // Hit riders on the cast ledger (ArmBranchRelease).
        case ELDDemoEffectOp::MomentumGain:
        case ELDDemoEffectOp::MomentumSteal:
        case ELDDemoEffectOp::DashBack:
        case ELDDemoEffectOp::ShieldBurstBreak:
            break;
        case ELDDemoEffectOp::Slow:
        case ELDDemoEffectOp::Stun:
        case ELDDemoEffectOp::SelfArea:
        // #112: hit extras ride on the hits below (FillMechanicsTemplate); the zone follows them (ReleaseMechanics).
        case ELDDemoEffectOp::Knockback:
        case ELDDemoEffectOp::Zone:
        case ELDDemoEffectOp::ZoneSlow:
        case ELDDemoEffectOp::ZoneDamage:
        case ELDDemoEffectOp::ZoneBurn:
        case ELDDemoEffectOp::ZoneWet:
        case ELDDemoEffectOp::GroundImpact:
        case ELDDemoEffectOp::ContactTrap:
        // Folded into the flight (DeliverReleasePayload), the bags (PlaceBag) and the zones
        // (ReleaseMechanics).
        case ELDDemoEffectOp::Bleed:
        case ELDDemoEffectOp::AllIn:
        case ELDDemoEffectOp::SlideOn:
        case ELDDemoEffectOp::ImpactMagic: case ELDDemoEffectOp::TallyDouble:
        case ELDDemoEffectOp::PushCrash: case ELDDemoEffectOp::PushTransfer: case ELDDemoEffectOp::PushRebound:
        case ELDDemoEffectOp::Tether: case ELDDemoEffectOp::ProjectileFan:
        case ELDDemoEffectOp::Tape:
        case ELDDemoEffectOp::Demolish: case ELDDemoEffectOp::LowHpAmp: case ELDDemoEffectOp::GroundMark:
        case ELDDemoEffectOp::Charge:
        case ELDDemoEffectOp::Flight:
        case ELDDemoEffectOp::ProjectileReturn:
        case ELDDemoEffectOp::ProjectileCarry:
        case ELDDemoEffectOp::WallBounce:
        case ELDDemoEffectOp::HomeTurf:
        // Re-routing atoms: read by the carriers they re-route (zones, creations, flights, shields, hits, the recast key).
        case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
        case ELDDemoEffectOp::ShareYield:
        case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab: case ELDDemoEffectOp::BlinkBack:
            break;
        case ELDDemoEffectOp::ReflectStance:
            // The caster reflects enemy flights that reach it (AdvanceProjectiles) until the window ends, and breaks the
            // locks held on it.
            Body.ReflectUntilMs=FMath::Max(Body.ReflectUntilMs,Now+Effect.DurationMs);
            Body.LockBrokenAtMs=Now;
            ++Body.StateRevision;
            break;
        case ELDDemoEffectOp::LockBreak:
            // The locks other bodies started on the caster miss at their release; no new lock until the window ends.
            Body.LockBrokenAtMs=Now;
            Body.UnlockableUntilMs=FMath::Max(Body.UnlockableUntilMs,Now+Effect.DurationMs);
            ++Body.StateRevision;
            break;
        case ELDDemoEffectOp::Flop:
            // The next direct hit or forced displacement from another body inside the window is void (TryFlop).
            Body.FlopUntilMs=Now+Effect.DurationMs;
            Body.FlopMomentumP2=Effect.BaseP2;
            Body.FlopStunMs=Effect.SecondaryDurationMs;
            Body.FlopReachCm=LDCA::ToDouble(Effect.DistanceCm);
            ++Body.StateRevision;
            break;
        case ELDDemoEffectOp::EscortBag:
            if (!PlaceEscortBag(Body,Source,Effect,EffectId,Now,Error,DeliveryAction.Direction,
                CastLedger->LineAlong)) { return false; }
            break;
        case ELDDemoEffectOp::Leap:
        {
            // The caster arcs to the landed ground point (its impact lands there, around it), or beside its locked target. Rule B:
            // stat_scale flight_speed shortens the arc, projectile_return arcs back to the start once it lands.
            const TOptional<FVector>& To=LandedPoint.IsSet() ? LandedPoint : LeapBeside;
            if (!To.IsSet()) { break; }
            int64 LeapMs=Effect.DurationMs;
            const double LeapCm=FVector::Dist2D(ReleaseFoot,*To);
            if (Terms.TravelSpeedBonusCmPerSec>0. && LeapCm>1. && LeapMs>0)
            { LeapMs=FMath::Max<int64>(1,FMath::RoundToInt64(LeapCm*1000./(LeapCm*1000./double(LeapMs)+Terms.TravelSpeedBonusCmPerSec))); }
            const int64 ReturnMs=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ProjectileReturn) ? LeapMs : 0;
            FLDCombatShoveTerms Shove;
            if (!ShoveTermsOf(Body,Source,Shove,Error)) { return false; }
            Shove.PushScaleBp=Terms.PushScaleBp;
            Shove.PushAddCm=Terms.PushAddCm;
            if (!StartLeap(Body,Actor,*To,LeapMs,Now,Error,ReturnMs,Source,EffectId,Shove)) { return false; }
            break;
        }
        case ELDDemoEffectOp::ControlGuard:
            // The caster keeps a share of the hard controls it takes in the window (CommitControl).
            Body.GuardKeepBp=Effect.RatioBp;
            Body.GuardFromMs=Now;
            Body.GuardUntilMs=Now+Effect.DurationMs;
            Body.GuardLeft=Effect.Count>0 ? Effect.Count : -1;
            ++Body.StateRevision;
            break;
        case ELDDemoEffectOp::DisplaceResist:
            // Nobody else moves the caster in the window (DisplacementKeepBp); a longer window wins.
            Body.ResistUntilMs=FMath::Max(Body.ResistUntilMs,Now+Effect.DurationMs);
            ++Body.StateRevision;
            break;
        default:
            Error=FString::Printf(TEXT("Active effect opcode %u has no Combat handler."),Effect.Opcode);
            return false;
        }
    }
    if (CastLedger->SelfYieldRoute() && !GrantYieldShare(CastLedger,10000,Now,Error)) { return false; }
    if (!ArmBranchRelease(Body,Source,Terms,CastLedger,Error) || !ArmStanceBurst(Body,Source,Now,Error)) { return false; }
    if (EmpowerSerial>0 && !EmpowerAfterRelease(Body,Action.EmpowerProcessor,Source,EffectId,CastLedger,Now,Error)) { return false; }
    // shield_store: a release stores a copy into the caster's live shield unless that shield already holds one, or grants its
    // configured fallback.
    if (bHostile && !CastLedger->bStored && CastLedger->Route(ELDDemoEffectOp::ShieldStore))
    {
        const FLDDemoEffectDefinition* Store=CastLedger->Route(ELDDemoEffectOp::ShieldStore);
        const bool bTaken=Body.Branch.ShieldBranches.ContainsByPredicate([&Body](const FLDCombatBranchState::FShieldBranch& Row)
        { return Row.PoolSerial==Body.ShieldPoolSerial && Row.Stored; });
        if (Body.ShieldLive(Now) && !bTaken)
        {
            StoreInShield(Body,Body.Shield->EffectId,CastLedger);
        }
        else if (Store && Store->MaxHPRatioBp>0 && Store->DurationMs>0)
        {
            // Phase 4 P4-A: the fallback shield also reads the caster's resistance (shield_store.resist_ratio), as a thick-skin
            // shield does (LDSkillCraft::ShieldStoreFallbackP2).
            const int64 Amount=LDSkillCraft::ShieldStoreFallbackP2(*Store,Body.Resources.MaxHpP2,Final.ResistP2);
            if (!GrantShieldTo(Body,Amount,Store->DurationMs,EffectId,Body.Victim.EntityId,Now,Error,Source)) { return false; }
            StoreInShield(Body,EffectId,CastLedger);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_SHIELD_STORE_FALLBACK t=%lld src=%s amount=%s duration_ms=%lld"),
                Now,*LDLog::Id(Body.Victim.EntityId),*LDLog::P2(Amount),Store->DurationMs);
        }
        else { Error=TEXT("shield_store has no live shield and no fallback shield is configured."); return false; }
    }
    if (bHostile)
    {
        // One hit payload per target, snapshotted at release; a skill's own delivery takes it, or the standard one does.
        FLDCombatHit Template;
        if (!BuildReleasePayload(Body,Source,Terms,ReleaseFoot,EffectId,Action.Token,CastLedger,Template,Error)) { return false; }
        // 连珠炮 (Phase 2E): every shot after the first is a derived copy (no crit, rider, refund, momentum or trigger of its own).
        if (Action.BarrageShot>0) { Template.bDerived=true; Template.bBarrageShot=true; }
        // element_handoff: another skill's hit handed its elements to this release (once, within its window).
        if (Source.Kind==ELDCombatSourceKind::Learned && Body.HandoffElements!=0 && Body.HandoffUntilMs>=Now
            && Body.HandoffFrom!=Source.DefinitionId)
        {
            Template.NativeElements|=Body.HandoffElements & ~LDCombatElements::Bit(ELDCombatElement::Fire);
            if ((Body.HandoffElements & LDCombatElements::Bit(ELDCombatElement::Fire))!=0)
            { Template.BurnStacks=FMath::Max(Template.BurnStacks,FMath::Max(Body.HandoffBurnStacks,1)); }
            LedgerCardTriggered(Body,Body.HandoffCard);
            Body.HandoffElements=0;
            Body.HandoffBurnStacks=0;
            Body.HandoffUntilMs=0;
        }
        // element_handoff on a host whose element lies on the ground (a ground mark, which strikes nobody): the release hands the
        // marks' elements on as its hits would (OnCardHit).
        if (Source.Kind==ELDCombatSourceKind::Learned)
        {
            uint8 Marked=0;
            for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
            {
                const ELDCombatElement Element=Effect.GetOp()==ELDDemoEffectOp::GroundMark ? LDCombatElements::FromDemo(Effect.Element) : ELDCombatElement::None;
                if (Element!=ELDCombatElement::None) { Marked|=LDCombatElements::Bit(Element); }
            }
            TArray<FLDPassiveEffectRef> Hands;
            if (Marked!=0 && !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::ElementHandoff,Source,Hands,Error)) { return false; }
            if (!Hands.IsEmpty())
            {
                int64 WindowMs=0;
                for (const FLDPassiveEffectRef& Ref : Hands) { WindowMs=FMath::Max(WindowMs,Ref.Effect.DurationMs); }
                Body.HandoffElements=Marked;
                Body.HandoffBurnStacks=0;
                Body.HandoffFrom=Source.DefinitionId;
                Body.HandoffCard=Hands[0].Key;
                if (!LDMatchLifecycle::AddDurationMs(Now,WindowMs,Body.HandoffUntilMs,Error)) { return false; }
            }
        }
        // K05: the armed bonus lengthens this release's knockback and every control it carries.
        if (ControlAmpBpNow>0)
        {
            const double Scale=1.+double(ControlAmpBpNow)/10000.;
            const auto Longer=[ControlAmpBpNow](int64 Ms) { return Ms+Ms/10000*ControlAmpBpNow+Ms%10000*ControlAmpBpNow/10000; };
            Template.KnockbackCm*=Scale;
            Template.FlingCm*=Scale;
            Template.StunDurationMs=Longer(Template.StunDurationMs);
            Template.SlowDurationMs=Longer(Template.SlowDurationMs);
            Template.RootDurationMs=Longer(Template.RootDurationMs);
            Template.KnockbackWallStunMs=Longer(Template.KnockbackWallStunMs);
            Template.KnockbackBodyStunMs=Longer(Template.KnockbackBodyStunMs);
        }
        // Rule B: the bags this release leaves slide faster when kicked (stat_scale flight_speed); a leap's hits land as far
        // as it flew (projectile_flight_amp); a piercing skill dash strikes the payload on each body it passes.
        Template.TravelSpeedBonusCmPerSec=Terms.TravelSpeedBonusCmPerSec;
        if (LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::Leap))
        {
            const TOptional<FVector>& Leapt=LandedPoint.IsSet() ? LandedPoint : LeapBeside;
            if (Leapt.IsSet()) { Template.FlightDistanceCm=FVector::Dist2D(ReleaseFoot,*Leapt); }
        }
        if (const FLDDemoEffectDefinition* Pierce=LDCA::FindEffect(*ValuesDef,ELDDemoEffectOp::ProjectilePierce);
            !bInnate && Body.DashContact.IsValid() && Body.DashContact->EffectId==EffectId && Body.DashContact->bCanDamage)
        {
            Body.DashContact->NativeHit=Template;
            Body.DashContact->NativeHitsRemaining=Pierce ? FMath::Max(Pierce->Count,1) : 1;
        }
        // Source inheritance: every carrier the release leaves settles from this payload (QueueDerived).
        {
            FLDCombatHit Inherited=Template;
            Inherited.CastLedger.Reset();
            CastLedger->SourcePayload=MakeShared<const FLDCombatHit>(MoveTemp(Inherited));
        }
        bool bHandled=false;
        if (!StartSkillDelivery(Body,Terms,DeliveryAction,Template,Now,bHandled,Error)) { return false; }
        if (!bHandled && !DeliverReleasePayload(Actor,Body,Terms,DeliveryAction,Template,UnitTarget,TargetFoot,ReleaseFoot,AreaTargets,Now,Error))
        { return false; }
        // Auto-empower (S07, S09): the strike's ground state under the caster or where its line ends.
        if (EmpowerSerial>0 && !EmpowerGround(Body,Terms,Template,ReleaseFoot,Action.Direction,Now,Error)) { return false; }
    }
    // A ground zone sits on the landed ground point, else at the requested point clamped to the authored reach; a locked
    // release leaves it under its target's feet.
    FVector ZonePoint=Action.TargetPoint;
    if (LandedPoint.IsSet()) { ZonePoint=*LandedPoint; }
    else if (TargetDef.Mode==ELDDemoTargetMode::Unit && UnitTarget.Victim.EntityId.IsValid()) { ZonePoint=TargetFoot; }
    else if (TargetDef.Mode==ELDDemoTargetMode::GroundPoint)
    {
        // Clamped from the foot the aim was accepted at, where its preview and its fan opened (a light windup may walk on).
        const FVector AimFoot=Action.AcceptFootCm.IsSet() ? *Action.AcceptFootCm : ReleaseFoot;
        const FVector Offset(ZonePoint.X-AimFoot.X,ZonePoint.Y-AimFoot.Y,0.);
        const double Reach=GroundReachCm;
        ZonePoint=Offset.Size2D()>Reach ? AimFoot+Offset.GetSafeNormal2D()*Reach : FVector(ZonePoint.X,ZonePoint.Y,ReleaseFoot.Z);
        ZonePoint.Z=ReleaseFoot.Z;
    }
    // blink_back: a press of this skill's key while it cools down dashes the caster to what this release left (TryBlinkBack). The
    // row opens before the release's mechanics so each anchor it leaves (a landing, a push) restarts the window from then.
    if (const FLDDemoEffectDefinition* Blink=CastLedger->Route(ELDDemoEffectOp::BlinkBack); Blink && Source.Kind==ELDCombatSourceKind::Learned)
    {
        Body.BlinkBacks.RemoveAll([&Source](const FLDBodyCombatState::FBlinkBack& Row) { return Row.Skill==Source.DefinitionId; });
        Body.BlinkBacks.Add({Source.DefinitionId,EffectId,Now+Blink->DurationMs,Blink->DurationMs,{}});
    }
    const FVector* FanOrigin=TargetDef.Mode==ELDDemoTargetMode::GroundPoint && Action.AcceptFootCm.IsSet() ? &Action.AcceptFootCm.GetValue() : nullptr;
    if (!ReleaseMechanics(Body,Source,Terms,ReleaseFoot,ZonePoint,Action.Direction,EffectId,Action.Token,CastLedger,Error,FanOrigin)) { return false; }
    // Every damage pulse of this release's zone carries its package (its factors ride on the cast ledger).
    for (FLDCombatZone& Zone : Zones)
    {
        if (Zone.EffectId==EffectId && Zone.bDamage) { Zone.PackageScaleBp=Terms.PackageScaleBp; }
    }
    // K06: the repeats of this release.
    if (!ScheduleAutoRecasts(Body,Source,Terms,Action,Press,Now,Error)) { return false; }
    if (bDealsDamage) { MarkEngaged(Body,Now); }
    // #198: an offensive release is a combat action of the build safe window; a self buff, shield or plain dash is not.
    if (LDCombatSourceRules::IsOffensive(*ValuesDef)) { MarkBuildUnsafe(Body.Victim.EntityId,Now); }
    if (bTimedBonus && !RefreshTemporary(Body,&Actor,Now,Error)) { return false; }
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    return true;
}

bool ALDCombatDirector::BuildReleasePayload(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
    const FLDCombatActiveTerms& Terms, const FVector& ReleaseFoot, const FGuid& EffectId, uint64 Token,
    const TSharedPtr<FLDCombatCastLedger>& CastLedger, FLDCombatHit& Out, FString& Error) const
{
    const FLDDemoAbilityValues& Values=Terms.Values;
    const FLDDemoEffectDefinition* DamageEffect=LDCA::FindEffect(Values,ELDDemoEffectOp::Damage);
    const FLDDemoEffectDefinition* SlowEffect=LDCA::FindEffect(Values,ELDDemoEffectOp::Slow);
    const FLDDemoEffectDefinition* StunEffect=LDCA::FindEffect(Values,ELDDemoEffectOp::Stun);
    const FLDDemoEffectDefinition* BreachEffect=LDCA::FindEffect(Values,ELDDemoEffectOp::Breach);
    const FLDDemoEffectDefinition* BurnEffect=LDCA::FindEffect(Values,ELDDemoEffectOp::Burn);
    const FLDDemoEffectDefinition* RotEffect=LDCA::FindEffect(Values,ELDDemoEffectOp::Rot);
    const auto& Final=Body.AttributeProjection.Final;
    FLDCombatHit Template;
    Template.EffectId=EffectId;
    Template.Token=Token;
    Template.SourceBody={Body.Victim,Body.Identity};
    Template.SourceEntity=Body.Victim.EntityId;
    Template.CreditOwner=Body.Victim.EntityId;
    Template.Source=Source;
    Template.HitClass=ELDCombatHitClass::Ability;
    Template.CastLedger=CastLedger;
    Template.bDirectAbilityDamage=DamageEffect!=nullptr;
    // The release's package multiplier of this native damage (a K06 repeat's share).
    Template.PackageScaleBp=Terms.PackageScaleBp;
    const int64 Resist=Final.ResistP2;
    const int64 ResistShareP2=(DamageEffect && DamageEffect->ResistRatioBp>0 && Resist>0)
        ? (Resist/10000*DamageEffect->ResistRatioBp+Resist%10000*DamageEffect->ResistRatioBp/10000) : 0;
    Template.BaseP2=(DamageEffect ? DamageEffect->BaseP2 : 0)+ResistShareP2;
    // Phase 2E: 铁头功 doubles this resistance share; 手感火热 reads the delivery.
    Template.ResistShareP2=ResistShareP2;
    Template.Delivery=uint8(Terms.Target.Mode)+1;
    Template.MonsterMultiplierBp=DamageEffect ? DamageEffect->CostRatioBp : 0;
    Template.ADRatioBp=DamageEffect ? DamageEffect->ADRatioBp : 0;
    Template.APRatioBp=DamageEffect ? DamageEffect->APRatioBp : 0;
    if (const FLDDemoEffectDefinition* Slide=LDCA::FindEffect(Values,ELDDemoEffectOp::SlideOn)) { Template.KnockbackSlideCm=LDCA::ToDouble(Slide->DistanceCm); }
    // The r2 push answers and the rest of the release's riders.
    if (const FLDDemoEffectDefinition* Crash=LDCA::FindEffect(Values,ELDDemoEffectOp::PushCrash))
    {
        Template.KnockbackWallStunMs=FMath::Max(Template.KnockbackWallStunMs,Crash->SecondaryDurationMs);
        Template.KnockbackBodyStunMs=Crash->DurationMs;
        Template.KnockbackImpactP2+=Crash->BaseP2+FMath::Max<int64>(Body.AttributeProjection.Final.ADP2,0)/10000*Crash->ADRatioBp
            +FMath::Max<int64>(Body.AttributeProjection.Final.ADP2,0)%10000*Crash->ADRatioBp/10000;
    }
    if (const FLDDemoEffectDefinition* Magic=LDCA::FindEffect(Values,ELDDemoEffectOp::ImpactMagic))
    {
        const int64 MagicP2=FMath::Max<int64>(Body.AttributeProjection.Final.APP2,0)/10000*Magic->APRatioBp
            +FMath::Max<int64>(Body.AttributeProjection.Final.APP2,0)%10000*Magic->APRatioBp/10000;
        Template.KnockbackImpactP2+=MagicP2;
        Template.ImpactMagicP2=MagicP2;
    }
    Template.KickPushBp=10000+FMath::Max<int64>(Terms.TravelPushDeltaBp,0);
    if (const FLDDemoEffectDefinition* Transfer=LDCA::FindEffect(Values,ELDDemoEffectOp::PushTransfer)) { Template.KnockbackTransferBp=Transfer->RatioBp; }
    if (const FLDDemoEffectDefinition* Rebound=LDCA::FindEffect(Values,ELDDemoEffectOp::PushRebound))
    {
        Template.KnockbackReboundBp=Rebound->RatioBp;
        Template.KnockbackRebounds=Rebound->Count;
    }
    if (const FLDDemoEffectDefinition* Pierce=LDCA::FindEffect(Values,ELDDemoEffectOp::ProjectilePierce))
    {
        Template.KnockbackPierce=Pierce->Count;
        Template.KnockbackPierceBp=Pierce->MultiplierBp;
    }
    if (LDCA::FindEffect(Values,ELDDemoEffectOp::Demolish)) { Template.DemolishBp=10000; }
    if (const FLDDemoEffectDefinition* Tie=LDCA::FindEffect(Values,ELDDemoEffectOp::Tether))
    {
        Template.TetherMs=Tie->DurationMs;
        Template.TetherCount=FMath::Max(Tie->Count,1);
        Template.TetherLengthCm=LDCA::ToDouble(Tie->DistanceCm);
        Template.TetherBreakCm=LDCA::ToDouble(Tie->RadiusCm);
    }
    Template.SkillCritChanceBp=Terms.SkillCritChanceBp;
    if (const FLDDemoEffectDefinition* Bleed=LDCA::FindEffect(Values,ELDDemoEffectOp::Bleed); Bleed && (Bleed->BaseP2>0 || Bleed->ADRatioBp>0))
    {
        Template.BleedBaseP2=Bleed->BaseP2;
        Template.BleedADRatioBp=Bleed->ADRatioBp;
        Template.BleedTicks=Bleed->Count;
        Template.BleedIntervalMs=Bleed->IntervalMs;
    }
    if (const FLDDemoEffectDefinition* DashEf=LDCA::FindEffect(Values,ELDDemoEffectOp::Dash))
    {
        Template.SourceDashDistanceCm=LDCA::ToDouble(DashEf->DistanceCm);
    }
    Template.SourceADP2=Final.ADP2;
    Template.SourceAPP2=Final.APP2;
    Template.MaxHPRatioBp=DamageEffect ? DamageEffect->MaxHPRatioBp : 0;
    if (const FLDDemoEffectDefinition* Share=LDCA::FindEffect(Values,ELDDemoEffectOp::HpDamage))
    {
        Template.TargetMaxHPRatioBp=Share->MaxHPRatioBp;
        Template.TargetHPRatioBp=Share->RatioBp;
        Template.TargetHPCapP2=Share->LimitP2;
    }
    // Damage scales with the max HP above the character's own base and level growth.
    Template.SourceMaxHPP2=BonusMaxHpP2Of(Body);
    Template.SlowBp=SlowEffect ? SlowEffect->RatioBp : 0;
    Template.SlowDurationMs=SlowEffect ? SlowEffect->DurationMs : 0;
    Template.StunDurationMs=StunEffect ? StunEffect->DurationMs : 0;
    Template.RootDurationMs=Terms.EmpowerShape.RootMs;
    // #147 keyword payload: shared breach and burn stacks (the burn snapshotted now).
    Template.BreachStacks=BreachEffect ? BreachEffect->Count : 0;
    Template.BurnStacks=BurnEffect ? BurnEffect->Count : 0;
    // Elements of every hit of this release, with the caster's snapshot now (a rot's own cut and duration).
    for (const TPair<ELDDemoEffectOp,ELDCombatElement>& Row : {TPair<ELDDemoEffectOp,ELDCombatElement>(ELDDemoEffectOp::Wet,ELDCombatElement::Water),
        {ELDDemoEffectOp::Electrify,ELDCombatElement::Shock}, {ELDDemoEffectOp::Chill,ELDCombatElement::Chill},
        {ELDDemoEffectOp::Rot,ELDCombatElement::Rot}})
    {
        if (LDCA::FindEffect(Values,Row.Key)) { Template.NativeElements|=LDCombatElements::Bit(Row.Value); }
    }
    if (!StampElementSnapshot(Body,Template,Error)) { return false; }
    // A contender's learned skill: its elements read this release's damage row (before package, conditional multipliers and
    // resistance; the base already holds level growth and the card stat terms).
    if (Body.Victim.Kind==ELDVictimKind::Contender && DamageEffect)
    {
        const auto Term=[](int64 ValueP2, int64 RatioBp)
        { return ValueP2<=0 || RatioBp<=0 ? int64(0) : ValueP2/10000*RatioBp+ValueP2%10000*RatioBp/10000; };
        Template.ElementRowP2=FMath::Max<int64>(Template.BaseP2,0)+Term(Template.SourceADP2,Template.ADRatioBp)
            +Term(Template.SourceAPP2,Template.APRatioBp)+Term(Template.SourceMaxHPP2,Template.MaxHPRatioBp);
    }
    Template.RotCutBp=RotEffect ? RotEffect->RatioBp : 0;
    Template.RotMs=RotEffect ? RotEffect->DurationMs : 0;
    // Abilities trigger no on-hit effects.
    if (!SnapshotOnHit(Body,0,Template,Error)) { return false; }
    FillMechanicsTemplate(Values,ReleaseFoot,Template);
    // The push of this exit: its wall stun rides on it.
    if (Template.KnockbackCm>0) { Template.KnockbackSource=Source; Template.DuelPushBaseCm=Terms.DuelPushBaseCm; }
    Template.bDuelHeavy=Terms.bHeavyCommit;
    // The knockback's own wall stun and impact join what push_crash and impact_magic already set above (never replace them).
    if (const FLDDemoEffectDefinition* Push=LDCA::FindEffect(Values,ELDDemoEffectOp::Knockback))
    {
        Template.KnockbackWallStunMs=FMath::Max(Template.KnockbackWallStunMs,Push->ExtraDurationMs);
        Template.KnockbackImpactP2+=Push->BaseP2;
    }
    // Rule 1: a body this release knocks flies as its flights do; projectile_return pulls it (and an own bag it slides) back
    // to the release point once its push ends. Kept without a push of its own: a carrying flight (Carry) adds its push at contact.
    Template.bKnockbackReturn=LDCA::FindEffect(Values,ELDDemoEffectOp::ProjectileReturn)!=nullptr;
    if (Template.bKnockbackReturn) { Template.KnockbackReturnCm=ReleaseFoot; }
    if (Template.KnockbackCm>0 && Terms.PullTerms.IsSet())
    {
        // M20: toward the caster's current foot (the release foot if the caster is gone), clamped short of it. A build card's
        // centre pull keeps its anchor: the ground impact, creation or self area that lands it sets that anchor to its centre.
        Template.bKnockbackPull=true;
        Template.bKnockbackFromAnchor=Terms.PullTerms->bCenterOnly;
        Template.KnockbackStopCm=LDCA::ToDouble(Terms.PullTerms->RadiusCm);
        // Slingshot: the skill's own push does not lengthen the pull; the body is pulled by the pull card's distance, then
        // flung by the rest of the push (FLDCombatHit::FlingCm).
        const double PullCm=LDCA::ToDouble(Terms.PullTerms->DistanceCm);
        if (PullCm>0 && Template.KnockbackCm-PullCm>10.)
        {
            Template.FlingCm=Template.KnockbackCm-PullCm;
            Template.KnockbackCm=PullCm;
        }
    }
    Out=MoveTemp(Template);
    return true;
}

bool ALDCombatDirector::DeliverReleasePayload(const ALDCharacter& Actor, const FLDBodyCombatState& Body,
    const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action, const FLDCombatHit& Template, const FLDCombatBodyRef& UnitTarget,
    const FVector& TargetFoot, const FVector& ReleaseFoot, const TArray<FLDCombatBodyRef>& AreaTargets, int64 NowMs, FString& Error)
{
    const FLDDemoTargetDefinition& TargetDef=Terms.Target;
    const auto Deliver=[this,&Template](const FLDCombatBodyRef& Target)
    {
        FLDCombatHit Hit=Template;
        Hit.HitId=FGuid::NewGuid();
        Hit.Target=Target;
        PendingHits.Add(Hit);
    };
    if (TargetDef.Mode==ELDDemoTargetMode::DirectionProjectile)
    {
        FLDCombatProjectile Projectile;
        Projectile.bSkillProjectile=Body.Victim.Kind==ELDVictimKind::Contender;
        Projectile.EffectId=Template.EffectId;
        Projectile.FlightId=FGuid::NewGuid();
        Projectile.Token=Template.Token;
        Projectile.SourceBody=Template.SourceBody;
        Projectile.SourceEntity=Template.SourceEntity;
        Projectile.CreditOwner=Template.CreditOwner;
        Projectile.Source=Template.Source;
        Projectile.BaseP2=Template.BaseP2;
        Projectile.ADRatioBp=Template.ADRatioBp;
        Projectile.APRatioBp=Template.APRatioBp;
        Projectile.SourceADP2=Template.SourceADP2;
        Projectile.SourceAPP2=Template.SourceAPP2;
        Projectile.MaxHPRatioBp=Template.MaxHPRatioBp;
        Projectile.SourceMaxHPP2=Template.SourceMaxHPP2;
        Projectile.OriginCm=FootOf(Actor);
        Projectile.Direction=Action.Direction;
        Projectile.SpeedCmPerSec=LDCombatSourceRules::FlightSpeedCmPerSec(TargetDef,Terms.Values);
        if (!CastRangeCm(Body,TargetDef,Projectile.RangeCm,Error)) { return false; }
        Projectile.RangeCm=LDCombatSourceRules::FlightRangeCm(TargetDef.Mode,Terms.Values,Projectile.RangeCm);
        Projectile.RadiusCm=ReleaseGeometryOf(Body,Terms).FlightHalfWidthCm;
        Projectile.AdvancedThroughMs=NowMs;
        Projectile.SlowBp=Template.SlowBp;
        Projectile.SlowDurationMs=Template.SlowDurationMs;
        // Auto-empower: the flight goes through every body on its way at its full package.
        if (Terms.EmpowerShape.PierceCount>0)
        {
            Projectile.PierceRemaining=Terms.EmpowerShape.PierceCount;
            Projectile.PierceScaleBp=Terms.EmpowerShape.PierceScaleBp;
        }
        // A build card's pierce: the flight goes on through Count more bodies at MultiplierBp of its package.
        if (const FLDDemoEffectDefinition* Pierce=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ProjectilePierce))
        {
            Projectile.PierceRemaining=FMath::Max(Projectile.PierceRemaining,Pierce->Count);
            if (Projectile.PierceScaleBp<=0) { Projectile.PierceScaleBp=Pierce->MultiplierBp; }
        }
        // A build card's flight shape (speed, radius, reach factors), its return and its wall bounces.
        if (const FLDDemoEffectDefinition* Shape=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::Flight))
        {
            Projectile.RadiusCm*=double(Shape->RatioBp)/10000.;
        }
        Projectile.bReturn=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ProjectileReturn)!=nullptr;
        Projectile.PierceAtLaunch=Projectile.PierceRemaining;
        Projectile.bCarry=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ProjectileCarry)!=nullptr;
        if (const FLDDemoEffectDefinition* Walls=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::WallBounce)) { Projectile.WallBounces=Walls->Count; }
        Projectile.Payload=Template;
        // 势大力沉: the contacts take the kinetic flight damage, the first one the push; the look follows the whole speed.
        Projectile.Payload.KineticDamageBp=Terms.KineticDamageBp;
        Projectile.KineticPushBp=Terms.KineticPushBp;
        if (const FLDDemoContentSnapshot* Content=Catalog(); Content && Terms.BlankFlightCmPerSec>0.)
        {
            Projectile.Payload.FlightTier=uint8(LDSkillCraft::FlightTierOf(Content->Get().Parameters.Flight,Projectile.SpeedCmPerSec,
                Terms.BlankFlightCmPerSec));
        }
        // A crafted flight leaves its zone, bag or trap where it stops, and bounces from its first struck body.
        if (LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::Zone) || LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::Bag)
            || LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ContactTrap))
        { Projectile.Landing=MakeShared<FLDCombatActiveTerms>(Terms); }
        if (const FLDDemoEffectDefinition* Bounce=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ChainBounce)) { Projectile.Bounce=*Bounce; }
        // projectile_fan: Count flights spread evenly over the fan's angle, each with the whole payload (one release ledger).
        const FLDDemoEffectDefinition* Fan=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ProjectileFan);
        const int32 Flights=Fan ? FMath::Max(Fan->Count,1) : 1;
        const double SpreadDeg=Fan ? LDCA::ToDouble(Fan->AngleDegrees) : 0.;
        for (int32 Shot=0; Shot<Flights; ++Shot)
        {
            FLDCombatProjectile Copy=Projectile;
            if (Flights>1)
            {
                Copy.FlightId=FGuid::NewGuid();
                const double Yaw=-SpreadDeg*.5+SpreadDeg*double(Shot)/double(Flights-1);
                Copy.Direction=Projectile.Direction.RotateAngleAxis(Yaw,FVector::UpVector).GetSafeNormal2D();
            }
#if WITH_DEV_AUTOMATION_TESTS
            if (FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
            {
                UE_LOG(LogLDCombat, Log, TEXT("LD_FAN_LAUNCH t=%lld flight=%s owner=%s origin=%s dir=%s speed=%.2f range=%.2f frame=%llu"),
                    NowMs, *Copy.FlightId.ToString(), *Copy.SourceEntity.ToString(), *Copy.OriginCm.ToString(), *Copy.Direction.ToString(), Copy.SpeedCmPerSec, Copy.RangeCm, GFrameCounter);
            }
#endif
            Projectiles.Add(MoveTemp(Copy));
        }
        if (Projectile.bSkillProjectile)
        {
            const ILDLifeAuthority* Mode=Authority();
            if (ALDVisionDirector* Vision=Mode ? Mode->GetVisionAuthority() : nullptr)
            { Vision->RequestSkillFlightSample(NowMs); }
        }
    }
    else if (TargetDef.Mode==ELDDemoTargetMode::Unit)
    {
        if (Action.Target.Kind==ELDCombatTargetKind::Prop)
        {
            if (auto* Prop=Action.Breakable.Get(); Prop && LDPropHits::CanDamage(Template))
            { Prop->AcceptDamage(Template.EffectId, Template.DemolishBp>0, Template.CreditOwner); }
            return true;
        }
        // A centre pull gathers on the locked target's feet (its zone stands there too); a push keeps the release foot, so it
        // drives the target along the caster-to-target line at the hit, not the caster's facing then (nor a dead caster's).
        FLDCombatHit Locked=Template;
        if (Locked.bKnockbackFromAnchor && Locked.bKnockbackPull) { Locked.KnockbackAnchorCm=TargetFoot; }
        Locked.HitId=FGuid::NewGuid();
        Locked.Target=UnitTarget;
        PendingHits.Add(Locked);
        // A build card's bounce: from the struck body to the nearest others.
        const FLDDemoEffectDefinition* ChainEffect=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ChainBounce);
        if (ChainEffect && !StartChain(Locked,UnitTarget,TargetFoot,*ChainEffect,NowMs,Error)) { return false; }
        // A build card's pierce (rule D): the locked hit goes on through its target as a seen flight (its slot's directional flight
        // gives its speed and width), from the target along the caster's line for this skill's own cast range, through Count more
        // bodies at MultiplierBp of its package.
        if (const FLDDemoEffectDefinition* Pierce=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::ProjectilePierce))
        {
            const FLDDemoContentSnapshot* Content=Catalog();
            const FLDDemoAbilityDefinition* LockedRow=Content ? Content->Get().FindAbility(Template.Source.DefinitionId.ToString()) : nullptr;
            const int32 Slot=LockedRow ? LDProgression::CraftedSlot(*LockedRow) : INDEX_NONE;
            const FName FlightRow=Slot!=INDEX_NONE ? LDProgression::CraftedRow(Content->Get(),uint8(Slot),ELDDemoTargetMode::DirectionProjectile) : NAME_None;
            const FLDDemoAbilityDefinition* Flight=FlightRow.IsNone() ? nullptr : Content->Get().FindAbility(FlightRow.ToString());
            if (!Flight) { Error=TEXT("A locked pierce found no directional flight of its slot."); return false; }
            const FVector Through=FVector(TargetFoot.X-ReleaseFoot.X,TargetFoot.Y-ReleaseFoot.Y,0.).GetSafeNormal2D();
            double Left=0.;
            if (!CastRangeCm(Body,TargetDef,Left,Error)) { return false; }
            if (!Through.IsNearlyZero() && Left>1.)
            {
                FLDCombatProjectile On;
                On.EffectId=Template.EffectId;
                On.FlightId=FGuid::NewGuid();
                On.Token=Template.Token;
                On.SourceBody=Template.SourceBody;
                On.SourceEntity=Template.SourceEntity;
                On.CreditOwner=Template.CreditOwner;
                On.Source=Template.Source;
                On.BaseP2=Template.BaseP2;
                On.ADRatioBp=Template.ADRatioBp;
                On.APRatioBp=Template.APRatioBp;
                On.SourceADP2=Template.SourceADP2;
                On.SourceAPP2=Template.SourceAPP2;
                On.MaxHPRatioBp=Template.MaxHPRatioBp;
                On.SourceMaxHPP2=Template.SourceMaxHPP2;
                On.OriginCm=TargetFoot;
                On.Direction=Through;
                LDCombatSourceRules::PierceFlightShape(Flight->Target,Terms,On.SpeedCmPerSec,On.RadiusCm);
                On.RangeCm=Left;
                On.AdvancedThroughMs=NowMs;
                On.SlowBp=Template.SlowBp;
                On.SlowDurationMs=Template.SlowDurationMs;
                On.Payload=Template;
                // The target is already struck: every body past it is a pierced one.
                On.Struck.Add(UnitTarget.Victim.EntityId);
                On.PierceRemaining=FMath::Max(Pierce->Count-1,0);
                On.PierceScaleBp=Pierce->MultiplierBp;
                Projectiles.Add(MoveTemp(On));
            }
        }
    }
    else
    {
        const FLDDemoEffectDefinition* Around=LDCA::FindEffect(Terms.Values,ELDDemoEffectOp::SelfArea);
        // The same circle the release collected its targets in.
        const double AroundRadius=Around ? ReleaseGeometryOf(Body,Terms).SelfAreaCm : 0.;
        // 手感火热 (Phase 2E) reads where each body stood in the circle.
        for (const FLDCombatBodyRef& Target : AreaTargets)
        {
            FLDCombatHit Hit=Template;
            Hit.HitId=FGuid::NewGuid();
            Hit.Target=Target;
            Hit.AreaCentreCm=ReleaseFoot;
            Hit.AreaRadiusCm=AroundRadius;
            PendingHits.Add(MoveTemp(Hit));
        }
        if (Around && !HitBagsInCircle(ReleaseFoot, AroundRadius, Template, NowMs, Error)) { return false; }
        if (Around) { LDPropHits::Circle(*GetWorld(), ReleaseFoot, AroundRadius, Template); }
    }
    return true;
}

bool ALDCombatDirector::ApplyCleanses(FLDBodyCombatState& Body, const FLDDemoAbilityValues& Values, int64 NowMs)
{
    const auto PriorRevision=Body.StateRevision;
    bool bSlowsChanged=false, bCleansed=false;
    for (const auto& Effect : Values.Effects)
    {
        if (Effect.GetOp()==ELDDemoEffectOp::DispelSlow && LDTactical::DispelSlows(Body.Slows,NowMs)>0)
        {
            ++Body.StateRevision;
            bSlowsChanged=true;
            bCleansed=true;
        }
        else if (Effect.GetOp()==ELDDemoEffectOp::Cleanse)
        {
            // A build card's cleanse, inside the approved control set: freezes (roots), slows, attack slows and the damage over
            // time on the caster (burn layers, a rot mark, build card bleeds).
            // Cleanup may also discard already-expired records. Only a still-effective debuff counts for presentation.
            bCleansed |= LDTactical::HasActiveRoot(Body.Roots,NowMs) || LDCombatKeywords::BurnActive(Body.Burn,NowMs)
                || Body.StaggerBleeds.ContainsByPredicate([](const FLDBodyCombatState::FStaggerBleed& Bleed)
                    { return Bleed.TicksLeft>0 && Bleed.RemainingP2>0; })
                || (Body.ElementMark.Kind==ELDCombatElement::Rot && Body.ElementMark.ExpiresAtMs>NowMs);
            int32 Held=LDTactical::DispelRoots(Body.Roots)+Body.Burn.Layers.Num()+Body.StaggerBleeds.Num();
            LDDamageRecap::EndControls(Body.ControlLog,uint8(ELDControlKind::Root),NowMs);
            Body.StaggerBleeds.Reset();
            Body.Burn.Layers.Reset();
            if (Body.ElementMark.Kind==ELDCombatElement::Rot) { Body.ElementMark=FLDCombatElementMark(); ++Held; }
            const int32 Slowed=LDTactical::DispelSlows(Body.Slows,NowMs)+LDTactical::DispelSlows(Body.AttackSlows,NowMs);
            if (Held+Slowed>0) { ++Body.StateRevision; }
            bSlowsChanged |= Slowed>0;
            bCleansed |= Slowed>0;
        }
    }
    if (bCleansed && !Body.bPendingDeath) { Body.Cues.LastCleanseAtMs=NowMs; }
    if (Body.StateRevision!=PriorRevision) { MarkViewChanged(Body.Victim.EntityId); }
    return bSlowsChanged;
}

bool ALDCombatDirector::ReadCombatBody(const FLDCombatBodyRef& Ref, FLDCombatBodyRead& Out) const
{
    Out={};
    const auto* Mode=Core();
    ALDCharacter* Actor=nullptr;
    const auto* Body=FindBody(Ref,&Actor);
    if (!Mode || !Body || !Actor) { return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    Out.Body=Ref;
    Out.bPendingDeath=Body->bPendingDeath;
    Out.HPP2=Body->Resources.HpP2;
    Out.MaxHPP2=Body->Resources.MaxHpP2;
    Out.MomentumP2=Body->Resources.MomentumP2;
    Out.MaxMomentumP2=Catalog() ? Catalog()->Get().Parameters.Momentum.MaxP2 : 0;
    Out.ShieldP2=Body->Resources.ShieldP2;
    Out.ResourceRevision=Body->Resources.Revision;
    Out.StateRevision=Body->StateRevision;
    Out.RootedUntilMs=LDTactical::ActiveRootUntilMs(Body->Roots,Now);
    Out.bActionInProgress=Body->Action.IsSet();
    Out.ActionEntry=Body->Action.IsSet() ? Body->Action->Entry : ELDCombatEntry::None;
    Out.ActionReleaseAtMs=Body->Action.IsSet() ? Body->Action->ReleaseAtMs : 0;
    const auto* Record=FindRecord(Ref.Victim.EntityId);
    Out.NextAttackAtMs=Ref.Victim.Kind==ELDVictimKind::Contender ? (Record ? Record->NextAttackAtMs : 0) : Body->MonsterNextAttackAtMs;
    Out.AttackRangeCm=LDCA::ToDouble(Body->AttributeProjection.Final.AttackRangeCm);
    Out.bAttackAllowed=!Body->bPendingDeath && !IsActionBlocked(*Body,ELDCombatControlAction::Basic);
    Out.bMovementAllowed=!Body->bPendingDeath && Now>=Body->MonsterRecoverUntilMs && !IsActionBlocked(*Body,ELDCombatControlAction::Move);
    Out.bBasicAttackReady=Out.bAttackAllowed && !Out.bActionInProgress && Now>=Out.NextAttackAtMs
        && (Ref.Victim.Kind!=ELDVictimKind::Contender || Mode->ModeActionsOpen(Ref.Victim.EntityId));
    return true;
}

bool ALDCombatDirector::IsMoveBlocked(const ALDCharacter& Actor) const
{
    const auto* Body=Bodies.Find(const_cast<ALDCharacter*>(&Actor));
    return Body && IsActionBlocked(*Body,ELDCombatControlAction::Move);
}

bool ALDCombatDirector::HoldsCastFacing(const ALDCharacter& Actor) const
{
    const auto* Body=Bodies.Find(const_cast<ALDCharacter*>(&Actor));
    return Body && Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Ability;
}

bool ALDCombatDirector::HoldsGround(const ALDCharacter& Actor) const
{
    const auto* Body=Bodies.Find(const_cast<ALDCharacter*>(&Actor));
    if (!Body) { return false; }
    // Product decision 2026-12 (cast smoothness): a basic swing and a heavy move's windup pin their caster; a light skill
    // release winds up on the move like any walk (its facing still held, HoldsCastFacing).
    const bool bPinned=Body->Action.IsSet()
        && (Body->Action->Kind!=ELDCombatActionKind::Ability || Body->Action->bPinsGround || Body->Action->bCommitWindup);
    return bPinned || IsActionBlocked(*Body,ELDCombatControlAction::Move);
}

double ALDCombatDirector::BodySeparationCapCmPerSec() const
{
    const auto* Content=Catalog();
    if (!Content) { return 0.; }
    const auto& P=Content->Get().Parameters;
    const FLDDemoRational& Base=P.MoveSpeedCmPerSec.Base;
    const double Speed=Base.Denominator>0 ? double(Base.Numerator)/double(Base.Denominator) : 0.;
    return FMath::Max(0.,Speed)*double(FMath::Clamp<int64>(P.BodySeparationSpeedBp,0,10000))/10000.;
}

bool ALDCombatDirector::IsActionBlocked(const FLDBodyCombatState& Body, ELDCombatControlAction Action) const
{
    const auto* Mode=Core();
    return Mode && IsActionBlockedAt(Body,Action,Mode->GetAuthorityNowMs());
}

bool ALDCombatDirector::IsActionBlockedAt(const FLDBodyCombatState& Body, ELDCombatControlAction Action, int64 AtMs) const
{
    // 淫人王 step 2: a release's or a parry's recovery leaves no basic, skill or dash until it ends (walking stays free), a
    // stagger holds the walk alone.
    if (AtMs<FMath::Max(Body.DuelActLockUntilMs,Body.DuelRecoverUntilMs) && (Action==ELDCombatControlAction::Basic
        || Action==ELDCombatControlAction::Cast || Action==ELDCombatControlAction::Skill)) { return true; }
    if (AtMs<Body.DuelStaggerUntilMs && Action==ELDCombatControlAction::Move) { return true; }
    return IsControlledAt(Body,Action,AtMs);
}

bool ALDCombatDirector::IsControlledAt(const FLDBodyCombatState& Body, ELDCombatControlAction Action, int64 AtMs) const
{
    const auto* Mode=Core();
    const auto* Content=Catalog();
    if (!Mode || !Content) { return false; }
    const int64 Now=AtMs;
    // A knockback blocks every voluntary action while its displacement lasts (#112 R4).
    return LDCombatControl::Blocks(Body.Roots,Body.Disarms,Body.Stuns,Now,Content->Get().Policies,Action,&Body.Silences)
        || LDControl::TauntBlocks(Body.Taunt,Now,Action)
        || Body.Knockbacks.ContainsByPredicate([Now](const FLDCombatRoot& Row) { return Row.ExpiresAtMs>Now; });
}

float ALDCombatDirector::MoveAccelScaleOf(const FLDBodyCombatState& Body) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || !Body.bOnEnemyIce) { return 1.f; }
    if (Body.bIceDay) { return float(double(Content->Get().Parameters.Daily.IceAccelScaleBp)/10000.); }
    return float(double(Content->Get().Parameters.Ground.IceAccelScaleBp)/10000.);
}

float ALDCombatDirector::MoveBrakeScaleOf(const FLDBodyCombatState& Body) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || !Body.bOnEnemyIce) { return 1.f; }
    if (Body.bIceDay) { return float(double(Content->Get().Parameters.Daily.IceBrakeScaleBp)/10000.); }
    return float(double(Content->Get().Parameters.Ground.IceAccelScaleBp)/10000.);
}

float ALDCombatDirector::MoveFrictionScaleOf(const FLDBodyCombatState& Body) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || !Body.bOnEnemyIce || !Body.bIceDay) { return 1.f; }
    return float(double(Content->Get().Parameters.Daily.IceBrakeScaleBp)/10000.);
}

void ALDCombatDirector::ReadMoveInertia(const ALDCharacter& Actor, float& OutBrake, float& OutFriction) const
{
    const auto* Body=Bodies.Find(const_cast<ALDCharacter*>(&Actor));
    const bool bLive=Body && !Body->bPendingDeath;
    OutBrake=bLive ? MoveBrakeScaleOf(*Body) : 1.f;
    OutFriction=bLive ? MoveFrictionScaleOf(*Body) : 1.f;
}

float ALDCombatDirector::ReadMoveAccelScale(const ALDCharacter& Actor) const
{
    const auto* Body=Bodies.Find(const_cast<ALDCharacter*>(&Actor));
    return Body && !Body->bPendingDeath ? MoveAccelScaleOf(*Body) : 1.f;
}

bool ALDCombatDirector::ReadMoveSpeed(const ALDCharacter& Actor, float& OutCmPerSec) const
{
    OutCmPerSec=0;
    const auto* Body=Bodies.Find(const_cast<ALDCharacter*>(&Actor));
    if (!Body || Body->bPendingDeath) { return false; }
    const auto* Mode=Core();
    double Speed=0;
    if (!Mode || !EffectiveMoveSpeed(*Body,Speed) || !FMath::IsFinite(Speed) || Speed<=0 || Speed>MAX_flt)
    { return false; }
    OutCmPerSec=float(Speed);
    return true;
}

bool ALDCombatDirector::ReadDirectRequestCursor(const FGuid& Entity,uint64& Through,FString& Error) const
{
    const FLDCombatEntityRecord* Record=Records.Find(Entity);
    if(!Record){Error=TEXT("Reconnect direct cursor has no current combat record.");return false;}
    Through=FMath::Max(Record->DirectHighWater,Record->CancelledThrough);
    if(Through==MAX_uint64){Error=TEXT("Reconnect direct cursor exhausted its sequence.");return false;}
    Error.Reset();return true;
}
