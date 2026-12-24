#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Audio/LDAudioTypes.h"
#include "Audio/LDAudioFeel.h"
#include "Engine/TimerHandle.h"
#include "UObject/ObjectKey.h"
#include "LDAudioSubsystem.generated.h"

class UAudioComponent;
class ULDAudioCatalog;
class USoundAttenuation;
class USoundBase;
class USoundClass;
class USoundConcurrency;
class USoundWave;
class UWorld;
struct FLDMusicRequest;
struct FLDBossMusicRequest;

// Local sound output for one game instance: resolves the whole cue, skill and music catalog once at startup and owns the
// volume chain (SC_DemoMaster with its bus children SC_DemoMusic, SC_DemoSfx, SC_DemoUI and SC_DemoAmbience, overridden in SMix_DemoUser;
// AUDIO_AND_FEEL buses). It never reads gameplay state: callers pass cues derived from what they may already present.
// Own and interface sounds play 2D; a visible other body's sounds play at its location (PlayAt).
// Boss music alone uses a fog-independent, owner-directed acoustic projection filtered to hearing range by the server.
UCLASS()
class LOCKDOWN_API ULDAudioSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    // Applied local bus volume, linear 0..1 (non-finite values are rejected and keep the previous one). Re-applied to the
    // audio device of every new world. The effective gain of a bus is Master x its own.
    void ApplyBusVolume(ELDAudioBus Bus, float Linear);
    float GetBusVolume(ELDAudioBus Bus) const;
    // Presentation only: holds the ambience bus at Share (0..1) of the player's volume, fading over AmbienceDuckFadeSec, while
    // the own heart is heard; 1 releases it. GetBusVolume keeps the player's own value.
    void SetAmbienceDuck(float Share);
    static constexpr float AmbienceDuckFadeSec = .4f;
    // One short representative sound on Bus for the settings slider (Master and Sfx: a combo hit; UI: a click). Music and
    // ambience have none (they already play). False without a catalog or an audio device.
    bool PlayBusPreview(ELDAudioBus Bus);
    // Plays the requested track (LDAudio::SelectMusic). An undecided request or the track already playing changes nothing,
    // so the menu loop keeps playing across the travel between the main menu and the lobby; a different track starts at its
    // offset into its loop while the previous one fades out over LDAudio::MusicFadeOutSec; None fades the current one out.
    // False when the catalog or the audio device is unavailable (reported once, as for cues).
    bool SetMusic(const FLDMusicRequest& Request);
    // Fog-independent proximity music. Only the background track is ducked; the music bus still controls both.
    bool SetBossMusic(const FLDBossMusicRequest& Request);
    ELDMusicTrack GetMusicTrack() const { return MusicTrack; }
    // Holds the background music at Db for Seconds, easing back over its last third (淫人王's knockout).
    void DuckMusic(float Db, double Seconds);
    // Plays the bed of Ambience (2D, looping, on the ambience bus) from a random point of its loop, fading in while the
    // previous bed fades out over LDAudio::AmbienceFadeSec; Count fades the current one out. The same bed keeps playing.
    void SetAmbience(ELDAmbience Ambience);
    ELDAmbience GetAmbience() const { return AmbienceBed; }
    // Layers the weather beds Beds (LDAudio::SelectWeather) over the area bed: each new one starts from a random point of
    // its loop and fades in over LDAudio::AmbienceFadeSec, each one no longer listed fades out; those listed keep playing.
    void SetWeather(TConstArrayView<ELDAudioCue> Beds);
    // A 2D take of Cue. The multiplier is clamped to 0..2 and the pitch to 0.5..2; false for a non-finite value, a
    // missing catalog or no audio device. P3-C: every play goes through the mix (LDAudioFeel::MixTierOf of the cue, 2D or at
    // a place, and LDAudioFeel::MixGain); an alarm plays on its own voices, never ducked, and ducks the combat and ambient noise.
    bool Play(ELDAudioCue Cue, float VolumeMultiplier = 1.f, float Pitch = 1.f);
    // A take of Cue at a world location with the body attenuation (only for bodies the local player sees).
    bool PlayAt(ELDAudioCue Cue, const FVector& Location, float VolumeMultiplier = 1.f, float Pitch = 1.f);
    // A take of Cue in a tier its caller knows (an immune clang's alarm, the own blow's shield break), 2D or at Location.
    bool PlayTier(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue, bool bSpatial, const FVector& Location, float VolumeMultiplier = 1.f,
        float Pitch = 1.f);
    // A skill voice's release (ELDSkillVoice), 2D (bSpatial false) or at Location; a voice without its own sound releases
    // with CastRelease.
    bool PlaySkillRelease(ELDSkillVoice Voice, bool bSpatial, const FVector& Location, float VolumeMultiplier = 1.f);
    // A cue that its caller may cut short (a cast charge): the playing component, or null when nothing plays.
    UAudioComponent* Start(ELDAudioCue Cue, bool bSpatial, const FVector& Location, float VolumeMultiplier = 1.f);
    UAudioComponent* StartTier(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue, bool bSpatial, const FVector& Location, float VolumeMultiplier = 1.f);
    // A visible body (its presentation object) swinging, hitting, releasing or struck at At: the crowd the mix lowers others'
    // basic attacks and the ground loops in (LDAudioFeel::FCrowdMeter).
    void NoteFighter(const UObject& Body, const FVector& At);
    // The mix's current gain on the ground loops (the alarm's duck and the crowd).
    float GetGroundLoopGain() const { return GroundLoopGain; }
    bool HasOwnSkillRelease(ELDSkillVoice Voice) const;
    // A skill voice's hit at a visible body's location; false (nothing played) when the voice has no hit of its own.
    bool PlaySkillHit(ELDSkillVoice Voice, const FVector& Location, float VolumeMultiplier = 1.f);
    // A shown public ground state's loop (LDAudio::GroundLoopCue) at its centre while Ground (its client proxy) shows it;
    // a new kind replaces the previous loop. Each kind keeps at most GroundVoices of the nearest loops.
    void StartGroundLoop(const AActor& Ground, uint8 Kind, const FVector& Centre);
    // The loop fades out when its ground leaves the view or expires.
    void StopGroundLoop(const AActor& Ground);
    bool IsCatalogReady() const { return Catalog != nullptr; }
    const FString& GetCatalogError() const { return CatalogError; }
private:
    UPROPERTY(Transient) TObjectPtr<ULDAudioCatalog> Catalog;
    // Every take, flattened; CueTakes and SkillTakes index into it so the GC keeps them through this array.
    UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> Takes;
    UPROPERTY(Transient) TArray<TObjectPtr<USoundWave>> MusicSounds;
    UPROPERTY(Transient) TObjectPtr<USoundAttenuation> BodyAttenuation;
    // One concurrency group per sound (a cue, a skill's release, a skill's hit), made on first use.
    UPROPERTY(Transient) TMap<FName, TObjectPtr<USoundConcurrency>> Concurrency;
    TMap<TObjectKey<AActor>, TWeakObjectPtr<UAudioComponent>> GroundLoops;
    // The current ambience bed; it belongs to its world and ends with it, so a new world starts the bed again.
    TWeakObjectPtr<UAudioComponent> AmbienceComponent;
    ELDAmbience AmbienceBed = ELDAmbience::Count;
    // The weather beds playing now, by cue; like the area bed they end with their world.
    TMap<ELDAudioCue, TWeakObjectPtr<UAudioComponent>> WeatherBeds;
    // The current track's component and the outgoing ones still fading; all persist across level transitions.
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> MusicComponent;
    UPROPERTY(Transient) TArray<TObjectPtr<UAudioComponent>> FadingMusic;
    TWeakObjectPtr<UAudioComponent> BossMusicComponent;
    uint32 BossMusicGeneration = 0;
    int64 BossMusicStartedAtMs = 0;
    float BackgroundMusicGain = 1.f;
    float EventDuckGain = 1.f;
    double EventDuckAt = 0., EventDuckSeconds = 0.;
    void ApplyMusicDuck(float BossGain);
    // A bed cue (LDAudio::IsBedCue) started from a random point of its loop, fading in; null when it cannot play.
    UAudioComponent* StartBed(ELDAudioCue Cue);
    TArray<TArray<int32>> CueTakes;
    TArray<TArray<int32>> SkillTakes;
    TArray<TArray<int32>> SkillHitTakes;
    TArray<int32> LastCueTake;
    TArray<int32> LastSkillTake;
    TArray<int32> LastSkillHitTake;
    USoundClass* BusClasses[LDAudio::BusCount] = {};
    ELDMusicTrack MusicTrack = ELDMusicTrack::None;
    FString CatalogError;
    float BusVolumes[LDAudio::BusCount] = { 1.f, .6f, 1.f, 1.f, 1.f };
    // Last volumes handed to the device's class overrides; -1 until the first push.
    float AppliedVolumes[LDAudio::BusCount] = { -1.f, -1.f, -1.f, -1.f, -1.f };
    float AmbienceDuck = 1.f;
    bool bMixPushed = false;
    uint32 PushedDevice = 0;
    bool bReportedUnavailable = false;
    bool bReportedNoDevice = false;
    // -LDAudioEventLog: every play is logged with its world time and take (the evidence soundtrack renderer reads it).
    bool bEventLog = false;
    FRandomStream TakeRandom;
    FDelegateHandle WorldHandle;
    void HandleWorldReady(UWorld* World);
    // Applies the overrides on the current world's audio device; pushes the user mix once per device.
    bool PushVolume(UWorld* World);
    // The world to play in, with the volume pushed; null (reported once) without a catalog or an audio device.
    UWorld* ReadyWorld(const FString& What);
    // A take index into Takes that differs from Last when there is a choice; INDEX_NONE for none.
    int32 PickTake(const TArray<int32>& Pool, int32& Last);
    // Plays one take (logged first under -LDAudioEventLog); with Keep, a component the caller may stop is returned there. An
    // alarm (bAlarm) takes its own voices, apart from the same sound's other plays.
    bool Emit(const FString& What, int32 Take, bool bSpatial, const FVector& Location, float Volume, float Pitch, bool bInterface,
        UAudioComponent** Keep = nullptr, bool bAlarm = false);
    // The sound's own voice limit (AUDIO_AND_FEEL §3): interface 2, element states and reactions 3, every other sound 4;
    // the oldest voice of the group stops, and a retrigger inside 25 ms is one sound.
    USoundConcurrency* ConcurrencyOf(const FString& What, bool bInterface);
    void StopMusic();
    // P3-C mix: the gain a play of Cue in Tier takes now (an alarm triggers the duck and takes 1); RefreshMix re-applies the
    // duck and the crowd to the ground loops and the live sounds (P4 A6) and looks again while either lasts.
    float MixVolume(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue);
    void RefreshMix();
    // P4 A6: a play of a take in Tier (the mix gain of MixCue, an alarm on its own voices); a duckable one keeps its component
    // in the live mix (TrackLive), so RefreshMix re-gains it while it plays.
    bool EmitMixed(const FString& What, int32 Take, bool bSpatial, const FVector& Location, float VolumeMultiplier, float Pitch,
        bool bInterface, LDAudioFeel::EMixTier Tier, ELDAudioCue MixCue);
    // StartTier's work; bLiveMix false for a ground loop, which keeps GroundLoopGain instead.
    UAudioComponent* StartMixed(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue, bool bSpatial, const FVector& Location, float VolumeMultiplier,
        bool bLiveMix);
    void TrackLive(UAudioComponent* Playing, LDAudioFeel::EMixTier Tier, bool bBasicNoise, float BaseVolume, float Gain);
    // Forgets live sounds that stopped or destroyed themselves.
    void PruneLive();
    static constexpr int32 LiveSoundPrune = 48;
    LDAudioFeel::FLiveMix LiveMix;
    TMap<uint64, TWeakObjectPtr<UAudioComponent>> LiveSounds;
    uint64 NextLiveKey = 0;
    LDAudioFeel::FAlarmDuck AlarmDuck;
    LDAudioFeel::FCrowdMeter Crowd;
    float GroundLoopGain = 1.f;
    FTimerHandle MixTimer;
};
