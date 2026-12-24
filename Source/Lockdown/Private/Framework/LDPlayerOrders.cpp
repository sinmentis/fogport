#include "Framework/LDPlayerController.h"
#include "Audio/LDAudioFeel.h"
#include "World/LDBreakableProp.h"
#include "Core/LDLog.h"
#include "Framework/LDGameMode.h"
#include "Character/LDCharacter.h"
#include "Character/LDModelPicking.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatPreInput.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameInstance.h"
#include "Navigation/LDNavigationComponent.h"
#include "Navigation/LDOrderRules.h"
#include "UI/LDControlSettings.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"

namespace LDPlayerOrdersDetail
{
    const FLDCombatEntryView* FindEntry(const FLDCombatOwnerView& View, ELDCombatEntry Entry)
    { return View.Entries.FindByPredicate([Entry](const FLDCombatEntryView& Row) { return Row.Entry==Entry; }); }

    bool IsArmedMode(ELDDemoTargetMode Mode)
    {
        return Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile
            || Mode==ELDDemoTargetMode::DirectionDash || Mode==ELDDemoTargetMode::GroundPoint || Mode==ELDDemoTargetMode::DirectionCone
            || Mode==ELDDemoTargetMode::DirectionLine;
    }
}

void ALDPlayerController::ActivateCombatEntry(ELDCombatEntry Entry, const FLDCombatTarget* PressAim, const FVector* AimCm)
{
    // The full world-command gate: under the menu, Settings, a child confirmation or a text edit no entry arms or
    // sends (MOVEMENT_INPUT_AND_CAMERA input ownership); the root already cancelled any older preview.
    if (!IsLocalController() || !LDCombatPreInput::IsDirectEntry(Entry) || !CanWorldCommand()) { return; }
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
    // An entry whose source does not resolve reports Self (0) and is sent as is for the server's explicit refusal.
    const bool bHeld=View && !View->DefinitionId.IsNone();
    const ELDDemoTargetMode Mode=bHeld?ELDDemoTargetMode(View->TargetMode):ELDDemoTargetMode::Self;
    if (bHeld && LDPlayerOrdersDetail::IsArmedMode(Mode))
    {
        // The D dash goes toward the pointer at once without dropping any overlapping unreleased QuickCast Q/W/E hold,
        // while clearing any stale unheld manual aim.
        if (LDCombatPreInput::FiresOnPress(Entry))
        {
            const ELDCombatEntry PreviousHeldArmed=IsQuickCastHolding(ArmedEntry)?ArmedEntry:ELDCombatEntry::None;
            bAttackMoveArmed=false;
            ArmedEntry=Entry;
            if (PressAim) { ConfirmArmedEntry(*PressAim,AimCm); }
            else { ConfirmArmedCombat(); }
            if (PreviousHeldArmed!=ELDCombatEntry::None && IsQuickCastHolding(PreviousHeldArmed))
            {
                ArmedEntry=PreviousHeldArmed;
            }
            else
            {
                SyncArmedEntryFromQuickCastHolds();
            }
            return;
        }
        bAttackMoveArmed=false;
        ClearQuickCastHold(Entry);
        if (ArmedEntry!=Entry) { UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT armed entry=%u"),uint32(Entry)); }
        ArmedEntry=Entry;
        return;
    }
    // Self, an empty slot or gear without an active still reaches the server: the attempt is judged there
    // and an admitted aggressive intent ends protection even when it is rejected. Clear only this entry's hold and any
    // unheld manual aim while preserving overlapping unreleased QuickCast holds on other entries.
    ClearQuickCastHold(Entry);
    SyncArmedEntryFromQuickCastHolds();
    FLDCombatTarget Aim;
    Aim.Kind=bHeld && Mode==ELDDemoTargetMode::Self?ELDCombatTargetKind::Self:ELDCombatTargetKind::Missing;
    // A self skill carries the pointer's heading at the press: a dash card on it heads there (or straight away from it),
    // never along whatever way the body happens to face mid-walk.
    if (Aim.Kind==ELDCombatTargetKind::Self) { Aim.Direction=PointerHeading(); }
    SendCombatAction(Entry,Aim,IsQueueModifierDown());
}

int32 ALDPlayerController::QuickCastSlotIndex(ELDCombatEntry Entry)
{
    switch (Entry)
    {
    case ELDCombatEntry::Q: return 0;
    case ELDCombatEntry::W: return 1;
    case ELDCombatEntry::E: return 2;
    default: return INDEX_NONE;
    }
}

bool ALDPlayerController::IsQuickCastHolding(ELDCombatEntry Entry, double* OutPressSec) const
{
    const int32 Index=QuickCastSlotIndex(Entry);
    if (Index==INDEX_NONE || !QuickCastHolds[Index].bHolding) { return false; }
    if (OutPressSec) { *OutPressSec=QuickCastHolds[Index].PressSec; }
    return true;
}

bool ALDPlayerController::HasAnyQuickCastHold() const
{
    return QuickCastHolds[0].bHolding || QuickCastHolds[1].bHolding || QuickCastHolds[2].bHolding;
}

void ALDPlayerController::ClearQuickCastHold(ELDCombatEntry Entry)
{
    const int32 Index=QuickCastSlotIndex(Entry);
    if (Index!=INDEX_NONE) { QuickCastHolds[Index]={}; }
}

bool ALDPlayerController::CancelQuickCastHolds(bool bShownOnly)
{
    static constexpr ELDCombatEntry SlotEntries[3]={ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E};
    bool bCancelledQuickHold=false;
    for (int32 Index=0; Index<3; ++Index)
    {
        // As League's quick cast with indicator: S and Esc cancel a hold of any length; a right click cancels only an aim the
        // player already sees, so a walk click right after a tap (before its indicator shows) walks and the tap still casts.
        if (!QuickCastHolds[Index].bHolding) { continue; }
        if (bShownOnly && QuickCastClockSeconds()-QuickCastHolds[Index].PressSec<QuickCastHoldPreviewSeconds) { continue; }
        const ELDCombatEntry Entry=SlotEntries[Index];
        QuickCastHolds[Index]={};
        LineAnchors[Index].Reset();
        LineUnits[Index].Reset();
        UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT armed-cancelled entry=%u"),uint32(Entry));
        ArmedCancelEntry=Entry;
        ++ArmedCancelSerial;
        bCancelledQuickHold=true;
    }
    if (ArmedEntry!=ELDCombatEntry::None && !IsQuickCastHolding(ArmedEntry))
    {
        if (!bCancelledQuickHold)
        {
            UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT armed-cancelled entry=%u"),uint32(ArmedEntry));
            ArmedCancelEntry=ArmedEntry;
            ++ArmedCancelSerial;
        }
    }
    SyncArmedEntryFromQuickCastHolds();
    return bCancelledQuickHold;
}

void ALDPlayerController::ClearAllQuickCastHolds()
{
    QuickCastHolds[0]={};
    QuickCastHolds[1]={};
    QuickCastHolds[2]={};
}

void ALDPlayerController::SyncArmedEntryFromQuickCastHolds()
{
    static constexpr ELDCombatEntry Entries[3]={ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E};
    ELDCombatEntry Newest=ELDCombatEntry::None;
    double NewestPressSec=-1.;
    for (int32 Index=0; Index<3; ++Index)
    {
        if (QuickCastHolds[Index].bHolding && QuickCastHolds[Index].PressSec>=NewestPressSec)
        {
            NewestPressSec=QuickCastHolds[Index].PressSec;
            Newest=Entries[Index];
        }
    }
    bAttackMoveArmed=false;
    ArmedEntry=Newest;
}

double ALDPlayerController::QuickCastClockSeconds() const
{
    return QuickCastTestClockSec>=0. ? QuickCastTestClockSec : FPlatformTime::Seconds();
}

bool ALDPlayerController::ShouldShowArmedPreview() const
{
    if (bAttackMoveArmed) { return true; }
    if (ArmedEntry==ELDCombatEntry::None) { return false; }
    double PressSec=0.;
    if (!IsQuickCastHolding(ArmedEntry,&PressSec)) { return true; }
    return (QuickCastClockSeconds()-PressSec)>=QuickCastHoldPreviewSeconds;
}

void ALDPlayerController::ExecuteQuickCastAim(ELDCombatEntry Entry)
{
    if (!IsLocalController() || !LDCombatPreInput::IsDirectEntry(Entry) || !CanWorldCommand())
    {
        CancelArmedCombat();
        return;
    }
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
    const bool bHeld=View && !View->DefinitionId.IsNone();
    const ELDDemoTargetMode Mode=bHeld?ELDDemoTargetMode(View->TargetMode):ELDDemoTargetMode::Self;
    if (!bHeld || !LDPlayerOrdersDetail::IsArmedMode(Mode))
    {
        ActivateCombatEntry(Entry);
        return;
    }
    ArmedEntry=Entry;
    if (Mode==ELDDemoTargetMode::Unit)
    {
        // A locked wall or tape whose press pinned a body keeps that body and its drag (ConfirmArmedCombat); others snap.
        if (const int32 Slot=QuickCastSlotIndex(Entry); Slot!=INDEX_NONE && LineUnits[Slot].IsSet())
        {
            ConfirmArmedCombat();
            return;
        }
        FLDCombatTarget Aim;
        bool bRecent=false;
        if (ResolveQuickCastUnit(Aim.Observed,Aim.ObservationEpoch,&bRecent))
        {
            if (bRecent) { UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT quick-cast-recent-target entry=%u"),uint32(Entry)); }
            Aim.Kind=ELDCombatTargetKind::Unit;
            ConfirmArmedEntry(Aim);
        }
        else if (const auto* Prop = Navigation ? Navigation->BreakableUnderPointer() : nullptr)
        {
            Aim.Kind=ELDCombatTargetKind::Prop;
            Aim.Point=Prop->AttackPoint();
            ConfirmArmedEntry(Aim);
        }
        else
        {
            // Nothing is sent: the slot shakes and the HUD says why (LDHUD NoTargetSerial).
            UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT quick-cast-no-target entry=%u"),uint32(Entry));
            ClearQuickCastHold(Entry);
            ArmedCancelEntry=Entry;
            ++ArmedCancelSerial;
            ++NoTargetSerial;
            SyncArmedEntryFromQuickCastHolds();
        }
        return;
    }
    ConfirmArmedCombat();
}

// Shift is no mapped action, so the player input's key state may never see it; Slate's modifier state is the fallback.
bool ALDPlayerController::IsQueueModifierDown() const
{
    if (!IsLocalController()) { return false; }
    if (IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)) { return true; }
    return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown();
}

bool ALDPlayerController::ReadArmedCombatEntry(ELDCombatEntry& Out) const
{
    Out=ArmedEntry;
    return ArmedEntry!=ELDCombatEntry::None;
}

void ALDPlayerController::ArmAttackMove()
{
    if (!IsLocalController() || !CanWorldCommand()) { return; }
    ArmedEntry=ELDCombatEntry::None;
    ClearAllQuickCastHolds();
    bAttackMoveArmed=true;
}

bool ALDPlayerController::ClearArmedAim()
{
    const bool bWasArmed=bAttackMoveArmed || ArmedEntry!=ELDCombatEntry::None || HasAnyQuickCastHold();
    bAttackMoveArmed=false;
    ArmedEntry=ELDCombatEntry::None;
    for (TOptional<FVector>& Anchor : LineAnchors) { Anchor.Reset(); }
    for (TOptional<FLineUnit>& Unit : LineUnits) { Unit.Reset(); }
    ClearAllQuickCastHolds();
    return bWasArmed;
}

bool ALDPlayerController::CancelArmedCombat()
{
    // A real cancel: S, Escape, a menu, a move order, a new life or source revision.
    if (ArmedEntry!=ELDCombatEntry::None)
    {
        UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT armed-cancelled entry=%u"),uint32(ArmedEntry));
        ArmedCancelEntry=ArmedEntry;
        ++ArmedCancelSerial;
    }
    return ClearArmedAim();
}

bool ALDPlayerController::ConfirmArmedCombat()
{
    if (bAttackMoveArmed)
    {
        ClearArmedAim();
        if (!IsLocalController() || !CanWorldCommand()) { return true; }
        FHitResult GroundHit;
        const bool bQueue=IsQueueModifierDown();
        // A click on an attackable visible unit attacks it exactly like a right click (2026-11-07 decision); anywhere else
        // is an attack-move. The pick is the right click's (and the hover ring's) pointer pick.
        FGuid Handle;
        uint32 Epoch=0;
        const bool bUnit=ObservedUnderPointer(Handle,Epoch);
        if (LDOrderRules::AttackConfirmKind(bUnit)==ELDSpatialOrderKind::AttackUnit)
        {
            Navigation->AttackUnit(Handle,Epoch,bQueue);
            return true;
        }
        // A confirmation without ground is still a normalized aggressive intent; the server rejects it explicitly.
        if (Navigation->GroundUnderPointer(GroundHit))
        { Navigation->AttackMove(GroundHit.ImpactPoint,Navigation->GroundSurfaceHint(),bQueue); }
        else { Navigation->AttackMove(FVector::ZeroVector,NAME_None,bQueue); }
        return true;
    }
    if (ArmedEntry==ELDCombatEntry::None) { return false; }
    // A missing or unresolved aim still confirms: the server rejects it explicitly.
    FLDCombatTarget Aim;
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,ArmedEntry):nullptr;
    const ELDDemoTargetMode Mode=View?ELDDemoTargetMode(View->TargetMode):ELDDemoTargetMode::Self;
    if (!IsLocalController() || !CanWorldCommand()) { return ConfirmArmedEntry(Aim); }
    if (Mode==ELDDemoTargetMode::Unit)
    {
        FGuid Handle;
        uint32 Epoch=0;
        // A dragged locked wall or tape keeps the body its press pinned; the drag from there to the pointer is its line.
        FVector Anchor=FVector::ZeroVector;
        const int32 Slot=QuickCastSlotIndex(ArmedEntry);
        if (Slot!=INDEX_NONE && LineUnits[Slot].IsSet() && ReadLineAnchor(Anchor))
        {
            Aim.Kind=ELDCombatTargetKind::Unit;
            Aim.Observed=LineUnits[Slot]->Handle;
            Aim.ObservationEpoch=LineUnits[Slot]->Epoch;
            const auto* Body=Cast<ALDCharacter>(GetPawn());
            FVector Pointer=FVector::ZeroVector;
            if (Body && Navigation && Navigation->AimPoint(Body->GetActorLocation().Z-Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(),Pointer))
            {
                const FVector Drag(Pointer.X-Anchor.X,Pointer.Y-Anchor.Y,0.);
                if (Drag.Size2D()>=LineDragDeadzoneCm) { Aim.Direction=Drag.GetSafeNormal2D(); }
            }
            ClearLineAnchor(ArmedEntry);
        }
        else if (ObservedUnderPointer(Handle,Epoch))
        {
            Aim.Kind=ELDCombatTargetKind::Unit;
            Aim.Observed=Handle;
            Aim.ObservationEpoch=Epoch;
        }
        else if (const auto* Prop = Navigation ? Navigation->BreakableUnderPointer() : nullptr)
        {
            Aim.Kind=ELDCombatTargetKind::Prop;
            Aim.Point=Prop->AttackPoint();
        }
        else if (Navigation && Navigation->ReadRecentAttackTarget(Handle,Epoch))
        {
            Aim.Kind=ELDCombatTargetKind::Unit;
            Aim.Observed=Handle;
            Aim.ObservationEpoch=Epoch;
        }
    }
    else if (Mode==ELDDemoTargetMode::DirectionProjectile || Mode==ELDDemoTargetMode::DirectionDash || Mode==ELDDemoTargetMode::DirectionCone
        || Mode==ELDDemoTargetMode::DirectionLine)
    {
        // Skills ignore heights: aim at the walkable ground under the cursor (walls, roofs and foliage never deflect it),
        // else the caster's foot elevation plane; within 8 cm of Foot fall back to ActorForward.
        const auto* Body=Cast<ALDCharacter>(GetPawn());
        if (Body && Navigation)
        {
            const FVector Foot=Body->GetActorLocation()-FVector(0,0,Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            FVector AimWorldPoint=FVector::ZeroVector;
            if (Navigation->AimPoint(Foot.Z,AimWorldPoint))
            {
                const FVector Direction=LDOrderRules::ResolveElevationAimDirection(Foot,AimWorldPoint,Body->GetActorForwardVector());
                Aim.Kind=ELDCombatTargetKind::Direction;
                Aim.Direction=Direction;
                const FVector Point=FVector::DistSquared2D(AimWorldPoint,Foot)>=FMath::Square(LDOrderRules::AimDeadzoneCm)
                    ?AimWorldPoint:(Foot+Direction*200.);
                return ConfirmArmedEntry(Aim,&Point);
            }
        }
    }
    else if (Mode==ELDDemoTargetMode::GroundPoint)
    {
        // The walkable ground under the cursor (never a wall top or roof), else the caster's elevation plane; bodiless,
        // the ground under the pointer.
        const auto* Body=Cast<ALDCharacter>(GetPawn());
        FVector AimWorldPoint=FVector::ZeroVector;
        const bool bAimed=Body && Navigation && Navigation->AimPoint(
            Body->GetActorLocation().Z-Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(),AimWorldPoint);
        // A dragged release lands where its press pinned it; the drag from there to the pointer is the line it lays along.
        FVector Anchor=FVector::ZeroVector;
        if (ReadLineAnchor(Anchor))
        {
            Aim.Kind=ELDCombatTargetKind::Point;
            Aim.Point=Anchor;
            const FVector Drag(AimWorldPoint.X-Anchor.X,AimWorldPoint.Y-Anchor.Y,0.);
            if (bAimed && Drag.Size2D()>=LineDragDeadzoneCm) { Aim.Direction=Drag.GetSafeNormal2D(); }
            ClearLineAnchor(ArmedEntry);
        }
        else if (bAimed)
        {
            Aim.Kind=ELDCombatTargetKind::Point;
            Aim.Point=AimWorldPoint;
        }
        else
        {
            FHitResult GroundHit;
            if (Navigation && Navigation->GroundUnderPointer(GroundHit))
            {
                Aim.Kind=ELDCombatTargetKind::Point;
                Aim.Point=GroundHit.ImpactPoint;
            }
        }
    }
    return ConfirmArmedEntry(Aim);
}

bool ALDPlayerController::ConfirmArmedEntry(const FLDCombatTarget& Aim, const FVector* AimCm)
{
    const ELDCombatEntry Entry=ArmedEntry;
    if (Entry==ELDCombatEntry::None) { return false; }
    ClearQuickCastHold(Entry);
    SyncArmedEntryFromQuickCastHolds();
    if (!IsLocalController() || !CanWorldCommand()) { return true; }
    SendCombatAction(Entry,Aim,IsQueueModifierDown(),AimCm);
    return true;
}

FVector ALDPlayerController::PointerHeading() const
{
    const auto* Body=Cast<ALDCharacter>(GetPawn());
    FHitResult Ground;
    if (!Body || !Navigation || !Navigation->GroundUnderPointer(Ground)) { return FVector::ZeroVector; }
    const FVector Planar(Ground.ImpactPoint.X-Body->GetActorLocation().X,Ground.ImpactPoint.Y-Body->GetActorLocation().Y,0);
    return Planar.SizeSquared()>=FMath::Square(LDOrderRules::AimDeadzoneCm) ? Planar.GetSafeNormal() : FVector::ZeroVector;
}

void ALDPlayerController::StopCombatAndOrders()
{
    // S is a new world command: the menu, Settings, a child confirmation, a text edit or an unreleased key keeps it
    // from the world, so it never stops the accepted order those leave running (MOVEMENT_INPUT_AND_CAMERA input ownership).
    if (IsWorldInputSuppressed()) { return; }
    // S0: S while a skill key is held cancels that press (its release then casts nothing), with the cancel tick.
    if (HasAnyQuickCastHold() && CancelQuickCastHolds()) { LDAudioFeel::AimCancel(*this); }
    CancelArmedCombat();
    QueuedCombat={};
    Navigation->Stop();
    // Cancels every Direct request issued so far, including ones the server has not received yet.
    if (!IsLocalController() || NextDirectSequence==0 || OwnerState.LifePhase!=ELDLifePhase::Alive) { return; }
    FLDCombatCancelRequest Request;
    Request.Generation=OwnerState.Match;
    Request.Life=OwnerState.Life;
    Request.ThroughDirectSequence=NextDirectSequence;
    ServerCancelCombatAction(Request);
}

void ALDPlayerController::PostIntentNotice(const FString& Text)
{
    if (Text.IsEmpty() || !IsLocalController()) { return; }
    if (IntentFeedbackSerial==MAX_uint32)
    {
        UE_LOG(LogLDCombat,Error,TEXT("LD_INTENT_FEEDBACK_EXHAUSTED"));
        return;
    }
    ++IntentFeedbackSerial;
    IntentFeedback=Text;
}

void ALDPlayerController::SendCombatAction(ELDCombatEntry Entry, const FLDCombatTarget& Aim, bool bQueue, const FVector* AimCm)
{
    if (!IsLocalController()) { return; }
    // blink_back: inside its window a cooling key with no ready charge dashes back, so the press goes out at once (the same
    // receipt and sequence as any direct press) instead of walking into the skill's reach first.
    if (!bQueue && CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life)
    {
        int64 NowMs=0;
        const FLDCombatEntryView* View=LDPlayerOrdersDetail::FindEntry(CombatView,Entry);
        const bool bClock=View && ReadDemoAuthorityTimeMs(NowMs);
        if (bClock && View->BlinkUntilMs>NowMs && View->ReadyAtMs>NowMs
            && LDCombatSourceRules::ChargesReady(View->ReadyAtMs,NowMs,FMath::Max<int32>(View->Charges,1),View->CooldownMs)<=0)
        {
            QueuedCombat={};
            SendCombatNow(Entry,Aim);
            return;
        }
    }
    // A unit-target cast is an order (2026-11-06 decision): the body walks into the skill's reach and casts there, and
    // the server waits out the own windup itself, so it is never held as pre-input.
    if (Aim.Kind==ELDCombatTargetKind::Unit)
    {
        QueuedCombat={};
        FLDCombatActionRequest Request;
        if (!NextCombatRequest(Entry,Aim,Request)) { return; }
        UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT cast-order match=%u life=%u sequence=%llu entry=%u queue=%d"),
            Request.Generation,Request.Life,Request.DirectSequence,uint32(Entry),bQueue?1:0);
        Navigation->CastAtUnit(Request,bQueue);
        return;
    }
    // A ground-point or projectile skill aimed at a ground point is an order too: the body walks until the point lies
    // within the skill's reach, then casts at it (2026-11-06 decision). Dashes keep firing at once.
    {
        const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
        const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
        const ELDDemoTargetMode Mode=View?ELDDemoTargetMode(View->TargetMode):ELDDemoTargetMode::Self;
        const FVector Point=Aim.Kind==ELDCombatTargetKind::Point?FVector(Aim.Point):AimCm?*AimCm:FVector::ZeroVector;
        const bool bPointCast=(Mode==ELDDemoTargetMode::GroundPoint && Aim.Kind==ELDCombatTargetKind::Point)
            || ((Mode==ELDDemoTargetMode::DirectionProjectile || Mode==ELDDemoTargetMode::DirectionCone
                    || Mode==ELDDemoTargetMode::DirectionLine)
                && Aim.Kind==ELDCombatTargetKind::Direction && AimCm);
        if (bPointCast)
        {
            QueuedCombat={};
            FLDCombatActionRequest Request;
            if (!NextCombatRequest(Entry,Aim,Request)) { return; }
            UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT point-cast-order match=%u life=%u sequence=%llu entry=%u queue=%d"),
                Request.Generation,Request.Life,Request.DirectSequence,uint32(Entry),bQueue?1:0);
            if (Mode==ELDDemoTargetMode::GroundPoint) { LastGroundCast={Request.DirectSequence,Entry,Point}; }
            Navigation->CastAtPoint(Request,Point,bQueue);
            return;
        }
    }
    if (bQueue)
    {
        // The shift queue waits for its own turn on the server, so a queued press is never held as pre-input; it
        // replaces a held one like any newer press.
        QueuedCombat={};
        FLDCombatActionRequest Request;
        if (!NextCombatRequest(Entry,Aim,Request)) { return; }
        UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT queued-step match=%u life=%u sequence=%llu entry=%u target=%u"),
            Request.Generation,Request.Life,Request.DirectSequence,uint32(Entry),uint32(Aim.Kind));
        Navigation->QueueCombatAction(Request,Aim.Kind==ELDCombatTargetKind::Direction?AimCm:nullptr);
        return;
    }
    // Issue #329 §3.2: send Direct presses immediately to the server's unified 2-step 450ms FIFO pre-input queue
    // so mixed Direct / Unit / GroundPoint combinations preserve every press in exact arrival order.
    QueuedCombat={};
    SendCombatNow(Entry,Aim);
}

// The held press goes out as an ordinary Direct request (fresh sequence, current source revision) once the own windup
// ended; a new life or match, suppressed input or an expired hold drops it.
void ALDPlayerController::FlushQueuedCombat()
{
    if (QueuedCombat.Entry==ELDCombatEntry::None) { return; }
    if (QueuedCombat.Match!=OwnerState.Match || QueuedCombat.Life!=OwnerState.Life || !CanWorldCommand())
    {
        QueuedCombat={};
        return;
    }
    if (QueuedCombat.SourceRevision!=CombatView.SourceRevision)
    {
        QueuedCombat={};
        PostIntentNotice(TEXT("技能或装备已变化，预输入已取消"));
        return;
    }
    if (FPlatformTime::Seconds()-QueuedCombat.QueuedAt>LDCombatPreInput::HoldSeconds)
    {
        // An expired pre-input is dropped silently: the slot's cooldown already shows why it did not fire.
        QueuedCombat={};
        return;
    }
    int64 NowMs=0;
    ReadDemoAuthorityTimeMs(NowMs);
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    if (bCurrentView && LDCombatPreInput::IsWindingUp(CombatView,NowMs)) { return; }
    const FQueuedCombat Held=QueuedCombat;
    QueuedCombat={};
    SendCombatNow(Held.Entry,Held.Aim);
}

bool ALDPlayerController::NextCombatRequest(ELDCombatEntry Entry, const FLDCombatTarget& Aim, FLDCombatActionRequest& Request)
{
    if (NextDirectSequence==MAX_uint64)
    {
        PostIntentNotice(TEXT("技能请求编号已用尽，无法再发送"));
        return false;
    }
    Request={};
    Request.Generation=OwnerState.Match;
    Request.Life=OwnerState.Life;
    Request.DirectSequence=++NextDirectSequence;
    Request.Entry=Entry;
    Request.Target=Aim;
    Request.Target.ServerBody={};
    Request.ExpectedSourceRevision=CombatView.SourceRevision;
    if (auto* GI=Cast<ULDGameInstance>(GetGameInstance()))
    {
        GI->NoteCrashCommand(*FString::Printf(TEXT("CombatEntry=%u Kind=%u Seq=%llu"),
            uint32(Entry),uint32(Aim.Kind),Request.DirectSequence));
    }
    return true;
}

bool ALDPlayerController::LoadRuntimeContent()
{
    if (!bRuntimeContentTried)
    {
        bRuntimeContentTried=true;
        FString Error;
        if (!LDDemoEntry::LoadRuntimeContent(RuntimeContent,Error)) { RuntimeContent.Reset(); }
    }
    return RuntimeContent.IsValid();
}

double ALDPlayerController::LineAimLengthCm(ELDCombatEntry Entry) const
{
    double Wall=0., Tape=0.;
    const ELDDemoTargetMode Mode=ReadLineLengths(Entry,Wall,Tape);
    if (Mode!=ELDDemoTargetMode::GroundPoint && Mode!=ELDDemoTargetMode::Unit) { return 0.; }
    // Mechanics phase 2: a spring trap's launch and a standing board's face are set by the same drag.
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
    const double Placed=View ? double(FMath::Max(View->TrapLaunchCm,View->BoardWidthCm)) : 0.;
    return FMath::Max(FMath::Max(Wall,Tape),Placed);
}

ELDDemoTargetMode ALDPlayerController::ReadLineLengths(ELDCombatEntry Entry, double& OutWallCm, double& OutTapeCm) const
{
    OutWallCm=OutTapeCm=0.;
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
    if (!View || View->DefinitionId.IsNone()) { return ELDDemoTargetMode::Self; }
    OutWallCm=double(View->WallLengthCm);
    OutTapeCm=double(View->TapeLengthCm);
    return ELDDemoTargetMode(View->TargetMode);
}

bool ALDPlayerController::ReadLineAnchor(FVector& OutAnchor) const
{
    const int32 Slot=QuickCastSlotIndex(ArmedEntry);
    if (Slot==INDEX_NONE || !LineAnchors[Slot].IsSet()) { return false; }
    OutAnchor=LineAnchors[Slot].GetValue();
    return true;
}

void ALDPlayerController::ClearLineAnchor(ELDCombatEntry Entry)
{
    if (const int32 Slot=QuickCastSlotIndex(Entry); Slot!=INDEX_NONE) { LineAnchors[Slot].Reset(); LineUnits[Slot].Reset(); }
}

bool ALDPlayerController::PinLineAnchor(ELDCombatEntry Entry)
{
    ClearLineAnchor(Entry);
    const int32 Slot=QuickCastSlotIndex(Entry);
    const auto* Body=Cast<ALDCharacter>(GetPawn());
    FVector Point=FVector::ZeroVector;
    if (Slot==INDEX_NONE || !Body || !Navigation || LineAimLengthCm(Entry)<=0.
        || !Navigation->AimPoint(Body->GetActorLocation().Z-Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(),Point))
    { return false; }
    // A locked wall or tape pins the body under the press (none: the press confirms as an ordinary lock).
    double Wall=0., Tape=0.;
    if (ReadLineLengths(Entry,Wall,Tape)==ELDDemoTargetMode::Unit)
    {
        FLineUnit Unit;
        if (!ObservedUnderPointer(Unit.Handle,Unit.Epoch)) { return false; }
        LineUnits[Slot]=Unit;
    }
    LineAnchors[Slot]=Point;
    return true;
}

void ALDPlayerController::PressSkill(ELDCombatEntry Entry)
{
    if (!IsLocalController() || !LDCombatPreInput::IsDirectEntry(Entry) || !CanWorldCommand()) { return; }
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
    const bool bHeld=View && !View->DefinitionId.IsNone();
    const ELDDemoTargetMode Mode=bHeld?ELDDemoTargetMode(View->TargetMode):ELDDemoTargetMode::Self;
    const bool bAimed=bHeld && LDPlayerOrdersDetail::IsArmedMode(Mode) && !LDCombatPreInput::FiresOnPress(Entry);
    const bool bQuick=Controls && Controls->GetQuickCast();
    // S0 (user-approved 2026-12-18 "长按技能键不松开的时候展示范围"), now behind 自施技能长按预览 (bSelfCastHold, off by default, the
    // user's 2026-12-18 smoothness decision): off, a bound self skill fires on its key's press like before S0, never waiting for a
    // release nor cancelled by a walk click. On, its area shows round the feet after QuickCastHoldPreviewSeconds; its release (or a
    // left click meanwhile) casts it, and a right click, S or Esc while held cancels it. Inside a blink_back window the cooling key
    // still dashes back at once.
    const bool bSelf=bHeld && Mode==ELDDemoTargetMode::Self && !LDCombatPreInput::FiresOnPress(Entry);
    const bool bSelfHold=bSelf && Controls && Controls->GetSelfCastHold();
    // Keyboard QuickCast on an aimed skill: < 0.10s tap hides the preview and casts on release; >= 0.10s hold reveals the
    // aim indicator and casts on release (a right click once the aim shows, or S / Esc at any time, cancels without firing). Tracked per entry so
    // overlapping Q/W/E presses preserve every pending release-cast.
    const int32 HoldSlot=QuickCastSlotIndex(Entry);
    int64 NowMs=0;
    const bool bBlink=bHeld && HoldSlot!=INDEX_NONE && ReadDemoAuthorityTimeMs(NowMs)
        && LDOrderRules::BlinkRecastReady(View->BlinkUntilMs,View->ReadyAtMs,View->Charges,View->CooldownMs,NowMs);
    const LDOrderRules::ESkillPress Step=HoldSlot==INDEX_NONE ? LDOrderRules::ESkillPress::Activate
        : LDOrderRules::SkillPressStep(bHeld,bSelf,bAimed,LDCombatPreInput::FiresOnPress(Entry),bQuick,bBlink,bSelfHold);
    if (Step==LDOrderRules::ESkillPress::Blink)
    {
        // The recast dashes to what the release left whatever the skill aims with: no hold, no preview, sent now.
        ClearQuickCastHold(Entry);
        SyncArmedEntryFromQuickCastHolds();
        FLDCombatTarget Aim;
        Aim.Kind=ELDCombatTargetKind::Self;
        Aim.Direction=PointerHeading();
        SendCombatAction(Entry,Aim,false);
        return;
    }
    if (Step==LDOrderRules::ESkillPress::Hold)
    {
        bAttackMoveArmed=false;
        if (ArmedEntry!=Entry) { UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT armed entry=%u"),uint32(Entry)); }
        ArmedEntry=Entry;
        QuickCastHolds[HoldSlot].bHolding=true;
        QuickCastHolds[HoldSlot].PressSec=QuickCastClockSeconds();
        // A dragged ground skill pins its line where the key went down; the pointer's drag sets the line until release.
        if (!bSelfHold) { PinLineAnchor(Entry); }
        return;
    }
    const uint64 SentBefore=NextDirectSequence;
    ActivateCombatEntry(Entry);
    // A self skill fired on its press flashes its true area round the feet once (ReadSelfImprint).
    if (bSelf && NextDirectSequence!=SentBefore) { SelfImprint={Entry,GetWorld()?GetWorld()->GetRealTimeSeconds():0.}; }
}

void ALDPlayerController::ReleaseSkill(ELDCombatEntry Entry)
{
    double PressSec=0.;
    if (!IsQuickCastHolding(Entry,&PressSec)) { return; }
    const bool bTap=(QuickCastClockSeconds()-PressSec)<QuickCastHoldPreviewSeconds;
    const uint64 SentBefore=NextDirectSequence;
    ClearQuickCastHold(Entry);
    ExecuteQuickCastAim(Entry);
    // P1-B: a quick tap never showed its aim, so where its ground cast lands flashes once (LDOrderRules::TapImprintSeconds).
    if (bTap && NextDirectSequence!=SentBefore && LastGroundCast.Sequence==NextDirectSequence && LastGroundCast.Entry==Entry)
    { NoteTapImprint(Entry,LastGroundCast.PointCm); }
}

void ALDPlayerController::NoteTapImprint(ELDCombatEntry Entry, const FVector& PointCm)
{
    TapImprint={};
    const bool bCurrentView=CombatView.Generation==OwnerState.Match && CombatView.Life==OwnerState.Life;
    const FLDCombatEntryView* View=bCurrentView?LDPlayerOrdersDetail::FindEntry(CombatView,Entry):nullptr;
    const auto* Body=Cast<ALDCharacter>(GetPawn());
    if (!View || !Body || ELDDemoTargetMode(View->TargetMode)!=ELDDemoTargetMode::GroundPoint) { return; }
    const FVector Foot=Body->GetActorLocation()-FVector(0,0,Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    const ELDGroundOverreach Overreach=Controls?Controls->GetGroundOverreach():ELDGroundOverreach::Smart;
    FVector Planned=PointCm;
    TapImprint.bApproach=LDOrderRules::GroundCastPlan(Foot,PointCm,double(View->RangeCm),Overreach,View->bPrecisePlacement,Planned)
        ==LDOrderRules::EGroundCast::Approach;
    TapImprint.Entry=Entry;
    TapImprint.PointCm=FVector(Planned.X,Planned.Y,PointCm.Z);
    TapImprint.AtSeconds=FPlatformTime::Seconds();
}

bool ALDPlayerController::ReadTapImprint(FVector& OutPointCm, ELDCombatEntry& OutEntry, bool& bOutApproach, float& OutShare) const
{
    if (TapImprint.Entry==ELDCombatEntry::None) { return false; }
    const double Age=FPlatformTime::Seconds()-TapImprint.AtSeconds;
    if (Age<0. || Age>=LDOrderRules::TapImprintSeconds) { return false; }
    OutPointCm=TapImprint.PointCm;
    OutEntry=TapImprint.Entry;
    bOutApproach=TapImprint.bApproach;
    OutShare=float(Age/LDOrderRules::TapImprintSeconds);
    return true;
}

bool ALDPlayerController::ReadSelfImprint(ELDCombatEntry& OutEntry, double& OutAgeSeconds) const
{
    if (SelfImprint.Entry==ELDCombatEntry::None || !GetWorld()) { return false; }
    const double Age=GetWorld()->GetRealTimeSeconds()-SelfImprint.AtSeconds;
    if (Age<0. || Age>=SelfImprintSeconds) { return false; }
    OutEntry=SelfImprint.Entry;
    OutAgeSeconds=Age;
    return true;
}

bool ALDPlayerController::ResolveQuickCastUnit(FGuid& OutHandle, uint32& OutEpoch, bool* bOutRecent) const
{
    if (bOutRecent) { *bOutRecent=false; }
    if (ObservedNearPointer(LDModelPicking::QuickCastSnapPx,OutHandle,OutEpoch)) { return true; }
    // A breakable prop under the pointer takes the cast before the latest attack target (ExecuteQuickCastAim).
    if (!Navigation || Navigation->BreakableUnderPointer()) { return false; }
    if (!Navigation->ReadRecentAttackTarget(OutHandle,OutEpoch)) { return false; }
    if (bOutRecent) { *bOutRecent=true; }
    return true;
}

void ALDPlayerController::SendCombatNow(ELDCombatEntry Entry, const FLDCombatTarget& Aim)
{
    if (!IsLocalController()) { return; }
    FLDCombatActionRequest Request;
    if (!NextCombatRequest(Entry,Aim,Request)) { return; }
    if (Navigation) { Navigation->InvalidateClickMoveCoalesce(); }
    UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT sent match=%u life=%u sequence=%llu entry=%u target=%u source=%llu"),
        Request.Generation,Request.Life,Request.DirectSequence,uint32(Entry),uint32(Aim.Kind),Request.ExpectedSourceRevision);
    ServerSubmitCombatAction(Request);
}

void ALDPlayerController::ServerSubmitCombatAction_Implementation(const FLDCombatActionRequest& Request)
{
    FLDCombatActionRequest Incoming=Request;
    Incoming.Target.ServerBody={};
    auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
    FLDCombatCaller Caller;
    FString Error;
    if (!Mode || !Mode->Combat || !Mode->Combat->ResolveControllerCaller(*this,Caller,Error))
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_CALLER_REJECTED %s"),*Error);
        FLDCombatActionReceipt Receipt;
        Receipt.Generation=Request.Generation;
        Receipt.Life=Request.Life;
        Receipt.DirectSequence=Request.DirectSequence;
        Receipt.Entry=Request.Entry;
        Receipt.Phase=ELDCombatPhase::Rejected;
        Receipt.Reject=ELDCombatReject::NotOwner;
        ClientCombatReceipt(Receipt);
        return;
    }
    // A non-Shift Q/W/D never touches the current order. A refused one leaves the shift queue alone too (2026-11-07
    // decision): while steps wait, an entry that is not ready is refused before Combat sees it, and an admitted one drops
    // the steps sent before it (their lower sequences could never run after it) once Combat accepted it.
    FLDCombatActionReceipt Receipt;
    if (Navigation && Navigation->RefuseUnreadyDirect(Incoming,Receipt))
    {
        ClientCombatReceipt(Receipt);
        return;
    }
    Receipt=Mode->Combat->SubmitAction(Caller,Incoming);
    if (Receipt.Phase!=ELDCombatPhase::Rejected && Navigation) { Navigation->AwaitDirectVerdict(Incoming.DirectSequence); }
    ClientCombatReceipt(Receipt);
}

void ALDPlayerController::ServerCancelCombatAction_Implementation(const FLDCombatCancelRequest& Request)
{
    auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
    FLDCombatCaller Caller;
    FString Error;
    if (!Mode || !Mode->Combat || !Mode->Combat->ResolveControllerCaller(*this,Caller,Error))
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_CALLER_REJECTED %s"),*Error);
        FLDCombatActionReceipt Receipt;
        Receipt.Generation=Request.Generation;
        Receipt.Life=Request.Life;
        Receipt.DirectSequence=Request.ThroughDirectSequence;
        Receipt.Phase=ELDCombatPhase::Rejected;
        Receipt.Reject=ELDCombatReject::NotOwner;
        ClientCombatReceipt(Receipt);
        return;
    }
    ClientCombatReceipt(Mode->Combat->CancelAction(Caller,Request));
}

void ALDPlayerController::RequestEmpowerHost(ELDCombatEntry Host)
{
    EmpowerHostSequence=FMath::Max(EmpowerHostSequence,CombatView.EmpowerHostSequence)+1;
    ServerSetEmpowerHost(CombatView.Generation,EmpowerHostSequence,Host);
}

void ALDPlayerController::ServerSetEmpowerHost_Implementation(uint32 Generation, uint64 Sequence, ELDCombatEntry Host)
{
    auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
    FLDCombatCaller Caller;
    FString Reason;
    if (!Mode || !Mode->Combat || !Mode->Combat->ResolveControllerCaller(*this,Caller,Reason))
    {
        ClientEmpowerHostRefused(Sequence,TEXT("对局已变化"));
        return;
    }
    if (Generation!=Caller.Match.Generation) { ClientEmpowerHostRefused(Sequence,TEXT("对局已变化")); return; }
    if (!Mode->Combat->SubmitEmpowerHost(Caller,Sequence,Host,Reason)) { ClientEmpowerHostRefused(Sequence,Reason); }
}

void ALDPlayerController::ServerDuelParry_Implementation(uint32 Generation)
{
    auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
    FLDCombatCaller Caller;
    FString Reason;
    if (!Mode || !Mode->Combat || !Mode->Combat->ResolveControllerCaller(*this,Caller,Reason) || Generation!=Caller.Match.Generation)
    {
        ClientDuelParryRefused(TEXT("对局已变化"));
        return;
    }
    if (!Mode->Combat->StartDuelParry(Caller,Reason))
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_PARRY_REFUSED src=%s reason=%s"),*LDLog::Id(Caller.EntityId),*Reason);
        ClientDuelParryRefused(Reason);
    }
}

void ALDPlayerController::ClientDuelParryRefused_Implementation(const FString& Reason)
{
    ++ParryRefusals;
    PostIntentNotice(Reason);
}

void ALDPlayerController::SyncBarrageAim()
{
    if (!IsLocalController() || CombatView.BarrageSequence==0 || CombatView.Generation!=OwnerState.Match || CombatView.Life!=OwnerState.Life
        || OwnerState.LifePhase!=ELDLifePhase::Alive) { return; }
    int64 NowMs=0;
    if (!ReadDemoAuthorityTimeMs(NowMs) || NowMs>CombatView.BarrageUntilMs) { return; }
    const double RealSeconds=FPlatformTime::Seconds();
    if (RealSeconds<NextBarrageAimSeconds) { return; }
    FHitResult Ground;
    if (!Navigation || !Navigation->GroundUnderPointer(Ground)) { return; }
    NextBarrageAimSeconds=RealSeconds+BarrageAimIntervalSeconds;
    ServerBarrageAim(CombatView.Generation,CombatView.Life,CombatView.BarrageSequence,PointerHeading(),Ground.ImpactPoint);
}

void ALDPlayerController::ServerBarrageAim_Implementation(uint32 Generation, uint32 Life, uint64 DirectSequence,
    FVector_NetQuantizeNormal Direction, FVector_NetQuantize Point)
{
    auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
    FLDCombatCaller Caller;
    FString Error;
    if (!Mode || !Mode->Combat || !Mode->Combat->ResolveControllerCaller(*this,Caller,Error) || Generation!=Caller.Match.Generation) { return; }
    Mode->Combat->SubmitBarrageAim(Caller,Life,DirectSequence,FVector(Direction),FVector(Point));
}

void ALDPlayerController::ClientEmpowerHostRefused_Implementation(uint64 Sequence, const FString& Reason)
{
    UE_LOG(LogLDCombat,Display,TEXT("LD_EMPOWER_HOST refused sequence=%llu reason=%s"),Sequence,*Reason);
    EmpowerHostRefusedSequence=Sequence;
    EmpowerHostRefusal=Reason;
    PostIntentNotice(Reason);
}

// Only records the receipt: the HUD alone presents combat receipts (LDHUD::CombatReceiptNotice).
void ALDPlayerController::ClientCombatReceipt_Implementation(const FLDCombatActionReceipt& Receipt)
{
    if (Receipt.Generation!=OwnerState.Match) { return; }
    UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT receipt match=%u life=%u sequence=%llu entry=%u phase=%u reject=%u token=%llu"),
        Receipt.Generation,Receipt.Life,Receipt.DirectSequence,uint32(Receipt.Entry),uint32(Receipt.Phase),
        uint32(Receipt.Reject),Receipt.CombatToken);
    if (Navigation) { Navigation->NoteCombatReceipt(Receipt); }
    if (!CombatReceipts.Push(Receipt)) { UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_RECEIPT_SERIAL_EXHAUSTED")); }
}

void ALDPlayerController::OnRep_CombatView()
{
    const bool bNewLine=CombatView.Generation!=LatestCombatView.Generation || CombatView.Life!=LatestCombatView.Life;
    const bool bOlderLine=CombatView.Generation<LatestCombatView.Generation
        || (CombatView.Generation==LatestCombatView.Generation && CombatView.Life<LatestCombatView.Life);
    // A view of an older match or life, or an older revision of the same life, never replaces the accepted one.
    if ((OwnerState.Match!=0 && CombatView.Generation<OwnerState.Match) || bOlderLine
        || (!bNewLine && CombatView.Revision<=LatestCombatView.Revision && CombatView.bHasBody==LatestCombatView.bHasBody))
    {
        CombatView=LatestCombatView;
        return;
    }
    // An armed preview belongs to its life and to the skill it was armed for: a build change elsewhere (a level, a
    // stat point, a card) keeps it, and the confirmation is sent against the current source revision.
    if (bNewLine || CombatView.SourceRevision!=LatestCombatView.SourceRevision)
    {
        if (bNewLine)
        {
            CancelArmedCombat();
        }
        else
        {
            static constexpr ELDCombatEntry SlotEntries[3]={ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E};
            for (int32 Index=0; Index<3; ++Index)
            {
                if (!QuickCastHolds[Index].bHolding) { continue; }
                const FLDCombatEntryView* OldSlot=LDPlayerOrdersDetail::FindEntry(LatestCombatView,SlotEntries[Index]);
                const FLDCombatEntryView* NewSlot=LDPlayerOrdersDetail::FindEntry(CombatView,SlotEntries[Index]);
                if (!OldSlot || !NewSlot || OldSlot->DefinitionId!=NewSlot->DefinitionId || OldSlot->TargetMode!=NewSlot->TargetMode)
                {
                    QuickCastHolds[Index]={};
                }
            }
            const FLDCombatEntryView* Was=LDPlayerOrdersDetail::FindEntry(LatestCombatView,ArmedEntry);
            const FLDCombatEntryView* Now=LDPlayerOrdersDetail::FindEntry(CombatView,ArmedEntry);
            const bool bSameSkill=ArmedEntry!=ELDCombatEntry::None && Was && Now && Was->DefinitionId==Now->DefinitionId
                && Was->TargetMode==Now->TargetMode;
            if (!bSameSkill)
            {
                if (ArmedEntry!=ELDCombatEntry::None)
                {
                    ArmedCancelEntry=ArmedEntry;
                    ++ArmedCancelSerial;
                }
                SyncArmedEntryFromQuickCastHolds();
            }
        }
        if (QueuedCombat.Entry!=ELDCombatEntry::None)
        {
            QueuedCombat={};
            if (!bNewLine) { PostIntentNotice(TEXT("技能或装备已变化，预输入已取消")); }
        }
    }
    LatestCombatView=CombatView;
}
