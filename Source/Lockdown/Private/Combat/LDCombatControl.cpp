#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Engine/World.h"

// Taunt (CONTENT_AND_BALANCE 15.5) on Combat's body records; the rules live in LDControlRules.
namespace LDCombatControlDetail
{
    double Cm(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    // Observation of Target from SourceFoot under the same sight rule as the observation owner.
    bool Observes(const ALDGameMode& Mode, const UWorld& World, const FVector& SourceFoot, const ALDCharacter& Target,
        bool& bFault)
    {
        bFault=false;
        const auto* Registry=World.GetSubsystem<ULDMapRegistry>();
        if (!Mode.Vision || !Registry) { bFault=true; return false; }
        const ELDSightResult Sight=Mode.Vision->TraceObservation(SourceFoot,Target,Registry->Revision());
        if (Sight==ELDSightResult::InvalidPoint || Sight==ELDSightResult::StaleWorld) { bFault=true; return false; }
        return Sight==ELDSightResult::Visible;
    }
}

bool ALDCombatDirector::ReadTaunter(const FLDCombatBodyRef& Victim, FLDCombatBodyRef& OutTaunter) const
{
    OutTaunter={};
    const auto* Mode=Core();
    const auto* Body=FindBody(Victim);
    if (!Mode || !Body || Body->bPendingDeath || !LDControl::IsTaunted(Body->Taunt,Mode->GetAuthorityNowMs())) { return false; }
    OutTaunter=Body->Taunt->SourceBody;
    return true;
}

bool ALDCombatDirector::EffectiveMoveSpeed(const FLDBodyCombatState& Body, double& OutCmPerSec) const
{
    OutCmPerSec=LDCombatControlDetail::Cm(Body.AttributeProjection.Final.MoveSpeedCmPerSec);
    return FMath::IsFinite(OutCmPerSec) && OutCmPerSec>0;
}

bool ALDCombatDirector::RefreshTaunts(FString& Error)
{
    auto* Mode=Core();
    if (!Mode) { Error=TEXT("Taunts require the current core."); return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        const ALDCharacter* Victim=Pair.Key.Get();
        if (!Body.Taunt.IsSet()) { continue; }
        ALDCharacter* Taunter=nullptr;
        const FLDBodyCombatState* Source=FindBody(Body.Taunt->SourceBody,&Taunter);
        const bool bAlive=Victim && !Body.bPendingDeath && Source && Taunter && !Source->bPendingDeath
            && Mode->IsMemberPresent(Body.Taunt->SourceEntity);
        bool bObserved=false, bFault=false;
        if (bAlive) { bObserved=LDCombatControlDetail::Observes(*Mode,*GetWorld(),FootOf(*Victim),*Taunter,bFault); }
        if (bFault) { Error=TEXT("Taunt observation failed on a registered body."); return false; }
        if (LDControl::TauntHolds(Body.Taunt.GetValue(),Now,bAlive,bObserved)) { continue; }
        UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_TAUNT_END victim=%s alive=%d observed=%d"),
            *Body.Victim.EntityId.ToString(),int32(bAlive),int32(bObserved));
        Body.Taunt.Reset();
        LDDamageRecap::EndControls(Body.ControlLog,uint8(ELDControlKind::Taunt),Now);
        ++Body.StateRevision;
        MarkViewChanged(Body.Victim.EntityId);
    }
    return true;
}

bool ALDCombatDirector::CommitControl(FLDBodyCombatState& Victim, const FLDControlApplication& App, int64 NowMs, bool& bApplied,
    FString& Error)
{
    bApplied=false;
#if WITH_DEV_AUTOMATION_TESTS
    if (const auto* Mode = Core(); Mode && Mode->IsDevPeaceful(Victim.Victim.EntityId)
        && App.SourceEntity != Victim.Victim.EntityId) { return true; }
#endif
    const bool bIsolated = IsIsolated(App.SourceEntity,Victim);
    if (App.DurationMs<=0 || Victim.bPendingDeath || bIsolated) { return true; }
    const bool bHard=LDCombatControl::IsHardControl(App.Kind);
    // C-10 prototype: inside a contender's guard no new hard control lands, and a knockback from the chain's roll on (or in
    // the guard) still pushes the body but keeps its input.
    const bool bAgency=Proto.bAgency && Victim.Victim.Kind==ELDVictimKind::Contender && App.SourceEntity!=Victim.Victim.EntityId;
    const bool bGuarded=bAgency && NowMs<Victim.Agency.GuardUntilMs;
    if (bGuarded && bHard)
    {
        UE_LOG(LogLDCombat,Display,TEXT("LD_PROTO_AGENCY guarded t=%lld victim=%s kind=%u"),NowMs,*LDLog::Id(Victim.Victim.EntityId),
            uint32(App.Kind));
        return true;
    }
    bool bRoll=false;
    if (bAgency && App.Kind==ELDControlKind::Knockback)
    {
        int64 EndMs=0;
        if (!LDMatchLifecycle::AddDurationMs(NowMs,App.DurationMs,EndMs,Error)) { return false; }
        bRoll=LDCombatControl::AgencyKnockbackRolls(Victim.Agency,NowMs,EndMs,Proto.Agency) || bGuarded;
        if (bRoll)
        {
            UE_LOG(LogLDCombat,Display,TEXT("LD_PROTO_AGENCY roll t=%lld victim=%s chain=%d"),NowMs,*LDLog::Id(Victim.Victim.EntityId),
                Victim.Agency.KnockChain);
        }
    }
    // Hard controls take the diminished duration; the chain advances only when the control actually lands.
    FLDHardControlChain Chain=Victim.HardControl;
    const int64 BaseDurationMs=App.DurationMs;
    int64 DurationMs=bHard ? LDCombatControl::DiminishHardControl(Chain,NowMs,BaseDurationMs) : BaseDurationMs;
    // The rolling hard-control budget (another body's controls): past it the control is cut and the body turns immune.
    FLDHardControlBudget Budget=Victim.ControlBudget;
    // control_guard: a guarded body keeps a share of another body's hard control.
    const bool bGuardedControl=bHard && App.SourceEntity!=Victim.Victim.EntityId && NowMs>=Victim.GuardFromMs && NowMs<Victim.GuardUntilMs
        && Victim.GuardLeft!=0;
    if (bGuardedControl) { DurationMs=FMath::Max<int64>(1,DurationMs*Victim.GuardKeepBp/10000); }
    if (bHard && App.SourceEntity!=Victim.Victim.EntityId)
    {
        DurationMs=LDCombatControl::BudgetHardControl(Budget,NowMs,DurationMs);
        if (Budget.ImmuneUntilMs!=Victim.ControlBudget.ImmuneUntilMs)
        {
            UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_CONTROL_BUDGET t=%lld victim=%s kept_ms=%lld immune_until=%lld"),NowMs,
                *LDLog::Id(Victim.Victim.EntityId),DurationMs,Budget.ImmuneUntilMs);
        }
        if (DurationMs<=0)
        {
            Victim.ControlBudget=Budget;
            // ST-01: a hard control refused by the budget immunity floats "抵抗" over the body (camp members ignore taunts anyway).
            if (App.Kind!=ELDControlKind::Taunt || Victim.Victim.Kind==ELDVictimKind::Contender)
            { CueBody(Victim,LDObservation::EventResisted,NowMs,App.SourceEntity); }
            return true;
        }
    }
    int64 ExpiresAtMs=0;
    if (!LDMatchLifecycle::AddDurationMs(NowMs,DurationMs,ExpiresAtMs,Error)) { return false; }
    FLDCombatRoot Instance;
    Instance.EffectId=App.EffectId;
    Instance.SourceEntity=App.SourceEntity;
    Instance.ExpiresAtMs=ExpiresAtMs;
    switch (App.Kind)
    {
    case ELDControlKind::Root:
        bApplied=LDTactical::ApplyRoot(Victim.Roots,Instance,NowMs);
        break;
    case ELDControlKind::Disarm:
        bApplied=LDCombatControl::Apply(Victim.Disarms,Instance,NowMs);
        // A disarmed body cannot finish a basic windup.
        if (bApplied && Victim.Action.IsSet() && Victim.Action->Kind==ELDCombatActionKind::Basic)
        { AbandonAction(Victim,ELDCombatReject::ControlBlocked); }
        break;
    case ELDControlKind::Stun:
        bApplied=LDCombatControl::Apply(Victim.Stuns,Instance,NowMs);
        // A stun interrupts any unreleased windup; queued and later requests are refused while it lasts.
        if (bApplied) { AbandonAction(Victim,ELDCombatReject::ControlBlocked); }
        break;
    case ELDControlKind::Silence:
        // #147 D10: a silence forbids Q/W only; a learned skill still winding up ends unpaid, a basic or the dash goes on.
        bApplied=LDCombatControl::Apply(Victim.Silences,Instance,NowMs);
        if (bApplied && Victim.Action.IsSet() && (Victim.Action->Kind==ELDCombatActionKind::Ability || Victim.Action->bMonsterSpecial)
            && Victim.Action->Source.Kind!=ELDCombatSourceKind::Innate)
        { AbandonAction(Victim,ELDCombatReject::ControlBlocked); }
        break;
    case ELDControlKind::Taunt:
    {
        // Only contenders are taunted (camp members are never taunted); the newest taunt replaces the current one.
        if (Victim.Victim.Kind!=ELDVictimKind::Contender) { return true; }
        FLDCombatTaunt Taunt;
        Taunt.EffectId=App.EffectId;
        Taunt.SourceEntity=App.SourceEntity;
        Taunt.SourceBody=App.SourceBody;
        Taunt.ExpiresAtMs=ExpiresAtMs;
        bApplied=LDControl::ApplyTaunt(Victim.Taunt,Taunt,NowMs);
        // Unreleased work the taunt now forbids ends without cost; a basic swing at the taunter continues.
        if (bApplied && Victim.Action.IsSet() && !LDControl::TauntAllows(Victim.Taunt,NowMs,
            Victim.Action->Kind==ELDCombatActionKind::Basic,Victim.Action->TargetBody))
        { AbandonAction(Victim,ELDCombatReject::ControlBlocked); }
        break;
    }
    case ELDControlKind::Slow:
    {
        // Phase 2F 加速带: a ward the pad gave turns another body's slow away while the boost lasts.
        if (App.SourceEntity!=Victim.Victim.EntityId && Victim.BoostSlowWards>0 && NowMs<Victim.BoostWardUntilMs)
        {
            --Victim.BoostSlowWards;
            ++Victim.StateRevision;
            CueBody(Victim,LDObservation::EventResisted,NowMs,App.SourceEntity);
            UE_LOG(LogLDCombat,Display,TEXT("LD_FINAL_BOOST_SLOW_WARD t=%lld victim=%s source=%s left=%d"),NowMs,
                *LDLog::Id(Victim.Victim.EntityId),*LDLog::Id(App.SourceEntity),Victim.BoostSlowWards);
            return true;
        }
        FLDCombatSlow Slow;
        Slow.EffectId=App.EffectId;
        Slow.SourceEntity=App.SourceEntity;
        Slow.RatioBp=App.RatioBp;
        Slow.ExpiresAtMs=ExpiresAtMs;
        bApplied=LDTactical::ApplySlow(Victim.Slows,Slow,NowMs);
        break;
    }
    case ELDControlKind::Knockback:
        // #112 C2: the forced-displacement window (no diminishing returns). Every voluntary action is blocked while it
        // lasts, the unreleased action ends, and Navigation drops the current order when KnockbackSerial changes; the
        // caller (ApplyKnockback) starts the displacement itself after this commit.
        // C-10 roll: the caller still pushes the body, but no window blocks its actions, its windup and order go on.
        if (bRoll) { bApplied=true; break; }
        bApplied=LDCombatControl::Apply(Victim.Knockbacks,Instance,NowMs);
        if (bApplied)
        {
            AbandonAction(Victim,ELDCombatReject::ControlBlocked);
            ++Victim.KnockbackSerial;
        }
        break;
    default:
        Error=FString::Printf(TEXT("Control kind %u has no committed handler."),uint32(App.Kind));
        return false;
    }
    if (!bApplied) { return true; }
    // blink_back: a push of a blink release keeps the pushed body as its anchor for the whole window from this hit.
    if (App.Kind==ELDControlKind::Knockback) { NoteBlinkAnchor(App.SourceEntity,App.EffectId,NowMs,&Victim); }
    // TURF.DeliverKillAdvanceSec: who last pushed or pulled a contender, for a reading carrier who moves a rival out of his gate.
    if (App.Kind==ELDControlKind::Knockback && Victim.Victim.Kind==ELDVictimKind::Contender)
    {
        if (ALDGameMode* ShoveMode=Core())
        { ShoveMode->NoteTurfShove(Victim.Victim.EntityId,App.CreditOwner.IsValid() ? App.CreditOwner : App.SourceEntity,ExpiresAtMs); }
    }
    // ST-03: the owner's death recap shows each hard control and knockback that took its agency (a rolled push did not).
    if (!bRoll) { RecapControlCommitted(Victim,App,DurationMs,NowMs); }
    if (const int64 WeightBp=bAgency && !bRoll ? LDCombatControl::AgencyWeightBp(App.Kind,Proto.Agency) : 0; WeightBp>0)
    { Victim.Agency.Losses.Add({NowMs,ExpiresAtMs,WeightBp}); }
    if (bHard) { Victim.HardControl=Chain; Victim.ControlBudget=Budget; }
    // ST-01: a hard control shortened by diminishing returns, the budget or a guard floats "抵抗" over the body.
    if (bHard && DurationMs<BaseDurationMs && App.SourceEntity!=Victim.Victim.EntityId) { CueBody(Victim,LDObservation::EventResisted,NowMs,App.SourceEntity); }
    if (bGuardedControl && Victim.GuardLeft>0 && --Victim.GuardLeft==0) { Victim.GuardUntilMs=NowMs; }
    // #198 build safe window: a hard control or a knockback received is a combat action of its victim; a slow is not.
    if (bHard || App.Kind==ELDControlKind::Knockback) { MarkBuildUnsafe(Victim.Victim.EntityId,NowMs); }
    ++Victim.StateRevision;
    MarkViewChanged(Victim.Victim.EntityId);
    // Root, stun, taunt, knockback and (#147 D10) silence reset the victim's spray progress at the moment they land;
    // disarm and slow do not.
    if ((App.Kind==ELDControlKind::Root || App.Kind==ELDControlKind::Stun || App.Kind==ELDControlKind::Taunt
        || (App.Kind==ELDControlKind::Knockback && !bRoll) || App.Kind==ELDControlKind::Silence) && !InterruptSpray(Victim,App.Kind,Error))
    { return false; }
    // Every committed control or slow is its owner's assist contribution on this life.
    RecordAssistContribution(Victim,App.CreditOwner,NowMs);
    // #198 F C05/C07 read every hard control that actually landed.
    return !bHard || OnHardControl(Victim,App,NowMs,Error);
}

// C-10 prototype "急眼了": a contender whose weighted lost agency inside the window reaches the threshold (outside its guard
// and cooldown) gets the guard; V-Cut also ends the controls others hold on it (a push in flight keeps moving).
void ALDCombatDirector::AdvanceAgency(int64 NowMs)
{
    const FLDAgencyParams& Params=Proto.Agency;
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        if (Body.Victim.Kind!=ELDVictimKind::Contender || Body.bPendingDeath) { continue; }
        LDCombatControl::PruneAgency(Body.Agency,NowMs,Params.WindowMs);
        if (Body.Agency.Losses.IsEmpty() || !LDCombatControl::AgencyTriggers(Body.Agency,NowMs,Params)) { continue; }
        const int64 LossBpMs=LDCombatControl::AgencyLossBpMs(Body.Agency.Losses,NowMs,Params.WindowMs);
        Body.Agency.LastTriggerMs=NowMs;
        Body.Agency.GuardUntilMs=NowMs+Params.GuardMs;
        if (Params.bCut)
        {
            const FGuid Self=Body.Victim.EntityId;
            const auto Others=[Self](const FLDCombatRoot& Row) { return Row.SourceEntity!=Self; };
            Body.Stuns.RemoveAll(Others);
            Body.Roots.RemoveAll(Others);
            Body.Disarms.RemoveAll(Others);
            Body.Silences.RemoveAll(Others);
            Body.Knockbacks.RemoveAll(Others);
            if (Body.Taunt.IsSet() && Body.Taunt->SourceEntity!=Self) { Body.Taunt.Reset(); }
            for (FLDAgencyLoss& Loss : Body.Agency.Losses) { Loss.EndMs=FMath::Min(Loss.EndMs,NowMs); }
        }
        ++Body.StateRevision;
        MarkViewChanged(Body.Victim.EntityId);
        UE_LOG(LogLDCombat,Display,TEXT("LD_PROTO_AGENCY trigger t=%lld victim=%s meter=%.2f cut=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),
            double(LossBpMs)/10000000.,Params.bCut ? 1 : 0);
    }
}

bool ALDCombatDirector::IsImpaired(const FLDBodyCombatState& Body, int64 NowMs) const
{
    return LDTactical::HasActiveRoot(Body.Roots,NowMs) || LDTactical::HasActiveRoot(Body.Stuns,NowMs)
        || LDTactical::HasActiveRoot(Body.Disarms,NowMs) || LDControl::IsTaunted(Body.Taunt,NowMs)
        || LDTactical::HasActiveRoot(Body.Knockbacks,NowMs) || LDTactical::HasActiveRoot(Body.Silences,NowMs)
        || LDTactical::StrongestSlowBp(Body.Slows,NowMs)>0;
}

bool ALDCombatDirector::IsCastBlocked(const FLDBodyCombatState& Body, ELDCombatSourceKind Kind, bool bFollowUp) const
{
    if (const ALDGameMode* Mode=bFollowUp ? Core() : nullptr)
    {
        const int64 Now=Mode->GetAuthorityNowMs();
        return IsControlledAt(Body,ELDCombatControlAction::Cast,Now)
            || (Kind!=ELDCombatSourceKind::Innate && IsControlledAt(Body,ELDCombatControlAction::Skill,Now));
    }
    return IsActionBlocked(Body,ELDCombatControlAction::Cast)
        || (Kind!=ELDCombatSourceKind::Innate && IsActionBlocked(Body,ELDCombatControlAction::Skill));
}

bool ALDCombatDirector::InterruptSpray(const FLDBodyCombatState& Target, ELDControlKind Kind, FString& Error)
{
    auto* Mode=Core();
    if (!Mode) { Error=TEXT("A spray interruption requires the current core."); return false; }
    // P6: a hard control on a field contender breaks its mini flag spray and its locker channel; 盾在人在 keeps the spray
    // (and below, the turf spray and the delivery channel) while the holder's shield holds.
    const bool bHeld=Target.Victim.Kind==ELDVictimKind::Contender && HoldsChannelAgainstControl(Target.Victim.EntityId);
    if (Target.Victim.Kind==ELDVictimKind::Contender && !Target.IsolationGroup.IsValid()) { Mode->NotePacingControl(Target.Victim.EntityId,bHeld); }
    if (bHeld)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_MILESTONE_HOLD contender=%s shield=%s"),*LDLog::Id(Target.Victim.EntityId),
            *LDLog::P2(Target.Resources.ShieldP2));
        return true;
    }
    // Phase 4R: the practice field's sandbox carrier takes the final's D0 stun break too (a stun only, never a pin).
    if (Kind==ELDControlKind::Stun && Target.Victim.Kind==ELDVictimKind::Contender) { Mode->NoteSandboxStun(Target.Victim.EntityId); }
    // Rule fixtures without a spray zone, camp bodies and rest-space bodies (#198: a rest life or a training dummy)
    // carry no spray progress.
    if (Target.Victim.Kind!=ELDVictimKind::Contender || Target.IsolationGroup.IsValid()
        || !Mode->CaptureReducer.IsActive() || !Mode->CaptureCircle.IsValid()) { return true; }
    if (!Mode->ActiveWritePermit)
    {
        Error=TEXT("A spray interruption must be committed inside a gameplay permit.");
        return false;
    }
    const ELDCommitReject Reject=Mode->PublishCaptureInterrupt(*Mode->ActiveWritePermit,{Target.Victim,Target.Identity},Kind);
    if (Reject!=ELDCommitReject::None)
    {
        Error=FString::Printf(TEXT("The spray zone refused the interruption of %s (reject %u)."),*Target.Victim.EntityId.ToString(),uint32(Reject));
        return false;
    }
    return true;
}
