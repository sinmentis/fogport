#pragma once

#include "CoreMinimal.h"
#include "AI/LDOpponentPolicy.h"

struct FLDWorldView;
struct FLDDemoWorldGeometry;
struct FLDProgressionView;
struct FLDCombatOwnerView;
enum class ELDOrderStatus : uint8;

// Read-only projection of the AI's authorized inputs into one policy frame (OPPONENT_AI.md §3.2).
// Every source is a projection a human contender also receives: its own owner views, its own observation
// frame and the static public world. Nothing here reaches a world, actor or another contender.
namespace LDOpponentFrame
{
    // Static public places: approved anchors joined with the content's camp placement and monster tier.
    LOCKDOWN_API bool ReadPublicPOIs(const FLDDemoWorldGeometry& World, const FLDDemoContentSnapshot& Catalog,
        TArray<FLDOpponentPOI>& Out, FString& Error);
    // Currently authorized units of one observation frame; fields outside the authorized mask stay unset.
    LOCKDOWN_API bool ReadObservedUnits(const FLDWorldView& View, uint32 MatchGeneration,
        const FLDDemoContentSnapshot& Catalog, TArray<FLDOpponentUnit>& Out, FString& Error);
    // The enemy warnings of one observation frame that are still pending (their public outline only).
    LOCKDOWN_API void ReadWarnings(const FLDWorldView& View, TArray<FLDOpponentWarning>& Out);
    // B01 T04-02: a visible rival contender winding up a line or cone active (its public Cast cue, ability and facing, as
    // a human sees the cast) adds a warning of that active's level-1 outline from the caster's foot along its facing,
    // until the cue's release. Appends to Out; the own body (OwnContender) is skipped. Each cast's warning carries its own
    // identity (the unit handle, the ability and the cue's start, View.SampledAtAuthorityMs less the cue's age), so rereading
    // one snapshot or a later sample of the same windup keeps it, and a rival in sight for several casts gets a separate
    // dodge decision for each.
    LOCKDOWN_API void ReadCastWarnings(const FLDWorldView& View, const FGuid& OwnContender, const FLDDemoContentSnapshot& Catalog,
        TArray<FLDOpponentWarning>& Out);
    // 淫人王 step 2, the duel brain: every visible attack of an enemy contender that would land on the own body at OwnFoot
    // if it stood still, as a human reads it: a lock-on, a flight, a line or a self area winding up (the public Cast cue, its
    // delivery, reach and width), a basic swing (the Attack cue and its combo step), a skill flight on its way (its public
    // look and heading, at the ruleset's flight speed) and the pending warnings already read (Warnings). Only with the
    // ruleset's DUEL.Brain on; appends to Out.
    LOCKDOWN_API void ReadDuelThreats(const FLDWorldView& View, const FGuid& OwnContender, const FVector& OwnFoot,
        const FLDDemoContentSnapshot& Catalog, const TArray<FLDOpponentWarning>& Warnings, TArray<FLDOpponentDuelThreat>& Out);
    // B01 T04-03: every camp-clear recovery orb in sight becomes a RecoveryOrb place on Surface, so the policy can walk
    // onto it like any public place. Appends to InOut.
    LOCKDOWN_API void ReadRecoveryOrbs(const FLDWorldView& View, FName Surface, TArray<FLDOpponentPOI>& InOut);
    // Spec §13: the public ground states in sight; those whose owner seat is not OwnSeat are an enemy's.
    LOCKDOWN_API void ReadGrounds(const FLDWorldView& View, uint8 OwnSeat, TArray<FLDOpponentGround>& Out);
    // The own projected attributes of an earlier read with exactly its projection inputs (LDAttributeProjection::Project is
    // pure over them and the catalog), so a decision whose build did not change reuses them.
    struct FOwnProjectionCache
    {
        const FLDDemoContentSnapshot* Catalog = nullptr;
        TOptional<FLDAttributeBuildValues> Values;
        FLDProjectedAttributes Final;
    };
    // Own actives, blueprints, stat points, the current active offer and queued opportunities, and (#198 B) the owned
    // components (with their placement) and opening base pick; derived attributes come from the shared pure projection over
    // the allocated points and installed components.
    // CardGrowth is the grow cards' match growth the own Combat view publishes (Y19-Y21), part of the derived attributes.
    LOCKDOWN_API bool ReadOwnBuild(const FLDProgressionView& Progression, const TArray<FLDDemoStatBonus>& CardGrowth,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentSelf& Out, FString& Error, FOwnProjectionCache* Cache = nullptr);
    // Own resources, basic readiness, Root, the build safe window and active-source readiness exactly as Combat reports them.
    LOCKDOWN_API bool ReadOwnCombat(const FLDCombatOwnerView& Combat, int64 NowMs, FLDOpponentSelf& Out, FString& Error);
    LOCKDOWN_API ELDOpponentOrderStatus OrderStatus(ELDOrderStatus Status);
    // Content ids are lowercase by contract and FNames compare case-insensitively, but a game build prints an FName with
    // whichever spelling was registered first. Every id the policy compares as text passes here;
    // an absent id is empty.
    LOCKDOWN_API FString CanonicalId(FName Id);
}
