#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatCues.h"
#include "Combat/LDSkillCraft.h"
#include "Character/LDCharacter.h"
#include "Character/LDCastLook.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "Region/LDMapRegistry.h"

// Read-only projections of Combat state for the observation owner: action cues and projectiles in flight.
namespace
{
    // The drawn half-width of a tape or link line (its trip test is the bare segment).
    constexpr float TripLineHalfWidthCm=12.f;

    ELDObservedProjectileLook AreaLookOf(const FLDCombatHit& Hit)
    {
        if (Hit.BurnStacks>0 || Hit.CardBurnStacks>0) { return ELDObservedProjectileLook::AreaFire; }
        if (Hit.CarriesElement(ELDCombatElement::Shock)) { return ELDObservedProjectileLook::AreaElectric; }
        if (Hit.CarriesElement(ELDCombatElement::Water)) { return ELDObservedProjectileLook::AreaWater; }
        if (Hit.CarriesElement(ELDCombatElement::Chill)) { return ELDObservedProjectileLook::AreaChill; }
        if (Hit.CarriesElement(ELDCombatElement::Rot)) { return ELDObservedProjectileLook::AreaRot; }
        // By source: an element reaction's area glows; every other area is plain.
        return Hit.ReactionKind!=ELDCombatReaction::None
            ? ELDObservedProjectileLook::AreaMagic : ELDObservedProjectileLook::AreaPlain;
    }
    // The elements a flight's hit applies, packed as the cast look packs them (LDObservation::MainElementOf): the lowest is
    // the main one, the others accent. The combat and the content elements share their numbers (1 fire .. 5 rot).
    uint8 ElementsOfHit(const FLDCombatHit& Hit)
    {
        uint8 Packed=0;
        for (uint8 Element=1; Element<=5; ++Element)
        {
            const bool bCarries=Hit.CarriesElement(static_cast<ELDCombatElement>(Element))
                || (Element==uint8(ELDCombatElement::Fire) && (Hit.BurnStacks>0 || Hit.CardBurnStacks>0));
            if (!bCarries) { continue; }
            if (Packed==0) { Packed=Element; } else { Packed|=uint8(1<<(2+Element)); }
        }
        return Packed;
    }
    // A bag's or a trap's blast stays a public record this long.
    constexpr int64 CreationBurstMs=400;
}

uint8 ALDCombatDirector::PublicElementsOf(const FLDCombatHit& Hit) { return ElementsOfHit(Hit); }

void ALDCombatDirector::CueCreation(const FGuid& Key, uint8 Cue, const FVector& FromCm, int64 NowMs)
{
    if (!Key.IsValid() || Cue==0 || Cue>LDObservation::MaxCreationCue) { return; }
    // A move that keeps going (a tether's tug) restarts its cue only once the last one has shown.
    if (const FLDCombatCreationCue* Live=CreationCues.Find(Key); Live && Live->Cue==Cue && Cue==LDObservation::CueMoved
        && NowMs-Live->AtMs<LDObservation::RecentHitWindowMs) { return; }
    CreationCues.Add(Key,{Cue,NowMs,FromCm});
    // Forget cues past their window (the map stays as small as the creations that just changed).
    for (auto It=CreationCues.CreateIterator(); It; ++It)
    { if (NowMs-It.Value().AtMs>=LDObservation::RecentHitWindowMs) { It.RemoveCurrent(); } }
}

void ALDCombatDirector::CueBody(FLDBodyCombatState& Body, uint8 Event, int64 NowMs, const FGuid& Source)
{
    if (Event==0 || Event>LDObservation::MaxBodyEvent || Body.bPendingDeath) { return; }
    // One slot: a resist (or an immune nullification) in the same tick never hides a rebound or attachment, whose cue
    // carries its own effect and sound.
    const auto Strong=[](uint8 Cue) { return Cue==LDObservation::EventRebound || Cue==LDObservation::EventAttached; };
    if (!Strong(Event) && Body.Cues.LastEventCueAtMs==NowMs && Strong(Body.Cues.LastEventCue)) { return; }
    Body.Cues.LastEventCue=Event;
    Body.Cues.LastEventCueAtMs=NowMs;
    Body.LastEventSource=Source;
    MarkViewChanged(Body.Victim.EntityId);
}

void ALDCombatDirector::BurstCreation(const FGuid& CreationKey, const FLDCombatHit& Payload, const FVector& At, double RadiusCm, int64 NowMs,
    const FVector& HalfLine)
{
    FLDCombatShardBurst& Burst=ShardBursts.AddDefaulted_GetRef();
    Burst.Id=FGuid::NewGuid();
    if (const FLDCombatCreationCue* Last=CreationCues.Find(CreationKey); Last && NowMs-Last->AtMs<LDObservation::RecentHitWindowMs)
    { CreationCues.Add(Burst.Id,*Last); }
    Burst.OwnerEntity=Payload.SourceEntity;
    Burst.FootCm=At;
    Burst.RadiusCm=RadiusCm;
    Burst.HalfLine=FVector(HalfLine.X,HalfLine.Y,0.);
    Burst.ExpiresAtMs=NowMs+CreationBurstMs;
    Burst.bCreation=true;
    Burst.Elements=ElementsOfHit(Payload);
}

FLDCombatCueFacts ALDCombatDirector::CueFactsOf(const FLDBodyCombatState& Body)
{
    FLDCombatCueFacts Facts=Body.Cues;
    if (Body.Action.IsSet())
    {
        Facts.bActing=true;
        Facts.bActingBasic=Body.Action->Kind==ELDCombatActionKind::Basic && !Body.Action->bMonsterSpecial;
        Facts.ActingStartedAtMs=Body.Action->StartedAtMs;
        Facts.ActingReleaseAtMs=Body.Action->ReleaseAtMs;
    }
    Facts.DashUntilMs=Body.DashUntilMs;
    // The cast these describe: the acting Q/W/E, else the last released one (a basic that started inside the released
    // cast's cue window leaves that cast's facts in place).
    const bool bActingCast=Body.Action.IsSet() && Body.Action->Kind!=ELDCombatActionKind::Basic;
    const FLDCombatSourceRef& CastSource=bActingCast ? Body.Action->Source : Body.ReleasedSource;
    Facts.CastDefinitionId=CastSource.Kind==ELDCombatSourceKind::Learned ? CastSource.DefinitionId : NAME_None;
    return Facts;
}

bool ALDCombatDirector::AppendObservedAction(const ALDCharacter& Body, int64 NowMs, FLDObservedPublicFacts& InOut, FString& Error) const
{
    InOut.ActionCue=ELDObservedActionCue::None;
    InOut.ActionCueAtMs=0;
    InOut.ActionCueImpactAtMs=0;
    InOut.LastHitAtMs=0;
    InOut.LastHitId.Invalidate();
    InOut.HitLook=ELDObservedHitLook::None;
    InOut.HitFlags=0;
    InOut.ActionAbility=0;
    InOut.ActionCast=FLDObservedCastView();
    InOut.ActionComboStep=0;
    InOut.MomentumBar=0;
    InOut.EmpowerReady=0;
    InOut.LastReaction=0;
    InOut.LastReactionAtMs=0;
    InOut.LastReactionElement=0;
    InOut.CueFlags=0;
    InOut.EventCue=0;
    InOut.EventCueAtMs=0;
    InOut.EventSourceEntity.Invalidate();
    InOut.LastCleanseAtMs=-1;
    const FLDBodyCombatState* State=StateFor(&Body);
    if (!State || State->bPendingDeath) { return true; }
    const LDCombatCues::FCue Cue=LDCombatCues::Select(CueFactsOf(*State),NowMs);
    if (State->Victim.Kind==ELDVictimKind::Contender)
    {
        // The public bar is quantized.
        const FLDDemoContentSnapshot* Content=Catalog();
        const int64 MaxP2=Content ? Content->Get().Parameters.Momentum.MaxP2 : 0;
        if (MaxP2<=0) { Error=TEXT("The visible momentum bar needs the approved maximum."); return false; }
        const int64 Bar=FMath::Clamp<int64>(State->Resources.MomentumP2,0,MaxP2)*LDObservation::MomentumBarFull/MaxP2;
        InOut.MomentumBar=uint8(Bar);
        InOut.EmpowerReady=uint8(EmpowerReadyOf(*State,NowMs));
        if (Cue.Cue==ELDObservedActionCue::Attack)
        {
            const bool bActingBasic=State->Action.IsSet() && State->Action->Kind==ELDCombatActionKind::Basic
                && State->Action->StartedAtMs==Cue.AtMs;
            InOut.ActionComboStep=bActingBasic ? State->Action->ComboStep : State->Cues.ReleasedComboStep;
        }
    }
    uint8 Ability=0;
    if (!ObservedCastSource(Body,NowMs,Ability))
    {
        Error=TEXT("The visible cast has no approved ability source.");
        return false;
    }
    // 厨子狂暴: a frenzied Boss shows as enraged (one status, as the validation wants it unique).
    if(State->bMonsterEnraged || State->BossFrenzyStage>0){InOut.Statuses.Add({uint8(ELDDemoStatusId::CampEnraged),1,0});}
    if(State->MonsterGuardUntilMs>NowMs){InOut.Statuses.Add({uint8(ELDDemoStatusId::CampGuarding),1,State->MonsterGuardUntilMs});}
    InOut.ActionCue=Cue.Cue;
    InOut.ActionCueAtMs=Cue.AtMs;
    InOut.ActionCueImpactAtMs=Cue.ImpactAtMs;
    // C-09 commit tell: the shown cue is the committing windup itself, until its release.
    if (Cue.Cue!=ELDObservedActionCue::None && State->Action.IsSet() && State->Action->bCommitWindup
        && State->Action->StartedAtMs==Cue.AtMs && NowMs<State->Action->ReleaseAtMs)
    { InOut.CueFlags|=LDObservation::CommitWindup; }
    if (Proto.bAgency && State->Victim.Kind==ELDVictimKind::Contender && NowMs<State->Agency.GuardUntilMs)
    { InOut.CueFlags|=LDObservation::ProtoAgencyGuard; }
    InOut.CueFlags|=ControlWindowFlags(*State,NowMs);
    InOut.CueFlags|=CardAuraFlagsOf(*State,&Body,NowMs)
        &(State->Victim.Kind==ELDVictimKind::Contender ? LDObservation::CardAuraMask : uint16(LDObservation::ChaseRing));
    if (State->Cues.LastHitAtMs>0 && NowMs>=State->Cues.LastHitAtMs
        && NowMs-State->Cues.LastHitAtMs<LDCombatCues::HitHoldMs)
    {
        InOut.LastHitAtMs=State->Cues.LastHitAtMs;
        InOut.LastHitId=State->Cues.LastHitId;
        InOut.HitLook=static_cast<ELDObservedHitLook>(State->Cues.LastHitLook);
        InOut.HitFlags=State->Cues.LastHitFlags;
    }
    InOut.ActionAbility=Ability;
    // The public composition of the shown cast and of each visible Q/W/E: its delivery, elements, payload and reach, from the
    // composed release terms and the build cards on it (never the cards themselves).
    const FLDDemoContentSnapshot* CastContent=Catalog();
    const FLDCombatEntityRecord* CastRecord=State->Victim.Kind==ELDVictimKind::Contender ? FindRecord(State->Victim.EntityId) : nullptr;
    const auto BuildCardsOn=[CastContent,CastRecord](FName Active)
    {
        TArray<const FLDDemoCardDefinition*> Cards;
        for (const FLDInstalledCardValue& Installed : CastRecord->Build.Cards)
        {
            const FLDDemoCardDefinition* Card=nullptr;
            FString CardError;
            if (Installed.TargetKind==ELDCardTargetKind::Skill && Installed.Active==Active
                && CastContent->FindCardByName(Installed.CardId,Card,CardError) && Card->Form==ELDCardForm::Build) { Cards.Add(Card); }
        }
        return Cards;
    };
    if (CastContent && CastRecord)
    {
        for (const FLDLearnedActiveValue& Active : CastRecord->Build.Actives)
        {
            const int32 SlotIndex=Active.Entry==ELDCombatEntry::Q ? 0 : Active.Entry==ELDCombatEntry::W ? 1 : Active.Entry==ELDCombatEntry::E ? 2 : INDEX_NONE;
            if (SlotIndex!=INDEX_NONE && InOut.Actives.Abilities[SlotIndex]!=0) { InOut.Actives.Elements[SlotIndex]=LDCastLook::ElementsOf(BuildCardsOn(Active.AbilityId)); }
        }
    }
    if (Ability!=0 && CastContent && CastRecord)
    {
        const bool bActingCast=State->Action.IsSet() && State->Action->Kind!=ELDCombatActionKind::Basic && State->Action->StartedAtMs==Cue.AtMs;
        const FLDCombatSourceRef& CastSource=bActingCast ? State->Action->Source : State->ReleasedSource;
        FLDObservedCastView CastLook;
        // A released skill the build has since dropped has no terms left: its cue still shows, without a composed look.
        if (PublicCastLook(*State,*CastRecord,CastSource,NowMs,CastLook)) { InOut.ActionCast=LDCastLook::PublicAt(CastLook,NowMs,Cue.ImpactAtMs); }
        else { UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_CAST_LOOK_UNAVAILABLE %s"),*CastSource.DefinitionId.ToString()); }
    }
    if (State->Cues.LastReaction!=0 && State->Cues.LastReactionAtMs>0 && NowMs>=State->Cues.LastReactionAtMs
        && NowMs-State->Cues.LastReactionAtMs<LDObservation::RecentReactionWindowMs)
    {
        InOut.LastReaction=State->Cues.LastReaction;
        InOut.LastReactionAtMs=State->Cues.LastReactionAtMs;
        InOut.LastReactionElement=State->Cues.LastReactionElement;
    }
    const int64 CleanseAtMs=State->Cues.LastCleanseAtMs;
    if (CleanseAtMs>=0 && CleanseAtMs<=NowMs && NowMs-CleanseAtMs<LDObservation::RecentHitWindowMs)
    { InOut.LastCleanseAtMs=CleanseAtMs; }
    if (State->Cues.LastEventCue!=0 && State->Cues.LastEventCueAtMs>0 && NowMs>=State->Cues.LastEventCueAtMs
        && NowMs-State->Cues.LastEventCueAtMs<LDObservation::RecentHitWindowMs)
    {
        InOut.EventCue=State->Cues.LastEventCue;
        InOut.EventCueAtMs=State->Cues.LastEventCueAtMs;
        InOut.EventSourceEntity=State->LastEventSource;
    }
    return true;
}

bool ALDCombatDirector::PublicCastLook(const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source,
    int64 NowMs, FLDObservedCastView& Out) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    const FLDDemoAbilityDefinition* Ability=nullptr;
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!Content || !Content->FindAbilityByName(Source.DefinitionId,Ability,Error) || !ActiveOf(Record,Source,Ability,Terms)) { return false; }
    // The release's own reshapes as the owner's entry view prices them (an armed rune grows its terms there too).
    ApplyArcaneRune(Body,Source,NowMs,Terms);
    TArray<const FLDDemoCardDefinition*> Cards;
    for (const FLDInstalledCardValue& Installed : Record.Build.Cards)
    {
        const FLDDemoCardDefinition* Card=nullptr;
        FString CardError;
        if (Installed.TargetKind==ELDCardTargetKind::Skill && Installed.Active==Source.DefinitionId
            && Content->FindCardByName(Installed.CardId,Card,CardError) && Card->Form==ELDCardForm::Build) { Cards.Add(Card); }
    }
    // Its threat tier weighs the release against the caster's own stats and level; every observer but the caster (who
    // composes its own) reads the modules only from the authoritative release on.
    const auto& Final=Body.AttributeProjection.Final;
    const LDCastLook::FThreatTerms Threat=LDCastLook::ThreatTermsOf(Content->Get().Parameters,GrowthLevelOf(Body),
        Final.ADP2,Final.APP2,Final.ResistP2);
    TOptional<double> CastReach;
    double LiveReach=0.;
    if (Terms.Target.Mode==ELDDemoTargetMode::DirectionProjectile && CastRangeCm(Body,Terms.Target,LiveReach,Error))
    { CastReach=LDCombatSourceRules::FlightRangeCm(Terms.Target.Mode,Terms.Values,LiveReach); }
    // 战术专精: the release of a slot set to it is tinted for every observer (LDCastLook::Tactical).
    const bool bTactical=Source.Kind==ELDCombatSourceKind::Learned && Record.Projection.NonAttackActives.Contains(Source.DefinitionId);
    // 二阶形态 (Phase 2E): a skill holding a second copy of a card its recipe does not ask for steps its look up.
    const bool bEvolved=Source.Kind==ELDCombatSourceKind::Learned
        && LDSkillCraft::SkillEvolved(Record.Projection,Source.DefinitionId,Content->Get(),Terms.Target.Mode);
    // P1-C 单一权威几何: the true radii, the caster's 越杀越大 and 大块头有威慑 included (ReleaseGeometryOf).
    Out=LDCastLook::ComposeWithRadii(Terms.Target,Terms.Values,ReleaseGeometryOf(Body,Terms),Cards,Threat,CastReach,bTactical,
        Terms.bAceEmpowered,bEvolved);
    return true;
}

uint16 ALDCombatDirector::ControlWindowFlags(const FLDBodyCombatState& Body, int64 NowMs)
{
    // ST-01: public while the window lasts, on every body kind.
    uint16 Flags=0;
    if (NowMs<Body.ControlBudget.ImmuneUntilMs) { Flags|=LDObservation::ControlImmune; }
    if (NowMs<Body.Displacement.SteadyUntilMs) { Flags|=LDObservation::PushSteady; }
    if (NowMs<Body.ForcedPushUntilMs) { Flags|=LDObservation::Shoved; }
    // reflect_stance: enemy flights reaching it now turn back, so everyone who sees it is told.
    if (NowMs<Body.ReflectUntilMs) { Flags|=LDObservation::ReflectWindow; }
    // 淫人王 step 2: an open parry window shows the same way (everyone sees the stance it can be baited out of).
    if (Body.bDuelParryOpen && NowMs<Body.DuelParryUntilMs) { Flags|=LDObservation::ReflectWindow; }
    // Its counterpart: a body open after an E or a parry that caught nothing.
    if (DuelOpenUntil(Body,NowMs)>0) { Flags|=LDObservation::DuelOpen; }
    return Flags;
}

void ALDCombatDirector::NoteThornReturn(const FLDCombatHit& Reflect, const FLDBodyCombatState& Attacker, const ALDCharacter& AttackerActor,
    int64 DamageP2)
{
    ++ThornReturnsShown;
    LastThornReturn.Attacker=Reflect.Target;
    LastThornReturn.Holder=Reflect.SourceBody;
    LastThornReturn.Strength=LDObservation::ThornStrengthOf(DamageP2,Attacker.Resources.MaxHpP2);
    ALDGameMode* FxMode=Core();
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_THORN_RETURN t=%lld attacker=%s holder=%s damage=%lld strength=%d"),FxMode ? FxMode->GetAuthorityNowMs() : int64(-1),
        *LDLog::Id(Reflect.Target.Victim.EntityId),*LDLog::Id(Reflect.SourceEntity),DamageP2,int32(LastThornReturn.Strength));
    if (!FxMode) { return; }
    const FVector At=FootOf(AttackerActor);
    ALDCharacter* HolderActor=nullptr;
    FindBody(Reflect.SourceBody,&HolderActor);
    const FVector From=HolderActor ? FootOf(*HolderActor) : At;
    FxMode->ShowBodyMechanicFx(Reflect.Target,AttackerActor,ELDMechanicFx::ThornReturn,At,From,0,LastThornReturn.Strength,
        Reflect.SourceEntity);
}

uint16 ALDCombatDirector::OwnObservedFlags(const FGuid& Entity) const
{
    const auto* Mode=Core();
    if (!Mode) { return 0; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        if (Body.Victim.EntityId!=Entity || Body.bPendingDeath) { continue; }
        uint16 Flags=ControlWindowFlags(Body,NowMs)|CardAuraFlagsOf(Body,Pair.Key.Get(),NowMs);
        if (Proto.bAgency && NowMs<Body.Agency.GuardUntilMs) { Flags|=LDObservation::ProtoAgencyGuard; }
        return Flags;
    }
    return 0;
}

bool ALDCombatDirector::IsProtoAgencyGuarded(const FGuid& Entity) const
{
    const auto* Mode=Core();
    if (!Proto.bAgency || !Mode) { return false; }
    for (const auto& Pair : Bodies)
    {
        if (Pair.Value.Victim.EntityId==Entity && !Pair.Value.bPendingDeath)
        { return Mode->GetAuthorityNowMs()<Pair.Value.Agency.GuardUntilMs; }
    }
    return false;
}

bool ALDCombatDirector::ObservedCastSource(const ALDCharacter& Body, int64 NowMs, uint8& OutAbility) const
{
    OutAbility=0;
    const FLDBodyCombatState* State=StateFor(&Body);
    if (!State || State->bPendingDeath) { return true; }
    const LDCombatCues::FCue Cue=LDCombatCues::Select(CueFactsOf(*State),NowMs);
    if (Cue.Cue!=ELDObservedActionCue::Cast) { return true; }
    // The Cast cue shows the winding-up ability when that is the newest, else the released one (LDCombatCues).
    const bool bActing=State->Action.IsSet() && State->Action->Kind!=ELDCombatActionKind::Basic
        && State->Action->StartedAtMs==Cue.AtMs;
    const FLDCombatSourceRef& Source=bActing ? State->Action->Source : State->ReleasedSource;
    // The innate dash is movement shared by every contender: its cast shows no ability name.
    if (Source.Kind==ELDCombatSourceKind::Innate || State->Victim.Kind==ELDVictimKind::CampMember) { return true; }
    const FLDDemoContentSnapshot* Content=Catalog();
    FString Error;
    if (Content && Source.Kind==ELDCombatSourceKind::Learned)
    {
        const FLDDemoAbilityDefinition* Ability=nullptr;
        if (Content->FindAbilityByName(Source.DefinitionId,Ability,Error)) { OutAbility=Ability->NativeId; return true; }
    }
    UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_CAST_SOURCE_UNAVAILABLE %s %s"),*Source.DefinitionId.ToString(),*Error);
    return false;
}

bool ALDCombatDirector::ReadIncomingLocks(const FGuid& Observer, TArray<FLDCombatIncomingLock>& Out, FString& Error) const
{
    Out.Reset();
    const auto* Mode=Authority();
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Mode || !Content) { Error=TEXT("Incoming locks require the current match and its content."); return false; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        if (Body.bPendingDeath || !Body.Action.IsSet() || Body.Victim.EntityId==Observer) { continue; }
        const FLDCombatAction& Action=Body.Action.GetValue();
        if (Action.Kind!=ELDCombatActionKind::Ability || Action.Source.Kind!=ELDCombatSourceKind::Learned
            || Action.Target.Kind!=ELDCombatTargetKind::Unit || Action.TargetBody.Victim.EntityId!=Observer || Action.ReleaseAtMs<=NowMs)
        { continue; }
        const FLDDemoAbilityDefinition* Ability=nullptr;
        if (!Content->FindAbilityByName(Action.Source.DefinitionId,Ability,Error)) { return false; }
        FLDCombatIncomingLock& Lock=Out.AddDefaulted_GetRef();
        Lock.SourceEntity=Body.Victim.EntityId;
        Lock.RemainingMs=Action.ReleaseAtMs-NowMs;
        Lock.Ability=Ability->NativeId;
    }
    Error.Reset();
    return true;
}

bool ALDCombatDirector::ReadObservedProjectiles(TArray<FLDObservedProjectileFact>& Out, FString& Error) const
{
    Out.Reset();
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content)
    {
        Error=TEXT("Observed projectiles require the approved Demo content.");
        return false;
    }
    const int64 MonsterNow=Authority()->GetAuthorityNowMs();
    for(const auto& Strike:MonsterStrikes)
    {
        const auto* Source=FindBody(Strike.Payload.SourceBody);
        if(Strike.AtMs<MonsterNow || (!Strike.bReleased && (!Source || !Source->Action.IsSet() || Source->Action->Token!=Strike.Token))){continue;}
        auto& Fact=Out.AddDefaulted_GetRef();Fact.Key=Strike.Key;Fact.SourceEntity=Strike.Payload.SourceEntity;
        Fact.PositionCm=Strike.Area.Origin;Fact.Heading=FVector2D(Strike.Area.Direction.X,Strike.Area.Direction.Y);
        Fact.Look=Strike.Area.Shape==ELDMonsterShape::Circle?ELDObservedProjectileLook::AreaMagic:
            Strike.Area.Shape==ELDMonsterShape::Cone?ELDObservedProjectileLook::ConeWarning:ELDObservedProjectileLook::LineWarning;
        Fact.RadiusCm=float(Strike.Area.Shape==ELDMonsterShape::Cone?Strike.Area.Range:Strike.Area.Radius);
        if(Strike.Area.Shape==ELDMonsterShape::Cone){Fact.AngleDegrees=float(Strike.Area.Angle);}
        if(Strike.Area.Shape==ELDMonsterShape::Line){Fact.LengthCm=float(Strike.Area.Range);}
        // Authorize a line at its locked origin: a hidden midpoint beyond a wall cannot hide a visible incoming warning.
        Fact.WarningRemainingMs=uint32(FMath::Min<int64>(FMath::Max<int64>(Strike.AtMs-MonsterNow,0),MAX_uint32));
    }
    for (const FLDCombatProjectile& Projectile : Projectiles)
    {
        const FVector2D Heading=FVector2D(Projectile.Direction.X,Projectile.Direction.Y).GetSafeNormal();
        const FLDDemoAbilityDefinition* Ability=nullptr;
        FString LookupError;
        const FLDDemoMonsterDefinition* Monster=nullptr;
        // A05 makes a contender's basic fly: its source is the unnamed basic, never a catalog definition.
        const bool bFlyingBasic=Projectile.Source.Kind==ELDCombatSourceKind::Basic && Projectile.Source.DefinitionId.IsNone();
        const bool bSpellWave=Projectile.Source.Kind==ELDCombatSourceKind::Card
            && Projectile.Source.DefinitionId==FName(TEXT("card_spellblade_echo"));
        const bool bMonster=!bFlyingBasic && Projectile.Source.Kind==ELDCombatSourceKind::Basic
            && Content->FindMonsterByName(Projectile.Source.DefinitionId,Monster,LookupError)
            && Monster->Skill.Pattern==ELDMonsterPattern::Projectile;
        if ((!bFlyingBasic && !bSpellWave && !bMonster && !Content->FindAbilityByName(Projectile.Source.DefinitionId,Ability,LookupError))
            || Heading.IsNearlyZero())
        {
            Out.Reset();
            Error=FString::Printf(TEXT("Projectile %s from %s has no approved observed look. %s"),
                *Projectile.EffectId.ToString(),*Projectile.Source.DefinitionId.ToString(),*LookupError);
            return false;
        }
        FLDObservedProjectileFact& Fact=Out.AddDefaulted_GetRef();
        // Each flight is observed by its own identity.
        Fact.Key=Projectile.FlightId;
        Fact.SourceEntity=Projectile.SourceEntity;
        Fact.PositionCm=Projectile.OriginCm+FVector(Heading.X,Heading.Y,0)*Projectile.TravelledCm;
        // Skills ignore heights: a flight is shown over the walkable ground it crosses (sampled from above, so a slope or a
        // platform higher than its thrower lifts it too), never at its thrower's height.
        if (const auto* Registry=GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr)
        {
            FVector Surface;
            if ((!Projectile.bSkillProjectile || Projectile.TravelledCm>0.) && Registry->ResolveWalkableGround(FVector2D(Fact.PositionCm),Surface,nullptr,false)) { Fact.PositionCm.Z=Surface.Z; }
        }
        Fact.Heading=Heading;
        Fact.Look=bSpellWave ? ELDObservedProjectileLook::FistWind : ELDObservedProjectileLook::Chalk;
        if (Projectile.bSkillProjectile)
        {
            Fact.Look=ELDObservedProjectileLook::SkillProjectile;
            // A return aims at the caster's position at the turn, so its full distance is unknown at launch.
            // Choose the extended system up front to keep a single animation through the turn.
            // A shield reflection grants a fresh leg of the current range. Wall bounces only spend the remaining leg.
            const int32 RemainingReflections=MaxFlightReflections-Projectile.Reflections;
            const double MaxPathDistance=Projectile.PriorTravelCm+Projectile.RangeCm*(1+RemainingReflections);
            if (Projectile.bReturn || MaxPathDistance > Projectile.SpeedCmPerSec * LDObservation::SkillFlightCoreLifetimeSeconds)
            { Fact.FlightVisual |= LDObservation::ExtendedSkillFlight; }
            if (Projectile.PriorTravelCm+Projectile.TravelledCm >= Projectile.SpeedCmPerSec * LDObservation::SkillFlightEntryAgeSeconds)
            { Fact.FlightVisual |= LDObservation::OngoingSkillFlight; }
            Fact.FlightVisual |= uint8((Projectile.Payload.FlightTier & 3) << LDObservation::FlightTierShift);
            // The way back wears the return look (its trail's return dust).
            if (Projectile.bReturned) { Fact.FlightVisual |= LDObservation::ReturningSkillFlight; }
        }
        // 2026-12-20 playtest: a flying basic (card basic_projectile) is a basketball with its trail, not the chalk throw.
        if (bFlyingBasic && Fact.Look==ELDObservedProjectileLook::Chalk) { Fact.FlightVisual |= LDObservation::BasicFlight; }
        // A crafted flight carries its hit's elements, so its body takes their ink.
        if (!bSpellWave && !bMonster && !bFlyingBasic) { Fact.Elements=ElementsOfHit(Projectile.Payload); }
    }
    const auto* Mode=Authority();
    if (!Mode) { Error=TEXT("Observed skill effects require the current match."); return false; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    // Mechanics phase 2: a wall's rise, and a tape or link line's first moments, warn everyone where it stands.
    const FLDDemoContentSnapshot* LayContent=Catalog();
    const int64 LayWarnMs=LayContent ? FMath::Max<int64>(LayContent->Get().Parameters.Grammar.WallRiseMs,0) : 0;
    const auto WarnLeft=[NowMs](int64 UntilMs) { return UntilMs>NowMs ? uint32(FMath::Min<int64>(UntilMs-NowMs,MAX_uint32)) : uint32(0); };
    for (const auto& Ground : GroundEffects)
    {
        FLDObservedProjectileFact& Fact=Out.AddDefaulted_GetRef();
        Fact.Key=Ground.ObservedKey.IsValid() ? Ground.ObservedKey : Ground.Payload.EffectId;
        Fact.SourceEntity=Ground.Payload.SourceEntity;
        Fact.PositionCm=Ground.CentreCm;
        // A spring trap faces the way it launches.
        Fact.Heading=Ground.bTrap && !Ground.LaunchDir.IsNearlyZero() ? FVector2D(Ground.LaunchDir.X,Ground.LaunchDir.Y).GetSafeNormal() : FVector2D(1,0);
        Fact.Look=Ground.bTrap
            ? (Ground.bTriggered && NowMs<Ground.ReadyAtMs ? ELDObservedProjectileLook::FlyerArming : ELDObservedProjectileLook::FlyerArmed)
            : Ground.Origin==ELDCombatGroundOrigin::Impact
                ? ELDObservedProjectileLook::BookShadow : AreaLookOf(Ground.Payload);
        Fact.RadiusCm=float(Ground.RadiusCm);
        Fact.InnerRadiusCm=float(Ground.InnerRadiusCm);
        Fact.WarningRemainingMs=Ground.ReadyAtMs>NowMs
            ? uint32(FMath::Min<int64>(Ground.ReadyAtMs-NowMs,MAX_uint32)) : 0;
    }
    // C-12: a ground impact in its windup shows the landing it will strike, under the key its ground effect keeps.
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        if (Body.bPendingDeath || !Body.Action.IsSet() || !Body.Action->Landing.IsSet()) { continue; }
        const FLDCombatLandingPreview& Landing=Body.Action->Landing.GetValue();
        for (int32 Spot=-1; Spot<Landing.FanCentresCm.Num(); ++Spot)
        {
            FLDObservedProjectileFact& Fact=Out.AddDefaulted_GetRef();
            Fact.Key=Spot<0 ? Landing.ObservedKey : Landing.FanKeys[Spot];
            Fact.SourceEntity=Body.Victim.EntityId;
            Fact.PositionCm=Spot<0 ? Landing.CentreCm : Landing.FanCentresCm[Spot];
            Fact.Heading=FVector2D(1,0);
            Fact.Look=ELDObservedProjectileLook::BookShadow;
            Fact.RadiusCm=float(Landing.RadiusCm);
            Fact.InnerRadiusCm=float(Landing.InnerRadiusCm);
            Fact.WarningRemainingMs=uint32(FMath::Clamp<int64>(Landing.ImpactAtMs-NowMs,0,MAX_uint32));
        }
    }
    for (const FLDCombatZone& Zone : Zones)
    {
        if (Zone.EndMs<=NowMs) { continue; }
        int64 FirstPulseAtMs=0;
        if (Zone.DelayMs>0 && !LDMatchLifecycle::AddDurationMs(Zone.StartMs,Zone.DelayMs,FirstPulseAtMs,Error))
        {
            Out.Reset();
            Error=TEXT("Observed zone warning time is outside the checked authority clock.");
            return false;
        }
        FLDObservedProjectileFact& Fact=Out.AddDefaulted_GetRef();
        Fact.Key=Zone.ObservedKey.IsValid() ? Zone.ObservedKey : Zone.EffectId;
        Fact.SourceEntity=Zone.SourceEntity;
        Fact.PositionCm=Zone.CentreCm;
        Fact.Heading=FVector2D(1,0);
        Fact.Look=Zone.PulseBurnStacks>0 || Zone.BurnStacks>0 ? ELDObservedProjectileLook::AreaFire
            : Zone.bWet ? ELDObservedProjectileLook::AreaWater
            : Zone.bDamage ? ELDObservedProjectileLook::AreaMagic
            : ELDObservedProjectileLook::AreaPlain;
        Fact.RadiusCm=float(Zone.RadiusCm);
        Fact.bRecipe=Zone.bRecipe && LDObservation::IsRecipeAreaLook(Fact.Look);
        Fact.WarningRemainingMs=FirstPulseAtMs>NowMs
            ? uint32(FMath::Min<int64>(FirstPulseAtMs-NowMs,MAX_uint32)) : 0;
    }
    // N4: a bag is a public obstacle; a wall (a bag with length) shows along its line. Both carry their release's elements
    // (a fire wall burns along its length).
    for (const FLDCombatBag& Bag : Bags)
    {
        FLDObservedProjectileFact& Fact=Out.AddDefaulted_GetRef();
        Fact.Key=Bag.ObservedKey;
        Fact.SourceEntity=Bag.Payload.SourceEntity;
        Fact.PositionCm=Bag.CentreCm;
        Fact.RadiusCm=float(Bag.BodyRadiusCm);
        Fact.Elements=Bag.bEscort || Bag.bStake ? 0 : ElementsOfHit(Bag.Payload);
        // Presentation: what it is, and how much of its health and life is left (a wall's bar and clock).
        Fact.Creation=Bag.bEscort ? LDObservation::CreationBoard : Bag.bStake ? LDObservation::CreationStake : LDObservation::CreationPlain;
        {
            const int64 MaxHp=FMath::Max(Bag.MaxHpP2,Bag.HpP2);
            const int64 Life=Bag.ExpiresAtMs-Bag.PlacedAtMs;
            const auto Share=[](int64 Part, int64 Whole)
            { return Whole>0 ? uint8(FMath::Clamp<int64>((FMath::Clamp<int64>(Part,0,Whole)*255+Whole-1)/Whole,1,255)) : uint8(0); };
            Fact.HealthQ=Bag.HpP2>0 ? Share(Bag.HpP2,MaxHp) : 0;
            Fact.TimeQ=Bag.ExpiresAtMs>NowMs ? Share(Bag.ExpiresAtMs-NowMs,Life) : 0;
        }
        if (Bag.HalfLengthCm>0)
        {
            Fact.Heading=FVector2D(Bag.Along.X,Bag.Along.Y).GetSafeNormal();
            Fact.Look=ELDObservedProjectileLook::BagWall;
            Fact.LengthCm=float((Bag.HalfLengthCm+Bag.BodyRadiusCm)*2.);
            if (!Bag.bRisen) { Fact.WarningRemainingMs=WarnLeft(Bag.RiseUntilMs); }
            continue;
        }
        // A standing board faces along its face line.
        Fact.Heading=Bag.bEscort ? FVector2D(Bag.Along.X,Bag.Along.Y).GetSafeNormal() : FVector2D(1,0);
        if (Fact.Heading.IsNearlyZero()) { Fact.Heading=FVector2D(1,0); }
        Fact.Look=ELDObservedProjectileLook::Bag;
    }
    // Tapes and link lines are public lines a crossing body trips; a tape carries its release's elements.
    const auto AddLine=[&Out,&WarnLeft,LayWarnMs](const FGuid& Key, const FGuid& LineOwner, const FVector& A, const FVector& B, uint8 Elements,
        uint8 Kind, int64 LaidAtMs)
    {
        const FVector Span=B-A;
        FLDObservedProjectileFact& Line=Out.AddDefaulted_GetRef();
        Line.Key=Key;
        Line.SourceEntity=LineOwner;
        Line.PositionCm=(A+B)*.5;
        Line.Heading=FVector2D(Span.X,Span.Y).GetSafeNormal();
        Line.Look=ELDObservedProjectileLook::CordonTape;
        Line.LengthCm=float(Span.Size2D());
        Line.RadiusCm=TripLineHalfWidthCm;
        Line.Elements=Elements;
        Line.Creation=Kind;
        Line.WarningRemainingMs=LaidAtMs>0 ? WarnLeft(LaidAtMs+LayWarnMs) : 0;
    };
    for (const FLDCombatTape& Tape : Tapes)
    {
        if (Tape.EndMs<=NowMs || FVector::Dist2D(Tape.A,Tape.B)<1.) { continue; }
        const uint8 Elements=Tape.CastLedger && Tape.CastLedger->SourcePayload ? ElementsOfHit(*Tape.CastLedger->SourcePayload) : 0;
        AddLine(Tape.EffectId,Tape.SourceEntity,Tape.A,Tape.B,Elements,LDObservation::CreationTape,Tape.LaidAtMs);
    }
    TArray<FLDCombatLinkSegment> Links;
    LinkSegments(Links);
    for (const FLDCombatLinkSegment& Link : Links)
    { AddLine(Link.Key,Link.Owner.Victim.EntityId,Link.A,Link.B,0,LDObservation::CreationLinkLine,Link.SinceMs); }
    // Shield shard bursts, and bags and traps going off.
    for (const FLDCombatShardBurst& Burst : ShardBursts)
    {
        if (Burst.ExpiresAtMs<=NowMs) { continue; }
        FLDObservedProjectileFact& Fact=Out.AddDefaulted_GetRef();
        Fact.Key=Burst.Id;
        Fact.SourceEntity=Burst.OwnerEntity;
        Fact.PositionCm=Burst.FootCm;
        // A wall's blast lies along its line (the proxy shows it there).
        Fact.Heading=Burst.HalfLine.IsNearlyZero() ? FVector2D(1,0) : FVector2D(Burst.HalfLine.X,Burst.HalfLine.Y).GetSafeNormal();
        Fact.LengthCm=float(Burst.HalfLine.Size2D()*2.);
        Fact.Look=Burst.bCreation ? ELDObservedProjectileLook::CreationBurst : ELDObservedProjectileLook::ShardBurst;
        Fact.RadiusCm=float(FMath::Max(Burst.RadiusCm,80.));
        Fact.Elements=Burst.Elements;
    }
    // What just happened to a creation rides its own record.
    for (FLDObservedProjectileFact& Fact : Out)
    {
        const FLDCombatCreationCue* Cue=CreationCues.Find(Fact.Key);
        if (!Cue || Cue->AtMs>NowMs || NowMs-Cue->AtMs>=LDObservation::RecentHitWindowMs) { continue; }
        Fact.Cue=Cue->Cue;
        Fact.CueAgePlusOneMs=uint16(NowMs-Cue->AtMs+1);
        Fact.CueFromCm=Cue->FromCm;
    }
    Error.Reset();
    return true;
}
