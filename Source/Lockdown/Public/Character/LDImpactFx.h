#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tickable.h"
#include "Engine/StreamableManager.h"
#include "Character/LDHitVfx.h"
#include "Combat/LDCombatElements.h"
#include "Vision/LDViewTypes.h"
#include "LDImpactFx.generated.h"

class ULDHumanoidVisualComponent;
class ULDCombatVfxCatalog;
class UNiagaraComponent;
class UNiagaraSystem;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class UMaterialInstanceDynamic;
class FLDDemoContentSnapshot;
struct FLDDemoContentDefinitions;
class UTexture2D;

namespace LDImpactFx
{
    // The most short effects (and pending impacts of one body) kept at once; the oldest decoration goes first.
    // 同屏 dp (2026-12-20 playtest): the pool and its caps were cut from 48 (24/8/16) to keep the on-screen draw count down.
    constexpr int32 MaxBursts = 40;
    // The warm-up plays its systems a few per frame within this game-thread budget (at least one a frame), so the frame the
    // world's effects finish loading never stalls on all of them at once.
    constexpr double WarmStepBudgetSeconds = .004;
    // 空闲粒子尖峰 (2026-12-20 playtest: 300+ or 2000+ particles with nothing happening). The warm-up played every system for a
    // whole second under the map, a dozen at once, right after load; their PSOs only need a few rendered frames. Each now plays
    // WarmPlaySeconds and at most MaxWarming play together (a forced FinishLoadingNow ignores the cap).
    constexpr float WarmPlaySeconds = .2f;
    constexpr int32 MaxWarming = 4;
    // The short effects by kind, each under its own cap within MaxBursts: hits (and every untyped burst), releases, warnings.
    enum class EBudget : uint8 { Hit, Release, Telegraph, Count };
    constexpr int32 BudgetCap[int32(EBudget::Count)] = {20, 6, 14};
    // One live short effect as the budget sees it, oldest first: a kept one (a warning's danger edge) never goes.
    struct FBudgetEntry { EBudget Budget = EBudget::Hit; bool bOwn = false; bool bKept = false; };
    // The entry to remove so the entries of Budget (EBudget::Count: all of them) fit Cap: another body's oldest unkept one,
    // else the own oldest unkept one; INDEX_NONE when they fit or only kept ones are left.
    LOCKDOWN_API int32 PickEviction(TConstArrayView<FBudgetEntry> Live, EBudget Budget, int32 Cap);
    // Decoration of the observed effects, nearest the view first: at most MaxFlightDecor flights keep their wake and dust,
    // at most MaxAreaDecor areas (MaxAreaDecorPerLook of one look) their interior; the rest keep their body and outline.
    constexpr int32 MaxFlightDecor = 12;
    constexpr int32 MaxAreaDecor = 8;
    constexpr int32 MaxAreaDecorPerLook = 4;
    struct FDecorCandidate { uint8 Look = 0; bool bFlight = false; double DistanceSq = 0.; };
    LOCKDOWN_API TArray<bool> DecorShown(TConstArrayView<FDecorCandidate> Candidates);
    // P3-F: a lasting ground state's interior (ULDImpactFxSubsystem::ShowGround's looping system) shares the MaxBursts pool
    // and never stands outside it: at most MaxGroundDecor interiors show at once, the local player's own first, then nearest
    // the view; a trimmed interior pauses hidden until there is room again. Its danger edge (the observed ground proxy's
    // outline, skirt and rim jets) is drawn apart from this and always shows. A shown interior counts in the pool as a kept
    // entry of kind EBudget::Count: the short effects make room around it and never evict it.
    constexpr int32 MaxGroundDecor = 8;
    struct FGroundDecorCandidate { bool bOwn = false; double DistanceSq = 0.; };
    LOCKDOWN_API TArray<bool> GroundDecorShown(TConstArrayView<FGroundDecorCandidate> Candidates);
    // P3-C 火海压脚踝: a lasting fire floor's jet (NS_Fire_Jet_Trial, authored FireJetAuthoredCm tall) is scaled to burn no higher
    // than FireAnkleCm over the floor, so a contested circle's gold base under it stays readable; only a sparse few half-body
    // jets (FireRimCm) stand on its edge, one per FireRimSpacingCm of rim (FireRimMin..FireRimMax), times the local effect
    // strength (none at 0).
    constexpr float FireJetAuthoredCm = 87.5f;
    constexpr float FireAnkleCm = 25.f;
    constexpr float FireRimCm = 50.f;
    constexpr float FireRimSpacingCm = 320.f;
    constexpr int32 FireRimMin = 2;
    constexpr int32 FireRimMax = 4;
    inline float FireAnkleScale() { return FireAnkleCm / FireJetAuthoredCm; }
    inline float FireRimScale() { return FireRimCm / FireJetAuthoredCm; }
    LOCKDOWN_API int32 FireRimFlames(float RimCm, float EffectScale);
    // 火地面收进伤害范围 (PO 2026-12-20: the floor's flames read about five times its damage area). The jet's particles have
    // absolute sizes and speeds, so its User.Spread (added by -run=LDFireJetSpread) scales them instead of the component: at 1
    // its flames reach FireJetReachCm from the anchor. The centre jet reaches FireCoreFill of the floor's radius and each rim jet
    // FireRimFill of it, never past the authored jet.
    constexpr float FireJetReachCm = 270.f;
    constexpr float FireCoreFill = .8f;
    constexpr float FireRimFill = .3f;
    LOCKDOWN_API float FireCoreSpread(float RadiusCm);
    LOCKDOWN_API float FireRimSpread(float RadiusCm);

    // View culling: instant effects and the worn burn/rot loops are checked against the local camera's view grown by
    // ViewMarginCm on every side. An instant effect starting outside it is skipped; a worn loop outside it pauses hidden and
    // resumes when it comes back. Inside it every effect looks as authored. No local view (a server, a probe without a
    // player): nothing is culled.
    constexpr double ViewMarginCm = 450.;
    struct FViewVolume
    {
        bool bValid = false;
        bool bOrtho = false;
        FVector Origin = FVector::ZeroVector;
        FVector Forward = FVector::ForwardVector, Right = FVector::RightVector, Up = FVector::UpVector;
        // Perspective: the tangents of the horizontal and vertical half angles. Orthographic: the half extents (cm).
        double HalfX = 1., HalfY = 1.;
    };
    // The camera's view (UE axes: X forward, Y right, Z up); Aspect is width over height. Invalid for a degenerate input.
    LOCKDOWN_API FViewVolume MakeViewVolume(const FVector& Origin, const FRotator& Rotation, float HorizontalFovDegrees, double Aspect,
        bool bOrtho = false, float OrthoWidth = 0.f);
    LOCKDOWN_API bool InView(const FViewVolume& View, const FVector& At, double MarginCm = ViewMarginCm);
    // A band from Start to End, ExtraCm wide, is in view when a point along it is (sampled one margin apart, at most 16 steps).
    LOCKDOWN_API bool SpanInView(const FViewVolume& View, const FVector& Start, const FVector& End, double ExtraCm);
    // A Play effect lasting longer than this (or a telegraph) is not instant: it starts even out of view.
    constexpr float InstantMaxSeconds = 2.f;
    // Whether a body event is skipped when it starts out of view: the instant ones. Lasting ones (an overload's or methane's
    // zone, a ferment, the freeze's ice, a melt) and the own player's events (level up, spawn, dash, charge, wall impact,
    // the directional flight) always play.
    LOCKDOWN_API bool CullsOutOfView(LDSliceVfx::EBodyEvent Event);

    // Hero focus for the worn fluid systems (BurnBody NS_BodyFire_NF_Trial, RotBodySmoke NS_Spawn_Ninja_Root_Trial): in view,
    // the own body and the HeroFluidOthers nearest other bodies wearing a burn or a rot wear the original systems; a further
    // one wears the light layer (ESystem::BurnState / RotState) and is upgraded as soon as a slot frees. A body holding a slot
    // keeps it against a newcomer less than HeroStickCm nearer, so two bodies at about the same distance never flicker.
    constexpr int32 HeroFluidOthers = 4;
    constexpr double HeroStickCm = 300.;
    struct FHeroCandidate { bool bOwn = false; bool bInView = true; bool bHero = false; double Distance = 0.; };
    LOCKDOWN_API TArray<bool> HeroFluidShown(TConstArrayView<FHeroCandidate> Candidates);
    // A worn fluid instance is never reset while it runs: an ended, hidden, out-of-view or demoted one parks (paused and
    // hidden, its Grid3D data kept) on its body for reuse. At most FluidPoolCap instances of a kind live at once (the longest
    // parked goes first) and one parked for FluidParkedSeconds is released.
    // A parked grid still holds its particles (they counted in the idle spikes): 5 per kind (the own, the hero others and one
    // more) for 8 s; was 8 for 20 s.
    constexpr int32 FluidPoolCap = 5;
    // 燃烧流体卡顿 (2026-12-20 measured on the Windows box: at 120 five bodies burning together hitched 0.2-1 s every 1-2 s;
    // at 48 the p99 frame was about 7 ms): every worn burn grid starts at this resolution (never above the authored one).
    constexpr int32 BurnFluidResolution = 48;
    constexpr double FluidParkedSeconds = 8.;

    // 特效灯光上限 (2026-12-20 playtest): at most MaxEffectLights effect systems light the scene at once. Only the effects' own
    // lights and their rendering change: a system with a light renderer carries User.LDLightOn (added by -run=LDEffectLightGate,
    // bound to its light renderers' enabled flag); every LightBudgetSeconds the lit ones are re-ranked, the own body's first, then
    // the nearest to the view's focus, a lit one keeping its light against a newcomer less than HeroStickCm nearer.
    constexpr int32 MaxEffectLights = 5;
    constexpr double LightBudgetSeconds = .1;
    inline constexpr const TCHAR* EffectLightParameter = TEXT("User.LDLightOn");
    struct FLightCandidate { bool bOwn = false; bool bLit = false; double Distance = 0.; };
    LOCKDOWN_API TArray<bool> EffectLightsShown(TConstArrayView<FLightCandidate> Candidates);

    // Reaction bursts (ULDImpactFxSubsystem::PlayReactionEvent): only a true duplicate merges, the same reaction's same part
    // within ReactionMergeCm and ReactionMergeSeconds of a live one (one full original effect shows). A safety cap far above a
    // normal fight keeps at most MaxReactionBursts alive.
    constexpr double ReactionMergeCm = 150.;
    constexpr double ReactionMergeSeconds = .08;
    constexpr int32 MaxReactionBursts = 32;
    struct FReactionBurst
    {
        uint8 Reaction = 0;
        uint8 Part = 0;
        FVector At = FVector::ZeroVector;
        double StartedAt = 0.;
        bool bPriority = false;  // the own body's, or one the local player caused
        bool bInView = true;
        double DistanceSq = 0.;  // from the local view's focus
    };
    // The live burst Arrived duplicates, or INDEX_NONE.
    LOCKDOWN_API int32 FindDuplicateBurst(TConstArrayView<FReactionBurst> Live, const FReactionBurst& Arrived);
    // With MaxReactionBursts alive, the one to end for Arrived (Live.Num(): Arrived itself is not shown): an ordinary one
    // before a priority one, then out of view before in view, then the farthest, then the oldest. INDEX_NONE under the cap.
    LOCKDOWN_API int32 PickReactionDrop(TConstArrayView<FReactionBurst> Live, const FReactionBurst& Arrived);
}

// Local, observation-owned Niagara bursts. Hiding or removing the presented source immediately removes its effects.
UCLASS()
class LOCKDOWN_API ULDImpactFxSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    // The shaped layers (LDHitVfx) of one hit or fall: Chest is the struck point, Feet the ground under the body. A
    // layer bound to Source goes with it (hidden, fallen or removed); an unbound one (a fall's crack) plays out alone.
    void Layers(const ULDHumanoidVisualComponent* Source, const FVector& Chest, const FVector& Feet,
        const LDHitVfx::FRecipe& Recipe, float AgeSeconds);
    // The own screen edge flash and lens fringe of a fresh receipt (drawn by the world feedback layer).
    void FlashScreen(const LDHitVfx::FScreenFlash& Flash);
    float ScreenFlashAlpha(FLinearColor& OutColour) const;
    float ScreenFringe() const;
    UTexture2D* GetScreenEdge() const { return ScreenEdge; }
    // One particle-kit burst at a world point. Bound to Source (cleared with it) or free-standing when Source is null.
    void Kit(const FVector& At, const LDHitVfx::FBurst& Burst, const ULDHumanoidVisualComponent* Source = nullptr);
    // A burst that lives only while Owner does (a visible skill effect's launch or landing): a reset or visibility removal
    // that destroys the proxy removes it at once.
    void Kit(const FVector& At, const LDHitVfx::FBurst& Burst, const AActor& Owner);
    // 0.45 while the local player reduces combat effects, else 1.
    float LocalEffectScale() const;
    // One afterimage of Source's current pose (LDHitVfx::FGhosts), cleared with Owner. Pooled up to MaxGhosts.
    void Ghost(const USkeletalMeshComponent& Source, const LDHitVfx::FGhosts& Ghosts, const ULDHumanoidVisualComponent& Owner);
    // P1-D 迷雾消隐剪影: a copy of Source's current pose in Look (LDHitVfx::FogSilhouetteOf) that belongs to no body, so the
    // body it came from may go at once: it slides Drift (cm/s) from where Source stands and is released when it has faded.
    // Never a target: it is only a pooled ghost copy, outside every presented-unit lookup.
    void FogSilhouette(const USkeletalMeshComponent& Source, const LDHitVfx::FGhosts& Look, const FVector& Drift);
    // P1-D: a new paint of the hit layer material (LDHitVfx::LayerMaterial) showing Mask, owned by Outer, and the plane it
    // lays on, for a mark a body wears flat at its feet; null until the layer assets have loaded.
    UMaterialInstanceDynamic* MakeLayerPaint(UObject& Outer, LDHitVfx::EMask Mask);
    UStaticMesh* LayerPlane();
    int32 LiveGhostCount() const { return LiveGhosts.Num(); }
    static constexpr int32 MaxGhosts = 24;
    // A looping zone (LDHitVfx::FZone) on Owner, centred Offset from it: created, updated, or removed when the zone shows nothing.
    UNiagaraComponent* ShowZone(USceneComponent& Owner, UNiagaraComponent* Existing, const LDHitVfx::FZone& Zone, float RadiusCm,
        const FVector& Velocity, const FVector& Offset = FVector::ZeroVector);
    // Shader and asset warm-up, so the first effect of a match does not hitch: at world start every Niagara system
    // plays once far under the ground and one layer plane and shell are registered (their PSOs precache at registration);
    // WarmGhost registers an afterimage copy of a body's mesh the first time that mesh is shown.
    void WarmGhost(const USkeletalMeshComponent& Source);
    int32 WarmedSystems() const { return WarmedCount; }
    // The background load and every warm-up step are done: no effect of this world stalls its first use.
    bool IsReady() const { return bAssetsLoaded && WarmNext >= WarmQueue.Num(); }
    // Finishes the background load and every remaining warm-up step now (a DEV capture before its first shot); Need names
    // the caller in LD_VFX_LATE_SYNC.
    void FinishLoadingNow(const TCHAR* Need);
    // Applies a zone look (LDHitVfx::FZone) to a looping NS_LDZone component.
    static void ApplyZone(UNiagaraComponent& Effect, const LDHitVfx::FZone& Zone, float RadiusCm, const FVector& Velocity);
    // The catalog's saved layer tuning times the live impact controls (LDHitVfx::TuningOf).
    LDHitVfx::FLayerTuning LayerTuning() const;
    // The designed slice layers (LDSliceVfx) of one recipe. A recipe bound to Source goes with it (hidden, fallen or
    // removed); an unbound one plays out alone. AgeSeconds starts it part way (a late-seen event).
    void Slice(const ULDHumanoidVisualComponent* Source, const LDSliceVfx::FRecipe& Recipe, float AgeSeconds);
    // Removes Source's telegraphs (a withdrawn or cancelled windup).
    void ClearTelegraphs(const ULDHumanoidVisualComponent& Source);
    // The look of one kind of slice layer: own or another body's, the reduced-effects scale and the live tuning
    // (impacts: ld.Feel.Impact* x DA_CombatVfx Layer*; swings: ld.Feel.Trail* x SwingSize/SwingSeconds; telegraphs: Cast*).
    enum class ESliceTuning : uint8 { Impact, Swing, Telegraph };
    LDSliceVfx::FLook SliceLook(ESliceTuning Kind, bool bOwn, bool bFocus) const;
    // A visible body's strike reached its release: hits that follow on visible bodies take its tier, direction and
    // owner (MatchHit). Only visible bodies note strikes, so a hit never reveals a hidden source.
    // Cast: the visible cast's public composition for a skill strike (its hits then show that cast's hit), empty otherwise.
    void NoteStrike(const ULDHumanoidVisualComponent& Source, LDSliceVfx::EStrike Strike, const FVector& From, const FVector& Dir, bool bOwn,
        const FLDObservedCastView& Cast = FLDObservedCastView());
    struct FStrikeMatch
    {
        LDSliceVfx::EStrike Strike = LDSliceVfx::EStrike::None;
        FVector From = FVector(NAN);
        FVector Dir = FVector::ZeroVector;
        bool bOwn = false;
        bool bChained = false;   // a later link of a chain: its arc starts at the previous body struck
        FLDObservedCastView Cast;  // the matched skill strike's cast, empty for others
    };
    // The strike a hit HitAgeSeconds old on Victim's Chest belongs to: the nearest in time of the strikes whose kind
    // fits the hit's look, timing and reach; None when no visible strike fits.
    FStrikeMatch MatchHit(const ULDHumanoidVisualComponent& Victim, const FVector& Chest, ELDObservedHitLook Look, float HitAgeSeconds,
        bool bBasicWound = false);
    // One hop of a chain (active_zap) as the Niagara Chain: the bolt from From to To and its end sparks, in Look's size
    // and brightness, bound to Victim (cleared with it) and stopped after its duration.
    void Chain(const ULDHumanoidVisualComponent& Victim, const FVector& From, const FVector& To, bool bChained, const LDSliceVfx::FLook& Look, float AgeSeconds);
    // A generated system (LDSliceVfx::ESystem); null when its asset is missing (logged at world start).
    UNiagaraSystem* GetSystem(LDSliceVfx::ESystem System) const { EnsureLoaded(TEXT("GetSystem")); return GeneratedSystems.IsValidIndex(int32(System)) ? GeneratedSystems[int32(System)].Get() : nullptr; }
    // Every live component of a generated system (capture probes count their particles and read their user parameters).
    void ForEachGenerated(TFunctionRef<void(UNiagaraComponent&)> Visit) const;
    // A basic swing's anticipation (combo Step 1-3) on the floor round Feet along Facing over WindupSeconds, bound to
    // Owner and cleared with its telegraphs.
    void SwingTell(const ULDHumanoidVisualComponent& Owner, uint8 Step, const FVector& Feet, const FVector& Facing, float WindupSeconds,
        const LDSliceVfx::FLook& Look, float AgeSeconds);
    // A basic swing's arc of motion (combo Step 1-3) round Centre along Facing, bound to Owner.
    void Swing(const ULDHumanoidVisualComponent& Owner, uint8 Step, const FVector& Centre, const FVector& Facing, const LDSliceVfx::FLook& Look, float AgeSeconds);
    // One generated system (a skill's telegraph, release or hit) on Owner: pooled, its user parameters set (Intensity from
    // Look, 70 % for others' effects), cleared with Owner and stopped after Seconds; a telegraph also goes with
    // ClearTelegraphs. Width is the system's own measure (a band's half width, a radius), never scaled here. Null when it
    // cannot show.
    // Budget: its kind's cap (a telegraph's is Telegraph); a decor layer goes first when the pool is full, a telegraph's
    // danger layer never. The same system on the same owner within MergeSeconds is the one already shown.
    UNiagaraComponent* Play(LDSliceVfx::ESystem System, const ULDHumanoidVisualComponent& Owner, const FVector& Start, const FVector& End,
        const FLinearColor& Tint, float Width, float Seconds, const LDSliceVfx::FLook& Look, float AgeSeconds, bool bTelegraph = false,
        LDImpactFx::EBudget Budget = LDImpactFx::EBudget::Hit, bool bDecor = false);
    static constexpr float MergeSeconds = .1f;
    // A new windup on Source: the releases of its earlier cast end at once.
    void EndReleases(const ULDHumanoidVisualComponent& Source);
    // A looping generated system owned by the caller (a ground state, a status on a body, a flight): made on Owner's actor
    // and attached to Owner, its user parameters (world space) set on every call. ESystem::Count, a missing asset or a
    // render-less process removes Existing and returns null. The caller keeps the result and destroys it with itself.
    // A body's burn or rot (bBodyStatus) wears the original fluid system under the hero focus and view culling
    // (LDImpactFx::HeroFluidShown); the caller then keeps a stable handle and ends it with RestLoop.
    UNiagaraComponent* ShowLoop(USceneComponent& Owner, UNiagaraComponent* Existing, LDSliceVfx::ESystem System, const FVector& Start,
        const FVector& End, const FLinearColor& Tint, float Width, float Intensity, float Seconds, bool bFocus, bool bBodyStatus = false);
    // A generated system bound to nothing (a fall's knockout plays out after the body is gone), stopped after Seconds.
    UNiagaraComponent* PlayFree(LDSliceVfx::ESystem System, const FVector& Start, const FVector& End, const FLinearColor& Tint, float Width,
        float Seconds, const LDSliceVfx::FLook& Look);
    // Apply the gameplay presentation size around the current fog or freeze layer origin.
    static void ApplyFogAndFreezeVisualSize(UNiagaraComponent& Effect);
    // The event's editable Niagara layers all start at the same world-space point in this frame.
    void PlayFreezeOrb(ULDHumanoidVisualComponent& Body, const FVector& Chest);
    void PlayBodyEvent(LDSliceVfx::EBodyEvent Event, const FVector& At, USceneComponent* Anchor = nullptr,
        const ULDHumanoidVisualComponent* CastSource = nullptr, float AgeSeconds = 0.f, const FRotator& Rotation = FRotator::ZeroRotator);
    // One part of an element reaction's original burst (PlayBodyEvent's layers) under the reaction budget: a true duplicate
    // (LDImpactFx::FindDuplicateBurst) merges into the live one, an instant part out of view is skipped, and over
    // LDImpactFx::MaxReactionBursts the first of PickReactionDrop ends. Whether it showed. bPriority: the own body's or one
    // the local player caused.
    bool PlayReactionEvent(uint8 Reaction, LDSliceVfx::EBodyEvent Part, const FVector& At, bool bPriority, float AgeSeconds = 0.f);
    // Ends a loop ShowLoop returned (its state is over or its body cannot show it): a worn burn or rot parks its original
    // system for reuse (LDImpactFx::FluidPoolCap), any other loop deactivates at once.
    void RestLoop(UNiagaraComponent* Effect);
    // A third-party pack system at At, scaled; it plays out and frees itself. Loaded on first use: a missing pack is logged
    // once and the layer is skipped (the game runs without it). Scale follows the local effect strength.
    UNiagaraComponent* PlayPack(LDSliceVfx::EPack Pack, const FVector& At, float Scale, const FRotator& Rotation = FRotator::ZeroRotator);
    void PlayPickup(const FVector& Foot, const FVector& Chest, bool bReduced);
    void PlayZapRelease(const FVector& Hand, const LDSliceVfx::FLook& Look, float AgeSeconds);
    // A prop mesh a skill's observed proxy is drawn with (LDSliceVfx::EMesh past the slashes); null while it is missing.
    UStaticMesh* PropMesh(LDSliceVfx::EMesh Mesh);
    // The supporting floor under At (the point itself when nothing is below it within reach).
    FVector FloorUnder(const FVector& At) const { FVector Normal; return GroundUnder(At, Normal); }
    // A basic or finisher hit on Victim's Chest struck from From's side, bound to Victim.
    void Hit(const ULDHumanoidVisualComponent& Victim, const FVector& From, const FVector& Chest, bool bFinisher, const LDSliceVfx::FLook& Look, float AgeSeconds);
    // A public ground state's own looping effect (ELDGroundStateKind: the field, a puddle, ice, a fire floor, miasma) on Owner
    // at its authoritative radius; Alpha <= 0 removes it. OwnerSeat: the own body's seat shows the decoration in full.
    void ShowGround(const AActor& Owner, uint8 Kind, const FVector& Centre, float RadiusCm, float Alpha, uint8 OwnerSeat,
        const FVector4& Layout = FVector4(0, 0, 0, 0));
    // P3-C: one of a fire floor's sparse half-body rim jets (LDImpactFx::FireRimScale, spread LDImpactFx::FireRimSpread) on the floor under At, owned by the
    // caller like ShowLoop; null (Existing removed) where it cannot show.
    UNiagaraComponent* ShowFireRim(USceneComponent& Owner, UNiagaraComponent* Existing, const FVector& At, float GroundRadiusCm);
    void FinishMiasma(const AActor& Owner);
    // The generated system of a ground state kind; ESystem::Count for a kind without one.
    static LDSliceVfx::ESystem GroundSystem(uint8 Kind);
    // Whether an effect is the electric field (NS_LDField).
    bool IsField(const UNiagaraComponent* Effect) const;
    // Whether an effect is a ground state's standing effect (the field or another kind's).
    bool IsGround(const UNiagaraComponent* Effect) const;
    // The approved radius of a reaction's splash or zone (fog, overload, methane; cm) and the freeze's root time (s); 0 when the
    // reaction has none or the content is unavailable.
    float ReactionRadiusCm(uint8 Reaction);
    float FreezeRootSeconds();
    int32 LiveSliceCount() const { return LiveSlices.Num(); }
    // A visible skill effect's own particles: its flight trail or ground zone on Owner, and its appear burst.
    // (A look with its own designed system, LDSliceVfx::EffectSystemOf, shows that; MoveEffect then keeps it on the proxy.)
    void MoveEffect(UNiagaraComponent* Effect, const FVector& At, const FRotator& Heading) const;
    // Elements: a crafted flight's (FLDObservedProjectileView::Elements); its main element inks the designed look.
    UNiagaraComponent* ShowEffect(USceneComponent& Owner, UNiagaraComponent* Existing, ELDObservedProjectileLook Look,
        float RadiusCm, const FRotator& Heading, uint8 Elements = 0);
    // P1-E: the directional flight's Niagara system, resolved with the other body-event layers (EnsureLoaded); null until
    // they resolved or where nothing renders. A label object is never loaded at runtime (RuntimeLabelLayers).
    UNiagaraSystem* GetSkillProjectileFlight() const;
    UNiagaraSystem* GetChargeSystem() const;
    // The player death splat (特效_玩家阵亡's one layer, LDPlayerDeathFx), streamed with the world's effects.
    UNiagaraSystem* GetPlayerDeathSystem() const;
    // P1-E: the speed the flight's authored core runs at (User.ProjectileSpeedCmPerSec, the proxy's source offset): gameplay
    // data, the approved native directional flight (NativeFlightSpeedCmPerSec), never a Niagara or label default.
    double GetSkillProjectileSpeedCmPerSec() const;
    // The approved projectile_speed (cm/s) of the Q directional blank (ELDDemoAbilityId::CraftQDirectional), the native flight
    // every directional skill starts from; LDObservation::SkillFlightCoreSpeedCmPerSecond without that row.
    static double NativeFlightSpeedCmPerSec(const FLDDemoContentDefinitions* Definitions);
    // A body-event label's Explicit layers (PrimaryAssetLabel:LabelName) from the asset registry's bundle data, the label
    // itself left out: loading a label object in a game process re-registers its rules on every load (UPrimaryDataAsset::
    // PostLoad → UPrimaryAssetLabel::UpdateAssetBundleData → UAssetManager::SetPrimaryAssetRules, "Duplicate Rule overrides").
    static void RuntimeLabelLayers(const TCHAR* LabelName, TArray<FSoftObjectPath>& Out);
    UNiagaraSystem* GetBurstSystem() const { EnsureLoaded(TEXT("GetBurstSystem")); return BurstSystem; }
    UNiagaraSystem* GetZoneSystem() const { EnsureLoaded(TEXT("GetZoneSystem")); return ZoneSystem; }
    void ClearFor(const ULDHumanoidVisualComponent& Source);
    // Removes the bursts bound to Owner at once (a skill-effect proxy removed by a reset or visibility change).
    void ClearForActor(const AActor& Owner);
    int32 LiveCount() const { return Live.Num(); }
    int32 LiveLayerCount() const { return LiveLayers.Num(); }
    // The pooled layer components shared by the hit layers and the slice layers.
    static constexpr int32 MaxLayers = 96;
    const ULDCombatVfxCatalog* GetCatalog() const { EnsureLoaded(TEXT("GetCatalog")); return Catalog; }
    // The world's effect assets are loaded (the background load finished, or a first use waited for it).
    bool IsLoaded() const { return bAssetsLoaded; }
private:
    struct FLive
    {
        TWeakObjectPtr<const ULDHumanoidVisualComponent> Source;
        TWeakObjectPtr<const AActor> OwnerActor;
        bool bBound = true;
        TWeakObjectPtr<UNiagaraComponent> Effect;
        float InitialAge = 0;
        float WaitingSeconds = 0;
        bool bStarted = false;
        // A looping effect (the Chain) is deactivated once it has run this long; negative never.
        float StopAfter = -1, Age = 0;
        // An anticipation (a swing's telegraph), cleared with ClearTelegraphs.
        bool bTelegraph = false;
        bool bFreezeOrb = false;
        // Its budget kind, whether it is the local player's, decoration, and the generated system it plays (Count: other).
        LDImpactFx::EBudget Budget = LDImpactFx::EBudget::Hit;
        bool bOwn = false;
        bool bDecor = false;
        LDSliceVfx::ESystem System = LDSliceVfx::ESystem::Count;
        // A field: the next time (its age) its arcs reach for the bodies standing in it.
        float NextBite = 0;
        // A standing ground state's kind (ShowGround; 0 for every other effect) and what it last showed.
        uint8 Ground = 0;
        // P3-F: a ground interior over LDImpactFx::MaxGroundDecor, paused and hidden (TrimGroundDecor).
        bool bGroundTrimmed = false;
        FVector GroundCentre = FVector::ZeroVector;
        float GroundRadius = 0, GroundStrength = 0;
        FVector4 GroundLayout = FVector4(0, 0, 0, 0);
    };
    // Keeps the short effects under LDImpactFx::MaxBursts: the oldest goes. Standing ground states are never evicted: their
    // shown interiors count in the pool and the excess pauses hidden (TrimGroundDecor, P3-F).
    void MakeRoom();
    // Removes what Live's entries of Budget exceed its cap by (after a new one joined it).
    void EnforceBudget(LDImpactFx::EBudget Budget);
    TArray<LDImpactFx::FBudgetEntry> BudgetEntries(TArray<int32>& OutIndex) const;
    // P3-F: pauses and hides the ground interiors LDImpactFx::GroundDecorShown leaves out, and shows those it keeps.
    void TrimGroundDecor();
    struct FLiveLayer
    {
        TWeakObjectPtr<const ULDHumanoidVisualComponent> Source;
        bool bBound = false;
        int32 Slot = INDEX_NONE;
        LDHitVfx::FLayer Layer;
        float Age = 0;
        FVector At = FVector::ZeroVector;
        FVector Normal = FVector::UpVector;  // a ground mark's supporting surface at spawn
    };
    struct FLiveSlice
    {
        TWeakObjectPtr<const ULDHumanoidVisualComponent> Source;
        TWeakObjectPtr<const AActor> OwnerActor;
        bool bBound = false;
        int32 Slot = INDEX_NONE;
        LDSliceVfx::FLayer Layer;
        float Age = 0;
        float ExternalAlpha = 1;
        FVector Ground = FVector::ZeroVector;   // flat layers: the supporting surface under At at spawn
        FVector Normal = FVector::UpVector;
    };
    TArray<FLiveSlice> LiveSlices;
    struct FStrike
    {
        TWeakObjectPtr<const ULDHumanoidVisualComponent> Source;
        LDSliceVfx::EStrike Strike = LDSliceVfx::EStrike::None;
        FVector From = FVector::ZeroVector, Dir = FVector::ZeroVector, Last = FVector::ZeroVector;
        double At = 0;
        bool bOwn = false;
        int32 Hits = 0;
        FLDObservedCastView Cast;
    };
    TArray<FStrike> Strikes;
    void Release(int32 Index);
    void ReleaseLayer(int32 Index);
    void ReleaseSlice(int32 Index);
    void PlaceSlice(FLiveSlice& Shown);
    FVector GroundUnder(const FVector& At, FVector& OutNormal) const;
    // A field's arcs reaching for the bodies standing in it (Tick, every 0.4 s of the field's life).
    void Bite(const UNiagaraComponent& Field);
    // A pooled generated system with the common user parameters set and activated; null when it cannot show.
    UNiagaraComponent* SpawnGenerated(LDSliceVfx::ESystem System, const FVector& Start, const FVector& End, const FLinearColor& Tint, float Width,
        float Intensity, float Seconds, bool bFocus);
    UNiagaraComponent* SpawnConfigured(UNiagaraSystem* Asset, const FVector& Start, const FVector& End, const FLinearColor& Tint,
        float Width, float Intensity, float Seconds, bool bFocus, const FVector4& Layout = FVector4(0, 0, 0, 0));
    UPROPERTY() TObjectPtr<UNiagaraSystem> RecoveryPickupSystem;
    UPROPERTY() TObjectPtr<UNiagaraSystem> ZapReleaseSystem;
    UPROPERTY() TObjectPtr<UNiagaraSystem> RotBodySmoke;
    UPROPERTY() TObjectPtr<UNiagaraSystem> ChillBody;
    UPROPERTY() TObjectPtr<UNiagaraSystem> BurnBody;
    UPROPERTY() TObjectPtr<UNiagaraSystem> MiasmaCloud;
    UPROPERTY() TObjectPtr<UNiagaraSystem> FireGroundJet;
    bool LoadSliceAssets();
    bool bSliceAssetsTried = false, bSliceAssetsReady = false;
    UPROPERTY() TObjectPtr<UMaterialInterface> SliceMaterial;
    UPROPERTY() TObjectPtr<UStaticMesh> SliceQuad;
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> SlashMeshes;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> SliceTextures;
    struct FLiveGhost
    {
        TWeakObjectPtr<const ULDHumanoidVisualComponent> Owner;
        // A rim shell (FGhosts::bShell) keeps following this body's pose; an afterimage stays where it was left.
        TWeakObjectPtr<const USkeletalMeshComponent> Source;
        int32 Slot = INDEX_NONE;
        float Age = 0;
        LDHitVfx::FGhosts Look;
        // A fog silhouette (FogSilhouette): no owner; it slides Drift from From instead of following any pose.
        bool bFree = false;
        FVector From = FVector::ZeroVector;
        FVector Drift = FVector::ZeroVector;
    };
    void ReleaseGhost(int32 Index);
    // A pooled copy of Source's current pose painted for Ghosts (shown), or INDEX_NONE when none can be shown.
    int32 TakeGhostSlot(const USkeletalMeshComponent& Source, const LDHitVfx::FGhosts& Ghosts);
    // A new hidden, non-ticking ghost copy and its ghost paint, pooled as the returned slot (not yet free).
    int32 AddGhostSlot();
    bool LoadLayerAssets();
    // Slot kinds: a hit layer plane, a shield shell sphere, a slice quad, then one per slash mesh.
    enum ESlotKind : uint8 { SlotPlane, SlotShell, SlotQuad, SlotSlash };
    int32 TakeSlot(uint8 Kind);
    void Configure(int32 Slot, uint8 Kind);
    void PlaceLayer(FLiveLayer& Live, float Brightness);
    UPROPERTY() TObjectPtr<ULDCombatVfxCatalog> Catalog;
    // Every body event's Niagara layers in label order, the event's run starting at BodyEventFirst[event] (the last entry
    // closes the final run); resolved at warm-up from RuntimeLabelLayers and kept loaded.
    UPROPERTY() TArray<TObjectPtr<UNiagaraSystem>> BodyEventSystems;
    int32 BodyEventFirst[int32(LDSliceVfx::EBodyEvent::Count) + 1] = {};
    TConstArrayView<TObjectPtr<UNiagaraSystem>> BodyEventLayers(int32 Event) const;
    UPROPERTY() TObjectPtr<UNiagaraSystem> PlayerDeathSystem;
    UPROPERTY() TObjectPtr<AActor> LayerHost;
    UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
    UPROPERTY() TObjectPtr<UMaterialInterface> LayerMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> ShellMaterial;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> Masks;
    UPROPERTY() TObjectPtr<UTexture2D> ScreenEdge;
    // Pooled layer components; a slot is free while no live layer uses it.
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Slots;
    TArray<uint8> SlotKinds;
    // Each slot's paint per material family (hit layer, shell, slice), made the first time the slot takes that family and
    // kept when it is re-meshed: every use writes all of its parameters, as a same-kind reuse always has.
    static constexpr int32 PaintFamilies = 3;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> SlotPaints;
    TArray<int32> FreeSlots;
    TArray<FLiveLayer> LiveLayers;
    UPROPERTY() TObjectPtr<UMaterialInterface> GhostMaterial;
    UPROPERTY() TArray<TObjectPtr<UPoseableMeshComponent>> GhostSlots;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> GhostPaints;
    // The rim shell paint of each ghost slot (FGhosts::bShell), made on first use.
    UPROPERTY() TObjectPtr<UMaterialInterface> BodyGlowMaterial;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ShellPaints;
    UMaterialInstanceDynamic* PaintOf(int32 Slot, bool bShell);
    TArray<int32> FreeGhosts;
    TArray<FLiveGhost> LiveGhosts;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    bool bContentTried = false;
    // The approved content the skill lookups read, loaded once; Content stays null when it is unavailable.
    void LoadContent();
    void WarmUp();
    // The effect assets stream in the background from world start (a create or join no longer stalls on them); their
    // completion resolves them and starts the warm-up. A use before that waits for the rest of the load once.
    FStreamableManager Streamable;
    TSharedPtr<FStreamableHandle> LoadHandle;
    bool bAssetsLoaded = false;
    void FinishLoad();
    // A use before the background load finished waits for the rest of it once (LD_VFX_LATE_SYNC need=<Need>).
    void EnsureLoaded(const TCHAR* Need) const;
    // The background load runs on the game thread's async-loading slice in an editor build; while it runs, the world asks
    // the engine for its high-priority extra slice (AWorldSettings::bHighPriorityLoadingLocal), restored when it ends.
    bool bBoostedLoading = false;
    void EndLoadingBoost();
    double LoadRequestedAt = 0., LoadDoneAt = 0.;
    // The effects a match's first frame plays (the own spawn) stream first, as their own request, so its frame need not
    // wait for the whole set; before the whole set is in, a body event resolves only its own layers (EventLayersNow).
    TSharedPtr<FStreamableHandle> EarlyHandle;
    // What a first creation (wall, trap, board, tape, stake) and its ground marks load by name on first use (the creation
    // props, the proxies' tint material, the aim and runway decal art), streamed ahead of the effects as their own small
    // request and held for the world's life (LD_CREATION_PRELOADED), so a first wall's rise warning never waits on a load.
    TSharedPtr<FStreamableHandle> CreationHandle;
    double CreationRequestedAt = 0.;
    void RequestCreationPreload(const UWorld& World);
    // Every game-thread sync package load in this world, named (LD_SYNC_LOAD), up to a bound: the next first-use hitch says
    // what it waited on.
    FDelegateHandle SyncLoadWatch;
    int32 SyncLoadsLogged = 0;
    UPROPERTY() TArray<TObjectPtr<UNiagaraSystem>> EarlyEventSystems;
    int32 EarlyEventFirst[int32(LDSliceVfx::EBodyEvent::Count)] = {};
    int32 EarlyEventNum[int32(LDSliceVfx::EBodyEvent::Count)] = {};
    bool bEarlyEventTried[int32(LDSliceVfx::EBodyEvent::Count)] = {};
    TConstArrayView<TObjectPtr<UNiagaraSystem>> EventLayersNow(int32 Event);
    UPROPERTY() TArray<TObjectPtr<UNiagaraSystem>> EarlyGenerated;
    UNiagaraSystem* GeneratedNow(LDSliceVfx::ESystem System);
    // The warm-up queue (LDImpactFx::WarmStepBudgetSeconds per frame): each system compiles (editor) and/or plays once out of
    // sight; the fluid systems come last and warm for a few frames.
    struct FWarmStep
    {
        TWeakObjectPtr<UNiagaraSystem> System;
        bool bCompile = false, bSpawn = true, bFluid = false;
    };
    TArray<FWarmStep> WarmQueue;
    int32 WarmNext = 0;
    int32 WarmFrames = 0;
    double WarmBeganAt = 0., WarmLongestStep = 0.;
    bool bWarmLayers = false, bWarmSlices = false;
    void StepWarmUp(double BudgetSeconds);
    // Bodies first shown before the load finished: their afterimage copies register once it has (WarmGhost).
    TArray<TWeakObjectPtr<const USkeletalMeshComponent>> PendingGhosts;
    struct FWarming
    {
        TWeakObjectPtr<UNiagaraComponent> Effect;
        float At = 0.f;
    };
    TArray<FWarming> Warming;
    TSet<TWeakObjectPtr<const UObject>> WarmedMeshes;
    float WarmSeconds = 0;
    int32 WarmedCount = 0;
    bool bLayerAssetsTried = false, bLayerAssetsReady = false;
    LDHitVfx::FScreenFlash Flash;
    double FlashAt = -1;
    UPROPERTY() TObjectPtr<UNiagaraSystem> BurstSystem;
    UPROPERTY() TObjectPtr<UNiagaraSystem> ZoneSystem;
    UPROPERTY() TArray<TObjectPtr<UNiagaraSystem>> GeneratedSystems;
    UPROPERTY() TObjectPtr<UNiagaraSystem> PackSystems[int32(LDSliceVfx::EPack::Count)];
    bool bPackTried[int32(LDSliceVfx::EPack::Count)] = {};
    // A shipped pack's system, loaded once (null when missing, logged once).
    UNiagaraSystem* LoadPack(LDSliceVfx::EPack Pack);
    void Track(UNiagaraComponent* Effect, const ULDHumanoidVisualComponent* Source, float AgeSeconds, const AActor* OwnerActor = nullptr);
    UNiagaraComponent* SpawnKit(const FVector& At, const LDHitVfx::FBurst& Burst);
    TArray<FLive> Live;
    // PlayBodyEvent's layers without the view check; OutSpawned (a reaction burst) collects the components, which are then
    // never pooled, so a destroyed one stays gone.
    void PlayBodyEventLayers(LDSliceVfx::EBodyEvent Event, const FVector& At, USceneComponent* Anchor, const ULDHumanoidVisualComponent* CastSource,
        float AgeSeconds, const FRotator& Rotation, TArray<TWeakObjectPtr<UNiagaraComponent>>* OutSpawned);
    // The local view this frame (LDImpactFx::FViewVolume, invalid without one) and the point "nearest" is measured from.
    const LDImpactFx::FViewVolume& CurrentView() const;
    mutable LDImpactFx::FViewVolume CachedView;
    mutable FVector CachedFocus = FVector::ZeroVector;
    // 特效灯光上限: the light gate pass (LDImpactFx::MaxEffectLights), the systems known to carry the gate and the lit ones.
    void BudgetEffectLights();
    double LightBudgetAt = -1.;
    TMap<TWeakObjectPtr<UNiagaraSystem>, bool> LightGated;
    TSet<TWeakObjectPtr<UNiagaraComponent>> LitEffects;
    mutable uint64 ViewFrame = MAX_uint64;
    // One body's worn burn or rot (ShowLoop with bBodyStatus): the original fluid system while it is a hero in view, else the
    // light layer, which is also the caller's stable handle.
    struct FFluidWearer
    {
        TWeakObjectPtr<USceneComponent> Owner;
        bool bBurn = true;
        TWeakObjectPtr<UNiagaraComponent> Fluid;
        TWeakObjectPtr<UNiagaraComponent> Light;
        FVector Start = FVector::ZeroVector, End = FVector::ZeroVector;
        FLinearColor Tint = FLinearColor::White;
        float Width = 0.f, Intensity = 0.f, Seconds = 0.f;
        bool bOwn = false;
        bool bWorn = false;
        bool bInView = true;
        bool bHero = false;
        // World seconds its fluid instance was parked; negative while it shows (or there is none).
        double ParkedAt = -1.;
        // World seconds of its last ShowLoop: a wearer without a light layer gives the caller no handle to rest, so it ends
        // when it is not shown for a second.
        double SeenAt = 0.;
    };
    TArray<FFluidWearer> Wearers;
    UNiagaraComponent* ShowBodyFluid(USceneComponent& Owner, UNiagaraComponent* Existing, bool bBurn, const FVector& Start, const FVector& End,
        const FLinearColor& Tint, float Width, float Intensity, float Seconds, bool bOwn);
    // Shows, parks or switches a wearer's systems for its current state; bParameters also writes its latest look.
    void ApplyWearer(FFluidWearer& Wearer, bool bParameters);
    void AssignHeroes();
    // Per frame: drops wearers whose body is gone, releases long-parked instances, re-checks the view and the hero slots.
    void UpdateWearers();
    // Room for one more fluid instance of a kind under LDImpactFx::FluidPoolCap.
    void MakeFluidRoom(bool bBurn);
    struct FReactionLive
    {
        LDImpactFx::FReactionBurst Burst;
        TArray<TWeakObjectPtr<UNiagaraComponent>> Effects;
    };
    TArray<FReactionLive> Reactions;
    void PruneReactions();
    void EndReaction(int32 Index);
    // The fluid systems warm for a few frames (their Grid3D shaders and PSOs), then go.
    static constexpr uint64 FluidWarmMinFrames = 8;
    static constexpr uint64 FluidWarmMaxFrames = 240;
    TArray<TWeakObjectPtr<UNiagaraComponent>> WarmingFluid;
    uint64 WarmFluidFrame = 0;
};
