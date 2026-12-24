#include "Combat/LDCombatDirector.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDGroundLanding.h"
#include "Combat/LDCombatElements.h"
#include "Components/CapsuleComponent.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "Region/LDMapRegistry.h"
#include "World/LDSceneTags.h"

// The r2 card library's runtime pieces: tapes, tethers, leaps, sliding and escort bags, following zones, flop, demolition and
// the answers of a stopped push (crash, transfer, rebound). Rules: docs/systems/COMBAT_AND_GROWTH.md#白板技能合成.

namespace LDCombatLibraryDetail
{
    double Cm(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/Value.Denominator : 0.; }

    // reflect_stance: how far beyond the holder's capsule an incoming knocked body or sliding bag is turned (about one step's
    // travel of a fast push, so it turns before the capsules meet).
    constexpr double StanceReachCm=40.;

    // Whether the 2D segments P-Q and A-B cross.
    bool Crosses(const FVector& P, const FVector& Q, const FVector& A, const FVector& B)
    {
        const auto Side=[](const FVector& From, const FVector& To, const FVector& At)
        { return (To.X-From.X)*(At.Y-From.Y)-(To.Y-From.Y)*(At.X-From.X); };
        const double D1=Side(A,B,P), D2=Side(A,B,Q), D3=Side(P,Q,A), D4=Side(P,Q,B);
        return ((D1>0 && D2<0) || (D1<0 && D2>0)) && ((D3>0 && D4<0) || (D3<0 && D4>0));
    }

    FLDCombatHit Bare(const FGuid& EffectId, const FLDCombatBodyRef& Target, const FLDCombatBodyRef& From, const FGuid& Credit,
        const FLDCombatSourceRef& Source)
    {
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=EffectId;
        Hit.Target=Target;
        Hit.SourceBody=From;
        Hit.SourceEntity=From.Victim.EntityId;
        Hit.CreditOwner=Credit;
        Hit.Source=Source;
        Hit.HitClass=ELDCombatHitClass::Ability;
        return Hit;
    }
}

bool ALDCombatDirector::ReleaseLibrary(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
    const FVector& OriginFoot, const FVector& TargetPoint, const FVector& Direction, const FGuid& EffectId, int64 NowMs, FString& Error,
    const FVector& LineAlong)
{
    using namespace LDCombatLibraryDetail;
    const FLDDemoAbilityValues& Values=Terms.Values;
    const auto Find=[&Values](ELDDemoEffectOp Op)
    { return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==Op; }); };
    const FVector Aim=FVector(Direction.X,Direction.Y,0.).GetSafeNormal();
    const FGuid Credit=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
    // ground_mark: each chosen element's ground where the release lands (along a flight's whole reach), at that ground's
    // GROUND.* radius grown by the release's area and its life once per copy holding that element.
    for (const FLDDemoEffectDefinition& Mark : Values.Effects)
    {
        if (Mark.GetOp()!=ELDDemoEffectOp::GroundMark) { continue; }
        const ELDGroundStateKind Kind=LDCombatElements::GroundForElement(LDCombatElements::FromDemo(Mark.Element));
        if (Kind==ELDGroundStateKind::None)
        {
            Error=TEXT("A ground_mark row holds no chosen element.");
            return false;
        }
        FLDGroundTerms Grounds;
        if (!GroundTerms(Grounds,Error)) { return false; }
        const FLDGroundKindTerms& Own=Grounds.Of(Kind);
        FLDElementApplier Applier;
        Applier.SourceEntity=Body.Victim.EntityId;
        Applier.SourceBody={Body.Victim,Body.Identity};
        Applier.CreditOwner=Credit;
        Applier.Source=Source;
        Applier.Level=GrowthLevelOf(Body);
        Applier.SourceAPP2=FMath::Max<int64>(Body.AttributeProjection.Final.APP2,0);
        Applier.EffectId=EffectId;
        const double Radius=Own.RadiusCm*double(FMath::Max<int64>(Terms.AreaBp,1))/10000.;
        // A release that lives longer (地头蛇) grows the ground's life by the row's RatioBp.
        const int64 Copies=Own.LifeMs*FMath::Max(Mark.Count,1);
        const int64 Life=Copies+Copies/10000*FMath::Max<int64>(Mark.RatioBp,0)+Copies%10000*FMath::Max<int64>(Mark.RatioBp,0)/10000;
        if (Terms.Target.Mode==ELDDemoTargetMode::DirectionProjectile && !Aim.IsNearlyZero())
        {
            double Reach=0;
            if (!CastRangeCm(Body,Terms.Target,Reach,Error)) { return false; }
            if (!SpawnGround(Kind,Applier,OriginFoot+Aim*Reach*.5,NowMs,Error,Radius,Life,FVector2D(Aim.X,Aim.Y),Reach*.5)) { return false; }
        }
        else
        {
            const FVector Centre=Terms.Target.Mode==ELDDemoTargetMode::Self ? OriginFoot : FVector(TargetPoint.X,TargetPoint.Y,OriginFoot.Z);
            if (!SpawnGround(Kind,Applier,Centre,NowMs,Error,Radius,Life)) { return false; }
        }
    }
    // tape: a ground release lays it across the landing point, a locked release across its target's feet: along a dragged
    // release's line, else square to the throw (a ground release carries no facing, so the throw runs from the caster's foot
    // to the landing point; its facing when it throws at its own feet). A flight lays it along its aim from the caster's foot.
    const ELDDemoTargetMode TapeMode=Terms.Target.Mode;
    if (const FLDDemoEffectDefinition* Line=Find(ELDDemoEffectOp::Tape);
        Line && (TapeMode==ELDDemoTargetMode::GroundPoint || TapeMode==ELDDemoTargetMode::DirectionProjectile
            || TapeMode==ELDDemoTargetMode::Unit))
    {
        const double Length=Cm(Line->DistanceCm);
        const ALDCharacter* Thrower=ActorOf(Body);
        FVector A, B;
        if (TapeMode==ELDDemoTargetMode::DirectionProjectile)
        {
            FVector Way=Aim;
            if (Way.IsNearlyZero() && Thrower) { Way=Thrower->GetActorForwardVector().GetSafeNormal2D(); }
            if (Way.IsNearlyZero()) { Error=TEXT("A tape has no aim to lie along."); return false; }
            A=OriginFoot;
            B=OriginFoot+Way*Length;
        }
        else
        {
            FVector Square=FVector(LineAlong.X,LineAlong.Y,0.).GetSafeNormal();
            if (Square.IsNearlyZero())
            {
                FVector Throw=FVector(TargetPoint.X-OriginFoot.X,TargetPoint.Y-OriginFoot.Y,0.).GetSafeNormal2D();
                if (Throw.IsNearlyZero()) { Throw=Aim; }
                if (Throw.IsNearlyZero() && Thrower) { Throw=Thrower->GetActorForwardVector().GetSafeNormal2D(); }
                if (Throw.IsNearlyZero()) { Error=TEXT("A tape has no throw to lie across."); return false; }
                Square=FVector(-Throw.Y,Throw.X,0.);
            }
            const FVector Centre(TargetPoint.X,TargetPoint.Y,OriginFoot.Z);
            A=Centre-Square*Length*.5;
            B=Centre+Square*Length*.5;
        }
        // Its two posts stand on the ground under them (a crossing is judged in plan; the posts are what everyone sees).
        if (const UWorld* World=GetWorld())
        {
            FVector Ground;
            if (LDCreationGround::GroundNear(*World,A,Ground)) { A.Z=Ground.Z; }
            if (LDCreationGround::GroundNear(*World,B,Ground)) { B.Z=Ground.Z; }
        }
        FLDCombatTape& Laid=Tapes.AddDefaulted_GetRef();
        Laid.EffectId=EffectId;
        Laid.SourceBody={Body.Victim,Body.Identity};
        Laid.SourceEntity=Body.Victim.EntityId;
        Laid.CreditOwner=Credit;
        Laid.Source=Source;
        Laid.A=A;
        Laid.B=B;
        Laid.EndMs=NowMs+Line->DurationMs;
        Laid.LaidAtMs=NowMs;
        Laid.StunMs=Line->SecondaryDurationMs;
        Laid.SlowBp=Line->RatioBp;
        Laid.SlowMs=Line->ExtraDurationMs;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAPE t=%lld owner=%s a=%s b=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
            *Laid.A.ToCompactString(),*Laid.B.ToCompactString(),Laid.EndMs);
    }
    return true;
}

void ALDCombatDirector::ForgetCrossingFoot(const FGuid& Entity)
{
    // A teleport (a swap, a pass through a body, an unstuck, a respawn) or a departure is no step across a line.
    for (FLDCombatTape& Line : Tapes) { Line.LastFoot.Remove(Entity); }
    LinkFeet.Remove(Entity);
}

bool ALDCombatDirector::AdvanceLibrary(int64 NowMs, FString& Error)
{
    using namespace LDCombatLibraryDetail;
    // Tapes: an enemy whose foot crossed the line since the last step trips it once.
    for (int32 Index=Tapes.Num()-1; Index>=0; --Index)
    {
        FLDCombatTape& Line=Tapes[Index];
        if (Line.EndMs<=NowMs)
        {
            // creation_burst: the ended tape throws its release's shards from its middle.
            FLDCombatHit Ended;
            Ended.SourceBody=Line.SourceBody;
            Ended.SourceEntity=Line.SourceEntity;
            Ended.Source=Line.Source;
            Ended.CastLedger=Line.CastLedger;
            const FVector Middle=(Line.A+Line.B)*.5;
            Tapes.RemoveAt(Index);
            if (!CreationEnded(Ended,Middle,Error)) { return false; }
            continue;
        }
        const FLDBodyCombatState* Layer=FindBody(Line.SourceBody);
        TArray<FLDCombatBodyRef> Near;
        if (!CollectAreaTargets((Line.A+Line.B)*.5,FVector::Dist2D(Line.A,Line.B)*.5+300.,Layer,Line.SourceEntity,Near,Error))
        { Error=TEXT("Tape: ")+Error; return false; }
        // A body that left the check area (or is no longer a candidate) is forgotten: its next step in starts afresh, so a walk
        // round an end and back in from the other side never reads as a crossing.
        for (auto It=Line.LastFoot.CreateIterator(); It; ++It)
        {
            const FGuid Walked=It.Key();
            if (!Near.ContainsByPredicate([&Walked](const FLDCombatBodyRef& Ref) { return Ref.Victim.EntityId==Walked; })) { It.RemoveCurrent(); }
        }
        for (const FLDCombatBodyRef& Ref : Near)
        {
            ALDCharacter* WalkerActor=nullptr;
            const FLDBodyCombatState* Walker=FindBody(Ref,&WalkerActor);
            if (!Walker || !WalkerActor || Line.Tripped.Contains(Ref.Victim.EntityId)) { continue; }
            const FVector Foot=FootOf(*WalkerActor);
            if (const FVector* Before=Line.LastFoot.Find(Ref.Victim.EntityId); Before && Crosses(*Before,Foot,Line.A,Line.B))
            {
                Line.Tripped.Add(Ref.Victim.EntityId);
                FLDCombatHit Trip=Bare(FGuid::NewGuid(),Ref,Line.SourceBody,Line.CreditOwner,Line.Source);
                Trip.StunDurationMs=Line.StunMs;
                Trip.SlowBp=Line.SlowBp;
                Trip.SlowDurationMs=Line.SlowMs;
                Trip.bThreaded=true;
                PendingHits.Add(MoveTemp(Trip));
                // The body that crossed takes the release's payload too (source inheritance, once per body).
                if (Line.CastLedger && QueueDerived(Line.CastLedger,ELDDemoEffectOp::Tape,Ref,10000,Foot)) { PendingHits.Last().bThreaded=true; }
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAPE_TRIP t=%lld owner=%s victim=%s at=%s"),NowMs,*LDLog::Id(Line.SourceEntity),
                    *LDLog::Id(Ref.Victim.EntityId),*Foot.ToCompactString());
            }
            Line.LastFoot.Add(Ref.Victim.EntityId,Foot);
        }
    }
    // Tethers: past the length both ends are dragged back, the lighter further; the tie breaks past its break length, on the
    // caster's hard control or on a death.
    for (int32 Index=Tethers.Num()-1; Index>=0; --Index)
    {
        FLDCombatTether& Tie=Tethers[Index];
        ALDCharacter* CasterActor=nullptr;
        ALDCharacter* TargetActor=nullptr;
        FLDBodyCombatState* Caster=FindBody(Tie.Caster,&CasterActor);
        if (Tie.BagKey.IsValid())
        {
            // A tied bag: past the length it slides back toward the caster (rule 2), the caster stays.
            FLDCombatBag* Tied=Bags.FindByPredicate([&Tie](const FLDCombatBag& Row) { return Row.ObservedKey==Tie.BagKey; });
            const bool bHeld=Tied && Tied->HpP2>0 && Caster && CasterActor && !Caster->bPendingDeath;
            const FVector CasterFoot=bHeld ? FootOf(*CasterActor) : FVector::ZeroVector;
            const double Apart=bHeld ? FVector::Dist2D(CasterFoot,Tied->CentreCm) : 0.;
            if (!bHeld || Tie.EndMs<=NowMs
                || LDCombatTetherRules::Snaps(NowMs,Tie.GuardUntilMs,Apart,Tie.BreakCm,!Caster->Stuns.IsEmpty() || !Caster->Knockbacks.IsEmpty()))
            {
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TETHER_END t=%lld caster=%s bag=1"),NowMs,*LDLog::Id(Tie.Caster.Victim.EntityId));
                Tethers.RemoveAt(Index);
                continue;
            }
            if (Apart<=Tie.LengthCm || NowMs<Tie.NextPullMs || Tied->SlideLeftCm>0) { continue; }
            Tie.NextPullMs=NowMs+TetherPullMs;
            FLDCombatHit Pull;
            Pull.SourceBody=Tie.Caster;
            Pull.SourceEntity=Tie.Caster.Victim.EntityId;
            Pull.Source=Tie.CastLedger ? Tie.CastLedger->Exit : FLDCombatSourceRef();
            Pull.KnockbackCm=Apart-Tie.LengthCm;
            Pull.bKnockbackPull=true;
            TouchOwnBag(*Tied,Pull,CasterFoot,NowMs);
            continue;
        }
        FLDBodyCombatState* Tied=FindBody(Tie.Target,&TargetActor);
        const bool bAlive=Caster && Tied && CasterActor && TargetActor && !Caster->bPendingDeath && !Tied->bPendingDeath;
        const double Apart=bAlive ? FVector::Dist2D(FootOf(*CasterActor),FootOf(*TargetActor)) : 0.;
        // 连体婴: a body that left the field (suspended, or in the rest space) lets go too.
        const ILDLifeAuthority* Life=Tie.bDaily ? Authority() : nullptr;
        const bool bLeftField=Tie.bDaily && bAlive && (Caster->bSuspended || Tied->bSuspended
            || (Life && (Life->IsInRestSpace(Tie.Caster.Victim.EntityId) || Life->IsInRestSpace(Tie.Target.Victim.EntityId))));
        if (!bAlive || bLeftField || Tie.EndMs<=NowMs
            || (!Tie.bDaily && LDCombatTetherRules::Snaps(NowMs,Tie.GuardUntilMs,Apart,Tie.BreakCm,
                !Caster->Stuns.IsEmpty() || !Caster->Knockbacks.IsEmpty())))
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TETHER_END t=%lld caster=%s target=%s daily=%d"),NowMs,*LDLog::Id(Tie.Caster.Victim.EntityId),
                *LDLog::Id(Tie.Target.Victim.EntityId),Tie.bDaily ? 1 : 0);
            // The same two are not tied again for the hotspot's re-tie wait.
            if (Tie.bDaily && Tie.RetieMs>0)
            {
                const FGuid& A=Tie.Caster.Victim.EntityId;
                const FGuid& B=Tie.Target.Victim.EntityId;
                DailyReties.Add({A<B ? A : B,A<B ? B : A,NowMs+Tie.RetieMs});
            }
            Tethers.RemoveAt(Index);
            continue;
        }
        // 连体婴: a continuous rope. Each step only the length past the rope is taken back, split by the same keep ratio, after
        // both bodies made their own moves: no push, no control, no cue. Walking along or toward the partner is untouched.
        if (Tie.bDaily)
        {
            if (Apart<=Tie.LengthCm) { continue; }
            const double KeepA=double(DisplacementKeepBp(*Caster,NowMs)), KeepB=double(DisplacementKeepBp(*Tied,NowMs));
            const FVector Taut=FVector(FootOf(*TargetActor)-FootOf(*CasterActor)).GetSafeNormal2D();
            const double Over=Apart-Tie.LengthCm;
            if (!ReelTether(*CasterActor,Tie.Caster,Taut,Over*KeepA/FMath::Max(KeepA+KeepB,1.),NowMs,Error)
                || !ReelTether(*TargetActor,Tie.Target,-Taut,Over*KeepB/FMath::Max(KeepA+KeepB,1.),NowMs,Error))
            { Error=TEXT("Tether: ")+Error; return false; }
            continue;
        }
        if (Apart<=Tie.LengthCm || NowMs<Tie.NextPullMs) { continue; }
        Tie.NextPullMs=NowMs+TetherPullMs;
        const FVector CasterFoot=FootOf(*CasterActor), TargetFoot=FootOf(*TargetActor);
        const double CasterKeep=double(DisplacementKeepBp(*Caster,NowMs)), TargetKeep=double(DisplacementKeepBp(*Tied,NowMs));
        const double Excess=Apart-Tie.LengthCm;
        // ST-01: a tied body that cannot be moved (扎马步) floats "抵抗" at each pull it refuses.
        if (TargetKeep<=0. && Tied->Victim.EntityId!=Caster->Victim.EntityId) { CueBody(*Tied,LDObservation::EventResisted,NowMs,Caster->Victim.EntityId); }
        const FVector Toward=FVector(TargetFoot.X-CasterFoot.X,TargetFoot.Y-CasterFoot.Y,0.).GetSafeNormal();
        const auto Drag=[&](ALDCharacter& Who, const FVector& Way, double Distance)
        {
            auto* Move=Cast<ULDCharacterMovementComponent>(Who.GetCharacterMovement());
            FString DragError;
            if (Move && Distance>1. && !Move->StartDemoDash(Way,Distance,double(TetherPullMs)/1000.,DragError,true))
            { UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_TETHER_DRAG_REFUSED error=%s"),*DragError); }
        };
        Drag(*CasterActor,Toward,Excess*CasterKeep/FMath::Max(CasterKeep+TargetKeep,1.));
        // The tied body's drag is a forced push of the source skill: its push answers ride it.
        if (const double TargetCm=Excess*TargetKeep/FMath::Max(CasterKeep+TargetKeep,1.); TargetCm>1.)
        {
            const FLDCombatSourceRef Exit=Tie.CastLedger ? Tie.CastLedger->Exit : FLDCombatSourceRef();
            const FLDCombatHit Pull=RoutePush(Tie.CastLedger.Get(),Tie.EffectId,Tie.Target,Tie.Caster,
                Caster->Victim.Kind==ELDVictimKind::Contender ? Caster->Victim.EntityId : FGuid(),Exit,TargetCm,TetherPullMs);
            if (!ForcedPush(*TargetActor,*Tied,Pull,-Toward,true,NowMs,Error)) { Error=TEXT("Tether: ")+Error; return false; }
        }
    }
    // Leaps: the arc over everything between, landing on the walkable point it was aimed at.
    for (int32 Index=Leaps.Num()-1; Index>=0; --Index)
    {
        const FLDCombatLeap Arc=Leaps[Index];
        ALDCharacter* JumperActor=nullptr;
        const FLDBodyCombatState* Jumper=FindBody(Arc.Body,&JumperActor);
        auto* Move=JumperActor ? Cast<ULDCharacterMovementComponent>(JumperActor->GetCharacterMovement()) : nullptr;
        if (!Jumper || !JumperActor || !Move || Jumper->bPendingDeath)
        {
            if (Move) { Move->SetMovementMode(MOVE_Walking); }
            Leaps.RemoveAt(Index);
            continue;
        }
        const double Phase=FMath::Clamp(double(NowMs-Arc.StartMs)/double(FMath::Max<int64>(Arc.EndMs-Arc.StartMs,1)),0.,1.);
        const double Half=JumperActor->GetCapsuleComponent() ? JumperActor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.;
        const FVector Foot=FMath::Lerp(Arc.From,Arc.To,Phase)+FVector(0,0,4.*LeapApexCm*Phase*(1.-Phase));
        ALDGameMode* Game = Core();
        const FLDObjectiveView* Fence = Game ? Game->ArenaFenceFor(Arc.Body) : nullptr;
        if (Fence && Fence->FenceTravel(FootOf(*JumperActor), Foot) != Foot)
        {
            // The ring opened after takeoff (or the body was swapped mid-arc). Drop from the last witnessed pose;
            // never teleport to an unvalidated landing on the opposite side of the fence.
            Leaps.RemoveAt(Index);
            Move->SetMovementMode(MOVE_Falling);
            if (!Game->RebaseBodyMotion(Arc.Body,NowMs,ELDCommitPhase::Effects,Error)) { return false; }
            continue;
        }
        JumperActor->SetActorLocation(Foot+FVector(0,0,Half),false,nullptr,ETeleportType::TeleportPhysics);
        const bool bLanded=Phase>=1.;
        // Walking updates the native floor and may adjust the capsule. Rebase from that final pose and support.
        if (bLanded) { Move->SetMovementMode(MOVE_Walking); }
        // A teleport outside native motion (as a swap): the life's motion stream continues from the arc's foot.
        if (Game && !Game->RebaseBodyMotion(Arc.Body,NowMs,ELDCommitPhase::Effects,Error))
        { Error=TEXT("Leap: ")+Error; return false; }
        if (bLanded)
        {
            Leaps.RemoveAt(Index);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LEAP_LAND t=%lld body=%s at=%s"),NowMs,*LDLog::Id(Arc.Body.Victim.EntityId),
                *Arc.To.ToCompactString());
            // bulk_shove: the bodies it lands on (their capsules touching its own, height included) are shoved off it.
            const UCapsuleComponent* LanderCapsule=JumperActor->GetCapsuleComponent();
            if (FLDBodyCombatState* Lander=FindBody(Arc.Body); Lander && LanderCapsule && !Arc.Shove.Shoves.IsEmpty())
            {
                const double Radius=LanderCapsule->GetScaledCapsuleRadius();
                TArray<FLDCombatBodyRef> Near;
                if (!CollectAreaTargets(FootOf(*JumperActor),2.*Radius,Lander,Lander->Victim.EntityId,Near,Error)) { Error=TEXT("Leap: ")+Error; return false; }
                const FVector Centre=JumperActor->GetActorLocation();
                for (const FLDCombatBodyRef& Target : Near)
                {
                    ALDCharacter* Other=nullptr;
                    const UCapsuleComponent* OtherCapsule=FindBody(Target,&Other) && Other ? Other->GetCapsuleComponent() : nullptr;
                    if (!OtherCapsule) { continue; }
                    const FVector Gap=Other->GetActorLocation()-Centre;
                    if (FVector(Gap.X,Gap.Y,0.).Size()>Radius+OtherCapsule->GetScaledCapsuleRadius()
                        || FMath::Abs(Gap.Z)>LanderCapsule->GetScaledCapsuleHalfHeight()+OtherCapsule->GetScaledCapsuleHalfHeight()) { continue; }
                    if (!ShoveOnContact(*Lander,Arc.Shove,Arc.Source,Arc.EffectId,Target,NowMs,Error)) { Error=TEXT("Leap: ")+Error; return false; }
                }
            }
            // projectile_return (rule B): it arcs back to where it took off (once).
            if (Arc.ReturnMs>0 && FVector::Dist2D(Arc.From,Arc.To)>1.)
            {
                FLDBodyCombatState* Back=FindBody(Arc.Body);
                // The return arc is the same release: it keeps its source, effect and shove terms.
                if (Back && !Back->bPendingDeath
                    && !StartLeap(*Back,*JumperActor,Arc.From,Arc.ReturnMs,NowMs,Error,0,Arc.Source,Arc.EffectId,Arc.Shove)) { return false; }
            }
        }
    }
    // reflect_stance: in its window a knocked body or a sliding bag about to run into the holder is turned back off it.
    for (const auto& Stance : Bodies)
    {
        const ALDCharacter* StanceActor=Stance.Key.Get();
        if (!StanceActor || Stance.Value.bPendingDeath || Stance.Value.ReflectUntilMs<=NowMs) { continue; }
        const FVector At=FootOf(*StanceActor);
        const double Own=StanceActor->GetCapsuleComponent()->GetScaledCapsuleRadius()+StanceReachCm;
        for (const auto& Pair : Bodies)
        {
            ALDCharacter* Knocked=Pair.Key.Get();
            if (!Knocked || Knocked==StanceActor || Pair.Value.bPendingDeath) { continue; }
            auto* Move=Cast<ULDCharacterMovementComponent>(Knocked->GetCharacterMovement());
            FVector Velocity;
            double Seconds=0;
            if (!Move || !Move->KnockbackLeft(Velocity,Seconds)) { continue; }
            const FVector Face=FVector(FootOf(*Knocked)-At).GetSafeNormal2D();
            if (Face.IsNearlyZero() || FVector::Dist2D(FootOf(*Knocked),At)>Own+Knocked->GetCapsuleComponent()->GetScaledCapsuleRadius()
                || FVector::DotProduct(Velocity,Face)>=0) { continue; }
            const FVector Out=(Velocity-2.*FVector::DotProduct(Velocity,Face)*Face).GetSafeNormal2D();
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_STANCE_REBOUND t=%lld holder=%s body=%s"),NowMs,*LDLog::Id(Stance.Value.Victim.EntityId),
                *LDLog::Id(Pair.Value.Victim.EntityId));
            if (!Move->StartDemoDash(Out,Velocity.Size2D()*Seconds,Seconds,Error,true)) { return false; }
            if (FLDBodyCombatState* Turned=FindBody({Pair.Value.Victim,Pair.Value.Identity}))
            {
                CueBody(*Turned,LDObservation::EventRebound,NowMs);
                RewatchTurnedPush(*Turned,*Move,Out,Velocity.Size2D()*Seconds,Seconds,NowMs);
            }
            // The holder flashes where the body was turned.
            if (ALDGameMode* Flash=Core()) { Flash->ShowReflectFlash(Stance.Value.Victim.EntityId,FootOf(*Knocked)-Face*Knocked->GetCapsuleComponent()->GetScaledCapsuleRadius(),Out,false); }
        }
        for (FLDCombatBag& Slid : Bags)
        {
            const FVector Near=BagNearest(Slid,At);
            const FVector Face=FVector(Near-At).GetSafeNormal2D();
            if (Slid.SlideLeftCm<=0 || Face.IsNearlyZero() || FVector::Dist2D(Near,At)>Own+Slid.BodyRadiusCm
                || FVector::DotProduct(Slid.SlideDir,Face)>=0) { continue; }
            Slid.SlideDir=(Slid.SlideDir-2.*FVector::DotProduct(Slid.SlideDir,Face)*Face).GetSafeNormal2D();
            Slid.SlidePushed.Reset(); Slid.SlideCarried.Reset();
            CueCreation(Slid.ObservedKey,LDObservation::CueRebound,Slid.CentreCm,NowMs);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_STANCE_REBOUND t=%lld holder=%s bag=1"),NowMs,*LDLog::Id(Stance.Value.Victim.EntityId));
        }
    }
    // Bags: an escort follows behind its owner; a sliding bag moves on, stopped by static geometry, pushing who it meets.
    UWorld* World=GetWorld();
    for (FLDCombatBag& Bag : Bags)
    {
        ALDCombatBagBlocker* Blocker=Cast<ALDCombatBagBlocker>(Bag.Blocker.Get());
        if (Bag.bEscort)
        {
            ALDCharacter* Keeper=nullptr;
            const FLDBodyCombatState* KeeperBody=FindBody(Bag.Payload.SourceBody,&Keeper);
            if (!KeeperBody || !Keeper || KeeperBody->bPendingDeath) { Bag.ExpiresAtMs=FMath::Min(Bag.ExpiresAtMs,NowMs); continue; }
            // A board turns a knocked body that runs into it off its face (a mirror) for the rest of its push.
            for (auto& Pair : Bodies)
            {
                ALDCharacter* Knocked=Pair.Key.Get();
                if (!Bag.bReflect || !Knocked || Knocked==Keeper || Pair.Value.bPendingDeath) { continue; }
                auto* Move=Cast<ULDCharacterMovementComponent>(Knocked->GetCharacterMovement());
                FVector Velocity;
                double Seconds=0;
                if (!Move || !Move->KnockbackLeft(Velocity,Seconds)) { continue; }
                const FVector Normal(-Bag.Along.Y,Bag.Along.X,0.);
                const FVector Radial=FVector(FootOf(*Knocked)-Bag.CentreCm).GetSafeNormal2D();
                const FVector Face=Normal.IsNearlyZero() ? Radial
                    : FVector::DotProduct(FVector(FootOf(*Knocked)-Bag.CentreCm),Normal)>=0. ? Normal : -Normal;
                const double Reach=Bag.BodyRadiusCm+Knocked->GetCapsuleComponent()->GetScaledCapsuleRadius();
                if (Face.IsNearlyZero() || FVector::Dist2D(FootOf(*Knocked),Bag.CentreCm)>Reach || FVector::DotProduct(Velocity,Face)>=0) { continue; }
                const FVector Out=(Velocity-2.*FVector::DotProduct(Velocity,Face)*Face).GetSafeNormal2D();
                const double Speed=Velocity.Size2D();
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_BOARD_REBOUND t=%lld board=%s body=%s cm=%.0f"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                    *LDLog::Id(Pair.Value.Victim.EntityId),Speed*Seconds);
                if (!Move->StartDemoDash(Out,Speed*Seconds,Seconds,Error,true)) { return false; }
                // D12: the turned body's later wall or body still answers this push (the start cancelled its watch).
                RewatchTurnedPush(Pair.Value,*Move,Out,Speed*Seconds,Seconds,NowMs);
                CueBody(Pair.Value,LDObservation::EventRebound,NowMs);
                CueCreation(Bag.ObservedKey,LDObservation::CueRebound,FootOf(*Knocked),NowMs);
            }
            continue;
        }
        if (Bag.SlideLeftCm<=0 || !World) { continue; }
        // stat_scale flight_speed on its release (rule B): it slides that much faster.
        const double SlideSpeed=BagSlideCmPerSec+FMath::Max(Bag.Payload.TravelSpeedBonusCmPerSec,0.);
        const double Step=FMath::Min(Bag.SlideLeftCm,SlideSpeed*double(FMath::Max<int64>(NowMs-Bag.MovedAtMs,0))/1000.);
        Bag.MovedAtMs=NowMs;
        if (Step<=0) { continue; }
        const FVector Lift(0,0,ALDCombatBagBlocker::HeightCm*.5);
        FVector To=Bag.CentreCm+Bag.SlideDir*Step;
        // A wall slides over the ground under it as it was raised on it, up and down a ramp (a drop or a step past what the
        // slide climbs keeps its height, and a ledge in its way still stops it).
        if (FVector Ground; Bag.HalfLengthCm>0 && LDCreationGround::GroundNear(*World,To,Ground)
            && FMath::Abs(Ground.Z-Bag.CentreCm.Z)<=Step+Lift.Z*.5)
        { To.Z=Ground.Z; }
        FHitResult Wall;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBagSlide),false);
        Query.bFindInitialOverlaps=false;
        // Only a face the slide runs into stops it: geometry it already touches or presses into, grazes along its side or
        // leaves behind (a wall's end against a fence, a lamp beside it) does not hold it, and neither does the map's
        // see-through clutter (benches, lamps, trees, planters: NoViewBlock), which the slide passes over; its walls do.
        const FVector SlideWay=Bag.SlideDir.GetSafeNormal2D();
        const auto FirstFacing=[&](const FVector& Start, const FVector& End, const FQuat& Rotation, const FCollisionShape& Shape, FHitResult& Out)
        {
            TArray<FHitResult> Hits;
            World->SweepMultiByObjectType(Hits,Start,End,Rotation,FCollisionObjectQueryParams(ECC_WorldStatic),Shape,Query);
            for (const FHitResult& Each : Hits)
            {
                if (Each.bStartPenetrating
                    || FVector::DotProduct(FVector(Each.ImpactNormal.X,Each.ImpactNormal.Y,0.).GetSafeNormal(),SlideWay)>-.3) { continue; }
                if (const UPrimitiveComponent* Part=Each.GetComponent(); Part && LDSceneTags::NoViewBlock(*Part)) { continue; }
                Out=Each;
                return true;
            }
            return false;
        };
        // The bag's body sweeps against static geometry, kept thin; a wall sweeps segment by segment, each from the ground under
        // it to the ground under it a step on, so a slope along or across its line holds it only where it rises into a ledge.
        const double Skin=FMath::Max(Bag.BodyRadiusCm-5.,5.);
        const FVector Full=To;
        double HitT=2.;
        FVector HitFace=FVector::ZeroVector;
        FString HitOn;
        if (Bag.HalfLengthCm>0)
        {
            // The same segments as its blocker (ShapeBagBlocker): its ends' half thickness and the 4 cm overlap included.
            const double Reach=Bag.HalfLengthCm+Bag.BodyRadiusCm;
            const int32 Count=LDCreationGround::SegmentsFor(Reach);
            TArray<FVector> From, Ahead;
            LDCreationGround::LineFeet(*World,Bag.CentreCm,FVector2D(Bag.Along),Reach,Count,From);
            LDCreationGround::LineFeet(*World,To,FVector2D(Bag.Along),Reach,Count,Ahead);
            const FCollisionShape Piece=FCollisionShape::MakeBox(FVector(Reach/Count+(Count>1 ? 4. : 0.),Skin,FMath::Min(Skin,10.)));
            const FQuat Turn=FRotationMatrix::MakeFromX(Bag.Along).ToQuat();
            for (int32 Index=0; Index<From.Num() && Index<Ahead.Num(); ++Index)
            {
                FHitResult Hit;
                if (FirstFacing(From[Index]+Lift,Ahead[Index]+Lift,Turn,Piece,Hit) && Hit.Time<HitT)
                { HitT=Hit.Time; HitFace=Hit.ImpactNormal; HitOn=GetNameSafe(Hit.GetActor()); }
            }
        }
        else if (FirstFacing(Bag.CentreCm+Lift,To+Lift,FQuat::Identity,FCollisionShape::MakeSphere(Skin),Wall))
        { HitT=Wall.Time; HitFace=Wall.ImpactNormal; HitOn=GetNameSafe(Wall.GetActor()); }
        // Another standing wall or bag (not static geometry) is run into as the map is, the first point of the step where the
        // slide closes on its body from outside it or presses further into it; one it leaves or slides along does not hold it.
        const auto Line=[](const FLDCombatBag& Of, const FVector& Centre, FVector& A, FVector& B)
        {
            const FVector Half=Of.HalfLengthCm>0 ? FVector(Of.Along.X,Of.Along.Y,0.).GetSafeNormal()*Of.HalfLengthCm : FVector::ZeroVector;
            A=FVector(Centre.X,Centre.Y,0.)-Half;
            B=FVector(Centre.X,Centre.Y,0.)+Half;
        };
        const int32 Samples=FMath::Clamp(FMath::CeilToInt32(Step/5.),2,40);
        int32 StruckBag=INDEX_NONE;
        for (int32 OtherIndex=0; OtherIndex<Bags.Num(); ++OtherIndex)
        {
            const FLDCombatBag& Other=Bags[OtherIndex];
            if (&Other==&Bag || Other.HpP2<=0 || !Other.Blocker.IsValid() || FMath::Abs(Other.CentreCm.Z-Bag.CentreCm.Z)>200.) { continue; }
            FVector OA, OB;
            Line(Other,Other.CentreCm,OA,OB);
            const double Touch=Bag.BodyRadiusCm+Other.BodyRadiusCm;
            const auto Gap=[&](double T, FVector& Face)
            {
                FVector A, B, P, Q;
                Line(Bag,FMath::Lerp(Bag.CentreCm,Full,T),A,B);
                FMath::SegmentDistToSegmentSafe(A,B,OA,OB,P,Q);
                Face=(P-Q).GetSafeNormal2D();
                return FVector::Dist2D(P,Q);
            };
            FVector Face;
            const double Start=Gap(0.,Face);
            for (int32 Sample=1; Sample<=Samples; ++Sample)
            {
                const double T=double(Sample)/Samples;
                if (T>=HitT) { break; }
                const double Now=Gap(T,Face);
                if (Now>=Touch || Now>=Start-.5) { continue; }
                HitT=double(Sample-1)/Samples;
                HitFace=Face.IsNearlyZero() ? -SlideWay : Face;
                HitOn=GetNameSafe(Other.Blocker.Get());
                StruckBag=OtherIndex;
                break;
            }
        }
        // A body ahead of the slide is met the same way, the first point of the step where the slide closes on its capsule. A
        // body it stands on walks out of it (Ghosts), and a body out of its owner's reach (isolated, protected) is passed.
        ALDCharacter* StruckActor=nullptr;
        FLDBodyCombatState* StruckState=nullptr;
        {
            const ILDLifeAuthority* Core=Authority();
            for (auto& Pair : Bodies)
            {
                ALDCharacter* Met=Pair.Key.Get();
                FLDBodyCombatState& State=Pair.Value;
                if (!Met || State.bPendingDeath || Bag.Ghosts.Contains(Met) || IsIsolated(Bag.Payload.SourceEntity,State)
                    || (Core && State.Victim.Kind==ELDVictimKind::Contender && Core->IsContenderProtected(State.Victim.EntityId)))
                { continue; }
                const FVector Foot=FootOf(*Met);
                if (FMath::Abs(Foot.Z-Bag.CentreCm.Z)>200.) { continue; }
                // A body it already carries this slide that is still moving on ahead is left to its push.
                const bool bCarried=Bag.SlideCarried.Contains(State.Victim.EntityId);
                auto* MetMove=Cast<ULDCharacterMovementComponent>(Met->GetCharacterMovement());
                FVector Velocity;
                double Seconds=0;
                if (bCarried && MetMove && MetMove->KnockbackLeft(Velocity,Seconds)) { continue; }
                const double Touch=Bag.BodyRadiusCm+Met->GetCapsuleComponent()->GetScaledCapsuleRadius();
                const auto Gap=[&](double T)
                {
                    FVector A, B;
                    Line(Bag,FMath::Lerp(Bag.CentreCm,Full,T),A,B);
                    const FVector Flat(Foot.X,Foot.Y,0.);
                    return FVector::Dist2D(FMath::ClosestPointOnSegment(Flat,A,B),Flat);
                };
                {
                    FVector A, B;
                    Line(Bag,Bag.CentreCm,A,B);
                    const FVector Flat(Foot.X,Foot.Y,0.);
                    if (FVector::DotProduct(Flat-FMath::ClosestPointOnSegment(Flat,A,B),SlideWay)<=0.) { continue; }
                }
                const double Start=Gap(0.);
                for (int32 Sample=1; Sample<=Samples; ++Sample)
                {
                    const double T=double(Sample)/Samples;
                    if (T>=HitT) { break; }
                    const double Now=Gap(T);
                    if (Now>=Touch || Now>=Start-.5) { continue; }
                    HitT=double(Sample-1)/Samples;
                    HitFace=-SlideWay;
                    HitOn=GetNameSafe(Met);
                    StruckBag=INDEX_NONE;
                    StruckActor=Met;
                    StruckState=&State;
                    break;
                }
            }
        }
        // What the slide runs into: a body or another bag it can carry is carried along for the slide it has left (the slide
        // goes on behind it); one that does not move on, a board, a stake or a bag riding someone stops it as the map's walls do;
        // a bouncy bag is turned off, or turns the slide (wall_bounce).
        bool bCarries=false, bAgainstBody=false, bOffBouncy=false;
        const double LeftAtContact=FMath::Max(Bag.SlideLeftCm-Step*FMath::Clamp(HitT,0.,1.),0.);
        if (StruckActor && StruckState)
        {
            bAgainstBody=true;
            const FGuid Met=StruckState->Victim.EntityId;
            // push_crash: the body takes the stun and the slide stops where it struck (its settle below).
            const bool bCrash=Bag.bSlideSettles && Bag.Payload.KnockbackBodyStunMs>0 && Met!=Bag.Payload.SourceEntity;
            if (!bCrash && !Bag.SlideCarried.Contains(Met) && LeftAtContact>1.)
            {
                Bag.SlideCarried.Add(Met);
                FLDCombatHit Shove=LDCombatLibraryDetail::Bare(FGuid::NewGuid(),{StruckState->Victim,StruckState->Identity},Bag.Payload.SourceBody,
                    Bag.Payload.CreditOwner,Bag.Payload.Source);
                Shove.KnockbackCm=LeftAtContact;
                Shove.KnockbackMs=FMath::Max<int64>(1,int64(LeftAtContact/SlideSpeed*1000.));
                Shove.KnockbackSource=Bag.Payload.Source;
                if (!ForcedPush(*StruckActor,*StruckState,Shove,SlideWay,false,NowMs,Error)) { return false; }
                FVector Velocity;
                double Seconds=0;
                auto* StruckMove=Cast<ULDCharacterMovementComponent>(StruckActor->GetCharacterMovement());
                bCarries=StruckMove && StruckMove->KnockbackLeft(Velocity,Seconds);
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_CARRY t=%lld owner=%s body=%s cm=%.0f moved=%d"),NowMs,
                    *LDLog::Id(Bag.Payload.SourceEntity),*LDLog::Id(Met),LeftAtContact,bCarries ? 1 : 0);
            }
        }
        else if (Bags.IsValidIndex(StruckBag))
        {
            FLDCombatBag& Other=Bags[StruckBag];
            bOffBouncy=Other.bBouncy;
            // One it already shoves this slide is followed while it slides on ahead, and stops it once it has stopped.
            if (Bag.SlideCarried.Contains(Other.ObservedKey)) { bCarries=!bOffBouncy && Other.SlideLeftCm>0; }
            else if (!bOffBouncy && Bag.SlideBouncesLeft<=0 && !Other.bEscort && !Other.bStake && !BagRidesOther(Other) && LeftAtContact>1.)
            {
                Bag.SlideCarried.Add(Other.ObservedKey);
                CueCreation(Other.ObservedKey,LDObservation::CueMoved,Other.CentreCm,NowMs);
                Other.SlideDir=SlideWay;
                Other.SlideLeftCm=FMath::Max(Other.SlideLeftCm,LeftAtContact);
                Other.SlideFlownCm=0;
                Other.SlidePushed.Reset();
                Other.SlideCarried.Reset();
                Other.MovedAtMs=NowMs;
                // It settles its own release only when the same owner's kick carries it on.
                Other.bSlideSettles=Bag.bSlideSettles && Other.Payload.SourceEntity==Bag.Payload.SourceEntity;
                Other.SlideBouncesLeft=Other.SlideBounces;
                Other.SlideHomeCm=FVector::ZeroVector;
                bCarries=true;
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_SHOVE t=%lld owner=%s struck=%s cm=%.0f"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                    *LDLog::Id(Other.Payload.SourceEntity),LeftAtContact);
            }
        }
        const bool bBlocked=HitT<=1. && !bCarries;
        if (HitT<=1.) { To=FMath::Lerp(Bag.CentreCm,Full,HitT); }
        if (bCarries) { Bag.SlideLeftCm=FMath::Max(Bag.SlideLeftCm-FVector::Dist2D(Bag.CentreCm,To),0.); }
        if (bBlocked)
        {
            const FVector Normal(HitFace.X,HitFace.Y,0.);
            // wall_bounce: a bouncy bag turns off the wall for the slide it has left, and any slide turns off a bouncy bag; a body
            // that does not move on just stops it.
            if (!bAgainstBody && (Bag.SlideBouncesLeft>0 || bOffBouncy) && !Normal.IsNearlyZero())
            {
                if (!bOffBouncy) { --Bag.SlideBouncesLeft; }
                Bag.SlideLeftCm=FMath::Max(Bag.SlideLeftCm-FVector::Dist2D(Bag.CentreCm,To),0.);
                const FVector In=Bag.SlideDir;
                const FVector Face=Normal.GetSafeNormal();
                Bag.SlideDir=(In-2.*FVector::DotProduct(In,Face)*Face).GetSafeNormal2D();
                Bag.SlidePushed.Reset(); Bag.SlideCarried.Reset();
                CueCreation(Bag.ObservedKey,LDObservation::CueRebound,To,NowMs);
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_REBOUND t=%lld owner=%s left=%.0f at=%s on=%s"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                    Bag.SlideLeftCm,*To.ToCompactString(),*HitOn);
            }
            else
            {
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_STOP t=%lld owner=%s left=%.0f at=%s on=%s normal=%s"),NowMs,
                    *LDLog::Id(Bag.Payload.SourceEntity),Bag.SlideLeftCm-FVector::Dist2D(Bag.CentreCm,To),*To.ToCompactString(),
                    *HitOn,*Normal.ToCompactString());
                Bag.SlideLeftCm=0;
            }
        }
        else if (!bCarries) { Bag.SlideLeftCm-=Step; }
        Bag.SlideFlownCm+=FVector::Dist2D(Bag.CentreCm,To);
        Bag.CentreCm=To;
        // projectile_return: a finished slide turns home to the release point once, settling on the bodies it meets again.
        if (Bag.SlideLeftCm<=0 && !Bag.SlideHomeCm.IsZero())
        {
            const FVector Home(Bag.SlideHomeCm.X-Bag.CentreCm.X,Bag.SlideHomeCm.Y-Bag.CentreCm.Y,0.);
            Bag.SlideHomeCm=FVector::ZeroVector;
            if (Home.Size2D()>1.)
            {
                Bag.SlideDir=Home.GetSafeNormal2D();
                Bag.SlideLeftCm=Home.Size2D();
                Bag.SlidePushed.Reset(); Bag.SlideCarried.Reset();
            }
        }
        ShapeBagBlocker(Bag);
        GhostBodiesInBag(Bag);
        // Rule 3: a bag its owner's own hit slid settles its release on each legal body it runs into, once per slide, pushed
        // away from the bag as its blast would.
        if (Bag.bSlideSettles)
        {
            TArray<FLDCombatBodyRef> Met;
            if (!CollectAreaTargets(Bag.CentreCm,Bag.HalfLengthCm+Bag.BodyRadiusCm+40.,FindBody(Bag.Payload.SourceBody),Bag.Payload.SourceEntity,Met,Error))
            { return false; }
            for (const FLDCombatBodyRef& Ref : Met)
            {
                ALDCharacter* MetActor=nullptr;
                if (Bag.SlidePushed.Contains(Ref.Victim.EntityId) || !FindBody(Ref,&MetActor) || !MetActor
                    || BagGap2D(Bag,FootOf(*MetActor))>40.+MetActor->GetCapsuleComponent()->GetScaledCapsuleRadius()) { continue; }
                Bag.SlidePushed.Add(Ref.Victim.EntityId);
                FLDCombatHit Settle=Bag.Payload;
                Settle.HitId=FGuid::NewGuid();
                Settle.Target=Ref;
                // Rule B: a slide strikes as hard as it has flown (projectile_flight_amp).
                Settle.FlightDistanceCm=Bag.SlideFlownCm;
                // impact_magic (rule B): the body it runs into takes the impact too (push_crash below adds its own).
                if (Bag.Payload.ImpactMagicP2>0 && Bag.Payload.KnockbackBodyStunMs<=0)
                {
                    FLDCombatHit Impact=Bare(FGuid::NewGuid(),Ref,Bag.Payload.SourceBody,Bag.Payload.CreditOwner,Bag.Payload.Source);
                    Impact.BaseP2=Bag.Payload.ImpactMagicP2;
                    Impact.bAddedDamage=true;
                    PendingHits.Add(MoveTemp(Impact));
                }
                // A sliding creation is a flying thing too (rule 1): push_transfer sends the body it runs into on along the slide
                // with that share of what the slide has left, as a knocked body hands its push on.
                const double OnCm=Settle.KnockbackTransferBp>0 ? Bag.SlideLeftCm*double(Settle.KnockbackTransferBp)/10000. : 0.;
                if (OnCm>10.)
                {
                    Settle.KnockbackCm=FMath::Max(Settle.KnockbackCm,OnCm);
                    Settle.KnockbackMs=FMath::Max<int64>(Settle.KnockbackMs,FMath::Max<int64>(1,int64(OnCm/BagSlideCmPerSec*1000.)));
                    Settle.bKnockbackPull=false;
                    if (Settle.KnockbackSource.Kind==ELDCombatSourceKind::None) { Settle.KnockbackSource=Settle.Source; }
                    UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_TRANSFER t=%lld owner=%s target=%s cm=%.0f"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                        *LDLog::Id(Ref.Victim.EntityId),OnCm);
                }
                // A body the slide carries is pushed at least as far as the slide still goes (this push replaces the carry).
                if (Settle.KnockbackCm>0 && !Settle.bKnockbackPull && Bag.SlideCarried.Contains(Ref.Victim.EntityId)
                    && Bag.SlideLeftCm>Settle.KnockbackCm)
                {
                    Settle.KnockbackMs=FMath::Max<int64>(Settle.KnockbackMs,FMath::Max<int64>(1,int64(Bag.SlideLeftCm/SlideSpeed*1000.)));
                    Settle.KnockbackCm=Bag.SlideLeftCm;
                }
                if (Settle.KnockbackCm>0 && (!Settle.bKnockbackPull || Settle.bKnockbackFromAnchor))
                { Settle.bKnockbackFromAnchor=true; Settle.KnockbackAnchorCm=BagNearest(Bag,FootOf(*MetActor))-Bag.SlideDir*Bag.BodyRadiusCm; }
                PendingHits.Add(MoveTemp(Settle));
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_SETTLE t=%lld owner=%s target=%s"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                    *LDLog::Id(Ref.Victim.EntityId));
                // push_crash: both sides hurt and are stunned — the body takes the stun and the impact, the creation stops where it
                // struck and takes the impact itself (a creation worn out by it goes off).
                if (Bag.Payload.KnockbackBodyStunMs>0)
                {
                    FLDCombatHit Stun=Bare(FGuid::NewGuid(),Ref,Bag.Payload.SourceBody,Bag.Payload.CreditOwner,Bag.Payload.Source);
                    Stun.StunDurationMs=Bag.Payload.KnockbackBodyStunMs;
                    PendingHits.Add(MoveTemp(Stun));
                    if (Bag.Payload.KnockbackImpactP2>0)
                    {
                        FLDCombatHit Crash=Bare(FGuid::NewGuid(),Ref,Bag.Payload.SourceBody,Bag.Payload.CreditOwner,Bag.Payload.Source);
                        Crash.BaseP2=Bag.Payload.KnockbackImpactP2;
                        Crash.bAddedDamage=true;
                        PendingHits.Add(MoveTemp(Crash));
                        Bag.HpP2-=FMath::Min(Bag.Payload.KnockbackImpactP2,Bag.HpP2);
                    }
                    Bag.SlideLeftCm=0;
                    Bag.SlideHomeCm=FVector::ZeroVector;
                    UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_CRASH t=%lld owner=%s target=%s stun_ms=%lld impact=%lld hp=%lld"),NowMs,
                        *LDLog::Id(Bag.Payload.SourceEntity),*LDLog::Id(Ref.Victim.EntityId),Bag.Payload.KnockbackBodyStunMs,
                        Bag.Payload.KnockbackImpactP2,Bag.HpP2);
                    break;
                }
            }
        }
    }
    return AdvanceRoutes(NowMs,Error);
}

bool ALDCombatDirector::TryFlop(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error)
{
    using namespace LDCombatLibraryDetail;
    bVoided=false;
    if (!Hit.SourceEntity.IsValid() || Hit.SourceEntity==Body.Victim.EntityId) { return true; }
    // 淫人王 step 2: the innate parry and the D's guard answer first (nothing outside a brawl).
    if (!TryDuelAnswer(Body,Hit,NowMs,bVoided,Error)) { return false; }
    if (bVoided) { return true; }
    // 打回去 (Phase 2E 街头当身): through its whole window the reflect stance also answers a third punch or a dash.
    if (Body.ReflectUntilMs>NowMs)
    {
        if (!TryStanceCounter(Body,Hit,NowMs,bVoided,Error)) { return false; }
        if (bVoided) { return BurstStance(Body,NowMs,Error); }
    }
    if (Body.FlopUntilMs<=NowMs) { return true; }
    const LDCombatSourceRules::EStanceAnswer Answer=LDCombatSourceRules::StanceAnswerOf(Hit);
    if (Answer==LDCombatSourceRules::EStanceAnswer::None && Hit.KnockbackCm<=0) { return true; }
    Body.FlopUntilMs=0;
    ++Body.StateRevision;
    bVoided=true;
    GrantMomentum(Body,Body.FlopMomentumP2,ELDMomentumBook::Other);
    // Phase 2E: another contender's third punch is answered like the reflect stance answers it (combo reset and slow, no stun).
    if (Answer==LDCombatSourceRules::EStanceAnswer::Punch)
    {
        bool bAnswered=false;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLOP t=%lld body=%s by=%s punch=1"),NowMs,*LDLog::Id(Body.Victim.EntityId),*LDLog::Id(Hit.SourceEntity));
        return TryStanceCounter(Body,Hit,NowMs,bAnswered,Error) && BurstStance(Body,NowMs,Error);
    }
    ShowCardFx(Body,ELDObservedBodyHitFx::CardParry);
    ALDCharacter* SelfActor=nullptr;
    ALDCharacter* AttackerActor=nullptr;
    FindBody({Body.Victim,Body.Identity},&SelfActor);
    const FLDBodyCombatState* Attacker=FindBody(Hit.SourceBody,&AttackerActor);
    const bool bNear=Attacker && AttackerActor && SelfActor && !Attacker->bPendingDeath
        && FVector::Dist2D(FootOf(*SelfActor),FootOf(*AttackerActor))<=Body.FlopReachCm;
    if (bNear && Body.FlopStunMs>0)
    {
        FLDCombatSourceRef Flop;
        Flop.Kind=ELDCombatSourceKind::Card;
        Flop.DefinitionId=FName(TEXT("build_flop"));
        FLDCombatHit Penalty=Bare(FGuid::NewGuid(),Hit.SourceBody,{Body.Victim,Body.Identity},
            Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid(),Flop);
        Penalty.StunDurationMs=Body.FlopStunMs;
        PendingHits.Add(MoveTemp(Penalty));
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLOP t=%lld body=%s by=%s penalty=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *LDLog::Id(Hit.SourceEntity),int32(bNear));
    return BurstStance(Body,NowMs,Error);
}

bool ALDCombatDirector::AnswerPushBlock(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact, bool bBody,
    const ALDCharacter* Blocker, int64 NowMs, FString& Error, const FLDCombatBag* WallBag, double RemainingCm)
{
    using namespace LDCombatLibraryDetail;
    if (!Impact.Push) { return true; }
    const FLDCombatHit& Push=*Impact.Push;
    // What the push really had left along its curve where it was stopped (not a linear share of its time).
    const double LeftCm=FMath::Clamp(RemainingCm,0.,FMath::Max(Impact.PushCm,0.));
    const FVector Way=FVector(Impact.Direction.X,Impact.Direction.Y,0.).GetSafeNormal();
    // A bouncy wall turns the push with its own terms when the push carries none; its face gives the normal.
    const bool bWallTurns=WallBag && WallBag->bBouncy && WallBag->Rebounds>0 && WallBag->ReboundBp>0;
    const FVector WallNormal=WallBag ? BagFaceNormal(*WallBag,FootOf(Actor),Way) : FVector::ZeroVector;
    const FGuid WallOwner=WallBag ? WallBag->Payload.SourceEntity : FGuid();
    const int32 Rebounds=Push.KnockbackRebounds>0 && Push.KnockbackReboundBp>0 ? Push.KnockbackRebounds : bWallTurns ? WallBag->Rebounds : 0;
    const int64 ReboundBp=Push.KnockbackRebounds>0 && Push.KnockbackReboundBp>0 ? Push.KnockbackReboundBp : bWallTurns ? WallBag->ReboundBp : 0;
    // Mechanics phase 2 (PO-approved 2026-12-20): every push a wall stops rebounds COMBAT.WallReboundRatio of what it had left
    // and every pushed body carries one it runs into COMBAT.BodyCarryRatio of it, no card needed and no damage; cards (a
    // rebound, a transfer) answer with their own terms instead. A body's own move, a pull and a baseline leg itself take none.
    const FLDDemoContentSnapshot* Content=Catalog();
    const FLDDemoGrammarParameters* Grammar=Content ? &Content->Get().Parameters.Grammar : nullptr;
    const bool bOwnMove=Impact.Holder.Victim.EntityId.IsValid() && Impact.Holder.Victim.EntityId==Body.Victim.EntityId;
    const bool bBaseline=Grammar && !bOwnMove && !Push.bKnockbackPull && !Push.bBaselineLeg;
    const auto HandOn=[&](ALDCharacter& To, FLDBodyCombatState& ToBody, const FVector& Along, double Distance, int32 Rebounds, int32 Pierces,
        bool bBaselineHand=false)
    {
        FLDCombatHit Hand=Push;
        Hand.bBaselineLeg=bBaselineHand || Push.bBaselineLeg;
        Hand.KnockbackPierce=Pierces;
        Hand.HitId=FGuid::NewGuid();
        Hand.Target={ToBody.Victim,ToBody.Identity};
        // Rule 1: a rebound keeps the body's flight going (its distance, its return home); a body run into starts its own.
        const bool bSame=&ToBody==&Body;
        Hand.KnockbackFlownCm=bSame ? Impact.PriorFlownCm+(Impact.PushCm-LeftCm) : 0.;
        Hand.bKnockbackReturn=bSame && Push.bKnockbackReturn;
        Hand.bReboundLeg=bSame && Push.bBodyRebound;
        Hand.bKnockbackLeg=bSame;
        if (!bSame) { Hand.KnockbackReturnCm=FVector::ZeroVector; }
        Hand.KnockbackMs=FMath::Max<int64>(1,int64(double(Push.KnockbackMs)*Distance/FMath::Max(Push.KnockbackCm,1.)));
        Hand.KnockbackCm=Distance;
        Hand.KnockbackSlideCm=0;
        Hand.bKnockbackPull=false;
        Hand.bKnockbackFromAnchor=true;
        Hand.KnockbackAnchorCm=FootOf(To)-Along*100.;
        Hand.KnockbackRebounds=Rebounds;
        bool bApplied=false;
        return ApplyKnockback(To,ToBody,Hand,NowMs,bApplied,Error);
    };
    if (bBody)
    {
        ALDCharacter* OtherActor=nullptr;
        const FLDBodyCombatState* Seen=Blocker ? StateFor(Blocker) : nullptr;
        FLDBodyCombatState* Other=Seen ? FindBody({Seen->Victim,Seen->Identity},&OtherActor) : nullptr;
        // A respawn-protected contender run into takes no payload or handed-on push, as a direct hit would not reach it.
        const ILDLifeAuthority* Lives=Authority();
        if (!Other || !OtherActor || Other==&Body || Other->bPendingDeath || IsIsolated(Push.SourceEntity,*Other)
            || Other->Victim.EntityId==Push.SourceEntity
            || (Lives && Other->Victim.Kind==ELDVictimKind::Contender && Lives->IsContenderProtected(Other->Victim.EntityId))) { return true; }
        // push_crash: both are stunned; the body run into takes the impact damage too.
        const auto CrashBoth=[&]()
        {
            if (Push.KnockbackBodyStunMs<=0) { return; }
            for (const FLDCombatBodyRef& Ref : {FLDCombatBodyRef{Body.Victim,Body.Identity},FLDCombatBodyRef{Other->Victim,Other->Identity}})
            {
                FLDCombatHit Stun=Bare(FGuid::NewGuid(),Ref,Push.SourceBody,Push.CreditOwner,Push.KnockbackSource);
                Stun.StunDurationMs=Push.KnockbackBodyStunMs;
                PendingHits.Add(MoveTemp(Stun));
            }
            if (Impact.ImpactP2>0)
            {
                FLDCombatHit Crash=Bare(FGuid::NewGuid(),{Other->Victim,Other->Identity},Push.SourceBody,Push.CreditOwner,Push.KnockbackSource);
                Crash.BaseP2=Impact.ImpactP2;
                Crash.bAddedDamage=true;
                PendingHits.Add(MoveTemp(Crash));
            }
        };
        // projectile_pierce: the knocked body passes through the body it ran into, which takes the release's payload, and flies on.
        if (Push.KnockbackPierce>0 && LeftCm>10.)
        {
            // 连环叉 (a release that ties several bodies): its flung body crashes into the one it passes through too.
            if (Push.TetherCount>1) { CrashBoth(); }
            if (Push.CastLedger) { QueueDerived(Push.CastLedger,ELDDemoEffectOp::ProjectilePierce,{Other->Victim,Other->Identity},
                Push.KnockbackPierceBp>0 ? Push.KnockbackPierceBp : 10000,FootOf(*OtherActor)); }
            const double Gap=Actor.GetCapsuleComponent()->GetScaledCapsuleRadius()+OtherActor->GetCapsuleComponent()->GetScaledCapsuleRadius()+5.;
            FVector Past=FootOf(*OtherActor)+Way*Gap+(Actor.GetActorLocation()-FootOf(Actor));
            FRotator Facing=Actor.GetActorRotation();
            UWorld* World=GetWorld();
            if (!World || !World->FindTeleportSpot(&Actor,Past,Facing)) { return true; }
            ALDGameMode* Mode=Core();
            if (Mode && Mode->ArenaBlocksTeleport({Body.Victim,Body.Identity},FootOf(Actor),Past)) { return true; }
            Actor.SetActorLocation(Past,false,nullptr,ETeleportType::TeleportPhysics);
            if (Mode && !Mode->RebaseBodyMotion({Body.Victim,Body.Identity},NowMs,ELDCommitPhase::Effects,Error)) { return false; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_PIERCE t=%lld body=%s through=%s left=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),
                *LDLog::Id(Other->Victim.EntityId),Push.KnockbackPierce-1);
            // The pierce's own gap may spend what was left: the body stops just past the one it went through.
            if (LeftCm-Gap<=1.) { return true; }
            return HandOn(Actor,Body,Way,LeftCm-Gap,Push.KnockbackRebounds,Push.KnockbackPierce-1);
        }
        CrashBoth();
        // push_transfer: what is left of the push goes on through the body run into (each body takes one release's push once);
        // without the card the baseline carry hands on its smaller share the same way.
        const bool bCardTransfer=Push.KnockbackTransferBp>0;
        const int64 TransferBp=bCardTransfer ? Push.KnockbackTransferBp : bBaseline ? FMath::Max<int64>(Grammar->BodyCarryBp,0) : 0;
        const double CarryCm=LeftCm*double(TransferBp)/10000.;
        const bool bFresh=bCardTransfer ? Other->TransferredEffectId!=Push.EffectId
            : !Push.EffectId.IsValid() || Other->TransferredEffectId!=Push.EffectId;
        if (TransferBp>0 && bFresh && CarryCm>(bCardTransfer ? 10. : 1.))
        {
            Body.TransferredEffectId=Push.EffectId;
            Other->TransferredEffectId=Push.EffectId;
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_TRANSFER t=%lld from=%s to=%s cm=%.0f baseline=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),
                *LDLog::Id(Other->Victim.EntityId),CarryCm,bCardTransfer ? 0 : 1);
            if (!HandOn(*OtherActor,*Other,Way,CarryCm,Push.KnockbackRebounds,Push.KnockbackPierce,!bCardTransfer)) { return false; }
        }
        return true;
    }
    // push_rebound (or a bouncy wall): the wall turns the push back along its normal. Without either, the baseline rebound turns
    // its smaller share the same way, however much was left (a pin, PinOnWall, holds the body's window as it bounces off).
    const bool bCardRebound=Rebounds>0 && ReboundBp>0;
    const bool bBaselineRebound=!bCardRebound && bBaseline && Grammar->WallReboundBp>0;
    if ((bCardRebound || bBaselineRebound) && !Way.IsNearlyZero())
    {
        const double Distance=bCardRebound ? FMath::Max(LeftCm,Impact.PushCm*.25)*ReboundBp/10000.
            : LeftCm*double(Grammar->WallReboundBp)/10000.;
        if (Distance<=(bCardRebound ? 10. : 1.)) { return true; }
        FVector Normal=WallNormal.IsNearlyZero() ? -Way : WallNormal;
        FHitResult Hit;
        const FVector Foot=FootOf(Actor)+FVector(0,0,50.);
        if (WallNormal.IsNearlyZero() && GetWorld() && GetWorld()->LineTraceSingleByChannel(Hit,Foot-Way*30.,Foot+Way*120.,ECC_WorldStatic,
            FCollisionQueryParams(SCENE_QUERY_STAT(LDPushRebound),false)) && !FVector(Hit.ImpactNormal.X,Hit.ImpactNormal.Y,0.).IsNearlyZero())
        { Normal=FVector(Hit.ImpactNormal.X,Hit.ImpactNormal.Y,0.).GetSafeNormal(); }
        const FVector Out=(Way-2.*FVector::DotProduct(Way,Normal)*Normal).GetSafeNormal2D();
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_REBOUND t=%lld body=%s cm=%.0f left=%d wall=%s baseline=%d"),NowMs,
            *LDLog::Id(Body.Victim.EntityId),Distance,bCardRebound ? Rebounds-1 : 0,WallBag ? *LDLog::Id(WallOwner) : TEXT("-"),bCardRebound ? 0 : 1);
        return HandOn(Actor,Body,Out.IsNearlyZero() ? -Way : Out,Distance,bCardRebound ? Rebounds-1 : 0,Push.KnockbackPierce,!bCardRebound);
    }
    return true;
}

void ALDCombatDirector::RewatchTurnedPush(FLDBodyCombatState& Body, ULDCharacterMovementComponent& Move, const FVector& Out,
    double Cm, double Seconds, int64 NowMs)
{
    if (!Body.PendingImpact.IsSet() || !(Seconds>0) || Cm<=0.) { return; }
    FLDCombatKnockbackImpact& Impact=*Body.PendingImpact;
    // The turned leg keeps the push's answers; its own direction, distance and window are the new ones.
    Impact.PriorFlownCm+=FMath::Max(0.,Impact.PushCm-Cm);
    Impact.Direction=Out.GetSafeNormal2D();
    Impact.StartMs=NowMs;
    Impact.PushCm=Cm;
    Impact.EndMs=NowMs+FMath::Max<int64>(1,FMath::CeilToInt64(Seconds*1000.));
    Move.WatchKnockbackBlock();
}

bool ALDCombatDirector::ReturnPush(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatHit& Push, double FlownCm, int64 NowMs,
    FString& Error)
{
    if (Body.bPendingDeath || Push.KnockbackReturnCm.IsZero()) { return true; }
    const FVector Foot=FootOf(Actor);
    const FVector Home(Push.KnockbackReturnCm.X-Foot.X,Push.KnockbackReturnCm.Y-Foot.Y,0.);
    const double Distance=Home.Size2D();
    if (Distance<=10.) { return true; }
    // The flight home at the push's own speed, with every push answer of its skill; it comes back once.
    FLDCombatHit Back=Push;
    Back.HitId=FGuid::NewGuid();
    Back.Target={Body.Victim,Body.Identity};
    Back.KnockbackMs=FMath::Max<int64>(1,int64(double(Push.KnockbackMs)*Distance/FMath::Max(Push.KnockbackCm,1.)));
    Back.KnockbackCm=Distance;
    Back.KnockbackSlideCm=0;
    Back.bKnockbackPull=false;
    Back.FlingCm=0;
    Back.bKnockbackFromAnchor=true;
    Back.KnockbackAnchorCm=Foot-Home.GetSafeNormal2D()*100.;
    Back.bKnockbackReturn=false;
    Back.KnockbackFlownCm=FlownCm;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_RETURN t=%lld body=%s cm=%.0f flown=%.0f"),NowMs,*LDLog::Id(Body.Victim.EntityId),Distance,FlownCm);
    bool bApplied=false;
    return ApplyKnockback(Actor,Body,Back,NowMs,bApplied,Error);
}

bool ALDCombatDirector::StartTether(const FLDCombatHit& Hit, int64 NowMs)
{
    // One release's ties per caster: a new release replaces the old ones; its own stand together up to Hit.TetherCount.
    Tethers.RemoveAll([&Hit](const FLDCombatTether& Row)
    { return Row.Caster==Hit.SourceBody && (Hit.TetherCount<=1 || Row.EffectId!=Hit.EffectId); });
    FLDCombatTether& Tie=Tethers.AddDefaulted_GetRef();
    Tie.EffectId=Hit.EffectId;
    Tie.Caster=Hit.SourceBody;
    Tie.Target=Hit.Target;
    Tie.EndMs=NowMs+Hit.TetherMs;
    Tie.LengthCm=Hit.TetherLengthCm;
    Tie.BreakCm=Hit.TetherBreakCm;
    Tie.GuardUntilMs=NowMs+LDCombatTetherRules::GuardMs;
    Tie.CastLedger=Hit.CastLedger;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TETHER t=%lld caster=%s target=%s until=%lld"),NowMs,*LDLog::Id(Hit.SourceEntity),
        *LDLog::Id(Hit.Target.Victim.EntityId),Tie.EndMs);
    return true;
}

bool ALDCombatDirector::ReelTether(ALDCharacter& Actor, const FLDCombatBodyRef& Ref, const FVector& Way, double Cm, int64 NowMs,
    FString& Error)
{
    const FVector Planar=FVector(Way.X,Way.Y,0.).GetSafeNormal();
    if (!(Cm>.01) || Planar.IsNearlyZero()) { return true; }
    const FVector From=FootOf(Actor);
    double Reel=Cm;
    // Like a push: only along legal ground (a world without a registered map, a rule fixture, leaves it unjudged).
    const auto* Registry=GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (Registry && Registry->Enabled() && Registry->GetGeometry() && !Registry->GetGeometry()->Surfaces.IsEmpty()
        && !ULDCharacterMovementComponent::LandedDashDistance(*Registry,From,Planar,Cm,Actor.GetCapsuleComponent()->GetCollisionShape(),
            Reel,Error,true))
    { return false; }
    FVector To=From+Planar*FMath::Min(Reel,Cm);
    ALDGameMode* Game=Core();
    if (const FLDObjectiveView* Fence=Game ? Game->ArenaFenceFor(Ref) : nullptr) { To=Fence->FenceTravel(From,To); }
    if (FVector::DistSquared2D(From,To)<1e-4) { return true; }
    Actor.SetActorLocation(Actor.GetActorLocation()+(To-From),false,nullptr,ETeleportType::TeleportPhysics);
    // Outside native motion: the life's motion stream continues from the new foot.
    return !Game || Game->RebaseBodyMotion(Ref,NowMs,ELDCommitPhase::Effects,Error);
}

bool ALDCombatDirector::StartLeap(FLDBodyCombatState& Body, ALDCharacter& Actor, const FVector& To, int64 DurationMs, int64 NowMs,
    FString& Error, int64 ReturnMs, const FLDCombatSourceRef& Source, const FGuid& EffectId, const FLDCombatShoveTerms& Shove)
{
    auto* Move=Cast<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
    if (!Move) { Error=TEXT("A leap requires the Demo character movement."); return false; }
    const FLDCombatBodyRef Ref{Body.Victim,Body.Identity};
    ALDGameMode* Game=Core();
    const FVector From=FootOf(Actor);
    FVector Landing=To;
    if (const FLDObjectiveView* Fence=Game ? Game->ArenaFenceFor(Ref) : nullptr)
    {
        const FVector Limited=Fence->FenceTravel(From,To);
        if (Limited!=To)
        {
            // Only the moving body is bounded; a released area, projectile or locked hit keeps its normal target.
            const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
            TOptional<FVector> Legal;
            if (Registry && !LDGroundLanding::Resolve(*Registry,From,Limited,FVector::Dist2D(From,Limited),
                Actor.GetCapsuleComponent()->GetCollisionShape(),Legal,Error)) { return false; }
            Landing=Legal.IsSet() && Fence->FenceTravel(From,*Legal)==*Legal ? *Legal : From;
        }
    }
    Leaps.RemoveAll([&Ref](const FLDCombatLeap& Row) { return Row.Body==Ref; });
    Move->StopMovementImmediately();
    Move->SetMovementMode(MOVE_Flying);
    // A return takes off after the landing's rebase; its airborne support must continue that stream too.
    if (Game && !Game->RebaseBodyMotion(Ref,NowMs,ELDCommitPhase::Effects,Error))
    { Error=TEXT("Leap: ")+Error; return false; }
    FLDCombatLeap& Arc=Leaps.AddDefaulted_GetRef();
    Arc.Body=Ref;
    Arc.From=FootOf(Actor);
    Arc.To=Landing;
    Arc.StartMs=NowMs;
    Arc.EndMs=NowMs+FMath::Max<int64>(DurationMs,1);
    Arc.ReturnMs=ReturnMs;
    Arc.Source=Source;
    Arc.EffectId=EffectId;
    Arc.Shove=Shove;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LEAP t=%lld body=%s to=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *Landing.ToCompactString(),Arc.EndMs);
    return true;
}

bool ALDCombatDirector::PlaceEscortBag(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoEffectDefinition& Escort,
    const FGuid& EffectId, int64 NowMs, FString& Error, const FVector& Aim, const FVector& LineAlong)
{
    ALDCharacter* Keeper=nullptr;
    FindBody({Body.Victim,Body.Identity},&Keeper);
    if (!Keeper) { Error=TEXT("An escort bag lost its caster."); return false; }
    FLDCombatHit Payload;
    Payload.EffectId=EffectId;
    Payload.SourceBody={Body.Victim,Body.Identity};
    Payload.SourceEntity=Body.Victim.EntityId;
    Payload.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
    Payload.Source=Source;
    // Every hit a creation's payload ever issues is classified (the board itself settles nothing).
    Payload.HitClass=ELDCombatHitClass::Ability;
    FLDDemoEffectDefinition Shape;
    Shape.Opcode=static_cast<uint16>(ELDDemoEffectOp::Bag);
    Shape.DistanceCm=Escort.RadiusCm;
    Shape.RadiusCm=Escort.RadiusCm;
    Shape.DurationMs=Escort.DurationMs;
    Shape.BaseP2=Escort.BaseP2;
    const double Ahead=LDCombatLibraryDetail::Cm(Escort.DistanceCm);
    // Mechanics phase 2 (PO-approved 2026-12-20): a standing board set Ahead in front of its caster along the aim, its face along
    // the placement drag, else square to the aim; each copy stands beside the last along that face.
    FVector Facing=FVector(Aim.X,Aim.Y,0.).GetSafeNormal();
    if (Facing.IsNearlyZero()) { Facing=Keeper->GetActorForwardVector().GetSafeNormal2D(); }
    FVector Face=FVector(LineAlong.X,LineAlong.Y,0.).GetSafeNormal();
    if (Face.IsNearlyZero()) { Face=FVector(-Facing.Y,Facing.X,0.); }
    const double Width=2.*LDCombatLibraryDetail::Cm(Escort.RadiusCm);
    const int32 Copies=FMath::Max(Escort.Count,1);
    Shape.Count=FMath::Max(8,Copies);
    for (int32 Index=0; Index<Copies; ++Index)
    {
        const FVector Spot=FootOf(*Keeper)+Facing*Ahead+Face*(Width*(double(Index)-double(Copies-1)*.5));
        // A placed bag is always the newest entry, even when the skill's oldest bag made room for it.
        if (!PlaceBag(Body,Payload,Shape,Spot,NowMs,Error,false,Face)) { return false; }
        FLDCombatBag& Placed=Bags.Last();
        Placed.bEscort=true;
        Placed.FollowCm=0.;
        Placed.FollowAngleDeg=0.;
        // It turns flights back (AdvanceProjectiles reads the bag), not bodies: its owner walks through it.
        Placed.bReflect=true;
        if (AActor* Wall=Placed.Blocker.Get()) { Wall->SetActorEnableCollision(false); }
    }
    return true;
}

bool ALDCombatDirector::PlaceStake(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoEffectDefinition& Line,
    const FVector& Centre, const FGuid& EffectId, const TSharedPtr<FLDCombatCastLedger>& CastLedger, int64 NowMs, FString& Error)
{
    // The stake carries the release's ledger, so every line it ends settles this release's payload (QueueDerived).
    FLDCombatHit Payload;
    Payload.EffectId=EffectId;
    Payload.SourceBody={Body.Victim,Body.Identity};
    Payload.SourceEntity=Body.Victim.EntityId;
    Payload.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
    Payload.Source=Source;
    Payload.CastLedger=CastLedger;
    // Every hit a creation's payload ever issues is classified (a stake itself settles nothing).
    Payload.HitClass=ELDCombatHitClass::Ability;
    FLDDemoEffectDefinition Shape;
    Shape.Opcode=static_cast<uint16>(ELDDemoEffectOp::Bag);
    Shape.DistanceCm=Line.RadiusCm;
    Shape.RadiusCm=Line.RadiusCm;
    Shape.DurationMs=Line.DurationMs;
    Shape.BaseP2=Line.BaseP2;
    Shape.Count=1;
    if (!PlaceBag(Body,Payload,Shape,Centre,NowMs,Error,true)) { return false; }
    // Bodies walk past it (it may stand on its caster's foot); enemy flights and blasts still wear it down.
    if (AActor* Post=Bags.Last().Blocker.Get()) { Post->SetActorEnableCollision(false); }
    return true;
}

void ALDCombatDirector::DemolishInCircle(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs,
    int32* InOutUnvisitedGroundCount, const FVector& HalfLine)
{
    // Nothing leaves GroundEffects: the reverse traversal's unvisited prefix stays aligned.
    (void)InOutUnvisitedGroundCount;
    // Every creation it reaches goes off at once, whoever made it (never one of this same release): bags, walls and traps use
    // this release's payload; a trap bypasses its fuse. Another owner's zone, which has no blast, ends. A wall's blast reaches
    // from its whole line (HalfLine).
    const auto Reached=[&](const FGuid& MadeIn) { return Payload.EffectId.IsValid() && MadeIn!=Payload.EffectId; };
    const auto Gap=[&](const FVector& At) { return FVector::Dist2D(NearestOnLine(Centre,HalfLine,At),At); };
    const FVector Half(HalfLine.X,HalfLine.Y,0.), Flat(Centre.X,Centre.Y,0.);
    int32 Bagged=0, Traps=0;
    for (FLDCombatBag& Bag : Bags)
    {
        if (Bag.bEscort || Bag.HpP2<=0 || !Reached(Bag.Payload.EffectId)) { continue; }
        FVector From=Centre, Near=BagNearest(Bag,Centre);
        if (!Half.IsNearlyZero())
        {
            const FVector Mid(Bag.CentreCm.X,Bag.CentreCm.Y,0.);
            const FVector Body=FVector(Bag.Along.X,Bag.Along.Y,0.)*FMath::Max(Bag.HalfLengthCm,0.);
            FMath::SegmentDistToSegmentSafe(Flat-Half,Flat+Half,Mid-Body,Mid+Body,From,Near);
        }
        if (FVector::Dist2D(Near,From)>RadiusCm+Bag.BodyRadiusCm) { continue; }
        Bag.Payload=Payload;
        Bag.HpP2=0;
        ++Bagged;
    }
    for (FLDCombatGroundEffect& Ground : GroundEffects)
    {
        if (!Ground.bTrap || !Reached(Ground.Payload.EffectId) || (Ground.bTriggered && Ground.ReadyAtMs<=NowMs)
            || Gap(Ground.CentreCm)>RadiusCm+Ground.InnerRadiusCm) { continue; }
        Ground.Payload=Payload;
        Ground.OuterRatioBp=10000;
        Ground.bTriggered=true;
        Ground.ReadyAtMs=NowMs;
        ++Traps;
    }
    const int32 Ended=Zones.RemoveAll([&](const FLDCombatZone& Row)
    { return Row.SourceEntity!=Payload.SourceEntity && Gap(Row.CentreCm)<=RadiusCm+Row.RadiusCm; });
    if (Bagged>0 || Traps>0 || Ended>0)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DEMOLISH t=%lld by=%s bags=%d traps=%d zones=%d"),NowMs,*LDLog::Id(Payload.SourceEntity),
            Bagged,Traps,Ended);
    }
}
