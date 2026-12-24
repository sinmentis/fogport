#include "Audio/LDAudioFeel.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDHitFeel.h"
#include "Character/LDCastLook.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Combat/LDCombatElements.h"
#include "Framework/LDRuleset.h"
#include "Vision/LDViewTypes.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"

namespace
{
    ULDAudioSubsystem* AudioOf(const UObject& Context)
    {
        const UWorld* World = Context.GetWorld();
        UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
        return Instance ? Instance->GetSubsystem<ULDAudioSubsystem>() : nullptr;
    }

    void Body(ULDAudioSubsystem& Audio, ELDAudioCue Cue, bool bOwnBody, const FVector& At, float Volume = 1.f, float Pitch = 1.f)
    {
        if (bOwnBody) { Audio.Play(Cue, Volume, Pitch); }
        else { Audio.PlayAt(Cue, At, Volume * LDAudioFeel::OtherGain, Pitch); }
    }

    // P3-C: an enemy heavy windup whose danger shape reaches the local hit body (LDCastLook::DangerNearCm): its charge is an alarm.
    // P4 A6: a heavy move whose C-12 incoming lock is on the local body (LocksLocalObserver) reaches it however far it stands.
    bool AudioFeelWindupThreatens(const UObject& BodyContext)
    {
        const ULDHumanoidVisualComponent* Caster = Cast<const ULDHumanoidVisualComponent>(&BodyContext);
        ULDHumanoidVisualComponent::FGroundWindup Tell;
        if (!Caster || !Caster->ReadGroundWindup(Tell) || !LDCastLook::Marks(Tell.Cast, LDCastLook::Commit)) { return false; }
        const UWorld* World = Caster->GetWorld();
        const APlayerController* Local = World ? World->GetFirstPlayerController() : nullptr;
        const ACharacter* Self = Local ? Cast<ACharacter>(Local->GetPawn()) : nullptr;
        const UCapsuleComponent* Capsule = Self ? Self->GetCapsuleComponent() : nullptr;
        if (!Capsule) { return false; }
        const FVector Feet = Self->GetActorLocation() - FVector(0, 0, Capsule->GetScaledCapsuleHalfHeight());
        return LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Tell.Cast, Tell.Feet, Tell.Forward, nullptr, Caster->LocksLocalObserver()), Feet,
            Capsule->GetScaledCapsuleRadius()) <= LDCastLook::DangerNearCm;
    }
}

float LDAudioFeel::SwingPreRollSeconds(float WindupSeconds)
{
    return FMath::Clamp(.2f * WindupSeconds, 0.f, .04f);
}

void LDAudioFeel::Swing(const UObject& BodyContext, bool bOwnBody, uint8 ComboStep, const FVector& At)
{
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext))
    {
        Audio->NoteFighter(BodyContext, At);
        // Steps 1 and 2 alternate a little in pitch so a combo reads as two different blows, not one repeated sample.
        const bool bFinisher = ComboStep >= 3;
        Body(*Audio, bFinisher ? ELDAudioCue::SwingFinisher : ELDAudioCue::SwingLight, bOwnBody, At,
            LDHitFeel::Read().SwingVolume, bFinisher ? 1.f : ComboStep == 2 ? .94f : 1.f);
    }
}

UAudioComponent* LDAudioFeel::Charge(const UObject& BodyContext, bool bOwnBody, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return nullptr; }
    // P3-C: an enemy heavy windup that can hit the own body charges on the alarm's voices, never ducked.
    if (!bOwnBody && AudioFeelWindupThreatens(BodyContext))
    {
        return Audio->StartTier(EMixTier::Alarm, ELDAudioCue::CastCharge, true, At, OtherDangerGain);
    }
    return Audio->Start(ELDAudioCue::CastCharge, !bOwnBody, At, bOwnBody ? 1.f : OtherDangerGain);
}

void LDAudioFeel::CutCharge(UAudioComponent* Charge)
{
    if (IsValid(Charge) && Charge->IsPlaying()) { Charge->FadeOut(ChargeCutSeconds, 0.f); }
}

UAudioComponent* LDAudioFeel::ShieldLoop(const UObject& BodyContext, bool bOwnBody, USceneComponent& Follow)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    UAudioComponent* Loop = Audio ? Audio->Start(ELDAudioCue::ShieldLoop, !bOwnBody, Follow.GetComponentLocation(), bOwnBody ? 1.f : OtherGain) : nullptr;
    if (Loop && !bOwnBody) { Loop->AttachToComponent(&Follow, FAttachmentTransformRules::KeepWorldTransform); }
    return Loop;
}

void LDAudioFeel::StopLoop(UAudioComponent* Loop)
{
    if (IsValid(Loop) && Loop->IsPlaying()) { Loop->FadeOut(LoopFadeSeconds, 0.f); }
}

LDAudioFeel::FCastVoice LDAudioFeel::VoiceOf(const FLDObservedCastView& Cast)
{
    // The skill voices of audio_cues.json (skills, skill_hits): the delivery's release and hit (a self cast has no hit of
    // its own), the main element's release, and the heavy hit for a heavy cast.
    using EVoice = ELDSkillVoice;
    FCastVoice Out;
    if (!LDCastLook::IsCast(Cast)) { return Out; }
    switch (LDCastLook::Delivery(Cast))
    {
    case ELDDemoTargetMode::Self: Out.Delivery = EVoice::Self; break;
    case ELDDemoTargetMode::Unit: Out.Delivery = EVoice::Unit; Out.Hit = EVoice::Unit; break;
    case ELDDemoTargetMode::DirectionProjectile: Out.Delivery = EVoice::Flight; Out.Hit = EVoice::Flight; break;
    case ELDDemoTargetMode::GroundPoint: Out.Delivery = EVoice::Landing; Out.Hit = EVoice::Landing; break;
    default: break;
    }
    switch (LDCastLook::MainElement(Cast.Elements))
    {
    case ELDDemoElement::Fire: Out.Element = EVoice::Fire; break;
    case ELDDemoElement::Water: Out.Element = EVoice::Water; break;
    case ELDDemoElement::Electric: Out.Element = EVoice::Electric; break;
    case ELDDemoElement::Chill: Out.Element = EVoice::Chill; break;
    case ELDDemoElement::Rot: Out.Element = EVoice::Rot; break;
    default: break;
    }
    if (LDCastLook::TierOf(Cast) == LDCastLook::ETier::Heavy) { Out.Hit = EVoice::Heavy; }
    if (LDCastLook::TierOf(Cast) == LDCastLook::ETier::None) { Out.Hit = EVoice::None; }
    Out.Module = LDCastLook::Has(Cast, LDCastLook::Dash) ? ELDAudioCue::SelfDash
        : LDCastLook::Has(Cast, LDCastLook::Reflect) ? ELDAudioCue::SelfParry
        : LDCastLook::Has(Cast, LDCastLook::Shield) ? ELDAudioCue::SelfShieldHit : ELDAudioCue::None;
    return Out;
}

void LDAudioFeel::Release(const UObject& BodyContext, bool bOwnBody, const FLDObservedCastView& Cast, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    Audio->NoteFighter(BodyContext, At);
    const FCastVoice Voice = VoiceOf(Cast);
    const float Gain = bOwnBody ? 1.f : OtherDangerGain;
    Audio->PlaySkillRelease(Voice.Delivery, !bOwnBody, At, Gain);
    if (Voice.Element != ELDSkillVoice::None && Audio->HasOwnSkillRelease(Voice.Element)) { Audio->PlaySkillRelease(Voice.Element, !bOwnBody, At, .6f * Gain); }
    if (Voice.Module != ELDAudioCue::None) { Audio->PlayAt(Voice.Module, At, ModuleGain * Gain); }
    // 二阶形态 (Phase 2E): an evolved skill's release carries a raised shimmer over its voice (an existing recording re-pitched).
    if (LDCastLook::Marks(Cast, LDCastLook::Evolved)) { Audio->PlayAt(EvolvedAccentCue, At, EvolvedAccentGain * Gain, EvolvedAccentPitch); }
}

void LDAudioFeel::Impact(const UObject& BodyContext, ELDObservedHitLook Look, uint8 HitFlags, bool bFinisher, const FLDObservedCastView& Cast,
    const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    // The struck body is fighting (the crowd meter, MixGain).
    Audio->NoteFighter(BodyContext, At);
    // A plain hit of a cast plays the hit of its weight; outcome hits (parried, shield) keep their outcome sound, and an
    // element's hit keeps its family cue.
    const bool bOutcome = (HitFlags & (LDObservation::Parried | LDObservation::ShieldBroken | LDObservation::ShieldAbsorbed)) != 0;
    const ELDSkillVoice Hit = Look == ELDObservedHitLook::None || Look == ELDObservedHitLook::Magic ? VoiceOf(Cast).Hit : ELDSkillVoice::None;
    if (Hit != ELDSkillVoice::None && !bOutcome && Audio->PlaySkillHit(Hit, At, OtherGain * ((HitFlags & LDObservation::Critical) ? 1.25f : 1.f))) { return; }
    Audio->PlayAt(ImpactCue(Look, HitFlags, bFinisher, VoiceOf(Cast).Element), At, OtherGain * ((HitFlags & LDObservation::Critical) ? 1.25f : 1.f));
}

ELDAudioCue LDAudioFeel::ImpactCue(ELDObservedHitLook Look, uint8 HitFlags, bool bFinisher, ELDSkillVoice Element)
{
    return (HitFlags & LDObservation::Parried) ? ELDAudioCue::SelfParry
        : (HitFlags & LDObservation::ShieldBroken) ? ELDAudioCue::SelfShieldBreak
        : (HitFlags & LDObservation::ShieldAbsorbed) ? ELDAudioCue::SelfShieldHit
        : Look == ELDObservedHitLook::Electric ? ELDAudioCue::HitElectric
        : Look == ELDObservedHitLook::Fire ? ELDAudioCue::HitFire
        : Look == ELDObservedHitLook::Water ? ELDAudioCue::HitWater
        : Look == ELDObservedHitLook::Magic && Element == ELDSkillVoice::Chill ? ELDAudioCue::HitChill
        : Look == ELDObservedHitLook::Magic && Element == ELDSkillVoice::Rot ? ELDAudioCue::HitRot
        : Look == ELDObservedHitLook::Magic ? ELDAudioCue::HitMagic
        : bFinisher ? ELDAudioCue::HitFinisher : ELDAudioCue::HitBasic;
}

void LDAudioFeel::BodyCue(const UObject& BodyContext, bool bOwnBody, ELDAudioCue Cue, const FVector& At)
{
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext)) { Body(*Audio, Cue, bOwnBody, At); }
}

void LDAudioFeel::Reaction(const UObject& BodyContext, bool bOwnBody, uint8 Reaction, const FVector& At)
{
    static constexpr ELDAudioCue Cues[] = {
        ELDAudioCue::None, ELDAudioCue::ReactionFog, ELDAudioCue::ReactionConduct, ELDAudioCue::ReactionOverload, ELDAudioCue::ReactionMelt,
        ELDAudioCue::ReactionMethane, ELDAudioCue::None, ELDAudioCue::ReactionFreeze, ELDAudioCue::ReactionFerment, ELDAudioCue::None,
        ELDAudioCue::ReactionShatter, ELDAudioCue::ReactionCorrode, ELDAudioCue::None, ELDAudioCue::ReactionFrostbite };
    static_assert(UE_ARRAY_COUNT(Cues) == LDCombatReactionCount, "Every reaction number needs its cue or a hole.");
    if (Reaction >= LDCombatReactionCount || Cues[Reaction] == ELDAudioCue::None) { return; }
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext)) { Body(*Audio, Cues[Reaction], bOwnBody, At, bOwnBody ? 1.f : OtherDangerGain / OtherGain); }
}

void LDAudioFeel::StateOnset(const UObject& BodyContext, bool bOwnBody, int32 Index, const FVector& At)
{
    static constexpr ELDAudioCue Cues[] = { ELDAudioCue::StateBurn, ELDAudioCue::StateWet, ELDAudioCue::StateShock, ELDAudioCue::StateChill, ELDAudioCue::StateRot };
    if (Index < 0 || Index >= int32(UE_ARRAY_COUNT(Cues))) { return; }
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext)) { Body(*Audio, Cues[Index], bOwnBody, At, bOwnBody ? 1.f : OtherStateGain / OtherGain); }
}

void LDAudioFeel::Fall(const UObject& BodyContext, const FVector& At, bool bCamp)
{
    // A knockout is a high-value event for everyone who sees it, so it plays at the threat level, not as a plain blow.
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    if (bCamp) { Audio->PlayAt(ELDAudioCue::MobDeath, At, OtherDangerGain); return; }
    Audio->PlayAt(ELDAudioCue::BodyFall, At, OtherDangerGain * FallGain);
    Audio->PlayAt(FallDrop, At, OtherDangerGain * FallDropGain, FallDropPitch);
}

void LDAudioFeel::OwnKill(const UObject& Context)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->Play(OwnKillCrunch, OwnKillCrunchGain, OwnKillCrunchPitch); }
}

void LDAudioFeel::Confirm(const UObject& Context, uint8 HitFlags, float Volume)
{
    ULDAudioSubsystem* Audio = AudioOf(Context);
    if (!Audio) { return; }
    // The impact body under every own landed hit; its accent names the tier (an ordinary hit, a critical hit, a broken
    // shield). A kill takes the ordinary accent: the kill itself sounds the room-public KillNotice.
    Audio->Play(ELDAudioCue::SelfDealtImpact, Volume);
    switch (LDHitFeel::TierOf(HitFlags))
    {
    case LDHitFeel::ETier::Critical:
        Audio->Play(ELDAudioCue::SelfDealtCrit, Volume * CritAccentGain);
        Audio->Play(CritPunch, Volume * CritPunchGain, CritPunchPitch);
        Audio->Play(CritCrack, Volume * CritCrackGain, CritCrackPitch);
        break;
    // The own blow breaking another's shield: an own action (Event), not the own shield's alarm.
    case LDHitFeel::ETier::ShieldBreak: Audio->PlayTier(EMixTier::Event, ELDAudioCue::SelfShieldBreak, false, FVector::ZeroVector, Volume); break;
    default: Audio->Play(ELDAudioCue::SelfDealtAccent, Volume); break;
    }
}

void LDAudioFeel::CreationBurst(const UObject& Context, bool bOwn, uint8 Elements, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(Context);
    if (!Audio) { return; }
    // A creation stands somewhere in the world, so even the own one sounds where it is. The blast is the low, long finisher;
    // its element's hit names what went off. It is an event, never a crowd's basic noise.
    const float Gain = bOwn ? 1.f : OtherDangerGain;
    Audio->PlayTier(EMixTier::Event, ELDAudioCue::HitFinisher, true, At, Gain);
    const ELDAudioCue Layer = [Elements]
    {
        switch (static_cast<ELDCombatElement>(LDObservation::MainElementOf(Elements)))
        {
        case ELDCombatElement::Fire: return ELDAudioCue::HitFire;
        case ELDCombatElement::Water: return ELDAudioCue::HitWater;
        case ELDCombatElement::Shock: return ELDAudioCue::HitElectric;
        case ELDCombatElement::Chill: return ELDAudioCue::HitChill;
        case ELDCombatElement::Rot: return ELDAudioCue::HitRot;
        default: return ELDAudioCue::None;
        }
    }();
    if (Layer != ELDAudioCue::None) { Audio->PlayAt(Layer, At, Gain * .7f); }
}

void LDAudioFeel::CreationCue(const UObject& Context, bool bOwn, uint8 Cue, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(Context);
    if (!Audio) { return; }
    const float Gain = bOwn ? 1.f : OtherGain;
    switch (Cue)
    {
    case LDObservation::CueMoved: Audio->PlayAt(ELDAudioCue::SwingLight, At, Gain * .8f, .9f); break;
    case LDObservation::CueRebound: Audio->PlayAt(ELDAudioCue::HitBasic, At, Gain); break;
    case LDObservation::CueAttached: Audio->PlayAt(ELDAudioCue::HitMagic, At, Gain * .6f); break;
    case LDObservation::CueZapped: Audio->PlayAt(ELDAudioCue::HitElectric, At, Gain); break;
    default: break;
    }
}

void LDAudioFeel::BodyEvent(const UObject& BodyContext, bool bOwnBody, uint8 Event, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    switch (Event)
    {
    // Turned back by a stance: the parry's ring for the own body, a plain blow for another.
    case LDObservation::EventRebound:
        if (LDRuleset::OfWorld(BodyContext.GetWorld()) == ELDRuleset::Brawl)
        {
            // 淫人王: nearly always the steel rail. The parry's ring stays the parry's own (ULDBrawlStage::NoteParry).
            Body(*Audio, ELDAudioCue::HitBasic, bOwnBody, At, .8f, .8f);
            Body(*Audio, ELDAudioCue::PropSparks, bOwnBody, At, .7f, 1.15f);
            break;
        }
        Body(*Audio, bOwnBody ? ELDAudioCue::SelfParry : ELDAudioCue::HitBasic, bOwnBody, At); break;
    case LDObservation::EventAttached: Body(*Audio, ELDAudioCue::HitMagic, bOwnBody, At, .6f); break;
    case LDObservation::EventResisted:
    case LDObservation::EventImmune:
    {
        // Another body's clang at the danger level, not a plain blow's. P3-C: the clang is an alarm (never ducked).
        const FBodyEventVoice Voice = BodyEventVoiceOf(Event);
        const float Level = bOwnBody ? 1.f : OtherDangerGain;
        Audio->PlayTier(EMixTier::Alarm, Voice.Ring, !bOwnBody, At, Voice.RingGain * Level, Voice.RingPitch);
        Audio->PlayTier(EMixTier::Alarm, Voice.Thud, !bOwnBody, At, Voice.ThudGain * Level, Voice.ThudPitch);
        break;
    }
    default: break;
    }
}

LDAudioFeel::FBodyEventVoice LDAudioFeel::BodyEventVoiceOf(uint8 Event)
{
    FBodyEventVoice Voice;
    if (Event != LDObservation::EventResisted && Event != LDObservation::EventImmune) { return Voice; }
    Voice.Ring = ImmuneClangRing;
    Voice.RingPitch = ImmuneClangRingPitch;
    Voice.RingGain = ImmuneClangRingGain;
    Voice.Thud = ImmuneClangThud;
    Voice.ThudPitch = ImmuneClangThudPitch;
    Voice.ThudGain = ImmuneClangThudGain;
    return Voice;
}

void LDAudioFeel::HitMarks(const UObject& BodyContext, bool bOwnBody, uint8 HitFlags, bool bMine, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    if (HitFlags & LDObservation::BasicWound) { Body(*Audio, ELDAudioCue::WoundSplat, bOwnBody, At); }
    if (HitFlags & LDObservation::Swapped) { Body(*Audio, ELDAudioCue::SwapArrive, bOwnBody, At); }
    if (HitFlags & LDObservation::Threaded) { Body(*Audio, ELDAudioCue::TapeCatch, bOwnBody, At); }
    if ((HitFlags & LDObservation::Critical) && !bMine) { Body(*Audio, ELDAudioCue::CritTaken, bOwnBody, At, WatchedCritGain); }
}

ELDAudioCue LDAudioFeel::CreationEdgeCue(bool bOwn, ELDObservedProjectileLook Look, bool bEnd)
{
    using ELook = ELDObservedProjectileLook;
    return bEnd
        ? (Look == ELook::Chalk || Look == ELook::Sock || Look == ELook::BookShadow ? ELDAudioCue::DropLand : ELDAudioCue::None)
        : Look == ELook::ShardBurst ? ELDAudioCue::ShardBurst
        : Look == ELook::AreaFire ? ELDAudioCue::AreaIgnite
        : Look == ELook::Bag ? ELDAudioCue::BagLand
        : Look == ELook::FlyerArmed ? ELDAudioCue::FlyerArmed
        // The own flight sounds from its release; another's whizzes as it comes into view, its caster seen or not.
        : !bOwn && (Look == ELook::SkillProjectile || Look == ELook::Chalk || Look == ELook::Sock || Look == ELook::FistWind || Look == ELook::ChalkReturn
            || Look == ELook::SockReturn) ? ELDAudioCue::FlightPass : ELDAudioCue::None;
}

void LDAudioFeel::CreationEdge(const UObject& Context, bool bOwn, ELDObservedProjectileLook Look, bool bEnd, const FVector& At)
{
    const ELDAudioCue Cue = CreationEdgeCue(bOwn, Look, bEnd);
    if (Cue == ELDAudioCue::None) { return; }
    if (ULDAudioSubsystem* Audio = AudioOf(Context))
    {
        Audio->PlayAt(Cue, At, bOwn ? 1.f : Cue == ELDAudioCue::FlightPass ? OtherDangerGain : OtherGain);
    }
}

void LDAudioFeel::WorldCue(const UObject& Context, ELDAudioCue Cue, const FVector& At, float Gain)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->PlayAt(Cue, At, Gain); }
}

void LDAudioFeel::ShoreSnap(const UObject& Context)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->Play(ShoreSnapCue, ShoreSnapGain, ShoreSnapPitch); }
}

void LDAudioFeel::AimCancel(const UObject& Context)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->Play(AimCancelCue, AimCancelGain, AimCancelPitch); }
}

void LDAudioFeel::PreInputPrimed(const UObject& Context)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->Play(PreInputPrimedCue, PreInputPrimedGain, PreInputPrimedPitch); }
}

void LDAudioFeel::RefusalThud(const UObject& Context)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->Play(RefusalThudCue, RefusalThudGain, RefusalThudPitch); }
}

LDAudioFeel::FFlightTierVoice LDAudioFeel::FlightTierVoiceOf(uint8 Tier)
{
    FFlightTierVoice Voice;
    if (Tier == 2) { Voice.Whistle = ELDAudioCue::FlightPass; Voice.WhistlePitch = 1.45f; }
    else if (Tier == 3)
    {
        Voice.Whistle = ELDAudioCue::FlightPass;
        Voice.WhistlePitch = 1.75f;
        Voice.Boom = ELDAudioCue::PropBlast;
        Voice.BoomPitch = .55f;
    }
    return Voice;
}

ELDAudioCue LDAudioFeel::AceRiteCue(bool bShot, float& OutPitch)
{
    OutPitch = bShot ? AceMuzzlePitch : AceBoltPitch;
    return bShot ? ELDAudioCue::PropBlast : ELDAudioCue::UIToggleAttack;
}

void LDAudioFeel::AceRite(const UObject& Context, bool bShot, const FVector& At)
{
    float Pitch = 1.f;
    const ELDAudioCue Cue = AceRiteCue(bShot, Pitch);
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->PlayAt(Cue, At, 1.f, Pitch); }
}

void LDAudioFeel::EvolveRite(const UObject& Context, const FVector& At)
{
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->PlayAt(ELDAudioCue::LevelUp, At, 1.f, EvolveRitePitch); }
}

LDAudioFeel::FCardFxVoice LDAudioFeel::CardFxVoiceOf(uint8 Kind, int32 Step)
{
    switch (static_cast<ELDObservedBodyHitFx>(Kind))
    {
    case ELDObservedBodyHitFx::CardParry: return {ELDAudioCue::SelfParry, .9f, 1.3f};
    case ELDObservedBodyHitFx::CardHeadOn: return {ELDAudioCue::HitFinisher, 1.f, .8f};
    case ELDObservedBodyHitFx::CardMend: return {ELDAudioCue::UIGain, .5f, .9f};
    case ELDObservedBodyHitFx::CardMendBreak: return {ELDAudioCue::SelfShieldBreak, .7f, 1.2f};
    case ELDObservedBodyHitFx::CardGuardBurst: return {ELDAudioCue::HitFinisher, .9f, .6f};
    case ELDObservedBodyHitFx::CardPunchHeal: return {ELDAudioCue::UIGain, .45f, .75f};
    case ELDObservedBodyHitFx::CardCrowdQuake: return {ELDAudioCue::HitFinisher, 1.f, .5f};
    case ELDObservedBodyHitFx::CardJuggle: return {ELDAudioCue::SwingLight, .5f, 1.35f};
    case ELDObservedBodyHitFx::CardJuggleBreak: return {ELDAudioCue::SelfShieldBreak, .5f, 1.5f};
    case ELDObservedBodyHitFx::CardSweetSpot: return {ELDAudioCue::SelfDealtCrit, .7f, 1.2f};
    // Each shot of one burst a step higher (a machine gun winding up).
    case ELDObservedBodyHitFx::CardRapidFire: return {ELDAudioCue::HitElectric, .45f, 1.f + .12f * float(FMath::Clamp(Step, 0, 6))};
    case ELDObservedBodyHitFx::CardHpLead: return {ELDAudioCue::HitBasic, .7f, .7f};
    case ELDObservedBodyHitFx::CardRefreshMark: return {ELDAudioCue::UIClick, .35f, 1.3f};
    case ELDObservedBodyHitFx::CardQuickWit: return {ELDAudioCue::HitElectric, .3f, 1.5f};
    default: return {};
    }
}

void LDAudioFeel::CardFx(const UObject& Context, uint8 Kind, const FVector& At, int32 Step)
{
    const FCardFxVoice Voice = CardFxVoiceOf(Kind, Step);
    if (Voice.Cue == ELDAudioCue::None) { return; }
    if (ULDAudioSubsystem* Audio = AudioOf(Context)) { Audio->PlayAt(Voice.Cue, At, Voice.Gain, Voice.Pitch); }
}

void LDAudioFeel::FlightTier(const UObject& Context, bool bOwn, uint8 Tier, const FVector& At)
{
    const FFlightTierVoice Voice = FlightTierVoiceOf(Tier);
    ULDAudioSubsystem* Audio = Voice.Whistle != ELDAudioCue::None || Voice.Boom != ELDAudioCue::None ? AudioOf(Context) : nullptr;
    if (!Audio) { return; }
    const float Gain = bOwn ? 1.f : OtherDangerGain;
    if (Voice.Whistle != ELDAudioCue::None) { Audio->PlayAt(Voice.Whistle, At, Gain, Voice.WhistlePitch); }
    if (Voice.Boom != ELDAudioCue::None) { Audio->PlayAt(Voice.Boom, At, Gain, Voice.BoomPitch); }
}

LDAudioFeel::FWallPinVoice LDAudioFeel::WallPinVoiceOf(uint8 Surface)
{
    FWallPinVoice Voice;
    Voice.Thud = ELDAudioCue::HitFinisher;
    Voice.ThudPitch = .62f;
    switch (Surface)
    {
    case 1: Voice.Accent = ELDAudioCue::PropSparks; Voice.AccentPitch = 1.15f; break;
    case 2: Voice.Accent = ELDAudioCue::BagLand; Voice.AccentPitch = .8f; break;
    default: Voice.Accent = ELDAudioCue::PropBreak; Voice.AccentPitch = .7f; break;
    }
    return Voice;
}

void LDAudioFeel::WallPin(const UObject& Context, bool bOwnBody, uint8 Surface, const FVector& At)
{
    const FWallPinVoice Voice = WallPinVoiceOf(Surface);
    ULDAudioSubsystem* Audio = AudioOf(Context);
    if (!Audio) { return; }
    if (Voice.Thud != ELDAudioCue::None) { Body(*Audio, Voice.Thud, bOwnBody, At, 1.f, Voice.ThudPitch); }
    if (Voice.Accent != ELDAudioCue::None) { Body(*Audio, Voice.Accent, bOwnBody, At, .7f, Voice.AccentPitch); }
}

float LDAudioFeel::DbGain(float Db)
{
    return FMath::Pow(10.f, Db / 20.f);
}

LDAudioFeel::EMixTier LDAudioFeel::MixTierOf(ELDAudioCue Cue, bool bSpatial)
{
    using ECue = ELDAudioCue;
    switch (Cue)
    {
    // The final's and the own life's moments, wherever they play.
    case ECue::TurfPaused: case ECue::DeliverStart: case ECue::DeliverBreak: case ECue::CarrierPing: case ECue::MilestoneShieldBreak:
        return EMixTier::Alarm;
    // 2D they are the owner tracker's delivery hold and break or the own body's (its shield broken, a hard control on it);
    // at a place they are another body's or the world's.
    case ECue::GroundIceStart: return bSpatial ? EMixTier::Ambient : EMixTier::Alarm;
    case ECue::ReactionShatter: case ECue::ControlApplied: return bSpatial ? EMixTier::Event : EMixTier::Alarm;
    case ECue::SelfShieldBreak: return bSpatial ? EMixTier::Combat : EMixTier::Alarm;
    // Lasting ground and body noise.
    case ECue::GroundPuddle: case ECue::GroundIce: case ECue::GroundFire: case ECue::GroundMiasma: case ECue::GroundField:
    case ECue::GroundPuddleStart: case ECue::GroundPuddleStop: case ECue::GroundIceStop: case ECue::GroundFireStart: case ECue::GroundFireStop:
    case ECue::GroundMiasmaStart: case ECue::GroundMiasmaStop: case ECue::GroundFieldStart: case ECue::GroundFieldStop:
    case ECue::StateBurn: case ECue::StateWet: case ECue::StateShock: case ECue::StateChill: case ECue::StateRot:
    case ECue::FrostTick: case ECue::Footstep: case ECue::FieldBite:
        return bSpatial ? EMixTier::Ambient : EMixTier::Event;
    case ECue::ShieldLoop: return bSpatial ? EMixTier::Ambient : EMixTier::Event;
    // Others' melee noise: swings, hits, the blood under them, guards, dashes, charges and releases.
    case ECue::SwingLight: case ECue::SwingFinisher: case ECue::HitBasic: case ECue::HitFinisher: case ECue::HitElectric: case ECue::HitFire:
    case ECue::HitWater: case ECue::HitMagic: case ECue::HitChill: case ECue::HitRot: case ECue::WoundSplat: case ECue::CritTaken:
    case ECue::SelfParry: case ECue::SelfShieldHit: case ECue::DashOther: case ECue::SelfDash: case ECue::CastCharge: case ECue::CastRelease:
    case ECue::FlightPass: case ECue::SwapArrive: case ECue::TapeCatch:
        return bSpatial ? EMixTier::Combat : EMixTier::Event;
    default: return EMixTier::Event;
    }
}

bool LDAudioFeel::IsBasicNoise(ELDAudioCue Cue)
{
    return Cue == ELDAudioCue::SwingLight || Cue == ELDAudioCue::SwingFinisher || Cue == ELDAudioCue::HitBasic
        || Cue == ELDAudioCue::HitFinisher || Cue == ELDAudioCue::WoundSplat;
}

bool LDAudioFeel::FAlarmDuck::Trigger(double NowSeconds)
{
    // One depth only: an alarm inside the window restarts its release (the debounce), it never ducks deeper.
    const bool bNew = !IsDucking(NowSeconds);
    Until = NowSeconds + AlarmDuckSeconds;
    return bNew;
}

void LDAudioFeel::FCrowdMeter::Note(uint64 Fighter, const FVector& At, double NowSeconds)
{
    Fighters.RemoveAll([NowSeconds](const FFighter& Each) { return NowSeconds - Each.Seen > CrowdFightSeconds; });
    if (FFighter* Known = Fighters.FindByPredicate([Fighter](const FFighter& Each) { return Each.Key == Fighter; }))
    {
        Known->At = FVector2D(At);
        Known->Seen = NowSeconds;
        return;
    }
    if (Fighters.Num() >= 16) { Fighters.RemoveAt(0); }
    FFighter& Added = Fighters.AddDefaulted_GetRef();
    Added.Key = Fighter;
    Added.At = FVector2D(At);
    Added.Seen = NowSeconds;
}

bool LDAudioFeel::FCrowdMeter::IsCrowded(double NowSeconds) const
{
    for (const FFighter& Each : Fighters)
    {
        if (NowSeconds - Each.Seen > CrowdFightSeconds) { continue; }
        int32 Near = 0;
        for (const FFighter& Other : Fighters)
        {
            Near += NowSeconds - Other.Seen <= CrowdFightSeconds && FVector2D::Distance(Each.At, Other.At) <= CrowdRadiusCm ? 1 : 0;
        }
        if (Near >= CrowdFighters) { return true; }
    }
    return false;
}

bool LDAudioFeel::FCrowdMeter::HasFighters(double NowSeconds) const
{
    return Fighters.ContainsByPredicate([NowSeconds](const FFighter& Each) { return NowSeconds - Each.Seen <= CrowdFightSeconds; });
}

float LDAudioFeel::MixGain(EMixTier Tier, bool bBasicNoise, bool bGroundLoop, bool bDucked, bool bCrowded)
{
    if (Tier == EMixTier::Alarm || Tier == EMixTier::Event) { return 1.f; }
    float Gain = bDucked ? DbGain(AlarmDuckDb) : 1.f;
    if (bCrowded && bBasicNoise && Tier == EMixTier::Combat) { Gain *= DbGain(CrowdBasicDb); }
    if (bCrowded && bGroundLoop) { Gain *= DbGain(CrowdGroundDb); }
    return Gain;
}

void LDAudioFeel::FLiveMix::Add(uint64 Key, EMixTier Tier, bool bBasicNoise, float BaseVolume, float AppliedGain)
{
    if (!Tracks(Tier)) { return; }
    Remove(Key);
    FEntry& Added = Entries.AddDefaulted_GetRef();
    Added.Key = Key;
    Added.Tier = Tier;
    Added.bBasicNoise = bBasicNoise;
    Added.Base = BaseVolume;
    Added.Gain = AppliedGain;
}

void LDAudioFeel::FLiveMix::Remove(uint64 Key)
{
    Entries.RemoveAllSwap([Key](const FEntry& Each) { return Each.Key == Key; });
}

void LDAudioFeel::FLiveMix::Retune(bool bDucked, bool bCrowded, TArray<FRetune>& Out)
{
    Out.Reset();
    for (FEntry& Each : Entries)
    {
        const float Gain = MixGain(Each.Tier, Each.bBasicNoise, false, bDucked, bCrowded);
        if (FMath::IsNearlyEqual(Gain, Each.Gain)) { continue; }
        Each.Gain = Gain;
        Out.Add({Each.Key, FMath::Clamp(Each.Base * Gain, 0.f, 2.f)});
    }
}

float LDAudioFeel::FLiveMix::GainOf(uint64 Key) const
{
    const FEntry* Found = Entries.FindByPredicate([Key](const FEntry& Each) { return Each.Key == Key; });
    return Found ? Found->Gain : -1.f;
}