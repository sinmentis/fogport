#pragma once

#include "CoreMinimal.h"

// 后街排行: the standing ranking of a machine's brawls, kept between matches (<Saved>/BrawlLadder.json, on the machine that
// hosts). The roster starts in its own order and every new player at the bottom. A placement duel (1v2, 3v4, 5v6) is played
// for it: a winner who stood below the loser takes the loser's place, and the loser the winner's.
struct LOCKDOWN_API FLDBrawlLadder
{
    // Best first.
    TArray<FString> Names;

    int32 PlaceOf(const FString& Name) const { return Names.IndexOfByKey(Name); }
    // Names not on it yet join at the bottom, in order.
    void Join(TConstArrayView<FString> Newcomers);
    // Whether the two changed places.
    bool Settle(const FString& Winner, const FString& Loser);

    FString ToJson() const;
    // False (Out unchanged) for anything but a list of distinct names.
    static bool FromJson(const FString& Text, FLDBrawlLadder& Out);

    static FString Path();
    // The saved ladder, or the roster's order when there is none; an unreadable file is logged and kept aside.
    static FLDBrawlLadder Load();
    bool Save() const;
};
