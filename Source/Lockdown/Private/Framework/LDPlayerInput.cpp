#include "Framework/LDPlayerController.h"
#include "Audio/LDAudioSubsystem.h"
#include "Audio/LDAudioFeel.h"
#include "Core/LDLog.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "Character/LDCharacter.h"
#include "Character/LDModelPicking.h"
#include "Navigation/LDNavigationComponent.h"
#include "UI/LDControlSettings.h"
#include "UI/LDControlsPanel.h"
#include "UI/LDHUD.h"
#include "UI/LDUIRoot.h"
#include "UI/LDWorkshop.h"
#include "Vision/LDWorldViewRelay.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputKeyEventArgs.h"
#include "Combat/LDCombatDuel.h"
#include "Framework/LDRuleset.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "Components/CapsuleComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Misc/App.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace LDPlayerInputDetail
{
    // PublicMatch is the single generation and phase source; DemoLobby only mirrors it for the roster. The opening
    // countdown counts: the camera, panels and commands work, and the server answers each world command with its refusal.
    bool InRunningMatch(const ALDPlayerController& PC)
    {
        const auto* Public=PC.GetWorld()->GetGameState<ALDGameState>();
        return Public && Public->PublicMatch.Generation!=0 && Public->PublicMatch.Generation==PC.OwnerState.Match
            && (Public->PublicMatch.Phase==ELDMatchPhase::Rest || Public->PublicMatch.Phase==ELDMatchPhase::Development
                || Public->PublicMatch.Phase==ELDMatchPhase::CaptureOpen);
    }

    bool PhysicalDown(const ALDPlayerController* PC,FKey Key)
    {
#if PLATFORM_WINDOWS
        if (!FApp::IsUnattended())
        {
            const uint32* Code=nullptr;
            const uint32* Character=nullptr;
            FInputKeyManager::Get().GetCodesFromKey(Key,Code,Character);
            if (Code) { return (::GetAsyncKeyState(int32(*Code))&0x8000)!=0; }
        }
#endif
        return PC->IsInputKeyDown(Key);
    }
}

FKey ALDPlayerController::BindingKey(FName Action) const
{ return Controls?Controls->Key(Action):FKey(); }

FString ALDPlayerController::BindingLabel(FName Action) const
{ return Controls?Controls->Label(Action):Action.ToString(); }

FString ALDPlayerController::HeldInputLabel() const
{ return BindingLabel(TEXT("Stop"))+TEXT(" stops"); }

FString ALDPlayerController::ControlSummary() const
{
    auto Key=[this](const TCHAR* Action) { return BindingLabel(FName(Action)); };
    return Key(TEXT("Select"))+TEXT(" inspect / ")+Key(TEXT("Navigate"))+TEXT(" move / ")+Key(TEXT("Stop"))+TEXT(" stop\n")
        +Key(TEXT("PanUp"))+TEXT(" / ")+Key(TEXT("PanDown"))+TEXT(" / ")+Key(TEXT("PanLeft"))+TEXT(" / ")+Key(TEXT("PanRight"))+TEXT(" camera / ")
        +Key(TEXT("Recenter"))+TEXT(" hold recenter / ")+Key(TEXT("Follow"))+TEXT(" follow / ")
        +Key(TEXT("Back"))+TEXT(" settings / Back");
}

FVector2D ALDPlayerController::CameraPanAxis() const
{
    // A pan key held through a menu or focus change pans again only after it was let go once (StaleKeys).
    const auto Held=[this](const TCHAR* Action)
    {
        const FKey Key=BindingKey(FName(Action));
        return IsInputKeyDown(Key) && !StaleKeys.Contains(Key) ? 1 : 0;
    };
    return FVector2D(Held(TEXT("PanRight"))-Held(TEXT("PanLeft")),Held(TEXT("PanUp"))-Held(TEXT("PanDown")));
}

bool ALDPlayerController::IsWorldLifeValid() const
{
    return LDPlayerInputDetail::InRunningMatch(*this) && OwnerState.LifePhase==ELDLifePhase::Alive
        && OwnerState.BodyRef.IsValid() && GetPawn();
}

bool ALDPlayerController::IsWorldInputSuppressed() const
{ return bControlsSuppressed || IsWorldInputCaptured(); }

bool ALDPlayerController::IsWorldInputCaptured() const
{
    const ELDUIInputLayer Layer=RootUI?RootUI->TopInputLayer():ELDUIInputLayer::None;
    // A yielding confirmation (the replacement pick) holds nothing: play, Q/W/E casts included, goes on while it waits.
    return Layer==ELDUIInputLayer::TextEditing || (Layer==ELDUIInputLayer::ChildConfirmation && !RootUI->YieldingConfirmation());
}

bool ALDPlayerController::IsAwaitingRespawn() const
{ return LDPlayerInputDetail::InRunningMatch(*this) && OwnerState.LifePhase==ELDLifePhase::Dead; }

bool ALDPlayerController::CanCameraCommand() const
{ return !IsWorldInputSuppressed() && (IsWorldLifeValid() || IsAwaitingRespawn()); }

void ALDPlayerController::ReleaseLocalInput()
{
    if(HUDUI&&HUDUI->Workshop){HUDUI->Workshop->FinishStatAllocation(false);}
    StaleKeys.Reset();
    for (const FKey& Mouse : {EKeys::LeftMouseButton,EKeys::RightMouseButton})
    { if (LDPlayerInputDetail::PhysicalDown(this,Mouse)) { StaleKeys.Add(Mouse); } }
    if (Controls)
    {
        for (const auto& Binding : Controls->Definitions())
        {
            const FKey Key=Controls->Key(Binding.Action);
            if (Key.IsValid() && LDPlayerInputDetail::PhysicalDown(this,Key)) { StaleKeys.Add(Key); }
        }
    }
    CancelArmedCombat();
    QueuedCombat={};
    if (Navigation) { Navigation->Recenter(false); }
}

void ALDPlayerController::RebuildV05Mappings()
{
    if (!IsLocalController() || !Controls || (!Navigation->Enabled() && !IsFrontend())) { return; }
    auto* Local=GetLocalPlayer();
    auto* Input=Cast<UEnhancedInputComponent>(InputComponent);
    if (!Local || !Input) { return; }
    auto* Subsystem=Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    if (!Subsystem)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_DEMO_INPUT_CONTEXT_MISSING"));
        return;
    }
    for (uint32 Handle : V05BindingHandles) { Input->RemoveBindingByHandle(Handle); }
    V05BindingHandles.Reset();
    if (NavigationInputContext) { Subsystem->RemoveMappingContext(NavigationInputContext); }
    // A rebuilt mapping clears latches and waits for release; it never stops an accepted order (VISION_AND_UI interface lifecycle matrix).
    ReleaseLocalInput();
    NavigationInputContext=NewObject<UInputMappingContext>(this);
    for (const auto& Binding : Controls->Definitions())
    {
        // The number keys (picks, quick picks, spawn choice) are read by the HUD's contextual key press instead.
        if (Binding.Contextual) { continue; }
        auto* Action=NewObject<UInputAction>(NavigationInputContext);
        Action->ValueType=Binding.Axis?EInputActionValueType::Axis1D:EInputActionValueType::Boolean;
        // Back still works while a solo match is paused under the menu, so Esc closes the menu it opened.
        Action->bTriggerWhenPaused=Binding.Action==TEXT("Back");
        NavigationInputContext->MapKey(Action,Controls->Key(Binding.Action));
        if (Binding.Axis)
        { V05BindingHandles.Add(Input->BindAction(Action,ETriggerEvent::Triggered,this,&ALDPlayerController::V05Zoom).GetHandle()); }
        else
        {
            V05BindingHandles.Add(Input->BindAction(Action,ETriggerEvent::Started,this,&ALDPlayerController::V05Pressed,Binding.Action).GetHandle());
            V05BindingHandles.Add(Input->BindAction(Action,ETriggerEvent::Completed,this,&ALDPlayerController::V05Released,Binding.Action).GetHandle());
            V05BindingHandles.Add(Input->BindAction(Action,ETriggerEvent::Canceled,this,&ALDPlayerController::V05Released,Binding.Action).GetHandle());
        }
    }
    FModifyContextOptions Options;
    Options.bIgnoreAllPressedKeysUntilRelease=true;
    Subsystem->AddMappingContext(NavigationInputContext,10,Options);
    bNavigationContextActive=true;
    Navigation->bEdgePan=Controls->bEdgePan;
}

void ALDPlayerController::UpdateV05Inputs(float Delta)
{
    UWorld* World=GetWorld();
    auto* Instance=Cast<ULDGameInstance>(GetGameInstance());
    if (!World || World->bIsTearingDown || !Instance || Instance->IsLeavingWorld(World)) { return; }
    if (!IsLocalController() || !GetLocalPlayer() || (!Navigation->Enabled() && !IsFrontend())) { return; }
    if (!Controls) { Controls=Instance->GetLocalControlSettings(); }
    if (!Controls) { IntentFeedback=Instance->GetLocalSettingsMessage(); return; }
    if (Navigation->Enabled() && !IsFrontend() && !HUDUI)
    {
        HUDUI=CreateWidget<ULDHUD>(this);
        if (!HUDUI) { UE_LOG(LogLDUI,Error,TEXT("LD_DEMO_HUD_CREATION_FAILED")); return; }
        HUDUI->AddToViewport(30);
    }
    if (!bNavigationContextActive) { RebuildV05Mappings(); Navigation->bFollowCamera=Controls->bStartFollowing; }
    for (auto It=StaleKeys.CreateIterator(); It; ++It)
    { if (!LDPlayerInputDetail::PhysicalDown(this,*It)) { It.RemoveCurrent(); } }
    // A child confirmation or text edit that opens over an armed preview cancels it before the next frame (MOVEMENT_INPUT_AND_CAMERA input ownership).
    if (IsWorldInputCaptured()) { CancelArmedCombat(); }
    FlushQueuedCombat();
    if (GetPawn()!=PreferencesPawn.Get())
    {
        PreferencesPawn=GetPawn();
        if (auto* Body=Cast<ALDCharacter>(GetPawn())) { Body->CameraArm->TargetArmLength=Controls->Zoom; }
    }
    // #328 §4.2 & §4.3: losing sight of the inspected target no longer clears Inspected immediately or spams "目标已不可见";
    // ULDHUD retains a 2.5s 55%-alpha snapshot on TargetCard and auto-resumes if sight returns inside that window.
    // The read model is sampled at most LDHUD::ReadModelHz times a second, not once per rendered frame, and a sample
    // rebuilds only when an input changed or something on screen moves (LDHUD::FReadModelGate). A long gap restarts the
    // cadence.
    const double HUDNow=FPlatformTime::Seconds();
    const double HUDInterval=1./LDHUD::ReadModelHz;
    if (HUDUI && (HUDRefreshedAt<0 || HUDNow-HUDRefreshedAt>=HUDInterval))
    {
        HUDRefreshedAt=HUDNow-HUDRefreshedAt>2*HUDInterval ? HUDNow : HUDRefreshedAt+HUDInterval;
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUDRefreshReadModel);
        HUDUI->SampleReadModel();
    }
}

void ALDPlayerController::ToggleControlsPanel()
{
    if (ControlsUI && ControlsUI->IsOpen()) { ControlsUI->Close(); return; }
    if (RootUI) { RootUI->DismissMenu(); }
    auto* Instance=Cast<ULDGameInstance>(GetGameInstance());
    if (!Instance) { return; }
    if (!Controls) { Controls=Instance->GetLocalControlSettings(); }
    if (!Controls) { IntentFeedback=Instance->GetLocalSettingsMessage(); return; }
    if (!ControlsUI)
    {
        ControlsUI=CreateWidget<ULDControlsPanel>(this);
        if (!ControlsUI) { UE_LOG(LogLDUI,Error,TEXT("LD_DEMO_CONTROLS_CREATION_FAILED")); return; }
        ControlsUI->AddToViewport(35);
    }
    ControlsUI->Open();
}

void ALDPlayerController::V05Back()
{
    // MOVEMENT_INPUT_AND_CAMERA input ownership: one layer per press — editing/child confirmation, then a local Armed preview,
    // then a normal main panel, then the menu. Cancelling Armed never stops an accepted order.
    if (!RootUI) { return; }
    // Play goes on during a yielding confirmation, so a skill armed meanwhile is the nearer layer and is cancelled first.
    if (RootUI->YieldingConfirmation() && CancelArmedCombat()) { return; }
    if (RootUI->CloseTopModal()) { return; }
    // The winner moment: Esc ends only this machine's moment and opens the results page.
    if (SkipWinnerMoment()) { return; }
    // S0: Esc while a skill key is held cancels that press with the cancel tick; its release then casts nothing.
    if (HasAnyQuickCastHold() && CancelQuickCastHolds()) { LDAudioFeel::AimCancel(*this); CancelArmedCombat(); return; }
    if (CancelArmedCombat()) { return; }
    if (HUDUI && HUDUI->CancelStorage()) { return; }
    if (RootUI->CloseTopPanel()) { return; }
    // The results page, like the lobby, is a base page: Back with nothing open over it does nothing.
    if (RootUI->IsResultsPage() && !RootUI->IsMenuOpen()) { return; }
    if (!StaleKeys.Contains(BindingKey(TEXT("Back")))) { RootUI->ToggleMainPanel(ELDUIMainPanel::Menu); }
}

void ALDPlayerController::V05Pressed(FName Action)
{
    if (Action==TEXT("Back")) { V05Back(); return; }
    if (IsDevFreeCameraActive()) { return; }
    if (bControlsSuppressed) { return; }
    if (StaleKeys.Contains(BindingKey(Action)))
    {
        UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT dropped action=%s reason=stale-key"),*Action.ToString());
        return;
    }
    // A child confirmation or a text edit owns every other key and click until it closes (MOVEMENT_INPUT_AND_CAMERA input ownership).
    if (IsWorldInputCaptured()) { return; }
    // The 构筑 workshop opens and closes like its button, alive or dead.
    if (Action==TEXT("Workshop")) { if (HUDUI) { HUDUI->ToggleWorkshop(); } return; }
    // The playtest mark works alive or dead: it only writes the logs and never commands the world. A development tool, so a
    // shipping build (which hides its key row) drops it.
    if (Action==TEXT("Mark"))
    {
#if !UE_BUILD_SHIPPING
        PlaytestMark();
#endif
        return;
    }
    if (Action==TEXT("Stop")) { StopCombatAndOrders(); return; }
    if (Action==TEXT("Recenter") || Action==TEXT("Follow"))
    {
        if (!CanCameraCommand()) { return; }
        // The static death camera has no living body to centre on or follow, and never another player's (MOVEMENT_INPUT_AND_CAMERA camera).
        if (IsAwaitingRespawn())
        {
            PostIntentNotice(TEXT("无存活角色"));
            return;
        }
        if (Action==TEXT("Recenter")) { Navigation->Recenter(true); return; }
        Navigation->ToggleFollow();
        Controls->SetAppliedFollowing(Navigation->bFollowCamera);
        if (auto* Instance=Cast<ULDGameInstance>(GetGameInstance())) { Instance->RequestLocalSettingsFlush(); }
        return;
    }
    if (!CanWorldCommand()) { return; }
    if (Action==TEXT("Select"))
    {
        if (RootUI && RootUI->PointerOverUI())
        {
            if (ArmedEntry!=ELDCombatEntry::None)
            { UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_INPUT dropped action=Select reason=over-ui armed=%u"),uint32(ArmedEntry)); }
            return;
        }
        // S0: a left click while a skill key is held casts it at once by the release's own aim rules (a unit snaps near the
        // pointer, a self skill heads to it), and its hold ends so the key's later release sends nothing more.
        if (!bAttackMoveArmed && ArmedEntry!=ELDCombatEntry::None && IsQuickCastHolding(ArmedEntry))
        {
            const ELDCombatEntry HeldEntry=ArmedEntry;
            ClearQuickCastHold(HeldEntry);
            ExecuteQuickCastAim(HeldEntry);
            return;
        }
        // A dragged ground skill armed by its key: the left press pins its line, the left release lays it (V05Released).
        if (!bAttackMoveArmed && ArmedEntry!=ELDCombatEntry::None && !IsQuickCastHolding(ArmedEntry) && PinLineAnchor(ArmedEntry)) { return; }
        if (ConfirmArmedCombat()) { return; }
        FGuid Handle;
        uint32 ObservationEpoch=0;
        ObservedUnderPointer(Handle,ObservationEpoch);
        Inspect(Handle,ObservationEpoch);
    }
    else if (Action==TEXT("Navigate"))
    {
        // A right click while a Q/W/E key is held cancels each press whose aim already shows (QuickCastHoldPreviewSeconds), so
        // its release casts nothing; the slot flashes and a light cancel tick sounds (LDAudioFeel::AimCancel). A tap younger than
        // that is a walk click and still casts on release. Without a held key it cancels any unheld manual aim or AttackMove.
        if (RootUI && RootUI->PointerOverUI()) { return; }
        if (HasAnyQuickCastHold())
        {
            if (CancelQuickCastHolds(true)) { LDAudioFeel::AimCancel(*this); }
        }
        else
        {
            CancelArmedCombat();
        }
        // Shift queues the click behind the current order (shift queue) instead of replacing it.
        Navigation->ClickMove(IsQueueModifierDown());
    }
    else if (Action==TEXT("AttackMove")) { ArmAttackMove(); }
    // The skill keys follow the local slot order the HUD shows (#97 drag to swap).
    else if (Action==TEXT("Skill1")) { PressSkill(SkillAtKey[0]); }
    else if (Action==TEXT("Skill2")) { PressSkill(SkillAtKey[1]); }
    else if (Action==TEXT("SkillE")) { PressSkill(SkillAtKey[2]); }
    else if (Action==TEXT("Dash")) { ActivateCombatEntry(ELDCombatEntry::Dash); }
}

void ALDPlayerController::V05Released(FName Action)
{
    if (Action==TEXT("Recenter")) { Navigation->Recenter(false); }
    else if (Action==TEXT("Select"))
    {
        FVector Anchor;
        if (ReadLineAnchor(Anchor) && !IsQuickCastHolding(ArmedEntry) && CanWorldCommand()) { ConfirmArmedCombat(); }
    }
    else if (Action==TEXT("Skill1")) { ReleaseSkill(SkillAtKey[0]); }
    else if (Action==TEXT("Skill2")) { ReleaseSkill(SkillAtKey[1]); }
    else if (Action==TEXT("SkillE")) { ReleaseSkill(SkillAtKey[2]); }
}

void ALDPlayerController::V05Zoom(const FInputActionValue& Value)
{
    if (!CanCameraCommand() || !Controls || (RootUI && RootUI->PointerOverUI())) { return; }
    // While the stat ring is up the wheel allocates points; a wheel that misses a stat must not pull the camera in.
    if (HUDUI && HUDUI->Workshop && HUDUI->Workshop->IsRingActive()) { return; }
    if (auto* Body=Cast<ALDCharacter>(GetPawn()))
    {
        Body->Zoom(Value.Get<float>());
        RecordAppliedCameraZoom();
        return;
    }
    // The dead owner's static camera zooms the applied preference itself; the next body starts from it.
    FString Error;
    if (Controls->SetAppliedZoom(ALDCharacter::ZoomedArmLength(Controls->Zoom,Value.Get<float>()),Error))
    { if (auto* Instance=Cast<ULDGameInstance>(GetGameInstance())) { Instance->RequestLocalSettingsFlush(); } }
    else { IntentFeedback=Error; }
}

bool ALDPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    if(Params.Event==IE_Released&&HUDUI&&HUDUI->Workshop&&Params.Key==BindingKey(TEXT("Details")))
    {
        ULDWorkshop* Workshop=HUDUI->Workshop;
        Workshop->FinishStatAllocation(!IsWorldInputSuppressed()&&!Workshop->IsOpen());
    }
    if (Params.Event == IE_Pressed && !IsFrontend() && !bControlsSuppressed && !IsWorldInputCaptured())
    {
        const bool bAlt = IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt);
        const bool bCtrl = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
        const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
        if (HandleContextualKeyPress(Params.Key, bAlt, bCtrl, bShift))
        {
            return true;
        }
        // 淫人王 step 2: F parries in a brawl while no action is bound to it (the classic key list is unchanged).
        if (Params.Key == FKey(LDCombatDuel::ParryKeyName()) && !bAlt && !bCtrl && !bShift && Controls
            && LDRuleset::OfWorld(GetWorld()) == ELDRuleset::Brawl && CanWorldCommand()
            && !Controls->Definitions().ContainsByPredicate([this, &Params](const FLDControlBinding& B) { return Controls->Key(B.Action) == Params.Key; }))
        {
            ServerDuelParry(OwnerState.Match);
            return true;
        }
    }
    return Super::InputKey(Params);
}

bool ALDPlayerController::HandleContextualKeyPress(const FKey& Key, bool bAlt, bool bCtrl, bool bShift)
{
    if (!HUDUI || IsFrontend() || bControlsSuppressed || IsWorldInputCaptured())
    {
        return false;
    }
    return HUDUI->HandleContextualKeyPress(Key, bAlt, bCtrl, bShift);
}

void ALDPlayerController::RecordAppliedCameraZoom()
{
    const auto* Body=Cast<ALDCharacter>(GetPawn());
    if (!Body || !Controls) { return; }
    FString Error;
    if (Controls->SetAppliedZoom(Body->CameraArm->TargetArmLength,Error))
    { if (auto* Instance=Cast<ULDGameInstance>(GetGameInstance())) { Instance->RequestLocalSettingsFlush(); } }
    else { IntentFeedback=Error; }
}

bool ALDPlayerController::ObservedUnderPointer(FGuid& OutHandle,uint32& OutEpoch) const
{
    return ObservedNearPointer(LDModelPicking::PickTolerancePx,OutHandle,OutEpoch);
}

bool ALDPlayerController::ObservedNearPointer(double TolerancePx,FGuid& OutHandle,uint32& OutEpoch) const
{
    OutHandle.Invalidate();
    OutEpoch=0;
    const auto* Relay=LocalView();
    FVector2D Pointer;
    if (!Relay || !Navigation || !Navigation->PointerPosition(Pointer)) { return false; }
    const auto Read=Relay->ReadObservedFrame();
    if (!Read.Frame || Read.Status!=ELDObservedViewStatus::Current
        || Read.Frame->MatchGeneration!=OwnerState.Match || Read.Frame->ObserverLife!=OwnerState.Life) { return false; }
    FVector RayStart, RayDirection;
    int32 Width=0, Height=0;
    GetViewportSize(Width,Height);
    const float Fov=PlayerCameraManager ? PlayerCameraManager->GetFOVAngle() : 0.f;
    if (Width<=0 || !(Fov>0.f && Fov<180.f)) { return false; }
    // Horizontal FOV over the viewport width: the angle TolerancePx pixels subtend at screen centre.
    const double Tolerance=FMath::Atan(2.*FMath::Tan(FMath::DegreesToRadians(Fov)*.5)*TolerancePx/Width);
    return DeprojectScreenPositionToWorld(float(Pointer.X),float(Pointer.Y),RayStart,RayDirection)
        && Relay->PickPresentedUnit(RayStart,RayDirection,Tolerance,OutHandle,OutEpoch);
}

void ALDPlayerController::Inspect(FGuid Handle,uint32 ObservationEpoch)
{
    Inspected=Handle;
    InspectedEpoch=ObservationEpoch;
    InspectedGeneration=OwnerState.Match;
    FLDObservedUnitView Unit;
    if (!ReadInspected(Unit)) { Inspected.Invalidate(); InspectedEpoch=0; }
}

bool ALDPlayerController::ReadInspected(FLDObservedUnitView& Out) const
{
    const auto* Relay=LocalView();
    if (!Inspected.IsValid() || !InspectedEpoch || InspectedGeneration!=OwnerState.Match || !Relay) { return false; }
    const auto Read=Relay->ReadObservedFrame();
    return Read.Frame && Read.Status==ELDObservedViewStatus::Current
        && Read.Frame->MatchGeneration==OwnerState.Match && Read.Frame->ObserverLife==OwnerState.Life
        && Relay->ReadUnit(Inspected,InspectedEpoch,Out);
}

bool ALDPlayerController::ReadLineUnitFeet(FVector& OutFeet) const
{
    const int32 Slot=QuickCastSlotIndex(ArmedEntry);
    const auto* Relay=LocalView();
    if (Slot==INDEX_NONE || !LineUnits[Slot].IsSet() || !Relay) { return false; }
    const auto Read=Relay->ReadObservedFrame();
    FLDObservedUnitView Unit;
    if (!Read.Frame || Read.Status!=ELDObservedViewStatus::Current || Read.Frame->MatchGeneration!=OwnerState.Match
        || Read.Frame->ObserverLife!=OwnerState.Life || !Relay->ReadUnit(LineUnits[Slot]->Handle,LineUnits[Slot]->Epoch,Unit))
    { return false; }
    OutFeet=Unit.FeetCm;
    return true;
}
