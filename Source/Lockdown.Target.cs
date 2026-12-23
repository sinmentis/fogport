using UnrealBuildTool;
using System.Collections.Generic;

public class LockdownTarget : TargetRules
{
    public LockdownTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("Lockdown");
    }
}
