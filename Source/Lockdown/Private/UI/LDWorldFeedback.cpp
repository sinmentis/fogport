#include "UI/LDWorldFeedback.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UI/LDUIInks.h"
#include "UI/LDWorldLabels.h"
#include "UI/LDWorldProject.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "Core/LDLog.h"
#include "Character/LDHitFeel.h"
#include "Character/LDImpactFx.h"
#include "Combat/LDCombatCues.h"
#include "Vision/LDVisionDirector.h"
#include "Combat/LDCombatElements.h"
#include "UI/LDFirstMatchGuide.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDTerms.h"
#include "UI/LDControlSettings.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDProgressionRules.h"
#include "Framework/LDDemoEntry.h"
#include "Vision/LDWorldViewRelay.h"

static_assert(LDWorldFeedback::UnitHoldMaxSeconds>LDObservedPresentation::MaxDelaySeconds,
    "A unit number must wait out the longest presentation delay before falling back to local time.");
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDGameState.h"
#include "Framework/LDRuleset.h"
#include "Framework/LDPlayerController.h"
#include "Audio/LDAudioFeel.h"
#include "Audio/LDAudioSubsystem.h"
#include "UI/LDFxPaint.h"
#include "UI/LDTween.h"
#include "UI/LDWidgets.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/LDUIFonts.h"

namespace
{
// Whole points from hundredths, rounded half-up; the sign belongs to the event kind.
int64 WorldFeedbackPoints(int64 AbsP2){return AbsP2/100+(AbsP2%100>=50 ? 1 : 0);}
// Regeneration stays quiet: a gain reads as a heal only above 25 points per second of authority time (at least 0.1 s)
// plus one point, clear of the fastest contender regeneration.
double WorldFeedbackRegenToleranceP2(double Seconds){return 100.+2500.*FMath::Max(.1,Seconds);}
// Camp members never regenerate: any gain above one point is a heal (a camp that returned home refills).
constexpr int64 WorldFeedbackCampToleranceP2=100;
const FLDCombatStatusView* WorldFeedbackShieldStatus(const FLDCombatOwnerView& Combat)
{return Combat.Statuses.FindByPredicate([](const FLDCombatStatusView& Status){return Status.StatusId==uint8(ELDDemoStatusId::Shield);});}
void WorldFeedbackAdd(TArray<LDWorldFeedback::FEvent>& Out,LDWorldFeedback::EKind Kind,int64 AbsP2)
{
    const int64 Points=WorldFeedbackPoints(AbsP2);
    if(Points<=0){return;}
    LDWorldFeedback::FEvent& Event=Out.AddDefaulted_GetRef();Event.Kind=Kind;Event.Amount=Points;
}
}

void LDWorldFeedback::FTracker::Reset(uint32 InMatch)
{
    *this=FTracker();
    Match=InMatch;
}

void LDWorldFeedback::FTracker::Interrupt()
{
    bBody=false;
    bFrame=false;
    Units.Reset();
}

void LDWorldFeedback::FTracker::Observe(const FSample& Sample,TArray<FEvent>& Out)
{
    if(Sample.Match==0){return;}
    // A new match primes every baseline again; nothing from the previous one is compared or replayed.
    if(Sample.Match!=Match){Reset(Sample.Match);}
    ObserveBody(Sample,Out);
    ObserveGrowth(Sample,Out);
    ObserveKills(Sample,Out);
    ObserveUnits(Sample,Out);
}

void LDWorldFeedback::FTracker::ObserveBody(const FSample& Sample,TArray<FEvent>& Out)
{
    const FLDCombatOwnerView* Combat=Sample.OwnCombat;
    // Only the body of this match and life; anything else leaves the baseline alone until the current view arrives.
    if(!Combat||!Combat->bHasBody||Sample.Life==0||Combat->Generation!=Sample.Match||Combat->Life!=Sample.Life){return;}
    const bool bNewLife=!bBody||BodyLife!=Combat->Life;
    // Spec §12: a reaction on the own body floats its name over it once, while fresh, and waits for its instant; the first
    // view of a life only primes. It is independent of the confirmation word below.
    if(bNewLife){ReactionAtMs=Combat->Cues.LastReactionAtMs;}
    else if(Sample.bClock&&Combat->Cues.LastReaction!=0&&Combat->Cues.LastReactionAtMs>ReactionAtMs
        &&Combat->Cues.LastReactionAtMs<=Sample.NowMs)
    {
        ReactionAtMs=Combat->Cues.LastReactionAtMs;
        if(Sample.NowMs-ReactionAtMs<LDObservation::RecentReactionWindowMs)
        {
            FEvent& Reaction=Out.AddDefaulted_GetRef();
            Reaction.Kind=EKind::UnitReaction;Reaction.bOwn=true;Reaction.Amount=Combat->Cues.LastReaction;
            Reaction.Element=Combat->Cues.LastReactionElement;Reaction.Name=LDTerms::ReactionTerm(Combat->Cues.LastReaction);
        }
    }
    // ST-01/ST-02: a control or push the own body resisted floats "抵抗", a hit its protection nullified "免疫", once while
    // fresh; the first view only primes.
    if(bNewLife){ResistedAtMs=Combat->Cues.LastEventCueAtMs;}
    else if(Sample.bClock&&Combat->Cues.LastEventCueAtMs>ResistedAtMs&&Combat->Cues.LastEventCueAtMs<=Sample.NowMs)
    {
        ResistedAtMs=Combat->Cues.LastEventCueAtMs;
        const uint8 BodyEvent=Combat->Cues.LastEventCue;
        if((BodyEvent==LDObservation::EventResisted||BodyEvent==LDObservation::EventImmune)
            &&Sample.NowMs-ResistedAtMs<LDObservation::RecentReactionWindowMs)
        {
            FEvent& Word=Out.AddDefaulted_GetRef();
            Word.Kind=BodyEvent==LDObservation::EventImmune?EKind::Immune:EKind::Resisted;Word.bOwn=true;Word.Amount=1;
        }
    }
    // CB-05: the own basic that lost sight of its target floats "未命中" once, while fresh; the first view only primes.
    if(bNewLife){MissAtMs=Combat->Cues.LastMissAtMs;}
    else if(Sample.bClock&&Sample.LifePhase==ELDLifePhase::Alive&&LDHitFeel::TakeFreshReceipt(MissAtMs,Combat->Cues.LastMissAtMs,Sample.NowMs))
    {
        FEvent& Missed=Out.AddDefaulted_GetRef();
        Missed.Kind=EKind::Missed;Missed.bOwn=true;Missed.Amount=1;
    }
    // CB-02: the own dash that an enemy right ahead stopped short floats its word once; the first view only primes.
    if(bNewLife){DashStoppedAtMs=Combat->Cues.LastDashStoppedAtMs;}
    else if(Sample.bClock&&Sample.LifePhase==ELDLifePhase::Alive&&LDHitFeel::TakeFreshReceipt(DashStoppedAtMs,Combat->Cues.LastDashStoppedAtMs,Sample.NowMs))
    {
        FEvent& Stopped=Out.AddDefaulted_GetRef();
        Stopped.Kind=EKind::DashStopped;Stopped.bOwn=true;Stopped.Amount=1;
    }
    // #305: a newly ended counted chain floats a word; the first view only primes.
    // A chain that ended while this body was not shown (an interruption, the wait for the next life) only moves the
    // baseline: it never floats over the resumed or respawned body.
    for(const FLDChainEndView& End:Combat->Chains)
    {
        if(End.Serial<=ChainSerial){continue;}
        if(bChains&&!bNewLife)
        {
            FEvent& Chain=Out.AddDefaulted_GetRef();Chain.Kind=EKind::ChainEnd;Chain.bOwn=true;Chain.Amount=End.Steps;
        }
        ChainSerial=End.Serial;
    }
    bChains=true;
    // The own damage-over-time receipts: every new row of the dealt ring is kept a while (PeriodicDealtOn); a new life only
    // primes the serial. A ring that ran more than its slots ahead loses its oldest rows.
    if(bNewLife){PeriodicDealtSerial=Combat->Cues.PeriodicDealtSerial;}
    else if(Combat->Cues.PeriodicDealtSerial!=PeriodicDealtSerial)
    {
        const TArray<FGuid>& Ring=Combat->Cues.PeriodicDealtIds;
        const uint32 Slots=uint32(LDCombatCues::PeriodicSlots);
        const uint32 From=Combat->Cues.PeriodicDealtSerial-PeriodicDealtSerial>Slots?Combat->Cues.PeriodicDealtSerial-Slots:PeriodicDealtSerial;
        for(uint32 Serial=From;Serial!=Combat->Cues.PeriodicDealtSerial;++Serial)
        {
            const int32 Slot=int32(Serial%Slots);
            if(Ring.IsValidIndex(Slot)&&Ring[Slot].IsValid()){PeriodicDealt.Add(Ring[Slot]);}
        }
        while(PeriodicDealt.Num()>DealtHistory){PeriodicDealt.RemoveAt(0);}
        PeriodicDealtSerial=Combat->Cues.PeriodicDealtSerial;
    }
    // Every own receipt seen is kept a while, so a visible unit's hit at that instant reads as the own (DealtAt).
    if(Combat->Cues.LastDealtAtMs>0&&(DealtInstants.IsEmpty()||DealtInstants.Last()!=Combat->Cues.LastDealtAtMs))
    {
        DealtInstants.Add(Combat->Cues.LastDealtAtMs);
        if(DealtInstants.Num()>DealtHistory){DealtInstants.RemoveAt(0);}
    }
    // The confirmation word takes the receipt the body's confirmation layer takes (LDHitFeel::TakeFreshReceipt), checked
    // on every sample rather than per revision: a receipt ahead of the clock waits, a stale one is only skipped and the
    // first view of a life only primes it.
    if(bNewLife){DealtAtMs=Combat->Cues.LastDealtAtMs;}
    else if(Sample.bClock&&Sample.LifePhase==ELDLifePhase::Alive&&LDHitFeel::TakeFreshReceipt(DealtAtMs,Combat->Cues.LastDealtAtMs,Sample.NowMs))
    {
        FEvent& Dealt=Out.AddDefaulted_GetRef();Dealt.Kind=EKind::DealtConfirm;Dealt.Amount=1;Dealt.HitFlags=Combat->Cues.LastDealtFlags;
    }
    if (bNewLife) { RecoveryPackAtMs = Combat->Cues.LastRecoveryPackAtMs; }
    else if (Sample.bClock && Sample.LifePhase == ELDLifePhase::Alive
        && LDHitFeel::TakeFreshReceipt(RecoveryPackAtMs, Combat->Cues.LastRecoveryPackAtMs, Sample.NowMs))
    {
        FEvent& Pack = Out.AddDefaulted_GetRef();
        Pack.Kind = EKind::RecoveryPack;
        Pack.Amount = 1;
    }
    if(!bNewLife&&Combat->Revision<=BodyRevision){return;}
    const FLDCombatStatusView* Shield=WorldFeedbackShieldStatus(*Combat);
    // The damage-over-time ticks this body took since the last revision, summed by their source key (owner-only rows of
    // FLDCombatCueFacts::PeriodicTaken*); a new life only primes.
    TArray<TPair<uint32,int64>,TInlineAllocator<LDCombatCues::PeriodicSlots>> Ticks;
    if(!bNewLife&&Combat->Cues.PeriodicTakenSerial!=PeriodicTakenSerial)
    {
        const uint32 Slots=uint32(LDCombatCues::PeriodicSlots);
        const uint32 Newest=Combat->Cues.PeriodicTakenSerial;
        const uint32 From=Newest-PeriodicTakenSerial>Slots?Newest-Slots:PeriodicTakenSerial;
        for(uint32 Serial=From;Serial!=Newest;++Serial)
        {
            const int32 Slot=int32(Serial%Slots);
            if(!Combat->Cues.PeriodicTakenSources.IsValidIndex(Slot)||!Combat->Cues.PeriodicTakenP2.IsValidIndex(Slot)){continue;}
            const uint32 Key=Combat->Cues.PeriodicTakenSources[Slot];
            TPair<uint32,int64>* Row=Ticks.FindByPredicate([Key](const TPair<uint32,int64>& Each){return Each.Key==Key;});
            if(!Row){Row=&Ticks.Emplace_GetRef(Key,0);}
            Row->Value+=FMath::Max(0,Combat->Cues.PeriodicTakenP2[Slot]);
        }
    }
    PeriodicTakenSerial=Combat->Cues.PeriodicTakenSerial;
    // A changed maximum rescales the points proportionally (level, build): never a hit or a heal.
    if(!bNewLife&&Combat->MaxHPP2==MaxHPP2&&Sample.LifePhase==ELDLifePhase::Alive)
    {
        const int64 DeltaHP=Combat->HPP2-HPP2,DeltaShield=Combat->ShieldP2-ShieldP2;
        // Each source's ticks are their own loss; the rest of a drop is the direct damage.
        int64 TickedP2=0;
        for(const TPair<uint32,int64>& Row:Ticks)
        {
            const int32 Before=Out.Num();
            WorldFeedbackAdd(Out,EKind::DamageTaken,Row.Value);
            if(Out.Num()>Before){Out.Last().PeriodicSource=Row.Key;Out.Last().Tier=DamageTier(Row.Value,Combat->MaxHPP2);}
            TickedP2+=Row.Value;
        }
        if(DeltaHP<0&&-DeltaHP>TickedP2)
        {
            const int32 Before=Out.Num();
            WorldFeedbackAdd(Out,EKind::DamageTaken,-DeltaHP-TickedP2);
            if(Out.Num()>Before){Out.Last().Tier=DamageTier(-DeltaHP-TickedP2,Combat->MaxHPP2);}
        }
        else if(double(DeltaHP)>WorldFeedbackRegenToleranceP2(double(Combat->AsOfMs-BodyAsOfMs)/1000.)){WorldFeedbackAdd(Out,EKind::Heal,DeltaHP);}
        if(DeltaShield>0){WorldFeedbackAdd(Out,EKind::ShieldGain,DeltaShield);}
        // Absorbed while the shield is still listed, with lost points, or gone before its listed end; a shield that
        // merely reached its end is silent.
        else if(DeltaShield<0&&(Shield||DeltaHP<0||ShieldEndsAtMs>Combat->AsOfMs)){WorldFeedbackAdd(Out,EKind::ShieldAbsorbed,-DeltaShield);}
    }
    bBody=true;BodyLife=Combat->Life;BodyRevision=Combat->Revision;BodyAsOfMs=Combat->AsOfMs;
    // A lasting shield (存粮, 千层) is listed without an end: it never merely runs out.
    HPP2=Combat->HPP2;MaxHPP2=Combat->MaxHPP2;ShieldP2=Combat->ShieldP2;ShieldEndsAtMs=Shield?(Shield->ExpiresAtMs>0?Shield->ExpiresAtMs:MAX_int64):0;
}

bool LDWorldFeedback::FTracker::PeriodicDealtOn(const FGuid& Handle,const FGuid& ScopedId) const
{
    if(!Handle.IsValid()||!ScopedId.IsValid()){return false;}
    return PeriodicDealt.ContainsByPredicate([&Handle,&ScopedId](const FGuid& Raw){return LDObservation::ScopedHitId(Handle,Raw)==ScopedId;});
}

bool LDWorldFeedback::FTracker::DealtAt(int64 AtMs) const
{
    if(AtMs<=0){return false;}
    return DealtInstants.ContainsByPredicate([AtMs](int64 Dealt){return FMath::Abs(Dealt-AtMs)<=DealtToleranceMs;});
}

void LDWorldFeedback::FTracker::ObserveGrowth(const FSample& Sample,TArray<FEvent>& Out)
{
    // A missing, invalid or foreign view drops its baseline, so the next valid view of this match only primes again.
    const FLDProgressionView* Progression=Sample.Progression;
    const bool bProgress=Progression&&Progression->bValid&&Progression->Generation==Sample.Match;
    if(bProgress&&bGrowth)
    {
        // Every approved reward grants XP (also past the last level). Each growth publication is its own sample, so
        // separate last hits stay separate rewards.
        if(Progression->CumulativeXP>XP)
        {
            FEvent& XPEvent=Out.AddDefaulted_GetRef();XPEvent.Kind=EKind::Experience;XPEvent.Amount=Progression->CumulativeXP-XP;
        }
        // Several levels at once are one level-up naming the level reached and every point and card offer earned with it.
        if(Progression->Level>Level)
        {
            FEvent& LevelEvent=Out.AddDefaulted_GetRef();LevelEvent.Kind=EKind::LevelUp;LevelEvent.Level=Progression->Level;
            LevelEvent.Amount=FMath::Max<int64>(0,LDWorldFeedback::PointsEarned(*Progression)-PointsEarned);
            LevelEvent.CardOffers=Sample.Parameters?LDProgression::LevelUpOfferSources(*Sample.Parameters,int32(Level),int32(Progression->Level)).Num():0;
        }
    }
    bGrowth=bProgress;
    if(bProgress)
    {
        Level=Progression->Level;
        PointsEarned=LDWorldFeedback::PointsEarned(*Progression);XP=Progression->CumulativeXP;
    }
}

void LDWorldFeedback::FTracker::ObserveKills(const FSample& Sample,TArray<FEvent>& Out)
{
    const FLDKillFeedView* Feed=Sample.KillFeed;
    if(!Feed||Feed->Generation==0||Feed->Generation!=Sample.PublicGeneration||Feed->Generation!=Sample.Match){return;}
    if(!bKills)
    {
        // The first feed of this match primes: notices already listed are never replayed.
        bKills=true;
        for(const FLDKillNotice& Notice:Feed->Notices){KillSerial=FMath::Max(KillSerial,Notice.Serial);}
        return;
    }
    // Without the own identity nothing can be attributed yet; the notices wait instead of being guessed.
    if(!Sample.Self.IsValid()){return;}
    TArray<const FLDKillNotice*> Fresh;
    for(const FLDKillNotice& Notice:Feed->Notices){if(Notice.Serial>KillSerial){Fresh.Add(&Notice);}}
    Fresh.Sort([](const FLDKillNotice& First,const FLDKillNotice& Second){return First.Serial<Second.Serial;});
    for(const FLDKillNotice* Notice:Fresh)
    {
        KillSerial=Notice->Serial;
        if(Sample.bClock&&Sample.NowMs-Notice->OccurredAtMs>KillNoticeFreshMs){continue;}
        if(Notice->Killer!=Sample.Self||Notice->Victim==Sample.Self){continue;}
        FEvent& Event=Out.AddDefaulted_GetRef();Event.Kind=EKind::Kill;Event.Amount=1;
        Event.Name=Sample.RosterName?Sample.RosterName(Notice->Victim):FString();
    }
}

void LDWorldFeedback::FTracker::ObserveUnits(const FSample& Sample,TArray<FEvent>& Out)
{
    const FLDWorldView* Frame=Sample.Frame;
    // Only the current frame of this match and living observer; any gap forgets every unit (no LastSeen).
    if(!Frame||Sample.Life==0||Sample.LifePhase!=ELDLifePhase::Alive||Frame->MatchGeneration!=Sample.Match||Frame->ObserverLife!=Sample.Life)
    {bFrame=false;Units.Reset();return;}
    const bool bPrime=!bFrame||Frame->Generation!=FrameGeneration;
    if(!bPrime&&Frame->Revision<=FrameRevision){return;}
    // Only units listed in consecutive frames under the same handle and epoch compare; a unit missing from a frame is
    // forgotten, so returning to sight (always under a new handle) only primes.
    TArray<FUnit> Seen;
    for(const FLDObservedUnitView& Unit:Frame->Units)
    {
        if((Unit.AuthorizedFieldMask&LDObservation::Health)==0||Unit.Health.MaxP2<=0){continue;}
        FUnit Next;
        Next.Handle=Unit.Handle;Next.Epoch=Unit.ObservationEpoch;Next.bCamp=Unit.Kind==ELDObservedUnitKind::CampMember;
        Next.HPP2=Unit.Health.CurrentP2;Next.MaxP2=Unit.Health.MaxP2;Next.SampledAtSec=Frame->SampledAtServerSec;
        Next.RecentHitId=Unit.RecentHitId;
        Next.Cue=uint8(Unit.ActionCue);Next.CueAgeMs=Unit.ActionCueAgeMs;Next.Ability=Unit.ActionAbility;
        Next.Reaction=Unit.RecentReaction;Next.ReactionAgePlusOneMs=Unit.RecentReactionAgePlusOneMs;Next.ReactionElement=Unit.RecentReactionElement;
        const FUnit* Last=bPrime?nullptr:Units.FindByPredicate([&Next](const FUnit& Known){return Known.Handle==Next.Handle&&Known.Epoch==Next.Epoch;});
        // A cast with a public ability shows its name once: when the cue turns to Cast, restarts (its age falls) or names
        // another ability. A unit first seen mid-cast only primes, like its health.
        const bool bCast=Next.Cue==uint8(ELDObservedActionCue::Cast)&&(Next.Ability!=0 || (Next.bCamp && Unit.CreatureId!=0));
        if(Last&&bCast&&(Last->Cue!=Next.Cue||Next.CueAgeMs<Last->CueAgeMs||Last->Ability!=Next.Ability))
        {
            FEvent& Event=Out.AddDefaulted_GetRef();
            Event.Kind=EKind::UnitCast;Event.Amount=0;Event.bOwn=false;Event.Handle=Next.Handle;Event.Epoch=Next.Epoch;
            Event.SampledAtServerSec=Next.SampledAtSec;Event.Name=Next.bCamp && Sample.MonsterCastName?Sample.MonsterCastName(Unit.CreatureId):Sample.CastName?Sample.CastName(Next.Ability):FString();
        }
        // A reaction on a visible unit floats its name once: when its cue appears, restarts (its age falls) or names another.
        // Its occurrence is the frame's sample time less its age, so two reactions of one kind in successive (or
        // lost) frames stay apart.
        const auto OccurredAt=[](const FUnit& Seen){return Seen.SampledAtSec-double(Seen.ReactionAgePlusOneMs-1)/1000.;};
        if(Last&&Next.Reaction!=0&&(Last->Reaction==0||Last->Reaction!=Next.Reaction||OccurredAt(Next)>OccurredAt(*Last)+.0005))
        {
            FEvent& Event=Out.AddDefaulted_GetRef();
            Event.Kind=EKind::UnitReaction;Event.Amount=Next.Reaction;Event.bOwn=false;Event.Handle=Next.Handle;Event.Epoch=Next.Epoch;
            Event.SampledAtServerSec=Next.SampledAtSec;Event.Name=LDTerms::ReactionTerm(Next.Reaction);Event.Element=Next.ReactionElement;
        }
        // ST-01/ST-02: a resisted control or push on a visible unit floats "抵抗", a hit its protection nullified "免疫",
        // once, when its event cue appears, restarts or changes kind.
        // CB-06: a body the server moved off stuck ground floats "脱困" the same way.
        Next.BodyEvent=Unit.EventCue==LDObservation::EventResisted||Unit.EventCue==LDObservation::EventImmune
            ||Unit.EventCue==LDObservation::EventRelocated?Unit.EventCue:0;
        Next.BodyEventAgePlusOneMs=Next.BodyEvent!=0?Unit.EventCueAgePlusOneMs:0;
        const auto BodyEventAt=[](const FUnit& Row){return Row.SampledAtSec-double(Row.BodyEventAgePlusOneMs-1)/1000.;};
        if(Last&&Next.BodyEvent!=0&&(Last->BodyEvent!=Next.BodyEvent||BodyEventAt(Next)>BodyEventAt(*Last)+.0005))
        {
            FEvent& Event=Out.AddDefaulted_GetRef();
            Event.Kind=Next.BodyEvent==LDObservation::EventImmune?EKind::Immune:Next.BodyEvent==LDObservation::EventRelocated?EKind::Relocated:EKind::Resisted;
            Event.Amount=1;Event.bOwn=false;
            Event.Handle=Next.Handle;Event.Epoch=Next.Epoch;Event.SampledAtServerSec=Next.SampledAtSec;
        }
        if(Last&&Last->MaxP2==Next.MaxP2&&Last->bCamp==Next.bCamp)
        {
            // An unlimited-health target's cue carries its real damage while both HP snapshots stay full.
            const bool bNewDummyHit=Unit.DummyHitDamageP2>0 && Next.RecentHitId.IsValid() && Last->RecentHitId!=Next.RecentHitId;
            const int64 Delta=bNewDummyHit ? -Unit.DummyHitDamageP2 : Next.HPP2-Last->HPP2;
            const double Tolerance=Next.bCamp?double(WorldFeedbackCampToleranceP2):WorldFeedbackRegenToleranceP2(Next.SampledAtSec-Last->SampledAtSec);
            const int64 Points=WorldFeedbackPoints(FMath::Abs(Delta));
            // The unit's new hit in this frame, if any: its instant ties the drop to an own receipt (DealtAt).
            const bool bNewHit=Unit.RecentHitAgePlusOneMs!=0&&Next.RecentHitId.IsValid()&&Last->RecentHitId!=Next.RecentHitId;
            const int64 NewHitAtMs=bNewHit?FMath::RoundToInt64(Next.SampledAtSec*1000.)-int64(Unit.RecentHitAgePlusOneMs-1):0;
            if(Points>0&&(Delta<0||double(Delta)>Tolerance))
            {
                FEvent& Event=Out.AddDefaulted_GetRef();
                Event.Kind=Delta<0?EKind::UnitDamage:EKind::UnitHeal;Event.Amount=Points;
                Event.Tier=Delta<0?DamageTier(-Delta,Next.MaxP2):0;
                Event.bOwn=false;Event.Handle=Next.Handle;Event.Epoch=Next.Epoch;Event.SampledAtServerSec=Next.SampledAtSec;
                if(Delta<0&&bNewHit){Event.HitAtMs=NewHitAtMs;Event.HitId=Next.RecentHitId;Event.HitFlags=Unit.HitFlags;}
            }
            // ST-02: a new visible hit the shield took whole lost no health, so no number tells it; "吸收" does (also when
            // the target's regen between samples stayed under the heal tolerance).
            else if(Delta>=0&&double(Delta)<=Tolerance&&!bNewDummyHit&&Next.RecentHitId.IsValid()&&Last->RecentHitId!=Next.RecentHitId
                &&(Unit.HitFlags&LDObservation::ShieldAbsorbed)!=0)
            {
                FEvent& Event=Out.AddDefaulted_GetRef();
                Event.Kind=EKind::Absorbed;Event.Amount=1;
                Event.bOwn=false;Event.Handle=Next.Handle;Event.Epoch=Next.Epoch;Event.SampledAtServerSec=Next.SampledAtSec;
                Event.HitAtMs=NewHitAtMs;Event.HitId=Next.RecentHitId;Event.HitFlags=Unit.HitFlags;
            }
        }
        Seen.Add(Next);
    }
    Units=MoveTemp(Seen);
    bFrame=true;FrameGeneration=Frame->Generation;FrameRevision=Frame->Revision;
}

ELDAudioCue LDWorldFeedback::CueOf(EKind Kind)
{
    return Kind==EKind::Heal||Kind==EKind::UnitHeal?ELDAudioCue::HealBurst:Kind==EKind::ShieldGain?ELDAudioCue::ShieldGain:ELDAudioCue::None;
}

// #198: stat points earned so far are the unspent ones plus every point already allocated.
int64 LDWorldFeedback::PointsEarned(const FLDProgressionView& Progression)
{
    // Shop spending leaves the unspent points but not the earned ones.
    int64 Earned=FMath::Max<int64>(0,Progression.UnspentPoints)+FMath::Max<int64>(0,Progression.ShopSpentPoints);
    for(const FLDStatPointsView& Stat:Progression.StatPoints){Earned+=FMath::Max(0,Stat.Points);}
    return Earned;
}
FVector2D LDWorldFeedback::OffChrome(const FBox2D& Rect,TConstArrayView<FBox2D> Chrome,double Reach,const FVector2D& Screen)
{
    const auto Overlaps=[](const FBox2D& A,const FBox2D& B){return A.Min.X<B.Max.X&&A.Max.X>B.Min.X&&A.Min.Y<B.Max.Y&&A.Max.Y>B.Min.Y;};
    const auto Clear=[&](const FVector2D& Delta)
    {
        const FBox2D Moved(Rect.Min+Delta,Rect.Max+Delta);
        for(const FBox2D& Box:Chrome){if(Overlaps(Moved,Box)){return false;}}
        return true;
    };
    if(Clear(FVector2D::ZeroVector)){return FVector2D::ZeroVector;}
    constexpr double Margin=2.;
    FVector2D Best=FVector2D::ZeroVector;
    double BestSize=Reach;
    bool bFound=false;
    // Every region's edges are candidates: clearing one region can mean stepping past a neighbour it does not touch.
    for(const FBox2D& Box:Chrome)
    {
        for(const FVector2D& Step:{FVector2D(0.,Box.Min.Y-Rect.Max.Y-Margin),FVector2D(0.,Box.Max.Y-Rect.Min.Y+Margin),
            FVector2D(Box.Min.X-Rect.Max.X-Margin,0.),FVector2D(Box.Max.X-Rect.Min.X+Margin,0.)})
        {
            const double StepSize=Step.Size();
            const FBox2D Moved(Rect.Min+Step,Rect.Max+Step);
            const bool bOnScreen=Moved.Min.X>=0.&&Moved.Min.Y>=0.&&Moved.Max.X<=Screen.X&&Moved.Max.Y<=Screen.Y;
            if(StepSize<=BestSize&&bOnScreen&&Clear(Step)){Best=Step;BestSize=StepSize;bFound=true;}
        }
    }
    return bFound?Best:FVector2D::ZeroVector;
}
int32 LDWorldFeedback::DamageTier(int64 DamageP2,int64 MaxHpP2)
{
    if(DamageP2<=0||MaxHpP2<=0){return 0;}
    const double Share=double(DamageP2)/double(MaxHpP2);
    return Share>=.6?3:Share>=.3?2:Share>=.1?1:0;
}

float LDWorldFeedback::DamageTierScale(int32 Tier)
{
    static const float Scales[]={1.f,1.25f,1.55f,1.9f};
    return Scales[FMath::Clamp(Tier,0,3)];
}

float LDWorldFeedback::NumberScale(double Age,float LifeProgress)
{
    if(Age<SettleSeconds){return FMath::Lerp(BirthScale,1.f,LDTween::Progress(Age,SettleSeconds,LDTween::ECurve::EaseOut));}
    return FMath::Lerp(1.f,LeaveScale,FMath::Clamp((LifeProgress-.6f)/.4f,0.f,1.f));
}

FString LDWorldFeedback::Text(const FEvent& Event)
{
    switch(Event.Kind)
    {
    case EKind::DamageTaken: case EKind::UnitDamage: return FString::Printf(TEXT("-%lld"),Event.Amount);
    case EKind::RecoveryPack: return TEXT("+");
    case EKind::Heal: case EKind::UnitHeal: return FString::Printf(TEXT("+%lld"),Event.Amount);
    case EKind::ShieldGain: return FString::Printf(TEXT("+%lld %s"),Event.Amount,LDTerms::Shield);
    case EKind::ShieldAbsorbed: return FString::Printf(TEXT("-%lld %s"),Event.Amount,LDTerms::Shield);
    case EKind::Experience: return FString::Printf(TEXT("+%lld %s"),Event.Amount,LDTerms::Experience);
    case EKind::LevelUp: return LDTerms::LevelUp(Event.Level);
    case EKind::Kill: return LDTerms::KillFloat(Event.Name.IsEmpty()?FString(LDTerms::UnknownVictim):Event.Name);
    case EKind::UnitCast: return Event.Name.IsEmpty()?FString(TEXT("施法！")):Event.Name+TEXT("！");
    // A reaction's line counts up beside its target's bar ("发酵 ×3", ReactionCountText), so its name carries no "！".
    case EKind::UnitReaction: return Event.Name;
    case EKind::DealtConfirm: return LDHitFeel::Word(Event.HitFlags);
    case EKind::ChainEnd: return LDTerms::ChainEndFloat(int32(Event.Amount));
    case EKind::Resisted: return LDTerms::Resisted;
    case EKind::Immune: return LDTerms::Immune;
    case EKind::Absorbed: return LDTerms::Absorbed;
    case EKind::Missed: return LDTerms::Missed;
    case EKind::DashStopped: return LDTerms::DashStopped;
    case EKind::Relocated: return LDTerms::Relocated;
    }
    return FString();
}

FString LDWorldFeedback::ReactionText(const FEvent& Event,bool bFirstMatch,uint16& SeenReactions)
{
    static_assert(LDCombatReactionCount<=16);
    if(bFirstMatch&&Event.Amount>0&&Event.Amount<LDCombatReactionCount&&Event.Element>0&&Event.Element<LDCombatElementCount
        &&!(SeenReactions&(1u<<Event.Amount)))
    {
        for(uint8 Previous=1;Previous<LDCombatElementCount;++Previous)
        {
            if(int64(LDCombatElements::ReactionOf(ELDCombatElement(Previous),ELDCombatElement(Event.Element)))!=Event.Amount){continue;}
            SeenReactions|=uint16(1u<<Event.Amount);
            return LDHUD::ElementGlyph(Previous)+TEXT(" + ")+LDHUD::ElementGlyph(Event.Element)+TEXT(" → ")+Event.Name;
        }
    }
    return Text(Event);
}

FString LDWorldFeedback::ReactionCountText(const FString& Name,int32 Count)
{
    return Count>1?FString::Printf(TEXT("%s ×%d"),*Name,Count):Name;
}

LDWorldFeedback::EUnitHold LDWorldFeedback::UnitHold(bool bPresented,bool bPresentationClock,double PresentationAtServerSec,double SampledAtServerSec,double HeldSeconds)
{
    if(!bPresented){return EUnitHold::Drop;}
    // Both times are on the authority sample scale; the hold limit is local presentation time.
    return !bPresentationClock||PresentationAtServerSec>=SampledAtServerSec||HeldSeconds>=UnitHoldMaxSeconds?EUnitHold::Release:EUnitHold::Hold;
}

namespace
{
constexpr double WorldFeedbackMergeSeconds=.15;
constexpr double WorldFeedbackPopSeconds=.12;
// A number's lane stays taken while it is still near the start of its rise.
constexpr double WorldFeedbackLaneSeconds=.5;
// Ticks stop while the root collapses the layer (menu, Settings); a longer pause than this re-primes body and units.
constexpr double WorldFeedbackResumeSeconds=1.;
constexpr int32 WorldFeedbackMaxFloaters=32;
constexpr int32 WorldFeedbackLanes=5;
constexpr int32 WorldFeedbackRewardRows=6;
// Rows of merged reaction lines right of one target's bar.
constexpr int32 WorldFeedbackReactionRows=3;
// The reaction line's gap right of the bar's end (Slate units at 1080p).
constexpr float WorldFeedbackReactionGap=6.f;
// Heights above the body centre (cm): the own bars and readiness pips rest on +120 (LDWorldLabels) in a block 26 units
// tall (a 14 bar, a 5 momentum bar, their gap and rims), and so do a unit's label rows; rewards sit beside the own body,
// a unit's numbers at its chest.
constexpr double WorldFeedbackBarsCm=120.;
constexpr double WorldFeedbackRewardCm=60.;
constexpr double WorldFeedbackUnitNumberCm=40.;
// Slate units at the 1080p reference; text-relative distances also scale with the text preference.
constexpr float WorldFeedbackOwnBarsHeight=26.f;
constexpr float WorldFeedbackClearGap=4.f;
constexpr float WorldFeedbackRise=44.f;
constexpr float WorldFeedbackRewardRise=26.f;
constexpr float WorldFeedbackLaneGap=28.f;
constexpr float WorldFeedbackLaneStep=72.f;
constexpr float WorldFeedbackRewardGap=44.f;
// A unit's numbers start right or left of its body, the near edge this far from its centre, then step outward.
constexpr float WorldFeedbackUnitSideGap=34.f;
constexpr float WorldFeedbackUnitStep=46.f;
constexpr int32 WorldFeedbackUnitSteps=3;
constexpr float WorldFeedbackCullMargin=160.f;
// The own confirmation word: ahead of the own body along its facing at chest height, short-lived with a hard pop.
constexpr double WorldFeedbackWordAheadCm=90.;
constexpr double WorldFeedbackWordCm=70.;
constexpr double WorldFeedbackWordSeconds=.45;
constexpr double WorldFeedbackWordPopSeconds=.08;
constexpr double WorldFeedbackWordShakeSeconds=.05;
constexpr float WorldFeedbackWordRise=14.f;
// Level-up effect around the own feet: two expanding rings and rising light streaks.
constexpr double WorldFeedbackRingSeconds=.9;
constexpr double WorldFeedbackRingDelay=.25;
constexpr double WorldFeedbackRingFromCm=40.;
constexpr double WorldFeedbackRingToCm=170.;
constexpr int32 WorldFeedbackRingPoints=32;
constexpr int32 WorldFeedbackRings=2;
constexpr double WorldFeedbackStreakSeconds=1.2;
constexpr double WorldFeedbackStreakTopCm=220.;
constexpr double WorldFeedbackStreakLengthCm=90.;
constexpr double WorldFeedbackStreakRadiusCm=55.;
constexpr int32 WorldFeedbackStreaks=6;
constexpr double WorldFeedbackEffectSeconds=1.2;
constexpr float WorldFeedbackEffectThickness=3.f;
// UI-18: the longest step a float takes off the HUD chrome (Slate units at the 1080p reference, times the text scale).
constexpr double WorldFeedbackChromeReach=140.;

struct FWorldFeedbackLook
{
    FLinearColor Ink;
    int32 FontSize;
};
FWorldFeedbackLook WorldFeedbackLookOf(LDWorldFeedback::EKind Kind)
{
    switch(Kind)
    {
    case LDWorldFeedback::EKind::DamageTaken: return {LDHUDStyle::DamageTaken,LDHUDStyle::TypeTitle};
    // The own dealt damage is full size, like the damage taken (other units' damage never floats).
    case LDWorldFeedback::EKind::UnitDamage: return {LDHUDStyle::DamageDealt,LDHUDStyle::TypeTitle};
    case LDWorldFeedback::EKind::RecoveryPack: return {LDInk::FloatRecovery, LDHUDStyle::TypeTitle};
    case LDWorldFeedback::EKind::Heal: case LDWorldFeedback::EKind::UnitHeal: return {LDHUDStyle::Heal,LDHUDStyle::TypeLabel};
    case LDWorldFeedback::EKind::ShieldGain: return {LDHUDStyle::ShieldGain,LDHUDStyle::TypeLabel};
    case LDWorldFeedback::EKind::ShieldAbsorbed: return {LDHUDStyle::Shield,LDHUDStyle::TypeLabel};
    case LDWorldFeedback::EKind::Experience: return {LDHUDStyle::ExperienceGain,LDHUDStyle::TypeBody};
    case LDWorldFeedback::EKind::UnitCast: return {LDInk::FloatCast,LDHUDStyle::TypeTitle};
    case LDWorldFeedback::EKind::UnitReaction: return {LDInk::FloatReaction,LDHUDStyle::TypeTitle};
    case LDWorldFeedback::EKind::ChainEnd: return {LDInk::FloatChainEnd,LDHUDStyle::TypeTitle};
    case LDWorldFeedback::EKind::Resisted: case LDWorldFeedback::EKind::Immune: return {LDInk::FloatResist,LDHUDStyle::TypeLabel};
    case LDWorldFeedback::EKind::Absorbed: return {LDHUDStyle::Shield,LDHUDStyle::TypeLabel};
    case LDWorldFeedback::EKind::Missed: case LDWorldFeedback::EKind::DashStopped: case LDWorldFeedback::EKind::Relocated:
        return {LDInk::FloatPlain,LDHUDStyle::TypeLabel};
    default: return {LDHUDStyle::Celebration,LDHUDStyle::TypeBanner};
    }
}
// Spec §12: a reaction's name floats in the colour of the element that set it off (ELDCombatElement 1..6, carried with the
// cue: the pair alone cannot tell which side came last).
FLinearColor WorldFeedbackReactionInk(uint8 Element)
{
    static const FLinearColor Inks[]={FLinearColor::White,LDInk::FloatFire,LDInk::FloatWater,LDInk::FloatShock,
        LDInk::FloatChill,LDInk::FloatRot,LDInk::FloatPhysical};
    return Element<UE_ARRAY_COUNT(Inks)?Inks[Element]:FLinearColor::White;
}
bool WorldFeedbackIsReward(LDWorldFeedback::EKind Kind){return Kind==LDWorldFeedback::EKind::Experience;}
bool WorldFeedbackSameAnchor(const LDWorldFeedback::FEvent& First,const LDWorldFeedback::FEvent& Second)
{return First.bOwn==Second.bOwn&&(First.bOwn||(First.Handle==Second.Handle&&First.Epoch==Second.Epoch));}
float WorldFeedbackEaseOut(float Progress)
{
    const float Rest=1.f-FMath::Clamp(Progress,0.f,1.f);
    return 1.f-Rest*Rest*Rest;
}
// Pop-in scale. It is drawn as a render transform over the line's one rasterized size, so a smooth pop adds no glyph sizes
// to the font atlas.
float WorldFeedbackPop(double Age,double Seconds,float From)
{
    if(Age<0.||Age>=Seconds){return 1.f;}
    return FMath::Lerp(From,1.f,float(Age/Seconds));
}
// The interface's bold figures at the local text scale. The outline fades with the line: Slate draws a text
// outline in its own colour, not the tint's opacity.
FSlateFontInfo WorldFeedbackFont(int32 Size,float TextScale,int32 OutlineSize,float Alpha)
{
    FFontOutlineSettings Outline;Outline.OutlineSize=OutlineSize;Outline.OutlineColor=LDHUDStyle::Rim;Outline.OutlineColor.A*=Alpha;
    return LDUIFonts::Font(LDUIFonts::ERole::Number,float(FMath::Max(1,FMath::RoundToInt(float(Size)*TextScale))),Outline);
}
}

void ULDWorldFeedback::SetLabelLayer(const ULDWorldLabels* UnderLayer)
{
    LabelLayer=UnderLayer;
}

void ULDWorldFeedback::ClearShown()
{
    Held.Reset();
    Floaters.Reset();
    Sparks.Reset();
    LevelUpAt=-1.;
}

void ULDWorldFeedback::Present(const LDWorldFeedback::FEvent& Event,double Now)
{
    using LDWorldFeedback::EKind;
    // A cast reads as its caster's read bar and 免疫 / 抵抗 as a tag beside the bar (ULDWorldLabels): neither floats.
    if(Event.Kind==EKind::UnitCast||Event.Kind==EKind::Immune||Event.Kind==EKind::Resisted){return;}
    // A confirmation word never merges or takes a number lane: each receipt pops its own word in front of the body. Only
    // the words that say something (破盾！ 暴击！ 终结！); an ordinary hit is told by its sound and its number.
    if(Event.Kind==EKind::DealtConfirm)
    {
        if(!LDHitFeel::Read().bWords||LDHitFeel::TierOf(Event.HitFlags)==LDHitFeel::ETier::Normal){return;}
        Floaters.RemoveAll([](const LDWorldFeedback::FFloater& Shown){return Shown.Event.Kind==EKind::DealtConfirm;});
        LDWorldFeedback::FFloater& Word=Floaters.AddDefaulted_GetRef();
        Word.Event=Event;Word.Text=LDWorldFeedback::Text(Event);Word.BornAt=Now;Word.PopAt=Now;
        while(Floaters.Num()>WorldFeedbackMaxFloaters){Floaters.RemoveAt(0);}
        return;
    }
    // The own kill is the HUD's on-air K.O. moment (ULDHUD::PaintMoments), never a banner over the body.
    if(Event.Kind==EKind::Kill){return;}
    // A level-up's words are the HUD's personal lane and level flip (APP_SPEC §7 通知三层); here only the rings round the feet.
    if(Event.Kind==EKind::LevelUp){LevelUpAt=Now;return;}
    // A reaction merges per target: the same reaction on the same body while its line shows counts up ("发酵 ×3") and
    // shows again; another reaction takes the next row. Its line is pinned right of the target's bar.
    if(Event.Kind==EKind::UnitReaction)
    {
        if(LDWorldFeedback::FFloater* Again=Floaters.FindByPredicate([&Event,Now](const LDWorldFeedback::FFloater& Shown)
            {return Shown.Event.Kind==EKind::UnitReaction&&Shown.Event.Amount==Event.Amount&&WorldFeedbackSameAnchor(Shown.Event,Event)
                &&Now-Shown.BornAt<LDHUDStyle::FloatSeconds;}))
        {
            ++Again->Count;Again->Text=LDWorldFeedback::ReactionCountText(Again->Event.Name,Again->Count);
            Again->BornAt=Now;Again->PopAt=Now;Again->LastAddAt=Now;
            return;
        }
        int32 Row=0;
        while(Row<WorldFeedbackReactionRows&&Floaters.ContainsByPredicate([&Event,Now,Row](const LDWorldFeedback::FFloater& Shown)
            {return Shown.Event.Kind==EKind::UnitReaction&&Shown.Lane==Row&&WorldFeedbackSameAnchor(Shown.Event,Event)&&Now-Shown.BornAt<LDHUDStyle::FloatSeconds;}))
        {++Row;}
        LDWorldFeedback::FFloater& Line=Floaters.AddDefaulted_GetRef();
        Line.Event=Event;Line.BornAt=Now;Line.PopAt=Now;Line.LastAddAt=Now;Line.Lane=Row<WorldFeedbackReactionRows?Row:0;
        Line.Text=LDWorldFeedback::ReactionText(Event,LDFirstMatchGuide::IsActive(),GuidedReactions);
        while(Floaters.Num()>WorldFeedbackMaxFloaters){Floaters.RemoveAt(0);}
        return;
    }
    // A visible unit's number floats only for the own damage (LDWorldFeedback::RollingMergeSeconds): its hit is an own
    // damage-over-time tick (an owner-only periodic receipt) or lands at an own hit receipt's instant. Anything else
    // (other units hurting each other) floats nothing. Damage over time, dealt per target or taken per source, rolls into
    // one growing number.
    bool bRolling=false;
    if(!Event.bOwn&&(Event.Kind==EKind::UnitDamage||Event.Kind==EKind::Absorbed))
    {
        const bool bOwnTick=Tracker.PeriodicDealtOn(Event.Handle,Event.HitId);
        if(!bOwnTick&&!(Event.HitAtMs>0&&Tracker.DealtAt(Event.HitAtMs))){return;}
        bRolling=bOwnTick&&Event.Kind==EKind::UnitDamage;
        // A blow of the own body sparks on the unit it struck; its damage-over-time ticks do not.
        if(!bOwnTick&&!Sparks.ContainsByPredicate([&Event,Now](const LDWorldFeedback::FSpark& Shown){return Shown.Handle==Event.Handle&&Now-Shown.BornAt<.08;}))
        {Sparks.Add(LDWorldFeedback::FSpark{Event.Handle,Event.Epoch,Now});}
    }
    else if(Event.bOwn&&Event.Kind==EKind::DamageTaken&&Event.PeriodicSource!=0){bRolling=true;}
    if(bRolling)
    {
        if(LDWorldFeedback::FFloater* Rolling=Floaters.FindByPredicate([&Event,Now](const LDWorldFeedback::FFloater& Shown)
            {return Shown.bRolling&&Shown.Event.Kind==Event.Kind&&Shown.Event.PeriodicSource==Event.PeriodicSource
                &&WorldFeedbackSameAnchor(Shown.Event,Event)&&Now-Shown.LastAddAt<=LDWorldFeedback::RollingMergeSeconds;}))
        {
            Rolling->Event.Amount+=Event.Amount;Rolling->Event.Tier=FMath::Max(Rolling->Event.Tier,Event.Tier);
            Rolling->Text=LDWorldFeedback::Text(Rolling->Event);Rolling->PopAt=Now;Rolling->LastAddAt=Now;
            return;
        }
    }
    // Damage and heal numbers landing together read as one: a same-kind event at the same anchor within the merge window
    // adds up and pops the number again without restarting its rise. Each reward publication keeps its own lines.
    const bool bReward=WorldFeedbackIsReward(Event.Kind);
    LDWorldFeedback::FFloater* Same=bReward||bRolling||Event.Kind==LDWorldFeedback::EKind::ChainEnd?nullptr:Floaters.FindByPredicate([&Event,Now](const LDWorldFeedback::FFloater& Shown)
    {return !Shown.bRolling&&Shown.Event.Kind==Event.Kind&&WorldFeedbackSameAnchor(Shown.Event,Event)&&Now-Shown.BornAt<=WorldFeedbackMergeSeconds;});
    if(Same)
    {
        Same->Event.Amount+=Event.Amount;Same->Event.HitFlags|=Event.HitFlags;Same->Text=LDWorldFeedback::Text(Same->Event);Same->PopAt=Now;
        return;
    }
    int32 Lane=0;
    if(bReward)
    {
        // A reward line starts below every reward line still shown, which rise away from it, so lines never overlap.
        for(const LDWorldFeedback::FFloater& Shown:Floaters)
        {if(WorldFeedbackIsReward(Shown.Event.Kind)&&Now-Shown.BornAt<LDHUDStyle::FloatSeconds){Lane=FMath::Max(Lane,Shown.Lane+1);}}
        if(Lane>=WorldFeedbackRewardRows){Lane=0;}
    }
    else if(!Event.bOwn)
    {
        // Consecutive numbers at one unit alternate right and left of its body; on that side each takes the nearest step
        // not held by a number still near its start.
        const LDWorldFeedback::FFloater* Latest=nullptr;
        for(const LDWorldFeedback::FFloater& Shown:Floaters)
        {
            if(WorldFeedbackSameAnchor(Shown.Event,Event)&&Now-Shown.BornAt<LDHUDStyle::FloatSeconds&&(!Latest||Shown.BornAt>=Latest->BornAt))
            {Latest=&Shown;}
        }
        const int32 Side=Latest?1-Latest->Lane%2:0;
        int32 Step=0;
        for(;Step<WorldFeedbackUnitSteps;++Step)
        {
            const int32 Candidate=Step*2+Side;
            const bool bTaken=Floaters.ContainsByPredicate([&Event,Now,Candidate](const LDWorldFeedback::FFloater& Shown)
            {return Shown.Lane==Candidate&&WorldFeedbackSameAnchor(Shown.Event,Event)&&Now-Shown.BornAt<WorldFeedbackLaneSeconds;});
            if(!bTaken){break;}
        }
        Lane=(Step==WorldFeedbackUnitSteps?0:Step)*2+Side;
    }
    else
    {
        // Own numbers take the first lane not held by a number still near its start.
        for(;Lane<WorldFeedbackLanes;++Lane)
        {
            const bool bTaken=Floaters.ContainsByPredicate([&Event,Now,Lane](const LDWorldFeedback::FFloater& Shown)
            {return Shown.Lane==Lane&&!WorldFeedbackIsReward(Shown.Event.Kind)&&WorldFeedbackSameAnchor(Shown.Event,Event)&&Now-Shown.BornAt<WorldFeedbackLaneSeconds;});
            if(!bTaken){break;}
        }
        if(Lane==WorldFeedbackLanes){Lane=0;}
    }
    LDWorldFeedback::FFloater& Floater=Floaters.AddDefaulted_GetRef();
    Floater.Event=Event;Floater.BornAt=Now;Floater.PopAt=Now;Floater.LastAddAt=Now;Floater.Lane=Lane;Floater.bRolling=bRolling;
    Floater.Text=LDWorldFeedback::Text(Event);
#if WITH_DEV_AUTOMATION_TESTS
    if(bReward){DevRewards.Add(Floater.Text);}
#endif
    while(Floaters.Num()>WorldFeedbackMaxFloaters){Floaters.RemoveAt(0);}
}

void LDWorldFeedback::MakeSample(const ALDPlayerController& PC,const ALDGameState& Public,const FLDDemoContentDefinitions* Content,FSample& Out)
{
    const FLDOwnerState& Own=PC.OwnerState;
    const ALDWorldViewRelay* Relay=Own.LifePhase==ELDLifePhase::Alive?PC.LocalView():nullptr;
    const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
    const FLDCombatOwnerView& Combat=PC.CombatView;
    Out=FSample();
    Out.Match=Own.Match;Out.Life=Own.Life;Out.LifePhase=Own.LifePhase;Out.Self=Own.ContenderId;
    Out.OwnCombat=Own.Life!=0&&Combat.bHasBody&&Combat.Generation==Own.Match&&Combat.Life==Own.Life?&Combat:nullptr;
    Out.Progression=PC.ReadOwnProgression();
    if(Content){Out.Parameters=&Content->Parameters;}
    Out.KillFeed=&Public.KillFeed;Out.PublicGeneration=Public.PublicMatch.Generation;
    Out.bClock=PC.ReadDemoAuthorityTimeMs(Out.NowMs);
    Out.Frame=Read.Frame&&Read.Status==ELDObservedViewStatus::Current&&Read.Frame->MatchGeneration==Own.Match&&Read.Frame->ObserverLife==Own.Life?Read.Frame:nullptr;
    const ALDGameState* PublicState=&Public;
    Out.RosterName=[PublicState](const FGuid& Contender){return LDHUD::RosterName(PublicState->DemoLobby,Contender);};
    Out.CastName=[Content](uint8 Ability){return LDHUD::AbilityName(Content,Ability);};
    Out.MonsterCastName=[Content](uint8 Creature)
    {if(Content){for(const auto& M:Content->Monsters){if(M.NativeId==Creature){return M.Skill.Name;}}}return FString();};
}

void ULDWorldFeedback::NativeTick(const FGeometry& Geometry,float Delta)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldFeedback_Tick);
    Super::NativeTick(Geometry,Delta);
    if(!bDisplayContentTried)
    {
        // Missing content stays visible: a cast then reads by its stable id (未知技能 #n).
        bDisplayContentTried=true;FString Error;
        if(!LDDemoEntry::LoadRuntimeContent(DisplayContent,Error)||!DisplayContent){DisplayContent.Reset();UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_FEEDBACK_CONTENT_UNAVAILABLE %s"),*Error);}
    }
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());const UWorld* World=GetWorld();
    const ALDGameState* Public=World?World->GetGameState<ALDGameState>():nullptr;
    if(!PC||!Public){return;}
    // Local presentation time only; it is never compared with an authority deadline.
    const double Now=World->GetRealTimeSeconds();
    if(LastTickAt>=0.&&Now-LastTickAt>WorldFeedbackResumeSeconds){Tracker.Interrupt();Held.Reset();}
    LastTickAt=Now;
    const FLDOwnerState& Own=PC->OwnerState;
    if(Own.Match==0||Own.Match!=Public->PublicMatch.Generation){ClearShown();return;}
#if WITH_DEV_AUTOMATION_TESTS
    if(Own.Match!=DevRewardsMatch){DevRewardsMatch=Own.Match;DevRewards.Reset();}
#endif
    // Shown feedback belongs to one match and life; a new one starts clean.
    if(Own.Match!=ShownMatch){GuidedReactions=0;}
    if(Own.Match!=ShownMatch||Own.Life!=ShownLife){ShownMatch=Own.Match;ShownLife=Own.Life;ClearShown();}
    const ALDWorldViewRelay* Relay=Own.LifePhase==ELDLifePhase::Alive?PC->LocalView():nullptr;
    LDWorldFeedback::FSample Sample;
    LDWorldFeedback::MakeSample(*PC,*Public,DisplayContent?&DisplayContent->Get():nullptr,Sample);
    const FLDWorldView* Frame=Sample.Frame;
    TArray<LDWorldFeedback::FEvent> Events;
    Tracker.Observe(Sample,Events);
    for(const LDWorldFeedback::FEvent& Event:Events)
    {
        if(Event.bOwn){Present(Event,Now);LDWidgets::PlayCue(this,LDWorldFeedback::CueOf(Event.Kind));continue;}
        LDWorldFeedback::FHeldNumber& Waiting=Held.AddDefaulted_GetRef();Waiting.Event=Event;Waiting.QueuedAt=Now;
    }
    while(Held.Num()>WorldFeedbackMaxFloaters){Held.RemoveAt(0);}
    // A unit's number shows when the relay poses the frame that produced it, together with the delayed hit pose.
    double PresentationAt=0.;
    const bool bPresentationClock=Relay&&Relay->ReadPresentationTime(PresentationAt);
    for(int32 Index=0;Index<Held.Num();)
    {
        const LDWorldFeedback::FHeldNumber& Waiting=Held[Index];
        FVector Presented;
        const bool bPresented=Frame&&Relay->ReadPresentedLocation(Waiting.Event.Handle,Waiting.Event.Epoch,Presented);
        const LDWorldFeedback::EUnitHold Hold=LDWorldFeedback::UnitHold(bPresented,bPresentationClock,PresentationAt,Waiting.Event.SampledAtServerSec,Now-Waiting.QueuedAt);
        if(Hold==LDWorldFeedback::EUnitHold::Hold){++Index;continue;}
        if(Hold==LDWorldFeedback::EUnitHold::Release)
        {
            Present(Waiting.Event,Now);
            // A visible unit's heal sounds where the number rises, with its delayed pose.
            const ELDAudioCue Cue=LDWorldFeedback::CueOf(Waiting.Event.Kind);
            ULDAudioSubsystem* Audio=Cue!=ELDAudioCue::None&&bPresented&&GetGameInstance()?GetGameInstance()->GetSubsystem<ULDAudioSubsystem>():nullptr;
            if(Audio){Audio->PlayAt(Cue,Presented,LDAudioFeel::OtherGain);}
        }
        Held.RemoveAt(Index);
    }
    // A unit's numbers vanish with its presentation (no LastSeen); every other line ends with its own local timeline.
    Floaters.RemoveAll([Now,Frame,Relay](const LDWorldFeedback::FFloater& Shown)
    {
        FVector Presented;
        return Now-(Shown.bRolling?Shown.LastAddAt:Shown.BornAt)>=LDHUDStyle::FloatSeconds
            ||(!Shown.Event.bOwn&&(!Frame||!Relay->ReadPresentedLocation(Shown.Event.Handle,Shown.Event.Epoch,Presented)));
    });
    Sparks.RemoveAll([Now](const LDWorldFeedback::FSpark& Shown){return Now-Shown.BornAt>=LDWorldFeedback::SparkRingSeconds;});
    if(LevelUpAt>=0.&&Now-LevelUpAt>=WorldFeedbackEffectSeconds){LevelUpAt=-1.;}
}

int32 ULDWorldFeedback::NativePaint(const FPaintArgs& A,const FGeometry& G,const FSlateRect& C,FSlateWindowElementList& E,int32 L,const FWidgetStyle& S,bool Enabled) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldFeedback_Paint);
    const int32 Base=Super::NativePaint(A,G,C,E,L,S,Enabled);
    const UWorld* World=GetWorld();
    // The own screen edge flash of a kill, critical hit or broken shield: a tinted vignette under every line.
    if(const ULDImpactFxSubsystem* Impacts=World?World->GetSubsystem<ULDImpactFxSubsystem>():nullptr)
    {
        FLinearColor Edge;
        const float EdgeAlpha=Impacts->ScreenFlashAlpha(Edge);
        if(EdgeAlpha>0.f&&Impacts->GetScreenEdge())
        {
            if(EdgeBrush.GetResourceObject()!=Impacts->GetScreenEdge()){EdgeBrush.SetResourceObject(Impacts->GetScreenEdge());}
            EdgeBrush.DrawAs=ESlateBrushDrawType::Image;
            Edge.A=EdgeAlpha;
            FSlateDrawElement::MakeBox(E,Base+1,G.ToPaintGeometry(),&EdgeBrush,ESlateDrawEffect::None,Edge);
        }
    }
    if(Floaters.IsEmpty()&&Sparks.IsEmpty()&&LevelUpAt<0.){return Base;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ALDGameState* Public=World?World->GetGameState<ALDGameState>():nullptr;
    FSlateRenderer* Renderer=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetRenderer():nullptr;
    if(!PC||!Public||!Renderer){return Base;}
    const bool bDuel=LDRuleset::OfWorld(World)==ELDRuleset::Brawl;
    const FLDOwnerState& Own=PC->OwnerState;
    // Only for the living owner of the running match and life that the shown feedback belongs to.
    if(Own.LifePhase!=ELDLifePhase::Alive||Own.Match==0||Own.Match!=Public->PublicMatch.Generation||Own.Match!=ShownMatch||Own.Life!=ShownLife){return Base;}
    int32 ViewW=0,ViewH=0;PC->GetViewportSize(ViewW,ViewH);
    if(ViewW<=0||ViewH<=0){return Base;}
    // Viewport pixels to local units: the layer fills the viewport, so this also removes the DPI scale.
    const FVector2f Size=G.GetLocalSize();const float ToLocalX=Size.X/float(ViewW),ToLocalY=Size.Y/float(ViewH);
    const FLDWorldProjector Projector(PC);
    auto Project=[&Projector,ToLocalX,ToLocalY](const FVector& Point,FVector2f& Projected)
    {
        FVector2D Screen;
        if(!Projector.Project(Point,Screen)){return false;}
        Projected=FVector2f(float(Screen.X)*ToLocalX,float(Screen.Y)*ToLocalY);
        return true;
    };
    auto OnScreen=[Size](const FVector2f& Spot)
    {
        return Spot.X>-WorldFeedbackCullMargin&&Spot.X<Size.X+WorldFeedbackCullMargin&&Spot.Y>-WorldFeedbackCullMargin&&Spot.Y<Size.Y+WorldFeedbackCullMargin;
    };
    const double Now=World->GetRealTimeSeconds();
    const float TextScale=PC->Controls?PC->Controls->TextScale:1.f;
    const TSharedRef<FSlateFontMeasure> FontMeasure=Renderer->GetFontMeasureService();
    // One line whose bottom edge rests on Anchor.Y; AlignX 0, .5 or 1 puts Anchor.X at its left edge, centre or right
    // edge, and Scale grows the line from that point. Returns the unscaled extent. Scale is a render transform: Slate
    // rasterizes text at its layout scale only, so a pop never adds glyph sizes to the font atlas (a full atlas flushes the
    // font cache and invalidates every widget).
    auto Draw=[&](int32 Layer,const FString& Line,const FSlateFontInfo& Font,const FLinearColor& Ink,const FVector2f& Anchor,float AlignX,float Scale)
    {
        const FVector2f Extent=FontMeasure->Measure(Line,Font);
        const FVector2f Corner(Anchor.X-Extent.X*AlignX,Anchor.Y-Extent.Y);
        FSlateDrawElement::MakeText(E,Base+Layer,G.ToPaintGeometry(Extent,FSlateLayoutTransform(Corner),FSlateRenderTransform(Scale),FVector2f(AlignX,1.f)),
            Line,Font,ESlateDrawEffect::None,Ink);
        return Extent;
    };
    // UI-18: a float that would sit on the HUD chrome (the reserved areas the world labels and edge marks avoid) steps
    // just off it, when a short step does. Measured at the pop's peak scale, and the first step taken is kept for the
    // float's life, so a popping or rising float never flips sides.
    TArray<FBox2D> Chrome;
    if(PC->HUDUI)
    {for(const FSlateRect& Area:PC->HUDUI->WorldLabelReservedAreas(G)){Chrome.Emplace(FVector2D(Area.Left,Area.Top),FVector2D(Area.Right,Area.Bottom));}}
    // The site plates and edge marks the world labels just drew (same full-viewport canvas, so the same local units).
    if(const ULDWorldLabels* UnderLayer=LabelLayer.Get();UnderLayer&&UnderLayer->IsVisible()){Chrome.Append(UnderLayer->DrawnSitePlates());}
    auto SteppedOffChrome=[&](const LDWorldFeedback::FFloater& Floater,const FSlateFontInfo& Font,const FVector2f& Anchor,float AlignX,float PeakScale)
    {
        if(!Floater.ChromeStep.IsZero()){return Anchor+FVector2f(Floater.ChromeStep);}
        if(Chrome.IsEmpty()){return Anchor;}
        const FVector2f Extent=FontMeasure->Measure(Floater.Text,Font)*PeakScale;
        const FVector2D Min(Anchor.X-Extent.X*AlignX,Anchor.Y-Extent.Y);
        Floater.ChromeStep=LDWorldFeedback::OffChrome(FBox2D(Min,Min+FVector2D(Extent)),Chrome,WorldFeedbackChromeReach*TextScale,FVector2D(Size));
        return Anchor+FVector2f(Floater.ChromeStep);
    };
    const ACharacter* Body=Cast<ACharacter>(PC->GetPawn());
    FVector2f NumberAt=FVector2f::ZeroVector,RewardAt=FVector2f::ZeroVector,WordAt=FVector2f::ZeroVector;
    bool bNumbers=false,bRewards=false,bWords=false;
    if(Body)
    {
        // Own numbers start just above the block of own bars and readiness pips, whose bottom rests on the +120 cm anchor,
        // so they clear it at every camera distance.
        const FVector Centre=Body->GetActorLocation();
        FVector2f BarsAt=FVector2f::ZeroVector;
        bNumbers=Project(Centre+FVector(0.,0.,WorldFeedbackBarsCm),BarsAt)&&OnScreen(BarsAt);
        if(bNumbers){NumberAt=FVector2f(BarsAt.X,BarsAt.Y-WorldFeedbackOwnBarsHeight-WorldFeedbackClearGap);}
        bRewards=Project(Centre+FVector(0.,0.,WorldFeedbackRewardCm),RewardAt)&&OnScreen(RewardAt);
        bWords=Project(Centre+Body->GetActorForwardVector().GetSafeNormal2D()*WorldFeedbackWordAheadCm+FVector(0.,0.,WorldFeedbackWordCm),WordAt)&&OnScreen(WordAt);
    }
    const ALDWorldViewRelay* Relay=PC->LocalView();
    const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
    const bool bUnits=Read.Frame&&Read.Status==ELDObservedViewStatus::Current&&Read.Frame->MatchGeneration==Own.Match&&Read.Frame->ObserverLife==Own.Life;

    // The 3D effects (ULDImpactFxSubsystem: the level-up Niagara off the feet, the hit's Niagara spark) carry the level-up and
    // the blow; the screen-line rings, streaks and rays are their fallback where nothing renders them.
    const bool bWorldFx=FApp::CanEverRender()&&GetWorld()&&GetWorld()->GetSubsystem<ULDImpactFxSubsystem>();
    // Level-up on the own body: two gold rings spread from the feet while light streaks rise around it.
    if(Body&&LevelUpAt>=0.&&!bWorldFx)
    {
        const double Since=Now-LevelUpAt;
        const UCapsuleComponent* Capsule=Body->GetCapsuleComponent();
        const FVector Feet=Body->GetActorLocation()-FVector(0.,0.,Capsule?double(Capsule->GetScaledCapsuleHalfHeight()):0.);
        for(int32 Ring=0;Ring<WorldFeedbackRings;++Ring)
        {
            const double RingAge=Since-double(Ring)*WorldFeedbackRingDelay;
            if(RingAge<0.||RingAge>=WorldFeedbackRingSeconds){continue;}
            const float RingProgress=float(RingAge/WorldFeedbackRingSeconds);
            const double Radius=FMath::Lerp(WorldFeedbackRingFromCm,WorldFeedbackRingToCm,double(WorldFeedbackEaseOut(RingProgress)));
            TArray<FVector2f> Points;Points.Reserve(WorldFeedbackRingPoints+1);
            for(int32 Step=0;Step<=WorldFeedbackRingPoints;++Step)
            {
                const double Angle=UE_DOUBLE_TWO_PI*double(Step)/double(WorldFeedbackRingPoints);
                FVector2f Point;
                if(!Project(Feet+FVector(FMath::Cos(Angle)*Radius,FMath::Sin(Angle)*Radius,0.),Point)){Points.Reset();break;}
                Points.Add(Point);
            }
            FLinearColor LevelRing=LDHUDStyle::Celebration;LevelRing.A*=.95f*(1.f-RingProgress);
            if(Points.Num()>1){FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),MoveTemp(Points),ESlateDrawEffect::None,LevelRing,true,WorldFeedbackEffectThickness);}
        }
        if(Since<WorldFeedbackStreakSeconds)
        {
            const float StreakProgress=float(Since/WorldFeedbackStreakSeconds);
            const double Top=WorldFeedbackStreakTopCm*double(WorldFeedbackEaseOut(StreakProgress));
            const double Tail=FMath::Max(0.,Top-WorldFeedbackStreakLengthCm);
            FLinearColor StreakInk=FMath::Lerp(LDHUDStyle::Celebration,FLinearColor::White,.35f);StreakInk.A*=1.f-StreakProgress;
            for(int32 Index=0;Index<WorldFeedbackStreaks;++Index)
            {
                const double Angle=UE_DOUBLE_TWO_PI*(double(Index)+.5)/double(WorldFeedbackStreaks);
                const FVector StreakFoot=Feet+FVector(FMath::Cos(Angle)*WorldFeedbackStreakRadiusCm,FMath::Sin(Angle)*WorldFeedbackStreakRadiusCm,0.);
                FVector2f From,To;
                if(Project(StreakFoot+FVector(0.,0.,Tail),From)&&Project(StreakFoot+FVector(0.,0.,Top),To)&&!From.Equals(To))
                {FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),TArray<FVector2f>{From,To},ESlateDrawEffect::None,StreakInk,true,WorldFeedbackEffectThickness);}
            }
        }
    }

    // The spark of each own blow stands at the struck unit's chest, under the numbers.
    if(bUnits)
    {
        const float Strength=PC->Controls&&PC->Controls->bReduceCombatEffects?.45f:1.f;
        const LDUIPaint::FContext SparkPaint(E,Base,G,Strength);
        for(const LDWorldFeedback::FSpark& Spark:Sparks)
        {
            FVector Presented;FVector2f Struck;
            if(!Relay->ReadPresentedLocation(Spark.Handle,Spark.Epoch,Presented)||!Project(Presented+FVector(0.,0.,WorldFeedbackUnitNumberCm),Struck)||!OnScreen(Struck)){continue;}
            const double Since=Now-Spark.BornAt;
            const FVector2D Middle(Struck);
            constexpr double CoreRadius=11.;
            LDFx::Burst(SparkPaint,Base+1,FBox2D(Middle-FVector2D(CoreRadius,CoreRadius),Middle+FVector2D(CoreRadius,CoreRadius)),LDHUDStyle::DamageDealt,
                Since,LDWorldFeedback::SparkRingGrowth,LDWorldFeedback::SparkRingSeconds,3.f,true);
            if(bWorldFx||Since<0.||Since>=LDWorldFeedback::SparkRaySeconds){continue;}
            const float Out=LDTween::Progress(Since,LDWorldFeedback::SparkRaySeconds,LDTween::ECurve::EaseOut);
            const FLinearColor RayInk=LDHUDStyle::DamageDealt.CopyWithNewOpacity(1.f-Out*Out);
            // Each unit's rays keep their own turn for the spark's life.
            const double Turn=double(GetTypeHash(Spark.Handle)%72u)*UE_DOUBLE_TWO_PI/72.+Spark.BornAt;
            for(int32 Ray=0;Ray<LDWorldFeedback::SparkRays;++Ray)
            {
                const double Angle=Turn+UE_DOUBLE_TWO_PI*double(Ray)/double(LDWorldFeedback::SparkRays);
                const FVector2D Way(FMath::Cos(Angle),FMath::Sin(Angle));
                const double Tip=double(FMath::Lerp(14.f,38.f,Out));
                SparkPaint.Line(Base+1,Middle+Way*(Tip-double(FMath::Lerp(10.f,3.f,Out))),Middle+Way*Tip,RayInk,3.f);
            }
        }
    }

    // Floating numbers rise with an ease-out, pop in and fade over their last 40%. Own numbers start above the own bars;
    // a unit's start at its chest beside the body and rise into its head area, ending below its label rows; rewards
    // stack in rows beside the own body and drift up less.
    for(const LDWorldFeedback::FFloater& Floater:Floaters)
    {
        const double Age=Now-Floater.BornAt;
        if(Floater.Event.Kind==LDWorldFeedback::EKind::DealtConfirm)
        {
            // A confirmation word slams in large, settles and fades quickly while drifting up a little.
            if(!bWords||Age<0.||Age>=WorldFeedbackWordSeconds){continue;}
            const float WordProgress=float(Age/WorldFeedbackWordSeconds);
            const float WordAlpha=WordProgress<.55f?1.f:FMath::Clamp((1.f-WordProgress)/.45f,0.f,1.f);
            const bool bCritical=(Floater.Event.HitFlags&LDObservation::Critical)!=0;
            const bool bHeavy=bCritical||(Floater.Event.HitFlags&LDCombatCues::DealtLethal)!=0;
            // A critical hit gold, else warm white.
            FLinearColor WordInk=bCritical?LDHUDStyle::DamageCritical:LDInk::FloatDamage;
            WordInk.A*=WordAlpha;
            const FSlateFontInfo WordFont=WorldFeedbackFont(bHeavy?LDHUDStyle::TypeBanner:LDHUDStyle::TypeTitle,TextScale,3,WordAlpha);
            FVector2f WordAnchor(WordAt.X,WordAt.Y-WorldFeedbackWordRise*TextScale*WorldFeedbackEaseOut(WordProgress));
            // A heavy word (critical or kill) overshoots further and shakes for its first two frames; an ordinary one
            // overshoots less, so the heavy tier stands out.
            if(bHeavy&&Age<WorldFeedbackWordShakeSeconds)
            {
                const float Shake=float(1.-Age/WorldFeedbackWordShakeSeconds)*5.f*TextScale;
                WordAnchor.X+=Shake*FMath::Sin(float(Age)*157.f);WordAnchor.Y+=Shake*FMath::Cos(float(Age)*131.f);
            }
            const float WordPeak=bHeavy?1.8f:1.35f;
            Draw(3,Floater.Text,WordFont,WordInk,SteppedOffChrome(Floater,WordFont,WordAnchor,.5f,WordPeak),.5f,WorldFeedbackPop(Age,WorldFeedbackWordPopSeconds,WordPeak));
            continue;
        }
        if(Floater.Event.Kind==LDWorldFeedback::EKind::UnitReaction)
        {
            // A merged reaction line stands still right of its target's bar (where the world labels ended that row), one
            // row per reaction, and fades over its last 40%. Without a drawn bar it stands right of the head.
            if(Age<0.||Age>=LDHUDStyle::FloatSeconds){continue;}
            const ULDWorldLabels* UnderLayer=LabelLayer.Get();
            const bool bLabels=UnderLayer&&UnderLayer->IsVisible();
            FVector2f End=FVector2f::ZeroVector;
            if(Floater.Event.bOwn)
            {
                if(!(bLabels&&UnderLayer->DrawnOwnBarEnd(End)))
                {
                    if(!bNumbers){continue;}
                    End=NumberAt+FVector2f(64.f*TextScale,WorldFeedbackOwnBarsHeight*.5f);
                }
            }
            else
            {
                FVector Presented;
                if(!bUnits||!Relay->ReadPresentedLocation(Floater.Event.Handle,Floater.Event.Epoch,Presented)){continue;}
                if(!(bLabels&&UnderLayer->DrawnBarEnd(Floater.Event.Handle,End)))
                {
                    FVector2f Head;
                    if(!Project(Presented+FVector(0.,0.,WorldFeedbackBarsCm),Head)||!OnScreen(Head)){continue;}
                    End=Head+FVector2f(64.f*TextScale,-WorldFeedbackOwnBarsHeight*.5f);
                }
            }
            const float LineProgress=float(Age/LDHUDStyle::FloatSeconds);
            const float LineAlpha=LineProgress<.6f?1.f:FMath::Clamp((1.f-LineProgress)/.4f,0.f,1.f);
            const FSlateFontInfo LineFont=WorldFeedbackFont(LDHUDStyle::TypeTitle,TextScale,2,LineAlpha);
            FLinearColor LineInk=WorldFeedbackReactionInk(Floater.Event.Element);LineInk.A*=LineAlpha;
            const float LineHeight=FontMeasure->Measure(Floater.Text,LineFont).Y;
            const FVector2f LineAnchor(End.X+WorldFeedbackReactionGap*TextScale,End.Y+LineHeight*(.5f+float(Floater.Lane)));
            Draw(2,Floater.Text,LineFont,LineInk,SteppedOffChrome(Floater,LineFont,LineAnchor,0.f,1.2f),0.f,WorldFeedbackPop(Now-Floater.PopAt,WorldFeedbackPopSeconds,1.2f));
            continue;
        }
        // A rolling number lives on while it grows: its fade counts from its last addition, its rise from its birth.
        const double LifeAge=Floater.bRolling?Now-Floater.LastAddAt:Age;
        if(Age<0.||LifeAge>=LDHUDStyle::FloatSeconds){continue;}
        const bool bReward=WorldFeedbackIsReward(Floater.Event.Kind);
        FVector2f Anchor=bReward?RewardAt:NumberAt;
        // Highest screen point a unit number's top edge may reach: the bottom of the unit's label rows.
        FVector2f LabelAt=FVector2f::ZeroVector;
        if(Floater.Event.bOwn){if(!(bReward?bRewards:bNumbers)){continue;}}
        else
        {
            FVector Presented;
            if(!bUnits||!Relay->ReadPresentedLocation(Floater.Event.Handle,Floater.Event.Epoch,Presented)
                ||!Project(Presented+FVector(0.,0.,WorldFeedbackUnitNumberCm),Anchor)||!OnScreen(Anchor)
                ||!Project(Presented+FVector(0.,0.,WorldFeedbackBarsCm),LabelAt)){continue;}
        }
        const float Progress=FMath::Min(1.f,float(Age/LDHUDStyle::FloatSeconds));
        const float LifeProgress=float(LifeAge/LDHUDStyle::FloatSeconds);
        const float Alpha=LifeProgress<.6f?1.f:FMath::Clamp((1.f-LifeProgress)/.4f,0.f,1.f);
        const FWorldFeedbackLook Look=WorldFeedbackLookOf(Floater.Event.Kind);
        // Spec §12: a bigger share of the body's max HP is a bigger number; the top tier shakes while it pops.
        // 淫人王: what the own body deals reads first; what it takes is a small figure beside its own bar.
        const bool bDuelDealt=bDuel&&Floater.Event.Kind==LDWorldFeedback::EKind::UnitDamage;
        const bool bDuelTaken=bDuel&&Floater.Event.bOwn&&Floater.Event.Kind==LDWorldFeedback::EKind::DamageTaken;
        const float TierScale=LDWorldFeedback::DamageTierScale(Floater.Event.Tier)*(bDuelDealt?1.35f:bDuelTaken?.7f:1.f);
        const FSlateFontInfo Font=WorldFeedbackFont(Look.FontSize,TextScale*TierScale,2,Alpha);
        // An own critical hit's number is gold; it keeps its share-of-health size.
        FLinearColor Ink=Floater.Event.Kind==LDWorldFeedback::EKind::UnitDamage&&(Floater.Event.HitFlags&LDObservation::Critical)!=0
            ?LDHUDStyle::DamageCritical:Look.Ink;
        Ink.A*=Alpha;
        float AlignX=.5f;
        if(bReward)
        {
            AlignX=0.f;
            Anchor.X+=WorldFeedbackRewardGap*TextScale;
            Anchor.Y+=float(Floater.Lane)*FontMeasure->Measure(Floater.Text,Font).Y-WorldFeedbackRewardRise*TextScale*WorldFeedbackEaseOut(Progress);
        }
        else if(!Floater.Event.bOwn)
        {
            // Lane = step*2+side: the near edge sits right (side 0) or left (side 1) of the body, further out per step.
            const float Side=Floater.Lane%2==0?1.f:-1.f;
            Anchor.X+=Side*(WorldFeedbackUnitSideGap+float(Floater.Lane/2)*WorldFeedbackUnitStep*TextScale);
            AlignX=Side>0.f?0.f:1.f;
            const float Room=FMath::Max(0.f,Anchor.Y-LabelAt.Y-FontMeasure->Measure(Floater.Text,Font).Y-WorldFeedbackClearGap);
            Anchor.Y-=FMath::Min(WorldFeedbackRise*TextScale,Room)*WorldFeedbackEaseOut(Progress);
        }
        else if(FVector2f OwnEnd;bDuelTaken&&LabelLayer.IsValid()&&LabelLayer->IsVisible()&&LabelLayer->DrawnOwnBarEnd(OwnEnd))
        {
            const float RowHeight=FontMeasure->Measure(Floater.Text,Font).Y;
            Anchor=FVector2f(OwnEnd.X+WorldFeedbackReactionGap*TextScale,OwnEnd.Y+RowHeight*(.5f+float(Floater.Lane)));
            AlignX=0.f;
        }
        else
        {
            // Lane 0 is centred; later lanes alternate right and left with their near edge clear of a centred number.
            if(Floater.Lane>0)
            {
                const float Side=Floater.Lane%2==1?1.f:-1.f;
                Anchor.X+=Side*(WorldFeedbackLaneGap+float((Floater.Lane-1)/2)*WorldFeedbackLaneStep)*TextScale;
                AlignX=Side>0.f?0.f:1.f;
            }
            Anchor.Y-=WorldFeedbackRise*TextScale*WorldFeedbackEaseOut(Progress);
        }
        if(Floater.Event.Tier>=3&&Age<.35)
        {
            const float Shake=float(1.-Age/.35)*4.f*TextScale;
            Anchor.X+=Shake*FMath::Sin(float(Age)*90.f);Anchor.Y+=Shake*FMath::Cos(float(Age)*70.f);
        }
        // A reward line stands in a row of words: it keeps the small pop. A merged number pops small too, it only lands once.
        const bool bBorn=!bReward&&Floater.PopAt==Floater.BornAt;
        const float NumberPop=bReward?1.f:LDWorldFeedback::NumberScale(bBorn?Age:LDWorldFeedback::SettleSeconds,LifeProgress);
        Draw(2,Floater.Text,Font,Ink,SteppedOffChrome(Floater,Font,Anchor,AlignX,1.3f),AlignX,
            NumberPop*(bBorn?1.f:WorldFeedbackPop(Now-Floater.PopAt,WorldFeedbackPopSeconds,1.3f)));
    }
    // Text outlines draw one layer under their fill.
    return Base+6;
}
