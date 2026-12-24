#include "World/LDBrawlCrowd.h"
#include "Animation/AnimSequence.h"
#include "Art/LDArtCatalog.h"
#include "Art/LDArtSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "World/LDBrawlArena.h"

namespace LDBrawlCrowdDetail
{
    // A figure's own steady share 0..1.
    double Share(int32 Index, int32 Salt)
    {
        return double(FCrc::MemCrc32(&Index, sizeof(Index), uint32(Salt) * 7919u + 17u) % 1000u) / 1000.;
    }
    // Dark enough never to be taken for a fighter, light enough that the rim lights draw their shape.
    const FLinearColor Shade(.10f, .10f, .12f);
}

FVector2D LDBrawlCrowd::Spot(int32 Index)
{
    using namespace LDBrawlCrowdDetail;
    Index = FMath::Clamp(Index, 0, Count - 1);
    // Spread over the four rail arcs between the gaps, back row and front row in turn.
    const int32 Arc = Index % LDBrawlArena::GapCount, InArc = Index / LDBrawlArena::GapCount;
    const int32 PerArc = (Count + LDBrawlArena::GapCount - 1) / LDBrawlArena::GapCount;
    const double Radius = InArc % 2 == 0 ? NearCm : FarCm;
    // The gap's way out keeps its width at any radius.
    const double Clear = FMath::Asin((LDBrawlArena::GapWidthCm * .5 + GapClearCm) / Radius);
    const double From = LDBrawlArena::GapAngle(Arc) + Clear, Span = UE_DOUBLE_HALF_PI - 2. * Clear;
    const double Along = FMath::Clamp((InArc + .5 + (Share(Index, 1) - .5) * .5) / PerArc, 0., 1.);
    const double Angle = From + Span * Along;
    return FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (Radius + 40. * Share(Index, 2));
}

double LDBrawlCrowd::HopCm(int32 Index, float AgeSeconds)
{
    using namespace LDBrawlCrowdDetail;
    const double Age = double(AgeSeconds) - .1 - .35 * Share(Index, 3);
    if (!FMath::IsFinite(AgeSeconds) || Age <= 0. || AgeSeconds >= CheerSeconds) { return 0.; }
    // Not everybody jumps, and nobody in step.
    const double Height = Share(Index, 4) < .3 ? 0. : 16. + 16. * Share(Index, 5);
    const double Beat = FMath::Frac(Age / (.42 + .1 * Share(Index, 6)));
    return Height * 4. * Beat * (1. - Beat) * FMath::Clamp((double(CheerSeconds) - AgeSeconds) / .5, 0., 1.);
}

ALDBrawlCrowd::ALDBrawlCrowd()
{
    PrimaryActorTick.bCanEverTick = true;
    bReplicates = false;
    SetCanBeDamaged(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

bool ALDBrawlCrowd::Fill()
{
    using namespace LDBrawlCrowdDetail;
    const FLDArtResolved* Art = ULDArtSubsystem::Get(this);
    if (!Art || !Figures.IsEmpty()) { return !Figures.IsEmpty(); }
    // The camp bodies in a steady order, without the chef (his cape and ladle belong to the Boss).
    TArray<const FLDArtCharacter*> Looks;
    TArray<uint8> Ids;
    Art->Monsters.GetKeys(Ids);
    Ids.Sort();
    for (const uint8 Id : Ids)
    {
        const FLDArtCharacter* Look = Art->Monsters.FindRef(Id);
        if (Look && Look->Mesh && Look->HeightCm > 1.f && Look->Attachments.IsEmpty() && Look->Find(ELDArtAnim::Idle)) { Looks.AddUnique(Look); }
    }
    if (Looks.IsEmpty()) { return false; }
    for (int32 Index = 0; Index < LDBrawlCrowd::Count; ++Index)
    {
        const FLDArtCharacter& Look = *Looks[(Index * 3 + Index / Looks.Num()) % Looks.Num()];
        const FVector2D At = LDBrawlCrowd::Spot(Index);
        const double Height = 160. + 26. * Share(Index, 7);
        const double Scale = Height / Look.HeightCm;
        auto* Mesh = NewObject<USkeletalMeshComponent>(this, NAME_None, RF_Transient);
        Mesh->SetSkeletalMeshAsset(Look.Mesh);
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetReceivesDecals(false);
        Mesh->SetCastShadow(false);
        Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
        // The catalog's yaw makes the model face +X; its feet stand on the floor here, not on a capsule's bottom.
        const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(-At.Y, -At.X)) + 30. * (Share(Index, 8) - .5);
        const FQuat Facing = FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw)) * Look.MeshTransform.GetRotation();
        Mesh->SetRelativeTransform(FTransform(Facing, FVector(At, 0.), Look.MeshTransform.GetScale3D() * Scale));
        Mesh->RegisterComponent();
        for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
        {
            if (UMaterialInstanceDynamic* Paint = Mesh->CreateDynamicMaterialInstance(Slot))
            {
                Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter, Shade);
                Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, FLinearColor::Black);
            }
        }
        FFigure& Figure = Figures.AddDefaulted_GetRef();
        Figure.Mesh = Mesh;
        Figure.Idle = Look.Find(ELDArtAnim::Idle)->Sequence;
        const FLDArtAnimation* Roused = Look.Find(Share(Index, 9) < .5 ? ELDArtAnim::Cast : ELDArtAnim::Attack);
        Figure.Roused = Roused ? Roused->Sequence.Get() : nullptr;
        Mesh->PlayAnimation(Figure.Idle.Get(), true);
        if (Figure.Idle.IsValid()) { Mesh->SetPosition(float(Share(Index, 10)) * Figure.Idle->GetPlayLength(), false); }
    }
    return true;
}

void ALDBrawlCrowd::Cheer() { CheerAge = 0.f; }

void ALDBrawlCrowd::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (CheerAge < 0.f) { return; }
    CheerAge += FMath::Max(0.f, DeltaSeconds);
    const bool bOver = CheerAge >= LDBrawlCrowd::CheerSeconds;
    for (int32 Index = 0; Index < Figures.Num(); ++Index)
    {
        FFigure& Figure = Figures[Index];
        USkeletalMeshComponent* Mesh = Figure.Mesh.Get();
        if (!Mesh) { continue; }
        FVector At = Mesh->GetRelativeLocation();
        At.Z = LDBrawlCrowd::HopCm(Index, CheerAge);
        Mesh->SetRelativeLocation(At);
        const bool bRouse = !bOver && CheerAge > .1f + .35f * float(LDBrawlCrowdDetail::Share(Index, 3));
        if (bRouse == Figure.bRoused || !Figure.Roused.IsValid()) { continue; }
        Figure.bRoused = bRouse;
        Mesh->PlayAnimation(bRouse ? Figure.Roused.Get() : Figure.Idle.Get(), true);
    }
    if (bOver) { CheerAge = -1.f; }
}
