#pragma once

#include "CoreMinimal.h"
#include "Framework/LDPacingTypes.h"

// 运行时显示术语表（#111、#148）：界面里的系统术语与世界观短句只在这里定义一次，界面与测试都引用它。
// 名字保留雾港梗；属性、资源、伤害类型、状态、普攻与冲刺用通用游戏术语（#148）。技能、野怪与状态的条目名仍由 SourceData\Demo\content.json 的 display 行提供；
// 下面“状态名”一节是系统文案需要直接引用的少数状态名，必须与目录显示名一致（Lockdown.Rules.HUDTermsGlossary 核对）。
// 通用系统文案（网络、设置、同步中等）不放在这里。
// 语气是「市井解说」：短、说事实、带街头味；保留淫字梗与世界观名词，不写网络梗、填充句和操作教学（首局引导除外）。
namespace LDTerms
{
// 门面
inline constexpr TCHAR Title[]=TEXT("谁是雾港最强淫人王");

// 资源与属性
inline constexpr TCHAR Health[]=TEXT("生命");
inline constexpr TCHAR Momentum[]=TEXT("劲");
inline constexpr TCHAR Combo[]=TEXT("连击");
inline constexpr TCHAR AttackDamage[]=TEXT("攻击力");
inline constexpr TCHAR AbilityPower[]=TEXT("技能强度");
inline constexpr TCHAR Resist[]=TEXT("抗性");
inline constexpr TCHAR AttackSpeed[]=TEXT("攻速");
inline constexpr TCHAR MoveSpeed[]=TEXT("移速");
inline constexpr TCHAR Crit[]=TEXT("暴击");
inline constexpr TCHAR Haste[]=TEXT("技能急速");
inline constexpr TCHAR Damage[]=TEXT("伤害");
// A Q/W/E slot's toggle (SetNonAttack): 攻击 deals the skill's damage, 战术专精 (the former 非攻击) removes its direct damage
// and replaces its table (shorter cooldown, half cost, +45% shields, heals, areas, pushes and creations).
inline constexpr TCHAR Attack[]=TEXT("攻击");
inline constexpr TCHAR NonAttack[]=TEXT("战术专精");
inline constexpr TCHAR Experience[]=TEXT("流量");
inline FString MaxHealth(){return FString(Health)+TEXT("上限");}
inline FString HealthRegen(){return FString(Health)+TEXT("回复");}
inline FString MomentumRegen(){return FString(TEXT("交战"))+Momentum+TEXT("回复");}
inline FString CritChance(){return FString(Crit)+TEXT("率");}
inline FString MomentumShort(){return FString(Momentum)+TEXT("不足");}

// 动作与地点
inline constexpr TCHAR BasicAttack[]=TEXT("普攻");
inline constexpr TCHAR Dash[]=TEXT("冲刺");
inline constexpr TCHAR CapturePoint[]=TEXT("地盘");
inline constexpr TCHAR CampLow[]=TEXT("小野");
inline constexpr TCHAR CampHigh[]=TEXT("中野");
inline constexpr TCHAR CampElite[]=TEXT("大野");
// The Mid tier sits between 小野 and 中野, the Upper tier between 中野 and 大野.
inline constexpr TCHAR CampMid[]=TEXT("准中野");
inline constexpr TCHAR CampUpper[]=TEXT("准大野");
inline constexpr TCHAR CampAncient[]=TEXT("远古野怪");
// The field guide's glyph for a camp.
inline constexpr TCHAR FieldCampGlyph[]=TEXT("野");

// 地图事件（#79）
inline constexpr TCHAR Dorm[]=TEXT("躺平角");
inline constexpr TCHAR Airdrop[]=TEXT("天降外卖");
inline constexpr TCHAR AirdropLanded[]=TEXT("外卖到了");
inline FString AirdropExpired(){return FString(Airdrop)+TEXT("没人领，消失了");}
// The own claim with the receipt's XP and points (a part that is zero is left out).
inline FString AirdropOwnClaim(int64 XP,int64 Points)
{
    FString Gains;
    if(XP>0){Gains+=FString::Printf(TEXT("+%lld %s "),XP,Experience);}
    if(Points>0){Gains+=FString::Printf(TEXT("+%lld 属性点，"),Points);}
    return FString(TEXT("你抢到了"))+Airdrop+TEXT(" · ")+Gains+TEXT("回血满劲加速");
}
inline FString AirdropTaken(){return FString(Airdrop)+TEXT("被人抢走了");}
inline constexpr TCHAR Boss[]=TEXT("画饼老板");
// 击败画饼老板的最后一击得流量与属性点（Phase 2D，APP_SPEC §2.1）；数字来自内容数据。
inline FString BossAppeared(const FString& Name,int64 Points)
{return Points>0?FString::Printf(TEXT("%s 出场了 · 最后一击 +%lld 属性点，倒地还爆属性回血球"),*Name,Points):Name+TEXT(" 出场了");}
inline FString BossLeft(const FString& Name){return Name+TEXT(" 没人放倒，收工走人");}
inline FString BossDownSelf(const FString& Name,int64 XP,int64 Points)
{
    TArray<FString> Gains;
    if(XP>0){Gains.Add(FString::Printf(TEXT("+%lld %s"),XP,Experience));}
    if(Points>0){Gains.Add(FString::Printf(TEXT("+%lld 属性点"),Points));}
    return FString(TEXT("你放倒了 "))+Name+(Gains.IsEmpty()?FString():FString(TEXT(" · "))+FString::Join(Gains,TEXT("，")));
}
inline FString BossDownBy(const FString& Killer,const FString& Name){return Killer+TEXT(" 放倒了 ")+Name;}
inline FString BossDown(const FString& Name){return Name+TEXT(" 倒了");}
// 挂牌营地：每段野外公开一个中野挂牌（大野开放后再加一个大野挂牌），清空它那一击的人得属性点（APP_SPEC §2.1）。
inline const TCHAR* CampMarkName(bool bHigh){return bHigh?TEXT("中野挂牌"):TEXT("大野挂牌");}
inline FString CampMarkRevealed(bool bHigh,int64 Points)
{return Points>0?FString::Printf(TEXT("%s · 先清 +%lld 属性点"),CampMarkName(bHigh),Points):FString(CampMarkName(bHigh));}
inline FString CampMarkTaken(bool bHigh){return FString(CampMarkName(bHigh))+TEXT("被人领走了");}
inline FString CampMarkOwnClaim(bool bHigh,int64 Points){return FString::Printf(TEXT("你领到%s · +%lld 属性点"),CampMarkName(bHigh),Points);}
inline FString CampMarkExpired(){return FString(TEXT("挂牌没人领，作废了"));}
// 个人委托（D3，Phase 2D 先清先结）：只给自己看的营地委托，1 个大野与 2 个中野，亲手先清掉其中任意一个就结单：大野拿满额经验与
// 属性点，中野拿中野份额与属性点；被别人抢先清掉的那座作废（APP_SPEC §2.1）
inline constexpr TCHAR CommissionGlyph[]=TEXT("委");
inline constexpr TCHAR CommissionTitle[]=TEXT("个人委托");
inline constexpr TCHAR CommissionEliteCamp[]=TEXT("委托·大野");
inline constexpr TCHAR CommissionMidCamp[]=TEXT("委托·中野");
inline FString CommissionPoints(int64 Points){return Points>0?FString::Printf(TEXT("、+%lld 属性点"),Points):FString();}
inline FString CommissionGiven(int64 EliteXP,int64 MidXP,int64 ElitePoints=0,int64 MidPoints=0)
{return FString::Printf(TEXT("个人委托（先清先结）：亲手清大野 +%lld %s%s，或任 1 个中野 +%lld %s%s（被人抢先清掉的那座作废）"),
    EliteXP,Experience,*CommissionPoints(ElitePoints),MidXP,Experience,*CommissionPoints(MidPoints));}
inline FString CommissionGivenElite(int64 EliteXP,int64 ElitePoints=0)
{return FString::Printf(TEXT("个人委托：亲手清 1 个大野 +%lld %s%s（被人抢先清掉就作废）"),EliteXP,Experience,*CommissionPoints(ElitePoints));}
inline FString CommissionGivenMid(int64 MidXP,int64 MidPoints=0)
{return FString::Printf(TEXT("个人委托：亲手清任 1 个中野 +%lld %s%s（被人抢先清掉的那座作废）"),MidXP,Experience,*CommissionPoints(MidPoints));}
// Which camps someone else's clear voided: the Elite camp leaves the High ones open, every High camp leaves the Elite one,
// both end the commission. By: the clearer's name, or empty when unknown.
inline FString CommissionLost(bool bEliteVoid,bool bMidVoid,const FString& By=FString())
{
    const FString Who=By.IsEmpty()?FString(TEXT("别人")):FString(TEXT(" "))+By+TEXT(" ");
    if(bEliteVoid&&bMidVoid){return FString::Printf(TEXT("委托作废：委托营地被%s先清了"),*Who);}
    return bEliteVoid?FString::Printf(TEXT("委托大野被%s先清了 · 还能做中野"),*Who)
        :FString::Printf(TEXT("委托中野被%s先清了 · 还能做大野"),*Who);
}
// One High camp of two was cleared by someone else; the other still completes the commission.
inline FString CommissionMidStolen(const FString& By=FString())
{
    const FString Who=By.IsEmpty()?FString(TEXT("别人")):FString(TEXT(" "))+By+TEXT(" ");
    return FString::Printf(TEXT("一个委托中野被%s先清了 · 另一个中野或大野照样结单"),*Who);
}
// A segment whose commission found no camp to give.
inline FString CommissionNone(){return FString(TEXT("这段没派个人委托：没剩能派的营地"));}
inline constexpr TCHAR Commission[]=TEXT("委托完成");
inline FString CommissionExpired(){return FString(TEXT("委托过期了"));}
inline constexpr TCHAR Leader[]=TEXT("上热搜");
// Another contender trending, with the bounty pool his killer takes now (clamped to REWARD.BountyPoints..BountyMaxPoints;
// none when zero).
inline FString LeaderNamed(const FString& Name,int64 BountyPoints,int64 AssistPoints=0)
{
    if(BountyPoints<=0){return FString(Leader)+TEXT("：")+Name;}
    const FString Assist=AssistPoints>0?FString::Printf(TEXT("，临死前助攻各 +%lld"),AssistPoints):FString();
    return FString::Printf(TEXT("%s：%s · 悬赏 +%lld 属性点%s"),Leader,*Name,BountyPoints,*Assist);
}
// The own notice: the fuzzy place is public, and each Every of unbroken life on the list adds a point to the own bounty pool
// (none when empty); whoever takes the leader down takes the pool (BountyPoints now; none when zero).
inline FString LeaderSelf(const FString& Every,int64 BountyPoints=0)
{
    const FString Head=Every.IsEmpty()?FString(TEXT("你"))+Leader+TEXT("了 · 大概位置公开"):FString::Printf(TEXT("你%s了 · 大概位置公开，活着每 %s 悬赏 +1"),Leader,*Every);
    return BountyPoints>0?Head+FString::Printf(TEXT("；谁放倒你谁拿走悬赏 +%lld 属性点"),BountyPoints):Head;
}

// 状态名：与目录 display 行同名
inline constexpr TCHAR Shield[]=TEXT("护盾");
inline constexpr TCHAR Root[]=TEXT("定身");
inline constexpr TCHAR Slow[]=TEXT("减速");
inline constexpr TCHAR Taunt[]=TEXT("嘲讽");
inline constexpr TCHAR Disarm[]=TEXT("缴械");
inline constexpr TCHAR Stun[]=TEXT("眩晕");
inline constexpr TCHAR Silence[]=TEXT("沉默");
inline constexpr TCHAR Breach[]=TEXT("破防");
inline constexpr TCHAR Burn[]=TEXT("灼烧");
inline constexpr TCHAR RespawnProtection[]=TEXT("复活保护");
inline FString ProtectionRemoved(){return FString(RespawnProtection)+TEXT("没了");}

// 生死与成长
inline constexpr TCHAR Dead[]=TEXT("倒了");
inline constexpr TCHAR DeathTitle[]=TEXT("你倒了");
inline constexpr TCHAR RespawnWait[]=TEXT("回场");
// The death panel's countdown caption: whole seconds rounded up.
inline FString RespawnIn(int64 Seconds){return FString::Printf(TEXT("%lld 秒后回场"),Seconds);}
// The death view (menus redesign 2026-12-12): the caption under its big numeral, the killer line around the name
// ("被 X 击倒") and the 谁打的 panel's title.
inline constexpr TCHAR RespawnCaption[]=TEXT("秒后回场");
inline constexpr TCHAR KnockedByLead[]=TEXT("被 ");
inline constexpr TCHAR KnockedByTail[]=TEXT(" 淫了");
inline constexpr TCHAR DeathSourcesTitle[]=TEXT("谁打的");
inline constexpr TCHAR Metres[]=TEXT("米");
// A final-field death comes back at the own entrance (APP_SPEC §6): no spawn choice.
inline constexpr TCHAR ProtectionRule[]=TEXT("出手即失");
inline constexpr TCHAR OutOfCombatRegen[]=TEXT("脱战回复中");
// 成长面板的入口按钮（#198：主动三选一、待学图纸与五维加点，APP_SPEC §4.2）。
inline constexpr TCHAR Choice[]=TEXT("构筑");
inline FString LevelUp(int32 Level){return FString::Printf(TEXT("涨粉了 · Lv%d"),Level);}
inline constexpr TCHAR StatPoints[]=TEXT("属性点");
// 构筑牌（APP_SPEC §4）：形式（技能、冲刺、本体）× 类型（触发、改造、转化、成长、元素），另有元素勋章；三选一拿到的牌进
// 牌库，在构筑环上装到对应的宿主。
inline constexpr TCHAR Card[]=TEXT("牌");
inline constexpr TCHAR WorkshopPreviewNoChange[]=TEXT("数值不变");
inline constexpr TCHAR WorkshopKnockback[]=TEXT("击退");
inline constexpr TCHAR WorkshopCooldown[]=TEXT("冷却");
inline FString InstalledOn(const FString& Target){return FString::Printf(TEXT("（%s）"),*Target);}
// Spec §8.1 element names.
inline constexpr TCHAR ElementFire[]=TEXT("烫");
inline constexpr TCHAR ElementWater[]=TEXT("湿");
inline constexpr TCHAR ElementElectric[]=TEXT("麻");
inline constexpr TCHAR ElementChill[]=TEXT("冻");
inline constexpr TCHAR ElementRot[]=TEXT("馊");
inline FString CardTaken(const FString& Name){return FString::Printf(TEXT("拿到 %s"),*Name);}
inline FString CardInstalled(const FString& Name){return FString::Printf(TEXT("装上 %s"),*Name);}
inline FString CardStored(const FString& Name,const FString& Why)
{return Why.IsEmpty()?CardTaken(Name):FString::Printf(TEXT("拿到 %s · 进背包（%s）"),*Name,*Why);}
inline FString CardRemoved(const FString& Name){return FString::Printf(TEXT("卸下 %s"),*Name);}
inline constexpr TCHAR CardsSkipped[]=TEXT("这组牌跳过了");
inline constexpr TCHAR CardsTraded[]=TEXT("三张换来一组构筑牌");
// FB-07: the offer batch's skip button.
inline FString SkipOffer(int32 Points){return FString::Printf(TEXT("跳过 +%d 属性点"),Points);}
inline FString CardsRerolled(int32 Left){return FString::Printf(TEXT("重抽了 · 还剩 %d 次"),Left);}
// 升级那一行的后半：这次升级得到的属性点与牌包。
inline FString LevelUpGains(int64 Points,int32 CardOffers)
{
    TArray<FString> Parts;
    if(Points>0){Parts.Add(FString::Printf(TEXT("+%lld %s"),Points,StatPoints));}
    if(CardOffers>0){Parts.Add(FString::Printf(TEXT("牌包 ×%d"),CardOffers));}
    return FString::Join(Parts,TEXT(" · "));
}
inline FString LearnedInto(const FString& Name,const FString& Key){return FString::Printf(TEXT("已学到 %s：%s"),*Key,*Name);}
// 不能学习、加点或使用休息服务的原因（学习、加点与装牌随时可用，休息服务仍要活着、在配装窗口）。
inline constexpr TCHAR DeadNoLearn[]=TEXT("阵亡中");
inline FString UnspentPoints(int64 Count){return FString::Printf(TEXT("属性点 %lld"),Count);}
// 牌库（HUD 右侧的牌堆）与展开后的安装列：Q/W/E、冲刺(D) 与本体（含普攻）各一列；元素勋章装在技能或本体的元素槽里。
inline constexpr TCHAR Storage[]=TEXT("背包");
// 技能列与本体列的元素槽：空槽写“元素槽”，装上的勋章占这一格。
inline constexpr TCHAR ColumnBody[]=TEXT("本体");
inline constexpr TCHAR ColumnEmptySlot[]=TEXT("空技能槽");
inline FString CopiesBadge(int32 Copies){return FString::Printf(TEXT("×%d"),Copies);}
inline FString CannotGoThere(const FString& Name,const FString& Where){return FString::Printf(TEXT("%s不能装在%s"),*Name,*Where);}
// 每张装上的牌占一格容量；等级决定格数。
inline constexpr TCHAR WorkshopFullReason[]=TEXT("构筑满了");
inline FString WorkshopFullHint(int32 Capacity){return FString::Printf(TEXT("构筑满了 %d/%d"),Capacity,Capacity);}
// 淫人王：每个位置有自己的张数上限，每个技能只能带一张放大牌。
inline constexpr TCHAR SlotFullReason[]=TEXT("这个位置装满了");
inline FString SlotFullHint(int32 Held,int32 Limit){return FString::Printf(TEXT("这个位置装满了 %d/%d"),Held,Limit);}
inline constexpr TCHAR AmpFullReason[]=TEXT("这个技能已经有一张放大牌");
inline constexpr TCHAR PlacesFullHint[]=TEXT("能装的位置都满了，拖到一张牌上可以换下它");
inline FString WorkshopFullNoPlace(int32 Capacity){return FString::Printf(TEXT("构筑满了 %d/%d · 没有可替换的位置"),Capacity,Capacity);}
inline constexpr TCHAR Close[]=TEXT("关闭");
// 十种元素反应（APP_SPEC §4.4），按 ELDCombatReaction 编号（6、9、12 已退役，留空）。
inline constexpr TCHAR ReactionFog[]=TEXT("起雾");
inline constexpr TCHAR ReactionConduct[]=TEXT("导电");
inline constexpr TCHAR ReactionOverload[]=TEXT("过载");
inline constexpr TCHAR ReactionMelt[]=TEXT("融化");
inline constexpr TCHAR ReactionMethane[]=TEXT("沼气爆");
inline constexpr TCHAR ReactionFreeze[]=TEXT("冻住");
inline constexpr TCHAR ReactionFerment[]=TEXT("发酵");
inline constexpr TCHAR ReactionShatter[]=TEXT("碎冰");
inline constexpr TCHAR ReactionCorrode[]=TEXT("腐蚀");
inline constexpr TCHAR ReactionFrostbite[]=TEXT("冻疮");
inline constexpr TCHAR ReactionFogRule[]=TEXT("烫 + 湿：对目标造成伤害并立即结算剩余灼烧，原地起雾，雾里的无元素敌人被弄湿。");
inline constexpr TCHAR ReactionConductRule[]=TEXT("湿 + 麻：目标受较高伤害并减速，附近其他湿的敌人也挨一下。");
inline constexpr TCHAR ReactionOverloadRule[]=TEXT("烫 + 麻：目标受较高伤害并破防，附近其他敌人也挨一下。");
inline constexpr TCHAR ReactionMeltRule[]=TEXT("烫 + 冻：目标受双倍伤害，脚下留水洼。");
inline constexpr TCHAR ReactionMethaneRule[]=TEXT("烫 + 馊：目标受较高伤害并重新烧起来，附近其他敌人也挨一下。");
inline constexpr TCHAR ReactionFreezeRule[]=TEXT("湿 + 冻：目标受伤害并被冻住，短时间定身。");
inline constexpr TCHAR ReactionFermentRule[]=TEXT("湿 + 馊：目标受伤害，挂上更久、更狠的馊。");
inline constexpr TCHAR ReactionShatterRule[]=TEXT("麻 + 冻：目标受伤害，下一次受到的技能伤害大幅提高。");
inline constexpr TCHAR ReactionCorrodeRule[]=TEXT("麻 + 馊：目标受伤害，挂上几层更久的破防。");
inline constexpr TCHAR ReactionFrostbiteRule[]=TEXT("冻 + 馊：目标受伤害，攻速大幅降低。");
// Indexed by the reaction number; retired numbers stay empty.
inline constexpr const TCHAR* ReactionNames[]={TEXT(""),ReactionFog,ReactionConduct,ReactionOverload,ReactionMelt,ReactionMethane,
    TEXT(""),ReactionFreeze,ReactionFerment,TEXT(""),ReactionShatter,ReactionCorrode,TEXT(""),ReactionFrostbite};
inline constexpr const TCHAR* ReactionRules[]={TEXT(""),ReactionFogRule,ReactionConductRule,ReactionOverloadRule,ReactionMeltRule,
    ReactionMethaneRule,TEXT(""),ReactionFreezeRule,ReactionFermentRule,TEXT(""),ReactionShatterRule,ReactionCorrodeRule,TEXT(""),
    ReactionFrostbiteRule};
// The reaction term of an ELDCombatReaction number (empty for none or unknown).
inline FString ReactionTerm(uint8 Reaction){return Reaction<UE_ARRAY_COUNT(ReactionNames)?FString(ReactionNames[Reaction]):FString();}
inline FString ReactionExplanation(const FString& Name)
{
    for(int32 Index=1;Index<UE_ARRAY_COUNT(ReactionNames);++Index){if(!Name.IsEmpty()&&Name==ReactionNames[Index]){return ReactionRules[Index];}}
    return FString();
}
// 地面状态（APP_SPEC §4.4），按 ELDGroundStateKind 编号 1..5。
inline constexpr const TCHAR* GroundNames[]={TEXT(""),TEXT("水洼"),TEXT("冰面"),TEXT("火场"),TEXT("毒雾"),TEXT("电场")};
// Spec §3.13 休息商店：价格是属性点。
inline FString PointsGained(int64 Points){return FString::Printf(TEXT("+%lld 属性点"),Points);}
inline const TCHAR* const ShopRefreshed=TEXT("货架换新了");
inline const TCHAR* const ChainCodex=TEXT("连锁图鉴");
inline FString ChainCodexCount(int32 Count){return FString::Printf(TEXT("已发现 %d 种连锁"),Count);}
inline FString ChainLongest(int32 Steps){return FString::Printf(TEXT("最长 %d 步"),Steps);}
// #305: the float over the own body when a counted chain of its ends.
inline FString ChainEndFloat(int32 Steps){return FString::Printf(TEXT("连锁 ×%d！"),Steps);}
// ST-01: a control or push cut short or refused by diminishing returns, the control budget or steadiness.
inline constexpr TCHAR Resisted[]=TEXT("抵抗");
// ST-02: a hostile hit nullified by respawn protection, and a visible hit the shield took whole (the public shield bar is
// quantized, so no amount).
inline constexpr TCHAR Immune[]=TEXT("免疫");
inline constexpr TCHAR Absorbed[]=TEXT("吸收");
// CB-05: the own basic attack whose target left sight during its windup.
inline constexpr TCHAR Missed[]=TEXT("未命中");
// CB-02: the own dash stopped where it stood because an enemy is right ahead (its cooldown still runs).
inline constexpr TCHAR DashStopped[]=TEXT("贴身，没冲出去");
// CB-06: the server moved a stuck body back onto walkable ground; floated over it for everyone who sees it.
inline constexpr TCHAR Relocated[]=TEXT("脱困");
// CB-07: appended to the death cause when no contender landed the last hit (a camp, the boss, nobody).
inline constexpr TCHAR NoKillReward[]=TEXT(" · 没人拿到击杀奖励");
inline FString ShopRefresh(int32 Price){return Price>0?FString::Printf(TEXT("刷新 ◆%d"),Price):FString(TEXT("刷新 免费"));}
inline FString ShopPrice(int32 Price){return FString::Printf(TEXT("◆%d"),Price);}
inline const TCHAR* const BuildCardOfferBought=TEXT("买到一个牌包");
// 牌的形式与类型（APP_SPEC §4）。
inline const TCHAR* CardFormName(uint8 Form)
{return Form==1?TEXT("技能"):Form==2?TEXT("冲刺"):Form==3?TEXT("本体"):Form==4?TEXT("勋章"):TEXT("");}
inline const TCHAR* CardTypeName(uint8 Type)
{return Type==0?TEXT("触发"):Type==1?TEXT("改造"):Type==2?TEXT("转化"):Type==3?TEXT("成长"):Type==4?TEXT("元素"):TEXT("");}
// 主菜单“怎么玩”：六张短卡，每张一个标题一句话。
inline constexpr TCHAR HowTo[]=TEXT("怎么玩");
inline constexpr int32 HowToCards=6;
inline const TCHAR* HowToTitle(int32 Index)
{
    static const TCHAR* const Titles[HowToCards]={TEXT("走位和普攻"),TEXT("放技能要劲"),TEXT("自己拼技能"),TEXT("升级和休息"),TEXT("两种元素一碰"),TEXT("终局抢章")};
    return Index>=0&&Index<HowToCards?Titles[Index]:TEXT("");
}
// The keys a card names, as the player has bound them (ULDControlSettings::Label), never literal defaults.
struct FHowToKeys {FString Move,Q,W,E,Build,Stats;};
inline FString HowToBody(int32 Index,const FHowToKeys& Keys)
{
    switch(Index)
    {
    case 0: return FString::Printf(TEXT("%s点地面就走，按住跟着鼠标；%s点人或野怪就一直打。"),*Keys.Move,*Keys.Move);
    case 1: return FString::Printf(TEXT("轻点 %s/%s/%s 朝鼠标出手，按住看范围。打人、连击、元素反应都回劲。"),*Keys.Q,*Keys.W,*Keys.E);
    case 2: return FString::Printf(TEXT("按 %s 给技能选投送、装构筑牌；牌越多越猛，劲也越费。"),*Keys.Build);
    case 3: return FString::Printf(TEXT("升级拿属性点和牌包，随时按住 %s 加点；每段野外打完原地休息，配装、逛商店。"),*Keys.Stats);
    case 4: return TEXT("目标身上挂着一种元素，再打上另一种就炸出反应。");
    case 5: return TEXT("圈里人人一起喷，谁先喷满谁拿徽章，送到栈桥交上；先交够的就是淫人王。");
    default: return FString();
    }
}
inline FString PointsAdded(int64 Spent,int64 Left){return FString::Printf(TEXT("加了 %lld 属性点 · 还剩 %lld 属性点"),Spent,Left);}

// 休整规划窗与终局服务，服务器裁决每一条命令。
inline constexpr TCHAR Respec[]=TEXT("洗点");
inline FString Respecced(int64 Refunded,int64 Left){return FString::Printf(TEXT("洗点了 · 退回 %lld 属性点，手上 %lld 属性点"),Refunded,Left);}
// A single stat's refund on the build page (the stat bar's 退点).
inline FString StatRefunded(int64 Refunded,int64 Left){return FString::Printf(TEXT("退点了 · 退回 %lld 属性点，手上 %lld 属性点"),Refunded,Left);}
// A shop receipt's price tail: " · 花 ◆3，剩 ◆5" (nothing when the receipt names no price).
inline FString ShopPaid(int64 Paid,int64 Left){return Paid>0?FString::Printf(TEXT(" · 花 ◆%lld，剩 ◆%lld"),Paid,Left):FString();}
// A picked card that went to the bag because the build is full.
inline FString CardStoredFull(const FString& Name,int32 Capacity)
{return FString::Printf(TEXT("拿到 %s · 构筑满了 %d/%d，进了背包"),*Name,Capacity,Capacity);}
// The undo a later build command voided.
inline FString UndoLapsed(const FString& What){return FString::Printf(TEXT("%s已不能撤回（之后又做了别的构筑操作）"),*What);}
// The milestone confirm: "将失去【回本】 · 再点一次卸下".
inline FString LossConfirm(const FString& Lost,const FString& Again){return FString::Printf(TEXT("将失去%s · %s"),*Lost,*Again);}
// 野外奖励（天降外卖、画饼老板、中野/大野挂牌）的提示。
inline constexpr TCHAR FieldRewardHighCamp[]=TEXT("中野挂牌");
inline constexpr TCHAR FieldRewardEliteCamp[]=TEXT("大野挂牌");
inline FString FieldRewardCards(){return FString(TEXT("牌包 +1"));}

// 阶段与地盘（一起喷漆抢章、送到栈桥的终局）
// 对局流程（#198）：开局休息 R0，之后三段野外各接一次休息 R1–R3，最后一段野外开抢地盘。
// 阶段切换前在比分条下整秒倒数；每段野外开始时，阶段标题卡下显示“开淫！”。
inline constexpr TCHAR CountdownGo[]=TEXT("开淫！");
inline constexpr TCHAR NotStartedYet[]=TEXT("还没开始");
inline constexpr TCHAR RestPhase[]=TEXT("课间休息 · 调整构筑");
inline FString RestLabel(int32 Index){return FString::Printf(TEXT("休息 R%d"),Index);}
// 休息的各步：调整构筑，然后返回野外倒计时。
inline constexpr TCHAR RestBuild[]=TEXT("调整构筑");
inline constexpr TCHAR RestReturn[]=TEXT("返回野外");
inline FString FieldSegmentLine(int32 Segment,int32 Segments,const FString& Clock)
{return FString::Printf(TEXT("野外 %d/%d · 下次休息 %s"),Segment,Segments,*Clock);}
inline constexpr TCHAR VFXTestField[]=TEXT("特效测试场");
inline constexpr TCHAR FinalField[]=TEXT("最终野外 · 抢地盘");
// P6 对局节奏与地图变量（APP_SPEC §5–§7）：今日热点、营地词条、中途目标、藏起来的东西与复活选点。
// 热点（APP_SPEC §2.1）：一个字的图标与名称；规则一句话由 LDHUD::DailyDescription 从内容参数拼出。
inline const TCHAR* DailyName(ELDDailyModifier Modifier)
{
    switch(Modifier)
    {
    case ELDDailyModifier::Ice: return TEXT("路面结冰");
    case ELDDailyModifier::Typhoon: return TEXT("台风");
    case ELDDailyModifier::Bumper: return TEXT("碰碰车");
    case ELDDailyModifier::Pinball: return TEXT("弹球机");
    case ELDDailyModifier::Swap: return TEXT("串台");
    case ELDDailyModifier::Contagion: return TEXT("人传人");
    case ELDDailyModifier::Overtime: return TEXT("野怪加班");
    case ELDDailyModifier::Patrol: return TEXT("老板巡街");
    case ELDDailyModifier::HideAndSeek: return TEXT("捉迷藏");
    case ELDDailyModifier::Bounty: return TEXT("悬赏");
    case ELDDailyModifier::HotPotato: return TEXT("烫手山芋");
    case ELDDailyModifier::Tether: return TEXT("连体婴");
    case ELDDailyModifier::FreeSkills: return TEXT("技能不要钱");
    case ELDDailyModifier::AirdropRain: return TEXT("天降横财");
    case ELDDailyModifier::GrowOnKill: return TEXT("越杀越大");
    default: return TEXT("");
    }
}
inline const TCHAR* DailyGlyph(ELDDailyModifier Modifier)
{
    switch(Modifier)
    {
    case ELDDailyModifier::Ice: return TEXT("滑");
    case ELDDailyModifier::Typhoon: return TEXT("风");
    case ELDDailyModifier::Bumper: return TEXT("撞");
    case ELDDailyModifier::Pinball: return TEXT("弹");
    case ELDDailyModifier::Swap: return TEXT("串");
    case ELDDailyModifier::Contagion: return TEXT("传");
    case ELDDailyModifier::Overtime: return TEXT("怪");
    case ELDDailyModifier::Patrol: return TEXT("饼");
    case ELDDailyModifier::HideAndSeek: return TEXT("藏");
    case ELDDailyModifier::Bounty: return TEXT("赏");
    case ELDDailyModifier::HotPotato: return TEXT("烫");
    case ELDDailyModifier::Tether: return TEXT("连");
    case ELDDailyModifier::FreeSkills: return TEXT("免");
    case ELDDailyModifier::AirdropRain: return TEXT("财");
    case ELDDailyModifier::GrowOnKill: return TEXT("大");
    default: return TEXT("");
    }
}
// 热点投票（休息的配装窗口开头）。
inline constexpr TCHAR DailyVoteTitle[]=TEXT("投下一段的热点");
// 终局狂潮（SHOWDOWN.OvertimeDailyRemainingSec）：终局最后一段追加的第二个热点，播报与比分条第二块热点牌的抬头。
inline constexpr TCHAR OvertimeDailyHead[]=TEXT("终局狂潮");
inline FString OvertimeDailyLine(ELDDailyModifier Modifier)
{return FString::Printf(TEXT("%s · 追加热点：【%s】"),OvertimeDailyHead,DailyName(Modifier));}
// 配装页盖住投票时比分条旁的小签："投票 0:17"。
inline constexpr TCHAR DailyVoteChip[]=TEXT("投票");
inline const TCHAR* AffixName(ELDCampAffix Affix)
{
    switch(Affix)
    {
    case ELDCampAffix::Overtime: return TEXT("加班");
    case ELDCampAffix::Teambuild: return TEXT("团建");
    case ELDCampAffix::Fridge: return TEXT("冰柜");
    case ELDCampAffix::Bonus: return TEXT("年终奖");
    case ELDCampAffix::Layoff: return TEXT("裁员");
    case ELDCampAffix::Audit: return TEXT("突击检查");
    default: return TEXT("");
    }
}
inline const TCHAR* AffixGlyph(ELDCampAffix Affix)
{
    switch(Affix)
    {
    case ELDCampAffix::Overtime: return TEXT("班");
    case ELDCampAffix::Teambuild: return TEXT("团");
    case ELDCampAffix::Fridge: return TEXT("冰");
    case ELDCampAffix::Bonus: return TEXT("奖");
    case ELDCampAffix::Layoff: return TEXT("裁");
    case ELDCampAffix::Audit: return TEXT("查");
    default: return TEXT("");
    }
}
inline constexpr TCHAR MiniFlag[]=TEXT("喷漆小旗");
inline constexpr TCHAR FlagGlyph[]=TEXT("旗");
inline constexpr TCHAR ArenaGlyph[]=TEXT("擂");
inline constexpr TCHAR TurfGlyph[]=TEXT("喷");
inline constexpr TCHAR GateGlyph[]=TEXT("交");
inline constexpr TCHAR EmblemGlyph[]=TEXT("章");
inline constexpr TCHAR Arena[]=TEXT("擂台");
inline constexpr TCHAR Locker[]=TEXT("快递柜");
inline constexpr TCHAR Peddler[]=TEXT("二手贩子");
// Phase 2B three acts: F2's cold-zone locker and 擂台战意, F3's black box and its green-lit dock (black-and-yellow, never
// the final's gold emblem).
inline constexpr TCHAR ColdLocker[]=TEXT("冷区肥柜");
inline constexpr TCHAR ArenaFervor[]=TEXT("擂台战意");
inline constexpr TCHAR EscortBox[]=TEXT("急件黑箱");
inline constexpr TCHAR EscortDock[]=TEXT("卸货口");
inline constexpr TCHAR EscortGlyph[]=TEXT("箱");
inline constexpr TCHAR DockGlyph[]=TEXT("卸");
// FL-06: the public mid-field results (APP_SPEC §7 ③), with the own points when the line is about the player.
inline FString MiniFlagWon(const FString& Who){return Who+TEXT(" 喷下了小旗");}
inline FString ArenaWon(const FString& Who){return Who+TEXT(" 拿下擂台");}
inline FString EscortWon(const FString& Who){return Who+TEXT(" 把急件黑箱送进了卸货口");}
inline FString EscortPicked(const FString& Who){return Who+TEXT(" 扛起了急件黑箱");}
inline FString EscortDropped(const FString& Who){return Who+TEXT(" 的急件黑箱掉了");}
// The mid-field objective opening, and running out with no winner.
inline FString ObjectiveOpened(bool bFlag){return bFlag?FString(TEXT("喷漆小旗开喷了")):FString(TEXT("擂台开打了"));}
inline FString ObjectiveExpired(bool bFlag){return bFlag?FString(TEXT("喷漆小旗没人喷下，作废了")):FString(TEXT("擂台没人拿下，散了"));}
inline FString FlagsOpened(int32 Count){return Count>1?FString::Printf(TEXT("%d 面喷漆小旗同时开喷，就近去抢"),Count):ObjectiveOpened(true);}
inline constexpr TCHAR EscortOpened[]=TEXT("急件黑箱出现在中心旗杆，扛去亮绿灯的卸货口");
inline constexpr TCHAR EscortExpired[]=TEXT("急件黑箱超时报废，谁也没拿到");
inline constexpr TCHAR ColdLockerOpened[]=TEXT("对角冷区刷出了防弹肥柜");
inline constexpr TCHAR ArenaFervorHint[]=TEXT("擂台战意：笼内放技能冷却更快");
// Phase 2B 弹簧假人: the own rest sandbag and its push verdict.
inline constexpr TCHAR RestDummy[]=TEXT("涂鸦沙袋");
inline constexpr TCHAR RestDummyOut[]=TEXT("叮！推出交章圈");
inline FString RestDummyShort(double DistanceCm,double RingCm){return FString::Printf(TEXT("没推出：%.1f 米 / %.1f 米"),DistanceCm/100.,RingCm/100.);}
// A field site plate's name with the points it pays, and the states the player cannot read off the world.
inline FString SitePoints(const FString& Name,int64 Points){return Points>0?FString::Printf(TEXT("%s +%lld 属性点"),*Name,Points):Name;}
inline constexpr TCHAR SiteProtected[]=TEXT("保护中不算");
inline constexpr TCHAR FlagContested[]=TEXT("争抢中 · 暂停");
inline constexpr TCHAR LockerOwnOpening[]=TEXT("你在开");
inline constexpr TCHAR SpawnChoice[]=TEXT("选复活点");
// A final respawn beside a gate the emblem threatens (SHOWDOWN.RespawnGate*): listed, not to be chosen.
inline constexpr TCHAR SpawnSealed[]=TEXT("有章逼近 · 已封");
// Over the D slot as the dash cancels the own windup.
inline constexpr TCHAR DashCancelled[]=TEXT("取消");
inline constexpr TCHAR PerfectDodge[]=TEXT("极限闪避！");
// S4: an own chain of reactions at least four steps long, and the stamp when it sets a new longest in the codex.
inline constexpr TCHAR ChainBadge[]=TEXT("连反应");
inline constexpr TCHAR ChainNewRecord[]=TEXT("★ 新收录");
// A2: the seal struck before the result opens: a deciding delivery, and a final decided when its time ran out.
inline constexpr TCHAR SealDelivery[]=TEXT("绝杀交章 · 定局！");
inline constexpr TCHAR SealTimeout[]=TEXT("终局落定！");
// What a final-field kill pays, under the K.O. (the figures come from the content), and the delivery's jump it gives.
inline constexpr TCHAR KillPayHeal[]=TEXT("回血");
inline constexpr TCHAR KillPayPoints[]=TEXT("属性点");
inline FString DeliveryAdvance(int64 Ms)
{return Ms%1000==0?FString::Printf(TEXT("+%lld 秒"),Ms/1000):FString::Printf(TEXT("+%.1f 秒"),double(Ms)/1000.);}
inline FString SpawnCandidate(int32 Index){return FString::Printf(TEXT("复活点 %d"),Index+1);}

inline constexpr TCHAR Development[]=TEXT("野外发育");
inline constexpr TCHAR CaptureOpened[]=TEXT("地盘开抢");
// Turf Rush (App Spec §2.2) guidance: the one goal of the top strip.
inline constexpr TCHAR TurfGoalSpray[]=TEXT("喷满拿章");
inline constexpr TCHAR TurfGoalWait[]=TEXT("等开圈");
inline constexpr TCHAR TurfGoalIntercept[]=TEXT("截住");
inline constexpr TCHAR TurfGoalDeliver[]=TEXT("送到栈桥");
inline constexpr TCHAR TurfDeliverHeld[]=TEXT("圈里有人 · 交章暂停");
inline constexpr TCHAR TurfInterceptHeld[]=TEXT("已拦停交章");
inline constexpr TCHAR TurfInterceptResumed[]=TEXT("交章已恢复");
inline constexpr TCHAR TurfGoalPickup[]=TEXT("捡章");
// Phase 2F 终局猫鼠: the sonar pulse, the live exposure, the overheat, 画地为牢's hold, the boost pad and 重装接盘.
inline FString SonarNext(int64 LeftMs){return FString::Printf(TEXT("声呐 %.1f 秒"),FMath::Max<int64>(0,LeftMs)/1000.);}
inline constexpr TCHAR SonarLive[]=TEXT("实时显形");
inline constexpr TCHAR SonarOverheat[]=TEXT("过热 · 实时暴露");
inline constexpr TCHAR TurfDeliverZoneHeld[]=TEXT("画地为牢 · 交章暂停");
inline constexpr TCHAR TurfOwnOverheat[]=TEXT("过热！位置实时暴露 · 章寿加速 · 一拳掉章");
inline constexpr TCHAR TurfOwnCooled[]=TEXT("推进了 · 过热解除");
inline constexpr TCHAR CarrierOverheated[]=TEXT("持章者过热 · 一拳掉章");
inline constexpr TCHAR BoostPad[]=TEXT("加速带");
inline constexpr TCHAR BoostGlyph[]=TEXT("速");
inline constexpr TCHAR BoostNotice[]=TEXT("【加速带】加速中");
inline constexpr TCHAR ZoneChannelHold[]=TEXT("【画地为牢】隔空拖住了交章");
inline constexpr TCHAR HeavyCarryCut[]=TEXT("【重装接盘】这一下击退被减免");
// Turf Rush (App Spec §2.2) event lines.
inline FString EmblemMinted(const FString& Owner){return Owner+TEXT(" 先喷满了，拿到徽章");}
inline FString EmblemPicked(const FString& Carrier){return Carrier+TEXT(" 捡起了徽章");}
inline FString EmblemDropped(const FString& Carrier){return Carrier+TEXT(" 掉了徽章");}
inline FString EmblemDelivered(const FString& Carrier,int32 Score,int32 Win){return FString::Printf(TEXT("%s 交付徽章 %d/%d"),*Carrier,Score,Win);}
inline constexpr TCHAR EmblemExpired[]=TEXT("徽章到点作废，下一波准备开圈");
// One delivery from the win with an emblem in hand: everyone hears it once per pickup (the own line reads "你").
inline FString MatchPoint(const FString& Who){return FString::Printf(TEXT("赛点！%s 带着徽章去栈桥"),*Who);}

// 击杀与结算
inline constexpr TCHAR Winner[]=TEXT("淫人王");
inline constexpr TCHAR UnknownVictim[]=TEXT("对面");
inline FString KillLine(const FString& Killer,const FString& Victim){return Killer+TEXT(" 把 ")+Victim+TEXT(" 淫了");}
// The feed's kill row verb, between the cause cell and the victim ("A [技能] 淫了 B").
inline constexpr TCHAR KillVerb[]=TEXT("淫了");
// An earlier point-paying kill of the segment counts what is left.
inline FString KillPointsLeft(int64 Left)
{return FString::Printf(TEXT("人头加点到手 · 这段野外还能拿 %lld 次"),Left);}
// The segment's last kill that pays a point (REWARD.KillPointsPerSegment): later kills this segment pay only 流量.
inline FString KillPointsCapped(int64 PerSegment)
{return FString::Printf(TEXT("这段野外前 %lld 个人头的加点拿满了 · 再淫只给%s"),PerSegment,Experience);}
inline constexpr TCHAR Assist[]=TEXT("助攻");
inline FString AssistSuffix(const TArray<FString>& Assisters){return Assisters.IsEmpty()?FString():FString(TEXT("（"))+Assist+TEXT("：")+FString::Join(Assisters,TEXT("、"))+TEXT("）");}
inline FString KilledByLine(const FString& Victim,const FString& By){return Victim+TEXT(" 被 ")+By+TEXT(" 淫了");}
inline FString KilledBy(const FString& By){return FString(TEXT("被 "))+By+TEXT(" 淫了");}
inline FString KillFloat(const FString& Victim){return FString(TEXT("淫了 "))+Victim+TEXT("！");}
inline FString Crowned(const FString& WinnerName){return WinnerName+TEXT(" 交够了徽章");}
inline constexpr TCHAR NoCapture[]=TEXT("没人交够徽章");
inline constexpr TCHAR Scoreboard[]=TEXT("排行榜");
inline constexpr TCHAR ResultKills[]=TEXT("淫了几个");
inline constexpr TCHAR ResultDeaths[]=TEXT("被淫了几次");
inline constexpr TCHAR ResultAssists[]=TEXT("助攻");

// 构筑蓝图（#198 §10）：局末本人只读记录，只保存配方，不授予能力；与学习用的“图纸”不是一回事。
inline constexpr TCHAR BuildBlueprint[]=TEXT("构筑蓝图");
inline constexpr TCHAR BlueprintExport[]=TEXT("导出文件");
inline constexpr TCHAR BlueprintOpenFolder[]=TEXT("打开所在文件夹");
inline constexpr TCHAR BlueprintImport[]=TEXT("导入查看");

// 交互丝滑度提示与属性档位名称（APP_SPEC §4）：五维各三档，按设计顺序（体格、脸皮、力道、脑力、身手）。
// 首局引导（APP_SPEC §7）：只在本机第一局，各出现一次，按当前键位写；每行前面的键帽就是它的图标。
// bPageOpen: the build page is already up (it opens by itself), so the key is not asked for.
inline FString GuideRest(const FString& BuildKey,bool bPageOpen,int64 WinScore)
{
    const FString Goal=FString::Printf(TEXT("终局先交 %lld 枚徽章获胜"),WinScore);
    return Goal+(bPageOpen?FString(TEXT(" · 构筑好了点准备")):FString::Printf(TEXT(" · [%s] 调整构筑"),*BuildKey));
}
inline FString GuidePoints(const FString& StatKey){return FString::Printf(TEXT("有属性点没加 · 按住 [%s] 加点"),*StatKey);}
inline constexpr TCHAR GuideFlag[]=TEXT("小旗要独占 · 有人争抢就暂停喷漆");
inline constexpr TCHAR GuideTurf[]=TEXT("地盘上各喷各的 · 先喷满的人拿章");
inline constexpr TCHAR GuideGate[]=TEXT("带章进交章圈 · 有对手就暂停，进度保留");
inline constexpr TCHAR GuideIntercept[]=TEXT("进交章圈能暂停对手交章 · 离开后对手可继续");
// Phase 2B stage cards: the two flags, 擂台战意 and the escort.
inline constexpr TCHAR GuideFlags[]=TEXT("两面小旗同时开 · HUD 指向最近的一面");
inline constexpr TCHAR GuideArena[]=TEXT("笼内擂台战意：技能冷却加快 · 打出伤害锁保底");
inline constexpr TCHAR GuideEscort[]=TEXT("扛急件黑箱进绿灯卸货口 · 有对手在口里就暂停，进度保留");
inline constexpr TCHAR GuideEscortIntercept[]=TEXT("站进卸货口能暂停对手卸货 · 眩晕打断读条");
// SpawnKeys: the spawn-choice keys as bound (ULDControlSettings::SlotsLabel), e.g. "Shift+1/2/3".
inline FString GuideFieldDeath(const FString& BuildKey,bool bPageOpen=false,const FString& SpawnKeys=TEXT("Shift+1/2/3"))
{return bPageOpen?FString::Printf(TEXT("挑个复活点（%s），等的时候调整构筑"),*SpawnKeys):FString::Printf(TEXT("挑个复活点（%s），等的时候按 [%s] 调整构筑"),*SpawnKeys,*BuildKey);}
inline FString GuideFinalDeath(const FString& BuildKey,bool bPageOpen=false,const FString& SpawnKeys=TEXT("Shift+1/2/3/4/5"))
{return bPageOpen?FString::Printf(TEXT("挑个路线上的复活点（%s），等的时候调整构筑"),*SpawnKeys):FString::Printf(TEXT("挑个路线上的复活点（%s），等的时候按 [%s] 调整构筑"),*SpawnKeys,*BuildKey);}
inline constexpr TCHAR ReplacePickPrompt[]=TEXT("构筑满了");
inline const TCHAR* MilestoneName(int32 StatIndex,int32 Tier)
{
    static constexpr const TCHAR* Names[5][3]={
        {TEXT("存粮"),TEXT("回本"),TEXT("接盘")},
        {TEXT("挨揍来劲"),TEXT("千层"),TEXT("盾在人在")},
        {TEXT("补刀"),TEXT("抢拍"),TEXT("掏兜")},
        {TEXT("摸底"),TEXT("分期"),TEXT("画地")},
        {TEXT("游斗"),TEXT("里程"),TEXT("跑没影")}};
    return StatIndex>=0&&StatIndex<5&&Tier>=1&&Tier<=3?Names[StatIndex][Tier-1]:TEXT("");
}
inline constexpr const TCHAR* MilestoneTierWords[]={TEXT(""),TEXT("一档"),TEXT("二档"),TEXT("三档")};

inline constexpr TCHAR CopyRoomAddress[]=TEXT("复制房间地址");
inline constexpr TCHAR RestReadyCommit[]=TEXT("准备完毕");
inline constexpr TCHAR RestReadyCancel[]=TEXT("已准备");
inline constexpr TCHAR BlueprintBack[]=TEXT("返回本局");
inline constexpr TCHAR NotCollected[]=TEXT("未采集");
// 按构筑版本汇总的事实，顺序与 ELDBlueprintFact 一致（LDBlueprintPanel.cpp 静态核对数量）。
inline constexpr const TCHAR* BlueprintFactLabels[]={
    TEXT("造成伤害"),TEXT("其中对玩家"),TEXT("承受伤害"),TEXT("自身护盾吸收"),TEXT("生命损失"),TEXT("一次性回复"),TEXT("获得护盾"),
    TEXT("普攻"),TEXT("施法"),TEXT("自然回复"),TEXT("减免"),TEXT("触发"),TEXT("拒绝"),
};

// 卡面关键词：卡面加粗，悬停卡片时在详情里逐个解释。卡面与关键词解释都不写喷漆或交章。
struct FCardKeyword { const TCHAR* Name; const TCHAR* Explain; };
// The tuned keywords with their content numbers (PerStack and Seconds already formatted).
inline FString BreachExplain(const FString& PerStack,int32 MaxStacks,const FString& Seconds)
{return FString::Printf(TEXT("每层抗性 -%s，最多 %d 层，持续 %s；新的一层刷新整组时间"),*PerStack,MaxStacks,*Seconds);}
inline FString BurnExplain(int32 MaxStacks,const FString& Seconds)
{return FString::Printf(TEXT("每层每秒造成伤害，最多 %d 层（有的牌能加上限）；每层各自计时，持续 %s"),MaxStacks,*Seconds);}
inline constexpr FCardKeyword CardKeywords[]={
    {TEXT("减速"),TEXT("移速降低一定比例；同时有多个减速时只取最强的。减速不是控制")},
    {TEXT("定身"),TEXT("不能移动和冲刺，可以普攻和施法")},
    {TEXT("眩晕"),TEXT("什么都不能做")},
    {TEXT("沉默"),TEXT("不能施放技能，可以移动、普攻和冲刺")},
    {TEXT("缴械"),TEXT("不能普攻，可以移动和施法")},
    {TEXT("嘲讽"),TEXT("被迫攻击嘲讽者，不能施法；对野怪无效")},
    {TEXT("击退"),TEXT("被推开一段距离，期间不能行动。2 秒内连续被推，距离依次只剩 65%、35%，之后站稳 1 秒不再被推动（头顶显示“站稳”）")},
    {TEXT("控制"),TEXT("处于定身、眩晕、沉默、缴械、嘲讽、击退中的任意一种。不含减速。上一个控制结束 2 秒内再被控，时长依次只剩 60%、30%；"
        "5 秒内最多被别人控 2.5 秒，超出后免控 1.5 秒（头顶显示“免控”）。被缩短或挡下的控制会飘“抵抗”")},
    // 破防 and 灼烧 read their numbers from content (BreachExplain, BurnExplain via LDHUD::KeywordLines); these are the fallbacks.
    {TEXT("破防"),TEXT("每层降低抗性，层数有上限；新的一层刷新整组时间")},
    {TEXT("灼烧"),TEXT("每层每秒造成伤害，层数有上限，有的牌能加上限；每层各自计时")},
    {TEXT("护盾"),TEXT("先于生命承受伤害，按抗性减免前的伤害扣，穿过护盾的部分再按抗性减免；身上只有一个护盾，新护盾的量直接加进去，持续时间取剩得更久的那个，到期时整个护盾一起消失")},
    {TEXT("吸血"),TEXT("按实际扣掉的生命回复生命（不含护盾吸收）；多个吸血相加，没有上限")},
    {TEXT("冻"),TEXT("攻速和移速降低；遇烫融化，遇湿冻住")},
    {TEXT("馊"),TEXT("受到的治疗和护盾减少，并持续受到少量伤害")},
    {TEXT("水洼"),TEXT("站在上面的敌人会湿；遇麻变电场，遇冻变冰面，遇烫起雾")},
    {TEXT("冰面"),TEXT("站在上面的敌人起步和停下都变慢，被击退和冲刺更远；遇烫化成水洼")},
    {TEXT("火场"),TEXT("站在上面的敌人每秒多一层灼烧；遇湿熄灭起雾")},
    {TEXT("毒雾"),TEXT("站在里面的敌人会馊；遇烫整团爆炸")},
    {TEXT("电场"),TEXT("站在上面的敌人持续挨电并挂麻")},
    {ReactionFog,ReactionFogRule},
    {ReactionConduct,ReactionConductRule},
    {ReactionOverload,ReactionOverloadRule},
    {ReactionMelt,ReactionMeltRule},
    {ReactionMethane,ReactionMethaneRule},
    {ReactionFreeze,ReactionFreezeRule},
    {ReactionFerment,ReactionFermentRule},
    {ReactionShatter,ReactionShatterRule},
    {ReactionCorrode,ReactionCorrodeRule},
    {ReactionFrostbite,ReactionFrostbiteRule},
};

// 规则速查「元素反应」表格的格内短句（ReactionRules 的缩写），按 ELDCombatReaction 编号。
inline constexpr const TCHAR* ReactionBriefs[]={TEXT(""),TEXT("立刻结算灼烧，起雾弄湿周围"),TEXT("高伤并减速，波及附近湿的目标"),
    TEXT("高伤并破防，波及周围敌人"),TEXT("造成双倍伤害，脚下留水洼"),TEXT("高伤并重新灼烧，波及周围"),TEXT(""),TEXT("造成伤害并短暂定身"),
    TEXT("造成伤害，挂上更久更痛的馊"),TEXT(""),TEXT("造成伤害，下次挨技能更痛"),TEXT("造成伤害，叠加多层持久破防"),TEXT(""),TEXT("造成伤害，大幅降低攻速")};
// 死后镜头滑到击杀者最后的位置，圈上这块牌子。
inline constexpr TCHAR KilledYou[]=TEXT("击倒你的人");
// 按住放大的小地图：争夺点名字后面的倒数是等它开还是等它关。
inline constexpr TCHAR MapOpensIn[]=TEXT("开");
inline constexpr TCHAR MapClosesIn[]=TEXT("剩");
// 主菜单的练功场入口，和场里左侧的五步清单（LDPracticeSteps）。
inline constexpr TCHAR PracticeField[]=TEXT("练功场");
inline constexpr TCHAR PracticeGate[]=TEXT("交章圈");
inline constexpr const TCHAR* PracticeSteps[]={TEXT("放一次技能"),TEXT("装一张牌"),TEXT("凑成一个配方"),TEXT("喷满地盘"),TEXT("交一枚章")};
// 规则速查「元素」表格的「效果」列：烫、湿、麻、冻、馊。
inline constexpr const TCHAR* ElementBriefs[]={TEXT("持续灼烧，可叠层"),TEXT("降低移速"),TEXT("挨打时放电波及周围"),TEXT("降低攻速和移速"),TEXT("削弱治疗护盾并掉血")};
}
