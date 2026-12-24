#include "World/LDBrawlArena.h"

#include "Art/LDArtCatalog.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace LDBrawlArenaDetail
{

const TCHAR* const BrawlSurfacePath = TEXT("/Game/Lockdown/Art/Materials/M_ArtSurface.M_ArtSurface");
const TCHAR* const BrawlSurfaceFadePath = TEXT("/Game/Lockdown/Art/Materials/M_ArtSurfaceFade.M_ArtSurfaceFade");
const TCHAR* const BrawlFontPath = TEXT("/Game/Lockdown/Art/Fonts/ChineseText/F_NotoSansSC_Chinese.F_NotoSansSC_Chinese");
const TCHAR* const BrawlTextMaterialPath = TEXT("/Game/Lockdown/Art/Fonts/ChineseText/M_ChineseText.M_ChineseText");
// Component tags: the floor is the ring's walkable ground; every rail slab carries the rail tag (tests, captures).
const FName BrawlFloorTag(TEXT("LDBrawlFloor"));
const FName BrawlRailTag(TEXT("LDBrawlRail"));
const FName BrawlPillarTag(TEXT("LDBrawlPillar"));
const FName BrawlWallTag(TEXT("LDBrawlWall"));

// The colours of the 后街夜擂 look (docs/systems/BRAWL_ARENA.md §视觉): everything the fighters stand among is near grey, so
// the eight seat tints are the only saturated colours in the ring; the warm bulbs and the one crimson sign live outside it.
const FLinearColor BrawlRailPaint(.42f, .415f, .39f);
const FLinearColor BrawlPostPaint(.16f, .16f, .17f);
const FLinearColor BrawlPillarPaint(.07f, .07f, .075f);
const FLinearColor BrawlTapePaint(.55f, .55f, .53f);
const FLinearColor BrawlWallPaint(.06f, .058f, .062f);
const FLinearColor BrawlTrimPaint(.14f, .135f, .13f);
const FLinearColor BrawlShutterPaint(.22f, .225f, .23f);
const FLinearColor BrawlCableInk(.02f, .02f, .02f);
const FLinearColor BrawlBulbGlow(9.f, 5.2f, 2.2f);
const FLinearColor BrawlCapGlow(6.f, 6.f, 6.2f);
// Each ring's own colour, on its sign, the tube under its rail, the paint sprayed outside it and its two rim lights: crimson,
// teal, violet. Outside the rail only; the fighters' ground stays grey.
const FLinearColor BrawlAccents[] = {FLinearColor(1.f, .06f, .1f), FLinearColor(.02f, .85f, .72f), FLinearColor(.5f, .12f, 1.f)};
FLinearColor BrawlAccent(int32 Index) { return BrawlAccents[FMath::Clamp(Index, 0, int32(UE_ARRAY_COUNT(BrawlAccents)) - 1)]; }
const FLinearColor BrawlKeyColour(1.f, .94f, .86f);
const FLinearColor BrawlMoonColour(.55f, .68f, 1.f);

// Courtyard props: CC0 meshes the art catalog already imports (Quaternius Toon Shooter Game Kit, Kenney kits), placed in the
// court's corners, well away from the gaps, each scaled so its largest plan or height size is SizeCm.
struct FBrawlPropSpot { double X, Y, Yaw; };
struct FBrawlPropKind
{
    const TCHAR* Name; const TCHAR* Mesh; FLinearColor Tint; double SizeCm; bool bByHeight;
    TArray<FBrawlPropSpot> Spots;
};
const TArray<FBrawlPropKind>& BrawlPropKinds()
{
    static const TArray<FBrawlPropKind> Kinds = {
        {TEXT("Car"), TEXT("/Game/Lockdown/Art/Props/broken_car/Broken_Car.Broken_Car"),
            FLinearColor(.05f, .05f, .055f), 430., false, {{-1060., -1010., 32.}}},
        {TEXT("Container"), TEXT("/Game/Lockdown/Art/Props/shipping_container/Shipping_Container.Shipping_Container"),
            FLinearColor(.09f, .095f, .1f), 610., false, {{1180., -980., 90.}}},
        {TEXT("Crate"), TEXT("/Game/Lockdown/Art/Props/crate/Crate.Crate"), FLinearColor(.13f, .105f, .08f), 90., false,
            {{-1180., 1060., 8.}, {-1070., 1150., -14.}, {-1170., 1170., 31.}, {1080., -360., 20.}}},
        {TEXT("SmallContainer"), TEXT("/Game/Lockdown/Art/Props/container_small/Container_Small.Container_Small"),
            FLinearColor(.11f, .11f, .115f), 260., false, {{1230., -520., 90.}}},
        {TEXT("Bin"), TEXT("/Game/Lockdown/Art/Props/trash_bin/trash.trash"), FLinearColor(.07f, .075f, .07f), 100., true,
            {{-1330., 260., 0.}, {-1330., 390., 12.}, {1330., 640., -20.}, {-420., 1330., 0.}}},
        {TEXT("Lamp"), TEXT("/Game/Lockdown/Art/Props/street_lamp/light-curved.light-curved"), FLinearColor(.08f, .08f, .085f), 560., true, {{1240., 1180., -135.}}},
    };
    return Kinds;
}

UInstancedStaticMeshComponent* BrawlMakeInstances(AActor& Owner, USceneComponent* Parent, FName Name, UStaticMesh* Mesh)
{
    auto* Part = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
    Part->SetupAttachment(Parent);
    Part->SetStaticMesh(Mesh);
    Part->SetMobility(EComponentMobility::Static);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetCollisionResponseToAllChannels(ECR_Ignore);
    Part->SetGenerateOverlapEvents(false);
    Part->SetCanEverAffectNavigation(false);
    return Part;
}

// A static blocker: WorldStatic, blocks bodies and WorldStatic traces; never the ground-aim channel; the sight channel only
// when bSight.
void BrawlMakeBlocker(UPrimitiveComponent& Part, bool bSight, bool bNavigation)
{
    Part.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Part.SetCollisionObjectType(ECC_WorldStatic);
    Part.SetCollisionResponseToAllChannels(ECR_Block);
    Part.SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
    Part.SetCollisionResponseToChannel(ECC_GameTraceChannel2, bSight ? ECR_Block : ECR_Ignore);
    Part.SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    Part.SetCanEverAffectNavigation(bNavigation);
}

FTransform BrawlBox(const FVector& Centre, double YawDeg, const FVector& SizeCm)
{
    return FTransform(FRotator(0., YawDeg, 0.), Centre, SizeCm / 100.);
}

FTransform BrawlRod(const FVector& Base, double RadiusCm, double HeightCm)
{
    // The engine cylinder is 100 cm across and 100 cm tall about its centre.
    return FTransform(FRotator::ZeroRotator, Base + FVector(0, 0, HeightCm * .5), FVector(RadiusCm / 50., RadiusCm / 50., HeightCm / 100.));
}
}

using namespace LDBrawlArenaDetail;

double LDBrawlArena::GapAngle(int32 Index)
{
    return -UE_DOUBLE_HALF_PI + UE_DOUBLE_HALF_PI * double(((Index % LDBrawlArena::GapCount) + LDBrawlArena::GapCount) % LDBrawlArena::GapCount);
}

double LDBrawlArena::GapHalfAngle()
{
    return FMath::Asin(LDBrawlArena::GapWidthCm * .5 / LDBrawlArena::RingRadiusCm);
}

int32 LDBrawlArena::GapAt(double Angle)
{
    const double Half = LDBrawlArena::GapHalfAngle();
    for (int32 I = 0; I < LDBrawlArena::GapCount; ++I)
    {
        const double Off = FMath::Abs(FMath::UnwindRadians(Angle - LDBrawlArena::GapAngle(I)));
        if (Off <= Half) { return I; }
    }
    return INDEX_NONE;
}

FVector2D LDBrawlArena::PillarCentre(int32 Index)
{
    const double A = -UE_DOUBLE_PI * .25 + UE_DOUBLE_HALF_PI * double(((Index % LDBrawlArena::PillarCount) + LDBrawlArena::PillarCount) % LDBrawlArena::PillarCount);
    return FVector2D(FMath::Cos(A), FMath::Sin(A)) * LDBrawlArena::PillarRingCm;
}

FVector2D LDBrawlArena::ClearOfPillars(const FVector2D& At, double ClearCm, double MaxRadiusCm)
{
    for (int32 I = 0; I < LDBrawlArena::PillarCount; ++I)
    {
        const FVector2D Pillar = LDBrawlArena::PillarCentre(I);
        if (FVector2D::Distance(At, Pillar) >= ClearCm) { continue; }
        const FVector2D Inward = -Pillar.GetSafeNormal();
        FVector2D Way = (At - Pillar).GetSafeNormal();
        if (Way.IsNearlyZero() || (Pillar + Way * ClearCm).Size() > MaxRadiusCm) { Way = Inward; }
        return Pillar + Way * ClearCm;
    }
    return At;
}

FVector2D LDBrawlArena::EntryPoint(int32 Side)
{
    // Side 0 south-west (135°), side 1 north-east (-45°): the diagonal of pillars 0 and 2, rail behind both.
    const double A = Side == 0 ? UE_DOUBLE_PI * .75 : -UE_DOUBLE_PI * .25;
    return FVector2D(FMath::Cos(A), FMath::Sin(A)) * LDBrawlArena::EntryRingCm;
}

double LDBrawlArena::EntryYaw(int32 Side)
{
    const FVector2D To = -LDBrawlArena::EntryPoint(Side);
    return FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X));
}

bool LDBrawlArena::IsInside(const FVector2D& Local, double RadiusCm)
{
    return Local.SizeSquared() <= RadiusCm * RadiusCm;
}

int32 LDBrawlArena::ExitGap(const FVector2D& From, const FVector2D& To)
{
    const double R = LDBrawlArena::RingRadiusCm;
    if (!LDBrawlArena::IsInside(From, R) || LDBrawlArena::IsInside(To, R)) { return INDEX_NONE; }
    // |From + t D| = R for the t in (0, 1]: the larger root, since From lies inside.
    const FVector2D D = To - From;
    const double A = D.SizeSquared(), B = 2. * FVector2D::DotProduct(From, D), C = From.SizeSquared() - R * R;
    if (A <= 0.) { return INDEX_NONE; }
    const double T = (-B + FMath::Sqrt(FMath::Max(B * B - 4. * A * C, 0.))) / (2. * A);
    const FVector2D At = From + D * FMath::Clamp(T, 0., 1.);
    return LDBrawlArena::GapAt(FMath::Atan2(At.Y, At.X));
}

FVector2D LDBrawlArena::HoldInside(const FVector2D& From, const FVector2D& To)
{
    const double Limit = FMath::Max(LDBrawlArena::HoldRadiusCm, From.Size());
    const double Out = To.Size();
    // The slack absorbs the rounding of a landing clamped onto the circle and read back in world space.
    return Out <= Limit + .05 ? To : To * (Limit / Out);
}

double LDBrawlArena::BoundaryAt(int64 SinceDropMs, int64 ShrinkMs, double EndCm)
{
    if (SinceDropMs <= 0) { return LDBrawlArena::RingRadiusCm; }
    if (ShrinkMs <= 0 || SinceDropMs >= ShrinkMs) { return EndCm; }
    return FMath::Lerp(LDBrawlArena::RingRadiusCm, EndCm, double(SinceDropMs) / double(ShrinkMs));
}

double LDBrawlArena::OutsideCm(const FVector2D& Local, double BoundaryCm)
{
    return Local.Size() - BoundaryCm;
}

int32 LDBrawlArena::RingOutVictim(const double (&Outside)[2], const int32 (&LifeBp)[2])
{
    const bool bOut[2] = {Outside[0] > 0., Outside[1] > 0.};
    if (!bOut[0] && !bOut[1]) { return INDEX_NONE; }
    if (bOut[0] != bOut[1]) { return bOut[0] ? 0 : 1; }
    if (!FMath::IsNearlyEqual(Outside[0], Outside[1], .5)) { return Outside[0] > Outside[1] ? 0 : 1; }
    return LifeBp[1] < LifeBp[0] ? 1 : 0;
}

void LDBrawlArena::RailSlabs(bool bGaps, TArray<LDBrawlArena::FRailSlab>& Out)
{
    Out.Reset();
    const double Mid = LDBrawlArena::RingRadiusCm + LDBrawlArena::RailThicknessCm * .5;
    const auto Arc = [&](double From, double To)
    {
        const double Span = To - From;
        const int32 Count = FMath::Max(1, FMath::CeilToInt32(Span * LDBrawlArena::RingRadiusCm / LDBrawlArena::RailMaxChordCm));
        const double Step = Span / Count;
        for (int32 I = 0; I < Count; ++I)
        {
            const double M = From + Step * (I + .5);
            LDBrawlArena::FRailSlab Slab;
            Slab.Centre = FVector2D(FMath::Cos(M), FMath::Sin(M)) * Mid;
            Slab.YawDeg = FMath::RadiansToDegrees(M) + 90.;
            // The chord at the slab's middle line, with 1 cm of overlap at each joint so no seam lets a capsule through.
            Slab.LengthCm = 2. * Mid * FMath::Sin(Step * .5) + 2.;
            Out.Add(Slab);
        }
    };
    if (!bGaps) { Arc(0., UE_DOUBLE_TWO_PI); return; }
    const double Half = LDBrawlArena::GapHalfAngle();
    for (int32 I = 0; I < LDBrawlArena::GapCount; ++I) { Arc(LDBrawlArena::GapAngle(I) + Half, LDBrawlArena::GapAngle(I + 1) + (I + 1 == LDBrawlArena::GapCount ? UE_DOUBLE_TWO_PI : 0.) - Half); }
}

FVector2D LDBrawlArena::FramingFocus(const FVector2D& OwnLocal)
{
    // Two thirds towards the own body: the ring centre and the opponent stay on screen, the body never leaves the middle third.
    return OwnLocal * (2. / 3.);
}

ALDBrawlArena::ALDBrawlArena()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetReplicatingMovement(false);
    SetNetUpdateFrequency(10.f);
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    SetCanBeDamaged(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Root->SetMobility(EComponentMobility::Static);
    RootComponent = Root;

    Floor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Floor"));
    Floor->SetupAttachment(Root);
    Floor->SetStaticMesh(Cube.Object);
    Floor->SetMobility(EComponentMobility::Static);
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetCollisionObjectType(ECC_WorldStatic);
    Floor->SetCollisionResponseToAllChannels(ECR_Block);
    // The ground: ground-aim traces land on it; it never blocks sight.
    Floor->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
    Floor->ComponentTags.Add(BrawlFloorTag);
    Floor->SetCastShadow(false);

    RailCollision = BrawlMakeInstances(*this, Root, TEXT("RailCollision"), Cube.Object);
    RailCollision->SetMobility(EComponentMobility::Movable);
    BrawlMakeBlocker(*RailCollision, false, false);
    RailCollision->SetVisibility(false);
    RailCollision->SetHiddenInGame(true);
    RailCollision->ComponentTags.Add(BrawlRailTag);
    RailPosts = BrawlMakeInstances(*this, Root, TEXT("RailPosts"), Cylinder.Object);
    RailBars = BrawlMakeInstances(*this, Root, TEXT("RailBars"), Cube.Object);
    GapCaps = BrawlMakeInstances(*this, Root, TEXT("GapCaps"), Sphere.Object);
    RailTubes = BrawlMakeInstances(*this, Root, TEXT("RailTubes"), Cube.Object);
    RailTubes->SetCastShadow(false);
    for (auto* Part : {RailPosts.Get(), RailBars.Get(), GapCaps.Get(), RailTubes.Get()}) { Part->SetMobility(EComponentMobility::Movable); }
    GapCaps->SetCastShadow(false);

    Pillars = BrawlMakeInstances(*this, Root, TEXT("Pillars"), Cylinder.Object);
    Pillars->SetMobility(EComponentMobility::Movable);
    BrawlMakeBlocker(*Pillars, false, true);
    Pillars->ComponentTags.Add(ULDArtCatalog::FadeableTag);
    Pillars->ComponentTags.Add(BrawlPillarTag);
    PillarBands = BrawlMakeInstances(*this, Root, TEXT("PillarBands"), Cylinder.Object);
    PillarBands->SetMobility(EComponentMobility::Movable);
    PillarBands->ComponentTags.Add(ULDArtCatalog::FadeableTag);

    Walls = BrawlMakeInstances(*this, Root, TEXT("Walls"), Cube.Object);
    BrawlMakeBlocker(*Walls, true, true);
    Walls->ComponentTags.Add(ULDArtCatalog::FadeableTag);
    Walls->ComponentTags.Add(BrawlWallTag);
    WallTrim = BrawlMakeInstances(*this, Root, TEXT("WallTrim"), Cube.Object);
    WallTrim->ComponentTags.Add(ULDArtCatalog::FadeableTag);
    Shutters = BrawlMakeInstances(*this, Root, TEXT("Shutters"), Cube.Object);
    Shutters->ComponentTags.Add(ULDArtCatalog::FadeableTag);
    Cables = BrawlMakeInstances(*this, Root, TEXT("Cables"), Cube.Object);
    Cables->SetCastShadow(false);
    Bulbs = BrawlMakeInstances(*this, Root, TEXT("Bulbs"), Sphere.Object);
    Bulbs->SetCastShadow(false);
    Signs = BrawlMakeInstances(*this, Root, TEXT("Signs"), Cube.Object);
    Signs->SetCastShadow(false);
    for (const FBrawlPropKind& Kind : BrawlPropKinds())
    {
        auto* Part = BrawlMakeInstances(*this, Root, FName(*(FString(TEXT("Prop")) + Kind.Name)), nullptr);
        BrawlMakeBlocker(*Part, false, true);
        Part->ComponentTags.Add(ULDArtCatalog::FadeableTag);
        Props.Add(Part);
    }
    Windows = BrawlMakeInstances(*this, Root, TEXT("Windows"), Cube.Object);
    Windows->SetCastShadow(false);
    for (int32 I = 0; I < 4; ++I)
    {
        auto* Light = CreateDefaultSubobject<UPointLightComponent>(*FString::Printf(TEXT("StringLight%d"), I));
        Light->SetupAttachment(Root);
        Light->SetMobility(EComponentMobility::Movable);
        StringLights.Add(Light);
    }

    SignText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SignText"));
    SignText->SetupAttachment(Root);
    SignText->SetMobility(EComponentMobility::Static);
    SignText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SignText->SetCastShadow(false);

    KeyLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("KeyLight"));
    KeyLight->SetupAttachment(Root);
    KeyLight->SetMobility(EComponentMobility::Movable);
    SignLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("SignLight"));
    SignLight->SetupAttachment(Root);
    SignLight->SetMobility(EComponentMobility::Movable);
    LampLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("LampLight"));
    LampLight->SetupAttachment(Root);
    LampLight->SetMobility(EComponentMobility::Movable);
    for (int32 I = 0; I < 2; ++I)
    {
        auto* Light = CreateDefaultSubobject<UPointLightComponent>(*FString::Printf(TEXT("RimLight%d"), I));
        Light->SetupAttachment(Root);
        Light->SetMobility(EComponentMobility::Movable);
        RimLights.Add(Light);
    }
    BackLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BackLight"));
    BackLight->SetupAttachment(Root);
    BackLight->SetMobility(EComponentMobility::Movable);
}

void ALDBrawlArena::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDBrawlArena, State);
}

FName ALDBrawlArena::AnchorTag(int32 Index)
{
    return FName(*FString::Printf(TEXT("LDSceneAnchor:brawl_arena_%d"), Index));
}

ALDBrawlArena* ALDBrawlArena::Find(const UWorld* World, int32 Index)
{
    if (!World) { return nullptr; }
    for (TActorIterator<ALDBrawlArena> It(const_cast<UWorld*>(World)); It; ++It)
    {
        if (It->ArenaIndex == Index) { return *It; }
    }
    return nullptr;
}

FVector ALDBrawlArena::CentreWorld() const { return GetActorLocation(); }

FVector ALDBrawlArena::EntryWorld(int32 Side) const
{
    const FVector2D At = LDBrawlArena::EntryPoint(Side);
    return GetActorTransform().TransformPosition(FVector(At, 0.));
}

FRotator ALDBrawlArena::EntryRotation(int32 Side) const
{
    return FRotator(0., GetActorRotation().Yaw + LDBrawlArena::EntryYaw(Side), 0.);
}

FVector2D ALDBrawlArena::ToLocal(const FVector& World) const
{
    return FVector2D(GetActorTransform().InverseTransformPosition(World));
}

const ALDBrawlArena* ALDBrawlArena::HoldingAt(const UWorld* World, const FVector& Foot)
{
    if (!World) { return nullptr; }
    for (TActorIterator<ALDBrawlArena> It(const_cast<UWorld*>(World)); It; ++It)
    {
        const FVector2D Local = It->ToLocal(Foot);
        if (FMath::Max(FMath::Abs(Local.X), FMath::Abs(Local.Y)) > LDBrawlArena::CourtHalfCm) { continue; }
        return It->State.bRailsDown ? nullptr : *It;
    }
    return nullptr;
}

FVector ALDBrawlArena::HoldTravel(const FVector& From, const FVector& To) const
{
    const FVector2D Goal = ToLocal(To);
    const FVector2D Held = LDBrawlArena::HoldInside(ToLocal(From), Goal);
    if (Held == Goal) { return To; }
    return To + GetActorTransform().TransformVector(FVector(Held - Goal, 0.));
}

UMaterialInstanceDynamic* ALDBrawlArena::Paint(UPrimitiveComponent& Part, const FLinearColor& Tint, float Roughness,
    const FLinearColor& Glow, bool bFade)
{
    auto* Base = LoadObject<UMaterialInterface>(nullptr, bFade ? BrawlSurfaceFadePath : BrawlSurfacePath);
    if (!Base) { return nullptr; }
    auto* Mid = UMaterialInstanceDynamic::Create(Base, this);
    Mid->SetVectorParameterValue(ULDArtCatalog::TintParameter, Tint);
    Mid->SetVectorParameterValue(ULDArtCatalog::FlashParameter, Glow);
    Mid->SetScalarParameterValue(TEXT("Roughness"), Roughness);
    Part.SetMaterial(0, Mid);
    return Mid;
}

void ALDBrawlArena::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    if (HasAnyFlags(RF_ClassDefaultObject)) { return; }
    State = InitialState;
    BuildStatic();
    PaintAll();
    bShownOnce = false;
    Apply(false);
}

void ALDBrawlArena::BeginPlay()
{
    Super::BeginPlay();
    // A loaded map keeps the instances the editor laid; only the transient paints are made again.
    if (Walls->GetInstanceCount() == 0) { BuildStatic(); }
    bBuilt = true;
    PaintAll();
    if (HasAuthority()) { State = InitialState; }
    bShownOnce = false;
    Apply(false);
}

void ALDBrawlArena::BuildStatic()
{
    bBuilt = true;
    const double Court = LDBrawlArena::CourtHalfCm;
    // Floor: the court's square slab, top at the actor's origin.
    Floor->SetRelativeTransform(BrawlBox(FVector(0, 0, -10.), 0., FVector(Court * 2., Court * 2., 20.)));

    // Courtyard walls: four sides, the north one (the camera's backdrop) the tallest with a shop row; south lowest.
    Walls->ClearInstances(); WallTrim->ClearInstances(); Shutters->ClearInstances(); Signs->ClearInstances();
    const double T = LDBrawlArena::CourtWallThicknessCm, H = LDBrawlArena::CourtWallHeightCm;
    Walls->AddInstance(BrawlBox(FVector(0, -Court - T * .5, H * .75), 0., FVector(Court * 2. + T * 2., T, H * 1.5)));
    Walls->AddInstance(BrawlBox(FVector(0, Court + T * .5, H * .4), 0., FVector(Court * 2. + T * 2., T, H * .8)));
    Walls->AddInstance(BrawlBox(FVector(Court + T * .5, 0, H * .5), 0., FVector(T, Court * 2., H)));
    Walls->AddInstance(BrawlBox(FVector(-Court - T * .5, 0, H * .5), 0., FVector(T, Court * 2., H)));
    // North shop row: four roller shutters between pilasters, a fascia band above them, a cornice at the top.
    const double Face = -Court + 2.;
    for (int32 I = 0; I < 4; ++I)
    {
        const double X = -1050. + I * 700.;
        Shutters->AddInstance(BrawlBox(FVector(X, Face + 4., 140.), 0., FVector(520., 8., 280.)));
        // Shutter slats: thin dark lines across the shutter.
        for (int32 S = 0; S < 9; ++S) { WallTrim->AddInstance(BrawlBox(FVector(X, Face + 9., 20. + S * 30.), 0., FVector(520., 3., 3.))); }
        WallTrim->AddInstance(BrawlBox(FVector(X - 300., Face + 10., 220.), 0., FVector(60., 20., 440.)));
    }
    WallTrim->AddInstance(BrawlBox(FVector(1050. + 300., Face + 10., 220.), 0., FVector(60., 20., 440.)));
    WallTrim->AddInstance(BrawlBox(FVector(0, Face + 12., 330.), 0., FVector(Court * 2., 24., 40.)));
    WallTrim->AddInstance(BrawlBox(FVector(0, Face + 14., H * 1.5 - 10.), 0., FVector(Court * 2., 28., 20.)));
    // Side walls: a low coping and a drain line at their foot.
    for (const double Side : {-1., 1.})
    {
        WallTrim->AddInstance(BrawlBox(FVector(Side * (Court - 2.), 0, H - 8.), 0., FVector(16., Court * 2., 16.)));
        WallTrim->AddInstance(BrawlBox(FVector(Side * (Court - 10.), 0, 4.), 0., FVector(20., Court * 2., 8.)));
    }
    // Upper floor: a row of windows over the shops, a few lit warm behind blinds, the rest dark glass.
    Windows->ClearInstances();
    for (int32 I = 0; I < 8; ++I)
    {
        const double X = -1225. + I * 350.;
        if (I == 3 || I == 4) { continue; }
        const bool bLit = I == 0 || I == 2 || I == 6;
        (bLit ? Windows : WallTrim)->AddInstance(BrawlBox(FVector(X, Face + (bLit ? 3. : 6.), 520.), 0., FVector(170., 4., 110.)));
    }
    // Backdrop: the taller blocks behind the north wall and the side walls, dark against the night, so the court sits in a
    // street and not in a void; a few of their windows are lit.
    const struct { double X, Y, W, D, H; } Blocks[] = {
        {-1100., -Court - 700., 1300., 1300., 1250.}, {450., -Court - 900., 1500., 1700., 1650.}, {1500., -Court - 600., 700., 1100., 980.},
        {-Court - 650., -300., 1200., 2400., 1100.}, {Court + 650., -500., 1200., 2200., 1350.},
        {-Court - 600., 1100., 1100., 900., 760.}, {Court + 600., 1150., 1100., 900., 700.},
    };
    for (const auto& B : Blocks)
    {
        Walls->AddInstance(BrawlBox(FVector(B.X, B.Y, B.H * .5), 0., FVector(B.W, B.D, B.H)));
        // Lit windows on the face towards the court (south faces of the northern blocks, inner faces of the side ones).
        const bool bNorth = B.Y < -Court;
        const int32 Rows = int32(B.H / 320.), Cols = int32((bNorth ? B.W : B.D) / 300.);
        for (int32 R = 1; R < Rows; ++R)
        {
            for (int32 C = 0; C < Cols; ++C)
            {
                if (((R * 7 + C * 3 + int32(B.X)) % 5) != 0) { continue; }
                const double Along = -0.5 * (bNorth ? B.W : B.D) + 150. + C * 300.;
                const double Z = R * 320. + 60.;
                if (bNorth) { Windows->AddInstance(BrawlBox(FVector(B.X + Along, B.Y + B.D * .5 + 2., Z), 0., FVector(120., 4., 90.))); }
                else
                {
                    const double Inner = B.X < 0. ? B.X + B.W * .5 + 2. : B.X - B.W * .5 - 2.;
                    Windows->AddInstance(BrawlBox(FVector(Inner, B.Y + Along, Z), 90., FVector(120., 4., 90.)));
                }
            }
        }
    }
    // The sign board above the middle shutters and its neon tube frame.
    Signs->AddInstance(BrawlBox(FVector(0, Face + 6., 470.), 0., FVector(560., 10., 150.)));
    for (const double Side : {-1., 1.})
    {
        Signs->AddInstance(BrawlBox(FVector(Side * 290., Face + 12., 470.), 0., FVector(6., 6., 160.)));
        Signs->AddInstance(BrawlBox(FVector(0, Face + 12., 470. + Side * 80.), 0., FVector(586., 6., 6.)));
    }

    SignText->SetText(FText::FromString(TEXT("淫人王")));
    if (auto* Font = LoadObject<UFont>(nullptr, BrawlFontPath)) { SignText->SetFont(Font); }
    if (auto* TextPaint = LoadObject<UMaterialInterface>(nullptr, BrawlTextMaterialPath)) { SignText->SetTextMaterial(TextPaint); }
    SignText->SetHorizontalAlignment(EHTA_Center);
    SignText->SetVerticalAlignment(EVRTA_TextCenter);
    SignText->SetWorldSize(110.f);
    SignText->SetTextRenderColor((BrawlAccent(ArenaIndex) * .85f + FLinearColor(.15f, .15f, .15f)).ToFColor(true));
    // Facing south (towards the ring and the camera): the text's front is its local +X.
    SignText->SetRelativeLocationAndRotation(FVector(0, Face + 16., 470.), FRotator(0., 90., 0.));

    // String lights: two cables over the apron north and south of the ring, hung from the side walls, warm bulbs on them.
    Cables->ClearInstances(); Bulbs->ClearInstances();
    for (const double Y : {-1020., 1020.})
    {
        const int32 Bulbs_ = 15;
        for (int32 I = 0; I <= Bulbs_; ++I)
        {
            const double U = double(I) / Bulbs_;
            const double X = FMath::Lerp(-Court, Court, U);
            const double Sag = 70. * (1. - FMath::Square(2. * U - 1.));
            const double Z = 560. - Sag;
            Bulbs->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z - 12.), FVector(.11)));
            if (I < Bulbs_)
            {
                const double X2 = FMath::Lerp(-Court, Court, double(I + 1) / Bulbs_);
                const double U2 = double(I + 1) / Bulbs_;
                const double Z2 = 560. - 70. * (1. - FMath::Square(2. * U2 - 1.));
                const FVector A(X, Y, Z), B(X2, Y, Z2);
                const FVector D = B - A;
                Cables->AddInstance(FTransform(FRotationMatrix::MakeFromX(D).Rotator(), (A + B) * .5, FVector(D.Size() / 100., .015, .015)));
            }
        }
    }

    // Corner props, scaled to their designed size from their mesh bounds whatever their import scale.
    for (int32 K = 0; K < BrawlPropKinds().Num() && K < Props.Num(); ++K)
    {
        const FBrawlPropKind& Kind = BrawlPropKinds()[K];
        UInstancedStaticMeshComponent* Part = Props[K];
        Part->ClearInstances();
        UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Kind.Mesh);
        Part->SetStaticMesh(Mesh);
        if (!Mesh) { continue; }
        const FBox Bounds = Mesh->GetBoundingBox();
        const FVector Size = Bounds.GetSize();
        const double Measure = Kind.bByHeight ? Size.Z : FMath::Max(Size.X, Size.Y);
        const double Scale = Measure > 1. ? Kind.SizeCm / Measure : 1.;
        for (const FBrawlPropSpot& Spot : Kind.Spots)
        {
            // Stand the mesh on the floor whatever its pivot.
            const FVector Base(Spot.X, Spot.Y, -Bounds.Min.Z * Scale);
            Part->AddInstance(FTransform(FRotator(0., Spot.Yaw, 0.), Base, FVector(Scale)));
        }
    }
    LampLight->SetRelativeLocation(FVector(1120., 1060., 470.));
    LampLight->SetIntensityUnits(ELightUnits::Candelas);
    LampLight->SetLightColor(FLinearColor(1.f, .55f, .22f));
    LampLight->SetAttenuationRadius(1100.f);
    LampLight->SetSourceRadius(20.f);
    LampLight->SetCastShadows(true);

    // Two warm lights hang on each bulb string, so the apron outside the ring is lit a little, warm against the cold fog.
    for (int32 I = 0; I < StringLights.Num(); ++I)
    {
        if (!StringLights[I]) { continue; }
        StringLights[I]->SetRelativeLocation(FVector(I % 2 == 0 ? -700. : 700., I < 2 ? -1020. : 1020., 480.));
        StringLights[I]->SetIntensityUnits(ELightUnits::Candelas);
        StringLights[I]->SetLightColor(FLinearColor(1.f, .62f, .3f));
        StringLights[I]->SetAttenuationRadius(900.f);
        StringLights[I]->SetSourceRadius(30.f);
        StringLights[I]->SetCastShadows(false);
    }

    // Pillars: dark concrete posts, two pale tape bands each.
    Pillars->ClearInstances(); PillarBands->ClearInstances();
    for (int32 I = 0; I < LDBrawlArena::PillarCount; ++I)
    {
        const FVector Base(LDBrawlArena::PillarCentre(I), 0.);
        Pillars->AddInstance(BrawlRod(Base, LDBrawlArena::PillarRadiusCm, LDBrawlArena::PillarHeightCm));
        PillarBands->AddInstance(BrawlRod(Base + FVector(0, 0, 160.), LDBrawlArena::PillarRadiusCm + 1.5, 9.));
        PillarBands->AddInstance(BrawlRod(Base + FVector(0, 0, 45.), LDBrawlArena::PillarRadiusCm + 1.5, 9.));
    }

    // Lights: one warm key straight above the ring; a cool back light behind the north rail for rims; the sign's spill.
    KeyLight->SetRelativeLocationAndRotation(FVector(0, 0, 1150.), FRotator(-90., 0., 0.));
    KeyLight->SetIntensityUnits(ELightUnits::Candelas);
    KeyLight->SetLightColor(BrawlKeyColour);
    KeyLight->SetInnerConeAngle(24.f);
    KeyLight->SetOuterConeAngle(38.f);
    KeyLight->SetAttenuationRadius(2600.f);
    KeyLight->SetSourceRadius(40.f);
    KeyLight->SetSoftSourceRadius(120.f);
    KeyLight->SetCastShadows(true);
    BackLight->SetRelativeLocation(FVector(0, -1250., 650.));
    BackLight->SetIntensityUnits(ELightUnits::Candelas);
    BackLight->SetLightColor(BrawlMoonColour);
    BackLight->SetAttenuationRadius(2400.f);
    BackLight->SetSourceRadius(60.f);
    BackLight->SetCastShadows(false);
    SignLight->SetRelativeLocation(FVector(0, Face + 140., 430.));
    SignLight->SetIntensityUnits(ELightUnits::Candelas);
    SignLight->SetLightColor(BrawlAccent(ArenaIndex));
    SignLight->SetAttenuationRadius(1700.f);
    SignLight->SetCastShadows(false);
    SignLight->SetIntensity(240.f);
    // Two low lights in the ring's colour behind the west and east onlookers: they edge the figures, the walls and the props,
    // and stop short of the ring's middle.
    for (int32 I = 0; I < RimLights.Num(); ++I)
    {
        if (!RimLights[I]) { continue; }
        RimLights[I]->SetRelativeLocation(FVector(I == 0 ? -1260. : 1260., -260., 300.));
        RimLights[I]->SetIntensityUnits(ELightUnits::Candelas);
        RimLights[I]->SetLightColor(BrawlAccent(ArenaIndex));
        RimLights[I]->SetAttenuationRadius(1000.f);
        RimLights[I]->SetSourceRadius(40.f);
        RimLights[I]->SetCastShadows(false);
    }

    LayRails(State.bGaps);
}

void ALDBrawlArena::PaintAll()
{
    PaintFloor();
    Paint(*Walls, BrawlWallPaint, .9f, FLinearColor::Black, true);
    Paint(*WallTrim, BrawlTrimPaint, .8f, FLinearColor::Black, true);
    Paint(*Shutters, BrawlShutterPaint, .45f, FLinearColor::Black, true);
    Paint(*Signs, FLinearColor(.02f, .02f, .02f), .5f, BrawlAccent(ArenaIndex) * 4.f, false);
    Paint(*Cables, BrawlCableInk, .9f, FLinearColor::Black, false);
    // Props wear one neutral paint on every slot: the court around the ring stays out of the seat colours.
    for (int32 K = 0; K < BrawlPropKinds().Num() && K < Props.Num(); ++K)
    {
        UInstancedStaticMeshComponent* Part = Props[K];
        if (!Part->GetStaticMesh()) { continue; }
        UMaterialInstanceDynamic* Coat = Paint(*Part, BrawlPropKinds()[K].Tint, .8f, FLinearColor::Black, false);
        for (int32 Slot = 1; Coat && Slot < Part->GetNumMaterials(); ++Slot) { Part->SetMaterial(Slot, Coat); }
    }
    Paint(*Windows, FLinearColor(.2f, .16f, .1f), .4f, FLinearColor(1.6f, 1.05f, .5f), false);
    BulbPaint = Paint(*Bulbs, FLinearColor(.9f, .8f, .6f), .3f, BrawlBulbGlow, false);
    Paint(*Pillars, BrawlPillarPaint, .85f, FLinearColor::Black, true);
    Paint(*PillarBands, BrawlTapePaint, .35f, FLinearColor(.05f, .05f, .05f), true);
    Paint(*RailPosts, BrawlPostPaint, .6f, FLinearColor::Black, false);
    Paint(*RailBars, BrawlRailPaint, .4f, FLinearColor(.015f, .015f, .014f), false);
    Paint(*RailTubes, FLinearColor(.02f, .02f, .02f), .4f, BrawlAccent(ArenaIndex) * 2.2f, false);
    CapPaint = Paint(*GapCaps, FLinearColor::White, .2f, BrawlCapGlow, false);
}

void ALDBrawlArena::PaintFloor()
{
    if (!FloorPaint)
    {
        if (auto* Base = LoadObject<UMaterialInterface>(nullptr, FloorMaterialPath)) { FloorPaint = UMaterialInstanceDynamic::Create(Base, this); }
        else if (auto* Plain = LoadObject<UMaterialInterface>(nullptr, BrawlSurfacePath))
        {
            // Without the generated floor material (before LDBrawlArenaMap ran) the floor is a plain dark slab.
            FloorPaint = UMaterialInstanceDynamic::Create(Plain, this);
            FloorPaint->SetVectorParameterValue(ULDArtCatalog::TintParameter, FLinearColor(.05f, .05f, .055f));
        }
    }
    if (FloorPaint) { Floor->SetMaterial(0, FloorPaint); }
}

void ALDBrawlArena::LayRails(bool bGaps)
{
    TArray<LDBrawlArena::FRailSlab> Slabs;
    LDBrawlArena::RailSlabs(bGaps, Slabs);
    RailCollision->ClearInstances(); RailPosts->ClearInstances(); RailBars->ClearInstances(); GapCaps->ClearInstances(); RailTubes->ClearInstances();
    const double Z = 0.;
    const double Mid = LDBrawlArena::RingRadiusCm + LDBrawlArena::RailThicknessCm * .5;
    for (const LDBrawlArena::FRailSlab& Slab : Slabs)
    {
        RailCollision->AddInstance(BrawlBox(FVector(Slab.Centre, LDBrawlArena::RailHeightCm * .5), Slab.YawDeg, FVector(Slab.LengthCm, LDBrawlArena::RailThicknessCm, LDBrawlArena::RailHeightCm)));
        // Look: a top bar and a mid bar along the slab; a post at its start joint.
        RailBars->AddInstance(BrawlBox(FVector(Slab.Centre, Z + LDBrawlArena::RailHeightCm - 4.), Slab.YawDeg, FVector(Slab.LengthCm, 7., 7.)));
        RailBars->AddInstance(BrawlBox(FVector(Slab.Centre, Z + 52.), Slab.YawDeg, FVector(Slab.LengthCm, 5., 5.)));
        // A light tube at the rail's foot, outside it, in the ring's colour: the edge reads from any distance.
        const FVector2D Foot = Slab.Centre * ((Mid + 8.) / FMath::Max(1., Slab.Centre.Size()));
        RailTubes->AddInstance(BrawlBox(FVector(Foot, Z + 12.), Slab.YawDeg, FVector(Slab.LengthCm, 4., 4.)));
    }
    // Posts at every joint (a full ring closes on itself; with gaps each arc also gets its end post).
    const auto PostAt = [&](double Angle, double Radius, double Height)
    {
        RailPosts->AddInstance(BrawlRod(FVector(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Mid, Z), Radius, Height));
    };
    const int32 Count = Slabs.Num();
    for (int32 I = 0; I < Count; ++I)
    {
        const FVector2D C = Slabs[I].Centre;
        const double A = FMath::Atan2(C.Y, C.X);
        // Half a slab back along the ring from its centre.
        const double HalfStep = (Slabs[I].LengthCm - 2.) * .5 / Mid;
        PostAt(A - HalfStep, 4.5, LDBrawlArena::RailHeightCm);
    }
    if (bGaps)
    {
        const double Half = LDBrawlArena::GapHalfAngle();
        for (int32 G = 0; G < LDBrawlArena::GapCount; ++G)
        {
            for (const double Edge : {LDBrawlArena::GapAngle(G) - Half, LDBrawlArena::GapAngle(G) + Half})
            {
                // Gap posts: thicker and taller, a bright cap on each: where the exits are reads at a glance.
                PostAt(Edge, 9., LDBrawlArena::RailHeightCm + 18.);
                const FVector2D P = FVector2D(FMath::Cos(Edge), FMath::Sin(Edge)) * Mid;
                GapCaps->AddInstance(FTransform(FRotator::ZeroRotator, FVector(P, Z + LDBrawlArena::RailHeightCm + 24.), FVector(.2)));
            }
        }
    }
}

void ALDBrawlArena::SetState(const FLDBrawlArenaState& NewState)
{
    State = NewState;
    State.BoundaryRadiusCm = FMath::Clamp(State.BoundaryRadiusCm, 0.f, float(LDBrawlArena::RingRadiusCm));
    if (HasAuthority()) { ForceNetUpdate(); }
    Apply(true);
}

void ALDBrawlArena::OnRep_State() { Apply(true); }

void ALDBrawlArena::Apply(bool bAnimate)
{
    if (!bBuilt) { return; }
    const FLDBrawlArenaState Old = Shown;
    const bool bFirst = !bShownOnce;
    Shown = State;
    bShownOnce = true;
    if (bFirst || Old.bGaps != State.bGaps) { LayRails(State.bGaps); }
    // Rails: collision goes (or comes back) at once; the look sinks into the floor over LDBrawlArena::RailDropSeconds.
    RailCollision->SetCollisionEnabled(State.bRailsDown ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
    RailSinkTarget = State.bRailsDown ? float(LDBrawlArena::RailHeightCm + 30.) : 0.f;
    if (!bAnimate || bFirst) { RailSink = RailSinkTarget; }
    SinkRails();
    if (bFirst || !bAnimate || State.BoundaryRadiusCm > ShownBoundaryCm) { ShownBoundaryCm = State.BoundaryRadiusCm; }
    SetActorTickEnabled(RailSink != RailSinkTarget || ShownBoundaryCm != State.BoundaryRadiusCm);

    // Pillars.
    Pillars->SetVisibility(State.bPillars);
    PillarBands->SetVisibility(State.bPillars);
    Pillars->SetCollisionEnabled(State.bPillars ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);

    // Lights: a live ring is lit; an idle one keeps a dim key so it still reads as a place.
    KeyLight->SetIntensity(State.bLive ? 4300.f : 1300.f);
    BackLight->SetIntensity(State.bLive ? 320.f : 120.f);
    LampLight->SetIntensity(State.bLive ? 900.f : 400.f);
    for (UPointLightComponent* Light : StringLights) { if (Light) { Light->SetIntensity(State.bLive ? 620.f : 260.f); } }
    for (UPointLightComponent* Light : RimLights) { if (Light) { Light->SetIntensity(State.bLive ? 380.f : 240.f); } }
    if (BulbPaint) { BulbPaint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, State.bLive ? BrawlBulbGlow : BrawlBulbGlow * .35f); }

    if (FloorPaint)
    {
        const FVector C = GetActorLocation();
        FloorPaint->SetVectorParameterValue(TEXT("Centre"), FLinearColor(float(C.X), float(C.Y), float(C.Z), float(GetActorRotation().Yaw)));
        PaintRing();
        FloorPaint->SetVectorParameterValue(TEXT("Geo"), FLinearColor(float(LDBrawlArena::PillarRingCm), float(LDBrawlArena::PillarRadiusCm), float(LDBrawlArena::EntryRingCm),
            float(LDBrawlArena::GapHalfAngle())));
        const auto Seat = [](uint8 Slot) { return Slot < 8 ? ULDHumanoidVisualComponent::ContenderTint(Slot).CopyWithNewOpacity(1.f) : FLinearColor::Transparent; };
        FloorPaint->SetVectorParameterValue(TEXT("SeatA"), Seat(State.SeatA));
        FloorPaint->SetVectorParameterValue(TEXT("SeatB"), Seat(State.SeatB));
        FloorPaint->SetVectorParameterValue(TEXT("Accent"), BrawlAccent(ArenaIndex));
        FloorPaint->SetScalarParameterValue(TEXT("Live"), State.bLive ? 1.f : 0.f);
        FloorPaint->SetScalarParameterValue(TEXT("Pillars"), State.bPillars ? 1.f : 0.f);
    }
}

void ALDBrawlArena::PaintRing()
{
    if (!FloorPaint) { return; }
    FloorPaint->SetVectorParameterValue(TEXT("Ring"), FLinearColor(float(LDBrawlArena::RingRadiusCm), ShownBoundaryCm,
        State.bGaps ? 1.f : 0.f, State.bRailsDown ? 1.f : 0.f));
}

void ALDBrawlArena::SinkRails()
{
    for (auto* Part : {RailPosts.Get(), RailBars.Get(), GapCaps.Get(), RailTubes.Get()})
    {
        if (!Part) { continue; }
        Part->SetRelativeLocation(FVector(0, 0, -RailSink));
        Part->SetVisibility(RailSink < float(LDBrawlArena::RailHeightCm + 29.));
    }
}

void ALDBrawlArena::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const float Rate = float(LDBrawlArena::RailHeightCm + 30.) / LDBrawlArena::RailDropSeconds;
    RailSink = RailSink < RailSinkTarget ? FMath::Min(RailSinkTarget, RailSink + Rate * DeltaSeconds)
        : FMath::Max(RailSinkTarget, RailSink - Rate * DeltaSeconds);
    SinkRails();
    if (ShownBoundaryCm != State.BoundaryRadiusCm)
    {
        // The state steps a few cm at a time; the line glides, never more than a step or two behind it.
        const float Gap = ShownBoundaryCm - State.BoundaryRadiusCm;
        ShownBoundaryCm = FMath::Max(State.BoundaryRadiusCm, ShownBoundaryCm - FMath::Max(40.f, Gap * 8.f) * DeltaSeconds);
        PaintRing();
    }
    if (RailSink == RailSinkTarget && ShownBoundaryCm == State.BoundaryRadiusCm) { SetActorTickEnabled(false); }
}
