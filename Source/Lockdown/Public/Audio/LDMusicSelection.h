#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"

struct FLDPublicMatchView;
struct FLDBossMusicView;
struct FLDBrawlBoardView;
enum class ELDDailyModifier : uint8;

// Local music inputs: frontend, public match, shared clock and the hearing-authorized Boss projection.
// No canonical gameplay state or visible-unit identity is needed.
struct FLDMusicInput
{
    bool bFrontend = false;
    // Null, or generation 0, while the room state has not arrived yet.
    const FLDPublicMatchView* Public = nullptr;
    bool bClock = false;
    int64 NowMs = 0;
    // Owner-directed acoustic projection, independent of visible units; absent when no relay is available.
    const FLDBossMusicView* BossMusic = nullptr;
    // 淫人王: the brawl world's replicated board (ALDBrawlBoard); null in every other world, which keeps the classic rules.
    const FLDBrawlBoardView* Brawl = nullptr;
    // When the match of the results page ended (server ms, 0 unknown).
    int64 EndedAtMs = 0;
};
namespace LDAudio
{
    // 淫人王's results: the crown's own sting stands alone this long, then the menu loop fades in under the page.
    inline constexpr int64 BrawlCrownAloneMs = 6500;
}

struct FLDMusicRequest
{
    // False keeps whatever plays now: the room state (or, in a field, the clock) is not known yet, so the menu loop
    // carries on through the travel into the lobby instead of stopping for a frame.
    bool bDecided = false;
    ELDMusicTrack Track = ELDMusicTrack::None;
    // Offset into the track if it starts now: the time since its stage started, so a late start joins the loop where
    // everyone else hears it. Zero when that start is unknown.
    float StartSec = 0.f;
    bool operator==(const FLDMusicRequest& Other) const
    { return bDecided == Other.bDecided && Track == Other.Track && StartSec == Other.StartSec; }
};

struct FLDBossMusicRequest
{
    uint32 Generation = 0;
    int64 StartedAtMs = 0;
    float StartSec = 0.f;
    float Gain = 0.f;
};

// An ambience marker of the level (ALDLayoutPoint with a place name or an ambience): its plan position and its bed.
struct FLDAmbienceMarker
{
    FVector2D At = FVector2D::ZeroVector;
    ELDAmbience Ambience = ELDAmbience::Street;
};

namespace LDAudio
{
    // One looping track per stage. Frontend, lobby, start and reset: Menu. A rest: Rest. A timed field segment: its farm
    // loop (FarmTrack). The final field: Final. Results, closing and a fault: no music, so the result jingle stands alone.
    // A stage with a scheduled end (a field segment, the rest's return countdown, the final field) asks for no music
    // MusicFadeOutSec before it, so its track has faded out by the time the next stage starts.
    // 淫人王 (docs/systems/BRAWL_UI.md), with a board: before the first pick Menu; a pick window Rest; a round-robin round's
    // fight and settle its farm loop (FarmTrack by round, so the five rounds walk five different loops); the placement round
    // Final; the crown none, so the champion's sting stands alone.
    LOCKDOWN_API FLDMusicRequest SelectMusic(const FLDMusicInput& Input);
    // Character-to-Boss distance, independent of camera zoom and fog: full through 10 m, linear to silence at 30 m.
    LOCKDOWN_API FLDBossMusicRequest SelectBossMusic(const FLDMusicInput& Input, const FVector& Listener);
    // The farm loop of a timed field segment (0-2): one of Farm, Escalation and Farm1-3, picked from the match generation so
    // every client hears the same one, and never the same loop in two segments of a match.
    LOCKDOWN_API ELDMusicTrack FarmTrack(uint32 Generation, uint8 FieldSegment);
    // The local ambience bed. A rest, a field segment and the final field play the bed of the marker nearest Listener (plan
    // distance, the rule that names spawn points after places), Street without markers; any other phase, the frontend or an
    // unknown room state plays none (Count). Like the music it reads no owner, unit or actor state: the listener is the
    // local view.
    LOCKDOWN_API ELDAmbience SelectAmbience(const FLDMusicInput& Input, const FVector2D& Listener, TConstArrayView<FLDAmbienceMarker> Markers);
    // The weather bed of a daily modifier: Rain, Cold, Typhoon and Heat have one; every other modifier has none (None).
    LOCKDOWN_API ELDAudioCue WeatherCue(ELDDailyModifier Modifier);
    // The weather beds to layer over the area bed: one per weather modifier of the match, in the public modifier order,
    // whenever an area bed plays (SelectAmbience); none otherwise, and none on a day without a weather modifier.
    LOCKDOWN_API void SelectWeather(const FLDMusicInput& Input, TArray<ELDAudioCue>& Out);
}
