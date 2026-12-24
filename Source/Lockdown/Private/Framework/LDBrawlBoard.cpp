#include "Framework/LDBrawlBoard.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

ALDBrawlBoard::ALDBrawlBoard()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    PrimaryActorTick.bCanEverTick = false;
    SetNetUpdateFrequency(10.f);
}

void ALDBrawlBoard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDBrawlBoard, View);
}

void ALDBrawlBoard::Publish(FLDBrawlBoardView&& NewView)
{
    NewView.Serial = View.Serial + 1;
    View = MoveTemp(NewView);
    ForceNetUpdate();
}

const ALDBrawlBoard* ALDBrawlBoard::Find(const UWorld* World)
{
    if (!World) { return nullptr; }
    for (TActorIterator<ALDBrawlBoard> It(const_cast<UWorld*>(World)); It; ++It) { return *It; }
    return nullptr;
}
