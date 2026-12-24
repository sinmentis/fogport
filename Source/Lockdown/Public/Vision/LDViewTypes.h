#pragma once
#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDMatchTimeline.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDDemoContentDefinitions.h"
#include "World/LDFieldPacing.h"
#include "LDViewTypes.generated.h"

// Observation wire records are owner-directed authorized projections. They carry no actor,
// controller, canonical body identity, life key or private build/economy/cooldown field.
namespace LDObservation
{
    // 19: N4 bags and the wall between two bags are public obstacles (Bag, BagWall looks).
    // 18: a frame carries the public ground states in sight (16 bytes each on the wire).
    // 17: a contender carries a quantized momentum bar and its overdrive charge; an Attack cue carries its combo step.
    // 16 adds the observer-local identity of a visible hit and owner hit receipts; the Hit reaction cue is retired.
    // 13 distinguishes visible return flights without carrying their caster or build.
    // 12 adds the authorized hit's critical and shield outcome.
    // 11 adds the age of an authorized hit, independent of the current action cue.
    // 10 adds the recent hit presentation and public area warning countdown.
    // 9 adds the authoritative release delay to public action cues.
    // 8 (#198): Q/W/E carry single-level ability ids without ranks; the cowering and contact-guard statuses are gone.
    // 20 widens the conceal count for the authored roster plus the full flight bound.
    // 21 packs public status expiry times without losing precision.
    // 22 uses the finer square-cell ground coverage raster.
    // 23 moves camp-clear recovery orbs and #345 tactical entities/hit flags into sight-authorized FLDWorldView.
    // 25 removes the overdrive charge, the overdrive cast, the Overdriven hit flag and the phantom decoy look (23 is a hole).
    // 26 removes the Dodged hit flag (32 is a hole).
    // 27 adds the observer's incoming locks (C-12).
    // 28 adds a unit's cue flags (C-09 commit tell, the C-10 prototype guard) and the observer's own prototype flags.
    // 29 adds the public auto-empower ready mark (EmpowerReady) to the momentum group.
    // 30 adds a Cast cue's public composition (ActionCast) and the elements of each visible Q/W/E.
    // 32 adds the creation cues (a record's Cue, a CreationBurst look), a unit's EventCue and the Threaded hit flag.
    // 33 optionally carries damage for a visible hit on an unlimited-health VFX test target.
    // 34 carries a successful cleanse independently of other body events.
    // 35 carries field pickup kinds and the observer's active runes.
    // 36 adds the ControlImmune/PushSteady cue flags (also own) and the Resisted body event (ST-01), and the Immune body
    // event (ST-02).
    // 37 adds the Relocated body event (CB-06).
    // 38 makes the taunt and empowered statuses public (PO 2026-12-09).
    // 39 adds a camp unit's LookVariant (head dye and build) after bPeddler.
    // 40 adds the directional skill flight look.
    // 41 distinguishes a flight already under way and one that outlives the authored pulse.
    // 42 adds a directional skill flight's speed look (FlightTierShift).
    // 43 adds the 战术专精 cast mark (LDCastLook::Tactical) to a cast's Threat byte.
    // 44 adds the heavy-move marks (LDCastLook::Commit, CommitControl) to a cast's Threat byte and the wall pin body effects
    // (ELDObservedBodyHitFx::WallPin*).
    // 45 adds the 二阶形态 cast mark (LDCastLook::Evolved) to a cast's Threat byte.
    // 46 adds the 回春 MendAura and 补一脚 ChaseRing cue flags (Phase 2E, also own).
    // 47 adds a camp unit's bRestDummy (Phase 2B 弹簧假人) after bPeddler.
    // 48 adds the Reconnecting cue flag (P4-B 脱战保护: a disconnected contender parked untargetable after its settlement window).
    // 49 adds an area's recipe mark (FLDObservedProjectileView::bRecipe, S3: a completed recipe laid it).
    // 50 adds a creation's kind, health and life shares (FLDObservedProjectileView::Creation/HealthQ/TimeQ), a returning
    // flight's bit (ReturningSkillFlight) and the forced push cue flag (Shoved).
    // 51 widens the cue flags and the observer's own flags to 16 bits (the byte was full) and adds the ReflectWindow cue flag
    // (reflect_stance, also own); a unit's high cue byte travels only when set (the event byte's HasHighCues bit).
    // 52: FlightVisual bit 32 is BasicFlight, the only flag a chalk flight carries (one bit on the wire).
    // 53: the DuelOpen cue flag (淫人王: a body in the recovery of a whiffed E or parry, also own).
    constexpr uint32 Schema = 53;
    constexpr double SkillFlightHeightAboveFeetCm = 126.895144;
    constexpr double SkillFlightCoreSpeedCmPerSecond = 9000.;
    constexpr double SkillFlightCoreLifetimeSeconds = .35;
    constexpr double SkillFlightEntryAgeSeconds = .05;
    // ReturningSkillFlight (bit 4): the flight is on its way back (projectile_return) and wears the return look.
    // BasicFlight (bit 5, 2026-12-20 playtest): a basic attack's chalk flight (card basic_projectile) shows as a basketball
    // with its trail instead of the chalk throw. Only on the Chalk look, never with the skill flight's flags.
    enum EFlightVisual : uint8 { ExtendedSkillFlight = 1, OngoingSkillFlight = 2, ReturningSkillFlight = 16, BasicFlight = 32 };
    // FlightVisual bits 2-3: the flight's look by its speed over its slot's blank (LDSkillCraft::EFlightTier: 0 standard,
    // 1 heavy, 2 fast, 3 supersonic).
    constexpr uint8 FlightTierShift = 2;
    constexpr uint8 FlightTierMask = 3 << FlightTierShift;
    constexpr uint8 FlightVisualMask = ExtendedSkillFlight | OngoingSkillFlight | FlightTierMask | ReturningSkillFlight | BasicFlight;
    // FLDObservedProjectileView::Creation: what a bag or a line look stands for (a wall, a board, a stake; a tape, a link
    // line). Presentation only: a board and a stake never block a body (the authority's blockers ignore pawns for them).
    enum ECreationKind : uint8 { CreationPlain = 0, CreationBoard = 1, CreationStake = 2, CreationTape = 3, CreationLinkLine = 4 };
    constexpr uint8 MaxCreationKind = CreationLinkLine;
    // A creation's health and life left as shares of 255 (0 = none shown).
    constexpr uint8 CreationShareFull = 255;
    constexpr uint8 FlightTierOf(uint8 FlightVisual) { return uint8((FlightVisual & FlightTierMask) >> FlightTierShift); }
    constexpr uint8 RuneSightFlag = 1U << uint8(ELDFieldPickupKind::Stealth);
    constexpr uint8 RuneStealthBrokenFlag = 1U;
    constexpr uint8 RuneFlagsMask = (1U << (uint8(ELDFieldPickupKind::Damage) + 1)) - 1;
    // A ground state's wire size (LDViewTypes.cpp SerializeObservedGround): SC-07 registers MaxGroundStates of them per frame.
    constexpr int32 GroundStateWireBytes = 16;
    // The public momentum bar of a visible contender: 0..MomentumBarFull (never the exact value).
    constexpr uint8 MomentumBarFull = 255;
    // The public shield bar: a shield of at least the maximum HP is full.
    constexpr uint8 ShieldBarFull = 255;
    constexpr uint16 RecentHitWindowMs = 300;
    // A visible reaction's name floats over its target while its cue is this young (spec §12).
    constexpr uint16 RecentReactionWindowMs = 1000;
    // Swapped: the hit traded the struck body's place with its caster's (a swap module). Threaded: the hit came from the body
    // crossing a tape or a link line. 8 is the owner receipt's LDCombatCues::DealtLethal.
    enum EHitFlags : uint8 { Critical = 1, ShieldAbsorbed = 2, ShieldBroken = 4, Threaded = 16, BasicWound = 32, Parried = 64, Swapped = 128 };
    constexpr uint8 HitFlagsMask = Critical | ShieldAbsorbed | ShieldBroken | Threaded | BasicWound | Parried | Swapped;
    // FLDObservedProjectileView::Cue, what just happened to an own creation (a bag, a trap, a tape, a zone): moved by a pull, a
    // swap, a tether or a relocation (CueFromCm where it was); turned back by a reflect stance; stuck to a body; struck by
    // a chain bounce (CueFromCm the bounce's previous point). Each shows for RecentHitWindowMs.
    enum ECreationCue : uint8 { CueMoved = 1, CueRebound = 2, CueAttached = 3, CueZapped = 4 };
    constexpr uint8 MaxCreationCue = CueZapped;
    // FLDObservedUnitView::EventCue, a body event without a hit: turned back by a reflect stance; claimed by an attaching
    // release; a hard control or push resisted (cut short or refused by diminishing returns, the control budget or a steady
    // stance; ST-01); a hostile hit nullified by respawn protection (ST-02: nothing harmed, so no hit cue). Each shows for
    // RecentHitWindowMs. Relocated: the server moved a stuck body back onto walkable ground (CB-06).
    enum EBodyEvent : uint8 { EventRebound = 1, EventAttached = 2, EventResisted = 4, EventImmune = 5, EventRelocated = 6 };
    constexpr uint8 MaxBodyEvent = EventRelocated;
    // Presented by SetBodyEvent with its own timestamp, so a rebound or attachment cannot hide a cleanse. Never an EventCue.
    constexpr uint8 EventCleansed = 3;
    // Square display cells sampled over the native ground bounds with padding as needed. Low bit first.
    constexpr int32 CoverageWidth = 512;
    constexpr int32 CoverageHeight = 320;
    constexpr int32 CoverageCells = CoverageWidth * CoverageHeight;
    constexpr int32 CoverageBytes = CoverageCells / 8;
    static_assert(CoverageWidth % 8 == 0 && CoverageBytes <= MAX_uint16);
    LOCKDOWN_API FBox2D SquareCoverageBounds(const FBox2D& Ground);
    LOCKDOWN_API FBox2D MapCoverageBounds(const UWorld* World);
    LOCKDOWN_API int32 CoverageIndex(const FBox2D& Bounds, const FVector2D& Point);
    // Bounded uint8 wire counts permit authored camp instances. Admission counts the actual scene roster,
    // every other contender and the Boss; no hidden unit is dropped to fit this capacity.
    // BeginMatch also checks every other resting contender, one owned dummy per contender and all authored shared targets.
    // Lockdown.Rules.CampDecision fails when the approved camps outgrow this bound.
    constexpr int32 MaxUnits = 224;
    static_assert(MaxUnits <= MAX_uint8, "Unit and empty camp counts are encoded as uint8.");
    // Every public status a unit can show at once: each definition appears at most once, and each kind adds its marker
    // to the combat cues (Lockdown.Rules.DemoVision.FullStatusBound).
    constexpr int32 MaxStatuses = 21;
    constexpr int32 MaxTerminations = 16;
    // Visible flights and skill areas per frame; the nearest are kept when more are in sight.
    constexpr int32 MaxProjectiles = 128;
    // Spec §8.3/§14: every live ground state of the map at once (GROUND.MaxTotal fits it); each is one compact public record.
    constexpr int32 MaxGroundStates = 40;
    // Room for the map pickups and both drops from every camp in the Demo.
    constexpr int32 MaxRecoveryOrbs = 96;
    // C-12: unit skills in their windup locking the observer, one per other contender; each windup is under a minute.
    constexpr int32 MaxIncomingLocks = 7;
    constexpr uint32 MaxIncomingLockMs = 60000;
    static_assert(MaxUnits + MaxProjectiles <= MAX_uint16, "Conceal count must represent all authorized handles.");
    // One identity tint per seat of the eight-contender roster (APP_SPEC 1).
    constexpr uint8 MaxPresentations = 8;
    constexpr int32 MaxMapIdBytes = 63;
    // Bit 32 (the retired equipment slots, #144) is never reused.
    enum EField : uint32 { Identity = 1, Level = 2, Health = 4, Momentum = 8, Statuses = 16, Actives = 64, DummyHitDamage = 128 };
    // FLDObservedUnitView::CueFlags. CommitWindup: the current cue is a windup with an approved committing start (C-09), shown
    // until its release. ProtoAgencyGuard: a contender in its C-10 prototype guard (only with -LDProtoAgency on the server).
    // ControlImmune: the body is inside its hard-control budget immunity; PushSteady: it is steady against pushes after a
    // displacement chain (ST-01). Any body kind; also the observer's own OwnProtoFlags.
    // Phase 2E card looks worn on the body (LDCombatSourceRules::CardAuraFlags): MendAura while 回春's rest is pending (a
    // contender only), ChaseRing while 补一脚's chase mark is open (any body kind). Both also own.
    // P4-B Reconnecting: a disconnected contender parked after its settlement window (untargetable, undamageable, out of
    // every crowd and objective); the public overhead 重连中. A contender only, never own (the owner is the one offline).
    // Shoved: another body's forced push (a guard burst, a shove, a fling, a tether drag; no control and no knockback row) moves
    // this body now, so it is shown pushed, never dashing. Presentation only.
    // ReflectWindow (schema 51): the body's reflect_stance window is open (FLDBodyCombatState::ReflectUntilMs), so enemy flights
    // reaching it turn back. Any body kind (it changes how others play against it); also own.
    // DuelOpen (schema 53): the body stands in the recovery of an E or a parry that caught nothing and can start nothing
    // (ALDCombatDirector::DuelOpenUntil): everyone sees that it can be punished now. Only in a brawl; also own.
    enum ECueFlags : uint16 { CommitWindup = 1, ProtoAgencyGuard = 2, ControlImmune = 4, PushSteady = 8, MendAura = 16, ChaseRing = 32,
        Reconnecting = 64, Shoved = 128, ReflectWindow = 256, DuelOpen = 512 };
    constexpr uint16 CardAuraMask = MendAura | ChaseRing;
    constexpr uint16 CueFlagsMask = CommitWindup | ProtoAgencyGuard | ControlImmune | PushSteady | CardAuraMask | Reconnecting | Shoved
        | ReflectWindow | DuelOpen;
    // The bits FLDWorldView::OwnProtoFlags may carry about the observer's own body.
    constexpr uint16 OwnFlagsMask = ProtoAgencyGuard | ControlImmune | PushSteady | CardAuraMask | Shoved | ReflectWindow
        | DuelOpen;
    // P1-D 免控霸体: a body whose new hard controls do not take hold now (the C-10 prototype's 急眼了 guard or the ST-01 budget
    // immunity), from its cue flags or the observer's own flags. Presentation reads it; no new wire bit.
    constexpr bool HoldsControlImmunity(uint16 CueFlags) { return (CueFlags & (ProtoAgencyGuard | ControlImmune)) != 0; }
    // The public elements of one skill or cast in a byte: its main element (ELDDemoElement 1..5, 0 = none) in bits 0..2 and
    // every other element it carries at bit 2 + element. Never the cards that bring them (LDCastLook::ElementsOf).
    inline uint8 MainElementOf(uint8 Packed) { return Packed & 7; }
    inline bool IsElementsByte(uint8 Packed)
    {
        const uint8 Main = Packed & 7;
        return Main <= 5 && (Main != 0 || Packed == 0) && (Packed & (1 << (2 + Main))) == 0;
    }
    constexpr uint32 ContenderFields = Identity | Level | Health | Momentum | Statuses | Actives;
    constexpr uint32 CampFields = Identity | Health | Statuses;
}

UENUM() enum class ELDObservedUnitKind : uint8 { Contender = 1, CampMember = 2 };
// Combat owns visible action cues; adding one is a schema change.
// 3 (the retired Hit reaction cue) is a hole: a landed hit is only the RecentHit fields and never poses the body.
UENUM() enum class ELDObservedActionCue : uint8 { None = 0, Attack = 1, Cast = 2 };
UENUM() enum class ELDObservedHitLook : uint8 { None = 0, Magic = 1, Fire = 2, Water = 3, Electric = 4 };
// WallPin*: a pushed body pinned on a wall (Phase 2C), by the wall's material (ELDWallSurface order).
UENUM() enum class ELDObservedBodyHitFx : uint8 { FrostTick, SkillProjectileImpact, PlayerWallImpact, WallPinConcrete, WallPinRail, WallPinCreation,
    // Phase 2E action cards (LDCardFx::LookOf): existing systems re-tinted, re-sized and re-pitched on the body that shows them.
    CardParry, CardHeadOn, CardMend, CardMendBreak, CardGuardBurst, CardPunchHeal, CardCrowdQuake, CardJuggle, CardSweetSpot,
    CardRapidFire, CardHpLead, CardRefreshMark, CardQuickWit,
    // 补一脚's chase ring spent by the follow-up it waited for.
    CardJuggleBreak };
// Mechanic presentation events (LDMechanicFeel, ALDPlayerController::ClientMechanicFx): where a push, a flight or a creation
// did something worth seeing. Presentation only; never a rule, never sent for what the observer cannot see.
// WallSlam / WallBump: a pushed body met a wall at the contact (Other = the push's way, Elements = ELDWallSurface, Strength =
// what the push had left / 4 cm). BodyCrash: two bodies met (Strength the same). FlightBounce: a flight turned off terrain
// (Other = its way out). FlightReflect: a board or stance sent a flight back. FlightReturn: a returning flight turned home.
// ChainHop: a chain hop between two bodies (At -> Other, Elements its payload's). BodyTurned: a board or stance turned a body.
// ThornReturn: thorns (反伤) dealt a direct hit's share back to its attacker, on the attacker's body (At = its chest, Other = the
// thorn holder's, Strength = LDObservation::ThornStrengthOf the returned damage).
UENUM() enum class ELDMechanicFx : uint8 { WallSlam, WallBump, BodyCrash, FlightBounce, FlightReflect, FlightReturn, ChainHop, BodyTurned,
    ThornReturn };
namespace LDObservation
{
    // ELDMechanicFx::ThornReturn's Strength: the returned damage in per mille of the attacker's maximum HP, 1..255 (a quarter
    // of its health or more is 255). Presentation only.
    inline uint8 ThornStrengthOf(int64 DamageP2, int64 MaxHpP2)
    {
        if (DamageP2 <= 0 || MaxHpP2 <= 0) { return 1; }
        const int64 PerMille = DamageP2 >= MAX_int64 / 1000 ? 255 : DamageP2 * 1000 / MaxHpP2;
        return uint8(FMath::Clamp<int64>(PerMille, 1, 255));
    }
}
// Declared before the wire projectile record that carries it; Combat maps each projectile source to one look.
UENUM() enum class ELDObservedProjectileLook : uint8
{
    Chalk = 1, Sock = 2, BookShadow = 3, FlyerArming = 4, FlyerArmed = 5, SpeechCone = 6,
    AreaPlain = 7, AreaMagic = 8, AreaFire = 9, AreaWater = 10, AreaElectric = 11,
    // 17 is retired.
    ChalkReturn = 12, SockReturn = 13, Road = 14, ConeWarning = 15, LineWarning = 16,
    // N4: a school bag (RadiusCm = its body) and the wall between two bags (LengthCm, RadiusCm = half width).
    Bag = 18, BagWall = 19,
    // #345: piercing fist-wind wave, collectible slipper drop, elastic cordon tape and shield shard burst (23 is retired).
    FistWind = 20, SlipperDrop = 21, CordonTape = 22, ShardBurst = 24,
    // A release area of a chilling or rotting hit.
    AreaChill = 25, AreaRot = 26,
    // A bag or a trap going off, for a moment at its point (RadiusCm = its blast, Elements = its release's).
    CreationBurst = 27, SkillProjectile = 28
};
// Spec §8.3 ground-state footprints: a circle, D10's band (ExtentCm = half length) or N1's sector (ExtentCm = angle).
UENUM() enum class ELDObservedGroundShape : uint8 { Circle = 0, Band = 1, Sector = 2 };
UENUM() enum class ELDObservationSource : uint8 { NoLivingBody = 0, ActiveBody = 1 };
UENUM() enum class ELDObservedTerminationKind : uint8 { ObservedDeath = 1 };

USTRUCT()
struct FLDObservedResource
{
    GENERATED_BODY()
    UPROPERTY() int64 CurrentP2 = 0;
    UPROPERTY() int64 MaxP2 = 0;
};

USTRUCT()
struct FLDObservedStatus
{
    GENERATED_BODY()
    UPROPERTY() uint8 StatusId = 0; // ELDDemoStatusId
    UPROPERTY() uint8 Stacks = 1;
    UPROPERTY() int64 ExpiresAtServerMs = 0; // 0 = untimed
};

// The three Q/W/E actives of a visible contender: each one's delivery (its ability) and the elements its build cards bring.
// No card, rank, branch, cooldown, momentum cost or other field.
USTRUCT()
struct FLDObservedActivesView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Abilities[3] = {0, 0, 0}; // ELDDemoAbilityId in Q, W, E order; 0 = empty slot
    UPROPERTY() uint8 Elements[3] = {0, 0, 0};  // LDObservation::MainElementOf packing; 0 for an empty slot
};

// The public composition of one visible cast, composed like the skill (LDCastLook::Compose): what its delivery, elements
// and payload look like and the reach its windup warns of. Never its build cards, numbers beyond its geometry, or target.
USTRUCT()
struct FLDObservedCastView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Delivery = 0;   // 1 + ELDDemoTargetMode of the release; 0 = no cast look (the innate dash, a camp)
    UPROPERTY() uint8 Elements = 0;   // LDObservation::MainElementOf packing
    UPROPERTY() uint16 Ops = 0;       // LDCastLook::EOp bits of its payload; to other observers only from its release on
    UPROPERTY() uint8 Threat = 0;     // LDCastLook::EThreat marks: visible charge and hit warnings, public from the windup on
    UPROPERTY() uint8 Tier = 0;       // LDCastLook::ETier
    UPROPERTY() uint16 ReachCm = 0;   // an aimed release's range, a self release's area radius
    UPROPERTY() uint16 WidthCm = 0;   // a flight's radius, a line's half width, a landing's radius
    bool operator==(const FLDObservedCastView& Other) const
    {
        return Delivery == Other.Delivery && Elements == Other.Elements && Ops == Other.Ops && Threat == Other.Threat && Tier == Other.Tier
            && ReachCm == Other.ReachCm && WidthCm == Other.WidthCm;
    }
    bool operator!=(const FLDObservedCastView& Other) const { return !(*this == Other); }
};

USTRUCT()
struct FLDObservedUnitView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Handle; // fresh for each visibility interval of one observer
    UPROPERTY() uint32 ObservationEpoch = 0;
    UPROPERTY() uint32 StateRevision = 0;
    UPROPERTY() uint32 AuthorizedFieldMask = 0;
    UPROPERTY() ELDObservedUnitKind Kind = ELDObservedUnitKind::Contender;
    UPROPERTY() uint8 Presentation = 0;
    UPROPERTY() FVector_NetQuantize10 FeetCm = FVector::ZeroVector;
    UPROPERTY() uint16 Facing = 0;
    UPROPERTY() ELDObservedActionCue ActionCue = ELDObservedActionCue::None;
    UPROPERTY() uint16 ActionCueAgeMs = 0; // time since the current cue began on the authority clock; 0 without a cue
    UPROPERTY() uint16 ActionCueImpactDelayMs = 0; // action start to authoritative release; 0 for an immediate action or no impact
    UPROPERTY() ELDObservedHitLook HitLook = ELDObservedHitLook::None; // current visible hit cue, never its source or target
    UPROPERTY() uint16 RecentHitAgePlusOneMs = 0; // 0 = no recent hit; otherwise 1 + age on the authority clock
    UPROPERTY() FGuid RecentHitId; // observer-local identity of the visible hit
    UPROPERTY() uint8 HitFlags = 0; // LDObservation::EHitFlags for the recent hit
    // The source of a Cast cue, so a visible cast can show its display name at that moment (user-approved amendment of
    // CB-P10): an ELDDemoAbilityId for Q/W, 0 otherwise. No rank, cooldown or learned list is ever carried.
    UPROPERTY() uint8 ActionAbility = 0;
    // The Cast cue's public composition (sent with ActionAbility); empty otherwise.
    UPROPERTY() FLDObservedCastView ActionCast;
    UPROPERTY() FGuid ContenderId;  // Contender identity -> public roster name
    UPROPERTY() uint8 CreatureId = 0; // CampMember identity -> ELDDemoMonsterId
    // CampMember only (spec §11.2/§11.3): its camp spawn's affix (ELDCampAffix) and whether it is the second-hand dealer.
    UPROPERTY() uint8 CampAffix = 0;
    UPROPERTY() bool bPeddler = false;
    // CampMember only (Phase 2B): a rest life's own graffiti sandbag (弹簧假人), which never acts.
    UPROPERTY() bool bRestDummy = false;
    // CampMember only: a cosmetic variant (1..255) fixed for the member's life, picking its head dye and build so a
    // crowd of one creature reads apart from above. 0 = the base look (contenders, or a member without a variant).
    UPROPERTY() uint8 LookVariant = 0;
    // CampMember only: the native ids of its spawn's camp cards (at most LDCampGrowth::MaxCards) and the element its element
    // card holds (ELDDemoElement, 0 none). Public like the affix: anyone who sees the member sees what it carries.
    UPROPERTY() TArray<uint16> CampCards;
    UPROPERTY() uint8 CampCardElement = 0;
    UPROPERTY() uint8 Level = 0;
    // Contenders, sent with the level: one bit per stat (design order) whose milestone top tier the contender holds. The
    // lower tiers stay private.
    UPROPERTY() uint8 MilestoneTopMask = 0;
    // Contenders, sent with the level: 越杀越大's size growth in percent (0 normal).
    UPROPERTY() uint8 GrowPct = 0;
    UPROPERTY() FLDObservedResource Health;
    UPROPERTY() int64 DummyHitDamageP2 = 0;
    // The live shield as a share of the maximum HP, quantized to 0..LDObservation::ShieldBarFull (never the exact amount);
    // sent with the health field, so the head bar can show how thick it is.
    UPROPERTY() uint8 ShieldBar = 0;
    // Contenders: the momentum bar quantized to 0..LDObservation::MomentumBarFull.
    UPROPERTY() uint8 MomentumBar = 0;
    // Auto-empower: the kind (ELDEmpowerProcessor) of the empowered action this contender's next host action would be, while
    // its bar holds the threshold and the host can act now; 0 otherwise. Sent with the momentum field.
    UPROPERTY() uint8 EmpowerReady = 0;
    // The combo step (1..3) of an Attack cue; 0 for every other cue.
    UPROPERTY() uint8 ActionComboStep = 0;
    // The reaction this unit suffered (ELDCombatReaction 1..15) and 1 + its age; 0 = none within the window.
    UPROPERTY() uint8 RecentReaction = 0;
    UPROPERTY() uint16 RecentReactionAgePlusOneMs = 0;
    // The element that set that reaction off (ELDCombatElement 1..6); 0 with no reaction.
    UPROPERTY() uint8 RecentReactionElement = 0;
    // LDObservation::ECueFlags.
    UPROPERTY() uint16 CueFlags = 0;
    // LDObservation::EBodyEvent and 1 + its age; 0 = none within the window.
    UPROPERTY() uint8 EventCue = 0;
    UPROPERTY() uint16 EventCueAgePlusOneMs = 0;
    UPROPERTY() uint16 RecentCleanseAgePlusOneMs = 0;
    UPROPERTY() TArray<FLDObservedStatus> Statuses;
    UPROPERTY() FLDObservedActivesView Actives;
};

// One participant's presentation of a committed hit. Handle identifies the currently visible other body, never a canonical ID.
USTRUCT()
struct FLDObservedHitReceipt
{
    GENERATED_BODY()
    UPROPERTY() uint32 MatchGeneration = 0;
    UPROPERTY() uint32 ObserverLife = 0;
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() FGuid Handle;
    UPROPERTY() uint32 ObservationEpoch = 0;
    UPROPERTY() FGuid HitId;
    UPROPERTY() int64 OccurredAtMs = 0;
    UPROPERTY() ELDObservedHitLook HitLook = ELDObservedHitLook::None;
    UPROPERTY() uint8 HitFlags = 0;
    UPROPERTY() bool bIncoming = false;
};

USTRUCT()
struct FLDObservedUnitTermination
{
    GENERATED_BODY()
    UPROPERTY() FGuid Handle;
    UPROPERTY() uint32 ObservationEpoch = 0;
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint32 TerminationSequence = 0;
    UPROPERTY() int64 OccurredAtServerMs = 0; // display/archive only
    UPROPERTY() ELDObservedTerminationKind Kind = ELDObservedTerminationKind::ObservedDeath;
    // The killing blow's reaction (ELDCombatReaction, 0 = none) with its incoming element and its age at the death: the dead
    // body leaves no further frame, so the falling copy shows it from here.
    UPROPERTY() uint8 RecentReaction = 0;
    UPROPERTY() uint8 RecentReactionElement = 0;
    UPROPERTY() uint16 RecentReactionAgeMs = 0;
};

// One visible flight or placed skill effect. Only public geometry/look, never its caster, rank, cooldown or target.
USTRUCT()
struct FLDObservedProjectileView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Handle; // fresh for each visibility interval of one observer
    UPROPERTY() FVector_NetQuantize10 PositionCm = FVector::ZeroVector; // ground point under the flight
    UPROPERTY() uint16 Heading = 0;
    UPROPERTY() ELDObservedProjectileLook Look = ELDObservedProjectileLook::Chalk;
    UPROPERTY() float RadiusCm = 0; // Maximum horizontal reach; CurrentBits and per-unit authorization contain actual visibility.
    UPROPERTY() float InnerRadiusCm = 0;
    UPROPERTY() float AngleDegrees = 0;
    UPROPERTY() float LengthCm = 0;
    UPROPERTY() bool bOwn = false;
    UPROPERTY() uint32 WarningRemainingMs = 0; // time to the authoritative landing/first pulse; 0 when no warning is pending
    // A crafted flight's elements (LDObservation::MainElementOf packing); 0 for every other look.
    UPROPERTY() uint8 Elements = 0;
    UPROPERTY() uint8 FlightVisual = 0; // Only presentation flags for an authorized directional flight.
    // S3 (schema 49): a skill area a completed recipe laid (LDObservation::IsRecipeAreaLook); its rim runs gold for everyone.
    UPROPERTY() bool bRecipe = false;
    // LDObservation::ECreationCue and 1 + its age; 0 = none within the window. CueFromCm: where a move or a bounce came from.
    UPROPERTY() uint8 Cue = 0;
    UPROPERTY() uint16 CueAgePlusOneMs = 0;
    UPROPERTY() FVector_NetQuantize10 CueFromCm = FVector::ZeroVector;
    // Bag, BagWall and CordonTape only (schema 50): LDObservation::ECreationKind, and the health and life left as shares of
    // CreationShareFull (0 when it has none to show).
    UPROPERTY() uint8 Creation = 0;
    UPROPERTY() uint8 HealthQ = 0;
    UPROPERTY() uint8 TimeQ = 0;
};

// Spec §8.3/§14: one public ground state in sight: its kind (ELDGroundStateKind 1..6), footprint, owner's seat and remaining
// life (its outline fades by Remaining/Life). Id is the low byte of its authority identity, stable while it lives. On the
// wire it is 16 bytes: position to 1 cm (Z to 2 cm), radius to 4 cm, extent to 8 cm or 2 degrees, heading in 256 steps and
// times in 50 ms steps.
USTRUCT()
struct FLDObservedGroundState
{
    GENERATED_BODY()
    UPROPERTY() uint8 Id = 0;
    UPROPERTY() uint8 Kind = 0;
    UPROPERTY() ELDObservedGroundShape Shape = ELDObservedGroundShape::Circle;
    UPROPERTY() uint8 OwnerSeat = 255; // the owner's roster seat 0..7; 255 = none
    UPROPERTY() FVector CentreCm = FVector::ZeroVector;
    UPROPERTY() float RadiusCm = 0;
    UPROPERTY() float ExtentCm = 0;
    UPROPERTY() uint8 Heading = 0;
    UPROPERTY() uint32 RemainingMs = 0;
    UPROPERTY() uint32 TotalMs = 0; // its whole duration (the decal fades over it)
};

// An authorized recovery or rune pickup in the observer's current sight.
USTRUCT()
struct FLDObservedRecoveryOrb
{
    GENERATED_BODY()
    UPROPERTY() uint64 Serial = 0;
    UPROPERTY() FVector_NetQuantize10 PositionCm = FVector::ZeroVector;
    UPROPERTY() ELDFieldPickupKind Kind = ELDFieldPickupKind::Recovery;
};

// C-12: a unit skill in its windup that locks the observer, cast by a unit of this same frame (its handle), with the time
// left to its release and the skill's native id. Only the locked observer's own frame lists it.
USTRUCT()
struct FLDObservedIncomingLock
{
    GENERATED_BODY()
    UPROPERTY() FGuid SourceHandle;
    UPROPERTY() uint32 RemainingMs = 0;
    UPROPERTY() uint8 Ability = 0;
};

USTRUCT()
struct FLDObservedFootprint
{
    GENERATED_BODY()
    UPROPERTY() ELDObservationSource SourceStatus = ELDObservationSource::NoLivingBody;
    UPROPERTY() FVector_NetQuantize10 SourceFeetCm = FVector::ZeroVector;
    UPROPERTY() float RadiusCm = 0;
    UPROPERTY() TArray<uint8> CurrentBits; // ActiveBody: exactly CoverageBytes; NoLivingBody: empty
};

USTRUCT()
struct LOCKDOWN_API FLDWorldView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Schema = 0;
    UPROPERTY() uint32 MatchGeneration = 0;
    UPROPERTY() uint32 ObserverLife = 0;
    UPROPERTY() uint32 Generation = 0; // observation generation; changes with match or observer life/phase
    UPROPERTY() uint32 Revision = 0;   // shared with conceal and termination notices
    UPROPERTY() FName WorldMapId;
    UPROPERTY() uint32 WorldLayoutRevision = 0;
    UPROPERTY() uint32 WorldGeometryRevision = 0;
    UPROPERTY() double SampledAtServerSec = 0;
    UPROPERTY() FLDObservedFootprint Footprint;
    UPROPERTY() TArray<FLDObservedUnitView> Units;
    UPROPERTY() TArray<FLDObservedUnitTermination> RecentTerminations;
    UPROPERTY() TArray<FLDObservedProjectileView> Projectiles;
    UPROPERTY() TArray<FLDObservedGroundState> GroundStates;
    UPROPERTY() TArray<FLDObservedRecoveryOrb> RecoveryOrbs;
    UPROPERTY() TArray<FName> WitnessedEmptyCamps;
    UPROPERTY() TArray<FLDObservedIncomingLock> IncomingLocks;
    // The observer's own LDObservation::OwnFlagsMask bits: the C-10 prototype guard, control immunity, push steadiness.
    UPROPERTY() uint16 OwnProtoFlags = 0;
    UPROPERTY() uint8 OwnRuneFlags = 0;
    // Not on the wire: the bytes this view took when a connection delivered it; 0 for a view built or delivered locally.
    int32 ReceivedWireBytes = 0;
    // Not on the wire: the server authority clock (the one ActionCueAgeMs is aged on) when this view was sampled.
    int64 SampledAtAuthorityMs = 0;
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bSuccess);
};
template<> struct TStructOpsTypeTraits<FLDWorldView> : TStructOpsTypeTraitsBase2<FLDWorldView>
{ enum { WithNetSerializer = true }; };

USTRUCT()
struct LOCKDOWN_API FLDObservedConceal
{
    GENERATED_BODY()
    UPROPERTY() uint32 MatchGeneration = 0;
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint32 Revision = 0;
    UPROPERTY() TArray<FGuid> Removed; // empty in the first notice of a new generation
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bSuccess);
};
template<> struct TStructOpsTypeTraits<FLDObservedConceal> : TStructOpsTypeTraitsBase2<FLDObservedConceal>
{ enum { WithNetSerializer = true }; };

USTRUCT()
struct LOCKDOWN_API FLDObservedTerminationNotice
{
    GENERATED_BODY()
    UPROPERTY() uint32 MatchGeneration = 0;
    UPROPERTY() uint32 Revision = 0;
    UPROPERTY() FLDObservedUnitTermination Termination;
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bSuccess);
};
template<> struct TStructOpsTypeTraits<FLDObservedTerminationNotice> : TStructOpsTypeTraitsBase2<FLDObservedTerminationNotice>
{ enum { WithNetSerializer = true }; };

// Server-only public facts supplied by their owning domains through the core. Never serialized.
struct FLDObservedPublicFacts
{
    uint8 Level = 0;
    uint8 CreatureId = 0;
    uint8 CampAffix = 0;
    bool bPeddler = false;
    bool bRestDummy = false;
    // CampMember only: the native ids of the camp cards its spawn carries and the element its element card holds (0 none).
    TArray<uint16> CampCards;
    uint8 CampCardElement = 0;
    FLDObservedActivesView Actives;
    TArray<FLDObservedStatus> Statuses;
    // Combat's current action cue and the authority ms it started; None and 0 outside every cue window.
    ELDObservedActionCue ActionCue = ELDObservedActionCue::None;
    int64 ActionCueAtMs = 0;
    int64 ActionCueImpactAtMs = 0;
    int64 LastHitAtMs = 0;
    FGuid LastHitId;
    ELDObservedHitLook HitLook = ELDObservedHitLook::None;
    uint8 HitFlags = 0;
    // Source of a Cast cue (FLDObservedUnitView::ActionAbility): one approved ability id, 0 otherwise.
    uint8 ActionAbility = 0;
    FLDObservedCastView ActionCast;
    // The combo step of an Attack cue (contenders).
    uint8 ActionComboStep = 0;
    uint8 MomentumBar = 0;
    uint8 EmpowerReady = 0;
    // The last reaction on this body within LDObservation::RecentReactionWindowMs, and when.
    uint8 LastReaction = 0;
    int64 LastReactionAtMs = 0;
    uint8 LastReactionElement = 0;
    // LDObservation::ECueFlags of this body now.
    uint16 CueFlags = 0;
    // The last LDObservation::EBodyEvent within RecentHitWindowMs, and when.
    uint8 EventCue = 0;
    int64 EventCueAtMs = 0;
    // P1-D: the entity that caused it (invalid for none); never published, it only scopes the event to observers who see it.
    FGuid EventSourceEntity;
    int64 LastCleanseAtMs = -1;
};

// Server-only public fact of one live ground state (ALDCombatDirector::ReadObservedGround). Never serialized.
struct FLDObservedGroundFact
{
    uint32 Id = 0;
    uint8 Kind = 0;
    FGuid OwnerEntity;
    uint8 OwnerSeat = 255;
    FVector CentreCm = FVector::ZeroVector;
    float RadiusCm = 0;
    FVector2D Heading = FVector2D(1, 0);
    float HalfLengthCm = 0;
    float AngleDegrees = 0;
    uint32 RemainingMs = 0;
    uint32 LifeMs = 0;
};

// Server-only authority record of one projectile in flight, sampled by the observation owner. Never serialized.
struct FLDObservedProjectileFact
{
    FGuid Key;                                   // the release's EffectId
    FGuid SourceEntity;                          // the releasing entity: its isolation group decides who may see it
    FVector PositionCm = FVector::ZeroVector;    // current centre; Z is the releasing foot height
    FVector2D Heading = FVector2D::ZeroVector;   // planar unit direction
    ELDObservedProjectileLook Look = ELDObservedProjectileLook::Chalk;
    float RadiusCm = 0;
    float InnerRadiusCm = 0;
    float AngleDegrees = 0;
    float LengthCm = 0;
    uint32 WarningRemainingMs = 0;
    uint8 Elements = 0;
    uint8 FlightVisual = 0;
    bool bRecipe = false;
    // LDObservation::ECreationCue within RecentHitWindowMs, 1 + its age and where it came from (0 = none).
    uint8 Cue = 0;
    uint16 CueAgePlusOneMs = 0;
    FVector CueFromCm = FVector::ZeroVector;
    uint8 Creation = 0;
    uint8 HealthQ = 0;
    uint8 TimeQ = 0;
};

USTRUCT()
struct FLDOwnerState
{
    GENERATED_BODY()
    UPROPERTY() uint32 Match = 0;
    UPROPERTY() uint32 Life = 0;
    UPROPERTY() FGuid ContenderId;
    UPROPERTY() FLDCombatBodyRef BodyRef;
    UPROPERTY() ELDLifePhase LifePhase = ELDLifePhase::Unspawned;
    UPROPERTY() uint64 LifeRevision = 0;
    UPROPERTY() int64 RespawnAtMs = 0;
    UPROPERTY() int64 ProtectedUntilMs = 0;
    UPROPERTY() double Hp = 0;
    UPROPERTY() double MaxHp = 0;
    UPROPERTY() bool bReady = false;
    UPROPERTY() bool bRestReady = false;
    UPROPERTY() bool bCanRestReady = false;
    UPROPERTY() bool bLobbyHost = false;
    UPROPERTY() double Barrier=0;
    UPROPERTY() bool bActive = false;
    UPROPERTY() uint64 Revision = 0;
    // Growth: own level, XP and offer as one consistent owner projection.
    UPROPERTY() FLDGrowthOwnerView Growth;
    // P6: the death screen's spawn choice.
    UPROPERTY() FLDOwnerPacingView Pacing;
};

namespace LDObservation
{
    // The looks a recipe mark may ride: a skill's standing area.
    constexpr bool IsRecipeAreaLook(ELDObservedProjectileLook Look)
    {
        return Look == ELDObservedProjectileLook::AreaFire || Look == ELDObservedProjectileLook::AreaWater
            || Look == ELDObservedProjectileLook::AreaMagic || Look == ELDObservedProjectileLook::AreaPlain;
    }

    // The looks that carry a creation's kind, health and life (schema 50).
    constexpr bool IsCreationLook(ELDObservedProjectileLook Look)
    {
        return Look == ELDObservedProjectileLook::Bag || Look == ELDObservedProjectileLook::BagWall
            || Look == ELDObservedProjectileLook::CordonTape;
    }

    LOCKDOWN_API bool DecodeCoverageRuns(TConstArrayView<uint8> Runs, TArray<uint8>& Bits);
    // The bytes a coverage bitmap of CoverageBytes takes on the wire after its two-byte header: its runs, or the raw bitmap
    // when the runs would not be shorter. With Prior (same size) it measures the change Bits ^ Prior instead. Allocates nothing.
    LOCKDOWN_API int32 CoverageWireBytes(TConstArrayView<uint8> Bits, TConstArrayView<uint8> Prior = {});
    // Shared by NetSerialize and by local Listen Host delivery, which bypasses network serialization.
    LOCKDOWN_API bool ValidateUnit(const FLDObservedUnitView& Unit, FString& Error);
    LOCKDOWN_API bool ValidateProjectile(const FLDObservedProjectileView& Projectile, FString& Error);
    LOCKDOWN_API bool ValidateGround(const FLDObservedGroundState& Ground, FString& Error);
    // The wire form of a ground fact (quantized exactly as SerializeObservedGround keeps it).
    LOCKDOWN_API FLDObservedGroundState GroundView(const FLDObservedGroundFact& Fact);
    LOCKDOWN_API bool ValidateTermination(const FLDObservedUnitTermination& Termination, FString& Error);
    LOCKDOWN_API bool ValidateView(const FLDWorldView& View, FString& Error);
    LOCKDOWN_API bool ValidateConceal(const FLDObservedConceal& Conceal, FString& Error);
    LOCKDOWN_API bool ValidateNotice(const FLDObservedTerminationNotice& Notice, FString& Error);
    inline bool CoverageBit(const TArray<uint8>& Bits, int32 Index)
    { return Index >= 0 && Index < CoverageCells && Bits.Num() == CoverageBytes && (Bits[Index / 8] & (1 << (Index % 8))) != 0; }
    inline void SetCoverageBit(TArray<uint8>& Bits, int32 Index)
    { if (Index >= 0 && Index < CoverageCells && Bits.Num() == CoverageBytes) { Bits[Index / 8] |= uint8(1 << (Index % 8)); } }
}
