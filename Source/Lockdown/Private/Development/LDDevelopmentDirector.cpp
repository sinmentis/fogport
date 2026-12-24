#include "Development/LDDevelopmentDirector.h"
#include "Core/LDLog.h"

#include "AI/LDOpponentFrame.h"
#include "AI/LDOpponentPolicy.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDBreakoutPresets.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthDirector.h"
#include "Engine/World.h"
#include "Evaluation/LDEvaluationSeeds.h"
#include "Framework/LDBrawlRoster.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Development/LDDemoRuleset.h"

namespace
{
// The card target fields of a command, whitelisted and decoded; false when any of them is malformed.
bool DevelopmentDecodeCardTarget(const FLDBuildCommand& Command, FLDCardTarget& Out)
{
    Out = FLDCardTarget();
    if (!LDGrowthWire::IsKnownCardTarget(Command.CardTarget) || !LDGrowthWire::IsKnownElement(Command.Element)
        || !LDGrowthWire::DecodeOptional(Command.TargetDefinition, Out.Active))
    {
        Out = FLDCardTarget();
        return false;
    }
    Out.Kind = Command.CardTarget;
    Out.Element = Command.Element;
    return true;
}

bool DevelopmentBuildShapeValid(const FLDBuildCommand& Command, int32 StatCount)
{
    if (Command.Generation == 0 || Command.Life == 0 || Command.RequestId == 0 || Command.ExpectedBuildRevision == 0
        || !LDGrowthWire::IsBuildLifePhase(Command.ExpectedLifePhase) || !LDGrowthWire::IsKnownBuildKind(Command.Kind))
    {
        return false;
    }
    FName Decoded;
    FLDCardTarget Target;
    const bool bTarget = DevelopmentDecodeCardTarget(Command, Target);
    const bool bNoOffer = !Command.OfferId.IsValid() && Command.OfferRevision == 0 && Command.Option == FLDDefinitionWire();
    // The delivery and point kinds carry no card field; the card kinds no slot or point field.
    const bool bNoCard = !Command.bInstallIfPossible && Command.CardSerial == 0 && Command.ReplacingSerial == 0 && bTarget
        && Target.IsEmpty();
    const bool bNoActive = Command.PointCounts.IsEmpty() && Command.Slot == FLDBuildCommand::AnySlot;
    const bool bOfferNamed = Command.OfferId.IsValid() && Command.OfferRevision != 0;
    if ((Command.Kind != ELDBuildCommandKind::SellCard && Command.Kind != ELDBuildCommandKind::TradeCards
        && !Command.Serials.IsEmpty()) || (Command.Kind != ELDBuildCommandKind::SetNonAttack && Command.bNonAttack))
    {
        return false;
    }
    switch (Command.Kind)
    {
    // The slot and the crafted delivery row (Option); no offer rides along.
    case ELDBuildCommandKind::SetDelivery:
        return !Command.OfferId.IsValid() && Command.OfferRevision == 0 && Command.Option.Decode(Decoded) && Command.Slot < 3
            && Command.PointCounts.IsEmpty() && bNoCard;
    // The slot and the toggle (bNonAttack) only.
    case ELDBuildCommandKind::SetNonAttack:
        return bNoOffer && bNoCard && Command.PointCounts.IsEmpty() && Command.Slot < 3;
    case ELDBuildCommandKind::Respec:
    {
        // Everything back without counts; otherwise single points back, one count per stat (ApplyRespec checks them).
        int32 Total = 0;
        for (const uint8 Count : Command.PointCounts)
        {
            Total += Count;
        }
        return bNoOffer && bNoCard && Command.Slot == FLDBuildCommand::AnySlot
            && (Command.PointCounts.IsEmpty() || (Command.PointCounts.Num() == StatCount && Total >= 1));
    }
    // Spec §3.13: a shelf slot (or the build-card offer) of the stock revision OfferRevision; a refresh of that stock.
    case ELDBuildCommandKind::ShopBuy:
        return !Command.OfferId.IsValid() && Command.OfferRevision != 0 && Command.Option == FLDDefinitionWire()
            && Command.PointCounts.IsEmpty() && bNoCard
            && (Command.Slot < 8 || Command.Slot == FLDBuildCommand::ShopSkillPointSlot);
    case ELDBuildCommandKind::ShopRefresh:
        return !Command.OfferId.IsValid() && Command.OfferRevision != 0 && Command.Option == FLDDefinitionWire() && bNoActive && bNoCard;
    case ELDBuildCommandKind::AllocatePoints:
    {
        int32 Total = 0;
        for (const uint8 Count : Command.PointCounts)
        {
            Total += Count;
        }
        return bNoOffer && bNoCard && Command.Slot == FLDBuildCommand::AnySlot
            && Command.PointCounts.Num() == StatCount && Total >= 1;
    }
    case ELDBuildCommandKind::PickCard:
        // Without bInstallIfPossible the card only goes to the library, so no target rides along.
        return bOfferNamed && Command.Option.Decode(Decoded) && bNoActive && bTarget && Command.CardSerial == 0
            && Command.ReplacingSerial == 0 && (Command.bInstallIfPossible ? !Target.IsEmpty() : Target.IsEmpty());
    case ELDBuildCommandKind::SkipCards:
    case ELDBuildCommandKind::RerollCards:
        return bOfferNamed && Command.Option == FLDDefinitionWire() && bNoActive && bNoCard;
    case ELDBuildCommandKind::InstallCard:
        return bNoOffer && bNoActive && bTarget && !Target.IsEmpty() && Command.CardSerial != 0 && !Command.bInstallIfPossible
            && Command.ReplacingSerial != Command.CardSerial;
    case ELDBuildCommandKind::UninstallCard:
        return bNoOffer && bNoActive && bTarget && Target.IsEmpty() && Command.CardSerial != 0 && !Command.bInstallIfPossible
            && Command.ReplacingSerial == 0;
    case ELDBuildCommandKind::SellCard:
        return bNoOffer && bNoActive && bNoCard && !Command.Serials.IsEmpty();
    case ELDBuildCommandKind::TradeCards:
        return bNoOffer && bNoActive && bNoCard && Command.Serials.Num() == LDProgression::CardTradeCount;
    // Undo names nothing: it reverts the recorded step.
    case ELDBuildCommandKind::Undo:
        return bNoOffer && bNoActive && bNoCard;
    default:
        return false;
    }
}

bool DevelopmentIsCardKind(ELDBuildCommandKind Kind)
{
    return Kind == ELDBuildCommandKind::PickCard || Kind == ELDBuildCommandKind::SkipCards || Kind == ELDBuildCommandKind::RerollCards
        || Kind == ELDBuildCommandKind::InstallCard
        || Kind == ELDBuildCommandKind::UninstallCard || Kind == ELDBuildCommandKind::SellCard
        || Kind == ELDBuildCommandKind::TradeCards;
}

void DevelopmentFillHeader(FLDGrowthReceiptHeader& Header, const FLDBuildCommand& Command, const FLDPendingReceiptInfo& Info,
    ELDReceiptOutcome Outcome, ELDGrowthReason Reason, const FLDGameplayWritePermit* Permit)
{
    Header.Generation = Command.Generation;
    Header.Family = ELDGrowthFamily::Build;
    Header.RequestId = Command.RequestId;
    Header.OriginalLife = Info.OriginalLife;
    Header.OriginalLifePhase = Info.OriginalLifePhase;
    Header.Outcome = Outcome;
    Header.Reason = LDGrowthWire::Raw(Reason);
    Header.bHasCommitBatch = Permit != nullptr;
    Header.CommitBatch = Permit ? Permit->GetBoundary().BatchSerial : 0;
}

void DevelopmentFillCommand(FLDBuildReceipt& Receipt, const FLDBuildCommand& Command)
{
    Receipt.Kind = Command.Kind;
    Receipt.OfferId = Command.OfferId;
    FName Definition;
    if (DevelopmentIsCardKind(Command.Kind))
    {
        Receipt.CardSerial = Command.CardSerial;
        if (LDGrowthWire::DecodeOptional(Command.Option, Definition))
        {
            Receipt.CardId = Definition;
        }
        return;
    }
    if (Command.Kind == ELDBuildCommandKind::SetDelivery && Command.Option.Decode(Definition))
    {
        Receipt.DefinitionId = Definition;
    }
}

// Neither finalized nor applied: the Transactions dispatcher faults the authority boundary.
FLDBuildReceipt DevelopmentFaultReceipt(const FLDBuildCommand& Command, const FLDPendingReceiptInfo& Info)
{
    FLDBuildReceipt Receipt;
    DevelopmentFillHeader(Receipt.Header, Command, Info, ELDReceiptOutcome::Rejected, ELDGrowthReason::AuthorityFault, nullptr);
    DevelopmentFillCommand(Receipt, Command);
    return Receipt;
}

ELDGrowthReason DevelopmentCombatReason(ELDCombatPrepareError Error)
{
    switch (Error)
    {
    case ELDCombatPrepareError::NumericUnderflow: return ELDGrowthReason::NumericUnderflow;
    case ELDCombatPrepareError::NumericDomain: return ELDGrowthReason::NumericDomain;
    case ELDCombatPrepareError::StaleBuild: return ELDGrowthReason::BuildStale;
    case ELDCombatPrepareError::UnknownContender: return ELDGrowthReason::NotContender;
    case ELDCombatPrepareError::CapacityExceeded: return ELDGrowthReason::CapacityExceeded;
    case ELDCombatPrepareError::InvalidInput:
    case ELDCombatPrepareError::Catalog: return ELDGrowthReason::DataInvalid;
    case ELDCombatPrepareError::NotAuthority:
    case ELDCombatPrepareError::StaleMatch: return ELDGrowthReason::MatchClosed;
    case ELDCombatPrepareError::None: break;
    }
    // A failed prepare without a typed error is a broken Combat contract, never a success.
    return ELDGrowthReason::PrepareUnavailable;
}

FLDPrepareGrowthResult DevelopmentPrepareFailure(ELDGrowthReason Reason, const TCHAR* Message)
{
    FLDPrepareGrowthResult Result;
    Result.Reason = Reason;
    Result.Message = Message;
    return Result;
}

// Level, allocated points, learned actives (and their 攻击/非攻击 toggles) and installed cards are what Combat
// projects; blueprints, library cards and offers are not.
bool DevelopmentChangesCombat(const FLDGrowthBuild& Old, const FLDGrowthBuild& New)
{
    if (Old.Level != New.Level || Old.StatPoints != New.StatPoints || Old.Actives.Num() != New.Actives.Num())
    {
        return true;
    }
    for (int32 Index = 0; Index < Old.Actives.Num(); ++Index)
    {
        if (Old.Actives[Index].Id != New.Actives[Index].Id || Old.Actives[Index].Slot != New.Actives[Index].Slot
            || Old.Actives[Index].bNonAttack != New.Actives[Index].bNonAttack)
        {
            return true;
        }
    }
    const auto Installed = [](const FLDGrowthBuild& Build)
    {
        TArray<const FLDCardInstance*> Out;
        for (const FLDCardInstance& Card : Build.Cards)
        {
            if (Card.IsInstalled())
            {
                Out.Add(&Card);
            }
        }
        return Out;
    };
    const TArray<const FLDCardInstance*> OldInstalled = Installed(Old);
    const TArray<const FLDCardInstance*> NewInstalled = Installed(New);
    if (OldInstalled.Num() != NewInstalled.Num())
    {
        return true;
    }
    for (int32 Index = 0; Index < OldInstalled.Num(); ++Index)
    {
        if (OldInstalled[Index]->Serial != NewInstalled[Index]->Serial || OldInstalled[Index]->Id != NewInstalled[Index]->Id
            || !(OldInstalled[Index]->Target == NewInstalled[Index]->Target))
        {
            return true;
        }
    }
    return false;
}

FLDCardInstanceView DevelopmentCardView(const FLDCardInstance& Card)
{
    FLDCardInstanceView View;
    View.Serial = Card.Serial;
    View.DefinitionId = Card.Id;
    View.OfferOrdinal = Card.OfferOrdinal;
    View.Target.Kind = Card.Target.Kind;
    View.Target.Active = Card.Target.Active;
    View.Target.Element = Card.Target.Element;
    return View;
}

FString DevelopmentCardTargetText(const FLDCardTarget& Target)
{
    if (Target.IsEmpty()) { return TEXT("-"); }
    FString Text = LDLog::EnumName(Target.Kind);
    if (!Target.Active.IsNone()) { Text += TEXT(":") + Target.Active.ToString(); }
    if (Target.Element != ELDDemoElement::None) { Text += TEXT(":") + LDLog::EnumName(Target.Element); }
    return Text;
}

FString DevelopmentSerialsText(const TArray<uint16>& Serials)
{
    return Serials.IsEmpty() ? FString(TEXT("-")) : FString::JoinBy(Serials, TEXT(","), [](uint16 Serial) { return FString::FromInt(Serial); });
}

const TCHAR* DevelopmentSlotName(uint8 Slot)
{
    return Slot == 0 ? TEXT("Q") : Slot == 1 ? TEXT("W") : Slot == 2 ? TEXT("E") : TEXT("-");
}

FString DevelopmentPointsText(const TArray<uint8>& Counts)
{
    return FString::JoinBy(Counts, TEXT(","), [](uint8 Count) { return FString::FromInt(Count); });
}
}

ALDDevelopmentDirector::ALDDevelopmentDirector()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
}

ALDGameMode* ALDDevelopmentDirector::Mode() const
{
    UWorld* World = GetWorld();
    return World ? World->GetAuthGameMode<ALDGameMode>() : nullptr;
}

bool ALDDevelopmentDirector::BeginMatch(const FLDMatchContext& InMatch, const TArray<FGuid>& Roster,
    TSharedPtr<const FLDDemoContentSnapshot> InContent, FString& Error)
{
    Error.Reset();
    if (!InMatch.IsValid() || !InContent.IsValid())
    {
        Error = TEXT("Growth needs the current match and the approved Demo catalog.");
        return false;
    }
    if (Roster.IsEmpty())
    {
        Error = TEXT("Growth needs at least one locked roster contender.");
        return false;
    }
    TSet<FGuid> Seen;
    for (const FGuid& Id : Roster)
    {
        bool bDuplicate = false;
        Seen.Add(Id, &bDuplicate);
        if (!Id.IsValid() || bDuplicate)
        {
            Error = TEXT("Growth roster contenders must be valid and distinct.");
            return false;
        }
    }
    const FLDDemoContentDefinitions& Definitions = InContent->Get();
    uint8 StartLevel = 0;
    const ELDGrowthReason LevelReason = LDProgression::LevelForXP(Definitions.Progression, 0, StartLevel);
    if (LevelReason != ELDGrowthReason::None || StartLevel != 1)
    {
        Error = FString::Printf(TEXT("Growth progression table is invalid (%s); zero XP must be level 1."),
            LDGrowthWire::ReasonName(LevelReason));
        return false;
    }
    if (Definitions.Progression.ActiveSlots != 3 || Definitions.Stats.IsEmpty())
    {
        Error = TEXT("Growth requires exactly three active skill slots (Q/W/E) and the point-bought stats.");
        return false;
    }
    FLDGrowthBuild StartBuild = LDProgression::StartBuild(Definitions);
    // 淫人王 plan v2: every contender plays the whole brawl at BRAWL.Level with Q/W/E open and the level's points spread
    // evenly over the stats in design order (均衡加点); only the cards differ.
    int64 StartXP = 0;
    const bool bBrawl = LDRuleset::OfWorld(GetWorld()) == ELDRuleset::Brawl;
    if (bBrawl)
    {
        FLDBrawlRules BrawlRules;
        if (!LDDemoRuleset::LoadBrawlRules(BrawlRules, Error)) { return false; }
        if (BrawlRules.Level < 1 || BrawlRules.Level > Definitions.Progression.MaxLevel
            || !Definitions.Progression.XPThresholds.IsValidIndex(BrawlRules.Level - 1))
        {
            Error = TEXT("BRAWL.Level is outside the progression table.");
            return false;
        }
        StartBuild = LDProgression::StartBuild(Definitions, uint8(Definitions.Progression.ActiveSlots));
        StartBuild.Level = uint8(BrawlRules.Level);
        StartXP = Definitions.Progression.XPThresholds[BrawlRules.Level - 1];
        int64 Points = 0;
        if (LDProgression::EarnedPoints(Definitions, StartBuild.Level, StartXP, Points) != ELDGrowthReason::None
            || StartBuild.StatPoints.IsEmpty() || Points < 0)
        {
            Error = TEXT("The brawl level's points could not be derived.");
            return false;
        }
        for (int64 Point = 0; Point < Points; ++Point) { ++StartBuild.StatPoints[int32(Point % StartBuild.StatPoints.Num())]; }
        UE_LOG(LogLDGrowth, Display, TEXT("LD_BRAWL_BUILD level=%d xp=%lld points=%lld slots=%u"), BrawlRules.Level, StartXP, Points,
            uint32(StartBuild.SlotCount));
    }
    if (StartBuild.ActiveInSlot(0) == INDEX_NONE)
    {
        Error = TEXT("The approved catalog has no default Q delivery.");
        return false;
    }
    int64 OpeningPoints = 0;
    const ELDGrowthReason PointsReason = LDProgression::EarnedPoints(Definitions, 1, 0, OpeningPoints);
    if (PointsReason != ELDGrowthReason::None)
    {
        Error = FString::Printf(TEXT("Growth points parameters are invalid (%s)."), LDGrowthWire::ReasonName(PointsReason));
        return false;
    }
    // Spec §6.4: every card offer shows CARDS.OfferSize distinct cards; a catalog that cannot fill one refuses the match.
    if (Definitions.Parameters.Cards.OfferSize <= 0 || Definitions.Cards.Num() < Definitions.Parameters.Cards.OfferSize
        || LDProgression::CardCapacity(Definitions.Parameters, 1) <= 0)
    {
        Error = FString::Printf(TEXT("The approved catalog cannot fill a card offer: %d cards, offers of %d, capacity %d."),
            Definitions.Cards.Num(), Definitions.Parameters.Cards.OfferSize, LDProgression::CardCapacity(Definitions.Parameters, 1));
        return false;
    }
    TMap<FGuid, FRecord> NewRecords;
    NewRecords.Reserve(Roster.Num());
    for (const FGuid& Id : Roster)
    {
        FRecord& Record = NewRecords.Add(Id);
        Record.Build = StartBuild;
        Record.Progression.Revision = 1;
        Record.Progression.CumulativeXP = StartXP;
        // Spec §6.4: the R0 opening card offer and the match's free rerolls.
        uint16 First = 0, Last = 0;
        if (LDProgression::QueueCardOffers(Record.Progression, LDProgression::OpeningSource(Definitions), 1, First, Last) != ELDGrowthReason::None)
        {
            Error = TEXT("The opening card offer could not be queued.");
            return false;
        }
        Record.Progression.CardRerollsGranted = Definitions.Parameters.Cards.FreeRerolls;
        Record.CombatInstalled = FLDExpectedBuildVersions();
    }
    Match = InMatch;
    Content = MoveTemp(InContent);
    MatchSecret = FGuid::NewGuid();
#if WITH_DEV_AUTOMATION_TESTS
    // Build evaluation (-LDBuildEvaluation only): an armed Case replays every offer of this match.
    if (const FLDEvaluationSeeds* Seeds = LDEvaluationSeeds::Armed()) { MatchSecret = Seeds->MatchSecret; }
#endif
    Records = MoveTemp(NewRecords);
    PaidAwards.Reset();
    // The opening card offer is drawn and kept now; closing, death or a retry never redraws it.
    for (const FGuid& Id : Roster)
    {
        DrawCardHead(Id, Records.FindChecked(Id));
    }
    return true;
}

FLDProgressionView ALDDevelopmentDirector::ReadProgression(const FGuid& ContenderId) const
{
    FLDProgressionView View;
    const FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Match.IsValid() || !Content.IsValid())
    {
        return View;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const FLDDemoProgressionDefinition& Table = Definitions.Progression;
    const FLDGrowthBuild& Build = Record->Build;
    const FLDProgressionState& Progression = Record->Progression;
    int64 Unspent = 0;
    const ELDGrowthReason PointsReason = LDProgression::UnspentPoints(Definitions, Build, Progression.CumulativeXP, Unspent);
    if (PointsReason != ELDGrowthReason::None)
    {
        UE_LOG(LogLDGrowth, Error, TEXT("LD_GROWTH_VIEW_FAULT contender=%s: the points of the committed build do not derive (%s)"),
            *ContenderId.ToString(), LDGrowthWire::ReasonName(PointsReason));
        return View;
    }
    View.bValid = true;
    View.Generation = Match.Generation;
    const ALDGameMode* GameMode = Mode();
    FLDContenderLifeRead LifeRead;
    FString LifeError;
    if (GameMode && GameMode->ReadContenderLife(Match, ContenderId, LifeRead, LifeError))
    {
        View.Life = LifeRead.Life;
        View.LifePhase = LifeRead.Phase;
    }
    View.Level = Build.Level;
    View.MaxLevel = static_cast<uint8>(Table.MaxLevel);
    View.CumulativeXP = Progression.CumulativeXP;
    View.LevelThresholdXP = Table.XPThresholds[Build.Level - 1];
    if (Build.Level < Table.MaxLevel)
    {
        View.bHasNextThreshold = true;
        View.NextThresholdXP = Table.XPThresholds[Build.Level];
    }
    View.ProgressionRevision = Progression.Revision;
    View.BuildRevision = Build.Revision;
    View.CombatInstalledRevision = Record->CombatInstalled.BuildRevision;
    View.UnspentPoints = Unspent;
    View.ShopSpentPoints = Build.ShopSpentPoints;
    View.StatPoints.Reserve(Definitions.Stats.Num());
    const TArray<const FLDDemoStatDefinition*> StatOrder = Definitions.StatsInDesignOrder();
    for (int32 Index = 0; Index < StatOrder.Num(); ++Index)
    {
        FLDStatPointsView& Row = View.StatPoints.AddDefaulted_GetRef();
        Row.StatId = FName(*StatOrder[Index]->Id);
        Row.Points = Build.StatPoints[Index];
    }
    View.Actives.Reserve(Build.Actives.Num());
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        FLDActiveSlotView& Row = View.Actives.AddDefaulted_GetRef();
        Row.DefinitionId = Active.Id;
        Row.Slot = Active.Slot;
        Row.bNonAttack = Active.bNonAttack;
    }
    View.Cards.Reserve(Build.Cards.Num());
    for (const FLDCardInstance& Card : Build.Cards)
    {
        View.Cards.Add(DevelopmentCardView(Card));
    }
    View.CardCapacity = LDProgression::CardCapacity(Definitions.Parameters, Build.Level);
    View.QueuedCardOffers = uint16(Progression.CardQueue.Num());
    if (Progression.CardOffer.IsSet())
    {
        const FLDCardOfferState& Offer = Progression.CardOffer.GetValue();
        View.bHasCardOffer = true;
        View.CardOffer.OfferId = Offer.OfferId;
        View.CardOffer.Ordinal = Offer.Ordinal;
        View.CardOffer.OfferRevision = Offer.Revision;
        View.CardOffer.Source = Offer.Source;
        View.CardOffer.Level = Offer.Level;
        View.CardOffer.Options = Offer.Options;
    }
    for (const FLDCardOfferState& Offer : Progression.BankedOffers)
    {
        FLDCardOfferView& Row = View.BankedOffers.AddDefaulted_GetRef();
        Row.OfferId = Offer.OfferId;
        Row.Ordinal = Offer.Ordinal;
        Row.OfferRevision = Offer.Revision;
        Row.Source = Offer.Source;
        Row.Level = Offer.Level;
        Row.Options = Offer.Options;
    }
    View.CardRerolls = LDProgression::CardRerollsLeft(Progression);
    View.BrawlFamily = Progression.Family;
    View.CatalogDigest = Definitions.Identity.Root;
    const FLDDemoShopParameters& ShopTerms = Definitions.Parameters.Shop;
    View.Shop.bStocked = Progression.Shop.bStocked;
    View.Shop.Revision = Progression.Shop.Revision;
    for (const FLDShopSlot& Slot : Progression.Shop.Slots)
    {
        FLDShopSlotView& Row = View.Shop.Slots.AddDefaulted_GetRef();
        Row.Kind = Slot.Kind;
        Row.DefinitionId = Slot.Definition;
        Row.Price = LDProgression::ShopSlotPrice(Definitions, Slot, Progression.Shop);
        Row.bSold = Slot.bSold;
    }
    View.Shop.RefreshPrice = LDProgression::ShopRefreshPrice(Definitions.Parameters, Progression.Shop);
    View.Shop.SkillPointPrice = LDProgression::ShopBuildCardPrice(Definitions.Parameters, Progression.Shop);
    View.Shop.SkillPointsBought = Build.BoughtBuildCards;
    View.Shop.SkillPointsMax = ShopTerms.SkillPointMaxPerMatch;
    View.FieldRewards = Progression.FieldRewards;
    // The undo button shows only while the server would admit the revert right now.
    LDProgression::FBuildContext UndoContext;
    uint32 UndoLife = 0;
    if (Build.Undo.Kind != ELDBuildCommandKind::None && ReadBuildContext(ContenderId, UndoContext, UndoLife))
    {
        FLDGrowthBuild Reverted;
        FLDProgressionState RevertedProgression;
        if (LDProgression::ApplyUndo(Definitions, Build, Progression, UndoLife, UndoContext, Reverted, RevertedProgression)
            == ELDGrowthReason::None)
        {
            View.UndoKind = Build.Undo.Kind;
            View.UndoPoints = Build.Undo.Points;
            View.UndoSerial = !Build.Undo.Sold.IsEmpty() ? Build.Undo.Sold[0].Serial : Build.Undo.BoughtSerial;
            if (const FLDCardInstance* Bought = Build.FindCard(Build.Undo.BoughtSerial);
                Bought && Build.Undo.Kind == ELDBuildCommandKind::ShopBuy)
            {
                View.UndoCards.Add(Bought->Id);
            }
            for (const FLDCardInstance& Sold : Build.Undo.Sold) { View.UndoCards.Add(Sold.Id); }
        }
    }
    return View;
}

FLDSubmitResult ALDDevelopmentDirector::QueueBuild(const FGuid& ContenderId, const FLDBuildCommand& Command)
{
    FLDSubmitResult Result;
    Result.Generation = Command.Generation;
    Result.Family = ELDGrowthFamily::Build;
    Result.RequestId = Command.RequestId;
    Result.Status = ELDAdmissionStatus::AdmissionRejected;
    // A command of the retired fixed actives is refused with its own reason before anything else is read.
    if (LDGrowthWire::IsRetiredBuildKind(Command.Kind))
    {
        Result.Reason = LDGrowthWire::Raw(ELDGrowthReason::CommandRetired);
        return Result;
    }
    if (!DevelopmentBuildShapeValid(Command, Content.IsValid() ? Content->Get().Stats.Num() : 0))
    {
        Result.Reason = LDGrowthWire::Raw(ELDGrowthReason::InvalidRequest);
        return Result;
    }
    if (!Match.IsValid() || Command.Generation != Match.Generation)
    {
        Result.Reason = LDGrowthWire::Raw(ELDGrowthReason::OldMatch);
        return Result;
    }
    FRecord* Record = Records.Find(ContenderId);
    if (!Record)
    {
        Result.Reason = LDGrowthWire::Raw(ELDGrowthReason::NotContender);
        return Result;
    }
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth)
    {
        UE_LOG(LogLDGrowth, Error, TEXT("LD_GROWTH_BUILD_ADMISSION_FAULT contender=%s: no authority mode or growth director"),
            *ContenderId.ToString());
        Result.Reason = LDGrowthWire::Raw(ELDGrowthReason::NotAuthority);
        return Result;
    }
    // Only a request that opens the next sequence takes a server arrival number; a closed match opens none,
    // while replays of an accepted or final request still answer from the stream.
    const bool bOpensSequence = !Record->Builds.GetPending()
        && Command.RequestId == Record->Builds.GetFinalizedThrough() + 1;
    if (bOpensSequence && !GameMode->IsGameplayWriteOpen(Match))
    {
        Result.Reason = LDGrowthWire::Raw(ELDGrowthReason::MatchClosed);
        return Result;
    }
    FLDPendingReceiptInfo Info;
    Info.OriginalLife = Command.Life;
    Info.OriginalLifePhase = Command.ExpectedLifePhase;
    const uint64 Arrival = bOpensSequence ? GameMode->Growth->NextArrival() : 0;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const FLDBuildReceipt* Final = nullptr;
    bool bReserved = false;
    Result.Status = Record->Builds.Admit(Command, Command.RequestId, Info, Arrival, Reason, Final, bReserved);
    Result.Reason = LDGrowthWire::Raw(Reason);
    Result.bSequenceReserved = bReserved;
    if (Result.Status == ELDAdmissionStatus::Final && Final)
    {
        Result.bHasBuildReceipt = true;
        Result.BuildReceipt = *Final;
    }
    return Result;
}

FLDBuildReceiptQueryResult ALDDevelopmentDirector::QueryBuildReceipt(const FGuid& ContenderId, const FLDReceiptQuery& Query) const
{
    FLDBuildReceiptQueryResult Result;
    Result.Query = Query;
    const FRecord* Record = Records.Find(ContenderId);
    if (Query.Family != ELDGrowthFamily::Build || !Match.IsValid() || Query.Generation != Match.Generation || !Record)
    {
        Result.Lookup = ELDReceiptLookup::InvalidContext;
        return Result;
    }
    const FLDBuildReceipt* Final = nullptr;
    const FLDPendingReceiptInfo* PendingInfo = nullptr;
    Result.Lookup = Record->Builds.Lookup(Query.RequestId, Final, PendingInfo);
    if (Result.Lookup == ELDReceiptLookup::Pending && PendingInfo)
    {
        Result.bHasPending = true;
        Result.Pending = *PendingInfo;
    }
    else if (Result.Lookup == ELDReceiptLookup::Final && Final)
    {
        Result.bHasReceipt = true;
        Result.Receipt = *Final;
    }
    return Result;
}

void ALDDevelopmentDirector::CollectPending(TArray<FLDPendingGrowthIntent>& Out) const
{
    for (const auto& Pair : Records)
    {
        if (const auto* PendingEntry = Pair.Value.Builds.GetPending())
        {
            FLDPendingGrowthIntent& Intent = Out.AddDefaulted_GetRef();
            Intent.Kind = FLDPendingGrowthIntent::EKind::Build;
            Intent.Contender = Pair.Key;
            Intent.Arrival = PendingEntry->Arrival;
        }
    }
}

bool ALDDevelopmentDirector::ReadBuildContext(const FGuid& ContenderId, LDProgression::FBuildContext& Out, uint32& OutLife) const
{
    Out = LDProgression::FBuildContext();
    OutLife = 0;
    const ALDGameMode* GameMode = Mode();
    FLDContenderLifeRead LifeRead;
    FString LifeError;
    if (!GameMode || !GameMode->Combat || !GameMode->ReadContenderLife(Match, ContenderId, LifeRead, LifeError))
    {
        return false;
    }
    OutLife = LifeRead.Life;
    Out.LifePhase = LifeRead.Phase;
    Out.Stage = GameMode->ReadBuildStage(Match);
    if (Out.Stage == LDProgression::EMatchStage::Live && GameMode->IsA<ALDVFXTestGameMode>())
    {
        Out.Stage = LDProgression::EMatchStage::VFXTestField;
    }
    return true;
}

FLDBuildReceipt ALDDevelopmentDirector::CommitPendingBuild(const FGuid& ContenderId, const FLDGameplayWritePermit& Permit)
{
    FRecord* Record = Records.Find(ContenderId);
    const auto* PendingEntry = Record ? Record->Builds.GetPending() : nullptr;
    if (!PendingEntry)
    {
        UE_LOG(LogLDGrowth, Error, TEXT("LD_GROWTH_BUILD_FAULT contender=%s: no pending build command to commit"), *ContenderId.ToString());
        FLDBuildCommand Missing;
        Missing.Generation = Match.Generation;
        return DevelopmentFaultReceipt(Missing, FLDPendingReceiptInfo());
    }
    // Copies: finalizing the stream releases the pending entry.
    const FLDBuildCommand Command = PendingEntry->Command;
    const FLDPendingReceiptInfo Info = PendingEntry->Info;
    ALDGameMode* GameMode = Mode();
    const ELDCommitReject PermitReject = GameMode
        ? GameMode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) : ELDCommitReject::NotAuthority;
    if (PermitReject != ELDCommitReject::None || !GameMode->Combat || !GameMode->Growth || !Content.IsValid()
        || Permit.GetBoundary().Match != Match)
    {
        UE_LOG(LogLDGrowth, Error, TEXT("LD_GROWTH_BUILD_FAULT contender=%s request=%llu permit=%d: no Transactions permit or domain"),
            *ContenderId.ToString(), Command.RequestId, int32(PermitReject));
        return DevelopmentFaultReceipt(Command, Info);
    }
    const auto Reject = [&](ELDGrowthReason RejectReason)
    {
        FLDBuildReceipt RejectReceipt = RejectPending(*Record, Command, RejectReason, &Permit);
        GameMode->Growth->MarkDirty(ContenderId);
        return RejectReceipt;
    };

    if (Command.Generation != Match.Generation)
    {
        return Reject(ELDGrowthReason::OldMatch);
    }
    if (Command.CatalogDigest != Content->Get().Identity.Root)
    {
        return Reject(ELDGrowthReason::CatalogMismatch);
    }
    LDProgression::FBuildContext Context;
    uint32 Life = 0;
    if (!ReadBuildContext(ContenderId, Context, Life))
    {
        return Reject(ELDGrowthReason::StaleContext);
    }
    if (Context.LifePhase == ELDLifePhase::Left)
    {
        return Reject(ELDGrowthReason::LeftMatch);
    }
    if (Command.Life != Life)
    {
        return Reject(ELDGrowthReason::OldLife);
    }
    if (Context.LifePhase != Command.ExpectedLifePhase || !LDGrowthWire::IsBuildLifePhase(Context.LifePhase))
    {
        return Reject(ELDGrowthReason::LifePhaseChanged);
    }
    if (Command.ExpectedBuildRevision != Record->Build.Revision)
    {
        return Reject(ELDGrowthReason::BuildStale);
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const FLDGrowthBuild& Build = Record->Build;
    const FLDProgressionState& Progression = Record->Progression;
    FLDGrowthBuild NewBuild;
    FLDProgressionState NewProgression = Progression;
    // Build aliases the record, which the install replaces: the receipt's point delta reads these copies.
    const int64 AwardedBefore = Build.AwardedPoints;
    const int64 ShopSpentBefore = Build.ShopSpentPoints;
    bool bProgressionChanged = false;
    FName Definition;
    // SetDelivery: the delivery put in the slot and the one it replaced.
    FName Placed;
    FName Forgotten;
    // SetDelivery, SetNonAttack / InstallCard with a replacement: the cards that went back to the library.
    TArray<uint16> Reclaimed;
    int64 Refunded = 0;
    LDProgression::FCardPickOutcome Picked;
    LDProgression::FShopOutcome Shopped;
    // The points of the committed record no longer derive: the boundary must fault.
    const auto PointsFault = [&]()
    {
        UE_LOG(LogLDGrowth, Error, TEXT("LD_GROWTH_BUILD_FAULT contender=%s request=%llu: allocated and paid points exceed the earned ones"),
            *ContenderId.ToString(), Command.RequestId);
        return DevelopmentFaultReceipt(Command, Info);
    };
    switch (Command.Kind)
    {
    case ELDBuildCommandKind::AllocatePoints:
    {
        const ELDGrowthReason PointsReason = LDProgression::ApplyAllocation(Definitions, Build, Progression.CumulativeXP,
            Command.PointCounts, Context, NewBuild);
        if (PointsReason == ELDGrowthReason::AuthorityFault)
        {
            return PointsFault();
        }
        if (PointsReason != ELDGrowthReason::None)
        {
            return Reject(PointsReason);
        }
        break;
    }
    case ELDBuildCommandKind::ShopBuy:
    case ELDBuildCommandKind::ShopRefresh:
    {
        ELDGrowthReason ShopReason = ELDGrowthReason::None;
        int32 Paid = 0;
        NewBuild = Build;
        if (Command.Kind == ELDBuildCommandKind::ShopBuy)
        {
            ShopReason = LDProgression::ApplyShopBuy(Definitions, Build, Progression, Command.Slot, Command.OfferRevision, Context,
                NewBuild, NewProgression, Shopped);
        }
        else
        {
            ShopReason = LDProgression::ApplyShopRefresh(Definitions, Build, Progression, Command.OfferRevision, MatchSecret,
                ContenderId, Context, NewBuild, NewProgression, Paid);
        }
        if (ShopReason == ELDGrowthReason::AuthorityFault)
        {
            return PointsFault();
        }
        if (ShopReason != ELDGrowthReason::None)
        {
            return Reject(ShopReason);
        }
        bProgressionChanged = true;
        break;
    }
    case ELDBuildCommandKind::Respec:
    {
        const ELDGrowthReason RespecReason = LDProgression::ApplyRespec(Definitions, Build, Progression.CumulativeXP,
            Command.PointCounts, Context, NewBuild, Refunded);
        if (RespecReason == ELDGrowthReason::AuthorityFault)
        {
            return PointsFault();
        }
        if (RespecReason != ELDGrowthReason::None)
        {
            return Reject(RespecReason);
        }
        break;
    }
    case ELDBuildCommandKind::SetDelivery:
    {
        Command.Option.Decode(Placed);
        const ELDGrowthReason DeliveryReason = LDProgression::ApplySetDelivery(Definitions, Build, Command.Slot, Placed, Context,
            NewBuild, Forgotten, Reclaimed);
        if (DeliveryReason != ELDGrowthReason::None)
        {
            return Reject(DeliveryReason);
        }
        break;
    }
    case ELDBuildCommandKind::SetNonAttack:
    {
        const ELDGrowthReason ToggleReason = LDProgression::ApplySetNonAttack(Definitions, Build, Command.Slot, Command.bNonAttack,
            Context, NewBuild, Reclaimed);
        if (ToggleReason != ELDGrowthReason::None)
        {
            return Reject(ToggleReason);
        }
        break;
    }
    case ELDBuildCommandKind::PickCard:
    case ELDBuildCommandKind::SkipCards:
    case ELDBuildCommandKind::RerollCards:
    {
        // The offer guards: a drawn offer (the head or a banked one) by id, then its revision.
        const FLDCardOfferState* Named = LDProgression::FindCardOffer(Progression, Command.OfferId);
        if (!Named)
        {
            return Reject(ELDGrowthReason::NoCardOffer);
        }
        if (Command.OfferRevision != Named->Revision)
        {
            return Reject(ELDGrowthReason::OfferGuardStale);
        }
        LDGrowthWire::DecodeOptional(Command.Option, Definition);
        ELDGrowthReason CardReason = ELDGrowthReason::None;
        NewBuild = Build;
        if (Command.Kind == ELDBuildCommandKind::PickCard)
        {
            FLDCardTarget Target;
            if (!DevelopmentDecodeCardTarget(Command, Target)) { return Reject(ELDGrowthReason::InvalidRequest); }
            CardReason = LDProgression::ApplyPickCard(Definitions, Build, Progression, Command.OfferId, Definition,
                Command.bInstallIfPossible, Target, Context, NewBuild, NewProgression, Picked);
        }
        else if (Command.Kind == ELDBuildCommandKind::SkipCards)
        {
            CardReason = LDProgression::ApplySkipCards(Definitions, Build, Progression, Command.OfferId, Context, NewBuild, NewProgression);
        }
        else
        {
            CardReason = LDProgression::ApplyRerollCards(Definitions, Build, Progression, Command.OfferId, MatchSecret, ContenderId,
                Context, NewProgression);
        }
        if (CardReason != ELDGrowthReason::None)
        {
            return Reject(CardReason);
        }
        bProgressionChanged = true;
        break;
    }
    case ELDBuildCommandKind::InstallCard:
    case ELDBuildCommandKind::UninstallCard:
    {
        FLDCardTarget Target;
        if (!DevelopmentDecodeCardTarget(Command, Target)) { return Reject(ELDGrowthReason::InvalidRequest); }
        const ELDGrowthReason CardReason = Command.Kind == ELDBuildCommandKind::InstallCard
            ? LDProgression::ApplyInstallCard(Definitions, Build, Command.CardSerial, Target, Context, NewBuild, Command.ReplacingSerial,
                &Reclaimed)
            : LDProgression::ApplyUninstallCard(Definitions, Build, Command.CardSerial, Context, NewBuild);
        if (CardReason != ELDGrowthReason::None)
        {
            return Reject(CardReason);
        }
        break;
    }
    case ELDBuildCommandKind::SellCard:
    {
        const ELDGrowthReason SellReason = LDProgression::ApplySellCard(Definitions, Build, Command.Serials, Context, NewBuild);
        if (SellReason != ELDGrowthReason::None)
        {
            return Reject(SellReason);
        }
        break;
    }
    case ELDBuildCommandKind::TradeCards:
    {
        const ELDGrowthReason TradeReason = LDProgression::ApplyTradeCards(Definitions, Build, Progression, Command.Serials,
            Context, NewBuild, NewProgression);
        if (TradeReason != ELDGrowthReason::None)
        {
            return Reject(TradeReason);
        }
        bProgressionChanged = true;
        break;
    }
    case ELDBuildCommandKind::Undo:
    {
        const ELDGrowthReason UndoReason = LDProgression::ApplyUndo(Definitions, Build, Progression, Life, Context, NewBuild,
            NewProgression);
        if (UndoReason != ELDGrowthReason::None)
        {
            return Reject(UndoReason);
        }
        bProgressionChanged = true;
        break;
    }
    default:
        return Reject(ELDGrowthReason::InvalidRequest);
    }
    // Spec §3.13 undo: a shelf card bought or cards sold stay revertible until the next build command.
    if (Command.Kind == ELDBuildCommandKind::ShopBuy && Command.Slot != FLDBuildCommand::ShopSkillPointSlot)
    {
        NewBuild.Undo = FLDBuildUndo();
        NewBuild.Undo.Kind = ELDBuildCommandKind::ShopBuy;
        NewBuild.Undo.Life = Life;
        NewBuild.Undo.ShopStocks = NewProgression.Shop.Stocks;
        NewBuild.Undo.Points = Shopped.PointsPaid;
        NewBuild.Undo.BoughtSerial = Shopped.CardSerial;
        NewBuild.Undo.ShopSlot = Command.Slot;
        NewBuild.Undo.ShopRevision = NewProgression.Shop.Revision;
    }
    else if (Command.Kind == ELDBuildCommandKind::SellCard)
    {
        NewBuild.Undo = FLDBuildUndo();
        NewBuild.Undo.Kind = ELDBuildCommandKind::SellCard;
        NewBuild.Undo.Life = Life;
        NewBuild.Undo.ShopStocks = Progression.Shop.Stocks;
        NewBuild.Undo.Points = NewBuild.AwardedPoints - Build.AwardedPoints;
        for (const uint16 Serial : Command.Serials)
        {
            if (const FLDCardInstance* Sold = Build.FindCard(Serial)) { NewBuild.Undo.Sold.Add(*Sold); }
        }
    }
    else if (Command.Kind != ELDBuildCommandKind::Undo)
    {
        NewBuild.Undo = FLDBuildUndo();
    }

    const ELDGrowthReason InstallReason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression),
        bProgressionChanged, Permit);
    if (InstallReason == ELDGrowthReason::AuthorityFault)
    {
        UE_LOG(LogLDGrowth, Error, TEXT("LD_GROWTH_BUILD_FAULT contender=%s request=%llu: permit or domain lost before apply"),
            *ContenderId.ToString(), Command.RequestId);
        return DevelopmentFaultReceipt(Command, Info);
    }
    if (InstallReason != ELDGrowthReason::None)
    {
        return Reject(InstallReason);
    }

    FLDBuildReceipt Receipt;
    DevelopmentFillHeader(Receipt.Header, Command, Info, ELDReceiptOutcome::Applied, ELDGrowthReason::None, &Permit);
    DevelopmentFillCommand(Receipt, Command);
    Receipt.Header.Revisions.bHasProgression = true;
    Receipt.Header.Revisions.ProgressionRevision = Record->Progression.Revision;
    Receipt.Header.Revisions.bHasBuild = true;
    Receipt.Header.Revisions.BuildRevision = Record->Build.Revision;
    if (Command.Kind == ELDBuildCommandKind::SetDelivery || Command.Kind == ELDBuildCommandKind::SetNonAttack)
    {
        Receipt.LearnedSlot = Command.Slot;
    }
    if (Command.Kind == ELDBuildCommandKind::SetNonAttack)
    {
        Receipt.bNonAttack = Command.bNonAttack;
        const int32 Held = Record->Build.ActiveInSlot(Command.Slot);
        Receipt.DefinitionId = Held != INDEX_NONE ? Record->Build.Actives[Held].Id : NAME_None;
    }
    if (Command.Kind == ELDBuildCommandKind::AllocatePoints)
    {
        Receipt.PointsSpent = Command.PointCounts;
    }
    Receipt.ForgottenId = Forgotten;
    Receipt.PointsRefunded = Refunded;
    Receipt.PointsDelta = (Record->Build.AwardedPoints - AwardedBefore) - (Record->Build.ShopSpentPoints - ShopSpentBefore);
    Receipt.UninstalledCards = Reclaimed;
    if (Command.Kind == ELDBuildCommandKind::PickCard)
    {
        Receipt.CardSerial = Picked.Serial;
    }
    if (Command.Kind == ELDBuildCommandKind::ShopBuy)
    {
        Receipt.CardSerial = Shopped.CardSerial;
        Receipt.DefinitionId = Shopped.Definition;
    }
    const FLDCardInstance* Committed = Receipt.CardSerial != 0 ? Record->Build.FindCard(Receipt.CardSerial) : nullptr;
    if (Committed)
    {
        Receipt.CardId = Committed->Id;
    }
    Receipt.bCardInstalled = Committed && Committed->IsInstalled();
    Receipt.InstallStoredReason = LDGrowthWire::Raw(Picked.StoredReason);
    Receipt.CardRerollsAfter = LDProgression::CardRerollsLeft(Record->Progression);
    int64 Unspent = 0;
    LDProgression::UnspentPoints(Definitions, Record->Build, Record->Progression.CumulativeXP, Unspent);
    Receipt.UnspentPointsAfter = Unspent;
    if (Command.Kind == ELDBuildCommandKind::ShopBuy || Command.Kind == ELDBuildCommandKind::ShopRefresh)
    {
        const FLDShopState& Shop = Record->Progression.Shop;
        UE_LOG(LogLDGrowth, Log, TEXT("LD_SHOP t=%lld contender=%s kind=%s slot=%s item=%s serial=%u points=%+lld unspent=%lld refreshes=%d stock=%s"),
            GameMode->GetAuthorityNowMs(), *LDLog::Id(ContenderId), *LDLog::EnumName(Command.Kind),
            Command.Kind == ELDBuildCommandKind::ShopBuy ? (Command.Slot == FLDBuildCommand::ShopSkillPointSlot ? TEXT("build_card_offer")
                : *FString::FromInt(Command.Slot)) : TEXT("-"),
            !Receipt.DefinitionId.IsNone() ? *Receipt.DefinitionId.ToString() : !Receipt.CardId.IsNone() ? *Receipt.CardId.ToString() : TEXT("-"),
            uint32(Receipt.CardSerial), Receipt.PointsDelta, Unspent, Shop.Refreshes,
            *FString::JoinBy(Shop.Slots, TEXT(","), [](const FLDShopSlot& Slot)
            { return Slot.bSold ? FString(TEXT("sold")) : Slot.Definition.ToString(); }));
    }
    else if (DevelopmentIsCardKind(Command.Kind))
    {
        UE_LOG(LogLDGrowth, Log, TEXT("LD_CARD t=%lld contender=%s kind=%s card=%s serial=%u installed=%s target=%s stored=%s reclaimed=%s rerolls=%d capacity=%d/%d"),
            GameMode->GetAuthorityNowMs(), *LDLog::Id(ContenderId), *LDLog::EnumName(Command.Kind),
            Receipt.CardId.IsNone() ? TEXT("-") : *Receipt.CardId.ToString(), uint32(Receipt.CardSerial),
            Receipt.bCardInstalled ? TEXT("1") : TEXT("0"), Committed ? *DevelopmentCardTargetText(Committed->Target) : TEXT("-"),
            Picked.StoredReason == ELDGrowthReason::None ? TEXT("-") : LDGrowthWire::ReasonName(Picked.StoredReason),
            *DevelopmentSerialsText(Reclaimed), Receipt.CardRerollsAfter, LDProgression::InstalledCards(Definitions, Record->Build),
            LDProgression::CardCapacity(Definitions.Parameters, Record->Build.Level));
    }
    else
    {
        const bool bNamesSlot = Command.Kind == ELDBuildCommandKind::SetDelivery || Command.Kind == ELDBuildCommandKind::SetNonAttack;
        UE_LOG(LogLDGrowth, Log, TEXT("LD_BUILD t=%lld contender=%s kind=%s card=%s slot=%s points=%s unspent=%lld level=%u forgot=%s refunded=%lld awarded=%+lld reclaimed=%s non_attack=%s"),
            GameMode->GetAuthorityNowMs(), *LDLog::Id(ContenderId), *LDLog::EnumName(Command.Kind),
            Receipt.DefinitionId.IsNone() ? TEXT("-") : *Receipt.DefinitionId.ToString(),
            bNamesSlot ? DevelopmentSlotName(Command.Slot) : TEXT("-"),
            Command.Kind == ELDBuildCommandKind::AllocatePoints ? *DevelopmentPointsText(Command.PointCounts) : TEXT("-"),
            Unspent, uint32(Record->Build.Level), Forgotten.IsNone() ? TEXT("-") : *Forgotten.ToString(), Refunded,
            Receipt.PointsDelta, *DevelopmentSerialsText(Reclaimed),
            Command.Kind == ELDBuildCommandKind::SetNonAttack ? (Command.bNonAttack ? TEXT("1") : TEXT("0")) : TEXT("-"));
    }
    FLDResultGrowthPhase& Report=ReportPhase(*Record);
    for(int32 Points:Receipt.PointsSpent){Report.Allocated+=Points;}
    Report.Refunded+=Receipt.PointsRefunded;
    const int64 Spent=Record->Build.ShopSpentPoints-ShopSpentBefore;
    if(Command.Kind==ELDBuildCommandKind::ShopRefresh){Report.RefreshedShop+=Spent;}
    // An undone purchase leaves the report as if it had not happened.
    if(Command.Kind==ELDBuildCommandKind::ShopBuy||(Command.Kind==ELDBuildCommandKind::Undo&&Spent<0)){Report.BoughtCards+=Spent;}

    Record->Builds.Finalize(Receipt);
    Record->Unpublished.Add(Receipt);
    GameMode->Growth->MarkDirty(ContenderId);
    return Receipt;
}

bool ALDDevelopmentDirector::ReadResultGrowth(const FGuid& ContenderId,TArray<FLDResultGrowthPhase>& Out) const
{
    Out.Reset();
    const ALDGameMode* GameMode=Mode();
    const FRecord* Record=Records.Find(ContenderId);
    if(!GameMode||!GameMode->HasAuthority()||GameMode->ReadPublicMatch().Phase!=ELDMatchPhase::Results||!Record){return false;}
    Out=Record->Report;
    Out.SetNum(FLDTimelineParameters::TimedSegments+2);
    return true;
}

ELDGrowthReason ALDDevelopmentDirector::GrantAwardPoints(const FGuid& ContenderId, int64 Points, const FGuid& AwardId,
    const FLDGameplayWritePermit& Permit)
{
    ALDGameMode* GameMode = Mode();
    FRecord* Record = Records.Find(ContenderId);
    // Trending survival points pay in Transactions.
    if (!GameMode || GameMode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        return ELDGrowthReason::AuthorityFault;
    }
    if (!Record) { return ELDGrowthReason::NotContender; }
    if (Points < 1 || !AwardId.IsValid()) { return ELDGrowthReason::InvalidRequest; }
    if (PaidAwards.Contains(AwardId)) { return ELDGrowthReason::AwardDuplicate; }
    FLDGrowthBuild NewBuild = Record->Build;
    if (NewBuild.AwardedPoints > MAX_int64 - Points) { return ELDGrowthReason::ArithmeticOverflow; }
    NewBuild.AwardedPoints += Points;
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None)
    {
        PaidAwards.Add(AwardId);
        GameMode->Growth->MarkDirty(ContenderId);
        UE_LOG(LogLDGrowth, Display, TEXT("LD_AWARD_POINTS contender=%s award=%s points=%lld awarded_total=%lld"),
            *LDLog::Id(ContenderId), *LDLog::Id(AwardId), Points, Record->Build.AwardedPoints);
    }
    return Reason;
}

bool ALDDevelopmentDirector::RollElementDrop(const FGuid& ContenderId, int64 ChanceBp, uint64 Key, const TCHAR* Cause,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Error = TEXT("An element drop needs a world permit and the growth domain.");
        return false;
    }
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !LDProgression::ElementDropHits(LDProgression::ElementDropSeed(MatchSecret, ContenderId, Key), ChanceBp))
    {
        return true;
    }
    FLDGrowthBuild NewBuild = Record->Build;
    FLDProgressionState NewProgression = Record->Progression;
    uint16 First = 0, Last = 0;
    ELDGrowthReason Reason = LDProgression::QueueCardOffers(NewProgression, ELDCardOfferSource::ElementCard, 1, First, Last);
    if (Reason == ELDGrowthReason::None)
    {
        Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), true, Permit);
    }
    if (Reason != ELDGrowthReason::None)
    {
        Error = FString::Printf(TEXT("The %s element drop to %s was refused: %s."), Cause, *LDLog::Id(ContenderId),
            LDGrowthWire::ReasonName(Reason));
        return false;
    }
    DrawCardHead(ContenderId, *Record);
    GameMode->Growth->MarkDirty(ContenderId);
    UE_LOG(LogLDGrowth, Display, TEXT("LD_ELEMENT_DROP contender=%s cause=%s offer=%u"), *LDLog::Id(ContenderId), Cause, uint32(First));
    return true;
}

bool ALDDevelopmentDirector::GrantRestRerolls(const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Error = TEXT("rest rerolls need a world permit and the growth domain");
        return false;
    }
    const int32 Grant = Content->Get().Parameters.Cards.RerollsPerRest;
    if (Grant <= 0) { return true; }
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        FLDProgressionState& Progression = Pair.Value.Progression;
        if (Progression.Revision == MAX_uint64 || Progression.CardRerollsGranted > MAX_int32 - Grant)
        {
            Error = FString::Printf(TEXT("rest rerolls of %s overflow"), *LDLog::Id(Pair.Key));
            return false;
        }
    }
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        FLDProgressionState& Progression = Pair.Value.Progression;
        Progression.CardRerollsGranted += Grant;
        ++Progression.Revision;
        GameMode->Growth->MarkDirty(Pair.Key);
        UE_LOG(LogLDGrowth, Log, TEXT("LD_CARD_REROLLS t=%lld contender=%s granted=%d left=%d"), GameMode->GetAuthorityNowMs(),
            *LDLog::Id(Pair.Key), Grant, LDProgression::CardRerollsLeft(Progression));
    }
    return true;
}

bool ALDDevelopmentDirector::GrantRestOffers(const FLDGameplayWritePermit& Permit, FString& Error)
{
    // Like the rest rerolls: the timeline enters a rest under its world permit, so only the progression changes here (no
    // build install, which belongs to the Transactions phase).
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Error = TEXT("rest offers need a world permit and the growth domain");
        return false;
    }
    const FLDDemoCardParameters& CardParameters = Content->Get().Parameters.Cards;
    const int32 Offers = CardParameters.RestBuildOffers + CardParameters.RestMechanismOffers;
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        const FLDProgressionState& Progression = Pair.Value.Progression;
        if (Progression.Revision == MAX_uint64 || int32(Progression.CardOffersEarned) + Offers > int32(MAX_uint16))
        {
            Error = FString::Printf(TEXT("rest offers of %s overflow"), *LDLog::Id(Pair.Key));
            return false;
        }
    }
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        FLDProgressionState& Progression = Pair.Value.Progression;
        uint16 First = 0, Last = 0, MechanismFirst = 0, MechanismLast = 0;
        const ELDGrowthReason Reason = LDProgression::QueueCardOffers(Progression, ELDCardOfferSource::Rest, CardParameters.RestBuildOffers,
            First, Last);
        const ELDGrowthReason MechanismReason = Reason == ELDGrowthReason::None
            ? LDProgression::QueueCardOffers(Progression, ELDCardOfferSource::RestMechanism, CardParameters.RestMechanismOffers,
                MechanismFirst, MechanismLast)
            : Reason;
        if (MechanismReason != ELDGrowthReason::None)
        {
            Error = FString::Printf(TEXT("The rest offers to %s were refused: %s."), *LDLog::Id(Pair.Key),
                LDGrowthWire::ReasonName(MechanismReason));
            return false;
        }
        ++Progression.Revision;
        DrawCardHead(Pair.Key, Pair.Value);
        GameMode->Growth->MarkDirty(Pair.Key);
        UE_LOG(LogLDGrowth, Log, TEXT("LD_REST_OFFERS t=%lld contender=%s offers=%u-%u"), GameMode->GetAuthorityNowMs(),
            *LDLog::Id(Pair.Key), uint32(First), uint32(MechanismLast));
    }
    return true;
}

bool ALDDevelopmentDirector::InstallBrawlStartBuilds(const TMap<FGuid, FName>& Families, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Combat || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Error = TEXT("The brawl start builds need a world permit, Combat and the growth domain.");
        return false;
    }
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        FRecord& Record = Pair.Value;
        if (const FName* Family = Families.Find(Pair.Key))
        {
            FLDGrowthBuild Kit;
            FLDProgressionState Progression;
            const ELDGrowthReason Reason = Record.Build.Revision == MAX_uint64 || Record.Progression.Revision == MAX_uint64
                ? ELDGrowthReason::ArithmeticOverflow
                : LDProgression::StartBrawlFamily(Content->Get(), Record.Build, Record.Progression, *Family, Kit, Progression);
            if (Reason != ELDGrowthReason::None)
            {
                Error = FString::Printf(TEXT("The brawl family %s of %s was refused: %s."), *Family->ToString(), *Pair.Key.ToString(),
                    LDGrowthWire::ReasonName(Reason));
                return false;
            }
            Kit.Revision = Record.Build.Revision + 1;
            Progression.Revision = Record.Progression.Revision + 1;
            Record.Build = MoveTemp(Kit);
            Record.Progression = MoveTemp(Progression);
            UE_LOG(LogLDGrowth, Display, TEXT("LD_BRAWL_KIT contender=%s family=%s skills=%s cards=%s"), *LDLog::Id(Pair.Key),
                *Family->ToString(),
                *FString::JoinBy(Record.Build.Actives, TEXT(","), [](const FLDLearnedActive& Each) { return Each.Id.ToString(); }),
                *FString::JoinBy(Record.Build.Cards, TEXT(","), [](const FLDCardInstance& Each) { return Each.Id.ToString(); }));
        }
        if (Record.CombatInstalled.BuildRevision == Record.Build.Revision) { continue; }
        FLDCombatPrepareResult Prepared = GameMode->Combat->PrepareBuildChange(MakeCaller(Pair.Key), MakeProjectionInput(Record.Build),
            Record.CombatInstalled);
        if (!Prepared.IsSuccess())
        {
            Error = FString::Printf(TEXT("The brawl start build of %s does not reach Combat: %s"), *Pair.Key.ToString(), *Prepared.Message);
            return false;
        }
        GameMode->Combat->ApplyBuildChange(MoveTemp(Prepared.Value.GetValue()), Permit);
        Record.CombatInstalled.BuildRevision = Record.Build.Revision;
        GameMode->Growth->MarkDirty(Pair.Key);
    }
    Error.Reset();
    return true;
}

bool ALDDevelopmentDirector::GrantBrawlOffers(const TMap<FGuid, int32>& Offers, const TSet<FGuid>& Losers, int32 Rerolls,
    int32 LoserRerolls, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Error = TEXT("brawl offers need a world permit and the growth domain");
        return false;
    }
    for (const TPair<FGuid, int32>& Pair : Offers)
    {
        FRecord* Record = Records.Find(Pair.Key);
        if (!Record || Pair.Value < 0 || Record->Progression.Revision == MAX_uint64
            || int32(Record->Progression.CardOffersEarned) + Pair.Value > int32(MAX_uint16))
        {
            Error = FString::Printf(TEXT("brawl offers of %s are invalid"), *LDLog::Id(Pair.Key));
            return false;
        }
        if (Pair.Value == 0) { continue; }
        FLDProgressionState& Progression = Record->Progression;
        const bool bLoser = Losers.Contains(Pair.Key);
        uint16 First = 0, Last = 0, RestFirst = 0, RestLast = 0;
        // The last duel's loser sees one more card in the first offer of the window (BRAWL.LoserOfferSize).
        ELDGrowthReason Reason = LDProgression::QueueCardOffers(Progression,
            bLoser ? ELDCardOfferSource::BrawlLoser : ELDCardOfferSource::Brawl, 1, First, Last);
        if (Reason == ELDGrowthReason::None && Pair.Value > 1)
        {
            Reason = LDProgression::QueueCardOffers(Progression, ELDCardOfferSource::Brawl, Pair.Value - 1, RestFirst, RestLast);
        }
        if (Reason != ELDGrowthReason::None)
        {
            Error = FString::Printf(TEXT("The brawl offers to %s were refused: %s."), *LDLog::Id(Pair.Key), LDGrowthWire::ReasonName(Reason));
            return false;
        }
        Progression.CardRerollsGranted += Rerolls + (bLoser ? LoserRerolls : 0);
        ++Progression.Revision;
        DrawCardHead(Pair.Key, *Record);
        GameMode->Growth->MarkDirty(Pair.Key);
        UE_LOG(LogLDGrowth, Display, TEXT("LD_BRAWL_OFFERS t=%lld contender=%s offers=%d loser=%d rerolls=%d"),
            GameMode->GetAuthorityNowMs(), *LDLog::Id(Pair.Key), Pair.Value, bLoser ? 1 : 0, Rerolls + (bLoser ? LoserRerolls : 0));
    }
    Error.Reset();
    return true;
}

bool ALDDevelopmentDirector::AutoPickBrawl(TConstArrayView<FGuid> Seats, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Combat || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        Error = TEXT("The brawl auto pick needs the Transactions permit and the growth domain.");
        return false;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    // The pick window's own gate, whatever the body does: a seat between two lives picks too.
    LDProgression::FBuildContext Context;
    Context.Stage = LDProgression::EMatchStage::BrawlPick;
    Context.LifePhase = ELDLifePhase::Alive;
    for (const FGuid& Id : Seats)
    {
        FRecord* Record = Records.Find(Id);
        if (!Record || !GameMode->IsContenderPresent(Id)) { continue; }
        const FLDBrawlRosterEntry* Entry = LDBrawlRoster::Of(GetWorld(), Id);
        const FName Goal = Entry ? FName(Entry->BreakoutGoal) : NAME_None;
        // Each pick resolves one queued offer, so the queue bounds the loop; the guard only stops a refused one.
        for (int32 Guard = 0; Record->Progression.CardOffer.IsSet() && Guard < 32; ++Guard)
        {
            const FGuid OfferId = Record->Progression.CardOffer->OfferId;
            FLDCombatOwnerView Combat;
            FLDOpponentSelf Self;
            Self.ContenderId = Id;
            Self.Phase = ELDLifePhase::Alive;
            FString Card, Why;
            if (!GameMode->Combat->BuildOwnerView(MakeCaller(Id), Combat)
                || !LDOpponentFrame::ReadOwnBuild(ReadProgression(Id), Combat.CardGrowth, *Content, Self, Why)
                || !LDOpponentPolicy::SelectCard(Self, *Content, Goal, Card, Why))
            {
                Error = FString::Printf(TEXT("The brawl auto pick of %s cannot read its build: %s"), *LDLog::Id(Id), *Why);
                return false;
            }
            FLDCardTarget Target;
            const bool bPlace = LDOpponentPolicy::InstalledCards(Self, *Content) < Self.CardCapacity
                && LDOpponentPolicy::CardTarget(Self, *Content, Card, Target);
            ELDGrowthReason Reason = ELDGrowthReason::None;
            bool bInstalled = false;
            // A card Combat refuses on its place still joins the library.
            for (const bool bInstall : {bPlace, false})
            {
                FLDGrowthBuild NewBuild;
                FLDProgressionState NewProgression;
                LDProgression::FCardPickOutcome Outcome;
                Reason = LDProgression::ApplyPickCard(Definitions, Record->Build, Record->Progression, OfferId, FName(*Card), bInstall,
                    Target, Context, NewBuild, NewProgression, Outcome);
                if (Reason != ELDGrowthReason::None) { break; }
                NewBuild.Undo = FLDBuildUndo();
                bInstalled = Outcome.bInstalled;
                Reason = InstallBuild(Id, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), true, Permit);
                if (Reason == ELDGrowthReason::None || !bInstall) { break; }
            }
            UE_LOG(LogLDGrowth, Display, TEXT("LD_BRAWL_AUTO_PICK t=%lld contender=%s card=%s installed=%d reason=%s"),
                GameMode->GetAuthorityNowMs(), *LDLog::Id(Id), *Card, bInstalled ? 1 : 0, LDGrowthWire::ReasonName(Reason));
            if (Reason != ELDGrowthReason::None) { break; }
            GameMode->Growth->MarkDirty(Id);
        }
    }
    Error.Reset();
    return true;
}

bool ALDDevelopmentDirector::OpenRestSlots(uint8 RestIndex, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        Error = TEXT("Rest slots open under the Transactions permit of the growth domain.");
        return false;
    }
    const uint8 Wanted = uint8(FMath::Min<int32>(int32(RestIndex) + 1, Content->Get().Progression.ActiveSlots));
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        FRecord& Record = Pair.Value;
        if (Record.Build.SlotCount >= Wanted) { continue; }
        // In the test field the player's first body can still be waiting for its spawn. The next boundary retries.
        if (GameMode->IsA<ALDVFXTestGameMode>())
        {
            FLDContenderLifeRead Life;
            if (!GameMode->ReadContenderLife(Match, Pair.Key, Life, Error)) { return false; }
            if (Life.Phase == ELDLifePhase::Unspawned || Life.Phase == ELDLifePhase::Left) { continue; }
        }
        FLDGrowthBuild NewBuild = Record.Build;
        NewBuild.SlotCount = Wanted;
        ELDGrowthReason Reason = LDProgression::OpenSlots(Content->Get(), NewBuild);
        if (Reason == ELDGrowthReason::None)
        {
            FLDProgressionState NewProgression = Record.Progression;
            Reason = InstallBuild(Pair.Key, Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
        }
        if (Reason == ELDGrowthReason::SkillWindingUp) { continue; }
        if (Reason != ELDGrowthReason::None)
        {
            Error = FString::Printf(TEXT("Rest %u could not open slot %u of %s: %s."), uint32(RestIndex), uint32(Wanted),
                *LDLog::Id(Pair.Key), LDGrowthWire::ReasonName(Reason));
            return false;
        }
        GameMode->Growth->MarkDirty(Pair.Key);
        UE_LOG(LogLDGrowth, Display, TEXT("LD_REST_SLOT_OPEN contender=%s rest=%u slots=%u"), *LDLog::Id(Pair.Key),
            uint32(RestIndex), uint32(Wanted));
    }
    Error.Reset();
    return true;
}

bool ALDDevelopmentDirector::StockRestShops(const FLDGameplayWritePermit& Permit, FString& Error)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Growth || !Content.IsValid() || Permit.GetBoundary().Match != Match
        || GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) != ELDCommitReject::None)
    {
        Error = TEXT("rest shops need a world permit and the growth domain");
        return false;
    }
    // Every shelf is drawn before any is installed, so a failure leaves every shop as it was.
    TMap<FGuid, FLDProgressionState> Stocked;
    for (TPair<FGuid, FRecord>& Pair : Records)
    {
        FLDProgressionState Next = Pair.Value.Progression;
        if (Next.Revision == MAX_uint64) { Error = FString::Printf(TEXT("the progression revision of %s is exhausted"), *LDLog::Id(Pair.Key)); return false; }
        const ELDGrowthReason Reason = LDProgression::StockShop(Content->Get(), Pair.Value.Build, Next, MatchSecret, Pair.Key, true);
        if (Reason != ELDGrowthReason::None)
        {
            Error = FString::Printf(TEXT("the rest shop of %s does not stock: %s"), *LDLog::Id(Pair.Key), LDGrowthWire::ReasonName(Reason));
            return false;
        }
        ++Next.Revision;
        Stocked.Add(Pair.Key, MoveTemp(Next));
    }
    for (TPair<FGuid, FLDProgressionState>& Pair : Stocked)
    {
        Records[Pair.Key].Progression = MoveTemp(Pair.Value);
        GameMode->Growth->MarkDirty(Pair.Key);
        const FLDShopState& Shop = Records[Pair.Key].Progression.Shop;
        UE_LOG(LogLDGrowth, Log, TEXT("LD_SHOP_STOCK t=%lld contender=%s stock=%u slots=%s"), GameMode->GetAuthorityNowMs(),
            *LDLog::Id(Pair.Key), Shop.Stocks, *FString::JoinBy(Shop.Slots, TEXT(","), [](const FLDShopSlot& Slot) { return Slot.Definition.ToString(); }));
    }
    return true;
}

bool ALDDevelopmentDirector::ReadBuildRequestCursor(const FGuid& ContenderId,uint64& Next,uint64& Pending,FString& Error) const
{
    const FRecord* Record=Records.Find(ContenderId);
    if(!Record||Record->Builds.GetFinalizedThrough()==MAX_uint64)
    {Error=TEXT("Reconnect build cursor has no current stream or exhausted its sequence.");return false;}
    Next=Record->Builds.GetFinalizedThrough()+1;
    Pending=Record->Builds.PendingRequestId();
    Error.Reset();return true;
}

ELDGrowthReason ALDDevelopmentDirector::InstallBuild(const FGuid& ContenderId, FRecord& Record, FLDGrowthBuild&& NewBuild,
    FLDProgressionState&& NewProgression, bool bProgressionChanged, const FLDGameplayWritePermit& Permit)
{
    ALDGameMode* GameMode = Mode();
    if (!GameMode || !GameMode->Combat || !GameMode->Growth || !Content.IsValid())
    {
        return ELDGrowthReason::AuthorityFault;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    if (Record.Build.Revision == MAX_uint64 || Record.Progression.Revision == MAX_uint64)
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    NewBuild.Revision = Record.Build.Revision + 1;
    NewProgression.Revision = bProgressionChanged ? Record.Progression.Revision + 1 : Record.Progression.Revision;
    if (const ELDGrowthReason BuildReason = LDProgression::ValidateBuild(Definitions, NewBuild); BuildReason != ELDGrowthReason::None)
    {
        return BuildReason;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason PointsReason = LDProgression::UnspentPoints(Definitions, NewBuild, NewProgression.CumulativeXP, Unspent);
        PointsReason != ELDGrowthReason::None)
    {
        return PointsReason;
    }
    // Only what Combat projects goes through it; a library card alone never moves its sources.
    TOptional<FLDPreparedCombatProjection> Projection;
    if (DevelopmentChangesCombat(Record.Build, NewBuild))
    {
        const FLDBuildProjectionInput Input = MakeProjectionInput(NewBuild);
        // A skill's terms are read at cast start and at release: nothing may change them in between.
        if (GameMode->Combat->BuildChangeTouchesWindup(ContenderId, Input))
        {
            return ELDGrowthReason::SkillWindingUp;
        }
        FLDCombatPrepareResult Prepared = GameMode->Combat->PrepareBuildChange(MakeCaller(ContenderId), Input,
            Record.CombatInstalled);
        if (!Prepared.IsSuccess())
        {
            const ELDGrowthReason CombatReason = DevelopmentCombatReason(Prepared.Error);
            if (CombatReason == ELDGrowthReason::DataInvalid || CombatReason == ELDGrowthReason::PrepareUnavailable)
            {
                UE_LOG(LogLDGrowth, Warning, TEXT("LD_GROWTH_BUILD_PROJECTION contender=%s %s: %s"), *ContenderId.ToString(),
                    LDGrowthWire::ReasonName(CombatReason), *Prepared.Message);
            }
            return CombatReason;
        }
        Projection.Emplace(MoveTemp(Prepared.Value.GetValue()));
    }
    // A build command commits in Transactions. A reward that only changes the record and never Combat's projection (the
    // extra final-mod option) lands in DeathsAndRewards like the other rewards of that kill.
    if (GameMode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
        && (Projection.IsSet() || GameMode->ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None))
    {
        return ELDGrowthReason::AuthorityFault;
    }

    // Everything is prepared and the permit re-checked; the install below cannot fail.
    if (Projection.IsSet())
    {
        GameMode->Combat->ApplyBuildChange(MoveTemp(Projection.GetValue()), Permit);
        Record.CombatInstalled.BuildRevision = NewBuild.Revision;
    }
    const FLDGrowthBuild Before = Record.Build;
    Record.Build = MoveTemp(NewBuild);
    Record.Progression = MoveTemp(NewProgression);
    NoteAcquired(Record, Before);
    DrawCardHead(ContenderId, Record);
    return ELDGrowthReason::None;
}

FLDResultGrowthPhase& ALDDevelopmentDirector::ReportPhase(FRecord& Record) const
{
    constexpr int32 FinalPhase = FLDTimelineParameters::TimedSegments + 1;
    if (Record.Report.IsEmpty()) { Record.Report.SetNum(FinalPhase + 1); }
    const ALDGameMode* GameMode = Mode();
    const int32 Phase = !GameMode ? 0 : GameMode->GetTimeline().GetStage() == ELDMatchStage::FinalField ? FinalPhase
        : GameMode->GetTimeline().GetRestIndex();
    return Record.Report[FMath::Clamp(Phase, 0, FinalPhase)];
}

void ALDDevelopmentDirector::NoteAcquired(FRecord& Record, const FLDGrowthBuild& Before) const
{
    // A delivery a slot took (opened by a level or set by the owner) joins the phase's skills once.
    for (const FLDLearnedActive& Active : Record.Build.Actives)
    {
        const int32 Was = Before.ActiveInSlot(Active.Slot);
        if (Before.Actives.IsValidIndex(Was) && Before.Actives[Was].Id == Active.Id) { continue; }
        FLDResultGrowthPhase& Phase = ReportPhase(Record);
        if (!Phase.Skills.ContainsByPredicate([&Active](const FLDResultBuildActive& Item)
            { return Item.DefinitionId == Active.Id && Item.Slot == Active.Slot; }))
        {
            FLDResultBuildActive& Item = Phase.Skills.AddDefaulted_GetRef();
            Item.DefinitionId = Active.Id;
            Item.Slot = Active.Slot;
        }
    }
    const auto Owned = [](const TArray<FLDCardInstance>& Cards)
    {
        TMap<FName, int32> Counts;
        for (const FLDCardInstance& Card : Cards) { ++Counts.FindOrAdd(Card.Id); }
        return Counts;
    };
    const TMap<FName, int32> Was = Owned(Before.Cards);
    const TMap<FName, int32> Now = Owned(Record.Build.Cards);
    FLDResultGrowthPhase* Report = nullptr;
    for (const TPair<FName, int32>& Pair : Now)
    {
        if (Pair.Value <= Was.FindRef(Pair.Key)) { continue; }
        if (!Report) { Report = &ReportPhase(Record); }
        Report->AcquiredCards.AddUnique(Pair.Key);
    }
}

FLDBuildReceipt ALDDevelopmentDirector::RejectPending(FRecord& Record, const FLDBuildCommand& Command,
    ELDGrowthReason Reason, const FLDGameplayWritePermit* Permit)
{
    const auto* PendingEntry = Record.Builds.GetPending();
    checkf(PendingEntry && PendingEntry->Command.RequestId == Command.RequestId && Reason != ELDGrowthReason::None,
        TEXT("A build rejection needs the pending request it finalizes and an explicit reason."));
    FLDBuildReceipt Receipt;
    DevelopmentFillHeader(Receipt.Header, Command, PendingEntry->Info, ELDReceiptOutcome::Rejected, Reason, Permit);
    DevelopmentFillCommand(Receipt, Command);
    // Current guards only as a sync hint; nothing was committed.
    Receipt.Header.Revisions.bHasBuild = true;
    Receipt.Header.Revisions.BuildRevision = Record.Build.Revision;
    Record.Builds.Finalize(Receipt);
    Record.Unpublished.Add(Receipt);
    return Receipt;
}

FLDPrepareGrowthResult ALDDevelopmentDirector::PrepareExperience(const FGuid& ContenderId, int64 GrantXP) const
{
    const FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        return DevelopmentPrepareFailure(ELDGrowthReason::NotContender, TEXT("The XP recipient has no growth record in this match."));
    }
    LDProgression::FExperienceChange Change;
    const FLDProgressionState& Current = Record->Progression;
    const ELDGrowthReason PlanReason = LDProgression::PlanExperience(Content->Get().Progression,
        Current.CumulativeXP, Record->Build.Level, GrantXP, Change);
    if (PlanReason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(PlanReason, TEXT("The XP grant does not fit the contender's progression."));
    }
    FLDPreparedGrowthChange Prepared;
    Prepared.ContenderId = ContenderId;
    Prepared.ExpectedBuildRevision = Record->Build.Revision;
    Prepared.ExpectedProgressionRevision = Record->Progression.Revision;
    Prepared.OldLevel = Record->Build.Level;
    Prepared.NewBuild = Record->Build;
    Prepared.NewProgression = Record->Progression;
    FLDGrowthBuild& NewBuild = Prepared.NewBuild;
    FLDProgressionState& NewProgression = Prepared.NewProgression;
    // A zero grant changes nothing and advances no revision.
    if (GrantXP > 0)
    {
        if (NewProgression.Revision == MAX_uint64)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The progression revision is exhausted."));
        }
        ++NewProgression.Revision;
        NewProgression.CumulativeXP = Change.NewXP;
    }
    if (Change.LevelAfter != Change.LevelBefore)
    {
        if (NewBuild.Revision == MAX_uint64)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The build revision is exhausted."));
        }
        NewBuild.Level = Change.LevelAfter;
        ++NewBuild.Revision;
        // Spec §6.4: each level crossed that CARDS.OfferEveryLevels divides queues one card offer in this same commit; the
        // level is reached once per match, so no reward, death or reconnect ever queues it again.
        const TArray<ELDCardOfferSource> LevelOffers = LDProgression::LevelUpOfferSources(Content->Get().Parameters,
            Change.LevelBefore, Change.LevelAfter);
        for (int32 Index = 0; Index < LevelOffers.Num(); ++Index)
        {
            uint16 First = 1, Last = 0;
            if (const ELDGrowthReason QueueReason = LDProgression::QueueCardOffers(NewProgression, LevelOffers[Index], 1, First, Last);
                QueueReason != ELDGrowthReason::None)
            {
                return DevelopmentPrepareFailure(QueueReason, TEXT("The level-up card offers do not fit the queue."));
            }
            if (Index == 0) { Prepared.OfferFirst = First; }
            Prepared.OfferLast = Last;
        }
        // A level that queues no card offer may drop an element build-card offer (ELEMENT.LevelDropChance), in this same commit.
        for (const int32 Level : LDProgression::ElementDropLevels(Content->Get().Parameters.Cards, Change.LevelBefore, Change.LevelAfter))
        {
            if (!LDProgression::ElementDropHits(LDProgression::ElementDropSeed(MatchSecret, ContenderId, 0x4c56000000ull + uint64(Level)),
                Content->Get().Parameters.ElementDrop.LevelChanceBp)) { continue; }
            uint16 First = 1, Last = 0;
            if (const ELDGrowthReason QueueReason = LDProgression::QueueCardOffers(NewProgression, ELDCardOfferSource::ElementCard, 1,
                First, Last); QueueReason != ELDGrowthReason::None)
            {
                return DevelopmentPrepareFailure(QueueReason, TEXT("The level-up element offer does not fit the queue."));
            }
            if (Prepared.OfferLast < Prepared.OfferFirst) { Prepared.OfferFirst = First; }
            Prepared.OfferLast = Last;
        }
    }
    // The points follow from the new level and XP; their derivation must hold before anything installs.
    int64 Unspent = 0;
    const ELDGrowthReason PointsReason = LDProgression::UnspentPoints(Content->Get(), NewBuild, NewProgression.CumulativeXP, Unspent);
    if (PointsReason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(PointsReason, TEXT("The points of the new level and XP do not derive."));
    }
    FLDPrepareGrowthResult Result;
    Result.Value.Emplace(MoveTemp(Prepared));
    return Result;
}

#if WITH_DEV_AUTOMATION_TESTS
FLDPrepareGrowthResult ALDDevelopmentDirector::DevPrepareEvaluationExperience(const FGuid& ContenderId, int64 GrantXP,
    const TArray<FName>& LevelCards) const
{
    FLDPrepareGrowthResult Result = PrepareExperience(ContenderId, GrantXP);
    if (!Result.IsSuccess()) { return Result; }
    FLDPreparedGrowthChange& Prepared = Result.Value.GetValue();
    const int32 Queued = Prepared.OfferLast >= Prepared.OfferFirst ? int32(Prepared.OfferLast) - int32(Prepared.OfferFirst) + 1 : 0;
    FLDProgressionState& Progression = Prepared.NewProgression;
    int32 Crossed = 0;
    for (int32 Index = Progression.CardQueue.Num() - Queued; Index < Progression.CardQueue.Num(); ++Index)
    {
        Crossed += Progression.CardQueue[Index] == ELDCardOfferSource::LevelUp ? 1 : 0;
    }
    if (LevelCards.Num() != Crossed)
    {
        return DevelopmentPrepareFailure(ELDGrowthReason::DataInvalid,
            *FString::Printf(TEXT("An evaluation preset names %d level cards for %d levels crossed."), LevelCards.Num(), Crossed));
    }
    // The preset replaces exactly the level-up offers this change queued (the build-card offers of those levels included):
    // each crossed card level receives its named card instead; element drops of those levels are dropped with them.
    Progression.CardQueue.SetNum(Progression.CardQueue.Num() - Queued);
    Progression.CardOffersEarned = uint16(Progression.CardOffersEarned - Queued);
    for (int32 Index = 0; Index < Crossed; ++Index)
    {
        uint16 Serial = 0;
        if (const ELDGrowthReason Reason = LDProgression::ReceiveCard(Content->Get(), Prepared.NewBuild, LevelCards[Index], 0, Serial);
            Reason != ELDGrowthReason::None)
        {
            return DevelopmentPrepareFailure(Reason, *FString::Printf(TEXT("'%s' is not a card of the approved catalog."),
                *LevelCards[Index].ToString()));
        }
    }
    Prepared.OfferFirst = 1;
    Prepared.OfferLast = 0;
    return Result;
}
#endif

FLDPrepareGrowthResult ALDDevelopmentDirector::PrepareFieldReward(const FGuid& ContenderId, int64 GrantXP, ELDFieldRewardKind Kind,
    FName Event, uint64 Serial, int32 PointScale, int32 FieldSegment) const
{
    FLDPrepareGrowthResult Result = PrepareExperience(ContenderId, GrantXP);
    if (!Result.IsSuccess())
    {
        return Result;
    }
    if (Kind == ELDFieldRewardKind::None)
    {
        // An XP-only map event (a personal commission) is still told to its owner through the field-reward history.
        if (!Event.IsNone() && Serial != 0)
        {
            FLDPreparedGrowthChange& Prepared = Result.Value.GetValue();
            FLDFieldRewardView& Record = Prepared.NewProgression.FieldRewards.AddDefaulted_GetRef();
            Record.Event = Event;
            Record.Serial = Serial;
            Record.XP = GrantXP;
            Record.Result = ELDFieldRewardResult::None;
            if (Prepared.NewProgression.Revision == Prepared.ExpectedProgressionRevision)
            {
                if (Prepared.NewProgression.Revision == MAX_uint64)
                {
                    return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The progression revision is exhausted."));
                }
                ++Prepared.NewProgression.Revision;
            }
        }
        return Result;
    }
    if (Event.IsNone() || Serial == 0)
    {
        return DevelopmentPrepareFailure(ELDGrowthReason::DataInvalid, TEXT("A field reward needs its event identity."));
    }
    FLDPreparedGrowthChange& Prepared = Result.Value.GetValue();
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    LDProgression::FFieldGrant Grant;
    const ELDGrowthReason DrawReason = LDProgression::DrawFieldReward(Definitions, Prepared.NewBuild, Kind,
        LDProgression::FieldRewardSeed(MatchSecret, ContenderId, Event, Serial), Grant, PointScale);
    if (DrawReason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(DrawReason, TEXT("The field reward does not draw from the approved supply."));
    }
    // Phase 2D: past FIELD.EventPointSoftCap within one timed field segment an event's points pay half (the final spray and
    // the bounty card offer are not field event points). A reward owed across boundaries counts against the segment it was
    // earned in (FieldSegment), not the one its retry settles in.
    if (Grant.Result == ELDFieldRewardResult::Points && Kind != ELDFieldRewardKind::FinalSpray)
    {
        const ALDGameMode* GameMode = Mode();
        const int32 Segment = FieldSegment != LDProgression::FieldSegmentNow ? FieldSegment
            : GameMode && GameMode->GetTimeline().GetStage() == ELDMatchStage::Field
                ? int32(GameMode->GetTimeline().GetFieldSegment()) : LDProgression::NoFieldSegment;
        if (Segment >= 0 && Segment < int32(UE_ARRAY_COUNT(Prepared.NewProgression.EventPointsInSegment)))
        {
            int64& Tally = Prepared.NewProgression.EventPointsInSegment[Segment];
            const int64 Raw = Grant.Points;
            Grant.Points = LDProgression::CapEventPoints(Tally, Raw, Definitions.Parameters.Economy.EventPointSoftCap,
                Definitions.Parameters.Economy.EventPointOverflowBp);
            Tally = Raw > MAX_int64 - Tally ? MAX_int64 : Tally + Raw;
            Grant.RawPoints = Raw;
        }
    }
    const FLDGrowthBuild BuildBefore = Prepared.NewBuild;
    const uint16 EarnedBefore = Prepared.NewProgression.CardOffersEarned;
    const ELDGrowthReason GrantReason = LDProgression::ApplyFieldGrant(Definitions, Grant, Event, Serial, GrantXP,
        Prepared.NewBuild, Prepared.NewProgression);
    if (GrantReason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(GrantReason, TEXT("The field reward does not fit the contender's build."));
    }
    // One revision step each for the whole reward, whether or not the XP part already moved it.
    if (Prepared.NewBuild.Revision == Prepared.ExpectedBuildRevision
        && (Prepared.NewBuild.StatPoints != BuildBefore.StatPoints
            || Prepared.NewBuild.AwardedPoints != BuildBefore.AwardedPoints))
    {
        if (Prepared.NewBuild.Revision == MAX_uint64)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The build revision is exhausted."));
        }
        ++Prepared.NewBuild.Revision;
    }
    if (Prepared.NewProgression.Revision == Prepared.ExpectedProgressionRevision)
    {
        if (Prepared.NewProgression.Revision == MAX_uint64)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The progression revision is exhausted."));
        }
        ++Prepared.NewProgression.Revision;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = LDProgression::ValidateBuild(Definitions, Prepared.NewBuild); Reason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(Reason, TEXT("The field reward leaves an invalid build."));
    }
    if (const ELDGrowthReason Reason = LDProgression::UnspentPoints(Definitions, Prepared.NewBuild, Prepared.NewProgression.CumulativeXP,
            Unspent); Reason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(Reason, TEXT("The points of the field reward do not derive."));
    }
    // A field card offer joins the queue behind the level-up ones this change queued.
    if (Prepared.NewProgression.CardOffersEarned != EarnedBefore)
    {
        if (Prepared.OfferLast < Prepared.OfferFirst) { Prepared.OfferFirst = Prepared.NewProgression.CardOffersEarned; }
        Prepared.OfferLast = Prepared.NewProgression.CardOffersEarned;
    }
    Prepared.Field = MoveTemp(Grant);
    return Result;
}

FLDPrepareGrowthResult ALDDevelopmentDirector::PrepareDeathShare(const FGuid& ContenderId, int64 GrantXP, int64 BonusStatPoints,
    const TArray<ELDCardOfferSource>& ExtraOffers, int32 PvPKillSegment) const
{
    FLDPrepareGrowthResult Result = PrepareExperience(ContenderId, GrantXP);
    if (!Result.IsSuccess() || (BonusStatPoints <= 0 && ExtraOffers.IsEmpty() && PvPKillSegment == INDEX_NONE))
    {
        return Result;
    }
    FLDPreparedGrowthChange& Prepared = Result.Value.GetValue();
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const int64 AwardedBefore = Prepared.NewBuild.AwardedPoints;
    const uint16 EarnedBefore = Prepared.NewProgression.CardOffersEarned;
    int64 TotalBonusPoints = BonusStatPoints;
    TArray<ELDCardOfferSource> QueuedOffers = ExtraOffers;
    if (PvPKillSegment >= 0 && PvPKillSegment < 4)
    {
        uint8& Kills = Prepared.NewProgression.PvPKillsInSegment[PvPKillSegment];
        if (Kills < Definitions.Parameters.KillPointsPerSegment)
        {
            if (TotalBonusPoints == MAX_int64)
            {
                return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("Kill stat points overflowed."));
            }
            TotalBonusPoints += 1;
        }
        if (Kills < MAX_uint8) { ++Kills; }
    }
    for (const ELDCardOfferSource Source : QueuedOffers)
    {
        uint16 First = 0, Last = 0;
        if (const ELDGrowthReason Reason = LDProgression::QueueCardOffers(Prepared.NewProgression, Source, 1, First, Last);
            Reason != ELDGrowthReason::None)
        {
            return DevelopmentPrepareFailure(Reason, TEXT("Could not queue death reward card offer."));
        }
    }
    if (TotalBonusPoints > 0)
    {
        if (Prepared.NewBuild.AwardedPoints > MAX_int64 - TotalBonusPoints)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("Awarded stat points overflowed."));
        }
        Prepared.NewBuild.AwardedPoints += TotalBonusPoints;
    }
    if (Prepared.NewBuild.Revision == Prepared.ExpectedBuildRevision && Prepared.NewBuild.AwardedPoints != AwardedBefore)
    {
        if (Prepared.NewBuild.Revision == MAX_uint64)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The build revision is exhausted."));
        }
        ++Prepared.NewBuild.Revision;
    }
    if (Prepared.NewProgression.Revision == Prepared.ExpectedProgressionRevision
        && (Prepared.NewProgression.CardOffersEarned != EarnedBefore || PvPKillSegment != INDEX_NONE))
    {
        if (Prepared.NewProgression.Revision == MAX_uint64)
        {
            return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("The progression revision is exhausted."));
        }
        ++Prepared.NewProgression.Revision;
    }
    if (Prepared.NewProgression.CardOffersEarned != EarnedBefore)
    {
        if (Prepared.OfferLast < Prepared.OfferFirst) { Prepared.OfferFirst = EarnedBefore + 1; }
        Prepared.OfferLast = Prepared.NewProgression.CardOffersEarned;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = LDProgression::ValidateBuild(Definitions, Prepared.NewBuild); Reason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(Reason, TEXT("Death share leaves an invalid build."));
    }
    if (const ELDGrowthReason Reason = LDProgression::UnspentPoints(Definitions, Prepared.NewBuild,
        Prepared.NewProgression.CumulativeXP, Unspent); Reason != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(Reason, TEXT("Death share points do not derive."));
    }
    return Result;
}

void ALDDevelopmentDirector::ApplyPreparedGrowth(FLDPreparedGrowthChange&& Prepared, const FLDGameplayWritePermit& Permit)
{
    ALDGameMode* GameMode = Mode();
    checkf(GameMode && GameMode->Growth
        && (Permit.GetPhase() == ELDCommitPhase::Transactions || Permit.GetPhase() == ELDCommitPhase::DeathsAndRewards)
        && GameMode->ValidateWritePermit(Permit, Permit.GetPhase()) == ELDCommitReject::None,
        TEXT("Growth apply needs the current Transactions or DeathsAndRewards permit of one uninterrupted commit."));
    FRecord* Record = Records.Find(Prepared.ContenderId);
    checkf(Record && Record->Build.Revision == Prepared.ExpectedBuildRevision
        && Record->Progression.Revision == Prepared.ExpectedProgressionRevision,
        TEXT("Growth plan no longer matches the contender; prepare and apply must be one uninterrupted commit."));
    const FLDGrowthBuild Before = Record->Build;
    Record->Build = MoveTemp(Prepared.NewBuild);
    Record->Progression = MoveTemp(Prepared.NewProgression);
    NoteAcquired(*Record, Before);
    if (Prepared.bCombatInstall)
    {
        Record->CombatInstalled = Prepared.CombatInstall;
    }
    // A newly queued card offer draws now.
    DrawCardHead(Prepared.ContenderId, *Record);
    GameMode->Growth->MarkDirty(Prepared.ContenderId);
}

void ALDDevelopmentDirector::DrawCardHead(const FGuid& ContenderId, FRecord& Record)
{
    if (!Content.IsValid())
    {
        return;
    }
    bool bDrawn = false;
    const ELDGrowthReason Reason = LDProgression::RefreshCardOffer(Content->Get(), Record.Build, Record.Progression, MatchSecret,
        ContenderId, bDrawn);
    const ALDGameMode* GameMode = Mode();
    const int64 NowMs = GameMode ? GameMode->GetAuthorityNowMs() : int64(0);
    if (Reason != ELDGrowthReason::None)
    {
        // A validated catalog always fills an offer (BeginMatch); the queue keeps its head for the next change.
        UE_LOG(LogLDGrowth, Error, TEXT("LD_CARD_OFFER_FAULT t=%lld contender=%s reason=%s"), NowMs, *LDLog::Id(ContenderId),
            LDGrowthWire::ReasonName(Reason));
        return;
    }
    if (bDrawn)
    {
        // Host playtest record of the cards shown: the newest drawn offer (the last banked one, else the head).
        const FLDCardOfferState& Offer = Record.Progression.BankedOffers.IsEmpty() ? Record.Progression.CardOffer.GetValue()
            : Record.Progression.BankedOffers.Last();
        UE_LOG(LogLDGrowth, Log, TEXT("LD_CARD_OFFER t=%lld contender=%s ordinal=%u source=%s level=%u cards=%s queued=%d"), NowMs,
            *LDLog::Id(ContenderId), uint32(Offer.Ordinal), *LDLog::EnumName(Offer.Source), uint32(Record.Build.Level),
            *FString::JoinBy(Offer.Options, TEXT(","), [](FName Id) { return Id.ToString(); }), Record.Progression.CardQueue.Num());
    }
}

FLDBuildProjectionInput ALDDevelopmentDirector::MakeProjectionInput(const FLDGrowthBuild& Build) const
{
    return LDProgression::CombatProjectionInput(Content.IsValid() ? &Content->Get() : nullptr, Build);
}

FLDCombatCaller ALDDevelopmentDirector::MakeCaller(const FGuid& ContenderId) const
{
    FLDCombatCaller Caller;
    Caller.Match = Match;
    Caller.Kind = ELDVictimKind::Contender;
    Caller.EntityId = ContenderId;
    return Caller;
}

bool ALDDevelopmentDirector::ReadCombatInstalled(const FGuid& ContenderId, FLDExpectedBuildVersions& Out) const
{
    Out = FLDExpectedBuildVersions();
    const FRecord* Record = Records.Find(ContenderId);
    if (!Record)
    {
        return false;
    }
    Out = Record->CombatInstalled;
    return true;
}

const FLDGrowthBuild* ALDDevelopmentDirector::FindBuild(const FGuid& ContenderId) const
{
    const FRecord* Record = Records.Find(ContenderId);
    return Record ? &Record->Build : nullptr;
}

const FLDProgressionState* ALDDevelopmentDirector::FindProgression(const FGuid& ContenderId) const
{
    const FRecord* Record = Records.Find(ContenderId);
    return Record ? &Record->Progression : nullptr;
}

void ALDDevelopmentDirector::TakeFinalReceipts(const FGuid& ContenderId, TArray<FLDBuildReceipt>& Out)
{
    if (FRecord* Record = Records.Find(ContenderId))
    {
        Out.Append(MoveTemp(Record->Unpublished));
        Record->Unpublished.Reset();
    }
}

#if WITH_DEV_AUTOMATION_TESTS
ELDGrowthReason ALDDevelopmentDirector::DevAllocatePoints(const FGuid& ContenderId, FName StatId, int64 Amount,
    const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const int32 StatIndex = Definitions.StatDesignIndex(StatId.ToString());
    if (StatIndex == INDEX_NONE)
    {
        Detail = FString::Printf(TEXT("'%s' is not a stat of the approved catalog."), *StatId.ToString());
        return ELDGrowthReason::InvalidOption;
    }
    int64 Unspent = 0;
    const ELDGrowthReason PointsReason = LDProgression::UnspentPoints(Definitions, Record->Build, Record->Progression.CumulativeXP,
        Unspent);
    if (PointsReason != ELDGrowthReason::None)
    {
        Detail = TEXT("The committed points do not derive.");
        return PointsReason;
    }
    if (Amount < 1 || Amount > Unspent)
    {
        Detail = FString::Printf(TEXT("%lld points asked, %lld unspent."), Amount, Unspent);
        return ELDGrowthReason::NotEnoughPoints;
    }
    FLDGrowthBuild NewBuild = Record->Build;
    if (NewBuild.StatPoints[StatIndex] > MAX_int32 - Amount)
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    NewBuild.StatPoints[StatIndex] += int32(Amount);
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None)
    {
        Detail = FString::Printf(TEXT("%s %d points, %lld unspent"), *StatId.ToString(), Record->Build.StatPoints[StatIndex],
            Unspent - Amount);
    }
    return Reason;
}

ELDGrowthReason ALDDevelopmentDirector::DevApplyBreakoutPreset(const FGuid& ContenderId, FName PresetId,
    const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    const FLDBreakoutPreset* Preset = LDBreakoutPresets::Find(PresetId);
    if (!Record || !Content.IsValid())
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    if (!Preset)
    {
        Detail = FString::Printf(TEXT("'%s' is not a breakout preset."), *PresetId.ToString());
        return ELDGrowthReason::InvalidOption;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    FLDGrowthBuild NewBuild;
    int64 XP = 0;
    if (!LDBreakoutPresets::Build(Definitions, *Preset, NewBuild, XP, Detail))
    {
        return ELDGrowthReason::DataInvalid;
    }
    // Serials keep rising across the match, so no earlier command names one of these cards.
    const uint16 Base = uint16(Record->Build.NextCardSerial - 1);
    if (int32(NewBuild.NextCardSerial) + int32(Base) > int32(MAX_uint16))
    {
        Detail = TEXT("The card serials are exhausted.");
        return ELDGrowthReason::CapacityExceeded;
    }
    for (FLDCardInstance& Card : NewBuild.Cards) { Card.Serial = uint16(Card.Serial + Base); }
    NewBuild.NextCardSerial = uint16(NewBuild.NextCardSerial + Base);
    FLDProgressionState NewProgression = Record->Progression;
    NewProgression.CumulativeXP = XP;
    NewProgression.CardQueue.Reset();
    NewProgression.CardOffer.Reset();
    NewProgression.BankedOffers.Reset();
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), true, Permit);
    if (Reason == ELDGrowthReason::None)
    {
        Detail = FString::Printf(TEXT("%s: level %u, %d cards installed"), Preset->Label, uint32(Record->Build.Level),
            LDProgression::InstalledCards(Definitions, Record->Build));
        UE_LOG(LogLDGrowth, Log, TEXT("LD_DEV_BREAKOUT_PRESET contender=%s preset=%s level=%u cards=%d"),
            *LDLog::Id(ContenderId), Preset->Id, uint32(Record->Build.Level), LDProgression::InstalledCards(Definitions, Record->Build));
    }
    return Reason;
}

#endif

ELDGrowthReason ALDDevelopmentDirector::DevGrantCard(const FGuid& ContenderId, FName CardId, int64 Count,
    const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    if (Count < 1 || Count > 20)
    {
        Detail = TEXT("Grant 1 to 20 copies at a time.");
        return ELDGrowthReason::NumericDomain;
    }
    const FLDDemoCardDefinition* Card = nullptr;
    if (!Content->FindCardByName(CardId, Card, Detail) || !Card)
    {
        return ELDGrowthReason::InvalidOption;
    }
    FLDGrowthBuild NewBuild = Record->Build;
    if (int32(NewBuild.NextCardSerial) + int32(Count) > int32(MAX_uint16))
    {
        Detail = TEXT("The card serials are exhausted.");
        return ELDGrowthReason::CapacityExceeded;
    }
    for (int64 Index = 0; Index < Count; ++Index)
    {
        FLDCardInstance& Copy = NewBuild.Cards.AddDefaulted_GetRef();
        Copy.Serial = NewBuild.NextCardSerial++;
        Copy.Id = CardId;
    }
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None)
    {
        Detail = FString::Printf(TEXT("%s x%lld into the library"), *CardId.ToString(), Count);
        UE_LOG(LogLDGrowth, Log, TEXT("LD_DEV_GRANT_CARD contender=%s card=%s count=%lld"), *LDLog::Id(ContenderId),
            *CardId.ToString(), Count);
    }
    return Reason;
}

namespace
{
// The context a DEV free-build command checks the build rules under: the contender's real life phase and stage, with
// the field build lock and the rest lock lifted (a closed match stays closed).
LDProgression::FBuildContext DevelopmentFreeBuildContext(LDProgression::FBuildContext Context)
{
    if (Context.Stage == LDProgression::EMatchStage::Live || Context.Stage == LDProgression::EMatchStage::RestLocked
        || Context.Stage == LDProgression::EMatchStage::BrawlPick || Context.Stage == LDProgression::EMatchStage::BrawlFight)
    {
        Context.Stage = LDProgression::EMatchStage::Rest;
    }
    return Context;
}
}

ELDGrowthReason ALDDevelopmentDirector::DevSetSkill(const FGuid& ContenderId, uint8 Slot, FName Delivery, uint8 Mode,
    const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    LDProgression::FBuildContext Context;
    uint32 Life = 0;
    if (!Record || !Content.IsValid() || !ReadBuildContext(ContenderId, Context, Life))
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    FLDGrowthBuild Opened = Record->Build;
    // A locked slot opens first (with its default delivery), as a rest would open it.
    if (Slot >= LDProgression::UnlockedSlots(Definitions, Opened))
    {
        Opened.SlotCount = uint8(FMath::Min<int32>(Slot + 1, Definitions.Progression.ActiveSlots));
        if (const ELDGrowthReason Reason = LDProgression::OpenSlots(Definitions, Opened); Reason != ELDGrowthReason::None)
        {
            Detail = TEXT("The slot has no default delivery to open with.");
            return Reason;
        }
    }
    FLDGrowthBuild NewBuild = Opened;
    bool bChanged = Opened.SlotCount != Record->Build.SlotCount;
    const int32 Held = Opened.ActiveInSlot(Slot);
    if (Held == INDEX_NONE || Opened.Actives[Held].Id != Delivery)
    {
        bChanged = true;
        FName Replaced;
        TArray<uint16> Reclaimed;
        const ELDGrowthReason Reason = LDProgression::ApplySetDelivery(Definitions, Opened, Slot, Delivery,
            DevelopmentFreeBuildContext(Context), NewBuild, Replaced, Reclaimed);
        if (Reason != ELDGrowthReason::None)
        {
            Detail = FString::Printf(TEXT("%s cannot go into slot %u (%s)"), *Delivery.ToString(), uint32(Slot), LDGrowthWire::ReasonName(Reason));
            return Reason;
        }
        Detail = Reclaimed.IsEmpty() ? FString::Printf(TEXT("%s in slot %u"), *Delivery.ToString(), uint32(Slot))
            : FString::Printf(TEXT("%s in slot %u, %d cards back to the library"), *Delivery.ToString(), uint32(Slot), Reclaimed.Num());
    }
    else
    {
        Detail = FString::Printf(TEXT("%s is already in slot %u"), *Delivery.ToString(), uint32(Slot));
    }
    // The slot's 攻击/非攻击 toggle, through the same rule as the build page (cards the mode no longer takes go back).
    const int32 Now = NewBuild.ActiveInSlot(Slot);
    if (Mode != 0 && Now != INDEX_NONE && NewBuild.Actives[Now].bNonAttack != (Mode == 2))
    {
        FLDGrowthBuild Toggled;
        TArray<uint16> Back;
        const ELDGrowthReason Reason = LDProgression::ApplySetNonAttack(Definitions, NewBuild, Slot, Mode == 2,
            DevelopmentFreeBuildContext(Context), Toggled, Back);
        if (Reason != ELDGrowthReason::None)
        {
            Detail = FString::Printf(TEXT("slot %u cannot switch its attack mode (%s)"), uint32(Slot), LDGrowthWire::ReasonName(Reason));
            return Reason;
        }
        NewBuild = MoveTemp(Toggled);
        Detail += Mode == 2 ? TEXT(", non-attack") : TEXT(", attack");
        bChanged = true;
    }
    if (!bChanged) { return ELDGrowthReason::None; }
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None)
    {
        UE_LOG(LogLDGrowth, Log, TEXT("LD_DEV_SET_SKILL contender=%s slot=%u delivery=%s"), *LDLog::Id(ContenderId), uint32(Slot),
            *Delivery.ToString());
    }
    return Reason;
}

ELDGrowthReason ALDDevelopmentDirector::DevInstallCard(const FGuid& ContenderId, FName CardId, uint8 Place, ELDDemoElement Element,
    uint8 Pick, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    LDProgression::FBuildContext Context;
    uint32 Life = 0;
    if (!Record || !Content.IsValid() || !ReadBuildContext(ContenderId, Context, Life))
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const FLDDemoCardDefinition* Card = nullptr;
    if (!Content->FindCardByName(CardId, Card, Detail) || !Card)
    {
        return ELDGrowthReason::InvalidOption;
    }
    FLDCardTarget Target;
    if (Place <= 2)
    {
        const int32 Index = Record->Build.ActiveInSlot(Place);
        if (Index == INDEX_NONE)
        {
            Detail = FString::Printf(TEXT("Slot %u holds no skill; equip one first."), uint32(Place));
            return ELDGrowthReason::InvalidTarget;
        }
        Target.Kind = ELDCardTargetKind::Skill;
        Target.Active = Record->Build.Actives[Index].Id;
    }
    else
    {
        Target.Kind = Place == 3 ? ELDCardTargetKind::Dash : ELDCardTargetKind::Body;
        // A dash or body card that picks a skill names one learned skill: the asked slot or its default pick.
        if (LDSkillCraft::PicksSkill(*Card))
        {
            if (Pick > 0)
            {
                const int32 Index = Record->Build.ActiveInSlot(uint8(Pick - 1));
                if (Index == INDEX_NONE)
                {
                    Detail = FString::Printf(TEXT("Slot %u holds no skill to pick."), uint32(Pick - 1));
                    return ELDGrowthReason::InvalidTarget;
                }
                Target.Active = Record->Build.Actives[Index].Id;
            }
            else
            {
                FLDCardTarget Default;
                if (!LDProgression::DefaultCardTarget(Definitions, Record->Build, CardId, Default) || Default.Active.IsNone())
                {
                    Detail = TEXT("This card picks a skill and no learned skill takes it.");
                    return ELDGrowthReason::InvalidTarget;
                }
                Target.Active = Default.Active;
            }
        }
    }
    if (!Card->ChooseElements.IsEmpty())
    {
        Target.Element = Element == ELDDemoElement::None ? Card->ChooseElements[0] : Element;
    }
    else if (Element != ELDDemoElement::None)
    {
        Detail = TEXT("This card offers no element choice.");
        return ELDGrowthReason::InvalidTarget;
    }
    FLDGrowthBuild Received = Record->Build;
    uint16 Serial = 0;
    if (const ELDGrowthReason Reason = LDProgression::ReceiveCard(Definitions, Received, CardId, 0, Serial); Reason != ELDGrowthReason::None)
    {
        Detail = TEXT("The card could not enter the library.");
        return Reason;
    }
    FLDGrowthBuild NewBuild;
    const ELDGrowthReason Reason = LDProgression::ApplyInstallCard(Definitions, Received, Serial, Target,
        DevelopmentFreeBuildContext(Context), NewBuild);
    if (Reason != ELDGrowthReason::None)
    {
        Detail = FString::Printf(TEXT("%s cannot be installed there (%s)"), *CardId.ToString(), LDGrowthWire::ReasonName(Reason));
        return Reason;
    }
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Installed = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Installed == ELDGrowthReason::None)
    {
        Detail = FString::Printf(TEXT("%s installed"), *CardId.ToString());
        UE_LOG(LogLDGrowth, Log, TEXT("LD_DEV_INSTALL_CARD contender=%s card=%s place=%u"), *LDLog::Id(ContenderId),
            *CardId.ToString(), uint32(Place));
    }
    return Installed;
}

ELDGrowthReason ALDDevelopmentDirector::DevUnlockSlots(const FGuid& ContenderId, uint8 Count, const FLDGameplayWritePermit& Permit,
    FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const uint8 Wanted = uint8(FMath::Min<int32>(Count, Definitions.Progression.ActiveSlots));
    if (Wanted <= Record->Build.SlotCount)
    {
        Detail = FString::Printf(TEXT("%u slots are already open"), uint32(Record->Build.SlotCount));
        return ELDGrowthReason::None;
    }
    FLDGrowthBuild NewBuild = Record->Build;
    NewBuild.SlotCount = Wanted;
    if (const ELDGrowthReason Reason = LDProgression::OpenSlots(Definitions, NewBuild); Reason != ELDGrowthReason::None)
    {
        Detail = TEXT("A slot has no default delivery to open with.");
        return Reason;
    }
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None) { Detail = FString::Printf(TEXT("%u slots open"), uint32(Wanted)); }
    return Reason;
}

ELDGrowthReason ALDDevelopmentDirector::DevClearCards(const FGuid& ContenderId, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    const int32 Owned = Record->Build.Cards.Num();
    if (Owned == 0)
    {
        Detail = TEXT("No cards to clear");
        return ELDGrowthReason::None;
    }
    FLDGrowthBuild NewBuild = Record->Build;
    // Serials keep rising (NextCardSerial stays), so no later command names a cleared card.
    NewBuild.Cards.Reset();
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None) { Detail = FString::Printf(TEXT("%d cards cleared"), Owned); }
    return Reason;
}

ELDGrowthReason ALDDevelopmentDirector::DevSpendPoints(const FGuid& ContenderId, int64 Points, const FLDGameplayWritePermit& Permit,
    FString& Detail)
{
    Detail.Reset();
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        Detail = TEXT("The contender has no growth record in this match.");
        return ELDGrowthReason::NotContender;
    }
    if (Points < 1 || Record->Build.ShopSpentPoints > MAX_int64 - Points) { return ELDGrowthReason::NumericDomain; }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = LDProgression::UnspentPoints(Content->Get(), Record->Build, Record->Progression.CumulativeXP, Unspent);
        Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Unspent < Points)
    {
        Detail = FString::Printf(TEXT("%lld unspent, %lld asked"), Unspent, Points);
        return ELDGrowthReason::NotEnoughPoints;
    }
    FLDGrowthBuild NewBuild = Record->Build;
    NewBuild.ShopSpentPoints += Points;
    FLDProgressionState NewProgression = Record->Progression;
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(NewBuild), MoveTemp(NewProgression), false, Permit);
    if (Reason == ELDGrowthReason::None) { Detail = FString::Printf(TEXT("%lld points spent"), Points); }
    return Reason;
}

#if WITH_DEV_AUTOMATION_TESTS
FLDPrepareGrowthResult ALDDevelopmentDirector::DevPrepareReset(const FGuid& ContenderId) const
{
    const FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content.IsValid())
    {
        return DevelopmentPrepareFailure(ELDGrowthReason::NotContender, TEXT("The reset contender has no growth record in this match."));
    }
    if (Record->Build.Revision == MAX_uint64 || Record->Progression.Revision == MAX_uint64)
    {
        return DevelopmentPrepareFailure(ELDGrowthReason::ArithmeticOverflow, TEXT("A growth revision is exhausted."));
    }
    FLDPreparedGrowthChange Prepared;
    Prepared.ContenderId = ContenderId;
    Prepared.ExpectedBuildRevision = Record->Build.Revision;
    Prepared.ExpectedProgressionRevision = Record->Progression.Revision;
    Prepared.OldLevel = Record->Build.Level;
    // The BeginMatch state with every revision still rising; Apply draws the opening card offer.
    Prepared.NewBuild = LDProgression::StartBuild(Content->Get(),
        LDRuleset::OfWorld(GetWorld()) != ELDRuleset::Classic ? Content->Get().Progression.ActiveSlots : 1);
    Prepared.NewBuild.Revision = Record->Build.Revision + 1;
    Prepared.NewProgression = FLDProgressionState();
    Prepared.NewProgression.Revision = Record->Progression.Revision + 1;
    // The opening card offer and the free rerolls again; card serials and offer revisions keep rising, so no old command
    // names a new card or offer.
    Prepared.NewBuild.NextCardSerial = Record->Build.NextCardSerial;
    Prepared.NewProgression.LastCardOfferRevision = Record->Progression.LastCardOfferRevision;
    Prepared.NewProgression.CardOffersEarned = Record->Progression.CardOffersEarned;
    if (LDProgression::QueueCardOffers(Prepared.NewProgression, LDProgression::OpeningSource(Content->Get()), 1, Prepared.OfferFirst,
        Prepared.OfferLast)
        != ELDGrowthReason::None)
    {
        return DevelopmentPrepareFailure(ELDGrowthReason::CapacityExceeded, TEXT("The card offer ordinals are exhausted."));
    }
    Prepared.NewProgression.CardRerollsGranted = Content->Get().Parameters.Cards.FreeRerolls;
    FLDPrepareGrowthResult Result;
    Result.Value.Emplace(MoveTemp(Prepared));
    return Result;
}

ELDGrowthReason ALDDevelopmentDirector::DevApplyResearchBuild(const FGuid& ContenderId, const FLDResearchBuild& Recipe,
    const FLDGameplayWritePermit& Permit, FString& Detail)
{
    FRecord* Record = Records.Find(ContenderId);
    if (!Record || !Content) { Detail = TEXT("参赛者的成长记录未就绪。"); return ELDGrowthReason::NotContender; }
    FLDGrowthBuild Build;
    const ELDGrowthReason Compiled = LDResearch::Compile(Content->Get(), Recipe, Record->Build.NextCardSerial, Build, Detail);
    if (Compiled != ELDGrowthReason::None) { return Compiled; }
    FLDProgressionState Progression = Record->Progression;
    Progression.CumulativeXP = Recipe.XP;
    Progression.CardQueue.Reset(); Progression.CardOffer.Reset(); Progression.BankedOffers.Reset();
    const ELDGrowthReason Reason = InstallBuild(ContenderId, *Record, MoveTemp(Build), MoveTemp(Progression), true, Permit);
    if (Reason != ELDGrowthReason::None) { Detail = LDGrowthWire::ReasonName(Reason); }
    else { Detail = TEXT("构筑已原子替换；卡牌身份与修订递增，冷却、临时效果和测试属性不变。"); }
    return Reason;
}

#endif
