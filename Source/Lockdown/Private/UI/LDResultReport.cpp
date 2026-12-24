#include "UI/LDResultReport.h"
#include "Blueprint/WidgetTree.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDDamageRecap.h"
#include "Components/CanvasPanel.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Engine/Texture2D.h"
#include "Framework/LDMatchTimeline.h"
#include "Slate/WidgetTransform.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDTerms.h"
#include "UI/LDTween.h"
#include "UI/LDUIBackgrounds.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIInks.h"
#include "UI/LDUIPaint.h"
#include "UI/LDWidgets.h"

namespace
{
constexpr float DesignW=1920.f,DesignH=1080.f;
// The hosts in the order the comparison lists them, and their short keys.
const TCHAR* const HostKeys[5]={TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("D"),TEXT("体")};
FString Whole(double Value){return Value>=10000.?FString::Printf(TEXT("%.1fk"),Value/1000.):FString::Printf(TEXT("%.0f"),Value);}
// 终局技能输出's figure: whole points grouped by thousands below 10,000 ("4,280"), tenths of thousands from there ("12.4k").
FString ResultSkillFigure(int64 P2)
{
    const int64 Points=FMath::Max<int64>(0,P2+50)/100;
    if(Points>=10000){return FString::Printf(TEXT("%.1fk"),double(Points)/1000.);}
    return Points>=1000?FString::Printf(TEXT("%lld,%03lld"),Points/1000,Points%1000):FString::Printf(TEXT("%lld"),Points);
}
const FLDResultRow* RowOf(const FLDResultView& Result,const FGuid& Id)
{
    return Id.IsValid()?Result.Rows.FindByPredicate([&Id](const FLDResultRow& Row){return Row.ContenderId==Id;}):nullptr;
}
// 淫人王: a round robin record in words ("4 胜 1 负", "3 胜 1 平 1 负").
FString BrawlRecordOf(const FLDResultRow& Row)
{
    return Row.BrawlDraws>0?FString::Printf(TEXT("%d 胜 %d 平 %d 负"),Row.BrawlWins,Row.BrawlDraws,Row.BrawlLosses)
        :FString::Printf(TEXT("%d 胜 %d 负"),Row.BrawlWins,Row.BrawlLosses);
}
}

void ULDResultReport::MomentLines(const FLDResultView& Result,FString& OutTitle,FString& OutName,FString& OutReason)
{
    const FLDResultRow* Champion=RowOf(Result,Result.Winner);
    OutName=Champion?Champion->Name:FString();
    OutReason.Reset();
    if(!Champion)
    {
        OutTitle=TEXT("无人获胜");
        if(Result.Reason==ELDMatchEndReason::HostEnded){OutReason=TEXT("房主结束了对局");}
        else if(Result.Reason==ELDMatchEndReason::NoChampion&&!Result.Rows.IsEmpty())
        {
            OutReason=Result.Rows.ContainsByPredicate([](const FLDResultRow& Row){return Row.TurfScore>0;})
                ?TEXT("时间到，未能分出胜负"):TEXT("时间到，没人交成徽章");
        }
        return;
    }
    OutTitle=TEXT("淫人王");
    if(Champion->BrawlPlace>0){OutReason=TEXT("赢下冠军战 · 循环赛 ")+BrawlRecordOf(*Champion);return;}
    const int32 Score=Champion->TurfScore;
    switch(Result.Decider)
    {
    case ELDResultDecider::Delivery: OutReason=FString::Printf(TEXT("交了第 %d 枚徽章"),Result.DecidingEmblem);break;
    case ELDResultDecider::Score: OutReason=FString::Printf(TEXT("时间到 · 徽章最多（%d 枚）"),Score);break;
    case ELDResultDecider::EarlierScore: OutReason=FString::Printf(TEXT("同为 %d 枚，%s 最先交到第 %d 枚"),Score,*Champion->Name,Score);break;
    case ELDResultDecider::Sprays: OutReason=FString::Printf(TEXT("时间到 · 交章打平 · 喷满最多（%u 次）"),Champion->CompletedSprays);break;
    default: OutReason=Result.Reason==ELDMatchEndReason::ScoreTimeout?FString(TEXT("时间到，按终局排名获胜")):FString(TEXT("本局未记录决胜过程"));break;
    }
}

FString ULDResultReport::SealOf(const FLDResultView& Result)
{
    const FLDResultRow* Champion=RowOf(Result,Result.Winner);
    if(!Champion){return FString();}
    if(Champion->BrawlPlace>0){return TEXT("冠军战定局！");}
    return Result.Decider==ELDResultDecider::Delivery?FString(LDTerms::SealDelivery):FString(LDTerms::SealTimeout);
}

FString ULDResultReport::VerdictOf(const FLDResultView& Result,const FString& WinnerName,bool& bOutCrowned)
{
    bOutCrowned=Result.Winner.IsValid()&&!WinnerName.IsEmpty();
    if(!bOutCrowned){FString Title,Name,Reason;MomentLines(Result,Title,Name,Reason);return Reason.IsEmpty()?Title:Reason+TEXT(" · ")+Title;}
    if(const FLDResultRow* Champion=RowOf(Result,Result.Winner);Champion&&Champion->BrawlPlace>0){return WinnerName+TEXT(" 赢下冠军战 · ");}
    switch(Result.Decider)
    {
    case ELDResultDecider::Score: return WinnerName+TEXT(" 时间到徽章最多 · ");
    case ELDResultDecider::EarlierScore: return WinnerName+TEXT(" 同分先交到 · ");
    case ELDResultDecider::Sprays: return WinnerName+TEXT(" 同分喷成最多 · ");
    default: return WinnerName+(Result.Decider==ELDResultDecider::Delivery?TEXT(" 交够了徽章 · "):TEXT(" · "));
    }
}

namespace
{
// P3-E strip wording. A seat is named by its row ("你" for the own seat); the clock is the match's. Phase 4 A7: NameCap > 0
// cuts a longer name to NameCap characters and "…" (a surrogate pair stays whole).
FString StripSeatName(const FLDResultView& Result,int32 Seat,int32 SelfSeat,int32 NameCap=0)
{
    if(Seat!=INDEX_NONE&&Seat==SelfSeat){return TEXT("你");}
    if(!Result.Rows.IsValidIndex(Seat)){return TEXT("无人");}
    const FString& Name=Result.Rows[Seat].Name;
    if(NameCap<=0||Name.Len()<=NameCap){return Name;}
    FString Cut=Name.Left(NameCap);
    if(StringConv::IsHighSurrogate(uint32(Cut[Cut.Len()-1]))){Cut.LeftChopInline(1);}
    return Cut+TEXT("…");
}
FString StripClock(const FLDResultView& Result,int64 AtMs)
{
    const int64 Seconds=FMath::Max<int64>(0,AtMs-Result.StartedAtMs)/1000;
    return FString::Printf(TEXT("%02lld:%02lld"),Seconds/60,Seconds%60);
}
// Seconds to the hundredth with trailing zeros dropped: "12.35", "0.4", "3".
FString StripSeconds(int64 Ms)
{
    FString Text=FString::Printf(TEXT("%.2f"),double(FMath::Max<int64>(0,Ms))/1000.);
    while(Text.EndsWith(TEXT("0"))){Text.LeftChopInline(1);}
    Text.RemoveFromEnd(TEXT("."));
    return Text;
}
FString StripWaveMark(int32 Wave)
{
    return Wave>=1&&Wave<=20?FString::Chr(TCHAR(0x2460+Wave-1)):FString::Printf(TEXT("第%d波"),Wave);
}
// Phase 4R: a name ending in a Latin letter or digit ("AI 对手 1") keeps a space before the verb that follows it, so the
// number never runs into the word; a Chinese name ("阿强喷成") or a cut one ("…喷成") reads joined as before.
FString StripNameVerb(const FString& Name,const TCHAR* Verb)
{
    const bool bSpaced=!Name.IsEmpty()&&FChar::IsAlnum(Name[Name.Len()-1])&&Name[Name.Len()-1]<128;
    return Name+(bSpaced?TEXT(" "):TEXT(""))+Verb;
}
const TCHAR* StripLossWords(ELDResultWaveLoss Loss)
{
    switch(Loss)
    {
    case ELDResultWaveLoss::Shot: return TEXT("被击落");
    case ELDResultWaveLoss::Pickpocket: return TEXT("被掏兜");
    case ELDResultWaveLoss::Left: return TEXT("离场掉章");
    default: return TEXT("");
    }
}
// One wave as a chip: who sprayed it, how it first left a carrier's hands, then how it ended.
FString StripChipText(const FLDResultView& Result,const FLDResultWaveSummary& Wave,int32 SelfSeat,bool bDecisive,int32 NameCap=0)
{
    FString Text=StripWaveMark(Wave.Wave)+TEXT(" ");
    const FString Sprayer=StripSeatName(Result,Wave.SprayerSeat,SelfSeat,NameCap);
    const bool bSolo=Wave.FirstLoss==ELDResultWaveLoss::None&&Wave.HandChanges==0;
    if(Wave.Outcome==ELDResultWaveOutcome::Delivered&&bSolo&&Wave.SprayerSeat!=INDEX_NONE&&Wave.OutcomeSeat==Wave.SprayerSeat)
    {
        return Text+StripNameVerb(Sprayer,TEXT("独喷 › "))+(bDecisive?TEXT("★绝杀 "):TEXT("交成 "))+StripClock(Result,Wave.OutcomeAtMs);
    }
    Text+=Wave.SprayerSeat==INDEX_NONE?FString(TEXT("章落地")):StripNameVerb(Sprayer,TEXT("喷成"));
    if(Wave.FirstLoss!=ELDResultWaveLoss::None)
    {
        const FString Loser=Wave.FirstLoserSeat==Wave.SprayerSeat?FString():StripSeatName(Result,Wave.FirstLoserSeat,SelfSeat,NameCap);
        Text+=TEXT(" › ")+StripNameVerb(Loser,StripLossWords(Wave.FirstLoss));
    }
    if(Wave.HandChanges>1){Text+=FString::Printf(TEXT(" › 易手 %d 次"),int32(Wave.HandChanges));}
    switch(Wave.Outcome)
    {
    case ELDResultWaveOutcome::Delivered:
    {
        const TCHAR* How=Wave.SprayerSeat==INDEX_NONE?TEXT("拾章"):Wave.OutcomeSeat==Wave.SprayerSeat?TEXT("夺回"):TEXT("截胡");
        Text+=FString(TEXT(" › "))+(bDecisive?TEXT("★"):TEXT(""))+StripNameVerb(StripSeatName(Result,Wave.OutcomeSeat,SelfSeat,NameCap),How)
            +(bDecisive?TEXT("绝杀 "):TEXT("交成 "))+StripClock(Result,Wave.OutcomeAtMs);
        break;
    }
    case ELDResultWaveOutcome::Expired:
        Text+=TEXT(" › 超时消散");
        if(Wave.ShortMs>0){Text+=FString::Printf(TEXT("（差 %s 秒交成）"),*StripSeconds(Wave.ShortMs));}
        break;
    default:
        Text+=TEXT(" › 收场未完");
        if(Wave.OutcomeSeat!=INDEX_NONE){Text+=TEXT(" · ")+StripNameVerb(StripSeatName(Result,Wave.OutcomeSeat,SelfSeat,NameCap),TEXT("持章"));}
        if(Wave.ShortMs>0){Text+=FString::Printf(TEXT("（差 %s 秒交成）"),*StripSeconds(Wave.ShortMs));}
        break;
    }
    return Text;
}
}

ULDResultReport::FWaveStrip ULDResultReport::WaveStrip(const FLDResultView& Result,const FGuid& SelfId)
{
    FWaveStrip Out;
    if(Result.Rows.IsEmpty()||Result.Reason==ELDMatchEndReason::None){return Out;}
    const auto SeatOfId=[&Result](const FGuid& Id)
    {return Id.IsValid()?Result.Rows.IndexOfByPredicate([&Id](const FLDResultRow& Row){return Row.ContenderId==Id;}):int32(INDEX_NONE);};
    const int32 SelfSeat=SeatOfId(SelfId),ChampionSeat=SeatOfId(Result.Winner);
    int32 TopScore=0,Delivered=0;
    for(const FLDResultRow& Row:Result.Rows){TopScore=FMath::Max(TopScore,Row.TurfScore);Delivered+=FMath::Max(0,Row.TurfScore);}
    const FString Winner=StripSeatName(Result,ChampionSeat,SelfSeat);
    if(ChampionSeat!=INDEX_NONE&&Result.Rows[ChampionSeat].BrawlPlace>0)
    {
        Out.Ending=EStripEnding::Factual;
        Out.Lead=Winner+TEXT(" 赢下冠军战 · 循环赛 ")+BrawlRecordOf(Result.Rows[ChampionSeat]);
        return Out;
    }
    if(Result.Reason==ELDMatchEndReason::ScoreReached&&ChampionSeat!=INDEX_NONE){Out.Ending=EStripEnding::Decisive;}
    else if(Result.Reason==ELDMatchEndReason::ScoreTimeout&&ChampionSeat!=INDEX_NONE)
    {
        Out.Ending=Result.Decider==ELDResultDecider::EarlierScore||Result.Decider==ELDResultDecider::Sprays?EStripEnding::TimeoutTie:EStripEnding::TimeoutCount;
    }
    else if(Result.Reason==ELDMatchEndReason::NoChampion&&TopScore==0){Out.Ending=EStripEnding::ZeroEmblems;}
    else{Out.Ending=EStripEnding::Factual;}

    switch(Out.Ending)
    {
    case EStripEnding::Factual:
        // One factual line: how the match stopped and what the waves came to.
        if(Result.Reason==ELDMatchEndReason::HostEnded)
        {
            Out.Lead=Result.Waves.IsEmpty()?FString(TEXT("房主提前结束 · 终局还没出徽章"))
                :FString::Printf(TEXT("房主提前结束 · 已出 %d 波徽章 · 交成 %d 枚"),Result.Waves.Last().Wave,Delivered);
        }
        else
        {
            const int32 Tied=Result.Rows.FilterByPredicate([TopScore](const FLDResultRow& Row){return Row.TurfScore==TopScore;}).Num();
            Out.Lead=Tied>1?FString::Printf(TEXT("时间到 · 最高 %d 枚打平，先后与喷满也分不开 · 无人封王"),TopScore)
                :FString(TEXT("场上没人留到收场 · 无人封王"));
        }
        return Out;
    case EStripEnding::ZeroEmblems:
    {
        TArray<const FLDResultRow*> Sprayers;
        for(const FLDResultRow& Row:Result.Rows){if(Row.CompletedSprays>0){Sprayers.Add(&Row);}}
        Sprayers.StableSort([](const FLDResultRow& A,const FLDResultRow& B){return A.CompletedSprays>B.CompletedSprays;});
        TArray<FString> Parts;
        for(int32 Index=0;Index<Sprayers.Num()&&Index<3;++Index)
        {
            const int32 Seat=SeatOfId(Sprayers[Index]->ContenderId);
            Parts.Add(FString::Printf(TEXT("%s ×%u"),*StripSeatName(Result,Seat,SelfSeat),Sprayers[Index]->CompletedSprays));
        }
        Out.Lead=Parts.IsEmpty()?FString(TEXT("无人交章 · 无人喷满")):TEXT("无人交章 · 喷满 ")+FString::Join(Parts,TEXT(" · "));
        break;
    }
    case EStripEnding::TimeoutCount:
        Out.Lead=FString::Printf(TEXT("时间到 · %s %d 枚最多"),*Winner,Result.Rows[ChampionSeat].TurfScore);
        break;
    case EStripEnding::TimeoutTie:
    {
        const FLDResultRow& Top=Result.Rows[ChampionSeat];
        if(Result.Decider==ELDResultDecider::Sprays)
        {
            uint32 Next=0;
            for(const FLDResultRow& Row:Result.Rows)
            {if(&Row!=&Top&&Row.TurfScore==Top.TurfScore){Next=FMath::Max(Next,Row.CompletedSprays);}}
            Out.Lead=FString::Printf(TEXT("同为 %d 枚、同刻交到 · %s 多喷满 %u 次"),Top.TurfScore,*Winner,Top.CompletedSprays-FMath::Min(Next,Top.CompletedSprays));
        }
        else
        {
            // The exact lead over the nearest rival on the same score.
            int64 Lead=MAX_int64;
            for(const FLDResultRow& Row:Result.Rows)
            {
                if(&Row!=&Top&&Row.TurfScore==Top.TurfScore&&Row.TurfReachedAtMs>Top.TurfReachedAtMs)
                {Lead=FMath::Min(Lead,Row.TurfReachedAtMs-Top.TurfReachedAtMs);}
            }
            Out.Lead=Lead==MAX_int64||Top.TurfReachedAtMs<=0?FString::Printf(TEXT("同为 %d 枚 · %s 先交到"),Top.TurfScore,*Winner)
                :FString::Printf(TEXT("同为 %d 枚 · %s 早 %s 秒交到"),Top.TurfScore,*Winner,*StripSeconds(Lead));
        }
        break;
    }
    default: break;
    }
    // The winning delivery: the champion's latest delivered wave.
    int32 Decisive=INDEX_NONE;
    if(Out.Ending==EStripEnding::Decisive)
    {
        for(int32 Index=Result.Waves.Num()-1;Index>=0&&Decisive==INDEX_NONE;--Index)
        {
            const FLDResultWaveSummary& Wave=Result.Waves[Index];
            if(Wave.Outcome==ELDResultWaveOutcome::Delivered&&Wave.OutcomeSeat==ChampionSeat){Decisive=Index;}
        }
        if(Result.Waves.IsEmpty()){Out.Lead=FString::Printf(TEXT("%s 交成第 %d 枚封王"),*Winner,Result.DecidingEmblem);}
    }
    for(int32 Index=0;Index<Result.Waves.Num();++Index)
    {
        const FLDResultWaveSummary& Wave=Result.Waves[Index];
        FWaveChip& Chip=Out.Chips.AddDefaulted_GetRef();
        Chip.Wave=Wave.Wave;
        Chip.bDecisive=Index==Decisive;
        Chip.Text=StripChipText(Result,Wave,SelfSeat,Chip.bDecisive);
        Chip.ShortText=StripChipText(Result,Wave,SelfSeat,Chip.bDecisive,StripChipNameMax);
        Chip.bOwnLost=SelfSeat!=INDEX_NONE&&(Wave.FirstLoserSeat==SelfSeat||Wave.LastLoserSeat==SelfSeat)
            &&!(Wave.Outcome==ELDResultWaveOutcome::Delivered&&Wave.OutcomeSeat==SelfSeat);
    }
    return Out;
}

ULDResultReport::FStripFit ULDResultReport::FitStrip(const FWaveStrip& InStrip,float X,float Right,float Gap,TFunctionRef<float(const FString&)> ChipW)
{
    FStripFit Out;
    const int32 Count=InStrip.Chips.Num();
    Out.First=Count;
    if(Count==0){return Out;}
    const auto Earlier=[&ChipW,Gap](int32 Before){return Before>0?ChipW(FString::Printf(TEXT("前 %d 波"),Before))+Gap:0.f;};
    Out.bShort=X+ChipW(InStrip.Chips.Last().Text)+Gap+Earlier(Count-1)>Right;
    float Need=0.f;
    while(Out.First>0)
    {
        const FWaveChip& Chip=InStrip.Chips[Out.First-1];
        const float Width=ChipW(Out.bShort?Chip.ShortText:Chip.Text)+Gap;
        // The last wave always stands; the earlier ones only while they fit.
        if(Out.First<Count&&X+Need+Width+Earlier(Out.First-1)>Right){break;}
        Need+=Width;--Out.First;
    }
    return Out;
}

void ULDResultReport::SetMoment(float Age)
{
    const bool bWas=MomentAge>=0.f;
    MomentAge=Age;
    if(Age>=0.f){MomentLines(ShownView,MomentTitle,MomentName,MomentReason);MomentSeal=SealOf(ShownView);}
    if(bWas||Age>=0.f){Invalidate(EInvalidateWidgetReason::Paint);}
}

TSharedRef<SWidget> ULDResultReport::RebuildWidget()
{
    if(!WidgetTree->RootWidget){WidgetTree->RootWidget=WidgetTree->ConstructWidget<UCanvasPanel>();}
    SetVisibility(ESlateVisibility::Visible);
    return Super::RebuildWidget();
}

const FSlateBrush* ULDResultReport::Brush(const FString& Key,const FString& Asset)
{
    if(Key.IsEmpty()){return nullptr;}
    if(const TSharedPtr<FSlateBrush>* Known=Brushes.Find(Key)){return Known->Get();}
    UTexture2D* Texture=Asset.IsEmpty()?LDUIIcons::Find(Key):LoadObject<UTexture2D>(nullptr,*Asset);
    if(!Texture){Brushes.Add(Key,nullptr);return nullptr;}
    Textures.Add(Key,Texture);
    TSharedPtr<FSlateBrush> Made=MakeShared<FSlateBrush>();
    Made->SetResourceObject(Texture);Made->ImageSize=FVector2D(Texture->GetSizeX(),Texture->GetSizeY());Made->DrawAs=ESlateBrushDrawType::Image;
    Brushes.Add(Key,Made);
    return Made.Get();
}

const ULDResultReport::FSeat* ULDResultReport::SeatOf(const FGuid& Id) const
{
    return Seats.FindByPredicate([&Id](const FSeat& Seat){return Seat.Id==Id;});
}

void ULDResultReport::Present(const FLDResultView& Result,const FGuid& SelfId,const FLDDamageSummaryView& Summary,const FLDDemoContentDefinitions* Content,const FLDDemoContentSnapshot* Snapshot)
{
    const uint64 SummaryKey=HashCombine(HashCombine(GetTypeHash(Summary.ResultId),GetTypeHash(Summary.Lines.Num())),GetTypeHash(Summary.Seats.Num()));
    if(Result.ResultId==ShownResult&&Result.ResultSerial==ShownSerial&&SelfId==ShownSelf&&SummaryKey==ShownSummary&&Content==ShownContent){return;}
    const bool bNewResult=Result.ResultId!=ShownResult||Result.ResultSerial!=ShownSerial;
    ShownResult=Result.ResultId;ShownSerial=Result.ResultSerial;ShownSelf=SelfId;ShownSummary=SummaryKey;ShownContent=Content;
    if(bNewResult){ShownView=Result;}
    Seats.Reset();Order.Reset();Places.Reset();bBrawl=false;Self=INDEX_NONE;WinnerSeat=INDEX_NONE;StatNames.Reset();bSkillsWhole=false;
    WinScore=Content?int32(Content->Parameters.TurfWinScore):0;
    const TArray<const FLDDemoStatDefinition*> Stats=Content?Content->StatsInDesignOrder():TArray<const FLDDemoStatDefinition*>();
    for(const FLDDemoStatDefinition* Stat:Stats){StatNames.Add(LDHUD::ContentName(Content,Stat->Id));}
    for(int32 Tier=1;Tier<=LDMilestones::TopTier;++Tier)
    {
        TierPoints[Tier-1]=Content?int32(LDMilestones::Threshold(Content->Parameters.Milestone,Tier)):0;
    }
    Catalog=Content;
    int32 SeatNow=INDEX_NONE;
    const auto Icon=[this,Content,&SeatNow](FName Id,EItem Kind,uint8 Level)
    {
        FItem Item;Item.Id=Id;Item.Kind=Id.IsNone()?EItem::None:Kind;Item.Level=FMath::Max<uint8>(1,Level);Item.Seat=SeatNow;
        Item.IconId=Id.IsNone()?FString():LDHUD::ContentIconId(Content,Id.ToString());
        Brush(Item.IconId,FString());
        return Item;
    };
    // Rows follow the locked start roster: a row's index is its seat.
    for(int32 Index=0;Index<Result.Rows.Num();++Index)
    {
        const FLDResultRow& Row=Result.Rows[Index];
        FSeat& Seat=Seats.AddDefaulted_GetRef();
        Seat.Id=Row.ContenderId;Seat.Seat=Index;Seat.Name=Row.Name;Seat.bLeft=Row.bLeft;
        Seat.bWinner=Result.Winner.IsValid()&&Row.ContenderId==Result.Winner;Seat.bSelf=SelfId.IsValid()&&Row.ContenderId==SelfId;
        Seat.Sprays=int64(Row.CompletedSprays);
        Seat.Kills=int64(Row.Kills);Seat.Deaths=int64(Row.Deaths);Seat.Assists=int64(Row.Assists);Seat.Level=Row.FinalLevel;
        Seat.bCombat=Row.Combat.bAvailable;
        Seat.Damage=double(Row.Combat.HitToPlayersP2+Row.Combat.ReactionToPlayersP2)/100.;
        Seat.Taken=double(Row.Combat.DamageTakenP2)/100.;
        Seat.bBuild=Row.Build.bAvailable;
        SeatNow=Index;
        // The frozen final attributes; the bonus terms are the final minus the character's base and level growth.
        if(Row.Combat.bAvailable&&!Row.Combat.Attributes.IsEmpty())
        {
            const auto P2=[&Row](ELDProjectedAttribute Attribute)
            {
                const FLDResultAttribute* Found=Row.Combat.Attributes.FindByPredicate([Attribute](const FLDResultAttribute& Each){return Each.Attribute==uint8(Attribute);});
                return Found&&Found->Value.Denominator>0?Found->Value.Numerator*100/Found->Value.Denominator:int64(0);
            };
            Seat.Stats.Level=FMath::Max<uint8>(1,Row.FinalLevel);
            Seat.Stats.ADP2=P2(ELDProjectedAttribute::AD);Seat.Stats.APP2=P2(ELDProjectedAttribute::AP);Seat.Stats.MaxHPP2=P2(ELDProjectedAttribute::MaxHP);
            Seat.Stats.ResistP2=P2(ELDProjectedAttribute::Resist);
            if(Snapshot)
            {
                const FLDAttributeProjectionResult Bare=LDAttributeProjection::Project(FLDAttributeBuildValues(Seat.Stats.Level,{}),*Snapshot);
                if(Bare.IsSuccess())
                {
                    Seat.Stats.BonusMaxHPP2=FMath::Max<int64>(0,Seat.Stats.MaxHPP2-Bare.Value->Final.MaxHPP2);
                }
            }
            Seat.bStats=true;
        }
        for(const FLDResultBuildActive& Active:Row.Build.Actives){if(Active.Slot<3){Seat.HostActive[Active.Slot]=Icon(Active.DefinitionId,EItem::Active,Row.FinalLevel);}}
        for(const FLDResultBuildCard& Card:Row.Build.Cards)
        {
            int32 Host=4;
            if(Card.Target==ELDResultBuildTarget::Dash){Host=3;}
            else if(Card.Target==ELDResultBuildTarget::Active)
            {
                const FLDResultBuildActive* On=Row.Build.Actives.FindByPredicate([&Card](const FLDResultBuildActive& A){return A.DefinitionId==Card.TargetId;});
                Host=On&&On->Slot<3?On->Slot:4;
            }
            Seat.HostCards[Host].Add(Icon(Card.DefinitionId,EItem::Card,Row.FinalLevel));
        }
        Seat.TurfScore=Row.TurfScore;
        Seat.BrawlPlace=Row.BrawlPlace;
        if(Row.BrawlPlace>0){bBrawl=true;Seat.BrawlNetKOs=Row.BrawlNetKOs;Seat.BrawlRecord=BrawlRecordOf(Row);}
        Seat.StyleTitle=Row.StyleTitle;
        Seat.Points=Row.Build.StatPoints;
        if(Seat.bWinner){WinnerSeat=Index;}
        if(Seat.bSelf){Self=Index;}
        Order.Add(Index);
    }
    // The match's own order: delivered emblems decide, completed sprays only separate equal scores; the authoritative winner
    // is always first (a timeout tie goes to whoever reached the score first). FL-05: tied seats list by damage dealt, then seat.
    const auto KeyOf=[this](int32 Index)
    {
        const FSeat& Each=Seats[Index];
        return LDHUD::FStandingKey{Each.bWinner,Each.TurfScore,Each.Sprays,Each.Damage,Each.Seat};
    };
    Order.StableSort([&KeyOf](int32 A,int32 B){return LDHUD::StandsBefore(KeyOf(A),KeyOf(B));});
    // FL-05: seats equal on every key share their place.
    {
        TArray<LDHUD::FStandingKey> Keys;
        for(const int32 Index:Order){Keys.Add(KeyOf(Index));}
        Places=LDHUD::StandingPlaces(Keys);
    }
    // 淫人王: the placement round decides every place.
    if(bBrawl)
    {
        const auto PlaceOf=[this](int32 Index){return Seats[Index].BrawlPlace>0?Seats[Index].BrawlPlace:MAX_int32;};
        Order.StableSort([&PlaceOf](int32 A,int32 B){return PlaceOf(A)<PlaceOf(B);});
        for(int32 Place=0;Place<Order.Num();++Place){Places[Place]=Place+1;}
    }
    const FSeat* Winner=WinnerSeat!=INDEX_NONE?&Seats[WinnerSeat]:nullptr;
    Verdict=VerdictOf(Result,Winner?Winner->Name:FString(),bCrowned);
    Strip=WaveStrip(Result,SelfId);
    const int64 Seconds=FMath::Max<int64>(0,Result.DurationMs)/1000;
    Duration=FString::Printf(TEXT("本局 %lld:%02lld"),Seconds/60,Seconds%60);
    // Where each seat's damage came from (its top four sources): the own full summary for the own seat, the seats' list of
    // exactly this result for the others.
    for(FSeat& Seat:Seats)
    {
        const LDHUD::FDamageListView Damage=Seat.bSelf?LDHUD::DamageSummary(Summary,Result,Content):LDHUD::SeatDamageSummary(Summary,Result,Seat.Id,Content);
        Seat.bSources=Damage.bAvailable;
        for(int32 Index=0;Index<Damage.Shares.Num()&&Seat.Sources.Num()<4;++Index)
        {
            const LDHUD::FDamageShareRow& Share=Damage.Shares[Index];
            Seat.Sources.Add({Share.IconId,Share.Glyph,Share.Name,Share.PercentText,SourceTrack*Share.Share});
            Brush(Share.IconId,FString());
        }
        // 终局技能输出: the slot damage and each Q/W/E skill as the frozen build held it (its cards on that skill).
        Seat.Skills=SkillDamageOf(Summary,Result,Seat.Id);
        if(Seat.Skills.bAvailable){bSkillsWhole=Seat.Skills.bWholeMatch;}
        const FLDResultBuild& Frozen=Result.Rows[Seat.Seat].Build;
        FLDProgressionView Held;
        Held.bValid=Frozen.bAvailable;
        for(const FLDResultBuildCard& Card:Frozen.Cards)
        {
            if(Card.Target!=ELDResultBuildTarget::Active){continue;}
            FLDCardInstanceView& On=Held.Cards.AddDefaulted_GetRef();
            On.DefinitionId=Card.DefinitionId;
            On.Target.Kind=ELDCardTargetKind::Skill;On.Target.Active=Card.TargetId;On.Target.Element=Card.Element;
        }
        for(const FLDResultBuildActive& Active:Frozen.Actives)
        {
            if(Active.Slot>=3||Active.DefinitionId.IsNone()){continue;}
            const LDHUD::FComposedIcon Composed=LDHUD::ComposedIcon(Content,&Held,Active.DefinitionId);
            Seat.SlotIcon[Active.Slot]=Composed.BaseIconId;Seat.SlotEmblem[Active.Slot]=Composed.EmblemIconId;
            Brush(Composed.BaseIconId,FString());Brush(Composed.EmblemIconId,FString());
            const FString ActiveId=Active.DefinitionId.ToString();
            const FLDDemoAbilityDefinition* Delivery=LDHUD::CraftedAbility(Content,Active.DefinitionId);
            const LDHUD::FInstalledBuild Installed=Delivery?LDHUD::InstalledBuild(Held,Active.DefinitionId,Content):LDHUD::FInstalledBuild();
            Seat.SlotName[Active.Slot]=Delivery?LDHUD::CraftedName(*Content,*Delivery,Installed.Cards,Installed.Elements):LDHUD::ContentName(Content,ActiveId);
            if(Seat.SlotName[Active.Slot].IsEmpty()){Seat.SlotName[Active.Slot]=ActiveId;}
        }
    }
    // The comparison starts on the winner (on the own win: the next seat in the match's own order).
    if(bNewResult||!SeatOf(CompareWith)||(Self!=INDEX_NONE&&CompareWith==Seats[Self].Id))
    {
        int32 Pick=WinnerSeat!=INDEX_NONE&&WinnerSeat!=Self?WinnerSeat:INDEX_NONE;
        for(int32 Index=0;Pick==INDEX_NONE&&Index<Order.Num();++Index){if(Order[Index]!=Self){Pick=Order[Index];}}
        CompareWith=Pick!=INDEX_NONE?Seats[Pick].Id:FGuid();
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

TArray<LDResultAwards::FAward> ULDResultReport::Awards() const
{
    TArray<LDResultAwards::FFigures> Rows;
    for(const int32 Index:Order){const FSeat& Seat=Seats[Index];Rows.Add({Seat.Damage,Seat.Taken,Seat.Kills,Seat.Assists,Seat.bCombat});}
    return LDResultAwards::Of(Rows);
}
void ULDResultReport::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    Super::NativeTick(Geometry,DeltaSeconds);
    // Each stamp sounds as it lands.
    if(RevealedAt<0.||MomentAge>=0.f||!IsVisible()){return;}
    const int32 Count=Awards().Num();
    if(StampsHeard>=Count){return;}
    if(FPlatformTime::Seconds()-RevealedAt>=LDResultAwards::LandsAt(StampsHeard)+LDResultAwards::StampSeconds*.4)
    {
        ++StampsHeard;
        LDWidgets::PlayCue(this,ELDAudioCue::UIInstall);
    }
}

void ULDResultReport::Compare(const FGuid& Contender)
{
    if(CompareWith==Contender||!SeatOf(Contender)||(Self!=INDEX_NONE&&Seats[Self].Id==Contender)){return;}
    ComparedBefore=CompareWith;ComparedAt=FPlatformTime::Seconds();
    CompareWith=Contender;
    Invalidate(EInvalidateWidgetReason::Paint);
}

float ULDResultReport::RowIn(float Age,int32 Place)
{
    // Eight rows 35 ms apart; the last one settles inside RevealSeconds.
    return Age<0.f?1.f:LDTween::Progress(Age-.04f-.035f*float(FMath::Clamp(Place,0,7)),.18,LDTween::ECurve::EaseOut);
}

float ULDResultReport::CountIn(float Age)
{
    return Age<0.f?1.f:LDTween::Progress(Age,RevealSeconds,LDTween::ECurve::EaseOut);
}

float ULDResultReport::SkillRollIn(float Age)
{
    return Age<0.f?1.f:LDTween::Progress(Age,SkillRollSeconds,LDTween::ECurve::EaseOut);
}

int32 ULDResultReport::TopSkillSlot(const FSkillDamage& Skills)
{
    if(!Skills.bAvailable){return INDEX_NONE;}
    int32 Top=INDEX_NONE;
    for(int32 Index=0;Index<LDDamageRecap::SkillSlots;++Index)
    {
        if(Skills.P2[Index]>0&&(Top==INDEX_NONE||Skills.P2[Index]>Skills.P2[Top])){Top=Index;}
    }
    return Top;
}

bool ULDResultReport::SourcesOf(const FGuid& Contender,TArray<FString>& OutNames,TArray<FString>& OutPercents,TArray<float>* OutWidths) const
{
    OutNames.Reset();OutPercents.Reset();
    if(OutWidths){OutWidths->Reset();}
    const FSeat* Seat=SeatOf(Contender);
    if(!Seat||!Seat->bSources){return false;}
    for(const FSource& Source:Seat->Sources)
    {
        OutNames.Add(Source.Name);OutPercents.Add(Source.Percent);
        if(OutWidths){OutWidths->Add(Source.Width);}
    }
    return true;
}

ULDResultReport::FSkillDamage ULDResultReport::SkillDamageOf(const FLDDamageSummaryView& Summary,const FLDResultView& Result,const FGuid& Contender)
{
    FSkillDamage Out;
    if(!Result.ResultId.IsValid()||Summary.ResultId!=Result.ResultId||Summary.Match!=Result.Generation||!Contender.IsValid()){return Out;}
    const auto Held=[](const FLDSeatDamageView& Each)
    {return Each.bAvailable&&Each.SlotFinalP2.Num()==LDDamageRecap::SkillSlots&&Each.SlotMatchP2.Num()==LDDamageRecap::SkillSlots;};
    const FLDSeatDamageView* Seat=Summary.Seats.FindByPredicate([&Contender](const FLDSeatDamageView& Each){return Each.Contender==Contender;});
    if(!Seat||!Held(*Seat)){return Out;}
    // One span for the whole page: the final field once anyone dealt damage there.
    int64 FinalP2=0,MatchP2=0;
    for(const FLDSeatDamageView& Each:Summary.Seats)
    {
        if(!Held(Each)){continue;}
        for(int32 Index=0;Index<LDDamageRecap::SkillSlots;++Index){FinalP2+=Each.SlotFinalP2[Index];MatchP2+=Each.SlotMatchP2[Index];}
    }
    Out.bAvailable=true;
    Out.bWholeMatch=FinalP2<=0&&MatchP2>0;
    const TArray<int64>& Span=Out.bWholeMatch?Seat->SlotMatchP2:Seat->SlotFinalP2;
    for(int32 Index=0;Index<LDDamageRecap::SkillSlots;++Index){Out.P2[Index]=FMath::Max<int64>(0,Span[Index]);Out.TotalP2+=Out.P2[Index];}
    for(int32 Index=0;Index<LDDamageRecap::SkillSlots;++Index)
    {Out.Share[Index]=Out.TotalP2>0?float(FMath::Clamp(double(Out.P2[Index])/double(Out.TotalP2),0.,1.)):0.f;}
    return Out;
}

void ULDResultReport::SkillDamageHeading(bool bWholeMatch,FString& OutTitle,FString& OutSubtitle)
{
    OutTitle=bWholeMatch?TEXT("整局技能输出 · Q / W / E"):TEXT("终局技能输出 · Q / W / E");
    OutSubtitle=bWholeMatch?TEXT("整局技能伤害"):TEXT("终局技能伤害");
}

FString ULDResultReport::SkillDamageText(int64 P2,float Share)
{
    return FString::Printf(TEXT("%s · %.0f%%"),*ResultSkillFigure(P2),FMath::Clamp(Share,0.f,1.f)*100.f);
}

bool ULDResultReport::SkillsOf(const FGuid& Contender,FSkillDamage& Out) const
{
    const FSeat* Seat=SeatOf(Contender);
    Out=Seat?Seat->Skills:FSkillDamage();
    return Out.bAvailable;
}

FReply ULDResultReport::NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FVector2D At=(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())-Origin)/FMath::Max(Scale,.01f);
    for(const TPair<FBox2D,FGuid>& Pick:PickRects)
    {
        if(!Pick.Key.IsInside(At)){continue;}
        if(Pick.Value!=CompareWith){LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);}
        Compare(Pick.Value);
        return FReply::Handled();
    }
    return Super::NativeOnMouseButtonDown(Geometry,Event);
}

FReply ULDResultReport::NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FVector2D At=(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())-Origin)/FMath::Max(Scale,.01f);
    if(!At.Equals(Pointer,.5)){Pointer=At;Invalidate(EInvalidateWidgetReason::Paint);}
    const TPair<FBox2D,FGuid>* Over=PickRects.FindByPredicate([&At](const TPair<FBox2D,FGuid>& Pick){return Pick.Key.IsInside(At);});
    if(const FGuid Row=Over?Over->Value:FGuid();Row!=HoverRow)
    {
        HoverRow=Row;HoverRowAt=FPlatformTime::Seconds();
        SetCursor(Over?EMouseCursor::Hand:EMouseCursor::Default);
        if(Over){LDWidgets::PlayCue(this,ELDAudioCue::UIHover);}
    }
    return Super::NativeOnMouseMove(Geometry,Event);
}
void ULDResultReport::NativeOnMouseLeave(const FPointerEvent& Event)
{
    Pointer=FVector2D(-1.,-1.);Invalidate(EInvalidateWidgetReason::Paint);
    if(HoverRow.IsValid()){HoverRow.Invalidate();SetCursor(EMouseCursor::Default);}
    Super::NativeOnMouseLeave(Event);
}

int32 ULDResultReport::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    Layer=Super::NativePaint(Args,Geometry,Culling,Elements,Layer,Style,bEnabled);
    if(Seats.IsEmpty()){return Layer;}
    const FVector2D Size(Geometry.GetLocalSize());
    Scale=FMath::Min(float(Size.X)/DesignW,float(Size.Y)/DesignH);
    Origin=(Size-FVector2D(DesignW,DesignH)*Scale)*.5;
    const float S=Scale;
    const float Alpha=Reveal<0.f?1.f:FMath::Clamp(Reveal/.25f,0.f,1.f);
    const LDUIPaint::FContext P(Elements,Layer,Geometry,Alpha);
    const double PaintNow=FPlatformTime::Seconds();
    // What the helpers below paint with: the page, or a row or column in motion.
    const LDUIPaint::FContext* Pen=&P;
    // Design space to local.
    const auto At=[this](float X,float Y){return Origin+FVector2D(X,Y)*Scale;};
    const auto Box=[&At](float X0,float Y0,float X1,float Y1){return FBox2D(At(X0,Y0),At(X1,Y1));};
    const auto Label=[S](float Px,bool bHeavy=true){return LDBroadcastPaint::LabelFont(Px,bHeavy,S);};
    const auto Figure=[S](float Px){return LDBroadcastPaint::FigureFont(Px,S);};
    const auto Text=[&Pen](int32 L,const FString& Value,const FSlateFontInfo& Font,FVector2D Where,const FLinearColor& Ink,FVector2D Align=FVector2D(0.,.5))
    {return LDBroadcastPaint::Text(*Pen,L,Value,Font,Where,Ink,Align);};
    const auto Picture=[&Pen,this](int32 L,const FString& Key,const FBox2D& Where,float Opacity=1.f)
    {
        const TSharedPtr<FSlateBrush>* Found=Brushes.Find(Key);
        if(!Found||!Found->IsValid()){LDBroadcastPaint::Block(*Pen,L,Where,LDBroadcast::Raised);return;}
        FSlateDrawElement::MakeBox(Pen->Elements,L,Pen->Geometry.ToPaintGeometry(FVector2f(Where.GetSize()),FSlateLayoutTransform(FVector2f(Where.Min))),Found->Get(),
            ESlateDrawEffect::None,FLinearColor::White.CopyWithNewOpacity(Pen->Opacity*Opacity));
    };
    ItemRects.Reset();
    PickRects.Reset();
    const auto Tile=[&](int32 L,const FItem& Item,float X,float Y,float Side)
    {
        const FBox2D Where=Box(X,Y,X+Side,Y+Side);
        const FBox2D Design(FVector2D(X,Y),FVector2D(X+Side,Y+Side));
        const bool bHot=Design.IsInside(Pointer);
        LDBroadcastPaint::Block(*Pen,L,Where,LDBroadcast::Panel);
        Picture(L+1,Item.IconId,Where);
        LDBroadcastPaint::Frame(*Pen,L+2,Where,bHot?LDBroadcast::White:LDBroadcast::White.CopyWithNewOpacity(.28f),(bHot?3.f:2.f)*S);
        if(Item.Kind!=EItem::None){ItemRects.Add(TPair<FBox2D,FItem>(Design,Item));}
    };
    const FSeat* Own=Self!=INDEX_NONE?&Seats[Self]:nullptr;

    // ---- the winner moment: only its banner over the world, before the page ---------------------------------------------
    if(MomentAge>=0.f)
    {
        // A2 定局封条: for SealSeconds the corners darken and a gold slab with the verdict slams down askew; the banner follows.
        if(!MomentSeal.IsEmpty()&&MomentAge<SealSeconds)
        {
            const float Slam=LDTween::Progress(MomentAge,.18,LDTween::ECurve::EaseOut);
            LDFx::Vignette(P,Layer+1,Size,LDBroadcast::Ink.CopyWithNewOpacity(.55f*FMath::Clamp(MomentAge/.12f,0.f,1.f)));
            const FVector2D Heart=At(DesignW*.5f,DesignH*.46f);
            const FGeometry SealGeometry=Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(),
                FWidgetTransform(FVector2D::ZeroVector,FVector2D(FMath::Lerp(1.6f,1.f,Slam),FMath::Lerp(1.6f,1.f,Slam)),FVector2D(-12.f,0.f),
                    FMath::Lerp(-9.f,-4.f,Slam)).ToSlateRenderTransform(),
                FVector2f(float(Heart.X/FMath::Max(1.,Size.X)),float(Heart.Y/FMath::Max(1.,Size.Y))));
            const LDUIPaint::FContext SealPen(Elements,Layer,SealGeometry,Alpha*FMath::Clamp(MomentAge/.06f,0.f,1.f));
            const FSlateFontInfo SealFont=Label(96.f);
            const float WordsW=float(LDBroadcastPaint::Measure(MomentSeal,SealFont).X)/FMath::Max(S,.01f);
            const FBox2D Slab=Box(DesignW*.5f-WordsW*.5f-80.f,DesignH*.46f-82.f,DesignW*.5f+WordsW*.5f+80.f,DesignH*.46f+82.f);
            LDBroadcastPaint::FillSlab(SealPen,Layer+3,Slab,LDBroadcast::Gold);
            LDBroadcastPaint::Frame(SealPen,Layer+4,Slab,LDBroadcast::Ink,4.f*S);
            LDBroadcastPaint::Text(SealPen,Layer+5,MomentSeal,SealFont,Slab.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
            LDFx::Burst(P,Layer+6,Slab,LDBroadcast::Gold,MomentAge-.12,1.4f,.3,4.f*S);
            return Layer+7;
        }
        const float BannerAge=MomentAge-(MomentSeal.IsEmpty()?0.f:SealSeconds);
        // The band comes in over 0.3 s; the champion's plate and name land on it a beat later in one blow, and once they
        // stand a band of gold crosses them.
        const float In=FMath::InterpEaseOut(0.f,1.f,FMath::Clamp(BannerAge/.3f,0.f,1.f),2.f);
        constexpr float LandAt=.15f,LandSeconds=.18f;
        const float Landed=LDTween::Progress(BannerAge-LandAt,LandSeconds,LDTween::ECurve::EaseOut);
        const float NameIn=FMath::Clamp((BannerAge-LandAt)/.08f,0.f,1.f);
        const float ReasonIn=FMath::InterpEaseOut(0.f,1.f,FMath::Clamp((BannerAge-LandAt-LandSeconds)/.2f,0.f,1.f),2.f);
        const LDUIPaint::FContext Band=P.WithOpacity(In);
        // Everyone but the champion, in the order they finished.
        TArray<int32> Rest;
        for(int32 Place=0;Place<Order.Num();++Place){if(Order[Place]!=WinnerSeat){Rest.Add(Place);}}
        const bool bRest=WinnerSeat!=INDEX_NONE&&!Rest.IsEmpty()&&!MomentName.IsEmpty();
        const float Y0=700.f,Y1=Y0+(MomentName.IsEmpty()?150.f:bRest?330.f:250.f);
        LDBroadcastPaint::Block(Band,Layer+1,Box(0.f,Y0,DesignW,Y1),LDBroadcast::Ink.CopyWithNewOpacity(.86f));
        LDBroadcastPaint::Block(Band,Layer+2,Box(0.f,Y0,DesignW,Y0+6.f),MomentName.IsEmpty()?LDBroadcast::White:LDBroadcast::Gold);
        if(MomentName.IsEmpty())
        {
            Text(Layer+3,MomentTitle,Label(84.f),At(DesignW*.5f,Y0+78.f),LDBroadcast::White.CopyWithNewOpacity(In),FVector2D(.5,.5));
            return Layer+4;
        }
        const FSeat* Champion=WinnerSeat!=INDEX_NONE?&Seats[WinnerSeat]:nullptr;
        const FSlateFontInfo TitleFont=Label(56.f);
        const float TitleW=float(LDBroadcastPaint::Measure(MomentTitle,TitleFont).X)/FMath::Max(S,.01f);
        const float Gap=28.f,PlateH=96.f,PlateW=Champion?PlateH*1.15f+Gap:0.f;
        // The name takes what the plate, the title and the page margins leave: a long nickname shrinks instead of running off.
        const float NameRoom=DesignW-2.f*72.f-PlateW-TitleW-Gap;
        const float FullW=float(LDBroadcastPaint::Measure(MomentName,Label(104.f)).X)/FMath::Max(S,.01f);
        const float NamePx=FullW>NameRoom&&FullW>0.f?FMath::Max(40.f,104.f*NameRoom/FullW):104.f;
        const FSlateFontInfo NameFont=Label(NamePx);
        const float NameW=float(LDBroadcastPaint::Measure(MomentName,NameFont).X)/FMath::Max(S,.01f);
        float X=DesignW*.5f-(PlateW+TitleW+Gap+NameW)*.5f;
        // Scaled as a whole about the line's middle, so the text keeps its one rasterised size.
        const FVector2D Middle=At(DesignW*.5f,Y0+78.f);
        const FGeometry LandGeometry=Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(),FSlateRenderTransform(FMath::Lerp(1.35f,1.f,Landed)),
            FVector2f(float(Middle.X/FMath::Max(1.,Size.X)),float(Middle.Y/FMath::Max(1.,Size.Y))));
        const LDUIPaint::FContext Lifted(Elements,Layer,Landed<1.f?LandGeometry:Geometry,Alpha*NameIn);
        Pen=&Lifted;
        if(Champion){LDBroadcastPaint::SeatPlate(Lifted,Layer+3,Box(X,Y0+30.f,X+PlateH*1.15f,Y0+30.f+PlateH),Champion->Seat);X+=PlateW;}
        Text(Layer+3,MomentTitle,TitleFont,At(X,Y0+82.f),LDBroadcast::Gold);
        X+=TitleW+Gap;
        Text(Layer+3,MomentName,NameFont,At(X,Y0+76.f),Champion?LDBroadcast::SeatInk(uint8(Champion->Seat)):LDBroadcast::White);
        Pen=&P;
        if(!MomentReason.IsEmpty())
        {Text(Layer+3,MomentReason,Label(36.f,false),At(DesignW*.5f,Y0+190.f),LDBroadcast::White.CopyWithNewOpacity(ReasonIn),FVector2D(.5,.5));}
        if(bRest)
        {
            // The other places line up under the champion one after another: the place, the seat plate and the name.
            const float Cell=FMath::Min(330.f,(DesignW-2.f*72.f)/Rest.Num()),PlateSide=52.f,NameX=46.f+PlateSide*1.15f+10.f;
            const float Left=DesignW*.5f-Cell*Rest.Num()*.5f,Mid=Y0+274.f;
            for(int32 Index=0;Index<Rest.Num();++Index)
            {
                const double Age=double(BannerAge)-(LandAt+LandSeconds+.12)-.08*Index;
                const float Came=LDTween::Progress(Age,.2,LDTween::ECurve::EaseOut);
                if(Came<=0.f){continue;}
                const FSeat& Seat=Seats[Order[Rest[Index]]];
                const FGeometry Dropped=Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(FVector2f(0.f,-30.f*S*(1.f-Came))));
                const LDUIPaint::FContext One(Elements,Layer,Came<1.f?Dropped:Geometry,Alpha*Came);
                Pen=&One;
                const float CellX=Left+Cell*Index;
                Text(Layer+3,FString::FromInt(Places.IsValidIndex(Rest[Index])?Places[Rest[Index]]:Rest[Index]+1),Figure(34.f),At(CellX+38.f,Mid),LDBroadcast::Grey,FVector2D(1.,.5));
                const FBox2D Plate=Box(CellX+46.f,Mid-PlateSide*.5f,CellX+46.f+PlateSide*1.15f,Mid+PlateSide*.5f);
                LDBroadcastPaint::SeatPlate(One,Layer+3,Plate,Seat.Seat);
                LDFx::Burst(One,Layer+7,Plate,LDBroadcast::SeatInk(uint8(Seat.Seat)),Age-.12,1.3f,.34,3.f*S);
                const float Room=Cell-NameX-14.f,Full=float(LDBroadcastPaint::Measure(Seat.Name,Label(26.f)).X)/FMath::Max(S,.01f);
                Text(Layer+3,Seat.Name,Label(Full>Room&&Full>0.f?FMath::Max(15.f,26.f*Room/Full):26.f),At(CellX+NameX,Mid),
                    Seat.bSelf?LDBroadcast::Orange:LDBroadcast::White);
                if(Seat.bSelf){LDBroadcastPaint::Block(One,Layer+3,Box(CellX+46.f,Mid+PlateSide*.5f+5.f,CellX+Cell-14.f,Mid+PlateSide*.5f+9.f),LDBroadcast::Orange);}
            }
            Pen=&P;
        }
        // Over the plate's own layers.
        LDFx::Sheen(P,Layer+7,Box(0.f,Y0,DesignW,Y1),BannerAge-LandAt-LandSeconds,LDBroadcast::Gold.CopyWithNewOpacity(.6f),.6,true);
        return Layer+7;
    }

    // ---- header: FINAL, the verdict (the gold 淫人王), the own standing and the match's length --------------------------
    LDBroadcastPaint::FillSlab(P,Layer+1,Box(64.f,40.f,204.f,104.f),LDBroadcast::LiveRed);
    Text(Layer+2,TEXT("FINAL"),Figure(40.f),At(134.f,72.f),LDBroadcast::White,FVector2D(.5,.5));
    {
        const FSlateFontInfo HeadFont=Label(44.f);
        Text(Layer+2,Verdict,HeadFont,At(228.f,72.f),LDBroadcast::White);
        if(bCrowned)
        {
            const float VerdictW=float(LDBroadcastPaint::Measure(Verdict,HeadFont).X)/FMath::Max(S,.01f);
            Text(Layer+2,TEXT("淫人王"),HeadFont,At(228.f+VerdictW,72.f),LDBroadcast::Gold);
        }
    }
    const FBox2D DurationBox=Text(Layer+2,Duration,Label(22.f,false),At(1856.f,72.f),LDBroadcast::Grey,FVector2D(1.,.5));
    const int32 OwnRow=Self!=INDEX_NONE?Order.IndexOfByKey(Self):INDEX_NONE;
    const int32 OwnPlace=Places.IsValidIndex(OwnRow)?Places[OwnRow]:0;
    const bool bOwnTied=OwnPlace>0&&Places.FilterByPredicate([OwnPlace](int32 Each){return Each==OwnPlace;}).Num()>1;
    if(Own)
    {
        const FString Standing=Own->bWinner?FString(TEXT("你 淫人王"))
            :bOwnTied?FString::Printf(TEXT("你 并列第 %d 名"),OwnPlace):FString::Printf(TEXT("你 第 %d 名"),OwnPlace);
        const float Right=float((DurationBox.Min.X-Origin.X)/FMath::Max(S,.01f))-24.f;
        Text(Layer+2,Standing,Label(30.f),At(Right,72.f),Own->bWinner?LDBroadcast::Gold:LDBroadcast::White,FVector2D(1.,.5));
    }

    // ---- P3-E: the final-wave strip between the top bar and the table ---------------------------------------------------
    {
        const float Y0=StripTop,Y1=StripTop+StripHeight,Mid=Y0+StripHeight*.5f;
        LDBroadcastPaint::Block(P,Layer+1,Box(64.f,Y0,1856.f,Y1),LDBroadcast::Panel);
        const FBox2D Tag=Text(Layer+2,TEXT("终局波次"),Label(20.f),At(84.f,Mid),LDBroadcast::Grey);
        float X=float((Tag.Max.X-Origin.X)/FMath::Max(S,.01f))+20.f;
        const float Right=1840.f;
        if(!Strip.Lead.IsEmpty())
        {
            const FBox2D Lead=Text(Layer+2,Strip.Lead,Label(20.f),At(X,Mid),LDBroadcast::White);
            X=float((Lead.Max.X-Origin.X)/FMath::Max(S,.01f))+20.f;
        }
        // The latest waves that fit (the final ones matter most); a count of the earlier ones stands first. The last wave is
        // always drawn, its names cut when they would push it off (Phase 4 A7, FitStrip).
        const FSlateFontInfo ChipFont=Label(18.f,false);
        const auto ChipW=[&ChipFont,S](const FString& Value){return float(LDBroadcastPaint::Measure(Value,ChipFont).X)/FMath::Max(S,.01f)+24.f;};
        constexpr float ChipGap=10.f,ChipPad=6.f;
        const FStripFit ChipFit=FitStrip(Strip,X,Right,ChipGap,ChipW);
        const int32 FirstChip=ChipFit.First;
        if(FirstChip>0&&FirstChip<Strip.Chips.Num())
        {
            const FString Earlier=FString::Printf(TEXT("前 %d 波"),FirstChip);
            Text(Layer+2,Earlier,ChipFont,At(X,Mid),LDBroadcast::Mute);
            X+=ChipW(Earlier)+ChipGap;
        }
        for(int32 Index=FirstChip;Index<Strip.Chips.Num();++Index)
        {
            const FWaveChip& Chip=Strip.Chips[Index];
            const FString& ChipWords=ChipFit.bShort?Chip.ShortText:Chip.Text;
            const float W=ChipW(ChipWords);
            const FBox2D ChipBox=Box(X,Y0+ChipPad,X+W,Y1-ChipPad);
            LDBroadcastPaint::Block(P,Layer+2,ChipBox,Chip.bDecisive?LDBroadcast::Gold.CopyWithNewOpacity(.16f):LDBroadcast::Raised);
            if(Chip.bOwnLost){LDBroadcastPaint::Frame(P,Layer+3,ChipBox,LDBroadcast::Orange,2.f*S);}
            else if(Chip.bDecisive){LDBroadcastPaint::Frame(P,Layer+3,ChipBox,LDBroadcast::Gold,2.f*S);}
            Text(Layer+4,ChipWords,ChipFont,At(X+12.f,Mid),Chip.bDecisive?LDBroadcast::Gold:LDBroadcast::White);
            X+=W+ChipGap;
        }
    }

    // ---- the standings: every seat in the match's own order ---------------------------------------------------------------
    const FSeat* Other=SeatOf(CompareWith);
    {
        const FLinearColor Rule=LDInk::DashRule,Hair=LDBroadcast::Raised;
        // Right edges of the figure columns; the emblem diamonds end at the first.
        const float Cols[5]={1135.f,1282.f,1472.f,1632.f,1832.f};
        const TCHAR* const Heads[5]={TEXT("交付徽章"),TEXT("喷满次数"),TEXT("对选手伤害"),TEXT("承伤"),TEXT("击杀/阵亡/助攻")};
        Text(Layer+2,TEXT("名次"),Label(19.f),At(88.f,HeadY),LDBroadcast::Grey);
        Text(Layer+2,TEXT("选手"),Label(19.f),At(252.f,HeadY),LDBroadcast::Grey);
        for(int32 Col=0;Col<5;++Col){Text(Layer+2,bBrawl&&Col<2?(Col==0?TEXT("循环赛战绩"):TEXT("净胜球")):Heads[Col],Label(19.f),At(Cols[Col],HeadY),LDBroadcast::Grey,FVector2D(1.,.5));}
        LDBroadcastPaint::Block(P,Layer+1,Box(64.f,RuleTop,1856.f,RuleTop+2.f),Rule);
        constexpr float Top=TableTop;
        const float RowH=TableRowHeight(Order.Num());
        const float RankPx=FMath::Min(44.f,RowH*.62f),NamePx=FMath::Min(30.f,RowH*.44f),ValuePx=FMath::Min(32.f,RowH*.46f);
        const float Avatar=FMath::Min(54.f,RowH-14.f),Diamond=FMath::Min(24.f,RowH*.34f);
        const float Counted=CountIn(Reveal);
        const auto Rolled=[Counted](int64 Value){return Counted>=1.f?Value:FMath::FloorToInt64(double(Value)*double(Counted));};
        const TArray<LDResultAwards::FAward> Stamps=Awards();
        for(int32 Place=0;Place<Order.Num();++Place)
        {
            const FSeat& Seat=Seats[Order[Place]];
            const float Y0=Top+Place*RowH,Y1=Y0+RowH,Mid=Y0+RowH*.5f;
            const FBox2D Design(FVector2D(64.f,Y0),FVector2D(1856.f,Y1));
            const FBox2D Row=Box(64.f,Y0,1856.f,Y1);
            const bool bPicked=Other&&Seat.Id==Other->Id;
            // The rows come in from the left by place; only their drawing moves, the pick rects stand from the start.
            const float CameIn=RowIn(Reveal,Place);
            const FGeometry RowGeometry=Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(FVector2f(-70.f*S*(1.f-CameIn),0.f)));
            const LDUIPaint::FContext RowPen(Elements,Layer,CameIn<1.f?RowGeometry:Geometry,Alpha*CameIn);
            Pen=&RowPen;
            if(Seat.bWinner)
            {
                if(Reveal>=0.f){LDFx::Sheen(RowPen,Layer+1,Row,Reveal-.12f,LDBroadcast::Gold.CopyWithNewOpacity(.6f),RevealSeconds-.12f);}
                RowPen.Shape(Layer+1,LDUIPaint::EShape::Rounded,Row,0.f,LDUIPaint::FFill::Linear(90.f,{{0.f,LDBroadcast::Gold.CopyWithNewOpacity(.22f)},
                    {.7f,LDBroadcast::Gold.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Gold.CopyWithNewOpacity(0.f)}}));
            }
            if(Seat.bSelf)
            {
                LDBroadcastPaint::Block(RowPen,Layer+1,Row,LDBroadcast::Orange.CopyWithNewOpacity(.08f));
                // The own frame draws itself round the row.
                if(Counted<1.f){LDFx::FrameProgress(RowPen,Layer+3,Row,Counted,LDBroadcast::Orange,3.f*S);}
                else{LDBroadcastPaint::Frame(RowPen,Layer+3,Row,LDBroadcast::Orange,3.f*S);}
            }
            else
            {
                // Any other row picks the comparison; the picked one keeps a white edge, the one under the pointer is
                // ruled in bold white from the left.
                if(Seat.Id==HoverRow)
                {
                    const float Ruled=LDTween::Progress(PaintNow-HoverRowAt,.14,LDTween::ECurve::EaseOut);
                    LDBroadcastPaint::Block(RowPen,Layer+3,Box(64.f,Y1-4.f,64.f+1792.f*Ruled,Y1),LDBroadcast::White);
                }
                if(bPicked){LDBroadcastPaint::Block(RowPen,Layer+3,Box(64.f,Y0,70.f,Y1),LDBroadcast::White);}
                PickRects.Add({Design,Seat.Id});
            }
            LDBroadcastPaint::Block(RowPen,Layer+1,Box(64.f,Y1-1.f,1856.f,Y1),Hair);
            Text(Layer+2,FString::FromInt(Places.IsValidIndex(Place)?Places[Place]:Place+1),Figure(RankPx),At(88.f,Mid),Seat.bWinner?LDBroadcast::Gold:LDBroadcast::Grey);
            LDBroadcastPaint::SeatPlate(RowPen,Layer+2,Box(178.f,Mid-Avatar*.5f,178.f+Avatar*1.15f,Mid+Avatar*.5f),Seat.Seat);
            const FBox2D NameBox=Text(Layer+2,Seat.Name,Label(NamePx),At(252.f,Mid),LDBroadcast::SeatInk(uint8(Seat.Seat)));
            float AfterName=float((NameBox.Max.X-Origin.X)/FMath::Max(S,.01f))+12.f;
            // P3-E: the seat's style title (a recipe or a top-tier milestone) right after the name.
            if(!Seat.StyleTitle.IsEmpty())
            {
                const FBox2D Titled=Text(Layer+2,TEXT("· ")+Seat.StyleTitle,Label(FMath::Min(20.f,NamePx*.7f),false),At(AfterName,Mid+2.f),LDBroadcast::Grey);
                AfterName=float((Titled.Max.X-Origin.X)/FMath::Max(S,.01f))+12.f;
            }
            if(Seat.bSelf){Text(Layer+2,TEXT("你"),Label(FMath::Min(20.f,NamePx*.7f)),At(AfterName,Mid+2.f),LDBroadcast::Orange);}
            else if(Seat.bLeft){Text(Layer+2,TEXT("已离开"),Label(FMath::Min(20.f,NamePx*.7f),false),At(AfterName,Mid+2.f),LDBroadcast::Grey);}
            // One diamond per emblem that wins, gold for each delivered.
            const int32 Marks=bBrawl?0:FMath::Clamp(WinScore,0,6);
            if(bBrawl){Text(Layer+2,Seat.BrawlRecord,Label(FMath::Min(26.f,ValuePx*.8f)),At(Cols[0],Mid),LDBroadcast::White,FVector2D(1.,.5));}
            for(int32 Mark=0;Mark<Marks;++Mark)
            {
                const float CX=Cols[0]-Diamond*.75f-(Marks-1-Mark)*Diamond*1.4f;
                const FVector2D C=At(CX,Mid);const float R=Diamond*.75f*S;
                RowPen.Polygon(Layer+2,{C+FVector2D(0.,-R),C+FVector2D(R,0.),C+FVector2D(0.,R),C+FVector2D(-R,0.)},
                    LDUIPaint::FFill::Solid(Mark<Seat.TurfScore?LDBroadcast::Gold:LDInk::MarkWell));
            }
            if(Seat.TurfScore>Marks){Text(Layer+2,FString::Printf(TEXT("×%d"),Seat.TurfScore),Figure(ValuePx*.7f),At(Cols[0]-Marks*Diamond*1.4f-8.f,Mid),LDBroadcast::Gold,FVector2D(1.,.5));}
            const FString Figures[4]={bBrawl?FString::Printf(TEXT("%+d"),Seat.BrawlNetKOs):FString::Printf(TEXT("%lld"),Rolled(Seat.Sprays)),Seat.bCombat?Whole(Seat.Damage*double(Counted)):FString(TEXT("—")),
                Seat.bCombat?Whole(Seat.Taken*double(Counted)):FString(TEXT("—")),
                FString::Printf(TEXT("%lld/%lld/%lld"),Rolled(Seat.Kills),Rolled(Seat.Deaths),Rolled(Seat.Assists))};
            FBox2D FigureBoxes[4];
            for(int32 Col=0;Col<4;++Col){FigureBoxes[Col]=Text(Layer+2,Figures[Col],Figure(ValuePx),At(Cols[Col+1],Mid),LDBroadcast::White,FVector2D(1.,.5));}
            // The gold stamps of the columns this seat leads, beside the figure each is about; two on one figure share its height.
            const bool bBothTakedowns=Stamps.ContainsByPredicate([Place](const LDResultAwards::FAward& Each){return Each.Row==Place&&Each.Kind==LDResultAwards::EKind::Kills;})
                &&Stamps.ContainsByPredicate([Place](const LDResultAwards::FAward& Each){return Each.Row==Place&&Each.Kind==LDResultAwards::EKind::Assists;});
            for(int32 Index=0;Index<Stamps.Num();++Index)
            {
                const LDResultAwards::FAward& Award=Stamps[Index];
                const double Age=RevealedAt<0.?10.:PaintNow-RevealedAt-LDResultAwards::LandsAt(Index);
                if(Award.Row!=Place||Age<0.){continue;}
                const bool bKill=Award.Kind==LDResultAwards::EKind::Kills,bAssist=Award.Kind==LDResultAwards::EKind::Assists;
                const int32 Col=bKill||bAssist?3:Award.Kind==LDResultAwards::EKind::Taken?2:1;
                const float Right=float((FigureBoxes[Col].Min.X-Origin.X)/FMath::Max(S,.01f))-8.f;
                const float Left=FMath::Max(Cols[Col]+8.f,Right-88.f);
                if(Right-Left<40.f){continue;}
                const float Half=bBothTakedowns&&(bKill||bAssist)?FMath::Min(11.f,RowH*.22f):FMath::Min(14.f,RowH*.3f);
                const float CY=bBothTakedowns&&bKill?Mid-Half-1.f:bBothTakedowns&&bAssist?Mid+Half+1.f:Mid;
                // It comes down large and turned, passes its size and stands slightly askew.
                const float Down=LDTween::Progress(Age,LDResultAwards::StampSeconds,LDTween::ECurve::Back);
                const FVector2D Heart=At((Left+Right)*.5f,CY);
                const FGeometry StampGeometry=Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(),
                    FWidgetTransform(FVector2D::ZeroVector,FVector2D(FMath::Lerp(2.6f,1.f,Down),FMath::Lerp(2.6f,1.f,Down)),FVector2D::ZeroVector,
                        FMath::Lerp(-14.f,-4.f,Down)).ToSlateRenderTransform(),
                    FVector2f(float(Heart.X/FMath::Max(1.,Size.X)),float(Heart.Y/FMath::Max(1.,Size.Y))));
                const LDUIPaint::FContext StampPen(Elements,Layer,StampGeometry,Alpha*FMath::Clamp(float(Age/.1),0.f,1.f));
                const FBox2D StampBox=Box(Left,CY-Half,Right,CY+Half);
                LDBroadcastPaint::FillSlab(StampPen,Layer+4,StampBox,LDBroadcast::Gold);
                const FString Words=LDResultAwards::Word(Award.Kind);
                const float Full=float(LDBroadcastPaint::Measure(Words,Label(17.f)).X)/FMath::Max(S,.01f);
                LDBroadcastPaint::Text(StampPen,Layer+5,Words,Label(FMath::Min3(17.f,Half*1.5f,17.f*(Right-Left-14.f)/FMath::Max(1.f,Full))),StampBox.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
                LDFx::Burst(P,Layer+6,StampBox,LDBroadcast::Gold,Age-LDResultAwards::StampSeconds*.5,1.5f,.46,3.f*S);
                LDFx::Sheen(P,Layer+1,Row,Age-LDResultAwards::StampSeconds*.5,LDBroadcast::Gold.CopyWithNewOpacity(.35f),.5);
            }
            Pen=&P;
        }
    }

    // A new pick crosses over within 200 ms: the last seat's column fades out, the new one's comes in, its bars growing.
    const double CrossAge=PaintNow-ComparedAt;
    constexpr double CrossOut=.06,CrossIn=.14,BarsIn=.32;
    const FSeat* Before=CrossAge>=0.&&CrossAge<CrossOut?SeatOf(ComparedBefore):nullptr;
    const FSeat* Facing=Before?Before:Other;
    const float Crossed=Before?1.f-float(CrossAge/CrossOut):LDTween::Progress(CrossAge-CrossOut,CrossIn,LDTween::ECurve::EaseOut);
    const FGeometry FacingGeometry=Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(FVector2f(Before?0.f:14.f*S*(1.f-Crossed),0.f)));
    const LDUIPaint::FContext FacingPen(Elements,Layer,Crossed<1.f?FacingGeometry:Geometry,Alpha*Crossed);
    const float FacingBars=Before?1.f:FMath::Min(CountIn(Reveal),LDTween::Progress(CrossAge-CrossOut,BarsIn,LDTween::ECurve::EaseOut));

    // ---- lower left: 终局技能输出, the own damage to players by Q / W / E slot beside the picked seat's ---------------------
    {
        LDBroadcastPaint::Block(P,Layer+1,Box(64.f,640.f,624.f,922.f),LDBroadcast::Panel);
        // A name that would run into what stands beside it shrinks to what fits, ending in …
        const auto Fit=[S](const FString& Value,const FSlateFontInfo& Font,float Room)
        {
            const auto Width=[&Font,S](const FString& Each){return float(LDBroadcastPaint::Measure(Each,Font).X)/FMath::Max(S,.01f);};
            if(Width(Value)<=Room){return Value;}
            FString Cut=Value;
            while(Cut.Len()>1&&Width(Cut+TEXT("…"))>Room){Cut.LeftChopInline(1);}
            return Cut+TEXT("…");
        };
        // The span is said plainly: the final field's, or the whole match's when nobody fought there.
        FString SkillTitle,SkillSubtitle;
        SkillDamageHeading(bSkillsWhole,SkillTitle,SkillSubtitle);
        const FBox2D Titled=Text(Layer+2,SkillTitle,Label(26.f),At(90.f,676.f),LDBroadcast::White);
        const float SubtitleRoom=598.f-(float((Titled.Max.X-Origin.X)/FMath::Max(S,.01f))+16.f);
        const FSlateFontInfo SubtitleFont=Label(16.f,false);
        if(SubtitleRoom>40.f){Text(Layer+2,Fit(SkillSubtitle,SubtitleFont,SubtitleRoom),SubtitleFont,At(598.f,678.f),LDBroadcast::Grey,FVector2D(1.,.5));}
        const TCHAR* const SlotKeys[LDDamageRecap::SkillSlots]={TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("普")};
        // Fixed rows Q, W, E, 普/他: the keycap, the slot's skill (its composed icon and name), the figure and share counting
        // up with the page (the picked seat's with its crossing), and a bar on the seat's own total. A slot that dealt nothing
        // stays in its place, dimmed at 0 · 0%.
        const auto Column=[&](float X,const FSeat* Seat,bool bSelfColumn)
        {
            constexpr float W=250.f,TextX=66.f,Pitch=48.f,RowsTop=724.f;
            if(!Seat){return;}
            const FSkillDamage& Skills=Seat->Skills;
            const float Counted=bSelfColumn?SkillRollIn(Reveal):FacingBars;
            const auto Rolled=[Counted](int64 Value){return Counted>=1.f?Value:FMath::FloorToInt64(double(Value)*double(Counted));};
            const FSlateFontInfo TotalFont=Figure(18.f);
            const FString Total=Skills.bAvailable?ResultSkillFigure(Rolled(Skills.TotalP2)):FString();
            const float TotalW=Total.IsEmpty()?0.f:float(LDBroadcastPaint::Measure(Total,TotalFont).X)/FMath::Max(S,.01f)+12.f;
            Text(Layer+2,Fit(bSelfColumn?FString(TEXT("你")):Seat->Name,Label(20.f),W-TotalW),Label(20.f),At(X,708.f),LDBroadcast::SeatInk(uint8(Seat->Seat)));
            if(!Total.IsEmpty()){Text(Layer+2,Total,TotalFont,At(X+W,708.f),LDBroadcast::Grey,FVector2D(1.,.5));}
            if(!Skills.bAvailable){Text(Layer+2,TEXT("伤害统计不可用"),Label(18.f,false),At(X,758.f),LDBroadcast::Mute);return;}
            const LDUIPaint::FContext* ColumnPen=Pen;
            for(int32 Key=0;Key<LDDamageRecap::SkillSlots;++Key)
            {
                const float Y=RowsTop+Key*Pitch;
                const LDUIPaint::FContext RowPen=ColumnPen->WithOpacity(Skills.P2[Key]>0?1.f:.42f);
                Pen=&RowPen;
                const FBox2D Cap=Box(X,Y+6.f,X+26.f,Y+36.f);
                LDBroadcastPaint::Block(RowPen,Layer+2,Cap,LDBroadcast::Raised);
                LDBroadcastPaint::Frame(RowPen,Layer+3,Cap,LDBroadcast::White.CopyWithNewOpacity(.28f),1.5f*S);
                Text(Layer+4,SlotKeys[Key],Key<3?Figure(20.f):Label(16.f),At(X+13.f,Y+21.f),LDBroadcast::White,FVector2D(.5,.5));
                FString SkillName=TEXT("普攻 · 冲刺 · 其他");
                if(Key<3)
                {
                    const FItem& Held=Seat->HostActive[Key];
                    if(Held.Kind!=EItem::None&&!Seat->SlotIcon[Key].IsEmpty())
                    {
                        FItem Face=Held;Face.IconId=Seat->SlotIcon[Key];
                        Tile(Layer+2,Face,X+30.f,Y+6.f,30.f);
                        if(Brushes.FindRef(Seat->SlotEmblem[Key]).IsValid()){Picture(Layer+5,Seat->SlotEmblem[Key],Box(X+30.f,Y+22.f,X+44.f,Y+36.f));}
                    }
                    // Without a name the keycap beside it already says which slot.
                    SkillName=Seat->SlotName[Key];
                }
                // The name takes what the figure leaves; the room is the settled figure's, so counting never re-cuts it.
                const FSlateFontInfo NameFont=Label(16.f,false),ValueFont=Figure(18.f);
                const float ValueW=float(LDBroadcastPaint::Measure(SkillDamageText(Skills.P2[Key],Skills.Share[Key]),ValueFont).X)/FMath::Max(S,.01f);
                Text(Layer+3,Fit(SkillName,NameFont,W-TextX-ValueW-10.f),NameFont,At(X+TextX,Y+15.f),LDBroadcast::Grey);
                Text(Layer+3,SkillDamageText(Rolled(Skills.P2[Key]),Skills.Share[Key]*Counted),ValueFont,At(X+W,Y+15.f),LDBroadcast::White,FVector2D(1.,.5));
                LDBroadcastPaint::Block(RowPen,Layer+2,Box(X+TextX,Y+31.f,X+W,Y+35.f),LDBroadcast::Raised);
                const float BarW=(W-TextX)*Skills.Share[Key]*Counted;
                if(BarW>0.f){LDBroadcastPaint::Block(RowPen,Layer+3,Box(X+TextX,Y+31.f,X+TextX+BarW,Y+35.f),LDBroadcast::SeatInk(uint8(Seat->Seat)));}
                // B6: the leading slot lights a gold edge once its figure has rolled up, swept once as it lands.
                if(Counted>=1.f&&Key==TopSkillSlot(Skills))
                {
                    const FBox2D Lead=Box(X-6.f,Y+2.f,X+W+6.f,Y+40.f);
                    LDBroadcastPaint::Frame(RowPen,Layer+4,Lead,LDBroadcast::Gold.CopyWithNewOpacity(.85f),1.5f*S);
                    const double Landed=bSelfColumn?(Reveal<0.f?10.:double(Reveal)-SkillRollSeconds):CrossAge-CrossOut-BarsIn;
                    LDFx::Sheen(RowPen,Layer+5,Lead,Landed,LDBroadcast::Gold.CopyWithNewOpacity(.55f),.42);
                }
            }
            Pen=ColumnPen;
        };
        Column(90.f,Own,true);
        LDBroadcastPaint::Block(P,Layer+1,Box(353.f,700.f,355.f,912.f),LDBroadcast::White.CopyWithNewOpacity(.12f));
        Pen=&FacingPen;
        Column(368.f,Facing,false);
        Pen=&P;
    }

    // ---- lower right: the own build beside another seat's, and the stat points -------------------------------------------
    {
        LDBroadcastPaint::Block(P,Layer+1,Box(642.f,640.f,1856.f,922.f),LDBroadcast::Panel);
        const float ColA=668.f,ColB=1100.f;
        const auto Head=[&](float X,const FSeat* Seat,bool bSelfColumn)
        {
            if(!Seat){return;}
            const FBox2D Named=Text(Layer+2,bSelfColumn?FString(TEXT("你")):Seat->Name,Label(22.f),At(X,680.f),LDBroadcast::SeatInk(uint8(Seat->Seat)));
            if(bSelfColumn){return;}
            const float After=float((Named.Max.X-Origin.X)/FMath::Max(S,.01f))+10.f;
            if(Seat->bWinner){Text(Layer+2,TEXT("· 淫人王"),Label(22.f),At(After,680.f),LDBroadcast::Gold);}
        };
        Head(ColA,Own,true);
        Pen=&FacingPen;Head(ColB,Facing,false);Pen=&P;
        const auto HostRow=[&](float X,const FSeat* Seat,int32 Host,float Y)
        {
            Text(Layer+2,HostKeys[Host],Host<4?Figure(28.f):Label(24.f),At(X,Y+20.f),LDBroadcast::Grey);
            if(!Seat){return;}
            if(!Seat->bBuild){if(Host==0){Text(Layer+2,TEXT("构筑不可用"),Label(18.f,false),At(X+40.f,Y+20.f),LDBroadcast::Mute);}return;}
            float TX=X+40.f;
            // A slot with nothing on it stays blank beside its key.
            if((Host>=3||Seat->HostActive[Host].IconId.IsEmpty())&&Seat->HostCards[Host].IsEmpty()){return;}
            if(Host<3&&!Seat->HostActive[Host].IconId.IsEmpty()){Tile(Layer+2,Seat->HostActive[Host],TX,Y,40.f);TX+=50.f;}
            for(int32 Card=0;Card<Seat->HostCards[Host].Num()&&TX+40.f<=X+410.f;++Card){Tile(Layer+2,Seat->HostCards[Host][Card],TX,Y,40.f);TX+=46.f;}
        };
        for(int32 Host=0;Host<5;++Host)
        {
            const float Y=700.f+Host*43.f;
            HostRow(ColA,Own,Host,Y);
            Pen=&FacingPen;HostRow(ColB,Facing,Host,Y);Pen=&P;
        }
        // The allocated stat points, the own in its seat ink beside the compared seat's.
        for(int32 Stat=0;Stat<StatNames.Num();++Stat)
        {
            const float Y=708.f+Stat*38.f;
            Text(Layer+2,StatNames[Stat],Label(19.f,false),At(1560.f,Y),LDBroadcast::White);
            const int32 Mine=Own&&Own->Points.IsValidIndex(Stat)?Own->Points[Stat]:0;
            const int32 Theirs=Facing&&Facing->Points.IsValidIndex(Stat)?Facing->Points[Stat]:0;
            if(Own){Text(Layer+2,FString::FromInt(Mine),Figure(24.f),At(1690.f,Y),LDBroadcast::SeatInk(uint8(Own->Seat)),FVector2D(1.,.5));}
            Pen=&FacingPen;
            if(Facing){Text(Layer+2,FString::FromInt(Theirs),Figure(24.f),At(1800.f,Y),LDBroadcast::SeatInk(uint8(Facing->Seat)),FVector2D(1.,.5));}
            Pen=&P;
        }
    }
    // The hover card of the tile under the pointer: the same text the match's cards show (name, kind, the rule), with the
    // seat's numbers from its frozen final attributes, beside the tile and kept on the page.
    for(const TPair<FBox2D,FItem>& Hit:ItemRects)
    {
        if(!Hit.Key.IsInside(Pointer)){continue;}
        const FItem& Item=Hit.Value;
        // The seat's own final numbers when the result holds them; the coefficients otherwise.
        LDHUD::FCardStats Stats;Stats.Level=Item.Level;Stats.bShowScalingFormula=true;
        if(Seats.IsValidIndex(Item.Seat)&&Seats[Item.Seat].bStats){Stats=Seats[Item.Seat].Stats;}
        FString Name,Meta,Body,Supplement;
        if(Item.Kind==EItem::Card)
        {
            const LDHUD::FCardFaceView Face=LDHUD::CardFace(Item.Id,Catalog,Stats);
            Name=Face.Name;Meta=Face.KindLine;Body=Face.SentencePlain;
            // P3-D: the card's foot line and hover detail follow its sentence (the display row's when the face has none).
            const FLDDemoDisplayDefinition* CardDisplay=Catalog?Catalog->FindDisplay(Item.Id.ToString()):nullptr;
            const FString Foot=!Face.Foot.IsEmpty()?Face.Foot:CardDisplay?CardDisplay->FootText:FString();
            const FString Detail=!Face.Detail.IsEmpty()?Face.Detail:CardDisplay?CardDisplay->DetailText:FString();
            Supplement=Foot.IsEmpty()||Detail.IsEmpty()?Foot+Detail:Foot+TEXT(" · ")+Detail;
        }
        else if(Item.Kind==EItem::Active)
        {
            const LDHUD::FActiveCardView Face=LDHUD::ActiveCard(Item.Id,Catalog,Stats);
            Name=Face.Name;Meta=Face.Cost.IsEmpty()?FString(TEXT("主动技能")):FString(TEXT("主动技能 · "))+Face.Cost;Body=Face.SentencePlain;
        }
        const FSlateFontInfo BodyFont=Label(20.f,false),SupplementFont=Label(18.f,false);
        const float W=460.f;
        const TArray<FString> Lines=LDRingPaint::Wrap(Body,BodyFont,(W-32.f)*S,5);
        const TArray<FString> SupplementLines=Supplement.IsEmpty()?TArray<FString>():LDRingPaint::Wrap(Supplement,SupplementFont,(W-32.f)*S,4);
        const float SupplementH=SupplementLines.IsEmpty()?0.f:6.f+SupplementLines.Num()*26.f;
        const float H=24.f+34.f+26.f+Lines.Num()*28.f+SupplementH+14.f;
        float X0=float(Hit.Key.Max.X)+12.f,Y0=float(Hit.Key.Min.Y);
        if(X0+W>DesignW-16.f){X0=float(Hit.Key.Min.X)-12.f-W;}
        Y0=FMath::Clamp(Y0,16.f,DesignH-16.f-H);
        LDBroadcastPaint::FillSlab(P,Layer+10,Box(X0,Y0,X0+W,Y0+H),LDBroadcast::Ink.CopyWithNewOpacity(.97f));
        LDBroadcastPaint::Block(P,Layer+11,Box(X0,Y0,X0+4.f,Y0+H),LDBroadcast::White);
        Text(Layer+11,Name,Label(26.f),At(X0+16.f,Y0+28.f),LDBroadcast::White);
        Text(Layer+11,Meta,Label(18.f,false),At(X0+16.f,Y0+58.f),LDBroadcast::Grey);
        for(int32 Line=0;Line<Lines.Num();++Line){Text(Layer+11,Lines[Line],BodyFont,At(X0+16.f,Y0+88.f+Line*28.f),LDBroadcast::White);}
        const float SupplementY=Y0+88.f+Lines.Num()*28.f+6.f;
        for(int32 Line=0;Line<SupplementLines.Num();++Line)
        {Text(Layer+11,SupplementLines[Line],SupplementFont,At(X0+16.f,SupplementY+Line*26.f),LDBroadcast::Grey);}
        break;
    }
    return Layer+12;
}
