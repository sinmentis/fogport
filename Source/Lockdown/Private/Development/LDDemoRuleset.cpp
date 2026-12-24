#include "Development/LDDemoRuleset.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentJson.h"
#include "Framework/LDDemoEntry.h"
#include "Core/LDLog.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#if __has_include("LDDemoRulesetContract.h") && __has_include("LDDemoContentContract.h")
#include "LDDemoRulesetContract.h"
#include "LDDemoContentContract.h"
#define LD_HAS_RULESET_CONTRACT 1
#else
#define LD_HAS_RULESET_CONTRACT 0
#endif

namespace LDDemoRulesetDetail
{
using LDDemoContent::FCheck;
using LDDemoContent::FValue;

struct FLoaded
{
    // The classic snapshot this ruleset was derived from (a new classic snapshot, e.g. a DEV reload, derives again).
    const FLDDemoContentSnapshot* From = nullptr;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    TArray<FString> Overridden;
};

FLoaded& BrawlCache()
{
    static FLoaded Cache;
    return Cache;
}

bool ReadRule(const TSharedPtr<FJsonObject>& Rules, const TCHAR* Key, const TCHAR* Unit, int64& Out, int64 Min, int64 Max,
    FCheck& Check)
{
    const FString Path = FString(TEXT("ruleset.rules.")) + Key;
    const TSharedPtr<FJsonValue> Value = Rules->TryGetField(Key);
    if (!Check.Require(Value.IsValid(), Path, TEXT("missing rule"))) { return false; }
    if (FCString::Strcmp(Unit, TEXT("count")) == 0)
    {
        return LDDemoContent::Integer(Value, Out, Check, Path, Min, Max);
    }
    const TSharedPtr<FJsonObject>* Object = nullptr;
    FString Shown;
    // ms, cm and bp carry {"<storage>": n, "unit": u} (Scripts/DemoRulesets.py _project_rule).
    const TCHAR* Storage = FCString::Strcmp(Unit, TEXT("ratio")) == 0 ? TEXT("bp") : Unit;
    if (!Check.Require(Value->TryGetObject(Object) && Object && (*Object)->Values.Num() == 2
            && (*Object)->TryGetStringField(TEXT("unit"), Shown) && Shown == Unit, Path, TEXT("rule has the wrong unit")))
    {
        return false;
    }
    return LDDemoContent::Integer((*Object)->TryGetField(Storage), Out, Check, Path, Min, Max);
}

bool ParsePayload(const TArray<uint8>& Payload, const TCHAR* Name, FValue& OutContent, TSharedPtr<FJsonObject>& OutRules,
    TArray<FString>& OutOverridden, FString& OutClassicSha, FString& Error, TSharedPtr<FJsonObject>* OutCombat=nullptr,
    TSharedPtr<FJsonObject>* OutBuild=nullptr, TArray<TSharedPtr<FJsonValue>>* OutFamilies=nullptr)
{
    FCheck Check(Error);
    FValue Root;
    if (!LDDemoContent::Parse(Payload, Root, Check, TEXT("ruleset"))) { return false; }
    const TSharedPtr<FJsonObject>* Object = nullptr;
    FString Format, Ruleset;
    int64 Revision = 0;
    if (!Check.Require(Root->TryGetObject(Object) && Object, TEXT("ruleset"), TEXT("not an object"))
        || !Check.Require((*Object)->TryGetStringField(TEXT("format"), Format) && Format == TEXT("lockdown-ruleset")
            && (*Object)->TryGetStringField(TEXT("ruleset"), Ruleset) && Ruleset == Name
            && (*Object)->TryGetNumberField(TEXT("format_revision"), Revision) && Revision == 1
            && (*Object)->TryGetStringField(TEXT("classic_payload_sha256"), OutClassicSha),
            TEXT("ruleset"), TEXT("unexpected ruleset header")))
    {
        return false;
    }
    OutContent = (*Object)->TryGetField(TEXT("content"));
    const TSharedPtr<FJsonObject>* Rules = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Overridden = nullptr;
    if (!Check.Require(OutContent.IsValid() && (*Object)->TryGetObjectField(TEXT("rules"), Rules) && Rules
            && (*Object)->TryGetArrayField(TEXT("overridden"), Overridden) && Overridden, TEXT("ruleset"),
            TEXT("a ruleset carries content, rules and its overridden keys")))
    {
        return false;
    }
    OutRules = *Rules;
    const TSharedPtr<FJsonObject>* Combat = nullptr;
    if (!Check.Require((*Object)->TryGetObjectField(TEXT("combat"), Combat) && Combat, TEXT("ruleset"),
            TEXT("a ruleset carries its combat switches")))
    {
        return false;
    }
    if (OutCombat) { *OutCombat = *Combat; }
    const TSharedPtr<FJsonObject>* Build = nullptr;
    if (!Check.Require((*Object)->TryGetObjectField(TEXT("build"), Build) && Build, TEXT("ruleset"),
            TEXT("a ruleset carries its build rules")))
    {
        return false;
    }
    if (OutBuild) { *OutBuild = *Build; }
    const TArray<TSharedPtr<FJsonValue>>* Families = nullptr;
    if (!Check.Require((*Object)->TryGetArrayField(TEXT("families"), Families) && Families, TEXT("ruleset"),
            TEXT("a ruleset carries its families")))
    {
        return false;
    }
    if (OutFamilies) { *OutFamilies = *Families; }
    OutOverridden.Reset();
    for (const TSharedPtr<FJsonValue>& Key : *Overridden) { OutOverridden.Add(Key->AsString()); }
    return true;
}

bool ProjectBrawlRules(const TSharedPtr<FJsonObject>& Rules, FLDBrawlRules& Out, FString& Error)
{
    FCheck Check(Error);
    FLDBrawlRules R;
    int64 Seats = 0, Level = 0, DuelWins = 0, PlacementWins = 0, FinalWins = 0, Head = 0, FirstPicks = 0, Picks = 0, Offer = 0, LoserOffer = 0,
        Rerolls = 0, LoserRerolls = 0, ArenaCm = 0, EntryCm = 0, ShrunkCm = 0;
    const bool bRead = ReadRule(Rules, TEXT("BRAWL.Seats"), TEXT("count"), Seats, 6, 6, Check)
        && ReadRule(Rules, TEXT("BRAWL.Level"), TEXT("count"), Level, 1, 16, Check)
        && ReadRule(Rules, TEXT("BRAWL.PickFirstSec"), TEXT("ms"), R.PickFirstMs, 5000, 120000, Check)
        && ReadRule(Rules, TEXT("BRAWL.PickSec"), TEXT("ms"), R.PickMs, 5000, 120000, Check)
        && ReadRule(Rules, TEXT("BRAWL.EntrySec"), TEXT("ms"), R.EntryMs, 0, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.BallResetSec"), TEXT("ms"), R.BallResetMs, 1000, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.BallFinishSec"), TEXT("ms"), R.BallFinishMs, 0, 5000, Check)
        && ReadRule(Rules, TEXT("BRAWL.BallCapSec"), TEXT("ms"), R.BallCapMs, 10000, 120000, Check)
        && ReadRule(Rules, TEXT("BRAWL.RoundSettleSec"), TEXT("ms"), R.RoundSettleMs, 0, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.DuelWins"), TEXT("count"), DuelWins, 1, 5, Check)
        && ReadRule(Rules, TEXT("BRAWL.PlacementWins"), TEXT("count"), PlacementWins, 1, 5, Check)
        && ReadRule(Rules, TEXT("BRAWL.FinalWins"), TEXT("count"), FinalWins, 1, 7, Check)
        && ReadRule(Rules, TEXT("BRAWL.FinalLeaderHead"), TEXT("count"), Head, 0, 6, Check)
        && ReadRule(Rules, TEXT("BRAWL.FirstRoundPicks"), TEXT("count"), FirstPicks, 0, 8, Check)
        && ReadRule(Rules, TEXT("BRAWL.RoundPicks"), TEXT("count"), Picks, 0, 8, Check)
        && ReadRule(Rules, TEXT("BRAWL.OfferSize"), TEXT("count"), Offer, 1, 5, Check)
        && ReadRule(Rules, TEXT("BRAWL.LoserOfferSize"), TEXT("count"), LoserOffer, 1, 6, Check)
        && ReadRule(Rules, TEXT("BRAWL.PickRerolls"), TEXT("count"), Rerolls, 0, 5, Check)
        && ReadRule(Rules, TEXT("BRAWL.LoserExtraRerolls"), TEXT("count"), LoserRerolls, 0, 5, Check)
        && ReadRule(Rules, TEXT("BRAWL.FamilyBias"), TEXT("ratio"), R.FamilyBiasBp, 0, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.ArenaRadius"), TEXT("cm"), ArenaCm, 300, 2000, Check)
        && ReadRule(Rules, TEXT("BRAWL.EntryRadius"), TEXT("cm"), EntryCm, 100, 1900, Check)
        && ReadRule(Rules, TEXT("BRAWL.RailDropSec"), TEXT("ms"), R.RailDropMs, 5000, 60000, Check)
        && ReadRule(Rules, TEXT("BRAWL.ShrinkSec"), TEXT("ms"), R.ShrinkMs, 5000, 60000, Check)
        && ReadRule(Rules, TEXT("BRAWL.ShrunkRadius"), TEXT("cm"), ShrunkCm, 0, 700, Check)
        && Check.Require(Rules->Values.Num() == 25, TEXT("ruleset.rules"), TEXT("unexpected rule"))
        && Check.Require(EntryCm < ArenaCm, TEXT("ruleset.rules"), TEXT("the entry points stand inside the arena"))
        && Check.Require(ShrunkCm < ArenaCm && R.RailDropMs + R.ShrinkMs < R.BallCapMs, TEXT("ruleset.rules"),
            TEXT("the ring shrinks, and ends its shrink before the technical cap"))
        && Check.Require(R.BallFinishMs + 1000 <= R.BallResetMs, TEXT("ruleset.rules"),
            TEXT("the finish leaves at least a second of the reset to stand up again"))
        && Check.Require(FinalWins > Head, TEXT("ruleset.rules"), TEXT("the final's head start leaves a ball to play"));
    if (!bRead) { return false; }
    R.Seats = int32(Seats); R.Level = int32(Level); R.DuelWins = int32(DuelWins); R.PlacementWins = int32(PlacementWins); R.FinalWins = int32(FinalWins);
    R.FinalLeaderHead = int32(Head); R.FirstRoundPicks = int32(FirstPicks); R.RoundPicks = int32(Picks); R.OfferSize = int32(Offer);
    R.LoserOfferSize = int32(LoserOffer); R.PickRerolls = int32(Rerolls); R.LoserExtraRerolls = int32(LoserRerolls);
    R.ArenaRadiusCm = double(ArenaCm); R.EntryRadiusCm = double(EntryCm);
    R.ShrunkRadiusCm = double(ShrunkCm);
    Out = R;
    return true;
}

// 淫人王 step 2: the combat object (Scripts/DemoRulesets.py COMBAT): every key, switches 0/1, times ms, ratios bp.
bool ProjectBrawlCombat(const TSharedPtr<FJsonObject>& Combat, FLDBrawlCombat& Out, FString& Error)
{
    FCheck Check(Error);
    FLDBrawlCombat C;
    int32 Read = 0;
    bool bOk = true;
    const auto Switch = [&](const TCHAR* Key, bool& Flag)
    {
        int64 Value = 0;
        bOk = bOk && ReadRule(Combat, Key, TEXT("count"), Value, 0, 1, Check);
        Flag = Value != 0;
        ++Read;
    };
    const auto Num = [&](const TCHAR* Key, const TCHAR* Unit, int64& Value, int64 Min, int64 Max)
    {
        bOk = bOk && ReadRule(Combat, Key, Unit, Value, Min, Max, Check);
        ++Read;
    };
    const auto Len = [&](const TCHAR* Key, double& Value, int64 Min, int64 Max)
    {
        int64 Cm = 0;
        bOk = bOk && ReadRule(Combat, Key, TEXT("cm"), Cm, Min, Max, Check);
        Value = double(Cm);
        ++Read;
    };
    int64 Speed = 0;
    Switch(TEXT("DUEL.Projectile"), C.bProjectile);
    Num(TEXT("DUEL.ProjectileSpeed"), TEXT("count"), Speed, 500, 8000);
    C.ProjectileSpeedCmPerSec = double(Speed);
    Switch(TEXT("DUEL.GroundDelay"), C.bGroundDelay);
    Num(TEXT("DUEL.GroundDelaySec"), TEXT("ms"), C.GroundDelayMs, 100, 2000);
    Switch(TEXT("DUEL.Lock"), C.bLock);
    Num(TEXT("DUEL.LockWindupSec"), TEXT("ms"), C.LockWindupMs, 50, 1000);
    Len(TEXT("DUEL.LockSlack"), C.LockSlackCm, 0, 300);
    Num(TEXT("DUEL.LockDamage"), TEXT("ratio"), C.LockDamageBp, 1000, 10000);
    Switch(TEXT("DUEL.BasicReach"), C.bBasicReach);
    Len(TEXT("DUEL.BasicSlack"), C.BasicSlackCm, 0, 200);
    Switch(TEXT("DUEL.DashGuard"), C.bDashGuard);
    Num(TEXT("DUEL.DashGuardSec"), TEXT("ms"), C.DashGuardMs, 0, 500);
    Switch(TEXT("DUEL.Parry"), C.bParry);
    Num(TEXT("DUEL.ParryWindowSec"), TEXT("ms"), C.ParryWindowMs, 100, 2000);
    Num(TEXT("DUEL.ParryCooldownSec"), TEXT("ms"), C.ParryCooldownMs, 1000, 60000);
    Num(TEXT("DUEL.ParryWhiffSec"), TEXT("ms"), C.ParryWhiffMs, 0, 2000);
    Num(TEXT("DUEL.ParrySlow"), TEXT("ratio"), C.ParrySlowBp, 0, 9000);
    Num(TEXT("DUEL.ParrySlowSec"), TEXT("ms"), C.ParrySlowMs, 0, 3000);
    Switch(TEXT("DUEL.Whiff"), C.bWhiff);
    Num(TEXT("DUEL.WhiffQWSec"), TEXT("ms"), C.WhiffQWMs, 0, 2000);
    Num(TEXT("DUEL.WhiffESec"), TEXT("ms"), C.WhiffEMs, 0, 2000);
    Num(TEXT("DUEL.WhiffMoveScale"), TEXT("ratio"), C.WhiffMoveBp, 1000, 10000);
    Switch(TEXT("DUEL.Feint"), C.bFeint);
    Num(TEXT("DUEL.FeintRecastSec"), TEXT("ms"), C.FeintRecastMs, 0, 10000);
    int64 FeintMomentum = 0;
    Num(TEXT("DUEL.FeintMomentum"), TEXT("count"), FeintMomentum, 0, 100);
    C.FeintMomentumP2 = FeintMomentum * 100;
    Switch(TEXT("DUEL.Stagger"), C.bStagger);
    Num(TEXT("DUEL.StaggerSec"), TEXT("ms"), C.StaggerMs, 10, 1000);
    Num(TEXT("DUEL.StaggerSlow"), TEXT("ratio"), C.StaggerSlowBp, 0, 9000);
    Num(TEXT("DUEL.StaggerSlowSec"), TEXT("ms"), C.StaggerSlowMs, 0, 3000);
    Num(TEXT("DUEL.StaggerGapSec"), TEXT("ms"), C.StaggerGapMs, 0, 10000);
    Switch(TEXT("DUEL.Push"), C.bPush);
    Len(TEXT("DUEL.AcePush"), C.AcePushCm, 0, 2000);
    Len(TEXT("DUEL.ThirdPush"), C.ThirdPushCm, 0, 2000);
    Num(TEXT("DUEL.PushFloor"), TEXT("ratio"), C.PushFloorBp, 0, 40000);
    Num(TEXT("DUEL.PushPerLost"), TEXT("ratio"), C.PushPerLostBp, 0, 40000);
    Num(TEXT("DUEL.PushCardCap"), TEXT("ratio"), C.PushCardCapBp, 10000, 40000);
    Switch(TEXT("DUEL.Health"), C.bHealth);
    Num(TEXT("DUEL.HealthScale"), TEXT("ratio"), C.HealthScaleBp, 2000, 20000);
    Switch(TEXT("DUEL.Brain"), C.bBrain);
    if (!bOk || !Check.Require(Combat->Values.Num() == Read, TEXT("ruleset.combat"), TEXT("unexpected combat key"))) { return false; }
    Out = C;
    return true;
}

// The build object (Scripts/DemoRulesets.py BUILD, BUILD_CARDS): its rules and its three card lists, every one required.
bool ProjectBrawlBuild(const TSharedPtr<FJsonObject>& Build, FLDBrawlBuild& Out, FString& Error)
{
    FCheck Check(Error);
    FLDBrawlBuild B;
    const TSharedPtr<FJsonObject>* Rules = nullptr;
    if (!Check.Require(Build->TryGetObjectField(TEXT("rules"), Rules) && Rules && Build->Values.Num() == 4, TEXT("ruleset.build"),
            TEXT("build carries rules, amp_cards, body_amps and banned_cards")))
    {
        return false;
    }
    int32 Read = 0;
    bool bOk = true;
    const auto Ratio = [&](const TCHAR* Key, int64& Value, int64 Min, int64 Max)
    {
        bOk = bOk && ReadRule(*Rules, Key, TEXT("ratio"), Value, Min, Max, Check);
        ++Read;
    };
    const auto Count = [&](const TCHAR* Key, int32& Value, int64 Max)
    {
        int64 Wide = 0;
        bOk = bOk && ReadRule(*Rules, Key, TEXT("count"), Wide, 0, Max, Check);
        Value = int32(Wide);
        ++Read;
    };
    const auto Cards = [&](const TCHAR* Key, TArray<FName>& Value)
    {
        const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
        bOk = bOk && Check.Require(Build->TryGetArrayField(Key, List) && List, FString(TEXT("ruleset.build.")) + Key, TEXT("missing card list"));
        if (!bOk) { return; }
        for (const TSharedPtr<FJsonValue>& Card : *List)
        {
            FString Id;
            bOk = bOk && Check.Require(Card.IsValid() && Card->TryGetString(Id) && !Id.IsEmpty() && !Value.Contains(FName(*Id)),
                FString(TEXT("ruleset.build.")) + Key, TEXT("a card list holds distinct card ids"));
            if (bOk) { Value.Add(FName(*Id)); }
        }
    };
    Ratio(TEXT("BUILD.ReleaseGrowthCap"), B.ReleaseGrowthCapBp, 10000, 30000);
    Ratio(TEXT("BUILD.FollowupShare"), B.FollowupShareBp, 0, 10000);
    Ratio(TEXT("BUILD.SustainScale"), B.SustainBp, 1000, 20000);
    Count(TEXT("BUILD.AmpsPerRelease"), B.AmpsPerRelease, 1);
    Count(TEXT("BUILD.AmpsPerSkill"), B.AmpsPerSkill, 4);
    Ratio(TEXT("BUILD.CardDamageScale"), B.CardDamageBp, 1000, 20000);
    Ratio(TEXT("BUILD.HotHandCritShare"), B.HotHandCritBp, 0, 10000);
    Ratio(TEXT("BUILD.CardCostScale"), B.CardCostBp, 0, 20000);
    Ratio(TEXT("BUILD.AmpCardCostScale"), B.AmpCardCostBp, 0, 20000);
    Count(TEXT("BUILD.SlotCapQ"), B.SlotCaps[0], 8);
    Count(TEXT("BUILD.SlotCapW"), B.SlotCaps[1], 8);
    Count(TEXT("BUILD.SlotCapE"), B.SlotCaps[2], 8);
    Count(TEXT("BUILD.SlotCapBody"), B.SlotCaps[FLDBrawlBuild::BodySlot], 8);
    Cards(TEXT("amp_cards"), B.AmpCards);
    Cards(TEXT("body_amps"), B.BodyAmps);
    Cards(TEXT("banned_cards"), B.BannedCards);
    if (!bOk || !Check.Require((*Rules)->Values.Num() == Read, TEXT("ruleset.build"), TEXT("unexpected build rule"))) { return false; }
    Out = MoveTemp(B);
    return true;
}

// The families (Scripts/DemoRulesets.py _project_families, which checks every id against the classic content).
bool ProjectBrawlFamilies(const TArray<TSharedPtr<FJsonValue>>& Families, TArray<FLDBrawlFamily>& Out, FString& Error)
{
    FCheck Check(Error);
    TArray<FLDBrawlFamily> Read;
    for (const TSharedPtr<FJsonValue>& Value : Families)
    {
        const TSharedPtr<FJsonObject>* Row = nullptr;
        FString Id, Name, Core;
        TArray<FString> Skills, Cards;
        if (!Check.Require(Value.IsValid() && Value->TryGetObject(Row) && Row && (*Row)->Values.Num() == 5
                && (*Row)->TryGetStringField(TEXT("id"), Id) && !Id.IsEmpty() && (*Row)->TryGetStringField(TEXT("name"), Name)
                && (*Row)->TryGetStringField(TEXT("core"), Core) && (*Row)->TryGetStringArrayField(TEXT("skills"), Skills)
                && Skills.Num() == 3 && (*Row)->TryGetStringArrayField(TEXT("cards"), Cards) && Cards.Contains(Core),
                TEXT("ruleset.families"), TEXT("a family carries id, name, core, three skills and its cards")))
        {
            return false;
        }
        FLDBrawlFamily& Family = Read.AddDefaulted_GetRef();
        Family.Id = FName(*Id);
        Family.Name = Name;
        Family.Core = FName(*Core);
        for (const FString& Skill : Skills) { Family.Skills.Add(FName(*Skill)); }
        for (const FString& Card : Cards) { Family.Cards.Add(FName(*Card)); }
    }
    if (!Check.Require(Read.Num() >= 3, TEXT("ruleset.families"), TEXT("the first pick shows three families"))) { return false; }
    Out = MoveTemp(Read);
    return true;
}

bool ReadVerified(ELDRuleset Ruleset, TArray<uint8>& Out, FString& Error)
{
    const FString Path = LDDemoRuleset::PayloadPath(Ruleset);
#if LD_HAS_RULESET_CONTRACT
    if (Ruleset != ELDRuleset::Brawl || !LDDemoEntry::VerifyFileHash(Path, LD_DEMO_RULESET_BRAWL_SHA256, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("No ruleset payload for this ruleset."); }
        return false;
    }
    return LDDemoContent::ReadFile(Path, Out, Error);
#else
    Error = TEXT("缺少已编译的规则集契约。请运行 python -B Scripts/DemoRulesets.py 后重新构建。");
    return false;
#endif
}
}

FString LDDemoRuleset::PayloadPath(ELDRuleset Ruleset)
{
    return FPaths::ProjectContentDir() / TEXT("Lockdown/Data/Demo") / FString::Printf(TEXT("ruleset_%s.json"), LDRuleset::Name(Ruleset));
}

FString LDDemoRuleset::DescribeCombat(const FLDBrawlCombat& C)
{
    FString Out;
    const auto Add = [&Out](const TCHAR* Name, bool bOn) { if (bOn) { Out += Out.IsEmpty() ? Name : FString(TEXT(",")) + Name; } };
    Add(TEXT("projectile"), C.bProjectile); Add(TEXT("ground_delay"), C.bGroundDelay); Add(TEXT("lock"), C.bLock);
    Add(TEXT("basic_reach"), C.bBasicReach); Add(TEXT("dash_guard"), C.bDashGuard); Add(TEXT("parry"), C.bParry);
    Add(TEXT("whiff"), C.bWhiff); Add(TEXT("feint"), C.bFeint); Add(TEXT("stagger"), C.bStagger); Add(TEXT("push"), C.bPush); Add(TEXT("health"), C.bHealth);
    Add(TEXT("brain"), C.bBrain);
    return Out.IsEmpty() ? FString(TEXT("none")) : Out;
}

bool LDDemoRuleset::ParseBrawlCombat(const TArray<uint8>& Payload, FLDBrawlCombat& Out, FString& Error)
{
    using namespace LDDemoRulesetDetail;
    FValue Content;
    TSharedPtr<FJsonObject> Rules, Combat;
    TArray<FString> Overridden;
    FString ClassicSha;
    return ParsePayload(Payload, TEXT("brawl"), Content, Rules, Overridden, ClassicSha, Error, &Combat)
        && ProjectBrawlCombat(Combat, Out, Error);
}

bool LDDemoRuleset::ParseBrawlBuild(const TArray<uint8>& Payload, FLDBrawlBuild& Out, FString& Error)
{
    using namespace LDDemoRulesetDetail;
    FValue Content;
    TSharedPtr<FJsonObject> Rules, Combat, Build;
    TArray<TSharedPtr<FJsonValue>> Families;
    TArray<FString> Overridden;
    FString ClassicSha;
    FLDBrawlRules Parsed;
    if (!ParsePayload(Payload, TEXT("brawl"), Content, Rules, Overridden, ClassicSha, Error, &Combat, &Build, &Families)
        || !ProjectBrawlRules(Rules, Parsed, Error) || !ProjectBrawlBuild(Build, Out, Error)
        || !ProjectBrawlFamilies(Families, Out.Families, Error))
    {
        return false;
    }
    Out.FamilyBiasBp = Parsed.FamilyBiasBp;
    return true;
}

bool LDDemoRuleset::ParseBrawlRules(const TArray<uint8>& Payload, FLDBrawlRules& Out, FString& Error)
{
    using namespace LDDemoRulesetDetail;
    FValue Content;
    TSharedPtr<FJsonObject> Rules;
    TArray<FString> Overridden;
    FString ClassicSha;
    return ParsePayload(Payload, TEXT("brawl"), Content, Rules, Overridden, ClassicSha, Error) && ProjectBrawlRules(Rules, Out, Error);
}

bool LDDemoRuleset::LoadBrawlRules(FLDBrawlRules& Out, FString& Error)
{
    TArray<uint8> Payload;
    return LDDemoRulesetDetail::ReadVerified(ELDRuleset::Brawl, Payload, Error) && ParseBrawlRules(Payload, Out, Error);
}

bool LDDemoRuleset::Load(ELDRuleset Ruleset, const TSharedPtr<const FLDDemoContentSnapshot>& Classic,
    TSharedPtr<const FLDDemoContentSnapshot>& Out, FString& Error)
{
    using namespace LDDemoRulesetDetail;
    Out.Reset();
    if (!Classic.IsValid()) { Error = TEXT("A ruleset derives from the approved classic content."); return false; }
    if (Ruleset != ELDRuleset::Brawl)
    {
        Out = Classic;
        Error.Reset();
        return true;
    }
    if (!IsInGameThread()) { Error = TEXT("Ruleset content is only read on the game thread."); return false; }
    FLoaded& Cache = BrawlCache();
    if (Cache.Content.IsValid() && Cache.From == Classic.Get())
    {
        Out = Cache.Content;
        Error.Reset();
        return true;
    }
    TArray<uint8> Payload;
    FValue Content;
    TSharedPtr<FJsonObject> Rules, CombatRules, BuildRules;
    TArray<TSharedPtr<FJsonValue>> Families;
    TArray<FString> Overridden;
    FString ClassicSha;
    FLDBrawlRules Parsed;
    FLDBrawlCombat Combat;
    FLDBrawlBuild Build;
    FLDDemoContentDefinitions Definitions;
    if (!ReadVerified(Ruleset, Payload, Error)
        || !ParsePayload(Payload, TEXT("brawl"), Content, Rules, Overridden, ClassicSha, Error, &CombatRules, &BuildRules, &Families)
        || !ProjectBrawlRules(Rules, Parsed, Error) || !ProjectBrawlCombat(CombatRules, Combat, Error)
        || !ProjectBrawlBuild(BuildRules, Build, Error) || !ProjectBrawlFamilies(Families, Build.Families, Error))
    {
        return false;
    }
    Build.FamilyBiasBp = Parsed.FamilyBiasBp;
#if LD_HAS_RULESET_CONTRACT
    if (ClassicSha != LD_DEMO_CONTENT_PAYLOAD_SHA256)
    {
        Error = TEXT("规则集是从另一份旧模式数据生成的。请运行 python -B Scripts/DemoRulesets.py 后重新构建。");
        return false;
    }
#endif
    if (!LDDemoContent::ProjectRulesetContent(Content, Classic->Get().Identity, Definitions, Error)) { return false; }
#if !UE_BUILD_SHIPPING
    // DEV A/B (docs/systems/BRAWL_COMBAT.md): -LDDuelOff plays the brawl without step 2: every combat switch off and the
    // classic move speed back.
    if (FParse::Param(FCommandLine::Get(), TEXT("LDDuelOff")))
    {
        Combat = FLDBrawlCombat();
        Definitions.Parameters.MoveSpeedCmPerSec = Classic->Get().Parameters.MoveSpeedCmPerSec;
        UE_LOG(LogLDMatch, Display, TEXT("LD_RULESET_DUEL_OFF the brawl runs without its step-2 combat (DEV A/B)"));
    }
#endif
    Definitions.Combat = Combat;
    Definitions.Build = MoveTemp(Build);
    Cache.From = Classic.Get();
    Cache.Content = ULDDemoContentCatalog::MakeRulesetSnapshot(MoveTemp(Definitions));
    Cache.Overridden = MoveTemp(Overridden);
    UE_LOG(LogLDMatch, Display, TEXT("LD_RULESET_LOADED ruleset=%s overridden=%d combat=%s"), LDRuleset::Name(Ruleset),
        Cache.Overridden.Num(), *LDDemoRuleset::DescribeCombat(Combat));
    Out = Cache.Content;
    Error.Reset();
    return true;
}

bool LDDemoRuleset::Overridden(ELDRuleset Ruleset, TArray<FString>& Out, FString& Error)
{
    Out.Reset();
    if (Ruleset != ELDRuleset::Brawl) { Error.Reset(); return true; }
    TArray<uint8> Payload;
    LDDemoContent::FValue Content;
    TSharedPtr<FJsonObject> Rules;
    FString ClassicSha;
    return LDDemoRulesetDetail::ReadVerified(Ruleset, Payload, Error)
        && LDDemoRulesetDetail::ParsePayload(Payload, TEXT("brawl"), Content, Rules, Out, ClassicSha, Error);
}
