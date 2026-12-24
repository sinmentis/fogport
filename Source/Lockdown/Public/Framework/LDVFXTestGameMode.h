#pragma once

#include "Framework/LDGameMode.h"
#include "Framework/LDPracticeRoom.h"
#include "Development/LDGrowthProtocol.h"
#include "Navigation/LDOrderTypes.h"
#include "LDVFXTestGameMode.generated.h"

class APlayerStart;
class ALDPracticeRoomState;
struct FLDCombatBodyRef;

UCLASS()
class LOCKDOWN_API ALDVFXTestGameMode : public ALDGameMode
{
    GENERATED_BODY()

public:
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual void StartPlay() override;
    virtual void PostLogin(APlayerController* NewPlayer) override;
    virtual bool IsVFXTestMode() const override { return true; }
    virtual ELDRuleset GetRuleset() const override { return ELDRuleset::Practice; }

    static constexpr int64 DummyRespawnWaitMs = 3000;
    static bool IsTestWorld(const UWorld* World);
    static bool IsSpawnTag(FName Tag);
    static bool CollectStarts(UWorld* World, TArray<APlayerStart*>& Out, FString& Error);
    bool IsDummy(const FGuid& Id) const;
    const APlayerStart* SpawnFor(const FGuid& Id) const;
    bool HasInfiniteDummyHealth() const { return bInfiniteDummyHealth; }
    bool SetDummyInfiniteHealth(bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail);

    // ---- P4-C 后街练功场 (LDPracticeRoom.h): the strip's toggles, committed by ALDGrowthDirector inside the Transactions permit
    // (ELDDevTestOp SetPractice*). None when applied; otherwise nothing changed and Detail says why.
    // A 好友斗牛 death stands again where the body fell after this wait, full (the approved P4-C design).
    static constexpr int64 DuelRespawnWaitMs = LDPracticeRoom::DuelRespawnWaitMs;
    // ① The caller's combat price: Amount 0 无限连招 (unlimited skills), 8 / 16 the real cooldowns and momentum bar (the level
    // itself is set first by the growth reward path, a rebuild from the match start when it goes down).
    ELDGrowthReason SetPracticeBudget(const FGuid& Contender, int64 Amount, const FLDGameplayWritePermit& Permit, FString& Detail);
    // ② Room-wide sparring mode; an unavailable mode (LDPracticeRoom::IsSparringAvailable) is refused. 模拟持章冲圈 AI lays its
    // route first (refused, nothing changed, when the field has none); leaving it tears the route down.
    ELDGrowthReason SetPracticeSparring(int64 Mode, const FLDGameplayWritePermit& Permit, FString& Detail);
    // ③ 一键复原街区: every human's cooldown tracks ready (its unlimited setting kept) and LDPracticeRoom::OnBlockReset raised
    // for the breakable props; 好友斗牛 PK on or off.
    ELDGrowthReason ResetPracticeBlock(const FLDGameplayWritePermit& Permit, FString& Detail);
    ELDGrowthReason SetPracticeDuel(bool bOn, const FLDGameplayWritePermit& Permit, FString& Detail);
    ELDPracticeSparring GetSparring() const { return Sparring; }
    bool IsDuel() const { return bDuel; }
    uint32 GetBlockResets() const { return BlockResets; }
    // A human seat of this field (not one of its dummies).
    bool IsPracticeHuman(const FGuid& Id) const;
    // Read by the authority's combat, camp and life rules (the practice field only; every other mode never asks):
    // Source's effect may not reach Target (duel off, two different humans).
    bool IsolatesPracticeHit(const FGuid& Source, const FGuid& Target) const;
    // 木桩: the monster dummies take no hostile source.
    bool MonstersStandStill() const { return LDPracticeRoom::MonstersStandStill(Sparring); }
    // 好友斗牛: a dead human stands again where his body fell, after DuelRespawnWaitMs instead of OrdinaryMs.
    bool RespawnsInPlace(const FGuid& Id) const { return bDuel && IsPracticeHuman(Id); }
    int64 PracticeRespawnWaitMs(const FGuid& Id, int64 OrdinaryMs) const { return LDPracticeRoom::RespawnWaitMs(bDuel, IsPracticeHuman(Id), OrdinaryMs); }
    // 模拟持章冲圈 AI (authority): the loop of the current route (inactive outside the mode). Its runner is the field's last
    // dummy seat, a registered AI contender whose body walks through its own adapter's navigation entry.
    const FLDPracticeRunnerLoop& GetRunnerLoop() const { return RunnerLoop; }
    const FLDPracticeCourse& GetCourse() const { return Course; }
    // The runner carrying the badge is a sandbox carrier: the final's 掏兜 and unheld stun reach him.
    virtual bool IsSandboxCarrier(const FGuid& Contender) const override;
    virtual void NoteSandboxStun(const FGuid& Contender) override;
    // How often the authority steps the loop and steers the runner, and how long a refused or ended walk waits before it is
    // sent again (engineering cadences, not gameplay terms).
    static constexpr float RunnerStepSeconds = .1f;
    static constexpr int64 RunnerOrderRetryMs = 500;

private:
    void PublishRoomState();
    // 模拟持章冲圈 AI: lays the route (start point at the runner's own seat, the ring on the flat street) and starts the loop.
    bool BeginRunner(FString& Detail);
    // Ends the loop, sends the runner back to its seat and hides the ring and the badge.
    void EndRunner();
    void TickRunner();
    // 练功场的地盘与交章圈: laid once when the field starts, near the first player's seat. A field without room for them keeps
    // working without (LD_PRACTICE_COURSE_REFUSED).
    void BeginCourse();
    void TickCourse();
    bool PlanCourse(double TurfRadiusCm, double DeliveryRadiusCm, FVector& OutTurf, FVector& OutDelivery, FString& Error) const;
    FLDPracticeCourse Course;
    FTimerHandle CourseTimer;
    bool PlanRunnerRoute(const FGuid& Runner, double RingRadiusCm, FVector& OutStart, FVector& OutRing, FName& OutSurface,
        FString& Error) const;
    // Walks the runner's living body to Goal through its controller's navigation (the same server entry the opponent AI uses);
    // nothing is sent while a walk to that goal is under way or the body stands within ReachCm of it.
    void SteerRunner(const FGuid& Runner, const FLDCombatBodyRef& Body, const FVector& FootCm, const FVector& Goal, double ReachCm,
        int64 NowMs);
    FLDPracticeRunnerLoop RunnerLoop;
    FTimerHandle RunnerTimer;
    FName RunnerSurface;
    uint32 RunnerSerial = 0;
    FLDMoveIdentity RunnerOrder;
    FVector RunnerGoalCm = FVector::ZeroVector;
    bool bRunnerOrdered = false;
    int64 RunnerOrderAtMs = 0;
    // An unheld stun landed on the runner since the last step (NoteSandboxStun).
    bool bRunnerStunned = false;
    UPROPERTY() TObjectPtr<ALDPracticeRoomState> RoomState;
    ELDPracticeSparring Sparring = ELDPracticeSparring::MonstersFightBack;
    bool bDuel = false;
    uint32 BlockResets = 0;
    void TryStartTest();
    TArray<TWeakObjectPtr<APlayerStart>> Starts;
    FTimerHandle ArrivalTimer;
    int32 ExpectedPlayers = 1;
    bool bWorldReady = false;
    bool bInfiniteDummyHealth = false;
};
