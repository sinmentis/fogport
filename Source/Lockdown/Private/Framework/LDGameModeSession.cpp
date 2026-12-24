#include "Framework/LDBrawlRoster.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Core/LDLog.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDevGrowthFixture.h"
#include "Development/LDDemoContentCatalog.h"
#include "Evaluation/LDEvaluationSeeds.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDControlSettings.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameSession.h"
#include "Engine/NetDriver.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Navigation/LDNavigationComponent.h"
#include "Character/LDCharacter.h"
#include "Vision/LDVisionDirector.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
    FString RejectionText(ELDSessionReject Reason)
    {
        switch (Reason)
        {
        case ELDSessionReject::NotOwner: return TEXT("这个连接不是房间成员。");
        case ELDSessionReject::NotHost: return TEXT("只有房主可以调整 AI 对手、开始本局或带全员回房间。");
        case ELDSessionReject::WrongPhase: return TEXT("当前阶段不能执行这个房间命令。");
        case ELDSessionReject::RoomFull: return FString::Printf(TEXT("房间的 %d 个参赛名额已满。"), LDMatchLifecycle::MaxContenders);
        case ELDSessionReject::NotAllReady: return TEXT("所有在线真人（含房主）都准备后才能开始对局。");
        case ELDSessionReject::StaleRoster: return TEXT("房间名单已变化，请确认后重新准备。");
        case ELDSessionReject::StaleMatch: return TEXT("这个请求已不属于当前对局。");
        case ELDSessionReject::RequestConflict: return TEXT("这个请求编号已用于不同的内容。");
        case ELDSessionReject::RequestInFlight: return TEXT("请等待上一个房间命令完成。");
        case ELDSessionReject::ReceiptExpired: return TEXT("这个请求早于已保留的回执，不会再次执行。");
        case ELDSessionReject::MatchClosed: return TEXT("本局结果已锁定。");
        case ELDSessionReject::SpawnBlocked: return TEXT("开局出生位置无法放置，已回到房间。");
        case ELDSessionReject::MissingDemoDefinition: return TEXT("当前版本无法开始对局，已回到房间。");
        case ELDSessionReject::AuthorityFault: return TEXT("房间因权威错误已停止，请离开房间并返回主菜单。");
        case ELDSessionReject::None: return TEXT("");
        default: return TEXT("无效的房间命令。");
        }
    }
}

bool ALDGameMode::IsGameplayWriteOpen(const FLDMatchContext& Context) const
{
    return IsDemoRoom() && Context.IsValid() && Context == MatchContext
        && (MatchPhase == ELDMatchPhase::Rest || MatchPhase == ELDMatchPhase::Development
            || MatchPhase == ELDMatchPhase::CaptureOpen);
}

bool ALDGameMode::AdvanceRoster(FString& Reason, bool bClearReady)
{
    if (RosterRevision == MAX_uint64 || LobbyPublicRevision == MAX_uint64)
    {
        MatchPhase = ELDMatchPhase::Faulted;
        Reason = TEXT("房间版本号已用尽，请返回主菜单后重新创建房间。");
        UE_LOG(LogLDMatch, Error, TEXT("LD_ROOM_REVISION_EXHAUSTED"));
        return false;
    }
    const uint64 PreviousRevision = RosterRevision;
    ++RosterRevision;
    for (auto& Pair : Contenders)
    {
        if (bClearReady)
        {
            Pair.Value.State.bReady = false;
            Pair.Value.ReadyRosterRevision = 0;
        }
        else if (Pair.Value.State.bReady && Pair.Value.ReadyRosterRevision == PreviousRevision)
        {
            Pair.Value.ReadyRosterRevision = RosterRevision;
        }
    }
    return true;
}

bool ALDGameMode::AdmitRoomMember(ALDPlayerController* Controller, FString& Reason, bool bFromRoomTravel)
{
    Reason.Reset();
    if (!Controller || !IsDemoRoom() || !MatchContext.IsValid())
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomNotReady, TEXT("房间还没完成进入检查，请稍后再加入。"));
        return false;
    }
    // P4-B 候补席: a started match takes a late friend onto the bench (bodiless, following one public focus) instead of
    // turning it away; the next return to the room seats it.
    if (MatchPhase != ELDMatchPhase::Lobby) { return AdmitBenchMember(Controller, Reason); }
    if (Contenders.Contains(Controller)) { return true; }
    if (bRoomTravelPending || (IsPracticeRoomSelected() && Contenders.Num() >= LDMatchLifecycle::VFXMaxPlayers))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomFull, TEXT("测试房已满或正在切换地图。"));
        return false;
    }
    if (IsVFXTestMode() ? Contenders.Num() >= LDMatchLifecycle::VFXMaxPlayers
        : Contenders.Num() + LobbyAISlots.Num() >= LDMatchLifecycle::MaxContenders)
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomFull,
            IsVFXTestMode() ? TEXT("测试关卡的三个真人位置已满。") : *RejectionText(ELDSessionReject::RoomFull));
        return false;
    }
    if (!bFromRoomTravel && IsBrawlRoomSelected() && SeatedHumans() >= LDBrawlRoom::MaxHumans)
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomFull,
            *FString::Printf(TEXT("淫人王一局 %d 人，真人已满。"), LDBrawlRoom::MaxHumans));
        return false;
    }
    if (!bFromRoomTravel && !LobbyHost.IsValid() && !Controller->IsLocalController())
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomNotReady, TEXT("房主还没进入房间，请稍后再加入。"));
        return false;
    }
    // InitNewPlayer applied the validated ?LDName= or the explicit default; a fixture without a name takes the
    // default, and any other PlayerState name (an online subsystem nickname) is refused rather than shown.
    FString Name = Controller->PlayerState ? Controller->PlayerState->GetPlayerName() : FString();
    if (Name.IsEmpty()) { Name = LDMatchLifecycle::DefaultContenderName; }
    else if (FString NameError; !ULDControlSettings::ValidatePlayerName(Name, NameError))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::InvalidName,
            *(TEXT("名字不是在主菜单里选定的名字：") + NameError));
        return false;
    }
    if (!AdvanceRoster(Reason)) { return false; }
    if (!LobbyHost.IsValid() && Controller->IsLocalController()) { LobbyHost = Controller; }
    FLDContenderRecord Record;
#if WITH_DEV_AUTOMATION_TESTS
    // A fresh GUID unless the process runs a build evaluation (-LDBuildEvaluation), where identities replay.
    Record.Session = LDEvaluationSeeds::NextSessionId();
#else
    Record.Session = FGuid::NewGuid();
#endif
    Record.Name = Name;
    Record.State.Match = MatchContext.Generation;
    Record.State.Life = 0;
    Record.State.bActive = false;
    Record.State.bLobbyHost = LobbyHost == Controller;
    Record.State.Hp = Record.State.MaxHp = 0;
    if (Record.State.bLobbyHost) { RosterOrder.Insert(Record.Session, 0); }
    else { RosterOrder.Add(Record.Session); }
    Lives.Add(Record.Session);
    Contenders.Add(Controller, MoveTemp(Record));
    FLDContenderRecord& Added=Contenders.FindChecked(Controller);
    Added.ReconnectTicket=FGuid::NewGuid();
    Controller->ClientReconnectTicket(Added.ReconnectTicket);
    return true;
}

int32 ALDGameMode::SeatedHumans() const
{
    int32 Humans = 0;
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.Kind == ELDContenderKind::Human && !Pair.Value.bLeft) { ++Humans; }
    }
    return Humans;
}

bool ALDGameMode::CanAdmitBench(const TCHAR*& OutCode, FString& OutReason) const
{
    OutCode = LDDemoEntry::JoinRefusal::MatchAlreadyStarted;
    OutReason.Reset();
    if (IsDirectFieldMode() || IsPracticeRoomSelected() || bRoomTravelPending)
    {
        OutReason = IsBrawlMode() || IsBrawlRoomSelected() ? TEXT("大家正在打淫人王，请等这一局打完回到房间后再加入。")
            : TEXT("大家正在测试场里，请等房主回到房间后再加入。");
        return false;
    }
    const bool bAroundMatch = MatchPhase == ELDMatchPhase::Starting || MatchPhase == ELDMatchPhase::Rest
        || MatchPhase == ELDMatchPhase::Development || MatchPhase == ELDMatchPhase::CaptureOpen || MatchPhase == ELDMatchPhase::Results;
    if (!bAroundMatch)
    {
        OutReason = TEXT("房间正在切换对局，请稍后再加入。");
        return false;
    }
    if (!LobbyHost.IsValid())
    {
        OutCode = LDDemoEntry::JoinRefusal::RoomNotReady;
        OutReason = TEXT("房主已不在房间里。");
        return false;
    }
    if (!LDMatchLifecycle::BenchHasRoom(SeatedHumans(), Bench.Num()))
    {
        OutCode = LDDemoEntry::JoinRefusal::RoomFull;
        OutReason = FString::Printf(TEXT("房间的 %d 个位置已满（含候补席）。"), LDMatchLifecycle::MaxContenders);
        return false;
    }
    return true;
}

bool ALDGameMode::AdmitBenchMember(ALDPlayerController* Controller, FString& Reason)
{
    Reason.Reset();
    if (!Controller) { return false; }
    if (Bench.Contains(Controller)) { return true; }
    // A contender of this match (a parked seat being resumed) is never a bench spectator.
    if (Contenders.Contains(Controller))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::MatchAlreadyStarted, TEXT("这个连接已经是本局参赛者。"));
        return false;
    }
    const TCHAR* Code = nullptr;
    FString Why;
    if (!CanAdmitBench(Code, Why))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(Code, *Why);
        return false;
    }
    FString Name = Controller->PlayerState ? Controller->PlayerState->GetPlayerName() : FString();
    if (Name.IsEmpty()) { Name = LDMatchLifecycle::DefaultContenderName; }
    else if (FString NameError; !ULDControlSettings::ValidatePlayerName(Name, NameError))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::InvalidName,
            *(TEXT("名字不是在主菜单里选定的名字：") + NameError));
        return false;
    }
    FLDBenchRecord& Added = Bench.Add(Controller);
    Added.Name = Name;
    Added.Order = ++NextBenchOrder;
    Controller->bBenchSpectator = true;
    Controller->BenchFocus.Invalidate();
    // The bench reads this match's public clock and results like a seat would; it never has a life or a build.
    Controller->OwnerState = FLDOwnerState();
    Controller->OwnerState.Match = MatchContext.Generation;
    Controller->OwnerState.Revision = 1;
    Controller->ForceNetUpdate();
    UE_LOG(LogLDMatch, Display, TEXT("LD_DEMO_BENCH_ADMITTED name=%s generation=%u phase=%s bench=%d seated=%d"), *LDLog::Quote(Name),
        MatchContext.Generation, *LDLog::EnumName(MatchPhase), Bench.Num(), SeatedHumans());
    return true;
}

bool ALDGameMode::IsBenchViewer(const ALDPlayerController* Controller) const
{
    return Controller && Bench.Contains(TWeakObjectPtr<ALDPlayerController>(const_cast<ALDPlayerController*>(Controller)));
}

void ALDGameMode::ReadBenchViewers(TArray<ALDPlayerController*>& Out) const
{
    Out.Reset();
    TArray<TPair<uint64, ALDPlayerController*>> Ordered;
    for (const auto& Pair : Bench)
    {
        if (ALDPlayerController* Viewer = Pair.Key.Get()) { Ordered.Emplace(Pair.Value.Order, Viewer); }
    }
    Ordered.Sort([](const TPair<uint64, ALDPlayerController*>& A, const TPair<uint64, ALDPlayerController*>& B) { return A.Key < B.Key; });
    for (const TPair<uint64, ALDPlayerController*>& Entry : Ordered) { Out.Add(Entry.Value); }
}

FGuid ALDGameMode::ReadBenchFocus() const
{
    if (!IsGameplayWriteOpen(MatchContext)) { return FGuid(); }
    const auto Alive = [this](const FGuid& Id)
    {
        const FLDLifeRecord* Life = Id.IsValid() ? Lives.Find(Id) : nullptr;
        return Life && Life->Kind == ELDVictimKind::Contender && Life->Phase == ELDLifePhase::Alive && IsMemberPresent(Id)
            && !IsContenderParked(Id);
    };
    // Only foci the room already sees: the carriers are public on the turf bar and the box marker, the leader on 上热搜.
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        if (Emblem.IsCarried() && Alive(Emblem.Carrier)) { return Emblem.Carrier; }
    }
    if (Escort.IsRunning())
    {
        for (const FLDEmblem& Box : Escort.Rush.GetEmblems())
        {
            if (Box.IsCarried() && Alive(Box.Carrier)) { return Box.Carrier; }
        }
    }
    if (Alive(LeaderNotice.Leader)) { return LeaderNotice.Leader; }
    const FLDContenderRecord* Host = LobbyHost.IsValid() ? Contenders.Find(LobbyHost) : nullptr;
    return Host ? Host->Session : FGuid();
}

void ALDGameMode::SeatBenchMembers()
{
    if (MatchPhase != ELDMatchPhase::Lobby || Bench.IsEmpty()) { return; }
    TArray<ALDPlayerController*> Waiting;
    ReadBenchViewers(Waiting);
    Bench.Reset();
    for (ALDPlayerController* Viewer : Waiting)
    {
        Viewer->bBenchSpectator = false;
        Viewer->BenchFocus.Invalidate();
        Viewer->ForceNetUpdate();
        // The late friend takes an AI opponent's place, so the room's line-up keeps its size.
        if (!LobbyAISlots.IsEmpty())
        {
            FString Detail;
            if (AdvanceRoster(Detail, false)) { PreviousLobbyAI.Remove(LobbyAISlots.Pop()); }
            else { UE_LOG(LogLDMatch, Warning, TEXT("LD_DEMO_BENCH_AI_KEPT %s"), *Detail); }
        }
        FString Reason;
        if (AdmitRoomMember(Viewer, Reason))
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_DEMO_BENCH_SEATED generation=%u ai=%d"), MatchContext.Generation, LobbyAISlots.Num());
            continue;
        }
        UE_LOG(LogLDMatch, Warning, TEXT("LD_DEMO_BENCH_SEAT_REJECTED %s"), *Reason);
        if (!GameSession || !GameSession->KickPlayer(Viewer, FText::FromString(Reason))) { Viewer->Destroy(); }
    }
}

bool ALDGameMode::IsContenderDisconnected(const FGuid& ContenderId) const
{
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.Session == ContenderId) { return Pair.Value.Kind == ELDContenderKind::Human && Pair.Value.bDisconnected && !Pair.Value.bLeft; }
    }
    return false;
}

bool ALDGameMode::IsContenderParked(const FGuid& ContenderId) const
{
    const int64* At = ParkAtMs.Find(ContenderId);
    const FLDLifeRecord* Life = At ? Lives.Find(ContenderId) : nullptr;
    return Life && Life->Kind == ELDVictimKind::Contender && Life->Phase == ELDLifePhase::Alive && AuthorityNowMs >= *At;
}

int64 ALDGameMode::DisconnectSettleMs() const
{
    return DemoContent ? FMath::Max<int64>(0, DemoContent->Get().Parameters.DisconnectSettleMs) : 0;
}

void ALDGameMode::BeginDisconnectPark(const FGuid& ContenderId)
{
    if (!IsGameplayWriteOpen(MatchContext)) { return; }
    // For the window the body stays a normal target (a pulled plug never escapes a losing fight); the carried emblem drops
    // at the next boundary (StepTurfRush) and the spray stops counting at once.
    int64 At = 0;
    FString Error;
    if (!LDMatchLifecycle::AddDurationMs(AuthorityNowMs, DisconnectSettleMs(), At, Error)) { At = MAX_int64; }
    ParkAtMs.Add(ContenderId, At);
    QueueCapturePresence(ContenderId, false);
    UE_LOG(LogLDMatch, Display, TEXT("LD_MEMBER_PARK_PENDING contender=%s at_ms=%lld park_at_ms=%lld"), *LDLog::Id(ContenderId), AuthorityNowMs, At);
}

void ALDGameMode::EndDisconnectPark(const FGuid& ContenderId)
{
    const bool bWasParked = IsContenderParked(ContenderId);
    if (!ParkAtMs.Remove(ContenderId)) { return; }
    // Resumed in place: Combat thaws the body at the next RespawnsAndWorld boundary with nothing accrued (no heal, no
    // momentum) while its cooldowns kept running; the spray counts the body where it physically stands again.
    if (const FLDCaptureTrack* Track = CaptureTracks.Find(ContenderId)) { QueueCapturePresence(ContenderId, Track->bInside); }
    UE_LOG(LogLDMatch, Display, TEXT("LD_MEMBER_PARK_ENDED contender=%s at_ms=%lld parked=%d"), *LDLog::Id(ContenderId), AuthorityNowMs,
        bWasParked ? 1 : 0);
}

int32 ALDGameMode::GetNumPlayers()
{
    int32 Count = Super::GetNumPlayers();
    // A retained body still occupies its contender slot, not another connection in the engine's login capacity.
    for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        const auto* Player = Cast<ALDPlayerController>(It->Get());
        if (Player && Player->bParkedForReconnect && Player->PlayerState && !MustSpectate(It->Get())) { --Count; }
    }
    return Count;
}

bool ALDGameMode::CanParkDisconnectedMember(ALDPlayerController& Controller) const
{
    const FLDContenderRecord* Record=Contenders.Find(&Controller);
    return IsDemoRoom()&&!GetWorld()->bIsTearingDown&&Record&&Record->Kind==ELDContenderKind::Human
        &&!Record->bLeft&&!Record->bDisconnected&&Record->ReconnectTicket.IsValid()
        &&!Controller.bExplicitRoomLeave&&LobbyHost!=&Controller
        &&(IsGameplayWriteOpen(MatchContext)||MatchPhase==ELDMatchPhase::Results);
}

void ALDGameMode::NotifySeatDeparture(ALDPlayerController& Departing, bool bDisconnected)
{
    const ALDGameState* Public = GetGameState<ALDGameState>();
    const FLDContenderRecord* Record = Contenders.Find(&Departing);
    if (!IsGameplayWriteOpen(MatchContext) || GetWorld()->bIsTearingDown || !Public || !Record
        || Record->Kind != ELDContenderKind::Human || LobbyHost == &Departing) { return; }

    // Use the last published seat plate, before an explicit leave removes its roster row.
    const auto& Roster = Public->DemoLobby.Members;
    const int32 Seat = Roster.IndexOfByPredicate([Record](const FLDLobbyMember& Member)
    { return Member.ContenderId == Record->Session; });
    if (Public->DemoLobby.Generation != MatchContext.Generation || Seat == INDEX_NONE) { return; }

    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Recipient = Pair.Key.Get();
        const FLDContenderRecord& Member = Pair.Value;
        if (Recipient && Member.Session != Record->Session && Member.Kind == ELDContenderKind::Human
            && !Member.bDisconnected && !Member.bLeft && !Recipient->bExplicitRoomLeave
            && (Recipient->IsLocalController() || Recipient->GetNetConnection()))
        {
            Recipient->ClientSeatDeparture(MatchContext.Generation, uint8(Seat), Roster[Seat].Name, bDisconnected);
        }
    }
}

void ALDGameMode::NotifySeatReturn(ALDPlayerController& Returning)
{
    const FLDContenderRecord* Record = Contenders.Find(&Returning);
    if (!IsGameplayWriteOpen(MatchContext) || GetWorld()->bIsTearingDown || !Record || Record->Kind != ELDContenderKind::Human) { return; }
    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Recipient = Pair.Key.Get();
        const FLDContenderRecord& Member = Pair.Value;
        if (Recipient && Member.Session != Record->Session && Member.Kind == ELDContenderKind::Human
            && !Member.bDisconnected && !Member.bLeft && !Recipient->bExplicitRoomLeave
            && (Recipient->IsLocalController() || Recipient->GetNetConnection()))
        {
            Recipient->ClientSeatReturn(MatchContext.Generation);
        }
    }
}

bool ALDGameMode::ParkDisconnectedMember(ALDPlayerController& Controller,FString& Error)
{
    if(!CanParkDisconnectedMember(Controller))
    {Error=TEXT("This connection has no retainable match participant.");return false;}
    FLDContenderRecord& Existing=Contenders.FindChecked(&Controller);
    const FGuid Id=Existing.Session;
    const FLDLifeRecord* Life=Lives.Find(Id);
    APawn* Pawn=Life?Life->Actor.Get():nullptr;
    auto* Parked=GetWorld()->SpawnActorDeferred<ALDPlayerController>(ALDPlayerController::StaticClass(),FTransform::Identity,
        nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Parked){Error=TEXT("Could not retain the disconnected participant's controller.");return false;}
    Parked->bParkedForReconnect=true;
    Parked->OwnerState=Existing.State;
    Controller.Navigation->TransferReconnectLedgerTo(*Parked->Navigation);
    if(Combat&&Life&&Life->Phase==ELDLifePhase::Alive)
    {
        FLDCombatCaller Caller;
        uint64 Through=0;
        if(!Combat->ResolveControllerCaller(Controller,Caller,Error)||!Combat->ReadDirectRequestCursor(Id,Through,Error))
        {Parked->Destroy();return false;}
        if(Through)
        {
            FLDCombatCancelRequest Cancel;
            Cancel.Generation=MatchContext.Generation;Cancel.Life=Life->Life;Cancel.ThroughDirectSequence=Through;
            const auto Receipt=Combat->CancelAction(Caller,Cancel);
            if(Receipt.Phase==ELDCombatPhase::Rejected)
            {Error=TEXT("Disconnected participant's outstanding combat requests could not be cancelled.");Parked->Destroy();return false;}
        }
    }
    FLDContenderRecord Saved=MoveTemp(Existing);
    Saved.bDisconnected=true;
    Controller.UnPossess();
    Contenders.Remove(&Controller);
    Contenders.Add(Parked,MoveTemp(Saved));
    UGameplayStatics::FinishSpawningActor(Parked,FTransform::Identity);
    if(Pawn){Parked->Possess(Pawn);}
    if(Vision){Vision->UnregisterObserver(Id);}
    BeginDisconnectPark(Id);
    SyncOwner(Parked);
    NotifySeatDeparture(*Parked, true);
    PublishLobby();
    UE_LOG(LogLDMatch,Display,TEXT("LD_MEMBER_DISCONNECTED contender=%s generation=%u life=%u"),*LDLog::Id(Id),MatchContext.Generation,Life?Life->Life:0);
    Error.Reset();return true;
}

bool ALDGameMode::ResumeRoomMember(ALDPlayerController& Controller,const FGuid& Ticket,FString& Error)
{
    const auto Reject=[this,&Controller,&Error](const TCHAR* Reason)
    {
        Error=Reason;
        if(FTimerHandle* Handle=PendingReconnects.Find(&Controller)){GetWorldTimerManager().ClearTimer(*Handle);}
        PendingReconnects.Remove(&Controller);
        UE_LOG(LogLDMatch,Warning,TEXT("LD_RECONNECT_REJECTED %s"),*Error);
        if(!GameSession||!GameSession->KickPlayer(&Controller,FText::FromString(Error))){Controller.Destroy();}
        return false;
    };
    if(!PendingReconnects.Contains(&Controller)||!Ticket.IsValid())
    {return Reject(TEXT("无法恢复：连接没有有效的本局恢复凭据。"));}
    ALDPlayerController* Previous=nullptr;
    for(auto& Pair:Contenders)
    {
        if(Pair.Value.bDisconnected&&!Pair.Value.bLeft&&Pair.Value.ReconnectTicket==Ticket)
        {Previous=Pair.Key.Get();break;}
    }
    if(!Previous||!Previous->bParkedForReconnect||!IsMemberPresent(Contenders.FindChecked(Previous).Session))
    {return Reject(TEXT("无法恢复：本局角色已离开，或恢复凭据已失效。"));}
    if(!IsGameplayWriteOpen(MatchContext)&&MatchPhase!=ELDMatchPhase::Results)
    {return Reject(TEXT("无法恢复：房间已结束当前对局。"));}
    FLDContenderRecord& Before=Contenders.FindChecked(Previous);
    const FGuid Id=Before.Session;
    uint64 BuildNext=0,BuildPending=0,DevNext=0,DevPending=0,DirectThrough=0;
    if(!Development||!Growth||!Combat||!Development->ReadBuildRequestCursor(Id,BuildNext,BuildPending,Error)
        ||!Growth->ReadDevRequestCursor(Id,DevNext,DevPending,Error)||!Combat->ReadDirectRequestCursor(Id,DirectThrough,Error))
    {
        const FString Failure=Error.IsEmpty()?TEXT("Reconnect has no current authority domains."):Error;
        FaultAuthority(Failure);return Reject(TEXT("无法恢复：权威请求流不可用。"));
    }
    const uint64 SessionThrough=Before.SessionRequests.ProcessedThrough();
    if(SessionThrough==MAX_uint64){return Reject(TEXT("无法恢复：房间命令编号已用尽。"));}
    Previous->Navigation->TransferReconnectLedgerTo(*Controller.Navigation);
    const FLDMoveIdentity Move=Controller.Navigation->ReconnectOrderWatermark();
    APawn* Pawn=Previous->GetPawn();
    Previous->UnPossess();
    FLDContenderRecord Saved=MoveTemp(Before);
    Saved.bDisconnected=false;Saved.ReconnectTicket=FGuid::NewGuid();
    Contenders.Remove(Previous);
    Contenders.Add(&Controller,MoveTemp(Saved));
    ChangeName(&Controller,Contenders.FindChecked(&Controller).Name,false);
    if(Pawn){Controller.Possess(Pawn);}
    if(FTimerHandle* Handle=PendingReconnects.Find(&Controller)){GetWorldTimerManager().ClearTimer(*Handle);}
    PendingReconnects.Remove(&Controller);
    EndDisconnectPark(Id);
    if(Vision&&!Vision->RegisterObserver(Id,&Controller,Error))
    {FaultAuthority(Error);Previous->Destroy();return Reject(TEXT("无法恢复：本局观察通道未能重建。"));}
    Controller.ClientRestoreRequestCursors(MatchContext.Generation,BuildNext,BuildPending,DevNext,DevPending,
        DirectThrough,SessionThrough,Move.Order,Move.Epoch);
    Controller.ClientReconnectTicket(Contenders.FindChecked(&Controller).ReconnectTicket);
    SyncOwner(&Controller);
    Previous->Destroy();
    PublishLobby();
    NotifySeatReturn(Controller);
    if(MatchPhase==ELDMatchPhase::Results){PublishBuildBlueprints();PublishDamageSummaries();}
    UE_LOG(LogLDMatch,Display,TEXT("LD_MEMBER_RECONNECTED contender=%s generation=%u life=%u build_next=%llu direct_through=%llu"),
        *LDLog::Id(Id),MatchContext.Generation,Contenders.FindChecked(&Controller).State.Life,BuildNext,DirectThrough);
    Error.Reset();return true;
}

void ALDGameMode::LeaveRoomMember(ALDPlayerController& Controller)
{
    const FLDContenderRecord* Record=Contenders.Find(&Controller);
    // A bench spectator holds no seat: leaving only returns it to the frontend (Logout drops its bench place).
    if(!Record&&IsBenchViewer(&Controller))
    {
        Controller.bExplicitRoomLeave=true;
        Controller.ClientDemoRoomClosed(MatchContext.Generation,FString());
        return;
    }
    if(!Record||Record->Kind!=ELDContenderKind::Human)
    {Controller.ClientWasKicked(FText::FromString(TEXT("这个连接不是房间成员。")));return;}
    Controller.bExplicitRoomLeave=true;
    if(LobbyHost==&Controller){CloseRoomForHostDeparture(&Controller);}
    // Voluntary leaver returns cleanly to Frontend with an empty failure message; other members in CloseRoomForHostDeparture
    // already received the explicit Host-left reason above.
    Controller.ClientDemoRoomClosed(MatchContext.Generation,FString());
}

bool ALDGameMode::BeginPracticeTravel(bool bEntering, FString& Detail)
{
    UWorld* World = GetWorld();
    const FString Target = bEntering
        ? FString::Printf(TEXT("%s?LDVFXPlayers=%d"), LDDemoEntry::VFXTestMap, Contenders.Num())
        : FString(LDDemoEntry::WorldMap);
    bUseSeamlessTravel = true;
    bRoomTravelPending = true;
    if (!World->ServerTravel(Target, true))
    {
        bRoomTravelPending = false;
        bUseSeamlessTravel = false;
        Detail = TEXT("无法切换地图，请重试。");
        return false;
    }
    Detail = bEntering ? TEXT("正在进入测试场。") : TEXT("正在全员返回房间。");
    return true;
}

bool ALDGameMode::BeginRoomTravel(ELDRuleset Target, FString& Detail)
{
    UWorld* World = GetWorld();
    // Entering the brawl arena from the room, or going back to the room (Classic) with the ruleset the room played kept.
    const FString Destination = Target == ELDRuleset::Brawl
        ? FString::Printf(TEXT("%s?LDBrawlHumans=%d?LDRoomAI=%d"), LDDemoEntry::BrawlMap, Contenders.Num(), LobbyAISlots.Num())
        : FString::Printf(TEXT("%s?LDRoomRuleset=%u?LDRoomAI=%d"), LDDemoEntry::WorldMap, uint32(GetRuleset()), int32(RoomOpponents));
    bUseSeamlessTravel = true;
    bRoomTravelPending = true;
    if (!World->ServerTravel(Destination, true))
    {
        bRoomTravelPending = false;
        bUseSeamlessTravel = false;
        Detail = TEXT("无法切换地图，请重试。");
        return false;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_ROOM_TRAVEL to=%s humans=%d"), Target == ELDRuleset::Brawl ? TEXT("brawl") : TEXT("room"),
        Contenders.Num());
    Detail = Target == ELDRuleset::Brawl ? TEXT("正在进入淫人王擂台。") : TEXT("正在全员返回房间。");
    return true;
}

bool ALDGameMode::ReturnToRoom(FString& Error)
{
    return RetireMatch(false, Error);
}

bool ALDGameMode::CheckDemoStartInputs(FString& Reason) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDStart_CheckInputs);
    if (!LDDemoEntry::VerifyRuntimeFiles(Reason) || !LDDemoEntry::VerifyWorldPackages(Reason)) { return false; }
    Reason = StartGateBlocker();
    return Reason.IsEmpty();
}

FLDLobbyView ALDGameMode::ReadLobby() const
{
    FLDLobbyView View;
    View.Generation = MatchContext.Generation;
    View.Phase = MatchPhase;
    View.RosterRevision = RosterRevision;
    View.PublicRevision = LobbyPublicRevision;
    if (MatchPhase == ELDMatchPhase::Lobby) { View.PreviousResultId = PreviousLobbyResultId; }
    View.AICount = uint8(LobbyAISlots.Num());
    View.PracticeSelected = IsPracticeRoomSelected();
    View.Ruleset = RoomRuleset;
    bool AllReady = !Contenders.IsEmpty();
    for (const FGuid& Id : RosterOrder)
    {
        for (const auto& Pair : Contenders)
        {
            const FLDContenderRecord& Record = Pair.Value;
            // AI records exist only during a match; the AI slots below list them once.
            if (Record.Session != Id || Record.Kind != ELDContenderKind::Human || !IsMemberPresent(Id)) { continue; }
            FLDLobbyMember Member;
            Member.ContenderId = Id;
            Member.Name = Record.Name;
            Member.Kind = Record.Kind;
            Member.Host = Pair.Key == LobbyHost;
            // #337 §4: the Lobby Host is exempt from manually toggling Ready; only guests gate AllReady.
            Member.Ready = Member.Host || (Record.State.bReady && Record.ReadyRosterRevision == RosterRevision);
            if (!Member.Host) { AllReady &= Member.Ready; }
            View.Members.Add(MoveTemp(Member));
        }
    }
    const TArray<FString> AINames = OpponentAINames(LobbyAISlots);
    for (int32 Index = 0; Index < LobbyAISlots.Num(); ++Index)
    {
        FLDLobbyMember Member;
        Member.ContenderId = LobbyAISlots[Index];
        Member.Name = AINames[Index];
        Member.Kind = ELDContenderKind::OpponentAI;
        if (MatchPhase == ELDMatchPhase::Lobby)
        {
            if (const FGuid* Previous = PreviousLobbyAI.Find(Member.ContenderId)) { Member.PreviousAIContender = *Previous; }
        }
        View.Members.Add(MoveTemp(Member));
    }
    View.StartBlocker = !EntryFailure.IsEmpty() ? EntryFailure.Left(512) : StartGateBlocker();
    // A faulted room publishes the generic stop reason; the diagnostic stays in the authority log.
    if (MatchPhase == ELDMatchPhase::Faulted) { View.StartBlocker = RejectionText(ELDSessionReject::AuthorityFault); }
    else if (MatchPhase != ELDMatchPhase::Lobby) { View.StartBlocker = RejectionText(ELDSessionReject::WrongPhase); }
    else if (!AllReady) { View.StartBlocker = RejectionText(ELDSessionReject::NotAllReady); }
    else if (IsBrawlRoomSelected() && SeatedHumans() > LDBrawlRoom::MaxHumans)
    { View.StartBlocker = FString::Printf(TEXT("淫人王一局 %d 人，真人超过了。"), LDBrawlRoom::MaxHumans); }
    View.CanStart = View.StartBlocker.IsEmpty() && LobbyHost.IsValid();
    if (MatchPhase == ELDMatchPhase::Results)
    {
        View.WinnerMomentEndsAt = WinnerMomentEndsAt;
        for (const auto& Pair : Contenders)
        {
            const FLDContenderRecord& Record = Pair.Value;
            if (Record.Kind != ELDContenderKind::Human || Record.bDisconnected || !IsMemberPresent(Record.Session)) { continue; }
            ++View.RematchHumans;
            if (RematchVotes.Contains(Record.Session)) { View.RematchVotes.Add(Record.Session); }
            if (RematchExtenders.Contains(Record.Session)) { View.RematchExtended.Add(Record.Session); }
        }
        View.RematchVotes.Sort();
        View.RematchExtended.Sort();
        View.RematchReturnAt = RematchReturnAt;
    }
    if (MatchPhase != ELDMatchPhase::Lobby)
    {
        TArray<ALDPlayerController*> Waiting;
        ReadBenchViewers(Waiting);
        for (ALDPlayerController* Viewer : Waiting)
        {
            if (const FLDBenchRecord* Record = Bench.Find(Viewer)) { View.Bench.Add(Record->Name); }
        }
    }
    if (const auto* Practice = Cast<ALDVFXTestGameMode>(this))
    {
        View.DevTestSession = true;
        View.bVFXDummyInfiniteHealth = Practice->HasInfiniteDummyHealth();
    }
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    View.DevTestSession |= LDDevGrowthFixture::IsSwitchPresent() || IsRuntimeDevTestEnabled();
    View.DevContentReload = LDDemoEntry::IsDevContentReload();
#endif
    return View;
}

void ALDGameMode::PublishLobby()
{
    // The automatic return follows the votes this publication carries.
    RefreshRematchCountdown();
    if (LobbyPublicRevision == MAX_uint64)
    {
        MatchPhase = ELDMatchPhase::Faulted;
        UE_LOG(LogLDMatch, Error, TEXT("LD_LOBBY_PUBLIC_REVISION_EXHAUSTED"));
    }
    else { ++LobbyPublicRevision; }
    if (auto* Public = GetGameState<ALDGameState>())
    {
        Public->DemoLobby = ReadLobby();
        Public->OnRep_DemoLobby();
        Public->ForceNetUpdate();
    }
    for (const auto& Pair : Contenders)
    {
        if (auto* Controller = Pair.Key.Get()) { SyncOwner(Controller); }
    }
    // Every present human wants another round (a vote, or the last holdout leaving): the room goes back on the next tick,
    // outside the command or departure that completed it.
    if (MatchPhase == ELDMatchPhase::Results && RematchAgreed() && GetWorld())
    {
        GetWorldTimerManager().ClearTimer(RematchVoteTimer);
        RematchVoteTimer = GetWorldTimerManager().SetTimerForNextTick(
            FTimerDelegate::CreateUObject(this, &ALDGameMode::ReturnForRematch, ResultView.ResultId));
    }
}

void ALDGameMode::OpenRematch()
{
    ClearRematch();
    if (!DemoContent || !GetWorld())
    {
        // Without the match's content there is no approved moment: the page opens at once.
        UE_LOG(LogLDMatch, Warning, TEXT("LD_REMATCH_TIMING_UNAVAILABLE generation=%u"), MatchContext.Generation);
        return;
    }
    const FLDDemoContentParameters& Params = DemoContent->Get().Parameters;
    WinnerMomentEndsAt = GetWorld()->GetTimeSeconds() + double(Params.WinnerMomentMs) / 1000.;
    UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_OPEN generation=%u moment_ms=%lld"), MatchContext.Generation, Params.WinnerMomentMs);
}

void ALDGameMode::ClearRematch()
{
    if (GetWorld())
    {
        GetWorldTimerManager().ClearTimer(RematchVoteTimer);
        GetWorldTimerManager().ClearTimer(RematchCountdownTimer);
    }
    RematchVotes.Reset();
    RematchExtenders.Reset();
    RematchReturnAt = 0;
    WinnerMomentEndsAt = 0;
}

void ALDGameMode::CountRematch(int32& OutHumans, int32& OutVotes) const
{
    OutHumans = OutVotes = 0;
    for (const auto& Pair : Contenders)
    {
        const FLDContenderRecord& Record = Pair.Value;
        if (Record.Kind != ELDContenderKind::Human || Record.bDisconnected || !IsMemberPresent(Record.Session)) { continue; }
        ++OutHumans;
        OutVotes += RematchVotes.Contains(Record.Session) ? 1 : 0;
    }
}

bool ALDGameMode::RematchAgreed() const
{
    int32 Humans = 0, Votes = 0;
    CountRematch(Humans, Votes);
    return Humans > 0 && Votes == Humans;
}

void ALDGameMode::RefreshRematchCountdown()
{
    if (MatchPhase != ELDMatchPhase::Results || !GetWorld() || IsVFXTestMode()) { return; }
    int32 Humans = 0, Votes = 0;
    CountRematch(Humans, Votes);
    const int64 CountdownMs = DemoContent ? DemoContent->Get().Parameters.RematchCountdownMs : 0;
    if (!LDMatchLifecycle::RematchMajority(Votes, Humans) || CountdownMs <= 0)
    {
        // A withdrawn vote or a leaving voter ends the count; a later majority starts a new one (each 等我十秒 stays used).
        if (RematchReturnAt > 0)
        {
            GetWorldTimerManager().ClearTimer(RematchCountdownTimer);
            RematchReturnAt = 0;
            UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_COUNTDOWN_OFF generation=%u votes=%d humans=%d"), MatchContext.Generation, Votes, Humans);
        }
        return;
    }
    if (RematchReturnAt > 0) { return; }
    // The count runs on the results page itself, after the winner moment.
    RematchReturnAt = FMath::Max(GetWorld()->GetTimeSeconds(), WinnerMomentEndsAt) + double(CountdownMs) / 1000.;
    ScheduleRematchCountdown();
    UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_COUNTDOWN_ON generation=%u votes=%d humans=%d return_at=%.3f"), MatchContext.Generation, Votes,
        Humans, RematchReturnAt);
}

void ALDGameMode::ScheduleRematchCountdown()
{
    if (!GetWorld() || RematchReturnAt <= 0) { return; }
    const float Delay = float(FMath::Max(.001, RematchReturnAt - GetWorld()->GetTimeSeconds()));
    GetWorldTimerManager().SetTimer(RematchCountdownTimer,
        FTimerDelegate::CreateUObject(this, &ALDGameMode::ReturnForRematch, ResultView.ResultId), Delay, false);
}

bool ALDGameMode::RematchCountdownDue() const
{
    int32 Humans = 0, Votes = 0;
    CountRematch(Humans, Votes);
    // A timer may fire a hair before its float deadline: the millisecond tolerance only absorbs that rounding.
    return RematchReturnAt > 0 && GetWorld() && GetWorld()->GetTimeSeconds() + .001 >= RematchReturnAt
        && LDMatchLifecycle::RematchMajority(Votes, Humans);
}

void ALDGameMode::ReturnForRematch(FGuid Result)
{
    // An older result, a room already leaving, a closed room or a vote withdrawn since never acts.
    if (MatchPhase != ELDMatchPhase::Results || !Result.IsValid() || ResultView.ResultId != Result || bRoomTravelPending) { return; }
    const bool bAgreed = RematchAgreed();
    if (!bAgreed && !RematchCountdownDue()) { return; }
    FString Error;
    if (!ReturnToRoom(Error))
    {
        FaultAuthority(Error);
        return;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_RETURN generation=%u cause=%s"), MatchContext.Generation, bAgreed ? TEXT("votes") : TEXT("countdown"));
}

FLDSessionReceipt ALDGameMode::ProcessSessionCommand(ALDPlayerController* Controller, const FLDSessionRequest& Request)
{
    FLDSessionReceipt Receipt;
    Receipt.Key = Request.Key;
    Receipt.Phase = MatchPhase;
    Receipt.RosterRevision = RosterRevision;
    auto* Record = Contenders.Find(Controller);
    if (!Controller || !Record || Record->Kind != ELDContenderKind::Human || !IsMemberPresent(Record->Session))
    {
        Receipt.Reason = ELDSessionReject::NotOwner;
    }
    else if (!MatchContext.IsValid() || Request.Key.Generation != MatchContext.Generation)
    {
        Receipt.Reason = ELDSessionReject::StaleMatch;
    }
    else if (!Request.HasValidShape()) { Receipt.Reason = ELDSessionReject::InvalidRequest; }
    else
    {
        if (Record->SessionRequests.Begin(Request, Receipt) == ELDSessionWindowResult::ExistingResult)
        {
            if (Receipt.Detail.IsEmpty()) { Receipt.Detail = RejectionText(Receipt.Reason); }
            return Receipt;
        }
        bool Changed = false;
        bool PublishOutcome = false;
        const bool LobbyCommand = Request.Command == ELDSessionCommand::SetReady
            || Request.Command == ELDSessionCommand::SetAICount || Request.Command == ELDSessionCommand::StartMatch
            || Request.Command == ELDSessionCommand::SetPracticeMode || Request.Command == ELDSessionCommand::SetBrawlMode;
        if (bRoomTravelPending) { Receipt.Reason = ELDSessionReject::RequestInFlight; }
        else if (!IsDemoRoom()) { Receipt.Reason = ELDSessionReject::WrongPhase; }
        else if (Request.ExpectedRosterRevision != RosterRevision) { Receipt.Reason = ELDSessionReject::StaleRoster; }
        else if (LobbyPublicRevision == MAX_uint64)
        {
            MatchPhase = ELDMatchPhase::Faulted;
            Receipt.Reason = ELDSessionReject::AuthorityFault;
        }
        else if (Request.Command != ELDSessionCommand::SetReady && Request.Command != ELDSessionCommand::VoteRematch
            && Request.Command != ELDSessionCommand::ExtendRematch && LobbyHost != Controller) { Receipt.Reason = ELDSessionReject::NotHost; }
        else if (LobbyCommand && (MatchPhase != ELDMatchPhase::Lobby || IsDirectFieldMode())) { Receipt.Reason = ELDSessionReject::WrongPhase; }
        else if (Request.Command == ELDSessionCommand::SetReady)
        {
            Changed = Record->State.bReady != Request.Ready || Record->ReadyRosterRevision != RosterRevision;
            Record->State.bReady = Request.Ready;
            Record->ReadyRosterRevision = RosterRevision;
            Receipt.Outcome = ELDSessionOutcome::Committed;
            Receipt.Reason = ELDSessionReject::None;
        }
        else if (Request.Command == ELDSessionCommand::SetPracticeMode)
        {
            if (Request.Ready && Contenders.Num() > LDMatchLifecycle::VFXMaxPlayers)
            {
                Receipt.Reason = ELDSessionReject::RoomFull;
                Receipt.Detail = TEXT("特效测试最多容纳三名真人。");
            }
            else if ((Changed = IsPracticeRoomSelected() != Request.Ready) == false || AdvanceRoster(Receipt.Detail))
            {
                // One ruleset at a time: turning practice off goes back to the classic match.
                RoomRuleset = Request.Ready ? ELDRuleset::Practice : (IsPracticeRoomSelected() ? ELDRuleset::Classic : RoomRuleset);
                if (IsPracticeRoomSelected()) { LobbyAISlots.Reset(); PreviousLobbyAI.Reset(); }
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = IsPracticeRoomSelected() ? TEXT("已开启特效测试。") : TEXT("已关闭特效测试。");
            }
            else { Receipt.Reason = ELDSessionReject::AuthorityFault; }
        }
        else if (Request.Command == ELDSessionCommand::SetBrawlMode)
        {
            // 淫人王 plan v2: a room selects the brawl for its next start; the classic match stays the default.
            if (Request.Ready && Contenders.Num() > LDBrawlRoom::MaxHumans)
            {
                Receipt.Reason = ELDSessionReject::RoomFull;
                Receipt.Detail = FString::Printf(TEXT("淫人王一局 %d 人，真人超过了。"), LDBrawlRoom::MaxHumans);
            }
            else if ((Changed = IsBrawlRoomSelected() != Request.Ready) == false || AdvanceRoster(Receipt.Detail))
            {
                RoomRuleset = Request.Ready ? ELDRuleset::Brawl : (IsBrawlRoomSelected() ? ELDRuleset::Classic : RoomRuleset);
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = IsBrawlRoomSelected() ? TEXT("已选择淫人王。") : TEXT("已回到普通对局。");
            }
            else { Receipt.Reason = ELDSessionReject::AuthorityFault; }
        }
        else if (Request.Command == ELDSessionCommand::SetAICount && IsPracticeRoomSelected())
        {
            Receipt.Reason = ELDSessionReject::WrongPhase;
            Receipt.Detail = TEXT("特效测试仅限真人和六个训练假人。");
        }
        else if (Request.Command == ELDSessionCommand::SetAICount)
        {
            if (Contenders.Num() + Request.AICount > LDMatchLifecycle::MaxContenders)
            {
                Receipt.Reason = ELDSessionReject::RoomFull;
            }
            else if ((Changed = Request.AICount != LobbyAISlots.Num()) == false || AdvanceRoster(Receipt.Detail, false))
            {
                while (LobbyAISlots.Num() > Request.AICount) { PreviousLobbyAI.Remove(LobbyAISlots.Pop()); }
                while (LobbyAISlots.Num() < Request.AICount) { LobbyAISlots.Add(FGuid::NewGuid()); }
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = Changed ? TEXT("AI 对手数量已更新。") : TEXT("AI 对手数量未变化。");
            }
            else { Receipt.Reason = ELDSessionReject::AuthorityFault; }
        }
        else if (Request.Command == ELDSessionCommand::StartMatch)
        {
            bool AllReady = !Contenders.IsEmpty()
                && Contenders.Num() + LobbyAISlots.Num() <= LDMatchLifecycle::MaxContenders;
            for (const auto& Pair : Contenders)
            {
                if (Pair.Key != LobbyHost)
                {
                    AllReady &= Pair.Value.State.bReady && Pair.Value.ReadyRosterRevision == RosterRevision;
                }
            }
            if (!AllReady) { Receipt.Reason = ELDSessionReject::NotAllReady; }
            else if (!CheckDemoStartInputs(Receipt.Detail)) { Receipt.Reason = ELDSessionReject::MissingDemoDefinition; }
            else if (IsBrawlRoomSelected() && SeatedHumans() > LDBrawlRoom::MaxHumans)
            {
                Receipt.Reason = ELDSessionReject::RoomFull;
                Receipt.Detail = FString::Printf(TEXT("淫人王一局 %d 人，真人超过了。"), LDBrawlRoom::MaxHumans);
            }
            else if (IsBrawlRoomSelected())
            {
                // The brawl seats LDBrawlRoom::Seats: the arena fills the seats the humans leave with roster opponents.
                if (BeginRoomTravel(ELDRuleset::Brawl, Receipt.Detail))
                { Receipt.Outcome = ELDSessionOutcome::Committed; Receipt.Reason = ELDSessionReject::None; }
                else { Receipt.Reason = ELDSessionReject::WrongPhase; }
            }
            else if (IsPracticeRoomSelected())
            {
                if (BeginPracticeTravel(true, Receipt.Detail))
                { Receipt.Outcome = ELDSessionOutcome::Committed; Receipt.Reason = ELDSessionReject::None; }
                else { Receipt.Reason = ELDSessionReject::WrongPhase; }
            }
            else if (StartDemoMatch(Receipt.Reason, Receipt.Detail))
            {
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
            }
        }
        else if (Request.Command == ELDSessionCommand::ReturnFromPractice
            || (Request.Command == ELDSessionCommand::EndMatch && IsVFXTestMode()))
        {
            if (IsVFXTestMode() && BeginPracticeTravel(false, Receipt.Detail))
            { Receipt.Outcome = ELDSessionOutcome::Committed; Receipt.Reason = ELDSessionReject::None; }
            else { Receipt.Reason = ELDSessionReject::WrongPhase; }
        }
        else if (Request.Command == ELDSessionCommand::EndMatch)
        {
            if (MatchPhase == ELDMatchPhase::Results) { Receipt.Reason = ELDSessionReject::MatchClosed; }
            else if (!IsGameplayWriteOpen(MatchContext)) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (bAuthorityStepOpen || ActiveWritePermit || PendingCapture.IsSet() || HasPendingRewardRetries())
            {
                // An owed reward settles at the next boundary (and a completed capture with it) before any end.
                Receipt.Reason = ELDSessionReject::RequestInFlight;
            }
            else if (!TryCloseMatch(ELDMatchEndReason::HostEnded, FGuid(), AuthorityNowMs, Receipt.Detail))
            {
                FaultAuthority(Receipt.Detail);
                Receipt.Reason = ELDSessionReject::AuthorityFault;
            }
            else
            {
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = TEXT("房主结束了本局，没有胜者。");
                PublishOutcome = true;
            }
        }
        else if (Request.Command == ELDSessionCommand::ReturnToLobby)
        {
            if (MatchPhase != ELDMatchPhase::Results) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (Request.ExpectedResult != ResultView.ResultId) { Receipt.Reason = ELDSessionReject::StaleMatch; }
            else if (!ReturnToRoom(Receipt.Detail))
            {
                FaultAuthority(Receipt.Detail);
                Receipt.Reason = ELDSessionReject::AuthorityFault;
            }
            else
            {
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = TEXT("已回到房间，可以准备新的一局。");
            }
        }
        else if (Request.Command == ELDSessionCommand::VoteRematch)
        {
            if (MatchPhase != ELDMatchPhase::Results || IsVFXTestMode()) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (Request.ExpectedResult != ResultView.ResultId) { Receipt.Reason = ELDSessionReject::StaleMatch; }
            else
            {
                Changed = Request.Ready != RematchVotes.Contains(Record->Session);
                if (Request.Ready) { RematchVotes.Add(Record->Session); }
                else { RematchVotes.Remove(Record->Session); }
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = Request.Ready ? TEXT("你想再来一局。") : TEXT("你撤回了再来一局。");
            }
        }
        else if (Request.Command == ELDSessionCommand::ExtendRematch)
        {
            // P4-B 等我十秒: only while the automatic return counts down, only from someone who has not voted, once per result.
            if (MatchPhase != ELDMatchPhase::Results || IsVFXTestMode()) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (Request.ExpectedResult != ResultView.ResultId) { Receipt.Reason = ELDSessionReject::StaleMatch; }
            else if (RematchReturnAt <= 0 || !GetWorld())
            {
                Receipt.Reason = ELDSessionReject::WrongPhase;
                Receipt.Detail = TEXT("还没开始自动回房倒数，不用等。");
            }
            else if (RematchVotes.Contains(Record->Session))
            {
                Receipt.Reason = ELDSessionReject::InvalidRequest;
                Receipt.Detail = TEXT("你已经想再来一局了，不用再等。");
            }
            else if (RematchExtenders.Contains(Record->Session))
            {
                Receipt.Reason = ELDSessionReject::InvalidRequest;
                Receipt.Detail = TEXT("每局只能请大家等你一次。");
            }
            else if (!DemoContent || DemoContent->Get().Parameters.RematchExtendMs <= 0)
            {
                Receipt.Reason = ELDSessionReject::MissingDemoDefinition;
                Receipt.Detail = TEXT("本局内容没有可用的等人时长。");
            }
            else
            {
                RematchExtenders.Add(Record->Session);
                RematchReturnAt += double(DemoContent->Get().Parameters.RematchExtendMs) / 1000.;
                ScheduleRematchCountdown();
                Changed = true;
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = TEXT("已请大家等你十秒。");
                UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_COUNTDOWN_EXTENDED generation=%u contender=%s return_at=%.3f"),
                    MatchContext.Generation, *LDLog::Id(Record->Session), RematchReturnAt);
            }
        }
        else { Receipt.Reason = ELDSessionReject::InvalidRequest; }
        Receipt.Phase = MatchPhase;
        Receipt.RosterRevision = RosterRevision;
        if (Receipt.Detail.IsEmpty()) { Receipt.Detail = RejectionText(Receipt.Reason); }
        // A start abort or a return to the Lobby replaces every request window with the new generation's.
        const bool WindowReplaced = MatchContext.Generation != Request.Key.Generation;
        // Starting may register AI contenders and grow the contender map: never reuse the old pointer.
        Record = Contenders.Find(Controller);
        if (!WindowReplaced && (!Record || !Record->SessionRequests.Complete(Receipt)))
        {
            MatchPhase = ELDMatchPhase::Faulted;
            UE_LOG(LogLDMatch, Error, TEXT("LD_SESSION_RECEIPT_COMMIT_FAILED"));
            Receipt.Outcome = ELDSessionOutcome::Rejected;
            Receipt.Reason = ELDSessionReject::AuthorityFault;
            Receipt.Detail = RejectionText(Receipt.Reason);
            Changed = true;
        }
        if (PublishOutcome) { PublishMatchOutcome(); }
        if (Changed) { PublishLobby(); }
        return Receipt;
    }
    Receipt.Detail = RejectionText(Receipt.Reason);
    return Receipt;
}

bool ALDGameMode::IsSoloPlay() const
{
    TArray<FLDContenderRecord> Records;
    for (const auto& Pair : Contenders) { Records.Add(Pair.Value); }
    return SoloPlay(MatchPhase, Records);
}

bool ALDGameMode::SoloPlay(ELDMatchPhase Phase, TConstArrayView<FLDContenderRecord> Records)
{
    if (Phase != ELDMatchPhase::Rest && Phase != ELDMatchPhase::Development && Phase != ELDMatchPhase::CaptureOpen) { return false; }
    // Opponent AI are contenders too: only the humans still in the room decide whether the menu may pause the match.
    int32 Humans = 0;
    for (const FLDContenderRecord& Record : Records) { if (Record.Kind == ELDContenderKind::Human && !Record.bLeft) { ++Humans; } }
    return Humans == 1;
}

TArray<FString> ALDGameMode::OpponentAINames(TConstArrayView<FGuid> Slots) const
{
    TArray<FString> Humans;
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.Kind == ELDContenderKind::Human) { Humans.AddUnique(Pair.Value.Name); }
    }
    // 淫人王 plan v2: the brawl's opponent seats run through the roster (LDBrawlRoster::EntryOfSeat).
    if (IsBrawlMode())
    {
        TArray<FString> Names;
        const TConstArrayView<FLDBrawlRosterEntry> Roster = LDBrawlRoster::Entries();
        for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
        {
            Names.Add(Slot < Roster.Num() ? FString(Roster[LDBrawlRoster::EntryOfSeat(Slot, Slots[0])].Name) : FString::Printf(TEXT("AI 对手 %d"), Slot + 1));
        }
        return Names;
    }
    return LDMatchLifecycle::ResolveOpponentAINames(Slots, Humans, IsVFXTestMode());
}
