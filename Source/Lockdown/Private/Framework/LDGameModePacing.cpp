#include "Framework/LDGameMode.h"
#include "Framework/LDFieldRewardEvents.h"
#include "AI/LDOpponentPolicy.h"
#include "Evaluation/LDEvaluationSeeds.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDBrawlArena.h"
#include "World/LDCampDirector.h"
#include "World/LDFieldEcology.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"

// P6 field pacing (spec §10-§11): the hotspot vote and its periodic triggers, the mid-field objectives (spray mini flags and
// the arena), the death screen's spawn choice, delivery lockers and the second-hand dealer.
// The rules are pure (World/LDFieldPacing.h); this file feeds them the committed feet and pays their rewards through the
// growth composite. Every timer is field progress T, so a rest pauses them like the other field timers.

namespace LDGameModePacingDetail
{
uint64 SeedOf(const FGuid& Match, uint64 Salt)
{
    return LDAirdrop::Mix((uint64(Match.A) << 32 | Match.B) ^ LDAirdrop::Mix((uint64(Match.C) << 32 | Match.D) + Salt));
}

double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

// One line per objective row's phase change, its end included. At the arena's close: how many contenders stood alive inside
// and how many had scored damage inside, so a winnerless arena tells an empty circle from one nobody fought in.
const TCHAR* KindName(ELDObjectiveKind Kind)
{
    switch (Kind)
    {
    case ELDObjectiveKind::Arena: return TEXT("arena");
    case ELDObjectiveKind::Escort: return TEXT("escort");
    case ELDObjectiveKind::MiniFlag: return TEXT("mini_flag");
    default: return TEXT("none");
    }
}

void LogObjectiveRow(const FLDObjectiveState& Objective, const FLDObjectiveView& View, int64 T,
    const TArray<LDFieldPacing::FPresence>* Living = nullptr)
{
    FString Close;
    if (Living)
    {
        int32 Inside = 0;
        for (const LDFieldPacing::FPresence& Presence : *Living)
        {
            Inside += View.ContainsFoot(Presence.FootCm) ? 1 : 0;
        }
        Close = FString::Printf(TEXT(" inside=%d entrants=%d scorers=%d close=%s"), Inside, Objective.ArenaEntrants.Num(), Objective.ArenaDamageP2.Num(),
            T >= View.ClosesAtT ? TEXT("timeout") : View.Winner.IsValid() ? TEXT("last_standing") : TEXT("empty"));
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_OBJECTIVE serial=%u slot=%u kind=%s phase=%u anchor=%s rows=%d field_t_ms=%lld winner=%s%s"),
        View.Serial, uint32(View.Slot), KindName(View.Kind), uint32(View.Phase), *View.AnchorId.ToString(), Objective.Views.Num(), T,
        *LDLog::Id(View.Winner), *Close);
}

void LogObjective(const FLDObjectiveState& Objective, int64 T)
{
    for (const FLDObjectiveView& View : Objective.Views) { LogObjectiveRow(Objective, View, T); }
}
}

void ALDGameMode::ResetPacing()
{
    SegmentDaily.Init(ELDDailyModifier::None, LDPacing::DailySegments);
    DailyVote = FDailyVote();
    DailyWind = FVector2D::ZeroVector;
    DailySwapPairs.Reset();
    DailySwapAtCm.Reset();
    DailyTethers.Reset();
    DailyMarks.Reset();
    DailyMarksAtMs = -1;
    DailyFiredT = -1;
    DailyWarnedT = -1;
    DailyBounty.Invalidate();
    RainDrop = FLDAirdropState();
    RainSegment = -1;
    PotatoHolder.Invalidate();
    PotatoExplodeT = -1;
    PotatoNextT = -1;
    PotatoPasser.Invalidate();
    PotatoPasserUntilMs = 0;
    PotatoSegment = -1;
    PotatoSerial = 0;
    bDailyArmed = false;
    OvertimeDaily = ELDDailyModifier::None;
    OvertimeDailyAtMs = 0;
    Objective = FLDObjectiveState();
    Escort.Reset();
    PacingLockerPoints.Reset();
    RestDummies.Reset();
    bObjectiveRewardOwed = false;
    ObjectiveRewardScale = 1;
    Lockers = FLDLockerState();
    Peddler = FLDPeddlerPlan();
    SpawnChoices.Reset();
    ScoutCamps.Reset();
    ScoutCampsAtMs = -1;
    ObjectiveTakeovers.Reset();
    PacingControlled.Reset();
    PacingSprayBroken.Reset();
    PacingCheckedAtMs = 0;
    BountyDeaths.Reset();
    TrendingRuns.Reset();
    BountyPools.Reset();
    ArenaFloorOwed.Reset();
    PointOrbEvents.Reset();
    PointOrbOwners.Reset();
    PendingOrbBursts.Reset();
}

bool ALDGameMode::InitializePacing(FString& Error)
{
    using namespace LDGameModePacingDetail;
    ResetPacing();
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    if (!DemoContent || !Registry || !Geometry || !MatchContext.LedgerMatch.IsValid())
    {
        Error = TEXT("Field pacing needs the approved content, the registered Demo world and the match identity.");
        return false;
    }
    const FLDDemoContentDefinitions& Content = DemoContent->Get();
    const auto& P = Content.Parameters;
    bDailyArmed = !bDevDailyOff;
#if WITH_DEV_AUTOMATION_TESTS
    // Build evaluation (-LDBuildEvaluation only): an armed Case plays without hotspots. They change movement, knockback,
    // vision and positions, so a voted one would be an uncontrolled factor of the Case.
    if (LDEvaluationSeeds::Armed()) { bDailyArmed = false; }
#endif
    TArray<LDFieldPacing::FPoint> Flags, LockerPoints;
    TArray<FName> CampAnchors;
    for (const FLDDemoWorldAnchor& Anchor : Geometry->Anchors)
    {
        const FName Id(*Anchor.Id);
        if (Anchor.Kind == ELDDemoWorldAnchorKind::Camp) { CampAnchors.Add(Id); continue; }
        if (Anchor.Kind != ELDDemoWorldAnchorKind::MiniFlag) { continue; }
        const FLDMapBinding* Binding = Registry->Resolve(Id, Registry->Generation);
        if (!Binding)
        {
            Error = FString::Printf(TEXT("Layout point '%s' is not bound to registered ground."), *Anchor.Id);
            return false;
        }
        Flags.Add({Id, Binding->Position});
    }
    const FLDMapBinding* Capture = Registry->Resolve(FName(*Content.World.CaptureId), Registry->Generation);
    FLDObjectiveState::FPlan Acts;
    if (!Capture
        || !LDFieldEcology::ResolveLockerPoints(*Registry, *DemoContent, LockerPoints, Error)
        || !Lockers.Begin(P, LockerPoints, SeedOf(MatchContext.LedgerMatch, 0x10CC), Error)
        || !PlanObjectiveActs(Flags, LockerPoints, Acts, Error)
        || !Objective.Begin(P, Flags, Capture->Position, SeedOf(MatchContext.LedgerMatch, 0x0B1E), Error, &Acts)
        || !Peddler.Plan(P, CampAnchors, SeedOf(MatchContext.LedgerMatch, 0x9EDD), Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Field pacing needs the flagpole anchor."); }
        return false;
    }
    PacingLockerPoints = LockerPoints;
    FString Stocked;
    for (const FLDLockerState::FLocker& Locker : Lockers.Lockers) { Stocked += (Stocked.IsEmpty() ? TEXT("") : TEXT(",")) + Locker.Point.Id.ToString(); }
    UE_LOG(LogLDWorld, Display, TEXT("LD_PACING_BEGIN generation=%u hotspots=%d lockers=%s peddler_t_ms=%lld peddler_camp=%s"),
        MatchContext.Generation, bDailyArmed ? 1 : 0, *Stocked, Peddler.AppearT, *Peddler.CampAnchor.ToString());
    Error.Reset();
    return true;
}

int64 ALDGameMode::NextPacingDueMs() const
{
    using namespace LDGameModePacingDetail;
    if (!IsFieldRunning() || IsShowdown() || !DemoContent) { return MAX_int64; }
    const int64 T = GetFieldNowMs();
    int64 Due = FMath::Min(Objective.NextDueT(T), Lockers.NextDueT(T));
    if (!Peddler.bSpawned && Peddler.AppearT > T) { Due = FMath::Min(Due, Peddler.AppearT); }
    if (Peddler.bSpawned && !Peddler.bGone && Peddler.LeaveT > T) { Due = FMath::Min(Due, Peddler.LeaveT); }
    Due = FMath::Min(Due, NextDailyTriggerT(T));
    for (const FPendingOrbBurst& Burst : PendingOrbBursts) { Due = FMath::Min(Due, FMath::Max(Burst.DueT, T + 1)); }
    int64 DueMs = Due == MAX_int64 ? MAX_int64 : FieldDueAuthorityMs(Due);
    // Phase 2B escort: its dock read and the box's life land on their own authority instants, like the final's emblem.
    if (Escort.IsRunning())
    {
        for (const auto& Pair : Escort.Rush.GetDeliveries())
        {
            if (Pair.Value.DueAtMs > AuthorityNowMs) { DueMs = FMath::Min(DueMs, Pair.Value.DueAtMs); }
        }
        if (const FLDEmblem* Box = Escort.Box(); Box && Box->ExpireAtMs > AuthorityNowMs) { DueMs = FMath::Min(DueMs, Box->ExpireAtMs); }
    }
    return DueMs;
}

void ALDGameMode::BuildPacingPresence(TArray<LDFieldPacing::FPresence>& Out) const
{
    Out.Reset();
    for (const FGuid& Id : RosterOrder)
    {
        FLDCombatBodyRef Body;
        FVector Foot;
        if (!IsMemberPresent(Id) || RestLives.Contains(Id) || !ReadLivingBody(Id, Body, Foot)) { continue; }
        LDFieldPacing::FPresence& Presence = Out.AddDefaulted_GetRef();
        Presence.Contender = Id;
        Presence.FootCm = Foot;
        Presence.bProtected = IsContenderProtected(Id);
        Presence.bControlled = PacingControlled.Contains(Id);
        Presence.bSprayHeld = Presence.bControlled && !PacingSprayBroken.Contains(Id);
        Presence.bDamaged = Combat && Combat->TookDamageSince(Body, PacingCheckedAtMs);
    }
    // 画地: a zone of a contender's own over an open mini flag contests it like standing inside.
    if (Combat)
    {
        for (const FLDObjectiveView& View : Objective.Views)
        {
            if (!View.IsOpenFlag()) { continue; }
            TArray<FGuid> Contesting;
            Combat->ReadZoneContests(FVector2D(View.CentreCm), View.RadiusCm, AuthorityNowMs, Contesting);
            for (LDFieldPacing::FPresence& Presence : Out)
            {
                if (Contesting.Contains(Presence.Contender)) { Presence.ZoneContestSlots |= uint8(1u << FMath::Min<uint8>(View.Slot, 7)); }
            }
        }
    }
}

bool ALDGameMode::AdvanceFieldPacing(const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !DemoContent || !Combat || !Camps)
    {
        Error = TEXT("Field pacing advances only under the current RespawnsAndWorld permit with Combat and the camp owner.");
        return false;
    }
    if (!IsFieldRunning() || IsShowdown()) { Error.Reset(); return true; }
    const int64 T = Timeline.FieldMsAt(Permit.GetBoundary().AtMs);
    const auto& P = DemoContent->Get().Parameters;
    if (Objective.Advance(T))
    {
        bPublicMatchDirty = true;
        LogObjective(Objective, T);
    }
    // Judge after the whole death batch, never while processing an individual kill (a mutual KO has no survivor).
    if (const FLDObjectiveView* Arena = Objective.ArenaView(); Arena && Arena->IsOpenArena())
    {
        TArray<LDFieldPacing::FPresence> Living;
        BuildPacingPresence(Living);
        if (Objective.SettleArena(T, Living))
        {
            const FLDObjectiveView& Settled = *Objective.ArenaView();
            bObjectiveRewardOwed = Settled.Winner.IsValid();
            ObjectiveRewardScale = FMath::Max(1, Objective.ArenaEntrants.Num());
            // Phase 2D: every other entrant whose damage inside reached OBJECTIVE.ArenaFloorDamage keeps the floor share.
            ArenaFloorOwed.Reset();
            if (P.Objective.ArenaFloorPoints > 0)
            {
                Objective.ArenaFloorEarners(Settled.Winner, P.Objective.ArenaFloorDamageP2, ArenaFloorOwed);
                ArenaFloorOwed.RemoveAll([this](const FGuid& Entrant) { return !IsMemberPresent(Entrant); });
            }
            bPublicMatchDirty = true;
            LogObjectiveRow(Objective, Settled, T, &Living);
        }
    }
    // Phase 2D: point orb bursts whose field T came (the Boss's fall).
    for (int32 Index = 0; Index < PendingOrbBursts.Num();)
    {
        if (T < PendingOrbBursts[Index].DueT) { ++Index; continue; }
        const FPendingOrbBurst Burst = PendingOrbBursts[Index];
        PendingOrbBursts.RemoveAt(Index);
        BurstPointOrbsNow(Burst);
    }
    // Spec §11.3: the dealer comes out once beside a camp, and leaves unkilled.
    if (!Peddler.bSpawned && T >= Peddler.AppearT && T < Peddler.LeaveT && T >= Peddler.RetryT)
    {
        bool bBlocked = false;
        if (!Camps->SpawnPeddler(Peddler.CampAnchor, Peddler.OffsetAngleRad, Cm(P.Explore.PeddlerOffsetCm), Permit, bBlocked, Error)) { return false; }
        Peddler.bSpawned = !bBlocked;
        // A blocked spot is searched again a second later, not on every step of the window.
        if (bBlocked) { Peddler.RetryT = T + 1000; }
        if (Peddler.bSpawned) { bPublicMatchDirty = true; }
    }
    if (Peddler.bSpawned && !Peddler.bGone && T >= Peddler.LeaveT)
    {
        if (!Camps->RetirePeddler(Permit, Error)) { return false; }
        Peddler.bGone = true;
    }
    if (!AdvanceDailyField(T, Permit, Error)) { return false; }
    // 摸底: the camp layer refreshes every MILESTONE.ScoutRefreshSec and reaches only the holders of the brains milestone.
    const int64 NowMs = Permit.GetBoundary().AtMs;
    RefreshZoneContestMasks(NowMs);
    RefreshOwnArenas();
    if (LDFieldPacing::ScoutRefreshDue(ScoutCampsAtMs, NowMs, P.Milestone.ScoutRefreshMs))
    {
        Camps->ReadScoutCamps(ScoutCamps);
        ScoutCampsAtMs = NowMs;
        for (const FGuid& Id : RosterOrder)
        {
            if (Combat->MilestoneTierOf(Id, ELDMilestoneStat::Brains) < 1) { continue; }
            if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
        }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::ClaimFieldPacing(const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !DemoContent || !Combat || !Development)
    {
        Error = TEXT("Field pacing claims need the current Transactions permit, Combat and the growth domain.");
        return false;
    }
    const int64 AtMs = Permit.GetBoundary().AtMs;
    ON_SCOPE_EXIT
    {
        PacingControlled.Reset();
        PacingSprayBroken.Reset();
        PacingCheckedAtMs = AtMs;
    };
    if (!IsFieldRunning() || IsShowdown())
    {
        Error.Reset();
        return true;
    }
    const auto& P = DemoContent->Get().Parameters;
    const int64 T = Timeline.FieldMsAt(AtMs);
    TArray<LDFieldPacing::FPresence> Living;
    BuildPacingPresence(Living);
    // Mini flag spray on every open flag (F1: two at once).
    bool bChanged = false;
    TArray<int32> Won;
    if (Objective.StepFlag(T, Living, bChanged, &Won))
    {
        for (const int32 Index : Won)
        {
            const FLDObjectiveView View = Objective.Views[Index];
            LogObjectiveRow(Objective, View, T);
            // Phase 2D headline: the sprayer's points and XP, then the flag's point orbs burst around it for anyone. Each flag
            // of a segment is its own event (its serial carries the slot).
            const uint64 Serial = uint64(View.Serial) | uint64(View.Slot) << 8;
            UE_LOG(LogLDWorld, Display, TEXT("LD_EVENT_REWARD event=mini_flag serial=%llu slot=%u contender=%s xp=%lld points=%d orbs=%d field_t_ms=%lld"),
                Serial, uint32(View.Slot), *LDLog::Id(View.Winner), P.Objective.FlagRewardXP, P.Objective.FlagPoints, P.Objective.FlagOrbs, T);
            if (!PayEventHeadline(View.Winner, LDFieldRewardEvent::MiniFlag, Serial, P.Objective.FlagRewardXP, ELDFieldRewardKind::MiniFlagOffer,
                View.CentreCm, P.Objective.FlagOrbs, 0, Permit, Error)) { return false; }
        }
    }
    if (bChanged) { bPublicMatchDirty = true; }
    // The arena winner's points and XP, and every qualifying entrant's floor share.
    const FLDObjectiveView* Arena = Objective.ArenaView();
    if (bObjectiveRewardOwed && Arena)
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_EVENT_REWARD event=arena serial=%u contender=%s xp=%lld points=%lld entrants=%d field_t_ms=%lld"),
            uint32(Arena->Serial), *LDLog::Id(Arena->Winner), P.Objective.ArenaRewardXP, P.Objective.ArenaWinnerPoints(ObjectiveRewardScale),
            ObjectiveRewardScale, T);
        if (!PayFieldReward(Arena->Winner, LDFieldRewardEvent::Arena, Arena->Serial, P.Objective.ArenaRewardXP, ELDFieldRewardKind::ArenaOffer,
            Permit, Error, ObjectiveRewardScale))
        { return false; }
        bObjectiveRewardOwed = false;
    }
    for (const FGuid& Entrant : ArenaFloorOwed)
    {
        const int32 Seat = RosterOrder.IndexOfByKey(Entrant);
        if (Seat == INDEX_NONE || !Arena) { continue; }
        UE_LOG(LogLDWorld, Display, TEXT("LD_EVENT_REWARD event=arena_floor serial=%u contender=%s xp=0 points=%d field_t_ms=%lld"),
            uint32(Arena->Serial), *LDLog::Id(Entrant), P.Objective.ArenaFloorPoints, T);
        if (!PayFieldReward(Entrant, LDFieldRewardEvent::ArenaFloor, uint64(Arena->Serial) << 8 | uint64(Seat + 1), 0,
            ELDFieldRewardKind::ArenaFloor, Permit, Error)) { return false; }
    }
    ArenaFloorOwed.Reset();
    // Phase 2B F3: the black-box escort.
    if (!StepEscort(Permit, T, Error)) { return false; }
    // Lockers: the public ones that are out, their channels and openings.
    TArray<TPair<int32, FGuid>> Opened;
    bool bLockerChanged = false;
    Lockers.Step(T, Living, Opened, bLockerChanged);
    if (bLockerChanged) { bPublicMatchDirty = true; }
    RefreshLockerOpeners();
    for (const TPair<int32, FGuid>& Open : Opened)
    {
        const FLDLockerState::FLocker& Locker = Lockers.Lockers[Open.Key];
        if (Locker.bCold)
        {
            // Phase 2B 冷区肥柜: the cold zone's high-value locker pays its XP and points (no card).
            UE_LOG(LogLDWorld, Display, TEXT("LD_LOCKER_OPEN locker=%s contender=%s prize=cold xp=%lld points=%d field_t_ms=%lld"),
                *Locker.Point.Id.ToString(), *LDLog::Id(Open.Value), P.Explore.ColdLockerRewardXP, P.Explore.ColdLockerPoints, T);
            if (!PayFieldReward(Open.Value, LDFieldRewardEvent::ColdLocker, uint64(Open.Key) + 1, P.Explore.ColdLockerRewardXP,
                ELDFieldRewardKind::ColdLocker, Permit, Error)) { return false; }
            continue;
        }
        UE_LOG(LogLDWorld, Display, TEXT("LD_LOCKER_OPEN locker=%s contender=%s prize=points field_t_ms=%lld"), *Locker.Point.Id.ToString(),
            *LDLog::Id(Open.Value), T);
        if (!PayFieldReward(Open.Value, LDFieldRewardEvent::Locker, uint64(Open.Key) + 1, 0, ELDFieldRewardKind::LockerOffer, Permit, Error))
        { return false; }
    }
    Error.Reset();
    return true;
}

void ALDGameMode::RefreshOwnArenas()
{
    const FLDObjectiveView* Arena = Objective.ArenaView();
    const bool bOpen = Arena && Arena->IsOpenArena() && IsFieldRunning() && !IsShowdown();
    if (!bOpen && OwnArenas.IsEmpty()) { return; }
    TArray<LDFieldPacing::FPresence> Living;
    if (bOpen) { BuildPacingPresence(Living); }
    for (const FGuid& Id : RosterOrder)
    {
        const FLDObjectiveState::FOwnArena Now = bOpen ? Objective.OwnArena(Id, Living) : FLDObjectiveState::FOwnArena();
        const FLDObjectiveState::FOwnArena* Known = OwnArenas.Find(Id);
        if (Known ? *Known == Now : Now == FLDObjectiveState::FOwnArena()) { continue; }
        OwnArenas.Add(Id, Now);
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
    if (!bOpen) { OwnArenas.Reset(); }
}

void ALDGameMode::RefreshLockerOpeners()
{
    TArray<FGuid> Now;
    if (IsFieldRunning() && !IsShowdown())
    {
        for (const FGuid& Id : RosterOrder) { if (Lockers.IsOpening(Id)) { Now.Add(Id); } }
    }
    TArray<FGuid> Changed;
    for (const FGuid& Id : Now) { if (!LockerOpeners.Contains(Id)) { Changed.Add(Id); } }
    for (const FGuid& Id : LockerOpeners) { if (!Now.Contains(Id)) { Changed.Add(Id); } }
    LockerOpeners = MoveTemp(Now);
    for (const FGuid& Id : Changed)
    {
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
}

void ALDGameMode::NoteContenderDamage(const FGuid& Attacker, const FGuid& Victim, int64 DamageP2)
{
    const FLDObjectiveView* Arena = Objective.ArenaView();
    if (!Arena || !Arena->IsOpenArena() || !IsFieldRunning()) { return; }
    FLDCombatBodyRef AttackerBody, VictimBody;
    FVector AttackerFoot, VictimFoot;
    // Spec §10.3: only damage dealt while both stand inside the circle counts.
    if (Attacker == Victim || !ReadLivingBody(Attacker, AttackerBody, AttackerFoot) || !ReadLivingBody(Victim, VictimBody, VictimFoot)
        || !Arena->ContainsFoot(AttackerFoot) || !Arena->ContainsFoot(VictimFoot)) { return; }
    Objective.NoteArenaDamage(Attacker, DamageP2, GetFieldNowMs());
}

const FLDObjectiveView* ALDGameMode::ArenaFenceFor(const FLDCombatBodyRef& Body) const
{
    const FLDObjectiveView* Arena = Objective.ArenaView();
    return Arena && Arena->IsOpenArena() && Body.Victim.Kind == ELDVictimKind::Contender && IsFieldRunning() && !IsShowdown()
        && !RestLives.Contains(Body.Victim.EntityId) ? Arena : nullptr;
}

int64 ALDGameMode::ArenaCooldownHasteBp(const FGuid& Contender) const
{
    // Phase 2B 擂台战意: every contender standing in the open arena (entered through the rails, alive on the field).
    const FLDObjectiveView* Arena = Objective.ArenaView();
    FLDCombatBodyRef Body;
    FVector Foot;
    if (!DemoContent || !Arena || !Arena->IsOpenArena() || !IsFieldRunning() || IsShowdown() || RestLives.Contains(Contender)
        || !ReadLivingBody(Contender, Body, Foot) || !Arena->ContainsFoot(Foot)) { return 0; }
    return FMath::Max<int64>(0, DemoContent->Get().Parameters.Objective.ArenaCooldownHasteBp);
}

bool ALDGameMode::ArenaBlocksTeleport(const FLDCombatBodyRef& Body, const FVector& FromFoot, const FVector& ToFoot) const
{
    const FLDObjectiveView* Fence = ArenaFenceFor(Body);
    if (Fence && Fence->BlocksTeleport(FromFoot, ToFoot)) { return true; }
    if (!IsBrawlMode() || Body.Victim.Kind != ELDVictimKind::Contender) { return false; }
    // 淫人王: no blink or swap leaves a ring over its standing rails or through a gap.
    const ALDBrawlArena* Ring = ALDBrawlArena::HoldingAt(GetWorld(), FromFoot);
    return Ring && LDBrawlArena::IsInside(Ring->ToLocal(FromFoot), LDBrawlArena::RingRadiusCm)
        && !LDBrawlArena::IsInside(Ring->ToLocal(ToFoot), LDBrawlArena::RingRadiusCm);
}

FVector ALDGameMode::BoundTravel(const FLDCombatBodyRef& Body, const FVector& From, const FVector& To) const
{
    const FLDObjectiveView* Fence = ArenaFenceFor(Body);
    const FVector Bound = Fence ? Fence->FenceTravel(From, To) : To;
    if (!IsBrawlMode() || Body.Victim.Kind != ELDVictimKind::Contender) { return Bound; }
    const ALDBrawlArena* Ring = ALDBrawlArena::HoldingAt(GetWorld(), From);
    return Ring ? Ring->HoldTravel(From, Bound) : Bound;
}

void ALDGameMode::OpenSpawnChoice(const FGuid& Contender, uint32 Life, int64 AtMs, int64 RespawnAtMs)
{
    using namespace LDGameModePacingDetail;
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!DemoContent || !Registry || !Registry->Enabled()) { return; }
    const auto& Content = DemoContent->Get();
    FLDSpawnChoice& Choice = SpawnChoices.Add(Contender);
    Choice.Life = Life;
    Choice.Chosen = INDEX_NONE;
    if (Showdown.bStarted)
    {
        // App Spec §2.2: a final death picks any of the five respawns along the turf-to-gate route, in route order,
        // until it stands up again.
        Choice.Candidates.Reset();
        for (int32 Index = 0; Index < LDDemoWorld::FinalRespawns; ++Index) { Choice.Candidates.Add(FName(*LDDemoWorld::FinalRespawnId(Index))); }
        Choice.DeadlineMs = AtMs + ShowdownRules.RespawnMs;
        // SHOWDOWN.RespawnGate*: the ones beside a gate an emblem threatens are sealed (re-judged every boundary until it
        // stands up); they stay listed, so every row keeps its number and its key.
        GuardFinalSpawnChoice(Contender);
    }
    else
    {
        LDFieldPacing::DrawCandidates(SeedOf(MatchContext.LedgerMatch, 0x5BA7), uint64(Contender.A ^ Contender.D) * 1315423911ull + Life,
            Registry->FieldSpawnAnchors(), Content.Parameters.SpawnChoiceCount, Choice.Candidates);
        // The choice stays open, and can be changed, until the body stands up (never shorter than LIFE.SpawnChoiceSec).
        Choice.DeadlineMs = FMath::Max(AtMs + Content.Parameters.SpawnChoiceMs, RespawnAtMs);
    }
    // Spec §13: an opponent AI chooses at once.
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.State.ContenderId == Contender && Pair.Value.Kind != ELDContenderKind::Human) { ChooseSpawnForAI(Contender); }
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_SPAWN_CHOICE_OPEN contender=%s life=%u candidates=%s,%s"), *LDLog::Id(Contender), Life,
        Choice.Candidates.IsValidIndex(0) ? *Choice.Candidates[0].ToString() : TEXT("-"),
        Choice.Candidates.IsValidIndex(1) ? *Choice.Candidates[1].ToString() : TEXT("-"));
}

bool ALDGameMode::GuardFinalSpawnChoice(const FGuid& Contender)
{
    FLDSpawnChoice* Choice = SpawnChoices.Find(Contender);
    const FLDLifeRecord* Record = Lives.Find(Contender);
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Choice || !Record || Record->Phase != ELDLifePhase::Dead || Choice->Life != Record->Life || !Showdown.bStarted
        || !TurfRush.IsActive() || !DemoContent || !Registry) { return false; }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    const auto RationalCm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    // SC-06: only what every player sees: each emblem's public place (a carried one at its public sonar marker, exactly as
    // FLDEmblemView::PositionCm publishes it) and the gates a carrier reads at (public: FLDEmblemView's delivery fields).
    TArray<FVector> EmblemsCm;
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        const FVector* Marker = Emblem.IsCarried() ? TurfMarkerCm.Find(Emblem.Serial) : nullptr;
        EmblemsCm.Add(Marker ? *Marker : Emblem.PositionCm);
    }
    TArray<FName> ReadingGates;
    for (const auto& Pair : TurfRush.GetDeliveries()) { ReadingGates.Add(Pair.Value.Gate); }
    TArray<FVector2D> Threatened;
    LDTurfRush::ThreatenedGates(TurfRush.GetGates(), EmblemsCm, ReadingGates, RationalCm(P.ShowdownRespawnGateThreatCm), Threatened);
    TArray<FName> RouteRespawns;
    TArray<FVector> RespawnsCm;
    for (int32 Index = 0; Index < LDDemoWorld::FinalRespawns; ++Index)
    {
        const FName Anchor(*LDDemoWorld::FinalRespawnId(Index));
        RouteRespawns.Add(Anchor);
        const FLDMapBinding* Binding = Registry->Resolve(Anchor, Registry->Generation);
        RespawnsCm.Add(Binding ? Binding->Position : FVector(MAX_flt));
    }
    TArray<int32> Kept;
    LDTurfRush::GuardRespawns(RespawnsCm, Threatened, RationalCm(P.ShowdownRespawnGateGuardCm),
        int32(FMath::Clamp<int64>(P.ShowdownRespawnGateKeepCount, 1, LDDemoWorld::FinalRespawns)), Kept);
    static_assert(LDPacing::MaxSpawnChoices <= 8, "The sealed mask holds one bit per spawn candidate.");
    uint8 Sealed = 0;
    for (int32 Index = 0; Index < RespawnsCm.Num(); ++Index) { if (!Kept.Contains(Index)) { Sealed |= uint8(1u << Index); } }
    // A choice opened before the final takes the route's respawns. His pick stays while it is open; a sealed one moves to the
    // first open respawn unless he picks again.
    const bool bRouteTaken = Choice->Candidates != RouteRespawns;
    if (bRouteTaken)
    {
        Choice->Candidates = MoveTemp(RouteRespawns);
        Choice->Chosen = INDEX_NONE;
    }
    if (!Choice->Seal(Sealed) && !bRouteTaken) { return false; }
    FString Names;
    for (const int32 Index : Kept) { Names += (Names.IsEmpty() ? TEXT("") : TEXT(",")) + Choice->Candidates[Index].ToString(); }
    UE_LOG(LogLDMatch, Display, TEXT("LD_FINAL_RESPAWN_GUARD contender=%s life=%u threatened_gates=%d candidates=%s chosen=%s"),
        *LDLog::Id(Contender), Choice->Life, Threatened.Num(), *Names, *Choice->Resolved().ToString());
    return true;
}

ELDSpawnChoiceResult ALDGameMode::ChooseSpawnForAI(const FGuid& Contender)
{
    FLDSpawnChoice* Choice = SpawnChoices.Find(Contender);
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Choice || !Registry || Choice->Candidates.IsEmpty()) { return ELDSpawnChoiceResult::NoChoice; }
    // Only the open candidates are judged (a sealed final respawn is listed, never used); OpenAt holds their numbers.
    TArray<FVector> Positions, Goals;
    TArray<int32> OpenAt;
    for (int32 Index = 0; Index < Choice->Candidates.Num(); ++Index)
    {
        if (Choice->IsSealed(Index)) { continue; }
        const FLDMapBinding* Binding = Registry->Resolve(Choice->Candidates[Index], Registry->Generation);
        Positions.Add(Binding ? Binding->Position : FVector(MAX_flt));
        OpenAt.Add(Index);
    }
    if (OpenAt.IsEmpty()) { return ELDSpawnChoiceResult::NoChoice; }
    // The nearest public goal: in the final a loose emblem or a carried one's public marker (so 跑没影 still delays it),
    // else the turf; on the field an announced or open objective, else the flagpole.
    if (Showdown.bStarted)
    {
        // Phase 2F 预判复活点拦截: while a rival carries the emblem, the respawn ahead of his public marker on the main route
        // (his marker's age at the public base speed plus AI.InterceptLeadCm), else the one nearest the gate.
        const FLDEmblem* Carried = TurfRush.GetEmblems().FindByPredicate([&Contender](const FLDEmblem& Row)
            { return Row.IsCarried() && Row.Carrier != Contender; });
        const FVector* CarrierMarker = Carried ? TurfMarkerCm.Find(Carried->Serial) : nullptr;
        const FLDCarrierPing* Ping = Carried ? Chase.Pings.Find(Carried->Serial) : nullptr;
        if (CarrierMarker && DemoContent && !Chase.Routes.IsEmpty() && Chase.Routes[0].HasMain())
        {
            const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
            const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
            const int64 AgeMs = Ping && !Ping->bLive ? FMath::Max<int64>(0, AuthorityNowMs - Ping->PulseAtMs) : 0;
            const int32 Pick = LDOpponentPolicy::InterceptRespawn(Positions, Chase.Routes[0].Main, *CarrierMarker, AgeMs, Cm(P.MoveSpeedCmPerSec.Base),
                Cm(P.AI.InterceptLeadCm));
            if (OpenAt.IsValidIndex(Pick))
            {
                if (Choice->Chosen != OpenAt[Pick])
                {
                    UE_LOG(LogLDAI, Display, TEXT("LD_AI_RESPAWN_INTERCEPT t=%lld contender=%s carrier=%s prize=%llu respawn=%s marker=%s marker_age_ms=%lld respawn_along_cm=%.0f marker_along_cm=%.0f"),
                        AuthorityNowMs, *Contender.ToString(), *Carried->Carrier.ToString(), Carried->Serial, *Choice->Candidates[OpenAt[Pick]].ToString(),
                        *LDLog::Cm(*CarrierMarker), AgeMs, LDFieldEscort::ProjectAlongCm(Chase.Routes[0].Main, Positions[Pick]),
                        LDFieldEscort::ProjectAlongCm(Chase.Routes[0].Main, *CarrierMarker));
                }
                Choice->Chosen = OpenAt[Pick];
                return ELDSpawnChoiceResult::Chosen;
            }
        }
        for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
        {
            const FVector* Marker = Emblem.IsCarried() ? TurfMarkerCm.Find(Emblem.Serial) : nullptr;
            Goals.Add(Marker ? *Marker : Emblem.PositionCm);
        }
    }
    else
    {
        for (const FLDObjectiveView& View : Objective.Views)
        {
            if (View.IsLive()) { Goals.Add(View.GoalCm()); }
        }
    }
    if (Goals.IsEmpty() && DemoContent)
    {
        if (const FLDMapBinding* Capture = Registry->Resolve(FName(*DemoContent->Get().World.CaptureId), Registry->Generation)) { Goals.Add(Capture->Position); }
    }
    Choice->Chosen = OpenAt[FMath::Clamp(LDFieldPacing::NearestCandidate(Positions, Goals), 0, OpenAt.Num() - 1)];
    return ELDSpawnChoiceResult::Chosen;
}

ELDSpawnChoiceResult ALDGameMode::SubmitSpawnChoice(ALDPlayerController& Controller, uint32 Generation, uint32 Life, uint8 Index)
{
    const FGuid Id = ContenderId(&Controller);
    if (!Id.IsValid() || !IsMemberPresent(Id)) { return ELDSpawnChoiceResult::NotContender; }
    if (Generation != MatchContext.Generation) { return ELDSpawnChoiceResult::StaleMatch; }
    FLDSpawnChoice* Choice = SpawnChoices.Find(Id);
    const FLDLifeRecord* Record = Lives.Find(Id);
    if (!Choice || !Record || Record->Phase != ELDLifePhase::Dead || AuthorityNowMs > Choice->DeadlineMs)
    {
        return ELDSpawnChoiceResult::NoChoice;
    }
    if (Choice->Life != Life || Record->Life != Life) { return ELDSpawnChoiceResult::StaleLife; }
    if (!Choice->Candidates.IsValidIndex(Index)) { return ELDSpawnChoiceResult::OutOfRange; }
    if (Choice->IsSealed(Index)) { return ELDSpawnChoiceResult::Sealed; }
    Choice->Chosen = Index;
    UE_LOG(LogLDMatch, Display, TEXT("LD_SPAWN_CHOICE contender=%s life=%u anchor=%s"), *LDLog::Id(Id), Life, *Choice->Candidates[Index].ToString());
    SyncOwner(&Controller);
    return ELDSpawnChoiceResult::Chosen;
}

// ---- APP_SPEC §2.1 hotspots ----
// Each rest's planning window opens with a vote among DAILY.VoteCandidates hotspots for the next segment (R3 votes for the
// final). The vote closes at DAILY.VoteSec, when every human voted, or when the window ends; its winner rules that segment
// only. Typhoon gusts and swaps fire on the segment's own clock and are announced; livestream publishes every position.

ELDDailyModifier ALDGameMode::ActiveDaily() const
{
    if (!Timeline.IsActive() || MatchPhase == ELDMatchPhase::Rest || !Timeline.IsFieldRunning()) { return ELDDailyModifier::None; }
    const int32 Segment = Timeline.GetFieldSegment();
    return SegmentDaily.IsValidIndex(Segment) ? SegmentDaily[Segment] : ELDDailyModifier::None;
}

ELDDailyModifier ALDGameMode::SecondaryDaily() const
{
    return Showdown.bStarted && IsShowdown() && MatchPhase != ELDMatchPhase::Rest ? OvertimeDaily : ELDDailyModifier::None;
}

bool ALDGameMode::AdvanceOvertimeDaily(const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None)
    {
        Error = TEXT("The final's second hotspot joins only under the current RespawnsAndWorld permit.");
        return false;
    }
    Error.Reset();
    if (!bDailyArmed || !DemoContent || !Showdown.bStarted || !IsShowdown() || Timeline.IsCountdownPaused()) { return true; }
    // The hotspots this match already played (the final's own included) are drawn last.
    TArray<ELDDailyModifier> Played;
    for (const ELDDailyModifier Each : SegmentDaily) { if (Each != ELDDailyModifier::None) { Played.Add(Each); } }
    const int64 NowMs = Permit.GetBoundary().AtMs;
    const ELDDailyModifier Primary = ActiveDaily();
    if (!LDPacing::StepOvertimeDaily(NowMs, Showdown.EndsAtMs, DemoContent->Get().Parameters.ShowdownOvertimeDailyRemainingMs,
        SeedOf(MatchContext.LedgerMatch, 0x0DA1), Primary, Played, OvertimeDaily)) { return true; }
    OvertimeDailyAtMs = NowMs;
    bPublicMatchDirty = true;
    UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_OVERTIME generation=%u active=%s secondary=%s at_ms=%lld ends_at_ms=%lld"),
        MatchContext.Generation, LDPacing::DailyId(Primary), LDPacing::DailyId(OvertimeDaily), NowMs, Showdown.EndsAtMs);
    return true;
}

void ALDGameMode::CountDailyVoters(int32& Humans, int32& Voted) const
{
    Humans = 0;
    Voted = 0;
    for (const auto& Pair : Contenders)
    {
        const FLDContenderRecord& Record = Pair.Value;
        if (Record.bLeft || Record.bDisconnected || Record.Kind != ELDContenderKind::Human || !RosterOrder.Contains(Record.State.ContenderId)) { continue; }
        ++Humans;
        Voted += DailyVote.Ballots.Contains(Record.State.ContenderId) ? 1 : 0;
    }
}

void ALDGameMode::OpenDailyVote(uint8 Segment)
{
    using namespace LDGameModePacingDetail;
    const auto& D = DemoContent->Get().Parameters.Daily;
    DailyVote = FDailyVote();
    DailyVote.Segment = Segment;
    DailyVote.bHeld = true;
    TArray<ELDDailyModifier> Used;
    for (const ELDDailyModifier Modifier : SegmentDaily) { if (Modifier != ELDDailyModifier::None) { Used.Add(Modifier); } }
    // DEV panel: a preset hotspot is the only candidate wherever it is allowed, so the vote settles on it at once.
    if (DevDailyPreset != ELDDailyModifier::None && LDPacing::DailyAllowed(DevDailyPreset, Segment)) { DailyVote.Candidates.Add(DevDailyPreset); }
    else { LDPacing::DrawDailyCandidates(SeedOf(MatchContext.LedgerMatch, 0xD0E0 + Segment), Segment, D.VoteCandidates, Used, DailyVote.Candidates); }
    DailyVote.ClosesAtMs = FMath::Min(AuthorityNowMs + D.VoteMs, Timeline.GetStepEndsAtMs());
    DailyVote.bOpen = !DailyVote.Candidates.IsEmpty();
    FString Ids;
    for (const ELDDailyModifier Modifier : DailyVote.Candidates) { Ids += FString(Ids.IsEmpty() ? TEXT("") : TEXT(",")) + LDPacing::DailyId(Modifier); }
    UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_VOTE_OPEN generation=%u segment=%u candidates=%s closes_at_ms=%lld"), MatchContext.Generation,
        Segment, *Ids, DailyVote.ClosesAtMs);
    bPublicMatchDirty = true;
}

bool ALDGameMode::CloseDailyVote(FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (!DailyVote.bOpen) { Error.Reset(); return true; }
    if (!SegmentDaily.IsValidIndex(DailyVote.Segment))
    {
        Error = FString::Printf(TEXT("The hotspot vote names segment %u outside the match."), DailyVote.Segment);
        return false;
    }
    TArray<LDPacing::FDailyBallot> Ballots;
    for (int32 Order = 0; Order < RosterOrder.Num(); ++Order)
    {
        const FGuid& Id = RosterOrder[Order];
        const uint8* Choice = DailyVote.Ballots.Find(Id);
        if (!Choice) { continue; }
        const FLDGrowthBuild* Build = Development ? Development->FindBuild(Id) : nullptr;
        Ballots.Add({int32(*Choice), Build ? int32(Build->Level) : 0, Order});
    }
    DailyVote.Result = LDPacing::TallyDailyVote(DailyVote.Candidates, Ballots, SeedOf(MatchContext.LedgerMatch, 0xD0F0 + DailyVote.Segment));
    DailyVote.bOpen = false;
    SegmentDaily[DailyVote.Segment] = DailyVote.Result;
    UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_VOTE_CLOSE generation=%u segment=%u result=%s ballots=%d at_ms=%lld"), MatchContext.Generation,
        DailyVote.Segment, LDPacing::DailyId(DailyVote.Result), Ballots.Num(), AuthorityNowMs);
    bPublicMatchDirty = true;
    Error.Reset();
    return true;
}

bool ALDGameMode::AdvanceDailyVote(FString& Error)
{
    Error.Reset();
    if (!bDailyArmed || !DemoContent || !IsRestPhase(MatchContext)) { return true; }
    const uint8 Segment = Timeline.GetRestIndex();
    if (Timeline.IsRestBuildOpen() && (!DailyVote.bHeld || DailyVote.Segment != Segment) && SegmentDaily.IsValidIndex(Segment)
        && SegmentDaily[Segment] == ELDDailyModifier::None)
    {
        OpenDailyVote(Segment);
    }
    if (!DailyVote.bOpen) { return true; }
    int32 Humans = 0, Voted = 0;
    CountDailyVoters(Humans, Voted);
    const bool bDone = AuthorityNowMs >= DailyVote.ClosesAtMs || Humans == 0 || Voted >= Humans || DailyVote.Candidates.Num() == 1
        || !Timeline.IsRestBuildOpen();
    return bDone ? CloseDailyVote(Error) : true;
}

int64 ALDGameMode::NextDailyVoteDueMs() const
{
    if (!bDailyArmed || !IsRestPhase(MatchContext)) { return MAX_int64; }
    const uint8 Segment = Timeline.GetRestIndex();
    if (Timeline.IsRestBuildOpen() && (!DailyVote.bHeld || DailyVote.Segment != Segment) && SegmentDaily.IsValidIndex(Segment)
        && SegmentDaily[Segment] == ELDDailyModifier::None)
    {
        return AuthorityNowMs;
    }
    if (!DailyVote.bOpen) { return MAX_int64; }
    int32 Humans = 0, Voted = 0;
    CountDailyVoters(Humans, Voted);
    return Humans == 0 || Voted >= Humans || DailyVote.Candidates.Num() == 1 ? AuthorityNowMs : DailyVote.ClosesAtMs;
}

ELDDailyVoteResult ALDGameMode::SubmitDailyVote(ALDPlayerController& Controller, uint32 Generation, uint8 Segment, uint8 Choice)
{
    const FGuid Id = ContenderId(&Controller);
    if (!Id.IsValid() || !IsMemberPresent(Id)) { return ELDDailyVoteResult::NotContender; }
    if (Generation != MatchContext.Generation) { return ELDDailyVoteResult::StaleMatch; }
    const FLDContenderRecord* Record = nullptr;
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.State.ContenderId == Id) { Record = &Pair.Value; break; }
    }
    if (!Record || Record->bLeft || Record->Kind != ELDContenderKind::Human) { return ELDDailyVoteResult::NotContender; }
    if (DailyVote.bHeld && Segment != DailyVote.Segment) { return ELDDailyVoteResult::StaleVote; }
    if (!DailyVote.bOpen || !IsRestPhase(MatchContext) || AuthorityNowMs >= DailyVote.ClosesAtMs) { return ELDDailyVoteResult::NotOpen; }
    if (Choice >= DailyVote.Candidates.Num()) { return ELDDailyVoteResult::BadChoice; }
    const uint8* Before = DailyVote.Ballots.Find(Id);
    if (!Before || *Before != Choice)
    {
        DailyVote.Ballots.Add(Id, Choice);
        bPublicMatchDirty = true;
        UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_VOTE contender=%s segment=%u choice=%s"), *LDLog::Id(Id), Segment,
            LDPacing::DailyId(DailyVote.Candidates[Choice]));
    }
    return ELDDailyVoteResult::Accepted;
}

bool ALDGameMode::DailySegmentBounds(int64 T, int64& Start, int64& End) const
{
    if (!DemoContent) { return false; }
    const auto& P = DemoContent->Get().Parameters;
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        Start = LDPacing::FieldSegmentStartMs(P, Segment);
        End = LDPacing::FieldSegmentEndMs(P, Segment);
        if (End > Start && T >= Start && T < End) { return true; }
    }
    return false;
}

namespace LDGameModePacingDetail
{
// 悬赏 and 烫手山芋 marks refresh this often (a presentation rate, not a rule number).
constexpr int64 DailyMarkRefreshMs = 250;
// The periodic hotspots: typhoon gusts and swaps fire every interval, announced Warn before.
bool DailyPeriod(ELDDailyModifier Active, const FLDDemoDailyParameters& D, int64& Interval, int64& Warn)
{
    switch (Active)
    {
    case ELDDailyModifier::Typhoon: Interval = D.TyphoonIntervalMs; Warn = D.TyphoonWarnMs; return true;
    case ELDDailyModifier::Swap: Interval = D.SwapIntervalMs; Warn = D.SwapWarnMs; return true;
    default: Interval = Warn = 0; return false;
    }
}
}

int64 ALDGameMode::NextDailyTriggerT(int64 T) const
{
    using namespace LDGameModePacingDetail;
    if (!DemoContent || IsShowdown()) { return MAX_int64; }
    const auto& D = DemoContent->Get().Parameters.Daily;
    const ELDDailyModifier Active = ActiveDaily();
    int64 Start = 0, End = 0;
    if (!DailySegmentBounds(T, Start, End)) { return MAX_int64; }
    int64 Due = MAX_int64;
    if (Active == ELDDailyModifier::Bounty || (Active == ELDDailyModifier::HotPotato && PotatoHolder.IsValid()))
    {
        Due = DailyMarksAtMs < 0 ? T : FMath::Max(T, DailyMarksAtMs + DailyMarkRefreshMs);
    }
    if (Active == ELDDailyModifier::HotPotato)
    {
        if (PotatoSegment != int32(Timeline.GetFieldSegment())) { return T; }
        if (PotatoHolder.IsValid() && PotatoExplodeT >= 0) { Due = FMath::Min(Due, FMath::Max(T, PotatoExplodeT)); }
        // A bomb owed while nobody stands on the field is looked for again a mark refresh later, not on every step.
        if (!PotatoHolder.IsValid() && PotatoNextT >= 0 && PotatoNextT < End)
        { Due = FMath::Min(Due, PotatoNextT > T ? PotatoNextT : T + DailyMarkRefreshMs); }
    }
    if (Active == ELDDailyModifier::AirdropRain)
    {
        Due = FMath::Min(Due, RainSegment != int32(Timeline.GetFieldSegment()) ? T : RainDrop.NextDueMs(T));
    }
    int64 Interval = 0, Warn = 0;
    if (!DailyPeriod(Active, D, Interval, Warn) || Interval <= 0) { return Due; }
    // A trigger missed by a late step still fires; then the next one's warning, then the trigger itself.
    const int64 Last = Start + (T - Start) / Interval * Interval;
    if (Last > Start && Last > DailyFiredT) { return T; }
    const int64 Next = Last + Interval;
    if (Next >= End) { return Due; }
    return FMath::Min(Due, Next > DailyWarnedT ? FMath::Max(T, Next - Warn) : Next);
}

void ALDGameMode::RefreshDailyMarks(int64 T, const TArray<LDAirdrop::FCandidate>& Feet)
{
    using namespace LDGameModePacingDetail;
    const ELDDailyModifier Active = ActiveDaily();
    if (Active == ELDDailyModifier::Bounty)
    {
        // The bounty target: the living contender with the most kills, then the higher level, then the earlier seat.
        TArray<LDPacing::FBountyCandidate> Candidates;
        for (const LDAirdrop::FCandidate& Foot : Feet)
        {
            const FLDContenderRecord* Record = FindContender(Foot.Contender);
            const FLDGrowthBuild* Build = Development ? Development->FindBuild(Foot.Contender) : nullptr;
            Candidates.Add({Foot.Contender, Record ? Record->Kills : 0, Build ? int32(Build->Level) : 0, RosterOrder.IndexOfByKey(Foot.Contender)});
        }
        const FGuid Best = LDPacing::PickBounty(Candidates);
        if (Best != DailyBounty)
        {
            const LDPacing::FBountyCandidate* Row = Candidates.FindByPredicate([&Best](const LDPacing::FBountyCandidate& C) { return C.Contender == Best; });
            UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_BOUNTY t=%lld target=%s kills=%llu level=%d"), T, *LDLog::Id(Best),
                Row ? Row->Kills : 0, Row ? Row->Level : 0);
            DailyBounty = Best;
        }
    }
    const FGuid Marked = Active == ELDDailyModifier::Bounty ? DailyBounty : Active == ELDDailyModifier::HotPotato ? PotatoHolder : FGuid();
    DailyMarks.Reset();
    if (const LDAirdrop::FCandidate* Foot = Marked.IsValid()
        ? Feet.FindByPredicate([&Marked](const LDAirdrop::FCandidate& F) { return F.Contender == Marked; }) : nullptr)
    {
        DailyMarks.Add({Foot->Contender, Foot->FootCm});
    }
    DailyMarksAtMs = T;
    bPublicMatchDirty = true;
}

bool ALDGameMode::AdvanceDailyPotato(int64 T, const TArray<LDAirdrop::FCandidate>& Feet)
{
    using namespace LDGameModePacingDetail;
    const auto& D = DemoContent->Get().Parameters.Daily;
    const int32 Segment = int32(Timeline.GetFieldSegment());
    // A new segment hands the first bomb out at once.
    if (PotatoSegment != Segment)
    {
        PotatoSegment = Segment;
        PotatoHolder.Invalidate();
        PotatoExplodeT = -1;
        PotatoNextT = T;
        bPublicMatchDirty = true;
    }
    // A holder who left the field (dead without a killer, or gone) re-rolls a fresh bomb.
    if (PotatoHolder.IsValid() && !Feet.ContainsByPredicate([this](const LDAirdrop::FCandidate& F) { return F.Contender == PotatoHolder; }))
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_POTATO t=%lld event=reroll from=%s"), T, *LDLog::Id(PotatoHolder));
        PotatoHolder.Invalidate();
        PotatoExplodeT = -1;
        PotatoNextT = T;
        bPublicMatchDirty = true;
    }
    if (!PotatoHolder.IsValid() && PotatoNextT >= 0 && T >= PotatoNextT && !Feet.IsEmpty())
    {
        TArray<FGuid> Living;
        for (const LDAirdrop::FCandidate& Foot : Feet) { Living.Add(Foot.Contender); }
        Living.Sort();
        ++PotatoSerial;
        PotatoHolder = Living[int32(LDAirdrop::Mix(SeedOf(MatchContext.LedgerMatch, 0xB0B0 + PotatoSerial)) % uint64(Living.Num()))];
        PotatoExplodeT = T + D.PotatoFuseMs;
        PotatoNextT = -1;
        PotatoPasser.Invalidate();
        DailyMarksAtMs = -1;
        bPublicMatchDirty = true;
        UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_POTATO t=%lld event=give serial=%llu holder=%s explodes_t=%lld"), T, PotatoSerial,
            *LDLog::Id(PotatoHolder), PotatoExplodeT);
    }
    if (PotatoHolder.IsValid() && T >= PotatoExplodeT)
    {
        // The blast settles in this boundary's Effects (raw health: it can kill, nobody is credited).
        Combat->QueueDailyBlast(PotatoHolder, D.PotatoDamageBp);
        UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_POTATO t=%lld event=explode serial=%llu holder=%s ratio_bp=%lld next_t=%lld"), T,
            PotatoSerial, *LDLog::Id(PotatoHolder), D.PotatoDamageBp, T + D.PotatoRespawnMs);
        PotatoHolder.Invalidate();
        PotatoExplodeT = -1;
        PotatoNextT = T + D.PotatoRespawnMs;
        bPublicMatchDirty = true;
    }
    return true;
}

void ALDGameMode::NoteBasicContenderHit(const FGuid& Attacker, const FGuid& Victim)
{
    // The last passer cannot be handed the bomb straight back for DAILY.PotatoPassImmune.
    if (ActiveDaily() != ELDDailyModifier::HotPotato || !DemoContent
        || !LDPacing::PotatoPasses(PotatoHolder, Attacker, Victim, PotatoPasser, AuthorityNowMs, PotatoPasserUntilMs)) { return; }
    PotatoPasser = Attacker;
    PotatoPasserUntilMs = AuthorityNowMs + DemoContent->Get().Parameters.Daily.PotatoPassImmuneMs;
    PotatoHolder = Victim;
    DailyMarksAtMs = -1;
    bPublicMatchDirty = true;
    UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_POTATO t=%lld event=pass serial=%llu from=%s to=%s"), AuthorityNowMs, PotatoSerial,
        *LDLog::Id(Attacker), *LDLog::Id(Victim));
}

void ALDGameMode::NoteDailyDeath(const FGuid& Victim, const FGuid& Killer)
{
    if (ActiveDaily() != ELDDailyModifier::HotPotato || Victim != PotatoHolder || !Victim.IsValid()) { return; }
    // The killer takes the bomb with its fuse still running; an unowned death re-rolls a fresh one at the next step.
    if (Killer.IsValid() && Killer != Victim)
    {
        PotatoHolder = Killer;
        PotatoPasser.Invalidate();
        UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_POTATO t=%lld event=killer serial=%llu from=%s to=%s"), AuthorityNowMs, PotatoSerial,
            *LDLog::Id(Victim), *LDLog::Id(Killer));
    }
    DailyMarksAtMs = -1;
    bPublicMatchDirty = true;
}

uint64 ALDGameMode::KillScoreOf(const FGuid& Victim) const
{
    const bool bBounty = ActiveDaily() == ELDDailyModifier::Bounty && DemoContent && Victim.IsValid() && Victim == DailyBounty;
    return LDPacing::KillScore(bBounty, bBounty ? DemoContent->Get().Parameters.Daily.BountyKillScoreScaleBp : 0);
}

bool ALDGameMode::AdvanceDailyField(int64 T, const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    Error.Reset();
    const ELDDailyModifier Active = ActiveDaily();
    const auto& D = DemoContent->Get().Parameters.Daily;
    int64 Start = 0, End = 0;
    const bool bTimed = DailySegmentBounds(T, Start, End);
    // Typhoon: one wind per segment, from the match seed.
    const FVector2D Wind = [&]
    {
        if (Active != ELDDailyModifier::Typhoon || !bTimed) { return FVector2D::ZeroVector; }
        const double Angle = double(SeedOf(MatchContext.LedgerMatch, 0x7F0 + uint64(Timeline.GetFieldSegment())) % 3600) / 3600. * 2. * UE_DOUBLE_PI;
        return FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
    }();
    if (!Wind.Equals(DailyWind)) { DailyWind = Wind; bPublicMatchDirty = true; }
    if (Active != ELDDailyModifier::Swap && !DailySwapPairs.IsEmpty())
    { DailySwapPairs.Reset(); DailySwapAtCm.Reset(); bPublicMatchDirty = true; }
    if (Active != ELDDailyModifier::Bounty && Active != ELDDailyModifier::HotPotato && (!DailyMarks.IsEmpty() || DailyBounty.IsValid()))
    { DailyMarks.Reset(); DailyMarksAtMs = -1; DailyBounty.Invalidate(); bPublicMatchDirty = true; }
    if (Active != ELDDailyModifier::HotPotato && (PotatoHolder.IsValid() || PotatoSegment >= 0))
    {
        PotatoHolder.Invalidate(); PotatoExplodeT = -1; PotatoNextT = -1; PotatoSegment = -1; bPublicMatchDirty = true;
    }
    if (Active != ELDDailyModifier::AirdropRain && RainSegment >= 0) { RainDrop = FLDAirdropState(); RainSegment = -1; bPublicMatchDirty = true; }
    // 连体婴: any two contenders who come close are tied (each step, so a meeting is caught at once); outside its segment
    // every rope lets go.
    if (Active == ELDDailyModifier::Tether && bTimed)
    {
        if (!Combat->FormDailyTethers(Cm(D.TetherReachCm), Cm(D.TetherLengthCm), D.TetherMs, D.TetherRetieMs, Permit, Error)) { return false; }
    }
    else { Combat->EndDailyTethers(); }
    {
        TArray<FLDDailyTetherView> Ties;
        Combat->ReadDailyTethers(Ties);
        if (Ties != DailyTethers) { DailyTethers = MoveTemp(Ties); bPublicMatchDirty = true; }
    }
    if (!bTimed) { return true; }
    TArray<LDAirdrop::FCandidate> Feet;
    if (Active == ELDDailyModifier::Bounty || Active == ELDDailyModifier::HotPotato) { Combat->ReadLivingContenderFeet(Feet); }
    if (Active == ELDDailyModifier::HotPotato && !AdvanceDailyPotato(T, Feet)) { return false; }
    if ((Active == ELDDailyModifier::Bounty || Active == ELDDailyModifier::HotPotato)
        && (DailyMarksAtMs < 0 || T >= DailyMarksAtMs + DailyMarkRefreshMs))
    {
        RefreshDailyMarks(T, Feet);
    }
    if (Active == ELDDailyModifier::AirdropRain)
    {
        const int32 Segment = int32(Timeline.GetFieldSegment());
        if (RainSegment != Segment)
        {
            // The segment's own drops: one every DAILY.AirdropInterval, announced and expiring like the field airdrop but
            // gone before the next one lands; the same point pool, pickup radius and reward.
            RainDrop = FLDAirdropState();
            RainSegment = Segment;
            FLDAirdropSchedule& Rain = RainDrop.Schedule;
            Rain.StartedAtMs = Start;
            Rain.AnnounceLeadMs = FMath::Clamp(Airdrop.Schedule.AnnounceLeadMs, int64(1), D.AirdropIntervalMs / 2);
            Rain.ExpireMs = FMath::Max<int64>(1, D.AirdropIntervalMs - Rain.AnnounceLeadMs - 1);
            Rain.Seed = SeedOf(MatchContext.LedgerMatch, 0xA1D0 + uint64(Segment));
            Rain.Points = Airdrop.Schedule.Points;
            Rain.PickupRadiusCm = Airdrop.Schedule.PickupRadiusCm;
            LDPacing::RainLandOffsets(End - Start, D.AirdropIntervalMs, Rain.LandMs);
            bPublicMatchDirty = true;
        }
        const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
        if (RainDrop.IsActive() && Registry)
        {
            FString PointError;
            if (RainDrop.Advance(T, [&](uint64 Serial, const LDAirdrop::FPoint* Previous, LDAirdrop::FPoint& Out)
            {
                return LDAirdrop::SampleFieldPoint(*Registry, *DemoContent, RainDrop.Schedule, Serial, Previous, Out, PointError);
            }))
            {
                bPublicMatchDirty = true;
                const LDAirdrop::FPoint* Point = RainDrop.CurrentPoint();
                UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_AIRDROP t=%lld serial=%llu phase=%u point=%s at=%s"), T, RainDrop.Serial,
                    uint32(RainDrop.Phase), Point ? *Point->Id.ToString() : TEXT("none"), Point ? *LDLog::Cm(Point->PositionCm) : TEXT("-"));
            }
            if (!PointError.IsEmpty()) { Error = PointError; return false; }
        }
    }
    int64 Interval = 0, Warn = 0;
    if (!DailyPeriod(Active, D, Interval, Warn) || Interval <= 0) { return true; }
    const bool bTyphoon = Active == ELDDailyModifier::Typhoon;
    const int64 Last = Start + (T - Start) / Interval * Interval;
    if (Last > Start && Last > DailyFiredT)
    {
        DailyFiredT = Last;
        bPublicMatchDirty = true;
        if (bTyphoon)
        {
            if (!Combat->ApplyTyphoon(DailyWind, Cm(D.TyphoonPushCm), D.TyphoonProjectileTurnBp, Permit, Error)) { return false; }
        }
        else
        {
            if (!Combat->ApplyDailySwap(DailySwapPairs, Permit, Error)) { return false; }
            DailySwapPairs.Reset();
            DailySwapAtCm.Reset();
        }
    }
    const int64 Next = Last + Interval;
    if (Next < End && Next > DailyWarnedT && T >= Next - Warn)
    {
        DailyWarnedT = Next;
        bPublicMatchDirty = true;
        if (!bTyphoon)
        {
            // Swap pairs: the living contenders in a seeded order, paired off; an odd one out stays free.
            TArray<LDAirdrop::FCandidate> Living;
            Combat->ReadLivingContenderFeet(Living);
            Living.Sort([](const LDAirdrop::FCandidate& A, const LDAirdrop::FCandidate& B) { return A.Contender < B.Contender; });
            uint64 State = SeedOf(MatchContext.LedgerMatch, 0x5A9 + uint64(Next));
            for (int32 Index = Living.Num() - 1; Index > 0; --Index)
            {
                State = LDAirdrop::Mix(State + 0x9E3779B97F4A7C15ull);
                Living.Swap(Index, int32(State % uint64(Index + 1)));
            }
            DailySwapPairs.Reset();
            DailySwapAtCm.Reset();
            for (int32 Index = 0; Index + 1 < Living.Num(); Index += 2)
            {
                DailySwapPairs.Add(Living[Index].Contender);
                DailySwapPairs.Add(Living[Index + 1].Contender);
                DailySwapAtCm.Add(Living[Index].FootCm);
                DailySwapAtCm.Add(Living[Index + 1].FootCm);
            }
        }
        UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_WARN t=%lld hotspot=%s fires_t=%lld pairs=%d"), T, LDPacing::DailyId(Active), Next,
            DailySwapPairs.Num() / 2);
    }
    return true;
}

void ALDGameMode::BuildDailyView(FLDDailyView& Out) const
{
    Out = FLDDailyView();
    Out.Segment = DailyVote.Segment;
    Out.Candidates = DailyVote.Candidates;
    for (const FGuid& Id : RosterOrder)
    {
        if (const uint8* Choice = DailyVote.Ballots.Find(Id)) { Out.Ballots.Add({Id, *Choice}); }
    }
    Out.bVoteOpen = DailyVote.bOpen;
    Out.VoteClosesAtMs = DailyVote.bOpen ? DailyVote.ClosesAtMs : 0;
    Out.Result = DailyVote.Result;
    Out.Active = ActiveDaily();
    Out.SecondaryActive = SecondaryDaily();
    Out.SecondaryAtMs = Out.SecondaryActive != ELDDailyModifier::None ? OvertimeDailyAtMs : 0;
    Out.Wind = DailyWind;
    Out.SwapPairs = DailySwapPairs;
    Out.SwapAtCm = DailySwapAtCm;
    Out.Marks = DailyMarks;
    Out.Bounty = DailyBounty;
    Out.PotatoHolder = PotatoHolder;
    Out.PotatoExplodeAtMs = PotatoHolder.IsValid() && PotatoExplodeT >= 0 ? FieldDueAuthorityMs(PotatoExplodeT) : 0;
    if (Out.PotatoExplodeAtMs == MAX_int64) { Out.PotatoExplodeAtMs = 0; }
    if (RainDrop.IsActive()) { Out.RainDrop = RainDrop.View(); }
    if (Out.Active == ELDDailyModifier::Tether) { Out.Tethers = DailyTethers; }
    int64 Interval = 0, Warn = 0;
    if (!DemoContent || !IsFieldRunning()
        || !LDGameModePacingDetail::DailyPeriod(Out.Active, DemoContent->Get().Parameters.Daily, Interval, Warn)) { return; }
    const int64 T = GetFieldNowMs();
    int64 Start = 0, End = 0;
    if (Interval <= 0 || !DailySegmentBounds(T, Start, End)) { return; }
    const int64 Next = Start + ((T - Start) / Interval + 1) * Interval;
    if (Next >= End) { return; }
    Out.NextTriggerAtMs = FieldDueAuthorityMs(Next);
    // From the converted trigger, so a warning already under way keeps its past start (a field time due now is never due).
    if (Out.NextTriggerAtMs < MAX_int64) { Out.WarnAtMs = Out.NextTriggerAtMs - Warn; }
}
