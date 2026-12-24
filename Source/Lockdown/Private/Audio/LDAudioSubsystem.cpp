#include "Audio/LDAudioSubsystem.h"
#include "Core/LDLog.h"
#include "Audio/LDAudioCatalog.h"
#include "Audio/LDMusicSelection.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    // Body sounds of others: full level within 2000 cm of the listener (the game camera sits about 1500-1900 cm from the
    // ground it looks at), silent 2500 cm beyond, panned by the camera's view.
    constexpr float BodyInnerRadiusCm = 2000.f;
    constexpr float BodyFalloffCm = 2500.f;
    // Simultaneous voices per sound: a chain of passives or eight hits in one frame never stacks one sound into a wall;
    // different sounds never take each other's voices. A sound retriggered within 25 ms is one sound.
    constexpr int32 SoundVoices = 4;
    constexpr int32 StateVoices = 3;
    constexpr int32 InterfaceVoices = 2;
    constexpr float RetriggerSeconds = .025f;
    // Ground loops: the two nearest of a kind play (a rain day lays many puddles at once); a loop fades over this.
    constexpr int32 GroundVoices = 2;
    constexpr float GroundFadeSeconds = .3f;
}

bool ULDAudioSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    // A dedicated server has no local listener; every other game instance presents its own cues.
    return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void ULDAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    bEventLog = FParse::Param(FCommandLine::Get(), TEXT("LDAudioEventLog"));
    TakeRandom.Initialize(0x4C44);
    // Resolve the whole catalog once; a missing asset is an explicit error, never a silent default.
    FString Error;
    ULDAudioCatalog::FResolved Resolved;
    if (auto* Loaded = LoadObject<ULDAudioCatalog>(nullptr, ULDAudioCatalog::AssetPath, nullptr, LOAD_NoWarn))
    {
        if (Loaded->Resolve(Resolved, Error))
        {
            Catalog = Loaded;
            Takes.Reset();
            const auto Flatten = [this](const TArray<TArray<USoundWave*>>& From, TArray<TArray<int32>>& To)
            {
                To.SetNum(From.Num());
                for (int32 Key = 0; Key < From.Num(); ++Key)
                {
                    for (USoundWave* Take : From[Key]) { To[Key].Add(Takes.Add(Take)); }
                }
            };
            Flatten(Resolved.Cues, CueTakes);
            Flatten(Resolved.Skills, SkillTakes);
            Flatten(Resolved.SkillHits, SkillHitTakes);
            LastCueTake.Init(INDEX_NONE, CueTakes.Num());
            LastSkillTake.Init(INDEX_NONE, SkillTakes.Num());
            LastSkillHitTake.Init(INDEX_NONE, SkillHitTakes.Num());
            MusicSounds.Reset();
            // Every phase's track keeps its first chunk resident: a change of phase (rest, field, showdown, results, menu)
            // otherwise loads it on the frame its music starts.
            for (USoundWave* Sound : Resolved.Music)
            {
                MusicSounds.Add(Sound);
                if (Sound) { Sound->RetainCompressedAudio(); }
            }
            for (int32 Bus = 0; Bus < LDAudio::BusCount; ++Bus) { BusClasses[Bus] = Resolved.Buses[Bus]; }
        }
    }
    else { Error = FString::Printf(TEXT("Audio catalog %s is missing."), ULDAudioCatalog::AssetPath); }
    if (Catalog)
    {
        int32 Skills = 0;
        for (const TArray<int32>& Pool : SkillTakes) { Skills += !Pool.IsEmpty(); }
        UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_CATALOG_READY %d cues (%d takes), %d skill releases and %d music tracks resolved."),
            LDAudio::CueCount, Takes.Num(), Skills, LDAudio::MusicTrackCount);
    }
    else
    {
        CatalogError = Error;
        UE_LOG(LogLDContent, Error, TEXT("LD_AUDIO_CATALOG_INVALID %s Run Scripts\\ImportDemoAudio.ps1 or restore the LFS assets."), *Error);
    }
    BodyAttenuation = NewObject<USoundAttenuation>(this, TEXT("LDBodyAttenuation"));
    FSoundAttenuationSettings& Falloff = BodyAttenuation->Attenuation;
    Falloff.bAttenuate = true;
    Falloff.bSpatialize = true;
    Falloff.AttenuationShape = EAttenuationShape::Sphere;
    Falloff.AttenuationShapeExtents = FVector(BodyInnerRadiusCm, 0.f, 0.f);
    Falloff.FalloffDistance = BodyFalloffCm;
    Falloff.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
    WorldHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ULDAudioSubsystem::HandleWorldReady);
}

void ULDAudioSubsystem::Deinitialize()
{
    FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(WorldHandle);
    StopMusic();
    for (USoundWave* Sound : MusicSounds) { if (Sound) { Sound->ReleaseCompressedAudio(); } }
    if (bMixPushed && Catalog)
    {
        if (FAudioDeviceManager* Manager = FAudioDeviceManager::Get())
        {
            if (FAudioDevice* Device = Manager->GetAudioDeviceRaw(PushedDevice))
            {
                for (USoundClass* Class : BusClasses) { Device->ClearSoundMixClassOverride(Catalog->UserMix, Class, 0.f); }
                Device->PopSoundMixModifier(Catalog->UserMix);
            }
        }
    }
    bMixPushed = false;
    Super::Deinitialize();
}

void ULDAudioSubsystem::HandleWorldReady(UWorld* World)
{
    if (World && World->GetGameInstance() == GetGameInstance())
    {
        SetBossMusic({});
        PushVolume(World);
    }
}

bool ULDAudioSubsystem::PushVolume(UWorld* World)
{
    if (!Catalog || !World || !GEngine || !GEngine->UseSound()) { return false; }
    FAudioDeviceHandle Device = World->GetAudioDevice();
    if (!Device.IsValid()) { return false; }
    const uint32 DeviceId = Device.GetDeviceID();
    const bool bNewDevice = !bMixPushed || PushedDevice != DeviceId;
    bool bChanged = bNewDevice;
    const auto Wanted = [this](int32 Bus) { return BusVolumes[Bus] * (Bus == int32(ELDAudioBus::Ambience) ? AmbienceDuck : 1.f); };
    for (int32 Bus = 0; Bus < LDAudio::BusCount; ++Bus) { bChanged |= AppliedVolumes[Bus] != Wanted(Bus); }
    if (bChanged)
    {
        // One override per class on the user mix: the master class and its children follow the master volume, and each
        // bus class alone is scaled again by its own volume, so a bus plays at master x bus.
        for (int32 Bus = 0; Bus < LDAudio::BusCount; ++Bus)
        {
            const float Fade = !bNewDevice && Bus == int32(ELDAudioBus::Ambience) && AppliedVolumes[Bus] != Wanted(Bus) ? AmbienceDuckFadeSec : 0.f;
            Device->SetSoundMixClassOverride(Catalog->UserMix, BusClasses[Bus], Wanted(Bus), 1.f, Fade, Bus == int32(ELDAudioBus::Master));
            AppliedVolumes[Bus] = Wanted(Bus);
        }
        UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_MIX_APPLIED device=%u master=%.2f music=%.2f sfx=%.2f ui=%.2f ambience=%.2f"), DeviceId,
            BusVolumes[0], BusVolumes[1], BusVolumes[2], BusVolumes[3], BusVolumes[4]);
    }
    if (bNewDevice)
    {
        Device->PushSoundMixModifier(Catalog->UserMix);
        bMixPushed = true;
        PushedDevice = DeviceId;
    }
    return true;
}

void ULDAudioSubsystem::ApplyBusVolume(ELDAudioBus Bus, float Linear)
{
    const int32 Index = int32(Bus);
    if (Index < 0 || Index >= LDAudio::BusCount) { return; }
    if (!FMath::IsFinite(Linear))
    {
        UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_VOLUME_REJECTED Non-finite %s volume; keeping %.2f."), *LDAudio::BusId(Bus), BusVolumes[Index]);
        return;
    }
    BusVolumes[Index] = FMath::Clamp(Linear, 0.f, 1.f);
    if (UGameInstance* Instance = GetGameInstance()) { PushVolume(Instance->GetWorld()); }
}

void ULDAudioSubsystem::SetAmbienceDuck(float Share)
{
    const float Next = FMath::IsFinite(Share) ? FMath::Clamp(Share, 0.f, 1.f) : 1.f;
    if (Next == AmbienceDuck) { return; }
    AmbienceDuck = Next;
    if (UGameInstance* Instance = GetGameInstance()) { PushVolume(Instance->GetWorld()); }
}

float ULDAudioSubsystem::GetBusVolume(ELDAudioBus Bus) const
{
    const int32 Index = int32(Bus);
    return Index >= 0 && Index < LDAudio::BusCount ? BusVolumes[Index] : 0.f;
}

UWorld* ULDAudioSubsystem::ReadyWorld(const FString& What)
{
    if (!Catalog)
    {
        if (!bReportedUnavailable)
        {
            bReportedUnavailable = true;
            UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_CUE_UNAVAILABLE %s cannot play: %s"), *What, *CatalogError);
        }
        return nullptr;
    }
    UGameInstance* Instance = GetGameInstance();
    UWorld* World = Instance ? Instance->GetWorld() : nullptr;
    if (!PushVolume(World))
    {
        // Automation runs with -nosound; that is an environment fact, not a content error.
        if (!bReportedNoDevice)
        {
            bReportedNoDevice = true;
            UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_DEVICE_UNAVAILABLE No audio output in this process; %s and later sounds are not audible."), *What);
        }
        return nullptr;
    }
    return World;
}

int32 ULDAudioSubsystem::PickTake(const TArray<int32>& Pool, int32& Last)
{
    if (Pool.IsEmpty()) { return INDEX_NONE; }
    int32 Pick = Pool[TakeRandom.RandRange(0, Pool.Num() - 1)];
    if (Pool.Num() > 1 && Pick == Last)
    {
        const int32 At = Pool.IndexOfByKey(Pick);
        Pick = Pool[(At + 1 + TakeRandom.RandRange(0, Pool.Num() - 2)) % Pool.Num()];
    }
    Last = Pick;
    return Pick;
}

bool ULDAudioSubsystem::Emit(const FString& What, int32 Take, bool bSpatial, const FVector& Location, float Volume,
    float Pitch, bool bInterface, UAudioComponent** Keep, bool bAlarm)
{
    if (Keep) { *Keep = nullptr; }
    if (!FMath::IsFinite(Volume) || !FMath::IsFinite(Pitch) || (bSpatial && Location.ContainsNaN()))
    {
        UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_CUE_REJECTED %s has a non-finite volume, pitch or location."), *What);
        return false;
    }
    if (!Takes.IsValidIndex(Take)) { ReadyWorld(What); return false; }
    Volume = FMath::Clamp(Volume, 0.f, 2.f);
    Pitch = FMath::Clamp(Pitch, .5f, 2.f);
    USoundWave* Sound = Takes[Take];
    if (bEventLog)
    {
        // The world clock is the capture harness's fixed-step clock; the take, gain and pitch are exactly what plays.
        const UGameInstance* Instance = GetGameInstance();
        const UWorld* Clock = Instance ? Instance->GetWorld() : nullptr;
        UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_EVENT t=%.4f cue=%s take=%s gain=%.3f pitch=%.3f spatial=%d x=%.0f y=%.0f z=%.0f"),
            Clock ? Clock->GetTimeSeconds() : -1.0, *What, *GetNameSafe(Sound), Volume * Sound->Volume, Pitch, bSpatial ? 1 : 0,
            Location.X, Location.Y, Location.Z);
    }
    UWorld* World = ReadyWorld(What);
    if (!World) { return false; }
    USoundConcurrency* Group = ConcurrencyOf(bAlarm ? TEXT("Alarm") + What : What, bInterface);
    if (Keep)
    {
        *Keep = bSpatial
            ? UGameplayStatics::SpawnSoundAtLocation(World, Sound, Location, FRotator::ZeroRotator, Volume, Pitch, 0.f, BodyAttenuation, Group, true)
            : UGameplayStatics::SpawnSound2D(World, Sound, Volume, Pitch, 0.f, Group, false, true);
        // P4 A6: like PlaySoundAtLocation, a one-shot the device culls (out of hearing) has no component and still counts as
        // played; only a failure before the device returns false.
        return true;
    }
    if (bSpatial) { UGameplayStatics::PlaySoundAtLocation(World, Sound, Location, FRotator::ZeroRotator, Volume, Pitch, 0.f, BodyAttenuation, Group); }
    else { UGameplayStatics::PlaySound2D(World, Sound, Volume, Pitch, 0.f, Group, nullptr, bInterface); }
    return true;
}

USoundConcurrency* ULDAudioSubsystem::ConcurrencyOf(const FString& What, bool bInterface)
{
    const FName Key(*What);
    if (TObjectPtr<USoundConcurrency>* Found = Concurrency.Find(Key)) { return *Found; }
    USoundConcurrency* Group = NewObject<USoundConcurrency>(this);
    const bool bGround = What.StartsWith(TEXT("Ground"));
    Group->Concurrency.MaxCount = bInterface ? InterfaceVoices : bGround ? GroundVoices
        : What.StartsWith(TEXT("State")) || What.StartsWith(TEXT("Reaction")) ? StateVoices : SoundVoices;
    // A loop keeps playing: the farthest ground gives way, not the one the player just walked up to.
    Group->Concurrency.ResolutionRule = bGround ? EMaxConcurrentResolutionRule::StopFarthestThenOldest : EMaxConcurrentResolutionRule::StopOldest;
    Group->Concurrency.RetriggerTime = bGround ? 0.f : RetriggerSeconds;
    Concurrency.Add(Key, Group);
    return Group;
}

bool ULDAudioSubsystem::Play(ELDAudioCue Cue, float VolumeMultiplier, float Pitch)
{
    return PlayTier(LDAudioFeel::MixTierOf(Cue, false), Cue, false, FVector::ZeroVector, VolumeMultiplier, Pitch);
}

bool ULDAudioSubsystem::PlayAt(ELDAudioCue Cue, const FVector& Location, float VolumeMultiplier, float Pitch)
{
    return PlayTier(LDAudioFeel::MixTierOf(Cue, true), Cue, true, Location, VolumeMultiplier, Pitch);
}

bool ULDAudioSubsystem::PlayTier(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue, bool bSpatial, const FVector& Location, float VolumeMultiplier,
    float Pitch)
{
    if (!LDAudio::IsPlayableCue(Cue) || !CueTakes.IsValidIndex(int32(Cue))) { ReadyWorld(LDAudio::CueId(Cue)); return false; }
    const int32 Take = PickTake(CueTakes[int32(Cue)], LastCueTake[int32(Cue)]);
    if (Take == INDEX_NONE) { return false; }
    const bool bInterface = !bSpatial && ULDAudioCatalog::BusOf(Cue) == ELDAudioBus::UI;
    if (!bSpatial && LDAudio::CuePitchJitters(Cue)) { Pitch *= 1.f + TakeRandom.FRandRange(-LDAudio::CuePitchJitter, LDAudio::CuePitchJitter); }
    return EmitMixed(LDAudio::CueId(Cue), Take, bSpatial, Location, VolumeMultiplier, Pitch, bInterface, Tier, Cue);
}

bool ULDAudioSubsystem::EmitMixed(const FString& What, int32 Take, bool bSpatial, const FVector& Location, float VolumeMultiplier,
    float Pitch, bool bInterface, LDAudioFeel::EMixTier Tier, ELDAudioCue MixCue)
{
    const float Mix = MixVolume(Tier, MixCue);
    if (bInterface || !LDAudioFeel::FLiveMix::Tracks(Tier))
    {
        return Emit(What, Take, bSpatial, Location, VolumeMultiplier * Mix, Pitch, bInterface, nullptr, Tier == LDAudioFeel::EMixTier::Alarm);
    }
    // P4 A6: a duckable play keeps its component, so the duck and the crowd re-gain it while it plays (RefreshMix).
    UAudioComponent* Playing = nullptr;
    const bool bPlayed = Emit(What, Take, bSpatial, Location, VolumeMultiplier * Mix, Pitch, false, &Playing);
    TrackLive(Playing, Tier, LDAudioFeel::IsBasicNoise(MixCue), VolumeMultiplier, Mix);
    return bPlayed;
}

void ULDAudioSubsystem::TrackLive(UAudioComponent* Playing, LDAudioFeel::EMixTier Tier, bool bBasicNoise, float BaseVolume, float Gain)
{
    if (!Playing || !LDAudioFeel::FLiveMix::Tracks(Tier)) { return; }
    // Finished one-shots destroy themselves; the list forgets them before it grows.
    if (LiveSounds.Num() >= LiveSoundPrune) { PruneLive(); }
    const uint64 Key = ++NextLiveKey;
    LiveSounds.Add(Key, Playing);
    LiveMix.Add(Key, Tier, bBasicNoise, BaseVolume, Gain);
}

void ULDAudioSubsystem::PruneLive()
{
    for (auto It = LiveSounds.CreateIterator(); It; ++It)
    {
        const UAudioComponent* Playing = It.Value().Get();
        if (Playing && Playing->IsPlaying()) { continue; }
        LiveMix.Remove(It.Key());
        It.RemoveCurrent();
    }
}

float ULDAudioSubsystem::MixVolume(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue)
{
    const double Now = FPlatformTime::Seconds();
    if (Tier == LDAudioFeel::EMixTier::Alarm)
    {
        AlarmDuck.Trigger(Now);
        RefreshMix();
        return 1.f;
    }
    return LDAudioFeel::MixGain(Tier, LDAudioFeel::IsBasicNoise(Cue), false, AlarmDuck.IsDucking(Now), Crowd.IsCrowded(Now));
}

void ULDAudioSubsystem::RefreshMix()
{
    const double Now = FPlatformTime::Seconds();
    const bool bDucked = AlarmDuck.IsDucking(Now);
    const float Gain = LDAudioFeel::MixGain(LDAudioFeel::EMixTier::Ambient, false, true, bDucked, Crowd.IsCrowded(Now));
    if (Gain != GroundLoopGain)
    {
        GroundLoopGain = Gain;
        for (const TPair<TObjectKey<AActor>, TWeakObjectPtr<UAudioComponent>>& Loop : GroundLoops)
        {
            if (UAudioComponent* Playing = Loop.Value.Get()) { Playing->SetVolumeMultiplier(Gain); }
        }
    }
    // P4 A6: the duck's start and release (and a crowd change) reach the live combat and ambient sounds already playing too.
    PruneLive();
    TArray<LDAudioFeel::FLiveMix::FRetune> Retuned;
    LiveMix.Retune(bDucked, Crowd.IsCrowded(Now), Retuned);
    for (const LDAudioFeel::FLiveMix::FRetune& Each : Retuned)
    {
        if (UAudioComponent* Playing = LiveSounds.FindRef(Each.Key).Get()) { Playing->SetVolumeMultiplier(Each.Volume); }
    }
    // While the duck or the crowd lasts, look again: at the duck's release, else every quarter second.
    const UGameInstance* Instance = GetGameInstance();
    UWorld* World = Instance ? Instance->GetWorld() : nullptr;
    const bool bCrowded = Crowd.IsCrowded(Now);
    if (World && (bDucked || bCrowded))
    {
        const float Delay = bDucked ? float(FMath::Max(AlarmDuck.ReleaseAt() - Now, .02)) : .25f;
        World->GetTimerManager().SetTimer(MixTimer, FTimerDelegate::CreateUObject(this, &ULDAudioSubsystem::RefreshMix), Delay, false);
    }
}

void ULDAudioSubsystem::NoteFighter(const UObject& Body, const FVector& At)
{
    if (At.ContainsNaN()) { return; }
    const double Now = FPlatformTime::Seconds();
    const bool bWas = Crowd.IsCrowded(Now);
    Crowd.Note(uint64(UPTRINT(&Body)), At, Now);
    if (Crowd.IsCrowded(Now) != bWas) { RefreshMix(); }
}

bool ULDAudioSubsystem::HasOwnSkillRelease(ELDSkillVoice Voice) const
{
    const int32 Key = int32(Voice);
    return Voice != ELDSkillVoice::None && SkillTakes.IsValidIndex(Key) && !SkillTakes[Key].IsEmpty();
}

bool ULDAudioSubsystem::PlaySkillRelease(ELDSkillVoice Voice, bool bSpatial, const FVector& Location, float VolumeMultiplier)
{
    if (!HasOwnSkillRelease(Voice))
    {
        return bSpatial ? PlayAt(ELDAudioCue::CastRelease, Location, VolumeMultiplier) : Play(ELDAudioCue::CastRelease, VolumeMultiplier);
    }
    const int32 Key = int32(Voice);
    const int32 Take = PickTake(SkillTakes[Key], LastSkillTake[Key]);
    const LDAudioFeel::EMixTier Tier = bSpatial ? LDAudioFeel::EMixTier::Combat : LDAudioFeel::EMixTier::Event;
    return EmitMixed(TEXT("Skill") + LDAudio::SkillVoiceId(Voice), Take, bSpatial, Location, VolumeMultiplier, 1.f, false, Tier,
        ELDAudioCue::CastRelease);
}

bool ULDAudioSubsystem::PlaySkillHit(ELDSkillVoice Voice, const FVector& Location, float VolumeMultiplier)
{
    const int32 Key = int32(Voice);
    if (Voice == ELDSkillVoice::None || !SkillHitTakes.IsValidIndex(Key) || SkillHitTakes[Key].IsEmpty()) { return false; }
    const int32 Take = PickTake(SkillHitTakes[Key], LastSkillHitTake[Key]);
    EmitMixed(TEXT("SkillHit") + LDAudio::SkillVoiceId(Voice), Take, true, Location, VolumeMultiplier, 1.f, false,
        LDAudioFeel::EMixTier::Combat, ELDAudioCue::HitMagic);
    return true;
}

UAudioComponent* ULDAudioSubsystem::Start(ELDAudioCue Cue, bool bSpatial, const FVector& Location, float VolumeMultiplier)
{
    return StartTier(LDAudioFeel::MixTierOf(Cue, bSpatial), Cue, bSpatial, Location, VolumeMultiplier);
}

UAudioComponent* ULDAudioSubsystem::StartTier(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue, bool bSpatial, const FVector& Location,
    float VolumeMultiplier)
{
    return StartMixed(Tier, Cue, bSpatial, Location, VolumeMultiplier, true);
}

UAudioComponent* ULDAudioSubsystem::StartMixed(LDAudioFeel::EMixTier Tier, ELDAudioCue Cue, bool bSpatial, const FVector& Location,
    float VolumeMultiplier, bool bLiveMix)
{
    if (!LDAudio::IsPlayableCue(Cue) || !CueTakes.IsValidIndex(int32(Cue))) { ReadyWorld(LDAudio::CueId(Cue)); return nullptr; }
    const int32 Take = PickTake(CueTakes[int32(Cue)], LastCueTake[int32(Cue)]);
    UAudioComponent* Playing = nullptr;
    if (Take != INDEX_NONE)
    {
        // A loop outlives the duck's window: it takes no duck at its start (the ground loops follow RefreshMix).
        const float Mix = LDAudio::CueLoops(Cue) && Tier != LDAudioFeel::EMixTier::Alarm ? 1.f : MixVolume(Tier, Cue);
        Emit(LDAudio::CueId(Cue), Take, bSpatial, Location, VolumeMultiplier * Mix, 1.f, false, &Playing,
            Tier == LDAudioFeel::EMixTier::Alarm);
        // P4 A6: a duckable charge or loop follows the duck and the crowd while it plays (a ground loop has its own gain).
        if (bLiveMix) { TrackLive(Playing, Tier, LDAudioFeel::IsBasicNoise(Cue), VolumeMultiplier, Mix); }
    }
    return Playing;
}

void ULDAudioSubsystem::StartGroundLoop(const AActor& Ground, uint8 Kind, const FVector& Centre)
{
    StopGroundLoop(Ground);
    const ELDAudioCue Cue = LDAudio::GroundLoopCue(Kind);
    if (Cue == ELDAudioCue::None) { return; }
    // The loop takes the mix's current ground gain (the alarm's duck, the crowd); RefreshMix keeps it up to date.
    if (UAudioComponent* Playing = StartMixed(LDAudioFeel::MixTierOf(Cue, true), Cue, true, Centre, 1.f, false))
    {
        Playing->SetVolumeMultiplier(GroundLoopGain);
        GroundLoops.Add(&Ground, Playing);
    }
}

void ULDAudioSubsystem::StopGroundLoop(const AActor& Ground)
{
    TWeakObjectPtr<UAudioComponent> Playing;
    if (!GroundLoops.RemoveAndCopyValue(&Ground, Playing)) { return; }
    // The component destroys itself once faded (spawned auto-destroying).
    if (UAudioComponent* Component = Playing.Get()) { Component->FadeOut(GroundFadeSeconds, 0.f); }
}

bool ULDAudioSubsystem::PlayBusPreview(ELDAudioBus Bus)
{
    switch (Bus)
    {
    case ELDAudioBus::Master:
    case ELDAudioBus::Sfx: return Play(ELDAudioCue::HitBasic);
    case ELDAudioBus::UI: return Play(ELDAudioCue::UIClick);
    default: return false;
    }
}

void ULDAudioSubsystem::SetAmbience(ELDAmbience Ambience)
{
    UAudioComponent* Current = AmbienceComponent.Get();
    if (Ambience == AmbienceBed && (Ambience == ELDAmbience::Count || (Current && Current->IsPlaying()))) { return; }
    if (Current) { Current->FadeOut(LDAudio::AmbienceFadeSec, 0.f); }
    AmbienceComponent.Reset();
    AmbienceBed = Ambience;
    const ELDAudioCue Cue = LDAudio::AmbienceCue(Ambience);
    if (Cue != ELDAudioCue::None) { AmbienceComponent = StartBed(Cue); }
}

void ULDAudioSubsystem::SetWeather(TConstArrayView<ELDAudioCue> Beds)
{
    for (auto It = WeatherBeds.CreateIterator(); It; ++It)
    {
        UAudioComponent* Playing = It.Value().Get();
        // Like the area bed, a listed bed that is not playing (its world ended, or it could not start) starts again.
        if (Beds.Contains(It.Key()) && Playing && Playing->IsPlaying()) { continue; }
        if (Playing) { Playing->FadeOut(LDAudio::AmbienceFadeSec, 0.f); }
        It.RemoveCurrent();
    }
    for (const ELDAudioCue Cue : Beds)
    {
        if (!WeatherBeds.Contains(Cue) && LDAudio::IsBedCue(Cue)) { WeatherBeds.Add(Cue, StartBed(Cue)); }
    }
}

UAudioComponent* ULDAudioSubsystem::StartBed(ELDAudioCue Cue)
{
    const FString What = LDAudio::CueId(Cue);
    if (!CueTakes.IsValidIndex(int32(Cue))) { ReadyWorld(What); return nullptr; }
    const int32 Take = PickTake(CueTakes[int32(Cue)], LastCueTake[int32(Cue)]);
    UWorld* World = Take == INDEX_NONE ? nullptr : ReadyWorld(What);
    if (!World) { return nullptr; }
    USoundWave* Sound = Takes[Take];
    const float StartSec = Sound->Duration > 0.f ? TakeRandom.FRandRange(0.f, Sound->Duration) : 0.f;
    UAudioComponent* Playing = UGameplayStatics::CreateSound2D(World, Sound, 1.f, 1.f, StartSec, ConcurrencyOf(What, false), false, true);
    if (!Playing)
    {
        UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_AMBIENCE_UNAVAILABLE %s could not start."), *What);
        return nullptr;
    }
    Playing->FadeIn(LDAudio::AmbienceFadeSec, 1.f, StartSec);
    if (bEventLog) { UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_AMBIENCE to=%s start=%.2f"), *What, StartSec); }
    return Playing;
}

void ULDAudioSubsystem::StopMusic()
{
    SetBossMusic({});
    for (UAudioComponent* Component : FadingMusic) { if (Component) { Component->Stop(); } }
    FadingMusic.Reset();
    if (MusicComponent) { MusicComponent->Stop(); }
    MusicComponent = nullptr;
    MusicTrack = ELDMusicTrack::None;
}

bool ULDAudioSubsystem::SetMusic(const FLDMusicRequest& Request)
{
    if (!Request.bDecided || Request.Track == MusicTrack) { return true; }
    const int32 Index = int32(Request.Track);
    if (Index < 0 || Index >= int32(ELDMusicTrack::Count)) { return false; }
    UWorld* World = ReadyWorld(TEXT("Music ") + LDAudio::MusicTrackId(Request.Track));
    if (!World) { return false; }
    // Outgoing components that finished fading are released; the current one starts its own fade.
    FadingMusic.RemoveAll([](const UAudioComponent* Component) { return !Component || !Component->IsPlaying(); });
    if (MusicComponent)
    {
        MusicComponent->FadeOut(LDAudio::MusicFadeOutSec, 0.f);
        FadingMusic.Add(MusicComponent);
        MusicComponent = nullptr;
    }
    const ELDMusicTrack Previous = MusicTrack;
    MusicTrack = Request.Track;
    USoundWave* Sound = Request.Track == ELDMusicTrack::None ? nullptr : MusicSounds[Index].Get();
    // Every track loops: a late start joins at the same point of its loop.
    const float StartSec = Sound && Sound->Duration > 0.f ? FMath::Fmod(Request.StartSec, Sound->Duration) : 0.f;
    if (Sound)
    {
        // Persisting across level transitions lets the menu loop carry on from the main menu into the lobby and back.
        MusicComponent = UGameplayStatics::CreateSound2D(World, Sound, BackgroundMusicGain, 1.f, StartSec, nullptr, true, false);
        if (!MusicComponent)
        {
            UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_MUSIC_UNAVAILABLE %s could not start."), *LDAudio::MusicTrackId(Request.Track));
            return false;
        }
        MusicComponent->Play(StartSec);
    }
    UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_MUSIC from=%s to=%s start=%.2f"), *LDAudio::MusicTrackId(Previous),
        *LDAudio::MusicTrackId(Request.Track), StartSec);
    return true;
}

void ULDAudioSubsystem::DuckMusic(float Db, double Seconds)
{
    if (!FMath::IsFinite(Db) || !FMath::IsFinite(Seconds) || Seconds <= 0.) { return; }
    EventDuckGain = LDAudioFeel::DbGain(FMath::Min(0.f, Db));
    EventDuckAt = FPlatformTime::Seconds();
    EventDuckSeconds = Seconds;
}

void ULDAudioSubsystem::ApplyMusicDuck(float BossGain)
{
    float Gain = FMath::Lerp(1.f, .25f, BossGain);
    if (const double Age = FPlatformTime::Seconds() - EventDuckAt; EventDuckSeconds > 0. && Age < EventDuckSeconds)
    {
        Gain *= FMath::Lerp(EventDuckGain, 1.f, float(FMath::Clamp((Age / EventDuckSeconds - .66) / .34, 0., 1.)));
    }
    if (Gain == BackgroundMusicGain) { return; }
    BackgroundMusicGain = Gain;
    if (MusicComponent) { MusicComponent->SetVolumeMultiplier(Gain); }
    for (UAudioComponent* Component : FadingMusic) { if (Component) { Component->SetVolumeMultiplier(Gain); } }
}

bool ULDAudioSubsystem::SetBossMusic(const FLDBossMusicRequest& Request)
{
    if (!FMath::IsFinite(Request.Gain) || !FMath::IsFinite(Request.StartSec) || Request.Gain < 0.f || Request.Gain > 1.f
        || Request.StartSec < 0.f || (Request.Gain > 0.f && (!Request.Generation || Request.StartedAtMs <= 0)))
    {
        UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_BOSS_REJECTED Invalid proximity music request."));
        return false;
    }
    UAudioComponent* Playing = BossMusicComponent.Get();
    const bool bSame = Request.Generation == BossMusicGeneration && Request.StartedAtMs == BossMusicStartedAtMs;
    if (Playing && (Request.Gain == 0.f || !bSame))
    {
        Playing->Stop();
        BossMusicComponent.Reset();
        Playing = nullptr;
        if (bEventLog) { UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_BOSS_STOP")); }
    }
    if (Request.Gain == 0.f)
    {
        BossMusicGeneration = 0;
        BossMusicStartedAtMs = 0;
        ApplyMusicDuck(0.f);
        return true;
    }
    if (!Playing || !Playing->IsPlaying())
    {
        ApplyMusicDuck(0.f);
        UWorld* World = ReadyWorld(TEXT("BossCombat"));
        if (!World) { return false; }
        USoundWave* Sound = MusicSounds[int32(ELDMusicTrack::BossCombat)];
        const float StartSec = FMath::Fmod(Request.StartSec, Sound->Duration);
        Playing = UGameplayStatics::SpawnSound2D(World, Sound, Request.Gain, 1.f, StartSec, nullptr, false, true);
        if (!Playing)
        {
            UE_LOG(LogLDContent, Warning, TEXT("LD_AUDIO_BOSS_UNAVAILABLE BossCombat could not start."));
            return false;
        }
        BossMusicComponent = Playing;
        BossMusicGeneration = Request.Generation;
        BossMusicStartedAtMs = Request.StartedAtMs;
        if (bEventLog)
        {
            UE_LOG(LogLDContent, Display, TEXT("LD_AUDIO_BOSS_START generation=%u since_ms=%lld start=%.3f gain=%.3f"),
                Request.Generation, Request.StartedAtMs, StartSec, Request.Gain);
        }
    }
    Playing->SetVolumeMultiplier(Request.Gain);
    ApplyMusicDuck(Request.Gain);
    return true;
}
