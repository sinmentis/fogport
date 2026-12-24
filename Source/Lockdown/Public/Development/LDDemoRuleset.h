#pragma once

#include "CoreMinimal.h"
#include "Framework/LDRuleset.h"

class FLDDemoContentSnapshot;
struct FLDBrawlCombat;
struct FLDBrawlBuild;

// 淫人王 plan v2: the brawl ruleset's own rules (SourceData/Demo/Rulesets/brawl.json "rules", projected by
// Scripts/DemoRulesets.py). Times are ms, lengths cm, ratios bp.
struct LOCKDOWN_API FLDBrawlRules
{
    int32 Seats = 6;
    int32 Level = 8;
    int64 PickFirstMs = 45000;
    int64 PickMs = 30000;
    int64 EntryMs = 3000;
    int64 BallResetMs = 4000;
    // The first part of the reset: the scored ball's bodies stay where they are before both stand up again.
    int64 BallFinishMs = 1500;
    // A ball ends by a knockout or a ring-out; the cap is only a technical stop (it logs an error).
    int64 BallCapMs = 60000;
    // A ball's edge: the rails drop RailDropMs after it goes live, then the ring shrinks evenly to ShrunkRadiusCm in ShrinkMs.
    int64 RailDropMs = 18000;
    int64 ShrinkMs = 17000;
    double ShrunkRadiusCm = 120.;
    int64 RoundSettleMs = 3000;
    int32 DuelWins = 2;
    // The placement round's duels beside the championship (3v4, 5v6), which waits for them.
    int32 PlacementWins = 1;
    int32 FinalWins = 3;
    int32 FinalLeaderHead = 1;
    int32 FirstRoundPicks = 4;
    int32 RoundPicks = 2;
    int32 OfferSize = 3;
    int32 LoserOfferSize = 4;
    int32 PickRerolls = 1;
    int32 LoserExtraRerolls = 1;
    int64 FamilyBiasBp = 5000;
    double ArenaRadiusCm = 700.;
    double EntryRadiusCm = 550.;

    // Round-robin rounds (every seat meets every other once) plus the placement round.
    int32 RobinRounds() const { return Seats - 1; }
    int32 Rounds() const { return Seats; }
    int64 PickWindowMs(int32 Round) const { return Round == 0 ? PickFirstMs : PickMs; }
    int32 PicksOf(int32 Round) const { return Round == 0 ? FirstRoundPicks : RoundPicks; }
};

// The ruleset catalogs beside the classic one. A ruleset's content is a complete second snapshot (the classic content
// with the overlay's parameters applied, validated by the same native readers) that answers to the classic root, so the
// handshake and the classic snapshot itself never change.
namespace LDDemoRuleset
{
    // The ruleset's snapshot and rules, derived once per process from the verified payload
    // Content/Lockdown/Data/Demo/ruleset_<name>.json (its hash and the classic payload hash it was derived from are both
    // checked against the build's contracts). Classic returns Classic itself. Game thread only.
    LOCKDOWN_API bool Load(ELDRuleset Ruleset, const TSharedPtr<const FLDDemoContentSnapshot>& Classic,
        TSharedPtr<const FLDDemoContentSnapshot>& Out, FString& Error);
    LOCKDOWN_API bool LoadBrawlRules(FLDBrawlRules& Out, FString& Error);
    // The parameters the overlay changes, by key (for logs and tests).
    LOCKDOWN_API bool Overridden(ELDRuleset Ruleset, TArray<FString>& Out, FString& Error);
    // Parses a ruleset payload's bytes (no hash check): the projected content and the rules object. For tests.
    LOCKDOWN_API bool ParseBrawlRules(const TArray<uint8>& Payload, FLDBrawlRules& Out, FString& Error);
    LOCKDOWN_API FString PayloadPath(ELDRuleset Ruleset);
    // The payload's combat switches (step 2, FLDBrawlCombat; the loaded catalog carries them in Definitions.Combat). For tests.
    LOCKDOWN_API bool ParseBrawlCombat(const TArray<uint8>& Payload, FLDBrawlCombat& Out, FString& Error);
    // The payload's build rules (FLDBrawlBuild; the loaded catalog carries them in Definitions.Build). For tests.
    LOCKDOWN_API bool ParseBrawlBuild(const TArray<uint8>& Payload, FLDBrawlBuild& Out, FString& Error);
    // The switches that are on, comma separated ("none"), for logs.
    LOCKDOWN_API FString DescribeCombat(const FLDBrawlCombat& Combat);
}
