#include "Framework/LDGameState.h"
#include "Character/LDPlayerDeathFx.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDRuleset.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Region/LDMapRegistry.h"
#include "World/LDAirdrop.h"
#include "World/LDArenaFenceMarker.h"
#include "World/LDEmblemMarker.h"
#include "World/LDHotspotSmokeMarker.h"
#include "World/LDLockerMarker.h"
#include "Framework/LDPlayerController.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

ALDPlayerState::ALDPlayerState() { bOnlyRelevantToOwner=true; bAlwaysRelevant=false; }

void ALDGameState::MulticastPlayerDeathFx_Implementation(FVector_NetQuantize Floor, FVector_NetQuantizeNormal Normal, FVector_NetQuantizeNormal Away)
{
    if (UWorld* World = GetWorld()) { ALDPlayerDeathFx::Play(*World, Floor, Normal, Away); }
}

void ALDGameState::OnRep_DemoLobby()
{
    FString Error;
    const auto Result=LDMatchLifecycle::AcceptLobbyView(DemoLobby,LatestDemoLobby,Error,ALDVFXTestGameMode::IsTestWorld(GetWorld()));
    if (Result==ELDLobbyProjectionResult::Accepted) { return; }
    DemoLobby=LatestDemoLobby;
    if (Result==ELDLobbyProjectionResult::Malformed)
    { UE_LOG(LogLDMatch,Warning,TEXT("LD_LOBBY_PROJECTION_REJECTED %s"),*Error); }
    else { UE_LOG(LogLDMatch,Verbose,TEXT("LD_LOBBY_PROJECTION_STALE")); }
}

void ALDGameState::OnRep_DemoClock()
{
    FString Error;
    const auto Result=LDMatchLifecycle::AcceptClockView(DemoClock,LatestDemoClock,Error);
    if (Result==ELDClockProjectionResult::Accepted) { return; }
    DemoClock=LatestDemoClock;
    if (Result==ELDClockProjectionResult::Malformed)
    { UE_LOG(LogLDMatch,Warning,TEXT("LD_CLOCK_PROJECTION_REJECTED %s"),*Error); }
}

void ALDGameState::OnRep_PublicMatch()
{
    FString Error;
    const auto Result=LDCapture::AcceptPublicMatchView(PublicMatch,LatestPublicMatch,Error);
    if (Result!=ELDLobbyProjectionResult::Accepted)
    {
        PublicMatch=LatestPublicMatch;
        if (Result==ELDLobbyProjectionResult::Malformed)
        { UE_LOG(LogLDMatch,Warning,TEXT("LD_PUBLIC_MATCH_REJECTED %s"),*Error); }
    }
    SyncCaptureMarker();
    SyncAirdropMarker();
    SyncEscortMarker();
    SyncArenaFence();
    SyncHotspotSmoke();
    SyncEmblemMarker();
    SyncLockerMarker();
}

void ALDGameState::SyncEmblemMarker()
{
    UWorld* World=GetWorld();
    const FLDEmblemView* Lying=PublicMatch.Emblems.FindByPredicate([](const FLDEmblemView& Emblem){return Emblem.Serial!=0&&!Emblem.Carrier.IsValid();});
    const bool bShow=Lying&&World&&ShowsWorldEvents();
    ALDEmblemMarker* Marker=EmblemMarker.Get();
    if (Marker&&(!bShow||Marker->GetGeneration()!=PublicMatch.Generation||Marker->GetSerial()!=Lying->Serial))
    {
        Marker->Destroy();
        EmblemMarker.Reset();
        Marker=nullptr;
    }
    if (!bShow) { return; }
    if (Marker) { Marker->MoveTo(Lying->PositionCm); return; }
    // Without the catalog's emblem the world label's emblem stays the only look; tried once per match.
    if (EmblemMarkerFailedGeneration==PublicMatch.Generation) { return; }
    FString Error;
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags|=RF_Transient;
    Marker=World->SpawnActor<ALDEmblemMarker>(Spawn);
    if (!Marker||!Marker->Build(Lying->PositionCm,PublicMatch.Generation,Lying->Serial,Error))
    {
        if (Marker) { Marker->Destroy(); }
        EmblemMarkerFailedGeneration=PublicMatch.Generation;
        UE_LOG(LogLDMatch,Display,TEXT("LD_EMBLEM_PROP_UNAVAILABLE generation=%u %s"),PublicMatch.Generation,*Error);
        return;
    }
    EmblemMarker=Marker;
}

void ALDGameState::SyncLockerMarker()
{
    UWorld* World=GetWorld();
    ALDLockerMarker* Marker=LockerMarker.Get();
    if (!World||!ShowsWorldEvents())
    {
        if (Marker) { Marker->Destroy(); LockerMarker.Reset(); }
        return;
    }
    if (!Marker)
    {
        if (PublicMatch.Lockers.IsEmpty()) { return; }
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags|=RF_Transient;
        Marker=World->SpawnActor<ALDLockerMarker>(Spawn);
        if (!Marker) { return; }
        LockerMarker=Marker;
        // 3B: each shown locker draws its opening reach (EXPLORE.LockerRadiusCm) on the ground.
        FString Error;
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        if (LDDemoEntry::LoadRuntimeContent(Content,Error)&&Content)
        {
            const FLDDemoRational& Reach=Content->Get().Parameters.Explore.LockerRadiusCm;
            Marker->SetReachCm(Reach.Denominator>0?double(Reach.Numerator)/double(Reach.Denominator):0.);
        }
    }
    const ALDCaptureMarker* Flagpole=CaptureMarker.Get();
    Marker->Sync(PublicMatch,Flagpole?Flagpole->GetCenter():FVector::ZeroVector);
}

void ALDGameState::SyncHotspotSmoke()
{
    UWorld* World=GetWorld();
    const FLDCampActivationView& Rotation=PublicMatch.CampActivation;
    const bool bWatch=World&&ShowsWorldEvents()&&Rotation.bPlanned&&!Rotation.Hotspots.IsEmpty()&&!PublicMatch.Showdown.bStarted;
    if (World)
    {
        FTimerManager& Timers=World->GetTimerManager();
        if (bWatch&&!Timers.IsTimerActive(HotspotSmokeTimer)) { Timers.SetTimer(HotspotSmokeTimer,this,&ALDGameState::SyncHotspotSmoke,.25f,true); }
        else if (!bWatch&&Timers.IsTimerActive(HotspotSmokeTimer)) { Timers.ClearTimer(HotspotSmokeTimer); }
    }
    int64 NowMs=PublicMatch.ServerNowMs;
    if (const ALDPlayerController* PC=World?Cast<ALDPlayerController>(World->GetFirstPlayerController()):nullptr) { PC->ReadDemoAuthorityTimeMs(NowMs); }
    // 3E: the ground band stays for the open hot zone; only the smoke column is the pre-opening warning.
    const bool bShow=bWatch&&LDCapture::HotspotRingLive(PublicMatch,NowMs);
    const bool bColumn=bShow&&LDCapture::HotspotSmokeLive(PublicMatch,NowMs);
    ALDHotspotSmokeMarker* Smoke=HotspotSmoke.Get();
    if (!bShow)
    {
        if (Smoke) { Smoke->Destroy(); HotspotSmoke.Reset(); }
        return;
    }
    if (!Smoke)
    {
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags|=RF_Transient;
        Smoke=World->SpawnActor<ALDHotspotSmokeMarker>(Spawn);
        if (!Smoke) { return; }
        HotspotSmoke=Smoke;
    }
    // Each hotspot centre stands on the ground it was planned on; the ring takes the segment's hot zone radius.
    Smoke->Show(Rotation.Hotspots,double(Rotation.HotRadiusCm),bColumn);
}

void ALDGameState::SyncArenaFence()
{
    const FLDObjectiveView* Arena = LDFieldPacing::FindArena(PublicMatch.Objectives);
    ALDArenaFenceMarker* Fence = ArenaFence.Get();
    if (!Arena || Arena->RadiusCm <= 0
        || (PublicMatch.Phase != ELDMatchPhase::Development && PublicMatch.Phase != ELDMatchPhase::CaptureOpen)
        || !ShowsWorldEvents())
    {
        if (Fence) { Fence->Destroy(); ArenaFence.Reset(); }
        return;
    }
    const FLDObjectiveView& View = *Arena;
    if (!Fence)
    {
        if (ArenaFenceFailedGeneration == PublicMatch.Generation) { return; }
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags |= RF_Transient;
        Fence = GetWorld()->SpawnActor<ALDArenaFenceMarker>(Spawn);
        ArenaFence = Fence;
    }
    FString Error;
    if (!Fence || !Fence->Show(View, Error))
    {
        if (Fence) { Fence->Destroy(); ArenaFence.Reset(); }
        ArenaFenceFailedGeneration = PublicMatch.Generation;
        UE_LOG(LogLDMatch, Error, TEXT("LD_ARENA_FENCE_UNAVAILABLE generation=%u %s"), PublicMatch.Generation, *Error);
    }
}

void ALDGameState::ShowViewerZoneContests(uint8 Mask, const FLinearColor& Ink) const
{
    if (ALDCaptureMarker* Marker = CaptureMarker.Get()) { Marker->ShowViewerTint((Mask & 1u) != 0 ? &Ink : nullptr); }
}

bool ALDGameState::ShowsWorldEvents() const
{
    const UWorld* World=GetWorld();
    const bool bActive=PublicMatch.Phase==ELDMatchPhase::Rest||PublicMatch.Phase==ELDMatchPhase::Development||PublicMatch.Phase==ELDMatchPhase::CaptureOpen
        ||PublicMatch.Phase==ELDMatchPhase::Results;
    return bActive&&World&&!World->bIsTearingDown&&GetNetMode()!=NM_DedicatedServer
        &&LDDemoEntry::IsWorldMap(World)&&!ALDVFXTestGameMode::IsTestWorld(World);
}

void ALDGameState::SyncAirdropMarker()
{
    SyncDropMarker(PublicMatch.Airdrop,AirdropMarker,AirdropMarkerFailedGeneration);
    // 3A: the 外卖雨 daily's extra hotspot drop gets its own bag and ring, beside the field airdrop.
    SyncDropMarker(PublicMatch.Daily.RainDrop,RainAirdropMarker,RainAirdropMarkerFailedGeneration);
}

void ALDGameState::SyncDropMarker(const FLDAirdropView& Drop,TWeakObjectPtr<ALDAirdropMarker>& Slot,uint32& FailedGeneration)
{
    UWorld* World=GetWorld();
    const bool bShow=Drop.Phase!=ELDAirdropPhase::None&&ShowsWorldEvents();
    ALDAirdropMarker* Marker=Slot.Get();
    if (Marker&&(!bShow||Marker->GetGeneration()!=PublicMatch.Generation||Marker->GetSerial()!=Drop.Serial))
    {
        Marker->Destroy();
        Slot.Reset();
        Marker=nullptr;
    }
    if (!bShow) { return; }
    if (Marker)
    {
        Marker->ShowPhase(Drop.Phase);
        return;
    }
    if (FailedGeneration==PublicMatch.Generation) { return; }
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    double Radius=0;
    if (LDDemoEntry::LoadRuntimeContent(Content,Error)&&Content)
    {
        const FLDDemoRational& Approved=Content->Get().Parameters.AirdropPickupRadiusCm;
        Radius=Approved.Denominator>0?double(Approved.Numerator)/double(Approved.Denominator):0.;
    }
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags|=RF_Transient;
    Marker=Content?World->SpawnActor<ALDAirdropMarker>(Spawn):nullptr;
    if (!Marker||!Marker->Build(Drop,Radius,PublicMatch.Generation,Error))
    {
        if (Marker) { Marker->Destroy(); }
        if (Error.IsEmpty()) { Error=TEXT("The airdrop marker actor could not be spawned."); }
        FailedGeneration=PublicMatch.Generation;
        UE_LOG(LogLDMatch,Error,TEXT("LD_AIRDROP_MARKER_UNAVAILABLE generation=%u %s"),PublicMatch.Generation,*Error);
        return;
    }
    Slot=Marker;
}

void ALDGameState::SyncEscortMarker()
{
    UWorld* World=GetWorld();
    const FLDObjectiveView* Escort=LDFieldPacing::FindKind(PublicMatch.Objectives,ELDObjectiveKind::Escort);
    // 3D: the announced escort already shows where its box will appear (OriginCm).
    const bool bAnnounced=Escort&&Escort->Phase==ELDObjectivePhase::Announced;
    const bool bShow=Escort&&(Escort->Phase==ELDObjectivePhase::Open||bAnnounced)&&ShowsWorldEvents()&&World;
    const FVector BoxAt=Escort?(bAnnounced?Escort->OriginCm:Escort->BoxCm):FVector::ZeroVector;
    const uint64 Serial=Escort?uint64(Escort->Serial):0;
    ALDAirdropMarker* Marker=EscortMarker.Get();
    if (Marker&&(!bShow||Marker->GetGeneration()!=PublicMatch.Generation||Marker->GetSerial()!=Serial))
    {
        Marker->Destroy();
        EscortMarker.Reset();
        Marker=nullptr;
    }
    if (!bShow) { return; }
    if (Marker)
    {
        Marker->MoveTo(BoxAt);
        Marker->ShowEscortCrate(ALDAirdropMarker::EscortCrateShown(*Escort));
        Marker->ShowEscortAnnounced(bAnnounced);
        return;
    }
    if (EscortMarkerFailedGeneration==PublicMatch.Generation) { return; }
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    double Radius=0;
    if (LDDemoEntry::LoadRuntimeContent(Content,Error)&&Content)
    {
        const FLDDemoRational& Approved=Content->Get().Parameters.TurfPickupRadiusCm;
        Radius=Approved.Denominator>0?double(Approved.Numerator)/double(Approved.Denominator):0.;
    }
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags|=RF_Transient;
    Marker=Content?World->SpawnActor<ALDAirdropMarker>(Spawn):nullptr;
    if (!Marker||!Marker->BuildEscort(BoxAt,Radius,PublicMatch.Generation,Serial,Error))
    {
        if (Marker) { Marker->Destroy(); }
        if (Error.IsEmpty()) { Error=TEXT("The escort box marker actor could not be spawned."); }
        EscortMarkerFailedGeneration=PublicMatch.Generation;
        UE_LOG(LogLDMatch,Error,TEXT("LD_ESCORT_MARKER_UNAVAILABLE generation=%u %s"),PublicMatch.Generation,*Error);
        return;
    }
    Marker->ShowEscortCrate(ALDAirdropMarker::EscortCrateShown(*Escort));
    Marker->ShowEscortAnnounced(bAnnounced);
    EscortMarker=Marker;
}

void ALDGameState::SyncCaptureMarker()
{
    UWorld* World=GetWorld();
    // 淫人王 has no capture point: its rings stand where the registered anchor lies.
    const bool bShow=ShowsWorldEvents()&&LDRuleset::OfWorld(World)!=ELDRuleset::Brawl;
    ALDCaptureMarker* Marker=CaptureMarker.Get();
    // A new match generation, a return to the Lobby or a stopped room never keeps the previous ring.
    if (Marker&&(!bShow||Marker->GetGeneration()!=PublicMatch.Generation))
    {
        Marker->Destroy();
        Marker=nullptr;
        CaptureMarker.Reset();
    }
    if (!bShow) { return; }
    if (!Marker)
    {
        if (CaptureMarkerFailedGeneration==PublicMatch.Generation) { return; }
        FString Error;
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        const auto* Registry=World->GetSubsystem<ULDMapRegistry>();
        const FLDMapBinding* Capture=nullptr;
        double RadiusCm=0;
        if (!Registry||!Registry->Enabled()) { Error=TEXT("The Demo world registry is not loaded."); }
        else if (LDDemoEntry::LoadRuntimeContent(Content,Error)&&Content)
        {
            const FLDDemoRational& Radius=Content->Get().Parameters.CaptureRadiusCm;
            RadiusCm=Radius.Denominator>0?double(Radius.Numerator)/double(Radius.Denominator):0.;
            Capture=Registry->Resolve(FName(*Content->Get().World.CaptureId),Registry->Generation);
            if (!Capture) { Error=TEXT("The registered world has no capture anchor."); }
        }
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags|=RF_Transient;
        Marker=Capture?World->SpawnActor<ALDCaptureMarker>(Spawn):nullptr;
        if (Capture&&!Marker) { Error=TEXT("The flagpole boundary actor could not be spawned."); }
        if (!Marker||!Marker->Build(Capture->Position,RadiusCm,PublicMatch.Generation,Error))
        {
            if (Marker) { Marker->Destroy(); }
            CaptureMarkerFailedGeneration=PublicMatch.Generation;
            UE_LOG(LogLDMatch,Error,TEXT("LD_CAPTURE_MARKER_UNAVAILABLE generation=%u %s"),PublicMatch.Generation,*Error);
            return;
        }
        CaptureMarker=Marker;
    }
    // The final's only turf is this flagpole ring.
    Marker->ShowState(PublicMatch.CircleState);
}

void ALDGameState::OnRep_MatchResult()
{
    FString Error;
    const auto Result=LDCapture::AcceptResultView(MatchResult,LatestMatchResult,Error,ALDVFXTestGameMode::IsTestWorld(GetWorld()));
    if (Result==ELDLobbyProjectionResult::Accepted) { return; }
    MatchResult=LatestMatchResult;
    if (Result==ELDLobbyProjectionResult::Malformed)
    { UE_LOG(LogLDMatch,Warning,TEXT("LD_MATCH_RESULT_REJECTED %s"),*Error); }
}

void ALDGameState::OnRep_KillFeed()
{
    FString Error;
    const auto Result=LDCapture::AcceptKillFeed(KillFeed,LatestKillFeed,Error,ALDVFXTestGameMode::IsTestWorld(GetWorld()));
    if (Result==ELDLobbyProjectionResult::Accepted) { return; }
    KillFeed=LatestKillFeed;
    if (Result==ELDLobbyProjectionResult::Malformed)
    { UE_LOG(LogLDMatch,Warning,TEXT("LD_KILL_FEED_REJECTED %s"),*Error); }
}

void ALDGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDGameState,DemoLobby);
    DOREPLIFETIME(ALDGameState,DemoClock);
    DOREPLIFETIME(ALDGameState,PublicMatch);
    DOREPLIFETIME(ALDGameState,MatchResult);
    DOREPLIFETIME(ALDGameState,KillFeed);
}
