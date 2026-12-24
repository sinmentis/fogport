#pragma once

#include "CoreMinimal.h"

struct FLDBuildProjectionInput;
struct FLDProjectedAttributes;
class FLDDemoContentSnapshot;

// 淫人王: every seat starts equal (固定 8 级、均衡加点). A roster opponent already holds its family's core card when the round
// is paired, so the seats are compared as they would stand without any card.
namespace LDBrawlStart
{
    // Every projected attribute of a build, exact: two builds with the same text have the same attributes.
    LOCKDOWN_API FString Describe(const FLDProjectedAttributes& Values);
    // The level, the allocated points and Describe of Build with its cards (and what they grew) taken off. False with Error
    // when the build does not project.
    LOCKDOWN_API bool BareStats(const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content, FString& Out, FString& Error);
    // Whether a body of these numbers stands on Build as it is, its cards counted. False with Error naming what differs.
    LOCKDOWN_API bool StandsOn(int64 BodyMaxHPP2, double BodyRangeCm, const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content,
        FString& Error);
}
