#include "Combat/LDCombatDirector.h"

#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatSourceRules.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDMatchLifecycleTypes.h"

// Phase 2E 动作化 build cards (docs/systems/COMBAT_AND_GROWTH.md, "Phase 2E 首批 14 张动作化重做"): 连珠炮's barrage, 手感火热's
// sweet spot, 碰瓷 / 打回去's street stance, 铁头功's head-on, 再给我来一下's marks (LDCombatBranchDirector.cpp), 吨位碾压's health
// lead, 回春's split heal, 护身's rebound, 一群人一起挨's crowd surge, 脑子转得快's cost cut, 补一脚's lift
// (LDCombatMechanicsDirector.cpp) and the three grow cards' death loss. Their numbers are card fields and CARDS.* parameters.

namespace LDCombatCards2EDetail
{
    int64 ShareOf(int64 Value, int64 Bp) { return Value<=0 || Bp<=0 ? 0 : Value/10000*Bp+Value%10000*Bp/10000; }
    double CmOf(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }
    FLDCombatSourceRef CardSource(FName Card)
    {
        FLDCombatSourceRef Out;
        Out.Kind=ELDCombatSourceKind::Card;
        Out.DefinitionId=Card;
        return Out;
    }
    // A card's own hit of From's life on Target (no damage of its own unless the caller adds one).
    FLDCombatHit CardHit(const FLDBodyCombatState& From, FName Card, const FLDCombatBodyRef& Target)
    {
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=FGuid::NewGuid();
        Hit.Target=Target;
        Hit.SourceBody={From.Victim,From.Identity};
        Hit.SourceEntity=From.Victim.EntityId;
        Hit.CreditOwner=From.Victim.Kind==ELDVictimKind::Contender ? From.Victim.EntityId : FGuid();
        Hit.Source=CardSource(Card);
        // A card's rider hit goes through the same evaluation as the release it answers (the flop penalty's Bare does too).
        Hit.HitClass=ELDCombatHitClass::Ability;
        return Hit;
    }
    // A direct hit of another contender (a punch or a skill's own hit): no tick, settle, reflection or derived copy.
    bool DirectFromContender(const FLDCombatHit& Hit, const FLDBodyCombatState& Body)
    {
        return Hit.SourceBody.Victim.Kind==ELDVictimKind::Contender && Hit.SourceEntity.IsValid() && Hit.SourceEntity!=Body.Victim.EntityId
            && (Hit.HitClass==ELDCombatHitClass::BasicPrimary || Hit.HitClass==ELDCombatHitClass::Ability)
            && !Hit.bPeriodic && !Hit.bBurnTick && !Hit.bDotTick && !Hit.bStatusSettle && !Hit.bDerived && !Hit.bReflect && !Hit.bSilent
            && Hit.ReactionKind==ELDCombatReaction::None;
    }
    // The body is committed to a move: a windup (a cast's or a punch's), a dash or a punch in its swing.
    bool CommittedAt(const FLDBodyCombatState& Body, int64 NowMs)
    {
        return (Body.Action.IsSet() && NowMs<Body.Action->ReleaseAtMs) || Body.DashUntilMs>NowMs || Body.VoluntaryDash.IsSet()
            || Body.DashContact.IsValid();
    }
}

// ---------------------------------------------------------------- pure rules

bool LDCombatSourceRules::InSweetSpot(ELDDemoTargetMode Delivery, int64 MeasureBp, bool bBehind, int64 FlightBp, int64 InnerBp, int64 OuterBp)
{
    switch (Delivery)
    {
    case ELDDemoTargetMode::DirectionProjectile: return FlightBp>0 && MeasureBp>=FlightBp;
    case ELDDemoTargetMode::GroundPoint: return InnerBp>0 && MeasureBp>=0 && MeasureBp<=InnerBp;
    case ELDDemoTargetMode::Self: return OuterBp>0 && MeasureBp>=OuterBp;
    case ELDDemoTargetMode::Unit: return bBehind;
    default: return false;
    }
}

int64 LDCombatSourceRules::CrowdSurgeBp(int32 Contenders, int64 RatioBp, int64 MaxBp)
{
    if (Contenders<=1 || RatioBp<=0) { return 0; }
    return FMath::Min<int64>(int64(Contenders-1)*RatioBp,FMath::Max<int64>(MaxBp,0));
}

bool LDCombatSourceRules::HealthShareLeads(int64 HolderHpP2, int64 HolderMaxP2, int64 TargetHpP2, int64 TargetMaxP2)
{
    if (HolderMaxP2<=0 || TargetMaxP2<=0) { return false; }
    // Shares compared crosswise (P2 health stays far inside int64 when multiplied).
    return FMath::Max<int64>(HolderHpP2,0)*TargetMaxP2>FMath::Max<int64>(TargetHpP2,0)*HolderMaxP2;
}

int64 LDCombatSourceRules::QuickWitBp(int64 RatioBp, int64 MaxBp, int64 HasteP2, int64 HasteMaxP2)
{
    if (MaxBp<=RatioBp || HasteMaxP2<=0) { return RatioBp; }
    const int64 Haste=FMath::Clamp<int64>(HasteP2,0,HasteMaxP2);
    return RatioBp+(MaxBp-RatioBp)*Haste/HasteMaxP2;
}

int64 LDCombatSourceRules::RefreshShareBp(bool bFreshContender, bool bWindowOpen, int64 BaseBp, int64 FreshBp)
{
    return bFreshContender && bWindowOpen ? FMath::Max(BaseBp,FreshBp) : BaseBp;
}

int32 LDCombatSourceRules::BarrageShots(int32 Count, int32 MaxCount, double AttacksPerSec, double ThresholdPerSec)
{
    return ThresholdPerSec>0. && AttacksPerSec>=ThresholdPerSec ? FMath::Max(Count,MaxCount) : Count;
}

int64 LDCombatSourceRules::GrowthStepC(int64 UnitsC, int64 RateBonusBp)
{
    if (UnitsC<=0) { return 0; }
    return UnitsC+UnitsC*FMath::Max<int64>(RateBonusBp,0)/10000;
}

int64 LDCombatSourceRules::GrowthAfterDeathC(int64 LayersC, int64 PeakC, int64 LossBp, int64 KeepBp)
{
    if (LayersC<=0) { return 0; }
    const int64 Kept=LayersC-LDCombatCards2EDetail::ShareOf(LayersC,FMath::Clamp<int64>(LossBp,0,10000));
    const int64 Floor=LDCombatCards2EDetail::ShareOf(FMath::Max(PeakC,LayersC),FMath::Clamp<int64>(KeepBp,0,10000));
    return FMath::Min(LayersC,FMath::Max(Kept,Floor));
}

LDCombatSourceRules::EStanceAnswer LDCombatSourceRules::StanceAnswerOf(const FLDCombatHit& Hit)
{
    const bool bContender=Hit.SourceBody.Victim.Kind==ELDVictimKind::Contender;
    if (bContender && Hit.HitClass==ELDCombatHitClass::BasicPrimary && Hit.ComboStep==3 && !Hit.bDerived && !Hit.bExtraStrike
        && !Hit.bAttackSpeedStrike && !Hit.bRider && !Hit.bReflect && !Hit.bAddedDamage)
    { return EStanceAnswer::Punch; }
    if (bContender && Hit.bDashContactHit && !Hit.bDerived && !Hit.bReflect) { return EStanceAnswer::Dash; }
    if (IsNativeDirectHit(Hit)) { return EStanceAnswer::Skill; }
    return EStanceAnswer::None;
}

uint8 LDCombatSourceRules::CardAuraFlags(const FCardAuraFacts& Facts)
{
    uint8 Flags=0;
    if (Facts.MendRestP2>0 && Facts.NowMs<Facts.MendUntilMs) { Flags|=LDObservation::MendAura; }
    if (Facts.bJuggleHeld)
    {
        const bool bFlying=Facts.NowMs<Facts.JuggleUntilMs && Facts.bJuggleMoving;
        const bool bLate=Facts.bJuggleLanded && Facts.JuggleLateMs>0 && Facts.NowMs>=Facts.JuggleUntilMs
            && Facts.NowMs-Facts.JuggleUntilMs<=Facts.JuggleLateMs;
        if (bFlying || bLate) { Flags|=LDObservation::ChaseRing; }
    }
    return Flags;
}

// ---------------------------------------------------------------- director

uint8 ALDCombatDirector::CardAuraFlagsOf(const FLDBodyCombatState& Body, const ALDCharacter* Actor, int64 NowMs)
{
    const auto* Movement=Actor ? Cast<ULDCharacterMovementComponent>(Actor->GetCharacterMovement()) : nullptr;
    LDCombatSourceRules::FCardAuraFacts Facts;
    Facts.NowMs=NowMs;
    Facts.MendRestP2=Body.MendRestP2;
    Facts.MendUntilMs=Body.MendUntilMs;
    // The same mark the follow-up's bonus reads (LDCombatEffects): its holder and the push it rides.
    Facts.bJuggleHeld=Body.JuggleHolder.IsValid() && Body.JuggleSerial==Body.KnockbackSerial;
    Facts.bJuggleMoving=Movement && Movement->IsDashing();
    Facts.bJuggleLanded=Body.bJuggleLanded;
    Facts.JuggleUntilMs=Body.JuggleUntilMs;
    Facts.JuggleLateMs=Body.JuggleLateWindowMs;
    return Body.bPendingDeath ? 0 : LDCombatSourceRules::CardAuraFlags(Facts);
}

void ALDCombatDirector::ShowCardFx(const FLDBodyCombatState& Body, ELDObservedBodyHitFx Kind)
{
    ALDGameMode* GameMode=Core();
    const ALDCharacter* Actor=ActorOf(Body);
    if (GameMode && Actor) { GameMode->ShowBodyHitFx({Body.Victim,Body.Identity},*Actor,Kind); }
}

bool ALDCombatDirector::ApplyActionCardTerms(FLDCombatHit& Hit, FLDBodyCombatState& Target, FLDBodyCombatState& Source, int64 NowMs,
    FString& Error)
{
    using namespace LDCombatCards2EDetail;
    if (Hit.Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Action cards require the approved Demo content."); return false; }
    const FLDDemoContentParameters& Parameters=Content->Get().Parameters;
    const FLDAttributeProjection& Projection=Source.AttributeProjection;
    TArray<FLDPassiveEffectRef> Sweets, Heads, Leads, Crowds, Wits;
    if (!CardsOn(Projection,ELDDemoEffectOp::SweetSpot,Hit.Source,Sweets,Error)
        || !CardsOn(Projection,ELDDemoEffectOp::HeadOn,Hit.Source,Heads,Error)
        || !CardsOn(Projection,ELDDemoEffectOp::HpLead,Hit.Source,Leads,Error)
        || !CardsOn(Projection,ELDDemoEffectOp::CrowdSurge,Hit.Source,Crowds,Error)
        || !CardsOn(Projection,ELDDemoEffectOp::QuickWit,Hit.Source,Wits,Error))
    { return false; }
    if (Sweets.IsEmpty() && Heads.IsEmpty() && Leads.IsEmpty() && Crowds.IsEmpty() && Wits.IsEmpty()) { return true; }
    ALDCharacter* TargetActor=nullptr;
    FindBody(Hit.Target,&TargetActor);
    const ALDCharacter* SourceActor=ActorOf(Source);
    const FName Host=Hit.Source.DefinitionId;
    // 脑子转得快: a host hit arms the holder's next release of another skill (its share grows with cooldown haste).
    if (!Wits.IsEmpty())
    {
        int64 RatioBp=0, MaxBp=0, WindowMs=0;
        for (const FLDPassiveEffectRef& Ref : Wits)
        {
            RatioBp=FMath::Max(RatioBp,Ref.Effect.RatioBp);
            MaxBp=FMath::Max(MaxBp,Ref.Effect.SecondaryRatioBp);
            WindowMs=FMath::Max(WindowMs,Ref.Effect.DurationMs);
        }
        const bool bFresh=Source.QuickWitUntilMs<=NowMs || Source.QuickWitFrom!=Host;
        Source.QuickWitFrom=Host;
        Source.QuickWitCard=Wits[0].Key;
        Source.QuickWitBp=LDCombatSourceRules::QuickWitBp(RatioBp,MaxBp,Projection.Final.CooldownHasteP2,Parameters.CooldownHasteMaxP2);
        if (!LDMatchLifecycle::AddDurationMs(NowMs,WindowMs,Source.QuickWitUntilMs,Error)) { return false; }
        ++Source.StateRevision;
        MarkViewChanged(Source.Victim.EntityId);
        if (bFresh) { ShowCardFx(Source,ELDObservedBodyHitFx::CardQuickWit); }
    }
    // 手感火热: the release's first struck body crits for certain in its delivery's sweet spot (only that body tries it).
    if (!Sweets.IsEmpty() && Hit.CastLedger && !Hit.CastLedger->bSweetTaken)
    {
        Hit.CastLedger->bSweetTaken=true;
        const FLDDemoEffectDefinition& Sweet=Sweets[0].Effect;
        const ELDDemoTargetMode Delivery=Hit.Delivery>0 ? ELDDemoTargetMode(Hit.Delivery-1) : ELDDemoTargetMode::Self;
        int64 MeasureBp=-1;
        bool bBehind=false;
        if (Delivery==ELDDemoTargetMode::DirectionProjectile && Hit.FlightRangeCm>0.)
        { MeasureBp=int64(Hit.FlightDistanceCm/Hit.FlightRangeCm*10000.); }
        else if ((Delivery==ELDDemoTargetMode::GroundPoint || Delivery==ELDDemoTargetMode::Self) && Hit.AreaRadiusCm>0. && TargetActor)
        { MeasureBp=int64(FVector::Dist2D(FootOf(*TargetActor),Hit.AreaCentreCm)/Hit.AreaRadiusCm*10000.); }
        else if (Delivery==ELDDemoTargetMode::Unit && TargetActor && SourceActor)
        {
            const FVector ToSource=(FootOf(*SourceActor)-FootOf(*TargetActor)).GetSafeNormal2D();
            bBehind=!ToSource.IsNearlyZero() && FVector::DotProduct(TargetActor->GetActorForwardVector().GetSafeNormal2D(),ToSource)<0.;
        }
        if (LDCombatSourceRules::InSweetSpot(Delivery,MeasureBp,bBehind,Sweet.RatioBp,Sweet.SecondaryRatioBp,Sweet.CostRatioBp))
        {
            // 淫人王 build rules: the sweet spot's sure crit adds BUILD.HotHandCritShare of the usual crit bonus (10000 in the
            // classic match); a hit that had already rolled its crit keeps the whole one.
            if (!Hit.bCritical) { Hit.CritShareBp=Content->Get().Build.HotHandCritBp; }
            Hit.bCritical=true;
            ShowCardFx(Target,ELDObservedBodyHitFx::CardSweetSpot);
            LedgerCardTriggered(Source,Sweets[0].Key,Host);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_SWEET_SPOT t=%lld src=%s target=%s via=%s measure_bp=%lld behind=%d"),NowMs,
                *LDLog::Id(Source.Victim.EntityId),*LDLog::Id(Target.Victim.EntityId),*Host.ToString(),MeasureBp,int32(bBehind));
        }
    }
    // 铁头功: a body caught in its windup, dash or swing takes the card's resistance share again (x ratio) and loses its combo.
    if (!Heads.IsEmpty() && CommittedAt(Target,NowMs))
    {
        int64 FactorBp=10000;
        for (const FLDPassiveEffectRef& Ref : Heads) { FactorBp=FMath::Max(FactorBp,Ref.Effect.MultiplierBp); }
        Hit.BaseP2+=ShareOf(Hit.ResistShareP2,FactorBp-10000);
        Target.ComboStep=0;
        Target.ComboStartMs=0;
        ++Target.StateRevision;
        ShowCardFx(Target,ELDObservedBodyHitFx::CardHeadOn);
        LedgerCardTriggered(Source,Heads[0].Key,Host);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_HEAD_ON t=%lld src=%s target=%s added=%s"),NowMs,*LDLog::Id(Source.Victim.EntityId),
            *LDLog::Id(Target.Victim.EntityId),*LDLog::P2(ShareOf(Hit.ResistShareP2,FactorBp-10000)));
    }
    // 吨位碾压: a body whose health share is below the holder's is pushed farther (or pushed at all) and slowed.
    if (!Leads.IsEmpty() && LDCombatSourceRules::HealthShareLeads(Source.Resources.HpP2,Source.Resources.MaxHpP2,Target.Resources.HpP2,
        Target.Resources.MaxHpP2))
    {
        double ExtraCm=0;
        int64 SlowBp=0, SlowMs=0;
        for (const FLDPassiveEffectRef& Ref : Leads)
        {
            ExtraCm=FMath::Max(ExtraCm,CmOf(Ref.Effect.DistanceCm));
            SlowBp=FMath::Max(SlowBp,Ref.Effect.SecondaryRatioBp);
            SlowMs=FMath::Max(SlowMs,Ref.Effect.SecondaryDurationMs);
        }
        if (ExtraCm>0. && !Hit.bKnockbackPull)
        {
            if (Hit.KnockbackCm>0. && Hit.KnockbackMs>0)
            {
                Hit.KnockbackMs=FMath::Max<int64>(1,int64(double(Hit.KnockbackMs)*(Hit.KnockbackCm+ExtraCm)/Hit.KnockbackCm));
                Hit.KnockbackCm+=ExtraCm;
            }
            else
            {
                Hit.KnockbackCm=ExtraCm;
                Hit.KnockbackMs=Parameters.Elements.PushMs;
                Hit.KnockbackSource=Hit.Source;
            }
        }
        if (SlowBp>Hit.SlowBp || (SlowBp==Hit.SlowBp && SlowMs>Hit.SlowDurationMs)) { Hit.SlowBp=SlowBp; Hit.SlowDurationMs=SlowMs; }
        ShowCardFx(Target,ELDObservedBodyHitFx::CardHpLead);
        LedgerCardTriggered(Source,Leads[0].Key,Host);
    }
    // 一群人一起挨: every enemy contender the release strikes past the first (野怪不计) grows its damage and push.
    if (!Crowds.IsEmpty() && Hit.CastLedger)
    {
        FLDCombatCastLedger& Ledger=*Hit.CastLedger;
        const auto Count=[&Ledger,&Source](const FLDCombatBodyRef& Body)
        {
            if (Body.Victim.Kind==ELDVictimKind::Contender && Body.Victim.EntityId!=Source.Victim.EntityId) { Ledger.CrowdStruck.AddUnique(Body); }
        };
        Count(Hit.Target);
        // The release's other hits that land in this same step (an area's, a blast's) count with this one.
        for (const FLDCombatHit& Pending : PendingHits)
        {
            if (Pending.CastLedger.Get()==&Ledger && IsNativeDirectHit(Pending)) { Count(Pending.Target); }
        }
        int64 RatioBp=0, MaxBp=0;
        for (const FLDPassiveEffectRef& Ref : Crowds)
        {
            RatioBp=FMath::Max(RatioBp,Ref.Effect.RatioBp);
            MaxBp=FMath::Max(MaxBp,Ref.Effect.MultiplierBp);
        }
        const int64 SurgeBp=LDCombatSourceRules::CrowdSurgeBp(Ledger.CrowdStruck.Num(),RatioBp,MaxBp);
        if (SurgeBp>0 && Hit.Target.Victim.Kind==ELDVictimKind::Contender)
        {
            Hit.PackageScaleBp=ShareOf(Hit.PackageScaleBp,10000+SurgeBp);
            Hit.KnockbackCm*=double(10000+SurgeBp)/10000.;
            ShowCardFx(Target,ELDObservedBodyHitFx::CardCrowdQuake);
            LedgerCardTriggered(Source,Crowds[0].Key,Host);
        }
    }
    return true;
}

bool ALDCombatDirector::TryStanceCounter(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error)
{
    using namespace LDCombatCards2EDetail;
    bVoided=false;
    const LDCombatSourceRules::EStanceAnswer Answer=LDCombatSourceRules::StanceAnswerOf(Hit);
    if (Answer!=LDCombatSourceRules::EStanceAnswer::Punch && Answer!=LDCombatSourceRules::EStanceAnswer::Dash) { return true; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("A stance requires the approved Demo content."); return false; }
    bVoided=true;
    const FName Card(Body.ReflectUntilMs>NowMs ? TEXT("build_hit_back") : TEXT("build_flop"));
    // The blocked attacker's combo starts over and it is slowed (no stun: a hard control stays the skill answer's).
    if (FLDBodyCombatState* Attacker=FindBody(Hit.SourceBody); Attacker && !Attacker->bPendingDeath)
    {
        Attacker->ComboStep=0;
        Attacker->ComboStartMs=0;
        ++Attacker->StateRevision;
        const FLDDemoCardParameters& Cards=Content->Get().Parameters.Cards;
        if (Cards.StanceCounterSlowBp>0 && Cards.StanceCounterSlowMs>0)
        {
            FLDCombatHit Slow=CardHit(Body,Card,Hit.SourceBody);
            Slow.SlowBp=Cards.StanceCounterSlowBp;
            Slow.SlowDurationMs=Cards.StanceCounterSlowMs;
            PendingHits.Add(MoveTemp(Slow));
        }
    }
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    ShowCardFx(Body,ELDObservedBodyHitFx::CardParry);
    LedgerCardTriggered(Body,Card);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_STANCE_COUNTER t=%lld body=%s by=%s answer=%u card=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *LDLog::Id(Hit.SourceEntity),uint32(Answer),*Card.ToString());
    return true;
}

void ALDCombatDirector::BreakMend(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs)
{
    if (Body.MendRestP2<=0 || Body.MendUntilMs<=NowMs || !LDCombatCards2EDetail::DirectFromContender(Hit,Body)) { return; }
    Body.MendRestP2=0;
    Body.MendUntilMs=0;
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    ShowCardFx(Body,ELDObservedBodyHitFx::CardMendBreak);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_MEND_BROKEN t=%lld body=%s by=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),*LDLog::Id(Hit.SourceEntity));
}

bool ALDCombatDirector::SettleMends(int64 NowMs, FString& Error)
{
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        if (Body.MendRestP2<=0 || Body.MendUntilMs>NowMs) { continue; }
        const int64 RestP2=Body.MendRestP2;
        Body.MendRestP2=0;
        Body.MendUntilMs=0;
        ++Body.StateRevision;
        if (Body.bPendingDeath) { continue; }
        FString HealError;
        int64 HealedP2=0;
        HealBody(Body,RestP2,Body.MendSource,&HealedP2,Body.MendEffectId,&HealError);
        if (!HealError.IsEmpty()) { Error=MoveTemp(HealError); return false; }
        LedgerCardTriggered(Body,FName(TEXT("build_mend")),Body.MendSource.DefinitionId);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_MEND_REST t=%lld body=%s healed=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),*LDLog::P2(HealedP2));
    }
    return true;
}

bool ALDCombatDirector::BindGuardRebound(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FGuid& EffectId, FString& Error)
{
    const int64 NowMs=Authority() ? Authority()->GetAuthorityNowMs() : 0;
    if (Source.Kind!=ELDCombatSourceKind::Learned || !Body.ShieldLive(NowMs)) { return true; }
    TArray<FLDPassiveEffectRef> Rebounds;
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::GuardRebound,Source,Rebounds,Error)) { return false; }
    if (Rebounds.IsEmpty()) { return true; }
    // Copies keep the farthest push and the largest return (a second copy's are 65% already).
    FLDDemoEffectDefinition Best=Rebounds[0].Effect;
    for (const FLDPassiveEffectRef& Ref : Rebounds)
    {
        if (LDCombatCards2EDetail::CmOf(Ref.Effect.DistanceCm)>LDCombatCards2EDetail::CmOf(Best.DistanceCm)) { Best.DistanceCm=Ref.Effect.DistanceCm; }
        if (LDCombatCards2EDetail::CmOf(Ref.Effect.RadiusCm)>LDCombatCards2EDetail::CmOf(Best.RadiusCm)) { Best.RadiusCm=Ref.Effect.RadiusCm; }
        Best.RatioBp=FMath::Max(Best.RatioBp,Ref.Effect.RatioBp);
    }
    FLDCombatBranchState::FShieldBranch& Row=Body.Branch.ShieldBranchFor(EffectId,Body.ShieldPoolSerial);
    Row.Rebound=Best;
    Row.ReboundHost=Source;
    Row.ReboundCard=Rebounds[0].Key;
    return true;
}

bool ALDCombatDirector::GuardReboundBurst(FLDBodyCombatState& Holder, const FLDDemoEffectDefinition& Rebound, const FLDCombatSourceRef& Host,
    FName Card, int64 NowMs, FString& Error)
{
    using namespace LDCombatCards2EDetail;
    const ALDCharacter* HolderActor=ActorOf(Holder);
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!HolderActor || !Content || Holder.bPendingDeath) { return true; }
    const double PushCm=CmOf(Rebound.DistanceCm);
    TArray<FLDCombatBodyRef> Around;
    if (PushCm<=0. || !CollectAreaTargets(FootOf(*HolderActor),CmOf(Rebound.RadiusCm),&Holder,Holder.Victim.EntityId,Around,Error))
    { return Error.IsEmpty(); }
    const FLDCombatBodyRef HolderRef{Holder.Victim,Holder.Identity};
    const FGuid BurstId=FGuid::NewGuid();
    for (const FLDCombatBodyRef& Other : Around)
    {
        ALDCharacter* OtherActor=nullptr;
        FLDBodyCombatState* Struck=FindBody(Other,&OtherActor);
        if (!Struck || !OtherActor || Struck->bPendingDeath) { continue; }
        FVector Way=(FootOf(*OtherActor)-FootOf(*HolderActor)).GetSafeNormal2D();
        if (Way.IsNearlyZero()) { Way=HolderActor->GetActorForwardVector().GetSafeNormal2D(); }
        const FLDCombatHit Push=RoutePush(nullptr,BurstId,Other,HolderRef,
            Holder.Victim.Kind==ELDVictimKind::Contender ? Holder.Victim.EntityId : FGuid(),Host,PushCm,Content->Get().Parameters.Elements.PushMs);
        if (!ForcedPush(*OtherActor,*Struck,Push,Way,false,NowMs,Error)) { return false; }
    }
    ShowCardFx(Holder,ELDObservedBodyHitFx::CardGuardBurst);
    LedgerCardTriggered(Holder,Card,Host.DefinitionId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_GUARD_REBOUND t=%lld holder=%s pushed=%d cm=%.0f"),NowMs,*LDLog::Id(Holder.Victim.EntityId),
        Around.Num(),PushCm);
    return true;
}

void ALDCombatDirector::GuardReboundRefund(FLDBodyCombatState& Holder, const FLDDemoEffectDefinition& Rebound, const FLDCombatSourceRef& Host,
    FName Card, int64 NowMs)
{
    RefundHostCooldown(Holder,Host,Rebound.RatioBp,Card,NowMs,TEXT("GUARD_LAPSE"));
}

bool ALDCombatDirector::ScheduleBarrage(FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action,
    const TSharedPtr<FLDCombatPress>& Press, int64 NowMs, FString& Error)
{
    const int32 Follow=Terms.BarrageShots-1;
    if (Follow<=0) { return true; }
    const int64 StepMs=FMath::Max<int64>(1,Terms.BarrageWindowMs/Follow);
    // A thrown barrage carpets its throw: each next blast one blast radius farther along it.
    FVector Along=FVector::ZeroVector;
    double SpacingCm=0;
    if (Terms.Target.Mode==ELDDemoTargetMode::GroundPoint)
    {
        if (const ALDCharacter* Actor=ActorOf(Body)) { Along=(Action.TargetPoint-FootOf(*Actor)).GetSafeNormal2D(); }
        if (Along.IsNearlyZero()) { Along=FVector(Action.Direction).GetSafeNormal2D(); }
        if (const FLDDemoEffectDefinition* Impact=Terms.Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp()==ELDDemoEffectOp::GroundImpact; }))
        { SpacingCm=LDCombatCards2EDetail::CmOf(Impact->RadiusCm); }
    }
    const FGuid Barrage=FGuid::NewGuid();
    // Product decision 2026-12: 再来一遍 replays the whole barrage. Each repeat (ScheduleAutoRecasts, AutoRecastDelayMs apart)
    // is followed by its own follow-up shots on the same rhythm, at the barrage's share of the repeat's share. The cast's
    // releases stay within LDSkillCraft::MaxProjectilesPerCast (CompileRelease capped the repeats and the fan).
    const int32 Passes=1+FMath::Max(Terms.AutoRecasts,0);
    const int64 RepeatDelayMs=FMath::Max<int64>(Terms.AutoRecastDelayMs,0);
    // Review1-A: the barrage's live aim opens with it (its caster syncs where it aims until the last shot, SubmitBarrageAim).
    FLDBodyCombatState::FBarrageAim& Live=Body.BarrageAim;
    Live=FLDBodyCombatState::FBarrageAim();
    Live.BarrageId=Barrage;
    Live.DirectSequence=Action.Key.Origin==ELDCombatRequestOrigin::Direct ? Action.Key.DirectSequence : 0;
    Live.bGround=Terms.Target.Mode==ELDDemoTargetMode::GroundPoint;
    Live.SpacingCm=SpacingCm;
    if (!LDMatchLifecycle::AddDurationMs(NowMs,RepeatDelayMs*(Passes-1)+StepMs*Follow,Live.UntilMs,Error)) { return false; }
    MarkViewChanged(Body.Victim.EntityId);
    for (int32 Pass=0; Pass<Passes; ++Pass)
    for (int32 Shot=1; Shot<=Follow; ++Shot)
    {
        FLDCombatAutoRecast& Repeat=AutoRecasts.AddDefaulted_GetRef();
        Repeat.Body={Body.Victim,Body.Identity};
        Repeat.Action=Action;
        Repeat.Action.Landing.Reset();
        Repeat.Action.bAutoRecast=true;
        Repeat.Action.bEmpowered=false;
        Repeat.Action.EmpowerProcessor=ELDEmpowerProcessor::None;
        Repeat.Action.AutoRecastScaleBp=Pass==0 ? Terms.BarrageScaleBp
            : FMath::Max<int64>(1,Terms.BarrageScaleBp/10000*Terms.AutoRecastScaleBp+Terms.BarrageScaleBp%10000*Terms.AutoRecastScaleBp/10000);
        Repeat.Action.ChainId=CurrentChain;
        Repeat.Action.Press=Press;
        Repeat.Action.BarrageId=Barrage;
        Repeat.Action.BarrageShot=uint8(FMath::Min(Shot,255));
        Repeat.Action.BarrageBreakBp=Terms.BarrageBreakBp;
        if (SpacingCm>0.) { Repeat.Action.TargetPoint=Action.TargetPoint+Along*SpacingCm*double(Shot); }
        Repeat.Card=FName(TEXT("build_rapid_fire"));
        if (!LDMatchLifecycle::AddDurationMs(NowMs,RepeatDelayMs*Pass+StepMs*Shot,Repeat.DueMs,Error)) { return false; }
    }
    return true;
}

void ALDCombatDirector::AimBarrageShot(const FLDBodyCombatState& Body, const ALDCharacter& Actor, FLDCombatAction& Shot) const
{
    const FLDBodyCombatState::FBarrageAim& Live=Body.BarrageAim;
    if (Shot.BarrageShot==0 || !Live.bAimed || Live.BarrageId!=Shot.BarrageId) { return; }
    const FVector Foot=FootOf(Actor);
    const FVector Toward=FVector(Live.Point.X-Foot.X,Live.Point.Y-Foot.Y,0.).GetSafeNormal2D();
    const FVector Heading=!Live.Direction.IsNearlyZero() ? Live.Direction : Toward;
    if (Live.bGround)
    {
        if (Live.Point.IsZero()) { return; }
        // A thrown shot lands at the latest ground point, still its carpet step farther along the throw for each shot.
        const FVector Along=Toward.IsNearlyZero() ? Heading : Toward;
        Shot.TargetPoint=Live.Point+Along*Live.SpacingCm*double(Shot.BarrageShot);
        Shot.Target.Point=Shot.TargetPoint;
        if (!Along.IsNearlyZero()) { Shot.Direction=Along; }
        return;
    }
    if (Heading.IsNearlyZero()) { return; }
    Shot.Direction=Heading;
    Shot.Target.Direction=Heading;
}

bool ALDCombatDirector::SubmitBarrageAim(const FLDCombatCaller& Caller, uint32 Life, uint64 DirectSequence, const FVector& Direction,
    const FVector& Point)
{
    const auto* Mode=Core();
    FLDCombatEntityRecord* Record=FindRecord(Caller.EntityId);
    if (!Mode || !Record || Caller.Kind!=ELDVictimKind::Contender || Caller.Match!=Mode->GetMatchContext() || DirectSequence==0) { return false; }
    FLDBodyCombatState* Body=FindEntityBody(Caller.EntityId);
    const int64 NowMs=Mode->GetAuthorityNowMs();
    if (!Body || Body->bPendingDeath || Body->Victim.Life!=Life) { return false; }
    FLDBodyCombatState::FBarrageAim& Live=Body->BarrageAim;
    if (!Live.BarrageId.IsValid() || Live.DirectSequence!=DirectSequence || NowMs>Live.UntilMs
        || (Live.bAimed && NowMs-Live.AimedAtMs<BarrageAimMinIntervalMs)) { return false; }
    const FVector Heading=LDCombatSourceRules::PlanarHeading(Direction);
    const bool bPoint=!Point.ContainsNaN() && FMath::Abs(Point.X)<1.e7 && FMath::Abs(Point.Y)<1.e7 && FMath::Abs(Point.Z)<1.e7;
    if (Heading.IsNearlyZero() && (!bPoint || Point.IsZero())) { return false; }
    Live.bAimed=true;
    Live.AimedAtMs=NowMs;
    Live.Direction=Heading;
    Live.Point=bPoint ? FVector(Point.X,Point.Y,Point.Z) : FVector::ZeroVector;
    return true;
}

int64 ALDCombatDirector::QuickWitCutBp(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs) const
{
    if (Source.Kind!=ELDCombatSourceKind::Learned || Body.QuickWitBp<=0 || Body.QuickWitUntilMs<=NowMs || Body.QuickWitFrom==Source.DefinitionId)
    { return 0; }
    return FMath::Min<int64>(Body.QuickWitBp,10000);
}

int64 LDCombatSourceRules::QuickWitCostP2(int64 CostP2, int64 CutBp)
{
    const int64 Cut=FMath::Clamp<int64>(CutBp,0,10000);
    if (CostP2<=0 || Cut==0) { return FMath::Max<int64>(CostP2,0); }
    return FMath::Max<int64>(0,CostP2-(CostP2/10000*Cut+CostP2%10000*Cut/10000));
}

int64 ALDCombatDirector::EffectiveMomentumCostP2(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
    const FLDCombatActiveTerms& Terms, int64 NowMs, bool bAutoRecast) const
{
    if (Source.Kind==ELDCombatSourceKind::Innate || Terms.HPCostBpPerMomentum>0) { return 0; }
    return LDCombatSourceRules::QuickWitCostP2(Terms.Values.MomentumCostP2,bAutoRecast ? 0 : QuickWitCutBp(Body,Source,NowMs));
}

bool ALDCombatDirector::DecayCardGrowth(const FGuid& Entity, int64 NowMs, FString& Error)
{
    FLDCombatEntityRecord* Record=FindRecord(Entity);
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Record || !Content) { return true; }
    const FLDDemoCardParameters& Cards=Content->Get().Parameters.Cards;
    FLDCardGrowth& Grow=Record->CardGrowth;
    const auto Decay=[&Cards](int64& LayersC, int64 PeakC)
    {
        const int64 Before=LayersC;
        LayersC=LDCombatSourceRules::GrowthAfterDeathC(LayersC,PeakC,Cards.GrowthDeathLossBp,Cards.GrowthPeakKeepBp);
        return LayersC!=Before;
    };
    bool bChanged=Decay(Grow.KillLayersC,Grow.KillPeakC);
    bChanged|=Decay(Grow.BasicProgressC,Grow.BasicPeakC);
    for (TPair<uint16,int64>& Pair : Grow.SkillLayersC) { bChanged|=Decay(Pair.Value,Grow.SkillPeakC.FindRef(Pair.Key)); }
    if (!bChanged) { return true; }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_GROWTH_DEATH t=%lld holder=%s kill_c=%lld basic_c=%lld"),NowMs,*LDLog::Id(Entity),
        Grow.KillLayersC,Grow.BasicProgressC);
    MarkViewChanged(Entity);
    return RefreshCardGrowth(Entity,NowMs,Error);
}
