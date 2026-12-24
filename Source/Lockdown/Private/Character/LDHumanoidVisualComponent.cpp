#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDMechanicFeel.h"
#include "Audio/LDAudioFeel.h"
#include "Character/LDActionMotion.h"
#include "Character/LDCastLook.h"
#include "Components/AudioComponent.h"
#include "Core/LDLog.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "Art/LDArtCatalog.h"
#include "Art/LDArtSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/LDBrawlLooks.h"
#include "Character/LDCharacter.h"
#include "Character/LDBasketballAnimInstance.h"
#include "Character/LDCombatVfxCatalog.h"
#include "Character/LDHitFeel.h"
#include "Character/LDImpactFx.h"
#include "Character/LDModelPicking.h"
#include "Combat/LDCombatElements.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameState.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "UI/LDHUD.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDNavigationComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "UI/LDControlSettings.h"
#include "Vision/LDWorldViewRelay.h"
#include "World/LDObjectiveProps.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace LDHumanoidVisualDetail
{
    // How long after a body starts falling its killing blow's reaction still arrives and shows (seconds).
    constexpr double KillingReactionSeconds = .35;
    // Phase 2C / P3-C: whether another body's danger frame is muted for the local body (LDCastLook::DangerFrameOf with the
    // same probe as the world layer's frame: the signed clearance from the local body's capsule to the release's danger shape,
    // 0 inside it), so its charge stays silent only when it cannot reach the local body. Without content or a local body
    // nothing is muted. P4 A6: the C-12 incoming lock on the local body (ULDHumanoidVisualComponent::LocksLocalObserver, the
    // world layer's source) counts as inside, so a far heavy move locked on the local body is never muted.
    bool FarDangerMuted(const ULDHumanoidVisualComponent& Body, const FLDObservedCastView& Look, const FVector& At)
    {
        const UWorld* World = Body.GetWorld();
        const APlayerController* Local = World ? World->GetFirstPlayerController() : nullptr;
        const APawn* Observer = Local ? Local->GetPawn() : nullptr;
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        FString Error;
        if (!Observer || !LDDemoEntry::LoadRuntimeContent(Content, Error) || !Content) { return false; }
        const UCapsuleComponent* Capsule = Observer->FindComponentByClass<UCapsuleComponent>();
        const double BodyRadiusCm = Capsule ? double(Capsule->GetScaledCapsuleRadius()) : LDCastLook::LocalBodyRadiusCm;
        const FVector ObserverFeet = Observer->GetActorLocation() - FVector(0., 0., Capsule ? double(Capsule->GetScaledCapsuleHalfHeight()) : 0.);
        ULDHumanoidVisualComponent::FGroundWindup Tell;
        const bool bTell = Body.ReadGroundWindup(Tell);
        const FVector CasterFeet = bTell ? Tell.Feet : At;
        const AActor* CasterActor = Body.GetOwner();
        const FVector Forward = bTell ? Tell.Forward : CasterActor ? CasterActor->GetActorForwardVector() : FVector::ForwardVector;
        LDCastLook::FDangerProbe Probe;
        Probe.CasterCm = FVector::Dist2D(ObserverFeet, CasterFeet);
        Probe.ClearanceCm = LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Look, CasterFeet, Forward, nullptr, Body.LocksLocalObserver()), ObserverFeet,
            BodyRadiusCm);
        return LDCastLook::DangerFrameOf(Look, false, Probe, LDCastLook::DangerTermsOf(Content->Get().Parameters)).bMuted;
    }

    // Status markers and effect shapes around the skeletal body. Part order is fixed; indices below are used by Layout,
    // Animate and ApplyLook.
    enum EPart : int32
    {
        Burst, PartCount
    };
    enum EShape : uint8 { Cube, Sphere, Cylinder };
    struct FPartSpec
    {
        const TCHAR* Name;
        EShape Shape;
        FVector Scale; // BasicShapes units (100 cm)
    };
    // One effect shape, the release spark. Every status worn on a body is a Niagara state (UpdateStates).
    const FPartSpec Specs[PartCount] =
    {
        {TEXT("Burst"), Sphere, {.1,.1,.1}},
    };
    bool SampleBloodVertex(USkeletalMeshComponent& Mesh, FVector& OutLocation)
    {
        const USkeletalMesh* Asset = Mesh.GetSkeletalMeshAsset();
        const FSkeletalMeshRenderData* RenderData = Mesh.GetSkeletalMeshRenderData();
        const int32 LODIndex = Mesh.GetPredictedLODLevel();
        if (!Asset || !RenderData || !RenderData->LODRenderData.IsValidIndex(LODIndex)) { return false; }

        const FSkeletalMeshLODRenderData& LOD = RenderData->LODRenderData[LODIndex];
        FSkinWeightVertexBuffer* Weights = Mesh.GetSkinWeightBuffer(LODIndex);
        const int32 VertexCount = LOD.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices();
        if (VertexCount == 0 || !LOD.StaticVertexBuffers.PositionVertexBuffer.GetAllowCPUAccess()
            || !Weights || !Weights->GetNeedsCPUAccess() || Weights->GetNumVertices() != uint32(VertexCount)) { return false; }

        const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
        const int32 Head = Skeleton.FindBoneIndex(TEXT("head"));
        TBitArray<> BodyBones(false, Skeleton.GetNum());
        for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
        {
            const FString Name = Skeleton.GetBoneName(Bone).ToString();
            BodyBones[Bone] = Bone == Head || (Head != INDEX_NONE && Skeleton.BoneIsChildOf(Bone, Head))
                || Name == TEXT("pelvis") || Name.StartsWith(TEXT("spine")) || Name.StartsWith(TEXT("neck"))
                || Name.StartsWith(TEXT("clavicle_"));
        }
        const auto IsBodyVertex = [&](int32 Vertex)
        {
            int32 SectionIndex, SectionVertex;
            LOD.GetSectionFromVertexIndex(Vertex, SectionIndex, SectionVertex);
            if (!LOD.RenderSections.IsValidIndex(SectionIndex)) { return false; }
            const FSkelMeshRenderSection& Section = LOD.RenderSections[SectionIndex];
            if (Section.bDisabled || !Mesh.IsMaterialSectionShown(Section.MaterialIndex, LODIndex)) { return false; }

            uint32 BodyWeight = 0, TotalWeight = 0;
            for (uint32 Influence = 0; Influence < Weights->GetMaxBoneInfluences(); ++Influence)
            {
                const uint16 Weight = Weights->GetBoneWeight(Vertex, Influence);
                TotalWeight += Weight;
                const int32 LocalBone = Weights->GetBoneIndex(Vertex, Influence);
                if (Weight && Section.BoneMap.IsValidIndex(LocalBone) && BodyBones[Section.BoneMap[LocalBone]])
                { BodyWeight += Weight; }
            }
            return 2 * BodyWeight > TotalWeight;
        };

        // Rejection sampling gives each eligible render vertex the same chance. Fall back to a reservoir
        // for meshes with few torso or head vertices, and skin just the chosen vertex in the current pose.
        int32 Selected = INDEX_NONE;
        for (int32 Attempt = 0; Attempt < 32 && Selected == INDEX_NONE; ++Attempt)
        {
            const int32 Vertex = FMath::RandHelper(VertexCount);
            if (IsBodyVertex(Vertex)) { Selected = Vertex; }
        }
        if (Selected == INDEX_NONE)
        {
            int32 Eligible = 0;
            for (int32 Vertex = 0; Vertex < VertexCount; ++Vertex)
            {
                if (IsBodyVertex(Vertex) && FMath::RandHelper(++Eligible) == 0) { Selected = Vertex; }
            }
        }
        if (Selected == INDEX_NONE) { return false; }
        const FVector3f Position = USkinnedMeshComponent::GetSkinnedVertexPosition(&Mesh, Selected, LOD, *Weights);
        OutLocation = Mesh.GetComponentTransform().TransformPosition(FVector(Position));
        return !OutLocation.ContainsNaN();
    }

    const FLinearColor BurstColour(1.f,.95f,.7f);
    // A worn state that ends is cut at once and kept for its next onset (ShowLoop re-activates it), not destroyed.
    void Rest(UNiagaraComponent* Effect) { if (IsValid(Effect) && Effect->IsActive()) { Effect->DeactivateImmediate(); } }
    // Emissive over the whole body through the art materials' Flash: a typed hit flashes, then white; an appear glows.
    const FLinearColor FlashWhite(1.f,1.f,1.f), AppearGlow(1.f,.92f,.6f);
    FLinearColor HitColour(ELDObservedHitLook Look)
    {
        switch (Look)
        {
        case ELDObservedHitLook::Magic: return FLinearColor(.62f,.22f,1.f);
        case ELDObservedHitLook::Fire: return FLinearColor(1.f,.22f,.025f);
        case ELDObservedHitLook::Water: return FLinearColor(.05f,.62f,1.f);
        case ELDObservedHitLook::Electric: return FLinearColor(1.f,.78f,.05f);
        default: return BurstColour;
        }
    }
    // Below this ground speed a body stands instead of running in slow motion.
    constexpr float RunFromCmPerSec = 15.f;
    // The status markers' reference body height; wider and taller bodies spread their markers in proportion.
    constexpr float ReferenceHeightCm = 175.f;
    FLinearColor ColourOf(int32 Index)
    {
        return BurstColour;
    }
    ELDArtAnim ClipOf(LDBodyMotion::EAction Action)
    {
        switch (Action)
        {
        case LDBodyMotion::EAction::Attack: return ELDArtAnim::Attack;
        case LDBodyMotion::EAction::Cast: return ELDArtAnim::Cast;
        default: return ELDArtAnim::Count;
        }
    }
    // Status markers and effects toggle hidden often, and every toggle recreates the part's render proxy: kept out of
    // Lumen's surface cache and the distance-field scene, a toggle never asks for a card capture or a distance-field
    // object update. They are small tinted cues that light nothing around them.
    void KeepOutOfSceneLighting(UPrimitiveComponent& Part)
    {
        Part.bAffectDynamicIndirectLighting = false;
        Part.bAffectDistanceFieldLighting = false;
    }
    float LengthOf(const FLDArtAnimation* Entry)
    {
        return Entry && Entry->Sequence ? Entry->Sequence->GetPlayLength() : 0.f;
    }
}

ULDHumanoidVisualComponent::ULDHumanoidVisualComponent()
{
    using namespace LDHumanoidVisualDetail;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder"));
    Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyPivot"));
    Pivot->SetupAttachment(this);
    Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("ArtBody"));
    Mesh->SetupAttachment(Pivot);
    Mesh->SetReceivesDecals(false);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(false);
    // A body hidden from this view (another player's authority body on the Listen Host) evaluates no pose.
    Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
    Mesh->SetHiddenInGame(true);
    // Most bodies are never shown on this machine: the mesh ticks only once a look is applied (ApplyLook activates it).
    // Auto-activation would turn the tick back on.
    Mesh->bAutoActivate = false;
    Mesh->PrimaryComponentTick.bStartWithTickEnabled = false;
    Basketball = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Basketball"));
    Basketball->SetReceivesDecals(false);
    Basketball->SetupAttachment(Mesh);
    Basketball->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Basketball->SetGenerateOverlapEvents(false);
    Basketball->SetCanEverAffectNavigation(false);
    Basketball->SetHiddenInGame(true);
    KeepOutOfSceneLighting(*Basketball);
    for (int32 Index = 0; Index < PartCount; ++Index)
    {
        const FPartSpec& Spec = Specs[Index];
        UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Spec.Name);
        Part->SetStaticMesh(Spec.Shape == Cube ? CubeMesh.Object : Spec.Shape == Sphere ? SphereMesh.Object : CylinderMesh.Object);
        Part->SetupAttachment(Pivot);
        Part->SetRelativeScale3D(Spec.Scale);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
        // Markers and effects use the hidden-in-game flag, so a visibility change of the whole body never reveals them.
        Part->SetHiddenInGame(true);
        Part->SetCastShadow(false);
        KeepOutOfSceneLighting(*Part);
        Parts.Add(Part);
    }
}

void ULDHumanoidVisualComponent::OnRegister()
{
    Super::OnRegister();
    if (!GetWorld()) { return; }
    // Non-body layout points also own this hidden tree. Mark every child before validation/registration,
    // even when no character look has ever been applied.
    if (IsEditorOnly())
    {
        Pivot->bIsEditorOnly = true;
        Mesh->bIsEditorOnly = true;
        Basketball->bIsEditorOnly = true;
        for (UStaticMeshComponent* Part : Parts) { Part->bIsEditorOnly = true; }
        for (UMeshComponent* Part : Worn) { if (Part) { Part->bIsEditorOnly = true; } }
    }
    if (!Pivot->IsRegistered()) { Pivot->RegisterComponent(); }
    if (!Mesh->IsRegistered()) { Mesh->RegisterComponent(); }
    if (!Basketball->IsRegistered()) { Basketball->RegisterComponent(); }
    if (GetOwner()) { Mesh->AddTickPrerequisiteActor(GetOwner()); }
    for (UStaticMeshComponent* Part : Parts)
    {
        if (!Part->IsRegistered()) { Part->RegisterComponent(); }
    }
    for (UMeshComponent* Part : Worn)
    {
        if (Part && !Part->IsRegistered()) { Part->RegisterComponent(); }
    }
}

void ULDHumanoidVisualComponent::OnUnregister()
{
    ClearImpacts();
    if (IsValid(ChargeEffect)) { ChargeEffect->DestroyComponent(); }
    ChargeEffect = nullptr;
    if (IsValid(WindupEffect)) { WindupEffect->DestroyComponent(); }
    WindupEffect = nullptr;
    if (IsValid(PulseEffect)) { PulseEffect->DestroyComponent(); }
    PulseEffect = nullptr;
    for (TObjectPtr<UNiagaraComponent>& Hand : HandEffects)
    {
        if (IsValid(Hand)) { Hand->DestroyComponent(); }
        Hand = nullptr;
    }
    bHandsCharged = false;
    // The shield loop follows this body but belongs to the audio world: it ends with the body.
    if (ShieldSound.IsValid()) { LDAudioFeel::StopLoop(ShieldSound.Get()); }
    ShieldSound = nullptr;
    Super::OnUnregister();
}

void ULDHumanoidVisualComponent::ResetCloth()
{
    for (UMeshComponent* Part : Worn)
    {
        if (auto* Garment = Cast<USkeletalMeshComponent>(Part)) { Garment->ForceClothNextUpdateTeleportAndReset(); }
    }
}

void ULDHumanoidVisualComponent::KeepClothSettled(const FVector& BodyScale)
{
    const bool bScaled = !BodyScale.Equals(FVector::OneVector, ClothScaleSlack);
    const FVector At = GetComponentLocation();
    const bool bJumped = bClothHasAt && FVector::DistSquared(At, ClothLastAt) > FMath::Square(double(ClothJumpCm));
    ClothLastAt = At;
    bClothHasAt = true;
    if (bScaled == bClothSuspended && !bJumped) { return; }
    for (UMeshComponent* Part : Worn)
    {
        auto* Garment = Cast<USkeletalMeshComponent>(Part);
        if (!Garment) { continue; }
        if (bScaled && !bClothSuspended) { Garment->SuspendClothingSimulation(); }
        else if (!bScaled && bClothSuspended) { Garment->ResumeClothingSimulation(); }
        if (!bScaled) { Garment->ForceClothNextUpdateTeleportAndReset(); }
    }
    bClothSuspended = bScaled;
}

void ULDHumanoidVisualComponent::OnVisibilityChanged()
{
    Super::OnVisibilityChanged();
    // Shown again (a body walked back into sight, a respawn): its cloth starts from the pose, not from where it was hidden.
    if (GetVisibleFlag()) { ResetCloth(); bClothHasAt = false; }
    if (!GetVisibleFlag()) { ClearImpacts(); }
    if (!GetVisibleFlag()) { Basketball->SetHiddenInGame(true); HideCarried(); }
}

void ULDHumanoidVisualComponent::OnHiddenInGameChanged()
{
    Super::OnHiddenInGameChanged();
    if (bHiddenInGame) { ClearImpacts(); }
    if (bHiddenInGame) { Basketball->SetHiddenInGame(true); HideCarried(); }
}

void ULDHumanoidVisualComponent::ClearImpacts()
{
    PendingImpacts.Reset();
    PendingMeltOnsets.Reset();
    UWorld* World = GetWorld();
    if (auto* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr) { Impacts->ClearFor(*this); }
    if (IsValid(DashTrail)) { DashTrail->DeactivateImmediate(); }
    bDashing = false;
    LDHumanoidVisualDetail::Rest(ChargeEffect);
    LDHumanoidVisualDetail::Rest(WindupEffect);
    LDHumanoidVisualDetail::Rest(PulseEffect);
    for (TObjectPtr<UNiagaraComponent>& Hand : HandEffects) { LDHumanoidVisualDetail::Rest(Hand); }
    bHandsCharged = false;
}

bool ULDHumanoidVisualComponent::CanShowImpact() const
{
    const AActor* Owner = GetOwner();
    return FallAt < 0 && Owner && !Owner->IsHidden() && IsVisible() && !bHiddenInGame
        && Mesh && Mesh->IsVisible() && !Mesh->bHiddenInGame;
}

bool ULDHumanoidVisualComponent::ReadGroundWindup(FGroundWindup& Out) const
{
    const bool bAttack = Action == LDBodyMotion::EAction::Attack;
    const bool bCast = Action == LDBodyMotion::EAction::Cast && LDCastLook::IsCast(ShownCast);
    const float Age = ShownAge();
    if ((!bAttack && !bCast) || !Pivot || !CanShowImpact() || Age < 0.f || Age >= ActionImpactSeconds)
    {
        return false;
    }
    const FTransform& Space = Pivot->GetComponentTransform();
    Out.Feet = Space.TransformPosition(FVector(0, 0, -HalfHeight));
    Out.Forward = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
    Out.Cast = bCast ? ShownCast : FLDObservedCastView();
    Out.Progress = Age / ActionImpactSeconds;
    Out.WindupSeconds = ActionImpactSeconds;
    Out.ComboStep = bAttack ? FMath::Clamp<uint8>(ComboStep, 1, 3) : 0;
    Out.bCommit = bCast && bCommitTell;
    return true;
}

bool ULDHumanoidVisualComponent::LocksLocalObserver() const
{
    const UWorld* World = GetWorld();
    const ALDPlayerController* PC = World ? Cast<ALDPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!PC || (PC->GetPawn() && PC->GetPawn() == GetOwner())) { return false; }
    // The world layer's frame read (LDWorldLabels): the living observer's current frame of its own match and life.
    const FLDOwnerState& Own = PC->OwnerState;
    const ALDWorldViewRelay* Relay = Own.LifePhase == ELDLifePhase::Alive ? PC->LocalView() : nullptr;
    const FLDObservedFrameRead Read = Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
    const FLDWorldView* Frame = Read.Frame && Read.Status == ELDObservedViewStatus::Current
        && Read.Frame->MatchGeneration == Own.Match && Read.Frame->ObserverLife == Own.Life ? Read.Frame : nullptr;
    if (!Frame || Frame->IncomingLocks.IsEmpty()) { return false; }
    for (const FLDObservedUnitView& Unit : Frame->Units)
    {
        if (Relay->ReadPresentedBody(Unit.Handle, Unit.ObservationEpoch) == this) { return LDCastLook::LocksObserver(*Frame, Unit.Handle); }
    }
    return false;
}

bool ULDHumanoidVisualComponent::IsCarriedShown() const
{
    return IsValid(CarriedProp) && !CarriedProp->bHiddenInGame && CarriedProp->GetStaticMesh() != nullptr;
}

void ULDHumanoidVisualComponent::HideCarried()
{
    if (IsValid(CarriedProp)) { CarriedProp->SetHiddenInGame(true); }
}

void ULDHumanoidVisualComponent::UpdateCarried(float Speed, float EffectScale)
{
    using LDObjectiveProps::ECarried;
    ECarried Item = ECarried::None;
    bool bOwn = false, bPresented = false, bOverheated = false;
    FGuid Contender;
    const UWorld* World = GetWorld();
    const ALDPlayerController* PC = World && Art && !bCampBody ? Cast<ALDPlayerController>(World->GetFirstPlayerController()) : nullptr;
    const ALDGameState* State = PC ? World->GetGameState<ALDGameState>() : nullptr;
    const FLDPublicMatchView* Public = State ? &State->PublicMatch : nullptr;
    // Nothing to wear unless someone carries a public objective now.
    const bool bAnyCarried = Public && (Public->Emblems.ContainsByPredicate([](const FLDEmblemView& Emblem) { return Emblem.Carrier.IsValid(); })
        || Public->Objectives.ContainsByPredicate([](const FLDObjectiveView& Goal) { return Goal.Kind == ELDObjectiveKind::Escort && Goal.Carrier.IsValid(); }));
    if (bAnyCarried)
    {
        const FLDOwnerState& Own = PC->OwnerState;
        if (PC->GetPawn() && PC->GetPawn() == GetOwner())
        {
            bOwn = Own.Match != 0 && Own.Match == Public->Generation;
            Contender = Own.ContenderId;
        }
        else if (Cast<ALDObservedEntityProxy>(GetOwner()))
        {
            // SC-06: only a body the relay presents now from the observer's current frame of this match (the frame the world layer
            // reads); its contender's identity comes from that frame, never from a body the observer does not see.
            const ALDWorldViewRelay* Relay = PC->LocalView();
            const FLDObservedFrameRead Read = Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
            const FLDWorldView* Frame = Read.Frame && Read.Status == ELDObservedViewStatus::Current && Read.Frame->MatchGeneration == Own.Match
                && Read.Frame->ObserverLife == Own.Life && Read.Frame->MatchGeneration == Public->Generation ? Read.Frame : nullptr;
            for (int32 Index = 0; Frame && Index < Frame->Units.Num(); ++Index)
            {
                const FLDObservedUnitView& Unit = Frame->Units[Index];
                if (Unit.Kind != ELDObservedUnitKind::Contender || Relay->ReadPresentedBody(Unit.Handle, Unit.ObservationEpoch) != this) { continue; }
                bPresented = true;
                Contender = Unit.ContenderId;
                break;
            }
        }
        if (bOwn || bPresented)
        {
            Item = LDObjectiveProps::CarriedBy(*Public, Contender);
            for (const FLDEmblemView& Emblem : Public->Emblems) { bOverheated |= Emblem.Carrier == Contender && Emblem.Ping.bOverheated; }
        }
    }
    const AActor* Owner = GetOwner();
    const bool bShown = FallAt < 0 && Owner && !Owner->IsHidden() && IsVisible() && !bHiddenInGame && Mesh && Mesh->IsVisible() && !Mesh->bHiddenInGame;
    if (!LDObjectiveProps::WearsCarried(Item, bOwn, bPresented, bShown))
    {
        HideCarried();
        CarriedShown = uint8(ECarried::None);
        return;
    }
    if (CarriedShown != uint8(Item) || CarriedMountedFor != Art || CarriedMountedHeight != Art->HeightCm)
    {
        CarriedShown = uint8(Item);
        CarriedMountedFor = Art;
        CarriedMountedHeight = Art->HeightCm;
        const bool bEmblem = Item == ECarried::Emblem;
        UStaticMesh* CarriedMesh = LDObjectiveProps::FindMesh(*this, bEmblem ? LDObjectiveProps::EmblemSpraycan : LDObjectiveProps::EscortCase,
            bEmblem ? TEXT("the carried emblem (the carrier's public marker only)") : TEXT("the carried black box (the carrier's public marker only)"));
        if (!CarriedMesh)
        {
            if (IsValid(CarriedProp)) { CarriedProp->SetStaticMesh(nullptr); }
            HideCarried();
            return;
        }
        if (!IsValid(CarriedProp))
        {
            UObject* Outer = Owner ? static_cast<UObject*>(const_cast<AActor*>(Owner)) : static_cast<UObject*>(this);
            CarriedProp = NewObject<UStaticMeshComponent>(Outer, NAME_None, RF_Transient);
            LDObjectiveProps::MakePresentationOnly(*CarriedProp);
            LDHumanoidVisualDetail::KeepOutOfSceneLighting(*CarriedProp);
            CarriedProp->bIsEditorOnly = IsEditorOnly();
            CarriedProp->SetHiddenInGame(true);
            CarriedProp->SetupAttachment(Mesh);
            CarriedProp->RegisterComponent();
        }
        LDObjectiveProps::Dress(*CarriedProp, CarriedMesh);
        // Mounted for the base body in the pivot space and carried by the body mesh, so it follows the shown facing, lean and
        // growth (SetGrowPct scales the mesh about the feet).
        const FTransform Mount = LDObjectiveProps::BackMount(Item, CarriedMesh->GetBoundingBox(), HalfHeight, Art->HeightCm);
        CarriedBase = Mount.GetRelativeTransform(Art->MeshTransform);
        CarriedProp->SetRelativeTransform(CarriedBase);
        LDObjectiveProps::SetGlow(*CarriedProp, FLinearColor::Black);
    }
    if (!IsValid(CarriedProp) || !CarriedProp->GetStaticMesh()) { return; }
    // A3: a pickpocket stack the local owner lands on this carrier tilts the back item once and spits gold paint.
    const int32 Stacks = PC && PC->CombatView.PickpocketTarget == Contender && Contender.IsValid() ? PC->CombatView.PickpocketStacks : 0;
    if (Stacks > CarriedPickStacks)
    {
        CarriedJoltAt = Clock;
        ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
        const LDHitVfx::FBurst Sparks = LDHitVfx::ImmuneSparksOf(EffectScale);
        if (Impacts && !Sparks.IsEmpty() && CanShowImpact()) { Impacts->Kit(CarriedProp->GetComponentLocation(), Sparks, this); }
    }
    CarriedPickStacks = Stacks;
    // A3: the stride bounce, the overheat shiver and the jolt ride on the mounted transform (presentation only).
    const LDObjectiveProps::FCarryJostle Jostle = LDObjectiveProps::CarryJostle(Clock, Speed, bOverheated, CarriedJoltAt >= 0. ? Clock - CarriedJoltAt : -1.);
    FTransform Jostled = CarriedBase;
    Jostled.AddToTranslation(FVector(0., 0., Jostle.ZCm));
    Jostled.SetRotation(FQuat(FRotator(Jostle.PitchDeg, 0., Jostle.RollDeg)) * CarriedBase.GetRotation());
    CarriedProp->SetRelativeTransform(Jostled);
    // The carried emblem keeps a softer breath of its gold, red hot while it overheats; the box shows its own paint.
    if (Item == ECarried::Emblem) { LDObjectiveProps::SetGlow(*CarriedProp, LDObjectiveProps::CarriedGlow(Clock, bOverheated)); }
    CarriedProp->SetHiddenInGame(false);
}

void ULDHumanoidVisualComponent::UpdateCharge(float EffectScale)
{
    // Hit-stop may hold the pose. Charging ends on the cast clock itself.
    const double Age = Clock - ActionOnset;
    if (Action != LDBodyMotion::EAction::Cast || !LDCastLook::Marks(ShownCast, LDCastLook::ChargeWindup)
        || bCampBody || Age < 0. || Age >= ActionImpactSeconds || EffectScale <= 0.f || !CanShowImpact())
    {
        LDHumanoidVisualDetail::Rest(ChargeEffect);
        return;
    }
    if (!IsValid(ChargeEffect))
    {
        UWorld* World = GetWorld();
        auto* Fx = World && FApp::CanEverRender() ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
        UNiagaraSystem* System = Fx ? Fx->GetChargeSystem() : nullptr;
        if (!System) { return; }
        ChargeEffect = NewObject<UNiagaraComponent>(GetOwner(), NAME_None, RF_Transient);
        ChargeEffect->SetAutoActivate(false);
        ChargeEffect->SetAsset(System);
        ChargeEffect->SetupAttachment(Pivot);
        ChargeEffect->SetAbsolute(false, false, true);
        ChargeEffect->RegisterComponent();
    }
    ChargeEffect->SetRelativeLocation(FVector(0, 0, HeightCm * .5f - HalfHeight));
    if (ChargeEffectOnset != ActionOnset || !ChargeEffect->IsActive())
    {
        ChargeEffectOnset = ActionOnset;
        ChargeEffect->Activate(true);
    }
}

namespace LDHumanoidWindupDetail
{
    // A Cobalt system of the local Fab store (Holy, silent: none of its emitters holds an audio renderer), loaded once; missing
    // stores are logged once and leave the cast without it.
    UNiagaraSystem* CobaltSystem(const TCHAR* Package)
    {
        static TMap<FName, TWeakObjectPtr<UNiagaraSystem>> Systems;
        static bool bMissingLogged = false;
        if (UNiagaraSystem* Cached = Systems.FindRef(FName(Package)).Get()) { return Cached; }
        const FString Leaf = FPackageName::GetShortName(Package);
        UNiagaraSystem* System = FPackageName::DoesPackageExist(Package)
            ? LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("%s.%s"), Package, *Leaf)) : nullptr;
        if (!System)
        {
            if (!bMissingLogged)
            {
                bMissingLogged = true;
                UE_LOG(LogTemp, Display, TEXT("LD_WINDUP_FX_LOCAL_ONLY %s is not installed (Fab local store); casts gather no aura."), Package);
            }
            return nullptr;
        }
        Systems.Add(FName(Package), System);
        return System;
    }
    // The Holy family by the skill's one colour (LDHudNext::OwnSkillInk): Seraph is blue (no element, water, chill), Radiant
    // gold (fire, electric), Dawn green (rot only: green never shows for a skill without it).
    const TCHAR* HolyOf(uint8 Element, bool bNova)
    {
        static const TCHAR* const Aura[3] = {TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Seraph"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Radiant"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Dawn")};
        static const TCHAR* const Nova[3] = {TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Holy_Nova_Seraph"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Holy_Nova_Radiant"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Holy_Nova_Dawn")};
        const int32 Family = Element == 1 || Element == 3 ? 1 : Element == 5 ? 2 : 0;
        return bNova ? Nova[Family] : Aura[Family];
    }
}

void ULDHumanoidVisualComponent::UpdateWindup(float EffectScale)
{
    constexpr double LingerCutSeconds = .6;
    using namespace LDHumanoidWindupDetail;
    // The windup gathering at the feet (VFX.md §0: real Niagara systems, never a Slate ring), tiered by the public marks (a
    // heavy move gathers the Radiant aura, wider; a light cast the Dawn aura, smaller). A windup of WindupGatherMinSeconds or more
    // gathers the aura while it runs and lets it fade out on its own (Deactivate) at its end; a shorter cast pulses a small nova
    // at its feet on its release instead. The Cobalt packs are Fab Standard, local-only: without the store nothing shows.
    if (bCampBody || EffectScale <= 0.f || !CanShowImpact() || !FApp::CanEverRender())
    {
        LDHumanoidVisualDetail::Rest(WindupEffect);
        LDHumanoidVisualDetail::Rest(PulseEffect);
        return;
    }
    const double Age = Clock - ActionOnset;
    const bool bCast = Action == LDBodyMotion::EAction::Cast && LDCastLook::IsCast(ShownCast);
    const bool bHeavy = bCast && LDCastLook::Marks(ShownCast, LDCastLook::Commit);
    uint8 Element = LDObservation::MainElementOf(ShownCast.Elements);
    // The local body's own cast: the skill's one colour from the authority's entry (its public elements may still be withheld).
    if (const auto* Local = GetWorld() ? Cast<ALDPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
        Local && Local->GetPawn() == GetOwner() && Local->HUDUI && Local->CombatView.ActionEntry != ELDCombatEntry::None)
    { Element = Local->HUDUI->OwnEntryElement(Local->CombatView.ActionEntry); }
    const float Crowd = FMath::Clamp(EffectScale, .5f, 1.f);
    const auto Make = [this](TObjectPtr<UNiagaraComponent>& Effect, UNiagaraSystem* System)
    {
        if (!IsValid(Effect))
        {
            Effect = NewObject<UNiagaraComponent>(GetOwner(), NAME_None, RF_Transient);
            Effect->SetAutoActivate(false);
            Effect->SetupAttachment(Pivot);
            Effect->SetAbsolute(false, true, true);
            Effect->RegisterComponent();
        }
        if (Effect->GetAsset() != System) { Effect->SetAsset(System); }
        // Upright at the feet, whatever the body's lean.
        Effect->SetRelativeLocation(FVector(0, 0, -HalfHeight + 2.f));
        Effect->SetWorldRotation(FRotator::ZeroRotator);
    };
    if (bCast && ActionImpactSeconds >= WindupGatherMinSeconds && Age >= 0. && Age < ActionImpactSeconds)
    {
        UNiagaraSystem* System = CobaltSystem(HolyOf(Element, false));
        if (!System) { return; }
        if (!IsValid(WindupEffect) || bWindupHeavy != bHeavy || WindupEffect->GetAsset() != System)
        {
            Make(WindupEffect, System);
            bWindupHeavy = bHeavy;
            WindupEffectOnset = -1.;
        }
        // The aura grows into the release and keeps the crowd budget's scale.
        const float Scale = (bHeavy ? .85f : .6f) * Crowd * (.8f + .2f * FMath::Clamp(float(Age / FMath::Max(ActionImpactSeconds, .01f)), 0.f, 1.f));
        WindupEffect->SetRelativeLocation(FVector(0, 0, -HalfHeight + 2.f));
        WindupEffect->SetWorldRotation(FRotator::ZeroRotator);
        WindupEffect->SetWorldScale3D(FVector(Scale));
        if (WindupEffectOnset != ActionOnset)
        {
            WindupEffectOnset = ActionOnset;
            WindupReleasedAt = -1.;
            WindupEffect->Activate(true);
        }
    }
    else if (IsValid(WindupEffect) && WindupEffect->IsActive() && !WindupEffect->IsComplete())
    {
        // Released, cancelled or replaced: no new particles, the standing ones finish their life; the aura's light particle
        // never does (it washed the paving at the feet white for the rest of the match), so what is left is cut shortly after.
        if (WindupReleasedAt < 0.) { WindupReleasedAt = Clock; WindupEffect->Deactivate(); }
        else if (Clock - WindupReleasedAt > LingerCutSeconds) { WindupEffect->DeactivateImmediate(); WindupReleasedAt = -1.; }
    }
    // A short cast's release: one nova at the feet, once per cast.
    if (bCast && ActionImpactSeconds < WindupGatherMinSeconds && ShownAge() >= ActionImpactSeconds && PulseEffectOnset != ActionOnset
        && ShownAge() - ActionImpactSeconds < .2f)
    {
        PulseEffectOnset = ActionOnset;
        if (UNiagaraSystem* System = CobaltSystem(HolyOf(Element, true)))
        {
            Make(PulseEffect, System);
            bPulseHeavy = bHeavy;
            PulseEffect->SetWorldScale3D(FVector((bHeavy ? .6f : .45f) * Crowd));
            PulseEffect->Activate(true);
            PulsePlayedAt = Clock;
        }
    }
    // The nova's light particle outlives its burst as well: cut once its burst is over.
    else if (PulsePlayedAt >= 0. && Clock - PulsePlayedAt > LingerCutSeconds + .4 && IsValid(PulseEffect))
    {
        if (PulseEffect->IsActive()) { PulseEffect->DeactivateImmediate(); }
        PulsePlayedAt = -1.;
    }
}

void ULDHumanoidVisualComponent::UpdateHandCharge(bool bAiming, float EffectScale)
{
    // Only the local body's held aim and its windup, in the skill's one colour; the owner's tracked ElectricFX orb stands in
    // without the local store (and is the electric skills' own).
    static const TCHAR* const OrbPath = TEXT("/Game/ElectricFX/Niagara/Electric/NS_Electric_Orb.NS_Electric_Orb");
    static const FName HandSockets[2] = {TEXT("hand_r"), TEXT("hand_l")};
    const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    const bool bLocal = Viewer && GetOwner() && Viewer->GetPawn() == GetOwner();
    const bool bWindup = Action == LDBodyMotion::EAction::Cast && LDCastLook::IsCast(ShownCast) && Clock - ActionOnset < ActionImpactSeconds;
    const bool bOn = bLocal && (bAiming || bWindup) && EffectScale > 0.f && CanShowImpact() && FApp::CanEverRender() && IsValid(Mesh);
    if (!bOn)
    {
        if (bHandsCharged)
        {
            for (UNiagaraComponent* Hand : HandEffects) { if (IsValid(Hand)) { Hand->Deactivate(); } }
            bHandsCharged = false;
        }
        return;
    }
    const auto* LocalPC = Cast<ALDPlayerController>(Viewer);
    const uint8 Element = bWindup && LocalPC && LocalPC->HUDUI && LocalPC->CombatView.ActionEntry != ELDCombatEntry::None
        ? LocalPC->HUDUI->OwnEntryElement(LocalPC->CombatView.ActionEntry) : bWindup ? LDObservation::MainElementOf(ShownCast.Elements) : AimElement;
    static TWeakObjectPtr<UNiagaraSystem> Orb;
    if (!Orb.IsValid()) { Orb = LoadObject<UNiagaraSystem>(nullptr, OrbPath); }
    const TCHAR* const CobaltHand = Element == 3 ? nullptr : Element == 1
        ? TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Arcane/NS_CVX_Arcane_Twinkle_Hit_Ruby")
        : Element == 5 ? TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Nature/NS_CVX_Nature_Thorn_Explosion_Toxic")
        : TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Arcane/NS_CVX_Arcane_Twinkle_Hit_Ethereal");
    UNiagaraSystem* const Cobalt = CobaltHand ? LDHumanoidWindupDetail::CobaltSystem(CobaltHand) : nullptr;
    UNiagaraSystem* const System = Cobalt ? Cobalt : Orb.Get();
    if (!System) { return; }
    const float Scale = (Cobalt ? (Element == 5 ? .12f : .3f) : .2f) * FMath::Clamp(EffectScale, .5f, 1.f);
    for (int32 Side = 0; Side < 2; ++Side)
    {
        TObjectPtr<UNiagaraComponent>& Hand = HandEffects[Side];
        if (!Mesh->DoesSocketExist(HandSockets[Side])) { continue; }
        if (!IsValid(Hand))
        {
            Hand = NewObject<UNiagaraComponent>(GetOwner(), NAME_None, RF_Transient);
            Hand->SetAutoActivate(false);
            Hand->SetupAttachment(Mesh, HandSockets[Side]);
            Hand->SetUsingAbsoluteScale(true);
            Hand->RegisterComponent();
        }
        if (Hand->GetAsset() != System) { Hand->SetAsset(System); }
        Hand->SetWorldScale3D(FVector(Scale));
        // A one-shot twinkle starts again as it ends: the hands keep sparkling while the aim is held.
        if (!bHandsCharged || !Hand->IsActive() || Hand->IsComplete()) { Hand->Activate(true); }
    }
    bHandsCharged = true;
}

void ULDHumanoidVisualComponent::UpdateSlice(float EffectScale)
{
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const bool bAttack = Action == LDBodyMotion::EAction::Attack;
    const bool bSkill = Action == LDBodyMotion::EAction::Cast && LDCastLook::IsCast(ShownCast);
    if (!Impacts || !Art || !FApp::CanEverRender() || !CanShowImpact() || EffectScale <= 0.f || (!bAttack && !bSkill))
    {
        return;
    }
    const FTransform& Space = Pivot->GetComponentTransform();
    const FVector Facing = GetOwner() ? GetOwner()->GetActorForwardVector() : Space.GetUnitAxis(EAxis::X);
    const float Age = ShownAge();
    const uint8 Step = FMath::Clamp<uint8>(ComboStep, 1, 3);
    if (SliceActionOnset != ActionOnset)
    {
        SliceActionOnset = ActionOnset;
        Impacts->EndReleases(*this);
    }
    // Record the basic strike so the victim's impact can still resolve its direction and combo stage.
    if (bAttack && SwingReleasedOnset != ActionOnset && Age >= ActionImpactSeconds)
    {
        SwingReleasedOnset = ActionOnset;
        const float Late = Age - ActionImpactSeconds;
        if (Late < .2f)
        {
            const FVector Centre = Space.TransformPosition(FVector(0, 0, .55f * HeightCm - HalfHeight));
            Impacts->NoteStrike(*this, Step >= 3 ? LDSliceVfx::EStrike::Finisher : LDSliceVfx::EStrike::Basic, Centre, Facing, bOwnBody);
        }
    }
}
void ULDHumanoidVisualComponent::SetElementStates(const TArray<FLDObservedStatus>& Statuses)
{
    static constexpr ELDDemoStatusId Ids[ElementStates] = {ELDDemoStatusId::Burn, ELDDemoStatusId::Wet, ELDDemoStatusId::Electrified,
        ELDDemoStatusId::Chilled, ELDDemoStatusId::Rotten};
    for (int32 Index = 0; Index < ElementStates; ++Index)
    {
        const FLDObservedStatus* Found = Statuses.FindByPredicate([Index](const FLDObservedStatus& Status) { return Status.StatusId == uint8(Ids[Index]); });
        StateStacks[Index] = Found ? FMath::Max<uint8>(Found->Stacks, 1) : 0;
    }
    const auto Has = [&Statuses](ELDDemoStatusId Id)
    { return Statuses.ContainsByPredicate([Id](const FLDObservedStatus& Status) { return Status.StatusId == uint8(Id); }); };
    GuardOn[1] = Has(ELDDemoStatusId::Braced);
    GuardOn[2] = Has(ELDDemoStatusId::Empowered);
    static constexpr ELDDemoStatusId Control[9] = {ELDDemoStatusId::Root, ELDDemoStatusId::RespawnProtection, ELDDemoStatusId::Slow,
        ELDDemoStatusId::AttackSlowed, ELDDemoStatusId::Stun, ELDDemoStatusId::Disarm, ELDDemoStatusId::Silence, ELDDemoStatusId::Taunt, ELDDemoStatusId::Exposed};
    for (int32 Index = 3; Index < 12; ++Index) { GuardOn[Index] = Has(Control[Index - 3]); }
    // A camp member on guard braces as a contender does; enraged, it flares as a taunt does.
    GuardOn[1] |= Has(ELDDemoStatusId::CampGuarding);
    GuardOn[10] |= Has(ELDDemoStatusId::CampEnraged);
    bHardControl = Has(ELDDemoStatusId::Root) || Has(ELDDemoStatusId::Stun);
    bBuffed = Has(ELDDemoStatusId::Braced) || Has(ELDDemoStatusId::Empowered);
    bDebuffed = Has(ELDDemoStatusId::Slow) || Has(ELDDemoStatusId::AttackSlowed) || Has(ELDDemoStatusId::Exposed);
    bLockedOut = Has(ELDDemoStatusId::Disarm) || Has(ELDDemoStatusId::Silence);
    bTaunted = Has(ELDDemoStatusId::Taunt);
    bCampEnraged = Has(ELDDemoStatusId::CampEnraged);
    bCampReturning = Has(ELDDemoStatusId::CampReturning);
}

void ULDHumanoidVisualComponent::SetLevel(uint8 Level)
{
    if (Level == 0) { bLevelUp = false; }
    else if (ShownLevel > 0 && Level > ShownLevel) { bLevelUp = true; }
    ShownLevel = Level;
}

void ULDHumanoidVisualComponent::UpdateStates(bool bFalling, float EffectScale)
{
    static constexpr LDSliceVfx::ESystem Systems[ElementStates] = {LDSliceVfx::ESystem::BurnState, LDSliceVfx::ESystem::WetState,
        LDSliceVfx::ESystem::ShockState, LDSliceVfx::ESystem::ChillState, LDSliceVfx::ESystem::RotState};
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const bool bShow = Impacts && Art && FApp::CanEverRender() && CanShowImpact() && !bFalling && EffectScale > 0.f;
    const FTransform& Space = Pivot->GetComponentTransform();
    const FVector Feet = Space.TransformPosition(FVector(0, 0, -HalfHeight)), Head = Space.TransformPosition(FVector(0, 0, HeightCm - HalfHeight));
    for (int32 Index = 0; Index < ElementStates; ++Index)
    {
        // A state starting on a body the local player sees stings once, whatever the effect strength.
        const bool bStarted = StateStacks[Index] > 0 && !bFalling;
        if (bStarted && !StateSounded[Index] && CanShowImpact()) { LDAudioFeel::StateOnset(*this, bOwnBody, Index, Pivot->GetComponentLocation()); }
        StateSounded[Index] = bStarted;
        if (Index == 0)
        {
            // A hard control and a camp member's aggro and walk home sting once per start, on the same terms.
            const FVector At = Pivot->GetComponentLocation();
            const auto Edge = [this, bFalling, &At](bool bOn, bool& bSounded, ELDAudioCue Cue)
            {
                if (bOn && !bFalling && !bSounded && CanShowImpact()) { LDAudioFeel::BodyCue(*this, bOwnBody, Cue, At); }
                bSounded = bOn && !bFalling;
            };
            Edge(bHardControl, bControlSounded, ELDAudioCue::ControlApplied);
            Edge(bCampBody && bCampEnraged, bEnragedSounded, ELDAudioCue::MobAggro);
            Edge(bCampBody && bCampReturning, bReturningSounded, ELDAudioCue::MobReset);
            // Buffs, debuffs, lockouts and a taunt. Another body's shield appearing sounds ShieldGain (the own one sounds it
            // with its number), and every shown shield loops ShieldLoop while it lasts.
            Edge(bBuffed, bBuffSounded, ELDAudioCue::BuffOn);
            Edge(!bOwnBody && (Cue & Shielded) != 0, bShieldSounded, ELDAudioCue::ShieldGain);
            const bool bShieldLoop = (Cue & Shielded) != 0 && !bFalling && CanShowImpact();
            if (bShieldLoop && !(ShieldSound.IsValid() && ShieldSound->IsPlaying())) { ShieldSound = LDAudioFeel::ShieldLoop(*this, bOwnBody, *Pivot); }
            else if (!bShieldLoop && ShieldSound.IsValid()) { LDAudioFeel::StopLoop(ShieldSound.Get()); ShieldSound = nullptr; }
            Edge(bDebuffed, bDebuffSounded, ELDAudioCue::DebuffOn);
            Edge(bLockedOut, bLockoutSounded, ELDAudioCue::LockoutOn);
            Edge(bTaunted, bTauntSounded, ELDAudioCue::TauntOn);
        }
        const bool bOn = bShow && StateStacks[Index] > 0;
        if (!bOn)
        {
            // A worn burn or rot parks its original system for reuse rather than ending it (ULDImpactFxSubsystem::RestLoop).
            if (Impacts) { Impacts->RestLoop(StateEffects[Index]); }
            else { LDHumanoidVisualDetail::Rest(StateEffects[Index]); }
            continue;
        }
        // Stacks raise the strength (others' bodies a little dimmer); the radius follows the body's height.
        const float Strength = 2.2f * FMath::Min(1.f + .25f * (StateStacks[Index] - 1), 1.75f) * (bOwnBody ? 1.f : .75f) * FMath::Clamp(EffectScale, .45f, 1.f);
        // Both effects sample the posed triangles of their skeletal mesh parent.
        const bool bSamplesMesh = Systems[Index] == LDSliceVfx::ESystem::ChillState || Systems[Index] == LDSliceVfx::ESystem::BurnState;
        USceneComponent* Anchor = bSamplesMesh ? static_cast<USceneComponent*>(Mesh.Get()) : Pivot.Get();
        if (!Anchor) { Impacts->RestLoop(StateEffects[Index]); continue; }
        StateEffects[Index] = Impacts->ShowLoop(*Anchor, StateEffects[Index], Systems[Index], Feet, Head,
            LDSliceVfx::ElementInk(uint8(Index == 0 ? ELDCombatElement::Fire : Index == 1 ? ELDCombatElement::Water : Index == 2 ? ELDCombatElement::Shock
                : Index == 3 ? ELDCombatElement::Chill : ELDCombatElement::Rot)), .17f * HeightCm, Strength, 1.e4f, bOwnBody, true);
    }
    // The state on the body itself: a low element-tinted rim shell over the pose, pulsing in the element's own rhythm (burn a
    // warm quick breath, wet a slow sheen, shock a flicker with gaps, chill a long slow creep, rot uneven). One state per body
    // at a time (the first it holds), well under a hit's rim, so the pool stays free for hits.
    if (bShow && Mesh)
    {
        int32 Held = INDEX_NONE;
        for (int32 Index = 0; Index < ElementStates && Held == INDEX_NONE; ++Index) { if (StateStacks[Index] > 0) { Held = Index; } }
        if (Held != INDEX_NONE && Clock >= StateShellAt)
        {
            static constexpr float Period[ElementStates] = {.5f, .95f, .16f, 1.3f, .7f};
            static constexpr float Lasts[ElementStates] = {.55f, 1.f, .12f, 1.35f, .75f};
            static constexpr float Level[ElementStates] = {.5f, .6f, .7f, .6f, .6f};
            const float Chance = FMath::FRand();
            // Shock skips beats; rot's beats are uneven.
            const bool bBeat = Held != 2 || Chance > .4f;
            const float Next = Held == 4 ? FMath::Lerp(.35f, 1.1f, Chance) : Period[Held];
            if (bBeat)
            {
                LDHitVfx::FGhosts Shell;
                Shell.bShow = true;
                Shell.bShell = true;
                Shell.Seconds = Lasts[Held];
                Shell.Glow = LDSliceVfx::ElementInk(uint8(Held == 0 ? ELDCombatElement::Fire : Held == 1 ? ELDCombatElement::Water : Held == 2 ? ELDCombatElement::Shock
                    : Held == 3 ? ELDCombatElement::Chill : ELDCombatElement::Rot)) * Level[Held] * (bOwnBody ? 1.f : .75f) * FMath::Clamp(EffectScale, .45f, 1.f);
                Impacts->Ghost(*Mesh, Shell, *this);
            }
            StateShellAt = Clock + Next;
        }
    }
    // Guards and stances under the element states, hits and telegraphs: a shield (from the cue), braced, the own empowered
    // basics; and a self skill's aura from its release for its hold, eased in and out.
    static constexpr LDSliceVfx::ESystem Guards[GuardStates] = {LDSliceVfx::ESystem::ShieldState, LDSliceVfx::ESystem::BracedState,
        LDSliceVfx::ESystem::EmpoweredState,
        LDSliceVfx::ESystem::RootState, LDSliceVfx::ESystem::ProtectedState, LDSliceVfx::ESystem::SlowState, LDSliceVfx::ESystem::AttackSlowState,
        LDSliceVfx::ESystem::StunState, LDSliceVfx::ESystem::DisarmState, LDSliceVfx::ESystem::SilenceState, LDSliceVfx::ESystem::TauntState,
        LDSliceVfx::ESystem::ExposedState, LDSliceVfx::ESystem::ReturnState};
    const float Guard = 1.5f * (bOwnBody ? 1.f : .75f) * FMath::Clamp(EffectScale, .45f, 1.f);
    bool bWorn[GuardStates];
    for (int32 Index = 0; Index < GuardStates; ++Index) { bWorn[Index] = GuardOn[Index]; }
    bWorn[0] = (Cue & Shielded) != 0;
    bWorn[3] |= (Cue & Rooted) != 0;
    bWorn[4] |= (Cue & Protected) != 0;
    bWorn[12] = (Cue & Returning) != 0;
    for (int32 Index = 0; Index < GuardStates; ++Index)
    {
        if (!bShow || !bWorn[Index])
        {
            LDHumanoidVisualDetail::Rest(GuardEffects[Index]);
            continue;
        }
        GuardEffects[Index] = Impacts->ShowLoop(*Pivot, GuardEffects[Index], Guards[Index], Feet, Head, FLinearColor::White, .17f * HeightCm,
            Guard, 1.e4f, bOwnBody);
    }
    // P1-D 免控霸体 over the guards: the amber shell and the hexagon anchor plate while the immunity lasts.
    UpdateImmuneStance(bShow && bControlImmune, Feet, EffectScale);
    // Phase 2E card looks worn at the feet (回春's ring, 补一脚's chase ring) and the reflect window's guard ring: re-placed
    // under the body every frame so they follow it, gone the frame their cue bit clears (a broken mend's shards are their own
    // body effect). The reflect ring belongs to the 2026-12 feel pass: ld.Feel.Legacy shows the window as before (nothing).
    static constexpr uint16 AuraBits[CardAuraLooks] = {LDObservation::MendAura, LDObservation::ChaseRing, LDObservation::ReflectWindow,
        LDObservation::DuelOpen};
    const FVector AuraFloor = bShow && CardAuras != 0 ? Impacts->FloorUnder(Feet) + FVector(0, 0, 2.f) : Feet;
    for (int32 Index = 0; Index < CardAuraLooks; ++Index)
    {
        // P3-C (FFA 回春): only the own body wears the inward dashed ring; another body's mend is an ankle glow.
        const LDHitVfx::FCardAuraLook Look = LDHitVfx::CardAuraLookOf(AuraBits[Index], bOwnBody);
        if (!bShow || (CardAuras & AuraBits[Index]) == 0 || Look.System == LDSliceVfx::ESystem::Count
            || (AuraBits[Index] == LDObservation::ReflectWindow && LDMechanicFeel::Legacy()))
        {
            LDHumanoidVisualDetail::Rest(CardAuraEffects[Index]);
            continue;
        }
        const float Strength = Look.Intensity * (bOwnBody ? 1.f : LDHitVfx::CardAuraOtherDim) * FMath::Clamp(EffectScale, .45f, 1.f);
        CardAuraEffects[Index] = Impacts->ShowLoop(*Pivot, CardAuraEffects[Index], Look.System, AuraFloor, AuraFloor + FVector(0, 0, 1.f),
            Look.Tint, Look.Width, Strength, 1.e4f, bOwnBody);
    }
    if (bLevelUp)
    {
        bLevelUp = false;
        // A visible body's level-up sounds its effect's sound whatever the effect strength (2D for the own body, which also
        // hears its level-up sting from the owner tracker).
        if (!bFalling && CanShowImpact()) { LDAudioFeel::BodyCue(*this, bOwnBody, ELDAudioCue::LevelUpOther, Pivot->GetComponentLocation()); }
        if (bShow)
        {
            const FVector Foot = GetComponentLocation() - FVector::UpVector * HalfHeight;
            // 升级特效跟随 (2026-12-20 playtest): it rides on the body instead of staying where the level was gained.
            Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::LevelUp, Impacts->FloorUnder(Foot), this);
        }
    }
}

void ULDHumanoidVisualComponent::UpdateImmuneStance(bool bShow, const FVector& Feet, float EffectScale)
{
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const LDHitVfx::FImmuneLook Look = LDHitVfx::ImmuneLookOf(bOwnBody, EffectScale);
    if (!bShow || !Impacts || !Look.bShow || !Mesh)
    {
        if (IsValid(ImmuneBase)) { ImmuneBase->SetHiddenInGame(true); }
        ImmuneShellAt = -1;
        return;
    }
    // The shell: a fresh amber rim every PulseSeconds, each lasting two pulses, so the edge never gaps.
    if (ImmuneShellAt < 0 || Clock >= ImmuneShellAt)
    {
        Impacts->Ghost(*Mesh, Look.Shell, *this);
        ImmuneShellAt = Clock + Look.PulseSeconds;
    }
    if (!IsValid(ImmuneBase))
    {
        UObject* Outer = GetOwner() ? static_cast<UObject*>(GetOwner()) : static_cast<UObject*>(this);
        UMaterialInstanceDynamic* Paint = Impacts->MakeLayerPaint(*Outer, Look.BaseMask);
        UStaticMesh* Plane = Impacts->LayerPlane();
        if (!Paint || !Plane) { return; }
        ImmuneBase = NewObject<UStaticMeshComponent>(Outer, NAME_None, RF_Transient);
        ImmuneBase->SetStaticMesh(Plane);
        ImmuneBase->SetMaterial(0, Paint);
        ImmuneBase->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ImmuneBase->SetGenerateOverlapEvents(false);
        ImmuneBase->SetCanEverAffectNavigation(false);
        ImmuneBase->SetCastShadow(false);
        ImmuneBase->SetReceivesDecals(false);
        ImmuneBase->SetTranslucentSortPriority(1);
        LDHumanoidVisualDetail::KeepOutOfSceneLighting(*ImmuneBase);
        ImmuneBase->bIsEditorOnly = IsEditorOnly();
        ImmuneBase->SetUsingAbsoluteLocation(true);
        ImmuneBase->SetUsingAbsoluteRotation(true);
        ImmuneBase->SetUsingAbsoluteScale(true);
        ImmuneBase->SetHiddenInGame(true);
        ImmuneBase->SetupAttachment(Pivot);
        ImmuneBase->RegisterComponent();
    }
    if (auto* Paint = Cast<UMaterialInstanceDynamic>(ImmuneBase->GetMaterial(0)))
    {
        Paint->SetVectorParameterValue(LDHitVfx::GlowParameter, Look.BaseGlow);
        Paint->SetVectorParameterValue(LDHitVfx::InkParameter, Look.BaseInk);
        Paint->SetScalarParameterValue(LDHitVfx::FadeParameter, Look.BaseFade);
    }
    // Laid flat on the floor under the feet every frame, so it stays with the body like the card rings.
    ImmuneBase->SetWorldLocationAndRotation(Impacts->FloorUnder(Feet) + FVector(0, 0, 2.f), FRotator::ZeroRotator);
    ImmuneBase->SetWorldScale3D(FVector(Look.BaseSizeCm / 100.f, Look.BaseSizeCm / 100.f, 1.f));
    ImmuneBase->SetHiddenInGame(false);
}

void ULDHumanoidVisualComponent::LeaveFogSilhouette(const FVector& Velocity) const
{
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World && FApp::CanEverRender() ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts || !Mesh || !Art || !CanShowImpact()) { return; }
    Impacts->FogSilhouette(*Mesh, LDHitVfx::FogSilhouetteOf(Impacts->LocalEffectScale()), LDHitVfx::FogSilhouetteDrift(Velocity));
}

void ULDHumanoidVisualComponent::WearOutline(UMaterialInterface* Outline) const
{
    const auto Wear = [Outline](UMeshComponent* Part)
    {
        if (Part && Part->GetOverlayMaterial() != Outline) { Part->SetOverlayMaterial(Outline); }
    };
    Wear(Mesh.Get());
    Wear(StandIn.Get());
    for (UMeshComponent* Part : Worn) { Wear(Part); }
}

void ULDHumanoidVisualComponent::UpdateRelease(float EffectScale)
{
    // Once per cast, when its timeline reaches the release: the skill's own burst at the casting hand (an aura or a
    // dash at the chest).
    if (Action != LDBodyMotion::EAction::Cast || !Art || ReleasedOnset == ActionOnset || ShownAge() < ActionImpactSeconds) { return; }
    ReleasedOnset = ActionOnset;
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts || !CanShowImpact() || !LDCastLook::IsCast(ShownCast)) { return; }
    const LDHitVfx::FSkillLook Skill = LDHitVfx::CastLookOf(ShownCast);
    const bool bBody = Skill.Release == LDHitVfx::EBurst::Aura || Skill.Release == LDHitVfx::EBurst::Dash;
    const FVector At = bBody ? Pivot->GetComponentTransform().TransformPosition(FVector(0, 0, .45f * HeightCm - HalfHeight))
        : Mesh->GetSocketLocation(Art->HandBone);
    const FVector Facing = GetOwner() ? GetOwner()->GetActorForwardVector() : FVector::ForwardVector;
    const FVector Ahead = FVector(Facing.X, Facing.Y, 0.).GetSafeNormal();
    const float Late = FMath::Max(ShownAge() - ActionImpactSeconds, 0.f);
    const LDSliceVfx::FLook Look = Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, bOwnBody, bOwnBody);
    const ELDDemoElement Main = LDCastLook::MainElement(ShownCast.Elements);
    const float Reach = float(ShownCast.ReachCm);
    // Its hits take the main element's attachment: a water cast's splash, an electric cast's arc, any other a skill hit.
    const LDSliceVfx::EStrike Strike = Main == ELDDemoElement::Water ? LDSliceVfx::EStrike::Hose
        : Main == ELDDemoElement::Electric ? LDSliceVfx::EStrike::Zap : LDSliceVfx::EStrike::Skill;
    // The release layers its public look composes (LDSliceVfx::CastLayers): a self cast's burst at the feet, an electric
    // strike's spark (each hit it lands draws its arc from here or the previous body struck), the delivery's own release out
    // along the facing to its composed reach (a flight and a landing are their carriers, drawn from Combat's observed effects).
    const FVector Floor = Impacts->FloorUnder(Pivot->GetComponentTransform().TransformPosition(FVector(0, 0, -HalfHeight)));
    const FVector Chest = Pivot->GetComponentTransform().TransformPosition(FVector(0, 0, .55f * HeightCm - HalfHeight));
    // 二阶形态 (Phase 2E): the evolved skill's release layers grow and a gold ring opens at its feet.
    const bool bEvolved = LDCastLook::Marks(ShownCast, LDCastLook::Evolved);
    const float Grow = bEvolved ? LDHitVfx::EvolvedScale : 1.f;
    if (bEvolved && Late < .3f)
    {
        Impacts->Play(LDSliceVfx::ESystem::RingBand, *this, Floor, Floor, LDHitVfx::EvolvedGold, 90.f * Grow, .5f, Look, Late);
    }
    for (const LDSliceVfx::FCastLayer& Layer : LDSliceVfx::CastLayers(ShownCast, LDSliceVfx::ECastPhase::Release, bOwnBody))
    {
        if (Layer.bZapSpark) { Impacts->PlayZapRelease(At, Look, Late); continue; }
        if (Layer.bAlong && Ahead.IsNearlyZero()) { continue; }
        const FVector Start = Layer.Anchor == LDSliceVfx::ECastAnchor::Chest ? Chest : Layer.Anchor == LDSliceVfx::ECastAnchor::Hand ? At : Floor;
        if (Layer.BodyEvent != LDSliceVfx::EBodyEvent::Count)
        {
            Impacts->PlayBodyEvent(Layer.BodyEvent, Start, nullptr, this, Late);
            continue;
        }
        const FVector End = Layer.bAlong ? Start + Ahead * (Reach > 0.f ? Reach : 200.f) : Start;
        Impacts->Play(Layer.System, *this, Start, End, LDSliceVfx::CastInkOf(Layer.Ink, ShownCast, Look),
            (Layer.bSized ? Layer.Width * Look.Size : Layer.Width) * Grow, Layer.Seconds * Look.Seconds, Look, Late, false, LDImpactFx::EBudget::Release,
            Layer.bDecor);
    }
    if (LDCastLook::Has(ShownCast, LDCastLook::Heal) && Late < .2f)
    { Impacts->PlayPickup(Floor, Chest, Look.EffectScale < 1.f || !bOwnBody); }
    Impacts->NoteStrike(*this, Strike, At, Facing, bOwnBody, ShownCast);
}

void ULDHumanoidVisualComponent::UpdateSound()
{
    // Body sounds on the presented timeline (AUDIO_AND_FEEL §2), whatever the effect strength: a whoosh peaking on the
    // swing's release, a charge over a long enough cast windup cut at its release, and the skill's release. Only a body
    // the local player sees sounds, and an onset first seen well after its release stays silent (as its effects do).
    const bool bAudible = CanShowImpact() && Pivot;
    const float Age = ShownAge();
    const FVector At = Pivot ? Pivot->GetComponentLocation() : FVector::ZeroVector;
    if (Action == LDBodyMotion::EAction::Attack && SwingSoundOnset != ActionOnset
        && Age >= ActionImpactSeconds - LDAudioFeel::SwingPreRollSeconds(ActionImpactSeconds))
    {
        SwingSoundOnset = ActionOnset;
        if (bAudible && Age - ActionImpactSeconds < .2f) { LDAudioFeel::Swing(*this, bOwnBody, FMath::Clamp<uint8>(ComboStep, 1, 3), At); }
    }
    if (Action != LDBodyMotion::EAction::Cast)
    {
        // A cast cancelled before its release takes its charge with it.
        if (ChargeSound.IsValid()) { LDAudioFeel::CutCharge(ChargeSound.Get()); }
        ChargeSound = nullptr;
        return;
    }
    if (ChargeSoundOnset != ActionOnset)
    {
        ChargeSoundOnset = ActionOnset;
        if (ChargeSound.IsValid()) { LDAudioFeel::CutCharge(ChargeSound.Get()); }
        // Phase 2C / P3-C: another body's danger frame is muted only when its danger shape stays clear of the local body.
        const bool bFarMuted = !bOwnBody && !bCampBody && LDHumanoidVisualDetail::FarDangerMuted(*this, ShownCast, At);
        ChargeSound = bAudible && !bFarMuted && ActionImpactSeconds >= LDAudioFeel::ChargeMinSeconds && Age < ActionImpactSeconds - .05f
            ? LDAudioFeel::Charge(*this, bOwnBody, At) : nullptr;
        // The boss winding up any cast is told apart from the camp's ordinary casts.
        if (bAudible && bCampBody && bBossBody && Age < ActionImpactSeconds) { LDAudioFeel::WorldCue(*this, ELDAudioCue::BossTell, At); }
    }
    if (ReleaseSoundOnset != ActionOnset && Age >= ActionImpactSeconds)
    {
        ReleaseSoundOnset = ActionOnset;
        if (ChargeSound.IsValid()) { LDAudioFeel::CutCharge(ChargeSound.Get()); }
        ChargeSound = nullptr;
        if (bAudible && Age - ActionImpactSeconds < .2f) { LDAudioFeel::Release(*this, bOwnBody, ShownCast, At); }
    }
}

void ULDHumanoidVisualComponent::MechanicImpact(float StopSeconds, float Hard)
{
    if (FallAt >= 0 || !FMath::IsFinite(StopSeconds)) { return; }
    ImpactStopUntil = Clock + FMath::Clamp(StopSeconds, 0.f, .2f);
    ImpactJolt = FMath::Clamp(Hard, 0.f, 1.f);
    ImpactJoltAt = Clock;
    // Stopped by a wall or a body: it falls off the flight at once (the landing shows from there).
    LaunchLift *= .35f;
}

void ULDHumanoidVisualComponent::UpdateLaunch(const FVector& Velocity, float Delta, bool bFalling, float EffectScale)
{
    using namespace LDHumanoidVisualDetail;
    const float Speed = float(Velocity.Size2D());
    const bool bOn = !LDMechanicFeel::Legacy() && bKnockback && !bFalling && !bControlImmune && FApp::CanEverRender();
    // An impact's hold freezes the pushed pose (its hit clip stays where it was) for a beat.
    if (Clock < ImpactStopUntil && bKnockback) { KnockbackAt += FMath::Max(Delta, 0.f); }
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const FVector Feet = Pivot->GetComponentTransform().TransformPosition(FVector(0, 0, -HalfHeight));
    if (!bOn)
    {
        if (bAirborne && Impacts && CanShowImpact())
        {
            // Landing: a ring of dust and the body's thump, by how high it flew.
            Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Impacts->FloorUnder(Feet) + FVector(0, 0, 5), FMath::Clamp(LaunchPeak / 50.f, .45f, .95f));
            LDAudioFeel::BodyCue(*this, bOwnBody, ELDAudioCue::BodyFall, Feet);
        }
        bAirborne = false;
        bLaunchSeen = false;
        bLaunchDust = false;
        bSkidding = false;
        LaunchPeak = 0.f;
        LaunchLift = FMath::FInterpTo(LaunchLift, 0.f, Delta, 18.f);
        if (LaunchLift < .2f) { LaunchLift = 0.f; }
        Rest(KnockTrail);
        return;
    }
    // Up fast, down like a fall: a hard launch leaves the ground, a shove is a stagger step.
    const float Target = LDBodyMotion::LaunchLiftCm(Speed);
    LaunchLift = Target > LaunchLift ? FMath::FInterpTo(LaunchLift, Target, Delta, 28.f) : FMath::FInterpTo(LaunchLift, Target, Delta, 7.f);
    LaunchPeak = FMath::Max(LaunchPeak, LaunchLift);
    if (LaunchLift >= 18.f) { bAirborne = true; }
    if (!bLaunchSeen && Speed > 600.f)
    {
        bLaunchSeen = true;
        // The launch: a whoosh and a puff of dust where it leaves the ground and, for the own body, a kick of the camera
        // along the push.
        LDAudioFeel::BodyCue(*this, bOwnBody, ELDAudioCue::DashOther, Feet + FVector(0, 0, 90));
        if (Impacts && CanShowImpact())
        { Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Impacts->FloorUnder(Feet) + FVector(0, 0, 5), FMath::Clamp(Speed / 2400.f, .35f, .7f)); }
        if (bOwnBody)
        {
            if (ALDCharacter* Character = Cast<ALDCharacter>(GetOwner()))
            {
                const APlayerController* Viewer = GEngine ? GEngine->GetFirstLocalPlayerController(World) : nullptr;
                const ALDPlayerController* Local = Cast<ALDPlayerController>(Viewer);
                const bool bShake = !Local || !Local->Controls || Local->Controls->bCameraShake;
                if (bShake) { Character->MechanicKick(Velocity, LDMechanicFeel::LaunchKickCm(Speed) * (EffectScale < 1.f ? .45f : 1.f)); }
            }
        }
    }
    // Landing while the push still slides it: a clear ring of dust and the thump as it comes down, then a skid.
    if (bAirborne && LaunchLift < 4.f)
    {
        if (Impacts && CanShowImpact())
        {
            Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Impacts->FloorUnder(Feet) + FVector(0, 0, 5), FMath::Clamp(LaunchPeak / 50.f, .45f, .95f));
            LDAudioFeel::BodyCue(*this, bOwnBody, ELDAudioCue::BodyFall, Feet);
        }
        bAirborne = false;
        bSkidding = true;
    }
    // What a top-down camera reads of a flight: a line of dust puffs kicked up along its path (spaced wider in the air,
    // tighter in the skid after the landing), from the launch spot on.
    if (Impacts && CanShowImpact() && EffectScale > 0.f && Speed > 450.f && (bLaunchSeen || bSkidding))
    {
        const double Spacing = bSkidding ? 55. : 100.;
        if (!bLaunchDust || FVector::Dist2D(LaunchDustAt, Feet) >= Spacing)
        {
            Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Impacts->FloorUnder(Feet) + FVector(0, 0, 4), bSkidding ? .3f : .24f);
            LaunchDustAt = Feet;
            bLaunchDust = true;
        }
    }
    // The wake: streaks of kicked-up grit behind a body flying fast, along its way (darker than the paving, not a dash's).
    if (Impacts && CanShowImpact() && Speed > 800.f && EffectScale > 0.f)
    {
        const FVector Floor = Impacts->FloorUnder(Feet) + FVector(0, 0, 10.f + LaunchLift);
        KnockTrail = Impacts->ShowLoop(*Pivot, KnockTrail, LDSliceVfx::ESystem::DashWake, Floor, Floor + Velocity.GetSafeNormal2D() * 100.,
            FLinearColor(.42f, .38f, .34f), 40.f, 1.4f * FMath::Clamp(EffectScale, .45f, 1.f), 1.e4f, bOwnBody);
    }
    else { Rest(KnockTrail); }
}

void ULDHumanoidVisualComponent::UpdateDash(const FVector& Velocity, bool bFalling, float EffectScale)
{
    const bool bNow = FApp::CanEverRender() && CanShowImpact() && Art && EffectScale > 0.f
        && LDHitVfx::IsDashing(float(Velocity.Size2D()), bKnockback, bFalling);
    if (!bNow)
    {
        LDHumanoidVisualDetail::Rest(DashTrail);
        bDashing = false;
        return;
    }
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts) { return; }
    const FLinearColor Tint = LDHitVfx::CastLookOf(ShownCast).Tint;
    // The wake: dust off the floor and air streaks behind the body, along the way it runs.
    const FVector Floor = Impacts->FloorUnder(Pivot->GetComponentTransform().TransformPosition(FVector(0, 0, -HalfHeight))) + FVector(0, 0, 10.f);
    DashTrail = Impacts->ShowLoop(*Pivot, DashTrail, LDSliceVfx::ESystem::DashWake, Floor, Floor + Velocity.GetSafeNormal2D() * 100., FLinearColor::White, 30.f,
        2.2f * (bOwnBody ? 1.f : .8f) * FMath::Clamp(EffectScale, .45f, 1.f), 1.e4f, bOwnBody);
    // Afterimages: a posed translucent copy of the body every interval while the dash lasts.
    const LDHitVfx::FGhosts Ghosts = LDHitVfx::GhostsOf(Tint, EffectScale);
    if (Ghosts.bShow && (!bDashing || Clock - LastGhostAt >= Ghosts.IntervalSeconds))
    {
        LastGhostAt = Clock;
        Impacts->Ghost(*Mesh, Ghosts, *this);
    }
    if (!bDashing)
    {
        bDashing = true;
        DashLaunchAt = Clock;
        DashLaunchPlatform = FPlatformTime::Seconds();
        DashEchoes = 0;
        bDashSparked = false;
        bDashRung = false;
        // Another body's dash sounds at its launch; the own dash sounds from its receipt (SelfDash).
        if (!bOwnBody) { LDAudioFeel::BodyCue(*this, false, ELDAudioCue::DashOther, Floor); }
        // The launch kicks a low ring of dust off the floor where the body stood.
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Floor - FVector(0, 0, 6.f), .35f);
    }
    // S2: two launch echoes in the seat or element colour, only while the body is on screen (no fluid cost).
    const float LaunchAge = float(Clock - DashLaunchAt);
    if (const int32 Due = LDBodyMotion::DashEchoesDue(LaunchAge, DashEchoes); Due > 0)
    {
        DashEchoes += Due;
        if (Mesh->WasRecentlyRendered(.1f))
        {
            LDHitVfx::FGhosts Echo = Ghosts;
            Echo.bShow = true;
            Echo.Seconds = LDBodyMotion::DashEchoFadeSeconds;
            Echo.Glow = (AppliedIdentity.A > 0.f ? AppliedIdentity : Tint) * 1.2f * FMath::Clamp(EffectScale, .45f, 1.f);
            Impacts->Ghost(*Mesh, Echo, *this);
        }
    }
    // S2: a D that cut the own windup short bursts a white wind ring off the floor besides the cast snap overhead (the
    // cancel is read off the own combat view, which may arrive a frame either side of the launch).
    if (bOwnBody && !bDashRung && LaunchAge < .35f)
    {
        const ALDPlayerController* Local = GEngine ? Cast<ALDPlayerController>(GEngine->GetFirstLocalPlayerController(World)) : nullptr;
        const ULDHUD* Hud = Local ? Local->HUDUI.Get() : nullptr;
        if (Hud && Hud->OwnWindup().At >= 0. && FPlatformTime::Seconds() - Hud->OwnWindup().At < .35)
        {
            bDashRung = true;
            const LDHitVfx::FBurst Wind = LDHitVfx::BurstOf(LDHitVfx::EBurst::Gust, FLinearColor::White, EffectScale);
            if (!Wind.IsEmpty()) { Impacts->Kit(Floor, Wind, this); }
        }
    }
    // S2: the own dash slipping through another body bursts gold sparks once (the lock it broke).
    if (bOwnBody && !bDashSparked && LaunchAge < .5f)
    {
        const FVector Here = GetComponentLocation();
        for (TActorIterator<APawn> It(World); It; ++It)
        {
            const APawn* Other = *It;
            if (!Other || Other == GetOwner() || Other->IsHidden()) { continue; }
            if (FVector::DistSquared2D(Other->GetActorLocation(), Here) < FMath::Square(45.f)
                && FMath::Abs(Other->GetActorLocation().Z - Here.Z) < HalfHeight)
            {
                bDashSparked = true;
                const LDHitVfx::FBurst Sparks = LDHitVfx::ImmuneSparksOf(EffectScale);
                if (!Sparks.IsEmpty()) { Impacts->Kit(Here, Sparks, this); }
                break;
            }
        }
    }
}

void ULDHumanoidVisualComponent::WearParts(const FLinearColor& Identity, const FString& What)
{
    for (UMeshComponent* Part : Worn)
    {
        if (Part) { Part->DestroyComponent(); }
    }
    Worn.Reset();
    // The mesh is back in its catalog pose with none of the brawl outfit on.
    Dressed = nullptr;
    DressedFrom = INDEX_NONE;
    Build = FVector::OneVector;
    if (!Art) { return; }
    UObject* Outer = GetOwner() ? static_cast<UObject*>(GetOwner()) : static_cast<UObject*>(this);
    for (const FLDArtAttachment& Spec : Art->Attachments)
    {
        const FName Name = MakeUniqueObjectName(Outer, UMeshComponent::StaticClass(), FName(*(TEXT("Worn_") + Spec.Id)));
        UMeshComponent* Part = nullptr;
        if (Spec.StaticMesh)
        {
            auto* Rigid = NewObject<UStaticMeshComponent>(Outer, Name, RF_Transient);
            Rigid->SetStaticMesh(Spec.StaticMesh);
            Rigid->SetupAttachment(Mesh, Spec.Socket);
            Part = Rigid;
        }
        else
        {
            // A garment on the body skeleton: it takes the body's pose and simulates its own cloth on top.
            auto* Garment = NewObject<USkeletalMeshComponent>(Outer, Name, RF_Transient);
            Garment->SetSkeletalMeshAsset(Spec.SkinnedMesh);
            Garment->SetupAttachment(Mesh);
            Garment->SetLeaderPoseComponent(Mesh);
            Garment->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
            // 厨子披风: a body that moves or turns this much in a frame restarts its cloth from the pose instead of dragging it.
            Garment->SetTeleportDistanceThreshold(ClothJumpCm);
            Garment->SetTeleportRotationThreshold(75.f);
            Garment->bResetAfterTeleport = true;
            Part = Garment;
        }
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCanEverAffectNavigation(false);
        Part->bIsEditorOnly = IsEditorOnly();
        Part->SetReceivesDecals(false);
        // A part worn later follows the body's own visibility, which its owner sets once per change for the whole tree.
        Part->SetVisibility(GetVisibleFlag());
        if (IsRegistered()) { Part->RegisterComponent(); }
        for (int32 Index = 0; Index < Part->GetNumMaterials(); ++Index)
        {
            UMaterialInstanceDynamic* Paint = Part->CreateDynamicMaterialInstance(Index);
            if (!ensureMsgf(Paint, TEXT("%s: art part %s.%s has no material %d; rerun the art import"), *What, *Art->Id, *Spec.Id, Index)) { continue; }
            Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, FLinearColor::Black);
            Paints.Add(Paint);
        }
        for (const FName Slot : Spec.TintSlots)
        {
            const int32 Index = Part->GetMaterialIndex(Slot);
            auto* Paint = Index == INDEX_NONE ? nullptr : Cast<UMaterialInstanceDynamic>(Part->GetMaterial(Index));
            if (ensureMsgf(Paint, TEXT("%s: art part %s.%s has no tint slot %s; rerun the art import"), *What, *Art->Id, *Spec.Id, *Slot.ToString()))
            {
                Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter, Identity);
            }
        }
        Worn.Add(Part);
    }
}

FLinearColor ULDHumanoidVisualComponent::ContenderTint(uint8 Slot)
{
    static const FLinearColor Palette[] =
    {
        {.05f,.2f,.75f}, {.85f,.35f,.02f}, {.1f,.55f,.12f}, {.45f,.12f,.65f}, {.85f,.75f,.05f}, {.05f,.6f,.65f},
        {.9f,.15f,.5f}, {.8f,.8f,.82f}
    };
    static_assert(UE_ARRAY_COUNT(Palette) == LDArt::SeatCount, "One tint per roster seat.");
    // Validation keeps observed slots inside the eight-seat roster; an out-of-range key draws a neutral grey.
    return Slot < UE_ARRAY_COUNT(Palette) ? Palette[Slot] : FLinearColor(.3f,.3f,.3f);
}

FLinearColor ULDHumanoidVisualComponent::MonsterTint(uint8 CreatureId)
{
    switch (static_cast<ELDDemoMonsterId>(CreatureId))
    {
    case ELDDemoMonsterId::MonsterScavenger: return FLinearColor(.06f,.07f,.14f);
    case ELDDemoMonsterId::MonsterGuardian: return FLinearColor(.42f,.03f,.05f);
    // D26 画饼老板: a dark gold that reads apart from both camp tiers.
    case ELDDemoMonsterId::MonsterDean: return FLinearColor(.55f,.38f,.04f);
    // #97 Elite 雾港地头蛇: a deep violet, apart from the navy Low and the red High ink.
    case ELDDemoMonsterId::MonsterAdvisor: return FLinearColor(.22f,.04f,.38f);
    case ELDDemoMonsterId::MonsterPromoter:return FLinearColor(.04f,.30f,.14f);
    case ELDDemoMonsterId::MonsterCourier:return FLinearColor(.55f,.40f,.02f);
    case ELDDemoMonsterId::MonsterAgent:return FLinearColor(.10f,.30f,.45f);
    case ELDDemoMonsterId::MonsterGuard:return FLinearColor(.12f,.14f,.18f);
    case ELDDemoMonsterId::MonsterAuditor:return FLinearColor(.04f,.38f,.34f);
    case ELDDemoMonsterId::MonsterClient:return FLinearColor(.45f,.10f,.28f);
    case ELDDemoMonsterId::MonsterDirector:return FLinearColor(.60f,.27f,.02f);
    case ELDDemoMonsterId::MonsterFinalClient:return FLinearColor(.50f,.04f,.08f);
    case ELDDemoMonsterId::MonsterProperty:return FLinearColor(.30f,.34f,.04f);
    case ELDDemoMonsterId::MonsterRider:return FLinearColor(.30f,.12f,.02f);
    case ELDDemoMonsterId::MonsterDebtRunner:return FLinearColor(.06f,.22f,.30f);
    case ELDDemoMonsterId::MonsterTout:return FLinearColor(.28f,.06f,.20f);
    case ELDDemoMonsterId::MonsterCook:return FLinearColor(.10f,.34f,.06f);
    case ELDDemoMonsterId::MonsterDumper:return FLinearColor(.34f,.20f,.08f);
    case ELDDemoMonsterId::MonsterFumigator:return FLinearColor(.08f,.10f,.32f);
    default: return FLinearColor(.3f,.3f,.3f);
    }
}

void ULDHumanoidVisualComponent::MonsterVariant(uint8 CreatureId, uint8 InLookVariant, FLinearColor& Dye, FVector& BodyScale)
{
    // Alpha 0: the head-dye slots keep their source texture.
    Dye = FLinearColor(1.f, 1.f, 1.f, 0.f);
    BodyScale = FVector::OneVector;
    if (InLookVariant == 0 || static_cast<ELDDemoMonsterId>(CreatureId) == ELDDemoMonsterId::MonsterDean) { return; }
    // Head dyes (bandana, cap and face scarf, dyed hair): the head is what a top-down camera sees first. The last entry
    // keeps the source colours.
    static const FLinearColor Dyes[] =
    {
        {.85f, .05f, .05f, 1.f}, {.95f, .70f, .05f, 1.f}, {1.f, 1.f, 1.f, 1.f}, {.25f, .90f, .10f, 1.f},
        {.10f, .35f, 1.f, 1.f}, {1.f, .15f, .55f, 1.f}, {1.f, .40f, .02f, 1.f}, {.50f, .12f, .90f, 1.f},
        {1.f, 1.f, 1.f, 0.f},
    };
    const uint32 Seed = HashCombineFast(uint32(InLookVariant) * 2654435761u, uint32(CreatureId));
    Dye = Dyes[Seed % UE_ARRAY_COUNT(Dyes)];
    const float Height = float((Seed >> 16) % 101u) / 100.f;
    BodyScale = FVector(1.f, 1.f, .975f + .05f * Height);
}

float ULDHumanoidVisualComponent::TierBodyScale(uint8 Tier)
{
    switch (static_cast<ELDDemoCampTier>(Tier))
    {
    case ELDDemoCampTier::Low: return .90f;
    case ELDDemoCampTier::Mid: return 1.f;
    case ELDDemoCampTier::High: return 1.10f;
    case ELDDemoCampTier::Upper: return 1.20f;
    case ELDDemoCampTier::Elite: return 1.35f;
    case ELDDemoCampTier::Ancient: return 1.50f;
    default: return 1.f;
    }
}

void ULDHumanoidVisualComponent::ApplyPalette(uint8 Slot)
{
    GrowPct = 0;
    LookSlot = Slot;
    LookCreature = 0;
    bBossBody = false;
    const FLDArtResolved* Catalog = ULDArtSubsystem::Get(this);
    ApplyLook(Catalog ? Catalog->ForSeat(Slot) : nullptr, ContenderTint(Slot), FString::Printf(TEXT("Seat %u"), uint32(Slot)));
}

void ULDHumanoidVisualComponent::SetGrowPct(uint8 Pct)
{
    if (Pct == GrowPct || !Art || !Mesh || LookSlot == MAX_uint8) { GrowPct = Pct; return; }
    GrowPct = Pct;
    const float Scale = 1.f + float(Pct) / 100.f;
    FTransform Grown = Art->MeshTransform;
    Grown.SetScale3D(Grown.GetScale3D() * Scale);
    FVector Loc = Grown.GetLocation();
    Loc.Z = -HalfHeight + (Loc.Z + HalfHeight) * Scale;
    Grown.SetLocation(Loc);
    Mesh->SetRelativeTransform(Grown);
    HeightCm = Art->HeightCm * Scale;
    ApplyBuild();
}

void ULDHumanoidVisualComponent::ApplyBuild()
{
    if (!Mesh || Build.Equals(FVector::OneVector)) { return; }
    // The mesh stands on its own origin at the feet: a taller build grows up from the floor.
    FVector At = Mesh->GetRelativeLocation();
    At.Z = -HalfHeight + (At.Z + HalfHeight) * Build.Z;
    Mesh->SetRelativeLocation(At);
    Mesh->SetRelativeScale3D(Mesh->GetRelativeScale3D() * Build);
    HeightCm *= float(Build.Z);
}

void ULDHumanoidVisualComponent::DressBrawl(const LDBrawlLooks::FLook* Look)
{
    if (Look == Dressed || !Art || !Mesh || !Mesh->GetSkeletalMeshAsset()) { return; }
    if (DressedFrom != INDEX_NONE)
    {
        for (int32 Index = Worn.Num() - 1; Index >= DressedFrom; --Index)
        {
            if (UMeshComponent* Part = Worn[Index]) { Paints.Remove(Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0))); Part->DestroyComponent(); }
            Worn.RemoveAt(Index);
        }
        DressedFrom = INDEX_NONE;
    }
    // Back to the catalog's pose at the growth it has, then the new build over it.
    Build = FVector::OneVector;
    Mesh->SetRelativeTransform(Art->MeshTransform);
    HeightCm = Art->HeightCm;
    const uint8 Grown = GrowPct;
    GrowPct = 0;
    SetGrowPct(Grown);
    Dressed = Look;
    if (!Look) { return; }
    Build = FVector(Look->Breadth, Look->Breadth, Look->Height);
    ApplyBuild();
    static const TCHAR* const ShapePaths[] = {TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Sphere.Sphere"),
        TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), TEXT("/Engine/BasicShapes/Cone.Cone")};
    auto* Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Art/Materials/M_ArtSurface.M_ArtSurface"));
    if (!ensureMsgf(Surface, TEXT("The art surface is missing; rerun the art import"))) { return; }
    const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
    UObject* Outer = GetOwner() ? static_cast<UObject*>(GetOwner()) : static_cast<UObject*>(this);
    DressedFrom = Worn.Num();
    for (const LDBrawlLooks::FPiece& Piece : Look->Pieces)
    {
        const int32 Bone = Skeleton.FindBoneIndex(Piece.Bone);
        auto* Shape = LoadObject<UStaticMesh>(nullptr, ShapePaths[int32(Piece.Shape)]);
        if (!ensureMsgf(Bone != INDEX_NONE && Shape, TEXT("Brawl look %s: no bone %s"), *Look->Family, *Piece.Bone.ToString())) { continue; }
        // Placed in body space at the reference pose, then carried by the bone.
        const FTransform Rest = FAnimationRuntime::GetComponentSpaceTransform(Skeleton, Skeleton.GetRefBonePose(), Bone) * Art->MeshTransform;
        const double Unit = Piece.Bone == TEXT("head") ? (double(Art->HeightCm) - HalfHeight - Rest.GetLocation().Z) / LDBrawlLooks::HeadCm : 1.;
        const FTransform Placed(Piece.Turn, Rest.GetLocation() + Piece.At * Unit, Piece.SizeCm * Unit / 100.);
        auto* Part = NewObject<UStaticMeshComponent>(Outer, MakeUniqueObjectName(Outer, UStaticMeshComponent::StaticClass(), TEXT("BrawlWorn")), RF_Transient);
        Part->SetStaticMesh(Shape);
        Part->SetupAttachment(Mesh, Piece.Bone);
        Part->SetRelativeTransform(Placed.GetRelativeTransform(Rest));
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCanEverAffectNavigation(false);
        Part->SetReceivesDecals(false);
        Part->SetVisibility(GetVisibleFlag());
        Part->SetHiddenInGame(Mesh->bHiddenInGame);
        if (IsRegistered()) { Part->RegisterComponent(); }
        UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Surface, this);
        Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter, Piece.bSeat ? AppliedIdentity : Piece.Ink);
        Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, FLinearColor::Black);
        Paint->SetScalarParameterValue(TEXT("Roughness"), .55f);
        Part->SetMaterial(0, Paint);
        Paints.Add(Paint);
        Worn.Add(Part);
    }
}

void ULDHumanoidVisualComponent::ApplyMonsterLook(uint8 CreatureId, uint8 InLookVariant)
{
    LookSlot = MAX_uint8;
    LookCreature = CreatureId;
    LookVariant = InLookVariant;
    bBossBody = false;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FString Error;
    float TierScale = 1.f;
    if (LDDemoEntry::LoadRuntimeContent(Content, Error) && Content)
    {
        const FLDDemoMonsterDefinition* Monster = Content->Get().Monsters.FindByPredicate(
            [CreatureId](const FLDDemoMonsterDefinition& Row) { return Row.NativeId == CreatureId; });
        bBossBody = Monster && Monster->Tier == ELDDemoCampTier::Boss;
        if (Monster && !bBossBody) { TierScale = TierBodyScale(uint8(Monster->Tier)); }
    }
    const FLDArtResolved* Catalog = ULDArtSubsystem::Get(this);
    // The Boss body keeps its multiplied clothing tint; every street body's tint slots take the variant's head dye.
    FLinearColor Dye;
    FVector BodyScale;
    MonsterVariant(CreatureId, bBossBody ? 0 : InLookVariant, Dye, BodyScale);
    // The tier reads by size.
    BodyScale *= TierScale;
    ApplyLook(Catalog ? Catalog->ForMonster(CreatureId) : nullptr, bBossBody || static_cast<ELDDemoMonsterId>(CreatureId) == ELDDemoMonsterId::MonsterDean
        ? MonsterTint(CreatureId) : Dye, FString::Printf(TEXT("Camp tier %u"), uint32(CreatureId)));
    if (Art && !BodyScale.Equals(FVector::OneVector))
    {
        // Display only, about the feet: the capsule and every gameplay size stay as they are.
        FTransform Varied = Art->MeshTransform;
        Varied.SetScale3D(Varied.GetScale3D() * BodyScale);
        FVector Loc = Varied.GetLocation();
        Loc.Z = -HalfHeight + (Loc.Z + HalfHeight) * BodyScale.Z;
        Varied.SetLocation(Loc);
        Mesh->SetRelativeTransform(Varied);
        HeightCm = Art->HeightCm * BodyScale.Z;
        // The run clip's stride scales with the horizontal build, so playback and footsteps follow it.
        StrideScale = BodyScale.X;
    }
}

bool ULDHumanoidVisualComponent::HoldPose(UAnimSequence* Still, float TimeSeconds, bool bHideBall)
{
    auto* Animation=Mesh?Cast<ULDBasketballAnimInstance>(Mesh->GetAnimInstance()):nullptr;
    if (!Animation) { return false; }
    Animation->HoldPose(Still,FMath::Max(0.f,TimeSeconds),bHideBall);
    return true;
}

void ULDHumanoidVisualComponent::CopyLook(const ULDHumanoidVisualComponent& Source)
{
    if (Source.LookCreature != 0) { ApplyMonsterLook(Source.LookCreature, Source.LookVariant); }
    else if (Source.LookSlot != MAX_uint8) { ApplyPalette(Source.LookSlot); }
}

#if WITH_EDITOR
void ULDHumanoidVisualComponent::ApplyEditorPreview(const FLDArtCharacter& Look, const FLinearColor& Identity)
{
    ApplyLook(&Look, Identity, TEXT("Layout preview"));
    for (UStaticMeshComponent* Part : Parts) { Part->SetVisibility(false); Part->bIsEditorOnly = true; }
    Pivot->bIsEditorOnly = true;
    Mesh->bIsEditorOnly = true;
    Mesh->SetVisibility(true);
    Mesh->SetHiddenInGame(true);
    if (const auto* Idle = Look.Find(ELDArtAnim::Idle))
    {
        Mesh->PlayAnimation(Idle->Sequence, true);
        Mesh->SetPosition(0.f);
        Mesh->TickAnimation(0.f, false);
        Mesh->RefreshBoneTransforms();
    }
    for (UMeshComponent* Part : Worn)
    {
        Part->bIsEditorOnly = true;
        Part->SetVisibility(true);
        Part->SetHiddenInGame(true);
    }
}
#endif

void ULDHumanoidVisualComponent::ApplyLook(const FLDArtCharacter* Look, const FLinearColor& Identity, const FString& What)
{
    using namespace LDHumanoidVisualDetail;
    // Playtest 0.17.0: nothing changed (the same catalog body in the same tint, its mesh and basketball graph still bound):
    // the look stands without rebinding the graph; only the base layout a variant or growth scaled is restored.
    if (Look && Look->Mesh && Look == Art && Identity.Equals(AppliedIdentity, 0.f) && Mesh->GetSkeletalMeshAsset() == Look->Mesh
        && !Paints.IsEmpty() && (!Look->BasketballMotion || Cast<ULDBasketballAnimInstance>(Mesh->GetAnimInstance())))
    {
        Mesh->SetRelativeTransform(Art->MeshTransform);
        HeightCm = Art->HeightCm;
        ApplyBuild();
        StrideScale = 1.f;
        Mesh->Activate();
        Mesh->SetHiddenInGame(false);
        Layout();
        return;
    }
    Art = Look && Look->Mesh ? Look : nullptr;
    Paints.Reset();
    Mesh->EmptyOverrideMaterials();
    Clip = ELDArtAnim::Count;
    bFlashing = false;
    PickingFrame = MAX_uint64;
    PickingModel.Reset();
    PickingPose = {};
    Basketball->SetHiddenInGame(true);
    Basketball->SetStaticMesh(nullptr);
    if (!Art)
    {
        ClearImpacts();
        // The art subsystem has logged why its catalog is unavailable; this body draws nothing rather than a stand-in.
        UE_LOG(LogLDContent, Error, TEXT("LD_BODY_ART_UNAVAILABLE %s has no body in the Demo art catalog; nothing is drawn."), *What);
        WearParts(Identity, What);
        Mesh->SetSkeletalMeshAsset(nullptr);
        Mesh->SetHiddenInGame(true);
        for (UStaticMeshComponent* Part : Parts) { Part->SetHiddenInGame(true); }
        return;
    }
    HalfHeight = GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    HeightCm = Art->HeightCm;
    StrideScale = 1.f;
    Mesh->SetSkeletalMeshAsset(Art->Mesh);
    Mesh->SetRelativeTransform(Art->MeshTransform);
    Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    if (Art->BasketballMotion)
    {
        Basketball->SetStaticMesh(Art->BasketballMotion->BallMesh);
        Basketball->SetMaterial(0,Art->BasketballMotion->BallMaterial);
        // The basic sphere's bounding box, unlike SphereRadius, is its physical radius.
        const float Radius=Art->BasketballMotion->BallMesh->GetBoundingBox().GetExtent().GetMax();
        Basketball->SetWorldScale3D(FVector(Art->BasketballMotion->BallRadiusCm/FMath::Max(Radius,1.f)));
        Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
        Mesh->SetAnimInstanceClass(ULDBasketballAnimInstance::StaticClass());
        auto* Animation=Cast<ULDBasketballAnimInstance>(Mesh->GetAnimInstance());
        if (ensureMsgf(Animation,TEXT("The declared basketball body needs its runtime animation graph.")))
        {
            Animation->Bind(Art->BasketballMotion,Basketball,
                Art->MeshTransform.GetRotation().UnrotateVector(FVector::ForwardVector));
            // One line per body and owner class per frame: several units appearing in one frame bind their own proxies,
            // which says nothing new after the first.
            static uint64 LoggedFrame = MAX_uint64;
            static FString LoggedKey;
            const FString Key = Art->Id + TEXT("|") + GetOwner()->GetClass()->GetName();
            if (LoggedFrame != GFrameCounter || LoggedKey != Key)
            {
                LoggedFrame = GFrameCounter;
                LoggedKey = Key;
                UE_LOG(LogLDContent,Display,TEXT("LD_BASKETBALL_PRESENTATION body=%s owner_class=%s graph=%s source=%s"),
                    *Art->Id,*GetOwner()->GetClass()->GetName(),*Animation->GetClass()->GetPathName(),*Art->BasketballMotion->SourceSha256);
            }
        }
    }
    // Every slot takes the hit flash; only the catalog's tint slots take the identity colour.
    for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
    {
        UMaterialInstanceDynamic* Paint = Mesh->CreateDynamicMaterialInstance(Index);
        if (!ensureMsgf(Paint, TEXT("%s: art body %s has no material %d; rerun the art import"), *What, *Art->Id, Index)) { continue; }
        Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, FLinearColor::Black);
        Paints.Add(Paint);
    }
    for (const FName Slot : Art->TintSlots)
    {
        const int32 Index = Mesh->GetMaterialIndex(Slot);
        auto* Paint = Index == INDEX_NONE ? nullptr : Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Index));
        if (ensureMsgf(Paint, TEXT("%s: art body %s has no tint slot %s; rerun the art import"), *What, *Art->Id, *Slot.ToString()))
        {
            Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter, Identity);
        }
    }
    WearParts(Identity, What);
    AppliedIdentity = Identity;
    Mesh->Activate();
    Mesh->SetHiddenInGame(false);
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
    if (!ensureMsgf(Material, TEXT("Character material missing; rerun asset bootstrap"))) { return; }
    // Marker colours are fixed and identical on every body, so their instances are shared.
    for (int32 Index = 0; Index < Parts.Num(); ++Index)
    {
        UMaterialInstanceDynamic* Instance = ULDArtSubsystem::SharedTint(this, Material, ColourOf(Index));
        Parts[Index]->SetMaterial(0, Instance);
    }
    Layout();
}

int32 ULDHumanoidVisualComponent::PosePicking(const FVector& Start, const FVector& End) const
{
    if (!Art || !IsVisible() || (GetOwner() && GetOwner()->IsHidden()) || Mesh->bHiddenInGame || FallAt >= 0 || !Mesh->GetSkeletalMeshAsset()
        || Start.ContainsNaN() || End.ContainsNaN()) { return INDEX_NONE; }
    const FBox BroadBounds = Mesh->Bounds.GetBox().ExpandBy(HeightCm);
    if (!FMath::LineBoxIntersection(BroadBounds, Start, End, End - Start)) { return INDEX_NONE; }
    const FSkeletalMeshRenderData* RenderData = Mesh->GetSkeletalMeshRenderData();
    const int32 LODIndex = Mesh->GetPredictedLODLevel();
    if (!RenderData || !RenderData->LODRenderData.IsValidIndex(LODIndex)) { return INDEX_NONE; }
    const FSkeletalMeshLODRenderData& LOD = RenderData->LODRenderData[LODIndex];
    FSkinWeightVertexBuffer* Weights = Mesh->GetSkinWeightBuffer(LODIndex);
    const FSkeletalMeshLODInfo* LODInfo=Mesh->GetSkeletalMeshAsset()->GetLODInfo(LODIndex);
    if (!ensureMsgf(Weights && LODInfo && LODInfo->bAllowCPUAccess,
        TEXT("Presented model picking needs CPU mesh data; rerun ImportDemoArt.ps1 -Mode Import."))) { return INDEX_NONE; }
    if (PickingFrame != GFrameCounter)
    {
        PickingFrame = MAX_uint64;
        PickingModel = LDModelPicking::SharedSkinnedModel(*Mesh->GetSkeletalMeshAsset(), LODIndex, LOD, *Weights);
        if (!ensureMsgf(PickingModel, TEXT("Presented model picking needs CPU mesh data; rerun ImportDemoArt.ps1 -Mode Import.")))
        {
            return INDEX_NONE;
        }
        // Unlike GetCPUSkinnedVertices this never flushes the render thread or changes the skinning mode; only the
        // leaves a ray reaches are skinned.
        Mesh->CacheRefToLocalMatrices(PickingPose.RefToLocal);
        if (!ensureMsgf(LDModelPicking::PoseBounds(*PickingModel, PickingPose),
            TEXT("%s has fewer bone matrices than its picking model needs."), *Mesh->GetSkeletalMeshAsset()->GetName())) { return INDEX_NONE; }
        PickingFrame = GFrameCounter;
    }
    return LODIndex;
}

bool ULDHumanoidVisualComponent::TracePresentedModel(const FVector& Start, const FVector& End, double& OutFraction) const
{
    OutFraction = 1.;
    const int32 LODIndex = PosePicking(Start, End);
    if (LODIndex == INDEX_NONE) { return false; }
    const FTransform& Transform = Mesh->GetComponentTransform();
    return LDModelPicking::TraceSkinned(*PickingModel, PickingPose, Transform.InverseTransformPosition(Start),
        Transform.InverseTransformPosition(End), [this, LODIndex](int32 Material) { return Mesh->IsMaterialSectionShown(Material, LODIndex); },
        OutFraction);
}

bool ULDHumanoidVisualComponent::BlocksPresentedModel(const FVector& Start, const FVector& End) const
{
    const int32 LODIndex = PosePicking(Start, End);
    if (LODIndex == INDEX_NONE) { return false; }
    const FTransform& Transform = Mesh->GetComponentTransform();
    return LDModelPicking::BlockedSkinned(*PickingModel, PickingPose, Transform.InverseTransformPosition(Start),
        Transform.InverseTransformPosition(End), [this, LODIndex](int32 Material) { return Mesh->IsMaterialSectionShown(Material, LODIndex); });
}

bool ULDHumanoidVisualComponent::ReadGroundIndicatorOccluder(FBox& OutBounds) const
{
    if (!CanShowImpact() || !Mesh->GetSkeletalMeshAsset()) { return false; }
    OutBounds = Mesh->Bounds.GetBox().ExpandBy(2.);
    return OutBounds.IsValid != 0;
}

bool ULDHumanoidVisualComponent::PresentedPickVolume(FVector& OutFoot, FVector& OutTop, double& OutRadiusCm) const
{
    // The root ring's engine cylinder is 100 cm across at scale 1.05: the footprint shown under a body.
    constexpr double FootprintRadiusCm = 52.5;
    if (!Art || !IsVisible() || (GetOwner() && GetOwner()->IsHidden()) || Mesh->bHiddenInGame || FallAt >= 0
        || !Mesh->GetSkeletalMeshAsset() || HeightCm <= 0) { return false; }
    const FTransform& Transform = GetComponentTransform();
    OutFoot = Transform.TransformPosition(FVector(0, 0, -HalfHeight));
    OutTop = Transform.TransformPosition(FVector(0, 0, HeightCm - HalfHeight));
    OutRadiusCm = FootprintRadiusCm * Transform.GetMaximumAxisScale();
    return !OutFoot.ContainsNaN() && !OutTop.ContainsNaN();
}

void ULDHumanoidVisualComponent::Layout()
{
    using namespace LDHumanoidVisualDetail;
    // No part rests at a fixed place on the body: the release spark is placed at the hand when it shows.
}

void ULDHumanoidVisualComponent::SetCue(uint8 Value, float ActionAgeSeconds, float ImpactDelaySeconds, bool bInKnockback,
    bool bAdoptOnset)
{
    using LDBodyMotion::EAction;
    const uint8 Code = Value & ActionMask;
    const EAction Next = Code == 1 ? EAction::Attack : Code == 2 ? EAction::Cast : EAction::None;
    const bool bAgeKnown = ActionAgeSeconds >= 0.f && FMath::IsFinite(ActionAgeSeconds);
    const double Onset = bAgeKnown ? Clock - ActionAgeSeconds : Clock;
    if ((bAdoptOnset && bAgeKnown && Next != EAction::None) || LDBodyMotion::IsNewInstance(Action, ActionOnset, Next, Onset, bAgeKnown))
    { ActionOnset = Onset; }
    ActionImpactSeconds = FMath::IsFinite(ImpactDelaySeconds) && ImpactDelaySeconds >= 0.f
        ? ImpactDelaySeconds : LDBodyMotion::StrikeAt;
    Action = Next;
    if (Next != EAction::None) { RetractAt = -1; }
    bInKnockback = bInKnockback || Clock < DevKnockbackUntil;
    if (bInKnockback && !bKnockback) { KnockbackAt = Clock; }
    bKnockback = bInKnockback;
    if (!bCueSeen)
    {
        bCueSeen = true;
        if (Value & Protected) { PlayAppear(); }
    }
    Cue = Value;
}

void ULDHumanoidVisualComponent::PlayAppear()
{
    AppearAt = Clock;
}

void ULDHumanoidVisualComponent::QueueImpact(double Onset, ELDObservedHitLook InHitLook, uint8 InHitFlags)
{
    if (PendingImpacts.Num() >= LDImpactFx::MaxBursts) { PendingImpacts.RemoveAt(0); }
    PendingImpacts.Add({Onset, InHitLook, InHitFlags});
}

bool ULDHumanoidVisualComponent::SetHitReaction(float AgeSeconds, ELDObservedHitLook InHitLook, uint8 InHitFlags,
    const FGuid& HitId, int64 HitAtMs)
{
    if (!FMath::IsFinite(AgeSeconds) || AgeSeconds<0.f || AgeSeconds>=.3f || FallAt>=0) { return false; }
    const double Onset=Clock-AgeSeconds;
    if (HitId.IsValid())
    {
        if (SeenHitIds.Contains(HitId)) { return false; }
        SeenHitIds.Add(HitId);
        if (SeenHitIds.Num() > 128) { SeenHitIds.RemoveAt(0); }
        if (HitAtMs > 0 && LatestHitAtMs > 1 && HitAtMs < LatestHitAtMs - 1) { return false; }
        if (HitAtMs <= 0 && bHitSeen && Onset + LDBodyMotion::SameInstanceSeconds < HitOnset) { return false; }
        if (HitAtMs > 0) { LatestHitAtMs = FMath::Max(LatestHitAtMs, HitAtMs); }
        HitLook=InHitLook; HitOnset=Onset; HitFlags=InHitFlags; bHitSeen=true;
        QueueImpact(Onset, InHitLook, InHitFlags);
        return true;
    }
    HitLook = InHitLook;
    // Different resolved outcomes are distinct hits even inside the clock-jitter tolerance.
    if (!bHitSeen || InHitFlags!=HitFlags || Onset>HitOnset+LDBodyMotion::SameInstanceSeconds)
    { HitOnset=Onset; HitFlags=InHitFlags; bHitSeen=true; QueueImpact(Onset, InHitLook, InHitFlags); return true; }
    return false;
}

void ULDHumanoidVisualComponent::SetReaction(uint8 Reaction, uint8 Element, float AgeSeconds, double AtServerSec)
{
    const float MaxAge = Reaction == uint8(ELDCombatReaction::Frostbite) ? LDObservation::RecentReactionWindowMs * .001f : .4f;
    // A reaction on the killing blow still shows: the body starts falling in the same update the reaction arrives (a one-hit
    // kill), and only a reaction arriving well after the fall is dropped.
    if (Reaction == 0 || !FMath::IsFinite(AgeSeconds) || AgeSeconds < 0.f || AgeSeconds >= MaxAge || (FallAt >= 0 && Clock - FallAt > LDHumanoidVisualDetail::KillingReactionSeconds)
        || !FMath::IsFinite(AtServerSec)) { return; }
    // Identity is the authority commit time (millisecond resolution): two reactions 50 ms apart are two events.
    if (ShownReaction == Reaction && FMath::Abs(AtServerSec - ReactionAtServerSec) < .002) { return; }
    ShownReaction = Reaction;
    ReactionAtServerSec = AtServerSec;
    ReactionOnset = Clock - AgeSeconds;
    if (Reaction == uint8(ELDCombatReaction::Melt)) { ObservedMeltAge = AgeSeconds; }
    PendingReactionElement = Element;
    bPendingReaction = true;
}

void ULDHumanoidVisualComponent::SetBodyEvent(uint8 Event, float AgeSeconds, double AtServerSec)
{
    if (Event == 0 || !FMath::IsFinite(AgeSeconds) || AgeSeconds < 0.f || AgeSeconds >= .3f || FallAt >= 0
        || !FMath::IsFinite(AtServerSec)) { return; }
    if (Event == LDObservation::EventCleansed)
    {
        const int64 AtMs = FMath::RoundToInt64(AtServerSec * 1000.);
        if (AtMs <= LastCleanseShownMs) { return; }
        LastCleanseShownMs = AtMs;
        bPendingCleanse = true;
        return;
    }
    if (ShownEvent == Event && FMath::Abs(AtServerSec - EventAtServerSec) < .002) { return; }
    ShownEvent = Event;
    EventAtServerSec = AtServerSec;
    EventOnset = Clock - AgeSeconds;
    bPendingEvent = true;
}

void ULDHumanoidVisualComponent::SetConfirm(float AgeSeconds, float StopSeconds, float SparkScale)
{
    if (!FMath::IsFinite(AgeSeconds) || AgeSeconds < 0.f || FallAt >= 0) { return; }
    ConfirmOnset = Clock - AgeSeconds;
    ConfirmStopSeconds = FMath::IsFinite(StopSeconds) ? FMath::Max(StopSeconds, 0.f) : 0.f;
    ConfirmSparkScale = FMath::IsFinite(SparkScale) ? FMath::Max(SparkScale, 0.f) : 0.f;
}

float ULDHumanoidVisualComponent::PoseAge() const
{
    const float Age = HoldSeconds >= 0.f ? FMath::Min(float(Clock - ActionOnset), HoldSeconds) : float(Clock - ActionOnset);
    const bool bStriking = Action == LDBodyMotion::EAction::Attack || Action == LDBodyMotion::EAction::Cast;
    return bStriking && ConfirmOnset >= 0 ? LDBodyMotion::HitStopPoseAge(Age, float(Clock - ConfirmOnset), ConfirmStopSeconds) : Age;
}

void ULDHumanoidVisualComponent::SetHold(float InHoldSeconds)
{
    HoldSeconds = FMath::IsFinite(InHoldSeconds) && InHoldSeconds >= 0.f ? InHoldSeconds : -1.f;
}

void ULDHumanoidVisualComponent::Retract()
{
    if (Action != LDBodyMotion::EAction::Attack || FallAt >= 0) { return; }
    RetractFrom = PoseAge();
    RetractImpact = ActionImpactSeconds;
    RetractAt = Clock;
}

LDBodyMotion::EAction ULDHumanoidVisualComponent::ShownAction() const
{
    if (Action != LDBodyMotion::EAction::None || RetractAt < 0) { return Action; }
    return LDBodyMotion::RetractAge(RetractFrom, float(Clock - RetractAt)) >= 0.f ? LDBodyMotion::EAction::Attack : LDBodyMotion::EAction::None;
}

float ULDHumanoidVisualComponent::ShownAge() const
{
    return Action == LDBodyMotion::EAction::None && RetractAt >= 0 ? LDBodyMotion::RetractAge(RetractFrom, float(Clock - RetractAt)) : PoseAge();
}

bool ULDHumanoidVisualComponent::ShowSkillHit(const FPendingImpact& Impact, const FVector& Chest, float EffectScale)
{
    ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts || EffectScale <= 0.f) { return false; }
    const float Age = float(Clock - Impact.Onset);
    const ULDImpactFxSubsystem::FStrikeMatch Match = Impacts->MatchHit(*this, Chest, Impact.Look, Age);
    HitCast = Match.Cast;
    if (Match.bOwn) { OwnStrikeAt = Clock; }
    const LDSliceVfx::FLook Look = Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, Match.bOwn, bOwnBody || Match.bOwn);
    const FVector Dir = !Match.Dir.IsNearlyZero() ? Match.Dir : (GetOwner() ? -GetOwner()->GetActorForwardVector() : FVector::ForwardVector);
    const FVector From = Match.From.ContainsNaN() ? Chest - Dir * 100.f : Match.From;
    if (LDCastLook::MainElement(Match.Cast.Elements) == ELDDemoElement::Chill)
    {
        Impacts->Play(LDSliceVfx::ESystem::ChillHit, *this, From, Chest, LDSliceVfx::ElementInk(uint8(ELDCombatElement::Chill)), 70.f * Look.Size,
            1.2f * Look.Seconds, Look, Age);
        return true;
    }
    if (LDCastLook::MainElement(Match.Cast.Elements) == ELDDemoElement::Rot)
    {
        Impacts->Play(LDSliceVfx::ESystem::RotHit, *this, From, Chest, LDSliceVfx::ElementInk(uint8(ELDCombatElement::Rot)), 70.f * Look.Size,
            Look.Seconds, Look, Age);
        return true;
    }
    // Every other plain magic hit: the heavier Niagara hit in the strike's ink until its skill has a hit of its own (the old
    // magenta star and sigil layers are retired).
    Impacts->Hit(*this, Chest - Dir * 100.f, Chest, true, Look, Age);
    return true;
}

bool ULDHumanoidVisualComponent::ShowSliceImpact(const FPendingImpact& Impact, const FVector& Chest, const FVector& Feet, float EffectScale)
{
    ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts || EffectScale <= 0.f) { return false; }
    const float Age = float(Clock - Impact.Onset);
    // The visible strike this hit belongs to gives its tier, direction and owner; with none in sight the hit shows the
    // tier its look implies, struck from the front.
    const bool bBasicWound = (Impact.Flags & LDObservation::BasicWound) != 0;
    const ULDImpactFxSubsystem::FStrikeMatch Match = Impacts->MatchHit(*this, Chest, Impact.Look, Age, bBasicWound);
    HitCast = Match.Cast;
    const LDSliceVfx::EStrike Strike = Match.Strike != LDSliceVfx::EStrike::None ? Match.Strike
        : bBasicWound ? LDSliceVfx::EStrike::Basic
        : Impact.Look == ELDObservedHitLook::Water ? LDSliceVfx::EStrike::Hose
        : Impact.Look == ELDObservedHitLook::Electric ? LDSliceVfx::EStrike::Zap : LDSliceVfx::EStrike::Basic;
    const FVector Dir = !Match.Dir.IsNearlyZero() ? Match.Dir : (GetOwner() ? -GetOwner()->GetActorForwardVector() : FVector::ForwardVector);
    if (Match.bOwn) { OwnStrikeAt = Clock; }
    const LDSliceVfx::FLook Look = Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, Match.bOwn, bOwnBody || Match.bOwn);
    FVector BloodAt;
    const LDHitFeel::FTuning Feel = LDHitFeel::Read();
    const bool bShowBlood = bBasicWound && Age < .3f
        && Feel.ImpactScale > 0.f && Feel.ImpactSeconds > 0.f && Mesh
        && LDHumanoidVisualDetail::SampleBloodVertex(*Mesh, BloodAt);
    if (bShowBlood) { Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::BasicWound, BloodAt); }

    // A fire hit (a fire skill, a burn tick, a fire floor) is the Niagara FireHit whatever struck it.
    if (Impact.Look == ELDObservedHitLook::Fire)
    {
        Impacts->Play(LDSliceVfx::ESystem::FireHit, *this, Chest - Dir * 100.f, Chest, LDSliceVfx::ElementInk(uint8(ELDCombatElement::Fire)),
            70.f * Look.Size, .9f * Look.Seconds, Look, Age);
        return false;
    }
    // A skill with its own hit shows it; another plain physical skill hit (its look is None) shows the heavier Niagara hit,
    // not the old skill burst. The return value still names only a combo finisher.
    if (const LDSliceVfx::FSkillSystems Systems = LDSliceVfx::SkillSystemsOf(Match.Cast); Match.Strike == LDSliceVfx::EStrike::Skill
        && Systems.Hit != LDSliceVfx::ESystem::Count)
    {
        Impacts->Play(Systems.Hit, *this, Chest - Dir * 100.f, Chest, LDSliceVfx::StrikeTint(Look), 70.f * Look.Size, 1.2f * Look.Seconds, Look, Age);
        if (Systems.HitDust > 0.f && Age < .2f) { Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Impacts->FloorUnder(Feet) + FVector(0, 0, 4.f), Systems.HitDust * Look.Size); }
        return false;
    }
    // A rot cast's plain hit without a module hit of its own: the rot hit in place of the heavier generic one.
    if (Match.Strike == LDSliceVfx::EStrike::Skill && Impact.Look == ELDObservedHitLook::None && LDCastLook::MainElement(Match.Cast.Elements) == ELDDemoElement::Rot)
    {
        Impacts->Play(LDSliceVfx::ESystem::RotHit, *this, Chest - Dir * 100.f, Chest, LDSliceVfx::ElementInk(uint8(ELDCombatElement::Rot)), 70.f * Look.Size,
            Look.Seconds, Look, Age);
        return false;
    }
    const LDSliceVfx::EStrike Visual = Strike == LDSliceVfx::EStrike::Skill && Impact.Look == ELDObservedHitLook::None ? LDSliceVfx::EStrike::Finisher : Strike;
    // A basic or finisher hit: the Niagara Hit along the strike, and in the local player's own fight a brief rim on the body.
    if (Visual == LDSliceVfx::EStrike::Basic || Visual == LDSliceVfx::EStrike::Finisher)
    {
        const bool bFinisher = Visual == LDSliceVfx::EStrike::Finisher;
        if (!bShowBlood) { Impacts->Hit(*this, Chest - Dir * 100.f, Chest, bFinisher, Look, Age); }
        if (Look.bFocus && Mesh && Age < .1f && Look.EffectScale > 0.f)
        {
            LDHitVfx::FGhosts Rim;
            Rim.bShow = true;
            Rim.bShell = true;
            Rim.Seconds = bFinisher ? .18f : .12f;
            Rim.Glow = LDSliceVfx::StrikeTint(Look) * (bFinisher ? 1.5f : 1.f);
            Impacts->Ghost(*Mesh, Rim, *this);
        }
    }
    // A water hit: the splash at the chest away from the stream and the soaked floor under the body.
    if (Strike == LDSliceVfx::EStrike::Hose)
    {
        Impacts->Play(LDSliceVfx::ESystem::WaterHit, *this, Match.From.ContainsNaN() ? Chest - Dir * 100.f : Match.From, Chest,
            LDSliceVfx::ElementInk(uint8(ELDCombatElement::Water)), 70.f * Look.Size, 1.6f * Look.Seconds, Look, Age);
    }
    // A zap hop: the Niagara Chain from the matched hand or previous body to this one; with no visible source only its
    // contact sparks show (a short link straight down onto the body).
    if (Strike == LDSliceVfx::EStrike::Zap)
    {
        const bool bCarried = LDCastLook::IsCast(Match.Cast) && LDCastLook::Delivery(Match.Cast) != ELDDemoTargetMode::Unit && !Match.bChained;
        const FVector Arc = Match.From.ContainsNaN() ? Chest + FVector(0, 0, 60.f) : bCarried ? Chest - Dir * 120.f + FVector(0, 0, 40.f) : Match.From;
        Impacts->Chain(*this, Arc, Chest, Match.bChained, Look, Age);
        // The struck body lights a warm rim shell, only in the local player's own fights (others' targets get none); a
        // bounce target (smaller link) a little less.
        if (Look.bFocus && Mesh && Age < .15f && Look.EffectScale > 0.f)
        {
            LDHitVfx::FGhosts Warm;
            Warm.bShow = true;
            Warm.bShell = true;
            Warm.Seconds = .22f;
            Warm.Glow = FLinearColor(1.f, .74f, .36f) * (Match.bChained ? 1.3f : 1.6f);
            Impacts->Ghost(*Mesh, Warm, *this);
        }
    }
    if (Visual == LDSliceVfx::EStrike::Skill)
    {
        Impacts->Hit(*this, Chest - Dir * 100.f, Chest, true, Look, Age);
    }
    return Strike == LDSliceVfx::EStrike::Finisher;
}

void ULDHumanoidVisualComponent::UpdateFootsteps(const FVector& Velocity, float Delta, bool bStill)
{
    // Two steps per run cycle, shortened by the presentation playback multiplier.
    const FLDArtAnimation* Run = Art ? Art->Find(ELDArtAnim::Run) : nullptr;
    const float StrideCm = Run ? .5f * Art->RunSpeedCmPerSec * StrideScale * LDHumanoidVisualDetail::LengthOf(Run) / LDBodyMotion::RunPlaybackMultiplier : 0.f;
    const float Speed = float(Velocity.Size2D());
    if (bStill || StrideCm <= 0.f || Speed < LDHumanoidVisualDetail::RunFromCmPerSec || LDHitVfx::IsDashing(Speed, bKnockback, false)
        || !CanShowImpact())
    {
        StepCm = -1.f;
        return;
    }
    // The first step lands half a stride after the body starts running.
    StepCm = (StepCm < 0.f ? .5f * StrideCm : StepCm) + Speed * Delta;
    if (StepCm < StrideCm) { return; }
    StepCm = FMath::Fmod(StepCm, StrideCm);
    LDAudioFeel::BodyCue(*this, bOwnBody, ELDAudioCue::Footstep, GetComponentLocation() - FVector::UpVector * HalfHeight);
}

void ULDHumanoidVisualComponent::PlayFall()
{
    // A visible other body's knockout sounds with its dust ring; the own death sounds from the owner tracker.
    if (FallAt < 0 && !bOwnBody && CanShowImpact() && Pivot) { LDAudioFeel::Fall(*this, Pivot->GetComponentLocation(), bCampBody); }
    ClearImpacts();
    // A visible fall knocks a ring of dust out over the floor and leaves a scuff; it plays out on its own while the body sinks.
    UWorld* World = GetWorld();
    if (auto* Impacts = World && FallAt < 0 ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr)
    {
        const APlayerController* Viewer = GEngine ? GEngine->GetFirstLocalPlayerController(World) : nullptr;
        const ALDPlayerController* LocalController = Cast<ALDPlayerController>(Viewer);
        const float EffectScale = LocalController && LocalController->Controls && LocalController->Controls->bReduceCombatEffects ? .45f : 1.f;
        const FTransform& Space = GetComponentTransform();
        LDSliceVfx::FLook Look = Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, bOwnBody, true);
        Look.EffectScale = FMath::Min(Look.EffectScale, EffectScale);
        const FVector Floor = Impacts->FloorUnder(Space.TransformPosition(FVector(0, 0, -HalfHeight)));
        Impacts->PlayFree(LDSliceVfx::ESystem::Knockout, Floor, Space.TransformPosition(FVector(0, 0, .5f * HeightCm - HalfHeight)),
            FLinearColor(1.f, .95f, .88f), 70.f, 2.2f, Look);
        // The body hitting the floor throws up a ring of dust and debris (the pack's smoke ring).
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Floor + FVector(0, 0, 4.f), .45f);
    }
    FallAt = Clock;
    Action = LDBodyMotion::EAction::None;
    RetractAt = -1;
}

bool ULDHumanoidVisualComponent::IsFallen() const
{
    return FallAt >= 0 && LDBodyMotion::Fall(float(Clock - FallAt), LieSeconds()).bGone;
}

float ULDHumanoidVisualComponent::LieSeconds() const
{
    const FLDArtAnimation* Dying = Art ? Art->Find(ELDArtAnim::Death) : nullptr;
    return ExtraLieSeconds + (Dying && Dying->PlayRate > 0.f ? LDHumanoidVisualDetail::LengthOf(Dying) / Dying->PlayRate : 0.f);
}

void ULDHumanoidVisualComponent::SetFlash(const FLinearColor& Emissive)
{
    for (UMaterialInstanceDynamic* Paint : Paints) { Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, Emissive); }
    for (UMaterialInstanceDynamic* Paint : StandInPaints) { if (Paint) { Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, Emissive); } }
}

// ---- Phase 5A rest dummy stand-in (ALDObservedEntityProxy); kept apart from the look and worn-part code ----
void ULDHumanoidVisualComponent::SetStandIn(UStaticMeshComponent* InStandIn)
{
    if (!InStandIn && !StandIn) { return; }
    const bool bDrawBody = InStandIn == nullptr;
    TArray<UMeshComponent*, TInlineAllocator<8>> Drawn;
    Drawn.Add(Mesh.Get());
    Drawn.Add(Basketball.Get());
    for (UMeshComponent* Part : Worn) { Drawn.Add(Part); }
    for (UMeshComponent* Part : Drawn)
    {
        if (!Part) { continue; }
        const int32 Saved = StandInShadows.IndexOfByPredicate([Part](const TPair<TWeakObjectPtr<UMeshComponent>, bool>& Row)
            { return Row.Key.Get() == Part; });
        if (bDrawBody)
        {
            if (Saved != INDEX_NONE) { Part->SetCastShadow(StandInShadows[Saved].Value); }
        }
        else if (Saved == INDEX_NONE)
        {
            StandInShadows.Emplace(Part, Part->CastShadow != 0);
            Part->SetCastShadow(false);
        }
        // Rendering only: visibility and hidden flags stay, so picking, impacts and the ball's pose keep working.
        Part->SetRenderInMainPass(bDrawBody);
        Part->SetRenderInDepthPass(bDrawBody);
    }
    if (bDrawBody) { StandInShadows.Reset(); }
    StandIn = InStandIn;
    StandInPaints.Reset();
    if (!StandIn) { return; }
    StandIn->AttachToComponent(Pivot, FAttachmentTransformRules::KeepRelativeTransform);
    StandIn->SetRelativeLocation(FVector(0, 0, -HalfHeight));
    for (int32 Index = 0; Index < StandIn->GetNumMaterials(); ++Index)
    {
        UMaterialInstanceDynamic* Paint = StandIn->CreateDynamicMaterialInstance(Index);
        if (!Paint) { continue; }
        Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, FLinearColor::Black);
        StandInPaints.Add(Paint);
    }
}
// ---- end Phase 5A rest dummy stand-in ----

void ULDHumanoidVisualComponent::PlayClip(bool bFalling, float Speed)
{
    using namespace LDHumanoidVisualDetail;
    using LDBodyMotion::EAction;
    // The state that shows now: dying, an action, the respawn wave while standing, then running or standing. One-shots
    // are posed at a clip time from the presentation clock; loops play at a rate.
    ELDArtAnim State = Speed >= RunFromCmPerSec ? ELDArtAnim::Run : ELDArtAnim::Idle;
    float Time = 0.f;
    const auto Pose = [this, &State, &Time](ELDArtAnim Candidate, float At, bool bHold)
    {
        const float Length = LengthOf(Art->Find(Candidate));
        if (Length <= 0.f || (!bHold && At >= Length)) { return false; }
        State = Candidate;
        Time = FMath::Min(At, Length);
        return true;
    };
    const FLDArtAnimation* Dying = Art->Find(ELDArtAnim::Death);
    const EAction Showing = ShownAction();
    const float ImpactSeconds = Action == EAction::None ? RetractImpact : ActionImpactSeconds;
    const FLDArtAnimation* Acting = Showing == EAction::None ? nullptr : Art->Find(ClipOf(Showing));
    // P1-D 免控霸体: a body in its control immunity shows no flinch clip under a push.
    const FLDArtAnimation* Knocked = bKnockback && !bControlImmune ? Art->Find(ELDArtAnim::Hit) : nullptr;
    const float ActionAge = ShownAge();
    const FLDArtAnimation* Waving = Art->Find(ELDArtAnim::Spawn);
    const bool bPosed = bFalling
        ? Dying && Pose(ELDArtAnim::Death, float(Clock - FallAt) * Dying->PlayRate, true)
        : (Knocked && Pose(ELDArtAnim::Hit, float(Clock - KnockbackAt) * Knocked->PlayRate, true))
            || (Acting && Pose(ClipOf(Showing), LDBodyMotion::ClipTime(Showing, ActionAge, Acting->ImpactSec, ImpactSeconds, Acting->PlayRate), false))
            || (Waving && AppearAt >= 0 && Speed < RunFromCmPerSec && Pose(ELDArtAnim::Spawn, float(Clock - AppearAt) * Waving->PlayRate, false));
    const FLDArtAnimation* Entry = Art->Find(State);
    if (!Entry || !Entry->Sequence) { return; }
    if (Art->BasketballMotion)
    {
        if (auto* Animation=Cast<ULDBasketballAnimInstance>(Mesh->GetAnimInstance()))
        {
            const bool bOverride=bPosed&&State!=ELDArtAnim::Attack&&State!=ELDArtAnim::Cast;
            Animation->SetActionStyle(ComboStep,ShownCast.Delivery);
            // The local hooper's held skill aim (its world preview shows) readies the upper body; presentation only.
            const UWorld* AimWorld=GetWorld();
            const ALDPlayerController* Aimer=AimWorld&&GEngine?Cast<ALDPlayerController>(GEngine->GetFirstLocalPlayerController(AimWorld)):nullptr;
            ELDCombatEntry AimEntry=ELDCombatEntry::None;
            const bool bAimHeld=Aimer&&GetOwner()&&Aimer->GetPawn()==GetOwner()&&Aimer->ReadArmedCombatEntry(AimEntry)
                &&AimEntry!=ELDCombatEntry::None&&Aimer->ShouldShowArmedPreview();
            const FLDCombatEntryView* AimView=bAimHeld?Aimer->CombatView.Entries.FindByPredicate(
                [AimEntry](const FLDCombatEntryView& Candidate){return Candidate.Entry==AimEntry;}):nullptr;
            Animation->SetAimHold(bAimHeld,AimView?uint8(AimView->TargetMode+1):uint8(0));
            Animation->Prepare(Clock,Speed,GetOwner()?GetOwner()->GetActorRotation().Yaw:0.f,Showing,ActionAge,
                ImpactSeconds,ActionOnset,bOverride?Entry->Sequence.Get():nullptr,Time,
                Showing==EAction::Cast&&!LDCastLook::IsCast(ShownCast)&&LDHitVfx::IsDashing(Speed,bKnockback,bFalling),CanShowImpact());
        }
        return;
    }
    if (State != Clip)
    {
        Mesh->PlayAnimation(Entry->Sequence, Entry->bLoop);
        Clip = State;
    }
    if (bPosed)
    {
        // Posed explicitly every frame, so a late age or a slow frame never drifts from the timeline.
        Mesh->Stop();
        Mesh->SetPosition(Time, false);
        return;
    }
    Mesh->SetPlayRate(State == ELDArtAnim::Run ? LDBodyMotion::RunPlaybackMultiplier * Speed / FMath::Max(Art->RunSpeedCmPerSec * StrideScale, 1.f) : Entry->PlayRate);
    if (!Mesh->IsPlaying()) { Mesh->Play(true); }
}

void ULDHumanoidVisualComponent::Animate(const FVector& Velocity, float Delta)
{
    using namespace LDHumanoidVisualDetail;
    if (FreezeLeft > 0.f && Delta > 0.f) { FreezeLeft -= Delta; Delta = 0.f; }
    Clock += FMath::Max(Delta, 0.f);
    PickingFrame = MAX_uint64;
    if (!Art) { HideCarried(); return; }
    const bool bFalling = FallAt >= 0;
    LDBodyMotion::FLife Life;
    if (bFalling) { Life = LDBodyMotion::Fall(float(Clock - FallAt), LieSeconds()); }
    else if (AppearAt >= 0) { Life = LDBodyMotion::Appear(float(Clock - AppearAt)); }
    // The current action's effects: the lunge and the orb ease toward the timeline, the spark and the flash follow it.
    const LDBodyMotion::FChannels Target = bFalling ? LDBodyMotion::FChannels()
        : LDBodyMotion::WithHit(ShownAction(), ShownAge(), bHitSeen ? float(Clock-HitOnset) : -1.f,
            Action == LDBodyMotion::EAction::None ? RetractImpact : ActionImpactSeconds);
    // The own body's hit confirmation flares the striking hand over the action's own release flash.
    const float Confirm = !bFalling && ConfirmOnset >= 0 ? LDBodyMotion::ConfirmSpark(float(Clock - ConfirmOnset)) * ConfirmSparkScale : 0.f;
    const float Ease = 1.f - FMath::Exp(-40.f * FMath::Max(Delta, 0.f));
    Shown.Lunge = FMath::Lerp(Shown.Lunge, Target.Lunge, Ease);
    Shown.Charge = FMath::Lerp(Shown.Charge, Target.Charge, Ease);
    const APlayerController* Viewer = GEngine ? GEngine->GetFirstLocalPlayerController(GetWorld()) : nullptr;
    const ALDPlayerController* LocalController = Cast<ALDPlayerController>(Viewer);
    const float EffectScale = LocalController && LocalController->Controls && LocalController->Controls->bReduceCombatEffects ? .45f : 1.f;
    Shown.Burst = FMath::Max(Target.Burst, Confirm) * EffectScale;
    Shown.Flash = Target.Flash * EffectScale;

    // Ease visual facing independently from the capsule so authority turns stay immediate without snapping the art.
    const AActor* Owner = GetOwner();
    const FRotator ActorRotation = Owner ? Owner->GetActorRotation() : FRotator::ZeroRotator;
    const float TargetYaw = ActorRotation.Yaw;
    // The local hooper's held skill aim turns the shown body toward the aim (presentation only: the capsule, its facing and
    // every rule keep theirs); running, it twists at most AimTwistDegrees off the run.
    {
        bool bAiming = false;
        ELDCombatEntry AimEntry = ELDCombatEntry::None;
        FVector AimAt = FVector::ZeroVector;
        if (Owner && LocalController && LocalController->GetPawn() == Owner && ShownAction() == LDBodyMotion::EAction::None && FallAt < 0
            && LocalController->ReadArmedCombatEntry(AimEntry) && AimEntry != ELDCombatEntry::None && LocalController->ShouldShowArmedPreview()
            && LocalController->Navigation && LocalController->Navigation->AimPoint(Owner->GetActorLocation().Z - HalfHeight, AimAt))
        {
            const FVector Toward(AimAt.X - Owner->GetActorLocation().X, AimAt.Y - Owner->GetActorLocation().Y, 0.);
            if (Toward.SizeSquared2D() > 400.) { AimFacingYaw = float(Toward.Rotation().Yaw); bAiming = true; }
            AimElement = LocalController->HUDUI ? LocalController->HUDUI->OwnEntryElement(AimEntry) : 0;
        }
        AimFacingWeight = FMath::FInterpConstantTo(AimFacingWeight, bAiming ? 1.f : 0.f, FMath::Max(Delta, 0.f), 1.f / .08f);
    }
    constexpr float AimTwistDegrees = 70.f;
    const float AimOff = FMath::FindDeltaAngleDegrees(TargetYaw, AimFacingYaw);
    const float AimedYaw = TargetYaw + AimFacingWeight
        * (Velocity.Size2D() >= RunFromCmPerSec ? FMath::Clamp(AimOff, -AimTwistDegrees, AimTwistDegrees) : AimOff);
    // 太空步: a moving body never shows its back to where it runs (LDBodyMotion::MovingFacingYaw). A knock-back, a fall or a root
    // keeps the facing; so does a basic swing or heavy windup, which pins its caster in place anyway.
    const float ShownTargetYaw = LDBodyMotion::MovingFacingYaw(AimedYaw, Velocity,
        FallAt < 0 && !bKnockback && (Cue & Rooted) == 0);
    if (!bVisualPoseInitialized)
    {
        VisualYaw = ShownTargetYaw;
        PreviousVelocity = Velocity;
        bVisualPoseInitialized = true;
    }
    else if (Delta > SMALL_NUMBER)
    {
        // #335 §3.2: lock toward attack/cast windup facing at 1080 deg/s so rapid turn-attacks never swing sideways.
        const float TurnDegPerSec = ShownAction() != LDBodyMotion::EAction::None || AimFacingWeight > 0.f ? 1080.f : 540.f;
        VisualYaw = FMath::FixedTurn(VisualYaw, ShownTargetYaw, TurnDegPerSec * Delta);
        const FVector LocalAcceleration = ActorRotation.UnrotateVector((Velocity - PreviousVelocity) / Delta);
        const FQuat VisualFacing = ActorRotation.Quaternion() * Art->MeshTransform.GetRotation()
            * FRotator(0, FRotator::NormalizeAxis(VisualYaw - TargetYaw), 0).Quaternion();
        FRotator PushLean = bKnockback && !bFalling && !bControlImmune
            ? LDBodyMotion::KnockbackLean(VisualFacing.Inverse().RotateVector(Velocity)) : FRotator::ZeroRotator;
        // Legacy (ld.Feel.Legacy): the old 14 degree lean that is whole at a walk's 300 cm/s.
        if (LDMechanicFeel::Legacy() && bKnockback && !bFalling && !bControlImmune)
        {
            const FVector Local = VisualFacing.Inverse().RotateVector(Velocity);
            PushLean = FRotator(FMath::Clamp(Local.X / 300.0, -1.0, 1.0) * 14.0, 0, -FMath::Clamp(Local.Y / 300.0, -1.0, 1.0) * 14.0);
        }
        // Airborne, the body is thrown further back (a tumble over its lift).
        else if (LaunchLift > 0.f) { PushLean *= 1.f + FMath::Clamp(LaunchLift / 45.f, 0.f, 1.f) * .8f; }
        // S2: a dash leans into the run and banks into its turns (presentation only).
        const FRotator DashLean = LDBodyMotion::DashLean(bDashing && !bFalling && !bKnockback, float(LocalAcceleration.Y));
        // 收招: a body open after a whiff hangs forward over its missed blow and sways until it recovers.
        const FRotator OpenLean = (CardAuras & LDObservation::DuelOpen) != 0 && !bFalling && !bKnockback
            ? LDBodyMotion::OpenLean(float(Clock)) : FRotator::ZeroRotator;
        LeanPitch = FMath::FInterpTo(LeanPitch, FMath::Clamp(LocalAcceleration.X / 8000.f, -1.f, 1.f) * 8.f + PushLean.Pitch + DashLean.Pitch + OpenLean.Pitch,
            Delta, bDashing ? 14.f : 7.f);
        LeanRoll = FMath::FInterpTo(LeanRoll, FMath::Clamp(LocalAcceleration.Y / 8000.f, -1.f, 1.f) * 8.f + PushLean.Roll + DashLean.Roll + OpenLean.Roll,
            Delta, bDashing ? 14.f : 7.f);
        PreviousVelocity = Velocity;
    }
    // The strike's shape from above (LDActionMotion): presentation only, on the mesh and pivot; the capsule, facing and
    // timing are untouched and it is at rest outside the action.
    const LDBodyMotion::EAction ShapeAction = ShownAction();
    const LDActionMotion::FShape Shape = bFalling || ShapeAction == LDBodyMotion::EAction::None ? LDActionMotion::FShape()
        : LDActionMotion::ShapeOf(LDActionMotion::FamilyOf(ShapeAction == LDBodyMotion::EAction::Attack, ComboStep, ShownCast.Delivery), ShownAge(),
            Action == LDBodyMotion::EAction::None ? RetractImpact : ActionImpactSeconds);
    const FRotator VisualLean(LeanPitch, FRotator::NormalizeAxis(VisualYaw - TargetYaw) + Shape.YawDeg, LeanRoll);
    Mesh->SetRelativeRotation(Art->MeshTransform.GetRotation() * FQuat(VisualLean));

    // The whole body: a lunge or knock-back, the appear scale and the final sink, all about the feet.
    const FVector Feet(0, 0, -HalfHeight);
    // S1: a slam's squash and stretch scales about the feet too, so the feet stay planted while the body crouches and springs.
    const FVector BodyScale = FVector(Shape.ScaleXY, Shape.ScaleXY, Shape.ScaleZ) * FMath::Max(Life.Scale, .01f);
    UpdateLaunch(Velocity, Delta, bFalling, EffectScale);
    // An impact's jolt: a quick shudder across the body for its first moments.
    const float JoltAge = ImpactJoltAt >= 0 ? float(Clock - ImpactJoltAt) : 1.f;
    const float Jolt = JoltAge < .14f ? ImpactJolt * 4.f * FMath::Sin(JoltAge * 90.f) * (1.f - JoltAge / .14f) : 0.f;
    Pivot->SetRelativeLocation(FVector(0, 0, -HalfHeight * (1.f - float(BodyScale.Z)))
        + FVector(Shown.Lunge * Shape.LungeScale, Shape.SideCm + Jolt, Shape.ZCm - Life.Sink + LaunchLift));
    // In the air the body grows a few percent toward the camera at its apex (what a top-down view reads as height).
    const float Apex = LaunchLift > 0.f && !LDMechanicFeel::Legacy() ? FMath::Clamp(LaunchLift / 60.f, 0.f, 1.f) : 0.f;
    Pivot->SetRelativeScale3D(BodyScale * (1.f + .08f * Apex));
    KeepClothSettled(BodyScale * (1.f + .08f * Apex));

    // A rooted body stands even while a correction still moves it.
    const bool bRooted = (Cue & Rooted) != 0;
    PlayClip(bFalling, bRooted || bFalling ? 0.f : float(Velocity.Size2D()));
    UpdateFootsteps(Velocity, Delta, bRooted || bFalling);
    UpdateCharge(EffectScale);
    UpdateWindup(EffectScale);
    UpdateHandCharge(AimFacingWeight > 0.f, EffectScale);
    UpdateSlice(EffectScale);
    UpdateStates(bFalling, EffectScale);
    UpdateRelease(EffectScale);
    UpdateDash(Velocity, bFalling, EffectScale);
    UpdateSound();
    UpdateCarried(float(Velocity.Size2D()), EffectScale);

    // The release spark at the casting hand is the skill's own Niagara burst (UpdateRelease) and the hands' charge; the old
    // solid sphere stays hidden.
    const FTransform& Space = Pivot->GetComponentTransform();
    Parts[Burst]->SetHiddenInGame(true);
    if (!PendingImpacts.IsEmpty())
    {
        ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
        if (CanShowImpact() && Impacts)
        {
            const FVector At = Space.TransformPosition(FVector(18.f, 0, -HalfHeight + .72f * HeightCm));
            const FVector Ground = Space.TransformPosition(Feet);
            for (const FPendingImpact& Impact : PendingImpacts)
            {
                const float Age = float(Clock - Impact.Onset);
                // Every hit flag has its own mark below (a crit's chips, a shield's flare or shards, a parry's rim), so the
                // hit itself is drawn as the plain hit of its look.
                bool bSlice = LDSliceVfx::ShowsHit(Impact.Look, 0);
                bool bFinisherHit = false;
                HitCast = FLDObservedCastView();
                // A plain magic hit of a skill with its own designed hit (a chill cone's icy hit) shows that instead of the
                // old magic layers; other magic hits keep them until their skills are designed.
                if (!bSlice && Impact.Look == ELDObservedHitLook::Magic && ShowSkillHit(Impact, At, EffectScale)) { bSlice = true; }
                else if (bSlice) { bFinisherHit = ShowSliceImpact(Impact, At, Ground, EffectScale); }
                // The extra hit particles follow the same impact controls as the Niagara burst and the layers.
                const LDHitFeel::FTuning Feel = LDHitFeel::Read();
                const bool bImpactOn = Feel.ImpactScale > 0.f && Feel.ImpactSeconds > 0.f;
                if (bImpactOn && Age < .3f && (Impact.Flags & (LDObservation::Parried | LDObservation::ShieldAbsorbed)))
                {
                    // A parry, or a shield taking the blow: the body's rim flares cold for a moment.
                    LDHitVfx::FGhosts Flare;
                    Flare.bShow = true;
                    Flare.bShell = true;
                    Flare.Seconds = (Impact.Flags & LDObservation::Parried) ? .35f : .25f;
                    Flare.Glow = FLinearColor(.45f, .95f, 1.f) * 1.3f * FMath::Clamp(EffectScale, .45f, 1.f);
                    Impacts->Ghost(*Mesh, Flare, *this);
                }
                if (bImpactOn && Age < .3f && (Impact.Flags & LDObservation::Swapped))
                {
                    // A swap: the moved body lands with a cool flash through it, a ring drawing in and a dark scuff where it lands.
                    Impacts->Play(LDSliceVfx::ESystem::SwapArrive, *this, Impacts->FloorUnder(At), At, FLinearColor(.85f, .9f, 1.f), 60.f, 1.f,
                        Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, false, bOwnBody), Age);
                }
                if (bImpactOn && Age < .3f && (Impact.Flags & LDObservation::Threaded))
                {
                    // Crossed a tape or a line: a short band round the feet where it caught.
                    Impacts->Play(LDSliceVfx::ESystem::RingBand, *this, Impacts->FloorUnder(At), Impacts->FloorUnder(At), FLinearColor(1.f, .84f, .08f),
                        70.f, .45f, Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, false, bOwnBody), Age);
                }
                if (bImpactOn && Age < .3f && (Impact.Flags & LDObservation::ShieldBroken))
                {
                    Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::ShieldBreak, GetComponentLocation());
                }
                if (bImpactOn && Age < .3f && (Impact.Flags & LDObservation::Critical))
                {
                    Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::Critical, GetComponentLocation());
                }
                // The struck body's impact sound at the hit's own time; the own body's hurt sounds from the owner tracker.
                if (Age < .25f && !bOwnBody)
                { LDAudioFeel::Impact(*this, Impact.Look, Impact.Flags, bFinisherHit, HitCast, At); }
                // Its marks sound with it whatever the effect strength (the blood, a swap, a tape, a crit the player did not deal).
                if (Age < .25f)
                { LDAudioFeel::HitMarks(*this, bOwnBody, Impact.Flags, OwnStrikeAt >= 0 && Clock - OwnStrikeAt < .6, At); }
            }
        }
        PendingImpacts.Reset();
    }
    if (ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr)
    {
        if (!bGhostWarmed) { bGhostWarmed = true; Impacts->WarmGhost(*Mesh); }
        // The killing blow's reaction plays on the falling body (CanShowImpact refuses a fallen one).
        const AActor* Body = GetOwner();
        const bool bKillingReaction = FallAt >= 0 && Clock - FallAt <= LDHumanoidVisualDetail::KillingReactionSeconds && Body && !Body->IsHidden() && IsVisible()
            && !bHiddenInGame && Mesh && Mesh->IsVisible() && !Mesh->bHiddenInGame;
        if (bPendingReaction && (CanShowImpact() || bKillingReaction))
        {
            // The reaction sounds at its own time whatever the effect strength.
            LDAudioFeel::Reaction(*this, bOwnBody, ShownReaction, Space.TransformPosition(FVector(0, 0, -HalfHeight + .6f * HeightCm)));
            const LDHitFeel::FTuning Feel = LDHitFeel::Read();
            if (Feel.ImpactScale > 0.f && Feel.ImpactSeconds > 0.f)
            {
                const FVector Chest = Space.TransformPosition(FVector(0, 0, -HalfHeight + .6f * HeightCm));
                // Instant reaction bursts go through the reaction budget (PlayReactionEvent): a flood merges, the own lead.
                const bool bReactionPriority = bOwnBody || (OwnStrikeAt >= 0 && Clock - OwnStrikeAt < .6);
                const auto Burst = [&](LDSliceVfx::EBodyEvent Part, const FVector& Where, float PartAge = 0.f)
                { return Impacts->PlayReactionEvent(ShownReaction, Part, Where, bReactionPriority, PartAge); };
                if (ShownReaction == uint8(ELDCombatReaction::Conduct))
                {
                    Burst(LDSliceVfx::EBodyEvent::Conduct, Space.TransformPosition(Feet));
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Overload))
                {
                    Burst(LDSliceVfx::EBodyEvent::Overload, GetComponentLocation());
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Melt))
                {
                    // The meteor follows only a hail that showed.
                    if (Burst(LDSliceVfx::EBodyEvent::MeltHail, Space.TransformPosition(Feet), ObservedMeltAge))
                    { PendingMeltOnsets.Add(Clock - ObservedMeltAge); }
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Fog))
                {
                    Burst(LDSliceVfx::EBodyEvent::FogFeet, Space.TransformPosition(Feet));
                    Burst(LDSliceVfx::EBodyEvent::FogTorso, Chest);
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Ferment))
                {
                    Burst(LDSliceVfx::EBodyEvent::Ferment, Space.TransformPosition(Feet));
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Frostbite))
                {
                    Burst(LDSliceVfx::EBodyEvent::Frostbite, Space.TransformPosition(Feet));
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Shatter))
                {
                    Burst(LDSliceVfx::EBodyEvent::Shatter, Space.TransformPosition(Feet));
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Corrode))
                {
                    const FVector BodyCenter = Space.TransformPosition(Feet + FVector(0, 0, .5f * HeightCm));
                    Burst(LDSliceVfx::EBodyEvent::CorrodeFeet, Space.TransformPosition(Feet));
                    Burst(LDSliceVfx::EBodyEvent::CorrodeBody, BodyCenter);
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Methane))
                {
                    const FVector BodyCenter = Space.TransformPosition(Feet + FVector(0, 0, .5f * HeightCm));
                    Burst(LDSliceVfx::EBodyEvent::MethaneFeet, Space.TransformPosition(Feet));
                    Burst(LDSliceVfx::EBodyEvent::MethaneBody, BodyCenter);
                }
                else if (ShownReaction == uint8(ELDCombatReaction::Freeze))
                {
                    Impacts->PlayFreezeOrb(*this, Chest);
                }
                else if (const LDSliceVfx::ESystem Own = LDSliceVfx::ReactionSystemOf(ShownReaction); Own != LDSliceVfx::ESystem::Count)
                {
                    const bool bMine = OwnStrikeAt >= 0 && Clock - OwnStrikeAt < .6;
                    // Use the approved splash radius for area reactions.
                    const float Splash = Impacts->ReactionRadiusCm(ShownReaction);
                    const float Radius = Splash > 0.f ? Splash : .7f * HeightCm;
                    const LDSliceVfx::FLook Look = Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, bMine, bOwnBody || bMine);
                    if (Radius > 0.f)
                    {
                        Impacts->Play(Own, *this, Impacts->FloorUnder(Space.TransformPosition(Feet)), Chest, FLinearColor::White, Radius, 1.4f, Look,
                            float(Clock - ReactionOnset));
                    }
                }
                else
                {
                    Impacts->Kit(Chest, LDHitVfx::BurstOf(LDHitVfx::ElementBurst(PendingReactionElement),
                        LDHitVfx::ElementTint(PendingReactionElement), EffectScale), this);
                }
            }
        }
        bPendingReaction = false;
        for (int32 Index = PendingMeltOnsets.Num() - 1; Index >= 0; --Index)
        {
            const float Age = float(Clock - PendingMeltOnsets[Index]);
            if (Age < LDSliceVfx::MeltMeteorDelaySeconds) { continue; }
            PendingMeltOnsets.RemoveAtSwap(Index, 1, EAllowShrinking::No);
            if (CanShowImpact() && Age < LDSliceVfx::MeltDurationSeconds)
            {
                Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::MeltMeteor, Space.TransformPosition(Feet),
                    nullptr, nullptr, Age);
            }
        }
        if (bPendingCleanse && CanShowImpact())
        {
            LDAudioFeel::BodyCue(*this, bOwnBody, ELDAudioCue::Cleanse, GetComponentLocation());
            Impacts->PlayBodyEvent(LDSliceVfx::EBodyEvent::Cleanse, GetComponentLocation());
        }
        bPendingCleanse = false;
        if (bPendingEvent && CanShowImpact())
        {
            // A body event: turned back by a stance (the brace's burst), or a release stuck to it (the grab's hit).
            const FVector Chest = Space.TransformPosition(FVector(0, 0, -HalfHeight + .6f * HeightCm));
            LDAudioFeel::BodyEvent(*this, bOwnBody, ShownEvent, Chest);
            const LDHitFeel::FTuning Feel = LDHitFeel::Read();
            const LDSliceVfx::ESystem EventSystem = ShownEvent == LDObservation::EventRebound ? LDSliceVfx::ESystem::BraceBurst
                : ShownEvent == LDObservation::EventAttached ? LDSliceVfx::ESystem::GrabHit : LDSliceVfx::ESystem::Count;
            if (Feel.ImpactScale > 0.f && Feel.ImpactSeconds > 0.f && EventSystem != LDSliceVfx::ESystem::Count)
            {
                Impacts->Play(EventSystem, *this, Impacts->FloorUnder(Space.TransformPosition(Feet)), Chest,
                    ShownEvent == LDObservation::EventRebound ? FLinearColor(.45f, .95f, 1.f) : FLinearColor::White, .5f * HeightCm, .6f,
                    Impacts->SliceLook(ULDImpactFxSubsystem::ESliceTuning::Impact, false, bOwnBody), float(Clock - EventOnset));
            }
            // P1-D: a control or push turned away, or a hit nullified, bursts gold sparks off the chest while it is fresh.
            if ((ShownEvent == LDObservation::EventResisted || ShownEvent == LDObservation::EventImmune)
                && Feel.ImpactScale > 0.f && Feel.ImpactSeconds > 0.f && Clock - EventOnset < .2)
            {
                const LDHitVfx::FBurst Sparks = LDHitVfx::ImmuneSparksOf(EffectScale);
                if (!Sparks.IsEmpty()) { Impacts->Kit(Chest, Sparks, this); }
            }
        }
        bPendingEvent = false;
    }


    // Body flash: a hit flashes white, then red; an appear glows. Cleared once both have passed.
    const float Glow = bFalling ? 0.f : Life.Glow;
    if (Shown.Flash > 0.f || Glow > 0.f)
    {
        const bool bHitFlash = Shown.Flash >= Glow;
        const float Amount = FMath::Min(1.f, bHitFlash ? 1.15f * Shown.Flash : Glow);
        const FLinearColor Over = bHitFlash
            ? FMath::Lerp(HitColour(HitLook), FlashWhite, FMath::Clamp((Shown.Flash - .6f) / .4f, 0.f, 1.f)) : AppearGlow;
        SetFlash(Over * Amount);
        bFlashing = true;
    }
    else if (bFlashing)
    {
        SetFlash(FLinearColor::Black);
        bFlashing = false;
    }
}
