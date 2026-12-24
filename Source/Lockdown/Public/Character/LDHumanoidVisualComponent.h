#pragma once
#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Art/LDArtTypes.h"
#include "Character/LDBodyMotion.h"
#include "Character/LDModelPicking.h"
#include "Vision/LDViewTypes.h"
#include "LDHumanoidVisualComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UNiagaraComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class ULDBasketballAnimInstance;
class UAnimSequence;
struct FLDArtAnimation;
struct FLDArtCharacter;
namespace LDBrawlLooks { struct FLook; }
// Body shared by the owner's own body, every observed proxy and fall puppets: the art catalog's skeletal character
// (ULDArtSubsystem) with authored clips/basketball blending, status markers and effect shapes around it. It only draws what it is told:
// an identity look, one cue byte (ALDCharacter::PresentationCue) with the age of its action, and the appear and fall
// events; never gameplay state of its own. Every motion hangs from an inner pivot, so the owner keeps the component's
// own transform and scale.
UCLASS()
class LOCKDOWN_API ULDHumanoidVisualComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    // Cue byte: the low nibble is the action (1 attack, 2 cast); each status bit adds its own marker shape, so
    // no status is told apart by colour alone (APP_SPEC 8).
    enum ECueBits : uint8 { ActionMask = 15, Rooted = 16, Returning = 32, Shielded = 64, Protected = 128 };
    ULDHumanoidVisualComponent();
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
    virtual void OnVisibilityChanged() override;
    virtual void OnHiddenInGameChanged() override;
    // One identity tint per locked roster slot 0..7, shared by bodies, portraits and the minimap.
    static FLinearColor ContenderTint(uint8 Slot);
    // Camp NPC clothing; never one of the contender tints.
    static FLinearColor MonsterTint(uint8 CreatureId);
    // A camp member's cosmetic variant (FLDObservedUnitView::LookVariant): the dye its head-dye material slots take (alpha
    // 0 = the source look) and its body scale (z height within ±2.5%; the build stays). The Boss and variant 0 keep the base look.
    static void MonsterVariant(uint8 CreatureId, uint8 LookVariant, FLinearColor& Dye, FVector& BodyScale);
    // A camp member's display size by its tier (Tier as ELDDemoCampTier): Low 0.90, Mid 1.00, High 1.10, Upper 1.20, Elite
    // 1.35, Ancient 1.50; anything else 1. Display only: the capsule and every gameplay size stay.
    static float TierBodyScale(uint8 Tier);
    // Contender look: the catalog's seat body in the roster-slot tint.
    void ApplyPalette(uint8 Slot);
    // Camp NPC look (APP_SPEC 1.1): the catalog's body of the camp tier, varied by its cosmetic LookVariant (MonsterVariant).
    void ApplyMonsterLook(uint8 CreatureId, uint8 LookVariant = 0);
#if WITH_EDITOR
    void ApplyEditorPreview(const FLDArtCharacter& Look, const FLinearColor& Identity);
#endif
    // Source's look, for a puppet that replaces it.
    void CopyLook(const ULDHumanoidVisualComponent& Source);
    // Presentation stills (lobby seat portraits, DEV captures): hold this body's basketball pose at one clip and time,
    // the ball following the hand (hidden with bHideBall, for a clip that holds no ball); a null clip returns to live motion.
    // False when the body has no basketball graph.
    bool HoldPose(UAnimSequence* Still, float TimeSeconds, bool bHideBall = false);
    void Animate(const FVector& Velocity, float Delta);
    bool TracePresentedModel(const FVector& Start, const FVector& End, double& OutFraction) const;
    // Whether the shown model hides End from Start: exactly TracePresentedModel's hit before End (fraction < 1), but it
    // stops at the first surface found (the ground indicators' occlusion asks only that).
    bool BlocksPresentedModel(const FVector& Start, const FVector& End) const;
    bool ReadGroundIndicatorOccluder(FBox& OutBounds) const;
    // Upright lenient pick volume of the shown model: its displayed feet to the top of its head, as wide as the root
    // ring footprint. False whenever TracePresentedModel could not select the model (hidden, fallen, no body).
    bool PresentedPickVolume(FVector& OutFoot, FVector& OutTop, double& OutRadiusCm) const;
    // The cue byte and the seconds its action has already run on the presentation clock; a negative age is unknown and
    // counts the action from now. The same action kind reported with a later start restarts it (a new swing).
    // The first cue showing respawn protection also plays the appear effect. bAdoptOnset takes a known age as the action's
    // start even within the jitter window (a confirmed prediction hands over to the authority's timeline).
    void SetCue(uint8 Value, float ActionAgeSeconds = -1.f, float ImpactDelaySeconds = -1.f, bool bKnockback = false,
        bool bAdoptOnset = false);
    // The body's public element states (burn, wet, electrified, chilled, rotten; ELDDemoStatusId) and their stacks: each
    // shows its own looping effect on the body while it lasts (LDSliceVfx::ESystem BurnState..RotState). Braced and the own
    // empowered basics show their stance the same way (BracedState, EmpoweredState); a shield shows from the cue.
    void SetElementStates(const TArray<FLDObservedStatus>& Statuses);
    // The victim's overlay only (flash and impact particles); the body's pose and position never react to a hit.
    bool SetHitReaction(float AgeSeconds, ELDObservedHitLook HitLook = ELDObservedHitLook::None, uint8 HitFlags = 0,
        const FGuid& HitId = FGuid(), int64 HitAtMs = 0);
    // The own body's hit confirmation AgeSeconds ago: the striking pose holds StopSeconds and catches up, and the hand
    // flares at SparkScale. Presentation only; input, movement and authority time never pause.
    void SetConfirm(float AgeSeconds, float StopSeconds, float SparkScale);
    // The own predicted swing (LDHitFeel::AdvanceSwing): a non-negative HoldSeconds holds the current action's pose at
    // that age until it is cleared with a negative value; Retract rewinds the shown attack to rest over
    // LDBodyMotion::RetractSeconds once the next cue ends it, instead of snapping to idle.
    void SetHold(float HoldSeconds);
    void Retract();
    // The shown cast's public composition (FLDObservedUnitView::ActionCast; empty for none or the innate dash): its windup
    // telegraph, motion, release, the hits it lands and its dash trail colour (LDCastLook, LDHitVfx::CastLookOf).
    void SetCast(const FLDObservedCastView& InCast) { ShownCast = InCast; }
    const FLDObservedCastView& GetCast() const { return ShownCast; }
    // C-09: the shown windup is a committing start (an observed unit's public commit tell).
    void SetCommitTell(bool bCommit) { bCommitTell = bCommit; }
    // Phase 2E card looks worn on the body (LDObservation::CardAuraMask bits of its cue flags; the own body's from its own
    // flags): 回春's jade ring and 补一脚's orange chase ring follow the body at its feet while their bit lasts, and so does the
    // reflect window's cold-white guard ring (LDObservation::ReflectWindow; not under ld.Feel.Legacy).
    void SetCardAuras(uint16 CueFlags) { CardAuras = CueFlags & WornLookMask; }
    uint16 GetCardAuras() const { return CardAuras; }
    static constexpr uint16 WornLookMask = LDObservation::CardAuraMask | LDObservation::ReflectWindow | LDObservation::DuelOpen;
    // P1-D 免控霸体: the body is in its hard-control immunity (LDObservation::HoldsControlImmunity of its cue flags; the own
    // body's from its own flags): it wears the amber shell and hexagon anchor plate (LDHitVfx::ImmuneLookOf) and a knock-back
    // shows no flinch clip or lean.
    void SetControlImmune(bool bImmune) { bControlImmune = bImmune; }
    // Mechanic presentation (LDMechanicFeel): a pushed body meeting a wall or a body holds its pose StopSeconds and jolts,
    // Hard 0..1; its launch lift drops at once.
    void MechanicImpact(float StopSeconds, float Hard);
    // Captures only (LDAimCaptureProbe): the body shows as pushed for Seconds whatever its statuses say.
    void DevHoldKnockback(float Seconds) { DevKnockbackUntil = Clock + FMath::Max(Seconds, 0.f); }
    bool IsControlImmune() const { return bControlImmune; }
    bool IsInKnockback() const { return bKnockback; }
    // P1-D 迷雾消隐剪影: the owner of this shown body stops presenting it now (it left the local player's sight); a cold
    // grey-blue silhouette of its current pose that belongs to no body slides along Velocity (its last presented velocity)
    // and fades (LDHitVfx::FogSilhouetteOf). Nothing when the body cannot show an impact now.
    void LeaveFogSilhouette(const FVector& Velocity) const;
    // Draws Outline (a LDHitVfx::OutlineMaterial instance) over every mesh of the shown body; null takes it off. Called each
    // frame while it shows, so a part the look gained since wears it too. Nothing else uses the meshes' overlay.
    void WearOutline(UMaterialInterface* Outline) const;
    // The combo step (1..3) of the shown basic attack (FLDObservedUnitView::ActionComboStep; the own body's from its
    // projection): its slash shape and, on the third, the finisher's hit tier. 0 shows the first stage's shape.
    void SetComboStep(uint8 Step) { ComboStep = Step; }
    // The body's level as its viewer knows it (0 unknown): a rise while it is shown plays the level-up (UpdateStates).
    void SetLevel(uint8 Level);
    // 越杀越大: the contender's kill growth in percent over its normal size (display only, about the feet; 0 normal).
    void SetGrowPct(uint8 Pct);
    // The local player's own body: its strikes show at full size with the ball orange; every other body's are smaller,
    // fainter and white (LDSliceVfx::FLook).
    void SetOwnBody(bool bOwn) { bOwnBody = bOwn; }
    // A camp member's body: its knockout, aggro and walk home sound as a camp's (MobDeath, MobAggro, MobReset).
    void SetCampBody(bool bCamp) { bCampBody = bCamp; }
    bool IsOwnBody() const { return bOwnBody; }
    // The roster seat whose palette the body wears (MAX_uint8 for none).
    uint8 PaletteSlot() const { return LookSlot; }
    // 淫人王: the opponent's own outfit and build over the seat body (LDBrawlLooks; null: the plain body). Asked again every
    // frame it does nothing; another look or a new body dresses again.
    void DressBrawl(const LDBrawlLooks::FLook* Look);
    // A public element reaction on this body AgeSeconds ago (ELDCombatReaction, the element that set it off), committed at
    // AtServerSec on the authority clock: a fresh one flashes its cross and ring and bursts the element's particles once.
    // An old one, or the same reaction at the same authority time seen again, shows nothing.
    void SetReaction(uint8 Reaction, uint8 Element, float AgeSeconds, double AtServerSec);
    // A body event without a hit (LDObservation::EBodyEvent: turned back by a stance, claimed by an attaching release), once
    // per authority time, as a reaction.
    void SetBodyEvent(uint8 Event, float AgeSeconds, double AtServerSec);
    void PlayAppear();
    // Plays the death clip, then sinks and shrinks away; markers and actions stop. IsFallen once it has vanished.
    void PlayFall();
    // The fallen body lies Seconds longer than its death clip before it sinks away (淫人王; 0 elsewhere).
    void LieLonger(float Seconds) { ExtraLieSeconds = FMath::Max(0.f, Seconds); }
    // Ends a fall played on a body that never died (a ring-out): it stands again at once.
    void EndFall() { FallAt = -1; ExtraLieSeconds = 0.f; }
    // The shown pose stands still for Seconds and then goes on from there (淫人王's knockout and parry holds). Presentation
    // only: movement, input and authority time never pause.
    void FreezePose(float Seconds) { FreezeLeft = FMath::Clamp(FMath::Max(FreezeLeft, Seconds), 0.f, .3f); }
    bool IsFallen() const;
    bool CanShowImpact() const;
    struct FGroundWindup
    {
        FVector Feet, Forward;
        FLDObservedCastView Cast;
        float Progress = 0.f;
        // The whole windup to the impact (the closing caliper shows on one of LDHudNext::CaliperMinSeconds or more).
        float WindupSeconds = 0.f;
        uint8 ComboStep = 0;
        bool bCommit = false;
    };
    bool ReadGroundWindup(FGroundWindup& Out) const;
    // The platform time (FPlatformTime::Seconds) this body's latest dash launched at; -1 before any. The HUD's perfect dodge
    // watch takes a new value as the own dash.
    double DashLaunchedAt() const { return DashLaunchPlatform; }
    // P4 A6: whether this shown body's unit holds a C-12 incoming lock on the local player's living body now: the local
    // relay's current frame (the same frame the world layer's ground ink reads) lists its handle (LDCastLook::LocksObserver).
    // False for the own body, without a current frame, or when this body is not the frame's presented unit.
    bool LocksLocalObserver() const;
    // Phase 5A: the public objective this body's contender carries (the final's emblem, the F3 black box; LDObjectiveProps::
    // CarriedBy) is worn on its back, only while the local observer sees this body: the own body, or one the local relay presents
    // from its current frame (LDObjectiveProps::WearsCarried). Never on a fall puppet, an unpresented body or through fog.
    bool IsCarriedShown() const;
    // ---- Phase 5A rest dummy stand-in (ALDObservedEntityProxy); kept apart from the look and worn-part code ----
    // Draws InStandIn (a static mesh the caller owns) in place of this body: the skeletal body, its worn parts and its ball
    // stop rendering but keep posing, picking and anchoring every marker and effect; the stand-in hangs from the inner pivot
    // at the feet (so it appears, lunges and sinks with the body) and its materials take the body's hit flash. Call it again
    // after a new look; null draws the body again.
    void SetStandIn(UStaticMeshComponent* InStandIn);
    bool HasStandIn() const { return StandIn != nullptr; }
    // ---- end Phase 5A rest dummy stand-in ----
private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FLDPresentedModelPickingTest;
    friend class FLDBodyMotionTimelinesTest;
    friend class FLDChargeWindupVisualTest;
    friend class FLDMeltSequenceTest;
    friend class FLDBasketballRuntimeTest;
#endif
    // Resolves the catalog body and paints its tint slots; without a body nothing is drawn and the error is logged.
    void ApplyLook(const FLDArtCharacter* Look, const FLinearColor& Identity, const FString& What);
    // Builds the look's worn parts on the body mesh and adds their paints; drops the previous look's parts.
    void WearParts(const FLinearColor& Identity, const FString& What);
    // Places the markers and effects for the body's displayed height.
    void Layout();
    // Shows the clip of the current state: dying, an action, the respawn, running or standing.
    void PlayClip(bool bFalling, float Speed);
    // Places each shown marker's near-black twin behind it on the local view ray.
    float ExtraLieSeconds = 0.f;
    float FreezeLeft = 0.f;
    // Seconds the death clip takes to lie down; zero without one.
    float LieSeconds() const;
    // The current action's age for its pose and effects, held back by a hit confirmation's stop or a predicted hold.
    float PoseAge() const;
    // The action and age that show now: the current action, else a withdrawn swing still rewinding.
    LDBodyMotion::EAction ShownAction() const;
    float ShownAge() const;
    void SetFlash(const FLinearColor& Emissive);
    void ClearImpacts();
    void QueueImpact(double Onset, ELDObservedHitLook HitLook, uint8 HitFlags);
    // The designed swing and skill presentation (LDSliceVfx): telegraph from the windup's start, release at its impact.
    void UpdateSlice(float EffectScale);
    void UpdateCharge(float EffectScale);
    // Phase 3 (docs/systems/VFX.md): a cast windup of at least WindupGatherMinSeconds gathers a Cobalt aura at the feet, which
    // fades out on its own once the windup ends; a shorter cast (an instant self Q or W) pulses a Cobalt nova at its feet on release.
    void UpdateWindup(float EffectScale);
    // The local hooper's hands gather energy while a skill is held to aim or winds up (VFX.md, aim indicator): a pooled
    // effect on each hand socket in the skill's one colour (no element or water / chill: Cobalt's cyan twinkle; fire: its ruby
    // one; electric: the owner's NS_Electric_Orb; rot: Cobalt's toxic thorns), let fade (Deactivate) when the aim ends.
    void UpdateHandCharge(bool bAiming, float EffectScale);
    static constexpr double WindupGatherMinSeconds = .2;
    void UpdateRelease(float EffectScale);
    void UpdateDash(const FVector& Velocity, bool bFalling, float EffectScale);
    UPROPERTY() TObjectPtr<USceneComponent> Pivot;
    UPROPERTY() TObjectPtr<USkeletalMeshComponent> Mesh;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Basketball;
    // One looping effect per element state (burn, wet, electrified, chilled, rotten) while it shows.
    static constexpr int32 ElementStates = 5;
    uint8 StateStacks[ElementStates] = {0, 0, 0, 0, 0};
    UPROPERTY() TObjectPtr<UNiagaraComponent> StateEffects[ElementStates];
    void UpdateStates(bool bFalling, float EffectScale);
    // Guards and stances worn on the body (shield from the cue, braced, the own empowered basics), dimmer than the element
    // states; a self skill's aura from its release for its hold; and active_brace's expected natural end, whose shove shows
    // when the braced stance ends then.
    // Then the control states (root, respawn protection, slow, attack slow, stun, disarm, silence, taunt, exposed), each
    // its own looping system from the body's statuses (root and protection also from their cue bits).
    // Last, a camp member's walk back to its post (the Returning cue bit).
    static constexpr int32 GuardStates = 13;
    bool GuardOn[GuardStates] = {};
    UPROPERTY() TObjectPtr<UNiagaraComponent> GuardEffects[GuardStates];
    // One looping worn look per WornLookMask bit (MendAura, ChaseRing, ReflectWindow, DuelOpen), while it is set.
    static constexpr int32 CardAuraLooks = 4;
    uint16 CardAuras = 0;
    UPROPERTY() TObjectPtr<UNiagaraComponent> CardAuraEffects[CardAuraLooks];
    // P1-D 免控霸体 (SetControlImmune): when the amber shell next pulses, and the hexagon plate at the feet (made on first use).
    bool bControlImmune = false;
    double ImmuneShellAt = -1;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> ImmuneBase;
    void UpdateImmuneStance(bool bShow, const FVector& Feet, float EffectScale);
    // Phase 5A (IsCarriedShown): the carried item's prop on Mesh (made on first use), what it shows (LDObjectiveProps::ECarried)
    // and the body look it was mounted for.
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> CarriedProp;
    uint8 CarriedShown = 0;
    const FLDArtCharacter* CarriedMountedFor = nullptr;
    float CarriedMountedHeight = 0.f;
    // A3: Speed is the body's ground speed for the stride bounce.
    void UpdateCarried(float Speed, float EffectScale);
    FTransform CarriedBase = FTransform::Identity;
    double CarriedJoltAt = -1;
    int32 CarriedPickStacks = 0;
    void HideCarried();
    UPROPERTY() TObjectPtr<UNiagaraComponent> DashTrail;
    // The knock-away (LDMechanicFeel): a pushed body's presented lift off the ground and its peak, the wake behind it, the
    // hold of an impact and its jolt. Presentation only; the capsule never leaves the ground.
    void UpdateLaunch(const FVector& Velocity, float Delta, bool bFalling, float EffectScale);
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> KnockTrail;
    float LaunchLift = 0.f, LaunchPeak = 0.f, ImpactJolt = 0.f;
    double ImpactStopUntil = -1., ImpactJoltAt = -1.;
    bool bLaunchSeen = false, bAirborne = false;
    // A pushed body's dust line: where its last puff went down; the landing's skid while the push still slides it.
    FVector LaunchDustAt = FVector::ZeroVector;
    bool bLaunchDust = false, bSkidding = false;
    double DevKnockbackUntil = -1.;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> ChargeEffect;
    double ChargeEffectOnset = -1.;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> WindupEffect;
    double WindupEffectOnset = -1.;
    // When the windup aura was released (Deactivate), and the pulse was played: the Cobalt aura and nova carry a light whose
    // particle outlives them, so each is cut LingerCutSeconds on (-1: nothing to cut).
    double WindupReleasedAt = -1.;
    double PulsePlayedAt = -1.;
    bool bWindupHeavy = false;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> PulseEffect;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> HandEffects[2];
    bool bHandsCharged = false;
    // The held aim's skill element (0..5, ULDHUD::OwnEntryElement), for the hands' colour.
    uint8 AimElement = 0;
    double PulseEffectOnset = -1.;
    bool bPulseHeavy = false;
    // The local hooper's aim facing (presentation only): the yaw the held aim points the body toward, and how much of it shows.
    float AimFacingYaw = 0.f;
    float AimFacingWeight = 0.f;
    uint8 ShownLevel = 0;
    bool bLevelUp = false;
    // Built by the constructor from the fixed part specs; never saved, so a map saved with another part list cannot
    // restore entries for subobjects that no longer exist.
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
    // The catalog body's worn parts (FLDArtAttachment), rebuilt with every look; they hang from Mesh.
    UPROPERTY() TArray<TObjectPtr<UMeshComponent>> Worn;
    // The outfit on now, its pieces (part of Worn) and the build it gives the mesh over its catalog pose and growth.
    const LDBrawlLooks::FLook* Dressed = nullptr;
    int32 DressedFrom = INDEX_NONE;
    FVector Build = FVector::OneVector;
    void ApplyBuild();
    // 厨子披风 (2026-12-20 playtest): the worn cloth (the chef's cape) stretched and flew off its shoulders. Cloth does not
    // take the body's scale animation (appear, a slam's squash, the airborne grow) or a jump in place (a correction, a dash, a
    // respawn): while the body is scaled the cloth sim is suspended, and it restarts from the pose (teleport and reset) when
    // it comes back, is shown again or jumps past ClothJumpCm in one frame.
    void KeepClothSettled(const FVector& BodyScale);
    void ResetCloth();
    bool bClothSuspended = false;
    FVector ClothLastAt = FVector::ZeroVector;
    bool bClothHasAt = false;
    static constexpr float ClothJumpCm = 120.f;
    static constexpr float ClothScaleSlack = .02f;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Paints;
    // The resolved catalog entry; valid while the game instance's art catalog lives.
    const FLDArtCharacter* Art = nullptr;
    // The identity tint Art was last applied in (ApplyLook skips re-applying the same look in the same tint).
    FLinearColor AppliedIdentity = FLinearColor::Transparent;
    // Eased toward the action timeline, so an ending cue settles instead of snapping to rest.
    LDBodyMotion::FChannels Shown;
    LDBodyMotion::EAction Action = LDBodyMotion::EAction::None;
    ELDArtAnim Clip = ELDArtAnim::Count;
    double Clock = 0, ActionOnset = 0, AppearAt = -1, FallAt = -1, HitOnset = -1, KnockbackAt = -1, ConfirmOnset = -1, RetractAt = -1;
    float HalfHeight = 0, HeightCm = 0, ActionImpactSeconds = LDBodyMotion::StrikeAt;
    // A camp variant's horizontal build: its run stride is that many times the authored one.
    float StrideScale = 1.f;
    uint8 GrowPct = 0;
    float ConfirmStopSeconds = 0, ConfirmSparkScale = 0, HoldSeconds = -1, RetractFrom = 0, RetractImpact = LDBodyMotion::StrikeAt;
    float VisualYaw = 0, LeanPitch = 0, LeanRoll = 0;
    FVector PreviousVelocity = FVector::ZeroVector;
    double SliceActionOnset = -1, SwingReleasedOnset = -1;
    bool bCommitTell = false;
    uint8 ComboStep = 0;
    bool bOwnBody = false;
    // When a strike of the local player last landed on this body (a reaction right after it is the local player's).
    double OwnStrikeAt = -1;
    double ReleasedOnset = -1;
    // Body sounds (LDAudioFeel) on the same hooks as the effects: the swing and cast onsets already sounded, and the
    // playing cast charge that the release cuts.
    double SwingSoundOnset = -1, ChargeSoundOnset = -1, ReleaseSoundOnset = -1;
    // The skill whose visible strike the current impact was matched to (0 = none), for its own hit sound.
    // The cast the hit being shown was matched to (its impact sound's layers).
    FLDObservedCastView HitCast;
    // The element states already sounded (their onset sting plays once per start).
    bool StateSounded[5] = {false, false, false, false, false};
    // Hard control (root, stun) and a camp member's enraged and returning statuses as last set, and whether each start
    // already sounded (ControlApplied, MobAggro, MobReset once per start, as the element states).
    bool bHardControl = false, bCampEnraged = false, bCampReturning = false;
    bool bControlSounded = false, bEnragedSounded = false, bReturningSounded = false;
    // A buff (braced, empowered), debuff (slow, attack slowed, exposed), lockout (disarm, silence) or taunt as last set, and
    // whether each start already sounded (BuffOn, DebuffOn, LockoutOn, TauntOn once per start; another body's shield is a buff).
    bool bBuffed = false, bDebuffed = false, bLockedOut = false, bTaunted = false;
    bool bBuffSounded = false, bDebuffSounded = false, bLockoutSounded = false, bTauntSounded = false, bShieldSounded = false;
    // Distance run since the last footstep (UpdateFootsteps).
    float StepCm = -1.f;
    void UpdateFootsteps(const FVector& Velocity, float Delta, bool bStill);
    bool bCampBody = false;
    // The monster look is the boss's (ELDDemoCampTier::Boss): its casts open with BossTell.
    bool bBossBody = false;
    // When the body's element state next pulses its rim shell (one state at a time; UpdateStates).
    double StateShellAt = -1;
    TWeakObjectPtr<class UAudioComponent> ChargeSound;
    // The shield's loop while this body shows one (LDAudioFeel::ShieldLoop).
    TWeakObjectPtr<class UAudioComponent> ShieldSound;
    void UpdateSound();
    FLDObservedCastView ShownCast;
    bool bDashing = false;
    double LastGhostAt = -1;
    // S2: the current dash's launch, its launch echoes left so far and whether it already sparked through a body.
    double DashLaunchAt = -1, DashLaunchPlatform = -1;
    int32 DashEchoes = 0;
    bool bDashSparked = false, bDashRung = false;
    double ReactionOnset = -1, ReactionAtServerSec = -1;
    uint8 ShownReaction = 0, PendingReactionElement = 0;
    TArray<double> PendingMeltOnsets;
    float ObservedMeltAge = 0.f;
    bool bPendingReaction = false, bGhostWarmed = false;
    double EventOnset = -1, EventAtServerSec = -1;
    uint8 ShownEvent = 0;
    bool bPendingEvent = false;
    int64 LastCleanseShownMs = -1;
    bool bPendingCleanse = false;
    uint8 Cue = 0;
    ELDObservedHitLook HitLook = ELDObservedHitLook::None;
    uint8 HitFlags = 0;
    int64 LatestHitAtMs = 0;
    TArray<FGuid, TInlineAllocator<16>> SeenHitIds;
    uint8 LookSlot = MAX_uint8, LookCreature = 0;
    uint8 LookVariant = 0;
    bool bCueSeen = false, bFlashing = false, bHitSeen = false, bVisualPoseInitialized = false, bKnockback = false;
    struct FPendingImpact
    {
        double Onset;
        ELDObservedHitLook Look;
        uint8 Flags;
    };
    // A hit the designed slice presentation shows (an unflagged plain, water, electric or fire hit); others keep the hit layers.
    // True when the hit was matched to a combo finisher (false also when no effect showed).
    bool ShowSliceImpact(const FPendingImpact& Impact, const FVector& Chest, const FVector& Feet, float EffectScale);
    // A plain hit matched to a visible skill cast whose skill has its own designed hit (ULDImpactFxSubsystem::MatchHit);
    // false when it has none, so the hit keeps its look's layers.
    bool ShowSkillHit(const FPendingImpact& Impact, const FVector& Chest, float EffectScale);
    TArray<FPendingImpact, TInlineAllocator<4>> PendingImpacts;
    // The shown mesh's shared picking model and this body's pose of it, posed at most once per frame.
    mutable TSharedPtr<const LDModelPicking::FSkinnedModel> PickingModel;
    mutable LDModelPicking::FSkinnedPose PickingPose;
    mutable uint64 PickingFrame = MAX_uint64;
    // Poses the picking model for this frame; the LOD it was posed at, or INDEX_NONE when the model cannot be picked.
    int32 PosePicking(const FVector& Start, const FVector& End) const;
    // ---- Phase 5A rest dummy stand-in (SetStandIn) ----
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> StandIn;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> StandInPaints;
    // The shadow setting of each part the stand-in stopped drawing, restored when the body draws again.
    TArray<TPair<TWeakObjectPtr<UMeshComponent>, bool>> StandInShadows;
    // ---- end Phase 5A rest dummy stand-in ----
};
