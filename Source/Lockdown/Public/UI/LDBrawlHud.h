#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"
#include "UI/LDUIPaint.h"

struct FLDBrawlBoardView;

// 淫人王 (plan v2) presentation: the brawl's whole interface over the arena, one painted layer (docs/systems/BRAWL_UI.md).
// A pure read model of the replicated ALDBrawlBoard (Build), a moment tracker that turns changes of that model into the
// named moments and their sounds (FMoments), and the painters. Local presentation only: nothing here decides a rule, every
// figure comes from the board, the lobby's seats and the own or visible bodies' public life.
//
// Visual identity: the arena's 后街夜擂 night court framed by the on-air broadcast chrome (LDBroadcastStyle). Black, white
// and grey carry the chrome, a seat's ink names a seat, Orange marks "me" and what to do now; the brawl adds the court's cold
// neon red for the 淫人王 title and the championship only, and the bulbs' warm white for the light falling on a winner.
namespace LDBrawlStyle
{
    // The north wall's neon sign (LDBrawlArena BrawlNeonRed (1, .06, .1) linear, as sRGB), its tube's hot core and the
    // string bulbs' warm light.
    inline const FLinearColor Neon = FLinearColor(FColor(0xFF, 0x45, 0x5A));
    inline const FLinearColor NeonCore = FLinearColor(FColor(0xFF, 0xD9, 0xDE));
    inline const FLinearColor Bulb = FLinearColor(FColor(0xFF, 0xCE, 0x95));
}

namespace LDBrawlHud
{
    // The board's stages (ALDBrawlGameMode::EStage) and Hidden while there is no board.
    enum class EStage : uint8 { Hidden, Waiting, Pick, Fight, Settle, Over };

    struct FSide
    {
        FGuid Id;
        int32 Row = INDEX_NONE;
        FString Name;
        // 打法族 of a roster opponent, empty for a human.
        FString Family;
        // Lobby seat (body tint, seat ink); INDEX_NONE when the roster does not list it.
        int32 Seat = INDEX_NONE;
        // Its own picture (ULDBrawlPortraits), null until taken.
        TWeakObjectPtr<UTexture2D> Bust;
        int32 Wins = 0, Draws = 0, Losses = 0, NetKOs = 0, Rank = 0;
        // Knockouts in the current duel.
        int32 KOs = 0;
        // The opponent's row and knockouts in it, and the ring (0 in the placement round: the championship).
        int32 FoeRow = INDEX_NONE;
        int32 FoeKOs = 0;
        int32 Ring = INDEX_NONE;
        // The rank this round was paired by (FInputs::PairedRanks): the settle rolls each row from it to Rank.
        int32 WasRank = 0;
        // 后街排行 before and after this match (FLDResultRow::BrawlLadderFrom / To), 1 the best; 0: it did not count.
        int32 LadderFrom = 0, LadderTo = 0;
        // Remaining life 0..1 of its body; negative when it has none in sight.
        float Life = -1.f;
        bool bSelf = false;
        bool bLeader = false;
        bool bLostLast = false;
        // Round-robin results by row bit: the rows this seat beat and lost to.
        uint8 BeatMask = 0, LostMask = 0;
        bool Beat(const FSide& Other) const { return Other.Row >= 0 && Other.Row < 8 && (BeatMask >> Other.Row & 1); }
        bool LostTo(const FSide& Other) const { return Other.Row >= 0 && Other.Row < 8 && (LostMask >> Other.Row & 1); }
    };

    // How a decided duel went for one of its sides.
    enum class EOutcome : uint8 { None, Won, Lost, Drawn };

    struct FDuel
    {
        FSide Side[2];
        int32 Ring = INDEX_NONE;
        int32 Target = 2;
        bool bDone = false;
        bool bDrawn = false;
        bool bFinal = false;
    };

    // A live ball's edge: the rails stand, they are down and the ring shrinks, or it is as small as it gets.
    enum class EEdge : uint8 { None, RailsUp, Shrinking, Shrunk };

    struct FModel
    {
        EStage Stage = EStage::Hidden;
        int32 Round = 0;
        int32 Rounds = 6;
        bool bPlacement = false;
        // Seconds left of the pick window or the settle; negative when open-ended or unknown.
        float StageLeft = -1.f;
        // The own duel this round (bHasDuel), its opponent and whether it is the championship.
        bool bHasDuel = false;
        FSide Me;
        FSide Foe;
        int32 Target = 2;
        int32 OwnRing = INDEX_NONE;
        bool bDuelDone = false;
        // The own duel's result once decided. Not the knockout figures: a draw, or a championship given to the higher
        // standing, can end on equal ones.
        EOutcome Outcome = EOutcome::None;
        bool bFinal = false;
        // The own duel is the championship and waits for the other placement duels.
        bool bFinalWaiting = false;
        // The pick window is over, but a player's machine still loads: no countdown runs.
        bool bWaitingForLoad = false;
        // Someone else's duel, seen by a watcher (BuildWatched): Me and Foe are its two sides, neither of them the player.
        bool bWatched = false;
        // Duels being fought now that a watcher can turn to.
        int32 OpenDuels = 0;
        // The other rings' duels of this round.
        TArray<FDuel> Others;
        // Every row, best first.
        TArray<FSide> Table;
        // The champion once the tournament is over (Row INDEX_NONE before).
        FSide Champion;
        bool bSelfChampion = false;
        // Whether the local player has a row (a spectator does not).
        bool bSeated = false;
        // The own duel's ball clock once the board carries the rings (bBallClock): Live (counting), the seconds since the
        // ball went live and the cap, or the seconds until it goes live.
        bool bBallClock = false;
        bool bBallLive = false;
        float BallSec = 0.f;
        float BallCapSec = 35.f;
        float LiveInSec = -1.f;
        // The live ball's edge (FLDBrawlBoardRing::RailDropAtMs): seconds to the next step and the step's whole length.
        EEdge Edge = EEdge::None;
        float EdgeLeft = 0.f;
        float EdgeSpan = 0.f;
        // Balls played in the own duel and how the last one ended (FLDBrawlBoardRing::LastEnd; Ruling says it in words).
        int32 Ball = 0;
        int32 LastEnd = 0;
        // The duel parry (F, brawl only; claude/brawl-combat BRAWL_COMBAT.md) from the own owner view: seconds until it is
        // ready again (0 ready), whether its window is open now, and seconds of the act lock left (after a thrown E until it
        // strikes or its recovery ends, and after a parry that caught nothing).
        bool bParry = false;
        float ParryReadyIn = 0.f;
        bool bParryOpen = false;
        uint32 ParryRefusals = 0;
        float ActLockIn = 0.f;
        // Where the classic action strip's rightmost slot stands, in the HUD's full-screen space (invalid when unknown): the F
        // slot sits above it.
        FBox2D ParryAnchor = FBox2D(ForceInit);
        // The word over a caught parry (ULDBrawlStage::ReadParryWord), on this layer; negative age: none.
        FVector2D ParryWordAt = FVector2D::ZeroVector;
        float ParryWordAge = -1.f;
        // The word over the opponent while it stands open after a miss (LDObservation::DuelOpen); negative age: it does not.
        FVector2D OpenWordAt = FVector2D::ZeroVector;
        float OpenWordAge = -1.f;
        // Seconds since the results page opened after the crown; negative while the crown has the screen.
        double ResultsAge = -1.;
    };

    struct FInputs
    {
        const FLDBrawlBoardView* View = nullptr;
        FGuid Self;
        // The authority clock now (bClock false: unknown, so no countdown is shown).
        bool bClock = false;
        int64 NowMs = 0;
        TFunction<int32(const FGuid&)> SeatOf;
        // The picture of a lobby seat, null until taken.
        TFunction<UTexture2D*(int32)> BustOf;
        // Remaining life 0..1 of a contender's body, negative when none is in sight.
        TFunction<float(const FGuid&)> LifeOf;
        // The own owner view's duel parry fields (authority ms; 0 when unset).
        bool bParry = false;
        int64 ParryReadyAtMs = 0, ParryUntilMs = 0, ActLockUntilMs = 0;
        // How many presses of F the server has refused (its reason shows as an ordinary notice); each new one flashes the slot.
        uint32 ParryRefusals = 0;
        // Each row's rank when the round was paired (empty: the ranks on the board now). A championship decided by standing
        // reads these, since knockouts move the live ranks while it is played.
        TArray<uint8> PairedRanks;
        // The placement round's duels as last seen, by row (the closed match's board pairs nobody): the results page's scores.
        struct FPlaced { int32 Foe = INDEX_NONE; int32 KOs = 0, FoeKOs = 0, Ring = INDEX_NONE; };
        TArray<FPlaced> Placed;
        // Each row's places on the 后街排行 (from, to), once the match's result is in; empty before.
        TArray<FIntPoint> Ladder;
        // Whom this machine watches (ALDPlayerController::IsWatching, BenchFocus); invalid: nobody.
        FGuid WatchFocus;
    };
    LOCKDOWN_API FModel Build(const FInputs& Inputs);
    // The duel the watched one stands in, as a model of its own; Stage Hidden when nobody is watched.
    LOCKDOWN_API FModel BuildWatched(const FInputs& Inputs);

    // Dev capture (-LDBrawlUIPreview): the real board's rows replayed through a scripted minute: pick with the reveal, a
    // duel, the table, the championship's intro and duel, the crown. Every second minute ends its duels on the rulings nobody
    // scored (a draw, a title by standing).
    LOCKDOWN_API FLDBrawlBoardView PreviewView(const FLDBrawlBoardView& Real, const FGuid& Self, int64 ElapsedMs, int64 NowMs);

    // The round's name: 第 n / 5 回合, 名次战, or 冠军战 for the championship's two.
    LOCKDOWN_API FString RoundTitle(const FModel& Model);
    // How the last ball was ruled when it was no plain knockout, for the side that took it (0 me, 1 the opponent); empty
    // for a knockout or an unknown side.
    LOCKDOWN_API FString Ruling(const FModel& Model, int32 Side);
    // The places gained or lost on the 后街排行 ("▲2", "▼1"); empty when it kept its place or the match did not count.
    LOCKDOWN_API FString LadderMove(const FSide& Side);
    // The standings table's box on a layer of this size; the settle's skip button stands under it.
    LOCKDOWN_API FBox2D TableBox(int32 Rows, const FVector2D& Size);
    // The results page's table beside the champion, on a layer of this size.
    LOCKDOWN_API FBox2D ResultsBox(int32 Rows, const FVector2D& Size);
    // A record as 胜负 ("2胜1负"), with 平 between them once there is a draw ("1胜1平0负").
    LOCKDOWN_API FString Record(const FSide& Side);
    // The figure of a countdown: whole seconds rounded up.
    LOCKDOWN_API int32 CeilSeconds(float Seconds);

    // The named moments of a brawl, in the order of their weight.
    enum class EMoment : uint8
    {
        None,
        // A pick window opened with an opponent (the next one steps up); FinalIntro when that duel is the championship.
        Reveal,
        FinalIntro,
        // The own ball went live (开打).
        BallLive,
        // The rails of the live ball went down: the whole edge is out from here on.
        RailsDown,
        // The own duel scored a ball: for the local player, or against.
        ScoreFor,
        ScoreAgainst,
        // The own ball tied at the cap and is played again.
        BallTied,
        // The own duel was decided.
        DuelWon,
        DuelLost,
        DuelDrawn,
        // The round settled: the table comes forward.
        Table,
        // The tournament is over: the local player is champion, or someone else is crowned.
        Champion,
        Crowned,
    };
    // How long a moment holds the screen (seconds; 0 for the persistent ones).
    LOCKDOWN_API double MomentSeconds(EMoment Moment);
    // The sound of a moment (None for a silent one).
    LOCKDOWN_API ELDAudioCue MomentCue(EMoment Moment);

    // Turns successive models into moments. The first model is a baseline (nothing sounds) except that a pick window
    // already open reveals its opponent, so joining the match shows who is next. Each moment fires once per cause: the
    // reveal once per round, a score once per knockout figure, the end of a duel once, the crown once.
    class LOCKDOWN_API FMoments
    {
    public:
        // Observes Model at local time Now and appends the sounds of the moments it started to OutCues; OutTicks gets a
        // countdown tick for each whole second of a ball countdown that passed (3, 2, 1).
        void Observe(const FModel& Model, double Now, TArray<ELDAudioCue>& OutCues);
        // The moment on screen at Now (None when it is over).
        EMoment Current(double Now) const;
        double StartedAt(EMoment Moment) const { return At[int32(Moment)]; }
        // Seconds since Moment last started (negative: never).
        double Age(EMoment Moment, double Now) const { return At[int32(Moment)] < 0. ? -1. : Now - At[int32(Moment)]; }
        // The score just changed: which side's pip lit (0 me, 1 the opponent) and when.
        int32 LastScorer() const { return Scorer; }
        // The F slot's own beats: a parry caught (window closed with no act lock), whiffed (closed into the act lock), ready
        // again; and the cooldown's full length as first seen, for the slot's fill. Ages are negative when never.
        double ParryCaughtAge(double Now) const { return ParryCaughtAt < 0. ? -1. : Now - ParryCaughtAt; }
        double ParryWhiffAge(double Now) const { return ParryWhiffAt < 0. ? -1. : Now - ParryWhiffAt; }
        double ParryRefusedAge(double Now) const { return ParryRefusedAt < 0. ? -1. : Now - ParryRefusedAt; }
        double ParryReadyAge(double Now) const { return ParryReadyAt < 0. ? -1. : Now - ParryReadyAt; }
        float ParryCooldownSec() const { return ParryTotal; }
        // How much of the act lock running now is left, 1 to 0 (0 with none): a longer lock over it starts it full again.
        float ActLockShare() const { return LockTotal > 0.f ? FMath::Clamp(LockWasIn / LockTotal, 0.f, 1.f) : 0.f; }
        void Reset();
    private:
        void Start(EMoment Moment, double Now, TArray<ELDAudioCue>& OutCues);
        double At[int32(EMoment::Crowned) + 1] = {-1., -1., -1., -1., -1., -1., -1., -1., -1., -1., -1., -1., -1., -1.};
        static_assert(int32(EMoment::Crowned) + 1 == 14, "Every moment starts as never (-1).");
        EMoment Latest = EMoment::None;
        bool bSeen = false;
        EStage Stage = EStage::Hidden;
        int32 Round = INDEX_NONE;
        FGuid Foe;
        int32 MyKOs = 0, FoeKOs = 0;
        bool bDone = false;
        bool bLive = false;
        EEdge Edge = EEdge::None;
        int32 Ball = 0;
        int32 LastTick = 0;
        int32 Scorer = INDEX_NONE;
        bool bParryWasOpen = false;
        float ParryWasIn = 0.f;
        float ParryTotal = 12.f;
        float LockWasIn = 0.f, LockTotal = 0.f;
        uint32 ParryRefusalsSeen = 0;
        double ParryRefusedAt = -1.;
        double ParryCaughtAt = -1., ParryWhiffAt = -1., ParryReadyAt = -1., ParryClosedAt = -1.;
    };

    // Everything the brawl paints, over the whole HUD (1080p reference units, centred on the layer). bTableHeld: the
    // standings are held open (Tab).
    // Watched (with its own moments) takes the duel bar and the callouts while the player watches someone else.
    LOCKDOWN_API void Paint(const LDUIPaint::FContext& P, const FModel& Model, const FMoments& Moments, double Now, bool bTableHeld,
        const FModel* Watched = nullptr, const FMoments* WatchedMoments = nullptr);
    // The championship's card at the bottom of the screen while it waits; the opponent's build stands in its right part.
    LOCKDOWN_API FBox2D FinalCardBox(const FVector2D& Size);
    // The room page while 淫人王 is chosen: the arena's neon sign switched on OnAge seconds ago over the key art's harbour sky,
    // with the mode's rules in one line under it (OnAge negative: off, nothing painted).
    LOCKDOWN_API void PaintLobbySign(const LDUIPaint::FContext& P, double OnAge, double Now);
    // Every duel of the round, the own one among them, by ring.
    LOCKDOWN_API TArray<FDuel> RoundDuels(const FModel& Model);
    // The curtain over the travel into the arena (ULDBrawlEntry): seconds since it fell, since the pairings are known and
    // since it started to lift (negative: not yet).
    struct FEntryView
    {
        double Age = -1., PairedAge = -1., LeaveAge = -1.;
        TArray<FDuel> Duels;
    };
    inline constexpr double EntryLeaveSeconds = .45;
    LOCKDOWN_API void PaintEntry(const LDUIPaint::FContext& P, const FEntryView& View, double Now);
    // The room's rule line for 淫人王.
    LOCKDOWN_API FString LobbyRuleLine();
}
