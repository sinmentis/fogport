#pragma once

#include "CoreMinimal.h"
#include "LDRuleset.generated.h"

class UWorld;

// 淫人王 plan v2 ("旧模式怎么保住"): the one judgement of which rules a room or a match plays. New code reads only this;
// the classic match is Classic and stays the room's default, the practice field (练功场) is Practice, and 淫人王 is Brawl.
// Values are wire values (FLDLobbyView::Ruleset): append only.
UENUM()
enum class ELDRuleset : uint8 { Classic = 0, Practice = 1, Brawl = 2 };

// The brawl room: six seats (LDBrawl round robin); the arena fills the seats the humans leave with roster opponents.
namespace LDBrawlRoom
{
    inline constexpr int32 Seats = 6;
    inline constexpr int32 MaxHumans = 6;
}

namespace LDRuleset
{
    LOCKDOWN_API const TCHAR* Name(ELDRuleset Ruleset);
    // The player-facing room label of each ruleset.
    LOCKDOWN_API const TCHAR* Label(ELDRuleset Ruleset);
    LOCKDOWN_API bool IsKnown(uint8 Value);
    // The ruleset a world plays, from its map (PIE prefix ignored): the brawl arena map plays Brawl, the practice field
    // Practice, every other world Classic.
    LOCKDOWN_API ELDRuleset OfWorld(const UWorld* World);
    LOCKDOWN_API ELDRuleset OfPackage(const FString& PackageName);
}
