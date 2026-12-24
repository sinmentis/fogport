#include "Framework/LDPlayerController.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDBrawlGameMode.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "Audio/LDAudioSubsystem.h"
#include "Core/LDLog.h"
#include "Framework/LDDemoEntry.h"
#include "Engine/World.h"
#include "Engine/NetConnection.h"
#include "Navigation/LDNavigationComponent.h"

void ALDPlayerController::SetDemoReady(bool Ready)
{
    SendDemoSessionCommand(ELDSessionCommand::SetReady, Ready);
}

void ALDPlayerController::SetDemoAICount(uint8 Count)
{
    SendDemoSessionCommand(ELDSessionCommand::SetAICount, false, Count);
}

void ALDPlayerController::SetPracticeMode(bool bEnabled)
{
    SendDemoSessionCommand(ELDSessionCommand::SetPracticeMode, bEnabled);
}

void ALDPlayerController::SetBrawlMode(bool bEnabled)
{
    SendDemoSessionCommand(ELDSessionCommand::SetBrawlMode, bEnabled);
}

void ALDPlayerController::SkipBrawlSettle()
{
    ServerSkipBrawlSettle();
}

void ALDPlayerController::ServerSkipBrawlSettle_Implementation()
{
    if (ALDBrawlGameMode* Brawl = GetWorld() ? GetWorld()->GetAuthGameMode<ALDBrawlGameMode>() : nullptr) { Brawl->SkipSettle(*this); }
}

void ALDPlayerController::CycleBrawlWatch(bool bNext)
{
    ServerCycleBrawlWatch(bNext);
}

void ALDPlayerController::ServerCycleBrawlWatch_Implementation(bool bNext)
{
    if (ALDBrawlGameMode* Brawl = GetWorld() ? GetWorld()->GetAuthGameMode<ALDBrawlGameMode>() : nullptr) { Brawl->CycleWatch(*this, bNext); }
}

void ALDPlayerController::ServerBrawlEffectsReady_Implementation()
{
    if (ALDBrawlGameMode* Brawl = GetWorld() ? GetWorld()->GetAuthGameMode<ALDBrawlGameMode>() : nullptr) { Brawl->NoteEffectsReady(*this); }
}

void ALDPlayerController::ReturnFromPractice()
{
    SendDemoSessionCommand(ELDSessionCommand::ReturnFromPractice);
}

void ALDPlayerController::StartDemoMatch()
{
    SendDemoSessionCommand(ELDSessionCommand::StartMatch);
}

void ALDPlayerController::EndDemoMatch()
{
    SendDemoSessionCommand(ELDSessionCommand::EndMatch);
}

void ALDPlayerController::ReturnDemoToLobby()
{
    const auto* Public = GetWorld()->GetGameState<ALDGameState>();
    if (!Public || !Public->MatchResult.ResultId.IsValid() || Public->MatchResult.Generation != Public->DemoLobby.Generation)
    {
        IntentFeedback = TEXT("没有已锁定的对局结果，无法带全员回房间。");
        ++IntentFeedbackSerial;
        return;
    }

    SendDemoSessionCommand(ELDSessionCommand::ReturnToLobby, false, 0, Public->MatchResult.ResultId);
}

void ALDPlayerController::VoteRematch(bool bVote)
{
    const auto* Public = GetWorld()->GetGameState<ALDGameState>();
    if (!Public || !Public->MatchResult.ResultId.IsValid() || Public->MatchResult.Generation != Public->DemoLobby.Generation
        || Public->DemoLobby.Phase != ELDMatchPhase::Results)
    {
        IntentFeedback = TEXT("这局还没锁定结果，现在投不了再来一局。");
        ++IntentFeedbackSerial;
        return;
    }
    SendDemoSessionCommand(ELDSessionCommand::VoteRematch, bVote, 0, Public->MatchResult.ResultId);
}

void ALDPlayerController::ExtendRematch()
{
    const auto* Public = GetWorld()->GetGameState<ALDGameState>();
    if (!Public || !Public->MatchResult.ResultId.IsValid() || Public->MatchResult.Generation != Public->DemoLobby.Generation
        || Public->DemoLobby.Phase != ELDMatchPhase::Results || Public->DemoLobby.RematchReturnAt <= 0.)
    {
        IntentFeedback = TEXT("现在没有自动回房倒数，不用等。");
        ++IntentFeedbackSerial;
        return;
    }
    SendDemoSessionCommand(ELDSessionCommand::ExtendRematch, false, 0, Public->MatchResult.ResultId);
}

const FLDResultView* ALDPlayerController::ActiveWinnerMoment() const
{
    const auto* Public = GetWorld() ? GetWorld()->GetGameState<ALDGameState>() : nullptr;
    if (!Public) { return nullptr; }
    const FLDResultView& Result = Public->MatchResult;
    const FLDLobbyView& Lobby = Public->DemoLobby;
    const FLDPublicMatchView& Match = Public->PublicMatch;
    if (Match.Phase != ELDMatchPhase::Results || !Match.Generation || Match.Generation != OwnerState.Match
        || !Result.ResultId.IsValid() || Result.ResultId != Match.ResultId || Result.Generation != Match.Generation
        || Lobby.Generation != Match.Generation || Lobby.Phase != ELDMatchPhase::Results || Lobby.WinnerMomentEndsAt <= 0.
        || WinnerMomentSkipped == Result.ResultId)
    { return nullptr; }
    return Public->GetServerWorldTimeSeconds() < Lobby.WinnerMomentEndsAt ? &Result : nullptr;
}

bool ALDPlayerController::SkipWinnerMoment()
{
    const FLDResultView* Moment = ActiveWinnerMoment();
    if (!Moment) { return false; }
    WinnerMomentSkipped = Moment->ResultId;
    return true;
}

void ALDPlayerController::LeaveDemoRoom()
{
    if(auto* Instance=GetGameInstance<ULDGameInstance>()){Instance->ClearReconnect();}
    ClearControls();
    ServerLeaveDemoRoom();
}

void ALDPlayerController::ServerLeaveDemoRoom_Implementation()
{
    if(auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>()){Mode->LeaveRoomMember(*this);}
}

void ALDPlayerController::ClientSeatDeparture_Implementation(uint32 Generation,uint8 Seat,const FString& Name,bool bDisconnected)
{
    if (!IsLocalController() || !Generation || Generation < OwnerState.Match || Seat >= LDMatchLifecycle::MaxContenders
        || !GetWorld() || GetWorld()->bIsTearingDown) { return; }
    // The reliable RPC may arrive before the public phase or owner state. Keep it until the HUD sees its match.
    if (PendingSeatDepartures.Num() >= LDMatchLifecycle::MaxContenders) { PendingSeatDepartures.RemoveAt(0); }
    PendingSeatDepartures.Add({Generation, Seat, Name, bDisconnected, GetWorld()->GetRealTimeSeconds()});
    // The feed line's sound: another seat left or lost its connection.
    if (ULDAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr) { Audio->Play(ELDAudioCue::UINetDrop); }
}

void ALDPlayerController::ClientSeatReturn_Implementation(uint32 Generation)
{
    if (!IsLocalController() || !Generation || Generation < OwnerState.Match || !GetWorld() || GetWorld()->bIsTearingDown) { return; }
    if (ULDAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr) { Audio->Play(ELDAudioCue::UINetBack); }
}

void ALDPlayerController::ClientReconnectTicket_Implementation(const FGuid& Ticket)
{
    if(auto* Instance=GetGameInstance<ULDGameInstance>())
    {
        if(GetWorld()->GetNetMode()==NM_Client)
        {
            if(const UNetConnection* Connection=GetNetConnection()){Instance->RememberRoomURL(Connection->URL.ToString());}
        }
        Instance->SetReconnectTicket(Ticket);
    }
}

void ALDPlayerController::ClientReconnectChallenge_Implementation()
{
    const auto* Instance=GetGameInstance<ULDGameInstance>();
    ServerReconnectRoom(Instance?Instance->GetReconnectTicket():FGuid());
}

void ALDPlayerController::ServerReconnectRoom_Implementation(const FGuid& Ticket)
{
    if(auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>())
    {FString Error;Mode->ResumeRoomMember(*this,Ticket,Error);}
}

void ALDPlayerController::ClientRestoreRequestCursors_Implementation(uint32 Generation,uint64 BuildNext,uint64 BuildPending,
    uint64 DevNext,uint64 DevPending,uint64 DirectThrough,uint64 SessionThrough,uint32 MoveOrder,uint32 MoveEpoch)
{
    if(!Generation||!BuildNext||BuildNext==MAX_uint64||!DevNext||DevNext==MAX_uint64
        ||(BuildPending&&BuildPending!=BuildNext)||(DevPending&&DevPending!=DevNext)
        ||DirectThrough==MAX_uint64||SessionThrough==MAX_uint64)
    {
        UE_LOG(LogLDMatch,Error,TEXT("LD_RECONNECT_CURSOR_INVALID"));
        if(auto* Instance=GetGameInstance<ULDGameInstance>())
        {Instance->ReturnAfterRoomClosed(GetWorld(),TEXT("恢复失败：服务器请求编号无效。"));}
        return;
    }
    BuildCursor={Generation,BuildNext,BuildPending};
    DevTestCursor={Generation,DevNext,DevPending};
    NextDirectSequence=DirectThrough;
    DemoRequestGeneration=Generation;DemoRequestSequence=SessionThrough;DemoPendingSequence=0;
    Navigation->RestoreLocalOrderCursor(MoveOrder,MoveEpoch);
    if(BuildPending)
    {
        FLDReceiptQuery Query;
        Query.Generation=Generation;Query.Family=ELDGrowthFamily::Build;Query.RequestId=BuildPending;
        ServerQueryGrowthReceipt(Query);
    }
    PostIntentNotice(TEXT("已恢复本局角色与构筑。"));
}

void ALDPlayerController::SendDemoSessionCommand(ELDSessionCommand Command, bool Ready, uint8 AICount, FGuid ExpectedResult)
{
    const auto* Public = GetWorld()->GetGameState<ALDGameState>();
    if (!Public || !Public->DemoLobby.Generation)
    {
        PostRoomRefusal(TEXT("房间尚未加载完成。"));
        return;
    }
    if (DemoRequestGeneration != Public->DemoLobby.Generation)
    {
        DemoRequestGeneration = Public->DemoLobby.Generation;
        DemoRequestSequence = DemoPendingSequence = 0;
    }
    if (DemoPendingSequence)
    {
        PostRoomRefusal(TEXT("请等待上一个房间命令完成。"));
        return;
    }
    if (DemoRequestSequence == MAX_uint64)
    {
        PostRoomRefusal(TEXT("房间命令编号已用尽，请离开并重新创建房间。"));
        return;
    }
    FLDSessionRequest Request;
    Request.Key.Generation = DemoRequestGeneration;
    Request.Key.RequestSequence = ++DemoRequestSequence;
    Request.Command = Command;
    Request.ExpectedRosterRevision = Public->DemoLobby.RosterRevision;
    Request.Ready = Ready;
    Request.AICount = AICount;
    Request.ExpectedResult = ExpectedResult;
    DemoPendingSequence = Request.Key.RequestSequence;
    IntentFeedback = TEXT("房间命令处理中…");
    ServerDemoSessionCommand(Request);
}

void ALDPlayerController::ServerDemoSessionCommand_Implementation(const FLDSessionRequest& Request)
{
    FLDSessionReceipt Receipt;
    if (auto* Mode = GetWorld()->GetAuthGameMode<ALDGameMode>())
    {
        Receipt = Mode->ProcessSessionCommand(this, Request);
    }
    else
    {
        Receipt.Key = Request.Key;
        Receipt.Reason = ELDSessionReject::NotOwner;
        Receipt.Detail = TEXT("没有可用的权威房间。");
    }
    ClientDemoSessionReceipt(Receipt);
}

void ALDPlayerController::ClientDemoSessionReceipt_Implementation(const FLDSessionReceipt& Receipt)
{
    if (Receipt.Key.Generation != DemoRequestGeneration || Receipt.Key.RequestSequence != DemoPendingSequence) { return; }
    if (Receipt.Outcome == ELDSessionOutcome::Pending)
    {
        IntentFeedback = TEXT("房间命令处理中…");
        return;
    }
    DemoPendingSequence = 0;
    if (Receipt.Outcome != ELDSessionOutcome::Committed) { PostRoomRefusal(Receipt.Detail); return; }
    IntentFeedback = Receipt.Detail;
    ++IntentFeedbackSerial;
}

void ALDPlayerController::PostRoomRefusal(const FString& Reason)
{
    IntentFeedback = Reason;
    IntentRefusedSerial = ++IntentFeedbackSerial;
}

void ALDPlayerController::ClientDemoRoomClosed_Implementation(uint32 Generation, const FString& Reason)
{
    const auto* Public = GetWorld()->GetGameState<ALDGameState>();
    if (!Generation || (OwnerState.Match != Generation && (!Public || Public->DemoLobby.Generation != Generation))) { return; }
    DemoPendingSequence = 0;
    ClearControls();
    // The Host's closing connection follows this notice; the room's first reason is the one shown.
    if (auto* Instance = GetGameInstance<ULDGameInstance>()) { Instance->ClearReconnect();Instance->ReturnAfterRoomClosed(GetWorld(), Reason); }
    else { ClientTravel(LDDemoEntry::FrontendMap, TRAVEL_Absolute); }
}

void ALDPlayerController::ClientWasKicked_Implementation(const FText& KickReason)
{
    // Its PreLogin passed, but the room changed while it loaded; the coded refusal is its reason, not a lost session.
    DemoPendingSequence = 0;
    ClearControls();
    if (auto* Instance = GetGameInstance<ULDGameInstance>()) { Instance->ClearReconnect();Instance->ReturnAfterRefusal(GetWorld(), KickReason.ToString()); }
}
