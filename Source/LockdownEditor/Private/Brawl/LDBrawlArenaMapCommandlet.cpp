#include "Brawl/LDBrawlArenaMapCommandlet.h"
#include "LDEditorLog.h"
#include "LDSceneAuthoringLibrary.h"

#include "AI/NavigationSystemConfig.h"
#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Builders/CubeBuilder.h"
#include "Character/LDCharacter.h"
#include "Components/BrushComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/Level.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Model.h"
#include "Navigation/LDDemoNavigationSystem.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Region/LDRegionNavBounds.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "World/LDBrawlArena.h"

namespace LDBrawlArenaMapDetail
{
bool BrawlFail(FString& Error, const FString& Detail) { Error = Detail; return false; }

template <typename T> T* BrawlAddExpression(UMaterial& Material, int32 X, int32 Y)
{
    T* Expression = NewObject<T>(&Material, NAME_None, RF_Transactional);
    Expression->MaterialExpressionEditorX = X;
    Expression->MaterialExpressionEditorY = Y;
    Material.GetExpressionCollection().AddExpression(Expression);
    return Expression;
}

bool BrawlSaveAsset(UObject& Asset, FString& Error)
{
    UPackage* Package = Asset.GetOutermost();
    const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    return UPackage::SavePackage(Package, &Asset, *File, Args) || BrawlFail(Error, TEXT("Cannot save ") + File);
}

// M_LDBrawlFloor: one custom node (Scripts/BrawlArenaFloor.hlsl) over the world position and the arena's parameters.
UMaterial* BrawlBuildFloorMaterial(FString& Error)
{
    FString Code;
    const FString Hlsl = FPaths::Combine(FPaths::ProjectDir(), TEXT("Scripts"), TEXT("BrawlArenaFloor.hlsl"));
    if (!FFileHelper::LoadFileToString(Code, *Hlsl)) { BrawlFail(Error, TEXT("Missing floor node code: ") + Hlsl); return nullptr; }
    Code.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
    const FString PackageName = ULDBrawlArenaMapCommandlet::FloorPackage;
    // An earlier build's asset is loaded whole first, so it is rebuilt in place and saves (a partly loaded package cannot).
    UPackage* Package = FPackageName::DoesPackageExist(PackageName) ? LoadPackage(nullptr, *PackageName, LOAD_NoWarn | LOAD_Quiet) : nullptr;
    if (!Package) { Package = CreatePackage(*PackageName); }
    Package->FullyLoad();
    const FString Name = FPackageName::GetShortName(PackageName);
    UMaterial* Material = FindObject<UMaterial>(Package, *Name);
    if (Material)
    {
        // Start from an empty graph every run; the old nodes leave the package.
        FMaterialExpressionCollection& Collection = Material->GetExpressionCollection();
        TArray<UObject*> Previous(Collection.Expressions);
        Previous.Append(Collection.EditorComments);
        for (UObject* Old : Previous)
        {
            if (Old) { Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional); }
        }
        Collection.Empty();
    }
    else { Material = NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional); }
    Material->PreEditChange(nullptr);
    auto* Custom = BrawlAddExpression<UMaterialExpressionCustom>(*Material, -300, 0);
    Custom->Description = TEXT("LDBrawlFloor");
    Custom->OutputType = CMOT_Float3;
    Custom->Code = Code;
    Custom->Inputs.Reset();
    Custom->AdditionalOutputs.Reset();
    const TArray<FName> Names{TEXT("WP"), TEXT("Centre"), TEXT("Ring"), TEXT("Geo"), TEXT("SeatA"), TEXT("SeatB"), TEXT("Live"),
        TEXT("Pillars"), TEXT("T"), TEXT("Accent")};
    for (const FName& Input : Names) { FCustomInput& Entry = Custom->Inputs.AddDefaulted_GetRef(); Entry.InputName = Input; }
    FCustomOutput& Rough = Custom->AdditionalOutputs.AddDefaulted_GetRef();
    Rough.OutputName = TEXT("Rough"); Rough.OutputType = CMOT_Float1;
    FCustomOutput& Emis = Custom->AdditionalOutputs.AddDefaulted_GetRef();
    Emis.OutputName = TEXT("Emis"); Emis.OutputType = CMOT_Float3;
    Custom->PostEditChange();

    auto* World = BrawlAddExpression<UMaterialExpressionWorldPosition>(*Material, -900, -300);
    Custom->Inputs[0].Input.Connect(0, World);
    const struct { const TCHAR* Name; FLinearColor Default; } Vectors[] = {
        {TEXT("Centre"), FLinearColor(0, 0, 0, 0)},
        {TEXT("Ring"), FLinearColor(float(LDBrawlArena::RingRadiusCm), float(LDBrawlArena::RingRadiusCm), 0, 0)},
        {TEXT("Geo"), FLinearColor(float(LDBrawlArena::PillarRingCm), float(LDBrawlArena::PillarRadiusCm), float(LDBrawlArena::EntryRingCm),
            float(LDBrawlArena::GapHalfAngle()))},
        {TEXT("SeatA"), FLinearColor(0, 0, 0, 0)},
        {TEXT("SeatB"), FLinearColor(0, 0, 0, 0)},
    };
    for (int32 I = 0; I < UE_ARRAY_COUNT(Vectors); ++I)
    {
        auto* Param = BrawlAddExpression<UMaterialExpressionVectorParameter>(*Material, -900, -180 + I * 120);
        Param->ParameterName = Vectors[I].Name;
        Param->DefaultValue = Vectors[I].Default;
        // RGBA output (index 5) carries all four channels.
        Custom->Inputs[1 + I].Input.Connect(5, Param);
    }
    const struct { const TCHAR* Name; float Default; } Scalars[] = {{TEXT("Live"), 1.f}, {TEXT("Pillars"), 0.f}};
    for (int32 I = 0; I < UE_ARRAY_COUNT(Scalars); ++I)
    {
        auto* Param = BrawlAddExpression<UMaterialExpressionScalarParameter>(*Material, -900, 440 + I * 100);
        Param->ParameterName = Scalars[I].Name;
        Param->DefaultValue = Scalars[I].Default;
        Custom->Inputs[6 + I].Input.Connect(0, Param);
    }
    auto* Time = BrawlAddExpression<UMaterialExpressionTime>(*Material, -900, 660);
    Custom->Inputs[8].Input.Connect(0, Time);
    auto* Accent = BrawlAddExpression<UMaterialExpressionVectorParameter>(*Material, -900, 760);
    Accent->ParameterName = TEXT("Accent");
    Accent->DefaultValue = FLinearColor(1.f, .06f, .1f, 1.f);
    Custom->Inputs[9].Input.Connect(5, Accent);

    UMaterialEditorOnlyData* Inputs = Material->GetEditorOnlyData();
    Inputs->BaseColor.Connect(0, Custom);
    Inputs->Roughness.Connect(1, Custom);
    Inputs->EmissiveColor.Connect(2, Custom);
    Material->BlendMode = BLEND_Opaque;
    Material->SetUsageByFlag(MATUSAGE_StaticLighting, true);
    // Stable identities: a rebuild of the same code keeps every GUID.
    const uint32 Seed = FCrc::StrCrc32(*PackageName);
    const auto& Expressions = Material->GetExpressionCollection().Expressions;
    for (int32 Index = 0; Index < Expressions.Num(); ++Index)
    {
        Expressions[Index]->MaterialExpressionGuid = FGuid(Seed, uint32(Index), 0x4C42u, 1u);
        if (Expressions[Index]->HasAParameterName()) { Expressions[Index]->GetParameterExpressionId() = FGuid(Seed, uint32(Index), 0x4C42u, 2u); }
    }
    Material->PostEditChange();
    Material->MarkPackageDirty();
    FAssetRegistryModule::AssetCreated(Material);
    if (!BrawlSaveAsset(*Material, Error)) { return nullptr; }
    return Material;
}

template <typename T> T* BrawlSpawn(UWorld& World, const FVector& At, const FRotator& Rotation, const TCHAR* Label)
{
    FActorSpawnParameters Params;
    T* Actor = World.SpawnActor<T>(At, Rotation, Params);
    if (Actor) { Actor->SetActorLabel(Label); }
    return Actor;
}

void BrawlAtmosphere(UWorld& World)
{
    // Moon: a cool, weak light from the north-west that rims the fighters against the floor; no shadows (the key casts them).
    if (auto* Moon = BrawlSpawn<ADirectionalLight>(World, FVector(0, 0, 2000), FRotator(-38., 60., 0.), TEXT("BrawlMoon")))
    {
        auto* Light = Cast<UDirectionalLightComponent>(Moon->GetLightComponent());
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetIntensity(.35f);
        Light->SetLightColor(FLinearColor(.5f, .62f, 1.f));
        Light->SetCastShadows(false);
    }
    if (auto* Sky = BrawlSpawn<ASkyLight>(World, FVector(0, 0, 1500), FRotator::ZeroRotator, TEXT("BrawlSkyLight")))
    {
        auto* Light = Sky->GetLightComponent();
        Light->SetMobility(EComponentMobility::Movable);
        // The court has no sky to capture, so a live capture lit nothing: the engine's own evening cubemap stands in, dimmed and
        // cooled to a harbour night.
        Light->bRealTimeCapture = false;
        Light->SourceType = SLS_SpecifiedCubemap;
        Light->Cubemap = LoadObject<UTextureCube>(nullptr, TEXT("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap"));
        Light->SetIntensity(.55f);
        Light->SetLightColor(FLinearColor(.45f, .52f, .75f));
        Light->bLowerHemisphereIsBlack = false;
    }
    // Harbour fog: thin, cold, with volumetric scattering so the key light's cone reads in the air.
    if (auto* Fog = BrawlSpawn<AExponentialHeightFog>(World, FVector(0, 0, -100), FRotator::ZeroRotator, TEXT("BrawlHarbourFog")))
    {
        auto* F = Fog->GetComponent();
        F->SetFogDensity(.035f);
        F->SetFogHeightFalloff(.35f);
        F->SetFogInscatteringColor(FLinearColor(.035f, .045f, .07f));
        F->SetVolumetricFog(true);
        F->SetVolumetricFogScatteringDistribution(.45f);
        F->SetVolumetricFogAlbedo(FColor(200, 205, 220));
        F->SetVolumetricFogExtinctionScale(.6f);
        F->SetVolumetricFogDistance(4500.f);
    }
    if (auto* Post = BrawlSpawn<APostProcessVolume>(World, FVector::ZeroVector, FRotator::ZeroRotator, TEXT("BrawlGrade")))
    {
        Post->bUnbound = true;
        FPostProcessSettings& S = Post->Settings;
        S.bOverride_AutoExposureMethod = true; S.AutoExposureMethod = AEM_Manual;
        S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.2f;
        S.bOverride_AutoExposureApplyPhysicalCameraExposure = true; S.AutoExposureApplyPhysicalCameraExposure = false;
        S.bOverride_BloomIntensity = true; S.BloomIntensity = .9f;
        S.bOverride_BloomThreshold = true; S.BloomThreshold = 1.2f;
        S.bOverride_VignetteIntensity = true; S.VignetteIntensity = .55f;
        S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.f, 1.f, 1.f, 1.08f);
        S.bOverride_ColorGammaShadows = true; S.ColorGammaShadows = FVector4(.97f, 1.f, 1.05f, 1.f);
        S.bOverride_ColorGainHighlights = true; S.ColorGainHighlights = FVector4(1.04f, 1.f, .96f, 1.f);
        S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = .12f;
        S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = .4f;
    }
}

bool BrawlNavigation(UWorld& World, FString& Error)
{
    auto* Nav = Cast<ULDDemoNavigationSystem>(World.GetNavigationSystem());
    if (!Nav || !Nav->HasApprovedAgent()) { return BrawlFail(Error, TEXT("The brawl map needs the Lockdown navigation system and its approved agent.")); }
    const auto* Capsule = GetDefault<ALDCharacter>()->GetCapsuleComponent();
    const double Half = LDBrawlArena::CourtHalfCm + Capsule->GetUnscaledCapsuleRadius() * 2.;
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        const FVector Size(Half * 2., Half * 2., 600.);
        const FVector Centre(LDBrawlArena::SiteSpacingCm * I, 0., 200.);
        auto* Bounds = BrawlSpawn<ALDRegionNavBounds>(World, Centre, FRotator::ZeroRotator, *FString::Printf(TEXT("BrawlNavigationBounds_%d"), I));
        if (!Bounds) { return BrawlFail(Error, TEXT("Brawl navigation bounds creation failed.")); }
        Bounds->Configure(Size);
        Bounds->Brush = NewObject<UModel>(Bounds, NAME_None, RF_Transactional);
        Bounds->Brush->Initialize(Bounds, false);
        Bounds->GetBrushComponent()->Brush = Bounds->Brush;
        auto* Builder = NewObject<UCubeBuilder>(Bounds, NAME_None, RF_Transactional);
        Bounds->BrushBuilder = Builder;
        Builder->X = Size.X; Builder->Y = Size.Y; Builder->Z = Size.Z;
        if (!Builder->Build(&World, Bounds)) { return BrawlFail(Error, TEXT("Brawl navigation brush generation failed.")); }
        Bounds->SetActorLocation(Centre);
        Bounds->Brush->BuildBound();
        Bounds->GetBrushComponent()->BuildSimpleBrushCollision();
        Bounds->GetBrushComponent()->UpdateBounds();
        Bounds->PostEditChange();
        Bounds->PostEditMove(true);
        Bounds->GetBrushComponent()->SetCanEverAffectNavigation(false);
        Nav->OnNavigationBoundsUpdated(Bounds);
    }
    const FNavDataConfig& Config = Nav->GetDefaultSupportedAgentConfig();
    auto* Recast = Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
    if (!Recast)
    {
        Recast = Cast<ARecastNavMesh>(Nav->CreateNavigationDataInstanceInLevel(Config, World.PersistentLevel));
        if (Recast) { Nav->RequestRegistrationDeferred(*Recast); }
    }
    if (!Recast) { return BrawlFail(Error, TEXT("The brawl map requires native Recast navigation data.")); }
    Recast->TileSizeUU = 1024;
    for (uint8 R = 0; R < uint8(ENavigationDataResolution::MAX); ++R)
    {
        Recast->SetCellSize(ENavigationDataResolution(R), Config.AgentRadius / 4);
        Recast->SetCellHeight(ENavigationDataResolution(R), 5);
        Recast->SetAgentMaxStepHeight(ENavigationDataResolution(R), 35);
    }
    Recast->PostEditChange();
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();
    Nav->RemoveNavigationBuildLock(ENavigationBuildLock::AsyncLoadLock, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
    if (!ULDSceneAuthoringLibrary::BakeNavigation(&World, Error)) { return false; }
    return Nav->IsNavigationBuilt(World.GetWorldSettings()) || BrawlFail(Error, TEXT("Brawl navigation build did not finish."));
}

bool BrawlBuildMap(FString& Error)
{
    UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    if (!World || !World->GetWorldSettings()) { return BrawlFail(Error, TEXT("Cannot create the brawl editor world.")); }
    AWorldSettings* Settings = World->GetWorldSettings();
    if (UNavigationSystemConfig* NavConfig = Settings->GetNavigationSystemConfig())
    {
        NavConfig->NavigationSystemClass = FSoftClassPath(ULDDemoNavigationSystem::StaticClass());
        // The world's navigation system is made from the config: make it again with the Lockdown class.
        World->SetNavigationSystem(nullptr);
        FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
    }
    BrawlAtmosphere(*World);
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        auto* Arena = BrawlSpawn<ALDBrawlArena>(*World, FVector(LDBrawlArena::SiteSpacingCm * I, 0., 0.), FRotator::ZeroRotator,
            *FString::Printf(TEXT("BrawlArena_%d"), I));
        if (!Arena) { return BrawlFail(Error, TEXT("Brawl arena spawn failed.")); }
        Arena->ArenaIndex = I;
        // The mode plays every ball with the pillars standing (ALDBrawlGameMode::PushArenaStates): hidden here they would not
        // collide, and the baked navigation would lead straight through them.
        Arena->InitialState.bPillars = true;
        Arena->Tags.Add(ALDBrawlArena::AnchorTag(I));
        Arena->RerunConstructionScripts();
        // Player starts on both entry points of every ring, tagged brawl_<arena>_<side>.
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const FName Tag(*FString::Printf(TEXT("brawl_%d_%d"), I, Side));
            const double Lift = GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
            auto* Start = BrawlSpawn<APlayerStart>(*World, Arena->EntryWorld(Side) + FVector(0, 0, Lift), Arena->EntryRotation(Side),
                *FString::Printf(TEXT("BrawlStart_%d_%d"), I, Side));
            if (!Start) { return BrawlFail(Error, TEXT("Brawl player start spawn failed.")); }
            Start->PlayerStartTag = Tag;
            Start->Tags.Add(Tag);
        }
    }
    if (!BrawlNavigation(*World, Error)) { return false; }
    const auto* Baked = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    for (int32 I = 0; I < LDBrawlArena::SiteCount; ++I)
    {
        const FVector Centre(LDBrawlArena::SiteSpacingCm * I, 0., 0.);
        for (int32 Pillar = 0; Pillar < LDBrawlArena::PillarCount; ++Pillar)
        {
            FNavLocation Out;
            const FVector At = Centre + FVector(LDBrawlArena::PillarCentre(Pillar), 0.);
            if (!Baked || Baked->ProjectPointToNavigation(At, Out, FVector(LDBrawlArena::PillarRadiusCm, LDBrawlArena::PillarRadiusCm, 50.)))
            {
                return BrawlFail(Error, *FString::Printf(TEXT("Brawl navigation leads through pillar %d of ring %d."), Pillar, I));
            }
        }
    }
    if (!UEditorLoadingAndSavingUtils::SaveMap(World, ULDBrawlArenaMapCommandlet::MapPackage))
    {
        return BrawlFail(Error, TEXT("The brawl map could not be saved."));
    }
    return true;
}
}

using namespace LDBrawlArenaMapDetail;

ULDBrawlArenaMapCommandlet::ULDBrawlArenaMapCommandlet()
{
    // A client, so material expressions load and save (see ULDScaffoldBootstrapCommandlet).
    IsClient = true;
    IsEditor = true;
    LogToConsole = true;
}

int32 ULDBrawlArenaMapCommandlet::Main(const FString& Params)
{
    FString Error;
    UMaterial* Floor = BrawlBuildFloorMaterial(Error);
    if (!Floor)
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_BRAWL_ARENA_MAP_FAILED step=material %s"), *Error);
        return 1;
    }
    UE_LOG(LogLDEditor, Display, TEXT("LD_BRAWL_FLOOR_MATERIAL_BUILT path=%s"), *Floor->GetPathName());
    if (!BrawlBuildMap(Error))
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_BRAWL_ARENA_MAP_FAILED step=map %s"), *Error);
        return 1;
    }
    UE_LOG(LogLDEditor, Display, TEXT("LD_BRAWL_ARENA_MAP_BUILT map=%s sites=%d"), MapPackage, LDBrawlArena::SiteCount);
    return 0;
}
