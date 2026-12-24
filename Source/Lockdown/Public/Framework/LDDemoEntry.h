#pragma once

#include "CoreMinimal.h"

class FLDDemoContentSnapshot;
struct FLDDemoContentDigest;

namespace LDDemoEntry
{
    inline constexpr TCHAR FrontendMap[] = TEXT("/Game/Lockdown/Generated/Maps/L_Frontend");
    inline constexpr TCHAR WorldMap[] = TEXT("/Game/Lockdown/Generated/Maps/L_Demo");
    inline constexpr TCHAR VFXTestMap[] = TEXT("/Game/测试关卡");
    inline constexpr TCHAR VFXTestWorldId[] = TEXT("vfx_test");
    // 淫人王 plan v2: the brawl arena map (three identical rings; its layout contract is ALDBrawlGameMode::CollectSeats).
    inline constexpr TCHAR BrawlMap[] = TEXT("/Game/Lockdown/Brawl/Maps/L_BrawlArena");
    inline constexpr TCHAR BrawlWorldId[] = TEXT("brawl");
    LOCKDOWN_API UClass* ExpectedGameMode(const UWorld* World);
    inline constexpr TCHAR WorldDefinition[] = TEXT("/Game/Lockdown/Generated/Data/DA_DemoWorld");
    // 50: P1-E FLDDamageLine::HealthLostP2 / ShieldBrokenP2 (owner death recap ledger) with the other Phase 1 wire structs.
    // 51: P3-E FLDResultRow::TurfReachedAtMs / StyleTitle and FLDResultView::Waves (the final-wave narrative strip).
    // 52: the practice field's turf and delivery ring (ALDPracticeRoomState::Course and their places), the sealed final respawns
    //     (FLDOwnerPacingView::SpawnSealedMask) and the seats' damage by skill slot (FLDSeatDamageView).
    // 53: 淫人王 plan v2: FLDLobbyView::Ruleset, ELDSessionCommand::SetBrawlMode and the public brawl board
    //     (FLDPublicMatchView::Brawl).
    inline constexpr uint32 WireProtocol = 53;

    // Whether World is the Demo match world (PIE prefix ignored). Game thread only: the answer of the last asked world is
    // kept, so per-step and per-frame callers do not build the package name again.
    LOCKDOWN_API bool IsWorldMap(const UWorld* World);

    LOCKDOWN_API bool ValidateSelection(const FString& PackageName, const FString& Options, FString& Error);
    LOCKDOWN_API bool VerifyRuntimeFiles(FString& Error, FString* CatalogDigest = nullptr);
    LOCKDOWN_API bool VerifyPayloadFiles(FString& Error, FString* CatalogDigest = nullptr);
    // The content of the ruleset the current game world plays (LDRuleset::OfWorld at its initialization, see
    // SetActiveRuleset): the approved classic snapshot, or a ruleset's snapshot derived from it (LDDemoRuleset.h).
    LOCKDOWN_API bool LoadRuntimeContent(TSharedPtr<const FLDDemoContentSnapshot>& Out, FString& Error);
    // The approved classic snapshot whatever the world plays.
    LOCKDOWN_API bool LoadClassicContent(TSharedPtr<const FLDDemoContentSnapshot>& Out, FString& Error);
    // Which ruleset's content LoadRuntimeContent serves; set from every game world at its initialization
    // (LockdownModule.cpp), so the brawl arena reads the brawl snapshot on the host and its clients alike.
    LOCKDOWN_API void SetActiveRuleset(uint8 Ruleset);
    LOCKDOWN_API uint8 GetActiveRuleset();
    // Whether an entry check whose payload files just matched the compiled hashes may keep the snapshot this process
    // already verified for ExpectedRoot instead of projecting and validating the catalog again. A game process cannot
    // change the native catalog asset once it is loaded; editor tools can rewrite it in memory, so the editor reloads.
    LOCKDOWN_API bool ReusesApprovedContent(bool bEditorProcess, const FLDDemoContentSnapshot* Verified,
        const FLDDemoContentDigest& ExpectedRoot);
    LOCKDOWN_API bool VerifyWorldPackages(FString& Error);
    LOCKDOWN_API bool ValidateAddress(const FString& Address, FString& Error);
    // Splits a pasted "host:port" string into OutHost and OutPort when the port is a valid 1-65535 integer (#331).
    LOCKDOWN_API bool SplitPastedEndpoint(const FString& Raw, FString& OutHost, FString& OutPort);
    // True when Current is Previous plus or minus at most one typed character, so manual typing of "host:port" is not split mid-edit.
    LOCKDOWN_API bool IsSingleCharTypingEdit(const FString& Previous, const FString& Current);
    LOCKDOWN_API bool ReadProductVersion(FString& Version, FString& Error);
    // The title screen's version line: "版本 <product version> (<short commit>)", with a note when the package was built
    // from uncommitted changes and "unknown" when the commit is unreadable. Only a release build ([Lockdown.Build]
    // bReleaseBuild=True, set only by the nightly's version commit) shows the bare product version; any other build marks
    // it "-dev", since on main it is only the version line the build started from. Joining still compares the product
    // version.
    LOCKDOWN_API FString FormatTitleVersion(const FString& Version, bool bReleaseBuild, const FString& Commit, bool bDirty);
    LOCKDOWN_API FString TitleVersion(const FString& Version);
    LOCKDOWN_API bool VerifyFileHash(const FString& File, const FString& ExpectedSHA256, FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
    // DEV content hot reload (-LDDevContentReload, uncooked editor/Standalone builds only). LoadRuntimeContent then
    // returns one pinned snapshot of the current Sync outputs on disk: demo_content.json may differ from the compiled
    // contract, everything else (world, schemas, native ids, contracts) must still match the build. The snapshot is
    // replaced only by RefreshDevContent, which the authority core calls when a new match starts, so no reader sees
    // numbers change during a match.
    LOCKDOWN_API bool IsDevContentReload();
    LOCKDOWN_API bool RefreshDevContent(FString& Error);
    // The catalog root compiled into this build (LDDemoContentContract.h). Generated assets stay bound to it.
    LOCKDOWN_API bool IsCompiledCatalogRoot(const FLDDemoContentDigest& Root);
#endif

    // A Host's PreLogin refusal reaches the joining client as "<Code>: <English detail>". The code is the stable
    // contract: the client shows only the reason mapped from it, never the English detail or engine text.
    namespace JoinRefusal
    {
        inline constexpr TCHAR RoomNotReady[] = TEXT("MissingDemoDefinition");
        inline constexpr TCHAR MatchAlreadyStarted[] = TEXT("MatchAlreadyStarted");
        inline constexpr TCHAR RoomFull[] = TEXT("RoomFull");
        inline constexpr TCHAR ProtocolMismatch[] = TEXT("ProtocolMismatch");
        inline constexpr TCHAR ProductMismatch[] = TEXT("ProductMismatch");
        inline constexpr TCHAR ContentMismatch[] = TEXT("ContentMismatch");
        inline constexpr TCHAR InvalidName[] = TEXT("InvalidName");
    }
    LOCKDOWN_API FString MakeJoinRefusal(const TCHAR* Code, const TCHAR* Detail);
    // True only for a known refusal code; OutReason is the player-facing reason naming that code.
    LOCKDOWN_API bool DescribeJoinRefusal(const FString& ServerMessage, FString& OutReason);
}
