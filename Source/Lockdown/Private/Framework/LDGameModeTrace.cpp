// Host playtest log (docs/DEVELOPMENT.md, playtest troubleshooting): the match header and roster, the once-per-second
// heartbeat of every contender, the remote players' marks and the end-of-match summary. The Host may record complete
// authority information here; nothing in this file runs on a client or is replicated.
#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDBuildBlueprint.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDPlaytestTrace.h"
#include "Navigation/LDNavigationComponent.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"

namespace LDGameModeTraceDetail
{
    FString HumanAddress(const ALDPlayerController& Controller)
    {
        if (Controller.IsLocalController()) { return TEXT("local"); }
        UNetConnection* Connection = Controller.GetNetConnection();
        return Connection ? Connection->LowLevelGetRemoteAddress(true) : FString(TEXT("-"));
    }

    // Q/W/E actives with their slots, pending blueprints, the allocated points per stat (the stats' design order) and the
    // owned cards by serial, installed ones marked with '+' and their target.
    FString BuildText(const FLDGrowthBuild& Build)
    {
        FString Skills, Cards;
        for (const FLDLearnedActive& Active : Build.Actives)
        {
            Skills += FString::Printf(TEXT("%s%s/%s"), Skills.IsEmpty() ? TEXT("") : TEXT(","), *Active.Id.ToString(),
                Active.Slot == 0 ? TEXT("Q") : Active.Slot == 1 ? TEXT("W") : TEXT("E"));
        }
        for (const FLDCardInstance& Card : Build.Cards)
        {
            Cards += FString::Printf(TEXT("%s%s%s#%u%s"), Cards.IsEmpty() ? TEXT("") : TEXT(","), Card.IsInstalled() ? TEXT("+") : TEXT(""),
                *Card.Id.ToString(), uint32(Card.Serial), Card.IsInstalled()
                    ? *FString::Printf(TEXT("@%s%s%s"), *LDLog::EnumName(Card.Target.Kind), Card.Target.Active.IsNone() ? TEXT("")
                        : *(TEXT(":") + Card.Target.Active.ToString()), Card.Target.Element == ELDDemoElement::None ? TEXT("")
                        : *(TEXT(":") + LDLog::EnumName(Card.Target.Element))) : TEXT(""));
        }
        const FString Points = FString::JoinBy(Build.StatPoints, TEXT(","), [](int32 Count) { return FString::FromInt(Count); });
        return FString::Printf(TEXT("skills=%s points=%s cards=%s"), Skills.IsEmpty() ? TEXT("-") : *Skills,
            Points.IsEmpty() ? TEXT("-") : *Points,
            Cards.IsEmpty() ? TEXT("-") : *Cards);
    }
}

void ALDGameMode::LogPlaytestRoster() const
{
    using namespace LDGameModeTraceDetail;
    const UWorld* World = GetWorld();
    UNetDriver* Driver = World ? World->GetNetDriver() : nullptr;
    FString Version, VersionError;
    if (!LDDemoEntry::ReadProductVersion(Version, VersionError)) { Version = TEXT("unknown"); }
    FString Commit;
    bool bDirtyKnown = false, bDirty = false;
    LDLog::SourceRevision(Commit, bDirtyKnown, bDirty);
    bool bDevTest = false, bDevReload = false;
    const FLDLobbyView Lobby = ReadLobby();
    bDevTest = Lobby.DevTestSession;
    bDevReload = Lobby.DevContentReload;
    UE_LOG(LogLDMatch, Display, TEXT("LD_MATCH_HEADER generation=%u ledger=%s product=%s wire=%u commit=%s dirty=%s catalog=%s net=%s address=%s contenders=%d ai=%d open_at_ms=%lld dev_test=%d dev_reload=%d"),
        MatchContext.Generation, *LDLog::Id(MatchContext.LedgerMatch), *Version, LDDemoEntry::WireProtocol, *Commit,
        bDirtyKnown ? (bDirty ? TEXT("1") : TEXT("0")) : TEXT("unknown"), EntryCatalogDigest.IsEmpty() ? TEXT("-") : *EntryCatalogDigest,
        GetNetMode() == NM_ListenServer ? TEXT("ListenServer") : GetNetMode() == NM_Standalone ? TEXT("Standalone") : TEXT("Other"),
        Driver ? *LDLog::Quote(Driver->LowLevelGetNetworkNumber()) : TEXT("-"), RosterOrder.Num(), LockedAISlots.Num(),
        CaptureReducer.GetOpenAtMs(), bDevTest ? 1 : 0, bDevReload ? 1 : 0);
    const FString Character = DemoContent ? DemoContent->Get().Character.Id : FString(TEXT("-"));
    for (int32 Slot = 0; Slot < RosterOrder.Num(); ++Slot)
    {
        const FGuid& Id = RosterOrder[Slot];
        const ALDPlayerController* Controller = nullptr;
        const FLDContenderRecord* Record = nullptr;
        for (const auto& Pair : Contenders)
        {
            if (Pair.Value.Session == Id) { Controller = Pair.Key.Get(); Record = &Pair.Value; break; }
        }
        if (!Record) { continue; }
        const bool bHuman = Record->Kind == ELDContenderKind::Human;
        UE_LOG(LogLDMatch, Display, TEXT("LD_MATCH_ROSTER generation=%u slot=%d contender=%s name=%s kind=%s host=%d character=%s address=%s"),
            MatchContext.Generation, Slot, *LDLog::Id(Id), *LDLog::Quote(Record->Name), bHuman ? TEXT("Human") : TEXT("AI"),
            Controller && Controller == LobbyHost.Get() ? 1 : 0, *Character,
            !bHuman ? TEXT("ai") : Controller ? *LDLog::Quote(HumanAddress(*Controller)) : TEXT("-"));
    }
}

void ALDGameMode::LogPlaytestHeartbeat()
{
    LogBrawlCasts();
    // The gate and every read below are skipped while the trace category is off.
    if (!UE_LOG_ACTIVE(LogLDTrace, Log) || !Combat || !IsGameplayWriteOpen(MatchContext)) { return; }
    LogPlaytestCasts();
    if (!HeartbeatGate.Due(AuthorityNowMs)) { return; }
    using namespace LDGameModeTraceDetail;
    for (const FGuid& Id : RosterOrder)
    {
        const FLDLifeRecord* Life = Lives.Find(Id);
        const FLDContenderRecord* Record = FindContender(Id);
        if (!Life || !Record) { continue; }
        FString Position = TEXT("-"), Resources = TEXT("hp=- momentum=- shield=-"), Action = TEXT("-"), Statuses;
        if (const ALDCharacter* Body = Life->Actor.Get())
        {
            Position = LDLog::Cm(ALDCombatDirector::FootOf(*Body));
            FLDCombatBodyRead Read;
            if (Life->Phase == ELDLifePhase::Alive && Combat->ReadCombatBody(Life->Body, Read))
            {
                Resources = FString::Printf(TEXT("hp=%s/%s momentum=%s/%s shield=%s"), *LDLog::P2(Read.HPP2), *LDLog::P2(Read.MaxHPP2),
                    *LDLog::P2(Read.MomentumP2), *LDLog::P2(Read.MaxMomentumP2), *LDLog::P2(Read.ShieldP2));
                if (Read.bActionInProgress) { Action = LDLog::EnumName(Read.ActionEntry); }
            }
            TArray<FLDObservedStatus> Observed;
            Combat->AppendObservedStatuses(*Body, AuthorityNowMs, Observed);
            for (const FLDObservedStatus& Status : Observed)
            {
                Statuses += (Statuses.IsEmpty() ? TEXT("") : TEXT(",")) + LDLog::StatusName(Status.StatusId);
            }
        }
        const FLDGrowthBuild* Build = Development ? Development->FindBuild(Id) : nullptr;
        const FLDProgressionState* Progression = Development ? Development->FindProgression(Id) : nullptr;
        FString Order = TEXT("-");
        FVector OrderPoint;
        bool bOrderPoint = false;
        if (const ALDPlayerController* Controller = FindContenderController(Id); Controller && Controller->Navigation)
        {
            Order = Controller->Navigation->DescribeAuthorityOrder(OrderPoint, bOrderPoint);
        }
        UE_LOG(LogLDTrace, Log, TEXT("LD_HEARTBEAT t=%lld contender=%s phase=%s life=%u pos=%s %s level=%d xp=%lld pending=%d order=%s order_at=%s action=%s statuses=%s protected_until=%lld respawn_at=%lld"),
            AuthorityNowMs, *LDLog::Id(Id), *LDLog::EnumName(Life->Phase), Life->Life, *Position, *Resources,
            Build ? int32(Build->Level) : -1, Progression ? Progression->CumulativeXP : int64(-1),
            Progression ? Progression->CardQueue.Num() : -1, *Order, bOrderPoint ? *LDLog::Cm(OrderPoint) : TEXT("-"), *Action,
            Statuses.IsEmpty() ? TEXT("-") : *Statuses, Life->ProtectedUntilMs, Life->Phase == ELDLifePhase::Dead ? Life->RespawnAtMs : int64(0));
    }
}

void ALDGameMode::LogPlaytestCasts()
{
    // Combat counts one ability_casts fact per successful Q/W/E release of a match life, a recast included (the innate dash
    // and private training count nothing); this reads that count and writes what is new since the last advance, so a
    // release that hits nothing is still on record. t and life are the authority time and life at the end of the advance
    // that committed the release (at most one advance after it); the result lock writes the last advance's releases.
    if (!UE_LOG_ACTIVE(LogLDTrace, Log) || !Combat) { return; }
    const FLDBuildLedger& Ledger = Combat->GetBuildLedger();
    for (const FGuid& Id : RosterOrder)
    {
        const TArray<FLDBlueprintVersion>* Versions = Ledger.Find(Id);
        if (!Versions) { continue; }
        int64 Casts = 0;
        for (const FLDBlueprintVersion& Version : *Versions) { Casts += Version.Facts[int32(ELDBlueprintFact::AbilityCasts)].Value; }
        int64& Logged = LoggedAbilityCasts.FindOrAdd(Id, 0);
        if (Casts <= Logged) { Logged = Casts; continue; }
        const FLDLifeRecord* Life = Lives.Find(Id);
        UE_LOG(LogLDTrace, Log, TEXT("LD_CAST t=%lld contender=%s life=%u casts=%lld added=%lld"),
            AuthorityNowMs, *LDLog::Id(Id), Life ? Life->Life : 0u, Casts, Casts - Logged);
        Logged = Casts;
    }
}

void ALDGameMode::LogPlaytestMark(ALDPlayerController& Controller, uint32 Match, uint32 Sequence, int64 ClientAuthorityMs)
{
    const FLDContenderRecord* Record = Contenders.Find(&Controller);
    if (!Record) { return; }
    // A remote mark costs one log line; a flood from one connection is cut to one per second.
    const double Now = FPlatformTime::Seconds();
    double& Last = LastMarkAt.FindOrAdd(Record->Session, -1.);
    if (Last >= 0 && Now - Last < 1.) { return; }
    Last = Now;
    // A mark sent for an earlier match, or arriving outside the running match, never lands in the current match's record.
    if (!LDPlaytest::InRunningMatch(Match, MatchContext.Generation, MatchPhase))
    {
        UE_LOG(LogLDMatch, Log, TEXT("LD_PLAYER_MARK_REJECTED contender=%s seq=%u match=%u current=%u phase=%s"),
            *LDLog::Id(Record->Session), Sequence, Match, MatchContext.Generation, *LDLog::EnumName(MatchPhase));
        return;
    }
    const FLDLifeRecord* Life = Lives.Find(Record->Session);
    const ALDCharacter* Body = Life ? Life->Actor.Get() : nullptr;
    UE_LOG(LogLDMatch, Display, TEXT("LD_PLAYER_MARK source=host_view contender=%s name=%s seq=%u t=%lld client_t=%lld phase=%s pos=%s"),
        *LDLog::Id(Record->Session), *LDLog::Quote(Record->Name), Sequence, AuthorityNowMs, ClientAuthorityMs,
        Life ? *LDLog::EnumName(Life->Phase) : TEXT("-"), Body ? *LDLog::Cm(ALDCombatDirector::FootOf(*Body)) : TEXT("-"));
}

void ALDGameMode::LogPlaytestSummary(const FLDResultView& View) const
{
    using namespace LDGameModeTraceDetail;
    UE_LOG(LogLDMatch, Display, TEXT("LD_MATCH_SUMMARY generation=%u reason=%s winner=%s started_ms=%lld ended_ms=%lld duration_ms=%lld"),
        View.Generation, *LDLog::EnumName(View.Reason), *LDLog::Id(View.Winner), View.StartedAtMs, View.EndedAtMs, View.DurationMs);
    for (const FLDResultRow& Row : View.Rows)
    {
        const FLDGrowthBuild* Build = Development ? Development->FindBuild(Row.ContenderId) : nullptr;
        const FLDProgressionState* Progression = Development ? Development->FindProgression(Row.ContenderId) : nullptr;
        UE_LOG(LogLDMatch, Display, TEXT("LD_MATCH_SUMMARY_ROW generation=%u contender=%s name=%s kind=%s left=%d winner=%d level=%u xp=%lld kills=%llu deaths=%llu assists=%llu card_offers=%d %s"),
            View.Generation, *LDLog::Id(Row.ContenderId), *LDLog::Quote(Row.Name), Row.Kind == ELDContenderKind::Human ? TEXT("Human") : TEXT("AI"),
            Row.bLeft ? 1 : 0, Row.ContenderId == View.Winner ? 1 : 0, uint32(Row.FinalLevel), Progression ? Progression->CumulativeXP : int64(-1),
            Row.Kills, Row.Deaths, Row.Assists,
            Progression ? int32(Progression->CardOffersEarned) : -1, Build ? *BuildText(*Build) : TEXT("skills=- points=-"));
    }
}
