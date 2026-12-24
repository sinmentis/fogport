#include "Development/LDProgressionRules.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDBreakoutPresets.h"
#include "Development/LDBuildBlueprint.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevGrowthFixture.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDGrowthRequests.h"
#include "Development/LDSkillGrowth.h"
#include "AI/LDOpponentPolicy.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDMilestones.h"
#include "UI/LDHUDModel.h"
#include "UI/LDStatBar.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "UObject/Class.h"
#include "LDTestApprovedFixture.h"
#include "LDTestWorld.h"
#include "UObject/UnrealType.h"
#include "Vision/LDViewTypes.h"
#include "Framework/LDPacingTypes.h"

// An isolated authority match (context Generation) with the growth domain open for Roster; Leaver, when set, has left.
// Outside the anonymous namespace: ALDGameMode and ALDGrowthDirector befriend it.
struct FLDGrowthTestAuthority
{
    FLDTestWorld Fixture{true};
    ALDGameMode* Mode = nullptr;
    ALDCombatDirector* Driver = nullptr;
    ALDGrowthDirector* Growth = nullptr;
    ALDDevelopmentDirector* Development = nullptr;

    bool Open(FAutomationTestBase& Test, const TCHAR* What, uint32 Generation, const TSharedPtr<const FLDDemoContentSnapshot>& Catalog,
        const TArray<FGuid>& Roster, FString& Error, const FGuid& Leaver = FGuid())
    {
        UWorld* World = Fixture.World;
        if (!Test.TestNotNull(What, World)) { return false; }
        Mode = World->SpawnActor<ALDGameMode>();
        ALDGameState* GameState = World->SpawnActor<ALDGameState>();
        Driver = World->SpawnActor<ALDCombatDirector>();
        Growth = World->SpawnActor<ALDGrowthDirector>();
        Development = World->SpawnActor<ALDDevelopmentDirector>();
        if (!Mode || !GameState || !Driver || !Growth || !Development) { Test.AddError(TEXT("Fixture actors failed to spawn")); return false; }
        Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
        Mode->GameState = GameState;
        // The directors resolve the core through the world's authority game mode, exactly as in a hosted match.
        World->CopyGameState(Mode, GameState);
        Mode->MatchContext = {Generation, FGuid::NewGuid()};
        Mode->MatchPhase = ELDMatchPhase::Development;
        Mode->Combat = Driver;
        Mode->Growth = Growth;
        Mode->Development = Development;
        Mode->DemoContent = Catalog;
        Mode->AuthorityStep = {Mode->MatchContext, 1, 0, 0};
        for (const FGuid& Id : Roster)
        {
            auto& Life = Mode->Lives.Add(Id);
            Life.Kind = ELDVictimKind::Contender;
            Life.Phase = Leaver.IsValid() && Id == Leaver ? ELDLifePhase::Left : ELDLifePhase::Unspawned;
            Life.Life = 1;
            Life.Revision = 2;
        }
        Growth->Match = Mode->MatchContext;
        Growth->Roster = Roster;
        Growth->Content = Catalog;
        if (!Test.TestTrue(TEXT("Growth opens for the roster"), Development->BeginMatch(Mode->MatchContext, Roster, Catalog, Error)))
        { Test.AddError(Error); return false; }
        return true;
    }
};

namespace
{
bool GrowthTestReason(FAutomationTestBase& Test, const FString& What, ELDGrowthReason Actual, ELDGrowthReason Expected)
{
    return Test.TestEqual(What, LDGrowthWire::ReasonName(Actual), LDGrowthWire::ReasonName(Expected));
}

template <typename TEnum>
bool GrowthTestEnum(FAutomationTestBase& Test, const FString& What, TEnum Actual, TEnum Expected)
{
    return Test.TestEqual(What, UEnum::GetValueAsString(Actual), UEnum::GetValueAsString(Expected));
}

// ---- Wire identities and command terms --------------------------------------------------------

// Raw bytes exactly as a client could send them: ASCII test text, at most 64 bytes, no terminator appended.
FLDDefinitionWire GrowthTestRawWire(const TCHAR* Text)
{
    FLDDefinitionWire RawBytes;
    for (int32 Index = 0; Index < int32(sizeof(RawBytes.Bytes)) && Text[Index] != 0; ++Index)
    {
        RawBytes.Bytes[Index] = uint8(Text[Index]);
    }
    return RawBytes;
}

template <typename TCommand, typename TMutation>
bool GrowthTestTermsDiffer(FAutomationTestBase& Test, const TCHAR* Family, const TCHAR* Field, const TCommand& Base, TMutation Mutate)
{
    TCommand Changed = Base;
    Mutate(Changed);
    return Test.TestFalse(FString::Printf(TEXT("%s SameTerms notices a different %s"), Family, Field),
        Base.SameTerms(Changed) || Changed.SameTerms(Base));
}

bool GrowthTestRunWire(FAutomationTestBase& Test)
{
    bool bGood = true;
    for (const TCHAR* IdText : {TEXT("craft_q_ground"), TEXT("camp"), TEXT("anchor_2")})
    {
        FLDDefinitionWire Encoded;
        FName Decoded;
        const bool bRoundTrip = FLDDefinitionWire::Encode(FName(IdText), Encoded) && Encoded.Decode(Decoded);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s encodes and decodes"), IdText), bRoundTrip);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as its ASCII bytes, a terminator and zero padding"), IdText),
            Encoded == GrowthTestRawWire(IdText));
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s decodes to the identical name"), IdText),
            Decoded == FName(IdText) && Decoded.ToString().Equals(IdText, ESearchCase::CaseSensitive));
    }

    const FString Longest = FString::ChrN(63, TEXT('a'));
    FLDDefinitionWire LongestWire;
    FName LongestName;
    bGood &= Test.TestTrue(TEXT("A 63-byte id is the longest that still fits before its terminator"),
        FLDDefinitionWire::Encode(FName(*Longest), LongestWire) && LongestWire.Bytes[62] == uint8('a') && LongestWire.Bytes[63] == 0
        && LongestWire.Decode(LongestName) && LongestName.ToString().Equals(Longest, ESearchCase::CaseSensitive));

    // FName identity ignores case and a packaged build returns the first registered casing ("Camp" for "camp");
    // the editor keeps each casing, so these variants reproduce that here.
    const TPair<const TCHAR*, const TCHAR*> CasedIds[] = {
        {TEXT("Camp"), TEXT("camp")},
        {TEXT("Growthtest_Upper"), TEXT("growthtest_upper")}};
    for (const TPair<const TCHAR*, const TCHAR*>& CasedId : CasedIds)
    {
        FLDDefinitionWire Canonical;
        FName CanonicalName;
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as the canonical bytes %s of the same name"), CasedId.Key, CasedId.Value),
            FLDDefinitionWire::Encode(FName(CasedId.Key), Canonical) && Canonical == GrowthTestRawWire(CasedId.Value)
            && Canonical.Decode(CanonicalName) && CanonicalName == FName(CasedId.Value)
            && CanonicalName.ToString().Equals(CasedId.Value, ESearchCase::CaseSensitive));
    }

    const TPair<const TCHAR*, FName> BadIds[] = {
        {TEXT("a leading digit"), FName(TEXT("2nd_card"))},
        {TEXT("a hyphen"), FName(TEXT("active-elbow"))},
        {TEXT("an empty name"), FName(TEXT(""))},
        {TEXT("NAME_None"), FName(NAME_None)},
        {TEXT("a 64-byte id"), FName(*FString::ChrN(64, TEXT('a')))}};
    for (const TPair<const TCHAR*, FName>& BadId : BadIds)
    {
        FLDDefinitionWire Cleared = GrowthTestRawWire(TEXT("stale_bytes"));
        bGood &= Test.TestFalse(FString::Printf(TEXT("Encode rejects %s"), BadId.Key), FLDDefinitionWire::Encode(BadId.Value, Cleared));
        bGood &= Test.TestTrue(FString::Printf(TEXT("A rejected encode of %s leaves only zero bytes"), BadId.Key),
            Cleared == FLDDefinitionWire());
    }

    FLDDefinitionWire Unterminated;
    FMemory::Memset(Unterminated.Bytes, uint8('a'), sizeof(Unterminated.Bytes));
    FLDDefinitionWire DirtyPadding = GrowthTestRawWire(TEXT("camp"));
    DirtyPadding.Bytes[5] = uint8('x');
    FLDDefinitionWire DirtyTail = GrowthTestRawWire(TEXT("camp"));
    DirtyTail.Bytes[63] = 1;
    const TPair<const TCHAR*, FLDDefinitionWire> BadWires[] = {
        {TEXT("64 non-zero bytes without a terminator"), Unterminated},
        {TEXT("a non-zero byte right after the terminator"), DirtyPadding},
        {TEXT("a non-zero last padding byte"), DirtyTail},
        {TEXT("an uppercase byte"), GrowthTestRawWire(TEXT("cAmp"))},
        {TEXT("a leading digit"), GrowthTestRawWire(TEXT("9camp"))},
        {TEXT("an empty buffer"), FLDDefinitionWire()}};
    for (const TPair<const TCHAR*, FLDDefinitionWire>& BadWire : BadWires)
    {
        FName Leftover(TEXT("camp"));
        bGood &= Test.TestFalse(FString::Printf(TEXT("Decode rejects %s"), BadWire.Key), BadWire.Value.Decode(Leftover));
        bGood &= Test.TestTrue(FString::Printf(TEXT("A rejected decode of %s yields NAME_None"), BadWire.Key), Leftover.IsNone());
    }

    bGood &= Test.TestFalse(TEXT("Unspawned cannot send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Unspawned));
    bGood &= Test.TestTrue(TEXT("Alive can send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Alive));
    bGood &= Test.TestTrue(TEXT("Dead can send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Dead));
    bGood &= Test.TestFalse(TEXT("Left cannot send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Left));

    FLDBuildCommand Build;
    Build.Generation = 3;
    Build.Life = 2;
    Build.ExpectedLifePhase = ELDLifePhase::Dead;
    Build.RequestId = 7;
    Build.ExpectedBuildRevision = 9;
    Build.CatalogDigest.Bytes[0] = 0xAB;
    Build.Kind = ELDBuildCommandKind::PickCard;
    Build.OfferId = FGuid(0x0FFE4000, 1, 2, 3);
    Build.OfferRevision = 5;
    Build.Option = GrowthTestRawWire(TEXT("card_third_breath"));
    Build.Slot = 1;
    Build.PointCounts = {1, 0, 2, 0, 0};
    const TCHAR* BuildFamily = TEXT("Build");
    bGood &= Test.TestTrue(TEXT("A copied build command keeps its terms"), Build.SameTerms(FLDBuildCommand(Build)));
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Generation"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.Generation; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Life"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.Life; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("ExpectedLifePhase"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.ExpectedLifePhase = ELDLifePhase::Alive; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("RequestId"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.RequestId; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("ExpectedBuildRevision"), Build,
        [](FLDBuildCommand& Mutated) { ++Mutated.ExpectedBuildRevision; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("CatalogDigest"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.CatalogDigest.Bytes[31] = 0x5A; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Kind"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Kind = ELDBuildCommandKind::SkipCards; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("OfferId"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.OfferId = FGuid(0x0FFE4000, 1, 2, 4); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("OfferRevision"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.OfferRevision; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Option"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Option = GrowthTestRawWire(TEXT("craft_q_ground")); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Slot"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Slot = FLDBuildCommand::AnySlot; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("PointCounts"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.PointCounts[4] = 1; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("PointCounts length"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.PointCounts.Pop(); });
    // Spec §6.4 card terms.
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("bInstallIfPossible"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.bInstallIfPossible = true; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("CardSerial"), Build, [](FLDBuildCommand& Mutated) { Mutated.CardSerial = 3; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("CardTarget"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.CardTarget = ELDCardTargetKind::Dash; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("TargetDefinition"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.TargetDefinition = GrowthTestRawWire(TEXT("craft_q_ground")); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Element"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Element = ELDDemoElement::Fire; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("ReplacingSerial"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.ReplacingSerial = 2; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("bNonAttack"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.bNonAttack = true; });
    // Client-sent enums are whitelisted, never mapped to a neighbour.
    for (const ELDBuildCommandKind Kind : {ELDBuildCommandKind::ActiveChoice, ELDBuildCommandKind::LearnBlueprint,
        ELDBuildCommandKind::AllocatePoints, ELDBuildCommandKind::ShopBuy, ELDBuildCommandKind::ShopRefresh,
        ELDBuildCommandKind::Respec,
        ELDBuildCommandKind::ReplaceActive, ELDBuildCommandKind::ForgetActive, ELDBuildCommandKind::SkipActiveOffer,
        ELDBuildCommandKind::FinalMod, ELDBuildCommandKind::RankUpSkill, ELDBuildCommandKind::PickCard, ELDBuildCommandKind::SkipCards,
        ELDBuildCommandKind::RerollCards, ELDBuildCommandKind::InstallCard, ELDBuildCommandKind::UninstallCard,
        ELDBuildCommandKind::SellBlueprint, ELDBuildCommandKind::SetDelivery, ELDBuildCommandKind::SellCard,
        ELDBuildCommandKind::TradeCards, ELDBuildCommandKind::SetNonAttack, ELDBuildCommandKind::Undo})
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("Build kind %u is known"), uint32(Kind)), LDGrowthWire::IsKnownBuildKind(Kind));
    }
    // The fixed actives' commands stay decodable and are refused as retired; the others are live.
    for (const ELDBuildCommandKind Kind : {ELDBuildCommandKind::ActiveChoice, ELDBuildCommandKind::LearnBlueprint,
        ELDBuildCommandKind::ReplaceActive, ELDBuildCommandKind::ForgetActive, ELDBuildCommandKind::SkipActiveOffer,
        ELDBuildCommandKind::RankUpSkill, ELDBuildCommandKind::SellBlueprint, ELDBuildCommandKind::FinalMod})
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("Build kind %u is retired"), uint32(Kind)), LDGrowthWire::IsRetiredBuildKind(Kind));
    }
    bGood &= Test.TestFalse(TEXT("A live kind is not retired"), LDGrowthWire::IsRetiredBuildKind(ELDBuildCommandKind::SetDelivery));
    // 10-13, 24 and 25 are the retired component commands, 20 the retired skill merchant; 36-39 are the shop's, 40 is SetDelivery, 41-42 sell and trade cards, 43 SetNonAttack, 44 Undo, 45 is unused.
    for (const uint8 Unknown : {uint8(0), uint8(4), uint8(9), uint8(10), uint8(13), uint8(20), uint8(24), uint8(25), uint8(45), uint8(255)})
    {
        bGood &= Test.TestFalse(FString::Printf(TEXT("Build kind %u is refused"), uint32(Unknown)),
            LDGrowthWire::IsKnownBuildKind(static_cast<ELDBuildCommandKind>(Unknown)));
    }
    bGood &= Test.TestTrue(TEXT("Card targets 0..4 are known, 5 is refused"),
        LDGrowthWire::IsKnownCardTarget(ELDCardTargetKind::Body) && LDGrowthWire::IsKnownCardTarget(ELDCardTargetKind::None)
        && !LDGrowthWire::IsKnownCardTarget(static_cast<ELDCardTargetKind>(5)));
    bGood &= Test.TestTrue(TEXT("Elements 0..5 are known, 6 is refused"),
        LDGrowthWire::IsKnownElement(ELDDemoElement::Electric) && LDGrowthWire::IsKnownElement(ELDDemoElement::None)
        && LDGrowthWire::IsKnownElement(ELDDemoElement::Rot) && !LDGrowthWire::IsKnownElement(static_cast<ELDDemoElement>(6)));
    FName Optional(TEXT("stale"));
    bGood &= Test.TestTrue(TEXT("An all-zero optional definition decodes to None"),
        LDGrowthWire::DecodeOptional(FLDDefinitionWire(), Optional) && Optional.IsNone());
    bGood &= Test.TestTrue(TEXT("A malformed optional definition is refused"),
        !LDGrowthWire::DecodeOptional(GrowthTestRawWire(TEXT("9camp")), Optional) && Optional.IsNone());

    // #198: Build is the only request family; the retired choice (1) and shop (2) family numbers decode to nothing.
    bGood &= Test.TestTrue(TEXT("Build is a known growth family"), LDGrowthWire::IsKnownFamily(ELDGrowthFamily::Build));
    bGood &= Test.TestFalse(TEXT("None is no growth family"), LDGrowthWire::IsKnownFamily(ELDGrowthFamily::None));
    for (const uint8 Retired : {uint8(1), uint8(2)})
    {
        bGood &= Test.TestFalse(FString::Printf(TEXT("The retired family %u is refused, not mapped to a neighbour"), uint32(Retired)),
            LDGrowthWire::IsKnownFamily(static_cast<ELDGrowthFamily>(Retired)));
    }
    // Retired reasons keep their numbers reserved: none of them names a reason any more.
    for (const uint16 Retired : {uint16(40), uint16(41), uint16(43), uint16(46), uint16(47), uint16(48), uint16(49), uint16(50), uint16(51),
        uint16(52), uint16(53), uint16(54), uint16(55), uint16(57), uint16(63), uint16(65), uint16(66), uint16(67), uint16(68), uint16(72),
        uint16(74), uint16(180), uint16(181), uint16(182)})
    {
        bGood &= Test.TestEqual(FString::Printf(TEXT("Retired growth reason %u has no name"), uint32(Retired)),
            FString(LDGrowthWire::ReasonName(LDGrowthWire::Reason(Retired))), FString(TEXT("Unknown")));
    }
    const TPair<ELDGrowthReason, uint16> NewReasons[] = {{ELDGrowthReason::NotEnoughPoints, 56},
        {ELDGrowthReason::PhaseClosed, 58}, {ELDGrowthReason::NotOwned, 60},
        {ELDGrowthReason::AlreadyInstalled, 61}, {ELDGrowthReason::NotInstalled, 62},
        {ELDGrowthReason::InvalidTarget, 64}, {ELDGrowthReason::WorkshopFull, 151}, {ELDGrowthReason::SlotFull, 152}, {ELDGrowthReason::AmpFull, 153},
        {ELDGrowthReason::NoCardOffer, 190},
        {ELDGrowthReason::NoReroll, 191}, {ELDGrowthReason::NotInOffer, 192}, {ELDGrowthReason::SlotLocked, 210},
        {ELDGrowthReason::SkillWindingUp, 211}, {ELDGrowthReason::CommandRetired, 212}};
    for (const TPair<ELDGrowthReason, uint16>& Row : NewReasons)
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as %u"), LDGrowthWire::ReasonName(Row.Key), uint32(Row.Value)),
            LDGrowthWire::Raw(Row.Key) == Row.Value && FString(LDGrowthWire::ReasonName(Row.Key)) != TEXT("Unknown"));
    }
    return bGood;
}

// ---- Request streams --------------------------------------------------------------------------

using FGrowthTestStream = TLDGrowthRequestStream<FLDBuildCommand, FLDBuildReceipt>;

FLDBuildCommand GrowthTestBuildCommand(uint64 RequestId)
{
    FLDBuildCommand Command;
    Command.Generation = 4;
    Command.Life = 2;
    Command.ExpectedLifePhase = ELDLifePhase::Alive;
    Command.RequestId = RequestId;
    Command.ExpectedBuildRevision = 1;
    Command.Kind = ELDBuildCommandKind::PickCard;
    Command.OfferId = FGuid(0x0FFE4000, 0, 0, uint32(RequestId));
    Command.OfferRevision = RequestId;
    Command.Option = GrowthTestRawWire(TEXT("card_third_breath"));
    return Command;
}

FLDBuildReceipt GrowthTestBuildReceipt(const FLDBuildCommand& Command, ELDReceiptOutcome Outcome, ELDGrowthReason Reason)
{
    FLDBuildReceipt Receipt;
    Receipt.Header.Generation = Command.Generation;
    Receipt.Header.Family = ELDGrowthFamily::Build;
    Receipt.Header.RequestId = Command.RequestId;
    Receipt.Header.OriginalLife = Command.Life;
    Receipt.Header.OriginalLifePhase = Command.ExpectedLifePhase;
    Receipt.Header.Outcome = Outcome;
    Receipt.Header.Reason = LDGrowthWire::Raw(Reason);
    Receipt.Kind = Command.Kind;
    Receipt.OfferId = Command.OfferId;
    Command.Option.Decode(Receipt.DefinitionId);
    return Receipt;
}

struct FGrowthTestAdmission
{
    ELDAdmissionStatus Status = ELDAdmissionStatus::None;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const FLDBuildReceipt* Final = nullptr;
    bool bReserved = false;
};

FGrowthTestAdmission GrowthTestAdmit(FGrowthTestStream& Stream, const FLDBuildCommand& Command, uint64 Arrival)
{
    FLDPendingReceiptInfo Info;
    Info.OriginalLife = Command.Life;
    Info.OriginalLifePhase = Command.ExpectedLifePhase;
    FGrowthTestAdmission Result;
    Result.Status = Stream.Admit(Command, Command.RequestId, Info, Arrival, Result.Reason, Result.Final, Result.bReserved);
    return Result;
}

bool GrowthTestExpectAdmission(FAutomationTestBase& Test, const FGrowthTestAdmission& Actual, ELDAdmissionStatus Status,
    ELDGrowthReason Reason, bool bReserved, const TCHAR* What)
{
    bool bGood = GrowthTestEnum(Test, FString::Printf(TEXT("%s: admission"), What), Actual.Status, Status);
    bGood &= GrowthTestReason(Test, FString::Printf(TEXT("%s: reason"), What), Actual.Reason, Reason);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: sequence %s"), What, bReserved ? TEXT("reserved") : TEXT("not reserved")),
        Actual.bReserved == bReserved);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: a receipt is returned only for a Final admission"), What),
        (Actual.Final != nullptr) == (Status == ELDAdmissionStatus::Final));
    return bGood;
}

bool GrowthTestPendingIs(FAutomationTestBase& Test, const FGrowthTestStream& Stream, const FLDBuildCommand& Command, uint64 Arrival,
    const TCHAR* What)
{
    const FGrowthTestStream::FPending* Pending = Stream.GetPending();
    if (!Test.TestNotNull(FString::Printf(TEXT("%s: a request is pending"), What), Pending))
    {
        return false;
    }
    bool bGood = Test.TestEqual(FString::Printf(TEXT("%s: pending request id"), What), Stream.PendingRequestId(), Command.RequestId);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: the pending terms are the admitted ones"), What), Pending->Command.SameTerms(Command));
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: pending arrival"), What), Pending->Arrival, Arrival);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: pending original life and phase"), What),
        Pending->Info.OriginalLife == Command.Life && Pending->Info.OriginalLifePhase == Command.ExpectedLifePhase);
    return bGood;
}

bool GrowthTestRunRequests(FAutomationTestBase& Test)
{
    FGrowthTestStream Stream;
    const FLDBuildReceipt* Final = nullptr;
    const FLDPendingReceiptInfo* Info = nullptr;
    bool bGood = true;

    FGrowthTestAdmission Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(0), 100);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::InvalidRequest, false,
        TEXT("Request id 0"));
    bGood &= Test.TestNull(TEXT("Request id 0 leaves nothing pending"), Stream.GetPending());

    const FLDBuildCommand First = GrowthTestBuildCommand(1);
    Admission = GrowthTestAdmit(Stream, First, 101);
    if (!GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None, true, TEXT("Request 1"))
        || !GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After admitting request 1")))
    {
        return false;
    }
    Admission = GrowthTestAdmit(Stream, First, 102);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None, true,
        TEXT("Request 1 resent with the same terms"));
    bGood &= GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After the identical resend"));
    FLDBuildCommand ChangedFirst = First;
    ChangedFirst.Option = GrowthTestRawWire(TEXT("card_live_wire"));
    Admission = GrowthTestAdmit(Stream, ChangedFirst, 103);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict, false,
        TEXT("Request 1 resent with another option"));
    bGood &= GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After the conflicting resend"));
    Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(2), 104);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestInFlight, false,
        TEXT("Request 2 while request 1 is pending"));
    bGood &= GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After the in-flight refusal"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of pending request 1"), Stream.Lookup(1, Final, Info), ELDReceiptLookup::Pending);
    bGood &= Test.TestTrue(TEXT("A pending lookup reports only the original life and phase"),
        Info && !Final && Info->OriginalLife == First.Life && Info->OriginalLifePhase == First.ExpectedLifePhase);

    if (!Test.TestEqual(TEXT("Request 1 is pending before it finalizes"), Stream.PendingRequestId(), uint64(1)))
    {
        return false;
    }
    Stream.Finalize(GrowthTestBuildReceipt(First, ELDReceiptOutcome::Rejected, ELDGrowthReason::OfferGuardStale));
    bGood &= Test.TestNull(TEXT("Finalizing request 1 clears the pending slot"), Stream.GetPending());
    bGood &= Test.TestEqual(TEXT("Request 1 is finalized"), Stream.GetFinalizedThrough(), uint64(1));
    Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(3), 105);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::OutOfOrder, false,
        TEXT("Request 3 skipping request 2"));
    Admission = GrowthTestAdmit(Stream, First, 106);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::Final, ELDGrowthReason::None, true,
        TEXT("Replaying finalized request 1"));
    bGood &= Test.TestTrue(TEXT("The replay returns the stored rejected receipt instead of executing again"),
        Admission.Final && Admission.Final->Header.RequestId == 1 && Admission.Final->Header.Outcome == ELDReceiptOutcome::Rejected
        && LDGrowthWire::Reason(Admission.Final->Header.Reason) == ELDGrowthReason::OfferGuardStale
        && Admission.Final->DefinitionId == FName(TEXT("card_third_breath")));
    bGood &= Test.TestNull(TEXT("A replay does not reopen the request"), Stream.GetPending());
    Admission = GrowthTestAdmit(Stream, ChangedFirst, 107);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict, false,
        TEXT("Finalized request 1 with another option"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of finalized request 1"), Stream.Lookup(1, Final, Info), ELDReceiptLookup::Final);
    bGood &= Test.TestTrue(TEXT("A final lookup returns the stored receipt"),
        Final && !Info && Final->Header.RequestId == 1 && Final->OfferId == First.OfferId);
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 2 before it is admitted"), Stream.Lookup(2, Final, Info),
        ELDReceiptLookup::NotFound);
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request id 0"), Stream.Lookup(0, Final, Info), ELDReceiptLookup::NotFound);
    bGood &= Test.TestTrue(TEXT("A NotFound lookup carries nothing"), !Final && !Info);

    const int32 Capacity = FGrowthTestStream::WindowCapacity;
    for (uint64 RequestId = 2; RequestId <= uint64(Capacity) + 1; ++RequestId)
    {
        const FLDBuildCommand Ordered = GrowthTestBuildCommand(RequestId);
        const FGrowthTestAdmission InOrder = GrowthTestAdmit(Stream, Ordered, 200 + RequestId);
        if (!Test.TestTrue(FString::Printf(TEXT("Request %llu is admitted in order"), RequestId),
            InOrder.Status == ELDAdmissionStatus::AcceptedPending && Stream.PendingRequestId() == RequestId))
        {
            return false;
        }
        Stream.Finalize(GrowthTestBuildReceipt(Ordered, ELDReceiptOutcome::Applied, ELDGrowthReason::None));
    }
    bGood &= Test.TestEqual(TEXT("65 requests are finalized"), Stream.GetFinalizedThrough(), uint64(Capacity) + 1);
    Admission = GrowthTestAdmit(Stream, First, 300);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::ReceiptExpired, false,
        TEXT("Request 1 after 65 finalized requests"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 1 outside the 64-receipt window"), Stream.Lookup(1, Final, Info),
        ELDReceiptLookup::ReceiptExpired);
    bGood &= Test.TestTrue(TEXT("An expired lookup carries no receipt"), !Final && !Info);
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 2, the oldest receipt still in the window"), Stream.Lookup(2, Final, Info),
        ELDReceiptLookup::Final);
    Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(2), 301);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::Final, ELDGrowthReason::None, true,
        TEXT("Replaying request 2 inside the window"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 66 before it is admitted"), Stream.Lookup(66, Final, Info),
        ELDReceiptLookup::NotFound);
    return bGood;
}

// ---- Progression rules ------------------------------------------------------------------------

// Reads the producer-exported approved_base only; there is no live-data fallback.
bool GrowthTestReadFixture(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& OutCatalog)
{
    if (!LDTestApprovedFixture::Read(Test, OutCatalog))
    {
        return false;
    }
    const FLDDemoContentParameters& Tuning = OutCatalog->Get().Parameters;
    const FLDDemoProgressionDefinition& Curve = OutCatalog->Get().Progression;
    // Phase 2D: the curve scaled to L16 = 9,000 XP.
    const TArray<int64> ApprovedThresholds = {0, 110, 263, 459, 698, 980, 1305, 1673, 2084, 2538,
        3084, 3722, 4452, 5876, 7392, 9000};
    bool bApproved = Test.TestTrue(TEXT("Fixture carries the approved 16-level cumulative XP thresholds"),
        Curve.XPStart == 0 && Curve.XPThresholds == ApprovedThresholds);
    bApproved &= Test.TestTrue(TEXT("Fixture carries MaxLevel 16 and three active slots"),
        Curve.MaxLevel == 16 && Curve.ActiveSlots == 3);
    bApproved &= Test.TestTrue(TEXT("Fixture carries REWARD.PlayerXP 75 + 22/level and the level-gap factor 12% per level in [0.4, 1.6]"),
        Tuning.PlayerXPBase == 75 && Tuning.PlayerXPPerLevel == 22 && Tuning.LevelGapXPStepBp == 1200
        && Tuning.LevelGapXPMinBp == 4000 && Tuning.LevelGapXPMaxBp == 16000);
    bApproved &= Test.TestTrue(TEXT("Fixture carries 3 opening points, 3 per level, 1 per overflow step of 1500 / 3000 / 4500 XP past level 16 and a 4 s safe window"),
        Tuning.OpeningPoints == 3 && Tuning.PointsPerLevel == 3 && Tuning.MaxLevelPoints == 1 && Tuning.MaxLevelPointsXP == 1500
        && Tuning.MaxLevelPointsXPStep == 1500 && Tuning.BuildSafeWindowMs == 4000);
    bApproved &= Test.TestTrue(TEXT("Fixture carries the five point-bought stats"), OutCatalog->Get().Stats.Num() == 5);
    return bApproved;
}

bool GrowthTestPlan(FAutomationTestBase& Test, const FLDDemoProgressionDefinition& Curve, int64 CurrentXP, uint8 CurrentLevel, int64 Grant,
    int32 ExpectedLevel, const TCHAR* What)
{
    LDProgression::FExperienceChange Change;
    const ELDGrowthReason Outcome = LDProgression::PlanExperience(Curve, CurrentXP, CurrentLevel, Grant, Change);
    bool bGood = GrowthTestReason(Test, FString::Printf(TEXT("%s: outcome"), What), Outcome, ELDGrowthReason::None);
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: cumulative XP"), What), Change.NewXP, CurrentXP + Grant);
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: level before"), What), int32(Change.LevelBefore), int32(CurrentLevel));
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: level after"), What), int32(Change.LevelAfter), ExpectedLevel);
    return bGood;
}

FLDGrowthBuild GrowthTestBuild(const FLDDemoContentDefinitions& Content, uint8 Level, TArray<FLDLearnedActive> Actives = {},
    TArray<int32> Points = {})
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Level;
    // A build after R2: Q, W and E are open.
    Build.SlotCount = 3;
    Build.Actives = MoveTemp(Actives);
    if (!Points.IsEmpty())
    {
        Build.StatPoints = MoveTemp(Points);
    }
    LDProgression::NormalizeBuild(Build);
    return Build;
}

bool GrowthTestPoints(FAutomationTestBase& Test, const FLDDemoContentDefinitions& Content, uint8 Level, int64 XP, int64 Expected,
    const TCHAR* What)
{
    int64 Earned = -1;
    const ELDGrowthReason Reason = LDProgression::EarnedPoints(Content, Level, XP, Earned);
    return GrowthTestReason(Test, FString::Printf(TEXT("%s: outcome"), What), Reason, ELDGrowthReason::None)
        && Test.TestEqual(FString::Printf(TEXT("%s: earned points"), What), Earned, Expected);
}

bool GrowthTestRunProgression(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Approved = Catalog->Get();
    const FLDDemoProgressionDefinition& Curve = Approved.Progression;
    bool bGood = true;

    const TPair<int64, int32> LevelCases[] = {{0, 1}, {109, 1}, {110, 2}, {458, 3}, {459, 4}, {2537, 9},
        {2538, 10}, {8999, 15}, {9000, 16}, {MAX_int64, 16}};
    for (const TPair<int64, int32>& LevelCase : LevelCases)
    {
        uint8 Level = 0;
        const ELDGrowthReason Outcome = LDProgression::LevelForXP(Curve, LevelCase.Key, Level);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("LevelForXP(%lld) outcome"), LevelCase.Key), Outcome, ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Level at %lld cumulative XP"), LevelCase.Key), int32(Level), LevelCase.Value);
    }
    uint8 RefusedLevel = 5;
    bGood &= GrowthTestReason(Test, TEXT("LevelForXP(-1)"), LDProgression::LevelForXP(Curve, -1, RefusedLevel),
        ELDGrowthReason::DataInvalid);
    bGood &= Test.TestEqual(TEXT("A refused LevelForXP reports no level"), int32(RefusedLevel), 0);
    // Slots open by rest (SlotCount), never by level: Q alone at any level, W and E once the rests opened them.
    for (const int32 Level : {1, 5, 16})
    {
        FLDGrowthBuild AtLevel = LDProgression::StartBuild(Approved);
        AtLevel.Level = uint8(Level);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Only Q is open at level %d before any rest opens more"), Level),
            int32(LDProgression::UnlockedSlots(Approved, AtLevel)), 1);
        AtLevel.SlotCount = 3;
        bGood &= Test.TestEqual(FString::Printf(TEXT("Three slots open at level %d after R2"), Level),
            int32(LDProgression::UnlockedSlots(Approved, AtLevel)), 3);
    }
    bGood &= GrowthTestPlan(Test, Curve, 0, 1, 109, 1, TEXT("109 XP at level 1 stays at level 1"));
    bGood &= GrowthTestPlan(Test, Curve, 0, 1, 110, 2, TEXT("110 XP reaches level 2"));
    bGood &= GrowthTestPlan(Test, Curve, 110, 2, 153, 3, TEXT("153 more XP reaches level 3"));
    bGood &= GrowthTestPlan(Test, Curve, 0, 1, 980, 6, TEXT("980 XP crosses several levels at once"));
    bGood &= GrowthTestPlan(Test, Curve, 2538, 10, 1914, 13, TEXT("1914 XP at level 10 reaches level 13"));
    bGood &= GrowthTestPlan(Test, Curve, 9000, 16, 5000, 16, TEXT("XP keeps accumulating at the top level"));
    LDProgression::FExperienceChange Change;
    bGood &= GrowthTestReason(Test, TEXT("1 XP past the int64 bound"), LDProgression::PlanExperience(Curve, MAX_int64, 16, 1, Change),
        ELDGrowthReason::ArithmeticOverflow);
    bGood &= Test.TestTrue(TEXT("An overflowing plan carries no partial result"), Change.NewXP == 0 && Change.LevelAfter == 0);
    bGood &= GrowthTestReason(Test, TEXT("120 XP recorded as level 1"), LDProgression::PlanExperience(Curve, 120, 1, 20, Change),
        ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("A negative XP grant"), LDProgression::PlanExperience(Curve, 0, 1, -1, Change),
        ELDGrowthReason::DataInvalid);

    const uint8 MaxLevel = uint8(Curve.MaxLevel);
    LDProgression::FRewardAmounts Reward;
    bGood &= GrowthTestReason(Test, TEXT("A level 1 contender kill"),
        LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, 1, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("Level 1 contender kill XP"), Reward.XP, int64(75));
    bGood &= GrowthTestReason(Test, TEXT("A level 10 contender kill"),
        LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, 10, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("Level 10 contender kill XP"), Reward.XP, int64(273));
    bGood &= GrowthTestReason(Test, TEXT("A level 16 contender kill"),
        LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, 16, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("Level 16 contender kill XP"), Reward.XP, int64(405));
    // REWARD.LevelGapXP: 12% per level of gap, clamped to [0.4, 1.6], rounded down.
    int64 Scaled = 0;
    const auto Gap = [&](int64 Base, uint8 Killer, uint8 Victim, int64 Expected)
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Level %d kills level %d"), Killer, Victim),
            LDProgression::LevelGapXP(Approved.Parameters, Base, Killer, Victim, Scaled), ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Level %d kills level %d XP"), Killer, Victim), Scaled, Expected);
    };
    Gap(150, 5, 5, 150);
    Gap(150, 12, 5, 60);
    Gap(170, 16, 6, 68);
    Gap(290, 5, 12, 464);
    Gap(110, 8, 6, 83);
    bGood &= GrowthTestReason(Test, TEXT("A level 0 killer"),
        LDProgression::LevelGapXP(Approved.Parameters, 150, 0, 5, Scaled), ELDGrowthReason::DataInvalid);
    for (const uint8 VictimLevel : {uint8(0), uint8(17)})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("A level %d contender kill"), VictimLevel),
            LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, VictimLevel, Reward), ELDGrowthReason::DataInvalid);
        bGood &= Test.TestTrue(FString::Printf(TEXT("A refused level %d kill grants nothing"), VictimLevel),
            Reward.XP == 0);
    }
    bGood &= GrowthTestReason(Test, TEXT("A monster_scavenger kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_scavenger")), 0, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("monster_scavenger XP"), Reward.XP, int64(24));
    bGood &= GrowthTestReason(Test, TEXT("A monster_guardian kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_guardian")), 0, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("monster_guardian XP"), Reward.XP, int64(128));
    bGood &= GrowthTestReason(Test, TEXT("A monster_advisor kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_advisor")), 0, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("monster_advisor XP"), Reward.XP, int64(395));
    // #97/#345 camp growth (Review1-C: 12%): +12% of the base XP per stage that life spawned with, floored.
    for (const auto& [Monster, Stage, XP] : TArray<TTuple<const TCHAR*, uint8, int64>>{
        {TEXT("monster_scavenger"), 3, 32}, {TEXT("monster_guardian"), 5, 204},
        {TEXT("monster_advisor"), 10, 869}, {TEXT("monster_scavenger"), 10, 52},
        {TEXT("monster_director"), 0, 700}, {TEXT("monster_director"), 6, 1204}, {TEXT("monster_property"), 10, 1540}})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("A stage %u %s kill"), Stage, Monster),
            LDProgression::MonsterKillReward(*Catalog, FName(Monster), Stage, Reward), ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Stage %u %s pays %lld XP"), Stage, Monster, XP), Reward.XP, XP);
    }
    bGood &= GrowthTestReason(Test, TEXT("A camp kill past the growth cap"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_guardian")), 11, Reward), ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("An unknown monster kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_unknown")), 0, Reward), ELDGrowthReason::DataInvalid);

    // ---- #198 points: derived from the level and XP, never stored ----
    bGood &= GrowthTestPoints(Test, Approved, 1, 0, 3, TEXT("The opening grants 3 points"));
    bGood &= GrowthTestPoints(Test, Approved, 2, 110, 6, TEXT("Level 2 adds 3"));
    bGood &= GrowthTestPoints(Test, Approved, 10, 2538, 30, TEXT("Level 10 holds 3 + 9 x 3"));
    bGood &= GrowthTestPoints(Test, Approved, 15, 8999, 45, TEXT("Level 15 one XP short of the top earns no XP grant"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 9000, 48, TEXT("Level 16 at its threshold holds 3 + 15 x 3"));
    // Phase 2D overflow ladder: the k-th point needs 1500 x k more XP than the one before.
    bGood &= GrowthTestPoints(Test, Approved, 16, 10499, 48, TEXT("1499 XP past level 16 grants nothing yet"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 10500, 49, TEXT("The first 1500 XP past level 16 grants 1"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 13499, 49, TEXT("The second step needs 3000 more"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 13500, 50, TEXT("1500 + 3000 XP past level 16 grants 2"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 91500, 58, TEXT("Ten ladder steps (82500 XP) past level 16"));
    int64 Earned = -1;
    bGood &= GrowthTestReason(Test, TEXT("A level that does not match its XP"), LDProgression::EarnedPoints(Approved, 2, 0, Earned),
        ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("Negative XP"), LDProgression::EarnedPoints(Approved, 1, -1, Earned), ELDGrowthReason::DataInvalid);
    bGood &= Test.TestEqual(TEXT("A refused derivation reports no points"), Earned, int64(0));
    {
        FLDDemoContentDefinitions Broken = Approved;
        Broken.Parameters.MaxLevelPointsXP = 0;
        bGood &= GrowthTestReason(Test, TEXT("A zero max-level XP step"), LDProgression::EarnedPoints(Broken, 16, 3700, Earned),
            ELDGrowthReason::DataInvalid);
        Broken.Parameters.MaxLevelPointsXP = 1500;
        Broken.Parameters.PointsPerLevel = -1;
        bGood &= GrowthTestReason(Test, TEXT("Negative points per level"), LDProgression::EarnedPoints(Broken, 2, 60, Earned),
            ELDGrowthReason::DataInvalid);
        Broken.Parameters.PointsPerLevel = 3;
        Broken.Parameters.MaxLevelPoints = MAX_int64 / 2;
        bGood &= GrowthTestReason(Test, TEXT("Max-level grants past the int64 bound"), LDProgression::EarnedPoints(Broken, 16, 14250, Earned),
            ELDGrowthReason::ArithmeticOverflow);
    }

    const FLDGrowthBuild Start = LDProgression::StartBuild(Approved);
    bGood &= Test.TestTrue(TEXT("The match-start build is level 1 at revision 1 with one zero count per stat and Q's default delivery"),
        Start.Level == 1 && Start.Revision == 1 && Start.StatPoints == TArray<int32>({0, 0, 0, 0, 0}) && Start.Actives.Num() == 1
        && Start.Actives[0].Slot == 0 && Start.Actives[0].Id == LDProgression::DefaultDelivery(Approved, 0)
        && Start.Actives[0].Id == FName(TEXT("craft_q_targeted")));
    int64 Unspent = -1;
    bGood &= Test.TestTrue(TEXT("The match-start build holds the 3 opening points unspent"),
        LDProgression::UnspentPoints(Approved, Start, 0, Unspent) == ELDGrowthReason::None && Unspent == 3);
    bGood &= Test.TestTrue(TEXT("Allocated points are subtracted"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {1, 0, 2, 0, 0}), 0, Unspent)
            == ELDGrowthReason::None && Unspent == 0);
    bGood &= Test.TestTrue(TEXT("Points earned past level 16 are unspent until allocated"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 16, {}, {40, 0, 0, 0, 8}), 13500, Unspent)
            == ELDGrowthReason::None && Unspent == 2);
    bGood &= GrowthTestReason(Test, TEXT("More allocated than earned is a broken authority record"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {2, 0, 2, 0, 0}), 0, Unspent),
        ELDGrowthReason::AuthorityFault);
    bGood &= GrowthTestReason(Test, TEXT("A point row per stat is required"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {1, 0, 0, 0}), 0, Unspent), ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("A negative point count is refused"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {-1, 0, 0, 0, 0}), 0, Unspent),
        ELDGrowthReason::DataInvalid);

    // ---- Build shape ----
    const FName QTargeted(TEXT("craft_q_targeted")), QGround(TEXT("craft_q_ground")), WGround(TEXT("craft_w_ground"));
    const FName EDirectional(TEXT("craft_e_directional"));
    bGood &= GrowthTestReason(Test, TEXT("One delivery row of its own slot in each of Q/W/E"),
        LDProgression::ValidateBuild(Approved, GrowthTestBuild(Approved, 5, {{EDirectional, 2}, {QTargeted, 0}, {WGround, 1}})),
        ELDGrowthReason::None);
    FLDGrowthBuild Unsorted = GrowthTestBuild(Approved, 3, {{WGround, 1}, {QTargeted, 0}});
    bGood &= Test.TestTrue(TEXT("NormalizeBuild orders actives by slot"), Unsorted.Actives[0].Id == QTargeted && Unsorted.Actives[1].Id == WGround);
    Unsorted.Actives.Swap(0, 1);
    // Only Q is open before R1 (ALDDevelopmentDirector::OpenRestSlots).
    FLDGrowthBuild Unopened = GrowthTestBuild(Approved, 3, {{WGround, 1}});
    Unopened.SlotCount = 1;
    const TPair<const TCHAR*, FLDGrowthBuild> BadBuilds[] = {
        {TEXT("actives out of slot order"), Unsorted},
        {TEXT("one row twice"), GrowthTestBuild(Approved, 3, {{QTargeted, 0}, {QTargeted, 1}})},
        {TEXT("two rows in one slot"), GrowthTestBuild(Approved, 3, {{QTargeted, 0}, {QGround, 0}})},
        {TEXT("a slot past E"), GrowthTestBuild(Approved, 5, {{EDirectional, 3}})},
        {TEXT("an unknown active"), GrowthTestBuild(Approved, 3, {{FName(TEXT("craft_unknown")), 0}})},
        {TEXT("a row in another slot"), GrowthTestBuild(Approved, 3, {{QGround, 1}})},
        {TEXT("a slot no rest has opened yet"), Unopened},
        {TEXT("a missing point row"), GrowthTestBuild(Approved, 3, {}, {0, 0, 0, 0})}};
    for (const TPair<const TCHAR*, FLDGrowthBuild>& Bad : BadBuilds)
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("A build with %s"), Bad.Key), LDProgression::ValidateBuild(Approved, Bad.Value),
            ELDGrowthReason::DataInvalid);
    }

    return bGood;
}

// ---- DEV growth fixture ------------------------------------------------------------------------

// Off without -LDDevGrowthFixture: no caller is admitted and no DEV grant is issued.
bool GrowthTestRunDevFixture(FAutomationTestBase& Test)
{
    FString Error;
    bool bGood = Test.TestFalse(TEXT("The rules run carries no -LDDevGrowthFixture switch"), LDDevGrowthFixture::IsSwitchPresent());
    bGood &= Test.TestTrue(TEXT("Without the switch the fixture admits no caller and says why"),
        !LDDevGrowthFixture::Admit(nullptr, Error) && Error.Contains(TEXT("-LDDevGrowthFixture")));
    // Named level cards: an armed evaluation keeps them to its AI slots; without one only the switch admits any contender, so
    // the in-game test menu (Admit without the switch) never hands a human a chosen card.
    bGood &= Test.TestTrue(TEXT("Level cards reach any contender only under the switch, and only AI slots while an evaluation is armed"),
        !LDDevGrowthFixture::AdmitsLevelCards(false, false, false) && LDDevGrowthFixture::AdmitsLevelCards(true, false, false)
        && !LDDevGrowthFixture::AdmitsLevelCards(true, true, false) && !LDDevGrowthFixture::AdmitsLevelCards(false, true, false)
        && LDDevGrowthFixture::AdmitsLevelCards(false, true, true) && LDDevGrowthFixture::AdmitsLevelCards(true, true, true));
    {
        FLDTestWorld Fixture(true);
        UWorld* World = Fixture.World;
        if (!Test.TestNotNull(TEXT("An isolated world for the fixture entries"), World))
        {
            return false;
        }
        ALDDevelopmentDirector* Development = World->SpawnActor<ALDDevelopmentDirector>();
        ALDGrowthDirector* Growth = World->SpawnActor<ALDGrowthDirector>();
        if (!Test.TestNotNull(TEXT("A development director"), Development) || !Test.TestNotNull(TEXT("A growth director"), Growth))
        {
            return false;
        }
        const FGuid Contender(0xE3, 0, 0, 1);
        FString GrantError;
        FString Detail;
        bGood &= Test.TestTrue(TEXT("DevGrantReward is refused without the switch and issues no ticket"),
            Growth->DevGrantReward(Contender, 80, GrantError) == 0 && GrantError.Contains(TEXT("-LDDevGrowthFixture")));
        bGood &= Test.TestTrue(TEXT("Evaluation level cards are refused without the switch and issue no ticket"),
            Growth->DevGrantEvaluationReward(Contender, 80, {FName(TEXT("card_punch_heal"))}, GrantError) == 0
            && GrantError.Contains(TEXT("-LDDevGrowthFixture")));
        bGood &= Test.TestTrue(TEXT("No ticket exists to poll after a refused grant"),
            Growth->DevGrantStatus(1, Detail) == ELDDevGrantStatus::Unknown);
    }

    return bGood;
}

// ---- Private owner view schema ----------------------------------------------------------------

void GrowthTestReachableStructs(const FProperty* Property, TSet<const UScriptStruct*>& Out)
{
    if (const FStructProperty* AsStruct = CastField<FStructProperty>(Property))
    {
        bool bSeen = false;
        Out.Add(AsStruct->Struct, &bSeen);
        if (!bSeen)
        {
            for (TFieldIterator<FProperty> It(AsStruct->Struct); It; ++It)
            {
                GrowthTestReachableStructs(*It, Out);
            }
        }
    }
    else if (const FArrayProperty* AsArray = CastField<FArrayProperty>(Property))
    {
        GrowthTestReachableStructs(AsArray->Inner, Out);
    }
    else if (const FSetProperty* AsSet = CastField<FSetProperty>(Property))
    {
        GrowthTestReachableStructs(AsSet->ElementProp, Out);
    }
    else if (const FMapProperty* AsMap = CastField<FMapProperty>(Property))
    {
        GrowthTestReachableStructs(AsMap->KeyProp, Out);
        GrowthTestReachableStructs(AsMap->ValueProp, Out);
    }
}

bool GrowthTestCarriesReference(const UStruct* Struct)
{
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
    {
        const FProperty* Leaf = *It;
        if (const FArrayProperty* AsArray = CastField<FArrayProperty>(Leaf))
        {
            Leaf = AsArray->Inner;
        }
        if (CastField<FObjectPropertyBase>(Leaf) || CastField<FInterfaceProperty>(Leaf) || CastField<FDelegateProperty>(Leaf)
            || CastField<FMulticastDelegateProperty>(Leaf) || CastField<FSetProperty>(Leaf) || CastField<FMapProperty>(Leaf))
        {
            return true;
        }
        if (const FStructProperty* AsStruct = CastField<FStructProperty>(Leaf); AsStruct && GrowthTestCarriesReference(AsStruct->Struct))
        {
            return true;
        }
    }
    return false;
}

bool GrowthTestExactFields(FAutomationTestBase& Test, const UScriptStruct* Struct, std::initializer_list<const TCHAR*> Names)
{
    TSet<FName> Expected;
    for (const TCHAR* Name : Names)
    {
        Expected.Add(FName(Name));
    }
    TSet<FName> Actual;
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
    {
        Actual.Add(It->GetFName());
    }
    FString Extra;
    for (const FName& Name : Actual.Difference(Expected))
    {
        Extra += Name.ToString() + TEXT(" ");
    }
    FString Missing;
    for (const FName& Name : Expected.Difference(Actual))
    {
        Missing += Name.ToString() + TEXT(" ");
    }
    return Test.TestTrue(FString::Printf(TEXT("%s has exactly its approved owner fields (extra: %s; missing: %s)"),
        *Struct->GetName(), *Extra, *Missing), Extra.IsEmpty() && Missing.IsEmpty());
}

bool GrowthTestRunPrivacy(FAutomationTestBase& Test)
{
    // Any field added to the private growth views must be added here deliberately (and told to UI).
    bool bGood = GrowthTestExactFields(Test, FLDGrowthOwnerView::StaticStruct(),
        {TEXT("Generation"), TEXT("PublishRevision"), TEXT("Progression"), TEXT("AirdropClaimedSerial")});
    bGood &= GrowthTestExactFields(Test, FLDProgressionView::StaticStruct(),
        {TEXT("bValid"), TEXT("Generation"), TEXT("Life"), TEXT("LifePhase"), TEXT("Level"), TEXT("MaxLevel"),
         TEXT("CumulativeXP"), TEXT("LevelThresholdXP"), TEXT("bHasNextThreshold"), TEXT("NextThresholdXP"),
         TEXT("ProgressionRevision"), TEXT("BuildRevision"), TEXT("CombatInstalledRevision"), TEXT("UnspentPoints"), TEXT("ShopSpentPoints"),
         TEXT("StatPoints"), TEXT("Actives"), TEXT("Cards"), TEXT("CardCapacity"),
         TEXT("QueuedCardOffers"), TEXT("bHasCardOffer"), TEXT("CardOffer"), TEXT("BankedOffers"), TEXT("CardRerolls"), TEXT("CatalogDigest"),
         TEXT("Shop"), TEXT("FieldRewards"), TEXT("UndoKind"), TEXT("UndoCards"), TEXT("UndoPoints"), TEXT("UndoSerial"),
         // 淫人王: the family the seat took, whose cards its offers lean to.
         TEXT("BrawlFamily")});
    bGood &= GrowthTestExactFields(Test, FLDShopView::StaticStruct(), {TEXT("bStocked"), TEXT("Revision"), TEXT("Slots"),
        TEXT("RefreshPrice"), TEXT("SkillPointPrice"), TEXT("SkillPointsBought"), TEXT("SkillPointsMax")});
    bGood &= GrowthTestExactFields(Test, FLDShopSlotView::StaticStruct(), {TEXT("Kind"), TEXT("DefinitionId"), TEXT("Price"), TEXT("bSold")});
    bGood &= GrowthTestExactFields(Test, FLDActiveSlotView::StaticStruct(), {TEXT("DefinitionId"), TEXT("Slot"), TEXT("bNonAttack")});
    bGood &= GrowthTestExactFields(Test, FLDStatPointsView::StaticStruct(), {TEXT("StatId"), TEXT("Points")});
    bGood &= GrowthTestExactFields(Test, FLDCardInstanceView::StaticStruct(),
        {TEXT("Serial"), TEXT("DefinitionId"), TEXT("OfferOrdinal"), TEXT("Target")});
    bGood &= GrowthTestExactFields(Test, FLDCardTargetView::StaticStruct(), {TEXT("Kind"), TEXT("Active"), TEXT("Element")});
    bGood &= GrowthTestExactFields(Test, FLDCardOfferView::StaticStruct(),
        {TEXT("OfferId"), TEXT("Ordinal"), TEXT("OfferRevision"), TEXT("Source"), TEXT("Level"), TEXT("Options")});
    bGood &= GrowthTestExactFields(Test, FLDFieldRewardView::StaticStruct(),
        {TEXT("Event"), TEXT("Serial"), TEXT("XP"), TEXT("Points"), TEXT("Result")});
    bGood &= Test.TestFalse(TEXT("The owner growth view carries no object, delegate or unordered container"),
        GrowthTestCarriesReference(FLDGrowthOwnerView::StaticStruct()));

    const TSet<const UScriptStruct*> GrowthPrivateViews = {FLDGrowthOwnerView::StaticStruct(), FLDProgressionView::StaticStruct(),
        FLDActiveSlotView::StaticStruct(), FLDStatPointsView::StaticStruct(),
        FLDCardInstanceView::StaticStruct(), FLDCardTargetView::StaticStruct(), FLDCardOfferView::StaticStruct(),
        FLDFieldRewardView::StaticStruct(),
        FLDShopView::StaticStruct(), FLDShopSlotView::StaticStruct()};
    TSet<const UScriptStruct*> Nested;
    for (TFieldIterator<FProperty> It(FLDGrowthOwnerView::StaticStruct()); It; ++It)
    {
        GrowthTestReachableStructs(*It, Nested);
    }
    Nested = Nested.Difference(GrowthPrivateViews);
    Nested.Remove(TBaseStructure<FGuid>::Get());
    Nested.Remove(FLDDemoContentDigest::StaticStruct());
    bGood &= Test.TestEqual(TEXT("The owner growth view nests only its approved structs, FGuid and the catalog digest"), Nested.Num(), 0);

    int32 GrowthMembers = 0;
    bool bOnlyGrowth = false;
    for (TFieldIterator<FProperty> It(FLDOwnerState::StaticStruct()); It; ++It)
    {
        TSet<const UScriptStruct*> Reached;
        GrowthTestReachableStructs(*It, Reached);
        if (Reached.Intersect(GrowthPrivateViews).Num() > 0)
        {
            ++GrowthMembers;
            const FStructProperty* AsStruct = CastField<FStructProperty>(*It);
            bOnlyGrowth = It->GetFName() == FName(TEXT("Growth")) && AsStruct && AsStruct->Struct == FLDGrowthOwnerView::StaticStruct();
        }
    }
    bGood &= Test.TestEqual(TEXT("FLDOwnerState carries growth through exactly one member"), GrowthMembers, 1);
    bGood &= Test.TestTrue(TEXT("That member is FLDOwnerState.Growth"), bOnlyGrowth);
    bGood &= Test.TestTrue(TEXT("The owner state replicates only through the owning controller"),
        GetDefault<ALDPlayerController>()->bOnlyRelevantToOwner);

    for (const UClass* PublicClass : {ALDGameState::StaticClass(), ALDPlayerState::StaticClass(), ALDCharacter::StaticClass()})
    {
        for (TFieldIterator<FProperty> It(PublicClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
        {
            TSet<const UScriptStruct*> Reached;
            GrowthTestReachableStructs(*It, Reached);
            bGood &= Test.TestEqual(FString::Printf(TEXT("%s.%s exposes no private growth view"), *PublicClass->GetName(), *It->GetName()),
                Reached.Intersect(GrowthPrivateViews).Num(), 0);
        }
    }
    TSet<const UScriptStruct*> Observed;
    for (TFieldIterator<FProperty> It(FLDWorldView::StaticStruct()); It; ++It)
    {
        GrowthTestReachableStructs(*It, Observed);
    }
    bGood &= Test.TestEqual(TEXT("Observed world views expose no private growth view"), Observed.Intersect(GrowthPrivateViews).Num(), 0);
    return bGood;
}

// ---- Legality matrix and the three build changes (pure) ----------------------------------------

LDProgression::FBuildContext GrowthTestContext(LDProgression::EMatchStage Stage, ELDLifePhase Phase)
{
    LDProgression::FBuildContext Context;
    Context.Stage = Stage;
    Context.LifePhase = Phase;
    return Context;
}

bool GrowthTestRunBuildRules(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    using EStage = LDProgression::EMatchStage;
    using EKind = ELDBuildCommandKind;
    // Field cards and points stay open; delivery and the other planning services keep their own gates.
    const LDProgression::FBuildContext RestAlive = GrowthTestContext(EStage::Rest, ELDLifePhase::Alive);
    const LDProgression::FBuildContext RestLocked = GrowthTestContext(EStage::RestLocked, ELDLifePhase::Alive);
    const LDProgression::FBuildContext RestLockedDead = GrowthTestContext(EStage::RestLocked, ELDLifePhase::Dead);
    const LDProgression::FBuildContext Safe = GrowthTestContext(EStage::Live, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Dead = GrowthTestContext(EStage::Live, ELDLifePhase::Dead);
    const LDProgression::FBuildContext Closed = GrowthTestContext(EStage::Closed, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Unspawned = GrowthTestContext(EStage::Live, ELDLifePhase::Unspawned);
    const LDProgression::FBuildContext Left = GrowthTestContext(EStage::Live, ELDLifePhase::Left);
    // 淫人王: the pick window opens the whole build but the shop and the respec; every other stage of the brawl closes it.
    const LDProgression::FBuildContext Pick = GrowthTestContext(LDProgression::StageForBrawl(1), ELDLifePhase::Alive);
    const LDProgression::FBuildContext PickDead = GrowthTestContext(LDProgression::StageForBrawl(1), ELDLifePhase::Dead);
    const LDProgression::FBuildContext Fight = GrowthTestContext(LDProgression::StageForBrawl(2), ELDLifePhase::Alive);
    const LDProgression::FBuildContext Settle = GrowthTestContext(LDProgression::StageForBrawl(3), ELDLifePhase::Dead);
    struct FGateRow
    {
        const TCHAR* What;
        const LDProgression::FBuildContext* Context;
        ELDGrowthReason Build;
        ELDGrowthReason Points;
    };
    const FGateRow Matrix[] = {
        {TEXT("brawl pick window"), &Pick, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("brawl pick window, dead"), &PickDead, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("brawl fight"), &Fight, ELDGrowthReason::BrawlFight, ELDGrowthReason::BrawlFight},
        {TEXT("brawl settle"), &Settle, ELDGrowthReason::BrawlFight, ELDGrowthReason::BrawlFight},
        {TEXT("rest build window, alive"), &RestAlive, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("rest return step, alive"), &RestLocked, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("rest return step, dead"), &RestLockedDead, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("live, alive (in combat or not)"), &Safe, ELDGrowthReason::FieldBuild, ELDGrowthReason::None},
        {TEXT("live, dead"), &Dead, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("closed"), &Closed, ELDGrowthReason::PhaseClosed, ELDGrowthReason::PhaseClosed},
        {TEXT("unspawned"), &Unspawned, ELDGrowthReason::LifePhaseChanged, ELDGrowthReason::LifePhaseChanged},
        {TEXT("left"), &Left, ELDGrowthReason::LifePhaseChanged, ELDGrowthReason::LifePhaseChanged}};
    bool bGood = true;
    for (const FGateRow& Row : Matrix)
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Learning, %s"), Row.What), LDProgression::LearnGate(*Row.Context), Row.Build);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Installing, %s"), Row.What), LDProgression::InstallGate(*Row.Context), Row.Points);
        for (const EKind Kind : {EKind::SetDelivery, EKind::SetNonAttack, EKind::SkipCards, EKind::RerollCards})
        {
            bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Build kind %d, %s"), int32(Kind), Row.What),
                LDProgression::CommandGate(Kind, *Row.Context), Row.Build);
        }
        for (const EKind Kind : {EKind::AllocatePoints, EKind::PickCard, EKind::InstallCard, EKind::UninstallCard})
        {
            bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Live build kind %d, %s"), int32(Kind), Row.What),
                LDProgression::CommandGate(Kind, *Row.Context), Row.Points);
        }
    }
    // The rest shop and the respec keep the rest build window (#222: "NPC 服务仍受原有阶段、位置与费用约束").
    for (const EKind Kind : {EKind::ShopBuy, EKind::ShopRefresh, EKind::Respec})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d on the field"), int32(Kind)), LDProgression::CommandGate(Kind, Safe),
            ELDGrowthReason::NotRestWindow);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d in the return step"), int32(Kind)),
            LDProgression::CommandGate(Kind, RestLocked), ELDGrowthReason::BuildLocked);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d in the build window"), int32(Kind)),
            LDProgression::CommandGate(Kind, RestAlive), ELDGrowthReason::None);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d in a brawl's pick window"), int32(Kind)),
            LDProgression::CommandGate(Kind, Pick), ELDGrowthReason::NotRestWindow);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d in a brawl's fight"), int32(Kind)),
            LDProgression::CommandGate(Kind, Fight), ELDGrowthReason::BrawlFight);
    }
    // The fixed actives' commands are refused as retired wherever the build is open.
    for (const EKind Kind : {EKind::ActiveChoice, EKind::LearnBlueprint, EKind::ReplaceActive, EKind::ForgetActive, EKind::SkipActiveOffer,
        EKind::RankUpSkill, EKind::SellBlueprint})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Retired kind %d on the field"), int32(Kind)), LDProgression::CommandGate(Kind, Safe),
            ELDGrowthReason::CommandRetired);
    }
    bGood &= GrowthTestReason(Test, TEXT("No command kind"), LDProgression::CommandGate(EKind::None, Safe), ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(Test, TEXT("An unknown command kind is refused, not mapped to a neighbour"),
        LDProgression::CommandGate(static_cast<EKind>(4), Safe), ELDGrowthReason::InvalidRequest);

    const FLDGrowthBuild Empty = GrowthTestBuild(Content, 1);
    FLDGrowthBuild Out;
    const auto Refused = [&](const TCHAR* What, ELDGrowthReason Actual, ELDGrowthReason Expected, const FLDGrowthBuild& From) -> bool
    {
        const bool bReason = GrowthTestReason(Test, What, Actual, Expected);
        const bool bUnchanged = Test.TestTrue(FString::Printf(TEXT("%s changes nothing"), What), Out.Actives.Num() == From.Actives.Num()
            && Out.StatPoints == From.StatPoints && Out.Level == From.Level);
        return bReason && bUnchanged;
    };

    // ---- AllocatePoints: one atomic step within the unspent points ----
    const auto Allocate = [&](const FLDGrowthBuild& From, int64 XP, const TArray<uint8>& Counts, const LDProgression::FBuildContext& Context)
    {
        return LDProgression::ApplyAllocation(Content, From, XP, Counts, Context, Out);
    };
    bGood &= Test.TestTrue(TEXT("The three opening points are allocated across two stats in one step"),
        Allocate(Empty, 0, {1, 0, 2, 0, 0}, RestAlive) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({1, 0, 2, 0, 0}));
    const FLDGrowthBuild Spent = Out;
    bGood &= Refused(TEXT("One point more than the unspent ones"), Allocate(Empty, 0, {2, 0, 2, 0, 0}, Safe),
        ELDGrowthReason::NotEnoughPoints, Empty);
    bGood &= Refused(TEXT("Any point once none is left"), Allocate(Spent, 0, {0, 0, 0, 0, 1}, Safe), ELDGrowthReason::NotEnoughPoints, Spent);
    bGood &= Refused(TEXT("An allocation of no point"), Allocate(Empty, 0, {0, 0, 0, 0, 0}, Safe), ELDGrowthReason::InvalidRequest, Empty);
    bGood &= Refused(TEXT("An allocation without a count per stat"), Allocate(Empty, 0, {1, 0, 0, 0}, Safe), ELDGrowthReason::InvalidRequest,
        Empty);
    bGood &= Test.TestTrue(TEXT("Allocating in the return step (#222)"),
        Allocate(Empty, 0, {1, 0, 0, 0, 0}, RestLocked) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({1, 0, 0, 0, 0}));
    bGood &= Refused(TEXT("Allocating after the match closed"), Allocate(Empty, 0, {1, 0, 0, 0, 0}, Closed), ELDGrowthReason::PhaseClosed,
        Empty);
    bGood &= Test.TestTrue(TEXT("A dead contender allocates during the death wait"),
        Allocate(Empty, 0, {0, 0, 0, 3, 0}, Dead) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({0, 0, 0, 3, 0}));
    const FLDGrowthBuild Top = GrowthTestBuild(Content, 16, {}, {40, 0, 0, 0, 8});
    bGood &= Test.TestTrue(TEXT("The XP grant past level 16 is allocated like any other point"),
        Allocate(Top, 13500, {0, 2, 0, 0, 0}, Safe) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({40, 2, 0, 0, 8}));
    bGood &= Refused(TEXT("Points not yet granted past level 16"), Allocate(Top, 10499, {0, 1, 0, 0, 0}, Safe),
        ELDGrowthReason::NotEnoughPoints, Top);
    bGood &= Refused(TEXT("An allocation on a build that spent more than it earned"),
        Allocate(GrowthTestBuild(Content, 1, {}, {4, 0, 0, 0, 0}), 0, {0, 1, 0, 0, 0}, Safe), ELDGrowthReason::AuthorityFault,
        GrowthTestBuild(Content, 1, {}, {4, 0, 0, 0, 0}));
    return bGood;
}

// ---- Skill growth: G(L) on an active's fixed amounts, never on ratios, momentum or durations ----
bool GrowthTestRunSkillGrowth(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const int64 Step = Content.Parameters.SkillGrowthPerLevelBp;
    bool bGood = Test.TestTrue(TEXT("The approved growth step is 15% per level"), Step == 1500);
    bGood &= Test.TestTrue(TEXT("G(1)=1.0, G(5)=1.6, G(10)=2.35, G(16)=3.25; no level 0"),
        LDSkillGrowth::FactorBp(Step, 1) == 10000
        && LDSkillGrowth::FactorBp(Step, 5) == 16000
        && LDSkillGrowth::FactorBp(Step, 10) == 23500
        && LDSkillGrowth::FactorBp(Step, 16) == 32500
        && LDSkillGrowth::FactorBp(Step, 0) == 0);
    int64 Grown = 0;
    bGood &= Test.TestTrue(TEXT("A grown amount floors to P2"), LDSkillGrowth::GrowP2(6001, 16000, Grown) && Grown == 9601);
    bGood &= Test.TestFalse(TEXT("Overflow is refused"), LDSkillGrowth::GrowP2(MAX_int64 / 2, 23500, Grown));

    FLDDemoEffectDefinition Damage;
    Damage.Opcode = uint8(ELDDemoEffectOp::Damage);
    Damage.BaseP2 = 6000; Damage.ADRatioBp = 5000; Damage.DurationMs = 1000; Damage.RatioBp = 2500;
    FLDDemoEffectDefinition Grant;
    Grant.Opcode = uint8(ELDDemoEffectOp::MomentumGain);
    Grant.BaseP2 = 1200;
    Grant.LimitP2 = 1200;
    FLDDemoAbilityValues Authored;
    Authored.MomentumCostP2 = 6000; Authored.CooldownMs = 12000;
    Authored.Effects = {Damage, Grant};
    FLDDemoAbilityValues At5;
    if (!Test.TestTrue(TEXT("A value set grows at level 5"), LDSkillGrowth::GrowValues(Authored, Step, 5, At5)))
    {
        return false;
    }
    bGood &= Test.TestTrue(TEXT("The base amount grows 1.6x; coefficients, ratios and durations do not"),
        At5.Effects[0].BaseP2 == 9600 && At5.Effects[0].ADRatioBp == 5000 && At5.Effects[0].DurationMs == 1000 && At5.Effects[0].RatioBp == 2500);
    bGood &= Test.TestEqual(TEXT("A momentum grant does not grow"), At5.Effects[1].BaseP2, int64(1200));
    bGood &= Test.TestTrue(TEXT("Momentum cost and cooldown never grow"), At5.MomentumCostP2 == 6000 && At5.CooldownMs == 12000);
    FLDDemoAbilityValues Level0;
    bGood &= Test.TestFalse(TEXT("Level 0 is no level"), LDSkillGrowth::GrowValues(Authored, Step, 0, Level0));

    // Compare the entire delivery catalog against independent linear steps, including the P2 floor.
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        for (int32 Level = 1; Level <= Content.Progression.MaxLevel; ++Level)
        {
            const FLDDemoAbilityValues* Served = Catalog->FindValues(Ability, uint8(Level));
            bool bSame = Served && Served->Effects.Num() == Ability.Values.Effects.Num()
                && Served->MomentumCostP2 == Ability.Values.MomentumCostP2 && Served->CooldownMs == Ability.Values.CooldownMs;
            for (int32 Index = 0; bSame && Index < Ability.Values.Effects.Num(); ++Index)
            {
                const auto& Row = Ability.Values.Effects[Index];
                const auto& Actual = Served->Effects[Index];
                const int64 Rate = Row.GetOp() == ELDDemoEffectOp::Damage ? 2050 : 900;
                bSame = Actual.BaseP2 == Row.BaseP2 * (10000 + Rate * (Level - 1)) / 10000
                    && Actual.APRatioBp == Row.APRatioBp && Actual.ADRatioBp == Row.ADRatioBp;
            }
            if (!bSame)
            {
                bGood &= Test.TestTrue(FString::Printf(TEXT("%s at level %d is served grown"), *Ability.Id, Level), false);
            }
        }
        bGood &= Test.TestNull(Ability.Id + TEXT(" has no level 0 values"), Catalog->FindValues(Ability, 0));
        bGood &= Test.TestNull(Ability.Id + TEXT(" has no values past the top level"),
            Catalog->FindValues(Ability, uint8(Content.Progression.MaxLevel + 1)));
    }
    FLDDemoAbilityDefinition Stranger;
    Stranger.Values = Authored;
    bGood &= Test.TestNull(TEXT("An ability outside the snapshot is refused"), Catalog->FindValues(Stranger, 1));
    return bGood;
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthWireTest, "Lockdown.Rules.DemoGrowthWire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthWireTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunWire(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthRequestsTest, "Lockdown.Rules.DemoGrowthRequests",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthRequestsTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunRequests(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthProgressionTest, "Lockdown.Rules.DemoGrowthProgression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthProgressionTest::RunTest(const FString& Parameters)
{
    const bool bProgression = GrowthTestRunProgression(*this);
    const bool bFixture = GrowthTestRunDevFixture(*this);
    return bProgression && bFixture;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthPrivacySchemaTest, "Lockdown.Rules.DemoGrowthPrivacySchema",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthPrivacySchemaTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunPrivacy(*this);
}

// #198: the legality matrix (rest window, rest steps with builds locked, field alive inside or past the safe window, dead,
// closed) and the atomic build changes behind AllocatePoints.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthBuildRulesTest, "Lockdown.Rules.DemoGrowthBuildRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthBuildRulesTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunBuildRules(*this);
}

// #198: an active's fixed amounts grow with its owner's level, G(L) = 1 + 0.15 x min(L-1, 9) + 0.075 x max(L-10, 0).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthSkillGrowthTest, "Lockdown.Rules.DemoGrowthSkillGrowth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthSkillGrowthTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunSkillGrowth(*this);
}

// DEV test commands (#78): shape, the fixture gate, admission through the growth request stream, the Transactions commit
// of XP grants through the reward composite, stale match/life and Left refusals, replay without a second commit, cooldown
// reset on the persistent tracks, the #198 build ops and the pure refill/reset parts; then the map-event reward identity
// (D26) and a reward to a contender who left after the locked fact, on the same growth domain.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoDevTestCommandsTest, "Lockdown.Rules.DemoDevTestCommands",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoDevTestCommandsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(*this, Catalog))
    {
        return false;
    }
    const FLDDemoProgressionDefinition& Progression = Catalog->Get().Progression;
    if (!TestTrue(TEXT("The catalog has a level-2 threshold that two positive grants can stay below"),
        Progression.XPThresholds.Num() >= 2 && Progression.XPThresholds[1] > 2))
    {
        return false;
    }
    // Two DEV grants that together stay one XP below level 2: request 1, then request 2 up to SubLevelXP.
    const int64 SubLevelXP = Progression.XPThresholds[1] - 1;
    const int64 FirstGrantXP = SubLevelXP / 2;

    {
        FLDProgressionState State;
        FLDGrowthBuild Initial = LDProgression::StartBuild(Catalog->Get());
        const FLDResearchBuild Recipe = LDResearch::Capture(Initial, State);
        FLDGrowthBuild Compiled;
        FString Error;
        TestTrue(TEXT("A captured opening build compiles without authority mutation"),
            LDResearch::Shape(Recipe) && LDResearch::Compile(Catalog->Get(), Recipe, 40, Compiled, Error) == ELDGrowthReason::None);
        FLDGrowthBuild DependencyBuild = Initial;
        DependencyBuild.Actives[0].Id = TEXT("craft_q_ground");
        uint16 Dependent = 0, Provider = 0;
        const auto& Content = Catalog->Get();
        const LDProgression::FBuildContext Context{LDProgression::EMatchStage::Rest, ELDLifePhase::Alive};
        const FLDCardTarget Target{ELDCardTargetKind::Skill, DependencyBuild.Actives[0].Id, ELDDemoElement::None};
        if (!TestTrue(TEXT("Receive the dependent before its provider"),
            LDProgression::ReceiveCard(Content, DependencyBuild, TEXT("build_double_stall"), 0, Dependent) == ELDGrowthReason::None
            && LDProgression::ReceiveCard(Content, DependencyBuild, TEXT("build_gravity"), 0, Provider) == ELDGrowthReason::None))
        { return false; }
        FLDGrowthBuild Installed;
        if (!TestTrue(TEXT("The provider and then the dependent form a legal build"),
            LDProgression::ApplyInstallCard(Content, DependencyBuild, Provider, Target, Context, Installed) == ELDGrowthReason::None))
        { return false; }
        DependencyBuild = MoveTemp(Installed);
        if (!TestTrue(TEXT("Install the previously acquired dependent"),
            LDProgression::ApplyInstallCard(Content, DependencyBuild, Dependent, Target, Context, Installed) == ELDGrowthReason::None))
        { return false; }
        const auto DependencyRecipe = LDResearch::Capture(Installed, State);
        TestTrue(TEXT("A captured legal build compiles despite reverse acquisition order"),
            LDResearch::Compile(Content, DependencyRecipe, 60, Compiled, Error) == ELDGrowthReason::None
            && LDResearch::SameBuild(DependencyRecipe, LDResearch::Capture(Compiled, State)));
        auto MissingProvider = DependencyRecipe;
        MissingProvider.Cards.RemoveAt(1);
        const uint16 BeforeMissing = Compiled.NextCardSerial;
        TestTrue(TEXT("An unresolved dependency is refused without replacing the output"),
            LDResearch::Compile(Content, MissingProvider, 70, Compiled, Error) != ELDGrowthReason::None
            && Compiled.NextCardSerial == BeforeMissing);
        auto Bad = Recipe;
        Bad.Actives[0].DefinitionId = TEXT("unknown_delivery");
        const uint16 Before = Compiled.NextCardSerial;
        TestTrue(TEXT("Unknown deliveries refuse without replacing the output"),
            LDResearch::Compile(Catalog->Get(), Bad, 50, Compiled, Error) != ELDGrowthReason::None && Compiled.NextCardSerial == Before);
        Bad = Recipe; Bad.Points[0] = 100;
        TestTrue(TEXT("Research still enforces the points budget"),
            LDResearch::Compile(Catalog->Get(), Bad, 50, Compiled, Error) == ELDGrowthReason::NotEnoughPoints);
        Bad = Recipe; Bad.XP = Progression.XPThresholds[1];
        TestTrue(TEXT("Mismatched level and XP are refused"), LDResearch::Compile(Catalog->Get(), Bad, 50, Compiled, Error) == ELDGrowthReason::NumericDomain);
        Bad = Recipe;
        for (int32 I = 0; I <= LDResearch::MaxCards; ++I) { Bad.Cards.AddDefaulted(); }
        TestFalse(TEXT("Recipes are transport bounded"), LDResearch::Shape(Bad));
        FLDDevTestCommand Apply; Apply.RequestId = 1; Apply.Op = ELDDevTestOp::ApplyResearchBuild; Apply.ResearchBuild = Recipe;
        TestTrue(TEXT("Research commands admit a typed recipe"), LDDevTest::ValidateShape(Apply) == ELDGrowthReason::None);
        const FGuid Human(1, 0, 0, 1), FirstAI(1, 0, 0, 2), SecondAI(1, 0, 0, 3);
        FLDLobbyView Lobby;
        auto& HumanMember = Lobby.Members.AddDefaulted_GetRef(); HumanMember.ContenderId = Human;
        auto& FirstMember = Lobby.Members.AddDefaulted_GetRef(); FirstMember.ContenderId = FirstAI; FirstMember.Kind = ELDContenderKind::OpponentAI;
        auto& SecondMember = Lobby.Members.AddDefaulted_GetRef(); SecondMember.ContenderId = SecondAI; SecondMember.Kind = ELDContenderKind::OpponentAI;
        Apply.ResearchTarget = FirstAI;
        auto OtherTarget = Apply; OtherTarget.ResearchTarget = SecondAI;
        TestFalse(TEXT("Request identity includes the selected AI"), Apply.SameTerms(OtherTarget));
        Lobby.Members.RemoveAt(0);
        TestTrue(TEXT("Removing a human cannot retarget an AI command"),
            LDDevTest::IsResearchAI(Lobby, Apply.ResearchTarget) && Lobby.Members[0].ContenderId == FirstAI);
        Lobby.Members.RemoveAt(0);
        TestFalse(TEXT("A departed AI cannot silently resolve to the next roster member"), LDDevTest::IsResearchAI(Lobby, Apply.ResearchTarget));
        TestFalse(TEXT("A human or empty identity is not an AI"), LDDevTest::IsResearchAI(Lobby, Human) || LDDevTest::IsResearchAI(Lobby, FGuid()));
        Apply.ResearchTarget = FGuid();
        auto Changed = Apply; Changed.ResearchBuild.Points[0]++;
        TestFalse(TEXT("Request replay compares the full recipe"), Apply.SameTerms(Changed));
        Changed = Apply; Changed.Op = ELDDevTestOp::RefillResources;
        TestTrue(TEXT("Other commands cannot smuggle a recipe"), LDDevTest::ValidateShape(Changed) == ELDGrowthReason::InvalidRequest);
        TestFalse(TEXT("Packaged practice never admits research writes"), LDDevTest::IsPracticeOp(Apply.Op));
        auto SpentRecipe = Recipe;
        SpentRecipe.ExtraPoints = 20; SpentRecipe.ShopSpentPoints = 5;
        TestTrue(TEXT("Research preserves permanently spent shop points"),
            LDResearch::Compile(Catalog->Get(), SpentRecipe, 50, Compiled, Error) == ELDGrowthReason::None
            && Compiled.ShopSpentPoints == 5 && Compiled.AwardedPoints == 20);
        FString Json;
        const FVector Bookmark(125, -250, 300);
        TestTrue(TEXT("A preset encodes a recipe and bookmark"), LDResearch::EncodePreset(TEXT("catalog"), TEXT("map"), SpentRecipe, Bookmark, Json, Error));
        FLDResearchBuild Loaded; FVector Position;
        TestTrue(TEXT("Preset roundtrip preserves the complete recipe and bookmark"),
            LDResearch::DecodePreset(TEXT("catalog"), TEXT("map"), Json, Loaded, Position, Error)
            && LDResearch::SameBuild(Loaded, SpentRecipe) && Position == Bookmark);
        for (const auto& Refusal : TArray<TPair<FString,FString>>{{TEXT("changed_catalog"),TEXT("map")},{TEXT("catalog"),TEXT("changed_map")}})
        {
            TestFalse(TEXT("A different catalog or map cannot load a preset"),
                LDResearch::DecodePreset(Refusal.Key, Refusal.Value, Json, Loaded, Position, Error));
            TestTrue(TEXT("A refused preset changes no output"), LDResearch::SameBuild(Loaded, SpentRecipe) && Position == Bookmark);
        }
        TestFalse(TEXT("Corrupt JSON is refused without replacing the draft"),
            LDResearch::DecodePreset(TEXT("catalog"), TEXT("map"), TEXT("{"), Loaded, Position, Error));
        TestTrue(TEXT("Corrupt JSON preserves both outputs"), LDResearch::SameBuild(Loaded, SpentRecipe) && Position == Bookmark);
        auto PickRecipe = SpentRecipe;
        auto& Picked = PickRecipe.Cards.AddDefaulted_GetRef();
        Picked.DefinitionId = FName(*Catalog->Get().Cards[0].Id);
        Picked.Target.Kind = ELDCardTargetKind::Body;
        Picked.Target.Active = PickRecipe.Actives[0].DefinitionId;
        TestTrue(TEXT("Body-card skill choices survive preset storage"),
            LDResearch::EncodePreset(TEXT("catalog"), TEXT("map"), PickRecipe, Bookmark, Json, Error)
            && LDResearch::DecodePreset(TEXT("catalog"), TEXT("map"), Json, Loaded, Position, Error)
            && LDResearch::SameBuild(Loaded, PickRecipe));
    }

    // ---- Shape ----
    const auto Command = [](uint32 Generation, uint32 Life, uint64 RequestId, ELDDevTestOp Op, int64 Amount)
    {
        FLDDevTestCommand Out;
        Out.Generation = Generation;
        Out.Life = Life;
        Out.RequestId = RequestId;
        Out.Op = Op;
        Out.Amount = Amount;
        return Out;
    };
    const auto Named = [&Command](uint32 Generation, uint64 RequestId, ELDDevTestOp Op, const TCHAR* Id, int64 Amount = 0, uint8 Slot = 0)
    {
        FLDDevTestCommand Out = Command(Generation, 1, RequestId, Op, Amount);
        FLDDefinitionWire::Encode(FName(Id), Out.Definition);
        Out.Slot = Slot;
        return Out;
    };
    for (int64 Enabled : {int64(0), int64(1)})
    {
        GrowthTestReason(*this, TEXT("Peaceful mode accepts an explicit on/off state"),
            LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetPeaceful, Enabled)), ELDGrowthReason::None);
    }
    GrowthTestReason(*this, TEXT("Peaceful mode rejects values outside the boolean domain"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetPeaceful, 2)), ELDGrowthReason::NumericDomain);
    for (uint16 Raw = 0; Raw <= MAX_uint8; ++Raw)
    {
        const ELDDevTestOp Op = static_cast<ELDDevTestOp>(Raw);
        const bool bExpected = Op == ELDDevTestOp::GrantTestPoints || Op == ELDDevTestOp::GrantCard
            || Op == ELDDevTestOp::SetNoCooldown || Op == ELDDevTestOp::SetDummyInfiniteHealth || Op == ELDDevTestOp::SetSkill
            || Op == ELDDevTestOp::InstallCard || Op == ELDDevTestOp::ClearCards;
        TestEqual(FString::Printf(TEXT("Packaged practice permission for opcode %u"), uint32(Raw)), LDDevTest::IsPracticeOp(Op), bExpected);
    }
    TestTrue(TEXT("Only the room host can change practice dummy health"), LDDevTest::IsMatchWide(ELDDevTestOp::SetDummyInfiniteHealth));
    TestTrue(TEXT("Skipping preparation is host-only; teleport and peaceful mode are owner-only"),
        LDDevTest::IsMatchWide(ELDDevTestOp::SkipPreparation) && !LDDevTest::IsMatchWide(ELDDevTestOp::SetPeaceful)
        && !LDDevTest::IsMatchWide(ELDDevTestOp::TeleportToCamera));
    for (const auto Op : {ELDDevTestOp::SetInvulnerable, ELDDevTestOp::SetCountdownPaused, ELDDevTestOp::SetNoCooldown})
    {
        for (int64 Enabled : {int64(0), int64(1)})
        { GrowthTestReason(*this, TEXT("Run-map controls accept explicit on/off state"), LDDevTest::ValidateShape(Command(1, 1, 1, Op, Enabled)), ELDGrowthReason::None); }
        GrowthTestReason(*this, TEXT("Run-map controls refuse non-boolean amounts"), LDDevTest::ValidateShape(Command(1, 1, 1, Op, 2)), ELDGrowthReason::NumericDomain);
    }
    TestTrue(TEXT("Countdown is host-only while health protection is owner-only"),
        LDDevTest::IsMatchWide(ELDDevTestOp::SetCountdownPaused) && !LDDevTest::IsMatchWide(ELDDevTestOp::SetInvulnerable));
    TestFalse(TEXT("Unlimited skills affects only the requesting player"), LDDevTest::IsMatchWide(ELDDevTestOp::SetNoCooldown));
    auto CameraCommand = Command(1, 1, 1, ELDDevTestOp::TeleportToCamera, 0);
    CameraCommand.CameraPosition = FVector(100, 200, 300);
    GrowthTestReason(*this, TEXT("A bounded camera position is accepted"), LDDevTest::ValidateShape(CameraCommand), ELDGrowthReason::None);
    auto DifferentCamera = CameraCommand;
    DifferentCamera.CameraPosition.X += 1;
    TestFalse(TEXT("The request replay identity includes camera position"), CameraCommand.SameTerms(DifferentCamera));
    CameraCommand.Op = ELDDevTestOp::SkipPreparation;
    GrowthTestReason(*this, TEXT("Other commands cannot smuggle a camera position"), LDDevTest::ValidateShape(CameraCommand), ELDGrowthReason::InvalidRequest);
    CameraCommand.Op = ELDDevTestOp::TeleportToCamera;
    CameraCommand.CameraPosition.X = std::numeric_limits<double>::infinity();
    GrowthTestReason(*this, TEXT("Nonfinite teleport destinations are refused"), LDDevTest::ValidateShape(CameraCommand), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A positive XP grant is a valid shape"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantExperience, 5)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("Request id 0 is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 0, ELDDevTestOp::GrantExperience, 5)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("An unknown op is refused, not mapped to a neighbour"),
        LDDevTest::ValidateShape(Command(1, 1, 1, static_cast<ELDDevTestOp>(99), 0)), ELDGrowthReason::InvalidRequest);
    // #144 retired GrantGold (2), BuyItem (6) and SellItem (7), #198 LearnOption (5); their numbers are unknown ops, never reused.
    for (const uint8 Retired : {uint8(2), uint8(5), uint8(6), uint8(7)})
    {
        GrowthTestReason(*this, FString::Printf(TEXT("Retired op %u is refused as unknown"), uint32(Retired)),
            LDDevTest::ValidateShape(Command(1, 1, 1, static_cast<ELDDevTestOp>(Retired), 5)), ELDGrowthReason::InvalidRequest);
        TestFalse(FString::Printf(TEXT("Retired op %u is no known op"), uint32(Retired)), LDDevTest::IsKnownOp(static_cast<ELDDevTestOp>(Retired)));
    }
    // Free build and body controls (#ops 33..41): their amount, slot and definition domains.
    GrowthTestReason(*this, TEXT("SetSkill names a delivery and a Q/W/E slot"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::SetSkill, TEXT("skill_a"), 0, 2)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("SetSkill refuses a slot past E"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::SetSkill, TEXT("skill_a"), 0, 3)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("SetSkill needs a definition"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetSkill, 0)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("InstallCard reaches the body with an element"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::InstallCard, TEXT("card_a"), int64(ELDDemoElement::Rot), 4)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("InstallCard refuses a place past the body"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::InstallCard, TEXT("card_a"), 0, 5)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("GrantTestPoints spends with a negative amount"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantTestPoints, -3)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("GrantTestPoints refuses zero"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantTestPoints, 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("SetSkill sets 非攻击 with amount 2"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::SetSkill, TEXT("skill_a"), 2, 0)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("SetSkill refuses an unknown mode"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::SetSkill, TEXT("skill_a"), 3, 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("InstallCard carries the skill a body card picks"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::InstallCard, TEXT("card_a"), int64(ELDDemoElement::Fire) + 8 * 3, 4)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("InstallCard refuses a pick past E"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::InstallCard, TEXT("card_a"), 8 * 4, 4)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("InstallCard refuses an unknown element"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::InstallCard, TEXT("card_a"), int64(ELDDemoElement::Rot) + 1, 0)), ELDGrowthReason::NumericDomain);
    for (const int64 Count : {int64(0), int64(4)})
    {
        GrowthTestReason(*this, TEXT("UnlockSlots takes 1..3"),
            LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::UnlockSlots, Count)), ELDGrowthReason::NumericDomain);
    }
    for (const int64 Percent : {int64(0), int64(101)})
    {
        GrowthTestReason(*this, TEXT("SetHealthPercent takes 1..100"),
            LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetHealthPercent, Percent)), ELDGrowthReason::NumericDomain);
    }
    GrowthTestReason(*this, TEXT("SetHealthPercent accepts 1"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetHealthPercent, 1)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("ApplyElement refuses None"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::ApplyElement, 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("ApplyElement accepts rot"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::ApplyElement, int64(ELDCombatElement::Rot))), ELDGrowthReason::None);
    for (const auto Op : {ELDDevTestOp::ClearCards, ELDDevTestOp::KillSelf, ELDDevTestOp::Revive, ELDDevTestOp::ClearGroundStates})
    {
        GrowthTestReason(*this, TEXT("Plain controls take no amount"), LDDevTest::ValidateShape(Command(1, 1, 1, Op, 1)), ELDGrowthReason::NumericDomain);
        GrowthTestReason(*this, TEXT("Plain controls are a valid shape"), LDDevTest::ValidateShape(Command(1, 1, 1, Op, 0)), ELDGrowthReason::None);
    }
    TestTrue(TEXT("Clearing ground states is host-only; dying and reviving are owner-only"),
        LDDevTest::IsMatchWide(ELDDevTestOp::ClearGroundStates) && !LDDevTest::IsMatchWide(ELDDevTestOp::KillSelf)
        && !LDDevTest::IsMatchWide(ELDDevTestOp::Revive));
    GrowthTestReason(*this, TEXT("A zero grant is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantExperience, 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("A negative grant is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantExperience, -3)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("A refill with an amount is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::RefillResources, 1)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("A cooldown reset without an amount is a valid shape"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::ResetCooldowns, 0)), ELDGrowthReason::None);
    TestFalse(TEXT("Commands that differ only in amount have different terms"),
        Command(1, 1, 1, ELDDevTestOp::GrantExperience, 5).SameTerms(Command(1, 1, 1, ELDDevTestOp::GrantExperience, 6)));
    const auto Attribute = [&Command](uint64 RequestId, ELDDemoBonusStat Stat, int64 Amount, uint32 Generation = 1)
    {
        FLDDevTestCommand Out = Command(Generation, 1, RequestId, ELDDevTestOp::SetAttribute, Amount);
        Out.Stat = uint8(Stat);
        return Out;
    };
    GrowthTestReason(*this, TEXT("A DEV attribute term of 0 (removal) is a valid shape"),
        LDDevTest::ValidateShape(Attribute(1, ELDDemoBonusStat::CritChanceBonusRatio, 0)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("A negative DEV attribute term is refused"),
        LDDevTest::ValidateShape(Attribute(1, ELDDemoBonusStat::ADFlat, -1)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("The timed-only ADBonusRatio is no DEV attribute stat"),
        LDDevTest::ValidateShape(Attribute(1, ELDDemoBonusStat::ADBonusRatio, 100)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A stat outside the enum is refused"),
        LDDevTest::ValidateShape(Attribute(1, static_cast<ELDDemoBonusStat>(40), 100)), ELDGrowthReason::InvalidRequest);
    FLDDevTestCommand ClearNamed = Command(1, 1, 1, ELDDevTestOp::ClearAttributes, 0);
    ClearNamed.Stat = uint8(ELDDemoBonusStat::APFlat);
    GrowthTestReason(*this, TEXT("Only SetAttribute names a stat"), LDDevTest::ValidateShape(ClearNamed), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A clear with an amount is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::ClearAttributes, 5)), ELDGrowthReason::NumericDomain);
    TestFalse(TEXT("Commands that differ only in stat have different terms"),
        Attribute(1, ELDDemoBonusStat::ADFlat, 5).SameTerms(Attribute(1, ELDDemoBonusStat::APFlat, 5)));
    // The fixed actives' DEV ops (13 blueprint, 14 learn, 24 skill point) are retired: unknown ops, never reused.
    for (const uint8 Retired : {uint8(13), uint8(14), uint8(24)})
    {
        GrowthTestReason(*this, FString::Printf(TEXT("Retired DEV op %u is refused"), uint32(Retired)),
            LDDevTest::ValidateShape(Named(1, 1, static_cast<ELDDevTestOp>(Retired), TEXT("craft_q_ground"))), ELDGrowthReason::InvalidRequest);
    }
    // #198 build ops: an allocation names a stat and a positive amount.
    GrowthTestReason(*this, TEXT("An allocation of a positive amount to a stat is a valid shape"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 2)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("An allocation of no point is refused"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("An allocation names a stat"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::AllocatePoints, 2)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("Momentum 0 is a valid shape"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetMomentum, 0)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("Negative momentum is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetMomentum, -1)), ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("The momentum op is owner-only"), !LDDevTest::IsMatchWide(ELDDevTestOp::SetMomentum));
    GrowthTestReason(*this, TEXT("Only the build ops name a definition"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::ResetCooldowns, TEXT("craft_q_ground"))), ELDGrowthReason::InvalidRequest);

    // ---- Pure combat parts ----
    FLDBodyCombatState::FResources Pool;
    Pool.HpP2 = 40;
    Pool.MaxHpP2 = 100;
    Pool.MomentumP2 = 0;
    Pool.ShieldP2 = 7;
    Pool.Revision = 3;
    TestTrue(TEXT("A refill reports a change"), ALDCombatDirector::DevRefillPool(Pool, 60));
    TestTrue(TEXT("A refill sets HP to its maximum and momentum to the given bar, keeps the shield and advances the revision once"),
        Pool.HpP2 == 100 && Pool.MomentumP2 == 60 && Pool.ShieldP2 == 7 && Pool.Revision == 4);
    TestFalse(TEXT("A full pool refills without a change or a revision"), ALDCombatDirector::DevRefillPool(Pool, 60) || Pool.Revision != 4);
    {
        FLDBodyCombatState::FResources Bar;
        Bar.MomentumP2 = 4000;
        Bar.Revision = 7;
        int64 Micro = 33;
        bool bChanged = true;
        TestTrue(TEXT("Momentum past the maximum is refused and nothing changes"),
            !ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 101, 10000, bChanged) && !bChanged
            && Bar.MomentumP2 == 4000 && Bar.Revision == 7 && Micro == 33);
        TestTrue(TEXT("Negative momentum is refused and nothing changes"),
            !ALDCombatDirector::DevSetMomentumPool(Bar, Micro, -1, 10000, bChanged) && !bChanged && Bar.MomentumP2 == 4000);
        TestTrue(TEXT("Momentum to the maximum advances the revision once and clears the remainder"),
            ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 100, 10000, bChanged) && bChanged
            && Bar.MomentumP2 == 10000 && Bar.Revision == 8 && Micro == 0);
        TestTrue(TEXT("Momentum to 0 is accepted"),
            ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 0, 10000, bChanged) && bChanged && Bar.MomentumP2 == 0 && Bar.Revision == 9);
        TestTrue(TEXT("The same momentum again changes nothing"),
            ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 0, 10000, bChanged) && !bChanged && Bar.Revision == 9);
    }
    TArray<FLDCombatTrack> Tracks;
    FLDCombatTrack& Cooling = Tracks.AddDefaulted_GetRef();
    Cooling.IssuedCooldownId = FGuid(0xD7, 0, 0, 1);
    Cooling.Kind = ELDCombatSourceKind::Learned;
    Cooling.ReadyAtMs = 9000;
    Cooling.LastDurationMs = 8000;
    FLDCombatTrack& Ready = Tracks.AddDefaulted_GetRef();
    Ready.IssuedCooldownId = FGuid(0xD7, 0, 0, 2);
    Ready.ReadyAtMs = 500;
    TestEqual(TEXT("Only the cooling track is reset"), ALDCombatDirector::ResetSkillTracks(Tracks, 1000), 1);
    TestTrue(TEXT("The reset track is ready now and keeps identity, kind and last duration"),
        Tracks[0].ReadyAtMs == 1000 && Tracks[0].IssuedCooldownId == FGuid(0xD7, 0, 0, 1)
        && Tracks[0].Kind == ELDCombatSourceKind::Learned && Tracks[0].LastDurationMs == 8000);
    TestEqual(TEXT("A track already ready keeps its earlier end"), Tracks[1].ReadyAtMs, int64(500));
    TArray<FLDDemoStatBonus> Layer;
    TestTrue(TEXT("A first DEV term is a change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::MoveSpeedBonusRatio, 500));
    TestTrue(TEXT("A second DEV term is a change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 2000));
    TestTrue(TEXT("Range travels as whole cm"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::AttackRangeCmFlat, 50));
    TestTrue(TEXT("DEV terms stay sorted by stat, range as a Cm rational with no Amount"),
        Layer.Num() == 3 && Layer[0].Stat == ELDDemoBonusStat::ADFlat && Layer[0].Amount == 2000
        && Layer[1].Stat == ELDDemoBonusStat::AttackRangeCmFlat && Layer[1].Amount == 0 && Layer[1].Cm.Numerator == 50
        && Layer[1].Cm.Denominator == 1 && Layer[2].Stat == ELDDemoBonusStat::MoveSpeedBonusRatio);
    TestFalse(TEXT("The same term again is no change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 2000));
    TestTrue(TEXT("A new amount replaces the stat's term"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 300)
        && Layer.Num() == 3 && Layer[0].Amount == 300);
    TestTrue(TEXT("Amount 0 removes only that stat's term"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 0)
        && Layer.Num() == 2 && Layer[0].Stat == ELDDemoBonusStat::AttackRangeCmFlat);
    TestFalse(TEXT("Removing an absent term is no change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::APFlat, 0));
    TestTrue(TEXT("A clear empties the layer"), ALDCombatDirector::DevApplyAttribute(Layer, true, ELDDemoBonusStat::ADFlat, 0) && Layer.IsEmpty());
    TestFalse(TEXT("Clearing an empty layer is no change"), ALDCombatDirector::DevApplyAttribute(Layer, true, ELDDemoBonusStat::ADFlat, 0));

    // ---- Pure projection: the DEV layer is its own additive row ----
    const auto DevTerm = [](ELDDemoBonusStat Stat, int64 Amount)
    {
        FLDDemoStatBonus Out;
        Out.Stat = Stat;
        if (Stat == ELDDemoBonusStat::AttackRangeCmFlat) { Out.Cm.Numerator = Amount; Out.Cm.Denominator = 1; }
        else { Out.Amount = Amount; }
        return Out;
    };
    const auto ProjectWith = [&Catalog](TArray<FLDDemoStatBonus> Dev, TArray<FLDStatPointsValue> Points = {})
    {
        FLDAttributeBuildValues Values(1, MoveTemp(Points));
        Values.DevBonuses = MoveTemp(Dev);
        return LDAttributeProjection::Project(Values, *Catalog);
    };
    const FLDAttributeProjectionResult Plain = ProjectWith({});
    const FLDAttributeProjectionResult WithDev = ProjectWith({DevTerm(ELDDemoBonusStat::ADFlat, 2000),
        DevTerm(ELDDemoBonusStat::AttackSpeedBonusRatio, 2500)});
    if (!TestTrue(TEXT("Level-1 projections with and without a DEV layer succeed"), Plain.IsSuccess() && WithDev.IsSuccess()))
    {
        return false;
    }
    const FLDAttributeProjection& PlainValue = Plain.Value.GetValue();
    const FLDAttributeProjection& DevValue = WithDev.Value.GetValue();
    const FLDAttributeContributions& DevAD = DevValue.Contributions[int32(ELDProjectedAttribute::AD)];
    TestTrue(TEXT("DEV AD +20 points adds exactly 2000 P2 and shows as the Dev row, not as a build source"),
        DevValue.Final.ADP2 == PlainValue.Final.ADP2 + 2000 && DevAD.Dev.Flat.Numerator == 20 && DevAD.Dev.Flat.Denominator == 1
        && DevAD.PermanentChoices.Flat.Numerator == 0);
    const FLDAttributeContributions& DevSpeed = DevValue.Contributions[int32(ELDProjectedAttribute::AttackSpeed)];
    TestTrue(TEXT("A DEV ratio is an additive ratio of the Dev row"),
        DevSpeed.Dev.AdditiveRatio.Numerator * 4 == DevSpeed.Dev.AdditiveRatio.Denominator
        && DevValue.Final.MaxHPP2 == PlainValue.Final.MaxHPP2);
    FLDTemporaryAttributeTerms Timed;
    FLDDemoStatBonus TimedAD;
    TimedAD.Stat = ELDDemoBonusStat::ADFlat;
    TimedAD.Amount = 100;
    Timed.Bonuses.Add(TimedAD);
    const FLDAttributeProjectionResult TimedDev = LDAttributeProjection::ApplyTemporary(DevValue, Timed, *Catalog);
    TestTrue(TEXT("Temporary terms stack on top of the DEV row"),
        TimedDev.IsSuccess() && TimedDev.Value->Final.ADP2 == DevValue.Final.ADP2 + 100);
    const auto ProjectionError = [this](const TCHAR* What, const FLDAttributeProjectionResult& Result, ELDAttributeProjectionError Expected)
    {
        TestEqual(What, int32(Result.Error.Code), int32(Expected));
    };
    ProjectionError(TEXT("A stat named twice in the DEV layer"),
        ProjectWith({DevTerm(ELDDemoBonusStat::ADFlat, 1), DevTerm(ELDDemoBonusStat::ADFlat, 2)}), ELDAttributeProjectionError::DuplicateSource);
    ProjectionError(TEXT("ADBonusRatio in the DEV layer"), ProjectWith({DevTerm(ELDDemoBonusStat::ADBonusRatio, 100)}),
        ELDAttributeProjectionError::InputDomain);
    ProjectionError(TEXT("A negative DEV term"), ProjectWith({DevTerm(ELDDemoBonusStat::APFlat, -100)}),
        ELDAttributeProjectionError::InputDomain);
    const FLDDemoContentParameters& Bounds = Catalog->Get().Parameters;
    ProjectionError(TEXT("A DEV term past the catalog maximum refuses rather than clamps"),
        ProjectWith({DevTerm(ELDDemoBonusStat::MaxHPFlat, Bounds.MaxHP.MaxP2)}), ELDAttributeProjectionError::OutOfBounds);

    // ---- Authority: isolated match with the growth domain ----
    const FGuid Tester(0xD7, 0, 0, 0x10);
    const FGuid Leaver(0xD7, 0, 0, 0x20);
    FString Error;
    FLDGrowthTestAuthority Auth;
    if (!Auth.Open(*this, TEXT("Isolated DEV test world"), 4, Catalog, {Tester, Leaver}, Error, Leaver)) { return false; }
    UWorld* World = Auth.Fixture.World;
    ALDGameMode* Mode = Auth.Mode;
    ALDCombatDirector* Driver = Auth.Driver;
    ALDGrowthDirector* Growth = Auth.Growth;
    ALDDevelopmentDirector* Development = Auth.Development;
    // The tester's persistent combat record: one learned track still cooling down, another one already ready.
    FLDCombatEntityRecord& CombatRecord = Driver->Records.Add(Tester);
    CombatRecord.Kind = ELDVictimKind::Contender;
    CombatRecord.Entity = Tester;
    CombatRecord.Build.Level = 1;
    CombatRecord.Projection = PlainValue;
    FLDCombatTrack& Learned = CombatRecord.Tracks.AddDefaulted_GetRef();
    Learned.IssuedCooldownId = FGuid(0xD7, 0, 1, 1);
    Learned.Kind = ELDCombatSourceKind::Learned;
    Learned.ReadyAtMs = 60000;
    FLDCombatTrack& Spent = CombatRecord.Tracks.AddDefaulted_GetRef();
    Spent.IssuedCooldownId = FGuid(0xD7, 0, 1, 2);
    Spent.Kind = ELDCombatSourceKind::Learned;
    Spent.ReadyAtMs = 0;
    World->Tick(LEVELTICK_TimeOnly, .1f);

    // One 100 ms tick of native time; every boundary below advances 1 ms inside it.
    int64 StepAtMs = 0;
    const auto RunPhase = [&](ELDCommitPhase Phase, TFunctionRef<bool(const FLDGameplayWritePermit&)> Execute)
    {
        StepAtMs += 1;
        Error.Reset();
        const ELDCommitReject Begin = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs);
        if (Begin != ELDCommitReject::None)
        {
            AddError(FString::Printf(TEXT("The boundary at %lld ms did not begin: reject %d"), StepAtMs, int32(Begin)));
            return false;
        }
        // Native motion of this fixture: every registered living body moved in the open step.
        const bool Ran = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit&)
            {
                for (auto& Pair : Mode->Lives) { Pair.Value.CompletedMotionStep = Mode->AuthorityStep.StepSerial; }
                return true;
            }, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, Phase, Execute, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        if (!Ran) { AddError(FString::Printf(TEXT("Boundary phase %u failed: %s"), uint32(Phase), *Error)); }
        return Ran;
    };
    const auto RunTransactions = [&]()
    {
        return RunPhase(ELDCommitPhase::Transactions,
            [&](const FLDGameplayWritePermit& Permit) { return Growth->ProcessTransactions(Permit, Error); });
    };
    const auto XP = [&](const FGuid& Id) { const FLDProgressionState* P = Development->FindProgression(Id); return P ? P->CumulativeXP : -1; };
    const auto Status = [&](const FString& What, const FLDDevTestResult& Result, ELDAdmissionStatus Expected, ELDGrowthReason Reason)
    {
        GrowthTestEnum(*this, What + TEXT(" (status)"), Result.Status, Expected);
        GrowthTestReason(*this, What + TEXT(" (reason)"), LDGrowthWire::Reason(Result.Reason), Reason);
    };
    const auto LastReceipt = [&](const FGuid& Id) -> const FLDDevTestReceipt*
    {
        const auto* Record = Growth->DevTests.Find(Id);
        return Record && !Record->Unpublished.IsEmpty() ? &Record->Unpublished.Last() : nullptr;
    };
    const uint32 Gen = Mode->MatchContext.Generation;

    // The gate: the rules run carries no -LDDevGrowthFixture switch, so the public entry admits nothing and says why.
    TestFalse(TEXT("The rules run carries no -LDDevGrowthFixture switch"), LDDevGrowthFixture::IsSwitchPresent());
    const FLDDevTestResult Gated = Growth->QueueDevTest(Tester, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP), true);
    Status(TEXT("Without the switch a DEV test command is refused"), Gated, ELDAdmissionStatus::AdmissionRejected,
        ELDGrowthReason::NotAuthority);
    TestTrue(TEXT("The refusal names the switch and no stream was opened"),
        Gated.Detail.Contains(TEXT("-LDDevGrowthFixture")) && !Growth->DevTests.Contains(Tester));

    // Admission behind the gate.
    Status(TEXT("A command of another match"),
        Growth->AdmitDevTest(Tester, Command(Gen + 1, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::OldMatch);
    Status(TEXT("A malformed command"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, 0)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NumericDomain);
    Status(TEXT("A caller that is not a contender"),
        Growth->AdmitDevTest(FGuid(0xD7, 0, 0, 0x99), Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotContender);
    Status(TEXT("A first request that skips id 1"),
        Growth->AdmitDevTest(Tester, Command(Gen, 1, 2, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::OutOfOrder);
    const FLDDevTestCommand FirstGrant = Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP);
    const FLDDevTestResult Accepted = Growth->AdmitDevTest(Tester, FirstGrant);
    Status(TEXT("Request 1 is accepted"), Accepted, ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    TestTrue(TEXT("The accepted request reserves its sequence"), Accepted.bSequenceReserved);
    Status(TEXT("The same request again"), Growth->AdmitDevTest(Tester, FirstGrant), ELDAdmissionStatus::AcceptedPending,
        ELDGrowthReason::None);
    Status(TEXT("Request 1 with other terms"),
        Growth->AdmitDevTest(Tester, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP + 1)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict);
    Status(TEXT("Request 2 while 1 is pending"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 2, ELDDevTestOp::GrantExperience, 5)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestInFlight);
    TestEqual(TEXT("Nothing is granted before the Transactions phase"), XP(Tester), int64(0));

    if (!RunTransactions()) { return false; }
    const FLDDevTestReceipt* Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The XP grant commits once with an applied receipt that names the grant"), Receipt && Receipt->Header.RequestId == 1
        && Receipt->Header.Outcome == ELDReceiptOutcome::Applied && Receipt->Op == ELDDevTestOp::GrantExperience
        && Receipt->Detail.Contains(FString::Printf(TEXT("xp +%lld"), FirstGrantXP)));
    TestEqual(TEXT("Cumulative XP holds the first grant"), XP(Tester), FirstGrantXP);
    const FLDDevTestResult Replay = Growth->AdmitDevTest(Tester, FirstGrant);
    Status(TEXT("A replay of the committed request"), Replay, ELDAdmissionStatus::Final, ELDGrowthReason::None);
    TestTrue(TEXT("The replay answers with the original receipt"), Replay.bHasReceipt && Replay.Receipt.Header.RequestId == 1
        && Replay.Receipt.Header.Outcome == ELDReceiptOutcome::Applied);
    if (!RunTransactions()) { return false; }
    TestEqual(TEXT("The replay commits nothing a second time"), XP(Tester), FirstGrantXP);

    // XP below the next level: cumulative XP only; the level and the build stay.
    Status(TEXT("Request 2: XP below the next level"),
        Growth->AdmitDevTest(Tester, Command(Gen, 1, 2, ELDDevTestOp::GrantExperience, SubLevelXP - FirstGrantXP)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The XP grant applies"), Receipt && Receipt->Header.RequestId == 2 && Receipt->Header.Outcome == ELDReceiptOutcome::Applied);
    TestEqual(TEXT("Cumulative XP holds both grants"), XP(Tester), SubLevelXP);
    TestTrue(TEXT("The level is unchanged below the threshold"),
        Development->FindBuild(Tester) && Development->FindBuild(Tester)->Level == 1);

    // A command of an earlier life never applies.
    Status(TEXT("Request 3 names life 0"), Growth->AdmitDevTest(Tester, Command(Gen, 0, 3, ELDDevTestOp::GrantExperience, 9)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The old-life command is rejected"), Receipt && Receipt->Header.RequestId == 3
        && Receipt->Header.Outcome == ELDReceiptOutcome::Rejected
        && LDGrowthWire::Reason(Receipt->Header.Reason) == ELDGrowthReason::OldLife);
    TestEqual(TEXT("The rejected command granted nothing"), XP(Tester), SubLevelXP);

    // Refill needs a living body: a contender that is not Alive is refused (the Alive path is the pure DevRefillPool above).
    Status(TEXT("Request 4: refill while unspawned"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 4, ELDDevTestOp::RefillResources, 0)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("A refill without a living phase is rejected as Dead"), Receipt && Receipt->Header.RequestId == 4
        && LDGrowthWire::Reason(Receipt->Header.Reason) == ELDGrowthReason::Dead);
    // Cooldown reset on the persistent record, at the commit boundary.
    Status(TEXT("Request 5: reset cooldowns"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 5, ELDDevTestOp::ResetCooldowns, 0)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The reset applies"), Receipt && Receipt->Header.RequestId == 5 && Receipt->Header.Outcome == ELDReceiptOutcome::Applied);
    const FLDCombatEntityRecord& AfterReset = Driver->Records.FindChecked(Tester);
    TestTrue(TEXT("The cooling learned track is ready at the commit boundary"),
        AfterReset.Tracks.Num() == 2 && AfterReset.Tracks[0].ReadyAtMs == StepAtMs
        && AfterReset.Tracks[0].IssuedCooldownId == FGuid(0xD7, 0, 1, 1));
    TestEqual(TEXT("A ready track keeps its earlier end"), AfterReset.Tracks[1].ReadyAtMs, int64(0));

    // A contender that left gets nothing from a DEV command.
    Status(TEXT("The leaver's request 1"), Growth->AdmitDevTest(Leaver, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    const int64 LeaverXP = XP(Leaver);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Leaver);
    TestTrue(TEXT("A command of a contender that left is rejected as LeftMatch"), Receipt
        && LDGrowthWire::Reason(Receipt->Header.Reason) == ELDGrowthReason::LeftMatch);
    TestEqual(TEXT("The leaver received no XP"), XP(Leaver), LeaverXP);

    const auto Commit = [&](const TCHAR* What, const FLDDevTestCommand& Sent, ELDGrowthReason Expected) -> const FLDDevTestReceipt*
    {
        Status(What, Growth->AdmitDevTest(Tester, Sent), ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
        if (!RunTransactions()) { return nullptr; }
        const FLDDevTestReceipt* Final = LastReceipt(Tester);
        if (TestTrue(FString(What) + TEXT(" finalizes"), Final && Final->Header.RequestId == Sent.RequestId))
        {
            GrowthTestReason(*this, FString(What) + TEXT(" (commit)"), LDGrowthWire::Reason(Final->Header.Reason), Expected);
            return Final;
        }
        return nullptr;
    };
    const FLDCombatEntityRecord& Fighter = Driver->Records.FindChecked(Tester);
    const auto GrowthBuild = [&]() -> const FLDGrowthBuild& { return *Development->FindBuild(Tester); };

    // ---- #198 build ops: like a build command they need a life, never the build safe window ----
    if (!Commit(TEXT("Request 6: points while unspawned"), Named(Gen, 6, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 1),
        ELDGrowthReason::LifePhaseChanged))
    { return false; }
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Dead;
    if (!Commit(TEXT("Request 7: points into a delivery row, no stat"), Named(Gen, 7, ELDDevTestOp::AllocatePoints, TEXT("craft_q_ground"), 1),
        ELDGrowthReason::InvalidOption))
    { return false; }
    // The retired DEV learn, blueprint and skill point ops are refused at admission and finalize nothing.
    for (const uint8 Retired : {uint8(13), uint8(14), uint8(24)})
    {
        Status(FString::Printf(TEXT("The retired DEV op %u"), uint32(Retired)),
            Growth->AdmitDevTest(Tester, Named(Gen, 8, static_cast<ELDDevTestOp>(Retired), TEXT("craft_q_ground"))),
            ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::InvalidRequest);
    }

    // ---- DEV attribute layer: Combat's installed build, without a growth build revision ----
    const FLDExpectedBuildVersions InstalledBefore = Fighter.Installed;
    const uint64 GrowthRevisionBefore = GrowthBuild().Revision;
    const FLDDevTestReceipt* AttrReceipt = Commit(TEXT("Request 8: DEV AD +20 while dead"),
        Attribute(8, ELDDemoBonusStat::ADFlat, 2000, Gen), ELDGrowthReason::None);
    if (!AttrReceipt) { return false; }
    TestTrue(TEXT("The receipt names the stat and amount"), AttrReceipt->Stat == uint8(ELDDemoBonusStat::ADFlat) && AttrReceipt->Amount == 2000);
    TestTrue(TEXT("The persistent build holds the DEV term and its projection shows it as the Dev row"),
        Fighter.Build.DevBonuses.Num() == 1 && Fighter.Build.DevBonuses[0].Amount == 2000
        && Fighter.Projection.Final.ADP2 == PlainValue.Final.ADP2 + 2000
        && Fighter.Projection.Contributions[int32(ELDProjectedAttribute::AD)].Dev.Flat.Numerator == 20);
    TestTrue(TEXT("Neither Combat's installed build revision nor the growth build revision moves"),
        Fighter.Installed.BuildRevision == InstalledBefore.BuildRevision && GrowthBuild().Revision == GrowthRevisionBefore);
    const FLDDevTestReceipt* TooMuch = Commit(TEXT("Request 9: DEV max HP past the catalog maximum"),
        Attribute(9, ELDDemoBonusStat::MaxHPFlat, Bounds.MaxHP.MaxP2, Gen), ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("The refusal explains the bound and the layer is unchanged"), TooMuch && TooMuch->Detail.Contains(TEXT("MaxHP"))
        && Fighter.Build.DevBonuses.Num() == 1 && Fighter.Projection.Final.MaxHPP2 == PlainValue.Final.MaxHPP2);
    FLDCombatCaller GrowthCaller;
    GrowthCaller.Match = Mode->GetMatchContext();
    GrowthCaller.Kind = ELDVictimKind::Contender;
    GrowthCaller.EntityId = Tester;
    FLDBuildProjectionInput Smuggled = Fighter.Build;
    Smuggled.ResultBuildRevision = Fighter.Installed.BuildRevision + 1;
    TestEqual(TEXT("A Growth build change that names a DEV layer"),
        int32(Driver->PrepareBuildChange(GrowthCaller, Smuggled, Fighter.Installed).Error), int32(ELDCombatPrepareError::InvalidInput));

    // Points: a DEV allocation spends unspent points on one stat and reaches Combat with the DEV term kept on top.
    const FLDDevTestReceipt* Allocated = Commit(TEXT("Request 10: two points into stat_strength while dead"),
        Named(Gen, 10, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 2), ELDGrowthReason::None);
    if (!Allocated) { return false; }
    const FLDAttributeProjectionResult StrengthOnly = ProjectWith({}, {FLDStatPointsValue(TEXT("stat_strength"), 2)});
    TestTrue(TEXT("The build holds the two points and Combat installed it with the DEV term on top"),
        GrowthBuild().StatPoints == TArray<int32>({0, 0, 2, 0, 0}) && Fighter.Installed.BuildRevision == GrowthBuild().Revision
        && StrengthOnly.IsSuccess() && Fighter.Projection.Final.ADP2 == StrengthOnly.Value->Final.ADP2 + 2000
        && Fighter.Build.DevBonuses.Num() == 1);
    const FLDDevTestReceipt* Overdrawn = Commit(TEXT("Request 11: two more points with one left"),
        Named(Gen, 11, ELDDevTestOp::AllocatePoints, TEXT("stat_physique"), 2), ELDGrowthReason::NotEnoughPoints);
    TestTrue(TEXT("The refusal names the unspent points and nothing changed"), Overdrawn && Overdrawn->Detail.Contains(TEXT("1 unspent"))
        && GrowthBuild().StatPoints == TArray<int32>({0, 0, 2, 0, 0}));
    if (!Commit(TEXT("Request 12: points into an id that is no stat"), Named(Gen, 12, ELDDevTestOp::AllocatePoints, TEXT("craft_q_ground"), 1),
        ELDGrowthReason::InvalidOption))
    { return false; }

    // Refused allocations change nothing: Q keeps its default delivery in growth and in Combat.
    const uint64 RevisionBeforeRetired = GrowthBuild().Revision;
    for (const uint64 Request : {uint64(13), uint64(14), uint64(15), uint64(16), uint64(17)})
    {
        if (!Commit(*FString::Printf(TEXT("Request %llu: points into a delivery row"), Request),
            Named(Gen, Request, ELDDevTestOp::AllocatePoints, TEXT("craft_w_ground"), 1), ELDGrowthReason::InvalidOption))
        { return false; }
    }
    TestTrue(TEXT("Q holds its default delivery in growth and Combat, and no refused command moved the build"),
        GrowthBuild().Revision == RevisionBeforeRetired && GrowthBuild().Actives.Num() == 1
        && GrowthBuild().Actives[0].Id == FName(TEXT("craft_q_targeted")) && Fighter.Build.Actives.Num() == 1
        && Fighter.Build.Actives[0].AbilityId == FName(TEXT("craft_q_targeted")) && Fighter.Build.Actives[0].Entry == ELDCombatEntry::Q);
    // The build safe window binds players, not the DEV ops: an unsafe living contender still allocates.
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Alive;
    Driver->Records.FindChecked(Tester).LastBuildUnsafeAtMs = StepAtMs;
    if (!Commit(TEXT("Request 18: the last point while alive inside the safe window"),
        Named(Gen, 18, ELDDevTestOp::AllocatePoints, TEXT("stat_agility"), 1), ELDGrowthReason::None))
    { return false; }
    TestTrue(TEXT("Every opening point is allocated"), GrowthBuild().StatPoints == TArray<int32>({0, 0, 2, 0, 1}));
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Dead;
    if (!Commit(TEXT("Request 19: clear the DEV layer"), Command(Gen, 1, 19, ELDDevTestOp::ClearAttributes, 0), ELDGrowthReason::None))
    { return false; }
    TestTrue(TEXT("A clear removes only the DEV term; the slot's delivery and the points stay"),
        Fighter.Build.DevBonuses.IsEmpty() && Fighter.Build.Actives.Num() == 1 && Fighter.Build.StatPoints.Num() == 2);

    // ---- Reset to the match start: the BeginMatch growth state and an empty Combat build, prepared against each other ----
    GrowthTestReason(*this, TEXT("A reset names nothing"),
        LDDevTest::ValidateShape(Command(Gen, 1, 1, ELDDevTestOp::ResetToMatchStart, 5)), ELDGrowthReason::NumericDomain);
    if (!TestTrue(TEXT("The tester holds XP, an active and points before the reset"),
        XP(Tester) == SubLevelXP && GrowthBuild().Actives.Num() == 1))
    { return false; }
    const uint64 BuildRevisionBeforeReset = GrowthBuild().Revision;
    const uint64 OfferRevisionBeforeReset = Development->FindProgression(Tester)->LastCardOfferRevision;
    Driver->Records.FindChecked(Tester).LastBuildUnsafeAtMs = StepAtMs;
    const FLDDevTestReceipt* ResetReceipt = Commit(TEXT("Request 20: reset to the match start while dead"),
        Command(Gen, 1, 20, ELDDevTestOp::ResetToMatchStart, 0), ELDGrowthReason::None);
    if (!ResetReceipt) { return false; }
    TestTrue(TEXT("The reset receipt explains what changed"), ResetReceipt->Detail.Contains(TEXT("->1"))
        && ResetReceipt->Detail.Contains(TEXT("cooldown tracks dropped")));
    const FLDGrowthBuild* ResetBuild = Development->FindBuild(Tester);
    const FLDProgressionState* ResetProgression = Development->FindProgression(Tester);
    TestTrue(TEXT("Growth is back at level 1 with no XP or points, Q's default delivery and a higher build revision"),
        ResetBuild && ResetBuild->Level == 1 && ResetBuild->Actives.Num() == 1 && ResetBuild->Actives[0].Slot == 0
        && ResetBuild->Actives[0].Id == FName(TEXT("craft_q_targeted")) && ResetBuild->StatPoints == TArray<int32>({0, 0, 0, 0, 0}) && ResetBuild->Revision > BuildRevisionBeforeReset
        && ResetProgression && ResetProgression->CumulativeXP == 0);
    TestTrue(TEXT("A fresh opening card offer is the only one"),
        ResetProgression && ResetProgression->CardOffer.IsSet() && ResetProgression->CardOffer->Source == ELDCardOfferSource::Opening
        && ResetProgression->CardOffer->Revision > OfferRevisionBeforeReset);
    TestTrue(TEXT("Combat installed the level-1 build at the growth build revision, without a DEV layer"),
        Fighter.Build.Level == 1 && Fighter.Build.StatPoints.IsEmpty() && Fighter.Build.Actives.Num() == 1
        && Fighter.Build.DevBonuses.IsEmpty() && Fighter.Installed.BuildRevision == ResetBuild->Revision
        && Fighter.Projection.Final.ADP2 == PlainValue.Final.ADP2);
    TestTrue(TEXT("No learned cooldown carries a debt and the build safe window has passed"), !Fighter.Tracks.ContainsByPredicate(
        [StepAtMs](const FLDCombatTrack& Track) { return Track.Kind != ELDCombatSourceKind::Innate && Track.ReadyAtMs > StepAtMs; })
        && Fighter.LastBuildUnsafeAtMs == 0 && Driver->ReadBuildSafeAtMs(Tester) == 0);
    TArray<FLDCombatTrack> Mixed;
    Mixed.AddDefaulted_GetRef().Kind = ELDCombatSourceKind::Learned;
    FLDCombatTrack& Innate = Mixed.AddDefaulted_GetRef();
    Innate.Kind = ELDCombatSourceKind::Innate;
    Innate.ReadyAtMs = 9000;
    Mixed.AddDefaulted_GetRef().Kind = ELDCombatSourceKind::Learned;
    TestTrue(TEXT("The pure track drop keeps only the innate dash, ready now"), ALDCombatDirector::DevDropTracks(Mixed, 1000) == 2
        && Mixed.Num() == 1 && Mixed[0].Kind == ELDCombatSourceKind::Innate && Mixed[0].ReadyAtMs == 1000);
    if (!Commit(TEXT("Request 21: the opening points are allocatable again"),
        Named(Gen, 21, ELDDevTestOp::AllocatePoints, TEXT("stat_brains"), 3), ELDGrowthReason::None))
    { return false; }

    // ---- Refusals and momentum ----
    const uint64 RevisionBefore = GrowthBuild().Revision;
    if (!Commit(TEXT("Request 22: points into a card id"), Named(Gen, 22, ELDDevTestOp::AllocatePoints, TEXT("card_third_breath"), 1),
        ELDGrowthReason::InvalidOption))
    { return false; }
    if (!Commit(TEXT("Request 23: points into an unknown id"), Named(Gen, 23, ELDDevTestOp::AllocatePoints, TEXT("final_unknown"), 1),
        ELDGrowthReason::InvalidOption))
    { return false; }
    TestTrue(TEXT("Refused allocations change nothing"), GrowthBuild().Revision == RevisionBefore);
    if (!Commit(TEXT("Request 24: set momentum while dead"), Command(Gen, 1, 24, ELDDevTestOp::SetMomentum, 50), ELDGrowthReason::Dead))
    { return false; }

    // ---- Match-wide ops: Listen Host connection only ----
    TestTrue(TEXT("Camp refresh and early capture are the match-wide ops"), LDDevTest::IsMatchWide(ELDDevTestOp::RefreshCamps)
        && LDDevTest::IsMatchWide(ELDDevTestOp::OpenCapture) && !LDDevTest::IsMatchWide(ELDDevTestOp::GrantExperience));
    GrowthTestReason(*this, TEXT("A camp refresh names nothing"),
        LDDevTest::ValidateShape(Command(Gen, 1, 1, ELDDevTestOp::RefreshCamps, 1)), ELDGrowthReason::NumericDomain);
    Status(TEXT("A camp refresh from an owning client"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 25, ELDDevTestOp::RefreshCamps, 0)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotAuthority);
    Status(TEXT("An early capture from an owning client"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 25, ELDDevTestOp::OpenCapture, 0)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotAuthority);
    const auto HostCommit = [&](const TCHAR* What, const FLDDevTestCommand& Sent, ELDGrowthReason Expected) -> const FLDDevTestReceipt*
    {
        Status(What, Growth->AdmitDevTest(Tester, Sent, true), ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
        if (!RunTransactions()) { return nullptr; }
        const FLDDevTestReceipt* Final = LastReceipt(Tester);
        if (TestTrue(FString(What) + TEXT(" finalizes"), Final && Final->Header.RequestId == Sent.RequestId))
        {
            GrowthTestReason(*this, FString(What) + TEXT(" (commit)"), LDGrowthWire::Reason(Final->Header.Reason), Expected);
            return Final;
        }
        return nullptr;
    };
    const FLDDevTestReceipt* NoCamps = HostCommit(TEXT("Request 25: the Host's camp refresh without a camp director"),
        Command(Gen, 1, 25, ELDDevTestOp::RefreshCamps, 0), ELDGrowthReason::DataNotReady);
    TestTrue(TEXT("The refusal names the missing camps"), NoCamps && NoCamps->Detail.Contains(TEXT("camp director")));
    if (!TestTrue(TEXT("The capture reducer begins far in the future"), Mode->CaptureReducer.Begin(1000000, 500, Error))) { return false; }
    Mode->MatchPhase = ELDMatchPhase::CaptureOpen;
    if (!HostCommit(TEXT("Request 26: an early capture outside development"), Command(Gen, 1, 26, ELDDevTestOp::OpenCapture, 0),
        ELDGrowthReason::StaleContext)) { return false; }
    TestEqual(TEXT("A refused early capture keeps the scheduled opening"), Mode->CaptureReducer.GetOpenAtMs(), int64(1000000));
    Mode->MatchPhase = ELDMatchPhase::Development;
    {
        // #198: the DEV shortcut needs a running timed field segment; a fixture timeline with 1 ms rest steps reaches
        // field 1 at 2 ms (fixture timing only, not approved durations).
        FLDTimelineParameters Fast;
        Fast.FieldSegmentMs[0] = Fast.FieldSegmentMs[1] = Fast.FieldSegmentMs[2] = 1000000;
        Fast.OpeningBuildMs = Fast.BuildMs = Fast.ReturnMs = 1;
        TArray<FLDTimelineEvent> Events;
        FString TimelineError;
        if (!TestTrue(TEXT("The fixture timeline reaches field 1"), Mode->Timeline.Begin(Fast, 0, TimelineError)
            && Mode->Timeline.Advance(1, true, true, Events, TimelineError) && Mode->Timeline.Advance(2, true, true, Events, TimelineError)
            && Mode->Timeline.GetStage() == ELDMatchStage::Field))
        {
            AddError(TimelineError);
            return false;
        }
    }
    if (!HostCommit(TEXT("Request 27: the Host's early capture during development"), Command(Gen, 1, 27, ELDDevTestOp::OpenCapture, 0),
        ELDGrowthReason::None)) { return false; }
    TestTrue(TEXT("The transaction queues final entry without mutating the world or opening the old circle"),
        Mode->bDevShowdownEntryPending && Mode->CaptureReducer.GetOpenAtMs() == 1000000 && !Mode->CaptureReducer.IsOpen()
        && Mode->Timeline.GetStage() == ELDMatchStage::Field);
    FLDCaptureReducer Circle;
    FString CircleError;
    TestFalse(TEXT("An inactive reducer schedules no opening"), Circle.ScheduleOpen(10, CircleError));
    TestTrue(TEXT("A pure reducer begins"), Circle.Begin(5000, 500, CircleError));
    TestFalse(TEXT("A scheduled opening must be earlier than the current schedule"), Circle.ScheduleOpen(5000, CircleError));
    TestTrue(TEXT("A scheduled opening is the next CloseBoundary's opening"), Circle.ScheduleOpen(1200, CircleError)
        && Circle.NextDueMs() == 1200 && Circle.CloseBoundary(1200, CircleError) && Circle.IsOpen());
    TestFalse(TEXT("An open circle schedules nothing"), Circle.ScheduleOpen(1300, CircleError));

    // ---- D26 (#79) map event reward: (Event, Serial) is the business identity, so the match pays each event once ----
    const FName Event(TEXT("airdrop"));
    const int64 EventXP = Bounds.AirdropRewardXP;
    if (!TestTrue(TEXT("The approved airdrop pays positive XP"), EventXP > 0)) { return false; }
    ELDRewardOutcome EventOutcome = ELDRewardOutcome::None;
    ELDGrowthReason EventReason = ELDGrowthReason::None;
    FLDRewardReceipt EventReceipt;
    const auto ClaimEvent = [&](const FGuid& Recipient, FName Name, uint64 Serial, int64 Amount)
    {
        EventOutcome = ELDRewardOutcome::None;
        EventReason = ELDGrowthReason::None;
        EventReceipt = FLDRewardReceipt();
        return RunPhase(ELDCommitPhase::Transactions, [&](const FLDGameplayWritePermit& Permit)
        {
            EventOutcome = Growth->CommitFieldReward(Recipient, Name, Serial, Amount, ELDFieldRewardKind::None, Permit, EventReceipt, EventReason);
            return true;
        });
    };
    const int64 BeforeArena = GrowthBuild().AwardedPoints;
    if (!RunPhase(ELDCommitPhase::Transactions, [&](const FLDGameplayWritePermit& Permit)
    {
        EventOutcome = Growth->CommitFieldReward(Tester, TEXT("arena"), 2, 0, ELDFieldRewardKind::ArenaOffer,
            Permit, EventReceipt, EventReason, 5);
        return true;
    })) { return false; }
    const auto& Rewards = Development->FindProgression(Tester)->FieldRewards;
    TestTrue(TEXT("A five-entrant arena pays five points in the build, transaction and owner record"),
        EventOutcome == ELDRewardOutcome::Granted && GrowthBuild().AwardedPoints == BeforeArena + 5
        && EventReceipt.FieldPoints == 5 && !Rewards.IsEmpty() && Rewards.Last().Points == 5);
    if (!ClaimEvent(Leaver, TEXT("arena"), 2, EventXP)) { return false; }
    TestTrue(TEXT("Replaying that arena for another recipient cannot pay it twice"),
        EventReason == ELDGrowthReason::FieldRewardDuplicate && GrowthBuild().AwardedPoints == BeforeArena + 5);
    {
        // Phase 2D soft cap: a reward owed across a boundary counts against the segment it was earned in, not the one its
        // retry settles in (LDGameMode::FLDOwedFieldReward::FieldSegment).
        const int32 OwedSegmentNow = int32(Mode->Timeline.GetFieldSegment());
        const int32 OwedSegmentEarned = OwedSegmentNow == 0 ? 1 : 0;
        const auto& OwedTally = Development->FindProgression(Tester)->EventPointsInSegment;
        const int64 OwedNowBefore = OwedTally[OwedSegmentNow], OwedEarnedBefore = OwedTally[OwedSegmentEarned];
        if (!RunPhase(ELDCommitPhase::Transactions, [&](const FLDGameplayWritePermit& Permit)
        {
            EventOutcome = Growth->CommitFieldReward(Tester, TEXT("arena"), 3, 0, ELDFieldRewardKind::ArenaOffer,
                Permit, EventReceipt, EventReason, 5, OwedSegmentEarned);
            return true;
        })) { return false; }
        const auto& OwedAfter = Development->FindProgression(Tester)->EventPointsInSegment;
        TestTrue(TEXT("An owed field reward's points count in the segment it was earned in, not the current one"),
            EventOutcome == ELDRewardOutcome::Granted && OwedAfter[OwedSegmentEarned] == OwedEarnedBefore + 5 && OwedAfter[OwedSegmentNow] == OwedNowBefore);
    }
    const int64 EventXPBefore = XP(Tester);
    uint8 EventLevel = 0;
    if (!TestTrue(TEXT("The level after the event XP is defined by the approved curve"),
        LDProgression::LevelForXP(Progression, EventXPBefore + EventXP, EventLevel) == ELDGrowthReason::None))
    { return false; }
    if (!ClaimEvent(Tester, Event, 1, EventXP)) { return false; }
    TestTrue(TEXT("The first claim of airdrop 1 is granted"),
        EventOutcome == ELDRewardOutcome::Granted && EventReason == ELDGrowthReason::None && EventReceipt.Recipient == Tester
        && EventReceipt.XPDelta == EventXP && EventReceipt.LevelBefore == 1 && EventReceipt.LevelAfter == EventLevel);
    TestEqual(TEXT("The event XP reaches the recipient's growth"), XP(Tester), EventXPBefore + EventXP);
    TestTrue(TEXT("Its level follows the approved curve and Combat installed the grown build"),
        GrowthBuild().Level == EventLevel && Driver->Records.FindChecked(Tester).Installed.BuildRevision == GrowthBuild().Revision);
    const uint64 ProgressionRevisionAfterEvent = Development->FindProgression(Tester)->Revision;
    const uint64 BuildRevisionAfterEvent = GrowthBuild().Revision;
    if (!ClaimEvent(Tester, Event, 1, EventXP)) { return false; }
    TestTrue(TEXT("A second claim of the same (Event, Serial) is permanently rejected as FieldRewardDuplicate"),
        EventOutcome == ELDRewardOutcome::PermanentlyRejected && EventReason == ELDGrowthReason::FieldRewardDuplicate);
    TestTrue(TEXT("The refused second claim pays nothing and moves no revision"), XP(Tester) == EventXPBefore + EventXP
        && Development->FindProgression(Tester)->Revision == ProgressionRevisionAfterEvent && GrowthBuild().Revision == BuildRevisionAfterEvent);
    const int64 LeaverXPBeforeEvent = XP(Leaver);
    if (!ClaimEvent(Leaver, Event, 1, EventXP)) { return false; }
    TestTrue(TEXT("The same (Event, Serial) claimed by another contender is refused too: the event pays once, whoever claims it"),
        EventOutcome == ELDRewardOutcome::PermanentlyRejected && EventReason == ELDGrowthReason::FieldRewardDuplicate
        && XP(Leaver) == LeaverXPBeforeEvent);
    const int64 NextXPBefore = XP(Tester);
    if (!ClaimEvent(Tester, Event, 2, EventXP)) { return false; }
    TestTrue(TEXT("A different serial of the same event pays"), EventOutcome == ELDRewardOutcome::Granted
        && EventReceipt.XPDelta == EventXP && XP(Tester) == NextXPBefore + EventXP);
    const int64 AfterSecondEvent = XP(Tester);
    if (!ClaimEvent(Tester, NAME_None, 3, EventXP)) { return false; }
    TestTrue(TEXT("An event without a name is refused"), EventOutcome == ELDRewardOutcome::PermanentlyRejected);
    if (!ClaimEvent(Tester, Event, 0, EventXP)) { return false; }
    TestTrue(TEXT("Event serial 0 is refused"), EventOutcome == ELDRewardOutcome::PermanentlyRejected);
    if (!ClaimEvent(Tester, Event, 3, 0)) { return false; }
    TestTrue(TEXT("An event without XP is refused"), EventOutcome == ELDRewardOutcome::PermanentlyRejected);
    TestEqual(TEXT("Malformed event claims pay nothing"), XP(Tester), AfterSecondEvent);
    if (!ClaimEvent(Tester, Event, 3, EventXP)) { return false; }
    TestTrue(TEXT("A malformed claim does not spend its serial"), EventOutcome == ELDRewardOutcome::Granted
        && XP(Tester) == AfterSecondEvent + EventXP);
    {
        // AI.XPBonus: the same grant to an opponent AI grows by the bonus share (floored); the receipt reports the grown XP.
        const int64 BonusBp = Catalog->Get().Parameters.AI.XPBonusBp;
        if (!TestTrue(TEXT("The fixture carries a positive AI XP bonus"), BonusBp > 0)) { return false; }
        FLDContenderRecord& AIRecord = Mode->Contenders.Add(nullptr);
        AIRecord.Session = Tester;
        AIRecord.Kind = ELDContenderKind::OpponentAI;
        const int64 Grown = EventXP + EventXP * BonusBp / 10000;
        const int64 AIXPBefore = XP(Tester);
        if (!ClaimEvent(Tester, Event, 4, EventXP)) { return false; }
        TestTrue(TEXT("An opponent AI receives the bonus on the same grant"), EventOutcome == ELDRewardOutcome::Granted
            && EventReceipt.XPDelta == Grown && XP(Tester) == AIXPBefore + Grown);
        Mode->Contenders.Remove(nullptr);
        const int64 HumanXPBefore = XP(Tester);
        if (!ClaimEvent(Tester, Event, 5, EventXP)) { return false; }
        TestTrue(TEXT("A human receives the grant unchanged"), EventReceipt.XPDelta == EventXP && XP(Tester) == HumanXPBefore + EventXP);
    }

    // ---- A camp kill locked while its killer was in the match pays him after he left, without a Combat projection ----
    if (!TestTrue(TEXT("The catalog has a monster"), !Catalog->Get().Monsters.IsEmpty())) { return false; }
    const FName MonsterId(*Catalog->Get().Monsters[0].Id);
    LDProgression::FRewardAmounts MonsterReward;
    if (!TestTrue(TEXT("The first approved monster pays positive XP at stage 0"),
        LDProgression::MonsterKillReward(*Catalog, MonsterId, 0, MonsterReward) == ELDGrowthReason::None && MonsterReward.XP > 0))
    { return false; }
    // Bring the leaver to one kill short of level 2 when the kill alone would not cross it, so the kill raises the level and
    // its build would need a projection if the recipient still had a body.
    const int64 LeaverShortfall = Progression.XPThresholds[1] - MonsterReward.XP - XP(Leaver);
    if (LeaverShortfall > 0)
    {
        if (!ClaimEvent(Leaver, Event, 4, LeaverShortfall)) { return false; }
        if (!TestTrue(TEXT("An event reward to a contender who left settles without a body"),
            EventOutcome == ELDRewardOutcome::Granted && XP(Leaver) == LeaverXPBeforeEvent + LeaverShortfall))
        { return false; }
    }
    FLDCommittedDeath Owed;
    Owed.Key.LedgerMatch = Mode->MatchContext.LedgerMatch;
    Owed.Key.Victim.Kind = ELDVictimKind::CampMember;
    Owed.Key.Victim.EntityId = FGuid(0xD7, 0, 3, 1);
    Owed.Key.Victim.Life = 1;
    Owed.VictimBody.Victim = Owed.Key.Victim;
    Owed.VictimBody.BodyIdentity = FGuid(0xD7, 0, 3, 2);
    Owed.FatalEffectId = FGuid(0xD7, 0, 3, 3);
    Owed.CreditOwner = Leaver;
    Owed.RewardBasis.RewardDefinitionId = MonsterId;
    Owed.RewardBasis.bCreditOwnerEligibleAtDeath = true;
    Owed.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
    Owed.OccurredAtMs = StepAtMs + 1;
    const int64 LeaverXPBeforeKill = XP(Leaver);
    // Review1-C: the leaver's own camp kill carries his catch-up XP when he stands far below the median.
    const int64 OwedXP = MonsterReward.XP + MonsterReward.XP
        * LDProgression::CatchupXPBp(Catalog->Get().Parameters, Growth->LevelsBehindMedian(Leaver)) / 10000;
    FLDRewardReceipt Owing;
    if (!RunPhase(ELDCommitPhase::DeathsAndRewards,
        [&](const FLDGameplayWritePermit& Permit) { Owing = Growth->CommitDeathReward(Owed, Permit); return true; }))
    { return false; }
    TestTrue(TEXT("The locked camp kill is granted to the contender who left"),
        Owing.Outcome == ELDRewardOutcome::Granted && Owing.Recipient == Leaver && Owing.XPDelta == OwedXP
        && XP(Leaver) == LeaverXPBeforeKill + OwedXP);
    TestTrue(TEXT("The kill raised his level, and no Combat record was made for a body he no longer has"),
        Owing.LevelAfter > Owing.LevelBefore && Development->FindBuild(Leaver)->Level == Owing.LevelAfter
        && !Driver->Records.Contains(Leaver));
    FLDRewardReceipt Retried;
    if (!RunPhase(ELDCommitPhase::DeathsAndRewards,
        [&](const FLDGameplayWritePermit& Permit) { Retried = Growth->CommitDeathReward(Owed, Permit); return true; }))
    { return false; }
    TestTrue(TEXT("The retried fact answers with the original receipt and pays nothing again"),
        Retried.Outcome == ELDRewardOutcome::Granted && Retried.XPDelta == OwedXP
        && XP(Leaver) == LeaverXPBeforeKill + OwedXP);

    FLDDevTestCommand Research = Command(Gen, 1, 28, ELDDevTestOp::ApplyResearchBuild, 0);
    Research.ResearchBuild = LDResearch::Capture(*Development->FindBuild(Tester), *Development->FindProgression(Tester));
    Research.ResearchTarget = FGuid(1, 2, 3, 4);
    Status(TEXT("A guest cannot target another contender"), Growth->AdmitDevTest(Tester, Research, false),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotAuthority);
    Research.ResearchTarget = FGuid();
    Research.ResearchBuild.ExtraPoints += 7;
    if (!Commit(TEXT("A research recipe uses the ordinary atomic install"), Research, ELDGrowthReason::None)) { return false; }
    const uint64 ResearchRevision = Development->FindBuild(Tester)->Revision;
    auto Conflict = Research; Conflict.ResearchBuild.ExtraPoints++;
    Status(TEXT("A finalized research request cannot change its recipe"), Growth->AdmitDevTest(Tester, Conflict),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict);
    Status(TEXT("A research receipt replays"), Growth->AdmitDevTest(Tester, Research),
        ELDAdmissionStatus::Final, ELDGrowthReason::None);
    TestEqual(TEXT("Recipe replay does not install twice"), Development->FindBuild(Tester)->Revision, ResearchRevision);
    auto InvalidResearch = Research; InvalidResearch.RequestId = 29;
    InvalidResearch.ResearchBuild.Actives[0].DefinitionId = TEXT("unknown_delivery");
    FLDGrowthBuild CompiledResearch;
    const auto InvalidReason = LDResearch::Compile(Catalog->Get(), InvalidResearch.ResearchBuild, 1, CompiledResearch, Error);
    TestTrue(TEXT("The invalid recipe fails before authority installation"), InvalidReason != ELDGrowthReason::None);
    if (!Commit(TEXT("An invalid research recipe is refused atomically"), InvalidResearch, InvalidReason)) { return false; }
    TestEqual(TEXT("A refused recipe preserves the authority build"), Development->FindBuild(Tester)->Revision, ResearchRevision);
    const auto* Sample = Commit(TEXT("The owner can read a research snapshot"),
        Command(Gen, 1, 30, ELDDevTestOp::ReadResearch, 0), ELDGrowthReason::None);
    TestTrue(TEXT("The snapshot has the committed recipe and the existing ledger fact shape"), Sample
        && Sample->Research.Match == Gen && Sample->Research.BuildRevision == ResearchRevision
        && Sample->Research.Facts.Num() == int32(ELDBlueprintFact::Count)
        && LDResearch::SameBuild(Sample->Research.Build, Research.ResearchBuild));
    auto MissingAI = Research; MissingAI.RequestId = 31; MissingAI.ResearchTarget = FGuid(1, 2, 3, 4);
    Status(TEXT("A host may submit an AI target"), Growth->AdmitDevTest(Tester, MissingAI, true),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    const auto* MissingReceipt = LastReceipt(Tester);
    TestTrue(TEXT("A missing AI identity is rejected at commit"), MissingReceipt && MissingReceipt->Header.RequestId == 31
        && LDGrowthWire::Reason(MissingReceipt->Header.Reason) == ELDGrowthReason::InvalidTarget);
    TestEqual(TEXT("A missing AI never changes the owner's build"), Development->FindBuild(Tester)->Revision, ResearchRevision);

    // A closed match opens no new request, while a replay still answers.
    Mode->MatchPhase = ELDMatchPhase::Results;
    Status(TEXT("A new request after the match closed"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 32, ELDDevTestOp::GrantExperience, 5)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::MatchClosed);
    Status(TEXT("A replay after the match closed"), Growth->AdmitDevTest(Tester, FirstGrant), ELDAdmissionStatus::Final,
        ELDGrowthReason::None);
    return true;
}

// #112 §8: one contender death settles the killer's and the assisters' XP parts in one composite commit, every part split
// evenly, exactly once; malformed assister facts are refused; contributions record on the single entry.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAssistSettlementTest, "Lockdown.Rules.DemoAssist.Settlement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAssistSettlementTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(*this, Catalog))
    {
        return false;
    }
    const FLDDemoContentParameters& Tuning = Catalog->Get().Parameters;
    TestEqual(TEXT("The approved assist window is 15 s"), Tuning.AssistWindowMs, int64(15000));

    // ---- Public Q/W facts of a build (#112 §10) ----
    if (!TestTrue(TEXT("The catalog has two actives"), Catalog->Get().Abilities.Num() >= 2)) { return false; }
    const FLDDemoAbilityDefinition& Active = Catalog->Get().Abilities[0];
    FLDBuildProjectionInput Build;
    Build.Level = 5;
    FLDLearnedActiveValue& Held = Build.Actives.AddDefaulted_GetRef();
    Held.AbilityId = FName(*Active.Id);
    Held.Entry = ELDCombatEntry::W;
    FLDObservedActivesView Public;
    TestTrue(TEXT("A held W active projects its native id into the W slot only"),
        ALDCombatDirector::PublicActivesOf(Build, *Catalog, Public) && Public.Abilities[0] == 0
        && Public.Abilities[1] == Active.NativeId && Public.Abilities[2] == 0);
    FLDBuildProjectionInput Twice = Build;
    FLDLearnedActiveValue& Second = Twice.Actives.AddDefaulted_GetRef();
    Second.AbilityId = FName(*Catalog->Get().Abilities[1].Id);
    Second.Entry = ELDCombatEntry::W;
    TestFalse(TEXT("Two actives never share a public slot"), ALDCombatDirector::PublicActivesOf(Twice, *Catalog, Public));
    FLDBuildProjectionInput Unknown = Build;
    Unknown.Actives[0].AbilityId = FName(TEXT("craft_unknown"));
    TestFalse(TEXT("An active outside the catalog is refused"), ALDCombatDirector::PublicActivesOf(Unknown, *Catalog, Public));
    FLDBuildProjectionInput Unbound = Build;
    Unbound.Actives[0].Entry = ELDCombatEntry::None;
    TestFalse(TEXT("An active without a Q/W/E entry is refused"), ALDCombatDirector::PublicActivesOf(Unbound, *Catalog, Public));

    // ---- Authority fixture ----
    // Sorted ids keep the expected assister order readable: A1 < A2.
    const FGuid Killer(0xA5, 0, 0, 0x10), A1(0xA5, 0, 0, 0x20), A2(0xA5, 0, 0, 0x30), Victim(0xA5, 0, 0, 0x40);
    const TArray<FGuid> Roster = {Killer, A1, A2, Victim};
    FString Error;
    FLDGrowthTestAuthority Auth;
    if (!Auth.Open(*this, TEXT("Isolated assist world"), 5, Catalog, Roster, Error)) { return false; }
    UWorld* World = Auth.Fixture.World;
    ALDGameMode* Mode = Auth.Mode;
    ALDCombatDirector* Driver = Auth.Driver;
    ALDGrowthDirector* Growth = Auth.Growth;
    ALDDevelopmentDirector* Development = Auth.Development;
    for (const FGuid& Id : Roster)
    {
        FLDCombatEntityRecord& Record = Driver->Records.Add(Id);
        Record.Kind = ELDVictimKind::Contender;
        Record.Entity = Id;
        Record.Build.Level = 1;
    }
    World->Tick(LEVELTICK_TimeOnly, .025f);

    // ---- The single contribution entry ----
    FLDBodyCombatState Life;
    Life.Victim = {ELDVictimKind::Contender, Victim, 1};
    TestTrue(TEXT("Another contender's contact records a contribution"), Driver->RecordAssistContribution(Life, A1, 1000));
    TestFalse(TEXT("A contact by the victim itself is no contribution"), Driver->RecordAssistContribution(Life, Victim, 1100));
    TestFalse(TEXT("An unowned contact is no contribution"), Driver->RecordAssistContribution(Life, FGuid(), 1100));
    TestFalse(TEXT("A contact by an entity without a contender record is no contribution"),
        Driver->RecordAssistContribution(Life, FGuid(0xA5, 0, 0, 0x99), 1100));
    TestTrue(TEXT("A later contact refreshes the same contributor"), Driver->RecordAssistContribution(Life, A1, 4000)
        && Life.AssistContributions.Num() == 1 && Life.AssistContributions[0].LastAtMs == 4000);
    FLDBodyCombatState Camp;
    Camp.Victim = {ELDVictimKind::CampMember, FGuid::NewGuid(), 1};
    TestFalse(TEXT("Camp members collect no assist contributions"), Driver->RecordAssistContribution(Camp, A1, 1000)
        || !Camp.AssistContributions.IsEmpty());
    Life.bPendingDeath = true;
    TestFalse(TEXT("A life whose death is locked takes no new contribution"), Driver->RecordAssistContribution(Life, A2, 5000));

    // ---- Settlement ----
    int64 StepAtMs = 0;
    const auto Settle = [&](const FLDCommittedDeath& Fact, FLDRewardReceipt& Out)
    {
        StepAtMs += 1;
        Error.Reset();
        if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) != ELDCommitReject::None)
        {
            AddError(FString::Printf(TEXT("The boundary at %lld ms did not begin."), StepAtMs));
            return false;
        }
        const bool Ran = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards,
                [&](const FLDGameplayWritePermit& Permit) { Out = Growth->CommitDeathReward(Fact, Permit); return true; }, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        if (!Ran) { AddError(FString::Printf(TEXT("DeathsAndRewards boundary failed: %s"), *Error)); }
        return Ran;
    };
    const auto XP = [&](const FGuid& Id) { const FLDProgressionState* P = Development->FindProgression(Id); return P ? P->CumulativeXP : -1; };
    const auto TotalXP = [&]()
    {
        int64 Sum = 0;
        for (const FGuid& Id : Roster) { Sum += XP(Id); }
        return Sum;
    };
    const auto ContenderDeath = [&](uint32 LifeNumber, const TArray<FGuid>& Assisters)
    {
        FLDCommittedDeath Fact;
        Fact.Key = {Mode->MatchContext.LedgerMatch, {ELDVictimKind::Contender, Victim, LifeNumber}};
        Fact.VictimBody = {Fact.Key.Victim, FGuid::NewGuid()};
        Fact.VictimContender = Victim;
        Fact.FatalEffectId = FGuid(0xA5, 1, 0, LifeNumber);
        Fact.CreditOwner = Killer;
        Fact.RewardBasis.RewardDefinitionId = FName(*Catalog->Get().Character.Id);
        Fact.RewardBasis.VictimLevelAtDeath = 1;
        Fact.RewardBasis.bCreditOwnerEligibleAtDeath = true;
        Fact.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
        Fact.Assisters = Assisters;
        Fact.OccurredAtMs = 1000;
        Fact.OccurredAtSeconds = 1.;
        return Fact;
    };
    LDProgression::FRewardAmounts Base;
    GrowthTestReason(*this, TEXT("The level-1 contender bounty is approved"),
        LDProgression::ContenderKillReward(Tuning, uint8(Catalog->Get().Progression.MaxLevel), 1, Base), ELDGrowthReason::None);
    // The killer keeps the whole XP; each assister takes REWARD.AssistXPRatio of it on top + 1 stat point.
    const int64 KillerXP = Base.XP;
    const int64 AssistXP = Base.XP * Catalog->Get().Parameters.AssistXPRatioBp / 10000;
    if (!TestTrue(TEXT("Every assist share is positive and below the whole"), AssistXP > 0 && AssistXP < KillerXP)) { return false; }

    const FLDCommittedDeath Assisted = ContenderDeath(1, {A1, A2});
    FLDRewardReceipt Receipt;
    if (!Settle(Assisted, Receipt)) { return false; }
    TestTrue(TEXT("The assisted kill is granted once"), Receipt.Outcome == ELDRewardOutcome::Granted && Receipt.Recipient == Killer);
    TestTrue(TEXT("Killer receives 100% XP + 1 stat point and no offer; each assister receives 50% XP + 1 stat point"),
        XP(Killer) == KillerXP && XP(A1) == AssistXP && XP(A2) == AssistXP && XP(Victim) == 0
        && Development->FindProgression(Killer)->PvPKillsInSegment[0] == 1 && Development->FindBuild(Killer)->AwardedPoints == 1
        && !Development->FindProgression(Killer)->CardQueue.Contains(ELDCardOfferSource::PvPKill)
        && Development->FindBuild(A1)->AwardedPoints == 1 && Development->FindBuild(A2)->AwardedPoints == 1);
    TestTrue(TEXT("The receipt lists both assisters with their parts in fact order"),
        Receipt.Assists.Num() == 2 && Receipt.Assists[0].Recipient == A1 && Receipt.Assists[1].Recipient == A2
        && Receipt.Assists[0].XPDelta == AssistXP && Receipt.Assists[1].XPDelta == AssistXP && Receipt.XPDelta == KillerXP);
    TestTrue(TEXT("The receipt names the killer's committed progression revision"), Receipt.Revisions.bHasProgression
        && Receipt.Revisions.ProgressionRevision == Development->FindProgression(Killer)->Revision);

    FLDRewardReceipt Replay;
    if (!Settle(Assisted, Replay)) { return false; }
    TestTrue(TEXT("The same death settles only once: a replay returns the original receipt and pays nothing"),
        Replay.Outcome == ELDRewardOutcome::Granted && Replay.Assists.Num() == 2 && XP(Killer) == KillerXP && XP(A1) == AssistXP
        && XP(A2) == AssistXP);
    FLDRewardReceipt Conflict;
    if (!Settle(ContenderDeath(1, {A1}), Conflict)) { return false; }
    GrowthTestReason(*this, TEXT("Another assister set under the same death key conflicts"), Conflict.Reason, ELDGrowthReason::DeathConflict);
    // P6: the camp affix and the dealer flag frozen at death are part of the fact.
    FLDCommittedDeath Affixed = Assisted;
    Affixed.RewardBasis.CampAffixAtDeath = uint8(ELDCampAffix::Teambuild);
    FLDRewardReceipt AffixConflict;
    if (!Settle(Affixed, AffixConflict)) { return false; }
    GrowthTestReason(*this, TEXT("Another camp affix under the same death key conflicts"), AffixConflict.Reason, ELDGrowthReason::DeathConflict);
    FLDCommittedDeath Dealer = Assisted;
    Dealer.RewardBasis.bPeddlerAtDeath = true;
    FLDRewardReceipt DealerConflict;
    if (!Settle(Dealer, DealerConflict)) { return false; }
    GrowthTestReason(*this, TEXT("Another dealer flag under the same death key conflicts"), DealerConflict.Reason, ELDGrowthReason::DeathConflict);

    const auto Refused = [&](const TCHAR* What, const FLDCommittedDeath& Fact)
    {
        FLDRewardReceipt Out;
        const int64 Before = TotalXP();
        if (!Settle(Fact, Out)) { return; }
        TestTrue(What, Out.Outcome == ELDRewardOutcome::PermanentlyRejected && Out.Reason == ELDGrowthReason::DataInvalid
            && TotalXP() == Before);
    };
    Refused(TEXT("The killer is never his own assister"), ContenderDeath(2, {A1, Killer}));
    Refused(TEXT("Assisters are sorted and unique"), ContenderDeath(3, {A2, A1}));
    Refused(TEXT("The victim is never an assister"), ContenderDeath(4, {Victim}));
    Refused(TEXT("An assister must be a contender of this match"), ContenderDeath(5, {FGuid(0xA5, 0, 0, 0x99)}));
    FLDCommittedDeath Unowned = ContenderDeath(6, {A1});
    Unowned.CreditOwner.Invalidate();
    Unowned.RewardBasis.bCreditOwnerEligibleAtDeath = false;
    Unowned.RewardBasis.NoRewardReason = ELDNoRewardReason::NoOwner;
    Refused(TEXT("A death without a killer carries no assisters"), Unowned);
    FLDCommittedDeath Camp2;
    Camp2.Key = {Mode->MatchContext.LedgerMatch, {ELDVictimKind::CampMember, FGuid::NewGuid(), 1}};
    Camp2.CreditOwner = Killer;
    Camp2.RewardBasis.RewardDefinitionId = FName(*Catalog->Get().Monsters[0].Id);
    Camp2.RewardBasis.bCreditOwnerEligibleAtDeath = true;
    Camp2.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
    Camp2.Assisters = {A1};
    Refused(TEXT("A camp kill only rewards the last hit"), Camp2);

    FLDRewardReceipt Plain;
    const int64 XPBeforeUnowned = TotalXP();
    Unowned = ContenderDeath(7, {});
    Unowned.CreditOwner.Invalidate();
    Unowned.RewardBasis.bCreditOwnerEligibleAtDeath = false;
    Unowned.RewardBasis.NoRewardReason = ELDNoRewardReason::NoOwner;
    if (!Settle(Unowned, Plain)) { return false; }
    TestTrue(TEXT("A death without a killer pays nobody"), Plain.Outcome == ELDRewardOutcome::NoReward && TotalXP() == XPBeforeUnowned);

    // REWARD.LevelGapXP through the settlement entry: a victim above the killer pays more, assists share the scaled XP,
    // the bounty is added unscaled, and a replay after the killer levelled returns the original receipt.
    const uint8 KillerLevelBefore = Development->FindBuild(Killer)->Level;
    const uint8 GapVictimLevel = 5;
    FLDCommittedDeath Gapped = ContenderDeath(8, {A1, A2});
    Gapped.RewardBasis.VictimLevelAtDeath = GapVictimLevel;
    Mode->BountyDeaths.Add(Gapped.Key);
    const int64 GapBase = Tuning.PlayerXPBase + Tuning.PlayerXPPerLevel * (GapVictimLevel - 1);
    const int64 GapBp = FMath::Clamp<int64>(10000 - Tuning.LevelGapXPStepBp * (int64(KillerLevelBefore) - GapVictimLevel),
        Tuning.LevelGapXPMinBp, Tuning.LevelGapXPMaxBp);
    const int64 GapKillXP = GapBase * GapBp / 10000;
    const int64 GapAssistXP = GapKillXP * Tuning.AssistXPRatioBp / 10000;
    const int64 KillerXPBefore = XP(Killer), A1XPBefore = XP(A1), A2XPBefore = XP(A2);
    FLDRewardReceipt GapReceipt;
    if (!Settle(Gapped, GapReceipt)) { return false; }
    TestTrue(TEXT("The fixture kill crosses levels: the killer is below the victim and the factor is above 1"),
        KillerLevelBefore < GapVictimLevel && GapBp > 10000 && GapKillXP > GapBase);
    TestTrue(TEXT("A cross-level bounty kill pays the scaled XP plus the unscaled bounty; assisters share the scaled XP only"),
        GapReceipt.Outcome == ELDRewardOutcome::Granted && GapReceipt.XPDelta == GapKillXP + Tuning.BountyXP
        && XP(Killer) == KillerXPBefore + GapKillXP + Tuning.BountyXP
        && GapReceipt.Assists.Num() == 2 && GapReceipt.Assists[0].XPDelta == GapAssistXP && GapReceipt.Assists[1].XPDelta == GapAssistXP
        && XP(A1) == A1XPBefore + GapAssistXP && XP(A2) == A2XPBefore + GapAssistXP);
    TestTrue(TEXT("The reward raised the killer's level"), Development->FindBuild(Killer)->Level > KillerLevelBefore);
    const int64 TotalAfterGap = TotalXP();
    FLDRewardReceipt GapReplay;
    if (!Settle(Gapped, GapReplay)) { return false; }
    TestTrue(TEXT("A replay after the level-up returns the original XP and pays nothing"),
        GapReplay.Outcome == ELDRewardOutcome::Granted && GapReplay.XPDelta == GapReceipt.XPDelta
        && GapReplay.Assists.Num() == 2 && GapReplay.Assists[0].XPDelta == GapAssistXP && TotalXP() == TotalAfterGap);
    // The killer's two rewarded kills of this segment paid card offers; the next three pay one stat point each and
    // later ones pay no point.
    const int64 PointsAfterOffers = Development->FindBuild(Killer)->AwardedPoints;
    TArray<int64> PointSteps;
    for (uint32 LifeNumber = 9; LifeNumber <= 12; ++LifeNumber)
    {
        FLDRewardReceipt Extra;
        if (!Settle(ContenderDeath(LifeNumber, {}), Extra)) { return false; }
        TestTrue(FString::Printf(TEXT("Kill of life %u is granted"), LifeNumber), Extra.Outcome == ELDRewardOutcome::Granted);
        PointSteps.Add(Development->FindBuild(Killer)->AwardedPoints - PointsAfterOffers);
    }
    TestTrue(TEXT("Kills three to five of a segment pay one stat point each and the sixth pays none"),
        PointSteps == TArray<int64>({1, 2, 3, 3}));

    // Review1-C: a bounty assister also takes REWARD.BountyAssistXPPerPoint for every point of the victim's bounty pool.
    World->Tick(LEVELTICK_TimeOnly, .025f);
    TestTrue(TEXT("The approved bounty assist XP is 65 per pool point"), Tuning.BountyAssistXPPerPoint == 65);
    FLDCommittedDeath Hunted = ContenderDeath(13, {A1, A2});
    Hunted.BountyAssisters = {A1};
    Mode->BountyDeaths.Add(Hunted.Key);
    Mode->BountyPools.Add(Hunted.Key, 4);
    const int64 HuntPool = Mode->BountyPointsOf(Hunted.Key);
    const int64 A1BeforeHunt = XP(A1), A2BeforeHunt = XP(A2), A1PointsBeforeHunt = Development->FindBuild(A1)->AwardedPoints;
    FLDRewardReceipt HuntReceipt;
    if (!Settle(Hunted, HuntReceipt)) { return false; }
    TestTrue(FString::Printf(TEXT("The bounty assister takes %lld XP more than the plain assister (pool %lld)"),
        HuntPool * Tuning.BountyAssistXPPerPoint, HuntPool), HuntReceipt.Outcome == ELDRewardOutcome::Granted && HuntPool > 0
        && HuntReceipt.Assists.Num() == 2
        && HuntReceipt.Assists[0].XPDelta - HuntReceipt.Assists[1].XPDelta == HuntPool * Tuning.BountyAssistXPPerPoint
        && XP(A1) - A1BeforeHunt == HuntReceipt.Assists[0].XPDelta && XP(A2) - A2BeforeHunt == HuntReceipt.Assists[1].XPDelta
        && Development->FindBuild(A1)->AwardedPoints - A1PointsBeforeHunt >= Tuning.AssistPoints + Tuning.BountyAssistPoints);

    // Review1-C 温和逆风追赶: the median and the approved steps.
    TestTrue(TEXT("The approved catch-up: from 3 levels behind, +25% per level, capped at +75%"),
        Tuning.CatchupXPMinLevelGap == 3 && Tuning.CatchupXPRatioPerLevelBp == 2500 && Tuning.CatchupXPRatioMaxBp == 7500);
    const uint8 Levels[] = {1, 4, 5, 9};
    TestEqual(TEXT("An even field takes the mean of its middle two levels, floored (4.5 - 1 = 3)"),
        LDProgression::LevelsBehindMedian(1, Levels), 3);
    TestEqual(TEXT("At or above the median nothing is behind"), LDProgression::LevelsBehindMedian(5, Levels), 0);
    {
        // The final's AI level floor: the highest level - 2, the exact XP to its threshold, nothing at or above it.
        const FLDDemoProgressionDefinition& Ladder = Catalog->Get().Progression;
        TestTrue(TEXT("The floor sits two below the highest contender and never below level 1"),
            LDProgression::ShowdownFloorLevel(Ladder, 12) == 10 && LDProgression::ShowdownFloorLevel(Ladder, 2) == 1
            && LDProgression::ShowdownFloorLevel(Ladder, Ladder.MaxLevel) == Ladder.MaxLevel - 2);
        const int64 Partial = Ladder.XPThresholds[6] + 5;
        TestTrue(TEXT("A contender below the floor takes exactly the XP to the floor's threshold, one at it nothing"),
            LDProgression::FloorTopUpXP(Ladder, 10, 7, Partial) == Ladder.XPThresholds[9] - Partial
            && LDProgression::FloorTopUpXP(Ladder, 10, 10, Ladder.XPThresholds[9]) == 0
            && LDProgression::FloorTopUpXP(Ladder, 10, 12, Ladder.XPThresholds[11]) == 0);
    }
    TestTrue(TEXT("2 behind pays nothing; 3, 4 and 5 behind pay +25%, +50%, +75%; 8 behind stays at the cap"),
        LDProgression::CatchupXPBp(Tuning, 2) == 0 && LDProgression::CatchupXPBp(Tuning, 3) == 2500
        && LDProgression::CatchupXPBp(Tuning, 4) == 5000 && LDProgression::CatchupXPBp(Tuning, 5) == 7500
        && LDProgression::CatchupXPBp(Tuning, 8) == 7500);
    // The others race ahead on map events; the victim, far below the median, takes the catch-up on his own map event and
    // camp kill: XP only (no field points), and none on a contender kill share.
    const auto Field = [&](const FGuid& Recipient, uint64 Serial, int64 GrantXP, FLDRewardReceipt& Out)
    {
        ELDRewardOutcome Outcome = ELDRewardOutcome::None;
        ELDGrowthReason Why = ELDGrowthReason::None;
        ++StepAtMs;
        const bool bRan = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) == ELDCommitReject::None
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards, [&](const FLDGameplayWritePermit& Permit)
                { Outcome = Growth->CommitFieldReward(Recipient, TEXT("catchup_fixture"), Serial, GrantXP, ELDFieldRewardKind::None,
                    Permit, Out, Why); return true; }, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        if (!bRan) { AddError(Error); }
        return bRan && Outcome == ELDRewardOutcome::Granted;
    };
    FLDRewardReceipt Ahead;
    if (!TestTrue(TEXT("The killer and both assisters take a large map event"), Field(Killer, 1, 6000, Ahead)
        && Field(A1, 2, 6000, Ahead) && Field(A2, 3, 6000, Ahead))) { return false; }
    const int32 Behind = Growth->LevelsBehindMedian(Victim);
    const int64 CatchupBp = LDProgression::CatchupXPBp(Tuning, Behind);
    TestTrue(FString::Printf(TEXT("The level-1 victim stands %d levels below the median and earns the capped +75%%"), Behind),
        Behind >= 5 && CatchupBp == 7500);
    FLDRewardReceipt Caught;
    if (!TestTrue(TEXT("The victim's own map event is granted"), Field(Victim, 4, 100, Caught))) { return false; }
    TestTrue(FString::Printf(TEXT("100 XP pays %lld: +75%% catch-up XP and no field points"), Caught.XPDelta),
        Caught.XPDelta == 175 && Caught.FieldPoints == 0 && XP(Victim) == 175);
    FLDCommittedDeath OwnCamp;
    OwnCamp.Key = {Mode->MatchContext.LedgerMatch, {ELDVictimKind::CampMember, FGuid::NewGuid(), 1}};
    OwnCamp.CreditOwner = Victim;
    OwnCamp.RewardBasis.RewardDefinitionId = FName(*Catalog->Get().Monsters[0].Id);
    OwnCamp.RewardBasis.bCreditOwnerEligibleAtDeath = true;
    OwnCamp.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
    LDProgression::FRewardAmounts CampBase;
    GrowthTestReason(*this, TEXT("The camp reward derives"),
        LDProgression::MonsterKillReward(*Catalog, OwnCamp.RewardBasis.RewardDefinitionId, 0, CampBase), ELDGrowthReason::None);
    const int64 CampCatchupBp = LDProgression::CatchupXPBp(Tuning, Growth->LevelsBehindMedian(Victim));
    FLDRewardReceipt CampReceipt;
    if (!Settle(OwnCamp, CampReceipt)) { return false; }
    TestTrue(FString::Printf(TEXT("The victim's own camp kill pays %lld = %lld + its catch-up"), CampReceipt.XPDelta, CampBase.XP),
        CampReceipt.Outcome == ELDRewardOutcome::Granted && CampCatchupBp > 0
        && CampReceipt.XPDelta == CampBase.XP + CampBase.XP * CampCatchupBp / 10000);
    // The killer reaches the top level before the final, so its final kill pays points while the assisters still level.
    const uint8 TopLevel = uint8(Catalog->Get().Progression.MaxLevel);
    if (!TestTrue(TEXT("The killer reaches the top level on a map event"), Field(Killer, 5, 20000, Ahead)
        && Development->FindBuild(Killer)->Level >= TopLevel)) { return false; }

    FLDTimelineParameters TimelineParameters;
    TArray<FLDTimelineEvent> TimelineEvents;
    if (!TestTrue(TEXT("Create a timeline for the final field"),
        FLDTimelineParameters::FromContent(Tuning, TimelineParameters, Error)
        && Mode->Timeline.Begin(TimelineParameters, 0, Error)
        && Mode->Timeline.Advance(Mode->Timeline.NextDueMs(), true, true, TimelineEvents, Error)
        && Mode->Timeline.Advance(Mode->Timeline.NextDueMs(), true, true, TimelineEvents, Error)
        && Mode->Timeline.DevSkipToFinalRest(Mode->Timeline.MakeView(Mode->MatchContext.Generation, 1).FieldStartedAtMs,
            TimelineEvents, Error)
        && Mode->Timeline.Advance(Mode->Timeline.NextDueMs(), true, true, TimelineEvents, Error)))
    { AddError(Error); return false; }

    const int64 KillerXPBeforeFinal = XP(Killer);
    const int64 A1XPBeforeFinal = XP(A1);
    const int64 A2XPBeforeFinal = XP(A2);
    const bool bA1Top = Development->FindBuild(A1)->Level >= TopLevel;
    const bool bA2Top = Development->FindBuild(A2)->Level >= TopLevel;
    const FLDCommittedDeath FinalDeath = ContenderDeath(16, {A1, A2});
    const int64 KillerPointsBeforeFinal = Development->FindBuild(Killer)->AwardedPoints;
    const int64 A1PointsBeforeFinal = Development->FindBuild(A1)->AwardedPoints;
    const int64 A2PointsBeforeFinal = Development->FindBuild(A2)->AwardedPoints;
    uint8 KillsBeforeFinal[4];
    FMemory::Memcpy(KillsBeforeFinal, Development->FindProgression(Killer)->PvPKillsInSegment, sizeof(KillsBeforeFinal));
    if (!TestTrue(TEXT("The approved final kill pays attribute points"), Tuning.ShowdownKillPoints > 0)) { return false; }
    FLDRewardReceipt FinalReceipt;
    if (!Settle(FinalDeath, FinalReceipt)) { return false; }
    TestTrue(FString::Printf(TEXT("A final-field kill pays the top-level killer %lld attribute points and no XP"),
        Tuning.ShowdownKillPoints),
        FinalReceipt.Outcome == ELDRewardOutcome::Granted && FinalReceipt.Recipient == Killer && FinalReceipt.XPDelta == 0
        && XP(Killer) == KillerXPBeforeFinal
        && Development->FindBuild(Killer)->AwardedPoints == KillerPointsBeforeFinal + Tuning.ShowdownKillPoints);
    const auto AssistPaid = [&](const FGuid& Who, bool bTop, int64 XPBefore, int64 PointsBefore)
    {
        const FLDRewardShareReceipt* Part = FinalReceipt.Assists.FindByPredicate(
            [&](const FLDRewardShareReceipt& Each) { return Each.Recipient == Who; });
        return Part && (bTop ? Part->XPDelta == 0 && XP(Who) == XPBefore
                && Development->FindBuild(Who)->AwardedPoints == PointsBefore + Tuning.AssistPoints
            : Part->XPDelta > 0 && XP(Who) == XPBefore + Part->XPDelta);
    };
    TestTrue(TEXT("Each final-field assister takes its XP share below the top level, REWARD.AssistPoints at it"),
        FinalReceipt.Assists.Num() == 2 && AssistPaid(A1, bA1Top, A1XPBeforeFinal, A1PointsBeforeFinal)
        && AssistPaid(A2, bA2Top, A2XPBeforeFinal, A2PointsBeforeFinal));
    const int64 BeforeFinalDeath = TotalXP();
    TestTrue(TEXT("The final kill never counts toward the field's per-segment kill points"),
        FMemory::Memcmp(KillsBeforeFinal, Development->FindProgression(Killer)->PvPKillsInSegment, sizeof(KillsBeforeFinal)) == 0);
    if (!Settle(FinalDeath, Replay)) { return false; }
    TestTrue(TEXT("A final-field death replay returns its receipt and pays the points only once"),
        Replay.Outcome == ELDRewardOutcome::Granted && Replay.Recipient == Killer && TotalXP() == BeforeFinalDeath
        && Development->FindBuild(Killer)->AwardedPoints == KillerPointsBeforeFinal + Tuning.ShowdownKillPoints);
    ELDRewardOutcome FieldOutcome = ELDRewardOutcome::Granted;
    ELDGrowthReason FieldReason = ELDGrowthReason::None;
    FLDRewardReceipt FieldReceipt;
    ++StepAtMs;
    if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) != ELDCommitReject::None
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards,
            [&](const FLDGameplayWritePermit& Permit)
            {
                FieldOutcome = Growth->CommitFieldReward(Killer, TEXT("airdrop"), 1, 1, ELDFieldRewardKind::BuildDraw,
                    Permit, FieldReceipt, FieldReason);
                return true;
            }, Error)
        || !Mode->FinishAuthorityStep(*Driver, Error))
    { AddError(Error); return false; }
    TestTrue(TEXT("A late final-field map reward cannot grant XP or components"),
        FieldOutcome == ELDRewardOutcome::PermanentlyRejected && FieldReason == ELDGrowthReason::PhaseClosed
        && TotalXP() == BeforeFinalDeath);
    // A full final spray is the one map reward the final pays: attribute points, no XP, once per emblem.
    ELDRewardOutcome SprayOutcome = ELDRewardOutcome::None, ReplayOutcome = ELDRewardOutcome::None;
    ELDGrowthReason SprayReason = ELDGrowthReason::None, ReplayReason = ELDGrowthReason::None;
    FLDRewardReceipt SprayReceipt, SprayReplay;
    ++StepAtMs;
    if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) != ELDCommitReject::None
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards,
            [&](const FLDGameplayWritePermit& Permit)
            {
                SprayOutcome = Growth->CommitFieldReward(Killer, TEXT("final_spray"), 1, 0, ELDFieldRewardKind::FinalSpray,
                    Permit, SprayReceipt, SprayReason);
                ReplayOutcome = Growth->CommitFieldReward(Killer, TEXT("final_spray"), 1, 0, ELDFieldRewardKind::FinalSpray,
                    Permit, SprayReplay, ReplayReason);
                return true;
            }, Error)
        || !Mode->FinishAuthorityStep(*Driver, Error))
    { AddError(Error); return false; }
    TestTrue(TEXT("A full final spray pays its attribute points and no XP"),
        SprayOutcome == ELDRewardOutcome::Granted && SprayReceipt.FieldResult == ELDFieldRewardResult::Points
        && SprayReceipt.XPDelta == 0 && TotalXP() == BeforeFinalDeath);
    TestTrue(TEXT("The same emblem's spray reward never pays twice"),
        ReplayOutcome == ELDRewardOutcome::PermanentlyRejected && ReplayReason == ELDGrowthReason::FieldRewardDuplicate);
    return true;
}


// ---- Spec §6 P2 card rules (pure LDProgression over the approved catalog) ----
namespace GrowthCardTests
{
// A field contender in the death wait: every own build command is open (a living one only allocates points).
LDProgression::FBuildContext Live()
{
    LDProgression::FBuildContext Context;
    Context.Stage = LDProgression::EMatchStage::Live;
    Context.LifePhase = ELDLifePhase::Dead;
    return Context;
}

// A progression with Count queued level-up offers and the free rerolls.
FLDProgressionState Queued(const FLDDemoContentDefinitions& Content, int32 Count)
{
    FLDProgressionState Out;
    Out.CardRerollsGranted = Content.Parameters.Cards.FreeRerolls;
    uint16 First = 0, Last = 0;
    LDProgression::QueueCardOffers(Out, ELDCardOfferSource::LevelUp, Count, First, Last);
    return Out;
}

FLDGrowthBuild Learned(const FLDDemoContentDefinitions& Content, uint8 Level)
{
    // StartBuild puts Q's default (the single-target delivery) in place.
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Level;
    LDProgression::NormalizeBuild(Build);
    return Build;
}

const FGuid Secret(0x289, 1, 2, 3), Contender(0x289, 4, 5, 6);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsInstallCheckTest, "Lockdown.Rules.Growth.Cards.InstallCheck",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsInstallCheckTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // The rule fixture registers no display text: the HUD names the cards by their stable ids (and reports that once per id).
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0, false);
    // The HUD reports each id once per process, so an earlier test may already have reported the card ids: an id no
    // other test reads makes the expected report occur whatever the test order.
    FString ProbeText;
    LDHUD::ContentText(&Content, TEXT("growth_install_check_probe"), false, ProbeText);
    const FLDGrowthBuild Start = Learned(Content, 10);
    const FLDLearnedActive* Q = Start.Actives.FindByPredicate([](const FLDLearnedActive& Active) { return Active.Slot == 0; });
    if (!TestNotNull(TEXT("Q holds its default crafted blank"), Q)) { return false; }
    const FLDDemoAbilityDefinition* Host = Content.Abilities.FindByPredicate([Q](const FLDDemoAbilityDefinition& Row) { return FName(*Row.Id) == Q->Id; });
    if (!TestNotNull(TEXT("Q's blank row"), Host)) { return false; }
    const ELDDemoTargetMode Mode = Host->Target.Mode;
    FLDCardTarget OnQ;
    OnQ.Kind = ELDCardTargetKind::Skill;
    OnQ.Active = Q->Id;
    const auto Fits = [Mode](const FLDDemoCardDefinition& Row) { return Row.Form == ELDCardForm::Build && LDSkillCraft::Fits(Mode, Row) && Row.ChooseElements.IsEmpty(); };
    const auto Lacks = [&](const FLDDemoCardDefinition& Row)
    {
        const FLDDemoCardDefinition* One[] = {&Row};
        return (Row.RequiresMask & ~LDSkillCraft::Provided(Mode, Host->Values, One)) != 0;
    };
    // The server's answer is the check's: ApplyInstallCard returns CheckInstall's reason for a received copy.
    const auto Try = [&](const FLDGrowthBuild& Before, FName Id, LDProgression::FInstallCheck& Check, FLDGrowthBuild& After)
    {
        FLDGrowthBuild With = Before;
        uint16 Serial = 0;
        LDProgression::ReceiveCard(Content, With, Id, 0, Serial);
        Check = LDProgression::CheckInstall(Content, With, Id, OnQ, Serial);
        return LDProgression::ApplyInstallCard(Content, With, Serial, OnQ, Live(), After);
    };
    // The HUD reads the published view of the same build.
    const auto View = [&Content](const FLDGrowthBuild& Build)
    {
        FLDProgressionView Out;
        Out.bValid = true;
        Out.Level = Build.Level;
        Out.CardCapacity = LDProgression::CardCapacity(Content.Parameters, Build.Level);
        for (const FLDLearnedActive& Active : Build.Actives)
        {
            FLDActiveSlotView& Slot = Out.Actives.AddDefaulted_GetRef();
            Slot.DefinitionId = Active.Id;
            Slot.Slot = Active.Slot;
        }
        for (const FLDCardInstance& Card : Build.Cards)
        {
            FLDCardInstanceView& Shown = Out.Cards.AddDefaulted_GetRef();
            Shown.Serial = Card.Serial;
            Shown.DefinitionId = Card.Id;
            Shown.Target.Kind = Card.Target.Kind;
            Shown.Target.Active = Card.Target.Active;
            Shown.Target.Element = Card.Target.Element;
        }
        return Out;
    };
    const auto QRow = [](const LDHUD::FCraftPreview& Preview) { return Preview.Slots.FindByPredicate([](const LDHUD::FCraftSlotPreview& Row) { return Row.Slot == 0; }); };
    FLDOpponentSelf Self;
    Self.Level = Start.Level;
    Self.CardCapacity = LDProgression::CardCapacity(Content.Parameters, Start.Level);
    FLDOpponentActive& SelfQ = Self.Actives.AddDefaulted_GetRef();
    SelfQ.DefinitionId = Q->Id.ToString();
    SelfQ.Slot = 0;
    bool bGood = true;

    // A plain card fits: the preview lists the skill's cost once it is on, and the AI takes it.
    const FLDDemoCardDefinition* Plain = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row)
        { return Fits(Row) && !Lacks(Row); });
    if (TestNotNull(TEXT("A plain build card fits Q"), Plain))
    {
        LDProgression::FInstallCheck Check;
        FLDGrowthBuild After;
        bGood &= GrowthTestReason(*this, TEXT("The plain card installs"), Try(Start, FName(*Plain->Id), Check, After), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("and the check says it fits, with its composed cost"), Check.Fit == LDProgression::EInstallFit::Fits && Check.CostP2 > 0);
        const LDHUD::FCraftPreview Preview = LDHUD::CraftPreview(FName(*Plain->Id), View(Start), &Content, LDHUD::FCardStats(), LDHUD::FSlotKeys());
        const LDHUD::FCraftSlotPreview* Row = QRow(Preview);
        bGood &= TestTrue(TEXT("The preview knows Q's cost after the install; its line shows only what changes"), Row && Row->Fit == LDHUD::ECraftFit::Fits
            && !Row->After.IsEmpty() && !Row->Line().Contains(Row->After) && !Row->Line().Contains(TEXT("装上后")));
        FLDCardTarget AIHost;
        double Gain = 0;
        bGood &= TestTrue(TEXT("The AI may put it on Q"), LDOpponentPolicy::BuildCardGain(Self, *Catalog, Plain->Id, AIHost, Gain) && AIHost.Active == Q->Id);
    }

    // A card whose required host terms the skill lacks: refused with the missing terms, by the server, the HUD and the AI.
    const FLDDemoCardDefinition* Needy = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row) { return Fits(Row) && Lacks(Row); });
    if (TestNotNull(TEXT("A build card requires a term Q's blank lacks"), Needy))
    {
        LDProgression::FInstallCheck Check;
        FLDGrowthBuild After;
        bGood &= GrowthTestReason(*this, TEXT("The server refuses it"), Try(Start, FName(*Needy->Id), Check, After), ELDGrowthReason::InvalidTarget);
        const FLDDemoCardDefinition* Self1[] = {Needy};
        bGood &= TestTrue(TEXT("for the terms it requires"), Check.Fit == LDProgression::EInstallFit::MissingTerms
            && Check.MissingTerms == (Needy->RequiresMask & ~LDSkillCraft::Provided(Mode, Host->Values, Self1)) && Check.Broken.IsNone());
        const LDHUD::FCraftPreview Preview = LDHUD::CraftPreview(FName(*Needy->Id), View(Start), &Content, LDHUD::FCardStats(), LDHUD::FSlotKeys());
        const LDHUD::FCraftSlotPreview* Row = QRow(Preview);
        bGood &= TestTrue(TEXT("The preview names the missing terms"), Row && Row->Fit == LDHUD::ECraftFit::Terms && Row->Reason.StartsWith(TEXT("缺少")));
        FLDCardTarget AIHost;
        double Gain = 0;
        bGood &= TestFalse(TEXT("The AI does not put it on Q"), LDOpponentPolicy::BuildCardGain(Self, *Catalog, Needy->Id, AIHost, Gain));
    }

    // Product decision 2026-12: cards that once shared a single-copy key stack (血契 beside 梭哈, a second copy of either): each
    // installs on the server, and the HUD preview says it fits.
    const auto CardOf = [&Content](const TCHAR* Id) { return Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoCardDefinition* First = CardOf(TEXT("build_blood_pact"));
    const FLDDemoCardDefinition* Second = CardOf(TEXT("build_all_in"));
    if (TestTrue(TEXT("血契 and 梭哈 fit Q"), First && Second && Fits(*First) && Fits(*Second) && !Lacks(*First)))
    {
        LDProgression::FInstallCheck Check;
        FLDGrowthBuild WithFirst, WithBoth, After;
        bGood &= GrowthTestReason(*this, TEXT("血契 installs"), Try(Start, FName(*First->Id), Check, WithFirst), ELDGrowthReason::None);
        const LDHUD::FCraftPreview Preview = LDHUD::CraftPreview(FName(*Second->Id), View(WithFirst), &Content, LDHUD::FCardStats(), LDHUD::FSlotKeys());
        const LDHUD::FCraftSlotPreview* Row = QRow(Preview);
        bGood &= TestTrue(TEXT("The preview says 梭哈 fits beside it"), Row && Row->Fit == LDHUD::ECraftFit::Fits);
        bGood &= GrowthTestReason(*this, TEXT("梭哈 installs beside it"), Try(WithFirst, FName(*Second->Id), Check, WithBoth), ELDGrowthReason::None);
        bGood &= GrowthTestReason(*this, TEXT("and a second 血契 too"), Try(WithBoth, FName(*First->Id), Check, After), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("each check fits"), Check.Fit == LDProgression::EInstallFit::Fits);
    }

    // A skill winding up refuses the change (BuildChangeTouchesWindup): the player is told so, not an unknown reason.
    bGood &= TestFalse(TEXT("SkillWindingUp has its own line"), LDHUD::GrowthReasonText(ELDGrowthReason::SkillWindingUp).StartsWith(TEXT("未知原因")));

    // Product decision 2026-12: copies of a momentum-cost card stack past a full bar: the copy still installs, and the part of
    // the cost past the bar becomes cooldown (the one formula, LDSkillCraft::OverBarMs).
    const FLDDemoCardDefinition* Costly = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row)
        { return Fits(Row) && !Lacks(Row) && LDSkillCraft::MomentumCostP2(Row) > 0; });
    if (TestNotNull(TEXT("A build card costs momentum"), Costly))
    {
        FLDGrowthBuild Stack = Start;
        LDProgression::FInstallCheck Check;
        for (int32 Copy = 0; Copy < 64; ++Copy)
        {
            uint16 Serial = 0;
            LDProgression::ReceiveCard(Content, Stack, FName(*Costly->Id), 0, Serial);
            Check = LDProgression::CheckInstall(Content, Stack, FName(*Costly->Id), OnQ, Serial);
            if (Check.Fit != LDProgression::EInstallFit::Fits && Check.Fit != LDProgression::EInstallFit::Full) { break; }
            // Past the capacity too: only the cost matters here.
            Stack.FindCard(Serial)->Target = OnQ;
            if (Check.CostP2 > Content.Parameters.Momentum.MaxP2) { break; }
        }
        bGood &= TestTrue(TEXT("A copy past the bar still installs"), (Check.Fit == LDProgression::EInstallFit::Fits
            || Check.Fit == LDProgression::EInstallFit::Full) && Check.CostP2 > Content.Parameters.Momentum.MaxP2);
        bGood &= TestTrue(TEXT("and its excess becomes cooldown"),
            LDSkillCraft::OverBarMs(Check.CostP2, Content.Parameters.Momentum.MaxP2, Content.Parameters.Milestone)
                == LDMilestones::InstallmentMs(Content.Parameters.Milestone, Check.CostP2 - Content.Parameters.Momentum.MaxP2)
            && LDSkillCraft::OverBarMs(Check.CostP2, Content.Parameters.Momentum.MaxP2, Content.Parameters.Milestone) > 0);
    }
    {
        // An installed card moves to another skill in one commit; naming its own place again, or a move with a replacement, is refused.
        // W holds the same delivery as Q, so any card Q takes W takes too.
        FLDGrowthBuild TwoSlots = Start;
        if (!TwoSlots.Actives.ContainsByPredicate([](const FLDLearnedActive& Active) { return Active.Slot == 1; }))
        {
            FLDLearnedActive& Added = TwoSlots.Actives.AddDefaulted_GetRef();
            Added.Id = LDProgression::CraftedRow(Content, 1, Mode);Added.Slot = 1;
            TwoSlots.SlotCount = FMath::Max<uint8>(TwoSlots.SlotCount, 2);
        }
        const FLDLearnedActive* W = TwoSlots.Actives.FindByPredicate([](const FLDLearnedActive& Active) { return Active.Slot == 1; });
        const FLDDemoCardDefinition* Both = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row)
            { return Fits(Row) && !Lacks(Row) && Row.RequiresMask == 0; });
        if (TestNotNull(TEXT("W holds a crafted row"), W) && !W->Id.IsNone() && TestNotNull(TEXT("A build card both Q and W take"), Both))
        {
            FLDCardTarget OnW;OnW.Kind = ELDCardTargetKind::Skill;OnW.Active = W->Id;
            FLDGrowthBuild Placed;LDProgression::FInstallCheck Check;
            bGood &= TestEqual(TEXT("It goes on Q"), Try(TwoSlots, FName(*Both->Id), Check, Placed), ELDGrowthReason::None);
            const uint16 Serial = Placed.Cards.Last().Serial;
            FLDGrowthBuild Moved;
            bGood &= TestEqual(TEXT("Moving it to W is one commit"),
                LDProgression::ApplyInstallCard(Content, Placed, Serial, OnW, Live(), Moved), ELDGrowthReason::None);
            bGood &= TestTrue(TEXT("It sits on W afterwards"), Moved.FindCard(Serial) && Moved.FindCard(Serial)->Target == OnW);
            bGood &= TestEqual(TEXT("Its own place again is no move"),
                LDProgression::ApplyInstallCard(Content, Placed, Serial, OnQ, Live(), Moved), ELDGrowthReason::AlreadyInstalled);
        }
    }
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsOfferTest, "Lockdown.Rules.Growth.Cards.Offer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsOfferTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDGrowthBuild Build = Learned(Content, 3);
    // Spec §6.4: three distinct cards, fixed by the seed, weighted x2 toward the build's vocabulary.
    TArray<FName> Options, Again;
    bool bGood = GrowthTestReason(*this, TEXT("An offer draws"), LDProgression::DrawCardOffer(Content, Build, 3, 7, 0, Options),
        ELDGrowthReason::None);
    LDProgression::DrawCardOffer(Content, Build, 3, 7, 0, Again);
    bGood &= TestTrue(TEXT("Three distinct cards, fixed by the seed"), Options.Num() == 3 && TSet<FName>(Options).Num() == 3 && Options == Again);
    // No rarity: every card draws at the same base weight, x VocabWeight for one shared vocabulary key, x1.5 that for two.
    const uint32 Vocab = LDProgression::BuildVocab(Content, Build);
    const int64 VocabBp = Content.Parameters.Cards.VocabWeightBp;
    int32 Checked = 0, Wrong = 0, SharedCards = 0;
    for (const FLDDemoCardDefinition& Row : Content.Cards)
    {
        if (!LDProgression::HasValidSkillHost(Content, Build, FName(*Row.Id))) { continue; }
        const int32 Overlap = FMath::CountBits(Row.VocabMask & Vocab);
        const int64 Expected = Overlap >= 2 ? VocabBp * 3 / 2 : Overlap == 1 ? VocabBp : 10000;
        Wrong += LDProgression::CardDrawWeight(Content, Build, Row, Vocab, VocabBp) != Expected;
        SharedCards += Overlap > 0;
        ++Checked;
    }
    bGood &= TestTrue(FString::Printf(TEXT("Each card's draw weight is its vocabulary weight alone (%d of %d wrong, %d sharing)"),
        Wrong, Checked, SharedCards), Vocab != 0 && VocabBp > 10000 && SharedCards > 0 && Checked > SharedCards && Wrong == 0);
    // A build whose only skill is the targeted delivery never draws a build card that delivery cannot carry (a fan).
    {
        // Q's default is the single-target delivery.
        FLDGrowthBuild SingleTarget = LDProgression::StartBuild(Content);
        bool bDrewAreaCard = false;
        for (uint64 Seed = 1; Seed <= 250; ++Seed)
        {
            TArray<FName> Filtered;
            LDProgression::DrawCardOffer(Content, SingleTarget, 3, Seed, 0, Filtered);
            bDrewAreaCard |= Filtered.Contains(FName(TEXT("build_fan_shot")));
        }
        bGood &= TestFalse(TEXT("Build cards no learned skill can carry are zero-weighted out of level-up offers"), bDrewAreaCard);
    }
    // The head is drawn once.
    bool bDrawn = true;
    FLDProgressionState Ready = Queued(Content, 2);
    LDProgression::RefreshCardOffer(Content, Build, Ready, Secret, Contender, bDrawn);
    const FGuid FirstOffer = Ready.CardOffer.IsSet() ? Ready.CardOffer->OfferId : FGuid();
    LDProgression::RefreshCardOffer(Content, Build, Ready, Secret, Contender, bDrawn);
    bGood &= TestTrue(TEXT("The head is drawn once; a current offer is never redrawn"), !bDrawn && Ready.CardOffer.IsSet()
        && Ready.CardOffer->OfferId == FirstOffer && Ready.CardOffer->Ordinal == 1 && Ready.CardQueue.Num() == 2
        && Ready.BankedOffers.Num() == 1 && Ready.BankedOffers[0].Ordinal == 2);
    // Taking a card resolves the head; the next offer follows.
    FLDGrowthBuild Out;
    FLDProgressionState After;
    LDProgression::FCardPickOutcome Outcome;
    const FName Taken = Ready.CardOffer->Options[0];
    bGood &= GrowthTestReason(*this, TEXT("Taking a card"), LDProgression::ApplyPickCard(Content, Build, Ready, FirstOffer, Taken, false,
        FLDCardTarget(), Live(), Out, After, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The card goes to the library, the offer resolves and the banked one moves up"), Out.Cards.Num() == 1
        && Out.Cards[0].Id == Taken && !Out.Cards[0].IsInstalled() && After.CardOffer.IsSet() && After.CardOffer->Ordinal == 2
        && After.BankedOffers.IsEmpty() && After.CardQueue.Num() == 1 && Outcome.Serial == 1);
    LDProgression::RefreshCardOffer(Content, Out, After, Secret, Contender, bDrawn);
    bGood &= TestTrue(TEXT("Nothing is left to draw"), !bDrawn && After.CardOffer.IsSet() && After.CardOffer->Ordinal == 2);
    // Skipping resolves the offer and awards CARDS.SkipPoints stat points.
    FLDProgressionState Skipped;
    FLDGrowthBuild SkippedBuild;
    bGood &= GrowthTestReason(*this, TEXT("Skipping the offer"), LDProgression::ApplySkipCards(Content, Out, After, After.CardOffer->OfferId,
        Live(), SkippedBuild, Skipped), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("A skip resolves the offer and awards its stat points"), !Skipped.CardOffer.IsSet() && Skipped.CardQueue.IsEmpty()
        && Skipped.CardRerollsGranted == After.CardRerollsGranted
        && SkippedBuild.AwardedPoints == Out.AwardedPoints + Content.Parameters.Cards.SkipPoints);
    bGood &= GrowthTestReason(*this, TEXT("Taking a card outside the offer"), LDProgression::ApplyPickCard(Content, Out, After,
        After.CardOffer->OfferId, FName(TEXT("card_missing")), false, FLDCardTarget(), Live(), Out, Skipped, Outcome),
        ELDGrowthReason::NotInOffer);
    bGood &= GrowthTestReason(*this, TEXT("Taking from a resolved offer"), LDProgression::ApplyPickCard(Content, Build, Ready, FGuid(9, 9, 9, 9),
        Taken, false, FLDCardTarget(), Live(), Out, Skipped, Outcome), ELDGrowthReason::NoCardOffer);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsBankedTest, "Lockdown.Rules.Growth.Cards.Banked",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsBankedTest::RunTest(const FString& Parameters)
{
    // Every banked offer is drawn when it is queued, so all batches show at once; any of them can be taken or rerolled,
    // and one resolving leaves the others (and their ordinals and options) in queue order.
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDGrowthBuild Build = Learned(Content, 3);
    FLDProgressionState Bank = Queued(Content, 4);
    bool bDrawn = false;
    LDProgression::RefreshCardOffer(Content, Build, Bank, Secret, Contender, bDrawn);
    bool bGood = TestTrue(TEXT("All four batches are drawn: the head and three banked"), bDrawn && Bank.CardOffer.IsSet()
        && Bank.BankedOffers.Num() == 3 && Bank.CardQueue.Num() == 4);
    if (!bGood) { return false; }
    TSet<FGuid> Ids{Bank.CardOffer->OfferId};
    for (int32 Index = 0; Index < Bank.BankedOffers.Num(); ++Index)
    {
        bGood &= TestEqual(FString::Printf(TEXT("Banked %d keeps its ordinal"), Index), int32(Bank.BankedOffers[Index].Ordinal), Index + 2);
        bGood &= TestEqual(FString::Printf(TEXT("Banked %d has three options"), Index), Bank.BankedOffers[Index].Options.Num(), 3);
        bGood &= TestEqual(FString::Printf(TEXT("Banked %d names the level it was drawn at"), Index), int32(Bank.BankedOffers[Index].Level), int32(Build.Level));
        Ids.Add(Bank.BankedOffers[Index].OfferId);
    }
    bGood &= TestEqual(TEXT("Each batch has its own id"), Ids.Num(), 4);
    // Taking from the third batch leaves the head and the others.
    const FLDCardOfferState Third = Bank.BankedOffers[1];
    FLDGrowthBuild Out;
    FLDProgressionState After;
    LDProgression::FCardPickOutcome Outcome;
    bGood &= GrowthTestReason(*this, TEXT("Taking from a banked batch"), LDProgression::ApplyPickCard(Content, Build, Bank, Third.OfferId,
        Third.Options[0], false, FLDCardTarget(), Live(), Out, After, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Only that batch resolves"), After.CardOffer->OfferId == Bank.CardOffer->OfferId && After.BankedOffers.Num() == 2
        && After.BankedOffers[0].Ordinal == 2 && After.BankedOffers[1].Ordinal == 4 && After.CardQueue.Num() == 3
        && Out.Cards.Num() == 1 && Out.Cards[0].OfferOrdinal == 3);
    LDProgression::RefreshCardOffer(Content, Out, After, Secret, Contender, bDrawn);
    bGood &= TestFalse(TEXT("Nothing is redrawn"), bDrawn);
    // A banked batch rerolls in its own place.
    FLDProgressionState Rerolled;
    const FGuid Last = After.BankedOffers[1].OfferId;
    bGood &= GrowthTestReason(*this, TEXT("Rerolling a banked batch"), LDProgression::ApplyRerollCards(Content, Out, After, Last, Secret,
        Contender, Live(), Rerolled), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The reroll replaces that batch only"), Rerolled.CardOffer->OfferId == After.CardOffer->OfferId
        && Rerolled.BankedOffers[0].OfferId == After.BankedOffers[0].OfferId && Rerolled.BankedOffers[1].OfferId != Last
        && Rerolled.BankedOffers[1].Ordinal == 4 && LDProgression::CardRerollsLeft(Rerolled) == LDProgression::CardRerollsLeft(After) - 1);
    // A newly queued offer is drawn at the end.
    uint16 First = 0, LastOrdinal = 0;
    LDProgression::QueueCardOffers(Rerolled, ELDCardOfferSource::PvPKill, 1, First, LastOrdinal);
    LDProgression::RefreshCardOffer(Content, Out, Rerolled, Secret, Contender, bDrawn);
    bGood &= TestTrue(TEXT("A new batch is drawn at the end with the next ordinal"), bDrawn && Rerolled.BankedOffers.Num() == 3
        && Rerolled.BankedOffers.Last().Ordinal == LastOrdinal && Rerolled.BankedOffers.Last().Source == ELDCardOfferSource::PvPKill);
    // Taking the head moves the first banked batch up.
    FLDProgressionState Headless;
    FLDGrowthBuild HeadBuild;
    bGood &= GrowthTestReason(*this, TEXT("Taking the head"), LDProgression::ApplyPickCard(Content, Out, Rerolled, Rerolled.CardOffer->OfferId,
        Rerolled.CardOffer->Options[0], false, FLDCardTarget(), Live(), HeadBuild, Headless, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The first banked batch becomes the head"), Headless.CardOffer.IsSet()
        && Headless.CardOffer->OfferId == Rerolled.BankedOffers[0].OfferId && Headless.BankedOffers.Num() == 2);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsRerollTest, "Lockdown.Rules.Growth.Cards.Reroll",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsRerollTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDGrowthBuild Build = Learned(Content, 3);
    FLDProgressionState Progression = Queued(Content, 1);
    bool bDrawn = false;
    LDProgression::RefreshCardOffer(Content, Build, Progression, Secret, Contender, bDrawn);
    if (!TestTrue(TEXT("An offer is current"), bDrawn)) { return false; }
    bool bGood = TestEqual(TEXT("Three free rerolls at match start"), LDProgression::CardRerollsLeft(Progression), 3);
    // Spec §4.4: the n-th reroll of one offer draws from its own seed with the weights of n rerolls; a new offer starts at none.
    const auto DrawnAs = [&](const FLDCardOfferState& Offer, uint32 Rerolls)
    {
        TArray<FName> Expected;
        return LDProgression::DrawCardOfferForSource(Content, Build, Offer.Source,
            LDProgression::CardOfferSeed(Secret, Contender, Offer.Ordinal, Rerolls), Rerolls, Expected) == ELDGrowthReason::None
            && Offer.Rerolls == Rerolls && Offer.Options == Expected;
    };
    bGood &= TestTrue(TEXT("A new offer draws with no reroll's fade"), DrawnAs(*Progression.CardOffer, 0));
    TSet<FName> Seen(Progression.CardOffer->Options);
    for (int32 Reroll = 1; Reroll <= 3; ++Reroll)
    {
        FLDProgressionState Out;
        const FGuid Before = Progression.CardOffer->OfferId;
        bGood &= GrowthTestReason(*this, FString::Printf(TEXT("Reroll %d"), Reroll), LDProgression::ApplyRerollCards(Content, Build,
            Progression, Before, Secret, Contender, Live(), Out), ELDGrowthReason::None);
        bGood &= TestTrue(FString::Printf(TEXT("Reroll %d spends one and draws a new offer of three"), Reroll),
            Out.CardOffer.IsSet() && Out.CardOffer->OfferId != Before && Out.CardOffer->Options.Num() == 3
            && Out.CardOffer->Revision > Progression.CardOffer->Revision && LDProgression::CardRerollsLeft(Out) == 3 - Reroll);
        bGood &= TestTrue(FString::Printf(TEXT("Reroll %d draws with the weights of %d rerolls"), Reroll, Reroll),
            Out.CardOffer.IsSet() && DrawnAs(*Out.CardOffer, uint32(Reroll)));
        Seen.Append(Out.CardOffer->Options);
        Progression = Out;
    }
    bGood &= TestTrue(TEXT("Rerolls show other cards"), Seen.Num() > 3);
    FLDProgressionState Out;
    bGood &= GrowthTestReason(*this, TEXT("No reroll left"), LDProgression::ApplyRerollCards(Content, Build, Progression,
        Progression.CardOffer->OfferId, Secret, Contender, Live(), Out), ELDGrowthReason::NoReroll);
    // Each mid-match rest grants one more (LDGrowthDirector::GrantRestRerolls adds CARDS.RerollsPerRest).
    Progression.CardRerollsGranted += Content.Parameters.Cards.RerollsPerRest;
    bGood &= TestEqual(TEXT("One more per rest"), Content.Parameters.Cards.RerollsPerRest, 1)
        && GrowthTestReason(*this, TEXT("A rest reroll"), LDProgression::ApplyRerollCards(Content, Build, Progression,
            Progression.CardOffer->OfferId, Secret, Contender, Live(), Out), ELDGrowthReason::None);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsDuplicatesTest, "Lockdown.Rules.Growth.Cards.Duplicates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsDuplicatesTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // Spec §6.1: copies of one card are separate cards; each takes its own slot and any number may sit on one place.
    FLDGrowthBuild Build = Learned(Content, 6);
    uint16 A = 0, B = 0, C = 0;
    bool bGood = GrowthTestReason(*this, TEXT("Receiving a copy"), LDProgression::ReceiveCard(Content, Build, TEXT("build_blaze"), 2, A),
        ELDGrowthReason::None);
    LDProgression::ReceiveCard(Content, Build, TEXT("build_blaze"), 3, B);
    LDProgression::ReceiveCard(Content, Build, TEXT("build_blaze"), 4, C);
    bGood &= TestTrue(TEXT("Each copy has its own serial"), A == 1 && B == 2 && C == 3 && Build.Cards.Num() == 3);
    FLDCardTarget Elbow;
    Elbow.Kind = ELDCardTargetKind::Skill;
    Elbow.Active = TEXT("craft_q_targeted");
    FLDGrowthBuild One, Two, Three;
    bGood &= GrowthTestReason(*this, TEXT("The first copy on the skill"), LDProgression::ApplyInstallCard(Content, Build, A, Elbow, Live(), One),
        ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("The second copy on the same skill"), LDProgression::ApplyInstallCard(Content, One, B, Elbow, Live(), Two),
        ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("The third copy on the same skill"), LDProgression::ApplyInstallCard(Content, Two, C, Elbow, Live(), Three),
        ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Three copies take three slots on one place; no column cap"), LDProgression::InstalledCards(Content, Three) == 3
        && LDProgression::ValidateBuild(Content, Three) == ELDGrowthReason::None);
    FLDGrowthBuild Again;
    bGood &= GrowthTestReason(*this, TEXT("An installed copy is not installed again"),
        LDProgression::ApplyInstallCard(Content, Three, A, Elbow, Live(), Again), ELDGrowthReason::AlreadyInstalled);
    // Different forms side by side: no form excludes another; the basic attack's cards sit on the body.
    uint16 Basic = 0, Body = 0;
    LDProgression::ReceiveCard(Content, Three, TEXT("card_third_breath"), 5, Basic);
    LDProgression::ReceiveCard(Content, Three, TEXT("card_hang_on"), 6, Body);
    FLDCardTarget OnBody, OnDash;
    OnBody.Kind = ELDCardTargetKind::Body;
    OnDash.Kind = ELDCardTargetKind::Dash;
    FLDGrowthBuild Mixed, Wrong;
    bGood &= GrowthTestReason(*this, TEXT("A basic attack's card on the body beside the skill copies"), LDProgression::ApplyInstallCard(Content,
        Three, Basic, OnBody, Live(), Mixed), ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("A body card on the dash is refused"), LDProgression::ApplyInstallCard(Content, Mixed, Body, OnDash,
        Live(), Wrong), ELDGrowthReason::InvalidTarget);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsCapacityTest, "Lockdown.Rules.Growth.Cards.Capacity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsCapacityTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // 6 slots at level 1, then one more every level: 21 at level 16.
    bool bGood = TestTrue(TEXT("Capacity 6 / 7 / 8 / 12 / 18 / 21 at levels 1 / 2 / 3 / 7 / 13 / 16"),
        LDProgression::CardCapacity(Content.Parameters, 1) == 6 && LDProgression::CardCapacity(Content.Parameters, 2) == 7
        && LDProgression::CardCapacity(Content.Parameters, 3) == 8 && LDProgression::CardCapacity(Content.Parameters, 7) == 12
        && LDProgression::CardCapacity(Content.Parameters, 13) == 18 && LDProgression::CardCapacity(Content.Parameters, 16) == 21);
    FLDGrowthBuild Build = Learned(Content, 1);
    FLDCardTarget OnBody;
    OnBody.Kind = ELDCardTargetKind::Body;
    for (int32 Index = 0; Index < 7; ++Index)
    {
        uint16 Serial = 0;
        LDProgression::ReceiveCard(Content, Build, TEXT("card_hang_on"), uint16(Index + 2), Serial);
    }
    FLDGrowthBuild Out;
    for (uint16 Serial = 1; Serial <= 6; ++Serial)
    {
        bGood &= GrowthTestReason(*this, FString::Printf(TEXT("Copy %u fits"), Serial),
            LDProgression::ApplyInstallCard(Content, Build, Serial, OnBody, Live(), Out), ELDGrowthReason::None);
        Build = Out;
    }
    bGood &= GrowthTestReason(*this, TEXT("The seventh at level 1 is refused"),
        LDProgression::ApplyInstallCard(Content, Build, 7, OnBody, Live(), Out), ELDGrowthReason::WorkshopFull);
    bGood &= TestEqual(TEXT("A refused install changes nothing"), LDProgression::InstalledCards(Content, Out), 6);
    TArray<uint16> Swapped;
    bGood &= GrowthTestReason(*this, TEXT("A full workshop swaps one card for another"),
        LDProgression::ApplyInstallCard(Content, Build, 7, OnBody, Live(), Out, 1, &Swapped), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The replaced card goes back to the library"), Swapped == TArray<uint16>({1}) && !Out.FindCard(1)->IsInstalled()
        && Out.FindCard(7)->IsInstalled() && LDProgression::InstalledCards(Content, Out) == 6);
    FLDGrowthBuild Freed;
    bGood &= GrowthTestReason(*this, TEXT("An uninstall frees a slot"), LDProgression::ApplyUninstallCard(Content, Build, 6, Live(), Freed),
        ELDGrowthReason::None) && GrowthTestReason(*this, TEXT("The freed slot takes the next card"),
        LDProgression::ApplyInstallCard(Content, Freed, 7, OnBody, Live(), Out), ELDGrowthReason::None);
    FLDGrowthBuild Over = Build;
    Over.FindCard(7)->Target = OnBody;
    bGood &= GrowthTestReason(*this, TEXT("A stored build past its capacity is invalid"), LDProgression::ValidateBuild(Content, Over),
        ELDGrowthReason::DataInvalid);
    Over.Level = 2;
    bGood &= GrowthTestReason(*this, TEXT("Level 2 holds seven"), LDProgression::ValidateBuild(Content, Over), ELDGrowthReason::None);
    return bGood;
}

// The outlet for unused cards: a library card sells for CARDS.SellPoints stat points, three trade for a build-card offer; installed cards
// and a living field contender are refused.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsSellTradeTest, "Lockdown.Rules.Growth.Cards.SellTrade",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsSellTradeTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Build = Learned(Content, 1);
    for (int32 Index = 0; Index < 6; ++Index)
    {
        uint16 Serial = 0;
        LDProgression::ReceiveCard(Content, Build, TEXT("card_hang_on"), uint16(Index + 2), Serial);
    }
    FLDCardTarget OnBody;
    OnBody.Kind = ELDCardTargetKind::Body;
    FLDGrowthBuild Installed;
    bool bGood = GrowthTestReason(*this, TEXT("Card 1 goes on the body"),
        LDProgression::ApplyInstallCard(Content, Build, 1, OnBody, Live(), Installed), ELDGrowthReason::None);
    FLDGrowthBuild Sold;
    bGood &= GrowthTestReason(*this, TEXT("An installed card is not sold"),
        LDProgression::ApplySellCard(Content, Installed, {1}, Live(), Sold), ELDGrowthReason::AlreadyInstalled);
    bGood &= GrowthTestReason(*this, TEXT("Nothing is not a sale"),
        LDProgression::ApplySellCard(Content, Installed, {}, Live(), Sold), ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(*this, TEXT("A repeated card is not sold twice"),
        LDProgression::ApplySellCard(Content, Installed, {2, 2}, Live(), Sold), ELDGrowthReason::InvalidRequest);
    LDProgression::FBuildContext Alive = Live();
    Alive.LifePhase = ELDLifePhase::Alive;
    bGood &= GrowthTestReason(*this, TEXT("A living field contender does not sell"),
        LDProgression::ApplySellCard(Content, Installed, {2}, Alive, Sold), ELDGrowthReason::FieldBuild);
    bGood &= GrowthTestReason(*this, TEXT("Two library cards sell together"),
        LDProgression::ApplySellCard(Content, Installed, {2, 3}, Live(), Sold), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("They leave the build for CARDS.SellPoints awarded points each"), !Sold.FindCard(2) && !Sold.FindCard(3)
        && Sold.AwardedPoints == Installed.AwardedPoints + 2 * int64(Content.Parameters.Cards.SellPoints));
    {
        // Spec §3.13 undo: the sale the commit recorded brings the cards back and takes its points again.
        FLDGrowthBuild Recorded = Sold;
        Recorded.Undo.Kind = ELDBuildCommandKind::SellCard;
        Recorded.Undo.Life = 1;
        Recorded.Undo.Points = 2 * int64(Content.Parameters.Cards.SellPoints);
        Recorded.Undo.Sold = {*Installed.FindCard(2), *Installed.FindCard(3)};
        const FLDProgressionState NoShop;
        FLDGrowthBuild Back;
        FLDProgressionState BackProgression;
        bGood &= GrowthTestReason(*this, TEXT("Undoing the sale"),
            LDProgression::ApplyUndo(Content, Recorded, NoShop, 1, Live(), Back, BackProgression), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("The cards come back with their serials and the points leave"), Back.FindCard(2) && Back.FindCard(3)
            && !Back.FindCard(2)->IsInstalled() && Back.Cards.Num() == Installed.Cards.Num() && Back.AwardedPoints == Installed.AwardedPoints
            && Back.Undo.Kind == ELDBuildCommandKind::None);
        bGood &= GrowthTestReason(*this, TEXT("Not by a living field contender"),
            LDProgression::ApplyUndo(Content, Recorded, NoShop, 1, Alive, Back, BackProgression), ELDGrowthReason::FieldBuild);
        FLDGrowthBuild Spent = Recorded;
        int64 Free = 0;
        LDProgression::UnspentPoints(Content, Recorded, 0, Free);
        Spent.StatPoints[0] += int32(Free);
        bGood &= GrowthTestReason(*this, TEXT("Not once the sale's points are spent"),
            LDProgression::ApplyUndo(Content, Spent, NoShop, 1, Live(), Back, BackProgression), ELDGrowthReason::NotEnoughPoints);
    }

    const FLDProgressionState Empty;
    FLDGrowthBuild Traded;
    FLDProgressionState After;
    bGood &= GrowthTestReason(*this, TEXT("Two cards are not a trade"),
        LDProgression::ApplyTradeCards(Content, Sold, Empty, {4, 5}, Live(), Traded, After), ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(*this, TEXT("A repeated card is not a trade"),
        LDProgression::ApplyTradeCards(Content, Sold, Empty, {4, 4, 5}, Live(), Traded, After), ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(*this, TEXT("An installed card is not traded"),
        LDProgression::ApplyTradeCards(Content, Sold, Empty, {1, 4, 5}, Live(), Traded, After), ELDGrowthReason::AlreadyInstalled);
    bGood &= GrowthTestReason(*this, TEXT("A sold card is gone"),
        LDProgression::ApplyTradeCards(Content, Sold, Empty, {2, 4, 5}, Live(), Traded, After), ELDGrowthReason::NotOwned);
    bGood &= GrowthTestReason(*this, TEXT("Three library cards trade"),
        LDProgression::ApplyTradeCards(Content, Sold, Empty, {4, 5, 6}, Live(), Traded, After), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("They leave the build and one build-card offer is queued"),
        !Traded.FindCard(4) && !Traded.FindCard(5) && !Traded.FindCard(6) && Traded.FindCard(1)
        && After.CardQueue == TArray<ELDCardOfferSource>({ELDCardOfferSource::BuildCard}));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDevBreakoutPresetsTest, "Lockdown.Rules.Dev.BreakoutPresets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDevBreakoutPresetsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // The card library's fully available builds (issue #402 §5), each an AI goal, then the DEV build styles, none an AI goal;
    // each a valid max-level build that Combat projects with every card installed.
    const TArray<FLDBreakoutPreset>& All = LDBreakoutPresets::All();
    static const TCHAR* const Expected[] = {TEXT("breakout_blood_bull"), TEXT("breakout_foreman"), TEXT("breakout_boxer"),
        TEXT("breakout_brain_engine"), TEXT("breakout_reactor"), TEXT("breakout_trapper"), TEXT("breakout_skirmisher"),
        TEXT("breakout_counter"), TEXT("breakout_bowler"), TEXT("breakout_wall_kicker"), TEXT("breakout_tape_layer"),
        TEXT("breakout_lock_maker"), TEXT("breakout_charger"), TEXT("breakout_wrecker")};
    constexpr int32 Goals = 9;
    bool bGood = TestEqual(TEXT("Nine samples and five build styles"), All.Num(), int32(UE_ARRAY_COUNT(Expected)));
    for (int32 Index = 0; bGood && Index < All.Num(); ++Index)
    {
        bGood &= TestTrue(FString::Printf(TEXT("%s in order, an AI goal only among the samples"), Expected[Index]),
            FString(All[Index].Id) == Expected[Index] && All[Index].bAIGoal == (Index < Goals));
    }
    TSet<FString> Ids;
    for (const FLDBreakoutPreset& Preset : All)
    {
        Ids.Add(Preset.Id);
        FLDGrowthBuild Build;
        int64 XP = 0;
        FString Error;
        if (!TestTrue(FString::Printf(TEXT("%s builds: %s"), Preset.Id, *Error), LDBreakoutPresets::Build(Content, Preset, Build, XP, Error)))
        {
            bGood = false;
            continue;
        }
        bGood &= TestTrue(FString::Printf(TEXT("%s: a valid build at the top level with every card installed"), Preset.Id),
            LDProgression::ValidateBuild(Content, Build) == ELDGrowthReason::None && Build.Level == Content.Progression.MaxLevel
            && LDProgression::InstalledCards(Content, Build) == Preset.Cards.Num() && Build.Actives.Num() == Preset.Skills.Num()
            && LDProgression::InstalledCards(Content, Build) <= LDProgression::CardCapacity(Content.Parameters, Build.Level));
        const FLDAttributeProjectionResult Projected = LDCombatSourceRules::ProjectBuildInput(
            LDProgression::CombatProjectionInput(&Content, Build), *Catalog);
        bGood &= TestTrue(FString::Printf(TEXT("%s: Combat projects it"), Preset.Id), Projected.IsSuccess()
            && Projected.Value->InstalledCards.Num() == Preset.Cards.Num());
        bGood &= TestTrue(FString::Printf(TEXT("%s: found by id and owns its cards"), Preset.Id),
            LDBreakoutPresets::Find(FName(Preset.Id)) == &Preset && Algo::AllOf(Preset.Cards, [&Preset](const FLDBreakoutCard& Card)
            { return LDBreakoutPresets::HasCard(Preset, FName(Card.Card)); }));
    }
    bGood &= TestEqual(TEXT("Distinct sample ids"), Ids.Num(), All.Num());
    bGood &= TestNull(TEXT("An unknown sample is absent"), LDBreakoutPresets::Find(FName(TEXT("breakout_missing"))));
    return bGood;
}

// Skill crafting: a slot holds one crafted delivery row of its own (the slot is the skill), placed and changed by SetDelivery.
namespace GrowthDeliveryTests
{
const FName QTargeted(TEXT("craft_q_targeted")), QGround(TEXT("craft_q_ground")), QSelf(TEXT("craft_q_self")),
    WGround(TEXT("craft_w_ground")), WSelf(TEXT("craft_w_self")), EDirectional(TEXT("craft_e_directional")), Blaze(TEXT("build_blaze"));

// A build whose rests opened Slots slots (1: R0 only, 2: through R1, 3: through R2).
FLDGrowthBuild Holding(const FLDDemoContentDefinitions& Content, uint8 Slots, std::initializer_list<TPair<FName, uint8>> Rows)
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = 1;
    Build.SlotCount = Slots;
    Build.Actives.Reset();
    for (const TPair<FName, uint8>& Row : Rows) { Build.Actives.Add({Row.Key, Row.Value}); }
    LDProgression::NormalizeBuild(Build);
    return Build;
}

ELDGrowthReason Set(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, uint8 Slot, FName Delivery,
    FLDGrowthBuild& Out, FName& Replaced, TArray<uint16>& Reclaimed)
{
    return LDProgression::ApplySetDelivery(Content, Build, Slot, Delivery, GrowthCardTests::Live(), Out, Replaced, Reclaimed);
}

bool SameActives(const FLDGrowthBuild& A, const FLDGrowthBuild& B)
{
    if (A.Actives.Num() != B.Actives.Num()) { return false; }
    for (int32 Index = 0; Index < A.Actives.Num(); ++Index)
    {
        if (A.Actives[Index].Id != B.Actives[Index].Id || A.Actives[Index].Slot != B.Actives[Index].Slot) { return false; }
    }
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliverySlotsTest, "Lockdown.Rules.Growth.Delivery.Slots",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliverySlotsTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Out;
    FName Replaced;
    TArray<uint16> Reclaimed;
    // R0 opens Q, R1 W and R2 E (SlotCount); the level never opens a slot.
    bool bGood = TestTrue(TEXT("Slots open with the rests (1 / 2 / 3)"),
        LDProgression::UnlockedSlots(Content, Holding(Content, 1, {})) == 1 && LDProgression::UnlockedSlots(Content, Holding(Content, 2, {})) == 2
        && LDProgression::UnlockedSlots(Content, Holding(Content, 3, {})) == 3);
    // The same delivery sits in two slots as two skills, each its own row.
    const FLDGrowthBuild Q = Holding(Content, 2, {{QGround, 0}});
    bGood &= GrowthTestReason(*this, TEXT("Ground into the empty unlocked W while Q is ground"),
        Set(Content, Q, 1, WGround, Out, Replaced, Reclaimed), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Q and W both hold the ground delivery, each its own slot's row"),
        Out.Actives.Num() == 2 && Out.Actives[0].Id == QGround && Out.Actives[0].Slot == 0 && Out.Actives[1].Id == WGround
        && Out.Actives[1].Slot == 1 && Replaced.IsNone() && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("A stored row outside its own slot is invalid"),
        LDProgression::ValidateBuild(Content, Holding(Content, 2, {{QGround, 1}})), ELDGrowthReason::DataInvalid);
    // Refusals.
    bGood &= GrowthTestReason(*this, TEXT("Another slot's row is refused"), Set(Content, Q, 1, QSelf, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidOption);
    bGood &= GrowthTestReason(*this, TEXT("An unknown row is no delivery"),
        Set(Content, Q, 1, FName(TEXT("craft_unknown")), Out, Replaced, Reclaimed), ELDGrowthReason::InvalidOption);
    bGood &= GrowthTestReason(*this, TEXT("The row already in the slot is refused"), Set(Content, Q, 0, QGround, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidOption);
    bGood &= GrowthTestReason(*this, TEXT("A slot outside Q/W/E is refused"), Set(Content, Q, 3, WGround, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(*this, TEXT("An empty slot no rest has opened is refused"),
        Set(Content, Holding(Content, 2, {{QGround, 0}, {WGround, 1}}), 2, EDirectional, Out, Replaced, Reclaimed),
        ELDGrowthReason::SlotLocked);
    LDProgression::FBuildContext Closed;
    Closed.LifePhase = ELDLifePhase::Alive;
    bGood &= GrowthTestReason(*this, TEXT("SetDelivery is closed when learning is"),
        LDProgression::ApplySetDelivery(Content, Q, 1, WGround, Closed, Out, Replaced, Reclaimed), ELDGrowthReason::PhaseClosed);
    bGood &= TestTrue(TEXT("A refusal leaves the build unchanged"), SameActives(Out, Q));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliverySwapTest, "Lockdown.Rules.Growth.Delivery.Swap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliverySwapTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Build = Holding(Content, 1, {{QTargeted, 0}});
    uint16 Serial = 0;
    FLDGrowthBuild Out;
    FLDCardTarget OnQ;
    OnQ.Kind = ELDCardTargetKind::Skill;
    OnQ.Active = QTargeted;
    bool bGood = GrowthTestReason(*this, TEXT("A build card goes into the library"), LDProgression::ReceiveCard(Content, Build, Blaze, 0, Serial),
        ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("The build card installs on Q"),
        LDProgression::ApplyInstallCard(Content, Build, Serial, OnQ, GrowthCardTests::Live(), Out), ELDGrowthReason::None);
    Build = Out;
    FName Replaced;
    TArray<uint16> Reclaimed;
    bGood &= GrowthTestReason(*this, TEXT("Q changes its delivery to ground"), Set(Content, Build, 0, QGround, Out, Replaced, Reclaimed),
        ELDGrowthReason::None);
    const FLDCardInstance* Card = Out.FindCard(Serial);
    bGood &= TestTrue(TEXT("The slot keeps its skill under the new row and names the row it held"),
        Out.Actives.Num() == 1 && Out.Actives[0].Id == QGround && Out.Actives[0].Slot == 0 && Replaced == QTargeted);
    bGood &= TestTrue(TEXT("The fitting build card moves onto the new delivery"),
        Card && Card->Target.Kind == ELDCardTargetKind::Skill && Card->Target.Active == QGround && Reclaimed.IsEmpty()
        && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliveryDefaultTest, "Lockdown.Rules.Growth.Delivery.DefaultLoadout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliveryDefaultTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    bool bGood = TestTrue(TEXT("The default loadout is Q targeted, W ground, E directional"),
        LDProgression::DefaultDelivery(Content, 0) == QTargeted && LDProgression::DefaultDelivery(Content, 1) == WGround
        && LDProgression::DefaultDelivery(Content, 2) == EDirectional && LDProgression::DefaultDelivery(Content, 3).IsNone());
    const FLDDemoAbilityDefinition* Row = Content.Abilities.FindByPredicate(
        [](const FLDDemoAbilityDefinition& Ability) { return FName(*Ability.Id) == QTargeted; });
    bGood &= TestTrue(TEXT("The default blank is castable bare: it carries its own damage and a cost the bar holds"),
        Row && Row->CooldownFamily == TEXT("cd_craft_q") && Row->Values.MomentumCostP2 <= Content.Parameters.Momentum.MaxP2
        && !Row->Values.Effects.IsEmpty());
    // The match starts with Q's default; every newly opened empty slot takes its own default, a held slot keeps its row.
    const FLDGrowthBuild Start = LDProgression::StartBuild(Content);
    bGood &= TestTrue(TEXT("The match starts with Q's default delivery only"),
        Start.Actives.Num() == 1 && Start.Actives[0].Id == QTargeted && Start.Actives[0].Slot == 0);
    FLDGrowthBuild Opened = Holding(Content, 3, {{QGround, 0}, {WSelf, 1}});
    bGood &= GrowthTestReason(*this, TEXT("Opening the slots of R2"), LDProgression::OpenSlots(Content, Opened), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Only the empty E takes its default; Q and W keep their rows"),
        Opened.Actives.Num() == 3 && Opened.Actives[0].Id == QGround && Opened.Actives[1].Id == WSelf && Opened.Actives[2].Id == EDirectional
        && LDProgression::ValidateBuild(Content, Opened) == ELDGrowthReason::None);
    FLDGrowthBuild Early = Holding(Content, 2, {});
    bGood &= GrowthTestReason(*this, TEXT("Opening the slots of R1"), LDProgression::OpenSlots(Content, Early), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("R1 opens Q and W, not E"),
        Early.Actives.Num() == 2 && Early.Actives[0].Id == QTargeted && Early.Actives[1].Id == WGround);
    return bGood;
}

// 攻击/非攻击 (SetNonAttack): the same gate as SetDelivery; to 非攻击 the cards that need the damage term go back to the library
// and no longer install on the slot, the others stay; back to 攻击 nothing goes back and they install again. The toggle stays
// with the slot when its delivery changes, reaches Combat's build input, and a change of it touches a skill winding up.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliveryNonAttackTest, "Lockdown.Rules.Growth.Delivery.NonAttack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliveryNonAttackTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FName Brain(TEXT("build_quick_brain"));
    FLDGrowthBuild Build = Holding(Content, 1, {{QTargeted, 0}});
    FLDCardTarget OnQ;
    OnQ.Kind = ELDCardTargetKind::Skill;
    OnQ.Active = QTargeted;
    bool bGood = true;
    TArray<uint16> Serials;
    for (const FName Card : {Blaze, Brain, Brain})
    {
        uint16 Serial = 0;
        FLDGrowthBuild Installed;
        bGood &= GrowthTestReason(*this, TEXT("A card goes into the library"), LDProgression::ReceiveCard(Content, Build, Card, 0, Serial),
            ELDGrowthReason::None);
        bGood &= GrowthTestReason(*this, TEXT("and installs on the attacking Q"),
            LDProgression::ApplyInstallCard(Content, Build, Serial, OnQ, GrowthCardTests::Live(), Installed), ELDGrowthReason::None);
        Build = Installed;
        Serials.Add(Serial);
    }
    if (!bGood || Serials.Num() != 3) { return false; }

    // The gate: a living contender on the field is refused, a rest or the death wait is open.
    LDProgression::FBuildContext Field, Rest;
    Field.Stage = LDProgression::EMatchStage::Live;
    Field.LifePhase = ELDLifePhase::Alive;
    Rest.Stage = LDProgression::EMatchStage::Rest;
    Rest.LifePhase = ELDLifePhase::Alive;
    FLDGrowthBuild Out;
    TArray<uint16> Reclaimed;
    bGood &= GrowthTestReason(*this, TEXT("A living contender on the field cannot switch"),
        LDProgression::ApplySetNonAttack(Content, Build, 0, true, Field, Out, Reclaimed), ELDGrowthReason::FieldBuild);
    bGood &= TestTrue(TEXT("and nothing changes"), !Out.Actives[0].bNonAttack && Reclaimed.IsEmpty() && Out.FindCard(Serials[1])->IsInstalled());
    bGood &= GrowthTestReason(*this, TEXT("A slot outside Q/W/E is refused"),
        LDProgression::ApplySetNonAttack(Content, Build, 3, true, Rest, Out, Reclaimed), ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(*this, TEXT("A locked slot is refused"),
        LDProgression::ApplySetNonAttack(Content, Build, 1, true, Rest, Out, Reclaimed), ELDGrowthReason::SlotLocked);
    bGood &= GrowthTestReason(*this, TEXT("The toggle it already holds is refused"),
        LDProgression::ApplySetNonAttack(Content, Build, 0, false, Rest, Out, Reclaimed), ELDGrowthReason::InvalidOption);

    // To 非攻击 in the death wait: the cards that need damage go back, the others stay.
    bGood &= GrowthTestReason(*this, TEXT("Q turns 非攻击 in the death wait"),
        LDProgression::ApplySetNonAttack(Content, Build, 0, true, GrowthCardTests::Live(), Out, Reclaimed), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The slot holds 非攻击"), Out.Actives[0].bNonAttack && LDProgression::IsNonAttack(Out, QTargeted)
        && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Both damage-requiring cards go back, the burn card stays"),
        Reclaimed == TArray<uint16>({Serials[1], Serials[2]}) && Out.FindCard(Serials[0])->IsInstalled()
        && !Out.FindCard(Serials[1])->IsInstalled() && !Out.FindCard(Serials[2])->IsInstalled());
    const LDProgression::FInstallCheck Refused = LDProgression::CheckInstall(Content, Out, Brain, OnQ, Serials[1]);
    bGood &= TestTrue(TEXT("A damage-requiring card no longer installs there"), Refused.Fit == LDProgression::EInstallFit::MissingTerms
        && (Refused.MissingTerms & uint16(1u << uint8(ELDSkillClause::Damage))) != 0);
    bGood &= TestTrue(TEXT("Combat's build input carries the toggle"),
        LDProgression::CombatProjectionInput(&Content, Out).Actives.ContainsByPredicate([](const FLDLearnedActiveValue& Active)
        { return Active.Entry == ELDCombatEntry::Q && Active.bNonAttack; }));
    bGood &= TestTrue(TEXT("Switching the toggle touches the skill winding up"),
        LDCombatSourceRules::TouchesSkill(LDProgression::CombatProjectionInput(&Content, Build), [&]()
        {
            FLDGrowthBuild Toggled = Build;
            Toggled.Actives[0].bNonAttack = true;
            return LDProgression::CombatProjectionInput(&Content, Toggled);
        }(), ELDCombatEntry::Q, QTargeted));

    // The toggle stays with the slot when its delivery changes.
    FLDGrowthBuild Moved;
    FName Replaced;
    TArray<uint16> MovedBack;
    bGood &= GrowthTestReason(*this, TEXT("The 非攻击 Q changes its delivery"), Set(Content, Out, 0, QGround, Moved, Replaced, MovedBack),
        ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("and stays 非攻击"), Moved.Actives[0].Id == QGround && Moved.Actives[0].bNonAttack);

    // Back to 攻击: nothing goes back and the damage card installs again.
    FLDGrowthBuild Back;
    bGood &= GrowthTestReason(*this, TEXT("Q turns back to 攻击 in a rest"),
        LDProgression::ApplySetNonAttack(Content, Out, 0, false, Rest, Back, Reclaimed), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Switching back reclaims nothing"), !Back.Actives[0].bNonAttack && Reclaimed.IsEmpty()
        && Back.FindCard(Serials[0])->IsInstalled());
    bGood &= TestTrue(TEXT("The damage-requiring card installs again"),
        LDProgression::CheckInstall(Content, Back, Brain, OnQ, Serials[1]).Fit == LDProgression::EInstallFit::Fits);
    return bGood;
}

// Each mid-match rest grants its REST.BuildOffers and REST.MechanismOffers build-card offers under the world permit the timeline enters the rest with.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthRestOffersTest, "Lockdown.Rules.Growth.RestOffers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthRestOffersTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(*this, Catalog)) { return false; }
    const FGuid A(0xB7, 0, 0, 0x10), B(0xB7, 0, 0, 0x20);
    const TArray<FGuid> Roster = {A, B};
    FString Error;
    FLDGrowthTestAuthority Auth;
    if (!Auth.Open(*this, TEXT("Isolated rest world"), 6, Catalog, Roster, Error)) { return false; }
    UWorld* World = Auth.Fixture.World;
    ALDGameMode* Mode = Auth.Mode;
    ALDCombatDirector* Driver = Auth.Driver;
    ALDDevelopmentDirector* Development = Auth.Development;
    World->Tick(LEVELTICK_TimeOnly, .025f);
    const FLDProgressionState Before = *Development->FindProgression(A);
    const bool Ran = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, 1) == ELDCommitReject::None
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::RespawnsAndWorld,
            [&](const FLDGameplayWritePermit& Permit) { return Development->GrantRestOffers(Permit, Error); }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error);
    if (!TestTrue(TEXT("The rest offers commit under the rest's world permit"), Ran)) { AddError(Error); return false; }
    const FLDProgressionState& After = *Development->FindProgression(A);
    TArray<ELDCardOfferSource> Sources(After.CardQueue);
    if (After.CardOffer.IsSet()) { Sources.Add(After.CardOffer->Source); }
    for (const FLDCardOfferState& Banked : After.BankedOffers) { Sources.Add(Banked.Source); }
    const int32 RestOffers = Catalog->Get().Parameters.Cards.RestBuildOffers + Catalog->Get().Parameters.Cards.RestMechanismOffers;
    TestTrue(TEXT("Each contender earns its rest and mechanism offers"), After.CardOffersEarned == Before.CardOffersEarned + RestOffers
        && Sources.Contains(ELDCardOfferSource::Rest) && Sources.Contains(ELDCardOfferSource::RestMechanism)
        && After.Revision > Before.Revision && Development->FindProgression(B)->CardOffersEarned == Before.CardOffersEarned + RestOffers);
    return true;
}

// Playtest 0.17.0: 20+ single-point refunds. A Shift press on a stat's add or take-back moves up to five points, never past
// what it may move (the free points to add, the allocated ones to refund, the staged ones to undo); a plain press moves one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDStatShiftStepTest, "Lockdown.Rules.Growth.StatShiftStep",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDStatShiftStepTest::RunTest(const FString& Parameters)
{
    bool bGood = true;
    bGood &= TestEqual(TEXT("A plain press moves one point"), LDStatSteps::ModifierStep(false, 12), 1);
    bGood &= TestEqual(TEXT("Shift moves five"), LDStatSteps::ModifierStep(true, 12), 5);
    bGood &= TestEqual(TEXT("Shift never moves past the points it may move"), LDStatSteps::ModifierStep(true, 3), 3);
    bGood &= TestEqual(TEXT("Exactly five is five"), LDStatSteps::ModifierStep(true, LDStatSteps::ShiftBurst), LDStatSteps::ShiftBurst);
    bGood &= TestTrue(TEXT("Nothing to move moves nothing"), LDStatSteps::ModifierStep(true, 0) == 0 && LDStatSteps::ModifierStep(false, 0) == 0
        && LDStatSteps::ModifierStep(true, -2) == 0);
    return bGood;
}

#endif // WITH_DEV_AUTOMATION_TESTS
