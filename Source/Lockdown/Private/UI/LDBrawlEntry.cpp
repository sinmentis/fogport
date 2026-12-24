#include "UI/LDBrawlEntry.h"
#include "Core/LDLog.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Misc/PackageName.h"
#include "UI/LDHUDModel.h"
#include "Widgets/SLeafWidget.h"

namespace
{
    class SLDBrawlCurtain : public SLeafWidget
    {
    public:
        SLATE_BEGIN_ARGS(SLDBrawlCurtain) {}
        SLATE_END_ARGS()
        void Construct(const FArguments&, TWeakObjectPtr<ULDBrawlEntry> InEntry)
        {
            Entry = InEntry;
            SetVisibility(EVisibility::HitTestInvisible);
            ForceVolatile(true);
        }
        virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
        virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements, int32 Layer,
            const FWidgetStyle&, bool) const override
        {
            const double Now = FPlatformTime::Seconds();
            if (const ULDBrawlEntry* From = Entry.Get()) { LDBrawlHud::PaintEntry(LDUIPaint::FContext(Elements, Layer, Geometry), From->Read(Now), Now); }
            return Layer + 16;
        }
    private:
        TWeakObjectPtr<ULDBrawlEntry> Entry;
    };
}

bool ULDBrawlEntry::ShouldCreateSubsystem(UObject* Outer) const
{
    return Super::ShouldCreateSubsystem(Outer) && !IsRunningDedicatedServer() && !IsRunningCommandlet();
}

void ULDBrawlEntry::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    FWorldDelegates::OnSeamlessTravelStart.AddUObject(this, &ULDBrawlEntry::NoteTravel);
    if (GEngine) { GEngine->OnTravelFailure().AddUObject(this, &ULDBrawlEntry::NoteTravelFailure); }
}

void ULDBrawlEntry::Deinitialize()
{
    FWorldDelegates::OnSeamlessTravelStart.RemoveAll(this);
    if (GEngine) { GEngine->OnTravelFailure().RemoveAll(this); }
    Drop();
    Super::Deinitialize();
}

void ULDBrawlEntry::NoteTravel(UWorld* World, const FString& Map)
{
    UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
    if (!World || World->GetGameInstance() != GetGameInstance() || !Viewport || !Map.Contains(FPackageName::GetShortName(LDDemoEntry::BrawlMap))) { return; }
    Drop();
    RaisedAt = FPlatformTime::Seconds();
    Curtain = SNew(SLDBrawlCurtain, TWeakObjectPtr<ULDBrawlEntry>(this));
    Viewport->AddViewportWidgetContent(Curtain.ToSharedRef(), 5000);
    Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ULDBrawlEntry::Step));
}

void ULDBrawlEntry::NoteTravelFailure(UWorld* World, ETravelFailure::Type, const FString&)
{
    if (!World || World->GetGameInstance() == GetGameInstance()) { Drop(); }
}

void ULDBrawlEntry::Drop()
{
    if (Ticker.IsValid()) { FTSTicker::RemoveTicker(Ticker); Ticker.Reset(); }
    if (Curtain)
    {
        if (UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient()) { Viewport->RemoveViewportWidgetContent(Curtain.ToSharedRef()); }
        Curtain.Reset();
    }
    Duels.Reset();
    RaisedAt = PairedAt = LeftAt = -1.;
}

LDBrawlHud::FEntryView ULDBrawlEntry::Read(double Now) const
{
    LDBrawlHud::FEntryView View;
    View.Age = RaisedAt < 0. ? -1. : Now - RaisedAt;
    View.PairedAge = PairedAt < 0. ? -1. : Now - PairedAt;
    View.LeaveAge = LeftAt < 0. ? -1. : Now - LeftAt;
    View.Duels = Duels;
    return View;
}

bool ULDBrawlEntry::Step(float)
{
    const double Now = FPlatformTime::Seconds();
    if (LeftAt >= 0.)
    {
        if (Now - LeftAt >= LDBrawlHud::EntryLeaveSeconds) { Ticker.Reset(); Drop(); return false; }
        return true;
    }
    const UWorld* World = GetGameInstance()->GetWorld();
    const ALDBrawlBoard* Board = World ? ALDBrawlBoard::Find(World) : nullptr;
    const auto* State = World ? World->GetGameState<ALDGameState>() : nullptr;
    const auto* PC = Cast<ALDPlayerController>(GetGameInstance()->GetFirstLocalPlayerController());
    if (PairedAt < 0. && Board && State && PC && PC->OwnerState.ContenderId.IsValid())
    {
        LDBrawlHud::FInputs In;
        In.View = &Board->GetView();
        In.Self = PC->OwnerState.ContenderId;
        In.SeatOf = [State](const FGuid& Id) { return LDHUD::SeatOf(State->DemoLobby, Id); };
        const LDBrawlHud::FModel Model = LDBrawlHud::Build(In);
        if (Model.Stage != LDBrawlHud::EStage::Hidden && Model.Stage != LDBrawlHud::EStage::Waiting)
        {
            Duels = LDBrawlHud::RoundDuels(Model);
            PairedAt = Now;
            UE_LOG(LogLDUI, Display, TEXT("LD_BRAWL_ENTRY paired=%d after_s=%.1f"), Duels.Num(), Now - RaisedAt);
            // Someone who joins a running duel does not wait for the introduction.
            if (Model.Stage != LDBrawlHud::EStage::Pick) { LeftAt = Now; }
        }
    }
    if ((PairedAt >= 0. && Now - PairedAt >= ReadSeconds) || Now - RaisedAt >= GiveUpSeconds)
    {
        LeftAt = Now;
        UE_LOG(LogLDUI, Display, TEXT("LD_BRAWL_ENTRY lift after_s=%.1f"), Now - RaisedAt);
    }
    return true;
}
