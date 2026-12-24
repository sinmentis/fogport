#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Framework/LDCaptureTypes.h"
#include "LDBrawlBoard.generated.h"

// 淫人王 plan v2: one seat's line on the brawl board (public: names, records and the current duel are seen by everyone).
USTRUCT()
struct FLDBrawlBoardRow
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() FString Name;
    // The seat's play family label (the roster opponent's 打法族), empty for a human.
    UPROPERTY() FString Family;
    UPROPERTY() uint8 Wins = 0;
    UPROPERTY() uint8 Played = 0;
    UPROPERTY() int8 NetKOs = 0;
    // Ranking now (0 = first); after the placement round, the final place.
    UPROPERTY() uint8 Rank = 0;
    // Ring this round (255: none), the opponent's row index and both knockout counts of the duel.
    UPROPERTY() uint8 Ring = 255;
    UPROPERTY() uint8 Opponent = 255;
    UPROPERTY() uint8 KOs = 0;
    UPROPERTY() uint8 OpponentKOs = 0;
    UPROPERTY() uint8 Target = 0;
    UPROPERTY() bool bDuelDone = false;
    UPROPERTY() bool bLostLast = false;
    // Round-robin results by seed bit: the seeds this seat beat and lost to.
    UPROPERTY() uint8 BeatMask = 0;
    UPROPERTY() uint8 LostMask = 0;
    // The seat's public build (installed cards and Q/W/E deliveries), in the result page's format (FLDResultBuild).
    UPROPERTY() TArray<FLDResultBuildCard> Cards;
    UPROPERTY() TArray<FLDResultBuildActive> Actives;
};

// One ring's ball as the rules see it (ALDBrawlGameMode::EBall and FRing).
USTRUCT()
struct FLDBrawlBoardRing
{
    GENERATED_BODY()
    // 0 Idle (in the Fight stage: the championship, which waits for the other placement duels), 1 Placing, 2 Reset, 3 Live, 4 Done, 5 Finish (scored, both bodies still where the ball ended; LiveAtMs is then the
    // next ball's start, 0 when the duel is decided).
    UPROPERTY() uint8 Ball = 0;
    // Server ms the ball goes live (Reset), and the ms it went live (Live).
    UPROPERTY() int64 LiveAtMs = 0;
    UPROPERTY() int64 BallStartMs = 0;
    UPROPERTY() uint8 Balls = 0;
    // How the last ball ended: 0 none, 1 ko, 2 cap, 3 cap_tie (replayed), 4 left, 5 tie_damage (a second tie, given to the
    // side with more duel damage), 6 tie_draw (the duel drawn), 7 tie_seed (the championship to the higher standing), 8 ring_out,
    // 9 both_down (both fell in the same step: a tie ball), 10 tie_lead (a second tie, given to the side with more
    // knockouts) (LDBrawlBall::EEnd); and the side that scored it (255: none).
    UPROPERTY() uint8 LastEnd = 0;
    UPROPERTY() uint8 LastScorerSide = 255;
    // Server ms this live ball's rails drop (0 outside a live ball); the ring then shrinks over ShrinkMs to ShrunkRadiusCm.
    UPROPERTY() int64 RailDropAtMs = 0;
};

USTRUCT()
struct FLDBrawlBoardView
{
    GENERATED_BODY()
    // 0 Waiting, 1 Pick, 2 Fight, 3 Settle, 4 Over (ALDBrawlGameMode::EStage).
    UPROPERTY() uint8 Stage = 0;
    // 0-based round; Rounds - 1 is the placement round (its first duel the championship).
    UPROPERTY() uint8 Round = 0;
    UPROPERTY() uint8 Rounds = 6;
    // The pick window is over but a player's machine still loads its effects: the fight starts when it is done, or after
    // LDBrawlLoad::MaxWaitMs (StageEndsMs is 0 meanwhile).
    UPROPERTY() bool bWaitingForLoad = false;
    // Server ms the stage ends (pick window, settle), 0 when open-ended; ServerNowMs is the authority clock at publication.
    UPROPERTY() int64 StageEndsMs = 0;
    UPROPERTY() int64 ServerNowMs = 0;
    UPROPERTY() TArray<FLDBrawlBoardRow> Rows;
    UPROPERTY() TArray<FLDBrawlBoardRing> RingViews;
    // Rule constants the HUD times against. BallCapMs is a technical stop a ball never reaches; the clock to show is the
    // ring's RailDropAtMs, then the shrink (ShrinkMs from there).
    UPROPERTY() int32 BallCapMs = 0;
    UPROPERTY() int32 RailDropMs = 0;
    UPROPERTY() int32 ShrinkMs = 0;
    UPROPERTY() int32 ShrunkRadiusCm = 0;
    UPROPERTY() int32 BallResetMs = 0;
    // The champion's row after the tournament (255 before).
    UPROPERTY() uint8 Champion = 255;
    UPROPERTY() uint32 Serial = 0;
};

// The brawl's public board, spawned by ALDBrawlGameMode and replicated to every client (the HUD reads it).
UCLASS(NotPlaceable)
class LOCKDOWN_API ALDBrawlBoard : public AActor
{
    GENERATED_BODY()
public:
    ALDBrawlBoard();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void Publish(FLDBrawlBoardView&& View);
    const FLDBrawlBoardView& GetView() const { return View; }
    // A contender went down: its seat look, the floor under it, its facing and the ground direction of the blow (zero when
    // there was none). Presentation only (ULDBrawlStage::NoteFall); the score comes with the view.
    UFUNCTION(NetMulticast, Reliable)
    void MulticastFall(uint8 Seat, FVector_NetQuantize FloorCm, float YawDeg, FVector_NetQuantizeNormal Away);
    // The board of World, or null (not a brawl world, or not replicated yet).
    static const ALDBrawlBoard* Find(const UWorld* World);
private:
    UPROPERTY(Replicated) FLDBrawlBoardView View;
};
