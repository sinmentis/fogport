#include "CoreMinimal.h"
#if WITH_DEV_AUTOMATION_TESTS
// -LDBrawlInputProbe (docs/systems/BRAWL_UI.md), Development builds only: plays the Host's seat with nothing but mouse and key events through
// Slate, from the lobby to the results and back, and logs for every control whether the press did what it says
// (LD_BRAWL_INPUT ok=<control>, and LD_BRAWL_INPUT_DONE with what never worked). Slate finds the widget under the pointer
// itself, so a control that is covered, or lets the pointer through, fails here as it does for a player. No desktop input is
// touched. It says nothing about balance: its seat plays badly and under the normal rules.
#include "Combat/LDCombatTypes.h"
#include "Containers/Ticker.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "UI/LDBrawlPick.h"
#include "UI/LDHUD.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorkshop.h"
#include "UObject/UObjectIterator.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "Widgets/SViewport.h"

namespace LDDemoTests
{
namespace
{
struct FInputProbe
{
    double NextAt = 0., StageAt = 0., ActAt = -100., SkillAt = 0., WalkAt = 0., SkipAt = -100., FirstLobbyAt = -1.;
    int32 Stage = -1, Round = -1, SkippedRound = -1, SwapTry = 0, SkillTurn = 0;
    TSet<FString> Ok;
    // What is held down now; let go on the next tick.
    TArray<FKey> Keys;
    FKey Button;
    FVector2D At = FVector2D::ZeroVector, Last = FVector2D::ZeroVector;
    // The last press's control and what the game looked like then; judged until Deadline.
    FString Pending;
    TFunction<bool()> Judge;
    double Deadline = 0.;
    bool bSeenBoard = false, bOver = false;

    static const TArray<FString>& All()
    {
        static const TArray<FString> Names = {TEXT("switch"), TEXT("start"), TEXT("reroll"), TEXT("family"), TEXT("pick_click"), TEXT("pick_key"), TEXT("skip_batch"),
            TEXT("arrange"), TEXT("swap"), TEXT("bag_pick"), TEXT("sell"), TEXT("pick_page"), TEXT("walk"), TEXT("Q"), TEXT("W"), TEXT("E"), TEXT("dash"), TEXT("parry"),
            TEXT("settle_button"), TEXT("settle_space"), TEXT("watch"), TEXT("return")};
        return Names;
    }

    static ALDPlayerController* Local()
    {
        if (!GEngine) { return nullptr; }
        for (const FWorldContext& C : GEngine->GetWorldContexts())
        {
            if (C.WorldType != EWorldType::Game || !C.World()) { continue; }
            if (auto* PC = Cast<ALDPlayerController>(C.World()->GetFirstPlayerController())) { return PC; }
        }
        return nullptr;
    }

    // ---- raw events
    TSet<FKey> Held() const { return Button.IsValid() ? TSet<FKey>({Button}) : TSet<FKey>(); }
    void Move(const FVector2D& To)
    {
        Last = At; At = To;
        FSlateApplication& Slate = FSlateApplication::Get();
        // Off screen the platform cursor is the engine's own null one; the user's pointer is never moved.
        if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen"))) { Slate.SetCursorPos(To); }
        Slate.ProcessMouseMoveEvent(FPointerEvent(0u, To, Last, Held(), EKeys::Invalid, 0.f, FModifierKeysState()));
    }
    void Press(const FKey& Which)
    {
        Button = Which;
        FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0u, At, At, Held(), Which, 0.f, FModifierKeysState()));
    }
    void Tap(const FKey& Key)
    {
        const bool bAlt = Key == EKeys::LeftAlt || Keys.Contains(EKeys::LeftAlt);
        const FModifierKeysState Mods(false, false, false, false, bAlt, false, false, false, false);
        const uint32* Code = nullptr; const uint32* Char = nullptr;
        FInputKeyManager::Get().GetCodesFromKey(Key, Code, Char);
        FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Key, Mods, 0, false, Char ? *Char : 0, Code ? *Code : 0));
        Keys.Add(Key);
    }
    // Holds Alt and presses the key AltLead later, as a hand does: the engine counts a key as held from the next input frame on
    // (UPlayerInput), so two presses in one frame are not a chord.
    static constexpr double AltLead = .25;
    FKey AltKey;
    void TapWithAlt(const FKey& Key) { Tap(EKeys::LeftAlt); AltKey = Key; NextAt = FPlatformTime::Seconds() + AltLead; }
    bool Release()
    {
        if (Button.IsValid())
        {
            const FKey Was = Button; Button = FKey();
            FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0u, At, At, TSet<FKey>(), Was, 0.f, FModifierKeysState()));
            return true;
        }
        if (Keys.IsEmpty()) { return false; }
        for (int32 I = Keys.Num() - 1; I >= 0; --I) { FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Keys[I], FModifierKeysState(), 0, false, 0, 0)); }
        Keys.Reset();
        return true;
    }

    // ---- one step: press, then watch for its effect
    void Expect(const FString& Name, double Seconds, TFunction<bool()>&& Effect)
    {
        Pending = Name; Judge = MoveTemp(Effect); Deadline = FPlatformTime::Seconds() + Seconds; ActAt = FPlatformTime::Seconds();
    }
    // Rests the pointer on the point first; true once it lies there and the press went out.
    bool ClickAt(const FVector2D& Point, const FKey& Which = EKeys::LeftMouseButton)
    {
        if (FVector2D::Distance(At, Point) > 1.5) { Move(Point); return false; }
        Press(Which);
        return true;
    }
    bool ButtonAt(const TCHAR* Name, FVector2D& Out) const
    {
        for (TObjectIterator<ULDCommandButton> It; It; ++It)
        {
            if (It->GetName() != Name || !It->GetCachedWidget().IsValid() || !It->GetIsEnabled() || !It->GetCachedWidget()->GetVisibility().IsVisible()) { continue; }
            const FGeometry& G = It->GetCachedGeometry();
            if (G.GetLocalSize().X < 1.f) { continue; }
            Out = FVector2D(G.GetAbsolutePositionAtCoordinates(FVector2D(.5, .5)));
            return true;
        }
        return false;
    }

    bool Tick(float)
    {
        const double Now = FPlatformTime::Seconds();
        if (Now < NextAt || !FSlateApplication::IsInitialized()) { return true; }
        NextAt = Now + .05;
        ALDPlayerController* PC = Local();
        if (!PC || !PC->IsLocalController()) { return true; }
        if (AltKey.IsValid()) { const FKey Key = AltKey; AltKey = FKey(); Tap(Key); ActAt = Now; return true; }
        if (Release()) { return true; }
        if (Judge)
        {
            if (Judge())
            {
                if (!Ok.Contains(Pending)) { UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_INPUT ok=%s after_ms=%.0f"), *Pending, (Now - ActAt) * 1000.); }
                Ok.Add(Pending); Judge = nullptr; NextAt = Now + .3;
            }
            else if (Now > Deadline)
            {
                UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_INPUT no_effect=%s at=%.0f,%.0f stage=%d round=%d"), *Pending, At.X, At.Y, Stage, Round);
                Judge = nullptr;
            }
            return true;
        }
        const ALDBrawlBoard* Board = ALDBrawlBoard::Find(PC->GetWorld());
        const ALDGameState* State = PC->GetWorld()->GetGameState<ALDGameState>();
        if (!Board) { if (State) { Lobby(*PC, *State, Now); } return true; }
        if (!bSeenBoard) { bSeenBoard = true; }
        const FLDBrawlBoardView& V = Board->GetView();
        if (V.Stage != Stage || V.Round != Round) { Stage = V.Stage; Round = V.Round; StageAt = Now; }
        if (Stage == 1) { Pick(*PC, Now); }
        else if (Stage == 2) { Fight(*PC, V, Now); }
        else if (Stage == 3 && SkippedRound != Round && Now - StageAt > 2.) { Settle(Now); }
        else if (Stage == 4) { bOver = true; if (Now - StageAt > 14.) { Results(); } }
        return true;
    }

    void Lobby(ALDPlayerController& PC, const ALDGameState& State, double Now)
    {
        const FLDLobbyView& View = State.DemoLobby;
        if (View.Phase != ELDMatchPhase::Lobby || !View.Generation) { return; }
        if (bOver)
        {
            Ok.Add(TEXT("return"));
            FString Missing;
            for (const FString& Name : All()) { if (!Ok.Contains(Name)) { Missing += (Missing.IsEmpty() ? TEXT("") : TEXT(",")) + Name; } }
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_INPUT_DONE ok=%d of=%d missing=%s"), Ok.Num(), All().Num(), Missing.IsEmpty() ? TEXT("none") : *Missing);
            bOver = false;
            NextAt = Now + 1e6;
            FPlatformMisc::RequestExitWithStatus(false, Missing.IsEmpty() ? 0 : 3);
            return;
        }
        if (FirstLobbyAt < 0.) { FirstLobbyAt = Now; }
        if (Now - FirstLobbyAt < 6.) { return; }
        FVector2D Point;
        if (View.Ruleset != ELDRuleset::Brawl)
        {
            if (ButtonAt(TEXT("BrawlMode"), Point) && ClickAt(Point))
            { Expect(TEXT("switch"), 2., [] { const auto* P = Local(); const auto* S = P ? P->GetWorld()->GetGameState<ALDGameState>() : nullptr; return S && S->DemoLobby.Ruleset == ELDRuleset::Brawl; }); }
        }
        else if (ButtonAt(TEXT("StartMatch"), Point) && ClickAt(Point))
        { Expect(TEXT("start"), 90., [] { const auto* P = Local(); return P && ALDBrawlBoard::Find(P->GetWorld()); }); }
    }

    static FString OfferKey(const FLDProgressionView& View)
    {
        FString Key = View.CardOffer.OfferId.ToString() + FString::Printf(TEXT("/%d/%d/%d"), View.bHasCardOffer ? 1 : 0, int32(View.QueuedCardOffers), View.CardRerolls);
        for (const auto& Option : View.CardOffer.Options) { Key += TEXT("/") + Option.ToString(); }
        return Key;
    }
    static FString ActivesKey(const FLDProgressionView& View)
    {
        FString Key;
        for (const FLDActiveSlotView& Active : View.Actives) { Key += TEXT("/") + Active.DefinitionId.ToString(); }
        return Key;
    }
    // Cards in the bag: owned and on no skill, dash or body.
    static int32 Bagged(const FLDProgressionView& View)
    {
        return View.Cards.FilterByPredicate([](const FLDCardInstanceView& Card) { return !Card.IsInstalled(); }).Num();
    }
    static const FLDProgressionView* Progress() { ALDPlayerController* PC = Local(); const FLDProgressionView* View = PC ? PC->ReadOwnProgression() : nullptr; return View && View->bValid ? View : nullptr; }

    void Pick(ALDPlayerController& PC, double Now)
    {
        const FLDProgressionView* View = Progress();
        if (!View || !PC.HUDUI || Now - StageAt < 5. || Now - ActAt < .5) { return; }
        ULDBrawlPick* Page = PC.HUDUI->BrawlPick;
        ULDWorkshop* Shop = PC.HUDUI->Workshop;
        const FString Offer = OfferKey(*View);
        const auto OfferMoved = [Offer] { const auto* V = Progress(); return V && OfferKey(*V) != Offer; };
        FVector2D Point;
        if (Page && Page->IsShown())
        {
            if (!View->bHasCardOffer) { return; }
            if (Page->IsAskingElement())
            {
                if (Page->ProbeBox(ULDBrawlPick::EPart::Element, 0, Point) && ClickAt(Point)) { Expect(TEXT("element"), 2.5, OfferMoved); }
                return;
            }
            // A card that asks for its element first counts as pressed; the element then takes it.
            const auto Taken = [Offer] { const auto* V = Progress(); const auto* P = Local(); return (V && OfferKey(*V) != Offer) || (P && P->HUDUI && P->HUDUI->BrawlPick && P->HUDUI->BrawlPick->IsAskingElement()); };
            if (!Ok.Contains(TEXT("reroll")) && View->CardRerolls > 0)
            { if (Page->ProbeBox(ULDBrawlPick::EPart::Reroll, 0, Point) && ClickAt(Point)) { Expect(TEXT("reroll"), 2.5, OfferMoved); } }
            else if (View->BrawlFamily.IsNone())
            { if (Page->ProbeBox(ULDBrawlPick::EPart::Card, 0, Point) && ClickAt(Point)) { Expect(TEXT("family"), 2.5, [] { const auto* V = Progress(); return V && !V->BrawlFamily.IsNone(); }); } }
            else if (Round >= 1 && !(Ok.Contains(TEXT("swap")) && Ok.Contains(TEXT("sell")) && Ok.Contains(TEXT("pick_page"))))
            { if (Page->ProbeBox(ULDBrawlPick::EPart::Arrange, 0, Point) && ClickAt(Point)) { Expect(TEXT("arrange"), 2.5, [] { const auto* P = Local(); return P && P->HUDUI && P->HUDUI->Workshop && P->HUDUI->Workshop->IsOpen(); }); } }
            else if (!Ok.Contains(TEXT("pick_click")) || Ok.Contains(TEXT("skip_batch")))
            { if (Page->ProbeBox(ULDBrawlPick::EPart::Card, 0, Point) && ClickAt(Point)) { Expect(TEXT("pick_click"), 2.5, Taken); } }
            else if (!Ok.Contains(TEXT("pick_key"))) { Tap(EKeys::Two); Expect(TEXT("pick_key"), 2.5, Taken); }
            else if (Page->ProbeBox(ULDBrawlPick::EPart::Skip, 0, Point) && ClickAt(Point)) { Expect(TEXT("skip_batch"), 2.5, OfferMoved); }
            return;
        }
        if (!Shop || !Shop->IsOpen()) { return; }
        using EHit = ULDWorkshop::EHit;
        const int32 Cards = View->Cards.Num(), Bag = Bagged(*View);
        const FString Actives = ActivesKey(*View);
        if (!Ok.Contains(TEXT("swap")) && SwapTry < 12)
        {
            // The tree's nodes: one of them is the delivery the skill has, so the next one is tried until the skill changes.
            if (Shop->ProbeBox(EHit::Choice, 1, SwapTry % 4, Point)) { if (ClickAt(Point)) { ++SwapTry; Expect(TEXT("swap"), 2., [Actives] { const auto* V = Progress(); return V && ActivesKey(*V) != Actives; }); } }
            else if (Shop->ProbeBox(EHit::Deliveries, 1, INDEX_NONE, Point) && ClickAt(Point)) { ActAt = Now; }
        }
        else if ((!Ok.Contains(TEXT("bag_pick")) || (!Ok.Contains(TEXT("sell")) && Bag == 0)) && View->bHasCardOffer && Shop->ShownTab() == ULDWorkshop::ETab::Offers)
        { TapWithAlt(EKeys::One); Expect(TEXT("bag_pick"), 3., [Bag] { const auto* V = Progress(); return V && Bagged(*V) > Bag; }); NextAt = Now + AltLead; }
        else if (!Ok.Contains(TEXT("sell")) && Bag > 0)
        {
            if (Shop->ShownTab() != ULDWorkshop::ETab::Library) { if (Shop->ProbeBox(EHit::Tab, INDEX_NONE, int32(ULDWorkshop::ETab::Library), Point) && ClickAt(Point)) { ActAt = Now; bMarked = false; } }
            else if (!bMarked) { if (Shop->ProbeBox(EHit::Mark, INDEX_NONE, 0, Point) && ClickAt(Point)) { ActAt = Now; bMarked = true; } }
            else if (Shop->ProbeBox(EHit::Sell, INDEX_NONE, INDEX_NONE, Point) && ClickAt(Point))
            { bMarked = false; Expect(TEXT("sell"), 2.5, [Cards] { const auto* V = Progress(); return V && V->Cards.Num() < Cards; }); }
        }
        else if (View->bHasCardOffer)
        {
            if (Shop->ShownTab() != ULDWorkshop::ETab::Offers) { if (Shop->ProbeBox(EHit::Tab, INDEX_NONE, int32(ULDWorkshop::ETab::Offers), Point) && ClickAt(Point)) { ActAt = Now; } }
            else if (Shop->ProbeBox(EHit::Option, 0, 0, Point) && ClickAt(Point, EKeys::RightMouseButton)) { Expect(TEXT("pick_page"), 2.5, [Bag] { const auto* V = Progress(); return V && Bagged(*V) > Bag; }); }
        }
    }
    bool bMarked = false;

    void Fight(ALDPlayerController& PC, const FLDBrawlBoardView& V, double Now)
    {
        if (PC.IsWatching())
        {
            int32 Open = 0;
            for (const FLDBrawlBoardRing& Ring : V.RingViews) { Open += Ring.Ball == 3 ? 1 : 0; }
            if (Open > 1 && !Ok.Contains(TEXT("watch")) && Now - ActAt > 1.)
            {
                const FGuid Was = PC.BenchFocus;
                Tap(EKeys::Right);
                Expect(TEXT("watch"), 2., [Was] { const auto* P = Local(); return P && P->BenchFocus.IsValid() && P->BenchFocus != Was; });
            }
            return;
        }
        const FLDBrawlBoardRow* Mine = V.Rows.FindByPredicate([&](const FLDBrawlBoardRow& R) { return R.Contender == PC.OwnerState.ContenderId; });
        if (!PC.CanWorldCommand() || !PC.GetPawn() || !Mine || !V.Rows.IsValidIndex(Mine->Opponent) || !V.RingViews.IsValidIndex(Mine->Ring) || V.RingViews[Mine->Ring].Ball != 3) { return; }
        const auto* Relay = PC.LocalView();
        const FLDObservedFrameRead Read = Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
        if (!Read.Frame || Read.Status != ELDObservedViewStatus::Current) { return; }
        const FGuid FoeId = V.Rows[Mine->Opponent].Contender;
        const FLDObservedUnitView* Foe = Read.Frame->Units.FindByPredicate([&](const FLDObservedUnitView& U) { return U.Kind == ELDObservedUnitKind::Contender && U.ContenderId == FoeId && U.Health.CurrentP2 > 0; });
        FVector2D Pixels, ViewSize;
        UGameViewportClient* Client = PC.GetWorld()->GetGameViewport();
        if (!Foe || !Client || !Client->GetGameViewportWidget().IsValid() || !PC.ProjectWorldLocationToScreen(Foe->FeetCm + FVector(0., 0., 60.), Pixels)) { return; }
        Client->GetViewportSize(ViewSize);
        const FVector2D Point(Client->GetGameViewportWidget()->GetCachedGeometry().GetAbsolutePositionAtCoordinates(Pixels / ViewSize));
        Move(Point);
        int64 NowMs = 0;
        PC.ReadDemoAuthorityTimeMs(NowMs);
        if (Now > SkillAt)
        {
            SkillAt = Now + .7;
            struct FBinding { ELDCombatEntry Entry; FKey Key; const TCHAR* Name; };
            static const FBinding Bound[] = {{ELDCombatEntry::Q, EKeys::Q, TEXT("Q")}, {ELDCombatEntry::W, EKeys::W, TEXT("W")}, {ELDCombatEntry::E, EKeys::E, TEXT("E")}, {ELDCombatEntry::Dash, EKeys::D, TEXT("dash")}};
            if (SkillTurn % 5 == 4)
            {
                ++SkillTurn;
                if (NowMs < PC.CombatView.DuelParryReadyAtMs) { return; }
                Tap(EKeys::F);
                Expect(TEXT("parry"), .8, [NowMs] { const auto* P = Local(); return P && P->CombatView.DuelParryReadyAtMs > NowMs; });
                return;
            }
            const FBinding& Next = Bound[SkillTurn++ % 5];
            const auto ReadyAt = [Entry = Next.Entry] { const auto* P = Local(); const FLDCombatEntryView* E = P ? P->CombatView.Entries.FindByPredicate([Entry](const FLDCombatEntryView& R) { return R.Entry == Entry; }) : nullptr; return E ? E->ReadyAtMs : int64(-1); };
            const int64 Was = ReadyAt();
            if (Was < 0 || Was > NowMs) { SkillAt = Now; return; }
            Tap(Next.Key);
            Expect(Next.Name, 1.2, [ReadyAt, NowMs] { return ReadyAt() > NowMs; });
            return;
        }
        if (Now > WalkAt)
        {
            WalkAt = Now + .9;
            const FVector From = PC.GetPawn()->GetActorLocation();
            Press(EKeys::RightMouseButton);
            if (!Ok.Contains(TEXT("walk"))) { Expect(TEXT("walk"), .8, [From] { const auto* P = Local(); return P && P->GetPawn() && FVector::Dist2D(P->GetPawn()->GetActorLocation(), From) > 40.; }); }
        }
    }

    void Settle(double Now)
    {
        const int32 Of = Round;
        const auto Left = [Of] { const auto* P = Local(); const auto* B = P ? ALDBrawlBoard::Find(P->GetWorld()) : nullptr; return B && (B->GetView().Stage != 3 || B->GetView().Round != Of); };
        FVector2D Point;
        // Two seconds in, with five to go: an end within one second is the skip's.
        if (Round % 2 == 0) { if (ButtonAt(TEXT("BrawlSkipSettle"), Point) && ClickAt(Point)) { SkippedRound = Round; Expect(TEXT("settle_button"), 1., Left); } }
        else { SkippedRound = Round; Tap(EKeys::SpaceBar); Expect(TEXT("settle_space"), 1., Left); }
    }

    void Results()
    {
        FVector2D Point;
        if (ButtonAt(TEXT("ResultReturnToLobby"), Point) && ClickAt(Point))
        { Expect(TEXT("return"), 20., [] { const auto* P = Local(); return P && !ALDBrawlBoard::Find(P->GetWorld()); }); }
    }
};
FInputProbe* GInputProbe = nullptr;
void StartInputProbe()
{
    if (GInputProbe || !FParse::Param(FCommandLine::Get(), TEXT("LDBrawlInputProbe"))) { return; }
    GInputProbe = new FInputProbe();
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(GInputProbe, &FInputProbe::Tick));
}
const struct FInputProbeStart
{
    FInputProbeStart() { FCoreDelegates::GetOnPostEngineInit().AddStatic(&StartInputProbe); }
} GInputProbeStart;
}
}
#endif
