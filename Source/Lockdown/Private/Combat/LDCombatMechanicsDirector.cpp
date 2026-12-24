#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatDuel.h"
#include "Framework/LDGameMode.h"
#include "LDPropHits.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatMechanics.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDLifeAuthority.h"
#include "Engine/World.h"

// #112 §5 mechanics on Combat's body records; the pure rules live in LDCombatMechanics.cpp.
namespace LDCombatMechanicsDetail
{
    double Cm(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    const FLDDemoEffectDefinition* FindOp(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
    { return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==Op; }); }

    // One damage-carrying hit from a body to a target, with the body's current AD/AP as its source values.
    FLDCombatHit MakeHit(const FLDBodyCombatState& Source, const FLDCombatSourceRef& Ref, const FLDCombatBodyRef& Target,
        const FGuid& EffectId)
    { return LDCombatSourceRules::AbilityHitOf(Source,Ref,Target,EffectId.IsValid() ? EffectId : FGuid::NewGuid()); }
}

ALDCharacter* ALDCombatDirector::ActorOf(const FLDBodyCombatState& Body) const
{
    for (const auto& Pair : Bodies) { if (&Pair.Value==&Body) { return Pair.Key.Get(); } }
    return nullptr;
}

bool ALDCombatDirector::FindTrigger(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
    TOptional<FLDPassiveEffectRef>& Out, FString& Error) const
{
    Out.Reset();
    TArray<FLDPassiveEffectRef> Held;
    if (!CollectPassiveEffects(Projection,Op,Held,Error)) { return false; }
    if (!Held.IsEmpty()) { Out=MoveTemp(Held[0]); }
    return true;
}

bool ALDCombatDirector::HealBody(FLDBodyCombatState& Body, int64 AmountP2, const FLDCombatSourceRef& HealSource, int64* OutApplied,
    const FGuid& RootEffectId, FString* OutError)
{
    if (OutApplied) { *OutApplied=0; }
    if (OutError) { OutError->Reset(); }
    if (Body.bPendingDeath || Body.Resources.HpP2<=0 || AmountP2<=0) { return false; }
    // 淫人王 build rules: every heal takes BUILD.SustainScale (x1 in the classic match); the natural regeneration is not one.
    if (const FLDDemoContentSnapshot* Rules=Catalog()) { AmountP2=LDCombatSourceRules::GrowByBp(AmountP2,Rules->Get().Build.SustainBp); }
    TGuardValue<bool> Sustained(bSustainApplied,true);
    // Spec §8.1: a live rot cuts every new heal once, before it lands; a live received share (上头) then grows it.
    if (const ILDLifeAuthority* Mode=Authority())
    {
        const int64 At=Mode->GetAuthorityNowMs();
        AmountP2=Body.Branch.ReceivedP2(LDCombatElements::AfterRotP2(AmountP2,Body.ElementMark,At),At);
    }
    if (AmountP2<=0) { return false; }
    auto& Pool=Body.Resources;
    const int64 Before=Pool.HpP2;
    Pool.HpP2=AmountP2>=Pool.MaxHpP2-Pool.HpP2 ? Pool.MaxHpP2 : Pool.HpP2+AmountP2;
    if (Pool.HpP2>=Pool.MaxHpP2) { Body.HpRegenMicroP2=0; }
    const int64 Healed=Pool.HpP2-Before;
    const int64 NowMs=Authority() ? Authority()->GetAuthorityNowMs() : 0;
    // Y14: the overflow of this heal becomes a shield; 存粮 tops up its own lasting layer from the same overflow.
    {
        FString CardError;
        if (!OverhealShield(Body,AmountP2-Healed,NowMs,CardError) || !StockpileOverflow(Body,AmountP2-Healed,NowMs,CardError))
        {
            if (OutError) { *OutError=CardError; }
            return false;
        }
    }
    if (Healed==0) { return false; }
    if (OutApplied) { *OutApplied=Healed; }
    ++Pool.Revision;
    MarkViewChanged(Body.Victim.EntityId);
    LedgerHealed(Body,Pool.HpP2-Before);
    return true;
}

bool ALDCombatDirector::GrantShieldTo(FLDBodyCombatState& Body, int64 AmountP2, int64 DurationMs, const FGuid& EffectId,
    const FGuid& SourceEntity, int64 NowMs, FString& Error, const FLDCombatSourceRef& GrantSource, int64 TotalCapP2)
{
    if (Body.bPendingDeath) { return true; }
    // 淫人王 build rules: every shield takes BUILD.SustainScale once (a heal's overflow already did in HealBody).
    if (const FLDDemoContentSnapshot* Rules=Catalog(); Rules && !bSustainApplied)
    { AmountP2=LDCombatSourceRules::GrowByBp(AmountP2,Rules->Get().Build.SustainBp); }
    // Spec §8.1, 馊掉 (Phase 2C): a live rot cuts the new shield by its shield cut before it joins the shield (a live received
    // share then grows it); the standing amount is untouched.
    AmountP2=Body.Branch.ReceivedP2(LDCombatElements::AfterRotShieldP2(AmountP2,Body.ElementMark,NowMs),NowMs);
    // 千层: the holder's grant never expires and keeps the total under the cap.
    AmountP2=LayeredShieldGrant(Body,AmountP2,NowMs,DurationMs);
    // A grant capped on the whole shield (存粮) takes its room after the received share grew it.
    const bool bFresh=!Body.ShieldLive(NowMs);
    AmountP2=FMath::Min(AmountP2,TotalCapP2-(bFresh ? 0 : Body.Resources.ShieldP2));
    if (AmountP2<=0) { return true; }
    int64 Expires=0;
    if (!LDMatchLifecycle::AddDurationMs(NowMs,DurationMs,Expires,Error)) { return false; }
    if (!LDTactical::ApplyShield(Body.Shield,Body.Resources.ShieldP2,FLDCombatShield{EffectId,SourceEntity,Expires},AmountP2,NowMs))
    { return true; }
    // The grant joins the one shield; a grant after the previous shield ended starts a new one (an earlier rune's hold on
    // the shield ended with it; ApplyRune sets its own again).
    if (bFresh) { ++Body.ShieldPoolSerial; Body.RuneShieldUntilMs=0; }
    Body.LastShieldGrantP2=AmountP2;
    ++Body.Resources.Revision;
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    LedgerShieldGranted(Body,AmountP2,GrantSource);
    return true;
}

bool ALDCombatDirector::ApplyKnockback(ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& InHit, int64 NowMs,
    bool& bApplied, FString& Error)
{
    bApplied=false;
    ALDCharacter* SourceActor=nullptr;
    FindBody(InHit.SourceBody,&SourceActor);
    const FVector From=InHit.bKnockbackFromAnchor || !SourceActor ? InHit.KnockbackAnchorCm : FootOf(*SourceActor);
    const double Yaw=SourceActor ? SourceActor->GetActorRotation().Yaw : Target.GetActorRotation().Yaw+180.;
    FVector Direction;
    if (!LDCombatMechanics::KnockbackDirection(From,FootOf(Target),Yaw,Direction))
    { Error=TEXT("A knockback has no finite direction."); return false; }
    FLDCombatHit Hit=InHit;
    if (Hit.bKnockbackPull)
    {
        // M20: toward the origin, stopping KnockbackStopCm short of it; the time shrinks with a clamped distance.
        Direction=-Direction;
        const double Room=FVector::Dist2D(From,FootOf(Target))-Hit.KnockbackStopCm;
        if (Room<=1.)
        {
            // Slingshot: a body already at the pull's stop is flung at once.
            if (Hit.FlingCm>0)
            {
                // It flies on the way it was pulled, past the caster (or the centre).
                Hit.FlingHeading=Direction;
                Flings.RemoveAll([&Body](const FLDCombatFling& Row) { return Row.Body.Victim.EntityId==Body.Victim.EntityId; });
                Flings.Add({{Body.Victim,Body.Identity},Hit,NowMs});
            }
            return true;
        }
        if (Room<Hit.KnockbackCm)
        {
            Hit.KnockbackMs=FMath::Max<int64>(1,int64(double(Hit.KnockbackMs)*Room/Hit.KnockbackCm));
            Hit.KnockbackCm=Room;
        }
    }
    // A push with no distance left (a derived push handed on with nothing to go, 2026-12-20 accelerated telemetry fault
    // "A Demo dash needs ... a positive distance") moves nothing and opens no knockback window.
    if (!FMath::IsFinite(Hit.KnockbackCm) || (Hit.KnockbackCm<=0. && Hit.KnockbackSlideCm<=0.)) { return true; }
    auto* Movement=Cast<ULDCharacterMovementComponent>(Target.GetCharacterMovement());
    if (!Movement) { Error=TEXT("Knockback requires the Demo character movement."); return false; }
    // 补一脚 (Review1-D): what the marked push had still to go along this push's heading, and what it would have left now
    // without its 滞空托举 stretch.
    double CarryLeftCm=0, CarryUnliftedLeftCm=0;
    FVector CarryHeading=FVector::ZeroVector;
    bool bJuggleCarried=Hit.bJuggleCarry && !Hit.bKnockbackPull
        && Movement->KnockbackLeftCm(double(FMath::Max<int64>(Hit.JuggleCarryLiftMs,0))/1000.,CarryLeftCm,CarryUnliftedLeftCm,
            CarryHeading);
    if (bJuggleCarried)
    {
        const double CarryAlong=FMath::Max(0.,FVector::DotProduct(CarryHeading,FVector(Direction.X,Direction.Y,0).GetSafeNormal()));
        CarryLeftCm*=CarryAlong;
        CarryUnliftedLeftCm*=CarryAlong;
        bJuggleCarried=CarryLeftCm>0;
    }
    // Crowd protection: another body's pushes and pulls diminish in a shared window and miss a steady body.
    FLDDisplacementChain Displacement=Body.Displacement;
    bool bPushShortened=false;
    if (Hit.SourceEntity!=Body.Victim.EntityId && !Hit.bKnockbackLeg)
    {
        // 扎马步: a body that cannot be moved takes no push or pull at all (no interruption either).
        if (DisplacementKeepBp(Body,NowMs)<=0)
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_STANCE t=%lld body=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
                Body.ResistUntilMs);
            // ST-01: the stance's ignored push floats "抵抗" too.
            CueBody(Body,LDObservation::EventResisted,NowMs,Hit.SourceEntity);
            return true;
        }
        // body_rebound: a push without a release (a punch, the D dash) has no ledger to know its own rebounds by; its legs keep
        // the share its first push already took and open no new link. A steady body still refuses them.
        const int64 KeepBp=Hit.bReboundLeg && !Hit.CastLedger.IsValid() ? (NowMs<Displacement.SteadyUntilMs ? 0 : 10000)
            : LDCombatControl::DiminishDisplacement(Displacement,NowMs,NowMs+FMath::Max<int64>(Hit.KnockbackMs,0),Hit.CastLedger);
        if (KeepBp<=0)
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_STEADY t=%lld body=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
                Displacement.SteadyUntilMs);
            // ST-01: a push the steady body ignored floats "抵抗" over it.
            CueBody(Body,LDObservation::EventResisted,NowMs,Hit.SourceEntity);
            return true;
        }
        if (KeepBp<10000)
        {
            Hit.KnockbackCm*=double(KeepBp)/10000.;
            Hit.KnockbackMs=FMath::Max<int64>(1,Hit.KnockbackMs*KeepBp/10000);
            bPushShortened=true;
        }
    }
    // flop: a flopping body voids another body's push.
    {
        bool bVoided=false;
        if (!TryFlop(Body,Hit,NowMs,bVoided,Error)) { return false; }
        if (bVoided) { return true; }
    }
    // 淫人王 step 2 (DUEL.Push): another contender's push on a contender is capped against its own base, then scaled by the
    // life the target has lost (this hit's damage included); its time keeps the push's speed.
    if (const FLDBrawlCombat& Duel=DuelRules(); Duel.bPush && Body.Victim.Kind==ELDVictimKind::Contender
        && Hit.SourceEntity!=Body.Victim.EntityId && !Hit.bKnockbackPull && !Hit.bKnockbackLeg && Hit.KnockbackCm>0.)
    {
        const double WasCm=Hit.KnockbackCm;
        Hit.KnockbackCm=LDCombatDuel::PushCm(Duel,Hit.KnockbackCm,Hit.DuelPushBaseCm,Body.Resources.HpP2,Body.Resources.MaxHpP2);
        Hit.KnockbackMs=FMath::Max<int64>(1,FMath::RoundToInt64(double(Hit.KnockbackMs)*Hit.KnockbackCm/WasCm));
        UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_PUSH t=%lld body=%s base=%.0f was=%.0f push=%.0f hp=%lld/%lld"),NowMs,
            *LDLog::Id(Body.Victim.EntityId),Hit.DuelPushBaseCm,WasCm,Hit.KnockbackCm,Body.Resources.HpP2,Body.Resources.MaxHpP2);
        if (!(Hit.KnockbackCm>0.) && Hit.KnockbackSlideCm<=0.) { return true; }
    }
    // 补一脚 滞空托举 (Phase 2E): a push of a host the holder's juggle rides slides its card's extend longer (the same distance,
    // slower), so a follow-up has time to land; its knockback window grows with it.
    bool bJuggleLift=false;
    int64 LiftMs=0;
    if (Hit.KnockbackSource.Kind==ELDCombatSourceKind::Learned && Hit.SourceEntity!=Body.Victim.EntityId && !Hit.bDerived
        && !Hit.bKnockbackPull && !(Hit.CastLedger && Hit.CastLedger->bAutoRecast))
    {
        if (const FLDBodyCombatState* Lifter=FindBody(Hit.SourceBody); Lifter && !Lifter->bPendingDeath)
        {
            TArray<FLDPassiveEffectRef> Lifts;
            if (!CardsOn(Lifter->AttributeProjection,ELDDemoEffectOp::Juggle,Hit.KnockbackSource,Lifts,Error)) { return false; }
            int64 ExtendMs=0;
            for (const FLDPassiveEffectRef& Ref : Lifts) { ExtendMs=FMath::Max(ExtendMs,Ref.Effect.ExtraDurationMs); }
            if (ExtendMs>0) { Hit.KnockbackMs+=ExtendMs; LiftMs=ExtendMs; bJuggleLift=true; }
        }
    }
    // The control itself (window, interruptions, order drop, spray, assists) commits through the single control path.
    FLDControlApplication App;
    App.Kind=ELDControlKind::Knockback;
    App.EffectId=Hit.EffectId;
    App.SourceEntity=Hit.SourceEntity;
    App.SourceBody=Hit.SourceBody;
    App.Source=Hit.KnockbackSource;
    App.CreditOwner=Hit.CreditOwner;
    App.DurationMs=Hit.KnockbackMs;
    if (!CommitControl(Body,App,NowMs,bApplied,Error)) { return false; }
    if (!bApplied) { return true; }
    Body.Displacement=Displacement;
    // ST-01: a push cut short by the displacement chain floats "抵抗".
    if (bPushShortened) { CueBody(Body,LDObservation::EventResisted,NowMs,Hit.SourceEntity); }
    Body.DashContact.Reset();
    // B12: a knocked-back dash is cancelled, never completed.
    Body.VoluntaryDash.Reset();
    // The same native root motion as a dash: integrated by the authority steps along the ground, stopped by blocking
    // geometry at the last legal position, never a teleport.
    // A push is blocked by bodies as well as static geometry (#198 F: C02 reads its first real block).
    // Spec §8.3: a body on an enemy's ice slides GROUND.IceDisplacementScale as far.
    double PushCm=Hit.KnockbackCm;
    // Passive displacement resistance (size): another body's pushes and pulls travel the kept share, 1 / (1 + sum) and never
    // below COMBAT.PassivePushKeepFloor (扎马步 refused them above).
    // slide_on: the body slides on along the push after it (at the push's speed, kept like the push).
    int64 PushMs=Hit.KnockbackMs;
    if (Hit.KnockbackSlideCm>0 && Hit.KnockbackCm>0)
    {
        PushMs+=int64(double(Hit.KnockbackMs)*Hit.KnockbackSlideCm/Hit.KnockbackCm);
        PushCm+=Hit.KnockbackSlideCm;
    }
    // 重装接盘 (Phase 2F): the push before and after the keep, when another body's push got through a stance.
    double HeavyFullCm=-1., HeavyKeptCm=0.;
    if (Hit.SourceEntity!=Body.Victim.EntityId && !Hit.bKnockbackLeg)
    {
        const int64 KeepBp=DisplacementKeepBp(Body,NowMs);
        const double FullCm=PushCm;
        if (KeepBp<10000) { PushCm*=double(KeepBp)/10000.; }
        if (KeepBp<=0) { CueBody(Body,LDObservation::EventResisted,NowMs,Hit.SourceEntity); }
        else { HeavyFullCm=FullCm; HeavyKeptCm=PushCm; }
    }
    if (Body.bOnEnemyIce && !Hit.bKnockbackLeg)
    {
        FLDGroundTerms Ground;
        if (!GroundTerms(Ground,Error)) { return false; }
        PushCm*=double(Ground.IceDisplacementScaleBp)/10000.;
    }
    // 空中换招再推一把: the follow-up's push starts from the slide still left and adds what its own push reaches beyond where
    // the unstretched marked push would stop, so the pair goes max(the marked push's whole slide, the unstretched marked
    // push so far + this push) and the 滞空托举 never shortens it.
    if (bJuggleCarried && PushCm>0)
    {
        const double CarriedCm=CarryLeftCm+FMath::Max(0.,PushCm-CarryUnliftedLeftCm);
        if (CarriedCm>PushCm)
        {
            PushMs=FMath::Max<int64>(1,int64(double(PushMs)*CarriedCm/PushCm));
            PushCm=CarriedCm;
        }
    }
    // Every scaling above can only shrink a positive push; one shrunk to nothing has already committed its window and moves
    // nothing (the dash refuses a zero distance).
    if (!(PushCm>0.)) { return true; }
    if (!Movement->StartDemoDash(Direction,PushCm,double(PushMs)/1000.,Error,true))
    { Error=TEXT("Knockback: ")+Error; return false; }
    // The wave's first push that moved the carrier spent its cut.
    if (HeavyFullCm>=0.) { SpendHeavyCarry(Body,*Movement,HeavyFullCm,HeavyKeptCm,NowMs); }
    // The watch covers the whole motion (a slide_on tail too, as ForcedPush's does), so a wall struck late still answers it.
    FLDCombatHit Watched=Hit;
    Watched.KnockbackCm=PushCm;
    Watched.KnockbackMs=PushMs;
    if (!WatchKnockbackImpact(Target,Body,Watched,Direction,NowMs,Error)) { return false; }
    // A replacement also cancels a landing opportunity on a roll, which does not increment KnockbackSerial.
    if (Body.JuggleLateWindowMs>0) { Body.JuggleHolder.Invalidate(); }
    if (Hit.KnockbackSource.Kind==ELDCombatSourceKind::Learned && Hit.SourceEntity!=Body.Victim.EntityId)
    {
        if (const FLDBodyCombatState* Holder=FindBody(Hit.SourceBody); Holder && !Holder->bPendingDeath)
        {
            TArray<FLDPassiveEffectRef> Juggles;
            if (!CardsOn(Holder->AttributeProjection,ELDDemoEffectOp::Juggle,Hit.KnockbackSource,Juggles,Error)) { return false; }
            const bool bEligible=!Hit.bDerived && !Hit.bDotTick && !Hit.bPeriodic && !Hit.bReflect && !Hit.bRider
                && !Hit.bAddedDamage && !Hit.bBurnTick && !Hit.bStatusSettle && !Hit.bFromShieldTrigger
                && !Hit.RecordedDamageP2.IsSet() && !(Hit.CastLedger && Hit.CastLedger->bAutoRecast);
            int64 BonusBp=0, LateBp=0;
            for (const FLDPassiveEffectRef& Ref : Juggles)
            {
                BonusBp+=Ref.Effect.RatioBp;
                LateBp+=Ref.Effect.SecondaryRatioBp;
            }
            if (BonusBp>0 && (LateBp==0 || (bEligible && Movement->IsDashing())))
            {
                Body.JuggleHolder=Holder->Victim.EntityId;
                Body.JuggleHolderBody=Holder->Identity;
                Body.JuggleFrom=Hit.KnockbackSource.DefinitionId;
                Body.JuggleCard=Juggles[0].Key;
                Body.JuggleBonusBp=BonusBp;
                Body.JuggleLateBp=LateBp;
                Body.JuggleLateWindowMs=Juggles[0].Effect.DurationMs;
                Body.bJuggleLanded=false;
                Body.JuggleKnockCm=InHit.KnockbackCm;
                Body.JuggleKnockMs=InHit.KnockbackMs;
                Body.JuggleLiftMs=LiftMs;
                Body.JuggleSerial=Body.KnockbackSerial;
                if (!LDMatchLifecycle::AddDurationMs(NowMs,PushMs,Body.JuggleUntilMs,Error)) { return false; }
                // The orange chase ring under the lifted body (LDCardFx).
                if (bJuggleLift) { ShowCardFx(Body,ELDObservedBodyHitFx::CardJuggle); }
            }
        }
    }
    // Slingshot: once the pull ends, the body is flung on (AdvanceRoutes).
    if (Hit.bKnockbackPull && Hit.FlingCm>0)
    {
        // It flies on the way it was pulled, past the caster (or the centre): the pull's direction, never back along the aim.
        Hit.FlingHeading=Direction;
        Flings.RemoveAll([&Body](const FLDCombatFling& Row) { return Row.Body.Victim.EntityId==Body.Victim.EntityId; });
        Flings.Add({{Body.Victim,Body.Identity},Hit,NowMs+PushMs});
    }
    // cm: the push as its hit asked (after the displacement chain); moved_cm/move_ms: what the body is really sent (slide,
    // passive keep and ice included); from/way: where it starts and along what.
    UE_LOG(LogLDCombat,Display,TEXT("LD_COMBAT_KNOCKBACK t=%lld victim=%s source=%s cm=%.0f ms=%lld pull=%d moved_cm=%.0f move_ms=%lld from=%s way=%s leg=%d"),
        NowMs,*Body.Victim.EntityId.ToString(),*Hit.SourceEntity.ToString(),Hit.KnockbackCm,Hit.KnockbackMs,Hit.bKnockbackPull ? 1 : 0,PushCm,PushMs,
        *FootOf(Target).ToCompactString(),*FVector(Direction.X,Direction.Y,0.).GetSafeNormal().ToCompactString(),Hit.bKnockbackLeg ? 1 : 0);
    return true;
}

bool ALDCombatDirector::StandsInOwnCreation(const FLDBodyCombatState& Body, const FVector& Foot, int64 NowMs) const
{
    const FGuid Maker=Body.Victim.EntityId;
    const auto Within=[&Foot](const FVector& Centre, double RadiusCm) { return FVector::DistSquared2D(Foot,Centre)<=RadiusCm*RadiusCm; };
    return Zones.ContainsByPredicate([&](const FLDCombatZone& Zone)
            { return Zone.SourceEntity==Maker && NowMs>=Zone.StartMs && Zone.EndMs>NowMs && Within(Zone.CentreCm,Zone.RadiusCm); })
        || GroundEffects.ContainsByPredicate([&](const FLDCombatGroundEffect& Trap)
            { return Trap.bTrap && Trap.Payload.SourceEntity==Maker && Trap.ExpiresAtMs>NowMs && Within(Trap.CentreCm,Trap.RadiusCm); })
        || Bags.ContainsByPredicate([&](const FLDCombatBag& Bag)
            { return !Bag.bEscort && Bag.HpP2>0 && Bag.Payload.SourceEntity==Maker && Bag.ExpiresAtMs>NowMs && Within(BagNearest(Bag,Foot),Bag.BlastRadiusCm); })
        // A tape is a creation too: a body standing on its line (within a capsule's width of it).
        || Tapes.ContainsByPredicate([&](const FLDCombatTape& Line)
            {
                constexpr double OnLineCm=40.;
                return Line.SourceEntity==Maker && Line.EndMs>NowMs
                    && FMath::PointDistToSegment(FVector(Foot.X,Foot.Y,0),FVector(Line.A.X,Line.A.Y,0),FVector(Line.B.X,Line.B.Y,0))<=OnLineCm;
            });
}

int64 ALDCombatDirector::DisplacementKeepBp(const FLDBodyCombatState& Body, int64 NowMs) const
{
    // 扎马步: inside its window nothing another body does moves this body (the only whole immunity).
    if (Body.ResistUntilMs>NowMs) { return 0; }
    // Passive resistance keeps 1 / (1 + sum), never below COMBAT.PassivePushKeepFloor.
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return 10000; }
    return LDCombatSourceRules::PassivePushKeepBp(PassivePushResistBp(Body),Content->Get().Parameters.Grammar.PushKeepFloorBp);
}

bool ALDCombatDirector::ExpireMechanics(FLDBodyCombatState& Body, int64 NowMs)
{
    bool Changed=Body.Knockbacks.RemoveAll([NowMs](const FLDCombatRoot& Row) { return Row.ExpiresAtMs<=NowMs; })>0;
    Changed|=Body.AttackSlows.RemoveAll([NowMs](const FLDCombatSlow& Row) { return Row.ExpiresAtMs<=NowMs; })>0;
    if (Body.DashContact && Body.DashContact->EndMs<=NowMs) { Body.DashContact.Reset(); }
    return Changed;
}

int64 ALDCombatDirector::NextMechanicsDueMs(int64 NowMs) const
{
    int64 Due=MAX_int64;
    const auto Consider=[&Due,NowMs](int64 At) { if (At>NowMs && At<Due) { Due=At; } };
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        if (Body.bPendingDeath) { continue; }
        for (const auto& Row : Body.Knockbacks) { Consider(Row.ExpiresAtMs); }
        for (const auto& Row : Body.AttackSlows) { Consider(Row.ExpiresAtMs); }
        Consider(Body.DuelStaggerUntilMs);
        Consider(Body.DuelRecoverUntilMs);
        Consider(Body.DuelActLockUntilMs);
        if (Body.DashContact) { Consider(Body.DashContact->EndMs); }
    }
    for (const FLDCombatZone& Zone : Zones)
    {
        if (Zone.Pulsed<Zone.Count) { Consider(Zone.StartMs+Zone.DelayMs+Zone.IntervalMs*Zone.Pulsed); }
        if (Zone.bSlow) { Consider(Zone.NextSlowAtMs); }
        if (Zone.BurnStacks>0 && Zone.NextBurnAtMs<Zone.EndMs) { Consider(Zone.NextBurnAtMs); }
        Consider(Zone.EndMs);
    }
    for (const FLDCombatFling& Fling : Flings) { Consider(Fling.AtMs); }
    for (const FLDCombatSecondBurst& Burst : SecondBursts) { Consider(Burst.AtMs); }
    for (const auto& Ground : GroundEffects) { Consider(Ground.ReadyAtMs); if (Ground.bTrap) { Consider(Ground.ExpiresAtMs); } }
    Consider(NextElementsDueMs(NowMs));
    Consider(NextPropDueMs(NowMs));
    return Due;
}

bool ALDCombatDirector::AdvanceMechanics(int64 NowMs, FString& Error)
{
    if (!FollowAttachedCreations(NowMs,Error)) { return false; }
    // P4-D: street prop breaks, their bursts and orbs (LDCombatEnvironment.cpp), before this boundary's hits.
    if (!AdvanceProps(NowMs,Error)) { Error=TEXT("Street props: ")+Error; return false; }
    // Ground zones: damage pulses, slow checks and burn checks.
    for (int32 Index=Zones.Num()-1; Index>=0; --Index)
    {
        FLDCombatZone& Zone=Zones[Index];
        ALDCharacter* HolderActor=nullptr;
        FLDBodyCombatState* Holder=FindBody(Zone.SourceBody,&HolderActor);
        const auto Inside=[this,&Zone,Holder](TArray<FLDCombatBodyRef>& Out, FString& InError)
        { return CollectAreaTargets(Zone.CentreCm,Zone.RadiusCm,Holder,Zone.SourceEntity,Out,InError); };
        const auto Emit=[this,&Zone](const FLDCombatBodyRef& Target)->FLDCombatHit&
        {
            FLDCombatHit& Hit=PendingHits.AddDefaulted_GetRef();
            Hit.HitId=FGuid::NewGuid();
            Hit.EffectId=Zone.EffectId;
            Hit.Target=Target;
            Hit.SourceBody=Zone.SourceBody;
            Hit.SourceEntity=Zone.SourceEntity;
            Hit.CreditOwner=Zone.CreditOwner;
            Hit.Source=Zone.Source;
            Hit.HitClass=ELDCombatHitClass::Ability;
            Hit.SourceADP2=Zone.SourceADP2;
            Hit.SourceAPP2=Zone.SourceAPP2;
            Hit.CastLedger=Zone.CastLedger;
            return Hit;
        };
        while (Zone.Pulsed<Zone.Count && Zone.StartMs+Zone.DelayMs+Zone.IntervalMs*Zone.Pulsed<=NowMs)
        {
            ++Zone.Pulsed;
            if (Zone.bDamage || Zone.bWet)
            {
                if (!EmitZonePulse(Zone,Error)) { Error=TEXT("Zone pulse: ")+Error; return false; }
            }
        }
        while (Zone.bSlow && Zone.NextSlowAtMs>0 && Zone.NextSlowAtMs<=NowMs && Zone.NextSlowAtMs<Zone.EndMs)
        {
            TArray<FLDCombatBodyRef> Targets;
            if (!Inside(Targets,Error)) { Error=TEXT("Zone slow: ")+Error; return false; }
            const FGuid CheckId=FGuid::NewGuid();
            for (const FLDCombatBodyRef& Target : Targets)
            {
                FLDCombatHit& Hit=Emit(Target);
                Hit.EffectId=CheckId;
                Hit.SlowBp=Zone.SlowBp;
                // #198: each check slows for its own duration (no linger).
                Hit.SlowDurationMs=Zone.SlowDurationMs;
                Hit.bSilent=true;
            }
            Zone.NextSlowAtMs+=Zone.SlowIntervalMs;
        }
        while (Zone.BurnStacks>0 && Zone.BurnIntervalMs>0 && Zone.NextBurnAtMs<=NowMs && Zone.NextBurnAtMs<Zone.EndMs)
        {
            TArray<FLDCombatBodyRef> Targets;
            if (!Inside(Targets,Error)) { Error=TEXT("Zone burn: ")+Error; return false; }
            const FGuid PulseId=FGuid::NewGuid();
            for (const FLDCombatBodyRef& Target : Targets)
            {
                FLDCombatHit& Hit=Emit(Target);
                Hit.EffectId=PulseId;
                Hit.BurnStacks=Zone.BurnStacks;
                Hit.ElementLevel=Zone.ElementLevel;
                Hit.ElementAPP2=Zone.ElementAPP2;
                Hit.bPeriodic=true;
                Hit.bSilent=true;
            }
            Zone.NextBurnAtMs+=Zone.BurnIntervalMs;
        }
        if (Zone.EndMs<=NowMs)
        {
            // creation_burst: the ended zone throws its release's shards from its centre.
            FLDCombatHit Ended;
            Ended.SourceBody=Zone.SourceBody;
            Ended.SourceEntity=Zone.SourceEntity;
            Ended.Source=Zone.Source;
            Ended.CastLedger=Zone.CastLedger;
            const FVector Centre=Zone.CentreCm;
            Zones.RemoveAt(Index);
            if (!CreationEnded(Ended,Centre,Error)) { return false; }
        }
    }
    return AdvanceLibrary(NowMs,Error);
}

void ALDCombatDirector::FillMechanicsTemplate(const FLDDemoAbilityValues& Values, const FVector& OriginFoot, FLDCombatHit& Template) const
{
    using namespace LDCombatMechanicsDetail;
    if (const FLDDemoEffectDefinition* Push=FindOp(Values,ELDDemoEffectOp::Knockback))
    {
        // The push leaves from the caster's foot at release.
        Template.KnockbackCm=Cm(Push->DistanceCm);
        Template.KnockbackMs=Push->DurationMs;
        Template.bKnockbackFromAnchor=true;
        Template.KnockbackAnchorCm=OriginFoot;
    }
}

bool ALDCombatDirector::ReleaseMechanics(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
    const FVector& OriginFoot, const FVector& TargetPoint, const FVector& ReleaseDirection, const FGuid& EffectId, uint64 Token,
    TSharedPtr<FLDCombatCastLedger> CastLedger, FString& Error, const FVector* FanOrigin)
{
    using namespace LDCombatMechanicsDetail;
    ILDLifeAuthority* Mode=Authority();
    if (!Mode) { Error=TEXT("Release mechanics require the current core."); return false; }
    const int64 Now=Mode->GetAuthorityNowMs();
    const FLDDemoAbilityValues& Values=Terms.Values;
    if (!bLandingDelivery && !ReleaseLibrary(Body,Source,Terms,OriginFoot,TargetPoint,ReleaseDirection,EffectId,Now,Error,
        CastLedger ? CastLedger->LineAlong : FVector::ZeroVector)) { return false; }
    // A tape is a creation of its release: it ends through the release's ledger (creation_burst).
    for (FLDCombatTape& Laid : Tapes)
    {
        if (Laid.EffectId==EffectId && !Laid.CastLedger) { Laid.CastLedger=CastLedger; }
    }
    // link_line: the release's stake stands on its ground point or its locked target's feet, at the caster's foot for every
    // other delivery; a release that also leaves a creation there (a bag, wall, trap, zone or tape) keeps the stake at its
    // caster's foot, so the line runs from the caster to it.
    if (const FLDDemoEffectDefinition* Line=FindOp(Values,ELDDemoEffectOp::LinkLine); Line && !bLandingDelivery)
    {
        // The owner's aim preview reads the same rule (FLDCombatEntryView::bStakeAtFeet).
        const bool bAtPoint=!LDCombatSourceRules::StakeAtCasterFoot(Terms.Target.Mode,Values);
        // A locked target's feet keep their own height (it may stand above or below its caster).
        const double SpotZ=Terms.Target.Mode==ELDDemoTargetMode::Unit ? TargetPoint.Z : OriginFoot.Z;
        const FVector Spot=bAtPoint ? FVector(TargetPoint.X,TargetPoint.Y,SpotZ) : OriginFoot;
        if (!PlaceStake(Body,Source,*Line,Spot,EffectId,CastLedger,Now,Error)) { return false; }
    }
    // A flight's zone waits for its landing (LandProjectile).
    if (FindOp(Values,ELDDemoEffectOp::Zone) && Terms.Target.Mode==ELDDemoTargetMode::DirectionProjectile && !bLandingDelivery) { return true; }
    TArray<FLDPassiveEffectRef> Stalls;
    if (!HostedOn(Body.AttributeProjection,ELDDemoEffectOp::DoubleStall,Source,Stalls,Error)) { return false; }
    const bool bStall=!Stalls.IsEmpty();
    const ALDCharacter* CasterActor=ActorOf(Body);
    // P1-C: every zone layer grows by the caster's 越杀越大 as its preview and public look show (ReleaseGeometryOf).
    const double ZoneGrowScale=ReleaseGeometryOf(Body,Terms).GrowScale;
    // S3: a release whose skill completed a recipe lays areas every observer sees rimmed in gold.
    bool bRecipe=false;
    if (Source.Kind==ELDCombatSourceKind::Learned && Body.Victim.Kind==ELDVictimKind::Contender && FindOp(Values,ELDDemoEffectOp::Zone))
    {
        const auto* RecipeContent=Catalog();
        const FLDCombatEntityRecord* Holder=FindRecord(Body.Victim.EntityId);
        bRecipe=RecipeContent && Holder
            && LDSkillCraft::SkillRecipe(Holder->Projection,Source.DefinitionId,RecipeContent->Get(),Terms.Target.Mode)!=nullptr;
    }
    // Every ground layer is its own zone on the one centre: the delivery's own and each distinct zone card's (its radius,
    // pulses, life and payload; LDSkillCraft::AddCopy keeps them apart).
    for (const FLDDemoEffectDefinition& LayerRow : Values.Effects)
    {
        if (LayerRow.GetOp()!=ELDDemoEffectOp::Zone) { continue; }
        const FLDDemoEffectDefinition* ZoneDef=&LayerRow;
        const auto InLayer=[&Values,ZoneDef](ELDDemoEffectOp Op)
        {
            return Values.Effects.FindByPredicate([Op,ZoneDef](const FLDDemoEffectDefinition& Row)
            { return Row.GetOp()==Op && Row.Layer==ZoneDef->Layer; });
        };
        FLDCombatZone Zone;
        Zone.EffectId=EffectId;
        // Its own observed key: a crafted release may leave an impact or a trap under the same effect id.
        Zone.ObservedKey=FGuid::NewGuid();
        Zone.CastLedger=CastLedger;
        Zone.SourceBody={Body.Victim,Body.Identity};
        Zone.SourceEntity=Body.Victim.EntityId;
        Zone.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
        Zone.Source=Source;
        Zone.bRecipe=bRecipe;
        Zone.bFollowsWall=bRecipe && FindOp(Values,ELDDemoEffectOp::Bag)!=nullptr;
        // A ground point zone sits at the requested point (its height taken from the caster's foot); a dash leaves
        // its zone at the start foot and a self cast whose hits name a self area (a crafted skill's zone) around the caster's
        // release foot. The self area is part of the test: no fixed active leaves a zone from a self area, so fixed releases
        // keep the point they always used.
        const bool bSelfAreaZone=Terms.Target.Mode==ELDDemoTargetMode::Self && FindOp(Values,ELDDemoEffectOp::SelfArea);
        // A ground point zone stays on its point even when the release also dashes its caster (a crafted forward dash).
        const bool bDashZone=FindOp(Values,ELDDemoEffectOp::Dash) && Terms.Target.Mode!=ELDDemoTargetMode::GroundPoint;
        Zone.CentreCm=bDashZone || bSelfAreaZone
            ? OriginFoot : FVector(TargetPoint.X,TargetPoint.Y,OriginFoot.Z);
        Zone.RadiusCm=LDCombatSourceRules::GrownZoneCm(*ZoneDef,ZoneGrowScale);
        Zone.StartMs=Now;
        Zone.DelayMs=ZoneDef->DelayMs;
        Zone.IntervalMs=ZoneDef->IntervalMs;
        Zone.Count=int32(ZoneDef->Count);
        if (!LDMatchLifecycle::AddDurationMs(Now,ZoneDef->DurationMs,Zone.EndMs,Error)) { return false; }
        Zone.SourceADP2=Body.AttributeProjection.Final.ADP2;
        Zone.SourceAPP2=Body.AttributeProjection.Final.APP2;
        // #198: every interval from the zone's start, each enemy inside is slowed for DurationMs.
        if (const FLDDemoEffectDefinition* Slow=InLayer(ELDDemoEffectOp::ZoneSlow))
        {
            if (Slow->IntervalMs<=0 || Slow->DurationMs<=0 || Slow->RatioBp<=0)
            {
                Error=TEXT("A zone slow needs a positive interval, duration and ratio.");
                return false;
            }
            Zone.bSlow=true;
            Zone.SlowBp=Slow->RatioBp;
            Zone.SlowIntervalMs=Slow->IntervalMs;
            Zone.SlowDurationMs=Slow->DurationMs;
            Zone.NextSlowAtMs=Now;
        }
        // The owner's element snapshot at release (burn layers, wet pulses).
        Zone.ElementLevel=GrowthLevelOf(Body);
        Zone.ElementAPP2=FMath::Max<int64>(Body.AttributeProjection.Final.APP2,0);
        // #147: burn layers on the enemies inside. #198 S08: a damaging zone's burn beats with its pulses and rides on them
        // (one element batch per pulse); a burn of another rhythm is no approved zone shape.
        if (const FLDDemoEffectDefinition* Burn=InLayer(ELDDemoEffectOp::ZoneBurn))
        {
            if (InLayer(ELDDemoEffectOp::ZoneDamage))
            {
                if (Burn->IntervalMs!=ZoneDef->IntervalMs || ZoneDef->DelayMs!=0
                    || int64(ZoneDef->Count)*ZoneDef->IntervalMs!=ZoneDef->DurationMs)
                {
                    Error=TEXT("A damaging zone's burn must beat with its pulses (same interval, no delay, pulses spanning its life).");
                    return false;
                }
                Zone.PulseBurnStacks=Burn->Count;
                        }
            else
            {
                Zone.BurnStacks=Burn->Count;
                Zone.BurnIntervalMs=Burn->IntervalMs;
                Zone.NextBurnAtMs=Now;
            }
        }
        // #198: wet on every pulse, and the owner's (and its current-match teammates') move speed inside.
        Zone.bWet=InLayer(ELDDemoEffectOp::ZoneWet)!=nullptr;
        if (const FLDDemoEffectDefinition* Damage=InLayer(ELDDemoEffectOp::ZoneDamage))
        {
            Zone.bDamage=true;
            Zone.BaseP2=Damage->BaseP2;
            Zone.ADRatioBp=Damage->ADRatioBp;
            Zone.APRatioBp=Damage->APRatioBp;
        }
        // zone_attach: the zone rides the first body that touches it; a self zone is born on its owner, who touches it first.
        Zone.bAttach=CastLedger && CastLedger->Route(ELDDemoEffectOp::ZoneAttach)!=nullptr;
        if (Zone.bAttach && Terms.Target.Mode==ELDDemoTargetMode::Self && !CastLedger->AttachTo.Victim.EntityId.IsValid())
        { CastLedger->AttachTo=Zone.SourceBody; }
        Zone.CreatedSerial=++NextAreaSerial;
        // double_stall: the zone also stands at its caster's foot (an attached zone is already one of a kind).
        if (bStall && !Zone.bAttach && CasterActor && FVector::Dist2D(Zone.CentreCm,FootOf(*CasterActor))>Zone.RadiusCm*.5)
        {
            FLDCombatZone AtFoot=Zone;
            AtFoot.ObservedKey=FGuid::NewGuid();
            AtFoot.CentreCm=FootOf(*CasterActor);
            AtFoot.CreatedSerial=++NextAreaSerial;
            Zones.Add(MoveTemp(AtFoot));
        }
        // projectile_fan on a ground release: the zone also stands at each fanned landing (GroundFanSpots, LandFanSpots).
        if (Terms.Target.Mode==ELDDemoTargetMode::GroundPoint && !Zone.bAttach && CasterActor)
        {
            TArray<FVector> Landings;
            // The fan opens by the throw against the release reach (U05 eagle stance included), as StartSkillDelivery's.
            double FanReachCm=Cm(Terms.Target.RangeCm);
            if (!CastRangeCm(Body,Terms.Target,FanReachCm,Error)) { return false; }
            const FVector& FanFrom=FanOrigin ? *FanOrigin : OriginFoot;
            GroundFanSpots(FanFrom,Zone.CentreCm,FindOp(Values,ELDDemoEffectOp::ProjectileFan),FanReachCm,Landings);
            if (!LandFanSpots(*CasterActor,Landings,nullptr,Error,&FanFrom)) { return false; }
            for (int32 Landing=1; Landing<Landings.Num(); ++Landing)
            {
                FLDCombatZone Fanned=Zone;
                Fanned.ObservedKey=FGuid::NewGuid();
                Fanned.CentreCm=Landings[Landing];
                Fanned.CreatedSerial=++NextAreaSerial;
                Zones.Add(MoveTemp(Fanned));
            }
        }
        Zones.Add(MoveTemp(Zone));
        // A caster keeps at most GROUND.MaxPerOwner zones standing (as its element grounds): past it, its oldest ones end now.
        FLDGroundTerms Ground;
        if (!GroundTerms(Ground,Error)) { return false; }
        TArray<FLDCombatZone*> Owned;
        for (FLDCombatZone& Standing : Zones) { if (Standing.SourceEntity==Body.Victim.EntityId && Standing.EndMs>Now) { Owned.Add(&Standing); } }
        if (Owned.Num()>Ground.MaxPerOwner)
        {
            Owned.Sort([](const FLDCombatZone& A, const FLDCombatZone& B) { return A.CreatedSerial<B.CreatedSerial; });
            // An ended zone pulses no more (its end still settles, creation_burst included).
            for (int32 Index=0; Index<Owned.Num()-Ground.MaxPerOwner; ++Index) { Owned[Index]->EndMs=Now; Owned[Index]->Pulsed=Owned[Index]->Count; }
        }
    }
    return true;
}

void ALDCombatDirector::AppendMechanicsStatuses(const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out) const
{
    if (const int64 KnockUntil=LDTactical::ActiveRootUntilMs(Body.Knockbacks,NowMs); KnockUntil>0)
    { Out.Add({uint8(ELDDemoStatusId::Knockback),1,KnockUntil}); }
    int64 AttackSlowUntil=0;
    for (const auto& Slow : Body.AttackSlows) { if (Slow.ExpiresAtMs>NowMs) { AttackSlowUntil=FMath::Max(AttackSlowUntil,Slow.ExpiresAtMs); } }
    if (AttackSlowUntil>0) { Out.Add({uint8(ELDDemoStatusId::AttackSlowed),1,AttackSlowUntil}); }
    // 连体婴: both ends of a daily rope show it, public, until it lets go.
    if (const FLDCombatTether* Tie=DailyTetherOf(Body); Tie && Tie->EndMs>NowMs)
    { Out.Add({uint8(ELDDemoStatusId::Tethered),1,Tie->EndMs}); }
}

const FLDCombatTether* ALDCombatDirector::DailyTetherOf(const FLDBodyCombatState& Body, FGuid* OutPartner) const
{
    const FLDCombatBodyRef Ref{Body.Victim,Body.Identity};
    for (const FLDCombatTether& Tie : Tethers)
    {
        if (!Tie.bDaily || (Tie.Caster!=Ref && Tie.Target!=Ref)) { continue; }
        if (OutPartner) { *OutPartner=(Tie.Caster==Ref ? Tie.Target : Tie.Caster).Victim.EntityId; }
        return &Tie;
    }
    return nullptr;
}
uint64 ALDCombatDirector::ReadKnockbackSerial(const FLDCombatBodyRef& Ref) const
{
    const FLDBodyCombatState* Body=FindBody(Ref);
    return Body ? Body->KnockbackSerial : 0;
}

bool ALDCombatDirector::EmitZonePulse(const FLDCombatZone& Zone, FString& Error)
{
    const FLDBodyCombatState* Holder=FindBody(Zone.SourceBody);
    TArray<FLDCombatBodyRef> Targets;
    if (!CollectAreaTargets(Zone.CentreCm,Zone.RadiusCm,Holder,Zone.SourceEntity,Targets,Error)) { return false; }
    if (Zone.bDamage)
    {
        FLDCombatHit Pulse;
        Pulse.SourceBody=Zone.SourceBody;
        Pulse.BaseP2=Zone.BaseP2;
        Pulse.ADRatioBp=Zone.ADRatioBp;
        Pulse.APRatioBp=Zone.APRatioBp;
        Pulse.PackageScaleBp=Zone.PackageScaleBp;
        LDPropHits::Circle(*GetWorld(), Zone.CentreCm, Zone.RadiusCm, Pulse);
    }
    // One owner's damaging zones of one skill overlapping a body pulse it once per interval (the first to pulse it).
    const uint32 PulseKey=HashCombine(GetTypeHash(Zone.SourceEntity),GetTypeHash(Zone.Source.DefinitionId));
    const int64 PulseAtMs=Zone.StartMs+Zone.DelayMs+Zone.IntervalMs*FMath::Max(Zone.Pulsed-1,0);
    for (const FLDCombatBodyRef& Target : Targets)
    {
        if (Zone.bDamage && Zone.IntervalMs>0)
        {
            if (FLDBodyCombatState* Struck=FindBody(Target))
            {
                int64& Last=Struck->ZonePulseAtMs.FindOrAdd(PulseKey,MIN_int64/2);
                if (PulseAtMs-Last<Zone.IntervalMs) { continue; }
                Last=PulseAtMs;
            }
        }
        FLDCombatHit& Hit=PendingHits.AddDefaulted_GetRef();
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=Zone.EffectId;
        Hit.Target=Target;
        Hit.SourceBody=Zone.SourceBody;
        Hit.SourceEntity=Zone.SourceEntity;
        Hit.CreditOwner=Zone.CreditOwner;
        Hit.Source=Zone.Source;
        Hit.HitClass=ELDCombatHitClass::Ability;
        Hit.BaseP2=Zone.BaseP2;
        Hit.ADRatioBp=Zone.ADRatioBp;
        Hit.APRatioBp=Zone.APRatioBp;
        Hit.SourceADP2=Zone.SourceADP2;
        Hit.SourceAPP2=Zone.SourceAPP2;
        Hit.bPeriodic=true;
        Hit.bDirectAbilityDamage=Zone.bDamage;
        Hit.PackageScaleBp=Zone.PackageScaleBp;
        if (Zone.bWet) { Hit.NativeElements|=LDCombatElements::Bit(ELDCombatElement::Water); }
        Hit.BurnStacks=Zone.PulseBurnStacks;
            Hit.ElementLevel=Zone.ElementLevel;
        Hit.ElementAPP2=Zone.ElementAPP2;
        Hit.SlowBp=Zone.PulseSlowBp;
        Hit.SlowDurationMs=Zone.PulseSlowMs;
        Hit.CastLedger=Zone.CastLedger;
    }
    return true;
}
