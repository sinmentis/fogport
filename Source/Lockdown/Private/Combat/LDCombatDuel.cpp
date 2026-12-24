#include "Combat/LDCombatDuel.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Vision/LDViewTypes.h"

namespace LDCombatDuelDetail
{
    double Cm(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    FLDDemoRational Scale(const FLDDemoRational& Value, int64 Bp)
    {
        int64 N=Value.Numerator*Bp, D=Value.Denominator*10000;
        int64 A=FMath::Abs(N), B=FMath::Abs(D);
        while (B!=0) { const int64 T=A%B; A=B; B=T; }
        return A>1 ? FLDDemoRational{N/A,D/A} : FLDDemoRational{N,D};
    }
}

namespace LDCombatDuelDetail
{
    // What a parry catches: another body's own blow (a punch, a release's hit, a dash's contact), never a tick, a rider or a
    // settle of something already on the body.
    bool Catches(const FLDCombatHit& Hit)
    {
        return !Hit.bPeriodic && !Hit.bBurnTick && !Hit.bDotTick && !Hit.bStatusSettle && !Hit.bRider && !Hit.bReflect;
    }

    int32 SlotOf(ELDCombatEntry Entry)
    {
        return Entry==ELDCombatEntry::Q ? 0 : Entry==ELDCombatEntry::W ? 1 : Entry==ELDCombatEntry::E ? 2 : INDEX_NONE;
    }

    const TCHAR* ModeName(uint8 Mode)
    {
        switch (ELDDemoTargetMode(Mode))
        {
        case ELDDemoTargetMode::DirectionProjectile: return TEXT("directional");
        case ELDDemoTargetMode::GroundPoint: return TEXT("ground");
        case ELDDemoTargetMode::Unit: return TEXT("targeted");
        case ELDDemoTargetMode::Self: return TEXT("self");
        default: return TEXT("other");
        }
    }
}

int64 LDCombatDuel::PushMs(double Cm)
{
    return FMath::Max<int64>(1,FMath::RoundToInt64(FMath::Max(Cm,0.)*1000./1500.));
}

void LDCombatDuel::ShapeRelease(const FLDBrawlCombat& Combat, FLDCombatActiveTerms& Terms)
{
    using namespace LDCombatDuelDetail;
    if (Combat.bProjectile && Terms.Target.Mode==ELDDemoTargetMode::DirectionProjectile && Combat.ProjectileSpeedCmPerSec>0.)
    {
        const double Blank=Terms.BlankFlightCmPerSec>0. ? Terms.BlankFlightCmPerSec : Cm(Terms.Target.ProjectileSpeedCmPerSec);
        if (Blank>0. && Terms.Target.ProjectileSpeedCmPerSec.Numerator>0)
        {
            const int64 Bp=FMath::Max<int64>(1,FMath::RoundToInt64(Combat.ProjectileSpeedCmPerSec/Blank*10000.));
            Terms.Target.ProjectileSpeedCmPerSec=Scale(Terms.Target.ProjectileSpeedCmPerSec,Bp);
            Terms.BlankFlightCmPerSec=Terms.BlankFlightCmPerSec>0. ? Combat.ProjectileSpeedCmPerSec : 0.;
        }
    }
    if (Combat.bGroundDelay)
    {
        for (FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            if (Effect.GetOp()==ELDDemoEffectOp::GroundImpact) { Effect.DelayMs=FMath::Max(Effect.DelayMs,Combat.GroundDelayMs); }
        }
    }
    if (Combat.bLock && Terms.Target.Mode==ELDDemoTargetMode::Unit)
    {
        Terms.WindupMs=FMath::Max(Terms.WindupMs,Combat.LockWindupMs);
        Terms.PackageScaleBp=Terms.PackageScaleBp/10000*Combat.LockDamageBp+Terms.PackageScaleBp%10000*Combat.LockDamageBp/10000;
    }
}

double LDCombatDuel::PushCm(const FLDBrawlCombat& Combat, double Cm, double BaseCm, int64 HpP2, int64 MaxHpP2)
{
    if (!Combat.bPush || !(Cm>0.)) { return Cm; }
    double Out=Cm;
    if (BaseCm>0.) { Out=FMath::Min(Out,BaseCm*double(Combat.PushCardCapBp)/10000.); }
    const double Missing=MaxHpP2>0 ? FMath::Clamp(1.-double(FMath::Max<int64>(HpP2,0))/double(MaxHpP2),0.,1.) : 0.;
    return Out*(double(Combat.PushFloorBp)+double(Combat.PushPerLostBp)*Missing)/10000.;
}

int64 LDCombatDuel::WhiffMs(const FLDBrawlCombat& Combat, int32 Slot)
{
    if (!Combat.bWhiff || Slot<0 || Slot>FLDDemoSlotParameters::AceSlot) { return 0; }
    return Slot==FLDDemoSlotParameters::AceSlot ? Combat.WhiffEMs : Combat.WhiffQWMs;
}

int64 LDCombatDuel::RecoverMs(const FLDBrawlCombat& Combat, int32 Slot, int64 PassMs, bool bLaid)
{
    const int64 Whiff=WhiffMs(Combat,Slot);
    if (Whiff<=0 || Slot!=FLDDemoSlotParameters::AceSlot) { return Whiff; }
    return bLaid ? FMath::Min(Whiff,Combat.WhiffQWMs) : FMath::Max<int64>(PassMs,0)+Whiff;
}

int64 LDCombatDuel::PassMs(double GapCm, double RangeCm, double SpeedCm)
{
    if (!(SpeedCm>0.) || !(RangeCm>0.)) { return 0; }
    const double Cm=GapCm>=0. ? FMath::Min(GapCm+FlightMarginCm,RangeCm) : RangeCm;
    return FMath::RoundToInt64(Cm/SpeedCm*1000.);
}

bool LDCombatDuel::Lays(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Values)
{
    if (Mode==ELDDemoTargetMode::DirectionProjectile || Mode==ELDDemoTargetMode::Unit) { return false; }
    bool bLays=false;
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::GroundImpact: case ELDDemoEffectOp::SelfArea: case ELDDemoEffectOp::Dash: case ELDDemoEffectOp::Leap:
            return false;
        case ELDDemoEffectOp::Zone: case ELDDemoEffectOp::ContactTrap: case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::Tape:
            bLays=true;
            break;
        default: break;
        }
    }
    return bLays;
}

// ---------------------------------------------------------------- the director's duel rules

bool ALDCombatDirector::StartDuelParry(const FLDCombatCaller& Caller, FString& Reason)
{
    const FLDBrawlCombat& Duel=DuelRules();
    const ALDGameMode* Mode=Core();
    if (!Duel.bParry) { Reason=TEXT("这个模式没有架招"); return false; }
    if (!Mode || Caller.Kind!=ELDVictimKind::Contender || !Caller.Match.IsValid() || Caller.Match!=Mode->GetMatchContext())
    { Reason=TEXT("对局已变化"); return false; }
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=FindEntityBody(Caller.EntityId,&Actor);
    if (!Body || !Actor || Body->bPendingDeath || Body->Victim.Kind!=ELDVictimKind::Contender) { Reason=TEXT("现在不能架招"); return false; }
    if (!Mode->ModeActionsOpen(Caller.EntityId)) { Reason=TEXT("还没开始"); return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    if (Now<Body->DuelParryReadyAtMs) { Reason=TEXT("架招还没好"); return false; }
    if (IsActionBlocked(*Body,ELDCombatControlAction::Skill)) { Reason=TEXT("被控制时不能架招"); return false; }
    // The stance takes the whole body: an own windup ends (a skill's as any cancel does, DUEL.Feint) and nothing starts until
    // the window closes (the action lock below; a caught blow opens it at once for the answer).
    if (Body->Action.IsSet())
    {
        const FLDCombatAction Cut=Body->Action.GetValue();
        AbandonAction(*Body,ELDCombatReject::Cancelled);
        if (FLDCombatEntityRecord* Record=FindRecord(Caller.EntityId)) { PayDuelFeint(*Record,*Body,Cut,Now,TEXT("parry")); }
    }
    Body->DuelActLockUntilMs=FMath::Max(Body->DuelActLockUntilMs,Now+Duel.ParryWindowMs);
    Body->DuelParryStartedAtMs=Now;
    Body->DuelParryUntilMs=Now+Duel.ParryWindowMs;
    Body->DuelParryReadyAtMs=Now+Duel.ParryCooldownMs;
    Body->bDuelParryOpen=true;
    ++Body->StateRevision;
    MarkViewChanged(Body->Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_PARRY t=%lld body=%s outcome=open until=%lld ready=%lld"),Now,*LDLog::Id(Caller.EntityId),
        Body->DuelParryUntilMs,Body->DuelParryReadyAtMs);
    return true;
}

bool ALDCombatDirector::FeintDuel(const FLDCombatCaller& Caller, FString& Reason)
{
    const ALDGameMode* Mode=Core();
    FLDBodyCombatState* Body=FindEntityBody(Caller.EntityId);
    FLDCombatEntityRecord* Record=FindRecord(Caller.EntityId);
    if (!DuelRules().bFeint || !Mode || !Body || !Record || Caller.Match!=Mode->GetMatchContext() || !Body->Action.IsSet()
        || Body->Action->Kind!=ELDCombatActionKind::Ability || Body->Action->ReleaseAtMs<=Mode->GetAuthorityNowMs())
    { Reason=TEXT("no_windup"); return false; }
    const FLDCombatAction Cut=Body->Action.GetValue();
    AbandonAction(*Body,ELDCombatReject::Cancelled);
    PayDuelFeint(*Record,*Body,Cut,Mode->GetAuthorityNowMs(),TEXT("feint"));
    return true;
}

void ALDCombatDirector::ReadDuelWindup(const FGuid& Entity, int64& OutFromMs, int64& OutUntilMs) const
{
    OutFromMs=OutUntilMs=0;
    const FLDBodyCombatState* Body=DuelRules().AnyOn() ? FindEntityBody(Entity) : nullptr;
    if (!Body || !Body->Action.IsSet() || Body->Action->Kind!=ELDCombatActionKind::Ability
        || LDCombatDuelDetail::SlotOf(Body->Action->Entry)==INDEX_NONE) { return; }
    OutFromMs=Body->Action->StartedAtMs;
    OutUntilMs=Body->Action->ReleaseAtMs;
}

int64 ALDCombatDirector::DuelParryReadyAt(const FGuid& Entity) const
{
    if (!DuelRules().bParry) { return 0; }
    const FLDBodyCombatState* Body=FindEntityBody(Entity);
    return Body ? Body->DuelParryReadyAtMs : 0;
}

bool ALDCombatDirector::IsForcedPushed(const FLDCombatBodyRef& Ref, int64 NowMs) const
{
    const FLDBodyCombatState* Body=FindEntityBody(Ref.Victim.EntityId);
    return Body && (NowMs<=Body->ForcedPushUntilMs
        || Body->Knockbacks.ContainsByPredicate([NowMs](const FLDCombatRoot& Row) { return NowMs<=Row.ExpiresAtMs; }));
}

int64 ALDCombatDirector::DuelActLockUntil(const FGuid& Entity) const
{
    if (!DuelRules().AnyOn()) { return 0; }
    const FLDBodyCombatState* Body=FindEntityBody(Entity);
    return Body ? FMath::Max(Body->DuelActLockUntilMs,Body->DuelRecoverUntilMs) : 0;
}

int64 ALDCombatDirector::DuelOpenUntil(const FLDBodyCombatState& Body, int64 NowMs)
{
    int64 Until=0;
    if (Body.bDuelRecoverHeavy && NowMs<Body.DuelRecoverUntilMs) { Until=Body.DuelRecoverUntilMs; }
    if (!Body.bDuelParryOpen && NowMs<Body.DuelActLockUntilMs) { Until=FMath::Max(Until,Body.DuelActLockUntilMs); }
    return Until;
}

double ALDCombatDirector::DuelGapCm(const FLDBodyCombatState& Body, const ALDCharacter& Actor) const
{
    double Gap=-1.;
    for (const TPair<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState>& Pair : Bodies)
    {
        const ALDCharacter* Rival=Pair.Key.Get();
        if (!Rival || Pair.Value.bPendingDeath || Pair.Value.Victim.Kind!=ELDVictimKind::Contender
            || Pair.Value.Victim.EntityId==Body.Victim.EntityId) { continue; }
        const double Cm=FVector::Dist2D(FootOf(Actor),FootOf(*Rival));
        if (Gap<0. || Cm<Gap) { Gap=Cm; }
    }
    return Gap;
}

double ALDCombatDirector::DuelReachCm(const FGuid& Entity) const
{
    const ALDGameMode* Mode=Core();
    const FLDCombatEntityRecord* Record=FindRecord(Entity);
    const FLDBodyCombatState* Body=FindEntityBody(Entity);
    if (!Mode || !Record || !Body || Body->bPendingDeath) { return 0.; }
    double Reach=LDCombatDuelDetail::Cm(Body->AttributeProjection.Final.AttackRangeCm);
    for (const ELDCombatEntry Entry : {ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E})
    {
        const FLDCombatEntryView View=EntryView(*Record,Body,Entry,Mode->GetAuthorityNowMs());
        if (View.SourceKind==ELDCombatSourceKind::Learned) { Reach=FMath::Max(Reach,double(View.RangeCm)); }
    }
    return Reach;
}

void ALDCombatDirector::SlowDuelRecovery(FLDBodyCombatState& Body, int64 UntilMs, int64 NowMs)
{
    const FLDBrawlCombat& Duel=DuelRules();
    if (Duel.WhiffMoveBp<=0 || Duel.WhiffMoveBp>=10000) { return; }
    EndDuelRecoverySlow(Body);
    FLDCombatSlow Slow;
    Slow.EffectId=FGuid::NewGuid();
    Slow.SourceEntity=Body.Victim.EntityId;
    Slow.RatioBp=10000-Duel.WhiffMoveBp;
    Slow.ExpiresAtMs=UntilMs;
    if (LDTactical::ApplySlow(Body.Slows,Slow,NowMs)) { Body.DuelRecoverSlowId=Slow.EffectId; }
}

void ALDCombatDirector::EndDuelRecoverySlow(FLDBodyCombatState& Body)
{
    if (!Body.DuelRecoverSlowId.IsValid()) { return; }
    const FGuid Id=Body.DuelRecoverSlowId;
    Body.Slows.RemoveAll([&Id](const FLDCombatSlow& Row) { return Row.EffectId==Id; });
    Body.DuelRecoverSlowId.Invalidate();
}

void ALDCombatDirector::StartDuelRecovery(FLDBodyCombatState& Body, const FLDCombatSourceRef& Exit, ELDCombatEntry Entry, int64 PassMs,
    bool bLaid, int64 NowMs)
{
    const int32 Slot=LDCombatDuelDetail::SlotOf(Entry);
    const int64 Ms=LDCombatDuel::RecoverMs(DuelRules(),Slot,PassMs,bLaid);
    if (Ms<=0 || Body.Victim.Kind!=ELDVictimKind::Contender) { return; }
    Body.DuelRecoverUntilMs=NowMs+Ms;
    Body.DuelRecoverExit=Exit;
    Body.bDuelRecoverHeavy=Slot==FLDDemoSlotParameters::AceSlot && !bLaid;
    Body.bDuelPunished=false;
    if (Body.bDuelRecoverHeavy) { SlowDuelRecovery(Body,Body.DuelRecoverUntilMs,NowMs); }
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_RECOVER t=%lld src=%s active=%s slot=%d pass_ms=%lld laid=%d until=%lld"),NowMs,
        *LDLog::Id(Body.Victim.EntityId),*Exit.DefinitionId.ToString(),Slot,PassMs,int32(bLaid),Body.DuelRecoverUntilMs);
}

void ALDCombatDirector::NoteDuelStrike(FLDBodyCombatState& Caster, const FLDCombatHit& Hit, int64 NowMs)
{
    if (!Hit.CastLedger) { return; }
    Hit.CastLedger->bDuelStruck=true;
    if (!DuelRules().bWhiff) { return; }
    // Any strike of the skill counts for the cast being judged: a barrage's later shot, a repeat, a flight on its way back or a
    // zone it left (each may carry a ledger of its own).
    for (FDuelCastWatch& Watch : DuelCasts)
    {
        if (Watch.Caster==FLDCombatBodyRef{Caster.Victim,Caster.Identity} && Watch.Active==Hit.CastLedger->Exit.DefinitionId) { Watch.bStruck=true; }
    }
    if (NowMs>=Caster.DuelRecoverUntilMs || Caster.DuelRecoverExit!=Hit.CastLedger->Exit) { return; }
    Caster.DuelRecoverUntilMs=NowMs;
    Caster.bDuelRecoverHeavy=false;
    EndDuelRecoverySlow(Caster);
    ++Caster.StateRevision;
    MarkViewChanged(Caster.Victim.EntityId);
}

void ALDCombatDirector::PayDuelFeint(FLDCombatEntityRecord& Record, FLDBodyCombatState& Body, const FLDCombatAction& Cut, int64 NowMs,
    const TCHAR* Via)
{
    const FLDBrawlCombat& Duel=DuelRules();
    if (!Duel.bFeint || Record.bUnlimitedSkills || Body.Victim.Kind!=ELDVictimKind::Contender || Cut.Kind!=ELDCombatActionKind::Ability
        || LDCombatDuelDetail::SlotOf(Cut.Entry)==INDEX_NONE || NowMs>=Cut.ReleaseAtMs) { return; }
    if (FLDCombatTrack* Track=TrackFor(Record,Cut.Entry)) { Track->ReadyAtMs=FMath::Max(Track->ReadyAtMs,NowMs+Duel.FeintRecastMs); }
    const int64 PaidP2=FMath::Min(FMath::Max<int64>(Body.Resources.MomentumP2,0),Duel.FeintMomentumP2);
    if (PaidP2>0) { GrantMomentum(Body,-PaidP2,ELDMomentumBook::Spent); }
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_FEINT t=%lld src=%s slot=%d via=%s left_ms=%lld paid=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        LDCombatDuelDetail::SlotOf(Cut.Entry),Via,Cut.ReleaseAtMs-NowMs,*LDLog::P2(PaidP2));
}

bool ALDCombatDirector::TryDuelAnswer(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error)
{
    using namespace LDCombatDuelDetail;
    bVoided=false;
    const FLDBrawlCombat& Duel=DuelRules();
    if (!Duel.AnyOn() || Body.Victim.Kind!=ELDVictimKind::Contender || !Hit.SourceEntity.IsValid()
        || Hit.SourceEntity==Body.Victim.EntityId) { return true; }
    // The innate D's guard: nothing another body sends lands on the dasher for its first DUEL.DashGuardSec.
    if (Duel.bDashGuard && NowMs<Body.DuelGuardUntilMs)
    {
        bVoided=true;
        if (Hit.CastLedger) { Hit.CastLedger->bDuelGuarded=true; }
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_GUARD t=%lld body=%s by=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),*LDLog::Id(Hit.SourceEntity));
        return true;
    }
    if (!Duel.bParry || NowMs>=Body.DuelParryUntilMs || !Body.bDuelParryOpen || !Catches(Hit)) { return true; }
    // The parry catches this one blow (no damage, no control, no push), closes, and slows the attacker.
    Body.DuelParryUntilMs=NowMs;
    Body.DuelActLockUntilMs=NowMs;
    Body.bDuelParryOpen=false;
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    bVoided=true;
    if (Hit.CastLedger) { Hit.CastLedger->bDuelParried=true; }
    ShowCardFx(Body,ELDObservedBodyHitFx::CardParry);
    bool bSlowed=false;
    if (FLDBodyCombatState* Attacker=FindBody(Hit.SourceBody); Attacker && !Attacker->bPendingDeath && Attacker!=&Body
        && Duel.ParrySlowBp>0 && Duel.ParrySlowMs>0)
    {
        FLDControlApplication App;
        App.Kind=ELDControlKind::Slow;
        App.EffectId=FGuid::NewGuid();
        App.SourceEntity=Body.Victim.EntityId;
        App.SourceBody={Body.Victim,Body.Identity};
        App.CreditOwner=Body.Victim.EntityId;
        App.DurationMs=Duel.ParrySlowMs;
        App.RatioBp=Duel.ParrySlowBp;
        if (!CommitControl(*Attacker,App,NowMs,bSlowed,Error)) { return false; }
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_PARRY t=%lld body=%s outcome=caught by=%s source=%s basic=%d slowed=%d"),NowMs,
        *LDLog::Id(Body.Victim.EntityId),*LDLog::Id(Hit.SourceEntity),*LDLog::Source(Hit.Source),
        int32(Hit.Source.Kind==ELDCombatSourceKind::Basic),int32(bSlowed));
    return true;
}

bool ALDCombatDirector::ShouldDuelStagger(const FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs) const
{
    const FLDBrawlCombat& Duel=DuelRules();
    if (!Duel.bStagger || Body.Victim.Kind!=ELDVictimKind::Contender || NowMs<Body.DuelStaggerReadyAtMs
        || !Hit.SourceEntity.IsValid() || Hit.SourceEntity==Body.Victim.EntityId || Hit.SourceBody.Victim.Kind!=ELDVictimKind::Contender
        || Hit.bPeriodic || Hit.bBurnTick || Hit.bDotTick || Hit.bStatusSettle || Hit.bRider || Hit.bDerived || Hit.bReflect
        || NowMs<Body.ControlBudget.ImmuneUntilMs)
    { return false; }
    const bool bThird=Hit.HitClass==ELDCombatHitClass::BasicPrimary && Hit.ComboStep==3;
    return Hit.bDuelHeavy || bThird || Hit.bCritical;
}

void ALDCombatDirector::WatchDuelCast(const FLDBodyCombatState& Body, const TSharedPtr<FLDCombatCastLedger>& Ledger,
    ELDCombatEntry Entry, FName Active, ELDDemoTargetMode Mode, int64 NowMs, int64 ResolveMs, int64 RecoverMs, bool bLaid,
    double GapCm)
{
    using namespace LDCombatDuelDetail;
    if (!Ledger || Body.Victim.Kind!=ELDVictimKind::Contender || SlotOf(Entry)==INDEX_NONE) { return; }
    FDuelCastWatch& Watch=DuelCasts.AddDefaulted_GetRef();
    Watch.Ledger=Ledger;
    Watch.Caster={Body.Victim,Body.Identity};
    Watch.Active=Active;
    Watch.Slot=SlotOf(Entry);
    Watch.Mode=uint8(Mode);
    Watch.ReleasedAtMs=NowMs;
    Watch.JudgeAtMs=NowMs+FMath::Max<int64>(ResolveMs,0);
    Watch.RecoverMs=RecoverMs;
    Watch.bLaid=bLaid;
    Watch.GapCm=GapCm;
}

bool ALDCombatDirector::AdvanceDuel(int64 NowMs, FString& Error)
{
    using namespace LDCombatDuelDetail;
    const FLDBrawlCombat& Duel=DuelRules();
    if (!Duel.AnyOn()) { DuelCasts.Reset(); return true; }
    // A parry window that caught nothing leaves its owner unable to act for DUEL.ParryWhiffSec.
    for (TPair<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState>& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        if (!Body.bDuelParryOpen || NowMs<Body.DuelParryUntilMs) { continue; }
        Body.bDuelParryOpen=false;
        Body.DuelActLockUntilMs=FMath::Max(Body.DuelActLockUntilMs,Body.DuelParryUntilMs+Duel.ParryWhiffMs);
        Body.bDuelPunished=false;
        SlowDuelRecovery(Body,Body.DuelActLockUntilMs,NowMs);
        ++Body.StateRevision;
        MarkViewChanged(Body.Victim.EntityId);
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_PARRY t=%lld body=%s outcome=whiff lock_until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
            Body.DuelActLockUntilMs);
    }
    for (int32 Index=DuelCasts.Num()-1; Index>=0; --Index)
    {
        const FDuelCastWatch& Watch=DuelCasts[Index];
        if (NowMs<Watch.JudgeAtMs) { continue; }
        const TSharedPtr<FLDCombatCastLedger> Ledger=Watch.Ledger;
        const bool bStruck=Watch.bStruck || (Ledger && Ledger->bDuelStruck);
        const TCHAR* Outcome=bStruck ? TEXT("hit") : Ledger && Ledger->bDuelParried ? TEXT("parried")
            : Ledger && Ledger->bDuelGuarded ? TEXT("dashed") : Watch.bLaid ? TEXT("laid") : TEXT("missed");
        const int64 LockMs=bStruck ? 0 : Watch.RecoverMs;
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_CAST t=%lld src=%s active=%s slot=%d face=%s outcome=%s took_ms=%lld whiff_ms=%lld gap_cm=%.0f"),NowMs,
            *LDLog::Id(Watch.Caster.Victim.EntityId),*Watch.Active.ToString(),Watch.Slot,ModeName(Watch.Mode),Outcome,
            NowMs-Watch.ReleasedAtMs,LockMs,Watch.GapCm);
        DuelCasts.RemoveAtSwap(Index);
    }
    return true;
}
