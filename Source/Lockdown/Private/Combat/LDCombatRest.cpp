#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Combat/LDAttributeProjection.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"

// Rest phases: the Combat side of the phase-boundary resource policy and of the combat-free rest on the city map. Field
// bodies have no isolation group; rest lives share one group and never affect one another or the frozen world. A frozen
// world body (camp member, Boss) is suspended: it keeps its HP, regenerates nothing, and can neither be affected nor act,
// but stays in sight.

bool ALDCombatDirector::IsRestContender(const FLDBodyCombatState& Body)
{
    return Body.Victim.Kind==ELDVictimKind::Contender && Body.IsolationGroup==ALDGameMode::RestIsolationGroup();
}

bool ALDCombatDirector::IsIsolated(const FGuid& SourceEntity, const FLDBodyCombatState& Target) const
{
#if WITH_DEV_AUTOMATION_TESTS
    if (const auto* Mode = Core(); Mode && Mode->IsDevPeaceful(Target.Victim.EntityId)
        && SourceEntity != Target.Victim.EntityId) { return true; }
#endif
    // P4-C 好友斗牛: outside a duel the practice room's humans never hurt one another.
    if (const auto* Practice = Cast<ALDVFXTestGameMode>(Core()); Practice && Practice->IsolatesPracticeHit(SourceEntity, Target.Victim.EntityId))
    { return true; }
    if (IsOutOfGroup(SourceEntity,Target)) { return true; }
    // Phase 2B 弹簧假人: a rest sandbag is its owner's alone.
    if (Target.RestDummyOwner.IsValid()) { return SourceEntity!=Target.RestDummyOwner; }
    // #406 rest training: the camps of a rest are training targets and fight back, but PvP stays off: a rest life is
    // reached only by a camp member's effect (never another rest life's, nor its own released effect).
    if (Target.IsolationGroup != ALDGameMode::RestIsolationGroup() || Target.Victim.Kind != ELDVictimKind::Contender) { return false; }
    const FLDCombatEntityRecord* Source=FindRecord(SourceEntity);
    return !Source || Source->Kind != ELDVictimKind::CampMember;
}

bool ALDCombatDirector::ActingGroup(const FGuid& Entity, FGuid& OutGroup) const
{
    OutGroup.Invalidate();
    if (const FLDBodyCombatState* Source=FindEntityBody(Entity))
    {
        if (Source->bSuspended) { return false; }
        OutGroup=Source->IsolationGroup;
        return true;
    }
    if (const FLDCombatEntityRecord* Record=FindRecord(Entity); Record && Record->Kind==ELDVictimKind::Contender)
    {
        // A contender between lives keeps the group of the space it is in: its released effects never cross it.
        const ALDGameMode* Mode=Core();
        if (Mode && Mode->IsInRestSpace(Entity)) { OutGroup=ALDGameMode::RestIsolationGroup(); }
        // 淫人王 plan v2: a brawl contender between lives keeps its ring's group.
        else if (Mode) { Mode->ModeIsolationGroup(Entity,OutGroup); }
    }
    return true;
}

bool ALDCombatDirector::IsOutOfGroup(const FGuid& SourceEntity, const FLDBodyCombatState& Target) const
{
    FGuid SourceGroup;
    return Target.bSuspended || !ActingGroup(SourceEntity, SourceGroup) || SourceGroup!=Target.IsolationGroup;
}

bool ALDCombatDirector::IsHiddenFrom(const FGuid& Observer, const FLDCombatBodyRef& Target) const
{
    const FLDBodyCombatState* Body=FindBody(Target);
    return Body && !Body->bSuspended && (IsOutOfGroup(Observer,*Body)
        || (Observer != Target.Victim.EntityId && IsRuneHidden(Target)));
}

bool ALDCombatDirector::SetRestIsolation(const FLDCombatBodyRef& Ref, bool bRest, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const ALDGameMode* Mode=Core();
    FLDBodyCombatState* Body=FindBody(Ref);
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Body || Body->bPendingDeath || (Ref.Victim.Kind!=ELDVictimKind::Contender && Ref.Victim.Kind!=ELDVictimKind::CampMember))
    {
        Error=TEXT("Rest isolation needs a living contender or camp body and the current RespawnsAndWorld permit.");
        return false;
    }
    const FGuid Group=bRest ? ALDGameMode::RestIsolationGroup() : FGuid();
    if (Body->IsolationGroup!=Group)
    {
        Body->IsolationGroup=Group;
        ++Body->StateRevision;
        MarkViewChanged(Ref.Victim.EntityId);
    }
    Error.Reset();
    return true;
}

bool ALDCombatDirector::SetIsolationGroup(const FLDCombatBodyRef& Ref, const FGuid& Group, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    const ALDGameMode* Mode=Core();
    FLDBodyCombatState* Body=FindBody(Ref);
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Body || Body->bPendingDeath || Ref.Victim.Kind!=ELDVictimKind::Contender || Group==ALDGameMode::RestIsolationGroup())
    {
        Error=TEXT("A ring isolation group needs a living contender body and the current RespawnsAndWorld permit.");
        return false;
    }
    if (Body->IsolationGroup!=Group)
    {
        Body->IsolationGroup=Group;
        ++Body->StateRevision;
        MarkViewChanged(Ref.Victim.EntityId);
    }
    Error.Reset();
    return true;
}

bool ALDCombatDirector::MarkRestDummy(const FLDCombatBodyRef& Ref, const FGuid& Holder, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const ALDGameMode* Mode=Core();
    FLDBodyCombatState* Body=FindBody(Ref);
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Body || Body->bPendingDeath || Ref.Victim.Kind!=ELDVictimKind::CampMember || !Holder.IsValid())
    {
        Error=TEXT("A rest dummy needs a living camp body, its owner and the current RespawnsAndWorld permit.");
        return false;
    }
    Body->IsolationGroup=ALDGameMode::RestIsolationGroup();
    Body->bInfiniteDummyHealth=true;
    Body->RestDummyOwner=Holder;
    ++Body->StateRevision;
    MarkViewChanged(Ref.Victim.EntityId);
    Error.Reset();
    return true;
}

bool ALDCombatDirector::SetBodySuspended(const FLDCombatBodyRef& Ref, bool bSuspended, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    const ALDGameMode* Mode=Core();
    FLDBodyCombatState* Body=FindBody(Ref);
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Body || Body->bPendingDeath || Ref.Victim.Kind!=ELDVictimKind::CampMember)
    {
        Error=TEXT("Only a living world body can be frozen or thawed, under the current RespawnsAndWorld permit.");
        return false;
    }
    if (Body->bSuspended==bSuspended) { Error.Reset(); return true; }
    Body->bSuspended=bSuspended;
    // Nothing accrues while frozen: the thaw restarts the regeneration and out-of-combat clocks at the boundary.
    Body->RegenThroughMs=Mode->GetAuthorityNowMs();
    if (!bSuspended)
    {
        Body->LastCombatAtMs=Mode->GetAuthorityNowMs();
        Body->MonsterNextAttackAtMs=FMath::Min(Body->MonsterNextAttackAtMs,Mode->GetAuthorityNowMs());
    }
    ++Body->StateRevision;
    MarkViewChanged(Ref.Victim.EntityId);
    Error.Reset();
    return true;
}

int32 ALDCombatDirector::CancelAllForPhase(const FLDGameplayWritePermit& Permit)
{
    ALDGameMode* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None) { return INDEX_NONE; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    // Future effects end as CancelledByPhase: no hit, break, heal, repayment or death is produced for them.
    const int32 Cancelled=Projectiles.Num()+PendingHits.Num()+Zones.Num()+GroundEffects.Num()+GroundStates.Num();
    Projectiles.Reset();
    PendingHits.Reset();
    Zones.Reset();
    GroundEffects.Reset();
    // Ground states end with the phase whatever their owner's fate (环卫罢工 keeps them to the segment's end, not past it).
    GroundStates.Reset();
    MonsterStrikes.Reset();
    ContactMotion.Reset();
    PendingContacts.Reset();
    ShardBursts.Reset();
    CreationCues.Reset();
    RemoveBags([](const FLDCombatBag&) { return true; });
    // Tapes end with the phase like every other creation.
    Tapes.Reset();
    LinkFeet.Reset();
    for (auto& Pair : Bodies)
    {
        if (Pair.Value.bPendingDeath) { continue; }
        FString Error;
        if (!ClearBodyForPhase(Pair.Value,Pair.Key.Get(),NowMs,Error))
        {
            UE_LOG(LogLDCombat,Error,TEXT("LD_PHASE_CLEANUP_REFRESH_FAILED entity=%s %s"),*LDLog::Id(Pair.Value.Victim.EntityId),*Error);
            return INDEX_NONE;
        }
    }
    ClosePending(ELDCombatReject::Cancelled);
    UE_LOG(LogLDCombat,Display,TEXT("LD_PHASE_EFFECTS_CANCELLED count=%d at_ms=%lld reason=CancelledByPhase"),Cancelled,NowMs);
    return Cancelled;
}

bool ALDCombatDirector::ReadyAllForPhase(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const ALDGameMode* Mode=Core();
    FLDCombatEntityRecord* Record=FindRecord(Contender);
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Record || Record->Kind!=ELDVictimKind::Contender)
    {
        Error=TEXT("The phase refill needs a contender's Combat record and the current RespawnsAndWorld permit.");
        return false;
    }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    for (FLDCombatTrack& Track : Record->Tracks)
    {
        // Only the end moves: identity and binding stay, so a forgotten active's track is kept (and now ready).
        Track.ReadyAtMs=FMath::Min(Track.ReadyAtMs,NowMs);
    }
    Record->NextAttackAtMs=FMath::Min(Record->NextAttackAtMs,NowMs);
    MarkViewChanged(Contender);
    Error.Reset();
    return true;
}

void ALDCombatDirector::RetireBodyForPhase(const FLDCombatBodyRef& Body)
{
    // Its own unsettled effects end with the life; already committed damage and receipts stay.
    CancelEntityEffects(Body.Victim.EntityId);
    RemoveRegisteredBody(Body);
}

bool ALDCombatDirector::EndEntityEffects(const FGuid& Entity, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const ALDGameMode* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None)
    {
        Error=TEXT("Ending an entity's effects needs the current RespawnsAndWorld permit.");
        return false;
    }
    CancelEntityEffects(Entity);
    Tethers.RemoveAll([&Entity](const FLDCombatTether& Tie)
        { return Tie.Caster.Victim.EntityId==Entity || Tie.Target.Victim.EntityId==Entity; });
    AutoRecasts.RemoveAll([&Entity](const FLDCombatAutoRecast& Row) { return Row.Body.Victim.EntityId==Entity; });
    DuelCasts.RemoveAll([&Entity](const FDuelCastWatch& Watch) { return Watch.Caster.Victim.EntityId==Entity; });
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=FindEntityBody(Entity,&Actor);
    Error.Reset();
    return !Body || Body->bPendingDeath || ClearBodyForPhase(*Body,Actor,Mode->GetAuthorityNowMs(),Error);
}

bool ALDCombatDirector::ClearBodyForPhase(FLDBodyCombatState& Body, ALDCharacter* Actor, int64 NowMs, FString& Error)
{
    // An unreleased action of a body that stays (a world body, a training pair) ends unreleased.
    AbandonAction(Body,ELDCombatReject::Cancelled);
    Body.Roots.Reset();
    Body.Slows.Reset();
    Body.TimedBonuses.Reset();
    // Spec §11.2 layoff affix: the camp life keeps its fallen-mate stacks across the phase.
    ApplyLayoffBonus(Body);
    Body.Disarms.Reset();
    Body.Stuns.Reset();
    Body.Tabs.Reset();
    Body.BlinkBacks.Reset();
    Body.Silences.Reset();
    Body.Knockbacks.Reset();
    Body.AttackSlows.Reset();
    Body.Empowers.Reset();
    Body.VoluntaryDash.Reset();
    // The card state of the old phase: watches, marks, budgets, focus, idle and an open dash segment (Y03's stand stays
    // used for the life).
    Body.PendingImpact.Reset();
    Body.RunUp.Reset();
    Body.SetupMarks.Reset();
    Body.EffectBudgets.Reset();
    Body.FocusTarget=FLDCombatBodyRef();
    Body.FocusHits=0;
    Body.FocusUntilMs=0;
    Body.ChaseTarget=FLDCombatBodyRef();
    Body.ChaseStacks=0;
    Body.ChaseUntilMs=0;
    Body.ChaseMarkTarget=FLDCombatBodyRef();
    Body.ChaseMarkUntilMs=0;
    Body.HandoffElements=0;
    Body.HandoffBurnStacks=0;
    Body.HandoffUntilMs=0;
    Body.JuggleHolder.Invalidate();
    Body.JuggleUntilMs=0;
    Body.LastStandUntilMs=0;
    Body.StaggerBleeds.Reset();
    Body.bEmpowerPunchPending=false;
    Body.SpellbladeCharges=0;
    Body.SpellbladeUntilMs=0;
    Body.bEagleStanceActive=false;
    Body.EagleLingerUntilMs=0;
    Body.ScholarBasicUntilMs=0;
    Body.ScholarSkillUntilMs=0;
    Body.IdleSinceMs=NowMs;
    // K06: a repeat queued in the old phase never fires into the new one.
    const FGuid Entity=Body.Victim.EntityId;
    AutoRecasts.RemoveAll([&Entity](const FLDCombatAutoRecast& Row) { return Row.Body.Victim.EntityId==Entity; });
    Body.AssistContributions.Reset();
    Body.DamageLog.Reset();
    Body.ControlLog.Reset();
    Body.Taunt.Reset();
    Body.SharedBreach={};
    Body.Burn={};
    // A new phase is a new fight: the hard-control diminishing returns start over (approved §9).
    Body.HardControl={};
    Body.Agency={};
    Body.DashContact.Reset();
    Body.DashUntilMs=0;
    // A new phase starts a new combo; a dodge window ends with the old one.
    Body.ComboStep=0;
    ClearBranchState(Body);
    // Card rests are cooldowns too: every one is ready in the new phase.
    Body.DamagedShieldReadyAtMs=0;
    if (Body.Shield.IsSet() || Body.Resources.ShieldP2!=0)
    {
        Body.Shield.Reset();
        Body.Resources.ShieldP2=0;
        Body.LastShieldGrantP2=0;
        ++Body.Resources.Revision;
    }
    // Milestone state of the old phase: reclaimable HP, dash mileage and pickpocket stacks (the shields went above).
    ClearMilestoneState(Body);
    Body.WaveAfterExemptChainId.Invalidate();
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    return RefreshTemporary(Body,Actor,NowMs,Error);
}
