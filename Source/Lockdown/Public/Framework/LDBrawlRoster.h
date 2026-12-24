#pragma once

#include "CoreMinimal.h"

// 淫人王 plan v2 §对手: the fixed opponent roster, first version (six of the planned eight). Each has a name, a play family
// and the breakout preset (LDBreakoutPresets) it always builds toward, so its picks follow its family from the first offer.
// Temperaments, visible flaws and lines are later content work; the names are placeholders until then.
struct FLDBrawlRosterEntry
{
    const TCHAR* Name;
    // 打法族 shown on the board and in the pick window.
    const TCHAR* Family;
    // The archetype (原型) of the plan's table.
    const TCHAR* Archetype;
    const TCHAR* BreakoutGoal;
};

namespace LDBrawlRoster
{
    LOCKDOWN_API TConstArrayView<FLDBrawlRosterEntry> Entries();
    // Server: the roster entry each opponent seat plays this match (set by ALDBrawlGameMode at the start, cleared when the
    // world ends). Null for a human or outside a brawl.
    LOCKDOWN_API void Assign(const UWorld* World, const TMap<FGuid, int32>& EntryOfContender);
    LOCKDOWN_API const FLDBrawlRosterEntry* Of(const UWorld* World, const FGuid& Contender);
    LOCKDOWN_API void Clear(const UWorld* World);
}
