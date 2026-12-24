#pragma once

#include "CoreMinimal.h"
#include "Framework/LDRuleset.h"
#include "LDMatchLifecycleTypes.generated.h"

namespace LDMatchLifecycle
{
    inline constexpr int32 MaxContenders = 8;
    inline constexpr int32 MaxOpponents = 7;
    inline constexpr int32 VFXMaxPlayers = 3;
    inline constexpr int32 VFXDummyCount = 6;
    inline constexpr int32 VFXMaxContenders = VFXMaxPlayers + VFXDummyCount;

    constexpr int32 RosterLimit(bool bVFXTest) { return bVFXTest ? VFXMaxContenders : MaxContenders; }

    // ---- P4-B party robustness (APP_SPEC §1 房间, VISION_AND_UI 候补席) ----
    // A bench spectator's followed public focus changes at most this often (an anti-flicker presentation rule, not balance).
    inline constexpr int64 BenchFocusCooldownMs = 3000;
    // A late joiner fits while the seated humans (connected or disconnected, not left) and the bench stay within the room.
    constexpr bool BenchHasRoom(int32 SeatedHumans, int32 Bench) { return SeatedHumans >= 0 && Bench >= 0 && SeatedHumans + Bench < MaxContenders; }
    // Whether the bench moves to Desired now: at once when it follows nobody or its focus is gone, never to nobody, and
    // otherwise only once the cooldown since its last switch has passed.
    constexpr bool BenchFocusSwitch(bool bHasFocus, bool bFocusAvailable, bool bSameFocus, bool bDesiredValid, int64 NowMs, int64 SwitchedAtMs)
    {
        return bDesiredValid && !bSameFocus && (!bHasFocus || !bFocusAvailable || NowMs - SwitchedAtMs >= BenchFocusCooldownMs);
    }
    // The results page's 柔性回房: at least half of the present connected humans pressed 再来一局 (and there is one).
    constexpr bool RematchMajority(int32 Votes, int32 Humans) { return Humans > 0 && Votes >= 0 && Votes <= Humans && 2 * Votes >= Humans; }
    // The in-match signal hint: after this much silence from the Host a client shows a non-blocking reconnect countdown. It
    // never shortens the engine's own connection timeouts (initial connect, map change, ConnectionTimeout).
    inline constexpr double SignalHintAfterSeconds = 3.5;
    // Whether the hint shows after SilenceSeconds without a packet, and the whole seconds left until the connection's own
    // TimeoutSeconds gives up (0 once it is due).
    inline bool SignalHint(double SilenceSeconds, double TimeoutSeconds, int32& OutSecondsLeft)
    {
        OutSecondsLeft = 0;
        if (!FMath::IsFinite(SilenceSeconds) || !FMath::IsFinite(TimeoutSeconds) || SilenceSeconds < SignalHintAfterSeconds) { return false; }
        OutSecondsLeft = FMath::Max(0, FMath::CeilToInt(TimeoutSeconds - SilenceSeconds));
        return true;
    }
}

struct FLDMatchContext
{
    uint32 Generation = 0;
    FGuid LedgerMatch;
    bool IsValid() const { return Generation != 0 && LedgerMatch.IsValid(); }
    bool operator==(const FLDMatchContext& Other) const { return Generation == Other.Generation && LedgerMatch == Other.LedgerMatch; }
    bool operator!=(const FLDMatchContext& Other) const { return !(*this == Other); }
};

UENUM()
enum class ELDMatchPhase : uint8
{
    // 2 is retired: the #153 opening countdown, replaced by the opening rest R0 (#198). Rest covers every rest step;
    // field segments 1..3 are Development and the final field is CaptureOpen.
    Lobby = 0, Starting = 1, Development = 3, CaptureOpen = 4, Results = 5, Resetting = 6, Closing = 7, Faulted = 8, Rest = 9
};

UENUM()
enum class ELDContenderKind : uint8 { Human, OpponentAI };

UENUM()
enum class ELDLifePhase : uint8 { Unspawned, Alive, Dead, Left };

UENUM()
enum class ELDVictimKind : uint8 { Contender, CampMember };

USTRUCT()
struct FLDVictimKey
{
    GENERATED_BODY()
    UPROPERTY() ELDVictimKind Kind = ELDVictimKind::Contender;
    UPROPERTY() FGuid EntityId;
    UPROPERTY() uint32 Life = 0;
    bool IsValid() const
    {
        return (Kind == ELDVictimKind::Contender || Kind == ELDVictimKind::CampMember)
            && EntityId.IsValid() && Life != 0;
    }
    bool operator==(const FLDVictimKey& Other) const
    { return Kind == Other.Kind && EntityId == Other.EntityId && Life == Other.Life; }
    bool operator!=(const FLDVictimKey& Other) const { return !(*this == Other); }
    friend uint32 GetTypeHash(const FLDVictimKey& Key)
    { return HashCombine(HashCombine(GetTypeHash(uint8(Key.Kind)), GetTypeHash(Key.EntityId)), GetTypeHash(Key.Life)); }
};

USTRUCT()
struct FLDCombatBodyRef
{
    GENERATED_BODY()
    UPROPERTY() FLDVictimKey Victim;
    UPROPERTY() FGuid BodyIdentity;
    bool IsValid() const { return Victim.IsValid() && BodyIdentity.IsValid(); }
    bool operator==(const FLDCombatBodyRef& Other) const
    { return Victim == Other.Victim && BodyIdentity == Other.BodyIdentity; }
    bool operator!=(const FLDCombatBodyRef& Other) const { return !(*this == Other); }
};

struct FLDDeathKey
{
    FGuid LedgerMatch;
    FLDVictimKey Victim;
    bool IsValid() const { return LedgerMatch.IsValid() && Victim.IsValid(); }
    bool operator==(const FLDDeathKey& Other) const { return LedgerMatch == Other.LedgerMatch && Victim == Other.Victim; }
    friend uint32 GetTypeHash(const FLDDeathKey& Key)
    { return HashCombine(GetTypeHash(Key.LedgerMatch), GetTypeHash(Key.Victim)); }
};

USTRUCT()
struct FLDDemoClockView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 StepSerial = 0;
    UPROPERTY() int64 NowMs = 0;
    bool IsValid() const { return Generation != 0 && StepSerial != 0 && NowMs >= 0; }
};

enum class ELDClockProjectionResult : uint8 { Accepted, Duplicate, Stale, Malformed };

enum class ELDCommitPhase : uint8
{
    Session, Motion, Actions, Effects, DeathsAndRewards, RespawnsAndWorld, Transactions, Capture, Close, Publish
};

enum class ELDCommitReject : uint8
{
    None, NotAuthority, InvalidRequest, StaleMatch, StaleLife, UnknownBody, WrongPhase,
    StaleStep, StepAlreadyCompleted, ScopeExpired, Reentrant, MatchClosed, TimeRegression,
    TimeUnavailable, CounterExhausted, AuthorityFault, GeometryUnavailable, CapacityExceeded
};

struct FLDContenderLifeRead
{
    ELDLifePhase Phase=ELDLifePhase::Unspawned;
    uint32 Life=0;
    uint64 LifeRevision=0;
    FLDCombatBodyRef Body;
};

struct FLDAuthorityStep
{
    FLDMatchContext Match;
    uint64 StepSerial = 0;
    double StartServerSeconds = 0;
    double EndServerSeconds = 0;
    bool operator==(const FLDAuthorityStep& Other) const
    {
        return Match == Other.Match && StepSerial == Other.StepSerial
            && StartServerSeconds == Other.StartServerSeconds && EndServerSeconds == Other.EndServerSeconds;
    }
};

struct FLDAuthorityBoundary
{
    FLDMatchContext Match;
    uint64 BatchSerial = 0;
    int64 AtMs = 0;
    bool operator==(const FLDAuthorityBoundary& Other) const
    { return Match == Other.Match && BatchSerial == Other.BatchSerial && AtMs == Other.AtMs; }
};

class ALDGameMode;

class FLDGameplayWritePermit
{
public:
    FLDGameplayWritePermit(const FLDGameplayWritePermit&) = delete;
    FLDGameplayWritePermit& operator=(const FLDGameplayWritePermit&) = delete;
    FLDGameplayWritePermit(FLDGameplayWritePermit&&) = delete;
    FLDGameplayWritePermit& operator=(FLDGameplayWritePermit&&) = delete;
    const FLDAuthorityBoundary& GetBoundary() const { return Boundary; }
    ELDCommitPhase GetPhase() const { return Phase; }
private:
    friend class ALDGameMode;
    FLDGameplayWritePermit(const ALDGameMode& InOwner, const FLDAuthorityBoundary& InBoundary,
        ELDCommitPhase InPhase, uint64 InGateRevision)
        : Owner(&InOwner), Boundary(InBoundary), Phase(InPhase), GateRevision(InGateRevision) {}
    const ALDGameMode* const Owner;
    const FLDAuthorityBoundary Boundary;
    const ELDCommitPhase Phase;
    const uint64 GateRevision;
};

UENUM()
// VoteRematch (appended): a present human's 再来一局 vote on the results page (Ready = vote, false withdraws it).
// ExtendRematch (appended, P4-B): a present human who has not voted asks once per result for 等我十秒 while the automatic
// return counts down.
// SetBrawlMode (appended, 淫人王 plan v2): the Host selects (Ready) or leaves the brawl ruleset for the room's next start.
enum class ELDSessionCommand : uint8 { SetReady, SetAICount, StartMatch, EndMatch, ReturnToLobby, SetPracticeMode, ReturnFromPractice, VoteRematch,
    ExtendRematch, SetBrawlMode };

UENUM()
enum class ELDSessionOutcome : uint8 { Pending, Committed, Rejected };

UENUM()
enum class ELDSessionReject : uint8
{
    None, NotOwner, NotHost, WrongPhase, RoomFull, MatchAlreadyStarted, NotAllReady,
    StaleRoster, StaleMatch, RequestConflict, RequestInFlight, ReceiptExpired,
    InvalidRequest, ProtocolMismatch, ProductMismatch, ContentMismatch,
    MissingDemoDefinition, MatchClosed, AuthorityFault, SpawnBlocked
};

USTRUCT()
struct FLDSessionCommandKey
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 RequestSequence = 0;
    bool operator==(const FLDSessionCommandKey& Other) const { return Generation == Other.Generation && RequestSequence == Other.RequestSequence; }
};

USTRUCT()
struct FLDSessionRequest
{
    GENERATED_BODY()
    UPROPERTY() FLDSessionCommandKey Key;
    UPROPERTY() ELDSessionCommand Command = ELDSessionCommand::SetReady;
    UPROPERTY() uint64 ExpectedRosterRevision = 0;
    UPROPERTY() bool Ready = false;
    UPROPERTY() uint8 AICount = 0;
    // ReturnToLobby and VoteRematch only: the locked result the request is about.
    UPROPERTY() FGuid ExpectedResult;
    bool operator==(const FLDSessionRequest& Other) const
    {
        return Key == Other.Key && Command == Other.Command && ExpectedRosterRevision == Other.ExpectedRosterRevision
            && Ready == Other.Ready && AICount == Other.AICount && ExpectedResult == Other.ExpectedResult;
    }
    bool HasValidShape() const
    {
        if (!Key.Generation || !Key.RequestSequence || !ExpectedRosterRevision) { return false; }
        switch (Command)
        {
        case ELDSessionCommand::SetPracticeMode:
        case ELDSessionCommand::SetBrawlMode:
        case ELDSessionCommand::SetReady: return AICount == 0 && !ExpectedResult.IsValid();
        case ELDSessionCommand::SetAICount: return !Ready && AICount <= LDMatchLifecycle::MaxOpponents && !ExpectedResult.IsValid();
        case ELDSessionCommand::ReturnFromPractice:
        case ELDSessionCommand::StartMatch:
        case ELDSessionCommand::EndMatch: return !Ready && AICount == 0 && !ExpectedResult.IsValid();
        case ELDSessionCommand::ReturnToLobby: return !Ready && AICount == 0 && ExpectedResult.IsValid();
        case ELDSessionCommand::VoteRematch: return AICount == 0 && ExpectedResult.IsValid();
        case ELDSessionCommand::ExtendRematch: return !Ready && AICount == 0 && ExpectedResult.IsValid();
        default: return false;
        }
    }
};

USTRUCT()
struct FLDSessionReceipt
{
    GENERATED_BODY()
    UPROPERTY() FLDSessionCommandKey Key;
    UPROPERTY() ELDSessionOutcome Outcome = ELDSessionOutcome::Rejected;
    UPROPERTY() ELDSessionReject Reason = ELDSessionReject::InvalidRequest;
    UPROPERTY() ELDMatchPhase Phase = ELDMatchPhase::Faulted;
    UPROPERTY() uint64 RosterRevision = 0;
    UPROPERTY() FString Detail;
};

USTRUCT()
struct FLDLobbyMember
{
    GENERATED_BODY()
    UPROPERTY() FGuid ContenderId;
    UPROPERTY() FString Name;
    UPROPERTY() ELDContenderKind Kind = ELDContenderKind::Human;
    UPROPERTY() bool Host = false;
    UPROPERTY() bool Ready = false;
    // AI slots receive new identities on reset; this is their preceding result's identity, when retained.
    UPROPERTY() FGuid PreviousAIContender;
};

USTRUCT()
struct FLDLobbyView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() ELDMatchPhase Phase = ELDMatchPhase::Faulted;
    UPROPERTY() uint64 RosterRevision = 0;
    UPROPERTY() uint64 PublicRevision = 0;
    // Only in Lobby: identity of the completed result whose already-public summaries can be displayed.
    UPROPERTY() FGuid PreviousResultId;
    UPROPERTY() TArray<FLDLobbyMember> Members;
    UPROPERTY() uint8 AICount = 0;
    UPROPERTY() bool PracticeSelected = false;
    // 淫人王 plan v2: the ruleset the room's next start plays (Classic by default; PracticeSelected is Practice).
    UPROPERTY() ELDRuleset Ruleset = ELDRuleset::Classic;
    UPROPERTY() bool CanStart = false;
    UPROPERTY() FString StartBlocker;
    // Practice is available to the whole room; ordinary rooms expose the developer panel only in an opted-in development build.
    UPROPERTY() bool DevTestSession = false;
    UPROPERTY() bool bVFXDummyInfiniteHealth = false;
    UPROPERTY() bool DevContentReload = false;
    // Only in Results (App Spec §7): when the winner moment ends and the results page opens, in server world seconds
    // (AGameStateBase::GetServerWorldTimeSeconds; 0 when the match's content could not give it); the present connected
    // humans and those of them who voted 再来一局 (sorted).
    UPROPERTY() double WinnerMomentEndsAt = 0;
    UPROPERTY() uint8 RematchHumans = 0;
    UPROPERTY() TArray<FGuid> RematchVotes;
    // P4-B 柔性回房 (Results only): once at least half of RematchHumans voted, the server world second at which the room returns
    // by itself (0 while it does not count down), and the present humans who already asked 等我十秒 for this result (sorted).
    UPROPERTY() double RematchReturnAt = 0;
    UPROPERTY() TArray<FGuid> RematchExtended;
    // P4-B 候补席 (outside the Lobby): the chosen names of the late joiners waiting bodiless for the next match, in arrival order.
    // A name only, like a roster row: never a body, a build or a position.
    UPROPERTY() TArray<FString> Bench;
};

enum class ELDSessionWindowResult : uint8 { NewRequest, ExistingResult };
enum class ELDLobbyProjectionResult : uint8 { Accepted, Stale, Malformed };

struct FLDSeatDepartureNotice
{
    uint32 Generation = 0;
    uint8 Seat = 0;
    FString Name;
    bool bDisconnected = false;
    double ReceivedAt = 0.;
};

class LOCKDOWN_API FLDSessionRequestWindow
{
public:
    ELDSessionWindowResult Begin(const FLDSessionRequest& Request, FLDSessionReceipt& Receipt);
    bool Complete(const FLDSessionReceipt& Receipt);
    uint64 ProcessedThrough() const { return LastSequence; }
    bool IsPending() const { return Pending; }
private:
    bool Pending = false;
    uint64 LastSequence = 0;
    FLDSessionRequest LastRequest;
    FLDSessionReceipt LastReceipt;
    FLDSessionRequest ActiveRequest;
};

namespace LDMatchLifecycle
{
    // Whether a received phase byte names a current phase (not out of range, not the retired 2).
    inline bool IsKnownPhase(ELDMatchPhase Phase)
    { return uint8(Phase) <= uint8(ELDMatchPhase::Rest) && uint8(Phase) != 2; }
    LOCKDOWN_API bool AllocateGeneration(uint32& LastGeneration, uint32& Generation);
    LOCKDOWN_API bool AuthoritySecondsToNowMs(double Seconds, int64& Out, FString& Error);
    LOCKDOWN_API bool AuthoritySecondsToEventMs(double Seconds, int64& Out, FString& Error);
    LOCKDOWN_API bool AddDurationMs(int64 StartMs, int64 DurationMs, int64& Out, FString& Error);
    LOCKDOWN_API bool DeadlineFromSeconds(double StartSeconds, int64 DurationMs, int64& Out, FString& Error);
    LOCKDOWN_API ELDClockProjectionResult AcceptClockView(const FLDDemoClockView& Candidate,
        FLDDemoClockView& Latest, FString& Error);
    LOCKDOWN_API ELDLobbyProjectionResult AcceptLobbyView(const FLDLobbyView& Candidate, FLDLobbyView& Latest, FString& Error, bool bVFXTest = false);
    // The chosen display name travels as ?LDName= because the engine overwrites ?Name= with the online subsystem's
    // nickname. An absent name takes the explicit default; a present one must pass the shared local name rule.
    inline constexpr TCHAR DefaultContenderName[] = TEXT("玩家");
    LOCKDOWN_API bool ResolveContenderName(const FString& Options, FString& OutName, FString& Error);
    // The opponent AI's names (PO 2026-12-19, ai_only, 贴吧整活): 48 internet-meme figures of the last decade, each at most 6
    // characters (the result strip's short name) and passing the local name rule.
    LOCKDOWN_API TConstArrayView<const TCHAR*> OpponentAINamePool();
    // One name per AI slot: slot i starts at its own id's hash in the pool and takes the next name no human here and no earlier
    // slot holds, so the lobby and the match it starts (the same ids) agree, adding or removing an AI leaves the others' names,
    // and the fresh ids of the next lobby draw a new set. The VFX test room keeps 假人 1, 2, ...; a full pool falls back to
    // "AI 对手 N".
    LOCKDOWN_API TArray<FString> ResolveOpponentAINames(TConstArrayView<FGuid> AISlots, TConstArrayView<FString> HumanNames, bool bVFXTestMode);
}
