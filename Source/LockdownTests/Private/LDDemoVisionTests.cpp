#include "LDVisionTestParameters.h"
#include "Vision/LDViewTypes.h"
#include "Combat/LDCombatElements.h"
#include "Vision/LDVisionDirector.h"
#include "Vision/LDWorldViewRelay.h"
#include "UI/LDHUDModel.h"
#include "Character/LDFlightTrailComponent.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapDefinition.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Misc/AutomationTest.h"
#include "LDTestWorld.h"
#include "UObject/CoreNet.h"
#include "UObject/UnrealType.h"
#include "Algo/Reverse.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
// Named scope keeps these fixtures and tests unique inside unity translation units.
namespace LDDemoVisionTests
{
namespace
{
FLDWorldRevision DemoRevision()
{
    FLDWorldRevision Revision;
    Revision.MapId = TEXT("demo_world");
    Revision.LayoutRevision = 1;
    Revision.GeometryRevision = 1;
    return Revision;
}

int32 CoverageCellAt(const FLDSightGeometry& Sight, double X, double Y)
{
    const FBox2D& Bounds = Sight.CoverageBounds();
    const FVector2D Span = Bounds.GetSize();
    const int32 Column = FMath::FloorToInt32((X - Bounds.Min.X) * LDObservation::CoverageWidth / Span.X);
    const int32 Row = FMath::FloorToInt32((Y - Bounds.Min.Y) * LDObservation::CoverageHeight / Span.Y);
    return Row * LDObservation::CoverageWidth + Column;
}

FLDObservedUnitView ContenderUnit(uint32 Epoch = 1)
{
    FLDObservedUnitView Unit;
    Unit.Handle = FGuid::NewGuid();
    Unit.ObservationEpoch = Epoch;
    Unit.StateRevision = 1;
    Unit.AuthorizedFieldMask = LDObservation::ContenderFields;
    Unit.Kind = ELDObservedUnitKind::Contender;
    Unit.Presentation = 2;
    Unit.FeetCm = FVector(100, -200, 2);
    Unit.Facing = 1234;
    Unit.ContenderId = FGuid::NewGuid();
    Unit.Level = 3;
    Unit.GrowPct = 24;
    Unit.Health.CurrentP2 = 45000;
    Unit.Health.MaxP2 = 60000;
    Unit.MomentumBar = 85;
    FLDObservedStatus Root;
    Root.StatusId = uint8(ELDDemoStatusId::Root);
    Root.ExpiresAtServerMs = 12345;
    Unit.Statuses.Add(Root);
    Unit.Actives.Abilities[0] = uint8(ELDDemoAbilityId::CraftQTargeted);
    Unit.Actives.Abilities[1] = uint8(ELDDemoAbilityId::CraftWGround);
    Unit.Actives.Abilities[2] = uint8(ELDDemoAbilityId::CraftEDirectional);
    return Unit;
}

FLDObservedUnitView CampUnit(uint32 Epoch = 1)
{
    FLDObservedUnitView Unit;
    Unit.Handle = FGuid::NewGuid();
    Unit.ObservationEpoch = Epoch;
    Unit.StateRevision = 1;
    Unit.AuthorizedFieldMask = LDObservation::CampFields;
    Unit.Kind = ELDObservedUnitKind::CampMember;
    Unit.CreatureId = uint8(ELDDemoMonsterId::MonsterScavenger);
    Unit.FeetCm = FVector(-800, 900, 2);
    Unit.Health.CurrentP2 = 20000;
    Unit.Health.MaxP2 = 26000;
    FLDObservedStatus Returning;
    Returning.StatusId = uint8(ELDDemoStatusId::CampReturning);
    Unit.Statuses.Add(Returning);
    return Unit;
}

FLDWorldView ActiveFrame(uint32 Match, uint32 Generation, uint32 Revision)
{
    FLDWorldView View;
    View.Schema = LDObservation::Schema;
    View.MatchGeneration = Match;
    View.ObserverLife = 1;
    View.Generation = Generation;
    View.Revision = Revision;
    const FLDWorldRevision World = DemoRevision();
    View.WorldMapId = World.MapId;
    View.WorldLayoutRevision = World.LayoutRevision;
    View.WorldGeometryRevision = World.GeometryRevision;
    View.SampledAtServerSec = 12.5;
    View.Footprint.SourceStatus = ELDObservationSource::ActiveBody;
    View.Footprint.SourceFeetCm = FVector(0, 0, 2);
    View.Footprint.RadiusCm = 1400;
    View.Footprint.CurrentBits.Init(0, LDObservation::CoverageBytes);
    return View;
}

FLDObservedUnitTermination Death(const FLDObservedUnitView& Unit, uint32 Generation, uint32 Sequence)
{
    FLDObservedUnitTermination Termination;
    Termination.Handle = Unit.Handle;
    Termination.ObservationEpoch = Unit.ObservationEpoch;
    Termination.Generation = Generation;
    Termination.TerminationSequence = Sequence;
    Termination.OccurredAtServerMs = 4000;
    return Termination;
}

FLDObservedCatalog TestCatalog()
{
    FLDObservedCatalog Catalog;
    Catalog.MaxLevel = 16;
    Catalog.Creatures.Add(uint8(ELDDemoMonsterId::MonsterScavenger));
    Catalog.Creatures.Add(uint8(ELDDemoMonsterId::MonsterGuardian));
    for (const ELDDemoAbilityId Id : {
        ELDDemoAbilityId::CraftQTargeted, ELDDemoAbilityId::CraftWGround, ELDDemoAbilityId::CraftEDirectional})
    {
        Catalog.Abilities.Add(uint8(Id));
    }
    return Catalog;
}

template<typename TWire>
bool Wire(TWire& Value, TWire& Out, int64* Bytes = nullptr)
{
    FNetBitWriter Writer(nullptr, 1 << 20);
    bool bOk = true;
    Value.NetSerialize(Writer, nullptr, bOk);
    if (!bOk || Writer.IsError()) { return false; }
    if (Bytes) { *Bytes = Writer.GetNumBytes(); }
    FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());
    Out = TWire();
    Out.NetSerialize(Reader, nullptr, bOk);
    return bOk && !Reader.IsError();
}

template<typename TWire>
bool Encodes(TWire Value)
{
    TWire Out;
    return Wire(Value, Out);
}

FLDDemoRational Whole(int64 Value)
{
    FLDDemoRational Rational;
    Rational.Numerator = Value;
    Rational.Denominator = 1;
    return Rational;
}

FLDDemoWorldPoint Ground(int64 X, int64 Y)
{
    FLDDemoWorldPoint Point;
    Point.X = Whole(X);
    Point.Y = Whole(Y);
    Point.Z = Whole(0);
    return Point;
}

// West-east wall x[-100,100], y[-1000,1000]; low stall north of it does not block sight.
FLDDemoWorldGeometry TestGeometry()
{
    FLDDemoWorldGeometry Geometry;
    Geometry.MapId = TEXT("demo_world");
    Geometry.LayoutRevision = 1;
    Geometry.GeometryRevision = 1;
    FLDDemoWorldSurface Surface;
    Surface.Id = TEXT("demo_ground");
    Surface.MinCm = Ground(-5000, -5000);
    Surface.MaxCm = Ground(5000, 5000);
    Geometry.Surfaces.Add(Surface);
    Geometry.SightSampleHeightCm = Whole(120);
    Geometry.LevelStepCm = Whole(150);
    FLDDemoWorldBlocker Wall;
    Wall.Id = TEXT("wall");
    Wall.SurfaceId = Surface.Id;
    Wall.PolygonCm = {Ground(-100, -1000), Ground(100, -1000), Ground(100, 1000), Ground(-100, 1000)};
    Wall.HeightCm = Whole(600);
    Wall.BlocksMovement = true;
    Wall.BlocksSight = true;
    Geometry.Blockers.Add(Wall);
    FLDDemoWorldBlocker Stall;
    Stall.Id = TEXT("stall");
    Stall.SurfaceId = Surface.Id;
    Stall.PolygonCm = {Ground(-1500, 1500), Ground(-1300, 1500), Ground(-1300, 1700), Ground(-1500, 1700)};
    Stall.HeightCm = Whole(80);
    Stall.BlocksMovement = true;
    Stall.BlocksSight = false;
    Geometry.Blockers.Add(Stall);
    return Geometry;
}

FLDObservedTarget Target(const FVector& Foot, ELDVictimKind Kind = ELDVictimKind::Contender)
{
    FLDObservedTarget Out;
    Out.Body.Victim.Kind = Kind;
    Out.Body.Victim.EntityId = FGuid::NewGuid();
    Out.Body.Victim.Life = 1;
    Out.Body.BodyIdentity = FGuid::NewGuid();
    Out.FootCm = Foot;
    Out.Presented = Kind == ELDVictimKind::Contender ? ContenderUnit() : CampUnit();
    Out.Presented.Handle.Invalidate();
    Out.Presented.ObservationEpoch = 0;
    Out.Presented.StateRevision = 0;
    Out.Presented.FeetCm = Foot;
    if (Kind == ELDVictimKind::Contender) { Out.Presented.ContenderId = Out.Body.Victim.EntityId; }
    return Out;
}

FLDMoveIdentity Move(uint32 Order, uint32 Epoch = 0)
{
    FLDMoveIdentity Identity;
    Identity.Match = 7;
    Identity.Life = 1;
    Identity.Order = Order;
    Identity.Epoch = Epoch;
    return Identity;
}

bool HasReason(const TArray<FLDObservedClear>& Cleared, const FGuid& Handle, ELDObservedClearReason Reason)
{
    return Cleared.ContainsByPredicate([&Handle, Reason](const FLDObservedClear& Clear) { return Clear.Handle == Handle && Clear.Reason == Reason; });
}

// Contender units carry their public ContenderId, so fixtures follow a target without relying on frame order.
FLDObservedUnitView UnitOf(const TArray<FLDObservedUnitView>& Units, const FLDObservedTarget& Of)
{
    const FLDObservedUnitView* Found = Units.FindByPredicate([&Of](const FLDObservedUnitView& Unit) { return Unit.ContenderId == Of.Body.Victim.EntityId; });
    return Found ? *Found : FLDObservedUnitView();
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionCodecTest, "Lockdown.Rules.DemoVision.Codec",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionCodecTest::RunTest(const FString& Parameters)
{
    // FVector_NetQuantize10 rounds each component to 0.1 cm.
    constexpr double FeetToleranceCm = 0.05 + UE_KINDA_SMALL_NUMBER;
    FLDWorldView Full = ActiveFrame(7, 3, 41);
    Full.ObserverLife = 5;
    Full.Footprint.SourceFeetCm = FVector(-12.34, 56.78, 2.04);
    LDObservation::SetCoverageBit(Full.Footprint.CurrentBits, 0);
    LDObservation::SetCoverageBit(Full.Footprint.CurrentBits, LDObservation::CoverageCells - 1);
    for (int32 Index = 0; Index < LDObservation::MaxUnits; ++Index)
    {
        FLDObservedUnitView Unit = Index % 2 ? CampUnit(Index + 1) : ContenderUnit(Index + 1);
        // Distinct per unit, and the revision never equals the epoch, so dropped or swapped fields cannot pass.
        Unit.StateRevision = uint32(1000 + Index);
        Unit.FeetCm = FVector(100.37 + Index * 211, -200.62 - Index * 97, 2.04);
        Unit.Facing = uint16(1234 + Index);
        Full.Units.Add(Unit);
    }
    for (uint32 Sequence = 1; Sequence <= uint32(LDObservation::MaxTerminations); ++Sequence)
    { Full.RecentTerminations.Add(Death(ContenderUnit(100 + Sequence), 3, Sequence)); }
    Full.RecentTerminations[0].RecentReaction = uint8(ELDCombatReaction::Fog);
    Full.RecentTerminations[0].RecentReactionElement = uint8(ELDCombatElement::Water);
    Full.RecentTerminations[0].RecentReactionAgeMs = 12;
    Full.RecoveryOrbs.Add({11, FVector(-1250.4, 840.7, 0.0)});
    Full.RecoveryOrbs.Add({27, FVector(2100.2, -630.5, 50.0), ELDFieldPickupKind::Damage});
    Full.OwnRuneFlags = LDObservation::RuneSightFlag | LDObservation::RuneStealthBrokenFlag;
    Full.WitnessedEmptyCamps = {FName(TEXT("h08")), FName(TEXT("l10")), FName(TEXT("e01"))};
    for (int32 Index = 0; Index < LDObservation::MaxIncomingLocks; ++Index)
    { Full.IncomingLocks.Add({Full.Units[Index * 2].Handle, uint32(250 + Index), uint8(16 + Index)}); }
    Full.Units[0].AuthorizedFieldMask |= LDObservation::DummyHitDamage;
    Full.Units[0].RecentHitId = FGuid::NewGuid();
    Full.Units[0].RecentHitAgePlusOneMs = 1;
    Full.Units[0].HitLook = ELDObservedHitLook::Fire;
    Full.Units[0].DummyHitDamageP2 = 6754;
    // A test field monster dummy under infinite life carries its hit number too.
    Full.Units[3].AuthorizedFieldMask |= LDObservation::DummyHitDamage;
    Full.Units[3].RecentHitId = FGuid::NewGuid();
    Full.Units[3].RecentHitAgePlusOneMs = 1;
    Full.Units[3].DummyHitDamageP2 = 1234;
    Full.Units[0].ActionCue = ELDObservedActionCue::Cast;
    Full.Units[0].ActionCueAgeMs = 40;
    Full.Units[0].ActionCueImpactDelayMs = 300;
    Full.Units[0].CueFlags = LDObservation::CommitWindup | LDObservation::ProtoAgencyGuard;
    Full.OwnProtoFlags = LDObservation::ProtoAgencyGuard;
    FLDWorldView Read;
    int64 Bytes = 0;
    TestTrue(TEXT("Bounded full view round-trips"), Wire(Full, Read, &Bytes));
    TestTrue(TEXT("Full view stays inside the four-tier 32 KiB capacity"), Bytes > 0 && Bytes < 32768);
    AddInfo(FString::Printf(TEXT("Maximum observation frame: %lld bytes"), Bytes));
    TestEqual(TEXT("Units complete"), Read.Units.Num(), LDObservation::MaxUnits);
    TestEqual(TEXT("Terminations complete"), Read.RecentTerminations.Num(), LDObservation::MaxTerminations);
    TestTrue(TEXT("Authorized recovery orbs round-trip accurately"),
        Read.RecoveryOrbs.Num() == 2
        && Read.RecoveryOrbs[0].Serial == 11 && Read.RecoveryOrbs[0].PositionCm.Equals(Full.RecoveryOrbs[0].PositionCm, FeetToleranceCm)
        && Read.RecoveryOrbs[1].Serial == 27 && Read.RecoveryOrbs[1].PositionCm.Equals(Full.RecoveryOrbs[1].PositionCm, FeetToleranceCm));
    if (Read.RecoveryOrbs.Num() == 2)
    {
        TestTrue(TEXT("Recovery and damage rune kinds survive serialization"),
            Read.RecoveryOrbs[0].Kind == ELDFieldPickupKind::Recovery && Read.RecoveryOrbs[1].Kind == ELDFieldPickupKind::Damage);
    }
    TestEqual(TEXT("Only the owner's rune flags are carried"), Read.OwnRuneFlags, Full.OwnRuneFlags);
    FString RuneError;
    Full.OwnRuneFlags = LDObservation::RuneStealthBrokenFlag;
    TestFalse(TEXT("Broken stealth requires the scouting effect"), LDObservation::ValidateView(Full, RuneError));
    Full.OwnRuneFlags = LDObservation::RuneSightFlag;
    Full.RecoveryOrbs[1].Kind = ELDFieldPickupKind(7);
    TestFalse(TEXT("Invalid pickup types are rejected"), LDObservation::ValidateView(Full, RuneError));
    Full.RecoveryOrbs[1].Kind = ELDFieldPickupKind::Damage;
    TestTrue(TEXT("Witnessed empty camps round-trip in order"), Read.WitnessedEmptyCamps == Full.WitnessedEmptyCamps);
    bool bLocksKept = Read.IncomingLocks.Num() == Full.IncomingLocks.Num();
    for (int32 Index = 0; bLocksKept && Index < Full.IncomingLocks.Num(); ++Index)
    {
        bLocksKept = Read.IncomingLocks[Index].SourceHandle == Full.IncomingLocks[Index].SourceHandle
            && Read.IncomingLocks[Index].RemainingMs == Full.IncomingLocks[Index].RemainingMs
            && Read.IncomingLocks[Index].Ability == Full.IncomingLocks[Index].Ability;
    }
    TestTrue(TEXT("Incoming locks round-trip exactly"), bLocksKept);
    TestTrue(TEXT("Only the struck test targets carry the optional damage number"),
        Read.Units[0].DummyHitDamageP2 == 6754 && Read.Units[1].DummyHitDamageP2 == 0 && Read.Units[3].DummyHitDamageP2 == 1234);
    TestTrue(TEXT("Cue flags and the own prototype flags round-trip"), Read.Units[0].CueFlags == Full.Units[0].CueFlags
        && Read.Units[1].CueFlags == 0 && Read.OwnProtoFlags == Full.OwnProtoFlags);
    TestTrue(TEXT("Coverage is the exact fixed bitmap"), Read.Footprint.CurrentBits == Full.Footprint.CurrentBits
        && LDObservation::CoverageBit(Read.Footprint.CurrentBits, 0) && LDObservation::CoverageBit(Read.Footprint.CurrentBits, LDObservation::CoverageCells - 1)
        && (Read.Footprint.CurrentBits[0] & 1) != 0 && (Read.Footprint.CurrentBits[LDObservation::CoverageBytes - 1] & 0x80) != 0);
    TestTrue(TEXT("World revision identity survives"), Read.WorldMapId == DemoRevision().MapId && Read.WorldLayoutRevision == 1 && Read.WorldGeometryRevision == 1);
    TestTrue(TEXT("Frame cursor identity survives exactly"), Read.Schema == LDObservation::Schema && Read.MatchGeneration == 7 && Read.ObserverLife == 5
        && Read.Generation == 3 && Read.Revision == 41 && Read.SampledAtServerSec == Full.SampledAtServerSec);
    TestTrue(TEXT("Footprint source survives within the quantum"), Read.Footprint.SourceStatus == ELDObservationSource::ActiveBody
        && Read.Footprint.RadiusCm == Full.Footprint.RadiusCm && Read.Footprint.SourceFeetCm.Equals(Full.Footprint.SourceFeetCm, FeetToleranceCm));
    bool UnitsKeepIdentity = Read.Units.Num() == Full.Units.Num();
    for (int32 Index = 0; UnitsKeepIdentity && Index < Full.Units.Num(); ++Index)
    {
        const FLDObservedUnitView& Sent = Full.Units[Index];
        const FLDObservedUnitView& Got = Read.Units[Index];
        UnitsKeepIdentity = Got.Handle == Sent.Handle && Got.ObservationEpoch == Sent.ObservationEpoch && Got.StateRevision == Sent.StateRevision
            && Got.AuthorizedFieldMask == Sent.AuthorizedFieldMask && Got.Kind == Sent.Kind && Got.Presentation == Sent.Presentation
            && Got.Facing == Sent.Facing && Got.FeetCm.Equals(Sent.FeetCm, FeetToleranceCm);
    }
    TestTrue(TEXT("Every unit keeps its opaque handle, epoch, state revision and quantized feet"), UnitsKeepIdentity);
    bool TerminationsKeepIdentity = Read.RecentTerminations.Num() == Full.RecentTerminations.Num();
    for (int32 Index = 0; TerminationsKeepIdentity && Index < Full.RecentTerminations.Num(); ++Index)
    {
        const FLDObservedUnitTermination& Sent = Full.RecentTerminations[Index];
        const FLDObservedUnitTermination& Got = Read.RecentTerminations[Index];
        TerminationsKeepIdentity = Got.Handle == Sent.Handle && Got.ObservationEpoch == Sent.ObservationEpoch && Got.Generation == Sent.Generation
            && Got.TerminationSequence == Sent.TerminationSequence && Got.OccurredAtServerMs == Sent.OccurredAtServerMs && Got.Kind == Sent.Kind
            && Got.RecentReaction == Sent.RecentReaction && Got.RecentReactionElement == Sent.RecentReactionElement
            && Got.RecentReactionAgeMs == Sent.RecentReactionAgeMs;
    }
    TestTrue(TEXT("Every termination keeps its handle, epoch, generation and sequence"), TerminationsKeepIdentity);
    {
        // Corners of the registered Demo world, not a test-local box, must survive the same quantum.
        FString WorldError;
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        TSharedPtr<const FLDDemoWorldGeometry> Registered;
        FVector Low = FVector::ZeroVector, High = FVector::ZeroVector;
        auto ReadRegisteredBounds = [&]() -> bool
        {
            const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
            if (!Definition) { WorldError = TEXT("DA_DemoWorld did not load."); return false; }
            if (!LDDemoEntry::LoadRuntimeContent(Content, WorldError) || !Definition->Read(*Content, Registered, WorldError)) { return false; }
            if (Registered->Surfaces.Num() != 1) { WorldError = TEXT("The Demo world is not a single surface."); return false; }
            return Registered->Surfaces[0].MinCm.ToVector(Low, WorldError) && Registered->Surfaces[0].MaxCm.ToVector(High, WorldError);
        };
        if (!ReadRegisteredBounds())
        {
            AddError(TEXT("The registered Demo world is required for its boundary round trip: ") + WorldError);
        }
        else
        {
            const TArray<FVector> Corners = {Low, High, FVector(Low.X, High.Y, Low.Z), FVector(High.X, Low.Y, High.Z)};
            FLDWorldView Boundary = ActiveFrame(7, 3, 42);
            Boundary.Footprint.SourceFeetCm = High;
            for (int32 Index = 0; Index < Corners.Num(); ++Index)
            {
                FLDObservedUnitView Unit = Index % 2 ? CampUnit(Index + 1) : ContenderUnit(Index + 1);
                Unit.FeetCm = Corners[Index];
                Boundary.Units.Add(Unit);
            }
            FLDWorldView BoundaryRead;
            bool CornersSurvive = Wire(Boundary, BoundaryRead) && BoundaryRead.Units.Num() == Corners.Num()
                && BoundaryRead.Footprint.SourceFeetCm.Equals(High, FeetToleranceCm);
            for (int32 Index = 0; CornersSurvive && Index < Corners.Num(); ++Index)
            {
                CornersSurvive = BoundaryRead.Units[Index].Handle == Boundary.Units[Index].Handle
                    && BoundaryRead.Units[Index].FeetCm.Equals(Corners[Index], FeetToleranceCm);
            }
            TestTrue(TEXT("Registered world boundary corners round-trip within the quantum"), CornersSurvive);
        }
    }
    const FLDObservedUnitView& Contender = Read.Units[0];
    TestTrue(TEXT("Contender whitelist survives exactly"), Contender.ContenderId == Full.Units[0].ContenderId && Contender.Level == 3 && Contender.GrowPct == 24
        && Contender.Health.CurrentP2 == 45000 && Contender.Health.MaxP2 == 60000 && Contender.MomentumBar == 85
        && Contender.Statuses.Num() == 1);
    TestTrue(TEXT("Camp NotApplicable fields stay absent"), Read.Units[1].Level == 0 && Read.Units[1].MomentumBar == 0
        && Read.Units[1].CreatureId == uint8(ELDDemoMonsterId::MonsterScavenger));

    auto Mutated = [&](TFunctionRef<void(FLDWorldView&)> Change)
    {
        FLDWorldView Candidate = ActiveFrame(7, 3, 41);
        Candidate.Units.Add(ContenderUnit());
        Candidate.Units.Add(CampUnit());
        Change(Candidate);
        return Candidate;
    };
    TestTrue(TEXT("Baseline mutation frame encodes"), Encodes(Mutated([](FLDWorldView&) {})));
    TestFalse(TEXT("A dummy damage number without its authorized recent hit is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[0].AuthorizedFieldMask |= LDObservation::DummyHitDamage; V.Units[0].DummyHitDamageP2=2345; })));
    TestFalse(TEXT("Unknown schema refused"), Encodes(Mutated([](FLDWorldView& V) { V.Schema = LDObservation::Schema + 1; })));
    TestFalse(TEXT("The retired schema 1 is refused"), Encodes(Mutated([](FLDWorldView& V) { V.Schema = 1; })));
    TestFalse(TEXT("The retired schema 2 is refused"), Encodes(Mutated([](FLDWorldView& V) { V.Schema = 2; })));
    TestFalse(TEXT("The retired schema 3 is refused"), Encodes(Mutated([](FLDWorldView& V) { V.Schema = 3; })));
    TestFalse(TEXT("The uncompressed schema 5 is refused"), Encodes(Mutated([](FLDWorldView& V) { V.Schema = 5; })));
    TestFalse(TEXT("Capacity is never truncated"), Encodes(Mutated([](FLDWorldView& V)
    { while (V.Units.Num() <= LDObservation::MaxUnits) { V.Units.Add(ContenderUnit()); } })));
    TestFalse(TEXT("Empty camps past the capacity are refused"), Encodes(Mutated([](FLDWorldView& V)
    {
        for (int32 Index = 0; Index <= LDObservation::MaxUnits; ++Index)
        { V.WitnessedEmptyCamps.Add(FName(*FString::Printf(TEXT("camp_%d"), Index))); }
    })));
    TestFalse(TEXT("A repeated empty camp is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.WitnessedEmptyCamps = {FName(TEXT("h08")), FName(TEXT("h08"))}; })));
    TestFalse(TEXT("An empty camp without a map id is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.WitnessedEmptyCamps = {FName(TEXT("Not A Map Id!"))}; })));
    TestFalse(TEXT("A frame without a living source carries no empty camp"), Encodes(Mutated([](FLDWorldView& V)
    {
        V.Footprint = FLDObservedFootprint();
        V.Footprint.SourceStatus = ELDObservationSource::NoLivingBody;
        V.Units.Reset(); V.RecentTerminations.Reset(); V.Projectiles.Reset(); V.GroundStates.Reset(); V.RecoveryOrbs.Reset();
        V.WitnessedEmptyCamps = {FName(TEXT("h08"))};
    })));
    TestTrue(TEXT("A commit tell on a shown cue encodes"), Encodes(Mutated([](FLDWorldView& V)
    {
        V.Units[0].ActionCue = ELDObservedActionCue::Cast;
        V.Units[0].ActionCueImpactDelayMs = 300;
        V.Units[0].CueFlags = LDObservation::CommitWindup;
    })));
    TestFalse(TEXT("A commit tell without a cue is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[0].CueFlags = LDObservation::CommitWindup; })));
    // Schema 50 (mechanics feel pass): bit 128, the last unknown cue flag, is now Shoved (a forced push moving the body); every
    // bit of the byte is a known flag, so the refusal of an unknown one became the mask covering the whole byte, and a shoved
    // body encodes on a contender and a camp member alike.
    // Schema 51 widened the cue flags to 16 bits and allocated bit 256 (ReflectWindow): the low byte stays fully allocated and
    // the mask now covers exactly the nine known bits, so the pinned value moved from 0xFF to 0x1FF (unknown high bits are
    // refused in Lockdown.Rules.DemoVision.WideCueFlags).
    // Schema 53 allocated bit 512 (DuelOpen), so it moved again to 0x3FF.
    static_assert(LDObservation::CueFlagsMask == 0x3FF, "Every low cue flag bit, ReflectWindow and DuelOpen are allocated");
    TestTrue(TEXT("A shoved body encodes on any body kind"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[0].CueFlags = LDObservation::Shoved; V.Units[1].CueFlags = LDObservation::Shoved; })));
    // The same mask check, where unknown bits still exist: the observer's own flag byte takes only OwnFlagsMask, so a cue-only
    // bit (a committed windup, a reconnecting seat) there is an unknown own flag and refused; Shoved is a known one.
    TestFalse(TEXT("An own flag outside the own mask (a windup cue) is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.OwnProtoFlags = LDObservation::CommitWindup; })));
    TestFalse(TEXT("An own flag outside the own mask (reconnecting) is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.OwnProtoFlags = LDObservation::Reconnecting; })));
    TestTrue(TEXT("The own shoved flag encodes"), Encodes(Mutated([](FLDWorldView& V) { V.OwnProtoFlags = LDObservation::Shoved; })));
    TestFalse(TEXT("Reconnecting is a contender-only flag"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[1].CueFlags = LDObservation::Reconnecting; })));
    TestTrue(TEXT("Phase 2E card looks encode on a contender, the chase ring on a camp member and both as own flags"),
        Encodes(Mutated([](FLDWorldView& V)
    {
        V.Units[0].CueFlags = LDObservation::MendAura | LDObservation::ChaseRing;
        V.Units[1].CueFlags = LDObservation::ChaseRing;
        V.OwnProtoFlags = LDObservation::MendAura | LDObservation::ChaseRing;
    })));
    TestFalse(TEXT("A camp member wears no mend ring"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].CueFlags = LDObservation::MendAura; })));
    TestTrue(TEXT("Control immunity and push steadiness encode on any body kind (ST-01)"), Encodes(Mutated([](FLDWorldView& V)
    {
        V.Units[1].CueFlags = LDObservation::ControlImmune | LDObservation::PushSteady;
        V.OwnProtoFlags = LDObservation::ControlImmune | LDObservation::PushSteady;
    })));
    TestFalse(TEXT("A camp member has no prototype guard"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[1].CueFlags = LDObservation::ProtoAgencyGuard; })));
    TestFalse(TEXT("A frame without a living source has no own prototype flags"), Encodes(Mutated([](FLDWorldView& V)
    {
        V.Footprint = FLDObservedFootprint();
        V.Footprint.SourceStatus = ELDObservationSource::NoLivingBody;
        V.Units.Reset();
        V.OwnProtoFlags = LDObservation::ProtoAgencyGuard;
    })));
    TestTrue(TEXT("An incoming lock from a shown caster encodes"), Encodes(Mutated([](FLDWorldView& V)
    { V.IncomingLocks = {{V.Units[0].Handle, 250, 16}}; })));
    TestFalse(TEXT("An incoming lock from a caster the frame does not show is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.IncomingLocks = {{FGuid::NewGuid(), 250, 16}}; })));
    TestFalse(TEXT("An incoming lock without a pending windup is refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.IncomingLocks = {{V.Units[0].Handle, 0, 16}}; })));
    TestFalse(TEXT("One caster locks at most once"), Encodes(Mutated([](FLDWorldView& V)
    { V.IncomingLocks = {{V.Units[0].Handle, 250, 16}, {V.Units[0].Handle, 300, 16}}; })));
    TestFalse(TEXT("Contender without level is not complete"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[0].AuthorizedFieldMask &= ~uint32(LDObservation::Level); })));
    TestFalse(TEXT("Missing level is not a default"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].Level = 0; })));
    TestFalse(TEXT("Unknown status refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].Statuses[0].StatusId = 200; })));
    TestFalse(TEXT("Duplicate status refused"), Encodes(Mutated([](FLDWorldView& V)
    { const FLDObservedStatus Copy = V.Units[0].Statuses[0]; V.Units[0].Statuses.Add(Copy); })));
    TestFalse(TEXT("Returning cue is camp-only"), Encodes(Mutated([](FLDWorldView& V)
    { V.Units[0].Statuses[0].StatusId = uint8(ELDDemoStatusId::CampReturning); V.Units[0].Statuses[0].ExpiresAtServerMs = 0; })));
    TestFalse(TEXT("Returning cue has no stacks"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].Statuses[0].Stacks = 2; })));
    TestFalse(TEXT("Returning cue has no expiry"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].Statuses[0].ExpiresAtServerMs = 4200; })));
    FLDObservedStatus Protection;
    Protection.StatusId = uint8(ELDDemoStatusId::RespawnProtection);
    Protection.ExpiresAtServerMs = 15000;
    TestTrue(TEXT("Respawn protection is a timed public contender status"), Encodes(Mutated([&Protection](FLDWorldView& V)
    { V.Units[0].Statuses.Add(Protection); })));
    TestFalse(TEXT("Respawn protection is contender-only"), Encodes(Mutated([&Protection](FLDWorldView& V)
    { V.Units[1].Statuses.Add(Protection); })));
    TestFalse(TEXT("Respawn protection does not stack"), Encodes(Mutated([&Protection](FLDWorldView& V)
    { FLDObservedStatus Stacked = Protection; Stacked.Stacks = 2; V.Units[0].Statuses.Add(Stacked); })));
    TestFalse(TEXT("Respawn protection is always timed"), Encodes(Mutated([&Protection](FLDWorldView& V)
    { FLDObservedStatus Untimed = Protection; Untimed.ExpiresAtServerMs = 0; V.Units[0].Statuses.Add(Untimed); })));
    TestFalse(TEXT("Resources are closed pairs"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].Health.CurrentP2 = V.Units[0].Health.MaxP2 + 1; })));
    TestFalse(TEXT("Unauthorized camp momentum refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].MomentumBar = 10; })));
    TestFalse(TEXT("A combo step needs an Attack cue"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].ActionComboStep = 2; })));
    TestFalse(TEXT("Camp level refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].Level = 1; })));
    TestFalse(TEXT("Unknown creature refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].CreatureId = 255; })));
    TestFalse(TEXT("Unknown action cue refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].ActionCue = static_cast<ELDObservedActionCue>(4); })));
    TestFalse(TEXT("A cue age without a cue refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].ActionCueAgeMs = 120; })));
    TestFalse(TEXT("Unknown unit kind refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].Kind = static_cast<ELDObservedUnitKind>(3); })));
    TestFalse(TEXT("Contender presentation outside the six roster seats refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].Presentation = LDObservation::MaxPresentations; })));
    TestFalse(TEXT("Camp members carry no contender presentation"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].Presentation = 1; })));
    TestFalse(TEXT("Positions beyond the finite observation range refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[0].FeetCm = FVector(1000001, 0, 2); })));
    TestFalse(TEXT("Duplicate handle refused"), Encodes(Mutated([](FLDWorldView& V) { V.Units[1].Handle = V.Units[0].Handle; })));
    TestFalse(TEXT("No living source cannot carry units"), Encodes(Mutated([](FLDWorldView& V)
    { V.Footprint = FLDObservedFootprint(); })));
    TestFalse(TEXT("Partial coverage refused"), Encodes(Mutated([](FLDWorldView& V) { V.Footprint.CurrentBits.SetNum(LDObservation::CoverageBytes - 1); })));
    TestFalse(TEXT("Malformed world identity refused"), Encodes(Mutated([](FLDWorldView& V) { V.WorldMapId = TEXT("demo world"); })));
    TestFalse(TEXT("Termination of another generation refused"), Encodes(Mutated([](FLDWorldView& V)
    { V.RecentTerminations.Add(Death(ContenderUnit(), 2, 1)); })));
    TestFalse(TEXT("Terminations stay ordered"), Encodes(Mutated([](FLDWorldView& V)
    { V.RecentTerminations.Add(Death(ContenderUnit(), 3, 2)); V.RecentTerminations.Add(Death(ContenderUnit(), 3, 2)); })));
    TestFalse(TEXT("A terminated handle is not also present"), Encodes(Mutated([](FLDWorldView& V)
    { V.RecentTerminations.Add(Death(V.Units[0], 3, 1)); })));
    FLDWorldView Dead = ActiveFrame(7, 4, 42);
    Dead.Footprint = FLDObservedFootprint();
    TestTrue(TEXT("NoLivingBody is an explicit empty frame"), Encodes(Dead));

    for (int32 Pattern = 0; Pattern < 4; ++Pattern)
    {
        FLDWorldView Coverage = ActiveFrame(7,3,50+Pattern);
        for (int32 Index = 0; Index < LDObservation::CoverageBytes; ++Index)
        {
            Coverage.Footprint.CurrentBits[Index] = Pattern==0 ? 0 : Pattern==1 ? 255 : Pattern==2 ? uint8(Index) : 0;
        }
        if (Pattern==3)
        {
            for (int32 Y=0;Y<LDObservation::CoverageHeight;++Y)
            {
                for (int32 X=0;X<LDObservation::CoverageWidth;++X)
                {
                    if (FMath::Square(X-64)+FMath::Square(Y-64)<=14*14)
                    { LDObservation::SetCoverageBit(Coverage.Footprint.CurrentBits,Y*LDObservation::CoverageWidth+X); }
                }
            }
            for (uint32 Index=1;Index<=5;++Index) { Coverage.Units.Add(ContenderUnit(Index)); }
        }
        FLDWorldView Decoded;
        int64 CoverageSize=0;
        TestTrue(TEXT("Empty, filled, incompressible and circular coverage round-trip exactly"),
            Wire(Coverage,Decoded,&CoverageSize) && Decoded.Footprint.CurrentBits==Coverage.Footprint.CurrentBits);
        TestTrue(TEXT("Incompressible coverage is bounded; ordinary six-player coverage fits below a packet payload"),
            CoverageSize < (Pattern==2 ? LDObservation::CoverageBytes+128 : 1100));
        AddInfo(FString::Printf(TEXT("Coverage pattern %d observation frame: %lld bytes"),Pattern,CoverageSize));
    }

    auto InvalidCoverage = [this](uint16 EncodedBytes, int32 Pairs, uint8 RunLength)
    {
        FNetBitWriter Writer(nullptr,1<<18);
        uint32 Schema=LDObservation::Schema, Match=7, Life=1, Generation=3, Revision=60, Layout=1, Geometry=1;
        uint8 Length=10, Source=uint8(ELDObservationSource::ActiveBody);
        double Sampled=1;
        ANSICHAR MapText[]="demo_world";
        FVector_NetQuantize10 Feet(FVector(0,0,2));
        bool bFeet=true;
        float Radius=1400;
        Writer << Schema << Match << Life << Generation << Revision << Length;
        Writer.Serialize(MapText,Length);
        Writer << Layout << Geometry << Sampled << Source;
        Feet.NetSerialize(Writer,nullptr,bFeet);
        Writer << Radius << EncodedBytes;
        for (int32 Index=0;Index<Pairs;++Index) { uint8 Value=255; Writer << RunLength << Value; }
        FNetBitReader Reader(nullptr,Writer.GetData(),Writer.GetNumBits());
        FLDWorldView Decoded;
        bool bAccepted=true;
        Decoded.NetSerialize(Reader,nullptr,bAccepted);
        TestFalse(TEXT("Malformed compressed coverage is a protocol error, never a partial-success frame"),bAccepted);
        TestTrue(TEXT("Rejected compressed coverage marks the archive failed"),Reader.IsError());
    };
    InvalidCoverage(3,0,0);
    InvalidCoverage(LDObservation::CoverageBytes,0,0);
    InvalidCoverage(2,1,0);
    InvalidCoverage(18,9,255);
    TArray<uint8> TruncatedRuns, TruncatedBits;
    TruncatedRuns.Init(255,14);
    TestFalse(TEXT("A truncated coverage run list cannot fabricate the missing coverage"),
        LDObservation::DecodeCoverageRuns(TruncatedRuns,TruncatedBits));

    FNetBitWriter Hostile(nullptr, 4096);
    uint32 Schema = LDObservation::Schema, Match = 7, Life = 1, Generation = 3, Revision = 9, Layout = 1, Geometry = 1;
    double Sampled = 1;
    uint8 Length = 10, Source = uint8(ELDObservationSource::NoLivingBody), Count = uint8(LDObservation::MaxUnits + 1);
    ANSICHAR MapText[] = "demo_world";
    Hostile << Schema << Match << Life << Generation << Revision << Length;
    Hostile.Serialize(MapText, Length);
    Hostile << Layout << Geometry << Sampled << Source << Count;
    FNetBitReader HostileReader(nullptr, Hostile.GetData(), Hostile.GetNumBits());
    FLDWorldView HostileView;
    bool bHostile = true;
    HostileView.NetSerialize(HostileReader, nullptr, bHostile);
    TestFalse(TEXT("Hostile unit count is refused before allocation"), bHostile);
    TestTrue(TEXT("Refused frame allocated no units"), HostileView.Units.Num() == 0);

    FLDObservedConceal Conceal;
    Conceal.MatchGeneration = 7;
    Conceal.Generation = 3;
    Conceal.Revision = 43;
    Conceal.Removed.Add(FGuid::NewGuid());
    FLDObservedConceal ConcealRead;
    TestTrue(TEXT("Concealment round-trips"), Wire(Conceal, ConcealRead) && ConcealRead.MatchGeneration == 7 && ConcealRead.Generation == 3
        && ConcealRead.Revision == 43 && ConcealRead.Removed == Conceal.Removed);
    const FGuid RepeatedHandle = Conceal.Removed[0];
    Conceal.Removed.Add(RepeatedHandle);
    TestFalse(TEXT("Duplicate concealment refused"), Encodes(Conceal));
    Conceal.Removed.Reset();
    TestTrue(TEXT("Empty concealment is the reliable generation reset"), Encodes(Conceal));
    for (int32 Index=0;Index<LDObservation::MaxUnits+LDObservation::MaxProjectiles;++Index)
    { Conceal.Removed.Add(FGuid::NewGuid()); }
    TestTrue(TEXT("All units and projectiles can be concealed together without count truncation"),
        Wire(Conceal,ConcealRead) && ConcealRead.Removed==Conceal.Removed);
    Conceal.Removed.Add(FGuid::NewGuid());
    TestFalse(TEXT("A conceal beyond the combined capacity is refused"), Encodes(Conceal));
    FLDObservedTerminationNotice Notice;
    Notice.MatchGeneration = 7;
    Notice.Revision = 44;
    Notice.Termination = Death(ContenderUnit(5), 3, 1);
    FLDObservedTerminationNotice NoticeRead;
    TestTrue(TEXT("Termination notice round-trips"), Wire(Notice, NoticeRead) && NoticeRead.MatchGeneration == 7 && NoticeRead.Revision == 44
        && NoticeRead.Termination.Handle == Notice.Termination.Handle && NoticeRead.Termination.ObservationEpoch == 5
        && NoticeRead.Termination.Generation == 3 && NoticeRead.Termination.TerminationSequence == 1 && NoticeRead.Termination.OccurredAtServerMs == 4000);
    Notice.Termination.Kind = static_cast<ELDObservedTerminationKind>(2);
    TestFalse(TEXT("Only ObservedDeath terminates"), Encodes(Notice));
    // The killing blow's reaction riding the termination: the same ranges as a unit's recent reaction, both or neither.
    Notice.Termination.Kind = ELDObservedTerminationKind::ObservedDeath;
    const auto Reacted = [&Notice](uint8 Reaction, uint8 Element, uint16 AgeMs)
    {
        FLDObservedTerminationNotice Copy = Notice;
        Copy.Termination.RecentReaction = Reaction;
        Copy.Termination.RecentReactionElement = Element;
        Copy.Termination.RecentReactionAgeMs = AgeMs;
        return Copy;
    };
    FLDObservedTerminationNotice ReactedRead;
    FLDObservedTerminationNotice Melted = Reacted(uint8(ELDCombatReaction::Melt), uint8(ELDCombatElement::Fire), 0);
    TestTrue(TEXT("A killing reaction at the death itself round-trips"), Wire(Melted, ReactedRead)
        && ReactedRead.Termination.RecentReaction == uint8(ELDCombatReaction::Melt)
        && ReactedRead.Termination.RecentReactionElement == uint8(ELDCombatElement::Fire) && ReactedRead.Termination.RecentReactionAgeMs == 0);
    TestTrue(TEXT("A killing reaction inside the recent window is accepted"),
        Encodes(Reacted(uint8(ELDCombatReaction::Frostbite), uint8(ELDCombatElement::Chill), uint16(LDObservation::RecentReactionWindowMs - 1))));
    TestFalse(TEXT("A killing reaction at the window's end is refused"),
        Encodes(Reacted(uint8(ELDCombatReaction::Fog), uint8(ELDCombatElement::Water), uint16(LDObservation::RecentReactionWindowMs))));
    TestFalse(TEXT("An unknown reaction number is refused"), Encodes(Reacted(16, uint8(ELDCombatElement::Water), 10)));
    TestFalse(TEXT("An unknown reaction element is refused"), Encodes(Reacted(uint8(ELDCombatReaction::Fog), 7, 10)));
    TestFalse(TEXT("A reaction without its element is refused"), Encodes(Reacted(uint8(ELDCombatReaction::Fog), 0, 10)));
    TestFalse(TEXT("An element without a reaction is refused"), Encodes(Reacted(0, uint8(ELDCombatElement::Water), 0)));
    TestFalse(TEXT("An age without a reaction is refused"), Encodes(Reacted(0, 0, 10)));
    TestTrue(TEXT("No reaction is the plain death"), Encodes(Reacted(0, 0, 0)));
    return true;
}

// Schema 51: the cue flags and the observer's own flags are 16 bits; a unit's high byte travels only when set (the event byte's
// HasHighCues bit), so an ordinary unit takes no more bytes, and every bit outside the known masks is refused.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionWideCueFlagsTest, "Lockdown.Rules.DemoVision.WideCueFlags",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionWideCueFlagsTest::RunTest(const FString& Parameters)
{
    const auto Frame = [](TFunctionRef<void(FLDWorldView&)> Change)
    {
        FLDWorldView Candidate = ActiveFrame(7, 3, 41);
        Candidate.Units.Add(ContenderUnit());
        Candidate.Units.Add(CampUnit());
        Change(Candidate);
        return Candidate;
    };
    // The reflect window with low bits beside it, on a contender, a camp member and as the own flag, with a body event and a
    // cleanse on the same unit (the event byte carries all three markers at once).
    FLDWorldView Sent = Frame([](FLDWorldView& V)
    {
        V.Units[0].CueFlags = LDObservation::ReflectWindow | LDObservation::ControlImmune | LDObservation::Shoved;
        V.Units[0].EventCue = LDObservation::EventResisted;
        V.Units[0].EventCueAgePlusOneMs = 20;
        V.Units[0].RecentCleanseAgePlusOneMs = 30;
        V.Units[1].CueFlags = LDObservation::ReflectWindow;
        V.OwnProtoFlags = LDObservation::ReflectWindow | LDObservation::PushSteady;
    });
    FLDWorldView Read;
    int64 WideBytes = 0;
    bool bGood = TestTrue(TEXT("The reflect window round-trips with the widened flags"), Wire(Sent, Read, &WideBytes) && Read.Units.Num() == 2
        && Read.Units[0].CueFlags == Sent.Units[0].CueFlags && Read.Units[1].CueFlags == Sent.Units[1].CueFlags
        && Read.OwnProtoFlags == Sent.OwnProtoFlags && Read.Units[0].EventCue == LDObservation::EventResisted
        && Read.Units[0].EventCueAgePlusOneMs == 20 && Read.Units[0].RecentCleanseAgePlusOneMs == 30);
    // The same frame with only low bits: one byte per unit fewer (the high byte is absent, not zero).
    FLDWorldView Low = Sent;
    Low.Units[0].CueFlags = LDObservation::ControlImmune | LDObservation::Shoved;
    Low.Units[1].CueFlags = 0;
    FLDWorldView LowRead;
    int64 LowBytes = 0;
    bGood &= TestTrue(FString::Printf(TEXT("Low flags only travel without the high byte (%lld vs %lld bytes)"), LowBytes, WideBytes),
        Wire(Low, LowRead, &LowBytes) && LowRead.Units[0].CueFlags == Low.Units[0].CueFlags && LowRead.Units[1].CueFlags == 0
        && LowBytes > 0 && LowBytes < WideBytes);
    // Schema 53: the open recovery travels in the same high byte, on a unit and as the own flag.
    FLDWorldView Open = Frame([](FLDWorldView& V)
    {
        V.Units[0].CueFlags = LDObservation::DuelOpen | LDObservation::ReflectWindow;
        V.OwnProtoFlags = LDObservation::DuelOpen;
    });
    FLDWorldView OpenRead;
    int64 OpenBytes = 0;
    bGood &= TestTrue(TEXT("The open recovery round-trips"), Wire(Open, OpenRead, &OpenBytes)
        && OpenRead.Units[0].CueFlags == Open.Units[0].CueFlags && OpenRead.OwnProtoFlags == Open.OwnProtoFlags);
    // Unknown bits: every bit above DuelOpen on a unit and on the own flags, and a cue-only bit among the own flags.
    for (int32 Bit = 10; Bit < 16; ++Bit)
    {
        const uint16 Unknown = uint16(1u << Bit);
        bGood &= TestFalse(FString::Printf(TEXT("An unknown cue flag bit %d on a unit is refused"), Bit),
            Encodes(Frame([Unknown](FLDWorldView& V) { V.Units[0].CueFlags = Unknown | LDObservation::ReflectWindow; })));
        bGood &= TestFalse(FString::Printf(TEXT("An unknown own flag bit %d is refused"), Bit),
            Encodes(Frame([Unknown](FLDWorldView& V) { V.OwnProtoFlags = Unknown; })));
    }
    bGood &= TestFalse(TEXT("A frame without a living source has no own reflect window"), Encodes(Frame([](FLDWorldView& V)
    {
        V.Footprint = FLDObservedFootprint();
        V.Footprint.SourceStatus = ELDObservationSource::NoLivingBody;
        V.Units.Reset();
        V.OwnProtoFlags = LDObservation::ReflectWindow;
    })));
    bGood &= TestTrue(TEXT("The masks hold the reflect window, public and own"),
        (LDObservation::CueFlagsMask & LDObservation::ReflectWindow) != 0 && (LDObservation::OwnFlagsMask & LDObservation::ReflectWindow) != 0);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionPrivacyTest, "Lockdown.Rules.DemoVision.Privacy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionPrivacyTest::RunTest(const FString& Parameters)
{
    auto Exact = [this](UScriptStruct* Struct, const TSet<FName>& Allowed)
    {
        int32 Count = 0;
        for (TFieldIterator<FProperty> It(Struct); It; ++It)
        {
            ++Count;
            TestTrue(*FString::Printf(TEXT("%s field %s is approved"), *Struct->GetName(), *It->GetName()), Allowed.Contains(It->GetFName()));
            TestNull(*FString::Printf(TEXT("%s has no canonical object reference"), *Struct->GetName()), CastField<FObjectPropertyBase>(*It));
            const FString Name = It->GetName();
            for (const TCHAR* Forbidden : {TEXT("LastSeen"), TEXT("Explored"), TEXT("Gold"), TEXT("Xp"), TEXT("Cooldown"), TEXT("Skill"),
                TEXT("Build"), TEXT("Inventory"), TEXT("Instance"), TEXT("Attribute"), TEXT("Body"), TEXT("Victim"), TEXT("Life")})
            {
                const bool bOwnObserverLife = (Struct == FLDWorldView::StaticStruct() || Struct == FLDObservedHitReceipt::StaticStruct())
                    && Name == TEXT("ObserverLife") && FCString::Strcmp(Forbidden, TEXT("Life")) == 0;
                if (!bOwnObserverLife)
                { TestFalse(*FString::Printf(TEXT("%s does not carry %s"), *Name, Forbidden), Name.Contains(Forbidden, ESearchCase::CaseSensitive)); }
            }
        }
        TestEqual(*FString::Printf(TEXT("%s schema complete"), *Struct->GetName()), Count, Allowed.Num());
    };
    Exact(FLDObservedUnitView::StaticStruct(), {TEXT("Handle"), TEXT("ObservationEpoch"), TEXT("StateRevision"), TEXT("AuthorizedFieldMask"),
        TEXT("Kind"), TEXT("Presentation"), TEXT("FeetCm"), TEXT("Facing"), TEXT("ActionCue"), TEXT("ActionCueAgeMs"), TEXT("ActionCueImpactDelayMs"), TEXT("HitLook"), TEXT("RecentHitAgePlusOneMs"), TEXT("RecentHitId"), TEXT("HitFlags"), TEXT("ActionAbility"), TEXT("ActionCast"), TEXT("ContenderId"), TEXT("CreatureId"),
        TEXT("Level"), TEXT("MilestoneTopMask"), TEXT("GrowPct"), TEXT("Health"), TEXT("DummyHitDamageP2"), TEXT("ShieldBar"), TEXT("MomentumBar"), TEXT("ActionComboStep"), TEXT("Statuses"), TEXT("Actives"),
        TEXT("RecentReaction"), TEXT("RecentReactionAgePlusOneMs"), TEXT("RecentReactionElement"), TEXT("CampAffix"), TEXT("bPeddler"), TEXT("bRestDummy"), TEXT("LookVariant"), TEXT("CampCards"), TEXT("CampCardElement"),
        TEXT("CueFlags"), TEXT("EmpowerReady"), TEXT("EventCue"), TEXT("EventCueAgePlusOneMs"), TEXT("RecentCleanseAgePlusOneMs")});
    Exact(FLDObservedHitReceipt::StaticStruct(), {TEXT("MatchGeneration"), TEXT("ObserverLife"), TEXT("Generation"),
        TEXT("Handle"), TEXT("ObservationEpoch"), TEXT("HitId"), TEXT("OccurredAtMs"), TEXT("HitLook"), TEXT("HitFlags"), TEXT("bIncoming")});
    // A flight names no caster, effect, source or target: only its handle, ground point, heading and look (and, for a
    // creation, what just happened to it and from where).
    Exact(FLDObservedProjectileView::StaticStruct(), {TEXT("Handle"), TEXT("PositionCm"), TEXT("Heading"), TEXT("Look"),
        TEXT("RadiusCm"), TEXT("InnerRadiusCm"), TEXT("AngleDegrees"), TEXT("LengthCm"), TEXT("bOwn"), TEXT("WarningRemainingMs"), TEXT("Elements"),
        TEXT("Cue"), TEXT("CueAgePlusOneMs"), TEXT("CueFromCm"), TEXT("FlightVisual"), TEXT("bRecipe"),
        TEXT("Creation"), TEXT("HealthQ"), TEXT("TimeQ")});
    Exact(FLDObservedResource::StaticStruct(), {TEXT("CurrentP2"), TEXT("MaxP2")});
    Exact(FLDObservedStatus::StaticStruct(), {TEXT("StatusId"), TEXT("Stacks"), TEXT("ExpiresAtServerMs")});
    // #112 §10, #198: the Q/W/E active ids only; no rank, cooldown or momentum field.
    Exact(FLDObservedActivesView::StaticStruct(), {TEXT("Abilities"), TEXT("Elements")});
    // A cast shows its delivery, elements, payload kinds, weight and warned reach; never its cards or target.
    Exact(FLDObservedCastView::StaticStruct(), {TEXT("Delivery"), TEXT("Elements"), TEXT("Ops"), TEXT("Threat"), TEXT("Tier"), TEXT("ReachCm"), TEXT("WidthCm")});
    Exact(FLDObservedUnitTermination::StaticStruct(), {TEXT("Handle"), TEXT("ObservationEpoch"), TEXT("Generation"),
        TEXT("TerminationSequence"), TEXT("OccurredAtServerMs"), TEXT("Kind"), TEXT("RecentReaction"), TEXT("RecentReactionElement"),
        TEXT("RecentReactionAgeMs")});
    Exact(FLDObservedFootprint::StaticStruct(), {TEXT("SourceStatus"), TEXT("SourceFeetCm"), TEXT("RadiusCm"), TEXT("CurrentBits")});
    Exact(FLDWorldView::StaticStruct(), {TEXT("Schema"), TEXT("MatchGeneration"), TEXT("ObserverLife"), TEXT("Generation"), TEXT("Revision"),
        TEXT("WorldMapId"), TEXT("WorldLayoutRevision"), TEXT("WorldGeometryRevision"), TEXT("SampledAtServerSec"), TEXT("Footprint"),
        TEXT("Units"), TEXT("RecentTerminations"), TEXT("Projectiles"), TEXT("GroundStates"), TEXT("RecoveryOrbs"), TEXT("WitnessedEmptyCamps"),
        TEXT("IncomingLocks"), TEXT("OwnProtoFlags"), TEXT("OwnRuneFlags")});
    Exact(FLDObservedRecoveryOrb::StaticStruct(), {TEXT("Serial"), TEXT("PositionCm"), TEXT("Kind")});
    // C-12: the observer's own incoming lock names a shown caster's handle, the windup left and the skill; no caster identity.
    Exact(FLDObservedIncomingLock::StaticStruct(), {TEXT("SourceHandle"), TEXT("RemainingMs"), TEXT("Ability")});
    // Spec §8.3: a ground state names its public id, kind, shape, the owner's roster seat and its footprint and time; no owner
    // identity, source or value.
    Exact(FLDObservedGroundState::StaticStruct(), {TEXT("Id"), TEXT("Kind"), TEXT("Shape"), TEXT("OwnerSeat"), TEXT("CentreCm"),
        TEXT("RadiusCm"), TEXT("ExtentCm"), TEXT("Heading"), TEXT("RemainingMs"), TEXT("TotalMs")});
    Exact(FLDObservedConceal::StaticStruct(), {TEXT("MatchGeneration"), TEXT("Generation"), TEXT("Revision"), TEXT("Removed")});
    Exact(FLDObservedTerminationNotice::StaticStruct(), {TEXT("MatchGeneration"), TEXT("Revision"), TEXT("Termination")});

    FLDObserverLedger Ledger;
    FString Error;
    bool bReset = false;
    TestTrue(TEXT("Ledger begins"), Ledger.Begin(7, Error) && Ledger.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    FLDObservedTarget Visible = Target(FVector(300, 0, 2));
    TArray<FGuid> Removed;
    TArray<FLDObservedUnitView> Units;
    TestTrue(TEXT("Visible contender projects"), Ledger.Sample({&Visible}, Removed, Units, Error) && Units.Num() == 1);
    TestTrue(TEXT("Opaque handle is not the canonical body or life"), Units.Num() == 1 && Units[0].Handle != Visible.Body.BodyIdentity
        && Units[0].Handle != Visible.Body.Victim.EntityId);
    if (Units.Num() == 1)
    {
        // Only the observer's own current handle and epoch resolve; canonical or foreign identities never do.
        const FGuid Handle = Units[0].Handle;
        const uint32 Epoch = Units[0].ObservationEpoch;
        FLDCombatBodyRef Resolved;
        TestTrue(TEXT("The observer's authorized handle resolves to the body"), Ledger.FindBinding(Handle, Epoch, Resolved) && Resolved == Visible.Body);
        TestFalse(TEXT("A canonical body identity cannot stand in for a handle"), Ledger.FindBinding(Visible.Body.BodyIdentity, Epoch, Resolved));
        TestFalse(TEXT("The public contender identity cannot stand in for a handle"), Ledger.FindBinding(Units[0].ContenderId, Epoch, Resolved));
        TestFalse(TEXT("An item or other foreign identity cannot stand in for a handle"), Ledger.FindBinding(FGuid::NewGuid(), Epoch, Resolved));
        TestFalse(TEXT("A handle resolves only with its own epoch"), Ledger.FindBinding(Handle, Epoch + 1, Resolved));
        TestFalse(TEXT("A canonical identity cannot pin an order"), Ledger.BindOrder(Move(1), Units[0].ContenderId, Epoch, Error));
        FLDObserverLedger Other;
        TArray<FLDObservedUnitView> OtherUnits;
        TestTrue(TEXT("A second observer sees the same body"), Other.Begin(7, Error) && Other.Bind(ELDLifePhase::Alive, 1, bReset, Error)
            && Other.Sample({&Visible}, Removed, OtherUnits, Error) && OtherUnits.Num() == 1);
        TestTrue(TEXT("Observers receive unrelated handles for one body"), OtherUnits.Num() == 1 && OtherUnits[0].Handle != Handle);
        TestFalse(TEXT("One observer's handle never resolves for another"), Other.FindBinding(Handle, Epoch, Resolved));
        TestFalse(TEXT("One observer's handle cannot pin another observer's order"), Other.BindOrder(Move(1), Handle, Epoch, Error));
    }
    FLDObservedTarget Incomplete = Target(FVector(300, 0, 2));
    Incomplete.Presented.Level = 0;
    TestFalse(TEXT("A provider gap cannot publish a default level"), Ledger.Sample({&Incomplete}, Removed, Units, Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionOrderingTest, "Lockdown.Rules.DemoVision.Ordering",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionOrderingTest::RunTest(const FString& Parameters)
{
    using EResult = FLDObservedFrameReceiver::EResult;
    const FLDObservedCatalog Catalog = TestCatalog();
    const FLDWorldRevision World = DemoRevision();
    FLDObservedFrameReceiver Receiver;
    TArray<FLDObservedClear> Cleared;
    FString Error;
    FLDObservedUnitView Seen;
    auto Full = [&](uint32 Match, uint32 Generation, uint32 Revision, const TArray<FLDObservedUnitView>& Units, double Now = 10)
    {
        FLDWorldView View = ActiveFrame(Match, Generation, Revision);
        View.Units = Units;
        Cleared.Reset();
        return Receiver.AcceptFull(View, World, Catalog, Now, Cleared, Error);
    };
    auto Conceal = [&](uint32 Match, uint32 Generation, uint32 Revision, const TArray<FGuid>& Removed)
    {
        FLDObservedConceal Notice;
        Notice.MatchGeneration = Match;
        Notice.Generation = Generation;
        Notice.Revision = Revision;
        Notice.Removed = Removed;
        Cleared.Reset();
        return Receiver.AcceptConceal(Notice, Cleared, Error);
    };
    const FLDObservedUnitView A = ContenderUnit(1);
    TestTrue(TEXT("First full view applies"), Full(7, 1, 2, {A}) == EResult::Applied && Receiver.FindUnit(A.Handle, 1, Seen));
    const uint64 SerialBeforeRepeat = Receiver.Read().LocalSerial;
    TestTrue(TEXT("A repeated cursor is refused as a duplicate and changes nothing"), Full(7, 1, 2, {A}) == EResult::Stale
        && Receiver.FindUnit(A.Handle, 1, Seen) && Receiver.Read().LocalSerial == SerialBeforeRepeat);
    TestTrue(TEXT("Reliable concealment removes immediately"), Conceal(7, 1, 3, {A.Handle}) == EResult::Applied
        && HasReason(Cleared, A.Handle, ELDObservedClearReason::Conceal) && !Receiver.FindUnit(A.Handle, 1, Seen));
    TestTrue(TEXT("Late older full cannot resurrect a concealed unit"), Full(7, 1, 2, {A}) == EResult::Stale && !Receiver.FindUnit(A.Handle, 1, Seen));
    const FLDObservedUnitView Again = ContenderUnit(2);
    TestTrue(TEXT("Reappearance is a fresh handle and epoch"), Full(7, 1, 5, {Again}) == EResult::Applied
        && Receiver.FindUnit(Again.Handle, 2, Seen) && !Receiver.FindUnit(A.Handle, 1, Seen));
    TestTrue(TEXT("Delayed older concealment cannot erase the newer reappearance"), Conceal(7, 1, 4, {Again.Handle}) == EResult::Stale
        && Receiver.FindUnit(Again.Handle, 2, Seen));
    TestTrue(TEXT("Full-set removal clears without a death reason"), Full(7, 1, 6, {}) == EResult::Applied
        && HasReason(Cleared, Again.Handle, ELDObservedClearReason::FullSetRemoved)
        && !HasReason(Cleared, Again.Handle, ELDObservedClearReason::ObservedDeath));
    const FLDObservedUnitView B = ContenderUnit(1);
    TestTrue(TEXT("Same-generation view applies"), Full(7, 1, 7, {B}) == EResult::Applied);
    TestTrue(TEXT("Observer life change resets every handle"), Conceal(7, 2, 8, {}) == EResult::Applied
        && HasReason(Cleared, B.Handle, ELDObservedClearReason::ObserverReset) && Receiver.Read().Status == ELDObservedViewStatus::Stale);
    TestTrue(TEXT("Old generation cannot repopulate"), Full(7, 1, 100, {B}) == EResult::Stale && !Receiver.FindUnit(B.Handle, 1, Seen));
    const FLDObservedUnitView C = ContenderUnit(1);
    TestTrue(TEXT("New generation applies"), Full(7, 2, 9, {C}) == EResult::Applied && Receiver.Read().Status == ELDObservedViewStatus::Current);
    TestTrue(TEXT("New match resets the observer"), Full(8, 1, 1, {}) == EResult::Applied && HasReason(Cleared, C.Handle, ELDObservedClearReason::MatchReset));
    TestTrue(TEXT("Old match cannot mutate the new one"), Full(7, 9, 9, {C}) == EResult::Stale);

    const FLDObservedUnitView D = ContenderUnit(1);
    TestTrue(TEXT("Visible before timeout"), Full(8, 1, 2, {D}, 20.0) == EResult::Applied);
    Cleared.Reset();
    TestFalse(TEXT("No timeout inside the receive window"), Receiver.Tick(20.0 + FLDObservedFrameReceiver::StaleAfterSeconds, Cleared));
    TestTrue(TEXT("Timeout clears units instead of extrapolating"), Receiver.Tick(20.0 + FLDObservedFrameReceiver::StaleAfterSeconds + .01, Cleared)
        && HasReason(Cleared, D.Handle, ELDObservedClearReason::Timeout));
    const FLDObservedFrameRead Stale = Receiver.Read();
    TestTrue(TEXT("Stale frame keeps no LastSeen unit or coverage"), Stale.Status == ELDObservedViewStatus::Stale && Stale.Frame
        && Stale.Frame->Units.Num() == 0 && Stale.Frame->Footprint.CurrentBits.Num() == 0 && !Receiver.FindUnit(D.Handle, 1, Seen));

    FLDWorldView Foreign = ActiveFrame(8, 1, 3);
    Foreign.WorldGeometryRevision = 2;
    Cleared.Reset();
    TestTrue(TEXT("Another world revision is rejected"), Receiver.AcceptFull(Foreign, World, Catalog, 30, Cleared, Error) == EResult::Rejected);
    FLDObservedUnitView TooHigh = ContenderUnit(3);
    TooHigh.Level = 17;
    TestTrue(TEXT("Levels above the approved maximum are rejected"), Full(8, 1, 3, {TooHigh}) == EResult::Rejected);

    FLDObservedFrameReceiver Deaths;
    FLDObservedUnitView E = ContenderUnit(1), F = ContenderUnit(2), G = ContenderUnit(3);
    FLDWorldView First = ActiveFrame(9, 1, 2);
    First.Units = {E, F, G};
    Cleared.Reset();
    TestTrue(TEXT("Termination fixture applies"), Deaths.AcceptFull(First, World, Catalog, 1, Cleared, Error) == EResult::Applied);
    FLDObservedTerminationNotice Notice;
    Notice.MatchGeneration = 9;
    Notice.Revision = 3;
    Notice.Termination = Death(E, 1, 1);
    // The killing blow's reaction rides on the termination to the falling copy.
    Notice.Termination.RecentReaction = uint8(ELDCombatReaction::Fog);
    Notice.Termination.RecentReactionElement = uint8(ELDCombatElement::Water);
    Notice.Termination.RecentReactionAgeMs = 30;
    Cleared.Reset();
    TestTrue(TEXT("Reliable termination reports ObservedDeath"), Deaths.AcceptTermination(Notice, Cleared, Error) == EResult::Applied
        && HasReason(Cleared, E.Handle, ELDObservedClearReason::ObservedDeath));
    TestTrue(TEXT("The termination carries its killing reaction to the clear"), Cleared.Num() == 1 && Cleared[0].Reaction == uint8(ELDCombatReaction::Fog)
        && Cleared[0].ReactionElement == uint8(ELDCombatElement::Water) && FMath::IsNearlyEqual(Cleared[0].ReactionAgeSeconds, .03f)
        && FMath::IsNearlyEqual(Cleared[0].ReactionAtServerSec, 3.97));
    FLDWorldView Recovery = ActiveFrame(9, 1, 5);
    Recovery.Units = {G};
    Recovery.RecentTerminations = {Death(E, 1, 1), Death(F, 1, 2)};
    Cleared.Reset();
    TestTrue(TEXT("A full view recovers a termination that overtook its notice"), Deaths.AcceptFull(Recovery, World, Catalog, 1.1, Cleared, Error) == EResult::Applied
        && HasReason(Cleared, F.Handle, ELDObservedClearReason::ObservedDeath) && !HasReason(Cleared, F.Handle, ELDObservedClearReason::FullSetRemoved)
        && !HasReason(Cleared, E.Handle, ELDObservedClearReason::ObservedDeath));
    Notice.Revision = 4;
    Notice.Termination = Death(F, 1, 2);
    Cleared.Reset();
    TestTrue(TEXT("The delayed notice is deduplicated"), Deaths.AcceptTermination(Notice, Cleared, Error) == EResult::Stale && Cleared.Num() == 0);
    Notice.Revision = 6;
    Notice.Termination = Death(G, 1, 3);
    Notice.Termination.ObservationEpoch = 99;
    Cleared.Reset();
    TestTrue(TEXT("A termination of another epoch cannot remove the current interval"), Deaths.AcceptTermination(Notice, Cleared, Error) == EResult::Applied
        && Cleared.Num() == 0 && Deaths.FindUnit(G.Handle, 3, Seen));
    Cleared.Reset();
    Deaths.Reset(ELDObservedClearReason::MatchEnded, Cleared);
    TestTrue(TEXT("Match end clears presentation without a death reason"), HasReason(Cleared, G.Handle, ELDObservedClearReason::MatchEnded)
        && Deaths.Read().Status == ELDObservedViewStatus::Unavailable && Deaths.Read().Frame == nullptr);

    // Server cadence behind these frames: the core-clock sample schedule of PublishAuthority.
    int64 DueMs = 0;
    bool bStarted = false;
    int32 Samples = 0;
    for (int32 Frame = 0; Frame < 620; ++Frame)
    {
        const int64 NowMs = int64(Frame) * 1000 / 62;
        if (!bStarted || NowMs >= DueMs)
        {
            ++Samples;
            DueMs = LDObservation::NextSampleDue(NowMs, DueMs, ALDVisionDirector::SamplePeriodMs, bStarted);
            bStarted = true;
        }
    }
    TestTrue(TEXT("62 FPS frame quantization keeps twenty observation samples per second"), Samples >= 199 && Samples <= 201);
    TestEqual(TEXT("A stalled tick skips old intervals without an immediate replay"), LDObservation::NextSampleDue(5000, 1000, 50, true), int64(5050));
    TestEqual(TEXT("A late ordinary frame keeps the scheduled phase"), LDObservation::NextSampleDue(64, 50, 50, true), int64(100));
    TestEqual(TEXT("The first sample starts the schedule at the current time"), LDObservation::NextSampleDue(7, 0, 50, false), int64(57));

    // A stream that timed out recovers with the next newer full frame; nothing from before the gap comes back.
    FLDObservedFrameReceiver Resumed;
    const FLDObservedUnitView PreGap = ContenderUnit(1), PostGap = ContenderUnit(2);
    FLDWorldView GapFirst = ActiveFrame(9, 1, 1), GapSecond = ActiveFrame(9, 1, 2);
    GapFirst.Units = {PreGap};
    GapSecond.Units = {PostGap};
    Cleared.Reset();
    TestTrue(TEXT("The resumed stream starts current"), Resumed.AcceptFull(GapFirst, World, Catalog, 40.0, Cleared, Error) == EResult::Applied);
    TestTrue(TEXT("The resumed stream times out"), Resumed.Tick(40.0 + FLDObservedFrameReceiver::StaleAfterSeconds + .01, Cleared)
        && Resumed.Read().Status == ELDObservedViewStatus::Stale);
    Cleared.Reset();
    TestTrue(TEXT("The next full frame after a timeout restores current sight without pre-gap units"),
        Resumed.AcceptFull(GapSecond, World, Catalog, 41.0, Cleared, Error) == EResult::Applied
        && Resumed.Read().Status == ELDObservedViewStatus::Current && Resumed.FindUnit(PostGap.Handle, 2, Seen) && !Resumed.FindUnit(PreGap.Handle, 1, Seen));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionHandlesTest, "Lockdown.Rules.DemoVision.Handles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionHandlesTest::RunTest(const FString& Parameters)
{
    FLDObserverLedger Ledger;
    FString Error;
    bool bReset = false;
    TArray<FGuid> Removed;
    TArray<FLDObservedUnitView> Units;
    TestFalse(TEXT("A ledger needs a match"), Ledger.Begin(0, Error));
    TestTrue(TEXT("Ledger begins unspawned"), Ledger.Begin(7, Error) && Ledger.Generation() == 1 && Ledger.Phase() == ELDLifePhase::Unspawned);
    FLDObservedTarget One = Target(FVector(300, 0, 2));
    TestFalse(TEXT("No living source authorizes nothing"), Ledger.Sample({&One}, Removed, Units, Error));
    TestTrue(TEXT("Spawning rotates the generation"), Ledger.Bind(ELDLifePhase::Alive, 1, bReset, Error) && bReset && Ledger.Generation() == 2);
    TestTrue(TEXT("Same life does not rotate"), Ledger.Bind(ELDLifePhase::Alive, 1, bReset, Error) && !bReset && Ledger.Generation() == 2);
    TestTrue(TEXT("First visibility opens an interval"), Ledger.Sample({&One}, Removed, Units, Error) && Units.Num() == 1 && Removed.Num() == 0);
    const FGuid FirstHandle = Units[0].Handle;
    const uint32 FirstEpoch = Units[0].ObservationEpoch;
    TestTrue(TEXT("Interval starts at state revision one"), Units[0].StateRevision == 1 && FirstEpoch == 1);
    One.Presented.FeetCm = FVector(350, 10, 2);
    One.FootCm = FVector(350, 10, 2);
    One.Presented.Facing = 99;
    TestTrue(TEXT("Continuous sight keeps the handle; pose is not a state revision"), Ledger.Sample({&One}, Removed, Units, Error)
        && Units.Num() == 1 && Units[0].Handle == FirstHandle && Units[0].ObservationEpoch == FirstEpoch && Units[0].StateRevision == 1);
    One.Presented.Health.CurrentP2 -= 100;
    TestTrue(TEXT("Presented field change advances only the state revision"), Ledger.Sample({&One}, Removed, Units, Error)
        && Units[0].Handle == FirstHandle && Units[0].StateRevision == 2);
    const FGuid ServerHit = FGuid::NewGuid();
    One.Presented.RecentHitAgePlusOneMs = 1;
    One.Presented.RecentHitId = ServerHit;
    TestTrue(TEXT("A visible hit has an interval-scoped identity"), Ledger.Sample({&One}, Removed, Units, Error)
        && Units[0].StateRevision == 3 && Units[0].RecentHitId.IsValid()
        && Units[0].RecentHitId != ServerHit && Units[0].RecentHitId == LDObservation::ScopedHitId(FirstHandle, ServerHit));
    const FGuid FirstScopedHit = Units[0].RecentHitId;
    One.Presented.RecentHitId = FGuid::NewGuid();
    TestTrue(TEXT("A second hit advances the presentation even while a hit is already visible"),
        Ledger.Sample({&One}, Removed, Units, Error) && Units[0].StateRevision == 4 && Units[0].RecentHitId != FirstScopedHit);
    One.Presented.RecentHitId = ServerHit;
    TestTrue(TEXT("Losing sight conceals the handle"), Ledger.Sample({}, Removed, Units, Error) && Removed.Num() == 1
        && Removed[0] == FirstHandle && Units.Num() == 0);
    FLDCombatBodyRef Bound;
    TestFalse(TEXT("No LastSeen binding survives concealment"), Ledger.FindBinding(FirstHandle, FirstEpoch, Bound));
    TestTrue(TEXT("Reappearance never reuses the hidden interval"), Ledger.Sample({&One}, Removed, Units, Error)
        && Units[0].Handle != FirstHandle && Units[0].ObservationEpoch > FirstEpoch && Units[0].RecentHitId != FirstScopedHit);
    const FGuid SecondHandle = Units[0].Handle;
    One.CleanseAtMs = 1200;
    One.Presented.RecentCleanseAgePlusOneMs = 39;
    TestTrue(TEXT("A visible cleanse is sent to a current observation interval"), Ledger.Sample({&One}, Removed, Units, Error)
        && Units[0].RecentCleanseAgePlusOneMs == 39);
    const uint32 CleanseRevision = Units[0].StateRevision;
    One.Presented.RecentCleanseAgePlusOneMs = 49;
    TestTrue(TEXT("Resampling one cleanse keeps its revision"), Ledger.Sample({&One}, Removed, Units, Error)
        && Units[0].StateRevision == CleanseRevision);
    One.CleanseAtMs = 1249;
    One.Presented.RecentCleanseAgePlusOneMs = 1;
    TestTrue(TEXT("A new cleanse while the first is still recent advances the revision"),
        Ledger.Sample({&One}, Removed, Units, Error) && Units[0].StateRevision == CleanseRevision + 1);
    FLDObservedTarget Reborn = One;
    Reborn.Body.Victim.Life = 2;
    Reborn.Body.BodyIdentity = FGuid::NewGuid();
    Reborn.Presented.RecentCleanseAgePlusOneMs = 25;
    TestTrue(TEXT("A target's new life is a new interval"), Ledger.Sample({&Reborn}, Removed, Units, Error)
        && Removed.Contains(SecondHandle) && Units[0].Handle != SecondHandle && Units[0].RecentCleanseAgePlusOneMs == 0);
    Reborn.Presented.RecentCleanseAgePlusOneMs = 55;
    TestTrue(TEXT("An event predating this visibility interval stays concealed on the next frame"),
        Ledger.Sample({&Reborn}, Removed, Units, Error) && Units[0].RecentCleanseAgePlusOneMs == 0);
    uint32 Before = 0, After = 0;
    TestTrue(TEXT("Revisions are strictly increasing"), Ledger.AllocateRevision(Before, Error) && Ledger.AllocateRevision(After, Error) && After == Before + 1);
    TestTrue(TEXT("Observer death rotates and clears"), Ledger.Bind(ELDLifePhase::Dead, 1, bReset, Error) && bReset && Ledger.Generation() == 3
        && !Ledger.IsBound(Reborn.Body));
    TestFalse(TEXT("A dead observer has no living source"), Ledger.Sample({&Reborn}, Removed, Units, Error));
    TestTrue(TEXT("Respawn rotates again"), Ledger.Bind(ELDLifePhase::Alive, 2, bReset, Error) && bReset && Ledger.Generation() == 4);
    {
        FLDObserverLedger Watcher;
        TestTrue(TEXT("A watcher begins"), Watcher.Begin(7, Error) && Watcher.Bind(ELDLifePhase::Alive, 1, bReset, Error));
        TestFalse(TEXT("A living observer follows nobody"), Watcher.NextInterval(Error));
        TestTrue(TEXT("Without a body it starts an interval for each body it follows"), Watcher.Bind(ELDLifePhase::Dead, 1, bReset, Error)
            && Watcher.NextInterval(Error) && Watcher.Generation() == 4 && Watcher.NextInterval(Error) && Watcher.Generation() == 5);
        TestTrue(TEXT("Its next life starts another"), Watcher.Bind(ELDLifePhase::Alive, 2, bReset, Error) && bReset && Watcher.Generation() == 6);
    }
    TArray<FLDObservedTarget> Crowd;
    Crowd.SetNum(LDObservation::MaxUnits + 1);
    TArray<const FLDObservedTarget*> All;
    for (int32 Index = 0; Index < Crowd.Num(); ++Index)
    {
        Crowd[Index] = Target(FVector(10 * Index, 0, 2));
        All.Add(&Crowd[Index]);
    }
    TestFalse(TEXT("Visible capacity overflow fails instead of truncating"), Ledger.Sample(All, Removed, Units, Error));
    TestTrue(TEXT("Overflow reports CapacityExceeded"), Error.Contains(TEXT("CapacityExceeded")) && Units.Num() == 0);
    All.Pop();
    TestTrue(TEXT("Exact capacity is accepted"), Ledger.Sample(All, Removed, Units, Error) && Units.Num() == LDObservation::MaxUnits);

    // Frames and concealments list units by observer-local handle. Neither frame position nor the epochs of
    // intervals opened together may follow canonical body order, or a client could follow a unit across intervals.
    FLDObserverLedger Ordering;
    TestTrue(TEXT("Ordering ledger alive"), Ordering.Begin(7, Error) && Ordering.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    TArray<FLDObservedTarget> Pair = {Target(FVector(100, 0, 2)), Target(FVector(200, 0, 2))};
    if (Pair[1].Body.Victim.EntityId < Pair[0].Body.Victim.EntityId) { Pair.Swap(0, 1); }
    constexpr int32 Cycles = 64;
    bool FramesByHandle = true, ConcealsByHandle = true, EpochsByHandle = true;
    int32 CanonicalFirst = 0, CanonicalLowerEpoch = 0;
    for (int32 Cycle = 0; Cycle < Cycles; ++Cycle)
    {
        if (!Ordering.Sample({&Pair[0], &Pair[1]}, Removed, Units, Error) || Units.Num() != 2) { FramesByHandle = false; break; }
        FramesByHandle &= Units[0].Handle < Units[1].Handle;
        EpochsByHandle &= Units[0].ObservationEpoch < Units[1].ObservationEpoch;
        CanonicalFirst += Units[0].ContenderId == Pair[0].Body.Victim.EntityId ? 1 : 0;
        CanonicalLowerEpoch += UnitOf(Units, Pair[0]).ObservationEpoch < UnitOf(Units, Pair[1]).ObservationEpoch ? 1 : 0;
        if (!Ordering.Sample({}, Removed, Units, Error) || Removed.Num() != 2) { ConcealsByHandle = false; break; }
        ConcealsByHandle &= Removed[0] < Removed[1];
    }
    TestTrue(TEXT("Frames list units by observer-local handle"), FramesByHandle);
    TestTrue(TEXT("Concealments list handles in handle order"), ConcealsByHandle);
    TestTrue(TEXT("Intervals opened together take epochs in handle order"), EpochsByHandle);
    // With fresh random handles, each check below fails with probability 2^-63.
    TestTrue(TEXT("Frame position does not follow canonical body order"), CanonicalFirst > 0 && CanonicalFirst < Cycles);
    TestTrue(TEXT("Epoch order does not follow canonical body order"), CanonicalLowerEpoch > 0 && CanonicalLowerEpoch < Cycles);
    return true;
}

// P1-D: a resisted control or a nullified hit (EventResisted / EventImmune) reaches only an observer that is its source or
// sees its source as well; other events and sourceless ones follow the body's own sight.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionBodyEventSourceTest, "Lockdown.Rules.DemoVision.BodyEventSource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionBodyEventSourceTest::RunTest(const FString& Parameters)
{
    FString Error;
    bool bReset = false;
    TArray<FGuid> Removed;
    TArray<FLDObservedUnitView> Units;
    const FGuid Watcher = FGuid::NewGuid();
    FLDObservedTarget Victim = Target(FVector(100, 0, 2)), Caster = Target(FVector(300, 0, 2));
    Victim.Presented.EventCue = LDObservation::EventResisted;
    Victim.Presented.EventCueAgePlusOneMs = 20;
    Victim.EventSourceEntity = Caster.Body.Victim.EntityId;
    FLDObserverLedger Ledger;
    TestTrue(TEXT("Ledger alive"), Ledger.Begin(7, Error) && Ledger.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    TestTrue(TEXT("A resist whose source the observer does not see is left out"),
        Ledger.Sample({&Victim}, Removed, Units, Error, Watcher) && Units.Num() == 1 && Units[0].EventCue == 0
        && Units[0].EventCueAgePlusOneMs == 0);
    const uint32 Revision = Units.Num() == 1 ? Units[0].StateRevision : 0;
    TestTrue(TEXT("Leaving it out does not advance the state revision"),
        Ledger.Sample({&Victim}, Removed, Units, Error, Watcher) && Units.Num() == 1 && Units[0].StateRevision == Revision);
    TestTrue(TEXT("It shows while the observer sees both bodies"),
        Ledger.Sample({&Victim, &Caster}, Removed, Units, Error, Watcher) && Units.Num() == 2
        && UnitOf(Units, Victim).EventCue == LDObservation::EventResisted && UnitOf(Units, Victim).EventCueAgePlusOneMs == 20);
    FLDObserverLedger Source;
    TestTrue(TEXT("Source ledger alive"), Source.Begin(7, Error) && Source.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    TestTrue(TEXT("The observer that tried the control sees its own resist"),
        Source.Sample({&Victim}, Removed, Units, Error, Caster.Body.Victim.EntityId) && Units.Num() == 1
        && Units[0].EventCue == LDObservation::EventResisted);
    const auto Shown = [&](uint8 Event, const FGuid& EventSource)
    {
        FLDObservedTarget Body = Target(FVector(500, 0, 2));
        Body.Presented.EventCue = Event;
        Body.Presented.EventCueAgePlusOneMs = 30;
        Body.EventSourceEntity = EventSource;
        FLDObserverLedger Fresh;
        bool bFreshReset = false;
        TArray<FGuid> FreshRemoved;
        TArray<FLDObservedUnitView> FreshUnits;
        FString FreshError;
        return Fresh.Begin(7, FreshError) && Fresh.Bind(ELDLifePhase::Alive, 1, bFreshReset, FreshError)
            && Fresh.Sample({&Body}, FreshRemoved, FreshUnits, FreshError, Watcher) && FreshUnits.Num() == 1
            && FreshUnits[0].EventCue == Event;
    };
    TestFalse(TEXT("A nullified hit from a hidden source is left out too"), Shown(LDObservation::EventImmune, FGuid::NewGuid()));
    TestTrue(TEXT("A resist without a source follows the body's sight"), Shown(LDObservation::EventResisted, FGuid()));
    TestTrue(TEXT("A rebound follows the body's sight whatever its source"), Shown(LDObservation::EventRebound, FGuid::NewGuid()));
    TestTrue(TEXT("A relocation follows the body's sight"), Shown(LDObservation::EventRelocated, FGuid()));
    return true;
}

// P1-D 迷雾消隐剪影: only leaving sight leaves a silhouette; the receiver's clear reasons decide it, never a later position.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionFogSilhouetteTest, "Lockdown.Rules.DemoVision.FogSilhouette",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionFogSilhouetteTest::RunTest(const FString& Parameters)
{
    using LDObservedPresentation::LeavesSilhouette;
    TestTrue(TEXT("A concealment and a full frame without the unit leave a silhouette"),
        LeavesSilhouette(ELDObservedClearReason::Conceal) && LeavesSilhouette(ELDObservedClearReason::FullSetRemoved));
    for (const ELDObservedClearReason Reason : {ELDObservedClearReason::ObservedDeath, ELDObservedClearReason::Timeout,
        ELDObservedClearReason::ObserverReset, ELDObservedClearReason::MatchReset, ELDObservedClearReason::Disconnected,
        ELDObservedClearReason::MatchEnded, ELDObservedClearReason::ProtocolRejected})
    {
        TestFalse(FString::Printf(TEXT("Clear reason %d leaves no silhouette"), int32(Reason)), LeavesSilhouette(Reason));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionTerminationTest, "Lockdown.Rules.DemoVision.Termination",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionTerminationTest::RunTest(const FString& Parameters)
{
    using ETerminate = FLDObserverLedger::ETerminate;
    FLDObserverLedger Ledger;
    FString Error;
    bool bReset = false;
    TArray<FGuid> Removed;
    TArray<FLDObservedUnitView> Units;
    FLDMatchContext Match;
    Match.Generation = 7;
    Match.LedgerMatch = FGuid::NewGuid();
    TestTrue(TEXT("Ledger alive"), Ledger.Begin(7, Error) && Ledger.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    FLDObservedTarget Seen = Target(FVector(100, 0, 2)), Pinned = Target(FVector(200, 0, 2)), Hidden = Target(FVector(300, 0, 2));
    TestTrue(TEXT("Two targets visible"), Ledger.Sample({&Seen, &Pinned}, Removed, Units, Error) && Units.Num() == 2
        && UnitOf(Units, Seen).Handle.IsValid() && UnitOf(Units, Pinned).Handle.IsValid());
    const FGuid SeenHandle = UnitOf(Units, Seen).Handle, PinnedHandle = UnitOf(Units, Pinned).Handle;
    const uint32 SeenEpoch = UnitOf(Units, Seen).ObservationEpoch, PinnedEpoch = UnitOf(Units, Pinned).ObservationEpoch;
    FLDObservedTerminationFact Fact;
    TestTrue(TEXT("An unwitnessed hidden death yields no termination"),
        Ledger.Terminate(Hidden.Body, Match, 4.0, 4000, Fact, Error) == ETerminate::NotBound);
    TestTrue(TEXT("A bound visible death terminates once"), Ledger.Terminate(Seen.Body, Match, 4.0, 4000, Fact, Error) == ETerminate::Terminated
        && Fact.Wire.Handle == SeenHandle && Fact.Wire.ObservationEpoch == SeenEpoch && Fact.Wire.TerminationSequence == 1
        && Fact.Wire.Generation == Ledger.Generation() && Fact.Victim == Seen.Body.Victim && Fact.OccurredAtSeconds == 4.0);
    TestTrue(TEXT("Termination is not repeated"), Ledger.Terminate(Seen.Body, Match, 4.0, 4000, Fact, Error) == ETerminate::NotBound);
    TestTrue(TEXT("The fact stays queryable by handle and epoch"), Ledger.FindTermination(SeenHandle, SeenEpoch) != nullptr);
    TestTrue(TEXT("A terminated interval is not concealed again"), Ledger.Sample({&Pinned}, Removed, Units, Error) && !Removed.Contains(SeenHandle));
    TArray<FLDObservedUnitTermination> Recent;
    Ledger.RecentTerminations(Recent);
    TestTrue(TEXT("Full views repeat the retained fact"), Recent.Num() == 1 && Recent[0].Handle == SeenHandle);

    TestFalse(TEXT("Orders cannot pin hidden handles"), Ledger.BindOrder(Move(5), SeenHandle, SeenEpoch, Error));
    TestTrue(TEXT("The current order pins a visible target"), Ledger.BindOrder(Move(5), PinnedHandle, PinnedEpoch, Error) && Ledger.HasOrderPin());
    TestTrue(TEXT("Rebinding the same terms is idempotent"), Ledger.BindOrder(Move(5), PinnedHandle, PinnedEpoch, Error));
    TestFalse(TEXT("An older order cannot replace the pin"), Ledger.BindOrder(Move(4), PinnedHandle, PinnedEpoch, Error));
    TestFalse(TEXT("An older release cannot clear the newer pin"), Ledger.ReleaseOrder(Move(4), Error) || !Ledger.HasOrderPin());
    FLDMoveIdentity OtherLife = Move(6);
    OtherLife.Life = 2;
    TestFalse(TEXT("Another life cannot pin"), Ledger.BindOrder(OtherLife, PinnedHandle, PinnedEpoch, Error));
    FLDObservedTarget Next = Target(FVector(400, 0, 2));
    TestTrue(TEXT("Replacement candidate visible"), Ledger.Sample({&Pinned, &Next}, Removed, Units, Error) && Units.Num() == 2
        && UnitOf(Units, Next).Handle.IsValid());
    const FGuid NextHandle = UnitOf(Units, Next).Handle;
    const uint32 NextEpoch = UnitOf(Units, Next).ObservationEpoch;
    TestFalse(TEXT("The same order cannot switch away from a living pinned target"), Ledger.BindOrder(Move(5), NextHandle, NextEpoch, Error));
    TestTrue(TEXT("The pinned target's witnessed death is retained for its order"),
        Ledger.Terminate(Pinned.Body, Match, 5.0, 5000, Fact, Error) == ETerminate::Terminated && Fact.Wire.TerminationSequence == 2);

    // Two retained facts plus fifteen more forces exactly one replacement at the sixteen-fact bound.
    TArray<FLDObservedTarget> Wave;
    Wave.SetNum(LDObservation::MaxTerminations - 1);
    TArray<const FLDObservedTarget*> WaveVisible = {&Next};
    for (int32 Index = 0; Index < Wave.Num(); ++Index)
    {
        Wave[Index] = Target(FVector(500 + 10 * Index, 0, 2));
        WaveVisible.Add(&Wave[Index]);
    }
    TestTrue(TEXT("A wave of visible targets"), Ledger.Sample(WaveVisible, Removed, Units, Error) && Units.Num() == LDObservation::MaxTerminations
        && !Removed.Contains(NextHandle));
    bool AllTerminated = true;
    for (const FLDObservedTarget& Victim : Wave)
    { AllTerminated &= Ledger.Terminate(Victim.Body, Match, 6.0, 6000, Fact, Error) == ETerminate::Terminated; }
    TestTrue(TEXT("Unbound presentation facts are replaced at capacity"), AllTerminated);
    TestTrue(TEXT("The order-bound fact is never silently dropped"), Ledger.FindTermination(PinnedHandle, PinnedEpoch) != nullptr);
    TestTrue(TEXT("The oldest unbound fact made room"), Ledger.FindTermination(SeenHandle, SeenEpoch) == nullptr);
    Ledger.RecentTerminations(Recent);
    TestEqual(TEXT("Retention stays bounded"), Recent.Num(), LDObservation::MaxTerminations);
    TestTrue(TEXT("After its pinned target died, the same order may switch targets"), Ledger.BindOrder(Move(5), NextHandle, NextEpoch, Error));
    TestTrue(TEXT("A newer order replaces the pin"), Ledger.BindOrder(Move(6), NextHandle, NextEpoch, Error));
    TestTrue(TEXT("Releasing the current order clears the pin"), Ledger.ReleaseOrder(Move(6), Error) && !Ledger.HasOrderPin());
    TestTrue(TEXT("Release without a pin is idempotent"), Ledger.ReleaseOrder(Move(6), Error));
    TestTrue(TEXT("Observer generation change drops facts and pins"), Ledger.Bind(ELDLifePhase::Dead, 1, bReset, Error) && bReset
        && Ledger.FindTermination(PinnedHandle, PinnedEpoch) == nullptr && !Ledger.HasOrderPin());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionSightTest, "Lockdown.Rules.DemoVision.Sight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionSightTest::RunTest(const FString& Parameters)
{
    FLDSightGeometry Sight;
    FString Error;
    const FLDWorldRevision World = DemoRevision();
    TestTrue(TEXT("Approved geometry builds"), Sight.Build(TestGeometry(), World, Whole(1400), LDVisionTestRange(), Error));
    const FVector West(-1000, 0, 2);
    TestTrue(TEXT("A tall sight blocker occludes"), Sight.Trace(West, FVector(300, 0, 2)) == ELDSightResult::Blocked);
    TestTrue(TEXT("Open ground is visible"), Sight.Trace(West, FVector(-1000, 1300, 2)) == ELDSightResult::Visible);
    TestTrue(TEXT("Touching a blocker corner occludes"), Sight.Trace(FVector(0, 1100, 2), FVector(200, 900, 2)) == ELDSightResult::Blocked);
    TestTrue(TEXT("The low stall blocks walking but not sight"), Sight.Trace(FVector(-1400, 1300, 2), FVector(-1400, 1900, 2)) == ELDSightResult::Visible);
    TestTrue(TEXT("The radius boundary is inclusive"), Sight.Trace(West, FVector(-1000, -1400, 2)) == ELDSightResult::Visible);
    TestTrue(TEXT("Beyond the radius is out of range"), Sight.Trace(West, FVector(-1000, -1400.01, 2)) == ELDSightResult::OutOfRange);
    TestTrue(TEXT("Points off the registered ground are invalid"), Sight.Trace(West, FVector(-5000.5, 0, 2)) == ELDSightResult::InvalidPoint);
    TestTrue(TEXT("Nonfinite points are invalid"), Sight.Trace(FVector(std::numeric_limits<double>::quiet_NaN(), 0, 2), West) == ELDSightResult::InvalidPoint);
    // One classification serves sampling, resolve, order pins and death witnesses.
    TestTrue(TEXT("Only visible sight resolves a target"), LDObservation::ResolveFromSight(ELDSightResult::Visible) == ELDObservedResolve::Resolved);
    TestTrue(TEXT("Range and blockers are ordinary unavailability"),
        LDObservation::ResolveFromSight(ELDSightResult::OutOfRange) == ELDObservedResolve::TargetUnavailable
        && LDObservation::ResolveFromSight(ELDSightResult::Blocked) == ELDObservedResolve::TargetUnavailable);
    TestTrue(TEXT("Invalid points and a stale world are authority faults, never a missing target"),
        LDObservation::ResolveFromSight(ELDSightResult::InvalidPoint) == ELDObservedResolve::AuthorityFault
        && LDObservation::ResolveFromSight(ELDSightResult::StaleWorld) == ELDObservedResolve::AuthorityFault);
    TestTrue(TEXT("A body off the registered ground faults instead of hiding"),
        LDObservation::ResolveFromSight(Sight.Trace(West, FVector(-5000.5, 0, 2))) == ELDObservedResolve::AuthorityFault);
    TestTrue(TEXT("Unbuilt sight geometry reports a stale world"), FLDSightGeometry().Trace(West, West) == ELDSightResult::StaleWorld);

    TArray<uint8> Bits;
    Sight.Coverage(West, Bits);
    const int32 Own = CoverageCellAt(Sight, -1000, 0);
    TestEqual(TEXT("Coverage is the fixed width x height bitmap"), Bits.Num(), LDObservation::CoverageBytes);
    TestTrue(TEXT("Coverage indexes y * width + x, low bit first"), LDObservation::CoverageBit(Bits, Own) && (Bits[Own / 8] & (1 << (Own % 8))) != 0);
    TestFalse(TEXT("Shadowed cells stay dark"), LDObservation::CoverageBit(Bits, CoverageCellAt(Sight, 500, 0)));
    TestFalse(TEXT("Cells beyond the radius stay dark"), LDObservation::CoverageBit(Bits, CoverageCellAt(Sight, -1000, 3000)));
    const FVector2D Centre = Sight.CellCentre(Own);
    TestTrue(TEXT("Cell centres use square cells in the padded ground bounds"), FMath::IsNearlyEqual(Centre.X, -984.375, 1e-9) && FMath::IsNearlyEqual(Centre.Y, 15.625, 1e-9));
    // Two observers on either side of the wall see the same target differently, in traces and coverage alike.
    const FVector East(1000, 0, 2), Between(300, 0, 2);
    TArray<uint8> EastBits;
    Sight.Coverage(East, EastBits);
    TestTrue(TEXT("Observers on either side of a wall see the same target differently"),
        Sight.Trace(West, Between) == ELDSightResult::Blocked && Sight.Trace(East, Between) == ELDSightResult::Visible
        && !LDObservation::CoverageBit(Bits, CoverageCellAt(Sight, 300, 0)) && LDObservation::CoverageBit(EastBits, CoverageCellAt(Sight, 300, 0)));

    FLDSightGeometry Wide;
    TestTrue(TEXT("Wide test radius builds"), Wide.Build(TestGeometry(), World, Whole(3000), LDVisionTestRange(), Error));
    TArray<uint8> WideBits;
    Wide.Coverage(West, WideBits);
    const FVector Edge(470, 1640, 2);
    TestTrue(TEXT("A unit sample can be visible inside a shadowed display cell"), Wide.Trace(West, Edge) == ELDSightResult::Visible
        && Wide.Trace(West, FVector(Wide.CellCentre(CoverageCellAt(Wide, Edge.X, Edge.Y)), 2)) == ELDSightResult::Blocked
        && !LDObservation::CoverageBit(WideBits, CoverageCellAt(Wide, Edge.X, Edge.Y)));

    FLDDemoWorldGeometry Short = TestGeometry();
    Short.Blockers[0].HeightCm = Whole(100);
    TestFalse(TEXT("A sight blocker below the sample height is rejected"), FLDSightGeometry().Build(Short, World, Whole(1400), LDVisionTestRange(), Error));
    FLDDemoWorldGeometry Clockwise = TestGeometry();
    Algo::Reverse(Clockwise.Blockers[0].PolygonCm);
    TestFalse(TEXT("A non-counterclockwise sight blocker is rejected"), FLDSightGeometry().Build(Clockwise, World, Whole(1400), LDVisionTestRange(), Error));
    FLDDemoWorldGeometry Layers = TestGeometry();
    const FLDDemoWorldSurface SecondLayer = Layers.Surfaces[0];
    Layers.Surfaces.Add(SecondLayer);
    TestFalse(TEXT("Observation is single-layer only"), FLDSightGeometry().Build(Layers, World, Whole(1400), LDVisionTestRange(), Error));
    TestFalse(TEXT("A radius is required"), FLDSightGeometry().Build(TestGeometry(), World, Whole(0), LDVisionTestRange(), Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionCoveragePublicationTest, "Lockdown.Rules.DemoVision.CoveragePublication",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionCoveragePublicationTest::RunTest(const FString& Parameters)
{
    FString Error;
    FLDSightGeometry Sight;
    FLDWorldRevision World = DemoRevision();
    if (!TestTrue(TEXT("Publication geometry builds"), Sight.Build(TestGeometry(), World, Whole(1400), LDVisionTestRange(), Error))) { return false; }
    const FVector West(-1000, 0, 2), East(1000, 0, 2);
    FLDObserverCoverage Human, AI;
    TArray<uint8> Expected, Actual;
    Sight.Coverage(West, Expected);
    FLDWorldView View = ActiveFrame(7, 3, 1);
    View.Units = {ContenderUnit(), CampUnit()};
    const auto DarkValidFrame = [&]()
    {
        View.Footprint.CurrentBits = Actual;
        return Actual.Num() == LDObservation::CoverageBytes
            && !Actual.ContainsByPredicate([](uint8 Byte) { return Byte != 0; }) && LDObservation::ValidateView(View, Error);
    };
    const double Hold = FLDObserverCoverage::MovingRefreshSeconds;
    double Now = 100;
    TestFalse(TEXT("A human's non-publication sample performs no coverage"), Human.Sample(Sight, West, Now, false, true, Actual));
    TestTrue(TEXT("A non-publication frame remains codec-valid, with a zero bitmap"), DarkValidFrame());
    TestFalse(TEXT("An AI never computes coverage, even at a publication boundary"), AI.Sample(Sight, East, Now, true, false, Actual));
    TestTrue(TEXT("An AI frame remains codec-valid, with its own units unchanged"), DarkValidFrame());
    TestTrue(TEXT("The first human publication computes coverage"), Human.Sample(Sight, West, Now, true, true, Actual));
    TestTrue(TEXT("The published human bitmap matches every reference byte"), Actual == Expected);
    TestFalse(TEXT("An unchanged foot and world reuse the prior coverage"), Human.Sample(Sight, West, Now + Hold * 4, true, true, Actual));
    TestTrue(TEXT("Reused coverage is byte-identical"), Actual == Expected);
    TestFalse(TEXT("Movement at a non-publication sample computes nothing"), Human.Sample(Sight, East, Now, false, true, Actual));
    TestTrue(TEXT("It does not copy an obsolete human bitmap into the internal frame"), DarkValidFrame());
    TestFalse(TEXT("A non-publication sample did not replace the stationary cache"), Human.Sample(Sight, West, Now, true, true, Actual));
    TestTrue(TEXT("The next stationary publication still carries the authorized bitmap"), Actual == Expected);
    TestFalse(TEXT("Movement within the moving refresh period reuses the last scan"), Human.Sample(Sight, East, Now + Hold * .5, true, true, Actual));
    TestTrue(TEXT("The held bitmap is the last scanned one"), Actual == Expected);
    Now += Hold;
    TestTrue(TEXT("Sub-millimetre movement invalidates once the period is due, without tolerance"),
        Human.Sample(Sight, West + FVector(.000001, 0, 0), Now, true, true, Actual));
    Now += Hold;
    TestTrue(TEXT("A changed foot height also invalidates"), Human.Sample(Sight, West + FVector(.000001, 0, 1), Now, true, true, Actual));
    Now += Hold;
    TestTrue(TEXT("A moved publication recomputes"), Human.Sample(Sight, East, Now, true, true, Actual));
    Sight.Coverage(East, Expected);
    TestTrue(TEXT("Moved coverage matches that observer, not the other side of the wall"), Actual == Expected);
    TestTrue(TEXT("A second observer cannot borrow the human's cached coverage"), AI.Sample(Sight, West, Now, true, true, Actual));
    Sight.Coverage(West, Expected);
    TestTrue(TEXT("Its first eligible publication uses its own source"), Actual == Expected);
    ++World.GeometryRevision;
    if (!TestTrue(TEXT("A new world revision builds"), Sight.Build(TestGeometry(), World, Whole(1400), LDVisionTestRange(), Error))) { return false; }
    TestTrue(TEXT("A changed world revision invalidates stationary coverage at once"), AI.Sample(Sight, West, Now, true, true, Actual));
    AI.Reset();
    TestTrue(TEXT("A life/generation reset invalidates even an identical source and world"), AI.Sample(Sight, West, Now, true, true, Actual));
    View.Footprint.CurrentBits = Actual;
    FLDWorldView Read;
    TestTrue(TEXT("Publication and AI-frame coverage selection never changes the unit fields"),
        Wire(View, Read) && Read.Units.Num() == 2 && Read.Units[0].Handle == View.Units[0].Handle
        && Read.Units[1].Handle == View.Units[1].Handle && Read.Footprint.CurrentBits == Actual);
    // Slicing: a fresh scan has no bits to keep. It only starts at its sample and publishes a zero bitmap until Advance
    // completes it within FirstScanFrames frames, even when every frame's budget is already spent; a movement rescan only
    // starts at its sample and keeps the previous bits while Advance runs it a slice at a time, completing bit for bit.
    FLDObserverCoverage Sliced;
    const double Spent = FPlatformTime::Seconds() - 1.;
    TestFalse(TEXT("A sliced first sample only starts its scan"), Sliced.Sample(Sight, East, Now, true, true, Actual, nullptr, true));
    TestTrue(TEXT("and publishes a zero bitmap while it scans"), Sliced.IsFirstScan() && DarkValidFrame());
    TestFalse(TEXT("A later sample before it completes does not start it over"), Sliced.Sample(Sight, East, Now, true, true, Actual, nullptr, true));
    TestTrue(TEXT("and still publishes the zero bitmap"), Sliced.IsFirstScan() && DarkValidFrame());
    int32 FirstFrames = 0;
    bool bFirstDone = false;
    while (!bFirstDone && FirstFrames < 100000) { bFirstDone = Sliced.Advance(Sight, Now, Spent); ++FirstFrames; }
    TestTrue(FString::Printf(TEXT("With every frame's budget spent it completes within %d frames (%d)"),
        FLDObserverCoverage::FirstScanFrames, FirstFrames), bFirstDone && FirstFrames <= FLDObserverCoverage::FirstScanFrames
        && !Sliced.IsScanning());
    TestFalse(TEXT("The completed first scan is then published as is"), Sliced.Sample(Sight, East, Now, true, true, Actual, nullptr, true));
    Sight.Coverage(East, Expected);
    TestTrue(TEXT("and matches an unsliced scan"), Actual == Expected);
    const TArray<uint8> EastBits = Expected;
    Now += Hold;
    TestFalse(TEXT("A sliced movement rescan only starts at its sample"), Sliced.Sample(Sight, West, Now, true, true, Actual, nullptr, true));
    TestTrue(TEXT("and keeps the previous bits while it scans"), Sliced.IsScanning() && Actual == EastBits);
    int32 Frames = 0;
    while (Sliced.IsScanning() && Frames < 100000) { Sliced.Advance(Sight, Now, Spent); ++Frames; }
    TestTrue(FString::Printf(TEXT("It completes over later frames (%d)"), Frames), !Sliced.IsScanning() && Frames > 2);
    Sight.Coverage(West, Expected);
    TestFalse(TEXT("The completed coverage is then published as is"), Sliced.Sample(Sight, West, Now, true, true, Actual, nullptr, true));
    TestTrue(TEXT("and matches an unsliced scan"), Actual == Expected);
    // The refresh period counts from the accepted rescan: one whose slices outlast it lets the next move start at once.
    Now += Hold;
    Sliced.Sample(Sight, East, Now, true, true, Actual, nullptr, true);
    for (int32 Slice = 0; Sliced.IsScanning() && Slice < 100000; ++Slice) { Sliced.Advance(Sight, Now + Hold * 2, Spent); }
    Now += Hold;
    Sliced.Sample(Sight, West, Now, true, true, Actual, nullptr, true);
    TestTrue(TEXT("A rescan that outlasted the refresh period lets the next move start at once"), Sliced.IsScanning());
    for (int32 Slice = 0; Sliced.IsScanning() && Slice < 100000; ++Slice) { Sliced.Advance(Sight, Now, Spent); }
    // A prop that breaks (or comes back) between slices starts the scan over: what remains is a whole scan's slices.
    Now += Hold;
    Sliced.Sample(Sight, East, Now, true, true, Actual, nullptr, true);
    for (int32 Slice = 0; Slice < 3; ++Slice) { Sliced.Advance(Sight, Now, Spent); }
    Sight.SetBlockerSerial(Sight.BlockerSerial() + 1);
    int32 After = 0;
    while (Sliced.IsScanning() && After < 100000) { Sliced.Advance(Sight, Now, Spent); ++After; }
    FLDObserverCoverage Reference;
    Reference.Sample(Sight, West, Now, true, true, Actual, nullptr, true);
    for (int32 Slice = 0; Reference.IsScanning() && Slice < 100000; ++Slice) { Reference.Advance(Sight, Now, Spent); }
    Reference.Sample(Sight, East, Now + Hold, true, true, Actual, nullptr, true);
    int32 WholeScan = 0;
    while (Reference.IsScanning() && WholeScan < 100000) { Reference.Advance(Sight, Now, Spent); ++WholeScan; }
    TestEqual(TEXT("A sight-blocker change mid-scan starts it over"), After, WholeScan);
    Sliced.Sample(Sight, East, Now, true, true, Actual, nullptr, true);
    TestTrue(TEXT("and it completes as an unsliced scan would"), Actual == EastBits);
    return true;
}

// #97 tiers: a level-1 plateau east of the wall with a level-2 plateau on it, a ramp from the ground onto its west edge
// and a tree standing on level 1.
FLDDemoWorldGeometry TieredGeometry()
{
    const auto At = [](int64 X, int64 Y, int64 Z) { FLDDemoWorldPoint Point = Ground(X, Y); Point.Z = Whole(Z); return Point; };
    FLDDemoWorldGeometry Geometry = TestGeometry();
    FLDDemoWorldPlateau Low;
    Low.Id = TEXT("hill_1");
    Low.Level = 1;
    Low.PolygonCm = {At(2000, -500, 150), At(3000, -500, 150), At(3000, 500, 150), At(2000, 500, 150)};
    FLDDemoWorldPlateau High;
    High.Id = TEXT("hill_2");
    High.Level = 2;
    High.PolygonCm = {At(2400, -200, 300), At(2800, -200, 300), At(2800, 200, 300), At(2400, 200, 300)};
    Geometry.Plateaus = {Low, High};
    FLDDemoWorldRamp Ramp;
    Ramp.Id = TEXT("ramp_0");
    Ramp.LowerLevel = 0;
    Ramp.PolygonCm = {At(1700, 100, 0), At(1700, -100, 0), At(2000, -100, 150), At(2000, 100, 150)};
    Geometry.Ramps = {Ramp};
    FLDDemoWorldBlocker Tree;
    Tree.Id = TEXT("tree_1");
    Tree.SurfaceId = Geometry.Surfaces[0].Id;
    Tree.Shape = ELDDemoWorldBlockerShape::Cylinder;
    Tree.CenterCm = At(2200, 300, 150);
    Tree.RadiusCm = Whole(50);
    Tree.HeightCm = Whole(200);
    Tree.BlocksMovement = true;
    Tree.BlocksSight = true;
    Geometry.Blockers.Add(Tree);
    return Geometry;
}

// Actual terrain and prop geometry determine occlusion independently of the smooth range modifier.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionTieredSightTest, "Lockdown.Rules.DemoVision.TieredSight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionTieredSightTest::RunTest(const FString& Parameters)
{
    FLDSightGeometry Sight, Wide;
    FString Error;
    if (!TestTrue(TEXT("Tiered geometry builds"), Sight.Build(TieredGeometry(), DemoRevision(), Whole(1400), LDVisionTestRange(), Error))
        || !TestTrue(TEXT("Wide tiered geometry builds"), Wide.Build(TieredGeometry(), DemoRevision(), Whole(3000), LDVisionTestRange(), Error))) { return false; }
    const FVector GroundEye(1000, 0, 0), RampEye(1850, 0, 75), LowEye(2100, 0, 150), HighEye(2600, 0, 300);
    TestTrue(TEXT("Reduced uphill radius rejects the distant high platform"), Sight.Trace(GroundEye, LowEye) == ELDSightResult::OutOfRange);
    TestTrue(TEXT("High ground sees low ground"), Sight.Trace(LowEye, GroundEye) == ELDSightResult::Visible);
    TestTrue(TEXT("A ramp sees the low ground"), Sight.Trace(RampEye, GroundEye) == ELDSightResult::Visible);
    TestTrue(TEXT("Low ground can see up the actual ramp"), Sight.Trace(GroundEye, RampEye) == ELDSightResult::Visible);
    TestTrue(TEXT("A ramp can see the nearby upper platform below its eye"), Sight.Trace(RampEye, LowEye) == ELDSightResult::Visible);
    TestTrue(TEXT("The plateau sees down its ramp"), Sight.Trace(LowEye, RampEye) == ELDSightResult::Visible);
    TestTrue(TEXT("Level 1 does not see level 2, level 2 sees level 1"),
        Sight.Trace(LowEye, HighEye) == ELDSightResult::Blocked && Sight.Trace(HighEye, LowEye) == ELDSightResult::Visible);
    TestTrue(TEXT("Level 2 sees the ground over level 1"), Sight.Trace(HighEye, FVector(1500, 0, 0)) == ELDSightResult::Visible);
    TestTrue(TEXT("A plateau between two ground points hides them from each other"),
        Wide.Trace(FVector(1500, 0, 0), FVector(3500, 0, 0)) == ELDSightResult::Blocked
        && Wide.Trace(FVector(1500, 700, 0), FVector(3500, 700, 0)) == ELDSightResult::Visible);
    TestTrue(TEXT("A sufficiently tall wall blocks actual sight from both ground and level 1"),
        Wide.Trace(GroundEye, FVector(-300, 0, 0)) == ELDSightResult::Blocked
        && Wide.Trace(LowEye, FVector(-300, 0, 0)) == ELDSightResult::Blocked);
    TestTrue(TEXT("A tree occludes actual eye-to-ground sight from either height"),
        Sight.Trace(FVector(2050, 300, 150), FVector(2350, 300, 150)) == ELDSightResult::Blocked
        && Sight.Trace(FVector(2500, 150, 300), FVector(2100, 380, 150)) == ELDSightResult::Blocked);
    TArray<uint8> GroundBits, LowBits;
    Sight.Coverage(GroundEye, GroundBits);
    Sight.Coverage(LowEye, LowBits);
    TestTrue(TEXT("Ground coverage lights the ground and leaves the plateau dark"),
        LDObservation::CoverageBit(GroundBits, CoverageCellAt(Wide, 1500, 300)) && !LDObservation::CoverageBit(GroundBits, CoverageCellAt(Wide, 2200, -300)));
    TestTrue(TEXT("Plateau coverage lights the ground below it"), LDObservation::CoverageBit(LowBits, CoverageCellAt(Wide, 1300, 300)));
    FLDDemoWorldGeometry Floating = TieredGeometry();
    Floating.Blockers.Last().CenterCm.Z = Whole(75);
    TestFalse(TEXT("A sight blocker off every flat level is rejected"), FLDSightGeometry().Build(Floating, DemoRevision(), Whole(1400), LDVisionTestRange(), Error));
    return true;
}

// P1-D 坡道视线对称 (方案 A): feet joined by the ramp's walkable ground see each other both ways, each line still within
// its own uphill or downhill range; across a cliff only the high side sees, and prop occlusion keeps its direction.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionRampMutualSightTest, "Lockdown.Rules.DemoVision.RampMutualSight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionRampMutualSightTest::RunTest(const FString& Parameters)
{
    FLDSightGeometry Sight, Screened;
    FString Error;
    FLDDemoWorldGeometry ScreenedGeometry = TieredGeometry();
    // A sight-only screen bodies walk through, just past the ramp approach: its top (121 cm) is below the approach eye's
    // line up to the plateau but above the plateau eye's line down to the approach.
    FLDDemoWorldBlocker Screen;
    Screen.Id = TEXT("screen_0");
    Screen.SurfaceId = ScreenedGeometry.Surfaces[0].Id;
    Screen.PolygonCm = {Ground(1550, -50), Ground(1570, -50), Ground(1570, 50), Ground(1550, 50)};
    Screen.HeightCm = Whole(121);
    Screen.BlocksMovement = false;
    Screen.BlocksSight = true;
    ScreenedGeometry.Blockers.Add(Screen);
    if (!TestTrue(TEXT("Tiered geometry builds"), Sight.Build(TieredGeometry(), DemoRevision(), Whole(1400), LDVisionTestRange(), Error))
        || !TestTrue(TEXT("Screened tiered geometry builds"),
            Screened.Build(ScreenedGeometry, DemoRevision(), Whole(1400), LDVisionTestRange(), Error))) { return false; }
    // The approach eye's line up the ramp grazes its crest, which the plateau eye looks straight down past.
    const FVector Approach(1500, 0, 0), PastCrest(2100, 0, 150);
    TestTrue(TEXT("The ramp joins its approach and the plateau with walkable ground"),
        Sight.WalkableConnection(Approach, PastCrest) && Sight.WalkableConnection(PastCrest, Approach));
    TestTrue(TEXT("The ramp's approach and the plateau past its crest see each other both ways"),
        Sight.Trace(Approach, PastCrest) == ELDSightResult::Visible && Sight.Trace(PastCrest, Approach) == ELDSightResult::Visible);
    // Downhill the plateau eye's line grazes the crest, which the eye on the ramp looks straight up past.
    const FVector Plateau(2300, 0, 150), RampMiddle(1850, 0, 75);
    TestTrue(TEXT("The plateau and the middle of its ramp see each other both ways"),
        Sight.Trace(Plateau, RampMiddle) == ELDSightResult::Visible && Sight.Trace(RampMiddle, Plateau) == ELDSightResult::Visible);
    TestTrue(TEXT("Mutual terrain sight never lends the shorter uphill line the downhill range"),
        Sight.Trace(FVector(1000, 0, 0), PastCrest) == ELDSightResult::OutOfRange
        && Sight.Trace(PastCrest, FVector(1000, 0, 0)) == ELDSightResult::Visible);
    const FVector BelowCliff(1500, -300, 0), AboveCliff(2100, -300, 150);
    TestFalse(TEXT("A cliff breaks the walkable connection"), Sight.WalkableConnection(BelowCliff, AboveCliff));
    TestTrue(TEXT("Across a cliff only the high side sees"),
        Sight.Trace(BelowCliff, AboveCliff) == ELDSightResult::Blocked && Sight.Trace(AboveCliff, BelowCliff) == ELDSightResult::Visible);
    TestTrue(TEXT("Prop occlusion is never made mutual"),
        Screened.Trace(Approach, PastCrest) == ELDSightResult::Visible && Screened.Trace(PastCrest, Approach) == ELDSightResult::Blocked);
    TArray<uint8> Bits;
    Sight.Coverage(Approach, Bits);
    const int32 Cell = CoverageCellAt(Sight, PastCrest.X, PastCrest.Y);
    TestTrue(TEXT("Coverage authorizes exactly what the mutual trace does"),
        LDObservation::CoverageBit(Bits, Cell) == (Sight.Trace(Approach, FVector(Sight.CellCentre(Cell), 0)) == ELDSightResult::Visible));
    return true;
}

// #97: a tree is an upright cylinder; its closed disc blocks sight like a polygon blocker's closed outline.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionTreeSightTest, "Lockdown.Rules.DemoVision.TreeSight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionTreeSightTest::RunTest(const FString& Parameters)
{
    FLDDemoWorldGeometry Geometry = TestGeometry();
    FLDDemoWorldBlocker Tree;
    Tree.Id = TEXT("tree");
    Tree.SurfaceId = Geometry.Surfaces[0].Id;
    Tree.Shape = ELDDemoWorldBlockerShape::Cylinder;
    Tree.CenterCm = Ground(-2000, -2000);
    Tree.RadiusCm = Whole(50);
    Tree.HeightCm = Whole(200);
    Tree.BlocksMovement = true;
    Tree.BlocksSight = true;
    Geometry.Blockers.Add(Tree);
    FLDSightGeometry Sight;
    FString Error;
    if (!TestTrue(TEXT("Geometry with a tree builds"), Sight.Build(Geometry, DemoRevision(), Whole(1400), LDVisionTestRange(), Error))) { return false; }
    TestTrue(TEXT("A sight line through the trunk is blocked"),
        Sight.Trace(FVector(-2500, -2000, 2), FVector(-1500, -2000, 2)) == ELDSightResult::Blocked);
    TestTrue(TEXT("A sight line touching the trunk's edge is blocked"),
        Sight.Trace(FVector(-2500, -1950, 2), FVector(-1500, -1950, 2)) == ELDSightResult::Blocked);
    TestTrue(TEXT("A sight line just past the trunk is visible"),
        Sight.Trace(FVector(-2500, -1949, 2), FVector(-1500, -1949, 2)) == ELDSightResult::Visible);
    TestTrue(TEXT("A target behind the trunk is hidden, beside it visible"),
        Sight.Trace(FVector(-2600, -2000, 2), FVector(-1900, -2000, 2)) == ELDSightResult::Blocked
        && Sight.Trace(FVector(-2600, -2000, 2), FVector(-1900, -1800, 2)) == ELDSightResult::Visible);
    TArray<uint8> Bits;
    Sight.Coverage(FVector(-2600, -2000, 2), Bits);
    TestFalse(TEXT("Coverage leaves the trunk's shadow dark"), LDObservation::CoverageBit(Bits, CoverageCellAt(Sight, -1700, -2000)));
    TestTrue(TEXT("Coverage lights the open ground beside the shadow"), LDObservation::CoverageBit(Bits, CoverageCellAt(Sight, -1700, -1600)));
    FLDDemoWorldGeometry Low = Geometry;
    Low.Blockers.Last().HeightCm = Whole(100);
    TestFalse(TEXT("A sight-blocking tree below the sample height is rejected"), FLDSightGeometry().Build(Low, DemoRevision(), Whole(1400), LDVisionTestRange(), Error));
    FLDDemoWorldGeometry Flat = Geometry;
    Flat.Blockers.Last().RadiusCm = Whole(0);
    TestFalse(TEXT("A tree without a radius is rejected"), FLDSightGeometry().Build(Flat, DemoRevision(), Whole(1400), LDVisionTestRange(), Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionActionCueTest, "Lockdown.Rules.DemoVision.ActionCues",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionActionCueTest::RunTest(const FString& Parameters)
{
    FLDWorldView View = ActiveFrame(7, 3, 41);
    View.Units = {ContenderUnit(1), CampUnit(2)};
    View.Units[0].ActionCue = ELDObservedActionCue::Cast;
    View.Units[0].ActionCueAgeMs = 180;
    View.Units[0].ActionCueImpactDelayMs = 300;
    View.Units[0].HitLook = ELDObservedHitLook::Water;
    View.Units[0].RecentHitAgePlusOneMs = 21;
    View.Units[0].RecentHitId = FGuid::NewGuid();
    View.Units[0].HitFlags = LDObservation::ShieldAbsorbed;
    View.Units[1].HitLook = ELDObservedHitLook::Electric;
    View.Units[1].RecentHitAgePlusOneMs = 41;
    View.Units[1].RecentHitId = FGuid::NewGuid();
    View.Units[1].HitFlags = LDObservation::Critical | LDObservation::ShieldAbsorbed | LDObservation::ShieldBroken | LDObservation::Threaded;
    View.Units[0].ActionAbility = 7;
    View.Units[0].EventCue = LDObservation::EventRebound;
    View.Units[0].EventCueAgePlusOneMs = 31;
    View.Units[0].RecentCleanseAgePlusOneMs = 21;
    FLDWorldView Read;
    TestTrue(TEXT("Cues, their ages and release timing round-trip"), Wire(View, Read) && Read.Units.Num() == 2
        && Read.Units[0].ActionCue == ELDObservedActionCue::Cast && Read.Units[0].ActionCueAgeMs == 180
        && Read.Units[0].ActionCueImpactDelayMs == 300 && Read.Units[0].HitLook == ELDObservedHitLook::Water
        && Read.Units[0].RecentHitAgePlusOneMs == 21 && Read.Units[0].RecentHitId == View.Units[0].RecentHitId
        && Read.Units[0].HitFlags == LDObservation::ShieldAbsorbed
        && Read.Units[0].ActionAbility == 7 && Read.Units[1].ActionCue == ELDObservedActionCue::None
        && Read.Units[1].ActionCueAgeMs == 0 && Read.Units[1].HitLook == ELDObservedHitLook::Electric
        && Read.Units[1].RecentHitAgePlusOneMs == 41 && Read.Units[1].RecentHitId == View.Units[1].RecentHitId
        && Read.Units[1].HitFlags == (LDObservation::Critical | LDObservation::ShieldAbsorbed | LDObservation::ShieldBroken | LDObservation::Threaded)
        && Read.Units[0].EventCue == LDObservation::EventRebound && Read.Units[0].EventCueAgePlusOneMs == 31
        && Read.Units[0].RecentCleanseAgePlusOneMs == 21 && Read.Units[1].RecentCleanseAgePlusOneMs == 0
        && Read.Units[1].EventCue == 0 && Read.Units[1].EventCueAgePlusOneMs == 0);
    FString Error;
    {
        FLDObservedUnitView Event = ContenderUnit();
        Event.EventCue = LDObservation::EventAttached;
        Event.EventCueAgePlusOneMs = 1;
        TestTrue(TEXT("A body event is public with its age"), LDObservation::ValidateUnit(Event, Error));
        Event.EventCue = LDObservation::EventImmune;
        TestTrue(TEXT("A hit nullified by protection is a public body event (ST-02)"), LDObservation::ValidateUnit(Event, Error));
        Event.EventCue = LDObservation::EventAttached;
        Event.RecentCleanseAgePlusOneMs = LDObservation::RecentHitWindowMs + 1;
        TestFalse(TEXT("A stale cleanse is rejected"), LDObservation::ValidateUnit(Event, Error));
        Event.RecentCleanseAgePlusOneMs = 0;
        Event.EventCueAgePlusOneMs = 0;
        TestFalse(TEXT("A body event needs its age"), LDObservation::ValidateUnit(Event, Error));
        Event.EventCue = LDObservation::MaxBodyEvent + 1;
        Event.EventCueAgePlusOneMs = 1;
        TestFalse(TEXT("An unknown body event is refused"), LDObservation::ValidateUnit(Event, Error));
    }
    for (const ELDObservedActionCue Cue : {ELDObservedActionCue::None, ELDObservedActionCue::Attack, ELDObservedActionCue::Cast})
    {
        FLDObservedUnitView Unit = ContenderUnit();
        Unit.ActionCue = Cue;
        Unit.ActionCueAgeMs = Cue == ELDObservedActionCue::None ? 0 : 250;
        Unit.ActionCueImpactDelayMs = Cue == ELDObservedActionCue::None ? 0 : 300;
        TestTrue(*FString::Printf(TEXT("Cue %d is a public cue"), int32(Cue)), LDObservation::ValidateUnit(Unit, Error));
        Unit.RecentHitAgePlusOneMs = 251;
        Unit.RecentHitId = FGuid::NewGuid();
        TestTrue(*FString::Printf(TEXT("A hit is visible with cue %d"), int32(Cue)), LDObservation::ValidateUnit(Unit, Error));
    }
    FLDObservedUnitView Unknown = ContenderUnit();
    Unknown.ActionCue = static_cast<ELDObservedActionCue>(3);
    TestFalse(TEXT("Cue 3 is retired: being hit is never a pose"), LDObservation::ValidateUnit(Unknown, Error));
    FLDObservedUnitView Aged = ContenderUnit();
    Aged.ActionCueAgeMs = 1;
    TestFalse(TEXT("No cue carries no age"), LDObservation::ValidateUnit(Aged, Error));
    FLDObservedUnitView DelayedWithoutCue = ContenderUnit();
    DelayedWithoutCue.ActionCueImpactDelayMs = 1;
    TestFalse(TEXT("No cue carries no impact delay"), LDObservation::ValidateUnit(DelayedWithoutCue, Error));
    FLDObservedUnitView DelayedHit = ContenderUnit();
    DelayedHit.RecentHitAgePlusOneMs = 2;
    DelayedHit.RecentHitId = FGuid::NewGuid();
    DelayedHit.ActionCueImpactDelayMs = 1;
    TestFalse(TEXT("A hit alone has no action-release time"), LDObservation::ValidateUnit(DelayedHit, Error));
    FLDObservedUnitView UncuedHitLook=ContenderUnit();
    UncuedHitLook.HitLook=ELDObservedHitLook::Fire;
    TestFalse(TEXT("A unit without a recent hit cannot carry a hit look"), LDObservation::ValidateUnit(UncuedHitLook,Error));
    FLDObservedUnitView UnknownHitLook=ContenderUnit();
    UnknownHitLook.RecentHitAgePlusOneMs=2;
    UnknownHitLook.RecentHitId=FGuid::NewGuid();
    UnknownHitLook.HitLook=static_cast<ELDObservedHitLook>(255);
    TestFalse(TEXT("An unknown hit look is refused"), LDObservation::ValidateUnit(UnknownHitLook,Error));
    FLDObservedUnitView UnknownHitFlags = UnknownHitLook;
    UnknownHitFlags.HitLook = ELDObservedHitLook::None;
    UnknownHitFlags.HitFlags = 0x08;
    TestFalse(TEXT("Unknown impact flags are refused"), LDObservation::ValidateUnit(UnknownHitFlags,Error));
    UnknownHitFlags.HitFlags = LDObservation::ShieldBroken;
    TestFalse(TEXT("A shield cannot break without absorbing this hit"), LDObservation::ValidateUnit(UnknownHitFlags,Error));
    UnknownHitFlags.HitFlags = LDObservation::Critical;
    UnknownHitFlags.RecentHitAgePlusOneMs = 0;
    UnknownHitFlags.RecentHitId.Invalidate();
    TestFalse(TEXT("Impact flags require a recent hit"), LDObservation::ValidateUnit(UnknownHitFlags,Error));
    FLDObservedUnitView MissingHitId = ContenderUnit();
    MissingHitId.RecentHitAgePlusOneMs = 1;
    TestFalse(TEXT("A visible hit requires its identity"), LDObservation::ValidateUnit(MissingHitId,Error));
    MissingHitId.RecentHitAgePlusOneMs = 0;
    MissingHitId.RecentHitId = FGuid::NewGuid();
    TestFalse(TEXT("A hit identity cannot outlive its visible cue"), LDObservation::ValidateUnit(MissingHitId,Error));
    FLDObservedUnitView CastHit = ContenderUnit();
    CastHit.ActionCue = ELDObservedActionCue::Cast;
    CastHit.RecentHitAgePlusOneMs = 1;
    CastHit.RecentHitId = FGuid::NewGuid();
    TestTrue(TEXT("A generic hit at the current instant is visible while casting"), LDObservation::ValidateUnit(CastHit,Error));
    CastHit.RecentHitAgePlusOneMs = LDObservation::RecentHitWindowMs;
    TestTrue(TEXT("The last millisecond of the visible hit window is allowed"), LDObservation::ValidateUnit(CastHit,Error));
    CastHit.RecentHitAgePlusOneMs = LDObservation::RecentHitWindowMs + 1;
    TestFalse(TEXT("A stale hit is rejected"), LDObservation::ValidateUnit(CastHit,Error));
    CastHit.ActionCue = ELDObservedActionCue::None;
    CastHit.RecentHitAgePlusOneMs = 1;
    TestTrue(TEXT("An idle unit shows a hit without changing pose"), LDObservation::ValidateUnit(CastHit,Error));
    FLDObservedHitReceipt Receipt;
    Receipt.MatchGeneration = View.MatchGeneration;
    Receipt.ObserverLife = View.ObserverLife;
    Receipt.Generation = View.Generation;
    Receipt.Handle = View.Units[0].Handle;
    Receipt.ObservationEpoch = View.Units[0].ObservationEpoch;
    Receipt.HitId = View.Units[0].RecentHitId;
    Receipt.OccurredAtMs = 12500;
    FLDObservedFrameRead Current{&View, ELDObservedViewStatus::Current, 1};
    float Age = -1.f;
    TestTrue(TEXT("A fresh hit for the current visible interval is accepted"),
        LDObservedPresentation::ImmediateHitAge(Current,Receipt,12.52,Age) && FMath::IsNearlyEqual(Age,.02f));
    FLDObservedFrameRead Stale{&View, ELDObservedViewStatus::Stale, 1};
    TestFalse(TEXT("A stale frame cannot show an immediate hit"), LDObservedPresentation::ImmediateHitAge(Stale,Receipt,12.52,Age));
    FLDObservedHitReceipt Wrong = Receipt;
    Wrong.MatchGeneration++;
    TestFalse(TEXT("A prior match cannot show a hit"), LDObservedPresentation::ImmediateHitAge(Current,Wrong,12.52,Age));
    Wrong = Receipt; Wrong.ObserverLife++;
    TestFalse(TEXT("A different observer life cannot show a hit"), LDObservedPresentation::ImmediateHitAge(Current,Wrong,12.52,Age));
    Wrong = Receipt; Wrong.Generation++;
    TestFalse(TEXT("A reset observation generation cannot show a hit"), LDObservedPresentation::ImmediateHitAge(Current,Wrong,12.52,Age));
    Wrong = Receipt; Wrong.ObservationEpoch++;
    TestFalse(TEXT("An old target interval cannot show a hit"), LDObservedPresentation::ImmediateHitAge(Current,Wrong,12.52,Age));
    Wrong = Receipt; Wrong.Handle = FGuid::NewGuid();
    TestFalse(TEXT("A hidden or unknown target cannot show a hit"), LDObservedPresentation::ImmediateHitAge(Current,Wrong,12.52,Age));
    Wrong = Receipt; Wrong.HitId.Invalidate();
    TestFalse(TEXT("An immediate hit needs an identity"), LDObservedPresentation::ImmediateHitAge(Current,Wrong,12.52,Age));
    TestFalse(TEXT("An expired immediate hit is not replayed"), LDObservedPresentation::ImmediateHitAge(Current,Receipt,12.81,Age));
    TestFalse(TEXT("A future hit is not shown"), LDObservedPresentation::ImmediateHitAge(Current,Receipt,12.4,Age));
    Receipt.bIncoming=true;
    TestTrue(TEXT("A visible attacker mark has only the remainder of its 1.5 seconds"),
        LDObservedPresentation::ImmediateHitAge(Current,Receipt,13.7,Age)&&FMath::IsNearlyEqual(Age,1.2f)
        &&!LDObservedPresentation::ImmediateHitAge(Current,Receipt,14.,Age));
    ++Receipt.ObservationEpoch;
    TestFalse(TEXT("An attacker mark cannot carry over a concealment"),LDObservedPresentation::ImmediateHitAge(Current,Receipt,12.6,Age));
    // A cast may name its public ability at that moment (user-approved CB-P10 amendment); nothing else may.
    FLDObservedUnitView Named = ContenderUnit();
    Named.ActionCue = ELDObservedActionCue::Cast;
    Named.ActionCueAgeMs = 30;
    Named.ActionAbility = 7;
    TestTrue(TEXT("A cast may name its ability"), LDObservation::ValidateUnit(Named, Error));
    Named.ActionCue = ELDObservedActionCue::Attack;
    TestFalse(TEXT("Only a cast names an ability"), LDObservation::ValidateUnit(Named, Error));
    for (uint8 Seat = 0; Seat < LDObservation::MaxPresentations; ++Seat)
    {
        FLDObservedUnitView Unit = ContenderUnit();
        Unit.Presentation = Seat;
        TestTrue(*FString::Printf(TEXT("Roster seat %d is a contender presentation"), Seat), LDObservation::ValidateUnit(Unit, Error));
    }
    // One distinct body tint per seat; camp NPCs never wear a contender tint and the two tiers differ.
    for (uint8 A = 0; A < LDObservation::MaxPresentations; ++A)
    {
        for (uint8 B = A + 1; B < LDObservation::MaxPresentations; ++B)
        {
            TestFalse(*FString::Printf(TEXT("Seats %d and %d have different tints"), A, B),
                ULDHumanoidVisualComponent::ContenderTint(A).Equals(ULDHumanoidVisualComponent::ContenderTint(B), .05f));
        }
        for (const ELDDemoMonsterId Monster : {ELDDemoMonsterId::MonsterScavenger, ELDDemoMonsterId::MonsterGuardian})
        {
            TestFalse(TEXT("Camp NPCs never wear a contender tint"),
                ULDHumanoidVisualComponent::MonsterTint(uint8(Monster)).Equals(ULDHumanoidVisualComponent::ContenderTint(A), .05f));
        }
    }
    TestFalse(TEXT("The two camp tiers look different"), ULDHumanoidVisualComponent::MonsterTint(uint8(ELDDemoMonsterId::MonsterScavenger))
        .Equals(ULDHumanoidVisualComponent::MonsterTint(uint8(ELDDemoMonsterId::MonsterGuardian)), .05f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionCampLookVariantTest, "Lockdown.Rules.DemoVision.CampLookVariants",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionCampLookVariantTest::RunTest(const FString& Parameters)
{
    // A crowd of one creature must read apart from a top-down camera: members differ in head dye (and slightly in height).
    for (const ELDDemoMonsterId Monster : {ELDDemoMonsterId::MonsterScavenger, ELDDemoMonsterId::MonsterGuardian, ELDDemoMonsterId::MonsterAdvisor})
    {
        FLinearColor Dye;
        FVector Scale;
        ULDHumanoidVisualComponent::MonsterVariant(uint8(Monster), 0, Dye, Scale);
        TestTrue(TEXT("Variant 0 keeps the source look"), Dye.A == 0.f && Scale.Equals(FVector::OneVector));
        TSet<uint32> Dyes;
        float MinHeight = 2.f, MaxHeight = 0.f;
        for (int32 Variant = 1; Variant <= 255; ++Variant)
        {
            ULDHumanoidVisualComponent::MonsterVariant(uint8(Monster), uint8(Variant), Dye, Scale);
            Dyes.Add(GetTypeHash(Dye.ToFColor(false)));
            TestTrue(TEXT("A variant keeps the build (the tier sets the size)"), Scale.X == 1. && Scale.Y == 1.);
            MinHeight = FMath::Min(MinHeight, float(Scale.Z)); MaxHeight = FMath::Max(MaxHeight, float(Scale.Z));
        }
        TestTrue(*FString::Printf(TEXT("Creature %d members wear at least six head looks (%d)"), int32(Monster), Dyes.Num()), Dyes.Num() >= 6);
        // Tier bodies stand 13 cm apart (168..233 cm): ±2.5% keeps neighbouring tiers from overlapping.
        TestTrue(*FString::Printf(TEXT("Creature %d heights stay within ±2.5%% so the tiers still read by height (%.3f..%.3f)"), int32(Monster), MinHeight, MaxHeight),
            MinHeight >= .975f && MaxHeight <= 1.025f);
    }
    FLinearColor Dye;
    FVector Scale;
    ULDHumanoidVisualComponent::MonsterVariant(uint8(ELDDemoMonsterId::MonsterDean), 77, Dye, Scale);
    TestTrue(TEXT("The Boss never varies"), Dye.A == 0.f && Scale.Equals(FVector::OneVector));
    TestTrue(TEXT("Camp bodies grow by tier: 0.90 / 1.00 / 1.10 / 1.20 / 1.35 / 1.50"),
        ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::Low)) == .90f
        && ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::Mid)) == 1.f
        && ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::High)) == 1.10f
        && ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::Upper)) == 1.20f
        && ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::Elite)) == 1.35f
        && ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::Ancient)) == 1.50f
        && ULDHumanoidVisualComponent::TierBodyScale(uint8(ELDDemoCampTier::Boss)) == 1.f);
    FString Error;
    FLDObservedUnitView Contender = ContenderUnit();
    Contender.LookVariant = 7;
    TestFalse(TEXT("A contender carries no camp look variant"), LDObservation::ValidateUnit(Contender, Error));
    FLDObservedUnitView Member = CampUnit();
    Member.LookVariant = 200;
    TestTrue(TEXT("A camp member may carry its look variant: ") + Error, LDObservation::ValidateUnit(Member, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionProjectileTest, "Lockdown.Rules.DemoVision.Projectiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionProjectileTest::RunTest(const FString& Parameters)
{
    constexpr double PositionToleranceCm = 0.05 + UE_KINDA_SMALL_NUMBER;
    auto Flight = [](const FVector& Position, uint16 Heading = 0)
    {
        FLDObservedProjectileView Projectile;
        Projectile.Handle = FGuid::NewGuid();
        Projectile.PositionCm = Position;
        Projectile.Heading = Heading;
        Projectile.Look = ELDObservedProjectileLook::Chalk;
        return Projectile;
    };
    FLDWorldView Full = ActiveFrame(7, 3, 41);
    Full.Units = {ContenderUnit(1)};
    for (int32 Index = 0; Index < LDObservation::MaxProjectiles; ++Index)
    { Full.Projectiles.Add(Flight(FVector(10.37 + Index * 50, -20.62, 2.04), uint16(4000 * Index))); }
    FLDWorldView Read;
    {
        FLDWorldView Sent = Full;
        auto& Bolt = Sent.Projectiles[0];
        Bolt.Look = ELDObservedProjectileLook::SkillProjectile;
        Bolt.FlightVisual = LDObservation::ExtendedSkillFlight | LDObservation::OngoingSkillFlight
            | uint8(3 << LDObservation::FlightTierShift);
        FLDWorldView Received;
        TestTrue(TEXT("Visible directional flight retains its visual flags and speed look on the wire"),
            Wire(Sent, Received) && !Received.Projectiles.IsEmpty() && Received.Projectiles[0].FlightVisual == Bolt.FlightVisual
            && LDObservation::FlightTierOf(Received.Projectiles[0].FlightVisual) == 3);
        FString Reason;
        Bolt.Look = ELDObservedProjectileLook::Chalk;
        TestFalse(TEXT("Other flight looks decline directional visual flags"), LDObservation::ValidateProjectile(Bolt, Reason));
        Bolt.Look = ELDObservedProjectileLook::SkillProjectile;
        // Schema 50: bit 16 is now the returning flight's (ReturningSkillFlight); schema 52: 32 is the basic attack's flight
        // (BasicFlight) and 64 stays unknown.
        Bolt.FlightVisual = 64;
        TestFalse(TEXT("Unknown flight presentation bits are refused"), LDObservation::ValidateProjectile(Bolt, Reason));
        Bolt.FlightVisual = LDObservation::BasicFlight;
        TestFalse(TEXT("The basketball bit is not a skill flight's"), LDObservation::ValidateProjectile(Bolt, Reason));
        {
            FLDWorldView BallSent = Full;
            auto& Ball = BallSent.Projectiles[0];
            Ball.Look = ELDObservedProjectileLook::Chalk;
            Ball.FlightVisual = LDObservation::BasicFlight;
            TestTrue(TEXT("A basic attack's chalk flight may wear the basketball"), LDObservation::ValidateProjectile(Ball, Reason));
            FLDWorldView BallReceived;
            TestTrue(TEXT("The basketball bit survives the wire on a chalk flight"),
                Wire(BallSent, BallReceived) && !BallReceived.Projectiles.IsEmpty()
                && BallReceived.Projectiles[0].FlightVisual == LDObservation::BasicFlight);
            Ball.FlightVisual = LDObservation::BasicFlight | LDObservation::OngoingSkillFlight;
            TestFalse(TEXT("A chalk flight carries no skill flight flags"), LDObservation::ValidateProjectile(Ball, Reason));
        }
        Bolt.FlightVisual = LDObservation::ReturningSkillFlight;
        FLDWorldView Back = Sent;
        Back.Projectiles[0] = Bolt;
        FLDWorldView BackRead;
        TestTrue(TEXT("A returning flight keeps its return look on the wire"), Wire(Back, BackRead) && !BackRead.Projectiles.IsEmpty()
            && (BackRead.Projectiles[0].FlightVisual & LDObservation::ReturningSkillFlight) != 0);
    }
    {
        // Schema 50 (mechanics feel pass): a creation's kind and its health and life shares ride a bag, wall or tape record only.
        FLDWorldView Sent = Full;
        auto& Wall = Sent.Projectiles[0];
        Wall.Look = ELDObservedProjectileLook::BagWall;
        Wall.RadiusCm = 30.f;
        Wall.LengthCm = 440.f;
        Wall.HealthQ = 128;
        Wall.TimeQ = 40;
        auto& Board = Sent.Projectiles[1];
        Board.Look = ELDObservedProjectileLook::Bag;
        Board.RadiusCm = 40.f;
        Board.Creation = LDObservation::CreationBoard;
        auto& Link = Sent.Projectiles[2];
        Link.Look = ELDObservedProjectileLook::CordonTape;
        Link.RadiusCm = 20.f;
        Link.LengthCm = 400.f;
        Link.Creation = LDObservation::CreationLinkLine;
        FLDWorldView Received;
        TestTrue(TEXT("A creation's kind and shares survive the wire"), Wire(Sent, Received) && Received.Projectiles.Num() >= 3
            && Received.Projectiles[0].HealthQ == 128 && Received.Projectiles[0].TimeQ == 40
            && Received.Projectiles[1].Creation == LDObservation::CreationBoard
            && Received.Projectiles[2].Creation == LDObservation::CreationLinkLine);
        FString Reason;
        FLDObservedProjectileView Odd = Wall;
        Odd.Look = ELDObservedProjectileLook::Chalk;
        TestFalse(TEXT("A flight carries no creation fields"), LDObservation::ValidateProjectile(Odd, Reason));
        Odd = Wall;
        Odd.Creation = LDObservation::CreationBoard;
        TestFalse(TEXT("A wall is a plain creation"), LDObservation::ValidateProjectile(Odd, Reason));
        Odd = Link;
        Odd.Creation = LDObservation::CreationStake;
        TestFalse(TEXT("A line is a tape or a link"), LDObservation::ValidateProjectile(Odd, Reason));
        Odd = Board;
        Odd.Creation = LDObservation::CreationTape;
        TestFalse(TEXT("A bag is plain, a board or a stake"), LDObservation::ValidateProjectile(Odd, Reason));
    }
    {
        // S3 (schema 49): a recipe's area keeps its gold-rim mark on the wire; no other look may carry it.
        FLDWorldView Sent = Full;
        auto& Area = Sent.Projectiles[0];
        Area.Look = ELDObservedProjectileLook::AreaMagic;
        Area.RadiusCm = 240.f;
        Area.bRecipe = true;
        FLDWorldView Received;
        TestTrue(TEXT("A recipe area keeps its mark on the wire"), Wire(Sent, Received) && !Received.Projectiles.IsEmpty()
            && Received.Projectiles[0].bRecipe && !Received.Projectiles[1].bRecipe);
        FString Reason;
        Area.Look = ELDObservedProjectileLook::Chalk;
        TestFalse(TEXT("A flight carries no recipe mark"), LDObservation::ValidateProjectile(Area, Reason));
    }
    TestTrue(TEXT("A full set of flights round-trips"), Wire(Full, Read) && Read.Projectiles.Num() == LDObservation::MaxProjectiles);
    bool bSame = Read.Projectiles.Num() == Full.Projectiles.Num();
    for (int32 Index = 0; bSame && Index < Full.Projectiles.Num(); ++Index)
    {
        const FLDObservedProjectileView& Sent = Full.Projectiles[Index];
        const FLDObservedProjectileView& Got = Read.Projectiles[Index];
        bSame = Got.Handle == Sent.Handle && Got.Heading == Sent.Heading && Got.Look == Sent.Look
            && Got.WarningRemainingMs == Sent.WarningRemainingMs && Got.PositionCm.Equals(Sent.PositionCm, PositionToleranceCm);
    }
    TestTrue(TEXT("Every flight keeps its handle, heading, look and quantized position"), bSame);
    {
        // A creation's cue and a bag's blast ride the record.
        FLDWorldView Cued = ActiveFrame(7, 3, 43);
        auto Bag = Flight(FVector(40, 60, 2));
        Bag.Look = ELDObservedProjectileLook::Bag;
        Bag.RadiusCm = 50.f;
        Bag.Cue = LDObservation::CueZapped;
        Bag.CueAgePlusOneMs = 12;
        Bag.CueFromCm = FVector(-200, 60, 2);
        auto Burst = Flight(FVector(80, 60, 2));
        Burst.Look = ELDObservedProjectileLook::CreationBurst;
        Burst.RadiusCm = 150.f;
        Burst.Elements = 1; // fire (LDObservation::MainElementOf)
        // A wall's blast lies along its line.
        auto WallBurst = Flight(FVector(120, 60, 2), 16384);
        WallBurst.Look = ELDObservedProjectileLook::CreationBurst;
        WallBurst.RadiusCm = 220.f;
        WallBurst.LengthCm = 880.f;
        Cued.Projectiles = {Bag, Burst, WallBurst};
        FLDWorldView CuedRead;
        TestTrue(TEXT("A creation cue and a creation burst round-trip"), Wire(Cued, CuedRead) && CuedRead.Projectiles.Num() == 3
            && CuedRead.Projectiles[0].Cue == LDObservation::CueZapped && CuedRead.Projectiles[0].CueAgePlusOneMs == 12
            && FVector(CuedRead.Projectiles[0].CueFromCm).Equals(FVector(-200, 60, 2), PositionToleranceCm)
            && CuedRead.Projectiles[1].Look == ELDObservedProjectileLook::CreationBurst && CuedRead.Projectiles[1].Cue == 0
            && CuedRead.Projectiles[1].Elements == 1);
        TestTrue(TEXT("A wall's blast round-trips with its line"), CuedRead.Projectiles.Num() == 3
            && CuedRead.Projectiles[2].Look == ELDObservedProjectileLook::CreationBurst
            && FMath::IsNearlyEqual(CuedRead.Projectiles[2].LengthCm, 880.f, 1.f) && CuedRead.Projectiles[2].Heading == 16384);
        FString CueError;
        Bag.CueAgePlusOneMs = 0;
        TestFalse(TEXT("A creation cue needs its age"), LDObservation::ValidateProjectile(Bag, CueError));
        Bag.Cue = 0;
        TestFalse(TEXT("No cue carries no origin"), LDObservation::ValidateProjectile(Bag, CueError));
    }
    for (const auto Look : {ELDObservedProjectileLook::SkillProjectile, ELDObservedProjectileLook::Sock, ELDObservedProjectileLook::ChalkReturn,
        ELDObservedProjectileLook::SockReturn, ELDObservedProjectileLook::BookShadow,
        ELDObservedProjectileLook::FlyerArming, ELDObservedProjectileLook::FlyerArmed, ELDObservedProjectileLook::SpeechCone,
        ELDObservedProjectileLook::AreaPlain, ELDObservedProjectileLook::AreaMagic, ELDObservedProjectileLook::AreaFire,
        ELDObservedProjectileLook::AreaWater, ELDObservedProjectileLook::AreaElectric,ELDObservedProjectileLook::AreaChill,
        ELDObservedProjectileLook::AreaRot,ELDObservedProjectileLook::Road,
        ELDObservedProjectileLook::ConeWarning,ELDObservedProjectileLook::LineWarning})
    {
        FLDWorldView Effects=ActiveFrame(7,3,42);
        auto Effect=Flight(FVector(20,30,2));
        Effect.Look=Look;
        const bool bArea=Look==ELDObservedProjectileLook::AreaPlain || Look==ELDObservedProjectileLook::AreaMagic
            || Look==ELDObservedProjectileLook::AreaFire || Look==ELDObservedProjectileLook::AreaWater
            || Look==ELDObservedProjectileLook::AreaElectric || Look==ELDObservedProjectileLook::AreaChill
            || Look==ELDObservedProjectileLook::AreaRot;
        Effect.bOwn=true;
        if(Look==ELDObservedProjectileLook::ConeWarning)
        {Effect.RadiusCm=600.f;Effect.AngleDegrees=60.f;Effect.WarningRemainingMs=800;}
        else if(Look==ELDObservedProjectileLook::LineWarning)
        {Effect.RadiusCm=80.f;Effect.LengthCm=400.f;Effect.WarningRemainingMs=800;}
        else if(Look==ELDObservedProjectileLook::Road)
        {Effect.RadiusCm=45.f;Effect.LengthCm=600.f;}
        else if (bArea)
        {
            Effect.RadiusCm=240.f;
            Effect.WarningRemainingMs=Look==ELDObservedProjectileLook::AreaFire ? 900 : 0;
        }
        else if (Look!=ELDObservedProjectileLook::SkillProjectile && Look!=ELDObservedProjectileLook::Sock && Look!=ELDObservedProjectileLook::ChalkReturn
            && Look!=ELDObservedProjectileLook::SockReturn)
        {
            Effect.RadiusCm=Look==ELDObservedProjectileLook::SpeechCone ? 450.f : 180.f;
            Effect.InnerRadiusCm=Look==ELDObservedProjectileLook::SpeechCone ? 0.f : 80.f;
            Effect.AngleDegrees=Look==ELDObservedProjectileLook::SpeechCone ? 70.f : 0.f;
        }
        Effects.Projectiles.Add(Effect);
        FLDWorldView RoundTrip;
        TestTrue(TEXT("Approved flight/area geometry round-trips without private caster or build fields"),
            Wire(Effects,RoundTrip) && RoundTrip.Projectiles.Num()==1
            && RoundTrip.Projectiles[0].Look==Look && RoundTrip.Projectiles[0].RadiusCm==Effect.RadiusCm
            && RoundTrip.Projectiles[0].InnerRadiusCm==Effect.InnerRadiusCm
            && RoundTrip.Projectiles[0].AngleDegrees==Effect.AngleDegrees
            && RoundTrip.Projectiles[0].LengthCm==Effect.LengthCm && RoundTrip.Projectiles[0].bOwn
            && RoundTrip.Projectiles[0].WarningRemainingMs==Effect.WarningRemainingMs);
    }
    auto With = [&Full](TFunction<void(FLDWorldView&)> Change) { FLDWorldView View = Full; Change(View); return View; };
    TestFalse(TEXT("Flights beyond the bound refused"), Encodes(With([&Flight](FLDWorldView& V) { V.Projectiles.Add(Flight(FVector(0, 0, 2))); })));
    TestFalse(TEXT("A flight cannot reuse a unit handle"), Encodes(With([](FLDWorldView& V) { V.Projectiles[0].Handle = V.Units[0].Handle; })));
    TestFalse(TEXT("Flights have unique handles"), Encodes(With([](FLDWorldView& V) { V.Projectiles[1].Handle = V.Projectiles[0].Handle; })));
    TestFalse(TEXT("A flight requires a handle"), Encodes(With([](FLDWorldView& V) { V.Projectiles[0].Handle.Invalidate(); })));
    TestFalse(TEXT("Unknown flight look refused"), Encodes(With([](FLDWorldView& V) { V.Projectiles[0].Look = static_cast<ELDObservedProjectileLook>(255); })));
    TestFalse(TEXT("A flight cannot carry a landing warning"), Encodes(With([](FLDWorldView& V) { V.Projectiles[0].WarningRemainingMs=1; })));
    TestFalse(TEXT("A flight cannot smuggle another effect's geometry"),
        Encodes(With([](FLDWorldView& V) { V.Projectiles[0].RadiusCm=180; })));
    TestFalse(TEXT("A road without actual walked length is refused"),
        Encodes(With([](FLDWorldView& V) { V.Projectiles[0].Look=ELDObservedProjectileLook::Road;V.Projectiles[0].RadiusCm=45; })));
    TestFalse(TEXT("A non-road cannot carry an invented path"),
        Encodes(With([](FLDWorldView& V) { V.Projectiles[0].LengthCm=600; })));
    TestFalse(TEXT("A return flight cannot carry a ground-effect shape"),
        Encodes(With([](FLDWorldView& V) { V.Projectiles[0].Look=ELDObservedProjectileLook::ChalkReturn; V.Projectiles[0].RadiusCm=180; })));
    TestFalse(TEXT("A trap must declare its visible radii"),
        Encodes(With([](FLDWorldView& V) { V.Projectiles[0].Look=ELDObservedProjectileLook::FlyerArmed; })));
    TestFalse(TEXT("Flights beyond the finite range refused"), Encodes(With([](FLDWorldView& V) { V.Projectiles[0].PositionCm = FVector(1000001, 0, 2); })));
    TestFalse(TEXT("A frame without a living source carries no flight"), Encodes(With([](FLDWorldView& V)
    { V.Footprint = FLDObservedFootprint(); V.Units.Reset(); })));

    // Selection uses the unit sight rule, nearest first and bounded; a flight beyond the ground is merely out of sight.
    FString Error;
    FLDSightGeometry Sight;
    TestTrue(TEXT("Sight builds"), Sight.Build(TestGeometry(), DemoRevision(), Whole(1400), LDVisionTestRange(), Error));
    const FVector West(-600, 0, 2);
    auto Fact = [](const FVector& Position, const FVector2D& Heading = FVector2D(1, 0))
    {
        FLDObservedProjectileFact Out;
        Out.Key = FGuid::NewGuid();
        Out.PositionCm = Position;
        Out.Heading = Heading;
        return Out;
    };
    const TArray<FLDObservedProjectileFact> Facts = {Fact(FVector(-900, 0, 2)), Fact(FVector(300, 0, 2)), Fact(FVector(-600, 2000, 2)),
        Fact(FVector(-650, 50, 2)), Fact(FVector(9000, 0, 2))};
    TArray<const FLDObservedProjectileFact*> Visible;
    const auto BySight = [](const FLDObservedProjectileFact&) { return ELDObservedFlightAccess::Sight; };
    TestTrue(TEXT("Only flights in sight are selected, nearest first (wall, range and ground edge exclude the rest)"),
        LDObservation::SelectVisibleProjectiles(Sight, West, Facts, BySight, Visible, Error) && Visible.Num() == 2 && Visible[0] == &Facts[3] && Visible[1] == &Facts[0]);
    auto Incoming=Fact(West);Incoming.Look=ELDObservedProjectileLook::LineWarning;Incoming.RadiusCm=80;Incoming.LengthCm=1600;
    TestTrue(TEXT("An incoming line remains visible when its locked origin is in sight but its midpoint is behind the wall"),
        Sight.Trace(West,West+FVector(800,0,0))==ELDSightResult::Blocked
        && LDObservation::SelectVisibleProjectiles(Sight,West,TArray<FLDObservedProjectileFact>{Incoming},BySight,Visible,Error)
        && Visible.Num()==1);
    TArray<FLDObservedProjectileFact> Many;
    for (int32 Index = 0; Index < LDObservation::MaxProjectiles + 4; ++Index) { Many.Add(Fact(FVector(-600 + Index * 2, 100, 2))); }
    TestTrue(TEXT("Selection keeps the nearest bounded set"), LDObservation::SelectVisibleProjectiles(Sight, West, Many, BySight, Visible, Error)
        && Visible.Num() == LDObservation::MaxProjectiles && Visible[0] == &Many[0] && Visible.Last() == &Many[LDObservation::MaxProjectiles - 1]);
    const TArray<FLDObservedProjectileFact> Broken = {Fact(FVector(std::numeric_limits<double>::quiet_NaN(), 0, 2))};
    TestFalse(TEXT("A non-finite flight is a fault, not a hidden one"), LDObservation::SelectVisibleProjectiles(Sight, West, Broken, BySight, Visible, Error));

    // Observer-local handles: fresh per visibility interval, never the flight key, dropped with the observer generation.
    FLDObserverLedger Ledger;
    bool bReset = false;
    TestTrue(TEXT("Ledger begins alive"), Ledger.Begin(7, Error) && Ledger.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    const FLDObservedProjectileFact A = Fact(FVector(-700, 0, 2));
    FLDObservedProjectileFact B = Fact(FVector(-800, 0, 2), FVector2D(0, 1));
    B.Look=ELDObservedProjectileLook::SockReturn;
    auto HandleAt = [](const TArray<FLDObservedProjectileView>& Views, const FVector& Position)
    {
        const FLDObservedProjectileView* Found = Views.FindByPredicate([&Position](const FLDObservedProjectileView& View)
        { return FVector(View.PositionCm).Equals(Position, 1.0); });
        return Found ? Found->Handle : FGuid();
    };
    TArray<FGuid> Removed;
    TArray<FLDObservedProjectileView> Out;
    TestTrue(TEXT("Two flights open"), Ledger.SampleProjectiles({&A, &B}, Removed, Out, Error) && Out.Num() == 2 && Removed.IsEmpty());
    const FGuid FirstA = HandleAt(Out, A.PositionCm), FirstB = HandleAt(Out, B.PositionCm);
    const FLDObservedProjectileView* Northward = Out.FindByPredicate([&FirstB](const FLDObservedProjectileView& View) { return View.Handle == FirstB; });
    TestTrue(TEXT("Handles are fresh opaque GUIDs, never the flight key"), FirstA.IsValid() && FirstB.IsValid() && FirstA != A.Key && FirstB != B.Key);
    TestTrue(TEXT("Heading is the quantized planar yaw"), Northward && Northward->Heading == 16384);
    TestTrue(TEXT("A visible return retains its public look through the observer ledger"),
        Northward && Northward->Look==ELDObservedProjectileLook::SockReturn);
    TestTrue(TEXT("A flight keeps its handle while in sight; one that left is removed"), Ledger.SampleProjectiles({&A}, Removed, Out, Error)
        && Out.Num() == 1 && Out[0].Handle == FirstA && Removed.Num() == 1 && Removed[0] == FirstB);
    TestTrue(TEXT("An ended flight is removed"), Ledger.SampleProjectiles({}, Removed, Out, Error) && Out.IsEmpty() && Removed.Num() == 1 && Removed[0] == FirstA);
    TestTrue(TEXT("Re-entering sight opens a fresh handle"), Ledger.SampleProjectiles({&A}, Removed, Out, Error) && Out.Num() == 1 && Out[0].Handle != FirstA);
    TestFalse(TEXT("Visible flights need unique keys"), Ledger.SampleProjectiles({&A, &A}, Removed, Out, Error));
    TArray<const FLDObservedProjectileFact*> TooMany;
    for (int32 Index = 0; Index <= LDObservation::MaxProjectiles; ++Index) { TooMany.Add(&Many[Index]); }
    TestFalse(TEXT("Flights beyond the bound are a capacity fault"), Ledger.SampleProjectiles(TooMany, Removed, Out, Error));
    TestTrue(TEXT("A new observer generation drops every flight binding"), Ledger.Bind(ELDLifePhase::Dead, 1, bReset, Error) && bReset
        && Ledger.SampleProjectiles({}, Removed, Out, Error) && Removed.IsEmpty() && Out.IsEmpty());
    TestFalse(TEXT("A dead observer authorizes no flight"), Ledger.SampleProjectiles({&A}, Removed, Out, Error));

    // A creation cue's origin is judged per observer: one behind the wall shows from the creation, one in sight keeps its point.
    FLDObservedProjectileFact Moved = Fact(FVector(-650, 50, 2));
    Moved.Cue = LDObservation::CueMoved;
    Moved.CueAgePlusOneMs = 1;
    Moved.CueFromCm = FVector(300, 0, 2);
    const FVector East(250, 0, 2);
    TSet<const FLDObservedProjectileFact*> HiddenWest, HiddenEast;
    TestTrue(TEXT("A cue origin behind the wall is hidden from the west observer"),
        LDObservation::HiddenCueOrigins(Sight, West, {&Moved}, BySight, HiddenWest, Error) && HiddenWest.Contains(&Moved));
    TestTrue(TEXT("The same origin stays in sight for the east observer"),
        LDObservation::HiddenCueOrigins(Sight, East, {&Moved}, BySight, HiddenEast, Error) && HiddenEast.IsEmpty());
    FLDObserverLedger WestLedger, EastLedger;
    TestTrue(TEXT("Both cue ledgers begin alive"), WestLedger.Begin(7, Error) && WestLedger.Bind(ELDLifePhase::Alive, 1, bReset, Error)
        && EastLedger.Begin(7, Error) && EastLedger.Bind(ELDLifePhase::Alive, 1, bReset, Error));
    TArray<FLDObservedProjectileView> WestOut, EastOut;
    TestTrue(TEXT("A hidden cue origin is replaced by the creation's own position"),
        WestLedger.SampleProjectiles({&Moved}, Removed, WestOut, Error, FGuid(), &HiddenWest) && WestOut.Num() == 1
        && WestOut[0].Cue == LDObservation::CueMoved && FVector(WestOut[0].CueFromCm).Equals(Moved.PositionCm, 1.0));
    TestTrue(TEXT("A visible cue origin keeps its point, independent of the other observer"),
        EastLedger.SampleProjectiles({&Moved}, Removed, EastOut, Error, FGuid(), &HiddenEast) && EastOut.Num() == 1
        && FVector(EastOut[0].CueFromCm).Equals(Moved.CueFromCm, 1.0));

    // The receiver drops a concealed flight at once and every flight on a receive timeout.
    FLDObservedFrameReceiver Receiver;
    TArray<FLDObservedClear> Cleared;
    FLDWorldView Frame = ActiveFrame(7, 3, 41);
    Frame.Projectiles = {Flight(FVector(1, 2, 2)), Flight(FVector(3, 4, 2))};
    TestTrue(TEXT("A frame with flights applies"), Receiver.AcceptFull(Frame, DemoRevision(), TestCatalog(), 20.0, Cleared, Error)
        == FLDObservedFrameReceiver::EResult::Applied && Receiver.Read().Frame && Receiver.Read().Frame->Projectiles.Num() == 2);
    FLDObservedConceal Conceal;
    Conceal.MatchGeneration = 7;
    Conceal.Generation = 3;
    Conceal.Revision = 42;
    Conceal.Removed = {Frame.Projectiles[0].Handle};
    TestTrue(TEXT("A concealed flight stops being drawn at once"), Receiver.AcceptConceal(Conceal, Cleared, Error) == FLDObservedFrameReceiver::EResult::Applied
        && Receiver.Read().Frame->Projectiles.Num() == 1 && Receiver.Read().Frame->Projectiles[0].Handle == Frame.Projectiles[1].Handle);
    TestTrue(TEXT("A receive timeout drops every flight"), Receiver.Tick(20.0 + FLDObservedFrameReceiver::StaleAfterSeconds + .01, Cleared)
        && Receiver.Read().Frame && Receiver.Read().Frame->Projectiles.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionEffectAccessTest, "Lockdown.Rules.DemoVision.EffectAccess",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionEffectAccessTest::RunTest(const FString& Parameters)
{
    // #198 R15: a skill effect carries its source's body permissions: hidden across isolation groups and from the frozen
    // world, otherwise seen by plain sight.
    const FGuid Field, RestA = FGuid::NewGuid(), RestB = FGuid::NewGuid();
    using EAccess = ELDObservedFlightAccess;
    bool bGood = TestTrue(TEXT("Field effects keep the plain sight rule in the field"),
        LDObservation::ClassifyFlight(true, Field, true, Field) == EAccess::Sight);
    bGood &= TestTrue(TEXT("A frozen world body's effect is hidden"),
        LDObservation::ClassifyFlight(false, Field, true, Field) == EAccess::Hidden);
    bGood &= TestTrue(TEXT("Another rest space's training effect is hidden, the own one follows sight"),
        LDObservation::ClassifyFlight(true, RestB, true, RestA) == EAccess::Hidden
        && LDObservation::ClassifyFlight(true, RestA, true, RestA) == EAccess::Sight);
    bGood &= TestTrue(TEXT("An observer without a group sees no grouped effect"),
        LDObservation::ClassifyFlight(true, RestA, false, FGuid()) == EAccess::Hidden);

    FString Error;
    FLDSightGeometry Sight;
    if (!TestTrue(TEXT("Sight builds"), Sight.Build(TestGeometry(), DemoRevision(), Whole(1400), LDVisionTestRange(), Error))) { return false; }
    const FVector West(-600, 0, 2);
    auto Fact = [](const FVector& Position)
    {
        FLDObservedProjectileFact Out;
        Out.Key = FGuid::NewGuid();
        Out.SourceEntity = FGuid::NewGuid();
        Out.PositionCm = Position;
        Out.Heading = FVector2D(1, 0);
        return Out;
    };
    // [0] in sight but of another group; [1] out of range; [2] plainly in sight, farther; [3] plainly in sight, nearest.
    const TArray<FLDObservedProjectileFact> Facts = {Fact(FVector(-650, 50, 2)), Fact(FVector(9000, 0, 2)),
        Fact(FVector(-900, 0, 2)), Fact(FVector(-620, 0, 2))};
    const TMap<FGuid, EAccess> Rules = {{Facts[0].SourceEntity, EAccess::Hidden}, {Facts[1].SourceEntity, EAccess::Sight},
        {Facts[2].SourceEntity, EAccess::Sight}, {Facts[3].SourceEntity, EAccess::Sight}};
    const auto Access = [&Rules](const FLDObservedProjectileFact& One) { return Rules.FindChecked(One.SourceEntity); };
    TArray<const FLDObservedProjectileFact*> Visible;
    bGood &= TestTrue(TEXT("Selection follows each effect's access and sight, nearest first"),
        LDObservation::SelectVisibleProjectiles(Sight, West, Facts, Access, Visible, Error) && Visible.Num() == 2
        && Visible[0] == &Facts[3] && Visible[1] == &Facts[2]);
    // The observer's own effects are always its to see; a lying wall or tape is seen by either end.
    const FLDObservedProjectileFact Mine = Fact(FVector(9000, 0, 2));
    bGood &= TestTrue(TEXT("An own effect out of sight is still shown to its owner"), LDObservation::SelectVisibleProjectiles(Sight, West,
        TArray<FLDObservedProjectileFact>{Mine}, [](const FLDObservedProjectileFact&) { return EAccess::Own; }, Visible, Error) && Visible.Num() == 1);
    FLDObservedProjectileFact Lying = Fact(FVector(300, 0, 2));
    Lying.Look = ELDObservedProjectileLook::BagWall;
    Lying.LengthCm = 1900;
    Lying.RadiusCm = 30;
    const auto BySight = [](const FLDObservedProjectileFact&) { return EAccess::Sight; };
    bGood &= TestTrue(TEXT("A wall whose middle is behind cover is seen by its end in sight"),
        Sight.Trace(West, Lying.PositionCm) != ELDSightResult::Visible
        && LDObservation::SelectVisibleProjectiles(Sight, West, TArray<FLDObservedProjectileFact>{Lying}, BySight, Visible, Error)
        && Visible.Num() == 1);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionPresentationTest, "Lockdown.Rules.DemoVision.Presentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionPresentationTest::RunTest(const FString& Parameters)
{
    namespace P = LDObservedPresentation;
    auto Point = [](double At, const FVector& Location, float Yaw, bool bSnap = false)
    {
        P::FPoint Out;
        Out.At = At;
        Out.Location = Location;
        Out.Yaw = Yaw;
        Out.bSnap = bSnap;
        return Out;
    };
    const TArray<P::FPoint> Path = {Point(10.0, FVector(0, 0, 90), 350.f, true), Point(10.1, FVector(50, 0, 90), 10.f),
        Point(10.2, FVector(100, 20, 90), 10.f), Point(10.3, FVector(900, 20, 90), 90.f, true)};
    P::FPose Pose = P::Sample(Path, 9.9);
    TestTrue(TEXT("Before the first sample the pose waits at it"), Pose.Reached == INDEX_NONE && Pose.Location.Equals(FVector(0, 0, 90)) && Pose.Velocity.IsZero());
    Pose = P::Sample(Path, 10.05);
    TestTrue(TEXT("Between two samples the pose is linear and moves at their speed"), Pose.Reached == 0
        && Pose.Location.Equals(FVector(25, 0, 90), .001) && Pose.Velocity.Equals(FVector(500, 0, 0), .001));
    TestTrue(TEXT("Yaw takes the shorter arc across north"), FMath::IsNearlyEqual(FRotator::NormalizeAxis(double(Pose.Yaw)), 0.0, 0.01));
    Pose = P::Sample(Path, 10.25);
    TestTrue(TEXT("A snap sample is reached by a jump, never by a sweep"), Pose.Reached == 2 && Pose.Location.Equals(FVector(100, 20, 90)) && Pose.Velocity.IsZero());
    Pose = P::Sample(Path, 10.3);
    TestTrue(TEXT("The snap sample shows once the clock reaches it"), Pose.Reached == 3 && Pose.Location.Equals(FVector(900, 20, 90)));
    Pose = P::Sample(Path, 12.0);
    TestTrue(TEXT("After the newest sample the pose holds it: nothing is extrapolated"), Pose.Reached == 3
        && Pose.Location.Equals(FVector(900, 20, 90)) && Pose.Velocity.IsZero() && FMath::IsNearlyEqual(Pose.Yaw, 90.f));
    TestTrue(TEXT("No sample, no pose"), P::Sample(TArray<P::FPoint>(), 10.0).Reached == INDEX_NONE);

    // A body's pose: an ease-out push sampled at 20 Hz (rest, 4 moving samples, rest) is one smooth curve through its samples.
    const TArray<P::FPoint> Push = {Point(20.0, FVector(0, 0, 90), 0.f), Point(20.05, FVector(0, 0, 90), 0.f),
        Point(20.1, FVector(120, 0, 90), 0.f), Point(20.15, FVector(200, 0, 90), 0.f), Point(20.2, FVector(240, 0, 90), 0.f),
        Point(20.25, FVector(250, 0, 90), 0.f), Point(20.3, FVector(250, 0, 90), 0.f)};
    bool bThrough = true, bForward = true, bSmooth = true, bStops = true;
    double Last = -1., LastSpeed = 0.;
    for (double At = 20.0; At <= 20.3 + 1e-9; At += .005)
    {
        const P::FPose Body = P::SampleBody(Push, At);
        bForward &= Body.Location.X >= Last - 1e-6 && Body.Location.X <= 250. + 1e-6;
        bSmooth &= FMath::Abs(Body.Velocity.X - LastSpeed) <= 1500.;
        Last = Body.Location.X;
        LastSpeed = Body.Velocity.X;
        for (const P::FPoint& Each : Push) { if (FMath::IsNearlyEqual(At, Each.At, 1e-6)) { bThrough &= Body.Location.Equals(Each.Location, .01); } }
        if (At >= 20.25 - 1e-9) { bStops &= FMath::Abs(Body.Velocity.X) < 1. && FMath::IsNearlyEqual(Body.Location.X, 250., .01); }
    }
    TestTrue(TEXT("A body's curve passes through every sample"), bThrough);
    TestTrue(TEXT("never runs back or past the stop"), bForward);
    TestTrue(TEXT("changes speed without a step at the samples"), bSmooth);
    TestTrue(TEXT("and comes to rest at the stop"), bStops);
    Pose = P::SampleBody(Path, 10.25);
    TestTrue(TEXT("A body still jumps to a snap sample"), Pose.Reached == 2 && Pose.Location.Equals(FVector(100, 20, 90)) && Pose.Velocity.IsZero());

    TestTrue(TEXT("The first arrival seeds the offset"), FMath::IsNearlyEqual(P::TrackOffset(false, 0, 0, 105.0, 100.0), 5.0));
    TestTrue(TEXT("An earlier arrival lowers the offset at once"), FMath::IsNearlyEqual(P::TrackOffset(true, 5.0, .1, 105.08, 100.1), 4.98));
    TestTrue(TEXT("A late arrival raises it only by the bounded growth"),
        FMath::IsNearlyEqual(P::TrackOffset(true, 5.0, .1, 105.2, 100.1), 5.0 + .1 * P::OffsetGrowthPerSecond));
    TestTrue(TEXT("Growth never passes the arrival itself"), FMath::IsNearlyEqual(P::TrackOffset(true, 5.0, 100.0, 105.11, 100.1), 5.01));
    TestTrue(TEXT("A jump beyond the reseed bound adopts the new clock"), FMath::IsNearlyEqual(P::TrackOffset(true, 5.0, .1, 200.0, 10.0), 190.0));
    TestTrue(TEXT("The clock trails the newest sample by more than one publication"),
        P::MinDelaySeconds > double(ALDVisionDirector::PublishPeriodMs) / 1000.0);
    TestEqual(TEXT("No public hit has no reaction"), P::HitAgeSeconds(0, .1), -1.f);
    TestTrue(TEXT("A cast and a shield-absorbed or control hit use the actual hit age, not health changes"),
        FMath::IsNearlyEqual(P::HitAgeSeconds(21, .03), .05f));
    TestTrue(TEXT("Repeated samples retain the same hit onset"),
        FMath::IsNearlyEqual(P::HitAgeSeconds(21, .03), P::HitAgeSeconds(41, .01)));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionAdaptiveTimingTest, "Lockdown.Rules.DemoVision.AdaptiveTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionAdaptiveTimingTest::RunTest(const FString& Parameters)
{
    namespace P = LDObservedPresentation;
    const double Interval = double(ALDVisionDirector::PublishPeriodMs) / 1000.0;
    TestEqual(TEXT("Observation frames are published at twenty per second"), ALDVisionDirector::PublishPeriodMs, int64(50));

    const P::FTiming Clean = P::Timing(0, Interval);
    TestTrue(TEXT("A clean link keeps the floor delay and timeout"), FMath::IsNearlyEqual(Clean.DelaySeconds, P::MinDelaySeconds)
        && FMath::IsNearlyEqual(Clean.StaleAfterSeconds, FLDObservedFrameReceiver::StaleAfterSeconds));
    const P::FTiming Small = P::Timing(P::MinDelaySeconds - Interval - P::DelayMarginSeconds - .001, Interval);
    TestTrue(TEXT("Lateness inside the floor margin changes nothing"), FMath::IsNearlyEqual(Small.DelaySeconds, P::MinDelaySeconds)
        && FMath::IsNearlyEqual(Small.StaleAfterSeconds, FLDObservedFrameReceiver::StaleAfterSeconds));
    const P::FTiming Jittery = P::Timing(.431, Interval);
    TestTrue(TEXT("High lateness delays by interval, margin and lateness"),
        FMath::IsNearlyEqual(Jittery.DelaySeconds, Interval + P::DelayMarginSeconds + .431));
    TestTrue(TEXT("The timeout keeps its room over the delay"),
        FMath::IsNearlyEqual(Jittery.StaleAfterSeconds, Jittery.DelaySeconds + P::StaleOverDelaySeconds));
    const P::FTiming Wild = P::Timing(10, Interval);
    TestTrue(TEXT("The delay and timeout are bounded"), FMath::IsNearlyEqual(Wild.DelaySeconds, P::MaxDelaySeconds)
        && FMath::IsNearlyEqual(Wild.StaleAfterSeconds, P::MaxDelaySeconds + P::StaleOverDelaySeconds));
    const P::FTiming Junk = P::Timing(-1, std::numeric_limits<double>::quiet_NaN());
    TestTrue(TEXT("Negative or invalid input keeps the floors"), FMath::IsNearlyEqual(Junk.DelaySeconds, P::MinDelaySeconds)
        && FMath::IsNearlyEqual(Junk.StaleAfterSeconds, FLDObservedFrameReceiver::StaleAfterSeconds));

    TestTrue(TEXT("A later arrival raises the envelope at once"), FMath::IsNearlyEqual(P::TrackLateness(.02, .05, .3), .3));
    TestTrue(TEXT("An earlier arrival lets the envelope decay"), FMath::IsNearlyEqual(P::TrackLateness(.3, P::LatenessReleaseSeconds, 0),
        .3 * FMath::Exp(-1.0)));
    TestTrue(TEXT("The envelope never decays below the newest lateness"), P::TrackLateness(.3, 100, .1) >= .1);
    TestTrue(TEXT("Negative lateness counts as on time"), FMath::IsNearlyEqual(P::TrackLateness(0, .05, -.2), 0.0));

    TestTrue(TEXT("Delay growth is rate limited"), FMath::IsNearlyEqual(P::SlewDelay(.13, .5, .1), .13 + .1 * P::DelayGrowthPerSecond));
    TestTrue(TEXT("Delay shrink is slower than growth"), FMath::IsNearlyEqual(P::SlewDelay(.5, .13, .1), .5 - .1 * P::DelayShrinkPerSecond)
        && P::DelayShrinkPerSecond < P::DelayGrowthPerSecond);
    TestTrue(TEXT("Slewing never passes the target"), FMath::IsNearlyEqual(P::SlewDelay(.13, .14, 10), .14)
        && FMath::IsNearlyEqual(P::SlewDelay(.5, .4, 100), .4));

    TestTrue(TEXT("The timeout widens at once"), FMath::IsNearlyEqual(P::TrackTimeout(.25, .6, .05), .6));
    TestTrue(TEXT("The timeout narrows slowly"), FMath::IsNearlyEqual(P::TrackTimeout(.6, .25, 1), .6 - P::TimeoutShrinkPerSecond)
        && FMath::IsNearlyEqual(P::TrackTimeout(.6, .25, 1000), .25));

    // One minute of a twenty-per-second stream with lag spikes of up to 431 ms every few seconds, frames handled in
    // arrival order (an older frame after a newer one is stale, as the receiver cursor does). Only a spike later than
    // every one measured before can time out; any other gap stays inside the receive timeout, so units are delayed, not
    // cleared.
    FRandomStream Random(431);
    struct FArrival { double Sent = 0, At = 0; };
    TArray<FArrival> Arrivals;
    double BurstStart = 1, BurstEnd = 0, BurstLevel = 0;
    for (int32 Frame = 0; Frame < 1200; ++Frame)
    {
        const double Sent = Frame * Interval;
        if (Sent >= BurstStart)
        {
            BurstLevel = Random.FRandRange(.2, .431);
            BurstEnd = Sent + Random.FRandRange(.3, 1.5);
            BurstStart = BurstEnd + Random.FRandRange(2, 8);
        }
        const double Late = (Sent < BurstEnd ? BurstLevel : 0) + Random.FRandRange(0, .03);
        Arrivals.Add({Sent, Sent + Late});
    }
    Arrivals.Sort([](const FArrival& A, const FArrival& B) { return A.At < B.At; });
    double Envelope = 0, StaleAfter = FLDObservedFrameReceiver::StaleAfterSeconds, LastAt = -1, LastSent = -1, Latest = 0;
    int32 RecordTimeouts = 0, OtherTimeouts = 0, Accepted = 0;
    for (const FArrival& Arrival : Arrivals)
    {
        if (Arrival.Sent <= LastSent) { continue; }
        const double Late = Arrival.At - Arrival.Sent;
        if (LastAt >= 0 && Arrival.At - LastAt > StaleAfter) { ++(Late > Latest ? RecordTimeouts : OtherTimeouts); }
        Latest = FMath::Max(Latest, Late);
        const double Since = LastAt < 0 ? 0 : Arrival.At - LastAt;
        Envelope = LastAt < 0 ? 0 : P::TrackLateness(Envelope, Since, Late);
        StaleAfter = P::TrackTimeout(StaleAfter, P::Timing(Envelope, Interval).StaleAfterSeconds, Since);
        LastAt = Arrival.At;
        LastSent = Arrival.Sent;
        ++Accepted;
    }
    TestTrue(TEXT("The spiky stream is mostly accepted"), Accepted > 900);
    TestTrue(TEXT("Only record spikes can time out, so they stay rare"), RecordTimeouts <= 3);
    TestEqual(TEXT("A spike no later than one already measured never times out"), OtherTimeouts, 0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionPropFadeTest, "Lockdown.Rules.DemoVision.PropFade",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionPropFadeTest::RunTest(const FString& Parameters)
{
    // A thin pole at the origin, 600 cm tall; the camera looks down from behind it at -60 degrees.
    const FBox Pole(FVector(-15, -15, 0), FVector(15, 15, 600));
    const FVector Camera(-1000, 0, 1500);
    TestTrue(TEXT("A pole between the camera and a body's chest occludes it"), LDPropFade::Occludes(Pole, Camera, FVector(300, 0, 90)));
    TestFalse(TEXT("A pole beside the line does not"), LDPropFade::Occludes(Pole, Camera, FVector(300, 600, 90)));
    TestFalse(TEXT("A body in front of the pole is not hidden by it"), LDPropFade::Occludes(Pole, Camera, FVector(-400, 0, 90)));
    // Decorations have no collision: a body can stand in the pole, or against it on the camera's side.
    TestTrue(TEXT("A body standing inside the pole is run through by it"), LDPropFade::Occludes(Pole, Camera, FVector(5, 0, 90)));
    TestTrue(TEXT("A body touching the pole on the camera's side is run through by it"), LDPropFade::Occludes(Pole, Camera, FVector(-15 - LDPropFade::PierceRadiusCm + 1, 0, 160)));
    TestFalse(TEXT("A body clear of the pole on the camera's side is not"), LDPropFade::Occludes(Pole, Camera, FVector(-15 - LDPropFade::PierceRadiusCm - 5, 0, 90)));
    TestFalse(TEXT("A target above the prop is not run through by it"), LDPropFade::Occludes(Pole, Camera, FVector(-40, 0, 700)));
    TestFalse(TEXT("An unset prop never occludes"), LDPropFade::Occludes(FBox(ForceInit), Camera, FVector(300, 0, 90)));
    TestTrue(TEXT("The pointer's hit on a building's roof runs through that building"),
        LDPropFade::Occludes(FBox(FVector(-800, -800, 0), FVector(800, 800, 1600)), FVector(0, -900, 2900), FVector(100, 50, 1600)));
    // The reach only skips props that cannot occlude: every occluding case above lies in it, a far prop does not.
    const TArray<FVector> Bodies{FVector(300, 0, 90), FVector(5, 0, 90), FVector(-15 - LDPropFade::PierceRadiusCm + 1, 0, 160)};
    const FBox Reach = LDPropFade::Reach(Camera, Bodies);
    TestTrue(TEXT("A prop occluding a target lies in the reach"), Reach.Intersect(Pole));
    const FBox Far(FVector(5000, 5000, 0), FVector(5030, 5030, 600));
    TestFalse(TEXT("A prop far from every sight line is outside the reach"), Reach.Intersect(Far));
    TestFalse(TEXT("Without targets nothing is in reach"), LDPropFade::Reach(Camera, {}).IsValid != 0);
    float Fade = 0.f;
    Fade = LDPropFade::Step(Fade, true, .1f);
    TestTrue(TEXT("Fading in is gradual"), Fade > 0.f && Fade < 1.f);
    Fade = LDPropFade::Step(Fade, true, 1.f);
    TestTrue(TEXT("Fading in stops at full"), Fade == 1.f);
    Fade = LDPropFade::Step(Fade, false, 1.f);
    TestTrue(TEXT("Clearing the line fades back to opaque"), Fade == 0.f);
    // The sweep for tagged scene components: the first one visits every entry in a single call sequence.
    LDPropFade::FSweep Sweep;
    const int32 First[] = {3, 0, 2};
    TestEqual(TEXT("The first sweep's budget covers every entry and the wrap"), Sweep.Budget(5, 1.f / 60), 6);
    TArray<FIntPoint> Visited;
    int32 SweepLevel = 0, SweepIndex = 0;
    while (Sweep.Next(First, SweepLevel, SweepIndex)) { Visited.Add(FIntPoint(SweepLevel, SweepIndex)); }
    TestTrue(TEXT("The first sweep visits each entry once, in order, and skips an empty level"),
        Visited == TArray<FIntPoint>({FIntPoint(0, 0), FIntPoint(0, 1), FIntPoint(0, 2), FIntPoint(2, 0), FIntPoint(2, 1)}));
    TestTrue(TEXT("Its end marks the sweep complete and returns to the start"), Sweep.bComplete && Sweep.Level == 0 && Sweep.Index == 0);
    // Later sweeps are sliced: the budget finishes a sweep in about SweepSeconds and has a floor.
    const int32 Share = Sweep.Budget(6000, 1.f / 60);
    TestTrue(TEXT("A later frame visits its share of a large world (6000 entries in 2 s at 60 fps, rounded up)"), Share == 50 || Share == 51);
    TestEqual(TEXT("A small world still advances by the floor"), Sweep.Budget(600, 1.f / 60), 32);
    TestEqual(TEXT("A zero frame time still advances by the floor"), Sweep.Budget(6000, 0.f), 32);
    {
        LDPropFade::FSweep Timed;
        Timed.bComplete = true;
        const int32 Large[] = {4000, 2000};
        int32 Frames = 0, Seen = 0;
        bool bEnded = false;
        while (!bEnded && Frames < 1000)
        {
            ++Frames;
            for (int32 Budget = Timed.Budget(6000, 1.f / 60); Budget > 0 && !bEnded; --Budget)
            {
                if (Timed.Next(Large, SweepLevel, SweepIndex)) { ++Seen; } else { bEnded = true; }
            }
        }
        TestEqual(TEXT("A sliced sweep still visits every entry"), Seen, 6000);
        TestTrue(TEXT("A sliced sweep of a large world ends within SweepSeconds plus one frame at 60 fps"),
            Frames / 60. <= LDPropFade::SweepSeconds + 1. / 60 + 1e-9);
    }
    // A sweep continues across frames without repeats, wraps, and the next one reaches an entry added meanwhile.
    {
        LDPropFade::FSweep Sliced;
        Sliced.bComplete = true;
        int32 Counts[] = {4, 3};
        TArray<FIntPoint> Order;
        for (int32 Frame = 0; Frame < 2; ++Frame)
        {
            for (int32 Budget = 3; Budget > 0 && Sliced.Next(Counts, SweepLevel, SweepIndex); --Budget) { Order.Add(FIntPoint(SweepLevel, SweepIndex)); }
        }
        TestTrue(TEXT("The second frame continues where the first stopped"),
            Order == TArray<FIntPoint>({FIntPoint(0, 0), FIntPoint(0, 1), FIntPoint(0, 2), FIntPoint(0, 3), FIntPoint(1, 0), FIntPoint(1, 1)}));
        TestTrue(TEXT("The last entry is still due"), Sliced.Next(Counts, SweepLevel, SweepIndex) && SweepLevel == 1 && SweepIndex == 2);
        TestFalse(TEXT("Then the sweep ends"), Sliced.Next(Counts, SweepLevel, SweepIndex));
        Counts[0] = 5;
        bool bFoundNew = false;
        while (Sliced.Next(Counts, SweepLevel, SweepIndex)) { bFoundNew |= SweepLevel == 0 && SweepIndex == 4; }
        TestTrue(TEXT("An entry added to an already swept level is reached by the next sweep"), bFoundNew);
        // A level that shrank under the cursor is left without reading past its end.
        Sliced.Level = 0;
        Sliced.Index = 4;
        Counts[0] = 2;
        TestTrue(TEXT("A cursor past a shrunken level moves on to the next level"),
            Sliced.Next(Counts, SweepLevel, SweepIndex) && SweepLevel == 1 && SweepIndex == 0);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionFlightTrailTest, "Lockdown.Rules.DemoVision.FlightTrail",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionFlightTrailTest::RunTest(const FString& Parameters)
{
    using namespace LDFlightTrail;
    TArray<FPuff> Puffs;
    Layout(0.f, Puffs);
    TestTrue(TEXT("A chalk standing still has no trail"), Puffs.IsEmpty());
    Layout(MinSpacingCm / SpacingPerSpeed - 1.f, Puffs);
    TestTrue(TEXT("A drift below the threshold shows no trail"), Puffs.IsEmpty());
    // The approved active_snark_bolt flies at 1600 cm/s; the proxy reaches about 70 % of it in the first frames.
    for (const float Speed : {1120.f, 1600.f})
    {
        Layout(Speed, Puffs);
        if (!TestEqual(FString::Printf(TEXT("A flying chalk draws every puff (%.0f cm/s)"), Speed), Puffs.Num(), PuffCount)) { return false; }
        TestTrue(TEXT("The trail starts at the chalk's tail"), Puffs[0].OffsetCm - Puffs[0].DiameterCm * .5f <= 0.f);
        const FPuff& Last = Puffs.Last();
        TestTrue(FString::Printf(TEXT("The trail is at least twice the 50 cm chalk (%.0f cm/s)"), Speed), Last.OffsetCm + Last.DiameterCm * .5f >= 100.f);
        TestTrue(TEXT("The head is about as thick as the 22 cm chalk"), Puffs[0].DiameterCm >= 18.f);
        bool bTaper = true, bStreak = true;
        for (int32 Index = 1; Index < Puffs.Num(); ++Index)
        {
            bTaper &= Puffs[Index].DiameterCm < Puffs[Index - 1].DiameterCm && Puffs[Index].OffsetCm > Puffs[Index - 1].OffsetCm;
            if (Index <= PuffCount / 2)
            {
                bStreak &= Puffs[Index].OffsetCm - Puffs[Index - 1].OffsetCm <= (Puffs[Index].DiameterCm + Puffs[Index - 1].DiameterCm) * .5f;
            }
        }
        TestTrue(TEXT("Puffs thin away from the chalk"), bTaper);
        TestTrue(FString::Printf(TEXT("The thick half overlaps into one streak (%.0f cm/s)"), Speed), bStreak);
    }
    return true;
}
// A visible contender shows its Q/W/E actives through the same authorized frame; the camp carries none; malformed or
// unapproved actives are refused; the card shows no cooldown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionOpponentActivesTest, "Lockdown.Rules.DemoVision.OpponentActives",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionOpponentActivesTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Q/W/E actives are part of the complete contender field set, not of the camp set"),
        (LDObservation::ContenderFields & LDObservation::Actives) != 0 && (LDObservation::CampFields & LDObservation::Actives) == 0);
    FLDWorldView Frame = ActiveFrame(7, 3, 42);
    Frame.Units.Add(ContenderUnit());
    Frame.Units.Add(CampUnit());
    FLDWorldView Read;
    if (!TestTrue(TEXT("A frame with Q/W/E actives round-trips"), Wire(Frame, Read) && Read.Units.Num() == 2)) { return false; }
    const FLDObservedActivesView& Got = Read.Units[0].Actives;
    TestTrue(TEXT("All three slots keep their ability"), Got.Abilities[0] == uint8(ELDDemoAbilityId::CraftQTargeted)
        && Got.Abilities[1] == uint8(ELDDemoAbilityId::CraftWGround) && Got.Abilities[2] == uint8(ELDDemoAbilityId::CraftEDirectional));
    TestTrue(TEXT("The camp member carries no actives"), Read.Units[1].Actives.Abilities[0] == 0 && Read.Units[1].Actives.Abilities[1] == 0
        && Read.Units[1].Actives.Abilities[2] == 0);
    auto Refused = [&](const TCHAR* What, TFunctionRef<void(FLDObservedUnitView&, FLDObservedUnitView&)> Change)
    {
        FLDWorldView Candidate = ActiveFrame(7, 3, 43);
        Candidate.Units.Add(ContenderUnit());
        Candidate.Units.Add(CampUnit());
        Change(Candidate.Units[0], Candidate.Units[1]);
        TestFalse(What, Encodes(Candidate));
    };
    Refused(TEXT("The same ability in two slots is refused"), [](FLDObservedUnitView& C, FLDObservedUnitView&) { C.Actives.Abilities[1] = C.Actives.Abilities[0]; });
    Refused(TEXT("A camp member with actives is refused"), [](FLDObservedUnitView&, FLDObservedUnitView& M)
    { M.Actives.Abilities[0] = uint8(ELDDemoAbilityId::CraftWGround); });
    Refused(TEXT("A contender without the actives field is not complete"), [](FLDObservedUnitView& C, FLDObservedUnitView&)
    { C.AuthorizedFieldMask &= ~uint32(LDObservation::Actives); });
    FLDObservedUnitView Empty = ContenderUnit();
    Empty.Actives = FLDObservedActivesView();
    FString Error;
    TestTrue(TEXT("Three empty slots are a valid contender"), LDObservation::ValidateUnit(Empty, Error));

    const FLDObservedCatalog Catalog = TestCatalog();
    TestTrue(TEXT("Approved actives are accepted"), Catalog.Accepts(ContenderUnit(), Error));
    FLDObservedUnitView Unapproved = ContenderUnit();
    Unapproved.Actives.Abilities[1] = uint8(ELDDemoAbilityId::CraftESelf);
    TestFalse(TEXT("An active outside the approved catalog is refused"), Catalog.Accepts(Unapproved, Error));

    const LDHUD::FObservedCard Card = LDHUD::ObservedCard(ContenderUnit(), TEXT("对手"), nullptr, 0.);
    TestTrue(TEXT("The target card shows all Q/W/E tiles"), Card.bActives && Card.Actives[0].Key == TEXT("Q")
        && Card.Actives[1].Key == TEXT("W") && Card.Actives[2].Key == TEXT("E")
        && !Card.Actives[0].bEmpty && !Card.Actives[1].bEmpty && !Card.Actives[2].bEmpty);
    const FString Text = LDHUD::ObservedUnit(ContenderUnit(), TEXT("对手"), nullptr, 0.);
    TestTrue(TEXT("The card text never names a cooldown"), !Text.Contains(TEXT("冷却")));
    const LDHUD::FObservedCard CampCard = LDHUD::ObservedCard(CampUnit(), FString(), nullptr, 0.);
    TestFalse(TEXT("A camp member's card has no Q/W/E tiles"), CampCard.bActives);
    return true;
}
// #147: every public status a unit can carry at once (all combat cues plus its kind's marker) fits the bound, so a fully
// debuffed body never stops the observation; one more than the bound, or a repeated status, is still refused.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionFullStatusBoundTest, "Lockdown.Rules.DemoVision.FullStatusBound",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionFullStatusBoundTest::RunTest(const FString& Parameters)
{
    // Each kind's accepted status ids, probed one at a time with every stacks/expiry shape a status may use.
    const auto AcceptedAlone = [](FLDObservedUnitView Unit)
    {
        TArray<FLDObservedStatus> Accepted;
        for (int32 Id = 1; Id < 256; ++Id)
        {
            for (const FLDObservedStatus Shape : {FLDObservedStatus{uint8(Id), 1, 0}, FLDObservedStatus{uint8(Id), 1, 5000}})
            {
                Unit.Statuses = {Shape};
                FString Error;
                if (LDObservation::ValidateUnit(Unit, Error)) { Accepted.Add(Shape); break; }
            }
        }
        return Accepted;
    };
    const TArray<FLDObservedStatus> ContenderAll = AcceptedAlone(ContenderUnit());
    const TArray<FLDObservedStatus> CampAll = AcceptedAlone(CampUnit());
    const auto Has = [](const TArray<FLDObservedStatus>& Rows, ELDDemoStatusId Id)
    { return Rows.ContainsByPredicate([Id](const FLDObservedStatus& Row) { return Row.StatusId == uint8(Id); }); };
    TestTrue(TEXT("Silence and burn are public on both kinds"), Has(ContenderAll, ELDDemoStatusId::Silence) && Has(ContenderAll, ELDDemoStatusId::Burn)
        && Has(CampAll, ELDDemoStatusId::Silence) && Has(CampAll, ELDDemoStatusId::Burn));
    // PO 2026-12-09: taunt and the stored empowered basic are public on both kinds.
    TestTrue(TEXT("Taunt and empowered are public on both kinds"), Has(ContenderAll, ELDDemoStatusId::Taunt) && Has(ContenderAll, ELDDemoStatusId::Empowered)
        && Has(CampAll, ELDDemoStatusId::Taunt) && Has(CampAll, ELDDemoStatusId::Empowered));
    TestEqual(TEXT("The bound is exactly the most public statuses one unit can show at once"),
        FMath::Max(ContenderAll.Num(), CampAll.Num()), LDObservation::MaxStatuses);

    FLDWorldView Frame = ActiveFrame(7, 3, 44);
    // The frame holds the most contender-kind units one observer can ever see (every other contender and one owned
    // dummy for each contender, the rest-phase maximum; the field has five) and fills the rest of the bound with camp
    // members, as the approved roster does.
    constexpr int32 MaxContenderKind = 2 * LDObservation::MaxPresentations - 1;
    for (int32 Index = 0; Index < LDObservation::MaxUnits; ++Index)
    {
        const bool bCamp = Index % 2 != 0 || Index >= 2 * MaxContenderKind;
        FLDObservedUnitView Unit = bCamp ? CampUnit(Index + 1) : ContenderUnit(Index + 1);
        Unit.Statuses = bCamp ? CampAll : ContenderAll;
        Unit.FeetCm=FVector(999999,-999999,999999);
        for (FLDObservedStatus& Status : Unit.Statuses) { if (Status.StatusId == uint8(ELDDemoStatusId::Burn)) { Status.Stacks = 5; } }
        FString Error;
        TestTrue(TEXT("A unit with every public status of its kind is valid"), LDObservation::ValidateUnit(Unit, Error));
        Frame.Units.Add(Unit);
    }
    // Also exercise the largest coordinate encoding, raw coverage and the full projectile list.
    for (int32 Index=0; Index<Frame.Footprint.CurrentBits.Num(); ++Index) { Frame.Footprint.CurrentBits[Index]=uint8(Index); }
    for (int32 Index=0; Index<LDObservation::MaxProjectiles; ++Index)
    {
        auto& Flight=Frame.Projectiles.AddDefaulted_GetRef();
        Flight.Handle=FGuid::NewGuid();Flight.PositionCm=FVector(999999,-999999,999999);
    }
    FLDWorldView Read;
    int64 Bytes = 0;
    if (!TestTrue(TEXT("A frame of fully debuffed units round-trips"), Wire(Frame, Read, &Bytes) && Read.Units.Num() == LDObservation::MaxUnits))
    { return false; }
    AddInfo(FString::Printf(TEXT("Fully debuffed observation frame: %lld bytes"), Bytes));
    // The roster permits 192 observed units, at most eleven of them contender-kind. Keep an explicit 64 KiB full-frame
    // budget, also with every allowed warning/flight present; transport uses partial unreliable bunches (the engine
    // builds them up to 64 KiB).
    TestTrue(TEXT("A full unit and warning frame round-trips"),Wire(Frame,Read,&Bytes));
    AddInfo(FString::Printf(TEXT("Fully debuffed frame with maximum flights: %lld bytes"),Bytes));
    TestTrue(TEXT("and stays inside the explicit 64 KiB frame capacity"), Bytes < 65536);
    FLDWorldView ExpiryBoundary = Frame;
    ExpiryBoundary.Units[0].Statuses[0].ExpiresAtServerMs = MAX_int64;
    FLDWorldView ExpiryBoundaryRead;
    TestTrue(TEXT("Maximum status expiry round-trips through the packed wire field"), Wire(ExpiryBoundary, ExpiryBoundaryRead)
        && ExpiryBoundaryRead.Units[0].Statuses[0].ExpiresAtServerMs == MAX_int64);
    TestTrue(TEXT("Every status and its stacks survive"), Read.Units[0].Statuses.Num() == ContenderAll.Num()
        && Read.Units[1].Statuses.Num() == CampAll.Num()
        && Read.Units[0].Statuses.ContainsByPredicate([](const FLDObservedStatus& Row)
        { return Row.StatusId == uint8(ELDDemoStatusId::Burn) && Row.Stacks == 5; }));

    FLDObservedUnitView Over = ContenderUnit();
    Over.Statuses = ContenderAll;
    Over.Statuses.Add(ContenderAll[0]);
    FString Error;
    TestFalse(TEXT("One more than the bound is refused"), LDObservation::ValidateUnit(Over, Error));
    Over.Statuses.Pop();
    Over.Statuses.Last() = Over.Statuses[0];
    TestFalse(TEXT("A repeated status is refused within the bound"), LDObservation::ValidateUnit(Over, Error));
    return true;
}
} // namespace LDDemoVisionTests
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionDelayedHistoryTest, "Lockdown.Rules.DemoVision.DelayedHistory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionDelayedHistoryTest::RunTest(const FString& Parameters)
{
    namespace P = LDObservedPresentation;
    FLDTestWorld Fixture(false); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Delayed history fixture world"), World)) { return false; }
    auto* Flight = World->SpawnActor<ALDObservedProjectileProxy>();
    if (!TestNotNull(TEXT("Flight proxy"), Flight)) { return false; }
    // After a jitter burst the arrivals recover at 20 Hz while the slewed delay still holds the clock the longest delay
    // behind the newest sample: the samples around that clock are still kept.
    const double Period = double(ALDVisionDirector::PublishPeriodMs) / 1000.0;
    const int32 Count = P::HistorySamples;
    FLDObservedProjectileView View;
    View.Handle = FGuid::NewGuid();
    View.Look = ELDObservedProjectileLook::Chalk;
    View.RadiusCm = 20.f;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        View.PositionCm = FVector(100.0 * Index, 0, 0);
        Flight->Apply(View, 10.0 + Period * Index);
    }
    const double Newest = 10.0 + Period * (Count - 1);
    const double Behind = Newest - P::MaxDelaySeconds;
    const double Expected = 100.0 * (Behind - 10.0) / Period;
    Flight->Present(Behind);
    TestTrue(TEXT("A clock the longest delay behind still interpolates between kept samples"),
        FMath::IsNearlyEqual(Flight->GetActorLocation().X, Expected, 1.0));
    // A flight that ended stays until the delayed clock passes its last sample, bounded in local time.
    Flight->End(20.0);
    TestFalse(TEXT("An ended flight waits for a clock delayed beyond the former 0.4 s bound"),
        Flight->IsFinished(Behind, 20.0 + P::MaxDelaySeconds));
    TestTrue(TEXT("It finishes once the clock passes its last sample"), Flight->IsFinished(Newest, 20.0 + P::MaxDelaySeconds));
    TestTrue(TEXT("A stalled clock ends it after the bounded local wait"), Flight->IsFinished(Behind, 20.0 + P::FlightEndSeconds));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoVisionPooledProxyTest, "Lockdown.Rules.DemoVision.PooledProxy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoVisionPooledProxyTest::RunTest(const FString& Parameters)
{
    FLDTestWorld Fixture(false); UWorld* World = Fixture.World;
    if (!TestNotNull(TEXT("Pooled proxy fixture world"), World)) { return false; }
    // A parked flight keeps nothing of its last effect; woken for another, it starts from that effect's first sample.
    auto* Flight = World->SpawnActor<ALDObservedProjectileProxy>();
    if (!TestNotNull(TEXT("Flight proxy"), Flight)) { return false; }
    FLDObservedProjectileView View;
    View.Handle = FGuid::NewGuid();
    View.Look = ELDObservedProjectileLook::Chalk;
    View.RadiusCm = 20.f;
    View.PositionCm = FVector(0, 0, 0);
    Flight->Apply(View, 10.0);
    View.PositionCm = FVector(100, 0, 0);
    Flight->Apply(View, 10.05);
    Flight->End(20.0);
    Flight->Park();
    FVector Last, Next;
    TestTrue(TEXT("A parked flight is hidden"), Flight->IsHidden());
    TestFalse(TEXT("A parked flight keeps no path"), Flight->LastPath(Last, Next));
    TestEqual(TEXT("A parked flight's trail shows no puff"), Flight->GetTrail()->ShownPuffs(), 0);
    Flight->Wake(FVector(5000, 0, 0));
    TestFalse(TEXT("A woken flight shows"), Flight->IsHidden());
    View.Handle = FGuid::NewGuid();
    View.PositionCm = FVector(5000, 0, 0);
    Flight->Apply(View, 30.0);
    TestTrue(TEXT("The new effect's path starts at its own first sample"),
        Flight->LastPath(Last, Next) && Last.Equals(FVector(5000, 0, 100)) && Next.Equals(Last));
    TestFalse(TEXT("The earlier effect's end does not carry over"), Flight->IsFinished(30.0, 100.0));
    // A parked ground state stops showing its outline; woken for another state, it draws that state's.
    auto* Ground = World->SpawnActor<ALDObservedGroundProxy>();
    if (!TestNotNull(TEXT("Ground proxy"), Ground)) { return false; }
    FLDObservedGroundState State;
    State.Id = 1;
    State.RadiusCm = 200.f;
    State.TotalMs = 1000;
    State.RemainingMs = 1000;
    Ground->Apply(State, 10.0);
    const int32 Full = Ground->OutlineShown();
    TestTrue(TEXT("A ground state draws its outline"), Full > 0);
    Ground->Park();
    TestTrue(TEXT("A parked ground state is hidden"), Ground->IsHidden());
    TestEqual(TEXT("A parked ground state draws no outline"), Ground->OutlineShown(), -1);
    Ground->Wake();
    State.RemainingMs = 500;
    Ground->Apply(State, 30.0);
    TestFalse(TEXT("A woken ground state shows"), Ground->IsHidden());
    TestEqual(TEXT("It draws the new state's remaining outline"), Ground->OutlineShown(), Full / 2);
    return true;
}
