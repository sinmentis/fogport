#include "Core/LDLogFile.h"
#include "Engine/World.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDRuleset.h"
#include "Misc/App.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <processthreadsapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
    // Windows 11 throttles a process it judges to be in the background (no visible foreground window: a hidden offscreen run, a
    // host that alt-tabs away): EcoQoS lowers its clocks and ignores its timer resolution, so every wait rounds up to the 15.6 ms
    // system tick. Round 7 measured it on the packaged field scene run offscreen: 14.5 ms mean / 29 ms p95 frames, all threads
    // frozen ~15 ms together every ~55 ms; opted out, 7.8 ms / 8.2 ms. A listen server keeps simulating for its guests while its
    // window is in the back, so the game opts out; the unfocused frame cap (ULDGameEngine::GetMaxTickRate) still bounds its
    // power. The interactive editor is left to the system; its unattended runs (automation, probes) opt out like the game.
    void OptOutOfPowerThrottling()
    {
#if PLATFORM_WINDOWS
        if (GIsEditor && !FApp::IsUnattended()) { return; }
        constexpr ULONG ExecutionSpeed = 0x1;           // PROCESS_POWER_THROTTLING_EXECUTION_SPEED
        constexpr ULONG IgnoreTimerResolution = 0x4;    // PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
        PROCESS_POWER_THROTTLING_STATE State = {};
        State.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        State.ControlMask = ExecutionSpeed | IgnoreTimerResolution;
        State.StateMask = 0;
        const bool bOk = ::SetProcessInformation(::GetCurrentProcess(), ProcessPowerThrottling, &State, sizeof(State)) != 0;
        UE_LOG(LogInit, Display, TEXT("LD_POWER_THROTTLING_OFF ok=%d"), bOk ? 1 : 0);
#endif
    }
}

class FLockdownModule : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override
    {
        LDLogFile::Start();
        OptOutOfPowerThrottling();
        // 淫人王 plan v2: every game world serves the content of the ruleset its map plays (LDDemoEntry::LoadRuntimeContent).
        WorldInit = FWorldDelegates::OnPreWorldInitialization.AddLambda([](UWorld* World, const UWorld::InitializationValues)
        {
            if (World && World->IsGameWorld()) { LDDemoEntry::SetActiveRuleset(uint8(LDRuleset::OfWorld(World))); }
        });
    }
    virtual void ShutdownModule() override { FWorldDelegates::OnPreWorldInitialization.Remove(WorldInit); LDLogFile::Stop(); }
    FDelegateHandle WorldInit;
};

IMPLEMENT_PRIMARY_GAME_MODULE(FLockdownModule, Lockdown, "Lockdown");
