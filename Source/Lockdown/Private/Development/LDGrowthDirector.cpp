#include "Development/LDGrowthDirector.h"
#include "Framework/LDFieldRewardEvents.h"
#include "UI/LDTerms.h"
#include "Core/LDLog.h"

#include "Combat/LDAssistRules.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDBreakoutPresets.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDProgressionRules.h"
#include "Engine/World.h"
#include "Evaluation/LDEvaluationSeeds.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Serialization/MemoryWriter.h"
#include "World/LDCampDirector.h"

THIRD_PARTY_INCLUDES_START
#include <openssl/sha.h>
THIRD_PARTY_INCLUDES_END

namespace
{
constexpr int32 GrowthRewardWindow = 64;

#if WITH_DEV_AUTOMATION_TESTS
bool GrowthEvaluationAI(const FLDEvaluationSeeds* Seeds, const FGuid& Contender)
{
    if (!Seeds || !Contender.IsValid()) { return false; }
    for (const FGuid& Id : Seeds->AIContenders)
    {
        if (Id == Contender) { return true; }
    }
    return false;
}
#endif

void GrowthWriteVictim(FMemoryWriter& Writer, const FLDVictimKey& Victim)
{
    uint8 Kind = uint8(Victim.Kind);
    FGuid Entity = Victim.EntityId;
    uint32 Life = Victim.Life;
    Writer << Kind << Entity << Life;
}

// Every field of the immutable committed fact; a different fact under the same DeathKey conflicts.
void GrowthDeathFactBytes(const FLDCommittedDeath& Death, TArray<uint8>& Out)
{
    Out.Reset();
    FMemoryWriter Writer(Out);
    FString Tag = TEXT("death-reward");
    FGuid LedgerMatch = Death.Key.LedgerMatch;
    Writer << Tag << LedgerMatch;
    GrowthWriteVictim(Writer, Death.Key.Victim);
    GrowthWriteVictim(Writer, Death.VictimBody.Victim);
    FGuid VictimBody = Death.VictimBody.BodyIdentity;
    FGuid VictimContender = Death.VictimContender;
    FGuid FatalEffect = Death.FatalEffectId;
    FGuid CreditOwner = Death.CreditOwner;
    uint8 SourceKind = uint8(Death.ReleasedSource.Kind);
    FString SourceDefinition = Death.ReleasedSource.DefinitionId.ToString();
    Writer << VictimBody << VictimContender << FatalEffect << CreditOwner << SourceKind << SourceDefinition;
    GrowthWriteVictim(Writer, Death.SourceBodyAtRelease.Victim);
    FGuid SourceBody = Death.SourceBodyAtRelease.BodyIdentity;
    FString RewardDefinition = Death.RewardBasis.RewardDefinitionId.ToString();
    uint8 VictimLevel = Death.RewardBasis.VictimLevelAtDeath;
    uint8 CampStage = Death.RewardBasis.CampStageAtDeath;
    uint64 VictimBuild = Death.RewardBasis.VictimBuildRevisionAtDeath;
    uint8 Eligible = Death.RewardBasis.bCreditOwnerEligibleAtDeath ? 1 : 0;
    uint8 NoRewardReason = uint8(Death.RewardBasis.NoRewardReason);
    uint8 Cause = uint8(Death.Cause);
    double OccurredAtSeconds = Death.OccurredAtSeconds;
    int64 OccurredAtMs = Death.OccurredAtMs;
    // P6: the camp affix and the dealer flag at death change the reward, so they are part of the fact.
    uint8 CampAffix = Death.RewardBasis.CampAffixAtDeath;
    uint8 Peddler = Death.RewardBasis.bPeddlerAtDeath ? 1 : 0;
    Writer << SourceBody << RewardDefinition << VictimLevel << CampStage << VictimBuild << Eligible << NoRewardReason << Cause
        << OccurredAtSeconds << OccurredAtMs << CampAffix << Peddler;
    int32 AssisterCount = Death.Assisters.Num();
    Writer << AssisterCount;
    for (FGuid Assister : Death.Assisters)
    {
        Writer << Assister;
    }
}

ELDGrowthReason GrowthNoRewardReason(ELDNoRewardReason Reason)
{
    switch (Reason)
    {
    case ELDNoRewardReason::NoOwner: return ELDGrowthReason::NoRewardNoOwner;
    case ELDNoRewardReason::SelfInflicted: return ELDGrowthReason::NoRewardSelf;
    case ELDNoRewardReason::OwnerLeft: return ELDGrowthReason::NoRewardOwnerLeft;
    default: return ELDGrowthReason::DataInvalid;
    }
}

ELDRewardOutcome GrowthCombatOutcome(ELDCombatPrepareError Error, ELDGrowthReason& Reason)
{
    switch (Error)
    {
    case ELDCombatPrepareError::CapacityExceeded:
        Reason = ELDGrowthReason::CapacityExceeded;
        return ELDRewardOutcome::RetryableNotCommitted;
    case ELDCombatPrepareError::NumericUnderflow:
        Reason = ELDGrowthReason::NumericUnderflow;
        return ELDRewardOutcome::PermanentlyRejected;
    case ELDCombatPrepareError::NumericDomain:
        Reason = ELDGrowthReason::NumericDomain;
        return ELDRewardOutcome::PermanentlyRejected;
    case ELDCombatPrepareError::StaleBuild:
        Reason = ELDGrowthReason::BuildStale;
        return ELDRewardOutcome::PermanentlyRejected;
    case ELDCombatPrepareError::UnknownContender:
        Reason = ELDGrowthReason::NotContender;
        return ELDRewardOutcome::PermanentlyRejected;
    case ELDCombatPrepareError::NotAuthority:
    case ELDCombatPrepareError::StaleMatch:
        Reason = ELDGrowthReason::NotAuthority;
        return ELDRewardOutcome::PermanentlyRejected;
    default:
        Reason = ELDGrowthReason::DataInvalid;
        return ELDRewardOutcome::PermanentlyRejected;
    }
}

bool GrowthIsFault(uint16 Reason)
{
    return LDGrowthWire::Reason(Reason) == ELDGrowthReason::AuthorityFault;
}
}

bool ALDGrowthDirector::ReadDevRequestCursor(const FGuid& ContenderId,uint64& Next,uint64& Pending,FString& Error) const
{
    Next=1;Pending=0;
    if(const FDevTestRecord* Record=DevTests.Find(ContenderId))
    {
        if(Record->Stream.GetFinalizedThrough()==MAX_uint64)
        {Error=TEXT("Reconnect DEV cursor exhausted its sequence.");return false;}
        Next=Record->Stream.GetFinalizedThrough()+1;
        Pending=Record->Stream.PendingRequestId();
    }
    Error.Reset();return true;
}

ALDGrowthDirector::ALDGrowthDirector()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
}

ALDGameMode* ALDGrowthDirector::Mode() const
{
    UWorld* World = GetWorld();
    return World ? World->GetAuthGameMode<ALDGameMode>() : nullptr;
}

void ALDGrowthDirector::Terms(const TArray<uint8>& Canonical, uint8 (&Out)[32])
{
    verifyf(SHA256(Canonical.GetData(), size_t(Canonical.Num()), Out) != nullptr, TEXT("SHA-256 of a growth business record failed."));
}

bool ALDGrowthDirector::SpawnDomain(ALDGameMode& InMode, const FActorSpawnParameters& Spawn, FString& Error)
{
    if (InMode.Growth || InMode.Development)
    {
        Error = TEXT("The growth domain already exists for this authority core.");
        return false;
    }
    UWorld* World = InMode.GetWorld();
    InMode.Growth = World->SpawnActor<ALDGrowthDirector>(Spawn);
    InMode.Development = World->SpawnActor<ALDDevelopmentDirector>(Spawn);
    if (!InMode.Growth || !InMode.Development)
    {
        RetireDomain(InMode);
        Error = TEXT("The growth or development director could not be created.");
        return false;
    }
    return true;
}

void ALDGrowthDirector::RetireDomain(ALDGameMode& InMode)
{
    if (InMode.Development) { InMode.Development->Destroy(); InMode.Development = nullptr; }
    if (InMode.Growth) { InMode.Growth->Destroy(); InMode.Growth = nullptr; }
}

bool ALDGrowthDirector::BeginMatch(ALDGameMode& InMode, const FLDMatchContext& InMatch, const TArray<FGuid>& InRoster, FString& Error)
{
    Error.Reset();
    if (!InMatch.IsValid() || InMatch != InMode.GetMatchContext() || InRoster.IsEmpty())
    {
        Error = TEXT("Growth initialization needs the current match and its locked roster.");
        return false;
    }
    if (!InMode.Development)
    {
        Error = TEXT("Growth initialization requires the spawned development director.");
        return false;
    }
    TSharedPtr<const FLDDemoContentSnapshot> Loaded;
    if (!LDDemoEntry::LoadRuntimeContent(Loaded, Error) || !Loaded)
    {
        if (Error.IsEmpty()) { Error = TEXT("The approved Demo catalog is unavailable for growth."); }
        return false;
    }
    if (!InMode.Development->BeginMatch(InMatch, InRoster, Loaded, Error))
    {
        return false;
    }
    Match = InMatch;
    Content = Loaded;
    Roster = InRoster;
    ArrivalCounter = 0;
    Dirty = TSet<FGuid>(InRoster);
    PublishRevisions.Reset();
    ResolvedLifeThrough.Reset();
    RecentRewards.Reset();
    PaidEvents.Reset();
    DevTests.Reset();
#if WITH_DEV_AUTOMATION_TESTS
    DevGrants.Reset();
    if (LDDevGrowthFixture::IsSwitchPresent())
    {
        UE_LOG(LogLDGrowth, Warning, TEXT("LD_DEV_FIXTURE_ACTIVE -LDDevGrowthFixture: generation=%u accepts DevQueueOffer and DevGrantReward on this authority"),
            Match.Generation);
    }
#endif
    return true;
}

void ALDGrowthDirector::RecordReward(const FLDRewardReceipt& Receipt)
{
    ResolvedLifeThrough.Add(TPair<uint8, FGuid>(uint8(Receipt.Key.Victim.Kind), Receipt.Key.Victim.EntityId), Receipt.Key.Victim.Life);
    if (RecentRewards.Num() == GrowthRewardWindow)
    {
        RecentRewards.RemoveAt(0, 1, EAllowShrinking::No);
    }
    RecentRewards.Add(Receipt);
}

FLDRewardReceipt ALDGrowthDirector::CommitDeathReward(const FLDCommittedDeath& Death, const FLDGameplayWritePermit& Permit)
{
    FLDRewardReceipt Receipt;
    Receipt.Key = Death.Key;
    TArray<uint8> FactBytes;
    GrowthDeathFactBytes(Death, FactBytes);
    Terms(FactBytes, Receipt.Fingerprint);
    auto Finish = [&Receipt](ELDRewardOutcome Outcome, ELDGrowthReason Reason)
    {
        Receipt.Outcome = Outcome;
        Receipt.Reason = Reason;
        return Receipt;
    };

    ALDGameMode* M = Mode();
    if (!M || !M->Development || !M->Combat || !Content
        || M->ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None
        || Permit.GetBoundary().Match != Match)
    {
        return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::NotAuthority);
    }
    if (!Death.Key.IsValid() || Death.Key.LedgerMatch != Match.LedgerMatch)
    {
        return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::OldMatch);
    }
    const TPair<uint8, FGuid> Victim(uint8(Death.Key.Victim.Kind), Death.Key.Victim.EntityId);
    if (const uint32* Through = ResolvedLifeThrough.Find(Victim); Through && Death.Key.Victim.Life <= *Through)
    {
        const FLDRewardReceipt* Previous = RecentRewards.FindByPredicate(
            [&](const FLDRewardReceipt& Row) { return Row.Key == Death.Key; });
        if (!Previous)
        {
            return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::StaleDeath);
        }
        if (FMemory::Memcmp(Previous->Fingerprint, Receipt.Fingerprint, sizeof(Receipt.Fingerprint)) != 0)
        {
            return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::DeathConflict);
        }
        return *Previous;
    }

    const FLDRewardBasis& Basis = Death.RewardBasis;
    const bool bContenderVictim = Death.Key.Victim.Kind == ELDVictimKind::Contender;
    if (!Basis.bCreditOwnerEligibleAtDeath || !Death.CreditOwner.IsValid())
    {
        // A locked fact without an eligible owner is a handled death with no payout, never a later retry.
        if (Basis.bCreditOwnerEligibleAtDeath || Basis.NoRewardReason == ELDNoRewardReason::None || !Death.Assisters.IsEmpty())
        {
            return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::DataInvalid);
        }
        Receipt.Recipient = Death.CreditOwner;
        Finish(ELDRewardOutcome::NoReward, GrowthNoRewardReason(Basis.NoRewardReason));
        RecordReward(Receipt);
        return Receipt;
    }
    const FGuid Recipient = Death.CreditOwner;
    if (Basis.NoRewardReason != ELDNoRewardReason::None || !M->Development->FindBuild(Recipient)
        || !M->Development->FindProgression(Recipient)
        || (bContenderVictim && (Recipient == Death.VictimContender || Recipient == Death.Key.Victim.EntityId)))
    {
        return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::DataInvalid);
    }
    // Assisters exist only for a contender victim: distinct contenders of this match other than the killer and victim.
    for (int32 Index = 0; Index < Death.Assisters.Num(); ++Index)
    {
        const FGuid& Assister = Death.Assisters[Index];
        if (!bContenderVictim || !Assister.IsValid() || Assister == Recipient || Assister == Death.Key.Victim.EntityId
            || (Index > 0 && !(Death.Assisters[Index - 1] < Assister))
            || !M->Development->FindProgression(Assister))
        {
            return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::DataInvalid);
        }
    }

    LDProgression::FRewardAmounts Amounts;
    // App Spec §8: the test field's monster dummies are for watching; their deaths pay nothing. P4-C: neither does a practice
    // room human's 好友斗牛 death, so the L8 / L16 check keeps the level the strip set.
    const auto* PracticeMode = Cast<ALDVFXTestGameMode>(M);
    if ((!bContenderVictim && M->IsVFXTestMode())
        || (bContenderVictim && PracticeMode && PracticeMode->IsPracticeHuman(Death.VictimContender))
        // 淫人王 plan v2: every contender stays at BRAWL.Level all match; a KO pays nothing but the duel.
        || M->IsBrawlMode())
    {
        Receipt.Recipient = Recipient;
        Finish(ELDRewardOutcome::NoReward, ELDGrowthReason::PhaseClosed);
        RecordReward(Receipt);
        return Receipt;
    }
    const ELDGrowthReason AmountReason = bContenderVictim
        ? (Basis.RewardDefinitionId == FName(*Content->Get().Character.Id)
            ? LDProgression::ContenderKillReward(Content->Get().Parameters, uint8(Content->Get().Progression.MaxLevel),
                Basis.VictimLevelAtDeath, Amounts)
            : ELDGrowthReason::DataInvalid)
        : LDProgression::MonsterKillReward(*Content, Basis.RewardDefinitionId, Basis.CampStageAtDeath, Amounts);
    if (AmountReason != ELDGrowthReason::None)
    {
        return Finish(ELDRewardOutcome::PermanentlyRejected, AmountReason);
    }
    // REWARD.LevelGapXP: a kill below the killer's level is worth less, one above it more; assists share the scaled XP.
    if (bContenderVictim)
    {
        const ELDGrowthReason GapReason = LDProgression::LevelGapXP(Content->Get().Parameters, Amounts.XP,
            M->Development->FindBuild(Recipient)->Level, Basis.VictimLevelAtDeath, Amounts.XP);
        if (GapReason != ELDGrowthReason::None)
        {
            return Finish(ELDRewardOutcome::PermanentlyRejected, GapReason);
        }
    }
    // Spec §11.2 team building scales a monster's XP (rounded down).
    if (!bContenderVictim)
    {
        const auto& P = Content->Get().Parameters;
        int64 Bp = 10000;
        if (ELDCampAffix(Basis.CampAffixAtDeath) == ELDCampAffix::Teambuild) { Bp = Bp * P.Affix.TeambuildXPScaleBp / 10000; }
        if (Bp != 10000)
        {
            if (Amounts.XP > MAX_int64 / Bp) { return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::ArithmeticOverflow); }
            Amounts.XP = Amounts.XP * Bp / 10000;
        }
    }

    if (M->GetTimeline().GetStage() == ELDMatchStage::FinalField)
    {
        // The final field pays a contender kill to everyone who took part in it: the killer and every assister below the top
        // level take their REWARD.AssistXPRatio XP share (with the catch-up XP), so they still level in the final; one at the
        // top level takes attribute points instead, SHOWDOWN.KillPoints for the killer and REWARD.AssistPoints for an
        // assister (never the field's per-segment kill points: the share has no PvPKillSegment). The killer then heals and
        // gains momentum. A monster kill pays nothing here.
        int64 ShowdownPoints = 0;
        bool bPaid = false;
        if (bContenderVictim)
        {
            const auto& P = Content->Get().Parameters;
            FLDAssistRewardShares FinalSplit;
            if (!LDAssist::ContenderKillShares(Amounts.XP, Death.Assisters.Num(), P.AssistXPRatioBp, FinalSplit))
            {
                return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::ArithmeticOverflow);
            }
            const uint8 MaxLevel = uint8(Content->Get().Progression.MaxLevel);
            TArray<FRewardShare> FinalShares;
            const auto AddShare = [&](const FGuid& Who, int64 XP, int64 TopPoints)
            {
                const FLDGrowthBuild* Build = M->Development->FindBuild(Who);
                FRewardShare& Share = FinalShares.AddDefaulted_GetRef();
                Share.Recipient = Who;
                Share.bShowdownKill = true;
                if (Build && Build->Level >= MaxLevel) { Share.BonusStatPoints = FMath::Max<int64>(TopPoints, 0); }
                else
                {
                    Share.Amounts.XP = FMath::Max<int64>(XP, 0);
                    Share.bCatchup = true;
                }
                bPaid |= Share.BonusStatPoints > 0 || Share.Amounts.XP > 0;
                return Share.BonusStatPoints;
            };
            ShowdownPoints = AddShare(Recipient, FinalSplit.KillerXP, P.ShowdownKillPoints);
            for (const FGuid& Assister : Death.Assisters) { AddShare(Assister, FinalSplit.AssisterXP, P.AssistPoints); }
            if (bPaid)
            {
                ELDGrowthReason FinalReason = ELDGrowthReason::None;
                const ELDRewardOutcome FinalOutcome = CommitRewardShares(FinalShares, TEXT("death"), Permit, Receipt, FinalReason,
                    FString::Printf(TEXT("victim=%s victim_life=%u victim_kind=contender showdown_points=%lld"),
                        *LDLog::Id(Death.Key.Victim.EntityId), Death.Key.Victim.Life, ShowdownPoints));
                if (FinalOutcome != ELDRewardOutcome::Granted)
                {
                    return Finish(FinalOutcome, FinalReason);
                }
            }
        }
        if (bContenderVictim)
        {
            FLDContenderLifeRead KillerLife;
            FString LifeError, RecoverError;
            const auto& P = Content->Get().Parameters;
            if (M->ReadContenderLife(M->GetMatchContext(), Recipient, KillerLife, LifeError)
                && !M->Combat->RecoverContender(KillerLife.Body, 0, P.ShowdownKillHealMaxHPBp, P.ShowdownKillMomentumP2, Permit, RecoverError))
            {
                UE_LOG(LogLDGrowth, Error, TEXT("LD_FINAL_KILL_RECOVERY_FAULT killer=%s: %s"), *LDLog::Id(Recipient), *RecoverError);
            }
        }
        Receipt.Recipient = Recipient;
        if (bPaid) { Finish(ELDRewardOutcome::Granted, ELDGrowthReason::None); }
        else { Finish(ELDRewardOutcome::NoReward, ELDGrowthReason::PhaseClosed); }
        RecordReward(Receipt);
        return Receipt;
    }

    // Contender kill: the killer and the assisters split the scaled XP by REWARD.AssistXPRatio; each assister also gets
    // REWARD.AssistPoints, the killer one point for each of the segment's first REWARD.KillPointsPerSegment kills; shutting
    // down a trending Leader adds REWARD.BountyXP, REWARD.BountyPoints and a bounty card offer.
    FLDAssistRewardShares Split;
    if (bContenderVictim
        ? !LDAssist::ContenderKillShares(Amounts.XP, Death.Assisters.Num(), Content->Get().Parameters.AssistXPRatioBp, Split)
        : !LDAssist::SplitKillReward(Amounts.XP, Death.Assisters.Num(), Split))
    {
        return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::ArithmeticOverflow);
    }
    const bool bLeaderShutdown = bContenderVictim && M->IsBountyDeath(Death.Key);
    if (bLeaderShutdown)
    {
        if (Split.KillerXP > MAX_int64 - Content->Get().Parameters.BountyXP)
        { return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::ArithmeticOverflow); }
        Split.KillerXP += Content->Get().Parameters.BountyXP;
    }
    TArray<FRewardShare> Shares;
    FRewardShare& Killer = Shares.AddDefaulted_GetRef();
    Killer.Recipient = Recipient;
    Killer.Amounts.XP = Split.KillerXP;
    if (bContenderVictim)
    {
        Killer.PvPKillSegment = int32(M->GetTimeline().GetFieldSegment());
        if (bLeaderShutdown)
        {
            // Phase 2D: the trending victim's saved bounty pool, clamped to REWARD.BountyPoints..BountyMaxPoints.
            Killer.BonusStatPoints += M->BountyPointsOf(Death.Key);
        }
    }
    for (const FGuid& Assister : Death.Assisters)
    {
        FRewardShare& Share = Shares.AddDefaulted_GetRef();
        Share.Recipient = Assister;
        Share.Amounts.XP = Split.AssisterXP;
        if (bContenderVictim)
        {
            Share.BonusStatPoints = Content->Get().Parameters.AssistPoints;
            // Phase 2D: an assist within the last REWARD.BountyAssistWindowSec of a trending contender's life shares the bounty;
            // Review1-C: its XP too, REWARD.BountyAssistXPPerPoint per point of the victim's pool.
            if (bLeaderShutdown && Death.BountyAssisters.Contains(Assister))
            {
                Share.BonusStatPoints += Content->Get().Parameters.BountyAssistPoints;
                const int64 PoolXP = M->BountyPointsOf(Death.Key) * Content->Get().Parameters.BountyAssistXPPerPoint;
                if (PoolXP < 0 || Share.Amounts.XP > MAX_int64 - PoolXP)
                { return Finish(ELDRewardOutcome::PermanentlyRejected, ELDGrowthReason::ArithmeticOverflow); }
                Share.Amounts.XP += PoolXP;
            }
        }
    }
    if (!bContenderVictim)
    {
        Shares[0].bCatchup = true;
    }
    if (bLeaderShutdown)
    {
        UE_LOG(LogLDGrowth, Display, TEXT("LD_LEADER_SHUTDOWN killer=%s victim=%s bonus_xp=%lld bonus_points=%lld bounty_assists=%d assist_points=%lld assist_xp=%lld"),
            *LDLog::Id(Recipient), *LDLog::Id(Death.Key.Victim.EntityId), Content->Get().Parameters.BountyXP,
            M->BountyPointsOf(Death.Key), Death.BountyAssisters.Num(), Content->Get().Parameters.BountyAssistPoints,
            M->BountyPointsOf(Death.Key) * Content->Get().Parameters.BountyAssistXPPerPoint);
    }
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const TCHAR* VictimKind = bContenderVictim ? TEXT("contender")
        : Basis.RewardDefinitionId == FName(*Content->Get().Boss.Id) ? TEXT("boss") : Basis.bPeddlerAtDeath ? TEXT("peddler") : TEXT("camp");
    const FString Detail = FString::Printf(TEXT("victim=%s victim_life=%u victim_kind=%s"), *LDLog::Id(Death.Key.Victim.EntityId),
        Death.Key.Victim.Life, VictimKind);
    const ELDRewardOutcome Outcome = CommitRewardShares(Shares, TEXT("death"), Permit, Receipt, Reason, Detail);
    if (Outcome != ELDRewardOutcome::Granted)
    {
        return Finish(Outcome, Reason);
    }
    // A contender kill may drop an element build-card offer (ELEMENT.KillDropChance); the bounty killer also picks one of
    // REWARD.BountyCardOffer cards.
    if (bContenderVictim)
    {
        FString KillError;
        const uint64 DeathHash = HashCombine(GetTypeHash(Death.Key.Victim.EntityId), Death.Key.Victim.Life);
        if (!M->Development->RollElementDrop(Recipient, Content->Get().Parameters.ElementDrop.KillChanceBp, 0x4B494C4C00000000ull ^ DeathHash,
            TEXT("contender_kill"), Permit, KillError))
        {
            UE_LOG(LogLDGrowth, Error, TEXT("LD_ELEMENT_DROP_FAULT victim=%s: %s"), *LDLog::Id(Death.Key.Victim.EntityId), *KillError);
        }
        if (M->IsBountyDeath(Death.Key)
            && !M->PayFieldReward(Recipient, LDFieldRewardEvent::Bounty, DeathHash | 1ull, 0, ELDFieldRewardKind::BountyOffer, Permit, KillError))
        {
            UE_LOG(LogLDGrowth, Error, TEXT("LD_BOUNTY_OFFER_FAULT victim=%s: %s"), *LDLog::Id(Death.Key.Victim.EntityId), *KillError);
        }
        // Phase 2D: every bounty assister still standing also refills its momentum bar (满劲).
        if (M->IsBountyDeath(Death.Key))
        {
            for (const FGuid& Assister : Death.BountyAssisters)
            {
                FLDContenderLifeRead AssisterLife;
                FString LifeError, RecoverError;
                if (M->ReadContenderLife(M->GetMatchContext(), Assister, AssisterLife, LifeError) && AssisterLife.Phase == ELDLifePhase::Alive
                    && !M->Combat->RecoverContender(AssisterLife.Body, 0, 0, Content->Get().Parameters.Momentum.MaxP2, Permit, RecoverError))
                {
                    UE_LOG(LogLDGrowth, Error, TEXT("LD_BOUNTY_ASSIST_MOMENTUM_FAULT assister=%s: %s"), *LDLog::Id(Assister), *RecoverError);
                }
            }
        }
        // The drops above add offers to the killer's progression: the receipt names the revision the whole death committed.
        if (const FLDProgressionState* Committed = M->Development->FindProgression(Recipient))
        {
            Receipt.Revisions.ProgressionRevision = Committed->Revision;
        }
        if (const FLDGrowthBuild* Committed = M->Development->FindBuild(Recipient))
        {
            Receipt.Revisions.BuildRevision = Committed->Revision;
        }
    }
    Finish(ELDRewardOutcome::Granted, ELDGrowthReason::None);
    RecordReward(Receipt);
    return Receipt;
}

ELDRewardOutcome ALDGrowthDirector::CommitFieldReward(const FGuid& Recipient, FName Event, uint64 Serial, int64 XP,
    ELDFieldRewardKind Kind, const FLDGameplayWritePermit& Permit, FLDRewardReceipt& Receipt, ELDGrowthReason& Reason, int32 PointScale,
    int32 FieldSegment)
{
    Reason = ELDGrowthReason::None;
    const bool bKnownKind = uint8(Kind) <= uint8(ELDFieldRewardKind::Last);
    if (!Recipient.IsValid() || Event.IsNone() || !Serial || XP < 0 || !bKnownKind || PointScale < 1
        || (Kind == ELDFieldRewardKind::None && XP == 0))
    {
        Reason = ELDGrowthReason::DataInvalid;
        return ELDRewardOutcome::PermanentlyRejected;
    }
    // The business identity is the event alone, so each event pays once whoever claims it.
    const TPair<FName, uint64> Key(Event, Serial);
    if (PaidEvents.Contains(Key))
    {
        Reason = ELDGrowthReason::FieldRewardDuplicate;
        return ELDRewardOutcome::PermanentlyRejected;
    }
    TArray<FRewardShare> Shares;
    FRewardShare& Share = Shares.AddDefaulted_GetRef();
    Share.Recipient = Recipient;
    Share.Amounts.XP = XP;
    Share.FieldKind = Kind;
    Share.FieldPointScale = PointScale;
    Share.FieldSegment = FieldSegment;
    Share.Event = Event;
    Share.Serial = Serial;
    Share.bCatchup = true;
    const ELDRewardOutcome Outcome = CommitRewardShares(Shares, TEXT("map_event"), Permit, Receipt, Reason,
        FString::Printf(TEXT("event=%s serial=%llu"), *Event.ToString(), Serial));
    if (Outcome == ELDRewardOutcome::Granted)
    {
        PaidEvents.Add(Key);
        UE_LOG(LogLDGrowth, Log, TEXT("LD_FIELD_REWARD t=%lld contender=%s event=%s serial=%llu xp=%lld result=%s points=%lld"),
            Permit.GetBoundary().AtMs, *LDLog::Id(Recipient), *Event.ToString(), Serial, Receipt.XPDelta,
            *LDLog::EnumName(Receipt.FieldResult), Receipt.FieldPoints);
    }
    return Outcome;
}

bool ALDGrowthDirector::GrantShowdownLevelFloor(const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !Content)
    {
        Error = TEXT("The final level floor needs the growth domain.");
        return false;
    }
    const FLDDemoProgressionDefinition& Progression = Content->Get().Progression;
    int32 MaxContenderLevel = 1;
    for (const FGuid& Id : Roster)
    {
        if (const FLDGrowthBuild* Build = M->Development->FindBuild(Id)) { MaxContenderLevel = FMath::Max<int32>(MaxContenderLevel, Build->Level); }
    }
    const int32 FloorLevel = LDProgression::ShowdownFloorLevel(Progression, MaxContenderLevel);
    for (const FGuid& Id : Roster)
    {
        if (!M->IsOpponentAI(Id)) { continue; }
        const FLDGrowthBuild* Build = M->Development->FindBuild(Id);
        const FLDProgressionState* State = M->Development->FindProgression(Id);
        if (!Build || !State) { continue; }
        const int64 TopUp = LDProgression::FloorTopUpXP(Progression, FloorLevel, Build->Level, State->CumulativeXP);
        if (TopUp <= 0) { continue; }
        const uint8 LevelBefore = Build->Level;
        TArray<FRewardShare> Shares;
        FRewardShare& Share = Shares.AddDefaulted_GetRef();
        Share.Recipient = Id;
        Share.Amounts.XP = TopUp;
        Share.bShowdownFloor = true;
        FLDRewardReceipt Receipt;
        ELDGrowthReason Reason = ELDGrowthReason::None;
        const ELDRewardOutcome Outcome = CommitRewardShares(Shares, TEXT("showdown_floor"), Permit, Receipt, Reason,
            FString::Printf(TEXT("floor_level=%d max_level=%d"), FloorLevel, MaxContenderLevel));
        UE_LOG(LogLDGrowth, Display, TEXT("LD_SHOWDOWN_LEVEL_FLOOR t=%lld contender=%s level=%u->%u floor=%d max=%d xp=%lld outcome=%u reason=%s"),
            Permit.GetBoundary().AtMs, *LDLog::Id(Id), uint32(LevelBefore), uint32(Receipt.LevelAfter), FloorLevel, MaxContenderLevel,
            TopUp, uint32(Outcome), LDGrowthWire::ReasonName(Reason));
    }
    return true;
}

ELDRewardOutcome ALDGrowthDirector::CommitRewardParts(const FGuid& Recipient, int64 XP, const TCHAR* Cause,
    const FLDGameplayWritePermit& Permit, FLDRewardReceipt& Receipt, ELDGrowthReason& Reason, const FString& LogDetail)
{
    TArray<FRewardShare> Shares;
    FRewardShare& Share = Shares.AddDefaulted_GetRef();
    Share.Recipient = Recipient;
    Share.Amounts.XP = XP;
    return CommitRewardShares(Shares, Cause, Permit, Receipt, Reason, LogDetail);
}

ELDRewardOutcome ALDGrowthDirector::CommitRewardShares(const TArray<FRewardShare>& InShares, const TCHAR* Cause,
    const FLDGameplayWritePermit& Permit, FLDRewardReceipt& Receipt, ELDGrowthReason& Reason, const FString& LogDetail)
{
    Reason = ELDGrowthReason::None;
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !M->Combat)
    {
        Reason = ELDGrowthReason::AuthorityFault;
        return ELDRewardOutcome::PermanentlyRejected;
    }
    // AI.XPBonus: every gameplay XP part an opponent AI receives grows by this share (floored), before it is prepared and
    // logged. Synthetic dev_fixture grants stay exact. Review1-C 温和逆风追赶: a catch-up share (own camp kill or map event)
    // of a contender far below the median level also grows by LDProgression::CatchupXPBp of its base XP; XP only, the
    // share's points and offers stay as they are.
    TArray<FRewardShare> Shares = InShares;
    TArray<int64> CatchupXP;
    CatchupXP.SetNumZeroed(Shares.Num());
    if (Content && FCString::Strcmp(Cause, TEXT("dev_fixture")) != 0 && FCString::Strcmp(Cause, TEXT("showdown_floor")) != 0)
    {
        const int64 BonusBp = Content->Get().Parameters.AI.XPBonusBp;
        const auto Part = [](int64 XP, int64 Bp) { return XP / 10000 * Bp + XP % 10000 * Bp / 10000; };
        for (int32 Index = 0; Index < Shares.Num(); ++Index)
        {
            FRewardShare& Share = Shares[Index];
            if (Share.Amounts.XP <= 0) { continue; }
            const int64 Base = Share.Amounts.XP;
            const int64 Bonus = BonusBp > 0 && M->IsOpponentAI(Share.Recipient) ? Part(Base, BonusBp) : 0;
            const int64 CatchupBp = Share.bCatchup
                ? LDProgression::CatchupXPBp(Content->Get().Parameters, LevelsBehindMedian(Share.Recipient)) : 0;
            CatchupXP[Index] = CatchupBp > 0 ? Part(Base, CatchupBp) : 0;
            if (Base > MAX_int64 - Bonus - CatchupXP[Index]) { Reason = ELDGrowthReason::ArithmeticOverflow; return ELDRewardOutcome::PermanentlyRejected; }
            Share.Amounts.XP = Base + Bonus + CatchupXP[Index];
        }
    }
    // The final field pays only its spray reward and its contender kills' shares (App Spec §2.2).
    if (M->GetTimeline().GetStage() == ELDMatchStage::FinalField
        && !Shares.ContainsByPredicate([](const FRewardShare& Share)
            { return Share.FieldKind == ELDFieldRewardKind::FinalSpray || Share.bShowdownKill || Share.bShowdownFloor; }))
    {
        Reason = ELDGrowthReason::PhaseClosed;
        return ELDRewardOutcome::PermanentlyRejected;
    }
    TSet<FGuid> Seen;
    for (const FRewardShare& Share : Shares)
    {
        bool bDuplicate = false;
        Seen.Add(Share.Recipient, &bDuplicate);
        if (bDuplicate || Share.Amounts.XP < 0 || !M->Development->FindProgression(Share.Recipient))
        {
            Reason = ELDGrowthReason::DataInvalid;
            return ELDRewardOutcome::PermanentlyRejected;
        }
    }
    if (Shares.IsEmpty())
    {
        Reason = ELDGrowthReason::DataInvalid;
        return ELDRewardOutcome::PermanentlyRejected;
    }

    TArray<TOptional<FLDPreparedGrowthChange>> GrowthPlans;
    TArray<TOptional<FLDPreparedCombatProjection>> CombatPlans;
    for (const FRewardShare& Share : Shares)
    {
        FLDPrepareGrowthResult Growth =
#if WITH_DEV_AUTOMATION_TESTS
            !Share.DevLevelCards.IsEmpty()
                ? M->Development->DevPrepareEvaluationExperience(Share.Recipient, Share.Amounts.XP, Share.DevLevelCards)
                :
#endif
            (Share.BonusStatPoints > 0 || !Share.ExtraOffers.IsEmpty() || Share.PvPKillSegment != INDEX_NONE)
                ? M->Development->PrepareDeathShare(Share.Recipient, Share.Amounts.XP, Share.BonusStatPoints,
                    Share.ExtraOffers, Share.PvPKillSegment)
                : M->Development->PrepareFieldReward(Share.Recipient, Share.Amounts.XP, Share.FieldKind, Share.Event, Share.Serial,
                    Share.FieldPointScale, Share.FieldSegment);
        if (!Growth.IsSuccess())
        {
            Reason = Growth.Reason;
            return ELDRewardOutcome::PermanentlyRejected;
        }
        FLDPreparedGrowthChange& GrowthPlan = Growth.Value.GetValue();
        TOptional<FLDPreparedCombatProjection>& CombatPlan = CombatPlans.AddDefaulted_GetRef();
        if (GrowthPlan.ChangesBuild())
        {
            FLDContenderLifeRead Life;
            FString LifeError;
            if (!M->ReadContenderLife(Match, Share.Recipient, Life, LifeError))
            {
                Reason = ELDGrowthReason::StaleContext;
                return ELDRewardOutcome::PermanentlyRejected;
            }
            // A recipient that left after the locked fatal hit is settled without a future body to project.
            if (Life.Phase != ELDLifePhase::Left)
            {
                FLDExpectedBuildVersions Expected;
                if (!M->Development->ReadCombatInstalled(Share.Recipient, Expected))
                {
                    Reason = ELDGrowthReason::NotContender;
                    return ELDRewardOutcome::PermanentlyRejected;
                }
                FLDCombatPrepareResult Projection = M->Combat->PrepareBuildChange(M->Development->MakeCaller(Share.Recipient),
                    M->Development->MakeProjectionInput(GrowthPlan.Build()), Expected);
                if (!Projection.IsSuccess())
                {
                    const ELDRewardOutcome Outcome = GrowthCombatOutcome(Projection.Error, Reason);
                    UE_LOG(LogLDGrowth, Warning, TEXT("LD_GROWTH_REWARD_PROJECTION %s %s"), LDGrowthWire::ReasonName(Reason), *Projection.Message);
                    return Outcome;
                }
                CombatPlan.Emplace(MoveTemp(Projection.Value.GetValue()));
                GrowthPlan.SetCombatInstall({GrowthPlan.Build().Revision});
            }
        }
        GrowthPlans.Emplace(MoveTemp(GrowthPlan));
    }
    if (M->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Reason = ELDGrowthReason::NotAuthority;
        return ELDRewardOutcome::PermanentlyRejected;
    }

    // Every part of every recipient is prepared; the composite install below cannot fail.
    Receipt.Assists.Reset();
    for (int32 Index = 0; Index < Shares.Num(); ++Index)
    {
        const FRewardShare& Share = Shares[Index];
        const FLDPreparedGrowthChange& GrowthPlan = GrowthPlans[Index].GetValue();
        if (Index == 0)
        {
            Receipt.Recipient = Share.Recipient;
            Receipt.XPDelta = Share.Amounts.XP;
            Receipt.LevelBefore = GrowthPlan.LevelBefore();
            Receipt.LevelAfter = GrowthPlan.Build().Level;
            Receipt.CardOfferFirst = GrowthPlan.CardOfferFirst();
            Receipt.CardOfferLast = GrowthPlan.CardOfferLast();
            Receipt.FieldResult = GrowthPlan.FieldGrant().Result;
            Receipt.FieldPoints = GrowthPlan.FieldGrant().Points;
            Receipt.Revisions.bHasProgression = true;
            Receipt.Revisions.ProgressionRevision = GrowthPlan.Progression().Revision;
            Receipt.Revisions.bHasBuild = true;
            Receipt.Revisions.BuildRevision = GrowthPlan.Build().Revision;
            continue;
        }
        FLDRewardShareReceipt& Part = Receipt.Assists.AddDefaulted_GetRef();
        Part.Recipient = Share.Recipient;
        Part.XPDelta = Share.Amounts.XP;
        Part.LevelBefore = GrowthPlan.LevelBefore();
        Part.LevelAfter = GrowthPlan.Build().Level;
        Part.CardOfferFirst = GrowthPlan.CardOfferFirst();
        Part.CardOfferLast = GrowthPlan.CardOfferLast();
    }
    for (int32 Index = 0; Index < Shares.Num(); ++Index)
    {
        M->Development->ApplyPreparedGrowth(MoveTemp(GrowthPlans[Index].GetValue()), Permit);
        if (CombatPlans[Index].IsSet())
        {
            M->Combat->ApplyBuildChange(MoveTemp(CombatPlans[Index].GetValue()), Permit);
        }
        MarkDirty(Shares[Index].Recipient);
    }
    // The receipt names the committed revisions: the apply draws a newly queued card offer (DrawCardHead), which moves the
    // progression past the prepared plan.
    if (!Shares.IsEmpty())
    {
        if (const FLDProgressionState* Committed = M->Development->FindProgression(Shares[0].Recipient))
        {
            Receipt.Revisions.ProgressionRevision = Committed->Revision;
        }
        if (const FLDGrowthBuild* Committed = M->Development->FindBuild(Shares[0].Recipient))
        {
            Receipt.Revisions.BuildRevision = Committed->Revision;
        }
    }
    // Host playtest record of every installed part (docs/DEVELOPMENT.md): who got what, why, and the levels it reached.
    // source= sorts the XP into the Phase 2D ledger: camp (camp creatures), event (map events, the Boss and the dealer) and
    // pvp (contender kills and assists).
    const bool bDeath = FCString::Strcmp(Cause, TEXT("death")) == 0;
    const TCHAR* Source = !bDeath ? (FCString::Strcmp(Cause, TEXT("map_event")) == 0 ? TEXT("event") : TEXT("other"))
        : LogDetail.Contains(TEXT("victim_kind=contender")) ? TEXT("pvp")
        : LogDetail.Contains(TEXT("victim_kind=camp")) ? TEXT("camp") : TEXT("event");
    for (int32 Index = 0; Index < Shares.Num(); ++Index)
    {
        const FRewardShare& Share = Shares[Index];
        const uint8 Before = Index == 0 ? Receipt.LevelBefore : Receipt.Assists[Index - 1].LevelBefore;
        const uint8 After = Index == 0 ? Receipt.LevelAfter : Receipt.Assists[Index - 1].LevelAfter;
        const FLDProgressionState* Progression = M->Development->FindProgression(Share.Recipient);
        UE_LOG(LogLDGrowth, Log, TEXT("LD_REWARD t=%lld contender=%s cause=%s role=%s xp=%lld xp_after=%lld level=%u->%u %s source=%s catchup_xp=%lld"),
            Permit.GetBoundary().AtMs, *LDLog::Id(Share.Recipient), Cause,
            Index == 0 ? (Shares.Num() > 1 || bDeath ? TEXT("killer") : TEXT("recipient")) : TEXT("assist"),
            Share.Amounts.XP, Progression ? Progression->CumulativeXP : -1, uint32(Before), uint32(After), *LogDetail, Source,
            CatchupXP[Index]);
        if (After > Before)
        {
            int64 Unspent = 0;
            const FLDGrowthBuild* Build = M->Development->FindBuild(Share.Recipient);
            if (!Build || !Progression || LDProgression::UnspentPoints(Content->Get(), *Build, Progression->CumulativeXP, Unspent)
                != ELDGrowthReason::None)
            {
                Unspent = -1;
            }
            const uint16 OfferFirst = Index == 0 ? Receipt.CardOfferFirst : Receipt.Assists[Index - 1].CardOfferFirst;
            const uint16 OfferLast = Index == 0 ? Receipt.CardOfferLast : Receipt.Assists[Index - 1].CardOfferLast;
            UE_LOG(LogLDGrowth, Log, TEXT("LD_LEVEL_UP t=%lld contender=%s level=%u->%u unspent_points=%lld card_offers=%d"),
                Permit.GetBoundary().AtMs, *LDLog::Id(Share.Recipient), uint32(Before), uint32(After), Unspent,
                OfferLast >= OfferFirst ? int32(OfferLast) - int32(OfferFirst) + 1 : 0);
        }
    }
    return ELDRewardOutcome::Granted;
}

bool ALDGrowthDirector::ProcessTransactions(const FLDGameplayWritePermit& Permit, FString& Error)
{
    Error.Reset();
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !Content)
    {
        Error = TEXT("The growth transaction domain is not initialized for this match.");
        return false;
    }
    if (M->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || Permit.GetBoundary().Match != Match)
    {
        Error = TEXT("Growth transactions require the current Transactions permit.");
        return false;
    }
    if (!bShowdownFloorDone && M->GetTimeline().GetStage() == ELDMatchStage::FinalField)
    {
        bShowdownFloorDone = true;
        if (!GrantShowdownLevelFloor(Permit, Error)) { return false; }
    }
    // The ordinary slot grant installs the new sources in Combat after each first body exists.
    // The test field has no rest milestones, so make all catalog slots available here.
    if (M->IsA<ALDVFXTestGameMode>()
        && !M->Development->OpenRestSlots(uint8(Content->Get().Progression.ActiveSlots - 1), Permit, Error))
    {
        return false;
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (!CommitDevGrants(Permit, Error))
    {
        return false;
    }
#endif
    TArray<FLDPendingGrowthIntent> Pending;
    M->Development->CollectPending(Pending);
    for (const TPair<FGuid, FDevTestRecord>& Entry : DevTests)
    {
        if (const auto* DevPending = Entry.Value.Stream.GetPending())
        {
            FLDPendingGrowthIntent& Intent = Pending.AddDefaulted_GetRef();
            Intent.Kind = FLDPendingGrowthIntent::EKind::DevTest;
            Intent.Contender = Entry.Key;
            Intent.Arrival = DevPending->Arrival;
        }
    }
    Pending.Sort([](const FLDPendingGrowthIntent& A, const FLDPendingGrowthIntent& B) { return A.Arrival < B.Arrival; });
    for (const FLDPendingGrowthIntent& Intent : Pending)
    {
        switch (Intent.Kind)
        {
        case FLDPendingGrowthIntent::EKind::Build:
            if (GrowthIsFault(M->Development->CommitPendingBuild(Intent.Contender, Permit).Header.Reason))
            {
                Error = TEXT("A growth transaction lost its write permit inside the Transactions phase.");
                return false;
            }
            break;
        case FLDPendingGrowthIntent::EKind::DevTest:
            if (!CommitPendingDevTest(Intent.Contender, Permit, Error))
            {
                return false;
            }
            break;
        }
    }
    return true;
}

bool ALDGrowthDirector::PublishGrowth(const FLDAuthorityBoundary& Boundary, FString& Error)
{
    Error.Reset();
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !Content)
    {
        Error = TEXT("The growth domain is not initialized for this match.");
        return false;
    }
    if (Boundary.Match != Match)
    {
        Error = TEXT("Growth publication received a boundary of another match.");
        return false;
    }
    if (Dirty.IsEmpty())
    {
        return true;
    }
    TMap<FGuid, ALDPlayerController*> Owners;
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        if (ALDPlayerController* Controller = Cast<ALDPlayerController>(It->Get()))
        {
            const FGuid Id = M->ContenderId(Controller);
            if (Id.IsValid())
            {
                Owners.Add(Id, Controller);
            }
        }
    }
    const TSet<FGuid> Changed = MoveTemp(Dirty);
    Dirty.Reset();
    for (const FGuid& Id : Changed)
    {
        uint64& Revision = PublishRevisions.FindOrAdd(Id);
        ++Revision;
        TArray<FLDBuildReceipt> BuildReceipts;
        M->Development->TakeFinalReceipts(Id, BuildReceipts);
        TArray<FLDDevTestReceipt> DevReceipts;
        if (FDevTestRecord* DevRecord = DevTests.Find(Id))
        {
            DevReceipts = MoveTemp(DevRecord->Unpublished);
            DevRecord->Unpublished.Reset();
        }
        ALDPlayerController* const* OwnerController = Owners.Find(Id);
        if (!OwnerController)
        {
            // Server AI reads the same results through the query entries.
            continue;
        }
        M->SyncOwner(*OwnerController);
        // Final DEV receipts follow the owner refresh like the build receipts below.
        for (const FLDDevTestReceipt& DevReceipt : DevReceipts)
        {
            FLDDevTestResult Result;
            Result.Generation = DevReceipt.Header.Generation;
            Result.RequestId = DevReceipt.Header.RequestId;
            Result.Status = ELDAdmissionStatus::Final;
            Result.Reason = DevReceipt.Header.Reason;
            Result.bSequenceReserved = true;
            Result.bHasReceipt = true;
            Result.Receipt = DevReceipt;
            (*OwnerController)->ClientDevTestResult(Result);
        }
        for (const FLDBuildReceipt& Build : BuildReceipts)
        {
            FLDBuildReceiptQueryResult Result;
            Result.Query.Generation = Build.Header.Generation;
            Result.Query.Family = ELDGrowthFamily::Build;
            Result.Query.RequestId = Build.Header.RequestId;
            Result.Lookup = ELDReceiptLookup::Final;
            Result.bHasReceipt = true;
            Result.Receipt = Build;
            (*OwnerController)->ClientBuildReceipt(Result);
        }
    }
    return true;
}

FLDGrowthOwnerView ALDGrowthDirector::ReadOwnerView(const FGuid& ContenderId) const
{
    FLDGrowthOwnerView View;
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !Content)
    {
        return View;
    }
    View.Generation = Match.Generation;
    if (const uint64* Revision = PublishRevisions.Find(ContenderId))
    {
        View.PublishRevision = *Revision;
    }
    View.Progression = M->Development->ReadProgression(ContenderId);
    const FLDAirdropState& Drop = M->GetAirdrop();
    View.AirdropClaimedSerial = Drop.Phase == ELDAirdropPhase::Claimed && Drop.ClaimedBy == ContenderId ? Drop.Serial : 0;
    return View;
}

bool ALDGrowthDirector::ReadFinalLevel(const FGuid& ContenderId, uint8& Level, FString& Error) const
{
    Level = 0;
    ALDGameMode* M = Mode();
    const FLDGrowthBuild* Build = M && M->Development ? M->Development->FindBuild(ContenderId) : nullptr;
    if (!Build)
    {
        Error = TEXT("The contender has no growth record in this match.");
        return false;
    }
    Level = Build->Level;
    return true;
}

int32 ALDGrowthDirector::LevelsBehindMedian(const FGuid& ContenderId) const
{
    ALDGameMode* M = Mode();
    const FLDGrowthBuild* Own = M && M->Development ? M->Development->FindBuild(ContenderId) : nullptr;
    if (!Own) { return 0; }
    TArray<uint8> Levels;
    for (const FGuid& Contender : Roster)
    {
        const FLDGrowthBuild* Build = M->Development->FindBuild(Contender);
        FLDContenderLifeRead Life;
        FString LifeError;
        // 在场: a contender who left the match no longer counts toward the median.
        if (!Build || (M->ReadContenderLife(Match, Contender, Life, LifeError) && Life.Phase == ELDLifePhase::Left)) { continue; }
        Levels.Add(Build->Level);
    }
    return LDProgression::LevelsBehindMedian(Own->Level, Levels);
}

bool ALDGrowthDirector::ReadResultBuild(const FGuid& ContenderId, FLDResultBuild& Out, FString& Error) const
{
    Out = {};
    ALDGameMode* M = Mode();
    if (!M || !M->HasAuthority() || M->GetMatchContext() != Match || M->ReadPublicMatch().Phase != ELDMatchPhase::Results
        || !M->Development || !Content)
    {
        Error = TEXT("Result builds can only be read from a closed match's growth domain.");
        return false;
    }
    const FLDGrowthBuild* Build = M->Development->FindBuild(ContenderId);
    if (!Build)
    {
        Error = TEXT("The contender has no growth record for the result.");
        return false;
    }
    FLDResultBuild View;
    View.bAvailable = true;
    View.CatalogRoot = Content->Get().Identity.Root.ToHex();
    for (const FLDLearnedActive& Active : Build->Actives)
    {
        FLDResultBuildActive& Row = View.Actives.AddDefaulted_GetRef();
        Row.DefinitionId = Active.Id;
        Row.Slot = Active.Slot;
    }
    View.StatPoints = Build->StatPoints;
    for (const FLDCardInstance& Card : Build->Cards)
    {
        if (!Card.IsInstalled()) { continue; }
        FLDResultBuildCard& Row = View.Cards.AddDefaulted_GetRef();
        Row.DefinitionId = Card.Id;
        Row.TargetId = Card.Target.Active;
        Row.Element = Card.Target.Element;
        switch (Card.Target.Kind)
        {
        case ELDCardTargetKind::Skill: Row.Target = ELDResultBuildTarget::Active; break;
        case ELDCardTargetKind::Dash: Row.Target = ELDResultBuildTarget::Dash; break;
        case ELDCardTargetKind::Body:
            Row.Target = Card.Target.Active.IsNone() ? ELDResultBuildTarget::Body : ELDResultBuildTarget::BodySkill;
            break;
        default: Error = TEXT("An installed card has an unknown target."); return false;
        }
    }
    if (!LDCapture::ValidateResultBuild(View, Error)) { return false; }
    Out = MoveTemp(View);
    return true;
}

#if WITH_DEV_AUTOMATION_TESTS
uint64 ALDGrowthDirector::DevGrantReward(const FGuid& ContenderId, int64 XP, FString& Error)
{
    if (!LDDevGrowthFixture::Admit(GetWorld(), Error))
    {
        return 0;
    }
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !Content || M->GetMatchContext() != Match || !M->IsGameplayWriteOpen(Match))
    {
        Error = TEXT("A DEV grant needs the current open match.");
        return 0;
    }
    if (!M->Development->FindBuild(ContenderId))
    {
        Error = TEXT("The DEV grant recipient is not a contender of this match.");
        return 0;
    }
    if (XP <= 0)
    {
        Error = FString::Printf(TEXT("A DEV grant needs positive XP (xp=%lld)."), XP);
        return 0;
    }
    FDevGrant& Grant = DevGrants.AddDefaulted_GetRef();
    Grant.Ticket = uint64(DevGrants.Num());
    Grant.Contender = ContenderId;
    Grant.XP = XP;
    UE_LOG(LogLDGrowth, Warning, TEXT("LD_DEV_FIXTURE_ACTIVE queued grant ticket=%llu contender=%s xp=%lld"), Grant.Ticket,
        *ContenderId.ToString(), XP);
    return Grant.Ticket;
}

uint64 ALDGrowthDirector::DevGrantEvaluationReward(const FGuid& ContenderId, int64 XP, const TArray<FName>& LevelCards,
    FString& Error)
{
    if (!LDDevGrowthFixture::Admit(GetWorld(), Error)) { return 0; }
    const FLDEvaluationSeeds* Seeds = LDEvaluationSeeds::Armed();
    if (LevelCards.IsEmpty()
        || !LDDevGrowthFixture::AdmitsLevelCards(LDDevGrowthFixture::IsSwitchPresent(), Seeds != nullptr, GrowthEvaluationAI(Seeds, ContenderId)))
    {
        Error = TEXT("A component preset needs a nonempty grant list and an armed evaluation AI slot, or -LDDevGrowthFixture without an evaluation.");
        return 0;
    }
    const uint64 Ticket = DevGrantReward(ContenderId, XP, Error);
    if (!Ticket) { return 0; }
    DevGrants[int32(Ticket - 1)].LevelCards = LevelCards;
    const ALDGameMode* M = Mode();
    UE_LOG(LogLDGrowth, Display, TEXT("LD_EVAL_CARD_PRESET t=%lld contender=%s ticket=%llu cards=%s"),
        M ? M->GetAuthorityNowMs() : -1, *LDLog::Id(ContenderId), Ticket,
        *FString::JoinBy(LevelCards, TEXT(","), [](FName Id) { return Id.ToString(); }));
    return Ticket;
}

ELDDevGrantStatus ALDGrowthDirector::DevGrantStatus(uint64 Ticket, FString& Detail) const
{
    Detail.Reset();
    if (Ticket == 0 || Ticket > uint64(DevGrants.Num()))
    {
        Detail = TEXT("No DEV grant with this ticket in the current match.");
        return ELDDevGrantStatus::Unknown;
    }
    const FDevGrant& Grant = DevGrants[int32(Ticket - 1)];
    Detail = Grant.Detail;
    return Grant.Status;
}

bool ALDGrowthDirector::CommitDevGrants(const FLDGameplayWritePermit& Permit, FString& Error)
{
    for (FDevGrant& Grant : DevGrants)
    {
        if (Grant.Status != ELDDevGrantStatus::Pending)
        {
            continue;
        }
        FLDRewardReceipt Receipt;
        ELDGrowthReason Reason = ELDGrowthReason::None;
        ELDRewardOutcome Outcome;
        if (Grant.LevelCards.IsEmpty())
        {
            Outcome = CommitRewardParts(Grant.Contender, Grant.XP, TEXT("dev_fixture"), Permit, Receipt, Reason);
        }
        else
        {
            const FLDEvaluationSeeds* Seeds = LDEvaluationSeeds::Armed();
            if (!LDDevGrowthFixture::AdmitsLevelCards(LDDevGrowthFixture::IsSwitchPresent(), Seeds != nullptr,
                GrowthEvaluationAI(Seeds, Grant.Contender)))
            {
                Grant.Status = ELDDevGrantStatus::Rejected;
                Grant.Detail = TEXT("The armed evaluation AI slot no longer matches the component preset.");
                continue;
            }
            TArray<FRewardShare> Shares;
            FRewardShare& Share = Shares.AddDefaulted_GetRef();
            Share.Recipient = Grant.Contender;
            Share.Amounts.XP = Grant.XP;
            Share.DevLevelCards = Grant.LevelCards;
            Outcome = CommitRewardShares(Shares, TEXT("dev_fixture"), Permit, Receipt, Reason);
        }
        if (Reason == ELDGrowthReason::AuthorityFault)
        {
            Error = TEXT("A DEV growth grant lost the growth domain inside the Transactions phase.");
            return false;
        }
        if (Outcome == ELDRewardOutcome::RetryableNotCommitted)
        {
            // Nothing was installed; the grant stays pending for the next Transactions phase, like a retried death reward.
            continue;
        }
        if (Outcome == ELDRewardOutcome::Granted)
        {
            Grant.Status = ELDDevGrantStatus::Granted;
            Grant.Detail = FString::Printf(TEXT("level %u->%u, xp +%lld"),
                uint32(Receipt.LevelBefore), uint32(Receipt.LevelAfter), Receipt.XPDelta);
        }
        else
        {
            Grant.Status = ELDDevGrantStatus::Rejected;
            Grant.Detail = FString::Printf(TEXT("outcome %u: %s"), uint32(Outcome), LDGrowthWire::ReasonName(Reason));
        }
        UE_LOG(LogLDGrowth, Warning, TEXT("LD_DEV_FIXTURE_ACTIVE grant ticket=%llu contender=%s %s"), Grant.Ticket,
            *Grant.Contender.ToString(), *Grant.Detail);
    }
    return true;
}

#endif

FLDDevTestResult ALDGrowthDirector::QueueDevTest(const FGuid& ContenderId, const FLDDevTestCommand& Command, bool bHostConnection)
{
    const ALDGameMode* GameMode = Mode();
    if (GameMode && GameMode->IsVFXTestMode())
    {
        if (!LDDevTest::IsPracticeOp(Command.Op) && !LDDevTest::IsPracticeRoomOnly(Command.Op))
        {
            return LDDevTest::Refused(Command, ELDGrowthReason::NotAuthority, TEXT("该命令不适用于特效测试场。"));
        }
    }
    else
    {
        // P4-C: the 后街练功场 toggles never act outside the practice field, a development room included.
        if (LDDevTest::IsPracticeRoomOnly(Command.Op))
        {
            return LDDevTest::Refused(Command, ELDGrowthReason::NotAuthority, TEXT("后街练功场的开关只在练功场里有效。"));
        }
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
        FString Error;
        if (!LDDevGrowthFixture::Admit(GetWorld(), Error))
        {
            return LDDevTest::Refused(Command, ELDGrowthReason::NotAuthority, Error);
        }
#else
        return LDDevTest::Refused(Command, ELDGrowthReason::NotAuthority, TEXT("该对局未开放测试功能。"));
#endif
    }
    return AdmitDevTest(ContenderId, Command, bHostConnection);
}

FLDDevTestResult ALDGrowthDirector::AdmitDevTest(const FGuid& ContenderId, const FLDDevTestCommand& Command, bool bHostConnection)
{
    const ELDGrowthReason Shape = LDDevTest::ValidateShape(Command);
    if (Shape != ELDGrowthReason::None)
    {
        return LDDevTest::Refused(Command, Shape, FString::Printf(
            TEXT("Op %u with amount %lld is not a DEV test command: grants need a positive amount, the other ops none."),
            uint32(Command.Op), Command.Amount));
    }
    if ((LDDevTest::IsMatchWide(Command.Op) || Command.ResearchTarget.IsValid()) && !bHostConnection)
    {
        return LDDevTest::Refused(Command, ELDGrowthReason::NotAuthority,
            TEXT("Only the room host may change match-wide settings."));
    }
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !Content)
    {
        return LDDevTest::Refused(Command, ELDGrowthReason::NotAuthority, TEXT("The growth domain of this match is not initialized."));
    }
    if (!Match.IsValid() || Command.Generation != Match.Generation)
    {
        return LDDevTest::Refused(Command, ELDGrowthReason::OldMatch, TEXT("The command names another match."));
    }
    if (!M->Development->FindBuild(ContenderId))
    {
        return LDDevTest::Refused(Command, ELDGrowthReason::NotContender, TEXT("The caller is not a contender of this match."));
    }
    FDevTestRecord& Record = DevTests.FindOrAdd(ContenderId);
    // As for build commands: only a request that opens the next sequence takes an arrival number and needs an open match;
    // replays of an accepted or final request still answer from the stream.
    const bool bOpensSequence = !Record.Stream.GetPending() && Command.RequestId == Record.Stream.GetFinalizedThrough() + 1;
    if (bOpensSequence && !M->IsGameplayWriteOpen(Match))
    {
        return LDDevTest::Refused(Command, ELDGrowthReason::MatchClosed, TEXT("The match no longer accepts gameplay writes."));
    }
    FLDPendingReceiptInfo Info;
    Info.OriginalLife = Command.Life;
    const uint64 Arrival = bOpensSequence ? NextArrival() : 0;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const FLDDevTestReceipt* Final = nullptr;
    bool bReserved = false;
    FLDDevTestResult Result;
    Result.Generation = Command.Generation;
    Result.RequestId = Command.RequestId;
    Result.Status = Record.Stream.Admit(Command, Command.RequestId, Info, Arrival, Reason, Final, bReserved);
    Result.Reason = LDGrowthWire::Raw(Reason);
    Result.bSequenceReserved = bReserved;
    if (Result.Status == ELDAdmissionStatus::Final && Final)
    {
        Result.bHasReceipt = true;
        Result.Receipt = *Final;
    }
    else if (Result.Status == ELDAdmissionStatus::AdmissionRejected)
    {
        Result.Detail = LDGrowthWire::ReasonName(Reason);
    }
    else if (bOpensSequence)
    {
        UE_LOG(LogLDGrowth, Warning, TEXT("LD_DEV_FIXTURE_ACTIVE queued test command contender=%s request=%llu op=%s amount=%lld"),
            *ContenderId.ToString(), Command.RequestId, LDDevTest::OpName(Command.Op), Command.Amount);
    }
    return Result;
}

bool ALDGrowthDirector::CommitPendingDevTest(const FGuid& ContenderId, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FDevTestRecord* Record = DevTests.Find(ContenderId);
    const auto* PendingEntry = Record ? Record->Stream.GetPending() : nullptr;
    ALDGameMode* M = Mode();
    if (!PendingEntry || !M || !M->Combat || !M->Development
        || M->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
        || Permit.GetBoundary().Match != Match)
    {
        Error = TEXT("A DEV test command commit needs its pending command, the growth domain and the current Transactions permit.");
        return false;
    }
    // A copy: finalizing the stream releases the pending entry.
    const FLDDevTestCommand Command = PendingEntry->Command;
    FLDDevTestReceipt Receipt;
    Receipt.Header.Generation = Command.Generation;
    Receipt.Header.RequestId = Command.RequestId;
    Receipt.Header.OriginalLife = Command.Life;
    Receipt.Header.CommitBatch = Permit.GetBoundary().BatchSerial;
    Receipt.Op = Command.Op;
    Receipt.Amount = Command.Amount;
    Receipt.Slot = Command.Slot;
    Receipt.Stat = Command.Stat;
    // The shape was proven at admission: a blueprint, learn or allocation names a valid definition, every other op none.
    FName Definition;
    Command.Definition.Decode(Definition);
    Receipt.Definition = Definition;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    FString Detail;
    FLDContenderLifeRead Life;
    FString LifeError;
    if (Command.Generation != Match.Generation)
    {
        Reason = ELDGrowthReason::OldMatch;
    }
    else if (!M->ReadContenderLife(Match, ContenderId, Life, LifeError))
    {
        Reason = ELDGrowthReason::StaleContext;
        Detail = LifeError;
    }
    else if (Life.Phase == ELDLifePhase::Left)
    {
        Reason = ELDGrowthReason::LeftMatch;
    }
    else if (Command.Life != Life.Life)
    {
        // A command of an earlier life never applies to the next one.
        Reason = ELDGrowthReason::OldLife;
    }
    else
    {
        switch (Command.Op)
        {
#if WITH_DEV_AUTOMATION_TESTS
        case ELDDevTestOp::ApplyResearchBuild:
        {
            const FGuid Target = Command.ResearchTarget.IsValid() ? M->DevResearchAI(Command.ResearchTarget) : ContenderId;
            FLDContenderLifeRead TargetLife;
            if (!Target.IsValid()) { Reason = ELDGrowthReason::InvalidTarget; Detail = TEXT("所选 AI 已不在本局。"); break; }
            if (!M->ReadContenderLife(Match, Target, TargetLife, Detail)
                || !LDGrowthWire::IsBuildLifePhase(TargetLife.Phase)) { Reason = ELDGrowthReason::LifePhaseChanged; break; }
            Reason = M->Development->DevApplyResearchBuild(Target, Command.ResearchBuild, Permit, Detail);
            if (Reason == ELDGrowthReason::None) { MarkDirty(Target); }
            break;
        }
        case ELDDevTestOp::ReadResearch:
        {
            const FLDGrowthBuild* Build = M->Development->FindBuild(ContenderId);
            const FLDProgressionState* Progression = M->Development->FindProgression(ContenderId);
            if (!Build || !Progression) { Reason = ELDGrowthReason::DataNotReady; break; }
            auto& Sample = Receipt.Research;
            Sample.Match = Match.Generation; Sample.AtMs = Permit.GetBoundary().AtMs;
            Sample.BuildRevision = Build->Revision; Sample.Build = LDResearch::Capture(*Build, *Progression);
            const auto* Versions = M->Combat->GetBuildLedger().Find(ContenderId);
            Sample.Facts.Init(0, int32(ELDBlueprintFact::Count));
            if (!M->Combat->DamageTotalsOf(ContenderId, Sample.Sources))
            { Reason = ELDGrowthReason::DataNotReady; break; }
            if (Versions) for (const auto& Version : *Versions)
            {
                for (int32 I = 0; I < Sample.Facts.Num(); ++I)
                {
                    if (Version.Facts[I].Value > MAX_int64 - Sample.Facts[I]) { Reason = ELDGrowthReason::ArithmeticOverflow; break; }
                    Sample.Facts[I] += Version.Facts[I].Value;
                }
                if (Reason != ELDGrowthReason::None) { break; }
            }
            Detail = TEXT("本人权威累计样本（按原始施放构筑归因）。");
            break;
        }
        case ELDDevTestOp::SetResearchAIPaused:
            if (!M->DevControlResearchAI(Command.ResearchTarget, Command.Amount != 0, Permit, Detail)) { Reason = ELDGrowthReason::InvalidTarget; }
            break;
        case ELDDevTestOp::SetResearchSpeed:
            if (!M->DevResearchSpeed(Command.Amount, Permit, Detail)) { Reason = ELDGrowthReason::NumericDomain; }
            break;
        case ELDDevTestOp::BringResearchAI:
        {
            const FGuid Target = M->DevResearchAI(Command.ResearchTarget);
            FLDCombatBodyRef OwnBody; FVector Foot;
            if (!Target.IsValid()) { Reason = ELDGrowthReason::InvalidTarget; Detail = TEXT("所选 AI 已不在本局。"); break; }
            if (!M->ReadLivingBody(ContenderId, OwnBody, Foot)
                || !M->DevTeleport(Target, Foot + FVector(250, 0, 150), Permit, Detail)) { Reason = ELDGrowthReason::InvalidTarget; }
            break;
        }
        case ELDDevTestOp::GrantExperience:
        {
            FLDRewardReceipt Reward;
            const ELDRewardOutcome Outcome = CommitRewardParts(ContenderId, Command.Amount, TEXT("dev_fixture"), Permit, Reward,
                Reason);
            if (Reason == ELDGrowthReason::AuthorityFault)
            {
                Error = TEXT("A DEV test grant lost the growth domain inside the Transactions phase.");
                return false;
            }
            if (Outcome == ELDRewardOutcome::RetryableNotCommitted)
            {
                // Nothing was installed; the command stays pending for the next Transactions phase.
                UE_LOG(LogLDGrowth, Warning, TEXT("LD_DEV_FIXTURE_ACTIVE test command contender=%s request=%llu retries: %s"),
                    *ContenderId.ToString(), Command.RequestId, LDGrowthWire::ReasonName(Reason));
                return true;
            }
            if (Outcome == ELDRewardOutcome::Granted)
            {
                Reason = ELDGrowthReason::None;
                Detail = FString::Printf(TEXT("level %u->%u, xp +%lld"), uint32(Reward.LevelBefore), uint32(Reward.LevelAfter),
                    Reward.XPDelta);
            }
            else if (Reason == ELDGrowthReason::None)
            {
                Reason = ELDGrowthReason::DataInvalid;
            }
            break;
        }
        case ELDDevTestOp::RefillResources:
            if (Life.Phase != ELDLifePhase::Alive)
            {
                Reason = ELDGrowthReason::Dead;
            }
            else if (!M->Combat->DevRefillResources(ContenderId, Permit, Detail))
            {
                Reason = ELDGrowthReason::DataInvalid;
            }
            break;
        case ELDDevTestOp::ResetCooldowns:
            if (!M->Combat->DevResetCooldowns(ContenderId, Permit, Detail))
            {
                Reason = ELDGrowthReason::DataInvalid;
            }
            break;
#endif
        case ELDDevTestOp::SetNoCooldown:
            if (!M->Combat->SetUnlimitedSkills(ContenderId, Command.Amount == 1, Permit, Detail)) { Reason = ELDGrowthReason::DataInvalid; }
            break;
        case ELDDevTestOp::GrantTestPoints:
            // Admitted only in a DEV test room (the VFX test field or an opted-in development room); a saved build replays its
            // net points beyond the level's: awarded when positive, spent when negative.
            if (!LDGrowthWire::IsBuildLifePhase(Life.Phase)) { Reason = ELDGrowthReason::LifePhaseChanged; }
            else if (Command.Amount < 0) { Reason = M->Development->DevSpendPoints(ContenderId, -Command.Amount, Permit, Detail); }
            else { Reason = M->Development->GrantAwardPoints(ContenderId, Command.Amount, FGuid::NewGuid(), Permit); }
            break;
        // P4-C 后街练功场: refused again here outside the practice field (admission already refused them there).
        case ELDDevTestOp::SetPracticeBudget:
        {
            ALDVFXTestGameMode* Practice = Cast<ALDVFXTestGameMode>(M);
            if (!Practice) { Reason = ELDGrowthReason::NotAuthority; Detail = TEXT("后街练功场的开关只在练功场里有效。"); break; }
            if (Command.Amount != LDPracticeRoom::UnlimitedBudget)
            {
                // 实战校验: exactly the real level, through the reward path (its points, card offers and projection). Below the
                // current level (Phase 4R) the contender is rebuilt first: the DEV reset composite puts him back at the match
                // start (level 1, zero XP, no allocated points or cards, Q/W/E on their default deliveries, cooldowns ready, HP
                // full), then the same grant raises him to the target's threshold.
                const FLDGrowthBuild* Build = M->Development->FindBuild(ContenderId);
                const FLDProgressionState* Progression = M->Development->FindProgression(ContenderId);
                int64 Grant = 0;
                bool bRebuild = false;
                if (!Build || !Progression || !Content || !LDPracticeRoom::BudgetGrantXP(Content->Get().Progression,
                    Progression->CumulativeXP, Build->Level, uint8(FMath::Clamp<int64>(Command.Amount, 0, MAX_uint8)), Grant, bRebuild))
                { Reason = ELDGrowthReason::DataInvalid; Detail = TEXT("该等级不在本局的等级表里。"); break; }
                if (bRebuild)
                {
#if WITH_DEV_AUTOMATION_TESTS
                    if (!LDGrowthWire::IsBuildLifePhase(Life.Phase)) { Reason = ELDGrowthReason::LifePhaseChanged; break; }
                    Reason = CommitDevReset(ContenderId, Permit, Detail);
                    if (Reason != ELDGrowthReason::None) { break; }
#else
                    // The reset composite exists only in development builds; this build keeps the higher level.
                    Reason = ELDGrowthReason::InvalidOption;
                    Detail = TEXT("这个版本不能把练功等级降回去。");
                    break;
#endif
                }
                if (Grant > 0)
                {
                    FLDRewardReceipt Reward;
                    const ELDRewardOutcome Outcome = CommitRewardParts(ContenderId, Grant, TEXT("practice_budget"), Permit, Reward, Reason);
                    if (Reason == ELDGrowthReason::AuthorityFault)
                    {
                        Error = TEXT("A practice level check lost the growth domain inside the Transactions phase.");
                        return false;
                    }
                    // Nothing was installed; the command stays pending for the next Transactions phase (a rebuild already
                    // committed is not repeated: the contender then stands below the target and only the grant follows).
                    if (Outcome == ELDRewardOutcome::RetryableNotCommitted) { return true; }
                    if (Outcome != ELDRewardOutcome::Granted)
                    {
                        if (Reason == ELDGrowthReason::None) { Reason = ELDGrowthReason::DataInvalid; }
                        break;
                    }
                }
                Reason = Practice->SetPracticeBudget(ContenderId, Command.Amount, Permit, Detail);
                if (bRebuild && Reason == ELDGrowthReason::None)
                {
                    Detail += TEXT("；已从开局重建到该等级（加点退回，卡牌与技能回到开局）");
                }
                break;
            }
            Reason = Practice->SetPracticeBudget(ContenderId, Command.Amount, Permit, Detail);
            break;
        }
        case ELDDevTestOp::SetPracticeSparring:
        case ELDDevTestOp::ResetPracticeBlock:
        case ELDDevTestOp::SetPracticeDuel:
            if (ALDVFXTestGameMode* Practice = Cast<ALDVFXTestGameMode>(M))
            {
                Reason = Command.Op == ELDDevTestOp::SetPracticeSparring ? Practice->SetPracticeSparring(Command.Amount, Permit, Detail)
                    : Command.Op == ELDDevTestOp::ResetPracticeBlock ? Practice->ResetPracticeBlock(Permit, Detail)
                    : Practice->SetPracticeDuel(Command.Amount == 1, Permit, Detail);
            }
            else { Reason = ELDGrowthReason::NotAuthority; Detail = TEXT("后街练功场的开关只在练功场里有效。"); }
            break;
        case ELDDevTestOp::SetDummyInfiniteHealth:
            if (ALDVFXTestGameMode* TestMode = Cast<ALDVFXTestGameMode>(M))
            {
                if (!TestMode->SetDummyInfiniteHealth(Command.Amount == 1, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            }
            else { Reason = ELDGrowthReason::NotAuthority; }
            break;
#if WITH_DEV_AUTOMATION_TESTS
        case ELDDevTestOp::AllocatePoints:
            // Like a build command: Alive or Dead.
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? M->Development->DevAllocatePoints(ContenderId, Definition, Command.Amount, Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
#endif
        case ELDDevTestOp::GrantCard:
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? M->Development->DevGrantCard(ContenderId, Definition, Command.Amount, Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
        case ELDDevTestOp::SetSkill:
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? M->Development->DevSetSkill(ContenderId, Command.Slot, Definition, uint8(Command.Amount), Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
        case ELDDevTestOp::InstallCard:
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? M->Development->DevInstallCard(ContenderId, Definition, Command.Slot,
                    ELDDemoElement(Command.Amount % 8), uint8(Command.Amount / 8), Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
        case ELDDevTestOp::ClearCards:
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? M->Development->DevClearCards(ContenderId, Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
#if WITH_DEV_AUTOMATION_TESTS
        case ELDDevTestOp::ResetToMatchStart:
            // Like a build command: Alive or Dead; before the first life there is nothing to reset in Combat.
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? CommitDevReset(ContenderId, Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
        case ELDDevTestOp::ApplyBreakoutPreset:
            // The match start first (build, Combat tracks and DEV terms), then the sample's build, its haste and a full body.
            if (!LDGrowthWire::IsBuildLifePhase(Life.Phase))
            {
                Reason = ELDGrowthReason::LifePhaseChanged;
                break;
            }
            // An unknown sample is refused before the reset, so a typo never erases the build.
            if (!LDBreakoutPresets::Find(Definition))
            {
                Reason = ELDGrowthReason::InvalidOption;
                Detail = FString::Printf(TEXT("no breakout sample %s"), *Definition.ToString());
                break;
            }
            Reason = CommitDevReset(ContenderId, Permit, Detail);
            if (Reason == ELDGrowthReason::None)
            {
                Reason = M->Development->DevApplyBreakoutPreset(ContenderId, Definition, Permit, Detail);
            }
            if (Reason == ELDGrowthReason::None)
            {
                const FLDBreakoutPreset* Preset = LDBreakoutPresets::Find(Definition);
                FString AttributeDetail;
                Reason = M->Combat->DevSetAttribute(ContenderId, true, ELDDemoBonusStat::CooldownHasteFlat, 0, Permit, AttributeDetail);
                if (Reason == ELDGrowthReason::None && Preset && Preset->CooldownHasteP2 > 0)
                {
                    Reason = M->Combat->DevSetAttribute(ContenderId, false, ELDDemoBonusStat::CooldownHasteFlat, Preset->CooldownHasteP2,
                        Permit, AttributeDetail);
                }
                if (Reason == ELDGrowthReason::None && Life.Phase == ELDLifePhase::Alive
                    && !M->Combat->DevRefillResources(ContenderId, Permit, AttributeDetail))
                {
                    Reason = ELDGrowthReason::DataInvalid;
                }
                if (Reason != ELDGrowthReason::None) { Detail = AttributeDetail; }
            }
            break;
        case ELDDevTestOp::SetMomentum:
            if (Life.Phase != ELDLifePhase::Alive) { Reason = ELDGrowthReason::Dead; }
            else if (!M->Combat->DevSetMomentum(ContenderId, Command.Amount, Permit, Detail)) { Reason = ELDGrowthReason::NumericDomain; }
            break;
        case ELDDevTestOp::UnlockSlots:
            Reason = LDGrowthWire::IsBuildLifePhase(Life.Phase)
                ? M->Development->DevUnlockSlots(ContenderId, uint8(Command.Amount), Permit, Detail)
                : ELDGrowthReason::LifePhaseChanged;
            break;
        case ELDDevTestOp::KillSelf:
            if (Life.Phase != ELDLifePhase::Alive) { Reason = ELDGrowthReason::Dead; }
            else if (!M->Combat->DevKill(ContenderId, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::Revive:
            if (!M->DevRevive(ContenderId, Permit, Detail)) { Reason = ELDGrowthReason::LifePhaseChanged; }
            break;
        case ELDDevTestOp::SetHealthPercent:
            if (Life.Phase != ELDLifePhase::Alive) { Reason = ELDGrowthReason::Dead; }
            else if (!M->Combat->DevSetHealthPercent(ContenderId, Command.Amount, Permit, Detail)) { Reason = ELDGrowthReason::NumericDomain; }
            break;
        case ELDDevTestOp::ApplyElement:
            if (Life.Phase != ELDLifePhase::Alive) { Reason = ELDGrowthReason::Dead; }
            else if (!M->Combat->DevApplyElement(ContenderId, uint8(Command.Amount), Permit, Detail)) { Reason = ELDGrowthReason::InvalidOption; }
            break;
        case ELDDevTestOp::ClearGroundStates:
            if (!M->Combat->DevClearGround(Permit, Detail)) { Reason = ELDGrowthReason::DataInvalid; }
            break;
        case ELDDevTestOp::SpawnGroundState:
            if (Life.Phase != ELDLifePhase::Alive) { Reason = ELDGrowthReason::LifePhaseChanged; break; }
            if (!M->Combat->DevSpawnGround(ContenderId, uint8(Command.Amount), Permit, Detail)) { Reason = ELDGrowthReason::DataInvalid; }
            break;
        case ELDDevTestOp::RefreshCamps:
        {
            int32 Waiting = 0;
            if (!M->Camps)
            {
                Reason = ELDGrowthReason::DataNotReady;
                Detail = TEXT("This match has no camp director.");
            }
            else if (!M->Camps->DevRefreshCleared(Permit, Waiting, Detail))
            {
                Reason = ELDGrowthReason::AuthorityFault;
            }
            else
            {
                Detail = FString::Printf(TEXT("%d cleared camps refresh at the next boundary"), Waiting);
            }
            break;
        }
        case ELDDevTestOp::OpenCapture:
        {
            bool bOutsideDevelopment = false;
            if (!M->DevOpenCaptureNow(Permit, bOutsideDevelopment, Detail))
            {
                Reason = bOutsideDevelopment ? ELDGrowthReason::StaleContext : ELDGrowthReason::DataInvalid;
            }
            break;
        }
        case ELDDevTestOp::SkipPreparation:
            if (!M->DevSkipPreparation(Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::SetDailyPreset:
            if (!LDDevTest::DecodeDailyPreset(Command.Amount, &M->DevDailyPreset)) { Reason = ELDGrowthReason::InvalidRequest; break; }
            Detail = M->DevDailyPreset == ELDDailyModifier::None ? FString(TEXT("下一局热点照常投票"))
                : FString::Printf(TEXT("下一局能出的段都定为：%s"), LDTerms::DailyName(M->DevDailyPreset));
            break;
        case ELDDevTestOp::SetInvulnerable:
            if (!M->DevSetInvulnerable(ContenderId, Command.Amount == 1, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::SetCountdownPaused:
            if (!M->DevSetCountdownPaused(Command.Amount == 1, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::DecideMatch:
            if (!M->DevDecideMatch(ContenderId, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::AdvanceCountdown:
            if (!M->DevAdvanceCountdown(Command.Amount * 1000, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::SetPeaceful:
            if (!M->DevSetPeaceful(ContenderId, Command.Amount == 1, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::TeleportToCamera:
            if (!M->DevTeleport(ContenderId, Command.CameraPosition, Permit, Detail)) { Reason = ELDGrowthReason::StaleContext; }
            break;
        case ELDDevTestOp::SetAttribute:
        case ELDDevTestOp::ClearAttributes:
            // A persistent build term: Combat installs it on the living body or keeps it for the next life.
            Reason = M->Combat->DevSetAttribute(ContenderId, Command.Op == ELDDevTestOp::ClearAttributes,
                ELDDemoBonusStat(Command.Stat), Command.Amount, Permit, Detail);
            break;
#endif
        default:
            Reason = ELDGrowthReason::InvalidRequest;
            break;
        }
    }
    if (Reason == ELDGrowthReason::AuthorityFault)
    {
        Error = FString::Printf(TEXT("A DEV test command lost its growth domain or permit inside the Transactions phase: %s"), *Detail);
        return false;
    }
    Receipt.Header.Outcome = Reason == ELDGrowthReason::None ? ELDReceiptOutcome::Applied : ELDReceiptOutcome::Rejected;
    Receipt.Header.Reason = LDGrowthWire::Raw(Reason);
    Receipt.Detail = Reason == ELDGrowthReason::None || !Detail.IsEmpty() ? Detail : FString(LDGrowthWire::ReasonName(Reason));
    Record->Stream.Finalize(Receipt);
    Record->Unpublished.Add(Receipt);
    MarkDirty(ContenderId);
    UE_LOG(LogLDGrowth, Warning, TEXT("LD_DEV_FIXTURE_ACTIVE test command contender=%s request=%llu op=%s amount=%lld %s: %s"),
        *ContenderId.ToString(), Command.RequestId, LDDevTest::OpName(Command.Op), Command.Amount,
        Reason == ELDGrowthReason::None ? TEXT("applied") : TEXT("rejected"), *Receipt.Detail);
    return true;
}

#if WITH_DEV_AUTOMATION_TESTS
ELDGrowthReason ALDGrowthDirector::CommitDevReset(const FGuid& ContenderId, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    ALDGameMode* M = Mode();
    if (!M || !M->Development || !M->Combat || !Content.IsValid())
    {
        Detail = TEXT("A DEV reset needs the growth domain.");
        return ELDGrowthReason::AuthorityFault;
    }
    const uint8 LevelBefore = M->Development->FindBuild(ContenderId) ? M->Development->FindBuild(ContenderId)->Level : 0;
    FLDPrepareGrowthResult Growth = M->Development->DevPrepareReset(ContenderId);
    if (!Growth.IsSuccess())
    {
        Detail = Growth.Message;
        return Growth.Reason != ELDGrowthReason::None ? Growth.Reason : ELDGrowthReason::PrepareUnavailable;
    }
    const uint64 ResultBuildRevision = Growth.Value->Build().Revision;
    FLDCombatPrepareResult Combat = M->Combat->DevPrepareReset(ContenderId,
        LDProgression::CombatProjectionInput(&Content->Get(), Growth.Value->Build()), ResultBuildRevision);
    if (!Combat.IsSuccess())
    {
        Detail = Combat.Message;
        return ELDGrowthReason::DataInvalid;
    }
    if (M->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        Detail = TEXT("The Transactions permit expired inside the reset.");
        return ELDGrowthReason::AuthorityFault;
    }
    Growth.Value->SetCombatInstall({ResultBuildRevision});
    M->Development->ApplyPreparedGrowth(MoveTemp(Growth.Value.GetValue()), Permit);
    M->Combat->ApplyBuildChange(MoveTemp(Combat.Value.GetValue()), Permit);
    const int32 Dropped = M->Combat->DevFinishReset(ContenderId, Permit.GetBoundary().AtMs);
    MarkDirty(ContenderId);
    Detail = FString::Printf(TEXT("level %u->1, %d cooldown tracks dropped"), uint32(LevelBefore), Dropped);
    return ELDGrowthReason::None;
}
#endif
