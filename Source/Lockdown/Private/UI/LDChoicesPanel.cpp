#include "UI/LDChoicesPanel.h"
#include "Core/LDLog.h"
#include "UI/LDHUDModel.h"
#include "UI/LDTerms.h"
#include "UI/LDWorkshopModel.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Engine/World.h"

void ULDChoicesPanel::Tell(const FString& Text)
{
    if(!Text.IsEmpty()&&Notify){Notify(Text);}
}
void ULDChoicesPanel::OpenPanel()
{
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen())
    {PC->BuildBlueprints->ToggleViewer();}
    bOpen=true;Fold.Opened(false,UiNow());
}
bool ULDChoicesPanel::ClosePanel()
{
    // Closing only closes the ring: the offers and any submitted request keep their state.
    bOpen=false;
    Fold.Closed();return true;
}
bool ULDChoicesPanel::IsServiceShown() const
{
    return bOpen&&Gate.bCanShop;
}
double ULDChoicesPanel::UiNow() const{const UWorld* World=GetWorld();return World?World->GetRealTimeSeconds():0.;}
void ULDChoicesPanel::MarkOpenedAutomatically()
{
    if(!bOpen){return;}
    Fold.Opened(true,UiNow());
    UE_LOG(LogLDUI,Log,TEXT("LD_HUD_GROWTH_AUTO_OPEN The 构筑 tray opened for the opening card offer."));
}
void ULDChoicesPanel::UpdateFold(bool bOwnHit)
{
    // #222: only an automatic opening folds by itself; a ring the player opened stays, in combat too.
    if(bOpen&&Fold.ShouldFold(UiNow(),IsEngaged(),bOwnHit))
    {
        UE_LOG(LogLDUI,Log,TEXT("LD_HUD_CHOICES_FOLDED %s"),bOwnHit?TEXT("own hit"):TEXT("automatic open timed out"));
        ClosePanel();
    }
}
bool ULDChoicesPanel::IsEngaged() const
{
    return PendingRequest!=0;
}
bool ULDChoicesPanel::Usable() const
{
    return Latest.bValid&&LatestMatch!=0&&Latest.Generation==LatestMatch&&Latest.Life==LatestLife;
}
void ULDChoicesPanel::Present(const FLDProgressionView& View,uint32 Match,uint32 Life,ELDLifePhase LifePhase,LDProgression::EMatchStage Stage,
    const FLDDemoContentDefinitions* Content,const LDHUD::FSlotKeys& Keys)
{
    SlotKeys=Keys;
    // A later build command voids the last purchase's or sale's undo (the server keeps one undo, spec §3.13): say so once.
    if(UndoSentRevision!=0&&View.BuildRevision>UndoSentRevision){UndoSentRevision=0;}
    else{Tell(LDWorkshop::UndoLapsedLine(Latest,View,Content));}
    if(!LDHUD::SameProgression(Latest,View)){Latest=View;}
    LatestMatch=Match;LatestLife=Life;LatestStage=Stage;LatestContent=Content;
    Gate=Usable()?LDHUD::BuildGate(Stage,LifePhase):LDHUD::FBuildGateView();
}
const FLDCardOfferView* ULDChoicesPanel::OfferOf(const FGuid& Offer) const
{
    if(!Offer.IsValid()){return nullptr;}
    if(Latest.bHasCardOffer&&Latest.CardOffer.OfferId==Offer){return &Latest.CardOffer;}
    return Latest.BankedOffers.FindByPredicate([&Offer](const FLDCardOfferView& Each){return Each.OfferId==Offer;});
}
bool ULDChoicesPanel::CardOfferCommand(ELDBuildCommandKind Kind,const FGuid& Offer,FLDBuildCommand& Out)
{
    // The page shows exactly the current view: the guards every command carries are the named batch's id and revision.
    const FLDCardOfferView* Shown=Usable()?OfferOf(Offer):nullptr;
    if(!Shown||Shown->Options.IsEmpty()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    LDProgression::FBuildContext Context;
    Context.Stage=LatestStage;Context.LifePhase=Latest.LifePhase;
    const ELDGrowthReason Reason=LDProgression::CommandGate(Kind,Context);
    if(Reason!=ELDGrowthReason::None){Tell(TEXT("没有提交：")+LDHUD::BuildBlockedText(Reason));return false;}
    Out=FLDBuildCommand();
    Out.Kind=Kind;Out.OfferId=Shown->OfferId;Out.OfferRevision=Shown->OfferRevision;
    return true;
}
bool ULDChoicesPanel::PickCard(const FGuid& Offer,int32 Index,bool bInstall,ELDDemoElement Element)
{
    FLDBuildCommand Command;
    if(!CardOfferCommand(ELDBuildCommandKind::PickCard,Offer,Command)){return false;}
    const TArray<FName>& Options=OfferOf(Offer)->Options;
    if(!Options.IsValidIndex(Index)){return false;}
    const FName Id=Options[Index];
    if(!FLDDefinitionWire::Encode(Id,Command.Option)){Tell(TEXT("没有提交：这张牌的标识无效。"));return false;}
    // Installed in the same commit on its suggested place when there is one and a slot is free; the library keeps it otherwise.
    FLDCardTarget Target;
    const bool bNoRoom=LatestContent&&(LDHUD::WorkshopFull(Latest,LatestContent)||LDHUD::PlacesFull(Id,Latest,LatestContent));
    PickedToBag=bInstall&&bNoRoom?Id:NAME_None;
    if(bInstall&&LatestContent&&!bNoRoom
        &&LDProgression::DefaultCardTarget(*LatestContent,LDProgression::BuildFromView(*LatestContent,Latest),Id,Target))
    {
        Command.bInstallIfPossible=true;Command.CardTarget=Target.Kind;
        Command.Element=Element!=ELDDemoElement::None?Element:Target.Element;
        if(!Target.Active.IsNone()&&!FLDDefinitionWire::Encode(Target.Active,Command.TargetDefinition)){Tell(TEXT("没有提交：技能标识无效。"));return false;}
    }
    const int32 OptionCount=Options.Num();
    const ELDDemoElement PickedElement=Command.Element!=ELDDemoElement::None?Command.Element:Element;
    if(!Send(Command)){return false;}
    Picked={Index,OptionCount,Id,PickedElement,FPlatformTime::Seconds()};
    return true;
}
bool ULDChoicesPanel::PickCardOn(const FGuid& Offer,int32 Index,uint8 SlotIndex,ELDDemoElement Element)
{
    FLDBuildCommand Command;
    if(!CardOfferCommand(ELDBuildCommandKind::PickCard,Offer,Command)){return false;}
    // Only a pick that may go out resets the marker: a press refused while one is pending keeps that one's receipt line.
    PickedToBag=NAME_None;
    const TArray<FName>& Options=OfferOf(Offer)->Options;
    if(!Options.IsValidIndex(Index)){return false;}
    const FName Id=Options[Index];
    if(!FLDDefinitionWire::Encode(Id,Command.Option)){Tell(TEXT("没有提交：这张牌的标识无效。"));return false;}
    const auto SendPick=[this,&Command,Index,OptionCount=Options.Num(),Id,Element]()
    {
        if(!Send(Command)){return false;}
        Picked={Index,OptionCount,Id,Element,FPlatformTime::Seconds()};
        return true;
    };
    // A full build installs nothing new: the pick (an element card's too, after its choice) goes to the bag (FB-02).
    if(LatestContent&&LDHUD::WorkshopFull(Latest,LatestContent))
    {
        PickedToBag=Id;
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return SendPick();
    }
    if(SlotIndex==BodySlot)
    {
        Command.bInstallIfPossible=true;Command.CardTarget=ELDCardTargetKind::Body;Command.Element=Element;
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return SendPick();
    }
    const FName Active=LDHUD::ActiveInSlot(Latest,SlotIndex);
    if(Active.IsNone()){Tell(TEXT("没有提交：这个技能槽还没有技能。"));return false;}
    if(LatestContent)
    {
        const LDHUD::FCraftPreview Preview=LDHUD::CraftPreview(Id,Latest,LatestContent,LDHUD::FCardStats(),SlotKeys,Element);
        const LDHUD::FCraftSlotPreview* Row=Preview.Slots.FindByPredicate([SlotIndex](const LDHUD::FCraftSlotPreview& Each){return Each.Slot==SlotIndex;});
        if(Preview.bBuild&&Row&&Row->Fit!=LDHUD::ECraftFit::Fits){Tell(TEXT("没有提交：")+Row->Reason);return false;}
    }
    Command.bInstallIfPossible=true;Command.CardTarget=ELDCardTargetKind::Skill;Command.Element=Element;
    if(!FLDDefinitionWire::Encode(Active,Command.TargetDefinition)){Tell(TEXT("没有提交：技能标识无效。"));return false;}
    return SendPick();
}
bool ULDChoicesPanel::SetDelivery(uint8 SlotIndex,FName Row)
{
    if(!Usable()||SlotIndex>2||Row.IsNone()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanDeliver){Tell(TEXT("没有提交：")+Gate.DeliverBlocked);return false;}
    if(LDHUD::ActiveInSlot(Latest,SlotIndex)==Row){return false;}
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::SetDelivery;Command.Slot=SlotIndex;
    if(!FLDDefinitionWire::Encode(Row,Command.Option)){Tell(TEXT("没有提交：投送方式的标识无效。"));return false;}
    return Send(Command);
}
bool ULDChoicesPanel::SetNonAttack(uint8 SlotIndex,bool bNonAttack)
{
    if(!Usable()||SlotIndex>2||LDHUD::ActiveInSlot(Latest,SlotIndex).IsNone()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanDeliver){Tell(TEXT("没有提交：")+Gate.DeliverBlocked);return false;}
    if(LDHUD::IsNonAttack(Latest,LDHUD::ActiveInSlot(Latest,SlotIndex))==bNonAttack){return false;}
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::SetNonAttack;Command.Slot=SlotIndex;Command.bNonAttack=bNonAttack;
    return Send(Command);
}
bool ULDChoicesPanel::RerollCards(const FGuid& Offer)
{
    FLDBuildCommand Command;
    if(!CardOfferCommand(ELDBuildCommandKind::RerollCards,Offer,Command)){return false;}
    if(Latest.CardRerolls<=0){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NoReroll));return false;}
    return Send(Command);
}
bool ULDChoicesPanel::SkipCards(const FGuid& Offer)
{
    FLDBuildCommand Command;
    if(!CardOfferCommand(ELDBuildCommandKind::SkipCards,Offer,Command)){return false;}
    return Send(Command);
}
FString ULDChoicesPanel::RespecRefusal() const
{
    if(!Gate.bCanRespec){return Gate.RespecBlocked;}
    int64 Allocated=0;for(const FLDStatPointsView& Row:Latest.StatPoints){Allocated+=FMath::Max(0,Row.Points);}
    return Allocated>0?FString():LDHUD::GrowthReasonText(ELDGrowthReason::NothingToRespec);
}
bool ULDChoicesPanel::Respec()
{
    if(!Usable()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    const FString Refusal=RespecRefusal();
    if(!Refusal.IsEmpty()){Tell(TEXT("没有提交：")+Refusal);return false;}
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::Respec;
    return Send(Command);
}
bool ULDChoicesPanel::IsShopOffered() const
{
    return IsServiceShown()&&Usable()&&Latest.Shop.bStocked;
}
bool ULDChoicesPanel::ShopCommand(ELDBuildCommandKind Kind,FLDBuildCommand& Out)
{
    if(!IsShopOffered()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanShop){Tell(TEXT("没有提交：")+Gate.ShopBlocked);return false;}
    Out=FLDBuildCommand();Out.Kind=Kind;Out.OfferRevision=Latest.Shop.Revision;
    return true;
}
bool ULDChoicesPanel::BuyShopSlot(int32 Index)
{
    FLDBuildCommand Command;
    if(!Latest.Shop.Slots.IsValidIndex(Index)||!ShopCommand(ELDBuildCommandKind::ShopBuy,Command)){return false;}
    const FLDShopSlotView& Row=Latest.Shop.Slots[Index];
    if(Row.bSold){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::ShopSoldOut));return false;}
    if(Latest.UnspentPoints<Row.Price){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NotEnoughPoints));return false;}
    Command.Slot=uint8(Index);
    return Send(Command);
}
bool ULDChoicesPanel::BuyShopSkillPoint()
{
    FLDBuildCommand Command;
    if(!ShopCommand(ELDBuildCommandKind::ShopBuy,Command)){return false;}
    const FLDShopView& Shop=Latest.Shop;
    if(Shop.SkillPointsBought>=Shop.SkillPointsMax){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::BuildCardLimit));return false;}
    if(Latest.UnspentPoints<Shop.SkillPointPrice){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NotEnoughPoints));return false;}
    Command.Slot=FLDBuildCommand::ShopSkillPointSlot;
    return Send(Command);
}
bool ULDChoicesPanel::RefreshShopShelf()
{
    FLDBuildCommand Command;
    if(!ShopCommand(ELDBuildCommandKind::ShopRefresh,Command)){return false;}
    if(Latest.UnspentPoints<Latest.Shop.RefreshPrice){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NotEnoughPoints));return false;}
    return Send(Command);
}
ELDBuildCommandKind ULDChoicesPanel::UndoOffered(FString& OutLabel) const
{
    OutLabel.Reset();
    if(!Usable()||Latest.UndoKind==ELDBuildCommandKind::None){return ELDBuildCommandKind::None;}
    const FString First=Latest.UndoCards.IsEmpty()?FString():LDHUD::ContentName(LatestContent,Latest.UndoCards[0].ToString());
    if(Latest.UndoKind==ELDBuildCommandKind::ShopBuy)
    {OutLabel=FString::Printf(TEXT("← 撤回购买「%s」 +%lld"),*First,Latest.UndoPoints);}
    else if(Latest.UndoCards.Num()==1){OutLabel=FString::Printf(TEXT("← 撤回出售「%s」 −%lld"),*First,Latest.UndoPoints);}
    else{OutLabel=FString::Printf(TEXT("← 撤回出售 %d 张 −%lld"),Latest.UndoCards.Num(),Latest.UndoPoints);}
    return Latest.UndoKind;
}
bool ULDChoicesPanel::UndoLast()
{
    if(!Usable()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(Latest.UndoKind==ELDBuildCommandKind::None){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NothingToUndo));return false;}
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::Undo;
    // Set before the send: a Listen Host answers inside it. A send that does not go clears it again.
    UndoSentRevision=Latest.BuildRevision;
    if(!Send(Command)){UndoSentRevision=0;return false;}
    return true;
}
bool ULDChoicesPanel::Send(FLDBuildCommand Command)
{
    if(!SubmitBuild)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_GROWTH_SUBMIT_UNAVAILABLE The growth build entry is not connected to this panel."));
        Tell(TEXT("没有提交：成长入口不可用。"));return false;
    }
    Command.ExpectedBuildRevision=Latest.BuildRevision;Command.CatalogDigest=Latest.CatalogDigest;
    // A Listen Host answers inside the submit call, so the pending entry is keyed to the id it will receive first.
    const uint64 Expected=PeekRequestId?PeekRequestId():0;
    const uint32 Before=Answers;PendingRequest=Expected;ResultLine.Reset();
    ELDGrowthReason Reason=ELDGrowthReason::None;
    const uint64 Request=SubmitBuild(Command,Reason);
    if(!Request)
    {
        if(PendingRequest==Expected){PendingRequest=0;}
        const FString Why=LDHUD::GrowthReasonText(Reason);
        Tell(TEXT("没有提交：")+(Why.IsEmpty()?FString(TEXT("原因未知")):Why));
        return false;
    }
    if(Answers==Before){PendingRequest=Request;}
    return true;
}
void ULDChoicesPanel::FinishRequest()
{
    PendingRequest=0;
    // Every result reaches the player as a toast, whether the ring is open or not.
    Tell(ResultLine);ResultLine.Reset();
}
void ULDChoicesPanel::ShowFinal(const FLDBuildReceipt& Receipt)
{
    ResultLine=LDHUD::BuildReceiptText(Receipt,LatestContent,SlotKeys);
    // A pick meant for a place that went to the bag on a full build says why, and how a replace works (FB-02).
    if(Receipt.Header.Outcome==ELDReceiptOutcome::Applied&&Receipt.Kind==ELDBuildCommandKind::PickCard&&!Receipt.bCardInstalled
        &&!PickedToBag.IsNone()&&Receipt.CardId==PickedToBag&&Receipt.InstallStoredReason==0)
    {
        ResultLine=LDTerms::CardStoredFull(LDHUD::ContentName(LatestContent,Receipt.CardId.ToString()),Latest.CardCapacity);
    }
    PickedToBag=NAME_None;
    if(Receipt.Kind==ELDBuildCommandKind::Undo&&Receipt.Header.Outcome!=ELDReceiptOutcome::Applied){UndoSentRevision=0;}
    // A refusal gets its cue; an applied command sounds its own now that the server confirmed it.
    LDWidgets::PlayCue(this,Receipt.Header.Outcome!=ELDReceiptOutcome::Applied?ELDAudioCue::UIReject:LDHUD::BuildAppliedCue(Receipt.Kind));
}
// The pending entry clears exactly when the controller releases its in-flight request: a final submit answer, an
// unreserved rejection, or a final/expired receipt. Other answers only explain the wait.
void ULDChoicesPanel::HandleSubmit(const FLDSubmitResult& Result)
{
    if(Result.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.RequestId!=PendingRequest||Result.Generation!=LatestMatch){return;}
    ++Answers;
    switch(Result.Status)
    {
    case ELDAdmissionStatus::AcceptedPending: return;
    case ELDAdmissionStatus::AdmissionRejected:
        // Only an undo that went through masks its own lapse notice.
        UndoSentRevision=0;
        ResultLine=TEXT("没有受理：")+LDHUD::GrowthReasonText(LDGrowthWire::Reason(Result.Reason));
        if(Result.bSequenceReserved){Tell(ResultLine);ResultLine.Reset();return;}
        break;
    case ELDAdmissionStatus::Final:
        if(Result.bHasBuildReceipt){ShowFinal(Result.BuildReceipt);}else{UndoSentRevision=0;ResultLine=TEXT("请求已结束。");}
        break;
    default: UndoSentRevision=0;Tell(TEXT("无法识别服务器的答复。"));return;
    }
    FinishRequest();
}
void ULDChoicesPanel::HandleReceipt(const FLDBuildReceiptQueryResult& Result)
{
    if(Result.Query.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.Query.RequestId!=PendingRequest||Result.Query.Generation!=LatestMatch){return;}
    ++Answers;
    switch(Result.Lookup)
    {
    case ELDReceiptLookup::Pending: return;
    case ELDReceiptLookup::Final:
        if(Result.bHasReceipt){ShowFinal(Result.Receipt);}else{UndoSentRevision=0;ResultLine=TEXT("回执缺少结果。");}
        break;
    case ELDReceiptLookup::ReceiptExpired: UndoSentRevision=0;ResultLine=TEXT("回执已过期。");break;
    case ELDReceiptLookup::NotFound: UndoSentRevision=0;Tell(TEXT("服务器没有找到这次请求。"));return;
    default: UndoSentRevision=0;Tell(TEXT("回执查询无效。"));return;
    }
    FinishRequest();
}
