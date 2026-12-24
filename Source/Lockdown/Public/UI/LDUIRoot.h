#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "Blueprint/UserWidget.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Types/SlateEnums.h"
#include "UI/LDTerms.h"
#include "UI/LDUIFonts.h"
#include "UI/LDPracticeSteps.h"
#include "UI/LDBrawlHud.h"
#include "Framework/LDBrawlBoard.h"
#include "LDUIRoot.generated.h"

class UBorder;
class UCanvasPanel;
class UDataTable;
class UEditableTextBox;
class UHorizontalBox;
class USizeBox;
class UTextBlock;
class UVerticalBox;
class ULDCommandButton;
class ULDPanel;
class ULDWorldLabels;
class ULDBigMap;
class ULDWorldFeedback;
class ALDPlayerController;
class ALDGameState;
class FLDDemoContentSnapshot;
struct FLDDemoContentDefinitions;
struct FLDPublicMatchView;
namespace LDUIPaint { struct FContext; }

// Local navigation only (VISION_AND_UI navigation; MOVEMENT_INPUT_AND_CAMERA input ownership): one main panel at a time, each with at most one child confirmation.
UENUM()
enum class ELDUIMainPanel : uint8 { None, Menu, Settings, Choices, DevTest };
enum class ELDUIInputLayer : uint8 { None, TextEditing, ChildConfirmation, MainPanel };
enum class ELDFrontendAttempt : uint8 { None, Host, Join };
// Notice: a frontend message with one 知道了 button (why the room ended or the connection dropped).
enum class ELDRootConfirm : uint8 { None, Exit, LeaveRoom, Notice };

// The lobby's answer line (UI-04): an answer shows for InfoSeconds, a refusal for RefusalSeconds; a room command still
// waiting for its receipt keeps its line.
namespace LDLobbyLine
{
    inline constexpr double InfoSeconds = 4.;
    inline constexpr double RefusalSeconds = 9.;
    inline bool Visible(double Age, bool bRefused, bool bPending)
    {
        return bPending || (Age >= 0. && Age < (bRefused ? RefusalSeconds : InfoSeconds));
    }
    // A new line is a refusal only when it came with a new serial the controller marked refused; text replaced under the
    // same serial (the pending "处理中" line) never is.
    inline bool Refused(uint32 SeenSerial, uint32 Serial, uint32 RefusedSerial)
    {
        return Serial != SeenSerial && Serial != 0 && RefusedSerial == Serial;
    }
}

// The lobby's room address line (Host only). Masked (LDRoomCode::MaskEndpoint) unless bFull; full, it is the endpoint and,
// when it has one, its room code (「192.168.1.23:7777 · FG-Q91H-819S」).
namespace LDRoomAddress
{
    LOCKDOWN_API FString Shown(const FString& Endpoint, bool bFull);
}

// The 进场片花's leaning bands, the HUD's stage change in miniature (HUD motion batch 3, bold: a dark lead band, the orange band
// with a light running in it, a white line and the ink fill, each a share behind the one before). Over a lobby they close
// from the left (CloseSec) and travel on (OpenSec), leaving the bumper's picture; when the bumper is released they cross once
// more inside FadeSec (0.5 s, PO 2026-12-19), so the moment it is gone is the one it always had.
namespace LDBumper
{
    inline constexpr double CloseSec = LDMotionTokens::Roll;
    inline constexpr double OpenSec = .34;
    inline constexpr double FadeSec = .5;
    inline constexpr double ExitCloseSec = LDMotionTokens::Enter;
    // The bands, front to back: their widths (0: the fill), and each one's share of a wipe it starts after the one before.
    inline constexpr int32 Bands = 4;
    inline constexpr float BandWidth[Bands] = {160.f, 64.f, 3.f, 0.f};
    inline constexpr double BandLag = .14;
    // How far band Index has come (0..1) when the whole wipe is at Share; closing the lead goes first, opening the fill does.
    inline double BandShare(double Share, int32 Index, bool bOpening)
    {
        const int32 Order = bOpening ? Bands - 1 - Index : Index;
        const double Span = 1. - BandLag * double(Bands - 1);
        return FMath::Clamp((Share - BandLag * double(Order)) / Span, 0., 1.);
    }
    // The picture's slow push while it stands, 1.04 down to 1 over PushSec.
    inline constexpr double PushSec = 1.5;
    inline float PictureScale(double SinceOpen)
    {
        if (SinceOpen <= 0.) { return 1.04f; }
        const double U = 1. - FMath::Min(1., SinceOpen / PushSec);
        return float(FMath::Lerp(1.04, 1., 1. - U * U * U));
    }
    // Shares of the way across, 0 (not started) .. 1 (through): the screen is covered from Closing 1 until Opening starts.
    struct FWipe
    {
        double Closing = 0.;
        double Opening = 1.;
        // The bumper's picture is up (under the slabs while they travel on); false while the lobby or the field is behind them.
        bool bPicture = true;
        bool bSlabs = false;
    };
    // SinceWipe: seconds since the lobby began to close (negative: no lobby to close); SinceRelease: since the bumper was
    // released (negative: still held).
    inline FWipe Wipe(double SinceWipe, double SinceRelease)
    {
        FWipe Out;
        if (SinceRelease >= 0.)
        {
            Out.bPicture = SinceRelease < ExitCloseSec;
            Out.Closing = FMath::Clamp(SinceRelease / ExitCloseSec, 0., 1.);
            Out.Opening = FMath::Clamp((SinceRelease - ExitCloseSec) / (FadeSec - ExitCloseSec), 0., 1.);
            Out.bSlabs = SinceRelease < FadeSec;
        }
        else if (SinceWipe >= 0. && SinceWipe < CloseSec + OpenSec)
        {
            Out.bPicture = SinceWipe >= CloseSec;
            Out.Closing = FMath::Clamp(SinceWipe / CloseSec, 0., 1.);
            Out.Opening = FMath::Clamp((SinceWipe - CloseSec) / OpenSec, 0., 1.);
            Out.bSlabs = true;
        }
        return Out;
    }
}

// The open tab's block on its way from the tab that was open before.
struct FLDTabGlide
{
    static constexpr double Seconds = .14;
    int32 From = INDEX_NONE;
    double At = -1.;
    void Start(int32 Old) { From = Old; At = FPlatformTime::Seconds(); }
    bool IsMoving() const { return At >= 0. && FPlatformTime::Seconds() - At < Seconds; }
};

// One member's place in the lobby line-up, kept while the member stays: its figure, plate and last build, what each was built
// from, and the local times its own motion runs on (ULDUIRoot::AnimateLobby). A place whose member left fades out and goes.
struct FLDLobbyPlace
{
    FGuid Member;
    TWeakObjectPtr<USizeBox> Figure, Plate, Previous;
    uint32 FigureKey = 0, PlateKey = 0, PreviousKey = 0;
    bool bReady = false;
    // Where it stands (a share of the stage's width) and how tall the figure is, and what it glides from.
    float X = .5f, FromX = .5f, Height = 0.f, FromHeight = 0.f;
    double MovedAt = -1., LandAt = -1., ReadyAt = -1., LeftAt = -1.;
};

// A codex row found since the page was last open: its dashed hole turns over into the chain once.
struct FLDCodexFlip
{
    TWeakObjectPtr<UWidget> Tile, Hole;
    double At = 0.;
    bool bTurned = false;
};

// UE reloads the frontend map after a failed join or host, so the typed endpoint, the open page and the attempt
// outcome must outlive the root widget. Held by the GameInstance for this process only; never written to disk.
UCLASS()
class ULDStartPageDraft : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    FString Address, Port, Endpoint, Notice, SeenConnection;
    // The AI opponents a room the start page's 创建房间 opens starts with (no start-page stepper; the Host changes them in
    // the lobby, 0..MaxOpponents).
    int32 AICount = 3;
    ELDFrontendAttempt Attempt = ELDFrontendAttempt::None;
    // The attempt Notice reports, so the start page shows it on that card; None shows it under the page.
    ELDFrontendAttempt NoticeFor = ELDFrontendAttempt::None;
    bool bStartPage = false;
    bool bJoinTab = false;
    // When this process last had the codex open (its start before that): chains found later turn over once on the page.
    int64 CodexSeenUnix = FDateTime::UtcNow().ToUnixTimestamp();
};

UCLASS()
class LOCKDOWN_API ULDUIRoot : public UUserWidget
{
    GENERATED_BODY()
public:
    // Highest active local layer. Back consumes exactly one layer per press:
    // CloseTopModal -> cancel Armed -> CloseTopPanel -> ToggleMainPanel(Menu).
    ELDUIInputLayer TopInputLayer() const;
    // Ends text editing, else closes the topmost child confirmation (the root's own, else the open main panel's).
    // True when that layer consumed Back, including a panel prompt that must be answered explicitly.
    bool CloseTopModal();
    // The open main panel's child confirmation when it waits without capturing input (ULDPanel::ChildConfirmationYields) and
    // nothing above it (text editing, the root's own confirmation) holds input; null otherwise.
    ULDPanel* YieldingConfirmation() const;
    // Closes the open main panel; the frontend Start page first cancels its in-flight join.
    // True also when the panel kept itself open by showing its own confirmation.
    bool CloseTopPanel();
    ELDUIMainPanel ActiveMainPanel() const;
    // One main panel at a time: closes the others first and toggles the active one closed.
    void ToggleMainPanel(ELDUIMainPanel Panel);
    // Opens a registered panel without toggling (such as the growth panel's automatic open for a new offer or new points).
    // False when it is not registered, the root confirmation is up, or another panel keeps itself open.
    bool ShowMainPanel(ELDUIMainPanel Panel);
    // HUD-created Attributes/Choices/DevTest panels, held weakly; nullptr unregisters.
    void RegisterMainPanel(ELDUIMainPanel Panel, ULDPanel* Widget);
    // The single leave path (lobby, in-match menu and the HUD result screen): back to the frontend.
    void LeaveRoom();
    void ToggleMenu();
    bool PointerOverUI(bool bAllowMinimapHover=false) const;
    void DismissMenu();
    bool IsMenuOpen() const {return bMenuOpen;}
    bool IsRulesOpen() const;
    // The match's results phase: the HUD result screen owns the page and Back opens no menu over it (like the lobby).
    bool IsResultsPage() const {return bInResults;}
    // The 进场片花 (load bumper) is on screen, held or fading out.
    bool IsBumperShown() const;
    // The title and lobby pictures are opaque and fill the screen: while one of them covers the viewport the 3D world behind
    // it is not rendered. Called from the owning controller's tick, which runs before the frame's viewport draw, so the
    // world is back in the very frame the lobby picture goes away (no black frame entering the match).
    void SyncWorldRendering();
    // The enlarged map stops reading the world that is about to go (ULDGameInstance::ReturnAfterFailure).
    void FreezeForWorldTeardown();
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
private:
    // Overhead unit names: the bottom layer of the world canvas, shown exactly while the in-match HUD is.
    UPROPERTY() TObjectPtr<ULDWorldLabels> WorldLabels;
    // Floating numbers, own rewards and level-up/kill confirmations over the bodies; above the names, shown like them.
    UPROPERTY() TObjectPtr<ULDWorldFeedback> WorldFeedback;
    // The death glide's mark and the practice rings' names (LDWorldMoments), in the same bottom layer and shown like the labels.
    UPROPERTY() TObjectPtr<UWidget> WorldMoments;
    // 按住放大小地图, in the viewport over the HUD (made with the first played frame).
    UPROPERTY() TObjectPtr<ULDBigMap> BigMap;
    void TickBigMap(ALDPlayerController& PC,bool bPlaying);
    // 练功场's five steps at the left, over the world and under the HUD, away while the build page, the stat ring or a panel is up.
    UPROPERTY() TObjectPtr<UWidget> PracticeCard;
    LDPracticeSteps::FTracker PracticeSteps;
    void TickPracticeSteps(const ALDPlayerController& PC,bool bShown);
    // 淫人王: builds the brawl read model, plays its moments and shows its layer (LDBrawlHud).
    void TickBrawlBoard(const ALDPlayerController& PC,bool bShown);
    // Title and room entry share the left edge, not the match workshop's layout.
    UPROPERTY() TObjectPtr<USizeBox> FrontendPage;
    UPROPERTY() TObjectPtr<UVerticalBox> MainMenu;
    UPROPERTY() TObjectPtr<UWidget> StartPage;
    // The two logo lines; they step aside while the start content shows.
    UPROPERTY() TObjectPtr<UWidget> FrontendLogo;
    // The title and the main menu; the start content takes its place.
    UPROPERTY() TObjectPtr<UVerticalBox> HomePage;
    // The main menu's items the white hover rule travels between: the home page's own, and the corner links every page keeps.
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> HomeItems;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> CornerItems;
    UPROPERTY() TObjectPtr<ULDCommandButton> ReconnectCard;
    // The title screen still has to come in (TickFrontend waits for the first painted frame).
    bool bFrontIntro = true;
    FVector2D BackdropAt = FVector2D::ZeroVector;
    void PlayFrontIntro();
    void PaintItemRule(const LDUIPaint::FContext& Paint, const UWidget* Layer) const;
    mutable TWeakObjectPtr<const UWidget> RuleOn;
    mutable FBox2D RuleFrom = FBox2D(ForceInit), RuleLast = FBox2D(ForceInit);
    mutable double RuleAt = -1., RuleSeenAt = -1.;
    // Shows the front page and its corners exactly while no other page covers them.
    void PresentFrontend();
    // A start action that could not run or failed: its field (or the name's) shakes once and keeps a red line until the typed
    // text changes or the next attempt runs.
    UPROPERTY() TObjectPtr<UWidget> NameField;
    UPROPERTY() TObjectPtr<UWidget> AddressField;
    ELDFrontendAttempt StartFaultKind = ELDFrontendAttempt::None;
    bool bStartFaultName = false;
    bool bStartFaultDue = false;
    double StartFaultAt = -1.;
    FString StartFaultText;
    void RefuseStart(ELDFrontendAttempt Kind, bool bName = false);
    void TickStartFault();
    void PaintStartFault(const LDUIPaint::FContext& Paint) const;
    void PaintStartAction(const LDUIPaint::FContext& Paint, ELDFrontendAttempt Kind) const;
    UPROPERTY() TObjectPtr<UHorizontalBox> FrontLinks;
    UPROPERTY() TObjectPtr<UWidget> HomePatch;
    UPROPERTY() TObjectPtr<UTextBlock> JoinHint;
    UPROPERTY() TObjectPtr<UVerticalBox> HostFields;
    UPROPERTY() TObjectPtr<UVerticalBox> JoinFields;
    UPROPERTY() TObjectPtr<ULDCommandButton> HostTab;
    UPROPERTY() TObjectPtr<ULDCommandButton> JoinTab;
    void SelectStartTab(bool bJoin);
    // A failure notice reads as one plain sentence; the engine's codes wait behind 详情.
    UPROPERTY() TObjectPtr<ULDCommandButton> NoticeDetailButton;
    UPROPERTY() TObjectPtr<UTextBlock> NoticeDetail;
    // The 详情 row moves under the action its notice answers (host, join, or the general line).
    UPROPERTY() TObjectPtr<UWidget> NoticeDetailRow;
    UPROPERTY() TObjectPtr<UVerticalBox> HostStatus;
    UPROPERTY() TObjectPtr<UVerticalBox> JoinStatus;
    UPROPERTY() TObjectPtr<UVerticalBox> GeneralStatus;
    bool bNoticeDetailOpen = false;
    UPROPERTY() TArray<TObjectPtr<UWidget>> FrontendCorners;
    UPROPERTY() TObjectPtr<UWidget> FrontendBackground;
    double FrontendShownAt=-1.;
    UPROPERTY() TObjectPtr<UEditableTextBox> NameBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> AddressBox;
    // Never shown: the join port stays the default unless the typed address names one (host:port). Probes set it.
    UPROPERTY() TObjectPtr<UEditableTextBox> PortBox;
    UPROPERTY() TObjectPtr<ULDCommandButton> StartButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> HostButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> JoinButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> CancelJoinButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> StartBackButton;
    UPROPERTY() TObjectPtr<UTextBlock> Feedback;
    // The start page's two cards: each shows its own attempt's notice and, while that attempt runs, a turning ring.
    UPROPERTY() TObjectPtr<UTextBlock> HostFeedback;
    UPROPERTY() TObjectPtr<UTextBlock> JoinFeedback;
    UPROPERTY() TObjectPtr<UWidget> HostRing;
    UPROPERTY() TObjectPtr<UWidget> JoinRing;
    UPROPERTY() TObjectPtr<USizeBox> LobbyPage;
    // Full-screen picture behind the lobby page (LDUIBackgrounds), shown exactly while the lobby is; null when missing.
    UPROPERTY() TObjectPtr<UWidget> LobbyBackground;
    // Lobby (approved candidate C, the group photo): the stage the figures and their plates stand on, the room line beside
    // the title, the rule lines read from the content, the ready count, its label and what still blocks the start.
    UPROPERTY() TObjectPtr<UTextBlock> LobbyRoomLine;
    UPROPERTY() TObjectPtr<UVerticalBox> LobbyRules;
    UPROPERTY() TObjectPtr<UTextBlock> RoomCount;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyLeaveCaption;
    UPROPERTY() TObjectPtr<UTextBlock> LeaveTitle;
    UPROPERTY() TObjectPtr<UWidget> PauseColumn;
    bool bLobbyRulesBuilt = false;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyMeterFigure;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyMeterLabel;
    UPROPERTY() TObjectPtr<UWidget> AIRow;
    UPROPERTY() TObjectPtr<UWidget> PracticeRow;
    UPROPERTY() TObjectPtr<UWidget> BrawlRow;
    UPROPERTY() TObjectPtr<UTextBlock> BrawlState;
    // 淫人王: the painted layer (LDBrawlHud) and the next opponent's build shown in a pick window.
    UPROPERTY() TObjectPtr<UWidget> BrawlLayer;
    UPROPERTY() TObjectPtr<USizeBox> BrawlFoeBuild;
    uint32 BrawlFoeBuildKey=0;
    // The settle's skip (button and key) and whether this settle's skip was already sent.
    UPROPERTY() TObjectPtr<UWidget> BrawlSkipBox;
    UPROPERTY() TObjectPtr<ULDCommandButton> BrawlSkipButton;
    UPROPERTY() TObjectPtr<UTextBlock> BrawlSkipCaption;
    bool bBrawlSkipSent=false;
    bool bBrawlSkipKeyDown=false;
    // The ranks this round was paired by (LDBrawlHud::FInputs::PairedRanks).
    TArray<uint8> BrawlPairedRanks;
    void SkipBrawlSettle();
    LDBrawlHud::FModel BrawlModel;
    LDBrawlHud::FMoments BrawlMoments;
    // The duel this machine watches while its own is decided or waits, with moments of its own; the ring they belong to.
    LDBrawlHud::FModel BrawlWatched;
    LDBrawlHud::FMoments BrawlWatchedMoments;
    int32 BrawlWatchedRing=INDEX_NONE;
    bool bBrawlWatchKeyDown=false;
    // The placement round's duels as last seen (LDBrawlHud::FInputs::Placed).
    TArray<LDBrawlHud::FInputs::FPlaced> BrawlPlaced;
    bool bBrawlTableHeld=false;
    double BrawlProbeAskedAt=-10.;
    int64 BrawlPreviewStartMs=-1;
    FLDBrawlBoardView BrawlPreview;
    double BrawlSignOnAt=-1.;
    double BrawlEnterAt=-1.;
    // The results page opened (local seconds; negative: not yet); the build shown beside the champion.
    double BrawlResultsAt=-1.;
    // Since when the own opponent stands open (LDObservation::DuelOpen); negative: it does not.
    double BrawlOpenSince=-1.;
    // The pick page opens by itself once a round after the reveal and closes when nothing is left to pick or the window ends.
    int32 BrawlPickRound=INDEX_NONE;
    uint32 BrawlPickMatch=0;
    double BrawlPickEmptySince=-1.;
    void TickBrawlPick(const ALDPlayerController& PC,double Now);
    // A knockout's sting waits until the blow itself has been heard.
    TArray<TPair<double,ELDAudioCue>> BrawlLateCues;
    UPROPERTY() TObjectPtr<UWidget> ClassicRuleLine;
    UPROPERTY() TObjectPtr<UWidget> BrawlRuleLine;
    UPROPERTY() TObjectPtr<UTextBlock> PracticeState;
    // The line-up's places (RebuildRoster changes only the ones that changed) and the two 「+ AI」 places, right and left.
    TArray<FLDLobbyPlace> LobbySeats;
    FLDLobbyPlace LobbyGhosts[2];
    uint32 LobbySeatsGeneration = 0;
    void ResetLobbyStage();
    void AnimateLobby(double Now);
    // Stands in for the line-up until the roster of this room is here.
    UPROPERTY() TObjectPtr<UWidget> LobbySync;
    // The last counts shown (INDEX_NONE before the first) and when the ready count moved, everyone was ready, the start became
    // possible and the own ready button changed sides.
    int32 SeenGuestsReady = INDEX_NONE;
    bool bSeenAllReady = false;
    double MeterTickAt = -1.;
    double AllReadyAt = -1.;
    double CanStartAt = -1.;
    double ReadySwapAt = -1.;
    // This world was reached from the start page's own attempt: the arrival sounds once.
    bool bArrivedFromStart = false;
    UPROPERTY() TObjectPtr<UHorizontalBox> RoomAddressRow;
    UPROPERTY() TObjectPtr<UTextBlock> RoomAddressLabel;
    // The eye between the address and 复制: closed (slashed) shows the masked address, open shows the full IP:Port and the
    // room code (LDRoomAddress::Shown). Masked again whenever the room is left or its address changes.
    UPROPERTY() TObjectPtr<ULDCommandButton> ToggleShowAddressButton;
    bool bShowFullRoomAddress = false;
    UPROPERTY() TObjectPtr<ULDCommandButton> CopyAddressButton;
    UPROPERTY() TObjectPtr<UCanvasPanel> LobbyStage;
    UPROPERTY() TObjectPtr<ULDCommandButton> AIFewerButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> AIMoreButton;
    UPROPERTY() TObjectPtr<UTextBlock> AIFigure;
    UPROPERTY() TObjectPtr<ULDCommandButton> ReadyButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> StartMatchButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> PracticeSwitch;
    UPROPERTY() TObjectPtr<ULDCommandButton> BrawlSwitch;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyBlocker;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyFeedback;
    UPROPERTY() TObjectPtr<USizeBox> MenuPage;
    // Spec §6.5 连锁图鉴: the main menu's full page of the local codex over a shade (its list may scroll).
    UPROPERTY() TObjectPtr<UBorder> CodexPage;
    UPROPERTY() TObjectPtr<UTextBlock> CodexCount;
    UPROPERTY() TObjectPtr<UVerticalBox> CodexRows;
    UPROPERTY() TObjectPtr<ULDCommandButton> CodexBack;
    UPROPERTY() TObjectPtr<UWidget> CodexCard;
    TArray<FLDCodexFlip> CodexFlips;
    void TickCodexFlips(double Now);
    bool bCodexOpen = false;
    // 怎么玩: a small card at the right of the main menu, one of six at a time (its index, title and key lines), paged with
    // 上一张/下一张. It opens by itself the first time this computer shows the main menu (a local flag) and from its button
    // afterwards.
    UPROPERTY() TObjectPtr<USizeBox> HowToPage;
    UPROPERTY() TObjectPtr<UTextBlock> HowToTitle;
    UPROPERTY() TObjectPtr<UVerticalBox> HowToLines;
    UPROPERTY() TObjectPtr<UTextBlock> HowToCount;
    UPROPERTY() TObjectPtr<ULDCommandButton> HowToBack;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> LessonTabs;
    UPROPERTY() TObjectPtr<class UImage> LessonImage;
    UPROPERTY() TObjectPtr<UWidget> LessonPhoto;
    FLDTabGlide LessonGlide;
    UPROPERTY() TObjectPtr<ULDCommandButton> LessonNext;
    UPROPERTY() TObjectPtr<ULDCommandButton> LessonPrevious;
    bool bHowToOpen = false;
    int32 HowToIndex = 0;
    UPROPERTY() TObjectPtr<UTextBlock> MenuPause;
    // The in-match menu's plain rows (设置, 规则速查, 离开房间) and their captions, recoloured on hover, focus and open rules.
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> MenuRows;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> MenuRowLabels;
    // UI-01 (mock B3): the light shade over the world while the in-match menu card is open; the HUD draws above it.
    UPROPERTY() TObjectPtr<UWidget> MenuDim;
    // The in-match menu's rule reference (LDHUD::RulesPage): a second panel right of the menu, its tab rail and its lines.
    UPROPERTY() TObjectPtr<USizeBox> RulesPanel;
    UPROPERTY() TObjectPtr<UVerticalBox> RulesRows;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> RulesTabButtons;
    UPROPERTY() TObjectPtr<UDataTable> RulesStyles;
    // The smaller number styles of the 元素 and 元素反应 tables.
    UPROPERTY() TObjectPtr<UDataTable> RulesTableStyles;
    float RulesStylesScale = 0.f;
    int32 RulesTab = 0;
    FLDTabGlide RulesGlide;
    void ToggleRules();
    void ShowRulesTab(int32 Tab);
    // The 元素 tab as a table (one row per element, its numbers from content) and the 元素反应 tab as a grid (elements on both axes).
    void ShowElementsTable(const FLDDemoContentDefinitions& Content);
    void ShowReactionsGrid();
    // 进场片花 (APP_SPEC 7): the screen over a room-to-match start, a results-to-room return and the arrival in a room world.
    // It names the map, the head count and the format, every seat with its real state (connected, loading, ready) and one
    // rotating 怎么玩 line in the current keys; a stopped room says why in one sentence.
    UPROPERTY() TObjectPtr<UWidget> Bumper;
    UPROPERTY() TObjectPtr<UTextBlock> BumperHeadline;
    UPROPERTY() TObjectPtr<UTextBlock> BumperFormat;
    UPROPERTY() TObjectPtr<UHorizontalBox> BumperSeats;
    UPROPERTY() TObjectPtr<UTextBlock> BumperProblem;
    // A faulted room never moves on by itself: its one way out, under the sentence (the room's ordinary leave).
    UPROPERTY() TObjectPtr<ULDCommandButton> BumperLeave;
    // The picture and its words, and over them the slabs that bring it in and take it away (LDBumper::Wipe).
    UPROPERTY() TObjectPtr<UWidget> BumperPicture;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> BumperSeatStates;
    // Per seat tile: who it names and when its plate turns over into light (negative: still loading).
    TArray<FGuid> BumperSeatIds;
    TArray<double> BumperSeatLitAt;
    void PaintBumperWipe(const LDUIPaint::FContext& Paint) const;
    // When the lobby began to close under the bumper; negative when there was no lobby to close.
    double BumperWipeAt = -1.;
    bool bBumperLeaving = false;
    uint32 BumperSeatsKey = 0;
    double BumperShownAt = -1.;
    double BumperReleasedAt = -1.;
    // The match phase the bumper saw last tick (MAX_uint8 before any), so a start that skips Starting still raises it.
    uint8 BumperSeenPhase = MAX_uint8;
    // HUD motion batch 3: the seat plates' absolute boxes as the bumper was released (they fly into the HUD's seat strip once
    // the field shows), whether that entrance was played, and whether the picture's words came in.
    TArray<TPair<int32, FBox2D>> BumperPlatesFrom;
    bool bBumperEntered = false;
    bool bBumperWordsIn = false;
    UPROPERTY() TObjectPtr<UBorder> ConfirmLayer;
    // Indexed by ELDRootConfirm: each confirmation's dialog and its default focus (cancel when the answer ends something).
    UPROPERTY() TArray<TObjectPtr<UWidget>> ConfirmRows;
    UPROPERTY() TArray<TObjectPtr<UWidget>> ConfirmCancels;
    // The leave dialog: its line and its slab, red with 结束房间 for the Host (the room ends), orange with 离开 for a guest.
    UPROPERTY() TObjectPtr<UTextBlock> ConfirmLeaveBody;
    UPROPERTY() TObjectPtr<ULDCommandButton> ConfirmLeaveSlab;
    bool bLeaveDanger = false;
    // The Notice dialog's title and line.
    UPROPERTY() TObjectPtr<UTextBlock> NoticeTitle;
    UPROPERTY() TObjectPtr<UTextBlock> NoticeBody;
    UPROPERTY() TObjectPtr<ULDCommandButton> RetryConnection;
    // The Notice confirmation's sentence.
    FString ConfirmNotice;
    TWeakObjectPtr<ULDPanel> MainPanels[2];
    ELDRootConfirm Confirm = ELDRootConfirm::None;
    ELDFrontendAttempt AppliedAttempt = ELDFrontendAttempt::None;
    bool bMenuOpen = false;
    bool bInLobby = false;
    // This root turned the viewport's world rendering off (SyncWorldRendering) and owes the restore.
    bool bWorldRenderingOff = false;
    bool bInResults = false;
    bool bStartPage = false;
    bool bFrontendHidden = false;
    bool bSettingsWasOpen = false;
    bool bListenPortValid = false;
    bool bRosterBuilt = false;
    bool bSeenHost = false;
    uint32 SeenLobbyGeneration = 0;
    // The lobby the join, leave and ready sounds last compared with (RefreshLobby).
    uint32 SoundLobbyGeneration = 0;
    TArray<FGuid> SoundLobbyMembers;
    bool bSoundLobbyOwner = false;
    bool bSoundLobbyReady = false;
    uint64 SeenLobbyRoster = 0;
    uint64 SeenLobbyPublic = 0;
    FGuid SeenSelf;
    FGuid SeenLobbyResult;
    uint64 SeenLobbyResultSerial = 0;
    TSharedPtr<const FLDDemoContentSnapshot> ResultContent;
    bool bResultContentTried = false;
    float AppliedTextScale = 1;
    UFUNCTION() void Ready();
    UFUNCTION() void StartMatch();
    UFUNCTION() void Host();
    UFUNCTION() void Join();
    // 练功场: straight from the main menu into this computer's own practice field, no room page between.
    void EnterPracticeField();
    UFUNCTION() void Resume();
    UFUNCTION() void Leave();
    UFUNCTION() void Exit();
    UFUNCTION() void TextCommitted(const FText& Text, ETextCommit::Type Method);
    UFUNCTION() void AddressTextCommitted(const FText& Text, ETextCommit::Type Method);
    void CopyRoomAddress();
    void ShowLobbyLine(const FString& Line, bool bRefused);
    FString ResolveRoomEndpoint() const;
    FString CachedRoomEndpoint;
    uint32 CachedRoomGeneration = 0;
    int32 CachedRoomPort = -1;
    // The lobby's answer line: the last room command's answer or the copied address, since when, and whether it is a
    // refusal (orange, held longer); SeenLobbyIntent/Serial are the controller's last IntentFeedback it took.
    FString LobbyLine;
    double LobbyLineAt = -1.;
    bool bLobbyLineRefused = false;
    FString SeenLobbyIntent;
    uint32 SeenLobbyIntentSerial = 0;
    void CancelJoin();
    void BuildFrontend(ALDPlayerController& PC, UCanvasPanel& Canvas);
    void BuildWorld(UCanvasPanel& Canvas);
    void BuildConfirm(UCanvasPanel& Canvas, bool bFrontend);
    void TickFrontend(ALDPlayerController& PC);
    void TickWorld(ALDPlayerController& PC);
    void RefreshLobby(const ALDPlayerController& PC, const ALDGameState& Public);
    void RebuildRoster(const ALDGameState& Public,const FGuid& Self,bool bHost);
    const FLDDemoContentDefinitions* ResultDefinitions();
    void BuildBumper(UCanvasPanel& Canvas);
    void RefreshBumper(const ALDPlayerController& PC, const ALDGameState* Public, const FLDPublicMatchView* Match);
    void BuildLobbyRules();
    LDTerms::FHowToKeys HowToKeys() const;
    // The Back key as bound (the keycaps' "Esc").
    FString BackKey() const;
    // A design-pixel size (1080p reference) as a font size under the current text scale.
    int32 DesignPx(float Size) const;
    UTextBlock* DesignText(const FString& Value, float Size, const FLinearColor& Ink, LDUIFonts::ERole Role);
    void SetFrontendPage(bool bStart);
    void ShowStartPage(bool bShow);
    bool CloseStartPage();
    void OpenCodex();
    bool CloseCodex();
    void OpenHowTo();
    bool CloseHowTo();
    void ShowHowTo(int32 Index);
    void UpdateStartControls();
    void RestoreFrontendPage(ALDPlayerController& PC);
    void OpenMenu();
    void CloseMenu();
    // The menu card drops in from above and leaves the same way, the rule reference with it when it closes.
    void PresentMenu(bool bShown);
    void PlaceMenu();
    void OpenConfirm(ELDRootConfirm Kind);
    void CloseConfirm();
    bool CloseMainPanelsExcept(ELDUIMainPanel Keep);
    bool ApplyPlayerName(ALDPlayerController& PC, FString& Name);
    bool TravelInFlight() const;
    ULDPanel* OpenMainPanel() const;
    UUserWidget* TextEditingOwner() const;
    bool EndTextEditing();
    ULDStartPageDraft* StartDraft() const;
    int32 Scaled(int32 Size) const;
    void ApplyTextScale(float Scale);
    UTextBlock* Label(const FString& Value, int32 Size, const FLinearColor& Color = FLinearColor(.9f, .94f, .96f));
    ULDCommandButton* MakeButton(const FString& Text, FName Name, TFunction<void()> Action, int32 Size = 18);
    // The popup kit's input field (LDPopup::Field colours, 52 px).
    UWidget* MakeTextBox(const FString& Hint, FName Name, TObjectPtr<UEditableTextBox>& Box);
    // A picture filling the whole viewport (cropped, never stretched) under every page of this root; null with
    // LD_UI_BACKGROUND_MISSING when the texture is not there.
    UWidget* AddBackground(UCanvasPanel& Canvas, const TCHAR* AssetPath);
};
