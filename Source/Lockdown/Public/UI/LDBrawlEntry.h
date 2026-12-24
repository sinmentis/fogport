#pragma once
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UI/LDBrawlHud.h"
#include "LDBrawlEntry.generated.h"

// 淫人王: the curtain over the travel from the room to the arena, on this machine only. It falls when the seamless travel to
// the arena map starts, says what is coming, shows the first round's three pairings once the arena's board names the six
// fighters, and lifts by itself. It lives with the game instance, since every widget of the room goes with its world.
UCLASS()
class LOCKDOWN_API ULDBrawlEntry : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    // How long the pairings are read before the curtain lifts, and the longest it may hang without a board.
    static constexpr double ReadSeconds = 2.4;
    static constexpr double GiveUpSeconds = 60.;
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    bool IsUp() const { return Curtain.IsValid(); }
    // What the curtain shows at Now (FPlatformTime::Seconds).
    LDBrawlHud::FEntryView Read(double Now) const;
private:
    void NoteTravel(UWorld* World, const FString& Map);
    void NoteTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Reason);
    bool Step(float Delta);
    void Drop();
    TSharedPtr<class SWidget> Curtain;
    FTSTicker::FDelegateHandle Ticker;
    TArray<LDBrawlHud::FDuel> Duels;
    double RaisedAt = -1., PairedAt = -1., LeftAt = -1.;
};
