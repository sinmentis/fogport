#pragma once

#include "CoreMinimal.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDCombatEvaluationTypes.h"

enum class ELDDemoTargetMode : uint8;
enum class ELDCombatElement : uint8;

struct FLDDemoAbilityValues;

struct FLDCombatEntityRecord;
struct FLDCombatActiveTerms;
struct FLDCombatHit;
struct FLDBodyCombatState;
struct FLDCombatBodyRef;
struct FLDPassiveEffectRef;
struct FLDDemoPolicies;
struct FLDBrawlBuild;
struct FLDAttributeProjection;
struct FLDDemoContentParameters;
struct FLDDemoGrammarParameters;
enum class ELDMilestoneStat : uint8;
class FLDDemoContentSnapshot;
class FLDCompileContent;

// The material class of the wall a push struck (the pin's grit and thud only): a player-built wall or bag, a metal rail,
// fence, gate or pole, or anything else (concrete: masonry, stone, brick, ground, invisible blockers).
enum class ELDWallSurface : uint8 { Concrete, Rail, Creation };

// The executable terms of the innate D dash (D19).
struct FLDInnateDashTerms
{
    FLDDemoRational DistanceCm;
    int64 DurationMs=0;
    // Whole cooldown issued at release; cooldown haste does not apply to the innate dash. The dash costs no momentum.
    int64 CooldownMs=0;
};

// Execution limits shared by admission, release and the owner view, checked in this fixed order.
struct FLDActiveGateInput
{
    int64 NowMs=0;
    int64 ReadyAtMs=0;           // the source's persistent track end
    // Skill charges (SkillCharges): a track of N charges is a timeline that is full at ReadyAtMs, each charge recovering
    // over ChargeMs (the duration last issued on the track); a cast needs one charge: ReadyAtMs - (N-1) x ChargeMs <= now.
    int32 Charges=1;
    int64 ChargeMs=0;
    int64 MomentumP2=0;
    int64 MomentumCostP2=0;
    bool bDash=false;            // the active moves the body (POLICY.RootBlocks Dash applies)
    const TArray<FLDCombatRoot>* Roots=nullptr;
    // The control matrix (Director::IsActionBlocked): Stun or taunt blocks the entry's cast;
    // Root, Stun or taunt blocks displacement. A taunted body may only basic-attack its taunter: no Q/W/D.
    bool bControlBlocked=false;
    bool bDisplacementBlocked=false;
    bool bCheckBusy=false;       // admission only: another ability is winding up
    bool bAbilityInProgress=false;
};

// Release of a basic attack whose windup legally started (target in range, observed and in clear sight at the start).
// 2026-11-07 user decision ("once the windup starts the hit is certain, even if the target ran far") -- the swing lands on
// its committed target life however far that body went: distance is deliberately not an input. A later 2026-11-07 user
// decision ("let's add back the visibility and line of sight check") restores the 2026-11-06 release terms: the target
// must still be observed (contender attackers) and in clear sight (every attacker) at the release.
struct FLDBasicReleaseInput
{
    // The attacker's own state: a Disarm/Stun/knockback that landed during the windup, or a taunt toward another body.
    bool bAttackBlocked=false;
    bool bTauntAllows=true;
    // The life the windup committed to, and that entity's registered body now (invalid when it has none).
    FLDCombatBodyRef Committed;
    FLDCombatBodyRef Current;
    bool bCurrentPendingDeath=false;  // that body already took its lethal hit
    bool bTargetPresent=false;        // its contender is still a present member (camp members: true)
    bool bSelf=false;
    // At the release: a contender attacker still observes that same life (camp perception is the camp module's duty, so a
    // camp attacker passes true), and the footpoints have clear sight.
    bool bObserved=false;
    bool bClearSight=false;
};

// How the Direct receipt window answers one owner sequence.
enum class ELDDirectSequenceVerdict : uint8
{
    Fresh,      // judge it now
    Replay,     // a recorded request with the same terms: answer its receipt
    Conflict,   // a recorded sequence with different terms
    Expired     // at or below the high-water mark and no longer recorded: never judged again
};

// P1-C 单一权威几何: one release's radii (cm) as the authority hits with them. The owner's entry view
// (FLDCombatEntryView::AreaRadiusCm, ZoneRadiusCm, ProjectileRadiusCm), every observer's public cast look (LDCastLook::Compose)
// and the ground impact's landing preview carry these values; no reader recomputes them from the ability rows.
struct FLDReleaseGeometry
{
    // The self area round the caster's feet (its first self_area), the ground impact (its first ground_impact) and that
    // impact's inner ring, the widest zone the release leaves and a directional flight's half width; 0 where it has none.
    double SelfAreaCm=0.;
    double ImpactCm=0.;
    double ImpactInnerCm=0.;
    double ZoneCm=0.;
    double FlightHalfWidthCm=0.;
    // The caster's body growth in them: SelfScale on the self area (大块头有威慑 beside the cards' reshapes, and 越杀越大),
    // GrowScale (越杀越大 alone) on every other radius (LDCombatSourceRules::GrownZoneCm for each zone layer).
    double SelfScale=1.;
    double GrowScale=1.;
};

namespace LDCombatSourceRules
{
    // One skill-class hit of Source on Target under Ref, with Source's current AD/AP as its source values. EffectId is
    // taken as given (an invalid one stays invalid); credit goes to a contender source only.
    LOCKDOWN_API FLDCombatHit AbilityHitOf(const FLDBodyCombatState& Source, const FLDCombatSourceRef& Ref,
        const FLDCombatBodyRef& Target, const FGuid& EffectId);
    // 越杀越大: the radius multiplier of a body's kill growth in percent (DAILY.GrowPerKill per stack; 1 without stacks).
    LOCKDOWN_API double KillGrowScale(int32 GrowPct);
    // The geometry of a release from its compiled terms (Target and Values already carry the cards and reshapes) grown by
    // its caster's body: SelfScale on the self area, GrowScale on the impact, its inner ring, the zones and the flight width.
    LOCKDOWN_API FLDReleaseGeometry ReleaseGeometryOf(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values,
        double SelfScale, double GrowScale);
    // One zone layer's radius as the authority lays it: its compiled radius grown by 越杀越大 (FLDReleaseGeometry::GrowScale).
    LOCKDOWN_API double GrownZoneCm(const FLDDemoEffectDefinition& Zone, double GrowScale);
    // link_line: whether the release's stake stands at its caster's foot (every delivery but a ground point or a locked target,
    // and any release that also leaves a bag, wall, trap, zone or tape, so the line runs from the caster to it) rather than
    // on its ground point or its locked target's feet. The authority's placement and the owner's aim preview both read it.
    LOCKDOWN_API bool StakeAtCasterFoot(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Values);
    // build_wall 筑墙 (SKILL.WallLengthCap): the whole length a wall of the composed Values may grow to under its area terms
    // (its run plus a body thickness at each end, as ShapeBagBlocker stands it): CapBp of its composed whole length, exact;
    // zero (Numerator 0) without a wall or a cap.
    LOCKDOWN_API FLDDemoRational WallLengthCap(const FLDDemoAbilityValues& Values, int64 CapBp);
    // Holds every wall of Values to Cap of whole length: past it its run shortens to Cap less its two end thicknesses (at
    // least 1 cm, so it stays a wall); its thickness and blast keep their growth. Nothing with a zero Cap.
    LOCKDOWN_API void CapWallLength(FLDDemoAbilityValues& Values, const FLDDemoRational& Cap);
    // The receipt window is consulted first, so a refusal recorded above the high-water mark (Navigation refused it
    // before Combat judged it) replays. A shift-queued step was checked unseen when it was queued and runs once from
    // the queue, so a newer sequence judged meanwhile does not expire it.
    LOCKDOWN_API ELDDirectSequenceVerdict DirectSequenceVerdict(bool bRecorded, bool bSameTerms, uint64 Sequence,
        uint64 HighWater, bool bQueuedStep);
    // Persistent source and cooldown identity of the innate dash on every contender record.
    LOCKDOWN_API const FName& InnateDashId();
    // D19: the approved CHARACTER dash terms.
    LOCKDOWN_API bool InnateDashTerms(const FLDDemoContentSnapshot& Content, FLDInnateDashTerms& Out, FString& Error);
    LOCKDOWN_API FLDAttributeProjectionResult ProjectBuildInput(const FLDBuildProjectionInput& Build,
        const FLDDemoContentSnapshot& Content);
    // Card resolution and compilation are shared with the owner's read-only install preview (LDCombatCards.cpp).
    LOCKDOWN_API bool CollectCardEffects(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
        const FLDDemoContentSnapshot* Content, TArray<FLDPassiveEffectRef>& Out, FString& Error);
    LOCKDOWN_API bool CollectCardEffects(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
        const FLDCompileContent* Content, TArray<FLDPassiveEffectRef>& Out, FString& Error);
    // The cards' temporary attack speed of a body: Y15 per missing HP percent of Build, A12 per live focus stack up to each
    // copy's max stacks (copies add). Shared by the authority's temporary terms and the owner's install preview.
    // The attack-speed ratio above the base rate in Final (bp; the level's growth counts, never below zero).
    LOCKDOWN_API int64 AttackSpeedBonusBp(const FLDProjectedAttributes& Final, const FLDDemoContentParameters& Parameters);
    // CARDS.SkillScale* (bBasic false) or CARDS.BasicScale* (true): the damage (P2) one distinct card of Stat adds, read from
    // its holder's Final: strength x AD, brains x AP, physique x max HP, thick skin x resistance, agility per +100% attack
    // speed above the base rate.
    LOCKDOWN_API int64 CardStatTermP2(const FLDProjectedAttributes& Final, const FLDDemoContentParameters& Parameters,
        ELDMilestoneStat Stat, bool bBasic);
    // The sum of CardStatTermP2 over the distinct cards installed on Target (a skill: on Active; the body: its body cards),
    // copies of one card counted once. Final, when given, is the holder's attributes now (temporary terms included);
    // otherwise Projection.Final.
    LOCKDOWN_API bool CardScaleTermP2(const FLDAttributeProjection& Projection, FName Active, ELDCardTargetKind Target,
        const FLDCompileContent& Content, int64& OutP2, FString& Error, const FLDProjectedAttributes* Final=nullptr);
    LOCKDOWN_API bool CardHasteBp(const FLDAttributeProjection& Build, int64 HpP2, int64 MaxHpP2, int32 FocusHits,
        const FLDDemoContentSnapshot* Content, int64& Out, FString& Error);
    // ScaleFinal: the attributes the CARDS.SkillScale* term reads (the caster's current ones at release); every other term
    // compiles from Projection.
    LOCKDOWN_API bool CompileCardActive(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
        const FLDDemoContentSnapshot* Content, FLDCombatActiveTerms& Terms, FString& Error,
        const FLDProjectedAttributes* ScaleFinal=nullptr);
    // The same compile over whatever holds the catalog: the build page's preview calls this one.
    LOCKDOWN_API bool CompileCardActive(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
        const FLDCompileContent& Content, FLDCombatActiveTerms& Terms, FString& Error);
    // "效果变大" / "效果 60%": every value of a release but its direct damage (the package multiplier carries that) times
    // ShareBp: shields, heals, self buffs, bleeds and control times; with bDistances also pushes, pulls and the caster's own
    // dash and recoil (their time with them, so the speed stays).
    LOCKDOWN_API void ScaleReleaseEffects(FLDCombatActiveTerms& Terms, int64 ShareBp, bool bDistances);
    // A value grown by GrowBp the way every release multiplier composes (whole ten-thousandths exact, the rest truncated).
    LOCKDOWN_API int64 GrowByBp(int64 Value, int64 GrowBp);
    // The release-time growth of a compiled release (its Values), in the order the authority applies it: all_in by the paid
    // share of the cost (bAllIn: a release that may go all in), charge (bCharge), low_hp_amp per missing tenth of health and
    // tally_double (bTallyDue: this release reaches its marks). Each Bp is 10000 when its card is absent or does not act.
    // The owner's skill popup reads the same numbers from the owner's current momentum and health.
    struct FLDReleaseGrowthInput
    {
        bool bAllIn=false, bCharge=false, bTallyDue=false;
        int64 PaidP2=0, HpP2=0, MaxHpP2=0;
        // The most the summed steps grow the package to: ReleaseGrowthCapBp, or a ruleset's own (FLDBrawlBuild).
        int64 CapBp=30000;
    };
    struct FLDReleaseGrowth
    {
        int64 AllInBp=10000, ChargeBp=10000, LowHpBp=10000;
        bool bTallyDouble=false;
        int64 CapBp=30000;
        // low_hp_amp and tally_double grow the package and the stuns together.
        int64 AmpBp() const { return bTallyDouble ? LowHpBp*2 : LowHpBp; }
    };
    LOCKDOWN_API FLDReleaseGrowth ReleaseGrowth(const FLDDemoAbilityValues& Values, const FLDReleaseGrowthInput& Input);
    // The damage package multiplier a release settles with: CompiledBp grown by the steps together, their gains added (not
    // multiplied) and held at Growth.CapBp (ReleaseGrowthCapBp: x3, 2026-12-20 numbers review: 梭哈, 蓄力, 亡命之徒 and 揍一下记一笔 once
    // multiplied to x10), then at most x10 (the damage evaluator's domain). bOutClamped: a bound cut it.
    LOCKDOWN_API int64 ReleasePackageBp(int64 CompiledBp, const FLDReleaseGrowth& Growth, bool* bOutClamped=nullptr);
    constexpr int64 ReleaseGrowthCapBp = 30000;
    // Whether the crafted skill Active holds one of the ruleset's skill amplifiers (FLDBrawlBuild::AmpCards).
    LOCKDOWN_API bool HoldsAmp(const FLDBrawlBuild& Rules, const FLDAttributeProjection& Projection, FName Active);
    // The most a chase_steal slows its chased body (35%), however many layers it holds.
    constexpr int64 ChaseSlowCapBp = 3500;
    constexpr int64 ReleasePackageCapBp = 100000;
    // Growth applied to a release's compiled terms as the authority does it: all_in scales every value and distance
    // (ScaleReleaseEffects), charge every value, the amp the stuns, and the package multiplier composes (ReleasePackageBp).
    // True when the x10 bound cut the package.
    LOCKDOWN_API bool ApplyReleaseGrowth(FLDCombatActiveTerms& Terms, const FLDReleaseGrowth& Growth);
    LOCKDOWN_API void ScaleInnateDash(FLDInnateDashTerms& Dash, const FLDCombatActiveTerms& Terms);
    LOCKDOWN_API void ApplyArcaneDiscount(ELDCombatSourceKind Kind, int64 CutBp, FLDCombatActiveTerms& Terms);
    // Grows a release's area by AreaBp: its flight or line width, a cone's reach, every area and creation radius (an impact's
    // and a trap's inner ring, a bag's body and wall). Terms.AreaBp multiplies by it.
    LOCKDOWN_API void ScaleReleaseArea(FLDCombatActiveTerms& Terms, int64 AreaBp);
    // The same with the radii (LDQuantity::EAreaShape::Radius, Terms.AreaBp) grown by RadiusBp and the band widths (Band,
    // Terms.BandAreaBp) by BandBp: an area grown as covered ground (战术专精 面积) passes the root of its factor for the radii.
    LOCKDOWN_API void ScaleReleaseArea(FLDCombatActiveTerms& Terms, int64 RadiusBp, int64 BandBp);
    // 糖葫芦 on a locked release: the flight that goes on through its target takes the slot's directional flight (Flight) as
    // this release grows it: its radius by the release's area (Terms.AreaBp), its speed by what the release sends travelling
    // (Terms.TravelSpeedBonusCmPerSec).
    LOCKDOWN_API void PierceFlightShape(const FLDDemoTargetDefinition& Flight, const FLDCombatActiveTerms& Terms, double& OutSpeedCmPerSec,
        double& OutRadiusCm);
    // home_turf (a release whose caster stands in one of its own creations): knockback and pull distance, control time,
    // area and creation lives grow by its ratio.
    LOCKDOWN_API void ApplyHomeTurf(FLDCombatActiveTerms& Terms);
    // A release's element: the first of fire, water, shock, chill and rot that its compiled payload applies (burn, wet,
    // electrify, chill, rot) or any of its element ground marks leaves; None without either. Card order never matters.
    LOCKDOWN_API ELDCombatElement ReleaseElement(const FLDDemoAbilityValues& Values);
    // Apply a directional projectile's compiled flight shape to its current cast reach.
    LOCKDOWN_API double FlightRangeCm(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Values, double CastReachCm);
    LOCKDOWN_API double FlightSpeedCmPerSec(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values);
    LOCKDOWN_API bool CastRangeCm(const FLDDemoContentSnapshot& Content, const FLDAttributeProjection& Projection,
        const FLDDemoTargetDefinition& Target, double& OutCm);
    // ControlBlocked for the entry's own action, Busy (admission only), Cooldown, MomentumShort, then ControlBlocked
    // for a moving active under a Root or displacement block; None when usable.
    LOCKDOWN_API ELDCombatReject ActiveGate(const FLDActiveGateInput& Input, const FLDDemoPolicies& Policies);
    // ControlBlocked when the attacker's own control ends the swing; TargetUnavailable when the committed target life is
    // gone (dead or dying, left the match, respawned as a new life or body) or no longer observed; Blocked when sight to it
    // is obstructed; None: the swing lands at any distance.
    LOCKDOWN_API ELDCombatReject BasicReleaseGate(const FLDBasicReleaseInput& Input);
    // CB-05: the swing missed rather than being cancelled: the committed target life still stands and is present, and only
    // sight to it (lost or obstructed during the windup) ended the swing. The attacker is told "未命中".
    LOCKDOWN_API bool BasicReleaseMissed(const FLDBasicReleaseInput& Input);

    // A build change touches the skill DefinitionId winding up in Entry when the entry's learned active or its 非攻击 toggle
    // changes or the cards on that skill differ: its terms, read at cast start and again at release, would change in between.
    LOCKDOWN_API bool TouchesSkill(const FLDBuildProjectionInput& Before, const FLDBuildProjectionInput& After, ELDCombatEntry Entry,
        FName DefinitionId);

    // COMBAT_AND_GROWTH sources and cooldowns: persistent cooldown binding for one complete post-change build. A learned definition keeps
    // its single track and end time, also when it is relearned. Pure; Apply installs it.
    LOCKDOWN_API bool PlanTrackBindings(const FLDCombatEntityRecord& Record, const FLDBuildProjectionInput& Input,
        int64 NowMs, const FLDDemoContentSnapshot& Content, TArray<FLDCombatBindingPlan>& Out,
        ELDCombatPrepareError& Code, FString& Error);

    // The remaining-cooldown cut shared by every refund (K01, K25, A02, D02):
    // a cooling track ends AmountMs earlier but never before NowMs; MAX_int64 makes it ready now. A ready track
    // (ReadyAtMs <= NowMs) is unchanged and a non-positive amount changes nothing.
    LOCKDOWN_API int64 ReduceReadyAt(int64 ReadyAtMs, int64 NowMs, int64 AmountMs);
    // The same cut that also stops at FloorAtMs, the slot's shortest reuse after its last release (FLDCombatTrack::
    // ReuseFloorAtMs): a track never ends before it, and a cut never makes a track end later than it did.
    LOCKDOWN_API int64 ReduceReadyAt(int64 ReadyAtMs, int64 NowMs, int64 AmountMs, int64 FloorAtMs);
    // A refresh ("ready now") that still respects FloorAtMs: the track ends at the later of now and the floor, never later
    // than it did.
    LOCKDOWN_API int64 RefreshReadyAt(int64 ReadyAtMs, int64 NowMs, int64 FloorAtMs);
    // The Q/W/E slot of a learned skill (LDProgression::CraftedSlot of its row; INDEX_NONE otherwise).
    LOCKDOWN_API int32 SlotOf(const FLDDemoContentDefinitions& Content, FName DefinitionId);
    // Its slot's shortest interval between two releases (SKILL.<Q|W|E>MinReuseSec; 0 outside a Q/W/E slot): no haste, cut,
    // refund or refresh brings the next release of that slot closer to the last one.
    LOCKDOWN_API int64 MinReuseMs(const FLDDemoContentDefinitions& Content, FName DefinitionId);
    // 白板五维线性共鸣: the blank's own direct damage (its ap_ratio share RatioBp) reads every stat by the points invested in
    // it, each point SKILL.BlankScale<Stat>PerPoint of ability power, plus the ability power the brains points do not explain
    // (kill growth, timed buffs). All points in brains give RatioBp x AP as before; no point gives RatioBp x AP too.
    // BrainsAPPerPointP2: the ability power one brains point gives (its stat row's APFlat).
    LOCKDOWN_API int64 BlankScaleTermP2(const LDMilestones::FStatPoints& Points, const FLDProjectedAttributes& Final,
        const FLDDemoSlotParameters& Slots, int64 BrainsAPPerPointP2, int64 RatioBp);
    // The ability power one point of brains gives in this catalog (0 when the stat has none).
    LOCKDOWN_API int64 BrainsAPPerPointP2(const FLDDemoContentDefinitions& Content);
    // What a pushed body takes when a wall (never a body) stops its push (Phase 2C 重推钉墙壁咚): with at least
    // PinMinRemainingCm of the push still to go (RemainingCm) it is pinned: impact damage (PinImpact), the material's sparks
    // and thud, and its push window held PinMs longer (a displacement extension: not a Stun, no diminishing returns or
    // control budget, no broken delivery read). A push carrying an upgrade (UpgradeStunMs: FLDCombatHit::KnockbackWallStunMs,
    // set only by 拿你当球踢, 王牌·E and the reworked 千斤重锤) stuns that long instead (a true Stun). A shorter push into a
    // wall changes nothing. The one seam for wall impacts.
    struct FLDWallImpactOutcome
    {
        bool bPinned=false;
        int64 PinMs=0;
        int64 StunMs=0;
    };
    LOCKDOWN_API FLDWallImpactOutcome WallImpactOutcome(const FLDDemoGrammarParameters& Grammar, double RemainingCm, int64 UpgradeStunMs);
    // The pin's impact damage before resistances: PinImpactP2 + PinImpactADRatioBp x the pusher's AD.
    LOCKDOWN_API int64 PinImpactP2(const FLDDemoGrammarParameters& Grammar, int64 PusherADP2);
    // Passive push resistance (Phase 2C): every passive source adds its share into ResistSumBp, and a push keeps
    // 1 / (1 + sum) of its distance, never below FloorBp (COMBAT.PassivePushKeepFloor). Only an active stance (扎马步) stops
    // a push whole, outside this formula.
    LOCKDOWN_API int64 PassivePushKeepBp(int64 ResistSumBp, int64 FloorBp);
    // 千斤重锤 (Phase 2E): the third punch's damage and push bonus (bp) from attack speed past the card's threshold. Every whole
    // percent the uncapped rate stands above ThresholdPerSec adds RatioBpSum (the copies' convert_ratio, 65% for a second copy),
    // CARDS.MalletHandsShare when 手比脑快 also converts (ShareBp), at most CapBp (max_ratio). No crit is granted any more.
    LOCKDOWN_API int64 MalletBonusBp(double UncappedPerSec, double ThresholdPerSec, int64 RatioBpSum, int64 CapBp, int64 ShareBp);
    // A heavy move's commitment window by its carrier (COMBAT.Commit*): a flight or a line CommitProjectileMs, a ground point,
    // cone or self area CommitGroundMs, a locked target CommitLockMs; 0 for a dash.
    LOCKDOWN_API int64 CommitWindowMs(const FLDDemoGrammarParameters& Grammar, ELDDemoTargetMode Mode);
    // A release's terms after the commitment rule: a heavy move (LDCastLook::HeavyMoveOf over its composed values at
    // COMBAT.CommitDisplaceCm, a 王牌·E release included) winds up at least its carrier's window; an ordinary push keeps its own
    // windup, and so does a quick skill whose only control a completed recipe added (配方豁免). True when the windup grew.
    LOCKDOWN_API bool ApplyCommitWindow(const FLDDemoContentParameters& Parameters, FLDCombatActiveTerms& Terms);
    // The wall class of a blocking hit (pure, server-side; the class goes into the pin and slam events): a creation first;
    // then an explicit tag on the hit part or its actors, LDSurface:Rail or LDSurface:Concrete (case-insensitive); then the
    // hit mesh's name: a metal word in it (split on '_' and on lower-to-upper case: fence, rail, railing, guardrail, gate,
    // iron, metal, steel, lamp, pole, hoop, container, ship, grille, grate, hydrant, car, sedan, van, truck, bus) makes a
    // rail; anything else, a nameless part (a blocking volume) included, is concrete. Sight blocking says nothing about the material: the map's buildings do not
    // block the LDVision channel (their sight comes from terrain height).
    LOCKDOWN_API ELDWallSurface WallSurfaceOf(bool bCreation, FStringView MeshName, TConstArrayView<FName> Tags);

    // Skill charges: a skill that keeps N live placed objects of its own (N4 bags: the bag count; N2 fans: one) holds N
    // charges, so it can place them back to back; Y12 adds one per copy to both. Every other skill holds one.
    // A crafted skill (bCrafted: every learned Q/W/E skill) always holds one charge, whatever its build cards or passives say.
    LOCKDOWN_API int32 SkillCharges(const FLDDemoAbilityValues& Values, int32 DoubleStallCopies, bool bCrafted=false);
    // The charges ready now on a track full at ReadyAtMs whose charges recover over ChargeMs each (0..Charges).
    LOCKDOWN_API int32 ChargesReady(int64 ReadyAtMs, int64 NowMs, int32 Charges, int64 ChargeMs);
    // The track end after a release that issues DurationMs: one charge spent from now, or from the end of the recovery
    // already running (ReadyAtMs > now). False on overflow.
    LOCKDOWN_API bool SpendCharge(int64 ReadyAtMs, int64 NowMs, int64 DurationMs, int64& OutReadyAtMs);

    // Whether a value set displaces its caster (a dash): such a release is a dash for the root matrix.
    LOCKDOWN_API bool DisplacesCaster(const FLDDemoAbilityValues& Values);
    // The planar heading of a dash card's dash at release. A direction delivery dashes along its aim; a ground delivery
    // carries no facing and heads for its ground point, a locked one for its target; otherwise (a self delivery, or a
    // point under the feet) the body's facing. Zero only when every input is degenerate.
    LOCKDOWN_API FVector CraftDashHeading(const FVector& AimDirection, ELDDemoTargetMode Mode, const FVector& Foot,
        const FVector& TargetPoint, const FVector& TargetFoot, const FVector& Facing);
    // The aim a self release keeps from the pointer heading it was pressed with: that planar unit heading when the release
    // moves its caster (a dash card on it heads there), zero otherwise or without a valid heading (the facing then stands).
    LOCKDOWN_API FVector SelfReleaseAim(const FLDDemoAbilityValues& Values, const FVector& PointerHeading);
    // Heading as a planar unit vector when it is one (within the request tolerance), else zero.
    LOCKDOWN_API FVector PlanarHeading(const FVector& Heading);
    // #198 build safe window: whether a release of this value set is an offensive action that keeps its caster from
    // learning and allocating (damage, a control, a slow, a keyword stack or a delivery that carries them). A pure self
    // buff, shield, cleanse or plain dash is not.
    LOCKDOWN_API bool IsOffensive(const FLDDemoAbilityValues& Values);
    // The absolute ms from which a contender whose last combat action was at LastUnsafeAtMs (0 = none) is safe to build
    // again: LastUnsafeAtMs + WindowMs, or 0 without an action.
    LOCKDOWN_API int64 BuildSafeAtMs(int64 LastUnsafeAtMs, int64 WindowMs);

    // Phase 2E action cards (the pure rules of LDCombatCards2E.cpp; docs/systems/COMBAT_AND_GROWTH.md).
    // 手感火热: whether a host hit sits in its delivery's sweet spot: a flight past FlightBp of its range (MeasureBp: flown /
    // range), a ground impact inside InnerBp of its radius, a self area from OuterBp of its radius out (MeasureBp: distance /
    // radius), a locked hit on its target's back (bBehind). Delivery is ELDDemoTargetMode.
    LOCKDOWN_API bool InSweetSpot(ELDDemoTargetMode Delivery, int64 MeasureBp, bool bBehind, int64 FlightBp, int64 InnerBp, int64 OuterBp);
    // 一群人一起挨: the damage and push growth of a release that struck Contenders enemy contenders: RatioBp per one past the
    // first, at most MaxBp.
    LOCKDOWN_API int64 CrowdSurgeBp(int32 Contenders, int64 RatioBp, int64 MaxBp);
    // 吨位碾压: whether the holder's health share stands above the struck body's.
    LOCKDOWN_API bool HealthShareLeads(int64 HolderHpP2, int64 HolderMaxP2, int64 TargetHpP2, int64 TargetMaxP2);
    // 脑子转得快: the momentum cut (bp) at cooldown haste HasteP2: RatioBp at none, rising linearly to MaxBp at HasteMaxP2
    // (STAT.CooldownHaste.Max) and beyond.
    LOCKDOWN_API int64 QuickWitBp(int64 RatioBp, int64 MaxBp, int64 HasteP2, int64 HasteMaxP2);
    // 脑子转得快 (Review1-A): a momentum cost after a quick-wit cut of CutBp (floored, never below 0).
    LOCKDOWN_API int64 QuickWitCostP2(int64 CostP2, int64 CutBp);
    // 再给我来一下: the share of the remaining cooldown a release returns: FreshBp on a contender without the holder's mark while
    // the slot's fresh window is open, else BaseBp.
    LOCKDOWN_API int64 RefreshShareBp(bool bFreshContender, bool bWindowOpen, int64 BaseBp, int64 FreshBp);
    // 连珠炮: the shots of a barrage: Count, MaxCount when its caster attacks at ThresholdPerSec or faster.
    LOCKDOWN_API int32 BarrageShots(int32 Count, int32 MaxCount, double AttacksPerSec, double ThresholdPerSec);
    // 连胜赌注: one event's growth in hundredths of a layer (UnitsC per event, x (1 + RateBonusBp)), and the layers a death
    // leaves: LossBp of them lost, never below KeepBp of PeakC (and never more than before).
    LOCKDOWN_API int64 GrowthStepC(int64 UnitsC, int64 RateBonusBp);
    LOCKDOWN_API int64 GrowthAfterDeathC(int64 LayersC, int64 PeakC, int64 LossBp, int64 KeepBp);
    // 碰瓷 / 打回去: what a stance answers in Hit from another body: a non-derived third primary punch of a contender (Punch),
    // a dash contact of a contender (Dash), any other direct hit it already answered (Skill), or nothing.
    enum class EStanceAnswer : uint8 { None, Punch, Dash, Skill };
    LOCKDOWN_API EStanceAnswer StanceAnswerOf(const FLDCombatHit& Hit);
    // The Phase 2E card looks a body wears (LDObservation::MendAura, ChaseRing cue flags): 回春's ring while its rest is
    // pending (MendRestP2 > 0 before MendUntilMs); 补一脚's chase ring while a juggle mark is held (bJuggleHeld: a holder on
    // the current push) and open: in flight before JuggleUntilMs while the push still moves the body, or landed
    // (bJuggleLanded) up to JuggleLateMs after it.
    struct FCardAuraFacts
    {
        int64 NowMs = 0;
        int64 MendRestP2 = 0, MendUntilMs = 0;
        bool bJuggleHeld = false, bJuggleMoving = false, bJuggleLanded = false;
        int64 JuggleUntilMs = 0, JuggleLateMs = 0;
    };
    LOCKDOWN_API uint8 CardAuraFlags(const FCardAuraFacts& Facts);
}
