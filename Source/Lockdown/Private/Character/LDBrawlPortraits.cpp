#include "Character/LDBrawlPortraits.h"
#include "Animation/AnimSequence.h"
#include "Character/LDBodyPuppet.h"
#include "Character/LDBrawlLooks.h"
#include "Character/LDBrawlStage.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDGameState.h"
#include "Framework/LDRuleset.h"
#include "Core/LDLog.h"
#include "Misc/App.h"
#include "TextureResource.h"
#include "UI/LDHUDModel.h"

namespace LDBrawlPortraitsDetail
{
    // Over every ring and out of every camera; its lamps reach nothing else.
    const FVector StudioCm(0., 0., 30000.);
    constexpr double CameraCm = 320.;
    constexpr float FarCm = 600.f;
    // The bodies settle into their poses and their textures come in sharp; then one picture at a time.
    constexpr float StandSeconds = 3.f, BetweenSeconds = .25f;
    constexpr int32 StandFrames = 12;

    // How each family stands for its picture.
    const TCHAR* StanceOf(const FString& Family)
    {
        if (Family == TEXT("拳脚")) { return TEXT("QN_Sword_Idle"); }
        if (Family == TEXT("推人撞墙")) { return TEXT("QN_Idle_Shield_Loop"); }
        if (Family == TEXT("架招反打")) { return TEXT("QN_Sword_Block"); }
        return TEXT("QN_Idle_FoldArms_Loop");
    }

    // The filmic curve the scene's own look follows, near enough for a small picture.
    double Curve(double X) { return FMath::Clamp(X * (2.51 * X + .03) / (X * (2.43 * X + .59) + .14), 0., 1.); }
}

FBox2D LDBrawlPortraits::PlateBox(const FBox2D& Plate)
{
    const double PerCm = Plate.GetSize().Y / (PlateOverCm + PlateUnderCm);
    const double High = (OverHeadCm + UnderHeadCm) * PerCm, Broad = High * Wide / Tall;
    const FVector2D Min(Plate.GetCenter().X - Broad * .5, Plate.Min.Y - (OverHeadCm - PlateOverCm) * PerCm);
    return FBox2D(Min, Min + FVector2D(Broad, High));
}

bool LDBrawlPortraits::Compose(TConstArrayView<FLinearColor> Shot, int32 OutWide, int32 OutTall, float FarCm, TArray<FColor>& Out)
{
    Out.Reset();
    if (OutWide <= 0 || OutTall <= 0 || Shot.Num() != OutWide * OutTall * 4) { return false; }
    const auto IsBody = [FarCm](const FLinearColor& C) { return C.A > 0.f && C.A < FarCm; };
    // The body's bright parts (nine tenths of the way up) set the exposure.
    TArray<float> Light;
    for (int32 I = 0, Step = FMath::Max(1, Shot.Num() / 60000); I < Shot.Num(); I += Step) { if (IsBody(Shot[I])) { Light.Add(FMath::Max3(Shot[I].R, Shot[I].G, Shot[I].B)); } }
    if (Light.Num() < 16) { return false; }
    Light.Sort();
    const double Gain = .42 / FMath::Max(1e-4, double(Light[Light.Num() * 9 / 10]));
    Out.SetNumUninitialized(OutWide * OutTall);
    for (int32 Y = 0; Y < OutTall; ++Y)
    {
        for (int32 X = 0; X < OutWide; ++X)
        {
            FVector3d Sum = FVector3d::ZeroVector;
            int32 Hits = 0;
            for (int32 Sub = 0; Sub < 4; ++Sub)
            {
                const FLinearColor& C = Shot[(Y * 2 + Sub / 2) * OutWide * 2 + X * 2 + Sub % 2];
                if (!IsBody(C)) { continue; }
                ++Hits;
                Sum += FVector3d(LDBrawlPortraitsDetail::Curve(FMath::Max(0.f, C.R) * Gain), LDBrawlPortraitsDetail::Curve(FMath::Max(0.f, C.G) * Gain),
                    LDBrawlPortraitsDetail::Curve(FMath::Max(0.f, C.B) * Gain));
            }
            if (Hits) { Sum /= double(Hits); }
            Out[Y * OutWide + X] = FLinearColor(float(Sum.X), float(Sum.Y), float(Sum.Z), Hits * .25f).ToFColor(true);
        }
    }
    return true;
}

ULDBrawlPortraits* ULDBrawlPortraits::Get(const UWorld* World)
{
    return World && LDRuleset::OfWorld(World) == ELDRuleset::Brawl ? World->GetSubsystem<ULDBrawlPortraits>() : nullptr;
}

UTexture2D* ULDBrawlPortraits::Shot(int32 Slot) const
{
    return Slot >= 0 && Slot < int32(UE_ARRAY_COUNT(Shots)) ? Shots[Slot].Get() : nullptr;
}

bool ULDBrawlPortraits::IsTickable() const
{
    return !IsTemplate() && FApp::CanEverRender() && (!bListed || !Queue.IsEmpty() || IsValid(Lamps)) && Get(GetWorld()) != nullptr && GetWorld()->HasBegunPlay();
}

TStatId ULDBrawlPortraits::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(ULDBrawlPortraits, STATGROUP_Tickables); }

void ULDBrawlPortraits::Deinitialize()
{
    Close();
    Super::Deinitialize();
}

void ULDBrawlPortraits::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld());
    const ALDGameState* State = GetWorld()->GetGameState<ALDGameState>();
    // Only while cards are picked: no fight pays for it.
    if (!Board || !State || Board->GetView().Stage != 1) { return; }
    if (!bListed)
    {
        for (const FLDBrawlBoardRow& Row : Board->GetView().Rows)
        {
            const int32 Slot = LDHUD::SeatOf(State->DemoLobby, Row.Contender);
            if (Slot >= 0 && Slot < int32(UE_ARRAY_COUNT(Shots))) { Queue.AddUnique(Slot); }
        }
        bListed = !Queue.IsEmpty();
        for (int32 I = Queue.Num() - 1; I >= 0; --I)
        {
            if (Seat(Queue[I])) { continue; }
            UE_LOG(LogLDMatch, Warning, TEXT("LD_BRAWL_PORTRAIT seat=%d taken=0 reason=no_body"), Queue[I]);
            Queue.RemoveAt(I);
        }
        return;
    }
    if (Queue.IsEmpty()) { Close(); return; }
    Stood += FMath::Max(0.f, DeltaSeconds);
    if (++Frames < LDBrawlPortraitsDetail::StandFrames || Stood < LDBrawlPortraitsDetail::StandSeconds) { return; }
    Take(Queue[0]);
    if (IsValid(Subjects[Queue[0]])) { Subjects[Queue[0]]->Destroy(); }
    Subjects[Queue[0]] = nullptr;
    Queue.RemoveAt(0);
    Stood = LDBrawlPortraitsDetail::StandSeconds - LDBrawlPortraitsDetail::BetweenSeconds;
}

bool ULDBrawlPortraits::Seat(int32 Slot)
{
    UWorld* World = GetWorld();
    if (!IsValid(Lamps))
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Lamps = World->SpawnActor<AActor>(Params);
        if (!Lamps) { return false; }
        // A key from the picture's left, a soft fill from its right and one from behind that edges the shoulders.
        const struct { FVector At; float Candelas; FLinearColor Ink; } Set[] = {
            {FVector(220., 170., 170.), 90.f, FLinearColor(1.f, .93f, .84f)}, {FVector(240., -210., 60.), 28.f, FLinearColor(.75f, .85f, 1.f)},
            {FVector(-170., -120., 190.), 120.f, FLinearColor(1.f, 1.f, 1.f)}};
        for (const auto& Each : Set)
        {
            auto* Lamp = NewObject<UPointLightComponent>(Lamps, NAME_None, RF_Transient);
            Lamp->SetMobility(EComponentMobility::Movable);
            Lamp->SetIntensityUnits(ELightUnits::Candelas);
            Lamp->SetIntensity(Each.Candelas);
            Lamp->SetLightColor(Each.Ink);
            Lamp->SetAttenuationRadius(900.f);
            Lamp->SetSourceRadius(30.f);
            Lamp->SetCastShadows(false);
            Lamp->SetWorldLocation(LDBrawlPortraitsDetail::StudioCm + Each.At);
            Lamp->RegisterComponentWithWorld(World);
        }
    }
    ALDBodyPuppet* Subject = ALDBodyPuppet::SpawnModel(*World, uint8(Slot), FTransform(FRotator(0., -12., 0.), LDBrawlPortraitsDetail::StudioCm));
    if (!Subject) { return false; }
    Subjects[Slot] = Subject;
    const ULDBrawlStage* Stage = ULDBrawlStage::Get(World);
    const LDBrawlLooks::FLook* Look = Stage ? Stage->LookOfSeat(uint8(Slot)) : nullptr;
    ULDHumanoidVisualComponent* Body = Subject->FallingBody();
    Body->DressBrawl(Look);
    const FString Name = LDBrawlPortraitsDetail::StanceOf(Look ? Look->Family : FString());
    Body->HoldPose(LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/%s.%s"), *Name, *Name)), .35f, true);
    TInlineComponentArray<UMeshComponent*> Parts(Subject);
    for (UMeshComponent* Part : Parts) { Part->bForceMipStreaming = true; }
    // Nothing looks at it but the one picture, so the engine would leave it in its bind pose.
    TInlineComponentArray<USkeletalMeshComponent*> Bones(Subject);
    for (USkeletalMeshComponent* Each : Bones) { Each->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; }
    return true;
}

void ULDBrawlPortraits::Take(int32 Slot)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDBrawlPortraits_Take);
    using namespace LDBrawlPortraits;
    ALDBodyPuppet* Subject = Subjects[Slot];
    if (!IsValid(Subject)) { return; }
    const double Started = FPlatformTime::Seconds();
    USkeletalMeshComponent* Body = nullptr;
    TInlineComponentArray<USkeletalMeshComponent*> Bodies(Subject);
    for (USkeletalMeshComponent* Each : Bodies) { if (Each->IsVisible() && Each->DoesSocketExist(TEXT("head"))) { Body = Each; break; } }
    bool bTaken = false;
    if (Body)
    {
        const FVector Head = Body->GetSocketLocation(TEXT("head"));
        if (!Target)
        {
            Target = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
            Target->ClearColor = FLinearColor(0.f, 0.f, 0.f, 0.f);
            Target->InitCustomFormat(Wide * 2, Tall * 2, PF_FloatRGBA, true);
        }
        auto* Capture = NewObject<USceneCaptureComponent2D>(GetWorld(), NAME_None, RF_Transient);
        Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        Capture->ShowOnlyActorComponents(Subject);
        Capture->TextureTarget = Target;
        Capture->CaptureSource = SCS_SceneColorSceneDepth;
        Capture->bCaptureEveryFrame = false;
        Capture->bCaptureOnMovement = false;
        const double High = OverHeadCm + UnderHeadCm;
        Capture->FOVAngle = float(FMath::RadiansToDegrees(2. * FMath::Atan(High * Wide / Tall * .5 / LDBrawlPortraitsDetail::CameraCm)));
        Capture->ShowFlags.SetFog(false);
        Capture->ShowFlags.SetVolumetricFog(false);
        Capture->ShowFlags.SetAtmosphere(false);
        Capture->ShowFlags.SetMotionBlur(false);
        // The others stand in the same place.
        Capture->ShowFlags.SetDynamicShadows(false);
        Capture->SetWorldLocationAndRotation(FVector(LDBrawlPortraitsDetail::StudioCm.X + LDBrawlPortraitsDetail::CameraCm, Head.Y,
            Head.Z + (OverHeadCm - UnderHeadCm) * .5), FRotator(0., 180., 0.));
        Capture->RegisterComponentWithWorld(GetWorld());
        Capture->CaptureScene();
        TArray<FLinearColor> Pixels;
        FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
        TArray<FColor> Picture;
        if (Resource && Resource->ReadLinearColorPixels(Pixels, FReadSurfaceDataFlags(RCM_MinMax))
            && Compose(Pixels, Wide, Tall, LDBrawlPortraitsDetail::FarCm, Picture))
        {
            // With its smaller sizes, so a plate of forty pixels stays clean.
            UTexture2D* Made = UTexture2D::CreateTransient(Wide, Tall, PF_B8G8R8A8);
            Made->SRGB = true;
            Made->Filter = TF_Trilinear;
            Made->LODGroup = TEXTUREGROUP_UI;
            Made->NeverStream = true;
            auto& Mips = Made->GetPlatformData()->Mips;
            int32 W = Wide, H = Tall;
            for (int32 Level = 0; Level < 4; ++Level)
            {
                if (Level > 0)
                {
                    TArray<FColor> Less;
                    Less.SetNumUninitialized((W / 2) * (H / 2));
                    for (int32 Y = 0; Y < H / 2; ++Y)
                    {
                        for (int32 X = 0; X < W / 2; ++X)
                        {
                            FLinearColor Sum(0.f, 0.f, 0.f, 0.f);
                            for (int32 Sub = 0; Sub < 4; ++Sub)
                            {
                                const FLinearColor C(Picture[(Y * 2 + Sub / 2) * W + X * 2 + Sub % 2]);
                                Sum += FLinearColor(C.R * C.A, C.G * C.A, C.B * C.A, C.A);
                            }
                            const float Cover = FMath::Max(Sum.A, 1e-4f);
                            Less[Y * (W / 2) + X] = FLinearColor(Sum.R / Cover, Sum.G / Cover, Sum.B / Cover, Sum.A * .25f).ToFColor(true);
                        }
                    }
                    Picture = MoveTemp(Less);
                    W /= 2;
                    H /= 2;
                    Mips.Add(new FTexture2DMipMap(W, H));
                }
                FByteBulkData& Bulk = Mips[Level].BulkData;
                Bulk.Lock(LOCK_READ_WRITE);
                FMemory::Memcpy(Bulk.Realloc(int64(W) * H * sizeof(FColor)), Picture.GetData(), int64(W) * H * sizeof(FColor));
                Bulk.Unlock();
            }
            Made->UpdateResource();
            Shots[Slot] = Made;
            bTaken = true;
        }
        Capture->DestroyComponent();
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PORTRAIT seat=%d taken=%d ms=%.1f"), Slot, bTaken ? 1 : 0, (FPlatformTime::Seconds() - Started) * 1000.);
}

void ULDBrawlPortraits::Close()
{
    for (TObjectPtr<ALDBodyPuppet>& Each : Subjects)
    {
        if (IsValid(Each)) { Each->Destroy(); }
        Each = nullptr;
    }
    if (IsValid(Lamps)) { Lamps->Destroy(); }
    Lamps = nullptr;
    Target = nullptr;
}
