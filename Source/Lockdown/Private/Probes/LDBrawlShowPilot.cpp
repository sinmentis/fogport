#include "CoreMinimal.h"
#if WITH_DEV_AUTOMATION_TESTS
// -LDBrawlShowPilot (docs/systems/BRAWL_UI.md), Development builds only: plays the Host's own seat through the same calls the keys make, so the real
// brawl screen can be filmed with -LDRecordGame: room, picks, fights, crown, results, back to the room. It never opens the pick
// page itself. -LDBrawlShowInput sends the lobby's switch and start, and the settle's skip, as mouse and key events through
// Slate instead of calling the controller (no desktop input is touched). -LDBrawlShowWin keeps the seat unhurt so the crown is its own; it needs -LDDevGrowthFixture.
#include "Containers/Ticker.h"
#include "Combat/LDCombatTypes.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDGrowthProtocol.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Navigation/LDNavigationComponent.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDHUD.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorkshop.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "UObject/UObjectIterator.h"

namespace LDDemoTests
{
namespace
{
struct FShowPilot
{
    double NextAt = 0., LobbyAt = 0., StageAt = 0., OverAt = 0., NextOrder = 0., NextSkill = 0., NextPick = 0., NextStrafe = 0., CueAt = 0.;
    int32 LobbyStep = 0, Match = 0, Stage = -1, Round = -1;
    bool bWasLobby = false, bOpened = false, bReturned = false, bBuffed = false, bBuff = false, bInput = false;
    // -LDBrawlShowInput: the press waiting for its release, and the settle (round) whose skip was sent.
    bool bMouseDown = false, bSpaceDown = false;
    FVector2D MouseAt = FVector2D::ZeroVector;
    int32 SkippedRound = -1;
    uint32 LastCueKey = 0;
    float Strafe = 1.f;
    int32 Skill = 0;
    FRandomStream Rand{4711};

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

    // One left click on a shown button's middle, as the platform delivers it: move, press, release on a later tick. Slate finds
    // the widget under the point itself, so a button that is covered, disabled or off the screen is not clicked.
    bool Click(const TCHAR* Name)
    {
        for (TObjectIterator<ULDCommandButton> It; It; ++It)
        {
            if (It->GetName() != Name || !It->IsVisible() || !It->GetCachedWidget().IsValid()) { continue; }
            const FGeometry& G = It->GetCachedGeometry();
            if (G.GetLocalSize().X < 1.f) { continue; }
            MouseAt = FVector2D(G.GetAbsolutePositionAtCoordinates(FVector2D(.5, .5)));
            FSlateApplication& Slate = FSlateApplication::Get();
            Slate.ProcessMouseMoveEvent(FPointerEvent(0u, MouseAt, MouseAt, TSet<FKey>(), EKeys::Invalid, 0.f, FModifierKeysState()));
            const bool bHandled = Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0u, MouseAt, MouseAt, TSet<FKey>({EKeys::LeftMouseButton}),
                EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
            bMouseDown = true;
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT input click=%s at=%.0f,%.0f enabled=%d hovered=%d handled=%d"), Name, MouseAt.X, MouseAt.Y,
                It->GetIsEnabled() ? 1 : 0, It->IsHovered() ? 1 : 0, bHandled ? 1 : 0);
            return true;
        }
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT input click=%s not_shown"), Name);
        return false;
    }

    void Space(bool bDown)
    {
        const FKeyEvent Key(EKeys::SpaceBar, FModifierKeysState(), 0, false, 32, 32);
        FSlateApplication& Slate = FSlateApplication::Get();
        const bool bHandled = bDown ? Slate.ProcessKeyDownEvent(Key) : Slate.ProcessKeyUpEvent(Key);
        bSpaceDown = bDown;
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT input space down=%d handled=%d"), bDown ? 1 : 0, bHandled ? 1 : 0);
    }

    // Lets go of what the last tick pressed; false while nothing was held.
    bool Release()
    {
        if (bMouseDown)
        {
            bMouseDown = false;
            FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0u, MouseAt, MouseAt, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
            return true;
        }
        if (bSpaceDown) { Space(false); return true; }
        return false;
    }

    bool Tick(float)
    {
        const double Now = FPlatformTime::Seconds();
        if (Now < NextAt) { return true; }
        NextAt = Now + .05;
        ALDPlayerController* PC = Local();
        if (!PC || !PC->IsLocalController()) { return true; }
        if (bInput && Release()) { NextAt = Now + .1; return true; }
        const ALDBrawlBoard* Board = ALDBrawlBoard::Find(PC->GetWorld());
        const ALDGameState* State = PC->GetWorld()->GetGameState<ALDGameState>();
        if (!Board)
        {
            if (State) { TickLobby(*PC, *State, Now); }
            return true;
        }
        bWasLobby = false;
        const FLDBrawlBoardView& V = Board->GetView();
        if (V.Stage != Stage || V.Round != Round)
        {
            Stage = V.Stage; Round = V.Round; StageAt = Now; bOpened = false; NextPick = Now + 7.;
            if (Stage == 4) { OverAt = Now; }
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT stage=%d round=%d"), Stage, Round);
        }
        if (Stage == 1) { TickPick(*PC, Now); }
        else if (Stage == 2) { TickFight(*PC, V, Now); }
        else if (Stage == 3 && bInput && SkippedRound != Round && Now - StageAt > 3.)
        {
            // Round 1 by the button, round 2 by the key, the later settles in turn.
            SkippedRound = Round;
            if (Round % 2 == 0) { Click(TEXT("BrawlSkipSettle")); } else { Space(true); }
        }
        else if (Stage == 4 && !bReturned && Now - OverAt > 24.)
        {
            bReturned = true;
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT return_to_lobby"));
            PC->ReturnDemoToLobby();
        }
        if (Match >= 2 && Stage == 1 && Now - StageAt > 12.) { FPlatformMisc::RequestExitWithStatus(false, 0); }
        return true;
    }

    void TickLobby(ALDPlayerController& PC, const ALDGameState& State, double Now)
    {
        const FLDLobbyView& Lobby = State.DemoLobby;
        if (Lobby.Phase != ELDMatchPhase::Lobby || !Lobby.Generation) { return; }
        if (!bWasLobby) { bWasLobby = true; LobbyAt = Now; LobbyStep = 0; bReturned = false; Stage = -1;
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT lobby ruleset=%d"), int32(Lobby.Ruleset)); }
        const double T = Now - LobbyAt;
        if (LobbyStep == 0 && T > 7.) { LobbyStep = 1; if (Lobby.Ruleset != ELDRuleset::Brawl) { if (bInput) { Click(TEXT("BrawlMode")); } else { PC.SetBrawlMode(true); } } }
        else if (LobbyStep == 1 && T > 14.) { LobbyStep = 2; PC.SetDemoReady(true); }
        else if (LobbyStep >= 2 && T > 16. && Now > NextOrder) { NextOrder = Now + 3.; if (LobbyStep == 2) { ++Match; LobbyStep = 3; }
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT start match=%d can=%d"), Match, Lobby.CanStart ? 1 : 0); if (bInput) { Click(TEXT("StartMatch")); } else { PC.StartDemoMatch(); } }
    }

    void TickPick(ALDPlayerController& PC, double Now)
    {
        if (!PC.HUDUI) { return; }
        const ULDWorkshop* Shop = PC.HUDUI->Workshop;
        const bool bOpen = Shop && Shop->IsOpen();
        if (bOpen != bOpened) { bOpened = bOpen; UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT pick_page open=%d at=%.2f"), bOpen ? 1 : 0, Now - StageAt); }
        if (Now < NextPick || !PC.HUDUI->ChoicesPanel) { return; }
        const FLDProgressionView* View = PC.ReadOwnProgression();
        if (!View || !View->bValid || !View->bHasCardOffer || View->CardOffer.Options.IsEmpty()) { return; }
        NextPick = Now + 2.6;
        const int32 Index = Rand.RandRange(0, View->CardOffer.Options.Num() - 1);
        const bool bSent = PC.HUDUI->ChoicesPanel->PickCard(View->CardOffer.OfferId, Index, true);
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT pick card=%s sent=%d queued=%d"), *View->CardOffer.Options[Index].ToString(), bSent ? 1 : 0, int32(View->QueuedCardOffers));
    }

    void TickFight(ALDPlayerController& PC, const FLDBrawlBoardView& V, double Now)
    {
        if (PC.HUDUI && PC.HUDUI->Workshop && PC.HUDUI->Workshop->IsOpen() && Now - StageAt > 1. && !bOpened)
        { bOpened = true; UE_LOG(LogLDMatch, Error, TEXT("LD_BRAWL_PILOT the pick page is still open in the fight")); }
        if (bBuff && !bBuffed && Now - StageAt > 2.)
        {
            ELDGrowthReason Why = ELDGrowthReason::None;
            bBuffed = PC.SubmitDevTest(ELDDevTestOp::SetInvulnerable, 1, Why) != 0;
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_PILOT invulnerable sent=%d"), bBuffed ? 1 : 0);
        }
        if (!PC.CanWorldCommand() || !PC.Navigation || !PC.GetPawn()) { return; }
        const FLDBrawlBoardRow* Mine = V.Rows.FindByPredicate([&](const FLDBrawlBoardRow& R) { return R.Contender == PC.OwnerState.ContenderId; });
        if (!Mine || !V.Rows.IsValidIndex(Mine->Opponent) || !V.RingViews.IsValidIndex(Mine->Ring) || V.RingViews[Mine->Ring].Ball != 3) { return; }
        const FGuid FoeId = V.Rows[Mine->Opponent].Contender;
        const auto* Relay = PC.LocalView();
        const FLDObservedFrameRead Read = Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
        if (!Read.Frame || Read.Status != ELDObservedViewStatus::Current) { return; }
        const FLDObservedUnitView* Foe = Read.Frame->Units.FindByPredicate([&](const FLDObservedUnitView& U)
            { return U.Kind == ELDObservedUnitKind::Contender && U.ContenderId == FoeId && U.Health.CurrentP2 > 0; });
        if (!Foe) { return; }
        const FVector Me = PC.GetPawn()->GetActorLocation(), Him = Foe->FeetCm;
        const double Dist = FVector::Dist2D(Me, Him);
        PC.Navigation->DevSetAimRay(TPair<FVector, FVector>(Him + FVector(0, 0, 3000.), FVector(0, 0, -1.)));
        int64 NowMs = 0;
        PC.ReadDemoAuthorityTimeMs(NowMs);
        // A human-like parry: most casts and some third swings, about 0.25 s after the cue shows.
        if (Foe->ActionCue != ELDObservedActionCue::None && Dist < 420. && NowMs >= PC.CombatView.DuelParryReadyAtMs
            && Foe->ActionCueAgeMs < 400 && Foe->ActionCueImpactDelayMs > Foe->ActionCueAgeMs && Foe->ActionCueImpactDelayMs - Foe->ActionCueAgeMs < 330
            && (Foe->ActionCue == ELDObservedActionCue::Cast || Rand.FRand() < .06f))
        { PC.ServerDuelParry(PC.OwnerState.Match); }
        if (Now > NextSkill)
        {
            NextSkill = Now + .3;
            static const ELDCombatEntry Order[] = {ELDCombatEntry::E, ELDCombatEntry::Q, ELDCombatEntry::W, ELDCombatEntry::Dash};
            for (int32 I = 0; I < 4; ++I)
            {
                const ELDCombatEntry Entry = Order[(Skill + I) % 4];
                const FLDCombatEntryView* E = PC.CombatView.Entries.FindByPredicate([&](const FLDCombatEntryView& R) { return R.Entry == Entry; });
                if (!E || E->DefinitionId.IsNone() || E->ReadyAtMs > NowMs) { continue; }
                const double Reach = E->RangeCm > 0 ? E->RangeCm : FMath::Max(double(E->AreaRadiusCm), 220.);
                if (Entry == ELDCombatEntry::Dash ? Dist < 450. : Dist > Reach) { continue; }
                PC.ActivateCombatEntry(Entry);
                PC.ConfirmArmedCombat();
                Skill = (Skill + I + 1) % 4;
                NextSkill = Now + Rand.FRandRange(.7f, 1.3f);
                NextOrder = Now + .35;
                return;
            }
        }
        if (Now > NextOrder)
        {
            if (Now > NextStrafe && Dist < 350.)
            {
                NextStrafe = Now + Rand.FRandRange(2.5f, 4.f);
                Strafe = -Strafe;
                const FVector Away = (Me - Him).GetSafeNormal2D();
                PC.Navigation->Navigate(FVector(Him + Away.RotateAngleAxis(60.f * Strafe, FVector::UpVector) * 260.) * FVector(1, 1, 0) + FVector(0, 0, Him.Z));
                NextOrder = Now + .55;
                return;
            }
            PC.Navigation->AttackUnit(Foe->Handle, Foe->ObservationEpoch);
            NextOrder = Now + .6;
        }
    }
};
FShowPilot* GShowPilot = nullptr;
void StartShowPilot()
{
    if (GShowPilot || !FParse::Param(FCommandLine::Get(), TEXT("LDBrawlShowPilot"))) { return; }
    GShowPilot = new FShowPilot();
    GShowPilot->bInput = FParse::Param(FCommandLine::Get(), TEXT("LDBrawlShowInput"));
    GShowPilot->bBuff = FParse::Param(FCommandLine::Get(), TEXT("LDBrawlShowWin"));
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(GShowPilot, &FShowPilot::Tick));
}
const struct FShowPilotStart
{
    FShowPilotStart() { FCoreDelegates::GetOnPostEngineInit().AddStatic(&StartShowPilot); }
} GShowPilotStart;
}
}
#endif
