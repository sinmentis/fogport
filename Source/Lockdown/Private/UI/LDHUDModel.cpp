#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "Core/LDLog.h"
#include "UI/LDTerms.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIInks.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDCastLook.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDDemoCardText.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDSkillGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentMath.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDMomentum.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDDamageRecap.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDEffectOps.h"
#include "Combat/LDChainRules.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatKeywords.h"
#include "Combat/LDMilestones.h"
#include "Combat/LDGroundLanding.h"
#include "Region/LDMapRegistry.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Internationalization/Regex.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"

bool LDHUD::FReadModelKey::SameInputs(const FReadModelKey& Other) const
{
    return Views==Other.Views&&Local==Other.Local&&CombatReceipts==Other.CombatReceipts&&Feedback==Other.Feedback
        &&Frame==Other.Frame&&Interaction==Other.Interaction&&Pointer==Other.Pointer&&Viewport==Other.Viewport
        &&TextScale==Other.TextScale&&Flags==Other.Flags;
}
int64 LDHUD::ReadModelClock(double RealSeconds,bool bTimed)
{
    return bTimed?int64(FMath::FloorToDouble(RealSeconds*ReadModelClockHz)):int64(-1);
}
LDHUD::FMenuCover LDHUD::MenuCover(bool bSettingsOpen,bool bMenuOpen,bool bBumperShown)
{
    FMenuCover Cover;
    Cover.bPlayHud=!bBumperShown;
    Cover.bWorldLabels=!bBumperShown;
    Cover.bCentreLayers=!bSettingsOpen&&!bMenuOpen&&!bBumperShown;
    Cover.bResult=!bSettingsOpen&&!bMenuOpen;
    return Cover;
}
bool LDHUD::ReadModelRingMoves(int64 StartedAtMs,int64 EndsAtMs)
{
    return EndsAtMs>StartedAtMs&&EndsAtMs-StartedAtMs<ReadModelSmoothRingMs;
}
bool LDHUD::SameProgression(const FLDProgressionView& A,const FLDProgressionView& B)
{
    return FLDProgressionView::StaticStruct()->CompareScriptStruct(&A,&B,PPF_None);
}
bool LDHUD::SameAttributes(const TArray<FLDCombatAttributeRowView>& A,const TArray<FLDCombatAttributeRowView>& B)
{
    if(A.Num()!=B.Num()){return false;}
    const UScriptStruct* Row=FLDCombatAttributeRowView::StaticStruct();
    for(int32 Index=0;Index<A.Num();++Index){if(!Row->CompareScriptStruct(&A[Index],&B[Index],PPF_None)){return false;}}
    return true;
}
bool LDHUD::FReadModelGate::ShouldRebuild(const FReadModelKey& Key) const
{
    return !bHas||bLive||bSettle||Key.Clock!=Last.Clock||!Key.SameInputs(Last);
}
bool LDHUD::FReadModelGate::OnlyLive(const FReadModelKey& Key) const
{
    return bHas&&bLive&&!bSettle&&Key.Clock==Last.Clock&&Key.SameInputs(Last);
}
void LDHUD::FReadModelGate::Rebuilt(const FReadModelKey& Key,bool bBuiltLive)
{
    // A clock tick alone moves no layout; any other change is built once more after Slate laid out this build.
    bSettle=!bHas||!Key.SameInputs(Last);
    Last=Key;bHas=true;bLive=bBuiltLive;
}

bool LDHUD::FFrameDiagnostics::AddFrame(double Seconds)
{
    if (!FMath::IsFinite(Seconds) || Seconds<=0) { return false; }
    Elapsed+=Seconds;
    Peak=FMath::Max(Peak,Seconds);
    ++Count;
    if (HitchSeconds>0 && Seconds>=HitchSeconds) { ++HitchCount; }
    if (Elapsed<WindowSeconds) { return false; }
    FPS=Count/Elapsed;
    FrameMs=1000*Elapsed/Count;
    PeakMs=1000*Peak;
    Frames=Count;
    Hitches=HitchCount;
    Elapsed=Peak=0;
    Count=HitchCount=0;
    return true;
}
namespace
{
// A missing display text is a content error; report each id once instead of every frame.
void HudReportMissingText(const FString& Id)
{
    static TSet<FString> Reported;
    bool bAlready=false;Reported.Add(Id,&bAlready);
    if(!bAlready){UE_LOG(LogLDUI,Error,TEXT("LD_HUD_DISPLAY_TEXT_MISSING %s: the approved DemoContent display text is not registered; showing the stable id."),*Id);}
}
int64 HudWholePoints(int64 P2,bool bRoundUp)
{
    return bRoundUp&&P2>0?(P2+99)/100:P2>=0?P2/100:-((-P2)/100);
}
}

FString LDHUD::RegenText(const FLDOwnerState& Own,const FLDCombatOwnerView* Combat,bool bHealth)
{
    if(!Combat||Own.Match==0||Own.Life==0||Own.LifePhase!=ELDLifePhase::Alive
        ||Combat->Generation!=Own.Match||Combat->Life!=Own.Life||!Combat->bHasBody||Combat->HPP2<=0
        ||!bHealth||Combat->MaxHPP2<=0){return FString();}
    // Momentum has no steady rate (combat gain, idle drift and hit income): only health shows one.
    const double Rate=Combat->HPRegenPerSec;
    return FMath::IsFinite(Rate)&&Rate>=0?FString::Printf(TEXT("+%.1f/秒"),Rate):FString();
}

bool LDHUD::ContentText(const FLDDemoContentDefinitions* Content,const FString& ContentId,bool bDescription,FString& Out)
{
    Out=ContentId;
    if(!Content||ContentId.IsEmpty()){return false;}
    const FLDDemoDisplayDefinition* Display=Content->FindDisplay(ContentId);
    if(!Display||Display->Namespace.IsEmpty()){HudReportMissingText(ContentId);return false;}
    const FString& Key=bDescription?Display->DescriptionKey:Display->NameKey;
    const FStringTableConstPtr Table=FStringTableRegistry::Get().FindStringTable(FName(*Display->Namespace));
    FString Text;
    if(Key.IsEmpty()||!Table.IsValid()||!Table->GetSourceString(FTextKey(Key),Text)||Text.IsEmpty()){HudReportMissingText(ContentId);return false;}
    // A description that lists several variants (one clause per host kind) reads as one clause per line. A final mod's one
    // rule sentence stays whole.
    if(bDescription&&!ContentId.StartsWith(TEXT("final_")))
    {
        int32 Clauses=0;for(const TCHAR C:Text){Clauses+=C==TEXT('；');}
        if(Clauses>=2){Text.ReplaceInline(TEXT("；"),TEXT("；\n"));}
    }
    Out=Text;
    return true;
}
FString LDHUD::ContentName(const FLDDemoContentDefinitions* Content,const FString& ContentId)
{
    FString Name;ContentText(Content,ContentId,false,Name);return Name;
}
FString LDHUD::ContentIconId(const FLDDemoContentDefinitions* Content,const FString& ContentId)
{
    const FLDDemoDisplayDefinition* Display=Content&&!ContentId.IsEmpty()
        ?Content->FindDisplay(ContentId):nullptr;
    // The character and the creatures have a display row for their name but no icon picture (#85): a creature's attack in
    // a recap shows its name's glyph instead of asking for a texture that was never made.
    if(!Display||ContentId==Content->Character.Id
        ||Content->Monsters.ContainsByPredicate([&ContentId](const FLDDemoMonsterDefinition& M){return M.Id==ContentId;}))
    {return FString();}
    return Display->IconId;
}
FString LDHUD::StatusName(const FLDDemoContentDefinitions* Content,uint8 StatusId)
{
    const TCHAR* Id=LDLog::StatusId(StatusId);
    return Id?ContentName(Content,Id):FString::Printf(TEXT("未知状态 #%d"),StatusId);
}
FString LDHUD::StatusIconId(const FLDDemoContentDefinitions* Content,uint8 StatusId)
{
    const TCHAR* Id=LDLog::StatusId(StatusId);
    return Id?ContentIconId(Content,Id):FString();
}
bool LDHUD::StatusIsHardControl(uint8 StatusId)
{
    switch(ELDDemoStatusId(StatusId))
    {
    case ELDDemoStatusId::Stun: case ELDDemoStatusId::Root: case ELDDemoStatusId::Silence: case ELDDemoStatusId::Disarm:
    case ELDDemoStatusId::Knockback: case ELDDemoStatusId::Taunt: return true;
    default: return false;
    }
}
FString LDHUD::CreatureName(const FLDDemoContentDefinitions* Content,uint8 CreatureId)
{
    if(Content){if(const auto* Monster=Content->Monsters.FindByPredicate([CreatureId](const FLDDemoMonsterDefinition& M){return M.NativeId==CreatureId;})){return ContentName(Content,Monster->Id);}}
    return FString::Printf(TEXT("未知野怪 #%d"),CreatureId);
}
FString LDHUD::AbilityName(const FLDDemoContentDefinitions* Content,uint8 AbilityId)
{
    if(Content){if(const auto* Ability=Content->Abilities.FindByPredicate([AbilityId](const FLDDemoAbilityDefinition& A){return A.NativeId==AbilityId;}))
    {return CraftedName(*Content,*Ability,{});}}
    return FString::Printf(TEXT("未知技能 #%d"),AbilityId);
}
FString LDHUD::RosterName(const FLDLobbyView& Lobby,const FGuid& ContenderId)
{
    const FLDLobbyMember* Member=ContenderId.IsValid()?Lobby.Members.FindByPredicate([&ContenderId](const FLDLobbyMember& M){return M.ContenderId==ContenderId;}):nullptr;
    if(!Member||Member->Name.IsEmpty()){return FString();}
    int32 Matches=0,Ordinal=0;
    for(const FLDLobbyMember& Candidate:Lobby.Members)
    {
        if(Candidate.Name!=Member->Name){continue;}
        ++Matches;
        if(&Candidate==Member){Ordinal=Matches;}
    }
    return Matches>1?FString::Printf(TEXT("%s %d"),*Member->Name,Ordinal):Member->Name;
}
FString LDHUD::ObservedContenderName(const FLDLobbyView& Lobby,const FGuid& ContenderId)
{
    return RosterName(Lobby,ContenderId);
}
FLinearColor LDHUD::PaletteColor(uint8 Presentation)
{
    return ULDHumanoidVisualComponent::ContenderTint(Presentation);
}

LDHUD::FResourceView LDHUD::Resource(const FString& Label,double Current,double Max,bool bRoundUp)
{
    FResourceView View;
    if(!FMath::IsFinite(Current)||!FMath::IsFinite(Max)||Max<=0||Current<0)
    {View.Text=Label+TEXT(" 同步中");return View;}
    const double Shown=bRoundUp?FMath::CeilToDouble(Current):FMath::FloorToDouble(Current);
    const double ShownMax=bRoundUp?FMath::CeilToDouble(Max):FMath::FloorToDouble(Max);
    View.bKnown=true;View.Fraction=float(FMath::Clamp(Current/Max,0.,1.));
    View.Text=FString::Printf(TEXT("%s %.0f/%.0f"),*Label,Shown,ShownMax);
    View.Now=FString::Printf(TEXT("%.0f"),Shown);View.Max=FString::Printf(TEXT("%.0f"),ShownMax);
    return View;
}
LDHUD::FResourceView LDHUD::ResourceP2(const FString& Label,int64 CurrentP2,int64 MaxP2,bool bRoundUp)
{
    FResourceView View;
    if(MaxP2<=0||CurrentP2<0){View.Text=Label+TEXT(" 同步中");return View;}
    View.bKnown=true;View.Fraction=float(FMath::Clamp(double(CurrentP2)/double(MaxP2),0.,1.));
    View.Text=FString::Printf(TEXT("%s %lld/%lld"),*Label,HudWholePoints(CurrentP2,bRoundUp),HudWholePoints(MaxP2,bRoundUp));
    View.Now=FString::Printf(TEXT("%lld"),HudWholePoints(CurrentP2,bRoundUp));View.Max=FString::Printf(TEXT("%lld"),HudWholePoints(MaxP2,bRoundUp));
    return View;
}
LDHUD::FLevelView LDHUD::Level(int32 InLevel,int32 MaxLevel,int64 CumulativeXp,int64 LevelThresholdXp,bool bHasNext,int64 NextThresholdXp,
    int64 MaxLevelPointsXp,int32 MaxLevelPoints,int64 MaxLevelPointsXpStep)
{
    FLevelView View;
    if(InLevel<1||MaxLevel<1||InLevel>MaxLevel||CumulativeXp<LevelThresholdXp)
    {View.Level=TEXT("等级 —");View.Experience=FString(LDTerms::Experience)+TEXT("数据异常");return View;}
    View.Level=FString::Printf(TEXT("等级 %d"),InLevel);
    if(!bHasNext||InLevel==MaxLevel)
    {
        View.bMax=true;
        if(MaxLevelPointsXp>0&&MaxLevelPoints>0)
        {
            // XP past the top threshold keeps paying points: show the way to the next grant of the overflow ladder.
            const int64 Overflow=CumulativeXp-LevelThresholdXp;
            const int64 Step=FMath::Max<int64>(0,MaxLevelPointsXpStep);
            const int64 Paid=LDProgression::OverflowGrants(MaxLevelPointsXp,Step,Overflow);
            const int64 Start=LDProgression::OverflowStepStartXP(MaxLevelPointsXp,Step,Paid);
            const int64 Need=MaxLevelPointsXp+Paid*Step;
            const int64 Progress=FMath::Clamp<int64>(Overflow-Start,0,Need);
            View.Fraction=float(double(Progress)/double(FMath::Max<int64>(1,Need)));
            View.Experience=FString::Printf(TEXT("%s %lld/%lld → +%d 属性点"),LDTerms::Experience,Progress,Need,MaxLevelPoints);
            return View;
        }
        View.Fraction=1.f;View.Experience=FString(LDTerms::Experience)+TEXT(" MAX");return View;
    }
    const int64 Span=NextThresholdXp-LevelThresholdXp;
    if(Span<=0){View.Experience=FString(LDTerms::Experience)+TEXT("数据异常");return View;}
    const int64 Progress=FMath::Clamp<int64>(CumulativeXp-LevelThresholdXp,0,Span);
    View.Fraction=float(double(Progress)/double(Span));
    View.Experience=FString::Printf(TEXT("%s %lld/%lld"),LDTerms::Experience,Progress,Span);
    return View;
}
TArray<int32> LDHUD::StandingPlaces(const TArray<FStandingKey>& Sorted)
{
    TArray<int32> Places;Places.Reserve(Sorted.Num());
    for(int32 Index=0;Index<Sorted.Num();++Index)
    {
        const FStandingKey& Key=Sorted[Index];
        const bool bTie=Index>0&&!Key.bWinner&&!Sorted[Index-1].bWinner&&Key.Score==Sorted[Index-1].Score&&Key.Sprays==Sorted[Index-1].Sprays;
        Places.Add(bTie?Places.Last():Index+1);
    }
    return Places;
}
bool LDHUD::StandsBefore(const FStandingKey& L,const FStandingKey& R)
{
    if(L.bWinner!=R.bWinner){return L.bWinner;}
    if(L.Score!=R.Score){return L.Score>R.Score;}
    if(L.Sprays!=R.Sprays){return L.Sprays>R.Sprays;}
    if(L.Damage!=R.Damage){return L.Damage>R.Damage;}
    return L.Seat<R.Seat;
}
int32 LDHUD::CampStageOf(const FLDDemoContentDefinitions* Content,const FLDDemoMonsterDefinition& Base,ELDCampAffix Affix,bool bPeddler,
    int64 ObservedMaxHPP2)
{
    if(!Content||ObservedMaxHPP2<=0){return INDEX_NONE;}
    // World labels ask every paint: remember each answer for this content (game-thread UI only).
    using FKey=TTuple<const FLDDemoContentDefinitions*,int32,uint8,bool,int64>;
    static TMap<FKey,int32> Known;
    const FKey Key(Content,int32(Base.NativeId),uint8(Affix),bPeddler,ObservedMaxHPP2);
    if(const int32* Hit=Known.Find(Key)){return *Hit;}
    if(Known.Num()>4096){Known.Reset();}
    const FLDDemoContentParameters& P=Content->Parameters;
    FString Error;
    int32 Found=INDEX_NONE;
    for(int32 Stage=0;Stage<=int32(FMath::Clamp<int64>(P.CampGrowthMaxStage,0,32));++Stage)
    {
        FLDDemoMonsterDefinition Grown;
        if(!LDCampGrowth::ScaleBody(P,Base,uint8(Stage),Grown,Error)||!LDCampGrowth::ApplySpawnTerms(P,Affix,bPeddler,Grown,Error)){break;}
        if(Grown.HPP2==ObservedMaxHPP2){Found=Stage;break;}
    }
    Known.Add(Key,Found);
    return Found;
}
int32 LDHUD::StandingCampStage(const FLDDemoContentParameters* Parameters,const FLDTimelineView& Timeline)
{
    if(!Parameters||Timeline.Stage!=ELDMatchStage::Field||Timeline.FieldSegment>=FLDTimelineParameters::TimedSegments){return INDEX_NONE;}
    return int32(LDCampGrowth::SegmentStage(*Parameters,Timeline.FieldSegment));
}
LDHUD::FCommissionStrip LDHUD::CommissionStrip(const FLDCommissionView& Own,int64 LeftMs)
{
    FCommissionStrip Out;
    if(!Own.IsOpen()){return Out;}
    bool bElite=false,bEliteVoid=false,bMid=false;int32 MidCount=0,MidVoid=0;
    for(const FLDCommissionCampView& Camp:Own.Camps)
    {
        if(Camp.bElite){bElite=true;bEliteVoid|=Camp.bVoid;}
        else{bMid=true;++MidCount;MidVoid+=Camp.bVoid?1:0;}
    }
    // Phase 2D 先清先结: any one live High camp still completes it.
    const bool bMidVoid=bMid&&MidVoid==MidCount;
    const int32 MidLive=MidCount-MidVoid;
    const int64 Seconds=FMath::Max<int64>(0,(LeftMs+999)/1000);
    Out.Clock=FString::Printf(TEXT("%lld:%02lld"),Seconds/60,Seconds%60);
    TArray<FString> Routes,Rewards;
    if(bElite)
    {
        Routes.Add(bEliteVoid?FString::Printf(TEXT("%s 作废"),LDTerms::CampElite):FString::Printf(TEXT("%s 0/1"),LDTerms::CampElite));
        Rewards.Add(bEliteVoid?FString::Printf(TEXT("%s 已作废"),LDTerms::CampElite)
            :FString::Printf(TEXT("%s 0/1 → +%lld %s"),LDTerms::CampElite,Own.EliteRewardXP,LDTerms::Experience));
    }
    if(bMid)
    {
        Routes.Add(bMidVoid?FString::Printf(TEXT("%s 作废"),LDTerms::CampHigh):FString::Printf(TEXT("%s 任 %d 选 1"),LDTerms::CampHigh,MidLive));
        Rewards.Add(bMidVoid?FString::Printf(TEXT("%s 已作废"),LDTerms::CampHigh)
            :FString::Printf(TEXT("%s 任 1 座 → +%lld %s"),LDTerms::CampHigh,Own.MidRewardXP,LDTerms::Experience));
    }
    Out.Progress=FString::Join(Routes,TEXT(" · "));
    // Whichever live camp is cleared first ends it.
    const int32 Live=(bElite&&!bEliteVoid?1:0)+(bMid&&!bMidVoid?1:0);
    Out.Tip=FString(LDTerms::CommissionTitle)+(Live>1?TEXT("（先清先结）"):TEXT(""))+TEXT("\n")+FString::Join(Rewards,TEXT("\n"));
    return Out;
}

FString LDHUD::TenthsUp(int64 RemainingMs)
{
    const int64 Tenths=RemainingMs>0?(RemainingMs+99)/100:0;
    return FString::Printf(TEXT("%lld.%lld 秒"),Tenths/10,Tenths%10);
}
FString LDHUD::CooldownText(int64 RemainingMs)
{
    if(RemainingMs<=0){return FString();}
    // A remainder that rounds up to 10.0 already reads in whole seconds.
    const int64 Tenths=(RemainingMs+99)/100;
    return Tenths>=100?FString::Printf(TEXT("%lld"),(RemainingMs+999)/1000):FString::Printf(TEXT("%lld.%lld"),Tenths/10,Tenths%10);
}
FString LDHUD::LifeStatus(const FLDOwnerState& Own,bool bClock,int64 NowMs)
{
    switch(Own.LifePhase)
    {
    case ELDLifePhase::Alive:
        if(Own.ProtectedUntilMs<=0){return TEXT("存活");}
        if(!bClock){return FString(LDTerms::RespawnProtection)+TEXT(" · 时间同步中");}
        return Own.ProtectedUntilMs>NowMs?FString(LDTerms::RespawnProtection)+TEXT(" ")+TenthsUp(Own.ProtectedUntilMs-NowMs)+TEXT(" · ")+LDTerms::ProtectionRule:FString(TEXT("存活"));
    case ELDLifePhase::Dead:
        if(Own.RespawnAtMs<=0){return LDTerms::Dead;}
        if(!bClock){return FString(LDTerms::Dead)+TEXT(" · ")+LDTerms::RespawnWait+TEXT("（时间同步中）");}
        return FString(LDTerms::Dead)+TEXT(" · ")+LDTerms::RespawnWait+TEXT(" ")+TenthsUp(Own.RespawnAtMs-NowMs);
    case ELDLifePhase::Unspawned: return TEXT("等待出生");
    case ELDLifePhase::Left: return TEXT("已离开本局");
    default: return TEXT("生命状态未知");
    }
}
LDHUD::FDeathView LDHUD::Death(const FLDOwnerState& Own,bool bClock,int64 NowMs,bool bFinalEliminated,const FLDCombatOwnerView* Combat)
{
    FDeathView View;
    if(Own.LifePhase!=ELDLifePhase::Dead){return View;}
    View.bVisible=true;View.Title=LDTerms::DeathTitle;
    if(bFinalEliminated)
    {
        View.Countdown=TEXT("终局出局 · 本局不再回场");
        return View;
    }
    const FString Wait(LDTerms::RespawnWait);
    View.Countdown=Own.RespawnAtMs<=0?Wait+TEXT(" · 等待复活时间"):!bClock?Wait+TEXT(" · 时间同步中")
        :LDTerms::RespawnIn((FMath::Max<int64>(0,Own.RespawnAtMs-NowMs)+999)/1000);
    View.bWaiting=Own.RespawnAtMs>0;
    if(View.bWaiting&&bClock)
    {
        const int64 Remaining=FMath::Max<int64>(0,Own.RespawnAtMs-NowMs);
        View.Clock=Clock(Remaining);
        View.Seconds=FString::Printf(TEXT("%lld"),(Remaining+999)/1000);
        if(Combat&&Own.Match!=0&&Own.Life!=0&&Combat->Generation==Own.Match&&Combat->Life==Own.Life&&!Combat->bHasBody
            &&Combat->RespawnDurationMs>0&&Combat->RespawnDurationMs<=Own.RespawnAtMs)
        {
            View.bProgressKnown=true;
            View.Progress=float(FMath::Clamp(double(Remaining)/double(Combat->RespawnDurationMs),0.,1.));
        }
    }
    return View;
}
FString LDHUD::PhaseLine(ELDMatchPhase Phase)
{
    switch(Phase)
    {
    case ELDMatchPhase::Lobby: return TEXT("房间等待中");
    case ELDMatchPhase::Starting: return TEXT("对局即将开始");
    case ELDMatchPhase::Rest: return LDTerms::RestPhase;
    case ELDMatchPhase::Development: return LDTerms::Development;
    case ELDMatchPhase::CaptureOpen: return LDTerms::CaptureOpened;
    case ELDMatchPhase::Results: return TEXT("对局结束");
    case ELDMatchPhase::Resetting: return TEXT("正在返回房间");
    case ELDMatchPhase::Closing: return TEXT("房间正在关闭");
    case ELDMatchPhase::Faulted: return TEXT("对局故障：权威服务已中止");
    default: return TEXT("对局阶段未知");
    }
}
FString LDHUD::Clock(int64 RemainingMs)
{
    const int64 Seconds=RemainingMs>0?(RemainingMs+999)/1000:0;
    return FString::Printf(TEXT("%lld:%02lld"),Seconds/60,Seconds%60);
}
FString LDHUD::MatchTimer(const FLDPublicMatchView& Public,bool bClock,int64 NowMs)
{
    if(!bClock||Public.StartedAtMs<=0){return FString();}
    const int64 Seconds=NowMs>Public.StartedAtMs?(NowMs-Public.StartedAtMs)/1000:0;
    return FString::Printf(TEXT("%lld:%02lld"),Seconds/60,Seconds%60);
}
FString LDHUD::RestReturnCountdown(const FLDPublicMatchView& Public,bool bClock,int64 NowMs)
{
    const FLDTimelineView& Timeline=Public.Timeline;
    if(Timeline.bCountdownPaused){NowMs=FMath::Min(NowMs,Timeline.CountdownPausedAtMs);}
    if(!bClock||Public.Generation==0||Timeline.Generation!=Public.Generation){return FString();}
    if(Public.Phase==ELDMatchPhase::Rest&&Timeline.Stage==ELDMatchStage::Rest&&Timeline.Step==ELDRestStep::Return)
    {
        // The authority's field boundary may land a frame after the local clock reaches it: hold "1" until it does.
        const int64 Seconds=NowMs<Timeline.StepEndsAtMs?(Timeline.StepEndsAtMs-NowMs+999)/1000:1;
        return FString::Printf(TEXT("%lld"),Seconds);
    }
    const bool bField=(Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen)
        &&(Timeline.Stage==ELDMatchStage::Field||Timeline.Stage==ELDMatchStage::FinalField);
    if(bField&&NowMs>=Timeline.FieldStartedAtMs&&NowMs-Timeline.FieldStartedAtMs<CountdownGoShowMs){return LDTerms::CountdownGo;}
    return FString();
}
FString LDHUD::RestStepText(ELDRestStep Step)
{
    switch(Step)
    {
    case ELDRestStep::Build: return LDTerms::RestBuild;
    case ELDRestStep::Return: return LDTerms::RestReturn;
    default: return FString();
    }
}
LDHUD::FTimelineView LDHUD::TimelineBanner(const FLDPublicMatchView& Public,const FGuid& Self,bool bClock,int64 NowMs)
{
    FTimelineView View;
    const FLDTimelineView& Timeline=Public.Timeline;
    if(Timeline.bCountdownPaused){NowMs=FMath::Min(NowMs,Timeline.CountdownPausedAtMs);}
    if(Public.Generation==0||Timeline.Generation!=Public.Generation){return View;}
    // Whole seconds rounded up, so a running step never reads 0 while it lasts.
    const auto Seconds=[](int64 Ms){return Ms>0?(Ms+999)/1000:int64(0);};
    switch(Timeline.Stage)
    {
    case ELDMatchStage::Field:
    {
        if(Timeline.FieldEndT<0)
        {
            View.Headline=LDTerms::VFXTestField;
            return View;
        }
        const FString Left=bClock?Clock(Timeline.FieldEndT-LDMatchTimeline::FieldNowFromView(Timeline,NowMs)):FString(TEXT("同步中"));
        View.Headline=LDTerms::FieldSegmentLine(int32(Timeline.FieldSegment)+1,int32(FLDTimelineParameters::TimedSegments),Left);
        if(Timeline.bCountdownPaused){View.Headline+=TEXT(" · 计时已暂停");}
        return View;
    }
    case ELDMatchStage::FinalField:
        if(!Public.Showdown.bStarted){View.Headline=LDTerms::FinalField;return View;}
        View.Headline=FString(TEXT("抢地盘 · "))+(bClock?Clock(Public.Showdown.EndsAtMs-NowMs):FString(TEXT("时间同步中")));
        if(Timeline.bCountdownPaused){View.Headline+=TEXT(" · 计时已暂停");}
        return View;
    case ELDMatchStage::Rest:
        break;
    default:
        return View;
    }
    View.Headline=LDTerms::RestLabel(Timeline.RestIndex)+TEXT(" · ")+RestStepText(Timeline.Step)+TEXT(" · ")
        +(!bClock?FString(TEXT("时间同步中"))
        :FString::Printf(TEXT("剩 %lld 秒"),Seconds(Timeline.StepEndsAtMs-NowMs)));
    if(Timeline.RestIndex==FLDTimelineParameters::TimedSegments)
    {
        View.Headline=FString(TEXT("最终休息 · "))+RestStepText(Timeline.Step)+TEXT(" · ")
            +(bClock?Clock(Timeline.StepEndsAtMs-NowMs):FString(TEXT("时间同步中")));
        return View;
    }
    if(Timeline.bCountdownPaused){View.Headline+=TEXT(" · 计时已暂停");}
    return View;
}
bool LDHUD::TimelineDetailVisible(const FLDPublicMatchView& Public,const FTimelineView& Timeline,bool bChoicesRestOpen)
{
    const bool bFieldPhase=Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen;
    const bool bShowdown=bFieldPhase&&Public.Showdown.bStarted&&Public.Timeline.Stage==ELDMatchStage::FinalField;
    const bool bRestPlanning=Public.Phase==ELDMatchPhase::Rest&&Public.Timeline.Step==ELDRestStep::Build;
    return (!bFieldPhase||bShowdown)&&!bChoicesRestOpen&&!Timeline.Detail.IsEmpty()
        &&(Public.Phase!=ELDMatchPhase::Rest||bRestPlanning);
}
FString LDHUD::RestReadyText(ELDRestReadyResult Result)
{
    switch(Result)
    {
    case ELDRestReadyResult::Accepted:
    case ELDRestReadyResult::Withdrawn: return FString();
    case ELDRestReadyResult::NotContender: return TEXT("准备失败：你不是本局参赛者。");
    case ELDRestReadyResult::StaleMatch: return TEXT("准备失败：对局已变化，请等待同步。");
    case ELDRestReadyResult::StaleWindow: return TEXT("准备失败：本次配装窗口已结束。");
    case ELDRestReadyResult::NotOpen: return TEXT("准备失败：当前不能提交准备。");
    default: return TEXT("准备失败：服务器没有返回有效结果。");
    }
}
LDHUD::FCircleView LDHUD::Circle(const FLDPublicMatchView& Public,bool bClock,int64 NowMs)
{
    FCircleView View;
    // #198: the opening is scheduled only when the final field begins (OpenAtMs is unscheduled until then).
    if(Public.Phase==ELDMatchPhase::Development&&Public.Showdown.bStarted)
    {View.Line=FString(TEXT("地盘解锁 · "))+(!bClock?FString(TEXT("同步中")):TenthsUp(Public.OpenAtMs-NowMs));}
    else{View.Line=PhaseLine(Public.Phase);}
    View.Head=View.Line;
    return View;
}
FLinearColor LDHUD::MarkerColor()
{
    return LDInk::MapViolet;
}
FLinearColor LDHUD::CommissionColor()
{
    return LDInk::MapTeal;
}
FString LDHUD::BossDownLine(const FLDBossView& Boss,const FGuid& Self,const FString& KillerName,const FString& BossName,
    const FLDDemoContentDefinitions* Content)
{
    const FString Name=BossName.IsEmpty()?FString(LDTerms::Boss):BossName;
    if(Self.IsValid()&&Boss.KilledBy==Self)
    {
        // The last hit's ordinary kill XP is the Boss row's; the stat bonus is REWARD.BossStatPoints.
        const FLDDemoMonsterDefinition* Row=Content?Content->Monsters.FindByPredicate([Content](const FLDDemoMonsterDefinition& Each)
            {return Each.Tier==ELDDemoCampTier::Boss&&Each.Id==Content->Boss.Id;}):nullptr;
        return LDTerms::BossDownSelf(Name,Row?Row->RewardXP:0,Content?Content->Parameters.BossStatPoints:0);
    }
    if(!Boss.KilledBy.IsValid()){return LDTerms::BossDown(Name);}
    return LDTerms::BossDownBy(KillerName.IsEmpty()?FString(TEXT("未列名参赛者")):KillerName,Name);
}
void LDHUD::FEventFeed::Observe(const FEventFeedInput& In)
{
    const double Now=In.LocalSeconds;
    const uint32 Match=In.Public?In.Public->Generation:0;
    // A new match (or none) starts an empty feed whose first observation only records the state.
    if(Match!=Generation){Generation=Match;bPrimed=false;KillSerial=0;Shown.Reset();EmblemHistory.Reset();}
    Prompts.Reset();
    auto Add=[this,Now](const FString& Text,bool bSelf,uint64 ClaimSerial=0,ELDFieldMarkerKind MarkerKind=ELDFieldMarkerKind::None,uint8 MarkerSegment=0)
    {
        if(Text.IsEmpty()){return;}
        FEventLine& Line=Shown.AddDefaulted_GetRef();Line.Text=Text;Line.bSelf=bSelf;Line.At=Now;Line.AirdropClaimSerial=ClaimSerial;
        Line.Serial=++LineSerial;
        Line.MarkerKind=MarkerKind;Line.MarkerSegment=MarkerSegment;
    };
    // A public contest event: the line is told as usual, then marked for the live feed and the callout with its sites.
    auto TellEvent=[&](const FString& Text,bool bSelf,EPublicEvent Kind,const FString& Title,TArray<FVector> Sites)
    {
        const int32 Before=Shown.Num();
        Add(Text,bSelf);
        if(Shown.Num()==Before){return;}
        FEventLine& Line=Shown.Last();
        Line.bPublicEvent=true;Line.PublicEvent=Kind;Line.CalloutTitle=Title;Line.EventSites=MoveTemp(Sites);
    };
    auto Name=[&In](const FGuid& Id){return In.Lobby?RosterName(*In.Lobby,Id):FString();};
    if(Match!=0)
    {
        const FLDPublicMatchView& Public=*In.Public;
        if(In.Kills&&In.Kills->Generation==Match)
        {
            TArray<const FLDKillNotice*> Fresh;
            for(const FLDKillNotice& Notice:In.Kills->Notices){if(Notice.Serial>KillSerial){Fresh.Add(&Notice);}}
            Fresh.Sort([](const FLDKillNotice& A,const FLDKillNotice& B){return A.Serial<B.Serial;});
            for(const FLDKillNotice* Notice:Fresh)
            {
                KillSerial=Notice->Serial;
                // Notices already old when first seen (e.g. a late join) are marked seen without a line.
                if(In.bClock&&In.NowMs-Notice->OccurredAtMs>StaleKillMs){continue;}
                // The own kill is this machine's centre K.O. (通知 ①, APP_SPEC §7): it never enters the own feed.
                if(In.Self.IsValid()&&Notice->Cause==ELDKillCause::Contender&&Notice->Killer==In.Self){continue;}
                TArray<FString> Assisters;
                for(const FGuid& Assister:Notice->Assisters){Assisters.Add(Name(Assister));}
                const FKillFeedLineView Line=KillFeedLine(*Notice,In.Self,Name(Notice->Victim),Name(Notice->Killer),In.LowCampName,In.HighCampName,In.EliteCampName,In.BossName,Assisters);
                Add(Line.Text,Line.bSelf);
                if(!Line.Text.IsEmpty())
                {
                    FEventLine& Kill=Shown.Last();
                    const bool bContender=Notice->Cause==ELDKillCause::Contender&&Notice->Killer.IsValid();
                    Kill.bKill=true;Kill.Cause=Notice->Cause;Kill.Assists=Notice->Assisters.Num();
                    Kill.VictimSeat=In.Lobby?SeatOf(*In.Lobby,Notice->Victim):INDEX_NONE;Kill.VictimName=Name(Notice->Victim);
                    Kill.KillerSeat=bContender&&In.Lobby?SeatOf(*In.Lobby,Notice->Killer):INDEX_NONE;
                    if(bContender)
                    {
                        Kill.SourceIcon=DamageSourceIcon(In.Content,Notice->Source);
                        Kill.SourceName=Notice->Source.Kind!=ELDCombatSourceKind::None?DamageSourceName(In.Content,Notice->Source):FString();
                        Kill.Reaction=Notice->Reaction;
                    }
                    Kill.KillerName=bContender?Name(Notice->Killer)
                        :KillerLabel(*Notice,In.LowCampName,In.HighCampName,In.EliteCampName,In.BossName);
                }
                if(Notice->Cause==ELDKillCause::Contender&&Notice->Killer.IsValid()
                    &&Notice->CreatureName==TEXT("leader_bounty"))
                {
                    const FString KillerLabel=Name(Notice->Killer).IsEmpty()?FString(TEXT("参赛者")):Name(Notice->Killer);
                    const FString VictimLabel=Name(Notice->Victim).IsEmpty()?FString(TEXT("热搜榜首")):Name(Notice->Victim);
                    Add(FString::Printf(TEXT("终结悬赏！%s 终结了热搜 %s"),*KillerLabel,*VictimLabel),
                        In.Self.IsValid()&&(Notice->Killer==In.Self||Notice->Victim==In.Self));
                }
            }
        }
        if(In.SeatDepartures)
        {
            for(const FLDSeatDepartureNotice& Notice : *In.SeatDepartures)
            {
                if(Notice.Generation!=Match||Now-Notice.ReceivedAt>=LineSeconds){continue;}
                Add(Notice.Name+(Notice.bDisconnected?TEXT(" · 连接中断，可重连"):TEXT(" · 已退出对局")),false);
                Shown.Last().DepartureSeat=Notice.Seat;
                Shown.Last().At=Notice.ReceivedAt;
            }
        }
        if(In.OwnReactionAssists)
        {
            for(const FLDReactionAssistView& Assist:*In.OwnReactionAssists)
            {
                if(Assist.Serial<=ReactionAssistSerial){continue;}
                // A prompt can overtake the match or own life it belongs to, or arrive before the clock that dates it is known:
                // it waits, unconsumed, until they are. The serial is client-local and never resets, so each prompt is told
                // at most once by this feed, however late its first observation (the HUD lives as long as its controller).
                if(!In.bClock||Assist.Match>Match||(Assist.Match==Match&&(In.OwnLife==0||Assist.Life>In.OwnLife))){break;}
                ReactionAssistSerial=Assist.Serial;
                if(Assist.Match!=Match||Assist.Life!=In.OwnLife||In.NowMs-Assist.AtMs>StaleKillMs){continue;}
                // The player's own event: the HUD's personal lane tells it (通知 ②), never the public feed.
                Prompts.Add(ReactionAssistText(In.Content,Assist,Name(Assist.Trigger)));
            }
        }
        // 台风 (APP_SPEC §2.1): every gust is announced to everyone once, from its warning until it blows.
        {
            const FLDDailyView& Daily=Public.Daily;
            if(Daily.Active==ELDDailyModifier::Typhoon&&In.bClock&&Daily.NextTriggerAtMs>0&&Daily.WarnAtMs>0
                &&In.NowMs>=Daily.WarnAtMs&&In.NowMs<Daily.NextTriggerAtMs&&TyphoonToldAtMs!=Daily.NextTriggerAtMs)
            {
                TyphoonToldAtMs=Daily.NextTriggerAtMs;
                Add(TyphoonWarning(Daily.Wind,Daily.NextTriggerAtMs-In.NowMs),false);
                Shown.Last().bWarning=true;
            }
        }
        if(bPrimed)
        {
            if(Public.Phase!=Phase&&Public.Phase==ELDMatchPhase::CaptureOpen){Add(LDTerms::CaptureOpened,false);}
            // 终局狂潮: the final's second hotspot joining is told once, called out without a place (it rules the whole map).
            if(Public.Daily.SecondaryActive!=ELDDailyModifier::None&&Public.Daily.SecondaryActive!=OvertimeDaily)
            {
                const FString OvertimeLine=LDTerms::OvertimeDailyLine(Public.Daily.SecondaryActive);
                TellEvent(OvertimeLine,false,EPublicEvent::Overtime,OvertimeLine,{});
            }
            if(Public.Airdrop.Serial!=AirdropSerial||Public.Airdrop.Phase!=AirdropPhase)
            {
                if(Public.Airdrop.Phase==ELDAirdropPhase::Landed)
                {TellEvent(LDTerms::AirdropLanded,false,EPublicEvent::Airdrop,TEXT("空投外卖落地"),{Public.Airdrop.PositionCm});}
                // Labelled below from the own claim serial; the public view never says who took it.
                else if(Public.Airdrop.Phase==ELDAirdropPhase::Claimed){Add(LDTerms::AirdropTaken(),false,Public.Airdrop.Serial);}
                else if(Public.Airdrop.Phase==ELDAirdropPhase::Expired){Add(LDTerms::AirdropExpired(),false);}
            }
            if(Public.Boss.Phase!=BossPhase)
            {
                const FString Boss=In.BossName.IsEmpty()?FString(LDTerms::Boss):In.BossName;
                if(Public.Boss.Phase==ELDBossPhase::Alive)
                {
                    // Its body stays under fog: the callout names it without a place.
                    TellEvent(LDTerms::BossAppeared(Boss,In.Content?In.Content->Parameters.BossStatPoints:0),false,EPublicEvent::Boss,Boss+TEXT("出场"),{});
                }
                else if(Public.Boss.Phase==ELDBossPhase::Down)
                {Add(BossDownLine(Public.Boss,In.Self,Name(Public.Boss.KilledBy),Boss,In.Content),In.Self.IsValid()&&Public.Boss.KilledBy==In.Self);}
                else if(Public.Boss.Phase==ELDBossPhase::Left){Add(LDTerms::BossLeft(Boss),false);}
            }
            // #198 outer §5 camp markers: a new segment's reveal, then each marker's claim or expiry once.
            {
                bool bExpired=false;
                for(const FLDFieldMarkerView& Marker:Public.Markers)
                {
                    const int32 Slot=Marker.Kind==ELDFieldMarkerKind::High?0:Marker.Kind==ELDFieldMarkerKind::Elite?1:INDEX_NONE;
                    if(Slot==INDEX_NONE){continue;}
                    const ELDFieldMarkerPhase Before=Marker.Segment==MarkerSegment?MarkerPhases[Slot]:ELDFieldMarkerPhase::None;
                    if(Marker.Phase==Before){continue;}
                    const bool bHigh=Slot==0;
                    if(Marker.Phase==ELDFieldMarkerPhase::Revealed)
                    {
                        const int64 Points=In.Content?(bHigh?In.Content->Parameters.CampMarkHighPoints:In.Content->Parameters.CampMarkElitePoints):0;
                        TellEvent(LDTerms::CampMarkRevealed(bHigh,Points),false,EPublicEvent::CampMark,LDTerms::CampMarkName(bHigh),{Marker.PositionCm});
                    }
                    // Labelled below from the own field rewards; the public view never says who took it.
                    else if(Marker.Phase==ELDFieldMarkerPhase::Claimed){Add(LDTerms::CampMarkTaken(bHigh),false,0,Marker.Kind,Marker.Segment);}
                    else if(Marker.Phase==ELDFieldMarkerPhase::Expired){bExpired=true;}
                }
                if(bExpired){Add(LDTerms::CampMarkExpired(),false);}
            }
            // Each newly named trending contender is announced once, the rumor day's runner-up included.
            for(const FGuid& Named:{Public.Leader.Leader,Public.Leader.RunnerUp})
            {
                if(Named.IsValid()&&Named!=Leader&&Named!=RunnerUp)
                {
                    // The public fuzzy circle of another's naming; the own naming has no place to point at.
                    const bool bOwnName=In.Self.IsValid()&&Named==In.Self;
                    const FString Title=bOwnName?FString(TEXT("你上热搜了")):FString(TEXT("新热搜 · "))+(Name(Named).IsEmpty()?FString(TEXT("未列名参赛者")):Name(Named));
                    TArray<FVector> Sites;
                    if(!bOwnName){Sites.Add(Named==Public.Leader.Leader?Public.Leader.CircleCentreCm:Public.Leader.RunnerUpCentreCm);}
                    TellEvent(LeaderLine(Named,In.Self,Name(Named),In.Content,Named==Public.Leader.Leader?Public.Leader.BountyPool:Public.Leader.RunnerUpBountyPool),
                        bOwnName,EPublicEvent::Leader,Title,MoveTemp(Sites));
                }
            }
            // Turf Rush: the emblem minted, picked up, dropped, delivered or expired (App Spec §2.2).
            const auto Who=[&](const FGuid& Id){const FString N=In.Self.IsValid()&&Id==In.Self?FString(TEXT("你")):Name(Id);return N.IsEmpty()?FString(TEXT("未列名参赛者")):N;};
            // FL-06 / Phase 2B: each objective row's winner (F1's two flags, the arena, the F3 escort), told once from the public
            // view; the own win gets its points from the own receipt below.
            {
                int32 FlagsOpening=0;
                TArray<FVector> FlagSites;
                for(const FLDObjectiveView& Goal:Public.Objectives)
                {
                    const uint16 Key=uint16(Goal.Serial)<<8|uint16(Goal.Slot);
                    const ELDObjectivePhase* Was=ObjectivePhases.Find(Key);
                    const bool bKnown=Goal.Kind==ELDObjectiveKind::MiniFlag||Goal.Kind==ELDObjectiveKind::Arena||Goal.Kind==ELDObjectiveKind::Escort;
                    const bool bFlag=Goal.Kind==ELDObjectiveKind::MiniFlag,bEscort=Goal.Kind==ELDObjectiveKind::Escort;
                    if(bKnown&&Goal.Phase==ELDObjectivePhase::Won&&Goal.Winner.IsValid()&&(!Was||*Was!=ELDObjectivePhase::Won))
                    {
                        const bool bOwn=In.Self.IsValid()&&Goal.Winner==In.Self;
                        Add(bFlag?LDTerms::MiniFlagWon(Who(Goal.Winner)):bEscort?LDTerms::EscortWon(Who(Goal.Winner)):LDTerms::ArenaWon(Who(Goal.Winner)),bOwn);
                        if(bOwn&&!Shown.IsEmpty())
                        {
                            Shown.Last().RewardEvent=FName(bFlag?LDFieldRewardEvent::MiniFlag:bEscort?LDFieldRewardEvent::Escort:LDFieldRewardEvent::Arena);
                            Shown.Last().RewardSerial=bFlag?(uint64(Goal.Serial)|uint64(Goal.Slot)<<8):uint64(Goal.Serial);
                        }
                    }
                    // Its opening and a run-out with no winner, each told once (the flags of one act share one opening line).
                    else if(bKnown&&(!Was||Goal.Phase!=*Was))
                    {
                        if(Goal.Phase==ELDObjectivePhase::Open)
                        {
                            if(bFlag){++FlagsOpening;FlagSites.Add(Goal.CentreCm);}
                            else if(bEscort){TellEvent(LDTerms::EscortOpened,false,EPublicEvent::Escort,TEXT("急件黑箱出现"),{Goal.GoalCm()});}
                            else{TellEvent(LDTerms::ObjectiveOpened(false),false,EPublicEvent::Arena,TEXT("铁笼擂台开打"),{Goal.CentreCm});}
                        }
                        else if(Goal.Phase==ELDObjectivePhase::Expired&&!Goal.Winner.IsValid())
                        {Add(bEscort?FString(LDTerms::EscortExpired):LDTerms::ObjectiveExpired(bFlag),false);}
                    }
                    // F3: the box changing hands.
                    if(bEscort&&Goal.Phase==ELDObjectivePhase::Open&&EscortCarrier!=Goal.Carrier)
                    {
                        if(Goal.Carrier.IsValid()){Add(LDTerms::EscortPicked(Who(Goal.Carrier)),In.Self.IsValid()&&Goal.Carrier==In.Self);}
                        else if(EscortCarrier.IsValid()){Add(LDTerms::EscortDropped(Who(EscortCarrier)),In.Self.IsValid()&&EscortCarrier==In.Self);}
                    }
                }
                if(FlagsOpening>0)
                {TellEvent(LDTerms::FlagsOpened(FlagsOpening),false,EPublicEvent::Flags,FlagsOpening>1?TEXT("双旗开喷"):TEXT("喷漆小旗开喷"),MoveTemp(FlagSites));}
                // F2: the cold-zone locker coming out.
                const FLDLockerView* Cold=Public.Lockers.FindByPredicate([](const FLDLockerView& Locker){return Locker.bCold;});
                if(Cold&&!bColdLockerSeen){TellEvent(LDTerms::ColdLockerOpened,false,EPublicEvent::ColdLocker,TEXT("冷区肥柜刷新"),{Cold->PositionCm});}
            }
            // Each line keeps its words (the line's text) and is drawn as the actor's plate and the event's glyphs.
            const auto Emblem=[&](FEventLine::EEmblem Kind,const FGuid& Actor)
            {
                if(Shown.IsEmpty()){return (FEventLine*)nullptr;}
                FEventLine& Line=Shown.Last();
                Line.Emblem=Kind;Line.EmblemSeat=In.Lobby?SeatOf(*In.Lobby,Actor):INDEX_NONE;Line.EmblemName=Who(Actor);
                return &Line;
            };
            const int32 BeforeEmblems=Shown.Num();
            for(const FLDEmblemView& Row:Public.Emblems)
            {
                const FGuid* Before=EmblemCarriers.Find(Row.Serial);
                const bool bOwn=In.Self.IsValid()&&Row.Carrier==In.Self;
                if(!Before&&Row.Carrier.IsValid())
                {
                    Add(LDTerms::EmblemMinted(Who(Row.Carrier)),bOwn);
                    Emblem(FEventLine::EEmblem::Minted,Row.Carrier);
                }
                else if(Before&&!Before->IsValid()&&Row.Carrier.IsValid()){Add(LDTerms::EmblemPicked(Who(Row.Carrier)),bOwn);Emblem(FEventLine::EEmblem::Picked,Row.Carrier);}
                else if(Before&&Before->IsValid()&&!Row.Carrier.IsValid())
                {Add(LDTerms::EmblemDropped(Who(*Before)),In.Self.IsValid()&&*Before==In.Self);Emblem(FEventLine::EEmblem::Dropped,*Before);}
            }
            bool bDelivered=false;
            for(const FLDTurfScoreView& Row:Public.Scores)
            {
                if(Row.Score>TurfScores.FindRef(Row.Contender))
                {
                    bDelivered=true;
                    Add(LDTerms::EmblemDelivered(Who(Row.Contender),Row.Score,Public.Showdown.WinScore),In.Self.IsValid()&&Row.Contender==In.Self);
                    if(FEventLine* Line=Emblem(FEventLine::EEmblem::Delivered,Row.Contender)){Line->EmblemScore=Row.Score;Line->EmblemWin=Public.Showdown.WinScore;}
                }
            }
            // Retain only public transitions actually seen by this client, never infer missing links on reconnect.
            for(int32 Index=BeforeEmblems;Index<Shown.Num();++Index)
            {
                EmblemHistory.Add(Shown[Index]);
                if(EmblemHistory.Num()>4){EmblemHistory.RemoveAt(0);}
            }
            // An emblem gone without a delivery ran out its life.
            for(const TPair<uint64,FGuid>& Before:EmblemCarriers)
            {
                if(!bDelivered&&!Public.Emblems.ContainsByPredicate([&Before](const FLDEmblemView& Row){return Row.Serial==Before.Key;}))
                {Add(LDTerms::EmblemExpired,false);break;}
            }
            // Match point: told once each time someone one delivery from the win takes an emblem in hand.
            // Each carrier is told once when he reaches match point with an emblem in hand, however many there are.
            for(const FGuid& Point:MatchPointCarriers(Public))
            {
                if(MatchPointWas.Contains(Point)){continue;}
                Add(LDTerms::MatchPoint(Who(Point)),In.Self.IsValid()&&Point==In.Self);
                Shown.Last().bWarning=true;
            }
        }
        // D3: the own personal commission, in the personal lane only: given, a Mid camp done, moved or void, expired.
        if(In.OwnCommission)
        {
            const FLDCommissionView& Own=*In.OwnCommission;
            int32 Void=0,MidCount=0,MidVoid=0;bool bEliteVoid=false;FGuid EliteBy,MidBy;
            for(const FLDCommissionCampView& Camp:Own.Camps)
            {
                Void+=Camp.bVoid?1:0;
                if(Camp.bElite){bEliteVoid|=Camp.bVoid;}else{++MidCount;MidVoid+=Camp.bVoid?1:0;}
                if(Camp.bVoid&&Camp.VoidedBy.IsValid()){(Camp.bElite?EliteBy:MidBy)=Camp.VoidedBy;}
            }
            // Phase 2D: the High camps end only when every one of them is void.
            const bool bMidVoid=MidCount>0&&MidVoid==MidCount;
            // The clearer of the camp just lost, named from the public roster (empty when unknown).
            const bool bEliteJustLost=bEliteVoid&&!(Own.Segment==CommissionSegment&&bCommissionEliteVoid);
            const FString LostBy=Name(bEliteJustLost?EliteBy:MidBy);
            const int64 ElitePoints=In.Content?In.Content->Parameters.CommissionElitePoints:0;
            const int64 MidPoints=In.Content?In.Content->Parameters.CommissionMidPoints:0;
            if(bPrimed&&Own.Segment!=0)
            {
                // A camp someone else cleared is told as lost (which one, or the whole commission), never as the clock running out.
                if(Own.Segment!=CommissionSegment)
                {
                    if(Own.Phase==ELDCommissionPhase::Open)
                    {
                        // Only the camps actually given are offered.
                        const bool bElite=Own.Camps.ContainsByPredicate([](const FLDCommissionCampView& Camp){return Camp.bElite&&!Camp.bVoid;});
                        const bool bMid=Own.Camps.ContainsByPredicate([](const FLDCommissionCampView& Camp){return !Camp.bElite&&!Camp.bVoid;});
                        if(bElite&&bMid){Prompts.Add(LDTerms::CommissionGiven(Own.EliteRewardXP,Own.MidRewardXP,ElitePoints,MidPoints));}
                        else if(bElite){Prompts.Add(LDTerms::CommissionGivenElite(Own.EliteRewardXP,ElitePoints));}
                        else if(bMid){Prompts.Add(LDTerms::CommissionGivenMid(Own.MidRewardXP,MidPoints));}
                        if(bEliteVoid||bMidVoid){Prompts.Add(LDTerms::CommissionLost(!bElite,!bMid));}
                    }
                    else if(Own.Phase==ELDCommissionPhase::Expired&&Void>0){Prompts.Add(LDTerms::CommissionLost(true,true));}
                    // FL-02: no camp could be given at all.
                    else if(Own.Phase==ELDCommissionPhase::Expired&&Own.Camps.IsEmpty()){Prompts.Add(LDTerms::CommissionNone());}
                }
                // A completion is told by its field reward (委托：+N 经验).
                else if(Own.Phase==ELDCommissionPhase::Completed){}
                else if(Own.Phase!=CommissionPhase&&Own.Phase==ELDCommissionPhase::Expired)
                {Prompts.Add(Void>CommissionVoid?LDTerms::CommissionLost(true,true,LostBy):LDTerms::CommissionExpired());}
                else if(Own.Phase==ELDCommissionPhase::Open&&Void>CommissionVoid)
                {Prompts.Add(bEliteJustLost||bMidVoid?LDTerms::CommissionLost(bEliteVoid,bMidVoid,LostBy):LDTerms::CommissionMidStolen(LostBy));}
            }
            CommissionSegment=Own.Segment;CommissionPhase=Own.Phase;CommissionVoid=Void;bCommissionEliteVoid=bEliteVoid;
        }
        bPrimed=true;Phase=Public.Phase;AirdropSerial=Public.Airdrop.Serial;AirdropPhase=Public.Airdrop.Phase;BossPhase=Public.Boss.Phase;
        OvertimeDaily=Public.Daily.SecondaryActive;
        ObjectivePhases.Reset();EscortCarrier.Invalidate();
        for(const FLDObjectiveView& Goal:Public.Objectives)
        {
            ObjectivePhases.Add(uint16(Goal.Serial)<<8|uint16(Goal.Slot),Goal.Phase);
            if(Goal.Kind==ELDObjectiveKind::Escort&&Goal.Phase==ELDObjectivePhase::Open){EscortCarrier=Goal.Carrier;}
        }
        bColdLockerSeen=Public.Lockers.ContainsByPredicate([](const FLDLockerView& Locker){return Locker.bCold;});
        MarkerSegment=Public.Markers.IsEmpty()?0:Public.Markers[0].Segment;MarkerPhases[0]=MarkerPhases[1]=ELDFieldMarkerPhase::None;
        for(const FLDFieldMarkerView& Marker:Public.Markers)
        {
            if(Marker.Kind==ELDFieldMarkerKind::High){MarkerPhases[0]=Marker.Phase;}
            else if(Marker.Kind==ELDFieldMarkerKind::Elite){MarkerPhases[1]=Marker.Phase;}
        }
        Leader=Public.Leader.Leader;RunnerUp=Public.Leader.RunnerUp;
        EmblemCarriers.Reset();TurfScores.Reset();MatchPointWas=TSet<FGuid>(MatchPointCarriers(Public));
        for(const FLDEmblemView& Emblem:Public.Emblems){EmblemCarriers.Add(Emblem.Serial,Emblem.Carrier);}
        for(const FLDTurfScoreView& Row:Public.Scores){TurfScores.Add(Row.Contender,Row.Score);}
    }
    // The own receipt of a public event (its business event and serial), when the owner view already lists it.
    const auto OwnReward=[&In](FName Event,uint64 Serial)->const FLDFieldRewardView*
    {
        return In.OwnFieldRewards?In.OwnFieldRewards->FindByPredicate([Event,Serial](const FLDFieldRewardView& Reward)
            {return Reward.Event==Event&&Reward.Serial==Serial;}):nullptr;
    };
    for(FEventLine& Line:Shown)
    {
        if(Line.MarkerKind!=ELDFieldMarkerKind::None)
        {
            const FName Event(Line.MarkerKind==ELDFieldMarkerKind::High?LDFieldRewardEvent::CampMarkerHigh:LDFieldRewardEvent::CampMarkerElite);
            const FLDFieldRewardView* Reward=OwnReward(Event,Line.MarkerSegment);
            const bool bHigh=Line.MarkerKind==ELDFieldMarkerKind::High;
            Line.Text=Reward?LDTerms::CampMarkOwnClaim(bHigh,Reward->Points):LDTerms::CampMarkTaken(bHigh);Line.bSelf=Reward!=nullptr;
            continue;
        }
        if(!Line.RewardEvent.IsNone())
        {
            // The own win's points, once, when its receipt arrives.
            if(const FLDFieldRewardView* Reward=Line.bRewardTold?nullptr:OwnReward(Line.RewardEvent,Line.RewardSerial))
            {
                if(Reward->Points>0){Line.Text+=FString::Printf(TEXT(" · +%lld 属性点"),Reward->Points);}
                Line.bRewardTold=true;
            }
            continue;
        }
        if(Line.AirdropClaimSerial==0){continue;}
        const bool bOwn=In.OwnAirdropClaimSerial==Line.AirdropClaimSerial;
        if(bOwn)
        {
            // The receipt's own numbers; until it is seen, the content's.
            const FLDFieldRewardView* Reward=OwnReward(FName(LDFieldRewardEvent::Airdrop),Line.AirdropClaimSerial);
            const FLDDemoContentParameters* P=In.Content?&In.Content->Parameters:nullptr;
            Line.Text=LDTerms::AirdropOwnClaim(Reward?Reward->XP:P?P->AirdropRewardXP:0,Reward?Reward->Points:P?P->AirdropRewardPoints:0);
        }
        else{Line.Text=LDTerms::AirdropTaken();}
        Line.bSelf=bOwn;
    }
    Shown.RemoveAll([Now](const FEventLine& Line){return Now-Line.At>=LineSeconds;});
    if(Shown.Num()>MaxLines){Shown.RemoveAt(0,Shown.Num()-MaxLines);}
}
bool LDHUD::ShowsInLiveFeed(const FEventLine& Line)
{
    return Line.bWarning||Line.DepartureSeat!=INDEX_NONE||(Line.bSelf&&!Line.bKill)||Line.bPublicEvent||IsKillRow(Line);
}
bool LDHUD::IsKillRow(const FEventLine& Line)
{
    return Line.bKill&&Line.KillerSeat!=INDEX_NONE&&Line.VictimSeat!=INDEX_NONE;
}
FString LDHUD::CompassWord(const FVector& From,const FVector& To,double MinCm)
{
    const double East=To.X-From.X,North=From.Y-To.Y;
    if(East*East+North*North<=MinCm*MinCm){return FString();}
    // Clockwise from north in eighths: 0 北, 1 东北, 2 东 ... 7 西北.
    static const TCHAR* const Words[]={TEXT("北"),TEXT("东北"),TEXT("东"),TEXT("东南"),TEXT("南"),TEXT("西南"),TEXT("西"),TEXT("西北")};
    const double Eighths=FMath::Atan2(East,North)/(UE_DOUBLE_PI/4.);
    const int32 Index=((FMath::RoundToInt32(Eighths)%8)+8)%8;
    return Words[Index];
}
FString LDHUD::CompactMetres(double Cm)
{
    return FString::Printf(TEXT("%lldm"),(long long)FMath::RoundToInt64(FMath::Max(0.,Cm)/100.));
}
FString LDHUD::CalloutText(const FEventLine& Line,const FVector* OwnFeet)
{
    const FString Title=Line.CalloutTitle.IsEmpty()?Line.Text:Line.CalloutTitle;
    if(!OwnFeet||Line.EventSites.IsEmpty()){return Title;}
    const FVector* Nearest=nullptr;
    for(const FVector& Site:Line.EventSites)
    {if(!Nearest||FVector::DistSquared2D(*OwnFeet,Site)<FVector::DistSquared2D(*OwnFeet,*Nearest)){Nearest=&Site;}}
    const FString Word=CompassWord(*OwnFeet,*Nearest);
    if(Word.IsEmpty()){return Title;}
    return FString::Printf(TEXT("%s · %s %s"),*Title,*Word,*CompactMetres(FVector::Dist2D(*OwnFeet,*Nearest)));
}
void LDHUD::FEventCallouts::Observe(TConstArrayView<FEventLine> Lines,uint32 Match,double Now)
{
    if(Match!=Generation){Generation=Match;Queue.Reset();Started=-1.;}
    // The one shown leaves once its time is up; the next starts now.
    if(!Queue.IsEmpty()&&Started>=0.&&Now-Started>=ShowSeconds){Queue.RemoveAt(0);Started=-1.;}
    uint64 Newest=SeenSerial;
    for(const FEventLine& Line:Lines)
    {
        if(!Line.bPublicEvent||Line.Serial<=SeenSerial){continue;}
        Newest=FMath::Max(Newest,Line.Serial);
        Queue.Add(Line);
    }
    SeenSerial=Newest;
    // Too many waiting: the oldest waiting one leaves, never the one already shown.
    while(Queue.Num()>MaxQueued+1){Queue.RemoveAt(Started>=0.?1:0);}
    if(!Queue.IsEmpty()&&Started<0.){Started=Now;}
}
FString LDHUD::KillLine(const FLDKillNotice& Notice,const FString& VictimName,const FString& KillerName,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName,const TArray<FString>& AssisterNames)
{
    const FString Victim=VictimName.IsEmpty()?FString(TEXT("未列名参赛者")):VictimName;
    if(Notice.Cause!=ELDKillCause::Contender&&!Notice.CreatureName.IsEmpty()){return LDTerms::KilledByLine(Victim,Notice.CreatureName);}
    switch(Notice.Cause)
    {
    case ELDKillCause::Contender:
    {
        TArray<FString> Assisters;
        for(const FString& Name:AssisterNames){Assisters.Add(Name.IsEmpty()?FString(TEXT("未列名参赛者")):Name);}
        return LDTerms::KillLine(KillerName.IsEmpty()?FString(TEXT("未列名参赛者")):KillerName,Victim)+LDTerms::AssistSuffix(Assisters);
    }
    case ELDKillCause::CampLow: return LDTerms::KilledByLine(Victim,LowCampName);
    case ELDKillCause::CampHigh: return LDTerms::KilledByLine(Victim,HighCampName);
    case ELDKillCause::CampElite: return LDTerms::KilledByLine(Victim,EliteCampName);
    case ELDKillCause::CampAncient: return LDTerms::KilledByLine(Victim,TEXT("远古野怪"));
    case ELDKillCause::CampMid: return LDTerms::KilledByLine(Victim,LDTerms::CampMid);
    case ELDKillCause::CampUpper: return LDTerms::KilledByLine(Victim,LDTerms::CampUpper);
    case ELDKillCause::Boss: return LDTerms::KilledByLine(Victim,BossName);
    case ELDKillCause::Unowned: return Victim+TEXT(" ")+LDTerms::Dead+TEXT("（无参赛者击杀）");
    default: return Victim+TEXT(" ")+LDTerms::Dead+TEXT("（死因未知）");
    }
}
LDHUD::FKillFeedLineView LDHUD::KillFeedLine(const FLDKillNotice& Notice,const FGuid& Self,const FString& VictimName,const FString& KillerName,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName,const TArray<FString>& AssisterNames)
{
    FKillFeedLineView Line;
    const bool bVictim=Self.IsValid()&&Notice.Victim==Self;
    const bool bKiller=Self.IsValid()&&Notice.Cause==ELDKillCause::Contender&&Notice.Killer==Self;
    TArray<FString> Assisters=AssisterNames;
    bool bAssister=false;
    for(int32 Index=0;Index<Assisters.Num()&&Index<Notice.Assisters.Num();++Index)
    {if(Self.IsValid()&&Notice.Assisters[Index]==Self){Assisters[Index]=TEXT("你");bAssister=true;}}
    Line.bSelf=bVictim||bKiller||bAssister;
    Line.Text=KillLine(Notice,bVictim?FString(TEXT("你")):VictimName,bKiller?FString(TEXT("你")):KillerName,LowCampName,HighCampName,EliteCampName,BossName,Assisters);
    return Line;
}
FString LDHUD::DeathCause(const FLDKillFeedView& Feed,uint32 Generation,const FGuid& Self,int64 NotBeforeMs,const FLDLobbyView& Lobby,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName,const FLDDemoContentDefinitions* Content,int32* OutKillerSeat,FString* OutKillerName)
{
    if(OutKillerSeat){*OutKillerSeat=INDEX_NONE;}
    if(OutKillerName){OutKillerName->Reset();}
    if(Generation==0||Feed.Generation!=Generation||!Self.IsValid()){return FString();}
    const FLDKillNotice* Latest=nullptr;
    for(const FLDKillNotice& Notice:Feed.Notices)
    {if(Notice.Victim==Self&&Notice.OccurredAtMs>=NotBeforeMs&&(!Latest||Notice.Serial>Latest->Serial)){Latest=&Notice;}}
    if(!Latest){return FString();}
    const auto Named=[OutKillerName](const FString& Name){if(OutKillerName){*OutKillerName=Name;}return Name;};
    // CB-07: without a contender's last hit nobody earns the kill reward; the death screen says so.
    if(Latest->Cause!=ELDKillCause::Contender&&!Latest->CreatureName.IsEmpty()){return LDTerms::KilledBy(Named(Latest->CreatureName))+LDTerms::NoKillReward;}
    switch(Latest->Cause)
    {
    case ELDKillCause::Contender:
    {
        const FString Killer=RosterName(Lobby,Latest->Killer);
        if(OutKillerSeat){*OutKillerSeat=SeatOf(Lobby,Latest->Killer);}
        FString By=Named(Killer.IsEmpty()?FString(TEXT("未列名参赛者")):Killer);
        const FString Skill=Latest->Source.Kind!=ELDCombatSourceKind::None?DamageSourceName(Content,Latest->Source):FString();
        const FString Reaction=LDTerms::ReactionTerm(Latest->Reaction);
        if(!Skill.IsEmpty()){By+=TEXT(" 的 ")+Skill;}
        if(!Reaction.IsEmpty()){By+=(Skill.IsEmpty()?FString(TEXT(" 的 ")):FString(TEXT("·")))+Reaction;}
        return LDTerms::KilledBy(By);
    }
    case ELDKillCause::CampLow: return LDTerms::KilledBy(Named(LowCampName))+LDTerms::NoKillReward;
    case ELDKillCause::CampHigh: return LDTerms::KilledBy(Named(HighCampName))+LDTerms::NoKillReward;
    case ELDKillCause::CampElite: return LDTerms::KilledBy(Named(EliteCampName))+LDTerms::NoKillReward;
    case ELDKillCause::CampAncient: return LDTerms::KilledBy(Named(TEXT("远古野怪")))+LDTerms::NoKillReward;
    case ELDKillCause::CampMid: return LDTerms::KilledBy(Named(LDTerms::CampMid))+LDTerms::NoKillReward;
    case ELDKillCause::CampUpper: return LDTerms::KilledBy(Named(LDTerms::CampUpper))+LDTerms::NoKillReward;
    case ELDKillCause::Boss: return LDTerms::KilledBy(Named(BossName))+LDTerms::NoKillReward;
    case ELDKillCause::Unowned: return TEXT("没人拿到击杀奖励");
    default: return TEXT("死因未知");
    }
}
FString LDHUD::ResultHeadline(const FLDResultView& Result,const FString& WinnerName)
{
    switch(Result.Reason)
    {
    case ELDMatchEndReason::ScoreReached:
        return LDTerms::Crowned(WinnerName.IsEmpty()?FString(TEXT("未列名参赛者")):WinnerName);
    case ELDMatchEndReason::HostEnded: return FString(TEXT("房主结束了本局 · "))+LDTerms::NoCapture;
    case ELDMatchEndReason::ScoreTimeout:
        return FString(TEXT("抢地盘时间到 · 徽章最多 · "))+(WinnerName.IsEmpty()?FString(TEXT("未列名参赛者")):WinnerName);
    case ELDMatchEndReason::NoChampion: return TEXT("抢地盘结束 · 没有唯一的胜者");
    default: return TEXT("对局结束 · 原因未知");
    }
}
TArray<LDHUD::FScoreLine> LDHUD::Scoreboard(const FLDKillFeedView& Feed,uint32 Generation,const FLDLobbyView& Lobby,const FGuid& Self)
{
    TArray<FScoreLine> Lines;
    if(!Generation||Feed.Generation!=Generation){return Lines;}
    for(const FLDScoreRow& Row:Feed.Scores)
    {
        FScoreLine& Line=Lines.AddDefaulted_GetRef();
        const FLDLobbyMember* Member=Lobby.Members.FindByPredicate([&Row](const FLDLobbyMember& M){return M.ContenderId==Row.ContenderId;});
        Line.Name=!Member?FString(TEXT("（已离开）")):Member->Name.IsEmpty()?FString(TEXT("未列名参赛者")):Member->Name;
        if(Member&&Member->Kind==ELDContenderKind::OpponentAI){Line.Name+=TEXT("（AI）");}
        Line.bSelf=Self.IsValid()&&Row.ContenderId==Self;
        Line.Kills=Row.Kills;Line.Deaths=Row.Deaths;Line.Assists=Row.Assists;Line.ContenderId=Row.ContenderId;
    }
    Lines.StableSort([](const FScoreLine& A,const FScoreLine& B){return A.Kills!=B.Kills?A.Kills>B.Kills:A.Deaths<B.Deaths;});
    return Lines;
}
TArray<FGuid> LDHUD::MatchPointCarriers(const FLDPublicMatchView& Public)
{
    TArray<FGuid> Carriers;
    const FLDShowdownView& Final=Public.Showdown;
    if(!Final.bStarted||Public.Phase!=ELDMatchPhase::CaptureOpen||Final.WinScore<=1){return Carriers;}
    for(const FLDEmblemView& Emblem:Public.Emblems)
    {
        if(!Emblem.Carrier.IsValid()){continue;}
        const FLDTurfScoreView* Row=Public.Scores.FindByPredicate([&Emblem](const FLDTurfScoreView& Each){return Each.Contender==Emblem.Carrier;});
        if(Row&&Row->Score==Final.WinScore-1){Carriers.AddUnique(Emblem.Carrier);}
    }
    return Carriers;
}
float LDHUD::SprayFraction(const FLDSprayView& Spray,int64 SprayMs,bool bClock,int64 NowMs)
{
    if(SprayMs<=0){return -1.f;}
    if(Spray.bRunning){return bClock?float(FMath::Clamp(double(NowMs-Spray.SinceMs)/double(SprayMs),0.,1.)):-1.f;}
    return Spray.KeptMs>0?float(FMath::Clamp(double(Spray.KeptMs)/double(SprayMs),0.,1.)):-1.f;
}
const TCHAR* LDHUD::FTurfDefense::Observe(const FLDPublicMatchView& Public,const FLDOwnerState& Own,const FVector* Feet,int64 NowMs)
{
    // No gate id is published with the read. Never infer it from the carrier's delayed marker.
    if(Feet&&Public.Phase==ELDMatchPhase::CaptureOpen&&Public.Showdown.bStarted&&Public.Gates.Num()==1&&Public.Emblems.Num()==1
        &&Own.Match!=0&&Own.Match==Public.Generation&&Own.ContenderId.IsValid()&&Own.Life!=0
        &&Own.LifePhase==ELDLifePhase::Alive&&Own.ProtectedUntilMs<=NowMs)
    {
        const FLDEmblemView& E=Public.Emblems[0];
        const FLDDeliveryGateView& Gate=Public.Gates[0];
        if(E.Serial!=0&&E.Carrier.IsValid()&&E.Carrier!=Own.ContenderId&&E.ExpireAtMs>NowMs)
        {
            const bool bSame=Match==Own.Match&&Life==Own.Life&&Self==Own.ContenderId&&Carrier==E.Carrier&&Serial==E.Serial;
            if(E.bDeliverHeld)
            {
                if(FVector::DistSquared2D(*Feet,Gate.CentreCm)<=FMath::Square(double(Gate.RadiusCm)))
                {
                    Match=Own.Match;Life=Own.Life;Self=Own.ContenderId;Carrier=E.Carrier;Serial=E.Serial;
                    return LDTerms::TurfInterceptHeld;
                }
                if(bSame){return TEXT("");} // Another defender may still hold the read after we leave.
            }
            else if(bSame&&E.DeliverDueAtMs>NowMs){return LDTerms::TurfInterceptResumed;}
        }
    }
    *this=FTurfDefense();
    return TEXT("");
}

namespace
{
    // The delivery circles the own carrier may read in now: every final gate while he carries an emblem, the open F3 dock
    // while he carries the black box.
    template<typename FVisit>
    void HudOwnDeliveryCircles(const FLDPublicMatchView& Public,const FGuid& Self,FVisit&& Visit)
    {
        if(!Self.IsValid()){return;}
        if(Public.Showdown.bStarted&&Public.Emblems.ContainsByPredicate([&Self](const FLDEmblemView& Emblem){return Emblem.Carrier==Self;}))
        {
            for(const FLDDeliveryGateView& Gate:Public.Gates){Visit(Gate.CentreCm,Gate.RadiusCm);}
        }
        for(const FLDObjectiveView& Goal:Public.Objectives)
        {
            if(Goal.Kind==ELDObjectiveKind::Escort&&Goal.Phase==ELDObjectivePhase::Open&&Goal.Carrier==Self){Visit(Goal.CentreCm,Goal.RadiusCm);}
        }
    }
}

LDHUD::FRimTether LDHUD::RimTether(const FLDPublicMatchView& Public,const FGuid& Self,const FVector& OwnFeet,double WarnCm)
{
    FRimTether Out;
    HudOwnDeliveryCircles(Public,Self,[&](const FVector& Centre,float Radius)
    {
        const double Gap=FVector::Dist2D(OwnFeet,Centre);
        // Inside (the authority's own test: within the radius); the one whose edge lies farthest wins an overlap.
        if(Radius<=0.f||Gap>double(Radius)||(Out.bShown&&double(Radius)-Gap<=Out.ToEdgeCm)){return;}
        Out.bShown=true;
        Out.CentreCm=Centre;
        Out.RadiusCm=Radius;
        Out.ToEdgeCm=double(Radius)-Gap;
        Out.FacingRad=Gap>KINDA_SMALL_NUMBER?FMath::Atan2(OwnFeet.Y-Centre.Y,OwnFeet.X-Centre.X):0.;
    });
    Out.bWarn=Out.bShown&&WarnCm>0.&&Out.ToEdgeCm<WarnCm;
    return Out;
}

bool LDHUD::FRimTetherWatch::Observe(const FRimTether& Now,const FLDPublicMatchView& Public,const FGuid& Self,const FVector& OwnFeet)
{
    bool bStillCarrying=false;
    HudOwnDeliveryCircles(Public,Self,[&bStillCarrying](const FVector&,float){bStillCarrying=true;});
    const bool bSnapped=Last.bShown&&!Now.bShown&&bStillCarrying
        &&FVector::DistSquared2D(OwnFeet,Last.CentreCm)>FMath::Square(double(Last.RadiusCm));
    Last=Now;
    return bSnapped;
}

const TCHAR* LDHUD::TurfGlyph(ETurfGoal Goal)
{
    switch(Goal)
    {
    case ETurfGoal::Spray: case ETurfGoal::Wait: return LDTerms::TurfGlyph;
    case ETurfGoal::Deliver: return LDTerms::GateGlyph;
    case ETurfGoal::Pickup: case ETurfGoal::Intercept: return LDTerms::EmblemGlyph;
    default: return TEXT("");
    }
}

LDHUD::EStageHint LDHUD::FStageHints::Observe(const FLDPublicMatchView& Match,const FGuid& Self,int64 NowMs,bool bCanShow)
{
    EStageHint Current=EStageHint::None;
    uint64 Opening=0;
    const int64 FieldNow=LDMatchTimeline::FieldNowFromView(Match.Timeline,NowMs);
    const bool bField=Match.Phase==ELDMatchPhase::Development&&!Match.Showdown.bStarted;
    for(const FLDObjectiveView& Goal:Match.Objectives)
    {
        if(!bField||Goal.Phase!=ELDObjectivePhase::Open||Goal.RadiusCm<=0.f||FieldNow>=Goal.ClosesAtT){continue;}
        if(Goal.Kind==ELDObjectiveKind::MiniFlag){Current=EStageHint::Flag;Opening=Goal.Serial;}
        else if(Goal.Kind==ELDObjectiveKind::Arena){Current=EStageHint::Arena;Opening=Goal.Serial;}
        else if(Goal.Kind==ELDObjectiveKind::Escort){Current=EStageHint::Escort;Opening=Goal.Serial;}
        break;
    }
    if(Match.Phase==ELDMatchPhase::CaptureOpen&&Match.Showdown.bStarted)
    {
        if(Match.Emblems.IsEmpty()&&Match.TurfRadiusCm>0.f
            &&(Match.CircleState==ELDCircleState::Empty||Match.CircleState==ELDCircleState::Spraying))
        {Current=EStageHint::Turf;Opening=Match.ReopenAtMs;}
        // The carrier and the players who can intercept both need to know what holds a delivery.
        else if(!Match.Emblems.IsEmpty()&&Self.IsValid()&&Match.Emblems[0].Carrier.IsValid()
            &&Match.Emblems[0].ExpireAtMs>NowMs&&!Match.Gates.IsEmpty()&&Match.Gates[0].RadiusCm>0.f)
        {Current=EStageHint::Gate;Opening=Match.Emblems[0].Serial;}
    }
    bCarrier=Current==EStageHint::Gate&&Match.Emblems[0].Carrier==Self;
    bMultiFlag=Current==EStageHint::Flag&&Match.Objectives.FilterByPredicate([](const FLDObjectiveView& Goal){return Goal.Kind==ELDObjectiveKind::MiniFlag;}).Num()>1;
    if(Current==EStageHint::Escort)
    {
        const FLDObjectiveView* Escort=LDFieldPacing::FindKind(Match.Objectives,ELDObjectiveKind::Escort);
        bCarrier=Escort&&Self.IsValid()&&Escort->Carrier==Self;
    }
    if(Pending!=Current||Serial!=Opening)
    {
        if(Pending!=EStageHint::None){Told|=1u<<uint8(Pending);}
        Pending=Current;Serial=Opening;
    }
    if(!bCanShow||Current==EStageHint::None||(Told&(1u<<uint8(Current)))){return EStageHint::None;}
    Told|=1u<<uint8(Current);
    return Current;
}

LDHUD::FTurfBarView LDHUD::TurfBar(const FLDPublicMatchView& Public,const FGuid& Self,TFunctionRef<int32(const FGuid&)> SeatOf,bool bClock,int64 NowMs,
    const FVector* OwnFeetCm)
{
    FTurfBarView View;
    const FLDShowdownView& Final=Public.Showdown;
    // The final's opening (started, the turf still locked) shows the strip too: the one goal is the turf about to open.
    if(!Final.bStarted||(Public.Phase!=ELDMatchPhase::CaptureOpen&&Public.Phase!=ELDMatchPhase::Development)){return View;}
    View.bShown=true;
    View.WinScore=Final.WinScore;
    View.SelfSeat=Self.IsValid()?SeatOf(Self):INDEX_NONE;
    const FLDEmblemView* Emblem=Public.Emblems.IsEmpty()?nullptr:&Public.Emblems[0];
    const TArray<FGuid> Points=MatchPointCarriers(Public);
    for(const FGuid& Carrier:Points){View.MatchPointSeats.Add(SeatOf(Carrier));}
    // Every contender in roster order: the score rows list them all; a spray row adds his progress.
    for(const FLDTurfScoreView& Row:Public.Scores)
    {
        FTurfSeatView& Seat=View.Seats.AddDefaulted_GetRef();
        Seat.Seat=SeatOf(Row.Contender);
        Seat.Score=Row.Score;
        Seat.bSelf=Self.IsValid()&&Row.Contender==Self;
        Seat.bCarrier=Emblem&&Emblem->Carrier.IsValid()&&Emblem->Carrier==Row.Contender;
        Seat.bMatchPoint=Points.Contains(Row.Contender);
        if(Row.Score>=1&&Seat.Seat!=INDEX_NONE){View.PointMarkSeats.Add(Seat.Seat);}
        if(Seat.bSelf){View.Score=Row.Score;}
        if(const FLDSprayView* Spray=Public.Sprays.FindByPredicate([&Row](const FLDSprayView& Each){return Each.Contender==Row.Contender;}))
        {
            Seat.Spray=SprayFraction(*Spray,Final.SprayMs,bClock,NowMs);
            Seat.bSprayRunning=Spray->bRunning;
        }
    }
    const auto LifeOf=[&](const FLDEmblemView& Out)
    {
        if(!bClock){return;}
        const int64 Left=FMath::Max<int64>(0,Out.ExpireAtMs-NowMs);
        View.Countdown=Clock(Left);
        View.LifeLeft=Final.EmblemLifeMs>0?float(FMath::Clamp(double(Left)/double(Final.EmblemLifeMs),0.,1.)):-1.f;
    };
    if(!Emblem)
    {
        const bool bOpen=Public.CircleState==ELDCircleState::Empty||Public.CircleState==ELDCircleState::Spraying;
        View.Goal=bOpen?ETurfGoal::Spray:ETurfGoal::Wait;
        View.Head=bOpen?FString(LDTerms::TurfGoalSpray):FString(LDTerms::TurfGoalWait);
        View.bHasGoal=Public.TurfRadiusCm>0.f;View.GoalCm=Public.TurfCentreCm;View.GoalRadiusCm=Public.TurfRadiusCm;
        if(bOpen)
        {
            if(const FLDSprayView* Own=Self.IsValid()?Public.Sprays.FindByPredicate([&Self](const FLDSprayView& Each){return Each.Contender==Self;}):nullptr)
            {
                View.OwnProgress=SprayFraction(*Own,Final.SprayMs,bClock,NowMs);
                View.bOwnChannel=View.OwnProgress>=0.f;
                View.bOwnFrozen=!Own->bRunning;
                if(View.bOwnFrozen){View.Head=TEXT("画地 · 喷漆暂停");}
            }
            for(const int64 Floor:Final.SprayFloorsMs)
            {if(Final.SprayMs>0&&Floor>0&&Floor<Final.SprayMs){View.Floors.Add(float(double(Floor)/double(Final.SprayMs)));}}
        }
        else if(bClock)
        {
            // Locked at the final's opening until OpenAtMs; closed after the emblem left until ReopenAtMs (0: not scheduled).
            const int64 At=Public.CircleState==ELDCircleState::NotOpen?Public.OpenAtMs:Public.ReopenAtMs;
            if(At>0){View.Countdown=Clock(At-NowMs);}
        }
        return View;
    }
    LifeOf(*Emblem);
    View.bHasGoal=true;
    if(!Emblem->Carrier.IsValid())
    {
        View.Goal=ETurfGoal::Pickup;View.Head=LDTerms::TurfGoalPickup;
        View.GoalCm=Emblem->PositionCm;View.GoalRadiusCm=150.f;
        return View;
    }
    const FSonarLook Sonar=SonarLook(Emblem->Ping,true,bClock,NowMs);
    View.Sonar=Sonar.Tag;
    if(!(Self.IsValid()&&Emblem->Carrier==Self))
    {
        View.Goal=ETurfGoal::Intercept;View.Head=LDTerms::TurfGoalIntercept;
        // Phase 2F: the carrier's place is only as fresh as the last sonar pulse, unless he reads or overheats.
        if(!Sonar.Tag.IsEmpty()){View.Head=FString(LDTerms::TurfGoalIntercept)+TEXT(" · ")+Sonar.Tag;}
        if(Sonar.bOverheated){View.Head=FString(LDTerms::TurfGoalIntercept)+TEXT(" · ")+LDTerms::CarrierOverheated;}
        View.CarrierSeat=SeatOf(Emblem->Carrier);
        View.GoalCm=Emblem->PositionCm;View.GoalRadiusCm=150.f;
        return View;
    }
    View.Goal=ETurfGoal::Deliver;View.Head=LDTerms::TurfGoalDeliver;
    View.bCarrying=true;
    View.bOwnOverheated=Sonar.bOverheated;
    if(Sonar.bOverheated){View.Head=LDTerms::TurfOwnOverheat;}
    View.bDelivering=Emblem->DeliverDueAtMs>0||Emblem->bDeliverHeld;
    if(Emblem->bDeliverHeld&&Final.DeliverMs>0)
    {
        // Someone else stands in the gate, or a rival's 画地为牢 zone covers it: the read waits at its kept progress.
        View.OwnProgress=float(FMath::Clamp(double(Emblem->DeliverKeptMs)/double(Final.DeliverMs),0.,1.));
        View.bOwnChannel=true;
        View.bOwnFrozen=true;
        View.Head=Emblem->Ping.bZoneHeld?LDTerms::TurfDeliverZoneHeld:LDTerms::TurfDeliverHeld;
    }
    else if(View.bDelivering&&bClock&&Final.DeliverMs>0)
    {
        View.OwnProgress=float(FMath::Clamp(double(Final.DeliverMs-(Emblem->DeliverDueAtMs-NowMs))/double(Final.DeliverMs),0.,1.));
        View.bOwnChannel=true;
    }
    if(!Public.Gates.IsEmpty())
    {
        const FLDDeliveryGateView& Gate=Public.Gates[0];
        View.GoalCm=Gate.CentreCm;View.GoalRadiusCm=Gate.RadiusCm;
        if(OwnFeetCm&&!View.bDelivering)
        {
            const double Edge=FVector::Dist2D(*OwnFeetCm,Gate.CentreCm)-double(Gate.RadiusCm);
            if(Edge>0.){View.Distance=FString::Printf(TEXT("%d 米"),FMath::CeilToInt32(Edge/100.));}
        }
    }
    else{View.bHasGoal=false;}
    return View;
}
LDHUD::FSonarLook LDHUD::SonarLook(const FLDCarrierPingView& Ping,bool bCarried,bool bClock,int64 NowMs)
{
    FSonarLook Look;
    if(!bCarried||Ping.PulseAtMs<=0){return Look;}
    Look.bShown=true;
    Look.bLive=Ping.bLive;
    Look.bOverheated=Ping.bOverheated;
    Look.bZoneHeld=Ping.bZoneHeld;
    if(Ping.bOverheated){Look.Tag=LDTerms::SonarOverheat;}
    else if(Ping.bLive){Look.Tag=LDTerms::SonarLive;}
    else if(bClock&&Ping.NextPulseAtMs>Ping.PulseAtMs)
    {
        const int64 Left=FMath::Clamp<int64>(Ping.NextPulseAtMs-NowMs,0,Ping.NextPulseAtMs-Ping.PulseAtMs);
        Look.Ring=float(double(Left)/double(Ping.NextPulseAtMs-Ping.PulseAtMs));
        Look.Tag=LDTerms::SonarNext(Left);
    }
    return Look;
}
float LDHUD::OwnSonarRing(const FLDCarrierPingView& Ping,bool bOwnCarrier,int64 NowMs)
{
    if(!bOwnCarrier){return -1.f;}
    const FSonarLook Look=SonarLook(Ping,true,true,NowMs);
    return Look.bShown&&!Look.bLive&&!Look.bOverheated?Look.Ring:-1.f;
}
void LDHUD::FSonarEchoes::Observe(uint64 Key,bool bCarried,const FVector& MarkerCm,const FLDCarrierPingView& Ping,int64 NowMs)
{
    if(!bCarried||Ping.PulseAtMs<=0)
    {
        Last.Remove(Key);
        Echoes.RemoveAll([Key](const FEcho& Echo){return Echo.Key==Key;});
        return;
    }
    FLast* Seen=Last.Find(Key);
    // The previous pulse's place stays behind as a footprint once a newer pulse moved the marker (a live marker leaves none).
    if(Seen&&Seen->PulseAtMs!=Ping.PulseAtMs&&!Ping.bLive&&Seen->PeriodMs>0&&!Seen->At.Equals(MarkerCm,1.))
    {
        Echoes.Add({Key,Seen->At,NowMs,Seen->PeriodMs});
    }
    if(Seen&&Seen->PulseAtMs!=Ping.PulseAtMs&&!Ping.bLive){++Waves;WaveAt=MarkerCm;}
    FLast& Now=Last.FindOrAdd(Key);
    Now.PulseAtMs=Ping.PulseAtMs;
    Now.PeriodMs=FMath::Max<int64>(0,Ping.NextPulseAtMs-Ping.PulseAtMs);
    Now.At=MarkerCm;
    Echoes.RemoveAll([NowMs](const FEcho& Echo){return Alpha(Echo,NowMs)<=0.f;});
}
float LDHUD::FSonarEchoes::Alpha(const FEcho& Echo,int64 NowMs)
{
    if(Echo.FadeMs<=0){return 0.f;}
    return float(FMath::Clamp(1.-double(NowMs-Echo.FromMs)/double(Echo.FadeMs),0.,1.));
}
LDHUD::FResultRowView LDHUD::ResultRow(const FLDResultRow& Row,const FGuid& Winner,const FGuid& Self)
{
    FResultRowView View;
    View.Name=Row.Name.IsEmpty()?FString(TEXT("未列名参赛者")):Row.Name;
    if(Row.Kind==ELDContenderKind::OpponentAI){View.Name+=TEXT("（AI）");}
    if(Self.IsValid()&&Row.ContenderId==Self){View.Name+=TEXT("（你）");}
    if(Row.bLeft){View.Name+=TEXT("（已离开）");}
    View.bWinner=Winner.IsValid()&&Row.ContenderId==Winner;
    View.Kills=FString::Printf(TEXT("%llu"),Row.Kills);
    View.Deaths=FString::Printf(TEXT("%llu"),Row.Deaths);
    View.Assists=FString::Printf(TEXT("%llu"),Row.Assists);
    View.Level=FString::Printf(TEXT("%d"),Row.FinalLevel);
    return View;
}
namespace
{
FString HudDamageEntry(const FString& Name,int64 DamageP2)
{
    return FString::Printf(TEXT("%s %lld"),*Name,HudWholePoints(DamageP2,true));
}
// ELDCombatElement (fire, water, shock, chill, rot) as the status it leaves; ELDCombatReaction as its term.
const TCHAR* HudElementStatusId(uint8 Element)
{
    switch(Element)
    {
    case 1: return TEXT("burn");
    case 2: return TEXT("wet");
    case 3: return TEXT("electrified");
    case 4: return TEXT("chilled");
    case 5: return TEXT("rotten");
    default: return nullptr;
    }
}
FString HudElementState(const FLDDemoContentDefinitions* Content,uint8 Element)
{
    const TCHAR* Id=HudElementStatusId(Element);
    return Id?LDHUD::ContentName(Content,Id):FString();
}
FString HudReactionTerm(uint8 Reaction)
{
    return LDTerms::ReactionTerm(Reaction);
}
FString HudElementStateId(uint8 Element)
{
    const TCHAR* Id=HudElementStatusId(Element);
    return Id?FString(Id):FString();
}
// The icon of a damage source: its content display row's icon, the dash icon, or none for a plain basic attack.
FString HudDamageSourceIcon(const FLDDemoContentDefinitions* Content,const FLDCombatSourceRef& Source)
{
    if(Source.Kind==ELDCombatSourceKind::Innate){return LDUIIcons::Dash;}
    if(Source.DefinitionId.IsNone()){return FString();}
    switch(Source.Kind)
    {
    case ELDCombatSourceKind::Basic: case ELDCombatSourceKind::Learned: case ELDCombatSourceKind::Card:
        return LDHUD::ContentIconId(Content,Source.DefinitionId.ToString());
    default: return FString();
    }
}
LDHUD::FRecapNode HudRecapNode(LDHUD::ERecapNode Kind,LDHUD::ERecapLink Link,const FString& Text,const FString& IconId=FString(),const FString& Name=FString())
{
    LDHUD::FRecapNode Node;Node.Kind=Kind;Node.Link=Link;Node.Text=Text;Node.IconId=IconId;Node.Name=Name.IsEmpty()?Text:Name;
    Node.Glyph=LDHUD::IconGlyph(Node.Name);
    return Node;
}
}
FString LDHUD::ReactionChainText(const FLDDemoContentDefinitions* Content,const FLDDamageLine& Line,const FGuid& Self,const FString& SetterName)
{
    const FString Source=DamageSourceName(Content,Line.Source);
    if(Line.Reaction==0){return Source;}
    // An Overload splash consumed nothing on this body.
    if(Line.Consumed==0){return FString::Printf(TEXT("%s → %s"),*Source,*HudReactionTerm(Line.Reaction));}
    FString Owner;
    if(Line.Setter.IsValid()&&Self.IsValid()&&Line.Setter==Self){Owner=TEXT("你的");}
    else if(Line.Setter.IsValid()&&Line.Setter!=Line.Contender){Owner=(SetterName.IsEmpty()?FString(TEXT("未列名参赛者")):SetterName)+TEXT("的");}
    return FString::Printf(TEXT("%s → %s%s → %s"),*Source,*Owner,*HudElementState(Content,Line.Consumed),*HudReactionTerm(Line.Reaction));
}
void LDHUD::ReactionChainNodes(const FLDDemoContentDefinitions* Content,const FLDDamageLine& Line,const FGuid& Self,const FString& SetterName,TArray<FRecapNode>& Out)
{
    const FString Source=DamageSourceName(Content,Line.Source);
    Out.Add(HudRecapNode(ERecapNode::Source,ERecapLink::None,FString(),HudDamageSourceIcon(Content,Line.Source),Source));
    if(Line.Reaction==0){return;}
    const FString Reaction=HudReactionTerm(Line.Reaction);
    if(Line.Consumed!=0)
    {
        FString Setter;
        if(Line.Setter.IsValid()&&Self.IsValid()&&Line.Setter==Self){Setter=TEXT("你");}
        else if(Line.Setter.IsValid()&&Line.Setter!=Line.Contender){Setter=SetterName.IsEmpty()?FString(TEXT("未列名参赛者")):SetterName;}
        if(!Setter.IsEmpty()){Out.Add(HudRecapNode(ERecapNode::Setter,ERecapLink::Arrow,Setter));}
        const FString State=HudElementState(Content,Line.Consumed);
        Out.Add(HudRecapNode(ERecapNode::State,Setter.IsEmpty()?ERecapLink::Arrow:ERecapLink::None,FString(),
            ContentIconId(Content,HudElementStateId(Line.Consumed)),State));
    }
    Out.Add(HudRecapNode(ERecapNode::Reaction,ERecapLink::Arrow,Reaction,FString(),Reaction+TEXT("：")+LDTerms::ReactionExplanation(Reaction)));
}
FString LDHUD::ReactionAssistText(const FLDDemoContentDefinitions* Content,const FLDReactionAssistView& View,const FString& TriggerName)
{
    // A trigger the setter did not see stays unnamed.
    if(!View.Trigger.IsValid()){return FString::Printf(TEXT("你的%s被引爆（%s）"),*HudElementState(Content,View.Consumed),*HudReactionTerm(View.Reaction));}
    return FString::Printf(TEXT("你的%s被%s引爆（%s）"),*HudElementState(Content,View.Consumed),
        TriggerName.IsEmpty()?TEXT("未列名参赛者"):*TriggerName,*HudReactionTerm(View.Reaction));
}
FString LDHUD::DamageSourceName(const FLDDemoContentDefinitions* Content,const FLDCombatSourceRef& Source)
{
    switch(Source.Kind)
    {
    case ELDCombatSourceKind::Basic: return Source.DefinitionId.IsNone()?FString(LDTerms::BasicAttack):ContentName(Content,Source.DefinitionId.ToString())+TEXT("技能");
    case ELDCombatSourceKind::Innate: return LDTerms::Dash;
    case ELDCombatSourceKind::Learned: case ELDCombatSourceKind::Card:
        if(Source.DefinitionId.IsNone()){return TEXT("其他来源");}
        // A crafted skill's installed cards are not part of the source: it reads as its delivery.
        if(const FLDDemoAbilityDefinition* Crafted=CraftedAbility(Content,Source.DefinitionId)){return CraftedName(*Content,*Crafted,{});}
        return ContentName(Content,Source.DefinitionId.ToString());
    default: return TEXT("其他来源");
    }
}
FString LDHUD::DamageSourceIcon(const FLDDemoContentDefinitions* Content,const FLDCombatSourceRef& Source)
{
    return HudDamageSourceIcon(Content,Source);
}
namespace
{
// Seconds with at most one decimal: "2.3", "1".
FString HudTimelineSeconds(int64 Ms)
{
    FString Text=FString::Printf(TEXT("%.1f"),double(Ms)/1000.);
    if(Text.EndsWith(TEXT(".0"))){Text.LeftChopInline(2);}
    return Text;
}
// ST-03 被控: the time under at least one of the spans (overlapping spans count once).
int64 HudMergedMs(TArray<TPair<int64,int64>> Spans)
{
    Spans.Sort([](const TPair<int64,int64>& A,const TPair<int64,int64>& B){return A.Key<B.Key;});
    int64 Total=0,From=0,To=0;bool bOpen=false;
    for(const TPair<int64,int64>& Span:Spans)
    {
        if(bOpen&&Span.Key<=To){To=FMath::Max(To,Span.Value);continue;}
        if(bOpen){Total+=To-From;}
        From=Span.Key;To=Span.Value;bOpen=true;
    }
    return bOpen?Total+To-From:Total;
}
// ST-03 被控: the time inside the window under at least one received control (overlapping spans count once).
int64 HudControlledMs(const FLDDeathRecapView& Recap)
{
    TArray<TPair<int64,int64>> Spans;
    for(const FLDRecapControl& Control:Recap.Controls)
    {
        if(Control.DurationMs>0){Spans.Add({int64(Control.BeforeMs)-Control.DurationMs,int64(Control.BeforeMs)});}
    }
    return HudMergedMs(MoveTemp(Spans));
}
// The death panel's seconds with one decimal always: "2.3", "0.0".
FString HudTenthsSeconds(int64 Ms)
{
    return FString::Printf(TEXT("%.1f"),double(FMath::Max<int64>(Ms,0))/1000.);
}
// One move of an attacker in the death panel: the reaction it set off, else the ground or burn that did it, else its skill,
// card or basic (as DeathSources reads it).
FString HudRecapMove(const FLDDemoContentDefinitions* Content,const FLDDamageLine& Line)
{
    if(Line.Reaction!=0){return HudReactionTerm(Line.Reaction);}
    if(Line.Ground>0&&Line.Ground<UE_ARRAY_COUNT(LDTerms::GroundNames)){return LDTerms::GroundNames[Line.Ground];}
    if(Line.bBurn){return LDTerms::Burn;}
    if(Line.Source.Kind!=ELDCombatSourceKind::None){return LDHUD::DamageSourceName(Content,Line.Source);}
    return TEXT("其他来源");
}
}
FString LDHUD::RecapControlName(uint8 Kind)
{
    switch(ELDControlKind(Kind))
    {
    case ELDControlKind::Root: return TEXT("定身");
    case ELDControlKind::Stun: return TEXT("眩晕");
    case ELDControlKind::Disarm: return TEXT("缴械");
    case ELDControlKind::Taunt: return TEXT("嘲讽");
    case ELDControlKind::Knockback: return TEXT("击退");
    case ELDControlKind::Silence: return TEXT("沉默");
    default: return FString();
    }
}
LDHUD::FDeathTimelineView LDHUD::DeathTimeline(const FLDDeathRecapView& Recap,const FLDOwnerState& Own,const FLDLobbyView& Lobby,
    const FLDDemoContentDefinitions* Content)
{
    FDeathTimelineView View;
    if(Own.LifePhase!=ELDLifePhase::Dead||Own.Match==0||Recap.Match!=Own.Match||Recap.Life!=Own.Life||Recap.WindowMs<=0
        ||(Recap.Hits.IsEmpty()&&Recap.Controls.IsEmpty())){return View;}
    View.bAvailable=true;
    const double Window=double(Recap.WindowMs);
    const auto X=[Window](int32 BeforeMs){return float(FMath::Clamp(1.-double(BeforeMs)/Window,0.,1.));};
    const auto Paint=[&Lobby](const FGuid& Contender,FName MonsterId,int32& Seat,bool& bCamp)
    {
        Seat=Contender.IsValid()?SeatOf(Lobby,Contender):INDEX_NONE;
        bCamp=!Contender.IsValid()&&!MonsterId.IsNone();
    };
    // The scale: the max health, or more when health and shield together stood above it.
    int64 Scale=FMath::Max<int64>(Recap.MaxHealthP2,1);
    for(const FLDRecapHit& Hit:Recap.Hits)
    {
        Scale=FMath::Max(Scale,Hit.HealthBeforeP2+Hit.ShieldBeforeP2);
        View.TakenP2+=Hit.HealthP2+Hit.ShieldP2;
        View.ShieldP2+=Hit.ShieldP2;
    }
    const auto Share=[Scale](int64 P2){return float(FMath::Clamp(double(P2)/double(Scale),0.,1.));};
    // Before the first hit the pools stood at what it found; each step then holds what a hit left until the next one.
    if(!Recap.Hits.IsEmpty())
    {
        const FLDRecapHit& First=Recap.Hits[0];
        View.Steps.Add({0.f,Share(First.HealthBeforeP2),Share(First.ShieldBeforeP2)});
    }
    int64 Largest=0;
    for(const FLDRecapHit& Hit:Recap.Hits){Largest=FMath::Max(Largest,Hit.HealthP2+Hit.ShieldP2);}
    for(const FLDRecapHit& Hit:Recap.Hits)
    {
        View.Steps.Add({X(Hit.BeforeMs),Share(Hit.HealthAfterP2),Share(Hit.ShieldAfterP2)});
        FDeathTimelineTick& Tick=View.Ticks.AddDefaulted_GetRef();
        Tick.X=X(Hit.BeforeMs);
        Paint(Hit.Contender,Hit.MonsterId,Tick.Seat,Tick.bCamp);
        const int64 Amount=Hit.HealthP2+Hit.ShieldP2;
        // The heavy hits (a tenth of the scale, or the largest one) carry their amount.
        Tick.bHeavy=Amount*10>=Scale||Amount==Largest;
        if(Tick.bHeavy){Tick.Label=FString::Printf(TEXT("-%lld"),HudWholePoints(Amount,true));}
    }
    // Each control's piece of the window (ms from its start) and the source it came from; a source is one contender, one camp
    // definition or the one unnamed bucket (the server already cleared appliers the victim may not read, SC-06).
    struct FControlPiece{int64 From=0;int64 To=0;int32 Source=INDEX_NONE;};
    struct FSourceBuild{FDeathControlSource Row;FGuid Contender;FName MonsterId;TArray<uint8> KindIds;TArray<TPair<int64,int64>> Held;};
    TArray<FControlPiece> Pieces;
    TArray<FSourceBuild> Builds;
    for(const FLDRecapControl& Control:Recap.Controls)
    {
        const FString Name=RecapControlName(Control.Kind);
        if(Name.IsEmpty()||Control.DurationMs<=0){continue;}
        FDeathTimelineSpan& Span=View.Spans.AddDefaulted_GetRef();
        Span.X=X(Control.BeforeMs);
        Span.Width=FMath::Max(X(Control.BeforeMs-Control.DurationMs)-Span.X,0.f);
        Paint(Control.Contender,Control.MonsterId,Span.Seat,Span.bCamp);
        Span.Label=FString::Printf(TEXT("%s %s秒"),*Name,*HudTimelineSeconds(Control.DurationMs));
        const int64 From=FMath::Clamp<int64>(Recap.WindowMs-Control.BeforeMs,0,Recap.WindowMs);
        const int64 To=FMath::Clamp<int64>(From+Control.DurationMs,From,Recap.WindowMs);
        if(To<=From){continue;}
        int32 SourceIndex=Builds.IndexOfByPredicate([&Control](const FSourceBuild& Each){return Each.Contender==Control.Contender&&Each.MonsterId==Control.MonsterId;});
        if(SourceIndex==INDEX_NONE)
        {
            SourceIndex=Builds.Num();
            FSourceBuild& Added=Builds.AddDefaulted_GetRef();
            Added.Contender=Control.Contender;Added.MonsterId=Control.MonsterId;
            Paint(Control.Contender,Control.MonsterId,Added.Row.Seat,Added.Row.bCamp);
            if(Control.Contender.IsValid())
            {
                Added.Row.Name=RosterName(Lobby,Control.Contender);
                if(Added.Row.Name.IsEmpty()){Added.Row.Name=TEXT("未列名参赛者");}
            }
            else if(!Control.MonsterId.IsNone()){Added.Row.Name=ContentName(Content,Control.MonsterId.ToString());}
            if(Added.Row.Name.IsEmpty()){Added.Row.Name=TEXT("不明来源");}
        }
        Builds[SourceIndex].KindIds.AddUnique(Control.Kind);
        Builds[SourceIndex].Held.Add({From,To});
        Pieces.Add({From,To,SourceIndex});
    }
    View.ControlledMs=HudControlledMs(Recap);
    // The band: cut the window at every control's edges; each piece under control takes the latest control begun there.
    {
        TArray<int64> Cuts;
        for(const FControlPiece& Piece:Pieces){Cuts.AddUnique(Piece.From);Cuts.AddUnique(Piece.To);}
        Cuts.Sort();
        int32 BandSource=INDEX_NONE;
        int64 BandFromMs=0,BandToMs=-1;
        for(int32 Cut=0;Cut+1<Cuts.Num();++Cut)
        {
            const int64 CutFrom=Cuts[Cut],CutTo=Cuts[Cut+1];
            const FControlPiece* Holder=nullptr;
            for(const FControlPiece& Piece:Pieces)
            {
                if(Piece.From<=CutFrom&&Piece.To>=CutTo&&(!Holder||Piece.From>=Holder->From)){Holder=&Piece;}
            }
            if(!Holder){continue;}
            if(!View.Band.IsEmpty()&&BandSource==Holder->Source&&BandToMs==CutFrom)
            {
                BandToMs=CutTo;
                View.Band.Last().Width=float(double(BandToMs-BandFromMs)/Window);
                continue;
            }
            BandSource=Holder->Source;BandFromMs=CutFrom;BandToMs=CutTo;
            FDeathTimelineSpan& Segment=View.Band.AddDefaulted_GetRef();
            Segment.X=float(double(CutFrom)/Window);
            Segment.Width=float(double(CutTo-CutFrom)/Window);
            Segment.Seat=Builds[Holder->Source].Row.Seat;
            Segment.bCamp=Builds[Holder->Source].Row.bCamp;
        }
    }
    // 控制来源: each source's kinds, its own controlled time (its overlaps once), largest first.
    for(FSourceBuild& Build:Builds)
    {
        Build.KindIds.Sort();
        for(const uint8 KindId:Build.KindIds){Build.Row.Kinds.Add(RecapControlName(KindId));}
        Build.Row.Ms=HudMergedMs(Build.Held);
        Build.Row.Seconds=HudTenthsSeconds(Build.Row.Ms)+TEXT("秒");
        View.Sources.Add(Build.Row);
    }
    View.Sources.StableSort([](const FDeathControlSource& A,const FDeathControlSource& B){return A.Ms>B.Ms;});
    if(View.Sources.Num()>DeathControlSourcesMax){View.Sources.SetNum(DeathControlSourcesMax);}
    const double LongestMs=View.Sources.IsEmpty()?1.:double(FMath::Max<int64>(View.Sources[0].Ms,1));
    for(FDeathControlSource& Source:View.Sources){Source.Share=float(FMath::Clamp(double(Source.Ms)/LongestMs,0.,1.));}
    // The axis: only -15, -10 and -5 seconds and the death.
    for(const int64 Back:{int64(15000),int64(10000),int64(5000),int64(0)})
    {
        if(Back>Recap.WindowMs){continue;}
        View.Axis.Add({X(int32(Back)),Back>0?FString::Printf(TEXT("-%lld秒"),Back/1000):FString(TEXT("阵亡"))});
    }
    return View;
}
LDHUD::FDamageListView LDHUD::DeathRecap(const FLDDeathRecapView& Recap,const FLDOwnerState& Own,const FLDLobbyView& Lobby,const FLDDemoContentDefinitions* Content)
{
    FDamageListView View;
    if(Own.LifePhase!=ELDLifePhase::Dead||Own.Match==0||Recap.Match!=Own.Match||Recap.Life!=Own.Life||Recap.WindowMs<=0){return View;}
    View.bAvailable=true;
    const FString Window=Recap.WindowMs%1000==0?FString::Printf(TEXT("%lld"),Recap.WindowMs/1000):FString::Printf(TEXT("%.1f"),double(Recap.WindowMs)/1000.);
    // ST-03 header: 承受, then 护盾吸收 and 被控 when there were any.
    int64 ShieldP2=0;
    for(const FLDRecapHit& Hit:Recap.Hits){ShieldP2+=Hit.ShieldP2;}
    const int64 ControlledMs=HudControlledMs(Recap);
    FString Extra;
    if(ShieldP2>0){Extra+=FString::Printf(TEXT("　护盾吸收 %lld"),HudWholePoints(ShieldP2,true));}
    if(ControlledMs>0){Extra+=FString::Printf(TEXT("　被控 %s 秒"),*HudTimelineSeconds(ControlledMs));}
    if(Recap.Lines.IsEmpty())
    {
        View.Heading=FString::Printf(TEXT("近 %s 秒没有受到其他单位的伤害"),*Window)+Extra;
        return View;
    }
    // The lines arrive grouped by attacker; each run of one attacker is one row.
    struct FAttacker{int32 First=0,Num=0;int64 TotalP2=0,HealthP2=0,ShieldP2=0;};
    TArray<FAttacker> Attackers;
    int64 AllP2=0,AllHealthP2=0,AllShieldP2=0;
    bool bLedger=true;
    // P1-E: every amount the recap prints (承受, each attacker's and each source's) is what its hits really removed (health
    // lost and shield broken, lethal overkill excluded), so the numbers add up to the bars; a line without the ledger keeps
    // its raw damage.
    const auto TakenP2=[](const FLDDamageLine& Line)
    {return Line.HasLedger()?FMath::Max<int64>(Line.HealthLostP2,0)+FMath::Max<int64>(Line.ShieldBrokenP2,0):Line.DamageP2;};
    for(int32 Index=0;Index<Recap.Lines.Num();++Index)
    {
        const FLDDamageLine& Line=Recap.Lines[Index];
        if(Attackers.IsEmpty()||!Recap.Lines[Attackers.Last().First].SameAttacker(Line)){Attackers.Add({Index,0,0});}
        FAttacker& Attacker=Attackers.Last();
        ++Attacker.Num;Attacker.TotalP2+=TakenP2(Line);AllP2+=TakenP2(Line);
        bLedger&=Line.HasLedger();
        Attacker.HealthP2+=FMath::Max<int64>(Line.HealthLostP2,0);Attacker.ShieldP2+=FMath::Max<int64>(Line.ShieldBrokenP2,0);
        AllHealthP2+=FMath::Max<int64>(Line.HealthLostP2,0);AllShieldP2+=FMath::Max<int64>(Line.ShieldBrokenP2,0);
    }
    if(bLedger)
    {
        // P1-E tally: the health really lost (overkill never reads as health the player had), the shield broken and the time
        // under control, overlapping controls once.
        View.Heading=FString::Printf(TEXT("近%s秒：实扣血 %lld · 破盾 %lld · 被控总计 %s秒"),*Window,HudWholePoints(AllHealthP2,true),
            HudWholePoints(AllShieldP2,true),*HudTenthsSeconds(ControlledMs));
    }
    else{View.Heading=FString::Printf(TEXT("近 %s 秒　承受 %lld"),*Window,HudWholePoints(AllP2,true))+Extra;}
    // One scale for both lanes of every bar: the max health, or what the window drained when it was more.
    const double LedgerScale=double(FMath::Max<int64>(FMath::Max3<int64>(Recap.MaxHealthP2,AllHealthP2,AllShieldP2),1));
    const auto LedgerShare=[LedgerScale](int64 P2){return float(FMath::Clamp(double(P2)/LedgerScale,0.,1.));};
    // The attacker list's bars and shares: parts of the window's whole total, so the rows add up to one.
    const double TallyScale=double(FMath::Max<int64>(AllP2,1));
    const auto TallyShare=[TallyScale](int64 P2){return float(FMath::Clamp(double(P2)/TallyScale,0.,1.));};
    const auto TallyPercent=[TallyScale](int64 P2){return FString::Printf(TEXT("%d%%"),FMath::RoundToInt(float(100.*double(P2)/TallyScale)));};
    struct FRecapMove{FString What;int64 P2=0;};
    // The last hit's attacker: the newest timeline point (the fatal hit, or the group it closed).
    const FLDRecapHit* LastHit=Recap.Hits.IsEmpty()?nullptr:&Recap.Hits.Last();
    // B4: a composition's hover callout: the skill, the recipe, each card once (copies as ×N) with its icon.
    const auto FillCallout=[Content](FDeathAttackerRow& Row,const FLDCombatSourceRef& Skill,const TArray<FName>& Cards,FName RecipeId)
    {
        Row.bCallout=true;
        Row.CalloutSkill=DamageSourceName(Content,Skill);
        if(!RecipeId.IsNone())
        {
            Row.CalloutRecipe=ContentName(Content,RecipeId.ToString());
            if(Row.CalloutRecipe.IsEmpty()){Row.CalloutRecipe=RecipeId.ToString();}
        }
        TArray<TPair<FString,int32>> Copies;
        for(const FName CardId:Cards)
        {
            FString CardName=ContentName(Content,CardId.ToString());
            if(CardName.IsEmpty()){CardName=CardId.ToString();}
            if(TPair<FString,int32>* Seen=Copies.FindByPredicate([&CardName](const TPair<FString,int32>& Each){return Each.Key==CardName;})){++Seen->Value;continue;}
            Copies.Add({CardName,1});
            Row.CalloutIcons.Add(ContentIconId(Content,CardId.ToString()));
        }
        for(const TPair<FString,int32>& Copy:Copies){Row.CalloutCards.Add(Copy.Value>1?FString::Printf(TEXT("%s×%d"),*Copy.Key,Copy.Value):Copy.Key);}
    };
    // The fatal cast's composition takes the last row, inside the same bound.
    const bool bComposition=!Recap.FatalCards.IsEmpty()&&Recap.FatalSource.Kind!=ELDCombatSourceKind::None;
    const int32 RowsMax=DeathRecapAttackersMax-(bComposition?1:0);
    const int32 Shown=Attackers.Num()>RowsMax?RowsMax-1:Attackers.Num();
    for(int32 Index=0;Index<Shown;++Index)
    {
        const FAttacker& Attacker=Attackers[Index];
        const FLDDamageLine& Head=Recap.Lines[Attacker.First];
        FString Name=Head.Contender.IsValid()?RosterName(Lobby,Head.Contender):!Head.MonsterId.IsNone()?ContentName(Content,Head.MonsterId.ToString()):FString(TEXT("其他来源"));
        if(Name.IsEmpty()){Name=TEXT("未列名参赛者");}
        TArray<FString> Parts;Parts.Add(HudDamageEntry(Name,Attacker.TotalP2));
        TArray<FRecapNode>& Nodes=View.Chains.AddDefaulted_GetRef().Nodes;
        Nodes.Add(HudRecapNode(ERecapNode::Attacker,ERecapLink::None,Name));
        Nodes.Add(HudRecapNode(ERecapNode::Amount,ERecapLink::None,FString::Printf(TEXT("%lld"),HudWholePoints(Attacker.TotalP2,true))));
        const bool bLast=LastHit&&LastHit->Contender==Head.Contender&&LastHit->MonsterId==Head.MonsterId;
        if(bLedger)
        {
            const FString LedgerText=FString::Printf(TEXT("破盾 %lld 扣血 %lld"),HudWholePoints(Attacker.ShieldP2,true),HudWholePoints(Attacker.HealthP2,true));
            Parts.Add(LedgerText);
            FRecapNode LedgerNode=HudRecapNode(ERecapNode::Ledger,ERecapLink::Gap,FString(),FString(),LedgerText);
            LedgerNode.Glyph.Reset();
            LedgerNode.HealthShare=LedgerShare(Attacker.HealthP2);
            LedgerNode.ShieldShare=LedgerShare(Attacker.ShieldP2);
            Nodes.Add(MoveTemp(LedgerNode));
            if(bLast)
            {
                Parts.Add(TEXT("【致命】"));
                FRecapNode FatalNode=HudRecapNode(ERecapNode::Fatal,ERecapLink::None,TEXT("致命"),FString(),TEXT("致命：最后一刀"));
                FatalNode.Glyph.Reset();
                Nodes.Add(MoveTemp(FatalNode));
            }
        }
        const int32 Sources=Attacker.Num>DeathRecapSourcesMax?DeathRecapSourcesMax-1:Attacker.Num;
        int64 RestP2=0;
        for(int32 Offset=0;Offset<Attacker.Num;++Offset)
        {
            const FLDDamageLine& Line=Recap.Lines[Attacker.First+Offset];
            if(Offset<Sources)
            {
                const FString SetterName=Line.Setter.IsValid()?RosterName(Lobby,Line.Setter):FString();
                Parts.Add(HudDamageEntry(ReactionChainText(Content,Line,Own.ContenderId,SetterName),TakenP2(Line)));
                const int32 Start=Nodes.Num();
                ReactionChainNodes(Content,Line,Own.ContenderId,SetterName,Nodes);
                Nodes[Start].Link=ERecapLink::Gap;
                Nodes.Add(HudRecapNode(ERecapNode::Amount,ERecapLink::None,FString::Printf(TEXT("%lld"),HudWholePoints(TakenP2(Line),true))));
            }
            else{RestP2+=TakenP2(Line);}
        }
        if(RestP2>0)
        {
            Parts.Add(HudDamageEntry(TEXT("其他"),RestP2));
            Nodes.Add(HudRecapNode(ERecapNode::Rest,ERecapLink::Gap,HudDamageEntry(TEXT("其他"),RestP2)));
        }
        const bool bKiller=Head.Contender.IsValid()?Head.Contender==Recap.Killer
            :!Head.MonsterId.IsNone()&&Head.MonsterId==Recap.KillerMonsterId;
        const FString Tag=bKiller?FString(TEXT("击杀")):Head.Contender.IsValid()&&Recap.Assisters.Contains(Head.Contender)?FString(LDTerms::Assist):FString();
        if(!Tag.IsEmpty()){Parts.Add(Tag);Nodes.Add(HudRecapNode(ERecapNode::Tag,ERecapLink::Gap,Tag));}
        View.Rows.Add(FString::Join(Parts,TEXT(" · ")));
        FDeathAttackerRow& Row=View.Attackers.AddDefaulted_GetRef();
        Row.Name=Name;
        Row.Seat=Head.Contender.IsValid()?SeatOf(Lobby,Head.Contender):INDEX_NONE;
        Row.bCamp=!Head.Contender.IsValid()&&!Head.MonsterId.IsNone();
        Row.Amount=FString::Printf(TEXT("%lld"),HudWholePoints(Attacker.TotalP2,true));
        Row.Share=TallyPercent(Attacker.TotalP2);
        Row.HealthShare=TallyShare(bLedger?Attacker.HealthP2:Attacker.TotalP2);
        Row.ShieldShare=bLedger?TallyShare(Attacker.ShieldP2):0.f;
        Row.Tag=Tag;
        Row.bFatal=bLast;
        if(Head.Contender.IsValid())
        {
            if(const FLDRecapBuild* Build=Recap.Builds.FindByPredicate([&Head](const FLDRecapBuild& Each){return Each.Attacker==Head.Contender;}))
            {FillCallout(Row,Build->Source,Build->Cards,Build->Recipe);}
        }
        TArray<FRecapMove> Moves;
        for(int32 MoveLine=0;MoveLine<Attacker.Num;++MoveLine)
        {
            const FLDDamageLine& Each=Recap.Lines[Attacker.First+MoveLine];
            const FString What=HudRecapMove(Content,Each);
            FRecapMove* Same=Moves.FindByPredicate([&What](const FRecapMove& Known){return Known.What==What;});
            if(!Same){Same=&Moves.AddDefaulted_GetRef();Same->What=What;}
            Same->P2+=TakenP2(Each);
        }
        Moves.StableSort([](const FRecapMove& A,const FRecapMove& B){return A.P2>B.P2;});
        for(int32 MoveIndex=0;MoveIndex<FMath::Min(Moves.Num(),DeathAttackerMovesMax);++MoveIndex){Row.Moves.Add(Moves[MoveIndex].What);}
    }
    if(Shown<Attackers.Num())
    {
        int64 RestP2=0,RestHealthP2=0,RestShieldP2=0;
        for(int32 Index=Shown;Index<Attackers.Num();++Index)
        {RestP2+=Attackers[Index].TotalP2;RestHealthP2+=Attackers[Index].HealthP2;RestShieldP2+=Attackers[Index].ShieldP2;}
        View.Rows.Add(HudDamageEntry(FString::Printf(TEXT("其他 %d 个攻击者"),Attackers.Num()-Shown),RestP2));
        View.Chains.AddDefaulted_GetRef().Nodes.Add(HudRecapNode(ERecapNode::Rest,ERecapLink::None,View.Rows.Last()));
        FDeathAttackerRow& Rest=View.Attackers.AddDefaulted_GetRef();
        Rest.Name=FString::Printf(TEXT("其他 %d 个攻击者"),Attackers.Num()-Shown);
        Rest.Amount=FString::Printf(TEXT("%lld"),HudWholePoints(RestP2,true));
        Rest.Share=TallyPercent(RestP2);
        Rest.HealthShare=TallyShare(bLedger?RestHealthP2:RestP2);
        Rest.ShieldShare=bLedger?TallyShare(RestShieldP2):0.f;
    }
    if(bComposition)
    {
        // 致命 · the skill · each build card (one per copy), icons first.
        const FString Skill=DamageSourceName(Content,Recap.FatalSource);
        TArray<FString> Parts={FString(TEXT("致命")),Skill};
        TArray<FRecapNode>& Nodes=View.Chains.AddDefaulted_GetRef().Nodes;
        Nodes.Add(HudRecapNode(ERecapNode::Tag,ERecapLink::None,TEXT("致命")));
        Nodes.Add(HudRecapNode(ERecapNode::Source,ERecapLink::Gap,FString(),HudDamageSourceIcon(Content,Recap.FatalSource),Skill));
        for(const FName Card:Recap.FatalCards)
        {
            FString Name=ContentName(Content,Card.ToString());
            if(Name.IsEmpty()){Name=Card.ToString();}
            Parts.Add(Name);
            Nodes.Add(HudRecapNode(ERecapNode::Source,ERecapLink::Gap,FString(),ContentIconId(Content,Card.ToString()),Name));
        }
        View.Rows.Add(FString::Join(Parts,TEXT(" · ")));
        // The panel's composition row: the fatal skill, its cards with their copies counted (×N), the extra ones as +N.
        FDeathAttackerRow& Composed=View.Attackers.AddDefaulted_GetRef();
        Composed.bComposition=true;Composed.bFatal=true;Composed.Name=Skill;Composed.Tag=TEXT("致命");
        FillCallout(Composed,Recap.FatalSource,Recap.FatalCards,Recap.FatalRecipe);
        if(!Recap.FatalRecipe.IsNone())
        {
            Composed.Recipe=ContentName(Content,Recap.FatalRecipe.ToString());
            if(Composed.Recipe.IsEmpty()){Composed.Recipe=Recap.FatalRecipe.ToString();}
        }
        TArray<TPair<FString,int32>> Copies;
        for(const FName CardId:Recap.FatalCards)
        {
            FString CardName=ContentName(Content,CardId.ToString());
            if(CardName.IsEmpty()){CardName=CardId.ToString();}
            if(TPair<FString,int32>* Seen=Copies.FindByPredicate([&CardName](const TPair<FString,int32>& Each){return Each.Key==CardName;})){++Seen->Value;}
            else{Copies.Add({CardName,1});}
        }
        for(const TPair<FString,int32>& Copy:Copies){Composed.Moves.Add(Copy.Value>1?FString::Printf(TEXT("%s×%d"),*Copy.Key,Copy.Value):Copy.Key);}
        if(Composed.Moves.Num()>DeathAttackerMovesMax+1)
        {
            const int32 More=Composed.Moves.Num()-DeathAttackerMovesMax;
            Composed.Moves.SetNum(DeathAttackerMovesMax);
            Composed.Moves.Add(FString::Printf(TEXT("+%d"),More));
        }
    }
    return View;
}
LDHUD::FDeathSourcesView LDHUD::DeathSources(const FLDDeathRecapView& Recap,const FLDOwnerState& Own,const FLDLobbyView& Lobby,const FLDDemoContentDefinitions* Content)
{
    FDeathSourcesView View;
    if(Own.LifePhase!=ELDLifePhase::Dead||Own.Match==0||Recap.Match!=Own.Match||Recap.Life!=Own.Life||Recap.WindowMs<=0){return View;}
    View.bAvailable=true;
    // One entry per attacker and what it was (lines differing only in setter or consumed state read the same).
    struct FEntry{FDeathSourceRow Row;int64 P2=0;};
    TArray<FEntry> Entries;
    for(const FLDDamageLine& Line:Recap.Lines)
    {
        if(Line.DamageP2<=0){continue;}
        // Who: the contender or monster; empty when nobody owns it (an ownerless ground, a hotspot), and the row then reads
        // as its cause alone. What: the reaction, else the ground or burn that did it, else the skill, card or basic.
        FString Who=Line.Contender.IsValid()?RosterName(Lobby,Line.Contender):!Line.MonsterId.IsNone()?ContentName(Content,Line.MonsterId.ToString()):FString();
        if(Line.Contender.IsValid()&&Who.IsEmpty()){Who=TEXT("未列名参赛者");}
        FString What=Line.Reaction!=0?HudReactionTerm(Line.Reaction):FString();
        if(What.IsEmpty()&&Line.Ground>0&&Line.Ground<UE_ARRAY_COUNT(LDTerms::GroundNames)){What=LDTerms::GroundNames[Line.Ground];}
        if(What.IsEmpty()&&Line.bBurn){What=LDTerms::Burn;}
        if(What.IsEmpty()&&Line.Source.Kind!=ELDCombatSourceKind::None){What=DamageSourceName(Content,Line.Source);}
        if(Who.IsEmpty()&&What.IsEmpty()){What=TEXT("其他来源");}
        FEntry* Same=Entries.FindByPredicate([&Who,&What](const FEntry& Each){return Each.Row.Who==Who&&Each.Row.What==What;});
        if(!Same)
        {
            Same=&Entries.AddDefaulted_GetRef();
            Same->Row.Who=Who;Same->Row.What=What;
            Same->Row.Seat=Line.Contender.IsValid()?SeatOf(Lobby,Line.Contender):INDEX_NONE;
            Same->Row.bCamp=!Line.Contender.IsValid()&&!Line.MonsterId.IsNone();
            Same->Row.bBasic=Line.Reaction==0&&Line.Source.Kind==ELDCombatSourceKind::Basic&&Line.Source.DefinitionId.IsNone();
        }
        Same->P2+=Line.DamageP2;
    }
    Entries.StableSort([](const FEntry& A,const FEntry& B){return A.P2>B.P2;});
    const int64 Top=Entries.IsEmpty()?0:Entries[0].P2;
    for(int32 Index=0;Index<FMath::Min(Entries.Num(),DeathSourcesMax);++Index)
    {
        FDeathSourceRow Row=Entries[Index].Row;
        Row.Amount=FString::Printf(TEXT("%lld"),HudWholePoints(Entries[Index].P2,true));
        Row.Share=Top>0?float(FMath::Clamp(double(Entries[Index].P2)/double(Top),0.,1.)):0.f;
        View.Rows.Add(MoveTemp(Row));
    }
    return View;
}
namespace
{
// One damage list (largest first) as the result page's rows: at most DamageSummarySourcesMax cells, the last summing what
// does not fit together with ExtraRestP2 (sources the sender already summed). bOwn picks the heading's wording.
LDHUD::FDamageListView HudDamageShares(const TArray<FLDDamageLine>& Lines,int64 ExtraRestP2,const FLDDemoContentDefinitions* Content,bool bOwn);
}

LDHUD::FDamageListView LDHUD::DamageSummary(const FLDDamageSummaryView& Summary,const FLDResultView& Result,const FLDDemoContentDefinitions* Content)
{
    if(!Result.ResultId.IsValid()||Summary.ResultId!=Result.ResultId||Summary.Match!=Result.Generation){return FDamageListView();}
    return HudDamageShares(Summary.Lines,0,Content,true);
}

LDHUD::FDamageListView LDHUD::SeatDamageSummary(const FLDDamageSummaryView& Summary,const FLDResultView& Result,const FGuid& Contender,
    const FLDDemoContentDefinitions* Content)
{
    if(!Result.ResultId.IsValid()||Summary.ResultId!=Result.ResultId||Summary.Match!=Result.Generation||!Contender.IsValid()){return FDamageListView();}
    const FLDSeatDamageView* Seat=Summary.Seats.FindByPredicate([&Contender](const FLDSeatDamageView& Each){return Each.Contender==Contender;});
    if(!Seat||!Seat->bAvailable){return FDamageListView();}
    return HudDamageShares(Seat->Lines,Seat->RestP2,Content,false);
}

namespace
{
LDHUD::FDamageListView HudDamageShares(const TArray<FLDDamageLine>& Lines,int64 ExtraRestP2,const FLDDemoContentDefinitions* Content,bool bOwn)
{
    using namespace LDHUD;
    FDamageListView View;
    View.bAvailable=true;
    if(Lines.IsEmpty()&&ExtraRestP2<=0){return View;}
    int64 AllP2=FMath::Max<int64>(0,ExtraRestP2),RestP2=AllP2;
    for(const FLDDamageLine& Line:Lines){AllP2+=Line.DamageP2;}
    const int32 Cells=Lines.Num()+(RestP2>0?1:0);
    const int32 Shown=Cells>DamageSummarySourcesMax?DamageSummarySourcesMax-1:Lines.Num();
    for(int32 Index=0;Index<Lines.Num();++Index)
    {
        const FLDDamageLine& Line=Lines[Index];
        if(Index<Shown)
        {
            const FString SourceName=DamageSourceName(Content,Line.Source);
            View.Rows.Add(HudDamageEntry(SourceName,Line.DamageP2));
            FDamageShareRow& Share=View.Shares.AddDefaulted_GetRef();
            Share.Name=SourceName;
            Share.Share=AllP2>0?float(FMath::Clamp(double(Line.DamageP2)/double(AllP2),0.,1.)):0.f;
            Share.PercentText=FString::Printf(TEXT("%.0f%%"),Share.Share*100.f);
            Share.Glyph=IconGlyph(SourceName);
            if(Line.Source.Kind==ELDCombatSourceKind::Innate&&Line.Source.DefinitionId==TEXT("dash"))
            {
                Share.IconId=LDUIIcons::Dash;
                Share.Kind=2;
            }
            else if(Line.Source.Kind==ELDCombatSourceKind::Innate)
            {
                Share.Kind=0;
            }
            else if(Line.Source.DefinitionId.ToString().StartsWith(TEXT("card_")))
            {
                Share.IconId=ContentIconId(Content,Line.Source.DefinitionId.ToString());
                Share.Kind=3;
            }
            else if(!Line.Source.DefinitionId.IsNone())
            {
                Share.IconId=ContentIconId(Content,Line.Source.DefinitionId.ToString());
                Share.Kind=1;
            }
            else
            {
                Share.Kind=4;
            }
        }
        else{RestP2+=Line.DamageP2;}
    }
    if(RestP2>0)
    {
        View.Rows.Add(HudDamageEntry(TEXT("其他"),RestP2));
        FDamageShareRow& Share=View.Shares.AddDefaulted_GetRef();
        Share.Name=TEXT("其他");
        Share.Share=AllP2>0?float(FMath::Clamp(double(RestP2)/double(AllP2),0.,1.)):0.f;
        Share.PercentText=FString::Printf(TEXT("%.0f%%"),Share.Share*100.f);
        Share.Glyph=TEXT("其");
        Share.Kind=4;
    }
    const int64 Whole=HudWholePoints(AllP2,true);
    View.Heading=bOwn?FString::Printf(TEXT("你造成的伤害 %lld"),Whole):FString::Printf(TEXT("造成的伤害 %lld"),Whole);
    return View;
}
}

FString LDHUD::ChainStepName(const FLDDemoContentDefinitions* Content,FName Step)
{
    const FString Id=Step.ToString();
    if(Step==LDChain::KillStep()){return TEXT("击杀");}
    if(Id==TEXT("basic")){return LDTerms::BasicAttack;}
    if(Id.StartsWith(TEXT("reaction_")))
    {
        for(uint8 Index=1;Index<LDCombatReactionCount;++Index)
        {
            if(LDTerms::ReactionTerm(Index).IsEmpty()){continue;}
            if(LDChain::ReactionStep(LDCombatElements::ReactionName(ELDCombatReaction(Index)))==Step){return LDTerms::ReactionTerm(Index);}
        }
        return Id;
    }
    if(Id.StartsWith(TEXT("ground_")))
    {
        for(uint8 Index=1;Index<UE_ARRAY_COUNT(LDTerms::GroundNames);++Index)
        {
            if(LDChain::GroundStep(LDCombatElements::GroundName(ELDGroundStateKind(Index)))==Step){return LDTerms::GroundNames[Index];}
        }
        return Id;
    }
    return ContentName(Content,Id);
}
FString LDHUD::ChainKeyText(const FLDDemoContentDefinitions* Content,const TArray<FName>& Key)
{
    return FString::JoinBy(Key,TEXT(" → "),[Content](FName Step){return ChainStepName(Content,Step);});
}
FString LDHUD::ControlStatusBadge(TConstArrayView<FLDCombatStatusView> Statuses,uint8 ControlMask)
{
    int32 BestPriority=0;
    FString Best;
    for(const FLDCombatStatusView& Status:Statuses)
    {
        // A taunt also stops the dash (LDControl::TauntBlocks) though its projection names move and cast only.
        const uint8 Blocks=Status.ControlBlocks|(Status.StatusId==uint8(ELDDemoStatusId::Taunt)?uint8(ELDCombatControlBlock::Displacement):uint8(0));
        if((Blocks&ControlMask)==0){continue;}
        int32 Priority=1;
        FString Label=TEXT("禁");
        switch(static_cast<ELDDemoStatusId>(Status.StatusId))
        {
        case ELDDemoStatusId::Stun: Priority=6; Label=TEXT("眩晕"); break;
        case ELDDemoStatusId::Taunt: Priority=5; Label=TEXT("嘲讽"); break;
        case ELDDemoStatusId::Knockback: Priority=4; Label=TEXT("击退"); break;
        case ELDDemoStatusId::Silence: Priority=3; Label=TEXT("沉默"); break;
        case ELDDemoStatusId::Root: Priority=3; Label=TEXT("定身"); break;
        case ELDDemoStatusId::Disarm: Priority=2; Label=TEXT("缴械"); break;
        default: break;
        }
        if(Priority>BestPriority){BestPriority=Priority;Best=MoveTemp(Label);}
    }
    return Best;
}

LDHUD::FActionView LDHUD::Action(const FActionInput& Input,const FActionContext& Context)
{
    FActionView View;
    View.Slot=Input.Slot;View.Key=Context.KeyLabel;
    const bool bLearned=Input.Slot==EActionSlot::Q||Input.Slot==EActionSlot::W||Input.Slot==EActionSlot::E;
    View.Name=!Input.bHasSource?(bLearned?FString():FString(LDTerms::Dash)+TEXT("不可用")):Input.Name;
    // Only a current own context may send; a predicted execution failure never suppresses the intent itself.
    View.bCanSubmitIntent=Context.bOwnContext&&Input.bProjected&&Context.bPlaying&&Context.bAlive&&!Context.bInputCaptured;
    FString State;
    auto Block=[&View,&State](uint32 Flag,const FString& Text){View.ExecutionBlocks|=Flag;if(State.IsEmpty()){State=Text;}};
    if(!Context.bOwnContext||!Input.bProjected){Block(ActionUnsynced,TEXT("未同步"));}
    if(!Context.bPlaying){Block(ActionNotPlaying,TEXT("对局未进行"));}
    else if(!Context.bAlive){Block(ActionDead,LDTerms::Dead);}
    if(Input.bProjected&&!Input.bHasSource){Block(ActionEmpty,bLearned?FString():FString(LDTerms::Dash)+TEXT("不可用"));}
    const bool bActive=Input.bProjected&&Input.bHasSource;
    // A charged skill shows its ready charges on the face and cools only while none is ready, toward the next one.
    const int32 Charges=FMath::Max(Input.Charges,1);
    const int32 ChargesReady=Context.bClock?LDCombatSourceRules::ChargesReady(Input.ReadyAtMs,Context.NowMs,Charges,Input.CooldownMs):0;
    if(bActive&&Charges>1&&Context.bClock){View.Charges=FString::FromInt(ChargesReady);}
    // blink_back: inside the window the cooling key dashes back for free, so it reads ready.
    // Like the server, only while no charge is ready and the real cooldown runs; otherwise the press is a normal cast.
    const bool bBlink=bActive&&Context.bClock&&Input.BlinkUntilMs>Context.NowMs&&Input.ReadyAtMs>Context.NowMs&&ChargesReady<=0;
    if(bActive&&Input.ReadyAtMs>0&&!bBlink)
    {
        if(!Context.bClock){Block(ActionUnsynced,TEXT("冷却时间同步中"));}
        else if(Input.ReadyAtMs>Context.NowMs&&ChargesReady<=0)
        {
            View.CooldownRemainingMs=FMath::Max<int64>(1,Input.ReadyAtMs-Context.NowMs-int64(Charges-1)*Input.CooldownMs);
            View.CooldownFraction=Input.CooldownMs>0?float(FMath::Clamp(double(View.CooldownRemainingMs)/double(Input.CooldownMs),0.,1.)):1.f;
            // 分期: the extra cooldown is owed first, so it is the part of the remainder that runs down first.
            if(Input.InstallmentMs>0&&Input.CooldownMs>0&&Charges<=1)
            {
                const int64 ExtraLeft=FMath::Max<int64>(0,View.CooldownRemainingMs-(Input.CooldownMs-Input.InstallmentMs));
                View.InstallmentFraction=float(FMath::Clamp(double(ExtraLeft)/double(Input.CooldownMs),0.,1.));
            }
            Block(ActionCooldown,TEXT("冷却 ")+TenthsUp(View.CooldownRemainingMs));
        }
    }
    if(bActive&&Input.bControlled)
    {
        Block(ActionControlled,Input.ControlLabel.IsEmpty()?FString(TEXT("受控制无法使用")):FString::Printf(TEXT("%s无法使用"),*Input.ControlLabel));
        View.LockBadge=Input.ControlLabel.IsEmpty()?(Input.Slot==EActionSlot::Dash?FString(TEXT("定身")):FString(TEXT("禁"))):Input.ControlLabel;
    }
    if(bActive&&!bBlink&&Context.bMomentumKnown&&Input.MomentumCostP2>Context.MomentumP2)
    {
        Block(ActionMomentum,LDTerms::MomentumShort());
        // The gap rounds up, so a slot never reads one point closer than it is.
        View.Gap=FString::Printf(TEXT("差%lld"),(Input.MomentumCostP2-FMath::Max<int64>(Context.MomentumP2,0)+99)/100);
    }
    if(Input.bProjected&&!Input.ServerBlock.IsEmpty()){Block(ActionServer,Input.ServerBlock);}
    const bool bPhaseLocked=!Context.bPlaying
        ||Input.ServerReject==ELDCombatReject::NotStarted
        ||Input.ServerReject==ELDCombatReject::MatchClosed;
    if(View.LockBadge.IsEmpty()&&bActive&&Context.bOwnContext&&Context.bAlive
        &&!(View.ExecutionBlocks&ActionUnsynced)&&bPhaseLocked)
    {
        View.LockBadge=TEXT("禁");
    }
    View.State=State.IsEmpty()?FString(bBlink?TEXT("可冲回"):TEXT("就绪")):State;
    View.Countdown=CooldownText(View.CooldownRemainingMs);
    if(bActive&&Input.MomentumCostP2>0){View.Cost=FString::Printf(TEXT("%lld"),HudWholePoints(Input.MomentumCostP2,false));}
    if(Input.bHasSource&&!Input.Name.IsEmpty()){View.Glyph=Input.Name.Left(1);}
    if(Input.bHasSource){View.IconId=Input.IconId;}
    View.bQuickWitArc=bActive&&bLearned&&Context.bOwnContext&&Context.bClock&&Input.QuickWitUntilMs>Context.NowMs;
    return View;
}
namespace { FString HudMeters(double Cm); }
namespace
{
// A slot popup's lead: the key, then the state unless the slot is simply ready.
TArray<FString> HudActionHead(const LDHUD::FActionView& View)
{
    TArray<FString> Parts;
    if(!View.Key.IsEmpty()){Parts.Add(FString::Printf(TEXT("[%s]"),*View.Key));}
    // 就绪 is the default, and a state that repeats the name (空槽) says nothing new.
    if(View.State!=TEXT("就绪")&&View.State!=View.Name){Parts.Add(View.State);}
    return Parts;
}
}
LDHUD::FActionDetailView LDHUD::ActionDetail(const FActionView& View,const FActionInput& Input,const FActionContext& Context,const FLDDemoContentDefinitions* Content)
{
    FActionDetailView Detail;
    Detail.Name=View.Name;
    Detail.Summary=FString::Join(HudActionHead(View),TEXT(" · "));
    const bool bLearned=Input.Slot==EActionSlot::Q||Input.Slot==EActionSlot::W||Input.Slot==EActionSlot::E;
    const bool bDash=Input.Slot==EActionSlot::Dash;
    TArray<FString> Lines;
    if(bDash&&Input.bHasSource)
    {Lines.Add(FString::Printf(TEXT("%s %s 米"),LDTerms::Dash,*HudMeters(Input.RangeCm)));}
    else if(bLearned&&Input.bHasSource)
    {
        // #147/#198: the same card as the growth panel, with this level's numbers and stats.
        FCardStats SlotStats=Context.Card;SlotStats.DamageFactorBp=Input.DamageFactorBp;
        const FActiveCardView Card=ActiveCard(Input.DefinitionId,Content,SlotStats,Input.NextCooldownMs);
        if(Card.bKnown)
        {
            Lines.Add(Card.SentencePlain);
            Lines.Add(FString());
            Lines.Add(Card.Target);
            Lines.Add(Card.Cost);
        }
        else if(Content){Lines.Add(Card.SentencePlain);}
    }
    else if(bLearned&&Input.bProjected)
    {
        // UI-11: a locked slot names the rest that opens it.
        if(Context.UnlockRest>0){Lines.Add(FString::Printf(TEXT("R%d 休息时解锁这个技能槽"),Context.UnlockRest));}
    }
    Detail.Body=FString::Join(Lines,TEXT("\n"));
    return Detail;
}
LDHUD::EActionLook LDHUD::ActionLook(const FActionView& View,bool bArmed)
{
    const uint32 Blocks=View.ExecutionBlocks;
    if(Blocks&(ActionUnsynced|ActionNotPlaying|ActionDead)){return EActionLook::Blocked;}
    if(Blocks&ActionEmpty){return EActionLook::Empty;}
    if(bArmed){return EActionLook::Armed;}
    if(Blocks&ActionControlled){return EActionLook::Controlled;}
    if(Blocks&ActionCooldown){return EActionLook::Cooling;}
    if(Blocks&ActionMomentum){return EActionLook::MomentumShort;}
    if(Blocks&ActionServer){return EActionLook::Blocked;}
    return EActionLook::Ready;
}
LDHUD::FSlotFace LDHUD::SlotFace(const FActionView& View,const FString& UnopenedRest,double GapShakeAge)
{
    FSlotFace Face;
    const bool bCooling=View.CooldownRemainingMs>0&&!View.Countdown.IsEmpty();
    if(!View.LockBadge.IsEmpty())
    {
        Face.Centre=ESlotCentre::Control;Face.CentreText=View.LockBadge;
        if(bCooling){Face.EdgeSeconds=View.Countdown;}
    }
    else if(bCooling){Face.Centre=ESlotCentre::Cooldown;Face.CentreText=View.Countdown;}
    else if(!UnopenedRest.IsEmpty()){Face.Centre=ESlotCentre::Unopened;Face.CentreText=UnopenedRest;}
    const bool bShort=!bCooling&&(View.ExecutionBlocks&ActionMomentum)!=0;
    Face.bDimmed=bShort;
    if(bShort&&!View.Gap.IsEmpty()&&GapShakeAge>=0.&&GapShakeAge<SlotRefusalShakeSeconds)
    {Face.Corner=ESlotCorner::Gap;Face.CornerText=View.Gap;}
    else if(!View.Cost.IsEmpty()){Face.Corner=bShort?ESlotCorner::CostShort:ESlotCorner::Cost;Face.CornerText=View.Cost;}
    return Face;
}
LDHUD::FSlotFaceLayout LDHUD::SlotFaceLayout(float FaceSide,float Rule)
{
    // The corner badges' inset and side, the cost corner's reach (差NN at the small type) and the gap kept round the centre.
    constexpr double SlotInsetPx=2.,SlotBadgePx=22.,SlotCostW=44.,SlotCostH=22.,SlotZoneGap=1.;
    const double Side=FaceSide;
    FSlotFaceLayout Layout;
    Layout.Element=FBox2D(FVector2D(SlotInsetPx,SlotInsetPx),FVector2D(SlotInsetPx+SlotBadgePx,SlotInsetPx+SlotBadgePx));
    Layout.Charge=FBox2D(FVector2D(Side-SlotInsetPx-SlotBadgePx,SlotInsetPx),FVector2D(Side-SlotInsetPx,SlotInsetPx+SlotBadgePx));
    // Half the face a side, beside the cost (VISION_AND_UI: the main card is what tells two skills of one delivery apart).
    const double EmblemSide=Side-SlotCostW;
    Layout.Emblem=FBox2D(FVector2D(0.,Side-EmblemSide),FVector2D(EmblemSide,Side));
    Layout.Cost=FBox2D(FVector2D(Side-SlotCostW,Side-SlotCostH),FVector2D(Side,Side));
    Layout.Centre=FBox2D(FVector2D(SlotInsetPx,SlotInsetPx+SlotBadgePx+SlotZoneGap),
        FVector2D(Side-SlotInsetPx,FMath::Min(Side-SlotInsetPx-SlotBadgePx,Side-SlotCostH)-SlotZoneGap));
    const double Above=double(Rule)+DashCancelCapsuleGap;
    Layout.DashCancelCapsule=FBox2D(FVector2D(Side*.5-DashCancelCapsuleW*.5,-Above-DashCancelCapsuleH),
        FVector2D(Side*.5+DashCancelCapsuleW*.5,-Above));
    return Layout;
}

LDHUD::FObservedCard LDHUD::ObservedCard(const FLDObservedUnitView& Unit,const FString& ContenderName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec)
{
    FObservedCard Card;
    const bool bContender=Unit.Kind==ELDObservedUnitKind::Contender;
    if(bContender)
    {
        Card.Name=ContenderName.IsEmpty()?FString(TEXT("未列名参赛者")):ContenderName;Card.Level=Unit.Level;
        Card.Title=FString::Printf(TEXT("%s · 等级 %d"),*Card.Name,Unit.Level);
    }
    else{Card.Title=CreatureName(Content,Unit.CreatureId);Card.Name=Card.Title;}
    Card.Health=ResourceP2(LDTerms::Health,Unit.Health.CurrentP2,Unit.Health.MaxP2,true);
    if(Card.Health.bKnown){Card.Shield=float(Unit.ShieldBar)/float(LDObservation::ShieldBarFull);}
    Card.CueFlags=Unit.CueFlags;
    if(bContender)
    {
        for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
        {
            if((Unit.MilestoneTopMask&(1u<<Index))!=0){Card.TopMilestones.Add(MilestoneName(ELDMilestoneStat(Index),LDMilestones::TopTier));}
        }
    }
    Card.bMomentum=(Unit.AuthorizedFieldMask&LDObservation::Momentum)!=0;
    if(Card.bMomentum)
    {
        // The public bar is a 0..255 fraction: the card shows its share.
        Card.Momentum.bKnown=true;
        Card.Momentum.Fraction=float(Unit.MomentumBar)/float(LDObservation::MomentumBarFull);
        Card.Momentum.Text=FString::Printf(TEXT("%s %d%%"),LDTerms::Momentum,FMath::RoundToInt(Card.Momentum.Fraction*100.f));
        // Auto-empower: the kind of the empowered action its next host action would be.
        static const TCHAR* Kinds[]={TEXT(""),TEXT("拳"),TEXT("攻"),TEXT("守"),TEXT("动"),TEXT("阵")};
        if(Unit.EmpowerReady>0&&Unit.EmpowerReady<UE_ARRAY_COUNT(Kinds))
        {Card.Momentum.Text+=FString::Printf(TEXT(" · 强化就绪（%s）"),Kinds[Unit.EmpowerReady]);}
    }
    FString Statuses;
    for(const FLDObservedStatus& Status:Unit.Statuses)
    {
        const FString Name=StatusName(Content,Status.StatusId);
        FString Part=Name;
        if(Status.Stacks>1){Part+=FString::Printf(TEXT(" ×%d"),Status.Stacks);}
        if(Status.ExpiresAtServerMs>0){Part+=TEXT(" ")+TenthsUp(int64(FMath::RoundToDouble(double(Status.ExpiresAtServerMs)-SampledAtServerSec*1000.)));}
        Statuses+=(Statuses.IsEmpty()?TEXT(""):TEXT(" · "))+Part;
        FObservedCard::FStatusChip& Chip=Card.StatusChips.AddDefaulted_GetRef();
        Chip.IconId=StatusIconId(Content,Status.StatusId);Chip.Glyph=IconGlyph(Name);Chip.Tip=Part;
        Chip.bPositive=StatusIsPositive(Status.StatusId);Chip.Stacks=Status.Stacks;
        Chip.bControl=StatusIsHardControl(Status.StatusId);
        Chip.StatusId=Status.StatusId;
        if(Status.ExpiresAtServerMs>0){Chip.RemainingMs=FMath::Max<int64>(0,int64(FMath::RoundToDouble(double(Status.ExpiresAtServerMs)-SampledAtServerSec*1000.)));}
    }
    Card.Statuses=Statuses.IsEmpty()?FString():TEXT("状态：")+Statuses;
    Card.bActives=bContender&&(Unit.AuthorizedFieldMask&LDObservation::Actives)!=0;
    for(int32 Index=0;Card.bActives&&Index<3;++Index)
    {
        FObservedCard::FActiveChip& Chip=Card.Actives[Index];
        Chip.Key=SlotKey(uint8(Index));
        const uint8 Id=Unit.Actives.Abilities[Index];
        Chip.bEmpty=Id==0;
        Chip.Name=Chip.bEmpty?FString():AbilityName(Content,Id);
        if(!Chip.bEmpty&&Content)
        {
            if(const auto* Ability=Content->Abilities.FindByPredicate([Id](const FLDDemoAbilityDefinition& A){return A.NativeId==Id;}))
            {Chip.IconId=ContentIconId(Content,Ability->Id);}
        }
        const uint8 Packed=Chip.bEmpty?0:Unit.Actives.Elements[Index];
        Chip.Element=uint8(LDCastLook::MainElement(Packed));
        if(Chip.Element!=0)
        {
            Chip.Elements=ElementName(LDCastLook::MainElement(Packed));
            for(const ELDDemoElement Minor:LDCastLook::Accents(Packed)){Chip.Elements+=TEXT("/")+ElementName(Minor);}
        }
    }
    return Card;
}
FString LDHUD::ObservedUnit(const FLDObservedUnitView& Unit,const FString& ContenderName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec)
{
    const FObservedCard Card=ObservedCard(Unit,ContenderName,Content,SampledAtServerSec);
    FString Text=Card.Title+TEXT("\n")+Card.Health.Text;
    if(Card.bMomentum){Text+=TEXT(" · ")+Card.Momentum.Text;}
    if(!Card.Statuses.IsEmpty()){Text+=TEXT("\n")+Card.Statuses;}
    if(Card.bActives)
    {
        Text+=TEXT("\n技能：");
        for(int32 Index=0;Index<3;++Index)
        {
            const FObservedCard::FActiveChip& Chip=Card.Actives[Index];
            Text+=(Index?TEXT(" · "):TEXT(""))+Chip.Key+(Chip.Name.IsEmpty()?FString():TEXT(" ")+Chip.Name);
        }
    }
    return Text;
}
TArray<LDHUD::FObservedCard::FStatusChip> LDHUD::FoldStatusChips(TConstArrayView<FObservedCard::FStatusChip> Chips,int32 MaxShown)
{
    TArray<FObservedCard::FStatusChip> Ordered;Ordered.Reserve(Chips.Num());
    // Hard controls first and never folded, then the other harmful statuses, then the helpful ones.
    int32 Controls=0;
    for(const FObservedCard::FStatusChip& Chip:Chips){if(Chip.bControl){Ordered.Add(Chip);++Controls;}}
    for(const FObservedCard::FStatusChip& Chip:Chips){if(!Chip.bControl&&!Chip.bPositive){Ordered.Add(Chip);}}
    for(const FObservedCard::FStatusChip& Chip:Chips){if(!Chip.bControl&&Chip.bPositive){Ordered.Add(Chip);}}
    MaxShown=FMath::Max(1,MaxShown);
    if(Ordered.Num()<=MaxShown){return Ordered;}
    const int32 Kept=FMath::Max(MaxShown-1,Controls);
    if(Kept>=Ordered.Num()){return Ordered;}
    TArray<FObservedCard::FStatusChip> Shown(Ordered.GetData(),Kept);
    FObservedCard::FStatusChip Fold;
    Fold.bFolded=true;Fold.bPositive=true;
    Fold.Glyph=FString::Printf(TEXT("+%d"),Ordered.Num()-Kept);
    for(int32 Index=Kept;Index<Ordered.Num();++Index)
    {
        Fold.Tip+=(Fold.Tip.IsEmpty()?TEXT(""):TEXT("\n"))+Ordered[Index].Tip;
        Fold.bPositive&=Ordered[Index].bPositive;
    }
    Shown.Add(MoveTemp(Fold));
    return Shown;
}
TArray<LDHUD::FObservedCard::FStatusChip> LDHUD::KeyStatusChips(const FObservedCard& Card,int32 MaxShown)
{
    using FChip=FObservedCard::FStatusChip;
    TArray<FChip> Key,Rest;
    int32 Controls=0;
    for(const FChip& Chip:Card.StatusChips){if(Chip.bControl){Key.Add(Chip);++Controls;}}
    for(const FChip& Chip:Card.StatusChips)
    {
        if(Chip.bControl){continue;}
        const bool bProtection=Chip.StatusId==uint8(ELDDemoStatusId::Braced)||Chip.StatusId==uint8(ELDDemoStatusId::RespawnProtection);
        (bProtection?Key:Rest).Add(Chip);
    }
    const auto Cue=[&Key,&Card](uint16 Flag,const TCHAR* Name,const TCHAR* Glyph)
    {
        if((Card.CueFlags&Flag)==0){return;}
        FChip& Chip=Key.AddDefaulted_GetRef();
        Chip.Glyph=Glyph;Chip.Tip=Name;Chip.bPositive=true;
    };
    Cue(LDObservation::ControlImmune,TEXT("免控"),TEXT("免"));
    Cue(LDObservation::PushSteady,TEXT("站稳"),TEXT("稳"));
    Cue(LDObservation::ProtoAgencyGuard,TEXT("急眼了"),TEXT("急"));
    const int32 Kept=FMath::Min(Key.Num(),FMath::Max(FMath::Max(MaxShown,0),Controls));
    TArray<FChip> Shown(Key.GetData(),Kept);
    TArray<FChip> Folded(Key.GetData()+Kept,Key.Num()-Kept);
    Folded.Append(Rest);
    if(!Folded.IsEmpty())
    {
        FChip Fold;
        Fold.bFolded=true;Fold.bPositive=true;
        Fold.Glyph=FString::Printf(TEXT("+%d"),Folded.Num());
        for(const FChip& Chip:Folded)
        {
            Fold.Tip+=(Fold.Tip.IsEmpty()?TEXT(""):TEXT("\n"))+Chip.Tip;
            Fold.bPositive&=Chip.bPositive;
        }
        Shown.Add(MoveTemp(Fold));
    }
    return Shown;
}
LDHUD::FTopStack LDHUD::TopStack(bool bSpine,float SafeTop)
{
    FTopStack Stack;
    Stack.SpineTop=SafeTop;
    Stack.SpineBottom=bSpine?SafeTop+LDHUDStyle::TopSpineH:SafeTop;
    Stack.CardTop=bSpine?Stack.SpineBottom+LDHUDStyle::TopRowGap:SafeTop;
    Stack.CardBottom=Stack.CardTop+LDHUDStyle::TopCardH;
    return Stack;
}
namespace
{
float CoveredArea(const FBox2D& Box,TConstArrayView<FBox2D> Avoid)
{
    float Sum=0.f;
    for(const FBox2D& Other:Avoid)
    {
        if(!Other.bIsValid){continue;}
        const float W=FMath::Min(Box.Max.X,Other.Max.X)-FMath::Max(Box.Min.X,Other.Min.X);
        const float H=FMath::Min(Box.Max.Y,Other.Max.Y)-FMath::Max(Box.Min.Y,Other.Min.Y);
        if(W>0.f&&H>0.f){Sum+=W*H;}
    }
    return Sum;
}
FVector2D KeepOnScreen(FVector2D TopLeft,const FVector2D& Size,const FVector2D& Screen,float Edge)
{
    TopLeft.X=FMath::Clamp(TopLeft.X,Edge,FMath::Max(Edge,Screen.X-Edge-Size.X));
    TopLeft.Y=FMath::Clamp(TopLeft.Y,Edge,FMath::Max(Edge,Screen.Y-Edge-Size.Y));
    return TopLeft;
}
}
LDHUD::FExplainPlace LDHUD::PlaceExplanation(const FBox2D& Source,const FVector2D& Size,const FVector2D& Screen,TConstArrayView<FBox2D> Avoid,
    float Gap,float Edge,const FVector2D& Dock)
{
    const FVector2D Mid=Source.GetCenter();
    const FVector2D Wanted[]={
        {Mid.X-Size.X*.5f,Source.Min.Y-Gap-Size.Y},
        {Mid.X-Size.X*.5f,Source.Max.Y+Gap},
        {Source.Max.X+Gap,Mid.Y-Size.Y*.5f},
        {Source.Min.X-Gap-Size.X,Mid.Y-Size.Y*.5f},
    };
    TArray<FBox2D,TInlineAllocator<16>> Blocked(Avoid.GetData(),Avoid.Num());
    if(Source.bIsValid){Blocked.Add(Source);}
    FExplainPlace Best;float BestArea=TNumericLimits<float>::Max();
    const auto Try=[&](const FVector2D& TopLeft,bool bDock)
    {
        const float Area=CoveredArea(FBox2D(TopLeft,TopLeft+Size),Blocked);
        if(Area<BestArea){BestArea=Area;Best.TopLeft=TopLeft;Best.bDocked=bDock;}
        return Area<=0.f;
    };
    for(const FVector2D& Candidate:Wanted){if(Try(KeepOnScreen(Candidate,Size,Screen,Edge),false)){return Best;}}
    if(Try(KeepOnScreen(Dock,Size,Screen,Edge),true)){return Best;}
    Best.bCovers=true;
    return Best;
}
FVector2D LDHUD::AvoidingCentre(const FVector2D& Wanted,const FVector2D& HalfExtent,const FVector2D& Screen,TConstArrayView<FBox2D> Avoid,
    float Edge,float Step)
{
    const FVector2D Lo(Edge+HalfExtent.X,Edge+HalfExtent.Y);
    const FVector2D Hi(FMath::Max(Lo.X,Screen.X-Edge-HalfExtent.X),FMath::Max(Lo.Y,Screen.Y-Edge-HalfExtent.Y));
    const auto Clamp=[&](const FVector2D& P){return FVector2D(FMath::Clamp(P.X,Lo.X,Hi.X),FMath::Clamp(P.Y,Lo.Y,Hi.Y));};
    const FVector2D Start=Clamp(Wanted);
    const auto Clear=[&](const FVector2D& C){return CoveredArea(FBox2D(C-HalfExtent,C+HalfExtent),Avoid)<=0.f;};
    if(Clear(Start)){return Start;}
    Step=FMath::Max(Step,1.f);
    const int32 Rings=FMath::CeilToInt(FMath::Max(Screen.X,Screen.Y)/Step);
    for(int32 Ring=1;Ring<=Rings;++Ring)
    {
        const float Radius=Ring*Step;
        // Points on the ring roughly every Step, the nearest clear one wins (ties: the earlier angle).
        const int32 Points=FMath::Max(8,FMath::CeilToInt(2.f*PI*Radius/Step));
        for(int32 Point=0;Point<Points;++Point)
        {
            const float Angle=2.f*PI*Point/Points;
            const FVector2D C=Start+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Radius;
            if(C.X<Lo.X||C.X>Hi.X||C.Y<Lo.Y||C.Y>Hi.Y){continue;}
            if(Clear(C)){return C;}
        }
    }
    return Start;
}
LDHUD::FEdgeMarkPlace LDHUD::EdgeMarkPlace(const FVector2D& To,const FVector2D& Screen,const FVector2D& ChipSize,TConstArrayView<FBox2D> Avoid,
    float Inset,float Gap)
{
    FEdgeMarkPlace Place;
    const double Reach=FMath::Min((Screen.X*.5-Inset)/FMath::Max(FMath::Abs(To.X),1e-3),(Screen.Y*.5-Inset)/FMath::Max(FMath::Abs(To.Y),1e-3));
    Place.Dir=To.GetSafeNormal();
    Place.Tip=Screen*.5+To*Reach;
    const FVector2D Half=ChipSize*.5;
    const FVector2D Wanted=Place.Tip-Place.Dir*(Gap+Half.X*FMath::Abs(Place.Dir.X)+Half.Y*FMath::Abs(Place.Dir.Y));
    // The chip with its arrow moves as one body: the box around the chip and the arrow's three vertices as drawn
    // (ULDWorldLabels: the head 14 px past the tip, the base 10 px behind it and 14 px to each side).
    const FVector2D Across(-Place.Dir.Y,Place.Dir.X);
    FBox2D Body(Wanted-Half,Wanted+Half);
    for(const FVector2D& Vertex:{Place.Tip+Place.Dir*14.,Place.Tip-Place.Dir*10.+Across*14.,Place.Tip-Place.Dir*10.-Across*14.}){Body+=Vertex;}
    const FVector2D BodyWanted=Body.GetCenter();
    const FVector2D Delta=AvoidingCentre(BodyWanted,Body.GetExtent(),Screen,Avoid,0.f,8.f)-BodyWanted;
    Place.ChipCentre=Wanted+Delta;
    Place.Tip+=Delta;
    return Place;
}
int32 LDHUD::NoticeKeepRank(uint8 Tone)
{
    // Info, Gain, Milestone, Reject, Guide, Card, Stage (ULDHUD::ENoticeTone order).
    static const int32 Ranks[]={0,1,2,3,4,0,1};
    return Tone<UE_ARRAY_COUNT(Ranks)?Ranks[Tone]:0;
}
int32 LDHUD::LaneEvictIndex(TConstArrayView<uint8> Tones,uint8 Incoming)
{
    int32 Row=INDEX_NONE;
    for(int32 Index=0;Index<Tones.Num();++Index)
    {if(Row==INDEX_NONE||NoticeKeepRank(Tones[Index])<NoticeKeepRank(Tones[Row])){Row=Index;}}
    return Row!=INDEX_NONE&&NoticeKeepRank(Tones[Row])<=NoticeKeepRank(Incoming)?Row:INDEX_NONE;
}
bool LDHUD::NoticeWaitsForCalm(uint8 Tone)
{
    // ULDHUD::ENoticeTone order: Info, Gain, Milestone, Reject, Guide, Card.
    return Tone==1||Tone==4;
}
FString LDHUD::MergeCalmNotices(TConstArrayView<FString> Lines)
{
    TArray<FString> Distinct;TArray<int32> Counts;
    for(const FString& Line:Lines)
    {
        if(Line.IsEmpty()){continue;}
        const int32 Seen=Distinct.IndexOfByKey(Line);
        if(Seen!=INDEX_NONE){++Counts[Seen];continue;}
        Distinct.Add(Line);Counts.Add(1);
    }
    TArray<FString> Parts;
    for(int32 Index=0;Index<Distinct.Num();++Index)
    {Parts.Add(Counts[Index]>1?Distinct[Index]+TEXT(" ")+LDTerms::CopiesBadge(Counts[Index]):Distinct[Index]);}
    return FString::Join(Parts,TEXT("；"));
}
bool LDHUD::LaneInCombat(const FLDCombatOwnerView* Combat,int64 BuildSafeWindowMs,int64 IdleDelayMs,int64 NowMs)
{
    if(!Combat||Combat->BuildSafeAtMs<=0){return false;}
    const int64 LastEventMs=Combat->BuildSafeAtMs-FMath::Max<int64>(BuildSafeWindowMs,0);
    return NowMs>=LastEventMs&&NowMs-LastEventMs<FMath::Max<int64>(IdleDelayMs,0);
}
bool LDHUD::NoticeIsRefusal(const FString& Text)
{
    // Not submitted (ChoicesPanel), refused by the server (没有受理) or a receipt that did not apply (没有生效).
    return Text.Contains(TEXT("没有提交"))||Text.Contains(TEXT("没有受理："))||Text.Contains(TEXT("没有生效："));
}
LDHUD::EScoreboardHold LDHUD::ScoreboardHold(bool bKeyDown,bool bInputCaptured,bool bRingActive)
{
    if(!bKeyDown||bInputCaptured){return EScoreboardHold::None;}
    return bRingActive?EScoreboardHold::ReleaseRing:EScoreboardHold::Board;
}

namespace
{
// Two-decimal text without trailing zeros; formatting only, never fed back into a rule.
FString HudDecimal(double Value)
{
    FString Text=FString::Printf(TEXT("%.2f"),Value);
    while(Text.EndsWith(TEXT("0"))){Text.LeftChopInline(1);}
    if(Text.EndsWith(TEXT("."))){Text.LeftChopInline(1);}
    return Text==TEXT("-0")?FString(TEXT("0")):Text;
}
FString HudPoints(int64 P2){return HudDecimal(double(P2)/100.);}
FString HudPercent(int64 Bp){return HudDecimal(double(Bp)/100.)+TEXT("%");}
FString HudSeconds(int64 Ms){return HudDecimal(double(Ms)/1000.)+TEXT(" 秒");}
// What one breach stack takes off a resistance: COMBAT.BreachResistRatio of it, at least COMBAT.BreachPerStack.
FString HudBreachPerStack(const FLDDemoContentParameters& P)
{
    return P.BreachResistRatioBp>0?FString::Printf(TEXT("%s（至少 %s）"),*HudPercent(P.BreachResistRatioBp),*HudPoints(P.BreachPerStackP2))
        :HudPoints(P.BreachPerStackP2);
}
FString HudRational(const FLDDemoRational& Value){return Value.Denominator>0?HudDecimal(double(Value.Numerator)/double(Value.Denominator)):FString(TEXT("?"));}
// Lengths read in metres on every screen; the rules and content keep centimetres.
FString HudMeters(double Cm){return HudDecimal(Cm/100.);}
FString HudRationalMeters(const FLDDemoRational& Cm){return Cm.Denominator>0?HudMeters(double(Cm.Numerator)/double(Cm.Denominator)):FString(TEXT("?"));}
FString HudBonusStatName(ELDDemoBonusStat Stat)
{
    switch(Stat)
    {
    case ELDDemoBonusStat::ADFlat: return LDTerms::AttackDamage;
    case ELDDemoBonusStat::APFlat: return LDTerms::AbilityPower;
    case ELDDemoBonusStat::MaxHPFlat: return LDTerms::MaxHealth();

    case ELDDemoBonusStat::ResistFlat: return LDTerms::Resist;
    case ELDDemoBonusStat::CooldownHasteFlat: return LDTerms::Haste;
    case ELDDemoBonusStat::AttackRangeCmFlat: return TEXT("攻击距离");
    case ELDDemoBonusStat::AttackSpeedBonusRatio: return LDTerms::AttackSpeed;
    case ELDDemoBonusStat::MoveSpeedBonusRatio: return LDTerms::MoveSpeed;
    case ELDDemoBonusStat::CritChanceBonusRatio: return LDTerms::CritChance();
    case ELDDemoBonusStat::ADBonusRatio: return LDTerms::AttackDamage;
    case ELDDemoBonusStat::HPRegenFlat: return LDTerms::HealthRegen();
    case ELDDemoBonusStat::APBonusRatio: return LDTerms::AbilityPower;
    case ELDDemoBonusStat::MomentumRegenFlat: return LDTerms::MomentumRegen();
    default: return FString();
    }
}
bool HudWholeMaxHP(const FLDDemoEffectDefinition& Effect)
{
    const ELDDemoEffectOp Op=Effect.GetOp();
    // The max-HP coefficient of a shield is the shield it grants; a build card's heal reads the whole maximum too.
    return Op==ELDDemoEffectOp::Shield||Op==ELDDemoEffectOp::TriggeredShield||Op==ELDDemoEffectOp::Heal;
}
FString HudScaling(const FLDDemoEffectDefinition& Effect)
{
    FString Text=HudPoints(Effect.BaseP2);
    if(Effect.ADRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.ADRatioBp)+LDTerms::AttackDamage;}
    if(Effect.APRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.APRatioBp)+LDTerms::AbilityPower;}
    // A shield reads the whole maximum; damage reads only what exceeds the character's own base and level growth.
    if(Effect.MaxHPRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.MaxHPRatioBp)+(HudWholeMaxHP(Effect)?TEXT("自身"):TEXT("自身额外"))+LDTerms::MaxHealth();}
    if(Effect.ArmorRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.ArmorRatioBp)+LDTerms::Resist;}
    if(Effect.ResistRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.ResistRatioBp)+LDTerms::Resist;}
    return Text;
}
// The cooldown cut a haste gives as a whole percent ("23%"), read off LDTactical::CooldownDurationMs over a long base; empty
// when the catalog's scale is unusable.
FString HudCooldownCut(int64 HasteP2,int64 HasteScaleP2)
{
    constexpr int64 Probe=1000000;
    int64 Ms=0;FString Error;
    if(HasteScaleP2<=0||!LDTactical::CooldownDurationMs(Probe,FMath::Max<int64>(0,HasteP2),HasteScaleP2,Ms,Error)){return FString();}
    return FString::FromInt(FMath::RoundToInt(100.*double(Probe-Ms)/double(Probe)))+TEXT("%");
}
}
int64 LDHUD::DamagePackageP2(const FLDDemoEffectDefinition& Effect,const FCardStats& Stats,bool bWholeMaxHP,bool bFactor,int64 PackageBp)
{
    // LDTactical::EvaluateDamage's raw hit before crit and resistance: the resist share enters the base truncated as the
    // release builds its template; the AD, AP and max-HP shares stay exact, the damage factor multiplies the sum, one floor.
    const int64 Resist=FMath::Max<int64>(0,Stats.ResistP2);
    const int64 BaseP2=Effect.BaseP2+(Effect.ResistRatioBp>0?Resist/10000*Effect.ResistRatioBp+Resist%10000*Effect.ResistRatioBp/10000:0);
    FString MathError;
    LDDemoContent::FCheck Check(MathError);
    LDDemoContent::FNumbers N(Check);
    LDDemoContent::FExact Sum=N.Value(BaseP2);
    const auto Share=[&](int64 RatioBp,int64 StatP2){if(RatioBp>0&&StatP2>0){Sum=N.Add(Sum,N.Mul(N.Value(StatP2),N.Value(RatioBp,10000)));}};
    Share(Effect.ADRatioBp,Stats.ADP2);
    Share(Effect.APRatioBp,Stats.APP2);
    Share(Effect.MaxHPRatioBp,bWholeMaxHP?Stats.MaxHPP2:Stats.BonusMaxHPP2);
    if(bFactor&&Stats.DamageFactorBp!=10000){Sum=N.Mul(Sum,N.Value(FMath::Max<int64>(0,Stats.DamageFactorBp),10000));}
    // The evaluator multiplies the release's package after the target's resistance; on a raw hit the order changes nothing.
    if(PackageBp!=10000){Sum=N.Mul(Sum,N.Value(FMath::Max<int64>(0,PackageBp),10000));}
    if(!Check.Good||Sum.N.IsNegative()){return 0;}
    LDDemoContent::FBig Quotient=Sum.N,Remainder;
    Quotient.DivideWithRemainder(Sum.D,Remainder);
    return Quotient<=LDDemoContent::FBig(MAX_int64)?Quotient.ToInt():MAX_int64;
}
FString LDHUD::DamageText(int64 DamageP2)
{
    // Shown whole the way the damage recaps show a hit (HudWholePoints, up), never re-rounded per term.
    return FString::Printf(TEXT("%lld"),HudWholePoints(DamageP2,true));
}
FString LDHUD::StatLine(const FLDDemoStatBonus& Stat)
{
    const FString Name=HudBonusStatName(Stat.Stat);
    if(Name.IsEmpty()){return FString::Printf(TEXT("未知属性 #%d"),int32(Stat.Stat));}
    switch(Stat.Stat)
    {
    case ELDDemoBonusStat::AttackRangeCmFlat: return Name+TEXT(" +")+HudRationalMeters(Stat.Cm)+TEXT(" 米");
    case ELDDemoBonusStat::HPRegenFlat: case ELDDemoBonusStat::MomentumRegenFlat: return Name+TEXT(" +")+HudRational(Stat.Cm)+TEXT("/秒");
    case ELDDemoBonusStat::AttackSpeedBonusRatio: case ELDDemoBonusStat::MoveSpeedBonusRatio: case ELDDemoBonusStat::CritChanceBonusRatio:
    case ELDDemoBonusStat::ADBonusRatio: case ELDDemoBonusStat::APBonusRatio:
        return Name+TEXT(" +")+HudPercent(Stat.Amount);
    default: return Name+TEXT(" +")+HudPoints(Stat.Amount);
    }
}
FString LDHUD::EffectLine(const FLDDemoEffectDefinition& Effect)
{
    switch(Effect.GetOp())
    {
    case ELDDemoEffectOp::Damage: return FString(LDTerms::Damage)+TEXT(" ")+HudScaling(Effect);
    case ELDDemoEffectOp::Shield: return FString(TEXT("获得"))+LDTerms::Shield+TEXT(" ")+HudScaling(Effect)+TEXT("，持续 ")+HudSeconds(Effect.DurationMs);
    case ELDDemoEffectOp::Lifesteal: return FString(LDTerms::BasicAttack)+TEXT("第三拳命中回复自身")+LDTerms::MaxHealth()+TEXT("的 ")+HudPercent(Effect.MaxHPRatioBp)
        +TEXT("（打野怪 ×")+HudPercent(Effect.SecondaryRatioBp)+TEXT("，不吃暴击）");
    case ELDDemoEffectOp::Dash: return TEXT("朝方向冲刺 ")+HudRationalMeters(Effect.DistanceCm)+TEXT(" 米（")+HudSeconds(Effect.DurationMs)+TEXT("）");
    case ELDDemoEffectOp::Slow:
    {
        return FString(LDTerms::Slow)+TEXT("：")+LDTerms::MoveSpeed+TEXT(" -")+HudPercent(Effect.RatioBp)+TEXT("，持续 ")+HudSeconds(Effect.DurationMs);
    }
    case ELDDemoEffectOp::SelfArea: return TEXT("范围：出手位置周围 ")+HudRationalMeters(Effect.RadiusCm)+TEXT(" 米内的敌人");
    case ELDDemoEffectOp::Stun: return FString(LDTerms::Stun)+TEXT(" ")+HudSeconds(Effect.DurationMs);
    case ELDDemoEffectOp::EmpowerBasic:
        return HudSeconds(Effect.DurationMs)+TEXT("内下一次")+LDTerms::BasicAttack+TEXT("的主击额外造成 ")+HudScaling(Effect);
    case ELDDemoEffectOp::Thorns:
    {
        FString Text=TEXT("被 ")+HudRationalMeters(Effect.RadiusCm)+TEXT(" 米内敌人的")+LDTerms::BasicAttack+TEXT("打中时")
            +TEXT("，对方受")+LDTerms::Damage+TEXT(" ")+HudPoints(Effect.BaseP2);
        if(Effect.ArmorRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.ArmorRatioBp)+LDTerms::Resist;}
        if(Effect.MaxHPRatioBp>0){Text+=TEXT(" + ")+HudPercent(Effect.MaxHPRatioBp)+LDTerms::MaxHealth();}
        if(Effect.CriticalMultiplierBp>10000){Text+=TEXT("，被")+FString(LDTerms::Crit)+TEXT("时变为 ")+HudPercent(Effect.CriticalMultiplierBp);}
        Text+=TEXT("；同一人 ")+HudSeconds(Effect.IntervalMs)+TEXT("内最多一次");
        if(Effect.SecondaryRatioBp>0){Text+=TEXT("；反伤使对方")+FString(LDTerms::MoveSpeed)+TEXT(" -")+HudPercent(Effect.SecondaryRatioBp)+TEXT("，持续 ")+HudSeconds(Effect.SecondaryDurationMs);}
        return Text;
    }
    case ELDDemoEffectOp::TriggeredShield:
        return TEXT("受到伤害时（内置冷却 ")+HudSeconds(Effect.IntervalMs)+TEXT("）获得")
            +LDTerms::Shield+TEXT(" ")+HudScaling(Effect)+TEXT("，持续 ")+HudSeconds(Effect.DurationMs);
    case ELDDemoEffectOp::ContactTrap:
        return TEXT("弹簧陷阱：踩中半径 ")+HudRationalMeters(Effect.DistanceCm)+TEXT(" 米 · 弹起后 ")+HudSeconds(Effect.DelayMs)
            +TEXT(" 把半径 ")+HudRationalMeters(Effect.RadiusCm)+TEXT(" 米内的人朝设定方向弹飞 · 命中为技能载荷的 ")
            +HudPercent(Effect.SecondaryRatioBp)+TEXT(" · 存在 ")+HudSeconds(Effect.DurationMs);
    case ELDDemoEffectOp::ShieldStore:
        return TEXT("额外结算：破盾 ")+HudPercent(Effect.RatioBp)+TEXT(" · 到期 ")+HudPercent(Effect.SecondaryRatioBp)
            +TEXT(" · 上限 ")+HudPercent(Effect.MultiplierBp)+TEXT(" · 范围 ")+HudRationalMeters(Effect.RadiusCm)
            +TEXT(" 米 · 无盾时获得最大生命 ")+HudPercent(Effect.MaxHPRatioBp)+TEXT(" 的护盾，持续 ")
            +HudSeconds(Effect.DurationMs);
    case ELDDemoEffectOp::CreationBurst:
        return FString::Printf(TEXT("摆件结束时，对最多 %d 个敌人结算技能载荷的 %s，范围 %s 米"),
            Effect.Count,*HudPercent(Effect.RatioBp),*HudRationalMeters(Effect.RadiusCm));
    case ELDDemoEffectOp::Demolish:
        return TEXT("范围里敌我的墙、桩和布好的地雷都当场引爆，只炸敌人；飞行物只引爆撞上的敌方墙和桩。敌方区域直接消失，这次刚放的摆件不引爆。");
    case ELDDemoEffectOp::AllIn:
        return TEXT("技能载荷倍率 = min（实际付出的劲 ÷ 技能劲耗，上限 ")+HudPercent(Effect.MultiplierBp)
            +TEXT("）；用生命付（血契）或劲不够走脑力「分期」时不生效");
    case ELDDemoEffectOp::HpCost:
        return TEXT("技能成本每 1 劲改付最大生命的 ")+HudPercent(Effect.RatioBp)+TEXT("，不消耗劲；梭哈不生效");
    case ELDDemoEffectOp::DispelSlow: return FString(TEXT("解除自身全部"))+LDTerms::Slow;
    // An op with no line of its own: the card's sentence states it.
    default: return FString();
    }
}
FString LDHUD::TargetLine(const FLDDemoTargetDefinition& Target, TOptional<double> EffectiveRangeCm)
{
    switch(Target.Mode)
    {
    case ELDDemoTargetMode::Self: return TEXT("对自身释放");
    case ELDDemoTargetMode::Unit: return TEXT("指向单位 · 射程 ")+HudRationalMeters(Target.RangeCm)+TEXT(" 米");
    case ELDDemoTargetMode::DirectionProjectile: return TEXT("方向弹道 · 射程 ")+(EffectiveRangeCm.IsSet()?HudMeters(*EffectiveRangeCm):HudRationalMeters(Target.RangeCm))+TEXT(" 米");
    case ELDDemoTargetMode::DirectionCone: return TEXT("方向扇形 · 射程 ")+HudRationalMeters(Target.RangeCm)+TEXT(" 米 · ")+HudRational(Target.AngleDegrees)+TEXT("°");
    case ELDDemoTargetMode::DirectionLine:
    {
        FLDDemoRational Width=Target.LineHalfWidthCm;
        Width.Numerator*=2;
        return TEXT("方向直线 · 长 ")+HudRationalMeters(Target.RangeCm)+TEXT(" 米 · 宽 ")+HudRationalMeters(Width)+TEXT(" 米");
    }
    case ELDDemoTargetMode::DirectionDash: return TEXT("方向冲刺");
    case ELDDemoTargetMode::GroundPoint: return TEXT("指定地点 · 最远 ")+HudRationalMeters(Target.RangeCm)+TEXT(" 米");
    default: return TEXT("未知目标方式");
    }
}
FString LDHUD::CostLine(const FLDDemoAbilityValues& Values)
{
    return FString(LDTerms::Momentum)+TEXT(" ")+HudPoints(Values.MomentumCostP2)+TEXT(" · 冷却 ")+HudSeconds(Values.CooldownMs);
}
FString LDHUD::ScaleTag(const TArray<FString>& Names)
{
    TArray<FString> Once;
    for(const FString& Name:Names){if(!Name.IsEmpty()){Once.AddUnique(Name);}}
    return Once.IsEmpty()?FString():TEXT(" [↑")+FString::Join(Once,TEXT("·"))+TEXT("]");
}
FString LDHUD::CardScaleLine(const FLDDemoContentParameters& Tuning,const FLDDemoCardDefinition& Card,const FCardStats& Stats,bool bBasic,
    bool bExpandFormula)
{
    // The term the card's stat adds, counted once per distinct card (LDCombatSourceRules::CardStatTermP2).
    ELDMilestoneStat Stat=ELDMilestoneStat::Count;
    if(!LDMilestones::StatOf(Card.GetStat(),Stat)){return FString();}
    const bool bBuild=!bBasic;
    const FLDDemoCardParameters& Scale=Tuning.Cards;
    const auto Whole=[](int64 P2){return FString::Printf(TEXT("%lld"),(P2+50)/100);};
    FLDProjectedAttributes Final;
    Final.MaxHPP2=Stats.MaxHPP2;Final.ADP2=Stats.ADP2;Final.APP2=Stats.APP2;Final.ResistP2=Stats.ResistP2;
    Final.AttackSpeed.Numerator=Stats.AttackSpeedP2;Final.AttackSpeed.Denominator=10000;
    const int64 TotalP2=LDCombatSourceRules::CardStatTermP2(Final,Tuning,Stat,bBasic);
    const auto Part=[&](int64 Bp,const FString& Name,int64 StatP2){return FString::Printf(TEXT("%s %s (%s)"),*HudPercent(Bp),*Name,*Whole(StatP2));};
    FString Formula,Reads;
    switch(Stat)
    {
    case ELDMilestoneStat::Strength: Reads=LDTerms::AttackDamage;Formula=Part(bBuild?Scale.SkillScaleStrengthADBp:Scale.BasicScaleStrengthADBp,LDTerms::AttackDamage,Stats.ADP2);break;
    case ELDMilestoneStat::Brains: Reads=LDTerms::AbilityPower;Formula=Part(bBuild?Scale.SkillScaleBrainsAPBp:Scale.BasicScaleBrainsAPBp,LDTerms::AbilityPower,Stats.APP2);break;
    case ELDMilestoneStat::Physique: Reads=LDTerms::MaxHealth();Formula=Part(bBuild?Scale.SkillScalePhysiqueMaxHPBp:Scale.BasicScalePhysiqueMaxHPBp,LDTerms::MaxHealth(),Stats.MaxHPP2);break;
    case ELDMilestoneStat::ThickSkin: Reads=LDTerms::Resist;Formula=Part(bBuild?Scale.SkillScaleThickSkinResistBp:Scale.BasicScaleThickSkinResistBp,LDTerms::Resist,Stats.ResistP2);break;
    case ELDMilestoneStat::Agility:
        Reads=LDTerms::AttackSpeed;
        Formula=FString::Printf(TEXT("%s × %s加成%% (%lld)"),*HudPoints((bBuild?Scale.SkillScaleAgilityP2:Scale.BasicScaleAgilityP2)/100),
            LDTerms::AttackSpeed,LDCombatSourceRules::AttackSpeedBonusBp(Final,Tuning)/100);
        break;
    default: break;
    }
    if(Formula.IsEmpty()){return FString();}
    if(!bExpandFormula)
    {
        return FString::Printf(TEXT("%s %s%s · 同名只算一张"),bBuild?TEXT("技能伤害"):TEXT("普攻追加伤害"),*Whole(TotalP2),*ScaleTag({Reads}));
    }
    return FString::Printf(TEXT("%s %s = %s · 同名只算一张"),bBuild?TEXT("技能伤害"):TEXT("普攻追加伤害"),*Whole(TotalP2),*Formula);
}
LDHUD::FCardStats LDHUD::CardStatsOf(uint8 Level,const TArray<FLDCombatAttributeRowView>& Attributes,
    const FLDDemoContentParameters* Tuning)
{
    FCardStats Stats;
    Stats.Level=Level>0?Level:1;
    const auto RationalP2=[](const FLDDemoRational& Val)
    {
        return Val.Denominator>0&&Val.Numerator>=0&&Val.Numerator<=MAX_int64/100?Val.Numerator*100/Val.Denominator:int64(0);
    };
    const auto P2=[&Attributes,&RationalP2](ELDProjectedAttribute Attribute)
    {
        const FLDCombatAttributeRowView* Row=Attributes.FindByPredicate([Attribute](const FLDCombatAttributeRowView& R){return R.Attribute==uint8(Attribute);});
        return Row?RationalP2(Row->Final):int64(0);
    };
    Stats.ADP2=P2(ELDProjectedAttribute::AD);Stats.APP2=P2(ELDProjectedAttribute::AP);
    Stats.MaxHPP2=P2(ELDProjectedAttribute::MaxHP);Stats.ResistP2=P2(ELDProjectedAttribute::Resist);
    Stats.MoveSpeedP2=P2(ELDProjectedAttribute::MoveSpeed);Stats.CooldownHasteP2=P2(ELDProjectedAttribute::CooldownHaste);
    if(const FLDCombatAttributeRowView* Crit=Attributes.FindByPredicate([](const FLDCombatAttributeRowView& R)
        {return R.Attribute==uint8(ELDProjectedAttribute::CritChance);}))
    {
        const FLDDemoRational& Chance=Crit->Final;
        Stats.CritChanceBp=Chance.Denominator>0&&Chance.Numerator>0&&Chance.Numerator<=MAX_int64/10000?Chance.Numerator*10000/Chance.Denominator:0;
    }
    if(const FLDCombatAttributeRowView* AttackSpeed=Attributes.FindByPredicate([](const FLDCombatAttributeRowView& R)
        {return R.Attribute==uint8(ELDProjectedAttribute::AttackSpeed);}))
    {
        const FLDDemoRational& Rate=AttackSpeed->Final;
        Stats.AttackSpeedP2=Rate.Denominator>0&&Rate.Numerator>0&&Rate.Numerator<=MAX_int64/10000
            ?Rate.Numerator*10000/Rate.Denominator:0;
        // (every flat term) x (1 + every ratio term), unclamped, like Combat's 千斤重锤.
        const auto R=[](const FLDDemoRational& V){return V.ToDouble();};
        const double Flat=R(AttackSpeed->Base)+R(AttackSpeed->Level)+R(AttackSpeed->Choices)+R(AttackSpeed->Cards)+R(AttackSpeed->Dev)+R(AttackSpeed->Temporary);
        const double Ratio=1.+R(AttackSpeed->PercentBonus)+R(AttackSpeed->DevPercent)+R(AttackSpeed->TemporaryPercent);
        const double Uncapped=Flat*Ratio;
        Stats.AttackSpeedUncappedP2=Flat>0.&&Uncapped>0.&&Uncapped<1e9?int64(FMath::FloorToDouble(Uncapped*10000.+1e-6)):0;
    }
    if(const FLDCombatAttributeRowView* HPRow=Attributes.FindByPredicate([](const FLDCombatAttributeRowView& R){return R.Attribute==uint8(ELDProjectedAttribute::MaxHP);}))
    {
        // The own part grows by the level HP amp like the rest of max HP, as the server subtracts it.
        const int64 OwnP2=RationalP2(HPRow->Base)+RationalP2(HPRow->Level);
        const int64 AmpBp=10000+(Tuning?FMath::Max<int64>(Tuning->MaxHPLevelAmpBp,0):0)*FMath::Max<int64>(int64(Stats.Level)-1,0);
        Stats.BonusMaxHPP2=FMath::Max<int64>(0,Stats.MaxHPP2-(OwnP2/10000*AmpBp+OwnP2%10000*AmpBp/10000));
    }
    return Stats;
}
namespace
{
bool CardRationalStat(ELDDemoBonusStat Stat)
{
    // The importer stores these exact fractions in Cm (unit cm, hp/s, mp/s); Amount stays 0.
    return Stat==ELDDemoBonusStat::AttackRangeCmFlat||Stat==ELDDemoBonusStat::HPRegenFlat||Stat==ELDDemoBonusStat::MomentumRegenFlat;
}
bool CardRatioStat(ELDDemoBonusStat Stat)
{
    return Stat==ELDDemoBonusStat::AttackSpeedBonusRatio||Stat==ELDDemoBonusStat::MoveSpeedBonusRatio||Stat==ELDDemoBonusStat::CritChanceBonusRatio
        ||Stat==ELDDemoBonusStat::ADBonusRatio||Stat==ELDDemoBonusStat::APBonusRatio;
}
// One placeholder's value as the card shows it; false when the value set has no such effect or stat.
bool CardValue(const LDDemoCardText::FToken& Token,const FLDDemoAbilityValues& Values,const LDHUD::FCardStats& Stats,FString& Out)
{
    using LDDemoCardText::EField;
    const FLDDemoEffectDefinition* Effect=LDDemoCardText::FindEffect(Values,Token);
    if(!Effect){return false;}
    const auto Term=[](int64 RatioBp,int64 StatP2){return RatioBp>0&&StatP2>0?StatP2/10000*RatioBp+StatP2%10000*RatioBp/10000:int64(0);};
    switch(Token.Field)
    {
    case EField::Amount: case EField::Burst:
    {
        // A skill's damage (S16's answer too) takes its card factors (K09, K16, K17 ...) as it would release now; shields and
        // heals do not.
        const ELDDemoEffectOp DamageOp=Effect->GetOp();
        const bool bDamage=DamageOp==ELDDemoEffectOp::Damage||DamageOp==ELDDemoEffectOp::ZoneDamage;
        const bool bFactored=Stats.DamageFactorBp!=10000&&bDamage;
        // The damage path never reads ArmorRatioBp (LDTactical::EvaluateDamage); a shield or heal keeps its own terms.
        if(Stats.bShowScalingFormula&&(Effect->ADRatioBp>0||Effect->APRatioBp>0||Effect->MaxHPRatioBp>0||Effect->ResistRatioBp>0
            ||(!bDamage&&Effect->ArmorRatioBp>0)))
        {
            Out=HudScaling(*Effect);
            if(bFactored){Out=TEXT("(")+Out+TEXT(") × ")+HudPercent(Stats.DamageFactorBp);}
            if(Token.Field==EField::Burst){Out=TEXT("(")+Out+TEXT(") × ")+HudPercent(Effect->SecondaryRatioBp);}
            return true;
        }
        // Damage is the server's raw hit (DamagePackageP2: exact shares, one floor); a shield or heal keeps its own sum.
        int64 P2=bDamage?LDHUD::DamagePackageP2(*Effect,Stats,HudWholeMaxHP(*Effect),true)
            :Effect->BaseP2+Term(Effect->ADRatioBp,Stats.ADP2)+Term(Effect->APRatioBp,Stats.APP2)
                +Term(Effect->MaxHPRatioBp,HudWholeMaxHP(*Effect)?Stats.MaxHPP2:Stats.BonusMaxHPP2)+Term(Effect->ArmorRatioBp,Stats.ResistP2)
                +Term(Effect->ResistRatioBp,Stats.ResistP2);
        if(Token.Field==EField::Burst){P2=Term(Effect->SecondaryRatioBp,P2);}
        Out=bDamage?LDHUD::DamageText(P2):FString::Printf(TEXT("%lld"),(P2+50)/100);return true;
    }
    case EField::BasicCount: Out=FString::FromInt(Effect->BasicCount);return true;
    case EField::Refund: Out=HudDecimal(double(Effect->AmountMs)/1000.);return true;
    case EField::Limit: Out=HudDecimal(double(Effect->LimitP2)/100.);return true;
    case EField::Duration: Out=HudDecimal(double(Effect->DurationMs)/1000.);return true;
    case EField::ExtraDuration: Out=HudDecimal(double(Effect->ExtraDurationMs)/1000.);return true;
    case EField::Ratio: Out=HudDecimal(double(Effect->RatioBp)/100.);return true;
    case EField::Count: Out=FString::FromInt(Effect->Count);return true;
    // Lengths read in metres (the card text says 米).
    case EField::Radius: Out=HudRationalMeters(Effect->RadiusCm);return true;
    case EField::Distance: Out=HudRationalMeters(Effect->DistanceCm);return true;
    case EField::Interval: Out=HudDecimal(double(Effect->IntervalMs)/1000.);return true;
    case EField::Delay: Out=HudDecimal(double(Effect->DelayMs)/1000.);return true;
    case EField::SecondaryRatio: Out=HudDecimal(double(Effect->SecondaryRatioBp)/100.);return true;
    case EField::SecondaryDuration: Out=HudDecimal(double(Effect->SecondaryDurationMs)/1000.);return true;
    case EField::Multiplier: Out=HudDecimal(double(Effect->MultiplierBp)/100.);return true;
    case EField::CostRatio: Out=HudDecimal(double(Effect->CostRatioBp)/100.);return true;
    case EField::Growth: Out=HudDecimal(double(Effect->MultiplierBp-10000)/100.);return true;
    case EField::Angle: Out=HudRational(Effect->AngleDegrees);return true;
    // A09: the attack-speed step in attacks per second.
    case EField::Step: Out=HudRational(Effect->StepRate);return true;
    case EField::Threshold: Out=HudRationalMeters(Effect->ExtraDistanceCm);return true;
    case EField::Stat:
    {
        const FLDDemoStatBonus* Stat=Effect->Stats.FindByPredicate([&Token](const FLDDemoStatBonus& S){return S.Stat==Token.Stat;});
        if(!Stat){return false;}
        if(CardRationalStat(Stat->Stat)){Out=Stat->Stat==ELDDemoBonusStat::AttackRangeCmFlat?HudRationalMeters(Stat->Cm):HudRational(Stat->Cm);}
        else if(CardRatioStat(Stat->Stat)){Out=HudDecimal(double(Stat->Amount)/100.);}
        else{Out=FString::Printf(TEXT("%lld"),(Stat->Amount+50)/100);}
        return true;
    }
    default: return false;
    }
}
// A per-point bonus exactly as authored: points and percents keep their decimals (脸皮 +2.5, 暴击率 +0.4%).
bool CardPerPointValue(const LDDemoCardText::FToken& Token,const FLDDemoStatDefinition& Stat,FString& Out)
{
    const FLDDemoStatBonus* Bonus=LDDemoCardText::FindPerPoint(Stat,Token);
    if(!Bonus){return false;}
    Out=CardRationalStat(Bonus->Stat)?HudRational(Bonus->Cm):HudDecimal(double(Bonus->Amount)/100.);
    return true;
}
FString CardEscape(const FString& Text)
{
    return Text.Replace(TEXT("&"),TEXT("&amp;")).Replace(TEXT("<"),TEXT("&lt;")).Replace(TEXT(">"),TEXT("&gt;"));
}
// Fills Rich and Keywords from Plain: keywords in the plain text become bold, the longest glossary match winning at each position.
void CardMarkKeywords(LDHUD::FCardText& Text)
{
    for(int32 Index=0;Index<Text.Plain.Len();)
    {
        const LDTerms::FCardKeyword* Hit=nullptr;
        for(const LDTerms::FCardKeyword& Keyword:LDTerms::CardKeywords)
        {
            const int32 Len=FCString::Strlen(Keyword.Name);
            if(Text.Plain.Mid(Index,Len).Equals(Keyword.Name,ESearchCase::CaseSensitive)&&(!Hit||Len>FCString::Strlen(Hit->Name))){Hit=&Keyword;}
        }
        if(!Hit){Text.Rich+=CardEscape(Text.Plain.Mid(Index,1));++Index;continue;}
        Text.Rich+=FString(TEXT("<b>"))+Hit->Name+TEXT("</>");
        Text.Keywords.AddUnique(Hit->Name);
        Index+=FCString::Strlen(Hit->Name);
    }
    TArray<FString> Ordered;
    for(const LDTerms::FCardKeyword& Keyword:LDTerms::CardKeywords){if(Text.Keywords.Contains(Keyword.Name)){Ordered.Add(Keyword.Name);}}
    Text.Keywords=MoveTemp(Ordered);
}
template<typename TValueOf>
LDHUD::FCardText CardRender(const FString& Template,TValueOf&& ValueOf)
{
    LDHUD::FCardText Text;
    TArray<LDDemoCardText::FToken> Tokens;
    FString Error;
    if(!LDDemoCardText::Parse(Template,Tokens,Error)){Text.bComplete=false;Text.Plain=Text.Rich=TEXT("（卡面数据缺失）");return Text;}
    for(const LDDemoCardText::FToken& Token:Tokens)
    {
        if(!Token.bValue){Text.Plain+=Token.Literal;continue;}
        FString Value;
        if(!ValueOf(Token,Value)){Text.bComplete=false;Value=TEXT("?");}
        Text.Values.Add(Value);
        Text.Plain+=Value;
    }
    CardMarkKeywords(Text);
    return Text;
}
LDHUD::FCardText RenderGrownCard(const FString& Template,const FLDDemoAbilityValues* Grown,const LDHUD::FCardStats& Stats)
{
    if(!Grown)
    {
        LDHUD::FCardText Text;Text.bComplete=false;Text.Plain=Text.Rich=TEXT("（卡面数据缺失）");return Text;
    }
    return CardRender(Template,[Grown,&Stats](const LDDemoCardText::FToken& Token,FString& Out){return !Token.bPerPoint&&CardValue(Token,*Grown,Stats,Out);});
}
}
LDHUD::FCardText LDHUD::CardText(const FString& Template,const FLDDemoAbilityValues& Values,const FCardStats& Stats,
    int64 GrowthPerLevelBp)
{
    FLDDemoAbilityValues Grown;
    return RenderGrownCard(Template,LDSkillGrowth::GrowValues(Values,GrowthPerLevelBp,Stats.Level,Grown)?&Grown:nullptr,Stats);
}
LDHUD::FCardText LDHUD::StatCardText(const FString& Template,const FLDDemoStatDefinition& Stat)
{
    return CardRender(Template,[&Stat](const LDDemoCardText::FToken& Token,FString& Out){return Token.bPerPoint&&CardPerPointValue(Token,Stat,Out);});
}
TArray<FString> LDHUD::KeywordLines(const TArray<FString>& Keywords,const FLDDemoContentParameters* Parameters)
{
    TArray<FString> Lines;
    for(const LDTerms::FCardKeyword& Keyword:LDTerms::CardKeywords)
    {
        if(!Keywords.Contains(Keyword.Name)){continue;}
        FString Explain=Keyword.Explain;
        // The tuned keywords state the content's numbers (the same parameters the combat keywords read).
        if(Parameters&&Parameters->BreachMaxStacks>0&&FCString::Strcmp(Keyword.Name,LDTerms::Breach)==0)
        {
            Explain=LDTerms::BreachExplain(HudBreachPerStack(*Parameters),int32(Parameters->BreachMaxStacks),HudSeconds(Parameters->BreachMs));
        }
        else if(Parameters&&Parameters->BurnMaxStacks>0&&FCString::Strcmp(Keyword.Name,LDTerms::Burn)==0)
        {
            Explain=LDTerms::BurnExplain(int32(Parameters->BurnMaxStacks),HudSeconds(Parameters->BurnMs));
        }
        Lines.Add(FString(TEXT("<b>"))+Keyword.Name+TEXT("</>：")+CardEscape(Explain));
    }
    return Lines;
}
LDHUD::FActiveCardView LDHUD::ActiveCard(FName DefinitionId,const FLDDemoContentDefinitions* Content,const FCardStats& Stats,int64 CooldownMs)
{
    FActiveCardView Card;
    Card.DefinitionId=DefinitionId;
    const FString Id=DefinitionId.ToString();
    Card.Name=ContentName(Content,Id);
    Card.Glyph=IconGlyph(Card.Name);
    const FLDDemoDisplayDefinition* Display=Content?Content->FindDisplay(Id):nullptr;
    const FLDDemoAbilityDefinition* Ability=Content?Content->FindAbility(Id):nullptr;
    if(Display){Card.IconId=Display->IconId;}
    if(!Ability||!Display)
    {
        Card.SentencePlain=Card.Sentence=Content?FString(TEXT("内容目录中找不到该技能")):FString(TEXT("内容数据同步中"));
        return Card;
    }
    const FLDDemoAbilityValues& Values=Ability->Values;
    FLDDemoAbilityValues Grown;
    const bool bGrown=LDSkillGrowth::GrowDelivery(*Ability,Content->Parameters,Stats.Level,Grown);
    const FCardText Sentence=RenderGrownCard(Display->DescriptionText,bGrown?&Grown:nullptr,Stats);
    Card.Sentence=Sentence.Rich;Card.SentencePlain=Sentence.Plain;
    Card.Keywords=KeywordLines(Sentence.Keywords,&Content->Parameters);
    Card.Target=TargetLine(Ability->Target);
    // A learned skill shows the cooldown its next release would really issue (haste and cards).
    if(CooldownMs>0){FLDDemoAbilityValues Hasted=Values;Hasted.CooldownMs=CooldownMs;Card.Cost=CostLine(Hasted);}
    else{Card.Cost=CostLine(Values);}
    Card.bKnown=Sentence.bComplete;
    return Card;
}
LDHUD::FStatRowView LDHUD::StatRow(const FLDDemoStatDefinition& Stat,int32 Points,const FLDDemoContentDefinitions* Content)
{
    FStatRowView Row;
    Row.StatId=FName(*Stat.Id);
    Row.Points=Points;
    Row.Name=ContentName(Content,Stat.Id);
    Row.Glyph=IconGlyph(Row.Name);
    Row.IconId=ContentIconId(Content,Stat.Id);
    const FLDDemoDisplayDefinition* Display=Content?Content->FindDisplay(Stat.Id):nullptr;
    if(!Display){Row.PerPoint=TEXT("内容目录中找不到该属性");return Row;}
    const FCardText Text=StatCardText(Display->DescriptionText,Stat);
    Row.PerPoint=Text.Plain;
    Row.bKnown=Text.bComplete;
    return Row;
}
int32 LDHUD::StatPointsOf(const FLDProgressionView& Progression,FName StatId)
{
    const FLDStatPointsView* Row=Progression.StatPoints.FindByPredicate([StatId](const FLDStatPointsView& S){return S.StatId==StatId;});
    return Row?Row->Points:0;
}
bool LDHUD::AppliedStatFeedback(const FLDBuildReceipt& Receipt,uint32 Match,uint32 Life,uint64 Request,int32 StatCount)
{
    return Match!=0&&Receipt.Header.Generation==Match&&Receipt.Header.OriginalLife==Life
        &&Request!=0&&Receipt.Header.RequestId==Request
        &&Receipt.Header.Family==ELDGrowthFamily::Build&&Receipt.Header.Outcome==ELDReceiptOutcome::Applied
        &&Receipt.Kind==ELDBuildCommandKind::AllocatePoints&&Receipt.Header.Revisions.bHasBuild
        &&Receipt.Header.Revisions.BuildRevision!=0&&StatCount>0&&Receipt.PointsSpent.Num()==StatCount
        &&Receipt.PointsSpent.ContainsByPredicate([](uint8 Count){return Count>0;});
}
TArray<LDHUD::FStatEffectView> LDHUD::StatEffects(const FLDDemoStatDefinition& Stat,const TArray<FLDCombatAttributeRowView>& Attributes)
{
    TArray<FStatEffectView> Effects;
    for(const FLDDemoStatBonus& Bonus:Stat.PerPoint)
    {
        const uint8 Attribute=uint8(LDAttributeProjection::BonusAttribute(Bonus.Stat));
        const FLDCombatAttributeRowView* Row=Attributes.FindByPredicate([Attribute](const FLDCombatAttributeRowView& R){return R.Attribute==Attribute;});
        FLDCombatAttributeRowView Named;Named.Attribute=Attribute;
        FStatEffectView& Effect=Effects.AddDefaulted_GetRef();
        Effect.Attribute=AttributeRow(Row?*Row:Named).Name;
        Effect.Current=Row?AttributeRow(*Row).Final:FString(TEXT("?"));
        const bool bRange=Bonus.Stat==ELDDemoBonusStat::AttackRangeCmFlat;
        const TCHAR* Unit=bRange?TEXT(" 米"):Bonus.Stat==ELDDemoBonusStat::HPRegenFlat||Bonus.Stat==ELDDemoBonusStat::MomentumRegenFlat?TEXT("/秒"):TEXT("");
        Effect.PerPoint=TEXT("+")+(CardRationalStat(Bonus.Stat)?(bRange?HudRationalMeters(Bonus.Cm):HudRational(Bonus.Cm))+Unit:CardRatioStat(Bonus.Stat)?HudPercent(Bonus.Amount):HudPoints(Bonus.Amount));
    }
    return Effects;
}
LDHUD::FStatHoverPreview LDHUD::StatHoverPreview(const FLDDemoStatDefinition& Stat,int32 CurrentPoints,int32 AddStep,
    int32 RefundStep,bool bCanRespec,const TArray<FLDCombatAttributeRowView>& Attributes,const FLDDemoContentDefinitions& Content,
    const FLDDemoContentSnapshot* ContentSnapshot,const FLDProgressionView* Progression,const FLDCombatOwnerView* Combat,bool bPermanent)
{
    FStatHoverPreview Out;
    const int32 Step=FMath::Max(1,AddStep);
    const FString StatName=ContentName(&Content,Stat.Id);

    // Reuse authoritative LDAttributeProjection::Project + ApplyTemporary so CritChance probability points (0% -> 0.4%),
    // percentage multipliers (ADBonusRatio / APBonusRatio / Y13 ArmorToHp), rounding and catalog caps match authority 100%.
    TOptional<FLDAttributeProjection> AuthBefore,AuthAfter;
    if(ContentSnapshot)
    {
        const FName TargetStatId(*Stat.Id);
        auto ProjectCandidate=[&](int32 StatPts,const FLDAttributeProjection* PrevBuild,int64 PrevHpP2,
            FLDAttributeProjection& OutBuild,FLDAttributeProjection& OutEffective,int64& OutHpP2)->bool
        {
            FLDBuildProjectionInput In;
            if(Progression&&Progression->bValid)
            {
                FLDProgressionView ProgCopy=*Progression;
                ProgCopy.StatPoints.RemoveAll([&TargetStatId](const FLDStatPointsView& Entry)
                {return Entry.StatId==TargetStatId||Entry.Points<=0;});
                if(StatPts>0){ProgCopy.StatPoints.Add({TargetStatId,StatPts});}
                In=LDProgression::CombatProjectionInput(&Content,LDProgression::BuildFromView(Content,ProgCopy));
            }
            else
            {
                In.Level=1;
                if(StatPts>0){In.StatPoints.Emplace(Stat.Id,StatPts);}
            }
            if(Combat)
            {
                In.DevBonuses=Combat->PreviewDevBonuses;
                In.CardGrowth=Combat->CardGrowth;
            }
            const FLDAttributeProjectionResult Projected=LDCombatSourceRules::ProjectBuildInput(In,*ContentSnapshot);
            if(!Projected.IsSuccess()){return false;}
            OutBuild=Projected.Value.GetValue();
            OutEffective=OutBuild;
            OutHpP2=OutBuild.Final.MaxHPP2;
            if(!Combat||!Combat->bPreviewLiving||bPermanent){return true;}
            if(!PrevBuild)
            {
                OutHpP2=Combat->MaxHPP2>0?FMath::Clamp<int64>(Combat->HPP2,0,OutBuild.Final.MaxHPP2):OutBuild.Final.MaxHPP2;
            }
            else
            {
                FLDResourceMaxChangeInput HpIn;
                HpIn.Pool=ELDResourcePool::HP;HpIn.OldCurrentP2=PrevHpP2;
                HpIn.OldMaxP2=PrevBuild->Final.MaxHPP2;HpIn.NewMaxP2=OutBuild.Final.MaxHPP2;
                const FLDResourceMaxChangeResult Health=LDAttributeProjection::ResourceMaxChange(HpIn,*ContentSnapshot);
                if(Health.IsSuccess()){OutHpP2=Health.Value->NewCurrentP2;}
            }
            TArray<FLDCombatTimedBonus> Bonuses;
            for(const FLDCombatPreviewBonus& B:Combat->PreviewBonuses)
            {
                FLDCombatTimedBonus& Added=Bonuses.AddDefaulted_GetRef();Added.Stats=B.Stats;Added.ExpiresAtMs=B.ExpiresAtMs;
            }
            auto CopySlows=[](const TArray<FLDCombatPreviewSlow>& Rows)
            {
                TArray<FLDCombatSlow> Slows;
                for(const FLDCombatPreviewSlow& R:Rows){FLDCombatSlow& S=Slows.AddDefaulted_GetRef();S.RatioBp=R.RatioBp;S.ExpiresAtMs=R.ExpiresAtMs;}
                return Slows;
            };
            FLDTemporaryAttributeTerms Terms=LDTactical::TemporaryTerms(Bonuses,CopySlows(Combat->PreviewMoveSlows),Combat->AsOfMs);
            Terms.AttackSlowBp=LDTactical::StrongestSlowBp(CopySlows(Combat->PreviewAttackSlows),Combat->AsOfMs);
            int64 CardHasteBp=0;FString HasteError;
            if(LDCombatSourceRules::CardHasteBp(OutBuild,OutHpP2,OutBuild.Final.MaxHPP2,Combat->PreviewFocusHits,ContentSnapshot,CardHasteBp,HasteError)
                &&CardHasteBp>0)
            {
                FLDDemoStatBonus Bonus;Bonus.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;Bonus.Amount=CardHasteBp;Terms.Bonuses.Add(Bonus);
            }
            const FLDAttributeProjectionResult Eff=LDAttributeProjection::ApplyTemporary(OutBuild,Terms,*ContentSnapshot);
            if(!Eff.IsSuccess()){return false;}
            OutEffective=Eff.Value.GetValue();
            return true;
        };
        FLDAttributeProjection Build0,Eff0,Build1,Eff1;
        int64 Hp0=0,Hp1=0;
        if(ProjectCandidate(FMath::Max(0,CurrentPoints),nullptr,0,Build0,Eff0,Hp0)
            &&ProjectCandidate(FMath::Max(0,CurrentPoints)+Step,&Build0,Hp0,Build1,Eff1,Hp1))
        {
            AuthBefore.Emplace(MoveTemp(Eff0));
            AuthAfter.Emplace(MoveTemp(Eff1));
        }
    }
    if(AuthAfter.IsSet())
    {
        // The own rows with the step's projected finals (a row the projection lacks keeps its value).
        Out.AfterAttributes=Attributes;
        for(FLDCombatAttributeRowView& Row:Out.AfterAttributes)
        {
            if(AuthAfter->Contributions.IsValidIndex(int32(Row.Attribute)))
            {
                Row.Final=AuthAfter->Contributions[int32(Row.Attribute)].Final;
                Row.bClamped=AuthAfter->Contributions[int32(Row.Attribute)].bClamped;
            }
        }
    }
    // A step that cannot raise an attribute past its catalog bound says so ("已到上限"), not a bare "+0".
    const auto CapNote=[](const FLDCombatAttributeRowView& FromRow,const FLDCombatAttributeRowView& ToRow)->FString
    {
        const bool bSame=FromRow.Final.Denominator>0&&ToRow.Final.Denominator>0
            &&FMath::IsNearlyEqual(double(FromRow.Final.Numerator)/double(FromRow.Final.Denominator),
                double(ToRow.Final.Numerator)/double(ToRow.Final.Denominator),1e-9);
        return ToRow.bClamped?(bSame?FString(TEXT(" · 已到上限")):FString(TEXT(" · 到上限为止"))):FString();
    };

    auto FormatProjectedGain=[](ELDProjectedAttribute Attr,const FLDDemoRational& BeforeR,const FLDDemoRational& AfterR)->FString
    {
        if(BeforeR.Denominator<=0||AfterR.Denominator<=0){return TEXT("+0");}
        const double BeforeD=double(BeforeR.Numerator)/double(BeforeR.Denominator);
        const double AfterD=double(AfterR.Numerator)/double(AfterR.Denominator);
        const double DeltaD=FMath::Max(0.,AfterD-BeforeD);
        switch(Attr)
        {
        case ELDProjectedAttribute::CritChance:
            return TEXT("+")+HudDecimal(DeltaD*100.)+TEXT("%");
        case ELDProjectedAttribute::AttackSpeed:
            return FString::Printf(TEXT("+%d 次/分钟"),int32(FMath::Max(0,FMath::RoundToInt(AfterD*60.)-FMath::RoundToInt(BeforeD*60.))));
        case ELDProjectedAttribute::AttackRange:
            return TEXT("+")+HudMeters(DeltaD)+TEXT(" 米");
        case ELDProjectedAttribute::MoveSpeed:
            return TEXT("+")+HudMeters(DeltaD)+TEXT(" 米/秒");
        case ELDProjectedAttribute::HPRegen:
        case ELDProjectedAttribute::MomentumRegen:
            return TEXT("+")+HudDecimal(DeltaD)+TEXT("/秒");
        default:
            return TEXT("+")+HudDecimal(DeltaD);
        }
    };

    TArray<ELDProjectedAttribute,TInlineAllocator<6>> ShownAttrs;
    for(const FLDDemoStatBonus& Bonus:Stat.PerPoint)
    {
        const ELDProjectedAttribute AttrEnum=LDAttributeProjection::BonusAttribute(Bonus.Stat);
        if(AttrEnum==ELDProjectedAttribute::Count||ShownAttrs.Contains(AttrEnum)){continue;}
        ShownAttrs.Add(AttrEnum);
        const uint8 AttrId=uint8(AttrEnum);
        FLDCombatAttributeRowView Named;Named.Attribute=AttrId;
        const FString AttrName=AttributeRow(Named).Name;

        if(AuthBefore.IsSet()&&AuthAfter.IsSet()
            &&AuthBefore->Contributions.IsValidIndex(int32(AttrId))&&AuthAfter->Contributions.IsValidIndex(int32(AttrId)))
        {
            FLDCombatAttributeRowView BeforeRow;BeforeRow.Attribute=AttrId;
            BeforeRow.Final=AuthBefore->Contributions[int32(AttrId)].Final;
            BeforeRow.bClamped=AuthBefore->Contributions[int32(AttrId)].bClamped;
            FLDCombatAttributeRowView AfterRow;AfterRow.Attribute=AttrId;
            AfterRow.Final=AuthAfter->Contributions[int32(AttrId)].Final;
            AfterRow.bClamped=AuthAfter->Contributions[int32(AttrId)].bClamped;
            const FString GainText=FormatProjectedGain(AttrEnum,BeforeRow.Final,AfterRow.Final);
            Out.AttributeLines.Add(FString::Printf(TEXT("%s：%s → %s（%s）%s"),
                *AttrName,*AttributeRow(BeforeRow,&Content).Final,*AttributeRow(AfterRow,&Content).Final,*GainText,*CapNote(BeforeRow,AfterRow)));
            continue;
        }

        const FLDCombatAttributeRowView* Row=Attributes.FindByPredicate([AttrId](const FLDCombatAttributeRowView& R){return R.Attribute==AttrId;});
        const bool bRange=Bonus.Stat==ELDDemoBonusStat::AttackRangeCmFlat;
        const TCHAR* Unit=bRange?TEXT(" 米")
            :Bonus.Stat==ELDDemoBonusStat::HPRegenFlat||Bonus.Stat==ELDDemoBonusStat::MomentumRegenFlat?TEXT("/秒"):TEXT("");
        const int64 ScaledAmount=Bonus.Amount*int64(Step);
        const FLDDemoRational ScaledCm{Bonus.Cm.Numerator*int64(Step),Bonus.Cm.Denominator};
        const FString RawGain=TEXT("+")+(CardRationalStat(Bonus.Stat)?(bRange?HudRationalMeters(ScaledCm):HudRational(ScaledCm))+Unit
            :CardRatioStat(Bonus.Stat)?HudPercent(ScaledAmount):HudPoints(ScaledAmount)+Unit);
        if(!Row)
        {
            Out.AttributeLines.Add(FString::Printf(TEXT("%s：%s"),*AttrName,*RawGain));
            continue;
        }
        // Fallback when no catalog snapshot was supplied: mirror LDAttributeProjection's exact Flat*Ratio + CritChance flat + bounds.
        auto ToDouble=[](const FLDDemoRational& R){return R.ToDouble();};
        double Flat=ToDouble(Row->Base)+ToDouble(Row->Level)+ToDouble(Row->Choices)+ToDouble(Row->Cards)+ToDouble(Row->Dev)+ToDouble(Row->Temporary);
        double Ratio=1.+ToDouble(Row->PercentBonus)+ToDouble(Row->DevPercent)+ToDouble(Row->TemporaryPercent);
        for(const FLDDemoStatBonus& SameAttr:Stat.PerPoint)
        {
            if(LDAttributeProjection::BonusAttribute(SameAttr.Stat)!=AttrEnum){continue;}
            if(SameAttr.Stat==ELDDemoBonusStat::CritChanceBonusRatio){Flat+=double(SameAttr.Amount*int64(Step))/10000.;}
            else if(CardRatioStat(SameAttr.Stat)){Ratio+=double(SameAttr.Amount*int64(Step))/10000.;}
            else if(CardRationalStat(SameAttr.Stat)){Flat+=ToDouble({SameAttr.Cm.Numerator*int64(Step),SameAttr.Cm.Denominator});}
            else{Flat+=double(SameAttr.Amount*int64(Step))/100.;}
        }
        double NextVal=FMath::Max(0.,Flat*Ratio);
        const FLDDemoContentParameters& P=Content.Parameters;
        // Max HP's level amp (STAT.MaxHP.LevelAmpPerLevel) multiplies the whole sum before the bounds, as the projection does.
        if(AttrEnum==ELDProjectedAttribute::MaxHP&&Progression&&Progression->Level>1)
        {NextVal*=1.+double(FMath::Max<int64>(P.MaxHPLevelAmpBp,0))/10000.*double(Progression->Level-1);}
        const double Unclamped=NextVal;
        auto ClampP2=[&NextVal](const FLDDemoP2Bounds& B){NextVal=FMath::FloorToDouble(NextVal*100.+1e-9)/100.;NextVal=FMath::Clamp(NextVal,double(B.MinP2)/100.,double(B.MaxP2)/100.);};
        switch(AttrEnum)
        {
        case ELDProjectedAttribute::MaxHP: ClampP2(P.MaxHP); break;
        case ELDProjectedAttribute::AD: ClampP2(P.AD); break;
        case ELDProjectedAttribute::AP: ClampP2(P.AP); break;
        case ELDProjectedAttribute::Resist: ClampP2(P.Resist); break;
        case ELDProjectedAttribute::AttackSpeed: NextVal=FMath::Clamp(NextVal,ToDouble(P.AttackSpeed.Min),ToDouble(P.AttackSpeed.Max)); break;
        case ELDProjectedAttribute::MoveSpeed: NextVal=FMath::Clamp(NextVal,ToDouble(P.MoveSpeedCmPerSec.Min),ToDouble(P.MoveSpeedCmPerSec.Max)); break;
        case ELDProjectedAttribute::AttackRange: NextVal=FMath::Clamp(NextVal,ToDouble(P.AttackRangeCm.Min),ToDouble(P.AttackRangeCm.Max)); break;
        case ELDProjectedAttribute::HPRegen: NextVal=FMath::Clamp(NextVal,ToDouble(P.HPRegen.Min),ToDouble(P.HPRegen.Max)); break;
        case ELDProjectedAttribute::MomentumRegen: NextVal=FMath::Clamp(NextVal,0.,double(P.Momentum.MaxP2)/100.); break;
        case ELDProjectedAttribute::CritChance: NextVal=FMath::Clamp(FMath::FloorToDouble(NextVal*10000.+1e-9)/10000.,0.,1.); break;
        case ELDProjectedAttribute::CooldownHaste: NextVal=FMath::Clamp(FMath::FloorToDouble(NextVal*100.+1e-9)/100.,0.,double(P.CooldownHasteMaxP2)/100.); break;
        default: break;
        }
        FLDCombatAttributeRowView Next=*Row;
        Next.Final={FMath::RoundToInt64(NextVal*10000.),10000};
        // Clamped by a catalog bound (more than the storage-unit floor took off).
        Next.bClamped=Row->bClamped||NextVal<Unclamped-.01;
        const FString GainText=FormatProjectedGain(AttrEnum,Row->Final,Next.Final);
        Out.AttributeLines.Add(FString::Printf(TEXT("%s：%s → %s（%s）%s"),*AttrName,*AttributeRow(*Row,&Content).Final,*AttributeRow(Next,&Content).Final,*GainText,
            *CapNote(*Row,Next)));
    }
    // Also surface indirect MaxHP gain from Y13 (ArmorToHp) when Resist increases under authoritative projection.
    if(AuthBefore.IsSet()&&AuthAfter.IsSet()&&!ShownAttrs.Contains(ELDProjectedAttribute::MaxHP)
        &&AuthAfter->Final.MaxHPP2!=AuthBefore->Final.MaxHPP2)
    {
        const int32 HpIdx=int32(ELDProjectedAttribute::MaxHP);
        FLDCombatAttributeRowView BeforeRow,AfterRow;
        BeforeRow.Attribute=AfterRow.Attribute=uint8(ELDProjectedAttribute::MaxHP);
        BeforeRow.Final=AuthBefore->Contributions[HpIdx].Final;
        AfterRow.Final=AuthAfter->Contributions[HpIdx].Final;
        const FString AttrName=AttributeRow(BeforeRow).Name;
        const FString GainText=FormatProjectedGain(ELDProjectedAttribute::MaxHP,BeforeRow.Final,AfterRow.Final);
        Out.AttributeLines.Add(FString::Printf(TEXT("%s：%s → %s（%s）"),
            *AttrName,*AttributeRow(BeforeRow,&Content).Final,*AttributeRow(AfterRow,&Content).Final,*GainText));
    }
    Out.DeltaSummary=FString::Printf(TEXT("%s %d → %d"),*StatName,CurrentPoints,CurrentPoints+Step);
    // Milestones count the stat's allocated points and its installed cards (LDMilestones).
    ELDMilestoneStat Milestone=ELDMilestoneStat::Count;
    if(LDMilestones::StatOf(Stat.GetNativeId(),Milestone))
    {
        const FLDDemoMilestoneParameters& M=Content.Parameters.Milestone;
        int32 CardPoints=0;
        if(Progression)
        {
            for(const FLDCardInstanceView& Card:Progression->Cards)
            {
                LDMilestones::FStatPoints One;
                if(Card.IsInstalled()&&LDMilestones::AddCard(One,Content,Card.DefinitionId)){CardPoints+=One.Of(Milestone);}
            }
        }
        const int32 Points=CurrentPoints+FMath::Max(0,CardPoints);
        Out.Tier=LDMilestones::TierFor(M,Points);
        FString Pips;
        for(int32 Tier=1;Tier<=LDMilestones::TopTier;++Tier){Pips+=Tier<=Out.Tier?TEXT("●"):TEXT("○");}
        const int32 Next=FMath::Min(Out.Tier+1,LDMilestones::TopTier);
        const int32 Shown=Out.Tier>=LDMilestones::TopTier?Out.Tier:Next;
        Out.MilestoneProgress=Out.Tier>=LDMilestones::TopTier
            ?FString::Printf(TEXT("%s %d · 三档【%s】"),*Pips,Points,*MilestoneName(Milestone,Out.Tier))
            :FString::Printf(TEXT("%s %d/%lld · 下一档【%s】"),*Pips,Points,LDMilestones::Threshold(M,Next),*MilestoneName(Milestone,Next));
        Out.MilestoneRule=FString::Printf(TEXT("【%s】%s"),*MilestoneName(Milestone,Shown),*MilestoneRule(Content.Parameters,Milestone,Shown));
        const int32 Reached=LDMilestones::TierFor(M,Points+FMath::Max(0,AddStep));
        for(int32 Tier=Out.Tier+1;Tier<=Reached;++Tier)
        {
            Out.UnlockNotice+=(Out.UnlockNotice.IsEmpty()?FString(TEXT("将解锁")):FString())+FString::Printf(TEXT("【%s】"),*MilestoneName(Milestone,Tier));
        }
        const int32 EffectiveRefund=FMath::Max(1,RefundStep);
        const int32 After=LDMilestones::TierFor(M,Points-FMath::Min(EffectiveRefund,CurrentPoints));
        if(bCanRespec&&After<Out.Tier)
        {
            Out.bMilestoneLossWarning=true;
            FString Lost;
            for(int32 Tier=After+1;Tier<=Out.Tier;++Tier){Lost+=FString::Printf(TEXT("【%s】"),*MilestoneName(Milestone,Tier));}
            Out.RefundWarning=FString::Printf(TEXT("⚠ 退点后将失去%s"),*Lost);
        }
    }
    return Out;
}
LDMilestones::FStatPoints LDHUD::OwnMilestonePoints(const FLDProgressionView& Progression,const FLDDemoContentDefinitions& Content)
{
    LDMilestones::FStatPoints Out;
    for(const FLDStatPointsView& Row:Progression.StatPoints){LDMilestones::AddAllocated(Out,Row.StatId.ToString(),Row.Points);}
    for(const FLDCardInstanceView& Card:Progression.Cards){if(Card.IsInstalled()){LDMilestones::AddCard(Out,Content,Card.DefinitionId);}}
    return Out;
}
void LDHUD::SetStatPoints(FCardStats& Stats,const FLDProgressionView& Progression,const FLDDemoContentDefinitions& Content)
{
    const LDMilestones::FStatPoints Points=OwnMilestonePoints(Progression,Content);
    for(int32 Index=0;Index<LDMilestones::StatCount;++Index){Stats.StatPoints[Index]=Points.Points[Index];}
}
FString LDHUD::MilestoneName(ELDMilestoneStat Stat,int32 Tier)
{
    return LDTerms::MilestoneName(int32(Stat),Tier);
}
FString LDHUD::MilestoneRule(const FLDDemoContentParameters& P,ELDMilestoneStat Stat,int32 Tier)
{
    const FLDDemoMilestoneParameters& M=P.Milestone;
    switch(Stat)
    {
    case ELDMilestoneStat::Physique:
        if(Tier==1){return FString::Printf(TEXT("满血满劲也能捡血包和回复球，溢出的回复变成护盾，至多生命上限的 %s，打掉才消失。"),*HudPercent(M.StockpileShieldMaxHPBp));}
        if(Tier==2){return FString::Printf(TEXT("用生命付出的代价留成虚血 %s，期间造成伤害就按伤害量打回来。"),*HudSeconds(M.ReclaimMs));}
        if(Tier==3){return FString::Printf(TEXT("在圈里被你击杀的人，他未完成喷漆进度的 %s 转给你；你带着徽章时，每一波第一次被击退的距离减 %s（被动抗推至少保留 %s）。"),
            *HudPercent(M.TakeoverSprayBp),*HudPercent(M.HeavyCarryPushCutBp),*HudPercent(P.Grammar.PushKeepFloorBp));}
        break;
    case ELDMilestoneStat::ThickSkin:
        if(Tier==1){return FString::Printf(TEXT("受到伤害也会充劲，每次为普攻得劲的 %s，%s 至多一次。"),*HudPercent(M.DamagedMomentumBp),*HudSeconds(M.DamagedMomentumIntervalMs));}
        if(Tier==2){return FString::Printf(TEXT("护盾不会到期，只会被打掉；总量至多生命上限的 %s 加每点抗性 %s，最多 %s。"),
            *HudPercent(M.LayersCapBaseBp),*HudPercent(M.LayersCapPerResistBp),*HudPercent(M.LayersCapMaxBp));}
        if(Tier==3){return FString::Printf(TEXT("护盾不少于生命上限的 %s 时，硬控不打断你的喷漆和交章读条。"),*HudPercent(M.HoldShieldMaxHPBp));}
        break;
    case ELDMilestoneStat::Strength:
        if(Tier==1){return FString::Printf(TEXT("普攻打生命低于 %s 的野怪必定暴击。"),*HudPercent(M.FinisherHPBp));}
        if(Tier==2){return TEXT("普攻暴击时直接算作第三段。");}
        if(Tier==3){return FString::Printf(TEXT("第三段普攻命中徽章携带者积一层（一拳最多一层），%s内积满 %lld 层（过热的携带者 %lld 层）就打落他的徽章，他 %s内捡不回来。"),
            *HudSeconds(M.PickpocketWindowMs),M.PickpocketStacks,M.PickpocketOverheatStacks,*HudSeconds(M.PickpocketRegrabMs));}
        break;
    case ELDMilestoneStat::Brains:
        if(Tier==1){return FString::Printf(TEXT("小地图显示所有营地的剩余血量和有没有人在打，每 %s 刷新。"),*HudSeconds(M.ScoutRefreshMs));}
        if(Tier==2){return FString::Printf(TEXT("劲不够也能放技能，每差 1 点劲加 %s 冷却，受技能急速缩短，「技能不要钱」那天也一起打折。"),*HudSeconds(M.InstallmentMsPerMomentum));}
        if(Tier==3){return FString::Printf(TEXT("你的技能区域盖到圈上时，区域里别人的喷漆停表；盖到交章圈且圈里有对手在交章时，暂停他的读条（保进度，同一区域至多 %s，同一波每 %s 一次）。"),
            *HudSeconds(M.ZoneChannelHoldMs),*HudSeconds(M.ZoneChannelCooldownMs));}
        break;
    case ELDMilestoneStat::Agility:
        if(Tier==1){return FString::Printf(TEXT("被你拉脱的野怪回家时至多回 %s 生命。"),*HudPercent(M.LeashRegainBp));}
        if(Tier==2){return FString::Printf(TEXT("攻速 +%s；每跑 %s 米，冲刺冷却减 %s。"),*HudPercent(M.AgilityTier2AttackSpeedBp),*HudRationalMeters(M.MileageDistanceCm),*HudSeconds(M.MileageCooldownCutMs));}
        if(Tier==3){return FString::Printf(TEXT("攻速再 +%s；你携带徽章时，每 %s的声呐公开的是你 %s前的位置；进交章圈读条或过热时照样实时显形。"),
            *HudPercent(M.AgilityTier3AttackSpeedBp),*HudSeconds(P.Chase.SonarPulseMs),*HudSeconds(M.GhostDelayMs));}
        break;
    default: break;
    }
    return FString();
}
FString LDHUD::MilestoneShift(const FLDDemoMilestoneParameters& P,const LDMilestones::FStatPoints& Before,
    const LDMilestones::FStatPoints& After,bool bGains)
{
    FString Out;
    for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
    {
        const int32 From=LDMilestones::TierFor(P,Before.Points[Index]),To=LDMilestones::TierFor(P,After.Points[Index]);
        const int32 Low=bGains?From:To,High=bGains?To:From;
        for(int32 Tier=Low+1;Tier<=High;++Tier){Out+=FString::Printf(TEXT("【%s】"),*MilestoneName(ELDMilestoneStat(Index),Tier));}
    }
    return Out;
}
TArray<FString> LDHUD::MilestoneUnlockNotices(const FLDDemoContentParameters& P,const FLDMilestoneTiers& Before,const FLDMilestoneTiers& After)
{
    static constexpr const TCHAR* StatNames[]={TEXT("体格"),TEXT("脸皮"),TEXT("力道"),TEXT("脑力"),TEXT("身手")};
    TArray<FString> Out;
    for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
    {
        for(int32 Tier=Before.Tiers[Index]+1;Tier<=After.Tiers[Index];++Tier)
        {
            const ELDMilestoneStat Stat=ELDMilestoneStat(Index);
            Out.Add(FString::Printf(TEXT("%s%s【%s】：%s"),StatNames[Index],LDTerms::MilestoneTierWords[Tier],*MilestoneName(Stat,Tier),
                *MilestoneRule(P,Stat,Tier)));
        }
    }
    return Out;
}
TArray<FString> LDHUD::MilestoneLossNotices(const FLDMilestoneTiers& Before,const FLDMilestoneTiers& After)
{
    static constexpr const TCHAR* StatNames[]={TEXT("体格"),TEXT("脸皮"),TEXT("力道"),TEXT("脑力"),TEXT("身手")};
    TArray<FString> Out;
    for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
    {
        for(int32 Tier=Before.Tiers[Index];Tier>After.Tiers[Index]&&Tier>=1;--Tier)
        {
            Out.Add(FString::Printf(TEXT("失去 %s%s【%s】"),StatNames[Index],LDTerms::MilestoneTierWords[Tier],
                *MilestoneName(ELDMilestoneStat(Index),Tier)));
        }
    }
    return Out;
}
ELDAudioCue LDHUD::MilestoneCue(const FLDMilestoneTiers& Before,const FLDMilestoneTiers& After)
{
    int32 Opened=0;bool bLost=false;
    for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
    {
        if(After.Tiers[Index]>Before.Tiers[Index]){Opened=FMath::Max<int32>(Opened,After.Tiers[Index]);}
        bLost|=After.Tiers[Index]<Before.Tiers[Index];
    }
    if(Opened>=1&&Opened<=LDMilestones::TopTier){return ELDAudioCue(uint8(ELDAudioCue::MilestoneTier1)+Opened-1);}
    return bLost?ELDAudioCue::MilestoneLost:ELDAudioCue::None;
}
ELDAudioCue LDHUD::BuildAppliedCue(ELDBuildCommandKind Kind)
{
    switch(Kind)
    {
    case ELDBuildCommandKind::PickCard: return ELDAudioCue::UIChoose;
    case ELDBuildCommandKind::InstallCard: case ELDBuildCommandKind::UninstallCard: return ELDAudioCue::UIInstall;
    case ELDBuildCommandKind::SellCard: return ELDAudioCue::UISell;
    case ELDBuildCommandKind::TradeCards: return ELDAudioCue::UITradeIn;
    case ELDBuildCommandKind::ShopBuy: return ELDAudioCue::UIBuy;
    case ELDBuildCommandKind::ShopRefresh: return ELDAudioCue::UIShopRefresh;
    case ELDBuildCommandKind::Undo: return ELDAudioCue::UIUndo;
    case ELDBuildCommandKind::Respec: return ELDAudioCue::UIWash;
    case ELDBuildCommandKind::SetDelivery: return ELDAudioCue::UISwapCard;
    case ELDBuildCommandKind::SetNonAttack: return ELDAudioCue::UIToggleAttack;
    default: return ELDAudioCue::None;
    }
}
FString LDHUD::ShieldAside(double ShieldPoints,const FLDCombatOwnerView* Combat)
{
    FString Out=FString::Printf(TEXT("%s %.0f"),LDTerms::Shield,FMath::CeilToDouble(ShieldPoints));
    if(Combat&&Combat->ShieldCapP2>0){Out+=FString::Printf(TEXT("/%lld"),HudWholePoints(Combat->ShieldCapP2,false));}
    return Out;
}
LDHUD::EChannelShield LDHUD::ChannelShield(const FLDCombatOwnerView* Combat)
{
    if(!Combat||!Combat->bHasBody||Combat->HoldShieldNeedP2<=0){return EChannelShield::None;}
    return Combat->ShieldP2>0&&Combat->ShieldP2>=Combat->HoldShieldNeedP2?EChannelShield::Held:EChannelShield::Broken;
}
TArray<FString> LDHUD::MilestoneNotices(const FMilestoneNoticeCounts& Before,const FMilestoneNoticeCounts& After)
{
    TArray<FString> Out;
    if(After.LeashHeld>Before.LeashHeld){Out.Add(TEXT("【游斗】拉脱的野怪回家没回血"));}
    if(After.Takeovers>Before.Takeovers){Out.Add(TEXT("【接盘】对方的进度转到你身上"));}
    if(After.Knocked>Before.Knocked){Out.Add(TEXT("【掏兜】徽章被你打落"));}
    if(After.KnockedOff>Before.KnockedOff){Out.Add(TEXT("你的徽章被【掏兜】打落"));}
    if(After.ZoneChannelHolds>Before.ZoneChannelHolds){Out.Add(LDTerms::ZoneChannelHold);}
    if(After.HeavyCarryCuts>Before.HeavyCarryCuts){Out.Add(LDTerms::HeavyCarryCut);}
    if(After.Boosts>Before.Boosts){Out.Add(LDTerms::BoostNotice);}
    return Out;
}
ELDAudioCue LDHUD::MilestoneNoticeCue(const FMilestoneNoticeCounts& Before,const FMilestoneNoticeCounts& After)
{
    if(After.Takeovers>Before.Takeovers){return ELDAudioCue::MilestoneTakeover;}
    if(After.Knocked>Before.Knocked){return ELDAudioCue::MilestonePickKnock;}
    return ELDAudioCue::None;
}
FName LDHUD::ActiveInSlot(const FLDProgressionView& Progression,uint8 Slot)
{
    const FLDActiveSlotView* Active=Progression.Actives.FindByPredicate([Slot](const FLDActiveSlotView& A){return A.Slot==Slot;});
    return Active?Active->DefinitionId:NAME_None;
}
FString LDHUD::SlotKey(uint8 Slot)
{
    return Slot==0?FString(TEXT("Q")):Slot==1?FString(TEXT("W")):Slot==2?FString(TEXT("E")):FString::Printf(TEXT("槽 %d"),int32(Slot));
}
FString LDHUD::FSlotKeys::Of(uint8 Slot) const
{
    return Slot<3&&!Keys[Slot].IsEmpty()?Keys[Slot]:SlotKey(Slot);
}
FString LDHUD::BuildBlockedText(ELDGrowthReason Reason)
{
    switch(Reason)
    {
    case ELDGrowthReason::None: return FString();
    case ELDGrowthReason::Dead: return LDTerms::DeadNoLearn;
    default: return GrowthReasonText(Reason);
    }
}
LDHUD::FBuildGateView LDHUD::BuildGate(LDProgression::EMatchStage Stage,ELDLifePhase LifePhase)
{
    LDProgression::FBuildContext Context;
    Context.Stage=Stage;
    Context.LifePhase=LifePhase;
    const auto Gate=[&](ELDGrowthReason Reason,bool& bAllowed,FString& Blocked)
    {
        bAllowed=Reason==ELDGrowthReason::None;
        Blocked=BuildBlockedText(Reason);
    };
    FBuildGateView View;
    Gate(LDProgression::CommandGate(ELDBuildCommandKind::AllocatePoints,Context),View.bCanAllocate,View.AllocateBlocked);
    Gate(LDProgression::CommandGate(ELDBuildCommandKind::SetDelivery,Context),View.bCanDeliver,View.DeliverBlocked);
    // A card install, move or uninstall is admitted exactly as growth admits it (LDProgression::InstallGate).
    Gate(LDProgression::InstallGate(Context),View.bCanInstall,View.InstallBlocked);
    Gate(LDProgression::CommandGate(ELDBuildCommandKind::ShopBuy,Context),View.bCanShop,View.ShopBlocked);
    Gate(LDProgression::CommandGate(ELDBuildCommandKind::Respec,Context),View.bCanRespec,View.RespecBlocked);
    Gate(LDProgression::CommandGate(ELDBuildCommandKind::PickCard,Context),View.bCanCardOffer,View.CardOfferBlocked);
    View.bInRest=Stage==LDProgression::EMatchStage::Rest||Stage==LDProgression::EMatchStage::RestLocked;
    return View;
}
FString LDHUD::BuildReceiptText(const FLDBuildReceipt& Receipt,const FLDDemoContentDefinitions* Content,const FSlotKeys& Keys)
{
    if(Receipt.Header.Outcome!=ELDReceiptOutcome::Applied)
    {
        return TEXT("没有生效：")+BuildBlockedText(LDGrowthWire::Reason(Receipt.Header.Reason));
    }
    const FString Missing(TEXT("回执缺少结果。"));
    switch(Receipt.Kind)
    {
    case ELDBuildCommandKind::ShopBuy:
        // What was bought, then what it cost and the points left (the shop takes them: PointsDelta is negative).
        return (Receipt.DefinitionId.IsNone()?FString(LDTerms::BuildCardOfferBought)
            :LDTerms::CardStored(ContentName(Content,Receipt.DefinitionId.ToString()),FString()))
            +LDTerms::ShopPaid(-Receipt.PointsDelta,Receipt.UnspentPointsAfter);
    case ELDBuildCommandKind::ShopRefresh:
        return FString(LDTerms::ShopRefreshed)+LDTerms::ShopPaid(-Receipt.PointsDelta,Receipt.UnspentPointsAfter);
    case ELDBuildCommandKind::SetDelivery:
        if(Receipt.DefinitionId.IsNone()){return Missing;}
        return LDTerms::LearnedInto(ContentName(Content,Receipt.DefinitionId.ToString()),Keys.Of(Receipt.LearnedSlot));
    case ELDBuildCommandKind::SetNonAttack:
    {
        const FString Line=FString::Printf(TEXT("%s 设为%s"),*Keys.Of(Receipt.LearnedSlot),Receipt.bNonAttack?LDTerms::NonAttack:LDTerms::Attack);
        return Receipt.UninstalledCards.IsEmpty()?Line:FString::Printf(TEXT("%s，卸下 %d 张牌"),*Line,Receipt.UninstalledCards.Num());
    }
    case ELDBuildCommandKind::AllocatePoints:
    {
        int64 Spent=0;for(const uint8 Count:Receipt.PointsSpent){Spent+=Count;}
        return LDTerms::PointsAdded(Spent,Receipt.UnspentPointsAfter);
    }
    case ELDBuildCommandKind::Respec:
        return Receipt.PointsRefunded>0?LDTerms::Respecced(Receipt.PointsRefunded,Receipt.UnspentPointsAfter):Missing;
    case ELDBuildCommandKind::PickCard:
    {
        if(Receipt.CardId.IsNone()){return Missing;}
        const FString Name=ContentName(Content,Receipt.CardId.ToString());
        if(Receipt.bCardInstalled){return LDTerms::CardInstalled(Name);}
        return LDTerms::CardStored(Name,BuildBlockedText(LDGrowthWire::Reason(Receipt.InstallStoredReason)));
    }
    case ELDBuildCommandKind::InstallCard:
        if(Receipt.CardId.IsNone()||!Receipt.bCardInstalled){return Missing;}
        return LDTerms::CardInstalled(ContentName(Content,Receipt.CardId.ToString()));
    case ELDBuildCommandKind::UninstallCard:
        if(Receipt.CardId.IsNone()||Receipt.bCardInstalled){return Missing;}
        return LDTerms::CardRemoved(ContentName(Content,Receipt.CardId.ToString()));
    case ELDBuildCommandKind::SkipCards: return Receipt.PointsDelta>0?LDTerms::PointsGained(Receipt.PointsDelta):FString(LDTerms::CardsSkipped);
    case ELDBuildCommandKind::RerollCards: return LDTerms::CardsRerolled(Receipt.CardRerollsAfter);
    case ELDBuildCommandKind::SellCard: return Receipt.PointsDelta>0?LDTerms::PointsGained(Receipt.PointsDelta):Missing;
    case ELDBuildCommandKind::TradeCards: return FString(LDTerms::CardsTraded);
    case ELDBuildCommandKind::Undo:
        return Receipt.PointsDelta>0?FString::Printf(TEXT("已撤回购买，退回 %lld 属性点"),Receipt.PointsDelta)
            :Receipt.PointsDelta<0?FString::Printf(TEXT("已撤回出售，扣回 %lld 属性点"),-Receipt.PointsDelta):Missing;
    default: return Missing;
    }
}
FString LDHUD::ElementName(ELDDemoElement Element)
{
    switch(Element)
    {
    case ELDDemoElement::Fire: return LDTerms::ElementFire;
    case ELDDemoElement::Water: return LDTerms::ElementWater;
    case ELDDemoElement::Electric: return LDTerms::ElementElectric;
    case ELDDemoElement::Chill: return LDTerms::ElementChill;
    case ELDDemoElement::Rot: return LDTerms::ElementRot;
    default: return FString::Printf(TEXT("未知元素 #%d"),int32(Element));
    }
}
FName LDHUD::CardKey(FName Definition,uint16 Serial)
{
    return FName(Definition,int32(Serial));
}
FName LDHUD::CardDefinition(FName Key)
{
    return FName(Key,0);
}
uint16 LDHUD::CardSerial(FName Key)
{
    return uint16(FMath::Clamp(Key.GetNumber(),0,int32(MAX_uint16)));
}
const FLDCardInstanceView* LDHUD::FindCard(const FLDProgressionView& Progression,FName Key)
{
    const uint16 Serial=CardSerial(Key);
    return Serial==0?nullptr:Progression.Cards.FindByPredicate([Serial](const FLDCardInstanceView& Card){return Card.Serial==Serial;});
}
const FLDDemoCardDefinition* LDHUD::CardDefinitionOf(const FLDDemoContentDefinitions* Content,FName KeyOrId)
{
    if(!Content||KeyOrId.IsNone()){return nullptr;}
    const FString Id=CardDefinition(KeyOrId).ToString();
    return Content->FindCard(Id);
}
int32 LDHUD::OwnedCopies(const FLDProgressionView& Progression,FName Definition)
{
    const FName Id=CardDefinition(Definition);
    return Progression.Cards.FilterByPredicate([Id](const FLDCardInstanceView& Card){return Card.DefinitionId==Id;}).Num();
}
FString LDHUD::CardStatId(const FLDDemoContentDefinitions* Content,FName KeyOrId)
{
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,KeyOrId);
    if(!Definition){return FString();}
    const FLDDemoStatDefinition* Stat=Content->Stats.FindByPredicate([Definition](const FLDDemoStatDefinition& Row){return Row.GetNativeId()==Definition->GetStat();});
    return Stat?Stat->Id:FString();
}
LDHUD::FCardFaceView LDHUD::CardFace(FName DefinitionId,const FLDDemoContentDefinitions* Content,const FCardStats& Stats)
{
    FCardFaceView Card;
    Card.DefinitionId=CardDefinition(DefinitionId);
    const FString Id=Card.DefinitionId.ToString();
    Card.Name=ContentName(Content,Id);
    Card.Glyph=IconGlyph(Card.Name);
    const FLDDemoDisplayDefinition* Display=Content?Content->FindDisplay(Id):nullptr;
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card.DefinitionId);
    if(Display){Card.IconId=Display->IconId;}
    if(!Definition||!Display)
    {
        Card.SentencePlain=Card.Sentence=Content?FString(TEXT("内容目录中找不到这张牌")):FString(TEXT("内容数据同步中"));
        return Card;
    }
    Card.Form=Definition->Form;
    Card.Type=Definition->Type;
    Card.bChooseElement=!Definition->ChooseElements.IsEmpty();
    Card.KindLine=FString::Printf(TEXT("%s · %s"),LDTerms::CardFormName(uint8(Definition->Form)),LDTerms::CardTypeName(uint8(Definition->Type)));
    Card.StatId=CardStatId(Content,Card.DefinitionId);
    if(!Card.StatId.IsEmpty())
    {
        Card.KindLine+=FString::Printf(TEXT(" · +1 %s"),*ContentName(Content,Card.StatId));
    }
    // Card payloads use generic growth, including their own damage.
    const FLDDemoAbilityValues Values=LDDemoCardText::FaceValues(*Definition,Content->Parameters);
    const FCardText Sentence=CardText(Display->DescriptionText,Values,Stats,Content->Parameters.SkillGrowthPerLevelBp);
    Card.Sentence=Sentence.Rich;Card.SentencePlain=Sentence.Plain;
    Card.Keywords=KeywordLines(Sentence.Keywords,&Content->Parameters);
    Card.Foot=Display->FootText;Card.Detail=Display->DetailText;
    Card.bKnown=Sentence.bComplete;
    return Card;
}
namespace
{
    // Installed cards: each takes one place of the shared workshop capacity.
    int32 HudInstalledCards(const FLDProgressionView& Progression)
    {
        return Progression.Cards.FilterByPredicate([](const FLDCardInstanceView& Card){return Card.IsInstalled();}).Num();
    }
    // A card's place as growth names it (LDProgression::FLDCardTarget) from its view.
    FLDCardTarget HudTarget(ELDCardTargetKind Kind,FName Active,ELDDemoElement Element)
    {
        FLDCardTarget Target;Target.Kind=Kind;Target.Active=Active;Target.Element=Element;
        return Target;
    }
}
LDHUD::EStorageColumn LDHUD::BoardColumn(int32 Position)
{
    static const EStorageColumn Order[StorageColumnCount]={EStorageColumn::SlotQ,EStorageColumn::SlotW,
        EStorageColumn::SlotE,EStorageColumn::Dash,EStorageColumn::Body};
    return Order[FMath::Clamp(Position,0,StorageColumnCount-1)];
}
FString LDHUD::ColumnLabel(EStorageColumn Column)
{
    switch(Column)
    {
    case EStorageColumn::SlotQ: return TEXT("Q");
    case EStorageColumn::SlotW: return TEXT("W");
    case EStorageColumn::SlotE: return TEXT("E");
    case EStorageColumn::Dash: return TEXT("D");
    default: return LDTerms::ColumnBody;
    }
}
bool LDHUD::CardColumn(const FLDProgressionView& Progression,ELDCardTargetKind Kind,FName Active,EStorageColumn& OutColumn)
{
    switch(Kind)
    {
    case ELDCardTargetKind::Dash: OutColumn=EStorageColumn::Dash;return true;
    case ELDCardTargetKind::Body: OutColumn=EStorageColumn::Body;return true;
    case ELDCardTargetKind::Skill:
        for(const FLDActiveSlotView& Held:Progression.Actives)
        {if(Held.DefinitionId==Active&&Held.Slot<3){OutColumn=SlotColumn(Held.Slot);return true;}}
        return false;
    default: return false;
    }
}
LDHUD::EStorageColumn LDHUD::SlotColumn(uint8 Slot)
{
    return Slot==0?EStorageColumn::SlotQ:Slot==1?EStorageColumn::SlotW:Slot==2?EStorageColumn::SlotE:EStorageColumn::Body;
}
LDHUD::FStorageView LDHUD::CardStorage(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,
    const TSet<FName>* Seen)
{
    FStorageView View;
    View.Columns.SetNum(StorageColumnCount);
    for(int32 Index=0;Index<StorageColumnCount;++Index)
    {
        FStorageColumnView& Column=View.Columns[Index];
        Column.Column=static_cast<EStorageColumn>(Index);
        // A slot column is never named by a key (the player's bindings and slot order move the keys): its place name is
        // its active's, which the storage looks up only when a notice names it.
        if(Index>=1&&Index<=3){Column.Active=ActiveInSlot(Progression,uint8(Index-1));}
        Column.Title=Column.Column==EStorageColumn::Body?FString(LDTerms::ColumnBody):Column.Column==EStorageColumn::Dash?FString(LDTerms::Dash)
            :Column.Active.IsNone()?FString(LDTerms::ColumnEmptySlot):FString();
    }
    if(!Progression.bValid){return View;}
    View.Capacity=Progression.CardCapacity;
    // Copies of one definition in one place share a face: the library groups by definition, a column by definition and element.
    for(const FLDCardInstanceView& Owned:Progression.Cards)
    {
        const FName Key=CardKey(Owned.DefinitionId,Owned.Serial);
        if(!Owned.IsInstalled())
        {
            FStoredView* Group=View.Stored.FindByPredicate([&Owned](const FStoredView& Row){return CardDefinition(Row.Card)==Owned.DefinitionId;});
            if(!Group){Group=&View.Stored.AddDefaulted_GetRef();Group->Card=Key;Group->Copies=0;}
            Group->Keys.Add(Key);
            Group->Copies=Group->Keys.Num();
            if(!Seen||!Seen->Contains(Key)){Group->bFresh=true;}
            continue;
        }
        ++View.Installed;
        EStorageColumn Column=EStorageColumn::Body;
        if(!CardColumn(Progression,Owned.Target.Kind,Owned.Target.Active,Column)){continue;}
        const FString Note=Owned.Target.Element==ELDDemoElement::None?FString():ElementName(Owned.Target.Element);
        TArray<FEquippedView>& Entries=View.Columns[int32(Column)].Entries;
        FEquippedView* Group=Entries.FindByPredicate([&Owned,&Note](const FEquippedView& Row)
            {return CardDefinition(Row.Card)==Owned.DefinitionId&&Row.Note==Note;});
        if(!Group){Group=&Entries.AddDefaulted_GetRef();Group->Card=Key;Group->Note=Note;}
        Group->Keys.Add(Key);
        Group->Copies=Group->Keys.Num();
    }
    for(const FStoredView& Row:View.Stored){View.Fresh+=Row.bFresh?1:0;}
    return View;
}
TArray<LDHUD::FCardDrop> LDHUD::CardDrops(FName Key,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content)
{
    TArray<FCardDrop> Out;
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Key);
    const FLDCardInstanceView* Owned=FindCard(Progression,Key);
    // The server refuses a new install past the capacity (WorkshopFull); a move frees its own slot first.
    if(!Definition||!Owned||!Progression.bValid||(!Owned->IsInstalled()&&WorkshopFull(Progression,Content))){return Out;}
    const FLDGrowthBuild Build=LDProgression::BuildFromView(*Content,Progression);
    const ELDDemoElement Element=Definition->ChooseElements.IsEmpty()?ELDDemoElement::None:Definition->ChooseElements[0];
    const auto Try=[&](ELDCardTargetKind Kind,FName Active)
    {
        // Growth's install rule decides the place (any listed element stands for Y25's choice); a move leaves its place first.
        const FLDCardTarget Target=HudTarget(Kind,Active,Element);
        if(LDProgression::CheckInstall(*Content,Build,Owned->DefinitionId,Target,Owned->Serial).Reason!=ELDGrowthReason::None){return;}
        FCardDrop Drop;Drop.Kind=Kind;Drop.TargetId=Active;Drop.Elements=Definition->ChooseElements;
        if(!CardColumn(Progression,Kind,Active,Drop.Column)){return;}
        // Moving a card onto the place it already holds is no drop.
        if(Owned->IsInstalled()&&Owned->Target.Kind==Kind&&Owned->Target.Active==Active&&Definition->ChooseElements.IsEmpty()){return;}
        Out.Add(MoveTemp(Drop));
    };
    switch(Definition->Form)
    {
    case ELDCardForm::Dash: Try(ELDCardTargetKind::Dash,NAME_None);break;
    case ELDCardForm::Body:
        // A combo_cast body card names the Q/W/E skill its third basic step releases (Q first).
        if(LDSkillCraft::PicksSkill(*Definition))
        {
            for(uint8 Slot=0;Slot<3;++Slot){const FName Held=ActiveInSlot(Progression,Slot);if(!Held.IsNone()){Try(ELDCardTargetKind::Body,Held);}}
        }
        else{Try(ELDCardTargetKind::Body,NAME_None);}
        break;
    case ELDCardForm::Skill:
    case ELDCardForm::Build:
        for(uint8 Slot=0;Slot<3;++Slot)
        {
            const FName Held=ActiveInSlot(Progression,Slot);
            if(!Held.IsNone()){Try(ELDCardTargetKind::Skill,Held);}
        }
        // An element card also goes on the body (its element on the basics).
        if(LDSkillCraft::SitsOnBody(*Definition)){Try(ELDCardTargetKind::Body,NAME_None);}
        break;
    default: break;
    }
    return Out;
}
const LDHUD::FCardDrop* LDHUD::FindDrop(const TArray<FCardDrop>& Drops,EStorageColumn Column,FName Host)
{
    if(!Host.IsNone())
    {
        if(const FCardDrop* OnHost=Drops.FindByPredicate([Column,Host](const FCardDrop& D){return D.Column==Column&&D.Host==Host;})){return OnHost;}
    }
    return Drops.FindByPredicate([Column](const FCardDrop& D){return D.Column==Column&&D.Host.IsNone();});
}
TArray<LDHUD::FCardDrop> LDHUD::ReplaceDrops(FName Key,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content)
{
    TArray<FCardDrop> Out;
    const FLDCardInstanceView* Self=FindCard(Progression,Key);
    if(!Self||Self->IsInstalled()||!CardDefinitionOf(Content,Key)){return Out;}
    // With room in the workshop only a ruleset's limit of one place asks for a replace, on the columns that take nothing now.
    if(!WorkshopFull(Progression,Content)&&!(Content&&Content->Build.HasInstallLimits())){return Out;}
    const TArray<FCardDrop> Open=CardDrops(Key,Progression,Content);
    // The same card with one slot free: every place it takes stands on the tile of each installed card in that column.
    FLDProgressionView Freed=Progression;
    for(const FLDCardInstanceView& Replaced:Progression.Cards)
    {
        if(!Replaced.IsInstalled()){continue;}
        for(FLDCardInstanceView& Row:Freed.Cards){if(Row.Serial==Replaced.Serial){Row.Target=FLDCardTargetView();}}
        EStorageColumn Column=EStorageColumn::Body;
        if(CardColumn(Progression,Replaced.Target.Kind,Replaced.Target.Active,Column))
        {
            for(const FCardDrop& Landing:CardDrops(Key,Freed,Content))
            {
                if(Landing.Column!=Column||Open.ContainsByPredicate([Column](const FCardDrop& Each){return Each.Column==Column;})){continue;}
                FCardDrop Drop=Landing;Drop.Host=CardKey(Replaced.DefinitionId,Replaced.Serial);Drop.Replacing=Drop.Host;
                Out.Add(MoveTemp(Drop));
                break;
            }
        }
        for(FLDCardInstanceView& Row:Freed.Cards){if(Row.Serial==Replaced.Serial){Row.Target=Replaced.Target;}}
    }
    return Out;
}
TArray<LDHUD::FCardDrop> LDHUD::ColumnReplaceDrops(FName Key,EStorageColumn Column,const FLDProgressionView& Progression,
    const FLDDemoContentDefinitions* Content)
{
    TArray<FCardDrop> Out;
    const FLDCardInstanceView* Self=FindCard(Progression,Key);
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Key);
    if(!Self||Self->IsInstalled()||!Definition||!Progression.bValid||!Content){return Out;}
    // The server's InstallCard with ReplacingSerial takes the replaced card off first and then runs the one install rule
    // (CheckInstall, capacity from the level and exclusivity included): each installed card of the column is taken off a
    // trial view, and the card lands there only when the install rule accepts it without that card.
    for(const FLDCardInstanceView& Replaced:Progression.Cards)
    {
        if(!Replaced.IsInstalled()){continue;}
        EStorageColumn ReplacedCol=EStorageColumn::Body;
        if(!CardColumn(Progression,Replaced.Target.Kind,Replaced.Target.Active,ReplacedCol)||ReplacedCol!=Column){continue;}
        FLDProgressionView Freed=Progression;
        for(FLDCardInstanceView& Row:Freed.Cards){if(Row.Serial==Replaced.Serial){Row.Target=FLDCardTargetView();}}
        const TArray<FCardDrop> FreeTargets=CardDrops(Key,Freed,Content);
        const FCardDrop* Landing=FreeTargets.FindByPredicate([Column](const FCardDrop& D){return D.Column==Column;});
        if(!Landing){continue;}
        FCardDrop Drop=*Landing;
        Drop.Host=CardKey(Replaced.DefinitionId,Replaced.Serial);
        Drop.Replacing=Drop.Host;
        Out.Add(MoveTemp(Drop));
    }
    return Out;
}
bool LDHUD::WorkshopFull(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content)
{
    if(!Content||!Progression.bValid){return false;}
    return HudInstalledCards(Progression)>=Progression.CardCapacity;
}
bool LDHUD::PlacesFull(FName Definition,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content)
{
    if(!Content||!Progression.bValid||!Content->Build.HasInstallLimits()){return false;}
    // The default place is a full one only when no other place that takes the card has room (LDProgression::DefaultCardTarget).
    const FLDGrowthBuild Build=LDProgression::BuildFromView(*Content,Progression);
    FLDCardTarget Target;
    if(!LDProgression::DefaultCardTarget(*Content,Build,Definition,Target)){return false;}
    const LDProgression::EInstallFit Fit=LDProgression::CheckInstall(*Content,Build,Definition,Target).Fit;
    return Fit==LDProgression::EInstallFit::SlotFull||Fit==LDProgression::EInstallFit::AmpFull;
}
FString LDHUD::InstallRefusal(FName Key,EStorageColumn Column,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content)
{
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Key);
    const FLDCardInstanceView* Owned=FindCard(Progression,Key);
    if(!Definition||!Owned||!Progression.bValid){return FString();}
    const FLDGrowthBuild Build=LDProgression::BuildFromView(*Content,Progression);
    const ELDDemoElement Element=Definition->ChooseElements.IsEmpty()?ELDDemoElement::None:Definition->ChooseElements[0];
    for(uint8 Slot=0;Slot<3;++Slot)
    {
        const FName Held=ActiveInSlot(Progression,Slot);
        EStorageColumn Place{};
        if(Held.IsNone()||!CardColumn(Progression,ELDCardTargetKind::Skill,Held,Place)||Place!=Column){continue;}
        const LDProgression::FInstallCheck Check=LDProgression::CheckInstall(*Content,Build,Owned->DefinitionId,
            HudTarget(ELDCardTargetKind::Skill,Held,Element),Owned->Serial);
        return Check.Reason==ELDGrowthReason::None?FString():InstallFitReason(Check,*Content,HudInstalledCards(Progression),Progression.CardCapacity);
    }
    return FString();
}
FString LDHUD::StoredPlaceText(FName Key,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content)
{
    // Where it fits shows on the board; only a full build (or, under a ruleset's limits, full places) is worth a line.
    if(!CardDrops(Key,Progression,Content).IsEmpty()){return FString();}
    if(!WorkshopFull(Progression,Content))
    {return ReplaceDrops(Key,Progression,Content).IsEmpty()?FString():FString(LDTerms::PlacesFullHint);}
    return ReplaceDrops(Key,Progression,Content).IsEmpty()?LDTerms::WorkshopFullNoPlace(Progression.CardCapacity)
        :LDTerms::WorkshopFullHint(Progression.CardCapacity);
}
namespace
{
double HudCm(const FLDDemoRational& Value){return Value.ToDouble();}
// RatioBp of StatP2, as the card text reads a coefficient.
int64 HudRatioTerm(int64 RatioBp,int64 StatP2){return RatioBp>0&&StatP2>0?StatP2/10000*RatioBp+StatP2%10000*RatioBp/10000:int64(0);}
ELDDemoElement HudCraftElement(ELDDemoEffectOp Op)
{
    switch(Op)
    {
    case ELDDemoEffectOp::Burn: return ELDDemoElement::Fire;
    case ELDDemoEffectOp::Wet: return ELDDemoElement::Water;
    case ELDDemoEffectOp::Electrify: return ELDDemoElement::Electric;
    case ELDDemoEffectOp::Chill: return ELDDemoElement::Chill;
    case ELDDemoEffectOp::Rot: return ELDDemoElement::Rot;
    default: return ELDDemoElement::None;
    }
}
LDHUD::FCraftNumbers HudCraftNumbers(const LDHUD::FCraftTerms& Terms,const LDHUD::FCardStats& Stats)
{
    LDHUD::FCraftNumbers Out;
    Out.MomentumCostP2=Terms.Values.MomentumCostP2;Out.bHealthCost=Terms.bHealthCost;Out.CooldownMs=Terms.Values.CooldownMs;Out.WindupMs=Terms.WindupMs;
    Out.RangeCm=LDCombatSourceRules::FlightRangeCm(Terms.Target.Mode,Terms.Values,HudCm(Terms.Target.RangeCm));
    Out.FlightSpeedCmPerSec=LDCombatSourceRules::FlightSpeedCmPerSec(Terms.Target,Terms.Values);
    Out.KineticDamageBp=Terms.KineticDamageBp;
    // A package as the card text reads it (CardValue): a shield or heal reads the whole max HP, damage only the part above the base.
    // Damage is the server's raw hit (LDHUD::DamagePackageP2).
    const auto Package=[&Stats,&Terms](const FLDDemoEffectDefinition& Effect,bool bWholeMaxHP,bool bFactor)
    {
        if(bFactor){return LDHUD::DamagePackageP2(Effect,Stats,bWholeMaxHP,true,Terms.PackageBp);}
        return Effect.BaseP2+HudRatioTerm(Effect.ADRatioBp,Stats.ADP2)+HudRatioTerm(Effect.APRatioBp,Stats.APP2)
            +HudRatioTerm(Effect.MaxHPRatioBp,bWholeMaxHP?Stats.MaxHPP2:Stats.BonusMaxHPP2)
            +HudRatioTerm(Effect.ArmorRatioBp,Stats.ResistP2)+HudRatioTerm(Effect.ResistRatioBp,Stats.ResistP2);
    };
    const auto Sustained=[&Terms](int64 P2){return LDCombatSourceRules::GrowByBp(P2,Terms.SustainBp);};
    for(const FLDDemoEffectDefinition& Effect:Terms.Values.Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        if(const ELDDemoElement Element=HudCraftElement(Op);Element!=ELDDemoElement::None){Out.Elements.AddUnique(Element);}
        switch(Op)
        {
        case ELDDemoEffectOp::Damage:
            Out.DamageP2+=Package(Effect,false,true);
            break;
        case ELDDemoEffectOp::ZoneDamage: Out.ZoneDamageP2=Package(Effect,false,true);break;
        case ELDDemoEffectOp::Shield: Out.ShieldP2=Sustained(Package(Effect,true,false));Out.ShieldMs=Effect.DurationMs;break;
        case ELDDemoEffectOp::Heal: Out.HealP2=Sustained(Package(Effect,true,false));break;
        case ELDDemoEffectOp::DispelSlow: Out.bDispelSlow=true;break;
        case ELDDemoEffectOp::Pull: Out.PullCm=HudCm(Effect.DistanceCm);Out.bPullCenter=Effect.bCenterOnly;break;
        case ELDDemoEffectOp::DashBack: Out.DashBackCm=HudCm(Effect.DistanceCm);break;
        case ELDDemoEffectOp::MomentumGain: Out.MomentumGainP2=Effect.BaseP2;break;
        case ELDDemoEffectOp::MomentumSteal: Out.MomentumStealP2=Effect.BaseP2;break;
        case ELDDemoEffectOp::Zone: Out.ZoneRadiusCm=HudCm(Effect.RadiusCm);Out.ZoneMs=Effect.DurationMs;Out.ZonePulses=Effect.Count;break;
        case ELDDemoEffectOp::ZoneSlow: Out.ZoneSlowBp=Effect.RatioBp;break;
        case ELDDemoEffectOp::ZoneBurn: Out.ZoneBurn=Effect.Count;break;
        case ELDDemoEffectOp::ZoneWet: Out.bZoneWet=true;break;
        case ELDDemoEffectOp::Bag:
            // Its life at the owner's level and max HP, the server's own formula (LDSkillCraft::BagLifeP2: base, the per-level
            // part above level 1, the 筑墙 share of the caster's max HP, a dynamite bag's ratio).
            Out.BagMs=Effect.DurationMs;Out.BagHPP2=LDSkillCraft::BagLifeP2(Effect,int64(Stats.Level),Stats.MaxHPP2);break;
        case ELDDemoEffectOp::ContactTrap:
            Out.TrapMs=Effect.DurationMs;Out.TrapRadiusCm=HudCm(Effect.RadiusCm);
            Out.Other.AddUnique(LDHUD::EffectLine(Effect));
            break;
        case ELDDemoEffectOp::Burn: Out.Burn=Effect.Count;break;
        case ELDDemoEffectOp::Breach: Out.Breach=Effect.Count;break;
        case ELDDemoEffectOp::Slow: Out.SlowBp=Effect.RatioBp;Out.SlowMs=Effect.DurationMs;break;
        case ELDDemoEffectOp::Stun: Out.StunMs=Effect.DurationMs;break;
        case ELDDemoEffectOp::Knockback: Out.KnockbackCm=HudCm(Effect.DistanceCm);break;
        case ELDDemoEffectOp::SelfArea: Out.RadiusCm=HudCm(Effect.RadiusCm);break;
        case ELDDemoEffectOp::GroundImpact:
            Out.RadiusCm=HudCm(Effect.RadiusCm);Out.ImpactDelayMs=Effect.DelayMs;break;
        // The element ops are counted above; anything else keeps its generic line when it has one.
        default:
            if(HudCraftElement(Op)==ELDDemoElement::None)
            {
                if(FString Line=LDHUD::EffectLine(Effect);!Line.IsEmpty()){Out.Other.AddUnique(MoveTemp(Line));}
            }
            break;
        }
    }
    Out.Elements.Sort([](ELDDemoElement A,ELDDemoElement B){return uint8(A)<uint8(B);});
    return Out;
}
FString HudCraftDamage(const LDHUD::FCraftNumbers& N)
{
    return LDHUD::DamageText(N.DamageP2);
}
// One change from Before to After: "Label 45 → 75", or "Label +2" when the skill had none of it.
void HudCraftChange(TArray<FString>& Out,const TCHAR* Label,const FString& Before,const FString& After,bool bHadNone)
{
    if(Before==After){return;}
    Out.Add(bHadNone?FString::Printf(TEXT("%s +%s"),Label,*After):FString::Printf(TEXT("%s %s → %s"),Label,*Before,*After));
}
// Two P2 amounts as whole numbers, or with one decimal when a real change would round away ("12.4 → 12.6", never "12 → 12").
void HudWholePair(int64 AP2,int64 BP2,FString& OutA,FString& OutB)
{
    OutA=FString::Printf(TEXT("%lld"),(AP2+50)/100);OutB=FString::Printf(TEXT("%lld"),(BP2+50)/100);
    if(AP2!=BP2&&OutA==OutB){OutA=FString::Printf(TEXT("%.1f"),double(AP2)/100.);OutB=FString::Printf(TEXT("%.1f"),double(BP2)/100.);}
}
TArray<FString> HudCraftChanges(const LDHUD::FCraftNumbers& A,const LDHUD::FCraftNumbers& B,FString& Impact)
{
    TArray<FString> Out;
    const auto WholeChange=[&Out](const TCHAR* Label,int64 AP2,int64 BP2)
    {
        FString From,To;HudWholePair(AP2,BP2,From,To);
        HudCraftChange(Out,Label,From,To,AP2<=0);
    };
    WholeChange(TEXT("伤害"),A.DamageP2,B.DamageP2);
    for(const ELDDemoElement Element:B.Elements)
    {
        if(!A.Elements.Contains(Element)){Out.Add(FString(TEXT("+"))+LDHUD::ElementName(Element));}
    }
    HudCraftChange(Out,LDTerms::Burn,FString::Printf(TEXT("%d 层"),A.Burn),FString::Printf(TEXT("%d 层"),B.Burn),A.Burn<=0);
    HudCraftChange(Out,LDTerms::Breach,FString::Printf(TEXT("%d 层"),A.Breach),FString::Printf(TEXT("%d 层"),B.Breach),A.Breach<=0);
    HudCraftChange(Out,LDTerms::Slow,HudPercent(A.SlowBp)+TEXT(" ")+HudSeconds(A.SlowMs),HudPercent(B.SlowBp)+TEXT(" ")+HudSeconds(B.SlowMs),A.SlowMs<=0);
    HudCraftChange(Out,LDTerms::Stun,HudSeconds(A.StunMs),HudSeconds(B.StunMs),A.StunMs<=0);
    HudCraftChange(Out,LDTerms::WorkshopKnockback,HudMeters(A.KnockbackCm)+TEXT(" 米"),HudMeters(B.KnockbackCm)+TEXT(" 米"),A.KnockbackCm<=0.);
    HudCraftChange(Out,TEXT("拉近"),HudMeters(A.PullCm)+TEXT(" 米"),HudMeters(B.PullCm)+TEXT(" 米"),A.PullCm<=0.);
    HudCraftChange(Out,TEXT("后撤"),HudMeters(A.DashBackCm)+TEXT(" 米"),HudMeters(B.DashBackCm)+TEXT(" 米"),A.DashBackCm<=0.);
    HudCraftChange(Out,TEXT("得劲"),HudPoints(A.MomentumGainP2),HudPoints(B.MomentumGainP2),A.MomentumGainP2<=0);
    HudCraftChange(Out,TEXT("夺劲"),HudPoints(A.MomentumStealP2),HudPoints(B.MomentumStealP2),A.MomentumStealP2<=0);
    WholeChange(LDTerms::Shield,A.ShieldP2,B.ShieldP2);
    WholeChange(TEXT("治疗"),A.HealP2,B.HealP2);
    if(B.bDispelSlow&&!A.bDispelSlow){Out.Add(FString(TEXT("+解除"))+LDTerms::Slow);}
    HudCraftChange(Out,TEXT("区域"),HudSeconds(A.ZoneMs)+TEXT(" ")+FString::FromInt(A.ZonePulses)+TEXT(" 跳"),
        HudSeconds(B.ZoneMs)+TEXT(" ")+FString::FromInt(B.ZonePulses)+TEXT(" 跳"),A.ZoneMs<=0);
    WholeChange(TEXT("每跳"),A.ZoneDamageP2,B.ZoneDamageP2);
    HudCraftChange(Out,TEXT("区域减速"),HudPercent(A.ZoneSlowBp),HudPercent(B.ZoneSlowBp),A.ZoneSlowBp<=0);
    HudCraftChange(Out,TEXT("区域灼烧"),FString::Printf(TEXT("%d 层"),A.ZoneBurn),FString::Printf(TEXT("%d 层"),B.ZoneBurn),A.ZoneBurn<=0);
    if(B.bZoneWet&&!A.bZoneWet){Out.Add(TEXT("+区域")+LDHUD::ElementName(ELDDemoElement::Water));}
    HudCraftChange(Out,TEXT("摆件墙"),HudSeconds(A.BagMs),HudSeconds(B.BagMs),A.BagMs<=0);
    HudCraftChange(Out,TEXT("陷阱"),HudSeconds(A.TrapMs),HudSeconds(B.TrapMs),A.TrapMs<=0);
    HudCraftChange(Out,TEXT("范围"),HudMeters(A.RadiusCm)+TEXT(" 米"),HudMeters(B.RadiusCm)+TEXT(" 米"),A.RadiusCm<=0.);
    HudCraftChange(Out,TEXT("射程"),HudMeters(A.RangeCm)+TEXT(" 米"),HudMeters(B.RangeCm)+TEXT(" 米"),A.RangeCm<=0.);
    HudCraftChange(Out,TEXT("飞行速度"),HudMeters(A.FlightSpeedCmPerSec)+TEXT(" 米/秒"),HudMeters(B.FlightSpeedCmPerSec)+TEXT(" 米/秒"),A.FlightSpeedCmPerSec<=0.);
    HudCraftChange(Out,TEXT("势大力沉 命中伤害"),HudPercent(A.KineticDamageBp),HudPercent(B.KineticDamageBp),A.KineticDamageBp<=0);
    for(const FString& Line:B.Other){if(!A.Other.Contains(Line)){Out.Add(TEXT("+")+Line);}}
    // Prefer a changed rider to the incidental damage from the card's stat point.
    if(!Out.IsEmpty()){Impact=Out[Out.Num()>1&&Out[0].StartsWith(TEXT("伤害"))?1:0];}
    if(A.bHealthCost!=B.bHealthCost){Out.Add(B.bHealthCost?TEXT("劲 → 生命支付"):TEXT("生命 → 劲支付"));}
    else if(!B.bHealthCost){HudCraftChange(Out,TEXT("劲耗"),HudPoints(A.MomentumCostP2),HudPoints(B.MomentumCostP2),false);}
    HudCraftChange(Out,LDTerms::WorkshopCooldown,HudSeconds(A.CooldownMs),HudSeconds(B.CooldownMs),false);
    // The windup reads as its delay, the cost a player feels.
    if(B.WindupMs!=A.WindupMs)
    {
        Out.Add(FString::Printf(TEXT("前摇 %s%s"),B.WindupMs>A.WindupMs?TEXT("+"):TEXT("-"),*HudSeconds(FMath::Abs(B.WindupMs-A.WindupMs))));
    }
    return Out;
}
}
const FLDDemoAbilityDefinition* LDHUD::CraftedAbility(const FLDDemoContentDefinitions* Content,FName Active)
{
    if(!Content||Active.IsNone()){return nullptr;}
    const FString Id=Active.ToString();
    const FLDDemoAbilityDefinition* Ability=Content->FindAbility(Id);
    return Ability;
}
LDHUD::FInstalledBuild LDHUD::InstalledBuild(const FLDProgressionView& Progression,FName Active,const FLDDemoContentDefinitions* Content)
{
    FInstalledBuild Out;
    if(!Progression.bValid||Active.IsNone()){return Out;}
    for(const FLDCardInstanceView& Owned:Progression.Cards)
    {
        if(Owned.Target.Kind!=ELDCardTargetKind::Skill||Owned.Target.Active!=Active){continue;}
        const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Owned.DefinitionId);
        if(!Definition||Definition->Form!=ELDCardForm::Build){continue;}
        Out.Cards.Add(Owned.DefinitionId);
        Out.Elements.Add(Owned.Target.Element);
        Out.Definitions.Add(Definition);
    }
    return Out;
}
TArray<FName> LDHUD::InstalledBuildCards(const FLDProgressionView& Progression,FName Active,const FLDDemoContentDefinitions* Content)
{
    return InstalledBuild(Progression,Active,Content).Cards;
}
TArray<ELDDemoElement> LDHUD::InstalledBuildElements(const FLDProgressionView& Progression,FName Active,const FLDDemoContentDefinitions* Content)
{
    return InstalledBuild(Progression,Active,Content).Elements;
}
bool LDHUD::IsNonAttack(const FLDProgressionView& Progression,FName Active)
{
    const FLDActiveSlotView* Row=Active.IsNone()?nullptr:Progression.Actives.FindByPredicate([Active](const FLDActiveSlotView& Each){return Each.DefinitionId==Active;});
    return Row&&Row->bNonAttack;
}
const FLDDemoEffectDefinition* LDHUD::SkillCardEffect(const FLDProgressionView& Progression,FName Active,const FLDDemoContentDefinitions* Content,ELDDemoEffectOp Op)
{
    for(const FLDDemoCardDefinition* Definition:InstalledBuild(Progression,Active,Content).Definitions)
    {
        if(const FLDDemoEffectDefinition* Found=Definition->Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==Op;}))
        {return Found;}
    }
    return nullptr;
}
bool LDHUD::HoldsSkillCardOp(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,ELDDemoEffectOp Op)
{
    for(uint8 Slot=0;Slot<3;++Slot)
    {
        if(SkillCardEffect(Progression,ActiveInSlot(Progression,Slot),Content,Op)){return true;}
    }
    return false;
}
LDHUD::FSweetSpotTicks LDHUD::SweetSpotTicks(ELDDemoTargetMode Mode,const FLDDemoEffectDefinition& Sweet,double ReachCm,double RadiusCm)
{
    FSweetSpotTicks Out;
    const auto Share=[](double Cm,int64 Bp){return Cm*double(FMath::Clamp<int64>(Bp,0,10000))/10000.;};
    switch(Mode)
    {
    case ELDDemoTargetMode::DirectionProjectile:
        if(ReachCm>0.&&Sweet.RatioBp>0){Out.FlightFromCm=Share(ReachCm,Sweet.RatioBp);Out.FlightToCm=ReachCm;}
        break;
    case ELDDemoTargetMode::GroundPoint:
        if(RadiusCm>0.&&Sweet.SecondaryRatioBp>0){Out.RingsCm.Add(Share(RadiusCm,Sweet.SecondaryRatioBp));}
        break;
    case ELDDemoTargetMode::Self:
        if(RadiusCm>0.&&Sweet.CostRatioBp>0){Out.RingsCm.Add(Share(RadiusCm,Sweet.CostRatioBp));Out.RingsCm.Add(RadiusCm);}
        break;
    default: break;
    }
    return Out;
}
LDHUD::FCraftTerms LDHUD::CraftTerms(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,uint8 Level,
    TConstArrayView<FName> Cards,bool bNonAttack,const FLDProjectedAttributes* Final,const LDCombatSourceRules::FLDReleaseGrowthInput* Release,
    TConstArrayView<ELDDemoElement> Elements,const LDMilestones::FStatPoints* Points)
{
    FCraftTerms Out;
    Out.Target=Delivery.Target;Out.WindupMs=Delivery.WindupMs;Out.SustainBp=Content.Build.SustainBp;
    const uint8 Grown=FMath::Max<uint8>(Level,1);
    if(!LDSkillGrowth::GrowDelivery(Delivery,Content.Parameters,Grown,Out.Values))
    {
        Out.Error=FString::Printf(TEXT("%s does not grow for level %u."),*Delivery.Id,uint32(Grown));
        return Out;
    }
    // The server's own compile over these cards: every term the cards change is exactly what a release uses (the owner's
    // body cards are not part of this preview; its stats are when Final names them).
    FLDAttributeProjection Projection;
    if(Final){Projection.Final=*Final;}
    if(Points){Projection.StatPoints=*Points;}
    uint16 Serial=1;
    const FName Host(*Delivery.Id);
    for(int32 Index=0;Index<Cards.Num();++Index)
    {
        const FName Card=Cards[Index];
        if(!CardDefinitionOf(&Content,Card)){Out.Error=FString::Printf(TEXT("Build card %s is not in the catalog."),*Card.ToString());return Out;}
        FLDInstalledCardTerm& Term=Projection.InstalledCards.AddDefaulted_GetRef();
        Term.CardId=Card;Term.Serial=Serial++;Term.TargetKind=ELDCardTargetKind::Skill;Term.Active=Host;Term.Level=Grown;
        Term.Element=Elements.IsValidIndex(Index)?Elements[Index]:ELDDemoElement::None;
    }
    if(bNonAttack){Projection.NonAttackActives.Add(Host);}
    FLDCombatSourceRef Source;
    Source.Kind=ELDCombatSourceKind::Learned;
    Source.DefinitionId=Host;
    FLDCombatActiveTerms Terms;
    Terms.Target=Out.Target;Terms.WindupMs=Out.WindupMs;Terms.Values=MoveTemp(Out.Values);
    if(!LDCombatSourceRules::CompileCardActive(Projection,Source,FLDCompileContent(Content),Terms,Out.Error)){return Out;}
    if(Release)
    {
        // The authority's release-time growth on these terms (beside 血契, 梭哈 still spends the bar: they settle independently).
        LDCombatSourceRules::FLDReleaseGrowthInput At=*Release;
        At.CapBp=Content.Build.ReleaseGrowthCapBp;
        const LDCombatSourceRules::FLDReleaseGrowth Growth=LDCombatSourceRules::ReleaseGrowth(Terms.Values,At);
        Out.bPackageClamped=LDCombatSourceRules::ApplyReleaseGrowth(Terms,Growth);
        Out.AllInBp=Growth.AllInBp;Out.ChargeBp=Growth.ChargeBp;Out.AmpBp=Growth.AmpBp();
    }
    Out.PackageBp=Terms.PackageScaleBp;
    Out.bHealthCost=Terms.HPCostBpPerMomentum>0;
    Out.KineticDamageBp=Terms.KineticDamageBp;Out.KineticPushBp=Terms.KineticPushBp;Out.bAce=Terms.bAceEmpowered;
    Out.Target=Terms.Target;Out.WindupMs=Terms.WindupMs;Out.Values=MoveTemp(Terms.Values);Out.AreaBp=Terms.AreaBp;
    // Without the owner's stats a stat_scale rider is an empty row: nothing to list.
    Out.Values.Effects.RemoveAll([](const FLDDemoEffectDefinition& Effect)
        {return Effect.GetOp()==ELDDemoEffectOp::MomentumGain&&Effect.BaseP2<=0&&Effect.RatioBp<=0;});
    // The compile turns a pull card into the release's pull; the preview lists it with the other effects, as before.
    if(Terms.PullTerms.IsSet()){Out.Values.Effects.Add(Terms.PullTerms.GetValue());}
    Out.bValid=true;
    return Out;
}
namespace
{
    // The owner's projected stat points the card stats hold, for CraftTerms (the blank's five-stat scale).
    LDMilestones::FStatPoints HudPointsOf(const LDHUD::FCardStats& Stats)
    {
        LDMilestones::FStatPoints Out;
        for(int32 Index=0;Index<LDMilestones::StatCount;++Index){Out.Points[Index]=Stats.StatPoints[Index];}
        return Out;
    }
    // The final attributes the owner's card stats hold, for CraftTerms; unset for a blueprint, which has none.
    TOptional<FLDProjectedAttributes> HudFinalOf(const LDHUD::FCardStats& Stats)
    {
        if(Stats.bShowScalingFormula){return {};}
        FLDProjectedAttributes Final;
        Final.MaxHPP2=Stats.MaxHPP2;Final.ADP2=Stats.ADP2;Final.APP2=Stats.APP2;Final.ResistP2=Stats.ResistP2;
        Final.CritChanceBp=Stats.CritChanceBp;Final.CooldownHasteP2=Stats.CooldownHasteP2;
        Final.MoveSpeedCmPerSec.Numerator=Stats.MoveSpeedP2;Final.MoveSpeedCmPerSec.Denominator=100;
        // AttackSpeedP2 is attacks per second x 10000 (see the stat fill above).
        Final.AttackSpeed.Numerator=Stats.AttackSpeedP2;Final.AttackSpeed.Denominator=10000;
        return Final;
    }
}
FString LDHUD::FCraftDescription::Body() const
{
    TArray<FString> All=Lines;
    if(bKnown&&!Cards.IsEmpty()){All.Add(FString(TEXT("构筑："))+FString::Join(Cards,TEXT(" · ")));}
    return FString::Join(All,TEXT("\n"));
}
FString LDHUD::CraftedName(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements)
{
    // The named recipes (LDSkillCraft::MatchRecipes) name the whole combination, every one it completes.
    if(!Cards.IsEmpty())
    {
        TArray<const FLDDemoRecipeDefinition*> Recipes;
        LDSkillCraft::MatchRecipes(Content.Recipes,Delivery.Target.Mode,Cards,Elements,Recipes);
        if(!Recipes.IsEmpty()){return RecipeNames(Content,Recipes);}
    }
    const FString Base=DeliveryName(Delivery.Target.Mode);
    const FString Head=Base.IsEmpty()?ContentName(&Content,Delivery.Id):Base;
    TArray<const FLDDemoCardDefinition*> Definitions;
    for(const FName Card:Cards){Definitions.Add(CardDefinitionOf(&Content,Card));}
    const FLDDemoCardDefinition* Main=LDCastLook::MainCard(Definitions);
    return Main?Head+TEXT("·")+ContentName(&Content,Main->Id):Head;
}
FString LDHUD::RecipeNames(const FLDDemoContentDefinitions& Content,TConstArrayView<const FLDDemoRecipeDefinition*> Recipes)
{
    TArray<const FLDDemoRecipeDefinition*> Ordered;
    for(const FLDDemoRecipeDefinition* Recipe:Recipes){if(Recipe){Ordered.Add(Recipe);}}
    const auto CopiesOf=[](const FLDDemoRecipeDefinition& Recipe){int32 Copies=0;for(const FLDDemoRecipeCard& Row:Recipe.Cards){Copies+=Row.Copies;}return Copies;};
    Ordered.StableSort([&CopiesOf](const FLDDemoRecipeDefinition& A,const FLDDemoRecipeDefinition& B){return CopiesOf(A)>CopiesOf(B);});
    TArray<FString> Names;
    for(const FLDDemoRecipeDefinition* Recipe:Ordered){Names.Add(ContentName(&Content,Recipe->Id));}
    return FString::Join(Names,TEXT("·"));
}
int64 LDHUD::RecipeSavedMomentumP2(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements,bool bNonAttack)
{
    TArray<const FLDDemoCardDefinition*> Definitions;
    TArray<ELDDemoElement> Held;
    for(int32 Index=0;Index<Cards.Num();++Index)
    {
        const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Cards[Index]);
        if(!Definition){return 0;}
        Definitions.Add(Definition);
        Held.Add(Elements.IsValidIndex(Index)?Elements[Index]:ELDDemoElement::None);
    }
    TArray<bool> Waived;
    LDSkillCraft::CardWaivers(Content.Recipes,Delivery.Target.Mode,Definitions,Held,Waived);
    const int64 ShareBp=bNonAttack?Content.Parameters.NonAttack.CostBp:10000;
    int64 FullP2=0,PaidP2=0;
    if(!LDSkillCraft::Castable(Delivery.Values,Definitions,Content.Parameters.Momentum.MaxP2,FullP2,ShareBp)
        ||!LDSkillCraft::Castable(Delivery.Values,Definitions,Content.Parameters.Momentum.MaxP2,PaidP2,ShareBp,nullptr,Waived)){return 0;}
    return FMath::Max<int64>(0,FullP2-PaidP2);
}
const FLDDemoRecipeDefinition* LDHUD::SlotRecipe(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId)
{
    const FLDDemoAbilityDefinition* Crafted=DefinitionId.IsNone()?nullptr:CraftedAbility(Content,DefinitionId);
    if(!Crafted||!Progression){return nullptr;}
    const FInstalledBuild Held=InstalledBuild(*Progression,DefinitionId,Content);
    return Held.Cards.IsEmpty()?nullptr:LDSkillCraft::MatchRecipe(Content->Recipes,Crafted->Target.Mode,Held.Cards,Held.Elements);
}
LDHUD::FComposedIcon LDHUD::ComposedIcon(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId)
{
    FComposedIcon Out;
    if(DefinitionId.IsNone()){return Out;}
    Out.BaseIconId=ContentIconId(Content,DefinitionId.ToString());
    const FLDDemoAbilityDefinition* Crafted=CraftedAbility(Content,DefinitionId);
    if(!Crafted||!Progression){return Out;}
    const FInstalledBuild Held=InstalledBuild(*Progression,DefinitionId,Content);
    if(!Held.Cards.IsEmpty())
    {
        if(const FLDDemoRecipeDefinition* Recipe=LDSkillCraft::MatchRecipe(Content->Recipes,Crafted->Target.Mode,Held.Cards,Held.Elements))
        {Out.BaseIconId=ContentIconId(Content,Recipe->Id);Out.bRecipe=true;}
    }
    if(const FLDDemoCardDefinition* Main=LDCastLook::MainCard(Held.Definitions))
    {Out.EmblemIconId=ContentIconId(Content,Main->Id);Out.EmblemGlyph=IconGlyph(ContentName(Content,Main->Id));}
    Out.Element=uint8(LDCastLook::MainElement(LDCastLook::ElementsOf(Held.Definitions)));
    if(LDUIIcons::IsPendingArt(Out.BaseIconId)){Out.BaseIconId=DeliveryPlaceholderIcon(Crafted->Target.Mode);}
    return Out;
}
uint8 LDHUD::OwnSkillElement(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId)
{
    if(!Content||DefinitionId.IsNone()){return 0;}
    if(const FLDDemoAbilityDefinition* Ability=Content->FindAbility(DefinitionId.ToString());Ability&&Ability->Element!=ELDDemoSkillElement::None)
    {return uint8(Ability->Element);}
    if(!Progression||!Progression->bValid){return 0;}
    const FInstalledBuild Held=InstalledBuild(*Progression,DefinitionId,Content);
    return uint8(LDCastLook::MainElement(LDCastLook::ElementsOf(Held.Definitions)));
}
FString LDHUD::DeliveryPlaceholderIcon(ELDDemoTargetMode Mode)
{
    switch(Mode)
    {
    case ELDDemoTargetMode::GroundPoint: return TEXT("icon_craft_ground");
    case ELDDemoTargetMode::DirectionProjectile: return TEXT("icon_craft_directional");
    case ELDDemoTargetMode::Unit: return TEXT("icon_craft_targeted");
    case ELDDemoTargetMode::Self: return TEXT("icon_craft_self");
    default: return FString();
    }
}
FLDObservedCastView LDHUD::OwnCastView(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,FName DefinitionId,
    const FCardStats& Stats,TOptional<double> EffectiveFlightRangeCm,const FLDCombatEntryView* Authority)
{
    const FLDDemoAbilityDefinition* Crafted=CraftedAbility(&Content,DefinitionId);
    if(!Crafted||!Progression.bValid){return FLDObservedCastView();}
    const FInstalledBuild Held=InstalledBuild(Progression,DefinitionId,&Content);
    const TArray<FName>& Cards=Held.Cards;
    const TOptional<FLDProjectedAttributes> OwnerFinal=HudFinalOf(Stats);
    const bool bTactical=IsNonAttack(Progression,DefinitionId);
    const LDMilestones::FStatPoints Points=OwnMilestonePoints(Progression,Content);
    const FCraftTerms Terms=CraftTerms(Content,*Crafted,Progression.Level,Cards,bTactical,OwnerFinal.GetPtrOrNull(),
        nullptr,Held.Elements,&Points);
    if(!Terms.bValid){return FLDObservedCastView();}
    const TArray<const FLDDemoCardDefinition*>& Definitions=Held.Definitions;
    const LDCastLook::FThreatTerms Threat=LDCastLook::ThreatTermsOf(Content.Parameters,Progression.Level,Stats.ADP2,Stats.APP2,
        Stats.ResistP2);
    // 二阶形态 (Phase 2E): the same read Combat publishes (LDSkillCraft::SkillEvolved) over the own cards on this skill.
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::MatchRecipes(Content.Recipes,Crafted->Target.Mode,Cards,Held.Elements,Completed);
    const bool bEvolved=Cards.Num()>=2&&LDSkillCraft::HasEvolvedPairOf(Cards,Completed);
    if(Authority&&Authority->DefinitionId==DefinitionId)
    {
        // P1-C: the radii the authority hits with, as its entry view carries them (the same every observer reads).
        FLDReleaseGeometry Geometry;
        const bool bSelf=Terms.Target.Mode==ELDDemoTargetMode::Self;
        Geometry.SelfAreaCm=bSelf?double(Authority->AreaRadiusCm):0.;
        Geometry.ImpactCm=bSelf?0.:double(Authority->AreaRadiusCm);
        Geometry.ZoneCm=double(Authority->ZoneRadiusCm);
        Geometry.FlightHalfWidthCm=double(Authority->ProjectileRadiusCm);
        return LDCastLook::ComposeWithRadii(Terms.Target,Terms.Values,Geometry,Definitions,Threat,EffectiveFlightRangeCm,bTactical,Terms.bAce,bEvolved);
    }
    return LDCastLook::Compose(Terms.Target,Terms.Values,10000,Definitions,Threat,EffectiveFlightRangeCm,bTactical,Terms.bAce,bEvolved);
}
LDHUD::FAimRadii LDHUD::AimRadiiOf(const FLDCombatEntryView& Entry)
{
    FAimRadii Out;
    const ELDDemoTargetMode Mode=ELDDemoTargetMode(Entry.TargetMode);
    if(Mode==ELDDemoTargetMode::Self){Out.SelfRingCm=FMath::Max(Entry.AreaRadiusCm,0.f);return Out;}
    if(Mode==ELDDemoTargetMode::DirectionProjectile){Out.HalfWidthCm=FMath::Max(Entry.ProjectileRadiusCm,0.f);}
    if(Mode==ELDDemoTargetMode::GroundPoint||Mode==ELDDemoTargetMode::DirectionProjectile||Mode==ELDDemoTargetMode::DirectionDash)
    {
        // Rings under 8 cm read as none; one within 2 cm of another is the same ring.
        for(const float Ring:{Entry.AreaRadiusCm,Entry.ZoneRadiusCm})
        {
            if(Ring>8.f&&!Out.LandingRingsCm.ContainsByPredicate([Ring](float Held){return FMath::Abs(Held-Ring)<2.f;})){Out.LandingRingsCm.Add(Ring);}
        }
        Out.LandingRingsCm.Sort();
    }
    return Out;
}
FVector LDHUD::PreviewGroundLanding(const ULDMapRegistry* Registry,const FVector& CasterFoot,const FVector& Requested,double ReachCm,
    const FCollisionShape& Capsule,bool* bOutLanded)
{
    if(bOutLanded){*bOutLanded=false;}
    const auto* Geometry=Registry?Registry->GetGeometry():nullptr;
    if(!Registry||!Registry->Enabled()||!Geometry||Geometry->Surfaces.IsEmpty()||!(ReachCm>0.)||!FMath::IsFinite(ReachCm)
        ||CasterFoot.ContainsNaN()||Requested.ContainsNaN()){return Requested;}
    TOptional<FVector> Landed;
    FString Error;
    if(!LDGroundLanding::Resolve(*Registry,CasterFoot,Requested,ReachCm,Capsule,Landed,Error)||!Landed.IsSet()){return Requested;}
    if(bOutLanded){*bOutLanded=true;}
    return Landed.GetValue();
}
namespace
{
FString HudBehavior(const LDHUD::FCraftNumbers& N,const FString& Head)
{
    TArray<FString> Riders;
    for(const ELDDemoElement Element:N.Elements){Riders.Add(LDHUD::ElementName(Element));}
    if(N.Burn>0){Riders.Add(LDTerms::Burn);}
    if(N.Breach>0){Riders.Add(LDTerms::Breach);}
    if(N.SlowMs>0){Riders.Add(LDTerms::Slow);}
    if(N.StunMs>0){Riders.Add(LDTerms::Stun);}
    if(N.PullCm>0.){Riders.Add(N.bPullCenter?TEXT("拉向中心"):TEXT("拉近"));}
    else if(N.KnockbackCm>0.){Riders.Add(LDTerms::WorkshopKnockback);}
    if(N.MomentumStealP2>0){Riders.Add(FString(TEXT("夺"))+LDTerms::Momentum);}
    TArray<FString> Made;
    if(N.DashBackCm>0.){Made.Add(TEXT("后撤"));}
    if(N.ShieldP2>0){Made.Add(LDTerms::Shield);}
    if(N.HealP2>0){Made.Add(TEXT("治疗"));}
    if(N.ZoneMs>0){Made.Add(TEXT("区域"));}
    if(N.BagMs>0){Made.Add(TEXT("摆件墙"));}
    if(N.TrapMs>0){Made.Add(TEXT("陷阱"));}
    TArray<FString> Chain;
    if(!Head.IsEmpty()){Chain.Add(Head);}
    if(!Riders.IsEmpty()){Chain.Add(FString::Join(Riders,TEXT("·")));}
    if(!Made.IsEmpty()){Chain.Add(FString::Join(Made,TEXT("·")));}
    return FString::Join(Chain,TEXT(" → "));
}
}
FString LDHUD::CraftBehavior(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,
    const FCardStats& Stats,TConstArrayView<FName> Cards,bool bNonAttack,TConstArrayView<ELDDemoElement> Elements)
{
    if(Cards.IsEmpty()){return FString();}
    const TOptional<FLDProjectedAttributes> OwnerFinal=HudFinalOf(Stats);
    const LDMilestones::FStatPoints Points=HudPointsOf(Stats);
    const FCraftTerms Terms=CraftTerms(Content,Delivery,Stats.Level,Cards,bNonAttack,OwnerFinal.GetPtrOrNull(),nullptr,Elements,&Points);
    if(!Terms.bValid){return FString();}
    const FString Head=DeliveryName(Delivery.Target.Mode);
    const FString Behavior=HudBehavior(HudCraftNumbers(Terms,Stats),Head);
    return Behavior==Head?FString():Behavior;
}
LDHUD::FRecipeHint LDHUD::RecipeOneAway(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements)
{
    FRecipeHint Hint;
    if(Cards.IsEmpty()){return Hint;}
    TArray<const FLDDemoRecipeDefinition*> Now;
    LDSkillCraft::MatchRecipes(Content.Recipes,Delivery,Cards,Elements,Now);
    int32 BestCopies=0;
    for(const FLDDemoRecipeDefinition& Recipe:Content.Recipes)
    {
        // P4-A body recipes are never a skill's (BodyRecipeLine hints them on the body cards).
        if(Recipe.bBody){continue;}
        if((!Recipe.bAnyDelivery&&Recipe.Delivery!=Delivery)||Now.Contains(&Recipe)){continue;}
        int32 Missing=0,Shared=0,Copies=0;
        const FLDDemoRecipeCard* Short=nullptr;
        for(const FLDDemoRecipeCard& Row:Recipe.Cards)
        {
            int32 Held=0;
            for(int32 Index=0;Index<Cards.Num();++Index)
            {
                const ELDDemoElement Chosen=Elements.IsValidIndex(Index)?Elements[Index]:ELDDemoElement::None;
                Held+=Cards[Index]==Row.Card&&(Row.Element==ELDDemoElement::None||Row.Element==Chosen)?1:0;
            }
            Shared+=FMath::Min(Held,Row.Copies);
            if(Held<Row.Copies){Missing+=Row.Copies-Held;Short=&Row;}
            Copies+=Row.Copies;
        }
        if(Missing!=1||Shared<1||!Short||Copies<=BestCopies){continue;}
        // Promise only what the matcher would really complete once that copy is added (a row a wider completed row contains
        // gives way to it).
        TArray<FName> With(Cards.GetData(),Cards.Num());With.Add(Short->Card);
        TArray<ELDDemoElement> WithElements;
        for(int32 Index=0;Index<Cards.Num();++Index){WithElements.Add(Elements.IsValidIndex(Index)?Elements[Index]:ELDDemoElement::None);}
        WithElements.Add(Short->Element);
        TArray<const FLDDemoRecipeDefinition*> Then;
        LDSkillCraft::MatchRecipes(Content.Recipes,Delivery,With,WithElements,Then);
        if(!Then.Contains(&Recipe)){continue;}
        BestCopies=Copies;
        Hint.Recipe=FName(*Recipe.Id);Hint.Card=Short->Card;Hint.Element=Short->Element;
    }
    return Hint;
}
FString LDHUD::BodyRecipeLine(const FLDDemoContentDefinitions& Content,FName Card,TConstArrayView<FName> Body,TConstArrayView<ELDDemoElement> Elements)
{
    const auto Uses=[Card](const FLDDemoRecipeDefinition& Recipe)
    {return Recipe.bBody&&Recipe.Cards.ContainsByPredicate([Card](const FLDDemoRecipeCard& Row){return Row.Card==Card;});};
    if(Card.IsNone()){return FString();}
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::MatchBodyRecipes(Content.Recipes,Body,Elements,Completed);
    for(const FLDDemoRecipeDefinition* Now:Completed)
    {
        if(Uses(*Now)){return TEXT("配方：")+ContentName(&Content,Now->Id);}
    }
    for(const FLDDemoRecipeDefinition& Recipe:Content.Recipes)
    {
        if(Uses(Recipe)&&LDSkillCraft::BodyRecipeMissing(Recipe,Body,Elements)==1)
        {return TEXT("还差一张凑成 ")+ContentName(&Content,Recipe.Id);}
    }
    return FString();
}
LDHUD::FCraftDescription LDHUD::CraftDescription(const FLDDemoContentDefinitions& Content,const FLDDemoAbilityDefinition& Delivery,
    const FCardStats& Stats,TConstArrayView<FName> Cards,bool bNonAttack,TConstArrayView<ELDDemoElement> Elements,
    const LDCombatSourceRules::FLDReleaseGrowthInput* Release)
{
    FCraftDescription Out;
    Out.Name=CraftedName(Content,Delivery,Cards,Elements);
    Out.IconId=ContentIconId(&Content,Delivery.Id);
    const TOptional<FLDProjectedAttributes> OwnerFinal=HudFinalOf(Stats);
    const LDMilestones::FStatPoints Points=HudPointsOf(Stats);
    const FCraftTerms Terms=CraftTerms(Content,Delivery,Stats.Level,Cards,bNonAttack,OwnerFinal.GetPtrOrNull(),Release,Elements,&Points);
    if(!Terms.bValid||!Content.FindDisplay(Delivery.Id))
    {
        Out.Lines.Add(Terms.bValid?FString(TEXT("内容目录中找不到该技能")):FString(TEXT("这个技能的构筑数据无效")));
        if(!Terms.bValid){UE_LOG(LogLDUI,Warning,TEXT("LD_HUD_CRAFT_INVALID %s: %s"),*Delivery.Id,*Terms.Error);}
        return Out;
    }
    const FCraftNumbers& N=Out.Numbers=HudCraftNumbers(Terms,Stats);
    Out.Delivery=TargetLine(Terms.Target,N.RangeCm);
    if(bNonAttack){Out.Delivery+=TEXT(" · ")+FString(LDTerms::NonAttack);}
    // Three short lines at most: the hit and its area, what rides on it, the cost.
    TArray<FString> Hit;
    if(N.DamageP2>0)
    {
        Hit.Add(FString::Printf(TEXT("%s %s"),*HudCraftDamage(N),LDTerms::Damage));
    }
    if(N.RadiusCm>0.)
    {
        Hit.Add(N.ImpactDelayMs>0?FString::Printf(TEXT("落点半径 %s 米 · %s后落下"),*HudMeters(N.RadiusCm),*HudSeconds(N.ImpactDelayMs))
            :FString::Printf(TEXT("自身周围 %s 米"),*HudMeters(N.RadiusCm)));
    }
    if(!Hit.IsEmpty()){Out.Lines.Add(FString::Join(Hit,TEXT(" · ")));}
    TArray<FString> Riders;
    for(const ELDDemoElement Element:N.Elements){Riders.Add(ElementName(Element));}
    if(N.Burn>0){Riders.Add(FString::Printf(TEXT("%s %d 层"),LDTerms::Burn,N.Burn));}
    if(N.Breach>0){Riders.Add(FString::Printf(TEXT("%s %d 层"),LDTerms::Breach,N.Breach));}
    if(N.SlowMs>0){Riders.Add(FString::Printf(TEXT("%s %s · %s"),LDTerms::Slow,*HudPercent(N.SlowBp),*HudSeconds(N.SlowMs)));}
    if(N.StunMs>0){Riders.Add(FString::Printf(TEXT("%s %s"),LDTerms::Stun,*HudSeconds(N.StunMs)));}
    // A pull turns the knockback into a pull.
    if(N.PullCm>0.){Riders.Add(FString::Printf(TEXT("%s %s 米"),N.bPullCenter?TEXT("拉向中心"):TEXT("拉近"),*HudMeters(N.PullCm)));}
    else if(N.KnockbackCm>0.){Riders.Add(FString::Printf(TEXT("%s %s 米"),LDTerms::WorkshopKnockback,*HudMeters(N.KnockbackCm)));}
    if(N.MomentumGainP2>0){Riders.Add(FString::Printf(TEXT("得%s %s"),LDTerms::Momentum,*HudPoints(N.MomentumGainP2)));}
    if(N.MomentumStealP2>0){Riders.Add(FString::Printf(TEXT("夺%s %s"),LDTerms::Momentum,*HudPoints(N.MomentumStealP2)));}
    if(N.DashBackCm>0.){Riders.Add(FString::Printf(TEXT("后撤 %s 米"),*HudMeters(N.DashBackCm)));}
    Riders.Append(N.Other);
    if(!Riders.IsEmpty()){Out.Lines.Add(FString::Join(Riders,TEXT(" · ")));}
    TArray<FString> Made;
    if(N.ShieldP2>0){Made.Add(FString::Printf(TEXT("%s %lld · %s"),LDTerms::Shield,(N.ShieldP2+50)/100,*HudSeconds(N.ShieldMs)));}
    if(N.HealP2>0){Made.Add(FString::Printf(TEXT("治疗 %lld"),(N.HealP2+50)/100));}
    if(N.bDispelSlow){Made.Add(FString(TEXT("解除"))+LDTerms::Slow);}
    if(N.ZoneMs>0)
    {
        FString Zone=FString::Printf(TEXT("区域 %s 米 · %s · %d 跳"),*HudMeters(N.ZoneRadiusCm),*HudSeconds(N.ZoneMs),N.ZonePulses);
        if(N.ZoneDamageP2>0){Zone+=TEXT(" · 每跳 ")+LDHUD::DamageText(N.ZoneDamageP2);}
        if(N.ZoneSlowBp>0){Zone+=FString::Printf(TEXT(" · %s %s"),LDTerms::Slow,*HudPercent(N.ZoneSlowBp));}
        if(N.ZoneBurn>0){Zone+=FString::Printf(TEXT(" · %s %d 层"),LDTerms::Burn,N.ZoneBurn);}
        if(N.bZoneWet){Zone+=TEXT(" · ")+ElementName(ELDDemoElement::Water);}
        Made.Add(Zone);
    }
    if(N.BagMs>0){Made.Add(FString::Printf(TEXT("摆件墙 %s · 生命 %lld"),*HudSeconds(N.BagMs),(N.BagHPP2+50)/100));}
    if(N.TrapMs>0){Made.Add(FString::Printf(TEXT("陷阱 %s · 半径 %s 米"),*HudSeconds(N.TrapMs),*HudMeters(N.TrapRadiusCm)));}
    if(!Made.IsEmpty()){Out.Lines.Add(FString::Join(Made,TEXT(" · ")));}
    Out.Lines.Add(FString::Printf(TEXT("%s %s · 冷却 %s · 前摇 %s"),LDTerms::Momentum,*HudPoints(N.MomentumCostP2),*HudSeconds(N.CooldownMs),*HudSeconds(N.WindupMs)));
    // Every recipe the cards complete: what it adds, every number of it (its payload is in the numbers above already), then
    // the craft costs its component copies no longer pay (成方免代价).
    if(Cards.Num()>=2)
    {
        TArray<const FLDDemoRecipeDefinition*> Recipes;
        LDSkillCraft::MatchRecipes(Content.Recipes,Delivery.Target.Mode,Cards,Elements,Recipes);
        for(const FLDDemoRecipeDefinition* Recipe:Recipes){Out.Lines.Append(RecipeLines(Content,*Recipe,Stats,Delivery.Target.Mode));}
        if(const int64 SavedP2=RecipeSavedMomentumP2(Content,Delivery,Cards,Elements,bNonAttack);SavedP2>0)
        {Out.Lines.Add(FString::Printf(TEXT("成方免代价：省 %s %s"),*HudPoints(SavedP2),LDTerms::Momentum));}
    }
    // Copies of one card stack into one entry.
    TArray<FName> Seen;
    for(const FName Card:Cards)
    {
        if(Seen.Contains(Card)){continue;}
        Seen.Add(Card);
        int32 Copies=0;
        for(const FName Each:Cards){Copies+=Each==Card?1:0;}
        const FString Name=ContentName(&Content,Card.ToString());
        Out.Cards.Add(Copies>1?FString::Printf(TEXT("%s ×%d"),*Name,Copies):Name);
    }
    Out.bKnown=true;
    return Out;
}
LDHUD::FDamageBreakdown LDHUD::SkillDamageBreakdown(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Build,
    FName Active,const FCardStats& Stats,const FLDCombatOwnerView* Combat)
{
    FDamageBreakdown Out;
    const FLDDemoAbilityDefinition* Ability=CraftedAbility(&Content,Active);
    if(!Ability||!Build.bValid||IsNonAttack(Build,Active)){return Out;}
    const FInstalledBuild Installed=InstalledBuild(Build,Active,&Content);
    const TArray<FName>& Cards=Installed.Cards;
    const TArray<ELDDemoElement>& Elements=Installed.Elements;
    const TOptional<FLDProjectedAttributes> Final=HudFinalOf(Stats);
    FCardStats Plain=Stats;Plain.DamageFactorBp=10000;
    const FLDDemoContentParameters& P=Content.Parameters;
    // The damage of one release with these cards (no release growth, no factor) and its compiled package.
    const auto Raw=[&](TConstArrayView<FName> With,TConstArrayView<ELDDemoElement> WithElements,int64* OutPackageBp=nullptr)->int64
    {
        const LDMilestones::FStatPoints Points=HudPointsOf(Stats);
        const FCraftTerms Terms=CraftTerms(Content,*Ability,Stats.Level,With,false,Final.GetPtrOrNull(),nullptr,WithElements,&Points);
        if(OutPackageBp){*OutPackageBp=Terms.bValid?Terms.PackageBp:10000;}
        return Terms.bValid?HudCraftNumbers(Terms,Plain).DamageP2:0;
    };
    // CARDS.SkillScale*: one term per distinct card by its stat (LDCombatSourceRules::CardScaleTermP2), under the package.
    struct FStatPart{ELDMilestoneStat Stat;int32 Count=0;int64 P2=0;};
    const auto Term=[&](TConstArrayView<FName> With,int64 PackageBp,TArray<FStatPart>* Parts=nullptr)->int64
    {
        if(!Final.IsSet()){return 0;}
        TArray<FName,TInlineAllocator<8>> Seen;
        int64 Sum=0;
        for(const FName Card:With)
        {
            if(Seen.Contains(Card)){continue;}
            Seen.Add(Card);
            const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Card);
            ELDMilestoneStat Stat=ELDMilestoneStat::Count;
            if(!Definition||!LDMilestones::StatOf(Definition->GetStat(),Stat)){continue;}
            const int64 Part=LDCombatSourceRules::CardStatTermP2(Final.GetValue(),P,Stat,false);
            Sum+=Part;
            if(Parts)
            {
                FStatPart* Into=Parts->FindByPredicate([Stat](const FStatPart& Each){return Each.Stat==Stat;});
                if(!Into){Into=&Parts->Add_GetRef({Stat});}
                ++Into->Count;Into->P2+=Part;
            }
        }
        return Sum/10000*PackageBp+Sum%10000*PackageBp/10000;
    };
    int64 PackageBp=10000;
    const int64 Whole=Raw(Cards,Elements,&PackageBp);
    if(Whole<=0){return Out;}
    const auto Name=[&Content](FName Id){return ContentName(&Content,Id.ToString());};
    const auto AddRow=[&Out](EBreakdownKind Kind,FName Card,const FString& RowName,int64 FactorBp,int64 AmountP2,const FString& Detail)
    {Out.Rows.Add({Kind,Card,RowName,FactorBp,AmountP2,Detail});};
    // (1) the skill's own row.
    const int64 Own=Raw({},{});
    {
        FString Detail;
        for(const FLDDemoEffectDefinition& Effect:Ability->Values.Effects)
        {if(Effect.GetOp()==ELDDemoEffectOp::Damage){Detail=HudScaling(Effect);break;}}
        if(Stats.Level>1){Detail+=FString::Printf(TEXT("，%d 级成长"),int32(Stats.Level));}
        AddRow(EBreakdownKind::Skill,NAME_None,TEXT("技能本体"),10000,Own,Detail);
    }
    // (2) the card term, split by stat.
    TArray<FStatPart> Parts;
    const int64 CardTerm=Term(Cards,PackageBp,&Parts);
    int32 Distinct=0;
    {
        TArray<FName,TInlineAllocator<8>> Seen;
        for(const FName Card:Cards){if(!Seen.Contains(Card)){Seen.Add(Card);++Distinct;}}
    }
    if(CardTerm>0)
    {
        TArray<FString> Split;
        for(const FStatPart& Part:Parts)
        {
            const TCHAR* StatName=Part.Stat==ELDMilestoneStat::Strength?TEXT("力气"):Part.Stat==ELDMilestoneStat::Brains?TEXT("脑子")
                :Part.Stat==ELDMilestoneStat::Physique?TEXT("体格"):Part.Stat==ELDMilestoneStat::ThickSkin?TEXT("皮厚"):TEXT("灵活");
            if(Part.P2>0){Split.Add(FString::Printf(TEXT("%s牌 %d 张 +%lld"),StatName,Part.Count,HudWholePoints(Part.P2,true)));}
        }
        AddRow(EBreakdownKind::CardTerm,NAME_None,FString::Printf(TEXT("卡牌加成 · %d 张"),Distinct),10000,CardTerm,FString::Join(Split,TEXT("  ")));
    }
    // (3) each card's own damage row: what the build loses without it (its card term set aside); the rest of what cards change
    // goes to the last of them, or to one row of its own.
    {
        const int64 Rest=Whole-Own-CardTerm;
        int64 Given=0;
        int32 Last=INDEX_NONE;
        TArray<FName,TInlineAllocator<8>> Seen;
        for(const FName Card:Cards)
        {
            if(Seen.Contains(Card)){continue;}
            Seen.Add(Card);
            const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Card);
            const bool bAdds=Definition&&Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
            {
                const ELDDemoEffectOp Op=Effect.GetOp();
                return Op==ELDDemoEffectOp::Damage||Op==ELDDemoEffectOp::HpDamage||Op==ELDDemoEffectOp::ShieldDamage
                    ||(Op==ELDDemoEffectOp::StatScale&&ELDSkillScaleTerm(Effect.ScaleTerm)==ELDSkillScaleTerm::Damage);
            });
            if(!bAdds){continue;}
            TArray<FName> Without;TArray<ELDDemoElement> WithoutElements;
            for(int32 Index=0;Index<Cards.Num();++Index)
            {if(Cards[Index]!=Card){Without.Add(Cards[Index]);WithoutElements.Add(Elements.IsValidIndex(Index)?Elements[Index]:ELDDemoElement::None);}}
            int64 WithoutPackage=10000;
            const int64 Less=Raw(Without,WithoutElements,&WithoutPackage);
            const int64 Delta=(Whole-CardTerm)-(Less-Term(Without,WithoutPackage));
            Given+=Delta;
            Last=Out.Rows.Num();
            // The card's own damage formula, read like the skill's row.
            FString Formula;
            for(const FLDDemoEffectDefinition& Effect:Definition->Effects)
            {
                const ELDDemoEffectOp Op=Effect.GetOp();
                if(Op==ELDDemoEffectOp::Damage||Op==ELDDemoEffectOp::HpDamage||Op==ELDDemoEffectOp::ShieldDamage){Formula=HudScaling(Effect);Formula.RemoveFromStart(TEXT("0 + "));break;}
            }
            AddRow(EBreakdownKind::CardDamage,Card,Name(Card),10000,Delta,Formula);
        }
        if(Rest!=Given)
        {
            if(Last!=INDEX_NONE){Out.Rows[Last].AmountP2+=Rest-Given;}
            else{AddRow(EBreakdownKind::CardDamage,NAME_None,TEXT("其他牌"),10000,Rest-Given,FString());}
        }
    }
    // The multipliers, each at the largest value this build reaches by its own rules.
    struct FFactorRow{EBreakdownKind Kind;FName Card;int64 FactorBp;FString Detail;FString Label;};
    TArray<FFactorRow> Factors;
    const auto CardWith=[&](ELDDemoEffectOp Op)->FName
    {
        for(const FName Card:Cards)
        {
            const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Card);
            if(Definition&&Definition->Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==Op;})){return Card;}
        }
        return NAME_None;
    };
    // The holder's tally body card (tally_double): its punches double whichever skill releases when due.
    FName TallyCard;
    for(const FLDCardInstanceView& Owned:Build.Cards)
    {
        const FLDDemoCardDefinition* Definition=Owned.Target.Kind==ELDCardTargetKind::Body?CardDefinitionOf(&Content,Owned.DefinitionId):nullptr;
        if(Definition&&Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==ELDDemoEffectOp::TallyDouble;}))
        {TallyCard=Owned.DefinitionId;break;}
    }
    // Release growth (LDCombatSourceRules::ReleaseGrowth): all_in paying the whole momentum bar, charge, low_hp_amp at the
    // lowest health, tally due.
    // 淫人王 build rules (FLDBrawlBuild::AmpsPerRelease): one amplifier a press, the skill's own first, then the body's, then a
    // waiting mark. The breakdown shows the one this skill's press would use.
    const bool bOneAmp=Content.Build.AmpsPerRelease>0;
    const bool bOwnAmp=bOneAmp&&Cards.ContainsByPredicate([&Content](FName Card){return Content.Build.AmpCards.Contains(CardDefinition(Card));});
    if(bOwnAmp){TallyCard=NAME_None;}
    const bool bBodyAmp=bOneAmp&&!bOwnAmp&&(!TallyCard.IsNone()||Build.Cards.ContainsByPredicate([&Content](const FLDCardInstanceView& Owned)
    {
        const FLDDemoCardDefinition* Definition=Owned.Target.Kind==ELDCardTargetKind::Body?CardDefinitionOf(&Content,Owned.DefinitionId):nullptr;
        return Definition&&Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==ELDDemoEffectOp::IdleCharge;});
    }));
    LDCombatSourceRules::FLDReleaseGrowthInput Release;
    Release.bAllIn=true;Release.bCharge=true;Release.bTallyDue=!TallyCard.IsNone();
    const int64 MaxMomentumP2=Combat&&Combat->MaxMomentumP2>0?Combat->MaxMomentumP2:Ability->Values.MomentumCostP2;
    Release.PaidP2=FMath::Max(MaxMomentumP2,Ability->Values.MomentumCostP2);
    Release.MaxHpP2=FMath::Max<int64>(Stats.MaxHPP2,100);Release.HpP2=1;
    const LDMilestones::FStatPoints Points=HudPointsOf(Stats);
    const FCraftTerms Grown=CraftTerms(Content,*Ability,Stats.Level,Cards,false,Final.GetPtrOrNull(),&Release,Elements,&Points);
    if(!Grown.bValid){return Out;}
    LDCombatSourceRules::FLDReleaseGrowthInput NoTally=Release;NoTally.bTallyDue=false;
    const FCraftTerms Untallied=CraftTerms(Content,*Ability,Stats.Level,Cards,false,Final.GetPtrOrNull(),&NoTally,Elements,&Points);
    // The release steps add their gains, held at the ruleset's growth cap (LDCombatSourceRules::ReleasePackageBp):
    // each row is the step from the running sum before it to the sum with its own gain, so the rows multiply to the server's x.
    {
        int64 SumBp=10000;
        const auto Step=[&Factors,&SumBp,&Content](FName Card,int64 GainBp,const FString& Detail)
        {
            if(GainBp<=0){return;}
            const int64 Before=SumBp;
            SumBp=FMath::Min<int64>(SumBp+GainBp,Content.Build.ReleaseGrowthCapBp);
            if(SumBp!=Before){Factors.Add({EBreakdownKind::Multiplier,Card,SumBp*10000/Before,Detail});}
        };
        Step(CardWith(ELDDemoEffectOp::AllIn),Grown.AllInBp-10000,FString::Printf(TEXT("劲满 %lld 时"),HudWholePoints(Release.PaidP2,false)));
        Step(CardWith(ELDDemoEffectOp::Charge),Grown.ChargeBp-10000,TEXT("蓄满时"));
        if(Untallied.bValid){Step(CardWith(ELDDemoEffectOp::LowHpAmp),Untallied.AmpBp-10000,TEXT("生命见底时"));}
        if(Untallied.bValid&&Untallied.AmpBp>0){Step(TallyCard,Grown.AmpBp-Untallied.AmpBp,TEXT("记满一轮时"));}
    }
    // A skill crit card (stat_scale crit or always crit) lets its hits crit.
    const bool bCrits=Cards.ContainsByPredicate([&Content](FName Card)
    {
        const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Card);
        return Definition&&Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {return (Effect.GetOp()==ELDDemoEffectOp::StatScale&&ELDSkillScaleTerm(Effect.ScaleTerm)==ELDSkillScaleTerm::Crit)||Effect.bAlwaysCrit;});
    });
    const int64 CritBp=bCrits&&P.CritMultiplierBp>10000?P.CritMultiplierBp:10000;
    if(CritBp!=10000){Factors.Add({EBreakdownKind::Multiplier,CardWith(ELDDemoEffectOp::StatScale),CritBp,TEXT("暴击时")});}
    // The damage factors (ALDCombatDirector::ReleaseFactors and HitFactors), one per card, capped together.
    TArray<FLDDamageFactor> Keyed;
    const FLDCombatEntryView* Entry=Combat?Combat->Entries.FindByPredicate([Active](const FLDCombatEntryView& Each){return Each.DefinitionId==Active;}):nullptr;
    const auto SlotKey=[](uint8 Slot){return FString(Slot==0?TEXT("Q"):Slot==1?TEXT("W"):TEXT("E"));};
    int32 Others=0;
    for(const FLDActiveSlotView& Slot:Build.Actives){Others+=!Slot.DefinitionId.IsNone()&&Slot.DefinitionId!=Active?1:0;}
    TArray<FName,TInlineAllocator<8>> Done;
    // 让子弹飞 and 势大力沉 share one flight multiplier (SKILL.FlightDamageCap); they are added after the cards.
    int64 FlightAmpBp=0;FName FlightCard;FString FlightDetail;
    for(const FLDCardInstanceView& Instance:Build.Cards)
    {
        if(!Instance.IsInstalled()){continue;}
        const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Instance.DefinitionId);
        if(!Definition){continue;}
        const bool bHere=Instance.Target.Kind==ELDCardTargetKind::Skill&&Instance.Target.Active==Active;
        const bool bOther=Instance.Target.Kind==ELDCardTargetKind::Skill&&!bHere;
        const FLDActiveSlotView* Host=bOther?Build.Actives.FindByPredicate([&Instance](const FLDActiveSlotView& Each){return Each.DefinitionId==Instance.Target.Active;}):nullptr;
        for(const FLDDemoEffectDefinition& Effect:Definition->Effects)
        {
            int64 Bp=0;FString Detail;
            switch(Effect.GetOp())
            {
            case ELDDemoEffectOp::SkillGrowth:
                if(!bHere){break;}
                if(Entry){const int32 At=Entry->FactorKeys.Find(Instance.DefinitionId);Bp=At==INDEX_NONE?0:Entry->FactorBps[At];}
                Detail=Effect.RatioBp>0?FString::Printf(TEXT("已叠 %lld 层，每层 +%s"),Bp/Effect.RatioBp,*HudPercent(Effect.RatioBp)):FString();
                if(Done.Contains(Instance.DefinitionId)){Bp=0;}
                break;
            case ELDDemoEffectOp::SkillDamageFactor:
                if(bHere){Bp=Effect.RatioBp;}
                break;
            case ELDDemoEffectOp::RecentCastAmp:
                if(bHere&&Others>0){Bp=Effect.RatioBp*Others;Detail=FString::Printf(TEXT("%s内放过另外 %d 个技能"),*HudSeconds(Effect.IntervalMs),Others);}
                break;
            case ELDDemoEffectOp::ProjectileFlightAmp:
                if(bHere&&Effect.RatioBp>0)
                {
                    const double StepCm=Effect.DistanceCm.ToDouble();
                    FlightAmpBp+=Effect.SecondaryRatioBp;FlightCard=Instance.DefinitionId;
                    FlightDetail=FString::Printf(TEXT("飞满 %s 米"),*HudMeters(StepCm*double((Effect.SecondaryRatioBp+Effect.RatioBp-1)/Effect.RatioBp)));
                }
                break;
            case ELDDemoEffectOp::IdleCharge:
                if(bOneAmp&&(bOwnAmp||!TallyCard.IsNone())){break;}
                Bp=Effect.RatioBp*Effect.Count;
                Detail=FString::Printf(TEXT("%s没出手"),*HudSeconds(Effect.IntervalMs*Effect.Count));
                break;
            case ELDDemoEffectOp::SetupMark:
                if(bOwnAmp||bBodyAmp){break;}
                if(Host){Bp=Effect.RatioBp;Detail=FString::Printf(TEXT("目标带 %s 的标记时"),*SlotKey(Host->Slot));}
                break;
            case ELDDemoEffectOp::Juggle:
                if(Host){Bp=Effect.RatioBp;Detail=FString::Printf(TEXT("目标被 %s 击飞、还在空中时"),*SlotKey(Host->Slot));}
                break;
            default: break;
            }
            if(Bp<=0){continue;}
            Keyed.Add({Instance.DefinitionId,Bp});
            FFactorRow* Same=Factors.FindByPredicate([&Instance](const FFactorRow& Each){return Each.Kind==EBreakdownKind::Multiplier&&Each.Card==Instance.DefinitionId;});
            if(Same&&Effect.GetOp()!=ELDDemoEffectOp::SkillGrowth){Same->FactorBp+=Bp;}
            else{Factors.Add({EBreakdownKind::Multiplier,Instance.DefinitionId,10000+Bp,Detail});}
        }
        Done.Add(Instance.DefinitionId);
    }
    if(const int64 FlightBp=LDSkillCraft::FlightDamageBp(P.Flight,FlightAmpBp,Grown.KineticDamageBp);FlightBp>0)
    {
        Keyed.Add({FlightCard.IsNone()?FName(TEXT("flight_kinetic")):FlightCard,FlightBp});
        const int64 AmpBp=FMath::Min(FlightAmpBp,FlightBp);
        if(AmpBp>0){Factors.Add({EBreakdownKind::Multiplier,FlightCard,10000+AmpBp,FlightDetail});}
        if(FlightBp>AmpBp)
        {
            Factors.Add({EBreakdownKind::Multiplier,NAME_None,(10000+FlightBp)*10000/(10000+AmpBp),
                FString::Printf(TEXT("弹速高于白板，与让子弹飞合计上限 %s"),*HudPercent(P.Flight.FlightDamageCapBp)),TEXT("势大力沉")});
        }
    }
    int64 FactorBp=10000;bool bCapped=false;FString FactorError;
    if(!LDTactical::DamageFactorProduct(Keyed,P.DamageFactorTechCapBp,FactorBp,bCapped,FactorError)){FactorBp=10000;}
    // Shatter hangs on the target alone: a build that applies both shock and chill shows its span, adding nothing.
    const auto Applies=[&](ELDDemoEffectOp Op)
    {
        for(const FLDCardInstanceView& Instance:Build.Cards)
        {
            const FLDDemoCardDefinition* Definition=Instance.IsInstalled()?CardDefinitionOf(&Content,Instance.DefinitionId):nullptr;
            if(Definition&&Definition->Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==Op;})){return true;}
        }
        return false;
    };
    // The exact total: the compiled release with that growth, the capped factor product, the crit.
    FCardStats At=Plain;At.DamageFactorBp=FactorBp;
    int64 Total=HudCraftNumbers(Grown,At).DamageP2;
    if(CritBp!=10000){Total=Total/10000*CritBp+Total%10000*CritBp/10000;}
    // The waterfall: each multiplier adds the running total times its factor less one; the last takes the rounding.
    int64 Running=Whole;
    for(const FFactorRow& Factor:Factors)
    {
        const int64 Next=Running/10000*Factor.FactorBp+Running%10000*Factor.FactorBp/10000;
        const FName Card=Factor.Card;
        AddRow(Factor.Kind,Card,!Factor.Label.IsEmpty()?Factor.Label:Card.IsNone()?FString():Name(Card),Factor.FactorBp,Next-Running,Factor.Detail);
        Running=Next;
    }
    if(Running!=Total)
    {
        if(Out.Rows.Last().Kind==EBreakdownKind::Multiplier){Out.Rows.Last().AmountP2+=Total-Running;}
        else{Total=Running;}
    }
    if(Applies(ELDDemoEffectOp::Electrify)&&Applies(ELDDemoEffectOp::Chill)&&P.Elements.ShatterSkillDamageBp>0)
    {AddRow(EBreakdownKind::Range,NAME_None,TEXT("碎冰"),10000+P.Elements.ShatterSkillDamageBp,0,TEXT("目标碎冰时"));}
    // Rows show whole points (DamageText rounds up): each row takes the rounded running sum less the rounded sum before it,
    // so the rows shown add up to the total shown exactly.
    {
        int64 Sum=0,Shown=0;
        for(FBreakdownRow& Row:Out.Rows)
        {
            if(Row.Kind==EBreakdownKind::Range){continue;}
            Sum+=Row.AmountP2;
            const int64 Up=HudWholePoints(Sum,true);
            Row.AmountP2=(Up-Shown)*100;
            Shown=Up;
        }
    }
    Out.TotalP2=Total;
    Out.bValid=true;
    return Out;
}
LDHUD::FDamageBreakdown LDHUD::BasicDamageBreakdown(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Build,
    const FCardStats& Stats)
{
    FDamageBreakdown Out;
    const TOptional<FLDProjectedAttributes> Final=HudFinalOf(Stats);
    if(!Build.bValid||Stats.ADP2<=0||!Final.IsSet()){return Out;}
    const FLDDemoContentParameters& P=Content.Parameters;
    const auto Share=[](int64 Value,int64 Bp){return Value/10000*Bp+Value%10000*Bp/10000;};
    const auto Rate=[](const FLDDemoRational& V){return V.ToDouble();};
    const auto Name=[&Content](FName Id){return ContentName(&Content,Id.ToString());};
    // The installed body cards, one entry per copy, their fixed amounts grown with the level as the authority grows them.
    struct FHeld{FName Card;const FLDDemoCardDefinition* Definition=nullptr;FLDDemoEffectDefinition Effect;};
    TArray<FHeld> Held;
    TArray<FName,TInlineAllocator<16>> Distinct;
    const int64 GrowBp=LDSkillGrowth::FactorBp(P.SkillGrowthPerLevelBp,Stats.Level);
    TArray<FName,TInlineAllocator<16>> CopiesSeen;
    for(const FLDCardInstanceView& Instance:Build.Cards)
    {
        if(!Instance.IsInstalled()||Instance.Target.Kind!=ELDCardTargetKind::Body){continue;}
        const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Instance.DefinitionId);
        if(!Definition){continue;}
        Distinct.AddUnique(Instance.DefinitionId);
        // Phase 2E 同名双卡: a further copy of a body card adds CARDS.DuplicateCopyShare of its numbers, as Combat reads it.
        int32 CopyIndex=0;
        for(const FName Seen:CopiesSeen){CopyIndex+=Seen==Instance.DefinitionId?1:0;}
        CopiesSeen.Add(Instance.DefinitionId);
        const int64 CopyBp=LDSkillCraft::CopyShareBp(CopyIndex,0,P.Cards.DuplicateCopyShareBp);
        for(const FLDDemoEffectDefinition& Authored:Definition->Effects)
        {
            FHeld& Row=Held.AddDefaulted_GetRef();
            Row.Card=Instance.DefinitionId;Row.Definition=Definition;
            if(GrowBp<=0||!LDSkillGrowth::GrowEffect(Authored,GrowBp,Row.Effect)){Row.Effect=Authored;}
            LDEffectOps::ScaleCopy(Row.Effect,CopyBp);
        }
    }
    const auto With=[&Held](ELDDemoEffectOp Op){TArray<const FHeld*> Rows;for(const FHeld& Row:Held){if(Row.Effect.GetOp()==Op){Rows.Add(&Row);}}return Rows;};
    const double Speed=double(Stats.AttackSpeedP2)/10000.;
    // The conversions read the attack speed before its cap (as Combat does); the punch rate stays the capped one.
    const double Overcap=Stats.AttackSpeedUncappedP2>0?double(Stats.AttackSpeedUncappedP2)/10000.:Speed;
    // A punch of a combo step before any card: AD x the basic ratio x the step's ratio.
    const auto Punch=[&](uint8 Step)
    {
        const int64 RatioBp=Content.Character.BasicADRatioBp*LDMomentum::ComboRatioBp(P.Combo,Step)/10000;
        return Share(Stats.ADP2,RatioBp);
    };
    // 剜肉 on the reference target: a contender with the holder's own max HP at full health (no monster limit).
    int64 GougeBp=0;
    for(const FHeld* Row:With(ELDDemoEffectOp::HpDamage)){GougeBp+=Row->Effect.MaxHPRatioBp+Row->Effect.RatioBp;}
    const int64 Gouge=Share(Stats.MaxHPP2,GougeBp);
    // 千斤重锤 and 先出手 together keep CARDS.MalletHandsShare of their conversions.
    const TArray<const FHeld*> Mallets=With(ELDDemoEffectOp::HeavyMallet),Hands=With(ELDDemoEffectOp::OvercapExtraHit);
    const int64 PairBp=!Mallets.IsEmpty()&&!Hands.IsEmpty()?FMath::Clamp<int64>(P.Cards.MalletHandsShareBp,0,10000):10000;
    // Phase 2E: 千斤重锤 grows the third punch only, at most its max_ratio (LDCombatSourceRules::MalletBonusBp, as Combat).
    int64 MalletBp=0;
    if(!Mallets.IsEmpty())
    {
        int64 RatioSum=0,CapBp=0;
        for(const FHeld* Row:Mallets){RatioSum+=Row->Effect.RatioBp;CapBp=FMath::Max(CapBp,Row->Effect.MultiplierBp);}
        MalletBp=LDCombatSourceRules::MalletBonusBp(Overcap,Rate(Mallets[0]->Effect.ExtraDistanceCm),RatioSum,CapBp,PairBp);
    }
    int64 ExtraBp=0;
    for(const FHeld* Row:Hands)
    {
        const double Step=Rate(Row->Effect.StepRate),Threshold=Rate(Row->Effect.ExtraDistanceCm);
        if(Step>0.&&Threshold>0.&&Overcap>Threshold){ExtraBp+=int64(FMath::FloorToDouble((Overcap-Threshold)/Step+1e-9))*Row->Effect.RatioBp;}
    }
    ExtraBp=Share(ExtraBp,PairBp);
    int64 ChargeBp=0;FString ChargeDetail;
    for(const FHeld* Row:With(ELDDemoEffectOp::IdleCharge))
    {ChargeBp+=Row->Effect.RatioBp*Row->Effect.Count;ChargeDetail=FString::Printf(TEXT("%s没出手"),*HudSeconds(Row->Effect.IntervalMs*Row->Effect.Count));}
    const int64 CritBp=FMath::Max<int64>(P.CritMultiplierBp,10000);
    // What lands beside the punch: the body cards' stat term, 吨位碾压 (third step), 咒刃回响, a bleed layer, 火上浇油.
    TArray<FString> Split;
    int64 CardTerm=0;
    {
        int32 Counts[5]={0,0,0,0,0};int64 Parts[5]={0,0,0,0,0};
        for(const FName Card:Distinct)
        {
            const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,Card);
            ELDMilestoneStat Stat=ELDMilestoneStat::Count;
            if(!Definition||!LDMilestones::StatOf(Definition->GetStat(),Stat)||int32(Stat)>=5){continue;}
            const int64 Part=LDCombatSourceRules::CardStatTermP2(Final.GetValue(),P,Stat,true);
            ++Counts[int32(Stat)];Parts[int32(Stat)]+=Part;CardTerm+=Part;
        }
        // ELDMilestoneStat order.
        static const TCHAR* const StatNames[]={TEXT("体格"),TEXT("皮厚"),TEXT("力气"),TEXT("脑子"),TEXT("灵活")};
        for(const ELDMilestoneStat Stat:{ELDMilestoneStat::Strength,ELDMilestoneStat::Brains,ELDMilestoneStat::Physique,ELDMilestoneStat::ThickSkin,ELDMilestoneStat::Agility})
        {
            const int32 At=int32(Stat);
            if(At<5&&Parts[At]>0){Split.Add(FString::Printf(TEXT("%s牌 %d 张 +%lld"),StatNames[At],Counts[At],HudWholePoints(Parts[At],true)));}
        }
    }
    int64 CrushBp=0;
    for(const FHeld* Row:With(ELDDemoEffectOp::TonnageCrush)){CrushBp+=Row->Effect.RatioBp;}
    const int64 Crush=Share(Stats.BonusMaxHPP2,CrushBp);
    int64 EchoBp=0;int32 EchoPunches=0;
    for(const FHeld* Row:With(ELDDemoEffectOp::SpellbladeEcho)){EchoBp+=Row->Effect.RatioBp;EchoPunches=FMath::Max(EchoPunches,Row->Effect.Count);}
    const int64 Echo=Share(Stats.APP2,EchoBp);
    const TArray<const FHeld*> Bleeds=With(ELDDemoEffectOp::Bleed);
    // A layer: base + the AD share every tick, over its ticks; the layers alive at once are the punches of one layer's span
    // at the attack speed (at least one, at most BleedMaxLayers).
    int64 BleedTick=0;int32 Ticks=0;int64 IntervalMs=0;
    for(const FHeld* Row:Bleeds){BleedTick+=Row->Effect.BaseP2+Share(FMath::Max<int64>(Stats.ADP2,0),Row->Effect.ADRatioBp);}
    if(!Bleeds.IsEmpty()){Ticks=Bleeds[0]->Effect.Count;IntervalMs=Bleeds[0]->Effect.IntervalMs;}
    const int64 Layer=BleedTick*Ticks;
    const int32 Layers=FMath::Clamp(int32(FMath::FloorToDouble(Speed*double(int64(Ticks)*IntervalMs)/1000.+1e-9)),1,ALDCombatDirector::BleedMaxLayers);
    int64 SettleMs=0;
    for(const FHeld* Row:With(ELDDemoEffectOp::FuelTheFire)){SettleMs+=Row->Effect.DurationMs;}
    const int64 SpanMs=int64(Ticks)*FMath::Max<int64>(IntervalMs,1);
    const int64 Fuel=Layer>0&&Ticks>0&&SettleMs>0?Layers*FMath::Min(Layer,Layer*FMath::Min(SettleMs,SpanMs)/SpanMs):0;
    const auto AddRow=[&Out](EBreakdownKind Kind,FName Card,const FString& RowName,int64 FactorBp,int64 AmountP2,const FString& Detail)
    {if(AmountP2!=0){Out.Rows.Add({Kind,Card,RowName,FactorBp,AmountP2,Detail});}};
    // The waterfall of the third punch.
    const int64 RatioOne=Content.Character.BasicADRatioBp*LDMomentum::ComboRatioBp(P.Combo,1)/10000;
    const int64 RatioThree=Content.Character.BasicADRatioBp*LDMomentum::ComboRatioBp(P.Combo,3)/10000;
    const int64 First=Punch(1),Third=Punch(3);
    AddRow(EBreakdownKind::Skill,NAME_None,TEXT("普攻"),10000,First,FString::Printf(TEXT("%s × %s (%lld)"),*HudPercent(RatioOne),
        LDTerms::AttackDamage,HudWholePoints(Stats.ADP2,false)));
    AddRow(EBreakdownKind::Skill,NAME_None,TEXT("第三拳"),10000,Third-First,FString::Printf(TEXT("第三拳 %s × %s"),*HudPercent(RatioThree),LDTerms::AttackDamage));
    if(Gouge>0)
    {
        const FHeld* Row=With(ELDDemoEffectOp::HpDamage)[0];
        AddRow(EBreakdownKind::CardDamage,Row->Card,Name(Row->Card),10000,Gouge,
            FString::Printf(TEXT("%s × 目标生命 (%lld)，按满血、上限同你"),*HudPercent(GougeBp),HudWholePoints(Stats.MaxHPP2,false)));
    }
    int64 Running=Third+Gouge;
    const auto Grow=[&](FName Card,const FString& RowName,int64 FactorBp,const FString& Detail)
    {
        if(FactorBp==10000){return;}
        const int64 Next=Running/10000*FactorBp+Running%10000*FactorBp/10000;
        AddRow(EBreakdownKind::Multiplier,Card,RowName,FactorBp,Next-Running,Detail);
        Running=Next;
    };
    // P1-E: 千斤重锤 and 先出手 together fold their conversions; both rows say so.
    const FString PairFold=PairBp<10000?TEXT(" · ")+FoldBadge(PairBp):FString();
    if(MalletBp>0)
    {Grow(Mallets[0]->Card,Name(Mallets[0]->Card),10000+MalletBp,FString::Printf(TEXT("攻速 %.2f 超过 %.2f"),Overcap,Rate(Mallets[0]->Effect.ExtraDistanceCm))+PairFold);}
    if(ChargeBp>0){Grow(With(ELDDemoEffectOp::IdleCharge)[0]->Card,Name(With(ELDDemoEffectOp::IdleCharge)[0]->Card),10000+ChargeBp,ChargeDetail);}
    if(Stats.CritChanceBp>0&&CritBp>10000)
    {Grow(NAME_None,TEXT("暴击"),CritBp,FString::Printf(TEXT("暴击时（暴击率 %s）"),*HudPercent(Stats.CritChanceBp)));}
    if(ExtraBp>0)
    {AddRow(EBreakdownKind::CardDamage,Hands[0]->Card,Name(Hands[0]->Card),10000,Share(Running,ExtraBp),FString::Printf(TEXT("多打一下 %s 的期望"),*HudPercent(ExtraBp))+PairFold);}
    if(CardTerm>0){AddRow(EBreakdownKind::CardTerm,NAME_None,FString::Printf(TEXT("卡牌加成 · %d 张"),Distinct.Num()),10000,CardTerm,FString::Join(Split,TEXT("  ")));}
    if(Crush>0)
    {
        const FHeld* Row=With(ELDDemoEffectOp::TonnageCrush)[0];
        AddRow(EBreakdownKind::CardDamage,Row->Card,Name(Row->Card),10000,Crush,FString::Printf(TEXT("第三拳 %s × 额外生命上限 (%lld)"),*HudPercent(CrushBp),HudWholePoints(Stats.BonusMaxHPP2,false)));
    }
    if(Echo>0)
    {
        const FHeld* Row=With(ELDDemoEffectOp::SpellbladeEcho)[0];
        AddRow(EBreakdownKind::CardDamage,Row->Card,Name(Row->Card),10000,Echo,FString::Printf(TEXT("%s × %s (%lld)，放技能后的 %d 拳"),*HudPercent(EchoBp),LDTerms::AbilityPower,HudWholePoints(Stats.APP2,false),EchoPunches));
    }
    if(Layer>0)
    {
        AddRow(EBreakdownKind::CardDamage,Bleeds[0]->Card,Name(Bleeds[0]->Card),10000,Layer,FString::Printf(TEXT("每拳一层：每跳 %s × %d 跳 · 这个攻速下身上约 %d 层"),
            *LDHUD::DamageText(BleedTick),Ticks,Layers));
    }
    if(Fuel>0)
    {
        const FHeld* Row=With(ELDDemoEffectOp::FuelTheFire)[0];
        AddRow(EBreakdownKind::CardDamage,Row->Card,Name(Row->Card),10000,Fuel,FString::Printf(TEXT("%s · 目标身上 %d 层流血"),*HudSeconds(SettleMs),Layers));
    }
    int64 Total=0;
    for(const FBreakdownRow& Row:Out.Rows){Total+=Row.AmountP2;}
    {
        int64 Sum=0,Shown=0;
        for(FBreakdownRow& Row:Out.Rows)
        {
            Sum+=Row.AmountP2;
            const int64 Up=HudWholePoints(Sum,true);
            Row.AmountP2=(Up-Shown)*100;
            Shown=Up;
        }
    }
    // The sustained rate: each step's punch with the cards that act on it (千斤重锤 on the third step only), the crit at its
    // chance, 先出手's expected extra punch, plus what lands beside every punch, at the attack speed.
    const int64 ChanceBp=FMath::Clamp<int64>(Stats.CritChanceBp,0,10000);
    int64 Cycle=0;
    for(uint8 Step=1;Step<=3;++Step)
    {
        int64 Hit=Punch(Step)+Gouge;
        if(MalletBp>0&&Step==3){Hit=Share(Hit,10000+MalletBp);}
        const int64 StepCritBp=10000+Share(CritBp-10000,ChanceBp);
        Hit=Share(Hit,StepCritBp);
        Hit+=Share(Hit,ExtraBp);
        Cycle+=Hit+CardTerm+Layer+Fuel+(Step==3?Crush:0);
    }
    Out.PerSecondP2=int64(double(Cycle)/3.*Speed);
    Out.PerSecondDetail=FString::Printf(TEXT("攻速 %.2f 次/秒 · 三拳平均 · 暴击按暴击率 %s"),Speed,*HudPercent(ChanceBp));
    Out.TotalP2=Total;
    Out.bValid=Total>0;
    return Out;
}
FString LDHUD::CraftFitText(ECraftFit Fit)
{
    switch(Fit)
    {
    case ECraftFit::Empty: return TEXT("空槽");
    case ECraftFit::Fixed: return TEXT("只能装在白板技能上");
    case ECraftFit::Delivery: return TEXT("这种投送带不了这张牌");
    case ECraftFit::Terms: return TEXT("这个技能缺少这张牌要的词条");
    case ECraftFit::Exclusive: return TEXT("与已装牌冲突");
    case ECraftFit::Momentum: return TEXT("装上后劲耗超过劲条上限");
    case ECraftFit::Full: return TEXT("构筑满了");
    case ECraftFit::SlotFull: return LDTerms::SlotFullReason;
    case ECraftFit::AmpFull: return LDTerms::AmpFullReason;
    case ECraftFit::Refused: return TEXT("这里装不了");
    default: return FString();
    }
}
LDHUD::ECraftFit LDHUD::CraftFitOf(const LDProgression::FInstallCheck& Check)
{
    switch(Check.Fit)
    {
    case LDProgression::EInstallFit::Fits: return ECraftFit::Fits;
    case LDProgression::EInstallFit::Delivery: return ECraftFit::Delivery;
    case LDProgression::EInstallFit::MissingTerms: return ECraftFit::Terms;
    case LDProgression::EInstallFit::Full: return ECraftFit::Full;
    case LDProgression::EInstallFit::SlotFull: return ECraftFit::SlotFull;
    case LDProgression::EInstallFit::AmpFull: return ECraftFit::AmpFull;
    default: return ECraftFit::Refused;
    }
}
namespace
{
    // Phase 2E 连胜赌注: the stake line of the three grow cards (CARDS.GrowthRateBonus, GrowthDeathLoss, GrowthPeakKeep).
    FString GrowthStakeLine(const FLDDemoCardParameters& Cards)
    {
        return FString::Printf(TEXT("连胜赌注：叠层快 %s；每次阵亡掉当前层数的 %s（至少保留历史最高的 %s）"),*HudPercent(Cards.GrowthRateBonusBp),
            *HudPercent(Cards.GrowthDeathLossBp),*HudPercent(Cards.GrowthPeakKeepBp));
    }
    // One name per ELDSkillClause bit of Mask, joined with 、.
    FString HudClauseNames(uint32 Mask,bool bRam=false)
    {
        // A card whose self move must carry its caster into bodies names that move (a recoil does not count).
        if(bRam&&(Mask&(1u<<uint8(ELDSkillClause::SelfMove))))
        {
            const FString Rest=HudClauseNames(Mask&~(1u<<uint8(ELDSkillClause::SelfMove)));
            return Rest.IsEmpty()?FString(TEXT("冲刺或跳跃")):Rest+TEXT("、冲刺或跳跃");
        }
        // Player words for each clause: SelfGain is any shield, heal or buff; Anchor something the skill sends out to blink to (a
        // creation, a flight or a body it knocks); Flies anything it sends travelling (a flight, a knock, a kicked wall, a dash or
        // a leap).
        static const TCHAR* const Terms[]={TEXT("伤害"),TEXT("位移"),TEXT("硬控"),TEXT("减速"),TEXT("元素"),TEXT("区域"),TEXT("摆件"),
            TEXT("陷阱"),TEXT("造物"),TEXT("投射物"),TEXT("护盾"),TEXT("自身位移"),
            TEXT("灼烧"),TEXT("回血/护盾/增益"),TEXT("打出去的东西"),TEXT("飞出去的东西")};
        static_assert(UE_ARRAY_COUNT(Terms)==int32(ELDSkillClause::Count),"One name per ELDSkillClause");
        TArray<FString> Names;
        for(int32 Bit=0;Bit<int32(ELDSkillClause::Count);++Bit){if(Mask&(1u<<Bit)){Names.Add(Terms[Bit]);}}
        return FString::Join(Names,TEXT("、"));
    }
}
FString LDHUD::CardTermsLine(const FLDDemoContentDefinitions* Content,FName Card)
{
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card);
    if(!Definition||Definition->Form!=ELDCardForm::Build){return FString();}
    // The card's own clauses: a flight host's projectile is the host's.
    const FString Gives=HudClauseNames(LDSkillCraft::Clauses(ELDDemoTargetMode::Self,Definition->Effects));
    const FString Needs=HudClauseNames(Definition->RequiresMask,LDSkillCraft::NeedsRam(*Definition));
    TArray<FString> Parts;
    if(!Gives.IsEmpty()){Parts.Add(TEXT("提供 ")+Gives);}
    if(!Needs.IsEmpty()){Parts.Add(TEXT("需要 ")+Needs);}
    return FString::Join(Parts,TEXT(" · "));
}
LDHUD::FCardFormula LDHUD::CardFormula(const FLDDemoContentDefinitions* Content,FName Card,const FCardStats& Stats,int32 Copies,
    const FLDDemoTargetDefinition* NonAttack,const ELDDemoTargetMode* HostMode,uint8 HostShape,bool bExpandFormula)
{
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card);
    return Definition?CardFormula(Content,*Definition,Stats,Copies,NonAttack,HostMode,HostShape,bExpandFormula):FCardFormula();
}
TArray<FString> LDHUD::RecipeLines(const FLDDemoContentDefinitions& Content,const FLDDemoRecipeDefinition& Recipe,const FCardStats& Stats,
    ELDDemoTargetMode HostMode)
{
    TArray<FString> Out;
    FString Sentence;
    ContentText(&Content,Recipe.Id,true,Sentence);
    Out.Add(FString::Printf(TEXT("配方 · %s：%s"),*ContentName(&Content,Recipe.Id),*Sentence));
    // The rows as the hover card states a build card's, the ones this delivery cannot deliver dimmed apart (RecipeRowActs).
    FLDDemoCardDefinition Acting,Inert;
    Acting.Form=Inert.Form=ELDCardForm::Build;
    for(const FLDDemoEffectDefinition& Row:Recipe.Effects)
    {
        FLDDemoEffectDefinition& Into=(LDSkillCraft::RecipeRowActs(HostMode,Row)?Acting:Inert).Effects.Add_GetRef(Row);
        if(Into.GetOp()==ELDDemoEffectOp::GroundMark){Into.Element=Recipe.GroundElement;}
    }
    if(!Acting.Effects.IsEmpty()){Out.Append(CardFormula(&Content,Acting,Stats,1,nullptr,&HostMode,0xFF,true).Lines);}
    if(!Inert.Effects.IsEmpty())
    {
        const FCardFormula Unused=CardFormula(&Content,Inert,Stats,1,nullptr,nullptr,0xFF,true);
        for(const FString& Line:Unused.Lines){Out.Add(TEXT("在这个技能上不生效：")+Line);}
    }
    return Out;
}
LDHUD::FCardFormula LDHUD::CardFormula(const FLDDemoContentDefinitions* Content,const FLDDemoCardDefinition& Card,const FCardStats& Stats,
    int32 Copies,const FLDDemoTargetDefinition* NonAttack,const ELDDemoTargetMode* HostMode,uint8 HostShape,bool bExpandFormula)
{
    FCardFormula Out;
    // A blueprint shows coefficients in place of totals, so it always needs the whole equation.
    const bool bExpand=bExpandFormula||Stats.bShowScalingFormula;
    // One evaluated line: its result with what raises it, or the whole equation; Total is the result both state.
    const auto Eq=[&Out,bExpand](const FString& Compact,const FString& Full,const FString& Value=FString())
    {
        Out.Lines.Add(bExpand?Full:Compact);
        Out.Totals.SetNum(Out.Lines.Num());
        Out.Totals.Last()=Value;
        Out.bFolded|=!bExpand;
    };
    const FLDDemoCardDefinition* Definition=&Card;
    if(!Content){return Out;}
    // Rule A: the build card's terms its host has no use for, in the card's own words.
    if(HostMode&&Definition->Form==ELDCardForm::Build)
    {
        const ELDDemoTargetMode Mode=*HostMode;
        const bool bSelf=Mode==ELDDemoTargetMode::Self;
        const bool bArea=LDSkillCraft::AreaActs(Mode,HostShape),bReach=LDSkillCraft::ReachActs(Mode,HostShape);
        TArray<FString> Inert;
        for(const FLDDemoEffectDefinition& Effect:Definition->Effects)
        {
            switch(Effect.GetOp())
            {
            case ELDDemoEffectOp::Reshape:
                if(Effect.MultiplierBp>10000&&!bArea){Inert.AddUnique(TEXT("范围更大"));}
                if((Effect.RatioBp>0&&!bReach)||(Effect.SecondaryRatioBp>0&&bSelf)){Inert.AddUnique(TEXT("更远"));}
                break;
            case ELDDemoEffectOp::DeliveryAmp:
                if((Effect.DeliveryMask&(1u<<uint8(Mode)))==0){Inert.AddUnique(TEXT("这种投送的加成"));break;}
                if(Effect.RatioBp>0&&!bArea){Inert.AddUnique(TEXT("范围更大"));}
                if(Effect.SecondaryRatioBp>0&&!bReach){Inert.AddUnique(TEXT("更远"));}
                if(Effect.MultiplierBp>0&&!LDSkillCraft::SpeedActs(Mode,HostShape)){Inert.AddUnique(TEXT("更快"));}
                break;
            case ELDDemoEffectOp::StatScale:
                if(!LDSkillCraft::EffectActs(Mode,Effect,HostShape)){Inert.AddUnique(TEXT("范围变大"));}
                break;
            default: break;
            }
        }
        Out.Inert=FString::Join(Inert,TEXT("、"));
    }
    const FLDDemoAbilityValues Values=LDDemoCardText::FaceValues(*Definition,Content->Parameters);
    FLDDemoAbilityValues Grown;
    if(!LDSkillGrowth::GrowValues(Values,Content->Parameters.SkillGrowthPerLevelBp,Stats.Level,Grown)){return Out;}
    // On a 战术专精 skill the server's terms as CraftTerms applies them: the damage rows zeroed (no number shown), then its
    // uniform gain (shield and heal, area, push, creation health).
    bool bDamageOff=false;
    if(NonAttack)
    {
        for(const FLDDemoEffectDefinition& Effect:Grown.Effects)
        {
            const ELDDemoEffectOp Op=Effect.GetOp();
            bDamageOff|=Op==ELDDemoEffectOp::Damage||Op==ELDDemoEffectOp::ZoneDamage||Op==ELDDemoEffectOp::HpDamage||Op==ELDDemoEffectOp::Bleed;
        }
        LDSkillCraft::ApplyNonAttack(Content->Parameters.NonAttack,Grown);
        FLDSkillPassiveTerms Passives;
        LDSkillCraft::AddNonAttack(Content->Parameters.NonAttack,Passives);
        FLDDemoTargetDefinition Target=*NonAttack;
        TOptional<FLDDemoEffectDefinition> NoPull;
        LDSkillCraft::ApplyPassives(Passives,Target,Grown,NoPull);
    }
    const int64 N=FMath::Max(1,Copies);
    // Phase 2E 同名双卡: the second and later copies add CARDS.DuplicateCopyShare of their amounts (LDEffectOps::ScaleCopy).
    const int64 CopiesBp=10000+(N-1)*FMath::Clamp<int64>(Content->Parameters.Cards.DuplicateCopyShareBp,1,10000);
    const auto AllCopies=[CopiesBp](int64 Value){return Value<=0?Value:Value/10000*CopiesBp+Value%10000*CopiesBp/10000;};
    const auto Term=[](int64 RatioBp,int64 StatP2){return RatioBp>0&&StatP2>0?StatP2/10000*RatioBp+StatP2%10000*RatioBp/10000:int64(0);};
    const auto Whole=[](int64 P2){return FString::Printf(TEXT("%lld"),(P2+50)/100);};
    // A scaled amount: its live total, then base and each stat share with the stat's current value (copies add both).
    const auto Scaled=[&](const FLDDemoEffectDefinition& Effect,const TCHAR* Label,const FString& Tail)
    {
        const int64 HP=HudWholeMaxHP(Effect)?Stats.MaxHPP2:Stats.BonusMaxHPP2;
        // Damage: the copies merged into one package as the craft does, then the server's raw hit (one floor, no damage factor
        // here: the formula names the card's own numbers). Other amounts keep their per-term sum.
        const ELDDemoEffectOp Op=Effect.GetOp();
        const bool bDamage=Op==ELDDemoEffectOp::Damage||Op==ELDDemoEffectOp::ZoneDamage;
        FLDDemoEffectDefinition Merged=Effect;
        Merged.BaseP2=AllCopies(Merged.BaseP2);Merged.ADRatioBp=AllCopies(Merged.ADRatioBp);Merged.APRatioBp=AllCopies(Merged.APRatioBp);
        Merged.MaxHPRatioBp=AllCopies(Merged.MaxHPRatioBp);Merged.ResistRatioBp=AllCopies(Merged.ResistRatioBp);
        FCardStats Plain=Stats;Plain.DamageFactorBp=10000;
        const int64 Total=bDamage?DamagePackageP2(Merged,Plain,HudWholeMaxHP(Effect),false)
            :AllCopies(Effect.BaseP2+Term(Effect.ADRatioBp,Stats.ADP2)+Term(Effect.APRatioBp,Stats.APP2)+Term(Effect.MaxHPRatioBp,HP)
                +Term(Effect.ArmorRatioBp,Stats.ResistP2)+Term(Effect.ResistRatioBp,Stats.ResistP2));
        TArray<FString> Parts,Reads;
        if(Effect.BaseP2>0){Parts.Add(HudPoints(AllCopies(Effect.BaseP2)));}
        const auto Share=[&](int64 Bp,const FString& Name,int64 StatP2)
        {
            if(Bp>0){Parts.Add(FString::Printf(TEXT("%s %s (%s)"),*HudPercent(AllCopies(Bp)),*Name,*Whole(StatP2)));Reads.Add(Name);}
        };
        Share(Effect.ADRatioBp,LDTerms::AttackDamage,Stats.ADP2);
        Share(Effect.APRatioBp,LDTerms::AbilityPower,Stats.APP2);
        Share(Effect.MaxHPRatioBp,(HudWholeMaxHP(Effect)?FString(TEXT("")):FString(TEXT("额外")))+LDTerms::MaxHealth(),HP);
        if(!bDamage){Share(Effect.ArmorRatioBp,LDTerms::Resist,Stats.ResistP2);}
        Share(Effect.ResistRatioBp,LDTerms::Resist,Stats.ResistP2);
        if(Parts.IsEmpty()){return;}
        const FString Amount=bDamage?DamageText(Total):Whole(Total);
        Eq(FString::Printf(TEXT("%s %s%s%s"),Label,*Amount,*ScaleTag(Reads),*Tail),
            FString::Printf(TEXT("%s %s = %s%s"),Label,*Amount,*FString::Join(Parts,TEXT(" + ")),*Tail),Amount);
    };
    const FLDKeywordTerms Burn=FLDKeywordTerms::From(Content->Parameters);
    // Formatting for the remaining terms: a factor (x0.35, 0.0002), a length times copies, a stat list, an AP share.
    const auto Times=[](int64 FactorBp){return FString::SanitizeFloat(double(FactorBp)/10000.,0);};
    const auto Meters=[](const FLDDemoRational& Cm,int64 Repeat)
    {
        return Cm.Denominator>0?HudMeters(double(Repeat)*double(Cm.Numerator)/double(Cm.Denominator))+TEXT(" 米"):FString(TEXT("? 米"));
    };
    const auto StatList=[](const TArray<FLDDemoStatBonus>& Bonuses)
    {
        TArray<FString> Named;
        for(const FLDDemoStatBonus& Bonus:Bonuses){Named.Add(StatLine(Bonus));}
        return FString::Join(Named,TEXT("、"));
    };
    const auto PowerShare=[&](int64 ShareBp){return FString::Printf(TEXT("%s %s (%s)"),*HudPercent(ShareBp),LDTerms::AbilityPower,*Whole(Stats.APP2));};
    const auto AttacksPerSecond=[](const FLDDemoRational& Rate){return Rate.Denominator>0?HudDecimal(double(Rate.Numerator)*60./double(Rate.Denominator))+TEXT(" 次/分钟"):FString(TEXT("?"));};
    const FLDDemoContentParameters& Tuning=Content->Parameters;
    for(const FLDDemoEffectDefinition& Effect:Grown.Effects)
    {
        switch(Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage:
            Scaled(Effect,TEXT("伤害"),Effect.CostRatioBp>0?FString::Printf(TEXT(" · 打野怪 ×%s"),*Times(Effect.CostRatioBp)):FString());
            break;
        case ELDDemoEffectOp::ZoneDamage: Scaled(Effect,TEXT("区域伤害"),TEXT(" · 每跳"));break;
        case ELDDemoEffectOp::Shield: case ELDDemoEffectOp::TriggeredShield:
            Scaled(Effect,TEXT("护盾"),Effect.DurationMs>0?FString::Printf(TEXT(" · 持续 %s"),*HudSeconds(Effect.DurationMs)):FString());
            break;
        case ELDDemoEffectOp::Heal:
            Scaled(Effect,TEXT("治疗"),Effect.RatioBp>0&&Effect.DurationMs>0
                ?FString::Printf(TEXT(" · 释放时先回 %s，其余 %s 后才回；期间挨选手直击就断掉"),*HudPercent(Effect.RatioBp),*HudSeconds(Effect.DurationMs))
                :FString(TEXT(" · 释放时回复自身")));
            break;
        case ELDDemoEffectOp::Bleed:
            Scaled(Effect,TEXT("流血每层每跳"),FString::Printf(TEXT(" · 每层跳 %d 次、每 %s · 普攻每打中一下挂一层，新的一层不重置旧的 · 同一人最多 %d 层"),
                Effect.Count,*HudSeconds(Effect.IntervalMs),ALDCombatDirector::BleedMaxLayers));
            break;
        case ELDDemoEffectOp::Burn:
        {
            // Each layer burns on its own: the applier's level-grown base plus an AP share, every second of its time.
            if(Effect.Count<=0||Burn.BurnMs<=0){break;}
            const int64 PerSecond=LDCombatKeywords::BurnLayerPerSecondP2(Stats.Level,Stats.APP2,Burn);
            Eq(FString::Printf(TEXT("灼烧每层每秒 %s%s · %lld 层 · %s"),*HudPoints(PerSecond),*ScaleTag({LDTerms::AbilityPower}),N*Effect.Count,
                *HudSeconds(Burn.BurnMs)),
                FString::Printf(TEXT("灼烧每层每秒 %s = %s + %s %s (%s) · %lld 层 · %s；技能挂上的前 %d 层每层每秒至少 %s × 该技能伤害"),
                *HudPoints(PerSecond),*HudPoints(PerSecond-Term(Burn.BurnAPRatioBp,Stats.APP2)),*HudPercent(Burn.BurnAPRatioBp),
                LDTerms::AbilityPower,*Whole(Stats.APP2),N*Effect.Count,*HudSeconds(Burn.BurnMs),Burn.BurnSkillStacks,
                *HudPercent(Burn.BurnSkillRatioPerSecBp)),HudPoints(PerSecond));
            break;
        }
        case ELDDemoEffectOp::OverhealShield:
            if(Effect.RatioBp>0)
            {
                const int64 CapBp=N*Effect.SecondaryRatioBp;
                const FString Cap=Whole(Term(CapBp,Stats.MaxHPP2));
                Eq(FString::Printf(TEXT("每次直接命中把实扣伤害的 %s 转成盾 · 上限 %s%s · 持续 %s；不计溢出与持续伤害"),*HudPercent(N*Effect.RatioBp),
                    *Cap,*ScaleTag({LDTerms::MaxHealth()}),*HudSeconds(Effect.DurationMs)),
                    FString::Printf(TEXT("每次直接命中转盾 实扣生命与护盾 × %s · 上限 %s = %s × 最大生命 (%s) · 持续 %s；不计溢出与持续伤害"),*HudPercent(N*Effect.RatioBp),
                    *Cap,*HudPercent(CapBp),*Whole(Stats.MaxHPP2),*HudSeconds(Effect.DurationMs)),Cap);
            }
            else if(Effect.MultiplierBp>0)
            {
                const int64 CapBp=N*Effect.MultiplierBp;
                const FString Cap=Whole(Term(CapBp,Stats.MaxHPP2));
                Eq(FString::Printf(TEXT("溢出治疗转盾 · 上限 %s%s"),*Cap,*ScaleTag({LDTerms::MaxHealth()})),
                    FString::Printf(TEXT("溢出治疗转盾 · 上限 %s = %s × 最大生命 (%s)"),*Cap,*HudPercent(CapBp),*Whole(Stats.MaxHPP2)),Cap);
            }
            break;
        case ELDDemoEffectOp::ShieldDamage:
            Eq(FString::Printf(TEXT("命中额外伤害：当前护盾的 %s（不消耗护盾；仍按目标抗性减伤）"),*HudPercent(N*Effect.RatioBp)),
                FString::Printf(TEXT("命中额外伤害 = 当前护盾 × %s（不消耗护盾；仍按目标抗性减伤）"),*HudPercent(N*Effect.RatioBp)));
            if(Stats.CurrentShieldP2.IsSet())
            {
                const FString Extra=HudPoints(Stats.CurrentShieldP2.GetValue()*N*Effect.RatioBp/10000);
                Eq(TEXT("当前减伤前额外伤害 ")+Extra,FString::Printf(TEXT("当前减伤前额外伤害 %s = 护盾 %s × %s"),*Extra,
                    *HudPoints(Stats.CurrentShieldP2.GetValue()),*HudPercent(N*Effect.RatioBp)),Extra);
            }
            break;
        case ELDDemoEffectOp::ContactTrap:
            // One mine per copy, each with one copy's life.
            Out.Lines.Add(FString::Printf(TEXT("弹簧陷阱：%lld 个 · 踩中半径 %s 米 · 弹起延迟 %s · 弹飞半径 %s 米内的人 %s 米（%s 内，走正常击退） · 命中为技能载荷的 %s · 每个存在 %s"),
                int64(FMath::Max<int64>(N,1)),*HudRationalMeters(Effect.DistanceCm),*HudSeconds(Effect.DelayMs),*HudRationalMeters(Effect.RadiusCm),
                *HudRationalMeters(Content->Parameters.Grammar.TrapLaunchCm),*HudSeconds(Content->Parameters.Grammar.TrapLaunchMs),
                *HudPercent(Effect.SecondaryRatioBp),*HudSeconds(Effect.DurationMs)));
            Out.Lines.Add(FString::Printf(TEXT("按住拖动定弹飞方向，不拖就顺着扔出的方向 · 再放不会引爆旧的，同一招每份最多留 %d 个，超出时最早的消失"),
                FMath::Max(Content->Parameters.Grammar.CreationLiveCap,1)));
            break;
        case ELDDemoEffectOp::ShieldStore:
        {
            const FString Floor=Whole(Term(N*Effect.MaxHPRatioBp,Stats.MaxHPP2));
            const FString Head=FString::Printf(TEXT("额外结算：破盾 %s · 到期 %s · 上限 %s · 范围 %s 米 · 无盾时护盾 %s"),
                *HudPercent(N*Effect.RatioBp),*HudPercent(N*Effect.SecondaryRatioBp),*HudPercent(N*Effect.MultiplierBp),
                *HudRationalMeters(Effect.RadiusCm),*Floor);
            Eq(Head+ScaleTag({LDTerms::MaxHealth()})+TEXT("，持续 ")+HudSeconds(Effect.DurationMs),
                Head+FString::Printf(TEXT(" = %s × 最大生命 (%s)，持续 %s"),*HudPercent(N*Effect.MaxHPRatioBp),*Whole(Stats.MaxHPP2),
                    *HudSeconds(Effect.DurationMs)),Floor);
            break;
        }
        case ELDDemoEffectOp::CreationBurst:
            Out.Lines.Add(FString::Printf(TEXT("摆件结束：最多 %lld 个敌人 · 每个结算技能载荷的 %s · 范围 %s 米"),
                N*Effect.Count,*HudPercent(Effect.RatioBp),*HudRationalMeters(Effect.RadiusCm)));
            break;
        case ELDDemoEffectOp::Demolish:
            Out.Lines.Add(TEXT("范围里的墙、桩和布好的地雷，不管是谁放的都当场引爆。爆炸只伤敌人，还会带上这招的全部效果。"));
            Out.Lines.Add(TEXT("飞行物一路上只引爆撞上的敌方墙和桩，引不了地雷，也拆不了你自己的墙。"));
            Out.Lines.Add(TEXT("敌人铺的区域会直接消失，不会爆炸。这次出手刚放下的摆件不会被一起引爆。"));
            break;
        case ELDDemoEffectOp::AllIn:
            Eq(FString::Printf(TEXT("载荷倍率随实付的劲涨，上限 %s；用生命付（血契）或劲不够走脑力「分期」时不生效"),*HudPercent(Effect.MultiplierBp)),
                FString::Printf(TEXT("载荷倍率 = min（实际付出劲 ÷ 当前技能劲耗，上限 %s）；用生命付（血契）或劲不够走脑力「分期」时不生效"),
                *HudPercent(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::HpCost:
        {
            const FString Blood=HudPoints(Term(N*Effect.RatioBp,Stats.MaxHPP2));
            Eq(FString::Printf(TEXT("技能成本每 1 劲改付生命 %s，不消耗劲；梭哈不生效"),*Blood),
                FString::Printf(TEXT("技能成本每 1 劲改付生命 %s = %s × 最大生命 (%s)，不消耗劲；梭哈不生效"),*Blood,
                *HudPercent(N*Effect.RatioBp),*Whole(Stats.MaxHPP2)),Blood);
            break;
        }
        case ELDDemoEffectOp::HpDamage:
        {
            const FString OfMax=HudPercent(N*Effect.MaxHPRatioBp),OfNow=HudPercent(N*Effect.RatioBp);
            const FString Limit=Effect.LimitP2>0?TEXT(" · 非参赛单位上限 ")+HudPoints(N*Effect.LimitP2):FString();
            Eq(FString::Printf(TEXT("每拳额外伤害：目标最大生命的 %s，再加当前生命的 %s%s"),*OfMax,*OfNow,*Limit),
                FString::Printf(TEXT("每拳额外伤害 = 目标最大生命 × %s + 目标当前生命 × %s%s"),*OfMax,*OfNow,*Limit));
            break;
        }
        case ELDDemoEffectOp::PushCrash:
            Scaled(Effect,TEXT("撞击伤害"),FString::Printf(TEXT(" · 撞人眩晕 %s · 钉墙升级为眩晕 %s（撞墙时剩余推距至少 %s）"),
                *HudSeconds(Effect.DurationMs),*HudSeconds(Effect.SecondaryDurationMs),*Meters(Tuning.Grammar.PinMinRemainingCm,1)));
            break;
        case ELDDemoEffectOp::ImpactMagic:
            Scaled(Effect,TEXT("碰撞伤害"),FString());
            break;
        case ELDDemoEffectOp::ShieldSpend:
        {
            const int64 ShareBp=FMath::Min<int64>(N*Effect.RatioBp,10000);
            Eq(FString::Printf(TEXT("命中追加伤害：当前护盾的 %s（消耗等量护盾）"),*HudPercent(ShareBp)),
                FString::Printf(TEXT("命中追加伤害 = 当前护盾 × %s（消耗等量护盾）"),*HudPercent(ShareBp)));
            if(Stats.CurrentShieldP2.IsSet())
            {
                const FString Extra=HudPoints(Stats.CurrentShieldP2.GetValue()*ShareBp/10000);
                Eq(TEXT("当前减伤前追加伤害 ")+Extra,FString::Printf(TEXT("当前减伤前追加伤害 %s = 护盾 %s × %s"),*Extra,
                    *HudPoints(Stats.CurrentShieldP2.GetValue()),*HudPercent(ShareBp)),Extra);
            }
            break;
        }
        case ELDDemoEffectOp::ProjectileFlightAmp:
        {
            // SKILL.FlightDamageCap: with 势大力沉 (flight speed above the slot's blank) one flight multiplier, capped together.
            const int64 CapBp=Content->Parameters.Flight.FlightDamageCapBp;
            Out.Lines.Add(FString::Printf(TEXT("飞行命中伤害：每完整飞行 %s 米 +%s · 每份上限 %s · %d 份合计上限 %s · 与势大力沉合计上限 %s"),
                *HudRationalMeters(Effect.DistanceCm),*HudPercent(Effect.RatioBp),*HudPercent(Effect.SecondaryRatioBp),int32(N),
                *HudPercent(FMath::Min(N*Effect.SecondaryRatioBp,CapBp)),*HudPercent(CapBp)));
            break;
        }
        case ELDDemoEffectOp::TallyDouble:
        {
            const int32 Threshold=FMath::Max(3,int32(Effect.Count)-int32(N-1));
            // LDCombatSourceRules::FLDReleaseGrowth::AmpBp: the whole package and its stuns double.
            Out.Lines.Add(FString::Printf(TEXT("普攻累计打中 %d 下后，下一次放的技能（哪个都行）载荷与眩晕时长 ×2 并清零；打空也清零"),Threshold));
            break;
        }
        case ELDDemoEffectOp::LowHpAmp:
            Out.Lines.Add(FString::Printf(TEXT("每损失完整 10%% 生命，技能载荷与眩晕时长 +%s，最多 10 档"),
                *HudPercent(N*Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::Charge:
            Eq(FString::Printf(TEXT("蓄力完成：技能载荷倍率 %s · 范围、距离与击退 +%s · 前摇期间移速 -%s"),*HudPercent(10000+Effect.RatioBp),
                *HudPercent(Effect.RatioBp),*HudPercent(Effect.SecondaryRatioBp)),
                FString::Printf(TEXT("蓄力完成：技能载荷倍率 = 100%% + %s = %s · 范围、距离与击退 +%s · 前摇期间移速 -%s"),
                *HudPercent(Effect.RatioBp),*HudPercent(10000+Effect.RatioBp),*HudPercent(Effect.RatioBp),
                *HudPercent(Effect.SecondaryRatioBp)));
            break;
        case ELDDemoEffectOp::StatScale:
            if(ELDSkillScaleTerm(Effect.ScaleTerm)==ELDSkillScaleTerm::Damage
                &&ELDSkillScaleStat(Effect.ScaleStat)==ELDSkillScaleStat::AttackSpeed)
            {
                const int64 RatioBp=N*Effect.RatioBp;
                const int64 BonusP2=Term(RatioBp,Stats.AttackSpeedP2);
                const FString Rate=Stats.AttackSpeedP2>0
                    ?FString::Printf(TEXT("（当前 %.0f 次/分钟）"),double(Stats.AttackSpeedP2)*60./10000.):FString();
                const FString Amount=Stats.AttackSpeedP2>0?TEXT(" = ")+HudPoints(BonusP2):FString();
                Eq(Stats.AttackSpeedP2>0?FString::Printf(TEXT("额外伤害 %s%s"),*HudPoints(BonusP2),*ScaleTag({LDTerms::AttackSpeed}))
                    :FString::Printf(TEXT("额外伤害按攻速涨%s"),*ScaleTag({LDTerms::AttackSpeed})),
                    FString::Printf(TEXT("额外伤害 = 当前攻速%s × %s%s"),*Rate,*HudPercent(RatioBp),*Amount),
                    Stats.AttackSpeedP2>0?HudPoints(BonusP2):FString());
            }
            else
            {
                // One host term grows with one of your attributes: flat terms add attribute x factor, area, control and push
                // grow by that share (each copy at most +100%), crit reads your crit chance.
                const ELDSkillScaleStat ScaleBy=ELDSkillScaleStat(Effect.ScaleStat);
                const ELDSkillScaleTerm ScaleOf=ELDSkillScaleTerm(Effect.ScaleTerm);
                FString StatName;int64 StatNow=-1;
                switch(ScaleBy)
                {
                case ELDSkillScaleStat::MaxHP: StatName=LDTerms::MaxHealth();StatNow=Stats.MaxHPP2;break;
                case ELDSkillScaleStat::Resist: StatName=LDTerms::Resist;StatNow=Stats.ResistP2;break;
                case ELDSkillScaleStat::MoveSpeed: StatName=LDTerms::MoveSpeed;break;
                case ELDSkillScaleStat::AD: StatName=LDTerms::AttackDamage;StatNow=Stats.ADP2;break;
                case ELDSkillScaleStat::AP: StatName=LDTerms::AbilityPower;StatNow=Stats.APP2;break;
                case ELDSkillScaleStat::CritChance: StatName=LDTerms::CritChance();break;
                case ELDSkillScaleStat::CooldownHaste: StatName=LDTerms::Haste;break;
                case ELDSkillScaleStat::AttackSpeed: StatName=LDTerms::AttackSpeed;break;
                default: break;
                }
                const FString Reading=StatNow>0?FString::Printf(TEXT("%s (%s)"),*StatName,*Whole(StatNow)):StatName;
                const int64 FactorBp=N*Effect.RatioBp;
                const FString Raised=ScaleTag({StatName});
                // Move speed is known in cm/s like the flat lengths the rule adds (P2 of a centimetre is 1/10000 metre).
                const int64 ReadP2=ScaleBy==ELDSkillScaleStat::MoveSpeed?Stats.MoveSpeedP2:StatNow;
                const FString Longer=HudDecimal(double(Term(FactorBp,ReadP2))/10000.);
                switch(ScaleOf)
                {
                case ELDSkillScaleTerm::Crit:
                    Eq(FString::Printf(TEXT("这个技能可以暴击，暴击率按你%s的 %s"),*StatName,*HudPercent(FactorBp)),
                        FString::Printf(TEXT("这个技能可以暴击：暴击率 = 你的%s × %s"),*StatName,*HudPercent(FactorBp)));
                    break;
                case ELDSkillScaleTerm::Area: case ELDSkillScaleTerm::Control: case ELDSkillScaleTerm::Knockback:
                {
                    const FString Grown1=ScaleOf==ELDSkillScaleTerm::Area?TEXT("范围"):ScaleOf==ELDSkillScaleTerm::Control?TEXT("控制时长"):TEXT("击退和拉近距离");
                    const FString Full=FString::Printf(TEXT("%s +（%s × %s），每份最多 +100%%"),*Grown1,*Reading,*Times(FactorBp));
                    // The share in basis points: stat points x factor, each copy at most +100%.
                    const FString Share=HudPercent(N*FMath::Min<int64>(FMath::Max<int64>(ReadP2,0)*Effect.RatioBp/100,10000));
                    Eq(ReadP2>0?FString::Printf(TEXT("%s +%s%s，每份最多 +100%%"),*Grown1,*Share,*Raised)
                        :FString::Printf(TEXT("%s变大%s，每份最多 +100%%"),*Grown1,*Raised),Full,ReadP2>0?TEXT("+")+Share:FString());
                    break;
                }
                case ELDSkillScaleTerm::FlightSpeed: case ELDSkillScaleTerm::KnockbackDistance:
                    if(ScaleOf==ELDSkillScaleTerm::FlightSpeed&&Definition->Id==TEXT("build_run_hit"))
                    {
                        Out.Lines.Add(TEXT("你的移速越高，飞行物就飞得越快。站着放也有效。"));
                        Eq(ReadP2>0?FString::Printf(TEXT("飞行速度 +%s 米/秒%s；冲刺、后撤等随之变快。"),*Longer,*Raised)
                            :FString::Printf(TEXT("飞行速度变快%s；冲刺、后撤等随之变快。"),*Raised),
                            FString::Printf(TEXT("飞行速度 +（移速 × %s）米/秒；冲刺、后撤等随之变快。"),*Times(FactorBp)),ReadP2>0?TEXT("+")+Longer:FString());
                        break;
                    }
                    if(ScaleOf==ELDSkillScaleTerm::KnockbackDistance&&Effect.DurationMs>0)
                    {
                        Out.Lines.Add(FString::Printf(TEXT("出招前跑得越远，就能把人推得越远、拉得越远。只算最近 %s，跑出 %s 就蓄满，往回跑会抵消。"),
                            *HudSeconds(Effect.DurationMs),*Meters(Effect.DistanceCm,1)));
                        const int64 Full=N*Term(Effect.RatioBp,Stats.MoveSpeedP2);
                        const FString Extra=Stats.MoveSpeedP2>0?FString::Printf(TEXT("多推或多拉 %s 米"),*HudDecimal(double(Full)/10000.)):TEXT("增加推拉距离");
                        Out.Lines.Add(FString::Printf(TEXT("站着不动，推拉距离不变。跑满后%s（出招时移速的 %s）。"),*Extra,*HudPercent(FactorBp)));
                        Out.Lines.Add(TEXT("冲刺、被推和传送都不算。几招共用这段助跑，放出带助跑的招式才用掉，出手前被打断不算。"));
                        break;
                    }
                    // The rule adds stat x factor in cm (cm/s). Move speed itself reads in m/s, so its factor already reads in metres;
                    // any other stat's factor is shown per metre.
                {
                    const bool bSpeed=ScaleOf==ELDSkillScaleTerm::FlightSpeed;
                    const TCHAR* Grows=bSpeed?TEXT("飞行速度"):TEXT("击退距离");
                    const TCHAR* Unit=bSpeed?TEXT("/秒"):TEXT("");
                    const TCHAR* Also=bSpeed?TEXT("；冲刺、后撤等随之变快"):TEXT("");
                    Eq(ReadP2>0?FString::Printf(TEXT("%s +%s 米%s%s%s"),Grows,*Longer,Unit,*Raised,Also):FString::Printf(TEXT("%s增加%s%s"),Grows,*Raised,Also),
                        FString::Printf(TEXT("%s +（%s × %s）米%s%s"),Grows,*StatName,
                            ScaleBy==ELDSkillScaleStat::MoveSpeed?*Times(FactorBp):*FString::SanitizeFloat(double(FactorBp)/1000000.,0),Unit,Also),
                        ReadP2>0?TEXT("+")+Longer:FString());
                    break;
                }
                default:
                {
                    const TCHAR* Label=ScaleOf==ELDSkillScaleTerm::Damage?TEXT("额外伤害"):ScaleOf==ELDSkillScaleTerm::Shield?TEXT("额外护盾")
                        :ScaleOf==ELDSkillScaleTerm::ImpactDamage?TEXT("撞停伤害"):TEXT("每次命中得劲");
                    const FString Value=StatNow>0?HudPoints(Term(FactorBp,StatNow)):FString();
                    Eq(Value.IsEmpty()?Label+Raised:FString::Printf(TEXT("%s %s%s"),Label,*Value,*Raised),
                        FString::Printf(TEXT("%s = %s × %s%s"),Label,*Reading,*Times(FactorBp),Value.IsEmpty()?TEXT(""):*(TEXT(" = ")+Value)),Value);
                    break;
                }
                }
            }
            break;
        // The other terms each card states in data, named in the hover card's words.
        case ELDDemoEffectOp::CraftCost: break;
        case ELDDemoEffectOp::Lifesteal:
        {
            const FString Back=Whole(Term(AllCopies(Effect.MaxHPRatioBp),Stats.MaxHPP2));
            Eq(FString::Printf(TEXT("第三拳命中回血 %s%s · 打野怪 ×%s · 前两拳不回，暴击不放大"),*Back,*ScaleTag({LDTerms::MaxHealth()}),
                *HudPercent(Effect.SecondaryRatioBp)),
                FString::Printf(TEXT("第三拳命中回血 = 你的%s × %s · 打野怪 ×%s · 前两拳不回，暴击不放大"),*LDTerms::MaxHealth(),
                *HudPercent(AllCopies(Effect.MaxHPRatioBp)),*HudPercent(Effect.SecondaryRatioBp)),Back);
            break;
        }
        case ELDDemoEffectOp::SkillLifesteal:
            Eq(FString::Printf(TEXT("回血：这次实际扣血的 %s（护盾挡下的不算）"),*HudPercent(N*Effect.RatioBp)),
                FString::Printf(TEXT("回血 = 这次实际扣血 × %s（护盾挡下的不算）"),*HudPercent(N*Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::Slow:
            Out.Lines.Add(FString::Printf(TEXT("%s：%s -%s · %s（多份取最强、时长相加）"),LDTerms::Slow,LDTerms::MoveSpeed,
                *HudPercent(Effect.RatioBp),*HudSeconds(N*Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::Stun: Out.Lines.Add(FString::Printf(TEXT("%s %s（多份时长相加）"),LDTerms::Stun,*HudSeconds(N*Effect.DurationMs)));break;
        case ELDDemoEffectOp::Knockback:
            // A card with a pull row turns this push into that pull (LDCombatCards' compile, the release's bKnockbackPull): the
            // pull line says it.
            if(Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Row){return Row.GetOp()==ELDDemoEffectOp::Pull;})){break;}
            Out.Lines.Add(FString::Printf(TEXT("%s %s · 用时 %s"),LDTerms::WorkshopKnockback,*Meters(Effect.DistanceCm,N),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::Pull:
            Out.Lines.Add(FString::Printf(TEXT("%s %s · 最近停在 %s · 用时 %s"),Effect.bCenterOnly?TEXT("拉向中心"):TEXT("拉近"),
                *Meters(Effect.DistanceCm,N),*Meters(Effect.RadiusCm,1),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::Dash:
            Out.Lines.Add(FString::Printf(TEXT("%s %s · 用时 %s"),Effect.bReverse?TEXT("向后闪"):TEXT("冲刺"),*Meters(Effect.DistanceCm,N),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::DashBack:
            Out.Lines.Add(FString::Printf(TEXT("后撤 %s · 用时 %s"),*Meters(Effect.DistanceCm,N),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::Leap: Out.Lines.Add(FString::Printf(TEXT("跳到落点，用时 %s，越过人、摆件和矮墙"),*HudSeconds(Effect.DurationMs)));break;
        case ELDDemoEffectOp::LockBreak:
            Out.Lines.Add(FString::Printf(TEXT("甩掉别人对你的锁定，之后 %s内不能被锁定"),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::MomentumGain: Out.Lines.Add(FString::Printf(TEXT("命中得 %s %s"),*HudPoints(N*Effect.BaseP2),LDTerms::Momentum));break;
        case ELDDemoEffectOp::MomentumSteal:
            Out.Lines.Add(FString::Printf(TEXT("命中偷 %s %s，按 %s 转给你"),*HudPoints(N*Effect.BaseP2),LDTerms::Momentum,*HudPercent(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::Breach:
            Out.Lines.Add(FString::Printf(TEXT("%s %lld 层 · 每层%s -%s · 最多 %lld 层 · 持续 %s，新层刷新"),LDTerms::Breach,
                N*int64(FMath::Max(Effect.Count,Effect.BasicCount)),LDTerms::Resist,*HudBreachPerStack(Tuning),Tuning.BreachMaxStacks,
                *HudSeconds(Tuning.BreachMs)));
            break;
        case ELDDemoEffectOp::SkillElement:
            Out.Lines.Add(FString::Printf(TEXT("命中挂%s %d 层"),*ElementName(Effect.Element),Effect.Count));
            break;
        case ELDDemoEffectOp::Wet:
            Out.Lines.Add(FString::Printf(TEXT("弄湿 %s · %s -%s"),*HudSeconds(Tuning.WetMs),LDTerms::MoveSpeed,*HudPercent(Tuning.WetSlowBp)));
            break;
        case ELDDemoEffectOp::Chill:
            Out.Lines.Add(FString::Printf(TEXT("寒冷 %s · %s -%s · %s -%s"),*HudSeconds(Tuning.Elements.ChillMs),LDTerms::AttackSpeed,
                *HudPercent(Tuning.Elements.ChillAttackSlowBp),LDTerms::MoveSpeed,*HudPercent(Tuning.Elements.ChillMoveSlowBp)));
            break;
        case ELDDemoEffectOp::Electrify:
            Out.Lines.Add(FString::Printf(TEXT("带电 %s · 目标每吃第 %lld 次直接命中电一下：反应伤害 × %s，波及 %s内你的其他敌人"),
                *HudSeconds(Tuning.Elements.ShockMs),Tuning.Elements.ShockEveryNthHit,*HudPercent(Tuning.Elements.ShockRatioBp),
                *Meters(Tuning.Elements.ShockSplashRadiusCm,1)));
            break;
        case ELDDemoEffectOp::Rot:
            if(!bExpand)
            {
                const FString PerSecond=HudPoints(Tuning.Elements.RotPerSecP2+Term(Tuning.Elements.RotAPRatioPerSecBp,Stats.APP2));
                const int64 HealCutBp=Effect.RatioBp>0?Effect.RatioBp:Tuning.Elements.RotHealCutBp;
                const FString Full=FString::Printf(TEXT("每秒 %s%s · 馊 %s · 治疗 -%s · 新护盾 -%s，已经套上的盾不会变薄"),*PerSecond,
                    *ScaleTag({LDTerms::AbilityPower}),*HudSeconds(Effect.DurationMs>0?Effect.DurationMs:Tuning.Elements.RotMs),*HudPercent(HealCutBp),
                    *HudPercent(FMath::Max(Tuning.Elements.RotShieldCutBp,HealCutBp)));
                Eq(Full,Full,PerSecond);
                break;
            }
            if(Definition->Id==TEXT("build_rot"))
            {
                Out.Lines.Add(FString::Printf(TEXT("敌人中了「馊」，会持续掉血 %s。这期间，他的回血量减少 %s，新加的护盾减少 %s。"),
                    *HudSeconds(Effect.DurationMs),*HudPercent(Effect.RatioBp),*HudPercent(FMath::Max(Tuning.Elements.RotShieldCutBp,Effect.RatioBp))));
                Out.Lines.Add(TEXT("已经套上的盾不会变薄。"));
                Out.Lines.Add(FString::Printf(TEXT("每秒 %s + %s；技能挂上的每秒至少 %s × 该技能伤害"),
                    *HudPoints(Tuning.Elements.RotPerSecP2),*PowerShare(Tuning.Elements.RotAPRatioPerSecBp),*HudPercent(Tuning.Elements.RotSkillRatioPerSecBp)));
                Out.Lines.Add(TEXT("装在本体上，每套普攻从第二拳起才挂「馊」，不额外附带这张牌的技能直伤。"));
                break;
            }
            Out.Lines.Add(FString::Printf(TEXT("馊 %s · 治疗 -%s · 新护盾 -%s · 每秒 %s + %s；技能挂上的每秒至少 %s × 该技能伤害"),
                *HudSeconds(Effect.DurationMs>0?Effect.DurationMs:Tuning.Elements.RotMs),
                *HudPercent(Effect.RatioBp>0?Effect.RatioBp:Tuning.Elements.RotHealCutBp),
                *HudPercent(FMath::Max(Tuning.Elements.RotShieldCutBp,Effect.RatioBp>0?Effect.RatioBp:Tuning.Elements.RotHealCutBp)),
                *HudPoints(Tuning.Elements.RotPerSecP2),
                *PowerShare(Tuning.Elements.RotAPRatioPerSecBp),*HudPercent(Tuning.Elements.RotSkillRatioPerSecBp)));
            break;
        case ELDDemoEffectOp::GroundMark:
        {
            const FLDDemoGroundParameters& G=Tuning.Ground;
            // A row that names its element (a recipe's ground) states that ground alone.
            if(Effect.Element==ELDDemoElement::Chill||Effect.Element==ELDDemoElement::Water||Effect.Element==ELDDemoElement::Fire
                ||Effect.Element==ELDDemoElement::Rot)
            {
                const bool bIce=Effect.Element==ELDDemoElement::Chill,bPuddle=Effect.Element==ELDDemoElement::Water,
                    bFire=Effect.Element==ELDDemoElement::Fire;
                Out.Lines.Add(FString::Printf(TEXT("留下%s：半径 %s · 持续 %s"),
                    bIce?TEXT("冰面"):bPuddle?TEXT("水洼"):bFire?TEXT("火场"):TEXT("毒雾"),
                    *Meters(bIce?G.IceRadiusCm:bPuddle?G.PuddleRadiusCm:bFire?G.FireRadiusCm:G.MiasmaRadiusCm,1),
                    *HudSeconds(bIce?G.IceMs:bPuddle?G.PuddleMs:bFire?G.FireMs:G.MiasmaMs)));
                break;
            }
            Out.Lines.Add(FString::Printf(TEXT("留下所选元素的地面：水洼 半径 %s %s · 冰面 半径 %s %s · 火场 半径 %s %s · 毒雾 半径 %s %s；同元素每多一份，那块地面多持续一倍时间"),
                *Meters(G.PuddleRadiusCm,1),*HudSeconds(G.PuddleMs),*Meters(G.IceRadiusCm,1),*HudSeconds(G.IceMs),
                *Meters(G.FireRadiusCm,1),*HudSeconds(G.FireMs),*Meters(G.MiasmaRadiusCm,1),*HudSeconds(G.MiasmaMs)));
            break;
        }
        case ELDDemoEffectOp::Zone:
            Out.Lines.Add(FString::Printf(TEXT("区域 半径 %s · 持续 %s · %lld 跳，每 %s%s"),*Meters(Effect.RadiusCm,1),*HudSeconds(N*Effect.DurationMs),
                N*int64(Effect.Count),*HudSeconds(Effect.IntervalMs),
                *(Effect.DelayMs>0?FString::Printf(TEXT(" · 首跳 %s后"),*HudSeconds(Effect.DelayMs)):FString())));
            break;
        case ELDDemoEffectOp::ZoneSlow:
            Out.Lines.Add(FString::Printf(TEXT("区域内每 %s %s：%s -%s，持续 %s"),*HudSeconds(Effect.IntervalMs),LDTerms::Slow,LDTerms::MoveSpeed,
                *HudPercent(Effect.RatioBp),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::ZoneBurn:
            Out.Lines.Add(FString::Printf(TEXT("区域内每 %s 挂%s %lld 层"),*HudSeconds(Effect.IntervalMs),LDTerms::Burn,N*int64(Effect.Count)));
            break;
        case ELDDemoEffectOp::Bag:
        {
            // The wall's life as authored (its base and per-level step), not a guessed live total.
            const FLDDemoEffectDefinition* AuthoredBag=Definition->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Row)
                {return Row.GetOp()==ELDDemoEffectOp::Bag;});
            const FLDDemoEffectDefinition& Wall=AuthoredBag?*AuthoredBag:Effect;
            // The blocker as PlaceBag shapes it: the run plus the half-thickness at each end, twice the half-thickness across.
            // Walls are not counted: each stands for its own life (PlaceBag).
            const double ThickCm=2.*Effect.DistanceCm.ToDouble();
            Out.Lines.Add(FString::Printf(TEXT("立墙：存在 %s · 生命 %s + 每级 %s + %s %s%s · 长 %s 米 · 厚 %s 米 · 炸开半径 %s"),
                *HudSeconds(N*Effect.DurationMs),*HudPoints(N*Wall.BaseP2),*HudPoints(N*Wall.LimitP2),
                *HudPercent(FMath::Min<int64>(N*Wall.MaxHPRatioBp,10000)),*LDTerms::MaxHealth(),
                *(Wall.RatioBp>0?FString::Printf(TEXT("，再 ×%s"),*Times(Wall.RatioBp)):FString()),
                *HudMeters(Effect.ExtraDistanceCm.ToDouble()+ThickCm),*HudMeters(ThickCm),*Meters(Effect.RadiusCm,1)));
            if(Effect.ExtraDistanceCm.Numerator>0)
            {
                Out.Lines.Add(FString::Printf(TEXT("墙升起 %s，站在墙线上的人被挤到近的一侧 · 立好后挡住所有飞行物（自己的也挡）和墙后的范围伤害 · 近战普攻和冲刺能打墙（冲刺一下 %s 攻击力） · 同一招每份最多 %d 面，多立时最早的沉下"),
                    *HudSeconds(Content->Parameters.Grammar.WallRiseMs),*HudPercent(Content->Parameters.Grammar.DashWallStrikeADRatioBp),
                    FMath::Max(Content->Parameters.Grammar.CreationLiveCap,1)));
            }
            break;
        }
        case ELDDemoEffectOp::ChainBounce:
            Out.Lines.Add(FString::Printf(TEXT("跳向附近敌人：%lld 跳 · 每跳伤害是上一跳的 %s · 搜索 %s · 每跳间隔 %s"),N*int64(Effect.Count),
                *HudPercent(Effect.RatioBp),*Meters(Effect.RadiusCm,1),*HudSeconds(Effect.IntervalMs)));
            break;
        case ELDDemoEffectOp::ProjectilePierce:
            Out.Lines.Add(FString::Printf(TEXT("穿透最多 %lld 个敌人 · 每个额外目标吃 %s"),N*int64(Effect.Count),*HudPercent(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::ProjectileFan:
            Out.Lines.Add(FString::Printf(TEXT("飞行物分成 %d 个，扇面 %s° · 每多一份再 +%d 个 · 每个都带完整效果"),Effect.Count,
                *HudRational(Effect.AngleDegrees),Effect.BasicCount));
            break;
        case ELDDemoEffectOp::WallBounce: Out.Lines.Add(FString::Printf(TEXT("飞行物撞上地形、地图边缘或任何人立的墙反弹 %lld 次"),N*int64(Effect.Count)));break;
        case ELDDemoEffectOp::PushRebound:
            Out.Lines.Add(FString::Printf(TEXT("被推的敌人撞墙弹回，保留剩余推距的 %s，最多 %lld 次"),*HudPercent(Effect.RatioBp),N*int64(Effect.Count)));
            break;
        case ELDDemoEffectOp::PushTransfer:
            Out.Lines.Add(FString::Printf(TEXT("被推的敌人撞到别人：把剩余推距的 %s 传给对方（不装也会传 %s）"),*HudPercent(FMath::Min<int64>(N*Effect.RatioBp,10000)),
                *HudPercent(Content->Parameters.Grammar.BodyCarryBp)));
            break;
        case ELDDemoEffectOp::SlideOn: Out.Lines.Add(FString::Printf(TEXT("被推或被拉的敌人之后再滑 %s"),*Meters([&Effect,N]{FLDDemoRational Long=Effect.DistanceCm;Long.Numerator*=N;return Long;}(),1)));break;
        case ELDDemoEffectOp::Flight:
        {
            TArray<FString> Shape;
            if(Effect.MultiplierBp>0){Shape.Add(FString::Printf(TEXT("速度 ×%s"),*Times(Effect.MultiplierBp)));}
            if(Effect.RatioBp>0){Shape.Add(FString::Printf(TEXT("半径 ×%s"),*Times(Effect.RatioBp)));}
            if(Effect.SecondaryRatioBp>0){Shape.Add(FString::Printf(TEXT("射程 ×%s"),*Times(Effect.SecondaryRatioBp)));}
            Out.Lines.Add(TEXT("飞行物 ")+FString::Join(Shape,TEXT(" · "))+TEXT("（多份相乘）"));
            break;
        }
        case ELDDemoEffectOp::Reshape:
        {
            TArray<FString> Shape;
            if(Effect.MultiplierBp>10000){Shape.Add(FString::Printf(TEXT("范围 +%s"),*HudPercent(N*(Effect.MultiplierBp-10000))));}
            if(Effect.RatioBp>0){Shape.Add(FString::Printf(TEXT("射程 +%s"),*HudPercent(N*Effect.RatioBp)));}
            if(Effect.SecondaryRatioBp>0){Shape.Add(FString::Printf(TEXT("远于 %s 时 +%s"),*Meters(Effect.DistanceCm,1),*HudPercent(Effect.SecondaryRatioBp)));}
            if(Effect.CostRatioBp>0){Shape.Add(FString::Printf(TEXT("控制时长 +%s"),*HudPercent(N*Effect.CostRatioBp)));}
            Out.Lines.Add(FString::Join(Shape,TEXT(" · ")));
            break;
        }
        case ELDDemoEffectOp::DeliveryAmp:
        {
            TArray<FString> Shape;
            if(Effect.RatioBp>0){Shape.Add(FString::Printf(TEXT("范围 +%s"),*HudPercent(N*Effect.RatioBp)));}
            if(Effect.SecondaryRatioBp>0){Shape.Add(FString::Printf(TEXT("射程 +%s"),*HudPercent(N*Effect.SecondaryRatioBp)));}
            if(Effect.MultiplierBp>0){Shape.Add(FString::Printf(TEXT("飞行速度 +%s"),*HudPercent(N*Effect.MultiplierBp)));}
            if(Effect.CostRatioBp>0){Shape.Add(FString::Printf(TEXT("持续 +%s"),*HudPercent(N*Effect.CostRatioBp)));}
            Out.Lines.Add(FString::Join(Shape,TEXT(" · ")));
            break;
        }
        case ELDDemoEffectOp::SelfBuff:
        {
            // Copies merge as LDSkillCraft::AddCopy does: the strongest cut, timed stats and per-stat packages add per copy, a
            // pure-cut copy adds its duration while a copy with stats holds the longest.
            const auto Stack=[N](TArray<FLDDemoStatBonus> Bonuses)
            {
                for(FLDDemoStatBonus& Bonus:Bonuses){Bonus.Amount*=N;Bonus.Cm.Numerator*=N;}
                return Bonuses;
            };
            const bool bPureCut=Effect.Stats.IsEmpty()&&Effect.ByStat.IsEmpty();
            TArray<FString> Buff;
            if(Effect.RatioBp>0){Buff.Add(FString::Printf(TEXT("受到伤害 -%s"),*HudPercent(Effect.RatioBp)));}
            if(!Effect.Stats.IsEmpty()){Buff.Add(StatList(Stack(Effect.Stats)));}
            if(!Effect.ByStat.IsEmpty())
            {
                // One package per point-bought stat (ELDMilestoneStat order); the release takes the one with the most points.
                TArray<FString> Packages;
                for(const FLDDemoStatDefinition& Bought:Content->Stats)
                {
                    ELDMilestoneStat Milestone=ELDMilestoneStat::Count;
                    if(!LDMilestones::StatOf(Bought.GetNativeId(),Milestone)||!Effect.ByStat.IsValidIndex(int32(Milestone))){continue;}
                    const FLDDemoStatPackage& Package=Effect.ByStat[int32(Milestone)];
                    TArray<FString> Gains;
                    if(Package.ReceiveBp>0){Gains.Add(FString::Printf(TEXT("受到的治疗和护盾 +%s"),*HudPercent(N*Package.ReceiveBp)));}
                    if(!Package.Stats.IsEmpty()){Gains.Add(StatList(Stack(Package.Stats)));}
                    if(!Gains.IsEmpty()){Packages.Add(ContentName(Content,Bought.Id)+TEXT(" ")+FString::Join(Gains,TEXT("、")));}
                }
                Buff.Add(TEXT("按加点最多的属性（属性点相同时取靠前的）：")+FString::Join(Packages,TEXT("；")));
            }
            Out.Lines.Add(FString::Printf(TEXT("释放后 %s内：%s"),*HudSeconds(bPureCut?N*Effect.DurationMs:Effect.DurationMs),*FString::Join(Buff,TEXT(" · "))));
            break;
        }
        case ELDDemoEffectOp::ControlGuard:
            Out.Lines.Add(FString::Printf(TEXT("释放后 %s内，受到的硬控时长 ×%s%s"),*HudSeconds(N*Effect.DurationMs),*HudPercent(Effect.RatioBp),
                *(Effect.Count>0?FString::Printf(TEXT("（只算接下来 %lld 次）"),N*int64(Effect.Count)):FString())));
            break;
        case ELDDemoEffectOp::DisplaceResist:
            Out.Lines.Add(FString::Printf(TEXT("释放后 %s内不会被推动"),*HudSeconds(N*Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::ReflectStance:
            Out.Lines.Add(FString::Printf(TEXT("释放后 %s内弹回飞向你的敌方飞行物"),*HudSeconds(N*Effect.DurationMs)));
            Out.Lines.Add(FString::Printf(TEXT("架招期间也挡选手的第三拳重击和冲刺：免伤，清零对方连段并%s %s · %s（派生的拳不算）"),LDTerms::Slow,
                *HudPercent(Content->Parameters.Cards.StanceCounterSlowBp),*HudSeconds(Content->Parameters.Cards.StanceCounterSlowMs)));
            break;
        case ELDDemoEffectOp::HitHasteOther:
            Out.Lines.Add(FString::Printf(TEXT("命中时，其他技能剩余%s -%s · 每次释放一次"),LDTerms::WorkshopCooldown,*HudSeconds(N*Effect.AmountMs)));
            break;
        case ELDDemoEffectOp::HitRefund:
            Out.Lines.Add(FString::Printf(TEXT("首次命中返还剩余%s的 %s · 每次释放一次"),LDTerms::WorkshopCooldown,*HudPercent(Effect.RatioBp)));
            Out.Lines.Add(FString::Printf(TEXT("命中的选手脚下画 %s 的“×”；打中脚下没有你的“×”的选手改为返还 %s（同一技能 %s内最多一次）"),
                *HudSeconds(Effect.DurationMs),*HudPercent(Effect.SecondaryRatioBp),*HudSeconds(Effect.IntervalMs)));
            break;
        case ELDDemoEffectOp::AutoRecast:
            Out.Lines.Add(FString::Printf(TEXT("%s后自动再放 %lld 次，效果 %s"),*HudSeconds(Effect.DelayMs),N,*HudPercent(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::SkillGrowth:
            Out.Lines.Add(FString::Printf(TEXT("这个技能每命中一次，本局效果 +%s，不设上限"),*HudPercent(Effect.RatioBp)));
            Out.Lines.Add(GrowthStakeLine(Content->Parameters.Cards));
            break;
        case ELDDemoEffectOp::FuelTheFire:
            Out.Lines.Add(FString::Printf(TEXT("普攻每拳让目标身上的灼烧、馊和流血额外跳 %s 的量，原本的照常跳"),*HudSeconds(N*Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::ComboCast:
            Out.Lines.Add(FString::Printf(TEXT("第三拳命中时免费放一次这一列技能：伤害与护盾 %s，硬控时长 50%% · 不付劲、不进冷却、冷却中也放 · 每 %s 最多一次"),
                *HudPercent(Content->Parameters.Cards.FistSkillShareBp),*HudSeconds(Content->Parameters.Cards.FistSkillCooldownMs)));
            break;
        case ELDDemoEffectOp::BurnCap: Out.Lines.Add(FString::Printf(TEXT("%s层数上限 %d"),LDTerms::Burn,Effect.Count));break;
        case ELDDemoEffectOp::ReactionFactor:
            Out.Lines.Add(FString::Printf(TEXT("触发反应时，把主伤害的 %s 波及 %s内"),*HudPercent(Effect.RatioBp),*Meters(Effect.RadiusCm,1)));
            break;
        case ELDDemoEffectOp::ReactionMomentum: case ELDDemoEffectOp::ComboMomentum:
            Out.Lines.Add(FString::Printf(TEXT("%s回 %s %s"),Effect.GetOp()==ELDDemoEffectOp::ComboMomentum?TEXT("第三拳命中时"):TEXT("触发反应时"),
                *HudPoints(Effect.LimitP2),LDTerms::Momentum));
            break;
        case ELDDemoEffectOp::HomeTurf:
            Out.Lines.Add(FString::Printf(TEXT("站在自己的造物里释放：击退、控制、范围和造物时长 +%s"),*HudPercent(N*Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::Tether:
            Out.Lines.Add(FString::Printf(TEXT("拴住%s %s · 超过 %s 互相拉回 · 超过 %s 断开"),
                *(Effect.Count>1?FString::Printf(TEXT("前 %d 个命中的敌人"),Effect.Count):FString(TEXT("第一个命中的敌人"))),*HudSeconds(Effect.DurationMs),
                *Meters(Effect.DistanceCm,1),*Meters(Effect.RadiusCm,1)));
            break;
        case ELDDemoEffectOp::Tape:
            Out.Lines.Add(FString::Printf(TEXT("封条长 %s · 存在 %s · 敌人跨过：吃这招的完整效果，另%s %s，%s %s %s（每人每条一次）"),*Meters([&Effect,N]{FLDDemoRational Long=Effect.DistanceCm;Long.Numerator*=N;return Long;}(),1),
                *HudSeconds(Effect.DurationMs),LDTerms::Stun,*HudSeconds(Effect.SecondaryDurationMs),LDTerms::Slow,*HudPercent(Effect.RatioBp),
                *HudSeconds(Effect.ExtraDurationMs)));
            break;
        case ELDDemoEffectOp::EscortBag:
            Out.Lines.Add(FString::Printf(TEXT("%lld 块板立在你面前 %s 处（并排，按住拖动定板面朝向）：每块生命 %s · 宽 %s · 持续 %s"),N,*Meters(Effect.DistanceCm,1),
                *HudPoints(Effect.BaseP2),*Meters([&Effect]{FLDDemoRational Wide=Effect.RadiusCm;Wide.Numerator*=2;return Wide;}(),1),
                *HudSeconds(N*Effect.DurationMs)));
            Out.Lines.Add(FString::Printf(TEXT("敌方飞行物碰到板按板面角度弹开，改归你，伤害留 %s · 同一飞行物最多被反弹 %d 次，之后板挡下它并掉血 · 被击退撞上板的人也按板面弹开"),
                *HudPercent(ALDCombatDirector::ReflectKeepBp),ALDCombatDirector::MaxFlightReflections));
            break;
        case ELDDemoEffectOp::Flop:
            Out.Lines.Add(FString::Printf(TEXT("%s内下一次被技能或冲刺打中、被推：免掉，回 %s %s，%s内的出手者%s %s"),*HudSeconds(N*Effect.DurationMs),
                *HudPoints(Effect.BaseP2),LDTerms::Momentum,*Meters(Effect.DistanceCm,1),LDTerms::Stun,*HudSeconds(Effect.SecondaryDurationMs)));
            Out.Lines.Add(FString::Printf(TEXT("也挡选手的第三拳重击：免伤，清零对方连段并%s %s · %s（派生的拳不算）"),LDTerms::Slow,
                *HudPercent(Content->Parameters.Cards.StanceCounterSlowBp),*HudSeconds(Content->Parameters.Cards.StanceCounterSlowMs)));
            break;
        case ELDDemoEffectOp::ShareYield:
            Out.Lines.Add(FString::Printf(TEXT("护盾、治疗和增益按命中的人各给一份：直接命中 %s · 跳伤 %s · 最多 %d 人"),
                *HudPercent(N*Effect.RatioBp),*HudPercent(N*Effect.SecondaryRatioBp),Effect.Count));
            break;
        case ELDDemoEffectOp::LinkLine:
            Out.Lines.Add(TEXT("桩会连到你放的其他摆件上。没有摆件可连，就连到你身上。"));
            Out.Lines.Add(FString::Printf(TEXT("敌人跨过线，会吃到这招 %s 的效果。桩有 %s 点生命，半径 %s，持续 %s。"),
                *HudPercent(N*Effect.RatioBp),*HudPoints(Effect.BaseP2),*Meters(Effect.RadiusCm,1),*HudSeconds(Effect.DurationMs)));
            Out.Lines.Add(TEXT("桩像墙一样挡下敌方飞行物并掉血；你自己的命中、连锁和推不会打掉或推动它，结束时不爆炸。"));
            Out.Lines.Add(TEXT("线扫过站着不动的人不算跨线。"));
            break;
        case ELDDemoEffectOp::Tab:
            Out.Lines.Add(FString::Printf(TEXT("命中照常生效，另把这次伤害的 %s 记在每个敌人身上 %s；你普攻打中他时兑现，到期没打也自动兑现"),
                *HudPercent(N*Effect.RatioBp),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::BlinkBack:
            Out.Lines.Add(FString::Printf(TEXT("释放后 %s内再按一次，闪到这次留下的东西旁边"),*HudSeconds(N*Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::SetupMark:
            Out.Lines.Add(FString::Printf(TEXT("命中做标记 %s：另一个技能打中它时伤害 +%s，并消耗标记"),*HudSeconds(Effect.DurationMs),*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::RecentCastAmp:
            Out.Lines.Add(FString::Printf(TEXT("最近 %s内每放过一个其他技能，伤害 +%s"),*HudSeconds(Effect.IntervalMs),*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::ElementHandoff:
            Out.Lines.Add(FString::Printf(TEXT("%s内放出的下一个其他技能带上这个技能的元素"),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::Juggle:
            Out.Lines.Add(TEXT("这招把人打飞后，换另一个技能直接打中他。"));
            Out.Lines.Add(Effect.ExtraDurationMs>0
                ?FString::Printf(TEXT("还在空中（击退多滑 %s）：这一下伤害提高 %s，再推一次。"),*HudSeconds(Effect.ExtraDurationMs),*HudPercent(N*Effect.RatioBp))
                :FString::Printf(TEXT("还在空中：这一下伤害提高 %s，再推一次。"),*HudPercent(N*Effect.RatioBp)));
            if(Effect.DurationMs>0)
            {
                Out.Lines.Add(FString::Printf(TEXT("落地后 %s内：这张牌只加 %s 伤害。"),*HudSeconds(Effect.DurationMs),*HudPercent(N*Effect.SecondaryRatioBp)));
                Out.Lines.Add(TEXT("每次击飞只能追打一次。半路撞停，或被另一记推打断，就没有落地追打的机会。"));
                Out.Lines.Add(TEXT("持续伤害、反弹和自动重放都不算。"));
            }
            break;
        case ELDDemoEffectOp::BulkShove:
            Scaled(Effect,TEXT("冲撞伤害"),FString::Printf(TEXT(" · 推开 %s，你的生命上限每比对方多 %s 再推 %s"),*Meters(Effect.DistanceCm,1),
                *HudPoints(Effect.LimitP2),*Meters(Effect.ExtraDistanceCm,1)));
            break;
        case ELDDemoEffectOp::HpPaidDamage:
            Out.Lines.Add(FString::Printf(TEXT("第一下命中时，这次付的血 × %s 变成伤害（付的血最多算生命上限的 %s）%s"),
                *HudPercent(Effect.RatioBp),*HudPercent(LDSkillCraft::MaxPaidHealthDamageBp),Copies>1?TEXT("（多张只算一次）"):TEXT("")));
            break;
        // Body cards.
        case ELDDemoEffectOp::ComboKnockback:
            Out.Lines.Add(FString::Printf(TEXT("第三拳命中时%s %s · 用时 %s"),LDTerms::WorkshopKnockback,*Meters(Effect.DistanceCm,1),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::BasicProjectile:
            Out.Lines.Add(FString::Printf(TEXT("普攻改为飞行物：射程 +%s · 飞行速度 %s/秒 · 半径 %s"),*Meters(Effect.DistanceCm,1),
                *Meters(Effect.ExtraDistanceCm,1),*Meters(Effect.RadiusCm,1)));
            break;
        case ELDDemoEffectOp::ComboSweep:
            Out.Lines.Add(FString::Printf(TEXT("第三拳横扫身前 %s° · 主目标以外的敌人吃 %s 伤害"),*HudRational(Effect.AngleDegrees),*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::HitGrowth:
            Out.Lines.Add(FString::Printf(TEXT("普攻命中每攒满 %d 进度升一档，每档 %s，本局保留"),Effect.Count,*StatList(Effect.Stats)));
            Out.Lines.Add(GrowthStakeLine(Content->Parameters.Cards));
            break;
        case ELDDemoEffectOp::KillGrowth: case ELDDemoEffectOp::ControlGrowth:
            Out.Lines.Add(FString::Printf(TEXT("%s每次 %s，本局保留%s"),Effect.GetOp()==ELDDemoEffectOp::KillGrowth?TEXT("击杀"):TEXT("控制敌人"),
                *StatList(Effect.Stats),*(Effect.RatioBp>0?FString::Printf(TEXT("；助攻按 %s 计"),*HudPercent(Effect.RatioBp)):FString())));
            if(Effect.GetOp()==ELDDemoEffectOp::KillGrowth){Out.Lines.Add(GrowthStakeLine(Content->Parameters.Cards));}
            break;
        // Phase 2E action cards.
        case ELDDemoEffectOp::RapidFire:
            Out.Lines.Add(FString::Printf(TEXT("连射：一共 %d 发（攻速达到 %s 时 %d 发），%s内打完；第 2 发起每发 %s 伤害、不带击退"),Effect.Count,
                *AttacksPerSecond(Effect.StepRate),Effect.BasicCount,*HudSeconds(Effect.DurationMs),*HudPercent(Effect.RatioBp)));
            Out.Lines.Add(FString::Printf(TEXT("方向：随瞄准连射 · 投掷：沿投掷线地毯连炸 · 锁定/自身：高频脉冲，目标超出 %s 射程就断 · 可与再来一遍、天女散花同装：每发都散射，再来一遍整串重放"),
                *Times(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::SweetSpot:
            Out.Lines.Add(FString::Printf(TEXT("甜区必暴（只对第一个打中的人）：方向飞满射程 %s 以上 · 投掷正中内圈 %s · 自身范围外环 %s–100%% · 锁定打背身"),
                *HudPercent(Effect.RatioBp),*HudPercent(Effect.SecondaryRatioBp),*HudPercent(Effect.CostRatioBp)));
            break;
        case ELDDemoEffectOp::HeadOn:
            Out.Lines.Add(FString::Printf(TEXT("打中正在前摇、冲刺或挥拳的人：按%s的额外伤害 ×%s，并清零他的普攻连段"),LDTerms::Resist,*Times(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::HpLead:
            Out.Lines.Add(FString::Printf(TEXT("你的血量百分比高于目标时：额外%s %s，并%s %s · %s"),LDTerms::WorkshopKnockback,*Meters(Effect.DistanceCm,1),
                LDTerms::Slow,*HudPercent(Effect.SecondaryRatioBp),*HudSeconds(Effect.SecondaryDurationMs)));
            break;
        case ELDDemoEffectOp::GuardRebound:
            Out.Lines.Add(FString::Printf(TEXT("护盾被敌方选手打破：%s内的敌人被气浪推开 %s · 护盾自然到期没破：返还剩余%s的 %s"),
                *Meters(Effect.RadiusCm,1),*Meters(Effect.DistanceCm,1),LDTerms::WorkshopCooldown,*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::CrowdSurge:
            Out.Lines.Add(FString::Printf(TEXT("一次打中的敌方选手每多 1 人（野怪不算），这次伤害和击退 +%s，最多 +%s"),*HudPercent(Effect.RatioBp),
                *HudPercent(Effect.MultiplierBp)));
            break;
        case ELDDemoEffectOp::QuickWit:
            Out.Lines.Add(FString::Printf(TEXT("命中后 %s内，下一个其他技能的%s消耗 -%s（%s越高越多，到%s上限 -%s）"),*HudSeconds(Effect.DurationMs),
                LDTerms::Momentum,*HudPercent(Effect.RatioBp),LDTerms::Haste,LDTerms::Haste,*HudPercent(Effect.SecondaryRatioBp)));
            break;
        // Recipe-only effects.
        case ELDDemoEffectOp::LeashHaste:
            Out.Lines.Add(FString::Printf(TEXT("拴住期间，你每次打中他，其他技能剩余%s -%s · 每 %s最多一次"),LDTerms::WorkshopCooldown,
                *HudSeconds(Effect.AmountMs),*HudSeconds(Effect.IntervalMs)));
            break;
        case ELDDemoEffectOp::CatchRefund:
            Out.Lines.Add(FString::Printf(TEXT("打中过人，飞回来时落在你 %s内算接住：返还这个技能剩余%s的 %s · 每次释放一次"),*Meters(Effect.RadiusCm,1),
                LDTerms::WorkshopCooldown,*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::TabHeal:
            Out.Lines.Add(FString::Printf(TEXT("记的账兑现时，你回复账上伤害的 %s"),*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::JuggleRefund:
            Out.Lines.Add(FString::Printf(TEXT("打飞他后换另一个技能追打命中：返还这个技能剩余%s的 %s"),LDTerms::WorkshopCooldown,*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::StanceBurst:
            Out.Lines.Add(FString::Printf(TEXT("架招挡下第一下时：%s内的敌人被推开 %s"),*Meters(Effect.RadiusCm,1),*Meters(Effect.DistanceCm,1)));
            break;
        case ELDDemoEffectOp::BurstAgain:
            Out.Lines.Add(FString::Printf(TEXT("炸开后跳到一个被炸到的敌人身上，%s后在他身边再炸：最多 %d 人 · 这招效果的 %s · 范围 %s"),*HudSeconds(Effect.DelayMs),
                Effect.Count,*HudPercent(Effect.RatioBp),*Meters(Effect.RadiusCm,1)));
            break;
        case ELDDemoEffectOp::BodyRebound:
            Out.Lines.Add(FString::Printf(TEXT("被你推开的敌人撞墙弹回：剩余距离的 %s · 最多 %d 次"),*HudPercent(Effect.RatioBp),Effect.Count));
            break;
        case ELDDemoEffectOp::IceDash:
            Out.Lines.Add(FString::Printf(TEXT("站在自己的冰面上起冲刺：冲刺%s -%s"),LDTerms::WorkshopCooldown,*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::DashSplit:
            Out.Lines.Add(FString::Printf(TEXT("冲刺充能 +1 层：每层独立回充，备用层不会过期 · 单次冲刺 %s"),*Meters(Effect.DistanceCm,1)));
            break;
        case ELDDemoEffectOp::DashRam:
            Scaled(Effect,TEXT("冲刺撞人伤害"),FString::Printf(TEXT(" · %s %s · 冲刺距离 +%s"),LDTerms::WorkshopKnockback,
                *Meters(Effect.DistanceCm,1),*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::DashIce:
            Out.Lines.Add(FString::Printf(TEXT("冲刺路径留下元素地面：宽 %s · 持续 %s"),*Meters(Effect.RadiusCm,1),*HudSeconds(Effect.DurationMs)));
            break;
        // RelocateNewestGround: the newest own ground, zone, trap or wall not yet moved, to the dash's end; no range limit.
        case ELDDemoEffectOp::GroundRelocate:
            Out.Lines.Add(TEXT("冲刺结束时，把你最新放下、还没挪过的地面、区域、雷或墙搬到落脚处，不限距离"));
            break;
        case ELDDemoEffectOp::LastStand:
            Out.Lines.Add(FString::Printf(TEXT("生命低于 %s 时，%s内别人每下最多打掉 1 点 · 每条命一次"),*HudPercent(Effect.RatioBp),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::ArmorToHp:
        {
            // The whole max HP then grows by the level amp (STAT.MaxHP.LevelAmpPerLevel), this part with it.
            const int64 AmpBp=10000+FMath::Max<int64>(Tuning.MaxHPLevelAmpBp,0)*FMath::Max<int64>(int64(Stats.Level)-1,0);
            const FString Amp=AmpBp>10000?FString::Printf(TEXT(" × %s"),*HudDecimal(double(AmpBp)/10000.)):FString();
            const FString Gain=TEXT("+")+Whole(Term(AmpBp,Stats.ResistP2*Effect.BaseP2/100));
            const FString Now=Stats.ResistP2>0?TEXT(" = ")+Gain:FString();
            Eq(FString::Printf(TEXT("%s %s%s（抗性不减）"),*LDTerms::MaxHealth(),*Gain,*ScaleTag({LDTerms::Resist})),
                FString::Printf(TEXT("%s +%s/点 × %s (%s)%s%s（抗性不减）"),*LDTerms::MaxHealth(),*HudPoints(Effect.BaseP2),LDTerms::Resist,
                *Whole(Stats.ResistP2),*Amp,*Now),Gain);
            break;
        }
        case ELDDemoEffectOp::ElementAura:
            Out.Lines.Add(FString::Printf(TEXT("%s内打你的敌人挂上你的元素"),*Meters(Effect.RadiusCm,1)));
            break;
        case ELDDemoEffectOp::SpellbladeEcho:
        {
            FLDDemoEffectDefinition Echo=Effect;Echo.BaseP2=0;Echo.ADRatioBp=0;Echo.APRatioBp=Effect.RatioBp;Echo.MaxHPRatioBp=0;
            Echo.ArmorRatioBp=0;Echo.ResistRatioBp=0;
            Scaled(Echo,TEXT("普攻附带伤害"),FString::Printf(TEXT(" · 释放技能后接下来 %d 次普攻 · %s内 · 半径 %s"),Effect.Count,
                *HudSeconds(Effect.DurationMs),*Meters(Effect.RadiusCm,1)));
            break;
        }
        case ELDDemoEffectOp::HeavyMallet:
        {
            // Phase 2E: the excess reads the attack speed before its cap (LDCombatCards' heavy_mallet) and grows the third punch
            // only, at most max_ratio; a third punch pinned on a wall stuns wall_stun (no certain crit any more).
            // P1-E: installed with 先出手, the per-percent share folds by CARDS.MalletHandsShare (amber 折算 badge, folded value).
            const FString Hands=ContentName(Content,TEXT("card_hands_first"));
            const int64 PairBp=FMath::Clamp<int64>(Tuning.Cards.MalletHandsShareBp,0,10000);
            const FString Pairing=Stats.bHandsFirstInstalled
                ?FString::Printf(TEXT("已和%s同装%s"),*Hands,*FoldBadge(PairBp,FString::Printf(TEXT("每 1%% +%s"),*HudPercent(Term(PairBp,AllCopies(Effect.RatioBp))))))
                :FString::Printf(TEXT("和%s同装时按 %s"),*Hands,*HudPercent(PairBp));
            Out.Lines.Add(FString::Printf(TEXT("%s超过 %s后，每超出门槛 1%% 第三拳伤害和击退各 +%s，最多 +%s（按不封顶的攻速算）· %s"),
                LDTerms::AttackSpeed,*AttacksPerSecond(Effect.ExtraDistanceCm),*HudPercent(AllCopies(Effect.RatioBp)),
                *HudPercent(Effect.MultiplierBp),*Pairing));
            Out.Lines.Add(FString::Printf(TEXT("第三拳把人推到墙上钉住（推距还剩至少 %s）时，改为眩晕 %s · 推人要靠别的牌（例如%s）"),
                *Meters(Tuning.Grammar.PinMinRemainingCm,1),*HudSeconds(Effect.ExtraDurationMs),*ContentName(Content,TEXT("card_third_shove"))));
            break;
        }
        case ELDDemoEffectOp::SkateBlade:
            Scaled(Effect,TEXT("冰面滑行伤害"),FString::Printf(TEXT(" · 被击退的敌人在冰面上每滑 %s 结算一次 · 你站在冰面上时 %s"),
                *Meters(Effect.DistanceCm,1),*StatList(Effect.Stats)));
            break;
        case ELDDemoEffectOp::HulkingPresence:
        {
            const int64 Steps=Effect.LimitP2>0?Stats.BonusMaxHPP2/Effect.LimitP2:0;
            // Passive push resistance (Phase 2C): a push keeps 1 / (1 + sum), never below COMBAT.PassivePushKeepFloor.
            const int64 KeepBp=LDCombatSourceRules::PassivePushKeepBp(Steps*N*Effect.SecondaryRatioBp,Tuning.Grammar.PushKeepFloorBp);
            Eq(FString::Printf(TEXT("每 %s 额外%s：范围 +%s（最多 +100%%）· 抗推 +%s（推距至少留 %s）· 当前 %lld 档，被推 %s"),
                *HudPoints(Effect.LimitP2),*LDTerms::MaxHealth(),*HudPercent(N*Effect.RatioBp),
                *HudPercent(N*Effect.SecondaryRatioBp),*HudPercent(Tuning.Grammar.PushKeepFloorBp),Steps,*HudPercent(KeepBp)),
                FString::Printf(TEXT("每 %s 额外%s (%s)：范围 +%s（最多 +100%%）· 抗推 +%s（推距 = 1 ÷ (1 + 抗推)，至少留 %s）· 当前 %lld 档，被推 %s"),
                *HudPoints(Effect.LimitP2),*LDTerms::MaxHealth(),*Whole(Stats.BonusMaxHPP2),*HudPercent(N*Effect.RatioBp),
                *HudPercent(N*Effect.SecondaryRatioBp),*HudPercent(Tuning.Grammar.PushKeepFloorBp),Steps,*HudPercent(KeepBp)));
            break;
        }
        case ELDDemoEffectOp::TonnageCrush:
        {
            const FString Crush=Whole(Term(N*Effect.RatioBp,Stats.BonusMaxHPP2));
            const FString Tail=FString::Printf(TEXT(" · 打野怪按 %s；以你为中心的范围技能命中也追加一次"),*HudPercent(Effect.SecondaryRatioBp));
            Eq(FString::Printf(TEXT("第三拳追加伤害 %s%s%s"),*Crush,*ScaleTag({TEXT("额外")+LDTerms::MaxHealth()}),*Tail),
                FString::Printf(TEXT("第三拳追加伤害 %s = %s 额外%s (%s)%s"),*Crush,*HudPercent(N*Effect.RatioBp),*LDTerms::MaxHealth(),
                *Whole(Stats.BonusMaxHPP2),*Tail),Crush);
            break;
        }
        case ELDDemoEffectOp::Thorns:
            Out.Lines.Add(FString::Printf(TEXT("反弹直接命中伤害的 %s"),*HudPercent(N*Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::IronHedgehog:
        {
            const FString Gain=TEXT("+")+HudPercent(Stats.ResistP2/100*Effect.RatioBp);
            const TCHAR* Once=Copies>1?TEXT("（多张只算一次）"):TEXT("");
            Eq(FString::Printf(TEXT("反弹比例 %s%s%s"),*Gain,*ScaleTag({LDTerms::Resist}),Once),
                FString::Printf(TEXT("反弹比例 + %s/点 × %s (%s) = %s%s"),*HudPercent(Effect.RatioBp),LDTerms::Resist,*Whole(Stats.ResistP2),
                *Gain,Once),Gain);
            break;
        }
        case ELDDemoEffectOp::ControlAmp:
            Out.Lines.Add(FString::Printf(TEXT("控制敌人后 %s内，下一个技能的击退和控制 +%s"),*HudSeconds(Effect.DurationMs),*HudPercent(Effect.RatioBp)));
            break;
        case ELDDemoEffectOp::IdleCharge:
            Out.Lines.Add(FString::Printf(TEXT("不造成伤害时每 %s 蓄一层：下一次伤害每层 +%s · 最多 %d 层"),*HudSeconds(Effect.IntervalMs),
                *HudPercent(Effect.RatioBp),Effect.Count));
            break;
        case ELDDemoEffectOp::EagleStance:
            Out.Lines.Add(FString::Printf(TEXT("站定 %s后：普攻射程 +%s · 移动后再保留 %s"),*HudSeconds(Effect.DelayMs),*Meters(Effect.DistanceCm,1),
                *HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::FocusAttackSpeed:
            // A12 (LDCombatCards' AdvanceCards): the stacks hold while the target stands within the radius, end the window after
            // it leaves, and restart at one on another target.
            Out.Lines.Add(FString::Printf(TEXT("连续普攻同一个敌人：每层%s +%s · 最多 %d 层 · 目标在 %s内一直保留，离开后 %s 清空 · 打别的敌人从 1 层重新叠"),
                LDTerms::AttackSpeed,*HudPercent(Effect.RatioBp),Effect.Count,*Meters(Effect.RadiusCm,1),*HudSeconds(Effect.DurationMs)));
            break;
        case ELDDemoEffectOp::ChaseSteal:
            Out.Lines.Add(FString::Printf(TEXT("每层偷目标 %s %s · 目标对你%s -%s（破防后，最多 %s）· 最多 %d 层 · 目标在 %s内一直保留，离开后保留 %s%s"),
                *HudPercent(Effect.RatioBp),LDTerms::MoveSpeed,LDTerms::Resist,*HudPercent(Effect.ResistRatioBp),
                *HudPercent(FMath::Min<int64>(int64(Effect.Count)*Effect.ResistRatioBp,10000)),Effect.Count,*Meters(Effect.RadiusCm,1),
                *HudSeconds(Effect.DurationMs),
                *(Effect.ExtraDurationMs>0?FString::Printf(TEXT(" · 命中后 %s内你的普攻叠层"),*HudSeconds(Effect.ExtraDurationMs)):FString())));
            break;
        case ELDDemoEffectOp::OvercapExtraHit:
        {
            const double Threshold=Effect.ExtraDistanceCm.ToDouble();
            const double Step=Effect.StepRate.ToDouble();
            const FString First=HudDecimal(Threshold+Step);
            const FString Mallet=ContentName(Content,TEXT("card_heavy_mallet"));
            const int64 PerStep=N*Effect.RatioBp;
            Out.Lines.Add(FString::Printf(TEXT("攻速达到每秒 %s 拳，每拳有 %s 的机会再打一下。攻速每提高 %s 次/秒，几率再加 %s 个百分点。"),
                *First,*HudPercent(PerStep),*HudDecimal(Step),*HudPoints(PerStep)));
            const FString Share=Tuning.Cards.MalletHandsShareBp==2500?FString(TEXT("四分之一")):HudPercent(Tuning.Cards.MalletHandsShareBp);
            Out.Lines.Add(FString::Printf(TEXT("不到每秒 %s 拳不会触发。和「%s」一起装，额外出拳的几率只有单装时的%s。"),
                *First,*Mallet,*Share));
            const int64 RateP2=Stats.AttackSpeedUncappedP2>0?Stats.AttackSpeedUncappedP2:Stats.AttackSpeedP2;
            if(RateP2>0&&Step>0.)
            {
                const double Rate=double(RateP2)/10000.;
                const int64 Steps=Rate>Threshold?FMath::FloorToInt64((Rate-Threshold)/Step+1e-9):0;
                const int64 Alone=Steps*PerStep,Paired=Term(Tuning.Cards.MalletHandsShareBp,Alone);
                const double Needed=Threshold+(Steps+1)*Step-Rate;
                Out.Lines.Add(FString::Printf(TEXT("当前每秒 %s 拳，还差 %s 次/秒就能升一档。"),
                    *FString::SanitizeFloat(Rate,0),*FString::SanitizeFloat(Needed,0)));
                const auto Chance=[](int64 Bp)
                {
                    if(Bp<10000){return HudPercent(Bp);}
                    const FString More=Bp%10000?FString::Printf(TEXT("，另有 %s 的几率再打一拳"),*HudPercent(Bp%10000)):FString();
                    return FString::Printf(TEXT("必定多打 %lld 拳%s"),Bp/10000,*More);
                };
                Out.Lines.Add(Stats.bHeavyMalletInstalled
                    ?FString::Printf(TEXT("当前和「%s」同装：%s。单装时：%s。"),*Mallet,*FoldBadge(Tuning.Cards.MalletHandsShareBp,Chance(Paired)),*Chance(Alone))
                    :FString::Printf(TEXT("当前%s%s。和「%s」同装时：%s。"),Alone<10000?TEXT("多打一拳的几率是 "):TEXT(""),*Chance(Alone),*Mallet,*Chance(Paired)));
            }
            break;
        }
        // The field-less ops: the runtime's own limits (ALDCombatDirector's constants, the reaction lock) in the hover's words.
        case ELDDemoEffectOp::DashContactReset:
            // OnDashContact: once per dash, one target once per DashTargetRefreshMs; only the D dash refunds its 劲.
            Out.Lines.Add(FString::Printf(TEXT("每次冲刺最多刷新一次 · 同一个目标 %s内只算一次 · 撞到玩家时冲刺(D)还返还付出的%s，技能冲刺只刷新冷却"),
                *HudSeconds(ALDCombatDirector::DashTargetRefreshMs),LDTerms::Momentum));
            break;
        case ELDDemoEffectOp::DashPhase:
            // D06: one basic per body per dash (Struck), no combo step.
            Out.Lines.Add(TEXT("每个敌人每次冲刺只打一次 · 这一下普攻不算连击，打不出第三拳"));
            break;
        case ELDDemoEffectOp::TakedownReset:
            // OnCardTakedown: an assist refreshes the skills that hit the victim, each once per AssistRefreshMs, and returns 劲.
            Out.Lines.Add(FString::Printf(TEXT("助攻：回 %s %s，只刷新打中过他的技能 · 同一个技能 %s内最多被助攻刷新一次"),
                *HudPoints(ALDCombatDirector::AssistMomentumP2),LDTerms::Momentum,*HudSeconds(ALDCombatDirector::AssistRefreshMs)));
            break;
        case ELDDemoEffectOp::DoubleStall:
            // Y12: bags, traps and zones also at the caster; one more live bag and ground per copy; a dash trail lasts x(1+copies).
            Out.Lines.Add(FString::Printf(TEXT("墙、雷和区域也在你身边再放一份 · 每份让这个技能同时存在的墙和地面各多 1 个 · 冲刺路径的元素地面持续 ×%lld"),
                1+N));
            break;
        case ELDDemoEffectOp::ZoneAttach:
            // FollowAttachedCreations: a body the release strikes claims first; a self zone sticks to its caster; a bag on another
            // body is no longer its owner's to kick; a dead rider leaves them where they are.
            Out.Lines.Add(TEXT("被这一招直接打中的人最先粘上 · 自身释放的区域直接粘在你身上 · 墙粘到别人身上后你就踢不动了 · 粘着的人倒下后留在原地"));
            break;
        case ELDDemoEffectOp::ReactionElement:
            if(Effect.bRelay)
            {
                Out.Lines.Add(TEXT("看敌人原来带着哪种元素，按顺序往后接：湿 → 冻 → 烫 → 馊 → 麻 → 湿"));
                Out.Lines.Add(TEXT("比如，敌人原本带着「湿」。你用电打出导电后，他身上就会挂上「冻」。"));
                Out.Lines.Add(TEXT("只给主目标追加元素。下一种挂不上就跳过，从第二张牌起，每张再随机挂一种。"));
                Out.Lines.Add(FString::Printf(TEXT("同一目标两次反应要隔 %s。这张牌补上的元素可以破例一次，你的下一招仍得等。"),
                    *HudSeconds(Tuning.ReactionLockMs)));
                Out.Lines.Add(TEXT("挂上「冻」不等于把人冻住。"));
                break;
            }
            // Y05: on the primary target, never the element just consumed, one per copy; its reaction skips the lock once per chain.
            Out.Lines.Add(FString::Printf(TEXT("随机元素挂在主目标身上，不会是刚被反应掉的那种 · 每多一份多挂一个 · 这一挂引起的反应不受 %s 反应间隔限制（每串连锁一次）"),
                *HudSeconds(Tuning.ReactionLockMs)));
            break;
        case ELDDemoEffectOp::ElementKeep:
            // LDCombatElementsDirector: the reaction still fires; what this skill applied (its own burn layers) stays.
            Out.Lines.Add(FString::Printf(TEXT("反应照常触发，这个技能挂上的元素留在目标身上（灼烧只留它挂的层）· 反应后 %s内同一目标不再反应"),
                *HudSeconds(Tuning.ReactionLockMs)));
            break;
        default:
        {
            // Any other op: its authored numbers under readable names, so no number stays hidden.
            TArray<FString> Fields;
            if(Effect.BaseP2>0){Fields.Add(FString::Printf(TEXT("数值 %s"),*HudPoints(Effect.BaseP2)));}
            if(Effect.ADRatioBp>0){Fields.Add(FString::Printf(TEXT("%s %s (%s)"),*HudPercent(Effect.ADRatioBp),LDTerms::AttackDamage,*Whole(Stats.ADP2)));}
            if(Effect.APRatioBp>0){Fields.Add(PowerShare(Effect.APRatioBp));}
            if(Effect.RatioBp>0){Fields.Add(FString::Printf(TEXT("比例 %s"),*HudPercent(Effect.RatioBp)));}
            if(Effect.SecondaryRatioBp>0){Fields.Add(FString::Printf(TEXT("比例二 %s"),*HudPercent(Effect.SecondaryRatioBp)));}
            if(Effect.MultiplierBp>0){Fields.Add(FString::Printf(TEXT("倍率 ×%s"),*Times(Effect.MultiplierBp)));}
            if(Effect.DurationMs>0){Fields.Add(FString::Printf(TEXT("持续 %s"),*HudSeconds(Effect.DurationMs)));}
            if(Effect.DelayMs>0){Fields.Add(FString::Printf(TEXT("延迟 %s"),*HudSeconds(Effect.DelayMs)));}
            if(Effect.IntervalMs>0){Fields.Add(FString::Printf(TEXT("间隔 %s"),*HudSeconds(Effect.IntervalMs)));}
            if(Effect.AmountMs>0){Fields.Add(FString::Printf(TEXT("时间 %s"),*HudSeconds(Effect.AmountMs)));}
            if(Effect.DistanceCm.Numerator>0){Fields.Add(FString::Printf(TEXT("距离 %s"),*Meters(Effect.DistanceCm,1)));}
            if(Effect.RadiusCm.Numerator>0){Fields.Add(FString::Printf(TEXT("半径 %s"),*Meters(Effect.RadiusCm,1)));}
            if(Effect.Count>0){Fields.Add(FString::Printf(TEXT("次数 %d"),Effect.Count));}
            if(Effect.LimitP2>0){Fields.Add(FString::Printf(TEXT("上限 %s"),*HudPoints(Effect.LimitP2)));}
            if(!Fields.IsEmpty()){Out.Lines.Add(FString::Join(Fields,TEXT(" · ")));}
            break;
        }
        }
    }
    // The build card's costs: the flat ones its skill pays per copy, then what each release costs its caster (stacked as the
    // craft merge stacks them: health shares add, the slow and vulnerability keep the strongest share and add durations).
    for(const FLDDemoEffectDefinition& Cost:Definition->Effects)
    {
        if(Cost.GetOp()!=ELDDemoEffectOp::CraftCost){continue;}
        if(Cost.BaseP2>0){Out.FlatCosts.Add(FString::Printf(TEXT("%s耗 +%s"),LDTerms::Momentum,*HudPoints(N*Cost.BaseP2)));}
        if(Cost.AmountMs>0){Out.FlatCosts.Add(FString::Printf(TEXT("%s +%s"),LDTerms::WorkshopCooldown,*HudSeconds(N*Cost.AmountMs)));}
        if(Cost.DelayMs>0){Out.FlatCosts.Add(FString::Printf(TEXT("前摇 +%s"),*HudSeconds(N*Cost.DelayMs)));}
        if(Cost.RatioBp>0)
        {
            if(!bExpand&&Stats.MaxHPP2>0)
            {
                Out.bFolded=true;
                Out.Costs.Add(FString::Printf(TEXT("每次释放付出生命 %s；生命不够放不出来"),*Whole(Term(N*Cost.RatioBp,Stats.MaxHPP2))));
            }
            else if(!bExpand){Out.Costs.Add(FString::Printf(TEXT("每次释放付出最大生命的 %s；生命不够放不出来"),*HudPercent(N*Cost.RatioBp)));}
            else{Out.Costs.Add(Stats.MaxHPP2>0
                ?FString::Printf(TEXT("每次释放付出生命 %s = %s × 最大生命 (%s)；生命不够放不出来"),*Whole(Term(N*Cost.RatioBp,Stats.MaxHPP2)),
                    *HudPercent(N*Cost.RatioBp),*Whole(Stats.MaxHPP2))
                :FString::Printf(TEXT("每次释放付出生命 = %s × 最大生命；生命不够放不出来"),*HudPercent(N*Cost.RatioBp)));}
        }
        if(Cost.SecondaryRatioBp>0)
        {
            Out.Costs.Add(FString::Printf(TEXT("释放后自身%s -%s，持续 %s"),LDTerms::MoveSpeed,*HudPercent(Cost.SecondaryRatioBp),
                *HudSeconds(N*Cost.SecondaryDurationMs)));
        }
        if(Cost.MultiplierBp>0)
        {
            Out.Costs.Add(FString::Printf(TEXT("释放后 %s内，自身受到别人的伤害 +%s"),*HudSeconds(N*Cost.ExtraDurationMs),*HudPercent(Cost.MultiplierBp)));
        }
    }
    // A release's refunds go through its cast ledger (GrantCastRefund): together they stop at the momentum it cost, and a free
    // auto recast or the innate dash refunds none (RefundCapP2).
    if(Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Row)
    {
        const ELDDemoEffectOp Op=Row.GetOp();
        return Op==ELDDemoEffectOp::MomentumGain||Op==ELDDemoEffectOp::MomentumSteal||Op==ELDDemoEffectOp::SkillHitMomentum
            ||Op==ELDDemoEffectOp::HasteMomentum||Op==ELDDemoEffectOp::ReactionMomentum
            ||(Op==ELDDemoEffectOp::StatScale&&ELDSkillScaleTerm(Row.ScaleTerm)==ELDSkillScaleTerm::Momentum);
    }))
    {
        Out.Lines.Add(FString::Printf(TEXT("一次释放回的%s合计不超过这次的耗%s；自动再放的那次不回%s"),LDTerms::Momentum,LDTerms::Momentum,LDTerms::Momentum));
    }
    // The host-hit triggers run on a native direct hit only (IsNativeDirectHit): riders, derived and added hits, reflections
    // and damage over time never trigger them, so no card triggers itself again.
    if(Definition->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Row)
    {
        const ELDDemoEffectOp Op=Row.GetOp();
        return Op==ELDDemoEffectOp::SetupMark||Op==ELDDemoEffectOp::SkillHitMomentum||Op==ELDDemoEffectOp::SkillGrowth
            ||Op==ELDDemoEffectOp::ShieldDamage||Op==ELDDemoEffectOp::ShieldSpend||Op==ELDDemoEffectOp::OverhealShield
            ||Op==ELDDemoEffectOp::HitHasteOther||Op==ELDDemoEffectOp::HasteMomentum||Op==ELDDemoEffectOp::FuelTheFire;
    }))
    {
        Out.Lines.Add(TEXT("只有技能本身的命中才触发：牌追加的打击、反弹和持续伤害都不算"));
    }
    // CARDS.SkillScale* (a build card: its skill's damage) and CARDS.BasicScale* (a body card: one more hit per landed basic).
    // An element build card on the body gets its body line from the build page (CardScaleLine with bBasic).
    if((Definition->Form==ELDCardForm::Build||Definition->Form==ELDCardForm::Body)&&!NonAttack)
    {
        const bool bOnBody=Definition->Form!=ELDCardForm::Build;
        const FString Scale=CardScaleLine(Tuning,*Definition,Stats,bOnBody,true);
        FString Head,Total;
        Scale.Split(TEXT(" = "),&Head,nullptr);
        Head.Split(TEXT(" "),nullptr,&Total);
        if(!Scale.IsEmpty()){Eq(CardScaleLine(Tuning,*Definition,Stats,bOnBody,false),Scale,Total);}
    }
    if(bDamageOff){Out.Lines.Add(TEXT("非攻击技能上：这张牌的伤害不生效"));}
    if(Copies>1)
    {
        // Phase 2E 同名双卡: further copies add CARDS.DuplicateCopyShare of their numbers (a recipe's own copies stay whole).
        // P1-E: the share wears the amber 折算 badge with the copies' total.
        Out.Stack=FString::Printf(TEXT("叠加 ×%d · 第2张起%s"),Copies,*CopyFoldBadge(Copies,0,Content->Parameters.Cards.DuplicateCopyShareBp));
    }
    if(Stats.bShowScalingFormula)
    {
        // A blueprint knows the level but not the final attributes: keep the coefficients, drop every evaluated total
        // ("伤害 120 = …" reads "伤害 = …") and every current stat value ("攻击力 (0)").
        const FRegexPattern Total(TEXT("^(\\S+) [0-9.]+ = ")),Current(TEXT(" \\([0-9.]+\\)"));
        const auto Coefficients=[&Total,&Current](FString Line)
        {
            FRegexMatcher Head(Total,Line);
            if(Head.FindNext()){Line=Line.Left(Head.GetCaptureGroupEnding(1))+TEXT(" = ")+Line.Mid(Head.GetMatchEnding());}
            for(;;)
            {
                FRegexMatcher Value(Current,Line);
                if(!Value.FindNext()){break;}
                Line=Line.Left(Value.GetMatchBeginning())+Line.Mid(Value.GetMatchEnding());
            }
            return Line;
        };
        for(FString& Line:Out.Lines){Line=Coefficients(MoveTemp(Line));}
        for(FString& Line:Out.Costs){Line=Coefficients(MoveTemp(Line));}
        Out.Lines.RemoveAll([](const FString& Line){return Line.StartsWith(TEXT("当前"));});
        Out.Totals.Reset();
    }
    Out.Totals.SetNum(Out.Lines.Num());
    return Out;
}
FString LDHUD::CardNeeds(const FLDDemoContentDefinitions* Content,FName Card)
{
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card);
    return Definition&&Definition->Form==ELDCardForm::Build?HudClauseNames(Definition->RequiresMask):FString();
}
LDHUD::FCardQuickTags LDHUD::CardQuickTags(const FLDDemoContentDefinitions* Content,FName Card)
{
    FCardQuickTags Out;
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card);
    if(!Definition){return Out;}
    const bool bBuild=Definition->Form==ELDCardForm::Build;
    Out.PlaceBadge=bBuild?TEXT("技能"):Definition->Form==ELDCardForm::Dash?TEXT("冲刺"):TEXT("本体");
    const FLDDemoStatDefinition* Stat=Content->Stats.FindByPredicate([Definition](const FLDDemoStatDefinition& Each){return Each.GetNativeId()==Definition->GetStat();});
    if(Stat){Out.PlaceBadge+=TEXT(" · ")+ContentName(Content,Stat->Id)+TEXT("+1");}
    // What raises it: every owner attribute a row reads, in the rows' order (a row that reads the target's does not count).
    TArray<FString> Reads;
    const auto Read=[&Reads](bool bReads,const FString& Name){if(bReads){Reads.AddUnique(Name);}};
    for(const FLDDemoEffectDefinition& Effect:Definition->Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        switch(Op)
        {
        case ELDDemoEffectOp::CraftCost: case ELDDemoEffectOp::HpCost: case ELDDemoEffectOp::HpDamage: case ELDDemoEffectOp::ChaseSteal: continue;
        case ELDDemoEffectOp::RapidFire: Read(true,FString(LDTerms::AttackSpeed)+TEXT("+发数"));continue;
        case ELDDemoEffectOp::HeavyMallet: case ELDDemoEffectOp::OvercapExtraHit: Read(true,LDTerms::AttackSpeed);continue;
        case ELDDemoEffectOp::SpellbladeEcho: case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Rot: Read(true,LDTerms::AbilityPower);continue;
        case ELDDemoEffectOp::TonnageCrush: case ELDDemoEffectOp::HulkingPresence: Read(true,LDTerms::MaxHealth());continue;
        case ELDDemoEffectOp::ArmorToHp: case ELDDemoEffectOp::IronHedgehog: Read(true,LDTerms::Resist);continue;
        case ELDDemoEffectOp::QuickWit: Read(true,LDTerms::Haste);continue;
        case ELDDemoEffectOp::ShieldDamage: case ELDDemoEffectOp::ShieldSpend: Read(true,LDTerms::Shield);continue;
        case ELDDemoEffectOp::StatScale:
            switch(ELDSkillScaleStat(Effect.ScaleStat))
            {
            case ELDSkillScaleStat::MaxHP: Read(true,LDTerms::MaxHealth());break;
            case ELDSkillScaleStat::Resist: Read(true,LDTerms::Resist);break;
            case ELDSkillScaleStat::MoveSpeed: Read(true,LDTerms::MoveSpeed);break;
            case ELDSkillScaleStat::AD: Read(true,LDTerms::AttackDamage);break;
            case ELDSkillScaleStat::AP: Read(true,LDTerms::AbilityPower);break;
            case ELDSkillScaleStat::CritChance: Read(true,LDTerms::CritChance());break;
            case ELDSkillScaleStat::CooldownHaste: Read(true,LDTerms::Haste);break;
            case ELDSkillScaleStat::AttackSpeed: Read(true,LDTerms::AttackSpeed);break;
            default: break;
            }
            continue;
        default: break;
        }
        // A damage row never reads ArmorRatioBp (LDTactical::EvaluateDamage).
        const bool bDamage=Op==ELDDemoEffectOp::Damage||Op==ELDDemoEffectOp::ZoneDamage;
        Read(Effect.ADRatioBp>0,LDTerms::AttackDamage);
        Read(Effect.APRatioBp>0,LDTerms::AbilityPower);
        Read(Effect.MaxHPRatioBp>0,LDTerms::MaxHealth());
        Read(Effect.ResistRatioBp>0||(!bDamage&&Effect.ArmorRatioBp>0),LDTerms::Resist);
    }
    for(int32 Index=0;Index<FMath::Min(Reads.Num(),2);++Index){Out.ScaleTags.Add(TEXT("↑")+Reads[Index]);}
    // What it costs (product decision 2026-12: no card is limited to one copy or barred beside another).
    for(const FLDDemoEffectDefinition& Cost:Definition->Effects)
    {
        if(Cost.GetOp()==ELDDemoEffectOp::HpCost){Out.CostTags.Add(TEXT("生命代付"));}
        if(Cost.GetOp()!=ELDDemoEffectOp::CraftCost){continue;}
        if(Cost.BaseP2>0){Out.CostTags.Add(FString(LDTerms::Momentum)+TEXT("+")+HudPoints(Cost.BaseP2));}
        if(Cost.AmountMs>0){Out.CostTags.Add(FString(LDTerms::WorkshopCooldown)+TEXT("+")+HudSeconds(Cost.AmountMs).Replace(TEXT(" "),TEXT("")));}
        if(Cost.DelayMs>0){Out.CostTags.Add(TEXT("前摇+")+HudSeconds(Cost.DelayMs).Replace(TEXT(" "),TEXT("")));}
        if(Cost.RatioBp>0){Out.CostTags.Add(TEXT("耗血")+HudPercent(Cost.RatioBp));}
        if(Cost.SecondaryRatioBp>0){Out.CostTags.Add(TEXT("自身减速"));}
        if(Cost.MultiplierBp>0){Out.CostTags.Add(TEXT("自身易伤"));}
    }
    return Out;
}
TArray<FString> LDHUD::CardSynergyLines(const FLDDemoContentDefinitions& Content,FName CardId,const FLDProgressionView& Progression)
{
    TArray<FString> Out;
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(&Content,CardId);
    if(!Definition){return Out;}
    const FName Id(*Definition->Id);
    const auto Owned=[&Progression](FName Card)
    {
        int32 Count=0;
        for(const FLDCardInstanceView& Each:Progression.Cards){Count+=Each.DefinitionId==Card?1:0;}
        return Count;
    };
    // The recipes it belongs to, the one fewest cards away first (the hovered card counts as held).
    struct FUse{const FLDDemoRecipeDefinition* Recipe=nullptr;int32 Missing=0;};
    TArray<FUse> Uses;
    for(const FLDDemoRecipeDefinition& Recipe:Content.Recipes)
    {
        if(!Recipe.Cards.ContainsByPredicate([Id](const FLDDemoRecipeCard& Row){return Row.Card==Id;})){continue;}
        FUse& Use=Uses.AddDefaulted_GetRef();Use.Recipe=&Recipe;
        for(const FLDDemoRecipeCard& Row:Recipe.Cards){Use.Missing+=FMath::Max(0,Row.Copies-Owned(Row.Card)-(Row.Card==Id?1:0));}
    }
    Uses.StableSort([](const FUse& A,const FUse& B){return A.Missing<B.Missing;});
    for(int32 Index=0;Index<FMath::Min(Uses.Num(),2);++Index)
    {
        const FLDDemoRecipeDefinition& Recipe=*Uses[Index].Recipe;
        TArray<FString> Names;
        for(const FLDDemoRecipeCard& Row:Recipe.Cards)
        {
            FString Name=ContentName(&Content,Row.Card.ToString());
            if(Row.Element!=ELDDemoElement::None){Name+=TEXT("·")+ElementName(Row.Element);}
            if(Row.Copies>1){Name+=FString::Printf(TEXT(" ×%d"),Row.Copies);}
            if(Row.Card!=Id&&Owned(Row.Card)>=Row.Copies){Name+=TEXT("（已有）");}
            Names.Add(MoveTemp(Name));
        }
        Out.Add(TEXT("配方：")+FString::Join(Names,TEXT(" + "))+TEXT(" =【")+ContentName(&Content,Recipe.Id)+TEXT("】")
            +(Recipe.bBody||Recipe.bAnyDelivery?FString():TEXT("（限")+DeliveryName(Recipe.Delivery)+TEXT("）")));
    }
    // One line of partners: the cards that give what it requires, else the shields or the pieces it feeds on.
    const auto Bit=[](ELDSkillClause Clause){return uint32(1u<<uint8(Clause));};
    const uint32 Own=LDSkillCraft::Clauses(ELDDemoTargetMode::Self,Definition->Effects);
    const auto Has=[Definition](std::initializer_list<ELDDemoEffectOp> Ops)
    {
        return Definition->Effects.ContainsByPredicate([&Ops](const FLDDemoEffectDefinition& Effect)
        {for(const ELDDemoEffectOp Op:Ops){if(Effect.GetOp()==Op){return true;}}return false;});
    };
    // Every skill deals damage, so a card that only needs that has no partner to name.
    uint32 Wanted=uint32(Definition->RequiresMask)&~Bit(ELDSkillClause::Damage)&~Own;
    FString Head,Tail;
    if(Wanted!=0){Head=TEXT("需要前置：");Tail=TEXT("（提供")+HudClauseNames(Wanted)+TEXT("）");}
    else if(Has({ELDDemoEffectOp::ShieldDamage,ELDDemoEffectOp::ShieldSpend,ELDDemoEffectOp::ShieldStore})){Wanted=Bit(ELDSkillClause::Shield);Head=TEXT("护盾拍档：");}
    else if(Has({ELDDemoEffectOp::Demolish,ELDDemoEffectOp::GroundRelocate,ELDDemoEffectOp::ZoneAttach,ELDDemoEffectOp::CreationBurst}))
    {Wanted=Bit(ELDSkillClause::Creation);Head=TEXT("摆件拍档：");}
    if(Wanted!=0)
    {
        TArray<FString> Held,Others;
        for(const FLDDemoCardDefinition& Other:Content.Cards)
        {
            if(Other.Id==Definition->Id||Other.Form!=ELDCardForm::Build
                ||(uint32(LDSkillCraft::Clauses(ELDDemoTargetMode::Self,Other.Effects))&Wanted)==0){continue;}
            const FString Name=ContentName(&Content,Other.Id);
            if(Owned(FName(*Other.Id))>0){Held.Add(Name+TEXT("（已有）"));}
            else{Others.Add(Name);}
        }
        Held.Append(Others);
        if(Held.Num()>3){Held.SetNum(3);}
        if(!Held.IsEmpty()){Out.Add(Head+FString::Join(Held,TEXT(" / "))+Tail);}
    }
    return Out;
}
TArray<LDHUD::FCardRun> LDHUD::CardRuns(const FString& Text)
{
    struct FEntry{FString Word;ECardInk Ink;bool bKeyword;};
    // The longest word wins where two start at one place (冰面 over 冰, 眩晕 over 晕).
    static const TArray<FEntry> Entries=[]
    {
        struct FWords{ECardInk Ink;TArray<const TCHAR*> Words;};
        const FWords Table[]={
            {ECardInk::Fire,{TEXT("灼烧"),TEXT("火场"),TEXT("烫")}},
            {ECardInk::Water,{TEXT("弄湿"),TEXT("水洼"),TEXT("湿")}},
            {ECardInk::Shock,{TEXT("带电"),TEXT("电场"),TEXT("麻")}},
            {ECardInk::Chill,{TEXT("寒冷"),TEXT("冰面"),TEXT("冰"),TEXT("冻")}},
            {ECardInk::Rot,{TEXT("馊"),TEXT("毒雾")}},
            {ECardInk::Damage,{TEXT("伤害"),TEXT("暴击"),TEXT("流血"),TEXT("削抗性"),TEXT("破防"),TEXT("炸开"),TEXT("疼"),TEXT("结清")}},
            {ECardInk::Control,{TEXT("减速"),TEXT("眩晕"),TEXT("定身"),TEXT("沉默"),TEXT("缴械"),TEXT("嘲讽"),TEXT("击退"),TEXT("控制"),
                TEXT("打飞"),TEXT("撞飞"),TEXT("击飞"),TEXT("拉过来"),TEXT("吸向"),TEXT("绊住"),TEXT("换位置"),TEXT("拴在一起"),
                TEXT("控住"),TEXT("倒地"),TEXT("晕"),TEXT("推")}},
            {ECardInk::Guard,{TEXT("护盾"),TEXT("回血"),TEXT("吸血"),TEXT("治疗"),TEXT("增益"),TEXT("清掉"),TEXT("免掉"),TEXT("难被推动"),
                TEXT("难推动"),TEXT("推不动"),TEXT("甩掉锁定")}},
            {ECardInk::Move,{TEXT("冲刺"),TEXT("穿过"),TEXT("冲一段"),TEXT("弹开"),TEXT("闪开"),TEXT("闪到"),TEXT("跳到"),TEXT("跳向"),
                TEXT("滑一段"),TEXT("飞回来"),TEXT("反弹"),TEXT("弹回去"),TEXT("飞")}},
            {ECardInk::Element,{TEXT("随机元素"),TEXT("元素"),TEXT("反应")}},
            {ECardInk::Stat,{TEXT("生命上限"),TEXT("生命"),TEXT("抗性"),TEXT("攻击力"),TEXT("攻速"),TEXT("移速"),TEXT("暴击率"),
                TEXT("技能强度"),TEXT("技能急速"),TEXT("体型"),TEXT("劲"),TEXT("回劲"),TEXT("偷劲"),TEXT("冷却"),TEXT("血"),
                TEXT("范围"),TEXT("距离"),TEXT("更远"),TEXT("更快"),TEXT("更大"),TEXT("更慢"),TEXT("更重"),TEXT("更硬"),TEXT("更长"),
                TEXT("更短"),TEXT("更贵"),TEXT("更久"),TEXT("更强"),TEXT("变强"),TEXT("越强"),TEXT("刷新"),TEXT("再放一次"),TEXT("两段"),
                TEXT("翻倍"),TEXT("一个变三个"),TEXT("横扫"),TEXT("所有人"),TEXT("放出")}},
            {ECardInk::Thing,{TEXT("飞行物"),TEXT("陷阱"),TEXT("摆件"),TEXT("区域"),TEXT("墙"),TEXT("雷"),TEXT("挡板"),
                TEXT("封条")}},
        };
        TArray<FEntry> Out;
        for(const FWords& Row:Table){for(const TCHAR* Word:Row.Words){Out.Add({Word,Row.Ink,false});}}
        for(const LDTerms::FCardKeyword& Keyword:LDTerms::CardKeywords)
        {
            if(FEntry* Known=Out.FindByPredicate([&Keyword](const FEntry& Each){return Each.Word==Keyword.Name;})){Known->bKeyword=true;}
            else{Out.Add({Keyword.Name,ECardInk::Plain,true});}
        }
        Out.StableSort([](const FEntry& A,const FEntry& B){return A.Word.Len()>B.Word.Len();});
        return Out;
    }();
    TArray<FCardRun> Out;
    for(int32 At=0;At<Text.Len();)
    {
        const FEntry* Hit=Entries.FindByPredicate([&Text,At](const FEntry& Each)
        {
            return At+Each.Word.Len()<=Text.Len()&&FCString::Strncmp(*Text+At,*Each.Word,Each.Word.Len())==0;
        });
        if(Hit)
        {
            FCardRun& Run=Out.AddDefaulted_GetRef();
            Run.Text=Hit->Word;Run.Ink=Hit->Ink;Run.bTerm=true;Run.bKeyword=Hit->bKeyword;
            At+=Hit->Word.Len();
            continue;
        }
        if(Out.IsEmpty()||Out.Last().bTerm){Out.AddDefaulted();}
        Out.Last().Text.AppendChar(Text[At]);
        ++At;
    }
    return Out;
}
TArray<LDHUD::FCardRun> LDHUD::FormulaRuns(const FString& Text)
{
    struct FStatWord{const TCHAR* Word;ECardInk Ink;};
    // The longer name wins where two start at one place (额外生命上限 over 生命上限).
    static const FStatWord StatWords[]={
        {TEXT("额外生命上限"),ECardInk::Health},{TEXT("生命上限"),ECardInk::Health},{TEXT("最大生命"),ECardInk::Health},
        {TEXT("当前生命"),ECardInk::Health},{LDTerms::AbilityPower,ECardInk::AbilityPower},{LDTerms::Haste,ECardInk::Haste},
        {LDTerms::AttackDamage,ECardInk::AttackDamage},{TEXT("暴击率"),ECardInk::Crit},{LDTerms::Resist,ECardInk::Resist},
        {LDTerms::AttackSpeed,ECardInk::AttackSpeed},{LDTerms::MoveSpeed,ECardInk::MoveSpeed}};
    const auto IsFigure=[](TCHAR C){return (C>=TEXT('0')&&C<=TEXT('9'))||C==TEXT('.');};
    TArray<FCardRun> Runs;
    for(int32 At=0;At<Text.Len();)
    {
        // P1-E: a 折算 badge (FoldBadge) is one amber run, its value included.
        if(Text.Mid(At,3)==TEXT("【折算"))
        {
            const int32 Close=Text.Find(TEXT("】"),ESearchCase::CaseSensitive,ESearchDir::FromStart,At);
            if(Close!=INDEX_NONE)
            {
                FCardRun& Badge=Runs.AddDefaulted_GetRef();
                Badge.Text=Text.Mid(At,Close+1-At);Badge.Ink=ECardInk::Fold;Badge.bTerm=true;
                At=Close+1;
                continue;
            }
        }
        const FStatWord* Hit=nullptr;
        int32 HitLen=0;
        for(const FStatWord& Each:StatWords)
        {
            const int32 WordLen=FCString::Strlen(Each.Word);
            if(At+WordLen<=Text.Len()&&FCString::Strncmp(*Text+At,Each.Word,WordLen)==0){Hit=&Each;HitLen=WordLen;break;}
        }
        if(!Hit)
        {
            if(Runs.IsEmpty()||Runs.Last().bTerm){Runs.AddDefaulted();}
            Runs.Last().Text.AppendChar(Text[At]);
            ++At;
            continue;
        }
        // Back: the share in front of the name ("35% ", "4% × ").
        int32 Start=At;
        {
            int32 Back=At;
            if(Back>0&&Text[Back-1]==TEXT(' ')){--Back;}
            if(Back>0&&Text[Back-1]==TEXT('×')){--Back;if(Back>0&&Text[Back-1]==TEXT(' ')){--Back;}}
            if(Back>0&&Text[Back-1]==TEXT('%'))
            {
                int32 Figure=Back-1;
                while(Figure>0&&IsFigure(Text[Figure-1])){--Figure;}
                if(Figure<Back-1){Start=Figure;}
            }
        }
        // Forward: its current value and a factor behind it (" (120)", " × 0.15").
        int32 End=At+HitLen;
        for(bool bMore=true;bMore;)
        {
            bMore=false;
            if(Text.Mid(End,2)==TEXT(" ("))
            {
                const int32 Close=Text.Find(TEXT(")"),ESearchCase::CaseSensitive,ESearchDir::FromStart,End);
                if(Close!=INDEX_NONE&&Close-End<=16){End=Close+1;bMore=true;}
            }
            else if(Text.Mid(End,3)==TEXT(" × ")&&End+3<Text.Len()&&IsFigure(Text[End+3]))
            {
                End+=3;
                while(End<Text.Len()&&IsFigure(Text[End])){++End;}
                bMore=true;
            }
        }
        // The share comes back out of the plain run in front.
        const int32 Taken=At-Start;
        if(Taken>0)
        {
            if(!Runs.IsEmpty()&&!Runs.Last().bTerm&&Runs.Last().Text.Len()>=Taken)
            {
                Runs.Last().Text.LeftChopInline(Taken);
                if(Runs.Last().Text.IsEmpty()){Runs.RemoveAt(Runs.Num()-1);}
            }
            else{Start=At;}
        }
        FCardRun& Run=Runs.AddDefaulted_GetRef();
        Run.Text=Text.Mid(Start,End-Start);Run.Ink=Hit->Ink;Run.bTerm=true;
        At=End;
    }
    return Runs;
}
const TCHAR* LDHUD::FormulaInkTag(ECardInk Ink)
{
    switch(Ink)
    {
    case ECardInk::AttackDamage: return TEXT("ad");
    case ECardInk::AbilityPower: return TEXT("ap");
    case ECardInk::Health: return TEXT("hp");
    case ECardInk::Resist: return TEXT("mr");
    case ECardInk::AttackSpeed: return TEXT("as");
    case ECardInk::MoveSpeed: return TEXT("ms");
    case ECardInk::Haste: return TEXT("ha");
    case ECardInk::Crit: return TEXT("cr");
    case ECardInk::Fold: return TEXT("fold");
    default: return nullptr;
    }
}
FString LDHUD::FoldBadge(int64 ShareBp,const FString& FinalText)
{
    const FString Share=HudPercent(FMath::Clamp<int64>(ShareBp,0,10000));
    return FinalText.IsEmpty()?FString::Printf(TEXT("【折算 ×%s】"),*Share):FString::Printf(TEXT("【折算 ×%s → %s】"),*Share,*FinalText);
}
FString LDHUD::CopyFoldBadge(int32 Copies,int32 RecipeCopies,int64 DuplicateShareBp)
{
    const int32 Whole=FMath::Clamp(RecipeCopies,1,FMath::Max(Copies,1));
    const int32 Folded=Copies-Whole;
    if(Folded<=0){return FString();}
    const int64 ShareBp=FMath::Clamp<int64>(DuplicateShareBp,1,10000);
    const int64 TotalBp=int64(Whole)*10000+int64(Folded)*ShareBp;
    return FoldBadge(ShareBp,FString::Printf(TEXT("合计 ×%s"),*HudDecimal(double(TotalBp)/10000.)));
}
FString LDHUD::FormulaMarkup(const FString& Text,const TCHAR* PlainTag)
{
    FString Out;
    for(const FCardRun& Run:FormulaRuns(Text))
    {
        const FString Escaped=Run.Text.Replace(TEXT("&"),TEXT("&amp;")).Replace(TEXT("<"),TEXT("&lt;")).Replace(TEXT(">"),TEXT("&gt;"));
        const TCHAR* Tag=Run.bTerm?FormulaInkTag(Run.Ink):PlainTag;
        Out+=Tag?FString::Printf(TEXT("<%s>%s</>"),Tag,*Escaped):Escaped;
    }
    return Out;
}
const TCHAR* LDHUD::FormulaKindTag(EFormulaKind Kind)
{
    switch(Kind)
    {
    case EFormulaKind::Head: return TEXT("head");
    case EFormulaKind::Card: return TEXT("card");
    case EFormulaKind::Release: return TEXT("rel");
    case EFormulaKind::Temporary: return TEXT("tmp");
    case EFormulaKind::Cost: return TEXT("cost");
    default: return nullptr;
    }
}
TArray<FString> LDHUD::WrapFormulaLine(const FString& Line,float MaxWidth,TFunctionRef<float(const FString&)> Measure)
{
    TArray<FString> Out;
    if(MaxWidth<=0.f||Measure(Line)<=MaxWidth){Out.Add(Line);return Out;}
    // Characters inside an attribute run are never a break.
    TArray<bool> InTerm;InTerm.Init(false,Line.Len()+1);
    {
        int32 At=0;
        for(const FCardRun& Run:FormulaRuns(Line))
        {
            if(Run.bTerm){for(int32 Index=At+1;Index<At+Run.Text.Len();++Index){InTerm[Index]=true;}}
            At+=Run.Text.Len();
        }
    }
    // Break points: the index the next piece starts at (a separator's space is dropped, a comma stays on its line).
    TArray<int32> Breaks,TermBreaks;
    for(int32 Index=1;Index+2<Line.Len();++Index)
    {
        // Inside a term only its own " × " factor, and only when the term cannot fit whole: the stat keeps its "(5099)".
        if(InTerm[Index]&&Line[Index]==TEXT(' ')&&Line[Index+1]==TCHAR(0x00D7)&&Line[Index+2]==TEXT(' ')){TermBreaks.Add(Index);}
        // A line's own leading sign ("  + 15% ...") is not a break: nothing stands before it.
        if(InTerm[Index]||Line[Index]!=TEXT(' ')||Line[Index+2]!=TEXT(' ')||Line.Left(Index).TrimStart().IsEmpty()){continue;}
        const TCHAR Mark=Line[Index+1];
        if(Mark==TEXT('+')||Mark==TEXT('=')||Mark==TCHAR(0x00D7)||Mark==TCHAR(0x00B7)||Mark==TCHAR(0x2192)){Breaks.Add(Index);}
    }
    for(int32 Index=0;Index+1<Line.Len();++Index)
    {
        if(!InTerm[Index]&&(Line[Index]==TCHAR(0xFF0C)||Line[Index]==TCHAR(0xFF1B))){Breaks.Add(Index+1);}
        // In front of a full-width bracket that opens a group ("范围 +（生命上限 (5099) × 0.0002）").
        if(Index>0&&!InTerm[Index]&&Line[Index]==TCHAR(0xFF08)&&Line[Index-1]!=TEXT(' ')){Breaks.Add(Index);}
    }
    Breaks.Sort();
    // Phase 4 A3: where no term break brings a piece inside the width (a CJK sentence with few " · " parts), the last resort is
    // a soft break: after a full-width colon or 、 first, then between two CJK characters, then at a plain space; never
    // inside an attribute run, never in front of closing punctuation or a unit sign, never after an opening one or an operator.
    const auto IsWide=[](TCHAR C){return (C>=0x2E80&&C<=0x9FFF)||(C>=0xF900&&C<=0xFAFF)||(C>=0xFF00&&C<=0xFF60);};
    const auto NoStart=[](TCHAR C){return FCString::Strchr(TEXT("，。、；：！？）》」』】%·)]"),C)!=nullptr;};
    const auto SoftTier=[&Line,&InTerm,&IsWide,&NoStart](int32 Index)->int32
    {
        if(Index<=0||Index>=Line.Len()||InTerm[Index]){return INDEX_NONE;}
        const TCHAR Before=Line[Index-1],After=Line[Index];
        if(After==TEXT(' ')||NoStart(After)||FCString::Strchr(TEXT("（《「『【([+-×=→"),Before)){return INDEX_NONE;}
        if(Before==TCHAR(0xFF1A)||Before==TCHAR(0x3001)){return 0;}
        // Never strand one character in front of its punctuation ("…目标 / 时：").
        if(IsWide(Before)&&IsWide(After)&&!(Index+1<Line.Len()&&NoStart(Line[Index+1]))){return 1;}
        return Before==TEXT(' ')?2:INDEX_NONE;
    };
    int32 Indent=0;
    while(Indent<Line.Len()&&Line[Indent]==TEXT(' ')){++Indent;}
    const FString Lead=FString::ChrN(Indent+2,TEXT(' '));
    int32 Start=0;
    FString Prefix;
    while(Start<Line.Len())
    {
        // The furthest break whose piece still fits; without one, the nearest break (the piece overflows on its own).
        int32 Cut=INDEX_NONE;
        for(const int32 Break:Breaks)
        {
            if(Break<=Start){continue;}
            const FString Piece=Prefix+Line.Mid(Start,Break-Start).TrimEnd();
            if(Measure(Piece)<=MaxWidth||Cut==INDEX_NONE){Cut=Break;}
            if(Measure(Piece)>MaxWidth){break;}
        }
        if(Cut!=INDEX_NONE&&Measure(Line.Mid(Start,Cut-Start).TrimEnd())>MaxWidth)
        {
            for(const int32 Break:TermBreaks)
            {
                if(Break>Start&&Break<Cut&&Measure(Prefix+Line.Mid(Start,Break-Start).TrimEnd())<=MaxWidth){Cut=Break;}
            }
        }
        const bool bRestFits=Measure(Prefix+Line.Mid(Start))<=MaxWidth;
        if(!bRestFits&&(Cut==INDEX_NONE||Measure(Prefix+Line.Mid(Start,Cut-Start).TrimEnd())>MaxWidth))
        {
            // The furthest soft break of the best tier whose piece fits, before the term break (or the line's end).
            const int32 End=Cut==INDEX_NONE?Line.Len():Cut;
            int32 Soft[3]={INDEX_NONE,INDEX_NONE,INDEX_NONE};
            for(int32 Index=Start+1;Index<End;++Index)
            {
                const int32 Tier=SoftTier(Index);
                if(Tier==INDEX_NONE||Line.Mid(Start,Index-Start).TrimStart().IsEmpty()){continue;}
                if(Measure(Prefix+Line.Mid(Start,Index-Start).TrimEnd())>MaxWidth){break;}
                Soft[Tier]=Index;
            }
            for(const int32 Each:Soft){if(Each!=INDEX_NONE){Cut=Each;break;}}
        }
        if(Cut==INDEX_NONE||bRestFits)
        {
            Out.Add(Prefix+Line.Mid(Start));
            break;
        }
        const FString Piece=Line.Mid(Start,Cut-Start).TrimEnd();
        // The continuation indent goes when only it would push the piece past the width.
        Out.Add(Measure(Prefix+Piece)>MaxWidth&&Measure(Piece)<=MaxWidth?Piece:Prefix+Piece);
        Start=Cut;
        while(Start<Line.Len()&&Line[Start]==TEXT(' ')){++Start;}
        Prefix=Lead;
    }
    return Out;
}
FString LDHUD::InstallFitReason(const LDProgression::FInstallCheck& Check,const FLDDemoContentDefinitions& Content,int32 Installed,int32 Capacity)
{
    switch(Check.Fit)
    {
    case LDProgression::EInstallFit::MissingTerms:
    {
        if(Check.bNoCost){return FString::Printf(TEXT("这个技能不耗%s，没有可付的"),LDTerms::Momentum);}
        const FString Names=HudClauseNames(Check.MissingTerms,Check.bNeedsRam);
        if(Names.IsEmpty()){break;}
        const FString Lacks=TEXT("缺少")+Names;
        // Another card on the skill that the new one leaves without its terms (a support card takes the damage away).
        return Check.Broken.IsNone()?Lacks:FString::Printf(TEXT("%s（%s）"),*Lacks,*ContentName(&Content,Check.Broken.ToString()));
    }
    case LDProgression::EInstallFit::Full: return FString::Printf(TEXT("构筑满了 %d/%d"),Installed,Capacity);
    case LDProgression::EInstallFit::SlotFull: return LDTerms::SlotFullHint(Check.Held,Check.Limit);
    default: break;
    }
    return CraftFitText(CraftFitOf(Check));
}
namespace
{
// A craft change as what it adds: "伤害 45 → 75" reads "伤害 +30", a length or speed as its share ("范围 2 米 → 2.5 米" reads
// "范围 +25%"). Anything but one figure against one of the same unit stays whole.
FString HudCraftDelta(const FString& Change)
{
    FString From,To;
    if(!Change.Split(TEXT(" → "),&From,&To)){return Change;}
    int32 At=0;
    while(At<From.Len()&&!FChar::IsDigit(From[At])){++At;}
    const FString Label=From.Left(At).TrimEnd(),Old=From.Mid(At);
    const auto Figure=[](const FString& Text,FString& Unit)
    {
        int32 End=0;
        while(End<Text.Len()&&(FChar::IsDigit(Text[End])||Text[End]==TEXT('.'))){++End;}
        Unit=Text.Mid(End);
        return End>0?FCString::Atod(*Text.Left(End)):-1.;
    };
    FString OldUnit,NewUnit;
    const double A=Figure(Old,OldUnit),B=Figure(To,NewUnit);
    if(Label.IsEmpty()||A<0.||B<0.||A==B||OldUnit!=NewUnit){return Change;}
    for(const TCHAR Ch:OldUnit){if(FChar::IsDigit(Ch)){return Change;}}
    // Something the skill did not have: its whole figure, not a rise ("陷阱 8 秒").
    if(A==0.){return Label+TEXT(" ")+To;}
    const TCHAR* Sign=B>A?TEXT("+"):TEXT("-");
    const bool bShare=A>0.&&(Label==TEXT("范围")||Label==TEXT("射程")||Label==TEXT("飞行速度"));
    if(bShare){return FString::Printf(TEXT("%s %s%.0f%%"),*Label,Sign,FMath::Abs(B-A)*100./A);}
    return FString::Printf(TEXT("%s %s%s%s"),*Label,Sign,*HudDecimal(FMath::Abs(B-A)),*OldUnit);
}
}
FString LDHUD::FCraftSlotPreview::Line() const
{
    const FString Head=TEXT("[")+(Name.IsEmpty()?Key:Key+TEXT(" ")+Name)+TEXT("] ");
    if(Fit!=ECraftFit::Fits){return Head+TEXT("× ")+Reason;}
    TArray<FString> Gains,Costs;
    int32 Shown=0;
    for(const FString& Change:Changes)
    {
        if(Change.StartsWith(TEXT("劲"))||Change.StartsWith(TEXT("生命 →"))||Change.StartsWith(LDTerms::WorkshopCooldown)||Change.StartsWith(TEXT("前摇")))
        {
            Costs.Add(Change.Replace(TEXT("劲耗"),LDTerms::Momentum).Replace(TEXT(" → "),TEXT("→")));
            continue;
        }
        // The fold badge always shows; a whole sentence ("+…") is what the card's own sentence says already.
        if(Change.StartsWith(TEXT("【折算"))){Gains.Add(Change);continue;}
        if(Shown>=3||(Change.StartsWith(TEXT("+"))&&Change.Len()>12)){continue;}
        ++Shown;
        Gains.Add(HudCraftDelta(Change));
    }
    // That it fits says nothing new: with no change to show, the line is the slot alone.
    FString Out=Head+(bChooseElement?Impact:FString::Join(Gains,TEXT(" · ")));
    Out.TrimEndInline();
    if(!Costs.IsEmpty()){Out+=TEXT("（")+FString::Join(Costs,TEXT(" · "))+TEXT("）");}
    if(!RecipeName.IsEmpty())
    {
        Out+=TEXT(" ★")+(RecipeElement!=ELDDemoElement::None?TEXT("选")+ElementName(RecipeElement):FString())+TEXT("配成【")+RecipeName+TEXT("】");
    }
    else if(!NextRecipe.IsEmpty()){Out+=TEXT(" ◆再配「")+NextCard+TEXT("」→【")+NextRecipe+TEXT("】");}
    return Out;
}
FString LDHUD::FCraftSlotPreview::Fold() const
{
    if(Fit!=ECraftFit::Fits||bChooseElement||Changes.IsEmpty()||!Changes[0].StartsWith(TEXT("【折算"))){return FString();}
    return Changes[0];
}
TArray<FString> LDHUD::FCraftPreview::Lines() const
{
    // A slot that takes the card has its own line; the others share one line per reason ("W E：只能装在白板技能上"); an empty
    // slot is left out.
    TArray<FString> Out;
    TArray<TPair<FString,TArray<FString>>> Refused;
    for(const FCraftSlotPreview& Slot:Slots)
    {
        if(Slot.Fit==ECraftFit::Fits){Out.Add(Slot.Line());continue;}
        if(Slot.Fit==ECraftFit::Empty){continue;}
        TPair<FString,TArray<FString>>* Group=Refused.FindByPredicate([&Slot](const TPair<FString,TArray<FString>>& Row){return Row.Key==Slot.Reason;});
        if(!Group){Group=&Refused.Emplace_GetRef(Slot.Reason,TArray<FString>());}
        Group->Value.Add(Slot.Key);
    }
    for(const TPair<FString,TArray<FString>>& Group:Refused)
    {
        const FCraftSlotPreview* Only=Group.Value.Num()==1
            ?Slots.FindByPredicate([&Group](const FCraftSlotPreview& Slot){return Slot.Key==Group.Value[0];}):nullptr;
        Out.Add(Only?Only->Line():TEXT("[")+FString::Join(Group.Value,TEXT(" "))+TEXT("] × ")+Group.Key);
    }
    return Out;
}
LDHUD::FCraftPreview LDHUD::CraftPreview(FName Card,const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,
    const FCardStats& Stats,const FSlotKeys& Keys,ELDDemoElement Element,const FCardStats* StatsAfter)
{
    FCraftPreview Out;
    const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card);
    if(!Definition||Definition->Form!=ELDCardForm::Build||!Content||!Progression.bValid){return Out;}
    Out.bBuild=true;
    const FName Id=CardDefinition(Card);
    const int32 Installed=HudInstalledCards(Progression);
    const bool bFull=Installed>=Progression.CardCapacity;
    Out.Capacity=bFull?FString::Printf(TEXT("构筑满了 %d/%d"),Installed,Progression.CardCapacity)
        :FString::Printf(TEXT("构筑 %d/%d → %d/%d"),Installed,Progression.CardCapacity,Installed+1,Progression.CardCapacity);
    const FLDGrowthBuild Build=LDProgression::BuildFromView(*Content,Progression);
    FLDCardTarget Default;
    const bool bDefault=LDProgression::DefaultCardTarget(*Content,Build,Id,Default)&&Default.Kind==ELDCardTargetKind::Skill;
    for(uint8 Slot=0;Slot<3;++Slot)
    {
        FCraftSlotPreview& Row=Out.Slots.AddDefaulted_GetRef();
        Row.Slot=Slot;Row.Key=Keys.Of(Slot);Row.Active=ActiveInSlot(Progression,Slot);
        if(Row.Active.IsNone()){Row.Fit=ECraftFit::Empty;Row.Reason=CraftFitText(Row.Fit);continue;}
        Row.bDefault=bDefault&&Default.Active==Row.Active;
        const FLDDemoAbilityDefinition* Host=CraftedAbility(Content,Row.Active);
        const FInstalledBuild HeldBuild=InstalledBuild(Progression,Row.Active,Content);
        const TArray<FName>& Held=HeldBuild.Cards;
        Row.Name=Host?CraftedName(*Content,*Host,Held,HeldBuild.Elements):ContentName(Content,Row.Active.ToString());
        if(!Host){Row.Fit=ECraftFit::Fixed;Row.Reason=CraftFitText(Row.Fit);continue;}
        // The server's install rule (ApplyInstallCard), reason and all.
        const ELDDemoElement Picked=Element!=ELDDemoElement::None||Definition->ChooseElements.IsEmpty()?Element:Definition->ChooseElements[0];
        const FLDCardTarget Target=HudTarget(ELDCardTargetKind::Skill,Row.Active,Picked);
        const LDProgression::FInstallCheck Check=LDProgression::CheckInstall(*Content,Build,Id,Target);
        Row.Fit=CraftFitOf(Check);
        if(Row.Fit!=ECraftFit::Fits){Row.Reason=InstallFitReason(Check,*Content,Installed,Progression.CardCapacity);continue;}
        TArray<FName> With=Held;With.Add(Id);
        // The elements each copy holds, the new one with the element it would take: a recipe that asks for one completes here
        // exactly as on the server.
        TArray<ELDDemoElement> HeldElements=HeldBuild.Elements;
        HeldElements.SetNum(Held.Num());
        TArray<ELDDemoElement> WithElements=HeldElements;WithElements.Add(Picked);
        const bool bNonAttack=IsNonAttack(Progression,Row.Active);
        const FCraftDescription Before=CraftDescription(*Content,*Host,Stats,Held,bNonAttack,HeldElements);
        // The card's own stat point raises the stats the after numbers scale with.
        const FCraftDescription After=CraftDescription(*Content,*Host,StatsAfter?*StatsAfter:Stats,With,bNonAttack,WithElements);
        if(!Before.bKnown||!After.bKnown){Row.Fit=ECraftFit::Refused;Row.Reason=CraftFitText(Row.Fit);continue;}
        Row.bChooseElement=Element==ELDDemoElement::None&&Definition->ChooseElements.Num()>1;
        if(Row.bChooseElement)
        {
            // The first of its elements that completes a recipe here.
            TArray<const FLDDemoRecipeDefinition*> Was;
            LDSkillCraft::MatchRecipes(Content->Recipes,Host->Target.Mode,Held,HeldElements,Was);
            for(const ELDDemoElement Each:Definition->ChooseElements)
            {
                WithElements.Last()=Each;
                TArray<const FLDDemoRecipeDefinition*> Then,Formed;
                LDSkillCraft::MatchRecipes(Content->Recipes,Host->Target.Mode,With,WithElements,Then);
                for(const FLDDemoRecipeDefinition* Recipe:Then){if(!Was.Contains(Recipe)){Formed.Add(Recipe);}}
                if(!Formed.IsEmpty()){Row.RecipeName=RecipeNames(*Content,Formed);Row.RecipeElement=Each;break;}
            }
            continue;
        }
        Row.CostP2=After.Numbers.MomentumCostP2;Row.CooldownMs=After.Numbers.CooldownMs;
        Row.WindupMs=After.Numbers.WindupMs;Row.bHealthCost=After.Numbers.bHealthCost;
        Row.Changes=HudCraftChanges(Before.Numbers,After.Numbers,Row.Impact);
        const auto Mode=Host->Target.Mode;
        const FString From=HudBehavior(Before.Numbers,FString()),To=HudBehavior(After.Numbers,FString());
        if(!To.IsEmpty()&&To!=From)
        {Row.Impact=(From.IsEmpty()?DeliveryName(Mode):From)+TEXT(" → ")+To;}
        TArray<const FLDDemoRecipeDefinition*> OldRecipes,NewRecipes,Formed,Lost;
        LDSkillCraft::MatchRecipes(Content->Recipes,Mode,Held,HeldElements,OldRecipes);
        LDSkillCraft::MatchRecipes(Content->Recipes,Mode,With,WithElements,NewRecipes);
        for(const FLDDemoRecipeDefinition* Recipe:NewRecipes){if(!OldRecipes.Contains(Recipe)){Formed.Add(Recipe);}}
        for(const FLDDemoRecipeDefinition* Recipe:OldRecipes){if(!NewRecipes.Contains(Recipe)){Lost.Add(Recipe);}}
        if(!Formed.IsEmpty())
        {
            Row.RecipeName=RecipeNames(*Content,Formed);
            Row.RecipeChange=(Lost.IsEmpty()?FString(TEXT("配成 ")):RecipeNames(*Content,Lost)+TEXT(" → "))+Row.RecipeName;
            // 成方免代价: the momentum the recipes this card forms stop charging (the composed After cost already drops by it).
            const int64 SavedP2=RecipeSavedMomentumP2(*Content,*Host,With,WithElements,bNonAttack)
                -RecipeSavedMomentumP2(*Content,*Host,Held,HeldElements,bNonAttack);
            if(SavedP2>0){Row.RecipeChange+=FString::Printf(TEXT("（成方免代价：省 %s %s）"),*HudPoints(SavedP2),LDTerms::Momentum);}
        }
        else if(const FRecipeHint Next=RecipeOneAway(*Content,Mode,With,WithElements);Next.IsValid())
        {
            const FRecipeHint Old=RecipeOneAway(*Content,Mode,Held,HeldElements);
            if(Next.Recipe!=Old.Recipe||Next.Card!=Old.Card||Next.Element!=Old.Element)
            {
                FString Missing=ContentName(Content,Next.Card.ToString());
                if(Next.Element!=ELDDemoElement::None){Missing+=TEXT("（")+ElementName(Next.Element)+TEXT("）");}
                Row.NextCard=Missing;Row.NextRecipe=ContentName(Content,Next.Recipe.ToString());
                Row.RecipeChange=TEXT("再加 ")+Missing+TEXT(" → ")+Row.NextRecipe;
            }
        }
        Row.After=FString::Printf(TEXT("装上后 %s · 冷却 %s · 前摇 %s"),
            Row.bHealthCost?TEXT("生命支付"):*(FString(LDTerms::Momentum)+TEXT(" ")+HudPoints(Row.CostP2)),
            *HudSeconds(Row.CooldownMs),*HudSeconds(Row.WindupMs));
        // P1-E: a further copy of a card already on the skill adds only CARDS.DuplicateCopyShare (the copies the completed recipe
        // asks for stay whole, as LDSkillCraft::CopyShareBp): its changes open with the 折算 badge.
        int32 CopyIndex=0;
        for(const FName Each:Held){CopyIndex+=Each==Id?1:0;}
        const int64 CopyBp=LDSkillCraft::CopyShareBp(CopyIndex,LDSkillCraft::RecipesCopiesOf(NewRecipes,Id),Content->Parameters.Cards.DuplicateCopyShareBp);
        if(CopyBp<10000&&!Row.Changes.IsEmpty()){Row.Changes.Insert(FoldBadge(CopyBp),0);}
    }
    return Out;
}
uint8 LDHUD::SlotElement(const FLDDemoContentDefinitions* Content,const FLDProgressionView* Progression,FName DefinitionId)
{
    const FLDDemoAbilityDefinition* Crafted=CraftedAbility(Content,DefinitionId);
    if(!Crafted||!Progression){return 0;}
    // ELDDemoElement and the combat element share their numbers (1 fire .. 5 rot). The main element, as observers see it.
    return uint8(LDCastLook::MainElement(LDCastLook::ElementsOf(InstalledBuild(*Progression,DefinitionId,Content).Definitions)));
}
FString LDHUD::DeliveryName(ELDDemoTargetMode Mode)
{
    switch(Mode)
    {
    case ELDDemoTargetMode::GroundPoint: return TEXT("投掷");
    case ELDDemoTargetMode::DirectionProjectile: return TEXT("方向");
    case ELDDemoTargetMode::Unit: return TEXT("锁定");
    case ELDDemoTargetMode::Self: return TEXT("自身");
    default: return FString();
    }
}
FString LDHUD::FDeliveryOption::Line(const FLDDemoContentDefinitions* Content) const
{
    if(bCurrent){return TEXT("当前");}
    FString Out=FString::Printf(TEXT("保留 %d 张"),Keep.Num());
    if(OverBarMs>0){Out+=FString::Printf(TEXT(" · %s耗过条，冷却 +%s"),LDTerms::Momentum,*HudSeconds(OverBarMs));}
    if(Back.IsEmpty()){return Out;}
    // Copies of one card stack into one name.
    TArray<FString> Names;TArray<FName> Seen;
    for(const FName Card:Back)
    {
        if(Seen.Contains(Card)){continue;}
        Seen.Add(Card);
        int32 Copies=0;for(const FName Each:Back){Copies+=Each==Card?1:0;}
        const FString CardName=ContentName(Content,Card.ToString());
        Names.Add(Copies>1?FString::Printf(TEXT("%s ×%d"),*CardName,Copies):CardName);
    }
    return Out+TEXT(" · 卸下 ")+FString::Join(Names,TEXT("、"));
}
LDHUD::FDeliveryPicker LDHUD::DeliveryPicker(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,uint8 Slot,
    const FSlotKeys& Keys)
{
    FDeliveryPicker Out;
    Out.Slot=Slot;Out.Key=Keys.Of(Slot);
    if(!Content||!Progression.bValid||Slot>2){return Out;}
    const FName Current=ActiveInSlot(Progression,Slot);
    const FLDDemoAbilityDefinition* Held=CraftedAbility(Content,Current);
    if(!Current.IsNone()&&!Held){return Out;}
    Out.bShown=true;
    const FLDGrowthBuild Build=LDProgression::BuildFromView(*Content,Progression);
    // An empty slot past the unlocked ones waits for its rest (R1 W, R2 E); a held delivery can always be swapped.
    if(Current.IsNone()&&Slot>=LDProgression::UnlockedSlots(*Content,Build))
    {
        Out.bLocked=true;
        Out.UnlockRest=Slot;
        return Out;
    }
    const FLDActiveSlotView* HeldSlot=Progression.Actives.FindByPredicate([Slot](const FLDActiveSlotView& Row){return Row.Slot==Slot;});
    const bool bNonAttack=HeldSlot&&HeldSlot->bNonAttack;
    for(const ELDDemoTargetMode Mode:{ELDDemoTargetMode::GroundPoint,ELDDemoTargetMode::DirectionProjectile,ELDDemoTargetMode::Unit,ELDDemoTargetMode::Self})
    {
        const FName Row=LDProgression::CraftedRow(*Content,Slot,Mode);
        const FLDDemoAbilityDefinition* Ability=CraftedAbility(Content,Row);
        if(!Ability){continue;}
        FDeliveryOption& Option=Out.Options.AddDefaulted_GetRef();
        Option.Mode=Mode;Option.Row=Row;Option.Name=DeliveryName(Mode);Option.IconId=ContentIconId(Content,Row.ToString());
        Option.bCurrent=Row==Current;
        if(Option.bCurrent){Option.Keep=InstalledBuildCards(Progression,Current,Content);continue;}
        // The server's own swap (LDProgression::SwapSlotDelivery): the cards the new row carries move over, the rest and the
        // ones left missing a term go back, then the last movers until the skill is legal (a cost past the bar never sends a
        // card back: it folds into cooldown, LDSkillCraft::FoldOverBar).
        FLDGrowthBuild After;FName Replaced;TArray<uint16> Reclaimed;
        if(LDProgression::SwapSlotDelivery(*Content,Build,Slot,Row,After,Replaced,Reclaimed)!=ELDGrowthReason::None){continue;}
        for(const FLDCardInstanceView& Owned:Progression.Cards)
        {
            const FLDDemoCardDefinition* Definition=Reclaimed.Contains(Owned.Serial)?CardDefinitionOf(Content,Owned.DefinitionId):nullptr;
            if(Definition&&Definition->Form==ELDCardForm::Build){Option.Back.Add(Owned.DefinitionId);}
        }
        // The kept cards' cost past the bar, as the compile folds it (LDSkillCraft::FoldOverBar's one formula; the component
        // copies of the recipes they complete there pay no craft_cost momentum, LDSkillCraft::CardWaivers).
        TArray<const FLDDemoCardDefinition*> KeptCards;
        TArray<ELDDemoElement> KeptElements;
        for(const FLDCardInstance& Card:After.Cards)
        {
            if(Card.Target.Kind!=ELDCardTargetKind::Skill||Card.Target.Active!=Row){continue;}
            const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card.Id);
            if(!Definition||Definition->Form!=ELDCardForm::Build){continue;}
            Option.Keep.Add(Card.Id);
            KeptCards.Add(Definition);
            KeptElements.Add(Card.Target.Element);
        }
        TArray<bool> Waived;
        LDSkillCraft::CardWaivers(Content->Recipes,Mode,KeptCards,KeptElements,Waived);
        int64 KeptCostP2=0;
        if(LDSkillCraft::Castable(Ability->Values,KeptCards,Content->Parameters.Momentum.MaxP2,KeptCostP2,
            bNonAttack?Content->Parameters.NonAttack.CostBp:10000,nullptr,Waived))
        {
            Option.OverBarMs=LDSkillCraft::OverBarMs(KeptCostP2,Content->Parameters.Momentum.MaxP2,Content->Parameters.Milestone);
        }
    }
    return Out;
}
FString LDHUD::FNonAttackToggle::Line(const FLDDemoContentDefinitions* Content) const
{
    if(bNonAttack){return TEXT("恢复直接伤害与原劲耗、原冷却");}
    FString Out=TEXT("去掉直接伤害");
    if(Content)
    {
        Out+=FString::Printf(TEXT(" · 劲耗 ×%s · 冷却 ×%s"),*HudPercent(Content->Parameters.NonAttack.CostBp),
            *HudPercent(Content->Parameters.NonAttack.CooldownBp));
    }
    if(!Gain.IsEmpty()){Out+=TEXT(" · ")+Gain;}
    TArray<FString> Names;
    for(const FName Card:Back){Names.Add(ContentName(Content,Card.ToString()));}
    return Names.IsEmpty()?Out:Out+TEXT(" · 卸下 ")+FString::Join(Names,TEXT("、"));
}
LDHUD::FNonAttackToggle LDHUD::NonAttackToggle(const FLDProgressionView& Progression,const FLDDemoContentDefinitions* Content,uint8 Slot)
{
    FNonAttackToggle Out;
    const FName Active=ActiveInSlot(Progression,Slot);
    const FLDDemoAbilityDefinition* Held=CraftedAbility(Content,Active);
    if(!Content||!Progression.bValid||!Held){return Out;}
    Out.bShown=true;
    Out.bNonAttack=IsNonAttack(Progression,Active);
    // 战术专精 replaces the slot's table the same way on every delivery.
    Out.Gain=FString::Printf(TEXT("护盾、治疗、范围面积、推拉距离、造物血量 +%s"),*HudPercent(Content->Parameters.NonAttack.GainBp));
    if(Out.bNonAttack){return Out;}
    // The server's rule on the own build: the cards that go back when the slot turns 非攻击.
    LDProgression::FBuildContext Preview;
    Preview.Stage=LDProgression::EMatchStage::Rest;Preview.LifePhase=ELDLifePhase::Alive;
    FLDGrowthBuild After;TArray<uint16> Reclaimed;
    if(LDProgression::ApplySetNonAttack(*Content,LDProgression::BuildFromView(*Content,Progression),Slot,true,Preview,After,Reclaimed)
        ==ELDGrowthReason::None)
    {
        for(const uint16 Serial:Reclaimed)
        {
            if(const FLDCardInstanceView* Card=Progression.Cards.FindByPredicate([Serial](const FLDCardInstanceView& Each){return Each.Serial==Serial;}))
            {Out.Back.Add(Card->DefinitionId);}
        }
    }
    return Out;
}
FString LDHUD::FieldRewardEventName(FName Event)
{
    namespace RewardEvents=LDFieldRewardEvent;
    static const TPair<const TCHAR*,FString> Named[]={
        {RewardEvents::Airdrop,LDTerms::Airdrop},{RewardEvents::Boss,LDTerms::Boss},{RewardEvents::CampMarkerHigh,LDTerms::FieldRewardHighCamp},
        {RewardEvents::CampMarkerElite,LDTerms::FieldRewardEliteCamp},{RewardEvents::Bounty,TEXT("终结上热搜")},{RewardEvents::MiniFlag,LDTerms::MiniFlag},
        {RewardEvents::Arena,LDTerms::Arena},{RewardEvents::ArenaFloor,FString(LDTerms::Arena)+TEXT("保底")},{RewardEvents::PointOrb,TEXT("属性回血球")},
        {RewardEvents::Escort,LDTerms::EscortBox},{RewardEvents::ColdLocker,LDTerms::ColdLocker},{RewardEvents::Locker,LDTerms::Locker},{RewardEvents::Peddler,LDTerms::Peddler},
        {RewardEvents::CampCommission,LDTerms::Commission},{RewardEvents::FinalSpray,LDTerms::TurfGoalSpray}};
    for(const TPair<const TCHAR*,FString>& Each:Named){if(Event==FName(Each.Key)){return Each.Value;}}
    // Rain drops key their reward by segment (daily_airdrop_1..3); a camp affix clear by "<affix id>_<camp id>".
    if(RewardEvents::DailyAirdropSegment(Event)>0){return LDTerms::DailyName(ELDDailyModifier::AirdropRain);}
    if(const ELDCampAffix Affix=RewardEvents::CampAffixOf(Event);Affix!=ELDCampAffix::None){return LDTerms::AffixName(Affix);}
    return FString::Printf(TEXT("未知事件 %s"),*Event.ToString());
}
FString LDHUD::FieldRewardNotice(const FLDFieldRewardView& Reward,const FLDDemoContentDefinitions* Content)
{
    TArray<FString> Parts;
    if(Reward.XP>0){Parts.Add(FString::Printf(TEXT("+%lld %s"),Reward.XP,LDTerms::Experience));}
    const FString Missing(TEXT("奖励记录缺少内容"));
    switch(Reward.Result)
    {
    case ELDFieldRewardResult::None: break;
    case ELDFieldRewardResult::CardOffer: Parts.Add(LDTerms::FieldRewardCards()); break;
    case ELDFieldRewardResult::Points: Parts.Add(FString::Printf(TEXT("+%lld 属性点"),Reward.Points)); break;
    case ELDFieldRewardResult::StatBonus: Parts.Add(Content?FString::Printf(TEXT("五维各 +%lld"),Content->Parameters.BossStatPoints):Missing); break;
    default: Parts.Add(FString::Printf(TEXT("未知奖励 #%d"),int32(Reward.Result))); break;
    }
    if(Parts.IsEmpty()){return FString();}
    return FieldRewardEventName(Reward.Event)+TEXT("：")+FString::Join(Parts,TEXT("，"));
}
TArray<FLDFieldRewardView> LDHUD::NewFieldRewards(const FLDProgressionView& Progression,int32 Known)
{
    TArray<FLDFieldRewardView> Out;
    for(int32 Index=FMath::Max(0,Known);Index<Progression.FieldRewards.Num();++Index){Out.Add(Progression.FieldRewards[Index]);}
    return Out;
}
TArray<FLDFieldRewardView> LDHUD::FFieldRewardWatch::Observe(const FLDProgressionView* Progression,uint32 Match)
{
    if(!Progression||!Progression->bValid||Match==0||Progression->Generation!=Match){return TArray<FLDFieldRewardView>();}
    // The first view of a match primes: rewards it already lists were told before (or before a reconnect) and never replay.
    if(SeenMatch!=Match){SeenMatch=Match;Known=Progression->FieldRewards.Num();return TArray<FLDFieldRewardView>();}
    TArray<FLDFieldRewardView> Out=NewFieldRewards(*Progression,Known);
    Known=Progression->FieldRewards.Num();
    return Out;
}
FString LDHUD::LeaderLine(const FGuid& Trending,const FGuid& Self,const FString& LeaderName,const FLDDemoContentDefinitions* Content,int32 Pool)
{
    if(!Trending.IsValid()){return FString();}
    // Phase 2D: the killer takes the saved pool, clamped to REWARD.BountyPoints..BountyMaxPoints.
    const int64 Bounty=Content?FMath::Clamp<int64>(Pool,Content->Parameters.BountyPoints,
        FMath::Max(Content->Parameters.BountyPoints,Content->Parameters.BountyMaxPoints)):0;
    if(Self.IsValid()&&Trending==Self)
    {
        return LDTerms::LeaderSelf(Content&&Content->Parameters.LeaderSurvivalPointMs>0?HudSeconds(Content->Parameters.LeaderSurvivalPointMs):FString(),
            Bounty);
    }
    return LDTerms::LeaderNamed(LeaderName.IsEmpty()?FString(TEXT("未列名参赛者")):LeaderName,Bounty,
        Content?Content->Parameters.BountyAssistPoints:0);
}
namespace
{
FString ProtectedName(const TCHAR* Name){return FString(Name)+TEXT(" · ")+LDTerms::SiteProtected;}
// FL-06 (APP_SPEC §2.1): the field events' rules as the server runs them, every number from content.
TArray<FString> FieldRulesPage(const FLDDemoContentDefinitions* Content)
{
    TArray<FString> Lines;
    if(!Content){Lines.Add(TEXT("内容数据同步中"));return Lines;}
    const FLDDemoContentParameters& P=Content->Parameters;
    const TCHAR* XP=LDTerms::Experience;
    Lines.Add(FString::Printf(TEXT("%s：落地后 %s内，站在落点 %s 米内且离得最近的人拿到（处于复活保护时不算）。拿到后按野外段 +%lld / +%lld / +%lld %s、+%lld 属性点，回复 %s 最大生命、回满劲（+%s），移速 +%s 持续 %s。"),
        LDTerms::Airdrop,*HudSeconds(P.AirdropExpireMs),*HudRationalMeters(P.AirdropPickupRadiusCm),P.AirdropRewardXP,P.AirdropRewardXPF2,P.AirdropRewardXPF3,XP,
        P.AirdropRewardPoints,*HudPercent(P.AirdropHealMaxHPBp),*HudPoints(P.AirdropMomentumP2),*HudPercent(P.AirdropMoveSpeedBp),*HudSeconds(P.AirdropMoveSpeedMs)));
    Lines.Add(FString::Printf(TEXT("挂牌营地：每段野外开场 %s后从本段在场营地里标出一个%s，第 %lld 段野外起还会多标一个%s。打掉营地最后一击的人拿 +%lld / +%lld 属性点；若最后一击没算到任何玩家头上，或本段结束无人清空，挂牌直接作废。"),
        *HudSeconds(P.CampMarkRevealMs),LDTerms::CampHigh,P.CampEliteOpenSegment,LDTerms::CampElite,P.CampMarkHighPoints,P.CampMarkElitePoints));
    // Phase 2D 饥饿猎场: the camp rotation.
    Lines.Add(FString::Printf(TEXT("饥饿猎场：每段野外只开 %d 座营地（小地图只画在场营地），约 %s 聚在本段热点附近（淡琥珀色底纹），每个象限至少留 %d 座准大野/大野和 %d 座中低野，全图至少 %d 座中野；清空后本段不再刷新。"),
        P.Economy.ActivePerSegment,*HudPercent(P.Economy.ActiveHotspotShareBp),P.Economy.ActiveQuadrantUpper,P.Economy.ActiveQuadrantLower,P.Economy.ActiveMinHigh));
    if(P.CommissionFirstSegment>=1)
    {
        // FL-01 / Phase 2D: the reward is COMMISSION.BaseXP grown like a camp reward for the segment, a High camp its
        // MidRewardRatio (LDFieldCommissions::RewardXP), each with its points; the first own clear completes it.
        Lines.Add(FString::Printf(TEXT("%s：第 %lld 段野外起每段发一次，先清先结——亲手清 1 个%s拿满额%s（%lld 起，随营地强化提升）+%d 属性点，或任 1 个%s拿满额的 %s +%d 属性点。委托营地被别人（含 AI）抢先清掉时那一座作废；本段结束未完成也会过期。"),
            LDTerms::CommissionTitle,P.CommissionFirstSegment,LDTerms::CampElite,XP,P.CommissionBaseXP,P.CommissionElitePoints,LDTerms::CampHigh,
            *HudPercent(P.CommissionMidRewardBp),P.CommissionMidPoints));
    }
    const auto& O=P.Objective;
    Lines.Add(FString::Printf(TEXT("%s：第 1 段野外两面同开（全图走路最远的一对，HUD 指向最近的一面）。圈内只有你一人时才会涨进度，先喷满 %s 的人 +%d 属性点、+%lld %s，旗边再弹出 %d 颗属性回血球谁捡归谁。进来第二个人就暂停，离圈或吃硬控会清空进度，复活保护期间站在圈里不算。"),
        LDTerms::MiniFlag,*HudSeconds(O.FlagSprayMs),O.FlagPoints,O.FlagRewardXP,XP,O.FlagOrbs));
    Lines.Add(FString::Printf(TEXT("%s：第 2 段野外开放，能进不能出，栏杆不挡远程攻击。笼内全员获得%s：在笼内放出的技能冷却加快 %s（每槽最短复用间隔不变）。至少 2 人入场后开打，最后活下来的人提前胜出；超时只比圈内活人对圈内对手的总伤害，平手看谁最后一击更早。擂主拿 %d 属性点，入场每满 %d 人再加 1 点（夹在 %d–%d 点之间，每人只计一次，阵亡也算）和 +%lld %s；其余在圈内打出过伤害的人各保底 +%d 属性点。"),
        LDTerms::Arena,LDTerms::ArenaFervor,*HudPercent(O.ArenaCooldownHasteBp),O.ArenaPoints,O.ArenaEntrantsPerPoint,O.ArenaPointsMin,O.ArenaPointsMax,O.ArenaRewardXP,XP,O.ArenaFloorPoints));
    Lines.Add(FString::Printf(TEXT("%s：第 3 段野外在中心旗杆刷出，%s内扛进亮绿灯的%s（站进口里读条 %s）就算送达：送达者 +%d 属性点、+%lld %s，口边弹出 %d 颗属性回血球。和终局交章同一套规则：口里有对手只暂停、进度保留；离开卸货口或吃到没被「盾在人在」挡住的眩晕才清零；扛箱人死亡或被掏兜就地掉箱。超时没送到黑箱报废，谁也不给。"),
        LDTerms::EscortBox,*HudSeconds(O.EscortMs),LDTerms::EscortDock,*HudSeconds(P.TurfDeliverMs),O.EscortPoints,O.EscortRewardXP,XP,O.EscortOrbs));
    const auto& X=P.Explore;
    Lines.Add(FString::Printf(TEXT("%s：贴近柜子 %s 米内读条 %s 即可打开，成功开启 +%d 属性点。同一时间只能一人操作，中途离开范围、挨打或吃硬控都会打断。"),
        LDTerms::Locker,*HudRationalMeters(X.LockerRadiusCm),*HudSeconds(X.LockerChannelMs),X.LockerPoints));
    Lines.Add(FString::Printf(TEXT("%s：擂台开打时在离热闹最远的对角冷区刷出 1 个，开法同快递柜，打开 +%lld %s、+%d 属性点，%s后撤走。"),
        LDTerms::ColdLocker,X.ColdLockerRewardXP,XP,X.ColdLockerPoints,*HudSeconds(X.LockerStayMs)));
    Lines.Add(FString::Printf(TEXT("%s：每局只刷 1 个，随机出现在某座营地旁，挨打不还手只会逃跑，%s后撤离；补到最后一击的人 +%d 属性点。"),
        LDTerms::Peddler,*HudSeconds(X.PeddlerStayMs),X.PeddlerPoints));
    {
        const FLDDemoMonsterDefinition* Row=Content->Monsters.FindByPredicate([Content](const FLDDemoMonsterDefinition& Each)
            {return Each.Tier==ELDDemoCampTier::Boss&&Each.Id==Content->Boss.Id;});
        FString Leave=FString::Printf(TEXT("野外 %s 时"),*HudSeconds(Content->Boss.LeaveAtMs));
        for(int32 Segment=0;Segment<FLDTimelineParameters::TimedSegments;++Segment)
        {if(LDPacing::FieldSegmentEndMs(P,Segment)==Content->Boss.LeaveAtMs){Leave=FString::Printf(TEXT("第 %d 段野外结束"),Segment+1);}}
        Lines.Add(FString::Printf(TEXT("%s：奖励只认最后一击，补刀者拿 +%lld %s、+%lld 属性点；倒地 %s后向四周爆出 %d 颗属性回血球（每人最多捡 %d 颗）。到%s还没倒就会收工离场。"),
            LDTerms::Boss,Row?Row->RewardXP:0,XP,P.BossStatPoints,*HudSeconds(P.Economy.BossOrbDelayMs),P.Economy.BossOrbs,P.Economy.BossOrbPickLimit,*Leave));
    }
    Lines.Add(FString::Printf(TEXT("%s：达到 %lld 级且等级全场唯一最高的人会公开大概位置，在榜期间每存活 %s 头顶悬赏 +1 点。击杀他的人拿走悬赏：+%lld %s、攒下的悬赏点数（%lld–%lld 点），以及一组 %lld 选 1 的牌；他阵亡前 %s 内的助攻者各 +%lld 属性点并回满劲。"),
        LDTerms::Leader,P.LeaderMinLevel,*HudSeconds(P.LeaderSurvivalPointMs),P.BountyXP,XP,P.BountyPoints,P.BountyMaxPoints,P.BountyCardOffer,
        *HudSeconds(P.BountyAssistWindowMs),P.BountyAssistPoints));
    Lines.Add(FString::Printf(TEXT("属性回血球：小旗、老板等事件弹出的金色十字，碰到即 +%d 属性点并像回复球一样回血，%s后消失。同一段野外里从事件拿到的属性点超过 %lld 点后，超出部分折半（向下取整）。"),
        P.Economy.PointOrbPoints,*HudSeconds(P.CampClearOrbMs),P.Economy.EventPointSoftCap));
    const auto& A=P.Affix;
    Lines.Add(FString::Printf(TEXT("营地词条：词条奖励归清空营地最后一击的人。%s +%d 属性点；%s +%d 属性点；%s +%d 属性点（每人每局最多 %d 次）；%s给 %s ×%s；%s和%s只强化野怪，不额外给奖。"),
        LDTerms::AffixName(ELDCampAffix::Fridge),A.FridgePoints,LDTerms::AffixName(ELDCampAffix::Bonus),A.BonusPoints,
        LDTerms::AffixName(ELDCampAffix::Audit),A.AuditPoints,A.AuditSkillPointsMax,LDTerms::AffixName(ELDCampAffix::Teambuild),XP,
        *HudDecimal(double(A.TeambuildXPScaleBp)/10000.),LDTerms::AffixName(ELDCampAffix::Overtime),LDTerms::AffixName(ELDCampAffix::Layoff)));
    if(P.KillPointsPerSegment>0)
    {
        Lines.Add(FString::Printf(TEXT("击杀选手：每段野外前 %lld 次击杀各 +1 属性点，超出后只给%s；每次助攻 +%lld 属性点。"),P.KillPointsPerSegment,XP,P.AssistPoints));
    }
    return Lines;
}
}
bool LDHUD::OwnProtected(const FLDOwnerState& Own,bool bClock,int64 NowMs)
{
    return bClock&&Own.LifePhase==ELDLifePhase::Alive&&Own.ProtectedUntilMs>NowMs;
}
FString LDHUD::AirdropPlateName(const FLDAirdropView& Drop,const FLDDemoContentParameters* Parameters,bool bOwnProtectedInside)
{
    if(Drop.Phase==ELDAirdropPhase::Landed&&bOwnProtectedInside){return ProtectedName(LDTerms::Airdrop);}
    return LDTerms::SitePoints(LDTerms::Airdrop,Parameters?Parameters->AirdropRewardPoints:0);
}
FString LDHUD::ObjectivePlateName(const FLDObjectiveView& Goal,const FLDDemoContentParameters* Parameters,bool bOwnProtectedInside)
{
    const bool bFlag=Goal.Kind==ELDObjectiveKind::MiniFlag,bOpen=Goal.Phase==ELDObjectivePhase::Open;
    if(Goal.Kind==ELDObjectiveKind::Escort)
    {
        // F3: the green-lit dock; the box itself is drawn at its own place.
        const FString Dock=FString(LDTerms::EscortDock)+TEXT(" · ")+LDTerms::SitePoints(LDTerms::EscortBox,Parameters?Parameters->Objective.EscortPoints:0);
        return bOpen&&Goal.bDeliverHeld?FString(LDTerms::EscortDock)+TEXT(" · ")+LDTerms::FlagContested:Dock;
    }
    const TCHAR* Name=bFlag?LDTerms::MiniFlag:LDTerms::Arena;
    if(bFlag&&bOpen&&bOwnProtectedInside){return ProtectedName(Name);}
    if(bFlag&&bOpen&&Goal.bContested){return LDTerms::FlagContested;}
    const int32 Points=Parameters?(bFlag?Parameters->Objective.FlagPoints:Parameters->Objective.ArenaPoints):0;
    // Phase 2D: the winner's points are held to [ArenaPointsMin, ArenaPointsMax] and any damage inside earns the floor share.
    const FLDDemoObjectiveParameters* O=Parameters?&Parameters->Objective:nullptr;
    const FString Reward=bFlag||!O||Points<=0?LDTerms::SitePoints(Name,Points)
        :O->ArenaPointsMin>0?FString::Printf(TEXT("%s %d–%d 属性点，打过伤害保底 %d"),Name,O->ArenaPointsMin,O->ArenaPointsMax,O->ArenaFloorPoints)
        :FString::Printf(TEXT("%s %d 属性点，入场每满%d人+1"),Name,Points,O->ArenaEntrantsPerPoint);
    return !bFlag&&bOpen?Reward+TEXT(" · 只进不出"):Reward;
}
LDHUD::FSitePlate LDHUD::LockerPlate(const FLDLockerView& Locker,const FLDDemoContentParameters* Parameters,int64 FieldT,
    bool bOwnOpening,bool bOwnProtectedInside)
{
    FSitePlate Plate;
    const int64 ChannelMs=Parameters?Parameters->Explore.LockerChannelMs:0;
    if(Locker.bChanneling&&ChannelMs>0){Plate.Progress=FMath::Clamp(float(double(FieldT-Locker.ChannelSinceT)/double(ChannelMs)),0.f,1.f);}
    if(bOwnOpening&&Locker.bChanneling){Plate.Name=LDTerms::LockerOwnOpening;}
    else if(bOwnProtectedInside){Plate.Name=ProtectedName(Locker.bCold?LDTerms::ColdLocker:LDTerms::Locker);}
    else if(Locker.bCold){Plate.Name=LDTerms::SitePoints(LDTerms::ColdLocker,Parameters?Parameters->Explore.ColdLockerPoints:0);}
    else{Plate.Name=LDTerms::SitePoints(LDTerms::Locker,Parameters?Parameters->Explore.LockerPoints:0);}
    return Plate;
}
int32 LDHUD::OwnOpeningLocker(TConstArrayView<FLDLockerView> Lockers,bool bLockerOpening,const FVector& OwnFootCm)
{
    if(!bLockerOpening){return INDEX_NONE;}
    int32 Best=INDEX_NONE;
    for(int32 Index=0;Index<Lockers.Num();++Index)
    {
        if(!Lockers[Index].bChanneling){continue;}
        if(Best==INDEX_NONE||FVector::DistSquared2D(Lockers[Index].PositionCm,OwnFootCm)<FVector::DistSquared2D(Lockers[Best].PositionCm,OwnFootCm)){Best=Index;}
    }
    return Best;
}
FString LDHUD::MarkerPlateName(const FLDFieldMarkerView& Marker,const FLDDemoContentParameters* Parameters)
{
    if(Marker.Phase!=ELDFieldMarkerPhase::Revealed||Marker.Kind==ELDFieldMarkerKind::None){return FString();}
    const bool bHigh=Marker.Kind==ELDFieldMarkerKind::High;
    return LDTerms::SitePoints(LDTerms::CampMarkName(bHigh),Parameters?(bHigh?Parameters->CampMarkHighPoints:Parameters->CampMarkElitePoints):0);
}
FString LDHUD::PeddlerName(const FLDDemoContentParameters* Parameters)
{
    return LDTerms::SitePoints(LDTerms::Peddler,Parameters?Parameters->Explore.PeddlerPoints:0);
}
FString LDHUD::RulesTabName(ERulesTab Tab)
{
    switch(Tab)
    {
    case ERulesTab::Flow: return TEXT("流程");
    case ERulesTab::Field: return TEXT("野外");
    case ERulesTab::Build: return TEXT("构筑");
    case ERulesTab::Elements: return TEXT("元素");
    case ERulesTab::Reactions: return TEXT("元素反应");
    case ERulesTab::Stats: return TEXT("五维档位");
    case ERulesTab::Final: return TEXT("终局");
    default: return FString();
    }
}
LDHUD::ERulesTab LDHUD::RulesTabFor(ELDMatchPhase Phase,bool bFinal)
{
    if(bFinal){return ERulesTab::Final;}
    return Phase==ELDMatchPhase::Rest?ERulesTab::Build:Phase==ELDMatchPhase::Development?ERulesTab::Field:ERulesTab::Flow;
}
TArray<FString> LDHUD::RulesPage(ERulesTab Tab,const FLDDemoContentDefinitions* Content)
{
    TArray<FString> Lines;
    switch(Tab)
    {
    case ERulesTab::Flow:
        Lines={TEXT("对局共三段野外，每段结束后休息一次，最后进入终局抢地盘。"),
            TEXT("野外：打野升级、抢野外事件赚属性点；打野期间随时可以选牌和装卸构筑。"),
            TEXT("阵亡：倒地后等待复活，期间可从多个复活点选一处落地，也能趁空调整构筑。"),
            TEXT("休息：用来装牌、换技能投送、逛商店和洗点；全场玩家都点准备后提前开打。")};
        if(Content)
        {
            // FL-10: the drifts that otherwise go silent.
            const FLDDemoContentParameters& P=Content->Parameters;
            // FL-08: the wait grows with the level (spec §10.4).
            if(P.RespawnBaseMs>0)
            {
                Lines[2]=FString::Printf(TEXT("阵亡：基础等待 %s，每升 1 级多等 %s（等级越高越久）。等待期间可任选复活点，也能照常调整构筑。"),
                    *HudSeconds(P.RespawnBaseMs),*HudSeconds(P.RespawnPerLevelMs));
            }
            if(P.Momentum.IdleDelayMs>0)
            {
                Lines.Add(FString::Printf(TEXT("劲：脱战 %s后，会自动慢慢回到 %s。"),*HudSeconds(P.Momentum.IdleDelayMs),*HudPoints(P.Momentum.StartP2)));
            }
        }
        if(Content&&Content->Parameters.CampGrowthMaxStage>0)
        {
            // FL-03: why a camp hits harder later, with the numbers of one stage.
            const FLDDemoContentParameters& P=Content->Parameters;
            Lines.Add(FString::Printf(TEXT("营地变强：每过一段野外，新刷出的营地会强化 %lld 级（每级生命 +%s、攻击 +%s、抗性 +%s，上限 %lld 级）。%s从第 %lld 段野外开放，%s从第 %lld 段野外开放。"),
                P.CampGrowthStagesPerSegment,*HudPercent(P.CampGrowthHPPerStageBp),*HudPercent(P.CampGrowthAttackPerStageBp),*HudPoints(P.CampGrowthResistPerStageP2),
                P.CampGrowthMaxStage,LDTerms::CampUpper,P.CampUpperOpenSegment,LDTerms::CampElite,P.CampEliteOpenSegment));
        }
        break;
    case ERulesTab::Field:
        Lines=FieldRulesPage(Content);
        break;
    case ERulesTab::Build:
        Lines={TEXT("每个 Q/W/E 技能都要选一种投送方式（投掷 / 方向 / 锁定 / 自身）；构筑牌装进技能槽，被动牌装在本体上。"),
            TEXT("所有已装的牌共用总容量，人物每升 1 级容量 +1；每装一张牌，还会给它所属那一维 +1 属性点。"),
            TEXT("背包里的闲置牌可以卖成属性点，也能 3 张合成一包新构筑牌；商店买牌和卖牌，在做出下一步操作前都可撤回。")};
        break;
    case ERulesTab::Elements:
    {
        if(!Content){Lines.Add(TEXT("内容数据同步中"));break;}
        const FLDDemoContentParameters& P=Content->Parameters;
        const FLDDemoElementParameters& E=P.Elements;
        Lines.Add(FString::Printf(TEXT("烫：持续灼烧，每层每秒造成 %s + %s 技能强度伤害（每 %s 跳一次），单层持续 %s，最多叠 %lld 层。由技能挂上的前 %lld 层，每层每秒伤害不低于该技能伤害的 %s。"),
            *HudPoints(P.BurnPerSecP2),*HudPercent(P.BurnAPRatioBp),*HudSeconds(P.BurnTickMs),*HudSeconds(P.BurnMs),P.BurnMaxStacks,
            P.BurnMaxStacks,*HudPercent(E.BurnSkillRatioPerSecBp)));
        Lines.Add(FString::Printf(TEXT("湿：移速降低 %s，持续 %s。"),*HudPercent(P.WetSlowBp),*HudSeconds(P.WetMs)));
        Lines.Add(FString::Printf(TEXT("麻：持续 %s。期间每受到 %lld 次直接命中，就会对自己和 %s 米内其他敌人造成 %s × R 伤害。"),
            *HudSeconds(E.ShockMs),E.ShockEveryNthHit,*HudRationalMeters(E.ShockSplashRadiusCm),*HudPercent(E.ShockRatioBp)));
        Lines.Add(FString::Printf(TEXT("冻：攻速降低 %s、移速降低 %s，持续 %s。"),
            *HudPercent(E.ChillAttackSlowBp),*HudPercent(E.ChillMoveSlowBp),*HudSeconds(E.ChillMs)));
        Lines.Add(FString::Printf(TEXT("馊：持续 %s。期间受到的治疗减少 %s、新加的护盾减少 %s，且每秒受到 %s + %s 技能强度伤害（每 %s 跳一次）。由技能挂上的馊，每秒伤害不低于该技能伤害的 %s。"),
            *HudSeconds(E.RotMs),*HudPercent(E.RotHealCutBp),*HudPercent(FMath::Max(E.RotShieldCutBp,E.RotHealCutBp)),*HudPoints(E.RotPerSecP2),*HudPercent(E.RotAPRatioPerSecBp),*HudSeconds(E.RotTickMs),
            *HudPercent(E.RotSkillRatioPerSecBp)));
        Lines.Add(FString::Printf(TEXT("R = %s + %s ×（等级 − 1）+ %s 技能强度（麻和元素反应的基准伤害）。由技能挂上的元素，其 R 不低于该技能伤害的 %s（按施法时含等级和构筑牌加成的技能伤害算，不含其他增伤与抗性）。"),
            *HudPoints(P.ReactionBaseP2),*HudPoints(P.ReactionPerLevelP2),*HudPercent(P.ReactionAPRatioBp),*HudPercent(E.ElementSkillRatioBp)));
        break;
    }
    case ERulesTab::Reactions:
        for(int32 Index=1;Index<UE_ARRAY_COUNT(LDTerms::ReactionNames);++Index)
        {
            const FString Name=LDTerms::ReactionNames[Index];
            if(!Name.IsEmpty()){Lines.Add(Name+TEXT("：")+LDTerms::ReactionRules[Index]);}
        }
        break;
    case ERulesTab::Stats:
        if(!Content){Lines.Add(TEXT("内容数据同步中"));break;}
        for(int32 Stat=0;Stat<LDMilestones::StatCount;++Stat)
        {
            for(int32 Tier=1;Tier<=LDMilestones::TopTier;++Tier)
            {
                const FString Rule=MilestoneRule(Content->Parameters,ELDMilestoneStat(Stat),Tier);
                if(!Rule.IsEmpty()){Lines.Add(MilestoneName(ELDMilestoneStat(Stat),Tier)+TEXT("：")+Rule);}
            }
        }
        break;
    case ERulesTab::Final:
        Lines={TEXT("喷满拿章：站在地盘圈里各自累计喷漆进度，人多也不会变慢；吃硬控、离圈或阵亡时，进度退回到最近越过的进度档。最先喷满的人拿走徽章并获得一层护盾，其他人进度清零，地盘暂时关闭直到这枚徽章消失。"),
            TEXT("送到栈桥：带章站进栈桥尽头的圈，读条结束就交成一枚。阵亡或被掏兜会掉章，谁捡到谁就能送。"),
            TEXT("胜负规则：徽章从喷满开始计时，超时自动作废。率先交满目标枚数的人获胜；时间到还没人交满，依次比交章数、谁先交到、喷满次数。")};
        if(Content&&Content->Parameters.TurfSprayPointCap>0&&Content->Parameters.TurfSprayPoints>0)
        {
            Lines[0]=FString::Printf(TEXT("喷满拿章：站在地盘圈里各自累计喷漆进度，人多也不会变慢；吃硬控、离圈或阵亡时，进度退回到最近越过的进度档。最先喷满的人拿走徽章并获得一层护盾（每人前 %lld 次喷满各 +%lld 属性点），其他人进度清零，地盘暂时关闭直到这枚徽章消失。"),
                Content->Parameters.TurfSprayPointCap,Content->Parameters.TurfSprayPoints);
        }
        if(Content&&Content->Parameters.TurfWinScore>0&&Content->Parameters.TurfEmblemLifeMs>0)
        {
            Lines[2]=FString::Printf(TEXT("胜负规则：徽章从喷满起 %s后自动作废。率先交满 %lld 枚的人获胜；时间到还没人交满，依次比交章数、谁先交到、喷满次数。"),
                *HudSeconds(Content->Parameters.TurfEmblemLifeMs),Content->Parameters.TurfWinScore);
        }
        Lines.Add(TEXT("拦住对手：进交章圈就能暂停对手的读条。你离开后，如果圈里没有别人，对手会接着读。想让他从头读，就把他推出圈，或让他眩晕。只击退、没出圈不算打断。「盾在人在」生效时，眩晕也打不断。"));
        if(Content&&Content->Parameters.TurfDeliverKillAdvanceMs>0)
        {
            Lines.Add(FString::Printf(TEXT("击杀破局：读条中（含被暂停）亲手击倒圈里的对手，或把圈里的对手推出、拉出圈，读条每次推进 %s；读满时圈里没人就当场交章。"),
                *HudSeconds(Content->Parameters.TurfDeliverKillAdvanceMs)));
        }
        Lines.Add(TEXT("终局构筑：进入终局会另开一轮商店；无论活着还是在等复活，都可以随时换技能投送、调整构筑、洗点和买牌。"));
        // FL-10: rewards the final field no longer pays, and what a kill gives instead.
        if(Content&&Content->Parameters.ShowdownKillPoints>0)
        {
            Lines.Add(FString::Printf(TEXT("终局奖励：击杀和助攻照常按份额给%s，还能继续升级；已满级的击杀者改为 +%lld 属性点、已满级的助攻者 +%lld 属性点。击杀者并立即回复 %s 最大生命和 %s 劲。"),
                LDTerms::Experience,Content->Parameters.ShowdownKillPoints,Content->Parameters.AssistPoints,
                *HudPercent(Content->Parameters.ShowdownKillHealMaxHPBp),*HudPoints(Content->Parameters.ShowdownKillMomentumP2)));
        }
        else
        {
            Lines.Add(Content?FString::Printf(TEXT("终局奖励：击杀和助攻照常按份额给%s，还能继续升级；击杀者并立即回复 %s 最大生命和 %s 劲。"),LDTerms::Experience,
                    *HudPercent(Content->Parameters.ShowdownKillHealMaxHPBp),*HudPoints(Content->Parameters.ShowdownKillMomentumP2))
                :FString::Printf(TEXT("终局奖励：击杀和助攻照常按份额给%s。"),LDTerms::Experience));
        }
        break;
    default: break;
    }
    return Lines;
}
LDHUD::FAttributeRowView LDHUD::AttributeRow(const FLDCombatAttributeRowView& Row,const FLDDemoContentDefinitions* Content)
{
    static const FString Names[]={LDTerms::MaxHealth(),LDTerms::AttackDamage,LDTerms::AbilityPower,LDTerms::Resist,
        LDTerms::AttackSpeed,LDTerms::MoveSpeed,TEXT("攻击距离"),LDTerms::HealthRegen(),LDTerms::MomentumRegen(),LDTerms::CritChance(),LDTerms::Haste};
    static const TCHAR* Units[]={TEXT(""),TEXT(""),TEXT(""),TEXT(""),TEXT(" 次/分钟"),TEXT(" 米/秒"),TEXT(" 米"),TEXT("/秒"),TEXT("/秒"),TEXT(""),TEXT("")};
    static const TCHAR* Glyphs[]={TEXT("血"),TEXT("攻"),TEXT("技"),TEXT("抗"),TEXT("速"),TEXT("移"),TEXT("距"),TEXT("回"),TEXT("劲"),TEXT("暴"),TEXT("急")};
    static_assert(UE_ARRAY_COUNT(Names)==int32(ELDProjectedAttribute::Count)&&UE_ARRAY_COUNT(Units)==int32(ELDProjectedAttribute::Count)
        &&UE_ARRAY_COUNT(Glyphs)==int32(ELDProjectedAttribute::Count),"One name, unit and glyph per projected attribute.");
    FAttributeRowView View;
    if(Row.Attribute>=UE_ARRAY_COUNT(Names)){View.Name=FString::Printf(TEXT("未知属性 #%d"),Row.Attribute);View.Glyph=TEXT("?");View.Value=View.Final=TEXT("—");return View;}
    View.Name=Names[Row.Attribute];View.Glyph=Glyphs[Row.Attribute];View.bClamped=Row.bClamped;
    const ELDProjectedAttribute Attribute=static_cast<ELDProjectedAttribute>(Row.Attribute);
    const bool bRatio=Attribute==ELDProjectedAttribute::CritChance;
    // Attack speed reads as whole basic attacks per minute (2026-11-13 user feedback, #85); the rule value stays attacks per second.
    const bool bPerMinute=Attribute==ELDProjectedAttribute::AttackSpeed;
    // Lengths and move speed read in metres (the rules keep centimetres).
    const bool bMeters=Attribute==ELDProjectedAttribute::AttackRange||Attribute==ELDProjectedAttribute::MoveSpeed;
    auto Value=[bRatio,bPerMinute,bMeters](const FLDDemoRational& V)
    {
        if(V.Denominator<=0){return FString(TEXT("?"));}
        const double D=double(V.Numerator)/double(V.Denominator)/(bMeters?100.:1.);
        if(bPerMinute){return FString::FromInt(FMath::RoundToInt(D*60.));}
        return bRatio?HudDecimal(D*100.)+TEXT("%"):HudDecimal(D);
    };
    View.Value=Value(Row.Final);
    View.Final=View.Value+Units[Row.Attribute];
    if(Attribute==ELDProjectedAttribute::CooldownHaste&&Row.Final.Denominator>0)
    {
        // Haste reads as the cooldown reduction it gives (FORMULA.CooldownMs over FORMULA.HasteScale); the popup keeps the haste
        // points. Without the catalog only the points are known.
        const double H=FMath::Max(0.,double(Row.Final.Numerator)/double(Row.Final.Denominator));
        const FString Points=FString(LDTerms::Haste)+TEXT(" ")+HudDecimal(H);
        const FString Cut=Content?HudCooldownCut(int64(FMath::FloorToDouble(H*100.+1e-9)),Content->Formulas.HasteScaleP2):FString();
        View.Value=Cut.IsEmpty()?Points:Cut;
        View.Final=Cut.IsEmpty()?Points:TEXT("冷却缩减 ")+Cut+TEXT("（")+Points+TEXT("）");
    }
    if(Row.bClamped){View.Final+=TEXT("（已达上下限）");}
    View.Breakdown=TEXT("基础 ")+Value(Row.Base)+TEXT(" · 等级 ")+Value(Row.Level)+TEXT(" · 属性点 ")+Value(Row.Choices);
    // The installed cards' flat term (their stat points, Y13, grow cards).
    if(Row.Cards.Denominator>0&&Row.Cards.Numerator!=0){View.Breakdown+=TEXT(" · 牌 ")+Value(Row.Cards);}
    if(Row.PercentBonus.Denominator>0&&Row.PercentBonus.Numerator!=0)
    {View.Breakdown+=TEXT(" · 百分比 +")+HudDecimal(100.*double(Row.PercentBonus.Numerator)/double(Row.PercentBonus.Denominator))+TEXT("%");}
    if(Row.Dev.Denominator>0&&Row.Dev.Numerator!=0){View.Breakdown+=TEXT(" · 测试 +")+Value(Row.Dev);}
    if(Row.DevPercent.Denominator>0&&Row.DevPercent.Numerator!=0)
    {View.Breakdown+=TEXT(" · 测试百分比 +")+HudDecimal(100.*double(Row.DevPercent.Numerator)/double(Row.DevPercent.Denominator))+TEXT("%");}
    if(Row.Temporary.Denominator>0&&Row.Temporary.Numerator!=0){View.Breakdown+=TEXT(" · 临时 +")+Value(Row.Temporary);}
    if(Row.TemporaryPercent.Denominator>0&&Row.TemporaryPercent.Numerator!=0)
    {
        const double Percent=100.*double(Row.TemporaryPercent.Numerator)/double(Row.TemporaryPercent.Denominator);
        View.Breakdown+=TEXT(" · 临时百分比 ")+FString(Percent>0?TEXT("+"):TEXT(""))+HudDecimal(Percent)+TEXT("%");
    }
    return View;
}
TArray<uint8> LDHUD::AttributeViewOrder()
{
    using A=ELDProjectedAttribute;
    return {uint8(A::AD),uint8(A::AP),uint8(A::Resist),uint8(A::AttackSpeed),uint8(A::MoveSpeed),
        uint8(A::AttackRange),uint8(A::CritChance),uint8(A::CooldownHaste)};
}
namespace
{
double HudValue(const FLDDemoRational& Value){return Value.ToDouble();}
// What granted a temporary bonus, by its display name (天降外卖 for the airdrop's speed); a generic word for anything else.
FString HudTemporaryName(const FLDDemoContentDefinitions* Content,FName Source)
{
    if(Source==FName(TEXT("airdrop_move_speed"))){return LDTerms::Airdrop;}
    const FString Id=Source.ToString();
    return !Source.IsNone()&&Content&&Content->FindDisplay(Id)?LDHUD::ContentName(Content,Id):FString(TEXT("临时加成"));
}
// A bonus's amount without its attribute name ("+20", "+20%", "+0.5 米").
FString HudBonusAmount(const FLDDemoStatBonus& Bonus)
{
    return LDHUD::StatLine(Bonus).Mid(HudBonusStatName(Bonus.Stat).Len()).TrimStart();
}
FString HudWholeSeconds(int64 Ms){return FString::Printf(TEXT("%lld"),FMath::Max<int64>(1,(Ms+999)/1000));}
}
bool LDHUD::PermanentProjection(const FLDDemoContentSnapshot& Content,const FLDProgressionView& View,const FLDCombatOwnerView* Combat,
    FLDAttributeProjection& Out)
{
    if(!View.bValid){return false;}
    const FLDDemoContentDefinitions& Definitions=Content.Get();
    // As StatHoverPreview projects the own build: the view's points (a row without points is no allocation), Combat's DEV
    // layer and grow-card growth.
    FLDProgressionView Own=View;
    Own.StatPoints.RemoveAll([](const FLDStatPointsView& Entry){return Entry.Points<=0;});
    FLDBuildProjectionInput In=LDProgression::CombatProjectionInput(&Definitions,LDProgression::BuildFromView(Definitions,Own));
    if(Combat){In.DevBonuses=Combat->PreviewDevBonuses;In.CardGrowth=Combat->CardGrowth;}
    const FLDAttributeProjectionResult Projected=LDCombatSourceRules::ProjectBuildInput(In,Content);
    if(!Projected.IsSuccess()||Projected.Value->Contributions.Num()!=int32(ELDProjectedAttribute::Count)){return false;}
    Out=Projected.Value.GetValue();
    return true;
}
TArray<FLDCombatAttributeRowView> LDHUD::PermanentAttributes(const FLDDemoContentSnapshot& Content,const FLDProgressionView& View,
    const FLDCombatOwnerView* Combat)
{
    TArray<FLDCombatAttributeRowView> Rows;
    FLDAttributeProjection Projection;
    if(!PermanentProjection(Content,View,Combat,Projection)){return Rows;}
    for(const FLDAttributeContributions& Each:Projection.Contributions)
    {
        FLDCombatAttributeRowView& Row=Rows.AddDefaulted_GetRef();
        Row.Attribute=uint8(Each.Attribute);Row.Base=Each.Base;Row.Level=Each.LevelGrowth.Flat;Row.Choices=Each.PermanentChoices.Flat;
        Row.Cards=Each.Cards.Flat;Row.Dev=Each.Dev.Flat;Row.DevPercent=Each.Dev.AdditiveRatio;Row.Final=Each.Final;Row.bClamped=Each.bClamped;
    }
    return Rows;
}
TArray<LDHUD::FTemporaryView> LDHUD::TemporaryViews(const FLDDemoContentDefinitions* Content,const FLDCombatOwnerView& Combat,int64 NowMs)
{
    TArray<FTemporaryView> Out;
    const int64 At=NowMs>=0?NowMs:Combat.AsOfMs;
    for(const FLDCombatPreviewBonus& Bonus:Combat.PreviewBonuses)
    {
        if(Bonus.ExpiresAtMs<=At||Bonus.Stats.IsEmpty()){continue;}
        FTemporaryView& Row=Out.AddDefaulted_GetRef();
        Row.Name=HudTemporaryName(Content,Bonus.SourceDefinition);
        TArray<FString> Parts;
        for(const FLDDemoStatBonus& Stat:Bonus.Stats){Parts.Add(StatLine(Stat));}
        Row.Effect=FString::Join(Parts,TEXT("、"));
        Row.LeftMs=Bonus.ExpiresAtMs-At;
        Row.Attribute=uint8(LDAttributeProjection::BonusAttribute(Bonus.Stats[0].Stat));
    }
    // The strongest live slow of each kind (LDTactical::StrongestSlowBp), with the time its row has left.
    const auto Slow=[&](const TArray<FLDCombatPreviewSlow>& Rows,ELDProjectedAttribute Attribute,const TCHAR* What)
    {
        TArray<FLDCombatSlow> Slows;
        for(const FLDCombatPreviewSlow& Each:Rows){FLDCombatSlow& S=Slows.AddDefaulted_GetRef();S.RatioBp=Each.RatioBp;S.ExpiresAtMs=Each.ExpiresAtMs;}
        const int64 Bp=LDTactical::StrongestSlowBp(Slows,At);
        if(Bp<=0){return;}
        int64 Until=At;
        for(const FLDCombatPreviewSlow& Each:Rows){if(Each.RatioBp==Bp){Until=FMath::Max(Until,Each.ExpiresAtMs);}}
        FTemporaryView& Row=Out.AddDefaulted_GetRef();
        Row.Name=LDTerms::Slow;Row.Effect=FString::Printf(TEXT("%s −%s"),What,*HudPercent(Bp));
        Row.LeftMs=Until-At;Row.Attribute=uint8(Attribute);Row.bSlow=true;
    };
    Slow(Combat.PreviewMoveSlows,ELDProjectedAttribute::MoveSpeed,LDTerms::MoveSpeed);
    Slow(Combat.PreviewAttackSlows,ELDProjectedAttribute::AttackSpeed,LDTerms::AttackSpeed);
    return Out;
}
LDHUD::FStatSheet LDHUD::StatSheet(const FLDDemoContentSnapshot& Content,const FLDProgressionView& View,const FLDCombatOwnerView* Combat,
    const TArray<FLDCombatAttributeRowView>& Current,int64 NowMs)
{
    FStatSheet Sheet;
    FLDAttributeProjection Projection;
    if(!PermanentProjection(Content,View,Combat,Projection)){return Sheet;}
    const FLDDemoContentDefinitions& Definitions=Content.Get();
    const FLDDemoContentParameters& P=Definitions.Parameters;
    Sheet.bValid=true;
    if(Combat){Sheet.Temporary=TemporaryViews(&Definitions,*Combat,NowMs);}
    const int64 At=NowMs>=0?NowMs:Combat?Combat->AsOfMs:0;
    using A=ELDProjectedAttribute;
    struct FPlace{A Attribute;uint8 Group;ECardInk Ink;};
    static const FPlace Order[]={
        {A::MaxHP,0,ECardInk::Health},
        {A::HPRegen,0,ECardInk::Health},
        {A::Resist,0,ECardInk::Resist},
        {A::AD,1,ECardInk::AttackDamage},
        {A::AP,1,ECardInk::AbilityPower},
        {A::CritChance,1,ECardInk::Crit},
        {A::AttackSpeed,1,ECardInk::AttackSpeed},
        {A::AttackRange,1,ECardInk::AttackDamage},
        {A::MoveSpeed,2,ECardInk::MoveSpeed},
        {A::CooldownHaste,2,ECardInk::Haste},
        {A::MomentumRegen,2,ECardInk::Haste}};
    const TArray<const FLDDemoStatDefinition*> StatDefs=Definitions.StatsInDesignOrder();
    const auto Signed=[](double Value){return FString(Value<0.?TEXT("−"):TEXT("+"))+HudDecimal(FMath::Abs(Value));};
    for(const FPlace& Place:Order)
    {
        const FLDAttributeContributions& Terms=Projection.Contributions[int32(Place.Attribute)];
        FStatSheetRow& Row=Sheet.Rows.AddDefaulted_GetRef();
        Row.Attribute=uint8(Place.Attribute);Row.Group=Place.Group;Row.Ink=Place.Ink;
        {FLDCombatAttributeRowView Named;Named.Attribute=Row.Attribute;Row.Name=Place.Attribute==A::CooldownHaste?FString(TEXT("冷却缩减")):AttributeRow(Named).Name;}
        // The shown unit: crit in percent, attack speed per minute, lengths and speeds in metres.
        const double Scale=Place.Attribute==A::CritChance?100.:Place.Attribute==A::AttackSpeed?60.:Place.Attribute==A::AttackRange||Place.Attribute==A::MoveSpeed?.01:1.;
        Row.Unit=Place.Attribute==A::HPRegen||Place.Attribute==A::MomentumRegen?TEXT("/秒"):Place.Attribute==A::AttackSpeed?TEXT("次/分钟")
            :Place.Attribute==A::AttackRange?TEXT("米"):Place.Attribute==A::MoveSpeed?TEXT("米/秒"):TEXT("");
        // Segments: the base, then each source's flat term plus its ratio over the whole flat sum; they add up to the unclamped
        // value and scale down (or up) to a clamped one.
        const FLDAttributeTerms* Sources[]={&Terms.LevelGrowth,&Terms.PermanentChoices,&Terms.Cards,&Terms.Dev};
        const EStatSource Kinds[]={EStatSource::Level,EStatSource::Points,EStatSource::Cards,EStatSource::Dev};
        double Flat=HudValue(Terms.Base),Ratio=0.;
        for(const FLDAttributeTerms* Each:Sources){Flat+=HudValue(Each->Flat);Ratio+=HudValue(Each->AdditiveRatio);}
        // Max HP's level amp (STAT.MaxHP.LevelAmpPerLevel) multiplies the whole sum before the bounds.
        const double LevelAmp=Place.Attribute==A::MaxHP&&View.Level>1
            ?1.+double(FMath::Max<int64>(P.MaxHPLevelAmpBp,0))/10000.*double(View.Level-1):1.;
        const double SegmentSum=Flat*(1.+Ratio),Unclamped=SegmentSum*LevelAmp;
        Row.Permanent=HudValue(Terms.Final);Row.bClamped=Terms.bClamped;
        Row.Segments[int32(EStatSource::Base)]=HudValue(Terms.Base);
        for(int32 Index=0;Index<UE_ARRAY_COUNT(Sources);++Index)
        {Row.Segments[int32(Kinds[Index])]=HudValue(Sources[Index]->Flat)+Flat*HudValue(Sources[Index]->AdditiveRatio);}
        if(Row.bClamped)
        {
            if(SegmentSum>0.){for(int32 Index=0;Index<int32(EStatSource::Temporary);++Index){Row.Segments[Index]*=Row.Permanent/SegmentSum;}}
            else{for(double& Each:Row.Segments){Each=0.;}Row.Segments[int32(EStatSource::Base)]=Row.Permanent;}
        }
        // Max HP's level amp (STAT.MaxHP.LevelAmpPerLevel) multiplies the whole sum: its extra is level growth.
        else if(Place.Attribute==A::MaxHP){Row.Segments[int32(EStatSource::Level)]+=Row.Permanent-SegmentSum;}
        const FLDCombatAttributeRowView* Now=Current.FindByPredicate([&Row](const FLDCombatAttributeRowView& Each){return Each.Attribute==Row.Attribute;});
        const FLDDemoRational NowValue=Now&&Now->Final.Denominator>0?Now->Final:Terms.Final;
        Row.Current=HudValue(NowValue);
        Row.bTemporary=!FMath::IsNearlyEqual(Row.Current,Row.Permanent,1e-9*FMath::Max(1.,FMath::Abs(Row.Permanent)));
        Row.Segments[int32(EStatSource::Temporary)]=Row.bTemporary?Row.Current-Row.Permanent:0.;
        for(double& Each:Row.Segments){Each*=Scale;}
        Row.Permanent*=Scale;Row.Current*=Scale;
        // A value as shown with its dim line: the cut a haste gives, the reduction a resistance gives, an attack interval.
        const auto Describe=[&](const FLDDemoRational& Value,double Shown,FString& Text,FString& Sub)
        {
            Text=HudDecimal(Shown);
            switch(Place.Attribute)
            {
            case A::Resist:
            {
                const double Points=FMath::Max(0.,Shown),ScalePoints=double(Definitions.Formulas.ResistanceScaleP2)/100.;
                if(ScalePoints>0.){Sub=FString::Printf(TEXT("受到伤害 −%d%%"),int32(FMath::RoundToInt(100.*Points/(ScalePoints+Points))));}
                break;
            }
            case A::CritChance:
                Text+=TEXT("%");
                Sub=FString::Printf(TEXT("%s伤害 ×%s"),LDTerms::Crit,*HudDecimal(double(P.CritMultiplierBp)/10000.));
                break;
            case A::AttackSpeed:
            {
                FLDBasicTimingInput Timing;Timing.BaseAttackSpeed=P.AttackSpeed.Base;Timing.CurrentAttackSpeed=Value;Timing.BaseWindupMs=P.BasicAttackWindupMs;
                const FLDBasicTimingResult Basic=LDTactical::EvaluateBasicTiming(Timing,Content);
                // PV-03: the basic attack's interval and its windup at this speed (the same timing the authority evaluates).
                if(Basic.IsSuccess())
                {
                    Sub=FString::Printf(TEXT("间隔 %s 秒 · 前摇 %s 秒"),*HudDecimal(double(Basic.Value->IntervalMs)/1000.),
                        *HudDecimal(double(Basic.Value->WindupMs)/1000.));
                }
                break;
            }
            case A::CooldownHaste:
            {
                const int64 HasteP2=Value.Denominator>0&&Value.Numerator>=0&&Value.Numerator<=MAX_int64/100?Value.Numerator*100/Value.Denominator:0;
                const FString Cut=HudCooldownCut(HasteP2,Definitions.Formulas.HasteScaleP2);
                if(!Cut.IsEmpty()){Text=Cut;}
                Sub=FString(LDTerms::Haste)+TEXT(" ")+HudPoints(HasteP2);
                break;
            }
            default: break;
            }
        };
        Describe(Terms.Final,Row.Permanent,Row.PermanentText,Row.PermanentSub);
        Describe(NowValue,Row.Current,Row.CurrentText,Row.CurrentSub);
        // The popover's waterfall: each nonzero source with its flat and percent terms in the shown unit.
        const auto TermText=[&](const FLDAttributeTerms& Each)
        {
            TArray<FString> Parts;
            if(const double V=HudValue(Each.Flat)*Scale;FMath::Abs(V)>1e-9){Parts.Add(Signed(V)+(Place.Attribute==A::CritChance?TEXT("%"):TEXT("")));}
            if(const double R=HudValue(Each.AdditiveRatio)*100.;FMath::Abs(R)>1e-9){Parts.Add(Signed(R)+TEXT("%"));}
            return FString::Join(Parts,TEXT(" · "));
        };
        Row.Steps.Add({EStatSource::Base,TEXT("基础"),HudDecimal(HudValue(Terms.Base)*Scale)});
        if(const FString Level=TermText(Terms.LevelGrowth);!Level.IsEmpty()){Row.Steps.Add({EStatSource::Level,FString::Printf(TEXT("等级 Lv%d"),int32(View.Level)),Level});}
        if(const FString Points=TermText(Terms.PermanentChoices);!Points.IsEmpty())
        {
            // Which stats' points feed it: "力道 6 × 3.6".
            TArray<FString> Named;
            for(const FLDDemoStatDefinition* Stat:StatDefs)
            {
                const int32 Count=StatPointsOf(View,FName(*Stat->Id));
                const FLDDemoStatBonus* Bonus=Count>0?Stat->PerPoint.FindByPredicate([&Place](const FLDDemoStatBonus& Each){return LDAttributeProjection::BonusAttribute(Each.Stat)==Place.Attribute;}):nullptr;
                if(Bonus){Named.Add(FString::Printf(TEXT("%s %d × %s"),*ContentName(&Definitions,Stat->Id),Count,*HudBonusAmount(*Bonus).Replace(TEXT("+"),TEXT(""))));}
            }
            Row.Steps.Add({EStatSource::Points,Named.IsEmpty()?FString(TEXT("加点")):TEXT("加点 ")+FString::Join(Named,TEXT("、")),Points});
        }
        if(const FString Cards=TermText(Terms.Cards);!Cards.IsEmpty())
        {
            // The installed cards' stat points that feed it ("力道 +1 点"); Y13 and grow cards stay in the term unnamed.
            TMap<FString,int32> PerStat;
            for(const FLDCardInstanceView& Card:View.Cards)
            {
                if(!Card.IsInstalled()){continue;}
                const FString StatId=CardStatId(&Definitions,Card.DefinitionId);
                const FLDDemoStatDefinition* const* Stat=StatId.IsEmpty()?nullptr:StatDefs.FindByPredicate([&StatId](const FLDDemoStatDefinition* Each){return Each->Id==StatId;});
                if(Stat&&(*Stat)->PerPoint.ContainsByPredicate([&Place](const FLDDemoStatBonus& Each){return LDAttributeProjection::BonusAttribute(Each.Stat)==Place.Attribute;}))
                {++PerStat.FindOrAdd(ContentName(&Definitions,StatId));}
            }
            TArray<FString> Named;
            for(const TPair<FString,int32>& Each:PerStat){Named.Add(FString::Printf(TEXT("%s +%d 属性点"),*Each.Key,Each.Value));}
            Row.Steps.Add({EStatSource::Cards,Named.IsEmpty()?FString(TEXT("牌")):TEXT("牌 ")+FString::Join(Named,TEXT("、")),Cards});
        }
        if(const FString Dev=TermText(Terms.Dev);!Dev.IsEmpty()){Row.Steps.Add({EStatSource::Dev,TEXT("测试"),Dev});}
        {
            const FString Bound=Row.bClamped?FString::Printf(TEXT("（已到%s %s）"),Unclamped*Scale>Row.Permanent?TEXT("上限"):TEXT("下限"),*Row.PermanentText)
                :FString();
            FStatSheetStep Total;Total.Source=EStatSource::Base;Total.Label=TEXT("永久")+Bound;Total.Value=Row.PermanentText;Total.bTotal=true;
            Row.Steps.Add(Total);
        }
        if(Row.bTemporary)
        {
            // Each named source of this attribute with its own amount and time; a term without a source (a slow, a low-health
            // bonus) as the difference itself.
            bool bNamed=false;
            if(Combat)
            {
                for(const FLDCombatPreviewBonus& Bonus:Combat->PreviewBonuses)
                {
                    if(Bonus.ExpiresAtMs<=At){continue;}
                    for(const FLDDemoStatBonus& Stat:Bonus.Stats)
                    {
                        if(LDAttributeProjection::BonusAttribute(Stat.Stat)!=Place.Attribute){continue;}
                        Row.Steps.Add({EStatSource::Temporary,FString::Printf(TEXT("临时 %s · %s 秒后消失"),*HudTemporaryName(&Definitions,Bonus.SourceDefinition),
                            *HudWholeSeconds(Bonus.ExpiresAtMs-At)),HudBonusAmount(Stat)});
                        bNamed=true;
                    }
                }
            }
            for(const FTemporaryView& Each:Sheet.Temporary)
            {
                if(Each.bSlow&&Each.Attribute==Row.Attribute)
                {Row.Steps.Add({EStatSource::Temporary,FString::Printf(TEXT("临时 %s · %s 秒后消失"),*Each.Name,*HudWholeSeconds(Each.LeftMs)),Each.Effect.Mid(Each.Effect.Find(TEXT(" "))+1)});bNamed=true;}
            }
            if(!bNamed){Row.Steps.Add({EStatSource::Temporary,TEXT("临时加成"),Signed(Row.Current-Row.Permanent)});}
            FStatSheetStep Total;Total.Source=EStatSource::Temporary;Total.Label=TEXT("现在");Total.Value=Row.CurrentText;Total.bTotal=true;
            Row.Steps.Add(Total);
        }
        // The catalog bounds in the shown unit.
        const FString UnitTail=Row.Unit.IsEmpty()?FString():TEXT(" ")+Row.Unit;
        const auto Range=[&](double Low,double High){return FString::Printf(TEXT("范围 %s–%s%s"),*HudDecimal(Low*Scale),*HudDecimal(High*Scale),*UnitTail);};
        switch(Place.Attribute)
        {
        case A::MaxHP: Row.Note=Range(double(P.MaxHP.MinP2)/100.,double(P.MaxHP.MaxP2)/100.);break;
        case A::AD: Row.Note=Range(double(P.AD.MinP2)/100.,double(P.AD.MaxP2)/100.);break;
        case A::AP: Row.Note=Range(double(P.AP.MinP2)/100.,double(P.AP.MaxP2)/100.);break;
        case A::Resist:
        {
            Row.Note=Range(double(P.Resist.MinP2)/100.,double(P.Resist.MaxP2)/100.)+FString::Printf(TEXT(" · 减伤 = %s ÷ (%s + %s)"),LDTerms::Resist,
                *HudPoints(Definitions.Formulas.ResistanceScaleP2),LDTerms::Resist);
            // The cut the current resistance gives, as the row's own figure reads it (LDTactical::EvaluateDamage's scale).
            const double ResistNow=FMath::Max(0.,Row.Current),ResistScale=double(Definitions.Formulas.ResistanceScaleP2)/100.;
            if(ResistScale>0.){Row.Note+=FString::Printf(TEXT("，现在 %d%%"),int32(FMath::RoundToInt(100.*ResistNow/(ResistScale+ResistNow))));}
            break;
        }
        case A::HPRegen: Row.Note=Range(HudValue(P.HPRegen.Min),HudValue(P.HPRegen.Max));break;
        case A::AttackSpeed:
            Row.Note=Range(HudValue(P.AttackSpeed.Min),HudValue(P.AttackSpeed.Max));
            {
                FLDBasicTimingInput Timing;Timing.BaseAttackSpeed=P.AttackSpeed.Base;Timing.CurrentAttackSpeed=NowValue;Timing.BaseWindupMs=P.BasicAttackWindupMs;
                const FLDBasicTimingResult Basic=LDTactical::EvaluateBasicTiming(Timing,Content);
                if(Basic.IsSuccess()){Row.Note+=FString::Printf(TEXT(" · 前摇 %s 秒"),*HudDecimal(double(Basic.Value->WindupMs)/1000.));}
            }
            break;
        case A::MoveSpeed: Row.Note=Range(HudValue(P.MoveSpeedCmPerSec.Min),HudValue(P.MoveSpeedCmPerSec.Max));break;
        case A::AttackRange: Row.Note=Range(HudValue(P.AttackRangeCm.Min),HudValue(P.AttackRangeCm.Max));break;
        case A::CooldownHaste:
        {
            Row.Note=FString::Printf(TEXT("%s上限 %s"),LDTerms::Haste,*HudPoints(P.CooldownHasteMaxP2));
            // LDTactical::CooldownDurationMs: cooldown x scale / (scale + haste); the cut the current haste gives.
            const int64 HasteNowP2=NowValue.Denominator>0&&NowValue.Numerator>=0&&NowValue.Numerator<=MAX_int64/100?NowValue.Numerator*100/NowValue.Denominator:0;
            const FString CutNow=HudCooldownCut(HasteNowP2,Definitions.Formulas.HasteScaleP2);
            if(!CutNow.IsEmpty())
            {
                Row.Note+=FString::Printf(TEXT(" · 冷却 = 原冷却 × %s ÷ (%s + %s)，现在 −%s"),*HudPoints(Definitions.Formulas.HasteScaleP2),
                    *HudPoints(Definitions.Formulas.HasteScaleP2),LDTerms::Haste,*CutNow);
            }
            break;
        }
        case A::MomentumRegen: Row.Note=Range(0.,double(P.Momentum.MaxP2)/100.);break;
        default: break;
        }
    }
    // Lifesteal and thorns: rows only while installed cards provide them, each share with the condition the authority applies
    // (ALDCombatDirector: SnapshotOnHit and ApplyHit for basics, ResolveCardsOnHit for skills, crit heals and the reflection).
    {
        const auto Collect=[&Projection,&Content](ELDDemoEffectOp Op)
        {
            TArray<FLDPassiveEffectRef> Out;FString Error;
            if(!LDCombatSourceRules::CollectCardEffects(Projection,Op,&Content,Out,Error)){Out.Reset();}
            return Out;
        };
        const auto SumBp=[](const TArray<FLDPassiveEffectRef>& Refs){int64 Bp=0;for(const FLDPassiveEffectRef& Ref:Refs){Bp+=FMath::Max<int64>(Ref.Effect.RatioBp,0);}return Bp;};
        const auto CardName=[&Definitions](const FLDPassiveEffectRef& Ref){return ContentName(&Definitions,Ref.Key.ToString());};
        int32 InsertAt=0;
        while(Sheet.Rows.IsValidIndex(InsertAt)&&Sheet.Rows[InsertAt].Group==0){++InsertAt;}
        const auto AddExtra=[&Sheet,&InsertAt](EStatExtra Extra,const TCHAR* Name,ECardInk Ink,double Shown)
        {
            FStatSheetRow& Row=Sheet.Rows.InsertDefaulted_GetRef(InsertAt++);
            Row.Attribute=uint8(ELDProjectedAttribute::Count);Row.Extra=Extra;Row.Group=0;Row.Name=Name;Row.Ink=Ink;
            Row.Permanent=Row.Current=Shown;Row.Segments[int32(EStatSource::Cards)]=Shown;Row.Unit=TEXT("");
            return &Row;
        };
        // 吸血: a basic heals by every Lifesteal card; a skill by the SkillLifesteal cards on it, plus the Lifesteal cards while
        // a LifestealSkills card is held; a critical hit by the CritHeal cards. Each share is of the health the hit took.
        const TArray<FLDPassiveEffectRef> Basics=Collect(ELDDemoEffectOp::Lifesteal),Extends=Collect(ELDDemoEffectOp::LifestealSkills),
            Crits=Collect(ELDDemoEffectOp::CritHeal);
        // A skill heals by the copies on that skill only (FLDPassiveEffectRef::Targets).
        TArray<FLDPassiveEffectRef> OnSkills=Collect(ELDDemoEffectOp::SkillLifesteal);
        OnSkills.RemoveAll([](const FLDPassiveEffectRef& Ref){return Ref.TargetKind!=ELDCardTargetKind::Skill;});
        const int64 BasicBp=SumBp(Basics),CritBp=SumBp(Crits);
        const bool bSkills=!Extends.IsEmpty()&&BasicBp>0;
        TMap<FName,int64> PerSkill;
        for(const FLDPassiveEffectRef& Ref:OnSkills){if(Ref.Effect.RatioBp>0){PerSkill.FindOrAdd(Ref.Active)+=Ref.Effect.RatioBp;}}
        struct FShare{int64 Bp;FString When;};
        TArray<FShare> Shares;
        for(const TPair<FName,int64>& Each:PerSkill)
        {Shares.Add({Each.Value+(bSkills?BasicBp:0),Each.Key.IsNone()?FString(TEXT("技能")):ContentName(&Definitions,Each.Key.ToString())});}
        if(bSkills){Shares.Add({BasicBp,PerSkill.IsEmpty()?FString(TEXT("技能")):FString(TEXT("其他技能"))});}
        if(BasicBp>0){Shares.Add({BasicBp,FString(LDTerms::BasicAttack)});}
        if(CritBp>0){Shares.Add({CritBp,FString(TEXT("暴击"))});}
        Shares.StableSort([](const FShare& L,const FShare& R){return L.Bp>R.Bp;});
        if(!Shares.IsEmpty())
        {
            FStatSheetRow& Row=*AddExtra(EStatExtra::Lifesteal,TEXT("吸血"),ECardInk::Health,double(Shares[0].Bp)/100.);
            TArray<FString> Parts;
            for(int32 Index=0;Index<Shares.Num();++Index)
            {Parts.Add(FString::Printf(TEXT("%s（%s）"),Index==0?TEXT(""):*HudPercent(Shares[Index].Bp),*Shares[Index].When));}
            Row.PermanentText=Row.CurrentText=HudPercent(Shares[0].Bp);
            Row.PermanentSub=Row.CurrentSub=FString::Join(Parts,TEXT(" · "));
            for(const FLDPassiveEffectRef& Ref:Basics)
            if(Ref.Effect.RatioBp>0){Row.Steps.Add({EStatSource::Cards,FString::Printf(TEXT("%s（%s%s）"),*CardName(Ref),LDTerms::BasicAttack,bSkills?TEXT("和技能"):TEXT("")),TEXT("+")+HudPercent(Ref.Effect.RatioBp)});}
            for(const FLDPassiveEffectRef& Ref:OnSkills)
            {
                const FString Skill=Ref.Active.IsNone()?FString(TEXT("技能")):ContentName(&Definitions,Ref.Active.ToString());
                Row.Steps.Add({EStatSource::Cards,FString::Printf(TEXT("%s（%s）"),*CardName(Ref),*Skill),TEXT("+")+HudPercent(Ref.Effect.RatioBp)});
            }
            for(const FLDPassiveEffectRef& Ref:Extends){Row.Steps.Add({EStatSource::Cards,CardName(Ref),BasicBp>0?TEXT("普攻吸血也算技能"):TEXT("还没有普攻吸血")});}
            for(const FLDPassiveEffectRef& Ref:Crits){Row.Steps.Add({EStatSource::Cards,FString::Printf(TEXT("%s（暴击）"),*CardName(Ref)),TEXT("+")+HudPercent(Ref.Effect.RatioBp)});}
            Row.Note=TEXT("按这一下打掉的生命回血；护盾挡掉的不算，反伤不回血");
        }
        // 反伤: a direct hit (no burn, tick, settle, rider or reflection) is reflected to its attacker by every Thorns card;
        // the IronHedgehog share per point of resistance counts once, the largest copy (only while a Thorns card reflects at all),
        // as the combat reflection does (ALDCombatDirector::OnCardHit).
        const TArray<FLDPassiveEffectRef> Thorns=Collect(ELDDemoEffectOp::Thorns),Hedgehogs=Collect(ELDDemoEffectOp::IronHedgehog);
        const FLDPassiveEffectRef* Hedgehog=nullptr;
        for(const FLDPassiveEffectRef& Ref:Hedgehogs){if(!Hedgehog||Ref.Effect.RatioBp>Hedgehog->Effect.RatioBp){Hedgehog=&Ref;}}
        const int64 ThornsBp=SumBp(Thorns),PerPointBp=Hedgehog?FMath::Max<int64>(Hedgehog->Effect.RatioBp,0):0;
        if(ThornsBp>0)
        {
            const int64 ResistPoints=FMath::Max<int64>(Projection.Final.ResistP2,0)/100;
            const int64 TotalBp=ThornsBp+PerPointBp*ResistPoints;
            FStatSheetRow& Row=*AddExtra(EStatExtra::Thorns,TEXT("反伤"),ECardInk::Resist,double(TotalBp)/100.);
            Row.PermanentText=Row.CurrentText=HudPercent(TotalBp);
            if(PerPointBp>0)
            {
                Row.PermanentSub=Row.CurrentSub=FString::Printf(TEXT("%s + %s/%s（%s %lld）"),*HudPercent(ThornsBp),*HudPercent(PerPointBp),
                    LDTerms::Resist,LDTerms::Resist,ResistPoints);
            }
            for(const FLDPassiveEffectRef& Ref:Thorns){Row.Steps.Add({EStatSource::Cards,CardName(Ref),TEXT("+")+HudPercent(Ref.Effect.RatioBp)});}
            if(Hedgehog)
            {Row.Steps.Add({EStatSource::Cards,FString::Printf(TEXT("%s（每点%s，多张只算一次）"),*CardName(*Hedgehog),LDTerms::Resist),TEXT("+")+HudPercent(PerPointBp)});}
            Row.Note=TEXT("按受到的直接伤害反给出手的人；持续伤害和反伤不再反");
        }
    }
    return Sheet;
}
FString LDHUD::GrowthReasonText(ELDGrowthReason Reason)
{
    switch(Reason)
    {
    case ELDGrowthReason::None: return FString();
    case ELDGrowthReason::InvalidRequest: return TEXT("请求无效");
    case ELDGrowthReason::OldMatch: return TEXT("已不是当前对局");
    case ELDGrowthReason::OldLife: return TEXT("已不是当前生命");
    case ELDGrowthReason::LifePhaseChanged: return TEXT("生死状态已变化");
    case ELDGrowthReason::LeftMatch: return TEXT("你已离开本局");
    case ELDGrowthReason::MatchClosed: return TEXT("对局已结束");
    case ELDGrowthReason::NotContender: return TEXT("不是本局参赛者");
    case ELDGrowthReason::CatalogMismatch: return TEXT("内容版本不一致");
    case ELDGrowthReason::NotAuthority: return TEXT("服务器不可用");
    case ELDGrowthReason::Dead: return LDTerms::Dead;
    case ELDGrowthReason::RequestConflict: return TEXT("请求冲突");
    case ELDGrowthReason::OutOfOrder: return TEXT("请求顺序错误");
    case ELDGrowthReason::ReceiptExpired: return TEXT("回执已过期");
    case ELDGrowthReason::RequestInFlight: return TEXT("上一个请求仍在处理中");
    case ELDGrowthReason::InvalidOption: return TEXT("该选项无效");
    case ELDGrowthReason::OfferGuardStale: return TEXT("内容已更新");
    case ELDGrowthReason::BuildStale: return TEXT("构筑已变化");
    case ELDGrowthReason::NotEnoughPoints: return TEXT("属性点不够");
    case ELDGrowthReason::PhaseClosed: return TEXT("现在不是成长时段");
    case ELDGrowthReason::BuildLocked: return TEXT("返回倒计时期间不能逛商店或洗点");
    case ELDGrowthReason::FieldBuild: return TEXT("休整、阵亡等待或终局可用");
    case ELDGrowthReason::BrawlFight: return TEXT("开打了，下个选牌时间再改");
    case ELDGrowthReason::NothingToRespec: return TEXT("还没加过点，不用洗");
    case ELDGrowthReason::NotRestWindow: return TEXT("休整或终局才能逛商店、洗点");
    case ELDGrowthReason::NotOwned: return TEXT("你没有这张牌");
    case ELDGrowthReason::AlreadyInstalled: return TEXT("这张牌已经装上了");
    case ELDGrowthReason::NotInstalled: return TEXT("这张牌还没有装上");
    case ELDGrowthReason::InvalidTarget: return TEXT("这张牌不能装在这里");
    case ELDGrowthReason::WorkshopFull: return LDTerms::WorkshopFullReason;
    case ELDGrowthReason::SlotFull: return LDTerms::SlotFullReason;
    case ELDGrowthReason::AmpFull: return LDTerms::AmpFullReason;
    case ELDGrowthReason::NoCardOffer: return TEXT("这组牌已经失效");
    case ELDGrowthReason::NoReroll: return TEXT("没有重抽次数了");
    case ELDGrowthReason::NotInOffer: return TEXT("这张牌不在这组里");
    case ELDGrowthReason::ShopSoldOut: return TEXT("这一格已经卖掉了");
    case ELDGrowthReason::ShopStale: return TEXT("货架已经换过了");
    case ELDGrowthReason::BuildCardLimit: return TEXT("本局的构筑牌已经买满了");
    case ELDGrowthReason::NothingToUndo: return TEXT("这一步已经撤回不了了");
    case ELDGrowthReason::NoShop: return TEXT("商店还没开张");
    case ELDGrowthReason::DataNotReady: return TEXT("数据尚未就绪");
    case ELDGrowthReason::StaleContext: return TEXT("状态已变化");
    case ELDGrowthReason::NumericUnderflow: return TEXT("数值越界");
    case ELDGrowthReason::NumericDomain: return TEXT("数值非法");
    case ELDGrowthReason::ArithmeticOverflow: return TEXT("数值溢出");
    case ELDGrowthReason::DataInvalid: return TEXT("数据无效");
    case ELDGrowthReason::PrepareUnavailable: return TEXT("暂时无法提交");
    case ELDGrowthReason::AuthorityFault: return TEXT("服务器故障");
    case ELDGrowthReason::CapacityExceeded: return TEXT("服务器容量已满");
    case ELDGrowthReason::FieldRewardDuplicate: return TEXT("这份野外奖励已经领过了");
    case ELDGrowthReason::SlotLocked: return TEXT("这一格还没解锁");
    case ELDGrowthReason::SkillWindingUp: return TEXT("技能正在前摇，放出去后再改");
    case ELDGrowthReason::CommandRetired: return TEXT("这个操作已经停用");
    default: return FString::Printf(TEXT("未知原因 #%d"),int32(Reason));
    }
}
namespace
{
bool HUDIsLockMiss(ELDCombatReject Reject)
{
    return Reject==ELDCombatReject::LockMissOutOfRange||Reject==ELDCombatReject::LockMissBlocked||Reject==ELDCombatReject::LockMissBroken;
}
}
FString LDHUD::CombatRejectText(ELDCombatReject Reject)
{
    switch(Reject)
    {
    case ELDCombatReject::None: return FString();
    case ELDCombatReject::InvalidRequest: return TEXT("请求无效");
    case ELDCombatReject::NotOwner: return TEXT("不是你的角色");
    case ELDCombatReject::StaleMatch: return TEXT("已不是当前对局");
    case ELDCombatReject::StaleLife: return TEXT("已不是当前生命");
    case ELDCombatReject::StaleRequest: return TEXT("请求已过期");
    case ELDCombatReject::RequestConflict: return TEXT("请求冲突");
    case ELDCombatReject::ReceiptExpired: return TEXT("回执已过期");
    case ELDCombatReject::Cancelled: return TEXT("已取消");
    case ELDCombatReject::StaleSource: return TEXT("技能已变化");
    case ELDCombatReject::SourceUnavailable: return TEXT("没有可用来源");
    case ELDCombatReject::Busy: return TEXT("正在执行其他动作");
    case ELDCombatReject::Cooldown: return TEXT("冷却中");
    case ELDCombatReject::AttackNotReady: return FString(LDTerms::BasicAttack)+TEXT("尚未就绪");
    case ELDCombatReject::MomentumShort: return LDTerms::MomentumShort();
    case ELDCombatReject::ControlBlocked: return TEXT("受控制无法使用");
    case ELDCombatReject::TargetUnavailable: return TEXT("目标不可用");
    case ELDCombatReject::InvalidDirection: return TEXT("方向无效");
    case ELDCombatReject::OutOfRange: return TEXT("超出射程");
    case ELDCombatReject::Blocked: return TEXT("被地形阻挡");
    case ELDCombatReject::Dead: return LDTerms::Dead;
    case ELDCombatReject::MatchClosed: return TEXT("对局已结束");
    case ELDCombatReject::AuthorityDataUnavailable: return TEXT("服务器数据不可用");
    case ELDCombatReject::CapacityUnavailable: return TEXT("服务器容量不足");
    case ELDCombatReject::HealthShort: return TEXT("生命不够");
    case ELDCombatReject::PreInputExpired: return TEXT("前一个动作未结束");
    case ELDCombatReject::LockMissOutOfRange: return TEXT("打空：目标跑出射程");
    case ELDCombatReject::LockMissBlocked: return TEXT("打空：视线被挡住");
    case ELDCombatReject::LockMissBroken: return TEXT("打空：目标甩开了锁定");
    case ELDCombatReject::TargetUnlockable: return TEXT("目标甩开了锁定，暂时锁不上");
    case ELDCombatReject::NotStarted: return LDTerms::NotStartedYet;
    default: return FString::Printf(TEXT("未知原因 #%d"),int32(Reject));
    }
}
LDHUD::FActionInput LDHUD::ActionInput(const FLDCombatEntryView& Entry,EActionSlot Slot,const FLDDemoContentDefinitions* Content)
{
    FActionInput Input;
    Input.Slot=Slot;Input.bProjected=true;
    Input.bHasSource=!Entry.DefinitionId.IsNone();
    // The innate dash is no content definition with display text; its slot names the action itself.
    if(Input.bHasSource){Input.Name=Slot==EActionSlot::Dash?FString(LDTerms::Dash):ContentName(Content,Entry.DefinitionId.ToString());}
    if(Input.bHasSource){Input.IconId=Slot==EActionSlot::Dash?FString(LDUIIcons::Dash):ContentIconId(Content,Entry.DefinitionId.ToString());}
    Input.RangeCm=Entry.RangeCm;
    Input.DefinitionId=Entry.DefinitionId;
    Input.DamageFactorBp=Entry.DamageFactorBp;
    Input.NextCooldownMs=Entry.NextCooldownMs;
    Input.MomentumCostP2=Entry.MomentumCostP2;
    Input.ReadyAtMs=Entry.ReadyAtMs;Input.CooldownMs=Entry.CooldownMs;Input.InstallmentMs=Entry.InstallmentMs;Input.Charges=Entry.Charges;Input.BlinkUntilMs=Entry.BlinkUntilMs;
    Input.QuickWitUntilMs=Entry.QuickWitUntilMs;
    Input.ServerReject=Entry.Unavailable;
    Input.ServerBlock=CombatRejectText(Entry.Unavailable);
    return Input;
}
FString LDHUD::IconGlyph(const FString& Name)
{
    const FString Trimmed=Name.TrimStartAndEnd();
    return Trimmed.IsEmpty()?FString(TEXT("?")):Trimmed.Left(1).ToUpper();
}
bool LDHUD::StatusIsPositive(uint8 StatusId)
{
    switch(static_cast<ELDDemoStatusId>(StatusId))
    {
    case ELDDemoStatusId::Shield:
    case ELDDemoStatusId::StatBoost:
    case ELDDemoStatusId::Empowered:
    case ELDDemoStatusId::RespawnProtection:
    case ELDDemoStatusId::CampReturning:
    case ELDDemoStatusId::Braced:
    case ELDDemoStatusId::ControlGuarded:
    case ELDDemoStatusId::PushResist:
    case ELDDemoStatusId::FlopReady:
    case ELDDemoStatusId::LockFree:
        return true;
    case ELDDemoStatusId::Root:
    case ELDDemoStatusId::Slow:
    case ELDDemoStatusId::Exposed:
    case ELDDemoStatusId::Taunt:
    case ELDDemoStatusId::Disarm:
    case ELDDemoStatusId::Stun:
    case ELDDemoStatusId::Knockback:
    case ELDDemoStatusId::Silence:
    case ELDDemoStatusId::Burn:
    case ELDDemoStatusId::AttackSlowed:
    case ELDDemoStatusId::Wet:
    case ELDDemoStatusId::Electrified:
    case ELDDemoStatusId::Chilled:
    case ELDDemoStatusId::Rotten:
    case ELDDemoStatusId::Juggled:
    case ELDDemoStatusId::Shattered:
    case ELDDemoStatusId::Tethered:
        return false;
    }
    return false;
}
FString LDHUD::SelfIconsNotice(const FSelfIconsView& View,bool bShown)
{
    return bShown&&View.bSyncing?FString(TEXT("状态同步中")):FString();
}
LDHUD::FSelfIconsView LDHUD::SelfIcons(const FLDCombatOwnerView* Combat,bool bClock,int64 NowMs,const FLDDemoContentDefinitions* Content,
    const FLDLobbyView* Lobby)
{
    FSelfIconsView View;
    View.bSyncing=!Combat;
    TArray<FSelfIconView> Control,Temporary;
    if(Combat)
    {
        for(const FLDCombatStatusView& Status:Combat->Statuses)
        {
            if(Status.bIsPassive||Status.StatusId==uint8(ELDDemoStatusId::RespawnProtection)){continue;}
            FSelfIconView Icon;
            const FString Name=StatusName(Content,Status.StatusId);
            Icon.Kind=Status.ControlBlocks!=0?ESelfIconKind::Control:ESelfIconKind::Temporary;
            Icon.bPositive=StatusIsPositive(Status.StatusId);
            Icon.Glyph=IconGlyph(Name);Icon.Tip=Name;Icon.Source=ESelfIconSource::Status;Icon.StatusId=Status.StatusId;
            if(const TCHAR* Id=LDLog::StatusId(Status.StatusId)){Icon.ContentId=Id;Icon.IconId=ContentIconId(Content,Icon.ContentId);}
            Icon.Key=FName(*FString::Printf(TEXT("Status.%d"),int32(Status.StatusId)));
            Icon.ExpiresAtMs=FMath::Max<int64>(0,Status.ExpiresAtMs);Icon.Stacks=Status.Stacks;
            if(Status.Stacks>1){Icon.Tip+=FString::Printf(TEXT(" ×%d"),int32(Status.Stacks));}
            if(Status.AmountP2>0){Icon.Tip+=FString::Printf(TEXT(" %lld"),HudWholePoints(Status.AmountP2,true));}
            if(Status.ExpiresAtMs>0&&bClock){Icon.Tip+=TEXT(" ")+TenthsUp(Status.ExpiresAtMs-NowMs);}
            // ST-03: the applier's contender id names it through the same lobby list the seat plates read.
            if(const int32 Seat=Status.SourceContender.IsValid()&&Lobby?LDHUD::SeatOf(*Lobby,Status.SourceContender):INDEX_NONE;Seat!=INDEX_NONE)
            {Icon.SourceSeat=Seat;Icon.SourceName=Lobby->Members[Seat].Name;}
            (Icon.Kind==ESelfIconKind::Control?Control:Temporary).Add(MoveTemp(Icon));
        }
        // D21 recoveries are conditional states: shown while they heal, without a remaining-time ring.
        auto AddRecovery=[&Temporary](ESelfIconSource Source,const FString& Name,const TCHAR* Key,const TCHAR* IconId)
        {
            FSelfIconView Icon;Icon.Kind=ESelfIconKind::Temporary;Icon.Source=Source;Icon.IconId=IconId;
            Icon.Glyph=IconGlyph(Name);Icon.Tip=Name;Icon.Key=FName(Key);
            Temporary.Add(MoveTemp(Icon));
        };
        if(Combat->bOutOfCombatRegenActive){AddRecovery(ESelfIconSource::OutOfCombatRegen,LDTerms::OutOfCombatRegen,TEXT("Recovery.OutOfCombat"),LDUIIcons::OutOfCombatRegen);}
    }
    for(TArray<FSelfIconView>* Group:{&Control,&Temporary})
    {
        for(FSelfIconView& Icon:*Group)
        {
            View.Items.Add(MoveTemp(Icon));
        }
    }
    return View;
}
LDHUD::FActionDetailView LDHUD::SelfIconDetail(const FSelfIconView& Icon,const FLDDemoContentDefinitions* Content)
{
    FActionDetailView Detail;
    Detail.Name=Icon.Tip;
    TArray<FString> Lines;
    FString Description;
    if(!Icon.ContentId.IsEmpty()&&ContentText(Content,Icon.ContentId,true,Description)&&!Description.IsEmpty()){Lines.Add(Description);}
    // 连体婴: the other end of the rope, not who put it there.
    if(!Icon.SourceName.IsEmpty())
    {Lines.Add((Icon.StatusId==uint8(ELDDemoStatusId::Tethered)?TEXT("和 ")+Icon.SourceName+TEXT(" 拴在一起"):TEXT("来自 ")+Icon.SourceName));}
    switch(Icon.Source)
    {
    case ESelfIconSource::Status:
        break;
    case ESelfIconSource::Passive:
        // A permanent stack: its live numbers first, then the card's text and source above; it has no time limit.
        if(!Icon.Line.IsEmpty()){Lines.Insert(Icon.Line,0);}
        break;
    case ESelfIconSource::OutOfCombatRegen:
    case ESelfIconSource::DormRegen:
    {
        if(!Content){break;}
        const FLDDemoContentParameters& P=Content->Parameters;
        const bool bDorm=Icon.Source==ESelfIconSource::DormRegen;
        const int64 HPBp=bDorm?P.DormMaxHPRegenBp:P.OutOfCombatMaxHPRegenBp;
        const FString Rate=TEXT("每秒恢复 ")+HudPercent(HPBp)+TEXT(" 生命上限");
        Lines.Add(bDorm?FString(TEXT("站在"))+LDTerms::Dorm+TEXT("内且脱战 ")+HudSeconds(P.DormRegenDelayMs)+TEXT("后，")+Rate+TEXT("；与脱战回复叠加")
            :TEXT("脱战 ")+HudSeconds(P.OutOfCombatRegenDelayMs)+TEXT("后，")+Rate);
        Lines.Add(bDorm?FString(TEXT("出手、挨打或离开"))+LDTerms::Dorm+TEXT("即停"):FString(TEXT("出手或挨打即停")));
        break;
    }
    }
    Detail.Body=FString::Join(Lines,TEXT("\n"));
    return Detail;
}
float LDHUD::FStatusRings::Fraction(FName Key,int64 ExpiresAtMs,int64 NowMs)
{
    const int64 Remaining=FMath::Max<int64>(0,ExpiresAtMs-NowMs);
    FSpan& Span=Spans.FindOrAdd(Key);
    // A new or later end instant is a fresh application or a refresh: the ring restarts full from here. An earlier end
    // (a stronger source ran out) keeps the span, so the ring jumps down instead of refilling.
    if(ExpiresAtMs>Span.ExpiresAtMs){Span.SpanMs=Remaining;}
    Span.ExpiresAtMs=ExpiresAtMs;
    return Span.SpanMs>0?FMath::Clamp(float(double(Remaining)/double(Span.SpanMs)),0.f,1.f):0.f;
}
void LDHUD::FStatusRings::Retain(const TArray<FName>& Live)
{
    for(auto It=Spans.CreateIterator();It;++It){if(!Live.Contains(It.Key())){It.RemoveCurrent();}}
}
TArray<LDHUD::FSelfIconView> LDHUD::PassiveStackIcons(const FLDCombatOwnerView* Combat,const FLDDemoContentDefinitions* Content)
{
    TArray<FSelfIconView> Out;
    if(!Combat){return Out;}
    // The same counts and numbers the build page's card hover shows (ULDWorkshop::LiveOf).
    const auto Add=[&Out,Content](const TCHAR* CardId,int32 Count,const FString& Line)
    {
        if(Count<=0){return;}
        FSelfIconView& Icon=Out.AddDefaulted_GetRef();
        const FString Name=ContentName(Content,CardId);
        Icon.Kind=ESelfIconKind::Temporary;Icon.Source=ESelfIconSource::Passive;Icon.bPositive=true;
        Icon.ContentId=CardId;Icon.IconId=ContentIconId(Content,Icon.ContentId);Icon.Glyph=IconGlyph(Name);
        Icon.Stacks=uint8(FMath::Clamp(Count,1,255));Icon.Tip=FString::Printf(TEXT("%s ×%d"),*Name,Count);
        Icon.Key=FName(*FString::Printf(TEXT("Passive.%s"),CardId));
        Icon.Line=Line;Icon.SourceName=FString(TEXT("构筑卡「"))+Name+TEXT("」");
    };
    const auto FirstEffect=[Content](const TCHAR* CardId)->const FLDDemoEffectDefinition*
    {
        const FLDDemoCardDefinition* Rules=CardDefinitionOf(Content,FName(CardId));
        return Rules&&!Rules->Effects.IsEmpty()?&Rules->Effects[0]:nullptr;
    };
    const auto Grown=[Combat](ELDDemoBonusStat Stat){int64 Sum=0;for(const FLDDemoStatBonus& Row:Combat->CardGrowth){if(Row.Stat==Stat){Sum+=Row.Amount;}}return Sum;};
    const auto PerStep=[](const FLDDemoEffectDefinition* Step,ELDDemoBonusStat Stat)
    {
        const FLDDemoStatBonus* Bonus=Step?Step->Stats.FindByPredicate([Stat](const FLDDemoStatBonus& Each){return Each.Stat==Stat;}):nullptr;
        return Bonus?Bonus->Amount:int64(0);
    };
    const auto Stacked=[Combat](const TCHAR* CardId){int32 Count=0;for(const FLDCombatCardStackView& Row:Combat->CardStacks){if(Row.CardId==FName(CardId)){Count=FMath::Max(Count,Row.Count);}}return Count;};
    if(const FLDDemoEffectDefinition* Step=FirstEffect(TEXT("card_heated_up")))
    {
        const int32 Hits=Combat->PreviewFocusHits;
        Add(TEXT("card_heated_up"),Hits,FString::Printf(TEXT("现在 %d / %d 层 · 攻速 +%d%%"),Hits,Step->Count,Hits*int32(Step->RatioBp/100)));
    }
    if(const FLDDemoEffectDefinition* Step=FirstEffect(TEXT("card_kill_streak")))
    {
        const int64 APP2=Grown(ELDDemoBonusStat::APFlat),APStep=PerStep(Step,ELDDemoBonusStat::APFlat),ADStep=PerStep(Step,ELDDemoBonusStat::ADFlat);
        if(APStep>0){Add(TEXT("card_kill_streak"),int32(APP2/APStep),FString::Printf(TEXT("本局已 +%lld 攻击力、+%lld 技能强度"),APP2*ADStep/APStep/100,APP2/100));}
    }
    if(const FLDDemoEffectDefinition* Step=FirstEffect(TEXT("card_muscle_memory")))
    {
        const int64 Bp=Grown(ELDDemoBonusStat::AttackSpeedBonusRatio),SpeedStep=PerStep(Step,ELDDemoBonusStat::AttackSpeedBonusRatio);
        if(SpeedStep>0)
        {
            const int64 Tiers=Bp/SpeedStep;
            Add(TEXT("card_muscle_memory"),int32(Tiers),FString::Printf(TEXT("本局已 +%lld 攻击力、攻速 +%lld%%"),Tiers*PerStep(Step,ELDDemoBonusStat::ADFlat)/100,Bp/100));
        }
    }
    if(const FLDDemoEffectDefinition* Step=FirstEffect(TEXT("card_charge_up")))
    {
        const int32 Count=Stacked(TEXT("card_charge_up"));
        Add(TEXT("card_charge_up"),Count,FString::Printf(TEXT("蓄势 %d / %d 层 · 下一次伤害 +%d%%"),Count,Step->Count,Count*int32(Step->RatioBp/100)));
    }
    if(const FLDDemoEffectDefinition* Step=FirstEffect(TEXT("card_practice")))
    {
        const int32 Count=Stacked(TEXT("card_practice"));
        Add(TEXT("card_practice"),Count,FString::Printf(TEXT("本局命中选手 %d 次 · 伤害 +%d%%"),Count,Count*int32(Step->RatioBp/100)));
    }
    if(const FLDDemoEffectDefinition* Step=FirstEffect(TEXT("card_combo_chain")))
    {
        const int32 Count=Stacked(TEXT("card_combo_chain"));
        Add(TEXT("card_combo_chain"),Count,FString::Printf(TEXT("最近放过 %d 个其他技能 · 这次伤害 +%d%%"),Count,Count*int32(Step->RatioBp/100)));
    }
    // 越杀越大: the kill stacks of this life (GrowPct over the per-kill share), the hotspot as the source.
    if(Content&&Combat->GrowPct>0&&Content->Parameters.Daily.GrowPerKillBp>0)
    {
        const FLDDemoDailyParameters& D=Content->Parameters.Daily;
        const int32 Stacks=FMath::Max(1,FMath::RoundToInt(double(Combat->GrowPct)*100./double(D.GrowPerKillBp)));
        FSelfIconView& Icon=Out.AddDefaulted_GetRef();
        const FString Name=LDTerms::DailyName(ELDDailyModifier::GrowOnKill);
        Icon.Kind=ESelfIconKind::Temporary;Icon.Source=ESelfIconSource::Passive;Icon.bPositive=true;
        Icon.Glyph=LDTerms::DailyGlyph(ELDDailyModifier::GrowOnKill);Icon.Stacks=uint8(FMath::Clamp(Stacks,1,255));
        Icon.Tip=FString::Printf(TEXT("%s ×%d"),*Name,Stacks);Icon.Key=FName(TEXT("Passive.GrowOnKill"));
        Icon.Line=FString::Printf(TEXT("%d / %d 层 · 体型、范围和最大生命 +%d%%"),Stacks,D.GrowMaxStacks,int32(Combat->GrowPct));
        Icon.SourceName=FString(TEXT("热点「"))+Name+TEXT("」（每杀一人 +")+HudPercent(D.GrowPerKillBp)+TEXT("，死了清零）");
    }
    return Out;
}
TArray<TArray<int32>> LDHUD::StatusRowLayout(TConstArrayView<FSelfIconView> Items,int32 PerRow)
{
    // Harmful (control first, then the other afflictions), helpful, permanent passives; each group keeps its own order.
    TArray<int32> Order;
    const auto Group=[](const FSelfIconView& Icon)
    {return Icon.Source==ESelfIconSource::Passive?3:Icon.Kind==ESelfIconKind::Control?0:!Icon.bPositive?1:2;};
    for(int32 Rank=0;Rank<4;++Rank)
    {for(int32 Index=0;Index<Items.Num();++Index){if(Group(Items[Index])==Rank){Order.Add(Index);}}}
    TArray<TArray<int32>> Rows;
    PerRow=FMath::Max(1,PerRow);
    for(int32 At=0;At<Order.Num();At+=PerRow)
    {Rows.Emplace(Order.GetData()+At,FMath::Min(PerRow,Order.Num()-At));}
    return Rows;
}
FString LDHUD::StatusSeconds(int64 ExpiresAtMs,int64 NowMs)
{
    if(ExpiresAtMs<=0||ExpiresAtMs<=NowMs){return FString();}
    return FString::Printf(TEXT("%lld"),(ExpiresAtMs-NowMs+999)/1000);
}
FString LDHUD::EntryLabel(ELDCombatEntry Entry)
{
    switch(Entry)
    {
    case ELDCombatEntry::Basic: return LDTerms::BasicAttack;
    case ELDCombatEntry::Q: return TEXT("Q");
    case ELDCombatEntry::W: return TEXT("W");
    case ELDCombatEntry::E: return TEXT("E");
    case ELDCombatEntry::Dash: return LDTerms::Dash;
    default: return TEXT("动作");
    }
}
FString LDHUD::CombatReceiptNotice(const FLDCombatActionReceipt& Receipt)
{
    TArray<FString> Parts;
    // Navigation-issued attacks report through their order; only the player's own direct request is explained here.
    if(Receipt.Phase==ELDCombatPhase::Rejected&&Receipt.Origin==ELDCombatRequestOrigin::Direct
        &&Receipt.Reject!=ELDCombatReject::None&&Receipt.Reject!=ELDCombatReject::Cancelled)
    {
        // CB-04: a locked release that whiffed did run and paid: say what it cost (ALDCombatDirector's miss terms).
        if(HUDIsLockMiss(Receipt.Reject))
        {
            const int64 CooldownMs=Receipt.MissCooldownMs>=0 ? Receipt.MissCooldownMs : ALDCombatDirector::LockMissCooldownMs;
            constexpr int64 ShareBp=ALDCombatDirector::LockMissMomentumShareBp;
            const FString Seconds=CooldownMs%1000==0?FString::Printf(TEXT("%lld"),CooldownMs/1000):FString::Printf(TEXT("%.1f"),double(CooldownMs)/1000.);
            const FString Paid=ShareBp==5000?FString(TEXT("一半")):FString::Printf(TEXT("%lld%%的"),ShareBp/100);
            Parts.Add(FString::Printf(TEXT("%s %s，扣了%s劲，冷却 %s 秒"),*EntryLabel(Receipt.Entry),*CombatRejectText(Receipt.Reject),*Paid,*Seconds));
        }
        else{Parts.Add(EntryLabel(Receipt.Entry)+TEXT("：")+CombatRejectText(Receipt.Reject));}
    }
    if(Receipt.bProtectionRemoved){Parts.Add(LDTerms::ProtectionRemoved());}
    return FString::Join(Parts,TEXT(" · "));
}
FString LDHUD::CombatReceiptSlotNotice(const FLDCombatActionReceipt& Receipt,TConstArrayView<FLDCombatStatusView> Statuses,uint8 ControlMask)
{
    const bool bSlot=Receipt.Entry==ELDCombatEntry::Q||Receipt.Entry==ELDCombatEntry::W
        ||Receipt.Entry==ELDCombatEntry::E||Receipt.Entry==ELDCombatEntry::Dash;
    if(!bSlot||Receipt.Phase!=ELDCombatPhase::Rejected||Receipt.Origin!=ELDCombatRequestOrigin::Direct
        ||Receipt.Reject==ELDCombatReject::None||Receipt.Reject==ELDCombatReject::Cancelled){return FString();}
    if(Receipt.Reject==ELDCombatReject::ControlBlocked)
    {
        // The status that blocks this entry: the slot's own gates (a self-moving skill is also stopped by a root); without
        // them a cast for Q/W/E, a displacement for the dash.
        const uint8 Mask=ControlMask!=0?ControlMask
            :Receipt.Entry==ELDCombatEntry::Dash?uint8(ELDCombatControlBlock::Displacement):uint8(ELDCombatControlBlock::Cast);
        if(const FString Control=ControlStatusBadge(Statuses,Mask);!Control.IsEmpty()&&Control!=TEXT("禁"))
        {return FString::Printf(TEXT("%s中，无法使用"),*Control);}
    }
    return CombatRejectText(Receipt.Reject);
}
bool LDHUD::ShouldShakeSlotOnRefusal(ELDCombatReject Reject)
{
    switch(Reject)
    {
    case ELDCombatReject::Cooldown:
    case ELDCombatReject::ControlBlocked:
    case ELDCombatReject::MomentumShort:
    case ELDCombatReject::HealthShort:
    case ELDCombatReject::Busy:
    case ELDCombatReject::PreInputExpired:
    case ELDCombatReject::OutOfRange:
    case ELDCombatReject::Blocked:
    case ELDCombatReject::InvalidDirection:
    case ELDCombatReject::TargetUnavailable:
    case ELDCombatReject::TargetUnlockable:
    case ELDCombatReject::LockMissOutOfRange:
    case ELDCombatReject::LockMissBlocked:
    case ELDCombatReject::LockMissBroken:
    case ELDCombatReject::Dead: return true;
    default: return false;
    }
}
bool LDHUD::StepSlotPrime(FSlotPrime& Prime,const FLDCombatActionReceipt& Receipt,double Now)
{
    if(Receipt.DirectSequence==0){return false;}
    if(Receipt.Phase==ELDCombatPhase::Queued&&Receipt.bBuffered)
    {
        if(Prime.Sequence==Receipt.DirectSequence&&Prime.At>=0.){return false;}
        Prime.Sequence=Receipt.DirectSequence;Prime.At=Now;
        return true;
    }
    if(Receipt.Phase!=ELDCombatPhase::Queued&&Receipt.DirectSequence==Prime.Sequence){Prime.At=-1.;}
    return false;
}
bool LDHUD::SlotPrimed(const FSlotPrime& Prime,double Now)
{
    return Prime.At>=0.&&Now>=Prime.At&&Now-Prime.At<PrimedSeconds;
}
FString LDHUD::CombatReceiptsNotice(const TArray<FLDCombatActionReceipt>& Arrived,uint32 Match,uint32 Life,uint64& ToldProtectionLifeRevision)
{
    TArray<FString> Notices;
    for(FLDCombatActionReceipt Receipt:Arrived)
    {
        if(Receipt.Generation!=Match||Receipt.Life!=Life){continue;}
        // Later receipts of the same request repeat the flag.
        const bool bTellProtection=Receipt.bProtectionRemoved&&ToldProtectionLifeRevision!=Receipt.LifeRevision;
        if(bTellProtection){ToldProtectionLifeRevision=Receipt.LifeRevision;}
        Receipt.bProtectionRemoved=false;
        const FString Failure=CombatReceiptNotice(Receipt);
        if(!Failure.IsEmpty()){Notices.AddUnique(Failure);}
        if(bTellProtection){Notices.AddUnique(LDTerms::ProtectionRemoved());}
    }
    return FString::Join(Notices,TEXT(" · "));
}

void LDHUD::FChoicesFold::Opened(bool bAutomaticOpen,double Now)
{
    bOpen=true;bAutomatic=bAutomaticOpen;OpenedAt=Now;
}
void LDHUD::FChoicesFold::Closed()
{
    bOpen=false;bAutomatic=false;
}
bool LDHUD::FChoicesFold::ShouldFold(double Now,bool bEngaged,bool bOwnHit)
{
    // #222: a panel the player opened (or engaged with) stays until the player closes it, in combat too.
    if(!bOpen||!bAutomatic){return false;}
    // Engaging with the automatic opening makes it the player's own.
    if(bEngaged){bAutomatic=false;return false;}
    return bOwnHit||Now-OpenedAt>=AutoOpenSeconds;
}
bool LDHUD::FGrowthAutoOpen::Observe(const FLDProgressionView& View,uint32 Match)
{
    if(!View.bValid||Match==0||View.Generation!=Match){return false;}
    if(SeenMatch!=Match){SeenMatch=Match;bOpeningCardsShown=false;}
    const bool bOpeningCards=!bOpeningCardsShown&&View.bHasCardOffer&&View.CardOffer.Source==ELDCardOfferSource::Opening
        &&!View.CardOffer.Options.IsEmpty();
    if(bOpeningCards){bOpeningCardsShown=true;}
    return bOpeningCards;
}

FString LDHUD::DailyDescription(ELDDailyModifier Modifier,const FLDDemoContentParameters& P)
{
    const auto& D=P.Daily;
    const auto Sec=[](int64 Ms){return FString::Printf(TEXT("%g"),double(Ms)/1000.);};
    const auto Pct=[](int64 Bp){return FString::Printf(TEXT("%g%%"),double(Bp)/100.);};
    const auto Metres=[](const FLDDemoRational& R){return FString::Printf(TEXT("%g"),R.Denominator>0?double(R.Numerator)/double(R.Denominator)/100.:0.);};
    const auto Times=[](int64 Bp){return FString::Printf(TEXT("%g"),double(Bp)/10000.);};
    switch(Modifier)
    {
    case ELDDailyModifier::Ice:
        return FString::Printf(TEXT("全场按冰面走：刹车只剩 %s、加速只剩 %s，松手还要滑出几米，击退滑得更远"),*Pct(D.IceBrakeScaleBp),*Pct(D.IceAccelScaleBp));
    case ELDDailyModifier::Typhoon:
        return FString::Printf(TEXT("每 %s 秒顺风刮一阵，人和地面状态吹走 %s 米，飞着的弹道往风向偏 %s，提前 %s 秒预告"),*Sec(D.TyphoonIntervalMs),
            *Metres(D.TyphoonPushCm),*Pct(D.TyphoonProjectileTurnBp),*Sec(D.TyphoonWarnMs));
    case ELDDailyModifier::Bumper: return FString::Printf(TEXT("冲刺冷却 -%s，冲刺撞到人把他撞开 %s 米"),*Pct(D.BumperDashCooldownCutBp),*Metres(D.BumperPushCm));
    case ELDDailyModifier::Pinball:
        return FString::Printf(TEXT("击退撞墙反弹 %d 次（留 %s），撞到人连他一起撞走（留 %s）"),D.PinballBounceCount,*Pct(D.PinballBounceRatioBp),*Pct(D.PinballTransferRatioBp));
    case ELDDailyModifier::Swap: return FString::Printf(TEXT("每 %s 秒全场两两换位置，换前 %s 秒告诉你和谁换"),*Sec(D.SwapIntervalMs),*Sec(D.SwapWarnMs));
    case ELDDailyModifier::Contagion:
        return FString::Printf(TEXT("身上带元素的人贴近 %s 米内的人，元素就传过去（同一人 %s 秒一次）"),*Metres(D.ContagionRadiusCm),*Sec(D.ContagionCooldownMs));
    case ELDDailyModifier::Overtime: return TEXT("野怪不回家，一直追离它最近的人");
    case ELDDailyModifier::Patrol: return TEXT("画饼老板一开段就出场，一直走向等级最高的人");
    case ELDDailyModifier::HideAndSeek:
        return FString::Printf(TEXT("站着不动 %s 秒就对敌人隐身；走动、攻击、放技能或挨打现身 %s 秒"),*Sec(D.HideStillMs),*Sec(D.HideRevealMs));
    case ELDDailyModifier::Bounty:
        return FString::Printf(TEXT("积分第一的人一直亮在所有人的小地图上，杀他击杀分 ×%s"),*Times(D.BountyKillScoreScaleBp));
    case ELDDailyModifier::HotPotato:
        return FString::Printf(TEXT("开段随机一人背上炸弹，普攻打中别人就传给他；%s 秒后炸掉背着的人 %s 最大生命，%s 秒后再发一颗"),
            *Sec(D.PotatoFuseMs),*Pct(D.PotatoDamageBp),*Sec(D.PotatoRespawnMs));
    case ELDDailyModifier::Tether:
        return FString::Printf(TEXT("任意两人走进 %s 米内就拴在一起 %s 秒，绳长 %s 米，一人只拴一个；解开后这两人 %s 秒内不再拴"),
            *Metres(D.TetherReachCm),*Sec(D.TetherMs),*Metres(D.TetherLengthCm),*Sec(D.TetherRetieMs));
    case ELDDailyModifier::FreeSkills:
        return FString::Printf(TEXT("技能冷却 -%s，每放一次 Q/W/E 扣 %s 最大生命（会扣死就放不出）"),*Pct(D.FreeSkillCooldownCutBp),*Pct(D.FreeSkillHPCostBp));
    case ELDDailyModifier::AirdropRain: return FString::Printf(TEXT("每 %s 秒空投一次，落点所有人都看得到"),*Sec(D.AirdropIntervalMs));
    case ELDDailyModifier::GrowOnKill:
        return FString::Printf(TEXT("每杀一人，体型、范围和最大生命各 +%s，最多 %d 层，死了清零"),*Pct(D.GrowPerKillBp),D.GrowMaxStacks);
    default: return FString();
    }
}

FString LDHUD::DailySegmentLabel(int32 Segment)
{
    constexpr int32 Timed=LDPacing::DailySegments-1;
    return Segment>=0&&Segment<Timed?FString::Printf(TEXT("野外 %d/%d"),Segment+1,Timed):FString(TEXT("终局"));
}

LDHUD::FDailyVoteView LDHUD::DailyVote(const FLDDailyView& Daily,const FLDLobbyView& Lobby,const FGuid& Self,bool bClock,int64 NowMs,int64 VoteMs)
{
    FDailyVoteView View;
    for(const ELDDailyModifier Candidate:Daily.Candidates){View.Candidates.AddDefaulted_GetRef().Modifier=Candidate;}
    for(const FLDDailyBallotView& Ballot:Daily.Ballots)
    {
        if(!View.Candidates.IsValidIndex(Ballot.Choice)){continue;}
        View.Candidates[Ballot.Choice].VoterSeats.Add(SeatOf(Lobby,Ballot.Contender));
        if(Self.IsValid()&&Ballot.Contender==Self){View.Mine=Ballot.Choice;}
    }
    int32 Most=0;
    for(const FDailyCandidateView& Candidate:View.Candidates){Most=FMath::Max(Most,Candidate.VoterSeats.Num());}
    TArray<FString> Counts;
    for(int32 Index=0;Index<View.Candidates.Num();++Index)
    {
        FDailyCandidateView& Candidate=View.Candidates[Index];
        Candidate.bMine=Index==View.Mine;
        Candidate.bLead=Most>0&&Candidate.VoterSeats.Num()==Most;
        Counts.Add(FString::FromInt(Candidate.VoterSeats.Num()));
    }
    View.Tally=FString::Join(Counts,TEXT(" : "));
    const FLDLobbyMember* Member=Self.IsValid()?Lobby.Members.FindByPredicate([&Self](const FLDLobbyMember& Each){return Each.ContenderId==Self;}):nullptr;
    View.bCanVote=Daily.bVoteOpen&&Member&&Member->Kind==ELDContenderKind::Human;
    if(Daily.bVoteOpen&&bClock&&Daily.VoteClosesAtMs>0)
    {
        const int64 Remaining=FMath::Max<int64>(0,Daily.VoteClosesAtMs-NowMs);
        View.Countdown=Clock(Remaining);
        if(VoteMs>0){View.Left=FMath::Clamp(float(double(Remaining)/double(VoteMs)),0.f,1.f);}
    }
    View.Subtitle=Daily.Segment>=LDPacing::DailySegments-1?FString(TEXT("终局")):DailySegmentLabel(Daily.Segment);
    return View;
}

LDHUD::EDailyResultPlace LDHUD::DailyResultPlace(bool bRest,bool bVoteOpen,ELDDailyModifier Result,double ShownForSec,bool bBuildOpen)
{
    if(!bRest||bVoteOpen||Result==ELDDailyModifier::None){return EDailyResultPlace::None;}
    return !bBuildOpen&&ShownForSec>=0.&&ShownForSec<DailyResultCentreSec?EDailyResultPlace::Centre:EDailyResultPlace::Badge;
}
FString LDHUD::ArenaLine(const FLDPublicMatchView& Public,const FLDOwnerPacingView& Pacing)
{
    // Phase 4 A1: strictly the F2 cage while it is open; the owner projection may still carry a stale row after its close.
    const bool bField=Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen;
    const bool bFinal=Public.Timeline.Stage==ELDMatchStage::FinalField||Public.Showdown.bStarted;
    if(!bField||bFinal||!LDFieldPacing::FindArena(Public.Objectives,true)||!Pacing.bArenaInside){return FString();}
    if(!Pacing.bArenaRival){return TEXT("擂台：圈内无对手，不计分");}
    const FString Damage=FString::Printf(TEXT("擂台：你 %lld 伤害"),HudWholePoints(Pacing.ArenaDamageP2,false));
    return Pacing.ArenaRank>0?Damage+FString::Printf(TEXT(" · 第 %d 名"),int32(Pacing.ArenaRank)):Damage;
}
FString LDHUD::CardTriggerLine(const FLDDemoContentDefinitions* Content,FName Key,FString& OutGlyph)
{
    const FString Name=ContentName(Content,CardDefinition(Key).ToString());
    OutGlyph=IconGlyph(Name);
    return Name;
}
TArray<FLDCardTriggerCue> LDHUD::FreshCardTriggers(TConstArrayView<FLDCardTriggerCue> CardTriggers,uint32& Told,int64 NowMs,int64 FreshMs)
{
    TArray<FLDCardTriggerCue> Out;
    uint32 Newest=Told;
    for(const FLDCardTriggerCue& Cue:CardTriggers)
    {
        if(Cue.Serial<=Told){continue;}
        Newest=FMath::Max(Newest,Cue.Serial);
        if(NowMs-Cue.AtMs<=FreshMs&&!Cue.Card.IsNone()){Out.Add(Cue);}
    }
    Told=Newest;
    return Out;
}
bool LDHUD::CardTriggerFlashesSlot(const FLDCardTriggerCue& Cue)
{
    return !Cue.Host.IsNone()&&Cue.Card!=FName(TEXT("card_encore"));
}
FString LDHUD::DailyVoteText(ELDDailyVoteResult Result)
{
    switch(Result)
    {
    case ELDDailyVoteResult::Accepted: return TEXT("已投票");
    case ELDDailyVoteResult::NotContender: return TEXT("你这局没有票");
    case ELDDailyVoteResult::StaleMatch: case ELDDailyVoteResult::StaleVote: return TEXT("这次投票已经过去");
    case ELDDailyVoteResult::NotOpen: return TEXT("投票已截止");
    case ELDDailyVoteResult::BadChoice: return TEXT("没有这个热点");
    default: return TEXT("投票没有成功");
    }
}

FString LDHUD::CompassWord(const FVector2D& Direction)
{
    if(Direction.IsNearlyZero()){return FString();}
    // Clockwise from north: north is world -Y, east is +X.
    static const TCHAR* const Words[8]={TEXT("北"),TEXT("东北"),TEXT("东"),TEXT("东南"),TEXT("南"),TEXT("西南"),TEXT("西"),TEXT("西北")};
    const double Degrees=FMath::RadiansToDegrees(FMath::Atan2(Direction.X,-Direction.Y));
    return Words[(FMath::RoundToInt(Degrees/45.)%8+8)%8];
}

FString LDHUD::TyphoonWarning(const FVector2D& Wind,int64 RemainingMs)
{
    const int64 Seconds=FMath::Max<int64>(1,(RemainingMs+999)/1000);
    const FString Toward=CompassWord(Wind);
    return Toward.IsEmpty()?FString::Printf(TEXT("台风 %lld 秒后刮"),Seconds):FString::Printf(TEXT("台风 %lld 秒后往%s刮"),Seconds,*Toward);
}

FString LDHUD::SwapWarning(const FString& Partner,int64 RemainingMs)
{
    const int64 Seconds=FMath::Max<int64>(1,(RemainingMs+999)/1000);
    return FString::Printf(TEXT("%lld 秒后和 %s 换位置"),Seconds,*Partner);
}

FGuid LDHUD::SwapPartner(const FLDDailyView& Daily,const FGuid& Self)
{
    if(!Self.IsValid()){return FGuid();}
    for(int32 Index=0;Index+1<Daily.SwapPairs.Num();Index+=2)
    {
        if(Daily.SwapPairs[Index]==Self){return Daily.SwapPairs[Index+1];}
        if(Daily.SwapPairs[Index+1]==Self){return Daily.SwapPairs[Index];}
    }
    return FGuid();
}

FString LDHUD::AffixDescription(ELDCampAffix Affix,const FLDDemoContentParameters& P)
{
    const auto& A=P.Affix;
    const auto Pct=[](int64 Bp){return FString::Printf(TEXT("%g%%"),double(Bp)/100.);};
    switch(Affix)
    {
    case ELDCampAffix::Overtime: return FString::Printf(TEXT("攻速 +%s"),*Pct(A.OvertimeAttackSpeedBp));
    case ELDCampAffix::Teambuild: return FString::Printf(TEXT("%s +%s"),LDTerms::Experience,*Pct(A.TeambuildXPScaleBp-10000));
    case ELDCampAffix::Fridge: return FString::Printf(TEXT("攻击挂冻，脚下常驻冰面 · 清营得 %d 属性点"),A.FridgePoints);
    case ELDCampAffix::Bonus: return FString::Printf(TEXT("生命 +%s · 清营得 %d 属性点"),*Pct(A.BonusHPBp),A.BonusPoints);
    case ELDCampAffix::Layoff: return FString::Printf(TEXT("同营倒下一个，其余攻击 +%s（可叠）"),*Pct(A.LayoffAttackBp));
    case ELDCampAffix::Audit: return FString::Printf(TEXT("技能预警缩短 %s · 清营得 %d 属性点（每人每局最多 %d 次）"),*Pct(A.AuditTelegraphCutBp),A.AuditPoints,A.AuditSkillPointsMax);
    default: return FString();
    }
}

LDHUD::FSpawnChoiceView LDHUD::SpawnChoice(const FLDOwnerState& Own,bool bClock,int64 NowMs)
{
    FSpawnChoiceView View;
    const FLDOwnerPacingView& Pacing=Own.Pacing;
    if(Own.LifePhase!=ELDLifePhase::Dead||Pacing.SpawnCandidates.IsEmpty()||Pacing.SpawnLife!=Own.Life){return View;}
    View.Count=Pacing.SpawnCandidates.Num();
    View.Chosen=Pacing.SpawnChosen;
    View.SealedMask=Pacing.SpawnSealedMask;
    if(bClock&&NowMs>Pacing.SpawnChoiceEndsAtMs)
    {
        View.bLocked=true;
        View.bDefaulted=!Pacing.SpawnCandidates.IsValidIndex(Pacing.SpawnChosen)||View.IsSealed(Pacing.SpawnChosen);
        View.Locked=View.bDefaulted?0:Pacing.SpawnChosen;
        // The server's default is the first candidate that is not sealed (FLDSpawnChoice::Resolved).
        while(View.IsSealed(View.Locked)&&View.Locked+1<View.Count){++View.Locked;}
        // FL-08: a missed choice says the place was given, not picked.
        View.Title=View.bDefaulted?TEXT("没来得及选 · 复活点自动定了"):TEXT("复活点已定");
        return View;
    }
    View.bVisible=true;
    View.Countdown=bClock?FString::Printf(TEXT("%lld"),FMath::Max<int64>(1,(Pacing.SpawnChoiceEndsAtMs-NowMs+999)/1000)):FString();
    View.Title=View.Countdown.IsEmpty()?FString(LDTerms::SpawnChoice)
        :FString::Printf(TEXT("%s · %s"),LDTerms::SpawnChoice,*View.Countdown);
    return View;
}

FString LDHUD::SpawnChoiceText(ELDSpawnChoiceResult Result)
{
    switch(Result)
    {
    case ELDSpawnChoiceResult::Chosen: return TEXT("复活点已选");
    case ELDSpawnChoiceResult::NoChoice: return TEXT("选择已结束");
    case ELDSpawnChoiceResult::OutOfRange: return TEXT("没有这个复活点");
    case ELDSpawnChoiceResult::Sealed: return LDTerms::SpawnSealed;
    case ELDSpawnChoiceResult::StaleMatch: case ELDSpawnChoiceResult::StaleLife: return TEXT("这次复活已经过去");
    default: return TEXT("不能选择复活点");
    }
}


LDHUD::FLiveSkillTooltip LDHUD::EvaluateLiveSkillTooltip(const FActionView& View,const FActionInput& Input,
    const FActionContext& Context,const FLDProgressionView* Build,const FLDCombatOwnerView* OwnCombat,
    const FLDDemoContentDefinitions* Content,bool bExpandFormula,int32 SkillHitStacks,const FLDDemoContentSnapshot* Snapshot,int64 NowMs)
{
    FLiveSkillTooltip Result;
    const bool bLearned=Input.Slot==EActionSlot::Q||Input.Slot==EActionSlot::W||Input.Slot==EActionSlot::E;
    FActionContext DetailContext=Context;
    if(bLearned&&!Input.bHasSource&&Content&&Build&&Build->bValid
        &&uint8(Input.Slot)>=LDProgression::UnlockedSlots(*Content,LDProgression::BuildFromView(*Content,*Build)))
    {DetailContext.UnlockRest=int32(Input.Slot);}
    Result.Detail=ActionDetail(View,Input,DetailContext,Content);
    if(!bLearned||!Input.bHasSource||!Content)
    {
        return Result;
    }
    const FString Id=Input.DefinitionId.ToString();
    const FLDDemoAbilityDefinition* Ability=Content->FindAbility(Id);
    const FLDDemoDisplayDefinition* Display=Content->FindDisplay(Id);
    if(!Ability||!Display){return Result;}
    // A crafted skill reads as its composed terms (CraftDescription); its cost and cooldown are the server's entry view, which
    // also holds every other card modifier, haste and the floor.
    FCardStats CraftStats=OwnCombat&&!OwnCombat->Attributes.IsEmpty()
        ?CardStatsOf(Build&&Build->Level>0?Build->Level:Context.Card.Level,OwnCombat->Attributes,&Content->Parameters):Context.Card;
    CraftStats.DamageFactorBp=Input.DamageFactorBp;
    if(Build&&Build->bValid){SetStatPoints(CraftStats,*Build,*Content);}
    const FInstalledBuild CraftInstalled=Build?InstalledBuild(*Build,Input.DefinitionId,Content):FInstalledBuild();
    const TArray<FName>& CraftCards=CraftInstalled.Cards;
    const TArray<ELDDemoElement>& CraftElements=CraftInstalled.Elements;
    const bool bCraftQuiet=Build&&IsNonAttack(*Build,Input.DefinitionId);
    // The owner's state at release (LDCombatSourceRules::ReleaseGrowth): all_in pays the whole bar, the low-health amp reads the
    // health now; the marks a tally card counts are the authority's alone, so its doubling is named, not counted in.
    LDCombatSourceRules::FLDReleaseGrowthInput Release;
    Release.bAllIn=true;Release.bCharge=true;
    {
        const int64 Cost=Input.MomentumCostP2;
        const int64 Momentum=OwnCombat?OwnCombat->MomentumP2:Context.bMomentumKnown?Context.MomentumP2:0;
        Release.PaidP2=Cost>0?FMath::Max(Cost,Momentum):Cost;
        if(OwnCombat){Release.HpP2=OwnCombat->HPP2;Release.MaxHpP2=OwnCombat->MaxHPP2;}
    }
    FCraftDescription Craft=CraftDescription(*Content,*Ability,CraftStats,CraftCards,bCraftQuiet,CraftElements,&Release);
    // PV-04: combat reads the current numbers; while a temporary term changes the damage, the damage line says so and the next
    // line gives it on the permanent stats.
    FCardStats Lasting=CraftStats;
    bool bLasting=false;
    FString TemporaryEnds;
    if(Snapshot&&Build&&OwnCombat)
    {
        const TArray<FLDCombatAttributeRowView> Permanent=PermanentAttributes(*Snapshot,*Build,OwnCombat);
        if(!Permanent.IsEmpty())
        {
            Lasting=CardStatsOf(CraftStats.Level,Permanent,&Content->Parameters);
            Lasting.DamageFactorBp=CraftStats.DamageFactorBp;Lasting.CurrentShieldP2=CraftStats.CurrentShieldP2;
            FMemory::Memcpy(Lasting.StatPoints,CraftStats.StatPoints,sizeof(Lasting.StatPoints));
            bLasting=true;
            const TArray<FTemporaryView> Temporary=TemporaryViews(Content,*OwnCombat,NowMs);
            TemporaryEnds=Temporary.Num()==1?FString::Printf(TEXT("%s %lld 秒后"),*Temporary[0].Name,FMath::Max<int64>(1,(Temporary[0].LeftMs+999)/1000))
                :FString(TEXT("临时结束后"));
        }
    }
    if(bLasting&&Craft.Numbers.DamageP2>0)
    {
        const FCraftDescription After=CraftDescription(*Content,*Ability,Lasting,CraftCards,bCraftQuiet,CraftElements,&Release);
        const int32 DamageLine=Craft.Lines.IndexOfByPredicate([](const FString& Line){return Line.Contains(LDTerms::Damage);});
        if(After.Numbers.DamageP2!=Craft.Numbers.DamageP2&&DamageLine!=INDEX_NONE)
        {
            Craft.Lines[DamageLine]+=TEXT("（含临时）");
            Craft.Lines.Insert(TemporaryEnds+TEXT("：")+DamageText(After.Numbers.DamageP2)+TEXT(" ")+LDTerms::Damage,DamageLine+1);
            Result.bTemporaryDamage=true;Result.PermanentPrimaryDamageP2=After.Numbers.DamageP2;
        }
    }
    const bool bUnlimited=OwnCombat && OwnCombat->bUnlimitedSkills;
    const int64 CooldownMs=bUnlimited || Input.NextCooldownMs>0 ? Input.NextCooldownMs : Craft.Numbers.CooldownMs;
    const int64 CostP2=bUnlimited || Input.MomentumCostP2>0 ? Input.MomentumCostP2 : Craft.Numbers.MomentumCostP2;
    TArray<FString> Head=HudActionHead(View);
    Head.Add(FString::Printf(TEXT("冷却 %.1f 秒"),double(CooldownMs)/1000.));
    if(CostP2>0){Head.Add(FString::Printf(TEXT("耗劲 %lld"),HudWholePoints(CostP2,false)));}
    Result.Detail.Summary=FString::Join(Head,TEXT(" · "));
    Result.Detail.Name=Craft.Name;
    TArray<FString> Lines;
    if(!Craft.Delivery.IsEmpty())
    {
        if(Ability->Target.Mode==ELDDemoTargetMode::DirectionProjectile && Input.RangeCm>0)
        {
            FString Delivery=TargetLine(Ability->Target,Input.RangeCm);
            if(bCraftQuiet){Delivery+=TEXT(" · ")+FString(LDTerms::NonAttack);}
            Lines.Add(MoveTemp(Delivery));
        }
        else{Lines.Add(Craft.Delivery);}
    }
    Lines.Add(Craft.Body());
    Result.Detail.Body=FString::Join(Lines,TEXT("\n"));
    Result.FinalPrimaryDamageP2=Craft.Numbers.DamageP2;
    Result.FinalCooldownMs=CooldownMs;Result.FinalMomentumCostP2=CostP2;
    Result.PrimaryTone=Craft.Numbers.DamageP2<=0?0:2;
    Result.bHasFormula=true;
    const TArray<FName>& HeldCards=CraftCards;
    const TOptional<FLDProjectedAttributes> OwnerFinal=HudFinalOf(CraftStats);
    const LDMilestones::FStatPoints CraftPoints=HudPointsOf(CraftStats);
    const FCraftTerms Terms=CraftTerms(*Content,*Ability,CraftStats.Level,CraftCards,bCraftQuiet,OwnerFinal.GetPtrOrNull(),&Release,CraftElements,
        &CraftPoints);
    Result.ReleasePackageBp=Terms.PackageBp;
    const auto Add=[&Result](const FString& Line,EFormulaKind Kind){Result.FormulaLines.Add(Line);Result.FormulaKinds.Add(Kind);};
    // The damage's make-up (Alt): base, each attribute share at its value now (its temporary part named), the card damage
    // factor and each release-time growth, as the hit settles before crit and the target's resistance.
    bool bDamage=false;
    int64 BaseP2=0,AD=0,AP=0,BonusHP=0,Resist=0;
    for(const FLDDemoEffectDefinition& Effect:Terms.Values.Effects)
    {
        if(!Terms.bValid||Effect.GetOp()!=ELDDemoEffectOp::Damage){continue;}
        bDamage=true;
        BaseP2+=Effect.BaseP2;AD+=Effect.ADRatioBp;AP+=Effect.APRatioBp;BonusHP+=Effect.MaxHPRatioBp;Resist+=Effect.ResistRatioBp;
    }
    if(bDamage&&Craft.Numbers.DamageP2>0)
    {
        Add(FString::Printf(TEXT("%s %s（暴击与减伤前）"),LDTerms::Damage,*DamageText(Craft.Numbers.DamageP2)),EFormulaKind::Head);
        // 白板五维线性共鸣: the blank's own share that every invested stat point scales (LDCombatSourceRules::BlankScaleTermP2).
        int64 ResonanceP2=0;
        if(!bCraftQuiet&&OwnerFinal.IsSet())
        {
            const FLDDemoEffectDefinition* BlankRow=Ability->Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::Damage;});
            ResonanceP2=BlankRow?LDCombatSourceRules::BlankScaleTermP2(CraftPoints,*OwnerFinal,Content->Parameters.Slots,
                LDCombatSourceRules::BrainsAPPerPointP2(*Content),BlankRow->APRatioBp):0;
            ResonanceP2=FMath::Clamp<int64>(ResonanceP2,0,FMath::Max<int64>(BaseP2,0));
        }
        if(BaseP2-ResonanceP2>0){Add(TEXT("  基础 ")+HudPoints(BaseP2-ResonanceP2),EFormulaKind::Plain);}
        if(ResonanceP2>0){Add(TEXT("  + 五维共鸣（按已投点数） ")+HudPoints(ResonanceP2),EFormulaKind::Plain);}
        const auto Share=[&](int64 RatioBp,const FString& Name,int64 NowP2,int64 LastingP2)
        {
            // A share of a stat the owner has none of adds nothing: no line.
            if(RatioBp<=0||(NowP2<=0&&LastingP2<=0)){return;}
            FString Value=FString::Printf(TEXT("%lld"),(NowP2+50)/100);
            if(bLasting&&NowP2!=LastingP2)
            {
                const int64 TemporaryP2=NowP2-LastingP2;
                Value+=FString::Printf(TEXT("，临时 %s%lld"),TemporaryP2>0?TEXT("+"):TEXT("-"),(FMath::Abs(TemporaryP2)+50)/100);
            }
            const int64 PartP2=FMath::Max<int64>(0,NowP2)/10000*RatioBp+FMath::Max<int64>(0,NowP2)%10000*RatioBp/10000;
            Add(FString::Printf(TEXT("  + %s %s (%s) → %s"),*HudPercent(RatioBp),*Name,*Value,*HudPoints(PartP2)),EFormulaKind::Plain);
        };
        Share(AD,LDTerms::AttackDamage,CraftStats.ADP2,Lasting.ADP2);
        Share(AP,LDTerms::AbilityPower,CraftStats.APP2,Lasting.APP2);
        Share(BonusHP,FString(TEXT("额外"))+LDTerms::MaxHealth(),CraftStats.BonusMaxHPP2,Lasting.BonusMaxHPP2);
        Share(Resist,LDTerms::Resist,CraftStats.ResistP2,Lasting.ResistP2);
        if(CraftStats.DamageFactorBp!=10000)
        {Add(FString::Printf(TEXT("  × %s 牌的伤害加成"),*HudPercent(CraftStats.DamageFactorBp)),EFormulaKind::Card);}
        const auto CardOf=[&](ELDDemoEffectOp Op,const TCHAR* Fallback)
        {
            for(const FName Card:HeldCards)
            {
                const FLDDemoCardDefinition* Definition=CardDefinitionOf(Content,Card);
                if(Definition&&Definition->Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==Op;}))
                {return ContentName(Content,Card.ToString());}
            }
            return FString(Fallback);
        };
        if(Terms.ChargeBp!=10000){Add(FString::Printf(TEXT("  × %s %s（释放时）"),*HudPercent(Terms.ChargeBp),*CardOf(ELDDemoEffectOp::Charge,TEXT("蓄力"))),EFormulaKind::Release);}
        if(Terms.AllInBp!=10000)
        {
            Add(FString::Printf(TEXT("  × %s %s（按现在的%s %lld）"),*HudPercent(Terms.AllInBp),*CardOf(ELDDemoEffectOp::AllIn,TEXT("梭哈")),
                LDTerms::Momentum,HudWholePoints(Release.PaidP2,false)),EFormulaKind::Release);
        }
        if(Terms.AmpBp!=10000&&Release.MaxHpP2>0)
        {
            Add(FString::Printf(TEXT("  × %s %s（按现在的生命 %lld%%）"),*HudPercent(Terms.AmpBp),*CardOf(ELDDemoEffectOp::LowHpAmp,TEXT("残血")),
                Release.HpP2*100/Release.MaxHpP2),EFormulaKind::Release);
        }
        if(Terms.bPackageClamped||int32(Terms.ChargeBp!=10000)+int32(Terms.AllInBp!=10000)+int32(Terms.AmpBp!=10000)>1)
        {Add(TEXT("  以上释放倍率相加，不相乘，合计最多 ×3"),EFormulaKind::Release);}
        if(Terms.Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==ELDDemoEffectOp::TallyDouble;}))
        {Add(FString::Printf(TEXT("  攒满后的那一次 ×2（%s）"),*CardOf(ELDDemoEffectOp::TallyDouble,TEXT("记账"))),EFormulaKind::Release);}
        if(Result.bTemporaryDamage)
        {Add(FString::Printf(TEXT("%s：%s"),*TemporaryEnds,*DamageText(Result.PermanentPrimaryDamageP2)),EFormulaKind::Temporary);}
    }
    // Then each installed card's numbers (CardFormula) under its name, its costs marked as costs.
    // P1-E: a further copy of one card folds by CARDS.DuplicateCopyShare unless the completed recipe asks for it; the popup's
    // corner says so with or without the formulas.
    TArray<ELDDemoElement> HeldElements=CraftElements;
    HeldElements.SetNum(CraftCards.Num());
    TArray<const FLDDemoRecipeDefinition*> HeldRecipes;
    LDSkillCraft::MatchRecipes(Content->Recipes,Ability->Target.Mode,CraftCards,HeldElements,HeldRecipes);
    const auto CopiesOf=[&HeldCards](FName Card){int32 Count=0;for(const FName Other:HeldCards){Count+=Other==Card?1:0;}return Count;};
    for(const FName HeldCard:HeldCards)
    {
        const int64 LastCopyBp=LDSkillCraft::CopyShareBp(CopiesOf(HeldCard)-1,LDSkillCraft::RecipesCopiesOf(HeldRecipes,HeldCard),
            Content->Parameters.Cards.DuplicateCopyShareBp);
        if(LastCopyBp<10000){Result.FoldCorner=FString::Printf(TEXT("折算 ×%s"),*HudPercent(LastCopyBp));break;}
    }
    if(!bExpandFormula){Result.FormulaLines.Reset();Result.FormulaKinds.Reset();return Result;}
    TArray<FName> Shown;
    for(const FName HeldCard:HeldCards)
    {
        if(Shown.Contains(HeldCard)){continue;}
        Shown.Add(HeldCard);
        const int32 CardCopies=CopiesOf(HeldCard);
        const FCardFormula CardNumbers=CardFormula(Content,HeldCard,CraftStats,CardCopies,bCraftQuiet?&Ability->Target:nullptr,nullptr,0xFF,
            bExpandFormula);
        const FString CardName=ContentName(Content,HeldCard.ToString());
        const FString CopyFold=CardCopies>1
            ?CopyFoldBadge(CardCopies,LDSkillCraft::RecipesCopiesOf(HeldRecipes,HeldCard),Content->Parameters.Cards.DuplicateCopyShareBp):FString();
        Add(CardCopies>1?FString::Printf(TEXT("「%s」×%d%s"),*CardName,CardCopies,*(CopyFold.IsEmpty()?FString():TEXT(" ")+CopyFold))
            :FString::Printf(TEXT("「%s」"),*CardName),EFormulaKind::Head);
        for(const FString& Row:CardNumbers.Lines){Add(TEXT("  ")+Row,EFormulaKind::Plain);}
        for(const FString& Row:CardNumbers.FlatCosts){Add(TEXT("  代价：")+Row,EFormulaKind::Cost);}
        for(const FString& Row:CardNumbers.Costs){Add(TEXT("  代价：")+Row,EFormulaKind::Cost);}
    }
    return Result;
}

TArray<LDHUD::FTacticalScoreRow> LDHUD::BuildTacticalScoreboard(const FLDPublicMatchView& Public,const FLDKillFeedView& Feed,
    const FLDLobbyView& Lobby,const FGuid& Self,const TMap<FGuid,FTacticalSighting>& Sightings,
    const FLDProgressionView* OwnProgression,const FLDDemoContentDefinitions* Content,bool bClock,int64 NowMs,bool bVFXTest)
{
    TArray<FTacticalScoreRow> Out;
    const int32 MaxSeats=LDMatchLifecycle::RosterLimit(bVFXTest);
    if(Public.Generation==0){return Out;}
    const TArray<FScoreLine> BaseScores=Scoreboard(Feed,Public.Generation,Lobby,Self);
    const int64 SprayMs=Public.Showdown.SprayMs;

    auto BuildRow=[&](const FGuid& ContenderId,const FString& Name,uint64 Kills,uint64 Deaths,uint64 Assists,uint8 DefaultSeat)
    {
        FTacticalScoreRow Row;
        Row.ContenderId=ContenderId;
        Row.Name=Name;
        Row.bSelf=ContenderId==Self;
        Row.Kills=Kills;Row.Deaths=Deaths;Row.Assists=Assists;
        Row.bLeaderCrown=(Public.Leader.Leader.IsValid()&&Public.Leader.Leader==ContenderId)
            ||(Public.Leader.RunnerUp.IsValid()&&Public.Leader.RunnerUp==ContenderId);

        const FTacticalSighting* Seen=Sightings.Find(ContenderId);
        Row.Presentation=Seen&&DefaultSeat<LDMatchLifecycle::MaxContenders?Seen->Presentation:DefaultSeat;
        if(Row.bSelf&&OwnProgression&&OwnProgression->bValid&&OwnProgression->Level>0)
        {
            Row.LevelText=FString::Printf(TEXT("%u"),uint32(OwnProgression->Level));
            for(const FLDActiveSlotView& Act:OwnProgression->Actives)
            {
                if(Act.Slot<3&&!Act.DefinitionId.IsNone())
                {
                    Row.ActiveIcons[Act.Slot]=ContentIconId(Content,Act.DefinitionId.ToString());
                    Row.ActiveNames[Act.Slot]=ContentName(Content,Act.DefinitionId.ToString());
                }
            }
        }
        else if(Seen&&Seen->LastSeenLevel>0)
        {
            Row.LevelText=FString::Printf(TEXT("%u"),uint32(Seen->LastSeenLevel));
            for(int32 S=0;S<3;++S)
            {
                const uint8 AbId=Seen->RevealedActives[S];
                if(AbId!=0&&Content)
                {
                    if(const FLDDemoAbilityDefinition* Ab=Content->Abilities.FindByPredicate([AbId](const FLDDemoAbilityDefinition& A){return A.NativeId==AbId;}))
                    {
                        Row.ActiveIcons[S]=ContentIconId(Content,Ab->Id);
                        Row.ActiveNames[S]=ContentName(Content,Ab->Id);
                    }
                }
            }
        }
        else if(Public.Leader.Leader==ContenderId&&Public.Leader.LeaderLevel>0)
        {
            Row.LevelText=FString::Printf(TEXT("%u"),uint32(Public.Leader.LeaderLevel));
        }
        // Not seen yet: the level cell stays blank.

        if(Public.Showdown.bStarted)
        {
            // The final turf's spray is public: the fill and the seconds sprayed of the whole.
            const FLDSprayView* Spray=Public.Sprays.FindByPredicate([&ContenderId](const FLDSprayView& Each){return Each.Contender==ContenderId;});
            const float Done=Spray?LDHUD::SprayFraction(*Spray,SprayMs,bClock,NowMs):-1.f;
            Row.SprayFraction=FMath::Max(Done,0.f);
            if(SprayMs>0){Row.SprayText=FString::Printf(TEXT("%.1f / %.0f 秒"),double(Row.SprayFraction)*double(SprayMs)/1000.,double(SprayMs)/1000.);}
            const FLDTurfScoreView* Score=Public.Scores.FindByPredicate([&ContenderId](const FLDTurfScoreView& Each){return Each.Contender==ContenderId;});
            Row.ScoreText=FString::Printf(TEXT("%d/%d"),Score?Score->Score:0,Public.Showdown.WinScore);
        }
        Out.Add(MoveTemp(Row));
    };

    if(!BaseScores.IsEmpty())
    {
        for(int32 Idx=0;Idx<BaseScores.Num()&&Idx<MaxSeats;++Idx)
        {
            uint8 Seat=uint8(Idx);
            for(int32 M=0;M<Lobby.Members.Num()&&M<MaxSeats;++M)
            {
                if(Lobby.Members[M].ContenderId==BaseScores[Idx].ContenderId){Seat=uint8(M);break;}
            }
            BuildRow(BaseScores[Idx].ContenderId,BaseScores[Idx].Name,BaseScores[Idx].Kills,BaseScores[Idx].Deaths,BaseScores[Idx].Assists,Seat);
        }
    }
    else
    {
        for(int32 M=0;M<Lobby.Members.Num()&&M<MaxSeats;++M)
        {
            const FLDLobbyMember& Mem=Lobby.Members[M];
            if(!Mem.ContenderId.IsValid()||Mem.Name.IsEmpty()){continue;}
            BuildRow(Mem.ContenderId,RosterName(Lobby,Mem.ContenderId),0,0,0,uint8(M));
        }
    }
    return Out;
}

int32 LDHUD::SeatOf(const FLDLobbyView& Lobby,const FGuid& ContenderId)
{
    if(!ContenderId.IsValid()){return INDEX_NONE;}
    for(int32 Index=0;Index<Lobby.Members.Num();++Index){if(Lobby.Members[Index].ContenderId==ContenderId){return Index;}}
    return INDEX_NONE;
}
FString LDHUD::KillerLabel(const FLDKillNotice& Notice,const FString& LowCampName,const FString& HighCampName,const FString& EliteCampName,const FString& BossName)
{
    if(Notice.Cause==ELDKillCause::Contender){return FString();}
    if(!Notice.CreatureName.IsEmpty()){return Notice.CreatureName;}
    switch(Notice.Cause)
    {
    case ELDKillCause::CampLow: return LowCampName;
    case ELDKillCause::CampHigh: return HighCampName;
    case ELDKillCause::CampElite: return EliteCampName;
    case ELDKillCause::CampAncient: return TEXT("远古野怪");
    case ELDKillCause::CampMid: return LDTerms::CampMid;
    case ELDKillCause::CampUpper: return LDTerms::CampUpper;
    case ELDKillCause::Boss: return BossName;
    default: return FString();
    }
}
FString LDHUD::ElementGlyph(uint8 Element)
{
    switch(ELDCombatElement(Element))
    {
    case ELDCombatElement::Fire: return LDTerms::ElementFire;
    case ELDCombatElement::Water: return LDTerms::ElementWater;
    case ELDCombatElement::Shock: return LDTerms::ElementElectric;
    case ELDCombatElement::Chill: return LDTerms::ElementChill;
    case ELDCombatElement::Rot: return LDTerms::ElementRot;
    default: return FString();
    }
}
LDHUD::FScoreBugView LDHUD::ScoreBug(const FLDPublicMatchView& Public,bool bClock,int64 NowMs)
{
    FScoreBugView View;
    const FLDTimelineView& Timeline=Public.Timeline;
    if(Public.Generation==0||Timeline.Generation!=Public.Generation){return View;}
    View.bPaused=Timeline.bCountdownPaused;
    if(Timeline.bCountdownPaused){NowMs=FMath::Min(NowMs,Timeline.CountdownPausedAtMs);}
    constexpr int32 Segments=int32(FLDTimelineParameters::TimedSegments);
    int64 RemainingMs=-1;
    switch(Timeline.Stage)
    {
    case ELDMatchStage::Rest:
        View.bKnown=true;View.bRest=true;
        View.Beat=FMath::Clamp(int32(Timeline.RestIndex)*2,0,ScoreBugBeats-2);
        View.Label=Timeline.RestIndex==Segments?FString(TEXT("最终休息")):LDTerms::RestLabel(Timeline.RestIndex);
        if(bClock){RemainingMs=Timeline.StepEndsAtMs-NowMs;}
        break;
    case ELDMatchStage::Field:
        View.bKnown=true;
        if(Timeline.FieldEndT<0)
        {
            View.Label=LDTerms::VFXTestField;
            return View;
        }
        View.Beat=FMath::Clamp(int32(Timeline.FieldSegment)*2+1,1,ScoreBugBeats-3);
        View.Label=FString::Printf(TEXT("野外 %d/%d"),int32(Timeline.FieldSegment)+1,Segments);
        if(bClock){RemainingMs=Timeline.FieldEndT-LDMatchTimeline::FieldNowFromView(Timeline,NowMs);}
        break;
    case ELDMatchStage::FinalField:
        View.bKnown=true;View.bFinal=true;View.Beat=ScoreBugBeats-1;
        View.Label=TEXT("终局");
        if(bClock&&Public.Showdown.bStarted){RemainingMs=Public.Showdown.EndsAtMs-NowMs;}
        break;
    default:
        return View;
    }
    if(RemainingMs>=0){View.Clock=Clock(RemainingMs);View.bUrgent=RemainingMs<=10000;}
    return View;
}
TArray<LDHUD::FSeatPlateView> LDHUD::SeatPlates(const FLDLobbyView& Lobby,const FLDPublicMatchView& Public,const FLDKillFeedView& Kills,
    const FGuid& Self,bool bClock,int64 NowMs,bool bVFXTest)
{
    TArray<FSeatPlateView> Out;
    const int32 SeatCount=FMath::Min(Lobby.Members.Num(),LDMatchLifecycle::RosterLimit(bVFXTest));
    for(int32 Seat=0;Seat<SeatCount;++Seat)
    {
        const FLDLobbyMember& Member=Lobby.Members[Seat];
        if(!Member.ContenderId.IsValid()){continue;}
        FSeatPlateView& Plate=Out.AddDefaulted_GetRef();
        Plate.Seat=Seat;Plate.ContenderId=Member.ContenderId;Plate.Name=Member.Name;
        Plate.bSelf=Self.IsValid()&&Member.ContenderId==Self;
        Plate.bCarrier=Public.Emblems.ContainsByPredicate([&Member](const FLDEmblemView& Emblem){return Emblem.Carrier.IsValid()&&Emblem.Carrier==Member.ContenderId;});
        Plate.bLeader=(Public.Leader.Leader.IsValid()&&Public.Leader.Leader==Member.ContenderId)
            ||(Public.Leader.RunnerUp.IsValid()&&Public.Leader.RunnerUp==Member.ContenderId);
        if(bClock&&Kills.Generation==Public.Generation)
        {
            for(const FLDKillNotice& Notice:Kills.Notices)
            {
                if(Notice.Victim==Member.ContenderId&&NowMs>=Notice.OccurredAtMs&&NowMs-Notice.OccurredAtMs<int64(FEventFeed::LineSeconds*1000.))
                {Plate.bRecentKO=true;break;}
            }
        }
        // The public respawn instant of a downed seat (PO 2026-12-12): its seconds, rounded up, while they run.
        if(bClock)
        {
            if(const FLDRespawnView* Down=Public.Respawns.FindByPredicate([&Member](const FLDRespawnView& Row){return Row.Contender==Member.ContenderId;});
                Down&&Down->RespawnAtMs>NowMs)
            {Plate.RespawnSeconds=FString::Printf(TEXT("%lld"),(Down->RespawnAtMs-NowMs+999)/1000);}
        }
    }
    return Out;
}
