#pragma once
#include "CoreMinimal.h"
#include "LDAudioTypes.generated.h"

// Every Demo sound cue. All cues are local 2D presentation: public cues come only from room-public DTOs
// (kill feed, public match, frozen result), own cues only from the owner projection or own receipts.
// Cue numbers are stable technical identities: a removed cue retires its number as a hole, never reused.
UENUM()
enum class ELDAudioCue : uint8
{
    None,
    KillNotice,
    CaptureOpened,
    CaptureStarted,
    CaptureContested,
    MatchVictory,
    MatchDefeat,
    MatchEndedNoWinner,
    SelfHit,
    // 9 (the own skill release) is retired: every body's release sounds from its presentation (LDAudioFeel, skill table).
    // 10 and 11 (the shop trade cues) are retired (#144).
    LevelUp = 12,
    // 13 (the own death) is retired: every death, the own included, sounds the room-public KillNotice.
    SelfRespawn = 14,
    UIClick,
    // A hit absorbed by the own shield.
    SelfShieldHit,
    // 17 (the own basic swing) is retired: every body's swing sounds at its presented release (SwingLight, SwingFinisher).
    // 18 and 19 (the shop queue cues) are retired (#144).
    SelfShieldBreak = 20,
    // The own innate dash released, from its successful owner receipt.
    SelfDash,
    // The pointer entering a command button (UIClick plays when it is pressed).
    UIHover,
    // Build page moments (APP_SPEC §7 构筑页): a card dragged up, installed (after its receipt) or refused, the page
    // opening and closing, the offer cards dealt, a choice made, a card received and a point added.
    // 32 (the hold-to-confirm charge) and 33 (the final mod locked) are retired.
    UIPickup,
    UIInstall,
    UIReject,
    UIWorkshopOpen,
    UIWorkshopClose,
    UIOfferDeal,
    UIChoose,
    UIGain,
    UIAddPoint,
    // Two local layers of the owner's confirmed hit, not the sound of the owner's body being hit.
    SelfDealtImpact = 34,
    SelfDealtAccent,
    // #345 tactical combat & workshop audio cues: parry counter-shock, world pickup, and a card copy stacked onto one in place.
    // 36 (the own perfect dodge) is retired.
    SelfParry = 37,
    SelfPickup,
    UIMedalFuse,
    // Body sounds of every visible body, on the same presentation hooks as its effects (LDAudioFeel, AUDIO_AND_FEEL sync
    // table): a combo swing (steps 1-2) and the finisher (step 3) at the release, and the struck body's impact by hit look.
    SwingLight,
    SwingFinisher,
    HitBasic,
    HitFinisher,
    HitElectric,
    HitFire,
    HitWater,
    HitMagic,
    // The windup of a cast long enough to charge (cut at its release), and the release of a skill without a sound of its own.
    CastCharge,
    CastRelease,
    // The owner's confirmation accent of a critical hit, layered over SelfDealtImpact. 51 (the own kill's accent) is retired:
    // a kill sounds the room-public KillNotice for everyone.
    SelfDealtCrit,
    // A visible body's element reaction (ELDCombatReaction), at the reaction's own time.
    ReactionFog = 52,
    ReactionConduct,
    ReactionOverload,
    ReactionMelt,
    ReactionMethane,
    ReactionFreeze,
    ReactionFerment,
    ReactionShatter,
    ReactionCorrode,
    ReactionFrostbite,
    // An element state starting on a visible body (burn, wet, electrified, chilled, rotten): a short sting, no loop.
    StateBurn,
    StateWet,
    StateShock,
    StateChill,
    StateRot,
    // The match's field segment starting (the public phase entering development from the countdown).
    MatchStart,
    // Another visible body knocked out (its fall and dust ring); the own death is SelfDeath.
    BodyFall,
    // A visible public ground state (ELDGroundStateKind Puddle..Field): one quiet loop at its centre while it is shown.
    GroundPuddle,
    GroundIce,
    GroundFire,
    GroundMiasma,
    GroundField,
    // #86 room-public match events (FLDAudioCueTracker, public view only): a later field segment or the final field
    // starting, a timed segment or the final field entering its last seconds, a rest starting and the return countdown's
    // last seconds; the airdrop announced, landed and claimed; a camp marker revealed and first cleared; a mini flag or
    // arena won; a delivery locker opened; the hot-search leader named (another contender or the player); the boss
    // appearing, killed and leaving.
    FieldStart = 74,
    FieldEnding,
    RestStart,
    CountdownTick,
    AirdropAnnounce,
    AirdropLand,
    AirdropClaim,
    CampMarked,
    CampFirstClear,
    CaptureDone,
    LockerOpen,
    HotSearchNew,
    HotSearchSelf,
    BossAppear,
    BossDown,
    BossLeave,
    // Turf Rush (APP_SPEC §2.2), public view only: the first turf unlocking, a turf changing owner, an emblem minted,
    // picked up, dropped, a delivery read starting and broken, a point delivered, and a pickup that puts its carrier one
    // delivery from the win (赛点).
    TurfUnlock,
    TurfCaptured,
    BadgeProduced,
    BadgePickup,
    BadgeDrop,
    DeliverStart,
    DeliverBreak,
    Delivered,
    MatchPoint,
    // The player named as an assister in a public kill notice.
    SelfAssist,
    // The own stat milestones (APP_SPEC §4): a tier 1, 2 or 3 opening (the highest newly opened tier sounds) and a tier lost.
    MilestoneTier1,
    MilestoneTier2,
    MilestoneTier3,
    MilestoneLost,
    // Build page and menu moments: card stash (local), sell, trade, shop buy and refresh, undo, respec, a delivery
    // card face swapped, the attack toggle (each after its receipt); the hold-C ring opening and closing, a page tab,
    // the rest or lobby ready confirmed, the hold-Tab scoreboard, the in-match menu and a lobby member joining or leaving.
    UIStash,
    UISell,
    UITradeIn,
    UIBuy,
    UIShopRefresh,
    UIUndo,
    UIWash,
    UISwapCard,
    UIToggleAttack,
    UIRadialOpen,
    UIRadialClose,
    UITab,
    UIReady,
    UIScoreboard,
    UIMenuOpen,
    UILobbyJoin,
    UILobbyLeave,
    // #86 body and world moments: a visible chill or rot hit (its matched cast's element), another body's dash, a hard
    // control (root, stun) starting on a visible body, an own shield gained and a heal (own, or a visible unit's), the own
    // respawn protection ending and a cooled skill slot ready again.
    HitChill = 121,
    HitRot,
    DashOther,
    ControlApplied,
    ShieldGain,
    HealBurst,
    ProtectionEnd,
    UISlotReady,
    // A visible ground state (ELDGroundStateKind Puddle..Field) freshly laid, and one that ran out while shown.
    GroundPuddleStart,
    GroundPuddleStop,
    GroundIceStart,
    GroundIceStop,
    GroundFireStart,
    GroundFireStop,
    GroundMiasmaStart,
    GroundMiasmaStop,
    GroundFieldStart,
    GroundFieldStop,
    // Growth and field moments: the workshop's +N point fly-in, a Q/W/E slot opening, the own peddler offer claimed and a
    // hot-search bounty claimed (public kill notice).
    UIPointGain,
    UISlotUnlock,
    VendorUse,
    BountyClaim,
    // A visible camp member enraged (aggro), knocked out and walking back to its post.
    MobAggro,
    MobDeath,
    MobReset,
    // The own pickup of a health pack (a flat heal); SelfPickup is every other world pickup (a camp's recovery orb).
    PickupPack,
    // Own Turf Rush milestone notices: 接盘 (a takeover), 掏兜 (an emblem knocked off by the player) and the channel's
    // hold shield broken.
    MilestoneTakeover,
    MilestonePickKnock,
    MilestoneShieldBreak,
    // Another seat leaving the match or dropping its connection.
    UINetDrop,
    // #86 effects that played silently: the basic attack's blood under its blow, another body's death burst coming into
    // view, a cleanse, another visible body levelling up, a critical hit on a body the attacker is not the player, a swap
    // landing and a tape or line catching (hit flags), an electric field biting a body inside it, a buff, debuff, lockout
    // (disarm, silence) or taunt starting on a visible body, a creation appearing (shards, a fire area catching, a bag
    // landing, flyers armed), a thrown object coming to rest without a hit, another's flying object appearing in view, a
    // breakable prop breaking (a vehicle's blast and its sparks, a hydrant's jet, any other's debris), the objective
    // announced and a turf turning guarded; a visible running body's footstep and another seat reconnecting.
    WoundSplat,
    DeathSplat,
    Cleanse,
    LevelUpOther,
    CritTaken,
    SwapArrive,
    TapeCatch,
    FieldBite,
    BuffOn,
    DebuffOn,
    LockoutOn,
    TauntOn,
    ShardBurst,
    AreaIgnite,
    BagLand,
    DropLand,
    FlyerArmed,
    FlightPass,
    PropBlast,
    PropSparks,
    HydrantBurst,
    PropBreak,
    ObjectiveAnnounced,
    Footstep,
    UINetBack,
    // The own rune pickups (#454), one per rune kind in ELDFieldPickupKind order from Speed (LDAudio::RuneCue); a refresh
    // of an active rune sounds again.
    RuneSpeed,
    RuneArcane,
    RuneStealth,
    RuneShield,
    RuneDamage,
    // The own build forming a different recipe (workshop), the opening daily modifiers shown, a visible boss starting a
    // cast, the own 掏兜 stack rising on the carrier, the own turf spray's loop (it loops while the player sprays alone)
    // and that spray frozen by a rival walking in.
    UIRecipe,
    DailyReveal,
    BossTell,
    MilestonePickStack,
    TurfSprayLoop,
    TurfPaused,
    // The ambience beds, one per ELDAmbience from Street (LDAudio::AmbienceCue): looping 2D sounds on the ambience bus.
    AmbienceStreet,
    AmbienceCoast,
    AmbienceMountain,
    AmbienceSchool,
    // Each sonar pulse (Phase 2F, FLDCarrierPingView) of a carried final emblem or F3 box: its carrier's place went public again.
    CarrierPing,
    // The weather beds, one per weather daily modifier (LDAudio::WeatherCue): looping 2D sounds on the ambience bus, layered
    // over the area bed while their modifier holds.
    WeatherRain,
    WeatherCold,
    WeatherTyphoon,
    WeatherHeat,
    // Sounds the effects used to play themselves: a visible body's shield looping while it shows (ShieldGain tells it
    // appearing), and a chill damage-over-time tick on a visible body.
    ShieldLoop,
    FrostTick,
    // The own kill, over the room's KillNotice: its pitch climbs with each kill in a row (LDHudNext::StreakPitch).
    SelfKill,
    // One double beat of the own heart while the own health is low, in step with the screen edges (LDFx::Heartbeat).
    LowHealthHeart,
    // 淫人王 (docs/systems/BRAWL_UI.md): the next opponent stepping up in a pick window and the championship's, the own ball
    // going live, a ball scored for or against the local player, the own duel won or lost, the local player crowned and
    // anyone else crowned (the north wall's neon sign switching on). Played only in the brawl world.
    BrawlReveal,
    BrawlFinalIntro,
    BrawlBell,
    BrawlScoreFor,
    BrawlScoreAgainst,
    BrawlDuelWon,
    BrawlDuelLost,
    BrawlChampion,
    BrawlCrowned,
    Count UMETA(Hidden)
};

// Music tracks (#94), local 2D presentation with stable technical identities. Every track loops; a match stage
// plays one background track (LDAudio::SelectMusic). BossCombat is a separate, owner-directed proximity layer.
UENUM()
enum class ELDMusicTrack : uint8
{
    None,
    // The main menu and the room lobby share one loop that keeps playing across the travel between them.
    Menu,
    // The farm loops: each timed field segment plays one of Farm, Escalation (the first final-field loop) and Farm1-3.
    Farm,
    Escalation,
    // Every rest, and the final field.
    Rest,
    Final,
    Farm1,
    Farm2,
    Farm3,
    // Fog-independent proximity loop while the roaming Boss is being hit; not part of the farm pool.
    BossCombat,
    Count UMETA(Hidden)
};

// The user volume buses (settings audio tab). Master scales everything; every sound routes to exactly one of the others.
// There is no voice bus: the Demo has no voice lines.
UENUM()
enum class ELDAudioBus : uint8
{
    Master,
    Music,
    Sfx,
    UI,
    // The ambience beds (ELDAmbience), appended so the earlier buses keep their numbers.
    Ambience,
    Count UMETA(Hidden)
};

// The ambience of a part of the map (#86). A level author sets it on the place markers (ALDLayoutPoint::Ambience); the local
// listener hears the bed of the nearest marker (LDAudio::AmbienceAt), Street where none is set or the level has no markers.
UENUM()
enum class ELDAmbience : uint8
{
    Street,
    Coast,
    Mountain,
    School,
    Count UMETA(Hidden)
};

// The layers a crafted skill's sound is composed of (LDAudioFeel::VoiceOf): its delivery's release and hit, its main
// element's release over it, and the heavy hit. Keys of the catalog's skill releases and hits; the manifest "voice" key.
UENUM()
enum class ELDSkillVoice : uint8
{
    None,
    Self,
    Unit,
    Flight,
    Landing,
    Fire,
    Water,
    Electric,
    Chill,
    Rot,
    Heavy,
    Count UMETA(Hidden)
};

namespace LDAudio
{
    // Stable technical id (the enum name), e.g. "Flight"; also the manifest and asset-name key. "None" for None.
    LOCKDOWN_API FString SkillVoiceId(ELDSkillVoice Voice);
    LOCKDOWN_API bool ParseSkillVoiceId(const FString& Id, ELDSkillVoice& Out);
    inline constexpr int32 BusCount = int32(ELDAudioBus::Count);
    // Stable technical id ("Master", "Music", "Sfx", "UI", "Ambience"); also the manifest "bus" key.
    LOCKDOWN_API FString BusId(ELDAudioBus Bus);
    LOCKDOWN_API bool ParseBusId(const FString& Id, ELDAudioBus& Out);
    inline constexpr int32 MusicTrackCount = int32(ELDMusicTrack::Count) - 1;
    // Seconds an outgoing track takes to fade out when the next one starts or the music stops.
    inline constexpr float MusicFadeOutSec = 1.5f;
    // Stable technical id (the enum name), e.g. "Menu"; also the manifest and asset-name key. "None" for None.
    LOCKDOWN_API FString MusicTrackId(ELDMusicTrack Track);
    LOCKDOWN_API bool ParseMusicTrackId(const FString& Id, ELDMusicTrack& Out);
    // Every track loops (a stage plays one track throughout); false only for None.
    LOCKDOWN_API bool MusicTrackLoops(ELDMusicTrack Track);
    // The ground-state cues, the own turf spray and the ambience beds loop; every other cue is a one-shot.
    LOCKDOWN_API bool CueLoops(ELDAudioCue Cue);
    // The loop of a ground state kind (ELDGroundStateKind), None for a kind without one.
    LOCKDOWN_API ELDAudioCue GroundLoopCue(uint8 Kind);
    // The one-shot of a ground state (ELDGroundStateKind) freshly laid (bStart) or run out; None for another kind.
    LOCKDOWN_API ELDAudioCue GroundEdgeCue(uint8 Kind, bool bStart);
    // The pickup cue of a rune kind (ELDFieldPickupKind 1 Speed .. 5 Damage); None for a recovery pickup or another value.
    LOCKDOWN_API ELDAudioCue RuneCue(uint8 Kind);
    // The bed of an ambience; None outside the enum.
    LOCKDOWN_API ELDAudioCue AmbienceCue(ELDAmbience Ambience);
    // The area and weather beds: they loop, play on the ambience bus and may run up to two minutes.
    LOCKDOWN_API bool IsBedCue(ELDAudioCue Cue);
    // Seconds one ambience bed takes to fade into the next when the listener crosses into another part of the map.
    inline constexpr float AmbienceFadeSec = 3.f;
    // Interface cues that can repeat quickly (hover, click, tab, card choose, install, gain) keep their single take and vary
    // only their pitch by up to CuePitchJitter either way, so a repeat never reads as a different signal.
    inline constexpr float CuePitchJitter = 0.025f;
    LOCKDOWN_API bool CuePitchJitters(ELDAudioCue Cue);

    // Retired numbers below Count, which are not cues.
    inline constexpr int32 RetiredCueCount = 11;
    // Playable cues: every number between None and Count except the retired ones.
    inline constexpr int32 CueCount = int32(ELDAudioCue::Count) - 1 - RetiredCueCount;
    LOCKDOWN_API bool IsPlayableCue(ELDAudioCue Cue);
    // The Index-th playable cue in enum order (the manifest and catalog order); None outside 0..CueCount-1.
    LOCKDOWN_API ELDAudioCue PlayableCue(int32 Index);
    // Stable technical id (the enum name), e.g. "KillNotice"; also the manifest and asset-name key.
    LOCKDOWN_API FString CueId(ELDAudioCue Cue);
    LOCKDOWN_API bool ParseCueId(const FString& Id, ELDAudioCue& Out);
}
