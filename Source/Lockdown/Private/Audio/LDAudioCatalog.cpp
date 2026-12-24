#include "Audio/LDAudioCatalog.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

namespace
{
    // Literal ids instead of reflected enum names: non-editor builds do not preserve FName casing.
    // Indexed by cue number; a retired number is a null hole.
    constexpr const TCHAR* AudioCueIds[] =
    {
        TEXT("None"), TEXT("KillNotice"), TEXT("CaptureOpened"), TEXT("CaptureStarted"), TEXT("CaptureContested"),
        TEXT("MatchVictory"), TEXT("MatchDefeat"), TEXT("MatchEndedNoWinner"), TEXT("SelfHit"), nullptr,
        nullptr, nullptr, TEXT("LevelUp"), nullptr, TEXT("SelfRespawn"),
        TEXT("UIClick"), TEXT("SelfShieldHit"), nullptr, nullptr, nullptr, TEXT("SelfShieldBreak"),
        TEXT("SelfDash"), TEXT("UIHover"), TEXT("UIPickup"), TEXT("UIInstall"), TEXT("UIReject"), TEXT("UIWorkshopOpen"),
        TEXT("UIWorkshopClose"), TEXT("UIOfferDeal"), TEXT("UIChoose"), TEXT("UIGain"), TEXT("UIAddPoint"), nullptr,
        nullptr, TEXT("SelfDealtImpact"), TEXT("SelfDealtAccent"),
        nullptr, TEXT("SelfParry"), TEXT("SelfPickup"), TEXT("UIMedalFuse"),
        TEXT("SwingLight"), TEXT("SwingFinisher"), TEXT("HitBasic"), TEXT("HitFinisher"), TEXT("HitElectric"), TEXT("HitFire"),
        TEXT("HitWater"), TEXT("HitMagic"), TEXT("CastCharge"), TEXT("CastRelease"), TEXT("SelfDealtCrit"), nullptr,
        TEXT("ReactionFog"), TEXT("ReactionConduct"), TEXT("ReactionOverload"), TEXT("ReactionMelt"), TEXT("ReactionMethane"),
        TEXT("ReactionFreeze"), TEXT("ReactionFerment"), TEXT("ReactionShatter"), TEXT("ReactionCorrode"), TEXT("ReactionFrostbite"),
        TEXT("StateBurn"), TEXT("StateWet"), TEXT("StateShock"), TEXT("StateChill"), TEXT("StateRot"), TEXT("MatchStart"), TEXT("BodyFall"),
        TEXT("GroundPuddle"), TEXT("GroundIce"), TEXT("GroundFire"), TEXT("GroundMiasma"), TEXT("GroundField"),
        TEXT("FieldStart"), TEXT("FieldEnding"), TEXT("RestStart"), TEXT("CountdownTick"), TEXT("AirdropAnnounce"), TEXT("AirdropLand"),
        TEXT("AirdropClaim"), TEXT("CampMarked"), TEXT("CampFirstClear"), TEXT("CaptureDone"), TEXT("LockerOpen"), TEXT("HotSearchNew"),
        TEXT("HotSearchSelf"), TEXT("BossAppear"), TEXT("BossDown"), TEXT("BossLeave"),
        TEXT("TurfUnlock"), TEXT("TurfCaptured"), TEXT("BadgeProduced"), TEXT("BadgePickup"), TEXT("BadgeDrop"), TEXT("DeliverStart"),
        TEXT("DeliverBreak"), TEXT("Delivered"), TEXT("MatchPoint"), TEXT("SelfAssist"),
        TEXT("MilestoneTier1"), TEXT("MilestoneTier2"), TEXT("MilestoneTier3"), TEXT("MilestoneLost"),
        TEXT("UIStash"), TEXT("UISell"), TEXT("UITradeIn"), TEXT("UIBuy"), TEXT("UIShopRefresh"), TEXT("UIUndo"), TEXT("UIWash"),
        TEXT("UISwapCard"), TEXT("UIToggleAttack"), TEXT("UIRadialOpen"), TEXT("UIRadialClose"), TEXT("UITab"), TEXT("UIReady"),
        TEXT("UIScoreboard"), TEXT("UIMenuOpen"), TEXT("UILobbyJoin"), TEXT("UILobbyLeave"),
        TEXT("HitChill"), TEXT("HitRot"), TEXT("DashOther"), TEXT("ControlApplied"), TEXT("ShieldGain"), TEXT("HealBurst"),
        TEXT("ProtectionEnd"), TEXT("UISlotReady"), TEXT("GroundPuddleStart"), TEXT("GroundPuddleStop"), TEXT("GroundIceStart"), TEXT("GroundIceStop"),
        TEXT("GroundFireStart"), TEXT("GroundFireStop"), TEXT("GroundMiasmaStart"), TEXT("GroundMiasmaStop"), TEXT("GroundFieldStart"), TEXT("GroundFieldStop"),
        TEXT("UIPointGain"), TEXT("UISlotUnlock"), TEXT("VendorUse"), TEXT("BountyClaim"), TEXT("MobAggro"), TEXT("MobDeath"),
        TEXT("MobReset"), TEXT("PickupPack"), TEXT("MilestoneTakeover"), TEXT("MilestonePickKnock"), TEXT("MilestoneShieldBreak"), TEXT("UINetDrop"),
        TEXT("WoundSplat"), TEXT("DeathSplat"), TEXT("Cleanse"), TEXT("LevelUpOther"), TEXT("CritTaken"), TEXT("SwapArrive"), TEXT("TapeCatch"),
        TEXT("FieldBite"), TEXT("BuffOn"), TEXT("DebuffOn"), TEXT("LockoutOn"), TEXT("TauntOn"), TEXT("ShardBurst"), TEXT("AreaIgnite"),
        TEXT("BagLand"), TEXT("DropLand"), TEXT("FlyerArmed"), TEXT("FlightPass"), TEXT("PropBlast"), TEXT("PropSparks"), TEXT("HydrantBurst"),
        TEXT("PropBreak"), TEXT("ObjectiveAnnounced"), TEXT("Footstep"), TEXT("UINetBack"),
        TEXT("RuneSpeed"), TEXT("RuneArcane"), TEXT("RuneStealth"), TEXT("RuneShield"), TEXT("RuneDamage"), TEXT("UIRecipe"),
        TEXT("DailyReveal"), TEXT("BossTell"), TEXT("MilestonePickStack"), TEXT("TurfSprayLoop"), TEXT("TurfPaused"),
        TEXT("AmbienceStreet"), TEXT("AmbienceCoast"), TEXT("AmbienceMountain"), TEXT("AmbienceSchool"),
        TEXT("CarrierPing"), TEXT("WeatherRain"), TEXT("WeatherCold"), TEXT("WeatherTyphoon"), TEXT("WeatherHeat"),
        TEXT("ShieldLoop"), TEXT("FrostTick"), TEXT("SelfKill"), TEXT("LowHealthHeart"),
        TEXT("BrawlReveal"), TEXT("BrawlFinalIntro"), TEXT("BrawlBell"), TEXT("BrawlScoreFor"), TEXT("BrawlScoreAgainst"),
        TEXT("BrawlDuelWon"), TEXT("BrawlDuelLost"), TEXT("BrawlChampion"), TEXT("BrawlCrowned")
    };
    static_assert(UE_ARRAY_COUNT(AudioCueIds) == int32(ELDAudioCue::Count), "Every cue number needs exactly one stable id or a retired hole.");

    constexpr int32 AudioRetiredIds()
    {
        int32 Holes = 0;
        for (const TCHAR* Id : AudioCueIds) { Holes += Id == nullptr; }
        return Holes;
    }
    static_assert(AudioRetiredIds() == LDAudio::RetiredCueCount, "RetiredCueCount must match the retired holes.");

    const TCHAR* AudioCueIdAt(int32 Index) { return Index >= 0 && Index < int32(ELDAudioCue::Count) ? AudioCueIds[Index] : nullptr; }

    constexpr const TCHAR* MusicTrackIds[] = { TEXT("None"), TEXT("Menu"), TEXT("Farm"), TEXT("Escalation"), TEXT("Rest"),
        TEXT("Final"), TEXT("Farm1"), TEXT("Farm2"), TEXT("Farm3"), TEXT("BossCombat") };
    static_assert(UE_ARRAY_COUNT(MusicTrackIds) == int32(ELDMusicTrack::Count), "Every music track needs exactly one stable id.");

    constexpr const TCHAR* SkillVoiceIds[] = { TEXT("None"), TEXT("Self"), TEXT("Unit"), TEXT("Flight"), TEXT("Landing"), TEXT("Fire"),
        TEXT("Water"), TEXT("Electric"), TEXT("Chill"), TEXT("Rot"), TEXT("Heavy") };
    static_assert(UE_ARRAY_COUNT(SkillVoiceIds) == int32(ELDSkillVoice::Count), "Every skill voice needs exactly one stable id.");

    constexpr const TCHAR* BusIds[] = { TEXT("Master"), TEXT("Music"), TEXT("Sfx"), TEXT("UI"), TEXT("Ambience") };
    static_assert(UE_ARRAY_COUNT(BusIds) == LDAudio::BusCount, "Every bus needs exactly one stable id.");

    // A non-spatial take on Class with a finite duration: short for a sound, up to two minutes for an ambience bed's loop.
    bool CheckTake(const USoundWave* Sound, const USoundClass* Class, const FString& What, FString& Error, bool bLoop = false,
        float MaxSec = 30.f)
    {
        if (!Sound) { Error = What + TEXT(" has no sound."); return false; }
        if (Sound->SoundClassObject != Class)
        { Error = FString::Printf(TEXT("%s (%s) is not routed to %s."), *What, *Sound->GetPathName(), *GetNameSafe(Class)); return false; }
        if (Sound->bLooping != bLoop || Sound->AttenuationSettings)
        { Error = FString::Printf(TEXT("%s (%s) must be a %s sound without its own attenuation."), *What, *Sound->GetPathName(), bLoop ? TEXT("looping") : TEXT("one-shot")); return false; }
        if (!(Sound->Duration > 0.f) || Sound->Duration > MaxSec)
        { Error = FString::Printf(TEXT("%s (%s) has no short finite audio duration (%.3f s)."), *What, *Sound->GetPathName(), Sound->Duration); return false; }
        return true;
    }
}

FString LDAudio::BusId(ELDAudioBus Bus)
{
    const int32 Index = int32(Bus);
    return Index >= 0 && Index < LDAudio::BusCount ? FString(BusIds[Index]) : FString::Printf(TEXT("Bus%d"), Index);
}

bool LDAudio::ParseBusId(const FString& Id, ELDAudioBus& Out)
{
    for (int32 Index = 0; Index < LDAudio::BusCount; ++Index)
    {
        if (Id.Equals(BusIds[Index], ESearchCase::CaseSensitive)) { Out = ELDAudioBus(Index); return true; }
    }
    Out = ELDAudioBus::Master;
    return false;
}

ELDAudioBus ULDAudioCatalog::BusOf(ELDAudioCue Cue)
{
    if (LDAudio::IsBedCue(Cue)) { return ELDAudioBus::Ambience; }
    return LDAudio::CueId(Cue).StartsWith(TEXT("UI"), ESearchCase::CaseSensitive) ? ELDAudioBus::UI : ELDAudioBus::Sfx;
}

FString LDAudio::MusicTrackId(ELDMusicTrack Track)
{
    const int32 Index = int32(Track);
    return Index >= 0 && Index < int32(ELDMusicTrack::Count) ? FString(MusicTrackIds[Index]) : FString::Printf(TEXT("Track%d"), Index);
}

bool LDAudio::ParseMusicTrackId(const FString& Id, ELDMusicTrack& Out)
{
    for (int32 Index = 1; Index < int32(ELDMusicTrack::Count); ++Index)
    {
        if (Id.Equals(MusicTrackIds[Index], ESearchCase::CaseSensitive)) { Out = ELDMusicTrack(Index); return true; }
    }
    Out = ELDMusicTrack::None;
    return false;
}

FString LDAudio::SkillVoiceId(ELDSkillVoice Voice)
{
    const int32 Index = int32(Voice);
    return Index >= 0 && Index < int32(ELDSkillVoice::Count) ? FString(SkillVoiceIds[Index]) : FString::Printf(TEXT("Voice%d"), Index);
}

bool LDAudio::ParseSkillVoiceId(const FString& Id, ELDSkillVoice& Out)
{
    for (int32 Index = 1; Index < int32(ELDSkillVoice::Count); ++Index)
    {
        if (Id.Equals(SkillVoiceIds[Index], ESearchCase::CaseSensitive)) { Out = ELDSkillVoice(Index); return true; }
    }
    Out = ELDSkillVoice::None;
    return false;
}

bool LDAudio::MusicTrackLoops(ELDMusicTrack Track)
{
    return Track != ELDMusicTrack::None && Track < ELDMusicTrack::Count;
}

bool LDAudio::CueLoops(ELDAudioCue Cue)
{
    return (Cue >= ELDAudioCue::GroundPuddle && Cue <= ELDAudioCue::GroundField) || Cue == ELDAudioCue::TurfSprayLoop || Cue == ELDAudioCue::ShieldLoop
        || IsBedCue(Cue);
}

bool LDAudio::IsBedCue(ELDAudioCue Cue)
{
    return (Cue >= ELDAudioCue::AmbienceStreet && Cue <= ELDAudioCue::AmbienceSchool)
        || (Cue >= ELDAudioCue::WeatherRain && Cue <= ELDAudioCue::WeatherHeat);
}

bool LDAudio::CuePitchJitters(ELDAudioCue Cue)
{
    return Cue == ELDAudioCue::UIHover || Cue == ELDAudioCue::UIClick || Cue == ELDAudioCue::UITab || Cue == ELDAudioCue::UIChoose
        || Cue == ELDAudioCue::UIInstall || Cue == ELDAudioCue::UIGain || Cue == ELDAudioCue::UISlotReady || Cue == ELDAudioCue::UIPointGain;
}

ELDAudioCue LDAudio::GroundLoopCue(uint8 Kind)
{
    // ELDGroundStateKind: 1 Puddle, 2 Ice, 3 Fire, 4 Miasma, 5 Field.
    return Kind >= 1 && Kind <= 5 ? ELDAudioCue(uint8(ELDAudioCue::GroundPuddle) + Kind - 1) : ELDAudioCue::None;
}

ELDAudioCue LDAudio::RuneCue(uint8 Kind)
{
    // ELDFieldPickupKind: 0 Recovery, then 1 Speed, 2 Arcane, 3 Stealth, 4 Shield, 5 Damage.
    return Kind >= 1 && Kind <= 5 ? ELDAudioCue(uint8(ELDAudioCue::RuneSpeed) + Kind - 1) : ELDAudioCue::None;
}

ELDAudioCue LDAudio::AmbienceCue(ELDAmbience Ambience)
{
    return Ambience < ELDAmbience::Count ? ELDAudioCue(uint8(ELDAudioCue::AmbienceStreet) + uint8(Ambience)) : ELDAudioCue::None;
}

ELDAudioCue LDAudio::GroundEdgeCue(uint8 Kind, bool bStart)
{
    return Kind >= 1 && Kind <= 5 ? ELDAudioCue(uint8(ELDAudioCue::GroundPuddleStart) + 2 * (Kind - 1) + (bStart ? 0 : 1)) : ELDAudioCue::None;
}

bool LDAudio::IsPlayableCue(ELDAudioCue Cue)
{
    return Cue > ELDAudioCue::None && AudioCueIdAt(int32(Cue)) != nullptr;
}

ELDAudioCue LDAudio::PlayableCue(int32 Index)
{
    for (int32 Value = 1; Index >= 0 && Value < int32(ELDAudioCue::Count); ++Value)
    {
        if (AudioCueIds[Value] && Index-- == 0) { return ELDAudioCue(Value); }
    }
    return ELDAudioCue::None;
}

FString LDAudio::CueId(ELDAudioCue Cue)
{
    const int32 Index = int32(Cue);
    const TCHAR* Id = AudioCueIdAt(Index);
    return Id ? FString(Id) : FString::Printf(TEXT("Cue%d"), Index);
}

bool LDAudio::ParseCueId(const FString& Id, ELDAudioCue& Out)
{
    for (int32 Index = 1; Index < int32(ELDAudioCue::Count); ++Index)
    {
        if (AudioCueIds[Index] && Id.Equals(AudioCueIds[Index], ESearchCase::CaseSensitive)) { Out = ELDAudioCue(Index); return true; }
    }
    Out = ELDAudioCue::None;
    return false;
}

bool ULDAudioCatalog::Resolve(FResolved& Out, FString& Error) const
{
    Out = FResolved();
    Out.Cues.SetNum(int32(ELDAudioCue::Count));
    Out.Music.SetNumZeroed(int32(ELDMusicTrack::Count));
    Out.Skills.SetNum(256);
    Out.SkillHits.SetNum(256);
    if (!MasterClass || !UserMix || !MusicClass || !SfxClass || !UIClass || !AmbienceClass)
    {
        Error = TEXT("The master, music, SFX, UI or ambience SoundClass or the user SoundMix is missing.");
        return false;
    }
    // A bus volume multiplies the master volume only while its class is a direct child of the master class.
    const USoundClass* const Children[] = { MusicClass.Get(), SfxClass.Get(), UIClass.Get(), AmbienceClass.Get() };
    for (const USoundClass* Child : Children)
    {
        if (Child == MasterClass || Child->ParentClass != MasterClass || !MasterClass->ChildClasses.Contains(Child))
        {
            Error = FString::Printf(TEXT("The %s SoundClass is not a child of the master SoundClass."), *GetNameSafe(Child));
            return false;
        }
    }
    for (int32 A = 0; A < UE_ARRAY_COUNT(Children); ++A)
    {
        for (int32 B = A + 1; B < UE_ARRAY_COUNT(Children); ++B)
        {
            if (Children[A] == Children[B])
            {
                Error = TEXT("The music, SFX, UI and ambience buses must be four distinct SoundClasses.");
                return false;
            }
        }
    }
    Out.Buses[int32(ELDAudioBus::Master)] = MasterClass;
    Out.Buses[int32(ELDAudioBus::Music)] = MusicClass;
    Out.Buses[int32(ELDAudioBus::Sfx)] = SfxClass;
    Out.Buses[int32(ELDAudioBus::UI)] = UIClass;
    Out.Buses[int32(ELDAudioBus::Ambience)] = AmbienceClass;
    if (Cues.Num() != LDAudio::CueCount)
    {
        Error = FString::Printf(TEXT("Expected %d cue entries, found %d."), LDAudio::CueCount, Cues.Num());
        return false;
    }
    for (int32 Index = 0; Index < Cues.Num(); ++Index)
    {
        const FLDAudioCueEntry& Entry = Cues[Index];
        const ELDAudioCue Expected = LDAudio::PlayableCue(Index);
        const FString Id = LDAudio::CueId(Expected);
        if (Entry.Cue != Expected)
        { Error = FString::Printf(TEXT("Entry %d is %s, expected %s."), Index, *LDAudio::CueId(Entry.Cue), *Id); return false; }
        const USoundClass* Class = Out.Buses[int32(BusOf(Expected))];
        const float MaxSec = BusOf(Expected) == ELDAudioBus::Ambience ? 120.f : 30.f;
        TArray<USoundWave*>& Takes = Out.Cues[int32(Expected)];
        if (!CheckTake(Entry.Sound, Class, TEXT("Cue ") + Id, Error, LDAudio::CueLoops(Expected), MaxSec)) { return false; }
        Takes.Add(Entry.Sound);
        for (const TObjectPtr<USoundWave>& Variant : Entry.Variants)
        {
            if (!CheckTake(Variant, Class, TEXT("A take of cue ") + Id, Error, LDAudio::CueLoops(Expected), MaxSec)) { return false; }
            Takes.Add(Variant);
        }
    }
    const auto Keyed = [&](const TArray<FLDAudioKeyedEntry>& Table, TArray<TArray<USoundWave*>>& Into, const TCHAR* Kind)
    {
        int32 PreviousKey = -1;
        for (const FLDAudioKeyedEntry& Entry : Table)
        {
            const FString What = FString::Printf(TEXT("%s %d"), Kind, Entry.Key);
            if (int32(Entry.Key) <= PreviousKey || Entry.Sounds.IsEmpty())
            { Error = What + TEXT(" is out of ascending order, repeated or has no take."); return false; }
            PreviousKey = Entry.Key;
            for (const TObjectPtr<USoundWave>& Take : Entry.Sounds)
            {
                if (!CheckTake(Take, SfxClass, What, Error)) { return false; }
                Into[Entry.Key].Add(Take);
            }
        }
        return true;
    };
    if (!Keyed(SkillReleases, Out.Skills, TEXT("Skill release")) || !Keyed(SkillHits, Out.SkillHits, TEXT("Skill hit"))) { return false; }
    if (Music.Num() != LDAudio::MusicTrackCount)
    {
        Error = FString::Printf(TEXT("Expected %d music tracks, found %d."), LDAudio::MusicTrackCount, Music.Num());
        return false;
    }
    for (int32 Index = 0; Index < Music.Num(); ++Index)
    {
        const FLDMusicTrackEntry& Entry = Music[Index];
        const ELDMusicTrack Expected = ELDMusicTrack(Index + 1);
        const FString Id = LDAudio::MusicTrackId(Expected);
        if (Entry.Track != Expected)
        { Error = FString::Printf(TEXT("Music entry %d is %s, expected %s."), Index, *LDAudio::MusicTrackId(Entry.Track), *Id); return false; }
        const USoundWave* Sound = Entry.Sound;
        if (!Sound) { Error = FString::Printf(TEXT("Music track %s has no sound."), *Id); return false; }
        if (Sound->SoundClassObject != MusicClass)
        { Error = FString::Printf(TEXT("Music track %s (%s) is not routed to the music SoundClass."), *Id, *Sound->GetPathName()); return false; }
        if (Sound->bLooping != LDAudio::MusicTrackLoops(Expected) || Sound->AttenuationSettings)
        {
            Error = FString::Printf(TEXT("Music track %s (%s) must be a non-spatial %s sound."), *Id, *Sound->GetPathName(),
                LDAudio::MusicTrackLoops(Expected) ? TEXT("looping") : TEXT("one-shot"));
            return false;
        }
        // The wave's own length, not the looping play duration; a track is minutes long, never hours.
        if (!(Sound->Duration > 0.f) || Sound->Duration > 3600.f)
        { Error = FString::Printf(TEXT("Music track %s (%s) has no finite audio duration (%.3f s)."), *Id, *Sound->GetPathName(), Sound->Duration); return false; }
        Out.Music[int32(Expected)] = const_cast<USoundWave*>(Sound);
    }
    Error.Reset();
    return true;
}
