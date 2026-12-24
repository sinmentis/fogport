#include "Character/LDBrawlStage.h"
#include "Animation/AnimSequence.h"
#include "Audio/LDAudioFeel.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDBodyPuppet.h"
#include "Character/LDCameraSettings.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDImpactFx.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDRuleset.h"
#include "Misc/App.h"
#include "UI/LDHUDModel.h"
#include "Vision/LDWorldViewRelay.h"
#include "World/LDBrawlArena.h"
#include "World/LDBrawlCrowd.h"
#include "Components/SpotLightComponent.h"
#include "Engine/SpotLight.h"
#include "Character/LDBrawlLooks.h"

namespace LDBrawlStageDetail
{
    // FLDBrawlBoardRing::Ball.
    constexpr uint8 BallDone = 4, BallFinish = 5;
    // FLDBrawlBoardRing::LastEnd.
    constexpr uint8 EndRingOut = 8;
    // A body this far from a ring's centre still belongs to it (its court).
    constexpr double RingReachCm = 2400.;

    double Ease(double T) { T = FMath::Clamp(T, 0., 1.); return T * T * (3. - 2. * T); }

    ALDBrawlArena* RingNear(const UWorld* World, const FVector& At)
    {
        for (int32 Index = 0; Index < LDBrawlArena::SiteCount; ++Index)
        {
            ALDBrawlArena* Arena = ALDBrawlArena::Find(World, Index);
            if (Arena && FVector::Dist2D(Arena->CentreWorld(), At) < RingReachCm) { return Arena; }
        }
        return nullptr;
    }
}

LDBrawlShow::FThrow LDBrawlShow::ThrowAt(float Age, double Reach)
{
    FThrow Out;
    if (!FMath::IsFinite(Age) || Age < HoldSeconds) { Out.bHeld = true; return Out; }
    Reach = FMath::Clamp(Reach, 0., 1.);
    const double T = FMath::Clamp(double(Age - HoldSeconds) / FlightSeconds, 0., 1.);
    // Fast off the blow, sliding to a stop; a rail cuts the way short, not the flight.
    Out.Share = FMath::Min(Reach, 1. - FMath::Pow(1. - T, 2.2));
    const double Up = FMath::Min(1., T / .8);
    Out.LiftCm = ThrowLiftCm * 4. * Up * (1. - Up);
    Out.bLanded = T >= .8;
    return Out;
}

float LDBrawlShow::PushFactor(float Age)
{
    if (!FMath::IsFinite(Age) || Age <= 0.f || Age >= PushSeconds) { return 1.f; }
    const double In = LDBrawlStageDetail::Ease(Age / .16), Out = 1. - LDBrawlStageDetail::Ease((Age - .85) / (PushSeconds - .85));
    return 1.f - PushShare * float(FMath::Min(In, Out));
}

FVector2D LDBrawlShow::Focus(const FVector2D& Own, const FVector2D& Foe)
{
    return Own * OwnWeight + Foe * FoeWeight;
}

float LDBrawlShow::ArmFor(double Separation)
{
    if (!FMath::IsFinite(Separation)) { return 1.f; }
    return FMath::Lerp(1.f, FarArm, float(LDBrawlStageDetail::Ease((Separation - NearCm) / (FarCm - NearCm))));
}

FTransform LDBrawlShow::CrownPose(const FVector& Feet, float Age)
{
    Age = FMath::IsFinite(Age) ? FMath::Max(0.f, Age) : 0.f;
    const double Near = LDBrawlStageDetail::Ease(Age / CrownSeconds);
    const double Distance = FMath::Lerp(CrownFromCm, CrownToCm, Near);
    const FRotator View(FMath::Lerp(-38., -17., Near), LDCamera::Yaw - 14. + FMath::Min(double(Age), 60.) * 2.4, 0.);
    return FTransform(View, Feet + FVector(0, 0, 118.) - View.Vector() * Distance);
}

ULDBrawlStage* ULDBrawlStage::Get(const UWorld* World)
{
    return World && LDRuleset::OfWorld(World) == ELDRuleset::Brawl ? World->GetSubsystem<ULDBrawlStage>() : nullptr;
}

UAnimSequence* ULDBrawlStage::DanceClip()
{
    return LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/QN_Dance_Loop.QN_Dance_Loop"));
}

void ULDBrawlStage::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    if (!Get(&World) || !FApp::CanEverRender()) { return; }
    // Behind the loading screen, so the first won ball does not load them.
    Dance = DanceClip();
    Nod = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/QN_Yes.QN_Yes"));
    Guard = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/QN_Sword_Block.QN_Sword_Block"));
}

bool ULDBrawlStage::IsTickable() const
{
    return !IsTemplate() && Get(GetWorld()) != nullptr && GetWorld()->HasBegunPlay();
}

TStatId ULDBrawlStage::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(ULDBrawlStage, STATGROUP_Tickables); }

void ULDBrawlStage::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Clock += FMath::Max(0.f, DeltaSeconds);
    const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld());
    if (!Board) { return; }
    const FLDBrawlBoardView& View = Board->GetView();
    for (int32 I = 0; I < UE_ARRAY_COUNT(BallSeen); ++I)
    {
        const uint8 Ball = View.RingViews.IsValidIndex(I) && View.Stage != 1 ? View.RingViews[I].Ball : 0;
        if (Ball == BallSeen[I]) { continue; }
        // Finish to Done is one ending: a decided duel keeps its winner.
        const bool bWasLive = BallSeen[I] == 3, bEnding = BallSeen[I] == LDBrawlStageDetail::BallFinish && Ball == LDBrawlStageDetail::BallDone;
        BallSeen[I] = Ball;
        BallSince[I] = Clock;
        const bool bOver = Ball == LDBrawlStageDetail::BallFinish || Ball == LDBrawlStageDetail::BallDone;
        if (!bEnding) { ScorerRow[I] = INDEX_NONE; }
        for (int32 Row = 0; bWasLive && bOver && Row < View.Rows.Num() && Row < int32(UE_ARRAY_COUNT(KOsSeen)); ++Row)
        {
            if (int32(View.Rows[Row].Ring) == I && View.Rows[Row].KOs > KOsSeen[Row]) { ScorerRow[I] = Row; }
        }
        if (bWasLive && bOver && View.RingViews[I].LastEnd == LDBrawlStageDetail::EndRingOut) { TumbleOut(I, View); }
    }
    for (int32 Row = 0; Row < int32(UE_ARRAY_COUNT(KOsSeen)); ++Row) { KOsSeen[Row] = View.Rows.IsValidIndex(Row) ? View.Rows[Row].KOs : 0; }
    for (int32 I = Tumbled.Num() - 1; I >= 0; --I)
    {
        const uint8 Ball = BallSeen[Tumbled[I].Ring];
        if (Tumbled[I].Body.IsValid() && (Ball == LDBrawlStageDetail::BallFinish || Ball == LDBrawlStageDetail::BallDone)) { continue; }
        if (ULDHumanoidVisualComponent* Body = Tumbled[I].Body.Get()) { Body->EndFall(); }
        Tumbled.RemoveAt(I);
    }
    HearRails();
    // The fallen lie where they fell until their ring is set for the next ball (or the match leaves the ring).
    for (int32 I = Fallen.Num() - 1; I >= 0; --I)
    {
        const FFallen& Each = Fallen[I];
        const uint8 Ball = Each.Ring >= 0 && Each.Ring < int32(UE_ARRAY_COUNT(BallSeen)) ? BallSeen[Each.Ring] : 0;
        // The board can trail the fall by a moment: the live state seen before it says nothing yet.
        const bool bCleared = Clock - Each.At > .4 && Ball != LDBrawlStageDetail::BallFinish && Ball != LDBrawlStageDetail::BallDone
            && Ball != 3;
        if (Each.Puppet.IsValid() && !bCleared && Clock - Each.At < 60.) { continue; }
        if (ALDBodyPuppet* Puppet = Each.Puppet.Get()) { Puppet->Destroy(); }
        Fallen.RemoveAt(I);
    }
    if (View.Stage != 4 && IsValid(CrownLight)) { CrownLight->Destroy(); CrownLight = nullptr; }
    DressFighters();
    PoseFighters();
    SeatCrowd();
}

const LDBrawlLooks::FLook* ULDBrawlStage::LookOfSeat(uint8 Seat) const
{
    const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld());
    const ALDGameState* State = GetWorld()->GetGameState<ALDGameState>();
    if (!Board || !State) { return nullptr; }
    for (const FLDBrawlBoardRow& Row : Board->GetView().Rows)
    {
        if (!Row.Family.IsEmpty() && LDHUD::SeatOf(State->DemoLobby, Row.Contender) == int32(Seat)) { return LDBrawlLooks::OfFamily(Row.Family); }
    }
    return nullptr;
}

void ULDBrawlStage::DressFighters()
{
    if (!FApp::CanEverRender()) { return; }
    const auto Dress = [this](AActor& Actor)
    {
        auto* Body = Actor.IsHidden() ? nullptr : Actor.FindComponentByClass<ULDHumanoidVisualComponent>();
        if (Body && Body->PaletteSlot() != MAX_uint8) { Body->DressBrawl(LookOfSeat(Body->PaletteSlot())); }
    };
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It) { Dress(**It); }
}

void ULDBrawlStage::SeatCrowd()
{
    if (Ring == INDEX_NONE || !FApp::CanEverRender()) { return; }
    if (!Crowd.IsValid())
    {
        if (Clock - CrowdAskedAt < 2.) { return; }
        CrowdAskedAt = Clock;
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        auto* Made = GetWorld()->SpawnActor<ALDBrawlCrowd>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Made || !Made->Fill()) { if (Made) { Made->Destroy(); } return; }
        Crowd = Made;
        CrowdRing = INDEX_NONE;
    }
    if (CrowdRing == Ring) { return; }
    if (const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Ring))
    {
        Crowd->SetActorLocationAndRotation(Arena->CentreWorld(), Arena->GetActorRotation());
        CrowdRing = Ring;
    }
}

void ULDBrawlStage::PoseFighters()
{
    const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld());
    const ALDGameState* State = GetWorld()->GetGameState<ALDGameState>();
    if (!Board || !State || !FApp::CanEverRender()) { return; }
    const FLDBrawlBoardView& View = Board->GetView();
    TArray<TWeakObjectPtr<ULDHumanoidVisualComponent>> Now;
    const auto Pose = [this, &View, State, &Now](AActor& Actor)
    {
        if (Actor.IsHidden()) { return; }
        auto* Body = Actor.FindComponentByClass<ULDHumanoidVisualComponent>();
        if (!Body || Body->PaletteSlot() == MAX_uint8) { return; }
        const ALDBrawlArena* Arena = LDBrawlStageDetail::RingNear(GetWorld(), Actor.GetActorLocation());
        const int32 Index = Arena ? Arena->GetArenaIndex() : INDEX_NONE;
        if (Index < 0 || Index >= int32(UE_ARRAY_COUNT(BallSeen)) || !View.RingViews.IsValidIndex(Index)) { return; }
        // The parry's window reads as a stance, not only as its ring.
        if (Guard && (Body->GetCardAuras() & LDObservation::ReflectWindow) != 0)
        {
            Body->HoldPose(Guard, FMath::Min(.3f, Guard->GetPlayLength() * .5f), true);
            Now.Add(Body);
            return;
        }
        if (BallSeen[Index] != LDBrawlStageDetail::BallFinish && BallSeen[Index] != LDBrawlStageDetail::BallDone) { return; }
        const int32 Row = ScorerRow[Index];
        if (!View.Rows.IsValidIndex(Row) || LDHUD::SeatOf(State->DemoLobby, View.Rows[Row].Contender) != int32(Body->PaletteSlot())) { return; }
        const float Age = float(Clock - BallSince[Index]) - LDBrawlShow::CheerAtSeconds;
        const bool bWon = View.Rows[Row].bDuelDone;
        UAnimSequence* Clip = bWon ? Dance.Get() : Nod.Get();
        if (Age < 0.f || !Clip || Clip->GetPlayLength() <= 0.f || (!bWon && Age >= Clip->GetPlayLength())) { return; }
        // A winner who walks on after the duel walks; standing again, the dance goes on.
        if (Actor.GetVelocity().SizeSquared2D() > 400.) { return; }
        Body->HoldPose(Clip, FMath::Fmod(Age, Clip->GetPlayLength()), true);
        Now.Add(Body);
    };
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It) { Pose(**It); }
    const ALDPlayerController* PC = GetWorld()->GetGameInstance() ? Cast<ALDPlayerController>(GetWorld()->GetGameInstance()->GetFirstLocalPlayerController(GetWorld())) : nullptr;
    if (PC && PC->GetPawn()) { Pose(*PC->GetPawn()); }
    for (const TWeakObjectPtr<ULDHumanoidVisualComponent>& Each : Posed)
    {
        if (Each.IsValid() && !Now.Contains(Each)) { Each->HoldPose(nullptr, 0.f); }
    }
    Posed = MoveTemp(Now);
}

void ULDBrawlStage::LightCrown(const FVector& Feet)
{
    if (!FApp::CanEverRender()) { return; }
    if (!IsValid(CrownLight))
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        CrownLight = GetWorld()->SpawnActor<ASpotLight>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
        USpotLightComponent* Light = CrownLight ? Cast<USpotLightComponent>(CrownLight->GetLightComponent()) : nullptr;
        if (!Light) { return; }
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetIntensityUnits(ELightUnits::Candelas);
        Light->SetIntensity(1700.f);
        Light->SetLightColor(FLinearColor(1.f, .86f, .66f));
        Light->SetInnerConeAngle(12.f);
        Light->SetOuterConeAngle(24.f);
        Light->SetAttenuationRadius(1100.f);
        Light->SetSourceRadius(25.f);
    }
    // High on the camera's side and off to its left, so the face is lit and the folds still read.
    const FRotator Side(0., LDCamera::Yaw - 14. + 34., 0.);
    const FVector At = Feet - Side.Vector() * 430. + FVector(0, 0, 440.);
    CrownLight->SetActorLocationAndRotation(At, (Feet + FVector(0, 0, 110.) - At).Rotation());
}

void ULDBrawlStage::HoldRing(float Seconds)
{
    const auto Hold = [this, Seconds](AActor& Actor)
    {
        const ALDBrawlArena* Arena = LDBrawlStageDetail::RingNear(GetWorld(), Actor.GetActorLocation());
        if (!Arena || Arena->GetArenaIndex() != Ring || Actor.IsHidden()) { return; }
        if (auto* Body = Actor.FindComponentByClass<ULDHumanoidVisualComponent>()) { Body->FreezePose(Seconds); }
    };
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It) { Hold(**It); }
    for (TActorIterator<ALDCharacter> It(GetWorld()); It; ++It) { Hold(**It); }
}

void ULDBrawlStage::NoteFall(uint8 Seat, const FVector& Floor, float Yaw, const FVector& Away)
{
    UWorld* World = GetWorld();
    if (!World || !FApp::CanEverRender()) { return; }
    const ALDBrawlArena* Arena = LDBrawlStageDetail::RingNear(World, Floor);
    const int32 Index = Arena ? Arena->GetArenaIndex() : INDEX_NONE;
    FFallen& Added = Fallen.AddDefaulted_GetRef();
    Added.Puppet = ALDBodyPuppet::SpawnThrown(*World, Seat, Floor, Yaw, Away);
    if (ALDBodyPuppet* Thrown = Added.Puppet.Get(); Thrown && Thrown->FallingBody()) { Thrown->FallingBody()->DressBrawl(LookOfSeat(Seat)); }
    Added.Ring = Index;
    Added.At = Clock;
    if (Index == INDEX_NONE || Index != Ring) { return; }
    Knock(Floor + Away * LDBrawlShow::ThrowCm * .5);
}

void ULDBrawlStage::TumbleOut(int32 Index, const FLDBrawlBoardView& View)
{
    const ALDBrawlArena* Arena = FApp::CanEverRender() ? ALDBrawlArena::Find(GetWorld(), Index) : nullptr;
    const ALDGameState* State = GetWorld()->GetGameState<ALDGameState>();
    const int32 Row = Arena && View.Rows.IsValidIndex(ScorerRow[Index]) ? int32(View.Rows[ScorerRow[Index]].Opponent) : INDEX_NONE;
    if (!State || !View.Rows.IsValidIndex(Row)) { return; }
    const int32 Seat = LDHUD::SeatOf(State->DemoLobby, View.Rows[Row].Contender);
    const auto Drop = [this, Index, Seat](AActor& Actor)
    {
        const ALDBrawlArena* Near = Actor.IsHidden() ? nullptr : LDBrawlStageDetail::RingNear(GetWorld(), Actor.GetActorLocation());
        auto* Body = Near && Near->GetArenaIndex() == Index ? Actor.FindComponentByClass<ULDHumanoidVisualComponent>() : nullptr;
        if (!Body || int32(Body->PaletteSlot()) != Seat || Tumbled.ContainsByPredicate([Body](const FTumbled& Each) { return Each.Body == Body; })) { return; }
        Body->LieLonger(120.f);
        Body->PlayFall();
        Tumbled.Add({Body, Index});
        if (Index == Ring) { Knock(Actor.GetActorLocation()); }
    };
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It) { Drop(**It); }
    const ALDPlayerController* PC = GetWorld()->GetGameInstance() ? Cast<ALDPlayerController>(GetWorld()->GetGameInstance()->GetFirstLocalPlayerController(GetWorld())) : nullptr;
    if (PC && PC->GetPawn()) { Drop(*PC->GetPawn()); }
}

void ULDBrawlStage::HearRails()
{
    const ALDBrawlArena* Arena = Ring == INDEX_NONE ? nullptr : ALDBrawlArena::Find(GetWorld(), Ring);
    if (!Arena) { return; }
    const bool bDown = Arena->GetState().bRailsDown, bSame = RailsRing == Ring, bWas = bRailsDown;
    RailsRing = Ring;
    bRailsDown = bDown;
    if (!bSame || bWas || !bDown) { return; }
    UGameInstance* Instance = GetWorld()->GetGameInstance();
    if (ULDAudioSubsystem* Audio = Instance ? Instance->GetSubsystem<ULDAudioSubsystem>() : nullptr)
    {
        // Existing recordings only: a locker's latch and breaking metal, both pitched down, over one low thud.
        Audio->DuckMusic(-4.f, .8);
        Audio->PlayTier(LDAudioFeel::EMixTier::Event, ELDAudioCue::LockerOpen, false, Arena->CentreWorld(), 1.6f, .6f);
        Audio->PlayTier(LDAudioFeel::EMixTier::Event, ELDAudioCue::PropBreak, false, Arena->CentreWorld(), 1.2f, .7f);
        Audio->PlayTier(LDAudioFeel::EMixTier::Event, ELDAudioCue::HitFinisher, false, Arena->CentreWorld(), 1.2f, .5f);
    }
}

void ULDBrawlStage::Knock(const FVector& Floor)
{
    // Both bodies hold the blow, the picture leans in and one low hit stands over everything.
    UWorld* World = GetWorld();
    FallAt = Clock;
    FallCm = Floor;
    HoldRing(LDBrawlShow::HoldSeconds);
    if (Crowd.IsValid()) { Crowd->Cheer(); }
    if (ULDImpactFxSubsystem* Effects = World->GetSubsystem<ULDImpactFxSubsystem>())
    {
        LDHitVfx::FScreenFlash Flash;
        Flash.Colour = FLinearColor(1.f, .96f, .9f, .3f);
        Flash.Seconds = .12f;
        Effects->FlashScreen(Flash);
    }
    UGameInstance* Instance = World->GetGameInstance();
    if (ULDAudioSubsystem* Audio = Instance ? Instance->GetSubsystem<ULDAudioSubsystem>() : nullptr)
    {
        Audio->DuckMusic(-6.f, 1.1);
        // Existing recordings only: the finisher's thud at its lowest under the fall's crunch.
        Audio->PlayTier(LDAudioFeel::EMixTier::Event, ELDAudioCue::HitFinisher, false, Floor, 2.f, .5f);
        Audio->PlayTier(LDAudioFeel::EMixTier::Event, ELDAudioCue::HitFinisher, false, Floor, 1.2f, .82f);
        Audio->PlayTier(LDAudioFeel::EMixTier::Event, ELDAudioCue::BodyFall, false, Floor, 1.2f, .8f);
    }
}

void ULDBrawlStage::NoteParry(const ULDHumanoidVisualComponent* Body, const FVector& Centre, bool bOwn)
{
    UWorld* World = GetWorld();
    if (!World) { return; }
    const ALDBrawlArena* Arena = LDBrawlStageDetail::RingNear(World, Centre);
    if (!Arena || Arena->GetArenaIndex() != Ring) { return; }
    ParryAt = Clock;
    ParryCm = Centre;
    bParryOwn = bOwn;
    HoldRing(LDBrawlShow::ParryHoldSeconds);
    if (ULDImpactFxSubsystem* Effects = World->GetSubsystem<ULDImpactFxSubsystem>())
    {
        const FLinearColor Gold(1.f, .86f, .5f);
        LDSliceVfx::FLook Look;
        Look.bOwn = Look.bFocus = true;
        Look.Size = 1.5f;
        Look.Glow = 1.6f;
        Effects->PlayFree(LDSliceVfx::ESystem::CritBurst, Centre, Centre + FVector(0, 0, 60.), Gold, 150.f, .55f, Look);
        Effects->PlayFree(LDSliceVfx::ESystem::RingBand, Effects->FloorUnder(Centre), Effects->FloorUnder(Centre) + FVector(0, 0, 1.), Gold, 190.f, .45f, Look);
        Effects->PlayPack(LDSliceVfx::EPack::LightningHit, Centre, .8f);
        LDHitVfx::FScreenFlash Flash;
        Flash.Colour = FLinearColor(1.f, .93f, .75f, .22f);
        Flash.Seconds = .1f;
        Effects->FlashScreen(Flash);
    }
}

bool ULDBrawlStage::ReadParryWord(FVector& OutAt, float& OutAge, bool& bOutOwn) const
{
    if (ParryAt < 0. || Clock - ParryAt > LDBrawlShow::ParryWordSeconds) { return false; }
    OutAt = ParryCm + FVector(0, 0, 130.);
    OutAge = float(Clock - ParryAt);
    bOutOwn = bParryOwn;
    return true;
}

bool ULDBrawlStage::Frame(const ALDPlayerController& PC, const ALDCharacter* Body, float DeltaSeconds, FVector& OutFocus)
{
    if (Body)
    {
        OwnCm = Body->PresentedLocation();
        bOwnKnown = true;
    }
    return FrameOwn(DeltaSeconds, MAX_uint8, OutFocus);
}

bool ULDBrawlStage::FrameWatched(uint8 Seat, const FVector& FollowedCm, float DeltaSeconds, FVector& OutFocus)
{
    OwnCm = FollowedCm;
    bOwnKnown = true;
    // The followed body as drawn moves every frame; the report only at its own rate.
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It)
    {
        const ULDHumanoidVisualComponent* Body = It->PresentedBody();
        if (!It->IsHidden() && Body && Seat != MAX_uint8 && Body->PaletteSlot() == Seat && FVector::Dist2D(It->GetActorLocation(), FollowedCm) < LDBrawlStageDetail::RingReachCm)
        {
            OwnCm = It->GetActorLocation();
            break;
        }
    }
    return FrameOwn(DeltaSeconds, Seat, OutFocus);
}

bool ULDBrawlStage::FrameOwn(float DeltaSeconds, uint8 OwnSeat, FVector& OutFocus)
{
    const ALDBrawlArena* Arena = bOwnKnown ? LDBrawlStageDetail::RingNear(GetWorld(), OwnCm) : nullptr;
    if (!Arena) { return false; }
    if (Arena->GetArenaIndex() != Ring) { Ring = Arena->GetArenaIndex(); bFoeKnown = false; bShown = false; FallAt = -1.; }
    const FVector Centre = Arena->CentreWorld();
    // The nearest other fighter in sight in this ring; once it is down or out of sight, where it was last.
    double Best = TNumericLimits<double>::Max();
    for (TActorIterator<ALDObservedEntityProxy> It(GetWorld()); It; ++It)
    {
        const ULDHumanoidVisualComponent* Other = It->PresentedBody();
        if (It->IsHidden() || !Other || Other->PaletteSlot() == MAX_uint8 || Other->PaletteSlot() == OwnSeat || FVector::Dist2D(It->GetActorLocation(), Centre) > LDBrawlStageDetail::RingReachCm) { continue; }
        const double Distance = FVector::DistSquared2D(It->GetActorLocation(), OwnCm);
        if (Distance < Best) { Best = Distance; FoeCm = It->GetActorLocation(); bFoeKnown = true; }
    }
    const FVector2D Own(OwnCm - Centre), Foe(bFoeKnown ? FoeCm - Centre : FVector::ZeroVector);
    const FVector2D Plan = LDBrawlShow::Focus(Own, Foe);
    FVector Want(Centre.X + Plan.X, Centre.Y + Plan.Y, OwnCm.Z);
    const float Age = FallAt < 0. ? -1.f : float(Clock - FallAt);
    const float Lean = (1.f - LDBrawlShow::PushFactor(Age)) / LDBrawlShow::PushShare;
    if (Lean > 0.f)
    {
        const FVector Down(FallCm.X, FallCm.Y, Want.Z);
        Want = FMath::Lerp(Want, Down, LDBrawlShow::FallenShare * double(Lean));
    }
    const float WantArm = LDBrawlShow::ArmFor(bFoeKnown ? FVector2D::Distance(Own, Foe) : LDBrawlShow::NearCm);
    const bool bCut = !bShown || FVector::Dist2D(Want, ShownCm) > LDBrawlShow::CutCm;
    const float Delta = FMath::IsFinite(DeltaSeconds) ? FMath::Max(0.f, DeltaSeconds) : 0.f;
    const float Keep = bCut ? 0.f : FMath::Pow(.5f, Delta / LDBrawlShow::GlideHalfLife);
    ShownCm = FMath::Lerp(Want, ShownCm, double(Keep));
    BaseArm = bCut ? WantArm : FMath::Lerp(WantArm, BaseArm, FMath::Pow(.5f, Delta / (LDBrawlShow::GlideHalfLife * 2.5f)));
    ShownArm = BaseArm * LDBrawlShow::PushFactor(Age);
    bShown = true;
    OutFocus = ShownCm;
    return true;
}
