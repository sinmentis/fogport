#pragma once

#include "CoreMinimal.h"
#include "LDMatchTimeline.generated.h"

struct FLDDemoContentParameters;

// Outer match flow (APP_SPEC §2.1): an opening rest R0, then three timed field segments of their own lengths each followed
// by a rest R1..R3, then the final field. Every rest is a build window followed by the return countdown; rests hold no PK.
// One monotonic authority clock drives everything; the field progress T is a derived accumulator that only advances while
// a field segment runs (it is not a second world tick). Rests pause T.
UENUM()
enum class ELDMatchStage : uint8 { None = 0, Rest = 1, Field = 2, FinalField = 3 };

// The sub-steps of one rest: Build, then Return. 2-7 (the retired PK steps) are reserved.
UENUM()
enum class ELDRestStep : uint8 { None = 0, Build = 1, Return = 8 };

UENUM()
enum class ELDRestReadyResult : uint8 { None = 0, Accepted = 1, NotContender = 2, StaleMatch = 3, StaleWindow = 4, NotOpen = 5, Withdrawn = 6 };

// Public, replicated read model of the timeline. Times are authority ms; T values are field ms.
USTRUCT()
struct LOCKDOWN_API FLDTimelineView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 Revision = 0;
    UPROPERTY() ELDMatchStage Stage = ELDMatchStage::None;
    // Rest: 0 = R0 (opening) .. 3 = R3. Field: the rest that preceded it.
    UPROPERTY() uint8 RestIndex = 0;
    // Field: 0..2 for the three timed segments, 3 for the final field. Rest: the segment that follows it.
    UPROPERTY() uint8 FieldSegment = 0;
    UPROPERTY() ELDRestStep Step = ELDRestStep::None;
    UPROPERTY() int64 StepStartedAtMs = 0;
    // Rest steps: the scheduled end. Field: the authority ms at which T reaches FieldEndT; final
    // field: MAX_int64.
    UPROPERTY() int64 StepEndsAtMs = 0;
    // T at FieldStartedAtMs while a field runs; the frozen T otherwise.
    UPROPERTY() int64 FieldBaseMs = 0;
    UPROPERTY() int64 FieldStartedAtMs = 0;
    // T at which the current/next timed segment ends; -1 for the final field.
    UPROPERTY() int64 FieldEndT = 0;
    UPROPERTY() bool bCountdownPaused = false;
    UPROPERTY() int64 CountdownPausedAtMs = 0;
    // Sorted ids of the humans that pressed ready in this build step; filled by GameMode, not the reducer.
    UPROPERTY() TArray<FGuid> ReadyContenders;
    // The timed field segments of this match (FLDTimelineParameters::Segments): 3 in the classic match, BRAWL.Rounds - 1 in
    // 淫人王. FieldSegment >= Segments is the final field; RestIndex == Segments the last rest.
    UPROPERTY() uint8 Segments = 3;
};

struct LOCKDOWN_API FLDTimelineParameters
{
    // Number of timed field segments of the classic match, each followed by a rest. The approved classic flow has exactly
    // three; it is a rule of the outer structure, not a tunable. Every system keyed on the classic segments (camps, pacing,
    // markers, the three acts) reads this constant; the reducer itself reads Segments.
    static constexpr uint8 TimedSegments = 3;
    // 淫人王 runs up to six timed rounds before its deciding round (BRAWL.Rounds - 1).
    static constexpr uint8 MaxTimedSegments = 6;
    // The timed segments of this match: TimedSegments, or BRAWL.Rounds - 1 in 淫人王 (FromBrawl).
    uint8 Segments = TimedSegments;
    // MATCH.FieldSegmentSec (or BRAWL.RoundSec + OvertimeSec), one length per timed segment; the first Segments are used.
    int64 FieldSegmentMs[MaxTimedSegments] = {};
    int64 OpeningBuildMs = 0;
    int64 BuildMs = 0;
    int64 ReturnMs = 0;

    // The field progress T at which timed segment Segment ends (cumulative); 0 outside the timed field.
    int64 SegmentEndT(uint8 Segment) const;

    static bool FromContent(const FLDDemoContentParameters& Content, FLDTimelineParameters& Out, FString& Error);
    // 淫人王: BRAWL.Rounds - 1 timed rounds of RoundSec + OvertimeSec, every rest a PickSec pick window and an EntrySec entry.
    static bool FromBrawl(const FLDDemoContentParameters& Content, FLDTimelineParameters& Out, FString& Error);
    bool Validate(FString& Error) const;
};

// One transition the authority must act on, in order. AtMs is the exact boundary instant.
enum class ELDTimelineEventKind : uint8 { EnterRest, EnterStep, LockBuild, EnterField };

struct FLDTimelineEvent
{
    ELDTimelineEventKind Kind = ELDTimelineEventKind::EnterStep;
    uint8 RestIndex = 0;
    uint8 FieldSegment = 0;
    ELDRestStep Step = ELDRestStep::None;
    int64 AtMs = 0;
    // EnterRest/EnterField: the T the rest pauses at / the segment starts at.
    int64 Value = 0;
};

// Pure, deterministic timeline reducer owned by ALDGameMode. It never reads the world clock: every call passes the
// authority instant, and every transition happens exactly at its scheduled boundary.
class LOCKDOWN_API FLDMatchTimeline
{
public:
    bool Begin(const FLDTimelineParameters& InParameters, int64 StartMs, FString& Error, bool bOpenEndedField = false);
    void Reset() { *this = FLDMatchTimeline(); }
    bool IsActive() const { return Stage != ELDMatchStage::None; }
    bool IsCountdownPaused() const { return bCountdownPaused; }
    int64 CountdownNowMs(int64 AtMs) const { return bCountdownPaused ? FMath::Min(AtMs, CountdownPausedAtMs) : AtMs; }

    ELDMatchStage GetStage() const { return Stage; }
    ELDRestStep GetStep() const { return Step; }
    uint8 GetRestIndex() const { return RestIndex; }
    uint8 GetFieldSegment() const { return FieldSegment; }
    bool IsRest() const { return Stage == ELDMatchStage::Rest; }
    bool IsFieldRunning() const { return Stage == ELDMatchStage::Field || Stage == ELDMatchStage::FinalField; }
    // The rest step in which the rest rebuilds (respec, replace, forget) and the shop is open.
    bool IsRestBuildOpen() const { return Stage == ELDMatchStage::Rest && Step == ELDRestStep::Build; }
    int64 GetStepEndsAtMs() const { return StepEndsAtMs; }

    // Field progress T at an authority instant (frozen outside the field; 0 before the first field).
    int64 FieldMsAt(int64 AtMs) const;
    // The authority ms at which T reaches FieldAtMs inside the running segment; MAX_int64 when no field runs, it is not
    // in the future, or it falls after this segment's end.
    int64 FieldDueAuthorityMs(int64 AtMs, int64 FieldAtMs) const;
    // The next exact boundary the driver must stop at; MAX_int64 in the final field.
    int64 NextDueMs() const;
    // Applies every transition due at or before AtMs. Without bAllowLock a due build lock stops the chain (the caller locks
    // later in the same boundary). bBodiesReady says whether every body of a due field entry (Return -> field) stands
    // prepared: without it the entry holds, the step stays due and the chain stops; once ready, a held entry happens at the
    // AtMs it became ready, not at its old scheduled instant.
    bool Advance(int64 AtMs, bool bAllowLock, bool bBodiesReady, TArray<FLDTimelineEvent>& Out, FString& Error);
    // Whether the build step's lock is due at or before AtMs.
    bool IsBuildLockDue(int64 AtMs) const { return !bCountdownPaused && Stage == ELDMatchStage::Rest && Step == ELDRestStep::Build && StepEndsAtMs <= AtMs; }
    // Whether the field entry after Return is due at or before AtMs.
    bool IsEntryDue(int64 AtMs) const
    { return !bCountdownPaused && Stage == ELDMatchStage::Rest && Step == ELDRestStep::Return && StepEndsAtMs <= AtMs; }
    // Whether a due entry is currently held for its bodies.
    bool IsEntryHeld() const { return bEntryHeld; }
    // All humans are ready: the build step ends at AtMs; never later than scheduled.
    bool FinishBuildEarly(int64 AtMs, bool& bChanged, FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
    // DEV only: queue the real final rest return from a timed field, with T at the last segment end.
    bool DevSkipToFinalRest(int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error);
    // Opening preparation only: preserve a real build lock and return, with entry due at the next world boundary.
    bool DevFinishPreparation(int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error);
    bool DevSetCountdownPaused(bool bPaused, int64 AtMs, FString& Error);
    // The phase clock jumps SkipMs ahead: the same three anchors a resume moves forward move back, so the running
    // step or field segment is SkipMs older and its end is SkipMs nearer. The caller keeps the skip short of the end.
    bool DevAdvanceCountdown(int64 SkipMs, FString& Error);
#endif

    FLDTimelineView MakeView(uint32 Generation, uint64 Revision) const;
    const FLDTimelineParameters& GetParameters() const { return Parameters; }

private:
    bool EnterRest(uint8 Index, int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error);
    bool EnterStep(ELDRestStep NewStep, int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error);
    bool EnterField(int64 AtMs, TArray<FLDTimelineEvent>& Out, FString& Error);
    int64 StepDuration(ELDRestStep InStep) const;

    FLDTimelineParameters Parameters;
    ELDMatchStage Stage = ELDMatchStage::None;
    ELDRestStep Step = ELDRestStep::None;
    uint8 RestIndex = 0;
    uint8 FieldSegment = 0;
    int64 StepStartedAtMs = 0;
    int64 StepEndsAtMs = 0;
    int64 FieldBaseMs = 0;
    int64 FieldStartedAtMs = 0;
    bool bEntryHeld = false;
    bool bOpenEnded = false;
    bool bCountdownPaused = false;
    int64 CountdownPausedAtMs = 0;
};

namespace LDMatchTimeline
{
    LOCKDOWN_API const TCHAR* StepName(ELDRestStep Step);
    LOCKDOWN_API const TCHAR* StageName(ELDMatchStage Stage);
    // Field progress T a client derives from the public timeline at ServerNowMs (the authority's own rule).
    LOCKDOWN_API int64 FieldNowFromView(const FLDTimelineView& View, int64 ServerNowMs);
    // The open rest step (build) of a public timeline.
    inline bool IsRestBuildOpen(const FLDTimelineView& View) { return View.Stage == ELDMatchStage::Rest && View.Step == ELDRestStep::Build; }
}
