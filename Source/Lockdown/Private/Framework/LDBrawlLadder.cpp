#include "Framework/LDBrawlLadder.h"

#include "Dom/JsonObject.h"
#include "Framework/LDBrawlRoster.h"
#include "HAL/FileManager.h"
#include "Core/LDLog.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void FLDBrawlLadder::Join(TConstArrayView<FString> Newcomers)
{
    for (const FString& Name : Newcomers) { if (!Name.IsEmpty()) { Names.AddUnique(Name); } }
}

bool FLDBrawlLadder::Settle(const FString& Winner, const FString& Loser)
{
    const int32 Up = PlaceOf(Winner), Down = PlaceOf(Loser);
    if (Up == INDEX_NONE || Down == INDEX_NONE || Up <= Down) { return false; }
    Names.Swap(Up, Down);
    return true;
}

FString FLDBrawlLadder::ToJson() const
{
    TArray<TSharedPtr<FJsonValue>> Rows;
    for (const FString& Name : Names) { Rows.Add(MakeShared<FJsonValueString>(Name)); }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("version"), 1);
    Root->SetArrayField(TEXT("ladder"), Rows);
    FString Text;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
    return Text;
}

bool FLDBrawlLadder::FromJson(const FString& Text, FLDBrawlLadder& Out)
{
    TSharedPtr<FJsonObject> Root;
    TArray<FString> Read;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()
        || !Root->TryGetStringArrayField(TEXT("ladder"), Read) || Read.Contains(FString()) || TSet<FString>(Read).Num() != Read.Num())
    {
        return false;
    }
    Out.Names = MoveTemp(Read);
    return true;
}

FString FLDBrawlLadder::Path() { return FPaths::ProjectSavedDir() / TEXT("BrawlLadder.json"); }

FLDBrawlLadder FLDBrawlLadder::Load()
{
    FLDBrawlLadder Out;
    FString Text;
    if (FPaths::FileExists(Path()) && (!FFileHelper::LoadFileToString(Text, *Path()) || !FromJson(Text, Out)))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_BRAWL_LADDER_UNREADABLE path=%s"), *Path());
        IFileManager::Get().Move(*(Path() + TEXT(".bad")), *Path());
    }
    TArray<FString> Roster;
    for (const FLDBrawlRosterEntry& Entry : LDBrawlRoster::Entries()) { Roster.Add(Entry.Name); }
    Out.Join(Roster);
    return Out;
}

bool FLDBrawlLadder::Save() const
{
    // Written beside it first: a crash never leaves half a ladder.
    const FString Next = Path() + TEXT(".new");
    return FFileHelper::SaveStringToFile(ToJson(), *Next, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        && IFileManager::Get().Move(*Path(), *Next);
}
