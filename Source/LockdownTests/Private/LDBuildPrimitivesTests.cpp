#include "LDVisionTestParameters.h"
#include "Combat/LDAutoEmpower.h"
#include "Development/LDBreakoutPresets.h"
#include "Combat/LDMomentum.h"
#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatKeywords.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatMechanics.h"
#include "Combat/LDTacticalRules.h"
#include "Framework/LDPacingTypes.h"
#include "Combat/LDDashContactRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDAttributeProjection.h"
#include "Development/LDProgressionRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "EngineUtils.h"
#include "Character/LDFlightTrailComponent.h"
#include "Character/LDNativeMotionTypes.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDCampGrowth.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapDefinition.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Combat/LDGroundLanding.h"
#include "Combat/LDGroundFan.h"
#include "World/LDWorldQueryTypes.h"
#include "World/LDSpawnPlacement.h"
#include "World/LDArenaFenceMarker.h"
#include "World/LDBreakableProp.h"
#include "Vision/LDVisionDirector.h"
#include "Vision/LDWorldViewRelay.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/RootMotionSource.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Engine.h"
#include "UnrealEngine.h"
#include "AssetCompilingManager.h"
#include "Engine/World.h"
#include "Engine/PrimaryAssetLabel.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/UObjectIterator.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Navigation/LDPathSteering.h"
#include "Framework/LDGameState.h"
#include "Framework/LDMatchProviders.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"
#include "LDTestWorld.h"
#include "UI/LDHUDModel.h"
#include "Character/LDCastLook.h"
#include "AI/LDOpponentFrame.h"
#include "AI/LDOpponentPolicy.h"
#include "Character/LDHitFeel.h"
#include "Character/LDHitVfx.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Combat/LDCombatPreInput.h"
#include "Combat/LDEffectOps.h"
#include "Combat/LDMilestones.h"
#include "Misc/ScopeExit.h"
#include "Core/LDLog.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if WITH_DEV_AUTOMATION_TESTS

// #147 build v7 combat primitives (docs/systems/COMBAT_AND_GROWTH.md, "构筑 v7 战斗原语") and the #198 build safe window.
// The installed base components that feed the trigger handlers are covered by LDComponentCombatTests.

struct FLDBuildPrimitivesAccess
{
    enum class EMotionCase { Swap, Leap, Arena };
    static bool RunNativeMotion(FAutomationTestBase& Test, EMotionCase Case);
    static bool RunDeliveryCards(FAutomationTestBase& Test);
    static TMap<TWeakObjectPtr<ALDCharacter>, FLDBodyCombatState>& Bodies(ALDCombatDirector& Driver) { return Driver.Bodies; }
    static TMap<FGuid, FLDCombatEntityRecord>& Records(ALDCombatDirector& Driver) { return Driver.Records; }
    static bool StartLeap(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ALDCharacter& Actor, const FVector& To, int64 DurationMs,
        int64 NowMs, FString& Error, int64 ReturnMs=0) { return Driver.StartLeap(Body, Actor, To, DurationMs, NowMs, Error, ReturnMs); }
    static TArray<FLDCombatHit>& PendingHits(ALDCombatDirector& Driver) { return Driver.PendingHits; }
    // Schema 51 presentation records: the thorn returns shown and the last one; a body's public observation facts.
    static uint32 ThornReturnsShown(const ALDCombatDirector& Driver) { return Driver.ThornReturnsShown; }
    static const ALDCombatDirector::FThornReturnNote& LastThornReturn(const ALDCombatDirector& Driver) { return Driver.LastThornReturn; }
    static bool AppendObservedAction(const ALDCombatDirector& Driver, const ALDCharacter& Body, int64 NowMs, FLDObservedPublicFacts& Out,
        FString& Error) { return Driver.AppendObservedAction(Body, NowMs, Out, Error); }
    static int64 NextDueMs(const ALDCombatDirector& Driver, int64 NowMs) { return Driver.NextDueMs(NowMs); }
    static auto& Flings(ALDCombatDirector& Driver) { return Driver.Flings; }
    static bool TryBlinkBack(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatSourceRef& Source,
        int64 NowMs, bool& bBlinked, FString& Error) { return Driver.TryBlinkBack(Body, Actor, Source, NowMs, bBlinked, Error); }
    static void NoteBlinkAnchor(ALDCombatDirector& Driver, const FGuid& Source, const FGuid& EffectId, int64 AtMs, const FLDBodyCombatState* Knocked)
    { Driver.NoteBlinkAnchor(Source, EffectId, AtMs, Knocked); }
    static bool BlinkSpot(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FGuid& EffectId, const FVector& Foot,
        FVector& Spot, double& StandOff) { return Driver.BlinkSpot(Body, EffectId, Foot, Spot, StandOff); }
    static bool AdvanceBranches(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceBranches(NowMs, Error); }
    static bool AdvanceRoutes(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceRoutes(NowMs, Error); }
    static auto& MonsterStrikes(ALDCombatDirector& Driver){return Driver.MonsterStrikes;}
    static bool MonsterRelease(ALDCombatDirector& D,ALDCharacter& A,FLDBodyCombatState& B,const FLDCombatAction& Action,ELDCombatReject& Reject,FString& Error)
    {return D.ReleaseMonsterSkill(A,B,Action,Reject,Error);}
    static bool MonsterStep(ALDCombatDirector& D,int64 Now,FString& Error){return D.AdvanceMonsterStrikes(Now,Error);}
    static TArray<FLDCombatZone>& Zones(ALDCombatDirector& Driver) { return Driver.Zones; }
    static bool Shove(ALDCombatDirector& Driver, FLDBodyCombatState& Holder, const FLDCombatSourceRef& Source, const FLDCombatBodyRef& Target,
        int64 NowMs, FString& Error)
    {
        FLDCombatShoveTerms Terms;
        return Driver.ShoveTermsOf(Holder, Source, Terms, Error)
            && Driver.ShoveOnContact(Holder, Terms, Source, FGuid::NewGuid(), Target, NowMs, Error);
    }
    static bool ShoveScaled(ALDCombatDirector& Driver, FLDBodyCombatState& Holder, const FLDCombatSourceRef& Source,
        const FLDCombatBodyRef& Target, int64 NowMs, int64 ScaleBp, double AddCm, FString& Error)
    {
        FLDCombatShoveTerms Terms;
        if (!Driver.ShoveTermsOf(Holder, Source, Terms, Error)) { return false; }
        Terms.PushScaleBp = ScaleBp;
        Terms.PushAddCm = AddCm;
        return Driver.ShoveOnContact(Holder, Terms, Source, FGuid::NewGuid(), Target, NowMs, Error);
    }
    static void Demolish(ALDCombatDirector& Driver, const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs)
    { Driver.DemolishInCircle(Centre, RadiusCm, Payload, NowMs, nullptr); }
    static bool Reflect(ALDCombatDirector& Driver, FLDCombatProjectile& Flight, const FLDBodyCombatState& By, const FVector& At, int64 NowMs)
    { return Driver.ReflectFlight(Flight, By, At, NowMs); }
    static int64 DisplacementKeep(ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64 NowMs)
    { return Driver.DisplacementKeepBp(Body, NowMs); }
    // Phase 2F: the final's emblem rush, its carriers' overheat watch and the 加速带 boost itself.
    static FLDTurfRush& Rush(ALDGameMode& Mode) { return Mode.TurfRush; }
    static FLDCarrierHeat& Heat(ALDGameMode& Mode, uint64 Serial) { return Mode.Chase.Heats.FindOrAdd(Serial); }
    static bool Overheated(const ALDGameMode& Mode, const FGuid& Contender) { return Mode.IsCarrierOverheated(Contender); }
    static bool Boost(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ALDCharacter& Actor, int64 SpeedBp, int64 DurationMs, int32 Wards,
        int64 NowMs, FString& Error)
    { return Driver.ApplyChaseBoost(Body, Actor, SpeedBp, DurationMs, Wards, NowMs, Error); }
    static uint32 HeavyCarries(ALDCombatDirector& Driver, const FGuid& Entity) { return Driver.Records.FindChecked(Entity).HeavyCarryCount; }
    static void SpendHeavyCarry(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const ULDCharacterMovementComponent& Move, double FullCm,
        double KeptCm, int64 NowMs)
    { Driver.SpendHeavyCarry(Body, Move, FullCm, KeptCm, NowMs); }
    static bool Knockback(ALDCombatDirector& Driver, ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs,
        FString& Error)
    { bool bApplied = false; return Driver.ApplyKnockback(Target, Body, Hit, NowMs, bApplied, Error); }
    // Phase 4R: a street vehicle's overload burst at FootCm (LDCombatEnvironment.cpp).
    static bool BurstPropOverload(ALDCombatDirector& Driver, const FVector& FootCm, int64 NowMs, FString& Error)
    { return Driver.BurstPropOverload(FootCm, FGuid(), NowMs, Error); }
    static bool ForcedPush(ALDCombatDirector& Driver, ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Push,
        const FVector& Way, int64 NowMs, FString& Error)
    { return Driver.ForcedPush(Target, Body, Push, Way, false, NowMs, Error); }
    static bool Takedown(ALDCombatDirector& Driver, const FGuid& Entity, bool bKill, const FLDBodyCombatState& Victim, int64 WindowMs,
        int64 NowMs, FString& Error)
    { return Driver.OnCardTakedown(Entity, bKill, Victim, WindowMs, NowMs, Error); }
    static bool DashContact(ALDCombatDirector& Driver, FLDBodyCombatState& Body, FLDCombatDashContact& Dash, const FGuid& Target,
        int64 NowMs, FString& Error)
    { return Driver.OnDashContact(Body, Dash, ELDVictimKind::Contender, NowMs, Error, Target); }
    static bool ApplyHit(ALDCombatDirector& Driver, const FLDCombatHit& Hit, FString& Error) { return Driver.ApplyHit(Hit, Error); }
    static bool AdvanceBurns(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceBurns(NowMs, Error); }
    static bool LandBasic(ALDCombatDirector& Driver, ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
        FString& Error)
    { return Driver.LandBasic(Actor, Body, Action, Error); }
    static bool ApplyCleanses(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDDemoAbilityValues& Values, int64 NowMs)
    { return Driver.ApplyCleanses(Body, Values, NowMs); }
    static void CueBody(ALDCombatDirector& Driver, FLDBodyCombatState& Body, uint8 Event, int64 NowMs) { Driver.CueBody(Body, Event, NowMs); }
    static void ExpireStatuses(ALDCombatDirector& Driver, int64 NowMs) { Driver.ExpireStatuses(NowMs); }
    static void CancelEntityEffects(ALDCombatDirector& Driver, const FGuid& Entity) { Driver.CancelEntityEffects(Entity); }
    static void ForgetCrossingFoot(ALDCombatDirector& Driver, const FGuid& Entity) { Driver.ForgetCrossingFoot(Entity); }
    static bool FollowAttached(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.FollowAttachedCreations(NowMs, Error); }
    static bool PinWall(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact,
        double RemainingCm, int64 NowMs, FString& Error, bool& bPinned)
    { return Driver.PinOnWall(Body, Actor, Impact, RemainingCm, ELDWallSurface::Concrete, NowMs, Error, &bPinned); }
    static void KeywordStatuses(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out)
    { Driver.AppendKeywordStatuses(Body, NowMs, Out); }
    static void MarkBuildUnsafe(ALDCombatDirector& Driver, const FGuid& Entity, int64 NowMs) { Driver.MarkBuildUnsafe(Entity, NowMs); }
    static void AbandonAction(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ELDCombatReject Reason) { Driver.AbandonAction(Body, Reason); }
    static void CancelWindupForDash(ALDCombatDirector& Driver, FLDCombatEntityRecord& Record, FLDBodyCombatState& Body, int64 NowMs)
    { Driver.CancelWindupForDash(Record, Body, NowMs); }
    static bool ReleaseBasic(ALDCombatDirector& Driver, ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
        ELDCombatReject& Outcome, FString& Error)
    { return Driver.ReleaseBasic(Actor, Body, Action, Outcome, Error); }
    static FLDProtoSettings& Proto(ALDCombatDirector& Driver) { return Driver.Proto; }
    static void AdvanceAgency(ALDCombatDirector& Driver, int64 NowMs) { Driver.AdvanceAgency(NowMs); }
    static bool ActiveOf(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source,
        const FLDDemoAbilityDefinition* Ability, FLDCombatActiveTerms& Out) { return Driver.ActiveOf(Record, Source, Ability, Out); }
    static bool CardsOn(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, ELDDemoEffectOp Op, const FLDCombatSourceRef& Exit,
        TArray<FLDPassiveEffectRef>& Out, FString& Error)
    { return Driver.CardsOn(Body.AttributeProjection, Op, Exit, Out, Error); }
    static void FinishAction(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ELDCombatReject Reason, bool bReleased)
    { Driver.FinishAction(Body, Reason, bReleased); }
    static bool ReleaseMechanics(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDDemoAbilityValues& Values, const FVector& Origin, const FVector& Point, FString& Error)
    {
        FLDCombatActiveTerms Terms;
        Terms.Values = Values;
        return Driver.ReleaseMechanics(Body, Source, Terms, Origin, Point, (Point-Origin).GetSafeNormal2D(), FGuid::NewGuid(), 0, MakeShared<FLDCombatCastLedger>(), Error);
    }
    static void Bind(ALDGameMode& Mode, ALDCombatDirector& Driver, const TSharedPtr<const FLDDemoContentSnapshot>& Catalog)
    {
        Mode.Combat = &Driver;
        Mode.DemoContent = Catalog;
    }
    static void SetNow(ALDGameMode& Mode, int64 NowMs) { Mode.AuthorityNowMs = NowMs; }
    static bool InstallBodyProjection(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ALDCharacter* Actor,
        const FLDAttributeProjection& Projection, int64 NowMs, FString& Error)
    {
        return Driver.InstallBodyProjection(Body, Actor, Projection, NowMs, Error);
    }
    static bool Delivery(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDDemoAbilityValues& Values,
        const FLDDemoTargetDefinition& Target, const FLDCombatAction& Action, FLDCombatHit& Hit, int64 Now, bool& Handled, FString& Error)
    {
        FLDCombatActiveTerms Terms;
        Terms.Values = Values;
        Terms.Target = Target;
        return Driver.StartSkillDelivery(Body, Terms, Action, Hit, Now, Handled, Error);
    }
    static TArray<FLDCombatGroundEffect>& Ground(ALDCombatDirector& Driver) { return Driver.GroundEffects; }
    // #198 elements.
    static TArray<FLDCombatFog>& Fogs(ALDCombatDirector& Driver) { return Driver.Fogs; }
    // Issue #287 P4 ground states.
    static TArray<FLDGroundState>& GroundStates(ALDCombatDirector& Driver) { return Driver.GroundStates; }
    static bool SpawnGround(ALDCombatDirector& Driver, ELDGroundStateKind Kind, const FLDElementApplier& Owner, const FVector& Centre,
        int64 NowMs, FString& Error) { return Driver.SpawnGround(Kind, Owner, Centre, NowMs, Error); }
    static bool ConvertGround(ALDCombatDirector& Driver, const FVector& Foot, ELDCombatElement Incoming, const FLDElementApplier& Applier,
        int64 NowMs, FString& Error) { return Driver.ConvertGroundAt(Foot, Incoming, Applier, NowMs, Error); }
    static bool AdvanceGround(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceGround(NowMs, Error); }
    // Spec §5 N4 bags.
    static TArray<FLDCombatBag>& Bags(ALDCombatDirector& Driver) { return Driver.Bags; }
    // The r2 card library's runtime pieces.
    static TArray<FLDCombatTape>& Tapes(ALDCombatDirector& Driver) { return Driver.Tapes; }
    static bool ReleaseLibrary(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDCombatActiveTerms& Terms, const FVector& Origin, const FVector& Point, FString& Error,
        const FVector& LineAlong = FVector::ZeroVector)
    {
        // A ground release carries no facing (LDCombatActions admits a ground point with a zero direction).
        const FVector Direction = Terms.Target.Mode == ELDDemoTargetMode::GroundPoint ? FVector::ZeroVector : (Point-Origin).GetSafeNormal2D();
        return Driver.ReleaseLibrary(Body, Source, Terms, Origin, Point, Direction, FGuid::NewGuid(), 0, Error, LineAlong);
    }
    static TArray<FLDCombatTether>& Tethers(ALDCombatDirector& Driver) { return Driver.Tethers; }
    // 连体婴's pairing at NowMs, and a contender's spawn protection or rest-space stay as the life domain reports them.
    static void PairDailyTethers(ALDCombatDirector& Driver, double ReachCm, double LengthCm, int64 DurationMs, int64 RetieMs, int64 NowMs)
    { Driver.PairDailyTethers(ReachCm, LengthCm, DurationMs, RetieMs, NowMs); }
    static void Protect(ALDGameMode& Mode, const FGuid& Contender, int64 UntilMs)
    {
        auto& Life = Mode.Lives.FindOrAdd(Contender);
        Life.Kind = ELDVictimKind::Contender;
        Life.Phase = ELDLifePhase::Alive;
        Life.ProtectedUntilMs = UntilMs;
    }
    static TSet<FGuid>& RestLives(ALDGameMode& Mode) { return Mode.RestLives; }
    static bool PlaceStake(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDDemoEffectDefinition& Line, const FVector& At, const TSharedPtr<FLDCombatCastLedger>& Ledger, int64 NowMs, FString& Error)
    { return Driver.PlaceStake(Body, Source, Line, At, FGuid::NewGuid(), Ledger, NowMs, Error); }
    static void LinkSegments(const ALDCombatDirector& Driver, TArray<FLDCombatLinkSegment>& Out) { Driver.LinkSegments(Out); }
    static bool AdvanceLibrary(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceLibrary(NowMs, Error); }
    static bool OwnerCardStacks(ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record, const FLDBodyCombatState* Body,
        const FLDAttributeProjection& Projection, int64 NowMs, TArray<FLDCombatCardStackView>& Out)
    { return Driver.OwnerCardStacks(Record, Body, Projection, NowMs, Out); }
    // Stat milestones.
    static void NoteHealthPaid(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 PaidP2, int64 NowMs)
    { Driver.NoteHealthPaid(Body, PaidP2, NowMs); }
    static bool FinisherCrit(const ALDCombatDirector& Driver, const FLDBodyCombatState& Source, const FLDCombatBodyRef& Target)
    { return Driver.FinisherCrit(Source, Target); }
    static bool InstallmentApplies(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, bool bInnate, bool bOther, int64 CostP2)
    { return Driver.InstallmentApplies(Body, bInnate, bOther, CostP2); }
    static bool InstallmentCooldownMs(const ALDCombatDirector& Driver, const FLDDemoContentSnapshot& Content, const FLDBodyCombatState& Body,
        int64 InstallmentMs, bool bFreeSkillDay, int64& Out, FString& Error)
    { return Driver.InstallmentCooldownMs(Content, Body, InstallmentMs, bFreeSkillDay, Out, Error); }
    static bool AdvanceMilestones(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceMilestones(NowMs, Error); }
    static void DropLostMilestones(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDMilestoneTiers& Before, int64 NowMs)
    { Driver.DropLostMilestones(Body, Before, NowMs); }
    static bool ExpireShields(FLDBodyCombatState& Body, int64 NowMs)
    { return LDTactical::ExpireTimedStatuses(Body.Roots, Body.Shield, Body.Resources.ShieldP2, NowMs).bShieldChanged; }
    static void ReadOwnerMilestones(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64 NowMs, FLDCombatOwnerView& Out)
    { Driver.ReadOwnerMilestones(Body, NowMs, Out); }
    static bool AdvanceStaggerBleeds(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceStaggerBleeds(NowMs, Error); }
    static bool AdvanceSynergyStates(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceSynergyStates(NowMs, Error); }
    static bool PlaceBag(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatHit& Payload, const FLDDemoEffectDefinition& Effect,
        const FVector& Centre, int64 NowMs, FString& Error) { return Driver.PlaceBag(Body, Payload, Effect, Centre, NowMs, Error); }
    static bool PlaceWall(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatHit& Payload, const FLDDemoEffectDefinition& Effect,
        const FVector& Centre, const FVector& Along, int64 NowMs, FString& Error)
    { return Driver.PlaceBag(Body, Payload, Effect, Centre, NowMs, Error, false, Along); }
    static void ClearBags(ALDCombatDirector& Driver) { Driver.RemoveBags([](const FLDCombatBag&) { return true; }); }
    static bool WallShields(const ALDCombatDirector& Driver, const FVector& From, const FVector& To) { return Driver.WallShields(From, To); }
    static bool AdvanceBags(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceBags(NowMs, Error); }
    static void HitBags(ALDCombatDirector& Driver, const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs)
    { FString Error; Driver.HitBagsInCircle(Centre, RadiusCm, Payload, NowMs, Error); }
    static int32 BagOnSegment(const ALDCombatDirector& Driver, const FGuid& Source, const FVector& From, const FVector& To, double& At,
        const FGuid& EffectId = FGuid())
    { return Driver.FirstBagOnSegment(Source, From, To, 10., At, EffectId); }
    static FVector BagFace(const FLDCombatBag& Bag, const FVector& At, const FVector& Way) { return ALDCombatDirector::BagFaceNormal(Bag, At, Way); }
    static double BagGap(const FLDCombatBag& Bag, const FVector& At) { return ALDCombatDirector::BagGap2D(Bag, At); }
    static FVector BagPoint(const FLDCombatBag& Bag, const FVector& At) { return ALDCombatDirector::BagNearest(Bag, At); }
    static bool KickBag(ALDCombatDirector& Driver, FLDCombatBag& Bag, const FVector& Foot, int64 NowMs, FString& Error)
    { return Driver.KickOwnBag(Bag, Foot, NowMs, Error); }
    static bool OwnBagNearest(const ALDCombatDirector& Driver, const FGuid& Owner, const FGuid& Key, const FVector& From, FVector& Out)
    { return Driver.OwnBagNearest(Owner, Key, From, Out); }
    static void GroundFanSpots(const FVector& From, const FVector& Point, const FLDDemoEffectDefinition* Fan, TArray<FVector>& Out,
        double RangeCm = 0.)
    { ALDCombatDirector::GroundFanSpots(From, Point, Fan, RangeCm, Out); }
    static bool LandFanSpots(const ALDCombatDirector& Driver, const ALDCharacter& Caster, TArray<FVector>& Spots, TArray<double>& Yaws,
        FString& Error)
    { return Driver.LandFanSpots(Caster, Spots, &Yaws, Error); }
    static bool AreaSees(const ALDCombatDirector& Driver, const FVector& Anchor, const FVector& Point, bool& bSees, FString& Error)
    { return Driver.AreaSees(Anchor, Point, bSees, Error); }
    static void GroundFactors(const ALDCombatDirector& Driver, const FLDBodyCombatState& Source, const FLDBodyCombatState& Target,
        TArray<FLDDamageFactor>& Out) { Driver.GroundFactors(Source, Target, Out); }
    static TArray<FLDCombatReactionFact>& Reactions(ALDCombatDirector& Driver) { return Driver.ReactionFacts; }
    static bool RunAutoRecasts(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.RunAutoRecasts(NowMs, Error); }
    static auto& AutoRecasts(ALDCombatDirector& Driver) { return Driver.AutoRecasts; }
    static bool AdvanceElements(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceElements(NowMs, Error); }
    static bool GrantShield(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2, int64 NowMs, FString& Error)
    { return Driver.GrantShieldTo(Body, AmountP2, 3000, FGuid::NewGuid(), Body.Victim.EntityId, NowMs, Error); }
    static bool Heal(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2) { return Driver.HealBody(Body, AmountP2); }
    static bool HealSourced(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2, const FLDCombatSourceRef& Source, FString& Error)
    { return Driver.HealBody(Body, AmountP2, Source, nullptr, FGuid(), &Error); }
    static bool Regenerate(ALDCombatDirector& Driver, int64 NowMs, FString& Error)
    {
        const FLDDemoContentParameters& P = Driver.Catalog()->Get().Parameters;
        return Driver.RegenerateBodies({P.OutOfCombatRegenDelayMs, P.OutOfCombatMaxHPRegenBp}, NowMs, Error);
    }
    static bool ApplyReactionElement(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ELDCombatElement Element,
        const FLDCombatBodyRef& SourceRef, const FLDCombatSourceRef& Source, int64 NowMs, FString& Error)
    {
        FLDElementApplier Applier;
        Applier.SourceEntity = SourceRef.Victim.EntityId;
        Applier.SourceBody = SourceRef;
        Applier.CreditOwner = SourceRef.Victim.EntityId;
        Applier.Source = Source;
        Applier.Level = 6;
        return Driver.ApplyElement(Body, Element, Applier, Element == ELDCombatElement::Fire ? 1 : 0, FGuid::NewGuid(), NowMs, Error);
    }
    // #198 B components.
    static bool ResolveDashCompletions(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.ResolveDashCompletions(NowMs, Error); }
    static bool Collect(const ALDCombatDirector& Driver, const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
        TArray<FLDPassiveEffectRef>& Out, FString& Error)
    { return Driver.CollectPassiveEffects(Projection, Op, Out, Error); }
    // Phase 2E.
    static bool OnBasicLanded(ALDCombatDirector& Driver, FLDBodyCombatState& Body, FLDCombatHit& Primary, TArray<FLDCombatHit>& Extra,
        FString& Error)
    { return Driver.OnBasicLanded(Body, Primary, Extra, Error); }
    static bool MalletThirdTerms(const ALDCombatDirector& Driver, const FLDAttributeProjection& Projection, int64& OutBonusBp,
        int64& OutWallStunMs, FName& OutKey, FString& Error)
    { return Driver.MalletThirdTerms(Projection, OutBonusBp, OutWallStunMs, OutKey, Error); }
    static auto& CardTriggerCues(ALDCombatDirector& Driver) { return Driver.CardTriggerCues; }
    // Phase 2E action cards (LDCombatCards2E.cpp).
    static bool ActionCardTerms(ALDCombatDirector& Driver, FLDCombatHit& Hit, FLDBodyCombatState& Target, FLDBodyCombatState& Source,
        int64 NowMs, FString& Error)
    { return Driver.ApplyActionCardTerms(Hit, Target, Source, NowMs, Error); }
    static void RefundRelease(ALDCombatDirector& Driver, const FLDCombatHit& Hit, FLDBodyCombatState& Source, FLDBodyCombatState* Target,
        int64 NowMs)
    { Driver.RefundReleaseCooldown(Hit, Source, Target, NowMs); }
    static bool SettleMends(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.SettleMends(NowMs, Error); }
    // Recipe-only effects (LDCombatRecipes.cpp).
    static bool Catch(ALDCombatDirector& Driver, const FLDCombatProjectile& Flight, const FVector& At, int64 NowMs, FString& Error)
    { return Driver.CatchReturnedFlight(Flight, At, NowMs, Error); }
    static bool PushBlock(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact,
        bool bBody, const ALDCharacter* Blocker, int64 NowMs, FString& Error, double RemainingCm = -1.)
    { return Driver.AnswerPushBlock(Body, Actor, Impact, bBody, Blocker, NowMs, Error, nullptr, RemainingCm < 0. ? Impact.PushCm : RemainingCm); }
    static bool RefundJuggle(ALDCombatDirector& Driver, FLDBodyCombatState& Source, FName From, int64 NowMs, FString& Error)
    { return Driver.RefundJuggle(Source, From, NowMs, Error); }
    static bool HealTab(ALDCombatDirector& Driver, const FLDCombatHit& Settle, FString& Error) { return Driver.HealSettledTab(Settle, Error); }
    static bool ArmStance(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs, FString& Error)
    { return Driver.ArmStanceBurst(Body, Source, NowMs, Error); }
    static bool SecondBurst(ALDCombatDirector& Driver, const FLDCombatHit& Payload, const FLDCombatBodyRef& Carrier, FString& Error)
    { return Driver.QueueSecondBurst(Payload, Carrier, Error); }
    static bool BodyRebound(const ALDCombatDirector& Driver, const FLDBodyCombatState& Holder, const FLDBodyCombatState& Victim,
        FLDCombatHit& Push, FString& Error) { return Driver.TakeBodyRebound(Holder, Victim, Push, Error); }
    static bool IceDashCut(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64& OutBp, FString& Error)
    { return Driver.IceDashCutBp(Body, OutBp, Error); }
    static bool BindGuardRebound(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FGuid& EffectId, FString& Error)
    { return Driver.BindGuardRebound(Body, Source, EffectId, Error); }
    static bool ScheduleAutoRecasts(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action, int64 NowMs, FString& Error)
    { return Driver.ScheduleAutoRecasts(Body, Source, Terms, Action, nullptr, NowMs, Error); }
    static void AimBarrageShot(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const ALDCharacter& Actor,
        FLDCombatAction& Shot) { Driver.AimBarrageShot(Body, Actor, Shot); }
    static int64 QuickWitCut(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs)
    { return Driver.QuickWitCutBp(Body, Source, NowMs); }
    static bool DecayGrowth(ALDCombatDirector& Driver, const FGuid& Entity, int64 NowMs, FString& Error)
    { return Driver.DecayCardGrowth(Entity, NowMs, Error); }
    static bool SnapshotOnHit(const ALDCombatDirector& Driver, const FLDBodyCombatState& Source, FLDCombatHit& Hit, FString& Error)
    { return Driver.SnapshotOnHit(Source, 10000, Hit, Error); }
    // #198 F mods and connectors.
    static bool Compile(const ALDCombatDirector& Driver, const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
        FLDCombatActiveTerms& Terms, FString& Error)
    { return Driver.CompileActive(Projection, Source, Terms, Error); }
    static bool CastRange(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDDemoTargetDefinition& Target,
        double& OutCm, FString& Error)
    { return Driver.CastRangeCm(Body, Target, OutCm, Error); }
    static bool ReleaseFactors(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record,
        const FLDCombatSourceRef& Source, int64 NowMs, TArray<FLDDamageFactor>& Out, FString& Error)
    { return Driver.ReleaseFactors(Body, Record, Source, nullptr, NowMs, Out, Error); }
    static bool HitFactors(ALDCombatDirector& Driver, FLDBodyCombatState& Source, FLDBodyCombatState& Target, const FLDCombatHit& Hit,
        int64 NowMs, TArray<FLDDamageFactor>& Out, TArray<FLDCombatSetupMark>& Taken, FString& Error)
    { return Driver.HitFactors(&Source, Target, Hit, NowMs, Out, Taken, Error); }
    static bool ReleaseTerms(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDCombatActiveTerms& Terms, const FVector& Origin, const FVector& Point, FString& Error)
    { return Driver.ReleaseMechanics(Body, Source, Terms, Origin, Point, (Point-Origin).GetSafeNormal2D(), FGuid::NewGuid(), 0, MakeShared<FLDCombatCastLedger>(), Error); }
    static bool DeliverTerms(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms,
        const FLDCombatAction& Action, FLDCombatHit& Hit, int64 Now, bool& Handled, FString& Error)
    { return Driver.StartSkillDelivery(Body, Terms, Action, Hit, Now, Handled, Error); }
    static bool Watch(ALDCombatDirector& Driver, ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs,
        FString& Error)
    { return Driver.WatchKnockbackImpact(Target, Body, Hit, FVector::ForwardVector, NowMs, Error); }
    // The three-noun world rules: a knocked body's flight, own hits on own creations.
    static bool FlightCrash(ALDCombatDirector& Driver, const FLDCombatKnockbackImpact& Impact, const FLDCombatBodyRef& Target,
        double FlownCm, FString& Error)
    { return Driver.QueueFlightCrash(Impact, Target, FlownCm, Error); }
    static bool FlightTouchesOwnBags(ALDCombatDirector& Driver, FLDCombatProjectile& Flight, const FVector& From, const FVector& To,
        int64 NowMs)
    {
        FString Error;
        return Driver.TouchOwnBagsOnSegment(Flight, From, To, NowMs, Error);
    }
    static void BindMotion(ALDGameMode& Mode, const FLDCombatBodyRef& Body, ALDCharacter& Actor)
    {
        auto& Life = Mode.Lives.FindOrAdd(Body.Victim.EntityId);
        Life.Kind = Body.Victim.Kind;
        Life.Phase = ELDLifePhase::Alive;
        Life.Life = Body.Victim.Life;
        Life.Body = Body;
        Life.Actor = &Actor;
        Life.MotionBody = Body;
        Life.MotionStreamId = FGuid::NewGuid();
    }
    static void BindMotionWorld(ULDMapRegistry& Registry)
    { Registry.WorldRevision = {TEXT("motion_fixture"), 1, 1}; }
    // Mechanics phase 2: fixture bodies moved by the real authority steps (as RunNativeMotion's arena moves its body): the match
    // context and clock start at 0 and each body's life motion stream begins where it stands.
    static bool BeginAuthorityMotion(UWorld& World, ALDGameMode& Mode, const TArray<TPair<FLDCombatBodyRef, ALDCharacter*>>& Moving,
        FString& Error)
    {
        auto* Public = World.SpawnActor<ALDGameState>();
        if (!Public) { Error = TEXT("GameState failed to spawn"); return false; }
        Mode.GameState = Public;
        World.CopyGameState(&Mode, Public);
        Mode.bDemoWorld = Mode.bEntryAccepted = Mode.bAuthorityInitialized = true;
        Mode.MatchPhase = ELDMatchPhase::Development;
        Mode.MatchContext = {1, FGuid::NewGuid()};
        for (const TPair<FLDCombatBodyRef, ALDCharacter*>& Each : Moving)
        {
            auto* Move = CastChecked<ULDCharacterMovementComponent>(Each.Value->GetCharacterMovement());
            Move->bRunPhysicsWithNoController = true;
            Move->SetComponentTickEnabled(false);
            Move->SetMovementMode(MOVE_Walking);
            Move->FindFloor(Each.Value->GetActorLocation(), Move->CurrentFloor, false);
            Move->SetBaseFromFloor(Move->CurrentFloor);
            if (!Move->CurrentFloor.IsWalkableFloor()) { Error = TEXT("A moving body starts off walkable ground."); return false; }
            BindMotion(Mode, Each.Key, *Each.Value);
            Mode.BeginLifeMotion(Mode.Lives.FindChecked(Each.Key.Victim.EntityId), Each.Key, *Each.Value);
        }
        Mode.AuthorityNowMs = 0;
        Mode.AuthorityNowSeconds = 0.;
        Mode.LastWorldClockSample = World.GetTimeSeconds();
        Mode.AuthorityStep = {Mode.MatchContext, 1, 0., 0.};
        return true;
    }
    // One authority step to EndMs: every moving body's native motion (no input), then the Effects boundary's bags, mechanics,
    // projectiles, cards and hits in the server's order (ALDCombatDirector::RunEffects).
    static bool StepAuthorityMotion(UWorld& World, ALDGameMode& Mode, ALDCombatDirector& Driver,
        const TArray<TPair<FLDCombatBodyRef, ALDCharacter*>>& Moving, int64 EndMs, FString& Error)
    {
        World.Tick(LEVELTICK_TimeOnly, .035f);
        const ELDCommitReject Begun = Mode.BeginAuthorityStep(Driver, Mode.MatchContext, EndMs);
        if (Begun != ELDCommitReject::None) { Error = FString::Printf(TEXT("BeginAuthorityStep reject=%d"), int32(Begun)); return false; }
        return Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit& Permit)
            {
                for (const TPair<FLDCombatBodyRef, ALDCharacter*>& Each : Moving)
                {
                    Mode.Lives[Each.Key.Victim.EntityId].NativeMotion.Reset();
                    auto* Move = CastChecked<ULDCharacterMovementComponent>(Each.Value->GetCharacterMovement());
                    if (!Move->AdvanceAuthorityMovement(Mode.AuthorityStep, Each.Key, FVector::ZeroVector, Permit, Error)) { return false; }
                }
                return true;
            }, Error)
            && Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Actions, [](const FLDGameplayWritePermit&) { return true; }, Error)
            && Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Effects, [&](const FLDGameplayWritePermit&)
            {
                return Driver.AdvanceSkillContent(EndMs, Error) && Driver.AdvanceMechanics(EndMs, Error) && Driver.AdvanceProjectiles(Error)
                    && Driver.AdvanceCards(EndMs, Error) && Driver.ApplyPendingHits(EndMs, Error);
            }, Error)
            && Mode.FinishAuthorityStep(Driver, Error);
    }
    static bool BagRiders(ALDCombatDirector& Driver, FLDCombatBag& Bag, const FLDCombatHit& Hit, int64 NowMs, FString& Error)
    { return Driver.OwnBagRiders(Bag, Hit, NowMs, Error); }
    static bool StartChain(ALDCombatDirector& Driver, const FLDCombatHit& Payload, const FLDCombatBodyRef& First, const FVector& FirstFoot,
        const FLDDemoEffectDefinition& Bounce, int64 NowMs, FString& Error)
    { return Driver.StartChain(Payload, First, FirstFoot, Bounce, NowMs, Error); }
    // Phase 2C: a wall stopping a watched push with RemainingCm left (the movement's block, without geometry).
    static bool PinOnWall(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const ALDCharacter& Actor,
        const FLDCombatKnockbackImpact& Impact, double RemainingCm, ELDWallSurface Surface, int64 NowMs, FString& Error)
    { return Driver.PinOnWall(Body, Actor, Impact, RemainingCm, Surface, NowMs, Error); }
    // #198 H combat event correctness: the real release, delivery and Effects entries.
    static bool BuildPayload(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDCombatActiveTerms& Terms, const FVector& Foot, FLDCombatHit& Out, FString& Error)
    { return Driver.BuildReleasePayload(Body, Source, Terms, Foot, FGuid::NewGuid(), 1, MakeShared<FLDCombatCastLedger>(), Out, Error); }
    static bool DeliverPayload(ALDCombatDirector& Driver, const ALDCharacter& Actor, const FLDBodyCombatState& Body,
        const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action, const FLDCombatHit& Template, const FLDCombatBodyRef& Unit,
        const FVector& UnitFoot, const FVector& Foot, int64 NowMs, FString& Error)
    { return Driver.DeliverReleasePayload(Actor, Body, Terms, Action, Template, Unit, UnitFoot, Foot, {}, NowMs, Error); }
    static bool ApplyPendingHits(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.ApplyPendingHits(NowMs, Error); }
    static bool AdvanceMechanics(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceMechanics(NowMs, Error); }
    static bool MakeEmpower(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDDemoEffectDefinition& Effect, int64 NowMs, FLDCombatEmpower& Out, FString& Error)
    { return Driver.MakeEmpower(Body, Source, Effect, FGuid::NewGuid(), NowMs, Out, Error); }
    static bool AdvanceSkillContent(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceSkillContent(NowMs, Error); }
    static bool AdvanceProjectiles(ALDCombatDirector& Driver, FString& Error) { return Driver.AdvanceProjectiles(Error); }
    static TArray<FLDCombatProjectile>& Projectiles(ALDCombatDirector& Driver) { return Driver.Projectiles; }
    static bool ReleaseAbility(ALDCombatDirector& Driver, ALDCharacter& Actor, FLDBodyCombatState& Body,
        const FLDCombatAction& Action, ELDCombatReject& Reject, FString& Error)
    { return Driver.ReleaseAbility(Actor, Body, Action, Reject, Error); }
    static void CaptureSkillMotion(ALDCombatDirector& Driver, TSharedPtr<const FLDNativeMotionBatch> Batch)
    { Driver.CaptureSkillMotion(MoveTemp(Batch)); }
    static bool ResolveDashContacts(ALDCombatDirector& Driver, int64 NowMs, FString& Error)
    { return Driver.ResolveDashContacts(NowMs, Error); }
    static FLDCombatEntryView EntryView(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record,
        const FLDBodyCombatState* Body, ELDCombatEntry Entry, int64 NowMs)
    { return Driver.EntryView(Record, Body, Entry, NowMs); }
    // P1-C 单一权威几何: the public cast look every observer reads, and a self release delivered onto its area's targets.
    static bool PublicCastLook(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record,
        const FLDCombatSourceRef& Source, int64 NowMs, FLDObservedCastView& Out)
    { return Driver.PublicCastLook(Body, Record, Source, NowMs, Out); }
    static FLDReleaseGeometry ReleaseGeometry(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms)
    { return Driver.ReleaseGeometryOf(Body, Terms); }
    static bool DeliverArea(ALDCombatDirector& Driver, const ALDCharacter& Actor, const FLDBodyCombatState& Body,
        const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action, const FLDCombatHit& Template, const FVector& Foot,
        const TArray<FLDCombatBodyRef>& AreaTargets, int64 NowMs, FString& Error)
    { return Driver.DeliverReleasePayload(Actor, Body, Terms, Action, Template, FLDCombatBodyRef(), Foot, Foot, AreaTargets, NowMs, Error); }
    // The registered sight of the approved geometry for an isolated world: the registry revision and the observation
    // owner's sight, as a match's world binding would give them.
    static bool GiveSight(ALDGameMode& Mode, UWorld& World, const FLDDemoWorldGeometry& Geometry, const FLDWorldRevision& Revision,
        const FLDDemoRational& Radius, FString& Error)
    {
        ULDMapRegistry* Registry = World.GetSubsystem<ULDMapRegistry>();
        ALDVisionDirector* Vision = World.SpawnActor<ALDVisionDirector>();
        if (!Registry || !Vision) { Error = TEXT("The sight world needs its map registry and observation owner."); return false; }
        Registry->WorldRevision = Revision;
        if (!Vision->Sight.Build(Geometry, Revision, Radius, LDVisionTestRange(), Error)) { return false; }
        Mode.Vision = Vision;
        return true;
    }
    static const FLDSightGeometry& Sight(const ALDVisionDirector& Vision) { return Vision.Sight; }
    static bool BindReactionObserver(ALDGameMode& Mode, ALDPlayerController& Controller,
        const TArray<TPair<FLDCombatBodyRef, ALDCharacter*>>& Bodies, FString& Error, TArray<FLDObservedUnitView>* OutUnits = nullptr)
    {
        Mode.MatchContext.Generation = 1;
        Mode.MatchContext.LedgerMatch = FGuid::NewGuid();
        Mode.Contenders.Add(&Controller).Session = Bodies[0].Key.Victim.EntityId;
        for (const auto& Entry : Bodies)
        {
            auto& Life = Mode.Lives.Add(Entry.Key.Victim.EntityId);
            Life.Kind = Entry.Key.Victim.Kind;
            Life.Phase = ELDLifePhase::Alive;
            Life.Life = Entry.Key.Victim.Life;
            Life.Body = Entry.Key;
            Life.Actor = Entry.Value;
            Life.MotionBody = Entry.Key;
            Life.MotionStreamId = FGuid::NewGuid();
        }
        ALDVisionDirector& Vision = *Mode.Vision;
        Vision.ActiveMatch = Mode.MatchContext;
        Vision.bActive = true;
        auto& Observer = Vision.Observers.AddDefaulted_GetRef();
        Observer.ContenderId = Bodies[0].Key.Victim.EntityId;
        Observer.Controller = &Controller;
        bool Reset = false;
        if (!Observer.Ledger.Begin(1, Error) || !Observer.Ledger.Bind(ELDLifePhase::Alive, 1, Reset, Error)) { return false; }
        TArray<FLDObservedTarget> Targets;
        for (int32 Index = 1; Index < Bodies.Num(); ++Index)
        {
            FLDObservedTarget& Target = Targets.AddDefaulted_GetRef();
            Target.Body = Bodies[Index].Key;
            Target.Presented.AuthorizedFieldMask = LDObservation::ContenderFields;
            Target.Presented.Kind = ELDObservedUnitKind::Contender;
            Target.Presented.Presentation = 2;
            Target.Presented.ContenderId = Target.Body.Victim.EntityId;
            Target.Presented.Level = 1;
            Target.Presented.Health.CurrentP2 = Target.Presented.Health.MaxP2 = 100000;
        }
        TArray<const FLDObservedTarget*> Visible;
        for (const FLDObservedTarget& Target : Targets) { Visible.Add(&Target); }
        TArray<FGuid> Removed;
        TArray<FLDObservedUnitView> Units;
        const bool bSampled = Observer.Ledger.Sample(Visible, Removed, Units, Error);
        if (OutUnits) { *OutUnits = Units; }
        return bSampled;
    }
    // Drops every contender, life and observer a previous BindReactionObserver registered.
    static void ResetObservation(ALDGameMode& Mode)
    {
        Mode.Contenders.Reset();
        Mode.Lives.Reset();
        if (Mode.Vision) { Mode.Vision->Observers.Reset(); }
    }
    // Retires a registered body and everything the world still holds from earlier releases (one world, many casts).
    static void ClearWorld(ALDCombatDirector& Driver)
    {
        // A bag stands as a native blocker until it is removed.
        for (const FLDCombatBag& Bag : Driver.Bags)
        {
            if (AActor* Blocker = Bag.Blocker.Get()) { Blocker->Destroy(); }
        }
        Driver.PendingHits.Reset(); Driver.Projectiles.Reset(); Driver.Zones.Reset(); Driver.ContactMotion.Reset();
        Driver.Bags.Reset(); Driver.Tapes.Reset(); Driver.Tethers.Reset(); Driver.Leaps.Reset(); Driver.GroundEffects.Reset();
        Driver.ShardBursts.Reset(); Driver.CreationCues.Reset(); Driver.AutoRecasts.Reset(); Driver.Fogs.Reset(); Driver.Chains.Reset();
        Driver.GroundStates.Reset(); Driver.ReactionFacts.Reset(); Driver.PendingDeaths.Reset(); Driver.PendingContacts.Reset();
        Driver.MonsterStrikes.Reset();
    }
    // What a release left in the world: flights, zones and traps, bags, tapes, ties, leaps, ground effects and states.
    static int32 Placed(const ALDCombatDirector& Driver)
    {
        return Driver.Projectiles.Num() + Driver.Zones.Num() + Driver.Bags.Num() + Driver.Tapes.Num() + Driver.Tethers.Num()
            + Driver.Leaps.Num() + Driver.GroundEffects.Num() + Driver.GroundStates.Num() + Driver.Fogs.Num()
            + Driver.ShardBursts.FilterByPredicate([](const ALDCombatDirector::FLDCombatShardBurst& Burst) { return !Burst.bCreation; }).Num();
    }
    // The public cues of creations (LDObservation::ECreationCue) and the blasts shown for bags and traps.
    static auto& CreationCues(ALDCombatDirector& Driver) { return Driver.CreationCues; }
    static int32 CreationBursts(const ALDCombatDirector& Driver)
    { return Driver.ShardBursts.FilterByPredicate([](const ALDCombatDirector::FLDCombatShardBurst& Burst) { return Burst.bCreation; }).Num(); }
    static bool ObservedProjectiles(const ALDCombatDirector& Driver, TArray<FLDObservedProjectileFact>& Out, FString& Error)
    { return Driver.ReadObservedProjectiles(Out, Error); }
    static void ObservedStatuses(const ALDCombatDirector& Driver, const ALDCharacter& Actor, const FLDBodyCombatState& Body, int64 NowMs,
        TArray<FLDObservedStatus>& Out)
    {
        Driver.AppendObservedStatuses(Actor, NowMs, Out);
        Driver.AppendKeywordStatuses(Body, NowMs, Out);
        Driver.AppendMechanicsStatuses(Body, NowMs, Out);
        Driver.AppendElementStatuses(Body, NowMs, Out);
    }
    static ELDReactionAssistDelivery SendReaction(ALDGameMode& Mode, const FLDCombatBodyRef& Setter, const FLDCombatBodyRef& Target,
        const FLDCombatBodyRef& Trigger, FLDReactionAssistView& Sent, FString& Error, FGuid Credit = FGuid())
    {
        FLDReactionAssistView View;
        View.Match = Mode.MatchContext.Generation;
        View.Trigger = Credit.IsValid() ? Credit : Trigger.Victim.EntityId;
        View.Consumed = 2;
        View.Reaction = 2;
        View.AtMs = 1000;
        return Mode.SendReactionAssist(Setter.Victim.EntityId, Target, Trigger, View, Sent, Error);
    }
    // The auto-empower experiment.
    static ELDCombatEntry AutoHostOf(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record) { return Driver.AutoHostOf(Record); }
    static ELDEmpowerProcessor EmpowerProcessorOf(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record, ELDCombatEntry Entry)
    { return Driver.EmpowerProcessorOf(Record, Entry); }
    static ELDEmpowerProcessor AdmitEmpower(ALDCombatDirector& Driver, const FLDBodyCombatState& Body, ELDCombatEntry Entry,
        const FLDCombatBodyRef* Target, int64 NowMs)
    { return Driver.AdmitEmpower(Body, Driver.Records.FindChecked(Body.Victim.EntityId), Entry, Target, NowMs); }
    static int64 GrantMomentum(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2)
    { return Driver.GrantMomentum(Body, AmountP2, ELDMomentumBook::Skill); }
    // Opens a chain of Body's own action and marks it empowered; it stays current until the next SetChain.
    static void OpenEmpoweredChain(ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64 NowMs)
    {
        Driver.CurrentChain = Driver.OpenChain(Body, FGuid::NewGuid(), FGuid(), NowMs);
        Driver.MarkEmpoweredChain();
    }
    static void SetChain(ALDCombatDirector& Driver, const FGuid& Chain) { Driver.CurrentChain = Chain; }
    static TArray<FGuid>& Roster(ALDGameMode& Mode) { return Mode.RosterOrder; }
    static void SetMatch(ALDGameMode& Mode)
    {
        Mode.MatchContext.Generation = 1;
        Mode.MatchContext.LedgerMatch = FGuid::NewGuid();
    }
    static bool CampReset(UWorld& World, ALDGameMode& Mode, ALDCombatDirector& Driver, const FLDCampResetInput& Input, int64 EndAtMs, FString& Error)
    {
        auto* Public = World.SpawnActor<ALDGameState>();
        if (!Public) { Error = TEXT("GameState failed to spawn"); return false; }
        Mode.bDemoWorld = Mode.bEntryAccepted = Mode.bAuthorityInitialized = true;
        Mode.GameState = Public;
        World.CopyGameState(&Mode, Public);
        Mode.MatchContext = {1, FGuid::NewGuid()};
        Mode.MatchPhase = ELDMatchPhase::Development;
        Mode.AuthorityStep = {Mode.MatchContext, 1, 0, 0};
        for (int32 Tick = 0; Tick < 30; ++Tick) { World.Tick(LEVELTICK_TimeOnly, .1f); }
        return Mode.BeginAuthorityStep(Driver, Mode.MatchContext, EndAtMs) == ELDCommitReject::None
            && Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
            && Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::RespawnsAndWorld, [&](const FLDGameplayWritePermit& Permit)
            {
                FLDCampResetPrepareResult Prepared = Driver.PrepareCampReset(Input, Permit);
                if (!Prepared.Value.IsSet()) { Error = Prepared.Message; return false; }
                Driver.ApplyCampReset(MoveTemp(Prepared.Value.GetValue()), Permit);
                return true;
            }, Error)
            && Mode.FinishAuthorityStep(Driver, Error);
    }
};

namespace LDBuildPrimitivesTests
{
using FAccess = FLDBuildPrimitivesAccess;
// A PIE-prefixed package of the Demo world (its name selects the map registry without touching the saved map), numbered from
// Instance past any package a destroyed world still retains until GC.
UPackage* DemoWorldPackage(uint32 Instance, FName& WorldName)
{
    FString Short, PackageName;
    do
    {
        Short = FString::Printf(TEXT("UEDPIE_%u_%s"), Instance++, *FPackageName::GetShortName(LDDemoEntry::WorldMap));
        PackageName = FPackageName::GetLongPackagePath(LDDemoEntry::WorldMap) / Short;
    }
    while (FindPackage(nullptr, *PackageName));
    WorldName = FName(*Short);
    return CreatePackage(*PackageName);
}

// One isolated world with a real Combat director over the approved fixture.
struct FFixture
{
    UWorld* World = nullptr;
    ALDGameMode* Mode = nullptr;
    ALDCombatDirector* Driver = nullptr;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    TMap<FGuid, ALDCharacter*> Actors;
    // Sight worlds (Init with bSight): a flat open foot point of the approved geometry that Place offsets from (up to 6.75 m).
    FVector Origin = FVector::ZeroVector;
    LDDemoWorld::FTerrain Terrain;
    // The saved Demo world PlayDemoWorld loaded; the editor initialises it as an inactive world on load.
    TWeakObjectPtr<UWorld> DemoSource;

    ~FFixture()
    {
        if (World)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
        // Clean the inactive Demo world up as editor exit does and let it unload: otherwise a later garbage collection
        // destroys its tickable world subsystems while they are still initialised, and the next test copies a used world.
        UWorld* Source = DemoSource.Get();
        if (Source && Source->WorldType == EWorldType::Inactive && Source->bIsWorldInitialized && Source != GWorld)
        {
            Source->ClearWorldComponents();
            Source->CleanupWorld();
            Source->ClearFlags(RF_Standalone);
            CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
        }
    }

    // The saved Demo world copied for play as Play in Editor copies it: its native collision, navigation and the map registry
    // bound to them, so ground landings, dash probes and sweeps run as in a match.
    UWorld* PlayDemoWorld(FAutomationTestBase& Test)
    {
        UPackage* Saved = LoadPackage(nullptr, LDDemoEntry::WorldMap, LOAD_None);
        UWorld* Source = Saved ? UWorld::FindWorldInPackage(Saved) : nullptr;
        if (!Source) { Test.AddError(TEXT("The saved Demo world does not load")); return nullptr; }
        DemoSource = Source;
        FlushAsyncLoading();
        FAssetCompilingManager::Get().FinishAllCompilation();
        int32 Instance = 100;
        FString Name;
        do { Name = UWorld::ConvertToPIEPackageName(LDDemoEntry::WorldMap, Instance++); } while (FindPackage(nullptr, *Name));
        --Instance;
        UWorld* Play = nullptr;
        {
            TGuardValue<bool> PlayWorld(GIsPlayInEditorWorld, true);
            const FName PlayName(*Name);
            UWorld::WorldTypePreLoadMap.FindOrAdd(PlayName) = EWorldType::Game;
            UPackage* Package = CreatePackage(*Name);
            Package->SetPackageFlags(PKG_PlayInEditor | PKG_NewlyCreated);
            Package->SetPIEInstanceID(Instance);
            Package->SetLoadedPath(Saved->GetLoadedPath());
            Package->MarkAsFullyLoaded();
            FSoftObjectPath::AddPIEPackageName(PlayName);
            Play = UWorld::GetDuplicatedWorldForPIE(Source, Package, Instance);
            UWorld::WorldTypePreLoadMap.Remove(PlayName);
        }
        if (!Play) { Test.AddError(TEXT("The Demo world does not copy for play")); return nullptr; }
        Play->WorldType = EWorldType::Game;
        Play->ClearFlags(RF_Standalone);
        FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
        Context.PIEInstance = Instance;
        Context.SetCurrentWorld(Play);
        Play->InitWorld(UWorld::InitializationValues().AllowAudioPlayback(false).CreateAISystem(false).CreateFXSystem(false));
        Play->InitializeActorsForPlay(FURL());
        // One physics step builds the scene's query structure, as the first frame of play does.
        Play->Tick(LEVELTICK_All, 1.f / 60.f);
        return Play;
    }

    // bSight: the world is bound as the Demo world (its map registry exists) with the registered sight of the approved
    // geometry, so area, line, fog and projectile queries run as in a match; bodies are placed with Place. bDemoMap: the
    // world is the saved Demo world itself (PlayDemoWorld) with its registered ground.
    bool Init(FAutomationTestBase& Test, bool bSight = false, bool bDemoMap = false)
    {
        if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
        if (bDemoMap)
        {
            World = PlayDemoWorld(Test);
            FString Error;
            ULDMapRegistry* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
            if (!Registry || !Registry->Rebuild(Error)) { Test.AddError(TEXT("The Demo world's registry: ") + Error); return false; }
            Mode = World->SpawnActor<ALDGameMode>();
            Driver = World->SpawnActor<ALDCombatDirector>();
            if (!Mode || !Driver) { Test.AddError(TEXT("Fixture actors")); return false; }
            FAccess::Bind(*Mode, *Driver, Catalog);
            World->CopyGameState(Mode, nullptr);
            Now(1000);
            return InitSight(Test);
        }
        const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
            .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
        FName WorldName = NAME_None;
        UPackage* Package = bSight ? DemoWorldPackage(100, WorldName) : nullptr;
        World = UWorld::CreateWorld(EWorldType::Game, false, WorldName, Package, true, ERHIFeatureLevel::Num, &Values);
        if (!World) { Test.AddError(TEXT("Fixture world")); return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        Mode = World->SpawnActor<ALDGameMode>();
        Driver = World->SpawnActor<ALDCombatDirector>();
        if (!Mode || !Driver) { Test.AddError(TEXT("Fixture actors")); return false; }
        FAccess::Bind(*Mode, *Driver, Catalog);
        World->CopyGameState(Mode, nullptr);
        Now(1000);
        return !bSight || InitSight(Test);
    }

    bool InitSight(FAutomationTestBase& Test)
    {
        TSharedPtr<const FLDDemoContentSnapshot> Runtime;
        TSharedPtr<const FLDDemoWorldGeometry> Geometry;
        FString Error;
        const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
        if (!Definition || !LDDemoEntry::LoadRuntimeContent(Runtime, Error) || !Definition->Read(*Runtime, Geometry, Error))
        {
            Test.AddError(TEXT("Sight fixture geometry: ") + Error);
            return false;
        }
        FLDWorldRevision Revision;
        Revision.MapId = FName(*Geometry->MapId);
        Revision.LayoutRevision = Geometry->LayoutRevision;
        Revision.GeometryRevision = Geometry->GeometryRevision;
        if (!Terrain.Build(*Geometry, Error)
            || !FAccess::GiveSight(*Mode, *World, *Geometry, Revision, Runtime->Get().Parameters.VisionRadiusCm, Error))
        {
            Test.AddError(TEXT("Sight fixture binding: ") + Error);
            return false;
        }
        const ALDVisionDirector& Vision = *Mode->Vision;
        // The first 13.5 x 13.5 m patch of one tier in the approved world, every sampled pair within 7 m in clear sight.
        int32 MixedTiers = 0, Blocked = 0, Other = 0;
        const ULDMapRegistry* Native = World->GetSubsystem<ULDMapRegistry>();
        FCollisionShape Capsule;
        FName Surface;
        if (Native && Native->Enabled())
        {
            if (!ULDMapRegistry::ContentCapsule(*Catalog, Capsule, Error)) { Test.AddError(TEXT("Approved capsule: ") + Error); return false; }
            Surface = FName(*Native->GetGeometry()->Surfaces[0].Id);
        }
        const auto Open = [&](const FVector2D& At, double& OutZ)
        {
            TArray<FVector> Feet;
            FVector Normal;
            Terrain.Ground(At, OutZ, Normal);
            for (int32 X = -3; X <= 3; ++X)
            {
                for (int32 Y = -3; Y <= 3; ++Y)
                {
                    const FVector2D Point = At + FVector2D(X * 225., Y * 225.);
                    double Z = 0;
                    Terrain.Ground(Point, Z, Normal);
                    if (Terrain.Tier(Point) != Terrain.Tier(At)) { ++MixedTiers; return false; }
                    // The saved Demo world (bDemoMap): every sample stands on legal native ground, clear of props.
                    if (Native && Native->Enabled())
                    {
                        FLDLegalGround Legal;
                        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
                        FString QueryError;
                        FVector Floor;
                        if (!Native->ResolveWalkableGround(Point, Floor)) { ++Other; return false; }
                        Z = Floor.Z;
                        if (!Native->QueryGround(Native->Revision(), FVector(Point.X, Point.Y, Z), Capsule, Surface, Legal, Failure, QueryError))
                        { ++Other; return false; }
                        Z = Legal.FootCm.Z;
                    }
                    Feet.Emplace(Point.X, Point.Y, Z);
                }
            }
            // Every pair within the sight radius sees each other (no body interaction of these tests reaches farther).
            for (const FVector& From : Feet)
            {
                for (const FVector& To : Feet)
                {
                    const ELDSightResult Seen = FVector::Dist2D(From, To) <= 700. ? Vision.TraceSight(From, To, Revision) : ELDSightResult::Visible;
                    if (Seen != ELDSightResult::Visible) { ++(Seen == ELDSightResult::Blocked ? Blocked : Other); return false; }
                }
            }
            return true;
        };
        const FVector2D Low = FAccess::Sight(Vision).MinCm() + FVector2D(700.), High = FAccess::Sight(Vision).MaxCm() - FVector2D(700.);
        for (double X = Low.X; X <= High.X; X += 300.)
        {
            for (double Y = Low.Y; Y <= High.Y; Y += 300.)
            {
                double Z = 0;
                if (Open(FVector2D(X, Y), Z)) { Origin = FVector(X, Y, Z); return true; }
            }
        }
        Test.AddError(FString::Printf(TEXT("Sight fixture: the approved world has no open patch (mixed tiers %d, blocked %d, other %d)"),
            MixedTiers, Blocked, Other));
        return false;
    }

    // Puts a registered body's foot on the ground at Origin + (X, Y) of the open patch.
    void Place(const FLDCombatBodyRef& Ref, double X, double Y)
    {
        ALDCharacter& Body = Actor(Ref);
        const FVector2D At(Origin.X + X, Origin.Y + Y);
        double Z = Origin.Z;
        FVector Normal;
        if (Terrain.IsValid()) { Terrain.Ground(At, Z, Normal); }
        // The saved Demo world: the legal standing pose on the native floor under the point, as a spawn places a body.
        FVector Surface;
        const ULDMapRegistry* Native = World->GetSubsystem<ULDMapRegistry>();
        if (Native && Native->Enabled() && Native->ResolveWalkableGround(At, Surface))
        {
            FLDLegalGround Legal;
            ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
            FString Error;
            if (Native->QueryGround(Native->Revision(), Surface, Body.GetCapsuleComponent()->GetCollisionShape(),
                FName(*Native->GetGeometry()->Surfaces[0].Id), Legal, Failure, Error))
            {
                Body.SetActorLocation(LDSpawnPlacement::StandingOrigin(Legal));
                return;
            }
            Z = Surface.Z;
        }
        Body.SetActorLocation(FVector(At.X, At.Y, Z + Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    }

    FVector Foot(const FLDCombatBodyRef& Ref) { return ALDCombatDirector::FootOf(Actor(Ref)); }

    void Now(int64 Ms) { FAccess::SetNow(*Mode, Ms); }

    // A registered body (a contender also gets its Combat record, so assists can credit it).
    FLDCombatBodyRef AddBody(ELDVictimKind Kind = ELDVictimKind::Contender, int64 HPP2 = 100000)
    {
        ALDCharacter* Actor = World->SpawnActor<ALDCharacter>();
        const FLDCombatBodyRef Ref{{Kind, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
        FLDBodyCombatState State;
        State.Identity = Ref.BodyIdentity;
        State.Victim = Ref.Victim;
        State.Resources.MaxHpP2 = State.Resources.HpP2 = HPP2;
        FAccess::Bodies(*Driver).Add(Actor, MoveTemp(State));
        Actors.Add(Ref.Victim.EntityId, Actor);
        if (Kind == ELDVictimKind::Contender)
        {
            FLDCombatEntityRecord& Record = FAccess::Records(*Driver).Add(Ref.Victim.EntityId);
            Record.Kind = Kind;
            Record.Entity = Ref.Victim.EntityId;
            Record.Build.Level = 1;
        }
        return Ref;
    }

    FLDBodyCombatState& Body(const FLDCombatBodyRef& Ref) { return FAccess::Bodies(*Driver).FindChecked(Actors.FindChecked(Ref.Victim.EntityId)); }
    ALDCharacter& Actor(const FLDCombatBodyRef& Ref) { return *Actors.FindChecked(Ref.Victim.EntityId); }
    int64 LastUnsafe(const FLDCombatBodyRef& Ref) { return FAccess::Records(*Driver).FindChecked(Ref.Victim.EntityId).LastBuildUnsafeAtMs; }

    // A magical ability hit of BaseP2 from one body to another.
    static FLDCombatHit Hit(const FLDCombatBodyRef& From, const FLDCombatBodyRef& To, int64 BaseP2)
    {
        FLDCombatHit Out;
        Out.HitId = Out.EffectId = FGuid::NewGuid();
        Out.Target = To;
        Out.SourceBody = From;
        Out.SourceEntity = From.Victim.EntityId;
        Out.CreditOwner = From.Victim.Kind == ELDVictimKind::Contender ? From.Victim.EntityId : FGuid();
        Out.HitClass = ELDCombatHitClass::Ability;
        Out.BaseP2 = BaseP2;
        return Out;
    }

    // A hand-built payload gets the hit identity every release path issues; queued hits keep theirs (Flush).
    bool Apply(const FLDCombatHit& Hit, FString& Error)
    {
        FLDCombatHit Issued = Hit;
        if (!Issued.HitId.IsValid()) { Issued.HitId = FGuid::NewGuid(); }
        return FAccess::ApplyHit(*Driver, Issued, Error);
    }

    // Applies every queued hit (and what those queue) like one Effects phase.
    bool Flush(FString& Error)
    {
        TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*Driver);
        for (int32 Index = 0; Index < Pending.Num(); ++Index)
        {
            const FLDCombatHit Each = Pending[Index];
            if (!FAccess::ApplyHit(*Driver, Each, Error)) { return false; }
        }
        Pending.Reset();
        return true;
    }

    bool HasContribution(const FLDCombatBodyRef& Victim, const FLDCombatBodyRef& From)
    {
        return Body(Victim).AssistContributions.ContainsByPredicate([&From](const FLDAssistContribution& Row)
        { return Row.Contributor == From.Victim.EntityId; });
    }

    static const FLDObservedStatus* FindStatus(const TArray<FLDObservedStatus>& Statuses, ELDDemoStatusId Id)
    {
        return Statuses.FindByPredicate([Id](const FLDObservedStatus& Row) { return Row.StatusId == uint8(Id); });
    }
};

FLDKeywordTerms Terms()
{
    FLDKeywordTerms Out;
    Out.BreachPerStackP2 = 300;
    Out.BreachMaxStacks = 5;
    Out.BreachMs = 4000;
    Out.BurnPerSecP2 = 300;
    Out.BurnAPRatioBp = 300;
    Out.BurnTickMs = 500;
    Out.BurnMs = 3000;
    Out.BurnMaxStacks = 5;
    return Out;
}

// A level-1 layer; its AP sets the per-second damage (3 + 3% AP).
FLDCombatBurnLayer Layer(const FGuid& Source, int64 SourceAPP2)
{
    FLDCombatBurnLayer Out;
    Out.SourceEntity = Out.CreditOwner = Source;
    Out.SourceBody = {{ELDVictimKind::Contender, Source, 1}, FGuid::NewGuid()};
    Out.Level = 1;
    Out.SourceAPP2 = SourceAPP2;
    return Out;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDReactionPromptSightTest, "Lockdown.Rules.DamageRecap.LiveSight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDReactionPromptSightTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Setter = F.AddBody(), Target = F.AddBody(), Trigger = F.AddBody();
    F.Place(Setter, 0, 0); F.Place(Target, 200, 0); F.Place(Trigger, 400, 0);
    ALDPlayerController* Controller = F.World->SpawnActor<ALDPlayerController>();
    FString Error;
    if (!TestNotNull(TEXT("The setter has a controller"), Controller)
        || !TestTrue(TEXT("The setter has a sampled observation"),
            FAccess::BindReactionObserver(*F.Mode, *Controller,
                {{Setter, &F.Actor(Setter)}, {Target, &F.Actor(Target)}, {Trigger, &F.Actor(Trigger)}}, Error)))
    { AddError(Error); return false; }
    FLDReactionAssistView Sent;
    TestTrue(TEXT("Currently visible reaction and trigger are reported"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Sent
        && Sent.Trigger == Trigger.Victim.EntityId);
    const FVector Origin = F.Actor(Target).GetActorLocation();
    const FLDSightGeometry& Sight = FAccess::Sight(*F.Mode->Vision);
    const FVector2D FarXY = Sight.MaxCm() - FVector2D(10, 10);
    const FVector FarFoot(FarXY.X, FarXY.Y, F.Foot(Setter).Z);
    if (!TestTrue(TEXT("The test point is out of sight but inside the registered map"),
        F.Mode->Vision->TraceSight(F.Foot(Setter), FarFoot, Sight.Revision()) == ELDSightResult::OutOfRange)) { return false; }
    const FVector FarActor = FarFoot + FVector(0, 0, F.Actor(Target).GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    F.Actor(Target).SetActorLocation(FarActor);
    TestTrue(TEXT("A stale observation cannot report a target that has moved out of sight"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Unavailable && Error.IsEmpty());
    F.Actor(Target).SetActorLocation(Origin);
    F.Actor(Trigger).SetActorLocation(FarActor);
    TestTrue(TEXT("A stale trigger observation cannot disclose its identity"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Sent && !Sent.Trigger.IsValid());
    F.Place(Trigger, 400, 0);
    TestTrue(TEXT("A visible source body cannot disclose a different credited contender"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error, FGuid::NewGuid()) == ELDReactionAssistDelivery::Sent
        && !Sent.Trigger.IsValid());
    F.Place(Setter, 0, 0);
    F.Body(Target).IsolationGroup = FGuid::NewGuid();
    TestTrue(TEXT("A target newly isolated from the setter cannot disclose its reaction"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Unavailable && Error.IsEmpty());
    F.Body(Target).IsolationGroup.Invalidate();
    F.Body(Target).bPendingDeath = true;
    TestTrue(TEXT("A fatal hit can report before the current target life is retired"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Sent);
    F.Actor(Target).SetActorLocation(F.Actor(Setter).GetActorLocation() + FVector(100000, 0, 0));
    TestTrue(TEXT("Invalid sight is an authority fault rather than a hidden target"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::AuthorityFault && !Error.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildKeywordRulesTest, "Lockdown.Rules.DemoBuildPrimitives.KeywordRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildKeywordRulesTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatKeywords;
    using namespace LDBuildPrimitivesTests;
    const FLDKeywordTerms T = Terms();
    // D12 breach: one shared group, fixed -3 per stack, five stacks, four seconds refreshed whole.
    FLDCombatSharedBreach Breach;
    TestFalse(TEXT("No stacks is no breach"), ApplyBreach(Breach, 0, 1000, T));
    TestTrue(TEXT("Two stacks land"), ApplyBreach(Breach, 2, 1000, T) && Breach.Stacks == 2 && Breach.ExpiresAtMs == 5000);
    TestTrue(TEXT("Any source adds to the same group, capped at five, and restarts it"),
        ApplyBreach(Breach, 4, 2000, T) && Breach.Stacks == 5 && Breach.ExpiresAtMs == 6000);
    TestTrue(TEXT("A full group only restarts"), ApplyBreach(Breach, 1, 3000, T) && Breach.Stacks == 5 && Breach.ExpiresAtMs == 7000);
    TestEqual(TEXT("Each stack takes 3 armor and magic resist"), BreachFlatP2(Breach, 3000, T), int64(1500));
    TestEqual(TEXT("A lapsed group takes nothing (half-open)"), BreachFlatP2(Breach, 7000, T), int64(0));
    TestTrue(TEXT("and ends"), ExpireBreach(Breach, 7000) && Breach.Stacks == 0);
    TestTrue(TEXT("A new stack after a lapse starts over"), ApplyBreach(Breach, 1, 8000, T) && Breach.Stacks == 1);
    TestEqual(TEXT("A stack takes its flat off the resistance"), BreachedResistanceP2(2000, Breach, 8000, T), int64(1700));
    TestEqual(TEXT("and never drives a resistance below zero"), BreachedResistanceP2(200, Breach, 8000, T), int64(0));
    // COMBAT.BreachResistRatio: a stack takes max(flat, 12% of the resistance).
    FLDKeywordTerms Percent = T;
    Percent.BreachResistRatioBp = 1200;
    TestEqual(TEXT("On 200 resistance a stack takes 12% (24), not 3"), BreachedResistanceP2(20000, Breach, 8000, Percent), int64(17600));
    TestEqual(TEXT("On 20 resistance the flat 3 is larger"), BreachedResistanceP2(2000, Breach, 8000, Percent), int64(1700));
    TestTrue(TEXT("Five stacks on 200 resistance take 5 x 24"), ApplyBreach(Breach, 4, 8000, Percent) && Breach.Stacks == 5
        && BreachedResistanceP2(20000, Breach, 8000, Percent) == 8000);

    // #198 fire: every layer keeps its applier, snapshot and own three-second timer; same-instant ticks of one applier merge.
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    TestEqual(TEXT("A level-1 layer burns 3 + 3% AP per second"), BurnLayerPerSecondP2(1, 5000, T), int64(300 + 150));
    FLDCombatBurn Burn;
    TestTrue(TEXT("Two layers of A"), ApplyBurn(Burn, Layer(A, 0), 2, 1000, T) && Burn.Layers.Num() == 2
        && Burn.Layers[0].NextTickAtMs == 1500 && Burn.Layers[0].ExpiresAtMs == 4000);
    TestTrue(TEXT("A layer of B joins on its own timer; A's layers keep theirs"),
        ApplyBurn(Burn, Layer(B, 10000), 1, 1200, T) && Burn.Layers.Num() == 3 && Burn.Layers[2].NextTickAtMs == 1700
        && Burn.Layers[2].ExpiresAtMs == 4200 && Burn.Layers[0].ExpiresAtMs == 4000 && BurnExpiresAtMs(Burn) == 4200);
    TArray<FLDBurnTickShare> Shares;
    int64 TickAt = 0;
    TestTrue(TEXT("The earliest tick merges A's two layers into one share"), PopBurnTick(Burn, 1500, T, TickAt, Shares)
        && TickAt == 1500 && Shares.Num() == 1 && Shares[0].SourceEntity == A && Shares[0].DamageP2 == 300);
    TestTrue(TEXT("B ticks on its own instant"), !PopBurnTick(Burn, 1600, T, TickAt, Shares)
        && PopBurnTick(Burn, 1700, T, TickAt, Shares) && Shares.Num() == 1 && Shares[0].SourceEntity == B && Shares[0].DamageP2 == 300);
    BurnRemainingShares(Burn, T, Shares);
    TestTrue(TEXT("An early settle pays every tick still owed, per applier"), Shares.Num() == 2 && Shares[0].SourceEntity == A
        && Shares[0].DamageP2 == 1500 && Shares[1].SourceEntity == B && Shares[1].DamageP2 == 1500);
    TestTrue(TEXT("At the cap each new layer replaces the one that ends first"), ApplyBurn(Burn, Layer(B, 10000), 3, 1300, T)
        && Burn.Layers.Num() == 5
        && Burn.Layers.FilterByPredicate([&A](const FLDCombatBurnLayer& Row) { return Row.SourceEntity == A; }).Num() == 1);
    TestEqual(TEXT("A leaving applier takes its layers"), RemoveBurnSource(Burn, B), 4);
    FLDCombatBurn Fresh;
    TestTrue(TEXT("A new burn"), ApplyBurn(Fresh, Layer(A, 0), 1, 0, T));
    int32 Ticks = 0;
    int64 LastTick = 0;
    while (PopBurnTick(Fresh, 3000, T, TickAt, Shares)) { ++Ticks; LastTick = TickAt; }
    TestTrue(TEXT("ticks six times, the last on its deadline, and then ends"), Ticks == 6 && LastTick == 3000 && Fresh.Layers.IsEmpty());
    TestTrue(TEXT("A layer lasts through its deadline"), ApplyBurn(Fresh, Layer(A, 0), 1, 0, T) && BurnActive(Fresh, 3000)
        && !ExpireBurn(Fresh, 3000));
    TestTrue(TEXT("and ends after it"), !BurnActive(Fresh, 3001) && ExpireBurn(Fresh, 3001) && Fresh.Layers.IsEmpty());
    // A learned skill's fire: the first BurnSkillStacks layers burn at max(flat, 4% of the skill's row) a second; layers a card
    // let past the approved cap tick at the flat rate.
    FLDKeywordTerms Skill = T;
    Skill.BurnSkillRatioPerSecBp = 400;
    Skill.BurnSkillStacks = Skill.BurnMaxStacks;
    Skill.BurnMaxStacks += 2;
    FLDCombatBurnLayer Strong = Layer(A, 0);
    Strong.SkillRowP2 = 82200;
    const int64 Flat = BurnLayerPerSecondP2(1, 0, Skill);
    TestEqual(TEXT("A skill layer burns 4% of an 822 row a second"), BurnLayerRateP2(Strong, 0, Skill), int64(3288));
    TestEqual(TEXT("past the approved stacks it burns flat"), BurnLayerRateP2(Strong, Skill.BurnSkillStacks, Skill), Flat);
    FLDCombatBurnLayer Weak = Strong;
    Weak.SkillRowP2 = 1000;
    TestEqual(TEXT("A weak row keeps the flat rate"), BurnLayerRateP2(Weak, 0, Skill), Flat);
    FLDCombatBurn Seven;
    TestTrue(TEXT("Seven skill layers land under a raised cap"), ApplyBurn(Seven, Strong, 7, 0, Skill) && Seven.Layers.Num() == 7);
    TestTrue(TEXT("One tick pays five layers at the row rate and two flat"), PopBurnTick(Seven, Skill.BurnTickMs, Skill, TickAt, Shares)
        && Shares.Num() == 1 && Shares[0].DamageP2 == 5 * (3288 * Skill.BurnTickMs / 1000) + 2 * (Flat * Skill.BurnTickMs / 1000));

    // Charged empowerment.
    TArray<FLDCombatEmpower> Armed;
    FLDCombatEmpower Charged;
    Charged.Source.Kind = ELDCombatSourceKind::Learned;
    Charged.Source.DefinitionId = TEXT("craft_q_self");
    Charged.Charges = 3;
    Charged.AmountP2 = 2000;
    Charged.ExpiresAtMs = 5000;
    LDCombatControl::ArmEmpower(Armed, Charged);
    TArray<FLDCombatEmpower> Taken;
    int64 SumP2 = 0;
    TestTrue(TEXT("The first charge"), LDCombatControl::ConsumeEmpowers(Armed, 1000, Taken, SumP2) && SumP2 == 2000
        && Armed.Num() == 1 && Armed[0].Charges == 2);
    TestTrue(TEXT("the second"), LDCombatControl::ConsumeEmpowers(Armed, 1100, Taken, SumP2) && SumP2 == 2000
        && Armed.Num() == 1 && Armed[0].Charges == 1);
    TestTrue(TEXT("and the last end the record"), LDCombatControl::ConsumeEmpowers(Armed, 1200, Taken, SumP2)
        && Taken.Num() == 1 && Taken[0].Charges == 0 && Armed.IsEmpty());
    TestTrue(TEXT("then nothing is left"), LDCombatControl::ConsumeEmpowers(Armed, 1300, Taken, SumP2) && Taken.IsEmpty() && SumP2 == 0);
    Charged.ExpiresAtMs = 1000;
    LDCombatControl::ArmEmpower(Armed, Charged);
    TestTrue(TEXT("An expired empowerment is dropped untaken"), LDCombatControl::ConsumeEmpowers(Armed, 1000, Taken, SumP2)
        && Taken.IsEmpty() && Armed.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildSharedBreachBurnTest, "Lockdown.Rules.DemoBuildPrimitives.SharedBreachAndBurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildSharedBreachBurnTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), Target = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Target);
    Body.AttributeProjection.Final.ResistP2 = 1500;
    FString Error;
    // Breach from two sources lands in one group capped at five stacks of -3.
    FLDCombatHit Hit = FFixture::Hit(A, Target, 0);
    Hit.BreachStacks = 2;
    if (!TestTrue(FString::Printf(TEXT("A breach hit: %s"), *Error), F.Apply(Hit, Error))) { return false; }
    TestTrue(TEXT("Two stacks for four seconds"), Body.SharedBreach.Stacks == 2 && Body.SharedBreach.ExpiresAtMs == 5000);
    TestTrue(TEXT("The breach is its applier's assist contribution"), F.HasContribution(Target, A));
    Hit = FFixture::Hit(B, Target, 0);
    Hit.BreachStacks = 4;
    TestTrue(TEXT("Another source's stacks join the same group up to five"), F.Apply(Hit, Error) && Body.SharedBreach.Stacks == 5);
    FLDCombatHit Strike = FFixture::Hit(A, Target, 10000);
    TestTrue(TEXT("Five stacks take 15 resistance off: the full 100 lands"), F.Apply(Strike, Error) && Body.Resources.HpP2 == 90000);
    // Burn: layers keep their applier; one tick credits each applier its own damage.
    Hit = FFixture::Hit(A, Target, 0);
    Hit.BurnStacks = 2;
    Hit.ElementAPP2 = 0;
    TestTrue(TEXT("Two burn layers of A"), F.Apply(Hit, Error) && Body.Burn.Layers.Num() == 2
        && LDCombatKeywords::NextBurnTickAtMs(Body.Burn) == 1500);
    Hit = FFixture::Hit(B, Target, 0);
    Hit.BurnStacks = 1;
    Hit.ElementAPP2 = 10000;
    TestTrue(TEXT("One of B"), F.Apply(Hit, Error) && Body.Burn.Layers.Num() == 3 && LDCombatKeywords::BurnExpiresAtMs(Body.Burn) == 4000);
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    const FLDObservedStatus* Exposed = FFixture::FindStatus(Statuses, ELDDemoStatusId::Exposed);
    const FLDObservedStatus* Burning = FFixture::FindStatus(Statuses, ELDDemoStatusId::Burn);
    TestTrue(TEXT("Observers see breach x5 and burn x3"), Exposed && Exposed->Stacks == 5 && Burning && Burning->Stacks == 3
        && Burning->ExpiresAtServerMs == 4000);
    F.Now(1500);
    TestTrue(FString::Printf(TEXT("The first tick: %s"), *Error), FAccess::AdvanceBurns(*F.Driver, 1500, Error));
    const TArray<FLDCombatHit>& Ticks = FAccess::PendingHits(*F.Driver);
    TestTrue(TEXT("One tick per applier, never a crit or on-hit"), Ticks.Num() == 2 && Ticks[0].SourceEntity == A.Victim.EntityId
        && Ticks[0].BaseP2 == 450 && Ticks[1].SourceEntity == B.Victim.EntityId && Ticks[1].BaseP2 == 375 && Ticks[0].bBurnTick
        && Ticks[0].bPeriodic && Ticks[0].OnHitScaleBp == 0);
    TestTrue(TEXT("The ticks land: 4.50 and 3.75"), F.Flush(Error) && Body.Resources.HpP2 == 89175
        && LDCombatKeywords::NextBurnTickAtMs(Body.Burn) == 2000);
    FAccess::CancelEntityEffects(*F.Driver, A.Victim.EntityId);
    TestTrue(TEXT("A leaving applier's layers end; the shared breach stays"), Body.Burn.Layers.Num() == 1 && Body.SharedBreach.Stacks == 5);
    Hit.BurnStacks = 6;
    F.Now(1500);
    TestTrue(TEXT("At five layers each new one replaces the one ending first"), F.Apply(Hit, Error) && Body.Burn.Layers.Num() == 5);
    TestEqual(TEXT("Every new layer runs its own three seconds"), LDCombatKeywords::BurnExpiresAtMs(Body.Burn), int64(4500));
    F.Now(4500);
    FAccess::ExpireStatuses(*F.Driver, 4500);
    TestTrue(TEXT("The burn ticks every half second through its last instant"), FAccess::AdvanceBurns(*F.Driver, 4500, Error)
        && FAccess::PendingHits(*F.Driver).Num() == 6);
    TestTrue(TEXT("and then ends"), F.Flush(Error) && Body.Burn.Layers.IsEmpty());
    F.Now(5000);
    FAccess::ExpireStatuses(*F.Driver, 5000);
    TestFalse(TEXT("The breach ended at its deadline"), Body.SharedBreach.Stacks > 0);
    return true;
}

// A bound self vulnerability multiplies a full-share hit from another body on its own; the delivery share stays within 0..1.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildSelfVulnerabilityFullShareTest, "Lockdown.Rules.DemoBuildPrimitives.SelfVulnerabilityFullShare",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildSelfVulnerabilityFullShareTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), Target = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Target);
    Body.Branch.ExposedBp = 1500;
    Body.Branch.ExposedUntilMs = 3000;
    FString Error;
    FLDCombatHit Strike = FFixture::Hit(A, Target, 10000);
    if (!TestTrue(FString::Printf(TEXT("A full-share hit on an exposed body is accepted: %s"), *Error), F.Apply(Strike, Error))) { return false; }
    TestEqual(TEXT("It deals 1.15 times the damage"), Body.Resources.HpP2, int64(100000 - 11500));
    FLDCombatHit Ring = FFixture::Hit(A, Target, 10000);
    Ring.DeliveryScaleBp = 6000;
    TestTrue(TEXT("An outer-ring share is scaled too"), F.Apply(Ring, Error) && Body.Resources.HpP2 == 100000 - 11500 - 6900);
    F.Now(3000);
    TestTrue(TEXT("Once it ends a hit deals its plain amount"), F.Apply(Strike, Error) && Body.Resources.HpP2 == 100000 - 11500 - 6900 - 10000);
    return true;
}

// #198: S02 roots, it never turns into a stun on a slowed body (the retired slowed-stun).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildRootOnSlowedTest, "Lockdown.Rules.DemoBuildPrimitives.RootOnSlowed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildRootOnSlowedTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Source = F.AddBody(), Slowed = F.AddBody(), Plain = F.AddBody();
    FString Error;
    F.Body(Slowed).Slows.Add({FGuid::NewGuid(), Source.Victim.EntityId, 3000, 5000});
    FLDCombatHit Hit = FFixture::Hit(Source, Slowed, 0);
    Hit.RootDurationMs = 1000;
    TestTrue(TEXT("A root on a slowed body roots it"), F.Apply(Hit, Error) && F.Body(Slowed).Roots.Num() == 1
        && F.Body(Slowed).Roots[0].ExpiresAtMs == 2000 && F.Body(Slowed).Stuns.IsEmpty() && F.Body(Slowed).Slows.Num() == 1);
    Hit.Target = Plain;
    TestTrue(TEXT("exactly as a body that is not slowed"), F.Apply(Hit, Error) && F.Body(Plain).Roots.Num() == 1
        && F.Body(Plain).Stuns.IsEmpty());
    return true;
}

// #198 build safe window: Combat's per-contender timestamp of the last combat action. Hostile positive damage dealt or
// taken (burn ticks included), a hard control or a knockback received mark it; a slow, healing, a self hit, a zero hit and
// reading or expiring statuses do not. The basic windup and offensive release triggers sit in StartNavAttack and
// ReleaseAbility; IsOffensive below is their classification of every approved active.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildSafeWindowTest, "Lockdown.Rules.DemoBuildPrimitives.BuildSafeWindow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildSafeWindowTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const int64 WindowMs = F.Catalog->Get().Parameters.BuildSafeWindowMs;
    TestEqual(TEXT("The approved window is 4 s"), WindowMs, int64(4000));
    TestEqual(TEXT("Never unsafe is safe at once"), LDCombatSourceRules::BuildSafeAtMs(0, WindowMs), int64(0));
    TestEqual(TEXT("The window runs from the last combat action"), LDCombatSourceRules::BuildSafeAtMs(1500, WindowMs), int64(5500));
    TestEqual(TEXT("A window past the clock saturates instead of wrapping"), LDCombatSourceRules::BuildSafeAtMs(MAX_int64 - 10, WindowMs),
        MAX_int64);

    // Offensive releases: every bare delivery carries its own damage; a self buff, a shield or a plain dash is not one.
    for (const FLDDemoAbilityDefinition& Ability : F.Catalog->Get().Abilities)
    {
        TestTrue(FString::Printf(TEXT("%s is offensive"), *Ability.Id), LDCombatSourceRules::IsOffensive(Ability.Values));
    }
    FLDDemoAbilityValues Shield;
    Shield.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Shield);
    TestFalse(TEXT("A shield alone is not offensive"), LDCombatSourceRules::IsOffensive(Shield));
    TestFalse(TEXT("The innate dash is not offensive"), LDCombatSourceRules::IsOffensive(F.Catalog->Get().Character.Dash.Values));

    const FLDCombatBodyRef Attacker = F.AddBody(), Victim = F.AddBody(), Bystander = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    FString Error;
    TestEqual(TEXT("A new contender has no combat action"), F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId), int64(0));
    F.Now(2000);
    TestTrue(TEXT("A zero hit lands"), F.Apply(FFixture::Hit(Attacker, Victim, 0), Error));
    TestTrue(TEXT("A hit without damage marks nobody"), F.LastUnsafe(Attacker) == 0 && F.LastUnsafe(Victim) == 0);
    FLDCombatHit SelfHit = FFixture::Hit(Victim, Victim, 1000);
    TestTrue(TEXT("A self hit lands"), F.Apply(SelfHit, Error));
    TestEqual(TEXT("A self-inflicted hit marks nobody"), F.LastUnsafe(Victim), int64(0));
    F.Now(2500);
    TestTrue(TEXT("A hostile hit lands"), F.Apply(FFixture::Hit(Attacker, Victim, 1000), Error));
    TestTrue(TEXT("Hostile positive damage marks its victim and its credited contender"),
        F.LastUnsafe(Victim) == 2500 && F.LastUnsafe(Attacker) == 2500 && F.LastUnsafe(Bystander) == 0);
    TestEqual(TEXT("Combat reads the window for growth commits"), F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId), int64(2500) + WindowMs);
    F.Now(2600);
    TestTrue(TEXT("A camp member's hit lands"), F.Apply(FFixture::Hit(Camp, Bystander, 1000), Error));
    TestEqual(TEXT("A camp's hostile damage marks the contender it hit"), F.LastUnsafe(Bystander), int64(2600));
    F.Now(2700);
    TestTrue(TEXT("A hit on a camp member lands"), F.Apply(FFixture::Hit(Attacker, Camp, 1000), Error));
    TestEqual(TEXT("Damaging a camp member marks the contender credited with it"), F.LastUnsafe(Attacker), int64(2700));
    FAccess::MarkBuildUnsafe(*F.Driver, Attacker.Victim.EntityId, 2650);
    TestEqual(TEXT("An older combat action never moves the window back"), F.LastUnsafe(Attacker), int64(2700));

    // Burn ticks are hostile damage of their applier.
    FLDCombatHit Burning = FFixture::Hit(Bystander, Victim, 0);
    Burning.BurnStacks = 1;
    Burning.ElementAPP2 = 0;
    TestTrue(TEXT("A burn layer without damage lands"), F.Apply(Burning, Error));
    TestEqual(TEXT("A layer alone is no damage yet"), F.LastUnsafe(Bystander), int64(2600));
    F.Now(3200);
    TestTrue(TEXT("The burn ticks"), FAccess::AdvanceBurns(*F.Driver, 3200, Error) && F.Flush(Error));
    TestTrue(TEXT("A burn tick marks its victim and its applier"), F.LastUnsafe(Victim) == 3200 && F.LastUnsafe(Bystander) == 3200);

    // Controls received: hard controls and knockbacks mark the victim; a slow does not.
    const auto Commit = [&](ELDControlKind Kind, int64 AtMs)
    {
        F.Now(AtMs);
        FLDControlApplication App;
        App.Kind = Kind;
        App.EffectId = FGuid::NewGuid();
        App.SourceEntity = App.CreditOwner = Camp.Victim.EntityId;
        App.SourceBody = Camp;
        App.DurationMs = 500;
        App.RatioBp = Kind == ELDControlKind::Slow ? 3000 : 0;
        bool bApplied = false;
        return F.Driver->CommitControl(F.Body(Bystander), App, AtMs, bApplied, Error) && bApplied;
    };
    TestTrue(TEXT("A slow lands"), Commit(ELDControlKind::Slow, 4000));
    TestEqual(TEXT("A slow alone is no combat action"), F.LastUnsafe(Bystander), int64(3200));
    int64 At = 4100;
    for (const ELDControlKind Kind : {ELDControlKind::Root, ELDControlKind::Stun, ELDControlKind::Silence, ELDControlKind::Disarm,
        ELDControlKind::Taunt, ELDControlKind::Knockback})
    {
        TestTrue(FString::Printf(TEXT("Control %u lands"), uint32(Kind)), Commit(Kind, At));
        TestEqual(FString::Printf(TEXT("Control %u received marks its victim"), uint32(Kind)), F.LastUnsafe(Bystander), At);
        At += 100;
    }

    // Healing, reading the body and expiring statuses never refresh the window.
    const int64 Before = F.LastUnsafe(Victim);
    F.Now(9000);
    F.Body(Victim).Resources.HpP2 = 50000;
    FLDCombatHit Heal = FFixture::Hit(Victim, Victim, 0);
    TestTrue(TEXT("A self hit without damage lands"), F.Apply(Heal, Error));
    TArray<FLDObservedStatus> Statuses;
    F.Driver->AppendObservedStatuses(F.Actor(Victim), 9000, Statuses);
    FAccess::ExpireStatuses(*F.Driver, 9000);
    TestTrue(TEXT("Observation and expiry are no combat actions"), F.LastUnsafe(Victim) == Before
        && F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId) == Before + WindowMs);
    // The window is the contender's, not the body's: it outlives a removed body.
    FAccess::Bodies(*F.Driver).Remove(&F.Actor(Victim));
    TestEqual(TEXT("A death keeps the window"), F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId), Before + WindowMs);
    return true;
}

// A contender's basic windup committed its cadence at its start; cut before its release (a dash, a skill, S, control) it
// swung nothing and gives the cadence back. A swing refused at its release moment keeps it spent.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBasicWindupCancelRefundTest, "Lockdown.Rules.DemoBuildPrimitives.BasicWindupCancelRefund",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBasicWindupCancelRefundTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Attacker = F.AddBody(), Target = F.AddBody();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Attacker.Victim.EntityId);
    const auto Windup = [&](int64 StartMs)
    {
        F.Now(StartMs);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Basic;
        Action.Key.Origin = ELDCombatRequestOrigin::Nav;
        Action.Key.Entity = Attacker.Victim.EntityId;
        Action.TargetBody = Target;
        Action.StartedAtMs = StartMs;
        Action.ReleaseAtMs = StartMs + 300;
        F.Body(Attacker).Action = Action;
        Record.NextAttackAtMs = StartMs + 1000;
    };
    Windup(2000);
    F.Now(2080);
    FAccess::AbandonAction(*F.Driver, F.Body(Attacker), ELDCombatReject::Cancelled);
    TestFalse(TEXT("The cancelled windup ends"), F.Body(Attacker).Action.IsSet());
    TestEqual(TEXT("A windup cut before its release gives the cadence back"), Record.NextAttackAtMs, int64(2000));

    Windup(5000);
    F.Now(5300);
    FAccess::FinishAction(*F.Driver, F.Body(Attacker), ELDCombatReject::Blocked, false);
    TestEqual(TEXT("A swing refused at its release keeps the cadence spent"), Record.NextAttackAtMs, int64(6000));

    Windup(8000);
    F.Now(8300);
    FAccess::FinishAction(*F.Driver, F.Body(Attacker), ELDCombatReject::None, true);
    TestEqual(TEXT("A released swing keeps the cadence spent"), Record.NextAttackAtMs, int64(9000));

    FLDBodyCombatState& Released = F.Body(Attacker);
    Released.Cues.bReleasedBasic = true;
    Released.Cues.ReleasedComboStep = 1;
    Released.Cues.ReleasedStartedAtMs = 8000;
    Released.Cues.ReleasedAtMs = 8300;
    Released.ReleasedSource = {ELDCombatSourceKind::Basic, NAME_None};
    FLDObservedPublicFacts Observed;
    FString Error;
    TestTrue(TEXT("The released basic is observable before its order ends"),
        F.Driver->AppendObservedAction(F.Actor(Attacker), 8300, Observed, Error)
        && Observed.ActionCue == ELDObservedActionCue::Attack);
    F.Driver->CancelNavAttack(Attacker.Victim.EntityId, FLDMoveIdentity());
    Observed = {};
    Error.Reset();
    const bool bObserved = F.Driver->AppendObservedAction(F.Actor(Attacker), 8300, Observed, Error);
    TestTrue(TEXT("Ending a released basic's order does not fault its observed action"), bObserved);
    TestTrue(TEXT("The cancelled recovery publishes no cast"),
        bObserved && Observed.ActionCue == ELDObservedActionCue::None && Observed.ActionAbility == 0);
    TestEqual(TEXT("Ending the order keeps the committed attack cadence"), Record.NextAttackAtMs, int64(9000));

    Released.Cues.ReleasedStartedAtMs = Released.Cues.ReleasedAtMs = 8400;
    Released.ReleasedSource = {ELDCombatSourceKind::Innate, NAME_None};
    F.Now(8450);
    F.Driver->CancelNavAttack(Attacker.Victim.EntityId, FLDMoveIdentity());
    Observed = {};
    Error.Reset();
    TestTrue(TEXT("Ending an order leaves a real innate cast visible"),
        F.Driver->AppendObservedAction(F.Actor(Attacker), 8450, Observed, Error)
        && Observed.ActionCue == ELDObservedActionCue::Cast && Observed.ActionAbility == 0);

    // A Direct request still queued (held behind an own windup) ends with a terminal receipt when the body's effects are
    // cancelled (a training reset), never silently.
    FLDCombatActionRequest Held;
    Held.Generation = 1;
    Held.Life = 1;
    Held.DirectSequence = 7;
    Held.Entry = ELDCombatEntry::W;
    Record.Pending.Add(Held);
    FAccess::CancelEntityEffects(*F.Driver, Attacker.Victim.EntityId);
    const FLDCombatDirectEntry* Closed = Record.Recent.FindByPredicate([](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence == 7; });
    TestTrue(TEXT("A cancelled queued request leaves the queue with a Cancelled receipt"), Record.Pending.IsEmpty() && Closed
        && Closed->Receipt.Phase == ELDCombatPhase::Rejected && Closed->Receipt.Reject == ELDCombatReject::Cancelled);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildEmpowerChargesTest, "Lockdown.Rules.DemoBuildPrimitives.EmpowerCharges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildEmpowerChargesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Attacker = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    FLDBodyCombatState& Body = F.Body(Attacker);
    const FLDAttributeProjectionResult Base = LDAttributeProjection::Project(FLDAttributeBuildValues(1, {}), *F.Catalog);
    if (!TestTrue(TEXT("A level-1 projection"), Base.IsSuccess())) { return false; }
    Body.BuildProjection = Body.AttributeProjection = Base.Value.GetValue();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Attacker.Victim.EntityId);
    Record.Build.Actives = {{TEXT("craft_q_directional"), ELDCombatEntry::Q}, {TEXT("craft_w_ground"), ELDCombatEntry::W},
        {TEXT("craft_q_targeted"), ELDCombatEntry::E}};
    for (const TCHAR* Id : {TEXT("craft_q_directional"), TEXT("craft_w_ground"), TEXT("craft_q_targeted")})
    {
        FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
        Track.IssuedCooldownId = FGuid::NewGuid();
        Track.Kind = ELDCombatSourceKind::Learned;
        Track.DefinitionId = Id;
        Track.ReadyAtMs = 6000;
    }
    // S17 左右开抽: three charges of +16 physical each, attack speed +25% while charges remain.
    const FGuid Release = FGuid::NewGuid();
    FLDCombatEmpower Armed;
    Armed.EffectId = Release;
    Armed.Source.Kind = ELDCombatSourceKind::Learned;
    Armed.Source.DefinitionId = TEXT("craft_q_self");
    Armed.AmountP2 = 1600;
    Armed.ExpiresAtMs = 6000;
    Armed.Charges = 3;
    Armed.bChargeBonus = true;
    Body.Empowers.Add(Armed);
    FLDCombatTimedBonus Haste;
    Haste.EffectId = Release;
    Haste.SourceDefinition = Armed.Source.DefinitionId;
    Haste.Stats.Add({ELDDemoBonusStat::AttackSpeedBonusRatio, 2500, {}});
    Haste.ExpiresAtMs = 6000;
    Body.TimedBonuses.Add(Haste);
    FString Error;
    for (int32 Swing = 1; Swing <= 4; ++Swing)
    {
        FAccess::PendingHits(*F.Driver).Reset();
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Basic;
        Action.Key.Origin = ELDCombatRequestOrigin::Nav;
        Action.Token = uint64(Swing);
        Action.Entry = ELDCombatEntry::Basic;
        Action.Source.Kind = ELDCombatSourceKind::Basic;
        Action.TargetBody = Camp;
        // The landing half only: release sight and observation need a Vision director this fixture does not build.
        if (!TestTrue(FString::Printf(TEXT("Swing %d lands: %s"), Swing, *Error),
            FAccess::LandBasic(*F.Driver, F.Actor(Attacker), Body, Action, Error)))
        { return false; }
        const TArray<FLDCombatHit>& Hits = FAccess::PendingHits(*F.Driver);
        const FLDCombatHit* Primary = Hits.FindByPredicate([](const FLDCombatHit& Row) { return Row.HitClass == ELDCombatHitClass::BasicPrimary; });
        if (!TestNotNull(TEXT("The swing's primary hit"), Primary)) { return false; }
        TestEqual(TEXT("A basic hits its one target only"), Hits.Num(), 1);
        if (Swing <= 3)
        {
            TestEqual(FString::Printf(TEXT("Charge %d adds its damage"), Swing), Primary->BaseP2, int64(1600));
            TestEqual(FString::Printf(TEXT("No empowered hit adds breach (%d)"), Swing), Primary->BreachStacks, 0);
            TestEqual(TEXT("The attack-speed bonus lasts while charges remain"),
                Body.TimedBonuses.ContainsByPredicate([&Release](const FLDCombatTimedBonus& Row) { return Row.EffectId == Release; }), Swing < 3);
        }
        else
        {
            TestTrue(TEXT("After three charges the basic is plain"), Primary->BaseP2 == 0 && Body.Empowers.IsEmpty());
        }
        TestFalse(TEXT("Without a held trigger a basic carries no lifesteal"), Primary->bLifesteal);
    }
    TestTrue(TEXT("Without a held trigger a landed basic refunds no cooldown"),
        Record.Tracks[0].ReadyAtMs == 6000 && Record.Tracks[1].ReadyAtMs == 6000 && Record.Tracks[2].ReadyAtMs == 6000);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildCleansePresentationTest, "Lockdown.Rules.DemoBuildPrimitives.CleansePresentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBuildCleansePresentationTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Source = F.AddBody(), Target = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Target);
    FAccess::SetMatch(*F.Mode);
    FLDDemoAbilityValues Cleanse, SlowOnly;
    Cleanse.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Cleanse);
    SlowOnly.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::DispelSlow);

    Body.Roots.Add({FGuid::NewGuid(), Source.Victim.EntityId, 1000});
    F.Now(1000);
    FAccess::ApplyCleanses(*F.Driver, Body, Cleanse, 1000);
    TestEqual(TEXT("Removing an expired root produces no event"), Body.Cues.LastCleanseAtMs, int64(-1));
    FAccess::ApplyCleanses(*F.Driver, Body, Cleanse, 1000);
    TestEqual(TEXT("An empty cleanse produces no event"), Body.Cues.LastCleanseAtMs, int64(-1));

    Body.Roots.Add({FGuid::NewGuid(), Source.Victim.EntityId, 2500});
    Body.Cues.LastEventCue = LDObservation::EventAttached;
    Body.Cues.LastEventCueAtMs = 1000;
    // Review of ST-01: a resist in the same tick never overwrites a rebound or attachment cue (its effect and sound);
    // a later tick's resist still shows.
    FAccess::CueBody(*F.Driver, Body, LDObservation::EventResisted, 1000);
    TestTrue(TEXT("A same-tick resist keeps the attachment cue"),
        Body.Cues.LastEventCue == LDObservation::EventAttached && Body.Cues.LastEventCueAtMs == 1000);
    FAccess::CueBody(*F.Driver, Body, LDObservation::EventResisted, 1001);
    TestTrue(TEXT("A resist in a later tick takes the slot"), Body.Cues.LastEventCue == LDObservation::EventResisted);
    Body.Cues.LastEventCue = LDObservation::EventAttached;
    Body.Cues.LastEventCueAtMs = 1000;
    F.Now(1001);
    FAccess::ApplyCleanses(*F.Driver, Body, Cleanse, 1001);
    FLDObservedPublicFacts Seen;
    FString Error;
    TestTrue(TEXT("The affected, visible body carries cleanse alongside an independent body event"),
        F.Driver->AppendObservedAction(F.Actor(Target), 1002, Seen, Error)
        && Body.Roots.IsEmpty() && Seen.LastCleanseAtMs == 1001 && Seen.EventCue == LDObservation::EventAttached);
    TestTrue(TEXT("The body which originally applied the root has no cleanse event"),
        F.Driver->AppendObservedAction(F.Actor(Source), 1002, Seen, Error) && Seen.LastCleanseAtMs == -1);
    FLDCombatCaller Caller;
    Caller.Match = F.Mode->GetMatchContext();
    Caller.EntityId = Target.Victim.EntityId;
    FLDCombatOwnerView Own;
    TestTrue(TEXT("The affected owner gets the same authoritative event"), F.Driver->BuildOwnerView(Caller, Own)
        && Own.Cues.LastCleanseAtMs == 1001);
    FAccess::ApplyCleanses(*F.Driver, Body, Cleanse, 1010);
    TestEqual(TEXT("A second empty cast cannot replay the event"), Body.Cues.LastCleanseAtMs, int64(1001));
    TestTrue(TEXT("An old cleanse leaves the observation window"),
        F.Driver->AppendObservedAction(F.Actor(Target), 1001 + LDObservation::RecentHitWindowMs, Seen, Error)
        && Seen.LastCleanseAtMs == -1);

    Body.Slows.Add({FGuid::NewGuid(), Source.Victim.EntityId, 3000, 2200});
    F.Now(1800);
    TestTrue(TEXT("Successful slow-only dispel also records a fresh event on its beneficiary"),
        FAccess::ApplyCleanses(*F.Driver, Body, SlowOnly, 1800) && Body.Slows.IsEmpty()
        && Body.Cues.LastCleanseAtMs == 1800);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildFullDebuffObservationTest, "Lockdown.Rules.DemoBuildPrimitives.FullDebuffObservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildFullDebuffObservationTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Source = F.AddBody(), Target = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Target);
    const FGuid From = Source.Victim.EntityId;
    const auto Control = [&From](int64 Until) { return FLDCombatRoot{FGuid::NewGuid(), From, Until}; };
    // Every public combat cue at once.
    Body.Roots.Add(Control(5000));
    const FGuid ShieldId = FGuid::NewGuid();
    Body.Shield = FLDCombatShield{ShieldId, From, 5000};
    Body.Resources.ShieldP2 = 1000;
    Body.Slows.Add({FGuid::NewGuid(), From, 3000, 5000});
    FLDCombatTimedBonus Boost;
    Boost.ExpiresAtMs = 5000;
    Body.TimedBonuses.Add(Boost);
    Body.SharedBreach.Stacks = 3;
    Body.SharedBreach.ExpiresAtMs = 5000;
    Body.Disarms.Add(Control(5000));
    Body.Stuns.Add(Control(5000));
    Body.Knockbacks.Add(Control(5000));
    Body.Silences.Add(Control(5000));
    TestTrue(TEXT("Five burn layers"), LDCombatKeywords::ApplyBurn(Body.Burn, Layer(From, 0), 5, 1000, Terms()));
    TArray<FLDObservedStatus> Statuses;
    F.Driver->AppendObservedStatuses(F.Actor(Target), 1000, Statuses);
    TestEqual(TEXT("Each public combat cue shows once"), Statuses.Num(), 10);
    const FLDObservedStatus* Exposed = FFixture::FindStatus(Statuses, ELDDemoStatusId::Exposed);
    const FLDObservedStatus* Burn = FFixture::FindStatus(Statuses, ELDDemoStatusId::Burn);
    TestTrue(TEXT("with the breach and burn stacks"), Exposed && Exposed->Stacks == 3 && Burn && Burn->Stacks == 5
        && FFixture::FindStatus(Statuses, ELDDemoStatusId::Silence));
    // The observation adds respawn protection to a contender's cues; all of them stay inside the published bound.
    Statuses.Add({uint8(ELDDemoStatusId::RespawnProtection), 1, 2000});
    FLDObservedUnitView Unit;
    Unit.Handle = FGuid::NewGuid();
    Unit.ObservationEpoch = Unit.StateRevision = 1;
    Unit.AuthorizedFieldMask = LDObservation::ContenderFields;
    Unit.Kind = ELDObservedUnitKind::Contender;
    Unit.ContenderId = FGuid::NewGuid();
    Unit.Level = 1;
    Unit.Health.CurrentP2 = Unit.Health.MaxP2 = 100000;
    Unit.Statuses = Statuses;
    FString Error;
    TestTrue(TEXT("A fully debuffed contender is still a valid observation"), LDObservation::ValidateUnit(Unit, Error));
    AddInfo(Error);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedDashCapsulesTest, "Lockdown.Rules.DemoSkillExpansion.DashCapsuleContact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedDashCapsulesTest::RunTest(const FString& Parameters)
{
    TOptional<double> Contact;
    FString Error;
    const FVector A(0,0,88), B(300,0,88), Target(150,0,88);
    TestTrue(TEXT("Swept capsules contact before their centres coincide"),
        LDDashContactRules::FirstContact(A,B,Target,Target,80,96,Contact,Error)
        && Contact.IsSet() && FMath::IsNearlyEqual(Contact.GetValue(),70./300.,.000001));
    TestTrue(TEXT("Two moving bodies can cross between step endpoints"),
        LDDashContactRules::FirstContact(A,B,FVector(150,-200,88),FVector(150,200,88),80,96,Contact,Error) && Contact.IsSet());
    TestTrue(TEXT("Vertical separation is not a planar false hit"),
        LDDashContactRules::FirstContact(A,B,Target+FVector(0,0,300),Target+FVector(0,0,300),80,96,Contact,Error) && !Contact.IsSet());
    TestTrue(TEXT("Leaving an initial overlap is not a new collision"),
        LDDashContactRules::FirstContact(A,FVector(-300,0,88),FVector(70,0,88),FVector(70,0,88),80,96,Contact,Error) && !Contact.IsSet());
    TestTrue(TEXT("Entering from initial contact is a collision"),
        LDDashContactRules::FirstContact(A,B,FVector(80,0,88),FVector(80,0,88),80,96,Contact,Error)
        && Contact.IsSet() && Contact.GetValue()==0.);
    TestTrue(TEXT("A dash blocked without displacement cannot farm contacts"),
        LDDashContactRules::FirstContact(A,A,Target,A,80,96,Contact,Error) && !Contact.IsSet());
    TestFalse(TEXT("Invalid geometry is an explicit error"),
        LDDashContactRules::FirstContact(A,B,Target,Target,0,96,Contact,Error));
    TestFalse(TEXT("Invalid geometry has a diagnostic"),Error.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedMitigationTest, "Lockdown.Rules.DemoSkillExpansion.MitigationAndAttackSlow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedMitigationTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this,Catalog)) { return false; }
    FLDDamageEvaluationInput Hit;
    Hit.Definition.Emplace(10000,0,0);
    Hit.HitClass=ELDCombatHitClass::BasicPrimary;
    Hit.bCritical=false;
    Hit.TargetResistanceP2=0;
    Hit.TargetHPP2=100000;
    Hit.TargetShieldP2=2000;
    Hit.bTargetProtected=false;
    Hit.DeliveryScaleBp=4800;
    const auto Result=LDTactical::EvaluateDamage(Hit,*Catalog);
    if (!TestTrue(TEXT("Exact mitigation evaluates"),Result.IsSuccess())) { return false; }
    TestEqual(TEXT("The delivery scale applies to the mitigated amount"),Result.Value->DamageP2,int64(4800));
    TestEqual(TEXT("The shield takes the delivery-scaled hit"),Result.Value->HPLostP2,int64(2800));
    Hit.DeliveryScaleBp=-1;
    TestFalse(TEXT("A negative delivery share is refused"),LDTactical::EvaluateDamage(Hit,*Catalog).IsSuccess());

    // Eighty agility points past level 16 stay below the cap of 5 until a large temporary bonus is applied.
    FLDAttributeBuildValues Values(16,{FLDStatPointsValue(TEXT("stat_agility"),80)});
    const auto Build=LDAttributeProjection::Project(Values,*Catalog);
    if (!TestTrue(TEXT("The capped build projects"),Build.IsSuccess())) { return false; }
    FLDTemporaryAttributeTerms Terms;
    FLDDemoStatBonus Speed;
    Speed.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;
    Speed.Amount=60000;
    Terms.Bonuses.Add(Speed);
    Terms.AttackSlowBp=2500;
    const auto Slowed=LDAttributeProjection::ApplyTemporary(Build.Value.GetValue(),Terms,*Catalog);
    TestTrue(TEXT("An attack slow slows the capped attack speed, not the pre-cap sum"),
        Slowed.IsSuccess() && Slowed.Value->Final.AttackSpeed.Numerator==15 && Slowed.Value->Final.AttackSpeed.Denominator==4);
    return true;
}

// C-12: a ground impact in its windup shows the landing it will strike, from the first frame, under the key its ground
// effect keeps; the release lands there whatever point it is handed; an interrupted windup shows nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundWarningFromWindupTest, "Lockdown.Rules.DemoSkillExpansion.GroundWarningFromWindup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGroundWarningFromWindupTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Source=F.AddBody();
    auto& Body=F.Body(Source);
    FString Error;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    if (!TestTrue(TEXT("The brick exists"),F.Catalog->FindAbility(TEXT("craft_q_ground"),Ability,Error))) { return false; }
    // It lands its own ground impact delay after its release, as the windup's preview locks it.
    const FLDDemoAbilityValues* BrickValues=F.Catalog->FindValues(*Ability,1);
    const FLDDemoEffectDefinition* BrickImpact=BrickValues ? BrickValues->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.Opcode==uint16(ELDDemoEffectOp::GroundImpact); }) : nullptr;
    if (!TestNotNull(TEXT("The brick lands a ground impact"),BrickImpact)) { return false; }
    const int64 ImpactAtMs=1250+BrickImpact->DelayMs;
    F.Now(1000);
    FLDCombatAction Action;
    Action.Kind=ELDCombatActionKind::Ability;
    Action.Source.Kind=ELDCombatSourceKind::Learned; Action.Source.DefinitionId=TEXT("craft_q_ground");
    Action.Direction=FVector(1,0,0); Action.TargetPoint=FVector(2000,0,0); Action.Key.DirectSequence=1;
    Action.StartedAtMs=1000; Action.ReleaseAtMs=1250;
    FLDCombatLandingPreview& Landing=Action.Landing.Emplace();
    Landing.CentreCm=FVector(500,100,0); Landing.RadiusCm=200; Landing.InnerRadiusCm=80; Landing.ImpactAtMs=ImpactAtMs;
    Landing.ObservedKey=FGuid::NewGuid();
    Body.Action=Action;
    TArray<FLDObservedProjectileFact> Facts;
    TestTrue(TEXT("The windup is observable"),F.Driver->ReadObservedProjectiles(Facts,Error));
    TestTrue(TEXT("Its landing shows from the first frame with the full warning and the release's radii"),Facts.Num()==1
        && Facts[0].Key==Landing.ObservedKey && Facts[0].Look==ELDObservedProjectileLook::BookShadow && Facts[0].PositionCm.X==500
        && Facts[0].PositionCm.Y==100 && Facts[0].RadiusCm==200 && Facts[0].InnerRadiusCm==80 && Facts[0].WarningRemainingMs==uint32(ImpactAtMs-1000));
    Body.Action.Reset();
    Facts.Reset();
    TestTrue(TEXT("An interrupted windup shows nothing"),F.Driver->ReadObservedProjectiles(Facts,Error) && Facts.IsEmpty());
    F.Now(1250);
    auto Hit=FFixture::Hit(Source,Source,10000);
    Hit.Source=Action.Source;
    Hit.CastLedger=MakeShared<FLDCombatCastLedger>();
    Hit.bDirectAbilityDamage=true;
    bool Handled=false;
    TestTrue(TEXT("The release delivers its impact"),
        FAccess::Delivery(*F.Driver,Body,Ability->Values,Ability->Target,Action,Hit,1250,Handled,Error) && Handled);
    const auto* Brick=FAccess::Ground(*F.Driver).FindByPredicate([](const auto& Ground) { return Ground.Origin==ELDCombatGroundOrigin::Impact; });
    if (!TestNotNull(TEXT("The brick lands"),Brick)) { return false; }
    TestTrue(TEXT("It lands on the previewed landing under the same key"), Brick->CentreCm.X==500 && Brick->CentreCm.Y==100
        && Brick->ObservedKey==Landing.ObservedKey);
    Facts.Reset();
    TestTrue(TEXT("The observer keeps one handle across the release"),F.Driver->ReadObservedProjectiles(Facts,Error)
        && Facts.Num()==1 && Facts[0].Key==Landing.ObservedKey && Facts[0].WarningRemainingMs==uint32(ImpactAtMs-1250));
    return true;
}

// C-12: a learned unit skill in its windup locks only its target, never its caster or a bystander, until it releases.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDIncomingLockTest, "Lockdown.Rules.DemoSkillExpansion.IncomingLock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDIncomingLockTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Caster=F.AddBody(), Target=F.AddBody(), Bystander=F.AddBody();
    FString Error;
    const FLDDemoAbilityDefinition* Zap=nullptr;
    if (!TestTrue(TEXT("The zap exists"),F.Catalog->FindAbility(TEXT("craft_q_targeted"),Zap,Error))) { return false; }
    F.Now(1000);
    FLDCombatAction Action;
    Action.Kind=ELDCombatActionKind::Ability;
    Action.Source.Kind=ELDCombatSourceKind::Learned; Action.Source.DefinitionId=TEXT("craft_q_targeted");
    Action.Target.Kind=ELDCombatTargetKind::Unit;
    Action.TargetBody=Target;
    Action.StartedAtMs=1000; Action.ReleaseAtMs=1250;
    F.Body(Caster).Action=Action;
    TArray<FLDCombatIncomingLock> Locks;
    TestTrue(TEXT("The target reads its lock"),F.Driver->ReadIncomingLocks(Target.Victim.EntityId,Locks,Error) && Locks.Num()==1
        && Locks[0].SourceEntity==Caster.Victim.EntityId && Locks[0].RemainingMs==250 && Locks[0].Ability==Zap->NativeId);
    TestTrue(TEXT("Nobody else is locked"),F.Driver->ReadIncomingLocks(Bystander.Victim.EntityId,Locks,Error) && Locks.IsEmpty()
        && F.Driver->ReadIncomingLocks(Caster.Victim.EntityId,Locks,Error) && Locks.IsEmpty());
    F.Now(1250);
    TestTrue(TEXT("A windup at its release locks nothing more"),F.Driver->ReadIncomingLocks(Target.Victim.EntityId,Locks,Error) && Locks.IsEmpty());
    F.Now(1100);
    F.Body(Caster).Action.Reset();
    TestTrue(TEXT("An abandoned windup locks nothing"),F.Driver->ReadIncomingLocks(Target.Victim.EntityId,Locks,Error) && Locks.IsEmpty());
    return true;
}

// Every flight a contender can throw has a public look: A05's flying basic (an unnamed basic source) and N3 used to stop
// the match when the observation step met them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFlightLookTest, "Lockdown.Rules.DemoSkillExpansion.FlightLooks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFlightLookTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Source=F.AddBody();
    const auto Fly=[&](ELDCombatSourceKind Kind, const TCHAR* Definition, bool bSkillFlight=false)
    {
        FLDCombatProjectile Flight;
        Flight.EffectId=FGuid::NewGuid();
        Flight.FlightId=FGuid::NewGuid();
        Flight.SourceBody=Source;
        Flight.SourceEntity=Source.Victim.EntityId;
        Flight.Source.Kind=Kind;
        Flight.Source.DefinitionId=Definition ? FName(Definition) : NAME_None;
        Flight.bSkillProjectile=bSkillFlight;
        Flight.OriginCm=FVector::ZeroVector;
        Flight.Direction=FVector(1,0,0);
        Flight.SpeedCmPerSec=1800;
        Flight.RangeCm=600;
        Flight.RadiusCm=55;
        FAccess::Projectiles(*F.Driver).Add(Flight);
        return Flight.FlightId;
    };
    const FGuid Basic=Fly(ELDCombatSourceKind::Basic,nullptr);
    const FGuid Shoe=Fly(ELDCombatSourceKind::Learned,TEXT("craft_q_directional"),true);
    TArray<FLDObservedProjectileFact> Facts;
    FString Error;
    if (!TestTrue(TEXT("Every contender flight is observable: ")+Error,F.Driver->ReadObservedProjectiles(Facts,Error))) { return false; }
    const auto LookOf=[&Facts](const FGuid& Key)
    {
        const FLDObservedProjectileFact* Fact=Facts.FindByPredicate([&Key](const auto& One) { return One.Key==Key; });
        return Fact ? Fact->Look : ELDObservedProjectileLook(0);
    };
    TestEqual(TEXT("A05's flying basic is drawn as a chalk throw"),LookOf(Basic),ELDObservedProjectileLook::Chalk);
    TestEqual(TEXT("A directional skill uses the dedicated Perfect Shot look"),LookOf(Shoe),ELDObservedProjectileLook::SkillProjectile);
    // Any learned skill's flight is the plain carrier (a build card may make a non-directional delivery fly); a flight
    // whose source the catalog does not know still stops the observation.
    const FGuid Strike=Fly(ELDCombatSourceKind::Learned,TEXT("craft_q_targeted"));
    TestTrue(TEXT("A learned flight of another delivery is observable"),F.Driver->ReadObservedProjectiles(Facts,Error));
    TestEqual(TEXT("It flies with the chalk look"),LookOf(Strike),ELDObservedProjectileLook::Chalk);
    Fly(ELDCombatSourceKind::Learned,TEXT("craft_unknown_delivery"));
    TestFalse(TEXT("A flight of an unknown skill has no projectile look"),F.Driver->ReadObservedProjectiles(Facts,Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedCatalogTest, "Lockdown.Rules.DemoSkillExpansion.CatalogGrowthBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedCatalogTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this,Catalog)) { return false; }
    for (const auto& Ability : Catalog->Get().Abilities)
    {
        const FLDDemoAbilityValues* First=Catalog->FindValues(Ability,1);
        if (!TestNotNull(*FString::Printf(TEXT("%s has its level-1 values"),*Ability.Id),First)) { continue; }
        for (const uint8 Level : {uint8(5),uint8(10),uint8(13),uint8(16)})
        {
            const FLDDemoAbilityValues* Grown=Catalog->FindValues(Ability,Level);
            bool bBounded=Grown && Grown->MomentumCostP2==First->MomentumCostP2 && Grown->CooldownMs==First->CooldownMs
                && Grown->Effects.Num()==First->Effects.Num();
            for (int32 Index=0; bBounded && Index<First->Effects.Num(); ++Index)
            {
                bBounded=Grown->Effects[Index].BaseP2>=First->Effects[Index].BaseP2
                    && Grown->Effects[Index].DurationMs==First->Effects[Index].DurationMs
                    && Grown->Effects[Index].RatioBp==First->Effects[Index].RatioBp;
            }
            TestTrue(*FString::Printf(TEXT("%s at level %u grows its amounts only, never momentum, cooldown, ratios or durations"),
                *Ability.Id,uint32(Level)),bBounded);
        }
    }
    return true;
}

// #198 elements (docs/systems/COMBAT_AND_GROWTH.md "水火电与反应"): the reaction table, R, the S16 record and the S21 cut.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementRulesTest, "Lockdown.Rules.DemoElements.Rules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementRulesTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatElements;
    using E = ELDCombatElement;
    using R = ELDCombatReaction;
    TestTrue(TEXT("Fire and water fog either way"), ReactionOf(E::Fire, E::Water) == R::Fog && ReactionOf(E::Water, E::Fire) == R::Fog);
    TestTrue(TEXT("Water and shock conduct"), ReactionOf(E::Water, E::Shock) == R::Conduct && ReactionOf(E::Shock, E::Water) == R::Conduct);
    TestTrue(TEXT("Fire and shock overload"), ReactionOf(E::Fire, E::Shock) == R::Overload && ReactionOf(E::Shock, E::Fire) == R::Overload);
    TestTrue(TEXT("The same element or none never reacts"), ReactionOf(E::Water, E::Water) == R::None && ReactionOf(E::None, E::Fire) == R::None);
    const E Legal[] = {E::Fire, E::Rot, E::Water, E::Chill, E::Shock};
    TestTrue(TEXT("Shock on water sets up frostbite, shock on chill sets up methane"),
        ReactionOf(WaveRelay(E::Water, Legal), E::Rot) == R::Frostbite
        && ReactionOf(WaveRelay(E::Chill, Legal), E::Rot) == R::Methane);
    const E Restricted[] = {E::Shock, E::Rot};
    TestTrue(TEXT("A filtered pool skips unavailable elements in ring order, never restoring the spent one"),
        WaveRelay(E::Water, Restricted) == E::Rot && WaveRelay(E::Shock, Legal) == E::Water
        && WaveRelay(E::Rot, Restricted) == E::Shock && WaveRelay(E::Fire, {}) == E::None);
    FLDElementTerms Terms;
    Terms.ReactionBaseP2 = 2000;
    Terms.ReactionPerLevelP2 = 100;
    Terms.ReactionAPRatioBp = 2000;
    TestEqual(TEXT("R at level 1 without AP is 20"), ReactionDamageP2(1, 0, Terms), int64(2000));
    TestEqual(TEXT("R = 20 + (L-1) + 0.2 AP, never scaled by G"), ReactionDamageP2(6, 5000, Terms), int64(2000 + 500 + 1000));
    // A learned skill's element: R = max(formula, 25% of the skill's row); rot a second max(formula, 2.5% of it).
    Terms.ElementSkillRatioBp = 2500;
    Terms.RotSkillRatioPerSecBp = 250;
    FLDElementApplier Skill;
    Skill.Level = 16;
    Skill.SourceAPP2 = 16200;
    Skill.SkillRowP2 = 82200;
    TestEqual(TEXT("A level-16 row of 822 gives R 205.5"), ReactionDamageP2(Skill, Terms), int64(20550));
    Skill.SkillRowP2 = 1000;
    TestEqual(TEXT("A weak row falls back to the formula"), ReactionDamageP2(Skill, Terms), ReactionDamageP2(16, 16200, Terms));
    Skill.SkillRowP2 = 0;
    TestEqual(TEXT("A non-skill applier keeps the formula"), ReactionDamageP2(Skill, Terms), ReactionDamageP2(16, 16200, Terms));
    Skill.SkillRowP2 = 82200;
    TestEqual(TEXT("Rot burns 2.5% of the row a second"), RotPerSecondP2(Skill, Terms), int64(2055));
    FLDCombatElementMark Rot;
    Rot.Kind = E::Rot;
    Rot.HealCutBp = 2500;
    Rot.ExpiresAtMs = 4000;
    TestEqual(TEXT("A rot cuts a new heal or shield by 25%"), AfterRotP2(10000, Rot, 2000), int64(7500));
    TestEqual(TEXT("and nothing after it ends"), AfterRotP2(10000, Rot, 4000), int64(10000));
    FLDCombatHit Hit;
    Hit.HitClass = ELDCombatHitClass::Ability;
    Hit.bDirectAbilityDamage = true;
    TestTrue(TEXT("An active's own damage is skill-direct"), CategoryOf(Hit) == ELDCombatHitCategory::SkillDirect);
    Hit.bStatusSettle = true;
    TestTrue(TEXT("Reaction, shock and settle damage is status damage"), CategoryOf(Hit) == ELDCombatHitCategory::StatusSettle);
    return true;
}

// #198: one element slot per target; wet refreshes; a new fire on wet fogs (R plus the fire's whole budget at once); a new
// water on fire settles the held layers to their own applier. One fog per owner; its 0 s pulse wets the element-free bodies
// inside before the batch that made it continues (spec §11.1), the next one a second later.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementFogTest, "Lockdown.Rules.DemoElements.FogAndSlot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementFogTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), Target = F.AddBody(), Second = F.AddBody(), Third = F.AddBody();
    // Every body stands outside the others' 2.5 m fog.
    F.Place(A, -600, -600);
    F.Place(B, 600, -600);
    F.Place(Target, -600, 600);
    F.Place(Second, 600, 600);
    F.Place(Third, 0, 0);
    FLDBodyCombatState& Body = F.Body(Target);
    FString Error;
    FLDCombatHit Wet = FFixture::Hit(A, Target, 0);
    Wet.NativeElements = LDCombatElements::Bit(ELDCombatElement::Water);
    if (!TestTrue(FString::Printf(TEXT("A wet hit: %s"), *Error), F.Apply(Wet, Error))) { return false; }
    TestTrue(TEXT("The target is wet for four seconds with its slow"), Body.ElementMark.Kind == ELDCombatElement::Water
        && Body.ElementMark.ExpiresAtMs == 5000 && Body.Slows.Num() == 1 && Body.Slows[0].RatioBp == 2500);
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    TestNotNull(TEXT("Observers see wet"), FFixture::FindStatus(Statuses, ELDDemoStatusId::Wet));
    F.Now(1500);
    TestTrue(TEXT("Wet again refreshes it and keeps one slow"), F.Apply(Wet, Error) && Body.ElementMark.ExpiresAtMs == 5500
        && Body.Slows.Num() == 1);
    FLDCombatHit Fire = FFixture::Hit(B, Target, 0);
    Fire.BurnStacks = 1;
    TestTrue(FString::Printf(TEXT("A fire hit on wet: %s"), *Error), F.Apply(Fire, Error));
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    TestTrue(TEXT("Fog consumes both elements; its 0 s pulse wets the element-free target again as B's fog, with one new slow"),
        Body.ElementMark.Kind == ELDCombatElement::Water && Body.ElementMark.Applier.SourceEntity == B.Victim.EntityId
        && Body.ElementMark.ExpiresAtMs == 5500 && Body.Slows.Num() == 1 && Body.Burn.Layers.IsEmpty());
    TestTrue(TEXT("The new fire's whole budget (six ticks of 2.25) settles at once as B's fire, then R = 30 from B"),
        Pending.Num() == 2 && Pending[0].bBurnTick && Pending[0].BaseP2 == 1350 && Pending[0].SourceEntity == B.Victim.EntityId
        && Pending[1].bStatusSettle && !Pending[1].bBurnTick && Pending[1].BaseP2 == 3000 && Pending[1].SourceEntity == B.Victim.EntityId
        && Pending[1].Target == Target);
    TestTrue(TEXT("B owns one fog, its next pulse one second later, and the reaction is reported with B as trigger"),
        FAccess::Fogs(*F.Driver).Num() == 1 && FAccess::Fogs(*F.Driver)[0].Owner.SourceEntity == B.Victim.EntityId
        && FAccess::Fogs(*F.Driver)[0].NextPulseMs == 2500 && FAccess::Reactions(*F.Driver).Num() == 1
        && FAccess::Reactions(*F.Driver)[0].Kind == ELDCombatReaction::Fog
        && FAccess::Reactions(*F.Driver)[0].TriggerEntity == B.Victim.EntityId);
    TestTrue(TEXT("The settles land"), F.Flush(Error) && Body.Resources.HpP2 == 100000 - 4350);

    FLDBodyCombatState& Other = F.Body(Second);
    FLDCombatHit TwoLayers = FFixture::Hit(A, Second, 0);
    TwoLayers.BurnStacks = 2;
    TestTrue(TEXT("Two fire layers of A"), F.Apply(TwoLayers, Error) && Other.Burn.Layers.Num() == 2);
    F.Now(2000);
    FLDCombatHit Water = FFixture::Hit(B, Second, 0);
    Water.NativeElements = LDCombatElements::Bit(ELDCombatElement::Water);
    TestTrue(FString::Printf(TEXT("Water on fire: %s"), *Error), F.Apply(Water, Error));
    TestTrue(TEXT("A's held layers settle their remaining six ticks each to A; B's R follows; the new fog wets the target"),
        Pending.Num() == 2 && Pending[0].SourceEntity == A.Victim.EntityId && Pending[0].BaseP2 == 2700 && Pending[0].bBurnTick
        && Pending[1].SourceEntity == B.Victim.EntityId && Pending[1].BaseP2 == 3000
        && Other.Burn.Layers.IsEmpty() && Other.ElementMark.Kind == ELDCombatElement::Water);
    TestEqual(TEXT("B's newer fog replaced its first one"), FAccess::Fogs(*F.Driver).Num(), 1);
    TestTrue(TEXT("The settles land"), F.Flush(Error));

    FLDBodyCombatState& Free = F.Body(Third);
    FLDCombatHit Zap = FFixture::Hit(A, Third, 0);
    Zap.NativeElements = LDCombatElements::Bit(ELDCombatElement::Shock);
    TestTrue(TEXT("Shock on an element-free target marks it"), F.Apply(Zap, Error)
        && Free.ElementMark.Kind == ELDCombatElement::Shock && Free.ElementMark.ExpiresAtMs == 6000);
    FAccess::CancelEntityEffects(*F.Driver, A.Victim.EntityId);
    TestTrue(TEXT("A leaving applier's mark ends with it"), Free.ElementMark.Kind == ELDCombatElement::None);
    return true;
}

// S09 3A2 and S10 3A1 carry two elements of their own: both apply as one batch in the fixed order, so the second
// reacts with the first on an element-free target.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementDualNativeTest, "Lockdown.Rules.DemoElements.DualNative",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementDualNativeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), Hosed = F.AddBody(), Zapped = F.AddBody();
    F.Place(A, -600, -600);
    F.Place(Hosed, 600, -600);
    F.Place(Zapped, -600, 600);
    FString Error;
    FLDCombatHit WetShock = FFixture::Hit(A, Hosed, 0);
    WetShock.NativeElements = LDCombatElements::Bit(ELDCombatElement::Water) | LDCombatElements::Bit(ELDCombatElement::Shock);
    if (!TestTrue(FString::Printf(TEXT("A water and shock hit: %s"), *Error), F.Apply(WetShock, Error))) { return false; }
    TestTrue(TEXT("Water then shock conducts"), FAccess::Reactions(*F.Driver).Num() == 1
        && FAccess::Reactions(*F.Driver)[0].Kind == ELDCombatReaction::Conduct);
    FLDCombatHit ShockFire = FFixture::Hit(A, Zapped, 0);
    ShockFire.BurnStacks = 1;
    ShockFire.NativeElements = LDCombatElements::Bit(ELDCombatElement::Shock);
    if (!TestTrue(FString::Printf(TEXT("A shock hit with a burn layer: %s"), *Error), F.Apply(ShockFire, Error))) { return false; }
    TestTrue(TEXT("Fire then shock overloads"), FAccess::Reactions(*F.Driver).Num() == 2
        && FAccess::Reactions(*F.Driver)[1].Kind == ELDCombatReaction::Overload);
    return true;
}

// #198 B base components (docs/systems/COMBAT_AND_GROWTH.md, "基础构件"): the projection terms, the merged empowered basic,
// B12's dash completion, the B02 ledger and the component element gate, over the approved component catalog.
namespace LDBuildPrimitivesTests
{
// One installed card of a test build: its definition, place (a learned skill for a skill card) and Y25's element.
struct FCard
{
    const TCHAR* Id = nullptr;
    ELDCardTargetKind Target = ELDCardTargetKind::Body;
    FName Active;
    ELDDemoElement Element = ELDDemoElement::None;
};

// Phase 2E 同名双卡: what Copies copies of one card add when each copy adds PerCopy (the second and later at
// CARDS.DuplicateCopyShare 65%, floored as LDEffectOps::ScaleCopy floors).
int64 CopiesTotal(int64 PerCopy, int32 Copies)
{
    const int64 Further = PerCopy <= 0 ? PerCopy : PerCopy / 10000 * 6500 + PerCopy % 10000 * 6500 / 10000;
    return PerCopy + int64(FMath::Max(Copies - 1, 0)) * Further;
}

FLDAttributeProjectionResult ProjectCards(const FLDDemoContentSnapshot& Catalog, uint8 Level, const TArray<FCard>& Rows)
{
    FLDAttributeBuildValues Values(Level, {});
    uint16 Serial = 0;
    for (const FCard& Row : Rows)
    {
        FLDInstalledCardValue& Installed = Values.Cards.AddDefaulted_GetRef();
        Installed.CardId = FName(Row.Id);
        Installed.Serial = ++Serial;
        Installed.TargetKind = Row.Target;
        Installed.Active = Row.Active;
        Installed.Element = Row.Element;
    }
    return LDAttributeProjection::Project(Values, Catalog);
}

// Installs a projection with Rows on a fixture contender at Level (its record's level is what G reads).
bool InstallCards(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Ref, uint8 Level, const TArray<FCard>& Rows)
{
    const FLDAttributeProjectionResult Result = ProjectCards(*F.Catalog, Level, Rows);
    if (!Result.IsSuccess())
    {
        Test.AddError(FString::Printf(TEXT("Card projection: %s: %s"), *Result.Error.Field, *Result.Error.Message));
        return false;
    }
    FLDBodyCombatState& Body = F.Body(Ref);
    Body.BuildProjection = Body.AttributeProjection = Result.Value.GetValue();
    FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId).Build.Level = Level;
    return true;
}

bool SameRational(const FLDDemoRational& Value, int64 Numerator, int64 Denominator = 1)
{
    return Value.Denominator > 0 && Value.Numerator * Denominator == Numerator * Value.Denominator;
}

FLDCombatSourceRef SourceOf(ELDCombatSourceKind Kind, const TCHAR* Id)
{
    FLDCombatSourceRef Out;
    Out.Kind = Kind;
    Out.DefinitionId = FName(Id);
    return Out;
}

// The card triggers of a contender's current build version (0 before its first fact).
int64 Triggers(const FFixture& F, const FLDCombatBodyRef& Ref)
{
    const TArray<FLDBlueprintVersion>* Versions = F.Driver->GetBuildLedger().Find(Ref.Victim.EntityId);
    return Versions && !Versions->IsEmpty() ? Versions->Last().Facts[int32(ELDBlueprintFact::Triggers)].Value : 0;
}

FLDCombatAction BasicAt(const FLDCombatBodyRef& Target, uint64 Token)
{
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Basic;
    Action.Key.Origin = ELDCombatRequestOrigin::Nav;
    Action.Token = Token;
    Action.Entry = ELDCombatEntry::Basic;
    Action.Source.Kind = ELDCombatSourceKind::Basic;
    Action.TargetBody = Target;
    return Action;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageShieldConversionTest, "Lockdown.Rules.Combat.Cards.DamageShield",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageShieldConversionTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_burn_guard"), ELDCardTargetKind::Skill, FName(TEXT("craft_q_ground"))}}))
    { return false; }
    FString Error;
    F.Now(1000);
    const auto ResetShield = [&]()
    { auto& Source = F.Body(Holder); Source.Shield.Reset(); Source.Resources.ShieldP2 = 0; };
    const auto Hit = [&](const FLDCombatBodyRef& Target, int64 Amount)
    {
        FLDCombatHit Out = FFixture::Hit(Holder, Target, Amount);
        Out.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Out.bDirectAbilityDamage = true;
        return Out;
    };
    const FLDCombatBodyRef Target = F.AddBody();
    FLDCombatHit Direct = Hit(Target, 10000);
    if (!TestTrue(TEXT("The actual direct hit commits: ") + Error, F.Apply(Direct, Error))) { return false; }
    TestEqual(TEXT("Direct damage is not consumed by conversion"), F.Body(Target).Resources.HpP2, int64(90000));
    TestEqual(TEXT("The hit grants its damage share once"), F.Body(Holder).Resources.ShieldP2, int64(6000));
    Direct.HitId = FGuid::NewGuid();
    TestTrue(TEXT("Another distinct direct hit commits"), F.Apply(Direct, Error));
    Direct.HitId = FGuid::NewGuid();
    TestTrue(TEXT("A third distinct direct hit commits"), F.Apply(Direct, Error));
    Direct.HitId = FGuid::NewGuid();
    TestTrue(TEXT("A fourth distinct direct hit commits"), F.Apply(Direct, Error));
    TestEqual(TEXT("Repeated hits respect the live shield cap"), F.Body(Holder).Resources.ShieldP2, int64(20000));
    ResetShield();
    const FLDCombatBodyRef Guarded = F.AddBody();
    auto& Victim = F.Body(Guarded);
    const FGuid Layer = FGuid::NewGuid();
    Victim.Shield = FLDCombatShield{Layer, FGuid::NewGuid(), 10000};
    Victim.Resources.ShieldP2 = 10000;
    TestTrue(TEXT("A fully absorbed hit commits"), F.Apply(Hit(Guarded, 10000), Error));
    TestEqual(TEXT("Absorbed damage also converts"), F.Body(Holder).Resources.ShieldP2, int64(6000));
    TestEqual(TEXT("A fully absorbed hit leaves HP intact"), Victim.Resources.HpP2, int64(100000));
    ResetShield();
    const FLDCombatBodyRef Fragile = F.AddBody(ELDVictimKind::Contender, 500);
    TestTrue(TEXT("The overkill hit commits"), F.Apply(Hit(Fragile, 10000), Error));
    TestEqual(TEXT("Only actual HP loss converts, not overkill"), F.Body(Holder).Resources.ShieldP2, int64(300));
    for (int32 Kind = 0; Kind < 4; ++Kind)
    {
        ResetShield();
        FLDCombatHit Other = Hit(F.AddBody(), 1000);
        Other.bDotTick = Kind == 0;
        Other.bRider = Kind == 1;
        Other.bPeriodic = Kind == 3;
        if (Kind == 2) { Other.Source.DefinitionId = TEXT("craft_w_self"); }
        TestTrue(TEXT("An unrelated or derived hit still commits"), F.Apply(Other, Error));
        TestEqual(TEXT("DOT, periodic damage, added damage and other hosts never convert"), F.Body(Holder).Resources.ShieldP2, int64(0));
    }
    return true;
}

namespace LDBuildPrimitivesTests
{
bool ActiveTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, FLDCombatActiveTerms& Out);
const FLDDemoEffectDefinition* FindEffect(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDShieldFlowCardsTest, "Lockdown.Rules.Combat.Cards.ShieldFlow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDShieldFlowCardsTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody();
        const TCHAR* Card = TEXT("build_shield_strike");
        if (!InstallCards(*this, F, Holder, 6, {{Card, ELDCardTargetKind::Skill, FName(TEXT("craft_q_ground"))}})) { return false; }
        FLDCombatActiveTerms Terms;
        FString Error;
        if (!ActiveTerms(*this, F, TEXT("craft_q_ground"), Terms)
            || !TestTrue(TEXT("The installed shield card compiles on its actual host: ") + Error,
                FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection,
                    SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground")), Terms, Error))) { return false; }
        TestNotNull(TEXT("Each shield card independently supplies a release shield"), FindEffect(Terms.Values, ELDDemoEffectOp::Shield));
        auto& Body = F.Body(Holder);
        const FGuid Layer = FGuid::NewGuid();
        Body.Shield = FLDCombatShield{Layer, FGuid::NewGuid(), 10000};
        Body.Resources.ShieldP2 = 10000;
        F.Now(1000);
        FLDCombatHit Hit = FFixture::Hit(Holder, Target, 10000);
        Hit.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Hit.bDirectAbilityDamage = true;
        if (!TestTrue(TEXT("The hosted hit and its queued damage commit: ") + Error, F.Apply(Hit, Error) && F.Flush(Error))) { return false; }
        TestEqual(TEXT("The shield contributes exactly one 25% rider"), F.Body(Target).Resources.HpP2, int64(87500));
        TestEqual(TEXT("The shield rider does not consume shield"), Body.Resources.ShieldP2, int64(10000));
    }
    return true;
}
#endif
namespace LDBuildPrimitivesTests
{
bool ActiveTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, FLDCombatActiveTerms& Out)
{
    const FLDDemoAbilityDefinition* Ability = nullptr;
    FString Error;
    if (!F.Catalog->FindAbility(Active, Ability, Error) || !Ability) { Test.AddError(FString(TEXT("Missing active ")) + Active); return false; }
    const FLDDemoAbilityValues* Values = F.Catalog->FindValues(*Ability, 1);
    if (!Values) { Test.AddError(TEXT("Missing level-1 values")); return false; }
    Out = FLDCombatActiveTerms();
    Out.Target = Ability->Target;
    Out.Values = *Values;
    Out.WindupMs = Ability->WindupMs;
    return true;
}

const FLDDemoEffectDefinition* FindEffect(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
{
    return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; });
}

// The summed bp of every factor Hit takes from Source on Target at NowMs (-1 on an error); Taken lists the K04 marks it takes.
int64 FactorBp(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Source, const FLDCombatBodyRef& Target,
    const FLDCombatHit& Hit, int64 NowMs, TArray<FLDCombatSetupMark>* Taken = nullptr)
{
    TArray<FLDDamageFactor> Factors;
    TArray<FLDCombatSetupMark> Marks;
    FString Error;
    if (!FAccess::HitFactors(*F.Driver, F.Body(Source), F.Body(Target), Hit, NowMs, Factors, Marks, Error))
    {
        Test.AddError(TEXT("Hit factors fail: ") + Error);
        return -1;
    }
    if (Taken) { *Taken = Marks; }
    int64 Sum = 0;
    for (const FLDDamageFactor& Factor : Factors) { Sum += Factor.Bp; }
    return Sum;
}
}

#if WITH_DEV_AUTOMATION_TESTS
// ---- #198 H combat event correctness (review R03-R05, R07-R11, S20 teammates, C01 windows). Every case starts from the
// production release, delivery, zone, projectile, basic, burn or workshop entry; nothing hand-builds the event under test.
namespace LDBuildPrimitivesTests
{
// One release of Active by Caster as Combat builds it: its catalog terms compiled with the caster's mods, then the payload.
bool Released(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const TCHAR* Active, FLDCombatActiveTerms& Terms,
    FLDCombatHit& Payload)
{
    FString Error;
    if (!ActiveTerms(Test, F, Active, Terms)) { return false; }
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Active);
    if (!FAccess::Compile(*F.Driver, F.Body(Caster).AttributeProjection, Source, Terms, Error)
        || !FAccess::BuildPayload(*F.Driver, F.Body(Caster), Source, Terms, F.Foot(Caster), Payload, Error))
    {
        Test.AddError(FString::Printf(TEXT("Release of %s: %s"), Active, *Error));
        return false;
    }
    return true;
}

// The standard unit delivery of a released payload onto Target.
bool DeliverOnUnit(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const FLDCombatActiveTerms& Terms,
    const FLDCombatHit& Payload, const FLDCombatBodyRef& Target)
{
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.TargetBody = Target;
    FString Error;
    if (!FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload, Target, F.Foot(Target),
        F.Foot(Caster), F.Mode->GetAuthorityNowMs(), Error))
    {
        Test.AddError(TEXT("Unit delivery: ") + Error);
        return false;
    }
    return true;
}

// One landed primary basic of Holder on Target through LandBasic.
bool Basic(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, const FLDCombatBodyRef& Target)
{
    FString Error;
    if (!FAccess::LandBasic(*F.Driver, F.Actor(Holder), F.Body(Holder), BasicAt(Target, 1), Error))
    {
        Test.AddError(TEXT("Basic: ") + Error);
        return false;
    }
    return true;
}

bool Drain(FAutomationTestBase& Test, FFixture& F)
{
    FString Error;
    if (!FAccess::ApplyPendingHits(*F.Driver, F.Mode->GetAuthorityNowMs(), Error)) { Test.AddError(TEXT("Effects: ") + Error); return false; }
    return true;
}

// The one queued hit taken out and applied alone, leaving what it queued.
bool ApplyFirst(FAutomationTestBase& Test, FFixture& F)
{
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    if (Pending.IsEmpty()) { Test.AddError(TEXT("No queued hit")); return false; }
    const FLDCombatHit First = Pending[0];
    Pending.Reset();
    FString Error;
    if (!F.Apply(First, Error)) { Test.AddError(TEXT("Hit: ") + Error); return false; }
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventAttributeMarginalTest, "Lockdown.Rules.Combat.Events.AttributeMarginal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventAttributeMarginalTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    for (const uint8 Level : {uint8(3), uint8(6), uint8(10), uint8(16)})
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        constexpr int64 HP = 10000000;
        const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, HP);
        const FLDAttributeProjectionResult TargetStats = LDAttributeProjection::Project(FLDAttributeBuildValues(Level, {}), *F.Catalog);
        if (!TestTrue(TEXT("The same-level unallocated target projects"), TargetStats.IsSuccess())) { return false; }
        F.Body(Target).BuildProjection = F.Body(Target).AttributeProjection = TargetStats.Value.GetValue();
        const FLDDemoAbilityDefinition* Ability = nullptr;
        FString Error;
        if (!F.Catalog->FindAbility(TEXT("craft_q_directional"), Ability, Error) || !Ability)
        { AddError(TEXT("S06 lookup: ") + Error); return false; }
        const FLDDemoAbilityValues* Values = F.Catalog->FindValues(*Ability, Level);
        if (!TestNotNull(TEXT("S06 has level-grown values"), Values)) { return false; }
        // Variant n trades n brain points for n strength points.
        int64 SkillLoss[3] = {}, BasicLoss[3] = {};
        for (int32 Variant = 0; Variant < 3; ++Variant)
        {
            const int32 Budget = 3 * Level;
            TArray<FLDStatPointsValue> Points = {FLDStatPointsValue(TEXT("stat_brains"), Budget - Variant)};
            if (Variant) { Points.Emplace(TEXT("stat_strength"), Variant); }
            const FLDAttributeProjectionResult Projected = LDAttributeProjection::Project(
                FLDAttributeBuildValues(Level, MoveTemp(Points)), *F.Catalog);
            if (!TestTrue(TEXT("Equal-budget source attributes project"), Projected.IsSuccess())) { return false; }
            FLDBodyCombatState& Body = F.Body(Caster);
            Body.BuildProjection = Body.AttributeProjection = Projected.Value.GetValue();
            FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId).Build.Level = Level;
            const FLDProjectedAttributes Stats = Body.AttributeProjection.Final;
            FLDCombatActiveTerms Terms;
            Terms.Target = Ability->Target;
            Terms.Values = *Values;
            Terms.WindupMs = Ability->WindupMs;
            const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
            FLDCombatHit Payload;
            if (!FAccess::Compile(*F.Driver, Body.AttributeProjection, Source, Terms, Error)
                || !FAccess::BuildPayload(*F.Driver, Body, Source, Terms, F.Foot(Caster), Payload, Error))
            { AddError(TEXT("S06 release: ") + Error); return false; }
            Payload.Target = Target;
            F.Body(Target).Resources.HpP2 = HP;
            if (!F.Apply(Payload, Error)) { AddError(TEXT("S06 hit: ") + Error); return false; }
            SkillLoss[Variant] = HP - F.Body(Target).Resources.HpP2;
            F.Body(Target).Resources.HpP2 = HP;
            Body.AttributeProjection.Final.CritChanceBp = 0;
            if (!Basic(*this, F, Caster, Target) || !Drain(*this, F)) { return false; }
            BasicLoss[Variant] = HP - F.Body(Target).Resources.HpP2;
            AddInfo(FString::Printf(TEXT("LD_EVAL_MEASURE attribute_marginal level=%u strength_points=%d ap_p2=%lld ad_p2=%lld crit_bp=%lld haste_p2=%lld s06_hp_loss_p2=%lld noncrit_basic_hp_loss_p2=%lld"),
                uint32(Level), Variant, Stats.APP2, Stats.ADP2, Stats.CritChanceBp, Stats.CooldownHasteP2,
                SkillLoss[Variant], BasicLoss[Variant]));
        }
        // 白板五维线性共鸣: the blank's own share reads each invested point by its own weight (SKILL.BlankScale<Stat>PerPoint),
        // so trading a brain point for a strength point moves this S06 hit by the weights' difference, the same for each
        // point traded (linear, give or take a rounded hundredth), and in the direction of the heavier weight.
        const FLDDemoSlotParameters& Slots = F.Catalog->Get().Parameters.Slots;
        const int64 Step = SkillLoss[0] - SkillLoss[1], NextStep = SkillLoss[1] - SkillLoss[2];
        const int64 Heavier = Slots.BrainsPerPointP2 - Slots.StrengthPerPointP2;
        TestTrue(TEXT("Each brain point traded for a strength point moves this S06 hit by the same step"),
            FMath::Abs(Step - NextStep) <= 1);
        TestTrue(TEXT("The step follows the heavier of the brains and strength weights"),
            Heavier > 0 ? Step > 0 : Heavier < 0 ? Step < 0 : FMath::Abs(Step) <= 1);
        TestTrue(TEXT("Strength points increase a noncritical basic"), BasicLoss[1] > BasicLoss[0] && BasicLoss[2] > BasicLoss[1]);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventDefenseBudgetTest, "Lockdown.Rules.Combat.Events.DefenseBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventDefenseBudgetTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    for (const uint8 Level : {uint8(3), uint8(6), uint8(10), uint8(16)})
    {
        for (const TCHAR* Stat : {TEXT("stat_physique"), TEXT("stat_thick_skin")})
        {
            for (const bool bShield : {false, true})
            {
                FFixture F;
                if (!F.Init(*this)) { return false; }
                const FLDCombatBodyRef Attacker = F.AddBody(), Target = F.AddBody();
                const FLDAttributeProjectionResult Projected = LDAttributeProjection::Project(
                    FLDAttributeBuildValues(Level, {FLDStatPointsValue(Stat, 3 * Level)}), *F.Catalog);
                if (!TestTrue(TEXT("An equal-budget defensive build projects"), Projected.IsSuccess())) { return false; }
                FLDBodyCombatState& Body = F.Body(Target);
                Body.BuildProjection = Body.AttributeProjection = Projected.Value.GetValue();
                Body.Resources.MaxHpP2 = Body.Resources.HpP2 = Projected.Value->Final.MaxHPP2;
                FString Error;
                if (bShield && !FAccess::GrantShield(*F.Driver, Body, 10000, 1000, Error))
                { AddError(TEXT("Shield: ") + Error); return false; }
                int64 TotalLost = 0, TotalAbsorbed = 0, Healed = 0;
                for (int32 HitIndex = 0; HitIndex < 3; ++HitIndex)
                {
                    F.Now(1000 + HitIndex * 100);
                    if (HitIndex == 1)
                    {
                        const int64 Before = Body.Resources.HpP2;
                        // A full body (the shield can stop the first hit) has nothing to heal.
                        if (!FAccess::Heal(*F.Driver, Body, 10000) && Before < Body.Resources.MaxHpP2)
                        { AddError(TEXT("The planned heal failed")); return false; }
                        Healed = Body.Resources.HpP2 - Before;
                    }
                    // 460 HP: the first hit still reaches HP past the 100 HP shield, and the light builds live.
                    FLDCombatHit Hit = FFixture::Hit(Attacker, Target, 46000);
                    const int64 BeforeHP = Body.Resources.HpP2, BeforeShield = Body.Resources.ShieldP2;
                    if (!F.Apply(Hit, Error)) { AddError(TEXT("Defensive hit: ") + Error); return false; }
                    TotalLost += BeforeHP - Body.Resources.HpP2;
                    TotalAbsorbed += BeforeShield - Body.Resources.ShieldP2;
                }
                AddInfo(FString::Printf(TEXT("LD_EVAL_MEASURE defense_budget level=%u stat=%s shield=%d max_hp_p2=%lld resistance_p2=%lld hp_lost_p2=%lld shield_absorbed_p2=%lld healed_p2=%lld hp_end_p2=%lld"),
                    uint32(Level), Stat, bShield, Body.Resources.MaxHpP2, Body.AttributeProjection.Final.ResistP2, TotalLost,
                    TotalAbsorbed, Healed, Body.Resources.HpP2));
                TestTrue(TEXT("The controlled sequence preserves health, uses the shield only when granted, and heals actual HP"),
                    Body.Resources.HpP2 > 0 && TotalLost > 0 && Healed > 0 && (bShield ? TotalAbsorbed == 10000 : TotalAbsorbed == 0));
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventProjectileCounterplayTest, "Lockdown.Rules.Combat.Events.ProjectileCounterplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventProjectileCounterplayTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    TArray<TStrongObjectPtr<UPackage>> RetainedPackages;
    for (const TCHAR* Active : {TEXT("craft_q_directional")})
    {
        for (int32 Case = 0; Case < 3; ++Case)
        {
            FFixture F;
            if (!F.Init(*this, true)) { return false; }
            UPackage* Package = F.World->GetOutermost();
            if (!TestFalse(TEXT("Successive sight worlds never reuse a retained fixture package"),
                RetainedPackages.ContainsByPredicate([Package](const TStrongObjectPtr<UPackage>& Previous)
                    { return Previous.Get() == Package; })))
            { return false; }
            RetainedPackages.Emplace(Package);
            const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody(), Blocker = F.AddBody();
            F.Place(Caster, 0, 0);
            F.Place(Target, 300, 0);
            F.Place(Blocker, Case == 2 ? 150 : 600, Case == 2 ? 0 : 600);
            if (!InstallCards(*this, F, Caster, 1, {})) { return false; }
            FLDCombatActiveTerms Terms;
            FLDCombatHit Payload;
            if (!Released(*this, F, Caster, Active, Terms, Payload)) { return false; }
            FLDCombatAction Action;
            Action.Direction = FVector(1, 0, 0);
            FString Error;
            if (!TestTrue(FString::Printf(TEXT("%s projectile is released: %s"), Active, *Error),
                FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload,
                    FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Caster), 1000, Error))) { return false; }
            if (Case == 1) { F.Place(Target, 300, 200); }
            F.Now(1400);
            if (!TestTrue(FString::Printf(TEXT("%s projectile advances: %s"), Active, *Error),
                FAccess::AdvanceProjectiles(*F.Driver, Error))) { return false; }
            const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
            if (Case == 1)
            {
                TestTrue(TEXT("A lateral move outside the projectile and body radii avoids contact"), Pending.IsEmpty());
            }
            else
            {
                const FLDCombatBodyRef Expected = Case == 2 ? Blocker : Target;
                if (!TestTrue(TEXT("The first body on the line receives the only projectile hit"),
                    Pending.Num() == 1 && Pending[0].Target == Expected)) { return false; }
                if (!Drain(*this, F)) { return false; }
            }
        }
    }
    return true;
}

// C01 (spec §13.3): fixed 1 s windows from its first install; a window settles after every fire fact up to its boundary;
// an uninstall drops the open window and a reinstall keeps the original boundaries.
// ---- Skill-rule base components (B04, B13-B16) on the real basic and release payloads. A "native direct hit" is a
// hostile ability hit of the host active's own release (IsNativeDirectHit); basics never are.
namespace LDBuildPrimitivesTests
{
// One S06 release of Caster as Combat builds it, aimed at Target (its payload applied alone, as a landed hit).
bool SnarkBolt(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const FLDCombatBodyRef& Target,
    FLDCombatHit& Payload)
{
    FLDCombatActiveTerms Terms;
    if (!Released(Test, F, Caster, TEXT("craft_q_directional"), Terms, Payload)) { return false; }
    Payload.Target = Target;
    return Test.TestTrue(TEXT("S06's payload is a native direct hit with its release ledger"),
        IsNativeDirectHit(Payload) && Payload.CastLedger.IsValid());
}

bool Land(FAutomationTestBase& Test, FFixture& F, const FLDCombatHit& Hit)
{
    FString Error;
    if (!F.Apply(Hit, Error)) { Test.AddError(TEXT("Hit: ") + Error); return false; }
    return true;
}
}

// ---- M13-M15: derived host hits of the same release (spec §4 "Hit identity vocabulary").
namespace LDBuildPrimitivesTests
{
// One release of Active by Caster, sent along +X through the real projectile delivery.
bool Throw(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const FLDCombatActiveTerms& Terms,
    const FLDCombatHit& Payload)
{
    FLDCombatAction Action;
    Action.Direction = FVector(1, 0, 0);
    FString Error;
    if (!FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload, FLDCombatBodyRef(),
        FVector::ZeroVector, F.Foot(Caster), F.Mode->GetAuthorityNowMs(), Error))
    {
        Test.AddError(TEXT("Projectile delivery: ") + Error);
        return false;
    }
    return true;
}

bool Fly(FAutomationTestBase& Test, FFixture& F, int64 NowMs)
{
    F.Now(NowMs);
    FString Error;
    if (!FAccess::AdvanceProjectiles(*F.Driver, Error)) { Test.AddError(TEXT("Projectiles: ") + Error); return false; }
    return true;
}
}

// Connectors C13-C16 (docs/systems/COMBAT_AND_GROWTH.md): learned-active cooldown tracks of a fixture contender.
namespace LDBuildPrimitivesTests
{
FLDCombatTrack& TrackOf(FFixture& F, const FLDCombatBodyRef& Ref, const TCHAR* Active, int64 ReadyAtMs)
{
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId);
    FLDCombatTrack* Track = Record.Tracks.FindByPredicate([Active](const FLDCombatTrack& Row) { return Row.DefinitionId == FName(Active); });
    if (!Track)
    {
        Track = &Record.Tracks.AddDefaulted_GetRef();
        Track->IssuedCooldownId = FGuid::NewGuid();
        Track->Kind = ELDCombatSourceKind::Learned;
        Track->DefinitionId = FName(Active);
    }
    Track->ReadyAtMs = ReadyAtMs;
    return *Track;
}
}

// ---- Mods M16-M20 (docs/systems/COMBAT_AND_GROWTH.md): real releases of a fixture contender's learned active.
namespace LDBuildPrimitivesTests
{
// One real ReleaseAbility of Active on Q, with the body's installed projection as its record's build, from a bar of
// StartMomentumP2.
bool ReleaseOnQ(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Ref, const TCHAR* Active,
    int64 StartMomentumP2 = 10000)
{
    FLDBodyCombatState& Body = F.Body(Ref);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(Active), ELDCombatEntry::Q});
    TrackOf(F, Ref, Active, 0);
    Body.Resources.MomentumP2 = StartMomentumP2;
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Entry = ELDCombatEntry::Q;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, Active);
    Action.Direction = FVector::ForwardVector;
    ELDCombatReject Reject = ELDCombatReject::None;
    FString Error;
    if (!FAccess::ReleaseAbility(*F.Driver, F.Actor(Ref), Body, Action, Reject, Error) || Reject != ELDCombatReject::None)
    {
        Test.AddError(FString::Printf(TEXT("Release of %s: reject %d: %s"), Active, int32(Reject), *Error));
        return false;
    }
    return true;
}

// The planar displacement of the body's running forced move (its dash root motion), if any.
bool PushOf(FFixture& F, const FLDCombatBodyRef& Ref, FVector& Out)
{
    auto* Movement = Cast<ULDCharacterMovementComponent>(F.Actor(Ref).GetCharacterMovement());
    const TSharedPtr<FRootMotionSource> Source = Movement ? Movement->GetRootMotionSource(FName(TEXT("LDDemoDash"))) : nullptr;
    if (!Source.IsValid()) { return false; }
    const FRootMotionSource_ConstantForce& Force = static_cast<const FRootMotionSource_ConstantForce&>(*Source);
    Out = Force.Force * double(Force.Duration);
    return true;
}

double CmOf(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : -1.; }

const FLDCombatHit* PendingOn(FFixture& F, const FLDCombatBodyRef& Target)
{
    return FAccess::PendingHits(*F.Driver).FindByPredicate([&Target](const FLDCombatHit& Row) { return Row.Target == Target; });
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRestAbilityCooldownTest, "Lockdown.Rules.DemoRest.AbilityCooldown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDRestAbilityCooldownTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Caster);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
    const TCHAR* Active = TEXT("craft_q_directional");
    int64 FieldCooldownMs = 0;
    for (const bool bRest : {false, true})
    {
        const int64 NowMs = bRest ? 20000 : 1000;
        F.Now(NowMs);
        Body.IsolationGroup = bRest ? ALDGameMode::RestIsolationGroup() : FGuid();
        if (!ReleaseOnQ(*this, F, Caster, Active)) { return false; }
        const FLDCombatEntryView View = FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::Q, NowMs);
        TestEqual(TEXT("The next cooldown preview matches what the release issued"), View.NextCooldownMs, View.CooldownMs);
        TestEqual(TEXT("The active is ready at the new cooldown deadline"), View.ReadyAtMs, NowMs + View.CooldownMs);
        if (!bRest) { FieldCooldownMs = View.CooldownMs; }
        else { TestEqual(TEXT("Rest issues one fifth of the field cooldown"), View.CooldownMs, FieldCooldownMs / 5); }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDShieldReleaseSnapshotTest, "Lockdown.Rules.Combat.Cards.ShieldReleaseSnapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDShieldReleaseSnapshotTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    for (const TCHAR* Card : {TEXT("build_burn_guard"), TEXT("build_shield_strike")})
    for (const bool bInstalledAtRelease : {false, true})
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const FLDCombatBodyRef Holder=F.AddBody(), Target=F.AddBody();
        const TArray<FCard> Cards={{Card, ELDCardTargetKind::Skill, FName(TEXT("craft_q_directional"))}};
        if (!InstallCards(*this,F,Holder,6,bInstalledAtRelease ? Cards : TArray<FCard>{})) { return false; }
        F.Now(1000);
        if (!ReleaseOnQ(*this,F,Holder,TEXT("craft_q_directional"),10000)) { return false; }
        const auto& Flights=FAccess::Projectiles(*F.Driver);
        if (!TestTrue(TEXT("A real release creates a flight"),!Flights.IsEmpty() && Flights[0].Payload.CastLedger.IsValid()))
        { return false; }
        const TSharedPtr<FLDCombatCastLedger> Ledger=Flights[0].Payload.CastLedger;
        if (!InstallCards(*this,F,Holder,6,bInstalledAtRelease ? TArray<FCard>{} : Cards)) { return false; }
        auto& Body=F.Body(Holder);
        const FGuid Layer=FGuid::NewGuid();
        Body.Shield=FLDCombatShield{Layer,FGuid::NewGuid(),10000};
        Body.Resources.ShieldP2=10000;
        FLDCombatHit Hit=FFixture::Hit(Holder,Target,10000);
        Hit.Source=SourceOf(ELDCombatSourceKind::Learned,TEXT("craft_q_directional"));
        Hit.bDirectAbilityDamage=true;
        Hit.CastLedger=Ledger;
        FString Error;
        if (!TestTrue(TEXT("The flight's hit commits: ")+Error,F.Apply(Hit,Error) && F.Flush(Error))) { return false; }
        const bool bGuard=FCString::Strcmp(Card,TEXT("build_burn_guard"))==0;
        TestEqual(TEXT("Only a shield rider installed at release adds damage"),F.Body(Target).Resources.HpP2,
            int64(bInstalledAtRelease && !bGuard ? 87500 : 90000));
        TestEqual(TEXT("Only the released shield card changes the live shield"),Body.Resources.ShieldP2,
            int64(bInstalledAtRelease && bGuard ? 16000 : 10000));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLeechReleaseSnapshotTest, "Lockdown.Rules.Combat.Cards.LeechReleaseSnapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLeechReleaseSnapshotTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    for (const bool bInstalledAtRelease : {false,true})
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const auto Holder=F.AddBody(), Target=F.AddBody();
        const TArray<FCard> Cards={{TEXT("build_leech"),ELDCardTargetKind::Skill,FName(TEXT("craft_q_directional"))}};
        if (!InstallCards(*this,F,Holder,6,bInstalledAtRelease ? Cards : TArray<FCard>{})) { return false; }
        F.Now(1000);
        if (!ReleaseOnQ(*this,F,Holder,TEXT("craft_q_directional"))) { return false; }
        const auto& Flights=FAccess::Projectiles(*F.Driver);
        if (!TestTrue(TEXT("A real release creates a flight"),!Flights.IsEmpty() && Flights[0].Payload.CastLedger.IsValid()))
        { return false; }
        const auto Ledger=Flights[0].Payload.CastLedger;
        if (!InstallCards(*this,F,Holder,6,bInstalledAtRelease ? TArray<FCard>{} : Cards)) { return false; }
        F.Body(Holder).Resources.HpP2=50000;
        for (int32 Index=0;Index<2;++Index)
        {
            FLDCombatHit Hit=FFixture::Hit(Holder,Target,10000);
            Hit.Source=SourceOf(ELDCombatSourceKind::Learned,TEXT("craft_q_directional"));
            Hit.bDirectAbilityDamage=true;
            Hit.CastLedger=Ledger;
            FString Error;
            if (!TestTrue(TEXT("The flight hit commits: ")+Error,F.Apply(Hit,Error) && F.Flush(Error))) { return false; }
        }
        TestEqual(TEXT("Each hit uses the leech installed at release"),F.Body(Holder).Resources.HpP2,
            int64(bInstalledAtRelease ? 57000 : 50000));
    }
    for (const TCHAR* Card : {TEXT("card_next_up"), TEXT("build_let_fly"), TEXT("card_setup_line")})
    for (const bool bInstalledAtRelease : {false,true})
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const auto Holder=F.AddBody(), Target=F.AddBody();
        const TArray<FCard> Cards={{Card,ELDCardTargetKind::Skill,FName(TEXT("craft_q_directional"))}};
        if (!InstallCards(*this,F,Holder,6,bInstalledAtRelease ? Cards : TArray<FCard>{})) { return false; }
        F.Now(1000);
        if (!ReleaseOnQ(*this,F,Holder,TEXT("craft_q_directional"))) { return false; }
        const auto& Flights=FAccess::Projectiles(*F.Driver);
        if (!TestTrue(TEXT("A real release creates a flight"),!Flights.IsEmpty() && Flights[0].Payload.CastLedger.IsValid()))
        { return false; }
        const auto Ledger=Flights[0].Payload.CastLedger;
        if (!InstallCards(*this,F,Holder,6,bInstalledAtRelease ? TArray<FCard>{} : Cards)) { return false; }
        FLDCombatTrack& OtherTrack=TrackOf(F,Holder,TEXT("craft_w_ground"),20000);
        auto& Bleed=F.Body(Target).StaggerBleeds.AddDefaulted_GetRef();
        Bleed.RemainingP2=24000; Bleed.TicksLeft=4; Bleed.IntervalMs=500;
        FLDCombatHit Hit=FFixture::Hit(Holder,Target,10000);
        Hit.Source=SourceOf(ELDCombatSourceKind::Learned,TEXT("craft_q_directional"));
        Hit.bDirectAbilityDamage=true;
        Hit.CastLedger=Ledger;
        Hit.FlightDistanceCm=500.;
        FString Error;
        if (!TestTrue(TEXT("The flight hit commits: ")+Error,F.Apply(Hit,Error))) { return false; }
        if (FCString::Strcmp(Card,TEXT("card_next_up"))==0)
        {
            TestEqual(TEXT("Cooldown reduction uses the card at release"),
                OtherTrack.ReadyAtMs, int64(bInstalledAtRelease ? 19000 : 20000));
        }
        else if (FCString::Strcmp(Card,TEXT("build_let_fly"))==0)
        {
            TestEqual(TEXT("Flight damage uses the card at release"),F.Body(Target).Resources.HpP2,
                int64(bInstalledAtRelease ? 87000 : 90000));
            FAccess::PendingHits(*F.Driver).Reset();
            FLDCombatKnockbackImpact Impact;
            Impact.EffectId=Hit.EffectId;
            Impact.Holder=Holder;
            Impact.CreditOwner=Holder.Victim.EntityId;
            Impact.PushSource=Hit.Source;
            Impact.Push=MakeShared<const FLDCombatHit>(Hit);
            if (!TestTrue(TEXT("The pushed body collision settles: ")+Error,
                FAccess::FlightCrash(*F.Driver,Impact,Target,500.,Error))) { return false; }
            TestEqual(TEXT("Collision damage uses the card at release"),FAccess::PendingHits(*F.Driver).Num(),
                bInstalledAtRelease ? 1 : 0);
        }
        else if (FCString::Strcmp(Card,TEXT("card_setup_line"))==0)
        {
            TestEqual(TEXT("The setup mark uses the card at release"),F.Body(Holder).SetupMarks.Num(),bInstalledAtRelease ? 1 : 0);
        }
        else
        {
            TestEqual(TEXT("Bleed settlement uses the card at release"),
                FAccess::PendingHits(*F.Driver).ContainsByPredicate([&Target](const FLDCombatHit& Row)
                    { return Row.bStatusSettle && Row.Target==Target; }),bInstalledAtRelease);
        }
    }
    return true;
}

// ---- Connectors C17-C21 (docs/systems/COMBAT_AND_GROWTH.md): the production dash completion, shield, release and
// native-hit entries of a fixture contender's installed build.
namespace LDBuildPrimitivesTests
{

void StartDash(FFixture& F, const FLDCombatBodyRef& Ref, int64 EndMs)
{
    FLDCombatVoluntaryDash& Dash = F.Body(Ref).VoluntaryDash.Emplace();
    Dash.EffectId = FGuid::NewGuid();
    Dash.Source = SourceOf(ELDCombatSourceKind::Innate, TEXT("innate_dash"));
    Dash.StartFootCm = F.Foot(Ref);
    Dash.EndMs = EndMs;
}
}

// C22: a host release's first native direct hit calls the holder's newest unmoved zone to the struck enemy (once per
// release, once per zone life, shared with C17); with C21 on the same host the called zone detonates on that same hit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMonsterDeliveryTest,"Lockdown.Rules.DemoCamp.SkillDelivery",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMonsterDeliveryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;if(!F.Init(*this,true)){return false;}FString Error;
    const auto Source=F.AddBody(ELDVictimKind::CampMember);
    const auto Target=F.AddBody();
    F.Place(Source,0,0);F.Place(Target,300,0);
    auto& SourceBody=F.Body(Source);SourceBody.MonsterId=TEXT("monster_client");
    SourceBody.AttributeProjection.Final.ADP2=9000;SourceBody.MonsterAttackCount=2;
    auto& Record=FAccess::Records(*F.Driver).Add(Source.Victim.EntityId);
    Record.Kind=ELDVictimKind::CampMember;Record.Entity=Source.Victim.EntityId;Record.MonsterId=SourceBody.MonsterId;
    Record.MonsterLives.Add(1,SourceBody.MonsterId);
    const FLDDemoMonsterDefinition* Definition=nullptr;
    if(!F.Catalog->FindMonster(TEXT("monster_client"),Definition,Error)){AddError(Error);return false;}
    FLDCombatAction Action;Action.Token=41;Action.bMonsterSpecial=true;Action.StartedAtMs=1000;Action.ReleaseAtMs=2000;
    SourceBody.Action=Action;
    const auto Areas=LDMonsterRules::Areas(Definition->Skill,0,F.Foot(Source),F.Foot(Target));
    auto& Strikes=FAccess::MonsterStrikes(*F.Driver);
    for(const auto& Area:Areas)
    {
        FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
        S.Payload.SourceBody=Source;S.Payload.SourceEntity=Source.Victim.EntityId;Strikes.Add(S);
    }
    TArray<FLDObservedProjectileFact> Warnings;
    auto OriginalStrikes=MoveTemp(Strikes);
    for(const auto& M:F.Catalog->Get().Monsters)
    {
        if(M.Tier==ELDDemoCampTier::Boss || M.Skill.Pattern==ELDMonsterPattern::Enrage){continue;}
        Strikes.Reset();
        for(const auto& Area:LDMonsterRules::Areas(M.Skill,6,F.Foot(Source),F.Foot(Target)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Source;S.Payload.SourceEntity=Source.Victim.EntityId;Strikes.Add(S);
        }
        if(!F.Driver->ReadObservedProjectiles(Warnings,Error)){AddError(Error);return false;}
        for(const auto& Fact:Warnings)
        {
            FLDObservedProjectileView V;V.Handle=FGuid::NewGuid();V.PositionCm=Fact.PositionCm;V.Look=Fact.Look;
            V.RadiusCm=Fact.RadiusCm;V.AngleDegrees=Fact.AngleDegrees;V.LengthCm=Fact.LengthCm;V.WarningRemainingMs=Fact.WarningRemainingMs;
            if(!TestTrue(*M.Id,LDObservation::ValidateProjectile(V,Error))){AddError(Error);return false;}
            if(Fact.Look==ELDObservedProjectileLook::LineWarning)
            {TestEqual(TEXT("A line authorizes at the caster origin, even when its midpoint is occluded"),Fact.PositionCm,F.Foot(Source));}
        }
    }
    Strikes=MoveTemp(OriginalStrikes);Warnings.Reset();
    TestTrue(TEXT("Pending monster warnings publish on the existing effect channel"),F.Driver->ReadObservedProjectiles(Warnings,Error));
    TestEqual(TEXT("Both delayed warning areas are published"),Warnings.Num(),Areas.Num());
    for(const auto& Fact:Warnings)
    {
        FLDObservedProjectileView View;View.Handle=FGuid::NewGuid();View.PositionCm=Fact.PositionCm;View.Look=Fact.Look;
        View.RadiusCm=Fact.RadiusCm;View.InnerRadiusCm=Fact.InnerRadiusCm;View.AngleDegrees=Fact.AngleDegrees;View.LengthCm=Fact.LengthCm;
        View.WarningRemainingMs=Fact.WarningRemainingMs;
        TestTrue(TEXT("A monster telegraph satisfies the actual observation wire contract"),LDObservation::ValidateProjectile(View,Error));
    }
    const int64 Before=F.Body(Target).Resources.HpP2;
    TestTrue(TEXT("An unexpired warning cannot hurt"),FAccess::MonsterStep(*F.Driver,1999,Error)&&F.Flush(Error));
    TestEqual(TEXT("No damage before release"),F.Body(Target).Resources.HpP2,Before);
    F.Now(2000);F.Place(Target,300,300);ELDCombatReject Reject;
    if(!TestTrue(TEXT("Real monster release accepts its approved pattern"),FAccess::MonsterRelease(*F.Driver,F.Actor(Source),SourceBody,Action,Reject,Error))){AddError(Error);return false;}
    TestEqual(TEXT("Successful special wraps its shared attack loop"),SourceBody.MonsterAttackCount,0);
    TestTrue(TEXT("First pulse uses the locked warning location"),FAccess::MonsterStep(*F.Driver,2000,Error)&&F.Flush(Error));
    TestEqual(TEXT("Moving out of the warned circle avoids damage"),F.Body(Target).Resources.HpP2,Before);
    F.Place(Target,300,0);
    // The caster dies, then its camp changes species. The released pulse retains the old life and definition.
    FAccess::Bodies(*F.Driver).Remove(&F.Actor(Source));
    Record.MonsterId=TEXT("monster_advisor");Record.MonsterLives.Add(2,Record.MonsterId);
    F.Now(2800);
    if(!TestTrue(TEXT("Released second pulse survives caster death"),FAccess::MonsterStep(*F.Driver,2800,Error)&&F.Flush(Error))){AddError(Error);return false;}
    TestEqual(TEXT("Exactly one 1.0 AD pulse lands through Combat"),F.Body(Target).Resources.HpP2,Before-int64(9000));
    TestTrue(TEXT("Damage attribution keeps the releasing species after a refresh"),
        !F.Body(Target).DamageLog.IsEmpty()&&F.Body(Target).DamageLog.Last().Line.MonsterId==FName(TEXT("monster_client")));
    const int64 After=F.Body(Target).Resources.HpP2;
    TestTrue(TEXT("Revisiting the same authority deadline is idempotent"),FAccess::MonsterStep(*F.Driver,2800,Error)&&F.Flush(Error));
    TestEqual(TEXT("No duplicate delayed damage"),F.Body(Target).Resources.HpP2,After);
    FLDMonsterStrike Cancelled;Cancelled.Key=FGuid::NewGuid();Cancelled.Payload.SourceBody=Source;
    Cancelled.Payload.SourceEntity=Source.Victim.EntityId;Cancelled.AtMs=3000;Cancelled.Token=99;Strikes.Add(Cancelled);
    TestTrue(TEXT("An unreleased warning of a retired life is discarded"),FAccess::MonsterStep(*F.Driver,3000,Error)&&Strikes.IsEmpty());
    {
        FFixture Charge;if(!Charge.Init(*this,true)){return false;}
        const auto Runner=Charge.AddBody(ELDVictimKind::CampMember), Victim=Charge.AddBody();
        const auto Peer=Charge.AddBody(ELDVictimKind::CampMember);
        Charge.Place(Runner,0,0);Charge.Place(Victim,300,0);Charge.Place(Peer,120,0);
        auto& RunnerBody=Charge.Body(Runner);RunnerBody.MonsterId=TEXT("monster_courier");
        RunnerBody.AttributeProjection.Final.ADP2=1000;
        if(!Charge.Catalog->FindMonster(TEXT("monster_courier"),Definition,Error)){AddError(Error);return false;}
        const FVector Origin=Charge.Foot(Runner);
        Action.Direction=FVector(1,0,0);RunnerBody.Action=Action;
        for(const auto& Area:LDMonsterRules::Areas(Definition->Skill,0,Origin,Charge.Foot(Victim)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Runner;S.Payload.SourceEntity=Runner.Victim.EntityId;
            FAccess::MonsterStrikes(*Charge.Driver).Add(S);
        }
        Charge.Now(2000);
        if(!FAccess::MonsterRelease(*Charge.Driver,Charge.Actor(Runner),RunnerBody,Action,Reject,Error)
            || Reject!=ELDCombatReject::None || !RunnerBody.DashContact){AddError(TEXT("Courier release: ")+Error);return false;}
        const int64 VictimHp=Charge.Body(Victim).Resources.HpP2, PeerHp=Charge.Body(Peer).Resources.HpP2;
        TestTrue(TEXT("Releasing a charge cannot instantly hit the full warned line"),
            FAccess::MonsterStep(*Charge.Driver,2000,Error)&&Charge.Flush(Error));
        TestEqual(TEXT("A distant target is untouched at release"),Charge.Body(Victim).Resources.HpP2,VictimHp);
        const auto Motion=[&](double From,double To,int64 Start,int64 End)
        {
            auto Batch=MakeShared<FLDNativeMotionBatch>();Batch->Body=Runner;
            Batch->Step.StartServerSeconds=double(Start)/1000.;Batch->Step.EndServerSeconds=double(End)/1000.;
            Batch->StartFootCm=Origin+FVector(From,0,0);Batch->EndFootCm=Origin+FVector(To,0,0);
            auto& Move=Batch->Records.AddDefaulted_GetRef();Move.Kind=ELDNativeMotionRecordKind::Movement;
            Move.FromFootCm=Batch->StartFootCm;Move.ToFootCm=Batch->EndFootCm;
            Move.StartServerSeconds=Batch->Step.StartServerSeconds;Move.EndServerSeconds=Batch->Step.EndServerSeconds;
            FAccess::CaptureSkillMotion(*Charge.Driver,Batch);
            for(const auto TargetRef:{Victim,Peer})
            {
                auto Still=MakeShared<FLDNativeMotionBatch>();Still->Body=TargetRef;Still->Step=Batch->Step;
                Still->StartFootCm=Still->EndFootCm=Charge.Foot(TargetRef);
                FAccess::CaptureSkillMotion(*Charge.Driver,Still);
            }
            Charge.Now(End);
            return FAccess::ResolveDashContacts(*Charge.Driver,End,Error)&&Charge.Flush(Error);
        };
        TestTrue(TEXT("A terrain-clipped short prefix does not reach the distant target"),Motion(0,100,2000,2200));
        TestEqual(TEXT("No damage beyond the traveled prefix"),Charge.Body(Victim).Resources.HpP2,VictimHp);
        TestTrue(TEXT("A later real swept contact lands"),Motion(100,400,2200,2800));
        TestEqual(TEXT("The courier's native contact delivers one 1.5 AD package"),Charge.Body(Victim).Resources.HpP2,VictimHp-int64(1500));
        TestEqual(TEXT("The same charge cannot damage another camp member"),Charge.Body(Peer).Resources.HpP2,PeerHp);
        TestTrue(TEXT("Repeated native contact is deduplicated per body life"),Motion(100,400,2200,2800));
        TestEqual(TEXT("No duplicate contact damage"),Charge.Body(Victim).Resources.HpP2,VictimHp-int64(1500));
    }
    {
        FFixture Shot;if(!Shot.Init(*this,true)){return false;}
        const auto Agent=Shot.AddBody(ELDVictimKind::CampMember), Peer=Shot.AddBody(ELDVictimKind::CampMember), Victim=Shot.AddBody();
        Shot.Place(Agent,0,0);Shot.Place(Peer,120,0);Shot.Place(Victim,300,0);
        auto& AgentBody=Shot.Body(Agent);AgentBody.MonsterId=TEXT("monster_agent");AgentBody.AttributeProjection.Final.ADP2=3600;
        if(!Shot.Catalog->FindMonster(TEXT("monster_agent"),Definition,Error)){AddError(Error);return false;}
        AgentBody.Action=Action;
        for(const auto& Area:LDMonsterRules::Areas(Definition->Skill,0,Shot.Foot(Agent),Shot.Foot(Victim)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Agent;S.Payload.SourceEntity=Agent.Victim.EntityId;FAccess::MonsterStrikes(*Shot.Driver).Add(S);
        }
        Shot.Now(2000);
        if(!FAccess::MonsterRelease(*Shot.Driver,Shot.Actor(Agent),AgentBody,Action,Reject,Error)
            || Reject!=ELDCombatReject::None || !FAccess::MonsterStep(*Shot.Driver,2000,Error)){AddError(Error);return false;}
        const int64 PeerHp=Shot.Body(Peer).Resources.HpP2, VictimHp=Shot.Body(Victim).Resources.HpP2;
        Shot.Now(2500);
        if(!FAccess::AdvanceProjectiles(*Shot.Driver,Error)||!Shot.Flush(Error)){AddError(Error);return false;}
        TestEqual(TEXT("A camp projectile passes its peer without causing damage"),Shot.Body(Peer).Resources.HpP2,PeerHp);
        TestEqual(TEXT("The existing projectile path delivers the approved 1.5 AD to a contender"),Shot.Body(Victim).Resources.HpP2,VictimHp-int64(5400));
    }
    {
        FFixture Sweep;if(!Sweep.Init(*this,true)){return false;}
        const auto Auditor=Sweep.AddBody(ELDVictimKind::CampMember), Victim=Sweep.AddBody();
        Sweep.Place(Auditor,0,0);Sweep.Place(Victim,300,0);
        auto& AuditorBody=Sweep.Body(Auditor);AuditorBody.MonsterId=TEXT("monster_auditor");AuditorBody.AttributeProjection.Final.ADP2=9000;
        Sweep.Body(Victim).AttributeProjection.Final.ResistP2=0;
        if(!Sweep.Catalog->FindMonster(TEXT("monster_auditor"),Definition,Error)){AddError(Error);return false;}
        AuditorBody.Action=Action;
        for(const auto& Area:LDMonsterRules::Areas(Definition->Skill,0,Sweep.Foot(Auditor),Sweep.Foot(Victim)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Auditor;S.Payload.SourceEntity=Auditor.Victim.EntityId;FAccess::MonsterStrikes(*Sweep.Driver).Add(S);
        }
        Sweep.Now(2000);
        if(!FAccess::MonsterRelease(*Sweep.Driver,Sweep.Actor(Auditor),AuditorBody,Action,Reject,Error)
            || Reject!=ELDCombatReject::None){AddError(Error);return false;}
        const int64 Hp=Sweep.Body(Victim).Resources.HpP2;Sweep.Now(2500);
        if(!FAccess::MonsterStep(*Sweep.Driver,2500,Error)||!Sweep.Flush(Error)){AddError(Error);return false;}
        TestEqual(TEXT("The auditor's middle sweep deals its package"),Sweep.Body(Victim).Resources.HpP2,Hp-int64(6750));
    }
    return true;
}

// ---- Release riders (a build card's momentum gain) on Combat; a rider refunds inside the cast's refund cap ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillRankRidersTest, "Lockdown.Rules.Combat.SkillRank.Riders",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillRankRidersTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, 10000000);
    FLDCombatHit Payload;
    if (!SnarkBolt(*this, F, Holder, Target, Payload)) { return false; }
    // A build card's rider on this release: 10 momentum per body, inside a cap that leaves room for two.
    FLDDemoEffectDefinition Gain;
    Gain.Opcode = uint8(ELDDemoEffectOp::MomentumGain);
    Gain.BaseP2 = 1000;
    Payload.CastLedger->Riders = {Gain};
    Payload.CastLedger->RefundCapP2 = 2000;
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = 0;
    if (!Land(*this, F, Payload)) { return false; }
    const int64 Hit = F.Catalog->Get().Parameters.Momentum.SkillHitP2;
    TestEqual(TEXT("The rider grants its momentum beside the skill hit"), Body.Resources.MomentumP2, 1000 + Hit);
    FLDCombatHit Again = Payload;
    Again.HitId = FGuid::NewGuid();
    if (!Land(*this, F, Again)) { return false; }
    TestEqual(TEXT("Another hit of the release on the same body grants neither the rider (once per release and body) nor the skill hit"),
        Body.Resources.MomentumP2, 1000 + Hit);
    return true;
}


// ---- Spec §7 P2 cards: one rule test per card (Lockdown.Rules.Combat.Cards.<code>). Each installs two copies of the card
// on its form's place in a real Combat director, checks the projection takes them and Combat collects each copy as its own
// effect under the card's factor key (copies stack), then checks the card's own compiled or committed result where Combat
// exposes it without a match (terms, projection, a committed hit).
namespace LDBuildPrimitivesTests
{
const TCHAR* const CardHost = TEXT("craft_q_targeted");

struct FCardRule
{
    const TCHAR* Id = nullptr;
    ELDDemoEffectOp Op = ELDDemoEffectOp::Damage;
    ELDCardTargetKind Target = ELDCardTargetKind::Body;
    ELDDemoElement Element = ELDDemoElement::None;
};

// Installs Copies copies of Rule on Holder at level 6 and checks the projection and the collected effects.
bool InstallRule(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, const FCardRule& Rule, int32 Copies)
{
    TArray<FCard> Rows;
    for (int32 Index = 0; Index < Copies; ++Index)
    {
        Rows.Add({Rule.Id, Rule.Target, Rule.Target == ELDCardTargetKind::Skill ? FName(CardHost) : NAME_None, Rule.Element});
    }
    if (!InstallCards(Test, F, Holder, 6, Rows)) { return false; }
    TArray<FLDPassiveEffectRef> Refs;
    FString Error;
    if (!Test.TestTrue(FString::Printf(TEXT("%s: Combat collects its effects (%s)"), Rule.Id, *Error),
        FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, Rule.Op, Refs, Error)))
    {
        return false;
    }
    TSet<uint16> Serials;
    for (const FLDPassiveEffectRef& Ref : Refs) { Serials.Add(Ref.Serial); }
    return Test.TestTrue(FString::Printf(TEXT("%s: each of %d copies is its own effect under the card's factor key, on its place"), Rule.Id, Copies),
        Refs.Num() == Copies && Serials.Num() == Copies && Algo::AllOf(Refs, [&Rule](const FLDPassiveEffectRef& Ref)
        {
            return Ref.Key == FName(Rule.Id) && Ref.Source.Kind == ELDCombatSourceKind::Card && Ref.Source.DefinitionId == FName(Rule.Id)
                && Ref.TargetKind == Rule.Target && (Rule.Target != ELDCardTargetKind::Skill || Ref.Active == FName(CardHost));
        }));
}

// The host skill's terms compiled with Holder's cards.
bool HostTerms(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, FLDCombatActiveTerms& Out)
{
    FString Error;
    if (!ActiveTerms(Test, F, CardHost, Out)) { return false; }
    return Test.TestTrue(TEXT("The host skill compiles: ") + Error,
        FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection, SourceOf(ELDCombatSourceKind::Learned, CardHost), Out, Error));
}

// The installed rule plus Check(F, Holder) on one copy and on two.
bool RunCardRule(FAutomationTestBase& Test, const FCardRule& Rule,
    TFunction<bool(FFixture&, const FLDCombatBodyRef&, int32)> Check = nullptr)
{
    bool bGood = true;
    for (const int32 Copies : {1, 2})
    {
        FFixture F;
        if (!F.Init(Test)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody();
        if (!InstallRule(Test, F, Holder, Rule, Copies)) { return false; }
        if (Check) { bGood &= Check(F, Holder, Copies); }
    }
    return bGood;
}
}

// The basic attack's cards (installed on the body).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA01Test, "Lockdown.Rules.Combat.Cards.A01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_third_breath"), ELDDemoEffectOp::ComboMomentum, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA04Test, "Lockdown.Rules.Combat.Cards.A04",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA04Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_third_shove"), ELDDemoEffectOp::ComboKnockback, ELDCardTargetKind::Body});
}
// The server's hit budget (not a game rule): an ordinary step resolves every queued hit; a flood resolves TechHitsPerStep
// per step, the rest waiting, and never keeps more than TechPendingHitsCap queued.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatHitBudgetTest, "Lockdown.Rules.Combat.Events.HitBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatHitBudgetTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef From = F.AddBody(), To = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const auto Queue = [&](int32 Count)
    {
        for (int32 Index = 0; Index < Count; ++Index)
        {
            FLDCombatHit Hit = FFixture::Hit(From, To, 100);
            Hit.HitId = FGuid::NewGuid();
            Pending.Add(MoveTemp(Hit));
        }
    };
    Queue(10);
    if (!Drain(*this, F)) { return false; }
    bool bGood = TestEqual(TEXT("An ordinary step resolves all its hits"), Pending.Num(), 0);
    constexpr int32 Flood = ALDCombatDirector::TechPendingHitsCap + ALDCombatDirector::TechHitsPerStep + 500;
    Queue(Flood);
    AddExpectedError(TEXT("LD_CHAIN_GUARD reason=Overflow"), EAutomationExpectedErrorFlags::Contains, 1);
    if (!Drain(*this, F)) { return false; }
    bGood &= TestEqual(TEXT("A flood resolves one step's budget and keeps at most the cap queued"), Pending.Num(),
        ALDCombatDirector::TechPendingHitsCap);
    return bGood;
}
// The skill cards (on the host skill).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK01Test, "Lockdown.Rules.Combat.Cards.K01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_next_up"), ELDDemoEffectOp::HitHasteOther, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK06Test, "Lockdown.Rules.Combat.Cards.K06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_encore"), ELDDemoEffectOp::AutoRecast, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDCombatActiveTerms Terms;
    return HostTerms(*this, F, Holder, Terms) && TestTrue(TEXT("K06: one repeat per copy, 0.6 s later at 50%"),
        Terms.AutoRecasts == Copies && Terms.AutoRecastDelayMs == 600 && Terms.AutoRecastScaleBp == 5000);
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK17Test, "Lockdown.Rules.Combat.Cards.K17",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK17Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_practice"), ELDDemoEffectOp::SkillGrowth, ELDCardTargetKind::Skill});
}
// The dash cards.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD01Test, "Lockdown.Rules.Combat.Cards.D01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_bump_reset"), ELDDemoEffectOp::DashContactReset, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD05Test, "Lockdown.Rules.Combat.Cards.D05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    // Product decision 2026-12 (charges_300cm): the card adds a dash charge to D. Each charge recovers on its own along the
    // track (one cooldown each, queued) and a spare one never expires; the owner view counts the charges and reads one dash
    // as the card's 3 m (the admission and the owner view share the same gate).
    return RunCardRule(*this, {TEXT("card_double_dash"), ELDDemoEffectOp::DashSplit, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
    {
        F.Now(1000);
        const int32 Charges = 1 + Copies;
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
        FLDCombatTrack* Track = Record.Tracks.FindByPredicate([](const FLDCombatTrack& Row) { return Row.Kind == ELDCombatSourceKind::Innate; });
        if (!Track)
        {
            Track = &Record.Tracks.AddDefaulted_GetRef();
            Track->Kind = ELDCombatSourceKind::Innate;
            Track->DefinitionId = LDCombatSourceRules::InnateDashId();
        }
        Track->LastDurationMs = 5000;
        FLDBodyCombatState& Body = F.Body(Holder);
        Record.Projection = Body.AttributeProjection;
        const auto Dash = [&](int64 NowMs) { return FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::Dash, NowMs); };
        // One charge spent: a spare is still ready.
        Track->ReadyAtMs = 6000;
        const FLDCombatEntryView Spare = Dash(1000);
        bool bGood = TestEqual(TEXT("Each copy adds one charge to D"), int32(Spare.Charges), Charges);
        bGood &= TestEqual(TEXT("With one charge spent the spare keeps D ready"), uint8(Spare.Unavailable), uint8(ELDCombatReject::None));
        bGood &= TestEqual(TEXT("One dash runs the card's 3 m"), Spare.RangeCm, 300);
        bGood &= TestEqual(TEXT("The spare never expires"), uint8(Dash(5999).Unavailable), uint8(ELDCombatReject::None));
        // All spent (each queued after the one before): D cools until one charge is back, then they come back in turn.
        const int64 AllBackMs = 1000 + int64(Charges) * 5000;
        Track->ReadyAtMs = AllBackMs;
        bGood &= TestEqual(TEXT("Every charge spent, D cools"), uint8(Dash(1000).Unavailable), uint8(ELDCombatReject::Cooldown));
        bGood &= TestEqual(TEXT("One cooldown later a charge is back"), uint8(Dash(6000).Unavailable), uint8(ELDCombatReject::None));
        bGood &= TestEqual(TEXT("and one charge only"), LDCombatSourceRules::ChargesReady(AllBackMs, 6000, Charges, 5000), 1);
        bGood &= TestEqual(TEXT("All are back after one cooldown each"), LDCombatSourceRules::ChargesReady(AllBackMs, AllBackMs, Charges, 5000), Charges);
        return bGood;
    });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD06Test, "Lockdown.Rules.Combat.Cards.D06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_pass_through"), ELDDemoEffectOp::DashPhase, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY02Test, "Lockdown.Rules.Combat.Cards.Y02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_takedown"), ELDDemoEffectOp::TakedownReset, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY03Test, "Lockdown.Rules.Combat.Cards.Y03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hang_on"), ELDDemoEffectOp::LastStand, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY13Test, "Lockdown.Rules.Combat.Cards.Y13",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY13Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_thick_hide"), ELDDemoEffectOp::ArmorToHp, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDAttributeProjectionResult Plain = ProjectCards(*F.Catalog, 6, {});
    const FLDAttributeProjection& With = F.Body(Holder).AttributeProjection;
    if (!TestTrue(TEXT("Y13: the bare build projects"), Plain.IsSuccess())) { return false; }
    // One max HP per resistance point per copy (P2 units on both sides), the copies' own thick-skin points included; the whole
    // max HP then takes the level-6 amp.
    const int64 AmpBp = 10000 + F.Catalog->Get().Parameters.MaxHPLevelAmpBp * 5;
    const int64 Expected = Plain.Value->Final.MaxHPP2 + With.Final.ResistP2 * Copies * AmpBp / 10000;
    return TestTrue(FString::Printf(TEXT("Y13 x%d: max HP %lld -> %lld (want %lld)"), Copies, Plain.Value->Final.MaxHPP2,
        With.Final.MaxHPP2, Expected), FMath::Abs(With.Final.MaxHPP2 - Expected) <= Copies + 1);
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY17Test, "Lockdown.Rules.Combat.Cards.Y17",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY17Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_punch_heal"), ELDDemoEffectOp::Lifesteal, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY20Test, "Lockdown.Rules.Combat.Cards.Y20",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY20Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_kill_streak"), ELDDemoEffectOp::KillGrowth, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY25Test, "Lockdown.Rules.Combat.Cards.Y25",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY25Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    // Y25 carries the element chosen at install; the projection refuses it without one.
    bool bGood = RunCardRule(*this, {TEXT("card_live_wire"), ELDDemoEffectOp::ElementAura, ELDCardTargetKind::Body, ELDDemoElement::Water},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            TArray<FLDPassiveEffectRef> Refs;
            FString Error;
            FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, ELDDemoEffectOp::ElementAura, Refs, Error);
            return TestTrue(TEXT("Y25: the aura carries the chosen element"),
                Algo::AllOf(Refs, [](const FLDPassiveEffectRef& Ref) { return Ref.Element == ELDDemoElement::Water; }));
        });
    FFixture F;
    if (!F.Init(*this)) { return false; }
    bGood &= TestFalse(TEXT("Y25 without a chosen element is refused"),
        ProjectCards(*F.Catalog, 6, {{TEXT("card_live_wire"), ELDCardTargetKind::Body}}).IsSuccess());
    return bGood;
}
// ---- Spec §3.7 multiplicative damage and §3.8 chain guard ----
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageFactorProductTest, "Lockdown.Rules.Combat.Damage.FactorProduct",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageFactorProductTest::RunTest(const FString& Parameters)
{
    int64 Bp = 0;
    bool bCapped = false;
    FString Error;
    // Different sources multiply: x1.8 and x1.35 is x2.43.
    bool bGood = TestTrue(TEXT("Different keys multiply"), LDTactical::DamageFactorProduct({{TEXT("factor_a"), 8000},
        {TEXT("factor_b"), 3500}}, 10000000, Bp, bCapped, Error) && Bp == 24300 && !bCapped);
    bGood &= TestTrue(TEXT("No factor is x1"), LDTactical::DamageFactorProduct({}, 10000000, Bp, bCapped, Error) && Bp == 10000);
    bGood &= TestFalse(TEXT("A negative factor is refused"), LDTactical::DamageFactorProduct({{TEXT("bad"), -1}}, 10000000, Bp, bCapped, Error));
    bGood &= TestFalse(TEXT("An unnamed factor is refused"), LDTactical::DamageFactorProduct({{NAME_None, 100}}, 10000000, Bp, bCapped, Error));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageSameCardAddsTest, "Lockdown.Rules.Combat.Damage.SameCardAdds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageSameCardAddsTest::RunTest(const FString& Parameters)
{
    int64 Bp = 0;
    bool bCapped = false;
    FString Error;
    // Two copies of one card add into one multiplier (1 + 0.8 + 0.8 = x2.6), not x1.8 x1.8 = x3.24.
    bool bGood = TestTrue(TEXT("Copies of one card add"), LDTactical::DamageFactorProduct({{TEXT("factor_a"), 8000},
        {TEXT("factor_a"), 8000}}, 10000000, Bp, bCapped, Error) && Bp == 26000);
    bGood &= TestTrue(TEXT("Grouping ignores order"), LDTactical::DamageFactorProduct({{TEXT("factor_a"), 8000},
        {TEXT("factor_b"), 3500}, {TEXT("factor_a"), 8000}}, 10000000, Bp, bCapped, Error) && Bp == 35100);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageTechCapTest, "Lockdown.Rules.Combat.Damage.TechCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageTechCapTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const int64 Cap = Catalog->Get().Parameters.DamageFactorTechCapBp;
    bool bGood = TestEqual(TEXT("The technical cap is x1000"), Cap, int64(10000000));
    // Twenty x4 sources overflow any real hit: the product stops at the cap and reports it, never wraps.
    TArray<FLDDamageFactor> Many;
    for (int32 Index = 0; Index < 20; ++Index) { Many.Add({FName(*FString::Printf(TEXT("factor_%d"), Index)), 30000}); }
    int64 Bp = 0;
    bool bCapped = false;
    FString Error;
    bGood &= TestTrue(TEXT("An extreme product stops at the cap"), LDTactical::DamageFactorProduct(Many, Cap, Bp, bCapped, Error)
        && Bp == Cap && bCapped);
    bGood &= TestTrue(TEXT("Below the cap nothing is capped"), LDTactical::DamageFactorProduct({{TEXT("one"), 30000}}, Cap, Bp, bCapped, Error)
        && Bp == 40000 && !bCapped);
    return bGood;
}


namespace LDBuildPrimitivesTests
{
// Issue #287 P4: one element of Kind from From on To (fire is one burn layer), and the applier record of a body.
FLDCombatHit ElementHit(const FLDCombatBodyRef& From, const FLDCombatBodyRef& To, ELDCombatElement Kind)
{
    FLDCombatHit Hit = FFixture::Hit(From, To, 0);
    if (Kind == ELDCombatElement::Fire) { Hit.BurnStacks = 1; }
    else { Hit.NativeElements = LDCombatElements::Bit(Kind); }
    return Hit;
}

FLDElementApplier ApplierOf(FFixture& F, const FLDCombatBodyRef& Ref)
{
    FLDElementApplier Out;
    Out.SourceEntity = Ref.Victim.EntityId;
    Out.SourceBody = Ref;
    Out.CreditOwner = Ref.Victim.EntityId;
    Out.Level = 1;
    return Out;
}

const FLDGroundState* GroundOf(FFixture& F, ELDGroundStateKind Kind)
{
    return FAccess::GroundStates(*F.Driver).FindByPredicate([Kind](const FLDGroundState& Row) { return Row.Kind == Kind; });
}

const FLDCombatHit* PendingOn(FFixture& F, const FLDCombatBodyRef& Target, TFunctionRef<bool(const FLDCombatHit&)> Match)
{
    return FAccess::PendingHits(*F.Driver).FindByPredicate([&](const FLDCombatHit& Hit) { return Hit.Target == Target && Match(Hit); });
}
}

// Spec §8.2: the 5 x 5 table (either order, the same element or none never reacts) and every one of the ten reactions
// committed on a real target: its kind and consumed element, the primary hit's multiple of R (R = 30 at
// level 1 without AP), its control or status, the splash around it, the ground state it leaves and the trigger's momentum.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDElementsMatrixTest, "Lockdown.Rules.Combat.Elements.Matrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDElementsMatrixTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using E = ELDCombatElement;
    using R = ELDCombatReaction;
    using G = ELDGroundStateKind;
    struct FCase { E Held; E Incoming; R Kind; };
    const FCase Cases[] = {
        {E::Fire, E::Water, R::Fog}, {E::Fire, E::Shock, R::Overload}, {E::Fire, E::Chill, R::Melt}, {E::Fire, E::Rot, R::Methane},
        {E::Water, E::Shock, R::Conduct}, {E::Water, E::Chill, R::Freeze}, {E::Water, E::Rot, R::Ferment},
        {E::Shock, E::Chill, R::Shatter}, {E::Shock, E::Rot, R::Corrode}, {E::Chill, E::Rot, R::Frostbite}};
    for (const FCase& Case : Cases)
    {
        TestTrue(FString::Printf(TEXT("%s either way"), LDCombatElements::ReactionName(Case.Kind)),
            LDCombatElements::ReactionOf(Case.Held, Case.Incoming) == Case.Kind
            && LDCombatElements::ReactionOf(Case.Incoming, Case.Held) == Case.Kind);
    }
    TestTrue(TEXT("The same element or none never reacts"), LDCombatElements::ReactionOf(E::Rot, E::Rot) == R::None
        && LDCombatElements::ReactionOf(E::None, E::Chill) == R::None);
    for (const FCase& Case : Cases)
    {
        const FString Name = LDCombatElements::ReactionName(Case.Kind);
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(), O = F.AddBody();
        F.Place(A, -400, 0);
        F.Place(T, 0, 0);
        F.Place(O, 150, 0);
        FString Error;
        if (!TestTrue(Name + TEXT(": the held element lands: ") + Error, F.Apply(ElementHit(A, T, Case.Held), Error))) { return false; }
        if (Case.Kind == R::Conduct && !TestTrue(TEXT("The bystander is wet"), F.Apply(ElementHit(A, O, E::Water), Error))) { return false; }
        FAccess::PendingHits(*F.Driver).Reset();
        FAccess::Reactions(*F.Driver).Reset();
        const int64 MomentumBefore = F.Body(A).Resources.MomentumP2;
        if (!TestTrue(Name + TEXT(": the incoming element lands: ") + Error, F.Apply(ElementHit(A, T, Case.Incoming), Error))) { return false; }
        const TArray<FLDCombatReactionFact>& Facts = FAccess::Reactions(*F.Driver);
        if (!TestTrue(Name + TEXT(": one reaction of this kind, consuming the held element, triggered by A"), Facts.Num() == 1
            && Facts[0].Kind == Case.Kind && Facts[0].Consumed == Case.Held && Facts[0].TriggerEntity == A.Victim.EntityId)) { continue; }
        TestEqual(Name + TEXT(": the trigger gains MOMENTUM.Reaction"), F.Body(A).Resources.MomentumP2 - MomentumBefore,
            F.Catalog->Get().Parameters.Momentum.ReactionP2);
        const FLDCombatHit* Main = PendingOn(F, T, [&Case](const FLDCombatHit& Hit) { return Hit.ReactionKind == Case.Kind && Hit.ReactionConsumed == Case.Held; });
        if (!TestNotNull(Name + TEXT(": the primary reaction hit"), Main)) { continue; }
        const FLDCombatHit* Splash = PendingOn(F, O, [&Case](const FLDCombatHit& Hit) { return Hit.ReactionKind == Case.Kind; });
        const FLDBodyCombatState& Body = F.Body(T);
        const int64 Now = F.Mode->GetAuthorityNowMs();
        switch (Case.Kind)
        {
        case R::Fog: TestTrue(Name + TEXT(": R and a fog"), Main->BaseP2 == 3000 && FAccess::Fogs(*F.Driver).Num() == 1); break;
        case R::Overload: TestTrue(Name + TEXT(": 1.5 R, two breach, R on the bystander"), Main->BaseP2 == 4500 && Main->BreachStacks == 2
            && Splash && Splash->BaseP2 == 3000); break;
        case R::Melt: TestTrue(Name + TEXT(": 2 R and a puddle at the foot"), Main->BaseP2 == 6000 && GroundOf(F, G::Puddle)
            && LDCombatElements::GroundContains(*GroundOf(F, G::Puddle), F.Foot(T))); break;
        case R::Methane: TestTrue(Name + TEXT(": 1.5 R, two new burn layers, R on the bystander"), Main->BaseP2 == 4500
            && Body.Burn.Layers.Num() == 2 && Splash && Splash->BaseP2 == 3000); break;
        case R::Conduct: TestTrue(Name + TEXT(": 1.5 R and a slow; the wet bystander pays R with its wet"), Main->BaseP2 == 4500
            && Main->SlowBp == 3000 && Main->SlowDurationMs == 1500 && Splash && Splash->BaseP2 == 3000
            && F.Body(O).ElementMark.Kind == E::None); break;
        case R::Freeze: TestTrue(Name + TEXT(": R and a 1.2 s root"), Main->RootDurationMs == 1200 && Main->BaseP2 == 3000); break;
        case R::Ferment: TestTrue(Name + TEXT(": R and an 8 s rot cutting 60%"), Main->BaseP2 == 3000 && Body.ElementMark.Kind == E::Rot
            && Body.ElementMark.HealCutBp == 6000 && Body.ElementMark.ExpiresAtMs == Now + 8000); break;
        case R::Shatter: TestTrue(Name + TEXT(": R and the next skill hit takes +50% within 4 s"), Main->BaseP2 == 3000
            && Body.ShatterBp == 5000 && Body.ShatterUntilMs == Now + 4000); break;
        case R::Corrode: TestTrue(Name + TEXT(": R and three breach for 6 s"), Main->BaseP2 == 3000 && Main->BreachStacks == 3
            && Main->BreachMs == 6000); break;
        case R::Frostbite: TestTrue(Name + TEXT(": R and attack speed -40% for 4 s"), Main->BaseP2 == 3000 && Main->AttackSlowBp == 4000
            && Main->AttackSlowMs == 4000); break;
        default: break;
        }
        if (Case.Kind != R::Overload && Case.Kind != R::Methane && Case.Kind != R::Conduct)
        { TestNull(Name + TEXT(": no splash"), Splash); }
    }
    return true;
}

// Spec §8.1 shock: the holder's every third direct hit strikes 0.5 R on it and on the applier's other enemies within 350 cm;
// status damage and the strikes themselves never count.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDElementsShockTest, "Lockdown.Rules.Combat.Elements.Shock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDElementsShockTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(), O = F.AddBody(), B = F.AddBody();
    F.Place(A, -400, 0);
    F.Place(T, 0, 0);
    F.Place(O, 150, 0);
    F.Place(B, 0, 600);
    FString Error;
    FLDBodyCombatState& Body = F.Body(T);
    TestTrue(TEXT("A shocks T for 4 s"), F.Apply(ElementHit(A, T, ELDCombatElement::Shock), Error)
        && Body.ElementMark.Kind == ELDCombatElement::Shock && Body.ElementMark.ExpiresAtMs == 5000 && Body.ElementMark.ShockHits == 0);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    const auto Strikes = [&Pending]() { return Pending.FilterByPredicate([](const FLDCombatHit& Hit) { return Hit.bStatusSettle; }); };
    TestTrue(TEXT("Two direct hits only count"), F.Apply(FFixture::Hit(B, T, 1000), Error) && F.Apply(FFixture::Hit(B, T, 1000), Error)
        && Strikes().IsEmpty() && Body.ElementMark.ShockHits == 2);
    FLDCombatHit Settle = FFixture::Hit(B, T, 1000);
    Settle.bStatusSettle = true;
    TestTrue(TEXT("Status damage never counts"), F.Apply(Settle, Error) && Body.ElementMark.ShockHits == 2 && Strikes().IsEmpty());
    TestTrue(TEXT("The third direct hit strikes"), F.Apply(FFixture::Hit(B, T, 1000), Error));
    const TArray<FLDCombatHit> Struck = Strikes();
    TestTrue(TEXT("0.5 R on the holder and on A's other enemy within 350 cm, both A's status damage; the far enemy is spared"),
        Struck.Num() == 2 && Algo::AllOf(Struck, [&A](const FLDCombatHit& Hit)
        { return Hit.BaseP2 == 1500 && Hit.SourceEntity == A.Victim.EntityId && Hit.bStatusSettle; })
        && Struck.ContainsByPredicate([&T](const FLDCombatHit& Hit) { return Hit.Target == T; })
        && Struck.ContainsByPredicate([&O](const FLDCombatHit& Hit) { return Hit.Target == O; }));
    TestEqual(TEXT("The count starts again"), Body.ElementMark.ShockHits, 0);
    TestTrue(TEXT("The strikes land without counting"), F.Flush(Error) && Body.ElementMark.ShockHits == 0);
    return true;
}

// Spec §8.1 rot: new heals and shields are cut 25%; it ticks (3 + 0.03 AP) x 0.5 every 0.5 s for 4 s, credited to its
// applier; a refresh keeps the stronger cut and its rhythm; S21 carries rot instead of the retired grievous.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDElementsRotTest, "Lockdown.Rules.Combat.Elements.Rot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDElementsRotTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(ELDVictimKind::Contender, 1000000);
    FLDBodyCombatState& Body = F.Body(T);
    FString Error;
    TestTrue(TEXT("A rots T: a 25% cut for 4 s, its first tick 0.5 s later"), F.Apply(ElementHit(A, T, ELDCombatElement::Rot), Error)
        && Body.ElementMark.Kind == ELDCombatElement::Rot && Body.ElementMark.HealCutBp == 2500 && Body.ElementMark.ExpiresAtMs == 5000
        && Body.ElementMark.NextTickMs == 1500);
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    TestNotNull(TEXT("Observers see the rot"), FFixture::FindStatus(Statuses, ELDDemoStatusId::Rotten));
    // 馊掉 (Phase 2C): a new shield loses COMBAT.RotShieldCut (50%), a heal keeps the 25% heal cut.
    TestTrue(TEXT("A new 100 shield arrives as 50"), Body.ElementMark.ShieldCutBp == 5000
        && FAccess::GrantShield(*F.Driver, Body, 10000, 1000, Error) && Body.Resources.ShieldP2 == 5000);
    Body.Resources.HpP2 = 500000;
    TestTrue(TEXT("A 100 heal arrives as 75"), FAccess::Heal(*F.Driver, Body, 10000) && Body.Resources.HpP2 == 507500);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    F.Now(1500);
    TestTrue(TEXT("The first tick: 1.5 of A's periodic status damage"), FAccess::AdvanceElements(*F.Driver, 1500, Error)
        && Pending.Num() == 1 && Pending[0].BaseP2 == 150 && Pending[0].bPeriodic && Pending[0].bStatusSettle
        && Pending[0].SourceEntity == A.Victim.EntityId);
    FLDCombatHit Stronger = ElementHit(A, T, ELDCombatElement::Rot);
    Stronger.RotCutBp = 5000;
    TestTrue(TEXT("A stronger rot (S21 A1) keeps the cut and the rhythm"), F.Apply(Stronger, Error) && Body.ElementMark.HealCutBp == 5000
        && Body.ElementMark.NextTickMs == 2000 && Body.ElementMark.ExpiresAtMs == 5500);
    F.Now(5500);
    TestTrue(TEXT("Eight more ticks through its end, then it lapses"), FAccess::AdvanceElements(*F.Driver, 5500, Error)
        && Pending.Num() == 1 + 8 && Body.ElementMark.Kind == ELDCombatElement::None);
    Pending.Reset();
    FAccess::Records(*F.Driver).FindChecked(A.Victim.EntityId).Build.Level = 16;
    F.Now(6000);
    FLDCombatHit L16Rot = ElementHit(A, T, ELDCombatElement::Rot);
    L16Rot.ElementLevel = 16;
    TestTrue(TEXT("A level-16 applier rots T with G(16)=3.25 base scaling"),
        F.Apply(L16Rot, Error) && Body.ElementMark.Applier.Level == 16);
    Pending.Reset();
    F.Now(6500);
    TestTrue(TEXT("Level-16 rot tick grows 3.00 -> 9.75/s (4.87 per 0.5 s tick)"),
        FAccess::AdvanceElements(*F.Driver, 6500, Error) && Pending.Num() == 1 && Pending[0].BaseP2 == 487);
    return true;
}

// Spec §8.3 "再加元素" and the standing effects: every conversion of the table (and two non-conversions), a conversion by an
// element hit on a body standing inside, each kind's tick on an enemy inside (never its owner) and ice as the authoritative
// movement parameter of an enemy on it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundStateTransitionsTest, "Lockdown.Rules.Combat.GroundState.Transitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundStateTransitionsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using E = ELDCombatElement;
    using G = ELDGroundStateKind;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), Enemy = F.AddBody();
    F.Place(A, -500, -500);
    F.Place(B, -500, 500);
    F.Place(Enemy, 0, 0);
    const FVector At = F.Foot(Enemy);
    FString Error;
    TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
    const auto Reset = [&]()
    {
        Live.Reset();
        FAccess::Fogs(*F.Driver).Reset();
        FAccess::PendingHits(*F.Driver).Reset();
        F.Body(Enemy).ElementMark = FLDCombatElementMark();
        F.Body(Enemy).Burn = FLDCombatBurn();
    };
    struct FConversion { G From; E Element; G Into; bool bGone; bool bFog; int64 Burst; };
    const FConversion Conversions[] = {
        {G::Puddle, E::Shock, G::Field, false, false, 0}, {G::Puddle, E::Chill, G::Ice, false, false, 0},
        {G::Puddle, E::Fire, G::None, true, true, 0}, {G::Ice, E::Fire, G::Puddle, false, false, 0},
        {G::Fire, E::Water, G::None, true, true, 0}, {G::Miasma, E::Fire, G::None, true, false, 4500},
        {G::Puddle, E::Water, G::Puddle, false, false, 0}, {G::Field, E::Rot, G::Field, false, false, 0}};
    for (const FConversion& Row : Conversions)
    {
        Reset();
        const FString Name = FString::Printf(TEXT("%s + %s"), LDCombatElements::GroundName(Row.From), LDCombatElements::ElementName(Row.Element));
        if (!TestTrue(Name + TEXT(": A's state spawns: ") + Error, FAccess::SpawnGround(*F.Driver, Row.From, ApplierOf(F, A), At, 1000, Error))
            || !TestTrue(Name + TEXT(": B's element lands inside: ") + Error,
                FAccess::ConvertGround(*F.Driver, At, Row.Element, ApplierOf(F, B), 1000, Error))) { return false; }
        if (Row.bGone) { TestEqual(Name + TEXT(": it is gone"), Live.Num(), 0); }
        else if (TestEqual(Name + TEXT(": it stays"), Live.Num(), 1))
        {
            const bool bConverted = Row.Into != Row.From;
            TestTrue(Name + TEXT(": its kind and owner"), Live[0].Kind == Row.Into
                && Live[0].Owner.SourceEntity == (bConverted ? B : A).Victim.EntityId);
            TestTrue(Name + TEXT(": where it is"), Live[0].CentreCm.Equals(At, 0.01));
        }
        TestEqual(Name + TEXT(": a fog rises"), FAccess::Fogs(*F.Driver).Num(), Row.bFog ? 1 : 0);
        const FLDCombatHit* Burst = PendingOn(F, Enemy, [](const FLDCombatHit& Hit) { return true; });
        if (Row.Burst > 0) { TestTrue(Name + TEXT(": its burst strikes the enemy inside as B's damage"), Burst && Burst->BaseP2 == Row.Burst
            && Burst->SourceEntity == B.Victim.EntityId); }
        else { TestNull(Name + TEXT(": no burst"), Burst); }
    }
    // An element hit on a body standing in a puddle converts it.
    Reset();
    TestTrue(TEXT("A puddle under the enemy, then B shocks the enemy"), FAccess::SpawnGround(*F.Driver, G::Puddle, ApplierOf(F, A), At, 1000, Error)
        && F.Apply(ElementHit(B, Enemy, E::Shock), Error) && Live.Num() == 1 && Live[0].Kind == G::Field && Live[0].Owner.SourceEntity == B.Victim.EntityId);
    // Standing effects at the first tick, on enemies of the owner only.
    struct FTick { G Kind; int64 TickMs; E Element; int64 Damage; };
    const FTick Ticks[] = {{G::Puddle, 500, E::Water, 0}, {G::Fire, 1000, E::Fire, 0}, {G::Miasma, 500, E::Rot, 0},
        {G::Field, 500, E::Shock, 450}};
    for (const FTick& Tick : Ticks)
    {
        Reset();
        const FString Name = LDCombatElements::GroundName(Tick.Kind);
        FAccess::SpawnGround(*F.Driver, Tick.Kind, ApplierOf(F, A), At, 1000, Error);
        FAccess::SpawnGround(*F.Driver, Tick.Kind, ApplierOf(F, A), F.Foot(A), 1000, Error);
        F.Now(1000 + Tick.TickMs);
        if (!TestTrue(Name + TEXT(": the tick runs: ") + Error, FAccess::AdvanceGround(*F.Driver, 1000 + Tick.TickMs, Error))) { return false; }
        const E Taken = F.Body(Enemy).ElementMark.Kind == E::None && F.Body(Enemy).Burn.Layers.Num() > 0 ? E::Fire : F.Body(Enemy).ElementMark.Kind;
        TestTrue(Name + TEXT(": the enemy inside takes its element"), Taken == Tick.Element);
        TestTrue(Name + TEXT(": the owner standing in its own state takes nothing"), F.Body(A).ElementMark.Kind == E::None
            && F.Body(A).Burn.Layers.IsEmpty());
        if (Tick.Damage > 0)
        { TestNotNull(Name + TEXT(": its damage"), PendingOn(F, Enemy, [&Tick](const FLDCombatHit& Hit) { return Hit.BaseP2 == Tick.Damage; })); }
        F.Now(1000);
    }
    // Ice: an enemy on it accelerates and brakes at half; its owner on its own ice does not.
    Reset();
    FAccess::SpawnGround(*F.Driver, G::Ice, ApplierOf(F, A), At, 1000, Error);
    FAccess::SpawnGround(*F.Driver, G::Ice, ApplierOf(F, A), F.Foot(A), 1000, Error);
    TestTrue(TEXT("Ice contact is read at the advance"), FAccess::AdvanceGround(*F.Driver, 1000, Error));
    TestTrue(TEXT("The enemy on A's ice has the inertia, A on its own ice does not"), F.Body(Enemy).bOnEnemyIce && !F.Body(A).bOnEnemyIce
        && FMath::IsNearlyEqual(F.Driver->ReadMoveAccelScale(F.Actor(Enemy)), .5f) && F.Driver->ReadMoveAccelScale(F.Actor(A)) == 1.f);
    return true;
}

// Spec §8.3 protection and §14 observation: at most 6 live states per owner and 40 per map (the oldest go first); a skill
// keeps one live instance of its own state; every live state is a public fact with its owner's seat, and its wire record
// is 16 bytes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundStateCapsTest, "Lockdown.Rules.Combat.GroundState.Caps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundStateCapsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    TArray<FLDCombatBodyRef> Owners;
    for (int32 Index = 0; Index < 7; ++Index) { Owners.Add(F.AddBody()); }
    FString Error;
    TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
    for (int32 Index = 0; Index < 7; ++Index)
    { FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Owners[0]), FVector(Index * 10., 0, 0), 1000, Error); }
    TestTrue(TEXT("Six per owner: the seventh evicts the oldest"), Live.Num() == 6
        && !Live.ContainsByPredicate([](const FLDGroundState& Row) { return Row.CentreCm.X == 0; }));
    for (int32 Owner = 1; Owner < 7; ++Owner)
    {
        for (int32 Index = 0; Index < 6; ++Index)
        { FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Fire, ApplierOf(F, Owners[Owner]), FVector(Index * 10., Owner * 100., 0), 1000, Error); }
    }
    TestEqual(TEXT("Forty on the map at most"), Live.Num(), 40);
    Live.Reset();
    FLDElementApplier Skill = ApplierOf(F, Owners[0]);
    Skill.Source.Kind = ELDCombatSourceKind::Learned;
    Skill.Source.DefinitionId = FName(TEXT("craft_q_directional"));
    Skill.EffectId = FGuid::NewGuid();
    FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Miasma, Skill, FVector::ZeroVector, 1000, Error);
    Skill.EffectId = FGuid::NewGuid();
    FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Miasma, Skill, FVector(500, 0, 0), 1000, Error);
    TestTrue(TEXT("A skill keeps one live instance of its own state (the newer)"), Live.Num() == 1 && Live[0].CentreCm.X == 500);
    TArray<FLDObservedGroundFact> Facts;
    TestTrue(TEXT("Every live state is a public fact"), F.Driver->ReadObservedGround(Facts, Error) && Facts.Num() == 1
        && Facts[0].Kind == uint8(ELDGroundStateKind::Miasma) && Facts[0].RemainingMs == 4000 && Facts[0].LifeMs == 4000);
    const FLDObservedGroundState View = LDObservation::GroundView(Facts[0]);
    TestTrue(TEXT("Its wire view is valid"), LDObservation::ValidateGround(View, Error));
    TestEqual(TEXT("Each ground state is sixteen bytes on the wire"), LDObservation::GroundStateWireBytes, 16);
    return true;
}

// Spec §7 P4 cards (Lockdown.Rules.Combat.Cards.<code>), installed as one and two copies like the P2 cards.
namespace LDBuildPrimitivesTests
{
// A native direct hit of the card host skill from Holder on a fresh target 300 cm east of it.
bool HostHit(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, FLDCombatBodyRef& OutTarget)
{
    OutTarget = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(OutTarget, 300, 0);
    FLDCombatHit Hit = FFixture::Hit(Holder, OutTarget, 1000);
    Hit.Source.Kind = ELDCombatSourceKind::Learned;
    Hit.Source.DefinitionId = FName(CardHost);
    Hit.bDirectAbilityDamage = true;
    FString Error;
    return Test.TestTrue(TEXT("The host skill hits: ") + Error, F.Apply(Hit, Error));
}
}

namespace LDBuildPrimitivesTests
{
// Holder's D dash from 400 cm west of its foot completes now.
bool CompleteDash(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder)
{
    FLDCombatVoluntaryDash Dash;
    Dash.EffectId = FGuid::NewGuid();
    Dash.Source.Kind = ELDCombatSourceKind::Innate;
    Dash.Source.DefinitionId = LDCombatSourceRules::InnateDashId();
    Dash.StartFootCm = F.Foot(Holder) - FVector(400, 0, 0);
    Dash.EndMs = F.Mode->GetAuthorityNowMs();
    F.Body(Holder).VoluntaryDash = Dash;
    FString Error;
    return Test.TestTrue(TEXT("The dash completes: ") + Error, FAccess::ResolveDashCompletions(*F.Driver, Dash.EndMs, Error));
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD10Test, "Lockdown.Rules.Combat.Cards.D10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_ice_trail"), ELDDemoEffectOp::DashIce, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            // Before the first skill element, the trail defaults to ice.
            F.Body(Holder).TrailElement = ELDCombatElement::None;
            if (!CompleteDash(*this, F, Holder)) { return false; }
            const TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
            if (!TestTrue(TEXT("A dash before any skill element leaves an ice band"), Live.Num() == Copies
                && Algo::AllOf(Live, [](const FLDGroundState& Row) { return Row.Kind == ELDGroundStateKind::Ice; }))) { return false; }
            F.Body(Holder).TrailElement = ELDCombatElement::Fire;
            if (!CompleteDash(*this, F, Holder)) { return false; }
            return TestTrue(TEXT("Each copy leaves a 160 cm wide, 5 s band of the latest element's ground along the path"), Live.Num() == Copies*2
                && Algo::AllOf(Live, [&](const FLDGroundState& Row)
                {
                    return (Row.Kind == ELDGroundStateKind::Fire || Row.Kind == ELDGroundStateKind::Ice)
                        && FMath::IsNearlyEqual(Row.RadiusCm, 80.) && FMath::IsNearlyEqual(Row.HalfLengthCm, 200.)
                        && Row.ExpiresAtMs - Row.StartMs == 5000 && Row.Owner.SourceEntity == Holder.Victim.EntityId;
                }));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD11Test, "Lockdown.Rules.Combat.Cards.D11",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD11Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_move_turf"), ELDDemoEffectOp::GroundRelocate, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            FString Error;
            FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Holder), FVector(2000, 0, 0), 1000, Error);
            if (!CompleteDash(*this, F, Holder)) { return false; }
            const TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
            const bool bMoved = Live.Num() == 1 && Live[0].CentreCm.Equals(F.Foot(Holder), 0.01) && Live[0].bRelocated;
            F.Place(Holder, 900, 0);
            return TestTrue(TEXT("The newest ground state moves to the dash end"), bMoved) && CompleteDash(*this, F, Holder)
                && TestFalse(TEXT("and never twice"), Live[0].CentreCm.Equals(F.Foot(Holder), 0.01));
        });
}
// D10 and D11 on one dash: D11 moves what was placed before the dash, and D10's band stays along the path.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardD10D11OrderTest, "Lockdown.Rules.Combat.Cards.D10D11Order",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardD10D11OrderTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_ice_trail"), ELDCardTargetKind::Body}, {TEXT("card_move_turf"), ELDCardTargetKind::Body}}))
    { return false; }
    FString Error;
    const FVector Placed(2000, 0, 0);
    FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Holder), Placed, 1000, Error);
    F.Body(Holder).TrailElement = ELDCombatElement::Chill;
    if (!CompleteDash(*this, F, Holder)) { return false; }
    const TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
    bool bGood = TestFalse(TEXT("The ground placed before the dash moved away"),
        Live.ContainsByPredicate([&Placed](const FLDGroundState& Row) { return Row.CentreCm.Equals(Placed, 0.01); }));
    const FVector Middle = F.Foot(Holder) - FVector(200, 0, 0);
    bGood &= TestTrue(TEXT("The ice band lies along the dash path"), Live.ContainsByPredicate([&Middle](const FLDGroundState& Row)
        { return Row.Kind == ELDGroundStateKind::Ice && Row.CentreCm.Equals(Middle, 0.01) && !Row.bRelocated; }));
    return bGood;
}
// Issue #292 P5 cards (Lockdown.Rules.Combat.Cards.<code>), installed as one and two copies like the P2 and P4 cards; the ones
// whose result Combat compiles without a match also check it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA07Test, "Lockdown.Rules.Combat.Cards.A07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_wide_swing"), ELDDemoEffectOp::ComboSweep, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA08Test, "Lockdown.Rules.Combat.Cards.A08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
    F.Place(Holder, 0, 0);
    F.Place(Target, 150, 0);
    // Without a named skill the body card does not project; naming Q's skill installs it. Q is directional: a unit skill
    // resolves its body through the holder's vision, which this fixture has none of.
    const TCHAR* const Named = TEXT("craft_q_directional");
    bool bGood = TestFalse(TEXT("A08 names the skill it releases"),
        ProjectCards(*F.Catalog, 6, {{TEXT("card_fist_skill"), ELDCardTargetKind::Body}}).IsSuccess());
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_fist_skill"), ELDCardTargetKind::Body, FName(Named)}})) { return false; }
    FLDBodyCombatState& Body = F.Body(Holder);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives = {{FName(Named), ELDCombatEntry::Q}, {FName(CardHost), ELDCombatEntry::E}};
    // The named skill is on cooldown: the free cast neither waits for it nor issues one.
    FLDCombatTrack& Track = TrackOf(F, Holder, Named, 0);
    Track.ReadyAtMs = 100000;
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, Named, Terms)) { return false; }
    Body.Resources.MomentumP2 = Terms.Values.MomentumCostP2 + 1000;
    const FLDDemoCardParameters& CardTerms = F.Catalog->Get().Parameters.Cards;
    const auto Third = [&](int64 NowMs)
    {
        F.Now(NowMs);
        FLDCombatAction Swing = BasicAt(Target, 3);
        Swing.ComboStep = 3;
        FString SwingError;
        return TestTrue(TEXT("The third step lands: ") + SwingError, FAccess::LandBasic(*F.Driver, F.Actor(Holder), Body, Swing, SwingError));
    };
    if (!Third(1000)) { return false; }
    const auto& Queued = FAccess::AutoRecasts(*F.Driver);
    bGood &= TestTrue(TEXT("A08 queues one free whole-effect share of the named Q skill"), Queued.Num() == 1
        && Queued[0].Action.Entry == ELDCombatEntry::Q && Queued[0].Action.Source.DefinitionId == FName(Named)
        && Queued[0].Action.bAutoRecast && Queued[0].Action.bWholeEffectShare && !Queued[0].Action.bEmpowered
        && Queued[0].Action.AutoRecastScaleBp == CardTerms.FistSkillShareBp && Queued[0].DueMs == 1000);
    if (!Drain(*this, F)) { return false; }
    const int64 BeforeP2 = Body.Resources.MomentumP2;
    FString Error;
    if (!TestTrue(TEXT("The release runs: ") + Error, FAccess::RunAutoRecasts(*F.Driver, 1000, Error))) { return false; }
    bGood &= TestTrue(TEXT("A08 releases the skill while it is on cooldown"), !FAccess::Projectiles(*F.Driver).IsEmpty());
    bGood &= TestEqual(TEXT("A08 pays no momentum"), Body.Resources.MomentumP2, BeforeP2);
    bGood &= TestTrue(TEXT("A08 leaves the skill's cooldown as it was"), Record.Tracks.ContainsByPredicate([Named](const FLDCombatTrack& Row)
    { return Row.DefinitionId == FName(Named) && Row.ReadyAtMs == 100000; }));
    // Another third step inside CARDS.FistSkillCooldownSec casts nothing; one after it casts again.
    if (!Third(1000 + CardTerms.FistSkillCooldownMs - 1)) { return false; }
    bGood &= TestEqual(TEXT("A08 waits its own interval"), FAccess::AutoRecasts(*F.Driver).Num(), 0);
    if (!Third(1000 + CardTerms.FistSkillCooldownMs)) { return false; }
    bGood &= TestEqual(TEXT("A08 casts again once its interval passed"), FAccess::AutoRecasts(*F.Driver).Num(), 1);
    return bGood;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA13Test, "Lockdown.Rules.Combat.Cards.A13",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA13Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_muscle_memory"), ELDDemoEffectOp::HitGrowth, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK07Test, "Lockdown.Rules.Combat.Cards.K07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_crowd_hit"), ELDDemoEffectOp::Reshape, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK14Test, "Lockdown.Rules.Combat.Cards.K14",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK14Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_held_breath"), ELDDemoEffectOp::ShieldSpend, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA05Test, "Lockdown.Rules.Combat.Cards.A05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_long_arm"), ELDDemoEffectOp::BasicProjectile, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            // Each copy adds its 330 cm to the basic range (the flight itself starts at the landing).
            const FLDDemoRational& Range = F.Body(Holder).AttributeProjection.Final.AttackRangeCm;
            const double Cm = Range.Denominator > 0 ? double(Range.Numerator) / double(Range.Denominator) : 0.;
            const FLDDemoRational& Approved = F.Catalog->Get().Parameters.AttackRangeCm.Base;
            const double Base = double(Approved.Numerator) / double(FMath::Max<int64>(Approved.Denominator, 1));
            return TestTrue(FString::Printf(TEXT("A05 x%d: range %.0f (base %.0f)"), Copies, Cm, Base),
                FMath::IsNearlyEqual(Cm, FMath::Min(Base + 330. * Copies, 1000.), 0.5));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK10Test, "Lockdown.Rules.Combat.Cards.K10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_long_reach"), ELDDemoEffectOp::Reshape, ELDCardTargetKind::Skill},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FLDCombatActiveTerms Plain, Terms;
            if (!ActiveTerms(*this, F, CardHost, Plain) || !HostTerms(*this, F, Holder, Terms)) { return false; }
            const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : 0.; };
            // Copies add +30% each to the cast range of a unit host.
            return TestTrue(FString::Printf(TEXT("K10 x%d: range %.1f -> %.1f"), Copies, Cm(Plain.Target.RangeCm), Cm(Terms.Target.RangeCm)),
                FMath::IsNearlyEqual(Cm(Terms.Target.RangeCm), Cm(Plain.Target.RangeCm) * (1. + .3 * Copies), .01));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD07Test, "Lockdown.Rules.Combat.Cards.D07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_head_down"), ELDDemoEffectOp::DashRam, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FLDCombatActiveTerms Terms;
            FString Error;
            if (!TestTrue(TEXT("The D dash compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection,
                SourceOf(ELDCombatSourceKind::Innate, TEXT("innate_dash")), Terms, Error))) { return false; }
            return TestEqual(FString::Printf(TEXT("D07 x%d: the dash runs +60%% for the first copy, 65%% of it for another"), Copies),
                Terms.DashScaleBp, int64(10000 + CopiesTotal(6000, Copies)));
        });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillPowerAndCardGrowthTest, "Lockdown.Rules.Combat.SkillPowerAndCardGrowth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillPowerAndCardGrowthTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }

    // 1. A skill's coefficient reads skill power (AP) only, however much attack damage its caster has.
    FLDDamageEvaluationInput Skill;
    Skill.Definition.Emplace(5000, 0, 6000);
    Skill.HitClass = ELDCombatHitClass::Ability;
    Skill.bCritical = false;
    Skill.SourceADP2 = 50000;
    Skill.SourceAPP2 = 10000;
    Skill.TargetResistanceP2 = 0;
    Skill.TargetHPP2 = 50000;
    Skill.TargetShieldP2 = 0;
    Skill.bTargetProtected = false;
    const auto SkillEval = LDTactical::EvaluateDamage(Skill, *F.Catalog);
    TestTrue(TEXT("Skill damage adds AP * ap_ratio and nothing for AD (50 + 60 = 110)"),
        SkillEval.IsSuccess() && SkillEval.Value->DamageP2 == 11000);

    // 2. card_muscle_memory (A13) grows AttackSpeedBonusRatio in CardGrowth without InputDomain rejection.
    FLDAttributeBuildValues BaseMuscleValues(6, {});
    BaseMuscleValues.Cards.Add({FName(TEXT("card_muscle_memory")), 1, ELDCardTargetKind::Body});
    FLDAttributeBuildValues GrownMuscleValues = BaseMuscleValues;
    FLDDemoStatBonus GrownAS;
    GrownAS.Stat = ELDDemoBonusStat::AttackSpeedBonusRatio;
    GrownAS.Amount = 400;
    GrownMuscleValues.CardGrowth.Add(GrownAS);
    const auto BaseMuscle = LDAttributeProjection::Project(BaseMuscleValues, *F.Catalog);
    const auto GrownMuscle = LDAttributeProjection::Project(GrownMuscleValues, *F.Catalog);
    TestTrue(TEXT("card_muscle_memory CardGrowth AttackSpeedBonusRatio projects cleanly and increases attack speed"),
        BaseMuscle.IsSuccess() && GrownMuscle.IsSuccess()
        && GrownMuscle.Value->Final.AttackSpeed.Numerator * BaseMuscle.Value->Final.AttackSpeed.Denominator
            > BaseMuscle.Value->Final.AttackSpeed.Numerator * GrownMuscle.Value->Final.AttackSpeed.Denominator);
    return true;
}

// ---- Stat milestones (APP_SPEC §4): each tier's combat rule on Combat's body records, the holder's tier set directly.
namespace LDBuildPrimitivesTests
{
void SetTier(FLDBodyCombatState& Body, ELDMilestoneStat Stat, int32 Tier)
{
    Body.BuildProjection.Milestones.Tiers[int32(Stat)] = uint8(Tier);
    Body.AttributeProjection.Milestones = Body.BuildProjection.Milestones;
}

const FLDDemoMilestoneParameters& MilestoneTerms(const FFixture& F) { return F.Catalog->Get().Parameters.Milestone; }
}

// Saved gate and real admission, windup, contact, motion and capture.
bool FLDBuildPrimitivesAccess::RunDeliveryCards(FAutomationTestBase& Test)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(Test, true, true)) { return false; }
    auto& Mode = *F.Mode;
    auto& Driver = *F.Driver;
    auto* Registry = F.World->GetSubsystem<ULDMapRegistry>();
    const FName GateId(TEXT("final_delivery_0"));
    const FLDMapBinding* Binding = Registry->Resolve(GateId, Registry->Generation);
    FString Error;
    if (!Test.TestNotNull(TEXT("Registered delivery gate"), Binding)
        || !Mode.Vision->Sight.Build(*Registry->GetGeometry(), Registry->Revision(), F.Catalog->Get().Parameters.VisionRadiusCm,
            F.Catalog->Get().Parameters.VisionRange, Error, F.World, nullptr, true)
        || !LDCaptureCircle::Resolve(*Registry, *F.Catalog, Mode.CaptureCircle, Error)
        || !FLDShowdownParameters::FromContent(F.Catalog->Get().Parameters, Mode.ShowdownRules, Error))
    { Test.AddError(Error); return false; }
    F.Origin = Binding->Position;
    auto* Attacker = F.World->SpawnActor<ALDPlayerController>();
    auto* Defender = F.World->SpawnActor<ALDPlayerController>();
    if (!Attacker || !Defender) { Test.AddError(TEXT("Missing delivery controllers")); return false; }
    const auto& P = Mode.ShowdownRules;
    const FLDTurfGate Gate{GateId, FVector2D(F.Origin), P.DeliveryRadiusCm};
    Mode.GameState = F.World->SpawnActor<ALDGameState>();
    F.World->CopyGameState(&Mode, Mode.GameState);
    Mode.bDemoWorld = Mode.bEntryAccepted = Mode.bAuthorityInitialized = true;
    SetMatch(Mode);
    Mode.MatchPhase = ELDMatchPhase::CaptureOpen;
    Mode.AuthorityStep = {Mode.MatchContext, 1, 0, 0};
    F.Now(0);
    const TCHAR* Q = TEXT("craft_q_directional");
    const FCard Heavy{TEXT("build_heavy"), ELDCardTargetKind::Skill, FName(Q)};
    const FCard Run{TEXT("build_run_hit"), ELDCardTargetKind::Skill, FName(Q)};
    const FCard Snare{TEXT("build_snare"), ELDCardTargetKind::Skill, FName(Q)};
    const FCard Skid{TEXT("build_skid"), ELDCardTargetKind::Skill, FName(Q)};
    const FCard Juggle{TEXT("build_juggle"), ELDCardTargetKind::Skill, FName(Q)};
    enum class EFollow { None, React, SetUp, LastInstant, TooLate, Blocked };
    int64 PlainFollowP2 = 0, PlainGroundP2 = 0;
    // Review1-D: how far the precast W baseline (one push, no 补一脚) carried the carrier.
    double PlainPrecastPushCm = 0;
    // PinStunMs (Phase 2C, D0): at contact a wall pins the carrier (0) or, with an upgrade, stuns it that long; -1: no wall.
    const auto Trial = [&](const TCHAR* Label, TArray<FCard> Cards, double Offset, bool bShield, bool bScores,
        const TCHAR* Defence = nullptr, EFollow Follow = EFollow::None, int64 WalkMs = 0, int64 PinStunMs = -1)
    {
        const auto Caster = F.AddBody(), Target = F.AddBody();
        const FGuid Id = Target.Victim.EntityId;
        ALDCharacter* Blocker = nullptr;
        ON_SCOPE_EXIT
        {
            if (Blocker) { Blocker->Destroy(); }
            ResetObservation(Mode); Mode.CaptureTracks.Reset(); Mode.RosterOrder.Reset();
            ClearWorld(Driver);
            for (const auto& Ref : {Caster, Target})
            {
                ALDCharacter& Actor = F.Actor(Ref);
                Driver.Bodies.Remove(&Actor); Driver.Records.Remove(Ref.Victim.EntityId);
                F.Actors.Remove(Ref.Victim.EntityId);
                Actor.Destroy();
            }
        };
        for (const auto& Ref : {Caster, Target})
        { if (!F.Actor(Ref).ConfigureDemoMovement(*F.Catalog, Error)) { Test.AddError(Error); return false; } }
        // At 4,000 cm/s the directional Q needs about 76 ms to reach a body 400 cm away, one authority step more than the old
        // near-instant flight: it is pressed one step earlier (Flight) so contact stays two seconds into the reading. A ground
        // W precast before it (windup and delay 600 ms) would land in the same step as a Q pressed after its windup, so those
        // trials shoot from just outside the gate instead, close enough for the flight to land within the step.
        const bool bPrecast = Follow == EFollow::SetUp;
        F.Place(Caster, bPrecast ? 255. : 400. - Offset + .24 * WalkMs, 0.);
        F.Place(Target, -Offset, 0.);
        const FVector StartFoot = F.Foot(Target);
        if (Follow == EFollow::Blocked)
        {
            Blocker = F.World->SpawnActor<ALDCharacter>();
            if (!Blocker || !Blocker->ConfigureDemoMovement(*F.Catalog, Error)) { Test.AddError(Error); return false; }
            Blocker->SetActorLocation(F.Actor(Target).GetActorLocation() - FVector(175., 0., 0.));
        }
        TArray<FLDObservedUnitView> Units;
        if (!BindReactionObserver(Mode, *Attacker, {{Caster, &F.Actor(Caster)}, {Target, &F.Actor(Target)}}, Error, &Units)
            || Units.Num() != 1) { Test.AddError(TEXT("No observed carrier: ") + Error); return false; }
        Mode.AuthorityStep.Match = Mode.MatchContext;
        Mode.Contenders.Add(Defender).Session = Id;
        const bool bSnare = Cards.ContainsByPredicate([](const FCard& Card) { return FName(Card.Id) == TEXT("build_snare"); });
        const bool bJuggle = Cards.ContainsByPredicate([](const FCard& Card) { return FName(Card.Id) == TEXT("build_juggle"); });
        // Phase 2E 滞空托举: the juggle host's push slides its card's extend longer, so every follow-up comes as much later.
        int64 Lift = 0;
        if (const FLDDemoCardDefinition* Lifter = bJuggle ? F.Catalog->Get().Cards.FindByPredicate([](const FLDDemoCardDefinition& Row)
            { return Row.Id == TEXT("build_juggle"); }) : nullptr)
        {
            for (const FLDDemoEffectDefinition& Effect : Lifter->Effects) { if (Effect.GetOp() == ELDDemoEffectOp::Juggle) { Lift = Effect.ExtraDurationMs; } }
        }
        const bool bLock = bSnare && Defence;
        const TCHAR* Host = bLock ? TEXT("craft_q_targeted") : Q;
        const TCHAR* W = Follow == EFollow::SetUp ? TEXT("craft_w_ground") : TEXT("craft_w_directional");
        for (FCard& Card : Cards) { Card.Active = FName(Host); }
        const TCHAR* Self = TEXT("craft_q_self");
        TArray<FCard> Protection;
        if (Defence) { Protection.Add({Defence, ELDCardTargetKind::Skill, FName(Self)}); }
        if (!InstallCards(Test, F, Caster, 6, Cards) || !InstallCards(Test, F, Target, 16, Protection)) { return false; }
        // The juggle comparisons keep the caster's stat points equal across trials: the juggle card's own point would otherwise
        // grow the follow-up blank's five-stat term (白板五维线性共鸣) on top of the juggle factor.
        F.Body(Caster).AttributeProjection.StatPoints = LDMilestones::FStatPoints();
        const auto Equip = [&](const FLDCombatBodyRef& Ref, const TCHAR* Active, ELDCombatEntry Entry)
        {
            auto& Record = Driver.Records.FindChecked(Ref.Victim.EntityId);
            Record.Projection = F.Body(Ref).AttributeProjection;
            Record.Build.Actives.Add({FName(Active), Entry});
            TrackOf(F, Ref, Active, 0);
            F.Body(Ref).Resources.MomentumP2 = F.Catalog->Get().Parameters.Momentum.MaxP2;
        };
        Equip(Caster, Host, ELDCombatEntry::Q);
        if (Follow != EFollow::None) { Equip(Caster, W, ELDCombatEntry::W); }
        if (Defence) { Equip(Target, Self, ELDCombatEntry::Q); }
        auto& Victim = F.Body(Target);
        Victim.Resources.HpP2 = Victim.Resources.MaxHpP2 = Victim.AttributeProjection.Final.MaxHPP2;
        if (bShield)
        {
            SetTier(Victim, ELDMilestoneStat::ThickSkin, LDMilestones::TopTier);
            if (!GrantShield(Driver, Victim, Victim.Resources.MaxHpP2, Mode.GetAuthorityNowMs(), Error)) { return false; }
        }
        const int64 Start = Mode.GetAuthorityNowMs() + 50;
        auto& Rush = Mode.TurfRush;
        if (!Rush.Begin({P.WinScore, P.DeliverMs, P.EmblemLifeMs, P.PickupRadiusCm}, {Gate}, Error)
            || !Mode.CaptureReducer.Begin(0, P.SprayMs, Error)) { return false; }
        for (const auto& Ref : {Caster, Target})
        {
            ALDCharacter& Actor = F.Actor(Ref);
            auto* Move = CastChecked<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
            Move->bRunPhysicsWithNoController = true;
            Move->SetComponentTickEnabled(false);
            Move->SetMovementMode(MOVE_Walking);
            Move->FindFloor(Actor.GetActorLocation(), Move->CurrentFloor, false);
            Move->SetBaseFromFloor(Move->CurrentFloor);
            if (!Test.TestTrue(TEXT("Trial starts on walkable ground"), Move->CurrentFloor.IsWalkableFloor())) { return false; }
            BindMotion(Mode, Ref, Actor);
            Mode.BeginLifeMotion(Mode.Lives.FindChecked(Ref.Victim.EntityId), Ref, Actor);
            Mode.RosterOrder.Add(Ref.Victim.EntityId);
            Mode.CaptureTracks.Add(Ref.Victim.EntityId, {Ref, false, Mode.AuthorityStep.StepSerial, 0});
            FLDCaptureEvent Joined;
            Joined.Kind = ELDCaptureEventKind::Joined; Joined.Body = Ref; Joined.Phase = ELDCommitPhase::RespawnsAndWorld;
            if (!FLDCaptureEventTime::FromMs(Start - 1, Joined.Time, Error) || !Mode.CaptureReducer.Enqueue(Joined, Error)) { return false; }
        }
        if (!Mode.CaptureReducer.CloseBoundary(Start - 1, Error)) { return false; }
        TArray<FLDTurfEvent> Events;
        Rush.Mint(Id, F.Foot(Target), Start, Events);
        const int64 Due = Start + P.DeliverMs;
        int64 HitAt = 0, BrokenAt = 0, FollowAt = 0, FollowDamage = 0, Granted = 0;
        FLDRunUpSample Sample;
        uint64 Sequence = 0;
        const bool bVanish = Defence && FName(Defence) == TEXT("build_vanish");
        double PushCm = 0;
        const int64 End = (Follow == EFollow::LastInstant || Follow == EFollow::TooLate) ? Start + 3000 + Lift
            : (Follow == EFollow::React || Follow == EFollow::Blocked) ? FMath::Max(Due, Start + 2050 + Lift + 500) : Due;
        const int64 Flight = bLock || bPrecast ? 0 : 50;
        // Phase 2C: a heavy Q (its 200 cm push or its stun) winds up its commitment window. It is pressed earlier by the whole
        // steps its windup grew, so its release falls in the same authority step and contact stays two seconds into the reading.
        int64 EarlierMs = 0;
        {
            const FLDDemoAbilityDefinition* QAbility = nullptr;
            FLDCombatActiveTerms QTerms;
            if (!F.Catalog->FindAbilityByName(FName(Host), QAbility, Error) || !QAbility
                || !Driver.ActiveOf(Driver.Records.FindChecked(Caster.Victim.EntityId), SourceOf(ELDCombatSourceKind::Learned, Host),
                    QAbility, QTerms)) { Test.AddError(TEXT("The trial Q compiles: ") + Error); return false; }
            int64 RawWindupMs = QAbility->WindupMs;
            FLDDemoAbilityValues Folded;
            for (const FCard& Card : Cards)
            {
                const FLDDemoCardDefinition* Def = nullptr;
                if (!F.Catalog->FindCardByName(FName(Card.Id), Def, Error) || !Def
                    || !LDSkillCraft::AddCopy(QAbility->Target.Mode, Def->Effects, Folded, RawWindupMs, Error))
                { Test.AddError(TEXT("The trial Q's cards fold: ") + Error); return false; }
            }
            EarlierMs = FMath::Max<int64>(QTerms.WindupMs - RawWindupMs, 0) / 50 * 50;
        }
        const int64 PressMs = (bSnare && !bLock ? 1650 : 1750) - Flight - EarlierMs;
        for (int64 At = Start; At <= End; At += 50)
        {
            F.World->Tick(LEVELTICK_TimeOnly, .055f);
            if (Mode.BeginAuthorityStep(Driver, Mode.MatchContext, At) != ELDCommitReject::None
                || !Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Motion, [&](const auto& Permit)
                {
                    for (const auto& Ref : {Caster, Target})
                    {
                        auto* Move = CastChecked<ULDCharacterMovementComponent>(F.Actor(Ref).GetCharacterMovement());
                        // Continue a partial run through windup: the push must still use the earlier admission sample.
                        const bool bWalk = Ref == Caster && WalkMs > 0 && At - Start > PressMs - WalkMs
                            && At - Start <= PressMs + (WalkMs == 500 ? 200 : 0);
                        if (!Move->AdvanceAuthorityMovement(Mode.AuthorityStep, Ref, bWalk ? -FVector::ForwardVector : FVector::ZeroVector, Permit, Error)) { return false; }
                    }
                    return true;
                }, Error)
                || !Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Actions, [&](const auto& Permit)
                {
                    const int64 Time = At - Start;
                    const bool bDefend = Defence && Time == 1750 - Flight;
                    const bool bFollow = ((Follow == EFollow::React || Follow == EFollow::Blocked) && Time == 2050 + Lift)
                        || (Follow == EFollow::SetUp && Time == 1450)
                        || (Follow == EFollow::LastInstant && Time == 2650 + Lift - Flight) || (Follow == EFollow::TooLate && Time == 2700 + Lift - Flight);
                    if (bFollow || bDefend || Time == PressMs)
                    {
                        const auto Press = [&](const FLDCombatBodyRef& Ref, ELDCombatTargetKind Kind)
                        {
                            auto& Record = Driver.Records.FindChecked(Ref.Victim.EntityId);
                            FLDCombatActionRequest Request;
                            Request.Generation = Mode.MatchContext.Generation;
                            Request.Life = Ref.Victim.Life;
                            Request.DirectSequence = ++Sequence;
                            Request.ExpectedSourceRevision = Record.SourceRevision;
                            Request.Entry = bFollow ? ELDCombatEntry::W : ELDCombatEntry::Q;
                            Request.Target.Kind = Kind;
                            if (Kind == ELDCombatTargetKind::Unit)
                            { Request.Target.Observed = Units[0].Handle; Request.Target.ObservationEpoch = Units[0].ObservationEpoch; }
                            else if (Kind == ELDCombatTargetKind::Point) { Request.Target.Point = F.Foot(Target) - FVector(100., 0., 0.); }
                            else { Request.Target.Direction = Ref == Caster ? -FVector::ForwardVector : FVector::ForwardVector; }
                            FLDCombatActionReceipt Receipt;
                            if (!Driver.ProcessDirect(Record, Request, Permit, Receipt, Error)) { return false; }
                            if (Receipt.Reject != ELDCombatReject::None)
                            { Error = FString::Printf(TEXT("Input refused: %d"), int32(Receipt.Reject)); return false; }
                            Driver.StoreReceipt(Record, Request, Receipt);
                            if (Ref == Caster && F.Body(Ref).Action) { Sample = F.Body(Ref).Action->RunUp; }
                            return true;
                        };
                        if (bDefend && !Press(Target, ELDCombatTargetKind::Self)) { return false; }
                        if ((bFollow || Time == PressMs) && !Press(Caster, bFollow && Follow == EFollow::SetUp ? ELDCombatTargetKind::Point
                            : bLock ? ELDCombatTargetKind::Unit : ELDCombatTargetKind::Direction)) { return false; }
                    }
                    return Driver.ReleaseDue(Permit, Error);
                }, Error)
                || !Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Effects, [&](const auto&)
                {
                    if (!AdvanceSkillContent(Driver, At, Error) || !AdvanceProjectiles(Driver, Error) || !Driver.AdvanceCards(At, Error))
                    {
                        Test.AddError(FString::Printf(TEXT("Shot from %s toward %s, sight %s to %s"), *F.Foot(Caster).ToString(),
                            *F.Foot(Target).ToString(), *Mode.Vision->Sight.MinCm().ToString(), *Mode.Vision->Sight.MaxCm().ToString()));
                        return false;
                    }
                    Granted = FMath::Max(Granted, Victim.Resources.ShieldP2);
                    if (PinStunMs >= 0 && At - Start == 2000)
                    {
                        FLDCombatKnockbackImpact Wall;
                        Wall.EffectId = FGuid::NewGuid();
                        Wall.Holder = Caster;
                        Wall.CreditOwner = Caster.Victim.EntityId;
                        Wall.PushSource = SourceOf(ELDCombatSourceKind::Learned, Host);
                        Wall.WallStunMs = PinStunMs;
                        if (!Driver.PinOnWall(Victim, F.Actor(Target), Wall, 120., ELDWallSurface::Concrete, At, Error)) { return false; }
                        if (PinStunMs == 0 && !Test.TestTrue(TEXT("The wall pins the carrier without a stun"),
                            Victim.PinnedUntilMs > At && Victim.Stuns.IsEmpty())) { return false; }
                    }
                    const int64 Before = Victim.Resources.HpP2;
                    if (const auto* Hit = PendingOn(F, Target))
                    {
                        if (Hit->Source.DefinitionId == FName(W)) { FollowAt = At; }
                        else { HitAt = At; PushCm = Hit->KnockbackCm; }
                    }
                    if (!ApplyPendingHits(Driver, At, Error)) { return false; }
                    if (FollowAt == At) { FollowDamage = Before - Victim.Resources.HpP2; }
                    return true;
                }, Error)
                || !Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Capture, [&](const auto& Permit)
                    { return Mode.ExecuteCapturePhase(Permit, Error); }, Error)
                || !Mode.ExecuteAuthorityPhase(Driver, ELDCommitPhase::Close, [&](const auto& Permit)
                    { return Mode.ExecuteClosePhase(Permit, Error); }, Error)
                || !Mode.FinishAuthorityStep(Driver, Error))
            { Test.AddError(FString::Printf(TEXT("%s at %lld: %s"), Label, At, *Error)); return false; }
            if (!BrokenAt && At < Due && Rush.GetDeliveries().FindRef(Id).DueAtMs != Due) { BrokenAt = At; }
        }
        const double Radius = FVector::Dist2D(F.Foot(Target), F.Origin);
        if (WalkMs)
        {
            Test.AddInfo(FString::Printf(TEXT("walk=%lld net=%.2f speed=%.2f"), WalkMs, Sample.NetCm, Sample.SpeedCmPerSec));
            const double Bonus = Sample.SpeedCmPerSec * .30 * FMath::Min(Sample.NetCm / 240., 1.);
            Test.TestTrue(TEXT("Push uses admission speed and net walk"), Sample.NetCm > 0 && FMath::Abs(PushCm - 200. - Bonus) <= .01);
            Test.TestEqual(TEXT("Successful release consumes the walk"), F.Body(Caster).RunUp.NetCm(double(Due)/1000.,1500), 0.);
        }
        Test.AddInfo(FString::Printf(TEXT("%s: offset=%.1f push=%.2f radius=%.2f hit=%lld break=%lld score=%d shield=%lld"),
            Label, Offset, PushCm, Radius, HitAt ? HitAt - Start : -1, BrokenAt ? BrokenAt - Start : -1, Rush.GetScore(Id), Victim.Resources.ShieldP2));
        if (bVanish)
        {
            const auto& Recent = Driver.Records.FindChecked(Caster.Victim.EntityId).Recent;
            Test.TestTrue(TEXT("Retreat breaks an admitted lock but exits the gate"), !HitAt && Radius > Gate.RadiusCm
                && !Recent.IsEmpty() && Recent.Last().Receipt.Reject == ELDCombatReject::LockMissBroken);
        }
        else { Test.TestEqual(TEXT("Contact after two seconds of reading"), HitAt - Start, int64(2000)); }
        if (Defence && FName(Defence) == TEXT("build_guard")) { Test.TestTrue(TEXT("Guard gives a real shield"), Granted > 0); }
        if (Follow != EFollow::None)
        {
            Test.AddInfo(FString::Printf(TEXT("%s: follow=%lld after push, damageP2=%lld, momentumP2=%lld"), Label,
                FollowAt - HitAt, FollowDamage, F.Body(Caster).Resources.MomentumP2));
            Test.TestTrue(TEXT("The second skill lands"), FollowAt > HitAt && FollowDamage > 0);
            const bool bEarly = Follow == EFollow::SetUp;
            int64& Plain = bEarly ? PlainGroundP2 : PlainFollowP2;
            if (!bJuggle) { Plain = FollowDamage; if (bEarly) { PlainPrecastPushCm = FVector::Dist2D(F.Foot(Target), StartFoot); } }
            else
            {
                const bool bLate = Follow == EFollow::React || Follow == EFollow::LastInstant;
                if (Follow == EFollow::Blocked) { Test.TestTrue(TEXT("A body physically stops the first push"), Radius < 190.); }
                // 空中换招再推一把 (Review1-D): the airborne push takes over the stretched slide, so 补一脚 never carries less.
                if (bEarly) { Test.TestTrue(TEXT("A juggle host's whole push is no shorter than without 补一脚"), PlainPrecastPushCm > 0
                    && FVector::Dist2D(F.Foot(Target), StartFoot) >= PlainPrecastPushCm - 1.); }
                if (Follow == EFollow::LastInstant || Follow == EFollow::TooLate)
                { Test.TestEqual(TEXT("Contact relative to natural stop"), FollowAt - HitAt - 200 - Lift, int64(bLate ? 750 : 800)); }
                Test.TestTrue(TEXT("Only the airborne follow-up adds a second push"),
                    Victim.KnockbackSerial == (bEarly ? 2 : 1));
                Test.TestTrue(TEXT("Compare the same delivery with and without juggle"),
                    Plain > 0 && FMath::Abs(FollowDamage - Plain * (bEarly ? 1.5 : bLate ? 1.25 : 1.)) <= 1.);
            }
        }
        Test.TestTrue(Label, bScores ? Rush.GetScore(Id) == 1 && !BrokenAt : Rush.GetScore(Id) == 0 && BrokenAt && Rush.IsCarrying(Id));
        if (bShield) { Test.TestTrue(TEXT("The shield still qualifies after damage"), Driver.HoldsChannelAgainstControl(Id)); }
        if (PushCm > 0 && !bScores) { Test.TestTrue(TEXT("Only actual exit breaks a push"), BrokenAt > HitAt && Radius > Gate.RadiusCm); }
        return true;
    };
    return Trial(TEXT("Bare directional Q"), {}, 0., false, true)
        // D0: a wall pin is no Stun and keeps the read; only an upgraded pin (a true stun) breaks it, unless 盾在人在 holds it.
        && Trial(TEXT("Wall pin keeps the read"), {}, 0., false, true, nullptr, EFollow::None, 0, 0)
        && Trial(TEXT("Upgraded wall pin breaks the read"), {}, 0., false, false, nullptr, EFollow::None, 0, 600)
        && Trial(TEXT("Shield holds an upgraded wall pin"), {}, 0., true, true, nullptr, EFollow::None, 0, 600)
        && Trial(TEXT("Heavy from centre"), {Heavy}, 0., false, true)
        && Trial(TEXT("Heavy inward"), {Heavy}, -100., false, true)
        && Trial(TEXT("Heavy from outside shoulder"), {Heavy}, 100., false, false)
        && Trial(TEXT("Heavy near centre"), {Heavy}, 30., false, true)
        && Trial(TEXT("Heavy with run-up standing"), {Heavy, Run}, 30., false, true)
        && Trial(TEXT("Heavy with run-up partial"), {Heavy, Run}, 30., false, false, nullptr, EFollow::None, 500)
        && Trial(TEXT("Heavy with run-up full"), {Heavy, Run}, 0., false, false, nullptr, EFollow::None, 1150)
        && Trial(TEXT("Run-up still inside from centre"), {Heavy, Run}, 0., false, true)
        && Trial(TEXT("Snare at centre"), {Snare}, 0., false, false)
        && Trial(TEXT("Shield holds the snare"), {Snare}, 0., true, true)
        && Trial(TEXT("Shield cannot hold an exit"), {Heavy, Run}, 30., true, false, nullptr, EFollow::None, 1150)
        && Trial(TEXT("Heavy with skid"), {Heavy, Skid}, 0., false, false)
        && Trial(TEXT("Heavy with juggle, no follow-up"), {Heavy, Juggle}, 0., false, true)
        && Trial(TEXT("Stance vs push"), {Heavy}, 100., false, true, TEXT("build_stance"))
        && Trial(TEXT("Stance vs locked stun"), {Snare}, 0., false, false, TEXT("build_stance"))
        && Trial(TEXT("Guard vs push"), {Heavy}, 100., false, false, TEXT("build_guard"))
        && Trial(TEXT("Guard vs locked stun"), {Snare}, 0., false, false, TEXT("build_guard"))
        && Trial(TEXT("Guard vs damage"), {}, 0., false, true, TEXT("build_guard"))
        && Trial(TEXT("Retreat vs locked stun"), {Snare}, 0., false, false, TEXT("build_vanish"))
        && Trial(TEXT("Reaction W baseline"), {Heavy}, 0., false, true, nullptr, EFollow::React)
        && Trial(TEXT("Reaction W juggle"), {Heavy, Juggle}, 0., false, true, nullptr, EFollow::React)
        && Trial(TEXT("Blocked W juggle"), {Heavy, Juggle}, 0., false, true, nullptr, EFollow::Blocked)
        && Trial(TEXT("Last W juggle"), {Heavy, Juggle}, 0., false, true, nullptr, EFollow::LastInstant)
        && Trial(TEXT("Expired W juggle"), {Heavy, Juggle}, 0., false, true, nullptr, EFollow::TooLate)
        // Review1-A: a 200 cm push is below COMBAT.CommitDisplaceCm, so the heavy Q keeps its quick windup and a ground W pressed
        // before it still lands first to set up the juggle (a second push, 1.5x damage). Phase 2E 滞空托举 slides the host's push
        // 0.25 s longer; the airborne follow-up takes over that slide (Review1-D) and the pair carries the carrier about 246 cm,
        // as without the stretch: inside the 250 cm circle from the centre, carried out from 30 cm off centre.
        && Trial(TEXT("Precast W baseline"), {Heavy}, 0., false, true, nullptr, EFollow::SetUp)
        && Trial(TEXT("Precast W juggle"), {Heavy, Juggle}, 0., false, true, nullptr, EFollow::SetUp)
        && Trial(TEXT("Precast W juggle off centre"), {Heavy, Juggle}, 30., false, false, nullptr, EFollow::SetUp);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWaveRelayTest, "Lockdown.Rules.Combat.Cards.WaveRelay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDWaveRelayTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using E = ELDCombatElement;
    using R = ELDCombatReaction;
    const TCHAR* Q = TEXT("craft_q_directional");
    const TCHAR* W = TEXT("craft_w_directional");
    const TCHAR* Last = TEXT("craft_e_directional");
    struct FSequence { E Held; int64 Gap; };
    for (const auto [Held, Gap] : {FSequence{E::Water, 450}, FSequence{E::Chill, 450}, FSequence{E::Water, 500}, FSequence{E::Chill, 500}})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        auto& Driver = *F.Driver;
        FString Error;
        const auto Caster = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, 1000000);
        F.Place(Caster, 120., 0.);
        F.Place(Target, 0., 0.);
        if (!InstallCards(*this, F, Caster, 16, {{TEXT("build_soak")}, {TEXT("build_frost"), ELDCardTargetKind::Skill,FName(Q)},
            {TEXT("build_spark"), ELDCardTargetKind::Skill,FName(W)}, {TEXT("build_wave"), ELDCardTargetKind::Skill,FName(W)},
            {TEXT("build_rot"), ELDCardTargetKind::Skill,FName(Last)}})) { return false; }
        auto& Body = F.Body(Target);
        auto& Self = F.Body(Caster);
        Self.Resources.MomentumP2 = F.Catalog->Get().Parameters.Momentum.MaxP2;
        auto& Record = FAccess::Records(Driver).FindChecked(Caster.Victim.EntityId);
        Record.Projection = Self.AttributeProjection;
        Record.Build.Actives = {{FName(Q), ELDCombatEntry::Q}, {FName(W), ELDCombatEntry::W}, {FName(Last), ELDCombatEntry::E}};
        const auto Fire = [&](const TCHAR* Host, ELDCombatEntry Slot, int64 At)
        {
            TrackOf(F, Caster, Host, 0);
            FLDCombatAction Action;
            Action.Kind = ELDCombatActionKind::Ability;
            Action.Entry = Slot;
            Action.Source = SourceOf(ELDCombatSourceKind::Learned, Host);
            Action.Direction = -FVector::ForwardVector;
            F.Now(At - 50);
            ELDCombatReject Reject;
            if (!FAccess::ReleaseAbility(Driver, F.Actor(Caster), Self, Action, Reject, Error) || Reject != ELDCombatReject::None)
            { AddError(FString::Printf(TEXT("%s: %d %s"), Host, int32(Reject), *Error)); return false; }
            F.Now(At);
            return FAccess::AdvanceProjectiles(Driver, Error) && FAccess::ApplyPendingHits(Driver, At, Error);
        };
        if (Held == E::Water)
        {
            auto Punch = BasicAt(Target, 1);
            Punch.ComboStep = 2;
            if (!FAccess::LandBasic(Driver, F.Actor(Caster), Self, Punch, Error) || !FAccess::ApplyPendingHits(Driver, 1000, Error))
            { AddError(Error); return false; }
        }
        else if (!Fire(Q, ELDCombatEntry::Q, 1000)) { AddError(Error); return false; }
        if (!TestTrue(TEXT("Second punch or Q left the intended mark"), Body.ElementMark.Kind == Held)) { return false; }
        if (!Fire(W, ELDCombatEntry::W, 1500)) { AddError(Error); return false; }
        const auto& Reactions = FAccess::Reactions(Driver);
        if (!TestTrue(TEXT("W caused the intended mother reaction"), Reactions.Num() == 1
            && Reactions[0].Kind == (Held == E::Water ? R::Conduct : R::Shatter))) { return false; }
        if (!Fire(Last, ELDCombatEntry::E, 1500 + Gap)) { AddError(Error); return false; }
        if (Gap < 500)
        {
            TestEqual(TEXT("A different release does not inherit the wave exemption"), Reactions.Num(), 1);
            continue;
        }
        TestTrue(TEXT("E at the exact lock boundary produces the chosen ending"), Reactions.Num() == 2
            && Reactions.Last().Kind == (Held == E::Water ? R::Frostbite : R::Methane));
        AddInfo(FString::Printf(TEXT("Wave held=%d mother=%d final=%d"), int32(Held), int32(Reactions[0].Kind), int32(Reactions.Last().Kind)));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRunUpWalkTest, "Lockdown.Rules.Combat.Cards.RunUpWalk",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDRunUpWalkTest::RunTest(const FString& Parameters)
{
    FLDRunUpHistory Walk;
    FLDNativeMotionBatch Batch;
    const auto Move = [&](double Start, double End, double X, bool bActive, bool bRoot = false)
    {
        Batch.Step.EndServerSeconds = End;
        Batch.Records.Reset();
        auto& Part = Batch.Records.AddDefaulted_GetRef();
        Part.StartServerSeconds = Start;
        Part.EndServerSeconds = End;
        Part.ToFootCm = FVector(X, 0., 0.);
        Part.bActiveWalk = bActive;
        Part.RootMotion = bRoot;
        Walk.Record(Batch, 1500);
    };
    Move(0., .5, 120., true);
    Move(.5, .7, 300., true, true);
    Move(.7, 1., 30., false);
    TestEqual(TEXT("No dash or passive movement"), Walk.NetCm(1., 1500), 120.);
    Move(1., 1.5, -120., true);
    TestEqual(TEXT("Doubling back cancels"), Walk.NetCm(1.5, 1500), 0.);
    TestEqual(TEXT("Clip only the expired half-step"), Walk.NetCm(1.75, 1500), 60.);
    TestEqual(TEXT("Standing still ages out the walk"), Walk.NetCm(3., 1500), 0.);
    Move(3., 4., 240., true);
    Walk.Reset();
    TestEqual(TEXT("A consumed walk cannot be used by a second slot"), Walk.NetCm(4., 1500), 0.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfDeliveryCardsTest, "Lockdown.Rules.TurfRush.DeliveryCards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfDeliveryCardsTest::RunTest(const FString& Parameters)
{
    return FLDBuildPrimitivesAccess::RunDeliveryCards(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestonePhysiqueTest, "Lockdown.Rules.Combat.Milestones.Physique",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestonePhysiqueTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 200000), Plain = F.AddBody(ELDVictimKind::Contender, 200000);
    FLDBodyCombatState& Body = F.Body(Holder);
    SetTier(Body, ELDMilestoneStat::Physique, 2);
    F.Now(2000);
    FString Error;
    // 存粮: a heal at full HP stores its overflow in the shield, up to its share of max HP, lasting until broken.
    const int64 CapP2 = LDMilestones::ShareP2(200000, M.StockpileShieldMaxHPBp);
    FAccess::HealSourced(*F.Driver, Body, 10000, FLDCombatSourceRef(), Error);
    bool bGood = TestEqual(TEXT("存粮 stores the overflow of a heal at full HP"), Body.Resources.ShieldP2, FMath::Min<int64>(10000, CapP2));
    bGood &= TestTrue(TEXT("存粮's shield never expires"), Body.Shield.IsSet() && Body.Shield->ExpiresAtMs == MAX_int64);
    FAccess::HealSourced(*F.Driver, Body, CapP2 * 3, FLDCombatSourceRef(), Error);
    bGood &= TestEqual(TEXT("存粮 tops the one shield up to the cap"), Body.Resources.ShieldP2, CapP2);
    // A live received share grows the grant before 存粮's room applies: the shield still stops at the cap.
    Body.Resources.ShieldP2 = CapP2 / 2;
    Body.Branch.ReceiveBp = 3000;
    Body.Branch.ReceiveUntilMs = MAX_int64;
    FAccess::HealSourced(*F.Driver, Body, CapP2 / 2, FLDCombatSourceRef(), Error);
    bGood &= TestEqual(TEXT("A received share never carries 存粮 past its cap"), Body.Resources.ShieldP2, CapP2);
    Body.Branch.ReceiveBp = 0;
    Body.Branch.ReceiveUntilMs = 0;
    FLDBodyCombatState& Other = F.Body(Plain);
    FAccess::HealSourced(*F.Driver, Other, 10000, FLDCombatSourceRef(), Error);
    bGood &= TestEqual(TEXT("Without the tier the overflow is lost"), Other.Resources.ShieldP2, int64(0));

    // 回本: HP paid for an action heals back from the damage the holder deals within the window.
    Body.Resources.HpP2 = 150000;
    FAccess::NoteHealthPaid(*F.Driver, Body, 30000, 2000);
    bGood &= TestTrue(TEXT("回本 records the paid HP and its window"), Body.ReclaimP2 == 30000 && Body.ReclaimUntilMs == 2000 + M.ReclaimMs);
    if (!TestTrue(TEXT("The holder's hit lands: ") + Error, F.Apply(FFixture::Hit(Holder, Plain, 2000), Error))) { return false; }
    bGood &= TestEqual(TEXT("回本 heals the damage dealt back"), Body.Resources.HpP2, int64(152000));
    bGood &= TestEqual(TEXT("回本's pool shrinks by what came back"), Body.ReclaimP2, int64(28000));
    F.Now(2000 + M.ReclaimMs);
    if (!TestTrue(TEXT("Milestones advance"), FAccess::AdvanceMilestones(*F.Driver, 2000 + M.ReclaimMs, Error))) { return false; }
    bGood &= TestEqual(TEXT("回本 lapses at the end of its window"), Body.ReclaimP2, int64(0));

    // Losing the tiers ends what they own at once.
    FAccess::NoteHealthPaid(*F.Driver, Body, 10000, 2000 + M.ReclaimMs);
    const FLDMilestoneTiers Before = Body.BuildProjection.Milestones;
    SetTier(Body, ELDMilestoneStat::Physique, 0);
    FAccess::DropLostMilestones(*F.Driver, Body, Before, 2000 + M.ReclaimMs);
    bGood &= TestTrue(TEXT("A lost 存粮 removes its lasting shield"), Body.Resources.ShieldP2 == 0 && !Body.Shield.IsSet());
    bGood &= TestEqual(TEXT("A lost 回本 clears its pool"), Body.ReclaimP2, int64(0));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneThickSkinTest, "Lockdown.Rules.Combat.Milestones.ThickSkin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneThickSkinTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const FLDDemoContentParameters& P = F.Catalog->Get().Parameters;
    const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 200000), Hitter = F.AddBody(ELDVictimKind::Contender, 200000);
    FLDBodyCombatState& Body = F.Body(Holder);
    SetTier(Body, ELDMilestoneStat::ThickSkin, 2);
    F.Now(2000);
    FString Error;
    // 挨揍来劲: a hostile hit grants momentum once per interval.
    const int64 GainP2 = LDMilestones::ShareP2(P.Momentum.BasicPerRefP2, M.DamagedMomentumBp);
    const int64 StartP2 = Body.Resources.MomentumP2;
    if (!F.Apply(FFixture::Hit(Hitter, Holder, 1000), Error) || !F.Apply(FFixture::Hit(Hitter, Holder, 1000), Error))
    { AddError(Error); return false; }
    bool bGood = TestEqual(TEXT("挨揍来劲 grants its momentum once within the interval"), Body.Resources.MomentumP2 - StartP2, GainP2);
    F.Now(2000 + M.DamagedMomentumIntervalMs);
    if (!F.Apply(FFixture::Hit(Hitter, Holder, 1000), Error)) { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("挨揍来劲 grants again after the interval"), Body.Resources.MomentumP2 - StartP2, 2 * GainP2);

    // 千层: a granted shield never expires and the total stays under the cap at max HP and resistance.
    const int64 NowMs = 2000 + M.DamagedMomentumIntervalMs;
    const int64 CapP2 = LDMilestones::LayersCapP2(M, Body.Resources.MaxHpP2, Body.AttributeProjection.Final.ResistP2);
    if (!FAccess::GrantShield(*F.Driver, Body, CapP2 * 2, NowMs, Error)) { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("千层 caps the total shield"), Body.Resources.ShieldP2, CapP2);
    bGood &= TestTrue(TEXT("千层's shield never expires"), Body.Shield.IsSet() && Body.Shield->ExpiresAtMs == MAX_int64);

    // 盾在人在 (top tier): a shield of at least its share of max HP holds a channel against control.
    bGood &= TestFalse(TEXT("Below the top tier no channel holds"), F.Driver->HoldsChannelAgainstControl(Holder.Victim.EntityId));
    SetTier(Body, ELDMilestoneStat::ThickSkin, 3);
    const int64 NeedP2 = LDMilestones::ShareP2(Body.Resources.MaxHpP2, M.HoldShieldMaxHPBp);
    bGood &= TestTrue(TEXT("盾在人在 holds with enough shield"), Body.Resources.ShieldP2 >= NeedP2
        && F.Driver->HoldsChannelAgainstControl(Holder.Victim.EntityId));
    Body.Resources.ShieldP2 = NeedP2 - 1;
    bGood &= TestFalse(TEXT("盾在人在 breaks below its shield share"), F.Driver->HoldsChannelAgainstControl(Holder.Victim.EntityId));
    Body.Resources.ShieldP2 = CapP2;

    // Losing 千层 removes its lasting shield.
    const FLDMilestoneTiers Before = Body.BuildProjection.Milestones;
    SetTier(Body, ELDMilestoneStat::ThickSkin, 1);
    FAccess::DropLostMilestones(*F.Driver, Body, Before, NowMs);
    bGood &= TestTrue(TEXT("A lost 千层 removes its lasting shield"), Body.Resources.ShieldP2 == 0 && !Body.Shield.IsSet());
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneStrengthTest, "Lockdown.Rules.Combat.Milestones.Strength",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneStrengthTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const FLDCombatBodyRef Holder = F.AddBody(), Monster = F.AddBody(ELDVictimKind::CampMember, 100000),
        Rival = F.AddBody(ELDVictimKind::Contender, int64(1) << 40);
    F.Place(Holder, 0, 0);
    F.Place(Monster, 150, 0);
    F.Place(Rival, 0, 150);
    FLDBodyCombatState& Body = F.Body(Holder);
    SetTier(Body, ELDMilestoneStat::Strength, 1);
    // 补刀: a nearly dead monster is a certain critical; a healthy one or a contender is not.
    const int64 LowP2 = LDMilestones::ShareP2(100000, M.FinisherHPBp);
    F.Body(Monster).Resources.HpP2 = LowP2 - 1;
    bool bGood = TestTrue(TEXT("补刀 below its HP share"), FAccess::FinisherCrit(*F.Driver, Body, Monster));
    F.Body(Monster).Resources.HpP2 = LowP2;
    bGood &= TestFalse(TEXT("No 补刀 at its HP share"), FAccess::FinisherCrit(*F.Driver, Body, Monster));
    bGood &= TestFalse(TEXT("No 补刀 on a contender"), FAccess::FinisherCrit(*F.Driver, Body, Rival));
    SetTier(Body, ELDMilestoneStat::Strength, 0);
    F.Body(Monster).Resources.HpP2 = 1;
    bGood &= TestFalse(TEXT("No 补刀 without the tier"), FAccess::FinisherCrit(*F.Driver, Body, Monster));

    // 抢拍: a critical first-step basic lands as the third step and the combo starts over.
    SetTier(Body, ELDMilestoneStat::Strength, 2);
    Body.AttributeProjection.Final.CritChanceBp = 10000;
    F.Now(1000);
    FLDCombatAction Swing = BasicAt(Rival, 7);
    Swing.ComboStep = 1;
    FString Error;
    if (!TestTrue(TEXT("The critical basic lands: ") + Error, FAccess::LandBasic(*F.Driver, F.Actor(Holder), Body, Swing, Error))) { return false; }
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    bGood &= TestTrue(TEXT("抢拍 turns the critical first step into the third"), Pending.Num() >= 1 && Pending.Last().bCritical
        && Pending.Last().ComboStep == 3);
    bGood &= TestEqual(TEXT("抢拍 ends the combo"), int32(Body.ComboStep), 3);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneBrainsTest, "Lockdown.Rules.Combat.Milestones.Brains",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneBrainsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const FLDCombatBodyRef Holder = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = 1500;
    // 分期: a learned skill short of momentum may still start; innate entries and other payments never use it.
    bool bGood = TestFalse(TEXT("No 分期 without the tier"), FAccess::InstallmentApplies(*F.Driver, Body, false, false, 4000));
    SetTier(Body, ELDMilestoneStat::Brains, 2);
    bGood &= TestTrue(TEXT("分期 covers a shortfall"), FAccess::InstallmentApplies(*F.Driver, Body, false, false, 4000));
    bGood &= TestFalse(TEXT("分期 needs a shortfall"), FAccess::InstallmentApplies(*F.Driver, Body, false, false, 1500));
    bGood &= TestFalse(TEXT("分期 skips innate entries"), FAccess::InstallmentApplies(*F.Driver, Body, true, false, 4000));
    bGood &= TestFalse(TEXT("Another payment rule takes precedence"), FAccess::InstallmentApplies(*F.Driver, Body, false, true, 4000));
    bGood &= TestEqual(TEXT("分期 adds its cooldown per missing momentum, rounded up"), LDMilestones::InstallmentMs(M, 2500),
        (2500 * M.InstallmentMsPerMomentum + 99) / 100);
    {
        // The extra cooldown takes the free-skill day's cut like the skill's own cooldown.
        const int64 Shortfall = LDMilestones::InstallmentMs(M, 2500);
        int64 Plain = 0, FreeDay = 0;
        FString Error;
        bGood &= TestTrue(TEXT("分期 cooldown on an ordinary day: ") + Error,
            FAccess::InstallmentCooldownMs(*F.Driver, *F.Catalog, Body, Shortfall, false, Plain, Error));
        bGood &= TestTrue(TEXT("分期 cooldown on the free-skill day: ") + Error,
            FAccess::InstallmentCooldownMs(*F.Driver, *F.Catalog, Body, Shortfall, true, FreeDay, Error));
        bGood &= TestTrue(TEXT("The free-skill day cuts 分期's extra cooldown"), Plain > 0 && FreeDay < Plain
            && FreeDay == LDPacing::CutCooldownMs(Plain, F.Catalog->Get().Parameters.Daily.FreeSkillCooldownCutBp));
    }

    // 画地 (top tier): the holder's live zone over a circle is one contest-only claim, while the holder is alive.
    FLDCombatZone Zone;
    Zone.CreditOwner = Holder.Victim.EntityId;
    Zone.CentreCm = FVector(300, 0, 0);
    Zone.RadiusCm = 200;
    Zone.StartMs = 0;
    Zone.EndMs = 5000;
    FLDCombatZone Twin = Zone;
    Twin.CentreCm = FVector(350, 0, 0);
    FAccess::Zones(*F.Driver).Append({Zone, Twin});
    TArray<FGuid> Contests;
    F.Driver->ReadZoneContests(FVector2D(0, 0), 150, 1000, Contests);
    bGood &= TestEqual(TEXT("Below the top tier a zone claims nothing"), Contests.Num(), 0);
    {
        TArray<FGuid> Holds;
        F.Driver->ReadZoneHolds(FVector2D(0, 0), 150, 1000, {{FGuid::NewGuid(), FVector2D(300, 0)}}, Holds);
        bGood &= TestEqual(TEXT("Below the top tier a zone freezes nobody"), Holds.Num(), 0);
    }
    SetTier(Body, ELDMilestoneStat::Brains, 3);
    F.Driver->ReadZoneContests(FVector2D(0, 0), 150, 1000, Contests);
    bGood &= TestTrue(TEXT("画地 counts the owner once over the circle"), Contests.Num() == 1 && Contests[0] == Holder.Victim.EntityId);
    // On the final turf the same zone freezes the sprays of the others standing in it, never its owner's.
    const FGuid Inside = FGuid::NewGuid(), Overlap = FGuid::NewGuid(), Outside = FGuid::NewGuid();
    const TArray<TPair<FGuid, FVector2D>> Feet{{Holder.Victim.EntityId, FVector2D(300, 0)}, {Inside, FVector2D(200, 0)},
        {Overlap, FVector2D(330, 0)}, {Outside, FVector2D(800, 0)}};
    TArray<FGuid> Holds;
    F.Driver->ReadZoneHolds(FVector2D(0, 0), 150, 1000, Feet, Holds);
    bGood &= TestTrue(TEXT("画地 freezes each other contender inside the zone once, not its owner or anyone outside"),
        Holds.Num() == 2 && Holds.Contains(Inside) && Holds.Contains(Overlap));
    F.Driver->ReadZoneHolds(FVector2D(-2000, 0), 150, 1000, Feet, Holds);
    bGood &= TestEqual(TEXT("A zone away from the turf freezes nobody"), Holds.Num(), 0);
    F.Driver->ReadZoneHolds(FVector2D(0, 0), 150, 5000, Feet, Holds);
    bGood &= TestEqual(TEXT("An ended zone freezes nobody"), Holds.Num(), 0);
    F.Driver->ReadZoneContests(FVector2D(0, 0), 150, 5000, Contests);
    bGood &= TestEqual(TEXT("An ended zone claims nothing"), Contests.Num(), 0);
    F.Driver->ReadZoneContests(FVector2D(-2000, 0), 150, 1000, Contests);
    bGood &= TestEqual(TEXT("A zone away from the circle claims nothing"), Contests.Num(), 0);
    Body.bPendingDeath = true;
    F.Driver->ReadZoneContests(FVector2D(0, 0), 150, 1000, Contests);
    bGood &= TestEqual(TEXT("A dead owner's zone claims nothing"), Contests.Num(), 0);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneAgilityTest, "Lockdown.Rules.Combat.Milestones.Agility",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneAgilityTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const double StepCm = double(M.MileageDistanceCm.Numerator) / double(M.MileageDistanceCm.Denominator);
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Place(Holder, 0, 0);
    FLDBodyCombatState& Body = F.Body(Holder);
    SetTier(Body, ELDMilestoneStat::Agility, 2);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    FLDCombatTrack& Dash = Record.Tracks.AddDefaulted_GetRef();
    Dash.IssuedCooldownId = FGuid::NewGuid();
    Dash.Kind = ELDCombatSourceKind::Innate;
    Dash.DefinitionId = FName(TEXT("innate_dash"));
    Dash.ReadyAtMs = 20000;
    FString Error;
    F.Now(1000);
    // 里程: the holder's own running while the dash cools cuts its cooldown once per step of distance.
    if (!FAccess::AdvanceMilestones(*F.Driver, 1000, Error)) { AddError(Error); return false; }
    F.Place(Holder, StepCm * 2 + 10, 0);
    if (!FAccess::AdvanceMilestones(*F.Driver, 1100, Error)) { AddError(Error); return false; }
    bool bGood = TestEqual(TEXT("里程 cuts the dash once per step run"), Record.Tracks.Last().ReadyAtMs, 20000 - 2 * M.MileageCooldownCutMs);
    bGood &= TestTrue(TEXT("里程 keeps the remainder"), FMath::IsNearlyEqual(Body.MileageCm, 10., 1.));
    Body.DashUntilMs = 5000;
    F.Place(Holder, StepCm * 4, 0);
    if (!FAccess::AdvanceMilestones(*F.Driver, 1200, Error)) { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("A dash's own travel counts nothing"), Record.Tracks.Last().ReadyAtMs, 20000 - 2 * M.MileageCooldownCutMs);
    Body.DashUntilMs = 0;
    SetTier(Body, ELDMilestoneStat::Agility, 1);
    F.Place(Holder, StepCm * 6, 0);
    if (!FAccess::AdvanceMilestones(*F.Driver, 1300, Error)) { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("Without the tier running counts nothing"), Record.Tracks.Last().ReadyAtMs, 20000 - 2 * M.MileageCooldownCutMs);
    // The second and top tiers add their attack speed; losing a tier takes its share away.
    bGood &= TestTrue(TEXT("The agility tiers carry attack speed"), M.AgilityTier2AttackSpeedBp > 0 && M.AgilityTier3AttackSpeedBp > 0);
    const int64 MaxP2 = Body.Resources.MaxHpP2;
    auto HasteAt = [&](int32 Tier)
    {
        SetTier(Body, ELDMilestoneStat::Agility, Tier);
        int64 Haste = -1;
        FString HasteError;
        return LDCombatSourceRules::CardHasteBp(Body.BuildProjection, MaxP2, MaxP2, 0, F.Catalog.Get(), Haste, HasteError) ? Haste : -1;
    };
    bGood &= TestEqual(TEXT("The first tier adds no attack speed"), HasteAt(1), int64(0));
    bGood &= TestEqual(TEXT("The second tier adds its share"), HasteAt(2), M.AgilityTier2AttackSpeedBp);
    bGood &= TestEqual(TEXT("The top tier adds both shares"), HasteAt(3), M.AgilityTier2AttackSpeedBp + M.AgilityTier3AttackSpeedBp);
    bGood &= TestEqual(TEXT("Falling back a tier drops its share"), HasteAt(2), M.AgilityTier2AttackSpeedBp);
    return bGood;
}

// 千层 (thick-skin second tier): shields never run out, only break; their total caps at max HP x min(the maximum share,
// the base share + the per-resistance share x resistance), which the owner reads beside the total.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneLayersTest, "Lockdown.Rules.Combat.Milestones.Layers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneLayersTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 200000), Plain = F.AddBody(ELDVictimKind::Contender, 200000),
        Hitter = F.AddBody(ELDVictimKind::Contender, 200000);
    const auto Share = [](int64 Bp) { return LDMilestones::ShareP2(200000, Bp); };
    const int64 MidBp = M.LayersCapBaseBp + 50 * M.LayersCapPerResistBp;
    bool bGood = TestTrue(TEXT("50 resistance sits between the base and the maximum share"), MidBp > M.LayersCapBaseBp && MidBp < M.LayersCapMaxBp);
    bGood &= TestEqual(TEXT("Without resistance the cap is the base share"), LDMilestones::LayersCapP2(M, 200000, 0), Share(M.LayersCapBaseBp));
    bGood &= TestEqual(TEXT("Resistance adds its share per point"), LDMilestones::LayersCapP2(M, 200000, 5000), Share(MidBp));
    bGood &= TestEqual(TEXT("The cap stops at the maximum share"), LDMilestones::LayersCapP2(M, 200000, 100000000), Share(M.LayersCapMaxBp));

    FLDBodyCombatState& Body = F.Body(Holder);
    SetTier(Body, ELDMilestoneStat::ThickSkin, 2);
    Body.AttributeProjection.Final.ResistP2 = 5000;
    const int64 CapP2 = Share(MidBp);
    F.Now(1000);
    FString Error;
    if (!FAccess::GrantShield(*F.Driver, Body, CapP2 / 2, 1000, Error) || !FAccess::GrantShield(*F.Driver, Body, CapP2, 1000, Error))
    { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("Grants stack up to the cap"), Body.Resources.ShieldP2, CapP2);
    FAccess::ExpireShields(Body, 1000 + 3600000);
    bGood &= TestEqual(TEXT("They outlast every grant's time"), Body.Resources.ShieldP2, CapP2);
    FLDCombatOwnerView View;
    FAccess::ReadOwnerMilestones(*F.Driver, Body, 1000, View);
    bGood &= TestEqual(TEXT("The owner reads the cap beside the total"), View.ShieldCapP2, CapP2);
    FLDBodyCombatState& Other = F.Body(Plain);
    if (!FAccess::GrantShield(*F.Driver, Other, 10000, 1000, Error)) { AddError(Error); return false; }
    FAccess::ExpireShields(Other, 1000 + 3600000);
    bGood &= TestEqual(TEXT("Without the tier a shield ends at its time"), Other.Resources.ShieldP2, int64(0));
    FLDCombatOwnerView Plainly;
    FAccess::ReadOwnerMilestones(*F.Driver, Other, 1000, Plainly);
    bGood &= TestEqual(TEXT("Without the tier the owner reads no cap"), Plainly.ShieldCapP2, int64(0));

    // 存粮 with 千层 at full HP and momentum: the shield is one pool, so a pack is taken only while it is under both caps.
    SetTier(Body, ELDMilestoneStat::Physique, 1);
    Body.Resources.MomentumP2 = F.Catalog->Get().Parameters.Momentum.MaxP2;
    bGood &= TestFalse(TEXT("At the layered cap a full holder cannot spend a pack"), F.Driver->CanUseRecoveryPack(Holder));
    const int64 RoomCapP2 = FMath::Min(CapP2, Share(M.StockpileShieldMaxHPBp));
    Body.Resources.ShieldP2 = RoomCapP2;
    bGood &= TestFalse(TEXT("At 存粮's cap a full holder cannot spend a pack"), F.Driver->CanUseRecoveryPack(Holder));
    Body.Resources.ShieldP2 = RoomCapP2 - 1;
    bGood &= TestTrue(TEXT("Below both caps the pack stores its overflow"), F.Driver->CanUseRecoveryPack(Holder));
    Body.Resources.ShieldP2 = CapP2;
    SetTier(Body, ELDMilestoneStat::Physique, 0);

    // Only damage takes them off, and nothing grows them back.
    Body.AttributeProjection.Final.ResistP2 = 0;
    F.Now(1000 + 3600000);
    if (!F.Apply(FFixture::Hit(Hitter, Holder, 100), Error)) { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("Absorption without a broken layer has no break cue"), Body.Cues.LastHitFlags,
        uint8(LDObservation::ShieldAbsorbed));
    if (!F.Apply(FFixture::Hit(Hitter, Holder, CapP2 * 3 / 4), Error)) { AddError(Error); return false; }
    bGood &= TestTrue(TEXT("A hit that leaves shield standing leaves the holder's HP intact"),
        Body.Resources.ShieldP2 > 0 && Body.Resources.HpP2 == 200000);
    FLDObservedPublicFacts Observed;
    bGood &= TestTrue(TEXT("The shield is one pool: no break cue while any of it stands"),
        F.Driver->AppendObservedAction(F.Actor(Holder), 1000 + 3600000, Observed, Error)
        && Body.Cues.LastHitFlags == LDObservation::ShieldAbsorbed && Observed.HitFlags == Body.Cues.LastHitFlags);
    if (!TestTrue(TEXT("The hit lands: ") + Error, F.Apply(FFixture::Hit(Hitter, Holder, Body.Resources.ShieldP2 + 20000), Error))) { return false; }
    bGood &= TestTrue(TEXT("A hit breaks it"), Body.Resources.ShieldP2 == 0 && !Body.Shield.IsSet()
        && Body.Resources.HpP2 == 200000 - 20000);
    bGood &= TestEqual(TEXT("Emptying the whole shield is its one break cue"), Body.Cues.LastHitFlags,
        uint8(LDObservation::ShieldAbsorbed | LDObservation::ShieldBroken));
    FAccess::ExpireShields(Body, 1000 + 7200000);
    bGood &= TestEqual(TEXT("A broken shield stays broken"), Body.Resources.ShieldP2, int64(0));
    return bGood;
}

// 游斗 (agility first tier): a camp member that leashed away from a holder among its hostile sources regains at most its
// share of max HP on the way home (a full reset otherwise); the holders hear of a member that came home short.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneLeashReturnTest, "Lockdown.Rules.Combat.Milestones.LeashReturn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneLeashReturnTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const FLDCombatBodyRef Holder = F.AddBody(), Plain = F.AddBody(), Monster = F.AddBody(ELDVictimKind::CampMember, 100000);
    SetTier(F.Body(Holder), ELDMilestoneStat::Agility, 1);
    TArray<FGuid> Holders;
    bool bGood = TestEqual(TEXT("A member fought by no holder resets in full"), F.Driver->LeashRegainBp(TArray<FLDCombatBodyRef>{Plain}, &Holders), int64(10000));
    bGood &= TestEqual(TEXT("and names no holder"), Holders.Num(), 0);
    bGood &= TestEqual(TEXT("A holder among its hostile sources caps the regain"), F.Driver->LeashRegainBp(TArray<FLDCombatBodyRef>{Plain, Holder, Monster}, &Holders),
        M.LeashRegainBp);
    bGood &= TestTrue(TEXT("and is named"), Holders == TArray<FGuid>({Holder.Victim.EntityId}));
    F.Body(Holder).bPendingDeath = true;
    bGood &= TestEqual(TEXT("A dying holder no longer holds it"), F.Driver->LeashRegainBp(TArray<FLDCombatBodyRef>{Holder}), int64(10000));
    F.Body(Holder).bPendingDeath = false;

    // The member's HP home: what it had plus at most the share, never past its maximum; the full reset restores it all.
    const int64 RegainP2 = LDMilestones::ShareP2(100000, M.LeashRegainBp);
    bGood &= TestEqual(TEXT("游斗 keeps the leashed member's HP plus its share"), LDMilestones::LeashReturnHpP2(30000, 100000, M.LeashRegainBp),
        30000 + RegainP2);
    bGood &= TestEqual(TEXT("never past its maximum"), LDMilestones::LeashReturnHpP2(100000 - RegainP2 / 2, 100000, M.LeashRegainBp), int64(100000));
    bGood &= TestEqual(TEXT("The ordinary return restores it all"), LDMilestones::LeashReturnHpP2(30000, 100000, 10000), int64(100000));

    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    F.Driver->NoteLeashHeld(Holders);
    bGood &= TestEqual(TEXT("The holder hears of the member that came home short"), Record.LeashHeldCount, uint32(1));
    return bGood;
}

bool LDTestRunDashOrderRetention(FAutomationTestBase& Test)
{
    using namespace LDBuildPrimitivesTests;
    LDMatchProviders::FScopedTestTable Providers({});
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }

    const bool bRenderFX = FApp::CanEverRender() && !FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(bRenderFX);
    FName WorldName;
    UPackage* Package = DemoWorldPackage(600, WorldName);
    FLDTestWorld Fixture(true, Values, WorldName, Package);
    UWorld* World = Fixture.World;
    if (!Test.TestNotNull(TEXT("Dash-retention world"), World)) { return false; }

    TSharedPtr<const FLDDemoContentSnapshot> Runtime;
    TSharedPtr<const FLDDemoWorldGeometry> Geometry;
    FString StepErr;
    const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
    if (!Definition || !LDDemoEntry::LoadRuntimeContent(Runtime, StepErr) || !Definition->Read(*Runtime, Geometry, StepErr))
    {
        Test.AddError(TEXT("Dash-retention world geometry: ") + StepErr);
        return false;
    }
    // Pick an open spawn anchor from the approved Demo world so sight between Self and Enemy is unobstructed.
    FVector OpenOrigin(0., 0., 0.);
    if (const FLDDemoWorldAnchor* SpawnAnchor = Geometry->Anchors.FindByPredicate(
        [](const FLDDemoWorldAnchor& Row) { return Row.Kind == ELDDemoWorldAnchorKind::RestSpawn; }))
    {
        SpawnAnchor->PositionCm.ToVector(OpenOrigin, StepErr);
    }

    auto* FloorActor = World->SpawnActor<AActor>();
    auto* FloorBox = NewObject<UBoxComponent>(FloorActor);
    FloorActor->SetRootComponent(FloorBox);
    FloorActor->AddInstanceComponent(FloorBox);
    FloorBox->SetWorldLocation(FVector(OpenOrigin.X, OpenOrigin.Y, OpenOrigin.Z - 20.));
    FloorBox->SetBoxExtent(FVector(4000., 4000., 20.));
    FloorBox->SetMobility(EComponentMobility::Static);
    FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    FloorBox->SetCollisionObjectType(ECC_WorldStatic);
    FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
    FloorBox->CanCharacterStepUpOn = ECB_Yes;
    FloorBox->SetCanEverAffectNavigation(false);
    FloorBox->RegisterComponentWithWorld(World);
    World->InitializeActorsForPlay(FURL(), false);

    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* PC = World->SpawnActor<ALDPlayerController>();
    auto* Body = World->SpawnActor<ALDCharacter>();
    auto* Enemy = World->SpawnActor<ALDCharacter>();
    if (!Mode || !Public || !Driver || !PC || !Body || !Enemy) { return false; }
    FLDBuildPrimitivesAccess::Bind(*Mode, *Driver, Catalog);
    Mode->GameState = Public;
    World->CopyGameState(Mode, Public);
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->MatchPhase = ELDMatchPhase::Development;

    FLDWorldRevision Revision;
    Revision.MapId = FName(*Geometry->MapId);
    Revision.LayoutRevision = uint32(Geometry->LayoutRevision);
    Revision.GeometryRevision = uint32(Geometry->GeometryRevision);
    if (!FLDBuildPrimitivesAccess::GiveSight(*Mode, *World, *Geometry, Revision, Runtime->Get().Parameters.VisionRadiusCm, StepErr))
    {
        Test.AddError(TEXT("Dash-retention GiveSight: ") + StepErr);
        return false;
    }

    const float HalfH = Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    Body->SetActorLocation(FVector(OpenOrigin.X, OpenOrigin.Y, OpenOrigin.Z + HalfH + 2.0));
    Enemy->SetActorLocation(FVector(OpenOrigin.X + 380., OpenOrigin.Y, OpenOrigin.Z + HalfH + 2.0));
    PC->SetPawn(Body);
    Body->Controller = PC;

    auto* Move = Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
    if (!Test.TestNotNull(TEXT("Demo movement component"), Move)) { return false; }
    Move->SetComponentTickEnabled(false);
    FFindFloorResult FloorHit;
    Move->FindFloor(Body->GetActorLocation(), FloorHit, false);
    Move->CurrentFloor = FloorHit;
    Move->SetMovementMode(MOVE_Walking);
    Move->SetBaseFromFloor(Move->CurrentFloor);

    const FLDCombatBodyRef SelfRef{{ELDVictimKind::Contender, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    const FLDCombatBodyRef EnemyRef{{ELDVictimKind::Contender, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    FGuid EnemyHandle;
    uint32 EnemyEpoch = 0;
    if (!FLDBuildPrimitivesAccess::BindReactionObserver(*Mode, *PC, {{SelfRef, Body}, {EnemyRef, Enemy}}, StepErr)
        || !Mode->Vision->FindObservedHandle(*PC, EnemyRef, EnemyHandle, EnemyEpoch))
    {
        Test.AddError(TEXT("Dash-retention observer: ") + StepErr);
        return false;
    }
    Mode->AuthorityNowMs = 0;
    Mode->AuthorityNowSeconds = 0.;
    Mode->LastWorldClockSample = World->GetTimeSeconds();
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0., 0.};

    for (const TPair<FLDCombatBodyRef, ALDCharacter*>& Pair : TArray<TPair<FLDCombatBodyRef, ALDCharacter*>>{{SelfRef, Body}, {EnemyRef, Enemy}})
    {
        auto* CharMove = Pair.Value->GetCharacterMovement();
        CharMove->SetComponentTickEnabled(false);
        FFindFloorResult PairFloor;
        CharMove->SetMovementMode(MOVE_Walking);
        CharMove->FindFloor(Pair.Value->GetActorLocation(), PairFloor, false);
        CharMove->CurrentFloor = PairFloor;
        CharMove->SetBaseFromFloor(CharMove->CurrentFloor);
        auto& Life = Mode->Lives.FindOrAdd(Pair.Key.Victim.EntityId);
        Life.Kind = ELDVictimKind::Contender;
        Life.Phase = ELDLifePhase::Alive;
        Life.Life = 1;
        Life.Revision = 1;
        Life.Body = Pair.Key;
        Life.Actor = Pair.Value;
        Life.MotionBody = Pair.Key;
        Life.MotionStreamId = FGuid::NewGuid();
        Life.MotionLastFoot = CharMove->GetActorFeetLocation();
        Life.MotionGrounded = CharMove->IsMovingOnGround() && CharMove->CurrentFloor.IsWalkableFloor();
        Life.MotionFloor = CharMove->CurrentFloor.HitResult.GetComponent();
        FLDBodyCombatState& BState = FLDBuildPrimitivesAccess::Bodies(*Driver).Add(Pair.Value);
        BState.Identity = Pair.Key.BodyIdentity;
        BState.Victim = Pair.Key.Victim;
        BState.Resources.HpP2 = BState.Resources.MaxHpP2 = 100000;
        BState.Resources.Revision = 1;
        BState.AttributeProjection = LDAttributeProjection::Project(FLDAttributeBuildValues(1, {}), *Catalog).Value.GetValue();
        FLDCombatEntityRecord& Rec = FLDBuildPrimitivesAccess::Records(*Driver).Add(Pair.Key.Victim.EntityId);
        Rec.Kind = ELDVictimKind::Contender;
        Rec.Entity = Pair.Key.Victim.EntityId;
        Rec.Projection = BState.AttributeProjection;
    }
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    int64 EndMs = 0;
    auto StepAuthority = [&](int64 DeltaMs)
    {
        EndMs += DeltaMs;
        World->Tick(LEVELTICK_TimeOnly, float(DeltaMs + 5) / 1000.f);
        const ELDCommitReject Begun = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, EndMs);
        if (Begun != ELDCommitReject::None)
        {
            StepErr = FString::Printf(TEXT("BeginAuthorityStep reject=%d"), int32(Begun));
            return false;
        }
        return Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit& Permit)
            {
                Mode->Lives[SelfRef.Victim.EntityId].NativeMotion.Reset();
                Mode->Lives[EnemyRef.Victim.EntityId].NativeMotion.Reset();
                if (!PC->Navigation->AdvanceAuthorityMotion(Mode->AuthorityStep, SelfRef, Permit, StepErr)) { return false; }
                auto EnemyBatch = MakeShared<FLDNativeMotionBatch>();
                EnemyBatch->Step = Mode->AuthorityStep;
                EnemyBatch->Body = EnemyRef;
                EnemyBatch->StreamId = Mode->Lives[EnemyRef.Victim.EntityId].MotionStreamId;
                EnemyBatch->World = Registry->Revision();
                EnemyBatch->PreviousSequence = Mode->Lives[EnemyRef.Victim.EntityId].MotionThroughSequence;
                EnemyBatch->ThroughSequence = EnemyBatch->PreviousSequence;
                EnemyBatch->StartFootCm = EnemyBatch->EndFootCm = Enemy->GetCharacterMovement()->GetActorFeetLocation();
                EnemyBatch->InitialSupport = EnemyBatch->FinalSupport = {
                    Mode->Lives[EnemyRef.Victim.EntityId].MotionGrounded,
                    Mode->Lives[EnemyRef.Victim.EntityId].MotionFloor
                };
                return Mode->CompleteNativeMotion(Mode->AuthorityStep, EnemyRef, Permit, EnemyBatch) == ELDCommitReject::None;
            }, StepErr)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Actions, [&](const FLDGameplayWritePermit& Permit)
            {
                return PC->Navigation->ProcessAuthorityOrders(Permit, StepErr);
            }, StepErr)
            && Mode->FinishAuthorityStep(*Driver, StepErr);
    };

    UPrimaryAssetLabel* DashLabel = LoadObject<UPrimaryAssetLabel>(nullptr,
        TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/特效_玩家冲刺.特效_玩家冲刺"));
    if (!Test.TestNotNull(TEXT("Dash presentation has a runtime label"), DashLabel)
        || !Test.TestEqual(TEXT("The dash label has one authored effect"), DashLabel->ExplicitAssets.Num(), 1)) { return false; }
    UNiagaraSystem* DashSystem = Cast<UNiagaraSystem>(DashLabel->ExplicitAssets[0].LoadSynchronous());
    if (!Test.TestNotNull(TEXT("Dash particle system resolves"), DashSystem)) { return false; }
    Test.TestEqual(TEXT("A dash uses the chosen Ray system"), DashSystem->GetPathName(),
        FString(TEXT("/Game/Gunsmith_VFX_Pack/VFX/Ray_VFX/NS_Ray_Projectile1.NS_Ray_Projectile1")));
    const auto DashBurstsAt = [World, DashSystem](const FVector& Centre)
    {
        TArray<UNiagaraComponent*> Bursts;
        for (TObjectIterator<UNiagaraComponent> It; It; ++It)
        {
            if (It->GetWorld() == World && It->GetAsset() == DashSystem
                && It->GetComponentLocation().Equals(Centre, 1.1f)) { Bursts.Add(*It); }
        }
        return Bursts;
    };
    const FVector FirstCentre = Body->GetActorLocation();
    TWeakObjectPtr<UNiagaraComponent> FirstBurst;
    if (bRenderFX)
    {
        // Both push and pull use the same forced-motion flag, with opposite directions.
        for (const FVector& Direction : {FVector::ForwardVector, -FVector::ForwardVector})
        {
            if (!Test.TestTrue(TEXT("Forced movement accepted"), Move->StartDemoDash(Direction, 50., .1, StepErr, true))) { return false; }
            Test.TestEqual(TEXT("Forced motion produces no player dash burst"), DashBurstsAt(FirstCentre).Num(), 0);
            Move->StopDemoDash();
        }
    }

    // 1) MoveGround active while IsDashing() stays retained across the entire 0.18s EaseOutCubic dash and resumes steering immediately!
    ULDNavigationComponent& Nav = *PC->Navigation;
    Nav.EnsureBook({Mode->MatchContext.Generation, SelfRef.Victim.Life, 1, 0});
    if (!Test.TestTrue(TEXT("Voluntary dash starts on server"), Move->StartDemoDash(FVector(1., 0., 0.), 450., .18, StepErr) && Move->IsDashing())
        || !Test.TestTrue(TEXT("First 30ms dash step runs: ") + StepErr, StepAuthority(30) && Move->IsDashing()))
    {
        return false;
    }
    if (bRenderFX)
    {
        const auto Bursts = DashBurstsAt(FirstCentre);
        if (!Test.TestEqual(TEXT("One player dash emits exactly once at the pre-move capsule centre"), Bursts.Num(), 1)) { return false; }
        FirstBurst = Bursts[0];
        Test.TestTrue(TEXT("A +X player dash rotates the effect to -Y"),
            FVector::DotProduct(FirstBurst->GetForwardVector(), -FVector::RightVector) > .99);
        Test.TestTrue(TEXT("The player dash is scaled uniformly to 80 percent"),
            FirstBurst->GetComponentScale().Equals(FVector(.8f), .001f));
        Test.TestNull(TEXT("The dash effect stays in world space"), Bursts[0]->GetAttachParent());
    }
    ULDNavigationComponent::FActiveOrder MidDashMove;
    MidDashMove.Request.Identity = {Mode->MatchContext.Generation, SelfRef.Victim.Life, 1, 0};
    MidDashMove.Request.Kind = ELDSpatialOrderKind::MoveGround;
    MidDashMove.Request.GroundCm = OpenOrigin + FVector(700., 180., 0.);
    MidDashMove.Request.SurfaceHint = TEXT("ground_main");
    MidDashMove.Match = Mode->MatchContext;
    MidDashMove.Body = SelfRef;
    MidDashMove.Destination = MidDashMove.Goal = OpenOrigin + FVector(700., 180., 0.);
    MidDashMove.Points = {Body->GetNavAgentLocation(), OpenOrigin + FVector(700., 180., 0.)};
    MidDashMove.PointIndex = 1;
    MidDashMove.Acceptance = 40.f;
    MidDashMove.LastHeartbeat = Mode->GetAuthorityNowSeconds();
    Nav.ActiveOrder = MidDashMove;
    for (int32 Tick = 0; Tick < 7; ++Tick)
    {
        if (!Test.TestTrue(TEXT("Mid-dash MoveGround step succeeds: ") + StepErr, StepAuthority(30))) { return false; }
    }
    Test.TestFalse(TEXT("Dash completed after 0.18s"), Move->IsDashing());
    Test.TestTrue(TEXT("MoveGround issued during IsDashing() is retained and actively steers toward destination after dash"),
        Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Kind == ELDSpatialOrderKind::MoveGround
        && !Nav.AuthoritySteering(*Body).IsNearlyZero());

    if (bRenderFX)
    {
        Test.TestTrue(TEXT("Moving the player leaves the single start burst at the original centre"),
            FirstBurst.IsValid() && FirstBurst->GetComponentLocation().Equals(FirstCentre, 1.1f)
            && !Body->GetActorLocation().Equals(FirstCentre, 5.f) && DashBurstsAt(FirstCentre).Num() == 1);
    }

    // 2) Out-of-range AttackUnit (Enemy +420cm > 250cm AttackRangeCm -> AdmitOrder Plan() maps to NoCompletePath mid-dash)
    // submitted mid-dash while IsDashing() is retained instead of rejected, then admits & starts StartNavAttack upon landing!
    Enemy->SetActorLocation(Body->GetActorLocation() + FVector(420., 0., 0.));
    Mode->Lives[EnemyRef.Victim.EntityId].MotionLastFoot = Enemy->GetCharacterMovement()->GetActorFeetLocation();
    FLDBuildPrimitivesAccess::Records(*Driver)[SelfRef.Victim.EntityId].NextAttackAtMs = Mode->GetAuthorityNowMs() + 180;
    if (!Test.TestTrue(TEXT("Second voluntary dash starts"), Move->StartDemoDash(FVector(1., 0., 0.), 260., .18, StepErr) && Move->IsDashing())
        || !Test.TestTrue(TEXT("First 30ms of second dash runs: ") + StepErr, StepAuthority(30) && Move->IsDashing()))
    {
        return false;
    }
    FLDSpatialOrderRequest AttackReq;
    AttackReq.Identity = {Mode->MatchContext.Generation, SelfRef.Victim.Life, 2, 0};
    AttackReq.Kind = ELDSpatialOrderKind::AttackUnit;
    AttackReq.Observed = EnemyHandle;
    AttackReq.ObservationEpoch = EnemyEpoch;
    const FLDOrderReceipt Submitted = Nav.SubmitOrder({Mode->MatchContext, SelfRef, PC}, AttackReq);
    Test.TestEqual(TEXT("Out-of-range AttackUnit submitted mid-dash queues cleanly"), Submitted.Status, ELDOrderStatus::Queued);
    for (int32 Tick = 0; Tick < 8; ++Tick)
    {
        if (!Test.TestTrue(TEXT("Mid-dash out-of-range AttackUnit step succeeds: ") + StepErr, StepAuthority(30))) { return false; }
    }
    Test.TestFalse(TEXT("Second dash completed"), Move->IsDashing());
    if (bRenderFX)
    {
        auto* EnemyMove = CastChecked<ULDCharacterMovementComponent>(Enemy->GetCharacterMovement());
        const FVector EnemyCentre = Enemy->GetActorLocation();
        if (!Test.TestTrue(TEXT("Visible opponent starts its own voluntary dash"),
            EnemyMove->StartDemoDash(FVector::RightVector, 80., .15, StepErr))) { return false; }
        const auto Bursts = DashBurstsAt(EnemyCentre);
        Test.TestEqual(TEXT("A visible opponent is shown once at its own start position"), Bursts.Num(), 1);
        if (Bursts.Num() == 1)
        {
            Test.TestTrue(TEXT("The opponent dash uses the same 80 percent scale"),
                Bursts[0]->GetComponentScale().Equals(FVector(.8f), .001f));
            Test.TestTrue(TEXT("A visible opponent dashing along +Y rotates the effect to +X"),
                FVector::DotProduct(Bursts[0]->GetForwardVector(), FVector::ForwardVector) > .99);
        }
        EnemyMove->StopDemoDash();
    }
    const bool bAttackRetained = Test.TestTrue(TEXT("Out-of-range AttackUnit retained across mid-dash NoCompletePath and starts basic attack upon landing"),
        Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Kind == ELDSpatialOrderKind::AttackUnit
        && FLDBuildPrimitivesAccess::Bodies(*Driver)[Body].Action.IsSet()
        && FLDBuildPrimitivesAccess::Bodies(*Driver)[Body].Action->Entry == ELDCombatEntry::Basic);

    // 3) P1-A knockback hold: the same out-of-range AttackUnit sent while a push carries the body is held (not refused) while
    // the push runs, never steering it, and is admitted in the first pass after the push ends (well inside the 350 ms window).
    Nav.EndActive(ELDOrderStatus::Cancelled, ELDOrderFailure::Superseded, true);
    for (int32 Tick = 0; Tick < 12; ++Tick)
    {
        if (!Test.TestTrue(TEXT("The previous attack winds down: ") + StepErr, StepAuthority(30))) { return false; }
    }
    Enemy->SetActorLocation(Body->GetActorLocation() + FVector(420., 0., 0.));
    Mode->Lives[EnemyRef.Victim.EntityId].MotionLastFoot = Enemy->GetCharacterMovement()->GetActorFeetLocation();
    FLDBuildPrimitivesAccess::Records(*Driver)[SelfRef.Victim.EntityId].NextAttackAtMs = Mode->GetAuthorityNowMs() + 180;
    if (!Test.TestTrue(TEXT("A push starts on the body"), Move->StartDemoDash(FVector(1., 0., 0.), 260., .18, StepErr, true)
            && Move->IsKnockbackAirborne()))
    {
        return false;
    }
    // Sent as the push starts. It waits for its activation turn like any order; when that turn comes under the push it is held
    // (LD_NAV_KNOCKBACK_HOLD) rather than planned or refused. The push runs its 180 ms ease-out undisturbed (its root motion
    // source leaves on the step after its time is spent), and the held order goes in the first pass after the landing.
    FLDSpatialOrderRequest PushedReq = AttackReq;
    PushedReq.Identity = {Mode->MatchContext.Generation, SelfRef.Victim.Life, 3, 0};
    Test.TestEqual(TEXT("An AttackUnit sent mid-push queues cleanly"), Nav.SubmitOrder({Mode->MatchContext, SelfRef, PC}, PushedReq).Status,
        ELDOrderStatus::Queued);
    bool bHeld = false, bUntouched = true;
    int32 PushSteps = 0;
    for (; PushSteps < 12 && Move->IsDashing(); ++PushSteps)
    {
        if (!Test.TestTrue(TEXT("The push step runs: ") + StepErr, StepAuthority(30))) { return false; }
        if (!Move->IsDashing()) { break; }
        bUntouched &= !Nav.ActiveOrder.IsSet() && Nav.PendingOrder.IsSet() && Nav.PendingOrder->Request.Identity == PushedReq.Identity;
        bHeld |= Move->IsKnockbackAirborne() && Nav.PendingOrder.IsSet() && Nav.PendingOrder->bAirborneHold;
    }
    Test.TestTrue(TEXT("Mid-push the order is never admitted nor refused, so no order steers the body"), bUntouched);
    Test.TestTrue(TEXT("Its activation under the push holds it for the landing"), bHeld);
    if (!Test.TestFalse(TEXT("The push ended"), Move->IsDashing())) { return false; }
    for (int32 Tick = 0; Tick < 2 && !Nav.ActiveOrder.IsSet(); ++Tick)
    {
        if (!Test.TestTrue(TEXT("The landing step runs: ") + StepErr, StepAuthority(30))) { return false; }
    }
    const bool bHeldAdmitted = Test.TestTrue(TEXT("The held AttackUnit is admitted after the push and starts its basic attack"),
        Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Identity == PushedReq.Identity && !Nav.PendingOrder.IsSet()
        && FLDBuildPrimitivesAccess::Bodies(*Driver)[Body].Action.IsSet()
        && FLDBuildPrimitivesAccess::Bodies(*Driver)[Body].Action->Entry == ELDCombatEntry::Basic);

    // 4) The window is judged before the landing: under a push longer than LDOrderRules::KnockbackOrderFreshMs the held order
    // is dropped mid-air once it outlives the window, and is never admitted when the body stands again.
    Nav.EndActive(ELDOrderStatus::Cancelled, ELDOrderFailure::Superseded, true);
    for (int32 Tick = 0; Tick < 12; ++Tick)
    {
        if (!Test.TestTrue(TEXT("The held attack winds down: ") + StepErr, StepAuthority(30))) { return false; }
    }
    if (!Test.TestTrue(TEXT("A long push starts on the body"), Move->StartDemoDash(-FVector::ForwardVector, 300., .6, StepErr, true)
            && Move->IsKnockbackAirborne()))
    {
        return false;
    }
    FLDSpatialOrderRequest LateReq = AttackReq;
    LateReq.Identity = {Mode->MatchContext.Generation, SelfRef.Victim.Life, 4, 0};
    Test.TestEqual(TEXT("An AttackUnit sent as the long push starts queues cleanly"),
        Nav.SubmitOrder({Mode->MatchContext, SelfRef, PC}, LateReq).Status, ELDOrderStatus::Queued);
    bool bLateHeld = false, bLateDropped = false, bLateAdmitted = false;
    for (int32 Tick = 0; Tick < 30 && Move->IsDashing(); ++Tick)
    {
        if (!Test.TestTrue(TEXT("The long push step runs: ") + StepErr, StepAuthority(30))) { return false; }
        bLateHeld |= Nav.PendingOrder.IsSet() && Nav.PendingOrder->bAirborneHold && Nav.PendingOrder->Request.Identity == LateReq.Identity;
        bLateAdmitted |= Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Identity == LateReq.Identity;
        bLateDropped |= bLateHeld && Move->IsKnockbackAirborne() && !Nav.PendingOrder.IsSet() && !Nav.ActiveOrder.IsSet();
    }
    for (int32 Tick = 0; Tick < 3; ++Tick)
    {
        if (!Test.TestTrue(TEXT("The long push's landing step runs: ") + StepErr, StepAuthority(30))) { return false; }
        bLateAdmitted |= Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Identity == LateReq.Identity;
    }
    const bool bLateGuard = Test.TestTrue(TEXT("The order under the long push is held first"), bLateHeld)
        && Test.TestTrue(TEXT("Past the window it is dropped while the body is still in the air"), bLateDropped)
        && Test.TestFalse(TEXT("The expired order is never admitted after the landing"), bLateAdmitted);
    return bAttackRetained && bHeldAdmitted && bLateGuard;
}

// 乾坤大挪移 teleports both bodies outside their native motion: without a rebase the next native batch (which starts at the
// new foot) is refused and faults the authority; RebaseBodyMotion continues the life's motion stream from there.
// The same world can run a combat leap, or real contender movement across an open arena's rail.
bool FLDBuildPrimitivesAccess::RunNativeMotion(FAutomationTestBase& Test, EMotionCase Case)
{
    using namespace LDBuildPrimitivesTests;
    LDMatchProviders::FScopedTestTable Providers({});
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    FName WorldName;
    UPackage* Package = DemoWorldPackage(640, WorldName);
    FLDTestWorld Fixture(true, Values, WorldName, Package);
    UWorld* World = Fixture.World;
    if (!Test.TestNotNull(TEXT("Swap-rebase world"), World)) { return false; }

    auto* FloorActor = World->SpawnActor<AActor>();
    auto* FloorBox = NewObject<UBoxComponent>(FloorActor);
    FloorActor->SetRootComponent(FloorBox);
    FloorActor->AddInstanceComponent(FloorBox);
    FloorBox->SetWorldLocation(FVector(0., 0., -20.));
    FloorBox->SetBoxExtent(FVector(2000., 2000., 20.));
    FloorBox->SetMobility(EComponentMobility::Static);
    FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    FloorBox->SetCollisionObjectType(ECC_WorldStatic);
    FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
    FloorBox->SetCanEverAffectNavigation(false);
    FloorBox->RegisterComponentWithWorld(World);
    World->InitializeActorsForPlay(FURL(), false);

    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* Body = World->SpawnActor<ALDCharacter>();
    if (!Mode || !Public || !Driver || !Body) { return false; }
    FLDBuildPrimitivesAccess::Bind(*Mode, *Driver, Catalog);
    Mode->GameState = Public;
    World->CopyGameState(Mode, Public);
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->MatchPhase = ELDMatchPhase::Development;
    Mode->MatchContext.Generation = 1;
    Mode->MatchContext.LedgerMatch = FGuid::NewGuid();

    const float HalfH = Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    Body->SetActorLocation(FVector(0., 0., HalfH + 2.));
    auto* Move = Body->GetCharacterMovement();
    Move->SetComponentTickEnabled(false);
    Move->SetMovementMode(MOVE_Walking);
    Move->FindFloor(Body->GetActorLocation(), Move->CurrentFloor, false);
    Move->SetBaseFromFloor(Move->CurrentFloor);
    const FLDCombatBodyRef Ref{{Case == EMotionCase::Arena ? ELDVictimKind::Contender : ELDVictimKind::CampMember,
        FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    auto& Life = Mode->Lives.FindOrAdd(Ref.Victim.EntityId);
    Life.Kind = Ref.Victim.Kind;
    Life.Phase = ELDLifePhase::Alive;
    Life.Life = 1;
    Life.Revision = 1;
    Life.Body = Ref;
    Life.Actor = Body;
    Mode->BeginLifeMotion(Life, Ref, *Body);
    FLDBodyCombatState& State = FLDBuildPrimitivesAccess::Bodies(*Driver).Add(Body);
    State.Identity = Ref.BodyIdentity;
    State.Victim = Ref.Victim;
    Mode->AuthorityNowMs = 0;
    Mode->AuthorityNowSeconds = 0.;
    Mode->LastWorldClockSample = World->GetTimeSeconds();
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0., 0.};

    // One authority step whose Motion phase sends a still batch from where the body stands (Out). With bRebase a refused
    // batch is followed by the rebase and a second batch (Rebased) in the same phase, so the step still covers the body.
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    FLDBuildPrimitivesAccess::BindMotionWorld(*Registry);
    int64 EndMs = 0;
    FString StepErr, RebaseErr;
    const auto StillBatch = [&]()
    {
        auto& Held = Mode->Lives[Ref.Victim.EntityId];
        auto Batch = MakeShared<FLDNativeMotionBatch>();
        Batch->Step = Mode->AuthorityStep;
        Batch->Body = Ref;
        Batch->StreamId = Held.MotionStreamId;
        Batch->World = Registry->Revision();
        Batch->PreviousSequence = Batch->ThroughSequence = Held.MotionThroughSequence;
        Batch->StartFootCm = Batch->EndFootCm = Move->GetActorFeetLocation();
        const bool bGrounded = Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor();
        Batch->InitialSupport = Batch->FinalSupport = {bGrounded, bGrounded ? Move->CurrentFloor.HitResult.GetComponent() : nullptr};
        return Batch;
    };
    const auto Step = [&](bool bRebase, ELDCommitReject& Out, ELDCommitReject& Rebased)
    {
        EndMs += 30;
        World->Tick(LEVELTICK_TimeOnly, .035f);
        const ELDCommitReject Begun = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, EndMs);
        if (Begun != ELDCommitReject::None)
        {
            StepErr = FString::Printf(TEXT("BeginAuthorityStep reject=%d"), int32(Begun));
            return false;
        }
        return Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit& Permit)
            {
                Mode->Lives[Ref.Victim.EntityId].NativeMotion.Reset();
                Out = Mode->CompleteNativeMotion(Mode->AuthorityStep, Ref, Permit, StillBatch());
                if (bRebase && Out != ELDCommitReject::None)
                {
                    if (!Mode->RebaseBodyMotion(Ref, Mode->GetAuthorityNowMs(), ELDCommitPhase::Effects, RebaseErr)) { return false; }
                    Rebased = Mode->CompleteNativeMotion(Mode->AuthorityStep, Ref, Permit, StillBatch());
                }
                return true;
            }, StepErr)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Actions, [](const FLDGameplayWritePermit&) { return true; }, StepErr)
            && Mode->FinishAuthorityStep(*Driver, StepErr);
    };
    ELDCommitReject Out = ELDCommitReject::GeometryUnavailable, Rebased = ELDCommitReject::GeometryUnavailable;
    bool bGood = Test.TestTrue(TEXT("A standing body commits its still batch: ") + StepErr,
        Step(false, Out, Rebased) && Out == ELDCommitReject::None);
    if (Case == EMotionCase::Arena)
    {
        FLDTimelineParameters Timing;
        if (!FLDTimelineParameters::FromContent(Catalog->Get().Parameters, Timing, StepErr)
            || !Mode->Timeline.Begin(Timing, EndMs, StepErr, true)) { Test.AddError(StepErr); return false; }
        Mode->Objective.Views.SetNum(1);
        FLDObjectiveView& Ring = Mode->Objective.Views[0];
        Ring.Kind = ELDObjectiveKind::Arena;
        Ring.Phase = ELDObjectivePhase::Open;
        Ring.RadiusCm = 90;
        Ring.CentreCm = Move->GetActorFeetLocation() + FVector(140,0,0);
        auto* Marker = World->SpawnActor<ALDArenaFenceMarker>();
        if (!Marker || !Marker->Show(Ring, StepErr)) { Test.AddError(TEXT("Arena fence: ") + StepErr); return false; }
        TInlineComponentArray<UInstancedStaticMeshComponent*> Pieces(Marker);
        bGood &= Test.TestTrue(TEXT("Raised posts and rails exist but block no weapon trace or nav path"),
            Pieces.Num() == 2 && Algo::AllOf(Pieces, [](const UInstancedStaticMeshComponent* Piece)
            { return Piece->GetInstanceCount() > 0 && Piece->GetCollisionEnabled() == ECollisionEnabled::NoCollision && !Piece->CanEverAffectNavigation(); }));
        State.AttributeProjection = LDAttributeProjection::Project(FLDAttributeBuildValues(1, {}), *Catalog).Value.GetValue();
        auto* Native = CastChecked<ULDCharacterMovementComponent>(Move);
        Native->bRunPhysicsWithNoController = true;
        const auto Run = [&](const FVector& Input, int32 Steps)
        {
            for (int32 I = 0; I < Steps; ++I)
            {
                EndMs += 30;
                World->Tick(LEVELTICK_TimeOnly, .035f);
                if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, EndMs) != ELDCommitReject::None
                    || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit& Permit)
                    {
                        Mode->Lives[Ref.Victim.EntityId].NativeMotion.Reset();
                        return Native->AdvanceAuthorityMovement(Mode->AuthorityStep, Ref, Input, Permit, StepErr);
                    }, StepErr)
                    || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Actions, [](const FLDGameplayWritePermit&) { return true; }, StepErr)
                    || !Mode->FinishAuthorityStep(*Driver, StepErr))
                { Test.AddError(TEXT("Arena native step: ") + StepErr); return false; }
            }
            return true;
        };
        const FVector East = FVector::ForwardVector;
        if (!Native->StartDemoDash(East, 460., .18, StepErr) || !Run(East, 12)) { return false; }
        const FVector Far = Native->GetActorFeetLocation();
        bGood &= Test.TestTrue(TEXT("A real dash enters from outside and continuing outward walk stops at the far rail"),
            Ring.ContainsFoot(Far) && Far.X > Ring.CentreCm.X + Ring.RadiusCm - 1. && Mode->Objective.ArenaEntrants.Contains(Ref.Victim.EntityId));
        if (!Native->StartDemoDash(-East, 460., .18, StepErr, true) || !Run(-East, 12)) { return false; }
        const FVector Near = Native->GetActorFeetLocation();
        bGood &= Test.TestTrue(TEXT("Neither forced knockback nor subsequent walk crosses back out through the entry rail"),
            Ring.ContainsFoot(Near) && Near.X < Ring.CentreCm.X - Ring.RadiusCm + 1.);
        Ring.Phase = ELDObjectivePhase::Won;
        if (!Run(-East, 12)) { return false; }
        bGood &= Test.TestTrue(TEXT("On settlement the same authority walk crosses the former rail"),
            Native->GetActorFeetLocation().X < Near.X - 15.);
        return bGood;
    }
    if (Case == EMotionCase::Leap)
    {
        // The release starts the leap inside an Effects phase and the director moves the body along the arc in that phase and
        // the following ones; every next step's native batch then starts from the arc's foot.
        auto* NativeMove = CastChecked<ULDCharacterMovementComponent>(Move);
        NativeMove->bRunPhysicsWithNoController = true;
        FString LeapErr;
        const FVector From = Move->GetActorFeetLocation();
        constexpr int64 StepMs = 30, ArcDurationMs = 300;
        const auto ArcStep = [&](bool bStart, ELDCommitReject& Motion, int64 ReturnMs=0)
        {
            EndMs += StepMs;
            World->Tick(LEVELTICK_TimeOnly, .035f);
            const ELDCommitReject Begun = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, EndMs);
            if (Begun != ELDCommitReject::None)
            {
                StepErr = FString::Printf(TEXT("BeginAuthorityStep reject=%d"), int32(Begun));
                return false;
            }
            return Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit& Permit)
                {
                    Mode->Lives[Ref.Victim.EntityId].NativeMotion.Reset();
                    const bool bMoved = NativeMove->AdvanceAuthorityMovement(Mode->AuthorityStep, Ref, FVector::ZeroVector, Permit, StepErr);
                    Motion = bMoved ? ELDCommitReject::None : ELDCommitReject::GeometryUnavailable;
                    return bMoved;
                }, StepErr)
                && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Actions, [](const FLDGameplayWritePermit&) { return true; }, StepErr)
                && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Effects, [&](const FLDGameplayWritePermit&)
                    {
                        const int64 Now = Mode->GetAuthorityNowMs();
                        return (!bStart || FLDBuildPrimitivesAccess::StartLeap(*Driver, State, *Body, Move->GetActorFeetLocation() + FVector(400., 0., 0.), ArcDurationMs, Now,
                            LeapErr, ReturnMs)) && FLDBuildPrimitivesAccess::AdvanceLibrary(*Driver, Now, LeapErr);
                    }, StepErr)
                && Mode->FinishAuthorityStep(*Driver, StepErr);
        };
        ELDCommitReject Motion = ELDCommitReject::GeometryUnavailable;
        bGood &= Test.TestTrue(TEXT("The leap starts in a step: ") + StepErr + LeapErr, ArcStep(true, Motion) && Motion == ELDCommitReject::None);
        for (int32 Index = 0; Index < ArcDurationMs / StepMs; ++Index)
        {
            Motion = ELDCommitReject::GeometryUnavailable;
            bGood &= Test.TestTrue(FString::Printf(TEXT("Leap step %d commits from the arc's foot with no rebase of its own: "), Index)
                + StepErr + LeapErr, ArcStep(false, Motion) && Motion == ELDCommitReject::None);
        }
        bGood &= Test.TestTrue(TEXT("The arc moved the body"), FVector::Dist2D(Move->GetActorFeetLocation(), From) > 10.);
        bGood &= Test.TestTrue(TEXT("Landing rebases the recorded foot and support after entering walking"),
            Move->IsMovingOnGround() && Mode->Lives[Ref.Victim.EntityId].MotionGrounded
            && Mode->Lives[Ref.Victim.EntityId].MotionLastFoot.Equals(Move->GetActorFeetLocation(), .000001));
        Motion = ELDCommitReject::GeometryUnavailable;
        const bool bRanAfterLanding = ArcStep(false, Motion);
        bGood &= Test.TestTrue(TEXT("The first step after landing commits without another rebase: ") + StepErr + LeapErr,
            bRanAfterLanding && Motion == ELDCommitReject::None);
        const FVector ReturnFrom = Move->GetActorFeetLocation();
        bGood &= Test.TestTrue(TEXT("A returning leap starts: ") + StepErr + LeapErr,
            ArcStep(true, Motion, ArcDurationMs) && Motion == ELDCommitReject::None);
        for (int32 Index = 0; Index <= 2 * ArcDurationMs / StepMs; ++Index)
        {
            Motion = ELDCommitReject::GeometryUnavailable;
            const bool bRan = ArcStep(false, Motion);
            bGood &= Test.TestTrue(FString::Printf(TEXT("Returning leap step %d commits across landing and immediate takeoff: "), Index)
                + StepErr + LeapErr, bRan && Motion == ELDCommitReject::None);
            if (!bRan || Motion != ELDCommitReject::None) { return false; }
            bGood &= Test.TestEqual(TEXT("Recorded support agrees with the body after the leap's effects"),
                Mode->Lives[Ref.Victim.EntityId].MotionGrounded,
                Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor());
            bGood &= Test.TestTrue(TEXT("Recorded foot agrees with the body after the leap's effects"),
                Mode->Lives[Ref.Victim.EntityId].MotionLastFoot.Equals(Move->GetActorFeetLocation(), .000001));
        }
        bGood &= Test.TestTrue(TEXT("The returning leap ends walking at its origin with matching recorded support"),
            Move->IsMovingOnGround() && Mode->Lives[Ref.Victim.EntityId].MotionGrounded
            && Move->GetActorFeetLocation().Equals(ReturnFrom, .01)
            && Mode->Lives[Ref.Victim.EntityId].MotionLastFoot.Equals(Move->GetActorFeetLocation(), .000001));
        return bGood;
    }
    Body->SetActorLocation(Body->GetActorLocation() + FVector(300., 0., 0.), false, nullptr, ETeleportType::TeleportPhysics);
    bGood &= Test.TestTrue(TEXT("The swap's teleport, rebased, keeps the step whole: ") + StepErr + RebaseErr, Step(true, Out, Rebased));
    bGood &= Test.TestEqual(TEXT("Without the rebase the batch from the new foot is refused"), int32(Out),
        int32(ELDCommitReject::GeometryUnavailable));
    bGood &= Test.TestEqual(TEXT("After the rebase it commits"), int32(Rebased), int32(ELDCommitReject::None));
    bGood &= Test.TestTrue(TEXT("The stream continues at the new foot"),
        Mode->Lives[Ref.Victim.EntityId].MotionLastFoot.Equals(Move->GetActorFeetLocation(), .001)
        && Mode->Lives[Ref.Victim.EntityId].MotionGrounded);
    Out = ELDCommitReject::GeometryUnavailable;
    bGood &= Test.TestTrue(TEXT("The next step commits as usual: ") + StepErr, Step(false, Out, Rebased) && Out == ELDCommitReject::None);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSwapMotionRebaseTest, "Lockdown.Rules.Combat.Swap.MotionRebase",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSwapMotionRebaseTest::RunTest(const FString& Parameters)
{
    return FLDBuildPrimitivesAccess::RunNativeMotion(*this, FLDBuildPrimitivesAccess::EMotionCase::Swap);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLeapMotionRebaseTest, "Lockdown.Rules.Combat.Leap.MotionRebase",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLeapMotionRebaseTest::RunTest(const FString& Parameters)
{
    return FLDBuildPrimitivesAccess::RunNativeMotion(*this, FLDBuildPrimitivesAccess::EMotionCase::Leap);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDArenaNativeMotionTest, "Lockdown.Rules.DemoRest.Objective.ArenaNativeMotion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDArenaNativeMotionTest::RunTest(const FString& Parameters)
{
    return FLDBuildPrimitivesAccess::RunNativeMotion(*this, FLDBuildPrimitivesAccess::EMotionCase::Arena);
}

// ---- Issue #345: 16 cross-axis synergy unlock cards (U01..U16) + Batch 2/3 frameworks & reworked/new skills ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU02Test, "Lockdown.Rules.Combat.Cards.U02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_spellblade_echo"), ELDDemoEffectOp::SpellbladeEcho, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU03Test, "Lockdown.Rules.Combat.Cards.U03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_heavy_mallet"), ELDDemoEffectOp::HeavyMallet, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            // The mallet no longer caps attack speed: the holder attacks as fast as without it.
            const FLDDemoRational& With = F.Body(Holder).AttributeProjection.Final.AttackSpeed;
            const FLDAttributeProjectionResult Plain = ProjectCards(*F.Catalog, 6, {});
            return Plain.IsSuccess() && TestTrue(TEXT("card_heavy_mallet keeps the projected AttackSpeed"),
                With.Numerator * Plain.Value.GetValue().Final.AttackSpeed.Denominator
                    == Plain.Value.GetValue().Final.AttackSpeed.Numerator * With.Denominator);
        });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU08Test, "Lockdown.Rules.Combat.Cards.U08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_skate_blade"), ELDDemoEffectOp::SkateBlade, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU10Test, "Lockdown.Rules.Combat.Cards.U10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hulking_presence"), ELDDemoEffectOp::HulkingPresence, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU14Test, "Lockdown.Rules.Combat.Cards.U14",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU14Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_fuel_the_fire"), ELDDemoEffectOp::FuelTheFire, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            // No burn needed: a basic punch settles the target's bleed too.
            const FLDCombatBodyRef Struck = F.AddBody();
            F.Place(Holder, 0, 0);
            F.Place(Struck, 300, 0);
            FLDBodyCombatState::FStaggerBleed& Bleed = F.Body(Struck).StaggerBleeds.AddDefaulted_GetRef();
            Bleed.RemainingP2 = 24000;
            Bleed.TicksLeft = 4;
            Bleed.IntervalMs = 500;
            FLDCombatHit Hit = FFixture::Hit(Holder, Struck, 1000);
            Hit.Source.Kind = ELDCombatSourceKind::Basic;
            Hit.Source.DefinitionId = NAME_None;
            Hit.HitClass = ELDCombatHitClass::BasicPrimary;
            FString Error;
            if (!TestTrue(TEXT("U14: the punch lands: ") + Error, F.Apply(Hit, Error))) { return false; }
            return TestTrue(TEXT("U14: a basic punch settles the bleed on its target"),
                FAccess::PendingHits(*F.Driver).ContainsByPredicate([&Struck](const FLDCombatHit& Row) { return Row.bStatusSettle && Row.Target == Struck; }));
        });
}

// The basic-punch body cards: 剜肉 adds its share of the target's health to the punch, 慢慢疼 lays an independent layer per
// punch (older layers run on), 揍一下记一笔 counts the punches; a skill hit does none of it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleBasicPunchBodyCardsTest, "Lockdown.Rules.Combat.Cards.BasicPunchBodyCards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleBasicPunchBodyCardsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    const auto Punch = [](const FLDCombatBodyRef& From, const FLDCombatBodyRef& To)
    {
        FLDCombatHit Hit = FFixture::Hit(From, To, 1000);
        Hit.Source.Kind = ELDCombatSourceKind::Basic;
        Hit.HitClass = ELDCombatHitClass::BasicPrimary;
        return Hit;
    };
    // The HP one punch takes, with or without the cards.
    const auto Lost = [&](const TArray<FCard>& Cards, int64& OutLostP2, FFixture& F, FLDCombatBodyRef& Holder, FLDCombatBodyRef& Struck)
    {
        if (!F.Init(*this)) { return false; }
        Holder = F.AddBody();
        Struck = F.AddBody();
        F.Place(Holder, 0, 0);
        F.Place(Struck, 150, 0);
        if (!InstallCards(*this, F, Holder, 6, Cards)) { return false; }
        F.Now(1000);
        const int64 Before = F.Body(Struck).Resources.HpP2;
        FString Error;
        if (!TestTrue(TEXT("The punch lands: ") + Error, F.Apply(Punch(Holder, Struck), Error))) { return false; }
        OutLostP2 = Before - F.Body(Struck).Resources.HpP2;
        return true;
    };
    FFixture Plain, Carded;
    FLDCombatBodyRef PlainHolder, PlainStruck, Holder, Struck;
    int64 PlainLostP2 = 0, CardedLostP2 = 0;
    if (!Lost({}, PlainLostP2, Plain, PlainHolder, PlainStruck)
        || !Lost({{TEXT("build_gouge"), ELDCardTargetKind::Body}, {TEXT("build_bleed"), ELDCardTargetKind::Body},
            {TEXT("build_tally"), ELDCardTargetKind::Body}}, CardedLostP2, Carded, Holder, Struck)) { return false; }
    bool bGood = TestTrue(FString::Printf(TEXT("剜肉 adds to the punch (%lld > %lld)"), CardedLostP2, PlainLostP2), CardedLostP2 > PlainLostP2);
    FLDBodyCombatState& Target = Carded.Body(Struck);
    bGood &= TestEqual(TEXT("慢慢疼 lays one layer per punch"), Target.StaggerBleeds.Num(), 1);
    bGood &= TestEqual(TEXT("揍一下记一笔 counts the punch"), Carded.Body(Holder).TallyHits, 1);
    if (Target.StaggerBleeds.Num() == 1) { Target.StaggerBleeds[0].TicksLeft = 1; }
    Carded.Now(1500);
    FString Error;
    if (!TestTrue(TEXT("The second punch lands: ") + Error, Carded.Apply(Punch(Holder, Struck), Error))) { return false; }
    bGood &= TestEqual(TEXT("A second punch adds a layer"), Target.StaggerBleeds.Num(), 2);
    bGood &= TestTrue(TEXT("The older layer keeps its own ticks"), Target.StaggerBleeds.Num() == 2 && Target.StaggerBleeds[0].TicksLeft == 1);
    bGood &= TestEqual(TEXT("The tally counts every punch"), Carded.Body(Holder).TallyHits, 2);
    // A skill hit lays no layer and counts nothing.
    FLDCombatHit Skill = FFixture::Hit(Holder, Struck, 1000);
    Skill.Source.Kind = ELDCombatSourceKind::Learned;
    Skill.Source.DefinitionId = FName(CardHost);
    Skill.bDirectAbilityDamage = true;
    if (!TestTrue(TEXT("The skill hit lands: ") + Error, Carded.Apply(Skill, Error))) { return false; }
    bGood &= TestEqual(TEXT("A skill hit lays no bleed"), Target.StaggerBleeds.Num(), 2);
    bGood &= TestEqual(TEXT("A skill hit does not count"), Carded.Body(Holder).TallyHits, 2);
    return bGood;
}


// C-10 prototype on the single control path: off, nothing is recorded; on, a stun-locked contender triggers at 2 s of lost
// agency, V-Cut ends the stun, the guard refuses the next hard control and turns a knockback into a roll; V-Next keeps it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatAgencyPrototypeTest, "Lockdown.Rules.DemoBuildPrimitives.AgencyPrototype",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatAgencyPrototypeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster=F.AddBody(), Victim=F.AddBody(), Other=F.AddBody();
    const auto Commit=[&](const FLDCombatBodyRef& Ref, ELDControlKind Kind, int64 AtMs, int64 DurationMs)
    {
        F.Now(AtMs);
        FLDControlApplication App;
        App.Kind=Kind;
        App.EffectId=FGuid::NewGuid();
        App.SourceEntity=App.CreditOwner=Caster.Victim.EntityId;
        App.SourceBody=Caster;
        App.DurationMs=DurationMs;
        FString Error;
        bool bApplied=false;
        if (!F.Driver->CommitControl(F.Body(Ref),App,AtMs,bApplied,Error)) { AddError(Error); }
        return bApplied;
    };
    FLDProtoSettings& Proto=FAccess::Proto(*F.Driver);
    Proto=FLDProtoSettings();
    TestTrue(TEXT("Off: a stun lands as before"),Commit(Victim,ELDControlKind::Stun,1000,2500));
    TestTrue(TEXT("and records no agency"),F.Body(Victim).Agency.Losses.IsEmpty());
    F.Body(Victim).Stuns.Reset();
    F.Body(Victim).HardControl=FLDHardControlChain();

    Proto.bAgency=true;
    TestTrue(TEXT("On: a 2.5 s stun lands"),Commit(Victim,ELDControlKind::Stun,10000,2500));
    TestEqual(TEXT("its 1.4 s of lost agency are due at 11.4 s"),
        LDCombatControl::AgencyDueMs(F.Body(Victim).Agency,10000,Proto.Agency),int64(11400));
    F.Now(11400);
    FAccess::AdvanceAgency(*F.Driver,11400);
    FLDBodyCombatState& Body=F.Body(Victim);
    TestTrue(TEXT("V-Cut ends the stun at the trigger"),Body.Stuns.IsEmpty() && Body.Agency.GuardUntilMs==12400);
    TestFalse(TEXT("The guard refuses a new hard control"),Commit(Victim,ELDControlKind::Stun,12000,1000));
    TestTrue(TEXT("A knockback in the guard still lands"),Commit(Victim,ELDControlKind::Knockback,12100,300));
    TestTrue(TEXT("as a roll that blocks nothing"),Body.Knockbacks.IsEmpty()
        && !F.Driver->IsActionBlocked(Body,ELDCombatControlAction::Basic));
    // The rolling hard-control budget is its own rule; the first 2.5 s stun spent it, so clear it to check the guard alone.
    Body.ControlBudget=FLDHardControlBudget();
    TestTrue(TEXT("After the guard a stun lands again"),Commit(Victim,ELDControlKind::Stun,12400,500));
    FAccess::AdvanceAgency(*F.Driver,12800);
    TestEqual(TEXT("No second trigger inside the cooldown"),Body.Agency.LastTriggerMs,int64(11400));

    Proto.Agency.bCut=false;
    TestTrue(TEXT("V-Next: a 2.5 s stun lands"),Commit(Other,ELDControlKind::Stun,20000,2500));
    FAccess::AdvanceAgency(*F.Driver,21400);
    TestTrue(TEXT("it triggers but keeps the stun"),F.Body(Other).Agency.LastTriggerMs==21400 && F.Body(Other).Stuns.Num()==1);
    TestFalse(TEXT("while the next hard control is refused"),Commit(Other,ELDControlKind::Root,21500,1000));
    return true;
}

// ---- C-10 prototype criteria probe (S3b spec §C1): not a rule test, run by Scripts/RunAgencyProbe.ps1.
// The native counterpart of the L2 control_chain_model.py: the same scripted attackers (perfect chaining, controls only, no
// damage or motion) commit their controls through the authority's single control path, so diminishing returns, the agency
// meter, guard, roll and V-Cut/V-Next are the production code. Each scenario runs with the prototype off, V-Cut and V-Next;
// the victim cannot escape while IsActionBlocked(Move) or taunted, sampled every 10 ms. Writes Artifacts/ProtoAgency/agency-probe-*.json.
namespace LDAgencyProbe
{
struct FSkill
{
    const TCHAR* Name;
    ELDControlKind Kind;
    int64 DurMs, CdMs, WindupMs;
    int64 WallStunMs = 0;
    ELDControlKind ExtraKind = ELDControlKind::Slow;
    int64 ExtraMs = 0;
};
struct FAttacker { TArray<FSkill> Skills; int64 Haste = 0; int64 ReactMs = 0; };
struct FScenario { const TCHAR* Name; TArray<FAttacker> Attackers; bool bWalls = true; };
struct FPending { int64 LandMs; int32 Attacker; FSkill Skill; };
struct FSpan { int64 Start, End; };
struct FResult
{
    double NoMoveS = 0, Worst4S = 0, LongestS = 0, Combo3S = 0;
    double FirstEscapeS = -1;
    int32 Windows = 0, Triggers = 0, Guarded = 0, Rolls = 0;
    double FirstTriggerS = -1;
};

// Rank values mirrored from control_chain_model.py (content.json ranks 1-3; 2B/3B1 from the branch patches).
const FSkill S02{TEXT("S02_root"), ELDControlKind::Root, 1100, 6000, 140};
const FSkill N1{TEXT("N1_push"), ELDControlKind::Knockback, 120, 4200, 150};
const FSkill N1_3B1{TEXT("N1_3B1_root"), ELDControlKind::Root, 600, 4200, 650};
const FSkill S01{TEXT("S01_kick"), ELDControlKind::Knockback, 250, 4200, 150};
const FSkill S01Wall{TEXT("S01_2B3B1"), ELDControlKind::Knockback, 250, 4200, 150, 800};
const FSkill S09Wall{TEXT("S09_2B3B1"), ELDControlKind::Knockback, 150, 4900, 200, 800};
const FSkill S22Silence{TEXT("S22_2B3B1"), ELDControlKind::Knockback, 150, 5600, 150, 0, ELDControlKind::Silence, 1000};
const FSkill S03Stun{TEXT("S03_backstab"), ELDControlKind::Stun, 1100, 6300, 120};
const FSkill S15_2A{TEXT("S15_2A"), ELDControlKind::Taunt, 1400, 8400, 200};
const FSkill ThirdShove{TEXT("card_third_shove"), ELDControlKind::Knockback, 120, 2600, 150, 800};
const FSkill Freeze{TEXT("freeze_reaction"), ELDControlKind::Root, 1200, 4200, 150};

TArray<FScenario> Scenarios()
{
    return {
        {TEXT("A_control_solo_L10"), {{{S02, N1, S01}, 18}}},
        {TEXT("B_knockback_wall_solo"), {{{S01Wall, S09Wall, ThirdShove}, 0}}},
        {TEXT("B_knockback_open_field"), {{{S01Wall, S09Wall, ThirdShove}, 0}}, false},
        {TEXT("C_control_haste150"), {{{S02, N1_3B1, S01}, 150}}},
        {TEXT("C_control_haste400_cap"), {{{S02, N1_3B1, S01}, 400}}},
        {TEXT("D_gank_3v1"), {{{S02}}, {{S03Stun, S01}}, {{S15_2A, N1}}}},
        {TEXT("D_gank_3v1_reactive"), {{{S02}, 0, 250}, {{S03Stun, S01}, 0, 250}, {{S15_2A, N1}, 0, 250}}},
        {TEXT("F_gank_haste100_wall"), {{{S01Wall, S02}, 100}, {{S09Wall, S03Stun}, 100}, {{S15_2A, ThirdShove}, 100}}},
        {TEXT("E_freeze_plus_root"), {{{Freeze, S02, S22Silence}, 40}}},
    };
}

constexpr int64 TickMs = 10, HorizonMs = 8000, ActionWindowMs = 350, T0 = 10000;

bool IsNoMove(ELDControlKind Kind)
{ return Kind == ELDControlKind::Root || Kind == ELDControlKind::Stun || Kind == ELDControlKind::Knockback || Kind == ELDControlKind::Taunt; }

// The expiry of the instance EffectId committed on Body, -1 when none landed (refused, rolled or absent).
int64 ExpiryOf(const FLDBodyCombatState& Body, const FGuid& EffectId)
{
    for (const TArray<FLDCombatRoot>* Rows : {&Body.Roots, &Body.Stuns, &Body.Knockbacks, &Body.Disarms, &Body.Silences})
    {
        if (const FLDCombatRoot* Row = Rows->FindByPredicate([&EffectId](const FLDCombatRoot& R) { return R.EffectId == EffectId; }))
        { return Row->ExpiresAtMs; }
    }
    return Body.Taunt.IsSet() && Body.Taunt->EffectId == EffectId ? Body.Taunt->ExpiresAtMs : -1;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAgencyCriteriaProbe, "Lockdown.Probe.AgencyCriteria",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDAgencyCriteriaProbe::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDAgencyProbe;
    // The prototype's parameters come from this process's own switches (-LDProtoAgencyThreshold=... and so on).
    FLDProtoSettings Base;
    FString Error;
    if (!TestTrue(TEXT("Probe switches: ") + Error, LDProto::Parse(FCommandLine::Get(), Base, Error))) { return false; }
    struct FVariant { const TCHAR* Name; bool bAgency; bool bCut; };
    const FVariant Variants[] = {{TEXT("Off"), false, true}, {TEXT("VCut"), true, true}, {TEXT("VNext"), true, false}};
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("schema"), TEXT("lockdown.agency-probe"));
    Root->SetNumberField(TEXT("schema_version"), 1);
    Root->SetStringField(TEXT("params"), LDProto::Describe([&Base] { FLDProtoSettings S = Base; S.bAgency = true; return S; }()));
    TSharedRef<FJsonObject> Results = MakeShared<FJsonObject>();
    TMap<FString, FResult> All;
    for (const FScenario& Scenario : Scenarios())
    {
        TSharedRef<FJsonObject> PerScenario = MakeShared<FJsonObject>();
        for (const FVariant& Variant : Variants)
        {
            FFixture F;
            if (!F.Init(*this)) { return false; }
            FLDProtoSettings& Proto = FAccess::Proto(*F.Driver);
            Proto = Base;
            Proto.bAgency = Variant.bAgency;
            Proto.Agency.bCut = Variant.bCut;
            const FLDCombatBodyRef Victim = F.AddBody();
            TArray<FLDCombatBodyRef> Refs;
            TArray<FAttacker> Attackers = Scenario.Attackers;
            for (int32 Index = 0; Index < Attackers.Num(); ++Index) { Refs.Add(F.AddBody()); }
            TArray<TMap<FString, int64>> Ready;
            TArray<int64> Busy;
            Ready.SetNum(Attackers.Num());
            Busy.Init(T0, Attackers.Num());
            TArray<FPending> Pending;
            TArray<FSpan> Spans;
            TArray<bool> NoMove;
            int64 LastNoMoveEnd = MIN_int64, LastTrigger = MIN_int64, KnockEnd = MIN_int64;
            FResult R;
            const auto Commit = [&](int32 AttackerIndex, ELDControlKind Kind, int64 DurMs, int64 NowMs)
            {
                FLDBodyCombatState& Body = F.Body(Victim);
                FLDControlApplication App;
                App.Kind = Kind;
                App.EffectId = FGuid::NewGuid();
                App.SourceEntity = App.CreditOwner = Refs[AttackerIndex].Victim.EntityId;
                App.SourceBody = Refs[AttackerIndex];
                App.DurationMs = DurMs;
                const int64 GuardBefore = Body.Agency.GuardUntilMs;
                bool bApplied = false;
                FString CommitError;
                if (!F.Driver->CommitControl(Body, App, NowMs, bApplied, CommitError)) { AddError(CommitError); return; }
                const int64 End = ExpiryOf(Body, App.EffectId);
                if (End > NowMs)
                {
                    Spans.Add({NowMs, End});
                    if (IsNoMove(Kind)) { LastNoMoveEnd = FMath::Max(LastNoMoveEnd, End); }
                }
                else if (Variant.bAgency && !bApplied && NowMs < GuardBefore) { ++R.Guarded; }
                else if (Variant.bAgency && bApplied && Kind == ELDControlKind::Knockback) { ++R.Rolls; }
            };
            for (int64 Now = T0; Now < T0 + HorizonMs; Now += TickMs)
            {
                F.Now(Now);
                if (Variant.bAgency) { FAccess::AdvanceAgency(*F.Driver, Now); }
                FAccess::ExpireStatuses(*F.Driver, Now);
                const FLDBodyCombatState& Body = F.Body(Victim);
                if (Body.Agency.LastTriggerMs != LastTrigger && Body.Agency.LastTriggerMs == Now)
                {
                    LastTrigger = Now;
                    ++R.Triggers;
                    if (R.FirstTriggerS < 0) { R.FirstTriggerS = double(Now - T0) / 1000.; }
                    if (Variant.bCut)
                    {
                        for (FSpan& Span : Spans) { Span.End = FMath::Min(Span.End, Now); }
                        LastNoMoveEnd = FMath::Min(LastNoMoveEnd, Now);
                    }
                }
                for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
                {
                    if (Pending[Index].LandMs > Now) { continue; }
                    const FPending Land = Pending[Index];
                    Pending.RemoveAt(Index);
                    Commit(Land.Attacker, Land.Skill.Kind, Land.Skill.DurMs, Now);
                    if (Land.Skill.ExtraMs > 0) { Commit(Land.Attacker, Land.Skill.ExtraKind, Land.Skill.ExtraMs, Now); }
                    if (Land.Skill.WallStunMs > 0 && Scenario.bWalls && Land.Skill.Kind == ELDControlKind::Knockback)
                    { Pending.Add({Now + Land.Skill.DurMs, Land.Attacker, FSkill{TEXT("wall"), ELDControlKind::Stun, Land.Skill.WallStunMs, 0, 0}}); }
                }
                // The no-move lock now running (every live root, stun, knockback or taunt ends by its latest expiry).
                int64 LockEnd = Now;
                for (const TArray<FLDCombatRoot>* Rows : {&Body.Roots, &Body.Stuns, &Body.Knockbacks})
                { for (const FLDCombatRoot& Row : *Rows) { if (Row.ExpiresAtMs > Now) { LockEnd = FMath::Max(LockEnd, Row.ExpiresAtMs); } } }
                if (Body.Taunt.IsSet() && Body.Taunt->ExpiresAtMs > Now) { LockEnd = FMath::Max(LockEnd, Body.Taunt->ExpiresAtMs); }
                for (int32 A = 0; A < Attackers.Num(); ++A)
                {
                    if (Now < Busy[A]) { continue; }
                    for (const FSkill& Skill : Attackers[A].Skills)
                    {
                        if (Now < Ready[A].FindOrAdd(Skill.Name, T0)) { continue; }
                        const int64 SeenEnd = LastNoMoveEnd == MIN_int64 ? MIN_int64 : LastNoMoveEnd + Attackers[A].ReactMs;
                        if (Now + Skill.WindupMs < FMath::Max(LockEnd, SeenEnd)) { continue; }
                        Pending.Add({Now + Skill.WindupMs, A, Skill});
                        Ready[A].Add(Skill.Name, Now + FMath::Max<int64>(300, Skill.CdMs * 100 / (100 + Attackers[A].Haste)));
                        Busy[A] = Now + Skill.WindupMs;
                        break;
                    }
                }
                // A taunted body walks only at its taunter (forced), so it cannot escape either: the L2 model's no-move set.
                const FLDBodyCombatState& Sampled = F.Body(Victim);
                NoMove.Add(F.Driver->IsActionBlocked(Sampled, ELDCombatControlAction::Move)
                    || (Sampled.Taunt.IsSet() && Sampled.Taunt->ExpiresAtMs > Now));
            }
            // The L2 measures: no-move total, worst 4 s, longest run, the first 0.35 s window and the first three controls.
            int64 Run = 0, Cur = 0, Longest = 0, Total = 0;
            for (int32 Tick = 0; Tick < NoMove.Num(); ++Tick)
            {
                if (NoMove[Tick])
                {
                    Total += TickMs; Cur += TickMs; Longest = FMath::Max(Longest, Cur);
                    if (Run >= ActionWindowMs) { ++R.Windows; }
                    Run = 0;
                }
                else
                {
                    Cur = 0; Run += TickMs;
                    if (Run >= ActionWindowMs && R.FirstEscapeS < 0) { R.FirstEscapeS = double(Tick * TickMs - ActionWindowMs + TickMs) / 1000.; }
                }
            }
            if (Run >= ActionWindowMs) { ++R.Windows; }
            const int32 Span4 = int32(4000 / TickMs);
            int32 Acc = 0, Worst = 0;
            for (int32 Tick = 0; Tick < NoMove.Num(); ++Tick)
            {
                Acc += NoMove[Tick] ? 1 : 0;
                if (Tick >= Span4) { Acc -= NoMove[Tick - Span4] ? 1 : 0; }
                Worst = FMath::Max(Worst, Acc);
            }
            Spans.Sort([](const FSpan& A, const FSpan& B) { return A.Start != B.Start ? A.Start < B.Start : A.End < B.End; });
            for (int32 Index = 0; Index < FMath::Min(3, Spans.Num()); ++Index) { R.Combo3S += double(Spans[Index].End - Spans[Index].Start) / 1000.; }
            R.NoMoveS = double(Total) / 1000.;
            R.Worst4S = double(Worst * TickMs) / 1000.;
            R.LongestS = double(Longest) / 1000.;
            const double BaseCombo = Variant.bAgency ? All.FindRef(FString(Scenario.Name) + TEXT("/Off")).Combo3S : R.Combo3S;
            All.Add(FString(Scenario.Name) + TEXT("/") + Variant.Name, R);
            TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
            Out->SetNumberField(TEXT("no_move_s"), R.NoMoveS);
            Out->SetNumberField(TEXT("worst_4s_no_move_s"), R.Worst4S);
            Out->SetNumberField(TEXT("longest_no_move_s"), R.LongestS);
            Out->SetNumberField(TEXT("first_escape_s"), R.FirstEscapeS);
            Out->SetNumberField(TEXT("escape_windows"), R.Windows);
            Out->SetNumberField(TEXT("combo3_s"), R.Combo3S);
            Out->SetNumberField(TEXT("combo3_retained"), BaseCombo > 0 ? R.Combo3S / BaseCombo : 0.);
            Out->SetNumberField(TEXT("triggers"), R.Triggers);
            Out->SetNumberField(TEXT("first_trigger_s"), R.FirstTriggerS);
            Out->SetNumberField(TEXT("guarded_hard_controls"), R.Guarded);
            Out->SetNumberField(TEXT("rolled_knockbacks"), R.Rolls);
            PerScenario->SetObjectField(Variant.Name, Out);
            UE_LOG(LogLDCombat, Display, TEXT("LD_PROTO_AGENCY_PROBE scenario=%s variant=%s no_move=%.2f worst4=%.2f longest=%.2f first_escape=%.2f windows=%d combo3=%.2f retained=%.2f triggers=%d first_trigger=%.2f guarded=%d rolls=%d"),
                Scenario.Name, Variant.Name, R.NoMoveS, R.Worst4S, R.LongestS, R.FirstEscapeS, R.Windows, R.Combo3S,
                BaseCombo > 0 ? R.Combo3S / BaseCombo : 0., R.Triggers, R.FirstTriggerS, R.Guarded, R.Rolls);
        }
        Results->SetObjectField(Scenario.Name, PerScenario);
    }
    Root->SetObjectField(TEXT("results"), Results);
    // S3b spec §C1 criteria answerable here (the 7-AI match and the human ones are not): per prototype variant.
    TSharedRef<FJsonObject> Criteria = MakeShared<FJsonObject>();
    for (const TCHAR* Variant : {TEXT("VCut"), TEXT("VNext")})
    {
        const FString V(Variant);
        const int32 SoloTriggers = All.FindRef(TEXT("A_control_solo_L10/") + V).Triggers + All.FindRef(TEXT("B_knockback_open_field/") + V).Triggers;
        const double Off3 = All.FindRef(TEXT("D_gank_3v1/Off")).Combo3S;
        const double Kept = Off3 > 0 ? All.FindRef(TEXT("D_gank_3v1/") + V).Combo3S / Off3 : 0.;
        const double Escape = All.FindRef(TEXT("F_gank_haste100_wall/") + V).FirstEscapeS;
        const auto Verdict = [](bool bPass, bool bFail) { return bPass ? TEXT("pass") : bFail ? TEXT("fail") : TEXT("between"); };
        TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
        C->SetNumberField(TEXT("solo_combo_triggers"), SoloTriggers);
        C->SetStringField(TEXT("solo_combo"), Verdict(SoloTriggers == 0, SoloTriggers > 0));
        C->SetNumberField(TEXT("gank_first_round_retained"), Kept);
        C->SetStringField(TEXT("gank_first_round"), Verdict(Kept >= .85, Kept < .75));
        C->SetNumberField(TEXT("wall_gank_haste100_first_escape_s"), Escape);
        C->SetStringField(TEXT("wall_gank_haste100_first_escape"), Verdict(Escape >= 0 && Escape <= 1.5, Escape < 0 || Escape > 2.0));
        Criteria->SetObjectField(V, C);
        UE_LOG(LogLDCombat, Display, TEXT("LD_PROTO_AGENCY_CRITERIA variant=%s solo_triggers=%d (%s) gank_retained=%.2f (%s) wall_first_escape=%.2f (%s)"),
            *V, SoloTriggers, Verdict(SoloTriggers == 0, SoloTriggers > 0), Kept, Verdict(Kept >= .85, Kept < .75),
            Escape, Verdict(Escape >= 0 && Escape <= 1.5, Escape < 0 || Escape > 2.0));
    }
    Root->SetObjectField(TEXT("criteria"), Criteria);
    FString Text;
    const auto Writer = TJsonWriterFactory<>::Create(&Text);
    if (!TestTrue(TEXT("Probe report serializes"), FJsonSerializer::Serialize(Root, Writer))) { return false; }
    const FString Path = FPaths::ProjectDir() / TEXT("Artifacts/ProtoAgency") / FString::Printf(TEXT("agency-probe-%s.json"),
        *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
    if (!TestTrue(TEXT("Probe report written: ") + Path, FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)))
    { return false; }
    UE_LOG(LogLDCombat, Display, TEXT("LD_PROTO_AGENCY_PROBE_REPORT %s"), *FPaths::ConvertRelativePathToFull(Path));
    return true;
}

// The owner view's growth card counts (FLDCombatCardStackView): K17 counts the match's contender hits; a count of 0 has no
// row, and a dead contender keeps K17's match hits.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOwnerCardStacksTest, "Lockdown.Rules.Combat.Cards.OwnerStacks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDOwnerCardStacksTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Place(Holder, 0, 0);
    const FName Skill(TEXT("craft_q_targeted"));
    if (!InstallCards(*this, F, Holder, 9, {{TEXT("card_practice"), ELDCardTargetKind::Skill, Skill}})) { return false; }
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
    Track.Kind = ELDCombatSourceKind::Learned;
    Track.DefinitionId = Skill;
    Track.ReadyAtMs = 1000;
    Record.CardGrowth.SkillHits.Add(1, 4);
    // Phase 2E 连胜赌注: the count the stacks show is the layers (hundredths).
    Record.CardGrowth.SkillLayersC.Add(1, 400);
    FLDBodyCombatState& Body = F.Body(Holder);
    TArray<FLDCombatCardStackView> Stacks;
    if (!TestTrue(TEXT("The owner card stacks build"),
        FAccess::OwnerCardStacks(*F.Driver, Record, &Body, Body.AttributeProjection, 10000, Stacks))) { return false; }
    const auto Count = [&Stacks](const TCHAR* Card)
    {
        const FLDCombatCardStackView* Row = Stacks.FindByPredicate([Card](const FLDCombatCardStackView& R) { return R.CardId == FName(Card); });
        return Row ? Row->Count : 0;
    };
    TestEqual(TEXT("K17: 4 contender hits this match"), Count(TEXT("card_practice")), 4);
    const FLDCombatCardStackView* Practice = Stacks.FindByPredicate([](const FLDCombatCardStackView& R) { return R.CardId == FName(TEXT("card_practice")); });
    TestTrue(TEXT("A row names its installed copy"), Practice && Practice->Serial == 1);
    if (!TestTrue(TEXT("The stacks build for a dead contender"),
        FAccess::OwnerCardStacks(*F.Driver, Record, nullptr, Body.AttributeProjection, 10000, Stacks))) { return false; }
    TestTrue(TEXT("Dead: only the match's skill hits remain"), Stacks.Num() == 1 && Count(TEXT("card_practice")) == 4);
    return true;
}

// #450 扎手: a direct hit on the holder queues one reflection at the attacker; each copy reflects 25%, and 0.1% per point
// of the holder's resistance joins once whatever the copies.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleSpikyHideTest, "Lockdown.Rules.Combat.Cards.SpikyHide",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleSpikyHideTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_spiky_hide"), ELDDemoEffectOp::Thorns, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDCombatBodyRef Attacker = F.AddBody(ELDVictimKind::Contender, 200000);
    FLDBodyCombatState& Body = F.Body(Holder);
    const int64 ResistP2 = Body.AttributeProjection.Final.ResistP2;
    const int64 BeforeP2 = Body.Resources.HpP2;
    FString Error;
    if (!TestTrue(TEXT("The attacker's hit lands: ") + Error, F.Apply(FFixture::Hit(Attacker, Holder, 20000), Error))) { return false; }
    const int64 DamageP2 = BeforeP2 - Body.Resources.HpP2;
    const int64 ShareBp = CopiesTotal(2500, Copies) + ResistP2 / 100 * 10;
    const int64 Want = DamageP2 / 10000 * ShareBp + DamageP2 % 10000 * ShareBp / 10000;
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const FLDCombatHit* Reflect = Pending.FindByPredicate([](const FLDCombatHit& Hit) { return Hit.bReflect; });
    return TestTrue(FString::Printf(TEXT("扎手 x%d: one reflection of %lld (damage %lld, resistance %lld; got %lld)"), Copies, Want,
        DamageP2, ResistP2, Reflect ? Reflect->BaseP2 : -1),
        DamageP2 > 0 && ResistP2 > 0 && Reflect && Reflect->Target == Attacker && Reflect->Source.Kind == ELDCombatSourceKind::Card
        && Reflect->Source.DefinitionId == FName(TEXT("card_spiky_hide")) && Reflect->BaseP2 == Want
        && Pending.FilterByPredicate([](const FLDCombatHit& Hit) { return Hit.bReflect; }).Num() == 1);
});
}

// Schema 51 反伤 feedback: the reflection committed on its attacker, and only it, is shown on that body (ELDMechanicFx::ThornReturn
// through ALDCombatDirector::NoteThornReturn) naming the attacker and the holder, with the share of the attacker's health it took.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleSpikyHideFeedbackTest, "Lockdown.Rules.Combat.Cards.SpikyHideFeedback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleSpikyHideFeedbackTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_spiky_hide"), ELDDemoEffectOp::Thorns, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDCombatBodyRef Attacker = F.AddBody(ELDVictimKind::Contender, 200000);
    FString Error;
    if (!TestTrue(TEXT("The attacker's hit lands: ") + Error, F.Apply(FFixture::Hit(Attacker, Holder, 20000), Error))) { return false; }
    bool bGood = TestEqual(TEXT("The hit on the holder is no thorn return"), int32(FAccess::ThornReturnsShown(*F.Driver)), 0);
    const FLDCombatHit* Queued = FAccess::PendingHits(*F.Driver).FindByPredicate([](const FLDCombatHit& Hit) { return Hit.bReflect; });
    if (!TestNotNull(TEXT("The reflection is queued"), Queued)) { return false; }
    const FLDCombatHit Reflect = *Queued;
    FAccess::PendingHits(*F.Driver).Reset();
    const FLDBodyCombatState& Struck = F.Body(Attacker);
    const int64 BeforeP2 = Struck.Resources.HpP2 + Struck.Resources.ShieldP2;
    if (!TestTrue(TEXT("The reflection resolves on the attacker: ") + Error, F.Apply(Reflect, Error))) { return false; }
    const int64 TakenP2 = BeforeP2 - Struck.Resources.HpP2 - Struck.Resources.ShieldP2;
    const auto& Note = FAccess::LastThornReturn(*F.Driver);
    bGood &= TestTrue(FString::Printf(TEXT("扎手 x%d: the committed reflection (%lld) is shown once on its attacker at strength %d"), Copies,
        TakenP2, int32(Note.Strength)), TakenP2 > 0 && FAccess::ThornReturnsShown(*F.Driver) == 1 && Note.Attacker == Attacker
        && Note.Holder == Holder && Note.Strength == LDObservation::ThornStrengthOf(TakenP2, Struck.Resources.MaxHpP2));
    return bGood;
});
}

// Schema 51 ReflectWindow: the cue flag the server publishes (and the observer's own flags) holds exactly while the body's
// reflect_stance window lies ahead of the authority clock, and clears the moment it ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDReflectWindowCueTest, "Lockdown.Rules.Combat.ReflectWindowCue",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDReflectWindowCueTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Holder);
    const auto Window = [&Body](int64 NowMs) { return int32(ALDCombatDirector::ControlWindowFlags(Body, NowMs) & LDObservation::ReflectWindow); };
    const auto Published = [&](int64 NowMs) -> int32
    {
        F.Now(NowMs);
        FLDObservedPublicFacts Facts;
        FString Error;
        if (!FAccess::AppendObservedAction(*F.Driver, F.Actor(Holder), NowMs, Facts, Error)) { AddError(TEXT("The public facts: ") + Error); return -1; }
        return int32(Facts.CueFlags & LDObservation::ReflectWindow);
    };
    const auto Own = [&](int64 NowMs)
    {
        F.Now(NowMs);
        return int32(F.Driver->OwnObservedFlags(Holder.Victim.EntityId) & LDObservation::ReflectWindow);
    };
    const int32 On = int32(LDObservation::ReflectWindow);
    bool bGood = TestTrue(TEXT("Without a window no flag"), Window(1000) == 0 && Published(1000) == 0 && Own(1000) == 0);
    Body.ReflectUntilMs = 1800;
    bGood &= TestTrue(TEXT("The open window is public and own"), Window(1000) == On && Published(1000) == On && Own(1000) == On);
    bGood &= TestTrue(TEXT("Its last millisecond still flags"), Window(1799) == On && Published(1799) == On && Own(1799) == On);
    bGood &= TestTrue(TEXT("Its end clears the flag"), Window(1800) == 0 && Published(1800) == 0 && Own(1800) == 0);
    bGood &= TestTrue(TEXT("After it no flag"), Window(2500) == 0 && Published(2500) == 0 && Own(2500) == 0);
    // A camp member wears the window too (any body kind).
    const FLDCombatBodyRef Member = F.AddBody(ELDVictimKind::CampMember);
    F.Body(Member).ReflectUntilMs = 3000;
    bGood &= TestEqual(TEXT("A camp member's open window flags"),
        int32(ALDCombatDirector::ControlWindowFlags(F.Body(Member), 2000) & LDObservation::ReflectWindow), On);
    // The body wears it as a look at its feet (ULDHumanoidVisualComponent's worn looks).
    bGood &= TestTrue(TEXT("The reflect window has a worn look"),
        LDHitVfx::CardAuraLookOf(LDObservation::ReflectWindow).System != LDSliceVfx::ESystem::Count
        && (ULDHumanoidVisualComponent::WornLookMask & LDObservation::ReflectWindow) != 0);
    return bGood;
}

// 黏上了 (chase_steal on the body): every primary basic on one target lays a layer (one set per holder, copies add their
// shares); the holder runs faster and the target slower by the layers' share, the holder's own hits ignore their resistance
// share, and a basic on another target starts over and frees the first.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleStickyFistsTest, "Lockdown.Rules.Combat.Cards.StickyFists",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleStickyFistsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_sticky_fists"), ELDDemoEffectOp::ChaseSteal, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 200000);
    const FLDCombatBodyRef Other = F.AddBody(ELDVictimKind::Contender, 200000);
    F.Place(Holder, 0, 0);
    F.Place(Target, 100, 0);
    F.Place(Other, 0, 100);
    if (!InstallCards(*this, F, Target, 6, {}) || !InstallCards(*this, F, Other, 6, {})) { return false; }
    F.Now(1000);
    const auto Speed = [&F](const FLDCombatBodyRef& Ref)
    {
        const FLDDemoRational& Value = F.Body(Ref).AttributeProjection.Final.MoveSpeedCmPerSec;
        return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.;
    };
    const double HolderBefore = Speed(Holder), TargetBefore = Speed(Target);
    for (int32 Index = 0; Index < 3; ++Index) { if (!Basic(*this, F, Holder, Target) || !Drain(*this, F)) { return false; } }
    FLDBodyCombatState& Body = F.Body(Holder);
    bool bGood = TestTrue(FString::Printf(TEXT("黏上了 x%d: three basics lay three layers on the target (got %d)"), Copies, Body.ChaseStacks),
        Body.ChaseStacks == 3 && Body.ChaseTarget == Target);
    bGood &= TestTrue(FString::Printf(TEXT("黏上了 x%d: the holder runs faster (%.1f -> %.1f) and the target slower (%.1f -> %.1f)"), Copies,
        HolderBefore, Speed(Holder), TargetBefore, Speed(Target)), Speed(Holder) > HolderBefore && Speed(Target) < TargetBefore);
    // The holder's own hit ignores the layers' resistance share; with the layers gone the same hit takes less.
    F.Body(Target).AttributeProjection.Final.ResistP2 = 5000;
    const auto Loss = [&]()
    {
        const int64 BeforeP2 = F.Body(Target).Resources.HpP2;
        FString Error;
        return F.Apply(FFixture::Hit(Holder, Target, 20000), Error) ? BeforeP2 - F.Body(Target).Resources.HpP2 : int64(-1);
    };
    const int64 Chased = Loss();
    const int32 Layers = Body.ChaseStacks;
    Body.ChaseStacks = 0;
    F.Body(Target).AttributeProjection.Final.ResistP2 = 5000;
    const int64 Plain = Loss();
    Body.ChaseStacks = Layers;
    bGood &= TestTrue(FString::Printf(TEXT("黏上了 x%d: the holder's hit through the layers takes more (%lld > %lld)"), Copies, Chased, Plain),
        Plain > 0 && Chased > Plain);
    // Each layer ignores resist_ratio (1.2%, 65% of it for a second copy) of the resistance: three layers on 50 resistance
    // ignore 1.8 for one copy, so the hit meets 100 / (100 + 50 - 1.8) instead of 100 / 150.
    const int64 MetP2 = 15000 - CopiesTotal(120, Copies) * 3 / 2;
    const int64 Want = Plain * 15000 / MetP2;
    bGood &= TestTrue(FString::Printf(TEXT("黏上了 x%d: the layers ignore 1.2%% of the resistance each (%lld, want %lld)"), Copies, Chased, Want),
        FMath::Abs(Chased - Want) <= 2);
    // Another target starts over and frees the first.
    if (!Basic(*this, F, Holder, Other) || !Drain(*this, F)) { return false; }
    bGood &= TestTrue(TEXT("黏上了: a basic on another target starts one layer on it"), Body.ChaseStacks == 1 && Body.ChaseTarget == Other);
    bGood &= TestTrue(FString::Printf(TEXT("黏上了: the first target moves at its own speed again (%.1f)"), Speed(Target)),
        FMath::IsNearlyEqual(Speed(Target), TargetBefore, .01));
    return bGood;
});
}

// 挤开: a dash contact (or a leap landing) of its host shoves the touched body away; a 非攻击 host shoves without the bonus
// max HP damage; another skill of the holder shoves nobody.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleShoveThroughTest, "Lockdown.Rules.Combat.Cards.ShoveThrough",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleShoveThroughTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bNonAttack : {false, true})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 300000);
        const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 100000);
        F.Place(Holder, 0, 0);
        F.Place(Target, 80, 0);
        const TCHAR* Host = TEXT("craft_e_targeted");
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_shove_through"), ELDCardTargetKind::Skill, FName(Host)}})
            || !InstallCards(*this, F, Target, 6, {})) { return false; }
        FLDBodyCombatState& Body = F.Body(Holder);
        if (bNonAttack) { Body.AttributeProjection.NonAttackActives.Add(FName(Host)); }
        F.Now(1000);
        FString Error;
        if (!TestTrue(TEXT("Another skill's contact: ") + Error,
            FAccess::Shove(*F.Driver, Body, SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_targeted")), Target, 1000, Error))) { return false; }
        const auto* Move = Cast<ULDCharacterMovementComponent>(F.Actor(Target).GetCharacterMovement());
        bGood &= TestTrue(TEXT("挤开: another skill's contact shoves nobody"), Move && !Move->IsDashing() && FAccess::PendingHits(*F.Driver).IsEmpty());
        if (!TestTrue(TEXT("The host's contact: ") + Error,
            FAccess::Shove(*F.Driver, Body, SourceOf(ELDCombatSourceKind::Learned, Host), Target, 1000, Error))) { return false; }
        bGood &= TestTrue(FString::Printf(TEXT("挤开%s: the touched body is shoved off"), bNonAttack ? TEXT(" (非攻击)") : TEXT("")),
            Move && Move->IsDashing());
        const bool bDamage = FAccess::PendingHits(*F.Driver).ContainsByPredicate([&](const FLDCombatHit& Hit)
        { return Hit.Target == Target && Hit.bAddedDamage && Hit.BaseP2 > 0; });
        if (bNonAttack) { bGood &= TestFalse(TEXT("挤开 on a 非攻击 skill adds no damage"), bDamage); }
    }
    // The release's push modifiers push the shoved body as much farther.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const TCHAR* Host = TEXT("craft_e_targeted");
        const auto Shoved = [&](int64 ScaleBp, double AddCm, double Y) -> double
        {
            const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 300000);
            const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 100000);
            F.Place(Holder, 0, Y);
            F.Place(Target, 80, Y);
            if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_shove_through"), ELDCardTargetKind::Skill, FName(Host)}})
                || !InstallCards(*this, F, Target, 6, {})) { return -1.; }
            FString Error;
            FVector Push;
            return FAccess::ShoveScaled(*F.Driver, F.Body(Holder), SourceOf(ELDCombatSourceKind::Learned, Host), Target, 1000, ScaleBp, AddCm, Error)
                && PushOf(F, Target, Push) ? Push.Size2D() : -1.;
        };
        F.Now(1000);
        const double Plain = Shoved(10000, 0., 0.), Farther = Shoved(15000, 20., 600.);
        bGood &= TestTrue(FString::Printf(TEXT("挤开 takes the push modifiers (%.1f -> %.1f cm)"), Plain, Farther),
            Plain > 0. && FMath::IsNearlyEqual(Farther, Plain * 1.5 + 20., 1.));
    }
    return bGood;
}

// 卖血 and the 放血 recipe (血契 + 吸血): the health a release paid becomes damage, never on a 非攻击 skill.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRulePaidHealthNonAttackTest, "Lockdown.Rules.Combat.Cards.PaidHealthNonAttack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRulePaidHealthNonAttackTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    const TCHAR* Host = TEXT("craft_q_targeted");
    for (const bool bRecipe : {false, true})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 300000);
        const TArray<FCard> Cards = bRecipe
            ? TArray<FCard>{{TEXT("build_blood_pact"), ELDCardTargetKind::Skill, FName(Host)}, {TEXT("build_leech"), ELDCardTargetKind::Skill, FName(Host)}}
            : TArray<FCard>{{TEXT("build_blood_money"), ELDCardTargetKind::Skill, FName(Host)}};
        if (!InstallCards(*this, F, Holder, 6, Cards)) { return false; }
        FLDBodyCombatState& Body = F.Body(Holder);
        const FLDCombatSourceRef Exit = SourceOf(ELDCombatSourceKind::Learned, Host);
        TArray<FLDPassiveEffectRef> Paid;
        FString Error;
        if (!TestTrue(TEXT("The paid-health rows collect: ") + Error, FAccess::CardsOn(*F.Driver, Body, ELDDemoEffectOp::HpPaidDamage, Exit, Paid, Error))) { return false; }
        bGood &= TestTrue(bRecipe ? TEXT("放血: the recipe turns the paid health into damage") : TEXT("卖血 turns the paid health into damage"), !Paid.IsEmpty());
        Body.AttributeProjection.NonAttackActives.Add(FName(Host));
        if (!TestTrue(TEXT("The 非攻击 rows collect: ") + Error, FAccess::CardsOn(*F.Driver, Body, ELDDemoEffectOp::HpPaidDamage, Exit, Paid, Error))) { return false; }
        bGood &= TestTrue(bRecipe ? TEXT("放血 on a 非攻击 skill adds no damage") : TEXT("卖血 on a 非攻击 skill adds no damage"), Paid.IsEmpty());
    }
    return bGood;
}

// 沉肩闷撞 (was 别站这儿) and the zone cap: a caster keeps at most GROUND.MaxPerOwner zones standing (the oldest end first), and a
// demolishing blast ends another owner's zones it reaches, never its own caster's.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryZoneCapTest, "Lockdown.Rules.Combat.Library.ZoneCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryZoneCapTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody();
    const FLDCombatBodyRef Enemy = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Enemy, 2000, 0);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_no_loitering"), ELDCardTargetKind::Skill, FName(Host)}})
        || !ActiveTerms(*this, F, Host, Terms)
        || !TestTrue(TEXT("The host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
    { return false; }
    const int32 Cap = int32(F.Catalog->Get().Parameters.Ground.MaxPerOwner);
    int64 NowMs = 1000;
    for (int32 Index = 0; Index <= Cap; ++Index)
    {
        F.Now(NowMs);
        if (!TestTrue(TEXT("The release lays its zone: ") + Error, FAccess::ReleaseTerms(*F.Driver, F.Body(Owner), Source, Terms,
            F.Foot(Owner), F.Foot(Owner) + FVector(200. + 50. * Index, 0., 0.), Error))) { return false; }
        NowMs += 10;
    }
    const auto Standing = [&F, &NowMs](const FGuid& Entity)
    {
        return int32(Algo::CountIf(FAccess::Zones(*F.Driver), [&](const FLDCombatZone& Zone) { return Zone.SourceEntity == Entity && Zone.EndMs > NowMs; }));
    };
    bool bGood = TestEqual(FString::Printf(TEXT("%d releases leave the cap of %d zones standing"), Cap + 1, Cap), Standing(Owner.Victim.EntityId), Cap);
    // An enemy's demolish reaches every zone of the owner; the owner's own blast ends none of them.
    FLDCombatHit Blast = FFixture::Hit(Owner, Enemy, 0);
    Blast.EffectId = FGuid::NewGuid();
    Blast.DemolishBp = 10000;
    FAccess::Demolish(*F.Driver, F.Foot(Owner) + FVector(300., 0., 0.), 800., Blast, NowMs);
    const int32 AfterOwn = FAccess::Zones(*F.Driver).Num();
    bGood &= TestTrue(TEXT("The caster's own demolish ends none of its zones"), AfterOwn > 0);
    Blast = FFixture::Hit(Enemy, Owner, 0);
    Blast.EffectId = FGuid::NewGuid();
    Blast.DemolishBp = 10000;
    FAccess::Demolish(*F.Driver, F.Foot(Owner) + FVector(300., 0., 0.), 800., Blast, NowMs);
    bGood &= TestEqual(TEXT("An enemy's demolish ends every zone it reaches"), FAccess::Zones(*F.Driver).Num(), 0);
    return bGood;
}

// #450 蓄势: idle charge counts whole intervals without damage up to the card's max stacks (5), per copy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleChargeUpTest, "Lockdown.Rules.Combat.Cards.ChargeUp",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleChargeUpTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_charge_up"), ELDDemoEffectOp::IdleCharge, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDBodyCombatState& Body = F.Body(Holder);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    // A long fight without damage: far more whole intervals than the cap.
    const int64 NowMs = 100000;
    Body.FightStartedAtMs = Body.IdleSinceMs = 1000;
    Body.MomentumEngagedAtMs = NowMs;
    TArray<FLDCombatCardStackView> Stacks;
    if (!TestTrue(TEXT("The owner card stacks build"),
        FAccess::OwnerCardStacks(*F.Driver, Record, &Body, Body.AttributeProjection, NowMs, Stacks))) { return false; }
    const int32 Charged = Algo::CountIf(Stacks, [](const FLDCombatCardStackView& Row)
    { return Row.CardId == FName(TEXT("card_charge_up")) && Row.Count == 5; });
    if (!TestEqual(FString::Printf(TEXT("蓄势 x%d: every copy holds its cap of 5 charges"), Copies), Charged, Copies)) { return false; }
    // The capped charge amplifies the next hit by 5 x 8% per copy; a burn tick neither takes it.
    const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 200000);
    FLDCombatHit Hit = FFixture::Hit(Holder, Target, 10000);
    FString Error;
    if (!TestEqual(FString::Printf(TEXT("蓄势 x%d: the capped charge amplifies the next hit"), Copies),
        FactorBp(*this, F, Holder, Target, Hit, NowMs), int64(5 * CopiesTotal(800, Copies))))
    { return false; }
    FLDCombatHit Burn = Hit;
    Burn.bBurnTick = true;
    if (!TestEqual(TEXT("A burn tick takes no charge"), FactorBp(*this, F, Holder, Target, Burn, NowMs), int64(0))) { return false; }
    // Nor does a bleed or rot tick, and landing one keeps the charge.
    FLDCombatHit Dot = FFixture::Hit(Holder, Target, 10000);
    Dot.bDotTick = true;
    if (!TestEqual(TEXT("A DoT tick takes no charge"), FactorBp(*this, F, Holder, Target, Dot, NowMs), int64(0))) { return false; }
    F.Now(NowMs);
    if (!TestTrue(TEXT("The DoT tick lands: ") + Error, F.Apply(Dot, Error) && F.Flush(Error))
        || !TestEqual(TEXT("A DoT tick keeps the idle clock"), Body.IdleSinceMs, int64(1000))) { return false; }
    // A damaging hit spends it: the idle clock restarts at the hit and recharges one step per whole second.
    F.Now(NowMs);
    if (!TestTrue(TEXT("The charged hit lands: ") + Error, F.Apply(Hit, Error) && F.Flush(Error))) { return false; }
    if (!TestEqual(TEXT("The hit resets the idle clock"), Body.IdleSinceMs, NowMs)) { return false; }
    Body.MomentumEngagedAtMs = NowMs + 2500;
    return TestEqual(FString::Printf(TEXT("蓄势 x%d: 2.5 s later two steps are back"), Copies),
        FactorBp(*this, F, Holder, Target, Hit, NowMs + 2500), int64(2 * CopiesTotal(800, Copies)));
});
}

// #450 盯死一个: focus attack speed counts live stacks up to the card's max stacks (10), per copy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleHeatedUpTest, "Lockdown.Rules.Combat.Cards.HeatedUp",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleHeatedUpTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_heated_up"), ELDDemoEffectOp::FocusAttackSpeed, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDBodyCombatState& Body = F.Body(Holder);
    const int64 MaxP2 = Body.Resources.MaxHpP2;
    int64 Few = 0, Many = 0;
    FString Error;
    if (!TestTrue(TEXT("The card haste reads: ") + Error,
        LDCombatSourceRules::CardHasteBp(Body.AttributeProjection, MaxP2, MaxP2, 4, F.Catalog.Get(), Few, Error)
        && LDCombatSourceRules::CardHasteBp(Body.AttributeProjection, MaxP2, MaxP2, 15, F.Catalog.Get(), Many, Error))) { return false; }
    return TestTrue(FString::Printf(TEXT("盯死一个 x%d: 4 stacks give %lld bp (want %d), 15 stacks stop at the cap of 10 with %lld bp (want %d)"),
        Copies, Few, int32(4 * CopiesTotal(300, Copies)), Many, int32(10 * CopiesTotal(300, Copies))),
        Few == 4 * CopiesTotal(300, Copies) && Many == 10 * CopiesTotal(300, Copies));
});
}

// #450 站桩: standing still for the delay extends the skill cast range per copy; moving keeps it for the linger, then it ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleEagleStanceTest, "Lockdown.Rules.Combat.Cards.EagleStance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleEagleStanceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_eagle_stance"), ELDDemoEffectOp::EagleStance, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, CardHost, Terms)) { return false; }
    ALDCharacter& Actor = F.Actor(Holder);
    const FLDBodyCombatState& Body = F.Body(Holder);
    double BaseCm = 0.;
    FString Error;
    const auto RangeAt = [&](int64 NowMs, double& OutCm)
    {
        F.Now(NowMs);
        return FAccess::AdvanceSynergyStates(*F.Driver, NowMs, Error) && FAccess::CastRange(*F.Driver, Body, Terms.Target, OutCm, Error);
    };
    double Early = 0., Still = 0., Linger = 0., After = 0.;
    if (!TestTrue(TEXT("The stance starts: ") + Error, RangeAt(1000, BaseCm) && RangeAt(1799, Early) && RangeAt(1800, Still))) { return false; }
    Actor.SetActorLocation(Actor.GetActorLocation() + FVector(100., 0., 0.));
    if (!TestTrue(TEXT("The step lingers: ") + Error, RangeAt(2000, Linger))) { return false; }
    Actor.SetActorLocation(Actor.GetActorLocation() + FVector(100., 0., 0.));
    if (!TestTrue(TEXT("The linger ends: ") + Error, RangeAt(2500, After) && RangeAt(3000, After))) { return false; }
    const double Bonus = 150. * (1. + .65 * (Copies - 1));
    if (!TestTrue(FString::Printf(TEXT("站桩 x%d: base %.0f, 0.799 s %.0f, 0.8 s %.0f (want +%.0f), linger %.0f, after %.0f"),
        Copies, BaseCm, Early, Still, Bonus, Linger, After),
        FMath::IsNearlyEqual(Early, BaseCm) && FMath::IsNearlyEqual(Still, BaseCm + Bonus)
        && FMath::IsNearlyEqual(Linger, BaseCm + Bonus) && FMath::IsNearlyEqual(After, BaseCm))) { return false; }
    // Removing the last copy mid-stance drops it: a step and a re-equip later, nothing lingers.
    double Stance = 0., Reequipped = 0.;
    if (!TestTrue(TEXT("The stance is back: ") + Error, RangeAt(3400, Stance) && FMath::IsNearlyEqual(Stance, BaseCm + Bonus))) { return false; }
    FLDBodyCombatState& Mutable = F.Body(Holder);
    const FLDAttributeProjection WithCard = Mutable.AttributeProjection;
    const FLDAttributeProjectionResult Bare = ProjectCards(*F.Catalog,
        FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId).Build.Level, {});
    if (!TestTrue(TEXT("The card comes off: ") + Error, Bare.IsSuccess()
        && FAccess::InstallBodyProjection(*F.Driver, Mutable, &Actor, Bare.Value.GetValue(), 3400, Error))) { return false; }
    Actor.SetActorLocation(Actor.GetActorLocation() + FVector(100., 0., 0.));
    if (!TestTrue(TEXT("The card goes back on: ") + Error,
        FAccess::InstallBodyProjection(*F.Driver, Mutable, &Actor, WithCard, 3500, Error) && RangeAt(3500, Reequipped))) { return false; }
    return TestTrue(FString::Printf(TEXT("站桩 x%d: a re-equipped card starts from a fresh standstill (%.0f, want %.0f)"),
        Copies, Reequipped, BaseCm), FMath::IsNearlyEqual(Reequipped, BaseCm));
});
}

// #450 先手铺垫: the host's hit marks the target; another skill's native hit takes +30% per copy and spends the marks;
// the host's own hits do not, and the mark lasts 4 s.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleSetupLineTest, "Lockdown.Rules.Combat.Cards.SetupLine",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleSetupLineTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_setup_line"), ELDDemoEffectOp::SetupMark, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 400000);
    const auto SkillHit = [&](const TCHAR* Active)
    {
        FLDCombatHit Hit = FFixture::Hit(Holder, Target, 10000);
        Hit.Source = SourceOf(ELDCombatSourceKind::Learned, Active);
        Hit.bDirectAbilityDamage = true;
        return Hit;
    };
    const int64 NowMs = 5000;
    F.Now(NowMs);
    FString Error;
    if (!TestTrue(TEXT("The host's hit lands: ") + Error, F.Apply(SkillHit(CardHost), Error) && F.Flush(Error))) { return false; }
    if (!TestEqual(FString::Printf(TEXT("先手铺垫 x%d: one mark per copy"), Copies), F.Body(Holder).SetupMarks.Num(), Copies)) { return false; }
    TArray<FLDCombatSetupMark> Taken;
    if (!TestEqual(TEXT("The host's own hit takes no mark"), FactorBp(*this, F, Holder, Target, SkillHit(CardHost), NowMs, &Taken), int64(0))
        || !TestEqual(TEXT("Nor does it spend one"), Taken.Num(), 0)) { return false; }
    if (!TestEqual(TEXT("A marked hit of another skill at expiry takes nothing"),
        FactorBp(*this, F, Holder, Target, SkillHit(TEXT("craft_q_directional")), NowMs + 4000, &Taken), int64(0))) { return false; }
    if (!TestEqual(FString::Printf(TEXT("先手铺垫 x%d: another skill's hit takes +30%% per copy"), Copies),
        FactorBp(*this, F, Holder, Target, SkillHit(TEXT("craft_q_directional")), NowMs + 3999, &Taken), int64(CopiesTotal(3000, Copies)))
        || !TestEqual(TEXT("And takes every mark"), Taken.Num(), Copies)) { return false; }
    F.Now(NowMs + 1000);
    if (!TestTrue(TEXT("The follow-up lands: ") + Error, F.Apply(SkillHit(TEXT("craft_q_directional")), Error) && F.Flush(Error))) { return false; }
    return TestEqual(TEXT("The follow-up spends the marks"), F.Body(Holder).SetupMarks.Num(), 0);
});
}

// #450 连招: a release takes +15% per copy for every other skill released within 4 s (not itself, not older casts).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleComboChainTest, "Lockdown.Rules.Combat.Cards.ComboChain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleComboChainTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_combo_chain"), ELDDemoEffectOp::RecentCastAmp, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDBodyCombatState& Body = F.Body(Holder);
    const FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    const int64 NowMs = 20000;
    Body.RecentCasts = {{FName(TEXT("craft_w_ground")), NowMs - 4000}, {FName(TEXT("craft_q_directional")), NowMs - 1000},
        {FName(CardHost), NowMs - 500}, {FName(TEXT("craft_e_dash")), NowMs - 4001}};
    TArray<FLDDamageFactor> Factors;
    FString Error;
    if (!TestTrue(TEXT("The release factors read: ") + Error, FAccess::ReleaseFactors(*F.Driver, Body, Record,
        SourceOf(ELDCombatSourceKind::Learned, CardHost), NowMs, Factors, Error))) { return false; }
    int64 Sum = 0;
    for (const FLDDamageFactor& Factor : Factors) { Sum += Factor.Bp; }
    return TestEqual(FString::Printf(TEXT("连招 x%d: two other casts within 4 s give +%lld bp"), Copies, 2 * CopiesTotal(1500, Copies)),
        Sum, int64(2 * CopiesTotal(1500, Copies)));
});
}

// ---- The auto-empower experiment (EMPOWER.*, docs/systems/COMBAT_AND_GROWTH.md "自动强化实验") ----

namespace LDBuildPrimitivesTests
{
// One real ReleaseAbility of Active on Q admitted as an empowered action of Processor from a bar of StartMomentumP2; the bar
// is AtReleaseP2 when the release comes (a steal during the windup), unchanged when negative.
bool ReleaseEmpoweredOnQ(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Ref, const TCHAR* Active,
    ELDEmpowerProcessor Processor, int64 StartMomentumP2, int64 AtReleaseP2 = -1, bool bAutoRecast = false)
{
    FLDBodyCombatState& Body = F.Body(Ref);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(Active), ELDCombatEntry::Q});
    TrackOf(F, Ref, Active, 0);
    Body.Resources.MomentumP2 = AtReleaseP2 >= 0 ? AtReleaseP2 : StartMomentumP2;
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Entry = ELDCombatEntry::Q;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, Active);
    Action.Direction = FVector(1, 0, 0);
    Action.bEmpowered = Processor != ELDEmpowerProcessor::None;
    Action.EmpowerProcessor = Processor;
    Action.bAutoRecast = bAutoRecast;
    ELDCombatReject Reject = ELDCombatReject::None;
    FString Error;
    if (!FAccess::ReleaseAbility(*F.Driver, F.Actor(Ref), Body, Action, Reject, Error) || Reject != ELDCombatReject::None)
    {
        Test.AddError(FString::Printf(TEXT("Release of %s: reject %d: %s"), Active, int32(Reject), *Error));
        return false;
    }
    return true;
}

// The level-1 release terms of Active with Apply's empowered changes.
bool EmpoweredTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, FLDCombatActiveTerms& Plain, FLDCombatActiveTerms& Empowered,
    TFunctionRef<void(const FLDDemoEmpowerParameters&, FLDCombatActiveTerms&)> Apply)
{
    if (!ActiveTerms(Test, F, Active, Plain)) { return false; }
    Empowered = Plain;
    Apply(F.Catalog->Get().Parameters.Empower, Empowered);
    return true;
}
}

// D10 from a real release: the element a learned skill's element card applies becomes the trail's element without
// spellblade_echo, and two marks of different elements give the same element in either card order.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardD10ReleaseTest, "Lockdown.Rules.Combat.Cards.D10Release",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardD10ReleaseTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    const auto Mark = [](ELDDemoElement Element)
    {
        FLDDemoEffectDefinition Effect;
        Effect.Opcode = uint16(ELDDemoEffectOp::GroundMark);
        Effect.Element = Element;
        return Effect;
    };
    FLDDemoAbilityValues FireFirst, WaterFirst, ChillWithWater;
    FireFirst.Effects = {Mark(ELDDemoElement::Fire), Mark(ELDDemoElement::Water)};
    WaterFirst.Effects = {Mark(ELDDemoElement::Water), Mark(ELDDemoElement::Fire)};
    FLDDemoEffectDefinition Chill;
    Chill.Opcode = uint16(ELDDemoEffectOp::Chill);
    ChillWithWater.Effects = {Chill, Mark(ELDDemoElement::Water)};
    bool bGood = TestTrue(TEXT("Fire and water marks give fire in either card order"),
        LDCombatSourceRules::ReleaseElement(FireFirst) == ELDCombatElement::Fire
        && LDCombatSourceRules::ReleaseElement(WaterFirst) == ELDCombatElement::Fire);
    bGood &= TestTrue(TEXT("A water mark ranks before an applied chill"), LDCombatSourceRules::ReleaseElement(ChillWithWater) == ELDCombatElement::Water);
    bGood &= TestTrue(TEXT("No element: none"), LDCombatSourceRules::ReleaseElement(FLDDemoAbilityValues()) == ELDCombatElement::None);

    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Place(Holder, 0, 0);
    const TCHAR* Host = TEXT("craft_q_directional");
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_ice_trail"), ELDCardTargetKind::Body},
        {TEXT("build_blaze"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    F.Body(Holder).TrailElement = ELDCombatElement::None;
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, Host, ELDEmpowerProcessor::None, 10000)) { return false; }
    bGood &= TestTrue(TEXT("Releasing a skill with a burn card records fire"), F.Body(Holder).TrailElement == ELDCombatElement::Fire);
    if (!CompleteDash(*this, F, Holder)) { return false; }
    bGood &= TestTrue(TEXT("The next dash leaves a fire band without spellblade_echo"),
        FAccess::GroundStates(*F.Driver).ContainsByPredicate([](const FLDGroundState& Row) { return Row.Kind == ELDGroundStateKind::Fire; }));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerProcessorsTest, "Lockdown.Rules.Combat.Empower.Processors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerProcessorsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    // The bare deliveries strike; the processor follows what a composed skill does.
    for (const TCHAR* Delivery : {TEXT("craft_q_targeted"), TEXT("craft_q_directional"), TEXT("craft_q_self"), TEXT("craft_q_ground")})
    {
        FLDCombatActiveTerms Terms;
        if (!ActiveTerms(*this, F, Delivery, Terms)) { return false; }
        TestEqual(FString::Printf(TEXT("%s's processor"), Delivery),
            int32(LDAutoEmpower::ProcessorOf(ELDCombatEntry::Q, &Terms.Target, &Terms.Values)), int32(ELDEmpowerProcessor::Strike));
    }
    const auto Composed = [](ELDDemoTargetMode Mode, ELDDemoEffectOp Op)
    {
        FLDDemoTargetDefinition Target;
        Target.Mode = Mode;
        FLDDemoAbilityValues Values;
        Values.Effects.AddDefaulted_GetRef().Opcode = uint16(Op);
        return LDAutoEmpower::ProcessorOf(ELDCombatEntry::Q, &Target, &Values);
    };
    TestTrue(TEXT("An empowered-basic package is a fist, a dash a move, a self shield a guard, a zone, trap or bag a ward"),
        Composed(ELDDemoTargetMode::Self, ELDDemoEffectOp::EmpowerBasic) == ELDEmpowerProcessor::Fist
        && Composed(ELDDemoTargetMode::DirectionDash, ELDDemoEffectOp::Dash) == ELDEmpowerProcessor::Move
        && Composed(ELDDemoTargetMode::Self, ELDDemoEffectOp::Shield) == ELDEmpowerProcessor::Guard
        && Composed(ELDDemoTargetMode::GroundPoint, ELDDemoEffectOp::Zone) == ELDEmpowerProcessor::Ward
        && Composed(ELDDemoTargetMode::GroundPoint, ELDDemoEffectOp::ContactTrap) == ELDEmpowerProcessor::Ward
        && Composed(ELDDemoTargetMode::GroundPoint, ELDDemoEffectOp::Bag) == ELDEmpowerProcessor::Ward);
    TestTrue(TEXT("The basic is a fist and D a move"),
        LDAutoEmpower::ProcessorOf(ELDCombatEntry::Basic, nullptr, nullptr) == ELDEmpowerProcessor::Fist
        && LDAutoEmpower::ProcessorOf(ELDCombatEntry::Dash, nullptr, nullptr) == ELDEmpowerProcessor::Move);
    // An AI's automatic host: its best-invested entry, ties to Q, W, E, the basic, D; the basic without any skill.
    using FRow = LDAutoEmpower::FHostCandidate;
    TestEqual(TEXT("The best-invested held entry hosts"), int32(LDAutoEmpower::AutoHost({FRow{ELDCombatEntry::Q, true, 1},
        FRow{ELDCombatEntry::W, true, 3}, FRow{ELDCombatEntry::Basic, true, 2}, FRow{ELDCombatEntry::Dash, true, 3}})), int32(ELDCombatEntry::W));
    TestEqual(TEXT("A tie goes to the earlier entry"), int32(LDAutoEmpower::AutoHost({FRow{ELDCombatEntry::E, true, 2},
        FRow{ELDCombatEntry::Basic, true, 2}, FRow{ELDCombatEntry::Dash, true, 2}})), int32(ELDCombatEntry::E));
    TestEqual(TEXT("An empty slot never hosts"), int32(LDAutoEmpower::AutoHost({FRow{ELDCombatEntry::Q, false, 9},
        FRow{ELDCombatEntry::Basic, true, 0}, FRow{ELDCombatEntry::Dash, true, 0}})), int32(ELDCombatEntry::Basic));
    // B01 M-12: investment decides; a tie goes to a learned active: a bare rank-1 Q outscores a bare basic, and two cards in
    // the basic's family outscore it.
    TestEqual(TEXT("A learned Q outweighs a bare basic"), int32(LDAutoEmpower::AutoHost({
        FRow{ELDCombatEntry::Q, true, LDAutoEmpower::HostScore(0, true)}, FRow{ELDCombatEntry::Basic, true, LDAutoEmpower::HostScore(0, false)}})),
        int32(ELDCombatEntry::Q));
    TestEqual(TEXT("Two cards for the basic outweigh a bare Q"), int32(LDAutoEmpower::AutoHost({
        FRow{ELDCombatEntry::Q, true, LDAutoEmpower::HostScore(0, true)}, FRow{ELDCombatEntry::Basic, true, LDAutoEmpower::HostScore(2, false)}})),
        int32(ELDCombatEntry::Basic));
    // The approved terms keep the experiment off and its price under its threshold.
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    TestTrue(TEXT("The approved content leaves the experiment off"), !P.bEnabled && P.CostP2 > 0 && P.CostP2 <= P.ThresholdP2);
    TestTrue(TEXT("A switched-off experiment empowers nothing"), F.Driver->EmpowerTerms() == nullptr || LDAutoEmpower::Enabled(P));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerThresholdAndCostTest, "Lockdown.Rules.Combat.Empower.ThresholdAndCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerThresholdAndCostTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    // Off: S06 costs its momentum as before.
    if (!ReleaseOnQ(*this, F, Holder, TEXT("craft_q_directional"), 10000)) { return false; }
    // 快手·Q costs 20 momentum (Phase 2A).
    TestEqual(TEXT("Off, a Q release pays its momentum cost"), F.Body(Holder).Resources.MomentumP2, int64(8000));
    F.Driver->bEmpowerTestOverride = true;
    Record.EmpowerHost = ELDCombatEntry::Q;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(TEXT("craft_q_directional")), ELDCombatEntry::Q});
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = P.ThresholdP2 - 1;
    TestEqual(TEXT("Below the threshold the host's action is ordinary"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Q, nullptr, 1000)), int32(ELDEmpowerProcessor::None));
    Body.Resources.MomentumP2 = P.ThresholdP2;
    TestEqual(TEXT("At the threshold the host's action is empowered by its processor"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Q, nullptr, 1000)), int32(ELDEmpowerProcessor::Strike));
    TestEqual(TEXT("A non-host action is never empowered"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::W, nullptr, 1000)), int32(ELDEmpowerProcessor::None));
    // On: an ordinary Q costs nothing; an empowered one pays the cost once and keeps the rest of the bar.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("craft_q_directional"), ELDEmpowerProcessor::None, 3000)) { return false; }
    TestEqual(TEXT("On, a Q release costs no momentum"), F.Body(Holder).Resources.MomentumP2, int64(3000));
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("craft_q_directional"), ELDEmpowerProcessor::Strike, P.ThresholdP2)) { return false; }
    TestTrue(TEXT("The empowered release pays EMPOWER.Cost and is counted"),
        F.Body(Holder).Resources.MomentumP2 == P.ThresholdP2 - P.CostP2 && F.Body(Holder).Empowerments == 1
        && F.Body(Holder).EmpowerSpentP2 == P.CostP2);
    // A bar that fell below the cost during the windup releases normally and pays nothing.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("craft_q_directional"), ELDEmpowerProcessor::Strike, P.ThresholdP2, P.CostP2 - 1)) { return false; }
    TestTrue(TEXT("Short at the release: an ordinary release, nothing paid"),
        F.Body(Holder).Resources.MomentumP2 == P.CostP2 - 1 && F.Body(Holder).Empowerments == 1);
    // A free repeat is derived: never empowered, never paying.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("craft_q_directional"), ELDEmpowerProcessor::Strike, 10000, -1, true)) { return false; }
    TestTrue(TEXT("A repeat neither empowers nor pays"), F.Body(Holder).Resources.MomentumP2 == 10000 && F.Body(Holder).Empowerments == 1);

    Record.bUnlimitedSkills = true;
    Body.Resources.MomentumP2 = 0;
    TestEqual(TEXT("An unlimited zero-momentum host admits its empowerment"),
        FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Q, nullptr, 1000), ELDEmpowerProcessor::Strike);
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("craft_q_directional"), ELDEmpowerProcessor::Strike, 0)) { return false; }
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("craft_q_directional"), ELDEmpowerProcessor::Strike, 100)) { return false; }
    TestTrue(TEXT("Unlimited empowered releases spend no momentum and issue zero cooldown"),
        Body.Empowerments == 3 && Body.EmpowerSpentP2 == P.CostP2 && Body.Resources.MomentumP2 == 100
        && Record.Tracks[0].LastDurationMs == 0);
    F.Driver->bEmpowerTestOverride = false;
    if (!ReleaseOnQ(*this, F, Holder, TEXT("craft_q_directional"), 0)) { return false; }
    TestEqual(TEXT("A standard skill can release at zero momentum"), Body.Resources.MomentumP2, int64(0));
    Record.bUnlimitedSkills = false;
    if (!ReleaseOnQ(*this, F, Holder, TEXT("craft_q_directional"), 10000)) { return false; }
    TestTrue(TEXT("Disabling unlimited skills restores the authored cost and cooldown"),
        Body.Resources.MomentumP2 == 8000 && Record.Tracks[0].LastDurationMs > 0);
    return true;
}

// B01 M-12: an AI's automatic host follows its build's identity. Every sample's skills and cards on a record: the blood bull
// (three cards on its self Q) hosts on Q; a lone learned Q outweighs a bare basic. Each sample's pick is reported.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerAutoHostTest, "Lockdown.Rules.Combat.Empower.AutoHost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerAutoHostTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Driver->bEmpowerTestOverride = true;
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    static const ELDCombatEntry Slots[] = {ELDCombatEntry::Q, ELDCombatEntry::W, ELDCombatEntry::E};
    TMap<FString, TPair<ELDCombatEntry, ELDEmpowerProcessor>> Picks;
    for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
    {
        Record.Build.Actives.Reset();
        Record.Build.Cards.Reset();
        for (int32 Index = 0; Index < Preset.Skills.Num() && Index < 3; ++Index)
        {
            Record.Build.Actives.Add({FName(Preset.Skills[Index].Ability), Slots[Index]});
        }
        uint16 Serial = 0;
        for (const FLDBreakoutCard& Card : Preset.Cards)
        {
            FLDInstalledCardValue& Row = Record.Build.Cards.AddDefaulted_GetRef();
            Row.CardId = FName(Card.Card);
            Row.Serial = ++Serial;
            Row.TargetKind = Card.Target;
            if (Card.Target == ELDCardTargetKind::Skill && Preset.Skills.IsValidIndex(Card.Skill)) { Row.Active = FName(Preset.Skills[Card.Skill].Ability); }
        }
        const ELDCombatEntry Host = FAccess::AutoHostOf(*F.Driver, Record);
        const ELDEmpowerProcessor Processor = FAccess::EmpowerProcessorOf(*F.Driver, Record, Host);
        Picks.Add(Preset.Id, {Host, Processor});
        AddInfo(FString::Printf(TEXT("%s hosts on %s (%s)"), Preset.Id, LDAutoEmpower::EntryName(Host), LDAutoEmpower::ProcessorName(Processor)));
    }
    const auto* Bull = Picks.Find(TEXT("breakout_blood_bull"));
    TestTrue(TEXT("The blood bull (three cards on its self Q) hosts on Q"), Bull && Bull->Key == ELDCombatEntry::Q);
    // A level-1 elbow with no cards: the learned Q decides.
    Record.Build.Actives.Reset();
    Record.Build.Cards.Reset();
    Record.Build.Actives.Add({FName(TEXT("craft_q_targeted")), ELDCombatEntry::Q});
    TestEqual(TEXT("A learned Q outweighs a bare basic"), int32(FAccess::AutoHostOf(*F.Driver, Record)), int32(ELDCombatEntry::Q));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerHostCommandTest, "Lockdown.Rules.Combat.Empower.HostCommand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerHostCommandTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FAccess::SetMatch(*F.Mode);
    FLDCombatCaller Caller;
    Caller.Match = F.Mode->GetMatchContext();
    Caller.EntityId = Holder.Victim.EntityId;
    FString Reason;
    TestFalse(TEXT("Off, a host request is refused with its reason"), F.Driver->SubmitEmpowerHost(Caller, 1, ELDCombatEntry::Q, Reason) || Reason.IsEmpty());
    F.Driver->bEmpowerTestOverride = true;
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    TestTrue(TEXT("A request chooses the host"), F.Driver->SubmitEmpowerHost(Caller, 1, ELDCombatEntry::W, Reason) && Record.EmpowerHost == ELDCombatEntry::W);
    TestTrue(TEXT("A repeated or older sequence changes nothing"), F.Driver->SubmitEmpowerHost(Caller, 1, ELDCombatEntry::E, Reason)
        && F.Driver->SubmitEmpowerHost(Caller, 0, ELDCombatEntry::E, Reason) && Record.EmpowerHost == ELDCombatEntry::W);
    TestFalse(TEXT("Only the basic, Q, W, E and D can host"), F.Driver->SubmitEmpowerHost(Caller, 2, ELDCombatEntry::None, Reason));
    TestTrue(TEXT("A newer request moves it"), F.Driver->SubmitEmpowerHost(Caller, 3, ELDCombatEntry::Dash, Reason) && Record.EmpowerHost == ELDCombatEntry::Dash);
    FLDCombatCaller Stale = Caller;
    Stale.Match.Generation = 9;
    TestFalse(TEXT("A stale match is refused"), F.Driver->SubmitEmpowerHost(Stale, 4, ELDCombatEntry::Q, Reason));
    FLDCombatOwnerView View;
    TestTrue(TEXT("The owner view names the host, its kind, its bar and price"), F.Driver->BuildOwnerView(Caller, View)
        && View.bEmpowerEnabled && View.EmpowerHost == ELDCombatEntry::Dash && View.bEmpowerHostChosen
        && View.EmpowerProcessor == uint8(ELDEmpowerProcessor::Move) && View.EmpowerHostSequence == 3
        && View.EmpowerThresholdP2 == F.Catalog->Get().Parameters.Empower.ThresholdP2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerChainNoMomentumTest, "Lockdown.Rules.Combat.Empower.ChainNoMomentum",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerChainNoMomentumTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDCombatBodyRef Caster = F.AddBody(), Victim = F.AddBody();
    FString Error;
    // E1: a primary basic of an empowered punch gains its caster nothing; an ordinary one gains its interval's share.
    FLDCombatHit Punch = FFixture::Hit(Caster, Victim, 100);
    Punch.HitClass = ELDCombatHitClass::BasicPrimary;
    Punch.BasicIntervalMs = 1334;
    Punch.EmpowerSerial = 1;
    F.Body(Caster).Resources.MomentumP2 = 1000;
    if (!F.Apply(Punch, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("An empowered hit gives its caster no momentum"), F.Body(Caster).Resources.MomentumP2 == 1000 && F.Body(Caster).EmpowerBlockedP2 > 0);
    Punch.EmpowerSerial = 0;
    if (!F.Apply(Punch, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("An ordinary hit still does"), F.Body(Caster).Resources.MomentumP2 > 1000);
    // Inside an empowered chain the caster gains nothing; another body's change is untouched; a spend still pays.
    FAccess::OpenEmpoweredChain(*F.Driver, F.Body(Caster), 1000);
    const int64 Before = F.Body(Caster).Resources.MomentumP2;
    TestEqual(TEXT("The chain's owner gains nothing"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 2000), int64(0));
    TestEqual(TEXT("Another body still gains"), FAccess::GrantMomentum(*F.Driver, F.Body(Victim), 2000), int64(2000));
    TestEqual(TEXT("A spend still applies"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), -500), int64(-500));
    TestEqual(TEXT("The bar only lost the spend"), F.Body(Caster).Resources.MomentumP2, Before - 500);
    FAccess::SetChain(*F.Driver, FGuid());
    TestEqual(TEXT("Outside the chain it gains again"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 100), int64(100));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerShapesTest, "Lockdown.Rules.Combat.Empower.Shapes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerShapesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const auto Grown = [&P](const FLDDemoRational& Plain, const FLDDemoRational& Empowered)
    { return FMath::IsNearlyEqual(CmOf(Empowered), CmOf(Plain) * double(P.ShapeScaleBp) / 10000., 0.01); };
    FLDCombatActiveTerms Plain, Empowered;
    const auto Strike = [](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T) { LDAutoEmpower::ApplyStrike(E, T.Target, T.Values); };
    if (!EmpoweredTerms(*this, F, TEXT("craft_q_self"), Plain, Empowered, Strike)) { return false; }
    TestTrue(TEXT("The self delivery's area reaches further; its damage is not multiplied"),
        Grown(FindEffect(Plain.Values, ELDDemoEffectOp::SelfArea)->RadiusCm, FindEffect(Empowered.Values, ELDDemoEffectOp::SelfArea)->RadiusCm)
        && FindEffect(Empowered.Values, ELDDemoEffectOp::Damage)->BaseP2 == FindEffect(Plain.Values, ELDDemoEffectOp::Damage)->BaseP2);
    if (!EmpoweredTerms(*this, F, TEXT("craft_q_ground"), Plain, Empowered, Strike)) { return false; }
    TestTrue(TEXT("The ground delivery's impact reaches further"), Grown(FindEffect(Plain.Values, ELDDemoEffectOp::GroundImpact)->RadiusCm,
        FindEffect(Empowered.Values, ELDDemoEffectOp::GroundImpact)->RadiusCm));
    // Ward on composed values: a zone lasts longer with more pulses and reaches further; a trap's fuse is short; a bag lives longer.
    FLDDemoAbilityValues Ward;
    FLDDemoEffectDefinition& Zone = Ward.Effects.AddDefaulted_GetRef();
    Zone.Opcode = uint16(ELDDemoEffectOp::Zone);
    Zone.DurationMs = 3000;
    Zone.Count = 3;
    Zone.RadiusCm.Numerator = 200;
    Zone.RadiusCm.Denominator = 1;
    FLDDemoEffectDefinition& Trap = Ward.Effects.AddDefaulted_GetRef();
    Trap.Opcode = uint16(ELDDemoEffectOp::ContactTrap);
    Trap.DelayMs = 2000;
    Trap.RadiusCm = Zone.RadiusCm;
    FLDDemoEffectDefinition& Bag = Ward.Effects.AddDefaulted_GetRef();
    Bag.Opcode = uint16(ELDDemoEffectOp::Bag);
    Bag.BaseP2 = 15000;
    Bag.RadiusCm = Zone.RadiusCm;
    const FLDDemoAbilityValues Before = Ward;
    LDAutoEmpower::ApplyWard(P, Ward);
    TestTrue(TEXT("A warded zone lasts longer with more pulses and a wider radius"),
        Ward.Effects[0].DurationMs == LDAutoEmpower::Share(Before.Effects[0].DurationMs, P.ShapeScaleBp)
        && Ward.Effects[0].Count > Before.Effects[0].Count && Grown(Before.Effects[0].RadiusCm, Ward.Effects[0].RadiusCm));
    TestEqual(TEXT("A warded trap's fuse is short"), Ward.Effects[1].DelayMs, FMath::Min(Before.Effects[1].DelayMs, P.WardFuseMs));
    TestTrue(TEXT("A warded bag lives longer and blows wider"), Ward.Effects[2].BaseP2 == LDAutoEmpower::Share(Before.Effects[2].BaseP2, P.ShapeScaleBp)
        && Grown(Before.Effects[2].RadiusCm, Ward.Effects[2].RadiusCm));
    // The element layer: water slows, chill roots through the shape, fire adds layers to a zone's pulses.
    FLDCombatActiveTerms Water;
    if (!ActiveTerms(*this, F, TEXT("craft_q_targeted"), Water)) { return false; }
    LDAutoEmpower::ApplyElement(P, ELDDemoSkillElement::Water, true, 0, F.Catalog->Get().Parameters.Elements.RotMs, Water.Values,
        Water.EmpowerShape);
    const FLDDemoEffectDefinition* Slow = FindEffect(Water.Values, ELDDemoEffectOp::Slow);
    TestTrue(TEXT("Water slows by EMPOWER.ElementWaterSlow"), Slow && Slow->RatioBp == P.WaterSlowBp && Slow->DurationMs == P.WaterSlowMs);
    FLDCombatActiveTerms Chill;
    if (!ActiveTerms(*this, F, TEXT("craft_q_targeted"), Chill)) { return false; }
    LDAutoEmpower::ApplyElement(P, ELDDemoSkillElement::Chill, true, 0, F.Catalog->Get().Parameters.Elements.RotMs, Chill.Values,
        Chill.EmpowerShape);
    TestEqual(TEXT("Chill roots every body the payload hits"), Chill.EmpowerShape.RootMs, P.ChillRootMs);
    FLDDemoAbilityValues Fire;
    FLDDemoEffectDefinition& FireZone = Fire.Effects.AddDefaulted_GetRef();
    FireZone.Opcode = uint16(ELDDemoEffectOp::Zone);
    FireZone.Count = 3;
    FireZone.IntervalMs = 1000;
    FLDDemoEffectDefinition& Burn = Fire.Effects.AddDefaulted_GetRef();
    Burn.Opcode = uint16(ELDDemoEffectOp::ZoneBurn);
    Burn.Count = 1;
    FLDEmpowerShape FireShape;
    LDAutoEmpower::ApplyElement(P, ELDDemoSkillElement::Fire, true, 0, F.Catalog->Get().Parameters.Elements.RotMs, Fire, FireShape);
    TestTrue(TEXT("Fire spreads more layers over the zone's pulses"), FindEffect(Fire, ELDDemoEffectOp::ZoneBurn)->Count > 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerPunchTest, "Lockdown.Rules.Combat.Empower.Punch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerPunchTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Puncher = F.AddBody(), Target = F.AddBody(), Beside = F.AddBody(), Behind = F.AddBody();
    F.Place(Puncher, 0, 0);
    F.Place(Target, 150, 0);
    F.Place(Beside, 220, 40);
    F.Place(Behind, -150, 0);
    FAccess::Records(*F.Driver).FindChecked(Puncher.Victim.EntityId).EmpowerHost = ELDCombatEntry::Basic;
    FLDBodyCombatState& Body = F.Body(Puncher);
    Body.Resources.MomentumP2 = P.ThresholdP2;
    Body.ComboStep = 1;
    Body.ComboStartMs = 900;
    TestEqual(TEXT("The basic host's punch at a contender is empowered"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Basic, &Target, 1000)), int32(ELDEmpowerProcessor::Fist));
    FLDCombatAction Action = BasicAt(Target, 1);
    Action.StartedAtMs = 1000;
    Action.ComboStep = 3;
    Action.bEmpowered = true;
    Action.EmpowerProcessor = ELDEmpowerProcessor::Fist;
    FString Error;
    if (!FAccess::LandBasic(*F.Driver, F.Actor(Puncher), Body, Action, Error)) { AddError(Error); return false; }
    const FLDCombatHit* Primary = PendingOn(F, Target);
    const FLDCombatHit* Wave = PendingOn(F, Beside);
    TestTrue(TEXT("The punch pays and lands as a third step that pushes"), Primary && Primary->ComboStep == 3 && Primary->EmpowerSerial == 1
        && Primary->KnockbackCm >= CmOf(P.FistPushCm) - 0.01 && Body.Resources.MomentumP2 == P.ThresholdP2 - P.CostP2);
    TestTrue(TEXT("The combo neither advances nor restarts"), Body.ComboStep == 1 && Body.ComboStartMs == 900);
    TestTrue(TEXT("The cone ahead takes its share; nothing behind does"), Wave && Wave->DeliveryScaleBp == P.FistConeRatioBp
        && Wave->bAddedDamage && !PendingOn(F, Behind));
    return true;
}

// ---- Form changes of an empowered release (AUTO_EMPOWER_SPEC §2.3): one rule per mechanism a skill row reuses ----

namespace LDBuildPrimitivesTests
{
// The level-1 terms of Active with its processor's shape and the form changes (Element: its native element).
bool FormTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, ELDEmpowerProcessor Processor, FLDCombatActiveTerms& Plain,
    FLDCombatActiveTerms& Empowered)
{
    const FLDDemoAbilityDefinition* Ability = nullptr;
    FString Error;
    if (!F.Catalog->FindAbility(Active, Ability, Error) || !Ability) { Test.AddError(FString(TEXT("Missing active ")) + Active); return false; }
    const ELDDemoSkillElement Element = Ability->Element;
    return EmpoweredTerms(Test, F, Active, Plain, Empowered, [Processor, Element](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T)
    {
        if (Processor == ELDEmpowerProcessor::Strike) { LDAutoEmpower::ApplyStrike(E, T.Target, T.Values); }
        if (Processor == ELDEmpowerProcessor::Ward) { LDAutoEmpower::ApplyWard(E, T.Values); }
        LDAutoEmpower::ApplyForms(E, Processor, Element, T.Target, T.Values, T.EmpowerShape);
    });
}

// A real empowered release of Active on Q by Caster (its host Q, the bar at the threshold).
bool ReleaseEmpoweredHost(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const TCHAR* Active,
    ELDEmpowerProcessor Processor)
{
    FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId).EmpowerHost = ELDCombatEntry::Q;
    return ReleaseEmpoweredOnQ(Test, F, Caster, Active, Processor, F.Catalog->Get().Parameters.Empower.ThresholdP2);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerFormsTest, "Lockdown.Rules.Combat.Empower.Forms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerFormsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    FLDCombatActiveTerms Plain, Empowered;
    // A directional flight goes through every body at its full package.
    if (!FormTerms(*this, F, TEXT("craft_q_directional"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    TestTrue(TEXT("The directional delivery pierces every body at its full package"),
        Empowered.EmpowerShape.PierceCount > 0 && Empowered.EmpowerShape.PierceScaleBp == 10000 && Plain.EmpowerShape.PierceCount == 0);
    // A unit push onto its one target stuns on a wall.
    FLDDemoTargetDefinition Unit;
    Unit.Mode = ELDDemoTargetMode::Unit;
    FLDDemoAbilityValues Push;
    Push.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Knockback);
    FLDEmpowerShape PushShape;
    LDAutoEmpower::ApplyForms(P, ELDEmpowerProcessor::Strike, ELDDemoSkillElement::None, Unit, Push, PushShape);
    TestTrue(TEXT("A unit push stuns on a wall"), FindEffect(Push, ELDDemoEffectOp::Knockback)->ExtraDurationMs >= P.WallStunMs);
    // The native element leaves its ground: fire under a self area as wide as the area; shock leaves nothing.
    FLDDemoTargetDefinition Self;
    Self.Mode = ELDDemoTargetMode::Self;
    FLDDemoAbilityValues Area;
    FLDDemoEffectDefinition& Around = Area.Effects.AddDefaulted_GetRef();
    Around.Opcode = uint16(ELDDemoEffectOp::SelfArea);
    Around.RadiusCm.Numerator = 300;
    Around.RadiusCm.Denominator = 1;
    FLDEmpowerShape FireShape, ShockShape;
    FLDDemoAbilityValues ShockArea = Area;
    LDAutoEmpower::ApplyForms(P, ELDEmpowerProcessor::Strike, ELDDemoSkillElement::Fire, Self, Area, FireShape);
    TestTrue(TEXT("A fire self area leaves a fire field as wide as its area"), FireShape.GroundKind == uint8(ELDGroundStateKind::Fire)
        && FireShape.GroundLifeMs == P.GroundLifeMs && FMath::IsNearlyEqual(CmOf(FireShape.GroundRadiusCm), 300., 0.01));
    LDAutoEmpower::ApplyForms(P, ELDEmpowerProcessor::Strike, ELDDemoSkillElement::Shock, Self, ShockArea, ShockShape);
    TestTrue(TEXT("Shock leaves no ground and pierces nothing"), ShockShape.GroundKind == 0 && ShockShape.PierceCount == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDirectionalSkillReachTest, "Lockdown.Rules.Combat.DirectionalSkillReach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDirectionalSkillReachTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    const TCHAR* Active = TEXT("craft_q_directional");
    // 势大力沉 and the speed look ride on the launched flight: ExpectedTier (LDSkillCraft::EFlightTier) and the kinetic damage
    // and first-contact push (bp) of its speed over the 4,000 cm/s blank.
    const auto CheckRelease = [&](const TCHAR* SkillCard, int32 BasicCm, int32 ExpectedFlightCm, double ExpectedSpeed, bool bFan=false,
        uint8 ExpectedTier=0, int64 ExpectedKineticBp=0, int64 ExpectedPushBp=0)
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Caster = F.AddBody();
        FAccess::SetMatch(*F.Mode);
        TArray<FCard> Cards;
        if (SkillCard) { Cards.Add({SkillCard, ELDCardTargetKind::Skill, FName(Active)}); }
        if (bFan) { Cards.Add({TEXT("build_fan_shot"), ELDCardTargetKind::Skill, FName(Active)}); }
        if (!InstallCards(*this, F, Caster, 6, Cards)) { return false; }
        FLDBodyCombatState& Body = F.Body(Caster);
        Body.BuildProjection.Final.AttackRangeCm = Body.AttributeProjection.Final.AttackRangeCm = {BasicCm, 1};
        F.Now(1000);
        if (!ReleaseOnQ(*this, F, Caster, Active)) { return false; }
        FLDCombatCaller Caller;
        Caller.Match = F.Mode->GetMatchContext();
        Caller.EntityId = Caster.Victim.EntityId;
        FLDCombatOwnerView View;
        if (!TestTrue(TEXT("The caster receives its HUD data"), F.Driver->BuildOwnerView(Caller, View))) { return false; }
        const FLDCombatEntryView* Q = View.Entries.FindByPredicate([](const FLDCombatEntryView& Row)
            { return Row.Entry == ELDCombatEntry::Q; });
        const TArray<FLDCombatProjectile>& Flights = FAccess::Projectiles(*F.Driver);
        const FString Case = FString::Printf(TEXT("%s, basic %d cm"), SkillCard ? SkillCard : TEXT("bare"), BasicCm);
        if (!TestTrue(Case + TEXT(" equips the directional on Q"), Q && Q->DefinitionId == FName(Active))
            || !TestEqual(Case + TEXT(" emits the expected volley"), Flights.Num(), bFan ? 3 : 1))
        {
            return false;
        }
        TestEqual(Case + TEXT(" reports the basic attack reach"), View.AttackRangeCm, float(BasicCm));
        TestEqual(Case + TEXT(" previews the modified skill reach"), Q->RangeCm, ExpectedFlightCm);
        for (const FLDCombatProjectile& Shot : Flights)
        {
            TestTrue(Case + TEXT(" emits a skill projectile"), Shot.bSkillProjectile);
            TestEqual(Case + TEXT(" flies the distance shown by the HUD"), Shot.RangeCm, double(Q->RangeCm));
            TestEqual(Case + TEXT(" applies the flight speed factor once"), Shot.SpeedCmPerSec, ExpectedSpeed, .01);
            TestEqual(Case + TEXT(" shows its speed look"), Shot.Payload.FlightTier, ExpectedTier);
            TestEqual(Case + TEXT(" adds the kinetic flight damage"), Shot.Payload.KineticDamageBp, ExpectedKineticBp);
            TestEqual(Case + TEXT(" pushes its first contact farther"), Shot.KineticPushBp, ExpectedPushBp);
        }
        return true;
    };
    // The 4,000 cm/s blank; 站远点 +60% is 1.6x (six 10% steps: +30% damage, +18% push, supersonic); 推土机 x0.35 is heavy.
    bool bOk = CheckRelease(nullptr, 250, 800, 4000.);
    bOk &= CheckRelease(nullptr, 500, 800, 4000.);
    bOk &= CheckRelease(TEXT("card_long_reach"), 250, 1040, 6400., false, 3, 3000, 1800);
    bOk &= CheckRelease(TEXT("card_long_reach"), 250, 1040, 6400., true, 3, 3000, 1800);
    bOk &= CheckRelease(TEXT("build_bulldozer"), 250, 700, 1400., false, 1, 0, 0);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerPierceTest, "Lockdown.Rules.Combat.Empower.Pierce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerPierceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Thrower = F.AddBody(), First = F.AddBody(), Second = F.AddBody();
    F.Place(Thrower, 0, 0);
    F.Place(First, 200, 0);
    F.Place(Second, 400, 0);
    FString Error;
    const auto Fly = [&](int64 From)
    {
        for (int64 At = From; At <= From + 800; At += 50)
        {
            F.Now(At);
            if (!FAccess::AdvanceProjectiles(*F.Driver, Error)) { return false; }
        }
        return true;
    };
    // S06: an empowered shoe flies through both bodies at its full package.
    FLDCombatActiveTerms Terms;
    FLDCombatHit Payload;
    if (!Released(*this, F, Thrower, TEXT("craft_q_directional"), Terms, Payload)) { return false; }
    LDAutoEmpower::ApplyForms(P, ELDEmpowerProcessor::Strike, ELDDemoSkillElement::None, Terms.Target, Terms.Values, Terms.EmpowerShape);
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Direction = FVector(1, 0, 0);
    F.Now(1000);
    if (!TestTrue(TEXT("The shoe flies: ") + Error, FAccess::DeliverPayload(*F.Driver, F.Actor(Thrower), F.Body(Thrower), Terms, Action,
        Payload, FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Thrower), 1000, Error) && Fly(1050))) { return false; }
    const FLDCombatHit* OnFirst = PendingOn(F, First);
    const FLDCombatHit* OnSecond = PendingOn(F, Second);
    TestTrue(TEXT("S06 strikes both bodies on its way, the second at its full package"), OnFirst && OnSecond
        && OnSecond->DeliveryScaleBp == OnFirst->DeliveryScaleBp);
    // A05: an empowered flying punch strikes no cone; its flight pierces, the bodies past the first taking the cone share as
    // added damage.
    FAccess::PendingHits(*F.Driver).Reset();
    FAccess::Projectiles(*F.Driver).Reset();
    if (!InstallCards(*this, F, Thrower, 6, {{TEXT("card_long_arm")}})) { return false; }
    FAccess::Records(*F.Driver).FindChecked(Thrower.Victim.EntityId).EmpowerHost = ELDCombatEntry::Basic;
    FLDBodyCombatState& Body = F.Body(Thrower);
    Body.Resources.MomentumP2 = P.ThresholdP2;
    FLDCombatAction Punch = BasicAt(First, 2);
    Punch.StartedAtMs = 2000;
    Punch.ComboStep = 3;
    Punch.bEmpowered = true;
    Punch.EmpowerProcessor = ELDEmpowerProcessor::Fist;
    F.Now(2000);
    if (!FAccess::LandBasic(*F.Driver, F.Actor(Thrower), Body, Punch, Error)) { AddError(Error); return false; }
    const TArray<FLDCombatProjectile>& Flights = FAccess::Projectiles(*F.Driver);
    TestTrue(TEXT("The empowered punch flies as a piercing flight and strikes no cone"), Flights.Num() == 1 && Flights[0].bEmpowerPunch
        && Flights[0].PierceRemaining > 0 && Flights[0].PierceScaleBp == P.FistConeRatioBp && FAccess::PendingHits(*F.Driver).IsEmpty());
    if (!TestTrue(TEXT("The punch flies: ") + Error, Fly(2050))) { return false; }
    const FLDCombatHit* Struck = PendingOn(F, First);
    const FLDCombatHit* Pierced = PendingOn(F, Second);
    TestTrue(TEXT("The first body takes the punch; the one behind takes the cone share as added damage"), Struck && Pierced
        && Struck->EmpowerSerial > 0 && Pierced->bAddedDamage && Pierced->OnHitScaleBp == 0 && Pierced->ComboStep == 0
        && Pierced->DeliveryScaleBp == LDAutoEmpower::Share(Struck->DeliveryScaleBp, P.FistConeRatioBp));
    return true;
}

// Modular skill crafting: a crafted hit's damage is one package against the target's one resistance, a critical hit doubles
// the whole package, and one release stuns each body once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCraftDamagePackageTest, "Lockdown.Rules.Combat.CraftDamagePackage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCraftDamagePackageTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    FString Error;
    const FLDCombatBodyRef Source = F.AddBody();
    const auto Target = [&F](int64 ResistP2)
    {
        const FLDCombatBodyRef Ref = F.AddBody();
        F.Body(Ref).AttributeProjection.Final.ResistP2 = ResistP2;
        return Ref;
    };
    const auto Lost = [&F](const FLDCombatBodyRef& Ref) { return F.Body(Ref).Resources.MaxHpP2 - F.Body(Ref).Resources.HpP2; };
    // 100 resistance halves the package: 20 -> 10.
    const FLDCombatBodyRef Plain = Target(10000), Struck = Target(10000);
    if (!F.Apply(FFixture::Hit(Source, Plain, 2000), Error)) { AddError(Error); return false; }
    TestEqual(TEXT("The one package meets the one resistance"), Lost(Plain), int64(1000));
    FLDCombatHit Critical = FFixture::Hit(Source, Struck, 2000);
    Critical.bCritical = true;
    if (!F.Apply(Critical, Error)) { AddError(Error); return false; }
    TestEqual(TEXT("A critical hit doubles the whole package before resistance"), Lost(Struck),
        2000 * F.Catalog->Get().Parameters.CritMultiplierBp / 10000 / 2);

    // One release stuns a body once; another release stuns it again.
    const FLDCombatBodyRef Victim = Target(0);
    const TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
    FLDCombatHit Stun = FFixture::Hit(Source, Victim, 100);
    Stun.StunDurationMs = 500;
    Stun.CastLedger = Ledger;
    // Each hit of a release is its own effect (a chain, a pierce, a second contact); only the ledger joins them.
    const auto Fresh = [&Stun]() -> const FLDCombatHit& { Stun.HitId = Stun.EffectId = FGuid::NewGuid(); return Stun; };
    if (!F.Apply(Fresh(), Error) || !F.Apply(Fresh(), Error)) { AddError(Error); return false; }
    TestEqual(TEXT("A second hit of the same release deals damage but stuns no more"), F.Body(Victim).Stuns.Num(), 1);
    TestEqual(TEXT("Both hits dealt damage"), Lost(Victim), int64(200));
    Stun.CastLedger = MakeShared<FLDCombatCastLedger>();
    if (!F.Apply(Fresh(), Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Another release stuns again"), F.Body(Victim).Stuns.Num(), 2);
    return true;
}

// One reflection mechanism (reflect_stance, a board): the flight becomes the reflector's (kills, assists, recap), keeps
// 70% of its payload per reflection, may strike its first caster, takes no refund ledger, and turns at most twice.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatReflectFlightTest, "Lockdown.Rules.Combat.Flight.Reflect",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatReflectFlightTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Reflector = F.AddBody();
    FLDCombatProjectile Flight;
    Flight.SourceBody = Caster;
    Flight.SourceEntity = Caster.Victim.EntityId;
    Flight.CreditOwner = Caster.Victim.EntityId;
    Flight.OriginCm = FVector::ZeroVector;
    Flight.Direction = FVector(1, 0, 0);
    Flight.TravelledCm = 300;
    Flight.RangeCm = 800;
    Flight.Struck.Add(FGuid::NewGuid());
    Flight.Payload = FFixture::Hit(Caster, Reflector, 1000);
    Flight.Payload.CastLedger = MakeShared<FLDCombatCastLedger>();
    bool bGood = TestTrue(TEXT("A reflector turns the flight"),
        FAccess::Reflect(*F.Driver, Flight, F.Body(Reflector), FVector(300, 0, 0), 1000));
    bGood &= TestTrue(TEXT("It becomes the reflector's, kills and assists included"), Flight.SourceEntity == Reflector.Victim.EntityId
        && Flight.Payload.SourceEntity == Reflector.Victim.EntityId && Flight.Payload.CreditOwner == Reflector.Victim.EntityId
        && Flight.Payload.SourceBody == Reflector);
    bGood &= TestTrue(TEXT("It keeps 70% of the payload, no ledger, may strike anyone again, and flies back"),
        Flight.Payload.DeliveryScaleBp == 7000 && !Flight.Payload.CastLedger.IsValid() && Flight.Struck.IsEmpty()
        && Flight.Direction.Equals(FVector(-1, 0, 0)) && Flight.TravelledCm == 0 && FMath::IsNearlyEqual(Flight.PriorTravelCm, 300.));
    bGood &= TestFalse(TEXT("Its own reflector cannot turn it again"), FAccess::Reflect(*F.Driver, Flight, F.Body(Reflector), FVector::ZeroVector, 1000));
    bGood &= TestTrue(TEXT("The first caster can reflect it back (70% again)"),
        FAccess::Reflect(*F.Driver, Flight, F.Body(Caster), FVector::ZeroVector, 1000) && Flight.Payload.DeliveryScaleBp == 4900);
    bGood &= TestFalse(TEXT("A flight turns at most twice"), FAccess::Reflect(*F.Driver, Flight, F.Body(Reflector), FVector::ZeroVector, 1000));
    return bGood;
}

// Displacement resistance: size keeps a share of another body's push or pull, never below a quarter; 扎马步's window keeps
// none of it (the body cannot be moved).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatDisplacementResistTest, "Lockdown.Rules.Combat.Control.DisplacementResist",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatDisplacementResistTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Pusher = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Holder);
    bool bGood = TestEqual(TEXT("No resistance keeps the whole push"), FAccess::DisplacementKeep(*F.Driver, Body, 1000), int64(10000));
    // Phase 2C: passive resistance keeps 1 / (1 + sum), never below COMBAT.PassivePushKeepFloor (58%); 大块头有威慑 at any size
    // stops there (it used to reach 20%).
    const int64 FloorBp = F.Catalog->Get().Parameters.Grammar.PushKeepFloorBp;
    bGood &= TestTrue(TEXT("1 / (1 + sum) down to the 58% floor"), FloorBp == 5800
        && LDCombatSourceRules::PassivePushKeepBp(0, FloorBp) == 10000 && LDCombatSourceRules::PassivePushKeepBp(4000, FloorBp) == 7142
        && LDCombatSourceRules::PassivePushKeepBp(8000, FloorBp) == FloorBp);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_hulking_presence"), ELDCardTargetKind::Body}})) { return false; }
    const int64 MaxHpBefore = Body.Resources.MaxHpP2;
    Body.Resources.MaxHpP2 = MaxHpBefore * 100;
    bGood &= TestEqual(TEXT("A huge 大块头 keeps 58% of a push, not 20%"), FAccess::DisplacementKeep(*F.Driver, Body, 1000), FloorBp);
    Body.ResistUntilMs = 4000;
    bGood &= TestEqual(TEXT("扎马步 keeps none of it"), FAccess::DisplacementKeep(*F.Driver, Body, 1000), int64(0));
    bGood &= TestEqual(TEXT("until it ends"), FAccess::DisplacementKeep(*F.Driver, Body, 4000), FloorBp);
    Body.Resources.MaxHpP2 = MaxHpBefore;
    // A push and a forced push in the window leave the body where it stands, uninterrupted.
    F.Place(Holder, 0, 0);
    F.Place(Pusher, -200, 0);
    F.Now(1000);
    const FVector Before = F.Foot(Holder);
    FLDCombatHit Push = FFixture::Hit(Pusher, Holder, 0);
    Push.KnockbackCm = 300;
    Push.KnockbackMs = 300;
    FString Error;
    FVector Velocity;
    double Seconds = 0;
    auto* Move = Cast<ULDCharacterMovementComponent>(F.Actor(Holder).GetCharacterMovement());
    bGood &= TestTrue(TEXT("A knockback lands: ") + Error, FAccess::Knockback(*F.Driver, F.Actor(Holder), Body, Push, 1000, Error));
    bGood &= TestTrue(TEXT("and 扎马步 does not move"), Move && !Move->KnockbackLeft(Velocity, Seconds) && Body.Knockbacks.IsEmpty()
        && FVector::Dist2D(F.Foot(Holder), Before) < 1.);
    bGood &= TestTrue(TEXT("and floats 抵抗"), Body.Cues.LastEventCue == LDObservation::EventResisted);
    Body.Cues.LastEventCue = 0;
    bGood &= TestTrue(TEXT("A forced push lands: ") + Error, FAccess::ForcedPush(*F.Driver, F.Actor(Holder), Body, Push, FVector(1, 0, 0), 1001, Error));
    bGood &= TestTrue(TEXT("and does not move it either"), Move && !Move->KnockbackLeft(Velocity, Seconds));
    bGood &= TestTrue(TEXT("and floats 抵抗 as well"), Body.Cues.LastEventCue == LDObservation::EventResisted);
    return bGood;
}

// control_guard: inside its window a guarded body keeps its share of another body's hard control, and a counted guard ends
// with its last control.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatControlGuardTest, "Lockdown.Rules.Combat.Control.Guard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatControlGuardTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Victim = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Victim);
    Body.GuardKeepBp = 5000;
    Body.GuardFromMs = 0;
    Body.GuardUntilMs = 5000;
    Body.GuardLeft = 1;
    F.Now(1000);
    FLDControlApplication App;
    App.Kind = ELDControlKind::Stun;
    App.EffectId = FGuid::NewGuid();
    App.SourceEntity = App.CreditOwner = Caster.Victim.EntityId;
    App.SourceBody = Caster;
    App.DurationMs = 2000;
    FString Error;
    bool bApplied = false;
    if (!TestTrue(TEXT("The stun commits: ") + Error, F.Driver->CommitControl(Body, App, 1000, bApplied, Error) && bApplied)) { return false; }
    bool bGood = TestEqual(TEXT("The guard keeps half of it"), Body.Stuns.Last().ExpiresAtMs, int64(2000));
    bGood &= TestTrue(TEXT("and its only count is spent"), Body.GuardLeft == 0 && Body.GuardUntilMs == 1000);
    return bGood;
}

// takedown_reset: a kill refreshes every skill and fills the bar; an assist refreshes only the skills that took part (each at
// most once per AssistRefreshMs) and returns AssistMomentumP2.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatAssistRefreshTest, "Lockdown.Rules.Combat.Cards.AssistRefresh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatAssistRefreshTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Fallen = F.AddBody();
    if (!InstallCards(*this, F, Holder, 9, {{TEXT("card_takedown"), ELDCardTargetKind::Body}})) { return false; }
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    FLDBodyCombatState& Body = F.Body(Holder);
    Record.Projection = Body.AttributeProjection;
    const FName Took(TEXT("craft_q_targeted")), Idle(TEXT("craft_w_self"));
    for (const FName Skill : {Took, Idle})
    {
        FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
        Track.Kind = ELDCombatSourceKind::Learned;
        Track.DefinitionId = Skill;
        Track.ReadyAtMs = 20000;
    }
    const auto Ready = [&Record](FName Skill)
    { return Record.Tracks.FindByPredicate([Skill](const FLDCombatTrack& Row) { return Row.DefinitionId == Skill; })->ReadyAtMs; };
    Body.Resources.MomentumP2 = 0;
    FLDBodyCombatState& Victim = F.Body(Fallen);
    Victim.SkillContributions.Add({Holder.Victim.EntityId, Took, 9000});
    FString Error;
    if (!TestTrue(TEXT("An assist settles: ") + Error, FAccess::Takedown(*F.Driver, Holder.Victim.EntityId, false, Victim, 10000, 10000, Error)))
    { return false; }
    bool bGood = TestTrue(TEXT("An assist refreshes the skill that took part, not the others"), Ready(Took) == 10000 && Ready(Idle) == 20000);
    bGood &= TestEqual(TEXT("and returns its momentum"), Body.Resources.MomentumP2, ALDCombatDirector::AssistMomentumP2);
    Record.Tracks[0].ReadyAtMs = 20000;
    FAccess::Takedown(*F.Driver, Holder.Victim.EntityId, false, Victim, 10000, 12000, Error);
    bGood &= TestEqual(TEXT("The same skill waits AssistRefreshMs for the next assist"), Ready(Took), int64(20000));
    FAccess::Takedown(*F.Driver, Holder.Victim.EntityId, true, Victim, 10000, 13000, Error);
    bGood &= TestTrue(TEXT("A kill refreshes every skill"), Ready(Took) == 13000 && Ready(Idle) == 13000);
    bGood &= TestTrue(TEXT("and fills the bar"), Body.Resources.MomentumP2 > 2 * ALDCombatDirector::AssistMomentumP2);
    return bGood;
}

// A dash refreshed by a body's contact is not refreshed by the same body again within DashTargetRefreshMs; another body can.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatDashTargetRefreshTest, "Lockdown.Rules.Combat.Dash.TargetRefresh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatDashTargetRefreshTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Dasher = F.AddBody();
    const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Dasher.Victim.EntityId);
    FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
    Track.Kind = ELDCombatSourceKind::Innate;
    Track.DefinitionId = FName(TEXT("test_dash"));
    Track.LastEffectId = FGuid::NewGuid();
    const auto Contact = [&](const FGuid& Target, int64 AtMs)
    {
        Record.Tracks[0].ReadyAtMs = 20000;
        FLDCombatDashContact Dash;
        Dash.EffectId = Record.Tracks[0].LastEffectId;
        Dash.Body = Dasher;
        Dash.Source.Kind = ELDCombatSourceKind::Innate;
        Dash.Source.DefinitionId = Record.Tracks[0].DefinitionId;
        Dash.bReset = true;
        FString Error;
        if (!FAccess::DashContact(*F.Driver, F.Body(Dasher), Dash, Target, AtMs, Error)) { AddError(Error); }
        return Record.Tracks[0].ReadyAtMs == AtMs;
    };
    bool bGood = TestTrue(TEXT("A body's contact refreshes the dash"), Contact(First, 1000));
    bGood &= TestFalse(TEXT("not again inside the window"), Contact(First, 4999));
    bGood &= TestTrue(TEXT("another body's can"), Contact(Second, 4999));
    bGood &= TestTrue(TEXT("and the first again after it"), Contact(First, 5000));
    return bGood;
}

// flop: a flopping body voids the next direct hit of another body, regains its momentum and stuns the attacker when near;
// the window then closes and the next hit lands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryFlopTest, "Lockdown.Rules.Combat.Library.Flop",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryFlopTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Attacker = F.AddBody(), Flopper = F.AddBody();
    F.Place(Attacker, 0, 0);
    F.Place(Flopper, 200, 0);
    FLDBodyCombatState& Body = F.Body(Flopper);
    Body.FlopUntilMs = 5000;
    Body.FlopMomentumP2 = 1500;
    Body.FlopStunMs = 600;
    Body.FlopReachCm = 600;
    Body.Resources.MomentumP2 = 0;
    FLDCombatHit Strike = FFixture::Hit(Attacker, Flopper, 5000);
    Strike.bDirectAbilityDamage = true;
    Strike.Source.Kind = ELDCombatSourceKind::Learned;
    Strike.Source.DefinitionId = FName(TEXT("craft_q_targeted"));
    const int64 HpBefore = Body.Resources.HpP2;
    FString Error;
    if (!TestTrue(TEXT("The hit settles: ") + Error, F.Apply(Strike, Error))) { return false; }
    bool bGood = TestEqual(TEXT("The flop voids the hit"), Body.Resources.HpP2, HpBefore);
    bGood &= TestTrue(TEXT("regains its momentum and closes its window"), Body.Resources.MomentumP2 > 0 && Body.FlopUntilMs == 0);
    if (!TestTrue(TEXT("The penalty settles: ") + Error, F.Flush(Error))) { return false; }
    bGood &= TestFalse(TEXT("A near attacker stands stunned"), F.Body(Attacker).Stuns.IsEmpty());
    if (!TestTrue(TEXT("The next hit settles: ") + Error, F.Apply(Strike, Error))) { return false; }
    bGood &= TestTrue(TEXT("and the next hit lands"), Body.Resources.HpP2 < HpBefore);
    return bGood;
}

// tape: an enemy whose foot crosses the line is stunned and slowed once; crossing back does not trip it again.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryTapeTest, "Lockdown.Rules.Combat.Library.Tape",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryTapeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody(), Walker = F.AddBody();
    F.Place(Owner, -900, 0);
    F.Place(Walker, 0, 0);
    FLDCombatTape& Line = FAccess::Tapes(*F.Driver).AddDefaulted_GetRef();
    Line.EffectId = FGuid::NewGuid();
    Line.SourceBody = Owner;
    Line.SourceEntity = Line.CreditOwner = Owner.Victim.EntityId;
    Line.Source.Kind = ELDCombatSourceKind::Learned;
    Line.Source.DefinitionId = FName(TEXT("craft_q_ground"));
    Line.A = F.Foot(Walker) + FVector(-250, 300, 0);
    Line.B = F.Foot(Walker) + FVector(250, 300, 0);
    Line.EndMs = 10000;
    Line.StunMs = 400;
    Line.SlowBp = 3000;
    Line.SlowMs = 1500;
    FString Error;
    const auto Step = [&F, &Error](int64 NowMs) { F.Now(NowMs); return FAccess::AdvanceLibrary(*F.Driver, NowMs, Error) && F.Flush(Error); };
    if (!TestTrue(TEXT("The tape watches: ") + Error, Step(1000))) { return false; }
    bool bGood = TestTrue(TEXT("Standing short of the tape trips nothing"), F.Body(Walker).Stuns.IsEmpty());
    F.Place(Walker, 0, 600);
    if (!TestTrue(TEXT("The crossing settles: ") + Error, Step(1100))) { return false; }
    bGood &= TestFalse(TEXT("Crossing the tape stuns"), F.Body(Walker).Stuns.IsEmpty());
    bGood &= TestFalse(TEXT("and slows"), F.Body(Walker).Slows.IsEmpty());
    bGood &= TestTrue(TEXT("The trip shows as a threaded hit"), (F.Body(Walker).Cues.LastHitFlags & LDObservation::Threaded) != 0);
    F.Body(Walker).Stuns.Reset();
    F.Place(Walker, 0, 0);
    if (!TestTrue(TEXT("The return settles: ") + Error, Step(1200))) { return false; }
    bGood &= TestTrue(TEXT("Each body trips a tape once"), F.Body(Walker).Stuns.IsEmpty());
    // Mechanics phase 0 (bug 5): a body that leaves the tape's check area forgets its last foot, so walking round an end and
    // coming in from the other side is no crossing; neither is a teleport across.
    {
        const FLDCombatBodyRef Rounder = F.AddBody();
        F.Place(Rounder, -120, 0);
        if (!TestTrue(TEXT("The rounder is watched: ") + Error, Step(1300))) { return false; }
        F.Place(Rounder, 1000, 0);
        if (!TestTrue(TEXT("The rounder leaves the area: ") + Error, Step(1400))) { return false; }
        F.Place(Rounder, -120, 600);
        if (!TestTrue(TEXT("The rounder comes back the far side: ") + Error, Step(1500))) { return false; }
        bGood &= TestTrue(TEXT("Coming back from outside the check area is no crossing"), F.Body(Rounder).Stuns.IsEmpty());
        const FLDCombatBodyRef Jumper = F.AddBody();
        F.Place(Jumper, 150, 0);
        if (!TestTrue(TEXT("The jumper is watched: ") + Error, Step(1600))) { return false; }
        FAccess::ForgetCrossingFoot(*F.Driver, F.Body(Jumper).Victim.EntityId);
        F.Place(Jumper, 150, 600);
        if (!TestTrue(TEXT("The jumper lands across: ") + Error, Step(1700))) { return false; }
        bGood &= TestTrue(TEXT("A teleport across the tape is no crossing"), F.Body(Jumper).Stuns.IsEmpty());
        // The owner leaving takes its tapes with it.
        FAccess::CancelEntityEffects(*F.Driver, Owner.Victim.EntityId);
        bGood &= TestTrue(TEXT("The owner leaving clears its tapes"), FAccess::Tapes(*F.Driver).IsEmpty());
    }
    // A released tape lies square to the throw from the caster's foot to the ground point, whichever way that is.
    FAccess::Tapes(*F.Driver).Reset();
    const TCHAR* Host = TEXT("craft_q_ground");
    FLDCombatActiveTerms Terms;
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_tape"), ELDCardTargetKind::Skill, FName(Host)}}) || !ActiveTerms(*this, F, Host, Terms)
        || !TestTrue(TEXT("The host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
    { return false; }
    for (const FVector& Throw : {FVector(0, 1, 0), FVector(1, 0, 0), FVector(1, 1, 0).GetSafeNormal2D()})
    {
        FAccess::Tapes(*F.Driver).Reset();
        const FVector Point = F.Foot(Owner) + Throw * 400;
        if (!TestTrue(TEXT("The release lays its tape: ") + Error, FAccess::ReleaseLibrary(*F.Driver, F.Body(Owner), Source, Terms,
            F.Foot(Owner), Point, Error)) || !TestEqual(TEXT("One tape"), FAccess::Tapes(*F.Driver).Num(), 1)) { return false; }
        const FLDCombatTape& Laid = FAccess::Tapes(*F.Driver)[0];
        const FVector Along = (Laid.B - Laid.A).GetSafeNormal2D();
        bGood &= TestTrue(FString::Printf(TEXT("The tape lies across a throw along %s"), *Throw.ToCompactString()),
            FMath::Abs(FVector::DotProduct(Along, Throw)) < 1e-3 && FVector::Dist2D((Laid.A + Laid.B) * .5, Point) < 1.);
    }
    // A dragged release lays it along its drag instead, whichever way it was thrown.
    FAccess::Tapes(*F.Driver).Reset();
    const FVector Drag = FVector(1, 1, 0).GetSafeNormal2D();
    if (!TestTrue(TEXT("The dragged release lays its tape: ") + Error, FAccess::ReleaseLibrary(*F.Driver, F.Body(Owner), Source, Terms,
        F.Foot(Owner), F.Foot(Owner) + FVector(0, 400, 0), Error, Drag)) || !TestEqual(TEXT("One dragged tape"), FAccess::Tapes(*F.Driver).Num(), 1))
    { return false; }
    {
        const FLDCombatTape& Laid = FAccess::Tapes(*F.Driver)[0];
        bGood &= TestTrue(TEXT("A dragged tape lies along its drag"),
            FMath::Abs(FVector::DotProduct((Laid.B - Laid.A).GetSafeNormal2D(), Drag)) > 1. - 1e-3);
    }
    // A flight lays its tape along its aim, from the caster's foot out to the tape's length.
    FAccess::Tapes(*F.Driver).Reset();
    const TCHAR* Flight = TEXT("craft_q_directional");
    const FLDCombatBodyRef Thrower = F.AddBody();
    F.Place(Thrower, -900, 600);
    FLDCombatActiveTerms Aimed;
    const FLDCombatSourceRef FlightSource = SourceOf(ELDCombatSourceKind::Learned, Flight);
    if (!InstallCards(*this, F, Thrower, 6, {{TEXT("build_tape"), ELDCardTargetKind::Skill, FName(Flight)}}) || !ActiveTerms(*this, F, Flight, Aimed)
        || !TestTrue(TEXT("The flight compiles with its tape: ") + Error,
            FAccess::Compile(*F.Driver, F.Body(Thrower).AttributeProjection, FlightSource, Aimed, Error)))
    { return false; }
    const FLDDemoEffectDefinition* TapeRow = FindEffect(Aimed.Values, ELDDemoEffectOp::Tape);
    if (!TestNotNull(TEXT("A flight takes the tape"), TapeRow)) { return false; }
    const FVector Aim = FVector(1, 1, 0).GetSafeNormal2D();
    if (!TestTrue(TEXT("The flight lays its tape: ") + Error, FAccess::ReleaseLibrary(*F.Driver, F.Body(Thrower), FlightSource, Aimed,
        F.Foot(Thrower), F.Foot(Thrower) + Aim * 900, Error)) || !TestEqual(TEXT("One flight tape"), FAccess::Tapes(*F.Driver).Num(), 1))
    { return false; }
    {
        const FLDCombatTape& Laid = FAccess::Tapes(*F.Driver)[0];
        const double Length = double(TapeRow->DistanceCm.Numerator) / double(TapeRow->DistanceCm.Denominator);
        bGood &= TestTrue(TEXT("A flight's tape runs from the caster's foot along its aim, as long as the tape"),
            FVector::Dist2D(Laid.A, F.Foot(Thrower)) < 1. && FVector::Dist2D(Laid.B, F.Foot(Thrower) + Aim * Length) < 1.);
    }
    // 再给我来一下: a body tripping the skill's tape is the skill hitting someone, so its hit_refund pays (once per release).
    {
        FAccess::Tapes(*F.Driver).Reset();
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Owner.Victim.EntityId);
        FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
        Track.Kind = ELDCombatSourceKind::Learned;
        Track.DefinitionId = FName(TEXT("craft_q_ground"));
        Track.ReadyAtMs = 12000;
        TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
        FLDCombatHit Payload = FFixture::Hit(Owner, Walker, 500);
        Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Payload.bDirectAbilityDamage = true;
        Ledger->SourcePayload = MakeShared<const FLDCombatHit>(Payload);
        Ledger->HitRefundBp = 5000;
        FLDCombatTape& Refunding = FAccess::Tapes(*F.Driver).AddDefaulted_GetRef();
        Refunding.EffectId = FGuid::NewGuid();
        Refunding.SourceBody = Owner;
        Refunding.SourceEntity = Refunding.CreditOwner = Owner.Victim.EntityId;
        Refunding.Source = Payload.Source;
        Refunding.CastLedger = Ledger;
        F.Place(Walker, 0, 0);
        Refunding.A = F.Foot(Walker) + FVector(-250, 300, 0);
        Refunding.B = F.Foot(Walker) + FVector(250, 300, 0);
        Refunding.EndMs = 20000;
        if (!TestTrue(TEXT("The refunding tape watches: ") + Error, Step(2000))) { return false; }
        F.Place(Walker, 0, 600);
        if (!TestTrue(TEXT("The refunding crossing settles: ") + Error, Step(2100))) { return false; }
        bGood &= TestTrue(FString::Printf(TEXT("A tape trip refunds half the cooldown left (ready at %lld)"), Track.ReadyAtMs),
            Ledger->bHitRefunded && Track.ReadyAtMs == 2100 + (12000 - 2100) / 2);
    }
    return bGood;
}

// tether: a direct hit carrying it ties its target to the caster; pulling apart past the break length cuts it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryTetherTest, "Lockdown.Rules.Combat.Library.Tether",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryTetherTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Target, 300, 0);
    FLDCombatHit Strike = FFixture::Hit(Caster, Target, 1000);
    Strike.bDirectAbilityDamage = true;
    Strike.Source.Kind = ELDCombatSourceKind::Learned;
    Strike.Source.DefinitionId = FName(TEXT("craft_q_targeted"));
    Strike.TetherMs = 2500;
    Strike.TetherLengthCm = 450;
    Strike.TetherBreakCm = 900;
    FString Error;
    if (!TestTrue(TEXT("The hit settles: ") + Error, F.Apply(Strike, Error))) { return false; }
    TArray<FLDCombatTether>& Ties = FAccess::Tethers(*F.Driver);
    bool bGood = TestTrue(TEXT("The hit ties its target"), Ties.Num() == 1 && Ties[0].Target == Target && Ties[0].EndMs == 1000 + 2500);
    if (!TestTrue(TEXT("The tie advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, 1100, Error))) { return false; }
    bGood &= TestEqual(TEXT("and holds within its length"), Ties.Num(), 1);
    F.Place(Target, 1200, 0);
    if (!TestTrue(TEXT("The guarded step settles: ") + Error, FAccess::AdvanceLibrary(*F.Driver, 1200, Error))) { return false; }
    bGood &= TestTrue(TEXT("Within its 250 ms guard a fresh tie does not snap past its break length"), Ties.Num() == 1
        && Ties[0].GuardUntilMs == 1000 + LDCombatTetherRules::GuardMs);
    F.Place(Target, 1200, 0);
    if (!TestTrue(TEXT("The break settles: ") + Error, FAccess::AdvanceLibrary(*F.Driver, 1000 + LDCombatTetherRules::GuardMs, Error))) { return false; }
    bGood &= TestEqual(TEXT("Past its break length the tie is cut once the guard ends"), Ties.Num(), 0);
    bGood &= TestTrue(TEXT("The guard also covers the caster's own lunge or shove, not afterwards"),
        !LDCombatTetherRules::Snaps(1249, 1250, 100., 900., true) && LDCombatTetherRules::Snaps(1250, 1250, 100., 900., true)
        && !LDCombatTetherRules::Snaps(1250, 1250, 900., 900., false));
    return bGood;
}

// 连体婴 (the daily tie) is a continuous rope: within its length nothing moves; past it each step takes back only the length
// past the rope, split by the keep ratio, with no push, control or cue on either body.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryDailyTetherTest, "Lockdown.Rules.Combat.Library.DailyTether",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryDailyTetherTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody();
    F.Place(A, 0, 0);
    F.Place(B, 500, 0);
    FAccess::BindMotion(*F.Mode, A, F.Actor(A));
    FAccess::BindMotion(*F.Mode, B, F.Actor(B));
    FLDCombatTether& Tie = FAccess::Tethers(*F.Driver).AddDefaulted_GetRef();
    Tie.Caster = A;
    Tie.Target = B;
    Tie.EndMs = 60000;
    Tie.LengthCm = Tie.BreakCm = 600;
    Tie.bDaily = true;
    FString Error;
    int64 NowMs = 1000;
    const auto Step = [&]() { F.Now(++NowMs); return FAccess::AdvanceLibrary(*F.Driver, NowMs, Error); };
    const auto Untouched = [&](const FLDCombatBodyRef& Ref)
    {
        const auto* Move = Cast<ULDCharacterMovementComponent>(F.Actor(Ref).GetCharacterMovement());
        return Move && !Move->IsDashing() && F.Body(Ref).Knockbacks.IsEmpty() && F.Body(Ref).Cues.LastEventCue == 0;
    };
    const FVector A0 = F.Foot(A), B0 = F.Foot(B);
    if (!TestTrue(TEXT("The tie advances: ") + Error, Step())) { return false; }
    bool bGood = TestTrue(TEXT("Within the rope neither body moves"),
        FVector::Dist2D(F.Foot(A), A0) < .01 && FVector::Dist2D(F.Foot(B), B0) < .01);
    // B walks on past the rope: each step takes back only the excess, half from each body of equal keep.
    F.Place(B, 700, 0);
    const FVector B1 = F.Foot(B);
    const double Over = FVector::Dist2D(A0, B1) - 600.;
    if (!TestTrue(TEXT("The taut tie advances: ") + Error, Step())) { return false; }
    bGood &= TestNearlyEqual(TEXT("The rope holds its length"), FVector::Dist2D(F.Foot(A), F.Foot(B)), 600., 1.);
    bGood &= TestNearlyEqual(TEXT("The caster comes half the excess"), FVector::Dist2D(F.Foot(A), A0), Over * .5, 1.);
    bGood &= TestNearlyEqual(TEXT("The tied body goes back half"), FVector::Dist2D(F.Foot(B), B1), Over * .5, 1.);
    bGood &= TestTrue(TEXT("No push, control or cue rides the rope"), Untouched(A) && Untouched(B));
    const FVector A1 = F.Foot(A), B2 = F.Foot(B);
    if (!TestTrue(TEXT("The tie advances again: ") + Error, Step())) { return false; }
    bGood &= TestTrue(TEXT("At its length the rope moves nobody"), FVector::Dist2D(F.Foot(A), A1) < .01 && FVector::Dist2D(F.Foot(B), B2) < .01);
    // 扎马步 on B: the caster takes the whole excess, and B floats no "抵抗".
    F.Body(B).ResistUntilMs = 60000;
    F.Place(B, 900, 0);
    const FVector B3 = F.Foot(B);
    const double Further = FVector::Dist2D(A1, B3) - 600.;
    if (!TestTrue(TEXT("The steady tie advances: ") + Error, Step())) { return false; }
    bGood &= TestNearlyEqual(TEXT("A body that cannot be moved leaves the whole excess to its partner"),
        FVector::Dist2D(F.Foot(A), A1), Further, 1.);
    bGood &= TestTrue(TEXT("and stays where it is, without a resist cue"), FVector::Dist2D(F.Foot(B), B3) < .01 && Untouched(B));
    bGood &= TestEqual(TEXT("The daily tie holds"), FAccess::Tethers(*F.Driver).Num(), 1);
    return bGood;
}

// 连体婴 (PO 2026-12-12, 靠近才拴): two contenders whose feet come within the reach are tied, closest pair first, one partner
// each; never a camp member, a dead body, one in spawn protection or in the rest space. A tie ends on its timeout or a death,
// and the same two wait out the re-tie time before they can be tied again. Both ends show the public tied status.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryDailyTetherFormTest, "Lockdown.Rules.Combat.Library.DailyTetherForm",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryDailyTetherFormTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    constexpr double Reach = 600., Length = 600.;
    constexpr int64 Duration = 8000, Retie = 10000;
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), C = F.AddBody(), D = F.AddBody(), E = F.AddBody();
    const FLDCombatBodyRef Member = F.AddBody(ELDVictimKind::CampMember);
    TArray<FLDCombatTether>& Ties = FAccess::Tethers(*F.Driver);
    FString Error;
    int64 NowMs = 1000;
    const auto Pair = [&]() { F.Now(NowMs); FAccess::PairDailyTethers(*F.Driver, Reach, Length, Duration, Retie, NowMs); };
    const auto Advance = [&]() { F.Now(NowMs); return FAccess::AdvanceLibrary(*F.Driver, NowMs, Error); };
    const auto Holds = [&Ties](const FLDCombatBodyRef& X, const FLDCombatBodyRef& Y)
    {
        return Ties.ContainsByPredicate([&](const FLDCombatTether& Tie)
        { return Tie.bDaily && ((Tie.Caster == X && Tie.Target == Y) || (Tie.Caster == Y && Tie.Target == X)); });
    };
    // Parked bodies stand 15 m from each other and from the test ground.
    const auto Far = [&](const FLDCombatBodyRef& Ref, int32 Slot) { F.Place(Ref, 1500. * Slot, 2500); };
    Far(C, 0);
    Far(D, 1);
    Far(E, 2);
    Far(Member, 3);
    // Just beyond the reach nothing forms; at the reach the two are tied for the duration at the rope's length.
    F.Place(A, 0, 0);
    F.Place(B, 600.01, 0);
    Pair();
    bool bGood = TestEqual(TEXT("Beyond 6 m nobody is tied"), Ties.Num(), 0);
    F.Place(B, 599.99, 0);
    Pair();
    bGood &= TestTrue(TEXT("At 6 m the two are tied"), Ties.Num() == 1 && Holds(A, B));
    bGood &= TestTrue(TEXT("for the duration, at the rope length, as the hotspot's rope"), Ties.Num() == 1 && Ties[0].EndMs == NowMs + Duration
        && Ties[0].LengthCm == Length && Ties[0].bDaily && Ties[0].RetieMs == Retie);
    {
        TArray<FLDObservedStatus> Seen;
        F.Driver->AppendObservedStatuses(F.Actor(A), NowMs, Seen);
        const FLDObservedStatus* Tied = FFixture::FindStatus(Seen, ELDDemoStatusId::Tethered);
        TArray<FLDObservedStatus> Other;
        F.Driver->AppendObservedStatuses(F.Actor(B), NowMs, Other);
        bGood &= TestTrue(TEXT("Both ends show the public tied status until it lets go"), Tied && Tied->ExpiresAtServerMs == NowMs + Duration
            && FFixture::FindStatus(Other, ELDDemoStatusId::Tethered));
        TArray<FLDDailyTetherView> Views;
        F.Driver->ReadDailyTethers(Views);
        bGood &= TestTrue(TEXT("The public view lists the rope"), Views.Num() == 1 && Views[0].EndsAtMs == NowMs + Duration
            && Views[0].PartnerOf(A.Victim.EntityId) == B.Victim.EntityId && Views[0].PartnerOf(B.Victim.EntityId) == A.Victim.EntityId);
    }
    // One partner: a third body between the tied two joins neither; a camp member beside a free contender ties to nobody.
    F.Place(C, 300, 50);
    ++NowMs;
    Pair();
    bGood &= TestTrue(TEXT("A body already tied takes no second partner"), Ties.Num() == 1 && Holds(A, B));
    F.Place(Member, 300, 120);
    ++NowMs;
    Pair();
    bGood &= TestEqual(TEXT("A camp member is never tied"), Ties.Num(), 1);
    Far(Member, 3);
    // The first pair to form wins: of three free bodies in reach of each other the closest two are tied, the third waits.
    F.Place(D, 420, 50);
    F.Place(E, 880, 50);
    ++NowMs;
    Pair();
    bGood &= TestTrue(TEXT("Of three free bodies the closest two are tied and the third takes neither"), Ties.Num() == 2 && Holds(C, D)
        && !Ties.ContainsByPredicate([&E](const FLDCombatTether& Tie) { return Tie.Caster == E || Tie.Target == E; }));
    Far(C, 0);
    Far(D, 1);
    Far(E, 2);
    Ties.RemoveAll([&C](const FLDCombatTether& Tie) { return Tie.Caster == C || Tie.Target == C; });
    // Timeout: the tie lets go at its end, and the same two are not tied again for the re-tie wait.
    NowMs = Ties[0].EndMs;
    if (!TestTrue(TEXT("The rope advances to its end: ") + Error, Advance())) { return false; }
    bGood &= TestEqual(TEXT("The tie ends on its timeout"), Ties.Num(), 0);
    ++NowMs;
    Pair();
    bGood &= TestEqual(TEXT("The same two are not tied again at once"), Ties.Num(), 0);
    NowMs += Retie - 2;
    Pair();
    bGood &= TestEqual(TEXT("nor just before the re-tie wait is over"), Ties.Num(), 0);
    NowMs += 1;
    Pair();
    bGood &= TestTrue(TEXT("After the re-tie wait they are tied again"), Ties.Num() == 1 && Holds(A, B));
    // A death lets go at once.
    F.Body(B).bPendingDeath = true;
    ++NowMs;
    if (!TestTrue(TEXT("The rope advances over the death: ") + Error, Advance())) { return false; }
    bGood &= TestEqual(TEXT("A death ends the tie"), Ties.Num(), 0);
    // Never formed with a dead body, a protected body or one in the rest space (A is parked; B and C stand 4 m apart).
    Far(A, 4);
    F.Place(C, 200, 0);
    F.Place(B, 600, 0);
    ++NowMs;
    Pair();
    bGood &= TestEqual(TEXT("A dead body is never tied"), Ties.Num(), 0);
    F.Body(B).bPendingDeath = false;
    FAccess::Protect(*F.Mode, C.Victim.EntityId, NowMs + 60000);
    ++NowMs;
    Pair();
    bGood &= TestEqual(TEXT("A body in spawn protection is never tied"), Ties.Num(), 0);
    FAccess::Protect(*F.Mode, C.Victim.EntityId, 0);
    FAccess::RestLives(*F.Mode).Add(B.Victim.EntityId);
    ++NowMs;
    Pair();
    bGood &= TestEqual(TEXT("A body in the rest space is never tied"), Ties.Num(), 0);
    FAccess::RestLives(*F.Mode).Reset();
    ++NowMs;
    Pair();
    bGood &= TestTrue(TEXT("Out of protection and the rest space they are tied"), Ties.Num() == 1 && Holds(B, C));
    F.Driver->EndDailyTethers();
    bGood &= TestEqual(TEXT("The hotspot's end lets every rope go"), Ties.Num(), 0);
    return bGood;
}

// Rule 2 and 3: another release of a bag's owner pushes it (the sliding bag settles its own release on each body it meets,
// once) or sets it off; it sets off the owner's armed traps; a flight touches each own bag once. The release that made a
// creation never touches it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryOwnCreationsTest, "Lockdown.Rules.Combat.Library.OwnCreations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryOwnCreationsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody(), Walker = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Walker, 450, 0);
    FLDCombatHit Made = FFixture::Hit(Owner, Walker, 1000);
    Made.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    FLDCombatBag& Bag = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Bag.Payload = Made;
    Bag.ObservedKey = FGuid::NewGuid();
    Bag.CentreCm = F.Foot(Owner) + FVector(200, 0, 0);
    Bag.BodyRadiusCm = 50;
    Bag.BlastRadiusCm = 150;
    Bag.HpP2 = 10000;
    Bag.ExpiresAtMs = 20000;
    FLDCombatHit Push = FFixture::Hit(Owner, Walker, 0);
    Push.KnockbackCm = 400;
    FLDCombatHit SameRelease = Push;
    SameRelease.EffectId = Made.EffectId;
    FAccess::HitBags(*F.Driver, F.Foot(Owner), 400, SameRelease, 1000);
    bool bGood = TestTrue(TEXT("The release that made the bag never moves it"), FAccess::Bags(*F.Driver)[0].SlideLeftCm == 0);
    FAccess::HitBags(*F.Driver, F.Foot(Owner), 400, Push, 1000);
    bGood &= TestTrue(TEXT("Another release's push slides the own bag away from it"),
        FAccess::Bags(*F.Driver)[0].SlideLeftCm == 400 && FAccess::Bags(*F.Driver)[0].bSlideSettles
        && FAccess::Bags(*F.Driver)[0].SlideDir.Equals(FVector(1, 0, 0), 1e-3));
    FString Error;
    const int64 Full = F.Body(Walker).Resources.HpP2;
    int64 AfterFirst = -1;
    for (int64 NowMs = 1100; NowMs <= 5000; NowMs += 100)
    {
        F.Now(NowMs);
        if (!TestTrue(TEXT("The slide advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, NowMs, Error) && F.Flush(Error))) { return false; }
        if (AfterFirst < 0 && F.Body(Walker).Resources.HpP2 < Full) { AfterFirst = F.Body(Walker).Resources.HpP2; }
    }
    bGood &= TestTrue(TEXT("The sliding bag settles its release on the body it runs into"), AfterFirst >= 0 && AfterFirst < Full);
    bGood &= TestEqual(TEXT("once per slide"), F.Body(Walker).Resources.HpP2, AfterFirst);
    bGood &= TestTrue(TEXT("The owner is never its target"), F.Body(Owner).Resources.HpP2 == F.Body(Owner).Resources.MaxHpP2);

    // A flight of another release touches the bag once: the first touch slides it, the second pass of the same flight does not.
    FLDCombatBag& Still = FAccess::Bags(*F.Driver)[0];
    Still.SlideLeftCm = 0;
    Still.bSlideSettles = false;
    FLDCombatProjectile Flight;
    Flight.Payload = Push;
    Flight.RadiusCm = 30;
    const FVector Lane = Still.CentreCm;
    FAccess::FlightTouchesOwnBags(*F.Driver, Flight, Lane - FVector(300, 0, 0), Lane + FVector(300, 0, 0), 5000);
    bGood &= TestTrue(TEXT("A flight of the owner's other release pushes its own bag"), Still.SlideLeftCm > 0);
    Still.SlideLeftCm = 0;
    FAccess::FlightTouchesOwnBags(*F.Driver, Flight, Lane - FVector(300, 0, 0), Lane + FVector(300, 0, 0), 5100);
    bGood &= TestTrue(TEXT("and touches it once"), Still.SlideLeftCm == 0);

    // A damaging hit of another release sets the bag off and the owner's armed trap with it.
    FLDCombatGroundEffect& Trap = FAccess::Ground(*F.Driver).AddDefaulted_GetRef();
    Trap.Payload = Made;
    Trap.bTrap = true;
    Trap.CentreCm = Still.CentreCm + FVector(0, 120, 0);
    Trap.InnerRadiusCm = 100;
    Trap.RadiusCm = 200;
    Trap.FuseMs = 300;
    Trap.ExpiresAtMs = 20000;
    FLDCombatHit SameBlast = FFixture::Hit(Owner, Walker, 800);
    SameBlast.EffectId = Made.EffectId;
    FAccess::HitBags(*F.Driver, Still.CentreCm, 300, SameBlast, 5200);
    bGood &= TestTrue(TEXT("The making release's blast leaves its own bag and trap"), Still.HpP2 > 0 && !FAccess::Ground(*F.Driver)[0].bTriggered);
    FAccess::HitBags(*F.Driver, Still.CentreCm, 300, FFixture::Hit(Owner, Walker, 800), 5200);
    bGood &= TestEqual(TEXT("Another damaging release sets the own bag off"), FAccess::Bags(*F.Driver)[0].HpP2, int64(0));
    bGood &= TestTrue(TEXT("and sets the own trap off on its fuse"), FAccess::Ground(*F.Driver)[0].bTriggered
        && FAccess::Ground(*F.Driver)[0].ReadyAtMs == 5200 + 300);
    return bGood;
}

// 上头 (self_buff by_stat): the package of the holder's top stat, the earlier stat on a tie; the 体格 package grows new
// heals and shields while it lasts.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryTopStatBuffTest, "Lockdown.Rules.Combat.Library.TopStatBuff",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryTopStatBuffTest::RunTest(const FString& Parameters)
{
    FLDDemoEffectDefinition Buff;
    Buff.Opcode = uint16(ELDDemoEffectOp::SelfBuff);
    Buff.DurationMs = 4000;
    Buff.ByStat.SetNum(int32(ELDMilestoneStat::Count));
    Buff.ByStat[int32(ELDMilestoneStat::Physique)].ReceiveBp = 3000;
    FLDBodyCombatState Body;
    LDMilestones::FStatPoints& Points = Body.AttributeProjection.StatPoints;
    Points.Points[int32(ELDMilestoneStat::Strength)] = 6;
    Points.Points[int32(ELDMilestoneStat::Agility)] = 9;
    bool bGood = TestTrue(TEXT("The top stat's package"), SelfBuffPackage(Body, Buff) == &Buff.ByStat[int32(ELDMilestoneStat::Agility)]);
    Points.Points[int32(ELDMilestoneStat::Physique)] = 9;
    bGood &= TestTrue(TEXT("the earlier stat on a tie"), SelfBuffPackage(Body, Buff) == &Buff.ByStat[int32(ELDMilestoneStat::Physique)]);
    FLDDemoEffectDefinition Plain = Buff;
    Plain.ByStat.Reset();
    bGood &= TestTrue(TEXT("A buff without packages has none"), SelfBuffPackage(Body, Plain) == nullptr);
    Body.Branch.ReceiveBp = 3000;
    Body.Branch.ReceiveUntilMs = 5000;
    bGood &= TestEqual(TEXT("A live received share grows a new heal or shield"), Body.Branch.ReceivedP2(10000, 4000), int64(13000));
    bGood &= TestEqual(TEXT("and ends with its time"), Body.Branch.ReceivedP2(10000, 5000), int64(10000));
    return bGood;
}

// 地头蛇 (home_turf): released from inside its caster's own creation, the skill pushes further, controls longer and grows its
// area; elsewhere it is unchanged.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryHomeTurfTest, "Lockdown.Rules.Combat.Library.HomeTurf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryHomeTurfTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FLDCombatActiveTerms Terms;
    Terms.Target.Mode = ELDDemoTargetMode::GroundPoint;
    const auto Add = [&Terms](ELDDemoEffectOp Op) -> FLDDemoEffectDefinition&
    {
        FLDDemoEffectDefinition& Effect = Terms.Values.Effects.AddDefaulted_GetRef();
        Effect.Opcode = uint16(Op);
        return Effect;
    };
    Add(ELDDemoEffectOp::Knockback).DistanceCm = {300, 1};
    Add(ELDDemoEffectOp::Stun).DurationMs = 1000;
    Add(ELDDemoEffectOp::GroundImpact).RadiusCm = {200, 1};
    Add(ELDDemoEffectOp::HomeTurf).RatioBp = 5000;
    LDCombatSourceRules::ApplyHomeTurf(Terms);
    const FLDDemoEffectDefinition* Push = FindEffect(Terms.Values, ELDDemoEffectOp::Knockback);
    const FLDDemoEffectDefinition* Stun = FindEffect(Terms.Values, ELDDemoEffectOp::Stun);
    const FLDDemoEffectDefinition* Impact = FindEffect(Terms.Values, ELDDemoEffectOp::GroundImpact);
    const auto Cm = [](const FLDDemoRational& V) { return double(V.Numerator) / double(FMath::Max<int64>(V.Denominator, 1)); };
    bool bGood = TestTrue(TEXT("The push goes half as far again"), Push && FMath::IsNearlyEqual(Cm(Push->DistanceCm), 450.));
    bGood &= TestTrue(TEXT("the control lasts half as long again"), Stun && Stun->DurationMs == 1500);
    // PO-approved design change 2026-12-20: "area +50%" grows a circle's radius by sqrt(1.5) (LDSkillCraft::RadiusDeltaBp,
    // 2247 bp), not by half.
    bGood &= TestTrue(TEXT("the area grows by half: the radius by its square root"), Impact
        && FMath::IsNearlyEqual(Cm(Impact->RadiusCm), 200.*1.2247, .01) && Terms.AreaBp == 12247);
    FLDCombatActiveTerms Plain;
    Plain.Values.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Stun);
    Plain.Values.Effects[0].DurationMs = 1000;
    LDCombatSourceRules::ApplyHomeTurf(Plain);
    bGood &= TestEqual(TEXT("A skill without the card is unchanged"), Plain.Values.Effects[0].DurationMs, int64(1000));
    return bGood;
}

// 膀大腰圆: a skill's area grows its creations too (the bag's body and blast).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryAreaGrowsCreationsTest, "Lockdown.Rules.Combat.Library.AreaGrowsCreations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryAreaGrowsCreationsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    const TCHAR* Host = TEXT("craft_q_ground");
    const auto BagOf = [this, Host](bool bBulk, FLDDemoEffectDefinition& Out)
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const FLDCombatBodyRef Caster = F.AddBody();
        TArray<FCard> Cards = {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}};
        if (bBulk) { Cards.Add({TEXT("build_bulk"), ELDCardTargetKind::Skill, FName(Host)}); }
        FLDCombatActiveTerms Terms;
        FString Error;
        if (!InstallCards(*this, F, Caster, 6, Cards) || !ActiveTerms(*this, F, Host, Terms)) { return false; }
        if (!TestTrue(TEXT("The host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Caster).AttributeProjection,
            SourceOf(ELDCombatSourceKind::Learned, Host), Terms, Error))) { return false; }
        const FLDDemoEffectDefinition* Bag = Terms.Values.Effects.FindByPredicate(
            [](const FLDDemoEffectDefinition& E) { return E.GetOp() == ELDDemoEffectOp::Bag; });
        if (!TestNotNull(TEXT("The wall makes a bag"), Bag)) { return false; }
        Out = *Bag;
        return true;
    };
    FLDDemoEffectDefinition Plain, Grown;
    if (!BagOf(false, Plain) || !BagOf(true, Grown)) { return false; }
    const auto Cm = [](const FLDDemoRational& V) { return double(V.Numerator) / double(FMath::Max<int64>(V.Denominator, 1)); };
    return TestTrue(TEXT("A larger area grows the bag's body"), Cm(Grown.DistanceCm) >= Cm(Plain.DistanceCm) * 1.05 - 1e-6)
        && TestTrue(TEXT("and its blast"), Cm(Grown.RadiusCm) >= Cm(Plain.RadiusCm) * 1.05 - 1e-6);
}

// 筑墙 / 弹弹乐 / 踢球: a wall is a bag along a line (areas and flights reach it along its length); a bouncy wall turns its
// owner's other flights off its face; a basic kick slides a wall square to its line, away from the kicker.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryLineWallTest, "Lockdown.Rules.Combat.Library.LineWall",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryLineWallTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody(), Enemy = F.AddBody();
    F.Place(Owner, 0, -300);
    F.Place(Enemy, 0, -900);
    FLDCombatBag& Made = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Made.Payload = FFixture::Hit(Owner, Enemy, 1000);
    Made.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    Made.ObservedKey = FGuid::NewGuid();
    Made.CentreCm = F.Foot(Owner) + FVector(0, 300, 0);
    Made.Along = FVector(1, 0, 0);
    Made.HalfLengthCm = 220;
    Made.BodyRadiusCm = 30;
    Made.BlastRadiusCm = 220;
    Made.HpP2 = 100000;
    Made.ExpiresAtMs = 20000;
    const FVector Centre = Made.CentreCm;
    const auto Wall = [&F]() -> FLDCombatBag& { return FAccess::Bags(*F.Driver)[0]; };
    // An enemy blast beside its end reaches it, far from its centre.
    FAccess::HitBags(*F.Driver, Centre + FVector(200, 80, 0), 60, FFixture::Hit(Enemy, Owner, 500), 1000);
    bool bGood = TestTrue(TEXT("An enemy blast beside a wall's end wears it down"), Wall().HpP2 < 100000);
    // An enemy flight crossing near its end stops on its face.
    double At = 1;
    bGood &= TestEqual(TEXT("An enemy flight across its end meets the wall"),
        FAccess::BagOnSegment(*F.Driver, Enemy.Victim.EntityId, Centre + FVector(200, -300, 0), Centre + FVector(200, 300, 0), At), 0);
    bGood &= TestTrue(TEXT("on its face"), FMath::IsNearlyEqual(At, (300. - 40.) / 600., 1e-3));
    bGood &= TestEqual(TEXT("A flight past its end misses it"),
        FAccess::BagOnSegment(*F.Driver, Enemy.Victim.EntityId, Centre + FVector(300, -300, 0), Centre + FVector(300, 300, 0), At), INDEX_NONE);
    // PO-approved design change 2026-12-20: a plain own wall stops its owner's other flights too (it used to let them through);
    // a bouncy one turns its owner's other releases, and neither touches the release that made it.
    const FGuid Other = FGuid::NewGuid();
    bGood &= TestEqual(TEXT("A plain own wall stops its owner's other flight"),
        FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId, Centre - FVector(0, 300, 0), Centre + FVector(0, 300, 0), At, Other), 0);
    bGood &= TestEqual(TEXT("A plain own wall lets the release that made it pass"), FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId,
        Centre - FVector(0, 300, 0), Centre + FVector(0, 300, 0), At, Wall().Payload.EffectId), INDEX_NONE);
    Wall().bBouncy = true;
    bGood &= TestEqual(TEXT("A bouncy own wall turns its owner's other flight"),
        FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId, Centre - FVector(0, 300, 0), Centre + FVector(0, 300, 0), At, Other), 0);
    bGood &= TestEqual(TEXT("but never the release that made it"), FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId,
        Centre - FVector(0, 300, 0), Centre + FVector(0, 300, 0), At, Wall().Payload.EffectId), INDEX_NONE);
    bGood &= TestEqual(TEXT("A flight leaving its face is not turned again"), FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId,
        Centre - FVector(0, 35, 0), Centre - FVector(0, 300, 0), At, Other), INDEX_NONE);
    bGood &= TestTrue(TEXT("The face it turns off faces the flight"),
        FAccess::BagFace(Wall(), Centre + FVector(100, -60, 0), FVector(0, 1, 0)).Equals(FVector(0, -1, 0), 1e-3));
    // A kick from below slides it square to its line, away from the kicker, with its bounces.
    Wall().SlideBounces = 2;
    FString Error;
    if (!TestTrue(TEXT("The kick lands: ") + Error, FAccess::KickBag(*F.Driver, Wall(), F.Foot(Owner) + FVector(150, 0, 0), 2000, Error)))
    { return false; }
    const double KickCm = double(F.Catalog->Get().Parameters.BagKickCm.Numerator) / double(F.Catalog->Get().Parameters.BagKickCm.Denominator);
    bGood &= TestTrue(TEXT("A kicked wall slides square to its line, away from the kicker"), Wall().SlideDir.Equals(FVector(0, 1, 0), 1e-3));
    bGood &= TestTrue(TEXT("as far as a kick sends it, settling on whom it meets, bouncing"),
        FMath::IsNearlyEqual(Wall().SlideLeftCm, KickCm) && Wall().bSlideSettles && Wall().SlideBouncesLeft == 2);
    // A wall blows from its whole line: a body beside its far end, out of the blast's reach of its middle, is caught too, and
    // pushed away from the end it stood by.
    {
        FAccess::Bags(*F.Driver).Reset();
        FAccess::PendingHits(*F.Driver).Reset();
        FLDCombatBag& Blowing = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
        Blowing.Payload = FFixture::Hit(Owner, Enemy, 1000);
        Blowing.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Blowing.Payload.KnockbackCm = 200;
        Blowing.Payload.KnockbackMs = 200;
        Blowing.ObservedKey = FGuid::NewGuid();
        Blowing.CentreCm = F.Foot(Owner) + FVector(0, 600, 0);
        Blowing.Along = FVector(1, 0, 0);
        Blowing.HalfLengthCm = 400;
        Blowing.BodyRadiusCm = 30;
        Blowing.BlastRadiusCm = 220;
        Blowing.HpP2 = 0;
        F.Place(Enemy, 380, 450);
        const FVector Beside = F.Foot(Enemy);
        if (!TestTrue(TEXT("The wall blows: ") + Error, FAccess::AdvanceBags(*F.Driver, 3000, Error))) { return false; }
        const FLDCombatHit* Caught = FAccess::PendingHits(*F.Driver).FindByPredicate([&Enemy](const FLDCombatHit& Row) { return Row.Target == Enemy; });
        bGood &= TestTrue(FString::Printf(TEXT("A wall's blast reaches a body by its far end (%.0f cm from its middle)"),
            FVector::Dist2D(Beside, Blowing.CentreCm)), Caught != nullptr);
        bGood &= TestTrue(TEXT("and pushes it off the wall's line, not away from its middle"), Caught && Caught->bKnockbackFromAnchor
            && FVector::Dist2D(Caught->KnockbackAnchorCm, F.Foot(Owner) + FVector(380, 600, 0)) < 1.);
    }
    return bGood;
}

// 筑墙 in the Demo world: a tapped ground release stands its wall where it was aimed; walls of one skill stand together; a
// body it lands on walks out of it; a walk that runs into a wall goes round it; a wall on a slope stands on the ground
// under each of its segments.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryWallGroundTest, "Lockdown.Rules.Combat.Library.WallGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryWallGroundTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody(), Walker = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Walker, -400, -400);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}, {TEXT("card_move_turf"), ELDCardTargetKind::Body}})
        || !ActiveTerms(*this, F, Host, Terms)
        || !TestTrue(TEXT("The wall host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
    { return false; }
    const auto Release = [&](const FVector& Point, int64 NowMs)
    {
        F.Now(NowMs);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = Source;
        Action.TargetPoint = Point;
        FLDCombatHit Hit = FFixture::Hit(Owner, Owner, 1000);
        Hit.Source = Source;
        Hit.CastLedger = MakeShared<FLDCombatCastLedger>();
        bool bHandled = false;
        return FAccess::Delivery(*F.Driver, F.Body(Owner), Terms.Values, Terms.Target, Action, Hit, NowMs, bHandled, Error);
    };
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    const FVector First = F.Foot(Owner) + FVector(300, 0, 0);
    if (!TestTrue(TEXT("A tapped wall is raised: ") + Error, Release(First, 1000)) || !TestEqual(TEXT("One wall"), Bags.Num(), 1)) { return false; }
    bool bGood = TestTrue(TEXT("A tapped wall stands where it was aimed, not past its impact"), FVector::Dist2D(Bags[0].CentreCm, First) < 1.);
    bGood &= TestTrue(TEXT("square to the throw"), FMath::Abs(Bags[0].Along.X) < 1e-3);
    const FVector Second = F.Foot(Owner) + FVector(0, 300, 0);
    if (!TestTrue(TEXT("A second wall is raised: ") + Error, Release(Second, 1500))) { return false; }
    bGood &= TestEqual(TEXT("Walls of one skill stand together, each for its own life"), Bags.Num(), 2);

    // Raised on its own caster, the wall lets that body walk out, then holds it like any other.
    if (!TestTrue(TEXT("A wall is raised on its caster: ") + Error, Release(F.Foot(Owner), 2000)) || !TestEqual(TEXT("Three walls"), Bags.Num(), 3))
    { return false; }
    AActor* OnCaster = Bags.Last().Blocker.Get();
    UCapsuleComponent* Capsule = F.Actor(Owner).GetCapsuleComponent();
    bGood &= TestTrue(TEXT("The caster under it walks out through it"), OnCaster && Capsule->GetMoveIgnoreActors().Contains(OnCaster));
    F.Place(Owner, 0, -500);
    if (!TestTrue(TEXT("The bags advance: ") + Error, FAccess::AdvanceBags(*F.Driver, 2100, Error))) { return false; }
    bGood &= TestFalse(TEXT("and is held by it again once it stands clear"), Capsule->GetMoveIgnoreActors().Contains(OnCaster));
    // Moved onto its caster's dash end (card_move_turf), the wall lets that body walk out too.
    F.Now(2200);
    if (!CompleteDash(*this, F, Owner)) { return false; }
    bGood &= TestTrue(TEXT("The newest wall moves to the dash end"), FVector::Dist2D(Bags.Last().CentreCm, F.Foot(Owner)) < 1.);
    bGood &= TestTrue(TEXT("and its caster under it walks out through it"), Capsule->GetMoveIgnoreActors().Contains(OnCaster));

    // A walk that runs into a wall goes round its nearer end, every leg clear of it.
    FAccess::ClearBags(*F.Driver);
    F.Place(Walker, 0, -400);
    const FVector Start = F.Foot(Walker), Goal = Start + FVector(0, 800, 0);
    const FVector Middle = Start + FVector(0, 400, 0);
    if (!TestTrue(TEXT("A wall is raised across the walk: ") + Error, Release(Middle + FVector(60, 0, 0), 3000)) || Bags.IsEmpty()) { return false; }
    const ALDCombatBagBlocker* Blocker = Cast<ALDCombatBagBlocker>(Bags[0].Blocker.Get());
    if (!TestNotNull(TEXT("The wall has its blocker"), Blocker)) { return false; }
    TArray<FVector> Path = {Start, Goal};
    bGood &= TestTrue(TEXT("The walk is routed round the wall"), LDPathSteering::RouteAroundCreations(Path, 1, F.Actor(Walker)) && Path.Num() > 2);
    const FLDCreationFootprint& Print = Blocker->Footprint();
    const double Radius = Capsule->GetScaledCapsuleRadius();
    bool bClear = true;
    FVector Last = Start;
    for (int32 Index = 1; Index < Path.Num(); ++Index)
    {
        for (int32 Step = 0; Step <= 20; ++Step) { bClear &= !Print.Holds(FMath::Lerp(Last, Path[Index], Step / 20.), Radius - 1.); }
        Last = Path[Index];
    }
    bGood &= TestTrue(TEXT("every leg of it clear of the wall's body"), bClear);
    // The world's creation list is shared between walks, each wall's state read at the walk: its collision switched off
    // drops it from the next walk of the same step, and switched on again it stands there again.
    {
        ALDCombatBagBlocker* Live = const_cast<ALDCombatBagBlocker*>(Blocker);
        Live->SetActorEnableCollision(false);
        TArray<FVector> Open = {Start, Goal};
        bGood &= TestFalse(TEXT("A wall without collision is walked through at once"), LDPathSteering::RouteAroundCreations(Open, 1, F.Actor(Walker)));
        Live->SetActorEnableCollision(true);
        TArray<FVector> Closed = {Start, Goal};
        bGood &= TestTrue(TEXT("and with its collision back it is gone round again"),
            LDPathSteering::RouteAroundCreations(Closed, 1, F.Actor(Walker)) && Closed == Path);
    }

    // A second wall just past the nearer end closes that way round: the detour takes the far end, clear of both walls.
    {
        FLDCombatHit Payload = FFixture::Hit(Owner, Owner, 1000);
        Payload.Source = Source;
        const FLDDemoEffectDefinition Effect = *FindEffect(Terms.Values, ELDDemoEffectOp::Bag);
        const FVector WallCentre = Blocker->Footprint().Centre;
        const FVector Beside = WallCentre - FVector(Print.HalfLengthCm * 2. + 40., 0., 0.);
        if (!TestTrue(TEXT("A wall is raised beside the nearer end: ") + Error,
            FAccess::PlaceWall(*F.Driver, F.Body(Owner), Payload, Effect, Beside, FVector(1, 0, 0), 3100, Error)) || Bags.Num() != 2)
        { return false; }
        const ALDCombatBagBlocker* Other = Cast<ALDCombatBagBlocker>(Bags.Last().Blocker.Get());
        if (!TestNotNull(TEXT("The second wall has its blocker"), Other)) { return false; }
        TArray<FVector> Round = {Start, Goal};
        bGood &= TestTrue(TEXT("The walk is routed round the pair"), LDPathSteering::RouteAroundCreations(Round, 1, F.Actor(Walker)) && Round.Num() > 2);
        bool bBoth = true;
        FVector From = Start;
        for (int32 Index = 1; Index < Round.Num(); ++Index)
        {
            for (int32 Step = 0; Step <= 20; ++Step)
            {
                const FVector At = FMath::Lerp(From, Round[Index], Step / 20.);
                bBoth &= !Print.Holds(At, Radius - 1.) && !Other->Footprint().Holds(At, Radius - 1.);
            }
            From = Round[Index];
        }
        bGood &= TestTrue(TEXT("every leg clear of both walls, round the far end"), bBoth && Round[2].X > WallCentre.X);
    }

    // A body pressed against a wall, chasing a target pressed against its far side, still goes round it.
    {
        const FLDCreationFootprint& Lone = Blocker->Footprint();
        const FVector Origin = Start - FVector(0, -400, 0);
        const FVector Across(-Lone.Along.Y, Lone.Along.X, 0.);
        const double Touch = Lone.HalfWidthCm + Radius - 3.;
        const FVector Near = Lone.Centre - Across * Touch, Far = Lone.Centre + Across * Touch;
        F.Place(Walker, Near.X - Origin.X, Near.Y - Origin.Y);
        TArray<FVector> Pressed = {F.Foot(Walker), FVector(Far.X, Far.Y, F.Foot(Walker).Z)};
        bool bOut = LDPathSteering::RouteAroundCreations(Pressed, 1, F.Actor(Walker)) && Pressed.Num() > 2;
        for (int32 Index = 2; bOut && Index < Pressed.Num() - 1; ++Index) { bOut &= !Lone.Holds(Pressed[Index], Radius - 1.); }
        bGood &= TestTrue(TEXT("A body pressed against a wall chasing past it is routed round, its corners clear of it"), bOut);
    }

    // P1-A: a wall raised on a route's corner or end since it was planned. The covered corner is dropped (the walk goes round
    // the wall to the next point instead); the covered end moves out beside the wall on the walker's side, clear of it, so
    // the walk ends there instead of pressing against the wall for ever.
    {
        const FLDCreationFootprint& Lone = Blocker->Footprint();
        const FVector Origin = Start - FVector(0, -400, 0);
        const FVector Across(-Lone.Along.Y, Lone.Along.X, 0.);
        const double WalkerRadius = F.Actor(Walker).GetCapsuleComponent()->GetScaledCapsuleRadius();
        const FVector Near = Lone.Centre - Across * (Lone.HalfWidthCm + WalkerRadius + 200.);
        F.Place(Walker, Near.X - Origin.X, Near.Y - Origin.Y);
        const FVector WalkerFoot = F.Foot(Walker);
        const FVector Inside(Lone.Centre.X, Lone.Centre.Y, WalkerFoot.Z);
        TArray<FVector> Ending = {WalkerFoot, Inside};
        const bool bMoved = LDPathSteering::RouteAroundCreations(Ending, 1, F.Actor(Walker));
        bGood &= TestTrue(FString::Printf(TEXT("A walk ending inside a wall now ends beside it on the walker's side (%.1f cm from its middle)"),
            FVector::Dist2D(Ending.Last(), Lone.Centre)),
            bMoved && Ending.Num() == 2 && !Lone.Holds(Ending.Last(), WalkerRadius - 1.)
            && FVector::DotProduct(Ending.Last() - Lone.Centre, Across) < 0.
            && FVector::Dist2D(Ending.Last(), Lone.Centre) <= Lone.HalfWidthCm + WalkerRadius + LDPathSteering::WaypointToleranceCm + 1.);
        const FVector Beyond = Inside + Across * (Lone.HalfWidthCm + WalkerRadius + 200.);
        TArray<FVector> Through = {WalkerFoot, Inside, Beyond};
        bool bRound = LDPathSteering::RouteAroundCreations(Through, 1, F.Actor(Walker)) && Through.Num() > 2 && Through.Last() == Beyond;
        for (int32 Index = 1; bRound && Index < Through.Num(); ++Index) { bRound &= !Lone.Holds(Through[Index], WalkerRadius - 1.); }
        bGood &= TestTrue(TEXT("A corner inside a wall is dropped and the walk goes round the wall to the next point"), bRound);
    }

    // On a slope each segment stands on the ground under it.
    const ULDMapRegistry* Registry = F.World->GetSubsystem<ULDMapRegistry>();
    FVector Min = FVector::ZeroVector, Max = FVector::ZeroVector;
    if (!TestTrue(TEXT("The Demo world has its bounds"), Registry && Registry->GetGeometry()
        && Registry->GetGeometry()->Surfaces[0].MinCm.ToVector(Min, Error) && Registry->GetGeometry()->Surfaces[0].MaxCm.ToVector(Max, Error)))
    { return false; }
    FVector Slope = FVector::ZeroVector, Across = FVector::ZeroVector;
    for (double X = Min.X + 400.; X <= Max.X - 400. && Slope.IsZero(); X += 200.)
    {
        for (double Y = Min.Y + 400.; Y <= Max.Y - 400. && Slope.IsZero(); Y += 200.)
        {
            FVector Mid, A, B;
            if (!Registry->ResolveWalkableGround(FVector2D(X, Y), Mid, nullptr, false)) { continue; }
            for (const FVector& Way : {FVector(1, 0, 0), FVector(0, 1, 0)})
            {
                if (LDCreationGround::GroundNear(*F.World, Mid - Way * 250., A) && LDCreationGround::GroundNear(*F.World, Mid + Way * 250., B)
                    && FMath::Abs(B.Z - A.Z) > 80. && FMath::Abs(B.Z - A.Z) < 250.)
                { Slope = Mid; Across = Way; break; }
            }
        }
    }
    if (!TestFalse(TEXT("The Demo world has a walkable slope"), Slope.IsZero())) { return false; }
    FAccess::ClearBags(*F.Driver);
    FLDDemoEffectDefinition Wall = *FindEffect(Terms.Values, ELDDemoEffectOp::Bag);
    FLDCombatHit Payload = FFixture::Hit(Owner, Owner, 1000);
    Payload.Source = Source;
    if (!TestTrue(TEXT("A wall is raised on the slope: ") + Error,
        FAccess::PlaceWall(*F.Driver, F.Body(Owner), Payload, Wall, Slope, Across, 4000, Error)) || Bags.IsEmpty()) { return false; }
    int32 Segments = 0;
    double Lowest = TNumericLimits<double>::Max(), Highest = -TNumericLimits<double>::Max();
    bool bOnGround = true;
    TInlineComponentArray<UBoxComponent*> Parts(Bags[0].Blocker.Get());
    for (const UBoxComponent* Part : Parts)
    {
        const FVector Centre = Part->GetComponentLocation();
        const double Bottom = Centre.Z - Part->GetScaledBoxExtent().Z;
        FVector Ground;
        bOnGround &= LDCreationGround::GroundNear(*F.World, FVector(Centre.X, Centre.Y, Bottom), Ground)
            && FMath::IsNearlyEqual(Bottom, Ground.Z - ALDCombatBagBlocker::SinkCm, 30.);
        Lowest = FMath::Min(Lowest, Bottom);
        Highest = FMath::Max(Highest, Bottom);
        ++Segments;
    }
    bGood &= TestTrue(TEXT("A wall on a slope stands in segments"), Segments > 1);
    bGood &= TestTrue(TEXT("each on the ground under it"), bOnGround);
    bGood &= TestTrue(TEXT("following the slope's rise"), Highest - Lowest > 60.);

    // A ground fan's side landing past the world's edge lands short on legal ground inside it (LandFanSpots): no wall, impact,
    // trap or zone stands where the world has no ground.
    {
        F.Place(Owner, 0, 0);
        const FVector Foot = F.Foot(Owner);
        const FVector Aimed = Foot + FVector(300, 0, 0);
        TArray<FVector> Spots = {Aimed, FVector(Max.X + 600., Foot.Y, Foot.Z)};
        TArray<double> Yaws = {0., 15.};
        FString LandError;
        const bool bLanded = FAccess::LandFanSpots(*F.Driver, F.Actor(Owner), Spots, Yaws, LandError);
        FVector Floor;
        bGood &= TestTrue(TEXT("A fanned landing past the edge lands short on legal ground inside the world: ") + LandError,
            bLanded && Spots.Num() == 2 && Yaws.Num() == 2 && Spots[0].Equals(Aimed, .01) && Spots[1].X <= Max.X
            && Registry->ResolveWalkableGround(FVector2D(Spots[1].X, Spots[1].Y), Floor, nullptr, false));
        // The part of a wall standing past the world's edge is out of an area's reach instead of failing its sight query.
        bool bSees = true;
        FString SightError;
        bGood &= TestTrue(TEXT("An area inside the world does not reach a wall's point past its edge: ") + SightError,
            FAccess::AreaSees(*F.Driver, Foot, FVector(Max.X + 1.e5, Foot.Y, Foot.Z), bSees, SightError) && !bSees);
    }

    // Kicked up or down a slope, a wall slides over the ground under it: not into the rise, not above the fall. The lane it
    // slides along is a smooth slope with no prop in it (a cluttered ramp would rightly stop it).
    const double LaneHalf = Wall.ExtraDistanceCm.Denominator > 0
        ? double(Wall.ExtraDistanceCm.Numerator) / Wall.ExtraDistanceCm.Denominator * .5 + 60. : 280.;
    const FCollisionShape Probe = FCollisionShape::MakeBox(FVector(20., 20., 8.));
    const auto ClearLane = [&](const FVector& Mid, const FVector& Way)
    {
        const FVector Side(-Way.Y, Way.X, 0.);
        for (double Off = -LaneHalf; Off <= LaneHalf + 1.; Off += LaneHalf / 4.)
        {
            double LastZ = TNumericLimits<double>::Max();
            for (double Ahead = 0.; Ahead <= 450.; Ahead += 50.)
            {
                FVector Ground;
                const FVector Seed(Mid + Way * Ahead + Side * Off);
                if (!LDCreationGround::GroundNear(*F.World, LastZ == TNumericLimits<double>::Max() ? Seed : FVector(Seed.X, Seed.Y, LastZ), Ground)
                    || (LastZ != TNumericLimits<double>::Max() && FMath::Abs(Ground.Z - LastZ) > 35.)
                    || F.World->OverlapAnyTestByObjectType(Ground + FVector(0, 0, 60.), FQuat::Identity,
                        FCollisionObjectQueryParams(ECC_WorldStatic), Probe))
                { return false; }
                LastZ = Ground.Z;
            }
        }
        return true;
    };
    FVector Lane = FVector::ZeroVector, Uphill = FVector::ZeroVector;
    for (double X = Min.X + 400.; X <= Max.X - 400. && Lane.IsZero(); X += 200.)
    {
        for (double Y = Min.Y + 400.; Y <= Max.Y - 400. && Lane.IsZero(); Y += 200.)
        {
            FVector Mid, Far;
            if (!Registry->ResolveWalkableGround(FVector2D(X, Y), Mid, nullptr, false)) { continue; }
            for (const FVector& Way : {FVector(1, 0, 0), FVector(-1, 0, 0), FVector(0, 1, 0), FVector(0, -1, 0)})
            {
                if (LDCreationGround::GroundNear(*F.World, Mid + Way * 400. + FVector(0, 0, 100.), Far) && Far.Z - Mid.Z > 60.
                    && ClearLane(Mid, Way))
                { Lane = Mid; Uphill = Way; break; }
            }
        }
    }
    if (!TestFalse(TEXT("The Demo world has a clear walkable slope to kick up"), Lane.IsZero())) { return false; }
    FAccess::ClearBags(*F.Driver);
    if (!TestTrue(TEXT("A wall is raised across the slope: ") + Error,
        FAccess::PlaceWall(*F.Driver, F.Body(Owner), Payload, Wall, Lane, FVector(-Uphill.Y, Uphill.X, 0.), 5000, Error)) || Bags.IsEmpty())
    { return false; }
    const FVector Raised = Bags[0].CentreCm;
    if (!TestTrue(TEXT("The wall is kicked up the slope: ") + Error, FAccess::KickBag(*F.Driver, Bags[0], Raised - Uphill * 150., 5000, Error)))
    { return false; }
    for (int64 At = 5050; At <= 6000 && !Bags.IsEmpty(); At += 50)
    {
        F.Now(At);
        if (!TestTrue(TEXT("The slide advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, At, Error) && F.Flush(Error))) { return false; }
    }
    if (!TestFalse(TEXT("The kicked wall still stands"), Bags.IsEmpty())) { return false; }
    FVector Under;
    const bool bUnder = LDCreationGround::GroundNear(*F.World, Bags[0].CentreCm, Under);
    const FString Where = FString::Printf(TEXT(" (slid %.0f cm from %s to %s, ground %.0f)"), FVector::Dist2D(Bags[0].CentreCm, Raised),
        *Raised.ToCompactString(), *Bags[0].CentreCm.ToCompactString(), Under.Z);
    bGood &= TestTrue(TEXT("It slid its whole kick up the slope") + Where, FVector::Dist2D(Bags[0].CentreCm, Raised) > 350.);
    bGood &= TestTrue(TEXT("and stands on the ground where it stopped, above where it was raised") + Where,
        bUnder && FMath::Abs(Bags[0].CentreCm.Z - Under.Z) < 25. && Bags[0].CentreCm.Z > Raised.Z + 40.);

    // A long wall up a steep slope holds a foot by the level of the segment it stands by, not of the wall's middle: its far
    // segment stands 685 cm up (a 600 cm half length up 50 degrees), and a foot that high at the middle is on another level.
    {
        FLDCreationFootprint Steep;
        Steep.Centre = FVector(0, 0, 0);
        Steep.HalfLengthCm = 600.;
        Steep.HalfWidthCm = 15.;
        const int32 Count = LDCreationGround::SegmentsFor(Steep.HalfLengthCm);
        for (int32 Index = 0; Index < Count; ++Index)
        { Steep.FeetZ.Add((-Steep.HalfLengthCm + Steep.HalfLengthCm * 2. / Count * (Index + .5)) * FMath::Tan(FMath::DegreesToRadians(50.))); }
        bGood &= TestTrue(TEXT("A long wall up a steep slope holds a foot by its far segment"), Steep.Holds(FVector(575., 0., Steep.FeetZ.Last()), 25.));
        bGood &= TestFalse(TEXT("and not one that high at its middle"), Steep.Holds(FVector(0., 0., Steep.FeetZ.Last()), 25.));
    }

    // A kicked wall never passes through what it runs into: it carries a body on ahead for the slide it has left and pushes
    // another wall on; it passes over the map's see-through clutter (NoViewBlock), while a solid prop stops it.
    const auto Slide = [&](int64 From, int64 To)
    {
        for (int64 At = From; At <= To; At += 50)
        {
            F.Now(At);
            if (!FAccess::AdvanceLibrary(*F.Driver, At, Error)) { return false; }
        }
        return true;
    };
    {
        // The walker takes the approved capsule, standing on the floor as a spawned contender does, so a push can move it.
        if (!TestTrue(TEXT("The walker takes the approved capsule: ") + Error, F.Actor(Walker).ConfigureDemoMovement(*F.Catalog, Error)))
        { return false; }
        F.Place(Owner, 0, 0);
        F.Place(Walker, 360, 0);
        {
            UCharacterMovementComponent* WalkerFloor = F.Actor(Walker).GetCharacterMovement();
            WalkerFloor->SetComponentTickEnabled(false);
            WalkerFloor->FindFloor(F.Actor(Walker).GetActorLocation(), WalkerFloor->CurrentFloor, false);
            WalkerFloor->SetMovementMode(MOVE_Walking);
            WalkerFloor->SetBaseFromFloor(WalkerFloor->CurrentFloor);
        }
        FAccess::ClearBags(*F.Driver);
        const FVector Foot = F.Foot(Owner);
        if (!TestTrue(TEXT("A wall is raised before the walker: ") + Error, Release(Foot + FVector(200, 0, 0), 10000)) || Bags.Num() != 1
            || !TestTrue(TEXT("It is kicked at the walker: ") + Error, FAccess::KickBag(*F.Driver, Bags[0], Bags[0].CentreCm - FVector(150, 0, 0), 10000, Error)))
        { return false; }
        bool bCarried = false;
        for (int64 At = 10050; At <= 10600 && !bCarried; At += 50)
        {
            F.Now(At);
            if (!TestTrue(TEXT("The slide advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, At, Error))) { return false; }
            bCarried = Bags.Num() == 1 && Bags[0].SlideCarried.Contains(Walker.Victim.EntityId);
        }
        FVector Velocity;
        double Seconds = 0;
        auto* WalkerMove = Cast<ULDCharacterMovementComponent>(F.Actor(Walker).GetCharacterMovement());
        bGood &= TestTrue(TEXT("The kicked wall runs into the walker and carries it on ahead"), bCarried && WalkerMove
            && WalkerMove->KnockbackLeft(Velocity, Seconds) && FVector::DotProduct(Velocity.GetSafeNormal2D(), FVector(1, 0, 0)) > .9);
        bGood &= TestTrue(TEXT("its slide goes on behind the walker, which it never lets through"), Bags.Num() == 1 && Bags[0].SlideLeftCm > 0.
            && !Bags[0].Ghosts.Contains(TWeakObjectPtr<ALDCharacter>(&F.Actor(Walker))));
        F.Place(Walker, -400, -400);
    }
    {
        FAccess::ClearBags(*F.Driver);
        const FVector Foot = F.Foot(Owner);
        if (!TestTrue(TEXT("Two walls are raised in a row: ") + Error, Release(Foot + FVector(150, 0, 0), 11000) && Release(Foot + FVector(330, 0, 0), 11100))
            || Bags.Num() != 2)
        { return false; }
        const double Before = Bags[1].CentreCm.X;
        if (!TestTrue(TEXT("The near wall is kicked at the far one: ") + Error,
            FAccess::KickBag(*F.Driver, Bags[0], Bags[0].CentreCm - FVector(150, 0, 0), 11200, Error)) || !Slide(11250, 12500))
        { return TestTrue(TEXT("The slide advances: ") + Error, false); }
        const FString Seen = FString::Printf(TEXT(" (near %.0f, far %.0f from %.0f)"), Bags[0].CentreCm.X, Bags[1].CentreCm.X, Before);
        bGood &= TestTrue(TEXT("A kicked wall pushes the wall it runs into on, never through it") + Seen, Bags.Num() == 2
            && Bags[1].CentreCm.X > Before + 100. && Bags[0].CentreCm.X < Bags[1].CentreCm.X - Bags[0].BodyRadiusCm - Bags[1].BodyRadiusCm + 10.);
    }
    for (const bool bSeeThrough : {true, false})
    {
        FAccess::ClearBags(*F.Driver);
        const FVector Foot = F.Foot(Owner);
        AActor* Prop = F.World->SpawnActor<AActor>();
        UBoxComponent* Box = Prop ? NewObject<UBoxComponent>(Prop) : nullptr;
        if (!TestNotNull(TEXT("A prop stands in the lane"), Box)) { return false; }
        Box->SetBoxExtent(FVector(20., 20., 60.));
        Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Box->SetCollisionObjectType(ECC_WorldStatic);
        Box->SetCollisionResponseToAllChannels(ECR_Block);
        if (bSeeThrough) { Box->ComponentTags.Add(TEXT("NoViewBlock")); }
        Prop->SetRootComponent(Box);
        Box->RegisterComponent();
        Prop->SetActorLocation(Foot + FVector(400., 0., 60.));
        const int64 KickAt = bSeeThrough ? 13000 : 15000;
        if (!TestTrue(TEXT("A wall is raised before the prop: ") + Error, Release(Foot + FVector(200, 0, 0), KickAt)) || Bags.Num() != 1
            || !FAccess::KickBag(*F.Driver, Bags[0], Bags[0].CentreCm - FVector(150, 0, 0), KickAt, Error) || !Slide(KickAt + 50, KickAt + 1000))
        { return TestTrue(TEXT("The kick slides: ") + Error, false); }
        const double Ended = Bags[0].CentreCm.X - Foot.X;
        if (bSeeThrough) { bGood &= TestTrue(FString::Printf(TEXT("It slides over see-through clutter (ended %.0f cm out)"), Ended), Ended > 450.); }
        else { bGood &= TestTrue(FString::Printf(TEXT("A solid prop in its way stops it (ended %.0f cm out)"), Ended), Ended < 380.); }
        Prop->Destroy();
    }
    return bGood;
}

// 弹弹乐 on 筑墙: a kicked bouncy wall turns off another standing wall and slides back; a plain one pushes it on for the slide it
// has left. Neither passes through it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryWallBounceTest, "Lockdown.Rules.Combat.Library.WallBounce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryWallBounceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bBouncy : {true, false})
    {
        const FString Kind = bBouncy ? TEXT("bouncy") : TEXT("plain");
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Owner = F.AddBody();
        F.Place(Owner, 0, 0);
        const TCHAR* Host = TEXT("craft_q_ground");
        const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        TArray<FCard> Cards = {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}};
        if (bBouncy) { Cards.Add({TEXT("build_bouncy"), ELDCardTargetKind::Skill, FName(Host)}); }
        FLDCombatActiveTerms Terms;
        FString Error;
        if (!InstallCards(*this, F, Owner, 6, Cards) || !ActiveTerms(*this, F, Host, Terms)
            || !TestTrue(Kind + TEXT(": the wall host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
        { return false; }
        const auto Release = [&](const FVector& Point, int64 NowMs)
        {
            F.Now(NowMs);
            FLDCombatAction Action;
            Action.Kind = ELDCombatActionKind::Ability;
            Action.Source = Source;
            Action.TargetPoint = Point;
            FLDCombatHit Hit = FFixture::Hit(Owner, Owner, 1000);
            Hit.Source = Source;
            Hit.CastLedger = MakeShared<FLDCombatCastLedger>();
            bool bHandled = false;
            return FAccess::Delivery(*F.Driver, F.Body(Owner), Terms.Values, Terms.Target, Action, Hit, NowMs, bHandled, Error);
        };
        TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
        const FVector Foot = F.Foot(Owner);
        // Two walls square to the throw (along Y), 400 cm apart along X; the first is kicked toward the second.
        if (!TestTrue(Kind + TEXT(": the walls are raised: ") + Error, Release(Foot + FVector(300, 0, 0), 1000) && Release(Foot + FVector(700, 0, 0), 1100))
            || !TestEqual(Kind + TEXT(": two walls"), Bags.Num(), 2)) { return false; }
        bGood &= TestEqual(Kind + TEXT(": the wall is bouncy as its skill is"), Bags[0].bBouncy, bBouncy);
        const double Far = Bags[1].CentreCm.X - Bags[1].BodyRadiusCm - Bags[0].BodyRadiusCm;
        if (!TestTrue(Kind + TEXT(": the kick lands: ") + Error, FAccess::KickBag(*F.Driver, Bags[0], Bags[0].CentreCm - FVector(150, 0, 0), 2000, Error)))
        { return false; }
        double Reached = Bags[0].CentreCm.X;
        for (int64 At = 2050; At <= 3500 && Bags.Num() == 2; At += 50)
        {
            F.Now(At);
            if (!TestTrue(Kind + TEXT(": the slide advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, At, Error) && F.Flush(Error))) { return false; }
            Reached = FMath::Max(Reached, Bags[0].CentreCm.X);
        }
        if (!TestEqual(Kind + TEXT(": both walls still stand"), Bags.Num(), 2)) { return false; }
        const double FarNow = Bags[1].CentreCm.X - Bags[1].BodyRadiusCm - Bags[0].BodyRadiusCm;
        const FString Seen = FString::Printf(TEXT(" (reached %.0f, ended %.0f, the other's face %.0f, now %.0f)"), Reached, Bags[0].CentreCm.X, Far, FarNow);
        bGood &= TestTrue(Kind + TEXT(": the kicked wall meets the other and never passes through it") + Seen, Reached > Far - 40. && Reached <= FarNow + 10.);
        if (bBouncy) { bGood &= TestTrue(TEXT("bouncy: it turns off the other wall and slides back") + Seen, Bags[0].CentreCm.X < Reached - 30.); }
        else
        {
            bGood &= TestTrue(TEXT("plain: it pushes the other wall on for the slide it had left") + Seen,
                FarNow > Far + 20. && Bags[1].SlideLeftCm <= 0. && Bags[0].CentreCm.X >= Reached - 1.);
        }
    }
    return bGood;
}

// A kicked wall is a flying thing: with 人肉保龄球 the body it runs into flies on along the slide; with 拿你当球踢 both sides hurt
// and are stunned — the body takes the stun and the impact, the wall stops where it struck and takes the impact itself.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryWallKickAnswersTest, "Lockdown.Rules.Combat.Library.WallKickAnswers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryWallKickAnswersTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const TCHAR* Answer : {TEXT("build_bowling"), TEXT("build_ball_kick")})
    {
        const bool bCrash = FString(Answer) == TEXT("build_ball_kick");
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Owner = F.AddBody(), Enemy = F.AddBody();
        F.Place(Owner, 0, 0);
        F.Place(Enemy, 560, 0);
        const TCHAR* Host = TEXT("craft_q_ground");
        const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        FLDCombatActiveTerms Terms;
        FString Error;
        if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}, {Answer, ELDCardTargetKind::Skill, FName(Host)}})
            || !ActiveTerms(*this, F, Host, Terms)
            || !TestTrue(FString(Answer) + TEXT(": the host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
        { return false; }
        FLDCombatHit Payload;
        if (!TestTrue(FString(Answer) + TEXT(": the release builds: ") + Error,
            FAccess::BuildPayload(*F.Driver, F.Body(Owner), Source, Terms, F.Foot(Owner), Payload, Error))) { return false; }
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = Source;
        Action.TargetPoint = F.Foot(Owner) + FVector(300, 0, 0);
        bool bHandled = false;
        F.Now(1000);
        TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
        if (!TestTrue(FString(Answer) + TEXT(": the wall is raised: ") + Error,
            FAccess::Delivery(*F.Driver, F.Body(Owner), Terms.Values, Terms.Target, Action, Payload, 1000, bHandled, Error)) || Bags.Num() != 1)
        { return false; }
        const int64 Hp = Bags[0].HpP2;
        if (!TestTrue(FString(Answer) + TEXT(": the kick lands: ") + Error, FAccess::KickBag(*F.Driver, Bags[0], Bags[0].CentreCm - FVector(150, 0, 0), 2000, Error)))
        { return false; }
        TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
        Pending.Reset();
        bool bMet = false, bOn = false, bStunned = false;
        for (int64 At = 2050; At <= 2600 && !bMet; At += 50)
        {
            F.Now(At);
            if (!TestTrue(FString(Answer) + TEXT(": the slide advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, At, Error))) { return false; }
            for (const FLDCombatHit& Hit : Pending)
            {
                if (Hit.Target != Enemy) { continue; }
                bMet = true;
                bOn |= Hit.KnockbackCm > 10. && !Hit.bKnockbackPull && FVector::DotProduct(F.Foot(Enemy) - Hit.KnockbackAnchorCm, FVector(1, 0, 0)) > 0.;
                bStunned |= Hit.StunDurationMs > 0;
            }
        }
        bGood &= TestTrue(FString(Answer) + TEXT(": the kicked wall runs into the body"), bMet);
        if (bCrash)
        {
            bGood &= TestTrue(TEXT("ball_kick: the body is stunned"), bStunned);
            bGood &= TestTrue(TEXT("ball_kick: the wall stops where it struck, hurt"), Bags.Num() == 1 && Bags[0].SlideLeftCm <= 0. && Bags[0].HpP2 < Hp);
        }
        else { bGood &= TestTrue(TEXT("bowling: the body flies on along the slide"), bOn); }
    }
    return bGood;
}

// A ground mine lies on the walkable floor under its aimed point, whatever height the aim carried: the request's height is
// the client's and only a hint, so the authority never lays a plate under the floor or over it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryTrapOnFloorTest, "Lockdown.Rules.Combat.Library.TrapOnFloor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryTrapOnFloorTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody();
    F.Place(Owner, 0, 0);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatActiveTerms Terms;
    FLDCombatHit Payload;
    FString Error;
    if (!TestTrue(TEXT("The mine builds: ") + Error, InstallCards(*this, F, Owner, 6, {{TEXT("build_mine"), ELDCardTargetKind::Skill, FName(Host)}})
        && ActiveTerms(*this, F, Host, Terms) && FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)
        && FAccess::BuildPayload(*F.Driver, F.Body(Owner), Source, Terms, F.Foot(Owner), Payload, Error))) { return false; }
    const FVector Foot = F.Foot(Owner);
    FVector Floor;
    if (!TestTrue(TEXT("The Demo world has a floor 3 m from the caster"), LDCreationGround::GroundNear(*F.World, Foot + FVector(300., 0., 0.), Floor)))
    { return false; }
    bool bGood = true;
    for (const double OffsetCm : {-140., 0., 120.})
    {
        FAccess::Ground(*F.Driver).Reset();
        F.Now(1000);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = Source;
        Action.TargetPoint = Floor + FVector(0., 0., OffsetCm);
        Action.Direction = FVector(1., 0., 0.);
        bool bHandled = false;
        if (!TestTrue(TEXT("The mine is placed: ") + Error,
            FAccess::Delivery(*F.Driver, F.Body(Owner), Terms.Values, Terms.Target, Action, Payload, 1000, bHandled, Error))) { return false; }
        const FLDCombatGroundEffect* Laid = FAccess::Ground(*F.Driver).FindByPredicate([](const FLDCombatGroundEffect& Held) { return Held.bTrap; });
        bGood &= TestTrue(FString::Printf(TEXT("Aimed %+.0f cm off the floor (%.1f), the mine lies on it (%.1f)"), OffsetCm, Floor.Z,
            Laid ? Laid->CentreCm.Z : -1.), Laid && FVector::Dist2D(Laid->CentreCm, Floor) < 1. && FMath::Abs(Laid->CentreCm.Z - Floor.Z) < 1.);
    }
    return bGood;
}

// The common-sense build rules at the authority (A-E and the five card-text answers): a locked wall stands at its target's feet,
// square to the lock, and the target still takes the hit; a locked skewer goes on through its target as a seen flight; a locked
// centre pull gathers on its target; 拆迁队 sets off an enemy's wall; its owner's other hit no longer sets off its wall; a wall
// stuck on another body cannot be kicked; 刹不住车 and 隔山打牛 lengthen a kick, 让子弹飞 and 隔山打牛 strike from the slide; a
// ground fan lands three times; a stake beside a creation of its own release stands at its caster.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryCommonSenseBuildsTest, "Lockdown.Rules.Combat.Library.CommonSenseBuilds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryCommonSenseBuildsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    struct FBuild
    {
        FFixture F;
        FLDCombatBodyRef Owner, Enemy;
        FLDCombatSourceRef Source;
        FLDCombatActiveTerms Terms;
        FLDCombatHit Payload;
        FString Error;
    };
    const auto Setup = [this](FBuild& B, const TCHAR* Host, const TArray<const TCHAR*>& Ids, double EnemyX)
    {
        if (!B.F.Init(*this, true)) { return false; }
        B.Owner = B.F.AddBody();
        B.Enemy = B.F.AddBody();
        B.F.Place(B.Owner, 0, 0);
        B.F.Place(B.Enemy, EnemyX, 0);
        B.Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        TArray<FCard> Cards;
        for (const TCHAR* Id : Ids) { Cards.Add({Id, ELDCardTargetKind::Skill, FName(Host)}); }
        return TestTrue(FString(Host) + TEXT(" builds: ") + B.Error, InstallCards(*this, B.F, B.Owner, 6, Cards) && ActiveTerms(*this, B.F, Host, B.Terms)
            && FAccess::Compile(*B.F.Driver, B.F.Body(B.Owner).AttributeProjection, B.Source, B.Terms, B.Error)
            && FAccess::BuildPayload(*B.F.Driver, B.F.Body(B.Owner), B.Source, B.Terms, B.F.Foot(B.Owner), B.Payload, B.Error));
    };
    const auto Raise = [](FBuild& B, const FVector& At, bool& bHandled)
    {
        B.F.Now(1000);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = B.Source;
        Action.TargetPoint = At;
        Action.Direction = (At - B.F.Foot(B.Owner)).GetSafeNormal2D();
        return FAccess::Delivery(*B.F.Driver, B.F.Body(B.Owner), B.Terms.Values, B.Terms.Target, Action, B.Payload, 1000, bHandled, B.Error);
    };
    const auto Locked = [](FBuild& B)
    {
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = B.Source;
        Action.Target.Kind = ELDCombatTargetKind::Unit;
        Action.TargetBody = B.Enemy;
        Action.TargetPoint = B.F.Foot(B.Enemy);
        return FAccess::DeliverPayload(*B.F.Driver, B.F.Actor(B.Owner), B.F.Body(B.Owner), B.Terms, Action, B.Payload, B.Enemy,
            B.F.Foot(B.Enemy), B.F.Foot(B.Owner), 1000, B.Error);
    };
    bool bGood = true;

    // C: a locked wall stands at its target's feet, square to the lock, and carries the locked hit (it blows there when its time
    // runs out or it breaks, as a thrown wall does).
    {
        FBuild B;
        bool bHandled = false;
        if (!Setup(B, TEXT("craft_q_targeted"), {TEXT("build_wall")}, 400)
            || !TestTrue(TEXT("A locked wall is raised: ") + B.Error, Raise(B, B.F.Foot(B.Enemy), bHandled)))
        { return false; }
        const TArray<FLDCombatBag>& Bags = FAccess::Bags(*B.F.Driver);
        bGood &= TestTrue(TEXT("The locked wall stands at its target's feet, square to the lock"), Bags.Num() == 1
            && FVector::Dist2D(Bags[0].CentreCm, B.F.Foot(B.Enemy)) < 1. && FMath::Abs(Bags[0].Along.X) < 1e-3);
        bGood &= TestTrue(TEXT("and carries the locked hit"), Bags.Num() == 1
            && Bags[0].Payload.EffectId == B.Payload.EffectId && Bags[0].Payload.BaseP2 == B.Payload.BaseP2);
        bGood &= TestFalse(TEXT("The wall does not replace the locked hit"), bHandled);
        bGood &= TestTrue(TEXT("and walks out of the wall raised on it"), Bags.Num() == 1
            && Bags[0].Ghosts.Contains(TWeakObjectPtr<ALDCharacter>(&B.F.Actor(B.Enemy))));
    }
    // A ground mine carries the delivery; a locked mine is additional to the locked hit.
    for (const bool bLocked : {false, true})
    {
        FBuild B;
        bool bHandled = false;
        if (!Setup(B, bLocked ? TEXT("craft_q_targeted") : TEXT("craft_q_ground"), {TEXT("build_mine")}, 300)
            || !TestTrue(TEXT("The mine is placed: ") + B.Error, Raise(B, B.F.Foot(B.Enemy), bHandled)))
        { return false; }
        bGood &= TestEqual(TEXT("Only the ground mine handles the delivery"), bHandled, !bLocked);
        bGood &= TestTrue(TEXT("The mine carries the released payload"), FAccess::Ground(*B.F.Driver).ContainsByPredicate(
            [&B](const FLDCombatGroundEffect& Ground) { return Ground.bTrap && Ground.Payload.EffectId == B.Payload.EffectId; }));
        if (bLocked)
        {
            bGood &= TestTrue(TEXT("The locked mine leaves the normal hit available: ") + B.Error,
                !bHandled && Locked(B) && FAccess::PendingHits(*B.F.Driver).ContainsByPredicate(
                    [&B](const FLDCombatHit& Hit) { return Hit.Target == B.Enemy; }));
        }
    }
    // D: a locked skewer strikes its target and goes on through it as its slot's flight, a seen line behind it.
    {
        FBuild B;
        if (!Setup(B, TEXT("craft_q_targeted"), {TEXT("build_skewer")}, 300) || !TestTrue(TEXT("The locked skewer releases: ") + B.Error, Locked(B)))
        { return false; }
        const TArray<FLDCombatProjectile>& Flights = FAccess::Projectiles(*B.F.Driver);
        bGood &= TestTrue(TEXT("The locked target takes the hit"), FAccess::PendingHits(*B.F.Driver).ContainsByPredicate(
            [&B](const FLDCombatHit& Hit) { return Hit.Target == B.Enemy; }));
        bGood &= TestTrue(TEXT("and the skewer flies on from it, away from the caster, past it already"), Flights.Num() == 1
            && FVector::Dist2D(Flights[0].OriginCm, B.F.Foot(B.Enemy)) < 1. && Flights[0].Direction.Equals(FVector(1, 0, 0), 1e-3)
            && Flights[0].Struck.Contains(B.Enemy.Victim.EntityId) && Flights[0].RangeCm > 0. && Flights[0].PierceScaleBp > 0);
    }
    // A: a locked centre pull gathers on its target's feet.
    {
        FBuild B;
        if (!Setup(B, TEXT("craft_q_targeted"), {TEXT("build_gravity")}, 300) || !TestTrue(TEXT("The locked pull releases: ") + B.Error, Locked(B)))
        { return false; }
        const FLDCombatHit* Pull = FAccess::PendingHits(*B.F.Driver).FindByPredicate([&B](const FLDCombatHit& Hit) { return Hit.Target == B.Enemy; });
        bGood &= TestTrue(TEXT("The locked pull gathers on its target"), Pull && Pull->bKnockbackFromAnchor
            && FVector::Dist2D(Pull->KnockbackAnchorCm, B.F.Foot(B.Enemy)) < 1.);
    }
    // Card texts: 拆迁队 sets off an enemy's wall at once; the owner's other damaging hit leaves its own wall standing; a wall
    // stuck on another body is no longer its owner's to kick.
    {
        FBuild B;
        bool bHandled = false;
        if (!Setup(B, TEXT("craft_q_ground"), {TEXT("build_wall")}, 400) || !Raise(B, B.F.Foot(B.Owner) + FVector(300, 0, 0), bHandled))
        { return TestTrue(TEXT("A wall is raised: ") + B.Error, false); }
        TArray<FLDCombatBag>& Bags = FAccess::Bags(*B.F.Driver);
        FLDCombatHit Own = B.Payload;
        Own.HitId = FGuid::NewGuid();
        Own.EffectId = FGuid::NewGuid();
        Own.BaseP2 = 5000;
        FAccess::HitBags(*B.F.Driver, Bags[0].CentreCm, 100, Own, 1100);
        bGood &= TestTrue(TEXT("The owner's other hit leaves its wall standing"), Bags.Num() == 1 && Bags[0].HpP2 > 0);
        FLDCombatHit Wreck = FFixture::Hit(B.Enemy, B.Owner, 100);
        Wreck.EffectId = FGuid::NewGuid();
        Wreck.DemolishBp = 10000;
        FAccess::HitBags(*B.F.Driver, Bags[0].CentreCm, 100, Wreck, 1200);
        bGood &= TestTrue(TEXT("拆迁队 sets off an enemy's wall with the demolisher's payload"), Bags.Num() == 1
            && Bags[0].HpP2 <= 0 && Bags[0].Payload.EffectId == Wreck.EffectId);
        Bags[0].HpP2 = 10000;
        Bags[0].Payload = B.Payload;
        FVector Near;
        bGood &= TestTrue(TEXT("The owner kicks its own wall"), FAccess::OwnBagNearest(*B.F.Driver, B.Owner.Victim.EntityId, Bags[0].ObservedKey,
            B.F.Foot(B.Owner), Near));
        Bags[0].Payload.CastLedger->AttachTo = B.Enemy;
        bGood &= TestFalse(TEXT("but not once it is stuck on another body"), FAccess::OwnBagNearest(*B.F.Driver, B.Owner.Victim.EntityId,
            Bags[0].ObservedKey, B.F.Foot(B.Owner), Near));
    }
    // B: 刹不住车 and 隔山打牛 lengthen the kick; 让子弹飞 and 隔山打牛 strike from the slide on the body it runs into.
    {
        FBuild Plain, Long;
        bool bHandled = false;
        if (!Setup(Plain, TEXT("craft_q_ground"), {TEXT("build_wall")}, 900) || !Raise(Plain, Plain.F.Foot(Plain.Owner) + FVector(300, 0, 0), bHandled)
            || !Setup(Long, TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_skid"), TEXT("build_ap_push"), TEXT("build_let_fly")}, 560))
        { return TestTrue(TEXT("The kicked walls are raised: ") + Plain.Error + Long.Error, false); }
        // 隔山打牛's impact is a share of skill power.
        Long.F.Body(Long.Owner).AttributeProjection.Final.APP2 = 10000;
        if (!FAccess::BuildPayload(*Long.F.Driver, Long.F.Body(Long.Owner), Long.Source, Long.Terms, Long.F.Foot(Long.Owner), Long.Payload, Long.Error)
            || !Raise(Long, Long.F.Foot(Long.Owner) + FVector(300, 0, 0), bHandled))
        { return TestTrue(TEXT("The long wall is raised: ") + Long.Error, false); }
        FLDCombatBag& PlainWall = FAccess::Bags(*Plain.F.Driver)[0];
        FLDCombatBag& LongWall = FAccess::Bags(*Long.F.Driver)[0];
        if (!FAccess::KickBag(*Plain.F.Driver, PlainWall, PlainWall.CentreCm - FVector(150, 0, 0), 2000, Plain.Error)
            || !FAccess::KickBag(*Long.F.Driver, LongWall, LongWall.CentreCm - FVector(150, 0, 0), 2000, Long.Error))
        { return TestTrue(TEXT("The kicks land: ") + Plain.Error + Long.Error, false); }
        bGood &= TestTrue(TEXT("刹不住车 and 隔山打牛 send the wall farther"), LongWall.SlideLeftCm >= PlainWall.SlideLeftCm + 199.);
        TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*Long.F.Driver);
        Pending.Reset();
        bool bFlown = false, bImpact = false;
        for (int64 At = 2050; At <= 3000 && !(bFlown && bImpact); At += 50)
        {
            Long.F.Now(At);
            if (!TestTrue(TEXT("The slide advances: ") + Long.Error, FAccess::AdvanceLibrary(*Long.F.Driver, At, Long.Error))) { return false; }
            for (const FLDCombatHit& Hit : Pending)
            {
                if (Hit.Target != Long.Enemy) { continue; }
                bFlown |= Hit.FlightDistanceCm > 0.;
                bImpact |= Hit.bAddedDamage && Hit.BaseP2 > 0;
            }
        }
        bGood &= TestTrue(TEXT("让子弹飞: the slide strikes as far as it has flown"), bFlown);
        bGood &= TestTrue(TEXT("隔山打牛: the body the slide runs into takes the impact"), bImpact);
    }
    // D: a ground fan lands at the aim and turned half its angle each way round the caster.
    {
        FLDDemoEffectDefinition Fan;
        Fan.Opcode = uint16(ELDDemoEffectOp::ProjectileFan);
        Fan.Count = 3;
        Fan.AngleDegrees = {30, 1};
        TArray<FVector> Spots;
        FAccess::GroundFanSpots(FVector::ZeroVector, FVector(400, 0, 0), &Fan, Spots);
        const FVector Side = FVector(400, 0, 0).RotateAngleAxis(15., FVector::UpVector);
        bGood &= TestTrue(TEXT("A ground fan lands three times: the aim first, then 15° each way"), Spots.Num() == 3
            && Spots[0].Equals(FVector(400, 0, 0), .01) && (Spots[1].Equals(Side, .01) || Spots[2].Equals(Side, .01))
            && FMath::IsNearlyEqual(FMath::Abs(Spots[1].Y), FMath::Abs(Spots[2].Y), .01) && Spots[1].Y * Spots[2].Y < 0.);
        // 天女散花 opens with the throw (LDGroundFan): 75° of a 650 reach spreads 18° point-blank, its whole 75° at full
        // reach and linearly between; a fan narrower than 18° never widens.
        Fan.AngleDegrees = {75, 1};
        const auto HalfSpread = [&](double ThrowCm)
        {
            FAccess::GroundFanSpots(FVector::ZeroVector, FVector(ThrowCm, 0, 0), &Fan, Spots, 650.);
            return Spots.Num() == 3 ? FMath::RadiansToDegrees(FMath::Abs(FMath::Atan2(Spots[1].Y, Spots[1].X))) : -1.;
        };
        bGood &= TestTrue(TEXT("A full-reach ground fan opens its whole angle"), FMath::IsNearlyEqual(HalfSpread(650.), 37.5, .01)
            && Spots[0].Equals(FVector(650, 0, 0), .01));
        bGood &= TestTrue(TEXT("A ground fan past its reach stays at its whole angle"), FMath::IsNearlyEqual(HalfSpread(900.), 37.5, .01));
        bGood &= TestTrue(TEXT("A half-reach ground fan opens halfway from 18°"), FMath::IsNearlyEqual(HalfSpread(325.), (18. + 75.) * .25, .01));
        bGood &= TestTrue(TEXT("A point-blank ground fan stays tight"), FMath::IsNearlyEqual(HalfSpread(1.), (18. + 57. / 650.) * .5, .01));
        bGood &= TestTrue(TEXT("The shared spread: 18° near, the whole angle far, a narrow fan kept"),
            FMath::IsNearlyEqual(LDGroundFan::SpreadDegrees(75., 0., 650.), 18., 1e-6)
            && FMath::IsNearlyEqual(LDGroundFan::SpreadDegrees(75., 650., 650.), 75., 1e-6)
            && FMath::IsNearlyEqual(LDGroundFan::SpreadDegrees(12., 0., 650.), 12., 1e-6)
            && FMath::IsNearlyEqual(LDGroundFan::SpreadDegrees(75., 100., 0.), 75., 1e-6));
    }
    // Card texts: a stake beside a wall of its own release stands at its caster, so the line runs from the caster to the wall.
    {
        FBuild B;
        if (!Setup(B, TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_gang")}, 900)) { return false; }
        const FVector Point = B.F.Foot(B.Owner) + FVector(300, 0, 0);
        if (!TestTrue(TEXT("The release leaves its stake: ") + B.Error,
            FAccess::ReleaseTerms(*B.F.Driver, B.F.Body(B.Owner), B.Source, B.Terms, B.F.Foot(B.Owner), Point, B.Error)))
        { return false; }
        const FLDCombatBag* Stake = FAccess::Bags(*B.F.Driver).FindByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; });
        bGood &= TestTrue(TEXT("The stake stands at its caster"), Stake && FVector::Dist2D(Stake->CentreCm, B.F.Foot(B.Owner)) < 1.);
    }
    // The stake's aim preview reads the owner's entry view (FLDCombatEntryView::StakeRadiusCm, bStakeAtFeet): the post it shows is
    // the body of the stake the release places, on the aim point of a lone ground stake and at the caster's foot beside a wall
    // (the block above places that one); a lone stake's line runs back to its owner.
    {
        const auto ViewOf = [](FBuild& B, const TCHAR* Host)
        {
            FLDCombatEntityRecord& Record = FAccess::Records(*B.F.Driver).FindChecked(B.Owner.Victim.EntityId);
            Record.Projection = B.F.Body(B.Owner).AttributeProjection;
            Record.Build.Actives.Reset();
            Record.Build.Actives.Add({FName(Host), ELDCombatEntry::Q});
            TrackOf(B.F, B.Owner, Host, 0);
            return FAccess::EntryView(*B.F.Driver, Record, &B.F.Body(B.Owner), ELDCombatEntry::Q, 1000);
        };
        const auto PlacedStake = [](FBuild& B) { return FAccess::Bags(*B.F.Driver).FindByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; }); };
        FBuild Lone, Beside;
        if (!Setup(Lone, TEXT("craft_q_ground"), {TEXT("build_gang")}, 900) || !Setup(Beside, TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_gang")}, 900))
        { return false; }
        const FLDCombatEntryView LoneView = ViewOf(Lone, TEXT("craft_q_ground"));
        const FLDCombatEntryView BesideView = ViewOf(Beside, TEXT("craft_q_ground"));
        bGood &= TestTrue(TEXT("A stake skill's entry view names its post: a lone ground stake on the aim point, one beside a wall at the feet"),
            LoneView.StakeRadiusCm > 0 && BesideView.StakeRadiusCm == LoneView.StakeRadiusCm && !LoneView.bStakeAtFeet && BesideView.bStakeAtFeet);
        const FVector Point = Lone.F.Foot(Lone.Owner) + FVector(300, 0, 0);
        if (!TestTrue(TEXT("The lone ground release leaves its stake: ") + Lone.Error,
            FAccess::ReleaseTerms(*Lone.F.Driver, Lone.F.Body(Lone.Owner), Lone.Source, Lone.Terms, Lone.F.Foot(Lone.Owner), Point, Lone.Error)))
        { return false; }
        const FLDCombatBag* Post = PlacedStake(Lone);
        bGood &= TestTrue(TEXT("where its preview stands it, with the post's body"), Post && FVector::Dist2D(Post->CentreCm, Point) < 1.
            && FMath::Abs(Post->BodyRadiusCm - double(LoneView.StakeRadiusCm)) < 1.);
        // Its release's ledger carries the link_line route, as ReleaseAbility records it.
        if (const FLDDemoEffectDefinition* Line = FindEffect(Lone.Terms.Values, ELDDemoEffectOp::LinkLine); Line && Post && Post->Payload.CastLedger)
        { Post->Payload.CastLedger->Routes.Add(*Line); }
        TArray<FLDCombatLinkSegment> Links;
        FAccess::LinkSegments(*Lone.F.Driver, Links);
        bGood &= TestTrue(TEXT("and its one line runs back to its owner"), Post && Links.Num() == 1 && Links[0].A.Equals(Post->CentreCm, 1.)
            && FVector::Dist2D(Links[0].B, Lone.F.Foot(Lone.Owner)) < 1.);
    }
    // 站远点照样抽你 on a self skill takes its caster's own dash and recoil 30% farther at their speed, then 60% faster; 助跑
    // hurries a recoil as it hurries a dash.
    {
        const auto Move = [&](const TArray<const TCHAR*>& Ids, ELDDemoEffectOp Op, double& OutCm, int64& OutMs)
        {
            FBuild B;
            if (!Setup(B, TEXT("craft_q_self"), Ids, 400)) { return false; }
            const FLDDemoEffectDefinition* Effect = FindEffect(B.Terms.Values, Op);
            if (!TestTrue(TEXT("The self skill moves its caster"), Effect && Effect->DistanceCm.Denominator > 0 && Effect->DurationMs > 0)) { return false; }
            OutCm = double(Effect->DistanceCm.Numerator) / Effect->DistanceCm.Denominator;
            OutMs = Effect->DurationMs;
            return true;
        };
        double DashCm = 0, FarDashCm = 0, RecoilCm = 0, FarRecoilCm = 0, HurriedCm = 0;
        int64 DashMs = 0, FarDashMs = 0, RecoilMs = 0, FarRecoilMs = 0, HurriedMs = 0;
        if (!Move({TEXT("build_bolt")}, ELDDemoEffectOp::Dash, DashCm, DashMs)
            || !Move({TEXT("build_bolt"), TEXT("card_long_reach")}, ELDDemoEffectOp::Dash, FarDashCm, FarDashMs)
            || !Move({TEXT("build_recoil")}, ELDDemoEffectOp::DashBack, RecoilCm, RecoilMs)
            || !Move({TEXT("build_recoil"), TEXT("card_long_reach")}, ELDDemoEffectOp::DashBack, FarRecoilCm, FarRecoilMs)
            || !Move({TEXT("build_recoil"), TEXT("build_run_hit")}, ELDDemoEffectOp::DashBack, HurriedCm, HurriedMs))
        { return false; }
        bGood &= TestTrue(TEXT("站远点照样抽你: the self dash goes 30% farther and 60% faster"),
            FMath::IsNearlyEqual(FarDashCm, DashCm * 1.3, .5) && FMath::Abs(double(FarDashMs) - double(DashMs) * 1.3 / 1.6) <= 1.);
        bGood &= TestTrue(TEXT("站远点照样抽你: so does the recoil"),
            FMath::IsNearlyEqual(FarRecoilCm, RecoilCm * 1.3, .5) && FMath::Abs(double(FarRecoilMs) - double(RecoilMs) * 1.3 / 1.6) <= 1.);
        bGood &= TestTrue(TEXT("助跑: the recoil covers the same distance in less time"),
            FMath::IsNearlyEqual(HurriedCm, RecoilCm, .01) && HurriedMs < RecoilMs);
    }
    return bGood;
}

// The 13 wall / tape / push / element / creation cards in combination: each case states what the card text implies and checks
// the authority does it. Cases tagged OBSERVE have no settled rule; they only record what happens.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryComboMatrixTest, "Lockdown.Rules.Combat.Library.ComboMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryComboMatrixTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    struct FCombo
    {
        FFixture F;
        FLDCombatBodyRef Owner, Enemy;
        FLDCombatSourceRef Source;
        FLDCombatActiveTerms Terms;
        FLDCombatHit Payload;
        FString Error;
    };
    const TCHAR* Host = TEXT("craft_q_ground");
    const auto Setup = [this, Host](FCombo& C, const TArray<const TCHAR*>& Ids, double EnemyX, double EnemyY = 0.)
    {
        if (!C.F.Init(*this, true)) { C.Error = TEXT("the fixture"); return false; }
        C.Owner = C.F.AddBody();
        C.Enemy = C.F.AddBody();
        C.F.Place(C.Owner, 0, 0);
        C.F.Place(C.Enemy, EnemyX, EnemyY);
        C.Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        TArray<FCard> Cards;
        for (const TCHAR* Id : Ids) { Cards.Add({Id, ELDCardTargetKind::Skill, FName(Host)}); }
        if (!InstallCards(*this, C.F, C.Owner, 6, Cards) || !ActiveTerms(*this, C.F, Host, C.Terms)
            || !FAccess::Compile(*C.F.Driver, C.F.Body(C.Owner).AttributeProjection, C.Source, C.Terms, C.Error)
            || !FAccess::BuildPayload(*C.F.Driver, C.F.Body(C.Owner), C.Source, C.Terms, C.F.Foot(C.Owner), C.Payload, C.Error))
        { C.Error = TEXT("install/compile: ") + C.Error; return false; }
        // As a release does: every carrier settles from the release's payload (QueueDerived), and the re-routing atoms
        // (gift, unpack, gang…) sit on its ledger.
        if (C.Payload.CastLedger.IsValid())
        {
            FLDCombatHit Inherited = C.Payload;
            Inherited.CastLedger.Reset();
            C.Payload.CastLedger->SourcePayload = MakeShared<const FLDCombatHit>(MoveTemp(Inherited));
            for (const FLDDemoEffectDefinition& Effect : C.Terms.Values.Effects)
            {
                switch (Effect.GetOp())
                {
                case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
                case ELDDemoEffectOp::ShareYield: case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab: case ELDDemoEffectOp::BlinkBack:
                    C.Payload.CastLedger->Routes.Add(Effect);
                    break;
                default:
                    break;
                }
            }
        }
        return true;
    };
    const auto Raise = [](FCombo& C, const FVector& Offset, int64 NowMs)
    {
        C.F.Now(NowMs);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = C.Source;
        Action.TargetPoint = C.F.Foot(C.Owner) + Offset;
        bool bHandled = false;
        return FAccess::Delivery(*C.F.Driver, C.F.Body(C.Owner), C.Terms.Values, C.Terms.Target, Action, C.Payload, NowMs, bHandled, C.Error);
    };
    const auto WallOf = [](FCombo& C) -> FLDCombatBag*
    { return FAccess::Bags(*C.F.Driver).FindByPredicate([](const FLDCombatBag& Bag) { return !Bag.bStake && Bag.HalfLengthCm > 0; }); };
    const auto Advance = [](FCombo& C, int64 From, int64 To)
    {
        for (int64 At = From; At <= To; At += 50)
        {
            C.F.Now(At);
            // The authority step's order: mechanics (zone_attach follows its rider) before the library (slides, tapes, routes).
            if (!FAccess::AdvanceMechanics(*C.F.Driver, At, C.Error) || !FAccess::AdvanceLibrary(*C.F.Driver, At, C.Error)) { return false; }
        }
        return true;
    };
    const auto OnEnemy = [](FCombo& C)
    { return FAccess::PendingHits(*C.F.Driver).FilterByPredicate([&C](const FLDCombatHit& Hit) { return Hit.Target == C.Enemy; }); };
    // Another release of the same owner (rule: own hits on own creations), struck at Centre.
    const auto OwnHit = [](FCombo& C, const FVector& Centre, double RadiusCm, int64 NowMs)
    {
        FLDCombatHit Own = C.Payload;
        Own.HitId = FGuid::NewGuid();
        Own.EffectId = FGuid::NewGuid();
        C.F.Now(NowMs);
        FAccess::HitBags(*C.F.Driver, Centre, RadiusCm, Own, NowMs);
    };
    bool bGood = true;
    const auto Report = [this, &bGood](const TCHAR* Name, bool bPass, const FString& Detail, bool bObserve = false)
    {
        UE_LOG(LogTemp, Display, TEXT("LD_COMBO_CASE %s %s %s"), bObserve ? TEXT("OBSERVE") : bPass ? TEXT("PASS") : TEXT("FAIL"), Name, *Detail);
        if (!bObserve) { bGood &= TestTrue(FString(Name) + TEXT(": ") + Detail, bPass); }
    };
    double PlainHalf = 0.;

    // 1. 筑墙+烈焰, kicked into an enemy: the wall carries the release's fire onto whom it runs into.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_blaze")}, 560) || !Raise(C, FVector(300, 0, 0), 1000) || !WallOf(C))
        { Report(TEXT("wall+blaze kicked into enemy"), false, TEXT("setup: ") + C.Error); }
        else
        {
            PlainHalf = WallOf(C)->HalfLengthCm;
            FLDCombatBag& Wall = *WallOf(C);
            const bool bKick = FAccess::KickBag(*C.F.Driver, Wall, Wall.CentreCm - FVector(150, 0, 0), 2000, C.Error) && Advance(C, 2050, 2600);
            const TArray<FLDCombatHit> Hits = OnEnemy(C);
            const bool bFire = Hits.ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.BurnStacks > 0 || Hit.CardBurnStacks > 0; });
            Report(TEXT("wall+blaze kicked into enemy"), bKick && bFire, FString::Printf(TEXT("hits=%d burning=%d %s"), Hits.Num(), bFire, *C.Error));
        }
    }
    // 2. 筑墙+泼水, kicked into an enemy: it wets whom it runs into; 3. and 泼水's larger area lengthens the wall.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_soak")}, 560) || !Raise(C, FVector(300, 0, 0), 1000) || !WallOf(C))
        { Report(TEXT("wall+soak kicked into enemy"), false, TEXT("setup: ") + C.Error); }
        else
        {
            const double Half = WallOf(C)->HalfLengthCm;
            Report(TEXT("wall+soak is longer (area 1.15)"), PlainHalf > 0. && Half > PlainHalf * 1.05,
                FString::Printf(TEXT("half=%.0f plain=%.0f"), Half, PlainHalf));
            FLDCombatBag& Wall = *WallOf(C);
            const bool bKick = FAccess::KickBag(*C.F.Driver, Wall, Wall.CentreCm - FVector(150, 0, 0), 2000, C.Error) && Advance(C, 2050, 2600);
            const TArray<FLDCombatHit> Hits = OnEnemy(C);
            const bool bWet = Hits.ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.CarriesElement(ELDCombatElement::Water); });
            Report(TEXT("wall+soak kicked into enemy"), bKick && bWet, FString::Printf(TEXT("hits=%d wet=%d %s"), Hits.Num(), bWet, *C.Error));
        }
    }
    // 4. 筑墙+拿你当球踢+拆开还有: a wall worn out by its crash ends, and its end releases the effect again on the bodies around.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_ball_kick"), TEXT("build_unpack")}, 560) || !Raise(C, FVector(300, 0, 0), 1000) || !WallOf(C))
        { Report(TEXT("ball_kick breaks the wall, unpack bursts"), false, TEXT("setup: ") + C.Error); }
        else
        {
            FLDCombatBag& Wall = *WallOf(C);
            Wall.HpP2 = 1;
            const bool bKick = FAccess::KickBag(*C.F.Driver, Wall, Wall.CentreCm - FVector(150, 0, 0), 2000, C.Error) && Advance(C, 2050, 2600);
            FAccess::PendingHits(*C.F.Driver).Reset();
            C.F.Now(2650);
            const bool bEnd = bKick && FAccess::AdvanceBags(*C.F.Driver, 2650, C.Error);
            const bool bGone = !WallOf(C);
            const bool bBurst = OnEnemy(C).ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.bDerived; });
            Report(TEXT("ball_kick breaks the wall, unpack bursts"), bEnd && bGone && bBurst,
                FString::Printf(TEXT("wall_gone=%d burst_on_enemy=%d %s"), bGone, bBurst, *C.Error));
        }
    }
    // 5. 筑墙+重击+拿你当球踢: the owner's next push slides its wall into the enemy, who is stunned; the wall stops there.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_heavy"), TEXT("build_ball_kick")}, 520) || !Raise(C, FVector(300, 0, 0), 1000) || !WallOf(C))
        { Report(TEXT("heavy slides own wall into enemy, ball_kick"), false, TEXT("setup: ") + C.Error); }
        else
        {
            const FVector Raised = WallOf(C)->CentreCm;
            FAccess::PendingHits(*C.F.Driver).Reset();
            OwnHit(C, Raised - FVector(100, 0, 0), 150, 2000);
            const bool bSlid = WallOf(C) && WallOf(C)->SlideLeftCm > 0;
            const bool bRan = Advance(C, 2050, 2600);
            const FLDCombatBag* Wall = WallOf(C);
            const bool bStun = OnEnemy(C).ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.StunDurationMs > 0; });
            const bool bStopped = Wall && Wall->SlideLeftCm <= 0 && FVector::Dist2D(Wall->CentreCm, Raised) < 250.;
            Report(TEXT("heavy slides own wall into enemy, ball_kick"), bSlid && bRan && bStun && bStopped,
                FString::Printf(TEXT("slid=%d stun=%d stopped=%d moved=%.0f %s"), bSlid, bStun, bStopped,
                    Wall ? FVector::Dist2D(Wall->CentreCm, Raised) : -1., *C.Error));
        }
    }
    // 6. 筑墙+拆迁队: the owner's next hit on its sliding wall sets it off at once.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_demolish")}, 1500) || !Raise(C, FVector(300, 0, 0), 1000) || !WallOf(C))
        { Report(TEXT("demolish sets off own sliding wall"), false, TEXT("setup: ") + C.Error); }
        else
        {
            FLDCombatBag& Wall = *WallOf(C);
            const bool bKick = FAccess::KickBag(*C.F.Driver, Wall, Wall.CentreCm - FVector(150, 0, 0), 2000, C.Error) && Advance(C, 2050, 2100);
            const bool bSliding = WallOf(C) && WallOf(C)->SlideLeftCm > 0;
            if (WallOf(C)) { OwnHit(C, WallOf(C)->CentreCm, 100, 2120); }
            const bool bOff = WallOf(C) && WallOf(C)->HpP2 <= 0;
            Report(TEXT("demolish sets off own sliding wall"), bKick && bSliding && bOff,
                FString::Printf(TEXT("sliding=%d set_off=%d %s"), bSliding, bOff, *C.Error));
        }
    }
    // 7. 筑墙+送你个礼物: the wall sticks to the first body touching it and rides beside it; 8. kicking it then (OBSERVE);
    // 9. with 拆迁队, the owner's next hit sets the riding wall off.
    for (const bool bDemolish : {false, true})
    {
        FCombo C;
        TArray<const TCHAR*> Ids = {TEXT("build_wall"), TEXT("build_gift")};
        if (bDemolish) { Ids.Add(TEXT("build_demolish")); }
        const TCHAR* Name = bDemolish ? TEXT("demolish sets off a gift wall riding an enemy") : TEXT("gift wall rides the enemy touching it");
        if (!Setup(C, Ids, 900) || !Raise(C, FVector(300, 0, 0), 1000) || !WallOf(C)) { Report(Name, false, TEXT("setup: ") + C.Error); continue; }
        const double Touch = WallOf(C)->BodyRadiusCm + C.F.Actor(C.Enemy).GetCapsuleComponent()->GetScaledCapsuleRadius();
        const FVector Wall0 = WallOf(C)->CentreCm;
        C.F.Place(C.Enemy, Wall0.X - C.F.Foot(C.Owner).X + Touch, 0);
        bool bRan = Advance(C, 1100, 1300);
        const FGuid Rider = C.Payload.CastLedger.IsValid() ? C.Payload.CastLedger->AttachTo.Victim.EntityId : FGuid();
        C.F.Place(C.Enemy, Wall0.X - C.F.Foot(C.Owner).X + Touch + 300, 300);
        bRan &= Advance(C, 1350, 1500);
        const FLDCombatBag* Wall = WallOf(C);
        const bool bRides = Rider == C.Enemy.Victim.EntityId && Wall && FAccess::BagGap(*Wall, C.F.Foot(C.Enemy)) < Touch + 5.;
        if (!bDemolish)
        {
            Report(Name, bRan && bRides, FString::Printf(TEXT("attached=%d gap=%.0f %s"), Rider == C.Enemy.Victim.EntityId,
                Wall ? FAccess::BagGap(*Wall, C.F.Foot(C.Enemy)) : -1., *C.Error));
            if (Wall)
            {
                FAccess::PendingHits(*C.F.Driver).Reset();
                FLDCombatBag& Riding = *WallOf(C);
                const FVector Before = Riding.CentreCm;
                FAccess::KickBag(*C.F.Driver, Riding, Riding.CentreCm - FVector(150, 0, 0), 1600, C.Error);
                Advance(C, 1650, 2200);
                const int32 Hits = OnEnemy(C).Num();
                Report(TEXT("kicking a gift wall riding an enemy"), true, FString::Printf(TEXT("wall moved %.0f, still beside rider gap=%.0f, hits on rider=%d"),
                    WallOf(C) ? FVector::Dist2D(WallOf(C)->CentreCm, Before) : -1., WallOf(C) ? FAccess::BagGap(*WallOf(C), C.F.Foot(C.Enemy)) : -1., Hits), true);
            }
        }
        else
        {
            if (Wall) { OwnHit(C, FAccess::BagPoint(*Wall, C.F.Foot(C.Enemy)), 80, 1600); }
            const bool bOff = WallOf(C) && WallOf(C)->HpP2 <= 0;
            Report(Name, bRan && bRides && bOff, FString::Printf(TEXT("rides=%d set_off=%d %s"), bRides, bOff, *C.Error));
        }
    }
    // 10. 筑墙+拉帮结派+重击: the owner's push leaves its own stake where it stands, and its lines with it. (Mechanics phase 0,
    // bug 10, PO-approved 2026-12-20: the owner's own hits, chains and pushes neither set off nor move its stake; this case
    // used to expect the push to slide it.)
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_gang"), TEXT("build_heavy")}, 1500, 600) || !Raise(C, FVector(300, 0, 0), 1000))
        { Report(TEXT("pushed stake keeps its lines"), false, TEXT("setup: ") + C.Error); }
        else
        {
            // The release's stake stands on its ground point (ReleaseMechanics); here a later release's stake 400 cm off the
            // wall, which is how a stake links to a wall of an earlier release (a release's own stake and wall share a point).
            if (const FLDDemoEffectDefinition* Line = FindEffect(C.Terms.Values, ELDDemoEffectOp::LinkLine))
            {
                TSharedPtr<FLDCombatCastLedger> Later = MakeShared<FLDCombatCastLedger>(*C.Payload.CastLedger);
                FAccess::PlaceStake(*C.F.Driver, C.F.Body(C.Owner), C.Source, *Line, C.F.Foot(C.Owner) + FVector(300, 400, 0), Later, 1500, C.Error);
            }
            const FLDCombatBag* Stake = FAccess::Bags(*C.F.Driver).FindByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; });
            TArray<FLDCombatLinkSegment> Before;
            FAccess::LinkSegments(*C.F.Driver, Before);
            UE_LOG(LogTemp, Display, TEXT("LD_COMBO_CASE OBSERVE stake links before the push: %d"), Before.Num());
            if (!Stake) { Report(TEXT("pushed stake keeps its lines"), false, TEXT("no stake")); }
            else
            {
                const FVector Placed = Stake->CentreCm;
                OwnHit(C, Placed - FVector(0, -100, 0), 90, 2000);
                const bool bRan = Advance(C, 2050, 2600);
                Stake = FAccess::Bags(*C.F.Driver).FindByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; });
                TArray<FLDCombatLinkSegment> Links;
                FAccess::LinkSegments(*C.F.Driver, Links);
                const bool bStays = Stake && FVector::Dist2D(Stake->CentreCm, Placed) < 1.;
                const bool bFollows = Stake && !Links.IsEmpty() && Links.ContainsByPredicate([Stake](const FLDCombatLinkSegment& Link)
                { return FVector::Dist2D(Link.A, Stake->CentreCm) < 1. || FVector::Dist2D(Link.B, Stake->CentreCm) < 1.; });
                Report(TEXT("pushed stake keeps its lines"), bRan && bStays && bFollows,
                    FString::Printf(TEXT("stake_moved=%.0f links=%d follow=%d %s"), Stake ? FVector::Dist2D(Stake->CentreCm, Placed) : -1., Links.Num(),
                        bFollows, *C.Error));
            }
        }
    }
    // 11. 警戒封条+重击: an enemy crossing the tape takes the release's hit, its push included.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_tape"), TEXT("build_heavy")}, 600)) { Report(TEXT("tape trip carries heavy's push"), false, TEXT("setup: ") + C.Error); }
        else
        {
            FLDCombatTape& Line = FAccess::Tapes(*C.F.Driver).AddDefaulted_GetRef();
            Line.EffectId = C.Payload.EffectId;
            Line.SourceBody = C.Owner;
            Line.SourceEntity = Line.CreditOwner = C.Owner.Victim.EntityId;
            Line.Source = C.Source;
            Line.CastLedger = C.Payload.CastLedger;
            Line.A = C.F.Foot(C.Enemy) + FVector(-250, 300, 0);
            Line.B = C.F.Foot(C.Enemy) + FVector(250, 300, 0);
            Line.EndMs = 10000;
            Line.StunMs = 400;
            Line.SlowBp = 3000;
            Line.SlowMs = 1500;
            bool bRan = Advance(C, 1000, 1000);
            C.F.Place(C.Enemy, 600, 600);
            bRan &= Advance(C, 1100, 1100);
            const bool bPush = OnEnemy(C).ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.KnockbackCm > 0.; });
            const bool bStun = !C.F.Body(C.Enemy).Stuns.IsEmpty() || OnEnemy(C).ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.StunDurationMs > 0; });
            Report(TEXT("tape trip carries heavy's push"), bRan && bPush && bStun, FString::Printf(TEXT("push=%d stun=%d %s"), bPush, bStun, *C.Error));
        }
    }
    // 12. 筑墙+弹弹乐+重击: the owner's push slides its bouncy wall into another standing wall and it bounces back.
    {
        FCombo C;
        if (!Setup(C, {TEXT("build_wall"), TEXT("build_bouncy"), TEXT("build_heavy")}, 1500, 900) || !Raise(C, FVector(300, 0, 0), 1000)
            || !Raise(C, FVector(450, 0, 0), 1100) || FAccess::Bags(*C.F.Driver).Num() < 2)
        { Report(TEXT("heavy slides bouncy wall off another wall"), false, TEXT("setup: ") + C.Error); }
        else
        {
            FLDCombatBag& First = FAccess::Bags(*C.F.Driver)[0];
            const FVector Raised = First.CentreCm;
            OwnHit(C, Raised - FVector(100, 0, 0), 120, 2000);
            double Reached = Raised.X;
            bool bRan = true;
            for (int64 At = 2050; At <= 3000 && bRan; At += 50)
            {
                bRan = Advance(C, At, At);
                Reached = FMath::Max(Reached, FAccess::Bags(*C.F.Driver)[0].CentreCm.X);
            }
            const double End = FAccess::Bags(*C.F.Driver)[0].CentreCm.X;
            Report(TEXT("heavy slides bouncy wall off another wall"), bRan && Reached > Raised.X + 50. && End < Reached - 30.,
                FString::Printf(TEXT("reached=%.0f end=%.0f start=%.0f %s"), Reached, End, Raised.X, *C.Error));
        }
    }
    return bGood;
}

// 筑墙 kicked across the whole Demo world: at every walkable spot, a wall raised two ways and kicked both ways is never caught
// where it stands on geometry it only touches (beside it, behind it, under its end) while the lane right ahead is clear.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryWallSlideSurveyTest, "Lockdown.Rules.Combat.Library.WallSlideSurvey",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryWallSlideSurveyTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody();
    F.Place(Owner, 0, 0);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}}) || !ActiveTerms(*this, F, Host, Terms)
        || !TestTrue(TEXT("The wall host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
    { return false; }
    const FLDDemoEffectDefinition Wall = *FindEffect(Terms.Values, ELDDemoEffectOp::Bag);
    FLDCombatHit Payload = FFixture::Hit(Owner, Owner, 1000);
    Payload.Source = Source;
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    const ULDMapRegistry* Registry = F.World->GetSubsystem<ULDMapRegistry>();
    FVector Min = FVector::ZeroVector, Max = FVector::ZeroVector;
    if (!TestTrue(TEXT("The Demo world has its bounds"), Registry && Registry->GetGeometry()
        && Registry->GetGeometry()->Surfaces[0].MinCm.ToVector(Min, Error) && Registry->GetGeometry()->Surfaces[0].MaxCm.ToVector(Max, Error)))
    { return false; }
    const double KickCm = double(F.Catalog->Get().Parameters.BagKickCm.Numerator) / double(F.Catalog->Get().Parameters.BagKickCm.Denominator);
    // How far the lane really runs: a probe from 30 to 100 cm over the ground under each part of the wall meets static geometry,
    // or the ground steps more than a ledge between two samples.
    const FCollisionShape Probe = FCollisionShape::MakeBox(FVector(10., 10., 35.));
    const auto LaneCm = [&](const FVector& Centre, const FVector& Along, const FVector& Way, double Half)
    {
        double Open = KickCm;
        for (double Off = -Half; Off <= Half + 1.; Off += Half / 4.)
        {
            double LastZ = Centre.Z;
            for (double Ahead = 25.; Ahead <= Open; Ahead += 25.)
            {
                FVector Ground;
                const FVector Seed = Centre + Along * Off + Way * Ahead;
                if (!LDCreationGround::GroundNear(*F.World, FVector(Seed.X, Seed.Y, LastZ), Ground) || FMath::Abs(Ground.Z - LastZ) > 35.
                    || F.World->OverlapAnyTestByObjectType(Ground + FVector(0, 0, 65.), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), Probe))
                { Open = FMath::Min(Open, Ahead - 25.); break; }
                LastZ = Ground.Z;
            }
        }
        return Open;
    };
    int32 Kicks = 0, Full = 0, Short = 0, Stuck = 0;
    int64 Now = 10000;
    for (double X = Min.X + 300.; X <= Max.X - 300.; X += 900.)
    {
        for (double Y = Min.Y + 300.; Y <= Max.Y - 300.; Y += 900.)
        {
            FVector Site;
            if (!Registry->ResolveWalkableGround(FVector2D(X, Y), Site, nullptr, false)) { continue; }
            for (const FVector& Along : {FVector(1, 0, 0), FVector(0, 1, 0)})
            {
                for (const double Side : {1., -1.})
                {
                    FAccess::ClearBags(*F.Driver);
                    Now += 3000;
                    F.Now(Now);
                    if (!FAccess::PlaceWall(*F.Driver, F.Body(Owner), Payload, Wall, Site, Along, Now, Error) || Bags.IsEmpty())
                    { Error.Reset(); continue; }
                    FLDCombatBag& Kicked = Bags.Last();
                    const FVector Raised = Kicked.CentreCm;
                    const FVector Way = FVector(-Along.Y, Along.X, 0.) * Side;
                    if (!FAccess::KickBag(*F.Driver, Kicked, Raised - Way * 150., Now, Error)) { return TestTrue(TEXT("The kick lands: ") + Error, false); }
                    for (int32 Tick = 1; Tick <= 30 && !Bags.IsEmpty() && Bags.Last().SlideLeftCm > 0; ++Tick)
                    {
                        F.Now(Now + Tick * 50);
                        if (!FAccess::AdvanceLibrary(*F.Driver, Now + Tick * 50, Error) || !F.Flush(Error))
                        { return TestTrue(TEXT("The slide advances: ") + Error, false); }
                    }
                    Now += 1600;
                    if (Bags.IsEmpty()) { continue; }
                    const double Slid = FVector::Dist2D(Bags.Last().CentreCm, Raised);
                    const double Open = LaneCm(Raised, Along, Way, Kicked.HalfLengthCm + Kicked.BodyRadiusCm);
                    ++Kicks;
                    if (Slid >= KickCm - 5.) { ++Full; continue; }
                    // A wall that does not move while the lane right ahead of it is clear is caught on what it only touches.
                    const bool bStuck = Slid < 5. && Open >= 50.;
                    if (bStuck) { ++Stuck; } else { ++Short; }
                    UE_LOG(LogTemp, Display, TEXT("LD_SURVEY_WALL_KICK site=%s along=%s way=%s slid=%.0f lane=%.0f %s"), *Raised.ToCompactString(),
                        *Along.ToCompactString(), *Way.ToCompactString(), Slid, Open, bStuck ? TEXT("STUCK") : TEXT("blocked"));
                }
            }
        }
    }
    UE_LOG(LogTemp, Display, TEXT("LD_SURVEY_WALL_SUMMARY kicks=%d full=%d blocked=%d stuck=%d"), Kicks, Full, Short, Stuck);
    bool bGood = TestTrue(TEXT("The survey kicked walls across the world"), Kicks > 40);
    bGood &= TestEqual(TEXT("No kicked wall stays caught on what it only touches"), Stuck, 0);
    return bGood;
}

// 留痕 (ground_mark): each copy lays the ground of the element it went in with, at that ground's own radius and life; copies
// of one element add its life, and a skill's fire and water grounds both stay.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryGroundMarkTest, "Lockdown.Rules.Combat.Library.GroundMark",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryGroundMarkTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody();
    F.Place(Caster, 0, 0);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FName On(Host);
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_ice"), ELDCardTargetKind::Skill, On, ELDDemoElement::Fire},
        {TEXT("build_ice"), ELDCardTargetKind::Skill, On, ELDDemoElement::Fire},
        {TEXT("build_ice"), ELDCardTargetKind::Skill, On, ELDDemoElement::Water}})) { return false; }
    FLDCombatActiveTerms Terms;
    FString Error;
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    if (!ActiveTerms(*this, F, Host, Terms) || !TestTrue(TEXT("The host compiles: ") + Error,
        FAccess::Compile(*F.Driver, F.Body(Caster).AttributeProjection, Source, Terms, Error))) { return false; }
    const auto Mark = [&Terms](ELDDemoElement Element)
    {
        return Terms.Values.Effects.FindByPredicate([Element](const FLDDemoEffectDefinition& E)
        { return E.GetOp() == ELDDemoEffectOp::GroundMark && E.Element == Element; });
    };
    const FLDDemoEffectDefinition* Fire = Mark(ELDDemoElement::Fire);
    const FLDDemoEffectDefinition* Water = Mark(ELDDemoElement::Water);
    bool bGood = TestTrue(TEXT("One row per chosen element: two fire copies, one water"), Fire && Fire->Count == 2 && Water && Water->Count == 1);
    if (!bGood) { return false; }
    if (!TestTrue(TEXT("The release lays its grounds: ") + Error, FAccess::ReleaseLibrary(*F.Driver, F.Body(Caster), Source, Terms,
        F.Foot(Caster), F.Foot(Caster) + FVector(400, 0, 0), Error))) { return false; }
    const FLDDemoGroundParameters& G = F.Catalog->Get().Parameters.Ground;
    const auto Laid = [&F](ELDGroundStateKind Kind)
    {
        return FAccess::GroundStates(*F.Driver).FindByPredicate([Kind](const FLDGroundState& Each) { return Each.Kind == Kind; });
    };
    const FLDGroundState* FireGround = Laid(ELDGroundStateKind::Fire);
    const FLDGroundState* Puddle = Laid(ELDGroundStateKind::Puddle);
    bGood &= TestTrue(TEXT("Fire lays a fire ground for twice its life"), FireGround && FireGround->ExpiresAtMs - FireGround->StartMs == G.FireMs * 2);
    bGood &= TestTrue(TEXT("Water lays a puddle for its own life, beside the fire"), Puddle && Puddle->ExpiresAtMs - Puddle->StartMs == G.PuddleMs);
    bGood &= TestFalse(TEXT("No ice without a chill copy"), Laid(ELDGroundStateKind::Ice) != nullptr);
    return bGood;
}

// 回旋镖 (projectile_return): a knocked body flies back to the release point, and an own bag the push slides slides back
// there once its slide ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryBoomerangHomeTest, "Lockdown.Rules.Combat.Library.BoomerangHome",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryBoomerangHomeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Target, 300, 0);
    const TCHAR* Host = TEXT("craft_q_directional");
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, Host, Terms)) { return false; }
    FLDDemoEffectDefinition& Push = Terms.Values.Effects.AddDefaulted_GetRef();
    Push.Opcode = uint16(ELDDemoEffectOp::Knockback);
    Push.DistanceCm = {300, 1};
    Push.DurationMs = 300;
    Terms.Values.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::ProjectileReturn);
    FLDCombatHit Payload;
    FString Error;
    if (!TestTrue(TEXT("The release builds: ") + Error, FAccess::BuildPayload(*F.Driver, F.Body(Caster),
        SourceOf(ELDCombatSourceKind::Learned, Host), Terms, F.Foot(Caster), Payload, Error))) { return false; }
    bool bGood = TestTrue(TEXT("A knocked body comes back to the release point"),
        Payload.bKnockbackReturn && Payload.KnockbackReturnCm.Equals(F.Foot(Caster)));
    // A carrying flight has no push of its own until contact: the return still rides its payload.
    {
        FLDCombatActiveTerms Carried;
        if (!ActiveTerms(*this, F, Host, Carried)) { return false; }
        Carried.Values.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::ProjectileCarry);
        Carried.Values.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::ProjectileReturn);
        FLDCombatHit CarryPayload;
        if (!TestTrue(TEXT("The carrying release builds: ") + Error, FAccess::BuildPayload(*F.Driver, F.Body(Caster),
            SourceOf(ELDCombatSourceKind::Learned, Host), Carried, F.Foot(Caster), CarryPayload, Error))) { return false; }
        bGood &= TestTrue(TEXT("A carried body comes back too"), CarryPayload.bKnockbackReturn && CarryPayload.KnockbackReturnCm.Equals(F.Foot(Caster)));
    }

    FLDCombatBag& Bag = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Bag.Payload = FFixture::Hit(Caster, Target, 1000);
    Bag.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    Bag.ObservedKey = FGuid::NewGuid();
    Bag.CentreCm = F.Foot(Caster) + FVector(200, 0, 0);
    Bag.BodyRadiusCm = 50;
    Bag.BlastRadiusCm = 150;
    Bag.HpP2 = 10000;
    Bag.ExpiresAtMs = 30000;
    const FVector Home = F.Foot(Caster) + FVector(0, 300, 0);
    FLDCombatHit Shove = FFixture::Hit(Caster, Target, 0);
    Shove.KnockbackCm = 400;
    Shove.bKnockbackReturn = true;
    Shove.KnockbackReturnCm = Home;
    FAccess::HitBags(*F.Driver, F.Foot(Caster), 400, Shove, 1000);
    bGood &= TestTrue(TEXT("The push slides the own bag and keeps its way home"),
        FAccess::Bags(*F.Driver)[0].SlideLeftCm == 400 && FAccess::Bags(*F.Driver)[0].SlideHomeCm.Equals(Home));
    for (int64 NowMs = 1100; NowMs <= 12000; NowMs += 100)
    {
        F.Now(NowMs);
        if (!TestTrue(TEXT("The slide advances: ") + Error, FAccess::AdvanceLibrary(*F.Driver, NowMs, Error) && F.Flush(Error))) { return false; }
    }
    const FLDCombatBag& Back = FAccess::Bags(*F.Driver)[0];
    bGood &= TestTrue(TEXT("and slides back to the release point once"), FVector::Dist2D(Back.CentreCm, Home) < 1.
        && Back.SlideLeftCm <= 0 && Back.SlideHomeCm.IsZero());
    return bGood;
}

// Mechanics phase 0 (D1): a flight's push drives the struck body along the flight's travel, not from wherever its push was
// anchored at release (the caster's foot then, or a body facing elsewhere), and still so when the caster has died.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFlightPushAlongTravelTest, "Lockdown.Rules.Combat.Knockback.FlightPushAlongTravel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFlightPushAlongTravelTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bCasterDead : {false, true})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Caster = F.AddBody(), Struck = F.AddBody();
        F.Place(Caster, 0, 0);
        F.Place(Struck, 300, 0);
        const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
        FLDCombatProjectile Flight;
        Flight.EffectId = FGuid::NewGuid();
        Flight.FlightId = FGuid::NewGuid();
        Flight.SourceBody = Caster;
        Flight.SourceEntity = Caster.Victim.EntityId;
        Flight.CreditOwner = Caster.Victim.EntityId;
        Flight.Source = Source;
        Flight.Payload = FFixture::Hit(Caster, Struck, 1000);
        Flight.Payload.EffectId = Flight.EffectId;
        Flight.Payload.Source = Source;
        Flight.Payload.KnockbackCm = 300;
        Flight.Payload.bKnockbackFromAnchor = true;
        // The release anchor sits off to the side (the caster stepped away or faced elsewhere): the push must not follow it.
        Flight.Payload.KnockbackAnchorCm = F.Foot(Struck) + FVector(0, -400, 0);
        Flight.OriginCm = F.Foot(Caster);
        Flight.Direction = FVector(1, 0, 0);
        Flight.SpeedCmPerSec = 1000;
        Flight.RangeCm = 800;
        Flight.RadiusCm = 50;
        Flight.AdvancedThroughMs = 1000;
        FAccess::Projectiles(*F.Driver).Add(Flight);
        if (bCasterDead) { F.Body(Caster).bPendingDeath = true; }
        if (!Fly(*this, F, 1500)) { return false; }
        const FLDCombatHit* Hit = FAccess::PendingHits(*F.Driver).FindByPredicate([&Struck](const FLDCombatHit& Each) { return Each.Target == Struck; });
        const FString Case = bCasterDead ? TEXT(" (caster dead)") : TEXT("");
        if (!TestNotNull(TEXT("The flight strikes the body") + Case, Hit)) { return false; }
        const FVector Way = (F.Foot(Struck) - Hit->KnockbackAnchorCm).GetSafeNormal2D();
        bGood &= TestTrue(TEXT("The push runs along the flight's travel") + Case,
            Hit->bKnockbackFromAnchor && !Hit->bKnockbackPull && FVector::DotProduct(Way, FVector(1, 0, 0)) > .999);
    }
    return bGood;
}

// Mechanics phase 0, bug 7: a recipe zone of a wall (火墙 / 护城河 / 封街夜市) stands round its wall wherever the wall goes and
// ends with it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRecipeZoneFollowsWallTest, "Lockdown.Rules.Combat.Library.RecipeZoneFollowsWall",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDRecipeZoneFollowsWallTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody();
    F.Place(Owner, 0, 0);
    const FGuid Release = FGuid::NewGuid();
    FLDCombatBag& Wall = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Wall.Payload = FFixture::Hit(Owner, Owner, 1000);
    Wall.Payload.EffectId = Release;
    Wall.ObservedKey = FGuid::NewGuid();
    Wall.CentreCm = F.Foot(Owner) + FVector(300, 0, 0);
    Wall.HalfLengthCm = 220;
    Wall.Along = FVector(0, 1, 0);
    Wall.BodyRadiusCm = 30;
    Wall.HpP2 = 20000;
    Wall.ExpiresAtMs = 30000;
    FLDCombatZone& Zone = FAccess::Zones(*F.Driver).AddDefaulted_GetRef();
    Zone.EffectId = Release;
    Zone.SourceEntity = Owner.Victim.EntityId;
    Zone.CentreCm = Wall.CentreCm;
    Zone.RadiusCm = 220;
    Zone.StartMs = 1000;
    Zone.EndMs = 7000;
    Zone.IntervalMs = 500;
    Zone.Count = 12;
    Zone.bFollowsWall = true;
    FString Error;
    F.Now(1000);
    if (!TestTrue(TEXT("The zone finds its wall: ") + Error, FAccess::FollowAttached(*F.Driver, 1000, Error))) { return false; }
    FAccess::Bags(*F.Driver)[0].CentreCm += FVector(250, 100, 0);
    F.Now(1500);
    if (!TestTrue(TEXT("The zone follows: ") + Error, FAccess::FollowAttached(*F.Driver, 1500, Error))) { return false; }
    const FLDCombatZone& Followed = FAccess::Zones(*F.Driver)[0];
    bool bGood = TestTrue(TEXT("The zone stands round the moved wall"), FVector::Dist2D(Followed.CentreCm, FAccess::Bags(*F.Driver)[0].CentreCm) < 1.
        && Followed.EndMs == 7000);
    FAccess::Bags(*F.Driver)[0].HpP2 = 0;
    F.Now(2000);
    if (!TestTrue(TEXT("The broken wall settles: ") + Error, FAccess::FollowAttached(*F.Driver, 2000, Error))) { return false; }
    bGood &= TestTrue(TEXT("The zone ends with its wall"), FAccess::Zones(*F.Driver)[0].EndMs == 2000
        && FAccess::Zones(*F.Driver)[0].Pulsed == FAccess::Zones(*F.Driver)[0].Count);
    return bGood;
}

// Mechanics phase 0, bug 8: a pull flung into a wall is stunned when its card promises a wall stun (漩涡), and a plain pull is
// never pinned.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPullWallStunTest, "Lockdown.Rules.Combat.Knockback.PullWallStun",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPullWallStunTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Pulled = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(Pulled, 400, 0);
    F.Now(1000);
    FLDCombatHit Pull = FFixture::Hit(Holder, Pulled, 0);
    Pull.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    Pull.KnockbackCm = 500;
    Pull.KnockbackMs = 400;
    Pull.bKnockbackPull = true;
    FLDCombatKnockbackImpact Impact;
    Impact.Push = MakeShared<const FLDCombatHit>(Pull);
    Impact.Holder = Holder;
    Impact.EffectId = Pull.EffectId;
    Impact.PushSource = Pull.KnockbackSource;
    Impact.StartMs = 1000; Impact.EndMs = 1400; Impact.PushCm = 500;
    Impact.Direction = FVector(-1, 0, 0);
    FString Error;
    bool bPinned = false;
    if (!TestTrue(TEXT("A plain pull meets the wall: ") + Error, FAccess::PinWall(*F.Driver, F.Body(Pulled), F.Actor(Pulled), Impact, 300., 1000, Error, bPinned)))
    { return false; }
    bool bGood = TestFalse(TEXT("A plain pull is never pinned"), bPinned);
    FAccess::PendingHits(*F.Driver).Reset();
    Impact.WallStunMs = 800;
    if (!TestTrue(TEXT("A 漩涡 pull meets the wall: ") + Error, FAccess::PinWall(*F.Driver, F.Body(Pulled), F.Actor(Pulled), Impact, 300., 1000, Error, bPinned)))
    { return false; }
    bGood &= TestTrue(TEXT("A pull with a wall stun is stunned on the wall"), bPinned
        && FAccess::PendingHits(*F.Driver).ContainsByPredicate([&Pulled](const FLDCombatHit& Hit) { return Hit.Target == Pulled && Hit.StunDurationMs > 0; }));
    return bGood;
}

// Mechanics phase 0, bug 9: a chain that has nobody new to jump to goes back to its first target only within its reach.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChainFallbackReachTest, "Lockdown.Rules.Combat.Elements.ChainFallbackReach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChainFallbackReachTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bFirstLeaves : {false, true})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Caster = F.AddBody(), First = F.AddBody(), Second = F.AddBody();
        F.Place(Caster, -600, 0);
        F.Place(First, 0, 0);
        F.Place(Second, 300, 0);
        FLDDemoEffectDefinition Bounce;
        Bounce.Opcode = uint16(ELDDemoEffectOp::ChainBounce);
        Bounce.Count = 2;
        Bounce.IntervalMs = 100;
        Bounce.RatioBp = 5000;
        Bounce.RadiusCm = {450, 1};
        FLDCombatHit Bolt = FFixture::Hit(Caster, First, 1000);
        FString Error;
        if (!TestTrue(TEXT("The chain starts: ") + Error, FAccess::StartChain(*F.Driver, Bolt, First, F.Foot(First), Bounce, 1000, Error))) { return false; }
        F.Now(1100);
        if (!TestTrue(TEXT("The first hop: ") + Error, FAccess::AdvanceElements(*F.Driver, 1100, Error))) { return false; }
        const FString Case = bFirstLeaves ? TEXT(" (the first target ran out of reach)") : TEXT("");
        bGood &= TestTrue(TEXT("The bolt jumps to the second body") + Case, FAccess::PendingHits(*F.Driver).ContainsByPredicate(
            [&Second](const FLDCombatHit& Hit) { return Hit.Target == Second; }));
        FAccess::PendingHits(*F.Driver).Reset();
        if (bFirstLeaves) { F.Place(First, -1200, 0); }
        F.Now(1200);
        if (!TestTrue(TEXT("The second hop: ") + Error, FAccess::AdvanceElements(*F.Driver, 1200, Error))) { return false; }
        const bool bBack = FAccess::PendingHits(*F.Driver).ContainsByPredicate([&First](const FLDCombatHit& Hit) { return Hit.Target == First; });
        bGood &= bFirstLeaves ? TestFalse(TEXT("The bolt never goes back past its reach") + Case, bBack)
            : TestTrue(TEXT("The bolt goes back to the first target within its reach"), bBack);
    }
    return bGood;
}

// Mechanics phase 0, bug 11: a body a board turns back keeps its push watched, so a later wall or body still answers it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBoardReboundRewatchTest, "Lockdown.Rules.Combat.Library.BoardReboundRewatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBoardReboundRewatchTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Keeper = F.AddBody(), Pusher = F.AddBody(), Knocked = F.AddBody();
    F.Place(Keeper, 200, 0);
    F.Place(Pusher, -400, 300);
    F.Place(Knocked, 0, 0);
    F.Now(1000);
    FString Error;
    if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Knocked).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
    FAccess::BindMotion(*F.Mode, Knocked, F.Actor(Knocked));
    F.Actor(Keeper).SetActorRotation(FRotator::ZeroRotator);
    FLDCombatBag& Board = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Board.Payload = FFixture::Hit(Keeper, Keeper, 0);
    Board.ObservedKey = FGuid::NewGuid();
    Board.bEscort = true;
    Board.bReflect = true;
    // PO-approved design change 2026-12-20: a board stands where it was placed (no follow), its face along Along; this one
    // stands where the old follow put it (120 cm behind its keeper), its face across the push.
    Board.CentreCm = F.Foot(Keeper) - FVector(120, 0, 0);
    Board.Along = FVector(0, 1, 0);
    Board.BodyRadiusCm = 60;
    Board.HpP2 = 12000;
    Board.ExpiresAtMs = 30000;
    FLDCombatHit Push = FFixture::Hit(Pusher, Knocked, 0);
    Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    Push.KnockbackCm = 600;
    Push.KnockbackMs = 500;
    Push.bKnockbackFromAnchor = true;
    Push.KnockbackAnchorCm = F.Foot(Knocked) - FVector(100, 0, 0);
    if (!TestTrue(TEXT("The push lands: ") + Error, F.Apply(Push, Error))) { return false; }
    if (!TestTrue(TEXT("The push is watched"), F.Body(Knocked).PendingImpact.IsSet())) { return false; }
    F.Now(1050);
    if (!TestTrue(TEXT("The board turns it: ") + Error, FAccess::AdvanceLibrary(*F.Driver, 1050, Error))) { return false; }
    const TOptional<FLDCombatKnockbackImpact>& Watched = F.Body(Knocked).PendingImpact;
    return TestTrue(TEXT("The turned body's push is watched again along its new way"), Watched.IsSet() && Watched->StartMs == 1050
        && FVector::DotProduct(Watched->Direction, FVector(-1, 0, 0)) > .9);
}

// 推土机 (projectile_carry): the flight goes on through the bodies it strikes, each taking the full package and pushed along
// the flight for the reach it has left; an own bag it touches slides the same way.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryBulldozerCarryTest, "Lockdown.Rules.Combat.Library.BulldozerCarry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryBulldozerCarryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Near = F.AddBody(), Far = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Near, 200, 0);
    F.Place(Far, 400, 0);
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    FLDCombatBag& Bag = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Bag.Payload = FFixture::Hit(Caster, Caster, 1000);
    Bag.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    Bag.ObservedKey = FGuid::NewGuid();
    Bag.CentreCm = F.Foot(Caster) + FVector(600, 0, 0);
    Bag.BodyRadiusCm = 50;
    Bag.BlastRadiusCm = 150;
    Bag.HpP2 = 10000;
    Bag.ExpiresAtMs = 30000;
    // An enemy's bag on its way is pushed along too (推着路上的一切走), neither stopping the flight nor worn by it.
    FLDCombatBag& Foe = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
    Foe.Payload = FFixture::Hit(Far, Far, 1000);
    Foe.Payload.EffectId = FGuid::NewGuid();
    Foe.ObservedKey = FGuid::NewGuid();
    Foe.CentreCm = F.Foot(Caster) + FVector(500, 0, 0);
    Foe.BodyRadiusCm = 30;
    Foe.BlastRadiusCm = 150;
    Foe.HpP2 = 10000;
    Foe.ExpiresAtMs = 30000;
    FLDCombatProjectile Flight;
    Flight.EffectId = FGuid::NewGuid();
    Flight.FlightId = FGuid::NewGuid();
    Flight.SourceBody = Caster;
    Flight.SourceEntity = Caster.Victim.EntityId;
    Flight.CreditOwner = Caster.Victim.EntityId;
    Flight.Source = Source;
    Flight.Payload = FFixture::Hit(Caster, Near, 1000);
    Flight.Payload.EffectId = Flight.EffectId;
    Flight.Payload.Source = Source;
    Flight.OriginCm = F.Foot(Caster);
    Flight.Direction = FVector(1, 0, 0);
    Flight.SpeedCmPerSec = 1000;
    Flight.RangeCm = 800;
    Flight.RadiusCm = 50;
    Flight.AdvancedThroughMs = 1000;
    Flight.bCarry = true;
    FAccess::Projectiles(*F.Driver).Add(Flight);
    if (!Fly(*this, F, 1800)) { return false; }
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const FLDCombatHit* First = Pending.FindByPredicate([&Near](const FLDCombatHit& Hit) { return Hit.Target == Near; });
    const FLDCombatHit* Second = Pending.FindByPredicate([&Far](const FLDCombatHit& Hit) { return Hit.Target == Far; });
    bool bGood = TestTrue(TEXT("The flight strikes both bodies on its way"), First && Second);
    if (!bGood) { return false; }
    bGood &= TestTrue(TEXT("each at the full package"), First->DeliveryScaleBp == Flight.Payload.DeliveryScaleBp
        && Second->DeliveryScaleBp == Flight.Payload.DeliveryScaleBp);
    bGood &= TestTrue(TEXT("each pushed along the flight for the reach it has left"), First->KnockbackCm > Second->KnockbackCm
        && Second->KnockbackCm > 300 && First->KnockbackCm < 800 && First->bKnockbackFromAnchor && !First->bKnockbackPull
        && FMath::IsNearlyEqual(First->KnockbackAnchorCm.Y, F.Foot(Near).Y, 1.));
    bGood &= TestTrue(TEXT("The own bag slides along with the flight"), FMath::IsNearlyEqual(FAccess::Bags(*F.Driver)[0].SlideLeftCm, 200., 1.)
        && FAccess::Bags(*F.Driver)[0].SlideDir.Equals(FVector(1, 0, 0), 1e-3) && FAccess::Bags(*F.Driver)[0].HpP2 > 0);
    const FLDCombatBag& Pushed = FAccess::Bags(*F.Driver)[1];
    bGood &= TestTrue(TEXT("The enemy bag is pushed along for the reach left, whole and settling nothing"),
        FMath::IsNearlyEqual(Pushed.SlideLeftCm, 300., 80.) && Pushed.SlideDir.Equals(FVector(1, 0, 0), 1e-3) && Pushed.HpP2 == 10000
        && !Pushed.bSlideSettles);

    // An enemy board stops or turns a carrying flight back, and the enemy wall behind it, which the flight never reaches, stays
    // put; an enemy bouncy wall is carried along like any other wall (推着路上的一切走).
    for (const bool bBouncy : {false, true})
    {
        FFixture G;
        if (!G.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Thrower = G.AddBody(), Guard = G.AddBody(), Beyond = G.AddBody();
        G.Place(Thrower, 0, 0);
        G.Place(Guard, 0, 500);
        G.Place(Beyond, 650, 0);
        const auto EnemyBag = [&](const FLDCombatBodyRef& Owner, double AtCm) -> FLDCombatBag&
        {
            FLDCombatBag& Placed = FAccess::Bags(*G.Driver).AddDefaulted_GetRef();
            Placed.Payload = FFixture::Hit(Owner, Owner, 1000);
            Placed.Payload.EffectId = FGuid::NewGuid();
            Placed.ObservedKey = FGuid::NewGuid();
            Placed.CentreCm = G.Foot(Thrower) + FVector(AtCm, 0, 0);
            Placed.BodyRadiusCm = 30;
            Placed.BlastRadiusCm = 150;
            Placed.HpP2 = 10000;
            Placed.ExpiresAtMs = 30000;
            return Placed;
        };
        FLDCombatBag& Front = EnemyBag(Guard, 300);
        Front.bEscort = Front.bReflect = !bBouncy;
        Front.bBouncy = bBouncy;
        const FVector FrontAt = Front.CentreCm;
        const FVector WallAt = EnemyBag(Guard, 500).CentreCm;
        FLDCombatProjectile Carry = Flight;
        Carry.Payload = FFixture::Hit(Thrower, Beyond, 1000);
        Carry.Payload.Source = Source;
        Carry.EffectId = Carry.Payload.EffectId = FGuid::NewGuid();
        Carry.FlightId = FGuid::NewGuid();
        Carry.SourceBody = Thrower;
        Carry.SourceEntity = Carry.CreditOwner = Thrower.Victim.EntityId;
        Carry.OriginCm = G.Foot(Thrower);
        FAccess::Projectiles(*G.Driver).Add(Carry);
        if (!Fly(*this, G, 1800)) { return false; }
        const TArray<FLDCombatBag>& Left = FAccess::Bags(*G.Driver);
        if (bBouncy)
        {
            bGood &= TestTrue(TEXT("An enemy bouncy wall is carried along by a carrying flight, and so is the wall behind it"),
                Left.Num() == 2 && Left[0].SlideLeftCm > 0. && Left[0].SlideDir.Equals(FVector(1, 0, 0), 1e-3) && Left[1].SlideLeftCm > 0.);
            continue;
        }
        bGood &= TestFalse(TEXT("An enemy board turns a carrying flight before the body behind it"),
            FAccess::PendingHits(*G.Driver).ContainsByPredicate([&Beyond](const FLDCombatHit& Hit) { return Hit.Target == Beyond; }));
        bGood &= TestTrue(TEXT("An enemy board is not carried, nor the enemy wall past it"), Left.Num() == 2
            && Left[0].SlideLeftCm == 0. && Left[0].CentreCm.Equals(FrontAt, .01) && Left[1].SlideLeftCm == 0. && Left[1].CentreCm.Equals(WallAt, .01));
    }
    // Its owner's own bouncy wall is carried along by its own carrying flight too (it turns only an ordinary flight).
    {
        FFixture G;
        if (!G.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Thrower = G.AddBody();
        G.Place(Thrower, 0, 0);
        FLDCombatBag& Own = FAccess::Bags(*G.Driver).AddDefaulted_GetRef();
        Own.Payload = FFixture::Hit(Thrower, Thrower, 1000);
        Own.Payload.EffectId = FGuid::NewGuid();
        Own.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Own.ObservedKey = FGuid::NewGuid();
        Own.CentreCm = G.Foot(Thrower) + FVector(300, 0, 0);
        Own.BodyRadiusCm = 30;
        Own.BlastRadiusCm = 150;
        Own.HpP2 = 10000;
        Own.ExpiresAtMs = 30000;
        Own.bBouncy = true;
        Own.SlideBounces = 1;
        FLDCombatProjectile Carry = Flight;
        Carry.Payload = FFixture::Hit(Thrower, Thrower, 1000);
        Carry.Payload.Source = Source;
        Carry.EffectId = Carry.Payload.EffectId = FGuid::NewGuid();
        Carry.FlightId = FGuid::NewGuid();
        Carry.SourceBody = Thrower;
        Carry.SourceEntity = Carry.CreditOwner = Thrower.Victim.EntityId;
        Carry.OriginCm = G.Foot(Thrower);
        FAccess::Projectiles(*G.Driver).Add(Carry);
        if (!Fly(*this, G, 1800)) { return false; }
        const FLDCombatBag& OwnPushed = FAccess::Bags(*G.Driver)[0];
        bGood &= TestTrue(TEXT("推土机 carries its owner's own bouncy wall instead of bouncing off it"),
            OwnPushed.SlideLeftCm > 0. && OwnPushed.SlideDir.Equals(FVector(1, 0, 0), 1e-3));
    }
    return bGood;
}

// Own creations as targets: a release reaching its owner's bag before any body swaps places with it and ties it; a chain
// jumps to the nearer own bag and sets it off; demolish sets off own traps at once; a pull gathers an own trap, armed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryCreationTargetsTest, "Lockdown.Rules.Combat.Library.CreationTargets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryCreationTargetsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Enemy = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Enemy, 0, 1500);
    // A swap continues the caster's motion stream from its new foot.
    FAccess::BindMotion(*F.Mode, Caster, F.Actor(Caster));
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    const auto AddBag = [&](const FVector& At)
    {
        FLDCombatBag& Bag = Bags.AddDefaulted_GetRef();
        Bag.Payload = FFixture::Hit(Caster, Caster, 1000);
        Bag.Payload.EffectId = FGuid::NewGuid();
        Bag.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Bag.ObservedKey = FGuid::NewGuid();
        Bag.CentreCm = At;
        Bag.BodyRadiusCm = 50;
        Bag.BlastRadiusCm = 150;
        Bag.HpP2 = 10000;
        Bag.ExpiresAtMs = 30000;
    };
    const FVector Start = F.Foot(Caster);
    AddBag(Start + FVector(400, 0, 0));
    const TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
    Ledger->Riders.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Swap);
    FLDCombatHit Hit = FFixture::Hit(Caster, Enemy, 1000);
    Hit.EffectId = FGuid::NewGuid();
    Hit.CastLedger = Ledger;
    Hit.TetherMs = 2500;
    Hit.TetherLengthCm = 450;
    Hit.TetherBreakCm = 900;
    FString Error;
    if (!TestTrue(TEXT("The release reaches its own bag: ") + Error, FAccess::BagRiders(*F.Driver, Bags[0], Hit, 1000, Error))) { return false; }
    bool bGood = TestTrue(TEXT("swap: the caster and its bag trade places"), FVector::Dist2D(F.Foot(Caster), Start + FVector(400, 0, 0)) < 1.
        && FVector::Dist2D(Bags[0].CentreCm, Start) < 1. && Ledger->bSwapped);
    bGood &= TestTrue(TEXT("tether: the release ties the bag"), Ledger->bTethered && FAccess::Tethers(*F.Driver).Num() == 1
        && FAccess::Tethers(*F.Driver)[0].BagKey == Bags[0].ObservedKey);
    {
        const auto* Moved = FAccess::CreationCues(*F.Driver).Find(Bags[0].ObservedKey);
        bGood &= TestTrue(TEXT("cue: the swapped bag's record shows a move from where it stood"), Moved
            && Moved->Cue == LDObservation::CueMoved && FVector::Dist2D(Moved->FromCm, Start + FVector(400, 0, 0)) < 1.);
        TArray<FLDObservedProjectileFact> Facts;
        FAccess::SetNow(*F.Mode, 1050);
        bGood &= TestTrue(TEXT("cue: the bag's public record carries it: ") + Error, FAccess::ObservedProjectiles(*F.Driver, Facts, Error)
            && Facts.ContainsByPredicate([&Bags](const FLDObservedProjectileFact& Fact)
            { return Fact.Key == Bags[0].ObservedKey && Fact.Cue == LDObservation::CueMoved && Fact.CueAgePlusOneMs >= 1; }));
    }

    // chain_bounce: an own bag nearer than any enemy takes the jump and goes off.
    F.Place(Caster, 0, 0);
    Bags.Reset();
    FAccess::Tethers(*F.Driver).Reset();
    AddBag(Start + FVector(0, 300, 0));
    FLDDemoEffectDefinition Bounce;
    Bounce.Opcode = uint16(ELDDemoEffectOp::ChainBounce);
    Bounce.Count = 1;
    Bounce.IntervalMs = 100;
    Bounce.RatioBp = 8000;
    Bounce.RadiusCm = {450, 1};
    FLDCombatHit Bolt = FFixture::Hit(Caster, Caster, 1000);
    Bolt.EffectId = FGuid::NewGuid();
    if (!TestTrue(TEXT("The chain starts: ") + Error, FAccess::StartChain(*F.Driver, Bolt, Caster, Start, Bounce, 1000, Error)
        && FAccess::AdvanceElements(*F.Driver, 1100, Error))) { return false; }
    bGood &= TestTrue(TEXT("chain_bounce: the bolt jumps to the own bag and sets it off"), Bags[0].HpP2 == 0
        && !FAccess::PendingHits(*F.Driver).ContainsByPredicate([&Enemy](const FLDCombatHit& Row) { return Row.Target == Enemy; }));
    {
        const FGuid BagKey = Bags[0].ObservedKey;
        const auto* Zapped = FAccess::CreationCues(*F.Driver).Find(BagKey);
        // The bolt starts on the caster, who stands on the swapped bag's old spot.
        bGood &= TestTrue(TEXT("cue: the bag's record shows the bounce from the bolt's last point"), Zapped
            && Zapped->Cue == LDObservation::CueZapped && FVector::Dist2D(Zapped->FromCm, F.Foot(Caster)) < 1.);
        if (!TestTrue(TEXT("The bag blows: ") + Error, FAccess::AdvanceBags(*F.Driver, 1100, Error))) { return false; }
        TArray<FLDObservedProjectileFact> Facts;
        FAccess::SetNow(*F.Mode, 1150);
        bGood &= TestTrue(TEXT("cue: the blast is a public CreationBurst carrying the bounce: ") + Error,
            FAccess::CreationBursts(*F.Driver) == 1 && FAccess::ObservedProjectiles(*F.Driver, Facts, Error)
            && Facts.ContainsByPredicate([](const FLDObservedProjectileFact& Fact)
            { return Fact.Look == ELDObservedProjectileLook::CreationBurst && Fact.Cue == LDObservation::CueZapped; }));
    }
    // chain_bounce: an own wall is reached at the point of its line nearest the bolt (its middle out of reach) and set off too.
    Bags.Reset();
    FAccess::PendingHits(*F.Driver).Reset();
    AddBag(Start + FVector(450, 300, 0));
    Bags[0].HalfLengthCm = 400;
    Bags[0].Along = FVector(1, 0, 0);
    {
        FLDCombatHit WallBolt = FFixture::Hit(Caster, Caster, 1000);
        WallBolt.EffectId = FGuid::NewGuid();
        if (!TestTrue(TEXT("The chain at a wall starts: ") + Error, FAccess::StartChain(*F.Driver, WallBolt, Caster, Start, Bounce, 3000, Error)
            && FAccess::AdvanceElements(*F.Driver, 3100, Error))) { return false; }
        bGood &= TestTrue(TEXT("chain_bounce: the bolt jumps to the own wall by its nearest point and sets it off"), Bags[0].HpP2 == 0);
        Bags.Reset();
    }

    // demolish and pull on own traps.
    TArray<FLDCombatGroundEffect>& Ground = FAccess::Ground(*F.Driver);
    const auto AddTrap = [&](const FVector& At)
    {
        FLDCombatGroundEffect& Trap = Ground.AddDefaulted_GetRef();
        Trap.Payload = FFixture::Hit(Caster, Caster, 1000);
        Trap.Payload.EffectId = FGuid::NewGuid();
        Trap.CentreCm = At;
        Trap.RadiusCm = 200;
        Trap.InnerRadiusCm = 80;
        Trap.bTrap = true;
        Trap.FuseMs = 500;
        Trap.ExpiresAtMs = 30000;
    };
    AddTrap(Start + FVector(300, 0, 0));
    FLDCombatHit Pull = FFixture::Hit(Caster, Enemy, 0);
    Pull.EffectId = FGuid::NewGuid();
    Pull.KnockbackCm = 180;
    Pull.bKnockbackPull = true;
    Pull.KnockbackStopCm = 60;
    FAccess::HitBags(*F.Driver, Start, 400, Pull, 2000);
    bGood &= TestTrue(TEXT("pull: the own trap is gathered and stays armed"), !Ground[0].bTriggered
        && FMath::IsNearlyEqual(FVector::Dist2D(Ground[0].CentreCm, Start), 120., 1.));
    FLDCombatHit Wreck = FFixture::Hit(Caster, Enemy, 1000);
    Wreck.EffectId = FGuid::NewGuid();
    Wreck.DemolishBp = 10000;
    Ground[0].OuterRatioBp = 6000;
    FAccess::HitBags(*F.Driver, Start, 400, Wreck, 2000);
    bGood &= TestTrue(TEXT("demolish: the trap goes off at once with the demolisher's payload"),
        Ground[0].bTriggered && Ground[0].ReadyAtMs == 2000 && Ground[0].Payload.EffectId==Wreck.EffectId
            && Ground[0].OuterRatioBp==10000);

    Ground.Reset();
    Bags.Reset();
    FLDCombatBag& EnemyBag = Bags.AddDefaulted_GetRef();
    EnemyBag.Payload = FFixture::Hit(Enemy, Enemy, 200);
    EnemyBag.Payload.EffectId = FGuid::NewGuid();
    EnemyBag.CentreCm = F.Foot(Enemy);
    EnemyBag.BodyRadiusCm = 50;
    EnemyBag.BlastRadiusCm = 300;
    EnemyBag.HpP2 = 100;
    EnemyBag.ExpiresAtMs = 30000;
    FAccess::PendingHits(*F.Driver).Reset();
    FAccess::HitBags(*F.Driver, EnemyBag.CentreCm, 100, Wreck, 2000);
    bGood &= TestTrue(TEXT("demolish: an enemy bag explodes for the demolisher"),
        FAccess::AdvanceBags(*F.Driver, 2000, Error) && FAccess::PendingHits(*F.Driver).ContainsByPredicate(
            [&](const FLDCombatHit& Row) { return Row.Target == Enemy && Row.SourceEntity == Caster.Victim.EntityId
                && Row.EffectId == Wreck.EffectId; }));

    // A settling blast that demolishes an enemy trap listed before it ends that trap and itself, and nothing else.
    Ground.Reset();
    Bags.Reset();
    FAccess::PendingHits(*F.Driver).Reset();
    const FVector Far = Start + FVector(0, -900, 0);
    FLDCombatGroundEffect& Foe = Ground.AddDefaulted_GetRef();
    Foe.Payload = FFixture::Hit(Enemy, Enemy, 1000);
    Foe.Payload.EffectId = FGuid::NewGuid();
    Foe.CentreCm = Far;
    Foe.RadiusCm = 200;
    Foe.InnerRadiusCm = 80;
    Foe.bTrap = true;
    Foe.FuseMs = 500;
    Foe.ExpiresAtMs = 30000;
    FLDCombatGroundEffect& Blast = Ground.AddDefaulted_GetRef();
    Blast.Payload = Wreck;
    Blast.CentreCm = Far + FVector(100, 0, 0);
    Blast.RadiusCm = Blast.InnerRadiusCm = 200;
    Blast.OuterRatioBp = 10000;
    Blast.ReadyAtMs = 3000;
    Blast.ExpiresAtMs = 3000;
    FLDCombatGroundEffect& Later = Ground.AddDefaulted_GetRef();
    Later.Payload = FFixture::Hit(Caster, Caster, 1000);
    Later.Payload.EffectId = FGuid::NewGuid();
    Later.CentreCm = Start + FVector(0, 900, 0);
    Later.RadiusCm = 200;
    Later.ReadyAtMs = 4000;
    Later.ExpiresAtMs = 4000;
    const FGuid LaterId = Later.Payload.EffectId;
    F.Now(3000);
    bGood &= TestTrue(TEXT("demolish from a settling blast: the step completes: ") + Error,
        FAccess::AdvanceSkillContent(*F.Driver, 3000, Error));
    bGood &= TestTrue(TEXT("and leaves only the untouched later blast"), Ground.Num() == 1
        && Ground[0].Payload.EffectId == LaterId);

    for (const bool bRemoveEnemy : {false, true})
    {
        Ground.Reset();
        const int64 NowMs = bRemoveEnemy ? 6000 : 5000;
        if (bRemoveEnemy)
        {
            AddTrap(Far);
            Ground.Last().Payload = FFixture::Hit(Enemy, Enemy, 1000);
            Ground.Last().ReadyAtMs = NowMs + 500;
        }
        FLDCombatGroundEffect& DemolishingBlast = Ground.AddDefaulted_GetRef();
        DemolishingBlast.Payload = Wreck;
        DemolishingBlast.CentreCm = Far;
        DemolishingBlast.RadiusCm = DemolishingBlast.InnerRadiusCm = 200;
        DemolishingBlast.ReadyAtMs = NowMs;
        AddTrap(Far);
        const FGuid OwnId = Ground.Last().Payload.EffectId;
        const FGuid OwnObservedKey = FGuid::NewGuid();
        Ground.Last().ObservedKey = OwnObservedKey;
        Ground.Last().ReadyAtMs = NowMs + 500;

        F.Now(NowMs);
        if (!TestTrue(TEXT("The demolishing blast settles"), FAccess::AdvanceSkillContent(*F.Driver, NowMs, Error))) { return false; }
        bGood &= TestTrue(bRemoveEnemy ? TEXT("With enemy removal, the already-visited own trap waits")
                                      : TEXT("Without enemy removal, the already-visited own trap waits"),
            Ground.Num() == 1 && Ground[0].ObservedKey == OwnObservedKey && Ground[0].Payload.EffectId == Wreck.EffectId
                && Ground[0].Payload.EffectId != OwnId && Ground[0].bTriggered && Ground[0].ReadyAtMs == NowMs);
        F.Now(NowMs + 1);
        bGood &= TestTrue(TEXT("The own trap settles on the next step"),
            FAccess::AdvanceSkillContent(*F.Driver, NowMs + 1, Error) && Ground.IsEmpty());
    }
    return bGood;
}

// 拉帮结派 (link_line): the release leaves a stake (its life and time); the stake links to each other live creation of its
// owner, never another's; a newer stake of the skill replaces it, and a stake leaves without a blast.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryStakeLinesTest, "Lockdown.Rules.Combat.Library.StakeLines",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryStakeLinesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody(), Other = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Other, 0, 900);
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    const TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
    FLDDemoEffectDefinition& Line = Ledger->Routes.AddDefaulted_GetRef();
    Line.Opcode = uint16(ELDDemoEffectOp::LinkLine);
    Line.RatioBp = 6000;
    Line.BaseP2 = 12000;
    Line.RadiusCm = {60, 1};
    Line.DurationMs = 5000;
    FString Error;
    const FVector Post = F.Foot(Owner) + FVector(300, 0, 0);
    if (!TestTrue(TEXT("The stake stands: ") + Error, FAccess::PlaceStake(*F.Driver, F.Body(Owner), Source, Line, Post, Ledger, 1000, Error)))
    { return false; }
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    bool bGood = TestTrue(TEXT("with its life and time"), Bags.Num() == 1 && Bags[0].bStake && Bags[0].HpP2 == 12000
        && Bags[0].ExpiresAtMs == 6000);
    const uint64 StakeSerial = Bags[0].CreatedSerial;
    const auto AddBag = [&Bags](const FLDCombatBodyRef& By, const FVector& At, uint64 Serial)
    {
        FLDCombatBag& Bag = Bags.AddDefaulted_GetRef();
        Bag.Payload = FFixture::Hit(By, By, 1000);
        Bag.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_w_ground"));
        Bag.ObservedKey = FGuid::NewGuid();
        Bag.CentreCm = At;
        Bag.BodyRadiusCm = 50;
        Bag.BlastRadiusCm = 150;
        Bag.HpP2 = 1000;
        Bag.ExpiresAtMs = 30000;
        Bag.CreatedSerial = Serial;
    };
    AddBag(Owner, Post + FVector(0, 400, 0), StakeSerial + 100);
    AddBag(Other, Post + FVector(0, -400, 0), StakeSerial + 101);
    TArray<FLDCombatLinkSegment> Links;
    FAccess::LinkSegments(*F.Driver, Links);
    bGood &= TestTrue(TEXT("The stake links to its owner's creation only"), Links.Num() == 1 && Links[0].A.Equals(Post)
        && Links[0].B.Equals(Post + FVector(0, 400, 0)) && Links[0].Ledger == Ledger);
    if (!TestTrue(TEXT("A newer stake stands: ") + Error, FAccess::PlaceStake(*F.Driver, F.Body(Owner), Source, Line,
        Post + FVector(100, 0, 0), Ledger, 2000, Error))) { return false; }
    bGood &= TestEqual(TEXT("and replaces the old one"), Bags.FilterByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; }).Num(), 1);
    // Mechanics phase 0 (bug 10): the owner's own damage, pushing area hit on its stake neither sets it off nor moves it.
    {
        const FLDCombatBag* Before = Bags.FindByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; });
        if (!TestNotNull(TEXT("The newer stake stands"), Before)) { return false; }
        const FVector At = Before->CentreCm;
        const int64 Hp = Before->HpP2;
        FLDCombatHit Own = FFixture::Hit(Owner, Owner, 5000);
        Own.EffectId = FGuid::NewGuid();
        Own.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_w_ground"));
        Own.KnockbackCm = 300;
        FAccess::PendingHits(*F.Driver).Reset();
        FAccess::HitBags(*F.Driver, At, 200., Own, 2100);
        const FLDCombatBag* After = Bags.FindByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; });
        bGood &= TestTrue(TEXT("The owner's own hit leaves its stake whole and in place"), After && After->HpP2 == Hp
            && After->CentreCm.Equals(At, 1.) && After->SlideLeftCm <= 0.);
    }
    for (FLDCombatBag& Bag : Bags) { if (Bag.bStake) { Bag.ExpiresAtMs = 2500; } }
    FAccess::PendingHits(*F.Driver).Reset();
    F.Now(2500);
    if (!TestTrue(TEXT("The stake ends: ") + Error, FAccess::AdvanceBags(*F.Driver, 2500, Error))) { return false; }
    bGood &= TestTrue(TEXT("without a blast"), !Bags.ContainsByPredicate([](const FLDCombatBag& Bag) { return Bag.bStake; })
        && FAccess::PendingHits(*F.Driver).IsEmpty());
    return bGood;
}

// 炸得更响 (reaction_factor): a reaction its host triggers splashes its share of the primary damage over the bodies within
// its radius.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryLouderReactionTest, "Lockdown.Rules.Combat.Library.LouderReaction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryLouderReactionTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    // The splash reads the bodies around the primary (an area query of the sight world).
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody(), Near = F.AddBody(), Far = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Target, 300, 0);
    F.Place(Near, 300, 150);
    F.Place(Far, 300, 700);
    const TCHAR* Host = TEXT("craft_q_ground");
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_louder_blast"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FString Error;
    if (!TestTrue(TEXT("Water lands: ") + Error, FAccess::ApplyReactionElement(*F.Driver, F.Body(Target), ELDCombatElement::Water,
        Caster, Source, 1000, Error))) { return false; }
    FAccess::PendingHits(*F.Driver).Reset();
    if (!TestTrue(TEXT("Chill freezes it: ") + Error, FAccess::ApplyReactionElement(*F.Driver, F.Body(Target), ELDCombatElement::Chill,
        Caster, Source, 1100, Error))) { return false; }
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const FLDCombatHit* Main = Pending.FindByPredicate([&Target](const FLDCombatHit& Hit)
    { return Hit.Target == Target && Hit.ReactionKind == ELDCombatReaction::Freeze; });
    const FLDCombatHit* Splash = Pending.FindByPredicate([&Near](const FLDCombatHit& Hit) { return Hit.Target == Near; });
    bool bGood = TestTrue(TEXT("The reaction strikes its primary and splashes the body beside it"), Main && Splash);
    if (!bGood) { return false; }
    // build_louder_blast: 60% within 200 cm.
    bGood &= TestEqual(TEXT("at 60% of the primary damage"), Splash->BaseP2, LDCombatElements::ScaledP2(Main->BaseP2, 6000));
    bGood &= TestFalse(TEXT("never past its radius or on the trigger"), Pending.ContainsByPredicate([&Far, &Caster](const FLDCombatHit& Hit)
    { return Hit.Target == Far || Hit.Target == Caster; }));
    return bGood;
}

// 腌入味 (element_keep): an element its host applied stays on the body through the reaction it takes part in; another
// skill's element is consumed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryKeptElementTest, "Lockdown.Rules.Combat.Library.KeptElement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryKeptElementTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Kept = F.AddBody(), Spent = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Kept, 300, 0);
    F.Place(Spent, 300, 900);
    const TCHAR* Host = TEXT("craft_q_ground");
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_long_soak"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    const FLDCombatSourceRef Soaked = SourceOf(ELDCombatSourceKind::Learned, Host);
    const FLDCombatSourceRef Plain = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    FString Error;
    const auto Apply = [&](const FLDCombatBodyRef& On, ELDCombatElement Element, const FLDCombatSourceRef& Via, int64 NowMs)
    { return FAccess::ApplyReactionElement(*F.Driver, F.Body(On), Element, Caster, Via, NowMs, Error); };
    if (!TestTrue(TEXT("The elements land: ") + Error, Apply(Kept, ELDCombatElement::Water, Soaked, 1000)
        && Apply(Spent, ELDCombatElement::Water, Plain, 1000) && Apply(Kept, ELDCombatElement::Chill, Plain, 1100)
        && Apply(Spent, ELDCombatElement::Chill, Plain, 1100))) { return false; }
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    bool bGood = TestTrue(TEXT("Both bodies freeze"), Pending.ContainsByPredicate([&Kept](const FLDCombatHit& Hit)
        { return Hit.Target == Kept && Hit.ReactionKind == ELDCombatReaction::Freeze; })
        && Pending.ContainsByPredicate([&Spent](const FLDCombatHit& Hit)
        { return Hit.Target == Spent && Hit.ReactionKind == ELDCombatReaction::Freeze; }));
    bGood &= TestTrue(TEXT("The host's water stays through the reaction"), F.Body(Kept).ElementMark.Kind == ELDCombatElement::Water);
    bGood &= TestTrue(TEXT("Another skill's water is consumed"), F.Body(Spent).ElementMark.Kind == ELDCombatElement::None);
    // A kept rot through a methane stays under the methane's fire, and a later fire hit leaves it until it lapses.
    const FLDCombatBodyRef Rotted = F.AddBody();
    F.Place(Rotted, -300, 0);
    if (!TestTrue(TEXT("Rot, then fire, then fire again land: ") + Error, Apply(Rotted, ELDCombatElement::Rot, Soaked, 1000)
        && Apply(Rotted, ELDCombatElement::Fire, Plain, 1100))) { return false; }
    bGood &= TestTrue(TEXT("The rot reacts as methane"), Pending.ContainsByPredicate([&Rotted](const FLDCombatHit& Hit)
        { return Hit.Target == Rotted && Hit.ReactionKind == ELDCombatReaction::Methane; }));
    bGood &= TestTrue(TEXT("The kept rot stays through the methane"), F.Body(Rotted).ElementMark.Kind == ELDCombatElement::Rot);
    if (!TestTrue(TEXT("A later fire lands: ") + Error, Apply(Rotted, ELDCombatElement::Fire, Plain, 1200))) { return false; }
    bGood &= TestTrue(TEXT("A later fire leaves the live kept rot"), F.Body(Rotted).ElementMark.Kind == ELDCombatElement::Rot);
    // A kept wet that ferments: the ferment's own strong rot lands in the mark's place (it is not dropped by the lock).
    const FLDCombatBodyRef Fermented = F.AddBody();
    F.Place(Fermented, -300, 600);
    if (!TestTrue(TEXT("Wet, then rot land: ") + Error, Apply(Fermented, ELDCombatElement::Water, Soaked, 1000)
        && Apply(Fermented, ELDCombatElement::Rot, Plain, 1100))) { return false; }
    bGood &= TestTrue(TEXT("The kept wet ferments into the strong rot"), Pending.ContainsByPredicate([&Fermented](const FLDCombatHit& Hit)
        { return Hit.Target == Fermented && Hit.ReactionKind == ELDCombatReaction::Ferment; })
        && F.Body(Fermented).ElementMark.Kind == ELDCombatElement::Rot && F.Body(Fermented).ElementMark.HealCutBp > 0);
    return bGood;
}

// Flight speed is unconditional. Only the push needs a run-up; 手感火热 (Phase 2E) no longer reads the caster's crit chance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryMoveSpeedAndCritTest, "Lockdown.Rules.Combat.Library.MoveSpeedAndCrit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryMoveSpeedAndCritTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody();
    F.Place(Caster, 0, 0);
    const TCHAR* Host = TEXT("craft_q_directional");
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_run_hit"), ELDCardTargetKind::Skill, FName(Host)},
        {TEXT("build_hot_hand"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    F.Body(Caster).AttributeProjection.Final.CritChanceBp = 2500;
    const FLDProjectedAttributes& Final = F.Body(Caster).AttributeProjection.Final;
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, Host, Terms)) { return false; }
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    const double BaseSpeed = Cm(Terms.Target.ProjectileSpeedCmPerSec);
    FLDDemoEffectDefinition& Push = Terms.Values.Effects.AddDefaulted_GetRef();
    Push.Opcode = uint16(ELDDemoEffectOp::Knockback);
    Push.DistanceCm = {300, 1};
    Push.DurationMs = 300;
    Terms.RunUp = {240., 310.};
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FString Error;
    if (!TestTrue(TEXT("The host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Caster).AttributeProjection, Source, Terms, Error)))
    { return false; }
    const double Move = Cm(Final.MoveSpeedCmPerSec);
    bool bGood = TestTrue(TEXT("The caster moves"), Move > 0);
    bGood &= TestTrue(TEXT("The flight adds the caster's move speed"),
        FMath::IsNearlyEqual(Cm(Terms.Target.ProjectileSpeedCmPerSec), BaseSpeed + Move, .02));
    const FLDDemoEffectDefinition* Knock = FindEffect(Terms.Values, ELDDemoEffectOp::Knockback);
    bGood &= TestTrue(TEXT("Full charge uses the speed locked on admission"), Knock && FMath::IsNearlyEqual(Cm(Knock->DistanceCm), 393., .02));
    // Phase 2E 手感火热: no crit chance from the caster any more; its sweet spot crits instead (Cards2E.HitTerms).
    bGood &= TestEqual(TEXT("手感火热 gives the release no crit chance"), Terms.SkillCritChanceBp, int64(0));
    FLDCombatHit Payload;
    if (!TestTrue(TEXT("The release builds: ") + Error, FAccess::BuildPayload(*F.Driver, F.Body(Caster), Source, Terms, F.Foot(Caster),
        Payload, Error))) { return false; }
    bGood &= TestEqual(TEXT("nor do its hits"), Payload.SkillCritChanceBp, int64(0));
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Direction = FVector::ForwardVector;
    if (!FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload, FLDCombatBodyRef(),
        FVector::ZeroVector, F.Foot(Caster), 1000, Error)) { AddError(Error); return false; }
    const TArray<FLDCombatProjectile>& Flights = FAccess::Projectiles(*F.Driver);
    if (!TestTrue(TEXT("A contender launches the directional skill"), Flights.Num() == 1 && Flights[0].bSkillProjectile)) { return false; }
    bGood &= TestEqual(TEXT("The launched flight keeps the speed compiled with 助跑"), Flights[0].SpeedCmPerSec,
        Cm(Terms.Target.ProjectileSpeedCmPerSec), .02);
    return bGood;
}

// Rule 1: push_crash, impact_magic and the knockback's own impact add up (never replace each other); projectile_return makes
// the push come home and the watch keeps the push's flight; projectile_flight_amp turns a knocked body's flight into a crash
// of the skill's own damage package at the amp's share.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryKnockedFlightTest, "Lockdown.Rules.Combat.Library.KnockedFlight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryKnockedFlightTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Target, 300, 0);
    const TCHAR* Host = TEXT("craft_q_directional");
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_let_fly"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, Host, Terms)) { return false; }
    const auto Add = [&Terms](ELDDemoEffectOp Op) -> FLDDemoEffectDefinition&
    {
        FLDDemoEffectDefinition& Effect = Terms.Values.Effects.AddDefaulted_GetRef();
        Effect.Opcode = uint16(Op);
        return Effect;
    };
    FLDDemoEffectDefinition& Push = Add(ELDDemoEffectOp::Knockback);
    Push.DistanceCm = {300, 1};
    Push.DurationMs = 300;
    Push.ExtraDurationMs = 400;
    Push.BaseP2 = 500;
    FLDDemoEffectDefinition& Crash = Add(ELDDemoEffectOp::PushCrash);
    Crash.BaseP2 = 700;
    Crash.DurationMs = 100;
    Crash.SecondaryDurationMs = 200;
    Add(ELDDemoEffectOp::ProjectileReturn);
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatHit Payload;
    FString Error;
    if (!TestTrue(TEXT("The release builds: ") + Error, FAccess::BuildPayload(*F.Driver, F.Body(Caster), Source, Terms, F.Foot(Caster),
        Payload, Error))) { return false; }
    bool bGood = TestEqual(TEXT("push_crash's impact and the knockback's own impact add up"), Payload.KnockbackImpactP2, int64(700 + 500));
    bGood &= TestEqual(TEXT("the longer wall stun stands"), Payload.KnockbackWallStunMs, int64(400));
    bGood &= TestEqual(TEXT("push_crash's body stun stands"), Payload.KnockbackBodyStunMs, int64(100));
    bGood &= TestTrue(TEXT("projectile_return brings the knocked body home"), Payload.bKnockbackReturn);

    FLDCombatHit Pushed = Payload;
    Pushed.HitId = FGuid::NewGuid();
    Pushed.Target = Target;
    Pushed.KnockbackFlownCm = 250;
    if (!TestTrue(TEXT("The push is watched: ") + Error, FAccess::Watch(*F.Driver, F.Actor(Target), F.Body(Target), Pushed, 1000, Error)))
    { return false; }
    const TOptional<FLDCombatKnockbackImpact>& Watched = F.Body(Target).PendingImpact;
    bGood &= TestTrue(TEXT("The watch keeps the push and the distance already flown"), Watched.IsSet() && Watched->bLibrary
        && Watched->Push.IsValid() && Watched->PriorFlownCm == 250 && Watched->PushCm == 300);

    FLDCombatKnockbackImpact Flight;
    Flight.EffectId = FGuid::NewGuid();
    Flight.Holder = Caster;
    Flight.CreditOwner = Caster.Victim.EntityId;
    Flight.PushSource = Source;
    FLDCombatHit Package = FFixture::Hit(Caster, Target, 2000);
    Flight.Push = MakeShared<const FLDCombatHit>(Package);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    bGood &= TestTrue(TEXT("A short flight crashes for nothing: ") + Error, FAccess::FlightCrash(*F.Driver, Flight, Target, 50, Error)
        && Pending.IsEmpty());
    bGood &= TestTrue(TEXT("A long flight crashes: ") + Error, FAccess::FlightCrash(*F.Driver, Flight, Target, 500, Error) && Pending.Num() == 1);
    if (Pending.Num() == 1)
    {
        // build_let_fly: +6% each 100 cm, at most +60%.
        bGood &= TestTrue(TEXT("with the skill's package at the amp's share"), Pending[0].Target == Target && Pending[0].BaseP2 == 2000
            && Pending[0].PackageScaleBp == 3000 && Pending[0].bAddedDamage && Pending[0].FlightDistanceCm == 0);
        const int64 Before = F.Body(Target).Resources.HpP2;
        bGood &= TestTrue(TEXT("The crash settles: ") + Error, F.Flush(Error) && F.Body(Target).Resources.HpP2 < Before);
    }
    return bGood;
}

// 势大力沉 (SKILL.Kinetic*, SKILL.FlightDamageCap): every whole 10% a learned flight's speed stands above its slot's blank adds
// +5% flight damage and +3% first-contact push (at most +20%); what a 非攻击 slot adds to the speed counts for nothing; with
// 让子弹飞 it is one flight multiplier, at most +65%. The speed look reads the whole speed over the blank.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatLibraryKineticFlightTest, "Lockdown.Rules.Combat.Library.KineticFlight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatLibraryKineticFlightTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using ETier = LDSkillCraft::EFlightTier;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoFlightParameters& P = F.Catalog->Get().Parameters.Flight;
    const LDSkillCraft::FKinetic Fast = LDSkillCraft::Kinetic(P, 6400., 4000.);
    bool bGood = TestTrue(TEXT("1.6x the blank: six whole steps, +30% damage, +18% push"),
        Fast.Steps == 6 && Fast.DamageBp == 3000 && Fast.PushBp == 1800);
    bGood &= TestTrue(TEXT("Only whole steps count; at or below the blank nothing"), LDSkillCraft::Kinetic(P, 4399., 4000.).Steps == 0
        && LDSkillCraft::Kinetic(P, 4000., 4000.).Steps == 0 && LDSkillCraft::Kinetic(P, 1400., 4000.).Steps == 0);
    const LDSkillCraft::FKinetic Huge = LDSkillCraft::Kinetic(P, 20000., 4000.);
    bGood &= TestTrue(TEXT("The push stops at +20%, the damage at +65%"), Huge.PushBp == 2000 && Huge.DamageBp == 6500);
    bGood &= TestEqual(TEXT("让子弹飞 +60% and kinetic +30% share the +65% cap"), LDSkillCraft::FlightDamageBp(P, 6000, 3000), int64(6500));
    const auto Tier = [&P](double Speed) { return LDSkillCraft::FlightTierOf(P, Speed, 4000.); };
    bGood &= TestTrue(TEXT("Speed looks: heavy below 0.8x, standard to 1.25x, fast to 1.6x, supersonic from 1.6x"),
        Tier(1400.) == ETier::Heavy && Tier(3199.) == ETier::Heavy && Tier(3200.) == ETier::Standard && Tier(4999.) == ETier::Standard
        && Tier(5000.) == ETier::Fast && Tier(6399.) == ETier::Fast && Tier(6400.) == ETier::Supersonic);

    const TCHAR* Host = TEXT("craft_q_directional");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    for (const bool bLongReach : {false, true})
    for (const bool bNonAttack : {false, true})
    {
        FFixture G;
        if (!G.Init(*this)) { return false; }
        const FLDCombatBodyRef Caster = G.AddBody();
        TArray<FCard> Cards;
        if (bLongReach) { Cards.Add({TEXT("card_long_reach"), ELDCardTargetKind::Skill, FName(Host)}); }
        if (!InstallCards(*this, G, Caster, 6, Cards)) { return false; }
        if (bNonAttack) { G.Body(Caster).AttributeProjection.NonAttackActives.Add(FName(Host)); }
        FLDCombatActiveTerms Terms;
        FString Error;
        if (!ActiveTerms(*this, G, Host, Terms)
            || !TestTrue(TEXT("The host compiles: ") + Error, FAccess::Compile(*G.Driver, G.Body(Caster).AttributeProjection, Source, Terms, Error)))
        { return false; }
        const FString Case = FString::Printf(TEXT("%s%s"), bLongReach ? TEXT("站远点") : TEXT("bare"), bNonAttack ? TEXT(" 战术专精") : TEXT(""));
        bGood &= TestTrue(Case + TEXT(": the blank flies 4,000 cm/s, the cards' speed adds to it and 战术专精 adds none"),
            Terms.BlankFlightCmPerSec == 4000. && FMath::IsNearlyEqual(Cm(Terms.Target.ProjectileSpeedCmPerSec),
                4000. * (1. + (bLongReach ? .6 : 0.)), .01));
        bGood &= TestTrue(Case + TEXT(": the cards' speed is kinetic"),
            Terms.KineticDamageBp == (bLongReach ? 3000 : 0) && Terms.KineticPushBp == (bLongReach ? 1800 : 0));
    }

    // The hit: one flight key, the sum capped.
    for (const bool bLetFly : {false, true})
    {
        FFixture G;
        if (!G.Init(*this)) { return false; }
        const FLDCombatBodyRef Holder = G.AddBody(), Target = G.AddBody();
        TArray<FCard> Cards;
        if (bLetFly) { Cards.Add({TEXT("build_let_fly"), ELDCardTargetKind::Skill, FName(Host)}); }
        if (!InstallCards(*this, G, Holder, 6, Cards)) { return false; }
        FLDCombatHit Hit = FFixture::Hit(Holder, Target, 10000);
        Hit.Source = Source;
        Hit.bDirectAbilityDamage = true;
        Hit.KineticDamageBp = 3000;
        Hit.FlightDistanceCm = 500.;
        // build_let_fly: +6% each 100 cm, at most +60%.
        bGood &= TestEqual(bLetFly ? TEXT("+30% flown and +30% kinetic add") : TEXT("Kinetic alone"), FactorBp(*this, G, Holder, Target, Hit, 1000),
            int64(bLetFly ? 6000 : 3000));
        Hit.FlightDistanceCm = 1000.;
        bGood &= TestEqual(bLetFly ? TEXT("+60% flown and +30% kinetic stop at +65%") : TEXT("Kinetic alone, any distance"),
            FactorBp(*this, G, Holder, Target, Hit, 1000), int64(bLetFly ? 6500 : 3000));
        Hit.bRider = true;
        bGood &= TestEqual(TEXT("A rider takes no flight factor"), FactorBp(*this, G, Holder, Target, Hit, 1000), int64(0));
    }
    return bGood;
}

// Phase 2A slot skeletons: Q/W/E compile their own cooldown, cost, windup and reach (content), each slot's shortest reuse stops
// every refund, cut and refresh, every E release carries its native empowerment, and the blank's own damage reads every stat by
// its invested points.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatSlotSkeletonTest, "Lockdown.Rules.Combat.SlotSkeleton",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatSlotSkeletonTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoContentDefinitions& Content = F.Catalog->Get();
    bool bGood = TestTrue(TEXT("Shortest reuse: Q 1.7 s, W 2.4 s, E 3.5 s, none for the innate dash"),
        LDCombatSourceRules::MinReuseMs(Content, FName(TEXT("craft_q_targeted"))) == 1700
        && LDCombatSourceRules::MinReuseMs(Content, FName(TEXT("craft_w_ground"))) == 2400
        && LDCombatSourceRules::MinReuseMs(Content, FName(TEXT("craft_e_self"))) == 3500
        && LDCombatSourceRules::MinReuseMs(Content, LDCombatSourceRules::InnateDashId()) == 0);
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    const auto Compile = [&](const TCHAR* Host, const FLDAttributeProjection& Projection, FLDCombatActiveTerms& Terms)
    {
        FString Error;
        return ActiveTerms(*this, F, Host, Terms) && TestTrue(FString(Host) + TEXT(" compiles: ") + Error,
            FAccess::Compile(*F.Driver, Projection, SourceOf(ELDCombatSourceKind::Learned, Host), Terms, Error));
    };
    const FLDAttributeProjection Bare;
    FLDCombatActiveTerms Q, W, E;
    if (!Compile(TEXT("craft_q_directional"), Bare, Q) || !Compile(TEXT("craft_w_directional"), Bare, W)
        || !Compile(TEXT("craft_e_directional"), Bare, E)) { return false; }
    bGood &= TestTrue(TEXT("快手·Q: 4.0 s, 20 momentum, windup -15%"), Q.Values.CooldownMs == 4000 && Q.Values.MomentumCostP2 == 2000
        && Q.WindupMs == 170 && !Q.bAceEmpowered);
    bGood &= TestTrue(TEXT("战术·W: 5.5 s, 25 momentum, reach and flight radius +12%"), W.Values.CooldownMs == 5500
        && W.Values.MomentumCostP2 == 2500 && FMath::IsNearlyEqual(Cm(W.Target.RangeCm), 896., .01)
        && FMath::IsNearlyEqual(Cm(W.Target.ProjectileRadiusCm), 61.6, .01));
    bGood &= TestTrue(TEXT("王牌·E: 8.0 s, 35 momentum, its flight x1.3 wide, its reach unchanged"), E.Values.CooldownMs == 8000
        && E.Values.MomentumCostP2 == 3500 && E.bAceEmpowered && FMath::IsNearlyEqual(Cm(E.Target.ProjectileRadiusCm), 55. * 1.3, .01)
        && FMath::IsNearlyEqual(Cm(E.Target.RangeCm), 800., .01));
    // The native empowerment's push pinned on a wall upgrades to a true stun (WallImpactOutcome); another slot's push only pins.
    FLDAttributeProjection Heavy;
    for (const TCHAR* Host : {TEXT("craft_q_directional"), TEXT("craft_e_directional")})
    {
        FLDInstalledCardTerm& Term = Heavy.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = FName(TEXT("build_heavy"));
        Term.Serial = uint16(Heavy.InstalledCards.Num());
        Term.TargetKind = ELDCardTargetKind::Skill;
        Term.Active = FName(Host);
        Term.Level = 1;
    }
    if (!Compile(TEXT("craft_q_directional"), Heavy, Q) || !Compile(TEXT("craft_e_directional"), Heavy, E)) { return false; }
    const FLDDemoEffectDefinition* QPush = FindEffect(Q.Values, ELDDemoEffectOp::Knockback);
    const FLDDemoEffectDefinition* EPush = FindEffect(E.Values, ELDDemoEffectOp::Knockback);
    bGood &= TestTrue(TEXT("王牌·E's push stuns 0.65 s on a wall (Review1-A), 快手·Q's keeps its authored wall stun"), QPush && EPush
        && Content.Parameters.Slots.AceWallStunMs == 650
        && EPush->ExtraDurationMs == FMath::Max<int64>(QPush->ExtraDurationMs, 650) && QPush->ExtraDurationMs < 650
        && LDCombatSourceRules::WallImpactOutcome(Content.Parameters.Grammar, 120., EPush->ExtraDurationMs).StunMs == 650
        && LDCombatSourceRules::WallImpactOutcome(Content.Parameters.Grammar, 120., QPush->ExtraDurationMs).StunMs == 0);

    // 白板五维线性共鸣: every invested point is worth SKILL.BlankScale<Stat>PerPoint of ability power to the blank's own share
    // (ap_ratio 1.0 on the Q flight); the ability power no brains point explains (kill growth) still counts.
    const auto Scaled = [&](std::initializer_list<TPair<ELDMilestoneStat, int32>> Points, int64 APP2, int64& OutBaseP2, int64& OutRatioBp)
    {
        FLDAttributeProjection Projection;
        Projection.Final.APP2 = APP2;
        for (const TPair<ELDMilestoneStat, int32>& Row : Points) { Projection.StatPoints.Points[int32(Row.Key)] = Row.Value; }
        FLDCombatActiveTerms Terms;
        if (!Compile(TEXT("craft_q_directional"), Projection, Terms)) { return false; }
        const FLDDemoEffectDefinition* Damage = FindEffect(Terms.Values, ELDDemoEffectOp::Damage);
        OutBaseP2 = Damage ? Damage->BaseP2 : -1;
        OutRatioBp = Damage ? Damage->APRatioBp : -1;
        return Damage != nullptr;
    };
    int64 Base = 0, Ratio = 0;
    using S = ELDMilestoneStat;
    if (!Scaled({}, 0, Base, Ratio)) { return false; }
    bGood &= TestTrue(TEXT("No point, no ability power: the blank's 100 alone, its ap_ratio moved into the term"), Base == 10000 && Ratio == 0);
    // 2026-12-21 数值重审: the five weights differ (physique 2, thick skin 3, strength 9, brains 10, agility 9).
    struct FScaleCase { const TCHAR* What; int32 Case; int64 BaseP2; };
    for (const FScaleCase& Case : {FScaleCase{TEXT("Ten brains points (+100)"), 0, 20000}, {TEXT("Ten strength points (+90)"), 1, 19000},
        {TEXT("Five and five (+95)"), 2, 19500}, {TEXT("Two of each (+66)"), 3, 16600}})
    {
        bool bOk = false;
        switch (Case.Case)
        {
        case 0: bOk = Scaled({{S::Brains, 10}}, 6000, Base, Ratio); break;
        case 1: bOk = Scaled({{S::Strength, 10}}, 0, Base, Ratio); break;
        case 2: bOk = Scaled({{S::Strength, 5}, {S::Brains, 5}}, 3000, Base, Ratio); break;
        default: bOk = Scaled({{S::Physique, 2}, {S::ThickSkin, 2}, {S::Strength, 2}, {S::Brains, 2}, {S::Agility, 2}}, 1200, Base, Ratio); break;
        }
        bGood &= TestTrue(FString(Case.What) + TEXT(" scale the blank by their own weights"), bOk && Base == Case.BaseP2 && Ratio == 0);
    }
    if (!Scaled({{S::Physique, 3}}, 1500, Base, Ratio)) { return false; }
    bGood &= TestTrue(TEXT("Three physique points and kill-growth power add up linearly (+6 + 15)"), Base == 10000 + 600 + 1500);

    // The shortest reuse holds against a 95% hit refund, a further haste cut and a refresh; without it the refund goes through.
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody();
    for (const bool bFloor : {true, false})
    {
        F.Now(10000);
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
        Record.Tracks.Reset();
        FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
        Track.Kind = ELDCombatSourceKind::Learned;
        Track.DefinitionId = FName(TEXT("craft_q_directional"));
        Track.ReadyAtMs = 14000;
        Track.LastDurationMs = 4000;
        Track.ReuseFloorAtMs = bFloor ? 11700 : 0;
        TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
        Ledger->HitRefundBp = 9500;
        FLDCombatHit Hit = FFixture::Hit(Holder, Target, 500);
        Hit.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
        Hit.bDirectAbilityDamage = true;
        Hit.CastLedger = Ledger;
        FString Error;
        if (!TestTrue(TEXT("The refunding hit applies: ") + Error, F.Apply(Hit, Error))) { return false; }
        const FLDCombatTrack& After = Record.Tracks[0];
        bGood &= TestEqual(bFloor ? TEXT("A 95% refund stops at release + 1.7 s") : TEXT("Without a floor the refund cuts 95%"),
            After.ReadyAtMs, int64(bFloor ? 11700 : 10200));
        if (!bFloor) { continue; }
        Record.Tracks[0].CutReadyAt(10000, 2000);
        Record.Tracks[0].RefreshReadyAt(10000);
        bGood &= TestEqual(TEXT("A haste cut and a refresh on top stay at the floor"), Record.Tracks[0].ReadyAtMs, int64(11700));
    }
    return bGood;
}

// Phase 2C 重推钉墙壁咚: a push a wall stops with at least COMBAT.PinMinRemainingCm left pins its body (impact damage, its push
// window held COMBAT.PinSec longer) without a Stun, a diminishing step or the control budget; only an upgrade source (拿你当
// 球踢, 王牌·E, the reworked 千斤重锤's hook) stuns instead. The delivery read is covered by TurfRush.DeliveryCards.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatWallPinTest, "Lockdown.Rules.Combat.WallPin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatWallPinTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoGrammarParameters& G = F.Catalog->Get().Parameters.Grammar;
    using LDCombatSourceRules::WallImpactOutcome;
    bool bGood = TestTrue(TEXT("80 cm left pins 0.25 s, 79 cm does nothing"), !WallImpactOutcome(G, 79., 0).bPinned
        && WallImpactOutcome(G, 80., 0).bPinned && WallImpactOutcome(G, 80., 0).PinMs == 250 && WallImpactOutcome(G, 80., 0).StunMs == 0);
    bGood &= TestTrue(TEXT("An upgrade stuns instead of pinning, and still needs the 80 cm"), WallImpactOutcome(G, 200., 600).StunMs == 600
        && WallImpactOutcome(G, 200., 600).PinMs == 0 && !WallImpactOutcome(G, 40., 600).bPinned && WallImpactOutcome(G, 40., 600).StunMs == 0);
    bGood &= TestEqual(TEXT("The impact: 30 + 30% of the pusher's AD"), LDCombatSourceRules::PinImpactP2(G, 10000), int64(3000 + 3000));
    {
        using LDCombatSourceRules::WallSurfaceOf;
        const TArray<FName> NoTags;
        const TArray<FName> RailTag={FName(TEXT("Static")), FName(TEXT("LDSurface:Rail"))};
        const TArray<FName> ConcreteTag={FName(TEXT("ldsurface:concrete"))};
        bGood &= TestTrue(TEXT("Material classes: a creation first, whatever its mesh or tags"),
            WallSurfaceOf(true, TEXT("SM_QD_Church_Fence"), RailTag) == ELDWallSurface::Creation
            && WallSurfaceOf(true, TEXT(""), NoTags) == ELDWallSurface::Creation);
        bGood &= TestTrue(TEXT("Masonry, stone, ground and nameless blockers are concrete"),
            WallSurfaceOf(false, TEXT("SM_QD_B_LaneHouse"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT("SM_QD_School_BoundaryWall"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT("SM_QD_StreetPark_StoneBollard"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT("SM_QD_UrbanRock_F_UrbanButtress"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT("SM_EM_Cube"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT(""), NoTags) == ELDWallSurface::Concrete);
        bGood &= TestTrue(TEXT("Metal by whole words of the mesh name: fence, gate, lamp, hoop, container, ship, guardrail"),
            WallSurfaceOf(false, TEXT("SM_QD_Church_Fence"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_School_OpenIronGate"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_StreetPark_HeritageLamp"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_School_BasketballHoop"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_Container_Blue"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_HarborShip_L1"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_GuardRail_A"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_RAILING"), NoTags) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_Breakable_Van_Ivory"), NoTags) == ELDWallSurface::Rail);
        bGood &= TestTrue(TEXT("Only whole words count: trail, hardship, polestar stay concrete"),
            WallSurfaceOf(false, TEXT("SM_Trail_Edge"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT("SM_Hardship_Wall"), NoTags) == ELDWallSurface::Concrete
            && WallSurfaceOf(false, TEXT("SM_Polestar_Plinth"), NoTags) == ELDWallSurface::Concrete);
        bGood &= TestTrue(TEXT("An explicit LDSurface tag overrides the mesh name either way"),
            WallSurfaceOf(false, TEXT("SM_QD_B_LaneHouse"), RailTag) == ELDWallSurface::Rail
            && WallSurfaceOf(false, TEXT("SM_QD_Church_Fence"), ConcreteTag) == ELDWallSurface::Concrete);
    }

    // The upgrade sources on a release's payload: 拿你当球踢's 0.6 s, 王牌·E's 0.5 s; a plain heavy push carries none.
    const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Target, 300, 0);
    const auto PayloadWallStun = [&](const TCHAR* Host, const TCHAR* Card, int64& OutMs)
    {
        FLDAttributeProjection Projection;
        FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = FName(Card);
        Term.Serial = 1;
        Term.TargetKind = ELDCardTargetKind::Skill;
        Term.Active = FName(Host);
        Term.Level = 1;
        FLDCombatActiveTerms Terms;
        FLDCombatHit Payload;
        FString Error;
        const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        if (!ActiveTerms(*this, F, Host, Terms) || !FAccess::Compile(*F.Driver, Projection, Source, Terms, Error)
            || !FAccess::BuildPayload(*F.Driver, F.Body(Caster), Source, Terms, F.Foot(Caster), Payload, Error))
        { AddError(FString(Host) + TEXT(" + ") + Card + TEXT(": ") + Error); return false; }
        OutMs = Payload.KnockbackWallStunMs;
        return true;
    };
    int64 BallKick = -1, Ace = -1, Plain = -1;
    if (!PayloadWallStun(TEXT("craft_q_directional"), TEXT("build_ball_kick"), BallKick)
        || !PayloadWallStun(TEXT("craft_e_directional"), TEXT("build_heavy"), Ace)
        || !PayloadWallStun(TEXT("craft_q_directional"), TEXT("build_heavy"), Plain)) { return false; }
    bGood &= TestTrue(TEXT("拿你当球踢 upgrades 0.6 s, 王牌·E 0.65 s, a plain push only pins"), BallKick == 600 && Ace == 650 && Plain == 0);
    FLDCombatHit Mallet;
    Mallet.UpgradeWallPin(600);
    Mallet.UpgradeWallPin(400);
    bGood &= TestEqual(TEXT("The hook keeps the longer upgrade (the reworked 千斤重锤's third punch)"), Mallet.KnockbackWallStunMs, int64(600));

    // A pin on a body: its push window holds 0.25 s longer, the impact queues, and nothing commits a control.
    FLDBodyCombatState& Body = F.Body(Target);
    const FGuid PushId = FGuid::NewGuid();
    FLDCombatRoot& Window = Body.Knockbacks.AddDefaulted_GetRef();
    Window.EffectId = PushId;
    Window.SourceEntity = Caster.Victim.EntityId;
    Window.ExpiresAtMs = 1100;
    FLDCombatKnockbackImpact Impact;
    Impact.EffectId = PushId;
    Impact.Holder = Caster;
    Impact.CreditOwner = Caster.Victim.EntityId;
    Impact.PushSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    Impact.HolderADP2 = 10000;
    F.Now(1000);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    FString Error;
    const FLDHardControlChain ChainBefore = Body.HardControl;
    const int32 BudgetBefore = Body.ControlBudget.Landed.Num();
    if (!TestTrue(TEXT("A short push into a wall: ") + Error, FAccess::PinOnWall(*F.Driver, Body, F.Actor(Target), Impact, 60., ELDWallSurface::Concrete,
        1000, Error))) { return false; }
    bGood &= TestTrue(TEXT("With 60 cm left nothing happens"), Pending.IsEmpty() && Window.ExpiresAtMs == 1100 && Body.PinnedUntilMs == 0);
    if (!TestTrue(TEXT("A long push into a wall: ") + Error, FAccess::PinOnWall(*F.Driver, Body, F.Actor(Target), Impact, 120., ELDWallSurface::Rail,
        1000, Error))) { return false; }
    const FLDCombatRoot* Held = Body.Knockbacks.FindByPredicate([&PushId](const FLDCombatRoot& Row) { return Row.EffectId == PushId; });
    bGood &= TestTrue(TEXT("The pin holds the push window to now + 0.25 s"), Held && Held->ExpiresAtMs == 1250 && Body.PinnedUntilMs == 1250);
    // The death recap's control log keeps the pin's held time as a knockback from the pusher (ST-03 被控).
    const FLDControlSample* PinLog = Body.ControlLog.FindByPredicate([](const FLDControlSample& Each) { return Each.Kind == uint8(ELDControlKind::Knockback); });
    bGood &= TestTrue(TEXT("The pin's 0.25 s enters the control log, credited to the pusher"), Body.ControlLog.Num() == 1 && PinLog
        && PinLog->AtMs == 1000 && PinLog->DurationMs == 250 && PinLog->Contender == Caster.Victim.EntityId);
    bGood &= TestTrue(TEXT("Its impact queues, without a stun"), Pending.Num() == 1 && Pending[0].BaseP2 == 6000 && Pending[0].StunDurationMs == 0
        && Pending[0].bAddedDamage && Pending[0].Target == Target);
    const int64 HpBefore = Body.Resources.HpP2;
    bGood &= TestTrue(TEXT("The impact lands: ") + Error, F.Flush(Error) && Body.Resources.HpP2 < HpBefore);
    bGood &= TestTrue(TEXT("Not a Stun: no stun row, no diminishing step, no budget entry"), Body.Stuns.IsEmpty()
        && Body.HardControl.Count == ChainBefore.Count && Body.ControlBudget.Landed.Num() == BudgetBefore);
    // A pull or the body's own move never pins.
    FLDCombatHit Pull;
    Pull.bKnockbackPull = true;
    FLDCombatKnockbackImpact Pulled = Impact;
    Pulled.Push = MakeShared<const FLDCombatHit>(Pull);
    bGood &= TestTrue(TEXT("A pull into a wall does not pin"), FAccess::PinOnWall(*F.Driver, Body, F.Actor(Target), Pulled, 300.,
        ELDWallSurface::Concrete, 1000, Error) && Pending.IsEmpty());
    // An upgrade source stuns through the control path.
    FLDCombatKnockbackImpact Upgraded = Impact;
    Upgraded.WallStunMs = 600;
    if (!TestTrue(TEXT("An upgraded push into a wall: ") + Error, FAccess::PinOnWall(*F.Driver, Body, F.Actor(Target), Upgraded, 120.,
        ELDWallSurface::Creation, 1000, Error))) { return false; }
    bGood &= TestTrue(TEXT("The upgrade queues its impact and a 0.6 s stun"), Pending.Num() == 2
        && Pending.ContainsByPredicate([](const FLDCombatHit& Hit) { return Hit.StunDurationMs == 600; }));
    bGood &= TestTrue(TEXT("The stun lands as a true Stun: ") + Error, F.Flush(Error) && !Body.Stuns.IsEmpty());
    return bGood;
}

// Phase 2C 重招亮牌承诺窗: a heavy move (hard control, a long grab or any 王牌·E release) winds up at least its carrier's window
// (a flight 0.35 s, a ground or self area 0.45 s, a locked target 0.5 s) and its public look carries the Commit marks; its
// danger frame is crimson for a control and burnt orange otherwise, dims beyond 4 m of the local body and lifts 4 cm.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatHeavyMoveCommitTest, "Lockdown.Rules.Combat.HeavyMoveCommit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatHeavyMoveCommitTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoContentParameters& P = F.Catalog->Get().Parameters;
    const auto Compiled = [&](const TCHAR* Host, TArray<const TCHAR*> Cards, FLDCombatActiveTerms& Terms)
    {
        FLDAttributeProjection Projection;
        for (const TCHAR* Card : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = FName(Card);
            Term.Serial = uint16(Projection.InstalledCards.Num());
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = FName(Host);
            Term.Level = 1;
        }
        FString Error;
        return ActiveTerms(*this, F, Host, Terms) && TestTrue(FString(Host) + TEXT(" compiles: ") + Error,
            FAccess::Compile(*F.Driver, Projection, SourceOf(ELDCombatSourceKind::Learned, Host), Terms, Error));
    };
    FLDCombatActiveTerms Bare, Pushed, Shoved, Locked, Ground, Ace;
    if (!Compiled(TEXT("craft_q_directional"), {}, Bare) || !Compiled(TEXT("craft_q_directional"), {TEXT("build_heavy")}, Pushed)
        || !Compiled(TEXT("craft_q_targeted"), {TEXT("build_heavy"), TEXT("build_heavy")}, Shoved)
        || !Compiled(TEXT("craft_q_targeted"), {TEXT("build_snare")}, Locked) || !Compiled(TEXT("craft_w_ground"), {TEXT("build_snare")}, Ground)
        || !Compiled(TEXT("craft_e_directional"), {}, Ace)) { return false; }
    bool bGood = TestEqual(TEXT("An ordinary Q keeps its 0.17 s windup"), Bare.WindupMs, int64(170));
    // Review1-A: the commitment threshold is COMBAT.CommitDisplaceCm 320 cm, not the threat look's 150 cm.
    bGood &= TestTrue(TEXT("The push threshold is data, apart from the threat look's"),
        P.Grammar.CommitDisplaceCm.Numerator == 320 * P.Grammar.CommitDisplaceCm.Denominator
        && P.ThreatDisplaceCm.Numerator == 150 * P.ThreatDisplaceCm.Denominator);
    bGood &= TestEqual(TEXT("A 200 cm push on a flight keeps the quick windup"), Pushed.WindupMs, Bare.WindupMs);
    bGood &= TestEqual(TEXT("Two 重击 on a lock (330 cm) commit 0.5 s"), Shoved.WindupMs, int64(500));
    bGood &= TestEqual(TEXT("A locked stun commits 0.5 s"), Locked.WindupMs, int64(500));
    bGood &= TestTrue(TEXT("A ground stun commits at least 0.45 s"), Ground.WindupMs >= 450);
    bGood &= TestTrue(TEXT("Any 王牌·E release commits its carrier's window"), Ace.bAceEmpowered && Ace.WindupMs == 350);
    bGood &= TestTrue(TEXT("The windows are data"), LDCombatSourceRules::CommitWindowMs(P.Grammar, ELDDemoTargetMode::DirectionProjectile) == 350
        && LDCombatSourceRules::CommitWindowMs(P.Grammar, ELDDemoTargetMode::Self) == 450
        && LDCombatSourceRules::CommitWindowMs(P.Grammar, ELDDemoTargetMode::Unit) == 500
        && LDCombatSourceRules::CommitWindowMs(P.Grammar, ELDDemoTargetMode::DirectionDash) == 0);

    // The public look: Commit on every heavy move, CommitControl on a hard control; a 王牌·E without control is high damage. A
    // 200 cm push keeps its heavy threat tier (the 150 cm look) but is no heavy move: no Commit mark, no danger frame.
    const LDCastLook::FThreatTerms Threat = LDCastLook::ThreatTermsOf(P, 1, 0, 0, 0);
    const FLDObservedCastView Plain = LDCastLook::Compose(Bare.Target, Bare.Values, 10000, {}, Threat);
    const FLDObservedCastView Light = LDCastLook::Compose(Pushed.Target, Pushed.Values, 10000, {}, Threat);
    const FLDObservedCastView Push = LDCastLook::Compose(Shoved.Target, Shoved.Values, 10000, {}, Threat);
    const FLDObservedCastView AceLook = LDCastLook::Compose(Ace.Target, Ace.Values, 10000, {}, Threat, {}, false, true);
    bGood &= TestTrue(TEXT("Only heavy moves are marked"), !LDCastLook::Marks(Plain, LDCastLook::Commit)
        && !LDCastLook::Marks(Light, LDCastLook::Commit) && LDCastLook::TierOf(Light) == LDCastLook::ETier::Heavy
        && LDCastLook::Marks(Light, LDCastLook::Displace)
        && LDCastLook::Marks(Push, LDCastLook::Commit) && LDCastLook::Marks(Push, LDCastLook::CommitControl)
        && LDCastLook::Marks(AceLook, LDCastLook::Commit) && !LDCastLook::Marks(AceLook, LDCastLook::CommitControl));
    const LDCastLook::FDangerTerms Danger = LDCastLook::DangerTermsOf(P);
    const LDCastLook::FDangerFrame Near = LDCastLook::DangerFrameOf(Push, false, 300., Danger);
    const LDCastLook::FDangerFrame Far = LDCastLook::DangerFrameOf(Push, false, 500., Danger);
    const LDCastLook::FDangerFrame Own = LDCastLook::DangerFrameOf(Push, true, 900., Danger);
    const LDCastLook::FDangerFrame Hot = LDCastLook::DangerFrameOf(AceLook, false, 100., Danger);
    bGood &= TestTrue(TEXT("A control frame is crimson, a high-damage one burnt orange, an ordinary cast or push has none"),
        Near.bFrame && Near.Ink == LDCastLook::CrimsonInk() && Hot.bFrame && Hot.Ink == LDCastLook::BurntOrangeInk()
        && !LDCastLook::DangerFrameOf(Plain, false, 100., Danger).bFrame && !LDCastLook::DangerFrameOf(Light, false, 100., Danger).bFrame);
    bGood &= TestTrue(TEXT("Beyond 4 m another body's frame dims and mutes; near or own it does not"), !Near.bMuted && Near.Opacity == 1.f
        && Far.bMuted && FMath::IsNearlyEqual(Far.Opacity, .4f) && !Own.bMuted && Own.Opacity == 1.f);
    bGood &= TestTrue(TEXT("The frame lifts 4 cm over the ground ink"), FMath::IsNearlyEqual(Near.LiftCm, 4.));
    return bGood;
}

// P3-C 重招豁免: a far caster's frame dims and mutes only while the local hit body stands more than 150 cm clear of the release's
// actual danger shape (the signed distance, 0 inside); the centre of a big landing far from its caster, 140 cm outside its
// edge and a flight band over the body keep full alarm, 4 m outside dims as before.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCastLookDangerReachTest, "Lockdown.Rules.Combat.HeavyMoveDangerReach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCastLookDangerReachTest::RunTest(const FString&)
{
    LDCastLook::FDangerTerms Terms;
    Terms.FarCm = 400.;
    Terms.FarDim = .4f;
    Terms.LiftCm = 4.;
    const auto Heavy = [](ELDDemoTargetMode Mode, uint16 Reach, uint16 Width)
    {
        FLDObservedCastView Cast;
        Cast.Delivery = uint8(Mode) + 1;
        Cast.Threat = uint8(LDCastLook::Commit | LDCastLook::CommitControl);
        Cast.Tier = uint8(LDCastLook::ETier::Heavy);
        Cast.ReachCm = Reach;
        Cast.WidthCm = Width;
        return Cast;
    };
    const FVector Caster(0., 0., 0.), Facing(1., 0., 0.), Landed(600., 0., 0.);
    const double Body = LDCastLook::LocalBodyRadiusCm;
    const FLDObservedCastView Landing = Heavy(ELDDemoTargetMode::GroundPoint, 900, 300);
    const LDCastLook::FDangerShape Circle = LDCastLook::DangerShapeOf(Landing, Caster, Facing, &Landed);
    const auto Frame = [&](const FLDObservedCastView& Cast, const LDCastLook::FDangerShape& Shape, const FVector& Feet)
    {
        LDCastLook::FDangerProbe Probe;
        Probe.CasterCm = FVector::Dist2D(Feet, Caster);
        Probe.ClearanceCm = LDCastLook::DangerClearanceCm(Shape, Feet, Body);
        return LDCastLook::DangerFrameOf(Cast, false, Probe, Terms);
    };
    bool bGood = TestTrue(TEXT("The centre of a big circle is inside it (0)"),
        FMath::IsNearlyZero(LDCastLook::DangerClearanceCm(Circle, Landed, Body)));
    const LDCastLook::FDangerFrame Centre = Frame(Landing, Circle, Landed);
    bGood &= TestTrue(TEXT("6 m from its caster, the circle's centre keeps the full-bright frame and its charge"),
        Centre.bFrame && !Centre.bMuted && Centre.Opacity == 1.f);
    const FVector Edge140 = Landed + FVector(300. + Body + 140., 0., 0.);
    bGood &= TestTrue(TEXT("140 cm outside the edge is 140 cm clear"), FMath::IsNearlyEqual(LDCastLook::DangerClearanceCm(Circle, Edge140, Body), 140., 1e-6));
    const LDCastLook::FDangerFrame Near = Frame(Landing, Circle, Edge140);
    bGood &= TestTrue(TEXT("Within 150 cm of the edge the frame is never dimmed or muted"), !Near.bMuted && Near.Opacity == 1.f);
    const LDCastLook::FDangerFrame Far = Frame(Landing, Circle, Landed + FVector(300. + Body + 400., 0., 0.));
    bGood &= TestTrue(TEXT("4 m outside the edge with its caster far it dims and mutes as before"), Far.bMuted && FMath::IsNearlyEqual(Far.Opacity, .4f));
    LDCastLook::FDangerProbe Own;
    Own.CasterCm = 2000.;
    Own.ClearanceCm = 2000.;
    bGood &= TestFalse(TEXT("The own frame never dims"), LDCastLook::DangerFrameOf(Landing, true, Own, Terms).bMuted);

    // A flight band over the body, however far down its path, keeps the alarm; beside the band it does not.
    const FLDObservedCastView Flight = Heavy(ELDDemoTargetMode::DirectionProjectile, 1200, 40);
    const LDCastLook::FDangerShape Path = LDCastLook::DangerShapeOf(Flight, Caster, Facing);
    bGood &= TestTrue(TEXT("A flight path covering the body exempts it"), !Frame(Flight, Path, FVector(1000., 50., 0.)).bMuted);
    bGood &= TestTrue(TEXT("6 m beside the path it dims"), Frame(Flight, Path, FVector(700., 600., 0.)).bMuted);
    // Only the caster's distance known: the release's envelope decides, so a path that may cover the body never mutes.
    bGood &= TestTrue(TEXT("Within a flight's envelope the caster's distance alone never mutes"),
        !LDCastLook::DangerFrameOf(Flight, false, 1000., Terms).bMuted && LDCastLook::DangerFrameOf(Flight, false, 1700., Terms).bMuted);
    // A charge path sweeps at least the body's width; a cone its sector.
    const FLDObservedCastView Charge = Heavy(ELDDemoTargetMode::DirectionDash, 800, 0);
    bGood &= TestTrue(TEXT("A charge path through the body covers it"),
        FMath::IsNearlyZero(LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Charge, Caster, Facing), FVector(500., 40., 0.), Body)));
    const FLDObservedCastView Cone = Heavy(ELDDemoTargetMode::DirectionCone, 500, 0);
    const LDCastLook::FDangerShape Sector = LDCastLook::DangerShapeOf(Cone, Caster, Facing);
    bGood &= TestTrue(TEXT("Inside a cone is 0, behind it is clear"),
        FMath::IsNearlyZero(LDCastLook::DangerClearanceCm(Sector, FVector(300., 100., 0.), Body))
        && LDCastLook::DangerClearanceCm(Sector, FVector(-600., 0., 0.), Body) > 500.);
    // A locked target reaches only its locked observer.
    const FLDObservedCastView Lock = Heavy(ELDDemoTargetMode::Unit, 700, 0);
    bGood &= TestTrue(TEXT("A lock covers only the body it locks"),
        FMath::IsNearlyZero(LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Lock, Caster, Facing, nullptr, true), FVector(650., 0., 0.), Body))
        && LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Lock, Caster, Facing), FVector(650., 0., 0.), Body) > LDCastLook::DangerNearCm);
    // P4 A6: a C-12 lock on the local body counts as inside for every delivery, so a far locked heavy move is never muted,
    // and the lock is read from the observer's frame by the caster's unit handle alone.
    const FVector FarBehind(-900., 0., 0.);
    LDCastLook::FDangerProbe Locked;
    Locked.CasterCm = FVector::Dist2D(FarBehind, Caster);
    Locked.ClearanceCm = LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Cone, Caster, Facing, nullptr, true), FarBehind, Body);
    bGood &= TestTrue(TEXT("A far heavy cone locked on the local body is inside and keeps its full alarm"),
        FMath::IsNearlyZero(Locked.ClearanceCm) && !LDCastLook::DangerFrameOf(Cone, false, Locked, Terms).bMuted
        && LDCastLook::DangerFrameOf(Cone, false, Locked, Terms).Opacity == 1.f);
    bGood &= TestTrue(TEXT("The same cone without the lock dims and mutes 9 m behind its caster"),
        Frame(Cone, Sector, FarBehind).bMuted);
    FLDWorldView View;
    const FGuid LockingCaster = FGuid::NewGuid(), OtherCaster = FGuid::NewGuid();
    FLDObservedIncomingLock Incoming;
    Incoming.SourceHandle = LockingCaster;
    View.IncomingLocks.Add(Incoming);
    bGood &= TestTrue(TEXT("Only the caster whose handle the frame's incoming locks name locks the observer"),
        LDCastLook::LocksObserver(View, LockingCaster) && !LDCastLook::LocksObserver(View, OtherCaster)
        && !LDCastLook::LocksObserver(View, FGuid()));
    return bGood;
}

// ---- The skill-combination release matrix: every crafted Q delivery with every build card the install rule lets it hold (one
// copy and stacked to the workshop capacity), the pairs that share composed or released state, and a pairwise covering set
// of the rest, each through the real ReleaseAbility in an open field with a legal target in reach.
namespace LDBuildPrimitivesTests
{
namespace ReleaseMatrix
{
// The AddCopy case group a payload op merges in (one id per case of its switch), or -1 when AddCopy skips it.
int32 CopyGroup(const FLDDemoEffectDefinition& Effect)
{
    using EOp = ELDDemoEffectOp;
    switch (Effect.GetOp())
    {
    // A craft_cost row merges into the host's one bound row only when it binds health or a self slow.
    case EOp::CraftCost: return Effect.RatioBp > 0 || Effect.SecondaryRatioBp > 0 || Effect.MultiplierBp > 0 ? 1 : -1;
    case EOp::Damage: return 3;
    case EOp::ZoneDamage: return 4;
    case EOp::Shield: return 5;
    case EOp::Heal: return 6;
    case EOp::Burn: case EOp::Breach: case EOp::ZoneBurn: return 7;
    case EOp::Slow: return 8;
    case EOp::Stun: return 9;
    case EOp::Knockback: return 10;
    case EOp::Pull: return 11;
    case EOp::DashBack: return 12;
    case EOp::Dash: return 13;
    case EOp::SelfBuff: return 14;
    case EOp::HpDamage: return 15;
    case EOp::ChainBounce: return 16;
    case EOp::ProjectilePierce: return 17;
    case EOp::MomentumGain: return 18;
    case EOp::MomentumSteal: return 19;
    case EOp::Rot: return 20;
    case EOp::Zone: return 21;
    case EOp::ZoneSlow: return 22;
    case EOp::Bag: return 23;
    case EOp::ContactTrap: return 24;
    case EOp::Flight: return 25;
    case EOp::WallBounce: return 26;
    case EOp::ControlGuard: return 27;
    case EOp::AllIn: return 28;
    case EOp::SlideOn: return 29;
    case EOp::LockBreak: return 30;
    case EOp::ImpactMagic: case EOp::TallyDouble: case EOp::PushCrash:
    case EOp::PushTransfer: case EOp::PushRebound: case EOp::Tether: case EOp::ProjectileFan: case EOp::Tape:
    case EOp::Demolish: case EOp::EscortBag: case EOp::Leap: case EOp::Flop: case EOp::LowHpAmp:
    case EOp::GroundMark: case EOp::Charge:
    case EOp::ShieldStore: case EOp::ZoneAttach: case EOp::CreationBurst: case EOp::ShareYield:
    case EOp::LinkLine: case EOp::Tab: case EOp::BlinkBack:
        return 31;
    case EOp::Bleed: return 32;
    case EOp::ReflectStance: return 33;
    case EOp::DisplaceResist: return 34;
    case EOp::HomeTurf: return 35;
    default: return LDSkillCraft::IsPayloadOp(Effect.GetOp()) ? 36 : -1;
    }
}

// The release branches ReleaseAbility and StartSkillDelivery take for an op (several cards on one branch share its state).
void ReleaseBranches(ELDDemoEffectOp Op, TArray<int32>& Out)
{
    using EOp = ELDDemoEffectOp;
    switch (Op)
    {
    case EOp::Dash: case EOp::DashBack: Out.AddUnique(101); break;
    case EOp::Leap: Out.AddUnique(102); break;
    case EOp::Swap: Out.AddUnique(103); break;
    case EOp::Bag: Out.AddUnique(104); Out.AddUnique(106); break;
    case EOp::EscortBag: Out.AddUnique(104); break;
    case EOp::ContactTrap: Out.AddUnique(105); Out.AddUnique(106); break;
    case EOp::ImpactMagic: case EOp::Demolish: Out.AddUnique(106); break;
    case EOp::Flight: case EOp::ProjectilePierce: case EOp::ProjectileReturn: case EOp::WallBounce: case EOp::ProjectileFan:
    case EOp::ProjectileCarry:
        Out.AddUnique(107); break;
    case EOp::Damage: Out.AddUnique(108); break;
    default: break;
    }
}

TArray<int32> SharedState(const FLDDemoCardDefinition& Card)
{
    TArray<int32> Out;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        if (const int32 Group = CopyGroup(Effect); Group >= 0) { Out.AddUnique(Group); }
        ReleaseBranches(Effect.GetOp(), Out);
    }
    return Out;
}

bool HasOp(TConstArrayView<const FLDDemoCardDefinition*> Cards, ELDDemoEffectOp Op)
{
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (Card->Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; })) { return true; }
    }
    return false;
}

FString Names(TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    FString Out;
    for (const FLDDemoCardDefinition* Card : Cards) { Out += (Out.IsEmpty() ? TEXT("") : TEXT(" + ")) + Card->Id; }
    return Out.IsEmpty() ? FString(TEXT("(no card)")) : Out;
}

struct FRun
{
    FFixture& F;
    ALDPlayerController* Controller = nullptr;
    const FLDDemoContentDefinitions& Defs;
    uint8 Level = 1;
    int32 Capacity = 0;
    FLDCombatBodyRef Caster, Target;
    int64 NowMs = 100000;
    // The caster's facing after placement, and the pointer heading a self release was pressed with (zero: none).
    double CasterYaw = 0.;
    FVector SelfPointer = FVector::ZeroVector;
    int32 Releases = 0, ExpectedRefusals = 0;
    // Optional: sets up the caster's state right before the release.
    TFunction<void()> Prime;
    // Body cards the caster holds beside the release's skill cards.
    TArray<const TCHAR*> BodyCards;
    TArray<FString> Failures;
    // Install refusals the rules require (MissingTerms, Full), by reason.
    TMap<FString, int32> InstallRefusals;

    FRun(FFixture& InF, const FLDDemoContentDefinitions& InDefs) : F(InF), Defs(InDefs) {}

    void Fail(const FString& Label, const FString& What) { Failures.Add(Label + TEXT(": ") + What); }

    FLDGrowthBuild StartFor(const FLDDemoAbilityDefinition& Blank) const
    {
        FLDGrowthBuild Build = LDProgression::StartBuild(Defs);
        Build.Level = Level;
        Build.Actives = {{FName(*Blank.Id), uint8(FMath::Max(LDProgression::CraftedSlot(Blank), 0))}};
        return Build;
    }

    // The install rule on Build with Card added on Blank; the card joins Build when it fits.
    LDProgression::FInstallCheck Install(FLDGrowthBuild& Build, const FLDDemoAbilityDefinition& Blank, const FLDDemoCardDefinition& Card)
    {
        FLDCardInstance& Owned = Build.Cards.AddDefaulted_GetRef();
        Owned.Serial = Build.NextCardSerial++;
        Owned.Id = FName(*Card.Id);
        FLDCardTarget On;
        On.Kind = ELDCardTargetKind::Skill;
        On.Active = FName(*Blank.Id);
        // A card that offers elements goes in with its first one, as the AI's default place does.
        On.Element = Card.ChooseElements.IsEmpty() ? ELDDemoElement::None : Card.ChooseElements[0];
        const LDProgression::FInstallCheck Check = LDProgression::CheckInstall(Defs, Build, Owned.Id, On, Owned.Serial);
        if (Check.Fit == LDProgression::EInstallFit::Fits) { Owned.Target = On; }
        else { Build.Cards.Pop(); --Build.NextCardSerial; }
        return Check;
    }

    static const TCHAR* FitName(LDProgression::EInstallFit Fit)
    {
        using E = LDProgression::EInstallFit;
        switch (Fit)
        {
        case E::Fits: return TEXT("Fits");
        case E::Target: return TEXT("Target");
        case E::Delivery: return TEXT("Delivery");
        case E::MissingTerms: return TEXT("MissingTerms");
        case E::Full: return TEXT("Full");
        default: return TEXT("?");
        }
    }

    void Refused(LDProgression::EInstallFit Fit) { ++InstallRefusals.FindOrAdd(FitName(Fit)); }

    // The basic timing a registered body gets from its projected attack speed (RegisterBody).
    bool Time(const FString& Label, FLDBodyCombatState& Body, const FLDDemoRational& AttackSpeed)
    {
        FLDBasicTimingInput Input;
        Input.BaseAttackSpeed = Defs.Parameters.AttackSpeed.Base;
        Input.CurrentAttackSpeed = AttackSpeed;
        Input.BaseWindupMs = Defs.Parameters.BasicAttackWindupMs;
        const FLDBasicTimingResult Timing = LDTactical::EvaluateBasicTiming(Input, *F.Catalog);
        if (!Timing.IsSuccess()) { Fail(Label, TEXT("no basic timing: ") + Timing.Error.Message); return false; }
        Body.BasicTiming = Timing.Value.GetValue();
        return true;
    }

    // A fresh caster and target in the open patch: the target 1.5 m along +X, inside every crafted delivery's reach, and
    // observed by the caster as a match's observation binding gives it.
    bool Bodies(const FString& Label, FGuid& OutHandle, uint32& OutEpoch)
    {
        for (const FLDCombatBodyRef& Old : {Caster, Target})
        {
            if (ALDCharacter** Actor = F.Actors.Find(Old.Victim.EntityId))
            {
                FAccess::Bodies(*F.Driver).Remove(*Actor);
                FAccess::Records(*F.Driver).Remove(Old.Victim.EntityId);
                (*Actor)->Destroy();
                F.Actors.Remove(Old.Victim.EntityId);
            }
        }
        FAccess::ClearWorld(*F.Driver);
        FAccess::ResetObservation(*F.Mode);
        Caster = F.AddBody();
        Target = F.AddBody(ELDVictimKind::Contender, 1000000000);
        FString Error;
        // The approved capsule, walking on the field's floor, as a spawned contender stands.
        for (const FLDCombatBodyRef& Ref : {Caster, Target})
        {
            if (!F.Actor(Ref).ConfigureDemoMovement(*F.Catalog, Error)) { Fail(Label, TEXT("the body takes no approved capsule: ") + Error); return false; }
        }
        F.Place(Caster, 0, 0);
        F.Place(Target, 150, 0);
        F.Actor(Caster).SetFacing(float(CasterYaw));
        for (const FLDCombatBodyRef& Ref : {Caster, Target})
        {
            UCharacterMovementComponent* Move = F.Actor(Ref).GetCharacterMovement();
            Move->SetComponentTickEnabled(false);
            Move->FindFloor(F.Actor(Ref).GetActorLocation(), Move->CurrentFloor, false);
            Move->SetMovementMode(MOVE_Walking);
            Move->SetBaseFromFloor(Move->CurrentFloor);
        }
        TArray<FLDObservedUnitView> Units;
        if (!FAccess::BindReactionObserver(*F.Mode, *Controller, {{Caster, &F.Actor(Caster)}, {Target, &F.Actor(Target)}}, Error, &Units)
            || Units.Num() != 1)
        {
            Fail(Label, TEXT("the caster does not observe its target: ") + Error);
            return false;
        }
        OutHandle = Units[0].Handle;
        OutEpoch = Units[0].ObservationEpoch;
        return true;
    }

    // The action the accept path (ProcessDirect) builds for Blank's target mode toward the target.
    FLDCombatAction ActionFor(const FLDDemoAbilityDefinition& Blank, const FGuid& Handle, uint32 Epoch, uint64 Token)
    {
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Entry = ELDCombatEntry::Q;
        Action.Source = SourceOf(ELDCombatSourceKind::Learned, *Blank.Id);
        Action.Token = Token;
        Action.StartedAtMs = Action.ReleaseAtMs = NowMs;
        const FVector TargetFoot = F.Foot(Target);
        switch (Blank.Target.Mode)
        {
        case ELDDemoTargetMode::Self:
            Action.Target.Kind = ELDCombatTargetKind::Self;
            Action.TargetBody = Caster;
            // The pointer heading admission keeps for a self release that moves its caster (SelfReleaseAim).
            Action.Target.Direction = SelfPointer;
            Action.Direction = SelfPointer;
            break;
        case ELDDemoTargetMode::Unit:
            Action.Target.Kind = ELDCombatTargetKind::Unit;
            Action.Target.Observed = Handle;
            Action.Target.ObservationEpoch = Epoch;
            Action.TargetBody = Target;
            Action.TargetPoint = TargetFoot;
            break;
        case ELDDemoTargetMode::GroundPoint:
            // A ground point carries no direction.
            Action.Target.Kind = ELDCombatTargetKind::Point;
            Action.Target.Point = TargetFoot;
            Action.TargetPoint = TargetFoot;
            break;
        default:
            Action.Target.Kind = ELDCombatTargetKind::Direction;
            Action.Target.Direction = (TargetFoot - F.Foot(Caster)).GetSafeNormal2D();
            Action.Direction = FVector(Action.Target.Direction).GetSafeNormal2D();
            break;
        }
        return Action;
    }

    struct FSelf
    {
        int32 Statuses = 0;
        int64 ShieldP2 = 0;
        int32 Bonuses = 0, Empowers = 0;
        int64 Until = 0;
        FVector Foot = FVector::ZeroVector;
    };

    FSelf SelfOf(const FLDCombatBodyRef& Ref)
    {
        const FLDBodyCombatState& Body = F.Body(Ref);
        TArray<FLDObservedStatus> Statuses;
        FAccess::ObservedStatuses(*F.Driver, F.Actor(Ref), Body, NowMs, Statuses);
        FSelf Out;
        Out.Statuses = Statuses.Num();
        Out.ShieldP2 = Body.Resources.ShieldP2;
        Out.Bonuses = Body.TimedBonuses.Num();
        Out.Empowers = Body.Empowers.Num();
        Out.Until = Body.ReflectUntilMs + Body.ResistUntilMs + Body.GuardUntilMs + Body.FlopUntilMs + Body.DashUntilMs
            + Body.UnlockableUntilMs + (Body.VoluntaryDash.IsSet() ? 1 : 0) + Body.Knockbacks.Num() + Body.Roots.Num() + Body.Slows.Num()
            + Body.Stuns.Num();
        Out.Foot = F.Foot(Ref);
        return Out;
    }

    static bool Changed(const FSelf& A, const FSelf& B)
    {
        return A.Statuses != B.Statuses || A.ShieldP2 != B.ShieldP2 || A.Bonuses != B.Bonuses || A.Empowers != B.Empowers
            || A.Until != B.Until || FVector::Dist2D(A.Foot, B.Foot) > 1.;
    }

    bool HitsTarget() const
    {
        return FAccess::PendingHits(*F.Driver).ContainsByPredicate([this](const FLDCombatHit& Hit) { return Hit.Target == Target; });
    }

    bool Displaced(const FLDCombatBodyRef& Ref)
    {
        FVector Push;
        return PushOf(F, Ref, Push);
    }

    // One real release of Cards on Blank from a full bar at full health. Expected None: it must release, pay its Castable
    // cost (at most the bar: the rest folds into cooldown), start its cooldown and leave an observable result, and the effects
    // it starts must run without a fault. Otherwise the release must refuse with exactly Expected.
    // Probe (optional) reads the world after the release (step -1) and after each effect step's advances, before its hits apply.
    void Release(const FLDDemoAbilityDefinition& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards, const FString& Kind,
        ELDCombatReject Expected = ELDCombatReject::None, TFunction<void(int32)> Probe = nullptr)
    {
        const FString Label = FString::Printf(TEXT("[%s] %s on %s"), *Kind, *Names(Cards), *Blank.Id);
        NowMs += 20000;
        F.Now(NowMs);
        FGuid Handle;
        uint32 Epoch = 0;
        if (!Bodies(Label, Handle, Epoch)) { return; }
        FLDAttributeBuildValues Values(Level, {});
        uint16 Serial = 0;
        for (const FLDDemoCardDefinition* Card : Cards)
        {
            FLDInstalledCardValue& Installed = Values.Cards.AddDefaulted_GetRef();
            Installed.CardId = FName(*Card->Id);
            Installed.Serial = ++Serial;
            Installed.TargetKind = ELDCardTargetKind::Skill;
            Installed.Active = FName(*Blank.Id);
            Installed.Element = Card->ChooseElements.IsEmpty() ? ELDDemoElement::None : Card->ChooseElements[0];
        }
        for (const TCHAR* Id : BodyCards)
        {
            FLDInstalledCardValue& Installed = Values.Cards.AddDefaulted_GetRef();
            Installed.CardId = FName(Id);
            Installed.Serial = ++Serial;
            Installed.TargetKind = ELDCardTargetKind::Body;
        }
        const FLDAttributeProjectionResult Projected = LDAttributeProjection::Project(Values, *F.Catalog);
        if (!Projected.IsSuccess())
        {
            if (Expected == ELDCombatReject::None) { Fail(Label, TEXT("the projection refuses an installable build: ") + Projected.Error.Message); }
            return;
        }
        FLDBodyCombatState& Body = F.Body(Caster);
        Body.BuildProjection = Body.AttributeProjection = Projected.Value.GetValue();
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
        // The target is a bare contender of the same level, projected as a registered body is.
        const FLDAttributeProjectionResult Bare = LDAttributeProjection::Project(FLDAttributeBuildValues(Level, {}), *F.Catalog);
        if (!Bare.IsSuccess()) { Fail(Label, TEXT("the bare target does not project: ") + Bare.Error.Message); return; }
        FLDBodyCombatState& Struck = F.Body(Target);
        Struck.BuildProjection = Struck.AttributeProjection = Bare.Value.GetValue();
        if (!Time(Label, Body, Body.AttributeProjection.Final.AttackSpeed)
            || !Time(Label, Struck, Struck.AttributeProjection.Final.AttackSpeed)) { return; }
        Record.Build.Level = Level;
        Record.Projection = Body.AttributeProjection;
        Record.Build.Actives.Reset();
        Record.Build.Actives.Add({FName(*Blank.Id), ELDCombatEntry::Q});
        FLDCombatTrack& Track = TrackOf(F, Caster, *Blank.Id, 0);
        const int64 BarP2 = Defs.Parameters.Momentum.MaxP2;
        Body.Resources.MomentumP2 = BarP2;
        const int64 HpBefore = Body.Resources.HpP2;
        const FLDCombatAction Action = ActionFor(Blank, Handle, Epoch, uint64(Releases + ExpectedRefusals + 1));
        Body.Action = Action;
        if (Prime) { Prime(); }
        const FSelf CasterBefore = SelfOf(Caster), TargetBefore = SelfOf(Target);
        ELDCombatReject Reject = ELDCombatReject::None;
        FString Error;
        const bool bOk = FAccess::ReleaseAbility(*F.Driver, F.Actor(Caster), Body, Action, Reject, Error);
        if (!bOk) { Fail(Label, TEXT("authority fault: ") + Error); return; }
        if (Reject != Expected)
        {
            Fail(Label, FString::Printf(TEXT("released with reject %d, the rules require %d %s"), int32(Reject), int32(Expected), *Error));
            FAccess::FinishAction(*F.Driver, Body, Reject, false);
            return;
        }
        if (Expected != ELDCombatReject::None)
        {
            ++ExpectedRefusals;
            FAccess::FinishAction(*F.Driver, Body, Reject, false);
            return;
        }
        ++Releases;
        if (!Error.IsEmpty()) { Fail(Label, TEXT("a released action reports an error: ") + Error); }
        if (Track.ReadyAtMs <= NowMs) { Fail(Label, TEXT("no cooldown started")); }
        // The cost the install rule priced, at most the bar (the rest is cooldown): momentum, or the health a hp_cost pays
        // instead; all_in pays the whole bar (beside a hp_cost too: they settle independently).
        const FLDDemoAbilityValues* LevelValues = F.Catalog->FindValues(Blank, Level);
        // 成方免代价: the component copies of the recipes the installed set completes pay no craft_cost momentum.
        TArray<ELDDemoElement> CardElements;
        for (const FLDDemoCardDefinition* Card : Cards)
        { CardElements.Add(Card->ChooseElements.IsEmpty() ? ELDDemoElement::None : Card->ChooseElements[0]); }
        TArray<bool> Waived;
        LDSkillCraft::CardWaivers(Defs.Recipes, Blank.Target.Mode, Cards, CardElements, Waived);
        int64 CostP2 = 0, BarCostP2 = 0;
        if (!LevelValues || !LDSkillCraft::Castable(*LevelValues, Cards, BarP2, CostP2, 10000, &BarCostP2, Waived))
        { Fail(Label, TEXT("the installed set is not castable")); }
        const int64 PaidP2 = BarP2 - Body.Resources.MomentumP2;
        const bool bAllIn = HasOp(Cards, ELDDemoEffectOp::AllIn) && CostP2 > 0;
        if (HasOp(Cards, ELDDemoEffectOp::HpCost))
        {
            // A heal of the same release can refill the health it paid; the health is held at 90% of max HP.
            const int64 HealthPaidP2 = HpBefore - Body.Resources.HpP2;
            if (PaidP2 != (bAllIn ? BarP2 : 0) || (CostP2 > 0 && HealthPaidP2 <= 0 && !HasOp(Cards, ELDDemoEffectOp::Heal))
                || Body.Resources.HpP2 < LDSkillCraft::MinCastHealthLeftP2)
            { Fail(Label, FString::Printf(TEXT("a health-paid release took %lld momentum and %lld health"), PaidP2, HealthPaidP2)); }
        }
        else if (bAllIn)
        {
            if (PaidP2 != BarP2) { Fail(Label, FString::Printf(TEXT("all_in paid %lld of a %lld bar"), PaidP2, BarP2)); }
        }
        else if (PaidP2 != BarCostP2)
        {
            Fail(Label, FString::Printf(TEXT("paid %lld momentum, the install rule priced %lld (composed %lld)"), PaidP2, BarCostP2, CostP2));
        }
        bool bSeen = HitsTarget() || FAccess::Placed(*F.Driver) > 0 || Changed(CasterBefore, SelfOf(Caster)) || Displaced(Caster)
            || Displaced(Target);
        FAccess::FinishAction(*F.Driver, Body, ELDCombatReject::None, true);
        if (Probe) { Probe(-1); }
        // The effects it started run for 2.4 s of authority steps.
        for (int32 Step = 0; Step < 12; ++Step)
        {
            NowMs += 200;
            F.Now(NowMs);
            FAccess::ExpireStatuses(*F.Driver, NowMs);
            const bool bStep = FAccess::AdvanceBranches(*F.Driver, NowMs, Error) && FAccess::AdvanceSkillContent(*F.Driver, NowMs, Error)
                && FAccess::AdvanceMechanics(*F.Driver, NowMs, Error) && FAccess::AdvanceElements(*F.Driver, NowMs, Error)
                && FAccess::AdvanceGround(*F.Driver, NowMs, Error) && FAccess::AdvanceBurns(*F.Driver, NowMs, Error)
                && FAccess::AdvanceProjectiles(*F.Driver, Error);
            bSeen = bSeen || HitsTarget();
            if (bStep && Probe) { Probe(Step); }
            if (!bStep || !FAccess::ApplyPendingHits(*F.Driver, NowMs, Error))
            {
                Fail(Label, FString::Printf(TEXT("effect step %d faults: %s"), Step, *Error));
                break;
            }
        }
        bSeen = bSeen || !F.Body(Target).DamageLog.IsEmpty() || Changed(TargetBefore, SelfOf(Target));
        if (!bSeen) { Fail(Label, TEXT("the release has no observable result")); }
    }

};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftReleaseMatrixTest, "Lockdown.Rules.SkillCraft.ReleaseMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftReleaseMatrixTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    using EFit = LDProgression::EInstallFit;
    const double StartedAt = FPlatformTime::Seconds();
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    Run.Capacity = LDProgression::CardCapacity(Defs.Parameters, Run.Level);
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller) || !TestTrue(TEXT("The top-level workshop holds cards"), Run.Capacity > 1))
    { return false; }
    TArray<const FLDDemoCardDefinition*> BuildCards;
    for (const FLDDemoCardDefinition& Card : Defs.Cards) { if (Card.Form == ELDCardForm::Build) { BuildCards.Add(&Card); } }
    int32 Singles = 0, Stacks = 0, Shared = 0, Covering = 0, Uncovered = 0;
    for (const TCHAR* Delivery : {TEXT("craft_q_ground"), TEXT("craft_q_directional"), TEXT("craft_q_targeted"), TEXT("craft_q_self")})
    {
        const FLDDemoAbilityDefinition* Blank = nullptr;
        FString Error;
        if (!TestTrue(FString(TEXT("Delivery ")) + Delivery, F.Catalog->FindAbility(Delivery, Blank, Error) && Blank)) { return false; }
        // The bare delivery releases too.
        Run.Release(*Blank, TArray<const FLDDemoCardDefinition*>(), TEXT("bare"));
        // Singles: every card the delivery fits, one copy, then stacked to the capacity (or to the first refusal the rules give).
        TArray<const FLDDemoCardDefinition*> Alone;
        for (const FLDDemoCardDefinition* Card : BuildCards)
        {
            if (!LDSkillCraft::Fits(Blank->Target.Mode, *Card)) { continue; }
            FLDGrowthBuild Build = Run.StartFor(*Blank);
            TArray<const FLDDemoCardDefinition*> Copies;
            while (Copies.Num() < Run.Capacity)
            {
                const LDProgression::FInstallCheck Check = Run.Install(Build, *Blank, *Card);
                if (Check.Fit != EFit::Fits)
                {
                    Run.Refused(Check.Fit);
                    if (Check.Fit == EFit::Delivery || Check.Fit == EFit::Target)
                    {
                        Run.Fail(Card->Id + TEXT(" on ") + Blank->Id,
                            FString::Printf(TEXT("Fits allows it, the install rule refuses it (%s)"), FRun::FitName(Check.Fit)));
                    }
                    break;
                }
                Copies.Add(Card);
                if (Copies.Num() == 1) { Run.Release(*Blank, Copies, TEXT("single")); ++Singles; }
            }
            if (Copies.Num() > 1) { Run.Release(*Blank, Copies, FString::Printf(TEXT("x%d"), Copies.Num())); ++Stacks; }
            if (!Copies.IsEmpty()) { Alone.Add(Card); }
        }
        // Pairs that share composed or released state.
        TSet<TPair<int32, int32>> Done, Impossible;
        const auto Key = [](int32 I, int32 J) { return TPair<int32, int32>(FMath::Min(I, J), FMath::Max(I, J)); };
        TArray<TArray<int32>> States;
        for (const FLDDemoCardDefinition* Card : Alone) { States.Add(SharedState(*Card)); }
        for (int32 I = 0; I < Alone.Num(); ++I)
        for (int32 J = I + 1; J < Alone.Num(); ++J)
        {
            if (!States[I].ContainsByPredicate([&States, J](int32 Tag) { return States[J].Contains(Tag); })) { continue; }
            FLDGrowthBuild Build = Run.StartFor(*Blank);
            const LDProgression::FInstallCheck First = Run.Install(Build, *Blank, *Alone[I]);
            const LDProgression::FInstallCheck Second = First.Fit == EFit::Fits ? Run.Install(Build, *Blank, *Alone[J]) : First;
            if (Second.Fit != EFit::Fits)
            {
                Run.Refused(Second.Fit);
                Impossible.Add(Key(I, J));
                continue;
            }
            Run.Release(*Blank, {Alone[I], Alone[J]}, TEXT("shared"));
            Done.Add(Key(I, J));
            ++Shared;
        }
        // Every other pair through a greedy covering set of full workshops: each set adds the card that covers the most pairs
        // not yet released together, as long as the install rule takes it.
        const auto Open = [&](int32 I, int32 J) { return !Done.Contains(Key(I, J)) && !Impossible.Contains(Key(I, J)); };
        for (int32 Guard = 0; Guard < 10000; ++Guard)
        {
            FLDGrowthBuild Build = Run.StartFor(*Blank);
            TArray<int32> Set;
            TSet<int32> Tried;
            int32 Gain = 0;
            while (Set.Num() < Run.Capacity)
            {
                int32 Best = INDEX_NONE, BestGain = 0;
                for (int32 C = 0; C < Alone.Num(); ++C)
                {
                    if (Set.Contains(C) || Tried.Contains(C)) { continue; }
                    int32 Count = 0;
                    if (Set.IsEmpty()) { for (int32 K = 0; K < Alone.Num(); ++K) { Count += K != C && Open(C, K) ? 1 : 0; } }
                    else { for (int32 S : Set) { Count += Open(C, S) ? 1 : 0; } }
                    if (Count > BestGain) { Best = C; BestGain = Count; }
                }
                if (Best == INDEX_NONE) { break; }
                const LDProgression::FInstallCheck Check = Run.Install(Build, *Blank, *Alone[Best]);
                Tried.Add(Best);
                if (Check.Fit != EFit::Fits)
                {
                    // A refusal beside one card is that pair's own refusal; beside more it may fit another set.
                    if (Set.Num() == 1) { Impossible.Add(Key(Set[0], Best)); Run.Refused(Check.Fit); }
                    continue;
                }
                if (!Set.IsEmpty()) { Gain += BestGain; }
                Set.Add(Best);
            }
            if (Set.Num() == 1)
            {
                // Its first card has no partner left: every open pair with it was refused beside it.
                for (int32 K = 0; K < Alone.Num(); ++K) { if (K != Set[0] && Open(Set[0], K)) { Impossible.Add(Key(Set[0], K)); } }
                continue;
            }
            if (Gain == 0) { break; }
            TArray<const FLDDemoCardDefinition*> Cards;
            for (int32 S : Set) { Cards.Add(Alone[S]); }
            for (int32 A = 0; A < Set.Num(); ++A) { for (int32 B = A + 1; B < Set.Num(); ++B) { Done.Add(Key(Set[A], Set[B])); } }
            Run.Release(*Blank, Cards, TEXT("cover"));
            ++Covering;
        }
        for (int32 I = 0; I < Alone.Num(); ++I) { for (int32 J = I + 1; J < Alone.Num(); ++J) { Uncovered += Done.Contains(Key(I, J)) ? 0 : 1; } }
    }
    const double Seconds = FPlatformTime::Seconds() - StartedAt;
    FString Refusals;
    for (const TPair<FString, int32>& Pair : Run.InstallRefusals) { Refusals += FString::Printf(TEXT(" %s=%d"), *Pair.Key, Pair.Value); }
    AddInfo(FString::Printf(TEXT("Release matrix: %d releases (%d singles, %d stacks, %d shared pairs, %d covering sets), %d expected release refusals, %d pairs never installable together; install refusals:%s; %.1f s"),
        Run.Releases, Singles, Stacks, Shared, Covering, Run.ExpectedRefusals, Uncovered, *Refusals, Seconds));
    for (int32 Index = 0; Index < Run.Failures.Num() && Index < 2000; ++Index) { AddError(Run.Failures[Index]); }
    if (Run.Failures.Num() > 2000) { AddError(FString::Printf(TEXT("... and %d more"), Run.Failures.Num() - 2000)); }
    return Run.Failures.IsEmpty() && TestTrue(TEXT("Every delivery released"), Run.Releases > 0);
}

// A self skill's dash card heads along the pointer heading the skill was pressed with, never along the facing a walk left the
// caster with: a backward card dashes straight away from the pointer, a forward one toward it; without a heading (an AI or a
// pointer over no ground) the facing stands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftSelfDashPointerTest, "Lockdown.Rules.SkillCraft.SelfDashPointer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillCraftSelfDashPointerTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    Run.Capacity = LDProgression::CardCapacity(Defs.Parameters, Run.Level);
    const FLDDemoAbilityDefinition* Self = nullptr;
    FString Error;
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller)
        || !TestTrue(TEXT("The self delivery"), F.Catalog->FindAbility(TEXT("craft_q_self"), Self, Error) && Self)) { return false; }
    // The caster faces +Y, as a walk that way left it.
    Run.CasterYaw = 90.;
    struct FCase { const TCHAR* Card; FVector Pointer; FVector Way; const TCHAR* Rule; };
    const FCase Cases[] = {
        {TEXT("build_vanish"), FVector(1, 0, 0), FVector(-1, 0, 0), TEXT("a backward card dashes straight away from the pointer")},
        {TEXT("build_bolt"), FVector(-1, 0, 0), FVector(-1, 0, 0), TEXT("a forward card dashes toward the pointer")},
        {TEXT("build_vanish"), FVector::ZeroVector, FVector(0, -1, 0), TEXT("without a pointer heading the facing stands")}};
    bool bGood = true;
    for (const FCase& Case : Cases)
    {
        const FLDDemoCardDefinition* Card = Defs.Cards.FindByPredicate([&Case](const FLDDemoCardDefinition& Row) { return Row.Id == Case.Card; });
        FLDGrowthBuild Build = Run.StartFor(*Self);
        if (!TestNotNull(FString(TEXT("Card ")) + Case.Card, Card)
            || !TestTrue(FString(Case.Card) + TEXT(" installs on craft_q_self"), Run.Install(Build, *Self, *Card).Fit == LDProgression::EInstallFit::Fits))
        { return false; }
        Run.SelfPointer = Case.Pointer;
        FVector Push = FVector::ZeroVector;
        const int32 FailuresBefore = Run.Failures.Num();
        Run.Release(*Self, {Card}, TEXT("self dash"), ELDCombatReject::None, [&](int32 Step)
        { if (Step == -1) { PushOf(F, Run.Caster, Push); } });
        for (int32 Index = FailuresBefore; Index < Run.Failures.Num(); ++Index) { AddError(Run.Failures[Index]); bGood = false; }
        bGood &= TestTrue(FString::Printf(TEXT("%s (%s, dashed %s)"), Case.Rule, Case.Card, *Push.ToCompactString()),
            Push.Size2D() > 1. && FVector::DotProduct(Push.GetSafeNormal2D(), Case.Way) > .99);
    }
    // 回旋镖 on 后撤: the recoil off the first body the release strikes comes back to where it started (it is no dash: it arms
    // no dash card). 让子弹飞 on a dash without 糖葫芦 arms it to crash into the first body it meets with the release's payload.
    {
        const auto CardOf = [&Defs](const TCHAR* Id) { return Defs.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
        const FLDDemoCardDefinition* Recoil = CardOf(TEXT("build_recoil"));
        const FLDDemoCardDefinition* Boomerang = CardOf(TEXT("build_boomerang"));
        const FLDDemoCardDefinition* Bolt = CardOf(TEXT("build_bolt"));
        const FLDDemoCardDefinition* LetFly = CardOf(TEXT("build_let_fly"));
        if (!TestTrue(TEXT("The move cards exist"), Recoil && Boomerang && Bolt && LetFly)) { return false; }
        Run.SelfPointer = FVector(1, 0, 0);
        bool bBack = false, bCrash = false;
        {
            FLDGrowthBuild Build = Run.StartFor(*Self);
            if (!TestTrue(TEXT("后撤 and 回旋镖 install"), Run.Install(Build, *Self, *Recoil).Fit == LDProgression::EInstallFit::Fits
                && Run.Install(Build, *Self, *Boomerang).Fit == LDProgression::EInstallFit::Fits)) { return false; }
            const int32 FailuresBefore = Run.Failures.Num();
            Run.Release(*Self, {Recoil, Boomerang}, TEXT("recoil return"), ELDCombatReject::None, [&](int32 Step)
            {
                if (Step != -1) { return; }
                FString StepError;
                if (!FAccess::ApplyPendingHits(*F.Driver, F.Mode->GetAuthorityNowMs(), StepError)) { AddError(TEXT("recoil: ") + StepError); return; }
                const TOptional<FLDCombatVoluntaryDash>& Back = F.Body(Run.Caster).VoluntaryDash;
                bBack = Back.IsSet() && Back->ReturnMs > 0 && !Back->bDashTriggers;
            });
            for (int32 Index = FailuresBefore; Index < Run.Failures.Num(); ++Index) { AddError(Run.Failures[Index]); bGood = false; }
        }
        {
            FLDGrowthBuild Build = Run.StartFor(*Self);
            if (!TestTrue(TEXT("冲刺 and 让子弹飞 install"), Run.Install(Build, *Self, *Bolt).Fit == LDProgression::EInstallFit::Fits
                && Run.Install(Build, *Self, *LetFly).Fit == LDProgression::EInstallFit::Fits)) { return false; }
            const int32 FailuresBefore = Run.Failures.Num();
            Run.Release(*Self, {Bolt, LetFly}, TEXT("crash dash"), ELDCombatReject::None, [&](int32 Step)
            {
                if (Step != -1) { return; }
                const TSharedPtr<FLDCombatDashContact>& Contact = F.Body(Run.Caster).DashContact;
                bCrash = Contact.IsValid() && Contact->bCrash && Contact->NativeHit.IsSet() && Contact->NativeHitsRemaining == 1
                    && Contact->TravelCm > 0.;
            });
            for (int32 Index = FailuresBefore; Index < Run.Failures.Num(); ++Index) { AddError(Run.Failures[Index]); bGood = false; }
        }
        bGood &= TestTrue(TEXT("回旋镖 on 后撤: the recoil comes back to where it started, arming no dash card"), bBack);
        bGood &= TestTrue(TEXT("让子弹飞 on a dash: it crashes into the first body it meets with the payload, as far as it dashed"), bCrash);
    }
    return bGood;
}
// Decision 4 (docs/systems/SKILL_ARCHITECTURE.md): the body's dash cards act on a learned skill's dash as they act on D, and never
// on a skill whose release does not dash.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillDashBodyCardsTest, "Lockdown.Rules.Combat.Cards.SkillDash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillDashBodyCardsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    const TCHAR* const Host = TEXT("craft_q_directional");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    bool bGood = true;
    // Compile: 闷头撞到底 lengthens the skill's dash (and the charged one's); 两段冲刺 adds a dash charge and runs each dash
    // the card's distance; a skill without a dash takes neither.
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const auto DashCm = [&](const TArray<FCard>& Rows, FLDCombatActiveTerms& Terms)
        {
            const FLDCombatBodyRef Holder = F.AddBody();
            FString Error;
            if (!InstallCards(*this, F, Holder, 6, Rows) || !ActiveTerms(*this, F, Host, Terms)
                || !TestTrue(TEXT("The skill compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection, Source, Terms, Error)))
            { return -1.; }
            const FLDDemoEffectDefinition* Dash = FindEffect(Terms.Values, ELDDemoEffectOp::Dash);
            return Dash ? CmOf(Dash->DistanceCm) : 0.;
        };
        const FCard Bolt{TEXT("build_bolt"), ELDCardTargetKind::Skill, FName(Host)};
        const FCard Split{TEXT("card_double_dash")}, Ram{TEXT("card_head_down")}, Reset{TEXT("card_bump_reset")};
        FLDCombatActiveTerms Plain, Rammed, Halves, RammedHalves, Bare;
        const double PlainCm = DashCm({Bolt}, Plain), RammedCm = DashCm({Bolt, Ram}, Rammed), HalvesCm = DashCm({Bolt, Split}, Halves);
        const double RammedHalvesCm = DashCm({Bolt, Split, Ram}, RammedHalves), BareCm = DashCm({Split, Ram, Reset}, Bare);
        bGood &= TestTrue(FString::Printf(TEXT("闷头撞到底: 开溜 runs +60%% (%.1f -> %.1f cm)"), PlainCm, RammedCm),
            PlainCm > 0. && FMath::IsNearlyEqual(RammedCm, PlainCm * 1.6, .5) && Rammed.DashScaleBp == 10000);
        bGood &= TestTrue(FString::Printf(TEXT("两段冲刺: 开溜 runs the card's distance per dash (%.1f cm), the ram's +60%% on it (%.1f cm), one more charge each"),
            HalvesCm, RammedHalvesCm), Halves.DashExtraCharges == 1 && FMath::IsNearlyEqual(HalvesCm, CmOf(Halves.DashChargeDistanceCm), .5)
            && FMath::IsNearlyEqual(HalvesCm, 300., .5)
            && FMath::IsNearlyEqual(RammedHalvesCm, HalvesCm * 1.6, .5) && RammedHalves.DashExtraCharges == 1);
        bGood &= TestTrue(TEXT("A skill without a dash takes no dash card"), BareCm == 0. && Bare.DashExtraCharges == 0 && Bare.DashScaleBp == 10000);
        TArray<FLDPassiveEffectRef> Refs;
        FString Error;
        const FLDCombatBodyRef Holder = F.AddBody();
        bGood &= InstallCards(*this, F, Holder, 6, {Split}) && FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, ELDDemoEffectOp::DashSplit, Refs, Error)
            && TestTrue(TEXT("A body dash card sits on a learned skill only while its release dashes"), Refs.Num() == 1
                && !Refs[0].Targets(Source) && Refs[0].Targets(Source, true)
                && Refs[0].Targets(SourceOf(ELDCombatSourceKind::Innate, TEXT("innate_dash"))));
    }
    // Real releases of the directional skill toward a body 1.5 m ahead.
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    Run.Capacity = LDProgression::CardCapacity(Defs.Parameters, Run.Level);
    const FLDDemoAbilityDefinition* Blank = nullptr;
    FString Error;
    const FLDDemoCardDefinition* Bolt = Defs.Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Id == TEXT("build_bolt"); });
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller) || !TestNotNull(TEXT("开溜"), Bolt)
        || !TestTrue(TEXT("The directional delivery"), F.Catalog->FindAbility(Host, Blank, Error) && Blank)) { return false; }
    const auto Record = [&]() -> FLDCombatEntityRecord& { return FAccess::Records(*F.Driver).FindChecked(Run.Caster.Victim.EntityId); };
    const auto Track = [&]() { return Record().Tracks.FindByPredicate([Host](const FLDCombatTrack& Row) { return Row.DefinitionId == FName(Host); }); };
    const auto ViewQ = [&]() { return FAccess::EntryView(*F.Driver, Record(), &F.Body(Run.Caster), ELDCombatEntry::Q, Run.NowMs); };
    const auto Release = [&](const TCHAR* Kind, const TArray<const FLDDemoCardDefinition*>& Cards, const TArray<const TCHAR*>& BodyCards,
        const TFunction<void()>& Probe)
    {
        Run.BodyCards = BodyCards;
        const int32 Before = Run.Failures.Num();
        Run.Release(*Blank, Cards, Kind, ELDCombatReject::None, [&Probe](int32 Step) { if (Step == -1) { Probe(); } });
        for (int32 Index = Before; Index < Run.Failures.Num(); ++Index) { AddError(Run.Failures[Index]); bGood = false; }
    };
    // 两段冲刺: the dashing skill holds one more charge; its release spends one, the spare keeps the key ready (and never
    // expires), and the next spend queues its recovery after the first.
    Release(TEXT("split"), {Bolt}, {TEXT("card_double_dash")}, [&]()
    {
        FLDCombatTrack* Cooling = Track();
        const int64 ReadyAtMs = Cooling ? Cooling->ReadyAtMs : 0, CooldownMs = Cooling ? Cooling->LastDurationMs : 0;
        const FLDCombatEntryView Spare = ViewQ();
        bGood &= TestTrue(TEXT("The release spends one of two charges and keeps the cooling key ready"),
            Cooling && ReadyAtMs > Run.NowMs && CooldownMs > 0 && Spare.Charges == 2 && Spare.Unavailable == ELDCombatReject::None);
        int64 Queued = 0;
        bGood &= Cooling && TestTrue(TEXT("The second spend queues after the first"),
            LDCombatSourceRules::SpendCharge(ReadyAtMs, Run.NowMs, CooldownMs, Queued) && Queued == ReadyAtMs + CooldownMs);
        if (Cooling) { Cooling->ReadyAtMs = Queued; }
        bGood &= TestEqual(TEXT("Both spent, the key cools"), uint8(ViewQ().Unavailable), uint8(ELDCombatReject::Cooldown));
        if (Cooling) { Cooling->ReadyAtMs = ReadyAtMs; }
    });
    // 撞着就刷新: the skill's dash meeting a contender refreshes that skill's cooldown.
    Release(TEXT("reset"), {Bolt}, {TEXT("card_bump_reset")}, [&]()
    {
        FLDBodyCombatState& Body = F.Body(Run.Caster);
        const TSharedPtr<FLDCombatDashContact> Contact = Body.DashContact;
        FString StepError;
        const bool bArmed = Contact.IsValid() && Contact->bReset && Contact->Source == Source && Track() && Track()->ReadyAtMs > Run.NowMs;
        bGood &= TestTrue(TEXT("The skill's dash carries the reset"), bArmed);
        const int64 MomentumP2 = Body.Resources.MomentumP2;
        if (Contact.IsValid()) { Contact->PaidMomentumP2 = 1000; }
        // The refresh stops at the slot's shortest reuse after the release (Phase 2A).
        bGood &= bArmed && TestTrue(TEXT("Meeting a contender refreshes the skill, no sooner than its slot's shortest reuse: ") + StepError,
            FAccess::DashContact(*F.Driver, Body, *Contact, Run.Target.Victim.EntityId, Run.NowMs, StepError)
            && Track()->ReuseFloorAtMs > Run.NowMs && Track()->ReadyAtMs == Track()->ReuseFloorAtMs);
        bGood &= TestEqual(TEXT("A skill's dash gets no momentum back"), Body.Resources.MomentumP2, MomentumP2);
    });
    // A skill whose release does not dash opens no segment and arms no dash contact.
    Release(TEXT("no dash"), {}, {TEXT("card_double_dash"), TEXT("card_bump_reset"), TEXT("card_pass_through")}, [&]()
    {
        const FLDBodyCombatState& Body = F.Body(Run.Caster);
        bGood &= TestTrue(TEXT("The bare skill takes no dash card"), ViewQ().Charges == 1 && !Body.DashContact.IsValid()
            && ViewQ().Unavailable == ELDCombatReject::Cooldown);
    });
    return bGood;
}
// D 丝滑档: the D dash runs its whole way at the engaged enemy, as with a card that answers meeting a body (穿人而过, 撞着就刷新,
// 闷头撞到底), even hugging it, and it breaks the locks on its caster: the enemy's swing at it, started before, misses.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDashEngagedStopTest, "Lockdown.Rules.Combat.Cards.DashEngagedStop",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDashEngagedStopTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller)) { return false; }
    // The D dash toward the engaged target 1.5 m ahead (HugCm: that close instead), with Card on the body: how long the dash
    // runs (ms), and whether its root motion runs.
    int64 FieldCooldownMs = 0;
    bool bDashMoving = false;
    const auto Dash = [&](const TCHAR* Card, bool bRest = false, double HugCm = 0.) -> int64
    {
        Run.NowMs += 20000;
        F.Now(Run.NowMs);
        FGuid Handle;
        uint32 Epoch = 0;
        if (!Run.Bodies(TEXT("dash"), Handle, Epoch)) { return -1; }
        if (HugCm > 0.) { F.Place(Run.Target, HugCm, 0); }
        FLDAttributeBuildValues Values(1, {});
        if (Card)
        {
            FLDInstalledCardValue& Installed = Values.Cards.AddDefaulted_GetRef();
            Installed.CardId = FName(Card);
            Installed.Serial = 1;
            Installed.TargetKind = ELDCardTargetKind::Body;
        }
        const FLDAttributeProjectionResult Projected = LDAttributeProjection::Project(Values, *F.Catalog);
        if (!Projected.IsSuccess()) { AddError(TEXT("The build does not project: ") + Projected.Error.Message); return -1; }
        FLDBodyCombatState& Body = F.Body(Run.Caster);
        if (bRest) { Body.IsolationGroup = ALDGameMode::RestIsolationGroup(); }
        Body.BuildProjection = Body.AttributeProjection = Projected.Value.GetValue();
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Run.Caster.Victim.EntityId);
        Record.Projection = Body.AttributeProjection;
        FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
        Track.IssuedCooldownId = FGuid::NewGuid();
        Track.Kind = ELDCombatSourceKind::Innate;
        Track.DefinitionId = LDCombatSourceRules::InnateDashId();
        Body.LastAttackTarget = Run.Target;
        Body.LastAttackTargetAtMs = Run.NowMs;
        // The target's swing at the caster, started before the dash.
        FLDCombatAction Swing = BasicAt(Run.Caster, uint64(Run.NowMs) + 1);
        Swing.StartedAtMs = Run.NowMs - 100;
        Swing.ReleaseAtMs = Run.NowMs;
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Entry = ELDCombatEntry::Dash;
        Action.Source = SourceOf(ELDCombatSourceKind::Innate, *LDCombatSourceRules::InnateDashId().ToString());
        Action.Token = uint64(Run.NowMs);
        Action.StartedAtMs = Action.ReleaseAtMs = Run.NowMs;
        Action.Target.Kind = ELDCombatTargetKind::Direction;
        Action.Target.Direction = (F.Foot(Run.Target) - F.Foot(Run.Caster)).GetSafeNormal2D();
        Action.Direction = FVector(Action.Target.Direction).GetSafeNormal2D();
        Body.Action = Action;
        ELDCombatReject Reject = ELDCombatReject::None;
        FString Error;
        if (!FAccess::ReleaseAbility(*F.Driver, F.Actor(Run.Caster), Body, Action, Reject, Error) || Reject != ELDCombatReject::None)
        {
            AddError(FString::Printf(TEXT("The D dash does not release (reject %d): %s"), int32(Reject), *Error));
            return -1;
        }
        const int64 Out = Body.DashUntilMs - Run.NowMs;
        const FLDCombatEntryView View = FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::Dash, Run.NowMs);
        TestEqual(TEXT("The dash preview matches the issued cooldown"), View.NextCooldownMs, Track.LastDurationMs);
        TestEqual(TEXT("The dash track uses its cooldown as the recovery time"), Track.ReadyAtMs, Run.NowMs + Track.LastDurationMs);
        TestEqual(TEXT("The D breaks the locks on its caster at its start"), Body.LockBrokenAtMs, Run.NowMs);
        if (!Card && !bRest) { FieldCooldownMs = Track.LastDurationMs; }
        if (bRest) { TestEqual(TEXT("The rest dash recovers five times as fast"), Track.LastDurationMs, FieldCooldownMs / 5); }
        FAccess::FinishAction(*F.Driver, Body, ELDCombatReject::None, true);
        // Its root motion runs (its moves pass through the bodies they meet), however close the target stood.
        bDashMoving = CastChecked<ULDCharacterMovementComponent>(F.Actor(Run.Caster).GetCharacterMovement())->IsDashing();
        ELDCombatReject Missed = ELDCombatReject::None;
        FLDBodyCombatState& Swinger = F.Body(Run.Target);
        Swinger.Action = Swing;
        if (!FAccess::ReleaseBasic(*F.Driver, F.Actor(Run.Target), Swinger, Swing, Missed, Error))
        { AddError(TEXT("The swing does not resolve: ") + Error); return -1; }
        TestEqual(TEXT("The enemy swing at the dashing caster, started before the D, lost its lock and misses"), uint8(Missed),
            uint8(ELDCombatReject::LockMissBroken));
        return Out;
    };
    const int64 Plain = Dash(nullptr);
    const bool bPlainMoving = bDashMoving;
    const int64 Phase = Dash(TEXT("card_pass_through")), Reset = Dash(TEXT("card_bump_reset")), Ram = Dash(TEXT("card_head_down"));
    TestTrue(FString::Printf(TEXT("A plain D runs its whole way through the engaged enemy, like 穿人而过 (%lld ms against %lld)"), Plain, Phase),
        bPlainMoving && Plain > 1 && FMath::Abs(Plain - Phase) <= 2);
    TestTrue(FString::Printf(TEXT("撞着就刷新 runs its whole way too (%lld ms against %lld)"), Reset, Plain), FMath::Abs(Reset - Plain) <= 2);
    TestTrue(FString::Printf(TEXT("闷头撞到底 runs on through, past the plain dash by its own added way (%lld ms against %lld)"), Ram, Plain),
        Ram > Plain);
    const int64 Hug = Dash(nullptr, false, 85.);
    TestTrue(FString::Printf(TEXT("Hugging the enemy, D still dashes its whole way instead of standing still (%lld ms against %lld)"), Hug, Plain),
        bDashMoving && FMath::Abs(Hug - Plain) <= 2);
    TestTrue(TEXT("The dash still moves during rest"), Dash(nullptr, true) > 0);
    return true;
}

// 地雷: each skill keeps its own mines (a new one never sets off another skill's), and two copies make the 地雷阵
// recipe: a three-landing fan, two mines at each landing (×3, like 天女散花).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillMinesPerSkillTest, "Lockdown.Rules.Combat.Cards.MinesPerSkill",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillMinesPerSkillTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    const FLDDemoAbilityDefinition* Ground = nullptr;
    FString Error;
    const FLDDemoCardDefinition* Mine = Defs.Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Id == TEXT("build_mine"); });
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller) || !TestNotNull(TEXT("地雷"), Mine)
        || !TestTrue(TEXT("The ground delivery"), F.Catalog->FindAbility(TEXT("craft_q_ground"), Ground, Error) && Ground)) { return false; }
    const FLDCombatSourceRef Own = SourceOf(ELDCombatSourceKind::Learned, *Ground->Id);
    const FLDCombatSourceRef Other = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_w_ground"));
    int32 OwnMines = -1;
    bool bOtherKept = false;
    // Another skill of the caster already has a mine out when the release lays its own.
    Run.Prime = [&]()
    {
        FLDCombatGroundEffect Older;
        Older.bTrap = true;
        Older.Origin = ELDCombatGroundOrigin::Trap;
        Older.ObservedKey = FGuid::NewGuid();
        Older.Payload.SourceEntity = Run.Caster.Victim.EntityId;
        Older.Payload.SourceBody = Run.Caster;
        Older.Payload.Source = Other;
        Older.CentreCm = F.Foot(Run.Caster) + FVector(0., 600., 0.);
        Older.RadiusCm = 180.;
        Older.InnerRadiusCm = 100.;
        Older.ReadyAtMs = Run.NowMs;
        Older.ExpiresAtMs = Run.NowMs + 60000;
        FAccess::Ground(*F.Driver).Add(MoveTemp(Older));
    };
    Run.Release(*Ground, TArray<const FLDDemoCardDefinition*>{Mine, Mine}, TEXT("mines"), ELDCombatReject::None, [&](int32 Step)
    {
        if (Step != -1) { return; }
        OwnMines = 0;
        for (const FLDCombatGroundEffect& Held : FAccess::Ground(*F.Driver))
        {
            if (!Held.bTrap) { continue; }
            if (Held.Payload.Source == Own && !Held.bTriggered) { ++OwnMines; }
            if (Held.Payload.Source == Other) { bOtherKept = !Held.bTriggered; }
        }
    });
    for (const FString& Failure : Run.Failures) { AddError(Failure); }
    TestEqual(TEXT("地雷阵 lays two mines at each of its three fan landings"), OwnMines, 6);
    TestTrue(TEXT("Another skill's mine is not set off"), bOtherKept);
    return Run.Failures.IsEmpty();
}

// 地雷 on a throw: the throw's own impact still lands, and the mine is left there as well.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillMineKeepsImpactTest, "Lockdown.Rules.Combat.Cards.MineKeepsImpact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillMineKeepsImpactTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    const FLDDemoAbilityDefinition* Ground = nullptr;
    FString Error;
    const FLDDemoCardDefinition* Mine = Defs.Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Id == TEXT("build_mine"); });
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller) || !TestNotNull(TEXT("地雷"), Mine)
        || !TestTrue(TEXT("The ground delivery"), F.Catalog->FindAbility(TEXT("craft_q_ground"), Ground, Error) && Ground)) { return false; }
    bool bImpact = false, bMine = false;
    Run.Release(*Ground, TArray<const FLDDemoCardDefinition*>{Mine}, TEXT("mine on a throw"), ELDCombatReject::None, [&](int32 Step)
    {
        if (Step != -1) { return; }
        for (const FLDCombatGroundEffect& Held : FAccess::Ground(*F.Driver))
        {
            bImpact |= !Held.bTrap && Held.Origin == ELDCombatGroundOrigin::Impact;
            bMine |= Held.bTrap && Held.Origin == ELDCombatGroundOrigin::Trap;
        }
    });
    for (const FString& Failure : Run.Failures) { AddError(Failure); }
    TestTrue(TEXT("The throw's own impact lands"), bImpact);
    TestTrue(TEXT("The mine is left as well"), bMine);
    return Run.Failures.IsEmpty();
}

// 封条 on a throw released without a previewed landing (as a 再来一遍 repeat is): the impact and the tape share the release's
// effect id, yet each is observed under its own key, so the frame is not refused as an authority fault.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillTapeImpactKeysTest, "Lockdown.Rules.Combat.Cards.TapeImpactKeys",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillTapeImpactKeysTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    const FLDDemoAbilityDefinition* Ground = nullptr;
    FString Error;
    const FLDDemoCardDefinition* Tape = Defs.Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Id == TEXT("build_tape"); });
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller) || !TestNotNull(TEXT("封条"), Tape)
        || !TestTrue(TEXT("The ground delivery"), F.Catalog->FindAbility(TEXT("craft_q_ground"), Ground, Error) && Ground)) { return false; }
    bool bBoth = false, bUnique = false, bSampled = false;
    FString ObserveError;
    Run.Release(*Ground, TArray<const FLDDemoCardDefinition*>{Tape}, TEXT("tape on a throw"), ELDCombatReject::None, [&](int32 Step)
    {
        if (Step != -1) { return; }
        bBoth = FAccess::Ground(*F.Driver).ContainsByPredicate([](const FLDCombatGroundEffect& Held) { return !Held.bTrap; })
            && !FAccess::Tapes(*F.Driver).IsEmpty();
        TArray<FLDObservedProjectileFact> Facts;
        if (!F.Driver->ReadObservedProjectiles(Facts, ObserveError)) { return; }
        TSet<FGuid> Keys;
        for (const FLDObservedProjectileFact& Fact : Facts) { Keys.Add(Fact.Key); }
        bUnique = Keys.Num() == Facts.Num();
        FLDObserverLedger Observer;
        bool bReset = false;
        TArray<FGuid> Removed;
        TArray<FLDObservedProjectileView> Views;
        TArray<const FLDObservedProjectileFact*> Visible;
        for (const FLDObservedProjectileFact& Fact : Facts) { Visible.Add(&Fact); }
        bSampled = Observer.Begin(1, ObserveError) && Observer.Bind(ELDLifePhase::Alive, 1, bReset, ObserveError)
            && Observer.SampleProjectiles(Visible, Removed, Views, ObserveError);
    });
    for (const FString& Failure : Run.Failures) { AddError(Failure); }
    TestTrue(TEXT("The throw leaves its impact and its tape"), bBoth);
    TestTrue(TEXT("Each is observed under its own key"), bUnique);
    TestTrue(TEXT("The observation frame is accepted: ") + ObserveError, bSampled);
    return Run.Failures.IsEmpty();
}

// ---- The re-routing cards through the real release (docs/systems/COMBAT_AND_GROWTH.md#改道与派生结算): each card's own rule, and
// combinations no preset build names (two linked creations per release that burst when they end, a fire zone riding its
// victim, a pull card on a push skill flinging its victim, a blink back to the release's bag).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRerouteTest, "Lockdown.Rules.SkillCraft.Reroute",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillCraftRerouteTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    Run.Capacity = LDProgression::CardCapacity(Defs.Parameters, Run.Level);
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller)) { return false; }
    bool bGood = true;
    const auto Derived = [&F](const FLDCombatBodyRef& To)
    {
        return FAccess::PendingHits(*F.Driver).ContainsByPredicate([&To](const FLDCombatHit& Hit) { return Hit.bDerived && Hit.Target == To; });
    };
    // One release of Ids on Delivery, installed through the install rule as a player builds it.
    const auto Cast = [&](const TCHAR* Delivery, const TArray<const TCHAR*>& Ids, TFunction<void(int32)> Probe)
    {
        const FLDDemoAbilityDefinition* On = nullptr;
        FString Error;
        if (!TestTrue(FString(TEXT("Delivery ")) + Delivery, F.Catalog->FindAbility(Delivery, On, Error) && On)) { bGood = false; return; }
        FLDGrowthBuild Build = Run.StartFor(*On);
        TArray<const FLDDemoCardDefinition*> Cards;
        for (const TCHAR* Id : Ids)
        {
            const FLDDemoCardDefinition* Card = Defs.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; });
            if (!TestNotNull(FString(TEXT("Card ")) + Id, Card)) { bGood = false; return; }
            const LDProgression::FInstallCheck Check = Run.Install(Build, *On, *Card);
            if (!TestTrue(FString::Printf(TEXT("%s installs on %s (%s)"), Id, Delivery, FRun::FitName(Check.Fit)),
                Check.Fit == LDProgression::EInstallFit::Fits)) { bGood = false; return; }
            Cards.Add(Card);
        }
        const int32 FailuresBefore = Run.Failures.Num();
        Run.Release(*On, Cards, TEXT("reroute"), ELDCombatReject::None, MoveTemp(Probe));
        for (int32 Index = FailuresBefore; Index < Run.Failures.Num(); ++Index) { AddError(Run.Failures[Index]); bGood = false; }
    };

    // tab: the release lands normally and records its tab share of the damage; the caster's next primary basic there settles it.
    {
        bool bTabbed = false, bImmediateStun = false, bQueued = false, bStunned = false, bImmediateDamage = false, bPaid = false;
        bool bDamageOnlyHalf = false, bStunUnchanged = false;
        int32 StunsBeforeSettle = 0;
        int64 HpBefore = 0, HpAfterBasic = 0;
        Cast(TEXT("craft_q_targeted"), {TEXT("build_snare"), TEXT("build_tab")}, [&](int32 Step)
        {
            FLDBodyCombatState& Struck = F.Body(Run.Target);
            if (Step == -1) { HpBefore = Struck.Resources.HpP2; }
            if (Step == 1)
            {
                bTabbed = Struck.Tabs.Num() == 1;
                bImmediateStun = !Struck.Stuns.IsEmpty();
                bImmediateDamage = Struck.Resources.HpP2 < HpBefore;
                bDamageOnlyHalf = Struck.Tabs.Num() == 1 && Struck.Tabs[0].Withheld.IsValid()
                    && Struck.Tabs[0].Withheld->PackageScaleBp == 3000 && Struck.Tabs[0].Withheld->StunDurationMs == 0;
                StunsBeforeSettle = Struck.Stuns.Num();
                FLDCombatHit Basic = FFixture::Hit(Run.Caster, Run.Target, 100);
                Basic.HitClass = ELDCombatHitClass::BasicPrimary;
                Basic.Source = SourceOf(ELDCombatSourceKind::Basic, TEXT(""));
                FString Error;
                if (!F.Apply(Basic, Error)) { AddError(TEXT("tab: the basic faults: ") + Error); }
                HpAfterBasic = Struck.Resources.HpP2;
                bQueued = Struck.Tabs.IsEmpty() && Derived(Run.Target);
            }
            if (Step == 2)
            {
                bStunned = !Struck.Stuns.IsEmpty();
                bStunUnchanged = Struck.Stuns.Num() == StunsBeforeSettle;
                bPaid = Struck.Resources.HpP2 < HpAfterBasic;
            }
        });
        bGood &= TestTrue(TEXT("tab: the release's hit leaves its tab"), bTabbed);
        bGood &= TestTrue(TEXT("tab: the first hit records only its share of the damage"), bDamageOnlyHalf);
        bGood &= TestTrue(TEXT("tab: its stun applies immediately"), bImmediateStun);
        bGood &= TestTrue(TEXT("tab: its damage applies immediately"), bImmediateDamage);
        bGood &= TestTrue(TEXT("tab: the caster's basic settles it"), bQueued);
        bGood &= TestTrue(TEXT("tab: settlement leaves the immediate stun unchanged"), bStunned && bStunUnchanged);
        bGood &= TestTrue(TEXT("tab: settlement applies the saved damage"), bPaid);
        // A skill crit is rolled before the tab takes the hit, so the tab settles it critical.
        TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
        FLDDemoEffectDefinition& TabRoute = Ledger->Routes.AddDefaulted_GetRef();
        TabRoute.Opcode = uint16(ELDDemoEffectOp::Tab);
        TabRoute.DurationMs = 4000;
        TabRoute.RatioBp = 5000;
        FLDCombatHit Sure = FFixture::Hit(Run.Caster, Run.Target, 1000);
        Sure.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_targeted"));
        Sure.bDirectAbilityDamage = true;
        Sure.SkillCritChanceBp = 10000;
        Sure.TargetHPRatioBp = 1000;
        Sure.CastLedger = Ledger;
        FLDBodyCombatState& Owed = F.Body(Run.Target);
        Owed.Tabs.Reset();
        Owed.ShatterBp=5000;
        Owed.ShatterUntilMs=Run.NowMs+10000;
        Owed.ElementMark.Kind=ELDCombatElement::Shock;
        Owed.ElementMark.ExpiresAtMs=Run.NowMs+12000;
        Owed.ElementMark.ShockHits=0;
        const int64 InitialHp = Owed.Resources.HpP2;
        FString CritError;
        bGood &= TestTrue(TEXT("tab: a sure crit lands: ") + CritError, F.Apply(Sure, CritError));
        const int64 InitialDamage=InitialHp-Owed.Resources.HpP2;
        bGood &= TestTrue(TEXT("tab: the first hit consumes shatter"),Owed.ShatterBp==0 && Owed.ElementMark.ShockHits==1);
        bGood &= TestTrue(TEXT("tab: the deferred hit keeps its crit"), Owed.Tabs.Num() == 1 && Owed.Tabs[0].Withheld.IsValid()
            && Owed.Tabs[0].Withheld->bCritical && Owed.Tabs[0].Withheld->PackageScaleBp == 5000);
        bGood &= TestTrue(TEXT("tab: the target-health contribution is fixed at the original hit"),
            Owed.Tabs.Num() == 1 && Owed.Tabs[0].Withheld.IsValid()
                && Owed.Tabs[0].Withheld->BaseP2 == 1000 + InitialHp / 10
                && Owed.Tabs[0].Withheld->TargetHPRatioBp == 0);
        const int64 ExpiresAt=Owed.Tabs.Num()==1?Owed.Tabs[0].UntilMs:Run.NowMs;
        Owed.Action.Emplace().ReleaseAtMs=ExpiresAt+4;
        bGood &= TestEqual(TEXT("tab: the authority stops at expiry before a later action"),
            FAccess::NextDueMs(*F.Driver,ExpiresAt-1),ExpiresAt);
        FString ExpiryError;
        const bool bExpired=FAccess::AdvanceRoutes(*F.Driver,ExpiresAt,ExpiryError);
        const TArray<FLDCombatHit>& ExpiredHits=FAccess::PendingHits(*F.Driver);
        bGood &= TestTrue(TEXT("tab: expiry queues its damage-only share: ")+ExpiryError,bExpired
            && Owed.Tabs.IsEmpty() && ExpiredHits.ContainsByPredicate([](const FLDCombatHit& Pending)
                {return Pending.PackageScaleBp==5000&&Pending.StunDurationMs==0;}));
        Owed.Action.Reset();
        Owed.AttributeProjection.Final.ResistP2=2000;
        const int64 BeforeSettlement=Owed.Resources.HpP2;
        F.Now(ExpiresAt);
        bGood &= TestTrue(TEXT("tab: expiry damage settles: ")+ExpiryError,F.Flush(ExpiryError));
        bGood &= TestEqual(TEXT("tab: expiry pays half the original damage despite later resistance changes"),
            BeforeSettlement-Owed.Resources.HpP2,InitialDamage/2);
        bGood &= TestEqual(TEXT("tab: expiry does not count as another shock hit"),Owed.ElementMark.ShockHits,1);
    }
    // shield_store: the release lands normally and also stores a share that bursts when its shield breaks.
    {
        bool bStored = false, bHeld = false, bBurst = false;
        Cast(TEXT("craft_q_self"), {TEXT("build_guard"), TEXT("build_shield_store")}, [&](int32 Step)
        {
            FLDBodyCombatState& Holder = F.Body(Run.Caster);
            if (Step == -1)
            {
                bStored = Holder.Branch.ShieldBranches.ContainsByPredicate([](const FLDCombatBranchState::FShieldBranch& Row) { return Row.Stored.IsValid(); });
                bHeld = Run.HitsTarget();
            }
            if (Step == 0)
            {
                FString Error;
                bBurst = F.Apply(FFixture::Hit(Run.Target, Run.Caster, Holder.Resources.ShieldP2 * 4 + 100000), Error) && Derived(Run.Target);
            }
        });
        bGood &= TestTrue(TEXT("shield_store: the shield holds a copy"), bStored);
        bGood &= TestTrue(TEXT("shield_store: the original release still lands"), bHeld);
        bGood &= TestTrue(TEXT("shield_store: a broken shield bursts it on the target"), bBurst);
    }
    // shield_store on a skill with no shield grants a fallback and stores its copy there.
    {
        bool bStored = false, bLanded = false, bFallback = false, bBurst = false;
        Cast(TEXT("craft_q_targeted"), {TEXT("build_shield_store")}, [&](int32 Step)
        {
            FLDBodyCombatState& Holder = F.Body(Run.Caster);
            if (Step == -1)
            {
                bStored = Holder.Branch.ShieldBranches.ContainsByPredicate([](const FLDCombatBranchState::FShieldBranch& Row) { return Row.Stored.IsValid(); });
                bLanded = Run.HitsTarget();
                // Phase 4 P4-A: 5% of max HP plus half the caster's resistance (shield_store.resist_ratio 0.5).
                const int64 Expected=Holder.Resources.MaxHpP2/20+Holder.AttributeProjection.Final.ResistP2/2;
                bFallback=Holder.Resources.ShieldP2==Expected;
            }
            if (Step == 0)
            {
                FString Error;
                bBurst = F.Apply(FFixture::Hit(Run.Target, Run.Caster, Holder.Resources.ShieldP2 * 4 + 100000), Error) && Derived(Run.Target);
            }
        });
        bGood &= TestTrue(TEXT("shield_store: fallback shield holds the payload copy"), bStored);
        bGood &= TestTrue(TEXT("shield_store: original release still lands"), bLanded);
        bGood &= TestTrue(TEXT("shield_store: no-shield fallback is five percent of max HP plus half the resistance"), bFallback);
        bGood &= TestTrue(TEXT("shield_store: breaking the fallback shield bursts its copy"), bBurst);
    }
    // A real compiled trap carries the designed share through its fuse and actual hit.
    {
        int64 OriginalScale=0, HpBefore=0;
        bool bTrap=false, bBlast=false, bDamage=false;
        Cast(TEXT("craft_q_ground"), {TEXT("build_mine")}, [&](int32 Step)
        {
            if (Step==-1)
            {
                for (const FLDCombatGroundEffect& Ground : FAccess::Ground(*F.Driver))
                {
                    if (Ground.bTrap) { bTrap=true; OriginalScale=Ground.Payload.PackageScaleBp; }
                }
                HpBefore=F.Body(Run.Target).Resources.HpP2;
            }
            if (Step>=0)
            {
                for (const FLDCombatHit& Hit : FAccess::PendingHits(*F.Driver))
                {
                    if (Hit.Target==Run.Target && Hit.PackageScaleBp==OriginalScale/10000*6000+OriginalScale%10000*6000/10000)
                    { bBlast=true; }
                }
                if (bBlast)
                {
                    FString Error;
                    if (!F.Flush(Error)) { AddError(TEXT("mine blast: ")+Error); }
                    bDamage=F.Body(Run.Target).Resources.HpP2<HpBefore;
                }
            }
        });
        bGood &= TestTrue(TEXT("mine: the real release creates a trap"),bTrap);
        bGood &= TestTrue(TEXT("mine: the blast carries 60 percent of the release payload"),bBlast);
        bGood &= TestTrue(TEXT("mine: the scaled blast deals damage"),bDamage);
    }
    // An unused stored copy settles at the smaller expiry share.
    {
        bool bExpired=false, bQuarter=false;
        Cast(TEXT("craft_q_targeted"), {TEXT("build_shield_store")}, [&](int32 Step)
        {
            if (Step != -1) { return; }
            FLDBodyCombatState& Holder=F.Body(Run.Caster);
            if (!Holder.Shield.IsSet() || Holder.Resources.ShieldP2<=0) { return; }
            const int64 Expiry=Holder.Shield->ExpiresAtMs;
            F.Now(Expiry);
            FString Error;
            bExpired=FAccess::AdvanceBranches(*F.Driver,Expiry,Error);
            bQuarter=FAccess::PendingHits(*F.Driver).ContainsByPredicate([](const FLDCombatHit& Pending)
                { return Pending.DeliveryScaleBp==2500; });
            if (!bExpired) { AddError(TEXT("shield_store expiry: ")+Error); }
        });
        bGood &= TestTrue(TEXT("shield_store: fallback shield expiry is processed"),bExpired);
        bGood &= TestTrue(TEXT("shield_store: expiry queues a 25-percent payload copy"),bQuarter);
    }
    // The self yields: deferred at release, paid by their own rule (a hit on a body, standing in the zone).
    struct FYieldCase { const TCHAR* Key; TArray<const TCHAR*> Value; };
    const FYieldCase YieldCases[] = {
        {TEXT("craft_q_ground"), {TEXT("build_guard"), TEXT("build_share")}}};
    for (const FYieldCase& Yield : YieldCases)
    {
        bool bBaseline = false, bNoDuplicateFirstShare = false;
        int64 InitialShield = 0, Shield = 0;
        Cast(Yield.Key, Yield.Value, [&](int32 Step)
        {
            if (Step == -1)
            {
                InitialShield=F.Body(Run.Caster).Resources.ShieldP2;
                bBaseline=InitialShield>0;
            }
            if (Step == 1) { bNoDuplicateFirstShare=F.Body(Run.Caster).Resources.ShieldP2==InitialShield; }
            Shield = FMath::Max(Shield, F.Body(Run.Caster).Resources.ShieldP2);
        });
        const FString Name = FString(Yield.Value.Last()) + TEXT(" on ") + Yield.Key;
        bGood &= TestTrue(Name + TEXT(": the release grants one full baseline"), bBaseline);
        bGood &= TestTrue(Name + TEXT(": its first hit does not duplicate that baseline"), bNoDuplicateFirstShare);
        bGood &= TestTrue(Name + TEXT(": the release keeps its shield"), Shield > 0);
    }
    // Creations that double, link and burst (no preset build): a bag beside the impact and one behind the caster, the gang's
    // stake on the point with a line to each that a crossing body pays, and each bag's end throwing the release's shards.
    {
        int32 Placed = 0, Stakes = 0;
        bool bLinked = false, bBurst = false, bShown = false;
        Cast(TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_double_stall"), TEXT("build_gang"), TEXT("build_unpack")}, [&](int32 Step)
        {
            if (Step == -1)
            {
                for (const FLDCombatBag& Bag : FAccess::Bags(*F.Driver)) { ++(Bag.bStake ? Stakes : Placed); }
            }
            if (Step == 0) { F.Place(Run.Target, 120, -160); }
            if (Step == 1) { F.Place(Run.Target, 120, 160); }
            if (Step == 2)
            {
                bLinked = Derived(Run.Target);
                TArray<FLDObservedProjectileFact> Facts;
                FString Error;
                bShown = F.Driver->ReadObservedProjectiles(Facts, Error) && Facts.ContainsByPredicate([](const FLDObservedProjectileFact& Fact)
                { return Fact.Look == ELDObservedProjectileLook::CordonTape && Fact.LengthCm > 0; });
            }
            if (Step == 3) { for (FLDCombatBag& Bag : FAccess::Bags(*F.Driver)) { Bag.ExpiresAtMs = Run.NowMs; } }
            if (Step == 4) { bBurst = Derived(Run.Target); }
        });
        bGood &= TestEqual(TEXT("double_stall: the release leaves its bag at the point and at the caster"), Placed, 2);
        bGood &= TestEqual(TEXT("link_line: the release leaves one stake"), Stakes, 1);
        bGood &= TestTrue(TEXT("link_line: a body crossing a line from the stake pays the payload"), bLinked);
        bGood &= TestTrue(TEXT("link_line: the line is published to observers"), bShown);
        bGood &= TestTrue(TEXT("creation_burst: the ended bags throw the release's shards"), bBurst);
    }
    // zone_attach on a zone: it rides the first body the release struck.
    {
        bool bRides = false;
        Cast(TEXT("craft_q_ground"), {TEXT("build_gravity"), TEXT("build_gift")}, [&](int32 Step)
        {
            if (Step == 2) { F.Place(Run.Target, 500, 300); }
            if (Step == 3)
            {
                bRides = FAccess::Zones(*F.Driver).ContainsByPredicate([&](const FLDCombatZone& Zone)
                { return Zone.bAttach && FVector::Dist2D(Zone.CentreCm, F.Foot(Run.Target)) < 1.; });
            }
        });
        bGood &= TestTrue(TEXT("zone_attach: the zone follows its struck body"), bRides);
    }
    // 反弹板 (escort_bag): the board behind the caster turns enemy flights back.
    {
        bool bBoard = false;
        Cast(TEXT("craft_q_self"), {TEXT("build_escort")}, [&](int32 Step)
        {
            if (Step == -1)
            {
                bBoard = FAccess::Bags(*F.Driver).ContainsByPredicate([](const FLDCombatBag& Bag) { return Bag.bEscort && Bag.bReflect; });
            }
        });
        bGood &= TestTrue(TEXT("escort_bag: the release leaves a reflecting board"), bBoard);
    }
    // zone_attach on a self zone: its caster stands in it first, so it rides the caster.
    {
        bool bOnCaster = false;
        Cast(TEXT("craft_q_self"), {TEXT("build_gravity"), TEXT("build_gift")}, [&](int32 Step)
        {
            if (Step == 2) { F.Place(Run.Caster, -400, 0); }
            if (Step == 3)
            {
                bOnCaster = FAccess::Zones(*F.Driver).ContainsByPredicate([&](const FLDCombatZone& Zone)
                { return Zone.bAttach && FVector::Dist2D(Zone.CentreCm, F.Foot(Run.Caster)) < 1.; });
            }
        });
        bGood &= TestTrue(TEXT("zone_attach: a self zone rides its caster"), bOnCaster);
    }
    // zone_attach on a bag no hit claimed: the first body that walks up to it carries it beside itself.
    {
        bool bCarried = false;
        FString Seen;
        Cast(TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_gift")}, [&](int32 Step)
        {
            if (Step == -1)
            {
                for (FLDCombatBag& Bag : FAccess::Bags(*F.Driver))
                { if (Bag.Payload.CastLedger.IsValid()) { Bag.Payload.CastLedger->AttachTo = FLDCombatBodyRef(); } }
            }
            if (Step == 0 && FAccess::Bags(*F.Driver).Num() > 0)
            {
                // Place is relative to the caster's start (placed at 0, 0).
                const FLDCombatBag& Bag = FAccess::Bags(*F.Driver)[0];
                const FVector At = Bag.CentreCm - F.Foot(Run.Caster);
                F.Place(Run.Target, At.X + Bag.BodyRadiusCm, At.Y);
            }
            if (Step == 1) { F.Place(Run.Target, 900, 900); }
            if (Step == 2)
            {
                const TArray<FLDCombatBag>& Live = FAccess::Bags(*F.Driver);
                bCarried = Live.Num() > 0 && FAccess::BagGap(Live[0], F.Foot(Run.Target)) < 100.;
                Seen = Live.Num() == 0 ? FString(TEXT("no bag")) : FString::Printf(TEXT("bag at %s, target at %s"),
                    *Live[0].CentreCm.ToCompactString(), *F.Foot(Run.Target).ToCompactString());
            }
        });
        bGood &= TestTrue(TEXT("zone_attach: a bag rides beside the first body that touches it: ") + Seen, bCarried);
    }
    // Slingshot: a pull card on a pushing skill pulls by its own distance, then flings by the rest of the push on the way it
    // pulled: on past the caster (here away from the locked target), whatever the caster faces.
    {
        bool bSplit = false, bQueued = false, bFlung = false, bAimed = false;
        Run.CasterYaw = 90.;
        Cast(TEXT("craft_q_targeted"), {TEXT("build_heavy"), TEXT("build_hook")}, [&](int32 Step)
        {
            if (Step == -1)
            {
                bSplit = FAccess::PendingHits(*F.Driver).ContainsByPredicate([&](const FLDCombatHit& Hit)
                { return Hit.Target == Run.Target && Hit.bKnockbackPull && Hit.FlingCm > 0; });
            }
            // The pull lands in step 0's hits and its fling fires within the next 200 ms step: apply step 0's hits here.
            if (Step == 0)
            {
                FString Error;
                if (!F.Flush(Error)) { AddError(TEXT("slingshot: the pull faults: ") + Error); }
                bQueued = FAccess::Flings(*F.Driver).Num() == 1;
                bAimed = bQueued && FVector::DotProduct(FAccess::Flings(*F.Driver)[0].Push.FlingHeading, FVector(-1, 0, 0)) > .99;
            }
            if (Step == 6) { bFlung = FAccess::Flings(*F.Driver).IsEmpty(); }
        });
        Run.CasterYaw = 0.;
        bGood &= TestTrue(TEXT("slingshot: the pull keeps the push apart"), bSplit);
        bGood &= TestTrue(TEXT("slingshot: the pulled body waits for its fling"), bQueued);
        bGood &= TestTrue(TEXT("slingshot: and is flung"), bFlung);
        bGood &= TestTrue(TEXT("slingshot: on past the caster, not back along the aim"), bAimed);
    }
    // blink_back: the release opens its window; the cooling key dashes the caster to the release's bag.
    {
        bool bWindow = false, bBlinked = false;
        Cast(TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_on_my_way")}, [&](int32 Step)
        {
            FLDBodyCombatState& Body = F.Body(Run.Caster);
            if (Step == -1) { bWindow = Body.BlinkBacks.Num() == 1; }
            if (Step == 0)
            {
                // The caster walks off from the bag before the second press.
                F.Place(Run.Caster, -800, 0);
                FString Error;
                bool bDone = false;
                bBlinked = FAccess::TryBlinkBack(*F.Driver, Body, F.Actor(Run.Caster), SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground")),
                    Run.NowMs, bDone, Error) && bDone && Body.BlinkBacks.IsEmpty() && Body.DashUntilMs > Run.NowMs;
            }
        });
        bGood &= TestTrue(TEXT("blink_back: the release opens its window"), bWindow);
        bGood &= TestTrue(TEXT("blink_back: the second press dashes to the bag"), bBlinked);
    }
    // blink_back: a pushed body stays the anchor for the whole window from the hit, long after its slide stopped.
    {
        FAccess::ClearBags(*F.Driver);
        FAccess::Ground(*F.Driver).Reset();
        FAccess::Zones(*F.Driver).Reset();
        FLDBodyCombatState& Caster = F.Body(Run.Caster);
        FLDBodyCombatState& Pushed = F.Body(Run.Target);
        Pushed.Knockbacks.Reset();
        const FGuid Effect = FGuid::NewGuid();
        Caster.BlinkBacks.Reset();
        Caster.BlinkBacks.Add({TEXT("craft_q_ground"), Effect, Run.NowMs + 3000, 3000, {}});
        FAccess::NoteBlinkAnchor(*F.Driver, Run.Caster.Victim.EntityId, Effect, Run.NowMs + 1200, &Pushed);
        FVector Spot;
        double StandOff = 0;
        const bool bAnchored = FAccess::BlinkSpot(*F.Driver, Caster, Effect, F.Foot(Run.Caster), Spot, StandOff)
            && FVector::Dist2D(Spot, F.Foot(Run.Target)) < 1. && StandOff > 0;
        bGood &= TestTrue(TEXT("blink_back: the pushed body is the anchor after its slide"), bAnchored);
        bGood &= TestEqual(TEXT("blink_back: the push restarts the window from the hit"), Caster.BlinkBacks[0].UntilMs, Run.NowMs + 4200);
        Caster.BlinkBacks.Reset();
    }
    // link_line: zones and tapes are valid endpoints; a lone stake links back to its caster.
    {
        FAccess::ClearBags(*F.Driver);
        FAccess::Ground(*F.Driver).Reset();
        FAccess::Zones(*F.Driver).Reset();
        FAccess::Tapes(*F.Driver).Reset();
        auto Ledger=MakeShared<FLDCombatCastLedger>();
        FLDDemoEffectDefinition& Route=Ledger->Routes.AddDefaulted_GetRef();
        Route.Opcode=uint16(ELDDemoEffectOp::LinkLine);
        FLDCombatBag Stake;
        Stake.bStake=true;
        Stake.HpP2=100;
        Stake.CreatedSerial=9001;
        Stake.ObservedKey=FGuid::NewGuid();
        Stake.BodyRadiusCm=30.;
        Stake.CentreCm=F.Foot(Run.Caster)+FVector(400.,0.,0.);
        Stake.Payload.SourceEntity=Run.Caster.Victim.EntityId;
        Stake.Payload.SourceBody=Run.Caster;
        Stake.Payload.CastLedger=Ledger;
        FAccess::Bags(*F.Driver).Add(Stake);

        TArray<FLDCombatLinkSegment> Links;
        FAccess::Bags(*F.Driver)[0].CentreCm=F.Foot(Run.Caster);
        FAccess::LinkSegments(*F.Driver,Links);
        bGood &= TestTrue(TEXT("link_line: a stake on its caster has no zero-length segment"),Links.IsEmpty());
        TArray<FLDObservedProjectileFact> Facts;
        FString ObserveError;
        FLDObserverLedger Observer;
        bool bReset=false;
        TArray<FGuid> Removed;
        TArray<FLDObservedProjectileView> Views;
        bGood &= TestTrue(TEXT("link_line: observer starts"),
            Observer.Begin(1,ObserveError) && Observer.Bind(ELDLifePhase::Alive,1,bReset,ObserveError));
        if (!TestTrue(TEXT("link_line: observations read"),F.Driver->ReadObservedProjectiles(Facts,ObserveError))) { return false; }
        TArray<const FLDObservedProjectileFact*> Visible;
        for (const auto& Fact : Facts) { Visible.Add(&Fact); }
        bGood &= TestTrue(TEXT("link_line: the overlapping stake does not reject the observation frame"),
            Observer.SampleProjectiles(Visible,Removed,Views,ObserveError));
        ALDCharacter& OwnerActor=F.Actor(Run.Caster);
        const FVector OriginalLocation=OwnerActor.GetActorLocation();
        OwnerActor.SetActorLocation(OriginalLocation+FVector(100.,0.,0.));
        FAccess::LinkSegments(*F.Driver,Links);
        bGood &= TestEqual(TEXT("link_line: moving the caster restores the link"),Links.Num(),1);
        OwnerActor.SetActorLocation(OriginalLocation);
        FAccess::Bags(*F.Driver)[0].CentreCm=Stake.CentreCm;
        FAccess::LinkSegments(*F.Driver,Links);
        const bool bSoloUsesCaster=Links.Num()==1
            && ((FVector::Dist2D(Links[0].A,Stake.CentreCm)<1.&&FVector::Dist2D(Links[0].B,F.Foot(Run.Caster))<1.)
                ||(FVector::Dist2D(Links[0].B,Stake.CentreCm)<1.&&FVector::Dist2D(Links[0].A,F.Foot(Run.Caster))<1.));

        FLDCombatZone Zone;
        Zone.EffectId=FGuid::NewGuid();
        Zone.SourceEntity=Run.Caster.Victim.EntityId;
        Zone.CreatedSerial=9002;
        Zone.CentreCm=Stake.CentreCm+FVector(0.,500.,0.);
        FAccess::Zones(*F.Driver).Add(Zone);
        FAccess::LinkSegments(*F.Driver,Links);
        const bool bZoneEndpoint=Links.Num()==1
            && ((FVector::Dist2D(Links[0].A,Stake.CentreCm)<1.&&FVector::Dist2D(Links[0].B,Zone.CentreCm)<1.)
                ||(FVector::Dist2D(Links[0].B,Stake.CentreCm)<1.&&FVector::Dist2D(Links[0].A,Zone.CentreCm)<1.));

        FLDCombatZone Zone2=Zone;
        Zone.ObservedKey=FGuid::NewGuid();
        Zone2.ObservedKey=FGuid::NewGuid();
        Zone2.CreatedSerial=9003;
        Zone2.CentreCm+=FVector(100.,0.,0.);
        FAccess::Zones(*F.Driver)={Zone,Zone2};
        FAccess::LinkSegments(*F.Driver,Links);
        bGood &= TestTrue(TEXT("link_line: zones from one release have distinct link keys"),
            Links.Num()==2 && Links[0].Key.IsValid() && Links[1].Key.IsValid() && Links[0].Key!=Links[1].Key);

        FAccess::Zones(*F.Driver).Reset();
        FLDCombatTape Tape;
        Tape.EffectId=FGuid::NewGuid();
        Tape.SourceEntity=Run.Caster.Victim.EntityId;
        Tape.A=Stake.CentreCm+FVector(0.,300.,0.);
        Tape.B=Stake.CentreCm+FVector(0.,700.,0.);
        FAccess::Tapes(*F.Driver).Add(Tape);
        FAccess::LinkSegments(*F.Driver,Links);
        const FVector TapeCentre=(Tape.A+Tape.B)*.5;
        const bool bTapeEndpoint=Links.Num()==1
            && ((FVector::Dist2D(Links[0].A,Stake.CentreCm)<1.&&FVector::Dist2D(Links[0].B,TapeCentre)<1.)
                ||(FVector::Dist2D(Links[0].B,Stake.CentreCm)<1.&&FVector::Dist2D(Links[0].A,TapeCentre)<1.));
        bGood &= TestTrue(TEXT("link_line: a lone stake connects to its caster"),bSoloUsesCaster);
        bGood &= TestTrue(TEXT("link_line: a zone is an endpoint"),bZoneEndpoint);
        bGood &= TestTrue(TEXT("link_line: a tape is an endpoint"),bTapeEndpoint);
    }
    return bGood;
}

// all_in, charge, low_hp_amp and tally_double multiply the release package; past the damage evaluator's x10 domain the
// release settles at x10 (LD_COMBAT_PACKAGE_CLAMP) instead of failing the authority step.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftPackageClampTest, "Lockdown.Rules.SkillCraft.PackageClamp",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillCraftPackageClampTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDBuildPrimitivesTests::ReleaseMatrix;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoContentDefinitions& Defs = F.Catalog->Get();
    FRun Run(F, Defs);
    Run.Controller = F.World->SpawnActor<ALDPlayerController>();
    Run.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    Run.Capacity = LDProgression::CardCapacity(Defs.Parameters, Run.Level);
    if (!TestNotNull(TEXT("The caster has a controller"), Run.Controller)) { return false; }
    const TCHAR* const Delivery = TEXT("craft_q_targeted");
    const FLDDemoAbilityDefinition* On = nullptr;
    FString Error;
    if (!TestTrue(TEXT("The targeted delivery exists"), F.Catalog->FindAbility(Delivery, On, Error) && On)) { return false; }
    FLDGrowthBuild Build = Run.StartFor(*On);
    TArray<const FLDDemoCardDefinition*> Cards;
    // The unclamped product of the authored rows: all_in's cap, charge's growth, low_hp_amp at nine missing tenths and the
    // tally's doubling.
    int64 ProductBp = 10000;
    const auto Grow = [&ProductBp](int64 Bp) { ProductBp = ProductBp * Bp / 10000; };
    for (const TCHAR* Id : {TEXT("build_all_in"), TEXT("build_charge"), TEXT("build_desperado"), TEXT("build_tally")})
    {
        const FLDDemoCardDefinition* Card = Defs.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; });
        if (!TestNotNull(FString(TEXT("Card ")) + Id, Card)) { return false; }
        // The tally is a body card: it doubles whichever skill releases when its punches are due.
        if (Card->Form == ELDCardForm::Body)
        {
            Run.BodyCards.Add(Id);
            for (const FLDDemoEffectDefinition& Row : Card->Effects) { if (Row.GetOp() == ELDDemoEffectOp::TallyDouble) { Grow(20000); } }
            continue;
        }
        const LDProgression::FInstallCheck Check = Run.Install(Build, *On, *Card);
        if (!TestTrue(FString::Printf(TEXT("%s installs on %s (%s)"), Id, Delivery, FRun::FitName(Check.Fit)),
            Check.Fit == LDProgression::EInstallFit::Fits)) { return false; }
        Cards.Add(Card);
        for (const FLDDemoEffectDefinition& Row : Card->Effects)
        {
            switch (Row.GetOp())
            {
            case ELDDemoEffectOp::AllIn: Grow(Row.MultiplierBp); break;
            case ELDDemoEffectOp::Charge: Grow(10000 + Row.RatioBp); break;
            case ELDDemoEffectOp::LowHpAmp: Grow(10000 + 9 * Row.RatioBp); break;
            case ELDDemoEffectOp::TallyDouble: Grow(20000); break;
            default: break;
            }
        }
    }
    bool bGood = TestTrue(FString::Printf(TEXT("The stacked package exceeds x10 before the clamp (%lld bp)"), ProductBp), ProductBp > 100000);
    // A full bar (the harness), the tally's punches due and nine tenths of the caster's health missing.
    Run.Prime = [&F, &Run]()
    {
        FLDBodyCombatState& Body = F.Body(Run.Caster);
        Body.TallyHits = 64;
        Body.Resources.HpP2 = FMath::Max<int64>(1, Body.Resources.MaxHpP2 / 20);
    };
    int64 ReleasedScaleBp = 0;
    int64 HpBefore = 0;
    bool bLanded = false;
    const int32 FailuresBefore = Run.Failures.Num();
    Run.Release(*On, Cards, TEXT("package clamp"), ELDCombatReject::None, [&](int32 Step)
    {
        FLDBodyCombatState& Struck = F.Body(Run.Target);
        if (Step == -1) { HpBefore = Struck.Resources.HpP2; }
        for (const FLDCombatHit& Hit : FAccess::PendingHits(*F.Driver))
        {
            if (Hit.Target == Run.Target && !Hit.bDerived && Hit.Source.DefinitionId == FName(Delivery))
            {
                ReleasedScaleBp = FMath::Max(ReleasedScaleBp, Hit.PackageScaleBp);
            }
        }
        bLanded = bLanded || Struck.Resources.HpP2 < HpBefore;
    });
    for (int32 Index = FailuresBefore; Index < Run.Failures.Num(); ++Index) { AddError(Run.Failures[Index]); bGood = false; }
    bGood &= TestEqual(TEXT("The release's hit carries the x3 release growth cap"), ReleasedScaleBp, LDCombatSourceRules::ReleaseGrowthCapBp);
    bGood &= TestTrue(TEXT("The clamped release deals its damage"), bLanded || F.Body(Run.Target).Resources.HpP2 < HpBefore);
    return bGood;
}

// PERF-04: a projection indexes the effect operations its cards carry, so a card-effect read of an operation none of them
// carries returns at once. Over the library's full builds every operation reads exactly what a card-by-card read gives.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardOpIndexParityTest, "Lockdown.Rules.Combat.CardOpIndexParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardOpIndexParityTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    bool bGood = true;
    int32 Builds = 0, Carried = 0, Skipped = 0;
    for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
    {
        FLDGrowthBuild Build;
        int64 XP = 0;
        FString Error;
        if (!TestTrue(FString::Printf(TEXT("%s builds: %s"), Preset.Id, *Error), LDBreakoutPresets::Build(Content, Preset, Build, XP, Error))) { return false; }
        const FLDAttributeProjectionResult Projected = LDCombatSourceRules::ProjectBuildInput(
            LDProgression::CombatProjectionInput(&Content, Build), *Catalog);
        if (!TestTrue(FString::Printf(TEXT("%s projects"), Preset.Id), Projected.IsSuccess() && Projected.Value->bCardOpsIndexed)) { return false; }
        ++Builds;
        const FLDAttributeProjection& Indexed = Projected.Value.GetValue();
        FLDAttributeProjection ByCard = Indexed;
        ByCard.bCardOpsIndexed = false;
        for (int32 Op = 0; Op < FLDAttributeProjection::CardOpWords * 64; ++Op)
        {
            TArray<FLDPassiveEffectRef> Fast, Slow;
            FString FastError, SlowError;
            const bool bFast = LDCombatSourceRules::CollectCardEffects(Indexed, ELDDemoEffectOp(Op), Catalog.Get(), Fast, FastError);
            const bool bSlow = LDCombatSourceRules::CollectCardEffects(ByCard, ELDDemoEffectOp(Op), Catalog.Get(), Slow, SlowError);
            bool bSame = bFast == bSlow && FastError == SlowError && Fast.Num() == Slow.Num();
            for (int32 Index = 0; bSame && Index < Fast.Num(); ++Index)
            {
                const FLDPassiveEffectRef& A = Fast[Index];
                const FLDPassiveEffectRef& B = Slow[Index];
                bSame = A.Key == B.Key && A.Serial == B.Serial && A.Source == B.Source && A.TargetKind == B.TargetKind
                    && A.Active == B.Active && A.Element == B.Element
                    && FLDDemoEffectDefinition::StaticStruct()->CompareScriptStruct(&A.Effect, &B.Effect, PPF_None);
            }
            if (!bSame)
            {
                bGood = false;
                AddError(FString::Printf(TEXT("%s: operation %d reads differently"), Preset.Id, Op));
            }
            Carried += Slow.IsEmpty() ? 0 : 1;
            Skipped += Indexed.MayCarryCardOp(uint16(Op)) ? 0 : 1;
        }
    }
    return TestTrue(FString::Printf(TEXT("The sweep reads carried operations and skips the rest (%d builds, %d carried, %d skipped)"),
        Builds, Carried, Skipped), bGood && Builds > 0 && Carried > 0 && Skipped > 0);
}
// Camp cards: a High, Elite or Ancient spawn draws distinct camp cards (Low and Boss none), an element card holds one of its
// elements, the cards take the stage's level, and a camp member holding 扎手 reflects a contender's hit like a player would.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampCardsTest, "Lockdown.Rules.Combat.Cards.CampCards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampCardsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoContentDefinitions& Content = F.Catalog->Get();
    const FLDDemoContentParameters& Params = Content.Parameters;
    bool bGood = TestTrue(TEXT("Low and Boss spawns carry no cards; the others carry some"),
        LDCampGrowth::CardCount(Params, ELDDemoCampTier::Low) == 0 && LDCampGrowth::CardCount(Params, ELDDemoCampTier::Boss) == 0
        && LDCampGrowth::CardCount(Params, ELDDemoCampTier::High) > 0 && LDCampGrowth::CardCount(Params, ELDDemoCampTier::Elite) > 0
        && LDCampGrowth::CardCount(Params, ELDDemoCampTier::Ancient) > 0 && LDCampGrowth::CardCount(Params, ELDDemoCampTier::Upper) > 0);
    {
        // Each tier reads its own CAMP.<Tier>Cards.
        FLDDemoContentParameters Distinct;
        Distinct.CampMidCards = 1; Distinct.CampHighCards = 2; Distinct.CampUpperCards = 3; Distinct.CampEliteCards = 4; Distinct.CampAncientCards = 5;
        bGood &= TestTrue(TEXT("Mid, High, Upper, Elite and Ancient spawns carry their own tier's card count"),
            LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::Low) == 0 && LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::Mid) == 1
            && LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::High) == 2 && LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::Upper) == 3
            && LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::Elite) == 4 && LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::Ancient) == 5
            && LDCampGrowth::CardCount(Distinct, ELDDemoCampTier::Boss) == 0);
    }
    for (const ELDDemoCampTier Tier : {ELDDemoCampTier::High, ELDDemoCampTier::Upper, ELDDemoCampTier::Elite, ELDDemoCampTier::Ancient})
    {
        const int32 Count = LDCampGrowth::CardCount(Params, Tier);
        TSet<FName> FirstDraws;
        for (int32 Seed = 0; Seed < 200; ++Seed)
        {
            FRandomStream Random(Seed);
            TArray<FLDCampCard> Cards;
            FString Error;
            if (!TestTrue(TEXT("The roll succeeds: ") + Error, LDCampGrowth::RollCards(Content, Tier, Random, Cards, Error)))
            {
                return false;
            }
            if (!Cards.IsEmpty()) { FirstDraws.Add(Cards[0].CardId); }
            TSet<FName> Ids;
            for (const FLDCampCard& Card : Cards)
            {
                const FLDDemoCardDefinition* Definition = nullptr;
                Ids.Add(Card.CardId);
                bGood &= F.Catalog->FindCardByName(Card.CardId, Definition, Error) && Definition->bCamp
                    && (Definition->ChooseElements.IsEmpty() ? Card.Element == ELDDemoElement::None
                        : Definition->ChooseElements.Contains(Card.Element));
            }
            bGood &= Cards.Num() == Count && Ids.Num() == Count;
        }
        // Over 200 spawns the first card lands on every camp card, not on one fixed card.
        bGood &= FirstDraws.Num() == Algo::CountIf(Content.Cards, [](const FLDDemoCardDefinition& Card) { return Card.bCamp; });
    }
    bGood &= TestTrue(TEXT("Each roll draws distinct camp cards with a valid element, and the first draw covers the whole pool"), bGood);
    const uint8 Level = LDCampGrowth::CardLevel(Params, 2);
    const TArray<FLDInstalledCardTerm> Terms = LDCampGrowth::CardTerms(Params, {{FName(TEXT("card_spiky_hide"))}}, 2);
    bGood &= TestTrue(TEXT("Stage 2 cards take the base level plus two stage steps, as body rows"),
        Level == FMath::Clamp<int64>(Params.CampCardBaseLevel + Params.CampCardLevelsPerStage * 2, 1, LDCampGrowth::MaxCardLevel)
        && Terms.Num() == 1 && Terms[0].Level == Level && Terms[0].Serial == 1 && Terms[0].TargetKind == ELDCardTargetKind::Body);

    const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::CampMember, 200000);
    const FLDCombatBodyRef Attacker = F.AddBody(ELDVictimKind::Contender, 200000);
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.AttributeProjection.InstalledCards = Terms;
    Body.BuildProjection = Body.AttributeProjection;
    FString Error;
    if (!TestTrue(TEXT("The contender's hit lands: ") + Error, F.Apply(FFixture::Hit(Attacker, Holder, 20000), Error))) { return false; }
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const FLDCombatHit* Reflect = Pending.FindByPredicate([](const FLDCombatHit& Hit) { return Hit.bReflect; });
    bGood &= TestTrue(TEXT("A camp member holding 扎手 reflects the hit at the contender"),
        Reflect && Reflect->Target == Attacker && Reflect->BaseP2 > 0
        && Reflect->Source.DefinitionId == FName(TEXT("card_spiky_hide")));
    // CAMP.ThornsShare (camp rebalance v3): a contender with the same cards and resistance, struck by the same hit, reflects
    // in full; the camp member reflects that share of it (a few P2 apart at most: the share floors the ratio, then the damage).
    {
        const int64 CampReflectP2 = Reflect ? Reflect->BaseP2 : 0;
        const FLDCombatBodyRef Peer = F.AddBody(ELDVictimKind::Contender, 200000);
        const FLDCombatBodyRef PeerAttacker = F.AddBody(ELDVictimKind::Contender, 200000);
        FLDBodyCombatState& PeerBody = F.Body(Peer);
        PeerBody.AttributeProjection = Body.AttributeProjection;
        PeerBody.BuildProjection = Body.BuildProjection;
        if (!TestTrue(TEXT("The hit on the contender holder lands: ") + Error, F.Apply(FFixture::Hit(PeerAttacker, Peer, 20000), Error))) { return false; }
        const FLDCombatHit* Full = FAccess::PendingHits(*F.Driver).FindByPredicate([&PeerAttacker](const FLDCombatHit& Hit)
            { return Hit.bReflect && Hit.Target == PeerAttacker; });
        const int64 ShareBp = Content.Parameters.CampThornsShareBp;
        const int64 WantP2 = Full ? Full->BaseP2 * ShareBp / 10000 : -1;
        bGood &= TestTrue(FString::Printf(TEXT("A camp member reflects CAMP.ThornsShare of a contender's thorns (camp %lld, contender %lld, want %lld)"),
            CampReflectP2, Full ? Full->BaseP2 : -1, WantP2),
            ShareBp > 0 && ShareBp < 10000 && Full && CampReflectP2 > 0 && CampReflectP2 < Full->BaseP2
            && FMath::Abs(CampReflectP2 - WantP2) <= 3);
    }
    // Camp reset clears camp-card runtime state (last_stand, focus_attack_speed, chase_steal) and restores MaxWalkSpeed.
    const FLDDemoMonsterDefinition* Guardian = nullptr;
    if (!TestTrue(TEXT("monster_guardian exists"), F.Catalog->FindMonsterByName(TEXT("monster_guardian"), Guardian, Error) && Guardian))
    {
        return false;
    }
    FLDBodyCombatState& AttackerBody = F.Body(Attacker);
    AttackerBody.BuildProjection.Final.MoveSpeedCmPerSec = Content.Parameters.MoveSpeedCmPerSec.Base;
    AttackerBody.AttributeProjection = AttackerBody.BuildProjection;
    Body.MonsterId = TEXT("monster_guardian");
    Body.CampStage = 0;
    Body.Resources.MaxHpP2 = Guardian->HPP2;
    Body.Resources.HpP2 = Guardian->HPP2 / 10;
    Body.BuildProjection.Final.MoveSpeedCmPerSec = Guardian->MoveSpeedCmPerSec;
    Body.BuildProjection.Final.AttackSpeed = Guardian->AttackSpeed;
    Body.BuildProjection.Final.AttackRangeCm = Guardian->AttackRangeCm;
    Body.BuildProjection.InstalledCards = LDCampGrowth::CardTerms(Params,
        {{FName(TEXT("card_hang_on"))}, {FName(TEXT("card_heated_up"))}, {FName(TEXT("card_sticky_fists"))}}, 0);
    for (int32 Word = 0; Word < FLDAttributeProjection::CardOpWords; ++Word) { Body.BuildProjection.CardOps[Word] = ~uint64(0); }
    Body.BuildProjection.bCardOpsIndexed = true;
    Body.AttributeProjection = Body.BuildProjection;
    ALDCharacter& CampActor = F.Actor(Holder);
    CampActor.GetCharacterMovement()->MaxWalkSpeed = 208.f;
    Body.bLastStandUsed = true;
    Body.LastStandUntilMs = 9000;
    Body.FocusHits = 4;
    Body.FocusTarget = Attacker;
    Body.FocusUntilMs = 9000;
    Body.ChaseStacks = 5;
    Body.ChaseTarget = Attacker;
    Body.ChaseUntilMs = 9000;
    Body.Slows.Add({Attacker.Victim.EntityId, FGuid::NewGuid(), 9000, 4000});
    if (!TestTrue(TEXT("Pre-reset temporary terms apply: ") + Error,
            FAccess::InstallBodyProjection(*F.Driver, Body, &CampActor, Body.BuildProjection, 1000, Error)
            && FAccess::InstallBodyProjection(*F.Driver, AttackerBody, &F.Actor(Attacker), AttackerBody.BuildProjection, 1000, Error)))
    {
        return false;
    }
    bGood &= TestTrue(TEXT("Before reset the camp walk speed is altered and the contender is chase-slowed"),
        !FMath::IsNearlyEqual(CampActor.GetCharacterMovement()->MaxWalkSpeed, 208.f, 0.1f)
        && AttackerBody.AppliedTemporary.MoveSlowBp > 0);
    FLDCampResetInput ResetInput;
    ResetInput.Body = Holder;
    ResetInput.ReturnEpoch = 1;
    ResetInput.bInPlace = true;
    ResetInput.ExpectedResourceRevision = Body.Resources.Revision;
    ResetInput.ExpectedStateRevision = Body.StateRevision;
    const bool bResetRan = FAccess::CampReset(*F.World, *F.Mode, *F.Driver, ResetInput, 2000, Error);
    bGood &= TestTrue(TEXT("Camp reset commits cleanly: ") + Error, bResetRan);
    bGood &= TestTrue(TEXT("Camp reset clears last_stand, focus and chase, unslows the contender and restores MaxWalkSpeed"),
        !Body.bLastStandUsed && Body.LastStandUntilMs == 0 && Body.FocusHits == 0 && Body.ChaseStacks == 0
        && AttackerBody.AppliedTemporary.MoveSlowBp == 0
        && FMath::IsNearlyEqual(CampActor.GetCharacterMovement()->MaxWalkSpeed, 208.f, 0.01f));
    // (Added last: new bodies may move the map's states under the references above.)
    // 浑身带电 on a camp member settles its element at the stage's card level, not at the growth level 1 camp members read.
    {
        const uint8 Stage = 3;
        const uint8 AuraLevel = LDCampGrowth::CardLevel(Params, Stage);
        const FLDCombatBodyRef Wired = F.AddBody(ELDVictimKind::CampMember, 200000);
        const FLDCombatBodyRef Striker = F.AddBody(ELDVictimKind::Contender, 200000);
        FLDBodyCombatState& WiredBody = F.Body(Wired);
        WiredBody.CampStage = Stage;
        WiredBody.AttributeProjection.InstalledCards = LDCampGrowth::CardTerms(Params,
            {{FName(TEXT("card_live_wire")), ELDDemoElement::Water}}, Stage);
        WiredBody.BuildProjection = WiredBody.AttributeProjection;
        if (!TestTrue(TEXT("The hit on the wired camp member lands: ") + Error, F.Apply(FFixture::Hit(Striker, Wired, 20000), Error)))
        {
            return false;
        }
        const FLDCombatElementMark& Mark = F.Body(Striker).ElementMark;
        bGood &= TestTrue(FString::Printf(TEXT("A stage %u camp member's 浑身带电 wets the striker at card level %u (got %d)"),
            uint32(Stage), uint32(AuraLevel), Mark.Applier.Level),
            AuraLevel > 1 && Mark.Kind == ELDCombatElement::Water && Mark.Applier.Level == AuraLevel
            && Mark.Applier.SourceEntity == Wired.Victim.EntityId);
    }
    return bGood;
}

namespace LDBuildPrimitivesTests
{
    const FLDCombatStatusView* OwnRow(const FLDCombatOwnerView& View, ELDDemoStatusId Id)
    { return View.Statuses.FindByPredicate([Id](const FLDCombatStatusView& Row) { return Row.StatusId == uint8(Id); }); }
}

// ST-03: each harmful own status names its applier's roster seat (the instance at the row's deadline); the owner itself, a
// camp member and none read 255.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOwnerStatusSourceSeatTest, "Lockdown.Rules.Combat.Owner.StatusSourceSeat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDOwnerStatusSourceSeatTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody();
    const FLDCombatBodyRef Foe = F.AddBody();
    const FLDCombatBodyRef Camp = F.AddBody(ELDVictimKind::CampMember);
    FAccess::SetMatch(*F.Mode);
    FAccess::Roster(*F.Mode) = {Owner.Victim.EntityId, Foe.Victim.EntityId};
    const FGuid FoeId = Foe.Victim.EntityId, CampId = Camp.Victim.EntityId, SelfId = Owner.Victim.EntityId;
    FLDBodyCombatState& Body = F.Body(Owner);
    // Overlapping roots: the camp's ends first, the contender's later one is shown. Overlapping stuns: the reverse.
    Body.Roots = {{FGuid::NewGuid(), CampId, 3000}, {FGuid::NewGuid(), FoeId, 5000}};
    Body.Stuns = {{FGuid::NewGuid(), FoeId, 2500}, {FGuid::NewGuid(), CampId, 4500}};
    Body.Disarms = {{FGuid::NewGuid(), SelfId, 4000}};
    // The strongest slow is the contender's, though the camp's weaker one lasts longer.
    Body.Slows = {{FGuid::NewGuid(), FoeId, 3000, 4000}, {FGuid::NewGuid(), CampId, 2000, 6000}};
    Body.Shield = FLDCombatShield{FGuid::NewGuid(), FoeId, 6000};
    Body.Resources.ShieldP2 = 500;
    FLDCombatCaller Caller;
    Caller.Match = F.Mode->GetMatchContext();
    Caller.EntityId = SelfId;
    FLDCombatOwnerView View;
    if (!TestTrue(TEXT("The owner view builds"), F.Driver->BuildOwnerView(Caller, View))) { return false; }
    const auto SourceOf = [&View](ELDDemoStatusId Id) { const FLDCombatStatusView* Row = OwnRow(View, Id); return Row ? Row->SourceContender : FGuid::NewGuid(); };
    TestTrue(TEXT("The latest root names the contender"), SourceOf(ELDDemoStatusId::Root) == FoeId);
    TestFalse(TEXT("The latest stun is the camp's: nobody"), SourceOf(ELDDemoStatusId::Stun).IsValid());
    TestFalse(TEXT("An own disarm names nobody"), SourceOf(ELDDemoStatusId::Disarm).IsValid());
    TestTrue(TEXT("The shown slow is the strongest one's applier"), SourceOf(ELDDemoStatusId::Slow) == FoeId);
    TestTrue(TEXT("A shield another contender granted names it"), SourceOf(ELDDemoStatusId::Shield) == FoeId);
    // An applier outside the roster names nobody.
    FAccess::Roster(*F.Mode) = {Owner.Victim.EntityId};
    TestTrue(TEXT("Only roster contenders are named"), F.Driver->BuildOwnerView(Caller, View) && !SourceOf(ELDDemoStatusId::Root).IsValid());
    return true;
}

// ST-03: the owner-only guard, stance, flop, lock-break, juggle and shatter windows show while they hold and go when they end.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOwnerStatusWindowsTest, "Lockdown.Rules.Combat.Owner.StatusWindows",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDOwnerStatusWindowsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody();
    const FLDCombatBodyRef Foe = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Foe, 300, 0);
    FAccess::SetMatch(*F.Mode);
    FAccess::Roster(*F.Mode) = {Foe.Victim.EntityId, Owner.Victim.EntityId};
    FLDBodyCombatState& Body = F.Body(Owner);
    Body.GuardFromMs = 1000;
    Body.GuardUntilMs = 3000;
    Body.GuardLeft = 2;
    Body.ResistUntilMs = 3100;
    Body.FlopUntilMs = 3200;
    Body.UnlockableUntilMs = 3300;
    Body.JuggleHolder = Foe.Victim.EntityId;
    Body.JuggleUntilMs = 3400;
    Body.JuggleSerial = Body.KnockbackSerial;
    Body.ShatterBp = 5000;
    Body.ShatterUntilMs = 3500;
    FLDCombatCaller Caller;
    Caller.Match = F.Mode->GetMatchContext();
    Caller.EntityId = Owner.Victim.EntityId;
    FLDCombatOwnerView View;
    if (!TestTrue(TEXT("The owner view builds"), F.Driver->BuildOwnerView(Caller, View))) { return false; }
    const auto Shows = [&View](ELDDemoStatusId Id, int64 UntilMs)
    { const FLDCombatStatusView* Row = OwnRow(View, Id); return Row && Row->ExpiresAtMs == UntilMs && Row->ControlBlocks == 0; };
    TestTrue(TEXT("The guard shows its counts left"), Shows(ELDDemoStatusId::ControlGuarded, 3000)
        && OwnRow(View, ELDDemoStatusId::ControlGuarded)->Stacks == 2);
    TestTrue(TEXT("The stance, flop and lock-break windows show"), Shows(ELDDemoStatusId::PushResist, 3100)
        && Shows(ELDDemoStatusId::FlopReady, 3200) && Shows(ELDDemoStatusId::LockFree, 3300));
    TestNull(TEXT("A juggle whose push has stopped is not shown"), OwnRow(View, ELDDemoStatusId::Juggled));
    TestTrue(TEXT("The shatter shows with nobody named"), Shows(ELDDemoStatusId::Shattered, 3500)
        && !OwnRow(View, ELDDemoStatusId::Shattered)->SourceContender.IsValid());
    auto* Move = Cast<ULDCharacterMovementComponent>(F.Actor(Owner).GetCharacterMovement());
    FString Error;
    TestTrue(TEXT("The body is pushed: ") + Error, Move && Move->StartDemoDash(FVector(1., 0., 0.), 300., .3, Error, true));
    TestTrue(TEXT("The juggle shows its holder while the push moves the body"), F.Driver->BuildOwnerView(Caller, View)
        && Shows(ELDDemoStatusId::Juggled, 3400) && OwnRow(View, ELDDemoStatusId::Juggled)->SourceContender == Foe.Victim.EntityId);
    // An unlimited guard has one square; a later knockback voids the juggle; a spent guard is gone.
    Body.GuardLeft = -1;
    ++Body.KnockbackSerial;
    TestTrue(TEXT("An unlimited guard shows once and a voided juggle is gone"), F.Driver->BuildOwnerView(Caller, View)
        && OwnRow(View, ELDDemoStatusId::ControlGuarded) && OwnRow(View, ELDDemoStatusId::ControlGuarded)->Stacks == 1
        && !OwnRow(View, ELDDemoStatusId::Juggled));
    Body.GuardLeft = 0;
    TestTrue(TEXT("A spent guard is gone"), F.Driver->BuildOwnerView(Caller, View) && !OwnRow(View, ELDDemoStatusId::ControlGuarded));
    Body.JuggleSerial = Body.KnockbackSerial;
    Body.GuardLeft = 1;
    F.Now(3500);
    TestTrue(TEXT("Every window is gone once it ends"), F.Driver->BuildOwnerView(Caller, View)
        && !OwnRow(View, ELDDemoStatusId::ControlGuarded) && !OwnRow(View, ELDDemoStatusId::PushResist) && !OwnRow(View, ELDDemoStatusId::FlopReady)
        && !OwnRow(View, ELDDemoStatusId::LockFree) && !OwnRow(View, ELDDemoStatusId::Juggled) && !OwnRow(View, ELDDemoStatusId::Shattered));
    return true;
}
#endif

// 弹球机: a push takes the stronger of its card's and the hotspot's rebound and transfer terms, once (its later legs keep
// what is left of them).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDailyPinballMergeTest, "Lockdown.Rules.Combat.Daily.PinballMerge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDailyPinballMergeTest::RunTest(const FString& Parameters)
{
    FLDCombatHit Bare;
    ALDCombatDirector::MergePinball(Bare, 6000, 2, 5000);
    TestTrue(TEXT("A push without cards takes the hotspot's terms and is marked"), Bare.KnockbackReboundBp == 6000
        && Bare.KnockbackRebounds == 2 && Bare.KnockbackTransferBp == 5000 && Bare.bPinball);
    FLDCombatHit Carded;
    Carded.KnockbackReboundBp = 8000;
    Carded.KnockbackRebounds = 1;
    Carded.KnockbackTransferBp = 3000;
    ALDCombatDirector::MergePinball(Carded, 6000, 2, 5000);
    TestTrue(TEXT("Each term keeps the stronger of card and hotspot, never both"), Carded.KnockbackReboundBp == 8000
        && Carded.KnockbackRebounds == 2 && Carded.KnockbackTransferBp == 5000);
    return true;
}

// ---- Phase 2E system layer (2E-1).
namespace LDBuildPrimitivesTests
{
// One crafted skill's projection: Cards on Host (copies repeated), level 1.
FLDAttributeProjection SkillCards(const TCHAR* Host, TArray<const TCHAR*> Cards)
{
    FLDAttributeProjection Projection;
    for (const TCHAR* Card : Cards)
    {
        FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = FName(Card);
        Term.Serial = uint16(Projection.InstalledCards.Num());
        Term.TargetKind = ELDCardTargetKind::Skill;
        Term.Active = FName(Host);
        Term.Level = 1;
    }
    return Projection;
}
}

// Phase 2E 预输入扩展: a Q/W/E/D press inside its cooldown's last COMBAT.PreInputCooldownTailSec or its caster's hard control's last
// COMBAT.PreInputControlTailSec joins the pre-input queue (and fires the first Actions phase it can) instead of being refused.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatPreInputTailsTest, "Lockdown.Rules.Combat.PreInputTails",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatPreInputTailsTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoGrammarParameters& G = F.Catalog->Get().Parameters.Grammar;
    bool bGood = TestTrue(TEXT("The tails are data: 0.3 s of cooldown (2026-12-18 smoothness decision), 0.25 s of hard control"),
        G.PreInputCooldownTailMs == 300 && G.PreInputControlTailMs == 250);
    using LDCombatPreInput::HoldsForTail;
    bGood &= TestTrue(TEXT("A cooldown with at most 0.2 s left holds; more, or none, holds nothing"),
        HoldsForTail(200, 0, 200, 250) && HoldsForTail(1, 0, 200, 250) && !HoldsForTail(201, 0, 200, 250) && !HoldsForTail(0, 0, 200, 250));
    bGood &= TestTrue(TEXT("A control with at most 0.25 s left holds; both in their tails hold; one past its tail does not"),
        HoldsForTail(0, 250, 200, 250) && !HoldsForTail(0, 251, 200, 250) && HoldsForTail(150, 200, 200, 250)
        && !HoldsForTail(150, 300, 200, 250) && !HoldsForTail(300, 100, 200, 250));
    bGood &= TestTrue(TEXT("A charged track is back with its first charge (2A-2's floor is already in ReadyAtMs)"),
        LDCombatPreInput::ChargeLeftMs(4150, 4000, 1, 4000) == 150 && LDCombatPreInput::ChargeLeftMs(9000, 4000, 2, 4000) == 1000
        && LDCombatPreInput::ChargeLeftMs(5000, 4000, 2, 4000) == 0 && LDCombatPreInput::ChargeLeftMs(3000, 4000, 1, 4000) == 0);

    // The authority's read on the innate D dash of a fixture contender.
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Now(10000);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    Record.Tracks.Reset();
    FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
    Track.Kind = ELDCombatSourceKind::Innate;
    Track.DefinitionId = LDCombatSourceRules::InnateDashId();
    Track.LastDurationMs = 4000;
    const FGuid Entity = Holder.Victim.EntityId;
    const auto Holds = [&](int64 ReadyAtMs)
    {
        Record.Tracks[0].ReadyAtMs = ReadyAtMs;
        return F.Driver->PreInputTailHolds(Entity, ELDCombatEntry::Dash);
    };
    bGood &= TestTrue(TEXT("A D press 0.15 s or 0.3 s before its cooldown ends waits; 0.4 s before is refused as before; a ready one goes now"),
        Holds(10150) && Holds(10300) && !Holds(10400) && !Holds(10000));
    Record.Tracks[0].ReadyAtMs = 10150;
    bGood &= TestTrue(TEXT("The tail press is buffered (no refusal receipt is told for it)"), F.Driver->ShouldBufferPreInput(Entity, ELDCombatEntry::Dash));
    Record.Tracks[0].ReadyAtMs = 0;
    FLDBodyCombatState& Body = F.Body(Holder);
    FLDCombatRoot& Stun = Body.Stuns.AddDefaulted_GetRef();
    Stun.EffectId = FGuid::NewGuid();
    Stun.ExpiresAtMs = 10200;
    bGood &= TestTrue(TEXT("0.2 s of stun left: the press waits"), F.Driver->PreInputTailHolds(Entity, ELDCombatEntry::Dash));
    Body.Stuns[0].ExpiresAtMs = 10400;
    bGood &= TestFalse(TEXT("0.4 s of stun left: refused as before"), F.Driver->PreInputTailHolds(Entity, ELDCombatEntry::Dash));
    Record.Tracks[0].ReadyAtMs = 10100;
    Body.Stuns[0].ExpiresAtMs = 10200;
    bGood &= TestTrue(TEXT("A cooldown and a stun both in their tails: the press waits for both"),
        F.Driver->PreInputTailHolds(Entity, ELDCombatEntry::Dash));
    return bGood;
}

// D 冲刺取消: a ready D pressed in the caster's own unreleased skill windup is no longer held behind it (its key reads ready);
// it cancels the windup, which pays no momentum and waits COMBAT.DashCancelRecastSec instead of its cooldown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatDashCancelsWindupTest, "Lockdown.Rules.Combat.DashCancelsWindup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatDashCancelsWindupTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const int64 RecastMs = F.Catalog->Get().Parameters.DashCancelRecastMs;
    bool bGood = TestEqual(TEXT("The recast is data: 1 s"), RecastMs, int64(1000));
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Now(10000);
    const TCHAR* const Named = TEXT("craft_q_directional");
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    Record.Build.Actives = {{FName(Named), ELDCombatEntry::Q}};
    Record.Tracks.Reset();
    FLDCombatTrack& Innate = Record.Tracks.AddDefaulted_GetRef();
    Innate.Kind = ELDCombatSourceKind::Innate;
    Innate.DefinitionId = LDCombatSourceRules::InnateDashId();
    TrackOf(F, Holder, Named, 0).LastDurationMs = 8000;
    const auto QReadyAt = [&]()
    {
        const FLDCombatTrack* Q = Record.Tracks.FindByPredicate([Named](const FLDCombatTrack& Row) { return Row.DefinitionId == FName(Named); });
        return Q ? Q->ReadyAtMs : int64(-1);
    };
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = 5000;
    FLDCombatAction Windup;
    Windup.Kind = ELDCombatActionKind::Ability;
    Windup.Key.Origin = ELDCombatRequestOrigin::Direct;
    Windup.Entry = ELDCombatEntry::Q;
    Windup.Source = SourceOf(ELDCombatSourceKind::Learned, Named);
    Windup.StartedAtMs = 9900;
    Windup.ReleaseAtMs = 10300;
    Body.Action = Windup;
    const FGuid Entity = Holder.Victim.EntityId;
    bGood &= TestFalse(TEXT("A ready D in the own Q windup is not held behind it"), F.Driver->ShouldBufferPreInput(Entity, ELDCombatEntry::Dash));
    bGood &= TestEqual(TEXT("and its key reads ready, not busy"),
        uint8(FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::Dash, 10000).Unavailable), uint8(ELDCombatReject::None));
    bGood &= TestTrue(TEXT("Another key is still held behind the windup"), F.Driver->ShouldBufferPreInput(Entity, ELDCombatEntry::W));
    Record.Tracks[0].ReadyAtMs = 15000;
    bGood &= TestTrue(TEXT("A cooling D waits behind the windup as before"), F.Driver->ShouldBufferPreInput(Entity, ELDCombatEntry::Dash));
    Record.Tracks[0].ReadyAtMs = 0;
    FAccess::CancelWindupForDash(*F.Driver, Record, Body, 10000);
    bGood &= TestTrue(FString::Printf(TEXT("The cancelled windup is gone, pays no momentum and its skill waits only the recast (ready at %lld)"),
        QReadyAt()), !Body.Action.IsSet() && Body.Resources.MomentumP2 == 5000 && QReadyAt() == 10000 + RecastMs);
    TrackOf(F, Holder, Named, 20000);
    Body.Action = Windup;
    FAccess::CancelWindupForDash(*F.Driver, Record, Body, 10000);
    bGood &= TestTrue(TEXT("A cooldown already running past the recast stays"), !Body.Action.IsSet() && QReadyAt() == 20000);
    Windup.ReleaseAtMs = 10000;
    Body.Action = Windup;
    bGood &= TestTrue(TEXT("A windup at its release moment is no longer cancelled"),
        F.Driver->ShouldBufferPreInput(Entity, ELDCombatEntry::Dash)
        && FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::Dash, 10000).Unavailable == ELDCombatReject::Busy);
    Body.Action = BasicAt(Holder, 7);
    Body.Action->StartedAtMs = 9900;
    Body.Action->ReleaseAtMs = 10300;
    bGood &= TestFalse(TEXT("A basic windup never holds the D (the accepted D interrupts it)"),
        F.Driver->ShouldBufferPreInput(Entity, ELDCombatEntry::Dash));
    Body.Action.Reset();
    return bGood;
}

// Phase 2E: an encore's repeat (再来一遍) replays no cast pose on its caster and flashes no skill slot; its name still reaches the
// owner's lane and its flight still flies. A punch's free cast (拳到技能来) keeps its cast pose and its gold slot flash.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEncoreQuietTest, "Lockdown.Rules.Combat.EncoreQuiet",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatEncoreQuietTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = TestTrue(TEXT("An encore trigger flashes no slot; a punch's free cast does; a hostless trigger never does"),
        !LDHUD::CardTriggerFlashesSlot({TEXT("card_encore"), TEXT("craft_q_self"), 1900, 5})
        && LDHUD::CardTriggerFlashesSlot({TEXT("card_fist_skill"), TEXT("craft_q_self"), 1900, 6})
        && !LDHUD::CardTriggerFlashesSlot({TEXT("card_hang_on"), NAME_None, 1000, 4}));
    for (const bool bEncore : {true, false})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
        F.Place(Holder, 0, 0);
        F.Place(Target, 150, 0);
        const TCHAR* const Named = TEXT("craft_q_directional");
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_fist_skill"), ELDCardTargetKind::Body, FName(Named)}})) { return false; }
        FLDBodyCombatState& Body = F.Body(Holder);
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
        Record.Projection = Body.AttributeProjection;
        Record.Build.Actives = {{FName(Named), ELDCombatEntry::Q}, {FName(CardHost), ELDCombatEntry::E}};
        TrackOf(F, Holder, Named, 0).ReadyAtMs = 100000;
        F.Now(1000);
        FLDCombatAction Swing = BasicAt(Target, 3);
        Swing.ComboStep = 3;
        FString Error;
        if (!TestTrue(TEXT("The third step lands: ") + Error, FAccess::LandBasic(*F.Driver, F.Actor(Holder), Body, Swing, Error))
            || !Drain(*this, F)) { return false; }
        auto& Queued = FAccess::AutoRecasts(*F.Driver);
        if (!TestEqual(TEXT("One repeat is queued"), Queued.Num(), 1)) { return false; }
        if (bEncore) { Queued[0].Card = FName(TEXT("card_encore")); }
        Body.Cues.ReleasedAtMs = 0;
        FAccess::CardTriggerCues(*F.Driver).Reset();
        if (!TestTrue(TEXT("The repeat releases: ") + Error, FAccess::RunAutoRecasts(*F.Driver, 1000, Error))) { return false; }
        const TArray<FLDCardTriggerCue>* Cues = FAccess::CardTriggerCues(*F.Driver).Find(Holder.Victim.EntityId);
        const FName Card(bEncore ? TEXT("card_encore") : TEXT("card_fist_skill"));
        bGood &= TestTrue(TEXT("The repeat's flight flies"), !FAccess::Projectiles(*F.Driver).IsEmpty());
        bGood &= TestTrue(TEXT("Its card still reaches the owner with the skill it rode"), Cues && Cues->ContainsByPredicate([&Card, Named](const FLDCardTriggerCue& Cue)
        { return Cue.Card == Card && Cue.Host == FName(Named); }));
        bGood &= TestEqual(bEncore ? TEXT("An encore replays no cast pose") : TEXT("A punch's free cast shows as a cast"),
            Body.Cues.ReleasedAtMs, int64(bEncore ? 0 : 1000));
    }
    return bGood;
}

// Phase 2E 掏兜 (力道 39): a third primary punch on a carrier lays one stack, never two from one punch (its extra strikes and
// copies landing in the same instant lay none); two stacks within 5 s knock the emblem; an overheated carrier (2F) needs one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatPickpocketSingleStackTest, "Lockdown.Rules.Combat.PickpocketSingleStack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatPickpocketSingleStackTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoMilestoneParameters& M = F.Catalog->Get().Parameters.Milestone;
    using LDMilestones::FPickpocketHit;
    FPickpocketHit Third;
    Third.bThirdPrimary = true;
    Third.Token = 7;
    FPickpocketHit Extra = Third;
    Extra.bExtraStrike = true;
    FPickpocketHit Rider = Third;
    Rider.bRider = true;
    FPickpocketHit Derived = Third;
    Derived.bDerived = true;
    FPickpocketHit Early;
    Early.Token = 8;
    bool bGood = TestTrue(TEXT("Only the third primary punch itself counts"), LDMilestones::PickpocketCounts(Third, 0, false)
        && !LDMilestones::PickpocketCounts(Extra, 0, false) && !LDMilestones::PickpocketCounts(Rider, 0, false)
        && !LDMilestones::PickpocketCounts(Derived, 0, false) && !LDMilestones::PickpocketCounts(Early, 0, false));
    bGood &= TestTrue(TEXT("The same punch on the same carrier in its window lays no second stack"),
        !LDMilestones::PickpocketCounts(Third, 7, true) && LDMilestones::PickpocketCounts(Third, 7, false)
        && LDMilestones::PickpocketCounts(Third, 6, true));
    // A punch whose hit lands twice in the same instant (its A06 copy keeps the step and the token), then the next punch.
    int32 Stacks = 0;
    uint64 Last = 0;
    bool bWindow = false;
    for (const FPickpocketHit& Hit : {Third, Third, Extra})
    {
        if (LDMilestones::PickpocketCounts(Hit, Last, bWindow)) { ++Stacks; Last = Hit.Token; bWindow = true; }
    }
    bGood &= TestEqual(TEXT("One punch, one stack"), Stacks, 1);
    FPickpocketHit Next = Third;
    Next.Token = 9;
    if (LDMilestones::PickpocketCounts(Next, Last, bWindow)) { ++Stacks; }
    bGood &= TestTrue(TEXT("The next third punch lays the second stack, which knocks the emblem"),
        Stacks == LDMilestones::PickpocketStacksToKnock(M, false) && Stacks == 2);
    bGood &= TestTrue(TEXT("Two stacks within 5 s; an overheated carrier drops it at one"), M.PickpocketWindowMs == 5000
        && LDMilestones::PickpocketStacksToKnock(M, true) == 1);
    return bGood;
}

// Phase 2F 重装接盘 (体格 39): while he carries the final's emblem, the first push of each wave (the emblem's serial) keeps 65%
// (a passive resistance in 1 / (1 + sum), so with other passive resistance it never goes below the 58% floor); the cut is
// spent by the push that moves him, and a new wave brings it back. An overheated carrier drops it at one 掏兜 stack.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMilestoneHeavyCarryTest, "Lockdown.Rules.Combat.Milestones.HeavyCarry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMilestoneHeavyCarryTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoMilestoneParameters& M = MilestoneTerms(F);
    const int64 FloorBp = F.Catalog->Get().Parameters.Grammar.PushKeepFloorBp;
    bool bGood = TestTrue(TEXT("The approved cut is 35% and the passive floor 58%"), M.HeavyCarryPushCutBp == 3500 && FloorBp == 5800);
    const FLDCombatBodyRef Holder = F.AddBody(), Pusher = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Holder);
    const FGuid Id = Holder.Victim.EntityId;
    FLDTurfRush& Rush = FAccess::Rush(*F.Mode);
    FString Error;
    TArray<FLDTurfEvent> Events;
    if (!TestTrue(TEXT("Rush begins: ") + Error, Rush.Begin({2, 2500, 75000, 150}, {{TEXT("final_delivery_0"), FVector2D(5000, 0), 250}}, Error)))
    { return false; }
    Rush.Mint(Id, FVector::ZeroVector, 1000, Events);
    bGood &= TestEqual(TEXT("Without the tier a carrier keeps the whole push"), FAccess::DisplacementKeep(*F.Driver, Body, 1000), int64(10000));
    SetTier(Body, ELDMilestoneStat::Physique, LDMilestones::TopTier);
    bGood &= TestEqual(TEXT("The top tier keeps 65% of the wave's first push"), FAccess::DisplacementKeep(*F.Driver, Body, 1000), int64(6500));
    F.Place(Holder, 0, 0);
    F.Place(Pusher, -200, 0);
    F.Now(1000);
    FLDCombatHit Push = FFixture::Hit(Pusher, Holder, 0);
    Push.KnockbackCm = 300;
    Push.KnockbackMs = 300;
    // A push a wall stopped dead issues no motion (StartDemoDash succeeds and the body stays): the cut is still there for
    // the push that moves him.
    const auto* HolderMove = Cast<ULDCharacterMovementComponent>(F.Actor(Holder).GetCharacterMovement());
    if (!TestNotNull(TEXT("The carrier's movement"), HolderMove)) { return false; }
    FAccess::SpendHeavyCarry(*F.Driver, Body, *HolderMove, 300., 195., 1000);
    bGood &= TestTrue(TEXT("A push that left him standing keeps the wave's cut"), !HolderMove->IsDashing()
        && FAccess::HeavyCarries(*F.Driver, Id) == 0 && FAccess::DisplacementKeep(*F.Driver, Body, 1000) == 6500);
    bGood &= TestTrue(TEXT("A push lands: ") + Error, FAccess::Knockback(*F.Driver, F.Actor(Holder), Body, Push, 1000, Error));
    bGood &= TestTrue(TEXT("The push moved him"), HolderMove->IsDashing());
    bGood &= TestTrue(TEXT("It spent the wave's cut: the next push keeps it all"), FAccess::HeavyCarries(*F.Driver, Id) == 1
        && FAccess::DisplacementKeep(*F.Driver, Body, 1100) == 10000);
    // Dropping and taking the same emblem back is the same wave.
    Rush.Drop(Id, FVector::ZeroVector, 1200, Events);
    bGood &= TestEqual(TEXT("Not carrying, nothing is cut"), FAccess::DisplacementKeep(*F.Driver, Body, 1200), int64(10000));
    const uint64 FirstWave = Rush.GetEmblems().IsEmpty() ? 0 : Rush.GetEmblems()[0].Serial;
    FLDTurfBodySample Sample;
    Sample.Contender = Id; Sample.Life = Holder.Victim.Life; Sample.bAlive = true;
    TArray<FGuid> Reached;
    Rush.Step(1400, {Sample}, Events, Reached, Error);
    bGood &= TestTrue(TEXT("Taking the same emblem back stays in its wave"), Rush.IsCarrying(Id) && Rush.GetEmblems()[0].Serial == FirstWave
        && FAccess::DisplacementKeep(*F.Driver, Body, 1400) == 10000);
    // A new wave (the next emblem) brings the cut back.
    Rush.Drop(Id, FVector::ZeroVector, 1500, Events);
    Rush.Mint(Id, FVector::ZeroVector, 1700, Events);
    bGood &= TestEqual(TEXT("A new wave cuts its first push again"), FAccess::DisplacementKeep(*F.Driver, Body, 1700), int64(6500));
    // With other passive resistance the cut adds into 1 / (1 + sum) and the 58% floor still holds.
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_hulking_presence"), ELDCardTargetKind::Body}})) { return false; }
    SetTier(Body, ELDMilestoneStat::Physique, LDMilestones::TopTier);
    const int64 MaxHpBefore = Body.Resources.MaxHpP2;
    Body.Resources.MaxHpP2 = MaxHpBefore * 100;
    bGood &= TestEqual(TEXT("A huge 大块头 carrier still keeps 58%"), FAccess::DisplacementKeep(*F.Driver, Body, 1700), FloorBp);
    Body.Resources.MaxHpP2 = MaxHpBefore;
    // 8 秒不推进过热 reaches 掏兜 through the game mode.
    const uint64 Serial = FAccess::Rush(*F.Mode).FindCarried(Id)->Serial;
    FLDCarrierHeat& Heat = FAccess::Heat(*F.Mode, Serial);
    Heat.Track(Id, Serial, 1700);
    bGood &= TestFalse(TEXT("A cool carrier is not overheated"), FAccess::Overheated(*F.Mode, Id));
    Heat.bOverheated = true;
    bGood &= TestTrue(TEXT("An overheated carrier is told to 掏兜 (one stack knocks)"), FAccess::Overheated(*F.Mode, Id)
        && LDMilestones::PickpocketStacksToKnock(M, true) == 1);
    return bGood;
}

// Phase 2F 加速带: a pad speeds its body up for 2.5 s (a carrier +25%, anyone else +10%) and lets a carrier ignore the next
// slow another body lands meanwhile; the second slow lands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatFinalBoostTest, "Lockdown.Rules.Combat.FinalBoost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatFinalBoostTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoChaseParameters& C = F.Catalog->Get().Parameters.Chase;
    const FLDCombatBodyRef Carrier = F.AddBody(), Chaser = F.AddBody(), Slower = F.AddBody();
    if (!InstallCards(*this, F, Carrier, 1, {}) || !InstallCards(*this, F, Chaser, 1, {})) { return false; }
    const auto Speed = [&F](const FLDCombatBodyRef& Ref)
    {
        const FLDDemoRational& V = F.Body(Ref).AttributeProjection.Final.MoveSpeedCmPerSec;
        return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : 0.;
    };
    const double Base = Speed(Carrier);
    FString Error;
    bool bGood = TestTrue(TEXT("The carrier's pad lands: ") + Error,
        FAccess::Boost(*F.Driver, F.Body(Carrier), F.Actor(Carrier), C.BoostCarrierSpeedBp, C.BoostCarrierMs, C.BoostSlowWards, 1000, Error));
    bGood &= TestTrue(TEXT("and the chaser's: ") + Error,
        FAccess::Boost(*F.Driver, F.Body(Chaser), F.Actor(Chaser), C.BoostChaserSpeedBp, C.BoostMs, 0, 1000, Error));
    // Move speed is base x (1 + every bonus ratio): the pad adds its ratio of the unit's base speed to whatever he runs.
    const FLDDemoRational& Unit = F.Catalog->Get().Parameters.MoveSpeedCmPerSec.Base;
    const double UnitCm = Unit.Denominator > 0 ? double(Unit.Numerator) / double(Unit.Denominator) : 0.;
    bGood &= TestTrue(FString::Printf(TEXT("A carrier runs +35%%, a chaser +10%% of the base (base %.1f, was %.1f, carrier %.1f, chaser %.1f)"),
        UnitCm, Base, Speed(Carrier), Speed(Chaser)), UnitCm > 0. && FMath::IsNearlyEqual(Speed(Carrier) - Base, UnitCm * .35, 1.)
        && FMath::IsNearlyEqual(Speed(Chaser) - Base, UnitCm * .1, 1.));
    const FLDCombatTimedBonus* Bonus = F.Body(Carrier).TimedBonuses.FindByPredicate([](const FLDCombatTimedBonus& Row)
        { return Row.SourceDefinition == FName(TEXT("final_boost")); });
    bGood &= TestTrue(TEXT("for 4.0 s (Review1-B)"), Bonus && C.BoostCarrierMs == 4000 && Bonus->ExpiresAtMs == 1000 + C.BoostCarrierMs);
    FLDControlApplication App;
    App.Kind = ELDControlKind::Slow;
    App.EffectId = FGuid::NewGuid();
    App.SourceEntity = App.CreditOwner = Slower.Victim.EntityId;
    App.SourceBody = Slower;
    App.DurationMs = 1000;
    App.RatioBp = 3000;
    bool bApplied = true;
    bGood &= TestTrue(TEXT("The carrier's ward turns the first slow away: ") + Error,
        F.Driver->CommitControl(F.Body(Carrier), App, 1500, bApplied, Error) && !bApplied && F.Body(Carrier).BoostSlowWards == 0);
    App.EffectId = FGuid::NewGuid();
    bGood &= TestTrue(TEXT("The second slow lands"), F.Driver->CommitControl(F.Body(Carrier), App, 1600, bApplied, Error) && bApplied);
    App.EffectId = FGuid::NewGuid();
    bGood &= TestTrue(TEXT("A chaser's pad wards nothing"), F.Driver->CommitControl(F.Body(Chaser), App, 1600, bApplied, Error) && bApplied);
    return bGood;
}

// Phase 2E 千斤重锤: no certain crit; attack speed past the card's threshold grows the third punch's damage and push (+0.3% per 1%
// over, at most +100%), and a third punch pinned on a wall stuns 0.6 s (the 2C upgrade hook) instead of only pinning.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatHeavyMalletReworkTest, "Lockdown.Rules.Combat.HeavyMalletRework",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatHeavyMalletReworkTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    using LDCombatSourceRules::MalletBonusBp;
    bool bGood = TestTrue(TEXT("Twice the threshold: +100% over it is +30%; the cap holds; below it nothing; 手比脑快 keeps its share"),
        MalletBonusBp(2.4, 1.2, 30, 10000, 10000) == 3000 && MalletBonusBp(100., 1.2, 30, 10000, 10000) == 10000
        && MalletBonusBp(1.1, 1.2, 30, 10000, 10000) == 0 && MalletBonusBp(2.4, 1.2, 30, 10000, 2500) == 750);
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoCardDefinition* Card = F.Catalog->Get().Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Id == TEXT("card_heavy_mallet"); });
    const FLDDemoEffectDefinition* Row = Card ? Card->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::HeavyMallet; }) : nullptr;
    bGood &= TestTrue(TEXT("The card's data: +0.3% per 1%, at most +100%, a 0.6 s wall stun"), Row && Row->RatioBp == 30
        && Row->MultiplierBp == 10000 && Row->ExtraDurationMs == 600);
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(Target, 150, 0);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_heavy_mallet"), ELDCardTargetKind::Body}, {TEXT("card_third_shove"), ELDCardTargetKind::Body}}))
    { return false; }
    FLDBodyCombatState& Body = F.Body(Holder);
    const auto Land = [&](uint8 Step, FLDCombatHit& Out)
    {
        Out = FFixture::Hit(Holder, Target, 1000);
        Out.Source.Kind = ELDCombatSourceKind::Basic;
        Out.HitClass = ELDCombatHitClass::BasicPrimary;
        Out.ComboStep = Step;
        TArray<FLDCombatHit> Extra;
        FString Error;
        return TestTrue(TEXT("The punch lands its cards: ") + Error, FAccess::OnBasicLanded(*F.Driver, Body, Out, Extra, Error));
    };
    FLDCombatHit First, Third;
    if (!Land(1, First) || !Land(3, Third)) { return false; }
    bGood &= TestTrue(TEXT("The third punch is no certain crit and carries the 0.6 s wall upgrade; the first carries none"),
        !Third.bCritical && Third.KnockbackWallStunMs == 600 && First.KnockbackWallStunMs == 0 && Third.KnockbackCm > 0.);
    bGood &= TestEqual(TEXT("A pinned third punch stuns 0.6 s (2C WallImpactOutcome)"),
        LDCombatSourceRules::WallImpactOutcome(F.Catalog->Get().Parameters.Grammar, 120., Third.KnockbackWallStunMs).StunMs, int64(600));
    // Push the uncapped attack speed past the threshold: the third punch's push grows by the same bonus as its damage.
    const double Plain = Third.KnockbackCm;
    FLDAttributeContributions* Speed = Body.AttributeProjection.Contributions.FindByPredicate([](const FLDAttributeContributions& Item)
        { return Item.Attribute == ELDProjectedAttribute::AttackSpeed; });
    if (!TestNotNull(TEXT("The attack speed row"), Speed)) { return false; }
    Speed->Temporary.AdditiveRatio = {5, 1};
    int64 BonusBp = 0, StunMs = 0;
    FName Key;
    FString Error;
    if (!TestTrue(TEXT("The mallet's terms read: ") + Error, FAccess::MalletThirdTerms(*F.Driver, Body.AttributeProjection, BonusBp, StunMs, Key, Error)))
    { return false; }
    bGood &= TestTrue(FString::Printf(TEXT("Overflowing attack speed converts, inside the cap (%lld bp)"), BonusBp), BonusBp > 0 && BonusBp <= 10000
        && StunMs == 600 && Key == FName(TEXT("card_heavy_mallet")));
    if (!Land(3, Third)) { return false; }
    bGood &= TestTrue(TEXT("The third punch's push grows by the bonus"), FMath::IsNearlyEqual(Third.KnockbackCm, Plain * (1. + double(BonusBp) / 10000.), .01));
    return bGood;
}

// Phase 2E 同名双卡: a second copy of a card no completed recipe asks for adds 65% of its numbers (its cost stays whole); a
// recipe's own copies stay whole; a skill holding such a pair takes its 二阶形态 look (Evolved mark, gold accent) and the
// first evolved release of each skill in a match plays the step-up rite once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatDuplicateCopiesTest, "Lockdown.Rules.Combat.DuplicateCopies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatDuplicateCopiesTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoContentDefinitions& Content = F.Catalog->Get();
    bool bGood = TestEqual(TEXT("CARDS.DuplicateCopyShare is 65%"), Content.Parameters.Cards.DuplicateCopyShareBp, int64(6500));
    bGood &= TestTrue(TEXT("The first copy and a recipe's copies are whole; a further one 65%"),
        LDSkillCraft::CopyShareBp(0, 0, 6500) == 10000 && LDSkillCraft::CopyShareBp(1, 0, 6500) == 6500
        && LDSkillCraft::CopyShareBp(1, 2, 6500) == 10000 && LDSkillCraft::CopyShareBp(2, 2, 6500) == 6500);
    const auto Compile = [&](const TCHAR* Host, TArray<const TCHAR*> Cards, FLDCombatActiveTerms& Terms)
    {
        FString Error;
        return ActiveTerms(*this, F, Host, Terms) && TestTrue(FString(Host) + TEXT(" compiles: ") + Error,
            FAccess::Compile(*F.Driver, SkillCards(Host, Cards), SourceOf(ELDCombatSourceKind::Learned, Host), Terms, Error));
    };
    const auto Damage = [](const FLDCombatActiveTerms& Terms)
    {
        const FLDDemoEffectDefinition* Row = FindEffect(Terms.Values, ELDDemoEffectOp::Damage);
        return Row ? Row->BaseP2 : int64(-1);
    };
    const auto Push = [](const FLDCombatActiveTerms& Terms)
    {
        const FLDDemoEffectDefinition* Row = FindEffect(Terms.Values, ELDDemoEffectOp::Knockback);
        return Row && Row->DistanceCm.Denominator > 0 ? double(Row->DistanceCm.Numerator) / double(Row->DistanceCm.Denominator) : -1.;
    };
    // A locked Q: 重击 x2 on a flight would be the 炮弹 recipe (whole copies).
    const TCHAR* const Host = TEXT("craft_q_targeted");
    FLDCombatActiveTerms None, One, Two;
    if (!Compile(Host, {}, None) || !Compile(Host, {TEXT("build_heavy")}, One) || !Compile(Host, {TEXT("build_heavy"), TEXT("build_heavy")}, Two))
    { return false; }
    const int64 FirstAdds = Damage(One) - Damage(None), SecondAdds = Damage(Two) - Damage(One);
    bGood &= TestTrue(FString::Printf(TEXT("重击 x2: the second copy adds 65%% of the first's damage (%lld vs %lld)"), SecondAdds, FirstAdds),
        FirstAdds > 0 && FMath::Abs(SecondAdds * 10000 - FirstAdds * 6500) <= 10000);
    bGood &= TestTrue(FString::Printf(TEXT("and 65%% of its push (%.1f cm)"), Push(Two)), FMath::IsNearlyEqual(Push(Two), Push(One) * 1.65, .01));
    bGood &= TestTrue(TEXT("Its cost stays whole"), Two.Values.MomentumCostP2 - One.Values.MomentumCostP2 == One.Values.MomentumCostP2 - None.Values.MomentumCostP2);
    // 吸血 x2 is the 吸血鬼 recipe: both copies whole.
    FLDCombatActiveTerms Leech, Leeches;
    if (!Compile(Host, {TEXT("build_leech")}, Leech) || !Compile(Host, {TEXT("build_leech"), TEXT("build_leech")}, Leeches)) { return false; }
    bGood &= TestEqual(TEXT("A recipe's own copies stay whole"), Damage(Leeches) - Damage(Leech), Damage(Leech) - Damage(None));
    // A body card's second copy: 千斤重锤's conversion at 65%.
    const FLDCombatBodyRef Holder = F.AddBody();
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_heavy_mallet"), ELDCardTargetKind::Body}, {TEXT("card_heavy_mallet"), ELDCardTargetKind::Body}}))
    { return false; }
    TArray<FLDPassiveEffectRef> Mallets;
    FString Error;
    if (!TestTrue(TEXT("Collect: ") + Error, FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, ELDDemoEffectOp::HeavyMallet, Mallets, Error)))
    { return false; }
    bGood &= TestTrue(TEXT("A second body copy converts at 65% (30 bp -> 19 bp), its wall stun whole"), Mallets.Num() == 2
        && Mallets[0].Effect.RatioBp == 30 && Mallets[1].Effect.RatioBp == 19 && Mallets[1].Effect.ExtraDurationMs == 600);
    // Review1-A: the ops read by their own hooks take the copy share too. 助跑重击 x2: the second run-up adds 65% of its share
    // of the move speed and of its push cap, its window whole.
    TArray<FLDPassiveEffectRef> Scales;
    if (!TestTrue(TEXT("Collect: ") + Error, FAccess::Collect(*F.Driver, SkillCards(TEXT("craft_q_directional"),
        {TEXT("build_run_hit"), TEXT("build_run_hit")}), ELDDemoEffectOp::StatScale, Scales, Error))) { return false; }
    TArray<const FLDDemoEffectDefinition*> RunUps;
    for (const FLDPassiveEffectRef& Ref : Scales)
    {
        if (Ref.Key == FName(TEXT("build_run_hit")) && Ref.Effect.ScaleTerm == uint8(ELDSkillScaleTerm::KnockbackDistance)) { RunUps.Add(&Ref.Effect); }
    }
    bGood &= TestTrue(TEXT("助跑重击 x2: the second run-up is 65% (0.3 -> 0.195 of the move speed, 240 -> 156 cm), its window whole"),
        RunUps.Num() == 2 && RunUps[0]->RatioBp == 3000 && RunUps[1]->RatioBp == 1950 && SameRational(RunUps[0]->DistanceCm, 240)
        && SameRational(RunUps[1]->DistanceCm, 156) && RunUps[1]->DurationMs == RunUps[0]->DurationMs);
    // A self buff's ratio, stats and by-stat packages; its duration whole.
    FLDDemoEffectDefinition Buff;
    Buff.Opcode = uint16(ELDDemoEffectOp::SelfBuff);
    Buff.DurationMs = 3000;
    Buff.RatioBp = 2000;
    FLDDemoStatBonus Attack, Armour;
    Attack.Stat = ELDDemoBonusStat::ADFlat;
    Attack.Amount = 1000;
    Armour.Stat = ELDDemoBonusStat::ResistFlat;
    Armour.Amount = 2000;
    Buff.Stats = {Attack};
    FLDDemoStatPackage& Package = Buff.ByStat.AddDefaulted_GetRef();
    Package.Stats = {Armour};
    Package.ReceiveBp = 3000;
    LDEffectOps::ScaleCopy(Buff, 6500);
    bGood &= TestTrue(TEXT("A second self_buff copy lends 65% of its numbers for as long"), Buff.DurationMs == 3000 && Buff.RatioBp == 1300
        && Buff.Stats[0].Amount == 650 && Buff.ByStat[0].Stats[0].Amount == 1300 && Buff.ByStat[0].ReceiveBp == 1950);
    // 连珠炮 x2: no extra shot, the second copy's follow-up share at 65% (25% + 16.25%).
    FLDCombatActiveTerms Barrage, Barrages;
    if (!Compile(TEXT("craft_q_directional"), {TEXT("build_rapid_fire")}, Barrage)
        || !Compile(TEXT("craft_q_directional"), {TEXT("build_rapid_fire"), TEXT("build_rapid_fire")}, Barrages)) { return false; }
    bGood &= TestTrue(TEXT("连珠炮 x2: the same shots and window, each follow-up 25% + 65% x 25%"), Barrage.BarrageScaleBp == 2500
        && Barrages.BarrageScaleBp == 4125 && Barrages.BarrageShots == Barrage.BarrageShots && Barrages.BarrageWindowMs == Barrage.BarrageWindowMs
        && Barrages.BarrageBreakBp == Barrage.BarrageBreakBp);

    // 二阶形态.
    const FName Heavy(TEXT("build_heavy")), LeechCard(TEXT("build_leech"));
    const FLDDemoRecipeDefinition* Vampire = Content.Recipes.FindByPredicate([](const FLDDemoRecipeDefinition& Row) { return Row.Id == TEXT("recipe_vampire"); });
    bGood &= TestTrue(TEXT("A non-recipe pair evolves; a recipe's own pair does not, a third copy past it does"),
        LDSkillCraft::HasEvolvedPair({Heavy, Heavy}, nullptr) && !LDSkillCraft::HasEvolvedPair({Heavy}, nullptr)
        && Vampire && !LDSkillCraft::HasEvolvedPair({LeechCard, LeechCard}, Vampire)
        && LDSkillCraft::HasEvolvedPair({LeechCard, LeechCard, LeechCard}, Vampire));
    bGood &= TestTrue(TEXT("The skill read over a build"), LDSkillCraft::SkillEvolved(SkillCards(Host, {TEXT("build_heavy"), TEXT("build_heavy")}),
        FName(Host), Content, ELDDemoTargetMode::Unit)
        && !LDSkillCraft::SkillEvolved(SkillCards(Host, {TEXT("build_leech"), TEXT("build_leech")}), FName(Host), Content, ELDDemoTargetMode::Unit)
        && !LDSkillCraft::SkillEvolved(SkillCards(TEXT("craft_q_directional"), {TEXT("build_heavy"), TEXT("build_heavy")}),
            FName(TEXT("craft_q_directional")), Content, ELDDemoTargetMode::DirectionProjectile));
    const LDCastLook::FThreatTerms Threat = LDCastLook::ThreatTermsOf(Content.Parameters, 1, 0, 0, 0);
    const FLDObservedCastView Plain = LDCastLook::Compose(One.Target, One.Values, 10000, {}, Threat);
    const FLDObservedCastView Evolved = LDCastLook::Compose(Two.Target, Two.Values, 10000, {}, Threat, {}, false, false, true);
    bGood &= TestTrue(TEXT("The evolved cast is marked and takes the gold accent"), !LDCastLook::Marks(Plain, LDCastLook::Evolved)
        && LDCastLook::Marks(Evolved, LDCastLook::Evolved) && LDHitVfx::CastLookOf(Evolved).Accent.Equals(LDHitVfx::EvolvedGold)
        && !LDHitVfx::CastLookOf(Plain).Accent.Equals(LDHitVfx::EvolvedGold));
    LDHitFeel::FEvolveRite Rite;
    const FName Skill(Host);
    bGood &= TestTrue(TEXT("The step-up rite: primed by the match, once per skill on its first evolved release"),
        !LDHitFeel::AdvanceEvolveRite(Rite, 3, 100, Skill, true) && !LDHitFeel::AdvanceEvolveRite(Rite, 3, 200, Skill, false)
        && LDHitFeel::AdvanceEvolveRite(Rite, 3, 300, Skill, true) && !LDHitFeel::AdvanceEvolveRite(Rite, 3, 400, Skill, true)
        && LDHitFeel::AdvanceEvolveRite(Rite, 3, 500, FName(TEXT("craft_w_ground")), true)
        && !LDHitFeel::AdvanceEvolveRite(Rite, 4, 600, Skill, true) && LDHitFeel::AdvanceEvolveRite(Rite, 4, 700, Skill, true));
    return bGood;
}

// Phase 2E: ten two-card recipes join the twenty (the recipe cards grow from 16 to 34+, none of the 14 cards the next subtask
// reworks among the new ones); each is matched on a host its delivery fits and adds its row there.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftNewRecipesTest, "Lockdown.Rules.SkillCraft.NewRecipes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillCraftNewRecipesTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoContentDefinitions& Content = F.Catalog->Get();
    TSet<FName> Members;
    for (const FLDDemoRecipeDefinition& Recipe : Content.Recipes) { for (const FLDDemoRecipeCard& Row : Recipe.Cards) { Members.Add(Row.Card); } }
    bool bGood = TestTrue(FString::Printf(TEXT("44 recipes over %d cards (34 or more)"), Members.Num()), Content.Recipes.Num() == 44 && Members.Num() >= 34);
    struct FCase { const TCHAR* Recipe; const TCHAR* Host; const TCHAR* A; const TCHAR* B; ELDDemoEffectOp Op; bool bModifier; };
    const FCase Cases[] = {
        {TEXT("recipe_inferno"), TEXT("craft_w_ground"), TEXT("build_blaze"), TEXT("build_no_loitering"), ELDDemoEffectOp::ZoneBurn, false},
        {TEXT("recipe_steam"), TEXT("craft_q_ground"), TEXT("build_wave"), TEXT("build_long_soak"), ELDDemoEffectOp::ZoneWet, false},
        {TEXT("recipe_meteor"), TEXT("craft_q_ground"), TEXT("build_leap"), TEXT("build_ice"), ELDDemoEffectOp::Knockback, false},
        {TEXT("recipe_switcheroo"), TEXT("craft_q_targeted"), TEXT("build_swap"), TEXT("build_vanish"), ELDDemoEffectOp::Stun, false},
        {TEXT("recipe_pickpocket"), TEXT("craft_q_targeted"), TEXT("build_drain"), TEXT("build_leash"), ELDDemoEffectOp::LeashHaste, true},
        {TEXT("recipe_live_skewer"), TEXT("craft_q_directional"), TEXT("build_skewer"), TEXT("build_contagion"), ELDDemoEffectOp::Electrify, false},
        {TEXT("recipe_blood_bull"), TEXT("craft_q_directional"), TEXT("build_blood_money"), TEXT("build_let_fly"), ELDDemoEffectOp::ProjectilePierce, false},
        {TEXT("recipe_fire_and_water"), TEXT("craft_q_directional"), TEXT("build_pass_it_on"), TEXT("build_louder_blast"), ELDDemoEffectOp::ReactionMomentum, true},
        {TEXT("recipe_spring"), TEXT("craft_q_self"), TEXT("build_share"), TEXT("build_shield_strike"), ELDDemoEffectOp::DispelSlow, false},
        {TEXT("recipe_bulwark"), TEXT("craft_q_self"), TEXT("build_escort"), TEXT("build_stance"), ELDDemoEffectOp::Shield, false},
    };
    const TSet<FName> Reworked{FName(TEXT("build_rapid_fire")), FName(TEXT("build_hot_hand")), FName(TEXT("build_flop")), FName(TEXT("build_hit_back")),
        FName(TEXT("build_iron_head")), FName(TEXT("build_refresh")), FName(TEXT("build_tonnage")), FName(TEXT("build_mend")), FName(TEXT("build_guard")),
        FName(TEXT("card_punch_heal")), FName(TEXT("card_crowd_hit")), FName(TEXT("build_quick_brain")), FName(TEXT("build_juggle")),
        FName(TEXT("card_kill_streak")), FName(TEXT("card_muscle_memory")), FName(TEXT("card_practice"))};
    for (const FCase& Case : Cases)
    {
        bGood &= TestTrue(FString(Case.Recipe) + TEXT(" names none of the cards the next subtask reworks"),
            !Reworked.Contains(FName(Case.A)) && !Reworked.Contains(FName(Case.B)));
        const FLDDemoAbilityDefinition* Ability = Content.Abilities.FindByPredicate([&Case](const FLDDemoAbilityDefinition& Row) { return Row.Id == Case.Host; });
        if (!TestNotNull(FString(Case.Host) + TEXT(" exists"), Ability)) { return false; }
        const FLDDemoRecipeDefinition* Matched = LDSkillCraft::MatchRecipe(Content.Recipes, Ability->Target.Mode, {FName(Case.A), FName(Case.B)});
        bGood &= TestTrue(FString(Case.Recipe) + TEXT(" is recognised on ") + Case.Host, Matched && Matched->Id == Case.Recipe);
        const FLDAttributeProjection Projection = SkillCards(Case.Host, {Case.A, Case.B});
        FString Error;
        if (Case.bModifier)
        {
            TArray<FLDPassiveEffectRef> Rows;
            bGood &= TestTrue(FString(Case.Recipe) + TEXT(" adds its modifier: ") + Error, FAccess::Collect(*F.Driver, Projection, Case.Op, Rows, Error)
                && Rows.ContainsByPredicate([&Case](const FLDPassiveEffectRef& Ref) { return Ref.Key == FName(Case.Recipe) && Ref.Active == FName(Case.Host); }));
            continue;
        }
        FLDCombatActiveTerms Terms;
        if (!ActiveTerms(*this, F, Case.Host, Terms)) { return false; }
        bGood &= TestTrue(FString(Case.Recipe) + TEXT(" compiles: ") + Error,
            FAccess::Compile(*F.Driver, Projection, SourceOf(ELDCombatSourceKind::Learned, Case.Host), Terms, Error));
        bGood &= TestNotNull(FString(Case.Recipe) + TEXT(" adds its row"), FindEffect(Terms.Values, Case.Op));
    }
    return bGood;
}

// ---------------------------------------------------------------- Phase 2E 首批 14 张动作化重做 (LDCombatCards2E.cpp)

// The pure rules: each carrier's sweet spot, the crowd surge, the health lead, the haste-to-cut line, the fresh refund, the
// barrage count, the growth stake and what a stance answers.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2ERulesTest, "Lockdown.Rules.Combat.Cards2E.Rules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2ERulesTest::RunTest(const FString&)
{
    using namespace LDCombatSourceRules;
    using EMode = ELDDemoTargetMode;
    struct FSweet { EMode Mode; int64 Measure; bool bBehind; bool bCrit; const TCHAR* What; };
    const FSweet Sweets[] = {
        {EMode::DirectionProjectile, 6500, false, true, TEXT("a flight at 65% of its range")},
        {EMode::DirectionProjectile, 6499, false, false, TEXT("a flight short of 65%")},
        {EMode::GroundPoint, 4000, false, true, TEXT("a blast inside the 40% bullseye")},
        {EMode::GroundPoint, 4001, false, false, TEXT("a blast outside the bullseye")},
        {EMode::Self, 7000, false, true, TEXT("a self area's outer ring from 70%")},
        {EMode::Self, 6999, false, false, TEXT("a self area inside the ring")},
        {EMode::Unit, 0, true, true, TEXT("a locked hit on the back")},
        {EMode::Unit, 0, false, false, TEXT("a locked hit from the front")},
    };
    bool bGood = true;
    for (const FSweet& Case : Sweets)
    {
        bGood &= TestEqual(Case.What, InSweetSpot(Case.Mode, Case.Measure, Case.bBehind, 6500, 4000, 7000), Case.bCrit);
    }
    bGood &= TestTrue(TEXT("Crowd: one contender nothing, +20% per extra, capped at +60%"), CrowdSurgeBp(1, 2000, 6000) == 0
        && CrowdSurgeBp(2, 2000, 6000) == 2000 && CrowdSurgeBp(4, 2000, 6000) == 6000 && CrowdSurgeBp(6, 2000, 6000) == 6000);
    bGood &= TestTrue(TEXT("Health lead: a higher share leads, an equal one does not"), HealthShareLeads(90, 100, 50, 100)
        && !HealthShareLeads(500, 1000, 50, 100) && HealthShareLeads(800, 1000, 100, 200) && !HealthShareLeads(1, 0, 1, 1));
    bGood &= TestTrue(TEXT("Quick wit: 50% at no haste, 75% at the haste cap, linear between"), QuickWitBp(5000, 7500, 0, 40000) == 5000
        && QuickWitBp(5000, 7500, 20000, 40000) == 6250 && QuickWitBp(5000, 7500, 40000, 40000) == 7500 && QuickWitBp(5000, 7500, 90000, 40000) == 7500);
    bGood &= TestTrue(TEXT("Refresh: 85% only on a fresh contender with the slot's window open"), RefreshShareBp(true, true, 4000, 8500) == 8500
        && RefreshShareBp(true, false, 4000, 8500) == 4000 && RefreshShareBp(false, true, 4000, 8500) == 4000);
    bGood &= TestTrue(TEXT("Barrage: 3 shots, 4 from 1.2 attacks per second"), BarrageShots(3, 4, 1.19, 1.2) == 3 && BarrageShots(3, 4, 1.2, 1.2) == 4);
    bGood &= TestTrue(TEXT("Growth: each event 35% faster"), GrowthStepC(100, 3500) == 135 && GrowthStepC(50, 3500) == 67);
    bGood &= TestTrue(TEXT("Growth: a death loses 35% of the layers, never below half the peak"), GrowthAfterDeathC(1000, 1000, 3500, 5000) == 650
        && GrowthAfterDeathC(650, 1000, 3500, 5000) == 500 && GrowthAfterDeathC(500, 1000, 3500, 5000) == 500 && GrowthAfterDeathC(0, 1000, 3500, 5000) == 0);
    FLDCombatHit Punch;
    Punch.SourceBody.Victim.Kind = ELDVictimKind::Contender;
    Punch.HitClass = ELDCombatHitClass::BasicPrimary;
    Punch.ComboStep = 3;
    FLDCombatHit Derived = Punch, Second = Punch, Monster = Punch, Extra = Punch, Dash = Punch;
    Derived.bDerived = true;
    Second.ComboStep = 2;
    Monster.SourceBody.Victim.Kind = ELDVictimKind::CampMember;
    Extra.bExtraStrike = true;
    Dash.HitClass = ELDCombatHitClass::Ability;
    Dash.ComboStep = 0;
    Dash.bDashContactHit = true;
    bGood &= TestTrue(TEXT("A stance answers a contender's own third punch and dash, never a derived, extra, earlier or monster punch"),
        StanceAnswerOf(Punch) == EStanceAnswer::Punch && StanceAnswerOf(Dash) == EStanceAnswer::Dash
        && StanceAnswerOf(Derived) == EStanceAnswer::None && StanceAnswerOf(Second) == EStanceAnswer::None
        && StanceAnswerOf(Monster) == EStanceAnswer::None && StanceAnswerOf(Extra) == EStanceAnswer::None);
    return bGood;
}

// 碰瓷 / 打回去 街头当身: another contender's third punch is void, its combo starts over and it is slowed 30% for 0.6 s; a derived
// punch lands; flop still stuns a skill's attacker; the reflect stance answers punches and dashes through its whole window.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EStanceTest, "Lockdown.Rules.Combat.Cards2E.StanceCounter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EStanceTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Attacker = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    F.Place(Holder, 0, 0);
    F.Place(Attacker, 150, 0);
    F.Place(Camp, 0, 150);
    F.Now(1000);
    FLDBodyCombatState& Body = F.Body(Holder);
    FLDBodyCombatState& Puncher = F.Body(Attacker);
    const FLDDemoCardParameters& Cards = F.Catalog->Get().Parameters.Cards;
    bool bGood = TestTrue(TEXT("The counter slow is 30% for 0.6 s"), Cards.StanceCounterSlowBp == 3000 && Cards.StanceCounterSlowMs == 600);
    const auto PunchOf = [&](const FLDCombatBodyRef& From, uint8 Step)
    {
        FLDCombatHit Hit = FFixture::Hit(From, Holder, 5000);
        Hit.Source.Kind = ELDCombatSourceKind::Basic;
        Hit.Source.DefinitionId = NAME_None;
        Hit.HitClass = ELDCombatHitClass::BasicPrimary;
        Hit.ComboStep = Step;
        return Hit;
    };
    const auto SlowQueued = [&]()
    {
        return FAccess::PendingHits(*F.Driver).ContainsByPredicate([&](const FLDCombatHit& Row)
        { return Row.Target == Attacker && Row.SlowBp == 3000 && Row.SlowDurationMs == 600 && Row.StunDurationMs == 0; });
    };
    FString Error;
    // 碰瓷: a third punch.
    Body.FlopUntilMs = 3000;
    Body.FlopStunMs = 600;
    Body.FlopReachCm = 600;
    Puncher.ComboStep = 3;
    int64 Before = Body.Resources.HpP2;
    if (!TestTrue(TEXT("The punch resolves: ") + Error, F.Apply(PunchOf(Attacker, 3), Error))) { return false; }
    bGood &= TestTrue(TEXT("碰瓷 voids a third punch, spends the window, resets the combo and slows the puncher"),
        Body.Resources.HpP2 == Before && Body.FlopUntilMs == 0 && Puncher.ComboStep == 0 && SlowQueued());
    // The queued slow itself resolves on the puncher (it once lacked a hit class and faulted the authority, 2F-2 telemetry).
    if (const FLDCombatHit* Queued = FAccess::PendingHits(*F.Driver).FindByPredicate([&](const FLDCombatHit& Row)
        { return Row.Target == Attacker && Row.SlowBp == 3000; }))
    {
        const FLDCombatHit Slow = *Queued;
        FAccess::PendingHits(*F.Driver).Reset();
        bGood &= TestTrue(TEXT("The counter's slow resolves on the puncher: ") + Error, F.Apply(Slow, Error));
    }
    FAccess::PendingHits(*F.Driver).Reset();
    // A derived third punch and an earlier punch land through the window.
    Body.FlopUntilMs = 3000;
    FLDCombatHit Derived = PunchOf(Attacker, 3);
    Derived.bDerived = true;
    Before = Body.Resources.HpP2;
    if (!TestTrue(TEXT("The derived punch resolves: ") + Error, F.Apply(Derived, Error) && F.Apply(PunchOf(Attacker, 1), Error))) { return false; }
    bGood &= TestTrue(TEXT("A derived and a first punch both land and keep the window"), Body.Resources.HpP2 < Before && Body.FlopUntilMs == 3000);
    // A skill hit is answered as before: void and the stun on an attacker in reach.
    FLDCombatHit Skill = FFixture::Hit(Attacker, Holder, 5000);
    Skill.Source = SourceOf(ELDCombatSourceKind::Learned, CardHost);
    Skill.bDirectAbilityDamage = true;
    Before = Body.Resources.HpP2;
    if (!TestTrue(TEXT("The skill hit resolves: ") + Error, F.Apply(Skill, Error))) { return false; }
    bGood &= TestTrue(TEXT("碰瓷 still voids a skill and stuns its caster 0.6 s"), Body.Resources.HpP2 == Before
        && FAccess::PendingHits(*F.Driver).ContainsByPredicate([&](const FLDCombatHit& Row) { return Row.Target == Attacker && Row.StunDurationMs == 600; }));
    FAccess::PendingHits(*F.Driver).Reset();
    // 打回去: the reflect stance answers every third punch and dash in its window, never a monster's punch.
    Body.ReflectUntilMs = 3000;
    Before = Body.Resources.HpP2;
    FLDCombatHit Dash = FFixture::Hit(Attacker, Holder, 5000);
    Dash.Source = SourceOf(ELDCombatSourceKind::Innate, TEXT("dash"));
    Dash.bDashContactHit = true;
    if (!TestTrue(TEXT("The stance hits resolve: ") + Error, F.Apply(PunchOf(Attacker, 3), Error) && F.Apply(PunchOf(Attacker, 3), Error)
        && F.Apply(Dash, Error))) { return false; }
    bGood &= TestTrue(TEXT("打回去 blocks two third punches and a dash in one window"), Body.Resources.HpP2 == Before && Body.ReflectUntilMs == 3000
        && SlowQueued());
    if (!TestTrue(TEXT("The monster punch resolves: ") + Error, F.Apply(PunchOf(Camp, 3), Error))) { return false; }
    bGood &= TestTrue(TEXT("A monster's punch is no contender's: it lands"), Body.Resources.HpP2 < Before);
    return bGood;
}

// 再给我来一下 点名换人: 40% of the remaining cooldown, 85% on a contender without the holder's 4 s mark, at most once per slot per
// 4 s; a later hit of the release on a fresh contender tops a base return up; the slot's shortest reuse still holds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2ERefreshTest, "Lockdown.Rules.Combat.Cards2E.Refresh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2ERefreshTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), A = F.AddBody(), B = F.AddBody(), C = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_refresh"), ELDCardTargetKind::Skill, FName(CardHost)}})) { return false; }
    FLDBodyCombatState& Body = F.Body(Holder);
    TArray<FLDPassiveEffectRef> Refunds;
    FString Error;
    if (!TestTrue(TEXT("The card collects: ") + Error, FAccess::CardsOn(*F.Driver, Body, ELDDemoEffectOp::HitRefund,
        SourceOf(ELDCombatSourceKind::Learned, CardHost), Refunds, Error) && Refunds.Num() == 1)) { return false; }
    const FLDDemoEffectDefinition Row = Refunds[0].Effect;
    bool bGood = TestTrue(TEXT("The card's data: 40%, 60%, a 4 s mark and a 4 s window"), Row.RatioBp == 4000 && Row.SecondaryRatioBp == 6000
        && Row.DurationMs == 4000 && Row.IntervalMs == 4000);
    // One release at NowMs (cooldown 10 s left) striking Targets in order; returns the slot's ReadyAtMs after it.
    const auto Release = [&](int64 NowMs, TArray<FLDCombatBodyRef> Targets, int64 FloorMs = 0)
    {
        F.Now(NowMs);
        FLDCombatTrack& Track = TrackOf(F, Holder, CardHost, NowMs + 10000);
        Track.ReuseFloorAtMs = FloorMs;
        const TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
        Ledger->HitRefundBp = Row.RatioBp;
        Ledger->FreshRefundBp = Row.SecondaryRatioBp;
        Ledger->RefreshMarkMs = Row.DurationMs;
        Ledger->FreshWindowMs = Row.IntervalMs;
        for (const FLDCombatBodyRef& Target : Targets)
        {
            FLDCombatHit Hit = FFixture::Hit(Holder, Target, 100);
            Hit.Source = SourceOf(ELDCombatSourceKind::Learned, CardHost);
            Hit.CastLedger = Ledger;
            FAccess::RefundRelease(*F.Driver, Hit, Body, &F.Body(Target), NowMs);
        }
        return Track.ReadyAtMs;
    };
    const auto Marked = [&](const FLDCombatBodyRef& Target, int64 NowMs)
    {
        return F.Body(Target).RefreshMarks.ContainsByPredicate([&](const TPair<FGuid, int64>& Mark) { return Mark.Key == Holder.Victim.EntityId && Mark.Value > NowMs; });
    };
    bGood &= TestEqual(TEXT("A fresh contender returns 60%"), Release(1000, {A}), int64(1000 + 4000));
    bGood &= TestTrue(TEXT("It leaves the holder's mark under him for 4 s"), Marked(A, 4999) && !Marked(A, 5000));
    bGood &= TestEqual(TEXT("The marked contender returns 40%"), Release(2000, {A}), int64(2000 + 6000));
    bGood &= TestEqual(TEXT("Another fresh contender inside the slot's 4 s returns 40%"), Release(3000, {B}), int64(3000 + 6000));
    bGood &= TestEqual(TEXT("A monster returns 40%"), Release(3500, {Camp}), int64(3500 + 6000));
    bGood &= TestTrue(TEXT("No mark on the monster"), !Marked(Camp, 3500));
    bGood &= TestEqual(TEXT("Past the window and the mark, 60% again"), Release(7000, {A}), int64(7000 + 4000));
    // A release striking a marked contender first, then a fresh one: the base return is topped up to the fresh share.
    F.Body(C).RefreshMarks.Reset();
    F.Body(B).RefreshMarks.Reset();
    F.Body(C).RefreshMarks.Emplace(Holder.Victim.EntityId, 30000);
    // The 40% return lands first and the top-up to 60% takes the remaining share of what is left (whole ms, rounded up once).
    bGood &= TestEqual(TEXT("Marked then fresh in one release: 60% in all"), Release(12000, {C, B}), int64(12000 + 4001));
    // The shortest reuse (2A-2) bounds even the fresh return.
    F.Body(A).RefreshMarks.Reset();
    bGood &= TestEqual(TEXT("The fresh return stops at the slot's floor"), Release(20000, {A}, 25400), int64(25400));
    return bGood;
}

// 回春: the release heals 35% at once and the rest 2.5 s later, unless a contender's direct hit lands first (a monster's
// hit or a tick does not break it); two copies keep one split.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EMendTest, "Lockdown.Rules.Combat.Cards2E.Mend",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EMendTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    bool bGood = true;
    FString Error;
    for (const int32 Copies : {1, 2})
    {
        TArray<const TCHAR*> Cards;
        for (int32 Index = 0; Index < Copies; ++Index) { Cards.Add(TEXT("build_mend")); }
        FLDCombatActiveTerms Terms;
        if (!ActiveTerms(*this, F, TEXT("craft_q_self"), Terms)
            || !TestTrue(TEXT("The mend compiles: ") + Error, FAccess::Compile(*F.Driver, SkillCards(TEXT("craft_q_self"), Cards),
                SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_self")), Terms, Error))) { return false; }
        const FLDDemoEffectDefinition* Heal = FindEffect(Terms.Values, ELDDemoEffectOp::Heal);
        bGood &= TestTrue(FString::Printf(TEXT("%d copies: 35%% first, a 2.5 s window"), Copies), Heal && Heal->RatioBp == 3500 && Heal->DurationMs == 2500);
    }
    const FLDCombatBodyRef Holder = F.AddBody(), Rival = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember), Calm = F.AddBody();
    F.Now(1000);
    FLDBodyCombatState& Body = F.Body(Holder);
    for (FLDBodyCombatState* Each : {&Body, &F.Body(Calm)})
    {
        Each->Resources.HpP2 = 50000;
        Each->MendRestP2 = 6500;
        Each->MendUntilMs = 3500;
        Each->MendSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_self"));
    }
    FLDCombatHit Bite = FFixture::Hit(Camp, Holder, 100);
    bGood &= TestEqual(TEXT("The pending rest wears the jade ring (MendAura)"), int32(ALDCombatDirector::CardAuraFlagsOf(Body, nullptr, 1000)),
        int32(LDObservation::MendAura));
    FLDCombatHit Tick = FFixture::Hit(Rival, Holder, 100);
    Tick.bPeriodic = true;
    if (!TestTrue(TEXT("The hits resolve: ") + Error, F.Apply(Bite, Error) && F.Apply(Tick, Error))) { return false; }
    bGood &= TestEqual(TEXT("A monster's hit and a tick leave the rest"), Body.MendRestP2, int64(6500));
    FLDCombatHit Punch = FFixture::Hit(Rival, Holder, 100);
    Punch.HitClass = ELDCombatHitClass::BasicPrimary;
    Punch.Source.Kind = ELDCombatSourceKind::Basic;
    if (!TestTrue(TEXT("The punch resolves: ") + Error, F.Apply(Punch, Error))) { return false; }
    bGood &= TestTrue(TEXT("A contender's direct hit breaks the rest"), Body.MendRestP2 == 0 && Body.MendUntilMs == 0);
    bGood &= TestEqual(TEXT("The broken rest's ring is gone at once"), int32(ALDCombatDirector::CardAuraFlagsOf(Body, nullptr, 1000)), 0);
    const int64 Waited = F.Body(Calm).Resources.HpP2;
    if (!TestTrue(TEXT("Mends settle: ") + Error, FAccess::SettleMends(*F.Driver, 3499, Error))) { return false; }
    bGood &= TestEqual(TEXT("Before the window ends nothing more"), F.Body(Calm).Resources.HpP2, Waited);
    if (!TestTrue(TEXT("Mends settle: ") + Error, FAccess::SettleMends(*F.Driver, 3500, Error))) { return false; }
    bGood &= TestTrue(TEXT("The unbroken rest heals at the window's end"), F.Body(Calm).Resources.HpP2 == Waited + 6500 && F.Body(Calm).MendRestP2 == 0);
    bGood &= TestEqual(TEXT("The broken rest never comes"), Body.MendRestP2, int64(0));
    return bGood;
}

// The recipe-only effects of the 2026-12-18 expansion (LDCombatRecipes.cpp), each on the real director.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRecipeEffectsTest, "Lockdown.Rules.Combat.RecipeEffects",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDRecipeEffectsTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    const FName Host(CardHost);
    bool bGood = true;
    FString Error;
    const auto SkillHit = [](const FLDCombatBodyRef& From, const FLDCombatBodyRef& To, const TCHAR* Active)
    {
        FLDCombatHit Hit = FFixture::Hit(From, To, 100);
        Hit.Source = SourceOf(ELDCombatSourceKind::Learned, Active);
        Hit.HitClass = ELDCombatHitClass::Ability;
        Hit.bDirectAbilityDamage = true;
        return Hit;
    };
    const auto LedgerOf = [](const FLDCombatBodyRef& Caster, const TCHAR* Active)
    {
        const TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
        Ledger->Caster = Caster;
        Ledger->Exit = SourceOf(ELDCombatSourceKind::Learned, Active);
        return Ledger;
    };

    // 扒手 leash_haste: a hit on the tied body cuts the other skills 0.4 s, once per 0.4 s; the tying skill and an untied body do not count.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Tied = F.AddBody(), Free = F.AddBody();
        F.Place(Holder, 0, 0); F.Place(Tied, 150, 0); F.Place(Free, 0, 150);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_drain"), ELDCardTargetKind::Skill, Host}, {TEXT("build_leash"), ELDCardTargetKind::Skill, Host}})) { return false; }
        F.Now(1000);
        TrackOf(F, Holder, CardHost, 9000);
        TrackOf(F, Holder, TEXT("craft_w_ground"), 9000);
        FLDCombatTether& Tie = FAccess::Tethers(*F.Driver).AddDefaulted_GetRef();
        Tie.EffectId = FGuid::NewGuid(); Tie.Caster = Holder; Tie.Target = Tied; Tie.CastLedger = LedgerOf(Holder, CardHost);
        Tie.EndMs = 3500; Tie.NextPullMs = 3500; Tie.LengthCm = 450; Tie.BreakCm = 900;
        const auto Punch = [&](const FLDCombatBodyRef& To)
        {
            FLDCombatHit Hit = FFixture::Hit(Holder, To, 100);
            Hit.Source.Kind = ELDCombatSourceKind::Basic;
            Hit.Source.DefinitionId = NAME_None;
            Hit.HitClass = ELDCombatHitClass::BasicPrimary;
            return F.Apply(Hit, Error);
        };
        const auto Other = [&]() { return FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId).Tracks.FindByPredicate(
            [](const FLDCombatTrack& Row) { return Row.DefinitionId == TEXT("craft_w_ground"); })->ReadyAtMs; };
        const auto Own = [&]() { return FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId).Tracks.FindByPredicate(
            [&Host](const FLDCombatTrack& Row) { return Row.DefinitionId == Host; })->ReadyAtMs; };
        if (!TestTrue(TEXT("leash_haste: the punches land: ") + Error, Punch(Free))) { return false; }
        bGood &= TestEqual(TEXT("leash_haste: an untied body cuts nothing"), Other(), int64(9000));
        if (!TestTrue(TEXT("leash_haste: the punch lands: ") + Error, Punch(Tied))) { return false; }
        bGood &= TestTrue(TEXT("leash_haste: 0.4 s off the other skill, none off the leash's own"), Other() == 8600 && Own() == 9000);
        if (!TestTrue(TEXT("leash_haste: the punch lands: ") + Error, Punch(Tied))) { return false; }
        bGood &= TestEqual(TEXT("leash_haste: not again inside 0.4 s"), Other(), int64(8600));
        F.Now(1400);
        if (!TestTrue(TEXT("leash_haste: the punch lands: ") + Error, Punch(Tied))) { return false; }
        bGood &= TestEqual(TEXT("leash_haste: again after it"), Other(), int64(8200));
    }

    // 乒乓 catch_refund and 追身 juggle_refund: a quarter and a half of the host's remaining cooldown; the catch needs a struck
    // body, reach, and works once per release.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const TCHAR* Flight = TEXT("craft_q_directional");
        const FLDCombatBodyRef Holder = F.AddBody(), Chaser = F.AddBody();
        F.Place(Holder, 0, 0); F.Place(Chaser, 300, 0);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_boomerang"), ELDCardTargetKind::Skill, FName(Flight)}, {TEXT("build_bouncy"), ELDCardTargetKind::Skill, FName(Flight)}})
            || !InstallCards(*this, F, Chaser, 6, {{TEXT("build_on_my_way"), ELDCardTargetKind::Skill, Host}, {TEXT("build_juggle"), ELDCardTargetKind::Skill, Host}})) { return false; }
        F.Now(1000);
        FLDCombatTrack& Track = TrackOf(F, Holder, Flight, 9000);
        FLDCombatProjectile Back;
        Back.SourceBody = Holder;
        Back.bReturned = true;
        Back.Payload.CastLedger = LedgerOf(Holder, Flight);
        const FVector Foot = F.Foot(Holder);
        if (!TestTrue(TEXT("catch_refund: an empty flight resolves: ") + Error, FAccess::Catch(*F.Driver, Back, Foot, 1000, Error))) { return false; }
        bGood &= TestEqual(TEXT("catch_refund: a flight that struck nobody returns nothing"), Track.ReadyAtMs, int64(9000));
        Back.bStruckAny = true;
        if (!TestTrue(TEXT("catch_refund: a far landing resolves: ") + Error, FAccess::Catch(*F.Driver, Back, Foot + FVector(400, 0, 0), 1000, Error))) { return false; }
        bGood &= TestEqual(TEXT("catch_refund: out of reach nothing is caught"), Track.ReadyAtMs, int64(9000));
        if (!TestTrue(TEXT("catch_refund: the catch resolves: ") + Error, FAccess::Catch(*F.Driver, Back, Foot + FVector(100, 0, 0), 1000, Error))) { return false; }
        bGood &= TestEqual(TEXT("catch_refund: the catch returns a quarter"), Track.ReadyAtMs, int64(7000));
        if (!TestTrue(TEXT("catch_refund: the second catch resolves: ") + Error, FAccess::Catch(*F.Driver, Back, Foot, 1000, Error))) { return false; }
        bGood &= TestEqual(TEXT("catch_refund: once per release"), Track.ReadyAtMs, int64(7000));
        FLDCombatTrack& Lifted = TrackOf(F, Chaser, CardHost, 5000);
        if (!TestTrue(TEXT("juggle_refund resolves: ") + Error, FAccess::RefundJuggle(*F.Driver, F.Body(Chaser), Host, 1000, Error))) { return false; }
        bGood &= TestEqual(TEXT("juggle_refund: the follow-up returns half"), Lifted.ReadyAtMs, int64(3000));
    }

    // 讨债 tab_heal: a settled tab heals half of its recorded damage.
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Debtor = F.AddBody();
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_tab"), ELDCardTargetKind::Skill, Host}, {TEXT("build_desperado"), ELDCardTargetKind::Skill, Host}})) { return false; }
        F.Now(1000);
        FLDBodyCombatState& Body = F.Body(Holder);
        Body.Resources.MaxHpP2 = 100000;
        Body.Resources.HpP2 = 50000;
        FLDCombatHit Settle = SkillHit(Holder, Debtor, CardHost);
        Settle.RecordedDamageP2 = 8000;
        if (!TestTrue(TEXT("tab_heal resolves: ") + Error, FAccess::HealTab(*F.Driver, Settle, Error))) { return false; }
        bGood &= TestEqual(TEXT("tab_heal: half of the tab"), Body.Resources.HpP2, int64(54000));
    }

    // 假摔 stance_burst: the first voided blow pushes the bodies around off, the next one no more.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const TCHAR* Self = TEXT("craft_q_self");
        const FLDCombatBodyRef Holder = F.AddBody(), Attacker = F.AddBody(), Near = F.AddBody();
        F.Place(Holder, 0, 0); F.Place(Attacker, 600, 0); F.Place(Near, 0, 200);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_flop"), ELDCardTargetKind::Skill, FName(Self)}, {TEXT("build_hit_back"), ELDCardTargetKind::Skill, FName(Self)}})) { return false; }
        for (const FLDCombatBodyRef& Ref : {Holder, Attacker, Near})
        { if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Ref).ConfigureDemoMovement(*F.Catalog, Error))) { return false; } }
        F.Now(1000);
        FLDBodyCombatState& Body = F.Body(Holder);
        Body.FlopUntilMs = 2200;
        if (!TestTrue(TEXT("stance_burst arms: ") + Error, FAccess::ArmStance(*F.Driver, Body, SourceOf(ELDCombatSourceKind::Learned, Self), 1000, Error))) { return false; }
        bGood &= TestTrue(TEXT("stance_burst: armed for the stance's length"), Body.StanceBurst.IsSet() && Body.StanceBurstUntilMs == 2200);
        const auto* Move = CastChecked<ULDCharacterMovementComponent>(F.Actor(Near).GetCharacterMovement());
        bGood &= TestFalse(TEXT("stance_burst: the bystander stands still before"), Move->IsDashing());
        const int64 Before = Body.Resources.HpP2;
        if (!TestTrue(TEXT("stance_burst: the blow resolves: ") + Error, F.Apply(SkillHit(Attacker, Holder, CardHost), Error))) { return false; }
        bGood &= TestTrue(TEXT("stance_burst: the voided blow pushes the bystander and is spent"), Body.Resources.HpP2 == Before && Move->IsDashing()
            && !Body.StanceBurst.IsSet());
    }

    // 套娃 burst_again: the carrier takes the second burst 0.8 s later, once per release, and the authority wakes for it.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const TCHAR* Ground = TEXT("craft_q_ground");
        const FLDCombatBodyRef Holder = F.AddBody(), Carrier = F.AddBody(), Beside = F.AddBody(), Far = F.AddBody();
        F.Place(Holder, -600, 0); F.Place(Carrier, 0, 0); F.Place(Beside, 200, 0); F.Place(Far, 600, 0);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_gift"), ELDCardTargetKind::Skill, FName(Ground)}, {TEXT("build_unpack"), ELDCardTargetKind::Skill, FName(Ground)}})) { return false; }
        F.Now(1000);
        FLDCombatHit Payload = SkillHit(Holder, Carrier, Ground);
        const TSharedPtr<FLDCombatCastLedger> Ledger = LedgerOf(Holder, Ground);
        Ledger->SourcePayload = MakeShared<const FLDCombatHit>(Payload);
        Payload.CastLedger = Ledger;
        if (!TestTrue(TEXT("burst_again queues: ") + Error, FAccess::SecondBurst(*F.Driver, Payload, Carrier, Error)
            && FAccess::SecondBurst(*F.Driver, Payload, Beside, Error))) { return false; }
        bGood &= TestEqual(TEXT("burst_again: the authority stops at it"), FAccess::NextDueMs(*F.Driver, 1000), int64(1800));
        const auto Queued = [&](const FLDCombatBodyRef& To)
        { return FAccess::PendingHits(*F.Driver).ContainsByPredicate([&To](const FLDCombatHit& Hit) { return Hit.bDerived && Hit.Target == To; }); };
        F.Now(1799);
        if (!TestTrue(TEXT("Routes advance: ") + Error, FAccess::AdvanceRoutes(*F.Driver, 1799, Error))) { return false; }
        bGood &= TestFalse(TEXT("burst_again: not before its delay"), Queued(Carrier));
        F.Now(1800);
        if (!TestTrue(TEXT("Routes advance: ") + Error, FAccess::AdvanceRoutes(*F.Driver, 1800, Error))) { return false; }
        bGood &= TestTrue(TEXT("burst_again: the carrier and the body beside it, not the far one"), Queued(Carrier) && Queued(Beside) && !Queued(Far));
        bGood &= TestEqual(TEXT("burst_again: one burst per release"), FAccess::PendingHits(*F.Driver).Num(), 2);
    }

    // 连环叉 tether count: one release ties two bodies and no third; the next release replaces them; a plain tether ties one.
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), A = F.AddBody(), B = F.AddBody(), C = F.AddBody();
        F.Now(1000);
        for (const int32 Count : {2, 1})
        {
            const TSharedPtr<FLDCombatCastLedger> Ledger = LedgerOf(Holder, CardHost);
            const FGuid Effect = FGuid::NewGuid();
            for (const FLDCombatBodyRef& To : {A, A, B, C})
            {
                FLDCombatHit Hit = SkillHit(Holder, To, CardHost);
                Hit.EffectId = Effect;
                Hit.CastLedger = Ledger;
                Hit.TetherMs = 2500; Hit.TetherLengthCm = 450; Hit.TetherBreakCm = 900; Hit.TetherCount = Count;
                if (!TestTrue(TEXT("tether count: the hit resolves: ") + Error, F.Apply(Hit, Error))) { return false; }
            }
            const TArray<FLDCombatTether>& Ties = FAccess::Tethers(*F.Driver);
            bGood &= TestTrue(FString::Printf(TEXT("tether count: the release ties its first %d"), Count), Ties.Num() == Count && Ties[0].Target == A
                && (Count < 2 || Ties[1].Target == B) && Ledger->bTethered);
        }
    }

    // 连环叉: its flung body crashes into the one it passes through; another piercing push (撞城锤) still only passes.
    for (const int32 Count : {2, 1})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Flung = F.AddBody(), Stood = F.AddBody();
        F.Place(Holder, 0, -300); F.Place(Flung, 0, 0); F.Place(Stood, 100, 0);
        F.Now(1000);
        if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Flung).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
        FAccess::BindMotion(*F.Mode, Flung, F.Actor(Flung));
        FLDCombatHit Push = FFixture::Hit(Holder, Flung, 0);
        Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, CardHost);
        Push.KnockbackCm = 300; Push.KnockbackMs = 300;
        Push.KnockbackPierce = 1; Push.KnockbackPierceBp = 5000;
        Push.KnockbackBodyStunMs = 1000;
        Push.TetherCount = Count;
        FLDCombatKnockbackImpact Impact;
        Impact.Push = MakeShared<const FLDCombatHit>(Push);
        Impact.StartMs = 1000; Impact.EndMs = 1300; Impact.PushCm = 300;
        Impact.Direction = FVector::ForwardVector;
        if (!TestTrue(TEXT("The pass resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Flung), F.Actor(Flung), Impact, true,
            &F.Actor(Stood), 1000, Error))) { return false; }
        const int32 Stuns = int32(Algo::CountIf(FAccess::PendingHits(*F.Driver), [](const FLDCombatHit& Hit) { return Hit.StunDurationMs == 1000; }));
        bGood &= TestEqual(Count > 1 ? TEXT("连环叉 stuns both on the pass") : TEXT("Another piercing push stuns nobody on the pass"), Stuns, Count > 1 ? 2 : 0);
    }

    // Mechanics phase 0 (D3, D11): a wall rebound hands on what the push really had left along its curve (the block's own
    // remaining distance, not a linear share of its time), and that leg is not diminished, resisted or iced a second time.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Flung = F.AddBody();
        F.Place(Holder, 0, -300); F.Place(Flung, 0, 0);
        F.Now(1090);
        if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Flung).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
        FAccess::BindMotion(*F.Mode, Flung, F.Actor(Flung));
        FLDCombatHit Push = FFixture::Hit(Holder, Flung, 0);
        Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, CardHost);
        Push.KnockbackCm = 300; Push.KnockbackMs = 300;
        Push.KnockbackRebounds = 1; Push.KnockbackReboundBp = 8000;
        FLDCombatKnockbackImpact Impact;
        Impact.Push = MakeShared<const FLDCombatHit>(Push);
        Impact.StartMs = 1000; Impact.EndMs = 1300; Impact.PushCm = 300;
        Impact.Direction = FVector::ForwardVector;
        // 30% into its time the cubic push has 180 cm of its 300 left (a linear share would read 210).
        if (!TestTrue(TEXT("The rebound resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Flung), F.Actor(Flung), Impact, false,
            nullptr, 1090, Error, 180.))) { return false; }
        const TOptional<FLDCombatKnockbackImpact>& Leg = F.Body(Flung).PendingImpact;
        bGood &= TestTrue(TEXT("The rebound leg runs 80% of what was really left, once"), Leg.IsSet()
            && FMath::IsNearlyEqual(Leg->PushCm, 180. * .8, 1.));
    }

    // 滚远点 body_rebound: the holder's push takes 80% x 2 once; 冰上漂 ice_dash: 30% off on the holder's own ice only.
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody();
        F.Place(Holder, 0, 0); F.Place(Target, 400, 0);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_third_shove"), ELDCardTargetKind::Body}, {TEXT("card_head_down"), ELDCardTargetKind::Body},
            {TEXT("card_ice_trail"), ELDCardTargetKind::Body}, {TEXT("card_skate_blade"), ELDCardTargetKind::Body}})) { return false; }
        F.Now(1000);
        FLDCombatHit Push = FFixture::Hit(Holder, Target, 0);
        if (!TestTrue(TEXT("body_rebound resolves: ") + Error, FAccess::BodyRebound(*F.Driver, F.Body(Holder), F.Body(Target), Push, Error))) { return false; }
        bGood &= TestTrue(TEXT("body_rebound: 80%, twice"), Push.KnockbackReboundBp == 8000 && Push.KnockbackRebounds == 2 && Push.bBodyRebound);
        Push.KnockbackRebounds = 0;
        if (!TestTrue(TEXT("body_rebound resolves: ") + Error, FAccess::BodyRebound(*F.Driver, F.Body(Holder), F.Body(Target), Push, Error))) { return false; }
        bGood &= TestEqual(TEXT("body_rebound: a later leg takes no more"), Push.KnockbackRebounds, 0);
        // A punch's rebound legs open no new link of the displacement chain: the third shove in the window is the first to steady.
        if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Target).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
        FLDCombatHit Shove = FFixture::Hit(Holder, Target, 0);
        Shove.KnockbackSource.Kind = ELDCombatSourceKind::Basic;
        Shove.KnockbackCm = 100;
        Shove.KnockbackMs = 100;
        // Each push lands as its own control (a fresh effect, after the last one ended) inside one displacement window.
        int64 At = 1000;
        const auto Pushed = [&](bool bLeg)
        {
            At += 150;
            F.Now(At);
            Shove.HitId = FGuid::NewGuid();
            Shove.EffectId = FGuid::NewGuid();
            Shove.bReboundLeg = bLeg;
            return FAccess::Knockback(*F.Driver, F.Actor(Target), F.Body(Target), Shove, At, Error);
        };
        if (!TestTrue(TEXT("body_rebound: the push and its legs resolve: ") + Error, Pushed(false) && Pushed(true) && Pushed(true))) { return false; }
        bGood &= TestTrue(TEXT("body_rebound: a push and two rebounds are one link"), F.Body(Target).Displacement.Count == 1
            && F.Body(Target).Displacement.SteadyUntilMs <= At);
        if (!TestTrue(TEXT("body_rebound: two more pushes resolve: ") + Error, Pushed(false) && Pushed(false))) { return false; }
        bGood &= TestTrue(TEXT("body_rebound: the third real push steadies"), F.Body(Target).Displacement.SteadyUntilMs > At);
        const auto Cut = [&](int64& Out) { return FAccess::IceDashCut(*F.Driver, F.Body(Holder), Out, Error); };
        int64 Bp = -1;
        bGood &= TestTrue(TEXT("ice_dash: nothing off plain ground: ") + Error, Cut(Bp) && Bp == 0);
        if (!TestTrue(TEXT("ice_dash: another's ice spawns: ") + Error, FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Ice, ApplierOf(F, Target), F.Foot(Holder), 1000, Error))) { return false; }
        bGood &= TestTrue(TEXT("ice_dash: nothing on another's ice: ") + Error, Cut(Bp) && Bp == 0);
        FAccess::GroundStates(*F.Driver).Reset();
        if (!TestTrue(TEXT("ice_dash: own ice spawns: ") + Error, FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Ice, ApplierOf(F, Holder), F.Foot(Holder), 1000, Error))) { return false; }
        bGood &= TestTrue(TEXT("ice_dash: 30% on one's own: ") + Error, Cut(Bp) && Bp == 3000);
    }
    return bGood;
}

// 护身: an enemy contender breaking the shield pushes the bodies around its holder off; a shield that runs out unbroken
// returns 45% of its host's remaining cooldown; 铁壁 (two copies) still braces.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EGuardTest, "Lockdown.Rules.Combat.Cards2E.GuardRebound",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EGuardTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const TCHAR* Self = TEXT("craft_q_self");
    const FLDCombatBodyRef Holder = F.AddBody(), Breaker = F.AddBody(), Near = F.AddBody(), Lapsed = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(Breaker, 150, 0);
    F.Place(Near, 0, 200);
    F.Place(Lapsed, 600, 600);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_guard"), ELDCardTargetKind::Skill, FName(Self)}})
        || !InstallCards(*this, F, Lapsed, 6, {{TEXT("build_guard"), ELDCardTargetKind::Skill, FName(Self)}})) { return false; }
    F.Now(1000);
    FString Error;
    const FLDCombatSourceRef Host = SourceOf(ELDCombatSourceKind::Learned, Self);
    FLDBodyCombatState& Body = F.Body(Holder);
    if (!TestTrue(TEXT("The shield binds its rebound: ") + Error, FAccess::GrantShield(*F.Driver, Body, 1000, 1000, Error)
        && FAccess::BindGuardRebound(*F.Driver, Body, Host, Body.Shield->EffectId, Error))) { return false; }
    bool bGood = TestTrue(TEXT("200 cm, a 300 cm reach and 45%"), Body.Branch.ShieldBranches.ContainsByPredicate([](const FLDCombatBranchState::FShieldBranch& Row)
        { return Row.Rebound.IsSet() && Row.Rebound->RatioBp == 4500 && SameRational(Row.Rebound->DistanceCm, 200) && SameRational(Row.Rebound->RadiusCm, 300); }));
    for (const FLDCombatBodyRef& Ref : {Holder, Breaker, Near})
    { if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Ref).ConfigureDemoMovement(*F.Catalog, Error))) { return false; } }
    auto* NearMove = CastChecked<ULDCharacterMovementComponent>(F.Actor(Near).GetCharacterMovement());
    bGood &= TestFalse(TEXT("The bystander stands still before"), NearMove->IsDashing());
    if (!TestTrue(TEXT("The breaking hit resolves: ") + Error, F.Apply(FFixture::Hit(Breaker, Holder, 5000), Error))) { return false; }
    bGood &= TestTrue(TEXT("Breaking it pushes the bodies around off"), NearMove->IsDashing());
    // The lapse: a shield of 3 s that nobody breaks.
    FLDBodyCombatState& Quiet = F.Body(Lapsed);
    FLDCombatTrack& Track = TrackOf(F, Lapsed, Self, 11000);
    if (!TestTrue(TEXT("The quiet shield binds: ") + Error, FAccess::GrantShield(*F.Driver, Quiet, 1000, 1000, Error)
        && FAccess::BindGuardRebound(*F.Driver, Quiet, Host, Quiet.Shield->EffectId, Error))) { return false; }
    const int64 ExpiresAt = Quiet.Shield->ExpiresAtMs;
    F.Now(ExpiresAt);
    if (!TestTrue(TEXT("Branches advance: ") + Error, FAccess::AdvanceBranches(*F.Driver, ExpiresAt, Error))) { return false; }
    const int64 Left = 11000 - ExpiresAt;
    bGood &= TestEqual(TEXT("An unbroken lapse returns 45% of the cooldown left"), Track.ReadyAtMs, 11000 - (Left / 10000 * 4500 + Left % 10000 * 4500 / 10000));
    // 铁壁 (two guards) still compiles its brace.
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, Self, Terms)
        || !TestTrue(TEXT("铁壁 compiles: ") + Error, FAccess::Compile(*F.Driver, SkillCards(Self, {TEXT("build_guard"), TEXT("build_guard")}), Host, Terms, Error)))
    { return false; }
    bGood &= TestNotNull(TEXT("铁壁 keeps its displace_resist"), FindEffect(Terms.Values, ELDDemoEffectOp::DisplaceResist));
    return bGood;
}

// 揍人续命: only the third punch heals, 4.5% of the puncher's max HP on a contender, half on a monster; a crit heals the same.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EPunchHealTest, "Lockdown.Rules.Combat.Cards2E.PunchHeal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EPunchHealTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 40),
        Camp = F.AddBody(ELDVictimKind::CampMember, int64(1) << 40);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_punch_heal"), ELDCardTargetKind::Body}})) { return false; }
    F.Now(1000);
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MaxHpP2 = 100000;
    FString Error;
    bool bGood = true;
    struct FCase { uint8 Step; bool bCrit; bool bCamp; int64 Healed; const TCHAR* What; };
    const FCase Cases[] = {
        {3, false, false, 2500, TEXT("A third punch on a contender heals 2.5%")},
        {3, true, false, 2500, TEXT("A critical third punch heals the same")},
        {3, false, true, 1250, TEXT("On a monster half")},
        {1, false, false, 0, TEXT("A first punch heals nothing")},
        {2, false, false, 0, TEXT("A second punch heals nothing")},
    };
    for (const FCase& Case : Cases)
    {
        Body.Resources.HpP2 = 50000;
        FLDCombatHit Punch = FFixture::Hit(Holder, Case.bCamp ? Camp : Target, 1000);
        Punch.Source.Kind = ELDCombatSourceKind::Basic;
        Punch.HitClass = ELDCombatHitClass::BasicPrimary;
        Punch.ComboStep = Case.Step;
        Punch.bCritical = Case.bCrit;
        if (!TestTrue(TEXT("The punch snapshots and lands: ") + Error, FAccess::SnapshotOnHit(*F.Driver, Body, Punch, Error) && F.Apply(Punch, Error)))
        { return false; }
        bGood &= TestEqual(Case.What, Body.Resources.HpP2 - 50000, Case.Healed);
    }
    return bGood;
}

// The host-hit terms: 手感火热's sweet spot on its first struck body per carrier, 铁头功's head-on on a body in its windup,
// 吨位碾压's health lead, 一群人一起挨's surge per extra enemy contender and 脑子转得快's arming.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EHitTermsTest, "Lockdown.Rules.Combat.Cards2E.HitTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EHitTermsTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(), B = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    F.Place(Holder, 0, 0);
    F.Place(Target, 150, 0);
    F.Now(1000);
    FLDBodyCombatState& Body = F.Body(Holder);
    FLDBodyCombatState& Struck = F.Body(Target);
    FString Error;
    bool bGood = true;
    const auto HitOn = [&](const TCHAR* Host, const TSharedPtr<FLDCombatCastLedger>& Ledger, const FLDCombatBodyRef& To)
    {
        FLDCombatHit Hit = FFixture::Hit(Holder, To, 1000);
        Hit.Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        Hit.bDirectAbilityDamage = true;
        Hit.CastLedger = Ledger;
        const FLDDemoAbilityDefinition* Ability = nullptr;
        FString Lookup;
        if (F.Catalog->FindAbility(Host, Ability, Lookup) && Ability) { Hit.Delivery = uint8(Ability->Target.Mode) + 1; }
        return Hit;
    };
    const auto Terms = [&](FLDCombatHit& Hit)
    { return TestTrue(TEXT("The terms apply: ") + Error, FAccess::ActionCardTerms(*F.Driver, Hit, Struck, Body, 1000, Error)); };
    // 手感火热, per carrier.
    struct FSweet { const TCHAR* Host; double FlownCm; double FromCentreCm; double Yaw; bool bCrit; const TCHAR* What; };
    const FSweet Sweets[] = {
        {TEXT("craft_q_directional"), 700, 0, 0, true, TEXT("A flight at 70% of its range crits")},
        {TEXT("craft_q_directional"), 500, 0, 0, false, TEXT("A flight at 50% does not")},
        {TEXT("craft_q_ground"), 0, 60, 0, true, TEXT("A blast's bullseye crits")},
        {TEXT("craft_q_ground"), 0, 150, 0, false, TEXT("A blast's rim does not")},
        {TEXT("craft_q_self"), 0, 150, 0, true, TEXT("A self area's outer ring crits")},
        {TEXT("craft_q_self"), 0, 60, 0, false, TEXT("Its middle does not")},
        {TEXT("craft_q_targeted"), 0, 0, 0, true, TEXT("A locked hit on the back crits")},
        {TEXT("craft_q_targeted"), 0, 0, 180, false, TEXT("From the front it does not")},
    };
    for (const FSweet& Case : Sweets)
    {
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_hot_hand"), ELDCardTargetKind::Skill, FName(Case.Host)}})) { return false; }
        F.Actor(Target).SetActorRotation(FRotator(0, Case.Yaw, 0));
        const TSharedPtr<FLDCombatCastLedger> Ledger = MakeShared<FLDCombatCastLedger>();
        FLDCombatHit Hit = HitOn(Case.Host, Ledger, Target);
        Hit.FlightRangeCm = 1000;
        Hit.FlightDistanceCm = Case.FlownCm;
        Hit.AreaRadiusCm = 200;
        Hit.AreaCentreCm = F.Foot(Target) - FVector(Case.FromCentreCm, 0, 0);
        if (!Terms(Hit)) { return false; }
        bGood &= TestEqual(Case.What, Hit.bCritical, Case.bCrit);
        if (Case.bCrit)
        {
            FLDCombatHit Next = Hit;
            Next.bCritical = false;
            if (!Terms(Next)) { return false; }
            bGood &= TestFalse(TEXT("Only the release's first struck body tries it"), Next.bCritical);
        }
    }
    F.Actor(Target).SetActorRotation(FRotator::ZeroRotator);
    // 铁头功: the resistance share again on a body in its windup, and its combo starts over.
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_iron_head"), ELDCardTargetKind::Skill, FName(CardHost)}})) { return false; }
    FLDCombatHit Idle = HitOn(CardHost, MakeShared<FLDCombatCastLedger>(), Target);
    Idle.ResistShareP2 = 400;
    if (!Terms(Idle)) { return false; }
    bGood &= TestEqual(TEXT("An idle body takes the plain share"), Idle.BaseP2, int64(1000));
    FLDCombatAction Windup;
    Windup.StartedAtMs = 900;
    Windup.ReleaseAtMs = 1300;
    Struck.Action = Windup;
    Struck.ComboStep = 2;
    FLDCombatHit Head = HitOn(CardHost, MakeShared<FLDCombatCastLedger>(), Target);
    Head.ResistShareP2 = 400;
    if (!Terms(Head)) { return false; }
    bGood &= TestTrue(TEXT("A body in its windup takes the share twice and loses its combo"), Head.BaseP2 == 1400 && Struck.ComboStep == 0);
    Struck.Action.Reset();
    // 吨位碾压: 160 cm more and a 30% slow for 1.5 s while the holder's share leads.
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_tonnage"), ELDCardTargetKind::Skill, FName(CardHost)}})) { return false; }
    Body.Resources.HpP2 = Body.Resources.MaxHpP2;
    Struck.Resources.HpP2 = Struck.Resources.MaxHpP2 / 2;
    FLDCombatHit Lead = HitOn(CardHost, MakeShared<FLDCombatCastLedger>(), Target);
    if (!Terms(Lead)) { return false; }
    bGood &= TestTrue(TEXT("The lead pushes 160 cm and slows 30% for 1.5 s"), FMath::IsNearlyEqual(Lead.KnockbackCm, 160.)
        && Lead.KnockbackMs == F.Catalog->Get().Parameters.Elements.PushMs && Lead.SlowBp == 3000 && Lead.SlowDurationMs == 1500);
    FLDCombatHit Pushing = HitOn(CardHost, MakeShared<FLDCombatCastLedger>(), Target);
    Pushing.KnockbackCm = 100;
    Pushing.KnockbackMs = 200;
    if (!Terms(Pushing)) { return false; }
    bGood &= TestTrue(TEXT("An existing push goes 160 cm farther at its own pace"), FMath::IsNearlyEqual(Pushing.KnockbackCm, 260.) && Pushing.KnockbackMs == 520);
    Body.Resources.HpP2 = Body.Resources.MaxHpP2 / 4;
    FLDCombatHit Behind = HitOn(CardHost, MakeShared<FLDCombatCastLedger>(), Target);
    if (!Terms(Behind)) { return false; }
    bGood &= TestTrue(TEXT("A lower share adds nothing"), Behind.KnockbackCm == 0. && Behind.SlowBp == 0);
    Body.Resources.HpP2 = Body.Resources.MaxHpP2;
    // 一群人一起挨: +20% per enemy contender past the first in the release, monsters not counted.
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_crowd_hit"), ELDCardTargetKind::Skill, FName(TEXT("craft_q_self"))}})) { return false; }
    const TSharedPtr<FLDCombatCastLedger> Crowd = MakeShared<FLDCombatCastLedger>();
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    Pending.Add(HitOn(TEXT("craft_q_self"), Crowd, B));
    Pending.Add(HitOn(TEXT("craft_q_self"), Crowd, Camp));
    FLDCombatHit Lone = HitOn(TEXT("craft_q_self"), MakeShared<FLDCombatCastLedger>(), Target);
    Lone.KnockbackCm = 100;
    if (!Terms(Lone)) { return false; }
    bGood &= TestTrue(TEXT("Alone: nothing"), Lone.PackageScaleBp == 10000 && FMath::IsNearlyEqual(Lone.KnockbackCm, 100.));
    FLDCombatHit Packed = HitOn(TEXT("craft_q_self"), Crowd, Target);
    Packed.KnockbackCm = 100;
    if (!Terms(Packed)) { return false; }
    bGood &= TestTrue(TEXT("Two contenders (and a monster): +20% damage and push"), Packed.PackageScaleBp == 12000 && FMath::IsNearlyEqual(Packed.KnockbackCm, 120.));
    Pending.Reset();
    // 脑子转得快: 50% off another skill's next release within 3 s, 75% at the haste cap; never the host's own.
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_quick_brain"), ELDCardTargetKind::Skill, FName(CardHost)}})) { return false; }
    const FLDCombatSourceRef Other = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_w_ground"));
    for (const bool bCapped : {false, true})
    {
        Body.AttributeProjection.Final.CooldownHasteP2 = bCapped ? F.Catalog->Get().Parameters.CooldownHasteMaxP2 : 0;
        Body.QuickWitUntilMs = 0;
        FLDCombatHit Wit = HitOn(CardHost, MakeShared<FLDCombatCastLedger>(), Target);
        if (!Terms(Wit)) { return false; }
        const int64 Expected = bCapped ? 7500 : 5000;
        bGood &= TestTrue(FString::Printf(TEXT("Armed at %lld bp for another skill, none for its own, gone after 3 s"), Expected),
            FAccess::QuickWitCut(*F.Driver, Body, Other, 1000) == Expected
            && FAccess::QuickWitCut(*F.Driver, Body, SourceOf(ELDCombatSourceKind::Learned, CardHost), 1000) == 0
            && FAccess::QuickWitCut(*F.Driver, Body, Other, 4000) == 0);
    }
    return bGood;
}

// Review1-A 脑子转得快 price: a W the bar cannot pay at its full cost but can at the quick-wit price reads available at that
// price in the owner model (ALDCombatDirector::EffectiveMomentumCostP2, the admission's price), the AI frame reads it ready at
// that price, the AI policy casts it, and the release takes exactly that price.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EQuickWitPriceTest, "Lockdown.Rules.Combat.Cards2E.QuickWitPrice",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EQuickWitPriceTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    FAccess::SetMatch(*F.Mode);
    const FLDCombatBodyRef Holder = F.AddBody(), Rival = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(Rival, 300, 0);
    const TCHAR* const W = TEXT("craft_w_directional");
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_quick_brain"), ELDCardTargetKind::Skill, FName(CardHost)}})) { return false; }
    FLDBodyCombatState& Body = F.Body(Holder);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(CardHost), ELDCombatEntry::Q});
    Record.Build.Actives.Add({FName(W), ELDCombatEntry::W});
    TrackOf(F, Holder, CardHost, 0);
    TrackOf(F, Holder, W, 0);
    const int64 NowMs = 1000;
    F.Now(NowMs);
    Body.Resources.MomentumP2 = 2000;
    const auto ViewOf = [&](ELDCombatEntry Entry) { return FAccess::EntryView(*F.Driver, Record, &Body, Entry, NowMs); };
    const FLDCombatEntryView Full = ViewOf(ELDCombatEntry::W);
    bool bGood = TestTrue(TEXT("At its full price the bar cannot pay W"), Full.MomentumCostP2 > Body.Resources.MomentumP2
        && Full.Unavailable == ELDCombatReject::MomentumShort);
    // Q's hit armed the window: 50% off another skill's next release for 3 s.
    Body.QuickWitFrom = FName(CardHost);
    Body.QuickWitBp = 5000;
    Body.QuickWitUntilMs = NowMs + 3000;
    const int64 Price = LDCombatSourceRules::QuickWitCostP2(Full.MomentumCostP2, 5000);
    const FLDCombatEntryView Cut = ViewOf(ELDCombatEntry::W);
    bGood &= TestTrue(FString::Printf(TEXT("The owner model prices W at the cut %lld and lets it go"), Price),
        Price > 0 && Price <= Body.Resources.MomentumP2 && Cut.MomentumCostP2 == Price && Cut.Unavailable == ELDCombatReject::None
        && Cut.QuickWitUntilMs == NowMs + 3000);
    bGood &= TestTrue(TEXT("The host itself keeps its full price"), ViewOf(ELDCombatEntry::Q).Unavailable == ELDCombatReject::MomentumShort);

    // The AI frame and policy read the same price.
    FLDCombatCaller Caller;
    Caller.Match = F.Mode->GetMatchContext();
    Caller.EntityId = Holder.Victim.EntityId;
    FLDCombatOwnerView Own;
    if (!TestTrue(TEXT("The owner view builds"), F.Driver->BuildOwnerView(Caller, Own))) { return false; }
    FLDOpponentDecisionFrame Frame;
    FString Error;
    if (!TestTrue(TEXT("The AI frame reads the own combat: ") + Error, LDOpponentFrame::ReadOwnCombat(Own, NowMs, Frame.Self, Error)))
    { return false; }
    const FLDOpponentSource* Ready = Frame.Self.Sources.FindByPredicate([](const FLDOpponentSource& Row)
        { return Row.Slot == ELDOpponentSourceSlot::W; });
    bGood &= TestTrue(TEXT("The AI frame reads W ready at the cut price"), Ready && Ready->bReady && Ready->MomentumCostP2 == Price
        && Frame.Self.MomentumP2 == Body.Resources.MomentumP2);
    Frame.Generation = Caller.Match.Generation;
    Frame.ViewRevision = 1;
    Frame.Public.Phase = ELDMatchPhase::Development;
    Frame.Public.NowMs = NowMs;
    FLDOpponentSelf& Self = Frame.Self;
    Self.ContenderId = Holder.Victim.EntityId;
    Self.Phase = ELDLifePhase::Alive;
    Self.Life = Holder.Victim.Life;
    Self.Level = 6;
    Self.Attributes = Body.AttributeProjection.Final;
    Self.BuildRevision = 1;
    Self.FootCm = F.Foot(Holder);
    Self.Actives = {{FString(CardHost), 0}, {FString(W), 1}};
    FLDOpponentCard Brain;
    Brain.Serial = 1;
    Brain.DefinitionId = TEXT("build_quick_brain");
    Brain.TargetKind = ELDCardTargetKind::Skill;
    Brain.TargetActive = CardHost;
    Self.Cards = {Brain};
    FLDOpponentUnit Unit;
    Unit.Handle = FGuid(0xD0, 0, 0, 2);
    Unit.Epoch = 1;
    Unit.Kind = ELDOpponentUnitKind::Contender;
    Unit.ContenderId = Rival.Victim.EntityId;
    Unit.FootCm = F.Foot(Rival);
    Unit.HpP2 = 50000;
    Unit.MaxHpP2 = 62000;
    Frame.Units = {Unit};
    // The policy reads the field's capture place (none of its errands here).
    FLDOpponentPOI Capture;
    Capture.Id = TEXT("capture");
    Capture.Kind = ELDOpponentPOIKind::Capture;
    Capture.FootCm = F.Foot(Holder) + FVector(0., 3000., 0.);
    Frame.POIs = {Capture};
    FLDOpponentPolicyState State;
    const FLDOpponentBodyIntent Cast = LDOpponentPolicy::EngageUnit(Frame, *F.Catalog, State, Frame.Units[0]);
    bGood &= TestTrue(FString::Printf(TEXT("The AI casts W at the cut price (body %d, slot %d)"), int32(Cast.Kind), int32(Cast.Source)),
        Cast.Kind == ELDOpponentBodyKind::Activate && Cast.Source == ELDOpponentSourceSlot::W);

    // The release takes exactly that price and spends the window.
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Entry = ELDCombatEntry::W;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, W);
    Action.Direction = FVector::ForwardVector;
    ELDCombatReject Reject = ELDCombatReject::None;
    if (!TestTrue(TEXT("W releases: ") + Error, FAccess::ReleaseAbility(*F.Driver, F.Actor(Holder), Body, Action, Reject, Error)
        && Reject == ELDCombatReject::None)) { return false; }
    bGood &= TestTrue(TEXT("The release pays the cut price and spends the window"), Body.Resources.MomentumP2 == 2000 - Price
        && Body.QuickWitBp == 0 && Body.QuickWitUntilMs == 0);
    return bGood;
}

// 连珠炮: the barrage compiles 3 shots (4 from 1.2 attacks/s) over 0.3 s at 40% with a 1.2x break; never beside 再来一遍 or
// 天女散花; its follow-ups queue as derived shots, a thrown one stepping along the throw; a repeat never barrages.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2ERapidFireTest, "Lockdown.Rules.Combat.Cards2E.RapidFire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2ERapidFireTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    FString Error;
    bool bGood = true;
    const auto Compile = [&](const TCHAR* Host, TArray<const TCHAR*> Cards, FLDCombatActiveTerms& Out, int64 Hundredths = 0)
    {
        FLDAttributeProjection Projection = SkillCards(Host, Cards);
        if (Hundredths > 0) { Projection.Final.AttackSpeed = {Hundredths, 100}; }
        return ActiveTerms(*this, F, Host, Out)
            && TestTrue(TEXT("The skill compiles: ") + Error, FAccess::Compile(*F.Driver, Projection, SourceOf(ELDCombatSourceKind::Learned, Host), Out, Error));
    };
    FLDCombatActiveTerms Plain, Fast, Encore, Fan;
    if (!Compile(TEXT("craft_q_directional"), {TEXT("build_rapid_fire")}, Plain) || !Compile(TEXT("craft_q_directional"), {TEXT("build_rapid_fire")}, Fast, 120)
        || !Compile(TEXT("craft_q_directional"), {TEXT("build_rapid_fire"), TEXT("card_encore")}, Encore)
        || !Compile(TEXT("craft_q_directional"), {TEXT("build_rapid_fire"), TEXT("build_fan_shot")}, Fan)) { return false; }
    bGood &= TestTrue(TEXT("3 shots over 0.3 s at 25%, a 1.2x break"), Plain.BarrageShots == 3 && Plain.BarrageWindowMs == 300
        && Plain.BarrageScaleBp == 2500 && Plain.BarrageBreakBp == 12000);
    bGood &= TestEqual(TEXT("4 shots from 1.2 attacks per second"), Fast.BarrageShots, 4);
    bGood &= TestTrue(TEXT("再来一遍 and 天女散花 keep the barrage (product decision 2026-12)"), Encore.BarrageShots == 3
        && Encore.AutoRecasts == 1 && Fan.BarrageShots == 3);
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Place(Holder, 0, 0);
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    Action.Direction = FVector(1, 0, 0);
    auto& Queued = FAccess::AutoRecasts(*F.Driver);
    Queued.Reset();
    // 再来一遍 replays the whole barrage: its repeat after the delay, then the repeat's own follow-ups on the same rhythm.
    if (!TestTrue(TEXT("The repeated barrage queues: ") + Error, FAccess::ScheduleAutoRecasts(*F.Driver, F.Body(Holder), Action.Source, Encore,
        Action, 1000, Error))) { return false; }
    const int64 Delay = Encore.AutoRecastDelayMs;
    const auto Due = [&Queued](int64 At, uint8 Shot)
    { return Queued.ContainsByPredicate([At, Shot](const FLDCombatAutoRecast& Row) { return Row.DueMs == At && Row.Action.BarrageShot == Shot; }); };
    bGood &= TestTrue(TEXT("Two follow-ups, the repeat and its two follow-ups"), Queued.Num() == 5 && Due(1150, 1) && Due(1300, 2)
        && Due(1000 + Delay, 0) && Due(1000 + Delay + 150, 1) && Due(1000 + Delay + 300, 2));
    Queued.Reset();
    if (!TestTrue(TEXT("The barrage queues: ") + Error, FAccess::ScheduleAutoRecasts(*F.Driver, F.Body(Holder), Action.Source, Plain, Action, 1000, Error)))
    { return false; }
    bGood &= TestTrue(TEXT("Two follow-ups 0.15 s apart, derived shots of one barrage at 25%"), Queued.Num() == 2
        && Queued[0].Action.BarrageShot == 1 && Queued[1].Action.BarrageShot == 2 && Queued[0].DueMs == 1150 && Queued[1].DueMs == 1300
        && Queued[0].Action.AutoRecastScaleBp == 2500 && Queued[0].Action.bAutoRecast && Queued[0].Action.BarrageId == Queued[1].Action.BarrageId
        && Queued[0].Action.BarrageBreakBp == 12000 && Queued[0].Card == FName(TEXT("build_rapid_fire")));
    // A thrown barrage carpets its throw, one blast radius per shot.
    FLDCombatActiveTerms Thrown;
    if (!Compile(TEXT("craft_q_ground"), {TEXT("build_rapid_fire")}, Thrown)) { return false; }
    const FLDDemoEffectDefinition* Impact = FindEffect(Thrown.Values, ELDDemoEffectOp::GroundImpact);
    if (!TestNotNull(TEXT("A ground impact"), Impact)) { return false; }
    const double Radius = double(Impact->RadiusCm.Numerator) / double(Impact->RadiusCm.Denominator);
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    Action.TargetPoint = F.Foot(Holder) + FVector(500, 0, 0);
    Queued.Reset();
    if (!TestTrue(TEXT("The carpet queues: ") + Error, FAccess::ScheduleAutoRecasts(*F.Driver, F.Body(Holder), Action.Source, Thrown, Action, 1000, Error)))
    { return false; }
    bGood &= TestTrue(TEXT("Each blast one radius farther along the throw"), Queued.Num() == 2
        && FMath::IsNearlyEqual(Queued[0].Action.TargetPoint.X - Action.TargetPoint.X, Radius, .01)
        && FMath::IsNearlyEqual(Queued[1].Action.TargetPoint.X - Action.TargetPoint.X, 2. * Radius, .01));
    // Review1-A: the follow-ups read their caster's latest aim as they fire. Only the current life's barrage, fired by that
    // direct request, takes an aim, while it still has shots, at most every 30 ms.
    {
        FLDBodyCombatState& Body = F.Body(Holder);
        FLDCombatCaller Caller;
        Caller.Match = F.Mode->GetMatchContext();
        Caller.EntityId = Holder.Victim.EntityId;
        const uint32 Life = Holder.Victim.Life;
        FLDCombatAction Swept;
        Swept.Kind = ELDCombatActionKind::Ability;
        Swept.Key.Origin = ELDCombatRequestOrigin::Direct;
        Swept.Key.DirectSequence = 7;
        Swept.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
        Swept.Direction = FVector(1, 0, 0);
        F.Now(1000);
        Queued.Reset();
        if (!TestTrue(TEXT("The swept barrage queues: ") + Error, FAccess::ScheduleAutoRecasts(*F.Driver, Body, Swept.Source, Plain, Swept, 1000, Error)))
        { return false; }
        bGood &= TestTrue(TEXT("The barrage opens its live aim until its last shot"), Body.BarrageAim.DirectSequence == 7
            && Body.BarrageAim.UntilMs == 1300 && !Body.BarrageAim.bAimed && Body.BarrageAim.BarrageId == Queued[0].Action.BarrageId);
        FLDCombatAction Unaimed = Queued[0].Action;
        FAccess::AimBarrageShot(*F.Driver, Body, F.Actor(Holder), Unaimed);
        bGood &= TestTrue(TEXT("Without a synced aim a shot keeps the release's"), Unaimed.Direction.Equals(FVector(1, 0, 0)));
        const FVector Left(0, 1, 0);
        bGood &= TestTrue(TEXT("Another request's or life's aim is refused"),
            !F.Driver->SubmitBarrageAim(Caller, Life, 6, Left, FVector::ZeroVector)
            && !F.Driver->SubmitBarrageAim(Caller, Life + 1, 7, Left, FVector::ZeroVector) && !Body.BarrageAim.bAimed);
        F.Now(1100);
        bGood &= TestTrue(TEXT("The barrage's own aim is taken"), F.Driver->SubmitBarrageAim(Caller, Life, 7, Left, FVector::ZeroVector)
            && Body.BarrageAim.bAimed);
        bGood &= TestFalse(TEXT("A second aim within 30 ms is not"), F.Driver->SubmitBarrageAim(Caller, Life, 7, -Left, FVector::ZeroVector));
        FLDCombatAction Second = Queued[1].Action;
        FAccess::AimBarrageShot(*F.Driver, Body, F.Actor(Holder), Second);
        bGood &= TestTrue(TEXT("The next shot flies along the latest heading"), Second.Direction.Equals(Left) && FVector(Second.Target.Direction).Equals(Left, .01));
        F.Now(1301);
        bGood &= TestFalse(TEXT("After the last shot no aim is taken"), F.Driver->SubmitBarrageAim(Caller, Life, 7, -Left, FVector::ZeroVector));
        // A thrown barrage lands at the latest ground point, still stepping its carpet along the new throw.
        FLDCombatAction Throw = Action;
        Throw.Key.Origin = ELDCombatRequestOrigin::Direct;
        Throw.Key.DirectSequence = 8;
        F.Now(2000);
        Queued.Reset();
        if (!TestTrue(TEXT("The swept carpet queues: ") + Error, FAccess::ScheduleAutoRecasts(*F.Driver, Body, Throw.Source, Thrown, Throw, 2000, Error)))
        { return false; }
        const FVector Point = F.Foot(Holder) + FVector(0, 600, 0);
        F.Now(2050);
        bGood &= TestTrue(TEXT("A ground aim is taken"), F.Driver->SubmitBarrageAim(Caller, Life, 8, FVector::ZeroVector, Point));
        FLDCombatAction Blast = Queued[1].Action;
        FAccess::AimBarrageShot(*F.Driver, Body, F.Actor(Holder), Blast);
        bGood &= TestTrue(TEXT("The second blast lands two radii past the latest point along the new throw"),
            FMath::IsNearlyEqual(Blast.TargetPoint.X, Point.X, .01) && FMath::IsNearlyEqual(Blast.TargetPoint.Y, Point.Y + 2. * Radius, .01));
    }
    Queued.Reset();
    FLDCombatAction Repeat = Action;
    Repeat.bAutoRecast = true;
    if (!TestTrue(TEXT("A repeat schedules: ") + Error, FAccess::ScheduleAutoRecasts(*F.Driver, F.Body(Holder), Action.Source, Thrown, Repeat, 1000, Error)))
    { return false; }
    bGood &= TestEqual(TEXT("A repeat queues no barrage"), Queued.Num(), 0);
    return bGood;
}

// Product decision 2026-12 (cast smoothness): only the pressed release moves its caster. A 连珠炮 follow-up or a 再来一遍
// repeat of a dashing skill releases where its caster stands: it restarts no dash and a wall ahead never refuses it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2ERecastStillTest, "Lockdown.Rules.Combat.Cards2E.RecastStill",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2ERecastStillTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    const TCHAR* const Host = TEXT("craft_q_directional");
    FFixture F;
    // A real dash runs only on an authority body in the Demo world.
    if (!F.Init(*this, true, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FString CapsuleError;
    // The approved capsule, walking on the field's floor, as a spawned contender stands.
    if (!TestTrue(TEXT("The body takes the approved capsule: ") + CapsuleError, F.Actor(Holder).ConfigureDemoMovement(*F.Catalog, CapsuleError)))
    { return false; }
    F.Place(Holder, 0, 0);
    {
        UCharacterMovementComponent* Move = F.Actor(Holder).GetCharacterMovement();
        Move->SetComponentTickEnabled(false);
        Move->FindFloor(F.Actor(Holder).GetActorLocation(), Move->CurrentFloor, false);
        Move->SetMovementMode(MOVE_Walking);
    }
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_bolt"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    F.Now(1000);
    if (!ReleaseOnQ(*this, F, Holder, Host)) { return false; }
    FLDBodyCombatState& Body = F.Body(Holder);
    bool bGood = TestTrue(TEXT("The pressed release dashes its caster"), Body.VoluntaryDash.IsSet() && Body.DashUntilMs > 1000);
    for (const uint8 Shot : {uint8(1), uint8(0)})
    {
        Body.VoluntaryDash.Reset();
        Body.DashContact.Reset();
        Body.DashUntilMs = 0;
        FLDCombatAction Repeat;
        Repeat.Kind = ELDCombatActionKind::Ability;
        Repeat.Entry = ELDCombatEntry::Q;
        Repeat.Source = SourceOf(ELDCombatSourceKind::Learned, Host);
        Repeat.Direction = FVector::ForwardVector;
        Repeat.bAutoRecast = true;
        Repeat.BarrageShot = Shot;
        Repeat.AutoRecastScaleBp = Shot > 0 ? 4000 : 6000;
        ELDCombatReject Reject = ELDCombatReject::None;
        FString Error;
        if (!TestTrue(TEXT("The follow-up releases: ") + Error, FAccess::ReleaseAbility(*F.Driver, F.Actor(Holder), Body, Repeat, Reject, Error)))
        { return false; }
        bGood &= TestTrue(Shot > 0 ? TEXT("A 连珠炮 follow-up fires in place, no second dash")
            : TEXT("A 再来一遍 repeat fires in place, no second dash"),
            Reject == ELDCombatReject::None && !Body.VoluntaryDash.IsSet() && Body.DashUntilMs == 0);
    }
    return bGood;
}

// 补一脚 滞空托举: a push of the host slides 0.25 s longer (its knockback window too); another skill's push does not.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EJuggleLiftTest, "Lockdown.Rules.Combat.Cards2E.JuggleLift",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EJuggleLiftTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bHost : {true, false})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody();
        F.Place(Holder, 0, 0);
        F.Place(Target, 150, 0);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("build_juggle"), ELDCardTargetKind::Skill, FName(CardHost)}})) { return false; }
        F.Now(1000);
        FLDCombatHit Push = FFixture::Hit(Holder, Target, 0);
        Push.Source = Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, bHost ? CardHost : TEXT("craft_w_ground"));
        Push.KnockbackCm = 200;
        Push.KnockbackMs = 300;
        FString Error;
        if (!TestTrue(TEXT("The push lands: ") + Error, FAccess::Knockback(*F.Driver, F.Actor(Target), F.Body(Target), Push, 1000, Error))) { return false; }
        const FLDCombatRoot* Row = F.Body(Target).Knockbacks.FindByPredicate([](const FLDCombatRoot& Each) { return Each.ExpiresAtMs > 0; });
        bGood &= TestTrue(bHost ? TEXT("The host's push holds 0.55 s") : TEXT("Another skill's push holds its 0.3 s"),
            Row && Row->ExpiresAtMs == (bHost ? 1550 : 1300));
        // The orange chase ring is worn by the lifted body while its push carries it (the host's only).
        bGood &= TestEqual(bHost ? TEXT("The lifted body wears the chase ring") : TEXT("Another skill's push wears none"),
            int32(ALDCombatDirector::CardAuraFlagsOf(F.Body(Target), &F.Actor(Target), 1100) & LDObservation::ChaseRing),
            bHost ? int32(LDObservation::ChaseRing) : 0);
    }
    return bGood;
}

// 连胜赌注: 越杀越猛's layers grow 35% faster (a kill 1.35 layers, an assist half of one at that pace), and each death loses
// 35% of them, never below half the highest held; the projection follows.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EGrowthStakeTest, "Lockdown.Rules.Combat.Cards2E.GrowthStake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EGrowthStakeTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Victim = F.AddBody();
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_kill_streak"), ELDCardTargetKind::Body}})) { return false; }
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    Record.Projection = F.Body(Holder).AttributeProjection;
    FLDInstalledCardValue& Installed = Record.Build.Cards.AddDefaulted_GetRef();
    Installed.CardId = FName(TEXT("card_kill_streak"));
    Installed.Serial = 1;
    Installed.TargetKind = ELDCardTargetKind::Body;
    F.Now(1000);
    FString Error;
    for (const bool bKill : {true, true, false})
    {
        if (!TestTrue(TEXT("The takedown counts: ") + Error, FAccess::Takedown(*F.Driver, Holder.Victim.EntityId, bKill, F.Body(Victim), 5000, 1000, Error)))
        { return false; }
    }
    FLDCardGrowth& Grow = Record.CardGrowth;
    bool bGood = TestTrue(TEXT("Two kills and an assist: 1.35 + 1.35 + 0.67 layers"), Grow.KillLayersC == 337 && Grow.KillPeakC == 337 && Grow.Kills == 2);
    const auto Ad = [&Record]()
    {
        const FLDDemoStatBonus* Row = Record.Build.CardGrowth.FindByPredicate([](const FLDDemoStatBonus& Each) { return Each.Stat == ELDDemoBonusStat::ADFlat; });
        return Row ? Row->Amount : int64(0);
    };
    const int64 Grown = Ad();
    bGood &= TestTrue(TEXT("The projection grows by the layers"), Grown > 0);
    if (!TestTrue(TEXT("The death decays: ") + Error, FAccess::DecayGrowth(*F.Driver, Holder.Victim.EntityId, 2000, Error))) { return false; }
    bGood &= TestTrue(TEXT("A death loses 35%"), Grow.KillLayersC == 337 - 117 && Ad() < Grown);
    if (!TestTrue(TEXT("The deaths decay: ") + Error, FAccess::DecayGrowth(*F.Driver, Holder.Victim.EntityId, 3000, Error)
        && FAccess::DecayGrowth(*F.Driver, Holder.Victim.EntityId, 4000, Error))) { return false; }
    bGood &= TestEqual(TEXT("Never below half the peak"), Grow.KillLayersC, int64(168));
    return bGood;
}

// P1-C 单一权威几何: with 越杀越大 stacks and an area card on each skill, one release's radius reads the same (within 1 cm) in the
// owner's aim preview (its entry view through LDHUD::AimRadiiOf), in every observer's danger frame (the public cast look and
// its telegraph layer, the impact's landing preview) and in the authority's hit (the circle a self area strikes, the impact
// and zone it lays, the flight it sends), and the kill growth is in all of them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatReleaseGeometryTest, "Lockdown.Rules.Combat.ReleaseGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatReleaseGeometryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Enemy = F.AddBody();
    const TCHAR* SelfSkill = TEXT("craft_q_self");
    const TCHAR* GroundSkill = TEXT("craft_w_ground");
    const TCHAR* FlightSkill = TEXT("craft_e_directional");
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_bulk"), ELDCardTargetKind::Skill, FName(SelfSkill)},
        {TEXT("build_bulk"), ELDCardTargetKind::Skill, FName(GroundSkill)}, {TEXT("build_no_loitering"), ELDCardTargetKind::Skill, FName(GroundSkill)},
        {TEXT("build_bulk"), ELDCardTargetKind::Skill, FName(FlightSkill)}})) { return false; }
    FLDBodyCombatState& Body = F.Body(Caster);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(SelfSkill), ELDCombatEntry::Q});
    Record.Build.Actives.Add({FName(GroundSkill), ELDCombatEntry::W});
    Record.Build.Actives.Add({FName(FlightSkill), ELDCombatEntry::E});
    for (const TCHAR* Active : {SelfSkill, GroundSkill, FlightSkill}) { TrackOf(F, Caster, Active, 0); }
    const int64 NowMs = 1000;
    F.Now(NowMs);
    FString Error;
    // The compiled release the authority admits and releases (ActiveOf, as EntryView and ProcessDirect read it).
    const auto TermsOf = [&](const TCHAR* Active, FLDCombatActiveTerms& Out)
    {
        const FLDDemoAbilityDefinition* Ability = nullptr;
        return F.Catalog->FindAbility(Active, Ability, Error) && Ability
            && FAccess::ActiveOf(*F.Driver, Record, SourceOf(ELDCombatSourceKind::Learned, Active), Ability, Out);
    };
    FLDCombatActiveTerms SelfTerms, GroundTerms, FlightTerms;
    if (!TestTrue(TEXT("The three skills compile: ") + Error, TermsOf(SelfSkill, SelfTerms) && TermsOf(GroundSkill, GroundTerms)
        && TermsOf(FlightSkill, FlightTerms))) { return false; }
    bool bGood = TestTrue(TEXT("The area card grows each skill's areas"), SelfTerms.AreaBp > 10000 && GroundTerms.AreaBp > 10000
        && FlightTerms.BandAreaBp > 10000);
    const FLDReleaseGeometry Plain = FAccess::ReleaseGeometry(*F.Driver, Body, GroundTerms);
    const FLDReleaseGeometry PlainFlight = FAccess::ReleaseGeometry(*F.Driver, Body, FlightTerms);
    const FLDReleaseGeometry PlainSelf = FAccess::ReleaseGeometry(*F.Driver, Body, SelfTerms);
    // 越杀越大: three kill stacks (DAILY.GrowPerKill 8% each).
    Body.DailyGrowPct = 24;
    const FLDReleaseGeometry Grown = FAccess::ReleaseGeometry(*F.Driver, Body, GroundTerms);
    bGood &= TestTrue(TEXT("越杀越大 grows the impact, its zone and the flight width, and the self area"),
        Plain.ImpactCm > 0. && Plain.ZoneCm > 0. && PlainFlight.FlightHalfWidthCm > 0. && PlainSelf.SelfAreaCm > 0.
        && FMath::IsNearlyEqual(Grown.ImpactCm, Plain.ImpactCm * 1.24, 1e-6) && FMath::IsNearlyEqual(Grown.ZoneCm, Plain.ZoneCm * 1.24, 1e-6)
        && FMath::IsNearlyEqual(FAccess::ReleaseGeometry(*F.Driver, Body, FlightTerms).FlightHalfWidthCm, PlainFlight.FlightHalfWidthCm * 1.24, 1e-6)
        && FMath::IsNearlyEqual(FAccess::ReleaseGeometry(*F.Driver, Body, SelfTerms).SelfAreaCm, PlainSelf.SelfAreaCm * 1.24, 1e-6));
    const auto Near = [](double A, double B) { return FMath::Abs(A - B) < 1.; };
    const auto EntryOf = [&](ELDCombatEntry Entry) { return FAccess::EntryView(*F.Driver, Record, &Body, Entry, NowMs); };
    const auto LookOf = [&](const TCHAR* Active, FLDObservedCastView& Out)
    { return FAccess::PublicCastLook(*F.Driver, Body, Record, SourceOf(ELDCombatSourceKind::Learned, Active), NowMs, Out); };
    const FVector Foot = F.Foot(Caster);

    // 自身范围: the own ring, the telegraph every observer sees and the circle the release strikes.
    {
        const FLDCombatEntryView Entry = EntryOf(ELDCombatEntry::Q);
        FLDObservedCastView Look;
        FLDCombatHit Payload;
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Entry = ELDCombatEntry::Q;
        Action.Source = SourceOf(ELDCombatSourceKind::Learned, SelfSkill);
        Action.Direction = FVector::ForwardVector;
        FAccess::PendingHits(*F.Driver).Reset();
        if (!TestTrue(TEXT("The self release looks and strikes: ") + Error, LookOf(SelfSkill, Look)
            && FAccess::BuildPayload(*F.Driver, Body, Action.Source, SelfTerms, Foot, Payload, Error)
            && FAccess::DeliverArea(*F.Driver, F.Actor(Caster), Body, SelfTerms, Action, Payload, Foot, {Enemy}, NowMs, Error))) { return false; }
        const FLDCombatHit* Struck = PendingOn(F, Enemy);
        const TArray<LDSliceVfx::FCastLayer, TInlineAllocator<4>> Tell = LDSliceVfx::CastLayers(Look, LDSliceVfx::ECastPhase::Telegraph, false);
        const double Preview = LDHUD::AimRadiiOf(Entry).SelfRingCm;
        bGood &= TestTrue(FString::Printf(TEXT("自身范围: preview %.2f == danger %.2f (look %u) == hit %.2f"), Preview,
            Tell.IsEmpty() ? -1. : double(Tell[0].Width), uint32(Look.ReachCm), Struck ? Struck->AreaRadiusCm : -1.),
            Struck && !Tell.IsEmpty() && Near(Preview, Struck->AreaRadiusCm) && Near(Tell[0].Width, Struck->AreaRadiusCm)
            && Near(Look.ReachCm, Struck->AreaRadiusCm) && Near(Struck->AreaRadiusCm, FAccess::ReleaseGeometry(*F.Driver, Body, SelfTerms).SelfAreaCm));
    }
    // 地面冲击 and 持续区域: the own landing rings, the public look and landing preview, the impact and the zone laid.
    {
        const FLDCombatEntryView Entry = EntryOf(ELDCombatEntry::W);
        FLDObservedCastView Look;
        FLDCombatHit Payload;
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Entry = ELDCombatEntry::W;
        Action.Source = SourceOf(ELDCombatSourceKind::Learned, GroundSkill);
        Action.TargetPoint = Foot + FVector(200., 0., 0.);
        bool bHandled = false;
        FAccess::Ground(*F.Driver).Reset();
        FAccess::Zones(*F.Driver).Reset();
        if (!TestTrue(TEXT("The ground release looks, lands and lays its zone: ") + Error, LookOf(GroundSkill, Look)
            && FAccess::BuildPayload(*F.Driver, Body, Action.Source, GroundTerms, Foot, Payload, Error)
            && FAccess::DeliverTerms(*F.Driver, Body, GroundTerms, Action, Payload, NowMs, bHandled, Error)
            && FAccess::ReleaseTerms(*F.Driver, Body, Action.Source, GroundTerms, Foot, Action.TargetPoint, Error))) { return false; }
        const TArray<FLDCombatGroundEffect>& Laid = FAccess::Ground(*F.Driver);
        const TArray<FLDCombatZone>& Zones = FAccess::Zones(*F.Driver);
        const LDHUD::FAimRadii Aim = LDHUD::AimRadiiOf(Entry);
        const double Impact = Laid.IsEmpty() ? -1. : Laid.Last().RadiusCm;
        const double Zone = Zones.IsEmpty() ? -1. : Zones.Last().RadiusCm;
        const auto Rings = [&Aim, &Near](double Radius) { return Aim.LandingRingsCm.ContainsByPredicate([&](float Ring) { return Near(Ring, Radius); }); };
        bGood &= TestTrue(FString::Printf(TEXT("地面冲击: preview ring == danger %u == landing %.2f == hit %.2f"), uint32(Look.WidthCm),
            FAccess::ReleaseGeometry(*F.Driver, Body, GroundTerms).ImpactCm, Impact),
            Impact > 0. && Rings(Impact) && Near(Entry.AreaRadiusCm, Impact) && Near(Look.WidthCm, Impact)
            && Near(FAccess::ReleaseGeometry(*F.Driver, Body, GroundTerms).ImpactCm, Impact));
        bGood &= TestTrue(FString::Printf(TEXT("持续区域: preview ring %.2f == zone laid %.2f"), Entry.ZoneRadiusCm, Zone),
            Zone > 0. && Rings(Zone) && Near(Entry.ZoneRadiusCm, Zone));
    }
    // 地雷: a trap the ground release leaves grows its trigger and blast rings with the same kill growth as its impact.
    {
        FLDCombatActiveTerms TrapTerms = GroundTerms;
        FLDDemoEffectDefinition& Mine = TrapTerms.Values.Effects.AddDefaulted_GetRef();
        Mine.Opcode = uint16(ELDDemoEffectOp::ContactTrap);
        Mine.RadiusCm = {180, 1};
        Mine.DistanceCm = {100, 1};
        Mine.DelayMs = 500;
        Mine.DurationMs = 10000;
        FLDCombatHit Payload;
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Entry = ELDCombatEntry::W;
        Action.Source = SourceOf(ELDCombatSourceKind::Learned, GroundSkill);
        Action.TargetPoint = Foot + FVector(200., 0., 0.);
        bool bHandled = false;
        FAccess::Ground(*F.Driver).Reset();
        if (!TestTrue(TEXT("The ground release lays its mine: ") + Error,
            FAccess::BuildPayload(*F.Driver, Body, Action.Source, TrapTerms, Foot, Payload, Error)
            && FAccess::DeliverTerms(*F.Driver, Body, TrapTerms, Action, Payload, NowMs, bHandled, Error))) { return false; }
        const FLDCombatGroundEffect* Laid = FAccess::Ground(*F.Driver).FindByPredicate([](const FLDCombatGroundEffect& Held) { return Held.bTrap; });
        const double Grow = FAccess::ReleaseGeometry(*F.Driver, Body, TrapTerms).GrowScale;
        bGood &= TestTrue(FString::Printf(TEXT("地雷: blast %.2f and trigger %.2f grow by the impact's x%.2f"), Laid ? Laid->RadiusCm : -1.,
            Laid ? Laid->InnerRadiusCm : -1., Grow), Laid && FMath::IsNearlyEqual(Grow, 1.24, 1e-9)
            && Near(Laid->RadiusCm, 180. * Grow) && Near(Laid->InnerRadiusCm, 100. * Grow));
    }
    // 方向弹道: the own corridor's half width, the public look and its telegraph band, the flight sent.
    {
        const FLDCombatEntryView Entry = EntryOf(ELDCombatEntry::E);
        FLDObservedCastView Look;
        FLDCombatHit Payload;
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Entry = ELDCombatEntry::E;
        Action.Source = SourceOf(ELDCombatSourceKind::Learned, FlightSkill);
        Action.Direction = FVector::ForwardVector;
        FAccess::Projectiles(*F.Driver).Reset();
        if (!TestTrue(TEXT("The flight looks and flies: ") + Error, LookOf(FlightSkill, Look)
            && FAccess::BuildPayload(*F.Driver, Body, Action.Source, FlightTerms, Foot, Payload, Error)
            && FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), Body, FlightTerms, Action, Payload, FLDCombatBodyRef(), Foot, Foot, NowMs, Error)))
        { return false; }
        const TArray<FLDCombatProjectile>& Flights = FAccess::Projectiles(*F.Driver);
        const TArray<LDSliceVfx::FCastLayer, TInlineAllocator<4>> Tell = LDSliceVfx::CastLayers(Look, LDSliceVfx::ECastPhase::Telegraph, false);
        const double Width = Flights.IsEmpty() ? -1. : Flights.Last().RadiusCm;
        const double Preview = LDHUD::AimRadiiOf(Entry).HalfWidthCm;
        bGood &= TestTrue(FString::Printf(TEXT("方向弹道: preview %.2f == danger %.2f == flight %.2f"), Preview,
            Tell.IsEmpty() ? -1. : double(Tell[0].Width), Width),
            Width > 30. && !Tell.IsEmpty() && Tell[0].bAlong && Near(Preview, Width) && Near(Tell[0].Width, Width) && Near(Look.WidthCm, Width));
    }
    return bGood;
}

// build_wall 筑墙 (SKILL.WallLengthCap 1.35): a wall's whole length (its run and a body thickness at each end) grows with its area
// to at most 1.35 x its composed length, its thickness and blast still growing; an ungrown wall and a short one keep theirs, and
// the owner's entry view prices the capped wall.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatWallLengthCapTest, "Lockdown.Rules.Combat.WallLengthCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatWallLengthCapTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    const auto Cm = [](const FLDDemoRational& V) { return double(V.Numerator) / double(FMath::Max<int64>(V.Denominator, 1)); };
    const auto WholeOf = [&Cm](const FLDDemoEffectDefinition& Bag) { return Cm(Bag.ExtraDistanceCm) + 2. * Cm(Bag.DistanceCm); };
    FLDDemoAbilityValues Values;
    FLDDemoEffectDefinition& Wall = Values.Effects.AddDefaulted_GetRef();
    Wall.Opcode = uint16(ELDDemoEffectOp::Bag);
    Wall.ExtraDistanceCm = {440, 1};
    Wall.DistanceCm = {30, 1};
    Wall.RadiusCm = {220, 1};
    const FLDDemoRational Cap = LDCombatSourceRules::WallLengthCap(Values, 13500);
    bool bGood = TestTrue(TEXT("The cap is 1.35 x the composed whole length (440 + 2 x 30)"), FMath::IsNearlyEqual(Cm(Cap), 675., 1e-9));
    FLDCombatActiveTerms Terms;
    Terms.Values = Values;
    Terms.WallLengthCap = Cap;
    LDCombatSourceRules::ScaleReleaseArea(Terms, 16000);
    const FLDDemoEffectDefinition& Held = Terms.Values.Effects[0];
    bGood &= TestTrue(TEXT("x1.6 area: the whole wall stops at the cap, its body and blast still grow"),
        FMath::IsNearlyEqual(WholeOf(Held), 675., 1e-9) && FMath::IsNearlyEqual(Cm(Held.DistanceCm), 48., 1e-9)
        && FMath::IsNearlyEqual(Cm(Held.RadiusCm), 352., 1e-9));
    FLDCombatActiveTerms Short;
    Short.Values = Values;
    Short.WallLengthCap = Cap;
    LDCombatSourceRules::ScaleReleaseArea(Short, 12000);
    bGood &= TestTrue(TEXT("x1.2 area stays under the cap and grows whole"), FMath::IsNearlyEqual(WholeOf(Short.Values.Effects[0]), 600., 1e-9));
    FLDCombatActiveTerms Free;
    Free.Values = Values;
    LDCombatSourceRules::ScaleReleaseArea(Free, 16000);
    bGood &= TestTrue(TEXT("Terms without a cap grow as before"), FMath::IsNearlyEqual(WholeOf(Free.Values.Effects[0]), 800., 1e-9));

    // The approved data: the 王牌·E ground wall with a 大块头 area card compiles past 1.35 and is held to it.
    FFixture F;
    if (!F.Init(*this)) { return false; }
    bGood &= TestEqual(TEXT("SKILL.WallLengthCap is 1.35"), F.Catalog->Get().Parameters.Slots.WallLengthCapBp, int64(13500));
    const FLDCombatBodyRef Caster = F.AddBody();
    const TCHAR* Host = TEXT("craft_e_ground");
    if (!InstallCards(*this, F, Caster, 6, {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)},
        {TEXT("build_bulk"), ELDCardTargetKind::Skill, FName(Host)}})) { return false; }
    FLDBodyCombatState& Body = F.Body(Caster);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(Host), ELDCombatEntry::E});
    TrackOf(F, Caster, Host, 0);
    FLDCombatActiveTerms Compiled;
    FString Error;
    const FLDDemoAbilityDefinition* Ability = nullptr;
    if (!TestTrue(TEXT("The walled ace compiles: ") + Error, F.Catalog->FindAbility(Host, Ability, Error) && Ability
        && FAccess::ActiveOf(*F.Driver, Record, SourceOf(ELDCombatSourceKind::Learned, Host), Ability, Compiled))) { return false; }
    const FLDDemoEffectDefinition* Raised = FindEffect(Compiled.Values, ELDDemoEffectOp::Bag);
    const double CapCm = Cm(Compiled.WallLengthCap);
    bGood &= TestTrue(FString::Printf(TEXT("The compiled wall is held to its cap: whole %.2f cap %.2f area %lld"), Raised ? WholeOf(*Raised) : -1., CapCm,
        Compiled.AreaBp), Raised && FMath::IsNearlyEqual(CapCm, 675., 1e-6) && Compiled.AreaBp * 500 > 675 * 10000
        && FMath::IsNearlyEqual(WholeOf(*Raised), CapCm, 1e-6));
    // home_turf at release grows it again: the cap still holds.
    Compiled.Values.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::HomeTurf);
    Compiled.Values.Effects.Last().RatioBp = 5000;
    LDCombatSourceRules::ApplyHomeTurf(Compiled);
    const FLDDemoEffectDefinition* Turf = FindEffect(Compiled.Values, ELDDemoEffectOp::Bag);
    bGood &= TestTrue(TEXT("home_turf keeps the cap"), Turf && FMath::IsNearlyEqual(WholeOf(*Turf), CapCm, 1e-6));
    const FLDCombatEntryView View = FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::E, 1000);
    bGood &= TestEqual(TEXT("The owner's entry view shows the capped whole length"), View.WallLengthCm, int32(FMath::RoundToDouble(CapCm)));

    // 越杀越大 (P1-C) grows a wall as it grows the impact (FLDReleaseGeometry::GrowScale): its body, blast and run, and the cap
    // still holds its whole length.
    const ALDCombatDirector::FGrownBag Grown = ALDCombatDirector::GrownBagOf(Wall, 1.24, Cap);
    bGood &= TestTrue(FString::Printf(TEXT("x1.24 kill growth grows the whole wall under the cap: whole %.2f body %.2f blast %.2f"),
        Grown.WholeLengthCm(), Grown.BodyCm, Grown.BlastCm), FMath::IsNearlyEqual(Grown.WholeLengthCm(), 620., 1e-9)
        && FMath::IsNearlyEqual(Grown.BodyCm, 37.2, 1e-9) && FMath::IsNearlyEqual(Grown.BlastCm, 272.8, 1e-9));
    const ALDCombatDirector::FGrownBag Capped = ALDCombatDirector::GrownBagOf(Wall, 1.5, Cap);
    bGood &= TestTrue(TEXT("x1.5 kill growth stops the whole wall at the cap, its body and blast still grown"),
        FMath::IsNearlyEqual(Capped.WholeLengthCm(), 675., 1e-9) && FMath::IsNearlyEqual(Capped.BodyCm, 45., 1e-9)
        && FMath::IsNearlyEqual(Capped.BlastCm, 330., 1e-9));
    const ALDCombatDirector::FGrownBag Plain = ALDCombatDirector::GrownBagOf(Wall, 1., FLDDemoRational());
    bGood &= TestTrue(TEXT("Without growth or a cap a wall keeps its authored size"), FMath::IsNearlyEqual(Plain.WholeLengthCm(), 500., 1e-9)
        && FMath::IsNearlyEqual(Plain.BlastCm, 220., 1e-9));
    // The kill-grown ace wall: the owner's preview length is the wall the release raises.
    Body.DailyGrowPct = 24;
    FLDCombatActiveTerms GrownTerms;
    if (!TestTrue(TEXT("The walled ace compiles again: ") + Error, FAccess::ActiveOf(*F.Driver, Record, SourceOf(ELDCombatSourceKind::Learned, Host),
        Ability, GrownTerms))) { return false; }
    const FLDCombatEntryView GrownView = FAccess::EntryView(*F.Driver, Record, &Body, ELDCombatEntry::E, 1000);
    const FVector Foot = F.Foot(Caster);
    FLDCombatHit Payload;
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Entry = ELDCombatEntry::E;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    Action.Direction = FVector::ForwardVector;
    Action.TargetPoint = Foot + FVector(200., 0., 0.);
    bool bHandled = false;
    FAccess::ClearBags(*F.Driver);
    if (!TestTrue(TEXT("The kill-grown ace raises its wall: ") + Error,
        FAccess::BuildPayload(*F.Driver, Body, Action.Source, GrownTerms, Foot, Payload, Error)
        && FAccess::DeliverTerms(*F.Driver, Body, GrownTerms, Action, Payload, 1000, bHandled, Error))) { return false; }
    const TArray<FLDCombatBag>& Raised2 = FAccess::Bags(*F.Driver);
    const FLDCombatBag* Built = Raised2.FindByPredicate([](const FLDCombatBag& Bag) { return Bag.HalfLengthCm > 0.; });
    const FLDDemoEffectDefinition* GrownWall = FindEffect(GrownTerms.Values, ELDDemoEffectOp::Bag);
    const double BuiltCm = Built ? 2. * (Built->HalfLengthCm + Built->BodyRadiusCm) : -1.;
    bGood &= TestTrue(FString::Printf(TEXT("Preview length %d == raised wall %.2f, held to the cap %.2f, its body grown x1.24"),
        GrownView.WallLengthCm, BuiltCm, CapCm), Built && GrownWall && GrownView.WallLengthCm == int32(FMath::RoundToDouble(BuiltCm))
        && FMath::IsNearlyEqual(BuiltCm, CapCm, 1e-6) && FMath::IsNearlyEqual(Built->BodyRadiusCm, Cm(GrownWall->DistanceCm) * 1.24, 1e-6));
    return bGood;
}

#if WITH_DEV_AUTOMATION_TESTS
// Phase 4R: a push that shatters a fragile street prop flies on exactly PROP.PushThroughKeep of the distance it had left, along
// the same heading: the remainder is the push's own settled displacement, so an enemy's ice (like the displacement
// resistance) never scales it a second time, and the continuation is watched for its next block like any push.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPropPushThroughContinuationTest, "Lockdown.Rules.Combat.Props.PushThroughContinuation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPropPushThroughContinuationTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    UClass* ChairClass = LoadClass<ALDBreakableProp>(nullptr,
        TEXT("/Game/Lockdown/Art/BreakableProps/Blueprints/BP_LD_Breakable_FoldingChair.BP_LD_Breakable_FoldingChair_C"));
    if (!TestNotNull(TEXT("The fragile folding chair class"), ChairClass)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody();
    F.Place(Holder, -300, 0);
    F.Place(Target, 0, 0);
    ALDBreakableProp* Chair = F.World->SpawnActor<ALDBreakableProp>(ChairClass, F.Foot(Target) + FVector(150, 0, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("The chair stands in the push's way"), Chair)
        || !TestEqual(TEXT("The chair breaks in one hit"), Chair->HitsToBreak, 1)) { return false; }
    // The pushed body stands on an enemy's ice: a second pass through the knockback would lengthen the remainder.
    FLDBodyCombatState& Body = F.Body(Target);
    Body.bOnEnemyIce = true;
    TestTrue(TEXT("An enemy's ice lengthens another body's push"),
        FLDGroundTerms::From(F.Catalog->Get().Parameters).IceDisplacementScaleBp > 10000);
    F.Now(1200);
    FLDCombatHit Push = FFixture::Hit(Holder, Target, 0);
    Push.Source = Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_w_ground"));
    Push.KnockbackCm = 600;
    Push.KnockbackMs = 600;
    FLDCombatKnockbackImpact Impact;
    Impact.EffectId = Push.EffectId;
    Impact.Holder = Holder;
    Impact.CreditOwner = Push.CreditOwner;
    Impact.Direction = FVector(1, 0, 0);
    Impact.PushSource = Push.KnockbackSource;
    Impact.bLibrary = true;
    Impact.StartMs = 1000;
    Impact.EndMs = 1600;
    Impact.PushCm = 600;
    Impact.Push = MakeShared<const FLDCombatHit>(Push);
    const double RemainingCm = 300.;
    bool bThrough = false;
    FString Error;
    if (!TestTrue(TEXT("The push meets the chair: ") + Error, F.Driver->PushIntoProp(Body, F.Actor(Target), Impact, Chair,
        FVector(1, 0, 0), RemainingCm, 1200, bThrough, Error))) { return false; }
    TestTrue(TEXT("The fragile chair shatters and the push flies on through it"), bThrough && Chair->IsBroken());
    const double KeepCm = RemainingCm * double(F.Catalog->Get().Parameters.Props.PushThroughKeepBp) / 10000.;
    const auto* Movement = Cast<ULDCharacterMovementComponent>(F.Actor(Target).GetCharacterMovement());
    double LeftCm = 0., UnliftedCm = 0.;
    FVector Heading = FVector::ZeroVector;
    if (!TestTrue(TEXT("The continuation is a running push"), Movement && Movement->KnockbackLeftCm(0., LeftCm, UnliftedCm, Heading)))
    { return false; }
    TestTrue(FString::Printf(TEXT("It flies on PROP.PushThroughKeep of the %.0f cm left, %.1f cm, not re-scaled by the ice (%.1f cm)"),
        RemainingCm, KeepCm, LeftCm), KeepCm > 10. && FMath::IsNearlyEqual(LeftCm, KeepCm, .5));
    TestTrue(TEXT("Along the push's own heading"), Heading.GetSafeNormal2D().Equals(FVector(1, 0, 0), .01));
    TestTrue(TEXT("The continuation holds its knockback window"), Body.Knockbacks.ContainsByPredicate(
        [](const FLDCombatRoot& Row) { return Row.ExpiresAtMs > 1200; }));
    TestTrue(TEXT("The continuation is watched for its next real block"), Body.PendingImpact.IsSet());
    return !HasAnyErrors();
}

// Phase 4R: a street vehicle's overload burst settles the standard overload (its strike and armour break) on every body it
// reaches, a wet one too: the wet does not take the burst's shock first (a conduct) and leave its fire nothing to overload.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPropOverloadOnWetTest, "Lockdown.Rules.Combat.Props.OverloadOnWet",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPropOverloadOnWetTest::RunTest(const FString&)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Wet = F.AddBody(), Dry = F.AddBody();
    F.Place(Wet, 0, 0);
    F.Place(Dry, 120, 0);
    F.Now(1000);
    FLDCombatElementMark& Mark = F.Body(Wet).ElementMark;
    Mark.Kind = ELDCombatElement::Water;
    Mark.ExpiresAtMs = 5000;
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    FString Error;
    if (!TestTrue(TEXT("The overload bursts: ") + Error,
        FAccess::BurstPropOverload(*F.Driver, F.Foot(Wet) + FVector(60, 0, 0), 1000, Error))) { return false; }
    const int32 Breach = FLDElementTerms::From(F.Catalog->Get().Parameters).OverloadBreachStacks;
    const auto Overloaded = [&Pending, Breach](const FLDCombatBodyRef& Ref)
    {
        return Pending.ContainsByPredicate([&Ref, Breach](const FLDCombatHit& Hit)
        { return Hit.Target == Ref && Hit.ReactionKind == ELDCombatReaction::Overload && Hit.BreachStacks == Breach; });
    };
    TestTrue(TEXT("The overload breaks armour"), Breach > 0);
    TestTrue(TEXT("A dry body takes the overload's strike and armour break"), Overloaded(Dry));
    TestTrue(TEXT("A wet body takes the same overload"), Overloaded(Wet));
    TestFalse(TEXT("The wet never conducts the burst's shock"), Pending.ContainsByPredicate(
        [](const FLDCombatHit& Hit) { return Hit.ReactionKind == ELDCombatReaction::Conduct; }));
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyNearListTest, "Lockdown.Rules.DemoPathSteering.BodyNearList",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBodyNearListTest::RunTest(const FString& Parameters)
{
    // The step's body list (LDBodyNear) answers exactly as a scan of every listed capsule where it stands now: after bodies of
    // the same step move, teleport, change shape or are destroyed, on two levels, and at the edge of reach. A body spawned in
    // the step joins the next one.
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    FRandomStream Random(1729);
    TArray<FLDCombatBodyRef> Refs;
    for (int32 Index = 0; Index < 48; ++Index) { Refs.Add(F.AddBody(ELDVictimKind::CampMember)); }
    for (const FLDCombatBodyRef& Ref : Refs)
    {
        UCapsuleComponent* Capsule = F.Actor(Ref).GetCapsuleComponent();
        Capsule->SetCapsuleSize(float(Random.FRandRange(20., 60.)), float(Random.FRandRange(60., 100.)));
        F.Actor(Ref).SetActorLocation(FVector(Random.FRandRange(-1200., 1200.), Random.FRandRange(-1200., 1200.), Random.RandHelper(3) == 0 ? 520. : 100.));
    }
    // Pairs at the edge of reach: just inside and just outside (own radius + 1 + 5 cm margin + the other's radius).
    for (int32 Pair = 0; Pair < 4; ++Pair)
    {
        ALDCharacter& A = F.Actor(Refs[Pair * 2]);
        ALDCharacter& B = F.Actor(Refs[Pair * 2 + 1]);
        const double Reach = A.GetCapsuleComponent()->GetScaledCapsuleRadius() + 6. + B.GetCapsuleComponent()->GetScaledCapsuleRadius();
        const FVector At(3000. + Pair * 600., 0., 100.);
        A.SetActorLocation(At);
        B.SetActorLocation(At + FVector(Reach + (Pair % 2 == 0 ? -.25 : .25), 0., 0.));
    }
    TArray<TWeakObjectPtr<const UCapsuleComponent>> Listed;
    const auto List = [&]()
    {
        Listed.Reset();
        for (TActorIterator<ALDCharacter> It(F.World); It; ++It) { Listed.Add(It->GetCapsuleComponent()); }
    };
    // The scan LDBodyNear replaced: every listed capsule, read where it stands now.
    const auto Scan = [&](const ALDCharacter& Self)
    {
        const UCapsuleComponent* Own = Self.GetCapsuleComponent();
        const FVector Centre = Own->GetComponentLocation();
        const double Radius = Own->GetScaledCapsuleRadius() + 6., Half = Own->GetScaledCapsuleHalfHeight() + 5.;
        for (const TWeakObjectPtr<const UCapsuleComponent>& Weak : Listed)
        {
            const UCapsuleComponent* Other = Weak.Get();
            if (!Other || Other == Own) { continue; }
            const FVector At = Other->GetComponentLocation();
            const double Reach = Radius + Other->GetScaledCapsuleRadius();
            if (FMath::Abs(At.Z - Centre.Z) < Half + Other->GetScaledCapsuleHalfHeight() && FVector::DistSquared2D(At, Centre) < Reach * Reach)
            { return true; }
        }
        return false;
    };
    const auto Compare = [&](const TCHAR* What, uint64 Step)
    {
        int32 Differ = 0, Near = 0, Queried = 0;
        for (TActorIterator<ALDCharacter> It(F.World); It; ++It)
        {
            const bool bNear = LDBodyNear::AnyBodyNear(*It->GetCharacterMovement(), Step);
            Differ += bNear != Scan(**It);
            Near += bNear;
            ++Queried;
        }
        TestEqual(FString::Printf(TEXT("%s (%d of %d near)"), What, Near, Queried), Differ, 0);
        return Near;
    };
    List();
    const int32 FirstNear = Compare(TEXT("The step's first answers match the scan"), 7);
    TestTrue(TEXT("The fixture has bodies near and bodies alone"), FirstNear > 0 && FirstNear < Refs.Num());
    // The same step: bodies walk into others' reach and out of it, one teleports across the world, one is reshaped and one
    // is destroyed.
    for (int32 Index = 8; Index < 20; ++Index)
    {
        ALDCharacter& Body = F.Actor(Refs[Index]);
        const ALDCharacter& Other = F.Actor(Refs[(Index * 7) % Refs.Num()]);
        Body.SetActorLocation(Index % 2 == 0 ? Other.GetActorLocation() + FVector(30., 20., 0.) : FVector(-5000. - Index * 400., 0., 100.));
    }
    F.Actor(Refs[20]).TeleportTo(F.Actor(Refs[21]).GetActorLocation() + FVector(0., 40., 0.), FRotator::ZeroRotator);
    FString Error;
    TestTrue(TEXT("A body is reshaped to the approved capsule: ") + Error, F.Actor(Refs[22]).ConfigureDemoMovement(*F.Catalog, Error));
    F.Actor(Refs[23]).Destroy();
    const FLDCombatBodyRef Late = F.AddBody(ELDVictimKind::CampMember);
    F.Actor(Late).SetActorLocation(F.Actor(Refs[24]).GetActorLocation() + FVector(10., 0., 0.));
    Compare(TEXT("Later in the step, moved, teleported, reshaped and destroyed bodies are read where they stand"), 7);
    List();
    Compare(TEXT("The next step lists the body spawned in the last"), 8);
    return true;
}
// Mechanics phase 2 (PO-approved 2026-12-20): every push a wall stops rebounds COMBAT.WallReboundRatio of what it had left,
// with no card and no 80 cm floor; the baseline leg itself takes no second baseline rebound.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2BaselineReboundTest, "Lockdown.Rules.Combat.MechanicsPhase2.BaselineRebound",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2BaselineReboundTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoGrammarParameters& Grammar = F.Catalog->Get().Parameters.Grammar;
    const FLDCombatBodyRef Holder = F.AddBody(), Flung = F.AddBody();
    F.Place(Holder, 0, -300); F.Place(Flung, 0, 0);
    F.Now(1090);
    FString Error;
    if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Flung).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
    FAccess::BindMotion(*F.Mode, Flung, F.Actor(Flung));
    FLDCombatHit Push = FFixture::Hit(Holder, Flung, 0);
    Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    Push.KnockbackCm = 300; Push.KnockbackMs = 300;
    FLDCombatKnockbackImpact Impact;
    Impact.Push = MakeShared<const FLDCombatHit>(Push);
    Impact.StartMs = 1000; Impact.EndMs = 1300; Impact.PushCm = 300;
    Impact.Direction = FVector::ForwardVector;
    bool bGood = TestEqual(TEXT("The data's baseline rebound is 20%"), Grammar.WallReboundBp, int64(2000));
    // 60 cm left: under the pin floor, which used to do nothing at all.
    if (!TestTrue(TEXT("The block resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Flung), F.Actor(Flung), Impact, false,
        nullptr, 1090, Error, 60.))) { return false; }
    const TOptional<FLDCombatKnockbackImpact>& Leg = F.Body(Flung).PendingImpact;
    bGood &= TestTrue(TEXT("A plain push a wall stops under 80 cm turns back 20% of what it had left"), Leg.IsSet()
        && FMath::IsNearlyEqual(Leg->PushCm, 60. * .2, 1.) && FVector::DotProduct(Leg->Direction, FVector::ForwardVector) < -.9);
    bGood &= TestTrue(TEXT("as a baseline leg"), Leg.IsSet() && Leg->Push.IsValid() && Leg->Push->bBaselineLeg);
    if (!Leg.IsSet() || !Leg->Push.IsValid()) { return false; }
    // 180 cm left, on a second body with its own push: pinned (its window held) and still bouncing off its 20%.
    {
        const FLDCombatBodyRef Second = F.AddBody();
        F.Place(Second, 600, 0);
        if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Second).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
        FAccess::BindMotion(*F.Mode, Second, F.Actor(Second));
        FLDCombatHit Hard = FFixture::Hit(Holder, Second, 0);
        Hard.KnockbackSource = Push.KnockbackSource;
        Hard.KnockbackCm = 300; Hard.KnockbackMs = 300;
        FLDCombatKnockbackImpact Long = Impact;
        Long.Push = MakeShared<const FLDCombatHit>(Hard);
        if (!TestTrue(TEXT("The pinning block resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Second), F.Actor(Second), Long, false,
            nullptr, 1090, Error, 180.))) { return false; }
        const TOptional<FLDCombatKnockbackImpact>& Pinned = F.Body(Second).PendingImpact;
        bGood &= TestTrue(TEXT("A push pinned on the wall bounces off 20% of what it had left too"), Pinned.IsSet()
            && FMath::IsNearlyEqual(Pinned->PushCm, 180. * .2, 1.));
    }
    FLDCombatKnockbackImpact Again = *Leg;
    F.Body(Flung).PendingImpact.Reset();
    if (!TestTrue(TEXT("The leg's block resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Flung), F.Actor(Flung), Again, false,
        nullptr, 1100, Error, 10.))) { return false; }
    bGood &= TestFalse(TEXT("The baseline leg is not turned back again"), F.Body(Flung).PendingImpact.IsSet());
    return bGood;
}

// Mechanics phase 2: a pushed body runs into another and carries it COMBAT.BodyCarryRatio of what it had left, no card, no
// damage; that carried leg carries nobody further.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2BodyCarryTest, "Lockdown.Rules.Combat.MechanicsPhase2.BodyCarry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2BodyCarryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Flung = F.AddBody(), Stood = F.AddBody();
    F.Place(Holder, 0, -300); F.Place(Flung, 0, 0); F.Place(Stood, 70, 0);
    F.Now(1000);
    FString Error;
    for (const FLDCombatBodyRef& Ref : {Flung, Stood})
    {
        if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Ref).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
        FAccess::BindMotion(*F.Mode, Ref, F.Actor(Ref));
    }
    FLDCombatHit Push = FFixture::Hit(Holder, Flung, 0);
    Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    Push.KnockbackCm = 300; Push.KnockbackMs = 300;
    FLDCombatKnockbackImpact Impact;
    Impact.Push = MakeShared<const FLDCombatHit>(Push);
    Impact.StartMs = 1000; Impact.EndMs = 1300; Impact.PushCm = 300;
    Impact.Direction = FVector::ForwardVector;
    const int32 HitsBefore = FAccess::PendingHits(*F.Driver).Num();
    if (!TestTrue(TEXT("The crash resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Flung), F.Actor(Flung), Impact, true,
        &F.Actor(Stood), 1000, Error, 200.))) { return false; }
    const TOptional<FLDCombatKnockbackImpact>& Carried = F.Body(Stood).PendingImpact;
    bool bGood = TestTrue(TEXT("The body run into is carried 25% of what was left, along the push"), Carried.IsSet()
        && FMath::IsNearlyEqual(Carried->PushCm, 200. * .25, 1.) && FVector::DotProduct(Carried->Direction, FVector::ForwardVector) > .9);
    bGood &= TestTrue(TEXT("as a baseline leg that deals nothing"), Carried.IsSet() && Carried->Push.IsValid() && Carried->Push->bBaselineLeg
        && Carried->Push->BaseP2 == 0 && Carried->Push->StunDurationMs == 0);
    bGood &= TestFalse(TEXT("No crash damage without a card"), FAccess::PendingHits(*F.Driver).ContainsByPredicate(
        [&Stood](const FLDCombatHit& Hit) { return Hit.Target == Stood && Hit.BaseP2 > 0; }));
    bGood &= TestTrue(TEXT("and no stun either"), !FAccess::PendingHits(*F.Driver).ContainsByPredicate(
        [](const FLDCombatHit& Hit) { return Hit.StunDurationMs > 0; }) && FAccess::PendingHits(*F.Driver).Num() >= HitsBefore);
    if (!Carried.IsSet()) { return false; }
    // The carried body runs into the first in turn: the baseline leg hands nothing on.
    FLDCombatKnockbackImpact Leg = *Carried;
    F.Body(Flung).PendingImpact.Reset();
    if (!TestTrue(TEXT("The carried leg's crash resolves: ") + Error, FAccess::PushBlock(*F.Driver, F.Body(Stood), F.Actor(Stood), Leg, true,
        &F.Actor(Flung), 1050, Error, 40.))) { return false; }
    bGood &= TestFalse(TEXT("A baseline leg carries nobody further"), F.Body(Flung).PendingImpact.IsSet());
    return bGood;
}

// Mechanics phase 2: a wall rises for COMBAT.WallRiseSec (shots pass, its footprint warns), then stands, stops its owner's other
// flights as well as enemies', shields bodies behind it from blasts, and a skill keeps COMBAT.CreationLiveCap walls per copy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2WallRiseTest, "Lockdown.Rules.Combat.MechanicsPhase2.WallRise",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2WallRiseTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoGrammarParameters& Grammar = F.Catalog->Get().Parameters.Grammar;
    const FLDCombatBodyRef Owner = F.AddBody(), Enemy = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Enemy, 300, 0);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}})
        || !ActiveTerms(*this, F, Host, Terms)
        || !TestTrue(TEXT("The wall host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
    { return false; }
    if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Enemy).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
    FAccess::BindMotion(*F.Mode, Enemy, F.Actor(Enemy));
    const auto Release = [&](const FVector& Point, int64 NowMs)
    {
        F.Now(NowMs);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = Source;
        Action.TargetPoint = Point;
        FLDCombatHit Hit = FFixture::Hit(Owner, Owner, 1000);
        Hit.Source = Source;
        Hit.CastLedger = MakeShared<FLDCombatCastLedger>();
        bool bHandled = false;
        return FAccess::Delivery(*F.Driver, F.Body(Owner), Terms.Values, Terms.Target, Action, Hit, NowMs, bHandled, Error);
    };
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    // Raised right on the enemy: square to the throw (its line runs along Y through x = 300).
    if (!TestTrue(TEXT("A wall is raised on the enemy: ") + Error, Release(F.Foot(Enemy), 1000)) || !TestEqual(TEXT("One wall"), Bags.Num(), 1))
    { return false; }
    bool bGood = TestEqual(TEXT("The data's rise is 0.3 s"), Grammar.WallRiseMs, int64(300));
    bGood &= TestTrue(TEXT("It is still rising"), !Bags[0].bRisen && Bags[0].RiseUntilMs == 1300);
    double At = 1;
    const FVector Centre = Bags[0].CentreCm;
    const FGuid OtherRelease = FGuid::NewGuid();
    bGood &= TestEqual(TEXT("A rising wall stops no flight"), FAccess::BagOnSegment(*F.Driver, Enemy.Victim.EntityId,
        Centre + FVector(300, 0, 0), Centre - FVector(300, 0, 0), At), INDEX_NONE);
    bGood &= TestFalse(TEXT("nor shields from a blast"), FAccess::WallShields(*F.Driver, Centre - FVector(200, 0, 0), Centre + FVector(200, 0, 0)));
    if (!TestTrue(TEXT("The bags advance: ") + Error, FAccess::AdvanceBags(*F.Driver, 1300, Error))) { return false; }
    bGood &= TestTrue(TEXT("At 0.3 s it stands"), Bags[0].bRisen);
    bGood &= TestTrue(TEXT("and shoulders the enemy on it out to a face"), F.Actor(Enemy).GetCharacterMovement()
        && Cast<ULDCharacterMovementComponent>(F.Actor(Enemy).GetCharacterMovement())->IsDashing());
    bGood &= TestEqual(TEXT("A standing wall stops an enemy flight"), FAccess::BagOnSegment(*F.Driver, Enemy.Victim.EntityId,
        Centre + FVector(300, 0, 0), Centre - FVector(300, 0, 0), At), 0);
    bGood &= TestEqual(TEXT("and its owner's other flight"), FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId,
        Centre - FVector(300, 0, 0), Centre + FVector(300, 0, 0), At, OtherRelease), 0);
    bGood &= TestTrue(TEXT("and shields a body behind it from a blast across it"),
        FAccess::WallShields(*F.Driver, Centre - FVector(200, 0, 0), Centre + FVector(200, 0, 0)));
    bGood &= TestFalse(TEXT("not one on the blast's side"), FAccess::WallShields(*F.Driver, Centre - FVector(200, 0, 0), Centre - FVector(60, 50, 0)));
    // A skill keeps three walls per copy: the fourth sinks the oldest.
    const int32 Cap = FMath::Max(Grammar.CreationLiveCap, 1);
    bGood &= TestEqual(TEXT("The data's cap is 3"), Cap, 3);
    for (int32 Extra = 1; Extra <= Cap; ++Extra)
    {
        if (!TestTrue(TEXT("Another wall is raised: ") + Error, Release(F.Foot(Owner) + FVector(-300, 300. * Extra, 0), 2000 + Extra * 400))) { return false; }
    }
    bGood &= TestEqual(TEXT("Never more than the cap stand"), Bags.Num(), Cap);
    bGood &= TestFalse(TEXT("the first one sank"), Bags.ContainsByPredicate([&Centre](const FLDCombatBag& Bag) { return Bag.CentreCm.Equals(Centre, 1.); }));
    return bGood;
}

// Mechanics phase 2 弹簧陷阱: the plate launches whom it catches along its set direction (an ordinary push from behind them),
// and a new trap never sets the old ones off.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2SpringTrapTest, "Lockdown.Rules.Combat.MechanicsPhase2.SpringTrap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2SpringTrapTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoGrammarParameters& Grammar = F.Catalog->Get().Parameters.Grammar;
    const FLDCombatBodyRef Owner = F.AddBody(), Victim = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Victim, 600, 20);
    F.Now(1000);
    FLDCombatGroundEffect Trap;
    Trap.bTrap = true;
    Trap.bTriggered = true;
    Trap.Origin = ELDCombatGroundOrigin::Trap;
    Trap.ObservedKey = FGuid::NewGuid();
    Trap.Payload = FFixture::Hit(Owner, Owner, 1000);
    Trap.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    Trap.CentreCm = F.Foot(Owner) + FVector(600, 0, 0);
    Trap.RadiusCm = 180.;
    Trap.InnerRadiusCm = 100.;
    Trap.ReadyAtMs = 1000;
    Trap.ExpiresAtMs = 60000;
    Trap.LaunchDir = FVector(0, -1, 0);
    FAccess::Ground(*F.Driver).Add(Trap);
    FString Error;
    if (!TestTrue(TEXT("The trap fires: ") + Error, FAccess::AdvanceSkillContent(*F.Driver, 1000, Error))) { return false; }
    const FLDCombatHit* Sprung = FAccess::PendingHits(*F.Driver).FindByPredicate([&Victim](const FLDCombatHit& Hit) { return Hit.Target == Victim; });
    const double LaunchCm = double(Grammar.TrapLaunchCm.Numerator) / double(FMath::Max<int64>(Grammar.TrapLaunchCm.Denominator, 1));
    bool bGood = TestTrue(TEXT("The data launches 2 m in 0.2 s"), FMath::IsNearlyEqual(LaunchCm, 200.) && Grammar.TrapLaunchMs == 200);
    bGood &= TestTrue(TEXT("The plate launches the body it caught"), Sprung && Sprung->KnockbackCm >= LaunchCm && !Sprung->bKnockbackPull);
    bGood &= TestTrue(TEXT("along the set direction, not away from the plate"), Sprung && Sprung->bKnockbackFromAnchor
        && FVector(F.Foot(Victim) - Sprung->KnockbackAnchorCm).GetSafeNormal2D().Equals(FVector(0, -1, 0), 1e-3));
    // A second trap of the same skill laid beside an armed one leaves it armed.
    FAccess::Ground(*F.Driver).Reset();
    FLDCombatGroundEffect Armed = Trap;
    Armed.bTriggered = false;
    Armed.CentreCm = F.Foot(Owner) + FVector(-900, 0, 0);
    Armed.CreatedSerial = 1;
    FAccess::Ground(*F.Driver).Add(Armed);
    if (!TestTrue(TEXT("The armed trap waits: ") + Error, FAccess::AdvanceSkillContent(*F.Driver, 1100, Error))) { return false; }
    bGood &= TestTrue(TEXT("An armed trap waits for a body: time alone never sets it off"), FAccess::Ground(*F.Driver).Num() == 1 && !FAccess::Ground(*F.Driver)[0].bTriggered);
    return bGood;
}

// Mechanics phase 2 反弹板: a board turns a flight about its face (a mirror), and one met end on straight back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2BoardMirrorTest, "Lockdown.Rules.Combat.MechanicsPhase2.BoardMirror",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2BoardMirrorTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bEndOn : {false, true})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Thrower = F.AddBody(), Keeper = F.AddBody();
        F.Place(Thrower, 0, 0);
        F.Place(Keeper, 900, 900);
        FLDCombatBag& Board = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
        Board.Payload = FFixture::Hit(Keeper, Keeper, 0);
        Board.ObservedKey = FGuid::NewGuid();
        Board.bEscort = Board.bReflect = true;
        Board.CentreCm = F.Foot(Thrower) + FVector(400, 0, 0);
        // A face at 45 degrees (its line from -x-y to +x+y): a flight along +X leaves along -Y... or end on along the flight.
        Board.Along = bEndOn ? FVector(1, 0, 0) : FVector(1, 1, 0).GetSafeNormal();
        Board.BodyRadiusCm = 60;
        Board.HpP2 = 12000;
        Board.ExpiresAtMs = 30000;
        FLDCombatProjectile Flight;
        Flight.EffectId = FGuid::NewGuid();
        Flight.FlightId = FGuid::NewGuid();
        Flight.SourceBody = Thrower;
        Flight.SourceEntity = Flight.CreditOwner = Thrower.Victim.EntityId;
        Flight.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
        Flight.Payload = FFixture::Hit(Thrower, Keeper, 1000);
        Flight.Payload.EffectId = Flight.EffectId;
        Flight.OriginCm = F.Foot(Thrower);
        Flight.Direction = FVector(1, 0, 0);
        Flight.SpeedCmPerSec = 1000;
        Flight.RangeCm = 1200;
        Flight.RadiusCm = 30;
        Flight.AdvancedThroughMs = 1000;
        FAccess::Projectiles(*F.Driver).Add(Flight);
        if (!Fly(*this, F, 1600)) { return false; }
        const TArray<FLDCombatProjectile>& Left = FAccess::Projectiles(*F.Driver);
        const FLDCombatProjectile* Turned = Left.FindByPredicate([&Flight](const FLDCombatProjectile& Row) { return Row.FlightId == Flight.FlightId; });
        if (!TestNotNull(TEXT("The reflected flight flies on"), Turned)) { return false; }
        bGood &= TestTrue(bEndOn ? TEXT("A board met end on sends the flight straight back")
            : TEXT("A 45 degree board turns the flight square off its face"),
            Turned->Direction.Equals(bEndOn ? FVector(-1, 0, 0) : FVector(0, 1, 0), 1e-3)
            || (!bEndOn && Turned->Direction.Equals(FVector(0, -1, 0), 1e-3)));
        bGood &= TestTrue(TEXT("and belongs to the board's keeper now"), Turned->SourceEntity == Keeper.Victim.EntityId);
    }
    return bGood;
}

// Mechanics phase 2 回旋镖 / 乒乓: a returning flight that runs out of pierce on a body turns home from there (it used to end),
// with its launch pierces again for the way back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2ReturnOnBodyTest, "Lockdown.Rules.Combat.MechanicsPhase2.ReturnOnBody",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2ReturnOnBodyTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Near = F.AddBody(), Far = F.AddBody();
    F.Place(Caster, 0, 0);
    F.Place(Near, 200, 0);
    F.Place(Far, 400, 0);
    FLDCombatProjectile Flight;
    Flight.EffectId = FGuid::NewGuid();
    Flight.FlightId = FGuid::NewGuid();
    Flight.SourceBody = Caster;
    Flight.SourceEntity = Flight.CreditOwner = Caster.Victim.EntityId;
    Flight.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
    Flight.Payload = FFixture::Hit(Caster, Near, 1000);
    Flight.Payload.EffectId = Flight.EffectId;
    Flight.Payload.Source = Flight.Source;
    Flight.OriginCm = F.Foot(Caster);
    Flight.Direction = FVector(1, 0, 0);
    Flight.SpeedCmPerSec = 1000;
    Flight.RangeCm = 1000;
    Flight.RadiusCm = 30;
    Flight.AdvancedThroughMs = 1000;
    Flight.bReturn = true;
    Flight.PierceRemaining = Flight.PierceAtLaunch = 1;
    FAccess::Projectiles(*F.Driver).Add(Flight);
    if (!Fly(*this, F, 1450)) { return false; }
    const FLDCombatProjectile* Back = FAccess::Projectiles(*F.Driver).FindByPredicate(
        [&Flight](const FLDCombatProjectile& Row) { return Row.FlightId == Flight.FlightId; });
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    bool bGood = TestTrue(TEXT("It pierces the near body and stops on the far one"),
        Pending.ContainsByPredicate([&Near](const FLDCombatHit& Hit) { return Hit.Target == Near; })
        && Pending.ContainsByPredicate([&Far](const FLDCombatHit& Hit) { return Hit.Target == Far; }));
    if (!TestNotNull(TEXT("The stopped flight is still flying"), Back)) { return false; }
    bGood &= TestTrue(TEXT("turned home from the body it stopped on"), Back->bReturned && Back->Direction.Equals(FVector(-1, 0, 0), 1e-3)
        && FMath::IsNearlyEqual(Back->OriginCm.X, F.Foot(Far).X, 60.));
    bGood &= TestEqual(TEXT("with its launch pierce again for the way back (乒乓 per leg)"), Back->PierceRemaining, 1);
    return bGood;
}

// Mechanics phase 2 反弹板 on its owner's own flights: a board turns its owner's flight of another release about its face too
// (straight back end on, COMBAT.BoardEdgeOnRatio), and that flight stays its owner's whole and never strikes its owner. A board
// never turns the same flight again while the flight still touches it: the mirror cases fly 50 cm below the board's centre, so
// the mirror sends them back across its disc. An enemy flight still turns as the board's owner's, at ReflectKeepBp.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2OwnBoardReflectTest, "Lockdown.Rules.Combat.MechanicsPhase2.OwnBoardReflect",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2OwnBoardReflectTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    enum class ECase { OwnMirror, OwnEndOn, EnemyMirror };
    bool bGood = true;
    for (const ECase Case : {ECase::OwnMirror, ECase::OwnEndOn, ECase::EnemyMirror})
    {
        const bool bEndOn = Case == ECase::OwnEndOn, bEnemy = Case == ECase::EnemyMirror;
        const FString Label = bEnemy ? TEXT("Enemy flight: ") : bEndOn ? TEXT("Own flight end on: ") : TEXT("Own flight: ");
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Thrower = F.AddBody(), Keeper = F.AddBody();
        F.Place(Thrower, 0, 0);
        F.Place(Keeper, 900, 900);
        const FLDCombatBodyRef BoardOwner = bEnemy ? Keeper : Thrower;
        FLDCombatBag& Board = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
        // Another release of the board's owner set it.
        Board.Payload = FFixture::Hit(BoardOwner, BoardOwner, 0);
        Board.ObservedKey = FGuid::NewGuid();
        Board.bEscort = Board.bReflect = true;
        Board.CentreCm = F.Foot(Thrower) + FVector(400, 0, 0);
        // A face at 45 degrees (its normal (-1, 1)): a flight along +X leaves along +Y; end on, straight back along -X.
        Board.Along = bEndOn ? FVector(1, 0, 0) : FVector(1, 1, 0).GetSafeNormal();
        Board.BodyRadiusCm = 60;
        Board.HpP2 = 12000;
        Board.ExpiresAtMs = 30000;
        const FGuid BoardKey = Board.ObservedKey;
        FLDCombatProjectile Flight;
        Flight.EffectId = FGuid::NewGuid();
        Flight.FlightId = FGuid::NewGuid();
        Flight.SourceBody = Thrower;
        Flight.SourceEntity = Flight.CreditOwner = Thrower.Victim.EntityId;
        Flight.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
        Flight.Payload = FFixture::Hit(Thrower, Keeper, 1000);
        Flight.Payload.EffectId = Flight.EffectId;
        Flight.Payload.DeliveryScaleBp = 10000;
        Flight.OriginCm = F.Foot(Thrower) + FVector(0, bEndOn ? 0. : -50., 0);
        Flight.Direction = FVector(1, 0, 0);
        Flight.SpeedCmPerSec = 1000;
        Flight.RangeCm = 1200;
        Flight.RadiusCm = 30;
        Flight.AdvancedThroughMs = 1000;
        FAccess::Projectiles(*F.Driver).Add(Flight);
        const auto Flying = [&F, &Flight]()
        {
            return FAccess::Projectiles(*F.Driver).FindByPredicate([&Flight](const FLDCombatProjectile& Row) { return Row.FlightId == Flight.FlightId; });
        };
        // It meets the board's disc 325 cm out (310 cm end on).
        if (!Fly(*this, F, 1330)) { return false; }
        const FLDCombatProjectile* Turned = Flying();
        if (!TestNotNull(*(Label + TEXT("the turned flight flies on")), Turned)) { return false; }
        const FVector Out = bEndOn ? FVector(-1, 0, 0) : FVector(0, 1, 0);
        bGood &= TestTrue(Label + (bEndOn ? TEXT("a board met end on sends it straight back") : TEXT("the board turns it about its face")),
            Turned->Direction.Equals(Out, 1e-3));
        bGood &= TestEqual(Label + TEXT("one reflection"), Turned->Reflections, 1);
        bGood &= TestTrue(Label + TEXT("the flight remembers the board that turned it"), Turned->LastBoardKey == BoardKey);
        if (bEnemy)
        {
            bGood &= TestTrue(Label + TEXT("it belongs to the board's keeper now, at the reflect share"), Turned->SourceEntity == Keeper.Victim.EntityId
                && Turned->Payload.DeliveryScaleBp == ALDCombatDirector::ReflectKeepBp);
        }
        else
        {
            bGood &= TestTrue(Label + TEXT("it stays its owner's whole"), Turned->SourceEntity == Thrower.Victim.EntityId
                && Turned->CreditOwner == Thrower.Victim.EntityId && Turned->Payload.SourceEntity == Thrower.Victim.EntityId
                && Turned->Payload.DeliveryScaleBp == 10000 && Turned->Payload.EffectId == Flight.EffectId);
        }
        // The next tick it still touches the board (the mirror heads back across its disc): it is not turned again.
        if (!Fly(*this, F, 1346)) { return false; }
        Turned = Flying();
        if (!TestNotNull(*(Label + TEXT("the flight flies on the next tick")), Turned)) { return false; }
        bGood &= TestTrue(Label + TEXT("the same board does not turn it again on the next tick"), Turned->Reflections == 1
            && Turned->Direction.Equals(Out, 1e-3));
        if (!Fly(*this, F, 1700)) { return false; }
        Turned = Flying();
        if (!TestNotNull(*(Label + TEXT("the flight is still flying past the board")), Turned)) { return false; }
        bGood &= TestTrue(Label + TEXT("nor once it flies on past it"), Turned->Reflections == 1 && Turned->Direction.Equals(Out, 1e-3));
        if (!bEnemy)
        {
            bGood &= TestFalse(Label + TEXT("the turned flight never strikes its own thrower"), FAccess::PendingHits(*F.Driver).ContainsByPredicate(
                [&Thrower](const FLDCombatHit& Hit) { return Hit.Target == Thrower; }));
        }
    }
    return bGood;
}

// Mechanics phase 2 弹弹乐: a flight with bounces left turns off any standing wall a player raised, its owner's own (of another
// release) or an enemy's, mirrored on the wall's face and spending one bounce; with none left the same wall stops it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2BounceOffRaisedWallsTest, "Lockdown.Rules.Combat.MechanicsPhase2.BounceOffRaisedWalls",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2BounceOffRaisedWallsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = true;
    for (const bool bEnemyWall : {false, true})
    {
        const FString Label = bEnemyWall ? TEXT("An enemy's wall: ") : TEXT("Its owner's own wall: ");
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef Thrower = F.AddBody(), Enemy = F.AddBody();
        F.Place(Thrower, 0, 0);
        F.Place(Enemy, -900, 900);
        const FLDCombatBodyRef Builder = bEnemyWall ? Enemy : Thrower;
        FLDCombatBag& Wall = FAccess::Bags(*F.Driver).AddDefaulted_GetRef();
        Wall.Payload = FFixture::Hit(Builder, Builder, 0);
        Wall.Payload.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
        Wall.ObservedKey = FGuid::NewGuid();
        // A standing wall along Y through x = 400.
        Wall.CentreCm = F.Foot(Thrower) + FVector(400, 0, 0);
        Wall.Along = FVector(0, 1, 0);
        Wall.HalfLengthCm = 220;
        Wall.BodyRadiusCm = 30;
        Wall.BlastRadiusCm = 220;
        Wall.HpP2 = 100000;
        Wall.ExpiresAtMs = 20000;
        bGood &= TestTrue(Label + TEXT("the wall stands"), Wall.bRisen);
        const FVector In = FVector(2, 1, 0).GetSafeNormal();
        const auto Launch = [&F, &Thrower, &Enemy, &In](int32 Bounces, double OffsetY)
        {
            FLDCombatProjectile Flight;
            Flight.EffectId = FGuid::NewGuid();
            Flight.FlightId = FGuid::NewGuid();
            Flight.SourceBody = Thrower;
            Flight.SourceEntity = Flight.CreditOwner = Thrower.Victim.EntityId;
            Flight.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
            Flight.Payload = FFixture::Hit(Thrower, Enemy, 1000);
            Flight.Payload.EffectId = Flight.EffectId;
            Flight.OriginCm = F.Foot(Thrower) + FVector(0, OffsetY, 0);
            Flight.Direction = In;
            Flight.SpeedCmPerSec = 1000;
            Flight.RangeCm = 1200;
            Flight.RadiusCm = 30;
            Flight.AdvancedThroughMs = 1000;
            Flight.WallBounces = Bounces;
            FAccess::Projectiles(*F.Driver).Add(Flight);
            return Flight.FlightId;
        };
        const FGuid Bouncing = Launch(1, 0.), Spent = Launch(0, 40.);
        const auto Flying = [&F](const FGuid& Id)
        { return FAccess::Projectiles(*F.Driver).FindByPredicate([&Id](const FLDCombatProjectile& Row) { return Row.FlightId == Id; }); };
        // Both reach the wall's face (x = 340 for their centres) about 380 cm out.
        if (!Fly(*this, F, 1400)) { return false; }
        const FLDCombatProjectile* Turned = Flying(Bouncing);
        if (!TestNotNull(*(Label + TEXT("the bouncing flight flies on")), Turned)) { return false; }
        bGood &= TestTrue(Label + TEXT("it turns off the face, mirrored"), Turned->Direction.Equals(FVector(-2, 1, 0).GetSafeNormal(), 1e-3));
        bGood &= TestEqual(Label + TEXT("spending its bounce"), Turned->WallBounces, 0);
        bGood &= TestTrue(Label + TEXT("and stays its thrower's"), Turned->SourceEntity == Thrower.Victim.EntityId);
        bGood &= TestNull(*(Label + TEXT("a flight with no bounce left is stopped by the same wall")), Flying(Spent));
        // Heading away from the face, it is not turned again.
        if (!Fly(*this, F, 1420)) { return false; }
        Turned = Flying(Bouncing);
        bGood &= TestTrue(Label + TEXT("it is not turned again as it leaves"), Turned && Turned->Direction.Equals(FVector(-2, 1, 0).GetSafeNormal(), 1e-3));
    }
    return bGood;
}

// Mechanics phase 2 筑墙: a body knocked into a wall's line while it rises (COMBAT.WallRiseSec) never ends inside the wall. The
// rising wall already holds a body pushed at it off its footprint; a body it was set on walks through it, and when it stands is
// shouldered (COMBAT.WallShoulderSec) out to the face nearer its feet. Driven through the authority's motion and Effects steps.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMechanicsPhase2WallRiseKnockTest, "Lockdown.Rules.Combat.MechanicsPhase2.WallRiseKnock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMechanicsPhase2WallRiseKnockTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true, true)) { return false; }
    const FLDDemoGrammarParameters& Grammar = F.Catalog->Get().Parameters.Grammar;
    const FLDCombatBodyRef Owner = F.AddBody(), Held = F.AddBody(), Crossed = F.AddBody(), Through = F.AddBody();
    // The wall stands on the line x = 300 (along Y). Held starts west of it, off its footprint; Crossed and Through stand on its
    // west half when it is set.
    F.Place(Owner, 0, 0);
    F.Place(Held, 150, -150);
    F.Place(Crossed, 285, 0);
    F.Place(Through, 285, 150);
    const TCHAR* Host = TEXT("craft_q_ground");
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Host);
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!InstallCards(*this, F, Owner, 6, {{TEXT("build_wall"), ELDCardTargetKind::Skill, FName(Host)}})
        || !ActiveTerms(*this, F, Host, Terms)
        || !TestTrue(TEXT("The wall host compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Owner).AttributeProjection, Source, Terms, Error)))
    { return false; }
    TArray<TPair<FLDCombatBodyRef, ALDCharacter*>> Moving;
    // Every body steps through the authority's motion, the wall's owner standing still.
    for (const FLDCombatBodyRef& Ref : {Owner, Held, Crossed, Through})
    {
        if (!TestTrue(TEXT("Movement configures: ") + Error, F.Actor(Ref).ConfigureDemoMovement(*F.Catalog, Error))) { return false; }
        Moving.Emplace(Ref, &F.Actor(Ref));
    }
    if (!TestTrue(TEXT("The authority's motion starts: ") + Error, FAccess::BeginAuthorityMotion(*F.World, *F.Mode, Moving, Error))) { return false; }
    int64 EndMs = 0;
    const auto StepTo = [&](int64 UntilMs)
    {
        while (EndMs < UntilMs)
        {
            EndMs += 30;
            if (!FAccess::StepAuthorityMotion(*F.World, *F.Mode, *F.Driver, Moving, EndMs, Error)) { return false; }
        }
        return true;
    };
    if (!TestTrue(TEXT("The bodies stand: ") + Error, StepTo(60))) { return false; }
    {
        F.Now(EndMs);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Ability;
        Action.Source = Source;
        Action.TargetPoint = F.Foot(Owner) + FVector(300, 0, 0);
        FLDCombatHit Hit = FFixture::Hit(Owner, Owner, 1000);
        Hit.Source = Source;
        Hit.CastLedger = MakeShared<FLDCombatCastLedger>();
        bool bHandled = false;
        if (!TestTrue(TEXT("The wall is raised: ") + Error, FAccess::Delivery(*F.Driver, F.Body(Owner), Terms.Values, Terms.Target, Action, Hit,
            EndMs, bHandled, Error))) { return false; }
    }
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    if (!TestEqual(TEXT("One wall"), Bags.Num(), 1)) { return false; }
    const FVector Centre = Bags[0].CentreCm;
    const int64 RiseUntilMs = Bags[0].RiseUntilMs;
    bool bGood = TestTrue(TEXT("It is rising"), !Bags[0].bRisen && RiseUntilMs == EndMs + Grammar.WallRiseMs && Grammar.WallRiseMs > 0);
    bGood &= TestTrue(TEXT("Its line runs along Y through x = 300"), FMath::Abs(Bags[0].Along.X) < 1e-3
        && FVector::Dist2D(Centre, F.Foot(Owner) + FVector(300, 0, 0)) < 5.);
    bGood &= TestTrue(TEXT("The bodies it was set on walk through it; the one off it does not"),
        Bags[0].Ghosts.Contains(TWeakObjectPtr<ALDCharacter>(&F.Actor(Crossed))) && Bags[0].Ghosts.Contains(TWeakObjectPtr<ALDCharacter>(&F.Actor(Through)))
        && !Bags[0].Ghosts.Contains(TWeakObjectPtr<ALDCharacter>(&F.Actor(Held))));
    // During the rise each is knocked east across or onto the line: Held 400 cm at it, Crossed 40 cm (it ends just east of the
    // centre line, still on the footprint), Through 220 cm (out past the east face).
    if (!TestTrue(TEXT("The rise goes on: ") + Error, StepTo(90))) { return false; }
    struct FKnock { FLDCombatBodyRef Body; double Cm; };
    for (const FKnock& Each : {FKnock{Held, 400.}, FKnock{Crossed, 40.}, FKnock{Through, 220.}})
    {
        FLDCombatHit Push = FFixture::Hit(Owner, Each.Body, 0);
        Push.Source = Push.KnockbackSource = SourceOf(ELDCombatSourceKind::Learned, TEXT("craft_q_directional"));
        Push.KnockbackCm = Each.Cm;
        Push.KnockbackMs = 200;
        Push.bKnockbackFromAnchor = true;
        Push.KnockbackAnchorCm = F.Foot(Each.Body) - FVector(100, 0, 0);
        FAccess::PendingHits(*F.Driver).Add(Push);
    }
    const int64 ShoulderMs = Grammar.WallShoulderMs > 0 ? Grammar.WallShoulderMs : 120;
    if (!TestTrue(TEXT("The pushes, the rise and the shoulder run: ") + Error, StepTo(RiseUntilMs + ShoulderMs + 450))) { return false; }
    bGood &= TestTrue(TEXT("The wall stands"), Bags.Num() == 1 && Bags[0].bRisen);
    const auto Off = [&F, &Centre](const FLDCombatBodyRef& Ref) { return F.Foot(Ref).X - Centre.X; };
    const auto Reach = [&F, &Bags](const FLDCombatBodyRef& Ref)
    { return (Bags.IsEmpty() ? 30. : Bags[0].BodyRadiusCm) + F.Actor(Ref).GetCapsuleComponent()->GetScaledCapsuleRadius(); };
    bGood &= TestTrue(FString::Printf(TEXT("A body pushed at the rising wall is held off its west face (off %.1f, reach %.1f)"), Off(Held), Reach(Held)),
        Off(Held) <= -Reach(Held) + 2.);
    bGood &= TestTrue(FString::Printf(TEXT("A body pushed just past the centre line while it rose is shouldered out of its east face (off %.1f, reach %.1f)"),
        Off(Crossed), Reach(Crossed)), Off(Crossed) >= Reach(Crossed) - 2.);
    bGood &= TestTrue(FString::Printf(TEXT("A body pushed through it while it rose ends past its east face (off %.1f, reach %.1f)"),
        Off(Through), Reach(Through)), Off(Through) >= Reach(Through) - 2.);
    bGood &= TestTrue(TEXT("No body is left walking through the standing wall"), Bags.Num() == 1 && Bags[0].Ghosts.IsEmpty());
    return bGood;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundTouchOnceTest, "Lockdown.Rules.DemoBuildPrimitives.GroundTouchOncePerTick",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGroundTouchOnceTest::RunTest(const FString&)
{
    // 火地面多次触发: two overlapping fire floors of one owner touch a body once per tick period; another owner's still counts.
    TArray<FLDGroundTouch> Touches;
    const FGuid Owner=FGuid::NewGuid(), Other=FGuid::NewGuid();
    const uint8 Fire=uint8(ELDGroundStateKind::Fire), Field=uint8(ELDGroundStateKind::Field);
    TestTrue(TEXT("The first floor's tick lands"), LDCombatElements::TakeGroundTouch(Touches,Owner,Fire,1000,500));
    TestFalse(TEXT("The overlapping floor of the same owner on the same tick does not"), LDCombatElements::TakeGroundTouch(Touches,Owner,Fire,1000,500));
    TestFalse(TEXT("Nor one ticking inside the same period"), LDCombatElements::TakeGroundTouch(Touches,Owner,Fire,1300,500));
    TestTrue(TEXT("Another owner's floor lands on its own"), LDCombatElements::TakeGroundTouch(Touches,Other,Fire,1300,500));
    TestTrue(TEXT("Another kind of the same owner lands on its own"), LDCombatElements::TakeGroundTouch(Touches,Owner,Field,1300,500));
    TestTrue(TEXT("The next period's tick lands again"), LDCombatElements::TakeGroundTouch(Touches,Owner,Fire,1500,500));
    TestTrue(TEXT("Old touches are pruned"), Touches.Num()<=3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDeathSightTest, "Lockdown.Rules.DemoBuildPrimitives.DeathSightHolds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDeathSightTest::RunTest(const FString&)
{
    // 死亡保留视野: the fallen life sees from where it fell for three seconds, then never again; a respawn starts afresh.
    FLDDeathSight Sight;
    const FVector Fell(100, 200, 0);
    TestFalse(TEXT("A living sample holds nothing"), Sight.Observe(true, 3, Fell, 10.));
    TestTrue(TEXT("The death holds the sight"), Sight.Observe(false, 3, FVector::ZeroVector, 10.5));
    TestTrue(TEXT("At the fallen spot"), Sight.FootCm.Equals(Fell));
    TestTrue(TEXT("Still just before three seconds"), Sight.Observe(false, 3, FVector::ZeroVector, 10.5 + FLDDeathSight::Seconds - .01));
    TestFalse(TEXT("Gone at three seconds"), Sight.Observe(false, 3, FVector::ZeroVector, 10.5 + FLDDeathSight::Seconds));
    TestFalse(TEXT("And it never comes back for that life"), Sight.Observe(false, 3, FVector::ZeroVector, 10.5));
    TestFalse(TEXT("Another life's death without a living sample holds nothing"), Sight.Observe(false, 4, FVector::ZeroVector, 20.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBossFrenzyStageTest, "Lockdown.Rules.DemoBuildPrimitives.BossFrenzyStage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBossFrenzyStageTest::RunTest(const FString&)
{
    // 厨子狂暴: full and lightly hurt stay calm; each threshold of health lost adds a stage, and the stages only grow.
    const int64 Max=550000;
    TestEqual(TEXT("Full health: calm"), int32(LDMonsterRules::BossFrenzyStage(Max,Max)), 0);
    TestEqual(TEXT("Above 70%: calm"), int32(LDMonsterRules::BossFrenzyStage(Max*71/100,Max)), 0);
    TestEqual(TEXT("At 70%: first stage"), int32(LDMonsterRules::BossFrenzyStage(Max*70/100,Max)), 1);
    TestEqual(TEXT("At 40%: second"), int32(LDMonsterRules::BossFrenzyStage(Max*40/100,Max)), 2);
    TestEqual(TEXT("At 15%: third"), int32(LDMonsterRules::BossFrenzyStage(Max*15/100,Max)), 3);
    TestEqual(TEXT("Nearly dead: third"), int32(LDMonsterRules::BossFrenzyStage(1,Max)), 3);
    TestEqual(TEXT("No maximum: calm"), int32(LDMonsterRules::BossFrenzyStage(0,0)), 0);
    bool bGrowing=true;
    for (int32 I=1;I<3;++I)
    {
        bGrowing&=LDMonsterRules::FrenzyAttackSpeedBp[I]>LDMonsterRules::FrenzyAttackSpeedBp[I-1]
            && LDMonsterRules::FrenzyAttackBp[I]>LDMonsterRules::FrenzyAttackBp[I-1]
            && LDMonsterRules::FrenzyMoveSpeedBp[I]>LDMonsterRules::FrenzyMoveSpeedBp[I-1]
            && LDMonsterRules::FrenzyAtBp[I]<LDMonsterRules::FrenzyAtBp[I-1];
    }
    TestTrue(TEXT("Each stage is wilder than the one before"), bGrowing);
    return true;
}
#endif
