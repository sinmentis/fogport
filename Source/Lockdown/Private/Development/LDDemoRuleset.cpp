#include "Development/LDDemoRuleset.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentJson.h"
#include "Framework/LDDemoEntry.h"
#include "Core/LDLog.h"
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
    TArray<FString>& OutOverridden, FString& OutClassicSha, FString& Error)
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
    OutOverridden.Reset();
    for (const TSharedPtr<FJsonValue>& Key : *Overridden) { OutOverridden.Add(Key->AsString()); }
    return true;
}

bool ProjectBrawlRules(const TSharedPtr<FJsonObject>& Rules, FLDBrawlRules& Out, FString& Error)
{
    FCheck Check(Error);
    FLDBrawlRules R;
    int64 Seats = 0, Level = 0, DuelWins = 0, FinalWins = 0, Head = 0, FirstPicks = 0, Picks = 0, Offer = 0, LoserOffer = 0,
        Rerolls = 0, LoserRerolls = 0, ArenaCm = 0, EntryCm = 0;
    const bool bRead = ReadRule(Rules, TEXT("BRAWL.Seats"), TEXT("count"), Seats, 6, 6, Check)
        && ReadRule(Rules, TEXT("BRAWL.Level"), TEXT("count"), Level, 1, 16, Check)
        && ReadRule(Rules, TEXT("BRAWL.PickFirstSec"), TEXT("ms"), R.PickFirstMs, 5000, 120000, Check)
        && ReadRule(Rules, TEXT("BRAWL.PickSec"), TEXT("ms"), R.PickMs, 5000, 120000, Check)
        && ReadRule(Rules, TEXT("BRAWL.EntrySec"), TEXT("ms"), R.EntryMs, 0, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.BallResetSec"), TEXT("ms"), R.BallResetMs, 1000, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.BallCapSec"), TEXT("ms"), R.BallCapMs, 10000, 120000, Check)
        && ReadRule(Rules, TEXT("BRAWL.RoundSettleSec"), TEXT("ms"), R.RoundSettleMs, 0, 10000, Check)
        && ReadRule(Rules, TEXT("BRAWL.DuelWins"), TEXT("count"), DuelWins, 1, 5, Check)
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
        && Check.Require(Rules->Values.Num() == 20, TEXT("ruleset.rules"), TEXT("unexpected rule"))
        && Check.Require(EntryCm < ArenaCm, TEXT("ruleset.rules"), TEXT("the entry points stand inside the arena"))
        && Check.Require(FinalWins > Head, TEXT("ruleset.rules"), TEXT("the final's head start leaves a ball to play"));
    if (!bRead) { return false; }
    R.Seats = int32(Seats); R.Level = int32(Level); R.DuelWins = int32(DuelWins); R.FinalWins = int32(FinalWins);
    R.FinalLeaderHead = int32(Head); R.FirstRoundPicks = int32(FirstPicks); R.RoundPicks = int32(Picks); R.OfferSize = int32(Offer);
    R.LoserOfferSize = int32(LoserOffer); R.PickRerolls = int32(Rerolls); R.LoserExtraRerolls = int32(LoserRerolls);
    R.ArenaRadiusCm = double(ArenaCm); R.EntryRadiusCm = double(EntryCm);
    Out = R;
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
    TSharedPtr<FJsonObject> Rules;
    TArray<FString> Overridden;
    FString ClassicSha;
    FLDBrawlRules Parsed;
    FLDDemoContentDefinitions Definitions;
    if (!ReadVerified(Ruleset, Payload, Error) || !ParsePayload(Payload, TEXT("brawl"), Content, Rules, Overridden, ClassicSha, Error)
        || !ProjectBrawlRules(Rules, Parsed, Error))
    {
        return false;
    }
#if LD_HAS_RULESET_CONTRACT
    if (ClassicSha != LD_DEMO_CONTENT_PAYLOAD_SHA256)
    {
        Error = TEXT("规则集是从另一份旧模式数据生成的。请运行 python -B Scripts/DemoRulesets.py 后重新构建。");
        return false;
    }
#endif
    if (!LDDemoContent::ProjectRulesetContent(Content, Classic->Get().Identity, Definitions, Error)) { return false; }
    Cache.From = Classic.Get();
    Cache.Content = ULDDemoContentCatalog::MakeRulesetSnapshot(MoveTemp(Definitions));
    Cache.Overridden = MoveTemp(Overridden);
    UE_LOG(LogLDMatch, Display, TEXT("LD_RULESET_LOADED ruleset=%s overridden=%d"), LDRuleset::Name(Ruleset), Cache.Overridden.Num());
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
