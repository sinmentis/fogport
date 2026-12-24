#include "Character/LDCharacter.h"
#include "Character/LDBrawlStage.h"
#include "Core/LDLog.h"
#include "Character/LDCameraMotion.h"
#include "Character/LDCameraSettings.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDHitFeel.h"
#include "Character/LDCastLook.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDImpactFx.h"
#include "Audio/LDAudioFeel.h"
#include "Camera/CameraComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerState.h"
#include "Components/CapsuleComponent.h"
#include "Net/UnrealNetwork.h"
#include "Framework/LDPlayerController.h"
#include "Vision/LDWorldViewRelay.h"
#include "Framework/LDGameState.h"
#include "UI/LDHUDModel.h"
#include "UI/LDControlSettings.h"
#include "Framework/LDDemoEntry.h"
#include "Combat/LDCombatCues.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDMomentum.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Region/LDMapRegistry.h"
#include "Navigation/LDNavigationComponent.h"

const FName ALDCharacter::BodyComponentName(TEXT("SharedBody"));
const FName ALDCharacter::CameraArmComponentName(TEXT("CameraArm"));
const FName ALDCharacter::CameraComponentName(TEXT("Camera"));

ALDCharacter::ALDCharacter(const FObjectInitializer& ObjectInitializer)
    // The Demo presents bodies only through SharedBody, so the inherited optional character mesh is never created.
    : Super(ObjectInitializer.SetDefaultSubobjectClass<ULDCharacterMovementComponent>(ACharacter::CharacterMovementComponentName)
        .DoNotCreateDefaultSubobject(ACharacter::MeshComponentName))
{
    PrimaryActorTick.bCanEverTick = true;
    bReplicates = true;
    bOnlyRelevantToOwner = true;
    bAlwaysRelevant = false;
    bUseControllerRotationYaw = false;
    GetCapsuleComponent()->InitCapsuleSize(28,90);
    // #97: bodies block each other (contenders, camp members and the Boss; user: "right now characters walk through each
    // other without collision, add collision"). Only the dash passes through bodies (ULDCharacterMovementComponent).
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
    GetCapsuleComponent()->SetCanEverAffectNavigation(false);
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->MaxAcceleration = 8000;
    Movement->BrakingDecelerationWalking = 8000;
    // Small steps and terrain seams use native CMC step-up. Taller faces remain blocking; there is no mantle or jump.
    Movement->MaxStepHeight = 35;
    Movement->bMaintainHorizontalGroundVelocity = true;
    Movement->SetWalkableFloorAngle(50);
    // Native ledge checks retain support; elevation changes use walkable ramps or small steps.
    Movement->bCanWalkOffLedges = false;
    Movement->bCanWalkOffLedgesWhenCrouching = false;
    Movement->bOrientRotationToMovement = false;
    Movement->bRunPhysicsWithNoController = true;
    Movement->NavAgentProps.bCanJump = false;
    Body = CreateOptionalDefaultSubobject<ULDHumanoidVisualComponent>(BodyComponentName);
    CameraArm = CreateOptionalDefaultSubobject<USpringArmComponent>(CameraArmComponentName);
    Camera = CreateOptionalDefaultSubobject<UCameraComponent>(CameraComponentName);
    if (!Body || !CameraArm || !Camera) { return; }
    Body->SetupAttachment(GetRootComponent());
    Body->SetVisibility(false,true);
    CameraArm->SetupAttachment(GetRootComponent());
    CameraArm->SetUsingAbsoluteLocation(true);
    CameraArm->SetUsingAbsoluteRotation(true);
    CameraArm->SetRelativeRotation(FRotator(LDCamera::Pitch,LDCamera::Yaw,0));
    CameraArm->TargetArmLength = LDCamera::DefaultArmLength;
    CameraArm->TargetOffset = FVector(0,0,LDCamera::TargetOffsetZ);
    CameraArm->bDoCollisionTest = false;
    Camera->SetupAttachment(CameraArm);
    Camera->FieldOfView = LDCamera::FieldOfView;
    LDCamera::ApplyFixedExposure(Camera->PostProcessSettings);
    Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;
    Camera->PostProcessSettings.MotionBlurAmount = 0;
}

void LDCamera::ApplyFixedExposure(FPostProcessSettings& Settings)
{
    Settings.bOverride_AutoExposureMethod = true;
    Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
    Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Settings.AutoExposureApplyPhysicalCameraExposure = false;
    Settings.bOverride_AutoExposureBias = true;
    Settings.AutoExposureBias = 0.0f;
    Settings.bOverride_AutoExposureMinBrightness = true;
    Settings.bOverride_AutoExposureMaxBrightness = true;
    Settings.AutoExposureMinBrightness = 1.0f;
    Settings.AutoExposureMaxBrightness = 1.0f;
}

bool ALDCharacter::ConfigureDemoMovement(const FLDDemoContentSnapshot& Content, FString& Error)
{
    FCollisionShape Capsule;
    if (!ULDMapRegistry::ContentCapsule(Content, Capsule, Error)) { return false; }
    const auto& Speed = Content.Get().Parameters.MoveSpeedCmPerSec.Base;
    if (Speed.Denominator <= 0)
    {
        Error = TEXT("Demo movement speed has a nonpositive denominator.");
        return false;
    }
    const double NativeSpeed = double(Speed.Numerator) / double(Speed.Denominator);
    if (!FMath::IsFinite(NativeSpeed) || NativeSpeed <= 0 || NativeSpeed > MAX_flt)
    {
        Error = TEXT("Demo movement speed is outside the native movement range.");
        return false;
    }
    auto* Movement = CastChecked<ULDCharacterMovementComponent>(GetCharacterMovement());
    GetCapsuleComponent()->SetCapsuleSize(Capsule.GetCapsuleRadius(), Capsule.GetCapsuleHalfHeight());
    // A reshape broadcasts no move: the step's body list (LDBodyNear) reads this capsule live from here on.
    Movement->NoteBodyMoved();
    Movement->NavAgentProps.AgentRadius = Capsule.GetCapsuleRadius();
    Movement->NavAgentProps.AgentHeight = Capsule.GetCapsuleHalfHeight() * 2;
    Movement->MaxWalkSpeed = float(NativeSpeed);
    Error.Reset();
    return true;
}

void ALDCharacter::BeginPlay()
{
    Super::BeginPlay();
    // Constructor attachments may not yet be registered; hide the complete body before its first frame.
    if (Body) { Body->SetVisibility(false,true); }
    FString Error;
    if (!LDDemoEntry::IsWorldMap(GetWorld()))
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_DEMO_BODY_CONFIGURATION_REJECTED Body creation is outside the registered Demo world."));
        Destroy();
        return;
    }
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDDemoEntry::LoadRuntimeContent(Content,Error) || !ConfigureDemoMovement(*Content,Error))
    {
        UE_LOG(LogLDNav,Error,TEXT("LD_DEMO_BODY_CONFIGURATION_REJECTED %s"),*Error);
        Destroy();
        return;
    }
    if (HasAuthority()) { GetCharacterMovement()->SetComponentTickEnabled(false); }
    PredictWindupMs=Content->Get().Parameters.BasicAttackWindupMs;
    ComboResetMs=Content->Get().Parameters.Combo.ResetMs;
    // The look is built when the body is first shown (EnsureLook), not here: most bodies are never shown on this machine.
}

void ALDCharacter::Tick(float Delta)
{
    Super::Tick(Delta);
    auto* PC=Cast<ALDPlayerController>(GetController());
    const bool OwnBody=PC && PC->GetLocalPlayer() && PC->GetPawn()==this
        && PC->OwnerState.LifePhase==ELDLifePhase::Alive && PC->OwnerState.BodyRef.IsValid();
    if (OwnBody) { EnsureLook(); }
    // Only on a change: a propagated SetVisibility rebuilds the render state of every part under the body, even unchanged.
    if (Body->GetVisibleFlag()!=OwnBody) { Body->SetVisibility(OwnBody,true); }
    if (!OwnBody) { return; }
    ShownLife=PC->OwnerState.Life;
    // The own body shows the cue and markers others see, from its own Combat projection at the public clock.
    const FLDCombatOwnerView& View=PC->CombatView;
    int64 NowMs=0;
    LDCombatCues::FCue Selected;
    TArray<FLDObservedStatus> Statuses;
    const bool bCurrentView=PresentationOwnerView(View,PC->OwnerState,PC->ReadDemoAuthorityTimeMs(NowMs));
    if (bCurrentView)
    {
        Selected=LDCombatCues::Select(View.Cues,NowMs);
        for (const FLDCombatStatusView& Status : View.Statuses)
        {
            if (!Status.bIsPassive && (Status.ExpiresAtMs==0 || NowMs<Status.ExpiresAtMs))
            { Statuses.Add({Status.StatusId,Status.Stacks,Status.ExpiresAtMs}); }
        }
        if (NowMs<PC->OwnerState.ProtectedUntilMs)
        { Statuses.Add({uint8(ELDDemoStatusId::RespawnProtection),1,PC->OwnerState.ProtectedUntilMs}); }
    }
    const bool bCue=Selected.Cue!=ELDObservedActionCue::None;
    const int64 ImpactAtMs=View.Cues.bActing && Selected.AtMs==View.Cues.ActingStartedAtMs ? View.Cues.ActingReleaseAtMs
        : Selected.AtMs==View.Cues.ReleasedStartedAtMs ? View.Cues.ReleasedAtMs : 0;
    // The own swing prediction (LDHitFeel::AdvanceSwing): once the standing attack order is in reach and the cadence is
    // due, the swing starts now and holds short of its impact until the authority's start confirms it, else rewinds.
    if (SwingLife!=ShownLife) { Swing={}; SwingLife=ShownLife; bShownPredicted=false; }
    const FLDCombatCueFacts& Facts=View.Cues;
    if (bCurrentView && Facts.bActingBasic && Facts.ActingReleaseAtMs>Facts.ActingStartedAtMs)
    { PredictWindupMs=Facts.ActingReleaseAtMs-Facts.ActingStartedAtMs; }
    else if (bCurrentView && Facts.bReleasedBasic && Facts.ReleasedAtMs>Facts.ReleasedStartedAtMs)
    { PredictWindupMs=Facts.ReleasedAtMs-Facts.ReleasedStartedAtMs; }
    const LDHitFeel::FTuning Feel=LDHitFeel::Read();
    LDHitFeel::FSwingFacts SwingFacts;
    SwingFacts.bEnabled=Feel.bPredictSwing && PredictWindupMs>0;
    SwingFacts.bCurrent=bCurrentView;
    SwingFacts.NowMs=NowMs;
    SwingFacts.NextAttackAtMs=View.NextAttackAtMs;
    SwingFacts.LastBasicStartMs=FMath::Max(Facts.bActingBasic ? Facts.ActingStartedAtMs : 0, Facts.bReleasedBasic ? Facts.ReleasedStartedAtMs : 0);
    SwingFacts.bBusy=(Facts.bActing && !Facts.bActingBasic) || NowMs<Facts.DashUntilMs;
    for (const FLDCombatStatusView& Status : View.Statuses)
    {
        if ((Status.ExpiresAtMs==0 || NowMs<Status.ExpiresAtMs) && (Status.ControlBlocks & uint8(ELDCombatControlBlock::Basic)))
        { SwingFacts.bBlocked=true; }
    }
    SwingFacts.bEngaged=bCurrentView && PC->Navigation && PC->Navigation->ReadBasicEngagement(PresentedLocation(),View.AttackRangeCm);
    SwingFacts.GraceMs=Feel.PredictGraceMs+(PC->PlayerState ? int64(PC->PlayerState->GetPingInMilliseconds()) : 0);
    const LDHitFeel::ESwingStep Step=LDHitFeel::AdvanceSwing(Swing,SwingFacts);
    if (Step!=LDHitFeel::ESwingStep::None)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_SWING_PREDICT step=%s key=%lld started=%lld now=%lld grace=%lld"),
            LDHitFeel::SwingStepName(Step),Swing.KeyAtMs,Swing.StartedAtMs,NowMs,SwingFacts.GraceMs);
    }
    if (Step==LDHitFeel::ESwingStep::Withdrawn) { Body->Retract(); }
    // Phase 2E card looks on the own body: the observer's own flags of the current frame (this match and life).
    uint16 OwnAuras=0;
    if (const ALDWorldViewRelay* Relay=bCurrentView ? PC->LocalView() : nullptr)
    {
        const FLDObservedFrameRead Read=Relay->ReadObservedFrame();
        if (Read.Frame && Read.Status==ELDObservedViewStatus::Current && Read.Frame->MatchGeneration==PC->OwnerState.Match
            && Read.Frame->ObserverLife==PC->OwnerState.Life) { OwnAuras=Read.Frame->OwnProtoFlags; }
    }
    // A forced push on the own body shows it pushed, as observers see it (LDObservation::Shoved).
    const bool bOwnShoved=(OwnAuras & LDObservation::Shoved)!=0;
    const bool bPredicted=Swing.bActive && (!bCue || (Selected.Cue==ELDObservedActionCue::Attack && Selected.AtMs<Swing.KeyAtMs));
    Body->SetHold(bPredicted ? LDHitFeel::SwingHoldSeconds(PredictWindupMs) : -1.f);
    if (bPredicted)
    {
        Body->SetCue(PresentationCue(ELDObservedActionCue::Attack,Statuses),float(NowMs-Swing.StartedAtMs)/1000.f,
            float(PredictWindupMs)/1000.f,PresentationKnockback(Statuses) || bOwnShoved);
    }
    else
    {
        // The swing the prediction showed is now the authority's: take its start, earlier or later, not the jitter filter.
        const bool bHandover=bShownPredicted && Selected.Cue==ELDObservedActionCue::Attack;
        Body->SetCue(PresentationCue(Selected.Cue,Statuses),bCue ? float(NowMs-Selected.AtMs)/1000.f : -1.f,
            bCue ? float(FMath::Max<int64>(0,ImpactAtMs-Selected.AtMs))/1000.f : -1.f,PresentationKnockback(Statuses) || bOwnShoved,bHandover);
    }
    bShownPredicted=bPredicted;
    Body->SetElementStates(Statuses);
    Body->SetCardAuras(OwnAuras);
    Body->SetControlImmune(LDObservation::HoldsControlImmunity(OwnAuras));
    if (const FLDProgressionView* Progression=PC->ReadOwnProgression(); Progression && Progression->bValid) { Body->SetLevel(Progression->Level); }
    Body->SetGrowPct(PC->CombatView.Life==PC->OwnerState.Life ? PC->CombatView.GrowPct : 0);
    // The shown cast's public look, composed from the own build the way Combat publishes it to observers (LDCastLook): the
    // authority's cue facts name the acting or released learned ability, so a release snapshot that already cleared the
    // action slot keeps it.
    FLDObservedCastView OwnCast;
    if (bCue && Selected.Cue==ELDObservedActionCue::Cast && !Facts.CastDefinitionId.IsNone())
    {
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        FString ContentError;
        const FLDProgressionView* Own=PC->ReadOwnProgression();
        if (Own && Own->bValid && LDDemoEntry::LoadRuntimeContent(Content,ContentError) && Content.IsValid())
        {
            const FLDCombatEntryView* Entry=View.Entries.FindByPredicate([&Facts](const FLDCombatEntryView& Each)
                { return Each.DefinitionId==Facts.CastDefinitionId; });
            TOptional<double> FlightRangeCm;
            if (Entry && Entry->RangeCm>0) { FlightRangeCm=double(Entry->RangeCm); }
            OwnCast=LDHUD::OwnCastView(Content->Get(),*Own,Facts.CastDefinitionId,LDHUD::CardStatsOf(Own->Level,View.Attributes,&Content->Get().Parameters),FlightRangeCm,Entry);
        }
    }
    Body->SetCast(OwnCast);
    // The shown swing's combo step: the released basic's own, else the step the acting (or predicted) swing advances to
    // from the last released one (LDMomentum::NextComboStep, as the authority admits it).
    uint8 ComboStep=0;
    if (bPredicted) { ComboStep=LDMomentum::NextComboStep(View.ComboStep,View.ComboStartMs,NowMs,ComboResetMs); }
    else if (bCue && Selected.Cue==ELDObservedActionCue::Attack)
    {
        ComboStep=Facts.bReleasedBasic && Selected.AtMs==Facts.ReleasedStartedAtMs ? Facts.ReleasedComboStep
            : LDMomentum::NextComboStep(View.ComboStep,View.ComboStartMs,Selected.AtMs,ComboResetMs);
    }
    Body->SetComboStep(ComboStep);
    Body->SetOwnBody(true);
    bool bHeavyHit=false;
    const int64 NowVitalsP2=View.HPP2+View.ShieldP2;
    if (bCurrentView && View.Cues.LastHitAtMs>0 && NowMs>=View.Cues.LastHitAtMs)
    {
        const bool bFresh=Body->SetHitReaction(float(NowMs-View.Cues.LastHitAtMs)/1000.f,
            static_cast<ELDObservedHitLook>(View.Cues.LastHitLook),View.Cues.LastHitFlags,View.Cues.LastHitId,View.Cues.LastHitAtMs);
        bHeavyHit=bFresh && NowMs-View.Cues.LastHitAtMs<LDHitFeel::FreshMs
            && LDCameraMotion::IsHeavyHit(View.Cues.LastHitFlags,VitalsLife==View.Life ? VitalsP2-NowVitalsP2 : 0,View.MaxHPP2);
        // Taking a hit tints the screen edge faintly red; a stronger flash of the own hit still playing wins.
        ULDImpactFxSubsystem* Hurt=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
        FLinearColor Playing;
        if (bFresh && Hurt && NowMs-View.Cues.LastHitAtMs<200 && Hurt->ScreenFlashAlpha(Playing)<=0.f)
        { Hurt->FlashScreen(LDHitVfx::HurtFlashOf(PC->Controls && PC->Controls->bReduceCombatEffects)); }
    }
    if (bCurrentView && View.Cues.LastReaction!=0 && View.Cues.LastReactionAtMs>0 && NowMs>=View.Cues.LastReactionAtMs)
    { Body->SetReaction(View.Cues.LastReaction,View.Cues.LastReactionElement,float(NowMs-View.Cues.LastReactionAtMs)/1000.f,
        double(View.Cues.LastReactionAtMs)/1000.0); }
    if (bCurrentView && View.Cues.LastCleanseAtMs>=0 && NowMs>=View.Cues.LastCleanseAtMs
        && NowMs-View.Cues.LastCleanseAtMs<LDObservation::RecentHitWindowMs)
    { Body->SetBodyEvent(LDObservation::EventCleansed,float(NowMs-View.Cues.LastCleanseAtMs)/1000.f,double(View.Cues.LastCleanseAtMs)/1000.0); }
    if (bCurrentView && View.Cues.LastEventCue!=0 && View.Cues.LastEventCueAtMs>0 && NowMs>=View.Cues.LastEventCueAtMs)
    { Body->SetBodyEvent(View.Cues.LastEventCue,float(NowMs-View.Cues.LastEventCueAtMs)/1000.f,double(View.Cues.LastEventCueAtMs)/1000.0); }
    // The own hit confirmation (LDHitFeel): each fresh receipt of a hit this body landed holds its striking pose, flares
    // its hand and kicks its camera along its facing; a kill pushes the camera in instead. A heavy hit it takes nudges the
    // camera away from a striker it sees (StepHitNudge); no other hit it takes moves this camera.
    const bool bReduced=PC->Controls && PC->Controls->bReduceCombatEffects;
    if (bCurrentView) { VitalsP2=NowVitalsP2; VitalsLife=View.Life; }
    StepHitNudge(*PC,bHeavyHit,bReduced,Delta);
    if (bCurrentView)
    {
        if (LDHitFeel::TakeFreshReceipt(RecoveryPackAtMs, View.Cues.LastRecoveryPackAtMs, NowMs))
        {
            if (ULDImpactFxSubsystem* Impacts = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>())
            {
                const FVector Centre = PresentedLocation();
                Impacts->PlayPickup(Centre - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), Centre, bReduced);
            }
        }
        if (LDHitFeel::TakeFreshReceipt(ConfirmedAtMs,View.Cues.LastDealtAtMs,NowMs))
        {
            const LDHitFeel::FConfirm Confirm=LDHitFeel::ConfirmOf(LDHitFeel::Read(),View.Cues.LastDealtFlags,View.Cues.bLastDealtSupersonic);
            // The server time only judges the receipt; the layers start now, together with the confirmation sounds.
            Body->SetConfirm(0.f,Confirm.StopSeconds,Confirm.SparkScale);
            KickAge=0.f;
            KickCm=Confirm.KickCm*(bReduced ? .45f : 1.f);
            if (Confirm.PushShare>0.f)
            {
                PushAge=0.f;
                PushShare=Confirm.PushShare*(bReduced ? .45f : 1.f);
            }
            // A kill, critical hit or broken shield flashes the screen edge and fringes the lens (off when reduced).
            if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr)
            { Impacts->FlashScreen(LDHitVfx::ScreenFlashOf(View.Cues.LastDealtFlags,bReduced)); }
            LDAudioFeel::Confirm(*this,View.Cues.LastDealtFlags,Feel.ConfirmVolume);
        }
        // The 王牌·E unlock rite: the gold wave and racked bolt as R2 opens E, the recoil and low boom of its first release.
        if (const FLDProgressionView* RiteView=PC->ReadOwnProgression(); RiteView && RiteView->bValid)
        {
            bool bAceRelease=false;
            if (AceRite.bArmed && Facts.ReleasedAtMs>AceRite.SeenReleaseAtMs && !Facts.bReleasedBasic && !Facts.CastDefinitionId.IsNone())
            {
                TSharedPtr<const FLDDemoContentSnapshot> RiteContent;
                FString RiteError;
                bAceRelease=LDDemoEntry::LoadRuntimeContent(RiteContent,RiteError) && RiteContent.IsValid()
                    && LDCombatSourceRules::SlotOf(RiteContent->Get(),Facts.CastDefinitionId)==FLDDemoSlotParameters::AceSlot;
            }
            const LDHitFeel::EAceRiteStep Rite=LDHitFeel::AdvanceAceRite(AceRite,RiteView->Generation,RiteView->Actives.Num(),
                Facts.ReleasedAtMs,bAceRelease);
            if (Rite==LDHitFeel::EAceRiteStep::Unlocked)
            {
                if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr)
                {
                    const FVector Foot=PresentedLocation()-FVector(0,0,GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
                    Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::LevelUp,Impacts->FloorUnder(Foot),Body);
                }
                LDAudioFeel::AceRite(*this,false,PresentedLocation());
            }
            else if (Rite==LDHitFeel::EAceRiteStep::FirstShot)
            {
                KickAge=0.f;
                KickCm=LDHitFeel::AceRecoilKickCm*(bReduced ? .45f : 1.f);
                LDAudioFeel::AceRite(*this,true,PresentedLocation());
            }
            // 二阶形态跃迁 (Phase 2E): the first evolved release of each skill this match bursts the gold wave with a raised fanfare.
            const bool bEvolvedRelease=!Facts.bReleasedBasic && !Facts.CastDefinitionId.IsNone()
                && LDCastLook::IsCast(OwnCast) && LDCastLook::Marks(OwnCast,LDCastLook::Evolved);
            if (LDHitFeel::AdvanceEvolveRite(EvolveRite,RiteView->Generation,Facts.ReleasedAtMs,
                Facts.bReleasedBasic ? NAME_None : Facts.CastDefinitionId,bEvolvedRelease))
            {
                if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr)
                {
                    const FVector Foot=PresentedLocation()-FVector(0,0,GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
                    Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::LevelUp,Impacts->FloorUnder(Foot),Body);
                }
                LDAudioFeel::EvolveRite(*this,PresentedLocation());
            }
        }
    }
    Body->Animate(GetVelocity(),Delta);
    KickAge+=Delta;
    const bool bShake=PC->Controls && PC->Controls->bCameraShake;
    // Aged here, read in CalcCamera; without the shake switch no knock moves the camera.
    PushAge=bShake ? PushAge+Delta : LDCameraMotion::KillSeconds;
    const float Kick=bShake ? LDBodyMotion::KickOffset(KickAge,KickCm,LDHitFeel::Read().KickSeconds) : 0.f;
    const FVector Knock=bShake ? NudgeCm*LDCameraMotion::Nudge(NudgeAge) : FVector::ZeroVector;
    Camera->SetRelativeLocation(CameraArm->GetComponentRotation().UnrotateVector(GetActorForwardVector().GetSafeNormal2D()*Kick+Knock));
    const ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    const float Fringe=Impacts && !bReduced ? Impacts->ScreenFringe() : 0.f;
    // The play camera owns lens fringe and grain: a level post-process volume (L_Demo's PostProcessVolume_4 sets fringe 30
    // and grain 1 over a rest rooftop) must not smear the play area; fringe shows only as the hit-confirm flash.
    Camera->PostProcessSettings.bOverride_SceneFringeIntensity=true;
    Camera->PostProcessSettings.SceneFringeIntensity=Fringe;
    Camera->PostProcessSettings.bOverride_FilmGrainIntensity=true;
    Camera->PostProcessSettings.FilmGrainIntensity=0.f;
}

void ALDCharacter::MechanicKick(const FVector& Along, float Cm)
{
    const FVector Planar=Along.GetSafeNormal2D();
    if (Planar.IsNearlyZero() || !FMath::IsFinite(Cm) || Cm<=0.f) { return; }
    NudgeWaitUntil=-1.;
    NudgeAge=0.f;
    NudgeCm=Planar*Cm;
}

void ALDCharacter::StepHitNudge(const ALDPlayerController& PC, bool bHeavy, bool bReduced, float Delta)
{
    NudgeAge+=Delta;
    const double Now=FPlatformTime::Seconds();
    // The notice of who struck and the own view of the loss travel apart; a moment is enough for both.
    constexpr double WaitSeconds=.1,BlowSeconds=.5;
    if (bHeavy) { NudgeWaitUntil=Now+WaitSeconds; }
    if (NudgeWaitUntil<0.) { return; }
    FVector Along=FVector::ZeroVector;
    double Newest=Now-BlowSeconds;
    if (const ALDWorldViewRelay* Relay=PC.LocalView())
    {
        // Only blows of units this player sees ever arrive here.
        for (const ALDWorldViewRelay::FIncomingBlow& Blow : Relay->ReadIncomingBlows())
        {
            if (Blow.AtSeconds<=Newest) { continue; }
            Newest=Blow.AtSeconds;
            Along=LDCameraMotion::BlowDirection(Blow.FromCm,PresentedLocation());
        }
    }
    if (Along.IsNearlyZero() && Now<NudgeWaitUntil) { return; }
    // A blow out of the dark: always straight back, so the camera never points at an unseen striker.
    if (Along.IsNearlyZero()) { Along=-GetActorForwardVector().GetSafeNormal2D(); }
    NudgeWaitUntil=-1.;
    NudgeAge=0.f;
    NudgeCm=Along*LDCameraMotion::NudgeCm*(bReduced ? .45f : 1.f);
}

bool ALDCharacter::PresentationOwnerView(const FLDCombatOwnerView& View, const FLDOwnerState& Owner, bool bHasClock)
{
    return bHasClock && View.bHasBody && View.Generation==Owner.Match && View.Life==Owner.Life;
}

uint8 ALDCharacter::PresentationCue(ELDObservedActionCue Cue, const TArray<FLDObservedStatus>& Statuses)
{
    uint8 Code=Cue==ELDObservedActionCue::Attack ? 1 : Cue==ELDObservedActionCue::Cast ? 2 : 0;
    for (const FLDObservedStatus& Status : Statuses)
    {
        switch (static_cast<ELDDemoStatusId>(Status.StatusId))
        {
        case ELDDemoStatusId::Root: Code|=16; break;
        case ELDDemoStatusId::CampReturning: Code|=32; break;
        case ELDDemoStatusId::Shield: Code|=64; break;
        case ELDDemoStatusId::RespawnProtection: Code|=128; break;
        default: break;
        }
    }
    return Code;
}

bool ALDCharacter::PresentationKnockback(const TArray<FLDObservedStatus>& Statuses)
{
    return Statuses.ContainsByPredicate([](const FLDObservedStatus& Status)
        { return Status.StatusId == uint8(ELDDemoStatusId::Knockback); });
}

void ALDCharacter::SetFacing(float Yaw) { if (FMath::IsFinite(Yaw)) { SetActorRotation(FRotator(0, FRotator::NormalizeAxis(Yaw), 0)); } }
void ALDCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
    Camera->GetCameraView(DeltaTime,OutResult);
    // The fixed, collision-free arm's tick may precede movement. Evaluate its pose at camera time, not last tick.
    FVector Origin=CameraArm->GetComponentLocation();
    // The saved zoom stays in TargetArmLength; the kill's push-in and the delivery's step back only scale what is shown.
    float ArmLength=CameraArm->TargetArmLength*LDCameraMotion::KillArmFactor(PushAge,PushShare);
    const auto* PC=Cast<ALDPlayerController>(GetController());
    if (PC && PC->Navigation) { ArmLength*=PC->Navigation->DeliveryArm(); }
    const ULDBrawlStage* Stage=ULDBrawlStage::Get(GetWorld());
    if (Stage && PC) { ArmLength*=Stage->ArmFactor(); }
    // 复活回场: the confirmed respawn drops the camera in from higher up, arriving along the view; off without camera motion.
    // 淫人王 stands both bodies up for every ball: its picture cuts to the entries instead.
    const double RespawnAge=!Stage && PC && PC->Controls && PC->Controls->bCameraShake ? PC->RespawnViewAge() : -1.;
    const float RespawnStrength=PC && PC->Controls && PC->Controls->bReduceCombatEffects ? .45f : 1.f;
    if (RespawnAge>=0.) { ArmLength*=LDCameraMotion::RespawnArmFactor(RespawnAge,RespawnStrength); }
    // 进场片花: the field settles in as the bumper opens on it; off without camera motion.
    if (PC && PC->Controls && PC->Controls->bCameraShake && PC->EntryViewAt>=0.) { ArmLength*=LDCameraMotion::EntryArmFactor(FPlatformTime::Seconds()-PC->EntryViewAt); }
    const FTransform Pose=DefaultArmCameraPose(Origin,ArmLength);
    OutResult.Location=Pose.TransformPosition(Camera->GetRelativeLocation());
    OutResult.Rotation=Pose.Rotator();
    if (const float Lead=RespawnAge>=0. ? LDCameraMotion::RespawnLead(RespawnAge) : 0.f; Lead>0.f)
    {
        // It starts a little behind and moves forward along the view's ground direction as it settles.
        const FVector Ahead=FVector(OutResult.Rotation.Vector().X,OutResult.Rotation.Vector().Y,0.).GetSafeNormal();
        OutResult.Location-=Ahead*double(LDCameraMotion::RespawnLeadCm*RespawnStrength*Lead);
    }
}
FVector ALDCharacter::PresentedLocation() const
{
    const auto* Move=CastChecked<ULDCharacterMovementComponent>(GetCharacterMovement());
    FVector At=GetActorLocation()+Move->OwnerPresentationOffset();
    // The authority body (the Listen Host's own) stands where its last whole-millisecond step left it; it is shown where its
    // motion is at this frame's time, so a fast push does not stutter by a millisecond's travel from frame to frame.
    if (HasAuthority()) { At+=FVector(Move->Velocity.X,Move->Velocity.Y,0.)*Move->PresentationLeadSeconds(); }
    return At;
}
void ALDCharacter::UpdateOwnerPresentation(float DeltaSeconds)
{
    CastChecked<ULDCharacterMovementComponent>(GetCharacterMovement())->AdvanceOwnerPresentation(DeltaSeconds);
    Body->SetWorldLocation(PresentedLocation());
}
void ALDCharacter::Zoom(float Axis) { CameraArm->TargetArmLength = ZoomedArmLength(CameraArm->TargetArmLength, Axis); }
float ALDCharacter::ZoomedArmLength(float ArmLength, float Axis) { return FMath::Clamp(ArmLength - Axis * LDCamera::ZoomStep, LDCamera::MinArmLength, LDCamera::MaxArmLength); }
FTransform ALDCharacter::DefaultArmCameraPose(const FVector& Origin, float ArmLength)
{
    // The arm uses an absolute rotation and a world-space target offset, so the default subobject is the whole geometry.
    const USpringArmComponent* Arm = GetDefault<ALDCharacter>()->CameraArm;
    const FRotator Rotation = Arm->GetRelativeRotation();
    return FTransform(Rotation, Origin + Arm->TargetOffset - Rotation.Vector() * (ArmLength * LDCamera::ArmScale));
}
void ALDCharacter::EnsureLook()
{
    if (LookKey==int32(PresentationKey)) { return; }
    LookKey=PresentationKey;
    Body->ApplyPalette(PresentationKey);
}
// A key that arrives after the body was shown rebuilds the look; before that, the first showing builds it.
void ALDCharacter::OnRep_Presentation() { if (LookKey>=0) { EnsureLook(); } }
void ALDCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDCharacter, PresentationKey);
}
