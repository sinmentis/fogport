#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDDemoEntry.h"
#include "Kismet/GameplayStatics.h"
#include "UI/LDControlSettings.h"

TConstArrayView<const TCHAR*> LDMatchLifecycle::OpponentAINamePool()
{
    static const TCHAR* const Pool[] = {
        TEXT("沈阳虎哥"), TEXT("东北雨姐"), TEXT("东北老蒯"), TEXT("哈尔滨刀哥"), TEXT("杀马特团长"), TEXT("沈阳小亮"), TEXT("沈阳百特曼"), TEXT("东北旋风哥"),
        TEXT("蛇哥上刀山"), TEXT("爱因斯明"), TEXT("冬泳怪鸽"), TEXT("窃格瓦拉"), TEXT("药水哥刘波"), TEXT("带带大师兄"), TEXT("芜湖大司马"), TEXT("轮椅王电棍"),
        TEXT("华农兄弟"), TEXT("刑部尚书耿哥"), TEXT("Giao哥"), TEXT("面筋哥"), TEXT("人类高质量男"), TEXT("迷人的郭老师"), TEXT("浑元马老师"), TEXT("九转大肠俞涛"),
        TEXT("穿山甲特工"), TEXT("卖酒嘎子哥"), TEXT("华强买瓜"), TEXT("杰哥不要"), TEXT("疆域阿力木"), TEXT("背景太假哥"), TEXT("田一名油王"), TEXT("蓝色妖姬"),
        TEXT("佛山电翰"), TEXT("完颜慧德"), TEXT("闻神闻会军"), TEXT("理塘丁真"), TEXT("峰哥亡命天涯"), TEXT("大冰老师"), TEXT("战鹰二段"), TEXT("退退退掌门"),
        TEXT("大力王"), TEXT("栓Q哥"), TEXT("我是云南的"), TEXT("恐龙抗狼"), TEXT("一笑倾城秀才"), TEXT("骚猪嫖老师"), TEXT("炫神"), TEXT("贴吧老哥")};
    return MakeArrayView(Pool);
}

TArray<FString> LDMatchLifecycle::ResolveOpponentAINames(TConstArrayView<FGuid> AISlots, TConstArrayView<FString> HumanNames, bool bVFXTestMode)
{
    TArray<FString> Names;
    Names.Reserve(AISlots.Num());
    const TConstArrayView<const TCHAR*> Pool = OpponentAINamePool();
    for (int32 Slot = 0; Slot < AISlots.Num(); ++Slot)
    {
        if (bVFXTestMode) { Names.Add(FString::Printf(TEXT("假人 %d"), Slot + 1)); continue; }
        const int32 Start = int32(GetTypeHash(AISlots[Slot]) % uint32(Pool.Num()));
        FString Chosen;
        for (int32 Step = 0; Step < Pool.Num() && Chosen.IsEmpty(); ++Step)
        {
            const FString Candidate = Pool[(Start + Step) % Pool.Num()];
            if (!HumanNames.Contains(Candidate) && !Names.Contains(Candidate)) { Chosen = Candidate; }
        }
        Names.Add(Chosen.IsEmpty() ? FString::Printf(TEXT("AI 对手 %d"), Slot + 1) : Chosen);
    }
    return Names;
}

namespace
{
    bool ConvertAuthoritySeconds(double Seconds, bool RoundUp, int64& Out, FString& Error)
    {
        Out = 0;
        const double Milliseconds = Seconds * 1000.;
        if (!FMath::IsFinite(Seconds) || Seconds < 0 || !FMath::IsFinite(Milliseconds)
            || Milliseconds >= 9223372036854775808.)
        {
            Error = TEXT("Authority time is nonfinite, negative or outside int64 milliseconds.");
            return false;
        }
        Out = RoundUp ? FMath::CeilToInt64(Milliseconds) : FMath::FloorToInt64(Milliseconds);
        Error.Reset();
        return true;
    }
}

bool LDMatchLifecycle::AuthoritySecondsToNowMs(double Seconds, int64& Out, FString& Error)
{ return ConvertAuthoritySeconds(Seconds, false, Out, Error); }

bool LDMatchLifecycle::AuthoritySecondsToEventMs(double Seconds, int64& Out, FString& Error)
{ return ConvertAuthoritySeconds(Seconds, true, Out, Error); }

bool LDMatchLifecycle::AddDurationMs(int64 StartMs, int64 DurationMs, int64& Out, FString& Error)
{
    Out = 0;
    if (StartMs < 0 || DurationMs < 0 || StartMs > MAX_int64 - DurationMs)
    {
        Error = TEXT("Authority deadline is negative or would overflow.");
        return false;
    }
    Out = StartMs + DurationMs;
    Error.Reset();
    return true;
}

bool LDMatchLifecycle::DeadlineFromSeconds(double StartSeconds, int64 DurationMs, int64& Out, FString& Error)
{
    int64 StartMs = 0;
    Out = 0;
    return AuthoritySecondsToEventMs(StartSeconds, StartMs, Error) && AddDurationMs(StartMs, DurationMs, Out, Error);
}

bool LDMatchLifecycle::AllocateGeneration(uint32& LastGeneration, uint32& Generation)
{
    Generation = 0;
    if (LastGeneration == MAX_uint32) { return false; }
    Generation = ++LastGeneration;
    return true;
}

ELDClockProjectionResult LDMatchLifecycle::AcceptClockView(const FLDDemoClockView& Candidate,
    FLDDemoClockView& Latest, FString& Error)
{
    Error.Reset();
    if (!Candidate.IsValid())
    {
        Error=TEXT("Invalid completed authority clock publication.");
        return ELDClockProjectionResult::Malformed;
    }
    if (Candidate.Generation<Latest.Generation
        || (Candidate.Generation==Latest.Generation && Candidate.StepSerial<Latest.StepSerial))
    {
        return ELDClockProjectionResult::Stale;
    }
    if (Candidate.Generation==Latest.Generation)
    {
        if (Candidate.NowMs<Latest.NowMs
            || (Candidate.StepSerial==Latest.StepSerial && Candidate.NowMs!=Latest.NowMs))
        {
            Error=TEXT("Authority clock time regressed or changed within an already published step.");
            return ELDClockProjectionResult::Malformed;
        }
        if (Candidate.StepSerial==Latest.StepSerial) { return ELDClockProjectionResult::Duplicate; }
    }
    Latest=Candidate;
    return ELDClockProjectionResult::Accepted;
}

ELDLobbyProjectionResult LDMatchLifecycle::AcceptLobbyView(const FLDLobbyView& Candidate, FLDLobbyView& Latest, FString& Error, bool bVFXTest)
{
    Error.Reset();
    if (!Candidate.Generation || !Candidate.PublicRevision || !Candidate.RosterRevision
        || !LDMatchLifecycle::IsKnownPhase(Candidate.Phase) || Candidate.Members.Num() > RosterLimit(bVFXTest)
        || Candidate.AICount > (bVFXTest ? VFXDummyCount : MaxOpponents) || Candidate.StartBlocker.Len() > 512
        || !LDRuleset::IsKnown(uint8(Candidate.Ruleset)) || Candidate.PracticeSelected != (Candidate.Ruleset == ELDRuleset::Practice)
        || (Candidate.PreviousResultId.IsValid() && Candidate.Phase != ELDMatchPhase::Lobby))
    {
        Error = TEXT("Invalid Lobby publication header.");
        return ELDLobbyProjectionResult::Malformed;
    }
    TSet<FGuid> Ids, PreviousAIIds;
    int32 Humans = 0, AI = 0, Hosts = 0;
    bool AllHumansReady = true;
    for (const FLDLobbyMember& Member : Candidate.Members)
    {
        if (!Member.ContenderId.IsValid() || Ids.Contains(Member.ContenderId) || Member.Name.Len() > 64
            || Member.Name.Len() != FCString::Strlen(*Member.Name)
            || (Member.Kind != ELDContenderKind::Human && Member.Kind != ELDContenderKind::OpponentAI)
            || (Member.Host && Member.Kind != ELDContenderKind::Human)
            || (Member.PreviousAIContender.IsValid() && (Member.Kind != ELDContenderKind::OpponentAI
                || !Candidate.PreviousResultId.IsValid() || Member.PreviousAIContender == Member.ContenderId
                || PreviousAIIds.Contains(Member.PreviousAIContender))))
        {
            Error = TEXT("Invalid or duplicate Lobby member.");
            return ELDLobbyProjectionResult::Malformed;
        }
        Ids.Add(Member.ContenderId);
        if (Member.PreviousAIContender.IsValid()) { PreviousAIIds.Add(Member.PreviousAIContender); }
        if (Member.Kind == ELDContenderKind::Human) { ++Humans; AllHumansReady &= Member.Ready; }
        else { ++AI; }
        Hosts += Member.Host ? 1 : 0;
    }
    const bool Closing = Candidate.Phase == ELDMatchPhase::Closing || Candidate.Phase == ELDMatchPhase::Faulted;
    if (Humans > (bVFXTest ? VFXMaxPlayers : MaxContenders) || AI != Candidate.AICount || Hosts > 1 || (!Closing && Humans > 0 && Hosts != 1)
        || (Candidate.CanStart && (Candidate.Phase != ELDMatchPhase::Lobby || !Humans || !AllHumansReady
            || Hosts != 1 || !Candidate.StartBlocker.IsEmpty())))
    {
        Error = TEXT("Lobby membership, Host or start readiness is inconsistent.");
        return ELDLobbyProjectionResult::Malformed;
    }
    // The results page's room state exists only in Results; every vote is a listed human, once, in order.
    const bool bResults = Candidate.Phase == ELDMatchPhase::Results;
    if (!FMath::IsFinite(Candidate.WinnerMomentEndsAt) || Candidate.WinnerMomentEndsAt < 0.
        || !FMath::IsFinite(Candidate.RematchReturnAt) || Candidate.RematchReturnAt < 0.
        || Candidate.RematchHumans > Humans || Candidate.RematchVotes.Num() > Candidate.RematchHumans
        || Candidate.RematchExtended.Num() > Candidate.RematchHumans
        || (!bResults && (Candidate.WinnerMomentEndsAt > 0. || Candidate.RematchHumans || !Candidate.RematchVotes.IsEmpty()
            || Candidate.RematchReturnAt > 0. || !Candidate.RematchExtended.IsEmpty())))
    {
        Error = TEXT("Invalid results-page room state.");
        return ELDLobbyProjectionResult::Malformed;
    }
    // P4-B: the bench exists only around a match and shares the room's eight places with the seated humans.
    if ((Candidate.Phase == ELDMatchPhase::Lobby && !Candidate.Bench.IsEmpty()) || Humans + Candidate.Bench.Num() > MaxContenders
        || (bVFXTest && !Candidate.Bench.IsEmpty())
        || Candidate.Bench.ContainsByPredicate([](const FString& Name) { return Name.IsEmpty() || Name.Len() > 64 || Name.Len() != FCString::Strlen(*Name); }))
    {
        Error = TEXT("Invalid bench spectators.");
        return ELDLobbyProjectionResult::Malformed;
    }
    for (const TArray<FGuid>* Listed : {&Candidate.RematchVotes, &Candidate.RematchExtended})
    {
        for (int32 Index = 0; Index < Listed->Num(); ++Index)
        {
            const FGuid& Vote = (*Listed)[Index];
            if ((Index > 0 && !((*Listed)[Index - 1] < Vote)) || !Candidate.Members.ContainsByPredicate(
                [&Vote](const FLDLobbyMember& Member) { return Member.ContenderId == Vote && Member.Kind == ELDContenderKind::Human; }))
            {
                Error = TEXT("A rematch vote or wait names no listed human, or the list is out of order.");
                return ELDLobbyProjectionResult::Malformed;
            }
        }
    }
    if (Candidate.Generation < Latest.Generation
        || (Candidate.Generation == Latest.Generation
            && (Candidate.PublicRevision <= Latest.PublicRevision || Candidate.RosterRevision < Latest.RosterRevision)))
    {
        Error = TEXT("Stale or repeated Lobby publication.");
        return ELDLobbyProjectionResult::Stale;
    }
    Latest = Candidate;
    return ELDLobbyProjectionResult::Accepted;
}

ELDSessionWindowResult FLDSessionRequestWindow::Begin(const FLDSessionRequest& Request, FLDSessionReceipt& Receipt)
{
    Receipt.Key = Request.Key;
    Receipt.Outcome = ELDSessionOutcome::Rejected;
    if (!Request.HasValidShape())
    {
        Receipt.Reason = ELDSessionReject::InvalidRequest;
        return ELDSessionWindowResult::ExistingResult;
    }
    if (Pending)
    {
        if (Request == ActiveRequest)
        {
            Receipt.Outcome = ELDSessionOutcome::Pending;
            Receipt.Reason = ELDSessionReject::None;
        }
        else
        {
            Receipt.Reason = Request.Key == ActiveRequest.Key ? ELDSessionReject::RequestConflict : ELDSessionReject::RequestInFlight;
        }
        return ELDSessionWindowResult::ExistingResult;
    }
    if (Request.Key.RequestSequence <= LastSequence)
    {
        if (Request.Key.RequestSequence < LastSequence) { Receipt.Reason = ELDSessionReject::ReceiptExpired; }
        else if (!(Request == LastRequest)) { Receipt.Reason = ELDSessionReject::RequestConflict; }
        else { Receipt = LastReceipt; }
        return ELDSessionWindowResult::ExistingResult;
    }
    ActiveRequest = Request;
    Pending = true;
    return ELDSessionWindowResult::NewRequest;
}

bool FLDSessionRequestWindow::Complete(const FLDSessionReceipt& Receipt)
{
    if (!Pending || !(Receipt.Key == ActiveRequest.Key) || Receipt.Outcome == ELDSessionOutcome::Pending) { return false; }
    LastSequence = ActiveRequest.Key.RequestSequence;
    LastRequest = ActiveRequest;
    LastReceipt = Receipt;
    Pending = false;
    return true;
}

bool LDMatchLifecycle::ResolveContenderName(const FString& Options, FString& OutName, FString& Error)
{
    OutName.Reset();
    if (!UGameplayStatics::HasOption(Options, TEXT("LDName")))
    {
        OutName = DefaultContenderName;
        Error.Reset();
        return true;
    }
    const FString Requested = UGameplayStatics::ParseOption(Options, TEXT("LDName"));
    if (!ULDControlSettings::ValidatePlayerName(Requested, Error))
    {
        Error = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::InvalidName, *Error);
        return false;
    }
    OutName = Requested;
    Error.Reset();
    return true;
}