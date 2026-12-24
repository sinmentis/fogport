#include "Character/LDEffectsKeeper.h"
#include "Misc/App.h"

bool ULDEffectsKeeper::ShouldCreateSubsystem(UObject* Outer) const
{
    return FApp::CanEverRender() && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void ULDEffectsKeeper::Keep(const TArray<FSoftObjectPath>& Paths)
{
    TArray<FSoftObjectPath> Fresh;
    for (const FSoftObjectPath& Path : Paths)
    {
        bool bKnown = false;
        Held.Add(Path, &bKnown);
        if (!bKnown) { Fresh.Add(Path); }
    }
    if (Fresh.IsEmpty()) { return; }
    if (TSharedPtr<FStreamableHandle> Handle = Streamable.RequestAsyncLoad(MoveTemp(Fresh), FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority))
    {
        Handles.Add(MoveTemp(Handle));
    }
}

void ULDEffectsKeeper::Release()
{
    for (const TSharedPtr<FStreamableHandle>& Handle : Handles) { if (Handle.IsValid()) { Handle->CancelHandle(); } }
    Handles.Reset();
    Held.Reset();
}

void ULDEffectsKeeper::Deinitialize()
{
    Release();
    Super::Deinitialize();
}
