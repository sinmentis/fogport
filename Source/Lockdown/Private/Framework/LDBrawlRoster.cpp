#include "Framework/LDBrawlRoster.h"

namespace
{
// Families, flaws, reaction times and distances: brawl_mode.json "roster" (BRAWL_MODEL.md §6, normal difficulty);
// Scripts/CheckOfflineContracts.py compares the two.
const FLDBrawlRosterEntry RosterEntries[] = {
    {TEXT("莽子"), TEXT("拳脚"), TEXT("fists"), TEXT("莽的"), TEXT("breakout_boxer"),
        TEXT("edge_chase"), 0, 270, 80, 0, 150, 4000, 500},
    {TEXT("钉哥"), TEXT("推人撞墙"), TEXT("push"), TEXT("钉人的"), TEXT("breakout_bowler"),
        TEXT("predictable_route"), 0, 380, 80, 0, 250, 6000, 1500},
    {TEXT("风筝"), TEXT("元素"), TEXT("element"), TEXT("放风筝的"), TEXT("breakout_reactor"),
        TEXT("early_dash"), 0, 310, 80, 0, 550, 5000, 2000},
    {TEXT("老包"), TEXT("摆件阵地"), TEXT("zone"), TEXT("守家的"), TEXT("breakout_foreman"),
        TEXT("stays_home"), 0, 310, 80, 0, 450, 5000, 1000},
    {TEXT("铁门"), TEXT("架招反打"), TEXT("counter"), TEXT("等你出手的"), TEXT("breakout_counter"),
        TEXT("fixed_parry"), 0, 420, 80, 0, 220, 9000, 0},
    {TEXT("快手"), TEXT("快手"), TEXT("tempo"), TEXT("连发的"), TEXT("breakout_brain_engine"),
        TEXT("dry_spell"), 2000, 440, 80, 0, 250, 7000, 3500},
};

TMap<TWeakObjectPtr<const UWorld>, TMap<FGuid, int32>>& Assigned()
{
    static TMap<TWeakObjectPtr<const UWorld>, TMap<FGuid, int32>> Map;
    return Map;
}
}

TConstArrayView<FLDBrawlRosterEntry> LDBrawlRoster::Entries() { return MakeArrayView(RosterEntries); }

int32 LDBrawlRoster::EntryOfSeat(int32 Slot, const FGuid& FirstSeat)
{
    const uint32 Count = uint32(UE_ARRAY_COUNT(RosterEntries));
    return int32((GetTypeHash(FirstSeat) % Count + uint32(FMath::Max(Slot, 0))) % Count);
}

void LDBrawlRoster::Assign(const UWorld* World, const TMap<FGuid, int32>& EntryOfContender)
{
    if (World) { Assigned().Add(World, EntryOfContender); }
}

const FLDBrawlRosterEntry* LDBrawlRoster::Of(const UWorld* World, const FGuid& Contender)
{
    const TMap<FGuid, int32>* Seats = World ? Assigned().Find(World) : nullptr;
    const int32* Entry = Seats ? Seats->Find(Contender) : nullptr;
    return Entry && RosterEntries[0].Name && *Entry >= 0 && *Entry < int32(UE_ARRAY_COUNT(RosterEntries)) ? &RosterEntries[*Entry] : nullptr;
}

void LDBrawlRoster::Clear(const UWorld* World)
{
    Assigned().Remove(World);
    for (auto It = Assigned().CreateIterator(); It; ++It) { if (!It->Key.IsValid()) { It.RemoveCurrent(); } }
}
