#include "Framework/LDMatchTimeline.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Development/LDDemoContentDefinitions.h"

bool FLDTimelineParameters::FromContent(const FLDDemoContentParameters& Content, FLDTimelineParameters& Out, FString& Error)
{
    Out = {};
    if (Content.FieldSegmentsMs.Num() != TimedSegments)
    {
        Error = TEXT("MATCH.FieldSegmentSec must list one length per timed field segment.");
        return false;
    }
    for (int32 Index = 0; Index < TimedSegments; ++Index) { Out.FieldSegmentMs[Index] = Content.FieldSegmentsMs[Index]; }
    Out.OpeningBuildMs = Content.RestOpeningBuildMs;
    Out.BuildMs = Content.RestBuildMs;
    Out.ReturnMs = Content.RestReturnMs;
    return Out.Validate(Error);
}

bool FLDTimelineParameters::FromBrawl(const FLDDemoContentParameters& Content, FLDTimelineParameters& Out, FString& Error)
{
    Out = {};
    const FLDDemoBrawlParameters& Brawl = Content.Brawl;
    if (Brawl.Rounds < 2 || Brawl.Rounds - 1 > MaxTimedSegments)
    {
        Error = TEXT("BRAWL.Rounds must leave one to six timed rounds before the deciding round.");
        return false;
    }
    Out.Segments = uint8(Brawl.Rounds - 1);
    for (int32 Index = 0; Index < Out.Segments; ++Index) { Out.FieldSegmentMs[Index] = Brawl.RoundMs + Brawl.OvertimeMs; }
    Out.OpeningBuildMs = Brawl.PickMs;
    Out.BuildMs = Brawl.PickMs;
    Out.ReturnMs = Brawl.EntryMs;
    return Out.Validate(Error);
}

bool FLDTimelineParameters::Validate(FString& Error) const
{
    // Each value is bounded by an int32 of seconds so every sum of a whole match stays far inside int64.
    constexpr int64 Bound = int64(MAX_int32) * 1000;
    if (Segments < 1 || Segments > MaxTimedSegments)
    {
        Error = TEXT("A timeline has one to six timed field segments.");
        return false;
    }
    TArray<int64, TInlineAllocator<MaxTimedSegments + 3>> PositiveDurations = {OpeningBuildMs, BuildMs, ReturnMs};
    for (int32 Index = 0; Index < Segments; ++Index) { PositiveDurations.Add(FieldSegmentMs[Index]); }
    for (const int64 Duration : PositiveDurations)
    {
        if (Duration <= 0 || Duration > Bound)
        {
            Error = TEXT("Every approved timeline duration must be positive and bounded.");
            return false;
        }
    }
    Error.Reset();
    return true;
}

int64 FLDTimelineParameters::SegmentEndT(uint8 Segment) const
{
    if (Segment >= Segments) { return 0; }
    int64 End = 0;
    for (uint8 Index = 0; Index <= Segment; ++Index) { End += FieldSegmentMs[Index]; }
    return End;
}

bool FLDMatchTimeline::Begin(const FLDTimelineParameters& InParameters, int64 StartMs, FString& Error, bool bOpenEndedField)
{
    Reset();
    if (StartMs < 0 || !InParameters.Validate(Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The timeline starts at a nonnegative authority instant."); }
        return false;
    }
    Parameters = InParameters;
    Stage = ELDMatchStage::Rest;
    TArray<FLDTimelineEvent> Ignored;
    if (bOpenEndedField)
    {
        bOpenEnded = true;
        return EnterField(StartMs, Ignored, Error);
    }
    if (!EnterRest(0, StartMs, Ignored, Error))
    {
        Reset();
        return false;
    }
    return true;
}

int64 FLDMatchTimeline::FieldMsAt(int64 AtMs) const
{
    AtMs = CountdownNowMs(AtMs);
    if (!IsFieldRunning() || AtMs <= FieldStartedAtMs) { return FieldBaseMs; }
    const int64 Elapsed = AtMs - FieldStartedAtMs;
    if (Stage == ELDMatchStage::Field && !bOpenEnded)
    {
        const int64 EndT = Parameters.SegmentEndT(FieldSegment);
        return FMath::Min(EndT, FieldBaseMs + Elapsed);
    }
    return FieldBaseMs > MAX_int64 - Elapsed ? MAX_int64 : FieldBaseMs + Elapsed;
}

int64 FLDMatchTimeline::FieldDueAuthorityMs(int64 AtMs, int64 FieldAtMs) const
{
    if (bCountdownPaused || !IsFieldRunning() || FieldAtMs <= FieldMsAt(AtMs)) { return MAX_int64; }
    if (Stage == ELDMatchStage::Field && !bOpenEnded && FieldAtMs > Parameters.SegmentEndT(FieldSegment)) { return MAX_int64; }
    const int64 Offset = FieldAtMs - FieldBaseMs;
    return FieldStartedAtMs > MAX_int64 - Offset ? MAX_int64 : FieldStartedAtMs + Offset;
}

int64 FLDMatchTimeline::NextDueMs() const
{
    if (bCountdownPaused || bOpenEnded) { return MAX_int64; }
    switch (Stage)
    {
    case ELDMatchStage::Rest: return StepEndsAtMs;
    case ELDMatchStage::Field:
        return FieldStartedAtMs + (Parameters.SegmentEndT(FieldSegment) - FieldBaseMs);
    default: return MAX_int64;
    }
}

int64 FLDMatchTimeline::StepDuration(ELDRestStep InStep) const
{
    switch (InStep)
    {
    case ELDRestStep::Build:
        return RestIndex == 0 ? Parameters.OpeningBuildMs : Parameters.BuildMs;
    case ELDRestStep::Return: return Parameters.ReturnMs;
    default: return 0;
    }
}

bool FLDMatchTimeline::EnterRest(uint8 Index, int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error)
{
    if (Index > Parameters.Segments)
    {
        Error = TEXT("The match has no rest after the final field.");
        return false;
    }
    Stage = ELDMatchStage::Rest;
    RestIndex = Index;
    FieldSegment = Index;
    FLDTimelineEvent& Event = Out.AddDefaulted_GetRef();
    Event.Kind = ELDTimelineEventKind::EnterRest;
    Event.RestIndex = Index;
    Event.FieldSegment = FieldSegment;
    Event.AtMs = AtMs;
    Event.Value = FieldBaseMs;
    return EnterStep(ELDRestStep::Build, AtMs, Out, Error);
}

bool FLDMatchTimeline::EnterStep(ELDRestStep NewStep, int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error)
{
    int64 EndsAt = 0;
    if (!LDMatchLifecycle::AddDurationMs(AtMs, StepDuration(NewStep), EndsAt, Error)) { return false; }
    Step = NewStep;
    StepStartedAtMs = AtMs;
    StepEndsAtMs = EndsAt;
    FLDTimelineEvent& Event = Out.AddDefaulted_GetRef();
    Event.Kind = ELDTimelineEventKind::EnterStep;
    Event.RestIndex = RestIndex;
    Event.FieldSegment = FieldSegment;
    Event.Step = NewStep;
    Event.AtMs = AtMs;
    return true;
}

bool FLDMatchTimeline::EnterField(int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error)
{
    FieldSegment = RestIndex;
    Stage = FieldSegment >= Parameters.Segments ? ELDMatchStage::FinalField : ELDMatchStage::Field;
    Step = ELDRestStep::None;
    FieldStartedAtMs = AtMs;
    StepStartedAtMs = AtMs;
    StepEndsAtMs = NextDueMs();
    FLDTimelineEvent& Event = Out.AddDefaulted_GetRef();
    Event.Kind = ELDTimelineEventKind::EnterField;
    Event.RestIndex = RestIndex;
    Event.FieldSegment = FieldSegment;
    Event.AtMs = AtMs;
    Event.Value = FieldBaseMs;
    Error.Reset();
    return true;
}

bool FLDMatchTimeline::Advance(int64 AtMs, bool bAllowLock, bool bBodiesReady, TArray<FLDTimelineEvent>& Out, FString& Error)
{
    if (!IsActive())
    {
        Error = TEXT("The timeline is not running.");
        return false;
    }
    if (bCountdownPaused) { Error.Reset(); return true; }
    // Every transition happens at its own scheduled instant; one call settles a chain of zero-length steps too.
    for (int32 Guard = 0; Guard < 64; ++Guard)
    {
        const int64 Due = NextDueMs();
        if (Due > AtMs) { Error.Reset(); return true; }
        if (Stage == ELDMatchStage::Field)
        {
            FieldBaseMs = Parameters.SegmentEndT(FieldSegment);
            if (!EnterRest(FieldSegment + 1, Due, Out, Error)) { return false; }
            continue;
        }
        if (Stage != ELDMatchStage::Rest)
        {
            Error = TEXT("Only a rest or a timed field segment can be due.");
            return false;
        }
        bool bStepped = false;
        switch (Step)
        {
        case ELDRestStep::Build:
        {
            if (!bAllowLock) { Error.Reset(); return true; }
            FLDTimelineEvent& Lock = Out.AddDefaulted_GetRef();
            Lock.Kind = ELDTimelineEventKind::LockBuild;
            Lock.RestIndex = RestIndex;
            Lock.FieldSegment = FieldSegment;
            Lock.Step = ELDRestStep::Build;
            Lock.AtMs = Due;
            bStepped = EnterStep(ELDRestStep::Return, Due, Out, Error);
            break;
        }
        case ELDRestStep::Return:
        {
            if (!bBodiesReady)
            {
                bEntryHeld = true;
                Error.Reset();
                return true;
            }
            // A held entry starts when its bodies stand ready; the paused T starts then.
            const int64 At = bEntryHeld ? AtMs : Due;
            bEntryHeld = false;
            bStepped = EnterField(At, Out, Error);
            break;
        }
        default: Error = TEXT("A rest has no current step."); return false;
        }
        if (!bStepped) { return false; }
    }
    Error = TEXT("The timeline did not settle within a bounded number of transitions.");
    return false;
}

bool FLDMatchTimeline::FinishBuildEarly(int64 AtMs, bool& bChanged, FString& Error)
{
    bChanged = false;
    if (bCountdownPaused) { Error.Reset(); return true; }
    if (!IsRest() || Step != ELDRestStep::Build || AtMs < StepStartedAtMs || AtMs >= StepEndsAtMs)
    {
        Error = TEXT("Ready only applies inside the current rest build window.");
        return false;
    }
    if (StepEndsAtMs > AtMs)
    {
        StepEndsAtMs = AtMs;
        bChanged = true;
    }
    Error.Reset();
    return true;
}

#if WITH_DEV_AUTOMATION_TESTS
bool FLDMatchTimeline::DevSetCountdownPaused(bool bPaused, int64 AtMs, FString& Error)
{
    if (!IsActive() || AtMs < 0 || (bCountdownPaused && AtMs < CountdownPausedAtMs))
    { Error = TEXT("倒计时只能在有效且时间递增的对局中暂停"); return false; }
    if (bPaused == bCountdownPaused) { Error.Reset(); return true; }
    if (bPaused) { CountdownPausedAtMs = AtMs; bCountdownPaused = true; }
    else
    {
        const int64 Delta = AtMs - CountdownPausedAtMs;
        for (int64* Time : {&StepStartedAtMs, &StepEndsAtMs, &FieldStartedAtMs})
        { if (*Time != MAX_int64 && *Time > MAX_int64 - Delta) { Error = TEXT("倒计时恢复超出时间范围"); return false; } }
        StepStartedAtMs += Delta;
        if (StepEndsAtMs != MAX_int64) { StepEndsAtMs += Delta; }
        FieldStartedAtMs += Delta;
        bCountdownPaused = false;
        CountdownPausedAtMs = 0;
    }
    Error.Reset(); return true;
}

bool FLDMatchTimeline::DevAdvanceCountdown(int64 SkipMs, FString& Error)
{
    if (!IsActive() || bCountdownPaused || SkipMs < 0)
    { Error = TEXT("倒计时只能在有效且未暂停的对局中前进"); return false; }
    for (const int64 Time : {StepStartedAtMs, StepEndsAtMs, FieldStartedAtMs})
    { if (Time != MAX_int64 && Time < MIN_int64 + SkipMs) { Error = TEXT("倒计时前进超出时间范围"); return false; } }
    StepStartedAtMs -= SkipMs;
    if (StepEndsAtMs != MAX_int64) { StepEndsAtMs -= SkipMs; }
    FieldStartedAtMs -= SkipMs;
    Error.Reset(); return true;
}

bool FLDMatchTimeline::DevFinishPreparation(int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error)
{
    if (bCountdownPaused || !IsRest() || RestIndex != 0 || Step != ELDRestStep::Build || AtMs < StepStartedAtMs)
    {
        Error = TEXT("只能在开局准备阶段跳过准备");
        return false;
    }
    StepEndsAtMs = AtMs;
    // Field bodies are still prepared by the normal return path.
    if (!Advance(AtMs, true, false, Out, Error)) { return false; }
    StepEndsAtMs = AtMs;
    // Transactions follows this step's world phase: entry can first commit at the next actual world boundary.
    bEntryHeld = true;
    return true;
}

bool FLDMatchTimeline::DevSkipToFinalRest(int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error)
{
    if (Stage != ELDMatchStage::Field || AtMs < FieldStartedAtMs)
    {
        Error = TEXT("Only a running timed field segment can skip to the final field.");
        return false;
    }
    FieldBaseMs = Parameters.SegmentEndT(Parameters.Segments - 1);
    if (!EnterRest(Parameters.Segments, AtMs, Out, Error)) { return false; }
    return EnterStep(ELDRestStep::Return, AtMs, Out, Error);
}
#endif

FLDTimelineView FLDMatchTimeline::MakeView(uint32 Generation, uint64 Revision) const
{
    FLDTimelineView View;
    View.Generation = Generation;
    View.Revision = Revision;
    View.Stage = Stage;
    View.RestIndex = RestIndex;
    View.FieldSegment = FieldSegment;
    View.Step = Step;
    View.StepStartedAtMs = StepStartedAtMs;
    View.StepEndsAtMs = StepEndsAtMs;
    View.FieldBaseMs = FieldBaseMs;
    View.FieldStartedAtMs = FieldStartedAtMs;
    View.FieldEndT = bOpenEnded || Stage == ELDMatchStage::FinalField ? -1 : Parameters.SegmentEndT(FieldSegment);
    View.bCountdownPaused = bCountdownPaused;
    View.CountdownPausedAtMs = CountdownPausedAtMs;
    View.Segments = Parameters.Segments;
    return View;
}

int64 LDMatchTimeline::FieldNowFromView(const FLDTimelineView& View, int64 ServerNowMs)
{
    if (View.bCountdownPaused) { ServerNowMs = FMath::Min(ServerNowMs, View.CountdownPausedAtMs); }
    const bool bRuns = View.Stage == ELDMatchStage::Field || View.Stage == ELDMatchStage::FinalField;
    if (!bRuns || ServerNowMs <= View.FieldStartedAtMs) { return View.FieldBaseMs; }
    const int64 T = View.FieldBaseMs + (ServerNowMs - View.FieldStartedAtMs);
    return View.Stage == ELDMatchStage::Field && View.FieldEndT >= 0 ? FMath::Min(T, View.FieldEndT) : T;
}

const TCHAR* LDMatchTimeline::StepName(ELDRestStep Step)
{
    switch (Step)
    {
    case ELDRestStep::Build: return TEXT("build");
    case ELDRestStep::Return: return TEXT("return");
    default: return TEXT("none");
    }
}

const TCHAR* LDMatchTimeline::StageName(ELDMatchStage Stage)
{
    switch (Stage)
    {
    case ELDMatchStage::Rest: return TEXT("rest");
    case ELDMatchStage::Field: return TEXT("field");
    case ELDMatchStage::FinalField: return TEXT("final_field");
    default: return TEXT("none");
    }
}
