#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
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
    // Server ms the stage ends (pick window, settle), 0 when open-ended; ServerNowMs is the authority clock at publication.
    UPROPERTY() int64 StageEndsMs = 0;
    UPROPERTY() int64 ServerNowMs = 0;
    UPROPERTY() TArray<FLDBrawlBoardRow> Rows;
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
    // The board of World, or null (not a brawl world, or not replicated yet).
    static const ALDBrawlBoard* Find(const UWorld* World);
private:
    UPROPERTY(Replicated) FLDBrawlBoardView View;
};
