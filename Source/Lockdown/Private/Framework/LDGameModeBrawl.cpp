#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDBuildBlueprint.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapRegistry.h"
#include "Engine/World.h"

// 淫人王 (docs/brawl/PLAN.md, step 1): the match wiring of the brawl rules (Framework/LDBrawl.h). The classic timeline runs
// the rounds: every rest is a pick window (BRAWL.PickSec, ends early once every human is ready and the AI picked), its
// Return step the entry countdown (BRAWL.EntrySec), every timed field a round (BRAWL.RoundSec + OvertimeSec) and the final
// field the deciding round of lives, which this file closes. Combat itself is untouched (the plan's step 1 constraint).

bool ALDGameMode::BeginBrawl(FString& Error)
{
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!DemoContent || !Registry)
    {
        Error = TEXT("The brawl needs the approved content and the Demo world registry.");
        return false;
    }
    const FLDDemoContentDefinitions& Content = DemoContent->Get();
    const FLDMapBinding* Capture = Registry->Resolve(FName(*Content.World.CaptureId), Registry->Generation);
    if (!Capture)
    {
        Error = TEXT("The brawl arena stands around the flagpole, which is not bound to registered ground.");
        return false;
    }
    const FLDBrawlRules Rules = FLDBrawlRules::FromContent(Content.Parameters);
    Brawl.Begin(Rules, RosterOrder);
    BrawlCentreCm = Capture->Position;
    BrawlArenaView = FLDObjectiveView();
    BrawlArenaView.Serial = 1;
    BrawlArenaView.Kind = ELDObjectiveKind::Arena;
    BrawlArenaView.Phase = ELDObjectivePhase::Open;
    BrawlArenaView.AnchorId = FName(*Content.World.CaptureId);
    BrawlArenaView.CentreCm = BrawlCentreCm;
    BrawlArenaView.RadiusCm = float(Rules.ArenaRadiusCm);
    BrawlArenaView.OpensAtT = 0;
    BrawlArenaView.ClosesAtT = MAX_int64;
    BrawlRoundGrown = -1;
    BrawlCastsSeen.Reset();
    BrawlCastGate.Reset();
    // No hotspot vote, no world events: the arena is the whole match.
    bDailyArmed = false;
    Brawl.EnterPick(0);
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_BEGIN generation=%u seats=%d rounds=%d round_ms=%lld overtime_ms=%lld pick_ms=%lld arena=%s radius_cm=%.0f ring_cm=%.0f"),
        MatchContext.Generation, RosterOrder.Num(), Rules.Rounds, Rules.RoundMs, Rules.OvertimeMs, Content.Parameters.Brawl.PickMs,
        *LDLog::Cm(BrawlCentreCm), Rules.ArenaRadiusCm, Rules.SpawnRingCm);
    Error.Reset();
    return true;
}

int64 ALDGameMode::NextBrawlDueMs() const
{
    if (!bBrawlMatch || !IsGameplayWriteOpen(MatchContext)) { return MAX_int64; }
    int64 Due = MAX_int64;
    // The HUD flips to overtime and the deciding round stops exactly at its cap.
    if (const int64 Stop = Brawl.RespawnsStopAtMs(); Stop > AuthorityNowMs) { Due = FMath::Min(Due, Stop); }
    if (const int64 Cap = Brawl.CapAtMs(); Cap > 0) { Due = FMath::Min(Due, FMath::Max(Cap, AuthorityNowMs)); }
    return Due;
}

bool ALDGameMode::PlanBrawlSpots(TConstArrayView<FGuid> Order, TMap<FGuid, FLDLegalGround>& Out, FString& Error) const
{
    Out.Reset();
    const double Ring = Brawl.GetRules().SpawnRingCm;
    const int32 Count = FMath::Max(Order.Num(), 1);
    TArray<FVector> Taken;
    for (int32 Index = 0; Index < Order.Num(); ++Index)
    {
        // Even spacing; each round turns the ring by half a step so nobody always starts beside the same neighbours.
        const int32 Points = Count * 2;
        const int32 Slot = (Index * 2 + (Brawl.GetRound() % 2)) % Points;
        const FVector Point = LDBrawl::RingPoint(BrawlCentreCm, Ring, Slot, Points);
        FLDLegalGround Ground;
        if (!StandSpotNear(Point, Taken, Ground) && !StandSpotNear(BrawlCentreCm, Taken, Ground))
        {
            Error = FString::Printf(TEXT("The brawl ring has no legal ground near %s."), *LDLog::Cm(Point));
            return false;
        }
        UE_LOG(LogLDMatch, Display, TEXT("LD_STAND_SPOT contender=%s brawl=1 round=%d to=%s"), *LDLog::Id(Order[Index]), Brawl.GetRound() + 1,
            *LDLog::Cm(Ground.FootCm));
        Taken.Add(Ground.FootCm);
        Out.Add(Order[Index], MoveTemp(Ground));
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::BrawlRespawnSpot(const FGuid& Contender, FLDLegalGround& Out) const
{
    TArray<FVector> Others;
    for (const FGuid& Id : RosterOrder)
    {
        FLDCombatBodyRef Body;
        FVector Foot;
        if (Id != Contender && ReadLivingBody(Id, Body, Foot)) { Others.Add(Foot); }
    }
    const double Ring = Brawl.GetRules().SpawnRingCm;
    const int32 Best = LDBrawl::FarthestRingPoint(BrawlCentreCm, Ring, LDBrawl::RingPoints, Others);
    return StandSpotNear(LDBrawl::RingPoint(BrawlCentreCm, Ring, Best, LDBrawl::RingPoints), Others, Out, true);
}

void ALDGameMode::EnterBrawlPick(uint8 RestIndex)
{
    Brawl.EnterPick(RestIndex);
    bPublicMatchDirty = true;
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PICK_OPEN generation=%u round=%u level=%d t=%lld"), MatchContext.Generation,
        uint32(RestIndex) + 1, Brawl.GetRules().LevelOf(RestIndex), AuthorityNowMs);
}

void ALDGameMode::EnterBrawlRound(uint8 Segment, int64 AtMs)
{
    Brawl.BeginRound(Segment, AtMs);
    bPublicMatchDirty = true;
    FString Lives;
    for (const FLDBrawlState::FSeat& Seat : Brawl.GetSeats())
    {
        Lives += FString::Printf(TEXT("%s%s:%d/%d"), Lives.IsEmpty() ? TEXT("") : TEXT(","), *LDLog::Id(Seat.Contender), Seat.Score, Seat.Lives);
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROUND_BEGIN generation=%u round=%u deciding=%d at_ms=%lld level=%d seats=%s"),
        MatchContext.Generation, uint32(Segment) + 1, Brawl.IsDeciding() ? 1 : 0, AtMs, Brawl.GetRules().LevelOf(Segment), *Lives);
}

bool ALDGameMode::GrowBrawlRound(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Development)
    {
        Error = TEXT("The brawl grows through the development domain.");
        return false;
    }
    const FLDBrawlRules& Rules = Brawl.GetRules();
    if (IsRestPhase(MatchContext) && int32(Timeline.GetRestIndex()) > BrawlRoundGrown)
    {
        const int32 Round = Timeline.GetRestIndex();
        if (!Development->BrawlEnterRound(Round, Rules.LevelOf(Round), Rules.OffersPerRound, Permit, Error)) { return false; }
        BrawlRoundGrown = Round;
    }
    return Development->BrawlAllocate(Permit, Error);
}

bool ALDGameMode::BrawlOffersResolved() const
{
    TArray<FGuid> Present = RosterOrder;
    Present.RemoveAll([this](const FGuid& Id) { return !IsMemberPresent(Id); });
    return Development && Development->OffersResolved(Present);
}

bool ALDGameMode::NoteBrawlDeath(const FLDCommittedDeath& Fact, const FVector& VictimFootCm, FLDCaptureEligibilityEvent& Died)
{
    const FGuid Victim = Fact.Key.Victim.EntityId;
    const FGuid Killer = Died.KillCause == ELDKillCause::Contender ? Died.CreditContender : FGuid();
    TArray<TTuple<FGuid, int32, int64>> Hits;
    TSet<FGuid> Participants;
    int32 LongestBeforeMs = 0;
    for (const FLDRecapHit& Hit : Fact.RecapHits)
    {
        if (!Hit.Contender.IsValid()) { continue; }
        Hits.Emplace(Hit.Contender, Hit.BeforeMs, Hit.HealthP2 + Hit.ShieldP2);
        if (Hit.BeforeMs <= Brawl.GetRules().AssistWindowMs)
        {
            Participants.Add(Hit.Contender);
            LongestBeforeMs = FMath::Max(LongestBeforeMs, Hit.BeforeMs);
        }
    }
    const TArray<FGuid> Assisters = LDBrawl::Assisters(Brawl.GetRules(), Victim, Killer, Fact.RecapMaxHealthP2, Hits);
    const int32 RoundBefore = Brawl.GetRound();
    const FLDBrawlKO KO = Brawl.NoteKO(Victim, Killer, Assisters, Fact.OccurredAtMs);
    const bool bRespawns = Brawl.RespawnsAfterDeath(Victim, Fact.OccurredAtMs);
    // The brawl's own credit: only the assisters that met its rule show in the feed.
    Died.Assisters = Assisters;
    bPublicMatchDirty = true;
    const double FromCentre = FVector::Dist2D(VictimFootCm, BrawlCentreCm);
    FString AssistText;
    for (const FGuid& Id : Assisters) { AssistText += (AssistText.IsEmpty() ? TEXT("") : TEXT(",")) + LDLog::Id(Id); }
    // Step 1 telemetry: how long the kill took (first hit of the window to the KO), how many fought over it, what landed it
    // and where (edge_bp: the victim's distance from the centre over the arena radius).
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_KO t=%lld round=%d deciding=%d victim=%s killer=%s assisters=%s points=%d crown_kill=%d eliminated=%d lives=%d respawns=%d ttk_ms=%d participants=%d fatal=%s victim_level=%u edge_bp=%d crown=%s"),
        Fact.OccurredAtMs, RoundBefore + 1, Brawl.IsDeciding() ? 1 : 0, *LDLog::Id(Victim), *LDLog::Id(Killer),
        AssistText.IsEmpty() ? TEXT("-") : *AssistText, KO.KillerPoints, KO.bCrownKill ? 1 : 0, KO.bEliminated ? 1 : 0, KO.LivesLeft,
        bRespawns ? 1 : 0, LongestBeforeMs, Participants.Num(), *LDLog::Source(Fact.ReleasedSource),
        uint32(Fact.RewardBasis.VictimLevelAtDeath), int32(FromCentre * 10000. / FMath::Max(1., Brawl.GetRules().ArenaRadiusCm)),
        *LDLog::Id(Brawl.GetCrown()));
    return bRespawns;
}

bool ALDGameMode::CloseBrawlIfDue(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Brawl.IsDeciding() || Timeline.IsCountdownPaused()) { return true; }
    const int64 Now = Permit.GetBoundary().AtMs;
    const bool bAnyone = RosterOrder.ContainsByPredicate([this](const FGuid& Id) { return IsMemberPresent(Id); });
    if (bAnyone && !Brawl.IsDecided(Now)) { return true; }
    if (HasPendingRewardRetries()) { return true; }
    const FGuid King = Brawl.Settle(Now);
    const FLDContenderRecord* Record = King.IsValid() ? FindContender(King) : nullptr;
    const bool bCrowned = Record && !Record->bLeft && bAnyone;
    const int64 EndedAt = FMath::Min(Now, Brawl.CapAtMs());
    FString Places;
    for (const FLDBrawlState::FSeat& Seat : Brawl.GetSeats())
    {
        Places += FString::Printf(TEXT("%s%s:p%u/s%d/l%d"), Places.IsEmpty() ? TEXT("") : TEXT(","), *LDLog::Id(Seat.Contender),
            uint32(Seat.Place), Seat.Score, Seat.Lives);
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_END generation=%u winner=%s capped=%d at_ms=%lld duration_ms=%lld places=%s"),
        MatchContext.Generation, *LDLog::Id(bCrowned ? King : FGuid()), Now >= Brawl.CapAtMs() ? 1 : 0, EndedAt,
        EndedAt - MatchStartedAtMs, *Places);
    return TryCloseMatch(bCrowned ? ELDMatchEndReason::ScoreReached : ELDMatchEndReason::NoChampion, bCrowned ? King : FGuid(),
        EndedAt, Error);
}

void ALDGameMode::FillBrawlResult(FLDResultView& View) const
{
    View.bBrawl = true;
    for (FLDResultRow& Row : View.Rows)
    {
        const FLDBrawlState::FSeat* Seat = Brawl.GetSeats().FindByPredicate([&Row](const FLDBrawlState::FSeat& S)
            { return S.Contender == Row.ContenderId; });
        if (!Seat) { continue; }
        Row.BrawlPlace = Seat->Place;
        Row.BrawlScore = Seat->Score;
        // The result page's standing column reads the brawl score; it has no reach instant of its own.
        Row.TurfScore = FMath::Max(0, Seat->Score);
        Row.TurfReachedAtMs = Row.TurfScore > 0 ? View.EndedAtMs : 0;
        Row.Kills = Seat->Kills;
        Row.Deaths = Seat->Deaths;
        Row.Assists = Seat->Assists;
    }
}

void ALDGameMode::LogBrawlCasts()
{
    if (!bBrawlMatch || !Combat || !IsGameplayWriteOpen(MatchContext) || !BrawlCastGate.Due(AuthorityNowMs)) { return; }
    const FLDBuildLedger& Ledger = Combat->GetBuildLedger();
    for (const FGuid& Id : RosterOrder)
    {
        const TArray<FLDBlueprintVersion>* Versions = Ledger.Find(Id);
        if (!Versions) { continue; }
        int64 Casts = 0, Damage = 0, Taken = 0;
        for (const FLDBlueprintVersion& Version : *Versions)
        {
            Casts += Version.Facts[int32(ELDBlueprintFact::AbilityCasts)].Value;
            Damage += Version.Facts[int32(ELDBlueprintFact::DamageToContenders)].Value;
            Taken += Version.Facts[int32(ELDBlueprintFact::DamageTaken)].Value;
        }
        TPair<int64, int64>& Seen = BrawlCastsSeen.FindOrAdd(Id, TPair<int64, int64>(0, 0));
        if (Casts > Seen.Key || Damage > Seen.Value)
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_CAST t=%lld round=%d contender=%s casts=%lld damage_p2=%lld taken_p2=%lld"),
                AuthorityNowMs, Brawl.GetRound() + 1, *LDLog::Id(Id), Casts - Seen.Key, Damage - Seen.Value, Taken);
        }
        Seen = TPair<int64, int64>(Casts, Damage);
    }
}
