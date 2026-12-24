#include "Combat/LDCombatDirector.h"
#include "LDPropHits.h"
#include "Combat/LDCombatCues.h"
#include "Core/LDLog.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDCombatMechanics.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDSkillGrowth.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "World/LDAirdrop.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Combat/LDFlightPath.h"
#include "Engine/World.h"

namespace LDCombatEffectsDetail
{
    // projectile_carry: the contact pushes its body Left cm along the flight at the flight's speed (a longer push of the
    // skill's own wins); the push's answers, return and amps stay the skill's.
    void Carry(FLDCombatHit& Contact, const FVector& Along, const FVector& BodyFoot, double Left, double SpeedCmPerSec)
    {
        if (Contact.KnockbackCm>=Left && !Contact.bKnockbackPull) { return; }
        Contact.KnockbackCm=Left;
        Contact.KnockbackMs=FMath::Max<int64>(1,int64(Left/SpeedCmPerSec*1000.));
        Contact.bKnockbackPull=false;
        Contact.FlingCm=0;
        Contact.bKnockbackFromAnchor=true;
        Contact.KnockbackAnchorCm=BodyFoot-Along*100.;
        if (Contact.KnockbackSource.DefinitionId.IsNone()) { Contact.KnockbackSource=Contact.Source; }
    }

    // A reach trace's answer along a flight segment, shared with the owner's aim preview (LDFlightPath).
    using ESegmentSight=LDFlightPath::ESight;

    struct FAreaCandidate
    {
        FLDCombatBodyRef Body;
        FVector FootCm=FVector::ZeroVector;
    };

    struct FProjectileTarget
    {
        const ALDCharacter* Actor=nullptr;
        FLDCombatBodyRef Body;
        FVector FootCm=FVector::ZeroVector;
        double RadiusCm=0;
    };

    // Walls only (skill reach ignores heights): a wall or the end of the registered surface stops the segment.
    ESegmentSight TraceSegment(const ALDVisionDirector& Vision, const FLDWorldRevision& WorldRevision,
        const FVector& From, const FVector& To)
    {
        switch (Vision.TraceReach(From,To,WorldRevision,nullptr,true))
        {
        case ELDSightResult::Visible: return ESegmentSight::Clear;
        case ELDSightResult::Blocked:
        case ELDSightResult::InvalidPoint: return ESegmentSight::Stopped;
        default: return ESegmentSight::Fault;
        }
    }

    // Longest clear prefix (0..1) of From->To before a wall or the registered world edge.
    bool ClearPrefix(const ALDVisionDirector& Vision, const FLDWorldRevision& WorldRevision, const FVector& From,
        const FVector& To, double& OutFraction, FString& Error)
    {
        OutFraction=0;
        const ESegmentSight Whole=TraceSegment(Vision,WorldRevision,From,To);
        if (Whole==ESegmentSight::Clear) { OutFraction=1; return true; }
        if (Whole==ESegmentSight::Fault || Vision.TraceReach(From,From,WorldRevision)==ELDSightResult::InvalidPoint)
        {
            Error=TEXT("A live projectile left the registered sight world or its registration became stale.");
            return false;
        }
        // The aim preview locates the same stop with the same bisection (LDFlightPath::ClearCm).
        if (!LDFlightPath::Bisect([&Vision,&WorldRevision](const FVector& A, const FVector& B) { return TraceSegment(Vision,WorldRevision,A,B); },
            From,To,OutFraction))
        {
            Error=TEXT("Projectile terrain bisection lost its sight registration.");
            return false;
        }
        return true;
    }

    // Earliest fraction of From->To at which the moving point comes within Reach of Centre (planar).
    bool PlanarEntry(const FVector& From, const FVector& To, const FVector& Centre, double Reach, double& OutFraction)
    { return LDCombatKeywords::SegmentEntry(From,To,Centre,Reach,OutFraction); }

    // Controls one committed hit applied, for its LD_HIT line.
    constexpr uint8 KnockbackBit=1<<4;
    uint8 ControlBit(ELDControlKind Kind)
    {
        switch (Kind)
        {
        case ELDControlKind::Root: return 1;
        case ELDControlKind::Stun: return 1<<1;
        case ELDControlKind::Disarm: return 1<<2;
        case ELDControlKind::Taunt: return 1<<3;
        case ELDControlKind::Knockback: return KnockbackBit;
        case ELDControlKind::Slow: return 1<<5;
        case ELDControlKind::Silence: return 1<<6;
        default: return 0;
        }
    }
    FString ControlNames(uint8 Mask)
    {
        static const TCHAR* Names[]={TEXT("root"),TEXT("stun"),TEXT("disarm"),TEXT("taunt"),TEXT("knockback"),TEXT("slow"),TEXT("silence")};
        FString Out;
        for (int32 Bit=0; Bit<UE_ARRAY_COUNT(Names); ++Bit)
        {
            if (!(Mask&(1<<Bit))) { continue; }
            if (!Out.IsEmpty()) { Out+=TEXT("+"); }
            Out+=Names[Bit];
        }
        return Out.IsEmpty() ? FString(TEXT("-")) : Out;
    }
    // "key:bp,..." of a hit's damage factors for LD_HIT and LD_DAMAGE_FACTOR_CAPPED ("-" when none).
    FString FactorNames(const TArray<FLDDamageFactor>& Factors)
    {
        FString Out;
        for (const FLDDamageFactor& Factor : Factors)
        {
            Out+=FString::Printf(TEXT("%s%s:%lld"),Out.IsEmpty() ? TEXT("") : TEXT(","),*Factor.Key.ToString(),Factor.Bp);
        }
        return Out.IsEmpty() ? FString(TEXT("-")) : Out;
    }
    const TCHAR* HitClassName(ELDCombatHitClass Class)
    {
        switch (Class)
        {
        case ELDCombatHitClass::BasicPrimary: return TEXT("basic");
        case ELDCombatHitClass::Ability: return TEXT("ability");
        default: return TEXT("none");
        }
    }
    const TCHAR* VictimKindName(ELDVictimKind Kind) { return Kind==ELDVictimKind::CampMember ? TEXT("camp") : TEXT("contender"); }
}

bool ALDCombatDirector::ApplyHit(const FLDCombatHit& InHit, FString& Error)
{
    // Hits queue more hits; keep this one stable even when the caller passed one of PendingHits' elements.
    FLDCombatHit Hit=InHit;
    // Auto-empower: an empowered action's hit gives its caster no momentum (E1); a reaction a player's own hit sets off
    // keeps its full reaction momentum, a tick's, pulse's or settle's only EMPOWER.DerivedReaction.
    TGuardValue<FGuid> EmpowerScope(EmpowerHitCaster,IsEmpoweredHit(InHit) ? InHit.SourceEntity : EmpowerHitCaster);
    TGuardValue<bool> OwnHitScope(bOwnHitScope,!InHit.bPeriodic && !InHit.bBurnTick && !InHit.bStatusSettle
        && InHit.ReactionKind==ELDCombatReaction::None && !InHit.bReflect);
    ILDLifeAuthority* Mode=Authority();
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Mode || !Content)
    {
        Error=TEXT("A combat hit requires the current core and the approved Demo content.");
        return false;
    }
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=FindBody(Hit.Target,&Actor);
    // A retired, replaced or already lethal life cannot be hit again.
    if (!Body || !Actor || Body->bPendingDeath) { return true; }
    if (!Hit.HitId.IsValid())
    {
        Error=TEXT("A combat hit requires a unique hit identity.");
        return false;
    }
    // #198: a frozen world body or another contender's rest group is out of reach (no hit, no event).
    if (IsIsolated(Hit.SourceEntity,*Body)) { return true; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    // Protection is the target life's state at this hit, not at the time the effect was accepted.
    bool bProtected=Hit.Target.Victim.Kind==ELDVictimKind::Contender
        && Mode->IsContenderProtected(Hit.Target.Victim.EntityId);
#if WITH_DEV_AUTOMATION_TESTS
    bProtected |= Hit.Target.Victim.Kind==ELDVictimKind::Contender && Mode->IsDevInvulnerable(Hit.Target.Victim.EntityId);
#endif
    // The exact releasing life, when it still stands: geometry, heals and momentum grants read it; a dead or replaced
    // source still deals its released damage.
    ALDCharacter* SourceActor=nullptr;
    FLDBodyCombatState* Source=FindBody(Hit.SourceBody,&SourceActor);
    if (Source && (Source==Body || Source->bPendingDeath)) { Source=nullptr; SourceActor=nullptr; }
    if (Hit.bDashContactHit && !Source) { return true; }
    // flop: a flopping body voids another body's direct hit.
    {
        bool bVoided=false;
        if (!TryFlop(*Body,Hit,NowMs,bVoided,Error)) { return false; }
        if (bVoided) { return true; }
    }
    // Phase 2E: a direct hit from another contender breaks 回春's pending rest; a host's native hit takes its action cards'
    // terms (sweet spot, head-on, health lead, crowd surge) before its crit and damage resolve.
    if (!bProtected) { BreakMend(*Body,Hit,NowMs); }
    if (Source && !bProtected && IsNativeDirectHit(Hit) && Hit.SourceEntity!=Body->Victim.EntityId
        && !ApplyActionCardTerms(Hit,*Body,*Source,NowMs,Error)) { return false; }
    // A primary basic crits (its whole package), sampled once at its release; a skill hit crits only through Y09 or its own
    // stat_scale crit card, which let a native skill hit sample its own (once per HitId), before a tab defers it whole.
    if (!Hit.bCritical && Source && IsNativeDirectHit(Hit) && Hit.SourceEntity!=Body->Victim.EntityId)
    {
        TArray<FLDPassiveEffectRef> Crits;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::SkillCrit,Crits,Error)) { return false; }
        int64 ChanceBp=!Crits.IsEmpty() ? Source->AttributeProjection.Final.CritChanceBp : 0;
        for (const FLDPassiveEffectRef& Ref : Crits) { ChanceBp+=Ref.Effect.RatioBp; }
        // Both read the same crit chance: the card never counts it twice.
        ChanceBp=FMath::Max(ChanceBp,Hit.SkillCritChanceBp);
        Hit.bCritical=ChanceBp>0 && CritRandom.RandRange(0,9999)<ChanceBp;
    }
    // A primary basic settles the tabs its body ran on this one.
    if (Source && !bProtected && !Body->Tabs.IsEmpty()) { SettleTabs(Hit,*Body,NowMs); }
    // A tether ties the first body a release strikes.
    if (Source && Hit.SourceEntity!=Body->Victim.EntityId && IsNativeDirectHit(Hit) && !bProtected)
    {
        if (Hit.TetherMs>0 && (!Hit.CastLedger || !Hit.CastLedger->bTethered))
        {
            // A release that ties several bodies ties each once.
            const bool bTied=Hit.TetherCount>1 && Tethers.ContainsByPredicate([&Hit](const FLDCombatTether& Row)
            { return Row.Caster==Hit.SourceBody && Row.EffectId==Hit.EffectId && Row.Target==Hit.Target; });
            if (!bTied)
            {
                if (Hit.CastLedger) { Hit.CastLedger->bTethered=++Hit.CastLedger->Ties>=Hit.TetherCount; }
                StartTether(Hit,NowMs);
            }
        }
    }
    if (Source && !bProtected && !OnLeashedHit(*Source,Hit,NowMs,Error)) { return false; }
    const FLDProjectedAttributes& Defence=Body->AttributeProjection.Final;
    FLDKeywordTerms Keywords;
    if (!KeywordTerms(Keywords,Error)) { return false; }
    // The source's body cards on its primary basic punch (not a rider, reflection, added damage, tick or settle): hp_damage
    // adds its share of this body's health to the punch (copies add up, caps too) and bleed lays its layer.
    if (Source && !bProtected && Hit.SourceEntity!=Body->Victim.EntityId && Hit.HitClass==ELDCombatHitClass::BasicPrimary
        && !Hit.bRider && !Hit.bReflect && !Hit.bAddedDamage && !Hit.bPeriodic && !Hit.bStatusSettle && !Hit.bFromShieldTrigger)
    {
        TArray<FLDPassiveEffectRef> Gouges, Bleeds;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::HpDamage,Gouges,Error)
            || !CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::Bleed,Bleeds,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Gouges)
        {
            Hit.TargetMaxHPRatioBp+=Ref.Effect.MaxHPRatioBp;
            Hit.TargetHPRatioBp+=Ref.Effect.RatioBp;
            Hit.TargetHPCapP2+=Ref.Effect.LimitP2;
        }
        if (!Gouges.IsEmpty()) { LedgerCardTriggered(*Source,Gouges[0].Key); }
        for (const FLDPassiveEffectRef& Ref : Bleeds)
        {
            Hit.BleedBaseP2+=Ref.Effect.BaseP2;
            Hit.BleedADRatioBp+=Ref.Effect.ADRatioBp;
        }
        if (!Bleeds.IsEmpty())
        {
            Hit.BleedTicks=Bleeds[0].Effect.Count;
            Hit.BleedIntervalMs=Bleeds[0].Effect.IntervalMs;
            Hit.BleedCard=Bleeds[0].Key;
        }
    }
    // hp_damage: a share of this body's own health joins the package (capped on a body that is not a contender).
    if (Hit.TargetMaxHPRatioBp>0 || Hit.TargetHPRatioBp>0)
    {
        Hit.BaseP2+=LDSkillCraft::PercentHealthP2(Body->Resources.MaxHpP2,Body->Resources.HpP2,Hit.TargetMaxHPRatioBp,
            Hit.TargetHPRatioBp,Body->Victim.Kind==ELDVictimKind::Contender,Hit.TargetHPCapP2);
        Hit.TargetMaxHPRatioBp=0;
        Hit.TargetHPRatioBp=0;
    }
    const bool bDirectFromOther=IsNativeDirectHit(Hit) && Hit.SourceEntity!=Body->Victim.EntityId;
    // One mark for the source life and slot, even when several copies multiply the bonus.
    TOptional<FLDDamageFactor> JuggleFactor;
    const auto* Flying=Cast<ULDCharacterMovementComponent>(Actor->GetCharacterMovement());
    const bool bWithLanding=Body->JuggleLateWindowMs>0;
    const bool bInFlight=NowMs<=Body->JuggleUntilMs && Flying && Flying->IsDashing()
        && (!bWithLanding || (NowMs<Body->JuggleUntilMs && Flying->IsKnockbackMotion()));
    const bool bLanded=Body->bJuggleLanded && NowMs>Body->JuggleUntilMs && NowMs-Body->JuggleUntilMs<=Body->JuggleLateWindowMs;
    if ((bInFlight || bLanded) && Body->JuggleSerial==Body->KnockbackSerial && !Hit.RecordedDamageP2.IsSet()
        && Source && bDirectFromOther && Body->JuggleHolder==Source->Victim.EntityId
        && (!bWithLanding || (Body->JuggleHolderBody==Source->Identity && !Hit.bDotTick && !Hit.bPeriodic
            && !(Hit.CastLedger && Hit.CastLedger->bAutoRecast)))
        && Body->JuggleFrom!=Hit.Source.DefinitionId && !bProtected)
    {
        const FLDDemoAbilityDefinition *Host=nullptr, *Follow=nullptr;
        if (bWithLanding && (!Content->FindAbilityByName(Body->JuggleFrom,Host,Error)
            || !Content->FindAbilityByName(Hit.Source.DefinitionId,Follow,Error))) { return false; }
        if (!bWithLanding || LDProgression::CraftedSlot(*Host)!=LDProgression::CraftedSlot(*Follow))
        {
            JuggleFactor=FLDDamageFactor{Body->JuggleCard,bInFlight ? Body->JuggleBonusBp : Body->JuggleLateBp};
            if (bInFlight && !Hit.bKnockbackPull && Hit.KnockbackCm<Body->JuggleKnockCm)
            {
                Hit.KnockbackCm=Body->JuggleKnockCm;
                Hit.KnockbackMs=FMath::Max<int64>(Hit.KnockbackMs,Body->JuggleKnockMs);
                Hit.KnockbackSource=Hit.Source;
            }
            // The airborne push takes over the marked push's slide instead of dropping what it had still to go.
            if (bInFlight && !Hit.bKnockbackPull && Hit.KnockbackCm>0)
            {
                Hit.bJuggleCarry=true;
                Hit.JuggleCarryLiftMs=Body->JuggleLiftMs;
            }
            LedgerCardTriggered(*Source,Body->JuggleCard);
            if (!RefundJuggle(*Source,Body->JuggleFrom,NowMs,Error)) { return false; }
            Body->JuggleHolder.Invalidate();
            Body->JuggleUntilMs=0;
            // The chase ring the follow-up waited for shatters (its worn ring goes with the mark).
            ShowCardFx(*Body,ELDObservedBodyHitFx::CardJuggleBreak);
        }
    }
    const bool bRecordedDamage=Hit.RecordedDamageP2.IsSet();
    const bool bCritical=Hit.bCritical;
    FLDDamageEvaluationInput Evaluation;
    Evaluation.Definition.Emplace(bRecordedDamage ? Hit.RecordedDamageP2.GetValue() : Hit.BaseP2,
        bRecordedDamage ? 0 : Hit.ADRatioBp,bRecordedDamage ? 0 : Hit.APRatioBp,bRecordedDamage ? 0 : Hit.MaxHPRatioBp);
    Evaluation.HitClass=Hit.HitClass;
    Evaluation.bCritical=!bRecordedDamage && bCritical;
    Evaluation.CritShareBp=Hit.CritShareBp;
    Evaluation.SourceADP2=Hit.SourceADP2;
    Evaluation.SourceAPP2=Hit.SourceAPP2;
    if (Hit.MaxHPRatioBp!=0) { Evaluation.SourceMaxHPP2=Hit.SourceMaxHPP2; }
    // The #147 shared breach cuts the resistance by its stacks' flat terms.
    Evaluation.TargetResistanceP2=bRecordedDamage ? 0 : LDCombatKeywords::BreachedResistanceP2(Defence.ResistP2,Body->SharedBreach,NowMs,Keywords);
    // chase_steal: the holder's own hits ignore its layers' share of the chased body's resistance after breach (each layer its
    // copies' resist_ratio, at most all of it; no other body's hits do).
    if (!bRecordedDamage && Source && Evaluation.TargetResistanceP2.IsSet())
    {
        if (const int32 Stacks=ChaseStacksOn(*Source,*Body,NowMs); Stacks>0)
        {
            FChaseTerms Chase;
            if (!ChaseTermsOf(Source->AttributeProjection,Chase,Error)) { return false; }
            const int64 ShareBp=Chase.ResistBp>0 && Stacks>10000/Chase.ResistBp ? 10000 : FMath::Min<int64>(int64(Stacks)*Chase.ResistBp,10000);
            const int64 Resist=FMath::Max<int64>(Evaluation.TargetResistanceP2.GetValue(),0);
            const int64 IgnoredP2=Resist/10000*ShareBp+Resist%10000*ShareBp/10000;
            Evaluation.TargetResistanceP2=FMath::Max<int64>(0,Resist-IgnoredP2);
        }
    }
    Evaluation.TargetHPP2=Body->Resources.HpP2;
    const int64 ShieldBeforeP2=Body->Resources.ShieldP2;
    Evaluation.TargetShieldP2=ShieldBeforeP2;
    Evaluation.bTargetProtected=bProtected;
    // Spec §3.7: every damage factor of this hit (one multiplier per source; copies of a card add into theirs) multiplies once
    // before resistance, up to the technical cap.
    const bool bNativeDirect=IsNativeDirectHit(Hit) && Hit.SourceEntity!=Body->Victim.EntityId;
    TArray<FLDDamageFactor> Factors;
    TArray<FLDCombatSetupMark> SetupTaken;
    if (!bRecordedDamage && !HitFactors(Source,*Body,Hit,NowMs,Factors,SetupTaken,Error)) { return false; }
    if (JuggleFactor.IsSet()) { Factors.Add(JuggleFactor.GetValue()); }
    bool bFactorCapped=false;
    if (!LDTactical::DamageFactorProduct(Factors,Content->Get().Parameters.DamageFactorTechCapBp,Evaluation.DamageFactorBp,
        bFactorCapped,Error))
    {
        Error=FString::Printf(TEXT("Hit %s: %s"),*Hit.HitId.ToString(),*Error);
        return false;
    }
    if (bFactorCapped)
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_DAMAGE_FACTOR_CAPPED t=%lld src=%s via=%s victim=%s cap_bp=%lld factors=%s"),NowMs,
            *LDLog::Id(Hit.SourceEntity),*LDLog::Source(Hit.Source),*LDLog::Id(Body->Victim.EntityId),
            Content->Get().Parameters.DamageFactorTechCapBp,*LDCombatEffectsDetail::FactorNames(Factors));
    }
    Evaluation.DeliveryScaleBp=bRecordedDamage ? 10000 : Hit.DeliveryScaleBp;
    // A build card's timed self damage cut on hits from other bodies.
    if (!bRecordedDamage && Hit.SourceEntity!=Body->Victim.EntityId && Body->Branch.GuardUntilMs>NowMs && Body->Branch.GuardBp>0)
    {
        const int64 Keep=10000-Body->Branch.GuardBp;
        Evaluation.DeliveryScaleBp=Evaluation.DeliveryScaleBp/10000*Keep+Evaluation.DeliveryScaleBp%10000*Keep/10000;
    }
    // A build card's bound self vulnerability on hits from other bodies: its own multiplier, so the delivery share stays a share.
    if (!bRecordedDamage && Hit.SourceEntity!=Body->Victim.EntityId && Body->Branch.ExposedUntilMs>NowMs && Body->Branch.ExposedBp>0)
    {
        Evaluation.ExposedBp=Body->Branch.ExposedBp;
    }
    if(!bRecordedDamage && Body->MonsterGuardUntilMs>NowMs && SourceActor
        && FVector::DotProduct(Actor->GetActorForwardVector(),(FootOf(*SourceActor)-FootOf(*Actor)).GetSafeNormal2D())>0)
    {
        const FLDDemoMonsterDefinition* Monster=nullptr;
        if(!Content->FindMonsterByName(Body->MonsterId,Monster,Error)){return false;}
        Evaluation.DeliveryScaleBp=Evaluation.DeliveryScaleBp*(10000-Monster->Skill.PassiveBp)/10000;
    }
    // 淫人王 build rules: a press's further strikes on a body it already struck (another fanned flight, a flight's way back, a
    // barrage shot, a repeat) deal BUILD.FollowupShare. Pulses, riders, settles and other derived hits have their own numbers:
    // they stay whole and open nothing.
    const bool bPressStrike=!bRecordedDamage && Hit.CastLedger && Hit.CastLedger->Press.IsValid() && !Hit.bPeriodic
        && Hit.SourceEntity!=Body->Victim.EntityId && (bNativeDirect || Hit.bBarrageShot)
        && (Hit.BaseP2>0 || Hit.ADRatioBp>0 || Hit.APRatioBp>0 || Hit.MaxHPRatioBp>0);
    if (const int64 ShareBp=Content->Get().Build.FollowupShareBp; bPressStrike && ShareBp<10000
        && Hit.CastLedger->Press->Struck.Contains(Hit.Target))
    {
        Evaluation.DeliveryScaleBp=Evaluation.DeliveryScaleBp*ShareBp/10000;
    }
    Evaluation.PackageScaleBp=bRecordedDamage ? 10000 : Hit.PackageScaleBp;
    const FLDDamageEvaluationResult Evaluated=LDTactical::EvaluateDamage(Evaluation,*Content);
    if (!Evaluated.IsSuccess())
    {
        // Where the hit came from: the rule names only the broken field.
        Error=FString::Printf(TEXT("Hit %s could not be evaluated: %s: %s. src=%s via=%s class=%u effect=%s victim=%s life=%u added=%d derived=%d rider=%d periodic=%d recorded=%d"),
            *Hit.HitId.ToString(),*Evaluated.Error.Field,*Evaluated.Error.Message,*LDLog::Id(Hit.SourceEntity),*LDLog::Source(Hit.Source),
            uint32(Hit.HitClass),*LDLog::Id(Hit.EffectId),*LDLog::Id(Body->Victim.EntityId),Body->Victim.Life,Hit.bAddedDamage?1:0,
            Hit.bDerived?1:0,Hit.bRider?1:0,Hit.bPeriodic?1:0,bRecordedDamage?1:0);
        return false;
    }
    FLDDamageEvaluation Damage=Evaluated.Value.GetValue();
    if (bPressStrike) { Hit.CastLedger->Press->Struck.AddUnique(Hit.Target); }
    // Y03: during the holder's stand every hostile hit deals at most one point.
    if (Hit.SourceEntity!=Body->Victim.EntityId && Body->LastStandUntilMs>NowMs && Damage.DamageP2>100)
    {
        Damage.DamageP2=100;
        Damage.ShieldAbsorbedP2=FMath::Min<int64>(100,ShieldBeforeP2);
        Damage.ShieldMitigatedP2=Damage.ShieldAbsorbedP2;
        Damage.HPLostP2=FMath::Min<int64>(100-Damage.ShieldAbsorbedP2,Body->Resources.HpP2);
        Damage.OverkillP2=100-Damage.ShieldAbsorbedP2-Damage.HPLostP2;
        Damage.RemainingHPP2=Body->Resources.HpP2-Damage.HPLostP2;
        Damage.RemainingShieldP2=ShieldBeforeP2-Damage.ShieldAbsorbedP2;
    }
    if (!bProtected && Hit.SourceEntity!=Body->Victim.EntityId && IsNativeDirectHit(Hit) && Hit.CastLedger
        && Hit.CastLedger->Route(ELDDemoEffectOp::Tab)) { WithholdTab(Hit,*Body,NowMs,Damage.DamageP2); }
    // A bleed card's layer on a body that took the punch: its per-tick damage (base + the punch's AD share) snapshotted for
    // each of its ticks. Every layer runs its own ticks; a new layer leaves the older ones as they are (BleedMaxLayers bounds
    // the count only).
    const bool bSurvivesHit=Body->HealthAfterHit(Damage.RemainingHPP2)>0;
    if (Hit.BleedTicks>0 && Hit.BleedIntervalMs>0 && !bProtected && bSurvivesHit)
    {
        const int64 AD=FMath::Max<int64>(Hit.SourceADP2,0);
        const int64 TickP2=Hit.BleedBaseP2+(AD>0 && Hit.BleedADRatioBp>MAX_int64/AD ? 0 : AD*Hit.BleedADRatioBp/10000);
        const int64 TotalP2=TickP2>MAX_int64/FMath::Max(Hit.BleedTicks,1) ? 0 : TickP2*Hit.BleedTicks;
        const int64 ScaledP2=TotalP2/10000*Hit.DeliveryScaleBp+TotalP2%10000*Hit.DeliveryScaleBp/10000;
        if (ScaledP2>0)
        {
            if (Body->StaggerBleeds.Num()>=BleedMaxLayers) { Body->StaggerBleeds.RemoveAt(0); }
            FLDBodyCombatState::FStaggerBleed& Bleed=Body->StaggerBleeds.AddDefaulted_GetRef();
            Bleed.RemainingP2=ScaledP2;
            Bleed.TicksLeft=Hit.BleedTicks;
            Bleed.IntervalMs=Hit.BleedIntervalMs;
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Bleed.IntervalMs,Bleed.NextTickMs,Error)) { return false; }
            Bleed.SourceBody=Hit.SourceBody;
            Bleed.SourceEntity=Hit.SourceEntity;
            Bleed.CreditOwner=Hit.CreditOwner;
            Bleed.Source=Hit.Source;
            if (Source && !Hit.BleedCard.IsNone()) { LedgerCardTriggered(*Source,Hit.BleedCard); }
        }
    }
    // Every fallible read of the hit is resolved before its first write.
    const bool bControllable=!bProtected && bSurvivesHit;
    const int64 StunMs=Hit.StunDurationMs;
    // Spec §8: an effective hit lost HP or had its damage absorbed by a shield.
    const bool bEffective=Damage.HPLostP2>0 || Damage.ShieldAbsorbedP2>0;
    // Cards' elements on this hit: A16-A19 on a primary basic, K19-K24 on an effective native hit of their host skill. Derived,
    // reflected, rider, status and settle hits carry none. Each is a ledger trigger once the element batch applies it.
    struct FElementTrigger { FName Key; FLDCombatSourceRef Source; bool bFire=false; };
    TArray<FElementTrigger> ElementTriggers;
    if (Source && !Hit.bReflect && !Hit.bAddedDamage && !Hit.bBurnTick && !Hit.bFromShieldTrigger && !Hit.bRider)
    {
        if (Hit.HitClass==ELDCombatHitClass::BasicPrimary)
        {
            // A body card's element rides every basic from the second combo step on.
            TArray<FLDPassiveEffectRef> Elements;
            if (int32(Hit.ComboStep)>=2
                && !CardsOn(Source->AttributeProjection,ELDDemoEffectOp::SkillElement,{ELDCombatSourceKind::Basic,NAME_None},Elements,Error))
            { return false; }
            for (const FLDPassiveEffectRef& Ref : Elements)
            {
                if (!ApplyCardElement(Hit,Ref.Effect.Element,Ref.Effect.Count,Ref.Source,Error)) { return false; }
                ElementTriggers.Add({Ref.Key,Ref.Source,Ref.Effect.Element==ELDDemoElement::Fire});
            }
        }
        if (bEffective && IsNativeDirectHit(Hit))
        {
            TArray<FLDPassiveEffectRef> Mixed;
            if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::SkillElement,Hit.Source,Mixed,Error)) { return false; }
            for (const FLDPassiveEffectRef& Ref : Mixed)
            {
                if (!ApplyCardElement(Hit,Ref.Effect.Element,Ref.Effect.Count,Ref.Source,Error)) { return false; }
                ElementTriggers.Add({Ref.Key,Ref.Source,Ref.Effect.Element==ELDDemoElement::Fire});
            }
        }
    }
    // Spec §11.2 fridge affix: the camp's attacks chill.
    if (Source && Source->Victim.Kind==ELDVictimKind::CampMember && Source->CampAffix==ELDCampAffix::Fridge && !Hit.bReflect
        && !Hit.bBurnTick && !Hit.bStatusSettle && !Hit.bAddedDamage)
    {
        if (!ApplyCardElement(Hit,ELDDemoElement::Chill,0,FLDCombatSourceRef(),Error)) { return false; }
    }
    // #406 rest training: a body in the rest group never drops below RestHPFloorP2 (players and camp members alike), so a
    // rest hit locks no death and pays no kill, assist or drop.
    if (Body->IsolationGroup==ALDGameMode::RestIsolationGroup() && Damage.RemainingHPP2<RestHPFloorP2)
    {
        const int64 FloorP2=FMath::Min<int64>(RestHPFloorP2,Body->Resources.HpP2);
        const int64 SparedP2=FloorP2-Damage.RemainingHPP2;
        Damage.HPLostP2=FMath::Max<int64>(0,Damage.HPLostP2-SparedP2);
        Damage.OverkillP2=0;
        Damage.RemainingHPP2=FloorP2;
    }
    // 揍人续命 (Phase 2E): only a contender's third primary punch that landed heals its puncher a fixed share of its own max HP
    // (its monster share against a body that is not a contender); the damage, a crit and the first two punches heal nothing.
    int64 HealP2=0;
    if (Source && !bProtected && Hit.bLifesteal && Hit.OnHitScaleBp>0 && Hit.HitClass==ELDCombatHitClass::BasicPrimary
        && Hit.ComboStep==3 && Source->Victim.Kind==ELDVictimKind::Contender && !Hit.bReflect && !Hit.bDerived && !Hit.bRider
        && !Hit.bExtraStrike && !Hit.bAttackSpeedStrike && !Hit.bAddedDamage && Damage.DamageP2>0
        && Hit.SourceEntity!=Body->Victim.EntityId)
    {
        const int64 ShareBp=Body->Victim.Kind==ELDVictimKind::Contender ? Hit.LifestealRatioBp
            : Hit.LifestealRatioBp/10000*Hit.LifestealMonsterBp+Hit.LifestealRatioBp%10000*Hit.LifestealMonsterBp/10000;
        const int64 MaxHp=FMath::Max<int64>(Source->Resources.MaxHpP2,0);
        HealP2=MaxHp/10000*ShareBp+MaxHp%10000*ShareBp/10000;
    }

    const int64 HPBefore=Body->Resources.HpP2;
    // A practice dummy still feeds the real hit into shields, procs, cues and damage accounting.
    const int64 HPAfterP2=Body->HealthAfterHit(Damage.RemainingHPP2);
    Body->Resources.HpP2=HPAfterP2;
    Body->Resources.ShieldP2=Damage.RemainingShieldP2;
    ++Body->Resources.Revision;
    // The shield is one pool: it breaks only when this hit empties all of it.
    const bool bShieldBroken=LDCombatMechanics::ShieldBroken(ShieldBeforeP2,Damage.RemainingShieldP2,Damage.ShieldAbsorbedP2);
    // A barrier emptied by this hit ends by the same timed-status rule as an expired one.
    const FLDStatusExpiry Ended=LDTactical::ExpireTimedStatuses(Body->Roots,Body->Shield,Body->Resources.ShieldP2,NowMs);
    if (Ended.bRootsChanged || Ended.bShieldChanged || bShieldBroken) { ++Body->StateRevision; }
    // A positive mitigated hit is combat even when the barrier absorbed all of it.
    if (Damage.DamageP2>0) { MarkEngaged(*Body,NowMs); }
    // 淫人王 step 2: the release struck an enemy contender (its cast is no whiff and its recovery ends), and the first blow a
    // body takes while it stands open is a punished whiff (telemetry).
    // A skill turned 非攻击 deals no damage and still lands: what it does to him is its hit.
    if (Body->Victim.Kind==ELDVictimKind::Contender && Hit.SourceEntity!=Body->Victim.EntityId && DuelRules().AnyOn())
    {
        if (Hit.CastLedger && Source && !bProtected) { NoteDuelStrike(*Source,Hit,NowMs); }
        if (Damage.DamageP2>0 && !Body->bDuelPunished && !Hit.bPeriodic && !Hit.bBurnTick && !Hit.bDotTick && !Hit.bStatusSettle && !Hit.bRider && !Hit.bReflect
            && DuelOpenUntil(*Body,NowMs)>0)
        {
            Body->bDuelPunished=true;
            UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_PUNISH t=%lld body=%s by=%s source=%s basic=%d left_ms=%lld"),NowMs,
                *LDLog::Id(Body->Victim.EntityId),*LDLog::Id(Hit.SourceEntity),*LDLog::Source(Hit.Source),
                int32(Hit.Source.Kind==ELDCombatSourceKind::Basic),DuelOpenUntil(*Body,NowMs)-NowMs);
        }
    }
    if (Body->Victim.Kind==ELDVictimKind::Contender && Hit.CreditOwner.IsValid() && Hit.CreditOwner!=Body->Victim.EntityId)
    {
        if (ALDGameMode* Rules=Core())
        { Rules->NoteModeDamage(Hit.CreditOwner,Body->Victim.EntityId,Damage.HPLostP2+Damage.ShieldAbsorbedP2,Body->Resources.MaxHpP2); }
    }
    // #198 build safe window: hostile positive damage marks its victim and the contender credited with it (burn ticks
    // and zone pulses included); a self-inflicted hit marks nobody.
    if (Damage.DamageP2>0 && Hit.SourceEntity!=Body->Victim.EntityId)
    {
        MarkBuildUnsafe(Body->Victim.EntityId,NowMs);
        if (Hit.CreditOwner.IsValid() && Hit.CreditOwner!=Body->Victim.EntityId) { MarkBuildUnsafe(Hit.CreditOwner,NowMs); }
    }
    // Controls and slows go through the single control path (diminishing returns, interruptions, spray, assists).
    bool bControlled=false;
    uint8 ControlMask=0;
    const auto Control=[&](ELDControlKind Kind, int64 DurationMs, int64 RatioBp, bool& bOut)
    {
        FLDControlApplication App;
        App.Kind=Kind;
        App.EffectId=Hit.EffectId;
        App.SourceEntity=Hit.SourceEntity;
        App.SourceBody=Hit.SourceBody;
        App.CreditOwner=Hit.CreditOwner;
        // The exit this control belongs to (an active, a knockback's wall stun).
        App.Source=Hit.Source;
        App.DurationMs=DurationMs;
        App.RatioBp=RatioBp;
        bOut=false;
        if (!CommitControl(*Body,App,NowMs,bOut,Error)) { return false; }
        bControlled|=bOut;
        if (bOut) { ControlMask|=LDCombatEffectsDetail::ControlBit(Kind); }
        return true;
    };
    if (bControllable)
    {
        bool bApplied=false;
        if (Hit.AttackSlowBp>0 && Hit.AttackSlowMs>0)
        {
            FLDCombatSlow Slow;
            Slow.EffectId=Hit.EffectId;
            Slow.SourceEntity=Hit.SourceEntity;
            Slow.RatioBp=Hit.AttackSlowBp;
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Hit.AttackSlowMs,Slow.ExpiresAtMs,Error)) { return false; }
            if (LDTactical::ApplySlow(Body->AttackSlows,Slow,NowMs))
            {
                bControlled=true;
                ++Body->StateRevision;
                RecordAssistContribution(*Body,Hit.CreditOwner,NowMs);
            }
        }
        if (Hit.RootDurationMs>0 && !Control(ELDControlKind::Root,Hit.RootDurationMs,0,bApplied)) { return false; }
        // One release stuns each body once: its bounces, pierces, pulses and repeats deal damage but no second stun.
        int64 ReleaseStunMs=StunMs;
        if (Hit.CastLedger && ReleaseStunMs>0)
        {
            const FLDCombatBodyRef Struck{Body->Victim,Body->Identity};
            if (Hit.CastLedger->ControlStruck.Contains(Struck)) { ReleaseStunMs=0; }
            else { Hit.CastLedger->ControlStruck.Add(Struck); }
        }
        if ((Hit.DisarmDurationMs>0 && !Control(ELDControlKind::Disarm,Hit.DisarmDurationMs,0,bApplied))
            || (ReleaseStunMs>0 && !Control(ELDControlKind::Stun,ReleaseStunMs,0,bApplied))
            || (Hit.SilenceDurationMs>0 && !Control(ELDControlKind::Silence,Hit.SilenceDurationMs,0,bApplied)))
        { return false; }
        // #198: the push stops at the first blocking geometry (ApplyKnockback); a wall adds no further control.
        if (Hit.KnockbackCm>0 && Hit.KnockbackMs>0)
        {
            if (!ApplyKnockback(*Actor,*Body,Hit,NowMs,bApplied,Error)) { return false; }
            bControlled|=bApplied;
            if (bApplied) { ControlMask|=LDCombatEffectsDetail::KnockbackBit; }
        }
        if (Hit.SlowDurationMs>0 && Hit.SlowBp>0 && !Control(ELDControlKind::Slow,Hit.SlowDurationMs,Hit.SlowBp,bApplied))
        { return false; }
        // 淫人王 step 2 (DUEL.Stagger): a heavy move's hit, a third punch or a crit holds the target's walk for a beat and slows it
        // unless it is slowed already. It is no control: the next stun keeps its whole length and the dash stays free.
        if (Damage.DamageP2>0 && ShouldDuelStagger(*Body,Hit,NowMs))
        {
            const FLDBrawlCombat& Duel=DuelRules();
            Body->DuelStaggerReadyAtMs=NowMs+Duel.StaggerGapMs;
            const bool bHeld=true;
            bool bSlowed=false;
            Body->DuelStaggerUntilMs=NowMs+Duel.StaggerMs;
            ++Body->StateRevision;
            MarkViewChanged(Body->Victim.EntityId);
            if (Duel.StaggerSlowBp>0 && Duel.StaggerSlowMs>0 && LDTactical::StrongestSlowBp(Body->Slows,NowMs)<=0
                && !Control(ELDControlKind::Slow,Duel.StaggerSlowMs,Duel.StaggerSlowBp,bSlowed)) { return false; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_DUEL_STAGGER t=%lld body=%s by=%s heavy=%d third=%d crit=%d held=%d slowed=%d"),NowMs,
                *LDLog::Id(Body->Victim.EntityId),*LDLog::Id(Hit.SourceEntity),int32(Hit.bDuelHeavy),
                int32(Hit.HitClass==ELDCombatHitClass::BasicPrimary && Hit.ComboStep==3),int32(Hit.bCritical),int32(bHeld),int32(bSlowed));
        }
    }
    // #147: the shared breach and burn this hit (its payload, its card fire or its source's basic triggers) adds.
    if (bControllable && !ApplyKeywordStacks(*Body,Hit,Source,NowMs,Error)) { return false; }
    // Spec §8.1: a shocked target counts the direct damage it takes (before this hit's own elements); status damage, ticks
    // and shock strikes never count. Then the hit's element batch applies.
    if (bControllable && Damage.DamageP2>0 && !Hit.bStatusSettle && !Hit.bBurnTick && !Hit.bPeriodic
        && !Hit.bRider && !Hit.bDerived && !CountShock(*Body,FootOf(*Actor),NowMs,Error)) { return false; }
    bool bShowFrostTick = false;
    if (Hit.bPeriodic && !bProtected && Damage.DamageP2 > 0)
    {
        const bool bLiveSource = Source && !Source->bPendingDeath;
        const FLDCombatHit::FCardElementEntry* Card = bLiveSource ? Hit.FirstNonFireCardElement() : nullptr;
        bShowFrostTick = !(bLiveSource && Hit.CardBurnStacks > 0)
            && (Card ? Card->Element == ELDCombatElement::Chill : (Hit.NativeElements & LDCombatElements::Bit(ELDCombatElement::Chill)) != 0);
    }
    FLDAppliedCardElement AppliedCard;
    if (bControllable && !ApplyElements(*Body,Hit,Source,NowMs,Error,&AppliedCard)) { return false; }
    // Only the card element that took effect is a trigger: every fire card of the hit shares its one fire application; a
    // card the fixed order passed over, or one the reaction lock dropped, triggered nothing.
    if (bControllable && AppliedCard.bApplied)
    {
        for (const FElementTrigger& Card : ElementTriggers)
        {
            if (AppliedCard.bFire ? Card.bFire : (!Card.bFire && Card.Source==AppliedCard.Source)) { LedgerCardTriggered(*Source,Card.Key); }
        }
    }
    bool bSendOwnHit=false;
    ELDObservedHitLook OwnHitLook=ELDObservedHitLook::None;
    uint8 OwnHitFlags=0;
    // A hit that harmed, controlled or slowed shows its cue on the struck body.
    if (Damage.DamageP2>0 || bControlled)
    {
        // A zone's periodic slow refresh is not a visible hit.
        if (!Hit.bSilent || Damage.DamageP2>0)
        {
            Body->Cues.LastHitAtMs=NowMs;
            Body->Cues.LastHitId=Hit.HitId;
            Body->LastDummyHitP2=Body->bInfiniteDummyHealth ? Damage.HPLostP2+Damage.OverkillP2 : 0;
            Body->Cues.LastHitLook=uint8(LDCombatCues::ClassifyHit(Hit));
            Body->Cues.LastHitFlags=LDCombatCues::ClassifyImpact(bCritical,ShieldBeforeP2,Damage);
            if (bShieldBroken) { Body->Cues.LastHitFlags|=LDObservation::ShieldBroken; }
            if (Hit.bThreaded) { Body->Cues.LastHitFlags|=LDObservation::Threaded; }
            if (Body->Victim.Kind==ELDVictimKind::Contender && Hit.Source.Kind==ELDCombatSourceKind::Basic
                && Hit.HitClass==ELDCombatHitClass::BasicPrimary && Damage.HPLostP2>0
                && LDCombatCues::ConfirmsDealt(Hit,Damage.DamageP2) && !Hit.bAddedDamage && !Hit.bDerived)
            { Body->Cues.LastHitFlags|=LDObservation::BasicWound; }
        }
        MarkViewChanged(Body->Victim.EntityId);
        // Phase 2B 弹簧假人: a hit of the owner's own skill on his rest sandbag lights its ring (judged by the rest owner).
        if (Body->RestDummyOwner.IsValid() && Hit.Source.Kind==ELDCombatSourceKind::Learned)
        {
            if (ALDGameMode* DummyMode=Core()) { DummyMode->NoteRestDummyHit(Body->Victim.EntityId,NowMs); }
        }
        if (Source && LDCombatCues::ConfirmsDealt(Hit,Damage.DamageP2))
        {
            const uint8 Dealt=LDCombatCues::ClassifyDealt(bCritical,ShieldBeforeP2,Damage,
                HPBefore>0 && Body->Resources.HpP2==0);
            // One receipt per authority instant: an area release confirms its strongest hit whatever the target order.
            const bool bSupersonic=Hit.FlightTier==uint8(LDSkillCraft::EFlightTier::Supersonic);
            if (Source->Cues.LastDealtAtMs!=NowMs || LDCombatCues::DealtRank(Dealt)>LDCombatCues::DealtRank(Source->Cues.LastDealtFlags))
            {
                Source->Cues.LastDealtLook=uint8(LDCombatCues::ClassifyHit(Hit));
                Source->Cues.LastDealtFlags=Dealt;
                Source->Cues.bLastDealtSupersonic=bSupersonic || (Source->Cues.LastDealtAtMs==NowMs && Source->Cues.bLastDealtSupersonic);
            }
            else if (bSupersonic) { Source->Cues.bLastDealtSupersonic=true; }
            Source->Cues.LastDealtAtMs=NowMs;
            MarkViewChanged(Source->Victim.EntityId);
            bSendOwnHit=true;
            OwnHitLook=static_cast<ELDObservedHitLook>(Body->Cues.LastHitLook);
            OwnHitFlags=Body->Cues.LastHitFlags;
        }
        // Committed positive damage (absorbed included) is the owner's assist contribution; controls record in CommitControl.
        if (Damage.DamageP2>0) { RecordAssistContribution(*Body,Hit.CreditOwner,NowMs); }
        // Damage over time never stamps the hit receipt: its owner-only receipts let the source's client tell its own ticks
        // on a visible unit, and a struck contender's client add up the ticks it takes by source (LDCombatCues).
        if (Hit.bPeriodic || Hit.bBurnTick)
        {
            if (Source && Damage.DamageP2>0)
            {
                LDCombatCues::PushPeriodicDealt(Source->Cues,Hit.HitId);
                MarkViewChanged(Source->Victim.EntityId);
            }
            if (Damage.HPLostP2>0 && Body->Victim.Kind==ELDVictimKind::Contender)
            { LDCombatCues::PushPeriodicTaken(Body->Cues,LDCombatCues::PeriodicSourceKey(Hit.SourceEntity,Body->Identity),Damage.HPLostP2); }
        }
    }
    // ST-02: a hostile hit that respawn protection nullified shows "免疫" on the body instead of nothing.
    else if (bProtected && Hit.SourceEntity!=Body->Victim.EntityId && !Hit.bSilent && !Hit.bPeriodic)
    { CueBody(*Body,LDObservation::EventImmune,NowMs,Hit.SourceEntity); }
    // Camp retaliation consumes the committed hostile damage or control; misses and zero contact never aggro.
    if ((Damage.DamageP2>0 || bControlled) && Hit.Target.Victim.Kind==ELDVictimKind::CampMember)
    {
        FLDCombatHostileContact& Contact=PendingContacts.AddDefaulted_GetRef();
        Contact.HitId=Hit.HitId;
        Contact.VictimBody=Hit.Target;
        Contact.SourceBody=Hit.SourceBody;
        Contact.CreditOwner=Hit.CreditOwner;
        Contact.OccurredAtSeconds=Mode->GetAuthorityNowSeconds();
        Contact.bDamaging=Damage.DamageP2>0;
    }
    MarkViewChanged(Hit.Target.Victim.EntityId);
    // Spec §10.3: the open arena counts contender-on-contender damage dealt inside it.
    if (Damage.DamageP2>0 && Hit.CreditOwner.IsValid() && Body->Victim.Kind==ELDVictimKind::Contender)
    {
        if (ALDGameMode* Arena=Core())
        {
            Arena->NoteContenderDamage(Hit.CreditOwner,Body->Victim.EntityId,Damage.DamageP2);
            // 烫手山芋: a basic punch passes the bomb.
            if (Hit.Source.Kind==ELDCombatSourceKind::Basic && Hit.HitClass==ELDCombatHitClass::BasicPrimary)
            { Arena->NoteBasicContenderHit(Hit.CreditOwner,Body->Victim.EntityId); }
        }
    }
    LedgerHitCommitted(Hit,*Body,Damage);
    RecapHitCommitted(Hit,*Body,Damage,NowMs);
    // K04: a mark that amplified a positive hit is consumed (one trigger each).
    if (Source && Damage.DamageP2>0)
    {
        for (const FLDCombatSetupMark& Taken : SetupTaken)
        {
            Source->SetupMarks.RemoveAll([&Taken](const FLDCombatSetupMark& Mark)
            { return Mark.Target==Taken.Target && Mark.Serial==Taken.Serial; });
            LedgerCardTriggered(*Source,Taken.Card);
        }
    }
    // A one-time heal; the record below logs what the source actually regained.
    int64 VampHealedP2=0;
    if (Source && HealP2>0)
    {
        // Y17 is the lifesteal source.
        TOptional<FLDPassiveEffectRef> Vamp;
        if (!FindTrigger(Source->AttributeProjection,ELDDemoEffectOp::Lifesteal,Vamp,Error)) { return false; }
        FString HealError;
        HealBody(*Source,HealP2,Vamp.IsSet() ? Vamp->Source : FLDCombatSourceRef(),&VampHealedP2,FGuid(),&HealError);
        if (!HealError.IsEmpty()) { Error=MoveTemp(HealError); return false; }
        if (Vamp.IsSet() && VampHealedP2>0)
        {
            LedgerCardTriggered(*Source,Vamp->Key);
            ShowCardFx(*Source,ELDObservedBodyHitFx::CardPunchHeal);
        }
    }
    // Host playtest record of this committed hit (docs/DEVELOPMENT.md): every term the player could ask about afterwards.
    if (UE_LOG_ACTIVE(LogLDCombat,Log))
    {
        using namespace LDCombatEffectsDetail;
        const FLDCombatEntityRecord* SourceRecord=FindRecord(Hit.SourceEntity);
        const FName SourceMonster=Source ? Source->MonsterId : (SourceRecord ? SourceRecord->MonsterAtLife(Hit.SourceBody.Victim.Life) : NAME_None);
        UE_LOG(LogLDCombat,Log,TEXT("LD_HIT t=%lld src=%s src_kind=%s src_monster=%s credit=%s victim=%s victim_life=%u victim_kind=%s victim_monster=%s via=%s class=%s dmg=%s absorbed=%s drained=%s hp_lost=%s hp=%s->%s max_hp=%s shield=%s->%s factor_bp=%lld resist=%s crit=%d protected=%d periodic=%d reflect=%d added=%d controls=%s vamp=%s lethal=%d factors=%s empower=%d reaction=%s"),
            NowMs,*LDLog::Id(Hit.SourceEntity),VictimKindName(Hit.SourceBody.Victim.Kind),
            SourceMonster.IsNone() ? TEXT("-") : *SourceMonster.ToString(),*LDLog::Id(Hit.CreditOwner),
            *LDLog::Id(Body->Victim.EntityId),Body->Victim.Life,VictimKindName(Body->Victim.Kind),
            Body->MonsterId.IsNone() ? TEXT("-") : *Body->MonsterId.ToString(),*LDLog::Source(Hit.Source),HitClassName(Hit.HitClass),
            *LDLog::P2(Damage.DamageP2),
            // absorbed: the shield's share of dmg (hp_lost + absorbed <= dmg); drained: what left the pool, before resistance.
            *LDLog::P2(Damage.ShieldMitigatedP2),*LDLog::P2(Damage.ShieldAbsorbedP2),*LDLog::P2(Damage.HPLostP2),*LDLog::P2(HPBefore),
            *LDLog::P2(HPAfterP2),*LDLog::P2(Body->Resources.MaxHpP2),*LDLog::P2(ShieldBeforeP2),
            *LDLog::P2(Body->Resources.ShieldP2),Evaluation.DamageFactorBp,
            *LDLog::P2(Evaluation.TargetResistanceP2.Get(0)),
            bCritical,bProtected,Hit.bPeriodic,Hit.bReflect,Hit.bAddedDamage,*ControlNames(ControlMask),
            *LDLog::P2(VampHealedP2),HPAfterP2==0,*FactorNames(Factors),
            Hit.EmpowerSerial>0 ? Hit.EmpowerSerial : Hit.CastLedger ? Hit.CastLedger->EmpowerSerial : 0,
            // reaction: the reaction this hit is the damage of (its primary or splash), the same hits the result page counts.
            Hit.ReactionKind!=ELDCombatReaction::None ? LDCombatElements::ReactionName(Hit.ReactionKind) : TEXT("-"));
    }
    if (Source)
    {
        // Momentum income of a committed hostile hit (MOMENTUM.*): a primary basic gains by its committed interval; a
        // release's first native direct hit on each body gains MOMENTUM.SkillHit once.
        if (!bProtected && Hit.SourceEntity!=Body->Victim.EntityId && !OnMomentumHit(*Source,Hit,*Body,bNativeDirect,Error))
        { return false; }
        // Auto-empower A/B switch: a contender gains EMPOWER.DamagedPerPercent per percent of its max HP a hostile hit took.
        const FLDDemoEmpowerParameters* EmpowerP=EmpowerTerms();
        if (EmpowerP && EmpowerP->DamagedPerPercentP2>0 && !bProtected && Hit.SourceEntity!=Body->Victim.EntityId
            && Body->Victim.Kind==ELDVictimKind::Contender && Body->Resources.MaxHpP2>0 && Damage.HPLostP2>0)
        {
            GrantMomentum(*Body,Damage.HPLostP2*100/Body->Resources.MaxHpP2*EmpowerP->DamagedPerPercentP2,ELDMomentumBook::Other);
        }
        // Stat milestones of a committed hostile hit: 挨揍来劲 on the body that took it, 回本 on the one that dealt it and
        // 掏兜 on a third-step basic against a carrier (shield or not).
        if (!bProtected && Hit.SourceEntity!=Body->Victim.EntityId && !IsIsolated(Hit.SourceEntity,*Body))
        {
            DamagedMomentum(*Body,Damage.DamageP2,true,NowMs);
            if (!Hit.bReflect && !ReclaimOnDamage(*Source,Damage.HPLostP2,NowMs,Error)) { return false; }
            NotePickpocket(*Source,Hit,NowMs);
        }
        // Skill branch riders of the release on each of its native direct hits.
        if (!bProtected && bNativeDirect && Hit.CastLedger && (!Hit.CastLedger->Riders.IsEmpty() || Hit.CastLedger->HitRefundBp>0)
            && !ApplyBranchRiders(Hit,*Source,*Body,NowMs,Error)) { return false; }
        // hit_refund: one of the release's creations reaching someone is the skill hitting them too.
        if (!bProtected && Hit.bCreationContact && Hit.bDirectAbilityDamage && Hit.SourceEntity!=Body->Victim.EntityId)
        { RefundReleaseCooldown(Hit,*Source,Body,NowMs); }
    }
    if (!bProtected && !OnBranchHitTaken(Hit,*Body,Damage.DamageP2,bShieldBroken,NowMs,Error)) { return false; }
    // The re-routing cards on this committed hit (zone_attach, share_yield).
    if (!bProtected && !OnRouteHit(Hit,*Body,bNativeDirect,NowMs,Error)) { return false; }
    // Spec §6.5: the hit's damage joins its chain and its owner's strongest hit.
    if (!bProtected && Hit.SourceEntity!=Body->Victim.EntityId) { ChainDamage(Hit,*Body,Damage.DamageP2); }
    // Issue #292 P5 / #330 §5.2.8: Y06 bursts once when this hit broke the shield.
    if (!bProtected && bShieldBroken && Hit.SourceEntity!=Body->Victim.EntityId)
    {
        // An empowered guard's shield bursts as part of its empowered action (rule E1).
        if (!OnShieldBrokenCards(*Body,NowMs,Error,EmpowerSerialOfShield(*Body))) { return false; }
    }
    if (!bProtected && Source && bNativeDirect && !Hit.bDotTick
        && !OnDamageDealtCards(*Source,Hit,Damage.HPLostP2+Damage.ShieldMitigatedP2,NowMs,Error)) { return false; }
    if (!bProtected && bNativeDirect && Damage.DamageP2>0 && Body->Victim.Kind==ELDVictimKind::Contender && Hit.CreditOwner.IsValid()
        && Hit.CreditOwner!=Body->Victim.EntityId)
    {
        FLDSkillContribution* Row=Body->SkillContributions.FindByPredicate([&Hit](const FLDSkillContribution& Each)
        { return Each.Contributor==Hit.CreditOwner && Each.Skill==Hit.Source.DefinitionId; });
        if (!Row) { Row=&Body->SkillContributions.AddDefaulted_GetRef(); Row->Contributor=Hit.CreditOwner; Row->Skill=Hit.Source.DefinitionId; }
        Row->AtMs=NowMs;
    }
    // hp_paid_damage: the release's first native hit settles the health it paid as added damage, from the release's own
    // snapshot (its caster may have died since).
    if (!bProtected && IsNativeDirectHit(Hit) && Hit.SourceEntity!=Body->Victim.EntityId && Hit.CastLedger
        && Hit.CastLedger->PaidHealthDamageP2>0)
    {
        FLDCombatHit Paid;
        Paid.HitId=FGuid::NewGuid();
        Paid.EffectId=Hit.EffectId;
        Paid.Target=Hit.Target;
        Paid.SourceBody=Hit.SourceBody;
        Paid.SourceEntity=Hit.SourceEntity;
        Paid.CreditOwner=Hit.CreditOwner;
        Paid.Source=Hit.CastLedger->PaidHealthCard;
        Paid.HitClass=ELDCombatHitClass::Ability;
        Paid.BaseP2=Hit.CastLedger->PaidHealthDamageP2;
        Paid.bAddedDamage=true;
        Hit.CastLedger->PaidHealthDamageP2=0;
        PendingHits.Add(MoveTemp(Paid));
        if (Source) { LedgerCardTriggered(*Source,Hit.CastLedger->PaidHealthCard.DefinitionId); }
    }
    // Cards on this committed hit (both sides; LDCombatCards.cpp).
    if (!bProtected && !OnCardHit(Hit,*Body,Source,Damage,NowMs,Error)) { return false; }
    // Y07: hostile positive damage the holder survived may grant its shield.
    if (Damage.DamageP2>0 && Body->Resources.HpP2>0 && Hit.SourceEntity!=Body->Victim.EntityId && !OnDamaged(*Body,NowMs,Error))
    { return false; }
    if (Body->Resources.HpP2==0 && !LockDeath(*Actor,*Body,Hit,Error)) { return false; }
    // The reaction's setters hear of it only now that its hit on this body fully committed with an effect.
    if (Hit.ReactionKind!=ELDCombatReaction::None && (Damage.DamageP2>0 || bControlled)
        && !NotifyReactionAssists(Hit,Error)) { return false; }
    // 反伤: thorns returned part of a direct hit to its attacker (only a thorns reflection is bReflect); seen on that body.
    if (Hit.bReflect && !bProtected && (Damage.HPLostP2>0 || Damage.ShieldAbsorbedP2>0))
    { NoteThornReturn(Hit,*Body,*Actor,Damage.HPLostP2+Damage.ShieldAbsorbedP2); }
    if (bShowFrostTick)
    {
        if (ALDGameMode* GameMode = Core()) { GameMode->ShowBodyHitFx(Hit.Target, *Actor, ELDObservedBodyHitFx::FrostTick); }
    }
    if (bSendOwnHit)
    {
        ALDGameMode* GameMode=Core();
        if (GameMode && GameMode->Vision)
        {
            GameMode->Vision->SendVisibleHit(Hit.SourceBody,Hit.Target,Hit.HitId,NowMs,OwnHitLook,OwnHitFlags,false);
            GameMode->Vision->SendVisibleHit(Hit.Target,Hit.SourceBody,Hit.HitId,NowMs,OwnHitLook,OwnHitFlags,true);
        }
    }
    return true;
}

bool ALDCombatDirector::SnapshotOnHit(const FLDBodyCombatState& Source, int64 ScaleBp, FLDCombatHit& InOut, FString& Error) const
{
    InOut.OnHitScaleBp=FMath::Max<int64>(0,ScaleBp);
    InOut.bLifesteal=false;
    InOut.LifestealRatioBp=0;
    InOut.LifestealMonsterBp=10000;
    Error.Reset();
    if (InOut.OnHitScaleBp==0) { return true; }
    TArray<FLDPassiveEffectRef> Effects;
    if (!CollectPassiveEffects(Source.AttributeProjection,ELDDemoEffectOp::Lifesteal,Effects,Error)) { return false; }
    // 揍人续命 (Phase 2E): copies add their max-HP shares (65% for a second, CollectPassiveEffects); the monster share is the
    // smallest one.
    for (const FLDPassiveEffectRef& Ref : Effects)
    {
        InOut.bLifesteal=true;
        InOut.LifestealRatioBp+=Ref.Effect.MaxHPRatioBp;
        InOut.LifestealMonsterBp=FMath::Min(InOut.LifestealMonsterBp,Ref.Effect.SecondaryRatioBp);
    }
    return true;
}

bool ALDCombatDirector::ApplyPendingHits(int64 NowMs, FString& Error)
{
    // Hits queue more hits (reactions, settles, cards); a queued hit is one chain step deeper than the hit that queued it.
    // Spec §3.8: a step past CHAIN.MaxDepth derives nothing more; past CHAIN.MaxEffectsPerStep derived hits wait for the
    // next authority step (LD_CHAIN_GUARD).
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Pending hits require the approved Demo content."); return false; }
    const int32 MaxDepth=Content->Get().Parameters.ChainMaxDepth;
    const int32 Budget=FMath::Min(PendingHits.Num()+Content->Get().Parameters.ChainMaxEffectsPerStep,TechHitsPerStep);
    int32 Index=0;
    for (; Index<PendingHits.Num() && Index<Budget; ++Index)
    {
        const FLDCombatHit Hit=PendingHits[Index];
        const int32 Before=PendingHits.Num();
        // Spec §6.5: the hit's chain is current while it resolves; everything it derives inherits it.
        const FGuid Chain=ChainOfHit(Hit);
        {
            TGuardValue<FGuid> ChainScope(CurrentChain,Chain);
            if (!ApplyHit(Hit,Error)) { return false; }
        }
        for (int32 Derived=PendingHits.Num()-1; Derived>=Before; --Derived)
        {
            if (!PendingHits[Derived].ChainId.IsValid()) { PendingHits[Derived].ChainId=Chain; }
            PendingHits[Derived].ChainDepth=uint8(FMath::Min<int32>(FMath::Max<int32>(PendingHits[Derived].ChainDepth,Hit.ChainDepth+1),255));
            if (int32(PendingHits[Derived].ChainDepth)>MaxDepth)
            {
                UE_LOG(LogLDCombat,Warning,TEXT("LD_CHAIN_GUARD reason=Depth t=%lld src=%s via=%s depth=%u"),NowMs,
                    *LDLog::Id(PendingHits[Derived].SourceEntity),*LDLog::Source(PendingHits[Derived].Source),uint32(PendingHits[Derived].ChainDepth));
                PendingHits.RemoveAt(Derived);
            }
        }
    }
    if (Index<PendingHits.Num())
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_CHAIN_GUARD reason=Step t=%lld deferred=%d"),NowMs,PendingHits.Num()-Index);
        PendingHits.RemoveAt(0,Index);
        if (PendingHits.Num()>TechPendingHitsCap)
        {
            UE_LOG(LogLDCombat,Error,TEXT("LD_CHAIN_GUARD reason=Overflow t=%lld dropped=%d kept=%d"),NowMs,
                PendingHits.Num()-TechPendingHitsCap,TechPendingHitsCap);
            PendingHits.SetNum(TechPendingHitsCap);
        }
        return true;
    }
    PendingHits.Reset();
    return true;
}

bool ALDCombatDirector::CastRangeCm(const FLDBodyCombatState& Body, const FLDDemoTargetDefinition& Target, double& OutCm,
    FString& Error) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Cast range requires the approved Demo content."); return false; }
    if (!LDCombatSourceRules::CastRangeCm(*Content,Body.AttributeProjection,Target,OutCm)) { return false; }
    if ((Target.Mode==ELDDemoTargetMode::Unit || Target.Mode==ELDDemoTargetMode::DirectionProjectile
        || Target.Mode==ELDDemoTargetMode::DirectionLine || Target.Mode==ELDDemoTargetMode::GroundPoint)
        && (Body.bEagleStanceActive || (Authority() && IsEagleStanceActive(Body,Authority()->GetAuthorityNowMs()))))
    {
        TArray<FLDPassiveEffectRef> Eagles;
        if (CollectPassiveEffects(Body.BuildProjection,ELDDemoEffectOp::EagleStance,Eagles,Error))
        {
            for (const FLDPassiveEffectRef& Ref : Eagles)
            {
                if (Ref.Effect.DistanceCm.Denominator>0) { OutCm+=double(Ref.Effect.DistanceCm.Numerator)/double(Ref.Effect.DistanceCm.Denominator); }
            }
        }
    }
    return true;
}

double LDCombatSourceRules::FlightRangeCm(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Values, double CastReachCm)
{
    if (Mode==ELDDemoTargetMode::DirectionProjectile)
    {
        const FLDDemoEffectDefinition* Flight=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp()==ELDDemoEffectOp::Flight; });
        if (Flight && Flight->SecondaryRatioBp>0) { return CastReachCm*double(Flight->SecondaryRatioBp)/10000.; }
    }
    return CastReachCm;
}

bool LDCombatSourceRules::CastRangeCm(const FLDDemoContentSnapshot& Content, const FLDAttributeProjection& Projection,
    const FLDDemoTargetDefinition& Target, double& OutCm)
{
    const auto Cm=[](const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; };
    OutCm=Cm(Target.RangeCm);
    // A share of the extra basic-attack range above the catalog base, up to its cap.
    if (Target.AttackRangeRatioBp>0)
    {
        const double Extra=FMath::Max(0.,Cm(Projection.Final.AttackRangeCm)-Cm(Content.Get().Parameters.AttackRangeCm.Base));
        OutCm+=FMath::Min(Extra*double(Target.AttackRangeRatioBp)/10000.,Cm(Target.AttackRangeBonusCapCm));
    }
    return FMath::IsFinite(OutCm) && OutCm>0;
}

bool ALDCombatDirector::AdvanceProjectiles(FString& Error)
{
    if (Projectiles.IsEmpty()) { return true; }
    ILDLifeAuthority* Mode=Authority();
    const UWorld* CurrentWorld=GetWorld();
    const ULDMapRegistry* Registry=CurrentWorld ? CurrentWorld->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Mode || !Mode->GetVisionAuthority() || !Registry)
    {
        Error=TEXT("Projectiles require the current core, the observation owner and the registered world.");
        return false;
    }
    const FLDWorldRevision WorldRevision=Registry->Revision();
    const int64 NowMs=Mode->GetAuthorityNowMs();
    // Skill flights ignore heights: where one lands and what it meets are on the walkable ground under it, never at its launch
    // height (a flight thrown from low ground may stop on a platform).
    const auto OnGround=[Registry](const FVector& At) { return LDFlightPath::OnGround(*Registry,At); };
    const double EyeCm=LDFlightPath::EyeCm(*Registry);
    TArray<LDCombatEffectsDetail::FProjectileTarget> Targets;
    Targets.Reserve(Bodies.Num());
    for (const auto& Pair : Bodies)
    {
        const ALDCharacter* Candidate=Pair.Key.Get();
        if (!Candidate || Pair.Value.bPendingDeath) { continue; }
        LDCombatEffectsDetail::FProjectileTarget& Target=Targets.AddDefaulted_GetRef();
        Target.Actor=Candidate;
        Target.Body={Pair.Value.Victim,Pair.Value.Identity};
        Target.FootCm=FootOf(*Candidate);
        Target.RadiusCm=Candidate->GetCapsuleComponent()->GetScaledCapsuleRadius();
    }
    Targets.Sort([](const LDCombatEffectsDetail::FProjectileTarget& Left, const LDCombatEffectsDetail::FProjectileTarget& Right)
    { return Left.Body.Victim.EntityId<Right.Body.Victim.EntityId; });
    TArray<int32> Finished;
    bool bSampleShortFlight=false;
    const int32 InitialCount=Projectiles.Num();
    for (int32 Index=0; Index<InitialCount; ++Index)
    {
        if (!Projectiles.IsValidIndex(Index)) { break; }
        FLDCombatProjectile& Projectile=Projectiles[Index];
        const int64 ElapsedMs=NowMs-Projectile.AdvancedThroughMs;
        if (ElapsedMs<=0) { continue; }
        const double Remaining=Projectile.RangeCm-Projectile.TravelledCm;
        const double Travel=Projectile.SpeedCmPerSec*double(ElapsedMs)/1000.;
        const FVector2D Heading=FVector2D(Projectile.Direction.X,Projectile.Direction.Y).GetSafeNormal();
        if (!FMath::IsFinite(Travel) || !FMath::IsFinite(Remaining) || Travel<0 || !FMath::IsFinite(Projectile.RadiusCm)
            || Projectile.RadiusCm<0 || Heading.IsNearlyZero())
        {
            Error=FString::Printf(TEXT("Projectile %s has no finite flight state."),*Projectile.EffectId.ToString());
            return false;
        }
        const bool bReachesRange=Travel>=Remaining;
        const double Step=FMath::Max(0.,FMath::Min(Travel,Remaining));
        const FVector& Origin=Projectile.OriginCm;
        const FVector From(Origin.X+Heading.X*Projectile.TravelledCm,Origin.Y+Heading.Y*Projectile.TravelledCm,Origin.Z);
        const FVector To(From.X+Heading.X*Step,From.Y+Heading.Y*Step,Origin.Z);
        double ClearFraction=1;
        if (Step>0 && !LDCombatEffectsDetail::ClearPrefix(*Mode->GetVisionAuthority(),WorldRevision,From,To,ClearFraction,Error)) { return false; }
        // N4: the first enemy bag on the way stops the flight before any body behind it. A carrying flight (推土机) pushes
        // every wall and bag it reaches along with it instead, bouncy ones included (CarryEnemyBags, up to each next contact);
        // only a reflecting board still stops or turns it.
        double BagFraction=1;
        const FVector Clear=FMath::Lerp(From,To,ClearFraction);
        // The board that turned this flight last is passed until the flight has flown clear of it (it never turns the same
        // flight again while that flight still touches its face).
        if (Projectile.LastBoardKey.IsValid())
        {
            const FLDCombatBag* LastBoard=Bags.FindByPredicate([&Projectile](const FLDCombatBag& Bag) { return Bag.ObservedKey==Projectile.LastBoardKey; });
            if (!LastBoard || BagGap2D(*LastBoard,From)>Projectile.RadiusCm+1.) { Projectile.LastBoardKey.Invalidate(); }
        }
        const int32 BagStruck=FirstBagOnSegment(Projectile.SourceEntity,From,Clear,Projectile.RadiusCm,BagFraction,Projectile.EffectId,
            Projectile.bCarry,Projectile.LastBoardKey);
        const FVector Stop=BagStruck!=INDEX_NONE ? FMath::Lerp(From,Clear,BagFraction) : Clear;
        const auto CarryEnemyBags=[&](const FVector& SegmentStart, const FVector& SegmentEnd)
        {
            if (!Projectile.bCarry) { return; }
            for (FLDCombatBag& Bag : Bags)
            {
                double T=0;
                if (Bag.HpP2<=0 || Bag.bEscort || Bag.bReflect || !BagIsEnemyOf(Bag,Projectile.SourceEntity)
                    || Projectile.OwnBagsTouched.Contains(Bag.ObservedKey)
                    || BagGapToSegment(Bag,SegmentStart,SegmentEnd,T)>Projectile.RadiusCm) { continue; }
                Projectile.OwnBagsTouched.Add(Bag.ObservedKey);
                const double Left=Projectile.RangeCm-Projectile.TravelledCm-FVector::Dist2D(From,FMath::Lerp(SegmentStart,SegmentEnd,T));
                if (Left<=10.) { continue; }
                CueCreation(Bag.ObservedKey,LDObservation::CueMoved,Bag.CentreCm,NowMs);
                Bag.SlideDir=FVector(Heading.X,Heading.Y,0.);
                Bag.SlideLeftCm=Left;
                Bag.SlideFlownCm=0;
                Bag.SlidePushed.Reset(); Bag.SlideCarried.Reset();
                Bag.MovedAtMs=NowMs;
                Bag.bSlideSettles=false;
                Bag.SlideBouncesLeft=Bag.SlideBounces;
                Bag.SlideHomeCm=FVector::ZeroVector;
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_CARRIED t=%lld owner=%s by=%s cm=%.0f"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                    *LDLog::Id(Projectile.SourceEntity),Left);
            }
        };
        // M14: a pierced body does not end the flight; the search goes on past it in the same step.
        FVector SegmentFrom=From;
        bool bEnded=false;
        FVector EndAt=Stop;
        // A reflection, a wall bounce or the return turned the flight: it flies on from its new origin next step.
        bool bTurned=false;
        // projectile_return (Mechanics phase 2, PO-approved 2026-12-20): the flight turns back toward its caster once wherever
        // it stops (a body with no pierce left, a wall, a bag, a prop or the end of its reach) and strikes on the way (after a
        // body, not that body again at once); 乒乓 has its pierces again for the way back.
        const auto TurnHome=[&](const FVector& StopAt, bool bStrikeAgain) -> bool
        {
            if (!Projectile.bReturn || Projectile.bReturned) { return false; }
            ALDCharacter* Thrower=nullptr;
            const FLDBodyCombatState* ThrowerState=FindBody(Projectile.SourceBody,&Thrower);
            const FVector Home=ThrowerState && Thrower && !ThrowerState->bPendingDeath ? FootOf(*Thrower) : StopAt;
            const FVector Back(Home.X-StopAt.X,Home.Y-StopAt.Y,0.);
            if (Back.Size2D()<=1.) { return false; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLIGHT_RETURN t=%lld flight=%s owner=%s at=%s home=%s pierce=%d"),NowMs,
                *LDLog::Id(Projectile.FlightId),*LDLog::Id(Projectile.SourceEntity),*StopAt.ToCompactString(),*Home.ToCompactString(),
                Projectile.PierceAtLaunch);
            NoteFlightTurn(Projectile,ELDMechanicFx::FlightReturn,OnGround(StopAt),Back.GetSafeNormal2D(),NowMs);
            const double LaunchZ=Origin.Z;
            Projectile.bReturned=true;
            Projectile.PriorTravelCm+=Projectile.TravelledCm+FVector::Dist2D(From,StopAt);
            Projectile.OriginCm=FVector(StopAt.X,StopAt.Y,LaunchZ);
            Projectile.Direction=Back.GetSafeNormal2D();
            Projectile.TravelledCm=0;
            Projectile.RangeCm=Back.Size2D();
            if (bStrikeAgain) { Projectile.Struck.Reset(); }
            Projectile.PierceRemaining=Projectile.PierceAtLaunch;
            Projectile.AdvancedThroughMs=NowMs;
            return true;
        };
        while (true)
        {
            int32 Struck=INDEX_NONE;
            double StruckAt=0;
            for (int32 TargetIndex=0; TargetIndex<Targets.Num(); ++TargetIndex)
            {
                const LDCombatEffectsDetail::FProjectileTarget& Candidate=Targets[TargetIndex];
                double Entry=0;
                const FLDBodyCombatState* CandidateState=FindBody(Candidate.Body);
                const FGuid& CandidateId=Candidate.Body.Victim.EntityId;
                if (CandidateId==Projectile.SourceEntity || Projectile.Struck.Contains(CandidateId)
                    || (Projectile.SourceBody.Victim.Kind==ELDVictimKind::CampMember && Candidate.Body.Victim.Kind!=ELDVictimKind::Contender)
                    || !CandidateState || IsIsolated(Projectile.SourceEntity,*CandidateState)) { continue; }
                if (!LDCombatEffectsDetail::PlanarEntry(SegmentFrom,Stop,Candidate.FootCm,Projectile.RadiusCm+Candidate.RadiusCm,Entry))
                { continue; }
                if (Struck==INDEX_NONE || Entry<StruckAt)
                {
                    Struck=TargetIndex;
                    StruckAt=Entry;
                }
            }
            double PropAt = 1.;
            ALDBreakableProp* Prop=ALDBreakableProp::FirstOnSegment(*GetWorld(), SegmentFrom, Stop,
                Projectile.RadiusCm, PropAt, false, &Projectile.PropsStruck, true);
            // Rule 2: the flight passes its owner's own bags up to its next contact (or the end of the step) and moves or sets
            // off each once, in the order it meets them.
            const bool bPropFirst=Prop && (Struck==INDEX_NONE || PropAt<=StruckAt);
            const double ReachAt=bPropFirst ? PropAt : Struck!=INDEX_NONE ? StruckAt : 1.;
            CarryEnemyBags(SegmentFrom,FMath::Lerp(SegmentFrom,Stop,ReachAt));
            if (!TouchOwnBagsOnSegment(Projectile,SegmentFrom,FMath::Lerp(SegmentFrom,Stop,ReachAt),NowMs,Error)) { return false; }
            if (bPropFirst)
            {
                Projectile.PropsStruck.Add(Prop);
                const bool bStops = Prop->StopsShots();
                if (LDPropHits::CanDamage(Projectile.Payload)) { Prop->AcceptDamage(Projectile.FlightId, Projectile.Payload.DemolishBp>0, Projectile.Payload.CreditOwner); }
                if (!bStops) { continue; }
                EndAt=FMath::Lerp(SegmentFrom,Stop,PropAt);
                // A flight stopped by a prop leaves what it carries beside the prop, on the ground there.
                Projectile.LandingCm=OnGround(EndAt);
                if (TurnHome(EndAt,true)) { bTurned=true; break; }
                bEnded=true;
                break;
            }
            if (Struck==INDEX_NONE) { break; }
            // reflect_stance: a reflecting body turns the flight back as its own instead of taking it.
            if (const FLDBodyCombatState* Reflector=FindBody(Targets[Struck].Body); Reflector && Reflector->ReflectUntilMs>NowMs
                && ReflectFlight(Projectile,*Reflector,FMath::Lerp(SegmentFrom,Stop,StruckAt),NowMs))
            {
                bTurned=true;
                break;
            }
            // The first body ends the projectile unless M14 lets it go on; a protected body still stops it (or uses a
            // pierce) and evaluates to zero. The contact is the payload snapshotted at release; a pierced extra body takes
            // M14's share with the same slow and controls.
            const bool bFirstContact=Projectile.Struck.IsEmpty();
            const FVector HitAt=FMath::Lerp(SegmentFrom,Stop,StruckAt);
            FLDCombatHit Contact=Projectile.Payload;
            Contact.HitId=FGuid::NewGuid();
            Contact.Target=Targets[Struck].Body;
            if (Projectile.bSkillProjectile)
            {
                if (ALDGameMode* GameMode=Core())
                {
                    GameMode->ShowBodyHitFx(Contact.Target, *Targets[Struck].Actor, ELDObservedBodyHitFx::SkillProjectileImpact,
                        !Projectile.bCarry && Projectile.PierceRemaining == 0 ? Projectile.FlightId : FGuid());
                }
            }
#if WITH_DEV_AUTOMATION_TESTS
            if (Projectile.bSkillProjectile && FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
            {
                UE_LOG(LogLDCombat, Log, TEXT("LD_FAN_CONTACT t=%lld flight=%s victim=%s at=%s centre=%s frame=%llu"), NowMs, *Projectile.FlightId.ToString(),
                    *Contact.Target.Victim.EntityId.ToString(), *HitAt.ToString(), *Targets[Struck].Actor->GetActorLocation().ToString(), GFrameCounter);
            }
#endif
            Contact.FlightDistanceCm=Projectile.PriorTravelCm+Projectile.TravelledCm+FVector::Dist2D(From,HitAt);
            // 手感火热 (Phase 2E): the whole reach the flight had (its earlier legs and this one).
            Contact.FlightRangeCm=Projectile.PriorTravelCm+Projectile.RangeCm;
            // 势大力沉: the first body a fast flight strikes is pushed farther (a pull or a carry keeps its own distance).
            if (bFirstContact && Projectile.KineticPushBp>0 && !Projectile.bCarry && !Contact.bKnockbackPull && Contact.KnockbackCm>0)
            { Contact.KnockbackCm*=double(10000+Projectile.KineticPushBp)/10000.; }
            // A centre pull gathers on the body the flight strikes (the zone it leaves where it stops pulls toward its own centre);
            // a push drives the struck body along the flight's own travel (a bounced or reflected flight's leg too), whoever faces
            // where at impact and whether its caster still lives.
            if (Contact.bKnockbackFromAnchor)
            {
                const FVector Flying=FVector(Heading.X,Heading.Y,0.).GetSafeNormal();
                if (Contact.bKnockbackPull) { Contact.KnockbackAnchorCm=Targets[Struck].FootCm; }
                else if (!Flying.IsNearlyZero()) { Contact.KnockbackAnchorCm=Targets[Struck].FootCm-Flying*100.; }
            }
            // projectile_carry: the struck body is pushed along the flight for the reach it has left.
            if (Projectile.bCarry)
            {
                const FVector Along=FVector(Heading.X,Heading.Y,0.).GetSafeNormal();
                const double Left=Projectile.RangeCm-Projectile.TravelledCm-FVector::Dist2D(From,HitAt);
                if (Left>10. && !Along.IsNearlyZero() && Projectile.SpeedCmPerSec>0)
                {
                    LDCombatEffectsDetail::Carry(Contact,Along,Targets[Struck].FootCm,Left,Projectile.SpeedCmPerSec);
                }
            }
            if (!bFirstContact && !Projectile.bCarry)
            {
                const int64 Scale=Contact.DeliveryScaleBp, Bp=Projectile.PierceScaleBp;
                Contact.DeliveryScaleBp=Scale/10000*Bp+Scale%10000*Bp/10000;
                // An empowered flying punch: the bodies past the first take added damage, as its cone would.
                if (Projectile.bEmpowerPunch)
                {
                    Contact.ComboStep=0;
                    Contact.bExtraStrike=true;
                    Contact.bAddedDamage=true;
                    Contact.OnHitScaleBp=0;
                    Contact.bLifesteal=false;
                }
            }
            PendingHits.Add(Contact);
            // A05: the flying basic's strikes and riders on its aimed target land on the body it struck; hits aimed at other
            // bodies (an A07 sweep and its riders) keep their own targets and land once, with the first contact.
            for (const FLDCombatHit& Rider : Projectile.Riders)
            {
                const bool bOnPrimary=Rider.Target==Projectile.Payload.Target;
                if ((!bOnPrimary || Rider.bPrimaryOnly) && !bFirstContact) { continue; }
                FLDCombatHit Landed=Rider;
                Landed.HitId=FGuid::NewGuid();
                if (bOnPrimary) { Landed.Target=Targets[Struck].Body; }
                PendingHits.Add(MoveTemp(Landed));
            }
            // A08 on a flying third basic: the free Q goes toward the first body the flight struck, in the basic's chain.
            if (bFirstContact && Projectile.bComboCast)
            {
                if (FLDBodyCombatState* Holder=FindBody(Projectile.SourceBody); Holder && !Holder->bPendingDeath)
                {
                    TGuardValue<FGuid> ChainScope(CurrentChain,EffectChains.FindRef(Projectile.EffectId));
                    if (!QueueComboCast(*Holder,Projectile.ComboBasic,Contact,NowMs,Error)) { return false; }
                }
            }
            // A crafted flight's bounce starts from the first body it strikes.
            if (bFirstContact && Projectile.Bounce.IsSet()
                && !StartChain(Contact,Targets[Struck].Body,Targets[Struck].FootCm,*Projectile.Bounce,NowMs,Error)) { return false; }
            Projectile.Struck.Add(Targets[Struck].Body.Victim.EntityId);
            Projectile.bStruckAny=true;
            const FVector At=FMath::Lerp(SegmentFrom,Stop,StruckAt);
            Projectile.LandingCm=OnGround(At);
            if (Projectile.bCarry)
            {
                SegmentFrom=At;
                continue;
            }
            if (Projectile.PierceRemaining>0)
            {
                --Projectile.PierceRemaining;
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PROJECTILE_PIERCE t=%lld owner=%s exit=%s left=%d"),NowMs,
                    *LDLog::Id(Projectile.SourceEntity),*LDLog::Source(Projectile.Source),Projectile.PierceRemaining);
                SegmentFrom=At;
                continue;
            }
            EndAt=At;
            if (TurnHome(At,false)) { bTurned=true; break; }
            bEnded=true;
            break;
        }
#if WITH_DEV_AUTOMATION_TESTS
        if (Projectile.bSkillProjectile && FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
        {
            UE_LOG(LogLDCombat, Log, TEXT("LD_FAN_STEP t=%lld dt=%lld flight=%s from=%s to=%s ended=%d"),
                NowMs, ElapsedMs, *Projectile.FlightId.ToString(), *From.ToString(), *(bEnded ? EndAt : Stop).ToString(), int32(bEnded));
        }
#endif
        if (bTurned) { Projectile.AdvancedThroughMs=NowMs; continue; }
        if (bEnded)
        {
            Finished.Add(Index);
            continue;
        }
        // A reflecting bag (a board) turns the flight about its face (Mechanics phase 2: a mirror, not straight back): an enemy's
        // flight as the board's owner's, the owner's own flight as still its own. The flight passes that board until it is clear.
        if (BagStruck!=INDEX_NONE && Bags.IsValidIndex(BagStruck) && Bags[BagStruck].bReflect)
        {
            const FLDCombatBag& Board=Bags[BagStruck];
            const FGuid BoardKey=Board.ObservedKey;
            const FLDBodyCombatState* BagOwner=FindBody(Board.Payload.SourceBody);
            if (BagOwner && ReflectFlight(Projectile,*BagOwner,Stop,NowMs,FVector(-Board.Along.Y,Board.Along.X,0.)))
            {
                Projectile.LastBoardKey=BoardKey;
                Projectile.AdvancedThroughMs=NowMs;
                continue;
            }
        }
        // wall_bounce on a bag: the flight turns off the face it struck, whoever threw it, for the reach it has left. Mechanics
        // phase 2: a flight with bounces left turns off any standing wall too (its owner's own, or an enemy's), spending one.
        const bool bWallBag=BagStruck!=INDEX_NONE && Bags.IsValidIndex(BagStruck) && Bags[BagStruck].HalfLengthCm>0 && !Bags[BagStruck].bStake;
        if (BagStruck!=INDEX_NONE && Bags.IsValidIndex(BagStruck) && Bags[BagStruck].HpP2>0
            && (Bags[BagStruck].bBouncy || (bWallBag && Projectile.WallBounces>0)))
        {
            const FVector In(Heading.X,Heading.Y,0.);
            const FVector Normal=BagFaceNormal(Bags[BagStruck],Stop,In);
            const FVector Out=(In-2.*FVector::DotProduct(In,Normal)*Normal).GetSafeNormal2D();
            const double Flown=FVector::Dist2D(From,Stop);
            const double Left=FMath::Max(0.,Projectile.RangeCm-Projectile.TravelledCm-Flown);
            CueCreation(Bags[BagStruck].ObservedKey,LDObservation::CueRebound,Stop,NowMs);
            UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_FLIGHT_REBOUND t=%lld owner=%s flight=%s"),NowMs,*LDLog::Id(Bags[BagStruck].Payload.SourceEntity),
                *LDLog::Id(Projectile.SourceEntity));
            if (!Bags[BagStruck].bBouncy)
            {
                --Projectile.WallBounces;
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLIGHT_BOUNCE t=%lld flight=%s owner=%s at=%s out=%s left_cm=%.0f bounces=%d wall=%s"),NowMs,
                    *LDLog::Id(Projectile.FlightId),*LDLog::Id(Projectile.SourceEntity),*Stop.ToCompactString(),*Out.ToCompactString(),Left,
                    Projectile.WallBounces,*LDLog::Id(Bags[BagStruck].Payload.SourceEntity));
                NoteFlightTurn(Projectile,ELDMechanicFx::FlightBounce,OnGround(Stop),Out.IsNearlyZero() ? -In : Out,NowMs);
            }
            if (Left>0 && !Out.IsNearlyZero())
            {
                Projectile.PriorTravelCm+=Projectile.TravelledCm+Flown;
                Projectile.OriginCm=FVector(Stop.X,Stop.Y,Origin.Z);
                Projectile.Direction=Out;
                Projectile.TravelledCm=0;
                Projectile.RangeCm=Left;
                Projectile.AdvancedThroughMs=NowMs;
                continue;
            }
        }
        // Its owner's own bouncy bag that this flight just set off no longer stands: the flight flies on through (its own wall
        // stops it, and so does its own board once the flight has no reflection left).
        if (BagStruck!=INDEX_NONE && Bags.IsValidIndex(BagStruck) && !bWallBag && !Bags[BagStruck].bReflect
            && !BagIsEnemyOf(Bags[BagStruck],Projectile.SourceEntity))
        {
            Projectile.TravelledCm+=FVector::Dist2D(From,Stop);
            Projectile.AdvancedThroughMs=NowMs;
            continue;
        }
        // wall_bounce: blocking geometry mirrors the flight on the wall (its normal from a world trace; straight back when
        // the trace finds none) for the reach it has left.
        if (BagStruck==INDEX_NONE && ClearFraction<1 && Projectile.WallBounces>0)
        {
            const FVector In(Heading.X,Heading.Y,0.);
            // The wall that stopped the flight stood at eye height over the ground there (TraceReach), not at its launch height.
            // The aim preview mirrors its legs with the same two steps (LDFlightPath).
            const FVector Out=LDFlightPath::WallBounce(In,LDFlightPath::StaticWallNormal(*GetWorld(),OnGround(Stop),EyeCm,In));
            --Projectile.WallBounces;
            const double Flown=FVector::Dist2D(From,Stop);
            const double Left=FMath::Max(0.,Projectile.RangeCm-Projectile.TravelledCm-Flown);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLIGHT_BOUNCE t=%lld flight=%s owner=%s at=%s out=%s left_cm=%.0f bounces=%d"),NowMs,
                *LDLog::Id(Projectile.FlightId),*LDLog::Id(Projectile.SourceEntity),*Stop.ToCompactString(),*Out.ToCompactString(),Left,
                Projectile.WallBounces);
            NoteFlightTurn(Projectile,ELDMechanicFx::FlightBounce,OnGround(Stop),Out.IsNearlyZero() ? -In : Out,NowMs);
            if (Left>0)
            {
                Projectile.PriorTravelCm+=Projectile.TravelledCm+Flown;
                Projectile.OriginCm=FVector(Stop.X,Stop.Y,Origin.Z)-In*2.;
                Projectile.Direction=Out;
                Projectile.TravelledCm=0;
                Projectile.RangeCm=Left;
                Projectile.AdvancedThroughMs=NowMs;
                continue;
            }
        }
        // projectile_return: wherever the flight stops (the end of its reach, a wall, a bag) it turns back toward its caster once
        // and strikes again in full; an enemy bag it stopped at takes the hit first.
        if ((BagStruck!=INDEX_NONE || ClearFraction<1 || bReachesRange) && Projectile.bReturn && !Projectile.bReturned)
        {
            const bool bEnemyBag=BagStruck!=INDEX_NONE && Bags.IsValidIndex(BagStruck) && BagIsEnemyOf(Bags[BagStruck],Projectile.SourceEntity);
            if (bEnemyBag) { DamageBag(Bags[BagStruck],Projectile.Payload,NowMs); }
            if (TurnHome(Stop,true)) { continue; }
            if (bEnemyBag) { Projectile.LandingCm=OnGround(Stop); Finished.Add(Index); continue; }
        }
        if (BagStruck!=INDEX_NONE || ClearFraction<1 || bReachesRange) { Projectile.LandingCm=OnGround(Stop); }
        if (BagStruck!=INDEX_NONE)
        {
            const FLDCombatProjectile FinishedCopy=Projectiles[Index];
            // Its owner's own wall stops it unharmed.
            if (Bags.IsValidIndex(BagStruck) && BagIsEnemyOf(Bags[BagStruck],FinishedCopy.SourceEntity)) { DamageBag(Bags[BagStruck],FinishedCopy.Payload,NowMs); }
            Finished.Add(Index);
            continue;
        }
#if WITH_DEV_AUTOMATION_TESTS
        if ((ClearFraction<1 || bReachesRange) && Projectile.bSkillProjectile && FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
        {
            UE_LOG(LogLDCombat, Log, TEXT("LD_FAN_END t=%lld flight=%s clear=%.3f at=%s flown=%.2f"), NowMs, *Projectile.FlightId.ToString(), ClearFraction, *Stop.ToString(), Projectile.TravelledCm+FVector::Dist2D(From,Stop));
        }
#endif
        if (ClearFraction<1 || bReachesRange)
        {
            if (ClearFraction>=1 && Projectile.bReturned && !CatchReturnedFlight(Projectile,Stop,NowMs,Error)) { return false; }
            Finished.Add(Index);
            continue;
        }
        Projectile.TravelledCm+=Step;
        Projectile.AdvancedThroughMs=NowMs;
        // A short shot may otherwise be gone before any observer sees its first movement.
        bSampleShortFlight |= Projectile.bSkillProjectile && Step>0.
            && Projectile.RangeCm*1000. <= Projectile.SpeedCmPerSec*ALDVisionDirector::SamplePeriodMs;
    }
    if (bSampleShortFlight) { Mode->GetVisionAuthority()->RequestSkillFlightSample(NowMs); }
    TArray<FLDCombatProjectile> Landed;
    for (const int32 Position : Finished) { if (Projectiles[Position].Landing) { Landed.Add(Projectiles[Position]); } }
    for (int32 Position=Finished.Num()-1; Position>=0; --Position) { Projectiles.RemoveAt(Finished[Position]); }
    for (const FLDCombatProjectile& Flight : Landed) { if (!LandProjectile(Flight,NowMs,Error)) { return false; } }
    return true;
}

bool ALDCombatDirector::ReflectFlight(FLDCombatProjectile& Flight, const FLDBodyCombatState& Reflector, const FVector& At, int64 NowMs,
    const FVector& Mirror)
{
    // Mechanics phase 2: its owner's own board (a Mirror) turns its owner's flight too; a stance turns only another's.
    const bool bOwnTurn=Reflector.Victim.EntityId==Flight.SourceEntity;
    if (Flight.Reflections>=MaxFlightReflections || Reflector.bPendingDeath || (bOwnTurn && Mirror.IsNearlyZero())) { return false; }
    ++Flight.Reflections;
    const FGuid FirstOwner=Flight.SourceEntity;
    // An own flight turned by its own board stays its owner's whole (like a wall bounce): the same payload, credit, riders,
    // landing and pierces, and the bodies it already struck stay struck; it never strikes its owner (AdvanceProjectiles skips
    // the source body).
    if (!bOwnTurn)
    {
        const FLDCombatBodyRef Taker{Reflector.Victim,Reflector.Identity};
        const FGuid Credit=Reflector.Victim.Kind==ELDVictimKind::Contender ? Reflector.Victim.EntityId : FGuid();
        Flight.SourceBody=Taker;
        Flight.SourceEntity=Reflector.Victim.EntityId;
        Flight.CreditOwner=Credit;
        FLDCombatHit& Payload=Flight.Payload;
        Payload.SourceBody=Taker;
        Payload.SourceEntity=Reflector.Victim.EntityId;
        Payload.CreditOwner=Credit;
        // The release's snapshot at ReflectKeepBp, a derived step of the reflector's chain; the reflector paid nothing, so it
        // takes no refund, and the first caster's once-per-release terms (its ledger) stay with that release.
        Payload.DeliveryScaleBp=Payload.DeliveryScaleBp/10000*ReflectKeepBp+Payload.DeliveryScaleBp%10000*ReflectKeepBp/10000;
        Payload.CastLedger.Reset();
        if (Payload.ChainDepth<MAX_uint8) { ++Payload.ChainDepth; }
        Flight.Landing.Reset();
        Flight.Bounce.Reset();
        Flight.Riders.Reset();
        Flight.bComboCast=false;
        Flight.PierceRemaining=0;
        // It can strike its first caster; it flies straight back for its whole reach.
        Flight.Struck.Reset();
    }
    const FVector Heading=FVector(Flight.Direction.X,Flight.Direction.Y,0.).GetSafeNormal2D();
    // A board turns it about its face (a mirror); a stance straight back.
    const FVector Face=FVector(Mirror.X,Mirror.Y,0.).GetSafeNormal2D();
    // A flight meeting the board end on (|cos| between its heading and the face normal under COMBAT.BoardEdgeOnRatio) strikes
    // its edge and goes straight back.
    const FLDDemoContentSnapshot* EdgeContent=Catalog();
    const double EdgeOn=EdgeContent ? double(EdgeContent->Get().Parameters.Grammar.BoardEdgeOnBp)/10000. : .2;
    const FVector Turned=LDFlightPath::BoardTurn(Heading,Face,EdgeOn);
    Flight.PriorTravelCm+=Flight.TravelledCm+FVector::Dist2D(Flight.OriginCm+Heading*Flight.TravelledCm,At);
    Flight.OriginCm=FVector(At.X,At.Y,Flight.OriginCm.Z);
    Flight.Direction=Turned;
    Flight.TravelledCm=0;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_REFLECT t=%lld from=%s by=%s count=%d at=%s flight=%s out=%s"),NowMs,*LDLog::Id(FirstOwner),
        *LDLog::Id(Reflector.Victim.EntityId),Flight.Reflections,*At.ToCompactString(),*LDLog::Id(Flight.FlightId),*Turned.ToCompactString());
    NoteFlightTurn(Flight,ELDMechanicFx::FlightReflect,At,Turned,NowMs);
    return true;
}

void ALDCombatDirector::NoteFlightTurn(const FLDCombatProjectile& Flight, ELDMechanicFx Kind, const FVector& At, const FVector& Out, int64 NowMs)
{
    // A turn is sampled at once, so observers draw its corner sharp instead of a chord across it.
    if (Flight.bSkillProjectile)
    {
        const ILDLifeAuthority* Mode=Authority();
        if (ALDVisionDirector* Vision=Mode ? Mode->GetVisionAuthority() : nullptr) { Vision->RequestSkillFlightSample(NowMs); }
    }
    if (ALDGameMode* FxMode=Core())
    { FxMode->ShowPointMechanicFx(Kind,At,At+Out.GetSafeNormal2D()*100.,PublicElementsOf(Flight.Payload),0,Flight.SourceEntity); }
}

bool ALDCombatDirector::CollectAreaTargets(const FVector& Anchor, double RadiusCm, const FLDBodyCombatState* Excluded,
    const FGuid& SourceEntity, TArray<FLDCombatBodyRef>& Out, FString& Error, const FVector& HalfLine) const
{
    Out.Reset();
    const ILDLifeAuthority* Mode=Authority();
    const UWorld* CurrentWorld=GetWorld();
    const ULDMapRegistry* Registry=CurrentWorld ? CurrentWorld->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Mode || !Mode->GetVisionAuthority() || !Registry || !FMath::IsFinite(RadiusCm) || RadiusCm<0 || Anchor.ContainsNaN()
        || HalfLine.ContainsNaN())
    {
        Error=TEXT("An area query requires the observation owner, the registered world and a valid radius.");
        return false;
    }
    const double ReachSquared=RadiusCm*RadiusCm;
    TArray<LDCombatEffectsDetail::FAreaCandidate> InReach;
    for (const auto& Pair : Bodies)
    {
        const ALDCharacter* Other=Pair.Key.Get();
        const FLDBodyCombatState& State=Pair.Value;
        if (!Other || &State==Excluded || State.bPendingDeath || State.Victim.EntityId==SourceEntity
            || IsIsolated(SourceEntity,State)
            || (State.Victim.Kind==ELDVictimKind::Contender && Mode->IsContenderProtected(State.Victim.EntityId)))
        { continue; }
        const FVector OtherFoot=FootOf(*Other);
        if (FVector::DistSquared2D(ReachableOnLine(Anchor,HalfLine,OtherFoot),OtherFoot)>ReachSquared) { continue; }
        LDCombatEffectsDetail::FAreaCandidate& Candidate=InReach.AddDefaulted_GetRef();
        Candidate.Body={State.Victim,State.Identity};
        Candidate.FootCm=OtherFoot;
    }
    InReach.Sort([](const LDCombatEffectsDetail::FAreaCandidate& Left, const LDCombatEffectsDetail::FAreaCandidate& Right)
    { return Left.Body.Victim.EntityId<Right.Body.Victim.EntityId; });
    for (const LDCombatEffectsDetail::FAreaCandidate& Candidate : InReach)
    {
        // An area reaches across heights; only walls between its anchor and the body keep it out (a wall's blast reaches from
        // the part of its line inside the world). Mechanics phase 2: a standing player wall shields the bodies behind it too.
        const FVector AreaFrom=ReachableOnLine(Anchor,HalfLine,Candidate.FootCm);
        const ELDSightResult Sight=Mode->GetVisionAuthority()->TraceReach(AreaFrom,Candidate.FootCm,Registry->Revision());
        if (Sight==ELDSightResult::Visible) { if (!WallShields(AreaFrom,Candidate.FootCm)) { Out.Add(Candidate.Body); } }
        else if (Sight!=ELDSightResult::Blocked && Sight!=ELDSightResult::OutOfRange)
        {
            Error=TEXT("Area sight failed on a registered body.");
            return false;
        }
    }
    return true;
}

FVector ALDCombatDirector::NearestOnLine(const FVector& Anchor, const FVector& HalfLine, const FVector& Point)
{
    const FVector Half(HalfLine.X,HalfLine.Y,0.);
    const double Length=Half.Size();
    if (Length<=KINDA_SMALL_NUMBER) { return Anchor; }
    const FVector Way=Half/Length;
    const double Along=FMath::Clamp(FVector::DotProduct(FVector(Point.X-Anchor.X,Point.Y-Anchor.Y,0.),Way),-Length,Length);
    return Anchor+Way*Along;
}

FVector ALDCombatDirector::ReachableOnLine(const FVector& Anchor, const FVector& HalfLine, const FVector& Point) const
{
    const FVector On=NearestOnLine(Anchor,HalfLine,Point);
    const ILDLifeAuthority* Mode=Authority();
    const ALDVisionDirector* Vision=Mode ? Mode->GetVisionAuthority() : nullptr;
    if (!Vision || On.Equals(Anchor) || Vision->InSightBounds(On) || !Vision->InSightBounds(Anchor)) { return On; }
    // The bounds are convex: the line's part inside them is one stretch through the anchor; walk back to its edge.
    FVector In=Anchor, Out=On;
    for (int32 Step=0; Step<24; ++Step)
    {
        const FVector Mid=(In+Out)*.5;
        if (Vision->InSightBounds(Mid)) { In=Mid; } else { Out=Mid; }
    }
    return In;
}

bool ALDCombatDirector::RecordAssistContribution(FLDBodyCombatState& Victim, const FGuid& CreditOwner, int64 NowMs)
{
    if (Victim.Victim.Kind!=ELDVictimKind::Contender || Victim.bPendingDeath) { return false; }
    const FLDCombatEntityRecord* Contributor=CreditOwner.IsValid() ? FindRecord(CreditOwner) : nullptr;
    // Only a contender of this match contributes; camp members and unowned effects carry no credit owner.
    if (!Contributor || Contributor->Kind!=ELDVictimKind::Contender) { return false; }
    return LDAssist::RecordContribution(Victim.AssistContributions,CreditOwner,Victim.Victim.EntityId,NowMs);
}

bool ALDCombatDirector::RefreshTemporary(FLDBodyCombatState& Body, ALDCharacter* Actor, int64 NowMs, FString& Error)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content)
    {
        Error=TEXT("Temporary attributes require the approved Demo content.");
        return false;
    }
    FLDTemporaryAttributeTerms Terms=LDTactical::TemporaryTerms(Body.TimedBonuses,Body.Slows,NowMs);
    Terms.AttackSlowBp=LDTactical::StrongestSlowBp(Body.AttackSlows,NowMs);
    if(Body.Victim.Kind==ELDVictimKind::CampMember && !Body.MonsterId.IsNone())
    {
        const FLDDemoMonsterDefinition* Monster=nullptr;
        if(!Content->FindMonsterByName(Body.MonsterId,Monster,Error)){return false;}
        const auto& S=Monster->Skill;
        if(S.LowHPThresholdBp>0 && Body.Resources.HpP2<=Body.Resources.MaxHpP2/10000*S.LowHPThresholdBp
            +Body.Resources.MaxHpP2%10000*S.LowHPThresholdBp/10000)
        {FLDDemoStatBonus Bonus;Bonus.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;Bonus.Amount=S.LowHPHasteBp;Terms.Bonuses.Add(Bonus);}
        // 厨子狂暴: the Boss grows faster and harder hitting stage by stage as its health falls.
        const uint8 Frenzy=Monster->Tier==ELDDemoCampTier::Boss ? LDMonsterRules::BossFrenzyStage(Body.Resources.HpP2,Body.Resources.MaxHpP2) : 0;
        if(Frenzy>0)
        {
            const int32 At=int32(Frenzy)-1;
            FLDDemoStatBonus Haste;Haste.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;Haste.Amount=LDMonsterRules::FrenzyAttackSpeedBp[At];Terms.Bonuses.Add(Haste);
            FLDDemoStatBonus Stride;Stride.Stat=ELDDemoBonusStat::MoveSpeedBonusRatio;Stride.Amount=LDMonsterRules::FrenzyMoveSpeedBp[At];Terms.Bonuses.Add(Stride);
            FLDDemoStatBonus Fury;Fury.Stat=ELDDemoBonusStat::ADBonusRatio;Fury.Amount=LDMonsterRules::FrenzyAttackBp[At];Terms.Bonuses.Add(Fury);
        }
        if(Frenzy!=Body.BossFrenzyStage)
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_BOSS_FRENZY t=%lld body=%s stage=%u hp=%lld/%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),Frenzy,
                Body.Resources.HpP2,Body.Resources.MaxHpP2);
            Body.BossFrenzyStage=Frenzy;
            ++Body.StateRevision;
            MarkViewChanged(Body.Victim.EntityId);
        }
    }
    // Y15: every missing percent of HP adds its attack speed; A12: every focus stack adds its share (copies add).
    int64 CardHasteBp=0;
    if (!LDCombatSourceRules::CardHasteBp(Body.BuildProjection,Body.Resources.HpP2,Body.Resources.MaxHpP2,
        NowMs<=Body.FocusUntilMs ? Body.FocusHits : 0,Content,CardHasteBp,Error))
    { return false; }
    if (CardHasteBp>0)
    {
        FLDDemoStatBonus Bonus;
        Bonus.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;
        Bonus.Amount=CardHasteBp;
        Terms.Bonuses.Add(Bonus);
    }
    // chase_steal: the holder runs faster by every layer's share; a chased body is slowed by the strongest chase on it (the
    // strongest slow of all, as any slow).
    const FLDBodyCombatState* Chased=Body.ChaseStacks>0 ? FindBody(Body.ChaseTarget) : nullptr;
    if (const int32 Stacks=Chased ? ChaseStacksOn(Body,*Chased,NowMs) : 0; Stacks>0)
    {
        FChaseTerms Chase;
        if (!ChaseTermsOf(Body.AttributeProjection,Chase,Error)) { return false; }
        FLDDemoStatBonus Bonus;
        Bonus.Stat=ELDDemoBonusStat::MoveSpeedBonusRatio;
        Bonus.Amount=int64(Stacks)*Chase.MoveBp;
        if (Bonus.Amount>0) { Terms.Bonuses.Add(Bonus); }
    }
    {
        int64 ChasedBp=0;
        if (!ChaseSlowOn(Body,NowMs,ChasedBp,Error)) { return false; }
        Terms.MoveSlowBp=FMath::Max(Terms.MoveSlowBp,ChasedBp);
    }
    // card_eagle_stance: +AttackRangeCmFlat while standing still >= delay (plus linger after moving).
    if (IsEagleStanceActive(Body,NowMs))
    {
        TArray<FLDPassiveEffectRef> Eagles;
        if (!CollectPassiveEffects(Body.BuildProjection,ELDDemoEffectOp::EagleStance,Eagles,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Eagles)
        {
            if (Ref.Effect.DistanceCm.Denominator>0 && Ref.Effect.DistanceCm.Numerator>0)
            {
                FLDDemoStatBonus RangeBonus;
                RangeBonus.Stat=ELDDemoBonusStat::AttackRangeCmFlat;
                RangeBonus.Cm=Ref.Effect.DistanceCm;
                Terms.Bonuses.Add(RangeBonus);
            }
        }
    }
    // card_skate_blade: +AS and +MoveSpeed while standing on any ice ground state.
    if (Body.bOnAnyIce)
    {
        TArray<FLDPassiveEffectRef> Skates;
        if (!CollectPassiveEffects(Body.BuildProjection,ELDDemoEffectOp::SkateBlade,Skates,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Skates)
        {
            Terms.Bonuses.Append(Ref.Effect.Stats);
        }
    }
    if (Terms==Body.AppliedTemporary) { return true; }
    const FLDAttributeProjectionResult Applied=LDAttributeProjection::ApplyTemporary(Body.BuildProjection,Terms,*Content);
    if (!Applied.IsSuccess())
    {
        Error=FString::Printf(TEXT("Temporary attributes of %s were refused: %s: %s"),
            *Body.Victim.EntityId.ToString(),*Applied.Error.Field,*Applied.Error.Message);
        return false;
    }
    const FLDDemoRational OldAttackSpeed=Body.AttributeProjection.Final.AttackSpeed;
    Body.AttributeProjection=Applied.Value.GetValue();
    Body.AppliedTemporary=Terms;
    ++Body.AttributeRevision;
    const FLDDemoRational& NewAttackSpeed=Body.AttributeProjection.Final.AttackSpeed;
    // Contenders time each basic from the current attack speed; camp members keep their monster cadence.
    if ((OldAttackSpeed.Numerator!=NewAttackSpeed.Numerator || OldAttackSpeed.Denominator!=NewAttackSpeed.Denominator))
    {
        FLDBasicTimingInput TimingInput;
        TimingInput.BaseAttackSpeed=Content->Get().Parameters.AttackSpeed.Base;
        TimingInput.CurrentAttackSpeed=NewAttackSpeed;
        TimingInput.BaseWindupMs=Content->Get().Parameters.BasicAttackWindupMs;
        if(Body.Victim.Kind==ELDVictimKind::CampMember)
        {
            const FLDDemoMonsterDefinition* Monster=nullptr;
            if(!Content->FindMonsterByName(Body.MonsterId,Monster,Error)){return false;}
            TimingInput.BaseAttackSpeed=Monster->AttackSpeed;TimingInput.BaseWindupMs=Monster->AttackWindupMs;
        }
        const FLDBasicTimingResult Timing=LDTactical::EvaluateBasicTiming(TimingInput,*Content);
        if (!Timing.IsSuccess())
        {
            Error=TEXT("Temporary attack speed has no basic timing: ")+Timing.Error.Field+TEXT(": ")+Timing.Error.Message;
            return false;
        }
        Body.BasicTiming=Timing.Value.GetValue();
    }
    const double Speed=Body.AttributeProjection.Final.MoveSpeedCmPerSec.Denominator>0
        ? double(Body.AttributeProjection.Final.MoveSpeedCmPerSec.Numerator)/double(Body.AttributeProjection.Final.MoveSpeedCmPerSec.Denominator) : 0.;
    if (Actor && Actor->GetCharacterMovement() && FMath::IsFinite(Speed) && Speed>0 && Speed<=MAX_flt)
    { Actor->GetCharacterMovement()->MaxWalkSpeed=float(Speed); }
    MarkViewChanged(Body.Victim.EntityId);
    return true;
}

bool ALDCombatDirector::InstallBodyProjection(FLDBodyCombatState& Body, ALDCharacter* Actor,
    const FLDAttributeProjection& Projection, int64 NowMs, FString& Error)
{
    const FLDMilestoneTiers Before=Body.BuildProjection.Milestones;
    if (!Projection.RunUpWindowMs || !Body.BuildProjection.RunUpWindowMs) { Body.RunUp.Reset(); }
    Body.BuildProjection=Projection;
    Body.AttributeProjection=Projection;
    Body.AppliedTemporary={};
    if (Before!=Projection.Milestones) { DropLostMilestones(Body,Before,NowMs); }
    // card_eagle_stance: without the card its standstill is untracked, so a later copy starts from a fresh standstill.
    TArray<FLDPassiveEffectRef> Eagles;
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::EagleStance,Eagles,Error)) { return false; }
    if (Eagles.IsEmpty())
    {
        Body.bHasLastStillFoot=false;
        Body.StillSinceMs=0;
        Body.EagleLingerUntilMs=0;
        Body.bEagleStanceActive=false;
    }
    return RefreshTemporary(Body,Actor,NowMs,Error);
}

bool ALDCombatDirector::RefreshAllTemporary(int64 NowMs, FString& Error)
{
    // Nothing below registers or removes a body, so the map is walked in place (twice per step for every body).
    for (TPair<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState>& Pair : Bodies)
    {
        const TWeakObjectPtr<ALDCharacter>& Key=Pair.Key;
        if (!Key.IsValid()) { continue; }
        FLDBodyCombatState& Body=Pair.Value;
        if (LDTactical::ExpireTemporaryStatuses(Body.Slows,Body.TimedBonuses,NowMs))
        {
            ++Body.StateRevision;
            MarkViewChanged(Body.Victim.EntityId);
        }
        if (Body.bPendingDeath) { continue; }
        if (!RefreshTemporary(Body,Key.Get(),NowMs,Error)) { return false; }
    }
    return true;
}

void ALDCombatDirector::ExpireStatuses(int64 NowMs)
{
    for (TPair<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState>& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        FLDStatusExpiry Expired=LDTactical::ExpireTimedStatuses(Body.Roots,Body.Shield,Body.Resources.ShieldP2,NowMs);
        const FLDStatusExpiry Control=LDControl::ExpireControlStatuses(Body.Taunt,NowMs);
        const bool bControls=LDCombatControl::ExpireDisarmsAndStuns(Body.Disarms,Body.Stuns,NowMs,&Body.Silences)
            | LDCombatKeywords::ExpireBreach(Body.SharedBreach,NowMs) | LDCombatKeywords::ExpireBurn(Body.Burn,NowMs);
        const bool bEmpower=LDCombatControl::ExpireEmpowers(Body.Empowers,NowMs);
        const bool bMechanics=ExpireMechanics(Body,NowMs);
        if (!Expired.bRootsChanged && !Expired.bShieldChanged && !Control.bTauntChanged
            && !bControls && !bEmpower && !bMechanics) { continue; }
        ++Body.StateRevision;
        if (Expired.bShieldChanged) { ++Body.Resources.Revision; }
        MarkViewChanged(Body.Victim.EntityId);
    }
}

bool ALDCombatDirector::Regenerate(int64 NowMs, FString& Error)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content)
    {
        Error=TEXT("Regeneration requires the approved Demo catalog of this match.");
        return false;
    }
    const FLDDemoContentParameters& Parameters=Content->Get().Parameters;
    LDTactical::FOutOfCombatRecovery Recovery;
    Recovery.DelayMs=Parameters.OutOfCombatRegenDelayMs;
    Recovery.MaxHPBpPerSec=Parameters.OutOfCombatMaxHPRegenBp;
    return RegenerateBodies(Recovery,NowMs,Error,&Parameters.Momentum);
}

void ALDCombatDirector::ReadLivingContenderFeet(TArray<LDAirdrop::FCandidate>& Out) const
{
    Out.Reset();
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        const ALDCharacter* Actor=Pair.Key.Get();
        if (!Actor || Body.bPendingDeath || Body.Resources.HpP2<=0 || Body.Victim.Kind!=ELDVictimKind::Contender) { continue; }
        // D26: respawn protection is read here so the pure pickup rule can refuse it.
        const ILDLifeAuthority* M=Authority();
        bool Protected = M && M->IsContenderProtected(Body.Victim.EntityId);
#if WITH_DEV_AUTOMATION_TESTS
        Protected |= M && M->IsDevPeaceful(Body.Victim.EntityId);
#endif
        Out.Add({Body.Victim.EntityId,FootOf(*Actor),Protected});
    }
}

bool ALDCombatDirector::RegenerateBodies(const LDTactical::FOutOfCombatRecovery& Recovery, int64 NowMs, FString& Error,
    const FLDDemoMomentumParameters* MomentumTerms)
{
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        if (!Pair.Key.IsValid() || Body.bPendingDeath) { continue; }
        const int64 FromMs=Body.RegenThroughMs;
        if (NowMs<FromMs)
        {
            Error=FString::Printf(TEXT("Regeneration of %s regressed from %lld to %lld ms."),
                *Body.Victim.EntityId.ToString(),FromMs,NowMs);
            return false;
        }
        if (NowMs==FromMs) { continue; }
        // #198: a body frozen by a rest keeps its HP; its interval is consumed without recovery.
        if (Body.bSuspended)
        {
            Body.RegenThroughMs=NowMs;
            continue;
        }
        auto& Pool=Body.Resources;
        LDTactical::FRegenPools Pools;
        Pools.HpP2=Pool.HpP2;
        Pools.MaxHpP2=Pool.MaxHpP2;
        Pools.HpMicroP2=Body.HpRegenMicroP2;
        // D21: every contender recovers out of combat; camp members heal only by their reset.
        const bool bContender=Body.Victim.Kind==ELDVictimKind::Contender;
        if (!LDTactical::SettleRegen(Body.AttributeProjection,bContender ? &Recovery : nullptr,Body.LastCombatAtMs,FromMs,NowMs,
            Pools,Error))
        {
            Error=FString::Printf(TEXT("Regeneration of %s failed: %s"),*Body.Victim.EntityId.ToString(),*Error);
            return false;
        }
        // Momentum (contenders only): the combat gain while engaged, then the idle drift toward MOMENTUM.Start.
        int64 Momentum=Pool.MomentumP2;
        if (bContender && MomentumTerms && !SettleMomentum(Body,*MomentumTerms,FromMs,NowMs,Momentum,Error))
        {
            Error=FString::Printf(TEXT("Momentum of %s failed: %s"),*Body.Victim.EntityId.ToString(),*Error);
            return false;
        }
        const bool bChanged=Pool.HpP2!=Pools.HpP2 || Pool.MomentumP2!=Momentum;
        const int64 RestoredP2=Pools.HpP2-Pool.HpP2;
        Pool.HpP2=Pools.HpP2;
        Pool.MomentumP2=Momentum;
        Body.HpRegenMicroP2=Pools.HpMicroP2;
        Body.RegenThroughMs=NowMs;
        if (bChanged)
        {
            ++Pool.Revision;
            MarkViewChanged(Body.Victim.EntityId);
            if (bContender) { TrackEmpowerArmed(Body,NowMs); }
        }
        LedgerRegenerated(Body,RestoredP2);
    }
    return true;
}

bool ALDCombatDirector::LockDeath(ALDCharacter& /*Actor*/, FLDBodyCombatState& Body, const FLDCombatHit& Hit, FString& Error)
{
    if (Body.bPendingDeath) { return true; }
    const ILDLifeAuthority* Mode=Authority();
    const FLDDemoContentSnapshot* Content=Catalog();
    const FLDCombatEntityRecord* Record=FindRecord(Body.Victim.EntityId);
    if (!Mode || !Content || !Record)
    {
        Error=FString::Printf(TEXT("The death of %s has no core, content or Combat record to lock."),*Body.Victim.EntityId.ToString());
        return false;
    }
    // The first zero-HP commit locks the life: no later hit, heal or regeneration of this batch can change it.
    AbandonAction(Body,ELDCombatReject::Dead);
    Body.bPendingDeath=true;
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    FLDCommittedDeath Death;
    Death.Key.LedgerMatch=Mode->GetMatchContext().LedgerMatch;
    Death.Key.Victim=Body.Victim;
    Death.VictimBody={Body.Victim,Body.Identity};
    if (Body.Victim.Kind==ELDVictimKind::Contender) { Death.VictimContender=Body.Victim.EntityId; }
    Death.FatalEffectId=Hit.EffectId;
    Death.CreditOwner=Hit.CreditOwner;
    Death.ReleasedSource=Hit.Source;
    Death.FatalReaction=uint8(Hit.ReactionKind);
    Death.SourceBodyAtRelease=Hit.SourceBody;
    Death.Cause=ELDDeathCause::Damage;
    FLDRewardBasis& Basis=Death.RewardBasis;
    if (Body.Victim.Kind==ELDVictimKind::Contender)
    {
        Basis.RewardDefinitionId=FName(*Content->Get().Character.Id);
        Basis.VictimLevelAtDeath=Record->Build.Level;
        Basis.VictimBuildRevisionAtDeath=Record->Installed.BuildRevision;
    }
    else
    {
        Basis.RewardDefinitionId=Body.MonsterId;
        Basis.CampStageAtDeath=Body.CampStage;
        Basis.CampAffixAtDeath=uint8(Body.CampAffix);
        Basis.bPeddlerAtDeath=Body.bPeddler;
    }
    // Credit eligibility is frozen at the fatal moment; a later leave or level-up never rewrites it.
    if (!Hit.CreditOwner.IsValid()) { Basis.NoRewardReason=ELDNoRewardReason::NoOwner; }
    else if (Hit.CreditOwner==Death.VictimContender) { Basis.NoRewardReason=ELDNoRewardReason::SelfInflicted; }
    else if (!Mode->IsContenderPresent(Hit.CreditOwner)) { Basis.NoRewardReason=ELDNoRewardReason::OwnerLeft; }
    else
    {
        Basis.NoRewardReason=ELDNoRewardReason::None;
        Basis.bCreditOwnerEligibleAtDeath=true;
    }
    // Assists exist only for a contender kill with an eligible killer; a departed contributor no longer earns one.
    if (Body.Victim.Kind==ELDVictimKind::Contender && Basis.bCreditOwnerEligibleAtDeath)
    {
        LDAssist::SelectAssisters(Body.AssistContributions,Hit.CreditOwner,Body.Victim.EntityId,Mode->GetAuthorityNowMs(),
            Content->Get().Parameters.AssistWindowMs,[Mode](const FGuid& Contender) { return Mode->IsContenderPresent(Contender); },
            Death.Assisters);
        LDAssist::SelectAssisters(Body.AssistContributions,Hit.CreditOwner,Body.Victim.EntityId,Mode->GetAuthorityNowMs(),
            FMath::Min(Content->Get().Parameters.BountyAssistWindowMs,Content->Get().Parameters.AssistWindowMs),
            [Mode](const FGuid& Contender) { return Mode->IsContenderPresent(Contender); },Death.BountyAssisters);
    }
    // The owner's recap of this death: the same window as the assists, the fatal hit included.
    if (Body.Victim.Kind==ELDVictimKind::Contender)
    {
        Death.RecapWindowMs=Content->Get().Parameters.AssistWindowMs;
        // Setters the victim cannot read (neither in its recap as attackers nor among the frozen assisters) stay unnamed.
        TArray<FLDDamageSample> Readable=Body.DamageLog;
        LDDamageRecap::HideUnreadableSetters(Readable,Mode->GetAuthorityNowMs(),Death.RecapWindowMs,Body.Victim.EntityId,Death.Assisters);
        LDDamageRecap::Summarize(Readable,Mode->GetAuthorityNowMs(),Death.RecapWindowMs,Death.Recap);
        // ST-03: the same window as a timeline of hits and controls received.
        LDDamageRecap::Timeline(Body.DamageLog,Body.ControlLog,Mode->GetAuthorityNowMs(),Death.RecapWindowMs,Body.Victim.EntityId,
            Death.Assisters,Death.RecapHits,Death.RecapControls);
        Death.RecapMaxHealthP2=Body.Resources.MaxHpP2;
        // A crafted skill's composition on its holder: the build cards installed on it (one per copy) and their recipe.
        const auto Compose=[&Content](const FLDCombatEntityRecord& Holder, FName SkillId, TArray<FName>& OutCards, FName& OutRecipe)
        {
            for (const FLDInstalledCardValue& Installed : Holder.Build.Cards)
            {
                const FLDDemoCardDefinition* Card=nullptr;
                FString CardError;
                if (OutCards.Num()<LDDamageRecap::MaxFatalCards && Installed.TargetKind==ELDCardTargetKind::Skill && Installed.Active==SkillId
                    && Content->FindCardByName(Installed.CardId,Card,CardError) && Card->Form==ELDCardForm::Build)
                { OutCards.Add(Installed.CardId); }
            }
            if (OutCards.IsEmpty()) { return; }
            const FLDDemoAbilityDefinition* Skill=nullptr;
            FString SkillError;
            if (Content->FindAbilityByName(SkillId,Skill,SkillError) && Skill)
            {
                if (const FLDDemoRecipeDefinition* Recipe=LDSkillCraft::SkillRecipe(Holder.Projection,SkillId,Content->Get(),Skill->Target.Mode))
                { OutRecipe=FName(*Recipe->Id); }
            }
        };
        // The fatal cast's composition, for the dead player alone: the killer's crafted skill and its installed build cards.
        if (Hit.Source.Kind==ELDCombatSourceKind::Learned && Hit.SourceBody.Victim.Kind==ELDVictimKind::Contender
            && Hit.CreditOwner.IsValid() && Hit.CreditOwner!=Death.VictimContender)
        {
            if (const FLDCombatEntityRecord* Killer=FindRecord(Hit.SourceBody.Victim.EntityId))
            {
                Compose(*Killer,Hit.Source.DefinitionId,Death.FatalCards,Death.FatalRecipe);
                if (!Death.FatalCards.IsEmpty()) { Death.FatalSource=Hit.Source; }
            }
        }
        // B4: every other contender in the window too, through the skill it hurt this life with most.
        for (const TPair<FGuid,FLDCombatSourceRef>& Main : LDDamageRecap::MainSkills(Death.Recap,Death.VictimContender))
        {
            const FLDCombatEntityRecord* Holder=FindRecord(Main.Key);
            if (!Holder) { continue; }
            FLDRecapBuild Build;
            Build.Attacker=Main.Key;
            Build.Source=Main.Value;
            Compose(*Holder,Main.Value.DefinitionId,Build.Cards,Build.Recipe);
            if (!Build.Cards.IsEmpty()) { Death.RecapBuilds.Add(MoveTemp(Build)); }
        }
        if (!Hit.CreditOwner.IsValid() && Hit.SourceBody.Victim.Kind==ELDVictimKind::CampMember)
        {
            if (const FLDCombatEntityRecord* Monster=FindRecord(Hit.SourceBody.Victim.EntityId)) { Death.KillerMonsterId=Monster->MonsterAtLife(Hit.SourceBody.Victim.Life); }
        }
    }
    // Effects run on an integral authority boundary, so the fatal instant is that exact millisecond.
    Death.OccurredAtSeconds=Mode->GetAuthorityNowSeconds();
    Death.OccurredAtMs=Mode->GetAuthorityNowMs();
    // Y02/Y20: the kill and every frozen assist of a contender death reach the takers' cards.
    if (Body.Victim.Kind==ELDVictimKind::Contender && Basis.bCreditOwnerEligibleAtDeath)
    {
        const int64 WindowMs=Content->Get().Parameters.AssistWindowMs;
        // Spec §6.5: a contender kill is one step of the fatal hit's chain.
        ChainStep(Hit.CreditOwner,LDChain::KillStep(),Death.OccurredAtMs);
        if (!OnCardTakedown(Hit.CreditOwner,true,Body,WindowMs,Death.OccurredAtMs,Error)) { return false; }
        for (const FGuid& Assister : Death.Assisters)
        {
            if (Assister!=Hit.CreditOwner && !OnCardTakedown(Assister,false,Body,WindowMs,Death.OccurredAtMs,Error)) { return false; }
        }
    }
    // 越杀越大: a death clears the kill growth (the next life starts at its normal size and maximum).
    if (Body.Victim.Kind==ELDVictimKind::Contender)
    {
        Body.DailyGrowStacks=0;
        Body.DailyGrowPct=0;
        FLDCombatEntityRecord* Grown=FindRecord(Body.Victim.EntityId);
        if (Grown && Grown->Build.DailyGrowBp>0)
        {
            Grown->Build.DailyGrowBp=0;
            TArray<FLDDemoStatBonus> Same=Grown->Build.CardGrowth;
            if (!InstallCardGrowth(Body.Victim.EntityId,MoveTemp(Same),Death.OccurredAtMs,Error)) { return false; }
        }
    }
    PendingDeaths.Add(MoveTemp(Death));
    Error.Reset();
    return true;
}
