#include "Combat/LDCombatDuel.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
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
    const int64 Now=Mode->GetAuthorityNowMs();
    if (Now<Body->DuelParryReadyAtMs) { Reason=TEXT("架招还没好"); return false; }
    if (IsActionBlocked(*Body,ELDCombatControlAction::Skill)) { Reason=TEXT("被控制时不能架招"); return false; }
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
    return Body ? Body->DuelActLockUntilMs : 0;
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
        || Hit.bPeriodic || Hit.bBurnTick || Hit.bDotTick || Hit.bStatusSettle || Hit.bRider || Hit.bDerived || Hit.bReflect)
    { return false; }
    const bool bThird=Hit.HitClass==ELDCombatHitClass::BasicPrimary && Hit.ComboStep==3;
    return Hit.bDuelHeavy || bThird || Hit.bCritical;
}

void ALDCombatDirector::WatchDuelCast(const FLDBodyCombatState& Body, const TSharedPtr<FLDCombatCastLedger>& Ledger,
    ELDCombatEntry Entry, FName Active, ELDDemoTargetMode Mode, int64 NowMs, int64 ResolveMs)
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
        const bool bStruck=Ledger && Ledger->bDuelStruck;
        const TCHAR* Outcome=bStruck ? TEXT("hit") : Ledger && Ledger->bDuelParried ? TEXT("parried")
            : Ledger && Ledger->bDuelGuarded ? TEXT("dashed") : TEXT("missed");
        int64 LockMs=0;
        if (!bStruck)
        {
            ALDCharacter* Actor=nullptr;
            if (FLDBodyCombatState* Caster=FindBody(Watch.Caster,&Actor); Caster && !Caster->bPendingDeath)
            {
                LockMs=LDCombatDuel::WhiffMs(Duel,Watch.Slot);
                if (LockMs>0)
                {
                    Caster->DuelActLockUntilMs=FMath::Max(Caster->DuelActLockUntilMs,NowMs+LockMs);
                    ++Caster->StateRevision;
                    MarkViewChanged(Caster->Victim.EntityId);
                }
            }
        }
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_CAST t=%lld src=%s active=%s slot=%d face=%s outcome=%s took_ms=%lld whiff_ms=%lld"),NowMs,
            *LDLog::Id(Watch.Caster.Victim.EntityId),*Watch.Active.ToString(),Watch.Slot,ModeName(Watch.Mode),Outcome,
            NowMs-Watch.ReleasedAtMs,LockMs);
        DuelCasts.RemoveAtSwap(Index);
    }
    return true;
}
