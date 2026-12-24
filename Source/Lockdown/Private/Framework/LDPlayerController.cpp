#include "Framework/LDPlayerController.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDBrawlGameMode.h"
#include "UI/LDResultReport.h"
#include "Character/LDCameraMotion.h"
#include "Containers/Ticker.h"
#include "UnrealClient.h"
#include "Core/LDLog.h"
#include "GameFramework/PlayerState.h"
#include "Audio/LDAudioSubsystem.h"
#include "Audio/LDAudioFeel.h"
#include "Audio/LDMusicSelection.h"
#include "World/LDLayoutPoint.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDRuleset.h"
#include "Character/LDBrawlStage.h"
#include "Framework/LDPlaytestTrace.h"
#include "Character/LDCharacter.h"
#include "Character/LDImpactFx.h"
#include "Character/LDCameraSettings.h"
#include "Navigation/LDNavigationComponent.h"
#include "Probes/LDDemoEntryProbe.h"
#include "Probes/LDDemoVisionProbe.h"
#include "Probes/LDDemoGrowthLinkProbe.h"
#include "Probes/LDDemoCombatProbe.h"
#include "Probes/LDDemoCampProbe.h"
#include "Probes/LDDemoCaptureProbe.h"
#include "Probes/LDDemoOpponentProbe.h"
#include "Probes/LDDemoSessionFaultProbe.h"
#include "Probes/LDBuildEvaluationProbe.h"
#include "Probes/LDBuildRingProbe.h"
#include "Probes/LDAimCaptureProbe.h"
#include "Probes/LDUICoverageProbe.h"
#include "Probes/LDGameRecorder.h"
#include "UI/LDUIRoot.h"
#include "UI/LDControlSettings.h"
#include "Vision/LDWorldViewRelay.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/CapsuleComponent.h"
#include "Net/UnrealNetwork.h"

ALDPlayerController::ALDPlayerController()
{
    Navigation=CreateDefaultSubobject<ULDNavigationComponent>(TEXT("NavigationCommands"));
    BuildBlueprints=CreateDefaultSubobject<ULDBuildBlueprintComponent>(TEXT("BuildBlueprints"));
    bAutoManageActiveCameraTarget=false;
}

// New world commands need both halves (LDPlayerInput.cpp): a valid life in the running match and unsuppressed input.
bool ALDPlayerController::CanWorldCommand() const
{ return IsWorldLifeValid() && !IsWorldInputSuppressed(); }

bool ALDPlayerController::IsFrontend() const
{ return UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName())==LDDemoEntry::FrontendMap; }

bool ALDPlayerController::ReadDemoAuthorityTimeMs(int64& OutNowMs) const
{
    OutNowMs=0;
    const auto* Public=GetWorld()->GetGameState<ALDGameState>();
    if (!Public || !Public->DemoClock.IsValid() || Public->DemoClock.Generation!=OwnerState.Match) { return false; }
    OutNowMs=Public->DemoClock.NowMs;
    return true;
}

void ALDPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if(bParkedForReconnect){return;}
    InitializeLocalUI();
#if WITH_DEV_AUTOMATION_TESTS
    LDDemoTests::StartWorldRoomProbe(*this);
    LDDemoTests::StartCoreProbe(*this);
    LDDemoTests::StartSoloProbe(*this);
    LDDemoTests::StartVisionProbe(*this);
    LDDemoTests::StartGrowthLinkProbe(*this);
    LDDemoTests::StartCombatProbe(*this);
    LDDemoTests::StartCampProbe(*this);
    LDDemoTests::StartCaptureProbe(*this);
    LDDemoTests::StartOpponentProbe(*this);
    LDDemoTests::StartSessionFaultProbe(*this);
    LDDemoTests::StartBuildEvaluation(*this);
    LDDemoTests::StartBuildRingProbe(*this);
    LDDemoTests::StartAimCaptureProbe(*this);
    LDDemoTests::StartUICoverageProbe(*this);
    LDDemoTests::StartGameRecorder();
    ALDBrawlGameMode::StartRoomDriver(*this);
#endif
}

void ALDPlayerController::PawnLeavingGame()
{
    if(auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();Mode&&Mode->CanParkDisconnectedMember(*this))
    {
        FString Error;
        if(Mode->ParkDisconnectedMember(*this,Error)){return;}
        Mode->ReportAuthorityFault(Mode->GetMatchContext(),Error);
    }
    Super::PawnLeavingGame();
}

void ALDPlayerController::InitializeLocalUI()
{
    if (!IsLocalController() || !GetLocalPlayer() || RootUI) { return; }
    auto* Instance=Cast<ULDGameInstance>(GetGameInstance());
    if (!Instance) { return; }
    // A room this client already leaves for a refusal or a closed room gets no room UI: building it would mark that
    // reason as already seen, and the frontend would show none.
    if (Instance->IsLeavingWorld(GetWorld())) { return; }
    Controls=Instance->GetLocalControlSettings();
    bShowMouseCursor=true;
    const TSubclassOf<ULDUIRoot> RootClass=LoadClass<ULDUIRoot>(nullptr,TEXT("/Game/Lockdown/Generated/UI/WBP_UIRoot.WBP_UIRoot_C"));
    checkf(RootClass,TEXT("Missing UI root; run asset bootstrap"));
    RootUI=CreateWidget<ULDUIRoot>(this,RootClass);
    if (!RootUI)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_DEMO_UI_INITIALIZATION_FAILED Native UI root could not be created."));
        return;
    }
    RootUI->AddToViewport();
    SetMenuOpen(IsFrontend());
    RebuildV05Mappings();
}

void ALDPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    RebuildV05Mappings();
}

void ALDPlayerController::OnRep_OwnerState()
{
    if (OwnerState.Match<LatestOwner.Match || (OwnerState.Match==LatestOwner.Match
        && (OwnerState.Revision<LatestOwner.Revision || OwnerState.Life<LatestOwner.Life)))
    {
        OwnerState=LatestOwner;
        return;
    }
    const bool NewLife=IsLocalController() && (OwnerState.Match!=LatestOwner.Match
        || OwnerState.Life!=LatestOwner.Life || OwnerState.BodyRef!=LatestOwner.BodyRef
        || (LatestOwner.LifePhase==ELDLifePhase::Alive && OwnerState.LifePhase!=ELDLifePhase::Alive));
    LatestOwner=OwnerState;
    if (NewLife)
    {
        Inspected.Invalidate();
        InspectedEpoch=0;
        ClearControls(true);
    }
}

void ALDPlayerController::ClientBodyHitFx_Implementation(ELDObservedBodyHitFx Kind, FVector_NetQuantize Torso, const FGuid& Handle, uint32 Epoch, uint32 OwnLife)
{
    PresentBodyHitFx(Kind, Torso, Handle, Epoch, OwnLife);
}

void ALDPlayerController::PresentBodyHitFx(ELDObservedBodyHitFx Kind, const FVector& Torso, const FGuid& Handle, uint32 Epoch, uint32 OwnLife)
{
    if (Kind == ELDObservedBodyHitFx::PlayerWallImpact)
    {
        if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
        {
            Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::PlayerWallImpact, Torso);
        }
        return;
    }
    // Phase 2C: a body pinned on a wall, by the wall's material (the wall impact, its grit or sparks, a thud).
    if (Kind == ELDObservedBodyHitFx::WallPinConcrete || Kind == ELDObservedBodyHitFx::WallPinRail || Kind == ELDObservedBodyHitFx::WallPinCreation)
    {
        const uint8 Surface = uint8(Kind) - uint8(ELDObservedBodyHitFx::WallPinConcrete);
        if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
        {
            const LDSliceVfx::FWallPinLook Look = LDSliceVfx::WallPinLookOf(Surface);
            Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::PlayerWallImpact, Torso);
            if (Look.DustScale > 0.f) { Effects->PlayPack(LDSliceVfx::EPack::DustRing, Torso, Look.DustScale); }
            if (Look.SparkScale > 0.f) { Effects->PlayPack(LDSliceVfx::EPack::LightningHit, Torso, Look.SparkScale); }
        }
        LDAudioFeel::WallPin(*this, OwnLife != 0, Surface, Torso);
        return;
    }
    const ULDHumanoidVisualComponent* Body = nullptr;
    if (OwnLife)
    {
        const ALDCharacter* Victim = Cast<ALDCharacter>(GetPawn());
        if (Victim && OwnerState.Life == OwnLife) { Body = Victim->Body; }
        else if (Kind == ELDObservedBodyHitFx::FrostTick) { return; }
    }
    else if (Handle.IsValid())
    {
        const ALDWorldViewRelay* Relay = LocalView();
        Body = Relay ? Relay->ReadPresentedBody(Handle, Epoch) : nullptr;
        if (!Body && Kind == ELDObservedBodyHitFx::FrostTick) { return; }
    }
    // Phase 2E action cards: an existing system re-tinted at the shown body's floor or chest, a pack burst and a re-pitched voice.
    if (uint8(Kind) >= uint8(ELDObservedBodyHitFx::CardParry))
    {
        FVector Centre = Torso;
        FVector Foot = Torso;
        FVector Top;
        double Radius = 0;
        if (Body && Body->PresentedPickVolume(Foot, Top, Radius)) { Centre = (Foot + Top) * .5; }
        int32 Step = 0;
        if (Kind == ELDObservedBodyHitFx::CardRapidFire)
        {
            // A barrage's shots climb in pitch while they come within half a second of each other.
            const double NowSeconds = FPlatformTime::Seconds();
            RapidFireStep = NowSeconds - RapidFireAtSeconds < .5 ? RapidFireStep + 1 : 0;
            RapidFireAtSeconds = NowSeconds;
            Step = RapidFireStep;
        }
        if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
        {
            const LDHitVfx::FCardFxLook Look = LDHitVfx::CardFxLookOf(uint8(Kind));
            const FVector At = Look.bFloor ? Effects->FloorUnder(Foot) : Centre;
            if (Look.System != LDSliceVfx::ESystem::Count)
            {
                Effects->PlayFree(Look.System, At, At + FVector(0, 0, 1), Look.Tint, Look.Width, Look.Seconds, LDSliceVfx::FLook());
            }
            // 再给我来一下's "×" stays painted where the marked body stood, bound to nothing.
            if (Look.bCross) { Effects->Slice(nullptr, LDHitVfx::RefreshCrossOf(At, Look), 0.f); }
            if (Look.Pack != LDSliceVfx::EPack::Count && Look.PackScale > 0.f) { Effects->PlayPack(Look.Pack, At, Look.PackScale); }
        }
        LDAudioFeel::CardFx(*this, uint8(Kind), Centre, Step);
        // 淫人王: a caught blow is the duel's turning point, so it holds both bodies, flashes and says so.
        if (ULDBrawlStage* Stage = Kind == ELDObservedBodyHitFx::CardParry ? ULDBrawlStage::Get(GetWorld()) : nullptr) { Stage->NoteParry(Body, Centre, OwnLife != 0); }
        return;
    }
    if (Kind == ELDObservedBodyHitFx::SkillProjectileImpact)
    {
        FVector Centre = Torso;
        FVector Foot, Top;
        double Radius;
        if (Body && Body->PresentedPickVolume(Foot, Top, Radius)) { Centre = (Foot + Top) * .5; }
        if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
        {
#if WITH_DEV_AUTOMATION_TESTS
            if (FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
            {
                UE_LOG(LogLDMatch, Log, TEXT("LD_FAN_IMPACT frame=%llu centre=%s authority=%s own=%u body=%d handle=%s"), GFrameCounter, *Centre.ToString(), *Torso.ToString(), OwnLife, int32(Body != nullptr), *Handle.ToString());
            }
            if (FParse::Param(FCommandLine::Get(), TEXT("LDFanScreenshots")))
            {
                FString Folder, ProbeRole;
                FParse::Value(FCommandLine::Get(), TEXT("LDDemoCombatOutput="), Folder);
                FParse::Value(FCommandLine::Get(), TEXT("LDDemoCombatRole="), ProbeRole);
                const FString Prefix = FPaths::Combine(Folder, FString::Printf(TEXT("%s-%llu"), *ProbeRole, GFrameCounter));
                if (!FScreenshotRequest::IsScreenshotRequested()) { FScreenshotRequest::RequestScreenshot(Prefix+TEXT("-Impact.png"), false, false); }
                const double Until = FPlatformTime::Seconds() + .65;
                TWeakObjectPtr<const ULDHumanoidVisualComponent> Shown(Body);
                FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Shown, Until, Prefix, Centre, Moved=false](float) mutable
                {
                    FVector Bottom, Head;
                    double Width;
                    if (!Shown.IsValid() || !Shown->PresentedPickVolume(Bottom, Head, Width)) { return false; }
                    UE_LOG(LogLDMatch, Log, TEXT("LD_FAN_BODY frame=%llu centre=%s"), GFrameCounter, *((Bottom+Head)*.5).ToString());
                    if (!Moved && FVector::Dist2D((Bottom+Head)*.5, Centre) > 15. && !FScreenshotRequest::IsScreenshotRequested())
                    {
                        Moved = true;
                        FScreenshotRequest::RequestScreenshot(Prefix+TEXT("-Displaced.png"), false, false);
                    }
                    return FPlatformTime::Seconds() < Until;
                }));
            }
#endif
            Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::SkillProjectileImpact, Centre);
        }
        return;
    }
    USceneComponent* Anchor = Body && Body->GetOwner() ? Body->GetOwner()->GetRootComponent() : nullptr;
    if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
    {
        Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::FrostTick, Body ? Body->GetComponentLocation() : FVector(Torso), Anchor);
    }
    // The tick sounds with its effect: 2D on the own body, at the shown body for another.
    LDAudioFeel::BodyCue(*this, OwnLife != 0, ELDAudioCue::FrostTick, Body ? Body->GetComponentLocation() : FVector(Torso));
}

void ALDPlayerController::ClientPlayerDashFx_Implementation(FVector_NetQuantize Centre, FVector_NetQuantizeNormal Direction)
{
    if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
    {
        // The authored ray faces sideways relative to the dash. Correct its yaw in world space.
        const FRotator EffectRotation(0.f, Direction.Rotation().Yaw - 90.f, 0.f);
        Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::PlayerDash, Centre, nullptr, nullptr, 0.f, EffectRotation);
    }
}

void ALDPlayerController::ClientPlayerSpawnFx_Implementation(FVector_NetQuantize Foot)
{
    if (ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
    {
        Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::PlayerSpawn, Foot);
    }
}

void ALDPlayerController::ClientLifeReceipt_Implementation(const FLDOwnerState& State)
{
    if (State.Match<OwnerState.Match || (State.Match==OwnerState.Match
        && (State.Revision<OwnerState.Revision || State.Life<OwnerState.Life))) { return; }
    OwnerState=State;
    OnRep_OwnerState();
}

void ALDPlayerController::ClientDeathRecap_Implementation(const FLDDeathRecapView& Recap)
{
    FString Error;
    if (Recap.FatalCards.Num()>LDDamageRecap::MaxFatalCards) { Error=TEXT("fatal composition above its bound"); }
    if (Recap.Builds.Num()>LDDamageRecap::MaxBuilds
        || Recap.Builds.ContainsByPredicate([](const FLDRecapBuild& Build) { return Build.Cards.Num()>LDDamageRecap::MaxFatalCards; }))
    { Error=TEXT("attacker compositions above their bound"); }
    if (!Error.IsEmpty() || Recap.Match==0 || Recap.Life==0 || Recap.WindowMs<=0 || !LDDamageRecap::ValidateLines(Recap.Lines,Error)
        || !LDDamageRecap::ValidateTimeline(Recap,Error))
    {
        UE_LOG(LogLDMatch,Warning,TEXT("LD_DEATH_RECAP_REJECTED match=%u life=%u reason=%s"),Recap.Match,Recap.Life,
            Error.IsEmpty() ? TEXT("missing match, life or window") : *Error);
        return;
    }
    if (Recap.Match<DeathRecap.Match || (Recap.Match==DeathRecap.Match && Recap.Life<=DeathRecap.Life)) { return; }
    DeathRecap=Recap;
}

void ALDPlayerController::ClientReactionAssist_Implementation(const FLDReactionAssistView& View)
{
    FString Error;
    // The prompt can overtake the replicated own state; it is kept and the feed waits until that state catches up.
    const LDDamageRecap::EAssistKeep Result=LDDamageRecap::KeepReactionAssist(ReactionAssists,ReactionAssistSerial,View,
        OwnerState.Match,OwnerState.Life,ReactionAssistsKept,Error);
    if (Result==LDDamageRecap::EAssistKeep::Invalid)
    {
        UE_LOG(LogLDMatch,Warning,TEXT("LD_REACTION_ASSIST_REJECTED match=%u life=%u reason=%s"),View.Match,View.Life,*Error);
    }
    else if (Result==LDDamageRecap::EAssistKeep::Stale)
    {
        UE_LOG(LogLDMatch,Verbose,TEXT("LD_REACTION_ASSIST_STALE match=%u life=%u reason=%s"),View.Match,View.Life,*Error);
    }
}

void ALDPlayerController::ClientDamageSummary_Implementation(const FLDDamageSummaryView& Summary)
{
    FString Error;
    if (Summary.Match==0 || !Summary.ResultId.IsValid() || !LDDamageRecap::ValidateLines(Summary.Lines,Error))
    {
        UE_LOG(LogLDMatch,Warning,TEXT("LD_DAMAGE_SUMMARY_REJECTED match=%u reason=%s"),Summary.Match,
            Error.IsEmpty() ? TEXT("missing match or result") : *Error);
        return;
    }
    if (Summary.Match<DamageSummary.Match) { return; }
    DamageSummary=Summary;
    // The seats' breakdowns are an addition to the own list: a malformed one drops them all, never the own statistic.
    for (const FLDSeatDamageView& Seat : Summary.Seats)
    {
        if (Summary.Seats.Num()>LDDamageRecap::MaxLines || !Seat.Contender.IsValid() || Seat.RestP2<0
            || Seat.Lines.Num()>LDDamageRecap::SeatLines || (!Seat.bAvailable && (!Seat.Lines.IsEmpty() || Seat.RestP2>0))
            || !LDDamageRecap::ValidateLines(Seat.Lines,Error) || !LDDamageRecap::ValidateSlotDamage(Seat,Error))
        {
            UE_LOG(LogLDMatch,Warning,TEXT("LD_DAMAGE_SUMMARY_SEATS_REJECTED match=%u reason=%s"),Summary.Match,
                Error.IsEmpty() ? TEXT("malformed seat") : *Error);
            DamageSummary.Seats.Reset();
            break;
        }
    }
}

void ALDPlayerController::ClientBuildStats_Implementation(const FLDBuildStatsView& Stats)
{
    FString Error;
    if (Stats.Match==0 || !LDDamageRecap::ValidateLines(Stats.Lines,Error) || Stats.Match<BuildStats.Match
        || (Stats.Match==BuildStats.Match && Stats.Serial<=BuildStats.Serial)) { return; }
    BuildStats=Stats;
}

void ALDPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDPlayerController,OwnerState);
    DOREPLIFETIME(ALDPlayerController,bDevPeaceful);
    DOREPLIFETIME(ALDPlayerController,bDevInvulnerable);
    DOREPLIFETIME(ALDPlayerController,bBenchSpectator);
    DOREPLIFETIME(ALDPlayerController,BenchFocus);
    DOREPLIFETIME_CONDITION(ALDPlayerController,CombatView,COND_OwnerOnly);
}

ALDWorldViewRelay* ALDPlayerController::LocalView() const
{
    if (ALDWorldViewRelay* Found=FoundLocalView.Get(); Found && Found->GetOwner()==this) { return Found; }
    FoundLocalView=nullptr;
    for (TActorIterator<ALDWorldViewRelay> It(GetWorld());It;++It)
    { if (It->GetOwner()==this) { FoundLocalView=*It; break; } }
    return FoundLocalView.Get();
}

void ALDPlayerController::ClientIntentResult_Implementation(uint32 Request,const FString& Reason)
{
    if (Request)
    {
        if (SeenIntentResults.ContainsByPredicate([&](const auto& Result) { return Result.Key==Request && Result.Value==Reason; })) { return; }
        if (SeenIntentResults.Num()>=128) { SeenIntentResults.RemoveAt(0); }
        SeenIntentResults.Emplace(Request,Reason);
    }
    if (IntentFeedbackSerial==MAX_uint32)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_INTENT_FEEDBACK_EXHAUSTED"));
        return;
    }
    ++IntentFeedbackSerial;
    IntentFeedback=Reason;
}

void ALDPlayerController::ClearControls(bool LifeChanged)
{
    if (LifeChanged) { Navigation->ResetLife(); }
    else { Navigation->Stop(); }
    Navigation->Recenter(false);
    if (!HasAuthority())
    {
        if (auto* Body=Cast<ALDCharacter>(GetPawn()))
        {
            Body->ConsumeMovementInputVector();
            auto* Movement=Body->GetCharacterMovement();
            if (Movement->IsFalling()) { Movement->Velocity.X=Movement->Velocity.Y=0; }
            else { Movement->StopMovementImmediately(); }
        }
    }
}

void ALDPlayerController::FlushPressedKeys()
{
    Super::FlushPressedKeys();
    // The engine also flushes when a panel or Settings takes keyboard focus inside this window: that only ends local
    // gestures. Losing OS focus is Navigation's single Stop (MOVEMENT_INPUT_AND_CAMERA input ownership).
    ReleaseLocalInput();
}

void ALDPlayerController::SetMenuOpen(bool bOpen)
{
    // The menu and Settings suppress new world commands only: an accepted order keeps its heartbeat and the body
    // keeps following its path underneath (MOVEMENT_INPUT_AND_CAMERA input ownership).
    bControlsSuppressed=bOpen;
    ReleaseLocalInput();
    FInputModeGameAndUI Mode;
    Mode.SetHideCursorDuringCapture(false);
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    if (bOpen && RootUI) { Mode.SetWidgetToFocus(RootUI->TakeWidget()); }
    SetInputMode(Mode);
    // A match with a single human (the Listen Host alone with its AI) pauses while the menu or Settings is open; with other
    // humans in the room the match runs on underneath (APP_SPEC §8).
    if (HasAuthority() && IsLocalController() && GetWorld())
    {
        const auto* Authority=GetWorld()->GetAuthGameMode<ALDGameMode>();
        const bool bPause=bOpen && Authority && Authority->IsSoloPlay();
        if (bPause!=GetWorld()->IsPaused())
        {
            UGameplayStatics::SetGamePaused(this,bPause);
            int64 NowMs=-1;
            ReadDemoAuthorityTimeMs(NowMs);
            UE_LOG(LogLDNet,Log,TEXT("LD_PAUSE state=%s t=%lld by=%s"),bPause ? TEXT("on") : TEXT("off"),NowMs,
                PlayerState ? *PlayerState->GetPlayerName() : TEXT("-"));
            Trace().OnPauseChanged();
        }
    }
}

void ALDPlayerController::UpdateCameraManager(float DeltaSeconds)
{
    bool bDevArtCapture=false;
#if WITH_DEV_AUTOMATION_TESTS
    bDevArtCapture=DevArtCaptureCamera.IsValid();
#endif
    // The winner moment owns the view while it runs; the ordinary camera resumes after it.
    const bool bWinnerView=GetLocalPlayer()&&!IsFrontend()&&!bDevArtCapture&&!IsDevFreeCameraActive()&&UpdateWinnerCamera(DeltaSeconds);
    if (GetLocalPlayer())
    {
        if (!IsFrontend()&&!bWinnerView) { UpdateLocalViewTarget(); }
        if (auto* Active=Cast<ALDCharacter>(GetPawn())) { Active->UpdateOwnerPresentation(DeltaSeconds); }
        if (!bDevArtCapture && !IsDevFreeCameraActive() && !bWinnerView) { Navigation->UpdateLocalCamera(DeltaSeconds); }
    }
    Super::UpdateCameraManager(DeltaSeconds);
    if (!bDevArtCapture && GetLocalPlayer() && !IsFrontend() && PlayerCameraManager)
    {
        LastCameraPose=FTransform(PlayerCameraManager->GetCameraRotation(),PlayerCameraManager->GetCameraLocation());
        LastCameraFOV=PlayerCameraManager->GetFOVAngle();
        bHasCameraPose=true;
    }
}

void ALDPlayerController::PlayerTick(float Delta)
{
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDPlayerTick_Engine);
        Super::PlayerTick(Delta);
    }
    InitializeLocalUI();
    if (RootUI) { RootUI->SyncWorldRendering(); }
    TickDevTestInput(Delta);
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDPlayerTick_Inputs);
        UpdateV05Inputs(Delta);
    }
    SyncBarrageAim();
    UpdateDownedView(Delta);
    UpdateMusic();
    if (!GetLocalPlayer() || IsFrontend()) { return; }
    ReportBrawlEffects();
    TRACE_CPUPROFILER_EVENT_SCOPE(LDPlayerTick_PlaytestTrace);
    Trace().Tick(*this);
}

void ALDPlayerController::ReportBrawlEffects()
{
    const ALDBrawlBoard* Board=ALDBrawlBoard::Find(GetWorld());
    if (!Board || EffectsReportedFor.Get()==Board) { return; }
    // A machine that draws nothing has nothing to load.
    const ULDImpactFxSubsystem* Effects=FApp::CanEverRender() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (Effects && !Effects->IsReady()) { return; }
    EffectsReportedFor=Board;
    ServerBrawlEffectsReady();
}

void ALDPlayerController::UpdateDownedView(float DeltaSeconds)
{
    if (!GetLocalPlayer()) { return; }
    const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
    const bool bInMatch=!IsFrontend() && Public && OwnerState.Match!=0 && Public->PublicMatch.Generation==OwnerState.Match
        && Public->PublicMatch.Phase!=ELDMatchPhase::Results;
    // A watcher looks at someone else's fight, in full colour.
    const bool bDown=bInMatch && OwnerState.LifePhase==ELDLifePhase::Dead && !IsWatching();
    // 淫人王 has no wait to come back from: the picture keeps its colour and never sweeps (ULDBrawlStage).
    if (LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl) { return; }
    // Only the accepted owner state's Dead -> Alive stands the body up again: the sweep and the camera drop start here.
    if (RespawnView.Observe(bInMatch ? OwnerState.Match : 0u, bDown, bInMatch && OwnerState.LifePhase==ELDLifePhase::Alive, FPlatformTime::Seconds()))
    { SweepGrey=DownedMix; }
    const double SweepAge=RespawnView.Age(FPlatformTime::Seconds());
    const bool bSweeping=SweepAge>=0. && !LDCameraMotion::SweepAt(SweepAge).bDone && !bDown;
    DownedMix=FMath::FInterpConstantTo(DownedMix,bDown?1.f:0.f,DeltaSeconds,bDown?3.3f:2.f);
    // While the sweep carries the grey out the camera's own saturation must not fade it a second time.
    if (bSweeping && SweepView) { DownedMix=0.f; }
    const AActor* View=GetViewTarget();
    const bool bShake=Controls && Controls->bCameraShake;
    const bool bBlur=bShake && SweepAge>=0. && LDCameraMotion::RespawnBlur(SweepAge)>0.f;
    UCameraComponent* Camera=(DownedMix>0.f || bSweeping || bBlur || bRespawnBlur) && View ? View->FindComponentByClass<UCameraComponent>() : nullptr;
    // A camera no longer looked through keeps no grey.
    if (UCameraComponent* Last=DownedCamera.Get(); Last && Last!=Camera)
    {
        Last->PostProcessSettings.bOverride_ColorSaturation=false;
        Last->PostProcessSettings.ColorSaturation=FVector4(1.,1.,1.,1.);
        Last->PostProcessSettings.bOverride_MotionBlurAmount=false;
    }
    // An idle view carries no sweep pass: the material leaves the blendables once nothing is grey.
    if (UCameraComponent* Swept=SweepCamera.Get(); Swept && Swept!=Camera && SweepView)
    { Swept->PostProcessSettings.RemoveBlendable(SweepView); SweepCamera=nullptr; }
    DownedCamera=Camera;
    if (!Camera) { bRespawnBlur=false; return; }
    // The drop's light motion blur over its first RespawnBlurSeconds (only with camera motion on), then the camera's own again.
    if (bBlur)
    {
        const bool bReduced=Controls && Controls->bReduceCombatEffects;
        Camera->PostProcessSettings.bOverride_MotionBlurAmount=true;
        Camera->PostProcessSettings.MotionBlurAmount=LDCameraMotion::RespawnBlurAmount*LDCameraMotion::RespawnBlur(SweepAge)*(bReduced ? .45f : 1.f);
        bRespawnBlur=true;
    }
    else if (bRespawnBlur) { Camera->PostProcessSettings.bOverride_MotionBlurAmount=false; bRespawnBlur=false; }
    // The grey through the sweep material (all of the view while down, outside the growing circle while it sweeps); without
    // the material, the camera's whole-screen saturation as before.
    if (ApplySweep(*Camera,bSweeping ? SweepGrey : DownedMix,bSweeping ? SweepAge : -1.))
    {
        Camera->PostProcessSettings.bOverride_ColorSaturation=false;
        Camera->PostProcessSettings.ColorSaturation=FVector4(1.,1.,1.,1.);
        return;
    }
    Camera->PostProcessSettings.bOverride_ColorSaturation=DownedMix>0.f;
    Camera->PostProcessSettings.ColorSaturation=FVector4(1.,1.,1.,FMath::Lerp(1.,double(LDCameraMotion::DownedSaturation),double(DownedMix)));
}

bool ALDPlayerController::ApplySweep(UCameraComponent& Camera, float Grey, double SweepAge)
{
    if (!SweepView && !bSweepTried)
    {
        bSweepTried=true;
        const FString Path=LDCameraMotion::SweepMaterial;
        if (UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,*(Path+TEXT(".")+FPackageName::GetShortName(Path)),nullptr,LOAD_NoWarn|LOAD_Quiet))
        { SweepView=UMaterialInstanceDynamic::Create(Base,this); }
        else { UE_LOG(LogLDUI,Display,TEXT("LD_RESPAWN_SWEEP_MISSING %s: the downed view uses the camera's saturation."),*Path); }
    }
    if (!SweepView) { return false; }
    if (SweepCamera.Get()!=&Camera)
    {
        if (UCameraComponent* Old=SweepCamera.Get()) { Old->PostProcessSettings.RemoveBlendable(SweepView); }
        Camera.PostProcessSettings.AddBlendable(SweepView,1.f);
        SweepCamera=&Camera;
    }
    int32 ViewW=0,ViewH=0;
    GetViewportSize(ViewW,ViewH);
    const FVector2D Size(FMath::Max(ViewW,1),FMath::Max(ViewH,1));
    float Radius=0.f,Lift=0.f;
    FVector2D Centre(.5,.5);
    if (SweepAge>=0.)
    {
        const LDCameraMotion::FSweep Sweep=LDCameraMotion::SweepAt(SweepAge);
        // The circle opens from the body's place on screen and reaches the farthest corner at the end.
        if (const APawn* Own=GetPawn())
        {
            const ALDCharacter* Body=Cast<ALDCharacter>(Own);
            FVector2D At;
            if (ProjectWorldLocationToScreen(Body?Body->PresentedLocation():Own->GetActorLocation(),At,true)) { Centre=At/Size; }
        }
        // A radius of 0 greys the whole view, so the circle starts just above it.
        Radius=FMath::Max(1.f,Sweep.Reach*float(Size.Size()));
        Lift=Sweep.Lift;
    }
    SweepView->SetScalarParameterValue(LDCameraMotion::SweepGreyParameter,Grey);
    SweepView->SetScalarParameterValue(LDCameraMotion::SweepRadiusParameter,Radius);
    SweepView->SetScalarParameterValue(LDCameraMotion::SweepFeatherParameter,LDCameraMotion::SweepFeatherPx*float(Size.Y)/1080.f);
    SweepView->SetScalarParameterValue(LDCameraMotion::SweepLiftParameter,Lift);
    SweepView->SetVectorParameterValue(LDCameraMotion::SweepCentreParameter,FLinearColor(float(Centre.X),float(Centre.Y),0.f,0.f));
    SweepView->SetVectorParameterValue(LDCameraMotion::SweepViewportParameter,FLinearColor(float(Size.X),float(Size.Y),0.f,0.f));
    return true;
}

void ALDPlayerController::UpdateMusic()
{
    if (!GetLocalPlayer()) { return; }
    UGameInstance* Instance = GetGameInstance();
    auto* AudioOutput = Instance ? Instance->GetSubsystem<ULDAudioSubsystem>() : nullptr;
    if (!AudioOutput) { return; }
    FLDMusicInput Input;
    Input.bFrontend = IsFrontend();
    if (const auto* Public = GetWorld()->GetGameState<ALDGameState>()) { Input.Public = &Public->PublicMatch; Input.EndedAtMs = Public->MatchResult.EndedAtMs; }
    Input.bClock = ReadDemoAuthorityTimeMs(Input.NowMs);
    if (const ALDWorldViewRelay* Relay = LocalView()) { Input.BossMusic = &Relay->ReadBossMusic(); }
    if (const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld())) { Input.Brawl = &Board->GetView(); }
    AudioOutput->SetMusic(LDAudio::SelectMusic(Input));
    // The markers are presentation-only points of the saved level: read once, as the place names are.
    if (!bAmbienceMarkersRead && !Input.bFrontend)
    {
        bAmbienceMarkersRead = true;
        for (TActorIterator<ALDLayoutPoint> It(GetWorld()); It; ++It)
        {
            if (It->PlaceName.IsEmpty() && It->Ambience == ELDAmbience::Street) { continue; }
            AmbienceMarkers.Add({ FVector2D(It->GetActorLocation()), It->Ambience });
        }
    }
    const AActor* View = PlayerCameraManager ? PlayerCameraManager->GetViewTarget() : nullptr;
    AudioOutput->SetBossMusic(View ? LDAudio::SelectBossMusic(Input, View->GetActorLocation()) : FLDBossMusicRequest());
    AudioOutput->SetAmbience(View ? LDAudio::SelectAmbience(Input, FVector2D(View->GetActorLocation()), AmbienceMarkers) : ELDAmbience::Count);
    TArray<ELDAudioCue> Weather;
    LDAudio::SelectWeather(Input, Weather);
    AudioOutput->SetWeather(Weather);
}

#if WITH_DEV_AUTOMATION_TESTS
void ALDPlayerController::SetDevArtCaptureCamera(ACameraActor* Camera)
{ DevArtCaptureCamera=Camera; }
#endif

bool ALDPlayerController::UpdateWinnerCamera(float DeltaSeconds)
{
    // 淫人王 stays on its dancing champion for the whole results page, not only for the moment.
    const bool bBrawl=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
    const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
    const FLDResultView* Moment=!bBrawl?ActiveWinnerMoment():Public && Public->PublicMatch.Phase==ELDMatchPhase::Results
        && Public->PublicMatch.Generation!=0 && Public->PublicMatch.Generation==OwnerState.Match && Public->MatchResult.ResultId.IsValid()
        && Public->MatchResult.ResultId==Public->PublicMatch.ResultId?&Public->MatchResult:nullptr;
    // Without a champion (无人获胜) the moment is only its banner; the camera stays where it was.
    if (!Moment || !Moment->Winner.IsValid() || Moment->WinnerAtCm.IsZero())
    {
        if (IsValid(WinnerCamera)) { WinnerCamera->Destroy(); }
        WinnerCamera=nullptr;
        ClearWinnerBody();
        return false;
    }
    if (!IsValid(WinnerCamera))
    {
        WinnerCamera=GetWorld()->SpawnActor<ACameraActor>();
        if (!WinnerCamera)
        {
            UE_LOG(LogLDUI,Error,TEXT("LD_WINNER_CAMERA_CREATION_FAILED"));
            return false;
        }
        const float ArmLength=Controls?Controls->Zoom:LDCamera::DefaultArmLength;
        WinnerCameraFrom=bHasCameraPose?LastCameraPose:ALDCharacter::DefaultArmCameraPose(Moment->WinnerAtCm,ArmLength);
        WinnerCameraAge=0.f;
        auto* Camera=WinnerCamera->GetCameraComponent();
        Camera->FieldOfView=bHasCameraPose?LastCameraFOV:LDCamera::FieldOfView;
        Camera->PostProcessSettings.bOverride_MotionBlurAmount=true;
        Camera->PostProcessSettings.MotionBlurAmount=0;
        // Like the play camera: no level volume's lens fringe or grain (ALDCharacter's camera tick).
        Camera->PostProcessSettings.bOverride_SceneFringeIntensity=true;Camera->PostProcessSettings.SceneFringeIntensity=0.f;
        Camera->PostProcessSettings.bOverride_FilmGrainIntensity=true;Camera->PostProcessSettings.FilmGrainIntensity=0.f;
    }
    // A short push: from the last pose to the champion at the closest zoom, easing in and out over the first 1.2 s.
    WinnerCameraAge+=FMath::Max(0.f,DeltaSeconds);
    if (bBrawl)
    {
        WinnerCamera->SetActorTransform(LDBrawlShow::CrownPose(Moment->WinnerAtCm,WinnerCameraAge));
        if (ULDBrawlStage* Stage=ULDBrawlStage::Get(GetWorld())) { Stage->LightCrown(Moment->WinnerAtCm); }
        if (GetViewTarget()!=WinnerCamera) { SetViewTarget(WinnerCamera); }
        ShowWinnerBody(*Moment);
        ALDCharacter* Own=IsValid(WinnerBody)?nullptr:Cast<ALDCharacter>(GetPawn());
        ULDHumanoidVisualComponent* Visual=IsValid(WinnerBody)?WinnerBody->FindComponentByClass<ULDHumanoidVisualComponent>():Own?Own->Body.Get():nullptr;
        if (ULDBrawlStage* Stage=ULDBrawlStage::Get(GetWorld()); Stage && Visual && IsValid(WinnerBody)) { Visual->DressBrawl(Stage->LookOfSeat(Visual->PaletteSlot())); }
        // The champion faces the camera (south) and dances.
        if (Own) { Own->SetFacing(90.f); }
        if (UAnimSequence* Dance=ULDBrawlStage::DanceClip(); Visual && Dance && Dance->GetPlayLength()>0.f)
        {
            Visual->HoldPose(Dance,FMath::Fmod(WinnerCameraAge,Dance->GetPlayLength()),true);
            if (!Own) { Visual->Animate(FVector::ZeroVector,DeltaSeconds); }
        }
        return true;
    }
    const float Alpha=FMath::InterpEaseInOut(0.f,1.f,FMath::Clamp(WinnerCameraAge/1.2f,0.f,1.f),2.f);
    const float HalfHeight=GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    const FTransform To=ALDCharacter::DefaultArmCameraPose(Moment->WinnerAtCm+FVector(0,0,HalfHeight),LDCamera::MinArmLength);
    FTransform Pose;
    Pose.Blend(WinnerCameraFrom,To,Alpha);
    // A2 定局: while the decisive seal slams down the camera leans in on the champion by up to 12% and settles back.
    if (!ULDResultReport::SealOf(*Moment).IsEmpty())
    {
        const float SealFactor=LDCameraMotion::SealArmFactor(WinnerCameraAge,ULDResultReport::SealSeconds);
        const FVector Focus=Moment->WinnerAtCm+FVector(0,0,HalfHeight);
        Pose.SetLocation(Focus+(Pose.GetLocation()-Focus)*SealFactor);
    }
    WinnerCamera->SetActorTransform(Pose);
    if (GetViewTarget()!=WinnerCamera) { SetViewTarget(WinnerCamera); }
    ShowWinnerBody(*Moment);
    return true;
}

void ALDPlayerController::ShowWinnerBody(const FLDResultView& Moment)
{
    // Observed proxies left from the stopped vision stream would stand beside (or for) the champion until they time out.
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It) { if (!It->IsHidden()) { It->SetActorHiddenInGame(true); } }
    bWinnerMomentHidesProxies=true;
    if (IsValid(WinnerBody)) { return; }
    // The champion's own machine shows its own body while it has one; a champion still waiting to respawn (a timeout win
    // counts the dead too) has none, so it gets the stand-in like every other machine.
    if (Moment.Winner==OwnerState.ContenderId && IsValid(GetPawn())) { return; }
    // Result rows follow the locked start roster, whose order is the contender's identity slot.
    const int32 Row=Moment.Rows.IndexOfByPredicate([&Moment](const FLDResultRow& Each){ return Each.ContenderId==Moment.Winner; });
    if (Row==INDEX_NONE)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_WINNER_BODY_NO_ROW result=%s"),*Moment.ResultId.ToString());
        return;
    }
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags|=RF_Transient;
    Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    WinnerBody=GetWorld()->SpawnActor<AActor>(Spawn);
    if (!WinnerBody)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_WINNER_BODY_CREATION_FAILED"));
        return;
    }
    auto* Visual=NewObject<ULDHumanoidVisualComponent>(WinnerBody,NAME_None,RF_Transient);
    WinnerBody->SetRootComponent(Visual);
    WinnerBody->AddInstanceComponent(Visual);
    Visual->RegisterComponent();
    // Feet on the recorded spot, facing where the camera came from.
    const float HalfHeight=GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    const FVector Toward=WinnerCameraFrom.GetLocation()-Moment.WinnerAtCm;
    WinnerBody->SetActorLocationAndRotation(Moment.WinnerAtCm+FVector(0,0,HalfHeight),FRotator(0,Toward.Rotation().Yaw,0));
    Visual->ApplyPalette(uint8(FMath::Min(Row,int32(ALDCharacter::ContenderPresentations)-1)));
    Visual->Animate(FVector::ZeroVector,0.f);
}

void ALDPlayerController::ClearWinnerBody()
{
    if (IsValid(WinnerBody)) { WinnerBody->Destroy(); }
    WinnerBody=nullptr;
    if (!bWinnerMomentHidesProxies) { return; }
    bWinnerMomentHidesProxies=false;
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It) { It->SetActorHiddenInGame(false); }
}

bool ALDPlayerController::UpdateBenchCamera()
{
    const ALDWorldViewRelay* Relay=LocalView();
    const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
    if (!Read.Frame || Read.Status==ELDObservedViewStatus::Unavailable
        || Read.Frame->Footprint.SourceStatus!=ELDObservationSource::ActiveBody)
    {
        // 淫人王: between two balls the followed body is gone for a moment; the picture stays on its ring.
        return ULDBrawlStage::Get(GetWorld()) && IsValid(BenchCamera) && GetViewTarget()==BenchCamera;
    }
    const float ArmLength=Controls?Controls->Zoom:LDCamera::DefaultArmLength;
    const float HalfHeight=GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    FTransform Target=ALDCharacter::DefaultArmCameraPose(FVector(Read.Frame->Footprint.SourceFeetCm)+FVector(0,0,HalfHeight),ArmLength);
    if (!IsValid(BenchCamera))
    {
        BenchCamera=GetWorld()->SpawnActor<ACameraActor>();
        if (!BenchCamera)
        {
            UE_LOG(LogLDUI,Error,TEXT("LD_BENCH_CAMERA_CREATION_FAILED"));
            return false;
        }
        BenchCamera->SetActorTransform(Target);
        auto* Camera=BenchCamera->GetCameraComponent();
        Camera->FieldOfView=LDCamera::FieldOfView;
        Camera->PostProcessSettings.bOverride_MotionBlurAmount=true;
        Camera->PostProcessSettings.MotionBlurAmount=0;
        // Like the play camera: no level volume's lens fringe or grain (ALDCharacter's camera tick).
        Camera->PostProcessSettings.bOverride_SceneFringeIntensity=true;Camera->PostProcessSettings.SceneFringeIntensity=0.f;
        Camera->PostProcessSettings.bOverride_FilmGrainIntensity=true;Camera->PostProcessSettings.FilmGrainIntensity=0.f;
    }
    // Frames arrive at the publication rate: the view glides after the focus instead of stepping; a new focus jumps.
    const float Delta=GetWorld()?GetWorld()->GetDeltaSeconds():0.f;
    // 淫人王 frames both fighters for a watcher as for themselves, with its own glide.
    if (ULDBrawlStage* Stage=ULDBrawlStage::Get(GetWorld()))
    {
        const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
        const int32 Seat=Public?LDHUD::SeatOf(Public->DemoLobby,BenchFocus):int32(INDEX_NONE);
        FVector Framed;
        if (Stage->FrameWatched(Seat==INDEX_NONE?MAX_uint8:uint8(Seat),FVector(Read.Frame->Footprint.SourceFeetCm)+FVector(0,0,HalfHeight),Delta,Framed))
        {
            Target=ALDCharacter::DefaultArmCameraPose(Framed,ArmLength*Stage->ArmFactor());
            BenchCamera->SetActorLocationAndRotation(Target.GetLocation(),Target.GetRotation());
            if (GetViewTarget()!=BenchCamera) { SetViewTarget(BenchCamera); }
            return true;
        }
    }
    const FVector From=BenchCamera->GetActorLocation();
    const bool bJump=FVector::Dist2D(From,Target.GetLocation())>ArmLength*2.f;
    BenchCamera->SetActorLocationAndRotation(bJump?Target.GetLocation():FMath::VInterpTo(From,Target.GetLocation(),Delta,8.f),Target.GetRotation());
    if (GetViewTarget()!=BenchCamera) { SetViewTarget(BenchCamera); }
    return true;
}

void ALDPlayerController::UpdateLocalViewTarget()
{
    if (IsValid(DevFreeCamera))
    {
        if (GetViewTarget() != DevFreeCamera) { SetViewTarget(DevFreeCamera); }
        return;
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (auto* CaptureCamera=DevArtCaptureCamera.Get())
    {
        if (GetViewTarget()!=CaptureCamera) { SetViewTarget(CaptureCamera); }
        return;
    }
#endif
    if (auto* Active=Cast<ALDCharacter>(GetPawn()))
    {
        // Possession and the owner life receipt travel independently. Always bind the actual local body before
        // evaluating the camera, even if a late engine restart/reset previously selected the controller.
        if (GetViewTarget()!=Active) { SetViewTarget(Active); }
        if (IsValid(WaitingCamera))
        {
            WaitingCamera->Destroy();
            WaitingCamera=nullptr;
        }
        if (IsValid(BenchCamera)) { BenchCamera->Destroy(); BenchCamera=nullptr; }
        return;
    }
    if (IsWatching() && UpdateBenchCamera()) { return; }
    if (!IsWatching() && IsValid(BenchCamera)) { BenchCamera->Destroy(); BenchCamera=nullptr; }
    // A missing replicated pawn does not mean the owner life receipt has caught up. Keep the last rendered pose
    // through this gap instead of exposing the controller's origin or a newly spawned pawn's default arm position.
    if (!IsValid(WaitingCamera))
    {
        WaitingCamera=GetWorld()->SpawnActor<ACameraActor>();
        if (!WaitingCamera)
        {
            UE_LOG(LogLDUI,Error,TEXT("LD_DEMO_CAMERA_CREATION_FAILED"));
            return;
        }
        const float ArmLength=Controls?Controls->Zoom:LDCamera::DefaultArmLength;
        WaitingCamera->SetActorTransform(bHasCameraPose ? LastCameraPose
            : ALDCharacter::DefaultArmCameraPose(FVector::ZeroVector,ArmLength));
        auto* Camera=WaitingCamera->GetCameraComponent();
        Camera->FieldOfView=bHasCameraPose ? LastCameraFOV : LDCamera::FieldOfView;
        Camera->PostProcessSettings.bOverride_AutoExposureMinBrightness=true;
        Camera->PostProcessSettings.AutoExposureMinBrightness=0;
        Camera->PostProcessSettings.bOverride_AutoExposureMaxBrightness=true;
        Camera->PostProcessSettings.AutoExposureMaxBrightness=0;
        Camera->PostProcessSettings.bOverride_MotionBlurAmount=true;
        Camera->PostProcessSettings.MotionBlurAmount=0;
        // Like the play camera: no level volume's lens fringe or grain (ALDCharacter's camera tick).
        Camera->PostProcessSettings.bOverride_SceneFringeIntensity=true;Camera->PostProcessSettings.SceneFringeIntensity=0.f;
        Camera->PostProcessSettings.bOverride_FilmGrainIntensity=true;Camera->PostProcessSettings.FilmGrainIntensity=0.f;
    }
    if (GetViewTarget()!=WaitingCamera) { SetViewTarget(WaitingCamera); }
}
