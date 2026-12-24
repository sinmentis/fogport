#include "AI/LDOpponentController.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Core/LDTrace.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Core/LDLog.h"
#include "AI/LDOpponentFrame.h"
#include "CollisionShape.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Evaluation/LDEvaluationPolicy.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDCampLifecycle.h"
#include "World/LDWorldQueryTypes.h"
#include "Framework/LDBrawlRoster.h"
#include "World/LDBrawlArena.h"
#include "Framework/LDBrawlBoard.h"

namespace LDOpponentControllerDetail
{
constexpr int32 MaxOpponentsPerRoom = LDMatchLifecycle::MaxOpponents;
// Phase 2F: the height above a contender's foot at which the wall behind him is probed (a body's waist, under every rail).
constexpr double WallProbeHeightCm = 50.;

// Two detour waypoints a walk would end at alike: within Navigation's 40 cm goal acceptance.
bool SameDetour(const FVector& A, const FVector& B)
{
    return FVector::Dist2D(A, B) <= 40.;
}

// Lifecycle delivery to this provider's own adapters only; never a perception input.
template <typename TVisit>
void ForEachOpponent(UWorld* World, TVisit&& Visit)
{
    if (!World) { return; }
    TArray<TWeakObjectPtr<ALDOpponentController>> Found;
    for (FConstControllerIterator It = World->GetControllerIterator(); It; ++It)
    {
        if (ALDOpponentController* Opponent = Cast<ALDOpponentController>(It->Get())) { Found.Add(Opponent); }
    }
    for (const TWeakObjectPtr<ALDOpponentController>& Weak : Found)
    {
        if (ALDOpponentController* Opponent = Weak.Get()) { Visit(*Opponent); }
    }
}

FLDMatchProviderHooks MakeOpponentHooks()
{
    FLDMatchProviderHooks Hooks;
    Hooks.Prepare = [](ALDGameMode& Mode, const FLDMatchStartContext& Start, FString& Error)
    {
        UWorld* World = Mode.GetWorld();
        if (!World || Start.AISlots.Num() > MaxOpponentsPerRoom)
        {
            Error = TEXT("A Demo room holds at most seven opponent AI contenders.");
            return false;
        }
        for (int32 Slot = 0; Slot < Start.AISlots.Num(); ++Slot)
        {
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Params.ObjectFlags |= RF_Transient;
            ALDOpponentController* Opponent = World->SpawnActor<ALDOpponentController>(Params);
            if (!Opponent)
            {
                Error = FString::Printf(TEXT("Opponent AI slot %d could not create its server controller."), Slot);
                return false;
            }
            const FLDAIRegistrationResult Result = Mode.RegisterAIContender(*Opponent, uint8(Slot), Start.Match);
            if (Result.Outcome != ELDAIRegistration::Registered)
            {
                Error = FString::Printf(TEXT("Opponent AI slot %d was not registered: %s"), Slot, *Result.Error);
                Opponent->Destroy();
                return false;
            }
            // A failed bind aborts the start; MatchReset then retires every adapter of this match.
            if (!Opponent->BindRegisteredSelf(Result.Binding, Slot, Start.AISlots.Num(), Error)) { return false; }
        }
        return true;
    };
    Hooks.MatchClosed = [](ALDGameMode& Mode, const FLDMatchClosed& Closed)
    {
        ForEachOpponent(Mode.GetWorld(), [&Closed](ALDOpponentController& Opponent) { Opponent.HandleMatchClosed(Closed); });
    };
    Hooks.MatchReset = [](ALDGameMode& Mode, const FLDMatchReset& Reset, FString&)
    {
        // Destroying a possessing controller here would run the leave path mid-reset (pawn destroyed, Logout with
        // the record still present). The core retires the body like a human's; each adapter then ends itself.
        ForEachOpponent(Mode.GetWorld(), [&Reset](ALDOpponentController& Opponent) { Opponent.HandleMatchReset(Reset); });
        return true;
    };
    Hooks.LifeCommitted = [](ALDGameMode& Mode, const FLDLifeNotice& Notice)
    {
        ForEachOpponent(Mode.GetWorld(), [&Notice](ALDOpponentController& Opponent) { Opponent.HandleLifeCommitted(Notice); });
    };
    return Hooks;
}

const LDMatchProviders::FRegistrar OpponentProvider(ELDMatchProvider::OpponentAI, &MakeOpponentHooks);

ELDOpponentOrderKind OrderKindOf(ELDOpponentBodyKind Kind)
{
    switch (Kind)
    {
    case ELDOpponentBodyKind::MoveGround: return ELDOpponentOrderKind::MoveGround;
    case ELDOpponentBodyKind::AttackUnit: return ELDOpponentOrderKind::AttackUnit;
    default: return ELDOpponentOrderKind::None;
    }
}
}

ALDOpponentController::ALDOpponentController()
{
    PrimaryActorTick.bCanEverTick = true;
    // Reads the publication of the boundary that Combat's pre-physics driver completed this frame.
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

void FLDOpponentDecisionClock::Start(int64 NowMs, int32 Slot, int32 SlotCount, int64 InIntervalMs)
{
    IntervalMs = FMath::Max<int64>(InIntervalMs, 1);
    const int64 Phase = SlotCount > 0 ? IntervalMs * FMath::Clamp(Slot, 0, SlotCount - 1) / SlotCount : 0;
    NextScheduledMs = NowMs + Phase;
    bUrged = false;
    bFirstTaken = false;
}

bool FLDOpponentDecisionClock::Take(int64 NowMs)
{
    const bool bScheduled = NowMs >= NextScheduledMs;
    if (!bScheduled && !bUrged) { return false; }
    bUrged = false;
    if (bScheduled)
    {
        bFirstTaken = true;
        // The next due time keeps this clock's phase, even after a slow step passed several of them (one decision now).
        NextScheduledMs += IntervalMs * ((NowMs - NextScheduledMs) / IntervalMs + 1);
    }
    return true;
}

bool ALDOpponentController::BindRegisteredSelf(const FLDAIContenderBinding& InBinding, int32 RosterSlot, int32 RosterSlots, FString& Error)
{
    UWorld* World = GetWorld();
    ALDGameMode* Mode = World ? World->GetAuthGameMode<ALDGameMode>() : nullptr;
    const ULDMapRegistry* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!HasAuthority() || !Mode || !InBinding.IsValid() || InBinding.GetMatch() != Mode->GetMatchContext()
        || Mode->ContenderId(this) != InBinding.GetContender() || (Binding.IsValid() && !(Binding == InBinding)))
    {
        Error = TEXT("Only the core-registered controller of this match's AI contender can bind it.");
        return false;
    }
    if (Binding == InBinding) { return true; }
    if (const auto* Range = Cast<ALDVFXTestGameMode>(Mode); Range && Range->IsDummy(InBinding.GetContender()))
    {
        // The adapter receives normal life notifications. Without a policy snapshot Tick issues no decisions.
        Binding = InBinding;
        Error.Reset();
        return true;
    }
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    TArray<FLDOpponentPOI> Places;
    if (!LDDemoEntry::LoadRuntimeContent(Snapshot, Error) || !Snapshot || !Geometry
        || !LDOpponentFrame::ReadPublicPOIs(*Geometry, *Snapshot, Places, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The approved content or the public world is unavailable to the opponent."); }
        return false;
    }
    if (Snapshot->Get().Parameters.AI.DecisionIntervalMs <= 0)
    {
        Error = TEXT("The approved AI decision interval is not positive.");
        return false;
    }
    int32 OpeningSeed = 0;
    if (!Mode->DrawOpponentOpeningPlan(InBinding, OpeningPickAfterMs, OpeningSeed, Error)) { return false; }
    Binding = InBinding;
    Content = MoveTemp(Snapshot);
    POIs = MoveTemp(Places);
    DecisionClock.Start(Mode->GetAuthorityNowMs(), RosterSlot, RosterSlots, Content->Get().Parameters.AI.DecisionIntervalMs);
#if !UE_BUILD_SHIPPING
    {
        // -LDAILegacySeats=0,2,4 turns every tactic off on those roster slots; -LDAITacticsOff=1:20,3:20 turns off the
        // LDOpponentTactic bits (hex) on a slot.
        FString Seats;
        if (FParse::Value(FCommandLine::Get(), TEXT("LDAILegacySeats="), Seats, false))
        {
            TArray<FString> Listed;
            Seats.ParseIntoArray(Listed, TEXT(","));
            if (Listed.ContainsByPredicate([RosterSlot](const FString& Each)
                { return Each.TrimStartAndEnd().IsNumeric() && FCString::Atoi(*Each.TrimStartAndEnd()) == RosterSlot; }))
            { TacticsOff = LDOpponentTactic::All; }
        }
        FString Masks;
        if (FParse::Value(FCommandLine::Get(), TEXT("LDAITacticsOff="), Masks, false))
        {
            TArray<FString> Listed;
            Masks.ParseIntoArray(Listed, TEXT(","));
            for (const FString& Each : Listed)
            {
                FString SlotText, MaskText;
                if (Each.Split(TEXT(":"), &SlotText, &MaskText) && SlotText.TrimStartAndEnd().IsNumeric()
                    && FCString::Atoi(*SlotText.TrimStartAndEnd()) == RosterSlot)
                {
                    TacticsOff |= uint32(FCString::Strtoui64(*MaskText.TrimStartAndEnd(), nullptr, 16)) & LDOpponentTactic::All;
                }
            }
        }
    }
#endif
    // 战斗个性: one archetype per seat, spread over the roster and rotated by the match so a seat does not keep its own.
    Persona = (TacticsOff & LDOpponentTactic::Persona) != 0 ? ELDOpponentPersona::Balanced
        : ELDOpponentPersona((uint32(FMath::Max(RosterSlot, 0)) + InBinding.GetMatch().Generation) % uint32(ELDOpponentPersona::Count));
    UE_LOG(LogLDAI, Display, TEXT("LD_AI_TACTICS contender=%s slot=%d legacy=%d off=%x persona=%s"), *InBinding.GetContender().ToString(),
        RosterSlot, TacticsOff == LDOpponentTactic::All ? 1 : 0, TacticsOff, LDOpponentPolicy::PersonaName(Persona));
#if WITH_DEV_AUTOMATION_TESTS
    Evaluation = LDEvaluationProfiles::Find(Binding.GetContender());
    if (Evaluation)
    {
        Evaluation->bBound = true;
        // Auto-empower: off, auto (the AI's own pick) or the host the plan (or -LDEmpowerHost) fixes.
        const ELDCombatEntry EmpowerHost = Evaluation->Profile.EmpowerHost != ELDCombatEntry::None
            ? Evaluation->Profile.EmpowerHost : LDAutoEmpower::SwitchHost();
        const TCHAR* Empower = !(Mode->Combat && Mode->Combat->EmpowerTerms()) ? TEXT("off")
            : EmpowerHost == ELDCombatEntry::None ? TEXT("auto") : LDAutoEmpower::EntryName(EmpowerHost);
        UE_LOG(LogLDAI, Display, TEXT("LD_EVAL_PROFILE contender=%s rival=%s site=%s reaction_ms=%d aim_error_cm=%d skip_bp=%d warning_react_ms=%d lead_aim=%d reserve_dash=%d empower=%s"),
            *Binding.GetContender().ToString(), *Evaluation->Profile.Opponent.ToString(), *Evaluation->Profile.Site.ToString(),
            Evaluation->Profile.ReactionMs, Evaluation->Profile.AimErrorCm, Evaluation->Profile.SkipBp,
            Evaluation->Profile.WarningReactMs, Evaluation->Profile.bLeadAim ? 1 : 0, Evaluation->Profile.bReserveDash ? 1 : 0, Empower);
    }
#endif
    UE_LOG(LogLDAI, Log, TEXT("LD_AI_OPENING_PLAN contender=%s after_ms=%lld seed=%d"), *Binding.GetContender().ToString(),
        OpeningPickAfterMs, OpeningSeed);
    return true;
}

void ALDOpponentController::ForgetBodyWork()
{
    Incumbent = FOrderTrack();
    Candidate = FOrderTrack();
    StopTrack = FStopTrack();
    Action = FActionTrack();
    Barrage = FBarrageTrack();
    Walled = FWalled();
    SpentDetourCm.Reset();
}

void ALDOpponentController::HandleLifeCommitted(const FLDLifeNotice& Notice)
{
    if (!Binding.IsValid() || Notice.Match != Binding.GetMatch() || Notice.Body.Victim.Kind != ELDVictimKind::Contender
        || Notice.Body.Victim.EntityId != Binding.GetContender() || Notice.Change == ELDLifeChange::ProtectionEnded)
    {
        return;
    }
    // Joining, death, respawn and leave end every body-scoped request; the next decision reads the new life.
    ForgetBodyWork();
    DecisionClock.Urge();
}

void ALDOpponentController::HandleMatchClosed(const FLDMatchClosed& Closed)
{
    if (!Binding.IsValid() || Closed.Match != Binding.GetMatch()) { return; }
    // The write gate is shut: no new intent and no receipt polling for this match.
    bClosed = true;
    ForgetBodyWork();
    Build = FBuildTrack();
    ReportTally();
}

void ALDOpponentController::HandleMatchReset(const FLDMatchReset& Reset)
{
    // Also reached by a controller whose start aborted before or during its bind.
    bClosed = true;
    bRetiring = true;
    RetiringMatch = Reset.Old;
    ForgetBodyWork();
    Build = FBuildTrack();
    ReportTally();
}

void ALDOpponentController::ReportTally()
{
    if (bTallyReported || !Binding.IsValid()) { return; }
    bTallyReported = true;
    UE_LOG(LogLDAI, Display, TEXT("LD_AI_SUMMARY contender=%s gen=%u orders=%u orders_refused=%u stops=%u actions=%u ")
        TEXT("actions_refused=%u dashes=%u/%u airdrops=%u leader_hunts=%u boss_avoids=%u builds=%u builds_refused=%u sprays=%u/%u ")
        TEXT("carries=%u/%u sprayer_attacks=%u carrier_attacks=%u orders_rejected=%u objectives=%u ")
        TEXT("goal=%s goal_cards=%d/%d"), *Binding.GetContender().ToString(),
        Binding.GetMatch().Generation, Tally.Orders, Tally.OrdersRefused, Tally.Stops, Tally.Actions, Tally.ActionsRefused,
        Tally.Dashes, Tally.DashesLanded, Tally.AirdropClaims, Tally.LeaderHunts, Tally.BossAvoids, Tally.Builds, Tally.BuildsRefused,
        Tally.SprayDecisions, Tally.SprayExits, Tally.CarryDecisions, Tally.CarryStrays, Tally.SprayerAttacks, Tally.CarrierAttacks,
        Tally.OrdersRejected, Tally.Objectives,
        *Policy.BreakoutGoal.ToString(), GoalCards, GoalCardsTotal);
}

void ALDOpponentController::NoteContest(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision)
{
    const FLDOpponentPublicMatch& Public = Frame.Public;
    const FGuid& Me = Frame.Self.ContenderId;
    if (Frame.Self.Phase != ELDLifePhase::Alive || Public.Timeline.Stage != ELDMatchStage::FinalField || !(Public.TurfRadiusCm > 0)
        || Public.Gates.IsEmpty())
    {
        return;
    }
    const FLDOpponentBodyIntent& Body = Decision.Body;
    const FLDOpponentUnit* Aimed = Body.Kind == ELDOpponentBodyKind::AttackUnit || Body.Kind == ELDOpponentBodyKind::Activate
        ? Frame.Units.FindByPredicate([&Body](const FLDOpponentUnit& Unit) { return Unit.Handle == Body.Handle; }) : nullptr;
    const FLDEmblemView* Emblem = Public.Emblems.IsEmpty() ? nullptr : &Public.Emblems[0];
    if (Aimed && Emblem && Emblem->Carrier.IsValid() && Aimed->ContenderId == Emblem->Carrier) { ++Tally.CarrierAttacks; }
    if (Aimed && FVector::Dist2D(Aimed->FootCm, Public.TurfCentreCm) <= Public.TurfRadiusCm
        && Public.Sprays.ContainsByPredicate([Aimed](const FLDSprayView& Row) { return Row.Contender == Aimed->ContenderId; }))
    {
        ++Tally.SprayerAttacks;
    }
    // Dodges and steps out of enemy ground (EngageTarget) are not the final's own choices.
    if (Decision.Reason == ELDOpponentReason::EngageTarget) { return; }
    // A walk is a fresh ground order or a kept one; its goal is the order's own point.
    const bool bWalk = Body.Kind == ELDOpponentBodyKind::MoveGround;
    if (Public.Sprays.ContainsByPredicate([&Me](const FLDSprayView& Row) { return Row.Contender == Me; }))
    {
        ++Tally.SprayDecisions;
        Tally.SprayExits += bWalk && (!Body.POI.IsNone()
            || FVector::Dist2D(Body.Point, Public.TurfCentreCm) > Public.TurfRadiusCm) ? 1 : 0;
    }
    if (Emblem && Emblem->Carrier == Me)
    {
        const FLDDeliveryGateView& Gate = Public.Gates[0];
        ++Tally.CarryDecisions;
        Tally.CarryStrays += bWalk && (!Body.POI.IsNone() || FVector::Dist2D(Body.Point, Gate.CentreCm) > Gate.RadiusCm) ? 1 : 0;
    }
}

#if WITH_DEV_AUTOMATION_TESTS
bool ALDOpponentController::EvaluationWarningDue(ALDGameMode& Mode, int64 NowMs)
{
    FLDWorldView View;
    FString Error;
    if (!Mode.Vision || !Content || !Mode.Vision->EnumerateVisibleUnits(*this, ELDObservationPurpose::Inspect, View, Error)
        || View.Footprint.SourceStatus != ELDObservationSource::ActiveBody)
    {
        return false;
    }
    TArray<FLDOpponentWarning> Warnings;
    LDOpponentFrame::ReadWarnings(View, Warnings);
    LDOpponentFrame::ReadCastWarnings(View, Binding.GetContender(), *Content, Warnings);
    // Sightings between decisions count from their own tick; the policy keeps an earlier sighting of a handle.
    TMap<FGuid, int64>& Seen = Evaluation->State.WarningSeenAtMs;
    bool bDue = false;
    for (const FLDOpponentWarning& Warning : Warnings)
    {
        const int64 SeenAt = Seen.FindOrAdd(Warning.Handle, NowMs);
        if (WarningsDecided.Contains(Warning.Handle) || NowMs - SeenAt < Evaluation->Profile.WarningReactMs
            || Warning.RemainingMs > LDOpponentPolicy::DodgeLeadMs || !LDOpponentPolicy::WarningCovers(Warning, View.Footprint.SourceFeetCm))
        {
            continue;
        }
        WarningsDecided.Add(Warning.Handle);
        bDue = true;
    }
    return bDue;
}
#endif

void ALDOpponentController::WatchDodges(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision, int64 NowMs)
{
    if (Frame.Self.Life != DodgeLife)
    {
        DodgeWatch.Reset();
        DodgeLife = Frame.Self.Life;
    }
    // -2: the production dodge (its AI.DodgeChance roll); otherwise the evaluation's WarningReactMs (-1: never dodges).
    int32 ReactMs = -2;
#if WITH_DEV_AUTOMATION_TESTS
    if (Evaluation) { ReactMs = Evaluation->Profile.WarningReactMs; }
#endif
    const FString React = ReactMs == -2 ? FString(TEXT("-")) : FString::FromInt(ReactMs);
    const auto Log = [&](const FGuid& Handle, const FDodgeWatch& Watch, const TCHAR* Result, const TCHAR* Reason)
    {
        // seen_t is the first sighting (an evaluation adapter sights every tick, between decisions); impact_t is when the
        // warning lands (the authority's WarningRemainingMs from the latest decision): the dodge's real deadline.
        UE_LOG(LogLDAI, Display, TEXT("LD_AI_DODGE t=%lld contender=%s life=%u warning=%s source=%s seen_t=%lld impact_t=%lld seen_remaining_ms=%lld react_ms=%s result=%s reason=%s remaining_ms=%lld"),
            NowMs, *Binding.GetContender().ToString(), DodgeLife, *Handle.ToString(), *Watch.Source.ToString(), Watch.SeenAtMs,
            Watch.ImpactAtMs, Watch.ImpactAtMs - Watch.SeenAtMs, *React, Result, Reason, Watch.LastRemainingMs);
    };
    for (auto It = DodgeWatch.CreateIterator(); It; ++It)
    {
        if (Frame.Warnings.ContainsByPredicate([&It](const FLDOpponentWarning& Warning) { return Warning.Handle == It.Key(); })) { continue; }
        // Landed or out of sight: it ends undodged, standing in it (Reason) or out of it by then (left).
        if (!It.Value().bDashed && It.Value().bEverCovered) { Log(It.Key(), It.Value(), TEXT("none"), It.Value().bCovered ? It.Value().Reason : TEXT("left")); }
        It.RemoveCurrent();
    }
    if (Frame.Self.Phase != ELDLifePhase::Alive) { return; }
    const bool bDash = Decision.Body.Kind == ELDOpponentBodyKind::Activate && Decision.Body.Source == ELDOpponentSourceSlot::Dash;
    const bool bActing = Frame.Self.bChanneling || (Frame.Order.IsLive() && Frame.Order.Kind == ELDOpponentOrderKind::Action);
    const FLDOpponentSource* Dash = Frame.Self.Sources.FindByPredicate([](const FLDOpponentSource& S) { return S.Slot == ELDOpponentSourceSlot::Dash; });
    for (const FLDOpponentWarning& Warning : Frame.Warnings)
    {
        FDodgeWatch& Watch = DodgeWatch.FindOrAdd(Warning.Handle);
        if (Watch.SeenAtMs == 0)
        {
            Watch.Source = Warning.Source;
            Watch.SeenAtMs = Frame.Public.NowMs;
        }
#if WITH_DEV_AUTOMATION_TESTS
        if (Evaluation)
        {
            if (const int64* Earlier = Evaluation->State.WarningSeenAtMs.Find(Warning.Handle)) { Watch.SeenAtMs = FMath::Min(Watch.SeenAtMs, *Earlier); }
        }
#endif
        if (Watch.bDashed) { continue; }
        Watch.ImpactAtMs = Frame.Public.NowMs + Warning.RemainingMs;
        Watch.bCovered = LDOpponentPolicy::WarningCovers(Warning, Frame.Self.FootCm);
        Watch.bEverCovered |= Watch.bCovered;
        Watch.LastRemainingMs = Warning.RemainingMs;
        if (!Watch.bCovered || Warning.RemainingMs > LDOpponentPolicy::DodgeLeadMs) { continue; }
        if (bDash)
        {
            Watch.bDashed = true;
            Log(Warning.Handle, Watch, TEXT("dash"), TEXT("-"));
            continue;
        }
        const uint32 Roll = HashCombine(GetTypeHash(Warning.Handle), GetTypeHash(Frame.Self.ContenderId)) % 10000;
        const int64 SeenAt = Watch.SeenAtMs;
        Watch.Reason = bActing ? TEXT("acting")
            : !Dash || !Dash->bReady ? TEXT("dash_unready")
            : ReactMs == -1 ? TEXT("off")
            : ReactMs >= 0 && Frame.Public.NowMs - SeenAt < ReactMs ? TEXT("reaction_wait")
            : ReactMs == -2 && int64(Roll) >= Content->Get().Parameters.AI.DodgeChanceBp ? TEXT("roll")
            : TEXT("retry_blocked");
    }
}

void ALDOpponentController::ReportFinalNotes(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision, int64 NowMs)
{
    static const TCHAR* Slots[] = {TEXT("Q"), TEXT("W"), TEXT("E"), TEXT("D")};
    const FString Who = Binding.GetContender().ToString();
    const uint32 Life = Frame.Self.Life;
    for (const FLDOpponentFinalNote& Row : Decision.Notes)
    {
        const TCHAR* Scope = Row.bEscort ? TEXT("escort") : TEXT("final");
        const TCHAR* Slot = Slots[FMath::Min<int32>(int32(Row.Slot), 3)];
        const FString Carrier = Row.Carrier.IsValid() ? Row.Carrier.ToString() : FString(TEXT("-"));
        switch (Row.Event)
        {
        case ELDOpponentFinalEvent::ChannelRush:
        case ELDOpponentFinalEvent::ChannelLate:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_CHANNEL_RUSH t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s decision=%s eta_ms=%lld remain_ms=%lld"),
                NowMs, *Who, Life, Scope, Row.Serial, *Carrier, Row.Event == ELDOpponentFinalEvent::ChannelRush ? TEXT("rush") : TEXT("late"),
                Row.EtaMs, Row.RemainMs);
            break;
        case ELDOpponentFinalEvent::ChannelBreak:
        {
            // Only a read the public row shows running (or held) is watched for its result.
            bool bReading = false;
            int64 LeftMs = MAX_int64;
            if (Row.bEscort)
            {
                const FLDObjectiveView* Box = Frame.Public.Objectives.FindByPredicate([&Row](const FLDObjectiveView& Each)
                    { return Each.Kind == ELDObjectiveKind::Escort && uint64(Each.Serial) == Row.Serial; });
                bReading = Box && (Box->DeliverDueAtMs > 0 || Box->bDeliverHeld);
                if (Box && Box->DeliverDueAtMs > 0 && !Box->bDeliverHeld) { LeftMs = Box->DeliverDueAtMs - NowMs; }
            }
            else if (const FLDEmblemView* Emblem = Frame.Public.Emblems.FindByPredicate([&Row](const FLDEmblemView& Each) { return Each.Serial == Row.Serial; }))
            {
                bReading = Emblem->DeliverDueAtMs > 0 || Emblem->bDeliverHeld;
                if (Emblem->DeliverDueAtMs > 0 && !Emblem->bDeliverHeld) { LeftMs = Emblem->DeliverDueAtMs - NowMs; }
            }
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_CHANNEL_BREAK t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s state=attempt slot=%s reading=%d at=%s"),
                NowMs, *Who, Life, Scope, Row.Serial, *Carrier, Slot, bReading ? 1 : 0, *LDLog::Cm(Row.PointCm));
            if (bReading) { BreakWatches.Add({Row.Serial, Row.bEscort, Row.Carrier, uint8(Row.Slot), NowMs, LeftMs}); }
            break;
        }
        case ELDOpponentFinalEvent::ReserveHeld:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_RESERVE t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s slot=%s"),
                NowMs, *Who, Life, Scope, Row.Serial, *Carrier, Slot);
            break;
        case ELDOpponentFinalEvent::Detour:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_DETOUR t=%lld contender=%s life=%u scope=%s prize=%llu role=%s route=side bodies=%d since_pulse_ms=%lld fork=%s"),
                NowMs, *Who, Life, Scope, Row.Serial, Row.Cause == 0 ? TEXT("carrier") : TEXT("chaser"), Row.Count,
                Row.Cause == 0 ? Row.EtaMs : -1, *LDLog::Cm(Row.PointCm));
            break;
        case ELDOpponentFinalEvent::Ambush:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_AMBUSH t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s slot=%s choke=%s at=%s carrier_eta_ms=%lld"),
                NowMs, *Who, Life, Scope, Row.Serial, *Carrier, Slot,
                Row.Cause == 0 ? TEXT("fork") : Row.Cause == 1 ? TEXT("main_mouth") : TEXT("side_mouth"), *LDLog::Cm(Row.PointCm), Row.EtaMs);
            break;
        case ELDOpponentFinalEvent::RouteIntercept:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_INTERCEPT t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s kind=route route=%s at=%s carrier_eta_ms=%lld"),
                NowMs, *Who, Life, Scope, Row.Serial, *Carrier, Row.Route == 0 ? TEXT("main") : TEXT("side"), *LDLog::Cm(Row.PointCm), Row.EtaMs);
            break;
        case ELDOpponentFinalEvent::DeadEmblem:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_DEAD_EMBLEM t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s role=%s need_ms=%lld left_ms=%lld"),
                NowMs, *Who, Life, Scope, Row.Serial, *Carrier, Row.Cause == 0 ? TEXT("carrier") : TEXT("chaser"), Row.EtaMs, Row.RemainMs);
            break;
        case ELDOpponentFinalEvent::StallGuard:
            UE_LOG(LogLDAI, Display, TEXT("LD_AI_STALL_GUARD t=%lld contender=%s life=%u scope=%s prize=%llu stalled_ms=%lld overheated=%d"),
                NowMs, *Who, Life, Scope, Row.Serial, Row.EtaMs, Row.Count);
            break;
        }
    }
    // The public row tells what came of each interrupt: the read cleared (broken), held by someone in the gate, the prize gone
    // (delivered or expired) or carried by someone else, or still reading when the watch ends.
    for (int32 Index = BreakWatches.Num() - 1; Index >= 0; --Index)
    {
        FBreakWatch& Watch = BreakWatches[Index];
        const TCHAR* Result = nullptr;
        bool bFound = false;
        const auto Judge = [&](const FGuid& Carrier, int64 DueAtMs, bool bHeld)
        {
            bFound = true;
            Result = ChannelBreakVerdict(Watch.Carrier, Carrier, DueAtMs, bHeld, NowMs, Watch.MinLeftMs);
        };
        if (Watch.bEscort)
        {
            const FLDObjectiveView* Row = Frame.Public.Objectives.FindByPredicate([&Watch](const FLDObjectiveView& Each)
                { return Each.Kind == ELDObjectiveKind::Escort && uint64(Each.Serial) == Watch.Serial; });
            if (Row && Row->Phase == ELDObjectivePhase::Open) { Judge(Row->Carrier, Row->DeliverDueAtMs, Row->bDeliverHeld); }
        }
        else if (const FLDEmblemView* Row = Frame.Public.Emblems.FindByPredicate([&Watch](const FLDEmblemView& Each) { return Each.Serial == Watch.Serial; }))
        {
            Judge(Row->Carrier, Row->DeliverDueAtMs, Row->bDeliverHeld);
        }
        if (!bFound) { Result = TEXT("prize_gone"); }
        if (!Result && NowMs - Watch.AtMs >= BreakWatchMs) { Result = TEXT("none"); }
        if (!Result) { continue; }
        UE_LOG(LogLDAI, Display, TEXT("LD_AI_CHANNEL_BREAK t=%lld contender=%s life=%u scope=%s prize=%llu carrier=%s state=result slot=%s result=%s after_ms=%lld"),
            NowMs, *Who, Life, Watch.bEscort ? TEXT("escort") : TEXT("final"), Watch.Serial, *Watch.Carrier.ToString(),
            Slots[FMath::Min<int32>(int32(Watch.Slot), 3)], Result, NowMs - Watch.AtMs);
        BreakWatches.RemoveAt(Index);
    }
}

void ALDOpponentController::ClientTravelInternal_Implementation(const FString&, ETravelType, bool, FGuid)
{
    UE_LOG(LogLDAI, Display, TEXT("LD_AI_TRAVEL_IGNORED contender=%s"), *Binding.GetContender().ToString());
}

const TCHAR* ALDOpponentController::ChannelBreakVerdict(const FGuid& WatchedCarrier, const FGuid& Carrier, int64 DueAtMs, bool bHeld,
    int64 NowMs, int64& InOutMinLeftMs)
{
    if (Carrier != WatchedCarrier) { return TEXT("carrier_changed"); }
    if (bHeld) { return TEXT("held"); }
    if (DueAtMs <= 0) { return TEXT("broken"); }
    // A carrier still in the gate reads again at once: the reset shows only as more time left than before.
    const int64 LeftMs = DueAtMs - NowMs;
    if (InOutMinLeftMs != MAX_int64 && LeftMs > InOutMinLeftMs + BreakRestartSlackMs) { return TEXT("broken"); }
    InOutMinLeftMs = FMath::Min(InOutMinLeftMs, LeftMs);
    return nullptr;
}

#if WITH_DEV_AUTOMATION_TESTS
bool ALDOpponentController::SetResearchPaused(bool bPaused, FString& Error)
{
    if (bPaused)
    {
        auto* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
        if (!Mode || !Mode->Combat || Mode->GetMatchContext() != Binding.GetMatch() || !Navigation)
        { Error = TEXT("AI 所属对局或订单模块不可用。"); return false; }
        FLDCombatBodyRef Body;
        FVector Foot;
        if (DirectSequence && Mode->ReadLivingBody(Binding.GetContender(), Body, Foot))
        {
            FLDCombatCaller Caller;
            if (!Mode->Combat->ResolveControllerCaller(*this, Caller, Error)) { return false; }
            FLDCombatCancelRequest Cancel;
            Cancel.Generation = Binding.GetMatch().Generation;
            Cancel.Life = Body.Victim.Life;
            Cancel.ThroughDirectSequence = DirectSequence;
            const auto Receipt = Mode->Combat->CancelAction(Caller, Cancel);
            if (Receipt.Phase != ELDCombatPhase::Finished)
            { Error = TEXT("AI 当前技能取消被权威拒绝，未进入暂停。"); return false; }
        }
        // Keep the AI's own order/Direct cursors; the player's input cursors do not name these requests.
        Navigation->EndLifeOrders(ELDOrderCancelReason::Stop);
        ForgetBodyWork();
    }
    bResearchPaused = bPaused;
    DecisionClock.Urge();
    Error.Reset();
    return true;
}
#endif

void ALDOpponentController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UWorld* World = GetWorld();
    ALDGameMode* Mode = World ? World->GetAuthGameMode<ALDGameMode>() : nullptr;
    if (!HasAuthority()) { return; }
    if (bRetiring)
    {
        // After RetireMatch the record is gone, so ending this controller no longer runs the leave path.
        if (!Mode || Mode->GetMatchContext() != RetiringMatch) { Destroy(); }
        return;
    }
    if (!Mode || !Binding.IsValid() || !Content || bClosed) { return; }
#if WITH_DEV_AUTOMATION_TESTS
    if (bResearchPaused) { return; }
#endif
    if (Mode->GetMatchContext() != Binding.GetMatch())
    {
        // A newer match never reuses this adapter; it ends itself on the next tick.
        bClosed = true;
        bRetiring = true;
        RetiringMatch = Binding.GetMatch();
        return;
    }
    const int64 NowMs = Mode->GetAuthorityNowMs();
    // 连珠炮 (Review1-A): an open barrage follows its target every tick, between decisions.
    SteerBarrage(*Mode, NowMs);
#if WITH_DEV_AUTOMATION_TESTS
    if (NowMs < DecisionClock.NextAtMs() && Evaluation && Evaluation->Profile.WarningReactMs >= 0 && EvaluationWarningDue(*Mode, NowMs))
    {
        DecisionClock.Urge();
    }
#endif
    // 淫人王 step 2: a brawl duel decides every DuelTickMs, and at once when a seen attack's reaction moment comes.
    if (Content->Get().Combat.bBrain && LastDecisionMs >= 0 && LDBrawlRoster::Of(World, Binding.GetContender())
        && (NowMs - LastDecisionMs >= DuelTickMs || (Policy.Duel.WakeAtMs >= 0 && NowMs >= Policy.Duel.WakeAtMs)))
    {
        DecisionClock.Urge();
    }
    // A long frame plans once on the latest publication; missed decisions are never replayed.
    if (!DecisionClock.Take(NowMs)) { return; }
    LastDecisionMs = NowMs;
    FReads Reads;
    FLDOpponentDecisionFrame Frame;
    // The final's routes go back to their memo once this decision is done with the frame (BuildFrame).
    ON_SCOPE_EXIT { if (FinalRoutesMemo.IsEmpty()) { FinalRoutesMemo = MoveTemp(Frame.Public.FinalRoutes); } };
    FString Problem;
    if (!BuildFrame(*Mode, NowMs, Reads, Frame, Problem))
    {
        FLDOpponentDecision Blocked;
        Blocked.Reason = ELDOpponentReason::ProviderUnavailable;
        Report(Frame, Blocked, Problem);
        return;
    }
    if (Reads.Owner.Life != BodyLife)
    {
        // Requests of an earlier life can only settle as stale; they are dropped without teaching anything.
        ForgetBodyWork();
        BodyLife = Reads.Owner.Life;
    }
    if (Reads.bCombat)
    {
        SettleOrders(Reads, Frame, NowMs, Problem);
        SettleDirectAction(*Mode, Reads, Frame.Self, NowMs, Problem);
    }
    if (Reads.ClaimedAirdrop && Reads.ClaimedAirdrop != LastClaimedAirdrop)
    {
        LastClaimedAirdrop = Reads.ClaimedAirdrop;
        ++Tally.AirdropClaims;
    }
    SettleBuild(*Mode, Frame.Self, NowMs, Problem);
    ComposeFrame(Frame);
    // 淫人王 plan v2: a brawl roster opponent always builds toward its family's preset (no chance roll).
    if (!Policy.bBreakoutDrawn)
    {
        if (const FLDBrawlRosterEntry* Entry = LDBrawlRoster::Of(GetWorld(), Binding.GetContender()))
        {
            Policy.BreakoutGoal = FName(Entry->BreakoutGoal);
            Policy.bBreakoutDrawn = true;
        }
    }
    Policy.DuelRival.Invalidate();
    if (const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld()))
    {
        const TArray<FLDBrawlBoardRow>& Rows = Board->GetView().Rows;
        for (const FLDBrawlBoardRow& Row : Rows)
        {
            if (Row.Contender != Binding.GetContender() || Row.Ring == 255 || Row.bDuelDone || !Rows.IsValidIndex(Row.Opponent)) { continue; }
            Policy.DuelRival = Rows[Row.Opponent].Contender;
        }
    }
    const FLDOpponentDecision Decision = [&]()
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_Decide);
#if WITH_DEV_AUTOMATION_TESTS
        return Evaluation ? LDEvaluationPolicy::Decide(Frame, *Content, Evaluation->Profile, Policy, Evaluation->State)
            : LDOpponentPolicy::Decide(Frame, *Content, Policy);
#else
        return LDOpponentPolicy::Decide(Frame, *Content, Policy);
#endif
    }();
    if (UE_LOG_ACTIVE(LogLDAI, Verbose))
    {
        // Bit per source slot that is ready and affordable now (the casts this decision could have made).
        uint32 ReadyMask = 0;
        for (const FLDOpponentSource& Source : Frame.Self.Sources)
        {
            if (Source.bReady && Source.MomentumCostP2 <= Frame.Self.MomentumP2) { ReadyMask |= 1u << uint32(Source.Slot); }
        }
        // The errands weighed, as kind:rate (XP-equivalent per second; kind 255 is the farm), best first as offered.
        FString Errands;
        for (const TPair<uint8, double>& Each : Decision.Trace.Errands)
        {
            Errands += FString::Printf(TEXT("%s%u:%.2f"), Errands.IsEmpty() ? TEXT("") : TEXT("|"), uint32(Each.Key), Each.Value * 1000.);
        }
        if (Errands.IsEmpty()) { Errands = TEXT("-"); }
        int32 VisibleContenders = 0;
        int32 VisibleCampMembers = 0;
        int32 NearestContenderCm = MAX_int32;
        int32 NearestCampMemberCm = MAX_int32;
        for (const FLDOpponentUnit& Unit : Frame.Units)
        {
            const int32 DistanceCm = FMath::RoundToInt(FVector::Dist2D(Frame.Self.FootCm, Unit.FootCm));
            if (Unit.Kind == ELDOpponentUnitKind::Contender)
            {
                ++VisibleContenders;
                NearestContenderCm = FMath::Min(NearestContenderCm, DistanceCm);
            }
            else
            {
                ++VisibleCampMembers;
                NearestCampMemberCm = FMath::Min(NearestCampMemberCm, DistanceCm);
            }
        }
        const FString GoalPOI = Decision.Body.POI.IsNone() ? TEXT("-") : Decision.Body.POI.ToString();
        const int64 MatchMs = FMath::Max<int64>(0, NowMs - Frame.Public.StartedAtMs);
        UE_LOG(LogLDAI, Verbose,
            TEXT("LD_AI_SAMPLE schema=2 contender=%s gen=%u life=%u view=%u t_ms=%lld phase=%u stage=%u level=%u xp=%lld ")
            TEXT("hp_p2=%lld max_hp_p2=%lld momentum_p2=%lld max_momentum_p2=%lld visible_contenders=%d ")
            TEXT("visible_camp_members=%d nearest_contender_cm=%d nearest_camp_member_cm=%d warnings=%d grounds=%d ")
            TEXT("marked_camps=%d airdrop=%u leader_level=%u turf=%u mode=%u reason=%u body=%u build=%u poi=%s ready=%u source=%u ")
            TEXT("persona=%s win_bp=%d hurt_per_s=%.0f lasts_ms=%d bailed=%d errands=%s"),
            *Binding.GetContender().ToString(), Frame.Generation, Frame.Self.Life, Frame.ViewRevision, MatchMs,
            uint32(Frame.Public.Phase), uint32(Frame.Public.BuildStage()), uint32(Frame.Self.Level),
            Reads.Owner.Growth.Progression.CumulativeXP, Frame.Self.HpP2, Frame.Self.MaxHpP2, Frame.Self.MomentumP2,
            Frame.Self.MaxMomentumP2, VisibleContenders, VisibleCampMembers,
            NearestContenderCm == MAX_int32 ? -1 : NearestContenderCm,
            NearestCampMemberCm == MAX_int32 ? -1 : NearestCampMemberCm, Frame.Warnings.Num(), Frame.Grounds.Num(),
            Frame.Public.MarkedCamps.Num(), Frame.Public.AirdropPOI.IsNone() ? 0u : 1u, uint32(Frame.Public.LeaderLevel),
            uint32(Frame.Public.TurfState), uint32(Decision.Mode), uint32(Decision.Reason), uint32(Decision.Body.Kind),
            uint32(Decision.Build.Kind), *GoalPOI, ReadyMask, uint32(Decision.Body.Source),
            LDOpponentPolicy::PersonaName(Frame.Self.Persona), Decision.Trace.NearestWinBp, Decision.Trace.HurtPerMs * 1000. / 100.,
            Decision.Trace.LastsMs, Decision.Trace.bBailed ? 1 : 0, *Errands);
    }
    NoteContest(Frame, Decision);
    WatchDodges(Frame, Decision, NowMs);
    ReportFinalNotes(Frame, Decision, NowMs);
    if (Policy.bBreakoutDrawn && !bGoalReported)
    {
        bGoalReported = true;
        UE_LOG(LogLDAI, Display, TEXT("LD_AI_BREAKOUT_GOAL contender=%s gen=%u goal=%s"), *Binding.GetContender().ToString(),
            Binding.GetMatch().Generation, *Policy.BreakoutGoal.ToString());
    }
    LDOpponentPolicy::BreakoutProgress(Frame.Self, Policy.BreakoutGoal, GoalCards, GoalCardsTotal);
    DispatchBody(*Mode, Reads, Frame, Decision.Body, NowMs, Problem);
    if (Decision.bDuelFeint && Reads.bCombat && Mode->Combat)
    {
        FString Why;
        if (!Mode->Combat->FeintDuel(Reads.CombatCaller, Why))
        {
            UE_LOG(LogLDAI, Log, TEXT("LD_AI_FEINT t=%lld contender=%s refused=%s"), NowMs, *Binding.GetContender().ToString(), *Why);
        }
    }
    const bool bSameWalk = Decision.DuelAnswer == 1 && !Decision.bDuelParry && LastDuelAnswer == 1 && LastDuelThreat == uint8(Decision.DuelThreat);
    LastDuelAnswer = uint8(Decision.DuelAnswer);
    LastDuelThreat = uint8(Decision.DuelThreat);
    if ((Decision.DuelAnswer != 0 && !bSameWalk) || Decision.bDuelParry)
    {
        FString Refused = TEXT("-");
        if (Decision.bDuelParry && Reads.bCombat && Mode->Combat)
        {
            FString Why;
            if (!Mode->Combat->StartDuelParry(Reads.CombatCaller, Why)) { Refused = Why.Replace(TEXT(" "), TEXT("_")); }
        }
        // 0 none, 1 walked out, 2 dashed, 3 parried, 4 early dash (flaw), 5 too late; threat 1 + ELDOpponentDuelThreatKind.
        UE_LOG(LogLDAI, Log, TEXT("LD_AI_DUEL t=%lld contender=%s answer=%u threat=%u flaw=%u parry_refused=%s"), NowMs,
            *Binding.GetContender().ToString(), uint32(Decision.DuelAnswer), uint32(Decision.DuelThreat), uint32(Frame.Self.Duel.Flaw), *Refused);
    }
    DispatchBuild(*Mode, Reads, Frame, Decision.Build, NowMs, Problem);
    Report(Frame, Decision, Problem);
}

bool ALDOpponentController::BuildFrame(ALDGameMode& Mode, int64 NowMs, FReads& Reads, FLDOpponentDecisionFrame& Frame,
    FString& Error) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_BuildFrame);
    using namespace LDOpponentControllerDetail;
    const uint32 Generation = Binding.GetMatch().Generation;
    FLDAISelfReadResult SelfRead = Mode.ReadAISelf(Binding);
    if (!SelfRead.Succeeded)
    {
        Error = SelfRead.Error.IsEmpty() ? TEXT("The core has no owner projection for this opponent.") : SelfRead.Error;
        return false;
    }
    if (!Mode.Combat || !Mode.Vision || !Mode.Development)
    {
        // A missing domain is an explicit stop; tracked requests stay pending until it answers.
        Error = TEXT("A combat, observation or progression domain of this match is unavailable.");
        return false;
    }
    Reads.Owner = MoveTemp(SelfRead.Self);
    const FLDOwnerState& Own = Reads.Owner;
    if (Own.Match != Generation || Own.ContenderId != Binding.GetContender())
    {
        Error = TEXT("The owner projection belongs to another match or contender.");
        return false;
    }
    const FLDPublicMatchView Public = Mode.ReadPublicMatch();
    if (Public.Generation != Generation)
    {
        Error = TEXT("The public match view belongs to another match.");
        return false;
    }
    // #198 §16.3: in a rest, the public room roster as every participant's HUD reads it (the own training dummy is not on it).
    if (Public.Phase == ELDMatchPhase::Rest)
    {
        const FLDLobbyView Lobby = Mode.ReadLobby();
        if (Lobby.Generation != Generation)
        {
            Error = TEXT("The public room roster belongs to another match.");
            return false;
        }
        for (const FLDLobbyMember& Member : Lobby.Members) { Frame.Public.Roster.Add(Member.ContenderId); }
    }
    Frame.Generation = Generation;
    Frame.POIs = POIs;
    if (Public.Showdown.bStarted)
    {
        Frame.POIs.RemoveAll([](const FLDOpponentPOI& Place) { return Place.Kind != ELDOpponentPOIKind::Capture; });
        // Turf Rush: the one turf is the main flagpole's circle; the rest reads from the public view.
        for (auto& Place : Frame.POIs) { if (Public.TurfRadiusCm > 0) { Place.FootCm = Public.TurfCentreCm; } }
        Frame.Public.TurfState = Public.CircleState;
        Frame.Public.TurfCentreCm = Public.TurfCentreCm;
        Frame.Public.TurfRadiusCm = Public.TurfRadiusCm;
        Frame.Public.Sprays = Public.Sprays;
        Frame.Public.SprayMs = Public.Showdown.SprayMs;
        Frame.Public.Gates = Public.Gates;
        Frame.Public.Emblems = Public.Emblems;
        // Phase 2F: the public static routes, pads and respawns, the read time and the end of the final.
        {
            const TArray<LDFieldEscort::FRoutePair>& Source = Mode.GetFinalRoutes();
            bool bSame = FinalRoutesMemo.Num() == Source.Num();
            for (int32 Index = 0; bSame && Index < Source.Num(); ++Index)
            {
                bSame = FinalRoutesMemo[Index].Main == Source[Index].Main && FinalRoutesMemo[Index].Side == Source[Index].Side;
            }
            if (!bSame)
            {
                FinalRoutesMemo.Reset(Source.Num());
                for (const LDFieldEscort::FRoutePair& Pair : Source)
                {
                    FLDOpponentRoute& Route = FinalRoutesMemo.AddDefaulted_GetRef();
                    Route.Main = Pair.Main;
                    Route.Side = Pair.Side;
                }
            }
            Frame.Public.FinalRoutes = MoveTemp(FinalRoutesMemo);
            FinalRoutesMemo.Reset();
        }
        Frame.Public.BoostPadsCm = Public.Showdown.BoostPadsCm;
        Frame.Public.BoostRadiusCm = Public.Showdown.BoostRadiusCm;
        Frame.Public.DeliverMs = Public.Showdown.DeliverMs;
        Frame.Public.ShowdownEndsAtMs = Public.Showdown.EndsAtMs;
    }
    Frame.Public.Phase = Public.Phase;
    Frame.Public.NowMs = NowMs;
    Frame.Public.StartedAtMs = Public.StartedAtMs;
    // #198: the public timeline; camp growth and the build stage read it like a human client does.
    Frame.Public.Timeline = Public.Timeline;
    Frame.Public.FieldNowMs = LDMatchTimeline::FieldNowFromView(Public.Timeline, NowMs);
    if (const ALDBrawlBoard* Board = ALDBrawlBoard::Find(GetWorld()))
    {
        Frame.Public.BrawlStage = Board->GetView().Stage;
        Frame.Public.BrawlRound = Board->GetView().Round;
    }
    // App Spec §5: before its tier opens an Upper camp stands as a Low camp and an Elite or Ancient camp as a Mid camp
    // (LDCamp::StandAs); the public field progress tells
    // which, as it tells a human reading the map.
    {
        const FLDDemoContentDefinitions& Approved = Content->Get();
        const uint8 CampSegment = LDCampGrowth::FieldSegment(Approved.Parameters, Frame.Public.FieldNowMs);
        for (FLDOpponentPOI& Place : Frame.POIs)
        {
            const FLDDemoMonsterDefinition* Monster = nullptr;
            FString Why;
            if (Place.Kind != ELDOpponentPOIKind::Camp || LDCampGrowth::TierOpen(Approved.Parameters, Place.Tier, CampSegment)) { continue; }
            const FLDDemoMonsterDefinition* StandIn = Content->FindMonster(Place.MonsterId, Monster, Why) && Monster
                ? LDCamp::StandAs(Approved, *Monster, CampSegment) : nullptr;
            if (!StandIn)
            {
                Error = TEXT("A camp place has no approved species to stand as before its tier opens: ") + Place.Id.ToString();
                return false;
            }
            Place.MonsterId = StandIn->Id;
            Place.Tier = StandIn->Tier;
        }
    }
    Frame.Public.Leader = Public.Leader.Leader;
    Frame.Public.LeaderLevel = Public.Leader.LeaderLevel;
    Frame.Public.LeaderCircleCentreCm = Public.Leader.CircleCentreCm;
    Frame.Public.LeaderBountyPool = Public.Leader.BountyPool;
    // Phase 2D 饥饿猎场: a dormant camp stands nowhere this segment, as its hidden icon tells a human.
    Frame.POIs.RemoveAll([&Public](const FLDOpponentPOI& Place)
        { return Place.Kind == ELDOpponentPOIKind::Camp && Public.CampActivation.IsDormant(Place.Id); });
    // P6 spec §10.3: the public mid-field objective, as every participant reads it.
    Frame.Public.Objectives = Public.Objectives;
    // The own claim comes from the owner view; the public view never names the claimer.
    Reads.ClaimedAirdrop = Own.Growth.AirdropClaimedSerial;
    Frame.Public.Daily = Public.Daily.Active;
    Frame.Public.DailySecondary = Public.Daily.SecondaryActive;
    Frame.Public.DailyVoted = Public.Daily.Result;
    Frame.Public.Bounty = Public.Daily.Bounty;
    Frame.Public.PotatoHolder = Public.Daily.PotatoHolder;
    Frame.Public.Tethers = Public.Daily.Tethers;
    // 天降横财: the hotspot's drop is walked to like the field airdrop while the field airdrop is not out.
    const bool bFieldDrop = Public.Airdrop.Phase == ELDAirdropPhase::Announced || Public.Airdrop.Phase == ELDAirdropPhase::Landed;
    const FLDAirdropView& ShownDrop = bFieldDrop ? Public.Airdrop : Public.Daily.RainDrop;
    if (ShownDrop.Phase == ELDAirdropPhase::Announced || ShownDrop.Phase == ELDAirdropPhase::Landed)
    {
        Frame.Public.AirdropPOI = ShownDrop.PointId;
        FLDOpponentPOI* Drop = Frame.POIs.FindByPredicate([&ShownDrop](const FLDOpponentPOI& Place)
        {
            return Place.Id == ShownDrop.PointId && Place.Kind == ELDOpponentPOIKind::Airdrop;
        });
        if (!Drop)
        {
            const auto* Capture = Frame.POIs.FindByPredicate([](const FLDOpponentPOI& Place)
            {
                return Place.Kind == ELDOpponentPOIKind::Capture;
            });
            if (Capture && !Capture->SurfaceId.IsNone())
            {
                const FName Surface = Capture->SurfaceId;
                Drop = &Frame.POIs.AddDefaulted_GetRef();
                Drop->Id = ShownDrop.PointId;
                Drop->Kind = ELDOpponentPOIKind::Airdrop;
                Drop->SurfaceId = Surface;
            }
        }
        if (Drop) { Drop->FootCm = ShownDrop.PositionCm; }
        Frame.Public.bAirdropLanded = ShownDrop.Phase == ELDAirdropPhase::Landed;
    }
    // #198 outer §5: the open camp markers, as every participant's public view lists them.
    for (const FLDFieldMarkerView& Marker : Public.Markers)
    {
        if (Marker.Phase == ELDFieldMarkerPhase::Revealed) { Frame.Public.MarkedCamps.Add(Marker.CampId); }
    }
    FLDOpponentSelf& Me = Frame.Self;
    Me.ContenderId = Own.ContenderId;
    Me.Phase = Own.LifePhase;
    Me.Life = Own.Life;
    // #305 spec §11.3: a delivery locker that is out now (public) joins the places as its own registered anchor.
    if (const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr)
    {
        for (const FLDLockerView& Locker : Public.Lockers)
        {
            const FLDMapBinding* Anchor = Registry->Resolve(Locker.AnchorId, Registry->Generation);
            if (!Anchor || Anchor->Surface.IsNone()) { continue; }
            FLDOpponentPOI& Place = Frame.POIs.AddDefaulted_GetRef();
            Place.Id = Anchor->Id;
            Place.Kind = ELDOpponentPOIKind::Locker;
            Place.SurfaceId = Anchor->Surface;
            Place.FootCm = Anchor->Position;
            Place.bColdLocker = Locker.bCold;
        }
    }
    // Unspawned or left: the policy stops without any further read.
    if (Own.LifePhase != ELDLifePhase::Alive && Own.LifePhase != ELDLifePhase::Dead) { return true; }
    // The own Combat view also explains a dead contender's persistent build; its card growth joins the derived attributes.
    if (!Mode.Combat->ResolveControllerCaller(*this, Reads.CombatCaller, Error)
        || !LD_TRACED(LDAI_FrameOwnerView, Mode.Combat->BuildOwnerView(Reads.CombatCaller, Reads.Combat)))
    {
        if (Error.IsEmpty()) { Error = TEXT("The own combat projection is unavailable."); }
        return false;
    }
    const FLDGrowthOwnerView& Growth = Own.Growth;
    if (Growth.Generation != Generation || Reads.Combat.Generation != Generation
        || !LD_TRACED(LDAI_FrameOwnBuild, LDOpponentFrame::ReadOwnBuild(Growth.Progression, Reads.Combat.CardGrowth, *Content, Me, Error, &OwnProjection)))
    {
        if (Error.IsEmpty()) { Error = TEXT("The own growth publication is not of this match."); }
        return false;
    }
    // The opening rest R0 starts at the match start; the drawn plan waits OpeningPickAfterMs into it.
    Me.OpeningPickAtMs = Public.StartedAtMs + OpeningPickAfterMs;
    Me.Commission = Own.Pacing.Commission;
    // Review1-C: the own place below the median level, the same the server's catch-up XP reads.
    Me.LevelsBehind = Mode.Growth ? Mode.Growth->LevelsBehindMedian(Me.ContenderId) : 0;
    if (Own.LifePhase == ELDLifePhase::Dead) { return true; }
    if (Reads.Combat.Generation != Generation || Reads.Combat.Life != Own.Life
        || !LDOpponentFrame::ReadOwnCombat(Reads.Combat, NowMs, Me, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The own combat projection is not of the current life yet."); }
        return false;
    }
    Reads.bCombat = true;
    FLDWorldView View;
    if (!LD_TRACED(LDAI_FrameObservation, Mode.Vision->EnumerateVisibleUnits(*this, ELDObservationPurpose::NewAttackOrder, View, Error))) { return false; }
    if (View.ObserverLife != Own.Life || View.Footprint.SourceStatus != ELDObservationSource::ActiveBody)
    {
        Error = TEXT("The own observation frame is not of the current living body yet.");
        return false;
    }
    if (!LD_TRACED(LDAI_FrameUnits, LDOpponentFrame::ReadObservedUnits(View, Generation, *Content, Frame.Units, Error))) { return false; }
    LDOpponentFrame::ReadWarnings(View, Frame.Warnings);
    LDOpponentFrame::ReadCastWarnings(View, Own.ContenderId, *Content, Frame.Warnings);
    // A camp this seat saw empty stays empty for the segment; the view forgets it when the next one begins.
    Frame.POIs.RemoveAll([&View](const FLDOpponentPOI& Place)
        { return Place.Kind == ELDOpponentPOIKind::Camp && View.WitnessedEmptyCamps.Contains(Place.Id); });
    if (const ALDCharacter* OwnBody = Cast<ALDCharacter>(GetPawn())) { Me.Seat = OwnBody->PresentationKey; }
    Me.TacticsOff = TacticsOff;
    Me.Persona = Persona;
    LDOpponentFrame::ReadGrounds(View, Me.Seat, Frame.Grounds);
    if (const FLDOpponentPOI* Capture = Frame.POIs.FindByPredicate([](const FLDOpponentPOI& Place) { return Place.Kind == ELDOpponentPOIKind::Capture; }))
    {
        LDOpponentFrame::ReadRecoveryOrbs(View, Capture->SurfaceId, Frame.POIs);
    }
#if WITH_DEV_AUTOMATION_TESTS
    // Only annotate already authorized visible units; the policy never queries hidden contenders.
    for (auto& Unit : Frame.Units) { Unit.bProtected |= Mode.IsDevPeaceful(Unit.ContenderId); }
#endif
    Frame.ViewRevision = View.Revision;
    Me.FootCm = View.Footprint.SourceFeetCm;
    // 淫人王 step 2: a brawl roster opponent's duel terms, its ring and its parry (DUEL.Brain), and the attacks it sees.
    if (const FLDBrawlRosterEntry* Entry = Content->Get().Combat.bBrain ? LDBrawlRoster::Of(GetWorld(), Me.ContenderId) : nullptr)
    {
        const FLDBrawlCombat& Rules = Content->Get().Combat;
        FLDOpponentDuel& Duel = Me.Duel;
        Duel.bOn = true;
        Duel.bLive = Mode.ModeActionsOpen(Me.ContenderId);
        Duel.Family = static_cast<ELDOpponentDuelFamily>(FMath::Clamp<int32>(int32(Entry - LDBrawlRoster::Entries().GetData()), 0,
            int32(ELDOpponentDuelFamily::Tempo)));
        Duel.Flaw = LDOpponentPolicy::DuelFlawOf(Entry->Flaw);
        Duel.FlawMs = Entry->FlawMs;
        Duel.ReactionMeanMs = Entry->ReactionMeanMs;
        Duel.ReactionSdMs = Entry->ReactionSdMs;
        Duel.MissBp = Entry->MissBp;
        Duel.PreferCm = Entry->PreferCm;
        Duel.TickMs = DuelTickMs;
        Duel.PunishBp = Entry->PunishBp;
        Duel.FeintBp = Entry->FeintBp;
        Duel.bFeint = Rules.bFeint;
        Duel.FeintCostP2 = Rules.FeintMomentumP2;
        Mode.Combat->ReadDuelWindup(Reads.CombatCaller.EntityId, Duel.WindupFromMs, Duel.WindupUntilMs);
        double Nearest = TNumericLimits<double>::Max();
        for (int32 Ring = 0; Ring < 8; ++Ring)
        {
            const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Ring);
            if (!Arena) { continue; }
            const double Gap = FVector::Dist2D(Arena->CentreWorld(), Me.FootCm);
            if (Gap >= Nearest || Gap > double(Arena->GetState().BoundaryRadiusCm) + LDOpponentPolicy::DuelEdgeBandCm) { continue; }
            Nearest = Gap;
            Duel.RingCentreCm = Arena->CentreWorld();
            Duel.RingRadiusCm = Arena->GetState().BoundaryRadiusCm;
            Duel.bRailsDown = Arena->GetState().bRailsDown;
            // The shrink is public and even: read where the edge will be, so a body walks in before it arrives.
            const ALDBrawlBoard* Board = Duel.bRailsDown ? ALDBrawlBoard::Find(GetWorld()) : nullptr;
            if (Board && Board->GetView().RingViews.IsValidIndex(Ring) && Board->GetView().RingViews[Ring].RailDropAtMs > 0
                && Board->GetView().ShrinkMs > 0)
            {
                const FLDBrawlBoardView& Shown = Board->GetView();
                Duel.RingRadiusCm = LDBrawlArena::BoundaryAt(NowMs + LDOpponentPolicy::DuelEdgeLeadMs - Shown.RingViews[Ring].RailDropAtMs,
                    Shown.ShrinkMs, double(Shown.ShrunkRadiusCm));
            }
        }
        Duel.bParry = Rules.bParry;
        Duel.ParryWindowMs = Rules.ParryWindowMs;
        Duel.ParryReadyAtMs = Mode.Combat->DuelParryReadyAt(Reads.CombatCaller.EntityId);
        Duel.ActLockUntilMs = Mode.Combat->DuelActLockUntil(Reads.CombatCaller.EntityId);
        LDOpponentFrame::ReadDuelThreats(View, Own.ContenderId, Me.FootCm, *Content, Frame.Warnings, Frame.DuelThreats);
    }
    if (Public.Showdown.bStarted && Public.TurfRadiusCm > 0 && !Public.Gates.IsEmpty())
    {
        // Turf Rush on the field streets: the walks to the turf and to the gate, not the straight lines, time the trips.
        // An unanswered path stays unknown; the policy then treats a public deadline conservatively.
        if (TurfPathGeneration != Generation || NowMs - TurfPathAtMs >= TurfPathRefreshMs)
        {
            const auto Measure = [&](const FVector& Goal)
            {
                double PathCm = -1.;
                FString PathError;
                return ReadPathTo(Me.FootCm, Goal, PathCm, PathError) ? TOptional<double>(PathCm) : TOptional<double>();
            };
            TurfPathCache = Measure(Public.TurfCentreCm);
            GatePathCache = Measure(Public.Gates[0].CentreCm);
            TurfPathAtMs = NowMs;
            TurfPathGeneration = Generation;
        }
        Frame.CapturePathCm = TurfPathCache;
        Frame.GatePathCm = GatePathCache;
    }
    // Phase 2F (推人几何预判): the static street behind a visible contender standing at a gate or the F3 dock, on the own line
    // through his foot. Static map geometry only (WorldStatic), traced from a body the own sight already shows.
    {
        TArray<TPair<FVector, double>, TInlineAllocator<4>> Circles;
        for (const FLDDeliveryGateView& Gate : Frame.Public.Gates) { Circles.Emplace(Gate.CentreCm, Gate.RadiusCm); }
        for (const FLDObjectiveView& Row : Frame.Public.Objectives)
        {
            if (Row.Kind == ELDObjectiveKind::Escort && Row.Phase == ELDObjectivePhase::Open) { Circles.Emplace(Row.CentreCm, Row.RadiusCm); }
        }
        for (FLDOpponentUnit& Unit : Frame.Units)
        {
            if (Unit.Kind != ELDOpponentUnitKind::Contender || !GetWorld()) { continue; }
            const TPair<FVector, double>* In = Circles.FindByPredicate([&Unit](const TPair<FVector, double>& Circle)
                { return FVector::Dist2D(Unit.FootCm, Circle.Key) <= Circle.Value; });
            const FVector Way = (Unit.FootCm - Me.FootCm).GetSafeNormal2D();
            if (!In || Way.IsNearlyZero()) { continue; }
            FCollisionQueryParams Params(SCENE_QUERY_STAT(LDAIWallBehind), false);
            Params.AddIgnoredActor(GetPawn());
            FHitResult Hit;
            const FVector Start = Unit.FootCm + FVector(0., 0., LDOpponentControllerDetail::WallProbeHeightCm);
            if (GetWorld()->LineTraceSingleByObjectType(Hit, Start, Start + Way * (2. * In->Value),
                FCollisionObjectQueryParams(ECC_WorldStatic), Params) && Hit.bBlockingHit)
            {
                Unit.WallBehindCm = Hit.Distance;
            }
        }
    }
    // Retreat ranking scales sight by the support heights the sight query itself uses.
    for (auto& Unit : Frame.Units) { Unit.SightGroundZ = Mode.Vision->SightGroundZ(Unit.FootCm); }
    for (auto& Place : Frame.POIs) { Place.SightGroundZ = Mode.Vision->SightGroundZ(Place.FootCm); }
    return true;
}

bool ALDOpponentController::ReadPathTo(const FVector& FootCm, const FVector& GoalCm, double& OutCm, FString& Error) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_ReadPathTo);
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDOpponentPOI* Capture = POIs.FindByPredicate([](const FLDOpponentPOI& POI) { return POI.Kind == ELDOpponentPOIKind::Capture; });
    FCollisionShape Capsule;
    if (!Registry || !Registry->Enabled() || !Capture || !ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("A public path cannot be queried."); }
        return false;
    }
    FLDLegalGround From, To;
    From.World = To.World = Registry->Revision();
    From.FootCm = FootCm;
    // One registered ground (D02); the registry still re-checks the body's real support for this hint.
    From.SurfaceId = Capture->SurfaceId;
    To.FootCm = GoalCm;
    To.SurfaceId = Capture->SurfaceId;
    FLDCompletePath Path;
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    if (!Registry->QueryCompletePath(Registry->Revision(), From, To, Capsule, Path, Failure, Error)) { return false; }
    OutCm = Path.LengthCm;
    return true;
}

FLDOrderCaller ALDOpponentController::OrderCaller(const FReads& Reads)
{
    FLDOrderCaller Caller;
    Caller.Match = Binding.GetMatch();
    Caller.Body = Reads.Owner.BodyRef;
    Caller.Controller = this;
    return Caller;
}

void ALDOpponentController::Learn(const FLDOpponentRetryKey& Key, ELDOpponentSettle Settle, const FLDOpponentSelf& Self,
    int64 NowMs)
{
    ELDOpponentOutcome Outcome = ELDOpponentOutcome::Failed;
    if (LDOpponentRequests::ToOutcome(Settle, Outcome))
    {
        LDOpponentPolicy::RecordOutcome(Policy, Key, Outcome, Self, NowMs, Content->Get().Parameters.AI);
    }
}

void ALDOpponentController::SettleOrders(const FReads& Reads, const FLDOpponentDecisionFrame& Frame, int64 NowMs, FString& Problem)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_SettleOrders);
    if (!Navigation) { return; }
    const FLDOpponentSelf& Self = Frame.Self;
    const FLDOrderCaller Caller = OrderCaller(Reads);
    // Navigation applies a queued request at the next Actions phase; past that promise plus the longest retry
    // wait a request counts as a failed attempt instead of holding the body forever.
    const int64 Patience = Content->Get().Parameters.AI.RetryMaxBackoffMs;
    if (StopTrack.bHas)
    {
        const FLDOrderReceipt Receipt = Navigation->QueryOrder(Caller, StopTrack.Identity);
        if (Receipt.Status != ELDOrderStatus::Queued || NowMs > StopTrack.SentAtMs + Patience) { StopTrack.bHas = false; }
    }
    if (Candidate.bHas)
    {
        const FLDOrderReceipt Receipt = Navigation->QueryOrder(Caller, Candidate.Request.Identity);
        const ELDOpponentSettle Settle = LDOpponentRequests::SettleOrder(Receipt);
        if (Receipt.Status == ELDOrderStatus::Queued)
        {
            if (NowMs <= Candidate.SentAtMs + Patience) { return; }
            Problem = TEXT("order admission overdue");
            Learn(Candidate.Intent.Key, ELDOpponentSettle::Failed, Self, NowMs);
            Candidate = FOrderTrack();
        }
        else if (Receipt.Status == ELDOrderStatus::Rejected)
        {
            // A refused replacement leaves the incumbent order running unchanged.
            ++Tally.OrdersRejected;
            Learn(Candidate.Intent.Key, Settle, Self, NowMs);
            // Only a refusal for ground or path speaks about the body's walking; any other leaves its budget as it was.
            if (Receipt.Failure == ELDOrderFailure::InvalidGround || Receipt.Failure == ELDOrderFailure::NoCompletePath)
            {
                LDOpponentPolicy::RecordWalkAdmission(Policy, Candidate.Intent.Key, true, Self, NowMs, Content->Get().Parameters.AI);
            }
            Candidate = FOrderTrack();
        }
        else
        {
            // Admitted, or cancelled together with the incumbent by a Stop or a life end: it replaced the incumbent.
            // An admitted attack may strike in place without planning any path, so only a ground walk proves the body can walk.
            if (Receipt.Status != ELDOrderStatus::Cancelled && Candidate.Intent.Kind != ELDOpponentBodyKind::AttackUnit)
            {
                LDOpponentPolicy::RecordWalkAdmission(Policy, Candidate.Intent.Key, false, Self, NowMs, Content->Get().Parameters.AI);
            }
            Incumbent = Candidate;
            Incumbent.Status = LDOpponentFrame::OrderStatus(Receipt.Status);
            Candidate = FOrderTrack();
            // A detour leg that already reached its waypoint is no arrival: it goes on to the final leg below.
            if (!(Incumbent.bDetour && Receipt.Status == ELDOrderStatus::Completed))
            {
                if (Settle != ELDOpponentSettle::InFlight) { FinishIncumbent(Settle, Self, NowMs); }
                return;
            }
        }
    }
    if (Incumbent.bHas && !Incumbent.bFinal)
    {
        const FLDOrderReceipt Receipt = Navigation->QueryOrder(Caller, Incumbent.Request.Identity);
        Incumbent.Status = LDOpponentFrame::OrderStatus(Receipt.Status);
        const ELDOpponentSettle Settle = LDOpponentRequests::SettleOrder(Receipt);
        if (Incumbent.bDetour && Receipt.Status == ELDOrderStatus::Completed)
        {
            // The waypoint is not the arrival: the final leg (routed again) is sent and the policy keeps seeing a walk.
            FLDSpatialOrderRequest Final = Incumbent.Request;
            Final.GroundCm = Incumbent.FinalGroundCm;
            FVector Waypoint;
            bool bAgain = RouteAroundGrounds(Frame, Self.FootCm, Final, Waypoint);
            if (bAgain && LDOpponentControllerDetail::SameDetour(Waypoint, Incumbent.Request.GroundCm))
            {
                SpentDetourCm = Waypoint;
                bAgain = false;
            }
            const FLDOpponentBodyIntent Intent = Incumbent.Intent;
            const FVector FinalCm = Incumbent.FinalGroundCm;
            Incumbent.bDetour = false;
            if (bAgain) { Final.GroundCm = Waypoint; }
            if (SubmitWalk(Reads, Intent, Final, bAgain, FinalCm, Self, NowMs, Problem)) { return; }
        }
        if (Settle != ELDOpponentSettle::InFlight) { FinishIncumbent(Settle, Self, NowMs); }
    }
}

bool ALDOpponentController::RouteAroundGrounds(const FLDOpponentDecisionFrame& Frame, const FVector& FootCm,
    const FLDSpatialOrderRequest& Request, FVector& Out, bool bOnlyBodies, const FLDOpponentUnit** OutWalling) const
{
    if (OutWalling) { *OutWalling = nullptr; }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_RouteAroundGrounds);
    if (Request.Kind != ELDSpatialOrderKind::MoveGround) { return false; }
    const bool bEnemyGrounds = !bOnlyBodies
        && Frame.Grounds.ContainsByPredicate([](const FLDOpponentGround& Ground) { return Ground.bEnemy; });
    // Bodies pass each other while walking (soft collision, PO 2026-12-11, superseding B01 T03-02's body routing): no camp
    // member walls a walk, so no body is routed round.
    TArray<LDOpponentPolicy::FBodyDisc> Bodies;
    TArray<const FLDOpponentUnit*> BodyUnits;
    if (!bEnemyGrounds && Bodies.IsEmpty()) { return false; }
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    FCollisionShape Capsule;
    FString Error;
    if (!Registry || !Registry->Enabled() || !ULDMapRegistry::ContentCapsule(*Content, Capsule, Error)) { return false; }
    const double Walker = Capsule.GetCapsuleRadius();
    const int64 CostBp = Content->Get().Parameters.AI.EnemyGroundPathCostBp;
    FString LastWhy;
    const auto Path = [&](const FVector& A, const FVector& B, FLDCompletePath& Result)
    {
        FLDLegalGround From, To;
        From.World = To.World = Registry->Revision();
        From.FootCm = A;
        To.FootCm = B;
        From.SurfaceId = To.SurfaceId = Request.SurfaceHint;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        return Registry->QueryCompletePath(Registry->Revision(), From, To, Capsule, Result, Failure, LastWhy);
    };
    const auto Blocked = [&](const TArray<FVector>& Points, FVector& Along)
    { return LDOpponentPolicy::BlockingBody(Points, Bodies, Walker, LDOpponentPolicy::BodyLookaheadCm, Along); };
    FLDCompletePath Direct;
    // Without a direct path Navigation refuses the walk itself; a detour never hides that.
    if (!Path(FootCm, Request.GroundCm, Direct)) { return false; }
    TArray<FVector> Detours;
    if (bEnemyGrounds) { LDOpponentPolicy::GroundDetours(FootCm, Request.GroundCm, Frame.Grounds, Detours); }
    FVector Along;
    const int32 Blocker = Blocked(Direct.Points, Along);
    // A blocked direct walk is never kept while a clear detour exists.
    double Best = Blocker == INDEX_NONE ? LDOpponentPolicy::GroundWeightedCm(Direct.Points, Frame.Grounds, CostBp)
        : TNumericLimits<double>::Max();
    if (Blocker != INDEX_NONE)
    {
        TArray<FVector> Around;
        LDOpponentPolicy::BodyDetours(Bodies[Blocker], Along, Walker, Around);
        Detours.Append(Around);
    }
    bool bDetour = false;
    // Why each detour was refused (no route there, its leg meets a body, no route on from it), for the blocked report.
    int32 NoLeg = 0, LegBlocked = 0, NoFinal = 0;
    for (const FVector& Waypoint : Detours)
    {
        FLDCompletePath First, Second;
        FVector Unused;
        // A body detour stands at the body's own level (a ground detour at the walker's), not the walker's when they differ.
        if (!Path(FootCm, Waypoint, First)) { ++NoLeg; continue; }
        if (Blocked(First.Points, Unused) != INDEX_NONE) { ++LegBlocked; continue; }
        // The leg's legal end ground: the registry appends it when navigation moved the end sideways, otherwise its last
        // point is the navigation end, EndProjectionCm above or below it (EndProjectionCm is an offset, not a position).
        const FVector Reached = First.EndProjectionCm.SizeSquared2D() > UE_KINDA_SMALL_NUMBER ? First.Points.Last()
            : First.Points.Last() - First.EndProjectionCm;
        if (!Path(Reached, Request.GroundCm, Second)) { ++NoFinal; continue; }
        const double Cost = LDOpponentPolicy::GroundWeightedCm(First.Points, Frame.Grounds, CostBp)
            + LDOpponentPolicy::GroundWeightedCm(Second.Points, Frame.Grounds, CostBp);
        if (Cost < Best)
        {
            Best = Cost;
            Out = Reached;
            bDetour = true;
        }
    }
    if (Blocker != INDEX_NONE && !bDetour)
    {
        if (OutWalling) { *OutWalling = BodyUnits[Blocker]; }
        UE_LOG(LogLDAI, Display, TEXT("LD_AI_BODY_BLOCKED contender=%s foot=%s body=%s goal=%s detours=%d no_leg=%d leg_blocked=%d no_final=%d last=%s"),
            *Binding.GetContender().ToString(), *LDLog::Cm(FootCm), *LDLog::Cm(Bodies[Blocker].CentreCm), *LDLog::Cm(Request.GroundCm),
            Detours.Num(), NoLeg, LegBlocked, NoFinal, *LastWhy);
    }
    return bDetour;
}

bool ALDOpponentController::SubmitWalk(const FReads& Reads, const FLDOpponentBodyIntent& Intent, FLDSpatialOrderRequest Request,
    bool bDetour, const FVector& FinalGroundCm, const FLDOpponentSelf& Self, int64 NowMs, FString& Problem)
{
    FLDMoveIdentity Identity;
    if (!LDOpponentRequests::NextMoveIdentity(LastIdentity, Binding.GetMatch().Generation, Reads.Owner.Life, false, Identity))
    {
        Problem = TEXT("The order identity space of this life is exhausted.");
        Learn(Intent.Key, ELDOpponentSettle::Failed, Self, NowMs);
        return false;
    }
    Request.Identity = Identity;
    LastIdentity = Identity;
    ++Tally.Orders;
    Tally.GroundDetours += bDetour ? 1 : 0;
    const FLDOrderReceipt Receipt = Navigation->SubmitOrder(OrderCaller(Reads), Request);
    StopTrack = FStopTrack();
    if (Receipt.Status == ELDOrderStatus::Rejected)
    {
        ++Tally.OrdersRefused;
        Learn(Intent.Key, LDOpponentRequests::SettleOrder(Receipt), Self, NowMs);
        return false;
    }
    Candidate = FOrderTrack();
    Candidate.bHas = true;
    Candidate.Intent = Intent;
    Candidate.Request = Request;
    Candidate.Status = ELDOpponentOrderStatus::Pending;
    Candidate.SentAtMs = NowMs;
    Candidate.bDetour = bDetour;
    Candidate.FinalGroundCm = FinalGroundCm;
    return true;
}

void ALDOpponentController::FinishIncumbent(ELDOpponentSettle Settle, const FLDOpponentSelf& Self, int64 NowMs)
{
    Incumbent.bFinal = true;
    Learn(Incumbent.Intent.Key, Settle, Self, NowMs);
}

void ALDOpponentController::SettleDirectAction(ALDGameMode& Mode, const FReads& Reads, const FLDOpponentSelf& Self,
    int64 NowMs, FString& Problem)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_SettleDirectAction);
    if (!Action.bHas || Action.bFinal) { return; }
    const FLDCombatActionReceipt Receipt = Mode.Combat->QueryActionReceipt(Reads.CombatCaller, Action.DirectSequence);
    ELDOpponentSettle Settle = LDOpponentRequests::SettleAction(Receipt);
    if (Settle == ELDOpponentSettle::InFlight)
    {
        // Queued is admitted at the next Actions phase; Accepted ends at the release time Combat published for it.
        const bool bReleasing = Receipt.Phase == ELDCombatPhase::Accepted && Receipt.CombatToken != 0
            && Reads.Combat.ActionToken == Receipt.CombatToken;
        const int64 PromisedMs = bReleasing ? FMath::Max(Action.SentAtMs, Reads.Combat.ActionReleaseAtMs) : Action.SentAtMs;
        if (NowMs <= PromisedMs + Content->Get().Parameters.AI.RetryMaxBackoffMs) { return; }
        FLDCombatCancelRequest Cancel;
        Cancel.Generation = Binding.GetMatch().Generation;
        Cancel.Life = Reads.Owner.Life;
        Cancel.ThroughDirectSequence = Action.DirectSequence;
        // One cancel bounded by this sequence; released effects and later sequences are untouched.
        Mode.Combat->CancelAction(Reads.CombatCaller, Cancel);
        Problem = TEXT("action receipt overdue; cancelled");
        Settle = ELDOpponentSettle::Failed;
    }
    Action.bFinal = true;
    Tally.DashesLanded += Settle == ELDOpponentSettle::Succeeded && Action.Intent.Source == ELDOpponentSourceSlot::Dash ? 1 : 0;
    Learn(Action.Intent.Key, Settle, Self, NowMs);
}

void ALDOpponentController::SettleBuild(ALDGameMode& Mode, const FLDOpponentSelf& Self, int64 NowMs, FString& Problem)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_SettleBuild);
    if (!Build.bHas || !Mode.Development) { return; }
    const ELDOpponentSettle Settle = LDOpponentRequests::SettleBuildQuery(
        Mode.Development->QueryBuildReceipt(Binding.GetContender(), Build.Query));
    if (Settle == ELDOpponentSettle::InFlight)
    {
        // Growth commits at the next Transactions phase. A late receipt is reported; the request is never
        // replaced, because its family accepts no other request while it is pending.
        if (NowMs > Build.SentAtMs + Content->Get().Parameters.AI.RetryMaxBackoffMs) { Problem = TEXT("build receipt overdue"); }
        return;
    }
    Learn(Build.Key, Settle, Self, NowMs);
    Build = FBuildTrack();
}

void ALDOpponentController::ComposeFrame(FLDOpponentDecisionFrame& Frame) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_ComposeFrame);
    using namespace LDOpponentControllerDetail;
    FLDOpponentOrder& Current = Frame.Order;
    Current = FLDOpponentOrder();
    if (Action.bHas && !Action.bFinal)
    {
        Current.Kind = ELDOpponentOrderKind::Action;
        Current.Status = ELDOpponentOrderStatus::Active;
    }
    else if (Candidate.bHas)
    {
        // The latest intent stays visible while Navigation has not admitted or refused it.
        Current.Kind = OrderKindOf(Candidate.Intent.Kind);
        Current.Status = ELDOpponentOrderStatus::Pending;
        Current.POI = Candidate.Intent.POI;
        Current.Handle = Candidate.Intent.Handle;
        Current.Epoch = Candidate.Intent.Epoch;
    }
    else if (Incumbent.bHas)
    {
        Current.Kind = OrderKindOf(Incumbent.Intent.Kind);
        Current.Status = Incumbent.Status;
        Current.POI = Incumbent.Intent.POI;
        Current.Handle = Incumbent.Intent.Handle;
        Current.Epoch = Incumbent.Intent.Epoch;
    }
    Frame.bBuildChangeInFlight = Build.bHas;
    // An attack on the walling member keeps it published until the member is gone from sight (dead, or another epoch).
    const FOrderTrack& Latest = Candidate.bHas ? Candidate : Incumbent;
    if (Walled.Handle.IsValid() && Latest.bHas && !Latest.bFinal && Latest.Intent.Kind == ELDOpponentBodyKind::AttackUnit
        && Latest.Intent.Handle == Walled.Handle)
    {
        Walled.UntilMs = FMath::Max(Walled.UntilMs, Frame.Public.NowMs + LDOpponentPolicy::BodyRerouteIntervalMs);
    }
    if (Walled.UntilMs >= Frame.Public.NowMs && Frame.Units.ContainsByPredicate([this](const FLDOpponentUnit& Unit)
        { return Unit.Handle == Walled.Handle && Unit.Epoch == Walled.Epoch; }))
    {
        Frame.WallingHandle = Walled.Handle;
        Frame.WallingEpoch = Walled.Epoch;
    }
}

void ALDOpponentController::DispatchBody(ALDGameMode& Mode, const FReads& Reads, const FLDOpponentDecisionFrame& Frame,
    const FLDOpponentBodyIntent& Intent, int64 NowMs, FString& Problem)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_DispatchBody);
    if (Intent.Kind == ELDOpponentBodyKind::None || Intent.Kind == ELDOpponentBodyKind::Keep)
    {
        // Bodies pass each other while walking (soft collision): a kept walk needs no routing round camp members.
        return;
    }
    const FLDOpponentSelf& Self = Frame.Self;
    const uint32 Generation = Binding.GetMatch().Generation;
    const uint32 Life = Reads.Owner.BodyRef.Victim.Life;
    if (!Reads.bCombat || !Navigation || !Mode.Combat)
    {
        Problem = TEXT("A body intent arrived without a current living body.");
        return;
    }
    // Taunted: Navigation chases the taunter and Combat refuses abilities; wait instead of retrying.
    if (LDOpponentRequests::BodyIntentsHeld(Reads.Combat, NowMs)) { return; }
    if (Intent.Kind == ELDOpponentBodyKind::Stop)
    {
        // One stop covers the incumbent and a queued candidate. A refused stop is retried a bounded number of
        // times for the same orders; they then run to their own end.
        const bool bLive = Candidate.bHas || (Incumbent.bHas && !Incumbent.bFinal);
        if (!bLive || StopTrack.bHas || StopTrack.Attempts >= Content->Get().Parameters.AI.RetryMaxAttempts) { return; }
        FLDMoveIdentity Identity;
        ++StopTrack.Attempts;
        if (!LDOpponentRequests::NextMoveIdentity(LastIdentity, Generation, Life, true, Identity))
        {
            Problem = TEXT("The order identity space of this life is exhausted.");
            return;
        }
        LastIdentity = Identity;
        ++Tally.Stops;
        const FLDOrderReceipt Receipt = Navigation->CancelOrder(OrderCaller(Reads), Identity, ELDOrderCancelReason::Stop);
        if (Receipt.Status == ELDOrderStatus::Rejected)
        {
            Problem = FString::Printf(TEXT("stop refused failure=%u"), uint32(Receipt.Failure));
            return;
        }
        StopTrack.bHas = true;
        StopTrack.Identity = Identity;
        StopTrack.SentAtMs = NowMs;
        return;
    }
    if (Intent.Kind == ELDOpponentBodyKind::Activate)
    {
        FLDCombatActionRequest Request;
        FString Error;
        if (DirectSequence == MAX_uint64 || !LDOpponentRequests::BuildAction(Intent, Generation, Life, DirectSequence + 1,
            Reads.Combat.SourceRevision, Request, Error))
        {
            Problem = Error.IsEmpty() ? FString(TEXT("The direct sequence of this match is exhausted.")) : Error;
            Learn(Intent.Key, ELDOpponentSettle::Failed, Self, NowMs);
            return;
        }
        DirectSequence = Request.DirectSequence;
        ++Tally.Actions;
        Tally.Dashes += Intent.Source == ELDOpponentSourceSlot::Dash ? 1 : 0;
        const ELDOpponentSettle Settle = LDOpponentRequests::SettleAction(Mode.Combat->SubmitAction(Reads.CombatCaller, Request));
        Action = FActionTrack();
        Action.bHas = true;
        Action.Intent = Intent;
        Action.DirectSequence = Request.DirectSequence;
        Action.SentAtMs = NowMs;
        if (Settle != ELDOpponentSettle::InFlight)
        {
            // A fresh submission resolves at once only when Combat refused it on receipt.
            ++Tally.ActionsRefused;
            Action.bFinal = true;
            Learn(Intent.Key, Settle, Self, NowMs);
        }
        else { TrackBarrage(Frame, Intent, Request.DirectSequence, Life, NowMs); }
        return;
    }
    FLDMoveIdentity Identity;
    FLDSpatialOrderRequest Request;
    FString Error;
    // P1-A: a body a push carries off its feet sends no walk (Navigation could not plan it mid-air); the next decision after
    // the landing does.
    const auto* OwnBody = Cast<ALDCharacter>(GetPawn());
    const auto* OwnMove = OwnBody ? Cast<ULDCharacterMovementComponent>(OwnBody->GetCharacterMovement()) : nullptr;
    if (OwnMove && OwnMove->IsKnockbackAirborne()) { return; }
    if (!LDOpponentRequests::NextMoveIdentity(LastIdentity, Generation, Life, false, Identity)
        || !LDOpponentRequests::BuildOrder(Intent, Frame.POIs, Identity, Request, Error))
    {
        Problem = Error.IsEmpty() ? FString(TEXT("The order identity space of this life is exhausted.")) : Error;
        Learn(Intent.Key, ELDOpponentSettle::Failed, Self, NowMs);
        return;
    }
    // Spec §13: a walk goes around a visible enemy ground state when that is cheaper by AI.EnemyGroundPathCost. A newer
    // submission replaces a still-queued candidate in Navigation.
    FVector Waypoint;
    const bool bDetour = RouteAroundGrounds(Frame, Self.FootCm, Request, Waypoint);
    const FVector FinalCm = Request.GroundCm;
    if (bDetour) { Request.GroundCm = Waypoint; }
    SubmitWalk(Reads, Intent, Request, bDetour, FinalCm, Self, NowMs, Problem);
}

void ALDOpponentController::TrackBarrage(const FLDOpponentDecisionFrame& Frame, const FLDOpponentBodyIntent& Intent, uint64 Sequence,
    uint32 Life, int64 NowMs)
{
    Barrage = FBarrageTrack();
    const bool bAimed = Intent.TargetMode == ELDDemoTargetMode::DirectionProjectile || Intent.TargetMode == ELDDemoTargetMode::GroundPoint;
    if (!Content || !bAimed || !Intent.Key.Target.IsValid() || Intent.Source == ELDOpponentSourceSlot::Dash) { return; }
    const FLDOpponentActive* Active = Frame.Self.Actives.FindByPredicate([&Intent](const FLDOpponentActive& Row)
        { return Row.Slot == uint8(Intent.Source); });
    const FLDOpponentUnit* Target = Frame.Units.FindByPredicate([&Intent](const FLDOpponentUnit& Unit)
        { return Unit.Handle == Intent.Key.Target; });
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!Active || !Target || !LDOpponentPolicy::EffectiveActive(Frame.Self, *Active, *Content, Terms, Error) || Terms.BarrageShots < 2)
    { return; }
    Barrage.bHas = true;
    Barrage.DirectSequence = Sequence;
    Barrage.Life = Life;
    Barrage.Handle = Target->Handle;
    Barrage.Epoch = Target->Epoch;
    Barrage.Mode = Terms.Target.Mode;
    if (Barrage.Mode == ELDDemoTargetMode::DirectionProjectile)
    { Barrage.FlightSpeedCmPerSec = LDCombatSourceRules::FlightSpeedCmPerSec(Terms.Target, Terms.Values); }
    else if (const FLDDemoEffectDefinition* Impact = Terms.Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::GroundImpact; }))
    { Barrage.FixedMs = FMath::Max<int64>(Impact->DelayMs, 0); }
    // No shot follows before the release; the last one fires by the end of the window.
    Barrage.NextAimAtMs = NowMs + FMath::Max<int64>(Terms.WindupMs, 0);
    Barrage.UntilMs = Barrage.NextAimAtMs + FMath::Max<int64>(Terms.BarrageWindowMs, 0) + BarrageAimSlackMs;
    Barrage.LastFootCm = Target->FootCm;
    // The first steer starts the motion samples from its own observation read; until then the policy's sighted velocity leads.
    Barrage.LastSeenAtMs = -1;
    Barrage.VelocityCm = LDOpponentPolicy::SightedVelocity(Policy, *Target);
}

void ALDOpponentController::SteerBarrage(ALDGameMode& Mode, int64 NowMs)
{
    if (!Barrage.bHas) { return; }
    if (NowMs > Barrage.UntilMs) { Barrage = FBarrageTrack(); return; }
    if (NowMs < Barrage.NextAimAtMs || !Mode.Combat || !Mode.Vision || !Content) { return; }
    Barrage.NextAimAtMs = NowMs + BarrageAimEveryMs;
    // Only what the own sight shows now: the target's foot and the motion between its sightings.
    FLDWorldView View;
    FString Error;
    TArray<FLDOpponentUnit> Units;
    if (!Mode.Vision->EnumerateVisibleUnits(*this, ELDObservationPurpose::NewAttackOrder, View, Error)
        || View.Footprint.SourceStatus != ELDObservationSource::ActiveBody
        || !LDOpponentFrame::ReadObservedUnits(View, Binding.GetMatch().Generation, *Content, Units, Error)) { return; }
    const FLDOpponentUnit* Target = Units.FindByPredicate([this](const FLDOpponentUnit& Unit)
        { return Unit.Handle == Barrage.Handle && Unit.Epoch == Barrage.Epoch; });
    // Out of sight: the shots keep the last lead synced.
    if (!Target) { return; }
    // The motion between two observation samples (a frame not yet refreshed keeps the last velocity).
    const int64 SeenAtMs = View.SampledAtAuthorityMs > 0 ? View.SampledAtAuthorityMs : NowMs;
    if (Barrage.LastSeenAtMs >= 0 && SeenAtMs > Barrage.LastSeenAtMs)
    {
        const FVector Moved = Target->FootCm - Barrage.LastFootCm;
        Barrage.VelocityCm = FVector(Moved.X, Moved.Y, 0.) * (1000. / double(SeenAtMs - Barrage.LastSeenAtMs));
    }
    if (SeenAtMs > Barrage.LastSeenAtMs)
    {
        Barrage.LastFootCm = Target->FootCm;
        Barrage.LastSeenAtMs = SeenAtMs;
    }
    const FVector From = View.Footprint.SourceFeetCm;
    const FVector Led = LDOpponentPolicy::LeadPoint(From, Target->FootCm, Barrage.VelocityCm, Barrage.FixedMs, Barrage.FlightSpeedCmPerSec);
    FLDCombatCaller Caller;
    if (!Mode.Combat->ResolveControllerCaller(*this, Caller, Error)) { return; }
    Mode.Combat->SubmitBarrageAim(Caller, Barrage.Life, Barrage.DirectSequence, (Led - From).GetSafeNormal2D(), Led);
}

void ALDOpponentController::DispatchBuild(ALDGameMode& Mode, const FReads& Reads, const FLDOpponentDecisionFrame& Frame,
    const FLDOpponentBuildIntent& Intent, int64 NowMs, FString& Problem)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_DispatchBuild);
    if (Intent.Kind == ELDOpponentBuildKind::None || Build.bHas) { return; }
    const FLDOpponentSelf& Self = Frame.Self;
    FString Error;
    FLDBuildCommand Command;
    if (!Mode.Development || !LDOpponentRequests::BuildCommand(Intent, Reads.Owner.Growth.Progression, *Content, BuildRequestId,
        Command, Error))
    {
        Problem = Error.IsEmpty() ? FString(TEXT("The progression domain is unavailable.")) : Error;
        Learn(Intent.Key, ELDOpponentSettle::Failed, Self, NowMs);
        return;
    }
    ++Tally.Builds;
    const FLDSubmitResult Result = Mode.Development->QueueBuild(Binding.GetContender(), Command);
    const uint64 RequestId = BuildRequestId;
    // Only a reserved sequence is consumed; an unreserved admission refusal leaves the id to the next request.
    if (Result.bSequenceReserved) { ++BuildRequestId; }
    const ELDOpponentSettle Settle = LDOpponentRequests::SettleSubmit(Result);
    if (Settle == ELDOpponentSettle::InFlight)
    {
        Build.bHas = true;
        Build.Query.Generation = Binding.GetMatch().Generation;
        Build.Query.Family = ELDGrowthFamily::Build;
        Build.Query.RequestId = RequestId;
        Build.Key = Intent.Key;
        Build.SentAtMs = NowMs;
        return;
    }
    if (Settle != ELDOpponentSettle::Succeeded)
    {
        ++Tally.BuildsRefused;
        Problem = FString::Printf(TEXT("build request refused status=%u reason=%u"), uint8(Result.Status), uint32(Result.Reason));
    }
    Learn(Intent.Key, Settle, Self, NowMs);
}

void ALDOpponentController::Report(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision,
    const FString& Problem)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_Report);
    if (Decision.Mode == ReportedMode && Decision.Reason == ReportedReason && Problem == ReportedProblem) { return; }
    Tally.LeaderHunts += Decision.Reason == ELDOpponentReason::HuntLeader && ReportedReason != ELDOpponentReason::HuntLeader ? 1 : 0;
    Tally.BossAvoids += Decision.Reason == ELDOpponentReason::AvoidBoss && ReportedReason != ELDOpponentReason::AvoidBoss ? 1 : 0;
    Tally.Objectives += Decision.Reason == ELDOpponentReason::ContestObjective && ReportedReason != ELDOpponentReason::ContestObjective ? 1 : 0;
    ReportedMode = Decision.Mode;
    ReportedReason = Decision.Reason;
    ReportedProblem = Problem;
    // Bounded reason codes and own input revisions only; never another contender's private state.
    UE_LOG(LogLDAI, Display, TEXT("LD_AI_DECISION contender=%s gen=%u life=%u view=%u mode=%u reason=%u body=%u build=%u%s%s"),
        *Binding.GetContender().ToString(), Frame.Generation, Frame.Self.Life, Frame.ViewRevision, uint32(Decision.Mode),
        uint32(Decision.Reason), uint32(Decision.Body.Kind), uint32(Decision.Build.Kind),
        Problem.IsEmpty() ? TEXT("") : TEXT(" problem="), *Problem);
}
