#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchLifecycleTypes.h"

// Everything one HUD sample may read for sound: room-public DTOs plus the owner's own projection. There is
// deliberately no observed-unit, actor or other-player input, so a cue can never reveal fogged or private state.
struct FLDAudioFrame
{
    const FLDPublicMatchView* Public = nullptr;
    const FLDKillFeedView* KillFeed = nullptr;
    const FLDResultView* Result = nullptr;
    // Own contender identity and life from the accepted owner projection.
    FGuid Self;
    uint32 OwnMatch = 0;
    uint32 OwnLife = 0;
    ELDLifePhase OwnLifePhase = ELDLifePhase::Unspawned;
    // Own projections; the tracker ignores them unless they belong to OwnMatch (and OwnLife for combat).
    const FLDCombatOwnerView* OwnCombat = nullptr;
    const FLDProgressionView* OwnProgression = nullptr;
    // Authority clock sample, used only for the same notice freshness rule as the kill-feed banner.
    bool bClock = false;
    int64 NowMs = 0;
    // Local presentation time, used only to limit repeats.
    double LocalSeconds = 0;
    // 淫人王 tells its knockouts, its crown and its new balls with its own sounds (ULDBrawlStage, LDBrawlHud): the classic
    // kill notice, win and lose stings and the respawn's sound stay out.
    bool bBrawl = false;
};

// Turns projection changes and own receipts into cues: each event sounds once, the first sample of a match only
// primes the state, and receipts of another match or life, duplicates or late answers stay silent.
class LOCKDOWN_API FLDAudioCueTracker
{
public:
    static constexpr int64 KillNoticeFreshMs = 6000;
    static constexpr double CaptureRepeatSeconds = 1.0;
    static constexpr double HitRepeatSeconds = 0.2;
    static constexpr int64 ResultFreshMs = 10000;
    // A timed field segment or the final field warns this long before it ends.
    static constexpr int64 EndingWarnMs = 10000;
    // The rest's return countdown ticks on each of its last whole seconds.
    static constexpr int32 CountdownTicks = 3;
    // A timed field segment and the final field tick on each of their last whole seconds, the first with the ending warning.
    static constexpr int32 FieldCountdownTicks = 10;
    // FB-05: a server refusal of an own slot press sounds the reject cue at most this often, so a held key cannot spam it.
    // P1-B (user-approved 120 ms): short enough that every deliberate re-press is heard, played as the muffled thud
    // (LDAudioFeel::RefusalThud).
    static constexpr double RejectRepeatSeconds = 0.12;

    void Observe(const FLDAudioFrame& Frame, TArray<ELDAudioCue>& Out);
    void ObserveCombatReceipt(const FLDCombatActionReceipt& Receipt, uint32 OwnMatch, uint32 OwnLife, TArray<ELDAudioCue>& Out);
    // FB-05: the own Direct Q/W/E/dash press the server refused (the receipts the slot flashes for, LDHUD::CombatReceiptSlotNotice)
    // sounds UIReject, at most once per RejectRepeatSeconds of local time.
    void ObserveCombatRefusal(const FLDCombatActionReceipt& Receipt, uint32 OwnMatch, uint32 OwnLife, double LocalSeconds,
        TArray<ELDAudioCue>& Out);
private:
    void ObservePublic(const FLDAudioFrame& Frame, TArray<ELDAudioCue>& Out);
    // Each compares the public view with the last sample of the same match; Remember then keeps it for the next one.
    void ObserveFlow(const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out) const;
    void ObserveFieldEvents(const FLDAudioFrame& Frame, const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out);
    void ObserveTurfRush(const FLDAudioFrame& Frame, const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out);
    void ObserveClock(const FLDAudioFrame& Frame, const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out);
    void Remember(const FLDPublicMatchView& Public);
    // A spray start or contest, at most once per CaptureRepeatSeconds across the mini flag and the final turf.
    void CaptureCue(const FLDAudioFrame& Frame, ELDAudioCue Cue, TArray<ELDAudioCue>& Out);
    void ObserveOwn(const FLDAudioFrame& Frame, TArray<ELDAudioCue>& Out);
    static bool IsProtected(const FLDCombatOwnerView& Combat);

    uint32 PublicGeneration = 0;
    double LastCaptureCueAt = -1e9;
    uint32 KillGeneration = 0;
    uint64 KillSerial = 0;
    FGuid ResultId;
    uint32 ClockGeneration = 0;
    int64 ClockSeenAtMs = -1;
    // The last sample's public facts (same match only).
    FLDTimelineView TimelineSeen;
    FLDAirdropView AirdropSeen;
    TArray<FLDFieldMarkerView> MarkersSeen;
    TArray<FLDObjectiveView> ObjectivesSeen;
    TArray<FLDLockerView> LockersSeen;
    FGuid LeaderSeen;
    ELDBossPhase BossSeen = ELDBossPhase::None;
    ELDCircleState CircleSeen = ELDCircleState::NotOpen;
    TArray<FLDSprayView> SpraysSeen;
    TArray<FLDEmblemView> EmblemsSeen;
    TArray<FLDTurfScoreView> ScoresSeen;

    uint32 LifeMatch = 0;
    uint32 LifeNumber = 0;
    uint32 HitMatch = 0;
    uint32 HitLife = 0;
    uint64 HitRevision = 0;
    int64 HitHPP2 = 0;
    int64 HitMaxHPP2 = 0;
    int64 HitSeenAtMs = 0;
    double LastHitAt = -1e9;
    double LastShieldBreakAt = -1e9;
    int64 PickupSeenAtMs = 0;       // the last own world pickup seen in this life; 0 when none was picked up
    int64 RuneSeenAtMs = 0;         // the last own rune receipt seen in this life
    FGuid PickTargetSeen;           // the own 掏兜 stacks seen last: their carrier, count and the knock-offs so far
    int32 PickStacksSeen = 0;
    uint32 PickKnockedSeen = 0;
    bool bProtectedSeen = false;    // the own respawn protection listed in the last sample of this life
    uint32 GrowthMatch = 0;
    uint8 GrowthLevel = 0;
    int32 GrowthSlots = 0;          // the most open Q/W/E slots seen this match
    int32 GrowthRewards = 0;        // the own field reward rows already seen this match

    uint32 CastMatch = 0;
    uint32 CastLife = 0;
    TArray<uint64, TInlineAllocator<16>> CastKeys;
    double LastRejectAt = -1e9;
};

namespace LDAudio
{
    // Appends each cue at most once, keeping the first occurrence order.
    LOCKDOWN_API void AddUnique(TArray<ELDAudioCue>& Out, ELDAudioCue Cue);
}
