#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

struct FLDCombatActiveTerms;

// 淫人王 plan v2 §战斗 (step 2): the pure rules of the brawl's combat changes (FLDBrawlCombat, each behind its DUEL.* switch).
// The combat director, the release compile, the HUD preview and the opponents call these; with every switch off (the classic
// and practice catalogs) none of them is reached, so the classic match runs exactly as before.
namespace LDCombatDuel
{
    // The switches of a catalog's definitions (all off outside a brawl).
    inline const FLDBrawlCombat& Of(const FLDDemoContentDefinitions* Definitions)
    {
        static const FLDBrawlCombat Off;
        return Definitions ? Definitions->Combat : Off;
    }

    // The time a push of Cm the brawl adds of its own takes (its innate E push, the third punch): 1,500 cm/s, the speed of
    // the authored heavy pushes (震地重击 300 cm in 0.2 s).
    LOCKDOWN_API int64 PushMs(double Cm);

    // The release shape changes of a learned release (CompileRelease, after the 势大力沉 terms): a directional flight leaves
    // at DUEL.ProjectileSpeed (its cards keep their share of its blank's speed), a ground impact lands at least
    // DUEL.GroundDelaySec after its release, a lock-on winds up at least DUEL.LockWindupSec and deals DUEL.LockDamage of its
    // direct damage.
    LOCKDOWN_API void ShapeRelease(const FLDBrawlCombat& Combat, FLDCombatActiveTerms& Terms);

    // The push another contender's hit makes on a body with HpP2 of MaxHpP2 (after this hit's damage): Cm capped at
    // DUEL.PushCardCap x BaseCm (BaseCm <= 0: no cap), then x (DUEL.PushFloor + DUEL.PushPerLost x missing share).
    LOCKDOWN_API double PushCm(const FLDBrawlCombat& Combat, double Cm, double BaseCm, int64 HpP2, int64 MaxHpP2);

    // The recovery a release that struck nobody leaves its caster (0: none): slot 0, 1 (Q, W) DUEL.WhiffQWSec, slot 2 (E)
    // DUEL.WhiffESec.
    LOCKDOWN_API int64 WhiffMs(const FLDBrawlCombat& Combat, int32 Slot);

    // How long that recovery lasts from the release: WhiffMs for a Q or W and for a laid E (Lays), PassMs (when the release
    // reaches the rival) more for a striking E.
    LOCKDOWN_API int64 RecoverMs(const FLDBrawlCombat& Combat, int32 Slot, int64 PassMs, bool bLaid);

    // When a release at a rival GapCm away reaches him: a flight at SpeedCm at most over its whole RangeCm (FlightMarginCm past
    // him), a landing after its delay, a leap or a dash after its travel; 0 for anything that strikes at its release.
    inline constexpr double FlightMarginCm=100.;
    LOCKDOWN_API int64 PassMs(double GapCm, double RangeCm, double SpeedCm);

    // A release that only lays something down (a zone, a trap, a wall) and strikes nobody itself: hitting nobody at once is
    // what it is for, so it is no whiff.
    LOCKDOWN_API bool Lays(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Values);

    // The brawl's parry key (not rebindable, so the classic key list stays as it is): F, when no action is bound to it.
    inline const TCHAR* ParryKeyName() { return TEXT("F"); }
}
