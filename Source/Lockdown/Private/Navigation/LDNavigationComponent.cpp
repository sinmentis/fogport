#include "Navigation/LDNavigationComponent.h"
#include "World/LDBreakableProp.h"
#include "Character/LDBrawlStage.h"
#include "Framework/LDRuleset.h"
#include "UI/LDBroadcastStyle.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatPreInput.h"
#include "UI/LDCursor.h"
#include "UI/LDTerms.h"
#include "Navigation/LDOrderRules.h"
#include "Navigation/LDPathSteering.h"
#include "Navigation/LDPointerFeedback.h"
#include "Audio/LDAudioFeel.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameState.h"
#include "Framework/LDDemoEntry.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDHitVfx.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Development/LDDemoContentCatalog.h"
#include "Components/CapsuleComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Region/LDMapRegistry.h"
#include "Region/LDMapGeometry.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/LDUIRoot.h"
#include "UI/LDControlSettings.h"
#include "Character/LDCameraSettings.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDMinimap.h"
#include "Vision/LDWorldViewRelay.h"
#include "Combat/LDCombatBagBlocker.h"
#include "EngineUtils.h"

namespace LDNavigationDetail
{
    const TCHAR* FailureText(ELDOrderFailure Failure)
    {
        switch (Failure)
        {
        case ELDOrderFailure::None: return TEXT("");
        case ELDOrderFailure::InvalidRequest: return TEXT("订单无效");
        case ELDOrderFailure::NotOwner: return TEXT("不是你当前的角色");
        case ELDOrderFailure::StaleMatch:
        case ELDOrderFailure::StaleLife:
        case ELDOrderFailure::StaleOrder: return TEXT("订单已失效");
        case ELDOrderFailure::RequestConflict: return TEXT("订单编号冲突");
        case ELDOrderFailure::SequenceExhausted: return TEXT("订单编号已用尽");
        case ELDOrderFailure::InvalidGround:
        case ELDOrderFailure::NoCompletePath: return TEXT("无法到达该位置");
        case ELDOrderFailure::PathBlocked: return TEXT("路线受阻");
        case ELDOrderFailure::TargetUnavailable: return TEXT("目标不可见");
        case ELDOrderFailure::TargetDied: { static const FString Text=FString(TEXT("目标已经"))+LDTerms::Dead; return *Text; }
        case ELDOrderFailure::Dead: { static const FString Text=FString(TEXT("你已经"))+LDTerms::Dead; return *Text; }
        case ELDOrderFailure::MatchEnded: return TEXT("本局已结束");
        case ELDOrderFailure::Superseded: return TEXT("已被新订单替换");
        case ELDOrderFailure::Stopped: return TEXT("已停止");
        case ELDOrderFailure::Expired: return TEXT("订单已过期");
        case ELDOrderFailure::Taunted: { static const FString Text=FString(LDTerms::Taunt)+TEXT("：只能")+LDTerms::BasicAttack+TEXT("嘲讽你的人"); return *Text; }
        case ELDOrderFailure::KnockedBack: return TEXT("被击退，指令中断");
        case ELDOrderFailure::QueueFull: return TEXT("指令队列已满");
        case ELDOrderFailure::CastRefused: return TEXT("技能无法施放");
        case ELDOrderFailure::NotStarted: return LDTerms::NotStartedYet;
        default: return TEXT("订单失败");
        }
    }

    const TCHAR* QueuedText() { return TEXT("已加入指令队列"); }

    const TCHAR* PendingText(ELDSpatialOrderKind Kind)
    {
        switch (Kind)
        {
        case ELDSpatialOrderKind::AttackUnit: return TEXT("攻击请求已发送");
        case ELDSpatialOrderKind::AttackProp: return TEXT("攻击场景道具");
        case ELDSpatialOrderKind::KickBag: return TEXT("踢书包");
        case ELDSpatialOrderKind::AttackMove: return TEXT("攻击移动已发送");
        case ELDSpatialOrderKind::CastUnit:
        case ELDSpatialOrderKind::CastPoint: return TEXT("施法请求已发送");
        default: return TEXT("移动请求已发送");
        }
    }

    const TCHAR* RunningText(const FLDOrderReceipt& Receipt)
    {
        if (Receipt.Kind==ELDSpatialOrderKind::CastUnit) { return Receipt.bEngaged ? TEXT("准备施法") : TEXT("接近目标施法"); }
        if (Receipt.Kind==ELDSpatialOrderKind::CastPoint) { return Receipt.bEngaged ? TEXT("准备施法") : TEXT("接近施法位置"); }
        if (Receipt.bEngaged) { static const FString Text=FString(TEXT("正在"))+LDTerms::BasicAttack; return *Text; }
        switch (Receipt.Kind)
        {
        case ELDSpatialOrderKind::AttackUnit: return TEXT("追击目标");
        case ELDSpatialOrderKind::AttackProp: return TEXT("攻击场景道具");
        case ELDSpatialOrderKind::KickBag: return TEXT("踢书包");
        case ELDSpatialOrderKind::AttackMove: return TEXT("攻击移动中");
        default: return TEXT("移动中");
        }
    }

    FString ReceiptText(const FLDOrderReceipt& Receipt, bool bStop)
    {
        FString Text;
        switch (Receipt.Status)
        {
        case ELDOrderStatus::Queued: Text=bStop?TEXT("停止请求已发送"):PendingText(Receipt.Kind); break;
        case ELDOrderStatus::Activated:
        case ELDOrderStatus::Progress: Text=RunningText(Receipt); break;
        case ELDOrderStatus::Completed:
            Text=Receipt.Failure==ELDOrderFailure::None?TEXT("已到达"):FailureText(Receipt.Failure); break;
        default: Text=FailureText(Receipt.Failure); break;
        }
        if (Receipt.bProtectionRemoved && (Receipt.Status==ELDOrderStatus::Activated || Receipt.Status==ELDOrderStatus::Rejected))
        { Text+=TEXT("（")+LDTerms::ProtectionRemoved()+TEXT("）"); }
        return Text;
    }

    // The one notice a receipt may post to the HUD's toast line: a real failure and a removed respawn protection.
    // Progress, arrival and the player's own replacing order or S stay in Status only (UI review P1).
    FString NoticeText(const FLDOrderReceipt& Receipt)
    {
        const bool bEnded=Receipt.Status==ELDOrderStatus::Rejected || Receipt.Status==ELDOrderStatus::Cancelled
            || Receipt.Status==ELDOrderStatus::Completed;
        // A refused cast is explained by its own Combat receipt beside the skill button, not a second toast.
        const bool bFailed=bEnded && Receipt.Failure!=ELDOrderFailure::None && Receipt.Failure!=ELDOrderFailure::Superseded
            && Receipt.Failure!=ELDOrderFailure::Stopped && Receipt.Failure!=ELDOrderFailure::CastRefused;
        FString Text=bFailed?FString(FailureText(Receipt.Failure)):FString();
        if (Receipt.bProtectionRemoved && (Receipt.Status==ELDOrderStatus::Activated || Receipt.Status==ELDOrderStatus::Rejected))
        { Text+=Text.IsEmpty()?LDTerms::ProtectionRemoved():TEXT("（")+LDTerms::ProtectionRemoved()+TEXT("）"); }
        return Text;
    }

    // Owner prediction of an attack order plans a body goal: a chase receipt carries the target's foot, and an
    // attack-move's ground goal is already the server's strict on-mesh point, which the body snap leaves unchanged.
    LDPathSteering::EGoal PredictedGoal(ELDSpatialOrderKind Kind)
    {
        return Kind==ELDSpatialOrderKind::AttackUnit || Kind==ELDSpatialOrderKind::AttackMove || Kind==ELDSpatialOrderKind::CastUnit
            || Kind==ELDSpatialOrderKind::CastPoint ? LDPathSteering::EGoal::Body : LDPathSteering::EGoal::Ground;
    }
}

ULDNavigationComponent::ULDNavigationComponent()
{
    SetIsReplicatedByDefault(true);
    PrimaryComponentTick.bCanEverTick=true;
    PrimaryComponentTick.TickGroup=TG_PrePhysics;
}

ALDPlayerController* ULDNavigationComponent::Controller() const { return Cast<ALDPlayerController>(GetOwner()); }

bool ULDNavigationComponent::IsLocalOwner() const
{
    const auto* PC=Controller();
    return PC && PC->IsLocalController() && PC->GetLocalPlayer();
}

// Registered opponent AI controllers have neither; their lease is their current registration.
bool ULDNavigationComponent::IsHumanOwner() const
{
    const auto* PC=Controller();
    return PC && (PC->GetLocalPlayer() || PC->GetNetConnection());
}

bool ULDNavigationComponent::Enabled() const
{
    const auto* PC=Controller();
    return PC && LDDemoEntry::IsWorldMap(GetWorld());
}

FName ULDNavigationComponent::GroundSurfaceHint() const
{
    const auto* Registry=GetWorld()?GetWorld()->GetSubsystem<ULDMapRegistry>():nullptr;
    const auto* Layout=Registry?Registry->GetGeometry():nullptr;
    return Layout && Layout->Surfaces.Num()==1?FName(*Layout->Surfaces[0].Id):NAME_None;
}

const FLDDemoContentSnapshot* ULDNavigationComponent::DemoContent()
{
    if (!Content)
    {
        FString Error;
        if (!LDDemoEntry::LoadRuntimeContent(Content,Error))
        {
            Content.Reset();
            UE_LOG(LogLDNav,Error,TEXT("LD_NAV_CONTENT_UNAVAILABLE %s"),*Error);
            return nullptr;
        }
    }
    return Content.Get();
}

bool ULDNavigationComponent::QueryBodyGround(FLDLegalGround& Out, FCollisionShape& Capsule,
    ELDWorldQueryFailure& Failure, FString& Error) const
{
    Failure=ELDWorldQueryFailure::MissingWorld;
    const auto* PC=Controller();
    const auto* Body=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
    const FName Surface=GroundSurfaceHint();
    if (!Body || !Registry || !Registry->Enabled() || Surface.IsNone())
    {
        Error=TEXT("No current body or registered Demo world.");
        return false;
    }
    const auto* Movement=Body->GetCharacterMovement();
    const auto* Shape=Body->GetCapsuleComponent();
    Capsule=FCollisionShape::MakeCapsule(Shape->GetScaledCapsuleRadius(),Shape->GetScaledCapsuleHalfHeight());
    if (!Movement->IsMovingOnGround() || !Movement->CurrentFloor.IsWalkableFloor())
    {
        Failure=ELDWorldQueryFailure::NotGrounded;
        Error=TEXT("NotGrounded: the body's current native support is not registered.");
        return false;
    }
    // The body's support comes from its native floor mapped to the registry, never from an order hint.
    if (!Registry->QueryGround(Registry->Revision(),Body->GetNavAgentLocation(),Capsule,Surface,Out,Failure,Error))
    {
        Error+=FString::Printf(TEXT(" Native floor: distance=%.6f lineDistance=%.6f line=%d impact=%s location=%s component=%s."),
            Movement->CurrentFloor.FloorDist,Movement->CurrentFloor.LineDist,Movement->CurrentFloor.bLineTrace,
            *Movement->CurrentFloor.HitResult.ImpactPoint.ToString(),*Movement->CurrentFloor.HitResult.Location.ToString(),
            *GetNameSafe(Movement->CurrentFloor.HitResult.GetComponent()));
        return false;
    }
    // Ground, ramp and plateau pieces meet at seams where the foot's trace and the capsule's floor can name neighbours.
    if (!Registry->IsTerrainFloor(Movement->CurrentFloor.HitResult.GetComponent()))
    {
        Failure=ELDWorldQueryFailure::WrongSurface;
        Error=TEXT("WrongSurface: the body's native floor is not the registered surface.");
        return false;
    }
    return true;
}

bool ULDNavigationComponent::QueryPlanStart(FLDLegalGround& Out, FCollisionShape& Capsule,
    ELDWorldQueryFailure& Failure, FString& Error) const
{
    FLDLegalGround Body;
    return QueryBodyGround(Body,Capsule,Failure,Error)
        && LDPathSteering::PlanStart(*GetWorld()->GetSubsystem<ULDMapRegistry>(),Body,Capsule,Out,Failure,Error);
}

bool ULDNavigationComponent::PlanFromBody(const FVector& Goal, FName Surface, LDPathSteering::EGoal GoalKind,
    FLDCompletePath& Path, FLDLegalGround& To, bool& bStartKnown, ELDWorldQueryFailure& Failure, FString& Error) const
{
    const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    FLDLegalGround Start;
    FCollisionShape Capsule;
    bStartKnown = QueryBodyGround(Start, Capsule, Failure, Error);
    if (bStartKnown && LDPathSteering::PlanRoute(*Registry, Start, Goal, Surface, GoalKind, Capsule, Path, To, Failure, Error))
    { return true; }
    // A real standing pose can still be outside Recast's usable margin. The nearest projection may
    // point into the obstruction, so try a swept walk from the body to a genuinely usable start.
    if (Failure != ELDWorldQueryFailure::WrongSurface && Failure != ELDWorldQueryFailure::Blocked
        && Failure != ELDWorldQueryFailure::NotGrounded && Failure != ELDWorldQueryFailure::Unreachable
        && Failure != ELDWorldQueryFailure::IncompletePath && Failure != ELDWorldQueryFailure::SearchLimit) { return false; }

    const auto* PC = Controller();
    const auto* Body = PC ? Cast<ALDCharacter>(PC->GetPawn()) : nullptr;
    if (!Body || !LDPathSteering::FindTerrainExit(*Registry, *Body, Goal, GroundSurfaceHint(), Start)) { return false; }
    bStartKnown = true;
    const ELDWorldQueryFailure Original = Failure;
    const FString OriginalError = Error;
    if (!LDPathSteering::PlanRoute(*Registry, Start, Goal, Surface, GoalKind, Capsule, Path, To, Failure, Error))
    {
        // An unresolved original search stays unresolved; the retry failing does not prove the route broken.
        if (Original == ELDWorldQueryFailure::SearchLimit) { Failure = Original; Error = OriginalError; }
        return false;
    }
    if (!Path.Points[0].Equals(Start.SurfaceCm, .01))
    {
        Path.LengthCm += FVector::Dist(Start.SurfaceCm, Path.Points[0]);
        Path.Points.Insert(Start.SurfaceCm, 0);
    }
    const FVector Foot = Body->GetNavAgentLocation();
    Path.LengthCm += FVector::Dist(Foot, Path.Points[0]);
    Path.Points.Insert(Foot, 0);
    return true;
}

bool ULDNavigationComponent::ProbeRouteFromBody(const FVector& Goal, FName Surface, ELDWorldQueryFailure& Failure,
    FString& Error) const
{
    Failure = ELDWorldQueryFailure::MissingWorld;
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Registry || !Registry->Enabled() || Goal.ContainsNaN())
    {
        Error = TEXT("No registered Demo world for the unstuck probe.");
        return false;
    }
    FLDCompletePath Path;
    FLDLegalGround To;
    bool bStartKnown = false;
    if (!PlanFromBody(Goal, Surface, LDPathSteering::EGoal::Body, Path, To, bStartKnown, Failure, Error)) { return false; }
    Failure = ELDWorldQueryFailure::None;
    return true;
}

bool ULDNavigationComponent::Plan(const FVector& Goal, FName SurfaceHint, LDPathSteering::EGoal GoalKind, TArray<FVector>& Out,
    FVector& Projected, ELDWorldQueryFailure& Failure, FString& Error)
{
    const double Started=FPlatformTime::Seconds();
    ++QueryCount;
    ON_SCOPE_EXIT { QueryMilliseconds+=(FPlatformTime::Seconds()-Started)*1000; };
    Out.Reset();
    if (Goal.ContainsNaN())
    {
        Failure=ELDWorldQueryFailure::InvalidPosition;
        Error=TEXT("InvalidPosition: nonfinite destination.");
        return false;
    }
    FLDLegalGround To;
    FLDCompletePath Path;
    bool bStartKnown = false;
    if (!PlanFromBody(Goal, SurfaceHint, GoalKind, Path, To, bStartKnown, Failure, Error)) { return false; }
    Out=MoveTemp(Path.Points);
    Projected=To.SurfaceCm;
    Failure=ELDWorldQueryFailure::None;
    return true;
}

bool ULDNavigationComponent::NextLocalIdentity(bool Cancel, FLDMoveIdentity& Out)
{
    auto* PC=Controller();
    if (!PC || Serial==MAX_uint32 || (Cancel && Epoch==MAX_uint32))
    {
        Status=TEXT("订单编号已用尽，无法再下达新订单");
        if (PC) { PC->PostIntentNotice(Status); }
        UE_LOG(LogLDNav, Error, TEXT("LD_NAV_IDENTITY_EXHAUSTED"));
        return false;
    }
    if (Cancel) { ++Epoch; }
    Out={PC->OwnerState.Match,PC->OwnerState.Life,++Serial,Epoch};
    return true;
}

void ULDNavigationComponent::Navigate(const FVector& Surface, bool bQueue)
{
    const FName Hint=GroundSurfaceHint();
    if (Hint.IsNone())
    {
        Status=TEXT("当前地图没有可用地面");
        if (auto* PC=Controller()) { PC->PostIntentNotice(Status); }
        return;
    }
    NavigateGround(Surface,Hint,bQueue);
}

void ULDNavigationComponent::NavigateGround(const FVector& Surface, FName SurfaceHint, bool bQueue)
{
    bHeldMove=false;
    FLDSpatialOrderRequest Request;
    Request.Kind=ELDSpatialOrderKind::MoveGround;
    Request.GroundCm=Surface;
    Request.SurfaceHint=SurfaceHint;
    Request.bQueue=bQueue;
    if (!SendOrder(Request,LDNavigationDetail::PendingText(Request.Kind))) { return; }
    // The ground marker answers in the same frame: green at the planned reachable ground point (an emerald clamp when the
    // route clamps the click to the shore or a wall's foot), or a red cross where the local route already fails (the
    // server's own refusal still follows as the notice).
    ShowGroundMark(Surface,false);
}

void ULDNavigationComponent::AttackUnit(const FGuid& Observed, uint32 ObservationEpoch, bool bQueue)
{ SendAttackUnit(Observed,ObservationEpoch,bQueue,false); }

void ULDNavigationComponent::SendAttackUnit(const FGuid& Observed, uint32 ObservationEpoch, bool bQueue, bool bAutomatic)
{
    bHeldMove=false;
    FLDSpatialOrderRequest Request;
    Request.Kind=ELDSpatialOrderKind::AttackUnit;
    Request.Observed=Observed;
    Request.ObservationEpoch=ObservationEpoch;
    Request.bQueue=bQueue;
    if (!SendOrder(Request,LDNavigationDetail::PendingText(Request.Kind),nullptr,bAutomatic)) { return; }
    if (ALDPointerFeedback* Feedback=EnsurePointer()) { Feedback->ShowAttack(Observed,ObservationEpoch); }
}

void ULDNavigationComponent::CastAtUnit(const FLDCombatActionRequest& Cast, bool bQueue)
{
    if (bQueue) { bHeldMove=false; }
    FLDSpatialOrderRequest Request;
    Request.Kind=ELDSpatialOrderKind::CastUnit;
    Request.Observed=Cast.Target.Observed;
    Request.ObservationEpoch=Cast.Target.ObservationEpoch;
    Request.bQueue=bQueue;
    HoldMoveForCast(Cast);
    if (!SendOrder(Request,LDNavigationDetail::PendingText(Request.Kind),&Cast)) { HeldCastSequences.Remove(Cast.DirectSequence); return; }
    if (bHeldMove) { HeldCastOrder=Local; }
    if (ALDPointerFeedback* Feedback=EnsurePointer()) { Feedback->ShowAttack(Request.Observed,Request.ObservationEpoch); }
}

void ULDNavigationComponent::CastAtPoint(const FLDCombatActionRequest& Cast, const FVector& PointCm, bool bQueue)
{
    if (bQueue) { bHeldMove=false; }
    FLDSpatialOrderRequest Request;
    Request.Kind=ELDSpatialOrderKind::CastPoint;
    Request.GroundCm=PointCm;
    Request.SurfaceHint=GroundSurfaceHint();
    Request.bQueue=bQueue;
    // The local Settings rule for a ground skill clicked beyond its range rides with the order; the preview reads the same one.
    if (const auto* PC=Controller(); PC && PC->Controls) { Request.GroundOverreach=uint8(PC->Controls->GetGroundOverreach()); }
    HoldMoveForCast(Cast);
    if (!SendOrder(Request,LDNavigationDetail::PendingText(Request.Kind),&Cast)) { HeldCastSequences.Remove(Cast.DirectSequence); return; }
    if (bHeldMove) { HeldCastOrder=Local; }
}

// Set before the order is sent: a listen host can receive the cast's receipts inside the send. Every cast sent during
// the hold is waited for until its own Combat receipt ends it, so a refused later cast never frees an earlier windup.
void ULDNavigationComponent::HoldMoveForCast(const FLDCombatActionRequest& Cast)
{
    if (!bHeldMove) { ClearHeldCast(); return; }
    HeldCastSequences.AddUnique(Cast.DirectSequence);
    HeldCastQuietSince=-1.;
}

void ULDNavigationComponent::ClearHeldCast()
{
    HeldCastOrder={};
    HeldCastSequences.Reset();
    HeldCastQuietSince=-1.;
}

void ULDNavigationComponent::NoteCombatReceipt(const FLDCombatActionReceipt& Receipt)
{
    if (Receipt.Phase==ELDCombatPhase::Finished || Receipt.Phase==ELDCombatPhase::Rejected)
    { HeldCastSequences.Remove(Receipt.DirectSequence); }
}

// The accepted attack may be older than Local, which can name a queued or refused request.
void ULDNavigationComponent::PrepareCastFollowUp(ELDSpatialOrderKind Kind, const FLDCombatActionRequest& Cast, bool bQueue,
    FGuid& OutTarget, uint32& OutEpoch) const
{
    const auto* PC=Controller();
    LDOrderRules::FCastFollowUpInput Input;
    Input.bEnabled=PC && PC->Controls && PC->Controls->GetAutoAttackAfterCast();
    Input.bQueued=bQueue;
    Input.CastKind=Kind;
    Input.CastTarget=Cast.Target.Observed;
    Input.CastEpoch=Cast.Target.ObservationEpoch;
    const FAttackIntent* ActiveAttack=ClientActive.Order && ActiveKind==ELDSpatialOrderKind::AttackUnit
        && !bLocalStop && ClientActive.Epoch==Local.Epoch
        ? SentAttackTargets.FindByPredicate([this](const FAttackIntent& Attack) { return Attack.Identity==ClientActive; })
        : nullptr;
    Input.bPriorAttackCurrent=ActiveAttack!=nullptr;
    if (ActiveAttack)
    {
        Input.PriorTarget=ActiveAttack->Observed;
        Input.PriorEpoch=ActiveAttack->ObservationEpoch;
    }
    LDOrderRules::CastFollowUpTarget(Input,OutTarget,OutEpoch);
}

void ULDNavigationComponent::RememberSentOrder(const FLDSpatialOrderRequest& Request, const FGuid& Target,
    uint32 ObservationEpoch, bool bAutomaticAttack)
{
    ClearCastFollowUp();
    if (Request.Kind==ELDSpatialOrderKind::AttackUnit)
    {
        SentAttackTargets.Add({Request.Identity,Request.Observed,Request.ObservationEpoch});
        NoteRecentAttack(Request.Identity,Request.Observed,Request.ObservationEpoch);
    }
    if (Target.IsValid()) { CastFollowUp={Request.Identity,Target,ObservationEpoch}; }
    if (bAutomaticAttack) { AutoAttackIdentity=Request.Identity; }
}

void ULDNavigationComponent::ClearCastFollowUp()
{ CastFollowUp={}; }

void ULDNavigationComponent::NoteRecentAttack(const FLDMoveIdentity& Identity, const FGuid& Observed, uint32 ObservationEpoch)
{
    if (!Observed.IsValid() || ObservationEpoch==0 || Identity.Order<RecentAttack.Identity.Order) { return; }
    RecentAttack={Identity,Observed,ObservationEpoch};
}

bool ULDNavigationComponent::ReadRecentAttackTarget(FGuid& OutHandle, uint32& OutEpoch) const
{
    OutHandle.Invalidate();
    OutEpoch=0;
    const auto* PC=Controller();
    const auto* Relay=PC?PC->LocalView():nullptr;
    FLDObservedUnitView Unit;
    if (!Relay || !RecentAttack.Observed.IsValid() || RecentAttack.Identity.Match!=PC->OwnerState.Match
        || RecentAttack.Identity.Life!=PC->OwnerState.Life
        || !Relay->ReadUnit(RecentAttack.Observed,RecentAttack.ObservationEpoch,Unit)) { return false; }
    OutHandle=RecentAttack.Observed;
    OutEpoch=RecentAttack.ObservationEpoch;
    return true;
}

bool ULDNavigationComponent::ReadBasicEngagement(const FVector& OwnFootCm, float RangeCm) const
{
    if (ClientActive.Order==0 || ClientActive!=Local || bLocalStop || EarlyOrder.Order!=0) { return false; }
    if (ActiveKind==ELDSpatialOrderKind::AttackMove) { return bActiveEngaged; }
    if (ActiveKind!=ELDSpatialOrderKind::AttackUnit) { return false; }
    const FAttackIntent* Attack=SentAttackTargets.FindByPredicate([this](const FAttackIntent& Sent) { return Sent.Identity==ClientActive; });
    const auto* PC=Controller();
    const auto* Relay=PC?PC->LocalView():nullptr;
    FVector TargetCm;
    if (!Attack || !Relay || !Relay->ReadPresentedLocation(Attack->Observed,Attack->ObservationEpoch,TargetCm)) { return bActiveEngaged; }
    return FMath::IsFinite(RangeCm) && RangeCm>0.f && FVector::DistSquared2D(OwnFootCm,TargetCm)<=FMath::Square(double(RangeCm));
}

// Runs after the receipt updated the order state, so the follow-up attack is an ordinary newest own order.
void ULDNavigationComponent::StepCastFollowUp(const FLDOrderReceipt& Receipt)
{
    if (CastFollowUp.Identity.Order==0 || Receipt.Identity!=CastFollowUp.Identity) { return; }
    const auto* PC=Controller();
    const auto* Relay=PC?PC->LocalView():nullptr;
    FLDObservedUnitView Unit;
    const bool bVisible=Relay && Relay->ReadUnit(CastFollowUp.Observed,CastFollowUp.ObservationEpoch,Unit);
    const auto Step=LDOrderRules::CastFollowUpStep(Receipt.Status,Receipt.Failure,Receipt.Identity==Local,bVisible);
    if (Step==LDOrderRules::ECastFollowUp::Wait) { return; }
    const FAttackIntent FollowUp=CastFollowUp;
    ClearCastFollowUp();
    UE_LOG(LogLDNav,Log,TEXT("LD_CAST_FOLLOW_UP cast=%u step=%s visible=%d"),FollowUp.Identity.Order,
        Step==LDOrderRules::ECastFollowUp::Attack?TEXT("Attack"):TEXT("Drop"),bVisible?1:0);
    // The held move button decides what follows the cast.
    if (Step!=LDOrderRules::ECastFollowUp::Attack || bHeldMove) { return; }
    SendAttackUnit(FollowUp.Observed,FollowUp.ObservationEpoch,false,true);
}

// A missing ground point is still sent: the server judges the intent and ends protection.
void ULDNavigationComponent::AttackMove(const FVector& Surface, FName SurfaceHint, bool bQueue)
{
    bHeldMove=false;
    FLDSpatialOrderRequest Request;
    Request.Kind=ELDSpatialOrderKind::AttackMove;
    Request.GroundCm=Surface;
    Request.SurfaceHint=SurfaceHint;
    Request.bQueue=bQueue;
    if (!SendOrder(Request,LDNavigationDetail::PendingText(Request.Kind)) || SurfaceHint.IsNone()) { return; }
    // The ground marker of a right-click move, in red, in the same frame; a point the local route check already refuses
    // is the same red cross.
    ShowGroundMark(Surface,true);
}

void ULDNavigationComponent::ShowGroundMark(const FVector& ClickedCm, bool bAttack)
{
    DeferredMark={};
    bool bKnown=false;
    FVector Projected=ClickedCm;
    const bool bReachable=ProbeGround(ClickedCm,bKnown,&Projected);
    if (!bKnown)
    {
        DeferredMark={Local,ClickedCm,bAttack};
        return;
    }
    if (!bReachable)
    {
        if (ALDPointerFeedback* Feedback=EnsurePointer()) { Feedback->ShowMove(ClickedCm,false,bAttack); }
        return;
    }
    ShowPlannedMark(ClickedCm,Projected,bAttack);
}

void ULDNavigationComponent::ShowPlannedMark(const FVector& ClickedCm, const FVector& PlannedCm, bool bAttack)
{
    ALDPointerFeedback* Feedback=EnsurePointer();
    if (!Feedback) { return; }
    if (FVector::DistSquared2D(ClickedCm,PlannedCm)<FMath::Square(ALDPointerFeedback::SnapMinCm))
    {
        Feedback->ShowMove(PlannedCm,true,bAttack);
        return;
    }
    Feedback->ShowMoveSnap(ClickedCm,PlannedCm,bAttack);
    LDAudioFeel::ShoreSnap(*this);
}

void ULDNavigationComponent::ShowReceiptMark(const FLDOrderReceipt& Receipt)
{
    if (DeferredMark.Identity.Order==0 || Receipt.Identity!=DeferredMark.Identity) { return; }
    if (Receipt.Status==ELDOrderStatus::Queued) { return; }
    const FDeferredMark Mark=DeferredMark;
    DeferredMark={};
    if ((Receipt.Status==ELDOrderStatus::Activated || Receipt.Status==ELDOrderStatus::Progress) && Receipt.bHasGoal)
    { ShowPlannedMark(Mark.ClickedCm,FVector(Receipt.GoalCm),Mark.bAttack); }
    else if (Receipt.Status==ELDOrderStatus::Rejected)
    {
        if (ALDPointerFeedback* Feedback=EnsurePointer()) { Feedback->ShowMove(Mark.ClickedCm,false,Mark.bAttack); }
    }
}

// The previous accepted order keeps running (and is still predicted) until the server activates this one.
bool ULDNavigationComponent::SendOrder(FLDSpatialOrderRequest Request, const TCHAR* PendingStatus,
    const FLDCombatActionRequest* Cast, bool bAutomaticAttack)
{
    auto* PC=Controller();
    if (!Enabled() || !IsLocalOwner() || !PC->CanWorldCommand()) { return false; }
    FGuid FollowUp;
    uint32 FollowUpEpoch=0;
    if (Cast) { PrepareCastFollowUp(Request.Kind,*Cast,Request.bQueue,FollowUp,FollowUpEpoch); }
    if (!NextLocalIdentity(false,Local)) { return false; }
    InvalidateClickMoveCoalesce();
    Request.Identity=Local;
    // Listen hosts can receive a terminal receipt synchronously inside the server call.
    RememberSentOrder(Request,FollowUp,FollowUpEpoch,bAutomaticAttack);
    LogOwnOrder(Request);
    bLocalStop=false;
    bLocalPending=true;
    // A non-Shift order replaces the server's queue, so its waypoints go now; a Shift ground step adds one. A cast only
    // drops the queue once the server admits it (a refused skill keeps it, 2026-11-07 decision): its dropped steps'
    // Cancelled receipts remove their waypoints.
    if (!Request.bQueue) { if (!Cast) { QueuedMarks.Reset(); } }
    else if (Request.Kind==ELDSpatialOrderKind::MoveGround || Request.Kind==ELDSpatialOrderKind::AttackMove
        || Request.Kind==ELDSpatialOrderKind::CastPoint)
    { QueuedMarks.Add({Local,FVector(Request.GroundCm),Request.Kind!=ELDSpatialOrderKind::MoveGround}); }
    RefreshQueuedPath();
    RefreshLocalActive();
    Status=Request.bQueue?LDNavigationDetail::QueuedText():PendingStatus;
    LocalSentAt=FPlatformTime::Seconds();
    if (Cast) { ServerSubmitCast(Request,*Cast); }
    else
    {
        ServerSubmitOrder(Request);
        PredictSentGround(Request);
    }
    return true;
}

// The server starts this order when the request arrives, half a round trip after the click; walking it from the click
// keeps the two bodies together at the instant the server checks each client move (LDOwnerPrediction). A route the local
// check refuses walks nothing and waits for the server's answer.
void ULDNavigationComponent::PredictSentGround(const FLDSpatialOrderRequest& Request)
{
    auto* PC=Controller();
    auto* Body=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    if (!Body || PC->HasAuthority() || Request.bQueue || Request.Kind!=ELDSpatialOrderKind::MoveGround
        || Request.Identity!=Local) { return; }
    TArray<FVector> Route;
    FVector Projected;
    ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
    FString Error;
    if (!Plan(Request.GroundCm,Request.SurfaceHint,LDPathSteering::EGoal::Ground,Route,Projected,Failure,Error))
    {
        UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_EARLY_PREDICTION_UNAVAILABLE %s"),*Error);
        return;
    }
    EarlyOrder=Local;
    FollowKind=ELDSpatialOrderKind::MoveGround;
    Points=MoveTemp(Route);
    PointIndex=Points.Num()>1?1:0;
    // The server plans the same request to the same projected goal with GoalAcceptanceCm, so its activation keeps this walk.
    Destination=Projected;
    AcceptanceRadius=float(GoalAcceptanceCm);
    bFollowing=true;
    bReplanned=false;
    LastProgress=GetWorld()->GetTimeSeconds();
    BestProgress=LDPathSteering::AlongPath(Points,Body->GetNavAgentLocation());
}

void ULDNavigationComponent::QueueCombatAction(const FLDCombatActionRequest& Request, const FVector* AimCm)
{
    auto* PC=Controller();
    if (!Enabled() || !IsLocalOwner() || !PC->CanWorldCommand()) { return; }
    InvalidateClickMoveCoalesce();
    // A Shift step decides what follows the current order; an automatic non-Shift attack would drop it.
    ClearCastFollowUp();
    Status=LDNavigationDetail::QueuedText();
    ServerQueueCombatAction(Request,AimCm!=nullptr,AimCm?FVector_NetQuantize10(*AimCm):FVector_NetQuantize10(FVector::ZeroVector));
}

// The waypoints of the own queued ground steps, drawn after the current goal; local presentation only.
void ULDNavigationComponent::RefreshQueuedPath()
{
    ALDPointerFeedback* Feedback=QueuedMarks.IsEmpty()?Pointer.Get():EnsurePointer();
    if (!Feedback) { return; }
    TArray<FVector> Waypoints;
    TArray<bool> Attack;
    for (const FQueuedMark& Mark : QueuedMarks)
    {
        Waypoints.Add(Mark.GroundCm);
        Attack.Add(Mark.bAttack);
    }
    const bool bGoal=ClientActive.Order!=0 && bActiveHasGoal && (ActiveKind==ELDSpatialOrderKind::MoveGround
        || ActiveKind==ELDSpatialOrderKind::AttackMove || ActiveKind==ELDSpatialOrderKind::CastPoint);
    Feedback->SetQueue(Waypoints,Attack,bGoal?&ActiveGoal:nullptr);
}

void ULDNavigationComponent::Stop()
{
    auto* PC=Controller();
    if (!Enabled() || !IsLocalOwner()) { return; }
    bHeldMove=false;
    InvalidateClickMoveCoalesce();
    PC->CancelArmedCombat();
    if (!NextLocalIdentity(true,Local)) { return; }
    ClearCastFollowUp();
    RecentAttack={};
    EarlyOrder={};
    bLocalStop=bLocalPending=true;
    bFollowing=false;
    Points.Reset();
    QueuedMarks.Reset();
    RefreshQueuedPath();
    RefreshLocalActive();
    Status=TEXT("停止请求已发送");
    if (!PC->HasAuthority()) { LDPathSteering::HaltLocomotion(Cast<ALDCharacter>(PC->GetPawn())); }
    LocalSentAt=FPlatformTime::Seconds();
    UE_LOG(LogLDNav,Log,TEXT("LD_SELF_ORDER kind=Stop match=%u life=%u order=%u"),Local.Match,Local.Life,Local.Order);
    ServerStop(Local);
}

void ULDNavigationComponent::LogOwnOrder(const FLDSpatialOrderRequest& Request)
{
    if (!UE_LOG_ACTIVE(LogLDNav,Log)) { return; }
    // A held move button repeats up to eight times a second; the log keeps at most four of them.
    uint32 Suppressed=0;
    if (!OrderLogLimit.Allow(FPlatformTime::Seconds(),Suppressed)) { return; }
    FString Target;
    if (Request.Kind==ELDSpatialOrderKind::AttackUnit || Request.Kind==ELDSpatialOrderKind::CastUnit)
    {
        // The observer-local handle means nothing later; the visible unit's public identity does.
        FLDObservedUnitView Unit;
        const auto* PC=Controller();
        const auto* Relay=PC?PC->LocalView():nullptr;
        Target=!Relay || !Relay->ReadUnit(Request.Observed,Request.ObservationEpoch,Unit) ? FString(TEXT(" target=unseen"))
            : Unit.Kind==ELDObservedUnitKind::Contender ? FString::Printf(TEXT(" target=%s"),*LDLog::Id(Unit.ContenderId))
            : FString::Printf(TEXT(" target_monster=%u"),uint32(Unit.CreatureId));
    }
    else { Target=TEXT(" point=")+LDLog::Cm(Request.GroundCm); }
    UE_LOG(LogLDNav,Log,TEXT("LD_SELF_ORDER kind=%s match=%u life=%u order=%u%s suppressed=%u"),*LDLog::EnumName(Request.Kind),
        Request.Identity.Match,Request.Identity.Life,Request.Identity.Order,*Target,Suppressed);
}

void ULDNavigationComponent::ResetLife()
{
    bFollowing=bLocalActive=bLocalPending=bLocalStop=false;
    bActiveHasGoal=bActiveEngaged=false;
    bHeldMove=false;
    InvalidateClickMoveCoalesce();
    ClientActive={};
    EarlyOrder=RevokedOrder={};
    ClearCastFollowUp();
    SentAttackTargets.Reset();
    RecentAttack={};
    AutoAttackIdentity={};
    Points.Reset();
    QueuedMarks.Reset();
    DeferredMark={};
    RefreshQueuedPath();
    bCameraInitialized=false;
    bFollowCamera=true;
    bRecenterHeld=false;
    if (auto* PC=Controller())
    {
        PC->CancelArmedCombat();
        SeenMatch=PC->OwnerState.Match;
        SeenLife=PC->OwnerState.Life;
        NextLocalIdentity(true,Local);
    }
    EndStaleServerOrders();
}

void ULDNavigationComponent::RefreshLocalActive()
{ bLocalActive=(bLocalPending && !bLocalStop) || ClientActive.Order!=0; }

void ULDNavigationComponent::ClientOrderReceipt_Implementation(const FLDOrderReceipt& Receipt)
{
    auto* PC=Controller();
    if (!PC || !IsLocalOwner() || Receipt.Identity.Match!=PC->OwnerState.Match || Receipt.Identity.Life!=PC->OwnerState.Life
        || Receipt.ReceiptSerial<=LastReceiptSerial) { return; }
    LastReceiptSerial=Receipt.ReceiptSerial;
    LastReceipt=Receipt;
    const FLDMoveIdentity& Identity=Receipt.Identity;
    if (Receipt.Status==ELDOrderStatus::Rejected || Receipt.Status==ELDOrderStatus::Cancelled
        || Receipt.Status==ELDOrderStatus::Completed)
    { SentAttackTargets.RemoveAll([&Identity](const FAttackIntent& Attack) { return Attack.Identity==Identity; }); }
    const bool bLocal=Identity==Local;
    const bool bActive=ClientActive.Order!=0 && Identity==ClientActive;
    if (bLocal && AcknowledgedOrder!=Identity.Order)
    { AcknowledgedOrder=Identity.Order; AcknowledgementMs.Add((FPlatformTime::Seconds()-LocalSentAt)*1000); }
    // A queued waypoint leaves once its step starts or ends.
    if (Receipt.Status!=ELDOrderStatus::Queued
        && QueuedMarks.RemoveAll([&Identity](const FQueuedMark& Mark) { return Mark.Identity==Identity; })>0)
    { RefreshQueuedPath(); }
    switch (Receipt.Status)
    {
    case ELDOrderStatus::Queued:
        break;
    case ELDOrderStatus::Activated:
    case ELDOrderStatus::Progress:
        if (ClientActive.Order>Identity.Order) { return; }
        ClientActive=Identity;
        ActiveKind=Receipt.Kind;
        bActiveHasGoal=Receipt.bHasGoal;
        ActiveGoal=Receipt.GoalCm;
        ActiveAcceptance=Receipt.AcceptanceCm;
        bActiveEngaged=Receipt.bEngaged;
        if (Receipt.Kind==ELDSpatialOrderKind::AttackUnit || Receipt.Kind==ELDSpatialOrderKind::AttackMove)
        { NoteRecentAttack(Identity,Receipt.Target,Receipt.TargetEpoch); }
        if (bLocal) { bLocalPending=false; }
        if (bLocal && Receipt.Status==ELDOrderStatus::Activated && AcceptedOrder!=Identity.Order)
        { AcceptedOrder=Identity.Order; RouteAcceptanceMs.Add((FPlatformTime::Seconds()-LocalSentAt)*1000); }
        // An older order activating under the newer ground order already walked does not turn the body back.
        if (EarlyOrder.Order==0 || Identity==EarlyOrder)
        {
            EarlyOrder={};
            ApplyPrediction();
        }
        if (!QueuedMarks.IsEmpty()) { RefreshQueuedPath(); }
        break;
    default:
        if (bLocal) { bLocalPending=false; }
        if (EarlyOrder.Order!=0 && Identity==EarlyOrder)
        {
            // The walked order ended before it ran: the order still running on the server is predicted again, or the
            // body stops and the next correction brings it back to the server's position. A newer order that replaced
            // it (Superseded) takes over with its own receipt.
            RevokedOrder=EarlyOrder;
            EarlyOrder={};
            bFollowing=false;
            Points.Reset();
            if (ClientActive.Order!=0) { ApplyPrediction(); }
            else if (!PC->HasAuthority() && Receipt.Failure!=ELDOrderFailure::Superseded)
            { LDPathSteering::HaltLocomotion(Cast<ALDCharacter>(PC->GetPawn())); }
        }
        else if (bActive && EarlyOrder.Order!=0)
        {
            // The order this walk replaces ends; the walk goes on.
            ClientActive={};
            bActiveHasGoal=bActiveEngaged=false;
        }
        else if (bActive)
        {
            ClientActive={};
            bActiveHasGoal=bActiveEngaged=false;
            bFollowing=false;
            Points.Reset();
            // A superseding activation follows immediately, and so does the next queued walk after an arrival; only a
            // real end stops the predicted body.
            const bool bWalkOn=Receipt.Status==ELDOrderStatus::Completed && !QueuedMarks.IsEmpty();
            if (!PC->HasAuthority() && Receipt.Failure!=ELDOrderFailure::Superseded && !bWalkOn)
            { LDPathSteering::HaltLocomotion(Cast<ALDCharacter>(PC->GetPawn())); }
        }
        break;
    }
    // An approach replaced before Combat starts has no combat receipt. Its cancellation precedes the new activation.
    if (bActive && Receipt.Status==ELDOrderStatus::Cancelled && Receipt.Failure==ELDOrderFailure::Superseded
        && (Receipt.Kind==ELDSpatialOrderKind::CastPoint || Receipt.Kind==ELDSpatialOrderKind::CastUnit))
    {
        PC->PostIntentNotice(TEXT("施法还没开始，已被新指令替换"));
        UE_LOG(LogLDNav,Log,TEXT("LD_CAST_APPROACH_REPLACED order=%u next=%u"),Identity.Order,Local.Order);
    }
    if (bLocal || (bActive && !bLocalPending))
    {
        Status=LDNavigationDetail::ReceiptText(Receipt,bLocal && bLocalStop);
        // A refused automatic follow-up attack only means the body stays after its cast; the status line still says why.
        // In a brawl a fallen target ends the ball, which the whole picture already says.
        const bool bBallOver=Receipt.Failure==ELDOrderFailure::TargetDied && LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
        if (!bBallOver && !(Identity==AutoAttackIdentity && Receipt.Status==ELDOrderStatus::Rejected))
        { PC->PostIntentNotice(LDNavigationDetail::NoticeText(Receipt)); }
    }
    RefreshLocalActive();
    ShowReceiptMark(Receipt);
    StepCastFollowUp(Receipt);
}

// Owning-client prediction of the server's current order; never a second authority.
void ULDNavigationComponent::ApplyPrediction()
{
    auto* PC=Controller();
    auto* Body=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    if (!Body) { return; }
    if (!bActiveHasGoal || bActiveEngaged || ClientActive.Epoch!=Local.Epoch)
    {
        if (bFollowing && !PC->HasAuthority()) { LDPathSteering::HaltLocomotion(Body); }
        bFollowing=false;
        Points.Reset();
        return;
    }
    if (bFollowing && FVector::DistSquared2D(ActiveGoal,Destination)<1. && AcceptanceRadius==ActiveAcceptance) { return; }
    Destination=ActiveGoal;
    AcceptanceRadius=ActiveAcceptance;
    FollowKind=ActiveKind;
    if (PC->HasAuthority()) { return; }
    FVector Projected;
    ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
    FString Error;
    if (!Plan(ActiveGoal,GroundSurfaceHint(),LDNavigationDetail::PredictedGoal(ActiveKind),Points,Projected,Failure,Error))
    {
        bFollowing=false;
        if (ActiveKind==ELDSpatialOrderKind::MoveGround)
        {
            UE_LOG(LogLDNav,Display,TEXT("LD_NAV_PREDICTION_FAILED %s"),*Error);
            Stop();
            Status=TEXT("无法到达该位置"); PC->PostIntentNotice(Status);
        }
        else { UE_LOG(LogLDNav,Verbose,TEXT("LD_NAV_PREDICTION_UNAVAILABLE %s"),*Error); }
        return;
    }
    PointIndex=Points.Num()>1?1:0;
    bFollowing=true;
    bReplanned=false;
    LastProgress=GetWorld()->GetTimeSeconds();
    BestProgress=LDPathSteering::AlongPath(Points,Body->GetNavAgentLocation());
}

void ULDNavigationComponent::Face(const FVector& Direction)
{
    auto* PC=Controller();
    auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    // A skill winding up keeps the facing its release locked, as the authority does (ALDCombatDirector::HoldsCastFacing).
    const ELDCombatEntry Winding=PC->CombatView.ActionEntry;
    const bool bWinding=PC->CombatView.ActionPhase==ELDCombatPhase::Accepted
        && (Winding==ELDCombatEntry::Q || Winding==ELDCombatEntry::W || Winding==ELDCombatEntry::E);
    if (Body && !bWinding && !Direction.IsNearlyZero()) { Body->SetFacing(Direction.Rotation().Yaw); }
}

void ULDNavigationComponent::TickComponent(float Delta, ELevelTick TickType, FActorComponentTickFunction* Function)
{
    Super::TickComponent(Delta,TickType,Function);
    if (!Enabled() || !IsLocalOwner()) { return; }
    auto* PC=Controller();
    auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    const double Now=GetWorld()->GetTimeSeconds();
    if (SeenMatch!=PC->OwnerState.Match || SeenLife!=PC->OwnerState.Life) { ResetLife(); }
    if (Body!=LastPawn.Get())
    {
        LastPawn=Body;
        if (Body)
        {
            Body->GetCharacterMovement()->AddTickPrerequisiteComponent(this);
            // Known from this body's first frame, so a later death camera starts where this life's camera was.
            CameraCentre=Body->GetActorLocation();
            bCameraInitialized=bCameraCentreKnown=true;
            bFollowCamera=!PC->Controls || PC->Controls->bStartFollowing;
        }
    }
    // Only a lost life, body, match or phase ends the accepted order. The menu, Settings, panels and confirmations
    // only suppress new commands: the order keeps its heartbeat and path-following (MOVEMENT_INPUT_AND_CAMERA input ownership).
    if (!PC->IsWorldLifeValid())
    {
        ClearPointer();
        if ((bLocalActive || bFollowing) && !bLocalStop) { Stop(); }
        return;
    }
    // Losing OS focus is the one input loss that stops: a single Stop, no heartbeat until focus returns and a fresh
    // press before the next command; nothing resumes on its own.
    if (!FApp::IsUnattended() && FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive())
    {
        if (bHadFocus) { PC->FlushPressedKeys(); Stop(); }
        bHadFocus=false;
        ClearPointer();
        return;
    }
    bHadFocus=true;
    if (bLocalActive && Now-LastHeartbeatSent>=.5)
    {
        if (HeartbeatSequence==MAX_uint32) { Stop(); Status=TEXT("移动心跳编号已用尽"); PC->PostIntentNotice(Status); }
        else { LastHeartbeatSent=Now; ServerHeartbeat(ClientActive.Order?ClientActive:Local,++HeartbeatSequence); }
    }
    TickPointer();
    TickHeldMove();
    if (!bFollowing || !Body || PC->HasAuthority()) { return; }
    if (Body->GetCharacterMovement()->HasRootMotionSources()) { LastProgress=Now; return; }
    if (LDPathSteering::AtGoal(*Body,Destination,AcceptanceRadius)) { bFollowing=false; LDPathSteering::HaltLocomotion(Body); return; }
    // P1-A: like the server, a ground walk whose end a wall now covers ends beside the wall.
    const FVector PlannedEnd=Points.IsEmpty()?Destination:Points.Last();
    LDPathSteering::RouteAroundCreations(Points,PointIndex,*Body);
    if (!Points.IsEmpty() && !Points.Last().Equals(PlannedEnd,.01)
        && (FollowKind==ELDSpatialOrderKind::MoveGround || FollowKind==ELDSpatialOrderKind::AttackMove))
    { Destination=Points.Last(); }
    FVector Input=LDPathSteering::Steering(Points,PointIndex,*Body);
    Body->AddMovementInput(Input,1.);
    Face(Input);
    if (Body->GetCharacterMovement()->IsFalling()) { LastProgress=Now; return; }
    const double Progress=LDPathSteering::AlongPath(Points,Body->GetNavAgentLocation());
    if (Progress>=BestProgress+10) { BestProgress=Progress; LastProgress=Now; }
    if (Now-LastProgress>=OrderNoProgressSeconds)
    {
        if (bReplanned) { Stop(); Status=TEXT("路线受阻"); PC->PostIntentNotice(Status); }
        else
        {
            bReplanned=true;
            ++Replans;
            LastProgress=Now;
            if (LDPathSteering::TryBlockerDetour(Points, PointIndex, *Body))
            {
                BestProgress=LDPathSteering::AlongPath(Points, Body->GetNavAgentLocation());
                return;
            }
            BestProgress=0;
            FVector Projected;
            ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
            FString Error;
            if (Plan(Destination,GroundSurfaceHint(),LDNavigationDetail::PredictedGoal(FollowKind),Points,Projected,Failure,Error))
            { PointIndex=Points.Num()>1?1:0; }
            else
            {
                UE_LOG(LogLDNav,Display,TEXT("LD_NAV_PREDICTION_FAILED %s"),*Error);
                Stop();
                Status=TEXT("无法到达该位置"); PC->PostIntentNotice(Status);
            }
        }
    }
}

void ULDNavigationComponent::ClickMove(bool bQueue)
{
    auto* PC=Controller();
    if (!Enabled() || !IsLocalOwner() || (PC->RootUI && PC->RootUI->PointerOverUI())) { return; }
    FGuid Observed;
    uint32 ObservationEpoch=0;
    if (PC->ObservedUnderPointer(Observed,ObservationEpoch)) { AttackUnit(Observed,ObservationEpoch,bQueue); return; }
    FVector BagPoint;
    if (OwnBagUnderPointer(BagPoint))
    {
        FLDSpatialOrderRequest Request;
        Request.Kind = ELDSpatialOrderKind::KickBag;
        Request.GroundCm = BagPoint;
        Request.bQueue = bQueue;
        bHeldMove = false;
        ClearHeldCast();
        SendOrder(Request, LDNavigationDetail::PendingText(Request.Kind));
        return;
    }
    if (const ALDBreakableProp* Prop = BreakableUnderPointer())
    {
        FLDSpatialOrderRequest Request;
        Request.Kind = ELDSpatialOrderKind::AttackProp;
        Request.GroundCm = Prop->AttackPoint();
        Request.bQueue = bQueue;
        bHeldMove = false;
        ClearHeldCast();
        SendOrder(Request, LDNavigationDetail::PendingText(Request.Kind));
        return;
    }
    FHitResult GroundHit;
    if (!GroundUnderPointer(GroundHit)) { return; }
    const FVector Goal=GroundHit.ImpactPoint;
    const double RealNow=FPlatformTime::Seconds();
    const bool bCurrentMoveMatches=LastClickMoveIdentity.Order!=0 && Local==LastClickMoveIdentity
        && ((ClientActive==LastClickMoveIdentity && ActiveKind==ELDSpatialOrderKind::MoveGround)
            || (EarlyOrder==LastClickMoveIdentity && FollowKind==ELDSpatialOrderKind::MoveGround)
            || bLocalPending);
    if (!bQueue && bLocalActive && !bLocalStop && bCurrentMoveMatches
        && LDOrderRules::ShouldCoalesceClickMove(RealNow,LastClickMoveSentAt,LastClickMoveGoalCm,Goal,
            Local,LastClickMoveIdentity,QueuedMarks.Num()))
    {
        // #337 §3.2: coalesce rapid <50ms, <15cm right-click spam on the same active move without dropping held-move state.
        bHeldMove=true;
        return;
    }
    const uint32 Before=Local.Order;
    const FName Hint=GroundSurfaceHint();
    if (Hint.IsNone()) { Navigate(Goal,bQueue); }
    else { NavigateGround(Goal,Hint,bQueue); }
    if (Local.Order!=Before && !bQueue)
    {
        LastClickMoveSentAt=RealNow;
        LastClickMoveGoalCm=Goal;
        LastClickMoveIdentity=Local;
    }
    // While the button stays down the walk follows the pointer (TickHeldMove); a refused click starts nothing, and a
    // Shift click is a single queued step.
    bHeldMove=!bQueue && Local.Order!=Before;
    ClearHeldCast();
    bHeldResume=false;
    HeldSentAt=GetWorld()->GetTimeSeconds();
    HeldPoint=GroundHit.ImpactPoint;
}

bool ULDNavigationComponent::PointerPosition(FVector2D& Out) const
{
#if WITH_DEV_AUTOMATION_TESTS
    if (DevPointer.IsSet())
    {
        Out=DevPointer.GetValue();
        return true;
    }
#endif
    const auto* PC=Controller();
    float X=0,Y=0;
    if (!PC || !PC->GetMousePosition(X,Y)) { return false; }
    Out=FVector2D(X,Y);
    return true;
}

bool ULDNavigationComponent::GroundUnderPointer(FHitResult& Out) const
{
    const auto* PC=Controller();
    FVector2D At;
    FVector Origin, Direction;
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    return PC && Registry && PointerPosition(At) && PC->DeprojectScreenPositionToWorld(At.X, At.Y, Origin, Direction)
        && Registry->TraceGround(Origin, Origin + Direction * 100000., Out);
}

bool ULDNavigationComponent::OwnBagUnderPointer(FVector& OutPoint) const
{
    const auto* PC = Controller();
    FVector2D Cursor;
    FVector Start, Direction;
    if (!PC || !GetWorld() || !PointerPosition(Cursor) || !PC->DeprojectScreenPositionToWorld(Cursor.X, Cursor.Y, Start, Direction))
    { return false; }
    // A seen own wall is picked where the pointer's ray crosses its middle height inside its plan (with a little slack), the
    // nearest one along the ray first; its proxy need not collide (the authority's own view leaves that to its blockers). A wall
    // follows the ground in segments (LDCreationGround::LineFeet, as its blocker does), so each segment is tried at its own
    // middle height and only inside its own slice of the wall.
    double Best = TNumericLimits<double>::Max();
    for (TActorIterator<ALDObservedProjectileProxy> It(GetWorld()); It; ++It)
    {
        FLDCreationFootprint Print;
        if (!It->IsOwnBag() || !It->ReadFootprint(Print) || FMath::IsNearlyZero(Direction.Z)) { continue; }
        const int32 Count = Print.HalfLengthCm > Print.HalfWidthCm ? LDCreationGround::SegmentsFor(Print.HalfLengthCm) : 1;
        TArray<FVector> Feet;
        if (Count > 1) { LDCreationGround::LineFeet(*GetWorld(), Print.Centre, Print.Along, Print.HalfLengthCm, Count, Feet); }
        else { Feet = {Print.Centre}; }
        const double Part = Print.HalfLengthCm * 2. / Count;
        for (int32 Index = 0; Index < Feet.Num(); ++Index)
        {
            const double Distance = (Feet[Index].Z + ALDCombatBagBlocker::HeightCm * .5 - Start.Z) / Direction.Z;
            const FVector At = Start + Direction * Distance;
            const double AlongAt = FVector2D::DotProduct(FVector2D(At.X - Print.Centre.X, At.Y - Print.Centre.Y), Print.Along);
            if (Distance <= 0. || Distance >= Best || (Count > 1 && FMath::Abs(AlongAt - (-Print.HalfLengthCm + Part * (Index + .5))) > Part * .5 + 25.)
                || !Print.Holds(FVector(At.X, At.Y, Feet[Index].Z), 25.)) { continue; }
            Best = Distance;
            OutPoint = FVector(At.X, At.Y, Feet[Index].Z);
        }
    }
    return Best < TNumericLimits<double>::Max();
}

ALDBreakableProp* ULDNavigationComponent::BreakableUnderPointer() const
{
    const auto* PC = Controller();
    const auto* Relay = PC ? PC->LocalView() : nullptr;
    FVector2D Cursor;
    FVector Start, Direction;
    if (!Relay || !PointerPosition(Cursor) || !PC->DeprojectScreenPositionToWorld(Cursor.X, Cursor.Y, Start, Direction))
    { return nullptr; }
    double Fraction = 0.;
    const FVector End = Start + Direction * 100000.;
    auto* Prop = ALDBreakableProp::FirstOnSegment(*GetWorld(), Start, End, 0., Fraction, true);
    if (!Prop || !PC->GetPawn()) { return nullptr; }
    const FVector Pawn = PC->GetPawn()->GetActorLocation();
    const FVector Edge = Prop->NearestSide(Pawn);
    if (!Relay->CoversAuthoredPoint(Edge + (Pawn-Edge).GetSafeNormal2D()*30.)) { return nullptr; }
    FHitResult Obstruction;
    if (GetWorld()->LineTraceSingleByChannel(Obstruction, Start, FMath::Lerp(Start, End, Fraction), ECC_GameTraceChannel2)
        && Obstruction.GetActor()!=Prop) { return nullptr; }
    return Prop;
}

bool ULDNavigationComponent::AimPoint(double FallbackPlaneZ, FVector& OutWorldPoint) const
{
    OutWorldPoint=FVector::ZeroVector;
    const auto* PC=Controller();
    if (!PC || !FMath::IsFinite(FallbackPlaneZ)) { return false; }
    FVector2D At;
    FVector Origin=FVector::ZeroVector, Direction=FVector::ZeroVector;
#if WITH_DEV_AUTOMATION_TESTS
    if (DevAimRay.IsSet())
    {
        Origin=DevAimRay->Key;
        Direction=DevAimRay->Value;
    }
    else
#endif
    if (!PointerPosition(At) || !PC->DeprojectScreenPositionToWorld(At.X, At.Y, Origin, Direction))
    {
        return false;
    }
    // Skills ignore heights: the aim is the walkable ground the cursor shows (walls, roofs and foliage are passed through),
    // so a body down or up a slope is aimed where it stands, not where the caster's own height plane meets the ray.
    FHitResult Ground;
    const auto* Registry=GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (Registry && Registry->TraceGround(Origin, Origin+Direction*100000., Ground))
    {
        OutWorldPoint=Ground.ImpactPoint;
        return true;
    }
    const APawn* Pawn=PC->GetPawn();
    const FVector Fwd=Pawn?Pawn->GetActorForwardVector():FVector::ZeroVector;
    const FVector Feet=Pawn?Pawn->GetActorLocation():FVector::ZeroVector;
    return LDOrderRules::IntersectElevationPlane(Origin, Direction, FallbackPlaneZ, Fwd, Feet, OutWorldPoint);
}

void ULDNavigationComponent::DevSetAimRay(const TOptional<TPair<FVector, FVector>>& Ray)
{
#if WITH_DEV_AUTOMATION_TESTS
    DevAimRay=Ray;
#else
    (void)Ray;
#endif
}

bool ULDNavigationComponent::ReadHovered(FGuid& OutHandle, uint32& OutEpoch) const
{
    OutHandle=Hovered;
    OutEpoch=HoveredEpoch;
    return Hovered.IsValid() && HoveredEpoch!=0;
}

void ULDNavigationComponent::DevSetPointer(const TOptional<FVector2D>& Value)
{
#if WITH_DEV_AUTOMATION_TESTS
    DevPointer=Value;
#endif
}

ALDPointerFeedback* ULDNavigationComponent::PointerFeedback() const { return Pointer.Get(); }

void ULDNavigationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (ALDPointerFeedback* Feedback=Pointer.Get()) { Feedback->Destroy(); }
    Pointer.Reset();
    ClearOutlines();
    Super::EndPlay(Reason);
}

ALDPointerFeedback* ULDNavigationComponent::EnsurePointer()
{
    if (ALDPointerFeedback* Existing=Pointer.Get()) { return Existing; }
    auto* PC=Controller();
    UWorld* World=GetWorld();
    if (!PC || !World || World->bIsTearingDown || !IsLocalOwner()) { return nullptr; }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags|=RF_Transient;
    auto* Spawned=World->SpawnActor<ALDPointerFeedback>(ALDPointerFeedback::StaticClass(),FTransform::Identity,Params);
    if (!Spawned)
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_POINTER_FEEDBACK_UNAVAILABLE The local pointer feedback could not be placed."));
        return nullptr;
    }
    Spawned->Bind(*PC);
    Pointer=Spawned;
    return Spawned;
}

bool ULDNavigationComponent::ProbeGround(const FVector& GroundCm, bool& bKnown, FVector* OutProjected) const
{
    bKnown=false;
    if (OutProjected) { *OutProjected=GroundCm; }
    if (GroundCm.ContainsNaN()) { return true; }
    FLDLegalGround To;
    ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
    FString Error;
    FLDCompletePath Path;
    const bool bPlanned = PlanFromBody(GroundCm, GroundSurfaceHint(), LDPathSteering::EGoal::Ground,
        Path, To, bKnown, Failure, Error);
    if (bPlanned && OutProjected) { *OutProjected = To.SurfaceCm; }
    return !bKnown || bPlanned;
}

// Hover: the visible unit a right click would attack gets the ring, read from the authorized frame only. The pointer is
// the plain arrow except while an order waits for its left click: a confirmed attack-move glows red, a confirmed active
// skill blue (LDCursor); hovering a unit never changes it.
void ULDNavigationComponent::TickPointer()
{
    auto* PC=Controller();
    if (!PC) { return; }
    Hovered.Invalidate();
    HoveredEpoch=0;
    EMouseCursor::Type Cursor=EMouseCursor::Default;
    ELDCombatEntry Armed=ELDCombatEntry::None;
    const bool bOverUI=PC->RootUI && PC->RootUI->PointerOverUI();
    if (PC->CanWorldCommand() && !bOverUI)
    {
        FGuid Candidate;
        uint32 CandidateEpoch=0;
        if (PC->ObservedNearPointer(12.,Candidate,CandidateEpoch))
        {
            FLDObservedUnitView View;
            const auto* Relay=PC->LocalView();
            if (Relay && Relay->ReadUnit(Candidate,CandidateEpoch,View)
                && !(View.Kind==ELDObservedUnitKind::Contender && View.ContenderId==PC->OwnerState.ContenderId))
            {
                Hovered=Candidate;
                HoveredEpoch=CandidateEpoch;
            }
            else if (PC->ObservedUnderPointer(Candidate,CandidateEpoch))
            {
                Hovered=Candidate;
                HoveredEpoch=CandidateEpoch;
            }
        }
        if (PC->IsAttackMoveArmed()) { Cursor=LDCursor::AttackAim; }
        else if (PC->ReadArmedCombatEntry(Armed) && PC->ShouldShowArmedPreview()) { Cursor=LDCursor::CastAim; }
        else if (Hovered.IsValid()) { Cursor=LDCursor::EnemySword; }
        else
        {
            const double RealNow=FPlatformTime::Seconds();
            FVector2D AtPx=FVector2D::ZeroVector;
            if (PointerPosition(AtPx) && RealNow-LastCursorProbeAt>=.12)
            {
                LastCursorProbeAt=RealNow;
                FHitResult GroundHit;
                if (!GroundUnderPointer(GroundHit)) { bCursorGroundBlocked=true; CursorProbedAt=-1.; }
                else
                {
                    // A point no route reaches directly is projected through many route searches (ProjectGroundGoal).
                    // The kept answer still lapses after a second: a movable obstacle (the capture fence) changes
                    // ground without changing the registered world.
                    const APawn* Pawn=PC->GetPawn();
                    const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
                    const FVector BodyAt=Pawn?Pawn->GetActorLocation():FVector::ZeroVector;
                    const FLDWorldRevision World=Registry?Registry->Revision():FLDWorldRevision();
                    // Asked again only when the pointer's ground moves to another 25 cm cell or the body to another 50 cm one.
                    const auto Cell=[](const FVector& At,double Size)
                    { return FIntVector(FMath::FloorToInt32(At.X/Size),FMath::FloorToInt32(At.Y/Size),FMath::FloorToInt32(At.Z/Size)); };
                    const FIntVector GroundCell=Cell(GroundHit.ImpactPoint,CursorGroundCellCm), BodyCell=Cell(BodyAt,CursorBodyCellCm);
                    const bool bSameQuestion=CursorProbedAt>=0. && RealNow-CursorProbedAt<1. && CursorProbePawn.Get()==Pawn
                        && CursorProbeGround==GroundCell && CursorProbeBody==BodyCell && !(CursorProbeWorld!=World);
                    if (!bSameQuestion)
                    {
                        bool bKnown=false;
                        const bool bReachable=ProbeGround(GroundHit.ImpactPoint,bKnown);
                        bCursorGroundBlocked=bKnown && !bReachable;
                        CursorProbeGround=GroundCell;
                        CursorProbeBody=BodyCell;
                        CursorProbePawn=Pawn;
                        CursorProbeWorld=World;
                        CursorProbedAt=RealNow;
                    }
                }
            }
            if (bCursorGroundBlocked) { Cursor=LDCursor::BlockedGround; }
        }
    }
    if (PC->CurrentMouseCursor!=Cursor)
    {
        PC->CurrentMouseCursor=Cursor;
        if (FSlateApplication::IsInitialized()) { FSlateApplication::Get().QueryCursor(); }
    }
    // The inspected unit keeps its selection ring while the current authorized frame still lists it.
    FLDObservedUnitView Inspected;
    const bool bInspected=PC->ReadInspected(Inspected);
    if (ALDPointerFeedback* Feedback=EnsurePointer())
    {
        Feedback->SetHover(Hovered,HoveredEpoch);
        Feedback->SetSelected(bInspected?Inspected.Handle:FGuid(),bInspected?Inspected.ObservationEpoch:0);
    }
}

void ULDNavigationComponent::ClearPointer()
{
    Hovered.Invalidate();
    HoveredEpoch=0;
    bHeldMove=false;
    if (auto* PC=Controller(); PC && PC->CurrentMouseCursor!=EMouseCursor::Default)
    {
        PC->CurrentMouseCursor=EMouseCursor::Default;
        if (FSlateApplication::IsInitialized()) { FSlateApplication::Get().QueryCursor(); }
    }
    if (ALDPointerFeedback* Feedback=Pointer.Get()) { Feedback->SetHover(FGuid(),0); Feedback->SetSelected(FGuid(),0); }
}

// The held move button: a new ground order toward the pointer at most 8 times a second and only after the pointer's
// ground point moved; ground the local route check already refuses is skipped quietly, so the walk keeps its last
// order. Every repeat is an ordinary order with a fresh identity.
void ULDNavigationComponent::TickHeldMove()
{
    if (!bHeldMove) { return; }
    auto* PC=Controller();
    const FKey Key=PC->BindingKey(TEXT("Navigate"));
    if (!Key.IsValid() || !PC->IsInputKeyDown(Key) || !PC->CanWorldCommand())
    {
        bHeldMove=false;
        return;
    }
    // A cast sent during the hold runs first (walk into reach, cast); once it ended, or a newer own order replaced
    // it, the walk follows the pointer again.
    const double Now=GetWorld()->GetTimeSeconds();
    if (HeldCastOrder.Order!=0)
    {
        // The cast order runs first (walk into reach, cast); a refused one leaves Local naming it with nothing pending.
        if (HeldCastOrder==Local && (bLocalPending || ClientActive==HeldCastOrder)) { return; }
        // Then every cast of this hold must have ended at Combat. A cast whose order ended without a Combat receipt is
        // given up once the body has shown no own windup for half a second.
        int64 NowMs=0;
        PC->ReadDemoAuthorityTimeMs(NowMs);
        if (LDCombatPreInput::IsWindingUp(PC->CombatView,NowMs)) { HeldCastQuietSince=-1.; return; }
        if (!HeldCastSequences.IsEmpty())
        {
            if (HeldCastQuietSince<0) { HeldCastQuietSince=Now; }
            if (Now-HeldCastQuietSince<.5) { return; }
        }
        ClearHeldCast();
        bHeldResume=true;
    }
    if (PC->RootUI && PC->RootUI->PointerOverUI()) { return; }
    FHitResult GroundHit;
    if (!GroundUnderPointer(GroundHit)) { return; }
    // The first order after a cast goes out even when the pointer never moved; later repeats need the usual shift.
    if (bHeldResume ? Now-HeldSentAt<LDOrderRules::HeldMoveRepeatSeconds
        : !LDOrderRules::ShouldRepeatHeldMove(Now,HeldSentAt,HeldPoint,GroundHit.ImpactPoint)) { return; }
    const FVector Goal=GroundHit.ImpactPoint;
    bool bKnown=false;
    const FName Hint=GroundSurfaceHint();
    if (Hint.IsNone() || (!ProbeGround(Goal,bKnown) && bKnown)) { return; }
    FLDSpatialOrderRequest Request;
    Request.Kind=ELDSpatialOrderKind::MoveGround;
    Request.GroundCm=Goal;
    Request.SurfaceHint=Hint;
    if (!SendOrder(Request,LDNavigationDetail::PendingText(Request.Kind)))
    {
        bHeldMove=false;
        return;
    }
    HeldSentAt=Now;
    HeldPoint=GroundHit.ImpactPoint;
    bHeldResume=false;
}

LDCameraMotion::FGlide ULDNavigationComponent::DeathGlideNow() const
{
    LDCameraMotion::FGlide Rest;
    Rest.bDone=true;
    return Glide.IsRunning() ? LDCameraMotion::GlideAt(FPlatformTime::Seconds()-Glide.StartedAt) : Rest;
}

void ULDNavigationComponent::TakeOverGlide()
{
    if (!Glide.IsRunning()) { return; }
    CameraCentre=FMath::Lerp(CameraCentre,Glide.AtCm,double(DeathGlideNow().Share));
    Glide.Stop();
}

void ULDNavigationComponent::ObserveSight(const ALDPlayerController& PC)
{
    const FLDOwnerState& Own=PC.OwnerState;
    const ALDWorldViewRelay* Relay=Own.LifePhase==ELDLifePhase::Alive ? PC.LocalView() : nullptr;
    const FLDObservedFrameRead Read=Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
    // Only a current frame of the own living body counts: a stale, late or dead view neither sees nor loses anyone.
    if (!Read.Frame || Read.Status!=ELDObservedViewStatus::Current || Read.Frame->MatchGeneration!=Own.Match
        || Read.Frame->ObserverLife!=Own.Life) { return; }
    TArray<LDSight::FSample,TInlineAllocator<8>> Seen;
    for (const FLDObservedUnitView& Unit : Read.Frame->Units)
    {
        if (Unit.Kind!=ELDObservedUnitKind::Contender || !Unit.ContenderId.IsValid() || Unit.ContenderId==Own.ContenderId) { continue; }
        LDSight::FSample& Sample=Seen.AddDefaulted_GetRef();
        Sample.Contender=Unit.ContenderId;
        Sample.Handle=Unit.Handle;
        if (!Relay->ReadPresentedLocation(Unit.Handle,Unit.ObservationEpoch,Sample.AtCm))
        { Sample.AtCm=FVector(Unit.FeetCm)+FVector(0.,0.,GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()); }
    }
    TArray<FGuid,TInlineAllocator<8>> Died;
    for (const FLDObservedUnitTermination& Each : Read.Frame->RecentTerminations) { Died.Add(Each.Handle); }
    Sight.Observe(Own.Match,Own.Life,FPlatformTime::Seconds(),Seen,Died);
}

void ULDNavigationComponent::UpdateDeliveryPull(const ALDPlayerController& PC,float Delta)
{
    const FLDOwnerState& Own=PC.OwnerState;
    const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
    bool bReading=false;
    if (Public && Own.LifePhase==ELDLifePhase::Alive && Own.ContenderId.IsValid() && Public->PublicMatch.Generation==Own.Match)
    {
        // The final's gate and the dock run the same read; one a rival holds still runs, it only stands still.
        bReading=Public->PublicMatch.Emblems.ContainsByPredicate([&Own](const FLDEmblemView& Emblem)
            { return Emblem.Carrier==Own.ContenderId && (Emblem.DeliverDueAtMs>0 || Emblem.bDeliverHeld); })
            || Public->PublicMatch.Objectives.ContainsByPredicate([&Own](const FLDObjectiveView& Goal)
            { return Goal.Phase==ELDObjectivePhase::Open && Goal.Carrier==Own.ContenderId && (Goal.DeliverDueAtMs>0 || Goal.bDeliverHeld); });
    }
    DeliveryProgress=LDCameraMotion::AdvanceDelivery(DeliveryProgress,bReading,Delta);
}

void ULDNavigationComponent::UpdateDeathGlide(const ALDPlayerController& PC,bool bDeathView)
{
    const double Now=FPlatformTime::Seconds();
    if (!bDeathView) { Glide.Stop(); DeathSeenAt=-1.; return; }
    const FLDOwnerState& Own=PC.OwnerState;
    if (DeathSeenAt<0.) { DeathSeenAt=Now; GlideZoom=PC.Controls ? PC.Controls->Zoom : 0.f; }
    if (Glide.IsRunning())
    {
        // Zooming is camera input too; a finished glide has already brought the camera home.
        if (PC.Controls && PC.Controls->Zoom!=GlideZoom) { TakeOverGlide(); }
        else if (DeathGlideNow().bDone) { Glide.Stop(); }
        return;
    }
    if (Glide.Answered(Own.Match,Own.Life)) { return; }
    constexpr double RecapWaitSeconds=1.5,SeenWithinSeconds=1.;
    const FLDDeathRecapView& Recap=PC.DeathRecap;
    if (Recap.Match!=Own.Match || Recap.Life!=Own.Life)
    {
        // The recap names the killer on the owner's own channel; without it in time the camera stays.
        if (Now-DeathSeenAt>RecapWaitSeconds) { Glide.Decline(Own.Match,Own.Life); }
        return;
    }
    const LDSight::FSeen* Killer=Recap.Killer.IsValid() && Recap.Killer!=Own.ContenderId
        ? Sight.VisibleAtEnd(Own.Match,Own.Life,Recap.Killer,DeathSeenAt,SeenWithinSeconds) : nullptr;
    const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
    // Not in view at the death: the camera does not move, so it gives no position away.
    if (!Killer || !Public || !Glide.Begin(Own.Match,Own.Life,Killer->AtCm,LDHUD::SeatOf(Public->DemoLobby,Recap.Killer),
        FMath::Max(DeathSeenAt,Now-LDCameraMotion::GlideWaitSeconds)))
    { Glide.Decline(Own.Match,Own.Life); }
}

void ULDNavigationComponent::PanTo(const FVector& Point)
{
    TakeOverGlide();
    // A camera the player placed himself this death is not taken away by a killer named later.
    if (const ALDPlayerController* PC=Controller(); PC && PC->IsAwaitingRespawn()) { Glide.Decline(PC->OwnerState.Match,PC->OwnerState.Life); }
    CameraCentre = FVector(Point.X, Point.Y, bCameraCentreKnown ? CameraCentre.Z : Point.Z);
    bFollowCamera = false;
    bCameraInitialized = bCameraCentreKnown = true;
}
void ULDNavigationComponent::PanCamera(const FVector2D& Axis, float Delta)
{
    if (!Axis.IsNearlyZero())
    {
        TakeOverGlide();
        if (const ALDPlayerController* Owner=Controller(); Owner && Owner->IsAwaitingRespawn())
        { Glide.Decline(Owner->OwnerState.Match,Owner->OwnerState.Life); }
        // The applied local camera speed (cm/s, UI settings); before settings apply, the setting's own default.
        const ALDPlayerController* PC=Controller();
        const float Speed=PC&&PC->Controls?PC->Controls->GetCameraPanCmPerSec():GetDefault<ULDControlSettings>()->GetCameraPanCmPerSec();
        CameraCentre+=FRotator(0,LDCamera::Yaw,0).RotateVector(FVector(Axis.Y,Axis.X,0))*Speed*LDCamera::PanDelta(Delta);
        bFollowCamera=false;
    }
}
void ULDNavigationComponent::Recenter(bool Held) { bRecenterHeld=Held; }
void ULDNavigationComponent::ToggleFollow() { bFollowCamera=!bFollowCamera; }
void ULDNavigationComponent::ClearOutlines()
{
    for (const FOutlined& Each : Outlined)
    {
        if (const ULDHumanoidVisualComponent* Body=Each.Body.Get()) { Body->WearOutline(nullptr); }
    }
    Outlined.Reset();
}

void ULDNavigationComponent::UpdateOutlines(const ALDPlayerController& PC, float Delta)
{
    constexpr int32 MaxOutlined=3;
    if (bOutlineRefused) { return; }
    const ALDWorldViewRelay* Relay=PC.LocalView();
    if (!Relay) { ClearOutlines(); return; }
    FGuid HoverHandle,LockHandle;
    uint32 HoverEpoch=0,LockEpoch=0;
    // Nobody is targeted from the ground: the outlines fade with the own death.
    const bool bAlive=PC.OwnerState.LifePhase==ELDLifePhase::Alive;
    const bool bHover=bAlive && ReadHovered(HoverHandle,HoverEpoch), bLock=bAlive && ReadRecentAttackTarget(LockHandle,LockEpoch);
    if (Outlined.IsEmpty() && !bHover && !bLock) { return; }
    const auto Track=[this](const FGuid& Handle,uint32 Epoch)
    {
        if (Outlined.ContainsByPredicate([&Handle,Epoch](const FOutlined& Each) { return Each.Track.Handle==Handle && Each.Epoch==Epoch; })
            || Outlined.Num()>=MaxOutlined) { return; }
        FOutlined& Added=Outlined.AddDefaulted_GetRef();
        Added.Track.Handle=Handle;
        Added.Epoch=Epoch;
    };
    if (bLock) { Track(LockHandle,LockEpoch); }
    if (bHover) { Track(HoverHandle,HoverEpoch); }
    const double Now=FPlatformTime::Seconds();
    int32 Width=0,Height=0;
    PC.GetViewportSize(Width,Height);
    FVector Eye;
    FRotator Facing;
    PC.GetPlayerViewPoint(Eye,Facing);
    const double Fov=PC.PlayerCameraManager?double(PC.PlayerCameraManager->GetFOVAngle()):90.;
    // Bodies that stop wearing one first: a proxy may already stand for another unit.
    for (int32 Index=Outlined.Num()-1; Index>=0; --Index)
    {
        FOutlined& Each=Outlined[Index];
        const ULDHumanoidVisualComponent* Body=Relay->ReadPresentedBody(Each.Track.Handle,Each.Epoch);
        const ULDHumanoidVisualComponent* Worn=Each.Body.Get();
        Each.Track.Step(bHover && Each.Track.Handle==HoverHandle && Each.Epoch==HoverEpoch,
            bLock && Each.Track.Handle==LockHandle && Each.Epoch==LockEpoch,Now,Delta);
        if (Worn && (Worn!=Body || !Each.Track.IsShown())) { Worn->WearOutline(nullptr); }
        Each.Body=Body;
        if (!Body || !Each.Track.IsShown()) { Outlined.RemoveAt(Index); }
    }
    const bool bBrawl=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
    for (FOutlined& Each : Outlined)
    {
        const ULDHumanoidVisualComponent* Body=Each.Body.Get();
        if (!Body) { continue; }
        if (Each.Paint==INDEX_NONE)
        {
            int32 Free=0;
            while (Outlined.ContainsByPredicate([Free](const FOutlined& Other) { return Other.Paint==Free; })) { ++Free; }
            if (!OutlinePaints.IsValidIndex(Free))
            {
                UMaterialInterface* Material=LoadObject<UMaterialInterface>(nullptr,LDHitVfx::OutlineMaterial,nullptr,LOAD_NoWarn|LOAD_Quiet);
                if (!Material)
                {
                    bOutlineRefused=true;
                    UE_LOG(LogLDNav, Error, TEXT("LD_BODY_OUTLINE_MATERIAL_MISSING %s; run ImportDemoArt.ps1 -Mode ImportVFX. Targets show no outline."),
                        LDHitVfx::OutlineMaterial);
                    ClearOutlines();
                    return;
                }
                OutlinePaints.Add(UMaterialInstanceDynamic::Create(Material,this));
                Free=OutlinePaints.Num()-1;
            }
            Each.Paint=Free;
        }
        UMaterialInstanceDynamic* Paint=OutlinePaints[Each.Paint];
        LDBodyOutline::FLook Look=LDBodyOutline::LookOf(Each.Track,Now);
        float LineShare=1.f;
        if (bBrawl)
        {
            // 淫人王: the one opponent is almost always the target, so a line in the seat's own ink names it and the body keeps
            // its colours (no red fill).
            const float White=Each.Track.Blink(Now);
            const uint8 Seat=Body->PaletteSlot();
            const FLinearColor Ink=LDBroadcast::SeatInk(Seat==MAX_uint8?0:Seat);
            Look.Glow=FMath::Lerp(FLinearColor(Ink.R*2.2f,Ink.G*2.2f,Ink.B*2.2f,1.f),FLinearColor(3.f,3.f,3.f,1.f),White);
            Look.Fill=0.f;
            LineShare=2.f/LDBodyOutline::LinePx;
        }
        Paint->SetVectorParameterValue(LDHitVfx::GlowParameter,Look.Glow);
        Paint->SetScalarParameterValue(LDHitVfx::FadeParameter,Look.Line);
        Paint->SetScalarParameterValue(LDHitVfx::FillParameter,Look.Fill);
        Paint->SetScalarParameterValue(LDHitVfx::OutlineWidthParameter,
            LineShare*float(LDBodyOutline::WidthCm(FVector::Dist(Eye,Body->GetComponentLocation()),Fov,Width)));
        Body->WearOutline(Paint);
    }
}

void ULDNavigationComponent::UpdateLocalCamera(float Delta)
{
    if (!Enabled() || !IsLocalOwner()) { return; }
    auto* PC=Controller();
    auto* Body=Cast<ALDCharacter>(PC->GetPawn());
    ObserveSight(*PC);
    UpdateDeliveryPull(*PC,Delta);
    UpdateOutlines(*PC,Delta);
    // Dead in the running match, the owner's waiting camera keeps this same camera state over the static map:
    // it pans and zooms, never follows anyone and never moves a body (MOVEMENT_INPUT_AND_CAMERA camera).
    ACameraActor* DeathView=!Body && bCameraCentreKnown && PC->IsAwaitingRespawn() && !PC->IsWatching()
        ? Cast<ACameraActor>(PC->GetViewTarget()) : nullptr;
    UpdateDeathGlide(*PC,DeathView!=nullptr);
    if (!Body && !DeathView) { return; }
    if (Body && !bCameraInitialized) { CameraCentre=Body->GetActorLocation(); bCameraInitialized=bCameraCentreKnown=true; }
    // 淫人王 frames the fight itself: both bodies and the ring, never a panned or followed point.
    ULDBrawlStage* Stage=ULDBrawlStage::Get(GetWorld());
    if (FVector Framed; Stage && Stage->Frame(*PC,Body,Delta,Framed))
    {
        CameraFollow.Reset();
        CameraCentre=Framed;
        if (Body) { Body->CameraArm->SetWorldLocation(CameraCentre); return; }
        const float Zoom=PC->Controls?PC->Controls->Zoom:GetDefault<ALDCharacter>()->CameraArm->TargetArmLength;
        DeathView->SetActorTransform(ALDCharacter::DefaultArmCameraPose(CameraCentre,Zoom*Stage->ArmFactor()));
        return;
    }
    if (PC->CanCameraCommand())
    {
        FVector2D Axis=PC->CameraPanAxis();
        // The screen edge still pans over the minimap until a map drag takes control.
        if (bEdgePan && (!PC->HUDUI || !PC->HUDUI->Minimap || !PC->HUDUI->Minimap->IsDragging())
            && !FApp::IsUnattended() && FSlateApplication::IsInitialized() && FSlateApplication::Get().IsActive()
            && (!PC->RootUI || !PC->RootUI->PointerOverUI(/*bAllowMinimapHover=*/true)) && !PC->ShouldShowArmedPreview())
        {
            // A HUD widget can consume mouse moves before the viewport updates its cached cursor position.
            const FGeometry Viewport=UWidgetLayoutLibrary::GetViewportWidgetGeometry(PC);
            const FVector2D Size=Viewport.GetLocalSize();
            int32 Width=0,Height=0;
            PC->GetViewportSize(Width,Height);
            if (Size.X>0 && Size.Y>0 && Width>0 && Height>0 && FSlateApplication::Get().IsMouseAttached())
            {
                const FVector2D Mouse=Viewport.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
                const FVector2D Pixels=Mouse/Size*FVector2D(Width,Height);
                if (Pixels.X>=0 && Pixels.Y>=0 && Pixels.X<Width && Pixels.Y<Height)
                {
                    Axis.X+=(Pixels.X>=Width-8?1:0)-(Pixels.X<8?1:0);
                    Axis.Y+=(Pixels.Y<8?1:0)-(Pixels.Y>=Height-8?1:0);
                }
            }
        }
        PanCamera(Axis.GetClampedToMaxSize(1),Delta);
    }
    const bool bFollowingBody = Body && (bFollowCamera || bRecenterHeld);
    // 追镜: the continuous follow (the follow camera on) catches up with a blink or dash instead of jumping; a recenter, the
    // first frame of a body or any frame not following snaps and starts the follow afresh.
    if (bFollowingBody && bFollowCamera && !bRecenterHeld) { CameraCentre=CameraFollow.Step(Body->PresentedLocation(),Delta); }
    else
    {
        CameraFollow.Reset();
        if (bFollowingBody) { CameraCentre=Body->PresentedLocation(); }
    }
    const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
    const auto* Geometry=Registry?Registry->GetGeometry():nullptr;
    FVector Min,Max;
    FString Error;
    if (!Geometry || Geometry->Surfaces.Num()!=1 || !Geometry->Surfaces[0].MinCm.ToVector(Min,Error)
        || !Geometry->Surfaces[0].MaxCm.ToVector(Max,Error))
    {
        UE_LOG(LogLDNav, Error, TEXT("LD_CAMERA_WORLD_UNAVAILABLE %s"), *Error);
        return;
    }
    CameraCentre.X=FMath::Clamp(CameraCentre.X,Min.X,Max.X);
    CameraCentre.Y=FMath::Clamp(CameraCentre.Y,Min.Y,Max.Y);
    FVector Ground;
    if (!bFollowingBody && Registry->ResolveWalkableGround(FVector2D(CameraCentre), Ground, nullptr, false))
    {
        const auto* Capsule = (Body ? Body : GetDefault<ALDCharacter>())->GetCapsuleComponent();
        const double TargetZ = Ground.Z + Capsule->GetScaledCapsuleHalfHeight()
            + (UCharacterMovementComponent::MIN_FLOOR_DIST + UCharacterMovementComponent::MAX_FLOOR_DIST) * .5;
        CameraCentre.Z = LDCamera::TrackGroundHeight(CameraCentre.Z, TargetZ, Delta);
    }
    if (Body)
    {
        Body->CameraArm->SetWorldLocation(CameraCentre);
        return;
    }
    // The applied zoom preference is the death camera's arm length; the next body starts from the same value.
    const float ArmLength=PC->Controls?PC->Controls->Zoom:GetDefault<ALDCharacter>()->CameraArm->TargetArmLength;
    const FVector Shown=Glide.IsRunning() ? FMath::Lerp(CameraCentre,Glide.AtCm,double(DeathGlideNow().Share)) : CameraCentre;
    DeathView->SetActorTransform(ALDCharacter::DefaultArmCameraPose(Shown,ArmLength*DeliveryArm()));
}
