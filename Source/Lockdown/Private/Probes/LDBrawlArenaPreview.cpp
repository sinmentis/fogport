#include "Probes/LDBrawlArenaPreview.h"

#include "Art/LDArtCatalog.h"
#include "Camera/CameraActor.h"
#include "Core/LDLog.h"
#include "Camera/CameraComponent.h"
#include "Character/LDCameraSettings.h"
#include "Character/LDBrawlLooks.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpectatorPawn.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NavigationSystem.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "World/LDBrawlArena.h"

namespace LDBrawlArenaPreviewDetail
{
// The three stages shown, one per ring, and the seats posed in each (six roster seats, as a full brawl room).
FLDBrawlArenaState BrawlStage(int32 Arena)
{
    FLDBrawlArenaState S;
    S.SeatA = uint8(Arena * 2);
    S.SeatB = uint8(Arena * 2 + 1);
    if (Arena >= 1) { S.bGaps = true; S.bPillars = true; }
    if (Arena == 2) { S.bRailsDown = true; S.BoundaryRadiusCm = 480.f; }
    return S;
}

// Where each ring's two bodies stand (local plan cm): the step-1 ring at its entries, the others mid-fight.
FVector2D BrawlBodyAt(int32 Arena, int32 Side)
{
    if (Arena == 0) { return LDBrawlArena::EntryPoint(Side); }
    if (Arena == 1) { return Side == 0 ? FVector2D(-260., 330.) : FVector2D(120., -40.); }
    return Side == 0 ? FVector2D(-120., 160.) : FVector2D(150., -150.);
}

TSharedPtr<FJsonValue> BrawlCheck(const FString& Name, bool bPassed, const FString& Detail)
{
    auto Object = MakeShared<FJsonObject>();
    Object->SetStringField(TEXT("name"), Name);
    Object->SetBoolField(TEXT("passed"), bPassed);
    Object->SetStringField(TEXT("detail"), Detail);
    return MakeShared<FJsonValueObject>(Object);
}
}

using namespace LDBrawlArenaPreviewDetail;

ALDBrawlArenaPreview::ALDBrawlArenaPreview()
{
    PrimaryActorTick.bCanEverTick = true;
    DefaultPawnClass = ASpectatorPawn::StaticClass();
    HUDClass = nullptr;
}

void ALDBrawlArenaPreview::StartPlay()
{
    Super::StartPlay();
    FParse::Value(FCommandLine::Get(), TEXT("LDBrawlArenaCapture="), Output);
    if (Output.IsEmpty()) { Output = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("BrawlArenaCapture")); }
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        if (ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), I)) { Arena->SetState(BrawlStage(I)); }
        else { bPassed = false; Checks.Add(BrawlCheck(FString::Printf(TEXT("arena_%d_present"), I), false, TEXT("missing"))); }
    }
    Pose();
    Probe();
    const float Game = LDCamera::DefaultArmLength * LDCamera::ArmScale;
    const float Framed = LDBrawlArena::FramingArmLength * LDCamera::ArmScale;
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        // The game camera on the south-west body (what that player sees), the rules' framing hint, and a wide establishing view.
        Shots.Add({FString::Printf(TEXT("arena%d_player"), I), I, Game, BrawlBodyAt(I, 0)});
        Shots.Add({FString::Printf(TEXT("arena%d_framed"), I), I, Framed, LDBrawlArena::FramingFocus(BrawlBodyAt(I, 0))});
        Shots.Add({FString::Printf(TEXT("arena%d_wide"), I), I, Game * 1.75, FVector2D(0, 120.)});
    }
    // The six outfits up close, from the game camera's side of the ring.
    for (int32 I = 0; I < LDBrawlArena::SiteCount * 2; ++I)
    {
        Shots.Add({FString::Printf(TEXT("look%d"), I), I / 2, 430.f, BrawlBodyAt(I / 2, I % 2)});
    }
    FActorSpawnParameters Params;
    Camera = GetWorld()->SpawnActor<ACameraActor>(Params);
    Camera->GetCameraComponent()->SetFieldOfView(LDCamera::FieldOfView);
    Camera->GetCameraComponent()->bConstrainAspectRatio = false;
    ShotAt = 5.;
}

void ALDBrawlArenaPreview::Pose()
{
    const double Half = GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), I);
        if (!Arena) { continue; }
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const FVector2D At = BrawlBodyAt(I, Side), Other = BrawlBodyAt(I, 1 - Side);
            const FVector World = Arena->GetActorTransform().TransformPosition(FVector(At, Half));
            const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Other.Y - At.Y, Other.X - At.X));
            AActor* Body = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FRotator(0, Yaw, 0), World));
            auto* Root = NewObject<USceneComponent>(Body, TEXT("Root"));
            Body->SetRootComponent(Root);
            Root->RegisterComponent();
            Body->SetActorLocationAndRotation(World, FRotator(0, Yaw, 0));
            auto* Look = NewObject<ULDHumanoidVisualComponent>(Body, TEXT("Look"));
            Look->SetupAttachment(Root);
            Look->RegisterComponent();
            Look->ApplyPalette(uint8(I * 2 + Side));
            Look->DressBrawl(LDBrawlLooks::All().IsValidIndex(I * 2 + Side) ? &LDBrawlLooks::All()[I * 2 + Side] : nullptr);
            Bodies.Add(Body);
            Looks.Add(Look);
        }
    }
    Checks.Add(BrawlCheck(TEXT("bodies_posed"), Looks.Num() == 6, FString::Printf(TEXT("%d seat bodies"), Looks.Num())));
}

void ALDBrawlArenaPreview::Probe()
{
    // Sweeps a body capsule outward from each ring's centre and reports what stops it and where, as a body or a push meets it.
    const auto* Capsule = GetDefault<ALDCharacter>()->GetCapsuleComponent();
    const float Radius = Capsule->GetUnscaledCapsuleRadius(), Half = Capsule->GetUnscaledCapsuleHalfHeight();
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, Half);
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), I);
        if (!Arena) { continue; }
        // Ring 2's rails are down: probe it with the rails up as in ring 1 (the stage is set again before its shots).
        const FLDBrawlArenaState Shown = Arena->GetState();
        const struct { const TCHAR* Name; double AngleDeg; double FromCm; double ExpectLo, ExpectHi; bool bRailsDown; } Rays[] = {
            // Due north: through the north gap when gaps are open, else into the rail.
            {TEXT("north"), -90., 0., 0., 0., false},
            // A rail arc between gaps (north-north-east).
            {TEXT("rail_arc"), -60., 0., LDBrawlArena::RingRadiusCm - Radius - 3., LDBrawlArena::RingRadiusCm - Radius + 3., false},
            // Along the north-east diagonal: the pillar when pillars stand, else the rail.
            {TEXT("diagonal"), -45., 0., 0., 0., false},
        };
        for (const auto& Ray : Rays)
        {
            const double A = FMath::DegreesToRadians(Ray.AngleDeg);
            const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
            const FVector Start = Arena->GetActorTransform().TransformPosition(FVector(Dir * Ray.FromCm, Half + 2.));
            const FVector End = Arena->GetActorTransform().TransformPosition(FVector(Dir * (LDBrawlArena::CourtHalfCm - 100.), Half + 2.));
            FHitResult Hit;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBrawlProbe), false);
            const bool bHit = GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_Pawn, Shape, Query);
            const double Reach = bHit ? FVector::Dist2D(Hit.Location, Arena->GetActorLocation()) : LDBrawlArena::CourtHalfCm - 100.;
            const UPrimitiveComponent* Part = bHit ? Hit.GetComponent() : nullptr;
            const FString What = Part ? Part->GetName() : TEXT("nothing");
            double Lo = Ray.ExpectLo, Hi = Ray.ExpectHi;
            FString Expect;
            const bool bGapsOpen = Shown.bGaps;
            if (FCString::Strcmp(Ray.Name, TEXT("north")) == 0)
            {
                // Through an open gap the capsule runs on to the far wall (never stopped by the ring); a closed ring stops it.
                if (bGapsOpen && !Shown.bRailsDown) { Lo = LDBrawlArena::RingRadiusCm + 50.; Hi = 1e9; Expect = TEXT("passes the gap"); }
                else if (Shown.bRailsDown) { Lo = LDBrawlArena::RingRadiusCm + 50.; Hi = 1e9; Expect = TEXT("rails down: open"); }
                else { Lo = LDBrawlArena::RingRadiusCm - Radius - 3.; Hi = LDBrawlArena::RingRadiusCm - Radius + 3.; Expect = TEXT("stopped by the rail"); }
            }
            else if (FCString::Strcmp(Ray.Name, TEXT("diagonal")) == 0)
            {
                if (Shown.bPillars)
                {
                    const double Near = LDBrawlArena::PillarRingCm - LDBrawlArena::PillarRadiusCm - Radius;
                    Lo = Near - 6.; Hi = Near + 6.; Expect = TEXT("stopped by the pillar");
                }
                else if (Shown.bRailsDown) { Lo = LDBrawlArena::RingRadiusCm + 50.; Hi = 1e9; Expect = TEXT("rails down: open"); }
                else { Lo = LDBrawlArena::RingRadiusCm - Radius - 3.; Hi = LDBrawlArena::RingRadiusCm - Radius + 3.; Expect = TEXT("stopped by the rail"); }
            }
            else
            {
                if (Shown.bRailsDown) { Lo = LDBrawlArena::RingRadiusCm + 50.; Hi = 1e9; Expect = TEXT("rails down: open"); }
                else { Expect = TEXT("stopped by the rail"); }
            }
            const bool bOk = Reach >= Lo && Reach <= Hi;
            bPassed &= bOk;
            Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_sweep_%s"), I, Ray.Name), bOk,
                FString::Printf(TEXT("%s; capsule centre reached %.1f cm (want %.1f..%.1f), hit %s"), *Expect, Reach, Lo, Hi, *What)));
        }
        // Baked navigation under the centre and both entry points (opponent AI walks the ring on it).
        if (const auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
        {
            int32 OnNav = 0;
            for (const FVector& At : {Arena->CentreWorld(), Arena->EntryWorld(0), Arena->EntryWorld(1)})
            {
                FNavLocation Out;
                OnNav += Nav->ProjectPointToNavigation(At, Out, FVector(50., 50., 150.)) ? 1 : 0;
            }
            bPassed &= OnNav == 3;
            Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_navigation"), I), OnNav == 3, FString::Printf(TEXT("%d of 3 points on the navmesh"), OnNav)));
        }
        else
        {
            bPassed = false;
            Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_navigation"), I), false, TEXT("no navigation system")));
        }
        // Flight and sight policy of the parts (LDVisionDirector: a flight stops only at LDFadeable statics; sight at LDVision).
        const auto* Rails = Arena->GetRailCollision();
        const auto* Pillars = Arena->GetPillars();
        const bool bRailPolicy = Rails && !Rails->ComponentHasTag(ULDArtCatalog::FadeableTag)
            && Rails->GetCollisionResponseToChannel(ECC_GameTraceChannel2) == ECR_Ignore
            && Rails->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block && Rails->GetCollisionObjectType() == ECC_WorldStatic;
        const bool bPillarPolicy = Pillars && Pillars->ComponentHasTag(ULDArtCatalog::FadeableTag)
            && Pillars->GetCollisionResponseToChannel(ECC_GameTraceChannel2) == ECR_Ignore
            && Pillars->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
        bPassed &= bRailPolicy && bPillarPolicy;
        Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_rail_policy"), I), bRailPolicy, TEXT("rails block Pawn (WorldStatic), no LDFadeable, ignore LDVision: bodies stop, flights and sight pass")));
        Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_pillar_policy"), I), bPillarPolicy, TEXT("pillars block Pawn, carry LDFadeable (flights stop), ignore LDVision (sight passes)")));
        const int32 Slabs = Rails ? Rails->GetInstanceCount() : 0;
        TArray<LDBrawlArena::FRailSlab> Expected;
        LDBrawlArena::RailSlabs(Shown.bGaps, Expected);
        Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_rail_slabs"), I), Slabs == Expected.Num(), FString::Printf(TEXT("%d slabs"), Slabs)));
        bPassed &= Slabs == Expected.Num();
        const int32 PillarCount = Pillars ? Pillars->GetInstanceCount() : 0;
        Checks.Add(BrawlCheck(FString::Printf(TEXT("arena%d_pillars"), I), PillarCount == LDBrawlArena::PillarCount,
            FString::Printf(TEXT("%d pillars, shown=%d"), PillarCount, int32(Shown.bPillars))));
    }
}

void ALDBrawlArenaPreview::Aim(const FShot& Shot)
{
    const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Shot.Arena);
    if (!Arena || !Camera) { return; }
    const FVector Focus = Arena->GetActorTransform().TransformPosition(FVector(Shot.FocusLocal, LDCamera::TargetOffsetZ));
    const FRotator View(LDCamera::Pitch, LDCamera::Yaw, 0.);
    Camera->SetActorLocationAndRotation(Focus - View.Vector() * Shot.ArmCm, View);
    if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) { PC->SetViewTarget(Camera); }
}

void ALDBrawlArenaPreview::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Clock += DeltaSeconds;
    for (ULDHumanoidVisualComponent* Look : Looks) { if (Look) { Look->Animate(FVector::ZeroVector, DeltaSeconds); } }
    if (Next >= Shots.Num())
    {
        if (Clock >= ShotAt) { Finish(); }
        return;
    }
    if (!bRequested && Clock >= ShotAt - 1.5) { Aim(Shots[Next]); bRequested = true; }
    if (bRequested && Clock >= ShotAt)
    {
        const FString File = FPaths::Combine(Output, Shots[Next].Name + TEXT(".png"));
        FScreenshotRequest::RequestScreenshot(File, false, false);
        ++Next;
        bRequested = false;
        ShotAt = Clock + 2.;
    }
}

void ALDBrawlArenaPreview::Finish()
{
    static bool bDone = false;
    if (bDone) { return; }
    bDone = true;
    auto Report = MakeShared<FJsonObject>();
    Report->SetBoolField(TEXT("passed"), bPassed);
    Report->SetArrayField(TEXT("checks"), Checks);
    TArray<TSharedPtr<FJsonValue>> Names;
    for (const FShot& Shot : Shots) { Names.Add(MakeShared<FJsonValueString>(Shot.Name + TEXT(".png"))); }
    Report->SetArrayField(TEXT("screenshots"), Names);
    FString Text;
    const auto Writer = TJsonWriterFactory<>::Create(&Text);
    FJsonSerializer::Serialize(Report, Writer);
    FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Output, TEXT("BrawlArena.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    UE_LOG(LogLDTest, Display, TEXT("LD_BRAWL_ARENA_CAPTURE_DONE passed=%d out=%s"), int32(bPassed), *Output);
    FPlatformMisc::RequestExit(false);
}
