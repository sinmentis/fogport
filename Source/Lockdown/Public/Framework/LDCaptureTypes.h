#pragma once

#include "CoreMinimal.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Combat/LDCombatTypes.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDShowdownSettings.h"
#include "Character/LDNativeMotionTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "World/LDFieldPacing.h"
#include "Framework/LDBrawl.h"
#include "LDCaptureTypes.generated.h"

// The final turf (App Spec §2.2). Empty: open with nobody spraying. Spraying: open, at least one contender sprays or
// holds progress frozen by a zone. Closed: a spray minted this wave's emblem; the turf reopens after the emblem is gone.
UENUM()
enum class ELDCircleState : uint8 { NotOpen, Empty, Spraying, Closed };
// Turf Rush (App Spec §2.2): ScoreReached = a contender delivered the winning score; ScoreTimeout = the final field ran out
// and the objective standing chose the champion; NoChampion = nobody qualified or a tie.
UENUM()
enum class ELDMatchEndReason : uint8 { None, ScoreReached, HostEnded, ScoreTimeout, NoChampion };
// What decided the champion, for the winner moment (App Spec §7): Delivery = the winning delivery (ScoreReached); the
// others are the timeout criterion that first separated the champion from every other contender (App Spec §2.2).
UENUM()
enum class ELDResultDecider : uint8 { None, Delivery, Score, EarlierScore, Sprays };

// Public cause class of a contender death. Never names the fatal skill, item or build.
UENUM()
// Boss (#79 D26) is appended so earlier causes keep their wire values.
// CampElite (#97), CampAncient, CampMid and CampUpper are appended so existing values keep their numbers.
enum class ELDKillCause : uint8 { Contender, CampLow, CampHigh, Unowned, Boss, CampElite, CampAncient, CampMid, CampUpper };

// D26 (#79): the public phase of the current airdrop. #198 outer §5: Expired (appended) = it lay unclaimed for
// AIRDROP.ExpireSec of field progress after landing and is gone.
UENUM()
enum class ELDAirdropPhase : uint8 { None, Announced, Landed, Claimed, Expired };
UENUM()
// D26 (#79) 画饼老板 Boss: None outside a match, Pending until it appears, Alive while it patrols, Down once killed.
// #198 outer §5: Left (appended) = it was still alive (or never could appear) at BOSS leave_at and left the field.
enum class ELDBossPhase : uint8 { None, Pending, Alive, Down, Left };

// D26 (#79): the current airdrop, public to every connection: point, landing instant and claimer. None before the
// first announcement. The next announcement replaces it. LandAtMs and ExpireAtMs are field progress T.
USTRUCT()
struct FLDAirdropView
{
    GENERATED_BODY()
    UPROPERTY() uint64 Serial = 0;
    UPROPERTY() ELDAirdropPhase Phase = ELDAirdropPhase::None;
    UPROPERTY() FName PointId;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    UPROPERTY() int64 LandAtMs = 0;
    // #198 outer §5: the T at which an unclaimed landed drop leaves.
    UPROPERTY() int64 ExpireAtMs = 0;
    // Claimed says only that the drop is gone: neither who took it nor when (App Spec §5.3).
};

// Server-owned field pickup. ExpireAtMs uses field time, or MAX_int64 for map placements.
USTRUCT()
struct FLDRecoveryOrbView
{
    GENERATED_BODY()
    UPROPERTY() uint64 Serial = 0;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    UPROPERTY() int64 ExpireAtMs = 0;
    UPROPERTY() ELDFieldPickupKind Kind = ELDFieldPickupKind::Recovery;
};

// #198 outer §5 camp markers. Wire values are stable.
UENUM()
enum class ELDFieldMarkerKind : uint8 { None = 0, High = 1, Elite = 2 };
UENUM()
enum class ELDFieldMarkerPhase : uint8 { None = 0, Revealed = 1, Claimed = 2, Expired = 3 };

// #198 outer §5: one camp marker of a timed field segment (Segment 1..3), public to every connection. The first contender
// who clears the marked camp while it is Revealed takes it (CAMPMARK.HighPoints / ElitePoints attribute points); Claimed
// never says who. Expired: the segment ended first, or the camp was cleared with no contender to credit. RevealAtMs and
// EndAtMs are field progress T.
USTRUCT()
struct FLDFieldMarkerView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Segment = 0;
    UPROPERTY() ELDFieldMarkerKind Kind = ELDFieldMarkerKind::None;
    UPROPERTY() FName CampId;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    UPROPERTY() ELDFieldMarkerPhase Phase = ELDFieldMarkerPhase::None;
    UPROPERTY() int64 RevealAtMs = 0;
    UPROPERTY() int64 EndAtMs = 0;
};

// D27 (#79) 上热搜: the current leader notice, public to every connection: who and a fuzzy circle that contains the
// leader's foot at the refresh. Empty when nobody is named.
USTRUCT()
struct FLDLeaderView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Leader;
    // The leader's level at the refresh that named it (0 without a leader).
    UPROPERTY() uint8 LeaderLevel = 0;
    UPROPERTY() FVector CircleCentreCm = FVector::ZeroVector;
    UPROPERTY() int64 RefreshedAtMs = 0;
    // Spec §11.1 rumor day: the second trending contender and its own blurred circle (invalid otherwise).
    UPROPERTY() FGuid RunnerUp;
    UPROPERTY() FVector RunnerUpCentreCm = FVector::ZeroVector;
    // Phase 2D: the bounty pool each trending contender has saved up (its killer takes it, clamped to the bounty range).
    UPROPERTY() uint8 BountyPool = 0;
    UPROPERTY() uint8 RunnerUpBountyPool = 0;
};

// Phase 2D 饥饿猎场, public to every connection: the timed field segment (0..2) whose camp plan this is (the running one, or
// in a rest the coming one), its active camps (dormant camps show no icon), the hotspot centres with the hot zone radius
// the minimap shades, and the field T window of the street-corner smoke column before the hotspot opens.
USTRUCT()
struct FLDCampActivationView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Segment = 0;
    UPROPERTY() bool bPlanned = false;
    UPROPERTY() TArray<FName> ActiveCamps;
    UPROPERTY() TArray<FVector> Hotspots;
    UPROPERTY() float HotRadiusCm = 0.f;
    UPROPERTY() int64 SmokeFromT = 0;
    UPROPERTY() int64 SmokeUntilT = 0;
    bool IsDormant(FName CampId) const { return bPlanned && !ActiveCamps.Contains(CampId); }
};

// The approved fog-independent Boss soundtrack. Only listeners in range receive its acoustic position;
// this never authorizes a visible or targetable body. Audio times use authority ms, not field progress.
USTRUCT()
struct FLDBossMusicView
{
    GENERATED_BODY()
    static constexpr int64 TimeoutMs = 5000;
    static constexpr double InnerRadiusCm = 1000.;
    static constexpr double OuterRadiusCm = 3000.;
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() int64 StartedAtMs = 0;
    UPROPERTY() int64 LastHitAtMs = 0;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    bool IsPlayingAt(int64 NowMs) const
    {
        // Renewals can arrive before the independently sampled client clock; only the engagement start gates onset.
        return StartedAtMs > 0 && LastHitAtMs >= StartedAtMs && NowMs >= StartedAtMs && NowMs - LastHitAtMs < TimeoutMs;
    }
};

// D26 (#79) 画饼老板 Boss, public to every connection: schedule, phase and last hit only.
// Its body stays under ordinary fog of war. Times are field progress T.
USTRUCT()
struct FLDBossView
{
    GENERATED_BODY()
    UPROPERTY() ELDBossPhase Phase = ELDBossPhase::None;
    UPROPERTY() int64 AppearAtMs = 0;
    UPROPERTY() int64 LeaveAtMs = 0;
    UPROPERTY() FGuid KilledBy;
    UPROPERTY() int64 DownAtMs = 0;
};

// One contender's spray on the final turf, public to every connection: running from SinceMs (progress = now - SinceMs)
// or frozen at KeptMs while another contender's 画地 zone holds him. Presentation is his roster slot (the body tint key).
USTRUCT()
struct FLDSprayView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() uint8 Presentation = 0;
    UPROPERTY() bool bRunning = false;
    UPROPERTY() int64 SinceMs = 0;
    UPROPERTY() int64 KeptMs = 0;
};

// A delivery gate of the final arena.
USTRUCT()
struct FLDDeliveryGateView
{
    GENERATED_BODY()
    UPROPERTY() FVector CentreCm = FVector::ZeroVector;
    UPROPERTY() float RadiusCm = 0;
};

// The wave's emblem: carried (Carrier valid, PositionCm his place at the last sonar pulse, or his live foot while Ping.bLive; DeliverDueAtMs while his
// delivery channel runs, bDeliverHeld with the kept DeliverKeptMs while someone else in the gate holds it) or on the
// ground. It vanishes at ExpireAtMs, counted from its mint, carried or not. A carrier's marker never makes his body
// visible or targetable.
USTRUCT()
struct FLDEmblemView
{
    GENERATED_BODY()
    UPROPERTY() uint64 Serial = 0;
    UPROPERTY() FGuid Carrier;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    UPROPERTY() int64 ExpireAtMs = 0;
    UPROPERTY() int64 DeliverDueAtMs = 0;
    UPROPERTY() int64 DeliverKeptMs = 0;
    UPROPERTY() bool bDeliverHeld = false;
    // Phase 2F: a carried emblem's sonar pulse, live exposure, overheat and 画地为牢 hold (PositionCm is the pulse's marker).
    UPROPERTY() FLDCarrierPingView Ping;
};

// Every contender's delivered score in roster order (final field only).
USTRUCT()
struct FLDTurfScoreView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() int32 Score = 0;
};

// A downed contender's respawn instant (authority ms), public by the PO's decision (combat HUD review 2026-12-12) so the
// score bug's seat plates can count it down. Only a dead contender with a scheduled respawn has a row.
USTRUCT()
struct FLDRespawnView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() int64 RespawnAtMs = 0;
};

// One public hotspot ballot: who voted for which candidate (an index into FLDDailyView::Candidates).
USTRUCT()
struct FLDDailyBallotView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() uint8 Choice = 0;
};

// 全城直播: one contender's published position.
USTRUCT()
struct FLDDailyMarkView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
};

// 连体婴: one tie as every participant reads it (public by the hotspot's rule, so a remote viewer draws its rope): its two
// contenders, when it lets go (authority ms) and its rope length.
USTRUCT()
struct FLDDailyTetherView
{
    GENERATED_BODY()
    UPROPERTY() FGuid A;
    UPROPERTY() FGuid B;
    UPROPERTY() int64 EndsAtMs = 0;
    UPROPERTY() float LengthCm = 0.f;
    bool operator==(const FLDDailyTetherView& Other) const
    { return A == Other.A && B == Other.B && EndsAtMs == Other.EndsAtMs && LengthCm == Other.LengthCm; }
    // The other end of Self's rope; invalid when Self is neither end.
    FGuid PartnerOf(const FGuid& Self) const { return !Self.IsValid() ? FGuid() : Self == A ? B : Self == B ? A : FGuid(); }
};

// APP_SPEC §2.1 hotspots. The vote of the current (or last) rest stays published through the segment it decided, so its
// voters can be shown there. Active rules the running field segment (None in a rest).
USTRUCT()
struct FLDDailyView
{
    GENERATED_BODY()
    // The segment the vote decides: 0..2 timed fields, 3 the final.
    UPROPERTY() uint8 Segment = 0;
    UPROPERTY() TArray<ELDDailyModifier> Candidates;
    UPROPERTY() TArray<FLDDailyBallotView> Ballots;
    // While open: when the ballot closes (authority ms). 0 when no vote was held.
    UPROPERTY() int64 VoteClosesAtMs = 0;
    UPROPERTY() bool bVoteOpen = false;
    // The vote's winner once closed.
    UPROPERTY() ELDDailyModifier Result = ELDDailyModifier::None;
    UPROPERTY() ELDDailyModifier Active = ELDDailyModifier::None;
    // 终局狂潮 (SHOWDOWN.OvertimeDailyRemainingSec): the final's second hotspot, ruling beside Active once it joined (None
    // before, and outside the final), and the authority instant it joined (0 when none).
    UPROPERTY() ELDDailyModifier SecondaryActive = ELDDailyModifier::None;
    UPROPERTY() int64 SecondaryAtMs = 0;
    // Whether Modifier rules now, as Active or SecondaryActive (LDPacing::DailyHas, the authority's own rule).
    bool Has(ELDDailyModifier Modifier) const { return LDPacing::DailyHas(Active, SecondaryActive, Modifier); }
    // Typhoon and swap: when the next trigger fires (authority ms, 0 when none is due this segment) and its warning starts.
    // 连体婴 has no trigger: its ties form whenever two contenders come close (Tethers).
    UPROPERTY() int64 NextTriggerAtMs = 0;
    UPROPERTY() int64 WarnAtMs = 0;
    // Typhoon: the segment's fixed wind (unit, XY).
    UPROPERTY() FVector2D Wind = FVector2D::ZeroVector;
    // Swap, from the warning to the swap: the announced pairs, two entries per pair, and where each stood at the warning
    // (public by rule, so a pair can always find each other).
    UPROPERTY() TArray<FGuid> SwapPairs;
    UPROPERTY() TArray<FVector> SwapAtCm;
    // 悬赏 and 烫手山芋: where the bounty target or the bomb holder stood at the last refresh (public by the hotspot's rule).
    UPROPERTY() TArray<FLDDailyMarkView> Marks;
    // 悬赏: the contender whose kill scores DAILY.BountyKillScoreScale kills.
    UPROPERTY() FGuid Bounty;
    // 烫手山芋: who carries the bomb and when it goes off (authority ms; 0 when none is out).
    UPROPERTY() FGuid PotatoHolder;
    UPROPERTY() int64 PotatoExplodeAtMs = 0;
    // 天降横财: the running drop (the same view as the field airdrop).
    UPROPERTY() FLDAirdropView RainDrop;
    // 连体婴: every rope holding now.
    UPROPERTY() TArray<FLDDailyTetherView> Tethers;
    // Self's partner on a rope holding now (and when it lets go); invalid when Self is tied to nobody.
    FGuid TetherPartner(const FGuid& Self, int64* OutEndsAtMs = nullptr) const
    {
        for (const FLDDailyTetherView& Tie : Tethers)
        {
            if (const FGuid Partner = Tie.PartnerOf(Self); Partner.IsValid()) { if (OutEndsAtMs) { *OutEndsAtMs = Tie.EndsAtMs; } return Partner; }
        }
        return FGuid();
    }
};

// Whole-room match state. The final turf lists every contender's spray (the turf is a public objective) and never hidden
// positions, protection or private build data. Live time comes from DemoClock.
USTRUCT()
struct FLDPublicMatchView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 PublicRevision = 0;
    UPROPERTY() ELDMatchPhase Phase = ELDMatchPhase::Faulted;
    UPROPERTY() int64 ServerNowMs = 0;
    UPROPERTY() int64 StartedAtMs = 0;
    UPROPERTY() int64 OpenAtMs = 0;
    UPROPERTY() ELDCircleState CircleState = ELDCircleState::NotOpen;
    UPROPERTY() uint64 CaptureEpoch = 0;
    // Final field only: the turf circle, every spray in roster order and, while Closed after the emblem left, the
    // scheduled reopening (0 while the emblem is still out).
    UPROPERTY() FVector TurfCentreCm = FVector::ZeroVector;
    UPROPERTY() float TurfRadiusCm = 0;
    UPROPERTY() TArray<FLDSprayView> Sprays;
    UPROPERTY() int64 ReopenAtMs = 0;
    UPROPERTY() FGuid ResultId;
    UPROPERTY() FLDAirdropView Airdrop;
    UPROPERTY() FLDLeaderView Leader;
    UPROPERTY() FLDBossView Boss;
    // #198 outer §5: the camp markers of the current (or, until the next reveal, the last) timed field segment.
    UPROPERTY() TArray<FLDFieldMarkerView> Markers;
    // Phase 2D: the camp rotation of the running (or coming) timed field segment.
    UPROPERTY() FLDCampActivationView CampActivation;
    // #198: the outer timeline (rest steps, field segment and T).
    UPROPERTY() FLDTimelineView Timeline;
    UPROPERTY() FLDShowdownView Showdown;
    // Turf Rush, final field only: the delivery gates, the emblem out and every contender's score.
    UPROPERTY() TArray<FLDDeliveryGateView> Gates;
    UPROPERTY() TArray<FLDEmblemView> Emblems;
    UPROPERTY() TArray<FLDTurfScoreView> Scores;
    // APP_SPEC §2.1/§10.3/§11.3 (P6, Phase 2B): the hotspot vote and active hotspot, the current (or last) segment's
    // mid-field objective rows (F1's two flags, F2's arena, F3's escort) and the delivery lockers out now.
    UPROPERTY() FLDDailyView Daily;
    UPROPERTY() TArray<FLDObjectiveView> Objectives;
    UPROPERTY() TArray<FLDLockerView> Lockers;
    // Every downed contender's respawn instant, in roster order.
    UPROPERTY() TArray<FLDRespawnView> Respawns;
    // 淫人王: the round, the crown, every seat's score and the deciding round's lives (bActive false in the classic match).
    UPROPERTY() FLDBrawlView Brawl;
};

UENUM()
// Where a card sits: the body, a learned skill, or D. BodySkill is a body card that names the skill it releases.
// 2, 3 and 5 are retired.
enum class ELDResultBuildTarget : uint8 { Body = 0, Active = 1, Dash = 4, BodySkill = 6 };

USTRUCT()
struct FLDResultBuildActive
{
   GENERATED_BODY()
   UPROPERTY() FName DefinitionId;
   UPROPERTY() uint8 Slot = 0;
};

USTRUCT()
struct FLDResultBuildCard
{
   GENERATED_BODY()
   UPROPERTY() FName DefinitionId;
   UPROPERTY() ELDResultBuildTarget Target = ELDResultBuildTarget::Body;
   // Active: the skill the card sits on. BodySkill: the skill a skill-selecting body card releases.
   UPROPERTY() FName TargetId;
   UPROPERTY() ELDDemoElement Element = ELDDemoElement::None;
};

// Only the installed rule-board identities and their placement, frozen after the result closes.
USTRUCT()
struct FLDResultBuild
{
   GENERATED_BODY()
   UPROPERTY() bool bAvailable = false;
   UPROPERTY() FString CatalogRoot;
   UPROPERTY() TArray<FLDResultBuildActive> Actives;
   // Installed cards by serial; copies of one card are separate rows.
   UPROPERTY() TArray<FLDResultBuildCard> Cards;
   // Allocated 5-stat points in design order (#331).
   UPROPERTY() TArray<int32> StatPoints;
};

USTRUCT()
struct FLDResultAttribute
{
    GENERATED_BODY()
    UPROPERTY() uint8 Attribute = 0;
    UPROPERTY() FLDDemoRational Value;
};

USTRUCT()
struct FLDResultCardContribution
{
    GENERATED_BODY()
    UPROPERTY() FName Card;
    UPROPERTY() int64 DamageP2 = 0;
    UPROPERTY() int64 ShieldP2 = 0;
    UPROPERTY() int64 Triggers = 0;
};

USTRUCT()
struct FLDResultGrowthPhase
{
    GENERATED_BODY()
    UPROPERTY() int64 Allocated = 0;
    UPROPERTY() int64 Refunded = 0;
    UPROPERTY() int64 BoughtCards = 0;
    UPROPERTY() int64 RefreshedShop = 0;
    UPROPERTY() TArray<FLDResultBuildActive> Skills;
    UPROPERTY() TArray<FName> AcquiredCards;
};

USTRUCT()
struct FLDResultCombat
{
    GENERATED_BODY()
    UPROPERTY() bool bAvailable = false;
    // Damage to players other than damage directly tagged as a reaction.
    UPROPERTY() int64 HitToPlayersP2 = 0;
    UPROPERTY() int64 ReactionToPlayersP2 = 0;
    UPROPERTY() int64 DamageTakenP2 = 0;
    UPROPERTY() int64 ShieldAbsorbedP2 = 0;
    UPROPERTY() int64 HealingP2 = 0;
    UPROPERTY() int64 RecoveryPackP2 = 0;
    UPROPERTY() int64 Reactions = 0;
    UPROPERTY() int64 PeakReactionP2 = 0;
    UPROPERTY() TArray<FLDResultAttribute> Attributes;
    UPROPERTY() TArray<FLDResultCardContribution> Cards;
};

USTRUCT()
struct FLDResultRow
{
    GENERATED_BODY()
    UPROPERTY() FGuid ContenderId;
    UPROPERTY() FString Name;
    UPROPERTY() ELDContenderKind Kind = ELDContenderKind::Human;
    UPROPERTY() bool bLeft = false;
    UPROPERTY() uint64 Kills = 0;
    UPROPERTY() uint64 Deaths = 0;
    UPROPERTY() uint8 FinalLevel = 0;
    UPROPERTY() uint64 Assists = 0;
    UPROPERTY() uint32 CompletedSprays = 0;
    // Turf Rush: emblems delivered.
    UPROPERTY() int32 TurfScore = 0;
    // P3-E: the authority instant TurfScore was reached (the timeout tiebreak); 0 at zero emblems.
    UPROPERTY() int64 TurfReachedAtMs = 0;
    // P3-E: the seat's short style title at the result (LDCapture::StyleTitle: a completed recipe, else a top-tier
    // milestone); empty without one.
    UPROPERTY() FString StyleTitle;
    UPROPERTY() FLDResultBuild Build;
    UPROPERTY() FLDResultCombat Combat;
    // Opening and R1–R3 include the following field segment. The last entry is the final field.
    UPROPERTY() TArray<FLDResultGrowthPhase> Growth;
    // 淫人王: the final place (1 is the 淫人王, 0 in the classic match) and the score of the six timed rounds and the last.
    UPROPERTY() uint8 BrawlPlace = 0;
    UPROPERTY() int32 BrawlScore = 0;
};

// P3-E: how an emblem left a carrier's hands (击落: he died; 掏兜: a pickpocket stack knocked it down; Left: he left the room)
// and how its wave ended (Unfinished: the emblem was still out when the result locked).
UENUM()
enum class ELDResultWaveLoss : uint8 { None, Shot, Pickpocket, Left };
UENUM()
enum class ELDResultWaveOutcome : uint8 { Unfinished, Delivered, Expired };

// P3-E: one final emblem wave as the authority recorded it, frozen once with the locked result (nothing of it is sent before).
// Seats index FLDResultView::Rows (the locked roster order); INDEX_NONE is nobody.
USTRUCT()
struct FLDResultWaveSummary
{
    GENERATED_BODY()
    // The wave's number in the final, from 1.
    UPROPERTY() int32 Wave = 0;
    // Who sprayed it out (INDEX_NONE: an emblem placed without a spray).
    UPROPERTY() int8 SprayerSeat = INDEX_NONE;
    // Pickups by a contender other than the carrier before him.
    UPROPERTY() uint8 HandChanges = 0;
    // The first and the last time it left a carrier's hands, and whose.
    UPROPERTY() ELDResultWaveLoss FirstLoss = ELDResultWaveLoss::None;
    UPROPERTY() int8 FirstLoserSeat = INDEX_NONE;
    UPROPERTY() ELDResultWaveLoss LastLoss = ELDResultWaveLoss::None;
    UPROPERTY() int8 LastLoserSeat = INDEX_NONE;
    UPROPERTY() ELDResultWaveOutcome Outcome = ELDResultWaveOutcome::Unfinished;
    // Delivered: the deliverer. Expired or Unfinished: the carrier at that instant (INDEX_NONE: it lay on the ground).
    UPROPERTY() int8 OutcomeSeat = INDEX_NONE;
    UPROPERTY() int64 MintedAtMs = 0;
    // Delivered or Expired: the authority instant; Unfinished: 0.
    UPROPERTY() int64 OutcomeAtMs = 0;
    // Expired or Unfinished while its carrier read at a gate: the read time he still lacked; INDEX_NONE otherwise.
    UPROPERTY() int32 ShortMs = INDEX_NONE;
};

// Frozen public result. Rows follow the locked start roster; statistics never choose the winner.
USTRUCT()
struct FLDResultView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() FGuid ResultId;
    UPROPERTY() uint64 ResultSerial = 0;
    UPROPERTY() ELDMatchEndReason Reason = ELDMatchEndReason::None;
    // Invalid when the Host ended the match without a winner.
    UPROPERTY() FGuid Winner;
    UPROPERTY() int64 StartedAtMs = 0;
    UPROPERTY() int64 EndedAtMs = 0;
    UPROPERTY() int64 DurationMs = 0;
    UPROPERTY() TArray<FLDResultRow> Rows;
    // The winner moment's facts (App Spec §7), None when the authority did not record them: the decider, for a Delivery
    // the delivered emblem's number, and the champion's feet.
    UPROPERTY() ELDResultDecider Decider = ELDResultDecider::None;
    UPROPERTY() int32 DecidingEmblem = 0;
    UPROPERTY() FVector WinnerAtCm = FVector::ZeroVector;
    // P3-E: the final's latest emblem waves, oldest first, at most LDCapture::MaxResultWaves (the narrative strip).
    UPROPERTY() TArray<FLDResultWaveSummary> Waves;
    // 淫人王: the result ranks by FLDResultRow::BrawlPlace (the deciding round's elimination order).
    UPROPERTY() bool bBrawl = false;
};

USTRUCT()
struct FLDKillNotice
{
    GENERATED_BODY()
    UPROPERTY() uint64 Serial = 0;
    UPROPERTY() FGuid Victim;
    // Valid only for a Contender cause.
    UPROPERTY() FGuid Killer;
    UPROPERTY() ELDKillCause Cause = ELDKillCause::Unowned;
    UPROPERTY() int64 OccurredAtMs = 0;
    // Contender cause with a rewarded killer only: the assisters of this death, sorted (public like the killer).
    UPROPERTY() TArray<FGuid> Assisters;
    UPROPERTY() FString CreatureName;
    // Contender cause only: the killer's fatal source when it is his basic attack, dash or an active skill (the cast every
    // witness saw; never a build card), and the reaction (ELDCombatReaction, 0 none) the fatal hit set off.
    UPROPERTY() FLDCombatSourceRef Source;
    UPROPERTY() uint8 Reaction = 0;
};

// One contender's kills, deaths and assists so far, for the hold-Tab scoreboard. Public like the kill notices that move it.
USTRUCT()
struct FLDScoreRow
{
    GENERATED_BODY()
    UPROPERTY() FGuid ContenderId;
    UPROPERTY() uint64 Kills = 0;
    UPROPERTY() uint64 Deaths = 0;
    UPROPERTY() uint64 Assists = 0;
};

// Bounded ring of the most recent contender deaths, oldest first; Serial increases per match. Scores lists every contender
// of the match in roster order; only a death moves it, so it is never newer than the last notice.
USTRUCT()
struct FLDKillFeedView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() TArray<FLDKillNotice> Notices;
    UPROPERTY() TArray<FLDScoreRow> Scores;
};

// One real authority instant. Seconds orders facts across providers; BucketMs is the integer
// boundary that must close before the fact is reduced.
struct LOCKDOWN_API FLDCaptureEventTime
{
    double Seconds = 0;
    int64 BucketMs = 0;
    // Exact integer instants (timers, boundaries) never round-trip through double.
    static bool FromMs(int64 Ms, FLDCaptureEventTime& Out, FString& Error);
    // Sub-millisecond instants use the checked ceiling bucket.
    static bool FromSeconds(double RawSeconds, FLDCaptureEventTime& Out, FString& Error);
};

// PhaseRetired (#198): a living field life ended by a field -> rest boundary; it leaves the spray roster like a death
// but counts no kill or death.
enum class ELDCaptureEligibilityChange : uint8 { Joined, Respawned, ProtectionEnded, Died, Left, PhaseRetired };

// Life-provider handoff into the capture reducer. Joined/Respawned carry the committed body's
// native support; Respawned atomically carries its half-open protection end.
struct FLDCaptureEligibilityEvent
{
    FLDCombatBodyRef Body;
    ELDCaptureEligibilityChange Change = ELDCaptureEligibilityChange::Joined;
    FLDCaptureEventTime Time;
    int64 ProtectedUntilMs = 0;
    FVector InitialFootCm = FVector::ZeroVector;
    FLDNativeSupportSample InitialSupport;
    // Died only. CreditContender is another contender that owned the fatal effect, otherwise
    // invalid; KillCause is Contender exactly when CreditContender is valid.
    FLDDeathKey DeathKey;
    FGuid CreditContender;
    ELDKillCause KillCause = ELDKillCause::Unowned;
    // The locked fact's assisters (FLDCommittedDeath::Assisters); empty without a Contender cause.
    TArray<FGuid> Assisters;
    FString CreatureName;
    // Contender cause only (FLDKillNotice::Source and Reaction).
    FLDCombatSourceRef KillSource;
    uint8 KillReaction = 0;
};

namespace LDCapture
{
    inline constexpr int32 MaxKillNotices = 8;
    // P3-E: the narrative strip keeps the final's latest waves, and a style title fits a short tag beside the name.
    inline constexpr int32 MaxResultWaves = 8;
    inline constexpr int32 StyleTitleLengthMax = 8;
    // P3-E: a seat's style title from its frozen build: the name of the first recipe its cards complete on a learned skill
    // (Q, W, E order), else its first top-tier milestone (design stat order, allocated points plus one per installed card);
    // empty without either. Both are public once the result is locked.
    LOCKDOWN_API FString StyleTitle(const FLDResultBuild& Build, const FLDDemoContentDefinitions& Content);
    // Highest ELDKillCause wire value; causes are appended, so range checks compare against this.
    inline constexpr ELDKillCause LastKillCause = ELDKillCause::CampUpper;
    // The public cause of a death to a camp member of Tier, or to the Boss.
    LOCKDOWN_API ELDKillCause CampKillCause(ELDDemoCampTier Tier);
    // Review1-B 街口预告烟柱: whether the street-corner smoke over the segment's hotspots shows at ServerNowMs: a planned camp
    // rotation with hotspots and a hot zone, a timed field segment running (not the final), and the field T inside
    // [SmokeFromT, SmokeUntilT).
    LOCKDOWN_API bool HotspotSmokeLive(const FLDPublicMatchView& View, int64 ServerNowMs);
    // 3E: the hot zone's amber ground band stands from the smoke lead on for the rest of the segment's field (only the column
    // folds away once the hotspot opens); none in a rest or the final.
    LOCKDOWN_API bool HotspotRingLive(const FLDPublicMatchView& View, int64 ServerNowMs);
    // A match has at most this many contenders, so the scoreboard at most this many rows.
    inline constexpr int32 MaxScoreRows = LDMatchLifecycle::MaxContenders;
    LOCKDOWN_API bool ValidatePublicMatchView(const FLDPublicMatchView& View, FString& Error);
    LOCKDOWN_API bool ValidateResultBuild(const FLDResultBuild& Build, FString& Error);
    LOCKDOWN_API bool ValidateResultView(const FLDResultView& View, FString& Error, bool bVFXTest = false);
    LOCKDOWN_API bool ValidateKillFeed(const FLDKillFeedView& View, FString& Error, bool bVFXTest = false);
    LOCKDOWN_API ELDLobbyProjectionResult AcceptPublicMatchView(const FLDPublicMatchView& Candidate,
        FLDPublicMatchView& Latest, FString& Error);
    LOCKDOWN_API ELDLobbyProjectionResult AcceptResultView(const FLDResultView& Candidate,
        FLDResultView& Latest, FString& Error, bool bVFXTest = false);
    // The previous result belongs to this Lobby only when its frozen identity and generation match.
    LOCKDOWN_API const FLDResultRow* PreviousLobbyResult(const FLDResultView& Result, const FLDLobbyView& Lobby,
        const FLDLobbyMember& Member);
    LOCKDOWN_API ELDLobbyProjectionResult AcceptKillFeed(const FLDKillFeedView& Candidate,
        FLDKillFeedView& Latest, FString& Error, bool bVFXTest = false);
}
