#include "Audio/LDAudioCueTracker.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Vision/LDViewTypes.h"
#include "Development/LDDemoContentIds.h"

void LDAudio::AddUnique(TArray<ELDAudioCue>& Out, ELDAudioCue Cue)
{
    if (IsPlayableCue(Cue) && !Out.Contains(Cue)) { Out.Add(Cue); }
}

void FLDAudioCueTracker::Observe(const FLDAudioFrame& Frame, TArray<ELDAudioCue>& Out)
{
    ObservePublic(Frame, Out);
    ObserveOwn(Frame, Out);
}

void FLDAudioCueTracker::CaptureCue(const FLDAudioFrame& Frame, ELDAudioCue Cue, TArray<ELDAudioCue>& Out)
{
    if (Frame.LocalSeconds - LastCaptureCueAt < CaptureRepeatSeconds) { return; }
    LDAudio::AddUnique(Out, Cue);
    LastCaptureCueAt = Frame.LocalSeconds;
}

void FLDAudioCueTracker::ObservePublic(const FLDAudioFrame& Frame, TArray<ELDAudioCue>& Out)
{
    const FLDPublicMatchView* Public = Frame.Public;
    if (!Public || Public->Generation == 0) { return; }
    // A match seen for the first time only primes: transitions before this sample are never replayed.
    if (Public->Generation == PublicGeneration)
    {
        ObserveFlow(*Public, Out);
        ObserveFieldEvents(Frame, *Public, Out);
        ObserveTurfRush(Frame, *Public, Out);
    }
    PublicGeneration = Public->Generation;
    Remember(*Public);
    ObserveClock(Frame, *Public, Out);

    const FLDKillFeedView* Feed = Frame.KillFeed;
    if (Feed && Feed->Generation != 0 && Feed->Generation == Public->Generation)
    {
        if (Feed->Generation != KillGeneration) { KillGeneration = Feed->Generation; KillSerial = 0; }
        uint64 Newest = KillSerial;
        bool bFresh = false;
        bool bAssist = false;
        bool bBounty = false;
        for (const FLDKillNotice& Notice : Feed->Notices)
        {
            if (Notice.Serial <= KillSerial) { continue; }
            Newest = FMath::Max(Newest, Notice.Serial);
            // Same freshness rule as the kill banner. Every death sounds for everyone wherever it happened, the player's own
            // kill and death included: it is the only kill sound.
            const bool bCurrent = !Frame.bClock || Frame.NowMs - Notice.OccurredAtMs <= KillNoticeFreshMs;
            const bool bOwnDeath = Frame.Self.IsValid() && Notice.Victim == Frame.Self;
            bFresh |= bCurrent;
            bAssist |= bCurrent && !bOwnDeath && Frame.Self.IsValid() && Notice.Assisters.Contains(Frame.Self);
            // The hot-search leader taken down by a contender claims its bounty (the kill feed's 终结悬赏 line).
            bBounty |= bCurrent && Notice.Cause == ELDKillCause::Contender && Notice.Killer.IsValid()
                && Notice.CreatureName == TEXT("leader_bounty");
        }
        KillSerial = Newest;
        if (bFresh && !Frame.bBrawl) { LDAudio::AddUnique(Out, ELDAudioCue::KillNotice); }
        if (bAssist) { LDAudio::AddUnique(Out, ELDAudioCue::SelfAssist); }
        if (bBounty) { LDAudio::AddUnique(Out, ELDAudioCue::BountyClaim); }
    }

    const FLDResultView* Result = Frame.Result;
    if (Result && Result->Generation == Public->Generation && Result->ResultId.IsValid()
        && Result->ResultId == Public->ResultId && Result->ResultId != ResultId)
    {
        const bool bHasWinner = Result->Winner.IsValid();
        // Victory or defeat needs the own identity; wait for the owner projection rather than guessing.
        if (bHasWinner && !Frame.Self.IsValid()) { return; }
        ResultId = Result->ResultId;
        if (Frame.bClock && Frame.NowMs - Result->EndedAtMs > ResultFreshMs) { return; }
        if (Frame.bBrawl) { return; }
        LDAudio::AddUnique(Out, !bHasWinner ? ELDAudioCue::MatchEndedNoWinner
            : Result->Winner == Frame.Self ? ELDAudioCue::MatchVictory : ELDAudioCue::MatchDefeat);
    }
}

void FLDAudioCueTracker::ObserveFlow(const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out) const
{
    const FLDTimelineView& Now = Public.Timeline;
    const FLDTimelineView& Was = TimelineSeen;
    if (Now.Stage == ELDMatchStage::Rest && (Was.Stage != ELDMatchStage::Rest || Was.RestIndex != Now.RestIndex))
    {
        LDAudio::AddUnique(Out, ELDAudioCue::RestStart);
    }
    // The first field segment starting is the match start; later segments and the final field have their own cue.
    if (Now.Stage == ELDMatchStage::Field && (Was.Stage != ELDMatchStage::Field || Was.FieldSegment != Now.FieldSegment))
    {
        LDAudio::AddUnique(Out, Now.FieldSegment == 0 ? ELDAudioCue::MatchStart : ELDAudioCue::FieldStart);
    }
    if (Now.Stage == ELDMatchStage::FinalField && Was.Stage != ELDMatchStage::FinalField)
    {
        LDAudio::AddUnique(Out, ELDAudioCue::FieldStart);
    }
}

void FLDAudioCueTracker::ObserveFieldEvents(const FLDAudioFrame& Frame, const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out)
{
    // The airdrop: a new serial is a new announcement; later phases of the same drop sound once each.
    const FLDAirdropView& Drop = Public.Airdrop;
    if (Drop.Serial != 0)
    {
        const bool bNew = Drop.Serial != AirdropSeen.Serial;
        if (bNew || Drop.Phase != AirdropSeen.Phase)
        {
            if (Drop.Phase == ELDAirdropPhase::Announced && bNew) { LDAudio::AddUnique(Out, ELDAudioCue::AirdropAnnounce); }
            else if (Drop.Phase == ELDAirdropPhase::Landed) { LDAudio::AddUnique(Out, ELDAudioCue::AirdropLand); }
            else if (Drop.Phase == ELDAirdropPhase::Claimed) { LDAudio::AddUnique(Out, ELDAudioCue::AirdropClaim); }
        }
    }

    // Camp markers by segment and camp: a newly revealed marker and the first clear of a revealed one.
    for (const FLDFieldMarkerView& Marker : Public.Markers)
    {
        const FLDFieldMarkerView* Was = MarkersSeen.FindByPredicate([&Marker](const FLDFieldMarkerView& Seen)
            { return Seen.Segment == Marker.Segment && Seen.CampId == Marker.CampId; });
        if (Marker.Phase == ELDFieldMarkerPhase::Revealed && (!Was || Was->Phase != ELDFieldMarkerPhase::Revealed))
        { LDAudio::AddUnique(Out, ELDAudioCue::CampMarked); }
        else if (Marker.Phase == ELDFieldMarkerPhase::Claimed && Was && Was->Phase == ELDFieldMarkerPhase::Revealed)
        { LDAudio::AddUnique(Out, ELDAudioCue::CampFirstClear); }
    }

    // The mid-field objectives (F1's two flags, the arena, the F3 escort), each row by its serial and slot: opening, a new
    // sole sprayer or carrier, a contest (a held dock read) and the win.
    for (const FLDObjectiveView& Objective : Public.Objectives)
    {
        if (Objective.Serial == 0) { continue; }
        const FLDObjectiveView* Seen = ObjectivesSeen.FindByPredicate([&Objective](const FLDObjectiveView& Row)
            { return Row.Serial == Objective.Serial && Row.Slot == Objective.Slot; });
        const FLDObjectiveView Was = Seen ? *Seen : FLDObjectiveView();
        const bool bSame = Seen != nullptr;
        const bool bWasOpen = bSame && Was.Phase == ELDObjectivePhase::Open;
        if (Objective.Phase == ELDObjectivePhase::Announced && (!bSame || Was.Phase != ELDObjectivePhase::Announced))
        { LDAudio::AddUnique(Out, ELDAudioCue::ObjectiveAnnounced); }
        else if (Objective.Phase == ELDObjectivePhase::Open && !bWasOpen) { LDAudio::AddUnique(Out, ELDAudioCue::CaptureOpened); }
        else if (Objective.Phase == ELDObjectivePhase::Won && (!bSame || Was.Phase != ELDObjectivePhase::Won))
        { LDAudio::AddUnique(Out, ELDAudioCue::CaptureDone); }
        else if (Objective.Phase == ELDObjectivePhase::Open)
        {
            const FGuid& Holder = Objective.Kind == ELDObjectiveKind::Escort ? Objective.Carrier : Objective.Sprayer;
            const FGuid& HolderWas = Objective.Kind == ELDObjectiveKind::Escort ? Was.Carrier : Was.Sprayer;
            if (Objective.bContested && !Was.bContested) { CaptureCue(Frame, ELDAudioCue::CaptureContested, Out); }
            else if (!Objective.bContested && Holder.IsValid() && Holder != HolderWas) { CaptureCue(Frame, ELDAudioCue::CaptureStarted, Out); }
            // Phase 2F: the box carrier's sonar pulse sounds like the final's (P3-C: apart from the contest chain, never swallowed).
            if (Objective.Kind == ELDObjectiveKind::Escort && Holder.IsValid() && Holder == HolderWas && Was.Ping.PulseAtMs > 0
                && Objective.Ping.PulseAtMs != Was.Ping.PulseAtMs && !Objective.Ping.bLive)
            {
                LDAudio::AddUnique(Out, ELDAudioCue::CarrierPing);
            }
        }
    }

    // A delivery locker that was being held and is gone was opened (an unheld one that leaves simply expired).
    for (const FLDLockerView& Was : LockersSeen)
    {
        if (Was.bChanneling && !Public.Lockers.ContainsByPredicate([&Was](const FLDLockerView& Now) { return Now.AnchorId == Was.AnchorId; }))
        { LDAudio::AddUnique(Out, ELDAudioCue::LockerOpen); }
    }
    // Phase 2B 冷区肥柜: the F2 cold-zone locker coming out is a public high-value target; it reuses the camp marker's reveal
    // sting (no sound of its own).
    const auto IsCold = [](const FLDLockerView& Locker) { return Locker.bCold; };
    if (Public.Lockers.ContainsByPredicate(IsCold) && !LockersSeen.ContainsByPredicate(IsCold))
    { LDAudio::AddUnique(Out, ELDAudioCue::CampMarked); }

    // 上热搜: a newly named leader; the player hears his own naming apart from another's.
    const FGuid& Leader = Public.Leader.Leader;
    if (Leader.IsValid() && Leader != LeaderSeen)
    {
        LDAudio::AddUnique(Out, Frame.Self.IsValid() && Leader == Frame.Self ? ELDAudioCue::HotSearchSelf : ELDAudioCue::HotSearchNew);
    }

    // 画饼老板: appearing, killed, leaving.
    if (Public.Boss.Phase != BossSeen)
    {
        if (Public.Boss.Phase == ELDBossPhase::Alive) { LDAudio::AddUnique(Out, ELDAudioCue::BossAppear); }
        else if (Public.Boss.Phase == ELDBossPhase::Down) { LDAudio::AddUnique(Out, ELDAudioCue::BossDown); }
        else if (Public.Boss.Phase == ELDBossPhase::Left) { LDAudio::AddUnique(Out, ELDAudioCue::BossLeave); }
    }
}

void FLDAudioCueTracker::ObserveTurfRush(const FLDAudioFrame& Frame, const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out)
{
    // The turf opening, at the final's start and again for each wave after the emblem left.
    const auto IsOpen = [](ELDCircleState State) { return State == ELDCircleState::Empty || State == ELDCircleState::Spraying; };
    if (IsOpen(Public.CircleState) && !IsOpen(CircleSeen)) { LDAudio::AddUnique(Out, ELDAudioCue::TurfUnlock); }
    // Sprays run in parallel: the first running one is a start, a second joining is a contest. A spray held by a zone
    // does not count, and the closing full spray sounds as the mint below.
    const auto Running = [](const TArray<FLDSprayView>& Sprays)
    {
        int32 Count = 0;
        for (const FLDSprayView& Spray : Sprays) { Count += Spray.bRunning ? 1 : 0; }
        return Count;
    };
    const int32 RunningNow = Public.CircleState == ELDCircleState::Spraying ? Running(Public.Sprays) : 0;
    const int32 RunningWas = CircleSeen == ELDCircleState::Spraying ? Running(SpraysSeen) : 0;
    if (RunningNow >= 2 && RunningWas < 2) { CaptureCue(Frame, ELDAudioCue::CaptureContested, Out); }
    else if (RunningNow == 1 && RunningWas == 0) { CaptureCue(Frame, ELDAudioCue::CaptureStarted, Out); }

    // An emblem reaching a carrier who is one delivery from the win is the match point; any other is a mint or a pickup.
    const auto ScoreOf = [&Public](const FGuid& Contender)
    {
        const FLDTurfScoreView* Row = Public.Scores.FindByPredicate([&Contender](const FLDTurfScoreView& S) { return S.Contender == Contender; });
        return Row ? Row->Score : 0;
    };
    const auto Reached = [&](const FGuid& Carrier, ELDAudioCue Otherwise)
    {
        const int32 Win = Public.Showdown.WinScore;
        LDAudio::AddUnique(Out, Win > 0 && ScoreOf(Carrier) + 1 >= Win ? ELDAudioCue::MatchPoint : Otherwise);
    };
    for (const FLDEmblemView& Emblem : Public.Emblems)
    {
        const FLDEmblemView* Was = EmblemsSeen.FindByPredicate([&Emblem](const FLDEmblemView& Seen) { return Seen.Serial == Emblem.Serial; });
        if (!Was)
        {
            // A full spray closes the turf and mints the emblem straight into the sprayer's hand.
            LDAudio::AddUnique(Out, ELDAudioCue::TurfCaptured);
            if (Emblem.Carrier.IsValid()) { Reached(Emblem.Carrier, ELDAudioCue::BadgeProduced); }
            else { LDAudio::AddUnique(Out, ELDAudioCue::BadgeProduced); }
            continue;
        }
        if (Emblem.Carrier.IsValid() && Emblem.Carrier != Was->Carrier) { Reached(Emblem.Carrier, ELDAudioCue::BadgePickup); }
        else if (!Emblem.Carrier.IsValid() && Was->Carrier.IsValid()) { LDAudio::AddUnique(Out, ELDAudioCue::BadgeDrop); }
        else if (Emblem.Carrier.IsValid())
        {
            // Phase 2F: the read's rising charge whistle as it starts, an icy brake the instant it is held (a rival or a 画地为牢
            // zone; resuming is silent) and a crisp shatter when it breaks (D0: leaving the gate or an unheld stun).
            const bool bChannel = Emblem.DeliverDueAtMs > 0 || Emblem.bDeliverHeld;
            const bool bWasChannel = Was->DeliverDueAtMs > 0 || Was->bDeliverHeld;
            if (bChannel && !bWasChannel) { LDAudio::AddUnique(Out, ELDAudioCue::DeliverStart); }
            else if (!bChannel && bWasChannel) { LDAudio::AddUnique(Out, ELDAudioCue::ReactionShatter); }
            else if (bChannel && Emblem.bDeliverHeld && !Was->bDeliverHeld) { LDAudio::AddUnique(Out, ELDAudioCue::GroundIceStart); }
            // 声呐脉冲: the "滴—" of each pulse that publishes the carrier's place (a live marker has no pulse to tell). P3-C: apart
            // from the read's chain, so a pulse landing on the frame a read starts or breaks still sounds.
            if (Emblem.Ping.PulseAtMs != Was->Ping.PulseAtMs && Was->Ping.PulseAtMs > 0 && !Emblem.Ping.bLive)
            {
                LDAudio::AddUnique(Out, ELDAudioCue::CarrierPing);
            }
        }
    }
    for (const FLDTurfScoreView& Row : Public.Scores)
    {
        const FLDTurfScoreView* Was = ScoresSeen.FindByPredicate([&Row](const FLDTurfScoreView& S) { return S.Contender == Row.Contender; });
        // Only a rise over a score already seen: the score rows arriving with the final field are not deliveries.
        if (Was && Row.Score > Was->Score) { LDAudio::AddUnique(Out, ELDAudioCue::Delivered); }
    }
}

void FLDAudioCueTracker::ObserveClock(const FLDAudioFrame& Frame, const FLDPublicMatchView& Public, TArray<ELDAudioCue>& Out)
{
    // Clock warnings sound when the shared clock crosses their instant between two samples of the same match, so a
    // first sample never replays one and they do not depend on replication changes.
    if (ClockGeneration != Public.Generation || !Frame.bClock || ClockSeenAtMs < 0)
    {
        ClockGeneration = Public.Generation;
        ClockSeenAtMs = Frame.bClock ? Frame.NowMs : -1;
        return;
    }
    const auto Crossed = [this, &Frame](int64 At) { return ClockSeenAtMs < At && Frame.NowMs >= At; };
    const FLDTimelineView& Timeline = Public.Timeline;
    // The end of the field stage under way: a timed segment's or the final field's; none otherwise.
    int64 FieldEndsAtMs = 0;
    if (Public.Phase == ELDMatchPhase::Development && Timeline.Stage == ELDMatchStage::Field
        && Timeline.StepEndsAtMs > 0 && Timeline.StepEndsAtMs < MAX_int64)
    { FieldEndsAtMs = Timeline.StepEndsAtMs; }
    if (Public.Phase == ELDMatchPhase::CaptureOpen && Public.Showdown.bStarted) { FieldEndsAtMs = Public.Showdown.EndsAtMs; }
    if (FieldEndsAtMs > 0)
    {
        if (Crossed(FieldEndsAtMs - EndingWarnMs)) { LDAudio::AddUnique(Out, ELDAudioCue::FieldEnding); }
        for (int32 Second = 1; Second <= FieldCountdownTicks; ++Second)
        {
            if (Crossed(FieldEndsAtMs - Second * 1000)) { LDAudio::AddUnique(Out, ELDAudioCue::CountdownTick); }
        }
    }
    if (Timeline.Stage == ELDMatchStage::Rest && Timeline.Step == ELDRestStep::Return && !Timeline.bCountdownPaused)
    {
        for (int32 Second = 1; Second <= CountdownTicks; ++Second)
        {
            if (Crossed(Timeline.StepEndsAtMs - Second * 1000)) { LDAudio::AddUnique(Out, ELDAudioCue::CountdownTick); }
        }
    }
    ClockSeenAtMs = FMath::Max(ClockSeenAtMs, Frame.NowMs);
}

void FLDAudioCueTracker::Remember(const FLDPublicMatchView& Public)
{
    TimelineSeen = Public.Timeline;
    AirdropSeen = Public.Airdrop;
    MarkersSeen = Public.Markers;
    ObjectivesSeen = Public.Objectives;
    LockersSeen = Public.Lockers;
    LeaderSeen = Public.Leader.Leader;
    BossSeen = Public.Boss.Phase;
    CircleSeen = Public.CircleState;
    SpraysSeen = Public.Sprays;
    EmblemsSeen = Public.Emblems;
    ScoresSeen = Public.Scores;
}

bool FLDAudioCueTracker::IsProtected(const FLDCombatOwnerView& Combat)
{
    return Combat.Statuses.ContainsByPredicate([](const FLDCombatStatusView& Status)
    { return Status.StatusId == uint8(ELDDemoStatusId::RespawnProtection); });
}

void FLDAudioCueTracker::ObserveOwn(const FLDAudioFrame& Frame, TArray<ELDAudioCue>& Out)
{
    if (Frame.OwnMatch == 0 || Frame.OwnLife == 0) { return; }
    if (Frame.OwnMatch == LifeMatch && Frame.OwnLife < LifeNumber) { return; }
    if (Frame.OwnMatch != LifeMatch)
    {
        LifeMatch = Frame.OwnMatch;
        LifeNumber = Frame.OwnLife;
    }
    else if (Frame.OwnLife >= LifeNumber)
    {
        // The own death has no sound of its own (KillNotice); a new life coming back does.
        if (Frame.OwnLife > LifeNumber && Frame.OwnLifePhase == ELDLifePhase::Alive && !Frame.bBrawl)
        { LDAudio::AddUnique(Out, ELDAudioCue::SelfRespawn); }
        LifeNumber = Frame.OwnLife;
    }

    const FLDCombatOwnerView* Combat = Frame.OwnCombat;
    if (Combat && Combat->bHasBody && Combat->Generation == Frame.OwnMatch && Combat->Life == Frame.OwnLife)
    {
        if (Combat->Generation != HitMatch || Combat->Life != HitLife)
        {
            HitMatch = Combat->Generation;
            HitLife = Combat->Life;
            HitRevision = Combat->Revision;
            HitHPP2 = Combat->HPP2;
            HitMaxHPP2 = Combat->MaxHPP2;
            HitSeenAtMs = Combat->Cues.LastHitAtMs;
            PickupSeenAtMs = Combat->Cues.LastPickupAtMs;
            RuneSeenAtMs = Combat->Cues.LastRuneAtMs;
            PickTargetSeen = Combat->PickpocketTarget;
            PickStacksSeen = Combat->PickpocketStacks;
            PickKnockedSeen = Combat->KnockedCount;
            bProtectedSeen = IsProtected(*Combat);
        }
        else if (Combat->Revision > HitRevision)
        {
            // Swings and skill releases sound from the body's presented release (LDAudioFeel), not from here.
            const FLDCombatCueFacts& Facts = Combat->Cues;
            if (Facts.LastPickupAtMs > PickupSeenAtMs)
            {
                if (Facts.LastPickupAtMs <= Combat->AsOfMs && Frame.OwnLifePhase == ELDLifePhase::Alive && Combat->HPP2 > 0)
                {
                    // A health pack (a flat heal) stamps its receipt with the pickup's time; any other pickup is a recovery orb.
                    LDAudio::AddUnique(Out, Facts.LastRecoveryPackAtMs == Facts.LastPickupAtMs ? ELDAudioCue::PickupPack : ELDAudioCue::SelfPickup);
                }
                PickupSeenAtMs = Facts.LastPickupAtMs;
            }
            // A rune taking effect (a refresh too); its kind picks the cue.
            if (Facts.LastRuneAtMs > RuneSeenAtMs)
            {
                const ELDAudioCue Rune = LDAudio::RuneCue(Facts.LastRuneKind);
                if (Rune != ELDAudioCue::None && Facts.LastRuneAtMs <= Combat->AsOfMs && Frame.OwnLifePhase == ELDLifePhase::Alive
                    && Combat->HPP2 > 0)
                { LDAudio::AddUnique(Out, Rune); }
                RuneSeenAtMs = Facts.LastRuneAtMs;
            }
            // 掏兜: one more stack on the carrier (a first one on a new carrier too); the stack that knocks the emblem loose is
            // MilestonePickKnock's.
            const bool bStackRose = Combat->PickpocketTarget.IsValid() && Combat->PickpocketStacks > 0
                && (Combat->PickpocketTarget != PickTargetSeen || Combat->PickpocketStacks > PickStacksSeen);
            if (bStackRose && Combat->KnockedCount == PickKnockedSeen && Frame.OwnLifePhase == ELDLifePhase::Alive)
            { LDAudio::AddUnique(Out, ELDAudioCue::MilestonePickStack); }
            PickTargetSeen = Combat->PickpocketTarget;
            PickStacksSeen = Combat->PickpocketStacks;
            PickKnockedSeen = Combat->KnockedCount;
            // The respawn protection ending while alive, by running out or by the player's own first attack.
            const bool bProtected = IsProtected(*Combat);
            if (bProtectedSeen && !bProtected && Frame.OwnLifePhase == ELDLifePhase::Alive && Combat->HPP2 > 0)
            {
                LDAudio::AddUnique(Out, ELDAudioCue::ProtectionEnd);
            }
            bProtectedSeen = bProtected;
            // Lost points with an unchanged or larger maximum: a smaller maximum only clamps.
            // A lethal hit is left to the death cue.
            const bool bLost = Combat->HPP2 < HitHPP2 && Combat->MaxHPP2 >= HitMaxHPP2 && Combat->HPP2 > 0;
            const bool bNewHit = Facts.LastHitAtMs > HitSeenAtMs && Facts.LastHitAtMs <= Combat->AsOfMs;
            const bool bParried = bNewHit && (Facts.LastHitFlags & LDObservation::Parried);
            const bool bAbsorbed = bNewHit && (Facts.LastHitFlags & LDObservation::ShieldAbsorbed);
            const bool bBroken = bAbsorbed && (Facts.LastHitFlags & LDObservation::ShieldBroken);
            if (Combat->HPP2 > 0 && Frame.OwnLifePhase == ELDLifePhase::Alive)
            {
                if (bParried)
                {
                    LDAudio::AddUnique(Out, ELDAudioCue::SelfParry);
                    LastHitAt = Frame.LocalSeconds;
                }
                else if (bLost || bAbsorbed)
                {
                    if (bBroken && Frame.LocalSeconds - LastShieldBreakAt >= HitRepeatSeconds)
                    {
                        LDAudio::AddUnique(Out, ELDAudioCue::SelfShieldBreak);
                        LastShieldBreakAt = Frame.LocalSeconds;
                        LastHitAt = Frame.LocalSeconds;
                    }
                    else if (!bBroken && Frame.LocalSeconds - LastHitAt >= HitRepeatSeconds)
                    {
                        LDAudio::AddUnique(Out, bAbsorbed ? ELDAudioCue::SelfShieldHit : ELDAudioCue::SelfHit);
                        LastHitAt = Frame.LocalSeconds;
                    }
                }
            }
            if (bNewHit) { HitSeenAtMs = Facts.LastHitAtMs; }
            HitRevision = Combat->Revision;
            HitHPP2 = Combat->HPP2;
            HitMaxHPP2 = Combat->MaxHPP2;
        }
    }

    const FLDProgressionView* Growth = Frame.OwnProgression;
    if (Growth && Growth->bValid && Growth->Generation == Frame.OwnMatch)
    {
        if (Growth->Generation != GrowthMatch)
        {
            GrowthMatch = Growth->Generation;
            GrowthLevel = Growth->Level;
            GrowthSlots = Growth->Actives.Num();
            GrowthRewards = Growth->FieldRewards.Num();
        }
        else
        {
            if (Growth->Level > GrowthLevel) { LDAudio::AddUnique(Out, ELDAudioCue::LevelUp); }
            GrowthLevel = FMath::Max(GrowthLevel, Growth->Level);
            // Every open Q/W/E slot holds a delivery, so one more listed is a slot opening.
            if (Growth->Actives.Num() > GrowthSlots) { LDAudio::AddUnique(Out, ELDAudioCue::UISlotUnlock); }
            GrowthSlots = FMath::Max(GrowthSlots, Growth->Actives.Num());
            // The peddler has no public use event: the own claimed offer is its reward row.
            for (int32 Index = FMath::Max(0, GrowthRewards); Index < Growth->FieldRewards.Num(); ++Index)
            {
                if (Growth->FieldRewards[Index].Event == FName(LDFieldRewardEvent::Peddler)) { LDAudio::AddUnique(Out, ELDAudioCue::VendorUse); }
            }
            GrowthRewards = Growth->FieldRewards.Num();
        }
    }
}

void FLDAudioCueTracker::ObserveCombatReceipt(const FLDCombatActionReceipt& Receipt, uint32 OwnMatch, uint32 OwnLife, TArray<ELDAudioCue>& Out)
{
    // Another match or life is an old answer: it never sounds for the current body.
    if (OwnMatch == 0 || OwnLife == 0 || Receipt.Generation != OwnMatch || Receipt.Life != OwnLife) { return; }
    if (Receipt.Generation != CastMatch || Receipt.Life != CastLife)
    {
        CastMatch = Receipt.Generation;
        CastLife = Receipt.Life;
        CastKeys.Reset();
    }
    // Only the innate dash sounds from its receipt; Q/W/E sound at their presented release (LDAudioFeel).
    const bool bActive = Receipt.Entry == ELDCombatEntry::Dash;
    const bool bReleased = Receipt.Reject == ELDCombatReject::None
        && (Receipt.Phase == ELDCombatPhase::Released || Receipt.Phase == ELDCombatPhase::Finished);
    if (!bActive || !bReleased) { return; }
    const uint64 Key = Receipt.Origin == ELDCombatRequestOrigin::Direct ? Receipt.DirectSequence : (Receipt.CombatToken | (uint64(1) << 63));
    if ((Key & ~(uint64(1) << 63)) == 0 || CastKeys.Contains(Key)) { return; }
    if (CastKeys.Num() >= 16) { CastKeys.RemoveAt(0); }
    CastKeys.Add(Key);
    LDAudio::AddUnique(Out, ELDAudioCue::SelfDash);
}

void FLDAudioCueTracker::ObserveCombatRefusal(const FLDCombatActionReceipt& Receipt, uint32 OwnMatch, uint32 OwnLife, double LocalSeconds,
    TArray<ELDAudioCue>& Out)
{
    if (OwnMatch == 0 || OwnLife == 0 || Receipt.Generation != OwnMatch || Receipt.Life != OwnLife) { return; }
    // FB-05: a refused basic attack the player pressed sounds too, like its shown text.
    const bool bSlot = Receipt.Entry == ELDCombatEntry::Q || Receipt.Entry == ELDCombatEntry::W || Receipt.Entry == ELDCombatEntry::E
        || Receipt.Entry == ELDCombatEntry::Dash || Receipt.Entry == ELDCombatEntry::Basic;
    if (!bSlot || Receipt.Phase != ELDCombatPhase::Rejected || Receipt.Origin != ELDCombatRequestOrigin::Direct
        || Receipt.Reject == ELDCombatReject::None || Receipt.Reject == ELDCombatReject::Cancelled) { return; }
    // Compared as an end time, not a difference, so a refusal exactly one window later is heard (10.12 - 10.0 < 0.12 in doubles).
    if (LocalSeconds < LastRejectAt + RejectRepeatSeconds) { return; }
    LastRejectAt = LocalSeconds;
    LDAudio::AddUnique(Out, ELDAudioCue::UIReject);
}
