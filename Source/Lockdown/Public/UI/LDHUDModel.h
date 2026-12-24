#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDMilestones.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDPacingTypes.h"
#include "Vision/LDViewTypes.h"
#include "World/LDFieldPacing.h"

// Local presentation only. Other-subject formatting accepts an authorized observed unit plus public
// roster/content labels, never a canonical actor or another player's owner state.
// Player-visible Chinese follows APP_SPEC 1.2; identifiers, enums and content keys keep their technical names.
class FLDDemoContentSnapshot;
class ULDMapRegistry;
struct FCollisionShape;
struct FLDAttributeProjection;
struct FLDProjectedAttributes;
struct FLDDemoContentDefinitions;
struct FLDDeathRecapView;
struct FLDTimelineView;
struct FLDDamageSummaryView;
struct FLDReactionAssistView;
struct FLDDemoStatBonus;
struct FLDDemoEffectDefinition;
struct FLDDemoTargetDefinition;
namespace LDCombatSourceRules { struct FLDReleaseGrowthInput; }
struct FLDDemoAbilityValues;
struct FLDDemoStatDefinition;
struct FLDLobbyView;
namespace LDHUD
{
    // How often the owning controller samples the HUD read model; a slower frame rate samples once per frame. A sample
    // rebuilds only when FReadModelGate says so.
    inline constexpr double ReadModelHz=30.;
    // While nothing on the shown HUD moves, its clock texts (whole seconds) are sampled this often, so a second ticks over
    // at most 1/ReadModelClockHz late; tenths and moving bars mark the build live and keep the full rate.
    inline constexpr double ReadModelClockHz=10.;
    // What a read model build was made from (ULDHUD::SampleReadModel). Views counts changes of the compared projections
    // (owner, combat, public match, lobby, kill feed, result, death recap, body, content), Local the HUD's own answers and
    // notices; Frame names the inspected unit and its observed frame; Interaction and Pointer are Slate's last user input
    // and the cursor while it is over the HUD; Flags packs the local menu, panel, key, armed-entry and slot-order state;
    // Clock is ReadModelClock's bucket.
    struct FReadModelKey
    {
        uint64 Views=0;
        uint64 Local=0;
        uint32 CombatReceipts=0;
        uint32 Feedback=0;
        uint64 Frame=0;
        double Interaction=0;
        FVector2D Pointer=FVector2D::ZeroVector;
        FVector2D Viewport=FVector2D::ZeroVector;
        float TextScale=1.f;
        uint64 Flags=0;
        int64 Clock=-1;
        // Every input but the clock bucket.
        LOCKDOWN_API bool SameInputs(const FReadModelKey& Other) const;
    };
    // The clock bucket of a sample: real seconds in steps of 1/ReadModelClockHz while timed text shows, otherwise -1.
    LOCKDOWN_API int64 ReadModelClock(double RealSeconds,bool bTimed);
    // What an open menu or Settings leaves of the in-match HUD (UI-01, mock B3). Settings draws its scrim and page over the HUD: the play corners and world labels stay, dimmed. The in-match menu
    // is a card at the top centre with the match running on around it: the play corners (score bug and roster with the clock,
    // minimap, own band and its notices, the kill feed) and the world labels stay; the centre layers step aside, and so
    // does the result screen. The match-start bumper is an opaque loading card on the root under the HUD: everything in
    // play waits until it is gone, so no HUD line is drawn over it.
    struct FMenuCover
    {
        bool bPlayHud=true;
        bool bWorldLabels=true;
        bool bCentreLayers=true;
        bool bResult=true;
    };
    LOCKDOWN_API FMenuCover MenuCover(bool bSettingsOpen,bool bMenuOpen,bool bBumperShown=false);
    // A countdown ring over a step this long or longer moves under half a pixel per clock bucket (the full workshop's
    // 23-unit step ring), so the clock bucket draws it as smoothly as every sample does.
    inline constexpr int64 ReadModelSmoothRingMs=30000;
    // Whether a ring counting down StartedAtMs..EndsAtMs needs every sample: a known step shorter than ReadModelSmoothRingMs.
    LOCKDOWN_API bool ReadModelRingMoves(int64 StartedAtMs,int64 EndsAtMs);
    // Rebuild on the first sample, on every sample after a live build (something on screen moves with time), when the key
    // changed, and once more after an input change, because layout reads last frame's geometry of what that build set.
    class LOCKDOWN_API FReadModelGate
    {
    public:
        bool ShouldRebuild(const FReadModelKey& Key) const;
        // Whether a sample the gate rebuilds has no reason to but the last build being live: the same inputs and clock
        // bucket, and no settle build owed.
        bool OnlyLive(const FReadModelKey& Key) const;
        void Rebuilt(const FReadModelKey& Key,bool bLive);
        // What the gate last saw (the dev rebuild-cause counters in ULDHUD read it).
        const FReadModelKey& LastKey() const {return Last;}
        bool HasLast() const {return bHas;}
        bool WasLive() const {return bLive;}
        bool OwesSettle() const {return bSettle;}
    private:
        FReadModelKey Last;
        bool bHas=false;
        bool bLive=false;
        bool bSettle=false;
    };
    // #147/#198 card text: the owner's level grows an active's fixed amounts (G(L)); its stats fill the coefficients.
    struct FCardStats
    {
        uint8 Level=1;
        int64 ADP2=0;
        int64 APP2=0;
        int64 MaxHPP2=0;
        int64 AttackSpeedP2=0;
        // The attack speed before its cap (attacks/s x 10000), which 千斤重锤 and 先出手 convert, as Combat reads it from the
        // contributions; 0 falls back to AttackSpeedP2.
        int64 AttackSpeedUncappedP2=0;
        bool bHeavyMalletInstalled=false;
        // P1-E: 先出手 sits on the body too (千斤重锤's hover then folds its conversion by CARDS.MalletHandsShare).
        bool bHandsFirstInstalled=false;
        TOptional<int64> CurrentShieldP2;
        // Max HP above the character's own base and level growth: what damage coefficients read.
        int64 BonusMaxHPP2=0;
        int64 ResistP2=0;
        // Move speed (cm/s x 100) and cooldown haste: what the cards that grow with a stat read (LDHUD::CraftTerms).
        int64 MoveSpeedP2=0;
        int64 CooldownHasteP2=0;
        // The hit line under a damage formula names the crit chance (PV-04).
        int64 CritChanceBp=0;
        // A blueprint records a level but not the final projected attributes; show their coefficients instead.
        bool bShowScalingFormula=false;
        // A learned skill's current card damage factor (10000 = none), applied to its damage numbers.
        int64 DamageFactorBp=10000;
        // The owner's projected points of each stat (LDMilestones::FStatPoints order; LDHUD::SetStatPoints), which the blank's
        // five-stat scale reads; all zero when unknown.
        int32 StatPoints[5]={};
        bool operator==(const FCardStats& Other) const=default;
    };
    // Fills Stats.StatPoints with the owner's projected points (LDHUD::OwnMilestonePoints).
    LOCKDOWN_API void SetStatPoints(FCardStats& Stats,const FLDProgressionView& Progression,const FLDDemoContentDefinitions& Content);
    // Whether two owner projections hold the same values, for presenters that rebuild their view only on a change.
    LOCKDOWN_API bool SameProgression(const FLDProgressionView& A,const FLDProgressionView& B);
    LOCKDOWN_API bool SameAttributes(const TArray<FLDCombatAttributeRowView>& A,const TArray<FLDCombatAttributeRowView>& B);
    // Level from the progression, stats from the owner's projected attributes; zero stats without a projection. Tuning gives
    // the level HP amp the bonus max HP subtracts with the own part (LDTactical::BonusMaxHPOf).
    LOCKDOWN_API FCardStats CardStatsOf(uint8 Level,const TArray<FLDCombatAttributeRowView>& Attributes,
        const FLDDemoContentParameters* Tuning=nullptr);
    // CARDS.SkillScale* (bBasic false: a card on a skill) or CARDS.BasicScale* (bBasic true: on the body) as a hover line
    // with its current value and, with bExpandFormula, its formula; empty when the card's stat adds nothing.
    LOCKDOWN_API FString CardScaleLine(const FLDDemoContentParameters& Tuning,const FLDDemoCardDefinition& Card,const FCardStats& Stats,
        bool bBasic,bool bExpandFormula=false);
    // What raises a number, after it: " [↑最大生命·抗性]", each attribute once; empty for none.
    LOCKDOWN_API FString ScaleTag(const TArray<FString>& Names);
    struct FCardText
    {
        FString Rich;
        FString Plain;
        // Keywords the text uses, in glossary order.
        TArray<FString> Keywords;
        // False when a placeholder reads nothing (never shown as a number).
        bool bComplete=true;
        // Each placeholder's value, in template order ("?" when it reads nothing).
        TArray<FString> Values;
    };
    // Renders a card template against its generically grown effects. ActiveCard handles delivery growth. The glossary
    // keywords (LDTerms::CardKeywords) are wrapped in <b>…</> in Rich.
    LOCKDOWN_API FCardText CardText(const FString& Template,const FLDDemoAbilityValues& Values,const FCardStats& Stats,
        int64 GrowthPerLevelBp);
    // Renders a stat's card template: each [per_point.<Stat>] reads that per-point bonus of Stat, which never grows.
    LOCKDOWN_API FCardText StatCardText(const FString& Template,const FLDDemoStatDefinition& Stat);
    // "<b>减速</>：…" for each keyword; with Parameters the tuned keywords (破防, 灼烧) state their content numbers.
    LOCKDOWN_API TArray<FString> KeywordLines(const TArray<FString>& Keywords,const FLDDemoContentParameters* Parameters=nullptr);
    // Real local frame intervals over a window of at least WindowSeconds (a long frame is never cut; it closes its window
    // late). AddFrame is true when a window just closed; FPS, FrameMs and PeakMs then describe it, Frames counts its frames
    // and Hitches the frames of at least HitchSeconds (0 counts none). The HUD uses the half-second default; the playtest
    // log's ten-second summary and its hitch lines use the same calculation.
    struct LOCKDOWN_API FFrameDiagnostics
    {
        FFrameDiagnostics()=default;
        FFrameDiagnostics(double InWindowSeconds,double InHitchSeconds):WindowSeconds(InWindowSeconds),HitchSeconds(InHitchSeconds){}
        double WindowSeconds=.5, HitchSeconds=0;
        double FPS=0, FrameMs=0, PeakMs=0;
        uint32 Frames=0, Hitches=0;
        bool AddFrame(double Seconds);
    private:
        double Elapsed=0, Peak=0;
        uint32 Count=0, HitchCount=0;
    };
    // Display text of an approved content definition from the DemoContent string table. False when the
    // definition, its display entry, the table or the key is missing: Out then holds the stable content id,
    // so the content error stays visible instead of a guessed name.
    LOCKDOWN_API bool ContentText(const FLDDemoContentDefinitions* Content,const FString& ContentId,bool bDescription,FString& Out);
    LOCKDOWN_API FString ContentName(const FLDDemoContentDefinitions* Content,const FString& ContentId);
    // The display row's IconId of a content entry (#85); empty without a display row.
    LOCKDOWN_API FString ContentIconId(const FLDDemoContentDefinitions* Content,const FString& ContentId);
    LOCKDOWN_API FString StatusName(const FLDDemoContentDefinitions* Content,uint8 StatusId);
    // The approved icon of a status definition; empty when it has none.
    LOCKDOWN_API FString StatusIconId(const FLDDemoContentDefinitions* Content,uint8 StatusId);
    // A control status (stun, root, silence, disarm, knockback, taunt): a head bar shows its remaining time as a bar.
    LOCKDOWN_API bool StatusIsHardControl(uint8 StatusId);
    LOCKDOWN_API FString CreatureName(const FLDDemoContentDefinitions* Content,uint8 CreatureId);
    LOCKDOWN_API FString AbilityName(const FLDDemoContentDefinitions* Content,uint8 AbilityId);
    // Public roster name of a contender; empty when the roster does not list it (never invented).
    LOCKDOWN_API FString RosterName(const FLDLobbyView& Lobby,const FGuid& ContenderId);
    // The name over an observed contender-kind unit: its roster name; empty when the roster does not list it.
    LOCKDOWN_API FString ObservedContenderName(const FLDLobbyView& Lobby,const FGuid& ContenderId);
    // The eight roster-slot identity tints shared with the bodies (ULDHumanoidVisualComponent::ContenderTint), so
    // portraits match them.
    LOCKDOWN_API FLinearColor PaletteColor(uint8 Presentation);

    struct FResourceView
    {
        bool bKnown=false;
        FString Text;
        float Fraction=0.f;
        // The rounded current and maximum as bare figures (the broadcast chrome's big number); empty while unknown.
        FString Now;
        FString Max;
    };
    // Points from the owner projection. Max<=0 means not projected yet: shown as syncing, never as 0/0.
    // Health rounds up so a living body never reads 0; momentum rounds down so a cost never looks affordable early.
    LOCKDOWN_API FResourceView Resource(const FString& Label,double Current,double Max,bool bRoundUp);
    LOCKDOWN_API FResourceView ResourceP2(const FString& Label,int64 CurrentP2,int64 MaxP2,bool bRoundUp);

    // Empty when the matching living owner projection is unavailable; never estimate from HP/MP deltas.
    LOCKDOWN_API FString RegenText(const FLDOwnerState& Own,const FLDCombatOwnerView* Combat,bool bHealth);

    struct FLevelView
    {
        FString Level;
        FString Experience;
        float Fraction=0.f;
        bool bMax=false;
    };
    // Thresholds are cumulative XP from the approved progression; the cap shows MAX instead of an eleventh level. At the cap
    // XP still buys GROWTH.MaxLevelPoints per overflow step past the top threshold (the Phase 2D ladder: MaxLevelPointsXp,
    // then MaxLevelPointsXpStep more for each next step): with both given, the bar is the progress to the next grant.
    LOCKDOWN_API FLevelView Level(int32 Level,int32 MaxLevel,int64 CumulativeXp,int64 LevelThresholdXp,bool bHasNext,int64 NextThresholdXp,
        int64 MaxLevelPointsXp=0,int32 MaxLevelPoints=0,int64 MaxLevelPointsXpStep=0);
    // FL-03: a camp member's growth stage, read back from its public max health: the one stage whose grown body (with the
    // spawn's affix terms) has exactly that health. INDEX_NONE when none matches (a camp card changed it) or data is missing.
    LOCKDOWN_API int32 CampStageOf(const FLDDemoContentDefinitions* Content,const FLDDemoMonsterDefinition& Base,ELDCampAffix Affix,bool bPeddler,
        int64 ObservedMaxHPP2);
    // The growth stage every standing camp has, from the public timeline: in a timed field segment every camp group stood
    // up at that segment's entry or refilled within it, so all share the segment's stage (LDCampGrowth::SegmentStage).
    // INDEX_NONE outside a timed field: a rest mixes stood and refilled training camps, the final field has none.
    LOCKDOWN_API int32 StandingCampStage(const FLDDemoContentParameters* Parameters,const FLDTimelineView& Timeline);
    // FL-05: the result order's places. Keys are in the result's sorted order (winner, delivered emblems, completed sprays);
    // seats equal on all three share a place (1, 2, 2, 4), so a seat order is never shown as a rank.
    // Damage (dealt to players) and Seat only order the rows inside a shared place; they never split it.
    struct FStandingKey { bool bWinner=false; int32 Score=0; int64 Sprays=0; double Damage=0.; int32 Seat=0; };
    LOCKDOWN_API TArray<int32> StandingPlaces(const TArray<FStandingKey>& Sorted);
    // The result order: the winner, more delivered emblems, more completed sprays, then (tied, still 并列) more damage
    // dealt and the lower seat.
    LOCKDOWN_API bool StandsBefore(const FStandingKey& L,const FStandingKey& R);
    // The open personal commission's strip on the minimap's top edge (FL-01): the time left as m:ss, each route's progress
    // ("大野 0/1 · 中野 0/2", a voided route "大野 作废"), and the tooltip with each route's reward. Empty unless open.
    struct FCommissionStrip
    {
        FString Clock;
        FString Progress;
        FString Tip;
        bool IsShown() const {return !Clock.IsEmpty();}
    };
    LOCKDOWN_API FCommissionStrip CommissionStrip(const FLDCommissionView& Own,int64 LeftMs);

    // Rounds a live remainder up to the next tenth, so it cannot read 0.0s while the deadline is still ahead.
    LOCKDOWN_API FString TenthsUp(int64 RemainingMs);
    // Remainder drawn over a cooling action slot: whole seconds rounded up from ten seconds, tenths rounded up below, so it
    // never reads 0.0 while time remains; empty once the track is ready.
    LOCKDOWN_API FString CooldownText(int64 RemainingMs);
    // Owner life line from the Lives projection. "Now" is only the matching authority clock sample: without one the
    // remaining time is unavailable, and a live countdown never reads zero before that clock reaches the deadline.
    LOCKDOWN_API FString LifeStatus(const FLDOwnerState& Own,bool bClock,int64 NowMs);
    struct FDeathView
    {
        bool bVisible=false;
        bool bWaiting=false;
        bool bProgressKnown=false;
        float Progress=0.f;
        FString Title;
        FString Countdown;
        FString Clock;
        // The wait as whole seconds rounded up ("5"), the death view's big numeral; empty without a clock or a time.
        FString Seconds;
    };
    // Death panel (APP_SPEC §6/§7): the title and the wait ("N 秒后回场", whole seconds rounded up) with its ring; the
    // display never revives.
    LOCKDOWN_API FDeathView Death(const FLDOwnerState& Own,bool bClock,int64 NowMs,bool bFinalEliminated=false,
        const FLDCombatOwnerView* Combat=nullptr);
    LOCKDOWN_API FString PhaseLine(ELDMatchPhase Phase);
    // #198: the centre-screen return countdown of a rest: whole seconds rounded up ("5" .. "1") during the Return step until
    // its end (StepEndsAtMs; held at "1" until the authority enters the field), then LDTerms::CountdownGo for GoShowMs from
    // the field segment's start (Timeline.FieldStartedAtMs). Empty otherwise, without a clock or for another generation's
    // timeline; reaching zero only waits for the authority's field.
    inline constexpr int64 CountdownGoShowMs=1000;
    LOCKDOWN_API FString RestReturnCountdown(const FLDPublicMatchView& Public,bool bClock,int64 NowMs);
    // The player-facing name of a rest step; empty for None.
    LOCKDOWN_API FString RestStepText(ELDRestStep Step);
    // #198 timeline banner over the public capture line. Rest: "休息 R{n} · <step> · 剩 X 秒". Field: "野外 n/3 · 下次休息 m:ss"
    // from the field progress T
    // (LDMatchTimeline::FieldNowFromView); final field: "最终野外 · 旗杆开放". Empty for another generation's timeline or no
    // stage. Without a clock no remainder is guessed.
    struct FTimelineView
    {
        FString Headline;
        FString Detail;
    };
    LOCKDOWN_API FTimelineView TimelineBanner(const FLDPublicMatchView& Public,const FGuid& Self,bool bClock,int64 NowMs);
    LOCKDOWN_API bool TimelineDetailVisible(const FLDPublicMatchView& Public,const FTimelineView& Timeline,bool bChoicesRestOpen);
    LOCKDOWN_API FString RestReadyText(ELDRestReadyResult Result);
    // ---- P6 (spec §10-§12): hotspots, camp affixes and the death screen's spawn choice ----
    // A hotspot's rule in one short line (APP_SPEC §2.1), or a camp affix's hover text, numbers from the approved content
    // (distances in metres).
    LOCKDOWN_API FString DailyDescription(ELDDailyModifier Modifier,const FLDDemoContentParameters& Parameters);
    // The field segment a hotspot vote decides: "野外 N/3" for a timed segment (0..2), "终局" for the final (3).
    LOCKDOWN_API FString DailySegmentLabel(int32 Segment);
    // The hotspot vote as the HUD shows it (APP_SPEC §2.1): each candidate with its voters (public), the own ballot and the
    // leading candidates; malformed ballots (a choice outside the candidates) are left out. Only a human contender of the
    // roster may vote; anyone else sees it read-only.
    struct FDailyCandidateView
    {
        ELDDailyModifier Modifier=ELDDailyModifier::None;
        // The voters' seats (SeatOf, INDEX_NONE for one the roster does not list) in ballot order.
        TArray<int32> VoterSeats;
        bool bMine=false;
        // Most ballots, and at least one.
        bool bLead=false;
        // The card's top line and count light up: it leads or holds the own ballot.
        bool Lit() const {return bLead||bMine;}
    };
    struct FDailyVoteView
    {
        TArray<FDailyCandidateView> Candidates;
        // The own ballot's candidate index; INDEX_NONE when none.
        int32 Mine=INDEX_NONE;
        bool bCanVote=false;
        bool ReadyIsPrimary(bool bReady,bool bStageShown) const {return !bReady&&!(bStageShown&&bCanVote&&Mine==INDEX_NONE);}
        // The pick keys (1/2/3 as bound) cast the ballot while the vote shows and this player has none yet (nor one on its
        // way); once cast they pick build offers again. A cast ballot changes by clicking another card.
        bool KeysVote(bool bShown,bool bBallotPending) const {return bShown&&bCanVote&&Mine==INDEX_NONE&&!bBallotPending;}
        // Until it closes: the time left as m:ss and its share of DAILY.VoteSec (-1 without a clock or a length).
        FString Countdown;
        float Left=-1.f;
        // "野外 2/3" / "终局".
        FString Subtitle;
        // The counts in candidate order, "3 : 1 : 0".
        FString Tally;
    };
    LOCKDOWN_API FDailyVoteView DailyVote(const FLDDailyView& Daily,const FLDLobbyView& Lobby,const FGuid& Self,bool bClock,int64 NowMs,int64 VoteMs);
    // APP_SPEC §2.1: where the closed vote's result shows in a rest. Centred under the rest actions for DailyResultCentreSec
    // after it was first shown, then folded into the score bug's hotspot badge until the field; an open build folds it at once
    // so the build's wings stay clear. None outside a rest, while the vote is open or without a result.
    enum class EDailyResultPlace : uint8 { None, Centre, Badge };
    inline constexpr double DailyResultCentreSec=4.;
    LOCKDOWN_API EDailyResultPlace DailyResultPlace(bool bRest,bool bVoteOpen,ELDDailyModifier Result,double ShownForSec,bool bBuildOpen);
    // The open arena's own line under the top centre while the own foot stands in the circle: "擂台：你 120 伤害 · 第 1 名",
    // alone "擂台：圈内无对手，不计分"; empty outside the circle, outside the field, in the final field and whenever the F2 cage
    // arena is not open (Phase 4 A1).
    LOCKDOWN_API FString ArenaLine(const FLDPublicMatchView& Public,const FLDOwnerPacingView& Pacing);
    // FL-06 field site plates (world labels): each names what it is and the attribute points it pays (from content), or
    // instead the one state the player cannot read off the world: the own protected foot in an open circle (保护中不算), a
    // contested mini flag (争抢中 · 暂停) or the own locker channel (你在开). Points come from content; none without it.
    struct FSitePlate
    {
        FString Name;
        // < 0: no bar; 0..1: the bar's fill.
        float Progress=-1.f;
    };
    // Whether the own body is under respawn protection now (never without the authority clock).
    LOCKDOWN_API bool OwnProtected(const FLDOwnerState& Own,bool bClock,int64 NowMs);
    LOCKDOWN_API FString AirdropPlateName(const FLDAirdropView& Drop,const FLDDemoContentParameters* Parameters,bool bOwnProtectedInside);
    LOCKDOWN_API FString ObjectivePlateName(const FLDObjectiveView& Goal,const FLDDemoContentParameters* Parameters,bool bOwnProtectedInside);
    // A locker out now: its bar runs from ChannelSinceT over EXPLORE.LockerChannelSec for everyone; bOwnOpening is the own
    // owner flag (FLDOwnerPacingView::bLockerOpening) for this locker.
    LOCKDOWN_API FSitePlate LockerPlate(const FLDLockerView& Locker,const FLDDemoContentParameters* Parameters,int64 FieldT,
        bool bOwnOpening,bool bOwnProtectedInside);
    // The locker the own channel holds: the channelling one nearest the own foot (INDEX_NONE when the owner flag is off).
    LOCKDOWN_API int32 OwnOpeningLocker(TConstArrayView<FLDLockerView> Lockers,bool bLockerOpening,const FVector& OwnFootCm);
    // A revealed camp marker's plate (中野挂牌 +1点); empty for any other phase.
    LOCKDOWN_API FString MarkerPlateName(const FLDFieldMarkerView& Marker,const FLDDemoContentParameters* Parameters);
    // The dealer's name plate with its points.
    LOCKDOWN_API FString PeddlerName(const FLDDemoContentParameters* Parameters);
    // The personal-lane line of one build card trigger: the card's name, its glyph in OutGlyph (LDHUD::IconGlyph).
    LOCKDOWN_API FString CardTriggerLine(const FLDDemoContentDefinitions* Content,FName Key,FString& OutGlyph);
    // The receipts of CardTriggers to tell now: serial above Told and no older than FreshMs at NowMs (a late view or a
    // first view after a reconnect tells nothing stale), oldest first. Told advances past every receipt seen.
    LOCKDOWN_API TArray<FLDCardTriggerCue> FreshCardTriggers(TConstArrayView<FLDCardTriggerCue> CardTriggers,uint32& Told,int64 NowMs,int64 FreshMs);
    // Whether a card trigger flashes the skill slot it rode gold: a punch's free cast does; an encore's repeat (Phase 2E) and a
    // trigger without a host skill do not.
    LOCKDOWN_API bool CardTriggerFlashesSlot(const FLDCardTriggerCue& Cue);
    // One-line answer to a refused hotspot ballot.
    LOCKDOWN_API FString DailyVoteText(ELDDailyVoteResult Result);
    // The eight-way compass word of a ground direction (world -Y is north, +X east, as the minimap's 固定正北); empty for zero.
    LOCKDOWN_API FString CompassWord(const FVector2D& Direction);
    // 通知 ③: the public typhoon warning, "台风 3 秒后往东北刮"; 通知 ②: the own swap warning, "4 秒后和 阿梅 换位置".
    // Seconds are whole, rounded up, at least 1.
    LOCKDOWN_API FString TyphoonWarning(const FVector2D& Wind,int64 RemainingMs);
    LOCKDOWN_API FString SwapWarning(const FString& Partner,int64 RemainingMs);
    // The swap partner of Self from the announced pairs (two entries per pair); invalid when Self is in none.
    LOCKDOWN_API FGuid SwapPartner(const FLDDailyView& Daily,const FGuid& Self);
    LOCKDOWN_API FString AffixDescription(ELDCampAffix Affix,const FLDDemoContentParameters& Parameters);
    // The own dead life's spawn candidates while its choice window is open: their count, the chosen one (INDEX_NONE: the first
    // is taken at the end) and the seconds left.
    struct FSpawnChoiceView
    {
        bool bVisible=false;
        int32 Count=0;
        int32 Chosen=INDEX_NONE;
        FString Countdown;
        // FL-08: once the choice window closes while the body still waits, the place is settled: the chosen candidate or,
        // with none chosen, the first (the server's default). Shown read-only so the wait never hides where it returns.
        bool bLocked=false;
        int32 Locked=INDEX_NONE;
        bool bDefaulted=false;
        // Bit n: candidate n is sealed now (a threatened gate stands beside it, FLDOwnerPacingView::SpawnSealedMask): its row
        // stays, grey and struck through, and cannot be chosen.
        uint8 SealedMask=0;
        bool IsSealed(int32 Index) const {return Index>=0&&Index<8&&(SealedMask&(1u<<Index))!=0;}
        // The panel's title: the open choice with its seconds and default, or the settled place.
        FString Title;
    };
    LOCKDOWN_API FSpawnChoiceView SpawnChoice(const FLDOwnerState& Own,bool bClock,int64 NowMs);
    // One-line answer to a refused spawn choice.
    LOCKDOWN_API FString SpawnChoiceText(ELDSpawnChoiceResult Result);
    // Whole seconds rounded up as m:ss, so a running countdown never shows 0:00 early.
    LOCKDOWN_API FString Clock(int64 RemainingMs);
    // The match timer over the minimap: whole seconds elapsed since the match start (StartedAtMs, the opening rest R0),
    // rounded down, as m:ss with no leading zero on the minutes ("0:12", "12:05"). Empty without a clock or a start.
    LOCKDOWN_API FString MatchTimer(const FLDPublicMatchView& Public,bool bClock,int64 NowMs);
    struct FCircleView
    {
        FString Line;
        // The top-left panel's split of Line: Head over the foot row of Owner and Aside (empty for the turf's lines).
        FString Head;
        FString Owner;
        FString Aside;
        bool bProgress=false;
        float Progress=0.f;
    };
    // The top-left phase line around the final turf (APP_SPEC 2.2); while the final field runs, the turf's state is the
    // top-centre bar (TurfBar) instead. Before the final field the turf is closed and opens after the last rest (R3), with
    // no countdown since its opening is not scheduled yet; once the final field started and the turf is still locked, the
    // remainder to OpenAtMs; otherwise the phase line. Never announces a spray or a winner.
    LOCKDOWN_API FCircleView Circle(const FLDPublicMatchView& Public,bool bClock,int64 NowMs);
    // #198: a charm's map colour (heal green, momentum orange, move speed gold).
    // The event feed's line for a downed Boss: the own last hit is told its XP and stat bonus (from content; left out
    // without it), others see the public roster name.
    LOCKDOWN_API FString BossDownLine(const FLDBossView& Boss,const FGuid& Self,const FString& KillerName,const FString& BossName,
        const FLDDemoContentDefinitions* Content=nullptr);
    // #198: the camp marker colour shared by the minimap ring and the world label.
    LOCKDOWN_API FLinearColor MarkerColor();
    // D3: the personal commission colour (own camps only), kept apart from the public marker violet.
    LOCKDOWN_API FLinearColor CommissionColor();
    // D27 (#79) / Phase 2D: the public 上热搜 line: who is named and the bounty his killer takes (its saved Pool clamped to
    // REWARD.BountyPoints..BountyMaxPoints, with the bounty assist share); the own player is told that his place is public
    // and how often staying alive on the list adds a pool point (numbers from content, left out without it). Empty when
    // nobody is named.
    LOCKDOWN_API FString LeaderLine(const FGuid& Trending,const FGuid& Self,const FString& LeaderName,
        const FLDDemoContentDefinitions* Content=nullptr,int32 Pool=0);
    // Public contender death notice; names come from the public roster and camp tiers from approved display text.
    // A contender kill lists its assisters after the line (AssisterNames in the notice's order).
    LOCKDOWN_API FString KillLine(const FLDKillNotice& Notice,const FString& VictimName,const FString& KillerName,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName,const TArray<FString>& AssisterNames=TArray<FString>());
    struct FKillFeedLineView
    {
        FString Text;
        bool bSelf=false;
    };
    // A notice naming the player as victim, killer or assister says 你 there and is marked so the feed can highlight it.
    LOCKDOWN_API FKillFeedLineView KillFeedLine(const FLDKillNotice& Notice,const FGuid& Self,const FString& VictimName,const FString& KillerName,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName,const TArray<FString>& AssisterNames=TArray<FString>());
    // Cause line of the own death banner: the newest public notice of this generation naming the player as the victim at or
    // after NotBeforeMs (when the life that died was first seen alive, so an older death is never shown). Killers come from
    // the public roster and camp tiers from approved display text; empty while no such notice is known.
    // A contender's kill also names the killer's fatal skill and the reaction it set off when the notice carries them, and
    // gives the killer's seat (SeatOf) through OutKillerSeat; INDEX_NONE for any other cause or none. OutKillerName is who
    // landed it alone (a contender's roster name, a camp's display name), empty when nobody did.
    LOCKDOWN_API FString DeathCause(const FLDKillFeedView& Feed,uint32 Generation,const FGuid& Self,int64 NotBeforeMs,const FLDLobbyView& Lobby,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName,const FLDDemoContentDefinitions* Content=nullptr,int32* OutKillerSeat=nullptr,FString* OutKillerName=nullptr);
    LOCKDOWN_API FString ResultHeadline(const FLDResultView& Result,const FString& WinnerName);
    struct FResultRowView
    {
        FString Name;
        FString Kills;
        FString Deaths;
        FString Assists;
        FString Level;
        bool bWinner=false;
    };
    // One frozen row in locked roster order; statistics are display only and never decide the winner.
    LOCKDOWN_API FResultRowView ResultRow(const FLDResultRow& Row,const FGuid& Winner,const FGuid& Self);
    // Owner damage statistics (Combat/LDDamageRecap.h) as display text. Amounts are whole points, a positive fraction
    // rounded up. A basic reads 普攻 and the innate dash 冲刺; abilities, components and final mods read their approved
    // display name.
    LOCKDOWN_API FString DamageSourceName(const FLDDemoContentDefinitions* Content,const FLDCombatSourceRef& Source);
    // The source's icon id: its content display row's icon, the dash icon, or empty (a plain basic attack, other sources).
    LOCKDOWN_API FString DamageSourceIcon(const FLDDemoContentDefinitions* Content,const FLDCombatSourceRef& Source);
    // One node of a death recap row drawn as an icon chain. Attacker and Setter show Glyph on a chip with Text beside it;
    // Source and State show the imported IconId (Glyph on a plain square when it has none); Reaction, Amount, Tag and Rest
    // are short text chips. Name is the node's full name for hover text. Link says what is drawn before the node: an arrow
    // (who triggered → what it consumed → what it produced) or a gap between two entries of one row.
    // P1-E: Ledger is the attacker's 72×8 (at 20 px icons) twin-lane micro bar, the cyan shield it broke (ShieldShare) over
    // the red health it really took (HealthShare), both shares of one scale (the dead life's max health, or the window's total
    // lost health or broken shield when larger); Fatal is the bright red 致命 diamond
    // beside the bar of the attacker that landed the last hit.
    enum class ERecapNode:uint8{Attacker,Source,Setter,State,Reaction,Amount,Tag,Rest,Ledger,Fatal};
    enum class ERecapLink:uint8{None,Arrow,Gap};
    struct FRecapNode
    {
        ERecapNode Kind=ERecapNode::Rest;
        ERecapLink Link=ERecapLink::None;
        FString IconId;
        FString Glyph;
        FString Text;
        FString Name;
        float HealthShare=0.f;
        float ShieldShare=0.f;
        bool operator==(const FRecapNode& Other) const
        {return Kind==Other.Kind&&Link==Other.Link&&IconId==Other.IconId&&Glyph==Other.Glyph&&Text==Other.Text&&Name==Other.Name
            &&HealthShare==Other.HealthShare&&ShieldShare==Other.ShieldShare;}
    };
    struct FRecapChain
    {
        TArray<FRecapNode> Nodes;
        bool operator==(const FRecapChain& Other) const {return Nodes==Other.Nodes;}
    };
    struct FDamageShareRow
    {
        FString Name;
        FString PercentText;
        FString IconId;
        FString Glyph;
        float Share=0.f;
        // 0: basic, 1: active skill, 2: dash, 3: card, 4: reaction/other.
        uint8 Kind=0;
    };
    // The death panel's attacker list (combat death recap, readable at a fixed type size): one row per attacker in the recap's
    // order, the rest summed into one 其他 N 个攻击者 row, then the fatal cast's composition. Amount is what its hits really
    // removed (health lost plus shield broken, the fatal overkill excluded, as the tally), Share its part of the window's total;
    // HealthShare and ShieldShare are that total's two lanes as shares of the whole window (all rows add up to one), so one
    // bar per row reads both how much and through which pool. Moves are its largest DeathAttackerMovesMax moves (the reaction
    // it set off, else the ground or burn, else the skill, card or basic). Tag is 击杀 or 助攻; bFatal marks the last hit's
    // attacker. A composition row (bComposition) names the fatal skill and lists its build cards (copies as ×N) as Moves.
    inline constexpr int32 DeathAttackerMovesMax=3;
    struct FDeathAttackerRow
    {
        FString Name;
        int32 Seat=INDEX_NONE;
        bool bCamp=false;
        FString Amount;
        FString Share;
        float HealthShare=0.f;
        float ShieldShare=0.f;
        TArray<FString> Moves;
        FString Tag;
        bool bFatal=false;
        bool bComposition=false;
        // A composition row: the recipe its cards completed (display name; empty without one), the hover callout's title.
        FString Recipe;
        // B4 死因透视: the hover callout of any row that has a composition (the composition row: the fatal skill; an attacker
        // row: the skill it hurt this life with most, FLDDeathRecapView::Builds). Cards are the card names (copies as ×N),
        // CardIcons their icon ids in the same order (empty: no picture). bCallout false: hovering the row shows nothing.
        bool bCallout=false;
        FString CalloutSkill;
        FString CalloutRecipe;
        TArray<FString> CalloutCards;
        TArray<FString> CalloutIcons;
        bool operator==(const FDeathAttackerRow& Other) const
        {return Name==Other.Name&&Seat==Other.Seat&&bCamp==Other.bCamp&&Amount==Other.Amount&&Share==Other.Share&&HealthShare==Other.HealthShare
            &&ShieldShare==Other.ShieldShare&&Moves==Other.Moves&&Tag==Other.Tag&&bFatal==Other.bFatal&&bComposition==Other.bComposition&&Recipe==Other.Recipe
            &&bCallout==Other.bCallout&&CalloutSkill==Other.CalloutSkill&&CalloutRecipe==Other.CalloutRecipe&&CalloutCards==Other.CalloutCards
            &&CalloutIcons==Other.CalloutIcons;}
    };
    struct FDamageListView
    {
        // False: no statistic was delivered for this death or this result; the caller says so instead of showing zeros.
        bool bAvailable=false;
        FString Heading;
        TArray<FString> Rows;
        // The death recap only: Rows[i] as an icon chain (same order and content).
        TArray<FRecapChain> Chains;
        // The death recap only: Rows[i] as the death panel's attacker list row (same order).
        TArray<FDeathAttackerRow> Attackers;
        // The result damage breakdown: per-source icon, amount and share bar.
        TArray<FDamageShareRow> Shares;
    };
    // Bounds that keep both lists on screen without scrolling; what does not fit is summed into one 其他 entry.
    inline constexpr int32 DeathRecapAttackersMax=4;
    inline constexpr int32 DeathRecapSourcesMax=3;
    inline constexpr int32 DamageSummarySourcesMax=8;
    // The own death banner's recap: available only for the recap of exactly the dead life shown. One row per attacker in
    // the recap's order: name, total, then its sources. Contenders read their public roster name, camp members their
    // approved display name. Reaction damage reads its rule chain, source → [setter的]state → reaction (你的 when the
    // dead player set it up himself, nothing when the attacker did). A row ends with 击杀 (who landed the fatal hit),
    // 助攻 (a credited assister, as frozen in the death fact). Chains give each row as icon nodes: the attacker and its
    // total, then per source its ReactionChainNodes and amount, then the tag.
    LOCKDOWN_API FString ReactionChainText(const FLDDemoContentDefinitions* Content,const FLDDamageLine& Line,const FGuid& Self,const FString& SetterName);
    // ReactionChainText as nodes: Source, then for reaction damage → [Setter] State → Reaction (an Overload splash that
    // consumed nothing on this body: Source → Reaction). The setter node is 你 for the dead player's own state, the
    // setter's name (未列名参赛者 when unlisted) for another contender's, and absent when unnamed or the attacker itself.
    LOCKDOWN_API void ReactionChainNodes(const FLDDemoContentDefinitions* Content,const FLDDamageLine& Line,const FGuid& Self,const FString& SetterName,TArray<FRecapNode>& Out);
    // The heading is the death panel's tally. P1-E: when the server sent the ledger (every line HasLedger) it reads
    // 近N秒：实扣血 H · 破盾 S · 被控总计 Z.Z秒 (H: the health really lost, the sum of HealthLostP2, which is the dead life's
    // health before the window when nothing healed, the fatal overkill excluded; S: the shield broken, the sum of
    // ShieldBrokenP2; Z: the time under at least one control, overlapping controls once), every attacker row gets its Ledger
    // bar right after its total and the attacker of the last timeline hit its Fatal diamond (the row text says 破盾 S 扣血 H
    // and 【致命】 there). Without a ledger the heading reads 近 N 秒　承受 X, then 　护盾吸收 Y and 　被控 Z 秒 when the
    // timeline has any, and the rows read as before.
    LOCKDOWN_API FDamageListView DeathRecap(const FLDDeathRecapView& Recap,const FLDOwnerState& Own,const FLDLobbyView& Lobby,const FLDDemoContentDefinitions* Content);
    // ST-03 (mock C1) timeline chart of the same recap. X runs 0 (the window's start) to 1 (the fatal hit); Health and Shield
    // are shares of the chart height (the max health, or more when health and shield stood above it). Each step holds from
    // its X until the next step. A tick is one (merged) hit in its attacker's seat colour (camp: grey, otherwise unnamed:
    // white); heavy hits (a tenth of the scale, or the largest) carry -amount. A span is one received control with its name
    // and seconds. Axis holds only the -15秒, -10秒, -5秒 and 阵亡 marks (those inside the window).
    // The merged control band over the chart (Band, no labels) is one row without overlaps: each piece of the window under
    // control takes the source of the latest control begun there, and touching pieces of one source join.
    // Sources (控制来源) are the controls per source, largest first (ties keep their first appearance), at most
    // DeathControlSourcesMax: a contender by its public roster name (未列名参赛者 when unlisted) and seat, a camp member by its
    // approved display name, a control the server did not name for the victim (SC-06: an applier he never met in the window
    // and no assister) as 不明来源. Kinds are its control names in ELDControlKind order; Ms its controlled time with its own
    // overlaps once (Seconds: "1.5秒"); Share that time against the largest source's.
    struct FDeathTimelineStep{float X=0.f;float Health=0.f;float Shield=0.f;};
    struct FDeathTimelineTick{float X=0.f;int32 Seat=INDEX_NONE;bool bCamp=false;bool bHeavy=false;FString Label;};
    struct FDeathTimelineSpan{float X=0.f;float Width=0.f;int32 Seat=INDEX_NONE;bool bCamp=false;FString Label;};
    struct FDeathTimelineMark{float X=0.f;FString Label;};
    inline constexpr int32 DeathControlSourcesMax=4;
    struct FDeathControlSource
    {
        FString Name;
        int32 Seat=INDEX_NONE;
        bool bCamp=false;
        TArray<FString> Kinds;
        int64 Ms=0;
        FString Seconds;
        float Share=0.f;
    };
    struct FDeathTimelineView
    {
        bool bAvailable=false;
        TArray<FDeathTimelineStep> Steps;
        TArray<FDeathTimelineTick> Ticks;
        TArray<FDeathTimelineSpan> Spans;
        TArray<FDeathTimelineSpan> Band;
        TArray<FDeathTimelineMark> Axis;
        TArray<FDeathControlSource> Sources;
        int64 TakenP2=0;
        int64 ShieldP2=0;
        int64 ControlledMs=0;
    };
    // The death view's 谁打的 (menus redesign 2026-12-12): the recap window's largest sources, one row per attacker and source
    // (its reaction when the damage was one), largest first, at most DeathSourcesMax. Share is the amount against the largest
    // row. Seat is the attacker's seat (INDEX_NONE: none); bCamp a camp member; bBasic a basic attack. Available only for the
    // recap of exactly the dead life shown.
    inline constexpr int32 DeathSourcesMax=3;
    struct FDeathSourceRow
    {
        FString Who;
        FString What;
        FString Amount;
        float Share=0.f;
        int32 Seat=INDEX_NONE;
        bool bCamp=false;
        bool bBasic=false;
    };
    struct FDeathSourcesView
    {
        bool bAvailable=false;
        TArray<FDeathSourceRow> Rows;
    };
    LOCKDOWN_API FDeathSourcesView DeathSources(const FLDDeathRecapView& Recap,const FLDOwnerState& Own,const FLDLobbyView& Lobby,const FLDDemoContentDefinitions* Content);
    // 定身, 眩晕, 缴械, 嘲讽, 击退, 沉默 (ELDControlKind); empty for a slow or an unknown kind.
    LOCKDOWN_API FString RecapControlName(uint8 Kind);
    // Available only for the recap of exactly the dead life shown, with at least one hit or control. Content names camp
    // control sources (without it they read their definition id).
    LOCKDOWN_API FDeathTimelineView DeathTimeline(const FLDDeathRecapView& Recap,const FLDOwnerState& Own,const FLDLobbyView& Lobby,
        const FLDDemoContentDefinitions* Content=nullptr);
    // The result page's own damage: available only for the summary of exactly the result shown. One row per source.
    LOCKDOWN_API FDamageListView DamageSummary(const FLDDamageSummaryView& Summary,const FLDResultView& Result,const FLDDemoContentDefinitions* Content);
    // Any seat's damage of the shown result (FLDDamageSummaryView::Seats, the sender's largest sources plus their summed
    // rest): available only for that result and a seat Combat accounted for.
    LOCKDOWN_API FDamageListView SeatDamageSummary(const FLDDamageSummaryView& Summary,const FLDResultView& Result,const FGuid& Contender,
        const FLDDemoContentDefinitions* Content);
    // Spec §6.5 chains: a step kind's display name (a card or skill name, a reaction, a ground state, 击杀) and a key as one line.
    LOCKDOWN_API FString ChainStepName(const FLDDemoContentDefinitions* Content,FName Step);
    LOCKDOWN_API FString ChainKeyText(const FLDDemoContentDefinitions* Content,const TArray<FName>& Key);
    // The prompt said to a reaction's setter: "你的潮湿被老王引爆（导电）". It reports the detonation only; assist credit
    // still comes from the setter's own contribution within REWARD.AssistWindowSec, as for every assist.
    LOCKDOWN_API FString ReactionAssistText(const FLDDemoContentDefinitions* Content,const FLDReactionAssistView& View,const FString& TriggerName);
    struct FScoreLine
    {
        FGuid ContenderId;
        FString Name;
        uint64 Kills=0;
        uint64 Deaths=0;
        uint64 Assists=0;
        bool bSelf=false;
    };
    // The hold-Tab scoreboard of that match: most kills first, then fewest deaths, then roster order. Names come from the
    // room roster; a contender no longer in it is shown as having left. Empty for another match's feed.
    LOCKDOWN_API TArray<FScoreLine> Scoreboard(const FLDKillFeedView& Feed,uint32 Generation,const FLDLobbyView& Lobby,const FGuid& Self);
    // Turf Rush (App Spec §2.2) guidance: the player's one goal now, the same on the top strip, the under-foot arrow and the
    // minimap. Spray: no emblem is out (the turf is open, or Wait while it is locked or closed until it reopens); Intercept:
    // another contender carries the emblem; Deliver: the player carries it; Pickup: it lies on the ground.
    enum class ETurfGoal : uint8 { None, Spray, Wait, Intercept, Deliver, Pickup };
    LOCKDOWN_API const TCHAR* TurfGlyph(ETurfGoal Goal);
    enum class EStageHint : uint8 { None, Flag, Turf, Gate, Arena, Escort };
    struct LOCKDOWN_API FStageHints
    {
        uint8 Told=0;
        EStageHint Pending=EStageHint::None;
        bool bCarrier=false;
        // Phase 2B F1: more than one flag is open (the stage card names the nearest-flag pointer).
        bool bMultiFlag=false;
        uint64 Serial=0;
        // Keep a blocked hint only while this same opening or emblem remains relevant.
        EStageHint Observe(const FLDPublicMatchView& Match,const FGuid& Self,int64 NowMs,bool bCanShow);
    };
    // One contender on the strip, in roster order: his seat, the emblems he delivered and his spray on the turf.
    struct FTurfSeatView
    {
        int32 Seat=INDEX_NONE;
        int32 Score=0;
        // His spray in [0,1] (running, or frozen by another contender's 画地 zone); below zero none.
        float Spray=-1.f;
        bool bSprayRunning=false;
        bool bSelf=false;
        // He carries the emblem now.
        bool bCarrier=false;
        // One delivery from the win with the emblem in hand (his plate glows gold).
        bool bMatchPoint=false;
    };
    // Turf Rush (App Spec §2.2) top-centre strip. Head names the goal (喷满拿章 / 等开圈 / 截住 / 送到栈桥 / 捡章); the strip
    // under it is every contender's avatar with WinScore pips over it (his deliveries) and, while sprays run, his spray as a
    // mini bar under it. Spray: the own spray bar with the floor ticks (SHOWDOWN spray floors over SprayMs). Wait: the
    // remainder until the turf opens or reopens. Intercept: the carrier's seat and the emblem's remaining life. Deliver: the
    // remaining life, the distance to the gate's edge and, inside the gate, the delivery as the own bar. Pickup: the
    // remaining life. GoalCm is where the arrow and the minimap point (the turf, the carrier's public marker, the gate, the
    // emblem on the ground); within GoalRadiusCm of it the arrow hides. Shown only while the final field runs.
    struct FTurfBarView
    {
        bool bShown=false;
        ETurfGoal Goal=ETurfGoal::None;
        FString Head;
        // The field guide's line (LDHudNext::PickFieldSite) leads with its site's own glyph; empty for the final's goals.
        FString Glyph;
        int32 SelfSeat=INDEX_NONE;
        int32 Score=0;
        int32 WinScore=0;
        TArray<FTurfSeatView> Seats;
        // The own spray (Spray) or the own delivery (Deliver) in [0,1]; below zero none.
        float OwnProgress=-1.f;
        // The own progress is a channel a hard control breaks (盾在人在 can hold it).
        bool bOwnChannel=false;
        // Spray: another contender's 画地 zone freezes the own spray (its bar greys).
        bool bOwnFrozen=false;
        // Spray: the floors as fractions of the spray, ascending.
        TArray<float> Floors;
        // Intercept: the carrier's seat.
        int32 CarrierSeat=INDEX_NONE;
        // Intercept, Deliver, Pickup: the emblem's remaining life in [0,1] (below zero unknown) and as m:ss; Wait: the
        // remainder until the turf opens as m:ss. Empty without a clock.
        float LifeLeft=-1.f;
        FString Countdown;
        // Deliver: the metres to the gate's edge ("38 m"), empty without the own feet or once inside.
        FString Distance;
        bool bCarrying=false;
        bool bDelivering=false;
        bool bGateFeedback=false;
        bool bHasGoal=false;
        FVector GoalCm=FVector::ZeroVector;
        float GoalRadiusCm=0.f;
        // The seats one delivery from the win that carry the emblem now (their plates glow gold).
        TArray<int32> MatchPointSeats;
        // Phase 4 A2: every contender with at least one delivered emblem (public turf scores), in roster order; the spine's
        // right end draws a compact seat-ink ◆ for each so the match point reads without Tab.
        TArray<int32> PointMarkSeats;
        // Phase 2F: the carried emblem's sonar pulse as the strip reads it (Intercept: the next pulse or the live exposure;
        // Deliver: the own exposure and overheat), and whether the own carry overheated.
        FString Sonar;
        bool bOwnOverheated=false;
    };
    // Phase 2F 声呐脉冲 (public view only): how a carried marker reads now. Ring is the 3.5 s countdown ring under the marker,
    // 1 right after a pulse down to 0 at the next one (below zero: no ring: not carried, live, or no clock). Tag is the plate's
    // word for it: the seconds to the next pulse, 实时 while live (reading at a gate), 过热 while overheated.
    struct FSonarLook
    {
        bool bShown=false;
        bool bLive=false;
        bool bOverheated=false;
        bool bZoneHeld=false;
        float Ring=-1.f;
        FString Tag;
    };
    LOCKDOWN_API FSonarLook SonarLook(const FLDCarrierPingView& Ping,bool bCarried,bool bClock,int64 NowMs);
    // Review1-B: the carrier's own countdown ring at his feet, 1 right after a pulse down to 0 at the next one; below zero
    // (no ring) for anyone else, while he shows live (reading, overheated) or without a pulse clock.
    LOCKDOWN_API float OwnSonarRing(const FLDCarrierPingView& Ping,bool bOwnCarrier,int64 NowMs);
    // The fading footprints the sonar leaves: each pulse's marker stays as an echo after the next pulse moved it, fading out
    // over one pulse period (its own NextPulseAtMs - PulseAtMs). Fed every frame with the public markers (Key: the emblem
    // serial, or the escort row); a key no longer carried forgets its pulses.
    struct LOCKDOWN_API FSonarEchoes
    {
        struct FEcho { uint64 Key=0; FVector At=FVector::ZeroVector; int64 FromMs=0; int64 FadeMs=0; };
        TArray<FEcho> Echoes;
        void Observe(uint64 Key,bool bCarried,const FVector& MarkerCm,const FLDCarrierPingView& Ping,int64 NowMs);
        // Opacity in [0,1] of an echo at NowMs (0 once faded).
        static float Alpha(const FEcho& Echo,int64 NowMs);
        void Reset(){Echoes.Reset();Last.Reset();}
        // B2: counts every new pulse of a carried marker that is not live (the place it came from in WaveAt).
        uint32 Waves=0;
        FVector WaveAt=FVector::ZeroVector;
    private:
        struct FLast { int64 PulseAtMs=0; int64 PeriodMs=0; FVector At=FVector::ZeroVector; };
        TMap<uint64,FLast> Last;
    };
    struct LOCKDOWN_API FTurfDefense
    {
        uint32 Match=0,Life=0;
        FGuid Self,Carrier;
        uint64 Serial=0;
        const TCHAR* Observe(const FLDPublicMatchView& Public,const FLDOwnerState& Own,const FVector* Feet,int64 NowMs);
    };
    // P1-C 圈界预警 (the own body only): the delivery circle the own carrier stands in now, a final gate while he carries the
    // emblem or the green-lit F3 dock while he carries the black box (both FLDTurfRush reads, the D0 rule: only stepping out
    // or an unheld stun clears the read). ToEdgeCm: the way left to its edge; bWarn within WarnCm of it; FacingRad: the plan
    // heading from its centre to the own feet (the arc of the edge facing him centres on it). Public facts and the own feet only.
    struct FRimTether
    {
        bool bShown=false;
        FVector CentreCm=FVector::ZeroVector;
        float RadiusCm=0.f;
        double ToEdgeCm=0.;
        bool bWarn=false;
        double FacingRad=0.;
    };
    LOCKDOWN_API FRimTether RimTether(const FLDPublicMatchView& Public,const FGuid& Self,const FVector& OwnFeet,double WarnCm);
    // The frames of one tether: Observe is true once, in the frame the own carrier's feet leave the circle it was shown in while
    // he still carries (the line snaps); a delivery, a drop or a death never snaps it.
    struct LOCKDOWN_API FRimTetherWatch
    {
        FRimTether Last;
        bool Observe(const FRimTether& Now,const FLDPublicMatchView& Public,const FGuid& Self,const FVector& OwnFeet);
        void Reset(){Last=FRimTether();}
    };
    // Every contender one delivery from the win who carries the emblem now (public scores and carriers), in emblem order.
    LOCKDOWN_API TArray<FGuid> MatchPointCarriers(const FLDPublicMatchView& Public);
    // OwnFeetCm (optional): the own body's feet, for the distance to the gate.
    LOCKDOWN_API FTurfBarView TurfBar(const FLDPublicMatchView& Public,const FGuid& Self,TFunctionRef<int32(const FGuid&)> SeatOf,bool bClock,int64 NowMs,
        const FVector* OwnFeetCm=nullptr);
    // One contender's spray on the final turf in [0,1] at NowMs (a running spray needs the clock); below zero none.
    LOCKDOWN_API float SprayFraction(const FLDSprayView& Spray,int64 SprayMs,bool bClock,int64 NowMs);

    // The band's four slots: the Q/W/E actives and the D dash.
    enum class EActionSlot : uint8 { Q, W, E, Dash };
    enum EActionBlock : uint32
    {
        ActionUnsynced=1<<0, ActionEmpty=1<<1, ActionCooldown=1<<3, ActionMomentum=1<<4,
        ActionControlled=1<<5, ActionDead=1<<6, ActionNotPlaying=1<<7, ActionServer=1<<8
    };
    struct FActionInput
    {
        EActionSlot Slot=EActionSlot::Q;
        bool bProjected=false;    // a current owner combat projection exists for this match and life
        bool bHasSource=false;    // an active is bound
        FString Name;             // display name of the bound definition
        FName DefinitionId;       // the bound definition, for the hover description
        int64 DamageFactorBp=10000;  // its card damage factors now (owner view)
        int64 NextCooldownMs=0;      // the cooldown its next release would issue after haste and cards; 0 when unknown
        FString IconId;           // the bound definition's icon (LDUIIcons); the dash's own icon for D
        int64 MomentumCostP2=0;
        int64 ReadyAtMs=0;        // this source's own track end on the authority clock
        int64 CooldownMs=0;       // duration last issued on this track, for the sweep only (one charge's recovery)
        int64 InstallmentMs=0;    // 分期: the part of CooldownMs the last release added for its momentum shortfall
        int32 Charges=1;          // the active's charges (LDCombatSourceRules::SkillCharges, D05's dash charges)
        int64 BlinkUntilMs=0;     // blink_back: the cooling key dashes back (free) until this authority time
        int64 QuickWitUntilMs=0;  // 脑子转得快: this skill's next release is cut until this authority time (0 = none)
        int32 RangeCm=0;          // the active's current reach (the dash distance for D)
        bool bControlled=false;   // an own control status forbids this entry kind
        FString ControlLabel;     // short specific control badge when controlled (e.g. "定身", "沉默", "眩晕")
        ELDCombatReject ServerReject=ELDCombatReject::None; // structured server unavailability reason
        FString ServerBlock;      // display text of the server's current reason; empty when none
    };
    struct FActionContext
    {
        FString KeyLabel;
        FString BuildKey;         // the 构筑 key as bound, for the empty-slot popup
        // The rest that opens an empty slot not unlocked yet (R1 W, R2 E); 0 when the slot is open (LDProgression::UnlockedSlots).
        int32 UnlockRest=0;
        bool bOwnContext=false;   // the local owner projection belongs to the current match and life
        bool bPlaying=false;
        bool bAlive=false;
        bool bInputCaptured=false;  // Combat's input half: menu/Settings, child confirmation or text edit, keys still held
        bool bClock=false;
        int64 NowMs=0;
        bool bMomentumKnown=false;
        int64 MomentumP2=0;
        // #147/#198: the owner's level and stats, so a skill's card text shows the numbers it has now.
        FCardStats Card;
    };
    struct FActionView
    {
        EActionSlot Slot=EActionSlot::Q;
        FString Key;
        FString Name;
        FString State;
        // Intent submission and execution limits are separate (MOVEMENT_INPUT_AND_CAMERA input ownership): blocks grey the slot and explain why, but an
        // explicit activation is still sent so the server decides, including protection removal and EmptySource.
        bool bCanSubmitIntent=false;
        uint32 ExecutionBlocks=0;
        int64 CooldownRemainingMs=0;
        float CooldownFraction=0.f;
        // 分期: the share of the face the remaining extra cooldown takes, the first part of the sweep to run down (0 = none).
        float InstallmentFraction=0.f;
        FString Countdown;        // CooldownText of the remainder; empty when not cooling
        FString Cost;             // the active's momentum cost rounded like the shown bar, number only, e.g. "30"; empty without one
        FString Gap;              // momentum short: the missing momentum, e.g. "差12" (SlotFace shows it only in a refused press's shake); empty otherwise
        FString LockBadge;        // short slot badge when controlled or phase-locked (e.g. "定身", "沉默", "眩晕", "禁"); empty otherwise
        FString Charges;          // a charged skill's ready charges, e.g. "2"; empty for a single-charge skill; the split dash's open segments
        FString IconId;           // the icon texture id (LDUIIcons); empty without a source
        FString Glyph;            // shown only when IconId has no texture: the name's first character; empty without a source
        // 脑子转得快 (Phase 2E): a bound Q/W/E whose next release takes the quick-wit cut now (another slot's hit armed it):
        // cyan arcs round the face until QuickWitUntilMs.
        bool bQuickWitArc=false;
    };
    LOCKDOWN_API FString ControlStatusBadge(TConstArrayView<FLDCombatStatusView> Statuses,uint8 ControlMask);
    LOCKDOWN_API FActionView Action(const FActionInput& Input,const FActionContext& Context);
    // Auto-empower: the short name of the host an empowered action takes (普攻, Q, W, E, D).
    inline FString EmpowerHostName(ELDCombatEntry Host)
    {
        switch(Host)
        {
        case ELDCombatEntry::Basic: return TEXT("普攻");
        case ELDCombatEntry::Q: return TEXT("Q");
        case ELDCombatEntry::W: return TEXT("W");
        case ELDCombatEntry::E: return TEXT("E");
        case ELDCombatEntry::Dash: return TEXT("D");
        default: return FString();
        }
    }
    // Slot look: the slot face says its state by colour alone (the tooltip keeps the words). A dead, unsynced or empty
    // slot outranks arming; an armed entry outranks its remaining limits, then control, cooldown, momentum and server reasons.
    enum class EActionLook : uint8 { Ready, Armed, Cooling, MomentumShort, Controlled, Empty, Blocked };
    LOCKDOWN_API EActionLook ActionLook(const FActionView& View,bool bArmed);
    // P3-A 一区一职 (the 84 px slot keeps its size): each zone of a slot face does one job. The centre shows exactly one thing,
    // by strict priority: the specific control tag (LockBadge: 定身 / 沉默 / 缴械 ..., never a generic lock picture), else the
    // cooldown seconds, else the rest that opens an unopened slot (UnopenedRest: R1 / R2); a cooldown under a control tag
    // shows its seconds beside the tag on the centre's one compact row (EdgeSeconds). The bottom-right corner always carries the effective momentum cost,
    // grey while the bar is short of it (never the danger red), and only while a refused press of a short slot shakes
    // (GapShakeAge in [0, SlotRefusalShakeSeconds); below zero: no shake) the missing momentum ("差N") instead. A slot short of
    // momentum dims as a whole (bDimmed, LDHUDStyle::SlotShortDim); no gap plate or refill line is drawn in the slot.
    enum class ESlotCentre : uint8 { None, Control, Cooldown, Unopened };
    enum class ESlotCorner : uint8 { None, Cost, CostShort, Gap };
    struct FSlotFace
    {
        ESlotCentre Centre=ESlotCentre::None;
        FString CentreText;
        FString EdgeSeconds;
        ESlotCorner Corner=ESlotCorner::None;
        FString CornerText;
        bool bDimmed=false;
    };
    constexpr double SlotRefusalShakeSeconds=.5;
    LOCKDOWN_API FSlotFace SlotFace(const FActionView& View,const FString& UnopenedRest,double GapShakeAge);
    // The slot face's fixed zones, in local px of its FaceSide square inside the Rule wide frame (the 84 px slot: an 80 px
    // face): the element badge top-left, the ready charges top-right, the main card's emblem flush in the bottom-left corner,
    // half the face a side, the cost flush in the bottom-right one (wide enough for 差NN) and the centre band between the
    // badge and cost rows for the one centre item (a cooldown at SlotCooldownFontPx, a control tag and its seconds on one row
    // at SlotControlFontPx, an unopened rest). Only the centre band runs over another zone: the emblem is a picture on the
    // face, under the cooldown mask, and the centre item stands over both. The dash cancel callout sits above the face.
    struct FSlotFaceLayout
    {
        FBox2D Element=FBox2D(ForceInit);
        FBox2D Charge=FBox2D(ForceInit);
        FBox2D Centre=FBox2D(ForceInit);
        FBox2D Emblem=FBox2D(ForceInit);
        FBox2D Cost=FBox2D(ForceInit);
        FBox2D DashCancelCapsule=FBox2D(ForceInit);
    };
    inline constexpr float SlotCooldownFontPx=26.f;
    inline constexpr float SlotControlFontPx=15.f;
    // The emblem picture's side, set in its brush and anchored in the Emblem zone's bottom-left corner. 32 px is the size
    // every editor build drew (its compiling placeholder), the accepted look; the package drew the 36 px zone before.
    inline constexpr float SlotEmblemIconPx=32.f;
    inline constexpr float DashCancelCapsuleW=52.f;
    inline constexpr float DashCancelCapsuleH=18.f;
    inline constexpr float DashCancelCapsuleGap=3.f;
    LOCKDOWN_API FSlotFaceLayout SlotFaceLayout(float FaceSide,float Rule);
    // The hover description of a slot, laid out like the growth panel's popups: the name, "<kind> [<key>] · <state>", then
    // the active's card sentence with the owner's current numbers, the targeting and the cost (the dash: its reach).
    struct FActionDetailView
    {
        FString Name;
        FString Summary;
        FString Body;
    };
    LOCKDOWN_API FActionDetailView ActionDetail(const FActionView& View,const FActionInput& Input,const FActionContext& Context,const FLDDemoContentDefinitions* Content);

    struct FObservedCard
    {
        FString Title;
        // Title's parts for the broadcast target card: the roster or creature name and a contender's public level (0 for none).
        FString Name;
        int32 Level=0;
        FResourceView Health;
        bool bMomentum=false;
        FResourceView Momentum;
        FString Statuses;
        // The same public statuses as icon squares: the picture (or the name's first character), green when it helps the
        // bearer and red when it hurts, stacks over 1 in the corner; the name, stacks and remaining time are the tooltip.
        struct FStatusChip
        {
            FString IconId;
            FString Glyph;
            FString Tip;
            bool bPositive=true;
            uint8 Stacks=1;
            // A hard control (StatusIsHardControl): FoldStatusChips never folds it.
            bool bControl=false;
            // FoldStatusChips' "+N" chip: Glyph is "+N", Tip lists every folded status.
            bool bFolded=false;
            // A timed status: its id and the time left at the sample (ms); -1 untimed. The card's ring and seconds read them.
            uint8 StatusId=0;
            int64 RemainingMs=-1;
        };
        TArray<FStatusChip> StatusChips;
        // A visible contender's Q/W/E actives (#112 §10, #198 single level): key, display name and icon; never cooldowns.
        // A visible contender's Q/W/E: its delivery (name and icon) and the elements its build cards bring, never the cards.
        // Element: the main one (ELDDemoElement; 0 = none) for the badge; Elements names every one for the tooltip.
        struct FActiveChip
        {
            FString Key;
            FString Name;
            FString IconId;
            uint8 Element=0;
            FString Elements;
            bool bEmpty=true;
        };
        bool bActives=false;
        FActiveChip Actives[3];
        // P3-A compact card: the public shield as a share of the maximum health (LDObservation::ShieldBar, 0 without a known
        // health), the public cue flags (免控 / 站稳, LDObservation::ECueFlags) and the contender's held milestone top tiers by
        // name (MilestoneTopMask, public; the lower tiers never reach an observer).
        float Shield=0.f;
        uint16 CueFlags=0;
        TArray<FString> TopMilestones;
    };
    // SC-07 whitelist only: name, level, HP, MP, public statuses and the Q/W/E actives.
    LOCKDOWN_API FObservedCard ObservedCard(const FLDObservedUnitView& Unit,const FString& ContenderName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec);
    LOCKDOWN_API FString ObservedUnit(const FLDObservedUnitView& Unit,const FString& ContenderName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec);
    // The target card's status row within MaxShown squares: harmful statuses (control among them) before helpful ones, each
    // group in its own order; past the budget the rest fold into one "+N" square whose tooltip names them all. None is lost.
    LOCKDOWN_API TArray<FObservedCard::FStatusChip> FoldStatusChips(TConstArrayView<FObservedCard::FStatusChip> Chips,int32 MaxShown);
    // P3-A compact target card: only the key public states, no status wall. Hard controls first (never folded), then the
    // protections that change what a hit does (架招 Braced, 复活保护) and the public short windows (免控, 站稳, 急眼了 from
    // CueFlags); at most MaxShown of them (more only when hard controls alone exceed it), then one "+N" square for every
    // other public status and any key state past the budget, its tooltip naming them all. None is lost.
    LOCKDOWN_API TArray<FObservedCard::FStatusChip> KeyStatusChips(const FObservedCard& Card,int32 MaxShown);
    // P3-A 顶栏: the top-centre stack in 1080p units. With the final's broadcast spine it stands at SafeTop, TopSpineH tall,
    // and the target card TopRowGap under it; without, the card takes SafeTop. Spine and card never overlap and the whole
    // stack stays within LDHUDStyle::TopStackMaxH.
    struct FTopStack
    {
        float SpineTop=0.f;
        float SpineBottom=0.f;
        float CardTop=0.f;
        float CardBottom=0.f;
    };
    LOCKDOWN_API FTopStack TopStack(bool bSpine,float SafeTop);

    // Screen zones (VISION_AND_UI.md 界面分区与共存): pure placement rules, in one screen space.
    // An explanation of Size for Source: above it, below it, right of it, left of it (each kept on screen inside Edge), the first
    // that covers neither Source nor any Avoid box; else Dock (a fixed explanation dock, its top-left) when that is clear;
    // else whichever of them covers the least.
    struct FExplainPlace
    {
        FVector2D TopLeft=FVector2D::ZeroVector;
        bool bDocked=false;
        // Some Avoid box is still covered (no candidate was clear).
        bool bCovers=false;
    };
    LOCKDOWN_API FExplainPlace PlaceExplanation(const FBox2D& Source,const FVector2D& Size,const FVector2D& Screen,TConstArrayView<FBox2D> Avoid,
        float Gap,float Edge,const FVector2D& Dock);
    // The centre nearest Wanted for a body of HalfExtent that stays on screen inside Edge and covers no Avoid box, searched
    // on rings of Step; Wanted (kept on screen) when nothing within the screen is clear.
    LOCKDOWN_API FVector2D AvoidingCentre(const FVector2D& Wanted,const FVector2D& HalfExtent,const FVector2D& Screen,TConstArrayView<FBox2D> Avoid,
        float Edge,float Step);
    // An off-screen goal's edge marker: the arrow's tip Inset inside the screen's edge along To (the goal's direction from the
    // screen's middle, non-zero), Dir the arrow's direction, and the chip (ChipSize) Gap inward of the tip. A chip that would
    // cover an Avoid box (the HUD chrome) moves to the nearest clear spot and the arrow moves with it, still along To.
    struct FEdgeMarkPlace
    {
        FVector2D Tip=FVector2D::ZeroVector;
        FVector2D Dir=FVector2D::ZeroVector;
        FVector2D ChipCentre=FVector2D::ZeroVector;
    };
    LOCKDOWN_API FEdgeMarkPlace EdgeMarkPlace(const FVector2D& To,const FVector2D& Screen,const FVector2D& ChipSize,TConstArrayView<FBox2D> Avoid,
        float Inset,float Gap);
    // APP_SPEC §7 通知三层 ②: which row of a full personal lane gives way to an incoming line (tones in ULDHUD::ENoticeTone
    // order, oldest row first). Keep ranks: a plain line or a card trigger 0, a gain 1, a milestone 2, a refusal 3, a
    // first-match hint 4. The oldest row of the lowest rank present leaves when that rank is no higher than the incoming
    // line's; otherwise INDEX_NONE (the incoming line is not told).
    LOCKDOWN_API int32 NoticeKeepRank(uint8 Tone);
    LOCKDOWN_API int32 LaneEvictIndex(TConstArrayView<uint8> Tones,uint8 Incoming);
    // In combat the lane keeps only what concerns the fight (combat HUD review, PO 2026-12-12): a gain (points, packs,
    // commission progress) and a first-match hint wait for the calm; refusals, milestones, plain feedback and card triggers
    // show at once.
    LOCKDOWN_API bool NoticeWaitsForCalm(uint8 Tone);
    // The gains that waited, told as one line once the fight is over: each distinct line once in arrival order, a repeat as ×N.
    LOCKDOWN_API FString MergeCalmNotices(TConstArrayView<FString> Lines);
    // Momentum's combat measure for the lane: a combat event within MOMENTUM.IdleDelayMs. The owner view carries the last
    // build-unsafe instant as BuildSafeAtMs (that instant plus BuildSafeWindowMs), the nearest public stand-in.
    LOCKDOWN_API bool LaneInCombat(const FLDCombatOwnerView* Combat,int64 BuildSafeWindowMs,int64 IdleDelayMs,int64 NowMs);
    // A build page's line that reports a command not submitted, refused or not applied, told in the refusal tone.
    LOCKDOWN_API bool NoticeIsRefusal(const FString& Text);
    // Holding the scoreboard key: the board replaces the build page; while the C ring is open the board waits for C's
    // release (the ring's draft is neither dropped nor committed early).
    enum class EScoreboardHold : uint8 { None, Board, ReleaseRing };
    LOCKDOWN_API EScoreboardHold ScoreboardHold(bool bKeyDown,bool bInputCaptured,bool bRingActive);

    // Typed parameters of approved content (CONTENT 12.5): prose comes from the display table, numbers only from the
    // immutable snapshot fields, formatted here without recomputing any battle formula.
    LOCKDOWN_API FString StatLine(const FLDDemoStatBonus& Stat);
    // Empty for an op with no line of its own (its card's sentence states it); never an id or a placeholder.
    LOCKDOWN_API FString EffectLine(const FLDDemoEffectDefinition& Effect);
    LOCKDOWN_API FString TargetLine(const FLDDemoTargetDefinition& Target, TOptional<double> EffectiveRangeCm = {});
    // The momentum cost and cooldown line of an active's value set.
    LOCKDOWN_API FString CostLine(const FLDDemoAbilityValues& Values);
    // #198 growth panel: one active of the current offer, a pending blueprint or a learned slot, rendered for the owner's
    // current level and stats. Card faces show the icon, the name, the sentence and the targeting/cost line; the hover popup
    // adds the keyword explanations.
    struct FActiveCardView
    {
        FName DefinitionId;
        FString Name;
        // Display-table icon reference (empty without a display row), drawn through LDUIIcons; Glyph (the name's first
        // character) shows only when that texture is missing.
        FString IconId;
        FString Glyph;
        // The one-sentence rule with this level's numbers, as rich text with the keywords in <b>…</>, and its plain twin.
        FString Sentence;
        FString SentencePlain;
        // "<b>关键词</>：解释" for every keyword the sentence uses, in glossary order.
        TArray<FString> Keywords;
        FString Target;
        FString Cost;
        // False when the catalog has no such active or display row; Sentence then says so instead of inventing a face.
        bool bKnown=false;
    };
    LOCKDOWN_API FActiveCardView ActiveCard(FName DefinitionId,const FLDDemoContentDefinitions* Content,const FCardStats& Stats,
        int64 CooldownMs=0);
    // One of the point-bought stats (#198) with the points the owner allocated to it and its per-point text.
    struct FStatRowView
    {
        FName StatId;
        FString Name;
        FString IconId;
        FString Glyph;
        FString PerPoint;
        int32 Points=0;
        bool bKnown=false;
    };
    LOCKDOWN_API FStatRowView StatRow(const FLDDemoStatDefinition& Stat,int32 Points,const FLDDemoContentDefinitions* Content);
    // The points the own progression allocated to StatId; 0 when it lists none.
    LOCKDOWN_API int32 StatPointsOf(const FLDProgressionView& Progression,FName StatId);
    // Success feedback needs a complete, applied allocation for this match and life.
    LOCKDOWN_API bool AppliedStatFeedback(const FLDBuildReceipt& Receipt,uint32 Match,uint32 Life,uint64 Request,int32 StatCount);
    // One attribute a point of a stat raises: its name, its current final value from the own projection ("?" while the
    // projection lacks it) and the gain of one point ("+2.5", "+2%", "+0.08/s").
    struct FStatEffectView
    {
        FString Attribute;
        FString Current;
        FString PerPoint;
    };
    // Every attribute in Stat's per-point list, in that order (the stat icon's hover popup).
    LOCKDOWN_API TArray<FStatEffectView> StatEffects(const FLDDemoStatDefinition& Stat,const TArray<FLDCombatAttributeRowView>& Attributes);
    // Live before->after secondary stat preview, the stat's milestone ladder (its points count installed cards) with the tier
    // a step would unlock, and the tier a refund would lose.
    struct FStatHoverPreview
    {
        FString DeltaSummary;
        TArray<FString> AttributeLines;
        // "●●○ 15/26 · 下一档【回本】", or the held top tier.
        FString MilestoneProgress;
        // The next tier's rule, or the top tier's once all three are held: "【回本】用生命付出的代价……".
        FString MilestoneRule;
        // "将解锁【回本】" when the add step crosses a threshold.
        FString UnlockNotice;
        FString RefundWarning;
        int32 Tier=0;
        bool bMilestoneLossWarning=false;
        // The own attribute rows (Attributes) with each final value the step projects to (the authoritative projection; empty
        // without a content snapshot): what a card's own stat point does to the stats its numbers scale with.
        TArray<FLDCombatAttributeRowView> AfterAttributes;
    };
    // bPermanent: before and after on the permanent build alone (no timed bonus, slow or conditional term; PV-04).
    LOCKDOWN_API FStatHoverPreview StatHoverPreview(const FLDDemoStatDefinition& Stat,int32 CurrentPoints,int32 AddStep,int32 RefundStep,
        bool bCanRespec,const TArray<FLDCombatAttributeRowView>& Attributes,const FLDDemoContentDefinitions& Content,
        const FLDDemoContentSnapshot* ContentSnapshot=nullptr,const FLDProgressionView* Progression=nullptr,
        const FLDCombatOwnerView* Combat=nullptr,bool bPermanent=false);
    // ---- Stat milestones (APP_SPEC §4, §7): every rule's sentence reads its numbers from MILESTONE.*.
    // The own points per stat that count toward milestones: allocated plus one per installed card naming the stat.
    LOCKDOWN_API LDMilestones::FStatPoints OwnMilestonePoints(const FLDProgressionView& Progression,const FLDDemoContentDefinitions& Content);
    // Tier (1..3) of a stat: "回本".
    LOCKDOWN_API FString MilestoneName(ELDMilestoneStat Stat,int32 Tier);
    // That tier's one sentence.
    LOCKDOWN_API FString MilestoneRule(const FLDDemoContentParameters& Parameters,ELDMilestoneStat Stat,int32 Tier);
    // The in-match menu's rule reference (APP_SPEC §7): one page per tab, each a few short lines; reactions and milestone
    // tiers read the content and terms, never a written number. RulesTabFor picks the tab of the current phase (a timed field
    // segment opens on 野外, the field events' rules).
    enum class ERulesTab : uint8 { Flow, Field, Build, Elements, Reactions, Stats, Final, Count };
    LOCKDOWN_API FString RulesTabName(ERulesTab Tab);
    LOCKDOWN_API ERulesTab RulesTabFor(ELDMatchPhase Phase,bool bFinal);
    LOCKDOWN_API TArray<FString> RulesPage(ERulesTab Tab,const FLDDemoContentDefinitions* Content);
    // "【回本】【接盘】": the tiers held at Before and not at After (bGains false), or the reverse (bGains true); empty when none.
    LOCKDOWN_API FString MilestoneShift(const FLDDemoMilestoneParameters& Parameters,const LDMilestones::FStatPoints& Before,
        const LDMilestones::FStatPoints& After,bool bGains);
    // One line per tier gained between two tier sets, for the unlock toast: "体格二档【回本】：……".
    LOCKDOWN_API TArray<FString> MilestoneUnlockNotices(const FLDDemoContentParameters& Parameters,const FLDMilestoneTiers& Before,
        const FLDMilestoneTiers& After);
    // One line per tier lost between two tier sets (a refund, an uninstall, a delivery change): "失去 体格二档【回本】".
    LOCKDOWN_API TArray<FString> MilestoneLossNotices(const FLDMilestoneTiers& Before,const FLDMilestoneTiers& After);
    // The one cue of a tier change between two tier sets: the highest tier newly opened (MilestoneTier1..3), else MilestoneLost
    // when any tier closed, else None.
    LOCKDOWN_API ELDAudioCue MilestoneCue(const FLDMilestoneTiers& Before,const FLDMilestoneTiers& After);
    // The shield beside the health figure: "护盾 120", with 千层's cap "护盾 120/300".
    LOCKDOWN_API FString ShieldAside(double ShieldPoints,const FLDCombatOwnerView* Combat);
    // 盾在人在 on an own channel bar: None without the top tier, Held while the shield meets the need, Broken below it.
    enum class EChannelShield : uint8 { None, Held, Broken };
    LOCKDOWN_API EChannelShield ChannelShield(const FLDCombatOwnerView* Combat);
    // The one-line milestone notices since the last frame of this match (游斗, 接盘, 掏兜), oldest first.
    struct FMilestoneNoticeCounts { uint32 LeashHeld=0; uint32 Takeovers=0; uint32 Knocked=0; uint32 KnockedOff=0;
    uint32 ZoneChannelHolds=0; uint32 HeavyCarryCuts=0; uint32 Boosts=0; };
    LOCKDOWN_API TArray<FString> MilestoneNotices(const FMilestoneNoticeCounts& Before,const FMilestoneNoticeCounts& After);
    // The cue of those notices: a takeover (接盘) or an emblem the player knocked off (掏兜); None for the others.
    LOCKDOWN_API ELDAudioCue MilestoneNoticeCue(const FMilestoneNoticeCounts& Before,const FMilestoneNoticeCounts& After);
    // The active in Q/W/E slot Slot, or None.
    LOCKDOWN_API FName ActiveInSlot(const FLDProgressionView& Progression,uint8 Slot);
    // "Q", "W" or "E": the server's slot name (widget names, observed contenders).
    LOCKDOWN_API FString SlotKey(uint8 Slot);
    // The key the own player presses for each server slot, as the HUD shows it: the player's bindings and local slot order
    // decide it, so text that names an own slot reads the same key as the HUD slot. Unset entries read as SlotKey.
    struct FSlotKeys
    {
        FString Keys[3];
        // The action-bar position (0..2, left to right) each server slot sits at after the player's local slot order.
        int32 Visual[3]={0,1,2};
        LOCKDOWN_API FString Of(uint8 Slot) const;
        bool operator==(const FSlotKeys& Other) const
        {
            return Keys[0]==Other.Keys[0]&&Keys[1]==Other.Keys[1]&&Keys[2]==Other.Keys[2]
                &&Visual[0]==Other.Visual[0]&&Visual[1]==Other.Visual[1]&&Visual[2]==Other.Visual[2];
        }
    };
    // What the own contender may do with its build right now, judged like the server judges a commit (LDProgression's
    // CommandGate over the build stage of the public match, LDProgression::StageForPublic, and the own life phase). A hint
    // only: the server decides each command. Each Blocked line names the reason ("阵亡中", "休息时才能用"); empty when
    // allowed. #222: allocating and installing are open at all times of a running match.
    struct FBuildGateView
    {
        bool bCanAllocate=false;
        FString AllocateBlocked;
        // SetDelivery on a Q/W/E slot.
        bool bCanDeliver=false;
        FString DeliverBlocked;
        // The shop and respec are open in the living rest planning window, or throughout the final.
        bool bCanShop=false;
        FString ShopBlocked;
        bool bCanRespec=false;
        FString RespecBlocked;
        // A card offer's pick, skip, reroll and lock (field or rest, alive or dead).
        bool bCanCardOffer=false;
        FString CardOfferBlocked;
        // The stage is a rest (open or locked): the panel shows the rest services, enabled or with their reasons.
        bool bInRest=false;
        // On the field, resting in a dorm out of combat: a blueprint may replace a learned skill here.
        // Installing, moving and uninstalling a card, as growth gates them (LDProgression::InstallGate).
        bool bCanInstall=false;
        FString InstallBlocked;
    };
    LOCKDOWN_API FBuildGateView BuildGate(LDProgression::EMatchStage Stage,ELDLifePhase LifePhase);
    // The player-facing why of a refused or stored build step.
    LOCKDOWN_API FString BuildBlockedText(ELDGrowthReason Reason);
    // The result line of an applied build receipt: 已学到 Q：名称, 已存为图纸：名称（原因）, the points added and left, a rest
    // service's result (the NPC points paid, the respec refund, the replaced or forgotten active), or a card taken (installed
    // or kept with the reason), installed, removed, skipped or rerolled. Keys names a learned or replaced slot.
    LOCKDOWN_API FString BuildReceiptText(const FLDBuildReceipt& Receipt,const FLDDemoContentDefinitions* Content,const FSlotKeys& Keys=FSlotKeys());
    // The interface cue of an applied build command, played when its receipt arrives (build sounds follow the receipt, never
    // the click). None for the point allocation (the ring plays UIAddPoint) and the reroll (the new offer plays UIOfferDeal).
    LOCKDOWN_API ELDAudioCue BuildAppliedCue(ELDBuildCommandKind Kind);
    // 火 / 水 / 电.
    LOCKDOWN_API FString ElementName(ELDDemoElement Element);
    // A card's UI key: its definition id numbered with its serial (FName number), so copies of one definition stay apart
    // while every widget keys on an FName. CardDefinition and CardSerial read a key back.
    LOCKDOWN_API FName CardKey(FName Definition,uint16 Serial);
    LOCKDOWN_API FName CardDefinition(FName Key);
    LOCKDOWN_API uint16 CardSerial(FName Key);
    LOCKDOWN_API const FLDCardInstanceView* FindCard(const FLDProgressionView& Progression,FName Key);
    LOCKDOWN_API const FLDDemoCardDefinition* CardDefinitionOf(const FLDDemoContentDefinitions* Content,FName KeyOrId);
    // How many copies of Definition the own view owns.
    LOCKDOWN_API int32 OwnedCopies(const FLDProgressionView& Progression,FName Definition);
    // A card's face: icon, name, its form and type (the frame's shape) and its display sentence with the owner's level grown
    // numbers (like an active's).
    struct FCardFaceView
    {
        FName DefinitionId;
        FString Name;
        FString IconId;
        FString Glyph;
        FString Sentence;
        FString SentencePlain;
        TArray<FString> Keywords;
        // P3-D: the face's bottom foot line ("可装技能 · 装本体改为第二拳起挂烫") and the hover's dark supplementary line (the
        // edge cases the two-line sentence leaves out), plain text from the display row; empty when the card has none.
        FString Foot;
        FString Detail;
        // The popup's category line: "普攻 · 触发 · +1 体格".
        FString KindLine;
        // The stat one installed copy adds a point to (drawn with LDRingPaint::StatGlyph).
        FString StatId;
        ELDCardForm Form=ELDCardForm::Body;
        ELDCardType Type=ELDCardType::Trigger;
        // Installing it asks for an element first (Y25).
        bool bChooseElement=false;
        // False when the catalog has no such card or display row.
        bool bKnown=false;
    };
    LOCKDOWN_API FCardFaceView CardFace(FName DefinitionId,const FLDDemoContentDefinitions* Content,const FCardStats& Stats);
    // The stat id ("stat_physique") one installed copy of a card adds a point to; empty when unknown.
    LOCKDOWN_API FString CardStatId(const FLDDemoContentDefinitions* Content,FName KeyOrId);

    // The card storage (APP_SPEC §7): the owned cards not installed, and the equipped columns Q, W and E by server slot,
    // 冲刺(D) and 本体 (which carries the basic attack); each installed card sits in the column of its target. Copies of one
    // card in one place show as one face with a ×n badge. Local presentation over the own progression view only; the server decides every command.
    enum class EStorageColumn : uint8 { Body=0, SlotQ=1, SlotW=2, SlotE=3, Dash=4 };
    constexpr int32 StorageColumnCount=5;
    // The board's left-to-right order: Q, W, E, 冲刺, 本体.
    LOCKDOWN_API EStorageColumn BoardColumn(int32 Position);
    // The column's short label: Q, W, E, D, 本体.
    LOCKDOWN_API FString ColumnLabel(EStorageColumn Column);
    // The column of a learned active's server slot 0..2.
    LOCKDOWN_API EStorageColumn SlotColumn(uint8 Slot);
    // The column of a card form (a skill card: the learned skill's slot column).
    LOCKDOWN_API bool CardColumn(const FLDProgressionView& Progression,ELDCardTargetKind Kind,FName Active,EStorageColumn& OutColumn);
    struct FEquippedView
    {
        // The first copy's key; Keys lists every copy in the place (serial order), Copies their count.
        FName Card;
        TArray<FName> Keys;
        int32 Copies=1;
        // Y25's chosen element ("火"); empty otherwise.
        FString Note;
    };
    struct FStorageColumnView
    {
        EStorageColumn Column=EStorageColumn::Body;
        // 普攻, 本体, 冲刺, or 空技能槽 for an empty slot; empty for a held slot, whose place is its Active's name.
        FString Title;
        // A slot column: its learned active; None for an empty slot (which takes nothing), the basic, the body and the dash.
        FName Active;
        TArray<FEquippedView> Entries;
    };
    struct FStoredView
    {
        // The first copy's key and every copy's.
        FName Card;
        TArray<FName> Keys;
        int32 Copies=1;
        // Received since the player last looked (the stack's badge).
        bool bFresh=false;
    };
    struct FStorageView
    {
        // Owned cards not installed, one entry per definition, in serial order of their first copy.
        TArray<FStoredView> Stored;
        // Of those, the entries never looked at yet.
        int32 Fresh=0;
        // Installed cards and the level's capacity (LDProgression::CardCapacity); every copy takes one.
        int32 Installed=0;
        int32 Capacity=0;
        // StorageColumnCount columns in EStorageColumn order.
        TArray<FStorageColumnView> Columns;
    };
    LOCKDOWN_API FStorageView CardStorage(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,
        const TSet<FName>* Seen=nullptr);
    // One place a card may be dropped now: a column with its install target. Y25 still asks for one of Elements. A replace
    // drop lands on the tile of the installed card Replacing (Host), which goes back to the library in the same commit.
    struct FCardDrop
    {
        EStorageColumn Column=EStorageColumn::Body;
        FName Host;
        ELDCardTargetKind Kind=ELDCardTargetKind::None;
        FName TargetId;
        TArray<ELDDemoElement> Elements;
        FName Replacing;
    };
    // Every place the card Key may be dropped now (its form's columns: the basic, each learned skill, the dash or the body),
    // judged by growth's install rule (LDProgression::CheckInstall, the server's); none past the capacity for a stored card (a
    // move frees its own slot). Empty for an unknown card.
    LOCKDOWN_API TArray<FCardDrop> CardDrops(FName Key,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content);
    // The atomic replace drops of a stored card on a full workshop (the server's InstallCard with ReplacingSerial): one on the
    // tile of each installed card in a column the card takes.
    LOCKDOWN_API TArray<FCardDrop> ReplaceDrops(FName Key,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content);
    // Atomic replace drops in a specific column: one per installed card of the column that the stored card may replace, judged
    // by the install rule with that card taken off first (as InstallCard with ReplacingSerial does), so a full build or an
    // exclusive card it replaces is no refusal.
    LOCKDOWN_API TArray<FCardDrop> ColumnReplaceDrops(FName Key,EStorageColumn Column,const FLDProgressionView& Progression,
        const FLDDemoContentDefinitions* Content);
    // The drop of Drops a pointer over Column (and over the installed Host there, or None) selects: the host's own drop when
    // it takes one, else the column's own; null when neither does.
    LOCKDOWN_API const FCardDrop* FindDrop(const TArray<FCardDrop>& Drops,EStorageColumn Column,FName Host);
    // Whether every capacity slot holds an installed card.
    LOCKDOWN_API bool WorkshopFull(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content);
    // 淫人王's limits (FLDBrawlBuild): the workshop has room, but every place that would take the card is at its own limit.
    LOCKDOWN_API bool PlacesFull(FName Definition,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content);
    // Why the card Key cannot go on the learned skill shown in Column (InstallFitReason); empty when it can, or when Column
    // holds no learned skill.
    LOCKDOWN_API FString InstallRefusal(FName Key,EStorageColumn Column,const FLDProgressionView& Progression,
        const FLDDemoContentDefinitions* Content);
    // The full-build line of a stored card that has no place now (with or without a card to replace); empty otherwise.
    LOCKDOWN_API FString StoredPlaceText(FName Key,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content);

    // Crafted skills (白板技能合成, docs/systems/COMBAT_AND_GROWTH.md): a crafted Q/W/E skill is its delivery blank
    // (FLDDemoAbilityDefinition::bCrafted) plus the build cards installed on it. Nothing here names a crafted ability id: the
    // blank's flag, its target mode and the installed cards decide.
    // The catalog's crafted ability Active; null for a fixed or unknown active.
    LOCKDOWN_API const FLDDemoAbilityDefinition* CraftedAbility(const FLDDemoContentDefinitions* Content,FName Active);
    // The build cards installed on Active in the own view, one definition id per copy, in serial order.
    LOCKDOWN_API TArray<FName> InstalledBuildCards(const FLDProgressionView& Progression,FName Active,const FLDDemoContentDefinitions* Content);
    // The element each of InstalledBuildCards was installed with, in the same order (None for a card without a choice).
    LOCKDOWN_API TArray<ELDDemoElement> InstalledBuildElements(const FLDProgressionView& Progression,FName Active,
        const FLDDemoContentDefinitions* Content);
    // InstalledBuildCards and InstalledBuildElements in one pass, with each copy's definition (never null).
    struct FInstalledBuild
    {
        TArray<FName> Cards;
        TArray<ELDDemoElement> Elements;
        TArray<const FLDDemoCardDefinition*> Definitions;
    };
    LOCKDOWN_API FInstalledBuild InstalledBuild(const FLDProgressionView& Progression,FName Active,const FLDDemoContentDefinitions* Content);
    // Whether Active sits in a slot of the own view set to 非攻击.
    LOCKDOWN_API bool IsNonAttack(const FLDProgressionView& Progression,FName Active);
    // Phase 2E action cards on the own build: the first Op effect of a build card installed on Active (null without one),
    // and whether a bound Q/W/E carries one.
    LOCKDOWN_API const FLDDemoEffectDefinition* SkillCardEffect(const FLDProgressionView& Progression,FName Active,
        const FLDDemoContentDefinitions* Content,ELDDemoEffectOp Op);
    LOCKDOWN_API bool HoldsSkillCardOp(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,ELDDemoEffectOp Op);
    // 手感火热 (Phase 2E): the gold ticks of a skill's sweet spot (Sweet: its sweet_spot effect) on its aim preview, the same
    // measures the authority judges (LDCombatSourceRules::InSweetSpot). A flight's band runs along its aim from FlightFromCm
    // (flight_ratio of its range ReachCm) to FlightToCm (the range); a landing's inner_ratio ring of its radius RadiusCm round
    // the landing point, and a self area's band from outer_ratio of its radius to its rim round the feet, are RingsCm. A
    // locked skill draws none (its back hit shows when it lands). Empty without a positive measure.
    struct FSweetSpotTicks
    {
        double FlightFromCm=-1.,FlightToCm=-1.;
        TArray<double,TInlineAllocator<2>> RingsCm;
        bool IsEmpty() const { return FlightToCm<0.&&RingsCm.IsEmpty(); }
    };
    LOCKDOWN_API FSweetSpotTicks SweetSpotTicks(ELDDemoTargetMode Mode,const FLDDemoEffectDefinition& Sweet,double ReachCm,double RadiusCm);
    // A crafted skill's release terms for an owner at Level: the blank grown like its card text (G(L), rank 1), each card's
    // level-grown payload and bound cost folded in by LDSkillCraft::AddCopy (the growth LDSkillCraft::Compose applies), and
    // the cards' reshape area; on a 非攻击 slot (bNonAttack) its direct damage zeroed, its cost share and its delivery's
    // compensation (LDSkillCraft::ApplyNonAttack/AddNonAttack). Other card modifiers on the skill (reshape ...), haste
    // and the cooldown floor stay with the server's entry view (FActionInput). bValid false with Error for an unknown card or
    // one the delivery cannot carry.
    struct FCraftTerms
    {
        bool bValid=false;
        FString Error;
        FLDDemoAbilityValues Values;
        FLDDemoTargetDefinition Target;
        int64 WindupMs=0;
        int64 AreaBp=10000;
        // With a release state (CraftTerms' Release): its growth as the authority applies it at release
        // (LDCombatSourceRules::ApplyReleaseGrowth): all_in, charge and the low-health amp, and the damage package multiplier
        // the hits settle with (at most x10, bPackageClamped). 10000 each without one.
        int64 AllInBp=10000,ChargeBp=10000,AmpBp=10000,PackageBp=10000;
        // The ruleset's share of every heal and shield (FLDBrawlBuild::SustainBp).
        int64 SustainBp=10000;
        bool bPackageClamped=false;
        // A release paid in health instead of momentum (build_blood_pact: HPCostBpPerMomentum).
        bool bHealthCost=false;
        // 势大力沉 (FLDCombatActiveTerms::KineticDamageBp, KineticPushBp): the flight damage and first-contact push its speed
        // above the slot's blank adds (bp).
        int64 KineticDamageBp=0,KineticPushBp=0;
        // 王牌·E's native empowerment (FLDCombatActiveTerms::bAceEmpowered): a heavy move whatever it carries.
        bool bAce=false;
    };
    // Final: the owner's final attributes, which the cards that grow with a stat (stat_scale: 膀大腰圆, 助跑) read; null
    // without them (those cards then add nothing). Release: the owner's state at release (momentum paid, health), which the
    // release-time cards read; null for the compiled terms alone. Elements: the element each of Cards holds (as
    // InstalledBuildElements; empty: none chose one), which a recipe asking for one reads, so the preview completes the same
    // recipe (LDSkillCraft::SkillRecipe) the server compiles. Points: the owner's projected points of each stat, which the
    // blank's five-stat scale reads (LDCombatSourceRules::BlankScaleTermP2); null reads as none.
    LOCKDOWN_API FCraftTerms CraftTerms(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,uint8 Level,
        TConstArrayView<FName> Cards,bool bNonAttack=false,const FLDProjectedAttributes* Final=nullptr,
        const LDCombatSourceRules::FLDReleaseGrowthInput* Release=nullptr,TConstArrayView<ELDDemoElement> Elements={},
        const LDMilestones::FStatPoints* Points=nullptr);
    // One release of a crafted skill against the owner's stats (zero where it has none).
    struct FCraftNumbers
    {
        // The hit's one damage package now (after FCardStats::DamageFactorBp).
        int64 DamageP2=0;
        // The elements the hit applies, in element order.
        TArray<ELDDemoElement> Elements;
        int32 Burn=0;
        int32 Breach=0;
        int64 SlowBp=0;
        int64 SlowMs=0;
        int64 StunMs=0;
        double KnockbackCm=0.;
        // The self area's or ground impact's radius after reshape; 0 without an area.
        double RadiusCm=0.;
        int64 ImpactDelayMs=0;
        double RangeCm=0.;
        double FlightSpeedCmPerSec=0.;
        // 势大力沉: the flight damage its speed adds on a hit (bp; one multiplier with 让子弹飞, SKILL.FlightDamageCap).
        int64 KineticDamageBp=0;
        int64 MomentumCostP2=0;
        // Paid in health instead (FCraftTerms::bHealthCost): MomentumCostP2 is the nominal cost, no momentum is taken.
        bool bHealthCost=false;
        int64 CooldownMs=0;
        int64 WindupMs=0;
        // Displacement and momentum riding on the hit: a pull (toward the caster, or the impact's centre) replaces the
        // knockback; a dash back moves the caster.
        double PullCm=0.;
        bool bPullCenter=false;
        double DashBackCm=0.;
        int64 MomentumGainP2=0;
        int64 MomentumStealP2=0;
        // On the caster at release: the shield (whole max HP for its max-HP part) and its time, the heal, a slow dispel.
        int64 ShieldP2=0;
        int64 ShieldMs=0;
        int64 HealP2=0;
        bool bDispelSlow=false;
        // Creations: one zone (its radius, time, pulses and what each pulse does), the bag wall and the contact trap.
        double ZoneRadiusCm=0.;
        int64 ZoneMs=0;
        int32 ZonePulses=0;
        int64 ZoneDamageP2=0;
        int64 ZoneSlowBp=0;
        int32 ZoneBurn=0;
        bool bZoneWet=false;
        int64 BagMs=0;
        int64 BagHPP2=0;
        int64 TrapMs=0;
        double TrapRadiusCm=0.;
        // Payload this view has no number for: its generic effect line (LDHUD::EffectLine). An op with no line of its own is
        // left out; the card's sentence states it.
        TArray<FString> Other;
    };
    // The generated description of a crafted skill: Delivery is its target line; Lines are at most four plain lines (the hit
    // and its area; the elements, stacks, control, displacement and momentum riding on it; what lands on the caster and what
    // the release creates; momentum, cooldown and windup); Cards the
    // installed build cards one entry per definition ("烈焰 ×2"). bKnown false, with the reason as the only line, when the
    // blank's display row or a card is missing.
    struct FCraftDescription
    {
        bool bKnown=false;
        FString Name;
        FString IconId;
        FString Delivery;
        TArray<FString> Lines;
        TArray<FString> Cards;
        FCraftNumbers Numbers;
        // The lines, then the installed cards (or that none is installed).
        LOCKDOWN_API FString Body() const;
    };
    // What the crafted skill does once cast, as a short chain without numbers ("方向 → 湿 · 减速 · 击退 → 区域"): its delivery,
    // what rides on the hit, what the release leaves or gives the caster. Empty with no build card installed.
    LOCKDOWN_API FString CraftBehavior(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,
        const FCardStats& Stats,TConstArrayView<FName> Cards,bool bNonAttack=false,TConstArrayView<ELDDemoElement> Elements={});
    // A recipe the skill is exactly one card copy short of (LDSkillCraft::MatchRecipes would complete it with that copy, beside
    // the ones it completes already), sharing at least one installed card: the recipe and the card (with the element its copy
    // must hold). Invalid when none is.
    struct FRecipeHint
    {
        FName Recipe;
        FName Card;
        ELDDemoElement Element=ELDDemoElement::None;
        bool IsValid() const {return !Recipe.IsNone();}
    };
    LOCKDOWN_API FRecipeHint RecipeOneAway(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
        TConstArrayView<ELDDemoElement> Elements={});
    // P4-A body recipes (FLDDemoRecipeDefinition::bBody) on a body card's hover, in the skill recipe hint's words: "配方：<名>"
    // when the body cards Body (copies repeated, Elements as in LDSkillCraft::MatchBodyRecipe) complete a body recipe using Card,
    // else "还差一张凑成 <名>" for a body recipe using Card that they are one copy short of (LDSkillCraft::BodyRecipeMissing);
    // empty otherwise.
    LOCKDOWN_API FString BodyRecipeLine(const FLDDemoContentDefinitions& Content,FName Card,TConstArrayView<FName> Body,
        TConstArrayView<ELDDemoElement> Elements={});
    // A card's face tags, read from its rows: where it goes and its stat point ("技能 · 脑力+1"), at most two attributes that
    // raise it ("↑技能强度"), and what it costs its skill or caster ("劲+12", "前摇+0.3s"); no card is exclusive (product
    // decision 2026-12).
    struct FCardQuickTags
    {
        FString PlaceBadge;
        TArray<FString> ScaleTags;
        TArray<FString> CostTags;
    };
    LOCKDOWN_API FCardQuickTags CardQuickTags(const FLDDemoContentDefinitions* Content,FName Card);
    // What a card goes with, at the foot of its hover: at most two recipes it belongs to, the nearest first ("配方：地雷 +
    // 引力（已有）=【陷坑】（限投掷）"), then one line of partners ("需要前置：重击 / 钩索 / 引力（提供位移）").
    LOCKDOWN_API TArray<FString> CardSynergyLines(const FLDDemoContentDefinitions& Content,FName CardId,const FLDProgressionView& Progression);
    // bNonAttack: the slot is set to 非攻击 (CraftTerms); the target line says so and no damage line shows. Release: as in
    // CraftTerms (the numbers then are a release's now).
    LOCKDOWN_API FCraftDescription CraftDescription(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,
        const FCardStats& Stats,TConstArrayView<FName> Cards,bool bNonAttack=false,TConstArrayView<ELDDemoElement> Elements={},
        const LDCombatSourceRules::FLDReleaseGrowthInput* Release=nullptr);
    // The build page's 理论最高伤害 of a learned attack skill: a waterfall before the target's resistance, in order: the
    // skill's own damage row (no cards), the CARDS.SkillScale* term of its distinct cards, each card's own damage row, then
    // every multiplier this build can reach by its own rules at its largest value (release growth: all_in on full momentum,
    // charge, low_hp_amp at the lowest health, tally; the skill crit; the damage factors: growth cards at their current
    // stacks, others at their cap). A multiplier that hangs on the target's state alone (shatter) is a Range row: its factor
    // span is shown and it adds nothing. Rows sum to TotalP2, which the compiled release (CraftTerms with that release, the
    // capped factor product) gives exactly.
    enum class EBreakdownKind : uint8 { Skill, CardTerm, CardDamage, Multiplier, Range };
    struct FBreakdownRow
    {
        EBreakdownKind Kind=EBreakdownKind::Skill;
        FName Card;
        FString Name;
        int64 FactorBp=10000;
        int64 AmountP2=0;
        FString Detail;
    };
    struct FDamageBreakdown
    {
        bool bValid=false;
        int64 TotalP2=0;
        TArray<FBreakdownRow> Rows;
        // The basic attack's sustained damage: the three combo steps' average punch (crit at its chance) times the attack
        // speed; 0 for a skill.
        int64 PerSecondP2=0;
        FString PerSecondDetail;
    };
    // Stats: the owner's permanent card stats; Combat (optional): max momentum and the server's current card factors.
    LOCKDOWN_API FDamageBreakdown SkillDamageBreakdown(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Build,
        FName Active,const FCardStats& Stats,const FLDCombatOwnerView* Combat);
    // The build page's 理论最高伤害 of the basic attack (the 本体 row), laid out like SkillDamageBreakdown and before the
    // target's resistance: the third punch at its largest, in order: the first punch (AD x the basic ratio x the first combo
    // step), the third step's extra, 剜肉 on a target with the holder's own max HP at full health, the multipliers on the
    // punch (千斤重锤 past its threshold, 蓄势 at its full charge, the crit: certain on the third step with 千斤重锤), 先出手's
    // extra punches at their expected value, then what lands beside the punch: the CARDS.BasicScale* term of the distinct body
    // cards, 吨位碾压, 咒刃回响, one bleed layer and 火上浇油 on the holder's full bleed. PerSecondP2: the three steps'
    // average punch at the crit chance (no 蓄势, no 咒刃回响) times the attack speed. Rows add up to TotalP2.
    LOCKDOWN_API FDamageBreakdown BasicDamageBreakdown(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Build,
        const FCardStats& Stats);
    // A crafted skill's shown name: its delivery's name and its main build card's ("投掷·烈焰"); the main card is the one with
    // the most copies installed, ties to the lowest card native id; no build card leaves the delivery's name. Cards are
    // definition ids, one per copy (InstalledBuildCards); an empty list (another contender's skill) names the delivery only.
    // A named recipe the cards complete (LDSkillCraft::MatchRecipes, Elements: InstalledBuildElements) names it instead, every
    // one they complete joined by "·" (RecipeNames). The one place a crafted skill is named.
    LOCKDOWN_API FString CraftedName(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,
        TConstArrayView<FName> Cards,TConstArrayView<ELDDemoElement> Elements={});
    // The names of completed recipes joined by "·", the one asking the most copies first (then table order).
    LOCKDOWN_API FString RecipeNames(const FLDDemoContentDefinitions& Content,TConstArrayView<const FLDDemoRecipeDefinition*> Recipes);
    // 成方免代价 (配方 1C): the momentum a crafted skill of Delivery with Cards (Elements as in CraftedName) no longer pays because
    // its recipes waive their component copies' craft_cost (LDSkillCraft::CardWaivers): LDSkillCraft::Castable without the
    // waiver less with it, at the 非攻击 share when bNonAttack. The number the hover's "成方免代价：省 X 劲" states.
    LOCKDOWN_API int64 RecipeSavedMomentumP2(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,
        TConstArrayView<FName> Cards,TConstArrayView<ELDDemoElement> Elements={},bool bNonAttack=false);
    // The own cast's public look (LDCastLook::Compose) from the own build, as Combat publishes it to observers; empty for a
    // skill that is no crafted skill or whose terms do not compose.
    // A Q/W/E skill's icon composed from existing icons: the base (a named recipe's, else the delivery's or a fixed skill's
    // own), the main build card's emblem on its corner (with its name's first character for a pending picture) and its main
    // element's badge (ELDDemoElement; 0 = none). Pending art shows each part's stand-in (LDUIIcons::IsPendingArt).
    struct FComposedIcon
    {
        FString BaseIconId;
        FString EmblemIconId;
        FString EmblemGlyph;
        uint8 Element=0;
        // A completed recipe gives the base icon.
        bool bRecipe=false;
    };
    LOCKDOWN_API FComposedIcon ComposedIcon(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId);
    // The element an own Q/W/E skill casts with (0..5, LDHudNext::OwnSkillInk): its ability's own, else the main element its
    // installed cards bring (LDCastLook::ElementsOf, as its cast composes it); 0 for none.
    LOCKDOWN_API uint8 OwnSkillElement(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId);
    // The named recipe the own cards on a Q/W/E skill complete (the one ComposedIcon pictures); null when none or unknown.
    LOCKDOWN_API const FLDDemoRecipeDefinition* SlotRecipe(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId);
    // A delivery's stand-in picture while the crafted skills' own art is pending: an existing skill icon of that delivery
    // (a landing, a flight, a targeted strike, a self cast). Empty for any other mode.
    LOCKDOWN_API FString DeliveryPlaceholderIcon(ELDDemoTargetMode Mode);
    // Stats: the owner's projected attributes (its threat tier weighs the release against them, as Combat does). Authority:
    // the skill's own entry view, whose true radii (P1-C, ReleaseGeometryOf) the look carries instead of the composed ones.
    LOCKDOWN_API FLDObservedCastView OwnCastView(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,FName DefinitionId,
        const FCardStats& Stats,TOptional<double> EffectiveFlightRangeCm = {},const FLDCombatEntryView* Authority = nullptr);
    // P1-C 单一权威几何: the radii the own aim preview draws for a Q/W/E, all from the authority's entry view
    // (FLDCombatEntryView::AreaRadiusCm, ZoneRadiusCm, ProjectileRadiusCm), never from the ability rows: the rings round a
    // ground skill's or a flight's landing (its impact, then the widest zone it leaves; a dash's area and zone), ascending, a
    // flight's corridor half width and a self skill's ring round the feet (its area).
    struct FAimRadii
    {
        TArray<float,TInlineAllocator<2>> LandingRingsCm;
        float HalfWidthCm=0.f;
        float SelfRingCm=0.f;
    };
    LOCKDOWN_API FAimRadii AimRadiiOf(const FLDCombatEntryView& Entry);
    // P1-B legal ground: where the own preview of a ground-point cast draws its landing (the aim rings, the quick tap's mark, an
    // unpinned wall's line): the same LDGroundLanding::Resolve the authority lands the release with, from CasterFoot within
    // ReachCm with the caster's Capsule, so on a shore or a cliff's edge it marks the standable ground the cast lands on
    // (bOutLanded true), not the air over the water. Requested unchanged without a registered ground or when nothing lands.
    LOCKDOWN_API FVector PreviewGroundLanding(const ULDMapRegistry* Registry,const FVector& CasterFoot,const FVector& Requested,
        double ReachCm,const FCollisionShape& Capsule,bool* bOutLanded=nullptr);
    // Card preview: what one build card (an offer's or a library copy) would do on each learned Q/W/E slot, before the player
    // tries. A slot that cannot take it says why: an empty slot, a fixed skill, then the server's install rule
    // (LDProgression::CheckInstall: a delivery that cannot carry its payload, the other target rules, host terms the card
    // requires and the skill lacks, a full workshop; Exclusive and Momentum are no longer produced). One that can lists
    // the changes ("伤害 45 → 75", "冷却 6s → 7s", "前摇 +0.15s") and the skill's cost once it is on.
    enum class ECraftFit : uint8 { Fits, Empty, Fixed, Delivery, Refused, Terms, Exclusive, Momentum, Full, SlotFull, AmpFull };
    LOCKDOWN_API FString CraftFitText(ECraftFit Fit);
    // The slot fit of an install check, and its reason line: the missing terms ("缺少元素、位移"), the capacity ("构筑满了 6/6").
    LOCKDOWN_API ECraftFit CraftFitOf(const LDProgression::FInstallCheck& Check);
    LOCKDOWN_API FString InstallFitReason(const LDProgression::FInstallCheck& Check,const FLDDemoContentDefinitions& Content,
        int32 Installed,int32 Capacity);
    // A build card's clause line: the host terms its own effects provide and the ones it requires ("提供 伤害、区域 · 需要 元素");
    // empty for any other card or one with neither.
    LOCKDOWN_API FString CardTermsLine(const FLDDemoContentDefinitions* Content,FName Card);
    // A card's live formulas for its hover card: each scaled amount as its total = base + stat shares with the stats' current
    // values ("流血每层每跳 29 = 20 + 20% 攻击力 (44) · 分 4 跳，每 1s"), a burn's per-layer rate and a damage-to-shield share with
    // its live cap; Copies (installed or after the install) add as the craft merge does. Stack: a line naming the copies
    // when there are more than one; empty otherwise. NonAttack: the delivery target of a 非攻击 place (null: an attack place);
    // its terms apply as in CraftTerms (damage zeroed with one line saying so, then the delivery's compensation).
    // bExpandFormula (Alt held): the equations above; otherwise each reads as its result and the attributes that raise it
    // ("流血每层每跳 29 [↑攻击力] · 分 4 跳，每 1s"). Folds (折算) show either way.
    struct FCardFormula
    {
        TArray<FString> Lines;
        FString Stack;
        // One per line: the result it states ("185", "+24"), empty on a line that states none.
        TArray<FString> Totals;
        // Some line shows only its result; bExpandFormula shows the equation behind it.
        bool bFolded=false;
        // Rule A: on a host of HostMode carrying HostShape (ELDSkillHost bits: a creation under a locked target, a self move),
        // the parts of a build card that do nothing there ("范围更大", "更快"), joined with 、 (empty: every part acts, or no host).
        FString Inert;
        // What a build card adds to its skill's cost per copy (craft_cost): "劲耗 +6", "冷却 +1s", "前摇 +0.1s". The hover
        // card shows them in red when no install preview states the costs already.
        TArray<FString> FlatCosts;
        // What the release costs its caster (craft_cost): the health paid, a self slow and a self vulnerability, with the
        // copies stacked as the craft merge does. Always shown in red.
        TArray<FString> Costs;
    };
    LOCKDOWN_API FCardFormula CardFormula(const FLDDemoContentDefinitions* Content,FName Card,const FCardStats& Stats,int32 Copies,
        const FLDDemoTargetDefinition* NonAttack=nullptr,const ELDDemoTargetMode* HostMode=nullptr,uint8 HostShape=0xFF,
        bool bExpandFormula=false);
    // The same over a definition (a card, or the rows a recipe adds as one build card).
    LOCKDOWN_API FCardFormula CardFormula(const FLDDemoContentDefinitions* Content,const FLDDemoCardDefinition& Card,const FCardStats& Stats,
        int32 Copies,const FLDDemoTargetDefinition* NonAttack=nullptr,const ELDDemoTargetMode* HostMode=nullptr,uint8 HostShape=0xFF,
        bool bExpandFormula=false);
    // A completed recipe's section of its skill's hover card: "配方 · 黑洞：<its sentence>", then every number of the rows it
    // adds (CardFormula), the rows a skill of HostMode cannot deliver last, each "在这个技能上不生效：…".
    LOCKDOWN_API TArray<FString> RecipeLines(const FLDDemoContentDefinitions& Content,const FLDDemoRecipeDefinition& Recipe,
        const FCardStats& Stats,ELDDemoTargetMode HostMode);
    // PV-04 formula honesty: a damage package as LDTactical::EvaluateDamage forms the raw hit before crit and resistance (the
    // resist share truncated into the base as the release builds it, the AD, AP and max-HP shares exact, times the damage factor
    // when bFactor, times the release's package multiplier PackageBp, one floor), in P2; DamageText shows it whole the way a
    // hit's recap does.
    LOCKDOWN_API int64 DamagePackageP2(const FLDDemoEffectDefinition& Effect,const FCardStats& Stats,bool bWholeMaxHP,bool bFactor,
        int64 PackageBp=10000);
    LOCKDOWN_API FString DamageText(int64 DamageP2);
    // The host terms a build card requires ("飞出去的东西"); empty for any other card or one that requires none.
    LOCKDOWN_API FString CardNeeds(const FLDDemoContentDefinitions* Content,FName Card);
    // A card sentence in runs for its face: an element's words in that element's ink and any element (元素, 反应) as Element,
    // an effect's by its family (damage, control, guard, movement), what it reads or changes of yours (生命上限, 移速, 劲,
    // 冷却, 范围, 更远, 刷新 …) as stats, the placed and flying things (书包, 陷阱, 飞行物 …) as things; a glossary keyword
    // (LDTerms::CardKeywords) is flagged so the face can mark it as explained on hover. Plain runs fill the rest.
    // The attribute inks (AttackDamage … Crit) are the formula lines' (FormulaRuns), one per attribute. Fold is the P1-E
    // 折算 badge (FoldBadge), high-contrast amber wherever a formula line is drawn.
    enum class ECardInk : uint8 { Plain, Fire, Water, Shock, Chill, Rot, Element, Damage, Control, Guard, Move, Stat, Thing,
        AttackDamage, AbilityPower, Health, Resist, AttackSpeed, MoveSpeed, Haste, Crit, Fold };
    struct FCardRun
    {
        FString Text;
        ECardInk Ink=ECardInk::Plain;
        bool bTerm=false;
        bool bKeyword=false;
    };
    LOCKDOWN_API TArray<FCardRun> CardRuns(const FString& Text);
    // A formula line (CardFormula) in runs: each attribute name in its own ink together with its ratio and current value
    // ("35% 攻击力 (120)", "4% × 最大生命 (500)", "移速 × 0.15"); plain runs fill the rest. A 折算 badge (FoldBadge, from 【折算
    // to its 】) is one ECardInk::Fold run.
    LOCKDOWN_API TArray<FCardRun> FormulaRuns(const FString& Text);
    // P1-E 折算角标: the badge a folded amount wears inside a formula line, "【折算 ×25%】", or with the value it folds to,
    // "【折算 ×25% → 2.5%】". ShareBp is the kept share (CARDS.MalletHandsShare for 千斤重锤 with 先出手, CARDS.DuplicateCopyShare
    // for a further copy of one card).
    LOCKDOWN_API FString FoldBadge(int64 ShareBp,const FString& FinalText=FString());
    // The badge of Copies copies of one card when some of them fold: the first copy and every copy a completed recipe asks
    // for (RecipeCopies) stay whole, each further one adds DuplicateShareBp; the value is the copies' total ("合计 ×1.65").
    // Empty when no copy folds.
    LOCKDOWN_API FString CopyFoldBadge(int32 Copies,int32 RecipeCopies,int64 DuplicateShareBp);
    // The rich-text style tag of a formula attribute ink ("ad", "ap", "hp", "mr", "as", "ms", "ha", "cr") or of the 折算 badge
    // ("fold"); null for plain.
    LOCKDOWN_API const TCHAR* FormulaInkTag(ECardInk Ink);
    // A formula line as rich-text markup: each FormulaRuns attribute run wrapped in its ink's tag, the rest escaped (and
    // wrapped in PlainTag when one is given).
    LOCKDOWN_API FString FormulaMarkup(const FString& Text,const TCHAR* PlainTag=nullptr);
    // A formula line broken to fit MaxWidth (Measure gives a piece's width): only in front of a " + ", " = ", " × ", " · " or
    // " → " or after a full-width comma, never inside an attribute run (FormulaRuns), so a figure like "(150)" never stands
    // alone. Continuation lines keep the line's indent and two more spaces. Phase 4 A3: a piece no term break can shorten
    // takes a soft break (after a full-width colon or 、, else between two CJK characters, else at a space; never inside an
    // attribute run or before closing punctuation); only a piece that is one unbreakable run stays whole.
    LOCKDOWN_API TArray<FString> WrapFormulaLine(const FString& Line,float MaxWidth,TFunctionRef<float(const FString&)> Measure);
    // What a skill popup formula line is, for its ink: the plain grey, a section head, a card's own factor, a release-time
    // growth, the temporary part and what it becomes once it ends, a cost.
    enum class EFormulaKind : uint8 { Plain, Head, Card, Release, Temporary, Cost };
    // The rich-text style tag of a kind's plain runs ("head", "card", "rel", "tmp", "cost"); null for Plain.
    LOCKDOWN_API const TCHAR* FormulaKindTag(EFormulaKind Kind);
    struct FCraftSlotPreview
    {
        uint8 Slot=0;
        FString Key;
        FName Active;
        FString Name;
        ECraftFit Fit=ECraftFit::Empty;
        FString Reason;
        TArray<FString> Changes;
        FString Impact,RecipeChange;
        // The recipe the card completes here (with RecipeElement, the element a choosing card must take), else the recipe it
        // leaves one card short and that card.
        FString RecipeName,NextCard,NextRecipe;
        ELDDemoElement RecipeElement=ELDDemoElement::None;
        int64 CostP2=0,CooldownMs=0,WindupMs=0;
        bool bHealthCost=false;
        bool bChooseElement=false;
        // The skill's cost once the card is on ("装上后 劲 30 · 冷却 6s · 前摇 0.3s"); empty for a slot that cannot take it.
        FString After;
        // LDProgression::DefaultCardTarget's host: where a plain pick installs it.
        bool bDefault=false;
        // "[Q 投掷] 伤害 +30 · 范围 +25%（劲 34→46） ★配成【陷坑】": what changes, the costs only when they do; or
        // "[W 锁定] × <reason>".
        LOCKDOWN_API FString Line() const;
        // P1-E: the 折算 badge its changes open with (a further copy past the recipe's, FoldBadge), drawn at the end of the
        // build page's pre-pick row in the fold amber (ECardInk::Fold); empty when the card adds whole.
        LOCKDOWN_API FString Fold() const;
    };
    struct FCraftPreview
    {
        // False for a card that is no build card (nothing to preview).
        bool bBuild=false;
        TArray<FCraftSlotPreview> Slots;
        // "构筑格 5/6 → 6/6", or "构筑格 6/6 已满".
        FString Capacity;
        // A line for each slot that takes it, then one line per refusal reason naming its slots ("[W E] × 只能装在白板技能上");
        // empty slots and the capacity are left out.
        LOCKDOWN_API TArray<FString> Lines() const;
    };
    // Card: a definition id or a card key. Element: the element picked for a choose_element card; None checks the card's first
    // legal element (the install rule refuses such a card without one). StatsAfter: the owner's stats with the card on (its own
    // stat point projected, StatHoverPreview's AfterAttributes); null reads Stats for the after numbers too.
    LOCKDOWN_API FCraftPreview CraftPreview(FName Card,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,
        const FCardStats& Stats,const FSlotKeys& Keys,ELDDemoElement Element=ELDDemoElement::None,const FCardStats* StatsAfter=nullptr);
    // The element chip of a slot: the main element of its installed build cards (0 for none).
    LOCKDOWN_API uint8 SlotElement(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId);
    // Delivery picker (SetDelivery): the four deliveries a Q/W/E slot may hold, in the order 投掷, 方向, 锁定, 自身.
    // The delivery's short name ("投掷"); empty for a target form that is no delivery.
    LOCKDOWN_API FString DeliveryName(ELDDemoTargetMode Mode);
    struct FDeliveryOption
    {
        ELDDemoTargetMode Mode=ELDDemoTargetMode::Self;
        // The slot's crafted row of this delivery (LDProgression::CraftedRow).
        FName Row;
        FString Name;
        FString IconId;
        bool bCurrent=false;
        // Swapping to it: the installed build cards that move over and the ones that go back to the library (one definition
        // id per copy, in serial order), as the server's LDProgression::SwapSlotDelivery decides (the cards the new row cannot
        // carry, then the ones left missing a term; a cost past the momentum bar sends none back). OverBarMs: the extra
        // cooldown the kept cards' cost past the bar becomes there (LDSkillCraft::OverBarMs, 0 at or below the bar).
        TArray<FName> Keep;
        TArray<FName> Back;
        int64 OverBarMs=0;
        // "当前", "保留 2 张", "保留 1 张 · 退回 烈焰 ×2", "保留 3 张 · 劲耗过条，冷却 +0.3 秒".
        LOCKDOWN_API FString Line(const FLDDemoContentDefinitions* Content) const;
    };
    struct FDeliveryPicker
    {
        uint8 Slot=0;
        FString Key;
        // False for a slot holding a fixed skill (no picker).
        bool bShown=false;
        // A slot not open yet (LDProgression::UnlockedSlots): no options, UnlockRest the rest that opens it (R1 W, R2 E).
        bool bLocked=false;
        int32 UnlockRest=0;
        TArray<FDeliveryOption> Options;
    };
    LOCKDOWN_API FDeliveryPicker DeliveryPicker(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,uint8 Slot,
        const FSlotKeys& Keys);
    // A Q/W/E slot's 攻击/非攻击 toggle (SetNonAttack): its state and what switching does. To 非攻击 the skill loses its direct
    // damage, pays SKILL.NonAttackCostRatio of its cost and gains its delivery's compensation (Gain, "射程 +30%"); the cards
    // that need damage go back to the library (Back, one id per copy, as ApplySetNonAttack decides). bShown false for an
    // empty or locked slot.
    struct FNonAttackToggle
    {
        bool bShown=false;
        bool bNonAttack=false;
        FString Gain;
        TArray<FName> Back;
        // "去掉直接伤害 · 劲耗 ×60% · 射程 +30% · 退回 烈焰" or "恢复直接伤害与原劲耗".
        LOCKDOWN_API FString Line(const FLDDemoContentDefinitions* Content) const;
    };
    LOCKDOWN_API FNonAttackToggle NonAttackToggle(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,uint8 Slot);

    // Field reward notices: the toast line of one field reward ("天降外卖：+200 流量，获得图纸「X」"), naming the event, its XP
    // and what its build part gave (a blueprint, a card offer or a held blueprint).
    LOCKDOWN_API FString FieldRewardEventName(FName Event);
    LOCKDOWN_API FString FieldRewardNotice(const FLDFieldRewardView& Reward,const FLDDemoContentDefinitions* Content);
    // The field rewards listed past the first Known entries of the own view (the list only grows within a match).
    LOCKDOWN_API TArray<FLDFieldRewardView> NewFieldRewards(const FLDProgressionView& Progression,int32 Known);
    // Tells each field reward once: the first valid view of a match primes (a reconnect never replays old rewards), later
    // views return the entries added since. Local presentation only.
    class LOCKDOWN_API FFieldRewardWatch
    {
    public:
        TArray<FLDFieldRewardView> Observe(const FLDProgressionView* Progression,uint32 Match);
    private:
        uint32 SeenMatch=0;
        int32 Known=0;
    };
    struct FAttributeRowView
    {
        FString Name;
        // The icon face's character while the attribute has no icon texture.
        FString Glyph;
        // The final value alone (no unit, no clamp note), for the HUD's attribute view.
        FString Value;
        FString Final;
        FString Breakdown;
        bool bClamped=false;
    };
    // One combat-projected attribute with its sources (the installed cards' term when there is one); the HUD never recomputes
    // the projection. Haste reads as its cooldown cut over the catalog's FORMULA.HasteScale; without Content as its points.
    LOCKDOWN_API FAttributeRowView AttributeRow(const FLDCombatAttributeRowView& Row,const FLDDemoContentDefinitions* Content=nullptr);
    // The attributes of the HUD's attribute view (ELDProjectedAttribute ids, in this order): every projected attribute the
    // HUD shows nowhere else. The health and momentum bars already carry their maxima and the health regeneration.
    LOCKDOWN_API TArray<uint8> AttributeViewOrder();

    // ---- PV-03/PV-04: permanent and temporary values.
    // The own build's permanent projection (no temporary term): LDCombatSourceRules::ProjectBuildInput over the own view with
    // Combat's DEV layer and grow-card growth, as StatHoverPreview builds it. False without a valid view or when it refuses.
    LOCKDOWN_API bool PermanentProjection(const FLDDemoContentSnapshot& Content,const FLDProgressionView& View,
        const FLDCombatOwnerView* Combat,FLDAttributeProjection& Out);
    // Its rows as the owner view lists them (Final and the flat terms), for CardStatsOf; empty when it cannot project.
    LOCKDOWN_API TArray<FLDCombatAttributeRowView> PermanentAttributes(const FLDDemoContentSnapshot& Content,const FLDProgressionView& View,
        const FLDCombatOwnerView* Combat);
    // The owner's live timed bonuses and slows at NowMs (NowMs < 0: the view's AsOfMs): what granted each (its display name,
    // 天降外卖 for the airdrop, else 临时加成), what it adds and the time left; Attribute is the first stat it raises.
    struct FTemporaryView
    {
        FString Name;
        FString Effect;
        int64 LeftMs=0;
        uint8 Attribute=0;
        bool bSlow=false;
    };
    LOCKDOWN_API TArray<FTemporaryView> TemporaryViews(const FLDDemoContentDefinitions* Content,const FLDCombatOwnerView& Combat,int64 NowMs);
    // PV-03 属性 tab: each projected attribute's permanent value by source and its current value. Permanent: the build
    // projection (PermanentProjection). Current: the owner view's Attributes (authority, temporary terms in); the temporary share
    // is Current - Permanent, never rebuilt here. Values are in the shown unit (metres, percent, attacks per second).
    enum class EStatSource : uint8 { Base, Level, Points, Cards, Dev, Temporary, Count };
    struct FStatSheetStep
    {
        EStatSource Source=EStatSource::Base;
        FString Label;
        FString Value;
        // The 永久 and 现在 totals (drawn with a rule above).
        bool bTotal=false;
    };
    // Rows that are no projected attribute: the installed cards' lifesteal and thorns (Attribute is ELDProjectedAttribute::Count).
    enum class EStatExtra : uint8 { None, Lifesteal, Thorns };
    struct FStatSheetRow
    {
        uint8 Attribute=0;
        EStatExtra Extra=EStatExtra::None;
        // 0 生存, 1 输出, 2 机动与冷却.
        uint8 Group=0;
        FString Name;
        // What it does in play (the popover's dim line under the name).
        FString About;
        ECardInk Ink=ECardInk::Plain;
        // The bar: each source's share of Permanent (a ratio term spread over the flat sum it multiplies, scaled down to a
        // clamp), so they add up to Permanent; Temporary is Current - Permanent (negative under a slow).
        double Segments[int32(EStatSource::Count)]={};
        double Permanent=0.;
        double Current=0.;
        bool bTemporary=false;
        bool bClamped=false;
        // The figures, their unit and the dim line beside each (受到伤害 −28%, 间隔 0.93 秒, 技能急速 1 …).
        FString PermanentText,CurrentText,Unit,PermanentSub,CurrentSub;
        // The popover: 基础 → 等级 → 加点 → 牌 → 永久 → 临时 → 现在, the one-line rule and the catalog bounds.
        TArray<FStatSheetStep> Steps;
        FString Rule;
        FString Note;
    };
    struct FStatSheet
    {
        bool bValid=false;
        TArray<FStatSheetRow> Rows;
        TArray<FTemporaryView> Temporary;
    };
    LOCKDOWN_API FStatSheet StatSheet(const FLDDemoContentSnapshot& Content,const FLDProgressionView& View,const FLDCombatOwnerView* Combat,
        const TArray<FLDCombatAttributeRowView>& Current,int64 NowMs);
    LOCKDOWN_API FString GrowthReasonText(ELDGrowthReason Reason);
    LOCKDOWN_API FString CombatRejectText(ELDCombatReject Reject);
    // Owner combat entry -> action input; Unavailable stays a display-only server reason.
    LOCKDOWN_API FActionInput ActionInput(const FLDCombatEntryView& Entry,EActionSlot Slot,const FLDDemoContentDefinitions* Content);
    // One square of the own status strip above the centre of the band: a temporary status or an active recovery (脱战回复中,
    // 躺平角回血中).
    // IconId is its icon (LDUIIcons) and Glyph the name's first character, shown only without that texture; Tip is the
    // name with its stacks, shield and remainder. The hover popup is built from it by SelfIconDetail.
    // bPositive is the square's tone: green when it helps its bearer, red when it hurts (StatusIsPositive); recoveries
    // are always positive. #198 has no passive in content yet; base components bring their squares back (#198 PR3).
    enum class ESelfIconKind : uint8 { Control, Temporary };
    // Passive: a permanent stacking build card or hotspot effect (PassiveStackIcons), untimed, on the action bar's status row only.
    enum class ESelfIconSource : uint8 { Status, OutOfCombatRegen, DormRegen, Passive };
    struct FSelfIconView
    {
        ESelfIconKind Kind=ESelfIconKind::Temporary;
        ESelfIconSource Source=ESelfIconSource::Status;
        bool bPositive=true;
        FString IconId;
        FString Glyph;
        FString Tip;
        // The content entry the popup describes: the status.
        FString ContentId;
        // Stable within one status, so the HUD keeps its remaining-time ring across samples.
        FName Key;
        // Timed temporary statuses only: the authority instant it ends; 0 for conditional states.
        int64 ExpiresAtMs=0;
        uint8 Stacks=1;
        // ST-03: the applier's seat and lobby name when another contender put it there (INDEX_NONE and empty otherwise).
        int32 SourceSeat=INDEX_NONE;
        FString SourceName;
        // The status shown (0 for a recovery).
        uint8 StatusId=0;
        // Passive only: the live numbers ("现在 3 / 5 层 · 攻速 +12%"), and the source named in the popup (SourceName).
        FString Line;
    };
    struct FSelfIconsView
    {
        // Every one, unbounded: control statuses, then other temporary statuses and active recoveries.
        TArray<FSelfIconView> Items;
        // A missing own projection: the strip says syncing instead of showing none.
        bool bSyncing=false;
    };
    // Own temporary statuses (passive auras and respawn protection, which the life line shows, are left out; shield
    // points round up and a remainder needs the matching authority clock) and the active out-of-combat and dorm recoveries
    // (conditional, so no remaining time).
    // Lobby names each applier (FLDCombatStatusView::SourceContender) by its member's contender id.
    LOCKDOWN_API FSelfIconsView SelfIcons(const FLDCombatOwnerView* Combat,bool bClock,int64 NowMs,const FLDDemoContentDefinitions* Content,
        const FLDLobbyView* Lobby=nullptr);
    // The one line painted where the own status icons sit over the own overhead bars: "状态同步中" while the own projection
    // is missing and the band is shown (bShown false while the workshop hides it), empty otherwise.
    LOCKDOWN_API FString SelfIconsNotice(const FSelfIconsView& View,bool bShown);
    // The hover popup of one status square, laid out like the slot popup: the Tip line, then the full content description: a
    // status's text or a recovery's rule with the REGEN/DORM parameters, and "来自 <名>" when another contender applied it. Built only for the hovered square.
    LOCKDOWN_API FActionDetailView SelfIconDetail(const FSelfIconView& Icon,const FLDDemoContentDefinitions* Content);
    // The permanent stacking effects with a live count in the own projection, each a positive untimed Passive icon with its
    // count as Stacks (only while the count is above 0): the build cards whose count the build page shows (热身 focus hits,
    // 越打越顺/肌肉记忆 match growth, 蓄势, 练手, 连招 card stacks) and the 越杀越大 hotspot's kill growth. Line holds the
    // numbers; SourceName names the card or the hotspot.
    LOCKDOWN_API TArray<FSelfIconView> PassiveStackIcons(const FLDCombatOwnerView* Combat,const FLDDemoContentDefinitions* Content);
    // The action bar's status row (combat HUD review, PO 2026-12-12): Items' indices in display order, harmful on the left
    // (control first), then helpful, then the permanent passives; split into rows of PerRow, the first row lowest (the
    // overflow wraps upward).
    LOCKDOWN_API TArray<TArray<int32>> StatusRowLayout(TConstArrayView<FSelfIconView> Items,int32 PerRow);
    // A timed status icon's whole seconds left, rounded up ("3"); empty without an end or at 0.
    LOCKDOWN_API FString StatusSeconds(int64 ExpiresAtMs,int64 NowMs);
    // Whether a status helps its bearer (护盾, 增益, 强化普攻, 复活保护, 回位) rather than hurts it (every control, 减速,
    // 破防, 灼烧). A fixed property of the native status identity; an unknown id reads as negative.
    LOCKDOWN_API bool StatusIsPositive(uint8 StatusId);
    // The missing-icon stand-in of a name: its first character, Latin letters upper-cased; "?" for an empty name.
    LOCKDOWN_API FString IconGlyph(const FString& Name);
    // Remaining-time rings of the timed own statuses. The view carries only the end instant, so the remaining time when
    // an end instant is first seen is the full ring, and a later end (a refresh) restarts it. Presentation only: a
    // status first seen part-way (a reconnect) starts full.
    class LOCKDOWN_API FStatusRings
    {
    public:
        // Remaining fraction in [0,1] of Key's current span.
        float Fraction(FName Key,int64 ExpiresAtMs,int64 NowMs);
        // Forgets every span whose key is not live, so an expired and re-applied status starts a fresh ring.
        void Retain(const TArray<FName>& Live);
    private:
        struct FSpan{int64 ExpiresAtMs=0;int64 SpanMs=0;};
        TMap<FName,FSpan> Spans;
    };
    LOCKDOWN_API FString EntryLabel(ELDCombatEntry Entry);
    // Combat receipt notice: an execution failure of the player's own request and the loss of respawn protection are
    // separate facts (VISION_AND_UI feedback); a cancel or a non-final phase says nothing. Empty when there is nothing to tell.
    LOCKDOWN_API FString CombatReceiptNotice(const FLDCombatActionReceipt& Receipt);
    // The same execution failure for the pressed Q/W/D slot, which already names its entry: the reason only. Empty for
    // other entries and for anything CombatReceiptNotice would not report as a failure. A control refusal names the own
    // status that blocks the slot's gates (ControlMask, ELDCombatControlBlock bits; 0: cast for Q/W/E, displacement for the
    // dash) when Statuses carries one ("沉默中，无法使用").
    LOCKDOWN_API FString CombatReceiptSlotNotice(const FLDCombatActionReceipt& Receipt,TConstArrayView<FLDCombatStatusView> Statuses={},uint8 ControlMask=0);
    LOCKDOWN_API bool ShouldShakeSlotOnRefusal(ELDCombatReject Reject);
    // P1-B 预输入上膛: a slot's chambered press (the Queued receipt the server sends as it buffers it, bBuffered). Step answers
    // one receipt of the slot's entry: true when it chambers a press newly (sound it once); any later receipt of the chambered
    // request (accepted, released, finished, refused) ends it. Shown while chambered and at most PrimedSeconds old (the
    // pre-input queue's hold window, LDCombatPreInput::HoldSeconds, and a little slack), so a lost answer never leaves the ring
    // turning.
    struct FSlotPrime
    {
        uint64 Sequence=0;
        double At=-1;
    };
    constexpr double PrimedSeconds=.5;
    LOCKDOWN_API bool StepSlotPrime(FSlotPrime& Prime,const FLDCombatActionReceipt& Receipt,double Now);
    LOCKDOWN_API bool SlotPrimed(const FSlotPrime& Prime,double Now);
    // The toast line for every own receipt that arrived since the last frame, oldest first: each distinct notice once, in
    // arrival order. Receipts of another match or life tell nothing; the lost protection is told once per life revision.
    LOCKDOWN_API FString CombatReceiptsNotice(const TArray<FLDCombatActionReceipt>& Arrived,uint32 Match,uint32 Life,uint64& ToldProtectionLifeRevision);

    // When the docked growth panel folds back to the 构筑 button by itself, so an automatic opening does not keep covering the
    // battlefield. Folding only hides the panel: the offer, the blueprints, the staged points and any submitted request keep
    // their state, and nothing is chosen. Local presentation time only.
    // #222: the player builds at any time, so a panel the player opened never folds by itself (not in combat or on a
    // hit). An automatic opening folds after AutoOpenSeconds or on an own-body hit, unless the player engages with it.
    class LOCKDOWN_API FChoicesFold
    {
    public:
        static constexpr double AutoOpenSeconds=6.;
        void Opened(bool bAutomatic,double Now);
        void Closed();
        // True when the open panel should fold now; the caller closes the panel, which reports Closed().
        bool ShouldFold(double Now,bool bEngaged,bool bOwnHit);
        bool IsAutomatic() const {return bOpen&&bAutomatic;}
    private:
        bool bOpen=false;
        bool bAutomatic=false;
        double OpenedAt=0;
    };
    // D10/APP_SPEC §4.2: the growth panel opens by itself once per match, when the opening card offer first shows. Later offers, new
    // points and new cards never open it (they only light the 开盲盒 button's count), so it does not
    // cover a fight. The caller still never opens it over the player's own panel or captured input. Local presentation only.
    class LOCKDOWN_API FGrowthAutoOpen
    {
    public:
        // True once per match for the first view that shows the opening card offer.
        bool Observe(const FLDProgressionView& View,uint32 Match);
    private:
        uint32 SeenMatch=0;
        bool bOpeningCardsShown=false;
    };

    // The top-right event feed: room-public events as short lines, oldest first, so the newest sits at the bottom. Each line
    // stays LineSeconds on local presentation time; beyond MaxLines the oldest leaves early. Sources are the public match
    // view, the public kill feed and the public roster; the only owner facts are the own airdrop claim serial, which tells
    // its owner 你抢到了 while everyone else only learns that the drop is gone, and the own field rewards (#198), which do
    // the same for a camp marker.
    struct FEventFeedInput
    {
        const FLDPublicMatchView* Public=nullptr;
        const FLDKillFeedView* Kills=nullptr;
        const FLDLobbyView* Lobby=nullptr;
        FGuid Self;
        uint64 OwnAirdropClaimSerial=0;
        // The own field reward history of this match (owner view); null when unknown.
        const TArray<FLDFieldRewardView>* OwnFieldRewards=nullptr;
        // D3: the own personal commission of this match (owner view); null when unknown.
        const FLDCommissionView* OwnCommission=nullptr;
        // The own reaction assist prompts (owner channel, newest last, client-local serials); null when unknown. Only those of
        // OwnLife (the own current life in this match; 0 when unknown) are told.
        const TArray<FLDReactionAssistView>* OwnReactionAssists=nullptr;
        const TArray<FLDSeatDepartureNotice>* SeatDepartures=nullptr;
        uint32 OwnLife=0;
        const FLDDemoContentDefinitions* Content=nullptr;
        bool bClock=false;
        int64 NowMs=0;
        double LocalSeconds=0;
        FString LowCampName,HighCampName,EliteCampName,BossName;
    };
    // The room-public contest events a feed line can announce (VISION_AND_UI 事件播报): F1's flags, the F2 arena and its
    // cold-zone locker, the F3 black box, a landed drop, the Boss appearing, a newly named hot-search contender, a camp marker,
    // the final's second hotspot joining (终局狂潮).
    enum class EPublicEvent : uint8 { None, Flags, Arena, Escort, Airdrop, ColdLocker, Boss, Leader, CampMark, Overtime };
    struct FEventLine
    {
        FString Text;
        bool bSelf=false;   // the line is about the player (said with 你), so the feed can highlight it
        double At=0;        // local presentation time it was first shown
        uint64 Serial=0;    // the feed's own count of the lines it told (client-local, never reset), so each is seen once
        // A public contest event: shown in the live feed without Tab (ShowsInLiveFeed) and called out once under the top bar
        // (FEventCallouts) by its short title and, when the place is public, the nearest of its sites (CalloutText).
        bool bPublicEvent=false;
        EPublicEvent PublicEvent=EPublicEvent::None;
        FString CalloutTitle;
        TArray<FVector> EventSites;
        uint64 AirdropClaimSerial=0;  // a drop claim line: relabelled while shown, as the owner view may arrive later
        // The own mid-field win (mini_flag / arena and its serial): its points are added once the own receipt is seen.
        FName RewardEvent;
        uint64 RewardSerial=0;
        bool bRewardTold=false;
        // A camp marker claim line (its kind and segment): relabelled the same way from the own field rewards.
        ELDFieldMarkerKind MarkerKind=ELDFieldMarkerKind::None;
        uint8 MarkerSegment=0;
        // A public death notice, drawn as the lower third killer plate · cause · victim plate: the seats (SeatOf, -1 for
        // none), the public roster names and, for a death no contender owned, the camp or creature that caused it
        // (KillerLabel).
        bool bKill=false;
        ELDKillCause Cause=ELDKillCause::Unowned;
        int32 KillerSeat=INDEX_NONE;
        int32 VictimSeat=INDEX_NONE;
        FString KillerName;
        FString VictimName;
        int32 Assists=0;
        // A contender's kill: the icon and name of the killer's fatal skill (empty when it has none) and the reaction it set
        // off (ELDCombatReaction, 0 none); the cause cell shows the icon and the reaction's name.
        FString SourceIcon;
        FString SourceName;
        uint8 Reaction=0;
        int32 DepartureSeat=INDEX_NONE;
        bool bWarning=false;
        // A Turf Rush emblem line, drawn as the actor's plate and name, then the event's glyphs: Minted, Picked and Dropped
        // the emblem (struck through when dropped), Delivered the emblem and the score pips against the win.
        enum class EEmblem : uint8 { None, Minted, Picked, Dropped, Delivered };
        EEmblem Emblem=EEmblem::None;
        int32 EmblemSeat=INDEX_NONE;
        FString EmblemName;
        int32 EmblemScore=0;
        int32 EmblemWin=0;
    };
    // The public events of APP_SPEC §7 通知 ③. Kills are told when their notice arrives, unless it was already older than
    // StaleKillMs (a late join); the own kill is never told here (it is the HUD's centre K.O.). Every other
    // event is a change between two observations of the same match: the first observation of a match only records the
    // state, so a screen that joins mid-match never replays what already happened. Told events: the flagpole opening, a
    // drop landing, being claimed and expiring, the Boss appearing, going down and leaving, camp markers being revealed,
    // claimed and expiring, a new 上热搜 leader, the mini flag's and the arena's winner, each typhoon gust's warning (once, while it runs), the final's second hotspot joining (终局狂潮), and the final's emblem minted, picked up, dropped, delivered or expired and
    // each match point. An own reaction prompt of this match and the own current life is told
    // like a kill (but only as AssistPrompt, for the HUD's personal lane, never as a feed line), also on the first observation
    // of a match and when it was kept before the feed's first observation;
    // stale ones (older than StaleKillMs) and those of an earlier match or life are skipped, and each is told at most once
    // (the local serial never resets). A prompt of a match or life the client does not know yet, or any prompt while the
    // clock is unknown, waits with the later ones until they catch up.
    class LOCKDOWN_API FEventFeed
    {
    public:
        static constexpr double LineSeconds=5.;
        static constexpr int32 MaxLines=6;
        static constexpr int64 StaleKillMs=6000;
        void Observe(const FEventFeedInput& Input);
        const TArray<FEventLine>& Lines() const {return Shown;}
        TConstArrayView<FEventLine> RecentEmblems(uint32 Match) const
        {return Match==Generation?MakeArrayView(EmblemHistory):TConstArrayView<FEventLine>();}
        // The reaction assists told by the last Observe, oldest first; empty when none was.
        const TArray<FString>& AssistPrompts() const {return Prompts;}
    private:
        TArray<FEventLine> Shown;
        TArray<FEventLine> EmblemHistory;
        TArray<FString> Prompts;
        uint64 ReactionAssistSerial=0;
        uint64 LineSerial=0;
        uint32 Generation=0;
        bool bPrimed=false;
        uint64 KillSerial=0;
        ELDMatchPhase Phase=ELDMatchPhase::Faulted;
        uint64 AirdropSerial=0;
        ELDAirdropPhase AirdropPhase=ELDAirdropPhase::None;
        ELDBossPhase BossPhase=ELDBossPhase::None;
        // The mid-field objective rows as last observed (serial << 8 | slot -> phase), the escort's carrier and whether the
        // cold-zone locker was out.
        TMap<uint16,ELDObjectivePhase> ObjectivePhases;
        FGuid EscortCarrier;
        bool bColdLockerSeen=false;
        // The camp markers as last observed: their segment and the High / Elite phases.
        uint8 MarkerSegment=0;
        ELDFieldMarkerPhase MarkerPhases[2]={ELDFieldMarkerPhase::None,ELDFieldMarkerPhase::None};
        // D3: the own commission as last observed: its segment, phase and void slots.
        uint8 CommissionSegment=0;
        ELDCommissionPhase CommissionPhase=ELDCommissionPhase::None;
        int32 CommissionVoid=0;
        // Whether the Elite route was already void (so a later loss names the Mid route's clearer).
        bool bCommissionEliteVoid=false;
        FGuid Leader;
        FGuid RunnerUp;
        // Turf Rush as last observed: each emblem's carrier (invalid on the ground) and every delivered score.
        TMap<uint64,FGuid> EmblemCarriers;
        TMap<FGuid,int32> TurfScores;
        TSet<FGuid> MatchPointWas;
        // 台风: the gust whose warning (its trigger time) was last told.
        int64 TyphoonToldAtMs=0;
        // 终局狂潮: the final's second hotspot as last observed.
        ELDDailyModifier OvertimeDaily=ELDDailyModifier::None;
    };
    // The live feed without Tab (the hold-Tab board shows every recent line): warnings, seat departures, the non-kill lines
    // about the player, every public contest event (FEventLine::bPublicEvent) and another contender's kill (IsKillRow).
    LOCKDOWN_API bool ShowsInLiveFeed(const FEventLine& Line);
    // A contender's kill as the live feed's picture row (killer, then victim), LiveKillSeconds long. The own kill never enters
    // the feed (it is the centre K.O.), and a death no contender dealt stays on the board.
    LOCKDOWN_API bool IsKillRow(const FEventLine& Line);
    constexpr double LiveKillSeconds=2.5;
    // L_Demo's compass (north is world -Y, east +X, south +Y): the eight-way word (北 东北 东 东南 南 西南 西 西北) for To seen
    // from From on the ground plane; empty when To lies within MinCm.
    LOCKDOWN_API FString CompassWord(const FVector& From,const FVector& To,double MinCm=100.);
    // A distance in whole metres, compact ("42m"), for the event callout and the off-screen edge marks.
    LOCKDOWN_API FString CompactMetres(double Cm);
    // The event callout's words: the line's callout title (its text without one), then for the site nearest OwnFeet its compass
    // word and compact metres (「空投外卖落地 · 东北 42m」); the title alone without a public site or the own feet.
    LOCKDOWN_API FString CalloutText(const FEventLine& Line,const FVector* OwnFeet);
    // The event callouts under the top bar (VISION_AND_UI 事件播报): every public event line the feed tells (by its Serial) is
    // queued and shown one at a time for ShowSeconds of local presentation time, the next starting when it ends; beyond
    // MaxQueued waiting lines the oldest waiting one leaves. A new match starts empty. Local presentation only.
    class LOCKDOWN_API FEventCallouts
    {
    public:
        static constexpr double ShowSeconds=2.8;
        static constexpr int32 MaxQueued=4;
        void Observe(TConstArrayView<FEventLine> Lines,uint32 Match,double Now);
        // The callout shown since StartedAt (null when none).
        const FEventLine* Current() const {return Queue.IsEmpty()?nullptr:&Queue[0];}
        double StartedAt() const {return Started;}
        bool IsBusy() const {return !Queue.IsEmpty();}
    private:
        TArray<FEventLine> Queue;
        uint32 Generation=0;
        uint64 SeenSerial=0;
        double Started=-1.;
    };

    // ---- On-air broadcast chrome (APP_SPEC §7) ----
    // A contender's public seat: his start roster position in the lobby (the body tint key, LDBroadcast::SeatInk), shown as
    // his jersey number (seat + 1) on every plate. INDEX_NONE when the roster does not list him.
    LOCKDOWN_API int32 SeatOf(const FLDLobbyView& Lobby,const FGuid& ContenderId);
    // The camp, creature or Boss that caused a death no contender owned (the same names as KillLine); empty for a contender
    // kill or an unowned death.
    LOCKDOWN_API FString KillerLabel(const FLDKillNotice& Notice,const FString& LowCampName,const FString& HighCampName,
        const FString& EliteCampName,const FString& BossName);
    // The one-character element name (烫 湿 麻 冻 馊), empty for none.
    LOCKDOWN_API FString ElementGlyph(uint8 Element);
    // The match as eight beats: R0, field 1, R1, field 2, R2, field 3, R3, final field.
    inline constexpr int32 ScoreBugBeats=8;
    struct FScoreBugView
    {
        bool bKnown=false;
        // The current beat (0..7) and whether it is a rest.
        int32 Beat=0;
        bool bRest=false;
        bool bFinal=false;
        // "野外 2/3", "休息 R1", "终局" or "最终休息".
        FString Label;
        // The remaining time of the current beat ("1:37"); empty without a clock or when the beat has no end yet.
        FString Clock;
        // The clock is in its last ten seconds, or paused.
        bool bUrgent=false;
        bool bPaused=false;
    };
    LOCKDOWN_API FScoreBugView ScoreBug(const FLDPublicMatchView& Public,bool bClock,int64 NowMs);
    // One seat plate of the score bug: only public facts (the roster, the final's emblem carrier, the 上热搜 leader and the
    // public death notices of the feed window).
    struct FSeatPlateView
    {
        int32 Seat=INDEX_NONE;
        FGuid ContenderId;
        FString Name;
        bool bSelf=false;
        // He carries the final's emblem now.
        bool bCarrier=false;
        bool bLeader=false;
        // A public death notice of this seat arrived within FEventFeed::LineSeconds (an event, never a claim of "dead").
        bool bRecentKO=false;
        // Downed with a public respawn instant (FLDPublicMatchView::Respawns): the whole seconds to it, rounded up; empty otherwise.
        FString RespawnSeconds;
    };
    LOCKDOWN_API TArray<FSeatPlateView> SeatPlates(const FLDLobbyView& Lobby,const FLDPublicMatchView& Public,const FLDKillFeedView& Kills,
        const FGuid& Self,bool bClock,int64 NowMs,bool bVFXTest=false);


    // #328 §3: live skill tooltip incorporating real-time AD/AP/MaxHP/Resist/CooldownHaste, installed build
    // cards (SkillDamageFactor, IdleReadyAmp, SkillGrowth, SkillAdRider) and Alt/C breakdown.
    struct FLiveSkillTooltip
    {
        FActionDetailView Detail;
        // By source: 0 neutral, 1 basic attack (#FF9F43), 2 skill (#38BDF8), 3 true (#FFFFFF), 4 shield/heal (#4ADE80).
        uint8 PrimaryTone=0;
        int64 FinalPrimaryDamageP2=0;
        // PV-04: a temporary term changes the damage now; the damage on the permanent stats.
        bool bTemporaryDamage=false;
        int64 PermanentPrimaryDamageP2=0;
        int64 RiderDamageP2=0;
        int64 FinalCooldownMs=0;
        int64 FinalMomentumCostP2=0;
        bool bHasFormula=false;
        FString FooterHint;
        // The Alt panel: the damage's make-up (base, each attribute share at its value now with its temporary part, the card
        // damage factor, each release-time growth, the result and the result once the temporary terms end), then each
        // installed card's numbers; FormulaKinds gives each line's EFormulaKind.
        TArray<FString> FormulaLines;
        TArray<EFormulaKind> FormulaKinds;
        // The package multiplier a release now settles with (CraftTerms' PackageBp).
        int64 ReleasePackageBp=10000;
        // P1-E: the amber 折算 chip the popup's top right wears while a further copy of a card on this skill folds ("折算 ×65%",
        // CARDS.DuplicateCopyShare); empty otherwise.
        FString FoldCorner;
    };
    // PV-04: the numbers are current (temporary terms in); with the catalog Snapshot, while a temporary term changes the damage
    // the damage line says 含临时 and the next line gives the damage on the permanent stats (临时结束后).
    LOCKDOWN_API FLiveSkillTooltip EvaluateLiveSkillTooltip(const FActionView& View,const FActionInput& Input,
        const FActionContext& Context,const FLDProgressionView* Build,const FLDCombatOwnerView* OwnCombat,
        const FLDDemoContentDefinitions* Content,bool bExpandFormula,int32 SkillHitStacks=0,const FLDDemoContentSnapshot* Snapshot=nullptr,
        int64 NowMs=-1);

    // #328 §4.4: 6-player hold-Tab tactical scoreboard row (authorized public + sighted-in-vision facts only).
    struct FTacticalSighting
    {
        uint8 Presentation=0;
        uint8 LastSeenLevel=0;
        uint8 RevealedActives[3]={0,0,0};
    };
    struct FTacticalScoreRow
    {
        FGuid ContenderId;
        uint8 Presentation=0;
        FString Name;
        bool bSelf=false;
        bool bLeaderCrown=false;
        FString LevelText;
        // The final turf: his spray in [0,1] and as "1.2s / 8s" (empty outside the final field).
        float SprayFraction=0.f;
        FString SprayText;
        uint64 Kills=0,Deaths=0,Assists=0;
        FString ActiveIcons[3];
        FString ActiveNames[3];
        // Turf Rush: the delivered emblems against the win (final field only).
        FString ScoreText;
    };
    LOCKDOWN_API TArray<FTacticalScoreRow> BuildTacticalScoreboard(const FLDPublicMatchView& Public,const FLDKillFeedView& Feed,
        const FLDLobbyView& Lobby,const FGuid& Self,const TMap<FGuid,FTacticalSighting>& Sightings,
        const FLDProgressionView* OwnProgression,const FLDDemoContentDefinitions* Content,bool bClock,int64 NowMs,bool bVFXTest=false);
}
