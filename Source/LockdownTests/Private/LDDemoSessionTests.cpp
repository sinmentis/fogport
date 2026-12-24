#include "Framework/LDDemoEntry.h"
#include "UI/LDControlSettings.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDPlayerController.h"
#include "LDTestWorld.h"
#include "Engine/Engine.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/SpectatorPawn.h"
#include "EngineUtils.h"
#include "Region/LDMapRegistry.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "Probes/LDDemoEntryProbe.h"
#include "Combat/LDCombatDirector.h"
#include "Character/LDCharacter.h"
#include "Development/LDDemoContentCatalog.h"
#include "LDTestApprovedFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoEntryTest, "Lockdown.Rules.DemoEntryContract", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoEntryTest::RunTest(const FString& Parameters)
{
    FString Error;
    TestTrue(TEXT("Frontend uses the only menu root"), LDDemoEntry::ValidateSelection(LDDemoEntry::FrontendMap, TEXT(""), Error));
    TestTrue(TEXT("Demo uses the only gameplay root"), LDDemoEntry::ValidateSelection(LDDemoEntry::WorldMap, TEXT("?listen"), Error));
    TestTrue(TEXT("PIE identity is stripped without changing the package root"),
        LDDemoEntry::ValidateSelection(TEXT("/Game/Lockdown/Generated/Maps/UEDPIE_2_L_Demo"), TEXT("?listen"), Error));
    for (const TCHAR* Profile : {TEXT("V03"), TEXT("V04"), TEXT("V05"), TEXT("v06_regression"), TEXT("v07_integration"),
        TEXT("v08_integration"), TEXT("v09_full"), TEXT("v09_environment"), TEXT("v09_population"), TEXT("Demo"), TEXT("")})
    {
        TestFalse(TEXT("No legacy or alternate profile selection"), LDDemoEntry::ValidateSelection(LDDemoEntry::WorldMap,
            TEXT("?Profile=") + FString(Profile), Error));
        TestTrue(TEXT("Rejected profile names the retired option"), Error.Contains(TEXT("Profile")) && Error.Contains(TEXT("已退役")));
    }
    TestFalse(TEXT("Old capacity override is rejected"), LDDemoEntry::ValidateSelection(LDDemoEntry::WorldMap, TEXT("?Humans=12"), Error));
    TestFalse(TEXT("URL-selected GameMode cannot bypass the entry contract"),
        LDDemoEntry::ValidateSelection(LDDemoEntry::FrontendMap, TEXT("?game=/Script/Engine.GameModeBase"), Error));
    TestFalse(TEXT("Frontend cannot become a hidden gameplay room"), LDDemoEntry::ValidateSelection(LDDemoEntry::FrontendMap, TEXT("?listen"), Error));
    for (const TCHAR* Map : {TEXT("/Game/Lockdown/Generated/Maps/L_DevelopmentRegion"),
        TEXT("/Game/Lockdown/Generated/Maps/L_V08Region"), TEXT("/Game/Lockdown/Generated/V09/L_V09Full"),
        TEXT("/Game/Other/L_Demo"), TEXT("L_Demo"), TEXT("/Game/Lockdown/Generated/Maps/L_Demo_Backup")})
    {
        TestFalse(TEXT("Map aliases and legacy roots are rejected"), LDDemoEntry::ValidateSelection(Map, TEXT(""), Error));
    }
    for (const TCHAR* Address : {TEXT("127.0.0.1"), TEXT("127.0.0.1:7777"), TEXT("host.example:65535"), TEXT("localhost:1")})
    {
        TestTrue(TEXT("Reachable address shapes are accepted without promising a connection"), LDDemoEntry::ValidateAddress(Address, Error));
    }
    for (const TCHAR* Address : {TEXT(""), TEXT("host:0"), TEXT("host:65536"), TEXT("host:999999"),
        TEXT("host?Profile=V05"), TEXT("host/L_Demo"), TEXT("https://host"), TEXT("host\n"), TEXT("host name")})
    {
        TestFalse(TEXT("Address cannot inject travel options or an invalid port"), LDDemoEntry::ValidateAddress(Address, Error));
    }
    // A Host's PreLogin refusal travels as "<Code>: <English detail>"; only a known code becomes the shown reason.
    const struct { const TCHAR* Code; const TCHAR* Reason; bool bSuggestMatchingVersion = false; } Refusals[] = {
        {LDDemoEntry::JoinRefusal::MatchAlreadyStarted, TEXT("对局已开始")}, {LDDemoEntry::JoinRefusal::RoomFull, TEXT("房间已满")},
        {LDDemoEntry::JoinRefusal::ProtocolMismatch, TEXT("网络协议不同"), true}, {LDDemoEntry::JoinRefusal::ProductMismatch, TEXT("产品版本不同"), true},
        {LDDemoEntry::JoinRefusal::ContentMismatch, TEXT("内容数据不同"), true}, {LDDemoEntry::JoinRefusal::RoomNotReady, TEXT("尚未就绪")},
        {LDDemoEntry::JoinRefusal::InvalidName, TEXT("玩家名称")}};
    TSet<FString> RefusalReasons;
    for (const auto& Refusal : Refusals)
    {
        FString Reason;
        TestTrue(TEXT("A coded refusal maps to its own reason, naming the code but not the English detail"),
            LDDemoEntry::DescribeJoinRefusal(LDDemoEntry::MakeJoinRefusal(Refusal.Code, TEXT("English detail")), Reason)
            && Reason.Contains(Refusal.Reason) && Reason.Contains(FString::Printf(TEXT("（%s）"), Refusal.Code))
            && !Reason.Contains(TEXT("English detail")));
        TestEqual(TEXT("Only compatibility refusals ask the player to match the host's game version"),
            Reason.EndsWith(TEXT("请使用与房主相同的游戏版本。")), Refusal.bSuggestMatchingVersion);
        RefusalReasons.Add(Reason);
    }
    TestEqual(TEXT("Every refusal code has a distinct reason"), RefusalReasons.Num(), int32(UE_ARRAY_COUNT(Refusals)));
    FString NotARefusal;
    for (const TCHAR* Text : {TEXT(""), TEXT("Server full."), TEXT("Your connection to the host has been lost."),
        TEXT("Pending Connection Failed."), TEXT("roomfull: another code"), TEXT("UnknownCode: detail"), TEXT("RoomFull")})
    {
        TestFalse(TEXT("Engine texts and unknown codes are never shown as a known refusal"),
            LDDemoEntry::DescribeJoinRefusal(Text, NotARefusal));
    }
    // Title version: every build shows product version plus short commit; only the release commit omits "-dev".
    const FString Commit = TEXT("1eb0251e9b1f3c5d7a9b1c3d5e7f9a1b3c5d7e9f");
    TestEqual(TEXT("A release build shows its product version and commit"),
        LDDemoEntry::FormatTitleVersion(TEXT("0.10.2"), true, Commit, false), FString(TEXT("版本 0.10.2 (1eb0251)")));
    TestEqual(TEXT("A development build marks the version line it started from as dev"),
        LDDemoEntry::FormatTitleVersion(TEXT("0.10.0"), false, Commit, false), FString(TEXT("版本 0.10.0-dev (1eb0251)")));
    TestEqual(TEXT("A development package built from uncommitted changes says so"),
        LDDemoEntry::FormatTitleVersion(TEXT("0.10.0"), false, Commit, true),
        FString(TEXT("版本 0.10.0-dev (1eb0251)（含未提交改动）")));
    for (const TCHAR* Unknown : {TEXT("unknown"), TEXT(""), TEXT("1eb0251"), TEXT("1EB0251E9B1F3C5D7A9B1C3D5E7F9A1B3C5D7E9F")})
    {
        TestEqual(TEXT("An unreadable commit shows as unknown"),
            LDDemoEntry::FormatTitleVersion(TEXT("0.10.0"), false, Unknown, false), FString(TEXT("版本 0.10.0-dev (unknown)")));
    }
    const FString Name = TEXT("UEDPIE_") + LexToString(FGuid::NewGuid().A & MAX_int32) + TEXT("_L_Frontend");
    auto* Package = CreatePackage(*(TEXT("/Game/Lockdown/Generated/Maps/") + Name));
    FLDTestWorld Fixture(false, LDTestWorld::Bare(), FName(*Name), Package); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Isolated native game-mode factory world"), World)) { return false; }
    auto* Instance = NewObject<ULDGameInstance>();
    AddExpectedError(TEXT("LD_DEMO_ENTRY_REJECTED"), EAutomationExpectedErrorFlags::Contains, 4);
    TestNull(TEXT("Factory rejects old profile before loading its selected class"), Instance->CreateGameModeForURL(
        FURL(nullptr, *(FString(LDDemoEntry::FrontendMap) + TEXT("?Profile=V05")), TRAVEL_Absolute), World));
    TestNull(TEXT("Factory cannot dispatch an engine GameMode URL override"), Instance->CreateGameModeForURL(
        FURL(nullptr, *(FString(LDDemoEntry::FrontendMap) + TEXT("?game=/Script/Engine.GameModeBase")), TRAVEL_Absolute), World));
    World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
    TestNull(TEXT("Factory rejects a saved non-Demo GameMode instead of silently remapping it"), Instance->CreateGameModeForURL(
        FURL(nullptr, LDDemoEntry::FrontendMap, TRAVEL_Absolute), World));
    World->GetWorldSettings()->DefaultGameMode = nullptr;
    auto* Mode = Cast<ALDGameMode>(Instance->CreateGameModeForURL(FURL(nullptr, LDDemoEntry::FrontendMap, TRAVEL_Absolute), World));
    if (TestNotNull(TEXT("Valid frontend creates the sole native GameMode"), Mode))
    {
        Error.Reset();
        Mode->InitGame(TEXT("L_Frontend"), TEXT(""), Error);
        TestTrue(TEXT("Frontend native initialization succeeds without approved gameplay data"), Error.IsEmpty());
        TestFalse(TEXT("Frontend never opens gameplay writes"), Mode->IsPlaying());
        TestNull(TEXT("Frontend has no default combat Pawn"), Mode->DefaultPawnClass.Get());
        TestNull(TEXT("Frontend cannot create an unregistered spectator body"), Mode->SpectatorClass.Get());
        const auto SpawnCapacityController = [World]()
        {
            auto* Player = World->SpawnActor<ALDPlayerController>();
            if (Player)
            {
                Player->PlayerState = World->SpawnActor<ALDPlayerState>();
                if (Player->PlayerState) { Player->PlayerState->SetOwner(Player); }
                World->AddController(Player);
            }
            return Player;
        };
        TArray<ALDPlayerController*> Players;
        for (int32 Index = 0; Index < LDMatchLifecycle::MaxContenders; ++Index)
        {
            auto* Player = SpawnCapacityController();
            if (!TestNotNull(TEXT("Native capacity fixture controller"), Player)
                || !TestNotNull(TEXT("Native capacity fixture player state"), Player->PlayerState.Get())) { return false; }
            Players.Add(Player);
        }
        TestEqual(TEXT("A full room of active controllers fills the native player capacity"), Mode->GetNumPlayers(), LDMatchLifecycle::MaxContenders);
        Players.Last()->bParkedForReconnect = true;
        TestEqual(TEXT("A retained offline controller reserves its contender, not a second network seat"),
            Mode->GetNumPlayers(), LDMatchLifecycle::MaxContenders - 1);
        auto* Rejoining = SpawnCapacityController();
        if (!TestNotNull(TEXT("Native replacement connection controller"), Rejoining)
            || !TestNotNull(TEXT("Native replacement connection player state"), Rejoining->PlayerState.Get())) { return false; }
        TestEqual(TEXT("The pending replacement fills the last seat while the retained controller still exists"),
            Mode->GetNumPlayers(), LDMatchLifecycle::MaxContenders);
    }
    const FString LegacyName = TEXT("UEDPIE_") + LexToString(FGuid::NewGuid().A & MAX_int32) + TEXT("_L_V09Full");
    auto* LegacyPackage = CreatePackage(*(TEXT("/Game/Lockdown/Generated/V09/") + LegacyName));
    FLDTestWorld LegacyFixture(false, LDTestWorld::Bare(), FName(*LegacyName), LegacyPackage);
    UWorld* LegacyWorld = LegacyFixture.World;
    if (!TestNotNull(TEXT("Native saved-mode rejection world"), LegacyWorld)) { return false; }
    LegacyWorld->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
    const FURL LegacyURL(nullptr, TEXT("/Game/Lockdown/Generated/V09/L_V09Full"), TRAVEL_Absolute);
    TestNull(TEXT("A retired world with no Profile is rejected before its selected lifecycle can execute"),
        Instance->CreateGameModeForURL(LegacyURL, LegacyWorld));
    TestEqual(TEXT("Rejection retains the original URL"), Instance->RejectedEntryURL(), LegacyURL.ToString());
    int32 Pawns = 0, GameModes = 0;
    for (TActorIterator<APawn> It(LegacyWorld); It; ++It) { ++Pawns; }
    for (TActorIterator<AGameModeBase> It(LegacyWorld); It; ++It) { ++GameModes; }
    TestEqual(TEXT("Rejected native mode never creates a pawn"), Pawns, 0);
    TestEqual(TEXT("Rejected native mode is not silently replaced by another game"), GameModes, 0);
    auto* Registry = LegacyWorld->GetSubsystem<ULDMapRegistry>();
    TestNull(TEXT("Rejected legacy world never creates its old map registry"), Registry);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoInputBytesTest, "Lockdown.Rules.DemoInputByteIntegrity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoInputBytesTest::RunTest(const FString& Parameters)
{
    const FString Directory = FPaths::ProjectDir() / TEXT("Artifacts") / (TEXT("DemoInputTest-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
    const FString File = Directory / TEXT("payload.json");
    if (!TestTrue(TEXT("Create isolated byte fixture directory"), IFileManager::Get().MakeDirectory(*Directory, true))) { return false; }
    ON_SCOPE_EXIT
    {
        IFileManager::Get().Delete(*File, false, true);
        IFileManager::Get().DeleteDirectory(*Directory);
    };
    FString Error;
    const FString Expected = TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    TestFalse(TEXT("Missing payload cannot be verified"), LDDemoEntry::VerifyFileHash(File, Expected, Error));
    TestTrue(TEXT("Fixture bytes written without BOM"), FFileHelper::SaveStringToFile(TEXT("abc"), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
    TestTrue(TEXT("Known SHA256 matches exact bytes"), LDDemoEntry::VerifyFileHash(File, Expected, Error));
    TestFalse(TEXT("Digest encoding must be canonical"), LDDemoEntry::VerifyFileHash(File, Expected.ToUpper(), Error));
    TestFalse(TEXT("Truncated digest cannot be accepted"), LDDemoEntry::VerifyFileHash(File, Expected.Left(63), Error));
    TestTrue(TEXT("Mutate only line-ending bytes"), FFileHelper::SaveStringToFile(TEXT("abc\r\n"), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
    TestFalse(TEXT("No newline normalization can hide stale bytes"), LDDemoEntry::VerifyFileHash(File, Expected, Error));
    TestTrue(TEXT("Hash failure is explicit"), !Error.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoEntryObservationTest, "Lockdown.Rules.DemoEntryObservation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoEntryObservationTest::RunTest(const FString& Parameters)
{
    auto* Instance = NewObject<ULDGameInstance>();
    LDDemoTests::StartEntryObservation(*Instance, true);
    ON_SCOPE_EXIT { LDDemoTests::StopEntryObservation(*Instance); };
    LDDemoTests::ObserveEntryBeforeWorld(*Instance);
    TestTrue(TEXT("Pre-world rejection is distinct from observing a world"),
        LDDemoTests::ReadEntryObservation(*Instance).RejectedBeforeWorldCreation
        && !LDDemoTests::ReadEntryObservation(*Instance).Observed);
    const auto Values = LDTestWorld::Bare();
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Observed isolated world"), World)) { return false; }
    TestFalse(TEXT("A later world creation cannot retain a false pre-world rejection proof"),
        LDDemoTests::ReadEntryObservation(*Instance).RejectedBeforeWorldCreation);
    LDDemoTests::EndEntryBrowse(*Instance);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); } };
    LDDemoTests::ObserveRejectedEntry(*Instance, *World);
    TestTrue(TEXT("Observation begins during native world initialization"), LDDemoTests::ReadEntryObservation(*Instance).Observed);
    APawn* Pawn = World->SpawnActor<APawn>();
    if (!TestNotNull(TEXT("Deliberate invalid activation fixture"), Pawn)) { return false; }
    TestTrue(TEXT("Fixture pawn is destroyed before final census"), Pawn->Destroy());
    LDDemoTests::ObserveMapRegistry(*World, false);
    LDDemoTests::ObserveMapRegistry(*World, true);
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    World = nullptr;
    const auto Observed = LDDemoTests::ReadEntryObservation(*Instance);
    TestTrue(TEXT("Teardown cannot erase initialized-attempt coverage"), Observed.Observed);
    TestEqual(TEXT("Destroyed pawn remains a cumulative activation"), Observed.Pawns, 1);
    TestEqual(TEXT("Registry creation cannot be hidden by teardown"), Observed.RegistryCreations, 1);
    TestEqual(TEXT("Registry activation cannot be hidden by teardown"), Observed.RegistryActivations, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoMatchIdentityTest, "Lockdown.Rules.DemoMatchIdentity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoMatchIdentityTest::RunTest(const FString& Parameters)
{
    uint32 Last = 0, Next = 99;
    TestTrue(TEXT("First valid network generation is allocated"), LDMatchLifecycle::AllocateGeneration(Last, Next));
    TestEqual(TEXT("Zero is never a valid generation"), Next, uint32(1));
    const FLDMatchContext First{Next, FGuid::NewGuid()};
    TestTrue(TEXT("Second generation allocates rather than aliases"), LDMatchLifecycle::AllocateGeneration(Last, Next));
    const FLDMatchContext Second{Next, FGuid::NewGuid()};
    TestTrue(TEXT("Network and ledger identities are both required"), First.IsValid() && Second.IsValid() && First != Second);
    TestFalse(TEXT("Network ID alone is not a ledger context"), (FLDMatchContext{Next, FGuid()}).IsValid());
    TestFalse(TEXT("Ledger ID alone is not a network context"), (FLDMatchContext{0, FGuid::NewGuid()}).IsValid());
    Last = MAX_uint32 - 1;
    TestTrue(TEXT("Last representable generation is valid"), LDMatchLifecycle::AllocateGeneration(Last, Next));
    TestEqual(TEXT("Upper boundary is exact"), Next, MAX_uint32);
    TestFalse(TEXT("Exhaustion never wraps"), LDMatchLifecycle::AllocateGeneration(Last, Next));
    TestEqual(TEXT("Rejected allocation leaves the watermark intact"), Last, MAX_uint32);
    TestEqual(TEXT("Rejected allocation does not return success-shaped identity"), Next, uint32(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoSessionReceiptsTest, "Lockdown.Rules.DemoSessionReceipts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoSessionReceiptsTest::RunTest(const FString& Parameters)
{
    FLDSessionRequestWindow Window;
    FLDSessionRequest Request;
    Request.Key = {1, 1};
    Request.ExpectedRosterRevision = 1;
    Request.Ready = true;
    FLDSessionReceipt Receipt;
    TestTrue(TEXT("First request begins"), Window.Begin(Request, Receipt) == ELDSessionWindowResult::NewRequest);
    TestTrue(TEXT("Same pending request remains pending"), Window.Begin(Request, Receipt) == ELDSessionWindowResult::ExistingResult
        && Receipt.Outcome == ELDSessionOutcome::Pending);
    auto Conflict = Request;
    Conflict.Ready = false;
    Window.Begin(Conflict, Receipt);
    TestTrue(TEXT("Changing an in-flight request is a conflict"), Receipt.Reason == ELDSessionReject::RequestConflict);
    Conflict.Key.RequestSequence = 2;
    Window.Begin(Conflict, Receipt);
    TestTrue(TEXT("Another request cannot reenter the active mutation"), Receipt.Reason == ELDSessionReject::RequestInFlight);
    Receipt.Key = Request.Key;
    Receipt.Outcome = ELDSessionOutcome::Committed;
    Receipt.Reason = ELDSessionReject::None;
    Receipt.Detail = TEXT("The exact original receipt");
    TestTrue(TEXT("Only terminal receipt commits"), Window.Complete(Receipt));
    TestFalse(TEXT("A receipt cannot commit twice"), Window.Complete(Receipt));
    TestTrue(TEXT("Replay does not begin another mutation"), Window.Begin(Request, Receipt) == ELDSessionWindowResult::ExistingResult);
    TestEqual(TEXT("Exact original outcome is retained"), Receipt.Detail, FString(TEXT("The exact original receipt")));
    Request.Ready = false;
    Window.Begin(Request, Receipt);
    TestTrue(TEXT("Changed terminal terms are rejected"), Receipt.Reason == ELDSessionReject::RequestConflict);
    for (uint64 Sequence = 2; Sequence <= 10000; ++Sequence)
    {
        Request.Key.RequestSequence = Sequence;
        if (Window.Begin(Request, Receipt) != ELDSessionWindowResult::NewRequest) { AddError(TEXT("Monotonic request failed")); break; }
        Receipt.Outcome = ELDSessionOutcome::Rejected;
        Receipt.Reason = ELDSessionReject::StaleRoster;
        if (!Window.Complete(Receipt)) { AddError(TEXT("Rejected request did not consume its sequence")); break; }
    }
    TestEqual(TEXT("Bounded single-receipt window keeps the rejection watermark"), Window.ProcessedThrough(), uint64(10000));
    Request.Key.RequestSequence = 1;
    Window.Begin(Request, Receipt);
    TestTrue(TEXT("Evicted receipt cannot reexecute old request"), Receipt.Reason == ELDSessionReject::ReceiptExpired);
    Request.Key.RequestSequence = 10001;
    Request.Command = static_cast<ELDSessionCommand>(255);
    Window.Begin(Request, Receipt);
    TestTrue(TEXT("Unknown wire command cannot enter a write scope"), Receipt.Reason == ELDSessionReject::InvalidRequest && !Window.IsPending());
    // 再来一局 (App Spec §7): a vote or its withdrawal names the locked result and nothing else.
    FLDSessionRequest Vote;
    Vote.Key = {1, 1};
    Vote.ExpectedRosterRevision = 1;
    Vote.Command = ELDSessionCommand::VoteRematch;
    TestEqual(TEXT("VoteRematch keeps its appended wire number"), uint8(ELDSessionCommand::VoteRematch), uint8(7));
    TestFalse(TEXT("A vote without its result is malformed"), Vote.HasValidShape());
    Vote.ExpectedResult = FGuid::NewGuid();
    Vote.Ready = true;
    TestTrue(TEXT("A vote names the locked result"), Vote.HasValidShape());
    Vote.Ready = false;
    TestTrue(TEXT("A withdrawal names the locked result"), Vote.HasValidShape());
    Vote.AICount = 1;
    TestFalse(TEXT("A vote carries no AI count"), Vote.HasValidShape());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoSessionTest, "Lockdown.Rules.DemoLobbyAuthority", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoSessionTest::RunTest(const FString& Parameters)
{
    FLDTestWorld Fixture(true); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Isolated authority fixture world"), World)) { return false; }
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Host = World->SpawnActor<ALDPlayerController>();
    auto* Guest = World->SpawnActor<ALDPlayerController>();
    auto* Third = World->SpawnActor<ALDPlayerController>();
    auto* Fourth = World->SpawnActor<ALDPlayerController>();
    if (!Mode || !Public || !Host || !Guest || !Third || !Fourth) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Host->SetAsLocalPlayerController();
    Mode->GameState = Public;
    Mode->MatchContext = {1, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Lobby;
    Mode->RosterRevision = 1;
    Mode->bDemoWorld = Mode->bEntryAccepted = true;
    FString Error;
    if (!TestTrue(TEXT("Host counts as one human slot"), Mode->AdmitRoomMember(Host, Error))
        || !TestTrue(TEXT("Second and third human slots fit"), Mode->AdmitRoomMember(Guest, Error) && Mode->AdmitRoomMember(Third, Error)))
    {
        AddError(Error);
        return false;
    }
    const uint64 Roster = Mode->RosterRevision;
    TestEqual(TEXT("No extra participants fill empty AI slots"), Mode->ReadLobby().Members.Num(), 3);
    TestTrue(TEXT("Host counts as ready automatically while guests start unready (#337)"),
        Mode->ReadLobby().Members[0].Host && Mode->ReadLobby().Members[0].Ready && !Mode->ReadLobby().Members[1].Ready);
    TestNull(TEXT("Lobby never spawns a combat body"), Host->GetPawn());
    TestFalse(TEXT("Lobby keeps gameplay writes closed"), Mode->IsGameplayWriteOpen(Mode->MatchContext));
    FLDSessionRequest Request;
    Request.Key = {1, 1};
    Request.ExpectedRosterRevision = Roster;
    Request.Ready = true;
    TestTrue(TEXT("Host can ready only its record"), Mode->ProcessSessionCommand(Host, Request).Outcome == ELDSessionOutcome::Committed);
    TestFalse(TEXT("Other human is not implicitly readied"), Mode->StateFor(Guest)->bReady);
    TestTrue(TEXT("Guest can ready independently"), Mode->ProcessSessionCommand(Guest, Request).Outcome == ELDSessionOutcome::Committed);
    TestTrue(TEXT("Last readiness cannot invalidate earlier readiness"), Mode->ProcessSessionCommand(Third, Request).Outcome == ELDSessionOutcome::Committed);
    TestEqual(TEXT("Ready changes do not change structure version"), Mode->RosterRevision, Roster);
    TestTrue(TEXT("All three ready states remain current"), Mode->StateFor(Host)->bReady && Mode->StateFor(Guest)->bReady && Mode->StateFor(Third)->bReady);
    const uint64 AcceptedPublication = Public->DemoLobby.PublicRevision;
    --Public->DemoLobby.PublicRevision;
    Public->OnRep_DemoLobby();
    TestEqual(TEXT("GameState callback restores its accepted view after a stale replication"), Public->DemoLobby.PublicRevision, AcceptedPublication);
    const uint64 Publication = Mode->LobbyPublicRevision;
    TestTrue(TEXT("Duplicate ready replays outcome"), Mode->ProcessSessionCommand(Host, Request).Outcome == ELDSessionOutcome::Committed);
    TestEqual(TEXT("Duplicate cannot republish a mutation"), Mode->LobbyPublicRevision, Publication);
    Request.Key.RequestSequence = 2;
    Request.Ready = false;
    Request.Command = ELDSessionCommand::SetAICount;
    Request.AICount = 5;
    TestTrue(TEXT("Guest cannot alter AI configuration"), Mode->ProcessSessionCommand(Guest, Request).Reason == ELDSessionReject::NotHost);
    TestTrue(TEXT("Host can choose exactly five AI slots"), Mode->ProcessSessionCommand(Host, Request).Outcome == ELDSessionOutcome::Committed);
    TestEqual(TEXT("AI and humans remain independent slots"), Mode->ReadLobby().Members.Num(), 8);
    const uint64 FullRoster = Mode->RosterRevision;
    TestFalse(TEXT("Final admission rejects a human when all eight human and AI slots are occupied"), Mode->AdmitRoomMember(Fourth, Error));
    FString Shown;
    TestTrue(TEXT("The final admission refusal of a full room carries its client-mapped code"),
        LDDemoEntry::DescribeJoinRefusal(Error, Shown) && Shown.Contains(TEXT("（RoomFull）")));
    TestEqual(TEXT("Failed admission does not advance roster"), Mode->RosterRevision, FullRoster);
    TestTrue(TEXT("Changing AI count preserves human readiness (#331)"),
        Mode->StateFor(Host)->bReady && Mode->StateFor(Guest)->bReady && Mode->StateFor(Third)->bReady);
    Request.Key.RequestSequence = 3;
    Request.Command = ELDSessionCommand::SetReady;
    Request.AICount = 0;
    Request.Ready = true;
    TestTrue(TEXT("Stale roster cannot ready"), Mode->ProcessSessionCommand(Guest, Request).Reason == ELDSessionReject::StaleRoster);
    Request.Key.Generation = 2;
    Request.ExpectedRosterRevision = Mode->RosterRevision;
    TestTrue(TEXT("Different match cannot write even with current roster"), Mode->ProcessSessionCommand(Host, Request).Reason == ELDSessionReject::StaleMatch);
    Request.Key.Generation = 1;
    Request.Key.RequestSequence = 4;
    for (auto* Controller : {Host, Guest, Third})
    {
        TestTrue(TEXT("Current-roster readiness commits"), Mode->ProcessSessionCommand(Controller, Request).Outcome == ELDSessionOutcome::Committed);
    }
    Request.Key.RequestSequence = 5;
    Request.Command = ELDSessionCommand::StartMatch;
    Request.Ready = false;
    TestTrue(TEXT("Non-Host cannot start"), Mode->ProcessSessionCommand(Guest, Request).Reason == ELDSessionReject::NotHost);
    const auto Blocked = Mode->ProcessSessionCommand(Host, Request);
    TestTrue(TEXT("Missing inputs/providers reject instead of starting legacy game"), Blocked.Reason == ELDSessionReject::MissingDemoDefinition
        && Blocked.Outcome == ELDSessionOutcome::Rejected && Mode->MatchPhase == ELDMatchPhase::Lobby && !Blocked.Detail.IsEmpty());
    TestNull(TEXT("Rejected start creates no old combat service"), Mode->Combat.Get());
    TestFalse(TEXT("Rejected start cannot open gameplay write gate"), Mode->IsGameplayWriteOpen(Mode->MatchContext));
    Mode->MatchPhase = ELDMatchPhase::Starting;
    Mode->bAuthorityInitialized = true;
    Mode->LockedAISlots = Mode->LobbyAISlots;
    Mode->PendingReconnects.Add(Fourth);
    Mode->RestartPlayer(Fourth);
    TestTrue(TEXT("Engine login waits for private reconnect proof without creating another body"),
        Mode->PendingReconnects.Contains(Fourth) && !Fourth->GetPawn());
    Mode->PendingReconnects.Remove(Fourth);
    AddExpectedError(TEXT("LD_DEMO_SPAWN_REJECTED"), EAutomationExpectedErrorFlags::Contains, 1);
    Mode->RestartPlayer(Fourth);
    TestNull(TEXT("An unrelated engine restart still cannot bypass the committed lifecycle"), Fourth->GetPawn());
    auto* Opponent = World->SpawnActor<ALDPlayerController>();
    if (!TestNotNull(TEXT("An isolated server opponent controller"), Opponent)) { return false; }
    const auto AI = Mode->RegisterAIContender(*Opponent, 0, Mode->MatchContext);
    if (!TestTrue(TEXT("The opponent registers during preparation: ") + AI.Error, AI.Binding.IsValid())) { return false; }
    Mode->SpawnRandom.Initialize(153);
    int64 OpeningAfterMs = 0;
    int32 OpeningSeed = 0;
    TestTrue(TEXT("The opening plan uses the current server stream"),
        Mode->DrawOpponentOpeningPlan(AI.Binding, OpeningAfterMs, OpeningSeed, Error));
    FRandomStream Replay(OpeningSeed);
    TestEqual(TEXT("The recorded stream state reproduces the opening time"), OpeningAfterMs, int64(Replay.RandRange(1000, 4000)));
    TestEqual(TEXT("The same server stream advanced by exactly that draw"), Mode->SpawnRandom.GetCurrentSeed(), Replay.GetCurrentSeed());
    const int32 BeforeInvalid = Mode->SpawnRandom.GetCurrentSeed();
    TestFalse(TEXT("An invalid binding draws no plan"),
        Mode->DrawOpponentOpeningPlan({}, OpeningAfterMs, OpeningSeed, Error));
    TestEqual(TEXT("A refused plan consumes no random material"), Mode->SpawnRandom.GetCurrentSeed(), BeforeInvalid);
    // P4-B 候补席 (approved design change): a join that passed PreLogin before the start now waits on the bench, bodiless and
    // seatless, instead of being refused with MatchAlreadyStarted.
    TestTrue(TEXT("Admission after PreLogin seats a late join on the bench, never in the started match"),
        Mode->AdmitRoomMember(Fourth, Error) && Mode->IsBenchViewer(Fourth) && Fourth->bBenchSpectator
        && !Mode->Contenders.Contains(Fourth) && !Fourth->GetPawn());
    Request.Key.RequestSequence = 6;
    Request.Command = ELDSessionCommand::SetReady;
    TestTrue(TEXT("Late room mutation is rejected"), Mode->ProcessSessionCommand(Host, Request).Reason == ELDSessionReject::WrongPhase);
    Mode->MatchPhase = ELDMatchPhase::Development;
    TestTrue(TEXT("Only current active context has fast write admission"), Mode->IsGameplayWriteOpen(Mode->MatchContext));
    TestFalse(TEXT("Same network number cannot substitute a different ledger match"),
        Mode->IsGameplayWriteOpen(FLDMatchContext{1, FGuid::NewGuid()}));
    Mode->MatchPhase = ELDMatchPhase::Results;
    TestFalse(TEXT("Terminal phase closes fast write admission"), Mode->IsGameplayWriteOpen(Mode->MatchContext));

    auto* SixRoom = World->SpawnActor<ALDGameMode>();
    auto* SixPublic = World->SpawnActor<ALDGameState>();
    TArray<ALDPlayerController*> SixPlayers;
    for (int32 Index = 0; Index <= LDMatchLifecycle::MaxContenders; ++Index) { SixPlayers.Add(World->SpawnActor<ALDPlayerController>()); }
    if (!SixRoom || !SixPublic || SixPlayers.Contains(nullptr)) { AddError(TEXT("Full-room fixture failed to spawn")); return false; }
    SixPlayers[0]->SetAsLocalPlayerController();
    SixRoom->GameState = SixPublic;
    SixRoom->MatchContext = {2, FGuid::NewGuid()};
    SixRoom->MatchPhase = ELDMatchPhase::Lobby;
    SixRoom->RosterRevision = 1;
    SixRoom->LobbyPublicRevision = 1;
    SixRoom->bDemoWorld = SixRoom->bEntryAccepted = true;
    for (int32 Index = 0; Index < LDMatchLifecycle::MaxContenders; ++Index)
    { TestTrue(FString::Printf(TEXT("Human slot %d is admitted"),Index+1),SixRoom->AdmitRoomMember(SixPlayers[Index],Error)); }
    FLDLobbyView SixLatest;
    TestTrue(TEXT("The full human lobby is accepted by the client projection"),
        LDMatchLifecycle::AcceptLobbyView(SixRoom->ReadLobby(),SixLatest,Error)==ELDLobbyProjectionResult::Accepted);
    TestFalse(TEXT("A human beyond the room capacity is rejected"),SixRoom->AdmitRoomMember(SixPlayers[LDMatchLifecycle::MaxContenders],Error));
    FLDSessionRequest ExcessAI;
    ExcessAI.Key = {2, 1};
    ExcessAI.ExpectedRosterRevision = SixRoom->RosterRevision;
    ExcessAI.Command = ELDSessionCommand::SetAICount;
    ExcessAI.AICount = 1;
    TestTrue(TEXT("AI cannot overfill a full human room"),
        SixRoom->ProcessSessionCommand(SixPlayers[0],ExcessAI).Reason==ELDSessionReject::RoomFull
        && SixRoom->ReadLobby().Members.Num()==LDMatchLifecycle::MaxContenders);
    FLDSessionRequest SixReady;
    SixReady.Key.Generation = 2;
    SixReady.ExpectedRosterRevision = SixRoom->RosterRevision;
    SixReady.Ready = true;
    for (int32 Index = 0; Index < LDMatchLifecycle::MaxContenders; ++Index)
    {
        SixReady.Key.RequestSequence = Index == 0 ? 2 : 1;
        TestTrue(TEXT("Each human of a full room can ready"),
            SixRoom->ProcessSessionCommand(SixPlayers[Index],SixReady).Outcome==ELDSessionOutcome::Committed);
    }
    SixReady.Key.RequestSequence = 3;
    SixReady.Command = ELDSessionCommand::StartMatch;
    SixReady.Ready = false;
    TestTrue(TEXT("A full room of ready humans passes the readiness gate"),
        SixRoom->ProcessSessionCommand(SixPlayers[0],SixReady).Reason!=ELDSessionReject::NotAllReady);

    // #337 §4: A solo Host + AI room passes the readiness gate immediately without needing SetReady from Host.
    auto* SoloRoom = World->SpawnActor<ALDGameMode>();
    auto* SoloPublic = World->SpawnActor<ALDGameState>();
    auto* SoloHost = World->SpawnActor<ALDPlayerController>();
    if (!SoloRoom || !SoloPublic || !SoloHost) { AddError(TEXT("Solo host fixture failed to spawn")); return false; }
    SoloHost->SetAsLocalPlayerController();
    SoloRoom->GameState = SoloPublic;
    SoloRoom->MatchContext = {3, FGuid::NewGuid()};
    SoloRoom->MatchPhase = ELDMatchPhase::Lobby;
    SoloRoom->RosterRevision = 1;
    SoloRoom->LobbyPublicRevision = 1;
    SoloRoom->bDemoWorld = SoloRoom->bEntryAccepted = true;
    TestTrue(TEXT("Solo Host admitted"), SoloRoom->AdmitRoomMember(SoloHost, Error));
    FLDSessionRequest SoloStart;
    SoloStart.Key = {3, 1};
    SoloStart.ExpectedRosterRevision = SoloRoom->RosterRevision;
    SoloStart.Command = ELDSessionCommand::StartMatch;
    TestTrue(TEXT("Solo Host passes readiness gate without clicking Ready (#337)"),
        SoloRoom->ProcessSessionCommand(SoloHost, SoloStart).Reason != ELDSessionReject::NotAllReady);

    // The menu pauses a match with one human; opponent AI never count as a second one, a departed human no longer counts.
    TArray<FLDContenderRecord> SoloRoster;
    SoloRoster.AddDefaulted();
    for (int32 Index = 0; Index < 3; ++Index) { SoloRoster.AddDefaulted_GetRef().Kind = ELDContenderKind::OpponentAI; }
    TestTrue(TEXT("One human with three AI pauses in the field"), ALDGameMode::SoloPlay(ELDMatchPhase::Development, SoloRoster));
    TestTrue(TEXT("One human with three AI pauses in a rest"), ALDGameMode::SoloPlay(ELDMatchPhase::Rest, SoloRoster));
    TestFalse(TEXT("The Lobby is not a match to pause"), ALDGameMode::SoloPlay(ELDMatchPhase::Lobby, SoloRoster));
    FLDContenderRecord& Second = SoloRoster.AddDefaulted_GetRef();
    TestFalse(TEXT("A second human keeps the match running"), ALDGameMode::SoloPlay(ELDMatchPhase::Development, SoloRoster));
    Second.bLeft = true;
    TestTrue(TEXT("Once the second human has left, the menu pauses again"), ALDGameMode::SoloPlay(ELDMatchPhase::CaptureOpen, SoloRoster));
    return true;
}

// Issue #29: a Host that quits with clients connected tears its world down while a living owner's body and resource
// records are being released. Owner views stop first; a real mismatch in a playing phase stays an authority fault.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOwnerViewTeardownTest, "Lockdown.Rules.DemoOwnerViewTeardown", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDOwnerViewTeardownTest::RunTest(const FString& Parameters)
{
    FLDTestWorld Fixture(true); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Isolated owner-view fixture world"), World)) { return false; }
    ON_SCOPE_EXIT { World->bIsTearingDown = false; };
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Host = World->SpawnActor<ALDPlayerController>();
    auto* Guest = World->SpawnActor<ALDPlayerController>();
    if (!Mode || !Public || !Host || !Guest) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Host->SetAsLocalPlayerController();
    Mode->GameState = Public;
    Mode->MatchContext = {1, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Lobby;
    Mode->RosterRevision = 1;
    Mode->bDemoWorld = Mode->bEntryAccepted = true;
    FString Error;
    if (!TestTrue(TEXT("The Host and its client join the room"), Mode->AdmitRoomMember(Host, Error) && Mode->AdmitRoomMember(Guest, Error)))
    {
        AddError(Error);
        return false;
    }
    auto* Life = Mode->Lives.Find(Mode->ContenderId(Guest));
    FLDOwnerState* State = Mode->StateFor(Guest);
    if (!TestNotNull(TEXT("The client has a life record"), Life) || !TestNotNull(TEXT("The client has an owner record"), State)) { return false; }
    // A living owner whose body and resource records are already gone: what a world teardown leaves behind.
    Life->Phase = ELDLifePhase::Alive;
    uint64 Revision = State->Revision;
    const auto Untouched = [&](ELDMatchPhase Phase)
    {
        return Mode->MatchPhase == Phase && Mode->EntryFailure.IsEmpty() && State->Revision == Revision
            && Guest->OwnerState.Revision == Revision;
    };
    for (const ELDMatchPhase Phase : {ELDMatchPhase::Closing, ELDMatchPhase::Resetting})
    {
        Mode->MatchPhase = Phase;
        Mode->SyncOwner(Guest);
        TestTrue(TEXT("A closed room or a retiring match publishes no owner view and reports no projection fault"), Untouched(Phase));
    }
    Mode->MatchPhase = ELDMatchPhase::Development;
    World->bIsTearingDown = true;
    Mode->SyncOwner(Guest);
    TestTrue(TEXT("World teardown mid-match publishes no owner view and reports no projection fault"),
        Untouched(ELDMatchPhase::Development));
    World->bIsTearingDown = false;
    Life->Phase = ELDLifePhase::Unspawned;
    Mode->SyncOwner(Guest);
    TestTrue(TEXT("A playing phase still publishes a consistent owner view"),
        Mode->MatchPhase == ELDMatchPhase::Development && State->Revision == Revision + 1 && Guest->OwnerState.Revision == State->Revision);
    Life->Phase = ELDLifePhase::Alive;
    AddExpectedError(TEXT("LD_DEMO_AUTHORITY_FAULT"), EAutomationExpectedErrorFlags::Contains, 1);
    Mode->SyncOwner(Guest);
    TestTrue(TEXT("A real projection mismatch in a playing phase is still an authority fault"),
        Mode->MatchPhase == ELDMatchPhase::Faulted && Mode->EntryFailure.Contains(TEXT("no matching committed resource/body projection")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoLobbyReadModelTest, "Lockdown.Rules.DemoLobbyReadModel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoLobbyReadModelTest::RunTest(const FString& Parameters)
{
    FLDLobbyView Candidate, Latest;
    Candidate.Generation = 1;
    Candidate.Phase = ELDMatchPhase::Lobby;
    Candidate.RosterRevision = 3;
    Candidate.PublicRevision = 8;
    FLDLobbyMember Host;
    Host.ContenderId = FGuid::NewGuid();
    Host.Name = TEXT("Host");
    Host.Host = true;
    Candidate.Members.Add(Host);
    FString Error;
    TestTrue(TEXT("Initial bounded public roster is accepted"),
        LDMatchLifecycle::AcceptLobbyView(Candidate, Latest, Error) == ELDLobbyProjectionResult::Accepted);
    TestTrue(TEXT("Duplicate publication is not reapplied"),
        LDMatchLifecycle::AcceptLobbyView(Candidate, Latest, Error) == ELDLobbyProjectionResult::Stale);
    Candidate.PublicRevision = 9;
    Candidate.RosterRevision = 2;
    TestTrue(TEXT("Higher publication cannot roll back the structural roster"),
        LDMatchLifecycle::AcceptLobbyView(Candidate, Latest, Error) == ELDLobbyProjectionResult::Stale);
    TestEqual(TEXT("Refusal retains the accepted projection"), Latest.PublicRevision, uint64(8));
    Candidate = Latest;
    Candidate.PublicRevision = 9;
    Candidate.Members[0].Ready = true;
    Candidate.CanStart = true;
    TestTrue(TEXT("Ready-only update retains structure and can describe readiness"),
        LDMatchLifecycle::AcceptLobbyView(Candidate, Latest, Error) == ELDLobbyProjectionResult::Accepted);
    const auto Stable = Latest;
    auto Reject = [&](FLDLobbyView Invalid, const TCHAR* Name)
    {
        Invalid.PublicRevision = Stable.PublicRevision + 1;
        TestTrue(Name, LDMatchLifecycle::AcceptLobbyView(Invalid, Latest, Error) == ELDLobbyProjectionResult::Malformed);
        TestTrue(TEXT("Malformed data does not replace the current view"),
            Latest.PublicRevision == Stable.PublicRevision && Latest.Members.Num() == Stable.Members.Num());
        TestFalse(TEXT("Malformed publication has explicit feedback"), Error.IsEmpty());
    };
    Candidate = Stable;
    const FLDLobbyMember Duplicate = Candidate.Members[0];
    Candidate.Members.Add(Duplicate);
    Reject(Candidate, TEXT("Duplicate contender IDs cannot create additional members"));
    Candidate = Stable;
    Candidate.Members[0].ContenderId.Invalidate();
    Reject(Candidate, TEXT("Invalid contender identity is rejected"));
    Candidate = Stable;
    Candidate.Members[0].Kind = ELDContenderKind::OpponentAI;
    Candidate.AICount = 1;
    Reject(Candidate, TEXT("An AI cannot claim Host identity"));
    Candidate = Stable;
    Candidate.AICount = 1;
    Reject(Candidate, TEXT("Advertised AI count must match the actual public rows"));
    Candidate = Stable;
    Candidate.Members[0].Ready = false;
    Reject(Candidate, TEXT("Start readiness cannot bypass an unready human"));
    Candidate = Stable;
    Candidate.StartBlocker = TEXT("Provider missing");
    Reject(Candidate, TEXT("A blocked room cannot advertise start availability"));
    Candidate = Stable;
    Candidate.Members[0].Name = FString::ChrN(65, TEXT('x'));
    Reject(Candidate, TEXT("Member labels remain bounded"));
    Candidate = Stable;
    Candidate.Phase = static_cast<ELDMatchPhase>(255);
    Reject(Candidate, TEXT("Unknown phase does not enter the UI"));
    Candidate = Stable;
    Candidate.PreviousResultId = FGuid::NewGuid();
    Candidate.Members[0].PreviousAIContender = FGuid::NewGuid();
    Reject(Candidate, TEXT("A human cannot claim an old AI result identity"));
    Candidate = Stable;
    Candidate.Phase = ELDMatchPhase::Development;
    Candidate.CanStart = false;
    Candidate.PreviousResultId = FGuid::NewGuid();
    Reject(Candidate, TEXT("Previous result mapping is only published in the Lobby"));
    Candidate = Stable;
    while (Candidate.Members.Num() <= LDMatchLifecycle::MaxContenders)
    {
        FLDLobbyMember Member;
        Member.ContenderId = FGuid::NewGuid();
        Member.Name = TEXT("Guest");
        Member.Ready = true;
        Candidate.Members.Add(Member);
    }
    Reject(Candidate, TEXT("Human rows beyond the room capacity exceed the Demo structure"));
    Candidate = Stable;
    Candidate.Generation = 2;
    Candidate.RosterRevision = Candidate.PublicRevision = 1;
    Candidate.CanStart = false;
    Candidate.Members[0].Ready = false;
    TestTrue(TEXT("New generation may start fresh independent revisions"),
        LDMatchLifecycle::AcceptLobbyView(Candidate, Latest, Error) == ELDLobbyProjectionResult::Accepted);
    TestTrue(TEXT("Old generation cannot overwrite a new room"),
        LDMatchLifecycle::AcceptLobbyView(Stable, Latest, Error) == ELDLobbyProjectionResult::Stale);
    Candidate = Latest;
    ++Candidate.PublicRevision;
    Candidate.Phase = ELDMatchPhase::Closing;
    Candidate.Members[0].Host = false;
    TestTrue(TEXT("Host loss may publish closing without inventing a replacement Host"),
        LDMatchLifecycle::AcceptLobbyView(Candidate, Latest, Error) == ELDLobbyProjectionResult::Accepted);
    return true;
}
// ---- P4-B 8 人派对开黑硬化 ----
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPartySessionTest, "Lockdown.Rules.DemoPartySession", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPartySessionTest::RunTest(const FString& Parameters)
{
    // The signal hint and the results page's majority are pure rules shared by the HUD and the authority.
    int32 Left = -1;
    TestFalse(TEXT("The signal hint stays hidden below 3.5 s without Host packets"), LDMatchLifecycle::SignalHint(3.49, 30., Left));
    TestTrue(TEXT("From 3.5 s of silence the hint counts down to the connection's own timeout"),
        LDMatchLifecycle::SignalHint(3.5, 30., Left) && Left == 27);
    TestTrue(TEXT("A timeout already due reads zero, never negative"), LDMatchLifecycle::SignalHint(45., 30., Left) && Left == 0);
    TestTrue(TEXT("Half of the present humans light the automatic return"),
        LDMatchLifecycle::RematchMajority(1, 2) && LDMatchLifecycle::RematchMajority(2, 4) && LDMatchLifecycle::RematchMajority(3, 4));
    TestFalse(TEXT("Fewer than half, or nobody present, never light it"),
        LDMatchLifecycle::RematchMajority(1, 3) || LDMatchLifecycle::RematchMajority(0, 0) || LDMatchLifecycle::RematchMajority(0, 2));
    TestTrue(TEXT("The bench fits while seated humans and bench stay within the eight places"),
        LDMatchLifecycle::BenchHasRoom(4, 3) && !LDMatchLifecycle::BenchHasRoom(4, 4) && !LDMatchLifecycle::BenchHasRoom(8, 0));
    {
        FLDSessionRequest Wait;
        Wait.Key = {1, 1};
        Wait.ExpectedRosterRevision = 1;
        Wait.Command = ELDSessionCommand::ExtendRematch;
        TestEqual(TEXT("ExtendRematch keeps its appended wire number"), uint8(ELDSessionCommand::ExtendRematch), uint8(8));
        TestFalse(TEXT("A wait without its result is malformed"), Wait.HasValidShape());
        Wait.ExpectedResult = FGuid::NewGuid();
        TestTrue(TEXT("A wait names the locked result"), Wait.HasValidShape());
        Wait.Ready = true;
        TestFalse(TEXT("A wait carries no vote"), Wait.HasValidShape());
    }

    // 房间短口令: a deterministic local round trip of IPv4:Port with a checksum, no server involved.
    FString Code, Endpoint, Why;
    TestTrue(TEXT("The default port packs into FG-XXXX-XXXX"),
        LDRoomCode::Encode(TEXT("192.168.1.23:7777"), Code) && Code == TEXT("FG-Q91H-819S"));
    TestTrue(TEXT("The short code decodes back to the address and the default port"),
        LDRoomCode::Decode(Code, Endpoint, Why) && Endpoint == TEXT("192.168.1.23:7777"));
    TestTrue(TEXT("A code typed loosely (case, spaces, I for 1) still decodes"),
        LDRoomCode::Decode(TEXT(" fg q91h 8i9s "), Endpoint, Why) && Endpoint == TEXT("192.168.1.23:7777"));
    TestTrue(TEXT("Any other port takes the long FG-XXXX-XXXX-XXXX form"),
        LDRoomCode::Encode(TEXT("10.0.0.5:7778"), Code) && Code == TEXT("FG-2HGR-CSDQ-DKAF")
        && LDRoomCode::Decode(Code, Endpoint, Why) && Endpoint == TEXT("10.0.0.5:7778"));
    for (const TCHAR* Address : {TEXT("255.255.255.255:65535"), TEXT("1.2.3.4:1"), TEXT("203.0.113.77:7777")})
    {
        FString Back;
        TestTrue(TEXT("Every IPv4 endpoint round-trips exactly"),
            LDRoomCode::Encode(Address, Code) && LDRoomCode::Decode(Code, Back, Why) && Back == Address);
    }
    for (const TCHAR* Address : {TEXT("localhost:7777"), TEXT("0.0.0.0:7777"), TEXT("1.2.3:7777"), TEXT("256.1.1.1:7777"),
        TEXT("1.2.3.4:0"), TEXT("1.2.3.4:+80"), TEXT("1.2.3.4")})
    {
        TestFalse(TEXT("Only a real IPv4 endpoint becomes a code"), LDRoomCode::Encode(Address, Code));
    }
    TestTrue(TEXT("A wrong length is refused with a Chinese reason"), !LDRoomCode::Decode(TEXT("FG-Q91H-81"), Endpoint, Why)
        && Why.Contains(TEXT("长度")) && Endpoint.IsEmpty());
    TestTrue(TEXT("A character outside the code alphabet is refused"), !LDRoomCode::Decode(TEXT("FG-Q91H-819U"), Endpoint, Why)
        && Why.Contains(TEXT("无效字符")));
    TestTrue(TEXT("Text without the FG- prefix is no code"), !LDRoomCode::Decode(TEXT("XX-Q91H-819S"), Endpoint, Why) && !Why.IsEmpty());
    {
        const FString Alphabet = TEXT("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
        const FString Body = TEXT("Q91H819S");
        int32 Tried = 0, Rejected = 0;
        for (int32 Index = 0; Index < Body.Len(); ++Index)
        {
            for (const TCHAR Digit : Alphabet)
            {
                if (Digit == Body[Index]) { continue; }
                FString Typo = Body;
                Typo[Index] = Digit;
                ++Tried;
                if (!LDRoomCode::Decode(TEXT("FG-") + Typo, Endpoint, Why)) { ++Rejected; }
            }
        }
        TestTrue(TEXT("The checksum turns away almost every single-character typo"), Tried == 248 && Rejected * 100 >= Tried * 95);
    }
    TestEqual(TEXT("The room page masks the address and keeps the port"), LDRoomCode::MaskEndpoint(TEXT("192.168.1.23:7777")),
        FString(TEXT("***.***.***.***:7777")));
    TestTrue(TEXT("The join box tells a code from an address"),
        LDRoomCode::LooksLikeCode(TEXT(" fg-Q91H-819S")) && !LDRoomCode::LooksLikeCode(TEXT("192.168.1.23:7777")));

    // A room with four humans and one AI plays a match; late friends wait on the bench.
    LDMatchProviders::FScopedTestTable Providers({});
    FLDTestWorld Fixture(true); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Isolated party fixture world"), World)) { return false; }
    auto* Instance = NewObject<ULDGameInstance>(GEngine);
    World->SetGameInstance(Instance);
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    TArray<ALDPlayerController*> Seated, Late;
    for (int32 Index = 0; Index < 4; ++Index) { Seated.Add(World->SpawnActor<ALDPlayerController>()); }
    for (int32 Index = 0; Index < 5; ++Index) { Late.Add(World->SpawnActor<ALDPlayerController>()); }
    if (!Mode || !Public || Seated.Contains(nullptr) || Late.Contains(nullptr)) { AddError(TEXT("Party fixture actors failed to spawn")); return false; }
    Seated[0]->SetAsLocalPlayerController();
    FString Error;
    uint32 Generation = 0;
    if (!TestTrue(TEXT("The room allocates its first match generation"), Instance->AllocateMatchGeneration(Generation, Error))) { return false; }
    Mode->GameState = Public;
    Mode->MatchContext = {Generation, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Lobby;
    Mode->RosterRevision = 1;
    Mode->bDemoWorld = Mode->bEntryAccepted = true;
    for (ALDPlayerController* Human : Seated)
    {
        if (!TestTrue(TEXT("A human takes a Lobby seat"), Mode->AdmitRoomMember(Human, Error))) { AddError(Error); return false; }
    }
    Mode->LobbyAISlots.Add(FGuid::NewGuid());
    Mode->MatchPhase = ELDMatchPhase::Development;
    for (int32 Index = 0; Index < 4; ++Index)
    {
        TestTrue(TEXT("A late friend of the running match waits on the bench"),
            Mode->AdmitRoomMember(Late[Index], Error) && Mode->IsBenchViewer(Late[Index]) && Late[Index]->bBenchSpectator
            && !Mode->Contenders.Contains(Late[Index]) && !Late[Index]->GetPawn());
    }
    FString Shown;
    TestTrue(TEXT("Beyond eight seated humans and bench a join is refused as full, with a Chinese reason"),
        !Mode->AdmitRoomMember(Late[4], Error) && LDDemoEntry::DescribeJoinRefusal(Error, Shown) && Shown.Contains(TEXT("（RoomFull）"))
        && Error.Contains(TEXT("候补席")) && !Mode->IsBenchViewer(Late[4]));
    TestEqual(TEXT("The public room names the bench, not its bodies"), Mode->ReadLobby().Bench.Num(), 4);
    Mode->Bench.Remove(Late[2]);
    Mode->Bench.Remove(Late[3]);
    Mode->RoomRuleset = ELDRuleset::Practice;
    TestTrue(TEXT("A practice room never takes a bench"),
        !Mode->AdmitRoomMember(Late[4], Error) && LDDemoEntry::DescribeJoinRefusal(Error, Shown) && Shown.Contains(TEXT("（MatchAlreadyStarted）")));
    Mode->RoomRuleset = ELDRuleset::Classic;

    // The results page: half of the present humans light the server's automatic return; 等我十秒 extends it once.
    if (!LDTestApprovedFixture::Read(*this, Mode->DemoContent)) { return false; }
    const FLDDemoContentParameters& Approved = Mode->DemoContent->Get().Parameters;
    TestTrue(TEXT("The automatic return and its extension are approved data"), Approved.RematchCountdownMs > 0 && Approved.RematchExtendMs > 0);
    Mode->MatchPhase = ELDMatchPhase::Results;
    Mode->ResultView.ResultId = FGuid::NewGuid();
    Mode->PublishLobby();
    uint64 Sequence = 0;
    const auto Send = [&](ALDPlayerController* Who, ELDSessionCommand Command, bool bReady)
    {
        FLDSessionRequest Request;
        Request.Key = {Mode->MatchContext.Generation, ++Sequence};
        Request.Command = Command;
        Request.ExpectedRosterRevision = Mode->RosterRevision;
        Request.Ready = bReady;
        Request.ExpectedResult = Mode->ResultView.ResultId;
        return Mode->ProcessSessionCommand(Who, Request);
    };
    TestTrue(TEXT("One of four votes does not count down"),
        Send(Seated[0], ELDSessionCommand::VoteRematch, true).Outcome == ELDSessionOutcome::Committed && Mode->RematchReturnAt == 0.
        && Public->DemoLobby.RematchReturnAt == 0.);
    const double CountdownSeconds = double(Approved.RematchCountdownMs) / 1000.;
    TestTrue(TEXT("Two of four votes light the public automatic return"),
        Send(Seated[1], ELDSessionCommand::VoteRematch, true).Outcome == ELDSessionOutcome::Committed
        && FMath::IsNearlyEqual(Mode->RematchReturnAt, FMath::Max(World->GetTimeSeconds(), Mode->WinnerMomentEndsAt) + CountdownSeconds, 1e-6)
        && Public->DemoLobby.RematchReturnAt == Mode->RematchReturnAt);
    const double Lit = Mode->RematchReturnAt;
    TestTrue(TEXT("A player who already wants another round has nothing to wait for"),
        Send(Seated[1], ELDSessionCommand::ExtendRematch, false).Reason == ELDSessionReject::InvalidRequest && Mode->RematchReturnAt == Lit);
    const FGuid Waiter = Mode->ContenderId(Seated[2]);
    TestTrue(TEXT("A player who has not voted extends the return once, for everyone"),
        Send(Seated[2], ELDSessionCommand::ExtendRematch, false).Outcome == ELDSessionOutcome::Committed
        && FMath::IsNearlyEqual(Mode->RematchReturnAt, Lit + double(Approved.RematchExtendMs) / 1000., 1e-6)
        && Public->DemoLobby.RematchExtended == TArray<FGuid>{Waiter});
    const double Extended = Mode->RematchReturnAt;
    TestTrue(TEXT("等我十秒 works once per result"),
        Send(Seated[2], ELDSessionCommand::ExtendRematch, false).Reason == ELDSessionReject::InvalidRequest && Mode->RematchReturnAt == Extended);
    TestTrue(TEXT("Losing the majority ends the count"),
        Send(Seated[0], ELDSessionCommand::VoteRematch, false).Outcome == ELDSessionOutcome::Committed && Mode->RematchReturnAt == 0.
        && Public->DemoLobby.RematchReturnAt == 0.);
    TestTrue(TEXT("Without a count there is nothing to extend"),
        Send(Seated[3], ELDSessionCommand::ExtendRematch, false).Reason == ELDSessionReject::WrongPhase);
    TestTrue(TEXT("A new majority lights a fresh count; the used wait stays used"),
        Send(Seated[0], ELDSessionCommand::VoteRematch, true).Outcome == ELDSessionOutcome::Committed && Mode->RematchReturnAt > 0.
        && Public->DemoLobby.RematchExtended == TArray<FGuid>{Waiter});
    Mode->ReturnForRematch(Mode->ResultView.ResultId);
    TestTrue(TEXT("Before its end the count keeps the page open"), Mode->MatchPhase == ELDMatchPhase::Results);
    // The server clock reaches the count's end.
    World->TimeSeconds = Mode->RematchReturnAt;
    const int32 AIBefore = Mode->LobbyAISlots.Num();
    Mode->ReturnForRematch(Mode->ResultView.ResultId);
    TestTrue(TEXT("At its end the room returns by itself without everyone's vote"), Mode->MatchPhase == ELDMatchPhase::Lobby);
    TestTrue(TEXT("The bench takes real seats in the new room, the first one retiring the one AI slot"),
        Mode->Bench.IsEmpty() && Mode->Contenders.Contains(Late[0]) && Mode->Contenders.Contains(Late[1])
        && !Late[0]->bBenchSpectator && !Late[1]->bBenchSpectator && AIBefore == 1 && Mode->LobbyAISlots.IsEmpty()
        && Mode->ReadLobby().Members.FilterByPredicate([](const FLDLobbyMember& Row) { return Row.Kind == ELDContenderKind::Human; }).Num() == 6
        && Mode->ReadLobby().Bench.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPartyParkTest, "Lockdown.Rules.DemoPartyPark", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPartyParkTest::RunTest(const FString& Parameters)
{
    LDMatchProviders::FScopedTestTable Providers({});
    FLDTestWorld Fixture(true); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Isolated park fixture world"), World)) { return false; }
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* Parked = World->SpawnActor<ALDPlayerController>();
    auto* Body = World->SpawnActor<ALDCharacter>();
    if (!Mode || !Public || !Driver || !Parked || !Body) { AddError(TEXT("Park fixture actors failed to spawn")); return false; }
    World->CopyGameState(Mode, Public);
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->GameState = Public;
    Mode->MatchContext = {1, FGuid::NewGuid()};
    Mode->AuthorityBoundary.Match = Mode->MatchContext;
    Mode->MatchPhase = ELDMatchPhase::Development;
    Mode->Combat = Driver;
    if (!LDTestApprovedFixture::Read(*this, Mode->DemoContent)) { return false; }
    const int64 SettleMs = Mode->DemoContent->Get().Parameters.DisconnectSettleMs;
    TestTrue(TEXT("The settlement window is approved data (LIFE.DisconnectSettleSec)"), SettleMs > 0);
    const FLDCombatBodyRef Ref{{ELDVictimKind::Contender, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    const FGuid Id = Ref.Victim.EntityId;
    auto& Life = Mode->Lives.Add(Id);
    Life.Phase = ELDLifePhase::Alive;
    Life.Life = 1;
    Life.Revision = 1;
    Life.Body = Life.MotionBody = Ref;
    Life.Actor = Body;
    FLDBodyCombatState State;
    State.Identity = Ref.BodyIdentity;
    State.Victim = Ref.Victim;
    State.Resources.HpP2 = 50000;
    State.Resources.MaxHpP2 = 100000;
    State.Resources.Revision = 1;
    State.AttributeRevision = 1;
    FLDObservedPublicFacts Facts;
    Facts.Level = 1;
    State.PublicFacts = Facts;
    Driver->Bodies.Add(Body, MoveTemp(State));
    FLDCombatEntityRecord Record;
    Record.Kind = ELDVictimKind::Contender;
    Record.Entity = Id;
    FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
    Track.IssuedCooldownId = FGuid::NewGuid();
    Track.ReadyAtMs = 9000;
    Driver->Records.Add(Id, MoveTemp(Record));
    FLDContenderRecord Member;
    Member.Session = Id;
    Member.bDisconnected = true;
    Mode->Contenders.Add(Parked, Member);
    const FGuid Attacker = FGuid::NewGuid();
    FString Error;
    const auto Sync = [&]()
    {
        // The match start's permit is the only one an isolated fixture can mint without a native step.
        Mode->MatchPhase = ELDMatchPhase::Starting;
        const bool bSynced = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::RespawnsAndWorld,
            [&](const FLDGameplayWritePermit& Permit) { return Driver->SyncParkedContenders(Permit, Error); }, Error);
        Mode->MatchPhase = ELDMatchPhase::Development;
        if (!bSynced) { AddError(Error); }
        return bSynced;
    };
    const auto Cues = [&]()
    {
        FLDObservedPublicFacts Read;
        FString ReadError;
        return Mode->ReadObservedPublicFacts(Mode->MatchContext, Ref, Read, ReadError) ? int32(Read.CueFlags) : -1;
    };
    const auto Protected = [&]()
    {
        TArray<LDAirdrop::FCandidate> Feet;
        Driver->ReadLivingContenderFeet(Feet);
        return Feet.Num() == 1 && Feet[0].bProtected;
    };
    FLDBodyCombatState& Registered = Driver->Bodies.FindChecked(Body);
    Mode->AuthorityNowMs = 1000;
    Mode->BeginDisconnectPark(Id);
    TestEqual(TEXT("The disconnect's window ends exactly its approved length later"), Mode->DisconnectParkAtMs(Id), 1000 + SettleMs);
    TestEqual(TEXT("The window's end is an exact authority boundary"), Mode->NextLifeDueMs(), 1000 + SettleMs);
    Mode->AuthorityNowMs = 1000 + SettleMs - 1;
    if (!Sync()) { return false; }
    TestTrue(TEXT("Inside the window the disconnected body still takes damage: no pulled-plug escape"),
        !Mode->IsContenderParked(Id) && !Mode->IsContenderProtected(Id) && !Registered.bSuspended && !Driver->IsIsolated(Attacker, Registered)
        && !Protected() && Cues() >= 0 && (Cues() & LDObservation::Reconnecting) == 0);
    Mode->AuthorityNowMs = 1000 + SettleMs;
    if (!Sync()) { return false; }
    TestTrue(TEXT("Past the window the body is parked: undamageable and untargetable"),
        Mode->IsContenderParked(Id) && Mode->IsContenderProtected(Id) && Registered.bSuspended && Driver->IsIsolated(Attacker, Registered));
    TestTrue(TEXT("A parked body stays in sight with its public 重连中, and camps and pickups pass it by"),
        !Driver->IsHiddenFrom(Attacker, Ref) && Cues() >= 0 && (Cues() & LDObservation::Reconnecting) != 0 && Protected());
    Mode->AuthorityNowMs = 1000 + SettleMs + 5000;
    Mode->EndDisconnectPark(Id);
    Mode->Contenders.FindChecked(Parked).bDisconnected = false;
    if (!Sync()) { return false; }
    TestTrue(TEXT("A resume restores the same body in place, with no heal and its out-of-combat clock restarted"),
        !Mode->IsContenderParked(Id) && !Registered.bSuspended && Registered.Resources.HpP2 == 50000
        && Registered.LastCombatAtMs == Mode->AuthorityNowMs && Mode->DisconnectParkAtMs(Id) == 0
        && (Cues() & LDObservation::Reconnecting) == 0);
    TestEqual(TEXT("Cooldowns are absolute instants: they kept running through the park"),
        Driver->Records.FindChecked(Id).Tracks[0].ReadyAtMs, int64(9000));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOpponentAINamesTest,"Lockdown.Rules.DemoSession.OpponentAINames",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDOpponentAINamesTest::RunTest(const FString&)
{
    // PO 2026-12-19 (ai_only, 贴吧整活): one name per AI slot from the pool, the lobby's and the match's alike.
    const TConstArrayView<const TCHAR*> Pool=LDMatchLifecycle::OpponentAINamePool();
    TestEqual(TEXT("The pool holds 48 names"),Pool.Num(),48);
    TSet<FString> Seen;
    for(const TCHAR* Name:Pool)
    {
        FString Error;
        const FString Each(Name);
        TestTrue(FString::Printf(TEXT("%s passes the name rule and fits the strip's 6 characters"),Name),
            ULDControlSettings::ValidatePlayerName(Each,Error)&&Each.Len()<=6);
        TestFalse(FString::Printf(TEXT("%s is listed once"),Name),Seen.Contains(Each));
        Seen.Add(Each);
    }
    TArray<FGuid> Slots;
    for(int32 Index=0;Index<7;++Index){Slots.Add(FGuid(1u+Index,2u,3u,4u));}
    const TArray<FString> Humans={FString(Pool[0]),FString(Pool[GetTypeHash(Slots[0])%uint32(Pool.Num())]),TEXT("玩家")};
    const TArray<FString> Lobby=LDMatchLifecycle::ResolveOpponentAINames(Slots,Humans,false);
    TSet<FString> Unique(Lobby);
    TestTrue(TEXT("Seven AIs: seven names, none a human's"),Lobby.Num()==7&&Unique.Num()==7
        &&!Lobby.ContainsByPredicate([&Humans](const FString& Name){return Humans.Contains(Name);}));
    TestTrue(TEXT("The match the lobby starts (the same ids) names them alike"),LDMatchLifecycle::ResolveOpponentAINames(Slots,Humans,false)==Lobby);
    TArray<FGuid> Fewer=Slots;Fewer.SetNum(3);
    const TArray<FString> Three=LDMatchLifecycle::ResolveOpponentAINames(Fewer,Humans,false);
    TestTrue(TEXT("Removing AIs leaves the others' names"),Three.Num()==3&&Three[0]==Lobby[0]&&Three[1]==Lobby[1]&&Three[2]==Lobby[2]);
    TArray<FGuid> Fresh;
    for(int32 Index=0;Index<7;++Index){Fresh.Add(FGuid(101u+Index*7919u,5u,6u,7u));}
    TestTrue(TEXT("The next lobby's fresh ids draw another set"),LDMatchLifecycle::ResolveOpponentAINames(Fresh,Humans,false)!=Lobby);
    const TArray<FString> Dummies=LDMatchLifecycle::ResolveOpponentAINames(Fewer,Humans,true);
    TestTrue(TEXT("The VFX test room keeps its dummies"),Dummies==TArray<FString>({TEXT("假人 1"),TEXT("假人 2"),TEXT("假人 3")}));
    return true;
}
#endif
