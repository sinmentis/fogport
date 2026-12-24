#include "AI/LDOpponentRequests.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDDemoContentIds.h"
#include "Navigation/LDOrderTypes.h"

namespace LDOpponentRequests
{
namespace Detail
{
bool Fail(FString& Error, const TCHAR* Message)
{
    Error = Message;
    return false;
}

const FLDOpponentPOI* FindPlace(const TArray<FLDOpponentPOI>& POIs, FName Id)
{
    return POIs.FindByPredicate([Id](const FLDOpponentPOI& POI) { return POI.Id == Id; });
}

ELDCombatEntry EntryOf(ELDOpponentSourceSlot Source)
{
    switch (Source)
    {
    case ELDOpponentSourceSlot::Q: return ELDCombatEntry::Q;
    case ELDOpponentSourceSlot::W: return ELDCombatEntry::W;
    case ELDOpponentSourceSlot::E: return ELDCombatEntry::E;
    case ELDOpponentSourceSlot::Dash: return ELDCombatEntry::Dash;
    default: return ELDCombatEntry::None;
    }
}

ELDOpponentSettle SettleHeader(const FLDGrowthReceiptHeader& Header)
{
    switch (Header.Outcome)
    {
    case ELDReceiptOutcome::Applied: return ELDOpponentSettle::Succeeded;
    case ELDReceiptOutcome::Rejected: return SettleGrowthRejection(LDGrowthWire::Reason(Header.Reason));
    default: return ELDOpponentSettle::Failed;
    }
}

ELDOpponentSettle SettleLookup(ELDReceiptLookup Lookup, bool bHasReceipt, const FLDGrowthReceiptHeader& Header)
{
    switch (Lookup)
    {
    case ELDReceiptLookup::Pending: return ELDOpponentSettle::InFlight;
    case ELDReceiptLookup::Final: return bHasReceipt ? SettleHeader(Header) : ELDOpponentSettle::Failed;
    // The record is gone or belongs to another match: re-read the current projection instead of guessing.
    case ELDReceiptLookup::NotFound:
    case ELDReceiptLookup::ReceiptExpired:
    case ELDReceiptLookup::InvalidContext: return ELDOpponentSettle::Dropped;
    default: return ELDOpponentSettle::Failed;
    }
}
}

bool ToOutcome(ELDOpponentSettle Settle, ELDOpponentOutcome& Out)
{
    switch (Settle)
    {
    case ELDOpponentSettle::Succeeded: Out = ELDOpponentOutcome::Succeeded; return true;
    case ELDOpponentSettle::Failed: Out = ELDOpponentOutcome::Failed; return true;
    case ELDOpponentSettle::TargetLost: Out = ELDOpponentOutcome::TargetLost; return true;
    default: return false;
    }
}

bool NextMoveIdentity(const FLDMoveIdentity& Last, uint32 Generation, uint32 Life, bool bStop, FLDMoveIdentity& Out)
{
    if (Generation == 0 || Life == 0) { return false; }
    const bool bSameLife = Last.Match == Generation && Last.Life == Life;
    const uint32 PriorOrder = bSameLife ? Last.Order : 0;
    const uint32 PriorEpoch = bSameLife ? Last.Epoch : 0;
    if (PriorOrder == MAX_uint32 || (bStop && PriorEpoch == MAX_uint32)) { return false; }
    Out.Match = Generation;
    Out.Life = Life;
    Out.Order = PriorOrder + 1;
    Out.Epoch = bStop ? PriorEpoch + 1 : PriorEpoch;
    return true;
}

bool BuildOrder(const FLDOpponentBodyIntent& Intent, const TArray<FLDOpponentPOI>& POIs, const FLDMoveIdentity& Identity,
    FLDSpatialOrderRequest& Out, FString& Error)
{
    using namespace Detail;
    Out = FLDSpatialOrderRequest();
    Out.Identity = Identity;
    switch (Intent.Kind)
    {
    case ELDOpponentBodyKind::MoveGround:
    {
        // A ground point clicked on a known surface, as a player's click sends it; Navigation validates and paths it.
        if (Intent.POI.IsNone() && !Intent.Surface.IsNone())
        {
            Out.Kind = ELDSpatialOrderKind::MoveGround;
            Out.GroundCm = Intent.Point;
            Out.SurfaceHint = Intent.Surface;
            break;
        }
        const FLDOpponentPOI* Place = FindPlace(POIs, Intent.POI);
        if (!Place || Place->SurfaceId.IsNone())
        {
            return Fail(Error, TEXT("MoveGround needs a registered public place and its surface."));
        }
        Out.Kind = ELDSpatialOrderKind::MoveGround;
        Out.GroundCm = Place->FootCm;
        Out.SurfaceHint = Place->SurfaceId;
        break;
    }
    case ELDOpponentBodyKind::AttackUnit:
        if (!Intent.Handle.IsValid() || Intent.Epoch == 0)
        {
            return Fail(Error, TEXT("AttackUnit needs a current observation handle and its epoch."));
        }
        Out.Kind = ELDSpatialOrderKind::AttackUnit;
        Out.Observed = Intent.Handle;
        Out.ObservationEpoch = Intent.Epoch;
        break;
    default:
        return Fail(Error, TEXT("Only MoveGround and AttackUnit intents become spatial orders."));
    }
    if (!Out.HasValidShape()) { return Fail(Error, TEXT("The spatial order has no valid shape for its identity.")); }
    return true;
}

bool BuildAction(const FLDOpponentBodyIntent& Intent, uint32 Generation, uint32 Life, uint64 DirectSequence,
    uint64 ExpectedSourceRevision, FLDCombatActionRequest& Out, FString& Error)
{
    using namespace Detail;
    Out = FLDCombatActionRequest();
    const ELDCombatEntry Entry = EntryOf(Intent.Source);
    if (Intent.Kind != ELDOpponentBodyKind::Activate || Entry == ELDCombatEntry::None || Generation == 0 || Life == 0
        || DirectSequence == 0)
    {
        return Fail(Error, TEXT("An activation needs a source slot, the current match and life, and a direct sequence."));
    }
    switch (Intent.TargetMode)
    {
    case ELDDemoTargetMode::Self:
        Out.Target.Kind = ELDCombatTargetKind::Self;
        // Like the player's press, a self cast may carry a heading: a dash card on it heads there (or straight away).
        Out.Target.Direction = FVector(Intent.Direction.X, Intent.Direction.Y, 0).GetSafeNormal();
        break;
    case ELDDemoTargetMode::Unit:
        if (!Intent.Handle.IsValid() || Intent.Epoch == 0)
        {
            return Fail(Error, TEXT("A unit activation needs a current observation handle and its epoch."));
        }
        Out.Target.Kind = ELDCombatTargetKind::Unit;
        Out.Target.Observed = Intent.Handle;
        Out.Target.ObservationEpoch = Intent.Epoch;
        break;
    case ELDDemoTargetMode::DirectionProjectile:
    case ELDDemoTargetMode::DirectionCone:
    case ELDDemoTargetMode::DirectionLine:
    case ELDDemoTargetMode::DirectionDash:
    {
        const FVector Planar = FVector(Intent.Direction.X, Intent.Direction.Y, 0).GetSafeNormal();
        if (Planar.IsNearlyZero()) { return Fail(Error, TEXT("A directional activation needs a planar direction.")); }
        Out.Target.Kind = ELDCombatTargetKind::Direction;
        Out.Target.Direction = Planar;
        break;
    }
    case ELDDemoTargetMode::GroundPoint:
        if (Intent.Point.ContainsNaN())
        {
            return Fail(Error, TEXT("A ground activation needs a finite requested point."));
        }
        Out.Target.Kind = ELDCombatTargetKind::Point;
        Out.Target.Point = Intent.Point;
        break;
    default:
        return Fail(Error, TEXT("The activation has an unknown target mode."));
    }
    Out.Generation = Generation;
    Out.Life = Life;
    Out.DirectSequence = DirectSequence;
    Out.Entry = Entry;
    Out.ExpectedSourceRevision = ExpectedSourceRevision;
    return true;
}

bool BuildCommand(const FLDOpponentBuildIntent& Intent, const FLDProgressionView& Progression, const FLDDemoContentSnapshot& Catalog,
    uint64 RequestId, FLDBuildCommand& Out, FString& Error)
{
    using namespace Detail;
    Out = FLDBuildCommand();
    if (Intent.Kind == ELDOpponentBuildKind::None || RequestId == 0)
    {
        return Fail(Error, TEXT("Only a build intent with a request id becomes a build command."));
    }
    if (!Progression.bValid)
    {
        return Fail(Error, TEXT("The own progression view is not valid."));
    }
    switch (Intent.Kind)
    {
    case ELDOpponentBuildKind::SetDelivery:
    {
        const FName Row(*Intent.Option);
        if (Intent.Slot > 2 || Row.IsNone() || !FLDDefinitionWire::Encode(Row, Out.Option))
        {
            Out = FLDBuildCommand();
            return Fail(Error, TEXT("The delivery names no slot or crafted row."));
        }
        Out.Kind = ELDBuildCommandKind::SetDelivery;
        Out.Slot = Intent.Slot;
        break;
    }
    case ELDOpponentBuildKind::SetNonAttack:
        if (Intent.Slot > 2 || !Progression.Actives.ContainsByPredicate([&Intent](const FLDActiveSlotView& Active) { return Active.Slot == Intent.Slot; }))
        {
            return Fail(Error, TEXT("The toggle names no held slot."));
        }
        Out.Kind = ELDBuildCommandKind::SetNonAttack;
        Out.Slot = Intent.Slot;
        Out.bNonAttack = Intent.bNonAttack;
        break;
    case ELDOpponentBuildKind::SellCard:
    case ELDOpponentBuildKind::TradeCards:
    {
        // Distinct library cards of the own view; a trade gives exactly LDProgression::CardTradeCount of them.
        const bool bTrade = Intent.Kind == ELDOpponentBuildKind::TradeCards;
        bool bStored = !Intent.Serials.IsEmpty() && (!bTrade || Intent.Serials.Num() == LDProgression::CardTradeCount);
        TSet<uint16> Seen;
        for (const uint16 Serial : Intent.Serials)
        {
            bool bDuplicate = false;
            Seen.Add(Serial, &bDuplicate);
            const FLDCardInstanceView* Owned = Progression.Cards.FindByPredicate([Serial](const FLDCardInstanceView& Card) { return Card.Serial == Serial; });
            bStored &= !bDuplicate && Owned && !Owned->IsInstalled();
        }
        if (!bStored)
        {
            return Fail(Error, TEXT("The cards given up are not distinct library cards."));
        }
        Out.Kind = bTrade ? ELDBuildCommandKind::TradeCards : ELDBuildCommandKind::SellCard;
        Out.Serials = Intent.Serials;
        break;
    }
    case ELDOpponentBuildKind::AllocatePoints:
    {
        int64 Total = 0;
        for (const uint8 Count : Intent.PointCounts) { Total += Count; }
        if (Intent.PointCounts.Num() != Progression.StatPoints.Num() || Total <= 0 || Total > Progression.UnspentPoints)
        {
            return Fail(Error, TEXT("The allocation does not fit the own stats or unspent points."));
        }
        Out.Kind = ELDBuildCommandKind::AllocatePoints;
        Out.PointCounts = Intent.PointCounts;
        break;
    }
    case ELDOpponentBuildKind::PickCard:
    case ELDOpponentBuildKind::InstallCard:
    {
        // The target (a skill card's learned skill, Y25's element) rides on both; growth judges it again at the commit.
        Out.CardTarget = Intent.CardTarget;
        Out.Element = Intent.Element;
        const bool bSkill = Intent.CardTarget == ELDCardTargetKind::Skill;
        // A body card that releases one skill (combo_cast) names that learned skill too (LDProgression::CardTargetReason).
        const FLDCardInstanceView* Owned = Progression.Cards.FindByPredicate([&Intent](const FLDCardInstanceView& Card)
            { return Card.Serial == Intent.CardSerial; });
        const FName CardId = Intent.Kind == ELDOpponentBuildKind::PickCard ? FName(*Intent.Option) : Owned ? Owned->DefinitionId : NAME_None;
        const FLDDemoCardDefinition* Definition = nullptr;
        FString Unfound;
        const bool bNamesSkill = bSkill || (Intent.CardTarget == ELDCardTargetKind::Body && !CardId.IsNone()
            && Catalog.FindCardByName(CardId, Definition, Unfound) && Definition && LDSkillCraft::PicksSkill(*Definition));
        if (bNamesSkill == Intent.TargetId.IsEmpty()
            || (bNamesSkill && (!Progression.Actives.ContainsByPredicate([&Intent](const FLDActiveSlotView& Active) { return Active.DefinitionId == FName(*Intent.TargetId); })
                || !FLDDefinitionWire::Encode(FName(*Intent.TargetId), Out.TargetDefinition))))
        {
            Out = FLDBuildCommand();
            return Fail(Error, TEXT("The card target names no learned skill."));
        }
        if (Intent.Kind == ELDOpponentBuildKind::PickCard)
        {
            const FName Option(*Intent.Option);
            if (!Progression.bHasCardOffer || Progression.CardOffer.OfferId != Intent.OfferId || Progression.CardOffer.OfferRevision != Intent.OfferRevision
                || !Progression.CardOffer.Options.Contains(Option) || !FLDDefinitionWire::Encode(Option, Out.Option))
            {
                Out = FLDBuildCommand();
                return Fail(Error, TEXT("The picked card is no longer an option of the current card offer."));
            }
            Out.Kind = ELDBuildCommandKind::PickCard;
            Out.OfferId = Intent.OfferId;
            Out.OfferRevision = Intent.OfferRevision;
            // Like a player's click: installed in the same commit when a target rides along, otherwise kept in the library.
            Out.bInstallIfPossible = Intent.CardTarget != ELDCardTargetKind::None;
            break;
        }
        if (!Owned || Owned->IsInstalled() || Intent.CardTarget == ELDCardTargetKind::None)
        {
            Out = FLDBuildCommand();
            return Fail(Error, TEXT("The card is no longer stored or names no place."));
        }
        Out.Kind = ELDBuildCommandKind::InstallCard;
        Out.CardSerial = Intent.CardSerial;
        break;
    }
    case ELDOpponentBuildKind::SkipCards:
        if (!Progression.bHasCardOffer || Progression.CardOffer.OfferId != Intent.OfferId || Progression.CardOffer.OfferRevision != Intent.OfferRevision)
        {
            return Fail(Error, TEXT("The skipped card offer is no longer the current one."));
        }
        Out.Kind = ELDBuildCommandKind::SkipCards;
        Out.OfferId = Intent.OfferId;
        Out.OfferRevision = Intent.OfferRevision;
        break;
    case ELDOpponentBuildKind::UninstallCard:
    {
        const FLDCardInstanceView* Owned = Progression.Cards.FindByPredicate([&Intent](const FLDCardInstanceView& Card) { return Card.Serial == Intent.CardSerial; });
        if (!Owned || !Owned->IsInstalled())
        {
            return Fail(Error, TEXT("The card is no longer installed."));
        }
        Out.Kind = ELDBuildCommandKind::UninstallCard;
        Out.CardSerial = Intent.CardSerial;
        break;
    }
    case ELDOpponentBuildKind::ShopBuy:
        if (!Progression.Shop.bStocked || Progression.Shop.Revision != Intent.OfferRevision)
        {
            return Fail(Error, TEXT("The shop was restocked since the purchase was chosen."));
        }
        Out.Kind = ELDBuildCommandKind::ShopBuy;
        Out.OfferRevision = Intent.OfferRevision;
        Out.Slot = Intent.Slot;
        break;
    case ELDOpponentBuildKind::Respec:
        Out.Kind = ELDBuildCommandKind::Respec;
        Out.PointCounts = Intent.PointCounts;
        break;
    default:
        return Fail(Error, TEXT("The build intent has an unknown kind."));
    }
    Out.Generation = Progression.Generation;
    Out.Life = Progression.Life;
    Out.ExpectedLifePhase = Progression.LifePhase;
    Out.RequestId = RequestId;
    Out.ExpectedBuildRevision = Progression.BuildRevision;
    Out.CatalogDigest = Progression.CatalogDigest;
    return true;
}

bool BodyIntentsHeld(const FLDCombatOwnerView& Combat, int64 NowMs)
{
    return Combat.bHasBody && Combat.Statuses.ContainsByPredicate([NowMs](const FLDCombatStatusView& Status)
    { return Status.StatusId == uint8(ELDDemoStatusId::Taunt) && NowMs < Status.ExpiresAtMs; });
}

ELDOpponentSettle SettleOrder(const FLDOrderReceipt& Receipt)
{
    switch (Receipt.Status)
    {
    case ELDOrderStatus::Queued:
    case ELDOrderStatus::Activated:
    case ELDOrderStatus::Progress: return ELDOpponentSettle::InFlight;
    default: break;
    }
    // An attack order also ends Completed when its target died: either way the observed handle is gone for good.
    if (Receipt.Failure == ELDOrderFailure::TargetUnavailable || Receipt.Failure == ELDOrderFailure::TargetDied)
    {
        return ELDOpponentSettle::TargetLost;
    }
    if (Receipt.Status == ELDOrderStatus::Completed) { return ELDOpponentSettle::Succeeded; }
    switch (Receipt.Failure)
    {
    case ELDOrderFailure::None:
    case ELDOrderFailure::StaleMatch:
    case ELDOrderFailure::StaleLife:
    case ELDOrderFailure::Dead:
    case ELDOrderFailure::MatchEnded:
    // #153: the opening countdown refused it; the next decision after T=0 starts fresh.
    case ELDOrderFailure::NotStarted:
    case ELDOrderFailure::Superseded:
    case ELDOrderFailure::Stopped:
    case ELDOrderFailure::Expired:
    // An enemy's taunt interrupted the order: nothing about the intent itself failed.
    case ELDOrderFailure::Taunted:
    case ELDOrderFailure::KnockedBack: return ELDOpponentSettle::Dropped;
    // Unusable ground, no complete path, blocked progress and malformed or stale requests.
    default: return ELDOpponentSettle::Failed;
    }
}

ELDOpponentSettle SettleAction(const FLDCombatActionReceipt& Receipt)
{
    switch (Receipt.Phase)
    {
    case ELDCombatPhase::Queued:
    case ELDCombatPhase::Accepted:
    case ELDCombatPhase::Released: return ELDOpponentSettle::InFlight;
    case ELDCombatPhase::Finished: return ELDOpponentSettle::Succeeded;
    default: break;
    }
    switch (Receipt.Reject)
    {
    case ELDCombatReject::TargetUnavailable:
    case ELDCombatReject::TargetUnlockable: return ELDOpponentSettle::TargetLost;
    case ELDCombatReject::Cancelled:
    case ELDCombatReject::PreInputExpired:
    case ELDCombatReject::Dead:
    case ELDCombatReject::StaleLife:
    case ELDCombatReject::StaleMatch:
    case ELDCombatReject::MatchClosed:
    case ELDCombatReject::NotStarted:
    case ELDCombatReject::ReceiptExpired: return ELDOpponentSettle::Dropped;
    // Readiness, momentum, control, range, a changed source and malformed requests back off and stay bounded.
    default: return ELDOpponentSettle::Failed;
    }
}

ELDOpponentSettle SettleGrowthRejection(ELDGrowthReason Reason)
{
    switch (Reason)
    {
    case ELDGrowthReason::OldMatch:
    case ELDGrowthReason::OldLife:
    case ELDGrowthReason::LifePhaseChanged:
    case ELDGrowthReason::LeftMatch:
    case ELDGrowthReason::MatchClosed:
    case ELDGrowthReason::Dead:
    case ELDGrowthReason::StaleContext:
    // #198: the phase or the offer moved on between the read and the commit; the next decision rereads them.
    case ELDGrowthReason::PhaseClosed:
    case ELDGrowthReason::BrawlFight:
    // The card offer was resolved or rerolled meanwhile.
    case ELDGrowthReason::NoCardOffer: return ELDOpponentSettle::Dropped;
    // Stale guards, offers, slots, points and authority faults never loop unbounded.
    default: return ELDOpponentSettle::Failed;
    }
}

ELDOpponentSettle SettleSubmit(const FLDSubmitResult& Result)
{
    using namespace Detail;
    switch (Result.Status)
    {
    case ELDAdmissionStatus::AcceptedPending: return ELDOpponentSettle::InFlight;
    case ELDAdmissionStatus::Final:
        if (Result.Family == ELDGrowthFamily::Build && Result.bHasBuildReceipt) { return SettleHeader(Result.BuildReceipt.Header); }
        return ELDOpponentSettle::Failed;
    case ELDAdmissionStatus::AdmissionRejected: return SettleGrowthRejection(LDGrowthWire::Reason(Result.Reason));
    default: return ELDOpponentSettle::Failed;
    }
}

ELDOpponentSettle SettleBuildQuery(const FLDBuildReceiptQueryResult& Result)
{
    return Detail::SettleLookup(Result.Lookup, Result.bHasReceipt, Result.Receipt.Header);
}
}
