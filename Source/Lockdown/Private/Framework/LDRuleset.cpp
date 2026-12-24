#include "Framework/LDRuleset.h"
#include "Framework/LDDemoEntry.h"
#include "Engine/World.h"
#include "UObject/Package.h"

const TCHAR* LDRuleset::Name(ELDRuleset Ruleset)
{
    switch (Ruleset)
    {
    case ELDRuleset::Classic: return TEXT("classic");
    case ELDRuleset::Practice: return TEXT("practice");
    case ELDRuleset::Brawl: return TEXT("brawl");
    default: return TEXT("unknown");
    }
}

const TCHAR* LDRuleset::Label(ELDRuleset Ruleset)
{
    switch (Ruleset)
    {
    case ELDRuleset::Classic: return TEXT("普通对局");
    case ELDRuleset::Practice: return TEXT("特效测试");
    case ELDRuleset::Brawl: return TEXT("淫人王");
    default: return TEXT("");
    }
}

bool LDRuleset::IsKnown(uint8 Value)
{
    return Value <= uint8(ELDRuleset::Brawl);
}

ELDRuleset LDRuleset::OfPackage(const FString& PackageName)
{
    const FString Name = UWorld::RemovePIEPrefix(PackageName);
    if (Name == LDDemoEntry::BrawlMap) { return ELDRuleset::Brawl; }
    if (Name == LDDemoEntry::VFXTestMap) { return ELDRuleset::Practice; }
    return ELDRuleset::Classic;
}

ELDRuleset LDRuleset::OfWorld(const UWorld* World)
{
    return World && World->GetOutermost() ? OfPackage(World->GetOutermost()->GetName()) : ELDRuleset::Classic;
}
