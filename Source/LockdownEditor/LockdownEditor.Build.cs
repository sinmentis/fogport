using UnrealBuildTool;

public class LockdownEditor : ModuleRules
{
    public LockdownEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // BuildSettingsVersion.V8 (UE 5.9) stops compiling Private/Tests by default; the editor automation tests live there.
        bForceIncludeTestsFolder = true;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UnrealEd", "EditorSubsystem", "AssetRegistry", "Lockdown", "EnhancedInput", "InputCore", "Json", "NavigationSystem", "UMG", "UMGEditor", "MeshDescription", "StaticMeshDescription", "PhysicsCore" });
        // Audio: Demo cue import through the engine sound factory.
        PrivateDependencyModuleNames.Add("AudioEditor");
        // Art: CC0 glTF bodies, clips and props imported through Interchange.
        PrivateDependencyModuleNames.AddRange(new[] { "InterchangeCore", "InterchangeEngine", "InterchangePipelines" });
        // Art: authored bodies are measured from their clips (AnimPose) as MeasureDemoArt.py measures glTF bodies.
        PrivateDependencyModuleNames.Add("AnimationBlueprintLibrary");
        // VFX: Niagara systems built from code through the engine's external edit utilities.
        PrivateDependencyModuleNames.AddRange(new[] { "Niagara", "NiagaraCore", "NiagaraEditor", "JsonUtilities" });
        AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
    }
}
