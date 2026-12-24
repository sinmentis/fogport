#include "Character/LDImpactFx.h"
#include "Character/LDEffectsKeeper.h"
#include "Engine/GameInstance.h"
#include "Art/LDArtCatalog.h"
#include "Art/LDArtSubsystem.h"
#include "Audio/LDAudioFeel.h"
#include "Combat/LDCombatElements.h"
#include "Character/LDCombatVfxCatalog.h"
#include "Character/LDHitFeel.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Core/LDLog.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDDemoEntry.h"
#include "World/LDRecoveryOrbMarker.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Engine/AssetManager.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDAimDecals.h"
#include "UI/LDControlSettings.h"
#include "World/LDCaptureMarker.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialShared.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/UObjectIterator.h"

namespace LDImpactFxDetail
{
    constexpr TCHAR RotBodySmokePath[] = TEXT("/Game/Lockdown/Art/VFX/Niagara/Trials/NS_Spawn_Ninja_Root_Trial.NS_Spawn_Ninja_Root_Trial");
    constexpr TCHAR BurnBodyPath[] = TEXT("/Game/Lockdown/Art/VFX/Niagara/Trials/NS_BodyFire_NF_Trial.NS_BodyFire_NF_Trial");
    constexpr TCHAR ChillBodyPath[] = TEXT("/Game/_IceTsunamiVFX/NS/NS_AttachIceChill.NS_AttachIceChill");
    constexpr TCHAR MiasmaCloudPath[] = TEXT("/Game/__AoeVFX/NS/NS_AOE_PoisonCarousel.NS_AOE_PoisonCarousel");
    constexpr TCHAR FireGroundJetPath[] = TEXT("/Game/Lockdown/Art/VFX/Niagara/Trials/NS_Fire_Jet_Trial.NS_Fire_Jet_Trial");
    // The jet's anchor over the floor at its authored size (half-body height): scaled with the jet (LDImpactFx::FireAnkleScale).
    constexpr float FireGroundHeightCm = LDImpactFx::FireJetAuthoredCm;
    constexpr float MaxWaitSeconds = .5f;
    constexpr float FogAndFreezeVisualSize = .8f;

    void SetReactionVisualSize(UNiagaraComponent& Effect, float Size)
    {
        // Each render material contracts its final vertices around the component origin.
        Effect.SetCustomPrimitiveDataVector4(28, FVector4(Effect.GetComponentLocation(), 1.f - Size));
    }
    // Each runtime label owns all Niagara layers of one event and cooks their authored dependencies.
    const TCHAR* const BodyEventNames[] = {
        TEXT("特效_角色升级"), TEXT("特效_净化"), TEXT("特效_过载"), TEXT("特效_破盾"), TEXT("特效_暴击"), TEXT("特效_普攻受击"), TEXT("特效_玩家出生"),
        TEXT("特效_冻结_水球"), TEXT("特效_冻结_脚底凝冰"), TEXT("特效_冰属性持续受击"), TEXT("特效_冰毒反应_冻伤"),
        TEXT("特效_技能自身_默认释放"), TEXT("特效_雷冰反应_碎裂"), TEXT("特效_水电反应_导电"),
        TEXT("特效_电毒反应_腐蚀脚底"), TEXT("特效_电毒反应_腐蚀身体"),
        TEXT("特效_火毒反应_沼气爆脚底"), TEXT("特效_火毒反应_沼气爆身体"),
        TEXT("特效_方向技能_飞行"), TEXT("特效_方向技能_命中"), TEXT("特效_玩家撞墙"), TEXT("特效_水毒反应_发酵"),
        TEXT("特效_水火反应_起雾脚底"), TEXT("特效_水火反应_起雾躯干"), TEXT("特效_玩家蓄力"), TEXT("特效_玩家冲刺"),
        TEXT("特效_冰火融化_冰雹"), TEXT("特效_冰火融化_陨石")
    };
    static_assert(UE_ARRAY_COUNT(BodyEventNames) == int32(LDSliceVfx::EBodyEvent::Count));

    FSoftObjectPath BodyEventLabelPath(const TCHAR* Name)
    {
        return FSoftObjectPath(FString::Printf(TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/%s.%s"), Name, Name));
    }
    constexpr TCHAR PlayerDeathLabel[] = TEXT("特效_玩家阵亡");
    // A label layer as loaded: already in memory from the world's background request, else loaded now (a Niagara system,
    // never the label).
    UNiagaraSystem* LayerSystem(const FSoftObjectPath& Layer)
    {
        UNiagaraSystem* System = Cast<UNiagaraSystem>(Layer.ResolveObject());
        return System ? System : Cast<UNiagaraSystem>(Layer.TryLoad());
    }
    // The generated systems' user parameters, named once rather than on every call.
    const FName UserStart(TEXT("User.Start")), UserEnd(TEXT("User.End")), UserTint(TEXT("User.Tint")), UserWidth(TEXT("User.Width")),
        UserIntensity(TEXT("User.Intensity")), UserDuration(TEXT("User.Duration")), UserFocus(TEXT("User.Focus"));
}

bool ULDImpactFxSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    const UWorld* World = Cast<UWorld>(Outer);
    return World && !IsRunningDedicatedServer() && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE)
        && Super::ShouldCreateSubsystem(Outer);
}

void ULDImpactFxSubsystem::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    // Everything the effects use, as one background request; the frontend only needs the catalog's systems.
    const bool bFrontend = UWorld::RemovePIEPrefix(World.GetOutermost()->GetName()) == LDDemoEntry::FrontendMap;
    const auto ObjectOf = [](const FString& Package) { return FSoftObjectPath(Package + TEXT(".") + FPackageName::GetShortName(Package)); };
    TArray<FSoftObjectPath> Paths{FSoftObjectPath(ULDCombatVfxCatalog::AssetPath), FSoftObjectPath(ULDCombatVfxCatalog::DefaultBurst),
        FSoftObjectPath(ULDCombatVfxCatalog::DefaultZone), FSoftObjectPath(TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_血包_拾取.NS_血包_拾取")),
        FSoftObjectPath(TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_电你个哆嗦_释放.NS_电你个哆嗦_释放")), ObjectOf(LDSliceVfx::BodyGlowMaterial), FSoftObjectPath(LDImpactFxDetail::RotBodySmokePath),
        FSoftObjectPath(LDImpactFxDetail::BurnBodyPath), FSoftObjectPath(LDImpactFxDetail::ChillBodyPath), FSoftObjectPath(LDImpactFxDetail::MiasmaCloudPath), FSoftObjectPath(LDImpactFxDetail::FireGroundJetPath)};
    for (int32 System = 0; System < int32(LDSliceVfx::ESystem::Count); ++System) { Paths.Add(ObjectOf(LDSliceVfx::EditableSystemPackage(LDSliceVfx::ESystem(System)))); }
    if (!bFrontend && FApp::CanEverRender())
    {
        Paths.Append({FSoftObjectPath(TEXT("/Engine/BasicShapes/Plane.Plane")), FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")),
            ObjectOf(LDHitVfx::LayerMaterial), ObjectOf(LDHitVfx::ShellMaterial), ObjectOf(LDHitVfx::GhostMaterial),
            ObjectOf(LDSliceVfx::Material), ObjectOf(LDSliceVfx::QuadMesh)});
        for (int32 Mask = 0; Mask < int32(LDHitVfx::EMask::Count); ++Mask) { Paths.Add(ObjectOf(LDHitVfx::TexturePackage(LDHitVfx::MaskId(LDHitVfx::EMask(Mask))))); }
        for (int32 Mesh = 0; Mesh < int32(LDSliceVfx::EMesh::Count); ++Mesh) { Paths.Add(ObjectOf(LDSliceVfx::MeshPackage(LDSliceVfx::EMesh(Mesh)))); }
        for (int32 Tex = 0; Tex < int32(LDSliceVfx::ETex::Count); ++Tex) { Paths.Add(ObjectOf(LDSliceVfx::TexturePackage(LDSliceVfx::ETex(Tex)))); }
        for (const TCHAR* Name : LDImpactFxDetail::BodyEventNames)
        {
            // Only the labels' layers stream in; the label objects themselves stay unloaded (RuntimeLabelLayers).
            TArray<FSoftObjectPath> LabelLayers;
            RuntimeLabelLayers(Name, LabelLayers);
            for (const FSoftObjectPath& Layer : LabelLayers) { Paths.AddUnique(Layer); }
        }
        {
            TArray<FSoftObjectPath> DeathLayers;
            RuntimeLabelLayers(LDImpactFxDetail::PlayerDeathLabel, DeathLayers);
            for (const FSoftObjectPath& Layer : DeathLayers) { Paths.AddUnique(Layer); }
        }
        for (int32 Pack = 0; Pack < int32(LDSliceVfx::EPack::Count); ++Pack) { Paths.Add(FSoftObjectPath(LDSliceVfx::EditablePackPath(LDSliceVfx::EPack(Pack)))); }
        // The health pack's presentation (ALDRecoveryOrbMarker::PresentationClass), so the first pack in sight does not load it.
        Paths.Add(ALDRecoveryOrbMarker::PresentationPath());
        // Assets a first cast, flight, outline or fog loads by name on its first use (LDHumanoidVisualComponent's windup orb and
        // Cobalt hands, LDWorldViewRelay's core orb, LDFlightTrailComponent, LDNavigationComponent's outline, the ground fog's
        // mist): in memory before then, so those loads resolve at once. The Fab hands exist only in a local store.
        for (const TCHAR* Package : {TEXT("/Game/ElectricFX/Niagara/Electric/NS_Electric_Orb"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Arcane/NS_CVX_Arcane_Twinkle_Hit_Ruby"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Nature/NS_CVX_Nature_Thorn_Explosion_Toxic"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Arcane/NS_CVX_Arcane_Twinkle_Hit_Ethereal"),
            TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimWall"), LDHitVfx::OutlineMaterial, TEXT("/Game/Lockdown/Art/Fog/MI_FogMist"),
            // The windup auras and release novas (LDHumanoidWindupDetail::HolyOf) and the skill motions of
            // LDActionMotion's delivery table (ULDBasketballAnimInstance::OwnClipOf), first loaded by a cast.
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Seraph"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Radiant"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Dawn"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Holy_Nova_Seraph"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Holy_Nova_Radiant"),
            TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Holy_Nova_Dawn"),
            TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/QN_Melee_Hook"),
            TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/QN_OverhandThrow"),
            TEXT("/Game/Lockdown/Art/Characters/hooper/Quaternius/Hooper/QN_Sword_Block")})
        {
            if (FPackageName::DoesPackageExist(Package)) { Paths.AddUnique(ObjectOf(Package)); }
        }
        // The own spawn plays on a match's first frame: its layers stream first, as their own request (EventLayersNow).
        TArray<FSoftObjectPath> SpawnLayers;
        RuntimeLabelLayers(LDImpactFxDetail::BodyEventNames[int32(LDSliceVfx::EBodyEvent::PlayerSpawn)], SpawnLayers);
        // With the spawn protection's loop (ShowLoop's GeneratedNow).
        SpawnLayers.Add(ObjectOf(LDSliceVfx::EditableSystemPackage(LDSliceVfx::ESystem::ProtectedState)));
        if (!SpawnLayers.IsEmpty())
        {
            EarlyHandle = Streamable.RequestAsyncLoad(MoveTemp(SpawnLayers), FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
        }
        // The room's set stays in memory through the travel, so the match world's own request below is met at once.
        if (ULDEffectsKeeper* Keeper = World.GetGameInstance() ? World.GetGameInstance()->GetSubsystem<ULDEffectsKeeper>() : nullptr)
        {
            Keeper->Keep(Paths);
            TArray<FSoftObjectPath> Spawn;
            RuntimeLabelLayers(LDImpactFxDetail::BodyEventNames[int32(LDSliceVfx::EBodyEvent::PlayerSpawn)], Spawn);
            Keeper->Keep(Spawn);
        }
        RequestCreationPreload(World);
        if (!SyncLoadWatch.IsValid())
        {
            SyncLoadWatch = FCoreDelegates::OnSyncLoadPackage.AddWeakLambda(this, [this](const FString& Package)
            {
                if (!IsInGameThread() || SyncLoadsLogged >= 64) { return; }
                ++SyncLoadsLogged;
                UE_LOG(LogLDContent, Display, TEXT("LD_SYNC_LOAD package=%s since_world_ms=%.0f"), *Package,
                    1000. * (FPlatformTime::Seconds() - LoadRequestedAt));
            });
        }
    }
    if (bFrontend)
    {
        if (ULDEffectsKeeper* Keeper = World.GetGameInstance() ? World.GetGameInstance()->GetSubsystem<ULDEffectsKeeper>() : nullptr) { Keeper->Release(); }
    }
    LoadRequestedAt = FPlatformTime::Seconds();
    LoadHandle = Streamable.RequestAsyncLoad(MoveTemp(Paths), FStreamableDelegate::CreateWeakLambda(this, [this]() { FinishLoad(); }),
        FStreamableManager::AsyncLoadHighPriority);
    if (!LoadHandle.IsValid()) { FinishLoad(); return; }
    // The engine's extra async-loading slice while the load runs (the editor loads on the game thread, a few ms a frame
    // otherwise): bounded frames instead of one stall on the first effect.
    AWorldSettings* Settings = World.GetWorldSettings(false, false);
    if (!bAssetsLoaded && Settings && !Settings->bHighPriorityLoadingLocal)
    {
        Settings->bHighPriorityLoadingLocal = true;
        bBoostedLoading = true;
    }
}

void ULDImpactFxSubsystem::RequestCreationPreload(const UWorld& World)
{
    TArray<FSoftObjectPath> Paths;
    // The creation props (lockdown-creations: barrier, board, stake, tape, rope, trap plates, wall chips) and the thrown
    // props, with their materials: the catalog holds them hard, so this keeps them and completes at once once it is in.
    if (const FLDArtResolved* Art = ULDArtSubsystem::Get(&World))
    {
        for (const TPair<FString, const FLDArtProp*>& Each : Art->PropsById)
        {
            if (!Each.Value || !Each.Value->Mesh || !(Each.Key.StartsWith(TEXT("creation_")) || Each.Key.StartsWith(TEXT("p5a_thrown_")))) { continue; }
            const UStaticMesh* Mesh = Each.Value->Mesh.Get();
            Paths.AddUnique(FSoftObjectPath(Mesh));
            for (const FStaticMaterial& Used : Mesh->GetStaticMaterials())
            {
                if (Used.MaterialInterface) { Paths.AddUnique(FSoftObjectPath(Used.MaterialInterface.Get())); }
            }
        }
    }
    // The proxies' tint parent (ALDObservedProjectileProxy::Apply, the zone skirt and fence), the aim and outline decal art
    // (LDAimDecal: a trap's and board's rings, the standing walls) and the runway decal with its chevrons.
    for (const TCHAR* Object : {TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"), LDGroundRing::RunwayDecalMaterialPath(),
        LDGroundRing::RunwayChevronTexturePath()})
    {
        const FSoftObjectPath Path(Object);
        if (FPackageName::DoesPackageExist(Path.GetLongPackageName())) { Paths.AddUnique(Path); }
    }
    LDAimDecal::AddPreloadPaths(Paths);
    if (Paths.IsEmpty()) { return; }
    CreationRequestedAt = FPlatformTime::Seconds();
    const int32 Count = Paths.Num();
    CreationHandle = Streamable.RequestAsyncLoad(MoveTemp(Paths), FStreamableDelegate::CreateWeakLambda(this, [this, Count]()
    {
        UE_LOG(LogLDContent, Display, TEXT("LD_CREATION_PRELOADED ms=%.0f assets=%d"), 1000. * (FPlatformTime::Seconds() - CreationRequestedAt), Count);
    }), FStreamableManager::AsyncLoadHighPriority);
}

void ULDImpactFxSubsystem::EndLoadingBoost()
{
    if (!bBoostedLoading) { return; }
    bBoostedLoading = false;
    if (AWorldSettings* Settings = GetWorld() ? GetWorld()->GetWorldSettings(false, false) : nullptr) { Settings->bHighPriorityLoadingLocal = false; }
}

void ULDImpactFxSubsystem::EnsureLoaded(const TCHAR* Need) const
{
    if (bAssetsLoaded) { return; }
    ULDImpactFxSubsystem* Self = const_cast<ULDImpactFxSubsystem*>(this);
    const double Began = FPlatformTime::Seconds();
    const bool bWaited = Self->LoadHandle.IsValid() && Self->LoadHandle->IsLoadingInProgress();
    if (bWaited) { Self->LoadHandle->WaitUntilComplete(); }
    Self->FinishLoad();
    if (bWaited)
    {
        UE_LOG(LogLDContent, Display, TEXT("LD_VFX_LATE_SYNC need=%s waited_ms=%.0f since_request_ms=%.0f"), Need,
            1000. * (FPlatformTime::Seconds() - Began), 1000. * (Began - LoadRequestedAt));
    }
}

void ULDImpactFxSubsystem::FinishLoadingNow(const TCHAR* Need)
{
    EnsureLoaded(Need);
    if (WarmNext >= WarmQueue.Num()) { return; }
    const double Began = FPlatformTime::Seconds();
    const int32 Left = WarmQueue.Num() - WarmNext;
    StepWarmUp(TNumericLimits<double>::Max());
    UE_LOG(LogLDContent, Display, TEXT("LD_VFX_LATE_SYNC need=%s warm_steps=%d warm_ms=%.0f"), Need, Left, 1000. * (FPlatformTime::Seconds() - Began));
}

TConstArrayView<TObjectPtr<UNiagaraSystem>> ULDImpactFxSubsystem::EventLayersNow(int32 Event)
{
    if (bAssetsLoaded) { return BodyEventLayers(Event); }
    // Before the whole set is in: this event's layers alone (already in memory from the early request, else loaded now).
    if (!bEarlyEventTried[Event])
    {
        bEarlyEventTried[Event] = true;
        const double Began = FPlatformTime::Seconds();
        TArray<FSoftObjectPath> Layers;
        RuntimeLabelLayers(LDImpactFxDetail::BodyEventNames[Event], Layers);
        bool bLoaded = false;
        EarlyEventFirst[Event] = EarlyEventSystems.Num();
        for (const FSoftObjectPath& Layer : Layers)
        {
            UNiagaraSystem* System = Cast<UNiagaraSystem>(Layer.ResolveObject());
            if (!System)
            {
                System = Cast<UNiagaraSystem>(Layer.TryLoad());
                bLoaded = true;
            }
            if (System) { EarlyEventSystems.Add(System); }
        }
        EarlyEventNum[Event] = EarlyEventSystems.Num() - EarlyEventFirst[Event];
        if (bLoaded)
        {
            UE_LOG(LogLDContent, Display, TEXT("LD_VFX_LATE_SYNC need=%s layers=%d waited_ms=%.0f since_request_ms=%.0f"), LDImpactFxDetail::BodyEventNames[Event],
                Layers.Num(), 1000. * (FPlatformTime::Seconds() - Began), 1000. * (Began - LoadRequestedAt));
        }
    }
    return TConstArrayView<TObjectPtr<UNiagaraSystem>>(EarlyEventSystems.GetData() + EarlyEventFirst[Event], EarlyEventNum[Event]);
}

UNiagaraSystem* ULDImpactFxSubsystem::GeneratedNow(LDSliceVfx::ESystem System)
{
    const int32 Index = int32(System);
    if (bAssetsLoaded || Index < 0 || Index >= int32(LDSliceVfx::ESystem::Count)) { return GetSystem(System); }
    // Before the whole set is in: this one generated system (in memory from the early request, else loaded now).
    if (EarlyGenerated.Num() != int32(LDSliceVfx::ESystem::Count)) { EarlyGenerated.SetNum(int32(LDSliceVfx::ESystem::Count)); }
    if (!EarlyGenerated[Index])
    {
        const FString Package = LDSliceVfx::EditableSystemPackage(System);
        const FSoftObjectPath Path(Package + TEXT(".") + FPackageName::GetShortName(Package));
        EarlyGenerated[Index] = Cast<UNiagaraSystem>(Path.ResolveObject());
        if (!EarlyGenerated[Index])
        {
            const double Began = FPlatformTime::Seconds();
            EarlyGenerated[Index] = Cast<UNiagaraSystem>(Path.TryLoad());
            UE_LOG(LogLDContent, Display, TEXT("LD_VFX_LATE_SYNC need=%s waited_ms=%.0f since_request_ms=%.0f"), *Package,
                1000. * (FPlatformTime::Seconds() - Began), 1000. * (Began - LoadRequestedAt));
        }
    }
    return EarlyGenerated[Index];
}

void ULDImpactFxSubsystem::FinishLoad()
{
    if (bAssetsLoaded || !GetWorld()) { return; }
    bAssetsLoaded = true;
    LoadDoneAt = FPlatformTime::Seconds();
    EndLoadingBoost();
    EarlyHandle.Reset();
    // Every path is in memory now: the loads below resolve at once.
    Catalog = LoadObject<ULDCombatVfxCatalog>(nullptr, ULDCombatVfxCatalog::AssetPath);
    BurstSystem = Catalog && Catalog->Burst ? Catalog->Burst.Get() : LoadObject<UNiagaraSystem>(nullptr, ULDCombatVfxCatalog::DefaultBurst);
    ZoneSystem = Catalog && Catalog->Zone ? Catalog->Zone.Get() : LoadObject<UNiagaraSystem>(nullptr, ULDCombatVfxCatalog::DefaultZone);
    RecoveryPickupSystem = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_血包_拾取.NS_血包_拾取"));
    BurnBody = LoadObject<UNiagaraSystem>(nullptr, LDImpactFxDetail::BurnBodyPath);
    ChillBody = LoadObject<UNiagaraSystem>(nullptr, LDImpactFxDetail::ChillBodyPath);
    MiasmaCloud = LoadObject<UNiagaraSystem>(nullptr, LDImpactFxDetail::MiasmaCloudPath);
    FireGroundJet = LoadObject<UNiagaraSystem>(nullptr, LDImpactFxDetail::FireGroundJetPath);
    RotBodySmoke = LoadObject<UNiagaraSystem>(nullptr, LDImpactFxDetail::RotBodySmokePath);
    ZapReleaseSystem = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_电你个哆嗦_释放.NS_电你个哆嗦_释放"));
    GeneratedSystems.SetNum(int32(LDSliceVfx::ESystem::Count));
    for (int32 System = 0; System < GeneratedSystems.Num(); ++System)
    {
        const FString Package = LDSliceVfx::EditableSystemPackage(LDSliceVfx::ESystem(System));
        GeneratedSystems[System] = LoadObject<UNiagaraSystem>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)));
    }
    BodyGlowMaterial = LoadObject<UMaterialInterface>(nullptr, *(FString(LDSliceVfx::BodyGlowMaterial) + TEXT(".") + FPackageName::GetShortName(LDSliceVfx::BodyGlowMaterial)));
    if (!BodyGlowMaterial) { UE_LOG(LogLDContent, Error, TEXT("LD_CHAIN_FX asset=missing %s (run Scripts\\ImportDemoArt.ps1 -Mode ImportVFX)"), LDSliceVfx::BodyGlowMaterial); }
#if WITH_EDITOR
    // Editor-only Niagara compilation starts in the warm-up's steps (WarmUp), not on the first swing.
    // The rim shell first draws on a struck body; finish its shaders now rather than skip its first hits.
    if (BodyGlowMaterial && BodyGlowMaterial->GetMaterial())
    {
        if (FMaterialResource* Resource = BodyGlowMaterial->GetMaterial()->GetMaterialResource(GMaxRHIShaderPlatform)) { Resource->FinishCompilation(); }
    }
#endif
    WarmUp();
    UE_LOG(LogLDContent, Display, TEXT("LD_VFX_LOADED async=%d load_ms=%.0f"), LoadHandle.IsValid() ? 1 : 0, 1000. * (LoadDoneAt - LoadRequestedAt));
    for (const TWeakObjectPtr<const USkeletalMeshComponent>& Pending : PendingGhosts)
    {
        if (const USkeletalMeshComponent* Mesh = Pending.Get()) { WarmGhost(*Mesh); }
    }
    PendingGhosts.Reset();
    if (!BurstSystem || !ZoneSystem)
    {
        UE_LOG(LogLDContent, Error, TEXT("LD_PARTICLE_KIT asset=missing burst=%s zone=%s"),
            BurstSystem ? TEXT("ok") : ULDCombatVfxCatalog::DefaultBurst, ZoneSystem ? TEXT("ok") : ULDCombatVfxCatalog::DefaultZone);
    }
    for (int32 System = 0; System < GeneratedSystems.Num(); ++System)
    {
        if (!GeneratedSystems[System])
        {
            UE_LOG(LogLDContent, Error, TEXT("LD_EDITABLE_FX asset=missing %s"), *LDSliceVfx::EditableSystemPackage(LDSliceVfx::ESystem(System)));
        }
    }
    if (Catalog && !Catalog->SwingTrail)
    {
        UE_LOG(LogLDContent, Error, TEXT("LD_SWING_FX asset=missing catalog=%s"), ULDCombatVfxCatalog::AssetPath);
    }
}

void ULDImpactFxSubsystem::Deinitialize()
{
    if (LoadHandle.IsValid()) { LoadHandle->CancelHandle(); }
    LoadHandle.Reset();
    if (EarlyHandle.IsValid()) { EarlyHandle->CancelHandle(); }
    EarlyHandle.Reset();
    if (CreationHandle.IsValid()) { CreationHandle->CancelHandle(); }
    CreationHandle.Reset();
    if (SyncLoadWatch.IsValid()) { FCoreDelegates::OnSyncLoadPackage.Remove(SyncLoadWatch); }
    SyncLoadWatch.Reset();
    EndLoadingBoost();
    WarmQueue.Reset();
    WarmNext = 0;
    for (const FWarming& Warmed : Warming) { if (UNiagaraComponent* Effect = Warmed.Effect.Get()) { Effect->DestroyComponent(); } }
    Warming.Reset();
    while (!Live.IsEmpty()) { Release(Live.Num() - 1); }
    while (!Reactions.IsEmpty()) { EndReaction(Reactions.Num() - 1); }
    for (const FFluidWearer& Wearer : Wearers)
    {
        if (UNiagaraComponent* Fluid = Wearer.Fluid.Get()) { Fluid->DestroyComponent(); }
    }
    Wearers.Reset();
    for (const TWeakObjectPtr<UNiagaraComponent>& Warmed : WarmingFluid) { if (UNiagaraComponent* Effect = Warmed.Get()) { Effect->DestroyComponent(); } }
    WarmingFluid.Reset();
    while (!LiveLayers.IsEmpty()) { ReleaseLayer(LiveLayers.Num() - 1); }
    while (!LiveSlices.IsEmpty()) { ReleaseSlice(LiveSlices.Num() - 1); }
    Strikes.Reset();
    while (!LiveGhosts.IsEmpty()) { ReleaseGhost(LiveGhosts.Num() - 1); }
    GhostSlots.Reset();
    GhostPaints.Reset();
    ShellPaints.Reset();
    FreeGhosts.Reset();
    if (IsValid(LayerHost)) { LayerHost->Destroy(); }
    LayerHost = nullptr;
    Slots.Reset();
    SlotKinds.Reset();
    SlotPaints.Reset();
    FreeSlots.Reset();
    BurstSystem = nullptr;
    ZoneSystem = nullptr;
    GeneratedSystems.Reset();
    Catalog = nullptr;
    Super::Deinitialize();
}

TStatId ULDImpactFxSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(ULDImpactFxSubsystem, STATGROUP_Tickables);
}

void ULDImpactFxSubsystem::Track(UNiagaraComponent* Effect, const ULDHumanoidVisualComponent* Source, float AgeSeconds,
    const AActor* OwnerActor)
{
    FLive& Spawned = Live.AddDefaulted_GetRef();
    Spawned.Source = Source;
    Spawned.OwnerActor = OwnerActor;
    Spawned.bBound = Source != nullptr || OwnerActor != nullptr;
    Spawned.Effect = Effect;
    Spawned.InitialAge = FMath::Max(AgeSeconds, 0.f);
    if (Effect->IsActive())
    {
        Spawned.bStarted = true;
        if (Spawned.InitialAge > 0.f) { Effect->AdvanceSimulationByTime(Spawned.InitialAge, 1.f / 60.f); }
    }
}

void ULDImpactFxSubsystem::Kit(const FVector& At, const LDHitVfx::FBurst& Burst, const ULDHumanoidVisualComponent* Source)
{
    if (Source && !Source->CanShowImpact()) { return; }
    if (UNiagaraComponent* Effect = SpawnKit(At, Burst)) { Track(Effect, Source, 0.f); }
}

void ULDImpactFxSubsystem::Kit(const FVector& At, const LDHitVfx::FBurst& Burst, const AActor& Owner)
{
    if (!IsValid(&Owner) || Owner.IsActorBeingDestroyed()) { return; }
    if (UNiagaraComponent* Effect = SpawnKit(At, Burst)) { Track(Effect, nullptr, 0.f, &Owner); }
}

UNiagaraComponent* ULDImpactFxSubsystem::SpawnKit(const FVector& At, const LDHitVfx::FBurst& Burst)
{
    EnsureLoaded(TEXT("SpawnKit"));
    if (!FApp::CanEverRender() || !BurstSystem || Burst.IsEmpty() || At.ContainsNaN()) { return nullptr; }
    MakeRoom();
    UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), BurstSystem, At,
        FRotator::ZeroRotator, FVector(1.f), false, false, ENCPoolMethod::ManualRelease, false);
    if (!Effect)
    {
        UE_LOG(LogLDContent, Warning, TEXT("LD_PARTICLE_KIT spawn=failed"));
        return nullptr;
    }
    const float Count = Catalog ? FMath::Max(Catalog->KitCount, 0.f) : 1.f;
    const float Size = Catalog ? FMath::Max(Catalog->KitSize, 0.f) : 1.f;
    Effect->SetVariableInt(TEXT("User.SparkCount"), FMath::RoundToInt(float(Burst.Sparks) * Count));
    Effect->SetVariableInt(TEXT("User.SmokeCount"), FMath::RoundToInt(float(Burst.Smoke) * Count));
    Effect->SetVariableInt(TEXT("User.ShardCount"), FMath::RoundToInt(float(Burst.Shards) * Count));
    Effect->SetVariableFloat(TEXT("User.Scale"), Burst.Scale * Size);
    Effect->SetVariableFloat(TEXT("User.LifeScale"), Burst.Life);
    Effect->SetVariableFloat(TEXT("User.SpeedScale"), Burst.Speed);
    Effect->SetVariableFloat(TEXT("User.Drag"), Burst.Drag);
    Effect->SetVariableVec3(TEXT("User.Gravity"), Burst.Gravity);
    Effect->SetVariableLinearColor(TEXT("User.SparkColor"), Burst.SparkColour);
    Effect->SetVariableLinearColor(TEXT("User.CoreColor"), Burst.CoreColour);
    Effect->SetVariableLinearColor(TEXT("User.SmokeColor"), Burst.SmokeColour);
    Effect->SetVariableLinearColor(TEXT("User.ShardColor"), Burst.ShardColour);
    Effect->Activate(true);
    return Effect;
}

int32 LDImpactFx::PickEviction(TConstArrayView<FBudgetEntry> Live, EBudget Budget, int32 Cap)
{
    int32 Count = 0;
    for (const FBudgetEntry& Entry : Live) { Count += Budget == EBudget::Count || Entry.Budget == Budget ? 1 : 0; }
    if (Count <= Cap) { return INDEX_NONE; }
    for (const bool bOwnPass : {false, true})
    {
        for (int32 Index = 0; Index < Live.Num(); ++Index)
        {
            const FBudgetEntry& Entry = Live[Index];
            if ((Budget == EBudget::Count || Entry.Budget == Budget) && !Entry.bKept && Entry.bOwn == bOwnPass) { return Index; }
        }
    }
    return INDEX_NONE;
}

int32 LDImpactFx::FireRimFlames(float RimCm, float EffectScale)
{
    if (!FMath::IsFinite(RimCm) || RimCm <= 0.f || !(EffectScale > 0.f)) { return 0; }
    const int32 Full = FMath::Clamp(FMath::RoundToInt32(RimCm / FireRimSpacingCm), FireRimMin, FireRimMax);
    return FMath::Clamp(FMath::RoundToInt32(float(Full) * FMath::Min(EffectScale, 1.f)), 0, Full);
}

namespace LDImpactFxDetail
{
    const FName FireJetSpread(TEXT("User.Spread"));
}

float LDImpactFx::FireCoreSpread(float RadiusCm)
{
    return FMath::IsFinite(RadiusCm) && RadiusCm > 0.f ? FMath::Clamp(FireCoreFill * RadiusCm / LDImpactFx::FireJetReachCm, .1f, 1.f) : 1.f;
}

float LDImpactFx::FireRimSpread(float RadiusCm)
{
    return FMath::IsFinite(RadiusCm) && RadiusCm > 0.f ? FMath::Clamp(FireRimFill * RadiusCm / LDImpactFx::FireJetReachCm, .1f, 1.f) : 1.f;
}

TArray<bool> LDImpactFx::DecorShown(TConstArrayView<FDecorCandidate> Candidates)
{
    TArray<int32> Order;
    for (int32 Index = 0; Index < Candidates.Num(); ++Index) { Order.Add(Index); }
    Order.StableSort([&Candidates](int32 A, int32 B) { return Candidates[A].DistanceSq < Candidates[B].DistanceSq; });
    TArray<bool> Out;
    Out.Init(false, Candidates.Num());
    int32 Flights = 0, Areas = 0;
    TMap<uint8, int32> PerLook;
    for (const int32 Index : Order)
    {
        const FDecorCandidate& Candidate = Candidates[Index];
        if (Candidate.bFlight) { Out[Index] = Flights++ < MaxFlightDecor; continue; }
        int32& OfLook = PerLook.FindOrAdd(Candidate.Look);
        if (Areas < MaxAreaDecor && OfLook < MaxAreaDecorPerLook) { Out[Index] = true; ++Areas; ++OfLook; }
    }
    return Out;
}

TArray<bool> LDImpactFx::GroundDecorShown(TConstArrayView<FGroundDecorCandidate> Candidates)
{
    TArray<int32> Order;
    for (int32 Index = 0; Index < Candidates.Num(); ++Index) { Order.Add(Index); }
    Order.StableSort([&Candidates](int32 A, int32 B)
    {
        if (Candidates[A].bOwn != Candidates[B].bOwn) { return Candidates[A].bOwn; }
        return Candidates[A].DistanceSq < Candidates[B].DistanceSq;
    });
    TArray<bool> Out;
    Out.Init(false, Candidates.Num());
    for (int32 Rank = 0; Rank < Order.Num() && Rank < MaxGroundDecor; ++Rank) { Out[Order[Rank]] = true; }
    return Out;
}

LDImpactFx::FViewVolume LDImpactFx::MakeViewVolume(const FVector& Origin, const FRotator& Rotation, float HorizontalFovDegrees, double Aspect,
    bool bOrtho, float OrthoWidth)
{
    FViewVolume View;
    if (Origin.ContainsNaN() || Rotation.ContainsNaN() || !FMath::IsFinite(Aspect) || Aspect <= 0.) { return View; }
    if (bOrtho ? !(FMath::IsFinite(OrthoWidth) && OrthoWidth > 0.f)
        : !(FMath::IsFinite(HorizontalFovDegrees) && HorizontalFovDegrees > 0.f && HorizontalFovDegrees < 180.f)) { return View; }
    const FRotationMatrix Axes(Rotation);
    View.Origin = Origin;
    View.Forward = Axes.GetScaledAxis(EAxis::X);
    View.Right = Axes.GetScaledAxis(EAxis::Y);
    View.Up = Axes.GetScaledAxis(EAxis::Z);
    View.bOrtho = bOrtho;
    View.HalfX = bOrtho ? .5 * double(OrthoWidth) : FMath::Tan(FMath::DegreesToRadians(.5 * double(HorizontalFovDegrees)));
    View.HalfY = View.HalfX / Aspect;
    View.bValid = true;
    return View;
}

bool LDImpactFx::InView(const FViewVolume& View, const FVector& At, double MarginCm)
{
    if (!View.bValid) { return true; }
    if (At.ContainsNaN()) { return false; }
    const double Margin = FMath::IsFinite(MarginCm) ? FMath::Max(MarginCm, 0.) : 0.;
    const FVector Local = At - View.Origin;
    const double Depth = Local | View.Forward;
    if (Depth < -Margin) { return false; }
    const double X = FMath::Abs(Local | View.Right), Y = FMath::Abs(Local | View.Up);
    if (View.bOrtho) { return X <= View.HalfX + Margin && Y <= View.HalfY + Margin; }
    // Within Margin of the inside of each side plane (through the eye, leaning out by the half angle).
    return X - View.HalfX * Depth <= Margin * FMath::Sqrt(1. + View.HalfX * View.HalfX)
        && Y - View.HalfY * Depth <= Margin * FMath::Sqrt(1. + View.HalfY * View.HalfY);
}

bool LDImpactFx::SpanInView(const FViewVolume& View, const FVector& Start, const FVector& End, double ExtraCm)
{
    if (!View.bValid) { return true; }
    if (Start.ContainsNaN() || End.ContainsNaN()) { return false; }
    const double Margin = ViewMarginCm + (FMath::IsFinite(ExtraCm) ? FMath::Max(ExtraCm, 0.) : 0.);
    const double Length = FVector::Dist(Start, End);
    const int32 Steps = FMath::IsFinite(Length) ? FMath::Clamp(int32(FMath::CeilToDouble(Length / ViewMarginCm)), 1, 16) : 1;
    for (int32 Step = 0; Step <= Steps; ++Step)
    {
        if (InView(View, FMath::Lerp(Start, End, double(Step) / double(Steps)), Margin)) { return true; }
    }
    return false;
}

bool LDImpactFx::CullsOutOfView(LDSliceVfx::EBodyEvent Event)
{
    using EEvent = LDSliceVfx::EBodyEvent;
    switch (Event)
    {
    case EEvent::Overload: case EEvent::MethaneFeet: case EEvent::Ferment: case EEvent::FreezeOrb: case EEvent::FreezeIce:
    case EEvent::MeltHail: case EEvent::MeltMeteor:
    case EEvent::LevelUp: case EEvent::PlayerSpawn: case EEvent::PlayerDash: case EEvent::PlayerCharge: case EEvent::PlayerWallImpact:
    case EEvent::SkillProjectileFlight: case EEvent::Count:
        return false;
    default:
        return true;
    }
}

TArray<bool> LDImpactFx::HeroFluidShown(TConstArrayView<FHeroCandidate> Candidates)
{
    TArray<bool> Out;
    Out.Init(false, Candidates.Num());
    TArray<int32> Others;
    for (int32 Index = 0; Index < Candidates.Num(); ++Index)
    {
        if (!Candidates[Index].bInView) { continue; }
        if (Candidates[Index].bOwn) { Out[Index] = true; }
        else { Others.Add(Index); }
    }
    const auto Rank = [&Candidates](int32 Index)
    {
        const FHeroCandidate& Candidate = Candidates[Index];
        const double Distance = FMath::IsFinite(Candidate.Distance) ? FMath::Max(Candidate.Distance, 0.) : TNumericLimits<double>::Max();
        return Candidate.bHero ? FMath::Max(Distance - HeroStickCm, 0.) : Distance;
    };
    Others.StableSort([&Rank](int32 A, int32 B) { return Rank(A) < Rank(B); });
    for (int32 Slot = 0; Slot < Others.Num() && Slot < HeroFluidOthers; ++Slot) { Out[Others[Slot]] = true; }
    return Out;
}

TArray<bool> LDImpactFx::EffectLightsShown(TConstArrayView<FLightCandidate> Candidates)
{
    TArray<int32> Order;
    for (int32 Index = 0; Index < Candidates.Num(); ++Index) { Order.Add(Index); }
    const auto Rank = [&Candidates](int32 Index)
    {
        const FLightCandidate& Candidate = Candidates[Index];
        const double Distance = FMath::IsFinite(Candidate.Distance) ? FMath::Max(Candidate.Distance, 0.) : TNumericLimits<double>::Max();
        return Candidate.bLit ? FMath::Max(Distance - HeroStickCm, 0.) : Distance;
    };
    Order.StableSort([&Candidates, &Rank](int32 A, int32 B)
    {
        if (Candidates[A].bOwn != Candidates[B].bOwn) { return Candidates[A].bOwn; }
        return Rank(A) < Rank(B);
    });
    TArray<bool> Out;
    Out.Init(false, Candidates.Num());
    for (int32 Slot = 0; Slot < Order.Num() && Slot < MaxEffectLights; ++Slot) { Out[Order[Slot]] = true; }
    return Out;
}

int32 LDImpactFx::FindDuplicateBurst(TConstArrayView<FReactionBurst> Live, const FReactionBurst& Arrived)
{
    for (int32 Index = 0; Index < Live.Num(); ++Index)
    {
        const FReactionBurst& Shown = Live[Index];
        if (Shown.Reaction == Arrived.Reaction && Shown.Part == Arrived.Part
            && FMath::Abs(Arrived.StartedAt - Shown.StartedAt) <= ReactionMergeSeconds + 1.e-9
            && FVector::DistSquared(Shown.At, Arrived.At) <= FMath::Square(ReactionMergeCm)) { return Index; }
    }
    return INDEX_NONE;
}

int32 LDImpactFx::PickReactionDrop(TConstArrayView<FReactionBurst> Live, const FReactionBurst& Arrived)
{
    if (Live.Num() < MaxReactionBursts) { return INDEX_NONE; }
    const auto GoesBefore = [](const FReactionBurst& A, const FReactionBurst& B)
    {
        if (A.bPriority != B.bPriority) { return !A.bPriority; }
        if (A.bInView != B.bInView) { return !A.bInView; }
        if (A.DistanceSq != B.DistanceSq) { return A.DistanceSq > B.DistanceSq; }
        return A.StartedAt < B.StartedAt;
    };
    int32 Pick = Live.Num();
    for (int32 Index = 0; Index < Live.Num(); ++Index)
    {
        if (GoesBefore(Live[Index], Pick == Live.Num() ? Arrived : Live[Pick])) { Pick = Index; }
    }
    return Pick;
}

TArray<LDImpactFx::FBudgetEntry> ULDImpactFxSubsystem::BudgetEntries(TArray<int32>& OutIndex) const
{
    TArray<LDImpactFx::FBudgetEntry> Entries;
    OutIndex.Reset();
    for (int32 Index = 0; Index < Live.Num(); ++Index)
    {
        if (Live[Index].Ground != 0)
        {
            // P3-F: a shown ground interior takes its place in the whole pool (MakeRoom) and is never evicted; the trimmed
            // ones (TrimGroundDecor) cost nothing.
            if (Live[Index].bGroundTrimmed) { continue; }
            LDImpactFx::FBudgetEntry& Ground = Entries.AddDefaulted_GetRef();
            Ground.Budget = LDImpactFx::EBudget::Count;
            Ground.bOwn = Live[Index].bOwn;
            Ground.bKept = true;
            OutIndex.Add(Index);
            continue;
        }
        LDImpactFx::FBudgetEntry& Entry = Entries.AddDefaulted_GetRef();
        Entry.Budget = Live[Index].bTelegraph ? LDImpactFx::EBudget::Telegraph : Live[Index].Budget;
        Entry.bOwn = Live[Index].bOwn;
        // A warning's danger layer stays however full the pool is.
        Entry.bKept = Live[Index].bFreezeOrb || (Live[Index].bTelegraph && !Live[Index].bDecor);
        OutIndex.Add(Index);
    }
    return Entries;
}

void ULDImpactFxSubsystem::TrimGroundDecor()
{
    TArray<int32> Grounds;
    TArray<LDImpactFx::FGroundDecorCandidate> Candidates;
    const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    const APlayerCameraManager* Camera = Viewer ? Viewer->PlayerCameraManager.Get() : nullptr;
    const FVector Eye = Camera ? Camera->GetCameraLocation() : FVector::ZeroVector;
    for (int32 Index = 0; Index < Live.Num(); ++Index)
    {
        const FLive& Entry = Live[Index];
        if (Entry.Ground == 0 || !Entry.Effect.IsValid()) { continue; }
        Grounds.Add(Index);
        Candidates.Add({Entry.bOwn, FVector::DistSquared2D(Entry.GroundCentre, Eye)});
    }
    if (Grounds.IsEmpty()) { return; }
    const TArray<bool> Keep = LDImpactFx::GroundDecorShown(Candidates);
    for (int32 Slot = 0; Slot < Grounds.Num(); ++Slot)
    {
        FLive& Ground = Live[Grounds[Slot]];
        const bool bTrim = !Keep[Slot];
        if (Ground.bGroundTrimmed == bTrim) { continue; }
        Ground.bGroundTrimmed = bTrim;
        UNiagaraComponent* Effect = Ground.Effect.Get();
        Effect->SetPaused(bTrim);
        Effect->SetVisibility(!bTrim);
    }
}

void ULDImpactFxSubsystem::MakeRoom()
{
    // Room for one more short effect under the whole pool's cap.
    TArray<int32> Index;
    const TArray<LDImpactFx::FBudgetEntry> Entries = BudgetEntries(Index);
    if (const int32 Pick = LDImpactFx::PickEviction(Entries, LDImpactFx::EBudget::Count, LDImpactFx::MaxBursts - 1); Pick != INDEX_NONE)
    { Release(Index[Pick]); }
}

void ULDImpactFxSubsystem::EnforceBudget(LDImpactFx::EBudget Budget)
{
    for (;;)
    {
        TArray<int32> Index;
        const TArray<LDImpactFx::FBudgetEntry> Entries = BudgetEntries(Index);
        const int32 Pick = LDImpactFx::PickEviction(Entries, Budget, LDImpactFx::BudgetCap[int32(Budget)]);
        if (Pick == INDEX_NONE) { return; }
        Release(Index[Pick]);
    }
}

void ULDImpactFxSubsystem::EndReleases(const ULDHumanoidVisualComponent& Source)
{
    for (int32 Index = Live.Num() - 1; Index >= 0; --Index)
    {
        if (Live[Index].Budget == LDImpactFx::EBudget::Release && !Live[Index].bTelegraph && Live[Index].Source.Get() == &Source) { Release(Index); }
    }
}

void ULDImpactFxSubsystem::Release(int32 Index)
{
    if (UNiagaraComponent* Effect = Live[Index].Effect.Get())
    {
        // A trimmed ground interior goes back to the pool unpaused and visible, as the next user expects it.
        if (Live[Index].bGroundTrimmed)
        {
            Effect->SetPaused(false);
            Effect->SetVisibility(true);
        }
        Effect->DeactivateImmediate();
        if (Effect->PoolingMethod == ENCPoolMethod::ManualRelease) { Effect->ReleaseToPool(); }
        else { Effect->DestroyComponent(); }
    }
    Live.RemoveAt(Index, EAllowShrinking::No);
}

void ULDImpactFxSubsystem::ClearFor(const ULDHumanoidVisualComponent& Source)
{
    for (int32 Index = Live.Num() - 1; Index >= 0; --Index)
    {
        if (Live[Index].Source.Get() == &Source) { Release(Index); }
    }
    for (int32 Index = LiveLayers.Num() - 1; Index >= 0; --Index)
    {
        if (LiveLayers[Index].bBound && LiveLayers[Index].Source.Get() == &Source) { ReleaseLayer(Index); }
    }
    for (int32 Index = LiveSlices.Num() - 1; Index >= 0; --Index)
    {
        if (LiveSlices[Index].bBound && LiveSlices[Index].Source.Get() == &Source) { ReleaseSlice(Index); }
    }
    for (int32 Index = LiveGhosts.Num() - 1; Index >= 0; --Index)
    {
        if (LiveGhosts[Index].Owner.Get() == &Source) { ReleaseGhost(Index); }
    }
    // A hidden or fallen body's strikes no longer give a later hit its tier.
    Strikes.RemoveAll([&Source](const FStrike& Strike) { return Strike.Source.Get() == &Source; });
}

void ULDImpactFxSubsystem::Ghost(const USkeletalMeshComponent& Source, const LDHitVfx::FGhosts& Ghosts, const ULDHumanoidVisualComponent& Owner)
{
    if (!Owner.CanShowImpact()) { return; }
    const int32 Slot = TakeGhostSlot(Source, Ghosts);
    if (Slot == INDEX_NONE) { return; }
    FLiveGhost& Added = LiveGhosts.AddDefaulted_GetRef();
    Added.Owner = &Owner;
    Added.Source = &Source;
    Added.Slot = Slot;
    Added.Look = Ghosts;
}

void ULDImpactFxSubsystem::FogSilhouette(const USkeletalMeshComponent& Source, const LDHitVfx::FGhosts& Look, const FVector& Drift)
{
    const int32 Slot = TakeGhostSlot(Source, Look);
    if (Slot == INDEX_NONE) { return; }
    FLiveGhost& Added = LiveGhosts.AddDefaulted_GetRef();
    Added.Slot = Slot;
    Added.Look = Look;
    Added.bFree = true;
    Added.From = Source.GetComponentLocation();
    Added.Drift = Drift.ContainsNaN() ? FVector::ZeroVector : Drift;
}

int32 ULDImpactFxSubsystem::TakeGhostSlot(const USkeletalMeshComponent& Source, const LDHitVfx::FGhosts& Ghosts)
{
    EnsureLoaded(TEXT("TakeGhostSlot"));
    if (!FApp::CanEverRender() || !Ghosts.bShow || !Source.GetSkinnedAsset() || !LoadLayerAssets()) { return INDEX_NONE; }
    if (LiveGhosts.Num() >= MaxGhosts) { ReleaseGhost(0); }
    int32 Slot = INDEX_NONE;
    if (!FreeGhosts.IsEmpty()) { Slot = FreeGhosts.Pop(EAllowShrinking::No); }
    else { Slot = AddGhostSlot(); }
    UPoseableMeshComponent* Copy = GhostSlots[Slot];
    UMaterialInstanceDynamic* Paint = PaintOf(Slot, Ghosts.bShell);
    if (!IsValid(Copy) || !Paint) { return INDEX_NONE; }
    if (Copy->GetSkinnedAsset() != Source.GetSkinnedAsset()) { Copy->SetSkinnedAssetAndUpdate(Source.GetSkinnedAsset()); }
    for (int32 Index = 0; Index < Copy->GetNumMaterials(); ++Index) { Copy->SetMaterial(Index, Paint); }
    Copy->SetWorldTransform(Source.GetComponentTransform());
    // The engine reads the source pose only; its parameter is not const.
    Copy->CopyPoseFromSkeletalComponent(const_cast<USkeletalMeshComponent*>(&Source));
    Paint->SetVectorParameterValue(LDHitVfx::GlowParameter, Ghosts.Glow);
    Paint->SetScalarParameterValue(LDHitVfx::FadeParameter, LDHitVfx::GhostFade(Ghosts, 0.f));
    Copy->SetHiddenInGame(false);
    Copy->SetComponentTickEnabled(true);
    return Slot;
}

UMaterialInstanceDynamic* ULDImpactFxSubsystem::MakeLayerPaint(UObject& Outer, LDHitVfx::EMask Mask)
{
    EnsureLoaded(TEXT("MakeLayerPaint"));
    if (!LoadLayerAssets() || !LayerMaterial || !Masks.IsValidIndex(int32(Mask)) || !Masks[int32(Mask)]) { return nullptr; }
    UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(LayerMaterial, &Outer);
    if (Paint) { Paint->SetTextureParameterValue(LDHitVfx::MaskParameter, Masks[int32(Mask)]); }
    return Paint;
}

UStaticMesh* ULDImpactFxSubsystem::LayerPlane()
{
    EnsureLoaded(TEXT("LayerPlane"));
    return LoadLayerAssets() ? PlaneMesh.Get() : nullptr;
}

void ULDImpactFxSubsystem::ReleaseGhost(int32 Index)
{
    const int32 Slot = LiveGhosts[Index].Slot;
    if (GhostSlots.IsValidIndex(Slot) && IsValid(GhostSlots[Slot]))
    {
        GhostSlots[Slot]->SetHiddenInGame(true);
        GhostSlots[Slot]->SetComponentTickEnabled(false);
        FreeGhosts.Add(Slot);
    }
    LiveGhosts.RemoveAt(Index, EAllowShrinking::No);
}

void ULDImpactFxSubsystem::LoadContent()
{
    if (bContentTried) { return; }
    bContentTried = true;
    FString Error;
    if (!LDDemoEntry::LoadRuntimeContent(Content, Error))
    {
        Content.Reset();
        UE_LOG(LogLDContent, Error, TEXT("LD_IMPACT_FX content=unavailable %s"), *Error);
    }
}

void ULDImpactFxSubsystem::ApplyZone(UNiagaraComponent& Effect, const LDHitVfx::FZone& Zone, float RadiusCm, const FVector& Velocity)
{
    Effect.SetVariableFloat(TEXT("User.Radius"), RadiusCm);
    Effect.SetVariableVec3(TEXT("User.Velocity"), Velocity);
    Effect.SetVariableFloat(TEXT("User.Lifetime"), Zone.Lifetime);
    Effect.SetVariableFloat(TEXT("User.SparkRate"), Zone.Rate);
    Effect.SetVariableFloat(TEXT("User.Scale"), Zone.Scale);
    Effect.SetVariableLinearColor(TEXT("User.Colour"), Zone.Colour);
}

void ULDImpactFxSubsystem::ClearForActor(const AActor& Owner)
{
    for (int32 Index = Live.Num() - 1; Index >= 0; --Index)
    {
        if (Live[Index].OwnerActor.Get() == &Owner) { Release(Index); }
    }
    for (int32 Index = LiveSlices.Num() - 1; Index >= 0; --Index)
    {
        if (LiveSlices[Index].OwnerActor.Get() == &Owner) { ReleaseSlice(Index); }
    }
}

bool ULDImpactFxSubsystem::LoadLayerAssets()
{
    if (bLayerAssetsTried) { return bLayerAssetsReady; }
    bLayerAssetsTried = true;
    auto LoadPackage = [](const FString& Package) -> UObject*
    { return LoadObject<UObject>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package))); };
    PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    LayerMaterial = Cast<UMaterialInterface>(LoadPackage(LDHitVfx::LayerMaterial));
    ShellMaterial = Cast<UMaterialInterface>(LoadPackage(LDHitVfx::ShellMaterial));
    GhostMaterial = Cast<UMaterialInterface>(LoadPackage(LDHitVfx::GhostMaterial));
    Masks.Reset();
    FString Missing;
    for (int32 Mask = 0; Mask < int32(LDHitVfx::EMask::Count); ++Mask)
    {
        const FString Package = LDHitVfx::TexturePackage(LDHitVfx::MaskId(LDHitVfx::EMask(Mask)));
        UTexture2D* Texture = Cast<UTexture2D>(LoadPackage(Package));
        if (!Texture) { Missing += Package + TEXT(" "); }
        Masks.Add(Texture);
    }
    ScreenEdge = Masks[int32(LDHitVfx::EMask::ScreenEdge)];
    if (!PlaneMesh || !SphereMesh) { Missing += TEXT("/Engine/BasicShapes "); }
    if (!LayerMaterial) { Missing += FString(LDHitVfx::LayerMaterial) + TEXT(" "); }
    if (!ShellMaterial) { Missing += FString(LDHitVfx::ShellMaterial) + TEXT(" "); }
    if (!GhostMaterial) { Missing += FString(LDHitVfx::GhostMaterial) + TEXT(" "); }
    if (!Missing.IsEmpty())
    {
        UE_LOG(LogLDContent, Error, TEXT("LD_HIT_LAYERS asset=missing %s(run Scripts\\ImportDemoArt.ps1 -Mode ImportVFX)"), *Missing);
        return false;
    }
    FActorSpawnParameters Parameters;
    Parameters.ObjectFlags |= RF_Transient;
    Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    LayerHost = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Parameters);
    if (!LayerHost)
    {
        UE_LOG(LogLDContent, Error, TEXT("LD_HIT_LAYERS host=spawn_failed"));
        return false;
    }
    LayerHost->SetActorEnableCollision(false);
    bLayerAssetsReady = true;
    return true;
}

void ULDImpactFxSubsystem::Configure(int32 Slot, uint8 Kind)
{
    UStaticMeshComponent& Mesh = *Slots[Slot];
    UStaticMesh* Shape = Kind == SlotPlane ? PlaneMesh.Get() : Kind == SlotShell ? SphereMesh.Get() : Kind == SlotQuad ? SliceQuad.Get()
        : SlashMeshes.IsValidIndex(Kind - SlotSlash) ? SlashMeshes[Kind - SlotSlash].Get() : nullptr;
    const int32 Family = Kind == SlotPlane ? 0 : Kind == SlotShell ? 1 : 2;
    UMaterialInterface* Paint = Family == 0 ? LayerMaterial.Get() : Family == 1 ? ShellMaterial.Get() : SliceMaterial.Get();
    Mesh.SetStaticMesh(Shape);
    if (SlotPaints.Num() < (Slot + 1) * PaintFamilies) { SlotPaints.SetNum((Slot + 1) * PaintFamilies); }
    TObjectPtr<UMaterialInstanceDynamic>& Kept = SlotPaints[Slot * PaintFamilies + Family];
    if (Kept && Kept->Parent == Paint) { Mesh.SetMaterial(0, Kept); }
    else { Kept = Mesh.CreateDynamicMaterialInstance(0, Paint); }
}

int32 ULDImpactFxSubsystem::TakeSlot(uint8 Kind)
{
    // An idle slot of the same kind first; then an idle slot of another kind, re-meshed, so the pool never holds
    // more than MaxLayers components whatever the mix of effects.
    int32 Other = INDEX_NONE;
    for (int32 Index = FreeSlots.Num() - 1; Index >= 0; --Index)
    {
        const int32 Slot = FreeSlots[Index];
        if (!IsValid(Slots[Slot])) { continue; }
        if (SlotKinds[Slot] == Kind)
        {
            FreeSlots.RemoveAtSwap(Index, EAllowShrinking::No);
            return Slot;
        }
        if (Other == INDEX_NONE) { Other = Index; }
    }
    if (Other != INDEX_NONE && Slots.Num() >= MaxLayers)
    {
        const int32 Slot = FreeSlots[Other];
        FreeSlots.RemoveAtSwap(Other, EAllowShrinking::No);
        Configure(Slot, Kind);
        SlotKinds[Slot] = Kind;
        return Slot;
    }
    auto* Mesh = NewObject<UStaticMeshComponent>(LayerHost, NAME_None, RF_Transient);
    Mesh->SetMobility(EComponentMobility::Movable);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetCastShadow(false);
    Mesh->bReceivesDecals = false;
    Mesh->SetUsingAbsoluteLocation(true);
    Mesh->SetUsingAbsoluteRotation(true);
    Mesh->SetUsingAbsoluteScale(true);
    Mesh->SetHiddenInGame(true);
    Mesh->RegisterComponent();
    const int32 Slot = Slots.Add(Mesh);
    SlotKinds.Add(Kind);
    Configure(Slot, Kind);
    return Slot;
}

void ULDImpactFxSubsystem::Layers(const ULDHumanoidVisualComponent* Source, const FVector& Chest, const FVector& Feet,
    const LDHitVfx::FRecipe& Recipe, float AgeSeconds)
{
    EnsureLoaded(TEXT("Layers"));
    if (!FApp::CanEverRender() || Recipe.Layers.IsEmpty() || Chest.ContainsNaN() || Feet.ContainsNaN() || !FMath::IsFinite(AgeSeconds)
        || (Source && !Source->CanShowImpact()) || !LoadLayerAssets())
    { return; }
    for (const LDHitVfx::FLayer& Layer : Recipe.Layers)
    {
        if (LiveLayers.Num() + LiveSlices.Num() >= MaxLayers) { LiveLayers.IsEmpty() ? ReleaseSlice(0) : ReleaseLayer(0); }
        const int32 Slot = TakeSlot(Layer.Place == LDHitVfx::EPlace::Shell ? SlotShell : SlotPlane);
        UStaticMeshComponent* Mesh = Slots[Slot];
        if (auto* Paint = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
        {
            Paint->SetTextureParameterValue(LDHitVfx::MaskParameter, Masks[int32(Layer.Mask)]);
            Paint->SetVectorParameterValue(LDHitVfx::GlowParameter, Layer.Glow);
            Paint->SetVectorParameterValue(LDHitVfx::InkParameter, Layer.Ink);
        }
        // Sprites draw after the ground marks and the shell so the flash stays on top.
        Mesh->SetTranslucentSortPriority(Layer.Place == LDHitVfx::EPlace::Ground ? 1 : Layer.Place == LDHitVfx::EPlace::Shell ? 2 : 3);
        FLiveLayer& Added = LiveLayers.AddDefaulted_GetRef();
        Added.Source = Source;
        Added.bBound = Source != nullptr;
        Added.Slot = Slot;
        Added.Layer = Layer;
        Added.Age = FMath::Max(AgeSeconds, 0.f);
        Added.At = Chest;
        if (Layer.Place == LDHitVfx::EPlace::Ground)
        {
            // Lay the mark on the supporting surface under the feet (slopes included), lifted along its normal.
            FHitResult Ground;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(LDHitLayerGround), false);
            Query.bTraceComplex = false;
            const bool bGround = GetWorld()->LineTraceSingleByObjectType(Ground, Feet + FVector(0, 0, 60.f), Feet - FVector(0, 0, 120.f),
                FCollisionObjectQueryParams(ECC_WorldStatic), Query);
            Added.Normal = bGround && Ground.ImpactNormal.Z > .3f ? FVector(Ground.ImpactNormal) : FVector::UpVector;
            Added.At = (bGround ? FVector(Ground.ImpactPoint) : Feet) + Added.Normal * 2.f;
        }
        PlaceLayer(Added, LDHitVfx::Brightness(Layer, Added.Age));
    }
}

void ULDImpactFxSubsystem::PlaceLayer(FLiveLayer& Shown, float Brightness)
{
    UStaticMeshComponent* Mesh = Slots.IsValidIndex(Shown.Slot) ? Slots[Shown.Slot].Get() : nullptr;
    if (!Mesh) { return; }
    const bool bVisible = Brightness > .002f;
    Mesh->SetHiddenInGame(!bVisible);
    if (!bVisible) { return; }
    if (auto* Paint = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0))) { Paint->SetScalarParameterValue(LDHitVfx::FadeParameter, Brightness); }
    const LDHitVfx::FLayer& Layer = Shown.Layer;
    float Size = Layer.SizeCm * LDHitVfx::ScaleAt(Layer, Shown.Age);
    const float Spin = FMath::DegreesToRadians(Layer.SpinDegPerSec * Shown.Age);
    const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    const APlayerCameraManager* Camera = Viewer ? Viewer->PlayerCameraManager.Get() : nullptr;
    FVector Location = Shown.At;
    FQuat Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Shown.Normal) * FQuat(FVector::UpVector, Spin);
    FVector Scale = Layer.Place == LDHitVfx::EPlace::Shell ? FVector(Size / 100.f) : FVector(Size / 100.f, Size / 100.f, 1.f);
    if ((Layer.Place == LDHitVfx::EPlace::Sprite || Layer.Place == LDHitVfx::EPlace::Upright) && Camera)
    {
        const FVector Eye = Camera->GetCameraLocation();
        const FVector ToEye = (Eye - Shown.At).GetSafeNormal();
        if (!ToEye.IsNearlyZero())
        {
            // Pulled towards the camera so the flash draws over the body it strikes.
            Location = Shown.At + ToEye * 35.f;
            if (Layer.Place == LDHitVfx::EPlace::Sprite)
            {
                Size *= LDHitVfx::SpriteCompensation(FVector::Dist(Eye, Location), Camera->GetFOVAngle());
                Scale = FVector(Size / 100.f, Size / 100.f, 1.f);
                Rotation = FRotationMatrix::MakeFromZ(ToEye).ToQuat() * FQuat(FVector::UpVector, Spin);
            }
            else
            {
                // The strike stands upright: the texture's height runs along the plane's X, turned to world up.
                Rotation = FRotationMatrix::MakeFromZX(ToEye, FVector::UpVector).ToQuat();
                Scale = FVector(Size * 4.f / 100.f, Size / 100.f, 1.f);
                Location += FVector(0, 0, Size * 1.2f);
            }
        }
    }
    Mesh->SetWorldLocationAndRotation(Location, Rotation);
    Mesh->SetWorldScale3D(Scale);
}

void ULDImpactFxSubsystem::ReleaseLayer(int32 Index)
{
    const int32 Slot = LiveLayers[Index].Slot;
    if (Slots.IsValidIndex(Slot) && IsValid(Slots[Slot]))
    {
        Slots[Slot]->SetHiddenInGame(true);
        FreeSlots.Add(Slot);
    }
    LiveLayers.RemoveAt(Index, EAllowShrinking::No);
}

void ULDImpactFxSubsystem::FlashScreen(const LDHitVfx::FScreenFlash& InFlash)
{
    EnsureLoaded(TEXT("FlashScreen"));
    if (InFlash.Seconds <= 0.f || !GetWorld()) { return; }
    if (FlashAt >= 0. && !LDHitVfx::ScreenFlashReplaces(Flash, float(GetWorld()->GetRealTimeSeconds() - FlashAt), InFlash)) { return; }
    // The edge mask may be needed before any visible hit has loaded the layer assets.
    LoadLayerAssets();
    Flash = InFlash;
    FlashAt = GetWorld()->GetRealTimeSeconds();
}

float ULDImpactFxSubsystem::ScreenFlashAlpha(FLinearColor& OutColour) const
{
    if (FlashAt < 0. || !GetWorld()) { return 0.f; }
    OutColour = Flash.Colour;
    return LDHitVfx::ScreenFlashAlpha(Flash, float(GetWorld()->GetRealTimeSeconds() - FlashAt));
}

float ULDImpactFxSubsystem::ScreenFringe() const
{
    FLinearColor Colour;
    return Flash.Colour.A > 0.f ? Flash.Fringe * ScreenFlashAlpha(Colour) / Flash.Colour.A : 0.f;
}

void ULDImpactFxSubsystem::Tick(float DeltaTime)
{
    const float Step = FMath::IsFinite(DeltaTime) ? FMath::Max(DeltaTime, 0.f) : 0.f;
    if (!Warming.IsEmpty())
    {
        // Each warm-up instance plays LDImpactFx::WarmPlaySeconds after its spawn, then goes.
        WarmSeconds += Step;
        int32 Done = 0;
        while (Done < Warming.Num() && WarmSeconds - Warming[Done].At >= LDImpactFx::WarmPlaySeconds)
        {
            if (UNiagaraComponent* Warmed = Warming[Done].Effect.Get()) { Warmed->DestroyComponent(); }
            ++Done;
        }
        if (Done) { Warming.RemoveAt(0, Done, EAllowShrinking::No); }
    }
    if (bAssetsLoaded && WarmNext < WarmQueue.Num()) { StepWarmUp(LDImpactFx::WarmStepBudgetSeconds); }
    // The fluid warm-ups run until their systems are ready and their GPU grids have ticked a few frames (the PSOs of a Grid3D
    // pass compile on its first dispatches), at most FluidWarmMaxFrames.
    const auto FluidReady = [this]()
    {
        for (const TWeakObjectPtr<UNiagaraComponent>& Effect : WarmingFluid)
        {
            const UNiagaraComponent* Warmed = Effect.Get();
            if (Warmed && Warmed->GetAsset() && !Warmed->GetAsset()->IsReadyToRun()) { return false; }
        }
        return true;
    };
    if (!WarmingFluid.IsEmpty() && GFrameCounter > WarmFluidFrame + FluidWarmMinFrames
        && (FluidReady() || GFrameCounter > WarmFluidFrame + FluidWarmMaxFrames))
    {
        for (const TWeakObjectPtr<UNiagaraComponent>& Effect : WarmingFluid) { if (UNiagaraComponent* Warmed = Effect.Get()) { Warmed->DestroyComponent(); } }
        WarmingFluid.Reset();
    }
    UpdateWearers();
    BudgetEffectLights();
    PruneReactions();
    // Fields due to reach for the bodies in them; their hops are spawned after this pass, which they would reorder.
    TArray<TWeakObjectPtr<UNiagaraComponent>, TInlineAllocator<4>> Biting;
    TArray<FVector, TInlineAllocator<2>> FreezeFeet;
    TrimGroundDecor();
    for (int32 Index = Live.Num() - 1; Index >= 0; --Index)
    {
        FLive& Burst = Live[Index];
        const ULDHumanoidVisualComponent* Source = Burst.Source.Get();
        const AActor* OwnerActor = Burst.OwnerActor.Get();
        UNiagaraComponent* Effect = Burst.Effect.Get();
        const bool bOwnerGone = Burst.bBound && (Burst.OwnerActor.IsExplicitlyNull()
            ? (!Source || !Source->CanShowImpact()) : (!OwnerActor || OwnerActor->IsActorBeingDestroyed()));
        if (bOwnerGone || !Effect)
        {
            Release(Index);
            continue;
        }
        if (Burst.bFreezeOrb)
        {
            Effect->SetCustomPrimitiveDataVector3(28, Effect->GetComponentLocation());
        }
        if (!Burst.bStarted)
        {
            Burst.WaitingSeconds += Step;
            if (Effect->IsActive())
            {
                Burst.bStarted = true;
                Effect->AdvanceSimulationByTime(Burst.InitialAge + Burst.WaitingSeconds, 1.f / 60.f);
            }
            else if (Burst.WaitingSeconds >= LDImpactFxDetail::MaxWaitSeconds)
            {
                UE_LOG(LogLDContent, Warning, TEXT("LD_IMPACT_FX activation=timed_out catalog=%s"), ULDCombatVfxCatalog::AssetPath);
                Release(Index);
            }
        }
        else if (Effect->IsComplete())
        {
            if (Burst.bFreezeOrb && Source)
            {
                FVector Foot, Top;
                double Radius;
                if (Source->PresentedPickVolume(Foot, Top, Radius)) { FreezeFeet.Add(Foot); }
            }
            Release(Index);
        }
        else
        {
            Burst.Age += Step;
            if (Burst.StopAfter >= 0.f && Burst.Age + Burst.InitialAge >= Burst.StopAfter && Effect->IsActive()) { Effect->Deactivate(); }
            if (IsField(Effect) && !Burst.bGroundTrimmed && Burst.Age >= Burst.NextBite && Effect->IsActive())
            {
                // Others' fields reach less often (decoration).
                const float Focus = Effect->GetOverrideParameters().GetParameterValue<float>(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Focus")));
                Burst.NextBite = Burst.Age + (Focus > .5f ? .4f : .8f);
                Biting.Add(Effect);
            }
        }
    }
    for (const FVector& Foot : FreezeFeet) { PlayBodyEvent(LDSliceVfx::EBodyEvent::FreezeIce, Foot); }
    for (const TWeakObjectPtr<UNiagaraComponent>& Field : Biting) { if (const UNiagaraComponent* Shown = Field.Get()) { Bite(*Shown); } }
    for (int32 Index = LiveLayers.Num() - 1; Index >= 0; --Index)
    {
        FLiveLayer& Shown = LiveLayers[Index];
        const ULDHumanoidVisualComponent* Source = Shown.Source.Get();
        Shown.Age += Step;
        if ((Shown.bBound && (!Source || !Source->CanShowImpact())) || Shown.Age >= Shown.Layer.DelaySeconds + Shown.Layer.Seconds)
        {
            ReleaseLayer(Index);
            continue;
        }
        PlaceLayer(Shown, LDHitVfx::Brightness(Shown.Layer, Shown.Age));
    }
    for (int32 Index = LiveSlices.Num() - 1; Index >= 0; --Index)
    {
        FLiveSlice& Shown = LiveSlices[Index];
        Shown.Age += Step;
        const ULDHumanoidVisualComponent* Source = Shown.Source.Get();
        const bool bGone = Shown.bBound && (Shown.OwnerActor.IsExplicitlyNull() ? (!Source || !Source->CanShowImpact())
            : (!Shown.OwnerActor.IsValid() || Shown.OwnerActor->IsActorBeingDestroyed()));
        if (bGone || LDSliceVfx::IsOver(Shown.Layer, Shown.Age))
        {
            ReleaseSlice(Index);
            continue;
        }
        PlaceSlice(Shown);
    }
    for (int32 Index = LiveGhosts.Num() - 1; Index >= 0; --Index)
    {
        FLiveGhost& Ghost = LiveGhosts[Index];
        const ULDHumanoidVisualComponent* Owner = Ghost.Owner.Get();
        Ghost.Age += Step;
        const float Fade = LDHitVfx::GhostFade(Ghost.Look, Ghost.Age);
        if ((!Ghost.bFree && (!Owner || !Owner->CanShowImpact())) || Fade <= 0.f)
        {
            ReleaseGhost(Index);
            continue;
        }
        if (UMaterialInstanceDynamic* Paint = PaintOf(Ghost.Slot, Ghost.Look.bShell)) { Paint->SetScalarParameterValue(LDHitVfx::FadeParameter, Fade); }
        if (Ghost.bFree)
        {
            if (GhostSlots.IsValidIndex(Ghost.Slot) && IsValid(GhostSlots[Ghost.Slot]))
            { GhostSlots[Ghost.Slot]->SetWorldLocation(Ghost.From + Ghost.Drift * double(Ghost.Age)); }
            continue;
        }
        const USkeletalMeshComponent* Body = Ghost.Look.bShell ? Ghost.Source.Get() : nullptr;
        if (Body && GhostSlots.IsValidIndex(Ghost.Slot) && IsValid(GhostSlots[Ghost.Slot]))
        {
            GhostSlots[Ghost.Slot]->SetWorldTransform(Body->GetComponentTransform());
            // The engine reads the source pose only; its parameter is not const.
            GhostSlots[Ghost.Slot]->CopyPoseFromSkeletalComponent(const_cast<USkeletalMeshComponent*>(Body));
        }
    }
}

UMaterialInstanceDynamic* ULDImpactFxSubsystem::PaintOf(int32 Slot, bool bShell)
{
    if (!bShell) { return GhostPaints.IsValidIndex(Slot) ? GhostPaints[Slot].Get() : nullptr; }
    if (!BodyGlowMaterial || Slot < 0) { return nullptr; }
    if (ShellPaints.Num() <= Slot) { ShellPaints.SetNum(Slot + 1); }
    if (!ShellPaints[Slot]) { ShellPaints[Slot] = UMaterialInstanceDynamic::Create(BodyGlowMaterial, this); }
    return ShellPaints[Slot];
}

LDHitVfx::FLayerTuning ULDImpactFxSubsystem::LayerTuning() const
{
    EnsureLoaded(TEXT("LayerTuning"));
    return LDHitVfx::TuningOf(LDHitFeel::Read(), Catalog ? Catalog->LayerSize : 1.f, Catalog ? Catalog->LayerSeconds : 1.f,
        Catalog ? Catalog->LayerGlow : 1.f);
}

float ULDImpactFxSubsystem::LocalEffectScale() const
{
    // The world's own controller list: a world without a game instance (a test fixture) has no engine world context.
    const UWorld* World = GetWorld();
    if (!World) { return 1.f; }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        const ALDPlayerController* Local = Cast<ALDPlayerController>(It->Get());
        if (Local && Local->IsLocalController()) { return Local->Controls && Local->Controls->bReduceCombatEffects ? .45f : 1.f; }
    }
    return 1.f;
}

UNiagaraComponent* ULDImpactFxSubsystem::ShowEffect(USceneComponent& Owner, UNiagaraComponent* Existing,
    ELDObservedProjectileLook Look, float RadiusCm, const FRotator& Heading, uint8 Elements)
{
    EnsureLoaded(TEXT("ShowEffect"));
    if (!FApp::CanEverRender()) { return Existing; }
    const float Thin = LocalEffectScale();
    FLinearColor Ink;
    if (const LDSliceVfx::ESystem Designed = LDSliceVfx::EffectSystemOf(uint8(Look), Ink); Designed != LDSliceVfx::ESystem::Count)
    {
        if (const uint8 Main = LDObservation::MainElementOf(Elements); Main != 0) { Ink = LDSliceVfx::ElementInk(Main); }
        // The look's own looping system at the proxy (an area on the floor under it), following it through MoveEffect.
        if (Thin <= 0.f)
        {
            if (IsValid(Existing)) { Existing->DestroyComponent(); }
            return nullptr;
        }
        const bool bArea = Designed != LDSliceVfx::ESystem::FlightChalk && Designed != LDSliceVfx::ESystem::FlightSock && Designed != LDSliceVfx::ESystem::FlightFist;
        const FVector At = bArea ? FloorUnder(Owner.GetComponentLocation()) : Owner.GetComponentLocation();
        return ShowLoop(Owner, Existing, Designed, At, At + Heading.Vector() * 100., Ink, FMath::Max(RadiusCm, 40.f), 2.2f * FMath::Clamp(Thin, .45f, 1.f), 1.e4f, true);
    }
    const LDHitVfx::FTrail Trail = LDHitVfx::TrailOf(Look, Thin);
    const LDHitVfx::FZone Zone = LDHitVfx::ZoneOf(Look, RadiusCm, Thin);
    UNiagaraSystem* Wanted = Trail.bShow && Catalog ? Catalog->SwingTrail.Get() : Zone.bShow ? ZoneSystem.Get() : nullptr;
    if (IsValid(Existing) && (!Wanted || Existing->GetAsset() != Wanted))
    {
        Existing->DestroyComponent();
        Existing = nullptr;
    }
    if (!Wanted) { return nullptr; }
    UNiagaraComponent* Effect = Existing;
    if (!IsValid(Effect))
    {
        Effect = NewObject<UNiagaraComponent>(Owner.GetOwner(), NAME_None, RF_Transient);
        if (!Effect) { return nullptr; }
        Effect->SetAutoActivate(false);
        Effect->SetAsset(Wanted);
        Effect->SetupAttachment(&Owner);
        Effect->RegisterComponent();
    }
    if (Trail.bShow)
    {
        Effect->SetVariableFloat(LDImpactFxDetail::UserWidth, Trail.WidthCm);
        Effect->SetVariableFloat(TEXT("User.Lifetime"), Trail.Lifetime);
        Effect->SetVariableFloat(TEXT("User.SpawnRate"), Trail.Rate);
        Effect->SetVariableLinearColor(TEXT("User.Colour"), Trail.Colour);
    }
    else
    {
        // A cone streams outwards from its near third; every other zone fills its disc.
        const bool bCone = Look == ELDObservedProjectileLook::SpeechCone;
        Effect->SetRelativeLocation(FVector(bCone ? RadiusCm * .3f : 0.f, 0, 6.f));
        ApplyZone(*Effect, Zone, bCone ? RadiusCm * .25f : RadiusCm * .9f, Heading.RotateVector(Zone.Velocity));
    }
    if (!Effect->IsActive()) { Effect->Activate(true); }
    return Effect;
}

void ULDImpactFxSubsystem::MoveEffect(UNiagaraComponent* Effect, const FVector& At, const FRotator& Heading) const
{
    EnsureLoaded(TEXT("MoveEffect"));
    if (!IsValid(Effect) || At.ContainsNaN() || !GeneratedSystems.Contains(Effect->GetAsset())) { return; }
    const bool bArea = IsGround(Effect) || Effect->GetAsset() == GetSystem(LDSliceVfx::ESystem::AreaPlain);
    const FVector Start = bArea ? FloorUnder(At) : At;
    Effect->SetVariableVec3(LDImpactFxDetail::UserStart, Start);
    Effect->SetVariableVec3(LDImpactFxDetail::UserEnd, Start + Heading.Vector() * 100.);
}

UNiagaraComponent* ULDImpactFxSubsystem::ShowZone(USceneComponent& Owner, UNiagaraComponent* Existing, const LDHitVfx::FZone& Zone,
    float RadiusCm, const FVector& Velocity, const FVector& Offset)
{
    EnsureLoaded(TEXT("ShowZone"));
    if (!FApp::CanEverRender() || !ZoneSystem || !Zone.bShow)
    {
        if (IsValid(Existing)) { Existing->DestroyComponent(); }
        return nullptr;
    }
    UNiagaraComponent* Effect = Existing;
    if (!IsValid(Effect) || Effect->GetAsset() != ZoneSystem)
    {
        if (IsValid(Effect)) { Effect->DestroyComponent(); }
        Effect = NewObject<UNiagaraComponent>(Owner.GetOwner(), NAME_None, RF_Transient);
        if (!Effect) { return nullptr; }
        Effect->SetAutoActivate(false);
        Effect->SetAsset(ZoneSystem);
        Effect->SetupAttachment(&Owner);
        Effect->RegisterComponent();
    }
    Effect->SetRelativeLocation(Offset + FVector(0, 0, 6.f));
    ApplyZone(*Effect, Zone, RadiusCm, Velocity);
    if (!Effect->IsActive()) { Effect->Activate(true); }
    return Effect;
}

void ULDImpactFxSubsystem::WarmUp()
{
    if (!FApp::CanEverRender() || !GetWorld()) { return; }
    // The frontend has no fights; warming every system there only froze each return to the title screen for seconds.
    if (UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName()) == LDDemoEntry::FrontendMap) { return; }
    // Textures, materials, meshes and the approved content load now rather than on the first hit.
    const bool bLayers = LoadLayerAssets();
    LoadContent();
    if (bLayers)
    {
        FreeSlots.Add(TakeSlot(SlotPlane));
        FreeSlots.Add(TakeSlot(SlotShell));
    }
    // One slot of each slice shape: their PSOs precache at registration, before the first swing or skill.
    const bool bSlices = bLayers && LoadSliceAssets();
    if (bSlices)
    {
        for (uint8 Kind = SlotQuad; Kind < SlotSlash + uint8(LDSliceVfx::SlashMeshCount); ++Kind) { FreeSlots.Add(TakeSlot(Kind)); }
    }
    TArray<UNiagaraSystem*> Systems{BurstSystem.Get(), ZoneSystem.Get()};
    // Editor builds compile the catalog's and generated systems in the warm-up steps (also the cues that never play here).
    TSet<UNiagaraSystem*> Compiled{BurstSystem.Get(), ZoneSystem.Get()};
    TArray<UNiagaraSystem*> CompileOnly;
    using ES = LDSliceVfx::ESystem;
    for (int32 Index = 0; Index < GeneratedSystems.Num(); ++Index)
    {
        const ES System = ES(Index);
        UNiagaraSystem* Generated = GeneratedSystems[Index].Get();
        if (Generated) { Compiled.Add(Generated); }
        // Slate supplies these cues. OwnMark remains available for the short attachment burst.
        if (System == ES::Tell1 || System == ES::Tell2 || System == ES::Tell3 || System == ES::HoseTell
            || System == ES::ZapCharge || System == ES::SeetheTell || System == ES::ColaTell
            || System == ES::CastAim || System == ES::CastBrace || System == ES::OwnMark)
        {
            if (Generated) { CompileOnly.Add(Generated); }
            continue;
        }
        if (Generated) { Systems.Add(Generated); }
    }
    if (Catalog)
    {
        Systems.Add(Catalog->SwingTrail.Get());
        Compiled.Add(Catalog->SwingTrail.Get());
    }
    // The shipped packs (a landing's dust) load and compile here too, not in the first landing's frame.
    for (int32 Pack = 0; Pack < int32(LDSliceVfx::EPack::Count); ++Pack) { Systems.Add(LoadPack(LDSliceVfx::EPack(Pack))); }
    BodyEventSystems.Reset();
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(LDImpactFxDetail::BodyEventNames); ++Index)
    {
        BodyEventFirst[Index] = BodyEventSystems.Num();
        TArray<FSoftObjectPath> LabelLayers;
        RuntimeLabelLayers(LDImpactFxDetail::BodyEventNames[Index], LabelLayers);
        if (LabelLayers.IsEmpty())
        {
            UE_LOG(LogLDContent, Error, TEXT("Empty combat effect binding: %s"), LDImpactFxDetail::BodyEventNames[Index]);
            continue;
        }
        for (const FSoftObjectPath& Layer : LabelLayers)
        {
            if (UNiagaraSystem* System = LDImpactFxDetail::LayerSystem(Layer))
            {
                BodyEventSystems.Add(System);
                Systems.AddUnique(System);
            }
            else { UE_LOG(LogLDContent, Error, TEXT("Invalid combat effect layer: %s"), *Layer.ToString()); }
        }
    }
    BodyEventFirst[UE_ARRAY_COUNT(LDImpactFxDetail::BodyEventNames)] = BodyEventSystems.Num();
    // The death splat's one layer, for LDPlayerDeathFx (no label object is loaded for it either).
    {
        TArray<FSoftObjectPath> DeathLayers;
        RuntimeLabelLayers(LDImpactFxDetail::PlayerDeathLabel, DeathLayers);
        PlayerDeathSystem = DeathLayers.Num() == 1 ? LDImpactFxDetail::LayerSystem(DeathLayers[0]) : nullptr;
        if (!PlayerDeathSystem) { UE_LOG(LogLDContent, Error, TEXT("Empty combat effect binding: %s"), LDImpactFxDetail::PlayerDeathLabel); }
    }
    // Every system plays once far under the ground, a few per frame (StepWarmUp); the cues only compile.
    WarmQueue.Reset();
    WarmNext = 0;
    for (UNiagaraSystem* System : Systems)
    {
        if (!System) { continue; }
        FWarmStep& Added = WarmQueue.AddDefaulted_GetRef();
        Added.System = System;
        Added.bCompile = Compiled.Contains(System);
    }
    for (UNiagaraSystem* System : CompileOnly)
    {
        FWarmStep& Added = WarmQueue.AddDefaulted_GetRef();
        Added.System = System;
        Added.bCompile = true;
        Added.bSpawn = false;
    }
    // The worn fluid systems (Grid3D) warm for a few frames only, out of sight like the rest: their shaders and PSOs are what a
    // first burn or rot would otherwise wait for, and a longer warm-up would only run their grids for nothing.
    for (UNiagaraSystem* Fluid : {BurnBody.Get(), RotBodySmoke.Get()})
    {
        if (!Fluid || Systems.Contains(Fluid)) { continue; }
        FWarmStep& Added = WarmQueue.AddDefaulted_GetRef();
        Added.System = Fluid;
        Added.bFluid = true;
    }
    bWarmLayers = bLayers;
    bWarmSlices = bSlices;
    WarmBeganAt = FPlatformTime::Seconds();
    WarmLongestStep = 0.;
    WarmFrames = 0;
}

void ULDImpactFxSubsystem::StepWarmUp(double BudgetSeconds)
{
    if (!GetWorld()) { return; }
    const FVector Under(0., 0., -20000.);
    const double Began = FPlatformTime::Seconds();
    ++WarmFrames;
    const bool bPaced = BudgetSeconds < TNumericLimits<double>::Max();
    if (bPaced && Warming.Num() >= LDImpactFx::MaxWarming) { return; }
    do
    {
        const double StepBegan = FPlatformTime::Seconds();
        const FWarmStep Next = WarmQueue[WarmNext++];
        UNiagaraSystem* System = Next.System.Get();
        if (!System) { continue; }
#if WITH_EDITOR
        if (Next.bCompile) { System->RequestCompile(false); }
#endif
        if (Next.bSpawn || Next.bFluid)
        {
            UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, Under, FRotator::ZeroRotator,
                FVector(1.f), false, true, ENCPoolMethod::None, false);
            if (Effect)
            {
                ++WarmedCount;
                if (Next.bFluid)
                {
                    if (WarmingFluid.IsEmpty()) { WarmFluidFrame = GFrameCounter; }
                    WarmingFluid.Add(Effect);
                }
                else { Warming.Add({Effect, WarmSeconds}); }
            }
        }
        WarmLongestStep = FMath::Max(WarmLongestStep, FPlatformTime::Seconds() - StepBegan);
    }
    while (WarmNext < WarmQueue.Num() && FPlatformTime::Seconds() - Began < BudgetSeconds
        && (!bPaced || Warming.Num() < LDImpactFx::MaxWarming));
    if (WarmNext >= WarmQueue.Num())
    {
        UE_LOG(LogLDContent, Display, TEXT("LD_VFX_WARMUP systems=%d layers=%d slices=%d frames=%d warm_ms=%.0f longest_step_ms=%.1f"), WarmedCount,
            bWarmLayers ? 2 : 0, bWarmSlices ? 1 + LDSliceVfx::SlashMeshCount : 0, WarmFrames, 1000. * (FPlatformTime::Seconds() - WarmBeganAt),
            1000. * WarmLongestStep);
    }
}

void ULDImpactFxSubsystem::WarmGhost(const USkeletalMeshComponent& Source)
{
    // A body shown before the effects have loaded (a match's spawn) registers its copy once they have (FinishLoad).
    if (!bAssetsLoaded)
    {
        PendingGhosts.AddUnique(&Source);
        return;
    }
    const UObject* Asset = Source.GetSkinnedAsset();
    if (!FApp::CanEverRender() || !Asset || WarmedMeshes.Contains(Asset) || !LoadLayerAssets() || GhostSlots.Num() >= MaxGhosts) { return; }
    WarmedMeshes.Add(Asset);
    // One hidden copy with the ghost material: its PSOs precache at registration, and the slot serves the first dash.
    const int32 Slot = AddGhostSlot();
    UPoseableMeshComponent* Copy = GhostSlots[Slot];
    UMaterialInstanceDynamic* Paint = GhostPaints[Slot];
    Copy->SetSkinnedAssetAndUpdate(Source.GetSkinnedAsset());
    for (int32 Index = 0; Index < Copy->GetNumMaterials(); ++Index) { Copy->SetMaterial(Index, Paint); }
    FreeGhosts.Add(Slot);
}

int32 ULDImpactFxSubsystem::AddGhostSlot()
{
    auto* Copy = NewObject<UPoseableMeshComponent>(LayerHost, NAME_None, RF_Transient);
    Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Copy->SetGenerateOverlapEvents(false);
    Copy->SetCanEverAffectNavigation(false);
    Copy->SetCastShadow(false);
    Copy->bReceivesDecals = false;
    Copy->SetUsingAbsoluteLocation(true);
    Copy->SetUsingAbsoluteRotation(true);
    Copy->SetUsingAbsoluteScale(true);
    Copy->SetHiddenInGame(true);
    Copy->RegisterComponent();
    // A pooled copy ticks only while it is shown; registration activated its tick.
    Copy->SetComponentTickEnabled(false);
    const int32 Slot = GhostSlots.Add(Copy);
    GhostPaints.Add(UMaterialInstanceDynamic::Create(GhostMaterial, this));
    return Slot;
}

UStaticMesh* ULDImpactFxSubsystem::PropMesh(LDSliceVfx::EMesh Mesh)
{
    EnsureLoaded(TEXT("PropMesh"));
    return FApp::CanEverRender() && LoadSliceAssets() && SlashMeshes.IsValidIndex(int32(Mesh)) ? SlashMeshes[int32(Mesh)].Get() : nullptr;
}

bool ULDImpactFxSubsystem::LoadSliceAssets()
{
    if (bSliceAssetsTried) { return bSliceAssetsReady; }
    bSliceAssetsTried = true;
    auto LoadPackage = [](const FString& Package) -> UObject*
    { return LoadObject<UObject>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package))); };
    FString Missing;
    SliceMaterial = Cast<UMaterialInterface>(LoadPackage(LDSliceVfx::Material));
    if (!SliceMaterial) { Missing += FString(LDSliceVfx::Material) + TEXT(" "); }
    SliceQuad = Cast<UStaticMesh>(LoadPackage(LDSliceVfx::QuadMesh));
    if (!SliceQuad) { Missing += FString(LDSliceVfx::QuadMesh) + TEXT(" "); }
    SlashMeshes.Reset();
    for (int32 Mesh = 0; Mesh < int32(LDSliceVfx::EMesh::Count); ++Mesh)
    {
        const FString Package = LDSliceVfx::MeshPackage(LDSliceVfx::EMesh(Mesh));
        UStaticMesh* Loaded = Cast<UStaticMesh>(LoadPackage(Package));
        if (!Loaded) { Missing += Package + TEXT(" "); }
        SlashMeshes.Add(Loaded);
    }
    SliceTextures.Reset();
    for (int32 Tex = 0; Tex < int32(LDSliceVfx::ETex::Count); ++Tex)
    {
        const FString Package = LDSliceVfx::TexturePackage(LDSliceVfx::ETex(Tex));
        UTexture2D* Loaded = Cast<UTexture2D>(LoadPackage(Package));
        if (!Loaded) { Missing += Package + TEXT(" "); }
        SliceTextures.Add(Loaded);
    }
    if (!Missing.IsEmpty())
    {
        UE_LOG(LogLDContent, Error, TEXT("LD_SLICE_VFX asset=missing %s(run Scripts\\ImportDemoArt.ps1 -Mode ImportVFX)"), *Missing);
        return false;
    }
    bSliceAssetsReady = true;
    return true;
}

FVector ULDImpactFxSubsystem::GroundUnder(const FVector& At, FVector& OutNormal) const
{
    FHitResult Ground;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDSliceGround), false);
    const bool bGround = GetWorld() && GetWorld()->LineTraceSingleByObjectType(Ground, At + FVector(0, 0, 60.f), At - FVector(0, 0, 160.f),
        FCollisionObjectQueryParams(ECC_WorldStatic), Query);
    OutNormal = bGround && Ground.ImpactNormal.Z > .3f ? FVector(Ground.ImpactNormal) : FVector::UpVector;
    return bGround ? FVector(Ground.ImpactPoint) : At;
}

void ULDImpactFxSubsystem::Slice(const ULDHumanoidVisualComponent* Source, const LDSliceVfx::FRecipe& Recipe, float AgeSeconds)
{
    EnsureLoaded(TEXT("Slice"));
    if (!FApp::CanEverRender() || Recipe.Layers.IsEmpty() || !FMath::IsFinite(AgeSeconds) || (Source && !Source->CanShowImpact())
        || !LoadLayerAssets() || !LoadSliceAssets())
    { return; }
    using LDSliceVfx::EPlace;
    for (const LDSliceVfx::FLayer& Layer : Recipe.Layers)
    {
        if (Layer.At.ContainsNaN() || Layer.End.ContainsNaN() || Layer.Dir.ContainsNaN() || LDSliceVfx::IsOver(Layer, FMath::Max(AgeSeconds, 0.f))) { continue; }
        if (LiveLayers.Num() + LiveSlices.Num() >= MaxLayers) { LiveSlices.IsEmpty() ? ReleaseLayer(0) : ReleaseSlice(0); }
        const bool bMesh = Layer.Place == EPlace::Slash || Layer.Place == EPlace::GroundSlash;
        const uint8 Kind = bMesh ? uint8(SlotSlash + uint8(Layer.Mesh)) : uint8(SlotQuad);
        if (bMesh && !SlashMeshes.IsValidIndex(int32(Layer.Mesh))) { continue; }
        const int32 Slot = TakeSlot(Kind);
        UStaticMeshComponent* Mesh = Slots[Slot];
        if (auto* Paint = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
        {
            Paint->SetTextureParameterValue(LDSliceVfx::MaskParameter, SliceTextures[int32(Layer.Tex)]);
            Paint->SetTextureParameterValue(LDSliceVfx::NoiseParameter, SliceTextures[int32(LDSliceVfx::ETex::DissolveNoise)]);
            Paint->SetVectorParameterValue(LDSliceVfx::GlowParameter, Layer.Glow);
            Paint->SetVectorParameterValue(LDSliceVfx::InkParameter, Layer.Ink);
            Paint->SetVectorParameterValue(LDSliceVfx::CoreParameter, Layer.Core);

        }
        // Ground marks first, then the slash, then sprites and strips; the tier's burst on top.
        const bool bGround = Layer.Place == EPlace::Flat || Layer.Place == EPlace::GroundStrip || Layer.Place == EPlace::GroundSlash;
        Mesh->SetTranslucentSortPriority(bGround ? 1 : Layer.Place == EPlace::Slash ? 2 : Layer.bTop ? 4 : 3);
        FLiveSlice& Added = LiveSlices.AddDefaulted_GetRef();
        Added.Source = Source;
        Added.bBound = Source != nullptr;
        Added.Slot = Slot;
        Added.Layer = Layer;
        Added.Age = FMath::Max(AgeSeconds, 0.f);
        if (bGround) { Added.Ground = GroundUnder(Layer.At, Added.Normal); }
        PlaceSlice(Added);
    }
}

void ULDImpactFxSubsystem::ClearTelegraphs(const ULDHumanoidVisualComponent& Source)
{
    for (int32 Index = Live.Num() - 1; Index >= 0; --Index)
    {
        if (Live[Index].bTelegraph && Live[Index].Source.Get() == &Source) { Release(Index); }
    }
    for (int32 Index = LiveSlices.Num() - 1; Index >= 0; --Index)
    {
        if (LiveSlices[Index].Layer.bTelegraph && LiveSlices[Index].Source.Get() == &Source) { ReleaseSlice(Index); }
    }
}

void ULDImpactFxSubsystem::ReleaseSlice(int32 Index)
{
    const int32 Slot = LiveSlices[Index].Slot;
    if (Slots.IsValidIndex(Slot) && IsValid(Slots[Slot]))
    {
        Slots[Slot]->SetHiddenInGame(true);
        FreeSlots.Add(Slot);
    }
    LiveSlices.RemoveAt(Index, EAllowShrinking::No);
}

void ULDImpactFxSubsystem::PlaceSlice(FLiveSlice& Shown)
{
    using LDSliceVfx::EPlace;
    UStaticMeshComponent* Mesh = Slots.IsValidIndex(Shown.Slot) ? Slots[Shown.Slot].Get() : nullptr;
    if (!Mesh) { return; }
    const LDSliceVfx::FLayer& Layer = Shown.Layer;
    const LDSliceVfx::FState State = LDSliceVfx::Evaluate(Layer, Shown.Age);
    const float Fade = State.Fade * FMath::Clamp(Shown.ExternalAlpha, 0.f, 1.f);
    const bool bVisible = State.bVisible && Fade > .002f;
    Mesh->SetHiddenInGame(!bVisible);
    if (!bVisible) { return; }
    const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    const APlayerCameraManager* Camera = Viewer ? Viewer->PlayerCameraManager.Get() : nullptr;
    const FVector Eye = Camera ? Camera->GetCameraLocation() : Layer.At + FVector(0, 0, 1000.f);
    const float Size = Layer.SizeCm * State.Scale;
    FVector Location = Layer.At;
    FQuat Rotation = FQuat::Identity;
    FVector Scale(Size / 100.f, Size / 100.f, 1.f);
    float TileU = 1.f;
    const FVector Planar = FVector(Layer.Dir.X, Layer.Dir.Y, 0.).GetSafeNormal();
    const FQuat Yaw = FRotationMatrix::MakeFromX(Planar.IsNearlyZero() ? FVector::ForwardVector : Planar).ToQuat();
    switch (Layer.Place)
    {
    case EPlace::Facing:
    {
        FVector ToEye = (Eye - Layer.At).GetSafeNormal();
        if (ToEye.IsNearlyZero()) { ToEye = FVector::UpVector; }
        // +U follows the strike as seen on screen: its direction projected onto the sprite plane (else screen right).
        FVector Along = Layer.Dir - ToEye * FVector::DotProduct(Layer.Dir, ToEye);
        if (Along.SizeSquared() < 1e-4) { Along = Camera ? Camera->GetCameraRotation().Quaternion().GetRightVector() : FVector::RightVector; }
        Along.Normalize();
        const float Drawn = Size * (Camera ? LDHitVfx::SpriteCompensation(FVector::Dist(Eye, Layer.At), Camera->GetFOVAngle()) : 1.f);
        Scale = FVector(Drawn / 100.f, Drawn / 100.f, 1.f);
        // Pulled towards the camera so it draws over the body, and shifted so the hit point sits on At.
        Location = Layer.At + ToEye * 35.f + Along * (.5f - Layer.Pivot) * Drawn;
        Rotation = FRotationMatrix::MakeFromZX(ToEye, Along).ToQuat();
        break;
    }
    case EPlace::Flat:
        Location = Shown.Ground + Shown.Normal * 2.5f;
        Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Shown.Normal) * Yaw;
        break;
    case EPlace::Strip:
    case EPlace::GroundStrip:
    {
        const bool bOnGround = Layer.Place == EPlace::GroundStrip;
        const FVector Lift = bOnGround ? FVector(0, 0, Shown.Ground.Z - Layer.At.Z + 3.f) : FVector::ZeroVector;
        const FVector From = Layer.At + Lift, To = Layer.End + Lift;
        const FVector Axis = To - From;
        const float Length = FMath::Max(float(Axis.Size()), 1.f);
        const FVector X = Axis / Length;
        FVector Face = bOnGround ? FVector::UpVector : (Eye - (From + To) * .5f).GetSafeNormal();
        if (FMath::Abs(FVector::DotProduct(Face, X)) > .98f) { Face = FVector::UpVector; }
        Location = (From + To) * .5f;
        Rotation = FRotationMatrix::MakeFromXZ(X, Face).ToQuat();
        Scale = FVector(Length / 100.f, Size / 100.f, 1.f);
        TileU = Layer.TileCm > 0.f ? Length / Layer.TileCm : 1.f;
        break;
    }
    case EPlace::Slash:
        Rotation = Yaw;
        Scale = FVector(Size / 100.f);
        break;
    case EPlace::GroundSlash:
        Location = Shown.Ground + Shown.Normal * 3.f;
        Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Shown.Normal) * Yaw;
        Scale = FVector(Size / 100.f);
        break;
    }
    if (auto* Paint = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
    {
        const bool bFlip = LDSliceVfx::IsFlipbook(Layer.Tex);
        Paint->SetScalarParameterValue(LDSliceVfx::FadeParameter, Fade);
        Paint->SetVectorParameterValue(LDSliceVfx::FlipParameter, FLinearColor(bFlip ? 4.f : 1.f, bFlip ? 4.f : float(FMath::Max(Layer.Variants, 1)),
            State.Frame, TileU));
        Paint->SetVectorParameterValue(LDSliceVfx::ShapeParameter, FLinearColor(State.WindowLo, State.WindowHi, State.Dissolve, State.Scroll));
    }
    Mesh->SetWorldLocationAndRotation(Location, Rotation);
    Mesh->SetWorldScale3D(Scale);
}

LDSliceVfx::FLook ULDImpactFxSubsystem::SliceLook(ESliceTuning Kind, bool bOwn, bool bFocus) const
{
    EnsureLoaded(TEXT("SliceLook"));
    LDSliceVfx::FLook Look;
    Look.bOwn = bOwn;
    Look.bFocus = bFocus || bOwn;

    Look.EffectScale = LocalEffectScale();
    const LDHitFeel::FTuning Feel = LDHitFeel::Read();
    const auto Ratio = [](float Value, const TCHAR* Field)
    {
        for (const LDHitFeel::FField& Each : LDHitFeel::Fields())
        {
            if (FCString::Strcmp(Each.ConsoleName, Field) == 0) { return Each.Default > 0.f ? Value / Each.Default : 0.f; }
        }
        return 1.f;
    };
    switch (Kind)
    {
    case ESliceTuning::Impact:
    {
        const LDHitVfx::FLayerTuning Tuning = LayerTuning();
        Look.Size = Tuning.Size;
        Look.Seconds = Tuning.Seconds;
        Look.Glow = Tuning.Glow;
        break;
    }
    case ESliceTuning::Swing:
        // ld.Feel.TrailWidth and TrailReach both size the slash; TrailMs times it; TrailGlow lights it.
        Look.Size = Ratio(Feel.TrailWidthCm, TEXT("ld.Feel.TrailWidth")) * Ratio(Feel.TrailReach, TEXT("ld.Feel.TrailReach"))
            * (Catalog ? Catalog->SwingSize : 1.f);
        Look.Seconds = Ratio(Feel.TrailSeconds * 1000.f, TEXT("ld.Feel.TrailMs")) * (Catalog ? Catalog->SwingSeconds : 1.f);
        Look.Glow = Ratio(Feel.TrailGlow, TEXT("ld.Feel.TrailGlow"));
        break;
    case ESliceTuning::Telegraph:
        Look.Size = Ratio(Feel.CastScale, TEXT("ld.Feel.CastScale"));
        Look.Glow = Ratio(Feel.CastGlow, TEXT("ld.Feel.CastGlow"));
        break;
    }
    return Look;
}

void ULDImpactFxSubsystem::NoteStrike(const ULDHumanoidVisualComponent& Source, LDSliceVfx::EStrike Strike, const FVector& From, const FVector& Dir, bool bOwn,
    const FLDObservedCastView& Cast)
{
    if (!GetWorld() || Strike == LDSliceVfx::EStrike::None || From.ContainsNaN() || Dir.ContainsNaN()) { return; }
    const double Now = GetWorld()->GetTimeSeconds();
    Strikes.RemoveAll([Now](const FStrike& Old) { return Now - Old.At > 1.5 || !Old.Source.IsValid(); });
    if (Strikes.Num() >= 32) { Strikes.RemoveAt(0); }
    FStrike& Added = Strikes.AddDefaulted_GetRef();
    Added.Source = &Source;
    Added.Strike = Strike;
    Added.From = Added.Last = From;
    Added.Dir = FVector(Dir.X, Dir.Y, 0.).GetSafeNormal();
    Added.At = Now;
    Added.bOwn = bOwn;
    Added.Cast = Cast;
}

ULDImpactFxSubsystem::FStrikeMatch ULDImpactFxSubsystem::MatchHit(const ULDHumanoidVisualComponent& Victim, const FVector& Chest,
    ELDObservedHitLook Look, float HitAgeSeconds, bool bBasicWound)
{
    using LDSliceVfx::EStrike;
    FStrikeMatch Out;
    if (!GetWorld() || Chest.ContainsNaN() || !FMath::IsFinite(HitAgeSeconds)) { return Out; }
    const double HitAt = GetWorld()->GetTimeSeconds() - FMath::Max(HitAgeSeconds, 0.f);
    int32 Best = INDEX_NONE;
    double BestGap = TNumericLimits<double>::Max();
    for (int32 Index = 0; Index < Strikes.Num(); ++Index)
    {
        const FStrike& Strike = Strikes[Index];
        if (Strike.Source.Get() == &Victim || !Strike.Source.IsValid()) { continue; }
        const bool bBasicStrike = Strike.Strike == EStrike::Basic || Strike.Strike == EStrike::Finisher;
        // An authoritative basic wound cannot belong to a nearby player's skill release.
        const bool bFits = bBasicWound ? bBasicStrike
            : Look == ELDObservedHitLook::Water ? Strike.Strike == EStrike::Hose
            : Look == ELDObservedHitLook::Electric ? Strike.Strike == EStrike::Zap
            : Look == ELDObservedHitLook::Magic || Look == ELDObservedHitLook::Fire ? Strike.Strike == EStrike::Skill
            : Look == ELDObservedHitLook::None && (bBasicStrike || (Strike.Strike == EStrike::Skill && Strike.Cast.Tier != 0));
        if (!bFits) { continue; }
        const double Gap = HitAt - Strike.At;
        // A chain's later links land one interval after another (chain_bounce.interval) from the last body struck.
        // A skill's flight (a thrown shoe at 1650 cm/s over 850 cm) lands up to about half a second after its release.
        const double Late = Strike.Strike == EStrike::Zap ? .45 + .25 * Strike.Hits : Strike.Strike == EStrike::Skill ? .9 : .45;
        const double Reach = Strike.Strike == EStrike::Hose ? 900. : Strike.Strike == EStrike::Zap ? (Strike.Hits ? 600. : 950.)
            : Strike.Strike == EStrike::Skill ? 950. : 420.;
        const FVector Origin = Strike.Strike == EStrike::Zap ? Strike.Last : Strike.From;
        if (Gap < -.25 || Gap > Late || FVector::Dist2D(Origin, Chest) > Reach) { continue; }
        if (FMath::Abs(Gap) < BestGap)
        {
            BestGap = FMath::Abs(Gap);
            Best = Index;
        }
    }
    if (Best == INDEX_NONE) { return Out; }
    FStrike& Strike = Strikes[Best];
    Out.Strike = Strike.Strike;
    Out.bOwn = Strike.bOwn;
    Out.bChained = Strike.Strike == EStrike::Zap && Strike.Hits > 0;
    Out.Cast = Strike.Cast;
    Out.From = Strike.Strike == EStrike::Zap ? Strike.Last : Strike.From;
    const FVector Toward = FVector(Chest.X - Out.From.X, Chest.Y - Out.From.Y, 0.);
    Out.Dir = Toward.SizeSquared() > 1.f ? Toward.GetSafeNormal() : Strike.Dir;
    Strike.Last = Chest;
    ++Strike.Hits;
    return Out;
}

bool ULDImpactFxSubsystem::IsField(const UNiagaraComponent* Effect) const
{
    const UNiagaraSystem* Asset = Effect ? Effect->GetAsset() : nullptr;
    return Asset && Asset == GetSystem(LDSliceVfx::ESystem::Field);
}

bool ULDImpactFxSubsystem::IsGround(const UNiagaraComponent* Effect) const
{
    const UNiagaraSystem* Asset = Effect ? Effect->GetAsset() : nullptr;
    if (Asset && (Asset == FireGroundJet || Asset == MiasmaCloud)) { return true; }
    for (uint8 Kind = 1; Asset && Kind < LDGroundStateKindCount; ++Kind)
    {
        const LDSliceVfx::ESystem System = GroundSystem(Kind);
        if (System != LDSliceVfx::ESystem::Count && Asset == GetSystem(System)) { return true; }
    }
    return false;
}

LDSliceVfx::ESystem ULDImpactFxSubsystem::GroundSystem(uint8 Kind)
{
    switch (static_cast<ELDGroundStateKind>(Kind))
    {
    case ELDGroundStateKind::Field: return LDSliceVfx::ESystem::Field;
    case ELDGroundStateKind::Puddle: return LDSliceVfx::ESystem::PuddleGround;
    case ELDGroundStateKind::Ice: return LDSliceVfx::ESystem::IceGround;
    case ELDGroundStateKind::Fire: return LDSliceVfx::ESystem::FireGround;
    case ELDGroundStateKind::Miasma: return LDSliceVfx::ESystem::MiasmaGround;
    default: return LDSliceVfx::ESystem::Count;
    }
}

void ULDImpactFxSubsystem::FinishMiasma(const AActor& Owner)
{
    for (int32 Index = 0; Index < Live.Num(); ++Index)
    {
        FLive& Ground = Live[Index];
        if (Ground.Ground != uint8(ELDGroundStateKind::Miasma) || Ground.OwnerActor.Get() != &Owner) { continue; }
        // A trimmed (paused, hidden) cloud has nothing on screen to finish.
        if (Ground.bGroundTrimmed)
        {
            Release(Index);
            return;
        }
        // Keep the last observed particles at their world location while the proxy returns to its pool.
        Ground.Ground = 0;
        Ground.OwnerActor.Reset();
        Ground.bBound = false;
        if (UNiagaraComponent* Effect = Ground.Effect.Get()) { Effect->Deactivate(); }
        return;
    }
}

void ULDImpactFxSubsystem::ShowGround(const AActor& Owner, uint8 Kind, const FVector& Centre, float RadiusCm, float Alpha, uint8 OwnerSeat, const FVector4& Layout)
{
    EnsureLoaded(TEXT("ShowGround"));
    const LDSliceVfx::ESystem System = GroundSystem(Kind);
    const bool bMiasma = System == LDSliceVfx::ESystem::MiasmaGround;
    const bool bFire = System == LDSliceVfx::ESystem::FireGround;
    UNiagaraSystem* Asset = bFire ? FireGroundJet.Get() : bMiasma ? MiasmaCloud.Get() : GetSystem(System);
    int32 Found = Live.IndexOfByPredicate([&Owner](const FLive& Shown) { return Shown.Ground != 0 && Shown.OwnerActor.Get() == &Owner; });
    // A hidden owner shows nothing, like a state that ended.
    if (Found != INDEX_NONE && (!Asset || Live[Found].Ground != Kind || !Live[Found].Effect.IsValid() || Owner.IsHidden()))
    {
        Release(Found);
        Found = INDEX_NONE;
    }
    if (!FApp::CanEverRender() || !Asset || Owner.IsHidden() || !FMath::IsFinite(Alpha) || Alpha <= 0.f || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.f
        || Centre.ContainsNaN())
    {
        if (Found != INDEX_NONE) { Release(Found); }
        return;
    }
    // The local player's own state (its seat is the own body's), read once when its interior is laid.
    const auto OwnSeat = [this, OwnerSeat]()
    {
        bool bOwnSeat = false;
        for (TObjectIterator<ULDHumanoidVisualComponent> It; It && !bOwnSeat && OwnerSeat != MAX_uint8; ++It)
        { bOwnSeat = It->GetWorld() == GetWorld() && It->IsOwnBody() && It->PaletteSlot() == OwnerSeat; }
        return bOwnSeat;
    };
    // The authored fire jet has its own emission. Only its anchor and lifetime follow the ground; P3-C: it is scaled down to
    // burn at the ankles (LDImpactFx::FireAnkleScale, its anchor with it), the sparse half-body rim jets are the proxy's.
    if (bFire)
    {
        if (Found == INDEX_NONE || !Live[Found].GroundCentre.Equals(Centre, 1.))
        {
            FVector Normal;
            const float Ankle = LDImpactFx::FireAnkleScale();
            const FVector At = GroundUnder(Centre, Normal) + FVector(0, 0, LDImpactFxDetail::FireGroundHeightCm * Ankle);
            if (Found == INDEX_NONE)
            {
                MakeRoom();
                // Not auto-activated: its spread is set before its first particle.
                UNiagaraComponent* Jet = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Asset, At,
                    FRotator::ZeroRotator, FVector(1., 1., Ankle), false, false, ENCPoolMethod::ManualRelease, false);
                if (!Jet) { return; }
                Jet->SetVariableFloat(LDImpactFxDetail::FireJetSpread, LDImpactFx::FireCoreSpread(RadiusCm));
                Jet->Activate(true);
                Track(Jet, nullptr, 0.f, &Owner);
                Found = Live.Num() - 1;
                Live[Found].Ground = Kind;
                Live[Found].bOwn = OwnSeat();
            }
            else { Live[Found].Effect->SetWorldLocation(At); }
            Live[Found].GroundCentre = Centre;
        }
        // Its flames keep to the floor's radius; a new radius reaches the particles born after it.
        if (Live[Found].GroundRadius != RadiusCm)
        {
            Live[Found].Effect->SetVariableFloat(LDImpactFxDetail::FireJetSpread, LDImpactFx::FireCoreSpread(RadiusCm));
            Live[Found].GroundRadius = RadiusCm;
        }
        return;
    }
    // The reduced-effects setting dims the parameter-driven ground states.
    const float Strength = 2.2f * FMath::Clamp(Alpha, 0.f, 1.f) * (.55f + .45f * LocalEffectScale());
    if (Found == INDEX_NONE)
    {
        // A ground state lives until its owner says otherwise: the system's own life is far beyond any state's. The local
        // player's own state shows its decoration in full; others' states thin it.
        const bool bOwn = OwnSeat();
        const uint8 Element = Kind == uint8(ELDGroundStateKind::Field) ? uint8(ELDCombatElement::Shock)
            : Kind == uint8(ELDGroundStateKind::Puddle) ? uint8(ELDCombatElement::Water) : Kind == uint8(ELDGroundStateKind::Ice) ? uint8(ELDCombatElement::Chill)
            : Kind == uint8(ELDGroundStateKind::Fire) ? uint8(ELDCombatElement::Fire) : uint8(ELDCombatElement::Rot);
        FVector Normal;
        const FVector Floor = GroundUnder(Centre, Normal);
        // P3-F: the interior joins the pool, so the short effects make room for it.
        MakeRoom();
        UNiagaraComponent* Effect = SpawnConfigured(Asset, Floor, Floor, LDSliceVfx::ElementInk(Element), RadiusCm, Strength, 1.e4f, bOwn, Layout);
        if (!Effect) { return; }
        Track(Effect, nullptr, 0.f, &Owner);
        FLive& Laid = Live.Last();
        Laid.bOwn = bOwn;
        Laid.GroundLayout = Layout;
        Laid.Ground = Kind;
        Laid.GroundCentre = Centre;
        Laid.GroundRadius = RadiusCm;
        Laid.GroundStrength = Strength;
        return;
    }
    // Called every frame: the floor is traced and a parameter written only when its value changed.
    FLive& Shown = Live[Found];
    UNiagaraComponent* Effect = Shown.Effect.Get();
    if (!Shown.GroundCentre.Equals(Centre, 1.))
    {
        FVector Normal;
        const FVector Floor = GroundUnder(Centre, Normal);
        if (bMiasma) { Effect->SetWorldLocation(Floor); }
        Effect->SetVariableVec3(LDImpactFxDetail::UserStart, Floor);
        Shown.GroundCentre = Centre;
    }
    if (bMiasma && Shown.GroundLayout != Layout)
    {
        Effect->SetVariableVec4(TEXT("User.GroundLayout"), Layout);
        Shown.GroundLayout = Layout;
    }
    if (Shown.GroundRadius != RadiusCm) { Effect->SetVariableFloat(LDImpactFxDetail::UserWidth, RadiusCm); Shown.GroundRadius = RadiusCm; }
    if (Shown.GroundStrength != Strength) { Effect->SetVariableFloat(LDImpactFxDetail::UserIntensity, Strength); Shown.GroundStrength = Strength; }
}

UNiagaraComponent* ULDImpactFxSubsystem::ShowFireRim(USceneComponent& Owner, UNiagaraComponent* Existing, const FVector& At, float GroundRadiusCm)
{
    EnsureLoaded(TEXT("ShowFireRim"));
    UNiagaraSystem* Jet = FApp::CanEverRender() ? FireGroundJet.Get() : nullptr;
    if (IsValid(Existing) && (!Jet || Existing->GetAsset() != Jet || At.ContainsNaN()))
    {
        Existing->DestroyComponent();
        Existing = nullptr;
    }
    if (!Jet || !Owner.GetOwner() || At.ContainsNaN()) { return nullptr; }
    const float Scale = LDImpactFx::FireRimScale();
    UNiagaraComponent* Effect = Existing;
    if (!IsValid(Effect))
    {
        Effect = NewObject<UNiagaraComponent>(Owner.GetOwner(), NAME_None, RF_Transient);
        if (!Effect) { return nullptr; }
        Effect->SetAutoActivate(false);
        Effect->SetAsset(Jet);
        Effect->SetAbsolute(true, true, true);
        Effect->SetupAttachment(&Owner);
        Effect->RegisterComponent();
        Effect->SetWorldScale3D(FVector(Scale));
        Effect->SetVariableFloat(LDImpactFxDetail::FireJetSpread, LDImpactFx::FireRimSpread(GroundRadiusCm));
        Effect->Activate(true);
    }
    else { Effect->SetVariableFloat(LDImpactFxDetail::FireJetSpread, LDImpactFx::FireRimSpread(GroundRadiusCm)); }
    FVector Normal;
    Effect->SetWorldLocation(GroundUnder(At, Normal) + FVector(0, 0, LDImpactFxDetail::FireGroundHeightCm * Scale));
    return Effect;
}

void ULDImpactFxSubsystem::Bite(const UNiagaraComponent& Field)
{
    EnsureLoaded(TEXT("Bite"));
    // The field's arcs reach for up to three visible bodies standing in it: a short, reduced chain hop from the floor
    // nearest the body's side of the field to its knees, with the chain's own (others') body crawl and sparks.
    const FNiagaraParameterStore& Parameters = Field.GetOverrideParameters();
    const FVector Centre = FVector(Parameters.GetParameterValue<FVector3f>(FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), TEXT("User.Start"))));
    const float Radius = Parameters.GetParameterValue<float>(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Width")));
    const float Strength = Parameters.GetParameterValue<float>(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Intensity")));
    const float Focus = Parameters.GetParameterValue<float>(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Focus")));
    if (!GetWorld() || Radius <= 0.f || Strength <= .2f) { return; }
    // Decoration: others' fields reach for one body at a time.
    const int32 Most = Focus > .5f ? 3 : 1;
    int32 Bitten = 0;
    for (TObjectIterator<ULDHumanoidVisualComponent> It; It && Bitten < Most; ++It)
    {
        const ULDHumanoidVisualComponent* Body = *It;
        const AActor* Owner = Body ? Body->GetOwner() : nullptr;
        if (!Owner || Body->GetWorld() != GetWorld() || !Body->CanShowImpact() || !Body->IsVisible()) { continue; }
        const FVector At = Owner->GetActorLocation();
        const FVector Out = FVector(At.X - Centre.X, At.Y - Centre.Y, 0.);
        if (Out.Size() > Radius * .95f) { continue; }
        const float Turn = FMath::FRandRange(-.6f, .6f);
        const FVector Side = (Out.IsNearlyZero() ? FVector::ForwardVector : Out.GetSafeNormal()).RotateAngleAxis(FMath::RadiansToDegrees(Turn), FVector::UpVector);
        LDSliceVfx::FLook Look = SliceLook(ESliceTuning::Impact, false, false);
        Look.Size *= .45f;
        Look.Glow *= FMath::Clamp(Strength / 2.2f, 0.f, 1.f);
        Chain(*Body, Centre + Side * Radius * .85f + FVector(0, 0, 10.f), At - FVector(0, 0, 45.f), true, Look, 0.f);
        // One light snap per reach, at the first body it bites (the field's own loop carries the rest).
        if (Bitten == 0) { LDAudioFeel::BodyCue(*Body, Body->IsOwnBody(), ELDAudioCue::FieldBite, At - FVector(0, 0, 45.f)); }
        ++Bitten;
    }
}

UNiagaraComponent* ULDImpactFxSubsystem::SpawnGenerated(LDSliceVfx::ESystem System, const FVector& Start, const FVector& End, const FLinearColor& Tint,
    float Width, float Intensity, float Seconds, bool bFocus)
{
    EnsureLoaded(TEXT("SpawnGenerated"));
    return SpawnConfigured(GetSystem(System), Start, End, Tint, Width, Intensity, Seconds, bFocus);
}

UNiagaraComponent* ULDImpactFxSubsystem::SpawnConfigured(UNiagaraSystem* Asset, const FVector& Start, const FVector& End,
    const FLinearColor& Tint, float Width, float Intensity, float Seconds, bool bFocus, const FVector4& Layout)
{
    EnsureLoaded(TEXT("SpawnConfigured"));
    if (!FApp::CanEverRender() || !Asset || Start.ContainsNaN() || End.ContainsNaN() || !FMath::IsFinite(Width) || !FMath::IsFinite(Intensity)) { return nullptr; }
    MakeRoom();
    UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Asset, End, FRotator::ZeroRotator, FVector(1.f),
        false, false, ENCPoolMethod::ManualRelease, false);
    if (!Effect)
    {
        UE_LOG(LogLDContent, Warning, TEXT("LD_NIAGARA_FX spawn=failed %s"), *Asset->GetPathName());
        return nullptr;
    }
    Effect->SetVariableVec3(LDImpactFxDetail::UserStart, Start);
    Effect->SetVariableVec3(LDImpactFxDetail::UserEnd, End);
    Effect->SetVariableLinearColor(LDImpactFxDetail::UserTint, Tint);
    Effect->SetVariableFloat(LDImpactFxDetail::UserWidth, Width);
    Effect->SetVariableFloat(LDImpactFxDetail::UserIntensity, Intensity);
    Effect->SetVariableFloat(LDImpactFxDetail::UserDuration, Seconds);
    Effect->SetVariableFloat(LDImpactFxDetail::UserFocus, bFocus ? 1.f : 0.f);
    if (Asset == MiasmaCloud) { Effect->SetVariableVec4(TEXT("User.GroundLayout"), Layout); }
    Effect->Activate(true);
    return Effect;
}

void ULDImpactFxSubsystem::PlayPickup(const FVector& Foot, const FVector& Chest, bool bReduced)
{
    EnsureLoaded(TEXT("PlayPickup"));
    constexpr float Seconds = .65f;
    if (UNiagaraComponent* Effect = SpawnConfigured(RecoveryPickupSystem, Foot, Chest, FLinearColor(.18f, 1.f, .3f),
        65.f, bReduced ? .65f : 1.2f, Seconds, true))
    {
        Track(Effect, nullptr, 0.f);
        Live.Last().StopAfter = Seconds;
    }
}

void ULDImpactFxSubsystem::PlayZapRelease(const FVector& Hand, const LDSliceVfx::FLook& Look, float AgeSeconds)
{
    EnsureLoaded(TEXT("PlayZapRelease"));
    const float Seconds = .3f * Look.Seconds;
    if (AgeSeconds >= Seconds || Look.EffectScale <= 0.f) { return; }
    if (UNiagaraComponent* Effect = SpawnConfigured(ZapReleaseSystem, Hand, Hand, FLinearColor(1.f, .78f, .36f),
        40.f * Look.Size, 1.4f * Look.Glow * Look.EffectScale, Seconds, Look.bFocus))
    {
        Track(Effect, nullptr, AgeSeconds);
        Live.Last().StopAfter = Seconds;
    }
}

void ULDImpactFxSubsystem::SwingTell(const ULDHumanoidVisualComponent& Owner, uint8 Step, const FVector& Feet, const FVector& Facing,
    float WindupSeconds, const LDSliceVfx::FLook& Look, float AgeSeconds)
{
    EnsureLoaded(TEXT("SwingTell"));
    // Too short a windup to read (or one already past) draws nothing rather than a flash.
    if (Step == 0 || !Owner.CanShowImpact() || !FMath::IsFinite(WindupSeconds) || WindupSeconds < .08f || !FMath::IsFinite(AgeSeconds)
        || AgeSeconds >= WindupSeconds || Look.Size <= 0.f || Look.EffectScale <= 0.f) { return; }
    const LDSliceVfx::ESystem System = Step >= 3 ? LDSliceVfx::ESystem::Tell3 : Step == 2 ? LDSliceVfx::ESystem::Tell2 : LDSliceVfx::ESystem::Tell1;
    const FVector Ahead = FVector(Facing.X, Facing.Y, 0.).GetSafeNormal();
    FVector Normal;
    const FVector Floor = GroundUnder(Feet, Normal);
    UNiagaraComponent* Effect = SpawnGenerated(System, Floor, Floor + (Ahead.IsNearlyZero() ? FVector::ForwardVector : Ahead) * 100.f,
        LDSliceVfx::StrikeTint(Look), 70.f * Look.Size, 2.2f * Look.Glow * (Look.bFocus ? 1.f : .7f), WindupSeconds, Look.bFocus);
    if (!Effect) { return; }
    Track(Effect, &Owner, AgeSeconds);
    Live.Last().bTelegraph = true;
    Live.Last().StopAfter = WindupSeconds;
}

void ULDImpactFxSubsystem::Swing(const ULDHumanoidVisualComponent& Owner, uint8 Step, const FVector& Centre, const FVector& Facing,
    const LDSliceVfx::FLook& Look, float AgeSeconds)
{
    EnsureLoaded(TEXT("Swing"));
    if (Step == 0 || !Owner.CanShowImpact() || !FMath::IsFinite(AgeSeconds) || Look.Size <= 0.f || Look.EffectScale <= 0.f) { return; }
    const LDSliceVfx::ESystem System = Step >= 3 ? LDSliceVfx::ESystem::Swing3 : Step == 2 ? LDSliceVfx::ESystem::Swing2 : LDSliceVfx::ESystem::Swing1;
    const FVector Ahead = FVector(Facing.X, Facing.Y, 0.).GetSafeNormal();
    UNiagaraComponent* Effect = SpawnGenerated(System, Centre, Centre + (Ahead.IsNearlyZero() ? FVector::ForwardVector : Ahead) * 100.f,
        LDSliceVfx::StrikeTint(Look), 70.f * Look.Size, 2.2f * Look.Glow * (Look.bFocus ? 1.f : .7f), .4f * Look.Seconds, Look.bFocus);
    if (!Effect) { return; }
    Track(Effect, &Owner, AgeSeconds);
    // Its ribbons spawn once; stopping the emitters lets the system complete when they have faded.
    Live.Last().StopAfter = .4f * Look.Seconds;
}

void ULDImpactFxSubsystem::Hit(const ULDHumanoidVisualComponent& Victim, const FVector& From, const FVector& Chest, bool bFinisher,
    const LDSliceVfx::FLook& Look, float AgeSeconds)
{
    EnsureLoaded(TEXT("Hit"));
    if (!Victim.CanShowImpact() || !FMath::IsFinite(AgeSeconds) || Look.Size <= 0.f || Look.EffectScale <= 0.f) { return; }
    UNiagaraComponent* Effect = SpawnGenerated(bFinisher ? LDSliceVfx::ESystem::HitFinisher : LDSliceVfx::ESystem::HitBasic, From, Chest,
        LDSliceVfx::StrikeTint(Look), 70.f * Look.Size, 2.2f * Look.Glow * (Look.bFocus ? 1.f : .7f), .5f * Look.Seconds, Look.bFocus);
    if (!Effect) { return; }
    Track(Effect, &Victim, AgeSeconds);
    Live.Last().StopAfter = .5f * Look.Seconds;
}

UNiagaraComponent* ULDImpactFxSubsystem::Play(LDSliceVfx::ESystem System, const ULDHumanoidVisualComponent& Owner, const FVector& Start,
    const FVector& End, const FLinearColor& Tint, float Width, float Seconds, const LDSliceVfx::FLook& Look, float AgeSeconds, bool bTelegraph,
    LDImpactFx::EBudget Budget, bool bDecor)
{
    EnsureLoaded(TEXT("Play"));
    if (!FApp::CanEverRender() || !Owner.CanShowImpact() || Start.ContainsNaN() || End.ContainsNaN() || !FMath::IsFinite(AgeSeconds)
        || !FMath::IsFinite(Seconds) || Seconds <= 0.f || AgeSeconds >= Seconds || Look.Size <= 0.f || Look.Seconds <= 0.f || Look.Glow <= 0.f
        || Look.EffectScale <= 0.f) { return nullptr; }
    // A repeat of the same layer on the same owner within the merge window is the one already showing.
    for (const FLive& Shown : Live)
    {
        if (Shown.System == System && Shown.Source.Get() == &Owner && Shown.bTelegraph == bTelegraph && Shown.Ground == 0
            && Shown.InitialAge + Shown.Age < MergeSeconds && Shown.Effect.IsValid()) { return Shown.Effect.Get(); }
    }
    // An instant effect starting out of the local view (grown by LDImpactFx::ViewMarginCm) is skipped; a telegraph never is.
    if (!bTelegraph && Seconds - AgeSeconds <= LDImpactFx::InstantMaxSeconds
        && !LDImpactFx::SpanInView(CurrentView(), Start, End, FMath::IsFinite(Width) ? double(Width) : 0.)) { return nullptr; }
    const float Thin = FMath::Clamp(Look.EffectScale, 0.f, 1.f);
    UNiagaraComponent* Effect = SpawnGenerated(System, Start, End, Tint, Width, 2.2f * Look.Glow * (Look.bFocus ? 1.f : .7f) * (.55f + .45f * Thin),
        Seconds, Look.bFocus);
    if (!Effect) { return nullptr; }
    Track(Effect, &Owner, AgeSeconds);
    FLive& Added = Live.Last();
    Added.bTelegraph = bTelegraph;
    Added.StopAfter = Seconds;
    Added.System = System;
    Added.Budget = bTelegraph ? LDImpactFx::EBudget::Telegraph : Budget;
    Added.bOwn = Look.bOwn;
    Added.bDecor = bDecor;
    EnforceBudget(Added.Budget);
    // Over a full budget the new decoration itself may be the one that went.
    return Live.ContainsByPredicate([Effect](const FLive& Shown) { return Shown.Effect.Get() == Effect; }) ? Effect : nullptr;
}

UNiagaraComponent* ULDImpactFxSubsystem::ShowLoop(USceneComponent& Owner, UNiagaraComponent* Existing, LDSliceVfx::ESystem System,
    const FVector& Start, const FVector& End, const FLinearColor& Tint, float Width, float Intensity, float Seconds, bool bFocus, bool bBodyStatus)
{
    const bool bRotSmoke = bBodyStatus && System == LDSliceVfx::ESystem::RotState;
    const bool bBurn = bBodyStatus && System == LDSliceVfx::ESystem::BurnState;
    const bool bChill = bBodyStatus && System == LDSliceVfx::ESystem::ChillState;
    const bool bAtBodyCentre = bBodyStatus && System == LDSliceVfx::ESystem::ShockState;
    // A worn fluid or chill needs the whole set; a plain loop (a spawn's protection, a marker's glow) only its own system.
    if (bBurn || bChill || bRotSmoke) { EnsureLoaded(TEXT("ShowLoop")); }
    UNiagaraSystem* Wanted = bBurn ? BurnBody.Get() : bChill ? ChillBody.Get() : bRotSmoke ? RotBodySmoke.Get() : GeneratedNow(System);
    if (!FApp::CanEverRender()) { Wanted = nullptr; }
    if ((bBurn || bRotSmoke) && Wanted)
    {
        return ShowBodyFluid(Owner, Existing, bBurn, Start, End, Tint, Width, Intensity, Seconds, bFocus);
    }
    if (IsValid(Existing) && (!Wanted || Existing->GetAsset() != Wanted))
    {
        Existing->DestroyComponent();
        Existing = nullptr;
    }
    if (!Wanted || !Owner.GetOwner()) { return nullptr; }
    const bool bAtFeet = System == LDSliceVfx::ESystem::ShieldState;
    UNiagaraComponent* Effect = Existing;
    if (!IsValid(Effect))
    {
        Effect = NewObject<UNiagaraComponent>(Owner.GetOwner(), NAME_None, RF_Transient);
        if (!Effect) { return nullptr; }
        Effect->SetAutoActivate(false);
        Effect->SetAsset(Wanted);
        // Authored foot and body effects use the attached component's transform.
        Effect->SetAbsolute(!bAtFeet && !bChill && !bAtBodyCentre, true, true);
        Effect->SetupAttachment(&Owner);
        Effect->RegisterComponent();
    }
    if (bChill)
    {
        static const FNiagaraVariable Alpha(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.AllAlpha"));
        const float AuthoredAlpha = Wanted->GetExposedParameters().GetParameterValue<float>(Alpha);
        Effect->SetVariableFloat(Alpha.GetName(), AuthoredAlpha * Intensity / 2.2f);
    }
    else if (bAtFeet || bAtBodyCentre)
    {
        Effect->SetWorldLocation(bAtBodyCentre ? (Start + End) * .5 : Start);
    }
    else
    {
        Effect->SetVariableVec3(LDImpactFxDetail::UserStart, Start);
        Effect->SetVariableVec3(LDImpactFxDetail::UserEnd, End);
        Effect->SetVariableLinearColor(LDImpactFxDetail::UserTint, Tint);
        Effect->SetVariableFloat(LDImpactFxDetail::UserWidth, Width);
        Effect->SetVariableFloat(LDImpactFxDetail::UserIntensity, Intensity);
        Effect->SetVariableFloat(LDImpactFxDetail::UserDuration, Seconds);
        Effect->SetVariableFloat(LDImpactFxDetail::UserFocus, bFocus ? 1.f : 0.f);
    }
    // A worn effect must last for the status even if an authored Niagara cycle completes first.
    if (!Effect->IsActive() || (bBodyStatus && Effect->IsComplete())) { Effect->Activate(true); }
    return Effect;
}

const LDImpactFx::FViewVolume& ULDImpactFxSubsystem::CurrentView() const
{
    if (ViewFrame == GFrameCounter) { return CachedView; }
    ViewFrame = GFrameCounter;
    CachedView = LDImpactFx::FViewVolume();
    CachedFocus = FVector::ZeroVector;
    APlayerController* Local = GEngine && GetWorld() ? GEngine->GetFirstLocalPlayerController(GetWorld()) : nullptr;
    const APlayerCameraManager* Camera = Local ? Local->PlayerCameraManager.Get() : nullptr;
    // Before the camera's first update there is no view to cull against.
    if (!Camera || Camera->GetCameraCacheTime() <= 0.f) { return CachedView; }
    int32 ViewWidth = 0, ViewHeight = 0;
    Local->GetViewportSize(ViewWidth, ViewHeight);
    if (ViewWidth <= 0 || ViewHeight <= 0) { return CachedView; }
    const FMinimalViewInfo& Pov = Camera->GetCameraCacheView();
    CachedView = LDImpactFx::MakeViewVolume(Pov.Location, Pov.Rotation, Pov.FOV, double(ViewWidth) / double(ViewHeight),
        Pov.ProjectionMode == ECameraProjectionMode::Orthographic, Pov.OrthoWidth);
    const AActor* Target = Local->GetViewTarget();
    CachedFocus = Target ? Target->GetActorLocation() : Pov.Location;
    return CachedView;
}

UNiagaraComponent* ULDImpactFxSubsystem::ShowBodyFluid(USceneComponent& Owner, UNiagaraComponent* Existing, bool bBurn, const FVector& Start,
    const FVector& End, const FLinearColor& Tint, float Width, float Intensity, float Seconds, bool bOwn)
{
    if (!Owner.GetOwner()) { return nullptr; }
    UNiagaraSystem* FluidAsset = bBurn ? BurnBody.Get() : RotBodySmoke.Get();
    UNiagaraSystem* LightAsset = GetSystem(bBurn ? LDSliceVfx::ESystem::BurnState : LDSliceVfx::ESystem::RotState);
    FFluidWearer* Wearer = Wearers.FindByPredicate([&Owner, bBurn](const FFluidWearer& Worn) { return Worn.Owner.Get() == &Owner && Worn.bBurn == bBurn; });
    const bool bNew = Wearer == nullptr;
    if (bNew)
    {
        Wearer = &Wearers.AddDefaulted_GetRef();
        Wearer->Owner = &Owner;
        Wearer->bBurn = bBurn;
    }
    // The caller's handle from an earlier wearer of this body: kept if it is this body's light layer or original system.
    if (IsValid(Existing) && Existing != Wearer->Light.Get() && Existing != Wearer->Fluid.Get())
    {
        if (Existing->GetAttachParent() == &Owner && LightAsset && Existing->GetAsset() == LightAsset && !Wearer->Light.IsValid()) { Wearer->Light = Existing; }
        else if (Existing->GetAttachParent() == &Owner && Existing->GetAsset() == FluidAsset && !Wearer->Fluid.IsValid()) { Wearer->Fluid = Existing; }
        else { Existing->DestroyComponent(); }
    }
    if (!Wearer->Light.IsValid() && LightAsset)
    {
        UNiagaraComponent* Light = NewObject<UNiagaraComponent>(Owner.GetOwner(), NAME_None, RF_Transient);
        if (Light)
        {
            Light->SetAutoActivate(false);
            Light->SetAsset(LightAsset);
            Light->SetAbsolute(true, true, true);
            Light->SetupAttachment(&Owner);
            Light->RegisterComponent();
            Wearer->Light = Light;
        }
    }
    Wearer->Start = Start;
    Wearer->End = End;
    Wearer->Tint = Tint;
    Wearer->Width = Width;
    Wearer->Intensity = Intensity;
    Wearer->Seconds = Seconds;
    Wearer->bOwn = bOwn;
    const bool bWasWorn = Wearer->bWorn;
    Wearer->bWorn = true;
    Wearer->SeenAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.;
    Wearer->bInView = !Owner.GetOwner()->IsHidden() && LDImpactFx::InView(CurrentView(), (Start + End) * .5);
    // A new or returning wearer takes a free hero slot at once; the per-frame pass (UpdateWearers) keeps the slots current.
    if (bNew || !bWasWorn) { AssignHeroes(); }
    ApplyWearer(*Wearer, true);
    UNiagaraComponent* Handle = Wearer->Light.Get();
    return Handle ? Handle : Wearer->Fluid.Get();
}

void ULDImpactFxSubsystem::ApplyWearer(FFluidWearer& Wearer, bool bParameters)
{
    USceneComponent* Owner = Wearer.Owner.Get();
    UNiagaraSystem* FluidAsset = Wearer.bBurn ? BurnBody.Get() : RotBodySmoke.Get();
    const bool bShow = Owner && Owner->GetOwner() && Wearer.bWorn && Wearer.bInView && FApp::CanEverRender();
    const bool bFluidShown = bShow && Wearer.bHero && FluidAsset;
    const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.;
    UNiagaraComponent* Fluid = Wearer.Fluid.Get();
    if (bFluidShown)
    {
        const bool bCreated = !Fluid;
        if (bCreated)
        {
            MakeFluidRoom(Wearer.bBurn);
            Fluid = NewObject<UNiagaraComponent>(Owner->GetOwner(), NAME_None, RF_Transient);
            if (Fluid)
            {
                Fluid->SetAutoActivate(false);
                Fluid->SetAsset(FluidAsset);
                // Authored body effects use the attached component's transform.
                Fluid->SetAbsolute(false, true, true);
                Fluid->SetupAttachment(Owner);
                Fluid->RegisterComponent();
                Wearer.Fluid = Fluid;
            }
        }
        if (Fluid)
        {
            if (bParameters || bCreated)
            {
                Fluid->SetWorldLocation(Wearer.bBurn ? (Wearer.Start + Wearer.End) * .5 : Wearer.Start);
                if (Wearer.bBurn)
                {
                    static const FNiagaraVariable Density(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Density"));
                    const float BaseDensity = FluidAsset->GetExposedParameters().GetParameterValue<float>(Density);
                    Fluid->SetVariableFloat(Density.GetName(), BaseDensity * Wearer.Intensity / 2.2f);
                }
            }
            if (!Fluid->IsVisible()) { Fluid->SetVisibility(true); }
            if (!Fluid->IsActive() || Fluid->IsComplete())
            {
                // Only a new instance (or one the engine completed) starts afresh: a running or parked one is never reset, so its
                // Grid3D data is never reallocated. The gas emitter reads its grid resolution on this start.
                static const FNiagaraVariable Resolution(FNiagaraTypeDefinition::GetIntDef(), TEXT("User.ResolutionMaxAxis"));
                const int32 Authored = FluidAsset->GetExposedParameters().GetParameterValue<int32>(Resolution);
                int32 Previous = Authored;
                Fluid->GetOverrideParameters().GetParameterValue(Previous, Resolution);
                int32 Next = Wearer.bBurn ? FMath::Min(LDImpactFx::BurnFluidResolution, Authored) : Authored;
                const APlayerController* Local = !Wearer.bBurn && !Wearer.bOwn && GEngine ? GEngine->GetFirstLocalPlayerController(GetWorld()) : nullptr;
                if (Local)
                {
                    int32 ViewWidth = 0, ViewHeight = 0;
                    Local->GetViewportSize(ViewWidth, ViewHeight);
                    FVector2D FootPixel, HeadPixel;
                    if (ViewHeight > 0 && Local->ProjectWorldLocationToScreen(Wearer.Start, FootPixel) && Local->ProjectWorldLocationToScreen(Wearer.End, HeadPixel))
                    {
                        const double ScreenHeight = FVector2D::Distance(HeadPixel, FootPixel) / ViewHeight;
                        const double Limit = Previous < Authored ? .065 : .05;
                        if (ScreenHeight < Limit) { Next = FMath::Min(120, Authored); }
                    }
                }
                if (Next != Previous) { Fluid->SetVariableInt(Resolution.GetName(), Next); }
                UE_LOG(LogLDContent, Verbose, TEXT("Body %s grid activation owner=%s own=%d resolution=%d"), Wearer.bBurn ? TEXT("fire") : TEXT("rot"),
                    *GetNameSafe(Owner->GetOwner()), int32(Wearer.bOwn), Next);
                Fluid->Activate(true);
            }
            else if (Fluid->IsPaused()) { Fluid->SetPaused(false); }
            Wearer.ParkedAt = -1.;
        }
    }
    else if (Fluid)
    {
        // Parked: paused (its simulation and Grid3D data kept) and hidden until this body shows it again.
        if (Fluid->IsActive() && !Fluid->IsComplete() && !Fluid->IsPaused()) { Fluid->SetPaused(true); }
        if (Fluid->IsVisible()) { Fluid->SetVisibility(false); }
        if (Wearer.ParkedAt < 0.) { Wearer.ParkedAt = Now; }
    }
    UNiagaraComponent* Light = Wearer.Light.Get();
    if (!Light) { return; }
    if (bShow && !bFluidShown)
    {
        if (bParameters || !Light->IsActive())
        {
            Light->SetVariableVec3(LDImpactFxDetail::UserStart, Wearer.Start);
            Light->SetVariableVec3(LDImpactFxDetail::UserEnd, Wearer.End);
            Light->SetVariableLinearColor(LDImpactFxDetail::UserTint, Wearer.Tint);
            Light->SetVariableFloat(LDImpactFxDetail::UserWidth, Wearer.Width);
            Light->SetVariableFloat(LDImpactFxDetail::UserIntensity, Wearer.Intensity);
            Light->SetVariableFloat(LDImpactFxDetail::UserDuration, Wearer.Seconds);
            Light->SetVariableFloat(LDImpactFxDetail::UserFocus, Wearer.bOwn ? 1.f : 0.f);
        }
        if (!Light->IsActive() || Light->IsComplete()) { Light->Activate(true); }
    }
    else if (Light->IsActive()) { Light->DeactivateImmediate(); }
}

void ULDImpactFxSubsystem::BudgetEffectLights()
{
    UWorld* World = GetWorld();
    if (!World || !FApp::CanEverRender()) { return; }
    const double Now = World->GetTimeSeconds();
    if (LightBudgetAt >= 0. && Now - LightBudgetAt < LDImpactFx::LightBudgetSeconds && Now >= LightBudgetAt) { return; }
    LightBudgetAt = Now;
    CurrentView();
    const FName Gate(LDImpactFx::EffectLightParameter);
    const FNiagaraVariable GateVariable(FNiagaraTypeDefinition::GetBoolDef(), Gate);
    const APlayerController* Local = GEngine ? GEngine->GetFirstLocalPlayerController(World) : nullptr;
    const AActor* OwnPawn = Local ? Local->GetPawn() : nullptr;
    TArray<UNiagaraComponent*, TInlineAllocator<32>> Gated;
    TArray<LDImpactFx::FLightCandidate, TInlineAllocator<32>> Candidates;
    for (TObjectIterator<UNiagaraComponent> It; It; ++It)
    {
        UNiagaraComponent* Effect = *It;
        if (!IsValid(Effect) || Effect->GetWorld() != World || !Effect->IsRegistered()) { continue; }
        UNiagaraSystem* Asset = Effect->GetAsset();
        if (!Asset) { continue; }
        bool* Known = LightGated.Find(Asset);
        if (!Known) { Known = &LightGated.Add(Asset, Asset->GetExposedParameters().IndexOf(GateVariable) != INDEX_NONE); }
        if (!*Known) { continue; }
        // An idle, paused or hidden system sheds no light: it keeps no slot (and is switched off, so it never wakes lit).
        if (!Effect->IsActive() || Effect->IsComplete() || Effect->IsPaused() || !Effect->IsVisible()
            || (Effect->GetOwner() && Effect->GetOwner()->IsHidden()))
        {
            if (LitEffects.Remove(Effect) > 0) { Effect->SetVariableBool(Gate, false); }
            continue;
        }
        Gated.Add(Effect);
        LDImpactFx::FLightCandidate& Candidate = Candidates.AddDefaulted_GetRef();
        Candidate.bLit = LitEffects.Contains(Effect);
        Candidate.bOwn = OwnPawn && (Effect->GetOwner() == OwnPawn || Effect->GetAttachmentRootActor() == OwnPawn);
        Candidate.Distance = CachedView.bValid ? FVector::Dist(Effect->GetComponentLocation(), CachedFocus) : 0.;
    }
    const TArray<bool> Shown = LDImpactFx::EffectLightsShown(Candidates);
    TSet<TWeakObjectPtr<UNiagaraComponent>> Lit;
    for (int32 Index = 0; Index < Gated.Num(); ++Index)
    {
        // Written only on a change: a fresh instance starts from the asset's default (on) and is switched off at once if over.
        const bool bWasLit = Candidates[Index].bLit;
        if (Shown[Index]) { Lit.Add(Gated[Index]); }
        if (Shown[Index] != bWasLit || !Shown[Index]) { Gated[Index]->SetVariableBool(Gate, Shown[Index]); }
    }
    LitEffects = MoveTemp(Lit);
    // Systems unloaded since: forget them.
    for (auto It = LightGated.CreateIterator(); It; ++It) { if (!It.Key().IsValid()) { It.RemoveCurrent(); } }
}

void ULDImpactFxSubsystem::AssignHeroes()
{
    CurrentView();
    // One candidate per body: a body wearing both a burn and a rot takes one slot for both.
    TArray<const AActor*, TInlineAllocator<16>> HeroBodies;
    TArray<LDImpactFx::FHeroCandidate> Candidates;
    TArray<int32, TInlineAllocator<16>> BodyOf;
    BodyOf.Init(INDEX_NONE, Wearers.Num());
    for (int32 Index = 0; Index < Wearers.Num(); ++Index)
    {
        const FFluidWearer& Wearer = Wearers[Index];
        const USceneComponent* Owner = Wearer.Owner.Get();
        if (!Wearer.bWorn || !Owner || !Owner->GetOwner()) { continue; }
        int32 Body = HeroBodies.Find(Owner->GetOwner());
        if (Body == INDEX_NONE)
        {
            Body = HeroBodies.Add(Owner->GetOwner());
            LDImpactFx::FHeroCandidate& Added = Candidates.AddDefaulted_GetRef();
            Added.bInView = false;
            Added.Distance = CachedView.bValid ? FVector::Dist(Owner->GetComponentLocation(), CachedFocus) : 0.;
        }
        LDImpactFx::FHeroCandidate& Candidate = Candidates[Body];
        Candidate.bOwn |= Wearer.bOwn;
        Candidate.bInView |= Wearer.bInView;
        Candidate.bHero |= Wearer.bHero;
        BodyOf[Index] = Body;
    }
    const TArray<bool> Heroes = LDImpactFx::HeroFluidShown(Candidates);
    for (int32 Index = 0; Index < Wearers.Num(); ++Index) { Wearers[Index].bHero = BodyOf[Index] != INDEX_NONE && Heroes[BodyOf[Index]]; }
}

void ULDImpactFxSubsystem::MakeFluidRoom(bool bBurn)
{
    for (;;)
    {
        int32 Count = 0, Oldest = INDEX_NONE;
        for (int32 Index = 0; Index < Wearers.Num(); ++Index)
        {
            const FFluidWearer& Wearer = Wearers[Index];
            if (Wearer.bBurn != bBurn || !Wearer.Fluid.IsValid()) { continue; }
            ++Count;
            if (Wearer.ParkedAt >= 0. && (Oldest == INDEX_NONE || Wearer.ParkedAt < Wearers[Oldest].ParkedAt)) { Oldest = Index; }
        }
        if (Count < LDImpactFx::FluidPoolCap || Oldest == INDEX_NONE) { return; }
        Wearers[Oldest].Fluid->DestroyComponent();
        Wearers[Oldest].Fluid = nullptr;
        Wearers[Oldest].ParkedAt = -1.;
    }
}

void ULDImpactFxSubsystem::UpdateWearers()
{
    if (Wearers.IsEmpty()) { return; }
    const LDImpactFx::FViewVolume& View = CurrentView();
    const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.;
    for (int32 Index = Wearers.Num() - 1; Index >= 0; --Index)
    {
        FFluidWearer& Wearer = Wearers[Index];
        const USceneComponent* Owner = Wearer.Owner.Get();
        if (!Owner || !Owner->GetOwner() || Owner->GetOwner()->IsActorBeingDestroyed())
        {
            if (UNiagaraComponent* Fluid = Wearer.Fluid.Get()) { Fluid->DestroyComponent(); }
            if (UNiagaraComponent* Light = Wearer.Light.Get()) { Light->DestroyComponent(); }
            Wearers.RemoveAtSwap(Index, EAllowShrinking::No);
            continue;
        }
        if (Wearer.bWorn && !Wearer.Light.IsValid() && Now - Wearer.SeenAt > 1.)
        {
            Wearer.bWorn = false;
            Wearer.bHero = false;
        }
        if (Wearer.ParkedAt >= 0. && Now - Wearer.ParkedAt > LDImpactFx::FluidParkedSeconds)
        {
            if (UNiagaraComponent* Fluid = Wearer.Fluid.Get()) { Fluid->DestroyComponent(); }
            Wearer.Fluid = nullptr;
            Wearer.ParkedAt = -1.;
        }
        if (!Wearer.bWorn && !Wearer.Fluid.IsValid())
        {
            // Nothing kept: the caller's handle (the light layer) is adopted again by its next ShowLoop.
            Wearers.RemoveAtSwap(Index, EAllowShrinking::No);
            continue;
        }
        // A hidden body's loop counts as out of view: it parks rather than simulating unseen.
        Wearer.bInView = !Owner->GetOwner()->IsHidden() && LDImpactFx::InView(View, (Wearer.Start + Wearer.End) * .5);
    }
    AssignHeroes();
    for (FFluidWearer& Wearer : Wearers) { ApplyWearer(Wearer, false); }
}

void ULDImpactFxSubsystem::RestLoop(UNiagaraComponent* Effect)
{
    if (!IsValid(Effect)) { return; }
    FFluidWearer* Wearer = Wearers.FindByPredicate([Effect](const FFluidWearer& Worn) { return Worn.Light.Get() == Effect || Worn.Fluid.Get() == Effect; });
    if (!Wearer)
    {
        if (Effect->IsActive()) { Effect->DeactivateImmediate(); }
        return;
    }
    if (!Wearer->bWorn) { return; }
    Wearer->bWorn = false;
    Wearer->bHero = false;
    ApplyWearer(*Wearer, false);
}

void ULDImpactFxSubsystem::PruneReactions()
{
    for (int32 Index = Reactions.Num() - 1; Index >= 0; --Index)
    {
        const bool bAlive = Reactions[Index].Effects.ContainsByPredicate([](const TWeakObjectPtr<UNiagaraComponent>& Effect)
        { return Effect.IsValid() && !Effect->IsComplete(); });
        if (!bAlive) { Reactions.RemoveAtSwap(Index, EAllowShrinking::No); }
    }
}

void ULDImpactFxSubsystem::EndReaction(int32 Index)
{
    for (const TWeakObjectPtr<UNiagaraComponent>& Shown : Reactions[Index].Effects)
    {
        if (UNiagaraComponent* Effect = Shown.Get())
        {
            Effect->DeactivateImmediate();
            Effect->DestroyComponent();
        }
    }
    Reactions.RemoveAtSwap(Index, EAllowShrinking::No);
}

bool ULDImpactFxSubsystem::PlayReactionEvent(uint8 Reaction, LDSliceVfx::EBodyEvent Part, const FVector& At, bool bPriority, float AgeSeconds)
{
    if (!FApp::CanEverRender() || !GetWorld() || At.ContainsNaN() || uint8(Part) >= uint8(LDSliceVfx::EBodyEvent::Count) || !FMath::IsFinite(AgeSeconds)) { return false; }
    EnsureLoaded(TEXT("PlayReactionEvent"));
    PruneReactions();
    const LDImpactFx::FViewVolume& View = CurrentView();
    LDImpactFx::FReactionBurst Arrived;
    Arrived.Reaction = Reaction;
    Arrived.Part = uint8(Part);
    Arrived.At = At;
    Arrived.StartedAt = GetWorld()->GetTimeSeconds();
    Arrived.bPriority = bPriority;
    Arrived.bInView = LDImpactFx::InView(View, At);
    Arrived.DistanceSq = View.bValid ? FVector::DistSquared(At, CachedFocus) : 0.;
    TArray<LDImpactFx::FReactionBurst> Shown;
    Shown.Reserve(Reactions.Num());
    for (FReactionLive& Burst : Reactions)
    {
        Burst.Burst.bInView = LDImpactFx::InView(View, Burst.Burst.At);
        Burst.Burst.DistanceSq = View.bValid ? FVector::DistSquared(Burst.Burst.At, CachedFocus) : 0.;
        Shown.Add(Burst.Burst);
    }
    // A true duplicate is the live burst: one full original effect shows for it.
    if (LDImpactFx::FindDuplicateBurst(Shown, Arrived) != INDEX_NONE) { return false; }
    if (!Arrived.bInView && LDImpactFx::CullsOutOfView(Part)) { return false; }
    const int32 Drop = LDImpactFx::PickReactionDrop(Shown, Arrived);
    if (Drop == Shown.Num()) { return false; }
    if (Drop != INDEX_NONE) { EndReaction(Drop); }
    TArray<TWeakObjectPtr<UNiagaraComponent>> Spawned;
    PlayBodyEventLayers(Part, At, nullptr, nullptr, AgeSeconds, FRotator::ZeroRotator, &Spawned);
    if (Spawned.IsEmpty()) { return false; }
    FReactionLive& Added = Reactions.AddDefaulted_GetRef();
    Added.Burst = Arrived;
    Added.Effects = MoveTemp(Spawned);
    return true;
}

UNiagaraComponent* ULDImpactFxSubsystem::PlayFree(LDSliceVfx::ESystem System, const FVector& Start, const FVector& End, const FLinearColor& Tint,
    float Width, float Seconds, const LDSliceVfx::FLook& Look)
{
    EnsureLoaded(TEXT("PlayFree"));
    if (!FApp::CanEverRender() || Start.ContainsNaN() || End.ContainsNaN() || !FMath::IsFinite(Seconds) || Seconds <= 0.f || Look.Size <= 0.f
        || Look.Glow <= 0.f || Look.EffectScale <= 0.f) { return nullptr; }
    const float Thin = FMath::Clamp(Look.EffectScale, 0.f, 1.f);
    UNiagaraComponent* Effect = SpawnGenerated(System, Start, End, Tint, Width, 2.2f * Look.Glow * (Look.bFocus ? 1.f : .7f) * (.55f + .45f * Thin), Seconds, Look.bFocus);
    if (!Effect) { return nullptr; }
    Track(Effect, nullptr, 0.f);
    Live.Last().StopAfter = Seconds;
    return Effect;
}

UNiagaraSystem* ULDImpactFxSubsystem::LoadPack(LDSliceVfx::EPack Pack)
{
    const int32 Index = int32(Pack);
    if (!bPackTried[Index])
    {
        bPackTried[Index] = true;
        PackSystems[Index] = LoadObject<UNiagaraSystem>(nullptr, LDSliceVfx::EditablePackPath(Pack), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!PackSystems[Index]) { UE_LOG(LogLDContent, Warning, TEXT("LD_PACK_FX missing %s; its layer is not shown"), LDSliceVfx::EditablePackPath(Pack)); }
        else
        {
            FString Names;
            for (const FNiagaraEmitterHandle& Handle : PackSystems[Index]->GetEmitterHandles()) { Names += Handle.GetName().ToString() + TEXT(" "); }
            UE_LOG(LogLDContent, Display, TEXT("LD_PACK_FX loaded %s emitters=[%s]"), LDSliceVfx::EditablePackPath(Pack), *Names);
        }
    }
    return PackSystems[Index];
}

void ULDImpactFxSubsystem::RuntimeLabelLayers(const TCHAR* LabelName, TArray<FSoftObjectPath>& Out)
{
    Out.Reset();
    if (!LabelName || !UAssetManager::IsInitialized()) { return; }
    UAssetManager::Get().GetPrimaryAssetLoadList(Out, FPrimaryAssetId(TEXT("PrimaryAssetLabel"), FName(LabelName)),
        {FName(TEXT("Explicit"))}, false);
    // The load list starts with the primary asset itself: the label stays out, only its layers are runtime assets.
    const FName LabelPackage = LDImpactFxDetail::BodyEventLabelPath(LabelName).GetLongPackageFName();
    Out.RemoveAll([LabelPackage](const FSoftObjectPath& Each) { return Each.IsNull() || Each.GetLongPackageFName() == LabelPackage; });
}

TConstArrayView<TObjectPtr<UNiagaraSystem>> ULDImpactFxSubsystem::BodyEventLayers(int32 Event) const
{
    if (Event < 0 || Event >= int32(LDSliceVfx::EBodyEvent::Count)) { return {}; }
    const int32 First = FMath::Clamp(BodyEventFirst[Event], 0, BodyEventSystems.Num());
    const int32 End = FMath::Clamp(BodyEventFirst[Event + 1], First, BodyEventSystems.Num());
    return TConstArrayView<TObjectPtr<UNiagaraSystem>>(BodyEventSystems.GetData() + First, End - First);
}

UNiagaraSystem* ULDImpactFxSubsystem::GetChargeSystem() const
{
    EnsureLoaded(TEXT("GetChargeSystem"));
    const TConstArrayView<TObjectPtr<UNiagaraSystem>> Charge = BodyEventLayers(int32(LDSliceVfx::EBodyEvent::PlayerCharge));
    return Charge.Num() == 1 ? Charge[0].Get() : nullptr;
}

UNiagaraSystem* ULDImpactFxSubsystem::GetSkillProjectileFlight() const
{
    EnsureLoaded(TEXT("GetSkillProjectileFlight"));
    const TConstArrayView<TObjectPtr<UNiagaraSystem>> Flight = BodyEventLayers(int32(LDSliceVfx::EBodyEvent::SkillProjectileFlight));
    return Flight.Num() == 1 ? Flight[0].Get() : nullptr;
}

UNiagaraSystem* ULDImpactFxSubsystem::GetPlayerDeathSystem() const
{
    EnsureLoaded(TEXT("GetPlayerDeathSystem"));
    return PlayerDeathSystem;
}

double ULDImpactFxSubsystem::NativeFlightSpeedCmPerSec(const FLDDemoContentDefinitions* Definitions)
{
    // 淫人王 step 2: every directional flight leaves at DUEL.ProjectileSpeed (LDCombatDuel::ShapeRelease).
    if (Definitions && Definitions->Combat.bProjectile && Definitions->Combat.ProjectileSpeedCmPerSec > 0.)
    {
        return Definitions->Combat.ProjectileSpeedCmPerSec;
    }
    if (Definitions)
    {
        for (const FLDDemoAbilityDefinition& Ability : Definitions->Abilities)
        {
            const FLDDemoRational& Speed = Ability.Target.ProjectileSpeedCmPerSec;
            if (Ability.GetNativeId() == ELDDemoAbilityId::CraftQDirectional && Ability.Target.Mode == ELDDemoTargetMode::DirectionProjectile
                && Speed.Numerator > 0 && Speed.Denominator > 0)
            { return double(Speed.Numerator) / double(Speed.Denominator); }
        }
    }
    return LDObservation::SkillFlightCoreSpeedCmPerSecond;
}

double ULDImpactFxSubsystem::GetSkillProjectileSpeedCmPerSec() const
{
    const_cast<ULDImpactFxSubsystem*>(this)->LoadContent();
    return NativeFlightSpeedCmPerSec(Content ? &Content->Get() : nullptr);
}

void ULDImpactFxSubsystem::ApplyFogAndFreezeVisualSize(UNiagaraComponent& Effect)
{
    LDImpactFxDetail::SetReactionVisualSize(Effect, LDImpactFxDetail::FogAndFreezeVisualSize);
}

void ULDImpactFxSubsystem::PlayFreezeOrb(ULDHumanoidVisualComponent& Body, const FVector& Chest)
{
    if (!FApp::CanEverRender() || !Body.CanShowImpact() || Chest.ContainsNaN()) { return; }
    EnsureLoaded(TEXT("PlayFreezeOrb"));
    const TConstArrayView<TObjectPtr<UNiagaraSystem>> OrbLayers = BodyEventLayers(int32(LDSliceVfx::EBodyEvent::FreezeOrb));
    if (OrbLayers.Num() != 1 || LocalEffectScale() <= 0.f) { return; }
    UNiagaraSystem* Orb = OrbLayers[0].Get();
    if (!Orb) { return; }
    MakeRoom();
    UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(Orb, &Body, NAME_None, Chest, FRotator::ZeroRotator,
        EAttachLocation::KeepWorldPosition, false, true, ENCPoolMethod::ManualRelease, false);
    if (!Effect) { return; }
    Track(Effect, &Body, 0.f);
    Live.Last().bFreezeOrb = true;
    ApplyFogAndFreezeVisualSize(*Effect);
}

void ULDImpactFxSubsystem::PlayBodyEvent(LDSliceVfx::EBodyEvent Event, const FVector& At, USceneComponent* Anchor,
    const ULDHumanoidVisualComponent* CastSource, float AgeSeconds, const FRotator& Rotation)
{
    // An instant event starting out of the local view is skipped (LDImpactFx::CullsOutOfView); in view it plays as authored.
    if (LDImpactFx::CullsOutOfView(Event) && !At.ContainsNaN() && !LDImpactFx::InView(CurrentView(), At)) { return; }
    PlayBodyEventLayers(Event, At, Anchor, CastSource, AgeSeconds, Rotation, nullptr);
}

void ULDImpactFxSubsystem::PlayBodyEventLayers(LDSliceVfx::EBodyEvent Event, const FVector& At, USceneComponent* Anchor,
    const ULDHumanoidVisualComponent* CastSource, float AgeSeconds, const FRotator& Rotation, TArray<TWeakObjectPtr<UNiagaraComponent>>* OutSpawned)
{
    const int32 Index = int32(Event);
    if (!FApp::CanEverRender() || At.ContainsNaN() || Index < 0 || Index >= int32(LDSliceVfx::EBodyEvent::Count)) { return; }
    if (CastSource && (!CastSource->CanShowImpact() || !FMath::IsFinite(AgeSeconds) || AgeSeconds >= .2f)) { return; }
    const TConstArrayView<TObjectPtr<UNiagaraSystem>> EventLayers = EventLayersNow(Index);
    const float Strength = FMath::Clamp(LocalEffectScale(), 0.f, 1.f);
    if (EventLayers.IsEmpty() || Strength <= 0.f) { return; }
    using EEvent = LDSliceVfx::EBodyEvent;
    const bool bMelt = Event == EEvent::MeltHail || Event == EEvent::MeltMeteor;
    if (bMelt && AgeSeconds >= LDSliceVfx::MeltDurationSeconds) { return; }
    const bool bScaleReaction = Event == EEvent::Shatter || Event == EEvent::Conduct
        || Event == EEvent::CorrodeFeet || Event == EEvent::CorrodeBody
        || Event == EEvent::MethaneFeet || Event == EEvent::MethaneBody;
    const float EventScale = Event == EEvent::PlayerDash ? .8f : 1.f;
    const FVector Scale(EventScale * (.6f + .4f * Strength));
    // P3-F: a shield break or a critical without a cast source is a short hit effect like any other: it joins the pool's
    // hit budget (others' before the own body's when it must go) instead of standing outside the MaxBursts cap.
    const bool bHitBudget = !CastSource && (Event == EEvent::ShieldBreak || Event == EEvent::Critical);
    bool bOwnEvent = false;
    if (bHitBudget)
    {
        for (TObjectIterator<ULDHumanoidVisualComponent> It; It && !bOwnEvent; ++It)
        { bOwnEvent = It->GetWorld() == GetWorld() && It->IsOwnBody() && It->GetComponentLocation().Equals(At, 1.); }
    }
    for (const TObjectPtr<UNiagaraSystem>& Layer : EventLayers)
    {
        if (UNiagaraSystem* System = Layer.Get())
        {
            const FName AssetName = System->GetFName();
            const bool bDragon = Event == EEvent::Shatter && (AssetName == TEXT("NS_IcebergDragon") || AssetName == TEXT("NS_IcebergDragon_Trial"));
            const bool bHoop = Event == EEvent::Shatter && (AssetName == TEXT("NS_AOE_LightningHoop") || AssetName == TEXT("NS_AOE_LightningHoop_Trial"));
            const bool bSleep = Event == EEvent::FreezeIce && AssetName == TEXT("NS_SleepInFreeze");
            const auto AuthoredSeconds = [System](FName Parameter, float Default)
            {
                float Value = Default;
                System->GetExposedParameters().GetParameterValue(Value, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Parameter));
                return FMath::IsFinite(Value) && Value >= 0.f ? Value : Default;
            };
            float EmissionSeconds = Event == EEvent::Cleanse ? 1.f : (Event == EEvent::Overload || Event == EEvent::MethaneFeet) ? 5.f : 0.f;
            const bool bFogBurst = Event == EEvent::FogFeet || Event == EEvent::FogTorso;
            const bool bLoopingReactionBurst = bFogBurst && System->IsLooping();
            if (Event == EEvent::PlayerDash && System->IsLooping())
            {
                // Its nine emitters run once (up to one second), but the system clock loops. Let their tails finish.
                EmissionSeconds = 1.1f;
            }
            else if (Event == EEvent::Ferment)
            {
                // These systems can sustain individual emitters even when the system reports a single loop.
                EmissionSeconds = 3.5f;
            }
            else if (bLoopingReactionBurst)
            {
                // End looping emission after the original reaction burst window, then let particles drain.
                EmissionSeconds = 1.4f;
            }
            else if (bDragon)
            {
                // The dragon's System State defines one cycle as twice its exposed travel time.
                EmissionSeconds = FMath::Max(.05f, 2.f * AuthoredSeconds(TEXT("User._TravelTime"), .7f));
            }
            else if (bHoop)
            {
                // The trial stops new emission after the ring and delayed glow. Existing particles finish naturally.
                EmissionSeconds = FMath::Max(AuthoredSeconds(TEXT("User.EmissionDurationSeconds"), 5.f), FMath::Max3(AuthoredSeconds(TEXT("User.AoeDuration"), 2.f),
                    AuthoredSeconds(TEXT("User.AoeVfxDuration"), 2.f),
                    AuthoredSeconds(TEXT("User.RemainVfx_Delay"), 0.f) + AuthoredSeconds(TEXT("User.RemainVFX_Duration"), 2.f)));
            }
            else if (bSleep)
            {
                // This source sustains the frozen pose indefinitely. Leave time for the author's exit animation after the hold.
                EmissionSeconds = AuthoredSeconds(TEXT("User.SustainTime"), 3.75f) + 1.25f;
            }
            // A timed component must not be recycled before its stop callback; a reaction burst's (OutSpawned) is never pooled.
            const bool bTracked = CastSource || bHitBudget;
            const ENCPoolMethod Pool = bTracked ? ENCPoolMethod::ManualRelease
                : (OutSpawned || EmissionSeconds > 0.f || bMelt) ? ENCPoolMethod::None : ENCPoolMethod::AutoRelease;
            if (bTracked) { MakeRoom(); }
            UNiagaraComponent* Effect = Anchor ? UNiagaraFunctionLibrary::SpawnSystemAttached(System, Anchor, NAME_None, At,
                Rotation, Scale, EAttachLocation::KeepWorldPosition, !bTracked, Pool, true, false)
                : UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, At, Rotation, Scale, !bTracked, true, Pool, false);
            if (Effect && OutSpawned) { OutSpawned->Add(Effect); }
#if WITH_DEV_AUTOMATION_TESTS
            if (Effect && bFogBurst && FParse::Param(FCommandLine::Get(), TEXT("LDDemoArtCapture")))
            {
                UE_LOG(LogTemp, Display, TEXT("LD_FOG_LAYER frame=%llu asset=%s at=%s looping=%d"), GFrameCounter,
                    *System->GetPathName(), *Effect->GetComponentLocation().ToString(), int32(bLoopingReactionBurst));
            }
            if (Effect && Event == EEvent::Ferment && FParse::Param(FCommandLine::Get(), TEXT("LDDemoArtCapture")))
            {
                UE_LOG(LogTemp, Display, TEXT("LD_FERMENT_LAYER frame=%llu system=%s at=%s stopAfter=%.2f"), GFrameCounter,
                    *System->GetPathName(), *Effect->GetComponentLocation().ToString(), EmissionSeconds);
            }
            if (Effect && Event == EEvent::SkillProjectileImpact && FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
            {
                UE_LOG(LogTemp, Log, TEXT("LD_FAN_BURST frame=%llu asset=%s at=%s attached=%d"), GFrameCounter, *AssetName.ToString(), *Effect->GetComponentLocation().ToString(), int32(Effect->GetAttachParent()!=nullptr));
            }
#endif
            if (Effect && (bScaleReaction || bFogBurst || Event == EEvent::FreezeIce))
            {
                LDImpactFxDetail::SetReactionVisualSize(*Effect, bScaleReaction ? .6f : LDImpactFxDetail::FogAndFreezeVisualSize);
            }
            if (Effect && Event == EEvent::Shatter)
            {
                // Reaction audio is played by LDAudioFeel. Mute the pack's audio layers before the first simulation tick.
                Effect->SetVariableBool(TEXT("User.AudioOn"), false);
                for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
                {
                    const FName Name = Handle.GetName();
                    if (Name == TEXT("Audio") || Name == TEXT("GPU_Audio") || Name == TEXT("GPU_Audio001"))
                    { Effect->SetEmitterEnable(Name, false); }
                }
            }
            if (Effect && CastSource)
            {
                Track(Effect, CastSource, AgeSeconds);
                FLive& Added = Live.Last();
                Added.Budget = LDImpactFx::EBudget::Release;
                Added.bOwn = CastSource->IsOwnBody();
                Added.StopAfter = EmissionSeconds > 0.f ? EmissionSeconds : -1.f;
                EnforceBudget(Added.Budget);
                continue;
            }
            if (Effect && bMelt)
            {
                FTimerHandle Deadline;
                GetWorld()->GetTimerManager().SetTimer(Deadline, FTimerDelegate::CreateWeakLambda(Effect,
                    [Effect]() { Effect->DeactivateImmediate(); Effect->DestroyComponent(); }),
                    LDSliceVfx::MeltDurationSeconds - AgeSeconds, false);
            }
            if (Effect && Event == LDSliceVfx::EBodyEvent::Critical)
            {
                // Both world-space meshes and local-space sprites expand about the same hit point.
                constexpr float CriticalScale = 1.2f;
                Effect->SetCustomPrimitiveDataVector4(0, FVector4(At, CriticalScale - 1.f));
                Effect->SetBoundsScale(CriticalScale);
                Effect->SetTranslucentSortPriority(MAX_int16);
            }
            if (Effect && bHitBudget)
            {
                // Unbound: it plays out where it struck; the pool's tick releases it when complete, or the budget earlier.
                Track(Effect, nullptr, 0.f);
                FLive& Added = Live.Last();
                Added.Budget = LDImpactFx::EBudget::Hit;
                Added.bOwn = bOwnEvent;
                EnforceBudget(Added.Budget);
                continue;
            }
            if (Effect && EmissionSeconds > 0.f)
            {
                FTimerHandle StopEmission;
                GetWorld()->GetTimerManager().SetTimer(StopEmission, Effect, &UNiagaraComponent::Deactivate, EmissionSeconds, false);
                if (bDragon || bHoop || bSleep || bLoopingReactionBurst || Event == EEvent::MethaneFeet || Event == EEvent::Ferment)
                {
                    // These systems can keep an infinite emitter even after the visuals end. Bound the last particle tails.
                    FTimerHandle FinishTails;
                    GetWorld()->GetTimerManager().SetTimer(FinishTails, FTimerDelegate::CreateWeakLambda(Effect,
                        [Effect]() { Effect->DestroyComponent(); }), EmissionSeconds + 5.f, false);
                }
            }
        }
    }
}

UNiagaraComponent* ULDImpactFxSubsystem::PlayPack(LDSliceVfx::EPack Pack, const FVector& At, float Scale, const FRotator& Rotation)
{
    EnsureLoaded(TEXT("PlayPack"));
    const int32 Index = int32(Pack);
    if (!FApp::CanEverRender() || Index < 0 || Index >= int32(LDSliceVfx::EPack::Count) || At.ContainsNaN() || !FMath::IsFinite(Scale) || Scale <= 0.f) { return nullptr; }
    LoadPack(Pack);
    const float Strength = FMath::Clamp(LocalEffectScale(), 0.f, 1.f);
    if (!PackSystems[Index] || Strength <= 0.f) { return nullptr; }
    UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), PackSystems[Index], At, Rotation, FVector(Scale * (.6f + .4f * Strength)),
        true, false, ENCPoolMethod::AutoRelease, false);
    if (!Effect) { return nullptr; }
    // Layers of the shipped system that don't fit the project's look are switched off by name; the rest plays as shipped.
    // (The instance exists once activated; an emitter disabled before its first tick never spawns.)
    Effect->Activate(true);
    for (const TCHAR* Muted : LDSliceVfx::PackMutedEmitters(Pack)) { Effect->SetEmitterEnable(Muted, false); }
    return Effect;
}

float ULDImpactFxSubsystem::ReactionRadiusCm(uint8 Reaction)
{
    LoadContent();
    if (!Content) { return 0.f; }
    const auto& Parameters = Content->Get().Parameters;
    const FLDDemoRational* Radius = Reaction == uint8(ELDCombatReaction::Fog) ? &Parameters.FogRadiusCm
        : Reaction == uint8(ELDCombatReaction::Overload) ? &Parameters.OverloadRadiusCm
        : Reaction == uint8(ELDCombatReaction::Methane) ? &Parameters.Elements.MethaneRadiusCm : nullptr;
    return Radius && Radius->Denominator > 0 ? float(double(Radius->Numerator) / double(Radius->Denominator)) : 0.f;
}

float ULDImpactFxSubsystem::FreezeRootSeconds()
{
    LoadContent();
    return Content ? float(double(Content->Get().Parameters.Elements.FreezeRootMs) / 1000.) : 0.f;
}

void ULDImpactFxSubsystem::Chain(const ULDHumanoidVisualComponent& Victim, const FVector& From, const FVector& To, bool bChained,
    const LDSliceVfx::FLook& Look, float AgeSeconds)
{
    EnsureLoaded(TEXT("Chain"));
    if (!FApp::CanEverRender() || !Victim.CanShowImpact() || From.ContainsNaN() || To.ContainsNaN() || !FMath::IsFinite(AgeSeconds)) { return; }
    const float Thin = FMath::Clamp(Look.EffectScale, 0.f, 1.f);
    if (Thin <= 0.f || Look.Size <= 0.f || Look.Seconds <= 0.f || Look.Glow <= 0.f) { return; }
    // Others' links are thinner and dimmer, a bounce thinner than the first hop; reduced effects dim them further.
    const float Focus = Look.bFocus ? 1.f : .7f;
    const float Seconds = .26f * Look.Seconds;
    UNiagaraComponent* Effect = SpawnGenerated(LDSliceVfx::ESystem::Chain, From, To, LDSliceVfx::ElementInk(uint8(ELDCombatElement::Shock)),
        (bChained ? 56.f : 70.f) * Look.Size * (Look.bFocus ? 1.f : .8f), 2.2f * Look.Glow * Focus * (.55f + .45f * Thin), Seconds, Look.bFocus);
    if (!Effect) { return; }
    Track(Effect, &Victim, AgeSeconds);
    Live.Last().StopAfter = Seconds;
}
void ULDImpactFxSubsystem::ForEachGenerated(TFunctionRef<void(UNiagaraComponent&)> Visit) const
{
    EnsureLoaded(TEXT("ForEachGenerated"));
    for (const FLive& Shown : Live)
    {
        UNiagaraComponent* Effect = Shown.Effect.Get();
        if (Effect && GeneratedSystems.Contains(Effect->GetAsset())) { Visit(*Effect); }
    }
}
