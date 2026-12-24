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
    // The same family in brawl.json "families": the three skills and the core card it starts with.
    const TCHAR* FamilyId;
    // The archetype (原型) of the plan's table.
    const TCHAR* Archetype;
    const TCHAR* BreakoutGoal;
    // 淫人王 step 2, the duel brain (SourceData/Brawl/brawl_mode.json roster[].flaw on claude/brawl-model, BRAWL_MODEL.md §6):
    // the flaw a player can use against it (edge_chase, predictable_route, early_dash, stays_home, fixed_parry, dry_spell),
    // its length where it has one, the normal difficulty's reaction time (a normal draw of mean and spread) and the share of
    // visible attacks it never answers.
    const TCHAR* Flaw;
    int32 FlawMs;
    int32 ReactionMeanMs;
    int32 ReactionSdMs;
    int32 MissBp;
    // The distance it fights at (cm): the reach of its family's main skills (fists and counters in basic reach).
    int32 PreferCm;
    // How it plays the rival's mistakes and its own bluffs (bp, starting values of the second gameplay audit, item 7): the
    // share of his open moments (an E or a parry that caught nothing) it goes in on, and of its held E's chances it spends on
    // a windup it means to cut short.
    int32 PunishBp;
    int32 FeintBp;
};

namespace LDBrawlRoster
{
    LOCKDOWN_API TConstArrayView<FLDBrawlRosterEntry> Entries();
    // Server: the roster entry each opponent seat plays this match (set by ALDBrawlGameMode at the start, cleared when the
    // world ends). Null for a human or outside a brawl.
    // The roster entry of opponent seat Slot: the seats run through the roster from an entry the first seat's fresh id draws,
    // so the one a human's seat leaves out changes from match to match. Every seat of a match passes the same FirstSeat.
    LOCKDOWN_API int32 EntryOfSeat(int32 Slot, const FGuid& FirstSeat);
    LOCKDOWN_API void Assign(const UWorld* World, const TMap<FGuid, int32>& EntryOfContender);
    LOCKDOWN_API const FLDBrawlRosterEntry* Of(const UWorld* World, const FGuid& Contender);
    LOCKDOWN_API void Clear(const UWorld* World);
}
