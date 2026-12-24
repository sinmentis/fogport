#include "Character/LDBodyPuppet.h"
#include "Audio/LDAudioFeel.h"
#include "Character/LDBrawlStage.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDImpactFx.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"

ALDBodyPuppet::ALDBodyPuppet()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = true;
    SetActorEnableCollision(false);
    Body = CreateDefaultSubobject<ULDHumanoidVisualComponent>(TEXT("FallingBody"));
    RootComponent = Body;
}

ALDBodyPuppet* ALDBodyPuppet::Spawn(const ULDHumanoidVisualComponent& Source)
{
    UWorld* World = Source.GetWorld();
    if (!World || World->bIsTearingDown || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer) { return nullptr; }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient;
    ALDBodyPuppet* Puppet = World->SpawnActor<ALDBodyPuppet>(ALDBodyPuppet::StaticClass(), Source.GetComponentTransform(), Params);
    if (Puppet) { Puppet->Body->CopyLook(Source); }
    return Puppet;
}

ALDBodyPuppet* ALDBodyPuppet::SpawnFall(const ULDHumanoidVisualComponent& Source)
{
    ALDBodyPuppet* Puppet = Spawn(Source);
    if (Puppet) { Puppet->Body->PlayFall(); }
    return Puppet;
}

ALDBodyPuppet* ALDBodyPuppet::SpawnModel(UWorld& World, uint8 Seat, const FTransform& At)
{
    if (World.bIsTearingDown || !World.IsGameWorld() || World.GetNetMode() == NM_DedicatedServer) { return nullptr; }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient;
    ALDBodyPuppet* Puppet = World.SpawnActor<ALDBodyPuppet>(ALDBodyPuppet::StaticClass(), At, Params);
    if (Puppet) { Puppet->Body->ApplyPalette(Seat); }
    return Puppet;
}

ALDBodyPuppet* ALDBodyPuppet::SpawnThrown(UWorld& World, uint8 Seat, const FVector& Floor, float Yaw, const FVector& Away)
{
    if (World.bIsTearingDown || !World.IsGameWorld() || World.GetNetMode() == NM_DedicatedServer || Floor.ContainsNaN() || Away.ContainsNaN()) { return nullptr; }
    const UCapsuleComponent* Capsule = GetDefault<ALDCharacter>()->GetCapsuleComponent();
    const float HalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
    const FVector Along = Away.GetSafeNormal2D();
    // It falls on its back, so it faces where the blow came from.
    const FVector From = Floor + FVector(0, 0, HalfHeight);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient;
    ALDBodyPuppet* Puppet = World.SpawnActor<ALDBodyPuppet>(ALDBodyPuppet::StaticClass(),
        FTransform(FRotator(0., Along.IsNearlyZero() ? double(Yaw) : (-Along).Rotation().Yaw, 0.), From), Params);
    if (!Puppet) { return nullptr; }
    Puppet->bThrown = true;
    Puppet->ThrownFrom = From;
    Puppet->ThrownAlong = Along * LDBrawlShow::ThrowCm;
    if (!Along.IsNearlyZero())
    {
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBrawlThrow), false, Puppet);
        for (TActorIterator<ALDCharacter> It(&World); It; ++It) { Query.AddIgnoredActor(*It); }
        FHitResult Hit;
        const float Radius = Capsule->GetUnscaledCapsuleRadius() * .8f;
        if (World.SweepSingleByChannel(Hit, From, From + Puppet->ThrownAlong, FQuat::Identity, ECC_WorldStatic,
            FCollisionShape::MakeCapsule(Radius, HalfHeight * .7f), Query))
        {
            Puppet->ThrownReach = Hit.bStartPenetrating ? 0. : double(Hit.Time);
        }
    }
    Puppet->Body->ApplyPalette(Seat);
    Puppet->Body->LieLonger(120.f);
    Puppet->Body->PlayFall();
    // The first moment of the fall is the struck pose the hold keeps.
    Puppet->Body->Animate(FVector::ZeroVector, .05f);
    return Puppet;
}

void ALDBodyPuppet::TickThrown(float Delta)
{
    ThrownAge += FMath::Max(0.f, Delta);
    const LDBrawlShow::FThrow At = LDBrawlShow::ThrowAt(ThrownAge, ThrownReach);
    if (At.bHeld)
    {
        // The hold trembles, a little less each frame.
        const double Shake = 5. * (1. - ThrownAge / LDBrawlShow::HoldSeconds);
        SetActorLocation(ThrownFrom + FVector(FMath::Sin(ThrownAge * 190.) * Shake, FMath::Cos(ThrownAge * 230.) * Shake, 0.));
        Body->Animate(FVector::ZeroVector, 0.f);
        return;
    }
    SetActorLocation(ThrownFrom + ThrownAlong * At.Share + FVector(0, 0, At.LiftCm));
    Body->Animate(FVector::ZeroVector, Delta);
    ULDImpactFxSubsystem* Effects = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>();
    if (!bStruckRail && ThrownReach < 1. && At.Share >= ThrownReach)
    {
        bStruckRail = true;
        const FVector Rail = GetActorLocation() + ThrownAlong.GetSafeNormal2D() * 40.;
        if (Effects) { Effects->PlayBodyEvent(LDSliceVfx::EBodyEvent::PlayerWallImpact, Rail); }
        LDAudioFeel::WallPin(*this, true, 1, Rail);
    }
    if (!bDropped && At.bLanded)
    {
        bDropped = true;
        if (Effects) { Effects->PlayPack(LDSliceVfx::EPack::DustRing, Effects->FloorUnder(GetActorLocation()) + FVector(0, 0, 4.), .8f); }
    }
}

ULDHumanoidVisualComponent* ALDBodyPuppet::FallingBody() const
{
    return Body;
}

void ALDBodyPuppet::Tick(float Delta)
{
    Super::Tick(Delta);
    if (bThrown) { TickThrown(Delta); return; }
    Body->Animate(FVector::ZeroVector, Delta);
    if (Body->IsFallen()) { Destroy(); }
}
