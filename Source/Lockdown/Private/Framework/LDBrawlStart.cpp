#include "Framework/LDBrawlStart.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDCombatTypes.h"

FString LDBrawlStart::Describe(const FLDProjectedAttributes& Values)
{
    const auto Exact = [](const FLDDemoRational& Value) { return FString::Printf(TEXT("%lld/%lld"), Value.Numerator, Value.Denominator); };
    return FString::Printf(TEXT("max_hp_p2=%lld ad_p2=%lld ap_p2=%lld resist_p2=%lld attack_speed=%s move_cm_s=%s range_cm=%s hp_regen=%s ")
        TEXT("momentum_regen=%s crit_bp=%lld haste_p2=%lld"), Values.MaxHPP2, Values.ADP2, Values.APP2, Values.ResistP2, *Exact(Values.AttackSpeed),
        *Exact(Values.MoveSpeedCmPerSec), *Exact(Values.AttackRangeCm), *Exact(Values.HPRegenPerSec), *Exact(Values.MomentumRegenPerSec),
        Values.CritChanceBp, Values.CooldownHasteP2);
}

bool LDBrawlStart::BareStats(const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content, FString& Out, FString& Error)
{
    FLDBuildProjectionInput Bare = Build;
    Bare.Cards.Reset();
    Bare.CardGrowth.Reset();
    Bare.DailyGrowBp = 0;
    const FLDAttributeProjectionResult Projected = LDCombatSourceRules::ProjectBuildInput(Bare, Content);
    if (!Projected.IsSuccess())
    {
        Error = Projected.Error.Field + TEXT(": ") + Projected.Error.Message;
        return false;
    }
    FString Points;
    for (const FLDStatPointsValue& Stat : Bare.StatPoints)
    {
        Points += FString::Printf(TEXT("%s%s:%d"), Points.IsEmpty() ? TEXT("") : TEXT("/"), *Stat.StatId, Stat.Points);
    }
    Out = FString::Printf(TEXT("level=%u points=%s %s"), uint32(Bare.Level), *Points, *Describe(Projected.Value->Final));
    Error.Reset();
    return true;
}

bool LDBrawlStart::StandsOn(int64 BodyMaxHPP2, double BodyRangeCm, const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content,
    FString& Error)
{
    const FLDAttributeProjectionResult Projected = LDCombatSourceRules::ProjectBuildInput(Build, Content);
    if (!Projected.IsSuccess())
    {
        Error = Projected.Error.Field + TEXT(": ") + Projected.Error.Message;
        return false;
    }
    const FLDProjectedAttributes& Own = Projected.Value->Final;
    if (BodyMaxHPP2 != Own.MaxHPP2 || !FMath::IsNearlyEqual(BodyRangeCm, Own.AttackRangeCm.ToDouble(), .01))
    {
        Error = FString::Printf(TEXT("the body has max_hp_p2=%lld range_cm=%.2f, its build max_hp_p2=%lld range_cm=%.2f"), BodyMaxHPP2, BodyRangeCm,
            Own.MaxHPP2, Own.AttackRangeCm.ToDouble());
        return false;
    }
    Error.Reset();
    return true;
}
