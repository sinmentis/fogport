#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "LDBrawlArenaMapCommandlet.generated.h"

// Builds the 淫人王 brawl map /Game/Lockdown/Brawl/Maps/L_BrawlArena and its floor material from code
// (docs/systems/BRAWL_ARENA.md): three ALDBrawlArena sites, the night lighting, fog and grade, player starts on every entry
// point and the baked navigation. Deterministic; it writes only under /Game/Lockdown/Brawl and touches no other map.
// Run by Scripts/BuildBrawlArena.ps1.
UCLASS()
class ULDBrawlArenaMapCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    ULDBrawlArenaMapCommandlet();
    virtual int32 Main(const FString& Params) override;

    static constexpr const TCHAR* MapPackage = TEXT("/Game/Lockdown/Brawl/Maps/L_BrawlArena");
    static constexpr const TCHAR* FloorPackage = TEXT("/Game/Lockdown/Brawl/Materials/M_LDBrawlFloor");
};
