#include "Development/LDDemoContentJson.h"
#include "Development/LDDemoContentMath.h"
#include "Development/LDDemoCardText.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDEffectOps.h"
#include "Combat/LDMilestones.h"
#include "Region/LDMapGeometry.h"
#include "Vision/LDViewTypes.h"
#include "Framework/LDShowdownSettings.h"
#include "Framework/LDPacingTypes.h"
#include "Development/LDCampGrowth.h"
#include "Framework/LDMatchTimeline.h"
#include "../World/LDDemoWorldContract.h"
#include "Algo/Find.h"

namespace LDDemoContent
{
namespace
{
struct FNativeId
{
    const TCHAR* Category;
    const TCHAR* Id;
    uint16 Number;
};

#define DEMO_ID(Category, Name, Enum, Value) {TEXT(Category), TEXT(Name), uint16(Enum::Value)}
const FNativeId NativeIds[] =
{
    DEMO_ID("character", "character_demo", ELDDemoCharacterId, CharacterDemo),
    DEMO_ID("abilities", "craft_q_ground", ELDDemoAbilityId, CraftQGround),
    DEMO_ID("abilities", "craft_q_directional", ELDDemoAbilityId, CraftQDirectional),
    DEMO_ID("abilities", "craft_q_targeted", ELDDemoAbilityId, CraftQTargeted),
    DEMO_ID("abilities", "craft_q_self", ELDDemoAbilityId, CraftQSelf),
    DEMO_ID("abilities", "craft_w_ground", ELDDemoAbilityId, CraftWGround),
    DEMO_ID("abilities", "craft_w_directional", ELDDemoAbilityId, CraftWDirectional),
    DEMO_ID("abilities", "craft_w_targeted", ELDDemoAbilityId, CraftWTargeted),
    DEMO_ID("abilities", "craft_w_self", ELDDemoAbilityId, CraftWSelf),
    DEMO_ID("abilities", "craft_e_ground", ELDDemoAbilityId, CraftEGround),
    DEMO_ID("abilities", "craft_e_directional", ELDDemoAbilityId, CraftEDirectional),
    DEMO_ID("abilities", "craft_e_targeted", ELDDemoAbilityId, CraftETargeted),
    DEMO_ID("abilities", "craft_e_self", ELDDemoAbilityId, CraftESelf),
    DEMO_ID("stats", "stat_physique", ELDDemoStatId, StatPhysique),
    DEMO_ID("stats", "stat_thick_skin", ELDDemoStatId, StatThickSkin),
    DEMO_ID("stats", "stat_strength", ELDDemoStatId, StatStrength),
    DEMO_ID("stats", "stat_brains", ELDDemoStatId, StatBrains),
    DEMO_ID("stats", "stat_agility", ELDDemoStatId, StatAgility),
    DEMO_ID("cards", "card_third_breath", ELDDemoCardId, CardThirdBreath),
    DEMO_ID("cards", "card_third_shove", ELDDemoCardId, CardThirdShove),
    DEMO_ID("cards", "card_long_arm", ELDDemoCardId, CardLongArm),
    DEMO_ID("cards", "card_wide_swing", ELDDemoCardId, CardWideSwing),
    DEMO_ID("cards", "card_muscle_memory", ELDDemoCardId, CardMuscleMemory),
    DEMO_ID("cards", "card_next_up", ELDDemoCardId, CardNextUp),
    DEMO_ID("cards", "card_encore", ELDDemoCardId, CardEncore),
    DEMO_ID("cards", "card_crowd_hit", ELDDemoCardId, CardCrowdHit),
    DEMO_ID("cards", "card_long_reach", ELDDemoCardId, CardLongReach),
    DEMO_ID("cards", "card_held_breath", ELDDemoCardId, CardHeldBreath),
    DEMO_ID("cards", "card_practice", ELDDemoCardId, CardPractice),
    DEMO_ID("cards", "card_bump_reset", ELDDemoCardId, CardBumpReset),
    DEMO_ID("cards", "card_double_dash", ELDDemoCardId, CardDoubleDash),
    DEMO_ID("cards", "card_pass_through", ELDDemoCardId, CardPassThrough),
    DEMO_ID("cards", "card_head_down", ELDDemoCardId, CardHeadDown),
    DEMO_ID("cards", "card_ice_trail", ELDDemoCardId, CardIceTrail),
    DEMO_ID("cards", "card_move_turf", ELDDemoCardId, CardMoveTurf),
    DEMO_ID("cards", "card_takedown", ELDDemoCardId, CardTakedown),
    DEMO_ID("cards", "card_hang_on", ELDDemoCardId, CardHangOn),
    DEMO_ID("cards", "card_thick_hide", ELDDemoCardId, CardThickHide),
    DEMO_ID("cards", "card_punch_heal", ELDDemoCardId, CardPunchHeal),
    DEMO_ID("cards", "card_kill_streak", ELDDemoCardId, CardKillStreak),
    DEMO_ID("cards", "card_live_wire", ELDDemoCardId, CardLiveWire),
    DEMO_ID("cards", "card_spellblade_echo", ELDDemoCardId, CardSpellbladeEcho),
    DEMO_ID("cards", "card_heavy_mallet", ELDDemoCardId, CardHeavyMallet),
    DEMO_ID("cards", "card_skate_blade", ELDDemoCardId, CardSkateBlade),
    DEMO_ID("cards", "card_hulking_presence", ELDDemoCardId, CardHulkingPresence),
    DEMO_ID("cards", "card_fuel_the_fire", ELDDemoCardId, CardFuelTheFire),
    DEMO_ID("cards", "build_blaze", ELDDemoCardId, BuildBlaze),
    DEMO_ID("cards", "build_frost", ELDDemoCardId, BuildFrost),
    DEMO_ID("cards", "build_heavy", ELDDemoCardId, BuildHeavy),
    DEMO_ID("cards", "build_soak", ELDDemoCardId, BuildSoak),
    DEMO_ID("cards", "build_snare", ELDDemoCardId, BuildSnare),
    DEMO_ID("cards", "build_spark", ELDDemoCardId, BuildSpark),
    DEMO_ID("cards", "build_gravity", ELDDemoCardId, BuildGravity),
    DEMO_ID("cards", "build_wall", ELDDemoCardId, BuildWall),
    DEMO_ID("cards", "build_guard", ELDDemoCardId, BuildGuard),
    DEMO_ID("cards", "build_mend", ELDDemoCardId, BuildMend),
    DEMO_ID("cards", "build_leech", ELDDemoCardId, BuildLeech),
    DEMO_ID("cards", "build_mine", ELDDemoCardId, BuildMine),
    DEMO_ID("cards", "build_hook", ELDDemoCardId, BuildHook),
    DEMO_ID("cards", "build_drain", ELDDemoCardId, BuildDrain),
    DEMO_ID("cards", "build_blood_pact", ELDDemoCardId, BuildBloodPact),
    DEMO_ID("cards", "build_recoil", ELDDemoCardId, BuildRecoil),
    DEMO_ID("cards", "build_rot", ELDDemoCardId, BuildRot),
    DEMO_ID("cards", "build_gouge", ELDDemoCardId, BuildGouge),
    DEMO_ID("cards", "build_breach", ELDDemoCardId, BuildBreach),
    DEMO_ID("cards", "build_tonnage", ELDDemoCardId, BuildTonnage),
    DEMO_ID("cards", "build_bulk", ELDDemoCardId, BuildBulk),
    DEMO_ID("cards", "build_iron_head", ELDDemoCardId, BuildIronHead),
    DEMO_ID("cards", "build_run_hit", ELDDemoCardId, BuildRunHit),
    DEMO_ID("cards", "build_hot_hand", ELDDemoCardId, BuildHotHand),
    DEMO_ID("cards", "build_quick_brain", ELDDemoCardId, BuildQuickBrain),
    DEMO_ID("cards", "build_rapid_fire", ELDDemoCardId, BuildRapidFire),
    DEMO_ID("cards", "build_swap", ELDDemoCardId, BuildSwap),
    DEMO_ID("cards", "build_skewer", ELDDemoCardId, BuildSkewer),
    DEMO_ID("cards", "build_contagion", ELDDemoCardId, BuildContagion),
    DEMO_ID("cards", "build_bolt", ELDDemoCardId, BuildBolt),
    DEMO_ID("cards", "build_shake", ELDDemoCardId, BuildShake),
    DEMO_ID("cards", "build_pump", ELDDemoCardId, BuildPump),
    DEMO_ID("cards", "build_refresh", ELDDemoCardId, BuildRefresh),
    DEMO_ID("cards", "build_long_soak", ELDDemoCardId, BuildLongSoak),
    DEMO_ID("cards", "build_louder_blast", ELDDemoCardId, BuildLouderBlast),
    DEMO_ID("cards", "build_reaction_refund", ELDDemoCardId, BuildReactionRefund),
    DEMO_ID("cards", "build_bleed", ELDDemoCardId, BuildBleed),
    DEMO_ID("cards", "build_skid", ELDDemoCardId, BuildSkid),
    DEMO_ID("cards", "build_turf", ELDDemoCardId, BuildTurf),
    DEMO_ID("cards", "build_stance", ELDDemoCardId, BuildStance),
    DEMO_ID("cards", "build_boomerang", ELDDemoCardId, BuildBoomerang),
    DEMO_ID("cards", "build_bulldozer", ELDDemoCardId, BuildBulldozer),
    DEMO_ID("cards", "build_bouncy", ELDDemoCardId, BuildBouncy),
    DEMO_ID("cards", "build_let_fly", ELDDemoCardId, BuildLetFly),
    DEMO_ID("cards", "build_double_stall", ELDDemoCardId, BuildDoubleStall),
    DEMO_ID("cards", "build_hit_back", ELDDemoCardId, BuildHitBack),
    DEMO_ID("cards", "build_all_in", ELDDemoCardId, BuildAllIn),
    DEMO_ID("cards", "card_fist_skill", ELDDemoCardId, CardFistSkill),
    DEMO_ID("cards", "build_ice", ELDDemoCardId, BuildIce),
    DEMO_ID("cards", "build_wave", ELDDemoCardId, BuildWave),
    DEMO_ID("cards", "build_burn_guard", ELDDemoCardId, BuildBurnGuard),
    DEMO_ID("cards", "build_ap_push", ELDDemoCardId, BuildApPush),
    DEMO_ID("cards", "build_tally", ELDDemoCardId, BuildTally),
    DEMO_ID("cards", "build_ball_kick", ELDDemoCardId, BuildBallKick),
    DEMO_ID("cards", "build_bowling", ELDDemoCardId, BuildBowling),
    DEMO_ID("cards", "build_leash", ELDDemoCardId, BuildLeash),
    DEMO_ID("cards", "build_fan_shot", ELDDemoCardId, BuildFanShot),
    DEMO_ID("cards", "build_tape", ELDDemoCardId, BuildTape),
    DEMO_ID("cards", "build_demolish", ELDDemoCardId, BuildDemolish),
    DEMO_ID("cards", "build_escort", ELDDemoCardId, BuildEscort),
    DEMO_ID("cards", "build_leap", ELDDemoCardId, BuildLeap),
    DEMO_ID("cards", "build_vanish", ELDDemoCardId, BuildVanish),
    DEMO_ID("cards", "build_flop", ELDDemoCardId, BuildFlop),
    DEMO_ID("cards", "build_desperado", ELDDemoCardId, BuildDesperado),
    DEMO_ID("cards", "card_pin_amp", ELDDemoCardId, CardPinAmp),
    DEMO_ID("cards", "build_charge", ELDDemoCardId, BuildCharge),
    DEMO_ID("cards", "build_shield_store", ELDDemoCardId, BuildShieldStore),
    DEMO_ID("cards", "build_gift", ELDDemoCardId, BuildGift),
    DEMO_ID("cards", "build_unpack", ELDDemoCardId, BuildUnpack),
    DEMO_ID("cards", "build_share", ELDDemoCardId, BuildShare),
    DEMO_ID("cards", "build_gang", ELDDemoCardId, BuildGang),
    DEMO_ID("cards", "build_tab", ELDDemoCardId, BuildTab),
    DEMO_ID("cards", "build_on_my_way", ELDDemoCardId, BuildOnMyWay),
    DEMO_ID("cards", "build_shield_strike", ELDDemoCardId, BuildShieldStrike),
    DEMO_ID("cards", "card_spiky_hide", ELDDemoCardId, CardSpikyHide),
    DEMO_ID("cards", "card_setup_line", ELDDemoCardId, CardSetupLine),
    DEMO_ID("cards", "card_combo_chain", ELDDemoCardId, CardComboChain),
    DEMO_ID("cards", "card_charge_up", ELDDemoCardId, CardChargeUp),
    DEMO_ID("cards", "card_eagle_stance", ELDDemoCardId, CardEagleStance),
    DEMO_ID("cards", "card_heated_up", ELDDemoCardId, CardHeatedUp),
    DEMO_ID("cards", "card_sticky_fists", ELDDemoCardId, CardStickyFists),
    DEMO_ID("cards", "card_hands_first", ELDDemoCardId, CardHandsFirst),
    DEMO_ID("cards", "build_pass_it_on", ELDDemoCardId, BuildPassItOn),
    DEMO_ID("cards", "build_juggle", ELDDemoCardId, BuildJuggle),
    DEMO_ID("cards", "build_no_loitering", ELDDemoCardId, BuildNoLoitering),
    DEMO_ID("cards", "build_shove_through", ELDDemoCardId, BuildShoveThrough),
    DEMO_ID("cards", "build_blood_money", ELDDemoCardId, BuildBloodMoney),
    DEMO_ID("monsters", "monster_scavenger", ELDDemoMonsterId, MonsterScavenger),
    DEMO_ID("monsters", "monster_guardian", ELDDemoMonsterId, MonsterGuardian),
    DEMO_ID("monsters", "monster_dean", ELDDemoMonsterId, MonsterDean),
    DEMO_ID("monsters", "monster_advisor", ELDDemoMonsterId, MonsterAdvisor),
    DEMO_ID("monsters", "monster_promoter", ELDDemoMonsterId, MonsterPromoter),
    DEMO_ID("monsters", "monster_courier", ELDDemoMonsterId, MonsterCourier),
    DEMO_ID("monsters", "monster_agent", ELDDemoMonsterId, MonsterAgent),
    DEMO_ID("monsters", "monster_guard", ELDDemoMonsterId, MonsterGuard),
    DEMO_ID("monsters", "monster_auditor", ELDDemoMonsterId, MonsterAuditor),
    DEMO_ID("monsters", "monster_client", ELDDemoMonsterId, MonsterClient),
    DEMO_ID("monsters", "monster_director", ELDDemoMonsterId, MonsterDirector),
    DEMO_ID("monsters", "monster_final_client", ELDDemoMonsterId, MonsterFinalClient),
    DEMO_ID("monsters", "monster_property", ELDDemoMonsterId, MonsterProperty),
    DEMO_ID("monsters", "monster_rider", ELDDemoMonsterId, MonsterRider),
    DEMO_ID("monsters", "monster_debt_runner", ELDDemoMonsterId, MonsterDebtRunner),
    DEMO_ID("monsters", "monster_tout", ELDDemoMonsterId, MonsterTout),
    DEMO_ID("monsters", "monster_cook", ELDDemoMonsterId, MonsterCook),
    DEMO_ID("monsters", "monster_dumper", ELDDemoMonsterId, MonsterDumper),
    DEMO_ID("monsters", "monster_fumigator", ELDDemoMonsterId, MonsterFumigator),
#define LD_STATUS_NATIVE_ID(Value, Name) DEMO_ID("statuses", Name, ELDDemoStatusId, Value),
    LD_DEMO_STATUS_LIST(LD_STATUS_NATIVE_ID)
#undef LD_STATUS_NATIVE_ID
};
#undef DEMO_ID

const FNativeId* Native(const TCHAR* Category, const FString& Id)
{
    for (const auto& Entry : NativeIds)
    {
        if (Id == Entry.Id && FCString::Strcmp(Category, Entry.Category) == 0)
        {
            return &Entry;
        }
    }
    return nullptr;
}

template <typename TNumber>
bool NativeIdentity(FFields& Fields, const TCHAR* Category, FString& Id, TNumber& Number)
{
    int64 RawNumber;
    if (!Fields.Identifier(TEXT("id"), Id) || !Fields.Int(TEXT("native_id"), RawNumber, 1, int64(TNumericLimits<TNumber>::Max())))
    {
        return false;
    }
    const FNativeId* Entry = Native(Category, Id);
    if (!Fields.Check.Require(Entry && RawNumber == Entry->Number, Fields.Path, TEXT("unknown, retired or renumbered native ID")))
    {
        return false;
    }
    Number = static_cast<TNumber>(RawNumber);
    return true;
}

bool NativeMap(const FValue& Value, FCheck& Check)
{
    FFields Root(Check, Value, TEXT("native_ids"));
    int64 Version;
    if (!Root.Int(TEXT("schema_version"), Version, 2, 2))
    {
        return false;
    }
    // Inclusive retired identity ranges per section; they must stay exactly these and are never reused (#198 retires the
    // passives 104-113/120-125, cower 119, the attribute cards 15-26, statuses 28-29, effect op 36 and every operation without a consumer;
    // #287 P2 retires the workshop components 1-63 below the build cards; the source-bound final mods 2-24 are retired;
    // modular skill crafting retires the fixed actives 92-136 and the operations only they used).
    struct FRetiredRange { int64 First; int64 Last; };
    static const FRetiredRange RetiredAbilities[] = {{0, 136}};
    static const FRetiredRange RetiredStats[] = {{0, 26}};
    static const FRetiredRange RetiredStatuses[] = {{7, 8}, {11, 11}, {15, 19}, {21, 24}, {28, 29}, {33, 33}};
    static const FRetiredRange RetiredCards[] = {{0, 199}, {201, 202}, {205, 205}, {207, 211}, {213, 218}, {220, 223},
        {226, 227}, {229, 231}, {233, 234}, {236, 243}, {245, 247}, {251, 252}, {255, 256}, {259, 267}, {269, 271}, {273, 274},
        {276, 279}, {281, 290}, {293, 296}, {298, 298}, {300, 302}, {304, 305}, {314, 315}, {322, 322}, {338, 339}, {341, 341},
        {344, 349}, {351, 351}, {356, 356}, {364, 364}, {368, 368}, {370, 370}, {374, 374}, {379, 379}, {382, 382}, {384, 385},
        {392, 392}, {398, 398}, {400, 400}, {404, 404}, {407, 407}, {414, 414}};
    static const FRetiredRange RetiredEffectOps[] = {{3, 6}, {9, 11}, {13, 13}, {15, 20}, {23, 23}, {25, 30}, {32, 36}, {38, 39}, {41, 49}, {51, 51}, {53, 53}, {55, 69}, {72, 76}, {78, 78}, {80, 80}, {82, 89}, {93, 93}, {95, 96}, {100, 100}, {102, 102}, {104, 104}, {120, 145}, {147, 152}, {154, 155}, {159, 163}, {165, 171}, {174, 175}, {178, 183}, {185, 195}, {214, 214}, {225, 225}, {235, 237}, {252, 252}, {254, 254}, {256, 262}, {268, 269}, {274, 275}, {282, 282}, {285, 285}, {292, 292}, {297, 297}, {299, 299}, {302, 302}, {306, 306}, {314, 314}, {316, 317}, {328, 328}, {330, 330}};
    FFields Retired(Check, Root.Take(TEXT("retired_ranges")), TEXT("native_ids.retired_ranges"));
    for (const auto& Pair : {TPair<const TCHAR*, TArrayView<const FRetiredRange>>(TEXT("abilities"), RetiredAbilities),
        {TEXT("stats"), RetiredStats}, {TEXT("cards"), RetiredCards}, {TEXT("statuses"), RetiredStatuses},
        {TEXT("effect_ops"), RetiredEffectOps}})
    {
        const TArray<FValue>* Ranges;
        const int32 Count = Pair.Value.Num();
        if (!Array(Retired.Take(Pair.Key), Ranges, Check, Retired.Path, Count, Count))
        {
            return false;
        }
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const TArray<FValue>* Range;
            int64 First, Last;
            const FRetiredRange& Expected = Pair.Value[Index];
            if (!Array((*Ranges)[Index], Range, Check, Retired.Path, 2, 2)
                || !Integer((*Range)[0], First, Check, Retired.Path, Expected.First, Expected.First)
                || !Integer((*Range)[1], Last, Check, Retired.Path, Expected.Last, Expected.Last))
            {
                return false;
            }
        }
    }
    if (!Retired.Done())
    {
        return false;
    }
    for (const TCHAR* Category : {TEXT("character"), TEXT("abilities"), TEXT("stats"), TEXT("cards"),
        TEXT("monsters"), TEXT("statuses"), TEXT("effect_ops")})
    {
        FFields Group(Check, Root.Take(Category), Root.Path + TEXT(".") + Category);
        for (const auto& Entry : NativeIds)
        {
            if (FCString::Strcmp(Category, Entry.Category) == 0)
            {
                int64 Number;
                if (!Group.Int(Entry.Id, Number, Entry.Number, Entry.Number))
                {
                    return false;
                }
            }
        }
        // The effect ops are the rows of the effect op registry.
        if (FCString::Strcmp(Category, TEXT("effect_ops")) == 0)
        {
            for (const LDEffectOps::FFacts& Facts : LDEffectOps::All())
            {
                int64 Number;
                if (!Group.Int(Facts.Name, Number, int64(Facts.Op), int64(Facts.Op)))
                {
                    return false;
                }
            }
        }
        if (!Group.Done())
        {
            return false;
        }
    }
    return Root.Done();
}

bool P2Bounds(FFields& Fields, const TCHAR* Stat, const TCHAR* Unit, FLDDemoP2Bounds& Out, bool bHasPerLevel = true)
{
    const FString Prefix = FString(TEXT("STAT.")) + Stat;
    Out.PerLevelP2 = 0;
    return Fields.Fixed(*(Prefix + TEXT(".Base")), Unit, TEXT("p2"), Out.BaseP2)
        && (!bHasPerLevel || Fields.Fixed(*(Prefix + TEXT(".PerLevel")), Unit, TEXT("p2"), Out.PerLevelP2))
        && Fields.Fixed(*(Prefix + TEXT(".Min")), Unit, TEXT("p2"), Out.MinP2)
        && Fields.Fixed(*(Prefix + TEXT(".Max")), Unit, TEXT("p2"), Out.MaxP2);
}

bool RateBounds(FFields& Fields, const TCHAR* Stat, const TCHAR* Unit, FLDDemoRateBounds& Out)
{
    const FString Prefix = FString(TEXT("STAT.")) + Stat;
    return Fields.Fraction(*(Prefix + TEXT(".Base")), Unit, Out.Base)
        && Fields.Fraction(*(Prefix + TEXT(".PerLevel")), Unit, Out.PerLevel)
        && Fields.Fraction(*(Prefix + TEXT(".Min")), Unit, Out.Min)
        && Fields.Fraction(*(Prefix + TEXT(".Max")), Unit, Out.Max);
}

// A fixed-length array of ratios ({"unit": "ratio", "bp": n}), each at least Min.
bool RatioArray(FFields& F, const TCHAR* Key, int32 Count, int64 Min, TArray<int64>& Out, FCheck& Check)
{
    const TArray<FValue>* Rows = nullptr;
    const FString Path = F.Path + TEXT(".") + Key;
    if (!Array(F.Take(Key), Rows, Check, Path, Count, Count))
    {
        return false;
    }
    Out.Reset();
    for (int32 Index = 0; Index < Rows->Num(); ++Index)
    {
        FFields Row(Check, (*Rows)[Index], FString::Printf(TEXT("%s[%d]"), *Path, Index));
        int64 Bp = 0;
        if (!Row.Literal(TEXT("unit"), TEXT("ratio")) || !Row.Int(TEXT("bp"), Bp, Min) || !Row.Done())
        {
            return false;
        }
        Out.Add(Bp);
    }
    return true;
}

// The auto-empower experiment (EMPOWER.*, docs/systems/COMBAT_AND_GROWTH.md "自动强化实验"): its price fits under its threshold
// and both fit the bar.
bool EmpowerParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoEmpowerParameters& E = P.Empower;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    const FFixedField Fixed[] =
    {
        {TEXT("EMPOWER.Threshold"), TEXT("momentum"), TEXT("p2"), &E.ThresholdP2, 1, MAX_int64},
        {TEXT("EMPOWER.Cost"), TEXT("momentum"), TEXT("p2"), &E.CostP2, 1, MAX_int64},
        {TEXT("EMPOWER.DerivedReaction"), TEXT("momentum"), TEXT("p2"), &E.DerivedReactionP2, 0, MAX_int64},
        {TEXT("EMPOWER.DamagedPerPercent"), TEXT("momentum"), TEXT("p2"), &E.DamagedPerPercentP2, 0, MAX_int64},
        {TEXT("EMPOWER.StrikeExtraWindupSec"), TEXT("ms"), TEXT("ms"), &E.StrikeWindupMs, 0, MAX_int64},
        {TEXT("EMPOWER.FistConeRatio"), TEXT("ratio"), TEXT("bp"), &E.FistConeRatioBp, 0, 10000},
        {TEXT("EMPOWER.QuakeSlow"), TEXT("ratio"), TEXT("bp"), &E.QuakeSlowBp, 0, 9999},
        {TEXT("EMPOWER.QuakeSlowSec"), TEXT("ms"), TEXT("ms"), &E.QuakeSlowMs, 1, MAX_int64},
        {TEXT("EMPOWER.ShapeScale"), TEXT("ratio"), TEXT("bp"), &E.ShapeScaleBp, 10000, MAX_int64},
        {TEXT("EMPOWER.GuardBurstRatio"), TEXT("ratio"), TEXT("bp"), &E.GuardBurstRatioBp, 0, MAX_int64},
        {TEXT("EMPOWER.WardFuseSec"), TEXT("ms"), TEXT("ms"), &E.WardFuseMs, 1, MAX_int64},
        {TEXT("EMPOWER.GroundSec"), TEXT("ms"), TEXT("ms"), &E.GroundLifeMs, 1, MAX_int64},
        {TEXT("EMPOWER.WallStunSec"), TEXT("ms"), TEXT("ms"), &E.WallStunMs, 1, MAX_int64},
        {TEXT("EMPOWER.ConeAngleScale"), TEXT("ratio"), TEXT("bp"), &E.ConeAngleScaleBp, 10000, MAX_int64},
        {TEXT("EMPOWER.ElementWaterSlow"), TEXT("ratio"), TEXT("bp"), &E.WaterSlowBp, 1, 9999},
        {TEXT("EMPOWER.ElementWaterSlowSec"), TEXT("ms"), TEXT("ms"), &E.WaterSlowMs, 1, MAX_int64},
        {TEXT("EMPOWER.ElementShockReactionRatio"), TEXT("ratio"), TEXT("bp"), &E.ShockReactionBp, 0, MAX_int64},
        {TEXT("EMPOWER.ElementRotDurationScale"), TEXT("ratio"), TEXT("bp"), &E.RotDurationBp, 10000, MAX_int64},
        {TEXT("EMPOWER.ElementChillRootSec"), TEXT("ms"), TEXT("ms"), &E.ChillRootMs, 1, MAX_int64},
    };
    for (const auto& Field : Fixed)
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    int64 Enabled = 0, SkillHitTargets = 0, DashContactCap = 0, ExtraCount = 0;
    if (!F.Int(TEXT("EMPOWER.Enabled"), Enabled, 0, 1)
        || !F.Int(TEXT("EMPOWER.SkillHitTargets"), SkillHitTargets, 1, MAX_int32)
        || !F.Int(TEXT("EMPOWER.DashContactCap"), DashContactCap, 1, MAX_int32)
        || !F.Int(TEXT("EMPOWER.ExtraCount"), ExtraCount, 0, MAX_int32)
        || !F.Int(TEXT("EMPOWER.ElementFireBurnStacks"), E.FireBurnStacks, 1)
        || !F.Fraction(TEXT("EMPOWER.CombatPerSec"), TEXT("momentum/s"), E.CombatPerSec, true)
        || !F.Fraction(TEXT("EMPOWER.FistConeLengthCm"), TEXT("cm"), E.FistConeLengthCm, true)
        || !F.Fraction(TEXT("EMPOWER.FistConeAngleDeg"), TEXT("degrees"), E.FistConeAngleDegrees, true)
        || !F.Fraction(TEXT("EMPOWER.FistPushCm"), TEXT("cm"), E.FistPushCm, true)
        || !F.Fraction(TEXT("EMPOWER.QuakeRadiusCm"), TEXT("cm"), E.QuakeRadiusCm, true)
        || !F.Fraction(TEXT("EMPOWER.GuardBurstRadiusCm"), TEXT("cm"), E.GuardBurstRadiusCm, true))
    {
        return false;
    }
    E.bEnabled = Enabled != 0;
    E.SkillHitTargets = int32(SkillHitTargets);
    E.DashContactCap = int32(DashContactCap);
    E.ExtraCount = int32(ExtraCount);
    return Check.Require(E.CostP2 <= E.ThresholdP2 && E.ThresholdP2 <= P.Momentum.MaxP2, F.Path,
        TEXT("the empower cost fits under its threshold and the threshold fits the bar"));
}

// Momentum, combo and skill rank parameters (CONTENT_AND_BALANCE §3.3-§3.6).
bool CoreParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoMomentumParameters& M = P.Momentum;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    const FFixedField Fixed[] =
    {
        {TEXT("MOMENTUM.Max"), TEXT("momentum"), TEXT("p2"), &M.MaxP2, 1, MAX_int64},
        {TEXT("MOMENTUM.Start"), TEXT("momentum"), TEXT("p2"), &M.StartP2, 1, MAX_int64},
        {TEXT("MOMENTUM.BasicPerRefInterval"), TEXT("momentum"), TEXT("p2"), &M.BasicPerRefP2, 1, MAX_int64},
        {TEXT("MOMENTUM.BasicRefIntervalSec"), TEXT("ms"), TEXT("ms"), &M.BasicRefIntervalMs, 1, MAX_int64},
        {TEXT("MOMENTUM.SkillHit"), TEXT("momentum"), TEXT("p2"), &M.SkillHitP2, 1, MAX_int64},
        {TEXT("MOMENTUM.Reaction"), TEXT("momentum"), TEXT("p2"), &M.ReactionP2, 1, MAX_int64},
        {TEXT("MOMENTUM.IdleDelaySec"), TEXT("ms"), TEXT("ms"), &M.IdleDelayMs, 1, MAX_int64},
        {TEXT("COMBO.ResetSec"), TEXT("ms"), TEXT("ms"), &P.Combo.ResetMs, 1, MAX_int64},
        {TEXT("SKILL.CooldownFloorSec"), TEXT("ms"), TEXT("ms"), &P.SkillRanks.CooldownFloorMs, 1, MAX_int64},
        {TEXT("AIRDROP.Momentum"), TEXT("momentum"), TEXT("p2"), &P.AirdropMomentumP2, 1, MAX_int64},
        {TEXT("AI.DodgeChance"), TEXT("ratio"), TEXT("bp"), &P.AI.DodgeChanceBp, 0, 10000},
        {TEXT("AI.EnemyGroundPathCost"), TEXT("ratio"), TEXT("bp"), &P.AI.EnemyGroundPathCostBp, 10000, 100000},
        {TEXT("AI.BreakoutChance"), TEXT("ratio"), TEXT("bp"), &P.AI.BreakoutChanceBp, 0, 10000},
        {TEXT("AI.XPBonus"), TEXT("ratio"), TEXT("bp"), &P.AI.XPBonusBp, 0, 10000},
        {TEXT("AI.CardSkipChance"), TEXT("ratio"), TEXT("bp"), &P.AI.CardSkipChanceBp, 0, 10000},
        {TEXT("AI.ObjectiveEntryHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.ObjectiveEntryHPBp, 0, 10000},
        {TEXT("AI.OrbDetourMissingRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.OrbDetourMissingBp, 0, 10000},
        {TEXT("DAMAGE.FactorTechCap"), TEXT("ratio"), TEXT("bp"), &P.DamageFactorTechCapBp, 10001, MAX_int64},
    };
    for (const auto& Field : Fixed)
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max))
        {
            return false;
        }
    }
    if (!F.Fraction(TEXT("MOMENTUM.CombatPerSec"), TEXT("momentum/s"), M.CombatPerSec, true)
        || !F.Fraction(TEXT("MOMENTUM.IdleReturnPerSec"), TEXT("momentum/s"), M.IdleReturnPerSec, true)
        || !F.Fraction(TEXT("AI.ObjectiveReachCm"), TEXT("cm"), P.AI.ObjectiveReachCm, true)
        || !RatioArray(F, TEXT("COMBO.StepRatios"), 3, 1, P.Combo.StepRatiosBp, Check))
    {
        return false;
    }
    return EmpowerParameters(F, P, Check)
        && Check.Require(M.StartP2 <= M.MaxP2, F.Path, TEXT("the momentum start must fit the bar"));
}

// Issue #287 spec §3.10 and §8 element, reaction and ground-state terms (COMBAT.* beyond #198, GROUND.*).
bool ElementParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoElementParameters& E = P.Elements;
    FLDDemoGroundParameters& G = P.Ground;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    const FFixedField Fixed[] =
    {
        {TEXT("COMBAT.ShockSec"), TEXT("ms"), TEXT("ms"), &E.ShockMs, 1, MAX_int64},
        {TEXT("COMBAT.ShockRatio"), TEXT("ratio"), TEXT("bp"), &E.ShockRatioBp, 1, MAX_int64},
        {TEXT("COMBAT.ChillSec"), TEXT("ms"), TEXT("ms"), &E.ChillMs, 1, MAX_int64},
        {TEXT("COMBAT.ChillAttackSlow"), TEXT("ratio"), TEXT("bp"), &E.ChillAttackSlowBp, 1, 9999},
        {TEXT("COMBAT.ChillMoveSlow"), TEXT("ratio"), TEXT("bp"), &E.ChillMoveSlowBp, 1, 9999},
        {TEXT("COMBAT.RotSec"), TEXT("ms"), TEXT("ms"), &E.RotMs, 1, MAX_int64},
        {TEXT("COMBAT.RotHealCut"), TEXT("ratio"), TEXT("bp"), &E.RotHealCutBp, 1, 9999},
        {TEXT("COMBAT.RotShieldCut"), TEXT("ratio"), TEXT("bp"), &E.RotShieldCutBp, 0, 10000},
        {TEXT("COMBAT.RotPerSec"), TEXT("points"), TEXT("p2"), &E.RotPerSecP2, 0, MAX_int64},
        {TEXT("COMBAT.RotAPRatioPerSec"), TEXT("ratio"), TEXT("bp"), &E.RotAPRatioPerSecBp, 0, 10000},
        {TEXT("COMBAT.ElementSkillRatio"), TEXT("ratio"), TEXT("bp"), &E.ElementSkillRatioBp, 0, 10000},
        {TEXT("COMBAT.BurnSkillRatioPerSec"), TEXT("ratio"), TEXT("bp"), &E.BurnSkillRatioPerSecBp, 0, 10000},
        {TEXT("COMBAT.RotSkillRatioPerSec"), TEXT("ratio"), TEXT("bp"), &E.RotSkillRatioPerSecBp, 0, 10000},
        {TEXT("COMBAT.RotTickSec"), TEXT("ms"), TEXT("ms"), &E.RotTickMs, 1, MAX_int64},
        {TEXT("COMBAT.PushSec"), TEXT("ms"), TEXT("ms"), &E.PushMs, 1, MAX_int64},
        {TEXT("COMBAT.ConductRatio"), TEXT("ratio"), TEXT("bp"), &E.ConductRatioBp, 1, MAX_int64},
        {TEXT("COMBAT.OverloadRatio"), TEXT("ratio"), TEXT("bp"), &E.OverloadRatioBp, 1, MAX_int64},
        {TEXT("COMBAT.MeltRatio"), TEXT("ratio"), TEXT("bp"), &E.MeltRatioBp, 1, MAX_int64},
        {TEXT("COMBAT.MethaneRatio"), TEXT("ratio"), TEXT("bp"), &E.MethaneRatioBp, 1, MAX_int64},
        {TEXT("COMBAT.FreezeRootSec"), TEXT("ms"), TEXT("ms"), &E.FreezeRootMs, 1, MAX_int64},
        {TEXT("COMBAT.FermentRotSec"), TEXT("ms"), TEXT("ms"), &E.FermentRotMs, 1, MAX_int64},
        {TEXT("COMBAT.FermentHealCut"), TEXT("ratio"), TEXT("bp"), &E.FermentHealCutBp, 1, 9999},
        {TEXT("COMBAT.ShatterSkillDamage"), TEXT("ratio"), TEXT("bp"), &E.ShatterSkillDamageBp, 1, MAX_int64},
        {TEXT("COMBAT.ShatterSec"), TEXT("ms"), TEXT("ms"), &E.ShatterMs, 1, MAX_int64},
        {TEXT("COMBAT.CorrodeBreachSec"), TEXT("ms"), TEXT("ms"), &E.CorrodeBreachMs, 1, MAX_int64},
        {TEXT("COMBAT.FrostbiteAttackSlow"), TEXT("ratio"), TEXT("bp"), &E.FrostbiteAttackSlowBp, 1, 9999},
        {TEXT("COMBAT.FrostbiteSec"), TEXT("ms"), TEXT("ms"), &E.FrostbiteMs, 1, MAX_int64},
        {TEXT("GROUND.PuddleSec"), TEXT("ms"), TEXT("ms"), &G.PuddleMs, 1, MAX_int64},
        {TEXT("GROUND.PuddleTickSec"), TEXT("ms"), TEXT("ms"), &G.PuddleTickMs, 1, MAX_int64},
        {TEXT("GROUND.IceSec"), TEXT("ms"), TEXT("ms"), &G.IceMs, 1, MAX_int64},
        {TEXT("GROUND.IceAccelScale"), TEXT("ratio"), TEXT("bp"), &G.IceAccelScaleBp, 1, 9999},
        {TEXT("GROUND.IceDisplacementScale"), TEXT("ratio"), TEXT("bp"), &G.IceDisplacementScaleBp, 10001, MAX_int64},
        {TEXT("GROUND.FireSec"), TEXT("ms"), TEXT("ms"), &G.FireMs, 1, MAX_int64},
        {TEXT("GROUND.FireTickSec"), TEXT("ms"), TEXT("ms"), &G.FireTickMs, 1, MAX_int64},
        {TEXT("GROUND.MiasmaSec"), TEXT("ms"), TEXT("ms"), &G.MiasmaMs, 1, MAX_int64},
        {TEXT("GROUND.MiasmaTickSec"), TEXT("ms"), TEXT("ms"), &G.MiasmaTickMs, 1, MAX_int64},
        {TEXT("GROUND.FieldSec"), TEXT("ms"), TEXT("ms"), &G.FieldMs, 1, MAX_int64},
        {TEXT("GROUND.FieldTickSec"), TEXT("ms"), TEXT("ms"), &G.FieldTickMs, 1, MAX_int64},
        {TEXT("GROUND.FieldRatio"), TEXT("ratio"), TEXT("bp"), &G.FieldRatioBp, 1, MAX_int64},
    };
    for (const auto& Field : Fixed)
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max))
        {
            return false;
        }
    }
    struct FCmField { const TCHAR* Key; FLDDemoRational* Out; };
    for (const auto& Field : {
        FCmField{TEXT("COMBAT.ShockSplashRadiusCm"), &E.ShockSplashRadiusCm}, {TEXT("COMBAT.MethaneRadiusCm"), &E.MethaneRadiusCm},
        {TEXT("GROUND.PuddleRadiusCm"), &G.PuddleRadiusCm}, {TEXT("GROUND.IceRadiusCm"), &G.IceRadiusCm},
        {TEXT("GROUND.FireRadiusCm"), &G.FireRadiusCm}, {TEXT("GROUND.MiasmaRadiusCm"), &G.MiasmaRadiusCm},
        {TEXT("GROUND.FieldRadiusCm"), &G.FieldRadiusCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Out, true))
        {
            return false;
        }
    }
    struct FCountField { const TCHAR* Key; int64* Out; int64 Min; };
    for (const auto& Field : {
        FCountField{TEXT("COMBAT.ShockEveryNthHit"), &E.ShockEveryNthHit, 1},
        {TEXT("COMBAT.MethaneBurnStacks"), &E.MethaneBurnStacks, 1},
        {TEXT("COMBAT.CorrodeBreachStacks"), &E.CorrodeBreachStacks, 1}, {TEXT("GROUND.FireBurnStacks"), &G.FireBurnStacks, 1},
        {TEXT("GROUND.MaxPerOwner"), &G.MaxPerOwner, 1}, {TEXT("GROUND.MaxTotal"), &G.MaxTotal, 1}})
    {
        if (!F.Int(Field.Key, *Field.Out, Field.Min))
        {
            return false;
        }
    }
    const auto Positive = [](const FLDDemoRational& Cm) { return Cm.Numerator > 0; };
    const auto Inside = [](int64 TickMs, int64 LifeMs) { return TickMs <= LifeMs; };
    return Check.Require(Positive(E.ShockSplashRadiusCm) && Positive(E.MethaneRadiusCm) && Positive(G.PuddleRadiusCm)
            && Positive(G.IceRadiusCm) && Positive(G.FireRadiusCm) && Positive(G.MiasmaRadiusCm) && Positive(G.FieldRadiusCm), F.Path,
            TEXT("element and ground-state distances must be positive"))
        && Check.Require(E.RotTickMs <= E.RotMs && Inside(G.PuddleTickMs, G.PuddleMs) && Inside(G.FireTickMs, G.FireMs)
            && Inside(G.MiasmaTickMs, G.MiasmaMs) && Inside(G.FieldTickMs, G.FieldMs),
            F.Path, TEXT("a ticking element or ground state ticks inside its life"))
        && Check.Require(E.ShockEveryNthHit <= 64 && G.MaxPerOwner <= G.MaxTotal
            && G.MaxTotal <= LDObservation::MaxGroundStates, F.Path,
            TEXT("element counts are small and the ground-state caps fit the observation bound"));
}

// P4-D street props (PROP.*): the push-through share, the three real-element props and the clearance gate (FLDDemoPropParameters).
// Every key is required; a missing one fails the import here.
bool PropParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoPropParameters& R = P.Props;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    const FFixedField Fixed[] =
    {
        {TEXT("PROP.PushThroughKeep"), TEXT("ratio"), TEXT("bp"), &R.PushThroughKeepBp, 1, 10000},
        {TEXT("PROP.HydrantPuddleSec"), TEXT("ms"), TEXT("ms"), &R.HydrantPuddleMs, 1, MAX_int32},
        {TEXT("PROP.OverloadFuseSec"), TEXT("ms"), TEXT("ms"), &R.OverloadFuseMs, 1, MAX_int32},
        {TEXT("PROP.CoolerIceSec"), TEXT("ms"), TEXT("ms"), &R.CoolerIceMs, 1, MAX_int32},
        {TEXT("PROP.CoolerOrbMomentum"), TEXT("momentum"), TEXT("p2"), &R.CoolerOrbMomentumP2, 1, MAX_int64},
    };
    for (const auto& Field : Fixed)
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max))
        {
            return false;
        }
    }
    struct FCmField { const TCHAR* Key; FLDDemoRational* Out; };
    for (const auto& Field : {
        FCmField{TEXT("PROP.HydrantWetRadiusCm"), &R.HydrantWetRadiusCm}, {TEXT("PROP.OverloadRadiusCm"), &R.OverloadRadiusCm},
        {TEXT("PROP.CoolerIceRadiusCm"), &R.CoolerIceRadiusCm}, {TEXT("PROP.CaptureClearCm"), &R.CaptureClearCm},
        {TEXT("PROP.DeliveryClearCm"), &R.DeliveryClearCm}, {TEXT("PROP.BridgeClearWidthCm"), &R.BridgeClearWidthCm},
        {TEXT("PROP.LayoutKeepClearCm"), &R.LayoutKeepClearCm}, {TEXT("PROP.LayoutLaneClearCm"), &R.LayoutLaneClearCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Out, true))
        {
            return false;
        }
    }
    if (!F.Int(TEXT("PROP.OverloadBurnStacks"), R.OverloadBurnStacks, 1) || !F.Int(TEXT("PROP.LayoutCount"), R.LayoutCount, 1, 16))
    {
        return false;
    }
    const auto Positive = [](const FLDDemoRational& Cm) { return Cm.Numerator > 0 && Cm.Denominator > 0; };
    return Check.Require(Positive(R.HydrantWetRadiusCm) && Positive(R.OverloadRadiusCm) && Positive(R.CoolerIceRadiusCm)
            && Positive(R.CaptureClearCm) && Positive(R.DeliveryClearCm) && Positive(R.BridgeClearWidthCm)
            && Positive(R.LayoutKeepClearCm) && Positive(R.LayoutLaneClearCm), F.Path,
            TEXT("street prop distances must be positive"))
        && Check.Require(R.OverloadBurnStacks <= 64, F.Path, TEXT("an overload burst lays a small number of fire layers"));
}

// A fixed-length-bounded array of field instants ({"unit": "ms", "ms": n}), strictly positive.
bool MsArray(FFields& F, const TCHAR* Key, int32 MaxCount, TArray<int64>& Out, FCheck& Check)
{
    const TArray<FValue>* Rows = nullptr;
    const FString Path = F.Path + TEXT(".") + Key;
    if (!Array(F.Take(Key), Rows, Check, Path, 1, MaxCount)) { return false; }
    Out.Reset();
    for (int32 Index = 0; Index < Rows->Num(); ++Index)
    {
        FFields Row(Check, (*Rows)[Index], FString::Printf(TEXT("%s[%d]"), *Path, Index));
        int64 Ms = 0;
        if (!Row.Literal(TEXT("unit"), TEXT("ms")) || !Row.Int(TEXT("ms"), Ms, 1) || !Row.Done()) { return false; }
        Out.Add(Ms);
    }
    return true;
}

// Spec §10-§11 (P6): respawn, mid-field objectives, daily modifiers, camp affixes and hidden things (CONTENT_AND_BALANCE §3.14,
// §4.6).
bool PacingParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoObjectiveParameters& O = P.Objective;
    FLDDemoDailyParameters& D = P.Daily;
    FLDDemoAffixParameters& A = P.Affix;
    FLDDemoExploreParameters& X = P.Explore;
    FLDDemoElementDropParameters& M = P.ElementDrop;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    const FFixedField Fixed[] =
    {
        {TEXT("LIFE.RespawnBaseSec"), TEXT("ms"), TEXT("ms"), &P.RespawnBaseMs, 0, MAX_int32},
        {TEXT("LIFE.RespawnPerLevelSec"), TEXT("ms"), TEXT("ms"), &P.RespawnPerLevelMs, 0, MAX_int32},
        {TEXT("LIFE.SpawnChoiceSec"), TEXT("ms"), TEXT("ms"), &P.SpawnChoiceMs, 1, MAX_int32},
        {TEXT("OBJECTIVE.StartSec"), TEXT("ms"), TEXT("ms"), &O.StartMs, 1, MAX_int32},
        {TEXT("OBJECTIVE.AnnounceLeadSec"), TEXT("ms"), TEXT("ms"), &O.AnnounceLeadMs, 1, MAX_int32},
        {TEXT("OBJECTIVE.FlagWindowSec"), TEXT("ms"), TEXT("ms"), &O.FlagWindowMs, 1, MAX_int32},
        {TEXT("OBJECTIVE.FlagSpraySec"), TEXT("ms"), TEXT("ms"), &O.FlagSprayMs, 1, MAX_int32},
        {TEXT("OBJECTIVE.ArenaSec"), TEXT("ms"), TEXT("ms"), &O.ArenaMs, 1, MAX_int32},
        {TEXT("DAILY.VoteSec"), TEXT("ms"), TEXT("ms"), &D.VoteMs, 1, MAX_int32},
        {TEXT("DAILY.TyphoonIntervalSec"), TEXT("ms"), TEXT("ms"), &D.TyphoonIntervalMs, 1, MAX_int32},
        {TEXT("DAILY.TyphoonWarnSec"), TEXT("ms"), TEXT("ms"), &D.TyphoonWarnMs, 1, MAX_int32},
        {TEXT("DAILY.BumperDashCooldownCut"), TEXT("ratio"), TEXT("bp"), &D.BumperDashCooldownCutBp, 1, 9999},
        {TEXT("DAILY.PinballBounceRatio"), TEXT("ratio"), TEXT("bp"), &D.PinballBounceRatioBp, 1, 9999},
        {TEXT("DAILY.PinballTransferRatio"), TEXT("ratio"), TEXT("bp"), &D.PinballTransferRatioBp, 1, 9999},
        {TEXT("DAILY.SwapIntervalSec"), TEXT("ms"), TEXT("ms"), &D.SwapIntervalMs, 1, MAX_int32},
        {TEXT("DAILY.SwapWarnSec"), TEXT("ms"), TEXT("ms"), &D.SwapWarnMs, 1, MAX_int32},
        {TEXT("DAILY.ContagionCooldownSec"), TEXT("ms"), TEXT("ms"), &D.ContagionCooldownMs, 1, MAX_int32},
        {TEXT("DAILY.IceBrakeScale"), TEXT("ratio"), TEXT("bp"), &D.IceBrakeScaleBp, 1, 9999},
        {TEXT("DAILY.IceAccelScale"), TEXT("ratio"), TEXT("bp"), &D.IceAccelScaleBp, 1, 9999},
        {TEXT("DAILY.TyphoonProjectileTurn"), TEXT("ratio"), TEXT("bp"), &D.TyphoonProjectileTurnBp, 1, 9999},
        {TEXT("DAILY.HideStillSec"), TEXT("ms"), TEXT("ms"), &D.HideStillMs, 1, MAX_int32},
        {TEXT("DAILY.HideRevealSec"), TEXT("ms"), TEXT("ms"), &D.HideRevealMs, 1, MAX_int32},
        {TEXT("DAILY.BountyKillScoreScale"), TEXT("ratio"), TEXT("bp"), &D.BountyKillScoreScaleBp, 10000, 100000},
        {TEXT("DAILY.PotatoFuseSec"), TEXT("ms"), TEXT("ms"), &D.PotatoFuseMs, 1, MAX_int32},
        {TEXT("DAILY.PotatoDamage"), TEXT("ratio"), TEXT("bp"), &D.PotatoDamageBp, 1, 9999},
        {TEXT("DAILY.PotatoPassImmuneSec"), TEXT("ms"), TEXT("ms"), &D.PotatoPassImmuneMs, 1, MAX_int32},
        {TEXT("DAILY.PotatoRespawnSec"), TEXT("ms"), TEXT("ms"), &D.PotatoRespawnMs, 1, MAX_int32},
        {TEXT("DAILY.TetherSec"), TEXT("ms"), TEXT("ms"), &D.TetherMs, 1, MAX_int32},
        {TEXT("DAILY.TetherRetieSec"), TEXT("ms"), TEXT("ms"), &D.TetherRetieMs, 1, MAX_int32},
        {TEXT("DAILY.FreeSkillCooldownCut"), TEXT("ratio"), TEXT("bp"), &D.FreeSkillCooldownCutBp, 1, 9999},
        {TEXT("DAILY.FreeSkillHPCost"), TEXT("ratio"), TEXT("bp"), &D.FreeSkillHPCostBp, 1, 9999},
        {TEXT("DAILY.AirdropIntervalSec"), TEXT("ms"), TEXT("ms"), &D.AirdropIntervalMs, 1, MAX_int32},
        {TEXT("DAILY.GrowPerKill"), TEXT("ratio"), TEXT("bp"), &D.GrowPerKillBp, 1, 9999},
        {TEXT("AFFIX.Chance"), TEXT("ratio"), TEXT("bp"), &A.ChanceBp, 0, 10000},
        {TEXT("ELEMENT.LevelDropChance"), TEXT("ratio"), TEXT("bp"), &M.LevelChanceBp, 0, 10000},
        {TEXT("ELEMENT.KillDropChance"), TEXT("ratio"), TEXT("bp"), &M.KillChanceBp, 0, 10000},
        {TEXT("AFFIX.OvertimeAttackSpeed"), TEXT("ratio"), TEXT("bp"), &A.OvertimeAttackSpeedBp, 1, 10000},
        {TEXT("AFFIX.TeambuildXPScale"), TEXT("ratio"), TEXT("bp"), &A.TeambuildXPScaleBp, 10000, 100000},
        {TEXT("AFFIX.BonusHP"), TEXT("ratio"), TEXT("bp"), &A.BonusHPBp, 1, 10000},
        {TEXT("AFFIX.LayoffAttack"), TEXT("ratio"), TEXT("bp"), &A.LayoffAttackBp, 1, 10000},
        {TEXT("AFFIX.AuditTelegraphCut"), TEXT("ratio"), TEXT("bp"), &A.AuditTelegraphCutBp, 1, 9999},
        {TEXT("EXPLORE.LockerChannelSec"), TEXT("ms"), TEXT("ms"), &X.LockerChannelMs, 1, MAX_int32},
        {TEXT("EXPLORE.LockerEarliestSec"), TEXT("ms"), TEXT("ms"), &X.LockerEarliestMs, 1, MAX_int32},
        {TEXT("EXPLORE.LockerLatestSec"), TEXT("ms"), TEXT("ms"), &X.LockerLatestMs, 1, MAX_int32},
        {TEXT("EXPLORE.LockerStaySec"), TEXT("ms"), TEXT("ms"), &X.LockerStayMs, 1, MAX_int32},
        {TEXT("EXPLORE.PeddlerEarliestSec"), TEXT("ms"), TEXT("ms"), &X.PeddlerEarliestMs, 1, MAX_int32},
        {TEXT("EXPLORE.PeddlerLatestSec"), TEXT("ms"), TEXT("ms"), &X.PeddlerLatestMs, 1, MAX_int32},
        {TEXT("EXPLORE.PeddlerHP"), TEXT("hp"), TEXT("p2"), &X.PeddlerHPP2, 1, MAX_int64},
        {TEXT("EXPLORE.PeddlerStaySec"), TEXT("ms"), TEXT("ms"), &X.PeddlerStayMs, 1, MAX_int32},
    };
    for (const auto& Field : Fixed)
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    struct FCmField { const TCHAR* Key; const TCHAR* Unit; FLDDemoRational* Out; };
    for (const auto& Field : {
        FCmField{TEXT("OBJECTIVE.FlagRadiusCm"), TEXT("cm"), &O.FlagRadiusCm}, {TEXT("OBJECTIVE.ArenaRadiusCm"), TEXT("cm"), &O.ArenaRadiusCm},
        {TEXT("DAILY.TyphoonPushCm"), TEXT("cm"), &D.TyphoonPushCm}, {TEXT("DAILY.BumperPushCm"), TEXT("cm"), &D.BumperPushCm},
        {TEXT("DAILY.ContagionRadiusCm"), TEXT("cm"), &D.ContagionRadiusCm}, {TEXT("DAILY.TetherReachCm"), TEXT("cm"), &D.TetherReachCm}, {TEXT("DAILY.TetherLengthCm"), TEXT("cm"), &D.TetherLengthCm}, {TEXT("EXPLORE.LockerRadiusCm"), TEXT("cm"), &X.LockerRadiusCm},
        {TEXT("EXPLORE.PeddlerOffsetCm"), TEXT("cm"), &X.PeddlerOffsetCm},
        {TEXT("EXPLORE.PeddlerMoveSpeed"), TEXT("cm/s"), &X.PeddlerMoveSpeedCmPerSec}})
    {
        if (!F.Fraction(Field.Key, Field.Unit, *Field.Out, true)) { return false; }
    }
    for (const auto& Field : {
        TPair<const TCHAR*, int32*>(TEXT("LIFE.SpawnChoiceCount"), &P.SpawnChoiceCount), {TEXT("OBJECTIVE.FlagPoints"), &O.FlagPoints},
        {TEXT("OBJECTIVE.ArenaPoints"), &O.ArenaPoints}, {TEXT("OBJECTIVE.ArenaEntrantsPerPoint"), &O.ArenaEntrantsPerPoint},
        {TEXT("DAILY.VoteCandidates"), &D.VoteCandidates},
        {TEXT("DAILY.PinballBounceCount"), &D.PinballBounceCount}, {TEXT("COMBAT.CreationLiveCap"), &P.Grammar.CreationLiveCap}, {TEXT("DAILY.GrowMaxStacks"), &D.GrowMaxStacks}, {TEXT("AFFIX.FridgePoints"), &A.FridgePoints},
        {TEXT("AFFIX.BonusPoints"), &A.BonusPoints},
        {TEXT("AFFIX.AuditSkillPointsMax"), &A.AuditSkillPointsMax}, {TEXT("AFFIX.AuditPoints"), &A.AuditPoints},
        {TEXT("EXPLORE.LockerCount"), &X.LockerCount},
        {TEXT("EXPLORE.LockerPoints"), &X.LockerPoints}, {TEXT("EXPLORE.PeddlerPoints"), &X.PeddlerPoints}})
    {
        if (!F.SmallInt(Field.Key, *Field.Value, 1, 64)) { return false; }
    }
    return Check.Require(O.StartMs >= O.AnnounceLeadMs && O.StartMs + FMath::Max(O.FlagWindowMs, O.ArenaMs) <= LDPacing::ShortestFieldSegmentMs(P)
            && O.FlagSprayMs < O.FlagWindowMs, F.Path, TEXT("a mid-field objective is announced and ends inside its segment"))
        && Check.Require(P.SpawnChoiceCount <= LDPacing::MaxSpawnChoices && D.VoteCandidates >= 2
            && D.VoteCandidates <= LDPacing::MaxDailyCandidates && D.TyphoonWarnMs < D.TyphoonIntervalMs && D.SwapWarnMs < D.SwapIntervalMs,
            F.Path, TEXT("spawn choices and the hotspot vote fit their views and every hotspot warning fits its interval"))
        && Check.Require(X.PeddlerEarliestMs <= X.PeddlerLatestMs
            && X.PeddlerLatestMs + X.PeddlerStayMs <= LDPacing::TimedFieldMs(P), F.Path,
            TEXT("the dealer appears and leaves inside the timed field"))
        && Check.Require(X.LockerEarliestMs <= X.LockerLatestMs && X.LockerChannelMs < X.LockerStayMs
            && X.LockerLatestMs + X.LockerStayMs <= LDPacing::TimedFieldMs(P), F.Path,
            TEXT("every locker comes out, can be opened and leaves inside the timed field"));
}

// Phase 2D economy: the headline event rewards, the camp rotation, the point orbs, the event point soft cap, the overflow
// ladder step, the bounty pool and the commission points (CONTENT_AND_BALANCE).
bool EconomyParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoObjectiveParameters& O = P.Objective;
    FLDDemoEconomyParameters& E = P.Economy;
    struct FSmallField { const TCHAR* Key; int32* Value; int32 Min; int32 Max; };
    for (const FSmallField& Field : {
        FSmallField{TEXT("OBJECTIVE.FlagOrbs"), &O.FlagOrbs, 0, 16}, {TEXT("OBJECTIVE.ArenaPointsMin"), &O.ArenaPointsMin, 1, 64},
        {TEXT("OBJECTIVE.ArenaPointsMax"), &O.ArenaPointsMax, 1, 64}, {TEXT("OBJECTIVE.ArenaFloorPoints"), &O.ArenaFloorPoints, 0, 64},
        {TEXT("OBJECTIVE.EscortPoints"), &O.EscortPoints, 1, 64}, {TEXT("OBJECTIVE.EscortOrbs"), &O.EscortOrbs, 0, 16},
        {TEXT("OBJECTIVE.EscortExpireOrbs"), &O.EscortExpireOrbs, 0, 16},
        {TEXT("BOSS.Orbs"), &E.BossOrbs, 0, 16}, {TEXT("BOSS.OrbPickLimit"), &E.BossOrbPickLimit, 1, 16},
        {TEXT("ORB.PointOrbPoints"), &E.PointOrbPoints, 1, 64},
        {TEXT("CAMP.ActivePerSegment"), &E.ActivePerSegment, 1, 256}, {TEXT("CAMP.ActiveMinHigh"), &E.ActiveMinHigh, 0, 256},
        {TEXT("CAMP.ActiveQuadrantUpper"), &E.ActiveQuadrantUpper, 0, 64}, {TEXT("CAMP.ActiveQuadrantLower"), &E.ActiveQuadrantLower, 0, 64},
        {TEXT("COMMISSION.ElitePoints"), &P.CommissionElitePoints, 0, 64}, {TEXT("COMMISSION.MidPoints"), &P.CommissionMidPoints, 0, 64}})
    {
        if (!F.SmallInt(Field.Key, *Field.Value, Field.Min, Field.Max)) { return false; }
    }
    struct FIntField { const TCHAR* Key; int64* Value; int64 Min; };
    for (const FIntField& Field : {
        FIntField{TEXT("OBJECTIVE.FlagRewardXP"), &O.FlagRewardXP, 0}, {TEXT("OBJECTIVE.ArenaRewardXP"), &O.ArenaRewardXP, 0},
        {TEXT("OBJECTIVE.EscortRewardXP"), &O.EscortRewardXP, 0}, {TEXT("FIELD.EventPointSoftCap"), &E.EventPointSoftCap, 0},
        {TEXT("GROWTH.MaxLevelPointsXPStep"), &P.MaxLevelPointsXPStep, 0}, {TEXT("AI.MaxLevelPointXP"), &P.AI.MaxLevelPointXP, 1},
        {TEXT("AIRDROP.RewardXPF2"), &P.AirdropRewardXPF2, 1}, {TEXT("AIRDROP.RewardXPF3"), &P.AirdropRewardXPF3, 1},
        {TEXT("REWARD.BountyMaxPoints"), &P.BountyMaxPoints, 0}, {TEXT("REWARD.BountyAssistPoints"), &P.BountyAssistPoints, 0},
        {TEXT("REWARD.BountyAssistXPPerPoint"), &P.BountyAssistXPPerPoint, 0}, {TEXT("REWARD.CatchupXPMinLevelGap"), &P.CatchupXPMinLevelGap, 1}})
    {
        if (!F.Int(Field.Key, *Field.Value, Field.Min, MAX_int32)) { return false; }
    }
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    for (const FFixedField& Field : {
        FFixedField{TEXT("OBJECTIVE.ArenaFloorDamage"), TEXT("hp"), TEXT("p2"), &O.ArenaFloorDamageP2, 1, MAX_int64},
        {TEXT("REWARD.CatchupXPRatioPerLevel"), TEXT("ratio"), TEXT("bp"), &P.CatchupXPRatioPerLevelBp, 0, 10000},
        {TEXT("REWARD.CatchupXPRatioMax"), TEXT("ratio"), TEXT("bp"), &P.CatchupXPRatioMaxBp, 0, 10000},
        {TEXT("BOSS.OrbDelaySec"), TEXT("ms"), TEXT("ms"), &E.BossOrbDelayMs, 0, MAX_int32},
        {TEXT("CAMP.HotspotSmokeLeadSec"), TEXT("ms"), TEXT("ms"), &E.HotspotSmokeLeadMs, 1, MAX_int32},
        {TEXT("CAMP.ActiveHotspotShare"), TEXT("ratio"), TEXT("bp"), &E.ActiveHotspotShareBp, 0, 10000},
        {TEXT("FIELD.EventPointOverflowRatio"), TEXT("ratio"), TEXT("bp"), &E.EventPointOverflowBp, 0, 10000},
        {TEXT("REWARD.BountyAssistWindowSec"), TEXT("ms"), TEXT("ms"), &P.BountyAssistWindowMs, 1, MAX_int64}})
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    if (!F.Fraction(TEXT("ORB.ScatterRadiusCm"), TEXT("cm"), E.OrbScatterRadiusCm, true)) { return false; }
    return Check.Require(O.ArenaPointsMin <= O.ArenaPointsMax, F.Path, TEXT("the arena winner's point range is ordered"))
        && Check.Require(P.BountyPoints <= P.BountyMaxPoints, F.Path, TEXT("the bounty pool payout range is ordered"))
        && Check.Require(P.CatchupXPRatioPerLevelBp <= P.CatchupXPRatioMaxBp, F.Path,
            TEXT("the catch-up XP step fits its cap"))
        && Check.Require(P.BountyAssistWindowMs <= P.AssistWindowMs, F.Path,
            TEXT("a bounty assist is an assist: its window fits the assist window"))
        && Check.Require(E.BossOrbPickLimit <= FMath::Max(1, E.BossOrbs), F.Path, TEXT("the Boss orb pick limit fits its orbs"));
}

bool Ids(const FValue& Value, TArray<FString>& Out, FCheck& Check, const FString& Path, int32 Min, int32 Max);
bool VocabField(FFields& F, uint32& Out, int32 MinKeys, FCheck& Check, const FString& Path);

// Phase 2B match loop (CONTENT_AND_BALANCE): 擂台战意, the F3 escort's black box and dock, the cold-zone locker, the rest
// spring dummy and the AI's hotspot card weights.
// 淫人王 (BRAWL.*): the seven-round arena mode. Rounds - 1 timed rounds fit the timeline's runtime segments
// (FLDTimelineParameters::MaxTimedSegments), the deciding round's lives are positive and the spawn ring lies inside the arena.
bool BrawlParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoBrawlParameters& B = P.Brawl;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    for (const FFixedField& Field : {
        FFixedField{TEXT("BRAWL.PickSec"), TEXT("ms"), TEXT("ms"), &B.PickMs, 1, MAX_int32},
        {TEXT("BRAWL.EntrySec"), TEXT("ms"), TEXT("ms"), &B.EntryMs, 1, MAX_int32},
        {TEXT("BRAWL.RoundSec"), TEXT("ms"), TEXT("ms"), &B.RoundMs, 1, MAX_int32},
        {TEXT("BRAWL.OvertimeSec"), TEXT("ms"), TEXT("ms"), &B.OvertimeMs, 1, MAX_int32},
        {TEXT("BRAWL.FinalCapSec"), TEXT("ms"), TEXT("ms"), &B.FinalCapMs, 1, MAX_int32},
        {TEXT("BRAWL.AssistWindowSec"), TEXT("ms"), TEXT("ms"), &B.AssistWindowMs, 1, MAX_int32},
        {TEXT("BRAWL.AssistMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &B.AssistMaxHPBp, 0, 10000},
        {TEXT("BRAWL.RespawnSec"), TEXT("ms"), TEXT("ms"), &B.RespawnMs, 1, MAX_int32},
        {TEXT("BRAWL.RespawnProtectSec"), TEXT("ms"), TEXT("ms"), &B.RespawnProtectMs, 0, MAX_int32}})
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    for (const auto& Field : {TPair<const TCHAR*, FLDDemoRational*>(TEXT("BRAWL.ArenaRadiusCm"), &B.ArenaRadiusCm),
        {TEXT("BRAWL.SpawnRingCm"), &B.SpawnRingCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Value, true)) { return false; }
    }
    struct FIntField { const TCHAR* Key; int32* Out; int32 Min; int32 Max; };
    for (const FIntField& Field : {
        FIntField{TEXT("BRAWL.Rounds"), &B.Rounds, 2, int32(FLDTimelineParameters::MaxTimedSegments) + 1},
        {TEXT("BRAWL.FirstLevel"), &B.FirstLevel, 1, 64}, {TEXT("BRAWL.LevelsPerRound"), &B.LevelsPerRound, 0, 64},
        {TEXT("BRAWL.OffersPerRound"), &B.OffersPerRound, 1, 8}, {TEXT("BRAWL.KillPoints"), &B.KillPoints, 1, 64},
        {TEXT("BRAWL.AssistPoints"), &B.AssistPoints, 0, 64}, {TEXT("BRAWL.CrownKillPoints"), &B.CrownKillPoints, 1, 64},
        {TEXT("BRAWL.FinalLeaderLives"), &B.FinalLeaderLives, 1, 16}, {TEXT("BRAWL.FinalLeaderSeats"), &B.FinalLeaderSeats, 0, 8},
        {TEXT("BRAWL.FinalLives"), &B.FinalLives, 1, 16}, {TEXT("BRAWL.DefaultOpponents"), &B.DefaultOpponents, 0, 7}})
    {
        if (!F.SmallInt(Field.Key, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    return Check.Require(B.SpawnRingCm.ToDouble() < B.ArenaRadiusCm.ToDouble(), F.Path,
            TEXT("the brawl spawn ring lies inside the arena"))
        && Check.Require(B.FirstLevel + (B.Rounds - 1) * B.LevelsPerRound <= LDDemoProgression::MaxLevel, F.Path,
            TEXT("the last brawl round's level is a level of the progression table"));
}

bool MatchLoopParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoObjectiveParameters& O = P.Objective;
    FLDDemoExploreParameters& X = P.Explore;
    if (!F.Fixed(TEXT("OBJECTIVE.ArenaCooldownHaste"), TEXT("ratio"), TEXT("bp"), O.ArenaCooldownHasteBp, 0, 100000)
        || !F.Fixed(TEXT("OBJECTIVE.EscortSec"), TEXT("ms"), TEXT("ms"), O.EscortMs, 1, MAX_int32)
        || !F.Fixed(TEXT("OBJECTIVE.ArenaMinOpenSec"), TEXT("ms"), TEXT("ms"), O.ArenaMinOpenMs, 0, MAX_int32)
        || !F.Fixed(TEXT("REST.DummyResetSec"), TEXT("ms"), TEXT("ms"), X.RestDummyResetMs, 1, MAX_int32)
        || !F.Int(TEXT("EXPLORE.ColdLockerRewardXP"), X.ColdLockerRewardXP, 0, MAX_int32)
        || !F.SmallInt(TEXT("EXPLORE.ColdLockerPoints"), X.ColdLockerPoints, 1, 64))
    {
        return false;
    }
    for (const auto& Field : {TPair<const TCHAR*, FLDDemoRational*>(TEXT("OBJECTIVE.EscortDockMinCm"), &O.EscortDockMinCm),
        {TEXT("OBJECTIVE.EscortDockMaxCm"), &O.EscortDockMaxCm}, {TEXT("OBJECTIVE.EscortRouteSeparationCm"), &O.EscortRouteSeparationCm},
        {TEXT("OBJECTIVE.EscortDockPushMinCm"), &O.EscortDockPushMinCm}, {TEXT("OBJECTIVE.EscortDockPushMaxCm"), &O.EscortDockPushMaxCm},
        {TEXT("OBJECTIVE.EscortDockPushStepCm"), &O.EscortDockPushStepCm}, {TEXT("OBJECTIVE.EscortDockCoreClearCm"), &O.EscortDockCoreClearCm},
        {TEXT("REST.DummyMinCm"), &X.RestDummyMinCm}, {TEXT("REST.DummyMaxCm"), &X.RestDummyMaxCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Value, true)) { return false; }
    }
    using EHot = ELDDailyModifier;
    static const TPair<const TCHAR*, EHot> Hotspots[] = {{TEXT("ice"), EHot::Ice}, {TEXT("typhoon"), EHot::Typhoon},
        {TEXT("bumper"), EHot::Bumper}, {TEXT("pinball"), EHot::Pinball}, {TEXT("swap"), EHot::Swap}, {TEXT("contagion"), EHot::Contagion},
        {TEXT("overtime"), EHot::Overtime}, {TEXT("patrol"), EHot::Patrol}, {TEXT("hide_and_seek"), EHot::HideAndSeek},
        {TEXT("bounty"), EHot::Bounty}, {TEXT("hot_potato"), EHot::HotPotato}, {TEXT("tether"), EHot::Tether},
        {TEXT("free_skills"), EHot::FreeSkills}, {TEXT("airdrop_rain"), EHot::AirdropRain}, {TEXT("grow_on_kill"), EHot::GrowOnKill}};
    const FString TablePath = F.Path + TEXT(".AI.HotspotCards");
    const TArray<FValue>* Rows;
    if (!Array(F.Take(TEXT("AI.HotspotCards")), Rows, Check, TablePath, 0, 32)) { return false; }
    P.AI.HotspotCards.Reset();
    for (const FValue& Value : *Rows)
    {
        FFields Row(Check, Value, TablePath);
        FLDDemoHotspotCards& Out = P.AI.HotspotCards.AddDefaulted_GetRef();
        FString Name;
        if (!Row.Identifier(TEXT("hotspot"), Name)) { return false; }
        const auto* Found = Algo::FindByPredicate(Hotspots, [&Name](const TPair<const TCHAR*, EHot>& Each)
            { return Name.Equals(Each.Key, ESearchCase::CaseSensitive); });
        if (!Check.Require(Found && !P.AI.HotspotCards.ContainsByPredicate([&](const FLDDemoHotspotCards& Other)
                { return &Other != &Out && Other.Hotspot == uint8(Found->Value); }), Row.Path, TEXT("unknown or repeated hotspot"))
            || !VocabField(Row, Out.VocabMask, 0, Check, Row.Path)
            || !Ids(Row.Take(TEXT("cards")), Out.Cards, Check, Row.Path + TEXT(".cards"), 0, 16)
            || !Row.Int(TEXT("score"), Out.Score, 1, 1000) || !Row.Done()
            || !Check.Require(Out.VocabMask != 0 || !Out.Cards.IsEmpty(), Row.Path, TEXT("a hotspot row weighs some card")))
        {
            return false;
        }
        Out.Hotspot = uint8(Found->Value);
    }
    return Check.Require(O.EscortDockMinCm.Numerator * O.EscortDockMaxCm.Denominator < O.EscortDockMaxCm.Numerator * O.EscortDockMinCm.Denominator,
            F.Path, TEXT("the escort dock band is ordered"))
        && Check.Require(O.EscortDockPushMinCm.Numerator * O.EscortDockPushMaxCm.Denominator <= O.EscortDockPushMaxCm.Numerator * O.EscortDockPushMinCm.Denominator,
            F.Path, TEXT("the escort dock push range is ordered"))
        && Check.Require(X.RestDummyMinCm.Numerator * X.RestDummyMaxCm.Denominator < X.RestDummyMaxCm.Numerator * X.RestDummyMinCm.Denominator,
            F.Path, TEXT("the rest dummy band is ordered"))
        && Check.Require(O.StartMs + O.EscortMs <= LDPacing::ShortestFieldSegmentMs(P), F.Path,
            TEXT("the escort ends inside its segment"))
        && Check.Require(O.ArenaMinOpenMs < O.ArenaMs, F.Path, TEXT("the arena's 收人 window ends before it closes"));
}

// Phase 2F carrier chase (CONTENT_AND_BALANCE): the sonar pulse, the final's side route, the final_boost_* pads, the stall
// overheat and the 39-point final upgrades of 力道 (overheated 掏兜), 脑力 (画地为牢) and 体格 (重装接盘).
bool ChaseParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoChaseParameters& C = P.Chase;
    FLDDemoMilestoneParameters& M = P.Milestone;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    for (const FFixedField& Field : {
        FFixedField{TEXT("CHASE.SonarPulseSec"), TEXT("ms"), TEXT("ms"), &C.SonarPulseMs, 1, MAX_int32},
        {TEXT("CHASE.SonarDelaySec"), TEXT("ms"), TEXT("ms"), &C.SonarDelayMs, 0, MAX_int32},
        {TEXT("CHASE.BoostSec"), TEXT("ms"), TEXT("ms"), &C.BoostMs, 1, MAX_int32},
        {TEXT("CHASE.BoostCarrierSec"), TEXT("ms"), TEXT("ms"), &C.BoostCarrierMs, 1, MAX_int32},
        {TEXT("CHASE.BoostCarrierSpeedRatio"), TEXT("ratio"), TEXT("bp"), &C.BoostCarrierSpeedBp, 0, 10000},
        {TEXT("CHASE.BoostChaserSpeedRatio"), TEXT("ratio"), TEXT("bp"), &C.BoostChaserSpeedBp, 0, 10000},
        {TEXT("CHASE.OverheatStallSec"), TEXT("ms"), TEXT("ms"), &C.OverheatStallMs, 1, MAX_int32},
        {TEXT("CHASE.OverheatLifeBurnScale"), TEXT("ratio"), TEXT("bp"), &C.OverheatLifeBurnBp, 10000, 100000},
        {TEXT("MILESTONE.ZoneChannelHoldSec"), TEXT("ms"), TEXT("ms"), &M.ZoneChannelHoldMs, 1, MAX_int32},
        {TEXT("MILESTONE.ZoneChannelCooldownSec"), TEXT("ms"), TEXT("ms"), &M.ZoneChannelCooldownMs, 0, MAX_int32},
        {TEXT("MILESTONE.HeavyCarryPushCutRatio"), TEXT("ratio"), TEXT("bp"), &M.HeavyCarryPushCutBp, 0, 9999}})
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    for (const auto& Field : {TPair<const TCHAR*, FLDDemoRational*>(TEXT("CHASE.RouteSeparationCm"), &C.RouteSeparationCm),
        {TEXT("CHASE.OverheatProgressCm"), &C.OverheatProgressCm}, {TEXT("CHASE.OverheatGateDistanceCm"), &C.OverheatGateDistanceCm},
        {TEXT("CHASE.RouteThroatCm"), &C.RouteThroatCm}, {TEXT("CHASE.BoostTwinDetourCm"), &C.BoostTwinDetourCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Value, true)) { return false; }
    }
    if (!F.SmallInt(TEXT("CHASE.BoostSlowWards"), C.BoostSlowWards, 0, 9)
        || !F.Int(TEXT("MILESTONE.PickpocketOverheatStacks"), M.PickpocketOverheatStacks, 1, 9))
    {
        return false;
    }
    return Check.Require(M.PickpocketOverheatStacks <= M.PickpocketStacks, F.Path,
            TEXT("an overheated carrier never needs more 掏兜 stacks than a cool one"))
        && Check.Require(C.SonarDelayMs <= M.GhostDelayMs, F.Path, TEXT("跑没影's sonar delay is at least everyone's"));
}

// Phase 2F 终局 AI (OPPONENT_AI.md): the interrupt reserve, the read rush margin, the route detours, the pulse turn, the stall
// guard, the ambush and interception offsets and the dead prize margin.
bool FinalAIParameters(FFields& F, FLDDemoContentParameters& P, FCheck& Check)
{
    FLDDemoAIParameters& A = P.AI;
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    for (const FFixedField& Field : {
        FFixedField{TEXT("AI.ReserveReleaseHPRatio"), TEXT("ratio"), TEXT("bp"), &A.ReserveReleaseHPBp, 0, 10000},
        {TEXT("AI.ReserveExecuteHPRatio"), TEXT("ratio"), TEXT("bp"), &A.ReserveExecuteHPBp, 0, 10000},
        {TEXT("AI.ChannelEtaMarginSec"), TEXT("ms"), TEXT("ms"), &A.ChannelEtaMarginMs, 0, MAX_int32},
        {TEXT("AI.PulseTurnWindowSec"), TEXT("ms"), TEXT("ms"), &A.PulseTurnWindowMs, 1, MAX_int32},
        {TEXT("AI.CarryStallGuardSec"), TEXT("ms"), TEXT("ms"), &A.CarryStallGuardMs, 1, MAX_int32},
        {TEXT("AI.DeadEmblemMarginSec"), TEXT("ms"), TEXT("ms"), &A.DeadEmblemMarginMs, 0, MAX_int32},
        {TEXT("AI.ArenaStayCapSec"), TEXT("ms"), TEXT("ms"), &A.ArenaStayCapMs, 1, MAX_int32},
        {TEXT("AI.ArenaOutmatchMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &A.ArenaOutmatchMaxHPBp, 10000, 100000},
        {TEXT("AI.CampFinishHPRatio"), TEXT("ratio"), TEXT("bp"), &A.CampFinishHPBp, 0, 10000},
        {TEXT("AI.BehindCampReserveHPRatio"), TEXT("ratio"), TEXT("bp"), &A.BehindCampReserveHPBp, 0, 10000},
        {TEXT("AI.OpenWeakTargetHPRatio"), TEXT("ratio"), TEXT("bp"), &A.OpenWeakTargetHPBp, 0, 10000}})
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max)) { return false; }
    }
    for (const auto& Field : {TPair<const TCHAR*, FLDDemoRational*>(TEXT("AI.RouteBlockRadiusCm"), &A.RouteBlockRadiusCm),
        {TEXT("AI.RouteSwitchBacktrackCm"), &A.RouteSwitchBacktrackCm},
        {TEXT("AI.AmbushGateOffsetCm"), &A.AmbushGateOffsetCm}, {TEXT("AI.InterceptLeadCm"), &A.InterceptLeadCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Value, true)) { return false; }
    }
    if (!F.SmallInt(TEXT("AI.RouteBlockCount"), A.RouteBlockCount, 1, 8) || !F.SmallInt(TEXT("AI.BridgeBrawlCount"), A.BridgeBrawlCount, 1, 8))
    {
        return false;
    }
    return Check.Require(A.CarryStallGuardMs < P.Chase.OverheatStallMs, F.Path,
            TEXT("the carrier's stall guard acts before the overheat"))
        && Check.Require(A.PulseTurnWindowMs <= P.Chase.SonarPulseMs, F.Path, TEXT("the pulse turn window fits one sonar period"));
}

bool Parameters(const FValue& Value, FLDDemoContentParameters& P, FCheck& Check)
{
    FFields F(Check, Value, TEXT("content.parameters"));
    if (!P2Bounds(F, TEXT("MaxHP"), TEXT("hp"), P.MaxHP)
        || !P2Bounds(F, TEXT("AD"), TEXT("points"), P.AD)
        || !P2Bounds(F, TEXT("AP"), TEXT("points"), P.AP, false)
        || !P2Bounds(F, TEXT("Resist"), TEXT("points"), P.Resist)
        || !RateBounds(F, TEXT("HPRegen"), TEXT("hp/s"), P.HPRegen)
        || !CoreParameters(F, P, Check) || !ElementParameters(F, P, Check) || !PropParameters(F, P, Check))
    {
        return false;
    }
    struct FRangeField { const TCHAR* Base; const TCHAR* Prefix; const TCHAR* Unit; FLDDemoRationalBounds* Out; };
    for (const auto& Field : {
        FRangeField{TEXT("STAT.BaseAttackSpeed"), TEXT("STAT.AttackSpeed"), TEXT("attacks/s"), &P.AttackSpeed},
        {TEXT("UNIT.MoveSpeedCmPerSec"), TEXT("STAT.MoveSpeed"), TEXT("cm/s"), &P.MoveSpeedCmPerSec},
        {TEXT("UNIT.BasicAttackRangeCm"), TEXT("STAT.AttackRange"), TEXT("cm"), &P.AttackRangeCm}})
    {
        if (!F.Fraction(Field.Base, Field.Unit, Field.Out->Base, true)
            || !F.Fraction(*(FString(Field.Prefix) + TEXT(".Min")), Field.Unit, Field.Out->Min, true)
            || !F.Fraction(*(FString(Field.Prefix) + TEXT(".Max")), Field.Unit, Field.Out->Max, true))
        {
            return false;
        }
    }
    struct FFixedField { const TCHAR* Key; const TCHAR* Unit; const TCHAR* Storage; int64* Out; int64 Min; int64 Max; };
    const FFixedField Fixed[] =
    {
        {TEXT("STAT.AttackSpeedPerLevelRatio"), TEXT("ratio"), TEXT("bp"), &P.AttackSpeedPerLevelBp, 0, 10000},
        {TEXT("STAT.CritChance.Base"), TEXT("ratio"), TEXT("bp"), &P.CritChanceBaseBp, 0, 10000},
        {TEXT("STAT.CritMultiplier"), TEXT("ratio"), TEXT("bp"), &P.CritMultiplierBp, 10000, MAX_int64},
        {TEXT("STAT.CooldownHaste.Base"), TEXT("points"), TEXT("p2"), &P.CooldownHasteBaseP2, 0, MAX_int64},
        {TEXT("STAT.CooldownHaste.Max"), TEXT("points"), TEXT("p2"), &P.CooldownHasteMaxP2, 0, MAX_int64},
        {TEXT("SKILL.GrowthPerLevel"), TEXT("ratio"), TEXT("bp"), &P.SkillGrowthPerLevelBp, 0, 10000},
        {TEXT("SKILL.BlankDamageGrowthPerLevel"), TEXT("ratio"), TEXT("bp"), &P.BlankDamageGrowthPerLevelBp, 0, 10000},
        {TEXT("SKILL.NonAttackCostRatio"), TEXT("ratio"), TEXT("bp"), &P.NonAttack.CostBp, 1, 10000},
        {TEXT("SKILL.NonAttackCooldownRatio"), TEXT("ratio"), TEXT("bp"), &P.NonAttack.CooldownBp, 1, 10000},
        {TEXT("SKILL.NonAttackGainRatio"), TEXT("ratio"), TEXT("bp"), &P.NonAttack.GainBp, 0, 10000},
        {TEXT("SKILL.QMinReuseSec"), TEXT("ms"), TEXT("ms"), &P.Slots.QMinReuseMs, 1, MAX_int32},
        {TEXT("SKILL.WMinReuseSec"), TEXT("ms"), TEXT("ms"), &P.Slots.WMinReuseMs, 1, MAX_int32},
        {TEXT("SKILL.EMinReuseSec"), TEXT("ms"), TEXT("ms"), &P.Slots.EMinReuseMs, 1, MAX_int32},
        {TEXT("SKILL.AceShapeScale"), TEXT("ratio"), TEXT("bp"), &P.Slots.AceShapeScaleBp, 10000, 100000},
        {TEXT("SKILL.AceWallStunSec"), TEXT("ms"), TEXT("ms"), &P.Slots.AceWallStunMs, 0, MAX_int32},
        {TEXT("SKILL.WallLengthCap"), TEXT("ratio"), TEXT("bp"), &P.Slots.WallLengthCapBp, 10000, 100000},
        {TEXT("SKILL.BlankScalePhysiquePerPoint"), TEXT("points"), TEXT("p2"), &P.Slots.PhysiquePerPointP2, 0, 1000000},
        {TEXT("SKILL.BlankScaleThickSkinPerPoint"), TEXT("points"), TEXT("p2"), &P.Slots.ThickSkinPerPointP2, 0, 1000000},
        {TEXT("SKILL.BlankScaleStrengthPerPoint"), TEXT("points"), TEXT("p2"), &P.Slots.StrengthPerPointP2, 0, 1000000},
        {TEXT("SKILL.BlankScaleBrainsPerPoint"), TEXT("points"), TEXT("p2"), &P.Slots.BrainsPerPointP2, 0, 1000000},
        {TEXT("SKILL.BlankScaleAgilityPerPoint"), TEXT("points"), TEXT("p2"), &P.Slots.AgilityPerPointP2, 0, 1000000},
        {TEXT("SKILL.KineticSpeedStepRatio"), TEXT("ratio"), TEXT("bp"), &P.Flight.KineticStepBp, 1, 10000},
        {TEXT("SKILL.KineticDamagePerStep"), TEXT("ratio"), TEXT("bp"), &P.Flight.KineticDamagePerStepBp, 0, 10000},
        {TEXT("SKILL.KineticPushPerStep"), TEXT("ratio"), TEXT("bp"), &P.Flight.KineticPushPerStepBp, 0, 10000},
        {TEXT("SKILL.FlightDamageCap"), TEXT("ratio"), TEXT("bp"), &P.Flight.FlightDamageCapBp, 0, 10000},
        {TEXT("SKILL.KineticPushCap"), TEXT("ratio"), TEXT("bp"), &P.Flight.KineticPushCapBp, 0, 10000},
        {TEXT("PRESENTATION.FlightHeavyBelowRatio"), TEXT("ratio"), TEXT("bp"), &P.Flight.HeavyBelowBp, 1, 10000},
        {TEXT("COMBAT.CommitProjectileSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.CommitProjectileMs, 0, MAX_int32},
        {TEXT("COMBAT.CommitGroundSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.CommitGroundMs, 0, MAX_int32},
        {TEXT("COMBAT.CommitLockSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.CommitLockMs, 0, MAX_int32},
        {TEXT("COMBAT.PinSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.PinMs, 0, MAX_int32},
        {TEXT("COMBAT.PinImpact"), TEXT("points"), TEXT("p2"), &P.Grammar.PinImpactP2, 0, MAX_int32},
        {TEXT("COMBAT.PinImpactADRatio"), TEXT("ratio"), TEXT("bp"), &P.Grammar.PinImpactADRatioBp, 0, 100000},
        {TEXT("COMBAT.PassivePushKeepFloor"), TEXT("ratio"), TEXT("bp"), &P.Grammar.PushKeepFloorBp, 1, 10000},
        {TEXT("COMBAT.WallReboundRatio"), TEXT("ratio"), TEXT("bp"), &P.Grammar.WallReboundBp, 0, 10000},
        {TEXT("COMBAT.BodyCarryRatio"), TEXT("ratio"), TEXT("bp"), &P.Grammar.BodyCarryBp, 0, 10000},
        {TEXT("COMBAT.WallRiseSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.WallRiseMs, 1, MAX_int32},
        {TEXT("COMBAT.TrapLaunchSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.TrapLaunchMs, 1, MAX_int32},
        {TEXT("COMBAT.DashWallStrikeADRatio"), TEXT("ratio"), TEXT("bp"), &P.Grammar.DashWallStrikeADRatioBp, 0, 100000},
        {TEXT("COMBAT.WallShoulderSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.WallShoulderMs, 1, MAX_int32},
        {TEXT("COMBAT.KnockEndSpeedRatio"), TEXT("ratio"), TEXT("bp"), &P.Grammar.KnockEndSpeedBp, 0, 10000},
        {TEXT("COMBAT.BoardEdgeOnRatio"), TEXT("ratio"), TEXT("bp"), &P.Grammar.BoardEdgeOnBp, 0, 10000},
        {TEXT("PRESENTATION.ThreatFarDim"), TEXT("ratio"), TEXT("bp"), &P.Grammar.ThreatFarDimBp, 0, 10000},
        {TEXT("COMBAT.PreInputCooldownTailSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.PreInputCooldownTailMs, 1, 449},
        {TEXT("COMBAT.PreInputControlTailSec"), TEXT("ms"), TEXT("ms"), &P.Grammar.PreInputControlTailMs, 1, 449},
        {TEXT("PRESENTATION.FlightFastRatio"), TEXT("ratio"), TEXT("bp"), &P.Flight.FastFromBp, 10000, MAX_int32},
        {TEXT("PRESENTATION.FlightSupersonicRatio"), TEXT("ratio"), TEXT("bp"), &P.Flight.SupersonicFromBp, 10000, MAX_int32},
        {TEXT("UNIT.BasicAttackWindupSec"), TEXT("ms"), TEXT("ms"), &P.BasicAttackWindupMs, 1, MAX_int64},
        {TEXT("CAPTURE.SpraySec"), TEXT("ms"), TEXT("ms"), &P.CaptureSprayMs, 1, MAX_int64},
        {TEXT("VISION.SightGraceSec"), TEXT("ms"), TEXT("ms"), &P.VisionSightGraceMs, 1, MAX_int64},
        {TEXT("VISION.UphillRadiusScale"), TEXT("ratio"), TEXT("bp"), &P.VisionRange.UphillRadiusBp, 1, 10000},
        {TEXT("VISION.DownhillRadiusScale"), TEXT("ratio"), TEXT("bp"), &P.VisionRange.DownhillRadiusBp, 10000, MAX_int32},
        {TEXT("SHOWDOWN.UnlockDelaySec"), TEXT("ms"), TEXT("ms"), &P.ShowdownUnlockDelayMs, 0, MAX_int32},
        {TEXT("SHOWDOWN.DurationSec"), TEXT("ms"), TEXT("ms"), &P.ShowdownDurationMs, 1, MAX_int32},
        {TEXT("TURF.CooldownSec"), TEXT("ms"), TEXT("ms"), &P.TurfCooldownMs, 1, MAX_int32},
        {TEXT("TURF.DeliverSec"), TEXT("ms"), TEXT("ms"), &P.TurfDeliverMs, 1, MAX_int32},
        {TEXT("TURF.EmblemLifeSec"), TEXT("ms"), TEXT("ms"), &P.TurfEmblemLifeMs, 1, MAX_int32},
        {TEXT("TURF.RespawnSec"), TEXT("ms"), TEXT("ms"), &P.TurfRespawnMs, 1, MAX_int32},
        {TEXT("TURF.MintShieldSec"), TEXT("ms"), TEXT("ms"), &P.TurfMintShieldMs, 1, MAX_int32},
        {TEXT("TURF.MintShieldMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &P.TurfMintShieldMaxHPBp, 1, 10000},
        {TEXT("REST.OpeningBuildSec"), TEXT("ms"), TEXT("ms"), &P.RestOpeningBuildMs, 1, MAX_int64},
        {TEXT("REST.BuildSec"), TEXT("ms"), TEXT("ms"), &P.RestBuildMs, 1, MAX_int64},
        {TEXT("REST.ReturnSec"), TEXT("ms"), TEXT("ms"), &P.RestReturnMs, 1, MAX_int64},
        {TEXT("REST.EntryReadyTimeoutSec"), TEXT("ms"), TEXT("ms"), &P.RestEntryReadyTimeoutMs, 1, MAX_int64},
        {TEXT("MATCH.WinnerMomentSec"), TEXT("ms"), TEXT("ms"), &P.WinnerMomentMs, 1, MAX_int32},
        {TEXT("LIFE.DisconnectSettleSec"), TEXT("ms"), TEXT("ms"), &P.DisconnectSettleMs, 1, MAX_int32},
        {TEXT("MATCH.RematchCountdownSec"), TEXT("ms"), TEXT("ms"), &P.RematchCountdownMs, 1, MAX_int32},
        {TEXT("MATCH.RematchExtendSec"), TEXT("ms"), TEXT("ms"), &P.RematchExtendMs, 1, MAX_int32},
        {TEXT("LIFE.ProtectionSec"), TEXT("ms"), TEXT("ms"), &P.ProtectionMs, 0, MAX_int64},
        {TEXT("SHOWDOWN.KillHealMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &P.ShowdownKillHealMaxHPBp, 1, 10000},
        {TEXT("SHOWDOWN.KillMomentum"), TEXT("momentum"), TEXT("p2"), &P.ShowdownKillMomentumP2, 1, MAX_int64},
        {TEXT("SHOWDOWN.OvertimeDailyRemainingSec"), TEXT("ms"), TEXT("ms"), &P.ShowdownOvertimeDailyRemainingMs, 1, MAX_int32},
        {TEXT("SHOWDOWN.EmblemPickupFloorSec"), TEXT("ms"), TEXT("ms"), &P.ShowdownEmblemPickupFloorMs, 1, MAX_int32},
        {TEXT("TURF.DeliverKillAdvanceSec"), TEXT("ms"), TEXT("ms"), &P.TurfDeliverKillAdvanceMs, 1, MAX_int32},
        {TEXT("COMBAT.DashCancelRecastSec"), TEXT("ms"), TEXT("ms"), &P.DashCancelRecastMs, 1, MAX_int32},
        {TEXT("PRESENTATION.ThreatHeavyDamageRatio"), TEXT("ratio"), TEXT("bp"), &P.ThreatHeavyDamageBp, 1, 10000},
        {TEXT("PRESENTATION.ThreatAreaDamageRatio"), TEXT("ratio"), TEXT("bp"), &P.ThreatAreaDamageBp, 1, 10000},
        {TEXT("REGEN.OutOfCombatDelaySec"), TEXT("ms"), TEXT("ms"), &P.OutOfCombatRegenDelayMs, 1, MAX_int64},
        {TEXT("REGEN.OutOfCombatMaxHPRatioPerSec"), TEXT("ratio"), TEXT("bp"), &P.OutOfCombatMaxHPRegenBp, 0, 10000},
        {TEXT("DORM.OutOfCombatDelaySec"), TEXT("ms"), TEXT("ms"), &P.DormRegenDelayMs, 1, MAX_int64},
        {TEXT("DORM.MaxHPRatioPerSec"), TEXT("ratio"), TEXT("bp"), &P.DormMaxHPRegenBp, 0, 10000},
        {TEXT("CAMP.ReturnDeadEndSec"), TEXT("ms"), TEXT("ms"), &P.CampReturnDeadEndMs, 1, MAX_int64},
        {TEXT("CAMP.GrowthHPRatioPerStage"), TEXT("ratio"), TEXT("bp"), &P.CampGrowthHPPerStageBp, 0, MAX_int64},
        {TEXT("CAMP.GrowthAttackRatioPerStage"), TEXT("ratio"), TEXT("bp"), &P.CampGrowthAttackPerStageBp, 0, MAX_int64},
        {TEXT("CAMP.GrowthResistPerStage"), TEXT("points"), TEXT("p2"), &P.CampGrowthResistPerStageP2, 0, MAX_int64},
        {TEXT("CAMP.GrowthRewardXPRatioPerStage"), TEXT("ratio"), TEXT("bp"), &P.CampGrowthRewardXPPerStageBp, 0, MAX_int64},
        {TEXT("CAMP.ThornsShare"), TEXT("ratio"), TEXT("bp"), &P.CampThornsShareBp, 0, 10000},
        {TEXT("CAMP.ThreatRiskyHPLoss"), TEXT("ratio"), TEXT("bp"), &P.CampThreatRiskyHPLossBp, 1, 10000},
        {TEXT("UNIT.BodySeparationSpeedRatio"), TEXT("ratio"), TEXT("bp"), &P.BodySeparationSpeedBp, 0, 10000},
        {TEXT("CAMP.ThreatCannotHPLoss"), TEXT("ratio"), TEXT("bp"), &P.CampThreatCannotHPLossBp, 1, 10000},
        {TEXT("CAMP.ClearHealMaxRatio"), TEXT("ratio"), TEXT("bp"), &P.CampClearHealMaxBp, 1, 10000},
        {TEXT("CAMP.ClearHealFlat"), TEXT("hp"), TEXT("p2"), &P.CampClearHealFlatP2, 1, MAX_int64},
        {TEXT("CAMP.ClearMomentum"), TEXT("momentum"), TEXT("p2"), &P.CampClearMomentumP2, 1, MAX_int64},
        {TEXT("CAMP.ClearOrbSec"), TEXT("ms"), TEXT("ms"), &P.CampClearOrbMs, 1, MAX_int64},
        {TEXT("RUNE.GroundSec"), TEXT("ms"), TEXT("ms"), &P.RuneGroundMs, 1, MAX_int32},
        {TEXT("RUNE.LowDrop"), TEXT("ratio"), TEXT("bp"), &P.RuneLowDropBp, 1, 10000},
        {TEXT("RUNE.MidDrop"), TEXT("ratio"), TEXT("bp"), &P.RuneMidDropBp, 1, 10000},
        {TEXT("RUNE.HighDrop"), TEXT("ratio"), TEXT("bp"), &P.RuneHighDropBp, 1, 10000},
        {TEXT("RUNE.UpperDrop"), TEXT("ratio"), TEXT("bp"), &P.RuneUpperDropBp, 1, 10000},
        {TEXT("RUNE.EliteDrop"), TEXT("ratio"), TEXT("bp"), &P.RuneEliteDropBp, 1, 10000},
        {TEXT("RUNE.AncientDrop"), TEXT("ratio"), TEXT("bp"), &P.RuneAncientDropBp, 1, 10000},
        {TEXT("RUNE.SpeedWeight"), TEXT("ratio"), TEXT("bp"), &P.RuneSpeedWeightBp, 1, 10000},
        {TEXT("RUNE.ArcaneWeight"), TEXT("ratio"), TEXT("bp"), &P.RuneArcaneWeightBp, 1, 10000},
        {TEXT("RUNE.StealthWeight"), TEXT("ratio"), TEXT("bp"), &P.RuneStealthWeightBp, 1, 10000},
        {TEXT("RUNE.ShieldWeight"), TEXT("ratio"), TEXT("bp"), &P.RuneShieldWeightBp, 1, 10000},
        {TEXT("RUNE.DamageWeight"), TEXT("ratio"), TEXT("bp"), &P.RuneDamageWeightBp, 1, 10000},
        {TEXT("RUNE.SpeedSec"), TEXT("ms"), TEXT("ms"), &P.RuneSpeedMs, 1, MAX_int32},
        {TEXT("RUNE.ArcaneSec"), TEXT("ms"), TEXT("ms"), &P.RuneArcaneMs, 1, MAX_int32},
        {TEXT("RUNE.StealthSec"), TEXT("ms"), TEXT("ms"), &P.RuneStealthMs, 1, MAX_int32},
        {TEXT("RUNE.ShieldSec"), TEXT("ms"), TEXT("ms"), &P.RuneShieldMs, 1, MAX_int32},
        {TEXT("RUNE.DamageSec"), TEXT("ms"), TEXT("ms"), &P.RuneDamageMs, 1, MAX_int32},
        {TEXT("RUNE.SpeedBonus"), TEXT("ratio"), TEXT("bp"), &P.RuneSpeedBonusBp, 1, 10000},
        {TEXT("RUNE.ArcaneCut"), TEXT("ratio"), TEXT("bp"), &P.RuneArcaneCutBp, 1, 9999},
        {TEXT("RUNE.ShieldMaxHP"), TEXT("ratio"), TEXT("bp"), &P.RuneShieldMaxHPBp, 1, 10000},
        {TEXT("RUNE.DamageBaseAD"), TEXT("ratio"), TEXT("bp"), &P.RuneDamageBaseADBp, 1, 10000},
        {TEXT("RUNE.DamageSpellAmp"), TEXT("ratio"), TEXT("bp"), &P.RuneDamageSpellAmpBp, 1, 10000},
        {TEXT("AIRDROP.ExpireSec"), TEXT("ms"), TEXT("ms"), &P.AirdropExpireMs, 1, MAX_int64},
        {TEXT("AIRDROP.AnnounceLeadSec"), TEXT("ms"), TEXT("ms"), &P.AirdropAnnounceLeadMs, 1, MAX_int64},
        {TEXT("AIRDROP.HealMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AirdropHealMaxHPBp, 1, 10000},
        {TEXT("AIRDROP.MoveSpeedRatio"), TEXT("ratio"), TEXT("bp"), &P.AirdropMoveSpeedBp, 1, 10000},
        {TEXT("AIRDROP.MoveSpeedSec"), TEXT("ms"), TEXT("ms"), &P.AirdropMoveSpeedMs, 1, MAX_int64},
        {TEXT("CAMPMARK.RevealSec"), TEXT("ms"), TEXT("ms"), &P.CampMarkRevealMs, 1, MAX_int64},
        {TEXT("COMMISSION.MidRewardRatio"), TEXT("ratio"), TEXT("bp"), &P.CommissionMidRewardBp, 1, 10000},
        {TEXT("LEADER.RefreshSec"), TEXT("ms"), TEXT("ms"), &P.LeaderRefreshMs, 1, MAX_int64},
        {TEXT("LEADER.SurvivalPointSec"), TEXT("ms"), TEXT("ms"), &P.LeaderSurvivalPointMs, 1, MAX_int64},
        {TEXT("REWARD.AssistWindowSec"), TEXT("ms"), TEXT("ms"), &P.AssistWindowMs, 1, MAX_int64},
        {TEXT("REWARD.AssistXPRatio"), TEXT("ratio"), TEXT("bp"), &P.AssistXPRatioBp, 1, 10000},
        {TEXT("REWARD.LevelGapXPStep"), TEXT("ratio"), TEXT("bp"), &P.LevelGapXPStepBp, 0, 10000},
        {TEXT("REWARD.LevelGapXPMin"), TEXT("ratio"), TEXT("bp"), &P.LevelGapXPMinBp, 1, 10000},
        {TEXT("REWARD.LevelGapXPMax"), TEXT("ratio"), TEXT("bp"), &P.LevelGapXPMaxBp, 10000, MAX_int64},
        {TEXT("GROWTH.BuildSafeWindowSec"), TEXT("ms"), TEXT("ms"), &P.BuildSafeWindowMs, 1, MAX_int64},
        {TEXT("AI.RetreatHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.RetreatHPBp, 0, 10000},
        {TEXT("AI.ResumeFarmHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.ResumeFarmHPBp, 0, 10000},
        {TEXT("AI.HighCampEntryHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.HighCampEntryHPBp, 0, 10000},
        {TEXT("AI.HighCampReserveHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.HighCampReserveHPBp, 0, 10000},
        {TEXT("AI.LowCampReserveHPRatio"), TEXT("ratio"), TEXT("bp"), &P.AI.LowCampReserveHPBp, 0, 10000},
        {TEXT("AI.CaptureReactionBudgetSec"), TEXT("ms"), TEXT("ms"), &P.AI.CaptureReactionBudgetMs, 1, MAX_int64},
        {TEXT("AI.DecisionIntervalSec"), TEXT("ms"), TEXT("ms"), &P.AI.DecisionIntervalMs, 1, MAX_int64},
        {TEXT("AI.RetryPolicy.InitialBackoffSec"), TEXT("ms"), TEXT("ms"), &P.AI.RetryInitialBackoffMs, 1, MAX_int64},
        {TEXT("AI.RetryPolicy.MaxBackoffSec"), TEXT("ms"), TEXT("ms"), &P.AI.RetryMaxBackoffMs, 1, MAX_int64},
        {TEXT("AI.ExploreRevisitIntervalSec"), TEXT("ms"), TEXT("ms"), &P.AI.ExploreRevisitIntervalMs, 1, MAX_int64},
        {TEXT("AI.EngagementBudgetSec"), TEXT("ms"), TEXT("ms"), &P.AI.EngagementBudgetMs, 1, MAX_int64},
        {TEXT("COMBAT.BreachPerStack"), TEXT("points"), TEXT("p2"), &P.BreachPerStackP2, 1, MAX_int64},
        {TEXT("COMBAT.BreachResistRatio"), TEXT("ratio"), TEXT("bp"), &P.BreachResistRatioBp, 0, 10000},
        {TEXT("STAT.MaxHP.LevelAmpPerLevel"), TEXT("ratio"), TEXT("bp"), &P.MaxHPLevelAmpBp, 0, 10000},
        {TEXT("CARDS.SkillScaleStrengthAD"), TEXT("ratio"), TEXT("bp"), &P.Cards.SkillScaleStrengthADBp, 0, 100000},
        {TEXT("CARDS.SkillScaleBrainsAP"), TEXT("ratio"), TEXT("bp"), &P.Cards.SkillScaleBrainsAPBp, 0, 100000},
        {TEXT("CARDS.SkillScalePhysiqueMaxHP"), TEXT("ratio"), TEXT("bp"), &P.Cards.SkillScalePhysiqueMaxHPBp, 0, 10000},
        {TEXT("CARDS.SkillScaleThickSkinResist"), TEXT("ratio"), TEXT("bp"), &P.Cards.SkillScaleThickSkinResistBp, 0, 100000},
        {TEXT("CARDS.SkillScaleAgilityAttackSpeed"), TEXT("points"), TEXT("p2"), &P.Cards.SkillScaleAgilityP2, 0, 1000000},
        {TEXT("CARDS.BasicScaleStrengthAD"), TEXT("ratio"), TEXT("bp"), &P.Cards.BasicScaleStrengthADBp, 0, 100000},
        {TEXT("CARDS.BasicScaleBrainsAP"), TEXT("ratio"), TEXT("bp"), &P.Cards.BasicScaleBrainsAPBp, 0, 100000},
        {TEXT("CARDS.BasicScalePhysiqueMaxHP"), TEXT("ratio"), TEXT("bp"), &P.Cards.BasicScalePhysiqueMaxHPBp, 0, 10000},
        {TEXT("CARDS.BasicScaleThickSkinResist"), TEXT("ratio"), TEXT("bp"), &P.Cards.BasicScaleThickSkinResistBp, 0, 100000},
        {TEXT("CARDS.BasicScaleAgilityAttackSpeed"), TEXT("points"), TEXT("p2"), &P.Cards.BasicScaleAgilityP2, 0, 1000000},
        {TEXT("CARDS.MalletHandsShare"), TEXT("ratio"), TEXT("bp"), &P.Cards.MalletHandsShareBp, 0, 10000},
        {TEXT("CARDS.DuplicateCopyShare"), TEXT("ratio"), TEXT("bp"), &P.Cards.DuplicateCopyShareBp, 1, 10000},
        {TEXT("CARDS.GrowthRateBonus"), TEXT("ratio"), TEXT("bp"), &P.Cards.GrowthRateBonusBp, 0, 100000},
        {TEXT("CARDS.GrowthDeathLoss"), TEXT("ratio"), TEXT("bp"), &P.Cards.GrowthDeathLossBp, 0, 10000},
        {TEXT("CARDS.GrowthPeakKeep"), TEXT("ratio"), TEXT("bp"), &P.Cards.GrowthPeakKeepBp, 0, 10000},
        {TEXT("CARDS.StanceCounterSlow"), TEXT("ratio"), TEXT("bp"), &P.Cards.StanceCounterSlowBp, 1, 9999},
        {TEXT("CARDS.StanceCounterSlowSec"), TEXT("ms"), TEXT("ms"), &P.Cards.StanceCounterSlowMs, 1, MAX_int64},
        {TEXT("COMBAT.BreachSec"), TEXT("ms"), TEXT("ms"), &P.BreachMs, 1, MAX_int64},
        {TEXT("COMBAT.BurnPerSec"), TEXT("points"), TEXT("p2"), &P.BurnPerSecP2, 0, MAX_int64},
        {TEXT("COMBAT.BurnAPRatioPerSec"), TEXT("ratio"), TEXT("bp"), &P.BurnAPRatioBp, 0, 10000},
        {TEXT("COMBAT.BurnTickSec"), TEXT("ms"), TEXT("ms"), &P.BurnTickMs, 1, MAX_int64},
        {TEXT("COMBAT.BurnSec"), TEXT("ms"), TEXT("ms"), &P.BurnMs, 1, MAX_int64},
        // Stat milestones (GROWTH.MilestoneTier<n>Points, MILESTONE.*).
        {TEXT("MILESTONE.StockpileShieldMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.StockpileShieldMaxHPBp, 1, 10000},
        {TEXT("MILESTONE.DamagedMomentumRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.DamagedMomentumBp, 1, 10000},
        {TEXT("MILESTONE.DamagedMomentumIntervalSec"), TEXT("ms"), TEXT("ms"), &P.Milestone.DamagedMomentumIntervalMs, 1, MAX_int64},
        {TEXT("MILESTONE.FinisherHPRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.FinisherHPBp, 1, 9999},
        {TEXT("MILESTONE.ScoutRefreshSec"), TEXT("ms"), TEXT("ms"), &P.Milestone.ScoutRefreshMs, 1, MAX_int64},
        {TEXT("MILESTONE.LeashRegainRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.LeashRegainBp, 0, 9999},
        {TEXT("MILESTONE.ReclaimSec"), TEXT("ms"), TEXT("ms"), &P.Milestone.ReclaimMs, 1, MAX_int64},
        {TEXT("MILESTONE.LayersCapBaseRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.LayersCapBaseBp, 1, 10000},
        {TEXT("MILESTONE.LayersCapPerResistRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.LayersCapPerResistBp, 0, 10000},
        {TEXT("MILESTONE.LayersCapMaxRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.LayersCapMaxBp, 1, 10000},
        {TEXT("MILESTONE.InstallmentSecPerMomentum"), TEXT("ms"), TEXT("ms"), &P.Milestone.InstallmentMsPerMomentum, 1, 60000},
        {TEXT("MILESTONE.MileageCooldownCutSec"), TEXT("ms"), TEXT("ms"), &P.Milestone.MileageCooldownCutMs, 1, MAX_int64},
        {TEXT("MILESTONE.TakeoverSprayRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.TakeoverSprayBp, 1, 10000},
        {TEXT("MILESTONE.HoldShieldMaxHPRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.HoldShieldMaxHPBp, 1, 10000},
        {TEXT("MILESTONE.PickpocketWindowSec"), TEXT("ms"), TEXT("ms"), &P.Milestone.PickpocketWindowMs, 1, MAX_int64},
        {TEXT("MILESTONE.PickpocketRegrabSec"), TEXT("ms"), TEXT("ms"), &P.Milestone.PickpocketRegrabMs, 1, MAX_int64},
        {TEXT("MILESTONE.GhostDelaySec"), TEXT("ms"), TEXT("ms"), &P.Milestone.GhostDelayMs, 1, MAX_int64},
        {TEXT("MILESTONE.AgilityTier2AttackSpeedRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.AgilityTier2AttackSpeedBp, 0, 10000},
        {TEXT("MILESTONE.AgilityTier3AttackSpeedRatio"), TEXT("ratio"), TEXT("bp"), &P.Milestone.AgilityTier3AttackSpeedBp, 0, 10000},
        // #198 elements and reactions (CONTENT_AND_BALANCE §4.4).
        {TEXT("COMBAT.WetSec"), TEXT("ms"), TEXT("ms"), &P.WetMs, 1, MAX_int64},
        {TEXT("COMBAT.WetSlow"), TEXT("ratio"), TEXT("bp"), &P.WetSlowBp, 1, 9999},
        {TEXT("COMBAT.ReactionBase"), TEXT("points"), TEXT("p2"), &P.ReactionBaseP2, 0, MAX_int64},
        {TEXT("COMBAT.ReactionPerLevel"), TEXT("points"), TEXT("p2"), &P.ReactionPerLevelP2, 0, MAX_int64},
        {TEXT("COMBAT.ReactionAPRatio"), TEXT("ratio"), TEXT("bp"), &P.ReactionAPRatioBp, 0, MAX_int64},
        {TEXT("COMBAT.ReactionLockSec"), TEXT("ms"), TEXT("ms"), &P.ReactionLockMs, 1, MAX_int64},
        {TEXT("COMBAT.FogSec"), TEXT("ms"), TEXT("ms"), &P.FogMs, 1, MAX_int64},
        {TEXT("COMBAT.FogIntervalSec"), TEXT("ms"), TEXT("ms"), &P.FogIntervalMs, 1, MAX_int64},
        {TEXT("COMBAT.ConductSlow"), TEXT("ratio"), TEXT("bp"), &P.ConductSlowBp, 1, 9999},
        {TEXT("COMBAT.ConductSlowSec"), TEXT("ms"), TEXT("ms"), &P.ConductSlowMs, 1, MAX_int64},
    };
    for (const auto& Field : Fixed)
    {
        if (!F.Fixed(Field.Key, Field.Unit, Field.Storage, *Field.Out, Field.Min, Field.Max))
        {
            return false;
        }
    }
    // #198 outer §5: the approved airdrop landing instants (at most the room's six drops).
    const TArray<FValue>* Lands = nullptr;
    const FString LandPath = F.Path + TEXT(".AIRDROP.LandSec");
    if (!Array(F.Take(TEXT("AIRDROP.LandSec")), Lands, Check, LandPath, 1, 6))
    {
        return false;
    }
    P.AirdropLandMs.Reset();
    for (int32 Index = 0; Index < Lands->Num(); ++Index)
    {
        FFields Land(Check, (*Lands)[Index], FString::Printf(TEXT("%s[%d]"), *LandPath, Index));
        int64 LandMs = 0;
        if (!Land.Literal(TEXT("unit"), TEXT("ms")) || !Land.Int(TEXT("ms"), LandMs, 1) || !Land.Done())
        {
            return false;
        }
        P.AirdropLandMs.Add(LandMs);
    }
    struct FCmField { const TCHAR* Key; FLDDemoRational* Out; };
    for (const auto& Field : {
        FCmField{TEXT("UNIT.CollisionRadiusCm"), &P.CollisionRadiusCm},
        {TEXT("VISION.RadiusCm"), &P.VisionRadiusCm},
        {TEXT("VISION.FullHeightCm"), &P.VisionRange.FullHeightCm},
        {TEXT("CAPTURE.RadiusCm"), &P.CaptureRadiusCm}, {TEXT("CAMP.ResetArrivalRadiusCm"), &P.CampResetArrivalRadiusCm},
        {TEXT("DORM.RadiusCm"), &P.DormRadiusCm}, {TEXT("AIRDROP.PickupRadiusCm"), &P.AirdropPickupRadiusCm},
        {TEXT("LEADER.CircleRadiusCm"), &P.LeaderCircleRadiusCm}, {TEXT("LEADER.CircleMaxOffsetCm"), &P.LeaderCircleMaxOffsetCm},
        {TEXT("COMBAT.FogRadiusCm"), &P.FogRadiusCm},
        {TEXT("COMBAT.ConductRadiusCm"), &P.ConductRadiusCm}, {TEXT("COMBAT.OverloadRadiusCm"), &P.OverloadRadiusCm},
        {TEXT("COMBAT.BagKickCm"), &P.BagKickCm},
        {TEXT("CAMP.ClearOrbRadiusCm"), &P.CampClearOrbRadiusCm},
        {TEXT("FIELD.SpawnSeparationCm"), &P.FieldSpawnSeparationCm},
        {TEXT("FIELD.SpawnCaptureDistanceCm"), &P.FieldSpawnCaptureDistanceCm},
        {TEXT("FIELD.SpawnPatrolMarginCm"), &P.FieldSpawnPatrolMarginCm},
        {TEXT("FIELD.MapRecoverySeparationCm"), &P.FieldMapRecoverySeparationCm},
        {TEXT("FIELD.MapRecoverySightCm"), &P.FieldMapRecoverySightCm},
        {TEXT("AIRDROP.FieldClearanceCm"), &P.AirdropFieldClearanceCm},
        {TEXT("AIRDROP.FieldSeparationCm"), &P.AirdropFieldSeparationCm},
        {TEXT("PRESENTATION.ThreatWideAreaRadiusCm"), &P.ThreatWideAreaRadiusCm}, {TEXT("PRESENTATION.ThreatDisplaceCm"), &P.ThreatDisplaceCm},
        {TEXT("PRESENTATION.ThreatFarCm"), &P.Grammar.ThreatFarCm}, {TEXT("PRESENTATION.ThreatFrameLiftCm"), &P.Grammar.ThreatFrameLiftCm},
        {TEXT("COMBAT.PinMinRemainingCm"), &P.Grammar.PinMinRemainingCm}, {TEXT("COMBAT.CommitDisplaceCm"), &P.Grammar.CommitDisplaceCm},
        {TEXT("COMBAT.TrapLaunchCm"), &P.Grammar.TrapLaunchCm},
        {TEXT("TURF.DeliveryRadiusCm"), &P.TurfDeliveryRadiusCm}, {TEXT("TURF.PickupRadiusCm"), &P.TurfPickupRadiusCm},
        {TEXT("SHOWDOWN.RespawnGateThreatCm"), &P.ShowdownRespawnGateThreatCm}, {TEXT("SHOWDOWN.RespawnGateGuardCm"), &P.ShowdownRespawnGateGuardCm},
        {TEXT("MILESTONE.MileageDistanceCm"), &P.Milestone.MileageDistanceCm}})
    {
        if (!F.Fraction(Field.Key, TEXT("cm"), *Field.Out, true))
        {
            return false;
        }
    }
    if (!F.Fraction(TEXT("VISION.NeutralHeightCm"), TEXT("cm"), P.VisionRange.NeutralHeightCm, false))
    {
        return false;
    }
    struct FCountField { const TCHAR* Key; int64* Out; int64 Min; int64 Max = MAX_int64; };
    for (const auto& Field : {
        FCountField{TEXT("XP.BaseToNext"), &P.XPBaseToNext, 1}, {TEXT("XP.IncreasePerLevel"), &P.XPIncreasePerLevel, 0},
        {TEXT("XP.SteepFromLevel"), &P.XPSteepFromLevel, 2}, {TEXT("XP.SteepExtraPerLevel"), &P.XPSteepExtraPerLevel, 0},
        {TEXT("XP.TailFromLevel"), &P.XPTailFromLevel, 2}, {TEXT("XP.TailExtraPerLevel"), &P.XPTailExtraPerLevel, 0},
        {TEXT("TURF.WinScore"), &P.TurfWinScore, 1, 9},
        {TEXT("TURF.SprayPoints"), &P.TurfSprayPoints, 1, 9}, {TEXT("TURF.SprayPointCap"), &P.TurfSprayPointCap, 1, 9},
        {TEXT("SHOWDOWN.KillPoints"), &P.ShowdownKillPoints, 0, MAX_int32}, {TEXT("SHOWDOWN.RespawnGateKeepCount"), &P.ShowdownRespawnGateKeepCount, 1, 64},
        {TEXT("REWARD.PlayerXP.Base"), &P.PlayerXPBase, 0}, {TEXT("REWARD.PlayerXP.PerLevel"), &P.PlayerXPPerLevel, 0}, {TEXT("REWARD.BountyXP"), &P.BountyXP, 0}, {TEXT("REWARD.BountyCardOffer"), &P.BountyCardOffer, 1},
        {TEXT("REWARD.BountyPoints"), &P.BountyPoints, 0}, {TEXT("REWARD.AssistPoints"), &P.AssistPoints, 0},
        // The per-segment kill counter is a uint8.
        {TEXT("REWARD.KillPointsPerSegment"), &P.KillPointsPerSegment, 0, MAX_uint8 - 1}, {TEXT("REWARD.BossStatPoints"), &P.BossStatPoints, 1, MAX_int32},
        {TEXT("AI.RetryPolicy.MaxAttempts"), &P.AI.RetryMaxAttempts, 1},
        {TEXT("CAMP.ReturnDeadEndPlans"), &P.CampReturnDeadEndPlans, 1},
        // Keep the deployment and the map pickup sampler bounded.
        {TEXT("FIELD.SpawnPoolMin"), &P.FieldSpawnPoolMin, 1, 48},
        {TEXT("RUNE.MapCount"), &P.RuneMapCount, 1, 48},
        {TEXT("FIELD.MapRecoveryCount"), &P.FieldMapRecoveryCount, 1, 48},
        {TEXT("CAMP.GrowthStagesPerSegment"), &P.CampGrowthStagesPerSegment, 1},
        {TEXT("CAMP.GrowthMaxStage"), &P.CampGrowthMaxStage, 1},
        {TEXT("CAMP.MidCards"), &P.CampMidCards, 0, LDCampGrowth::MaxCards}, {TEXT("CAMP.UpperCards"), &P.CampUpperCards, 0, LDCampGrowth::MaxCards},
        {TEXT("CAMP.HighCards"), &P.CampHighCards, 0, LDCampGrowth::MaxCards}, {TEXT("CAMP.EliteCards"), &P.CampEliteCards, 0, LDCampGrowth::MaxCards},
        {TEXT("CAMP.AncientCards"), &P.CampAncientCards, 0, LDCampGrowth::MaxCards},
        {TEXT("CAMP.CardBaseLevel"), &P.CampCardBaseLevel, 1, LDCampGrowth::MaxCardLevel},
        {TEXT("CAMP.CardLevelsPerStage"), &P.CampCardLevelsPerStage, 0, LDCampGrowth::MaxCardLevel},
        {TEXT("CAMP.UpperOpenSegment"), &P.CampUpperOpenSegment, 1, FLDTimelineParameters::TimedSegments},
        {TEXT("CAMP.EliteOpenSegment"), &P.CampEliteOpenSegment, 1, FLDTimelineParameters::TimedSegments},
        {TEXT("CAMP.AncientOpenSegment"), &P.CampAncientOpenSegment, 1, FLDTimelineParameters::TimedSegments},
        {TEXT("AIRDROP.RewardXP"), &P.AirdropRewardXP, 1}, {TEXT("AIRDROP.RewardPoints"), &P.AirdropRewardPoints, 1},
        {TEXT("CAMPMARK.HighPoints"), &P.CampMarkHighPoints, 1}, {TEXT("CAMPMARK.ElitePoints"), &P.CampMarkElitePoints, 1},
        {TEXT("COMMISSION.FirstSegment"), &P.CommissionFirstSegment, 1, FLDTimelineParameters::TimedSegments},
        {TEXT("COMMISSION.BaseXP"), &P.CommissionBaseXP, 1},
        {TEXT("LEADER.MinLevel"), &P.LeaderMinLevel, 1},
        {TEXT("COMBAT.BreachMaxStacks"), &P.BreachMaxStacks, 1}, {TEXT("COMBAT.BurnMaxStacks"), &P.BurnMaxStacks, 1},
        {TEXT("GROWTH.OpeningPoints"), &P.OpeningPoints, 1}, {TEXT("GROWTH.PointsPerLevel"), &P.PointsPerLevel, 1},
        {TEXT("GROWTH.MaxLevelPointsXP"), &P.MaxLevelPointsXP, 1}, {TEXT("GROWTH.MaxLevelPoints"), &P.MaxLevelPoints, 1},
        {TEXT("GROWTH.MilestoneTier1Points"), &P.Milestone.Tier1Points, 1}, {TEXT("GROWTH.MilestoneTier2Points"), &P.Milestone.Tier2Points, 1},
        {TEXT("GROWTH.MilestoneTier3Points"), &P.Milestone.Tier3Points, 1}, {TEXT("MILESTONE.PickpocketStacks"), &P.Milestone.PickpocketStacks, 2, 9},
        {TEXT("COMBAT.OverloadBreachStacks"), &P.OverloadBreachStacks, 1},
        {TEXT("AI.CardVocabScore"), &P.AI.CardVocabScore, 1}, {TEXT("AI.RecipeScore"), &P.AI.RecipeScore, 1},
        {TEXT("AI.RecipeCompleteScore"), &P.AI.RecipeCompleteScore, 0},
        {TEXT("AI.BreakoutCardScore"), &P.AI.BreakoutCardScore, 1},
        {TEXT("AI.LeaderHuntMaxLevelGap"), &P.AI.LeaderHuntMaxLevelGap, 0}})
    {
        if (!F.Int(Field.Key, *Field.Out, Field.Min, Field.Max))
        {
            return false;
        }
    }
    // Spec §3.12 card supply and §3.8 chain guard (small counts).
    for (const auto& Field : {
        TPair<const TCHAR*, int32*>(TEXT("CARDS.CapacityBase"), &P.Cards.CapacityBase), {TEXT("CARDS.LevelsPerSlot"), &P.Cards.LevelsPerSlot},
        {TEXT("CARDS.OfferSize"), &P.Cards.OfferSize}, {TEXT("CARDS.FreeRerolls"), &P.Cards.FreeRerolls},
        {TEXT("CARDS.RerollsPerRest"), &P.Cards.RerollsPerRest},
        {TEXT("CHAIN.MaxDepth"), &P.ChainMaxDepth},
        {TEXT("CHAIN.MaxEffectsPerStep"), &P.ChainMaxEffectsPerStep}, {TEXT("CHAIN.MinKeySteps"), &P.ChainMinKeySteps},
        {TEXT("CARDS.SkipPoints"), &P.Cards.SkipPoints}, {TEXT("CARDS.OfferEveryLevels"), &P.Cards.OfferEveryLevels},
        {TEXT("CARDS.RerollWeightFade"), &P.Cards.RerollWeightFade},
        {TEXT("CARDS.SellPoints"), &P.Cards.SellPoints}, {TEXT("CARDS.HitGrowthContenderProgress"), &P.Cards.HitGrowthContenderProgress},
        {TEXT("CARDS.HitGrowthMonsterProgress"), &P.Cards.HitGrowthMonsterProgress},
        {TEXT("REST.BuildOffers"), &P.Cards.RestBuildOffers}, {TEXT("REST.MechanismOffers"), &P.Cards.RestMechanismOffers},
        {TEXT("SHOP.CardSlots"), &P.Shop.CardSlots}, {TEXT("SHOP.VocabCardSlots"), &P.Shop.VocabCardSlots},
        {TEXT("SHOP.SkillPointMaxPerMatch"), &P.Shop.SkillPointMaxPerMatch}})
    {
        const bool bMayBeZero = FCString::Strcmp(Field.Key, TEXT("CARDS.FreeRerolls")) == 0
            || FCString::Strcmp(Field.Key, TEXT("CARDS.RerollsPerRest")) == 0;
        // The chain guard's per-step budget is a fan-out ceiling, not a small card count.
        const int32 Max = FCString::Strcmp(Field.Key, TEXT("CHAIN.MaxEffectsPerStep")) == 0 ? 4096 : 64;
        if (!F.SmallInt(Field.Key, *Field.Value, bMayBeZero ? 0 : 1, Max))
        {
            return false;
        }
    }
    if (!F.Fixed(TEXT("CARDS.VocabWeight"), TEXT("ratio"), TEXT("bp"), P.Cards.VocabWeightBp, 10000, 640000)
        || !F.Fixed(TEXT("CARDS.OfferScoreWeight"), TEXT("ratio"), TEXT("bp"), P.Cards.OfferScoreWeightBp, 0, 640000)
        || !F.Fixed(TEXT("SHOP.VocabWeight"), TEXT("ratio"), TEXT("bp"), P.Shop.VocabWeightBp, 10000, 640000)
        || !MsArray(F, TEXT("MATCH.FieldSegmentSec"), FLDTimelineParameters::TimedSegments, P.FieldSegmentsMs, Check)
        || !Check.Require(P.FieldSegmentsMs.Num() == FLDTimelineParameters::TimedSegments
            && LDPacing::TimedFieldMs(P) > 0, F.Path, TEXT("MATCH.FieldSegmentSec lists one length per timed field segment"))
        || !MsArray(F, TEXT("SHOWDOWN.SprayRatchetSec"), 2, P.ShowdownSprayRatchetMs, Check)
        || !Check.Require(P.ShowdownSprayRatchetMs.Num() == 2
            && P.ShowdownSprayRatchetMs[0] < P.ShowdownSprayRatchetMs[1] && P.ShowdownSprayRatchetMs[1] < P.CaptureSprayMs
            && P.XPSteepFromLevel <= LDDemoProgression::MaxLevel
            && P.XPTailFromLevel <= LDDemoProgression::MaxLevel
            && 0 < P.Milestone.Tier1Points && P.Milestone.Tier1Points < P.Milestone.Tier2Points
            && P.Milestone.Tier2Points < P.Milestone.Tier3Points
            && P.Milestone.LayersCapBaseBp <= P.Milestone.LayersCapMaxBp, F.Path,
            TEXT("turf progress floors, XP steep threshold, milestone thresholds or layered-shield cap are out of bounds"))
        || !F.Fixed(TEXT("CHAIN.EndSec"), TEXT("ms"), TEXT("ms"), P.ChainEndMs, 1, 600000)
        || !F.Fixed(TEXT("CARDS.IdleCarrySec"), TEXT("ms"), TEXT("ms"), P.Cards.IdleCarryMs, 1, 600000)
        || !F.Fixed(TEXT("CARDS.FistSkillShare"), TEXT("ratio"), TEXT("bp"), P.Cards.FistSkillShareBp, 1, 10000)
        || !F.Fixed(TEXT("CARDS.FistSkillCooldownSec"), TEXT("ms"), TEXT("ms"), P.Cards.FistSkillCooldownMs, 1, 600000)) { return false; }
    // Spec §3.13 shop prices in stat points (the first refresh of a rest may be free).
    for (const auto& Field : {
        TPair<const TCHAR*, int32*>(TEXT("SHOP.CardPrice"), &P.Shop.CardPrice),
        {TEXT("SHOP.RefreshPrice"), &P.Shop.RefreshPrice}, {TEXT("SHOP.RefreshStep"), &P.Shop.RefreshStep},
        {TEXT("SHOP.SkillPointPrice"), &P.Shop.SkillPointPrice}})
    {
        const bool bMayBeZero = FCString::Strcmp(Field.Key, TEXT("SHOP.RefreshPrice")) == 0;
        if (!F.SmallInt(Field.Key, *Field.Value, bMayBeZero ? 0 : 1, 10000)) { return false; }
    }
    if (!Check.Require(P.Shop.VocabCardSlots <= P.Shop.CardSlots && P.Shop.CardSlots <= 8, TEXT("SHOP.CardSlots"),
            TEXT("the weighted card slots are some of the card slots and the shelf holds at most eight")))
    {
        return false;
    }
    if (!Check.Require(P.VisionRange.IsValid(),F.Path,TEXT("vision height thresholds and radius scales must form a valid range"))) { return false; }
    if (!PacingParameters(F, P, Check) || !EconomyParameters(F, P, Check) || !MatchLoopParameters(F, P, Check) || !BrawlParameters(F, P, Check)
        || !ChaseParameters(F, P, Check) || !FinalAIParameters(F, P, Check)) { return false; }
    FLDShowdownParameters Showdown;
    FString ShowdownError;
    if (!FLDShowdownParameters::FromContent(P, Showdown, ShowdownError))
    { return Check.Require(false, F.Path, *ShowdownError); }
    if (!Check.Require(P.BreachMaxStacks <= 10 && P.BurnMaxStacks <= 10 && P.BurnTickMs <= P.BurnMs, F.Path,
        TEXT("keyword stacks are capped at ten and a burn ticks inside its duration"))
        || !Check.Require(P.OverloadBreachStacks <= P.BreachMaxStacks && P.FogIntervalMs <= P.FogMs
            && P.FogRadiusCm.Numerator > 0 && P.ConductRadiusCm.Numerator > 0
            && P.OverloadRadiusCm.Numerator > 0, F.Path,
            TEXT("element reactions need positive radii, overload stacks within the breach cap and fog pulses inside the fog"))
        || !Check.Require(P.BagKickCm.Numerator > 0, F.Path, TEXT("a kicked bag slides a positive distance"))
        || !Check.Require(P.Flight.SupersonicFromBp > P.Flight.FastFromBp, F.Path,
            TEXT("a supersonic flight look starts above the fast one")))
    {
        return false;
    }
    return F.Done();
}

bool Formulas(const FValue& Value, FLDDemoFormulas& Out, FCheck& Check)
{
    FFields F(Check, Value, TEXT("content.formulas"));
    struct FEntry { const TCHAR* Key; const TCHAR* Name; ELDDemoFormula Expected; ELDDemoFormula* Out; };
#define DEMO_FORMULA(Key, Rule) {TEXT(#Key), TEXT(#Rule), ELDDemoFormula::Rule, &Out.Key}
    const FEntry Entries[] =
    {
        DEMO_FORMULA(StatProjection, AddFlatThenAdditivePercent),
        DEMO_FORMULA(Resistance, PointsOverScalePlusPoints), DEMO_FORMULA(Crit, OncePerPrimaryAttack),
        DEMO_FORMULA(Damage, FloorP2ThenShieldThenHP), DEMO_FORMULA(AttackSpeed, BaseTimesAdditiveRatio),
        DEMO_FORMULA(MoveSpeed, BaseTimesAdditiveRatio), DEMO_FORMULA(AttackRange, BasePlusFlat),
        DEMO_FORMULA(AttackMoveAcquireRadius, MinVisionTwiceAttackRange),
        DEMO_FORMULA(AttackIntervalMs, CeilReciprocalMs), DEMO_FORMULA(AttackWindupMs, CeilBaseWindupTimesBaseOverCurrentAS),
        DEMO_FORMULA(CooldownMs, CeilBaseTimesScaleOverScalePlusHaste), DEMO_FORMULA(Regen, CarrySubP2Remainder),
        DEMO_FORMULA(ResourceMaxChange, FloorFinalRatioRejectAliveUnderflow),
        DEMO_FORMULA(XPToNext, LinearIncrement),
    };
#undef DEMO_FORMULA
    for (const auto& Entry : Entries)
    {
        if (!F.Literal(Entry.Key, Entry.Name))
        {
            return false;
        }
        *Entry.Out = Entry.Expected;
    }
    return F.Fixed(TEXT("ResistanceScale"), TEXT("points"), TEXT("p2"), Out.ResistanceScaleP2, 1)
        && F.Fixed(TEXT("HasteScale"), TEXT("points"), TEXT("p2"), Out.HasteScaleP2, 1) && F.Done();
}

bool Policies(const FValue& Value, FLDDemoPolicies& Out, FCheck& Check)
{
    FFields F(Check, Value, TEXT("content.policies"));
    struct FEntry { const TCHAR* Key; const TCHAR* Name; ELDDemoPolicy Expected; ELDDemoPolicy* Out; };
#define DEMO_POLICY(Key, Rule) {TEXT(#Key), TEXT(#Rule), ELDDemoPolicy::Rule, &Out.Key}
    const FEntry Entries[] =
    {
        DEMO_POLICY(StatStacking, AddFlatThenAdditivePercent),
        DEMO_POLICY(MissingSourceCooldown, ContinueServerTime), DEMO_POLICY(DeadChoiceCommit, Allowed),
        DEMO_POLICY(ResourceMaxChange, PreserveRatio), DEMO_POLICY(ReleasedEffectSourceLoss, ContinueForRemainingContender),
        DEMO_POLICY(SourceLeave, CancelUnsettledNoRefund), DEMO_POLICY(InvalidAggressionProtection, BreakOnAggressiveIntent),
        DEMO_POLICY(CritSampling, OncePerAttackId), DEMO_POLICY(LifestealBasis, PrimaryBasicAttackHPLost),
        DEMO_POLICY(LifestealRecursiveTriggers, Disabled), DEMO_POLICY(BasicSecondaryTriggers, Disabled),
        DEMO_POLICY(RegenIntegration, CarrySubP2Remainder), DEMO_POLICY(ShieldPolicy, StackToLatestExpiry),
        DEMO_POLICY(CampAggroTrigger, ConfirmedCombatHit), DEMO_POLICY(CampResetPolicy, ReturnThenReset),
        DEMO_POLICY(CampMomentumPolicy, NotApplicable),
    };
#undef DEMO_POLICY
    for (const auto& Entry : Entries)
    {
        if (!F.Literal(Entry.Key, Entry.Name))
        {
            return false;
        }
        *Entry.Out = Entry.Expected;
    }
    if (!F.Flag(TEXT("CampGroupRetaliation"), Out.CampGroupRetaliation)
        || !F.Flag(TEXT("CampReturningDamageable"), Out.CampReturningDamageable)
        || !F.Flag(TEXT("CampReturningControllable"), Out.CampReturningControllable)
        || !Check.Require(Out.CampGroupRetaliation
            && Out.CampReturningDamageable && Out.CampReturningControllable, F.Path, TEXT("unsupported boolean policy")))
    {
        return false;
    }
    const TArray<FValue>* Blocks;
    FString Move, Dash;
    if (!Array(F.Take(TEXT("RootBlocks")), Blocks, Check, F.Path, 2, 2)
        || !String((*Blocks)[0], Move, Check, F.Path) || !String((*Blocks)[1], Dash, Check, F.Path)
        || !Check.Require(Move.Equals(TEXT("Move"), ESearchCase::CaseSensitive)
            && Dash.Equals(TEXT("Dash"), ESearchCase::CaseSensitive), F.Path, TEXT("unsupported root restrictions")))
    {
        return false;
    }
    Out.RootBlocks = {ELDDemoRootBlock::Move, ELDDemoRootBlock::Dash};
    return F.Done();
}

struct FBonusField
{
    const TCHAR* Name;
    ELDDemoBonusStat Stat;
    const TCHAR* Unit;
    const TCHAR* Storage;
};
const FBonusField BonusFields[] =
{
    {TEXT("ADFlat"), ELDDemoBonusStat::ADFlat, TEXT("points"), TEXT("p2")},
    {TEXT("APFlat"), ELDDemoBonusStat::APFlat, TEXT("points"), TEXT("p2")},
    {TEXT("MaxHPFlat"), ELDDemoBonusStat::MaxHPFlat, TEXT("hp"), TEXT("p2")},
    {TEXT("ResistFlat"), ELDDemoBonusStat::ResistFlat, TEXT("points"), TEXT("p2")},
    {TEXT("CooldownHasteFlat"), ELDDemoBonusStat::CooldownHasteFlat, TEXT("points"), TEXT("p2")},
    {TEXT("AttackRangeCmFlat"), ELDDemoBonusStat::AttackRangeCmFlat, TEXT("cm"), nullptr},
    {TEXT("AttackSpeedBonusRatio"), ELDDemoBonusStat::AttackSpeedBonusRatio, TEXT("ratio"), TEXT("bp")},
    {TEXT("MoveSpeedBonusRatio"), ELDDemoBonusStat::MoveSpeedBonusRatio, TEXT("ratio"), TEXT("bp")},
    {TEXT("CritChanceBonusRatio"), ELDDemoBonusStat::CritChanceBonusRatio, TEXT("ratio"), TEXT("bp")},
    {TEXT("ADBonusRatio"), ELDDemoBonusStat::ADBonusRatio, TEXT("ratio"), TEXT("bp")},
    {TEXT("HPRegenFlat"), ELDDemoBonusStat::HPRegenFlat, TEXT("hp/s"), nullptr},
    {TEXT("APBonusRatio"), ELDDemoBonusStat::APBonusRatio, TEXT("ratio"), TEXT("bp")},
    {TEXT("MomentumRegenFlat"), ELDDemoBonusStat::MomentumRegenFlat, TEXT("momentum/s"), nullptr},
};

// An authored integer into an int32 definition field.
bool IntInto(FFields& F, const TCHAR* Key, int32& Out, int64 Min, int64 Max)
{
    int64 Value = 0;
    if (!F.Int(Key, Value, Min, Max))
    {
        return false;
    }
    Out = int32(Value);
    return true;
}

constexpr uint32 Bit(ELDDemoBonusStat Stat) { return 1u << uint8(Stat); }
// Effect opcodes are uint8 and reach past 127 (#198 F), so the per-definition operation set is a 256-bit mask.
struct FOpMask
{
    uint64 Words[6] = {0, 0, 0, 0, 0, 0};
    constexpr FOpMask operator|(const FOpMask& Other) const
    {
        return {{Words[0] | Other.Words[0], Words[1] | Other.Words[1], Words[2] | Other.Words[2],
            Words[3] | Other.Words[3], Words[4] | Other.Words[4], Words[5] | Other.Words[5]}};
    }
    constexpr FOpMask operator&(const FOpMask& Other) const
    {
        return {{Words[0] & Other.Words[0], Words[1] & Other.Words[1], Words[2] & Other.Words[2],
            Words[3] & Other.Words[3], Words[4] & Other.Words[4], Words[5] & Other.Words[5]}};
    }
    constexpr FOpMask operator~() const
    { return {{~Words[0], ~Words[1], ~Words[2], ~Words[3], ~Words[4], ~Words[5]}}; }
    FOpMask& operator|=(const FOpMask& Other) { *this = *this | Other; return *this; }
    constexpr bool operator==(const FOpMask& Other) const
    {
        return Words[0] == Other.Words[0] && Words[1] == Other.Words[1] && Words[2] == Other.Words[2]
            && Words[3] == Other.Words[3] && Words[4] == Other.Words[4] && Words[5] == Other.Words[5];
    }
    constexpr bool operator!=(const FOpMask& Other) const { return !(*this == Other); }
    constexpr bool Any() const { return (Words[0] | Words[1] | Words[2] | Words[3] | Words[4] | Words[5]) != 0; }
};
constexpr FOpMask OpBit(ELDDemoEffectOp Op)
{
    FOpMask Out;
    Out.Words[uint16(Op) / 64] = uint64(1) << (uint16(Op) % 64);
    return Out;
}

// Temporary and conditional bonuses never change resource maxima or regeneration (no conversion exists for them).
constexpr uint32 TemporaryStats = ~(Bit(ELDDemoBonusStat::MaxHPFlat) | Bit(ELDDemoBonusStat::HPRegenFlat)
    | Bit(ELDDemoBonusStat::MomentumRegenFlat));

uint32 StatMask(const TArray<FLDDemoStatBonus>& Stats)
{
    uint32 Result = 0;
    for (const auto& Stat : Stats)
    {
        Result |= Bit(Stat.Stat);
    }
    return Result;
}

bool Stats(const FValue& Value, TArray<FLDDemoStatBonus>& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    if (!Check.Good || !Check.Require(!F.Object->Values.IsEmpty(), Path, TEXT("empty stat definition")))
    {
        return false;
    }
    TArray<FString> Keys;
    for (const auto& Pair : F.Object->Values)
    {
        Keys.Emplace(Pair.Key.ToView());
    }
    Keys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
    for (const FString& Key : Keys)
    {
        const FBonusField* Field = nullptr;
        for (const auto& Candidate : BonusFields)
        {
            if (Key.Equals(Candidate.Name, ESearchCase::CaseSensitive))
            {
                Field = &Candidate;
                break;
            }
        }
        if (!Check.Require(Field != nullptr, Path + TEXT(".") + Key, TEXT("unknown stat")))
        {
            return false;
        }
        FLDDemoStatBonus Bonus;
        Bonus.Stat = Field->Stat;
        if (Field->Storage)
        {
            const int64 Max = FCString::Strcmp(Field->Storage, TEXT("bp")) == 0 ? 10000 : MAX_int64;
            if (!F.Fixed(Field->Name, Field->Unit, Field->Storage, Bonus.Amount, 1, Max))
            {
                return false;
            }
        }
        else if (!F.Fraction(Field->Name, Field->Unit, Bonus.Cm, true))
        {
            return false;
        }
        Out.Add(MoveTemp(Bonus));
    }
    return F.Done();
}

bool Target(const FValue& Value, FLDDemoTargetDefinition& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    FString Mode;
    if (!F.Text(TEXT("mode"), Mode))
    {
        return false;
    }
    if (Mode.Equals(TEXT("Self"), ESearchCase::CaseSensitive))
    {
        Out.Mode = ELDDemoTargetMode::Self;
    }
    else if (Mode.Equals(TEXT("DirectionDash"), ESearchCase::CaseSensitive))
    {
        Out.Mode = ELDDemoTargetMode::DirectionDash;
    }
    else if (Mode.Equals(TEXT("DirectionCone"), ESearchCase::CaseSensitive))
    {
        Out.Mode = ELDDemoTargetMode::DirectionCone;
        FNumbers Numbers(Check);
        if (!F.Fraction(TEXT("range"), TEXT("cm"), Out.RangeCm, true)
            || !F.Fraction(TEXT("angle"), TEXT("degrees"), Out.AngleDegrees, true)
            || !Check.Require(Numbers.LE(Numbers.Value(Out.AngleDegrees), Numbers.Value(180)), Path,
                TEXT("a cone angle must not exceed a half circle"))) { return false; }
    }
    else if (Mode.Equals(TEXT("DirectionLine"), ESearchCase::CaseSensitive))
    {
        Out.Mode = ELDDemoTargetMode::DirectionLine;
        if (!F.Fraction(TEXT("range"), TEXT("cm"), Out.RangeCm, true)
            || !F.Fraction(TEXT("half_width"), TEXT("cm"), Out.LineHalfWidthCm, true)
            || !Check.Require(Out.RangeCm.Numerator > 0 && Out.LineHalfWidthCm.Numerator > 0, Path,
                TEXT("a line needs a positive length and half width"))) { return false; }
    }
    else if (Mode.Equals(TEXT("Unit"), ESearchCase::CaseSensitive) || Mode.Equals(TEXT("DirectionProjectile"), ESearchCase::CaseSensitive)
        || Mode.Equals(TEXT("GroundPoint"), ESearchCase::CaseSensitive))
    {
        Out.Mode = Mode.Equals(TEXT("Unit"), ESearchCase::CaseSensitive) ? ELDDemoTargetMode::Unit
            : Mode.Equals(TEXT("GroundPoint"), ESearchCase::CaseSensitive) ? ELDDemoTargetMode::GroundPoint
            : ELDDemoTargetMode::DirectionProjectile;
        if (!F.Fraction(TEXT("range"), TEXT("cm"), Out.RangeCm, true))
        {
            return false;
        }
        if (Out.Mode == ELDDemoTargetMode::DirectionProjectile
            && (!F.Fraction(TEXT("projectile_radius"), TEXT("cm"), Out.ProjectileRadiusCm, true)
                || !F.Fraction(TEXT("projectile_speed"), TEXT("cm/s"), Out.ProjectileSpeedCmPerSec, true)))
        {
            return false;
        }
        if (F.Has(TEXT("attack_range_ratio"))
            && (!F.Fixed(TEXT("attack_range_ratio"), TEXT("ratio"), TEXT("bp"), Out.AttackRangeRatioBp, 1, 10000)
                || !F.Fraction(TEXT("attack_range_bonus_cap"), TEXT("cm"), Out.AttackRangeBonusCapCm, true)))
        {
            return false;
        }
    }
    else
    {
        return Check.Require(false, Path, TEXT("unsupported target mode"));
    }
    return F.Done();
}

// Optional fields are terms only some definitions of the same operation carry; absence means no such term.
bool OptionalFixed(FFields& F, const TCHAR* Key, const TCHAR* Unit, const TCHAR* Storage, int64& Out,
    int64 Min = 0, int64 Max = MAX_int64)
{
    return !F.Has(Key) || F.Fixed(Key, Unit, Storage, Out, Min, Max);
}

// self_buff by_stat: all five point-bought stats, in ELDMilestoneStat order, each with timed stats or a received-heal share.
bool ByStat(const FValue& Value, TArray<FLDDemoStatPackage>& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    if (!Check.Good) { return false; }
    for (int32 Index = 0; Index < int32(ELDMilestoneStat::Count); ++Index)
    {
        const FString Stat = LDMilestones::StatIdOf(ELDMilestoneStat(Index));
        const FString At = Path + TEXT(".") + Stat;
        FFields Package(Check, F.Take(Stat), At);
        if (!Check.Good) { return false; }
        FLDDemoStatPackage& Row = Out.AddDefaulted_GetRef();
        if ((Package.Has(TEXT("stats")) && (!Stats(Package.Take(TEXT("stats")), Row.Stats, Check, At + TEXT(".stats"))
                || !Check.Require((StatMask(Row.Stats) & ~TemporaryStats) == 0, At, TEXT("timed bonuses cannot change resource maxima"))))
            || !OptionalFixed(Package, TEXT("receive"), TEXT("ratio"), TEXT("bp"), Row.ReceiveBp, 1, 10000)
            || !Check.Require(!Row.Stats.IsEmpty() || Row.ReceiveBp > 0, At, TEXT("an empty stat package"))
            || !Package.Done()) { return false; }
    }
    return F.Done();
}

bool OptionalFlag(FFields& F, const TCHAR* Key, bool& Out)
{
    return !F.Has(Key) || F.Flag(Key, Out);
}

bool TriggerField(FFields& F, ELDDemoEffectTrigger& Out, std::initializer_list<ELDDemoEffectTrigger> Allowed)
{
    static const TCHAR* Names[] = {TEXT("None"), TEXT("BasicHit"), TEXT("AbilityHit"), TEXT("Damaged"), TEXT("DashComplete"),
        TEXT("AttackSpeedBelow"), TEXT("MoveSpeedAbove")};
    FString Name;
    if (!F.Text(TEXT("trigger"), Name))
    {
        return false;
    }
    for (const ELDDemoEffectTrigger Candidate : Allowed)
    {
        if (Name.Equals(Names[uint8(Candidate)], ESearchCase::CaseSensitive))
        {
            Out = Candidate;
            return true;
        }
    }
    return F.Check.Require(false, F.Path + TEXT(".trigger"), TEXT("unsupported trigger for this effect"));
}

// The operations whose effect op registry row has any of Flags (LDEffectOps::EFlag).
FOpMask OpsWith(uint16 Flags)
{
    FOpMask Out;
    for (const LDEffectOps::FFacts& Facts : LDEffectOps::All())
    {
        if ((Facts.Flags & Flags) != 0) { Out |= OpBit(Facts.Op); }
    }
    return Out;
}
// Spec §7: the operations only a card carries (DemoContent.CARD_ONLY_OPS); burn, breach, empower_basic and (Y06 shares S13
// A1's) shield_burst_break also have an active form.
const FOpMask CardOnlyOps = OpsWith(LDEffectOps::CardOnly);
const FOpMask CardOps = OpsWith(LDEffectOps::CardOnly | LDEffectOps::CardToo);
// The build card operations that take their card form (DemoContent.BUILD_MODIFIER_OPS); every other build operation is a
// payload in its active form.
const FOpMask BuildModifierOps = OpsWith(LDEffectOps::BuildModifier);
// The operations each card form may carry (DemoContent.FORM_OPS), indexed by ELDCardForm (0 retired). The skill, dash and
// medal forms are retired and carry nothing; a passive (body) card carries the holder's, its basic attack's and its innate D
// dash's operations; a build card its active-form payloads, then its modifiers and flat costs.
const FOpMask FormOps[] = {
    FOpMask(),
    FOpMask(),
    FOpMask(),
    OpsWith(LDEffectOps::Body),
    FOpMask(),
    OpsWith(LDEffectOps::BuildPayload | LDEffectOps::BuildModifier),
};
static_assert(UE_ARRAY_COUNT(FormOps) == int32(ELDCardForm::Count));
bool ElementField(const FString& Name, ELDDemoElement& Out)
{
    for (const auto& Pair : {TPair<const TCHAR*, ELDDemoElement>(TEXT("fire"), ELDDemoElement::Fire),
        {TEXT("water"), ELDDemoElement::Water}, {TEXT("electric"), ELDDemoElement::Electric}, {TEXT("chill"), ELDDemoElement::Chill},
        {TEXT("rot"), ELDDemoElement::Rot}})
    {
        if (Name.Equals(Pair.Key, ESearchCase::CaseSensitive))
        {
            Out = Pair.Value;
            return true;
        }
    }
    return false;
}

// The rules between a table-read op's fields (and its card form), checked once its field rows are read.
bool EffectRules(const FLDDemoEffectDefinition& Out, bool bCard, FCheck& Check, const FString& Path)
{
    switch (Out.GetOp())
    {
    case ELDDemoEffectOp::Juggle:
        return Check.Require((Out.DurationMs > 0) == (Out.SecondaryRatioBp > 0), Path, TEXT("a landing bonus needs both a ratio and a window"));
    case ELDDemoEffectOp::Damage:
    case ELDDemoEffectOp::Shield:
        return Check.Require(Out.BaseP2 > 0 || Out.APRatioBp > 0 || Out.ADRatioBp > 0 || Out.MaxHPRatioBp > 0 || Out.ResistRatioBp > 0,
            Path, TEXT("ineffective effect"));
    case ELDDemoEffectOp::ZoneDamage:
        return Check.Require(Out.BaseP2 > 0 || Out.APRatioBp > 0 || Out.ADRatioBp > 0, Path, TEXT("ineffective effect"));
    case ELDDemoEffectOp::HpDamage:
        return Check.Require(Out.MaxHPRatioBp > 0 || Out.RatioBp > 0, Path, TEXT("a health share names a positive share"));
    case ELDDemoEffectOp::Lifesteal:
        return true;
    case ELDDemoEffectOp::RapidFire:
        return Check.Require(Out.BasicCount >= Out.Count, Path, TEXT("a barrage's fast count is at least its count"));
    case ELDDemoEffectOp::QuickWit:
        return Check.Require(Out.SecondaryRatioBp >= Out.RatioBp, Path, TEXT("a cost cut grows from its ratio up to its max_ratio"));
    case ELDDemoEffectOp::Heal:
        return Check.Require((Out.BaseP2 > 0 || Out.APRatioBp > 0 || Out.MaxHPRatioBp > 0) && (Out.RatioBp > 0) == (Out.DurationMs > 0),
            Path, TEXT("ineffective heal, or a split heal without both its first share and its window"));
    case ELDDemoEffectOp::Zone:
        return Check.Require(Out.DelayMs + Out.IntervalMs * (Out.Count - 1) <= Out.DurationMs, Path,
            TEXT("a zone needs a positive radius and its pulses inside its duration"));
    case ELDDemoEffectOp::Breach:
    case ELDDemoEffectOp::Burn:
        return Check.Require(bCard ? Out.BasicCount > 0 && Out.Count == 0 : Out.Count > 0 && Out.BasicCount == 0, Path,
            bCard ? TEXT("a card applies its stacks with each primary basic hit")
                : TEXT("an active applies its stacks to the bodies it hits"));
    case ELDDemoEffectOp::Bleed:
        return Check.Require(Out.BaseP2 > 0 || Out.ADRatioBp > 0, Path, TEXT("a bleed deals some damage"));
    case ELDDemoEffectOp::ShieldStore:
        return Check.Require(Out.MultiplierBp >= Out.RatioBp && Out.MultiplierBp >= Out.SecondaryRatioBp, Path,
            TEXT("stored bursts reach some radius and the cap holds both shares"));
    case ELDDemoEffectOp::Tether:
        return Check.Require(Out.RadiusCm.Numerator * Out.DistanceCm.Denominator > Out.DistanceCm.Numerator * Out.RadiusCm.Denominator,
            Path, TEXT("a tether breaks beyond its length"));
    case ELDDemoEffectOp::Flight:
        return Check.Require(Out.MultiplierBp > 0 || Out.RatioBp > 0 || Out.SecondaryRatioBp > 0, Path,
            TEXT("a flight shape changes at least one term"));
    case ELDDemoEffectOp::OverhealShield:
        return Check.Require((Out.MultiplierBp > 0) != (Out.RatioBp > 0), Path, TEXT("an overheal shield names one of cap_ratio or damage_ratio"))
            && Check.Require((Out.SecondaryRatioBp > 0) == (Out.RatioBp > 0), Path, TEXT("a damage shield (and only it) names its shield_cap"));
    case ELDDemoEffectOp::Reshape:
        return Check.Require((Out.DistanceCm.Numerator > 0) == (Out.SecondaryRatioBp > 0), Path, TEXT("a far bonus names its distance"))
            && Check.Require(Out.MultiplierBp > 0 || Out.RatioBp > 0 || Out.SecondaryRatioBp > 0 || Out.CostRatioBp > 0, Path,
                TEXT("a reshape changes at least one term"));
    default:
        return true;
    }
}

// bCard: the effect belongs to a card (spec §7) and takes the card form of its operation. bBuild: the effect belongs to a
// build card; its payload takes the active form and only its modifiers (BuildModifierOps) the card form.
bool Effect(const FValue& Value, FLDDemoEffectDefinition& Out, bool bCard, FCheck& Check, const FString& Path, bool bBuild = false)
{
    FFields F(Check, Value, Path);
    FString Op;
    int64 Opcode;
    if (!F.Identifier(TEXT("op"), Op) || !F.Int(TEXT("opcode"), Opcode, 1, 383))
    {
        return false;
    }
    const LDEffectOps::FFacts* Entry = LDEffectOps::Find(Op);
    if (!Check.Require(Entry && int64(Entry->Op) == Opcode, Path, TEXT("unsupported or mismatched effect opcode")))
    {
        return false;
    }
    Out.Opcode = static_cast<uint16>(Opcode);
    const FOpMask OpFlag = OpBit(Out.GetOp());
    if (bBuild)
    {
        if (!Check.Require((FormOps[uint8(ELDCardForm::Build)] & OpFlag).Any(), Path, TEXT("an operation outside the build form")))
        {
            return false;
        }
        bCard = (BuildModifierOps & OpFlag).Any();
    }
    if (!Check.Require(bCard ? (CardOps & OpFlag).Any() : !(CardOnlyOps & OpFlag).Any(), Path,
        bCard ? TEXT("not a card operation") : TEXT("an active cannot carry a card operation")))
    {
        return false;
    }
    // Most ops' fields are their registry field rows (LDEffectOps::Fields); the rest read their own here.
    if ((Entry->Flags & LDEffectOps::CustomFields) == 0)
    {
        return EffectFields(F, Out.GetOp(), Out) && EffectRules(Out, bCard, Check, Path) && F.Done();
    }
    switch (Out.GetOp())
    {
    case ELDDemoEffectOp::SelfBuff:
        // A timed self damage cut (RatioBp), timed stats, or the package of the holder's top stat (ByStat) for DurationMs.
        if (!F.Fixed(TEXT("duration"), TEXT("ms"), TEXT("ms"), Out.DurationMs, 1)
            || !OptionalFixed(F, TEXT("cut"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 1, 9999)
            || (F.Has(TEXT("stats")) && (!Stats(F.Take(TEXT("stats")), Out.Stats, Check, Path + TEXT(".stats"))
                || !Check.Require((StatMask(Out.Stats) & ~TemporaryStats) == 0, Path, TEXT("timed bonuses cannot change resource maxima"))))
            || (F.Has(TEXT("by_stat")) && !ByStat(F.Take(TEXT("by_stat")), Out.ByStat, Check, Path + TEXT(".by_stat")))
            || !Check.Require(Out.RatioBp > 0 || !Out.Stats.IsEmpty() || !Out.ByStat.IsEmpty(), Path, TEXT("ineffective self buff"))) { return false; }
        break;
    case ELDDemoEffectOp::EmpowerBasic:
    {
        // The bonus joins the empowered basic's own primary hit before its critical roll.
        if (!F.Fixed(TEXT("base"), TEXT("points"), TEXT("p2"), Out.BaseP2)
            || !F.Fixed(TEXT("ad_ratio"), TEXT("ratio"), TEXT("bp"), Out.ADRatioBp)
            || !F.Fixed(TEXT("ap_ratio"), TEXT("ratio"), TEXT("bp"), Out.APRatioBp)
            || !F.Fixed(TEXT("duration"), TEXT("ms"), TEXT("ms"), Out.DurationMs, 1)
            || !Check.Require(Out.BaseP2 > 0 || Out.ADRatioBp > 0 || Out.APRatioBp > 0, Path, TEXT("ineffective effect")))
        {
            return false;
        }
        // #147: charges (landed basics it empowers, one when absent) and stats held while charged.
        // #198 B: a card's package is armed by a completed voluntary dash and names its charges.
        if ((bCard && (!TriggerField(F, Out.Trigger, {ELDDemoEffectTrigger::DashComplete})
                || !Check.Require(F.Has(TEXT("charges")), Path, TEXT("a card's empowered basic names its charges"))))
            || (F.Has(TEXT("charges")) && !IntInto(F, TEXT("charges"), Out.Count, 1, 10))
            // Branch terms: momentum per empowered hit, breach stacks, a stun on the last charge, certain crits.
            || !OptionalFixed(F, TEXT("momentum"), TEXT("momentum"), TEXT("p2"), Out.LimitP2, 1)
            || (F.Has(TEXT("breach")) && !IntInto(F, TEXT("breach"), Out.BasicCount, 1, 5))
            || !OptionalFixed(F, TEXT("last_stun"), TEXT("ms"), TEXT("ms"), Out.ExtraDurationMs, 1)
            || !OptionalFlag(F, TEXT("crit"), Out.bAlwaysCrit)
            // C-09 S17 2B: the empowered basic's windup scale (MultiplierBp, above 1).
            || !OptionalFixed(F, TEXT("windup_scale"), TEXT("ratio"), TEXT("bp"), Out.MultiplierBp, 10001)
            || (F.Has(TEXT("stats")) && (!Stats(F.Take(TEXT("stats")), Out.Stats, Check, Path + TEXT(".stats"))
                || !Check.Require((StatMask(Out.Stats) & ~TemporaryStats) == 0, Path, TEXT("timed bonuses cannot change resource maxima")))))
        {
            return false;
        }
        break;
    }
    case ELDDemoEffectOp::TriggeredShield:
        // #147 Damaged: a shield whenever the holder takes damage, then interval of rest (only after a granted shield);
        // AbilityHit: the same shield whenever a native direct hit of the holder damages an enemy.
        // burst_ratio + burst_radius: that shield broken answers the bodies around with a share of its amount.
        if (!TriggerField(F, Out.Trigger, {ELDDemoEffectTrigger::Damaged, ELDDemoEffectTrigger::AbilityHit})
            || !F.Fixed(TEXT("base"), TEXT("hp"), TEXT("p2"), Out.BaseP2)
            || !F.Fixed(TEXT("max_hp_ratio"), TEXT("ratio"), TEXT("bp"), Out.MaxHPRatioBp, 0, 10000)
            || !F.Fixed(TEXT("duration"), TEXT("ms"), TEXT("ms"), Out.DurationMs, 1)
            || !Check.Require(Out.BaseP2 > 0 || Out.MaxHPRatioBp > 0, Path, TEXT("ineffective shield"))
            || !F.Fixed(TEXT("interval"), TEXT("ms"), TEXT("ms"), Out.IntervalMs, 1)
            || !OptionalFixed(F, TEXT("burst_ratio"), TEXT("ratio"), TEXT("bp"), Out.SecondaryRatioBp, 1)
            || (F.Has(TEXT("burst_radius")) && !F.Fraction(TEXT("burst_radius"), TEXT("cm"), Out.RadiusCm, true))
            || !Check.Require((Out.SecondaryRatioBp > 0) == (Out.RadiusCm.Numerator > 0), Path,
                TEXT("a shield burst needs its ratio and a positive radius")))
        {
            return false;
        }
        break;
    case ELDDemoEffectOp::GroundImpact:
    case ELDDemoEffectOp::ContactTrap:
    {
        const bool bImpact = Out.GetOp() == ELDDemoEffectOp::GroundImpact;
        FNumbers Numbers(Check);
        if (!F.Fraction(TEXT("radius"), TEXT("cm"), Out.RadiusCm, true)
            || !F.Fraction(bImpact ? TEXT("inner_radius") : TEXT("trigger_radius"), TEXT("cm"), Out.DistanceCm, true)
            || !F.Fixed(TEXT("delay"), TEXT("ms"), TEXT("ms"), Out.DelayMs, bImpact ? 0 : 1)
            || !Check.Require(Numbers.LE(Numbers.Value(Out.DistanceCm), Numbers.Value(Out.RadiusCm)), Path,
                TEXT("inner/trigger radius must fit the effect radius"))) { return false; }
        // P1-C: an impact strikes its whole radius alike (its inner ring is only its landing's preview mark); a trap's blast
        // is its damage_ratio of the skill payload.
        if (!bImpact && !F.Fixed(TEXT("duration"), TEXT("ms"), TEXT("ms"), Out.DurationMs, 1)) { return false; }
        if (!bImpact && !F.Fixed(TEXT("damage_ratio"), TEXT("ratio"), TEXT("bp"), Out.SecondaryRatioBp, 1, 10000)) { return false; }
        break;
    }
    case ELDDemoEffectOp::BasicElement:
    {
        FString Element;
        if (!F.Text(TEXT("element"), Element)
            || !Check.Require(ElementField(Element, Out.Element), Path + TEXT(".element"), TEXT("unknown element")))
        { return false; }
        break;
    }
    case ELDDemoEffectOp::CraftCost:
        // Modular skill crafting: flat costs a build card adds to its delivery once per installed copy, never grown with
        // level: momentum BaseP2, cooldown AmountMs, windup DelayMs.
        if (!OptionalFixed(F, TEXT("momentum"), TEXT("momentum"), TEXT("p2"), Out.BaseP2, 1)
            || !OptionalFixed(F, TEXT("cooldown"), TEXT("ms"), TEXT("ms"), Out.AmountMs, 1)
            || !OptionalFixed(F, TEXT("windup"), TEXT("ms"), TEXT("ms"), Out.DelayMs, 1)
            // Health paid at release (RatioBp of max HP) and a self slow (SecondaryRatioBp for SecondaryDurationMs).
            || !OptionalFixed(F, TEXT("hp"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 1, 9999)
            || !OptionalFixed(F, TEXT("slow"), TEXT("ratio"), TEXT("bp"), Out.SecondaryRatioBp, 1, 9999)
            || !OptionalFixed(F, TEXT("slow_duration"), TEXT("ms"), TEXT("ms"), Out.SecondaryDurationMs, 1)
            || !Check.Require((Out.SecondaryRatioBp > 0) == (Out.SecondaryDurationMs > 0), Path,
                TEXT("a craft cost's self slow names its ratio and duration"))
            // Self vulnerability after the release: hits from other bodies deal MultiplierBp more for ExtraDurationMs.
            || !OptionalFixed(F, TEXT("vulnerable"), TEXT("ratio"), TEXT("bp"), Out.MultiplierBp, 1, 10000)
            || !OptionalFixed(F, TEXT("vulnerable_duration"), TEXT("ms"), TEXT("ms"), Out.ExtraDurationMs, 1)
            || !Check.Require((Out.MultiplierBp > 0) == (Out.ExtraDurationMs > 0), Path,
                TEXT("a craft cost's self vulnerability names its ratio and duration"))
            || !Check.Require(Out.BaseP2 > 0 || Out.AmountMs > 0 || Out.DelayMs > 0 || Out.RatioBp > 0 || Out.SecondaryRatioBp > 0
                || Out.MultiplierBp > 0, Path,
                TEXT("a craft cost names at least one positive momentum, cooldown, windup, health, self slow or self vulnerability"))) { return false; }
        break;
    case ELDDemoEffectOp::StatScale:
    {
        // A build card scales one term of its host by one caster stat (ELDSkillScaleStat, ELDSkillScaleTerm).
        static const TCHAR* const StatNames[] = {TEXT("MaxHP"), TEXT("Resist"), TEXT("MoveSpeed"), TEXT("AD"),
            TEXT("AP"), TEXT("CritChance"), TEXT("CooldownHaste"), TEXT("AttackSpeed")};
        static const TCHAR* const TermNames[] = {TEXT("damage"), TEXT("shield"), TEXT("impact_damage"),
            TEXT("momentum"), TEXT("area"), TEXT("control"), TEXT("knockback"), TEXT("flight_speed"), TEXT("knockback_distance"),
            TEXT("crit")};
        static_assert(UE_ARRAY_COUNT(StatNames) == int32(ELDSkillScaleStat::Count) && UE_ARRAY_COUNT(TermNames) == int32(ELDSkillScaleTerm::Count));
        FString Stat, Term;
        if (!F.Text(TEXT("stat"), Stat) || !F.Text(TEXT("term"), Term)
            || !F.Fixed(TEXT("ratio"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 1, 10000)) { return false; }
        int32 StatIndex = INDEX_NONE, TermIndex = INDEX_NONE;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(StatNames); ++Index)
        { if (Stat.Equals(StatNames[Index], ESearchCase::CaseSensitive)) { StatIndex = Index; } }
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(TermNames); ++Index)
        { if (Term.Equals(TermNames[Index], ESearchCase::CaseSensitive)) { TermIndex = Index; } }
        if (!Check.Require(StatIndex != INDEX_NONE, Path + TEXT(".stat"), TEXT("unknown scaling stat"))
            || !Check.Require(TermIndex != INDEX_NONE, Path + TEXT(".term"), TEXT("unknown scaled term"))) { return false; }
        Out.ScaleStat = uint8(StatIndex);
        Out.ScaleTerm = uint8(TermIndex);
        if (F.Has(TEXT("duration")) || F.Has(TEXT("distance")))
        {
            if (!Check.Require(StatIndex == int32(ELDSkillScaleStat::MoveSpeed) && TermIndex == int32(ELDSkillScaleTerm::KnockbackDistance),
                    Path, TEXT("only a move-speed push can use a run-up"))
                || !F.Fixed(TEXT("duration"), TEXT("ms"), TEXT("ms"), Out.DurationMs, 1)
                || !F.Fraction(TEXT("distance"), TEXT("cm"), Out.DistanceCm, true)) { return false; }
        }
        break;
    }
    case ELDDemoEffectOp::DeliveryAmp:
    {
        // One bit per ELDDemoTargetMode the passive reaches; any reaches every learned delivery.
        FString Delivery;
        if (!F.Text(TEXT("delivery"), Delivery)) { return false; }
        static const TPair<const TCHAR*, ELDDemoTargetMode> Modes[] = {{TEXT("GroundPoint"), ELDDemoTargetMode::GroundPoint},
            {TEXT("DirectionProjectile"), ELDDemoTargetMode::DirectionProjectile}, {TEXT("Unit"), ELDDemoTargetMode::Unit},
            {TEXT("Self"), ELDDemoTargetMode::Self}};
        Out.DeliveryMask = Delivery.Equals(TEXT("any"), ESearchCase::CaseSensitive) ? MAX_uint8 : 0;
        for (const auto& Mode : Modes)
        {
            if (Delivery.Equals(Mode.Key, ESearchCase::CaseSensitive)) { Out.DeliveryMask = uint8(1u << uint8(Mode.Value)); }
        }
        const auto Reaches = [&Out](ELDDemoTargetMode Mode) { return (Out.DeliveryMask & (1u << uint8(Mode))) != 0; };
        if (!Check.Require(Out.DeliveryMask != 0, Path + TEXT(".delivery"), TEXT("unknown crafted delivery"))
            || !OptionalFixed(F, TEXT("area_ratio"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 1, 10000)
            || !OptionalFixed(F, TEXT("range_ratio"), TEXT("ratio"), TEXT("bp"), Out.SecondaryRatioBp, 1, 10000)
            || !OptionalFixed(F, TEXT("speed_ratio"), TEXT("ratio"), TEXT("bp"), Out.MultiplierBp, 1, 10000)
            || !OptionalFixed(F, TEXT("duration_ratio"), TEXT("ratio"), TEXT("bp"), Out.CostRatioBp, 1, 10000)
            || !Check.Require(Out.RatioBp > 0 || Out.SecondaryRatioBp > 0 || Out.MultiplierBp > 0 || Out.CostRatioBp > 0, Path,
                TEXT("a delivery passive changes at least one term"))
            || !Check.Require(Out.SecondaryRatioBp == 0 || Reaches(ELDDemoTargetMode::GroundPoint) || Reaches(ELDDemoTargetMode::Unit)
                || Reaches(ELDDemoTargetMode::DirectionProjectile), Path, TEXT("a self delivery has no cast range"))
            || !Check.Require(Out.MultiplierBp == 0 || Reaches(ELDDemoTargetMode::DirectionProjectile), Path,
                TEXT("only a directional delivery flies")))
        { return false; }
        break;
    }
    case ELDDemoEffectOp::SkillCrit:
        if (F.Has(TEXT("stats")) && (!Stats(F.Take(TEXT("stats")), Out.Stats, Check, Path + TEXT(".stats"))
            || !Check.Require(StatMask(Out.Stats) == Bit(ELDDemoBonusStat::CritChanceBonusRatio), Path,
                TEXT("skill_crit only grants CritChanceBonusRatio"))))
        { return false; }
        if (!OptionalFixed(F, TEXT("chance"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 0, 10000)) { return false; }
        break;
    case ELDDemoEffectOp::SkillElement:
    {
        FString Element;
        if (!F.Text(TEXT("element"), Element)
            || !Check.Require(ElementField(Element, Out.Element), Path + TEXT(".element"), TEXT("unknown element"))
            || !IntInto(F, TEXT("stacks"), Out.Count, 1, 10))
        { return false; }
        break;
    }
    case ELDDemoEffectOp::KillGrowth:
    case ELDDemoEffectOp::ControlGrowth:
        if (!Stats(F.Take(TEXT("stats")), Out.Stats, Check, Path + TEXT(".stats"))
            || !Check.Require((StatMask(Out.Stats) & ~(Bit(ELDDemoBonusStat::ADFlat) | Bit(ELDDemoBonusStat::APFlat)
                | Bit(ELDDemoBonusStat::ResistFlat))) == 0, Path,
                TEXT("match growth adds flat attack, power or resistance"))
            || (Out.GetOp() == ELDDemoEffectOp::KillGrowth
                && !F.Fixed(TEXT("assist_ratio"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 0, 10000)))
        { return false; }
        break;
    case ELDDemoEffectOp::SpeedFactor:
        // A10: below ExtraDistanceCm attacks/s, every StepRate adds RatioBp; Y18: every SecondaryRatioBp of move speed above
        // the base adds RatioBp.
        if (!TriggerField(F, Out.Trigger, {ELDDemoEffectTrigger::AttackSpeedBelow, ELDDemoEffectTrigger::MoveSpeedAbove})
            || !F.Fixed(TEXT("ratio"), TEXT("ratio"), TEXT("bp"), Out.RatioBp, 1)) { return false; }
        if (Out.Trigger == ELDDemoEffectTrigger::AttackSpeedBelow)
        {
            if (!F.Fraction(TEXT("threshold"), TEXT("attacks/s"), Out.ExtraDistanceCm, true)
                || !F.Fraction(TEXT("step"), TEXT("attacks/s"), Out.StepRate, true)
                || !Check.Require(Out.StepRate.Numerator > 0 && Out.ExtraDistanceCm.Numerator > 0, Path,
                    TEXT("an attack-speed factor needs a positive threshold and step"))) { return false; }
        }
        else if (!F.Fixed(TEXT("step_ratio"), TEXT("ratio"), TEXT("bp"), Out.SecondaryRatioBp, 1, 10000)) { return false; }
        break;
    case ELDDemoEffectOp::HitGrowth:
        if (!TriggerField(F, Out.Trigger, {ELDDemoEffectTrigger::BasicHit})
            || !IntInto(F, TEXT("count"), Out.Count, 1, 1000)
            || !Stats(F.Take(TEXT("stats")), Out.Stats, Check, Path + TEXT(".stats"))
            || !Check.Require((StatMask(Out.Stats) & ~(Bit(ELDDemoBonusStat::ADFlat) | Bit(ELDDemoBonusStat::APFlat)
                | Bit(ELDDemoBonusStat::AttackSpeedBonusRatio))) == 0, Path,
                TEXT("hit growth adds flat attack, power or attack speed"))) { return false; }
        break;
    case ELDDemoEffectOp::SkateBlade:
        if (!F.Fraction(TEXT("distance"), TEXT("cm"), Out.DistanceCm, true)
            || !F.Fixed(TEXT("base"), TEXT("points"), TEXT("p2"), Out.BaseP2)
            || !F.Fixed(TEXT("ap_ratio"), TEXT("ratio"), TEXT("bp"), Out.APRatioBp)
            || !Stats(F.Take(TEXT("stats")), Out.Stats, Check, Path + TEXT(".stats"))
            || !Check.Require((StatMask(Out.Stats) & ~TemporaryStats) == 0, Path, TEXT("skate blade stats must be temporary"))
            || !Check.Require(Out.BaseP2 > 0 || Out.APRatioBp > 0, Path, TEXT("skate blade needs damage")))
        { return false; }
        break;
    default:
        return Check.Require(false, Path, TEXT("unimplemented effect projection"));
    }
    return F.Done();
}

bool Effects(const FValue& Value, TArray<FLDDemoEffectDefinition>& Out, bool bCard, FOpMask& Mask,
    FCheck& Check, const FString& Path, bool bBuild = false)
{
    const TArray<FValue>* Rows;
    if (!Array(Value, Rows, Check, Path, 1, 8))
    {
        return false;
    }
    for (int32 I = 0; I < Rows->Num(); ++I)
    {
        FLDDemoEffectDefinition Definition;
        if (!Effect((*Rows)[I], Definition, bCard, Check, FString::Printf(TEXT("%s[%d]"), *Path, I), bBuild))
        {
            return false;
        }
        const FOpMask B = OpBit(Definition.GetOp());
        // A card may scale several terms of its host (one stat_scale row per term); every other operation appears once.
        const bool bOtherTerm = Definition.GetOp() == ELDDemoEffectOp::StatScale && !Out.ContainsByPredicate(
            [&Definition](const FLDDemoEffectDefinition& Row) { return Row.GetOp() == ELDDemoEffectOp::StatScale && Row.ScaleTerm == Definition.ScaleTerm; });
        if (!Check.Require(!(Mask & B).Any() || bOtherTerm, Path, TEXT("duplicate effect operation")))
        {
            return false;
        }
        Mask |= B;
        Out.Add(MoveTemp(Definition));
    }
    return true;
}

// #198: the single value set an active row carries beside its identity, target and windup.
bool Values(FFields& F, FLDDemoAbilityValues& Out, FOpMask ExpectedOps, FCheck& Check, const FString& Path)
{
    FOpMask Mask;
    return F.Fixed(TEXT("momentum_cost"), TEXT("momentum"), TEXT("p2"), Out.MomentumCostP2)
        && F.Fixed(TEXT("cooldown"), TEXT("ms"), TEXT("ms"), Out.CooldownMs, 1)
        && Effects(F.Take(TEXT("effects")), Out.Effects, false, Mask, Check, Path + TEXT(".effects"))
        && Check.Require(Mask == ExpectedOps, Path + TEXT(".effects"), TEXT("missing or extra effect; definition/target projection mismatch"));
}

// An active's element (none|fire|water|shock|chill|rot) and hit type (targeted|projectile|area|dash|self).
bool SkillElementField(FFields& F, ELDDemoSkillElement& Out, FCheck& Check, const FString& Path)
{
    FString Name;
    if (!F.Identifier(TEXT("element"), Name)) { return false; }
    using E = ELDDemoSkillElement;
    const TPair<const TCHAR*, E> Names[] = {{TEXT("none"), E::None}, {TEXT("fire"), E::Fire}, {TEXT("water"), E::Water},
        {TEXT("shock"), E::Shock}, {TEXT("chill"), E::Chill}, {TEXT("rot"), E::Rot}};
    for (const auto& Row : Names)
    {
        if (Name.Equals(Row.Key, ESearchCase::CaseSensitive)) { Out = Row.Value; return true; }
    }
    return Check.Require(false, Path + TEXT(".element"), TEXT("unknown skill element"));
}

bool HitTypeField(FFields& F, ELDDemoHitType& Out, FCheck& Check, const FString& Path)
{
    FString Name;
    if (!F.Identifier(TEXT("hit_type"), Name)) { return false; }
    using H = ELDDemoHitType;
    const TPair<const TCHAR*, H> Names[] = {{TEXT("targeted"), H::Targeted}, {TEXT("projectile"), H::Projectile},
        {TEXT("area"), H::Area}, {TEXT("dash"), H::Dash}, {TEXT("self"), H::Self}};
    for (const auto& Row : Names)
    {
        if (Name.Equals(Row.Key, ESearchCase::CaseSensitive)) { Out = Row.Value; return true; }
    }
    return Check.Require(false, Path + TEXT(".hit_type"), TEXT("unknown hit type"));
}

// Spec §6.3: distinct vocabulary keys as ELDCardVocab bits (DemoContent.CARD_VOCAB order).
bool VocabField(FFields& F, uint32& Out, int32 MinKeys, FCheck& Check, const FString& Path)
{
    static const TCHAR* const Names[] = {TEXT("basic_hit"), TEXT("combo3"), TEXT("skill_hit"), TEXT("skill_cast"), TEXT("reaction"), TEXT("element"), TEXT("dash"), TEXT("dash_contact"), TEXT("knockback"), TEXT("wall_impact"), TEXT("shield"), TEXT("shield_break"), TEXT("controlled"), TEXT("control"), TEXT("damaged"), TEXT("low_hp"), TEXT("kill"), TEXT("idle"), TEXT("ground"), TEXT("heal"), TEXT("momentum"), TEXT("attack_speed"), TEXT("move_speed"), TEXT("crit"), TEXT("armor"), TEXT("max_hp"), TEXT("area"), TEXT("range")};
    static_assert(UE_ARRAY_COUNT(Names) == int32(ELDCardVocab::Count));
    const TArray<FValue>* Rows;
    if (!Array(F.Take(TEXT("vocab")), Rows, Check, Path + TEXT(".vocab"), MinKeys, 8))
    {
        return false;
    }
    Out = 0;
    for (const FValue& Row : *Rows)
    {
        FString Name;
        if (!String(Row, Name, Check, Path + TEXT(".vocab"), 1, 63))
        {
            return false;
        }
        int32 Found = INDEX_NONE;
        for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
        {
            if (Name.Equals(Names[I], ESearchCase::CaseSensitive)) { Found = I; }
        }
        if (!Check.Require(Found != INDEX_NONE && (Out & (1u << Found)) == 0, Path + TEXT(".vocab"), TEXT("unknown or repeated vocabulary key")))
        {
            return false;
        }
        Out |= 1u << Found;
    }
    return true;
}

// One crafted delivery row: its target form, windup, element, hit type, vocabulary and value set.
bool Ability(const FValue& Value, FLDDemoAbilityDefinition& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    if (!NativeIdentity(F, TEXT("abilities"), Out.Id, Out.NativeId))
    {
        return false;
    }
    ELDDemoTargetMode Mode = ELDDemoTargetMode::Self;
    FOpMask ExpectedOps;
    using EOp = ELDDemoEffectOp;
    // Modular skill crafting: the delivery blanks LDSkillCraft composes their build cards into. One row per Q/W/E slot and
    // delivery (craft_<slot>_<delivery>); a slot's rows share the family cd_craft_<slot>.
    switch (Out.GetNativeId())
    {
    case ELDDemoAbilityId::CraftQGround: case ELDDemoAbilityId::CraftWGround: case ELDDemoAbilityId::CraftEGround:
        Mode = ELDDemoTargetMode::GroundPoint; ExpectedOps = OpBit(EOp::GroundImpact) | OpBit(EOp::Damage); break;
    case ELDDemoAbilityId::CraftQDirectional: case ELDDemoAbilityId::CraftWDirectional: case ELDDemoAbilityId::CraftEDirectional:
        Mode = ELDDemoTargetMode::DirectionProjectile; ExpectedOps = OpBit(EOp::Damage); break;
    case ELDDemoAbilityId::CraftQTargeted: case ELDDemoAbilityId::CraftWTargeted: case ELDDemoAbilityId::CraftETargeted:
        Mode = ELDDemoTargetMode::Unit; ExpectedOps = OpBit(EOp::Damage); break;
    case ELDDemoAbilityId::CraftQSelf: case ELDDemoAbilityId::CraftWSelf: case ELDDemoAbilityId::CraftESelf:
        ExpectedOps = OpBit(EOp::SelfArea) | OpBit(EOp::Damage); break;
    default:
        return Check.Require(false, Path, TEXT("unimplemented ability projection"));
    }
    if (!Target(F.Take(TEXT("target")), Out.Target, Check, Path + TEXT(".target"))
        || !Check.Require(Out.Target.Mode == Mode, Path, TEXT("wrong definition target"))
        || !F.Fixed(TEXT("windup"), TEXT("ms"), TEXT("ms"), Out.WindupMs)
        || !F.Identifier(TEXT("cooldown_family"), Out.CooldownFamily)
        || !Check.Require(Out.CooldownFamily == TEXT("cd_") + Out.Id.Left(7), Path, TEXT("wrong cooldown family"))
        || !SkillElementField(F, Out.Element, Check, Path) || !HitTypeField(F, Out.HitType, Check, Path)
        || !VocabField(F, Out.VocabMask, 0, Check, Path)
        || !Values(F, Out.Values, ExpectedOps, Check, Path))
    {
        return false;
    }
    return F.Done();
}

// #198: one point of each stat adds exactly these bonuses.
bool StatDefinition(const FValue& Value, FLDDemoStatDefinition& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    if (!NativeIdentity(F, TEXT("stats"), Out.Id, Out.NativeId)
        || !Stats(F.Take(TEXT("per_point")), Out.PerPoint, Check, Path + TEXT(".per_point")) || !F.Done())
    {
        return false;
    }
    using S = ELDDemoBonusStat;
    uint32 Expected = 0;
    switch (Out.GetNativeId())
    {
    case ELDDemoStatId::StatPhysique: Expected = Bit(S::MaxHPFlat) | Bit(S::HPRegenFlat); break;
    case ELDDemoStatId::StatThickSkin: Expected = Bit(S::ResistFlat); break;
    case ELDDemoStatId::StatStrength: Expected = Bit(S::ADFlat) | Bit(S::CritChanceBonusRatio); break;
    case ELDDemoStatId::StatBrains: Expected = Bit(S::APFlat) | Bit(S::CooldownHasteFlat) | Bit(S::MomentumRegenFlat); break;
    case ELDDemoStatId::StatAgility: Expected = Bit(S::AttackSpeedBonusRatio) | Bit(S::MoveSpeedBonusRatio); break;
    default: return Check.Require(false, Path, TEXT("unimplemented stat projection"));
    }
    return Check.Require(StatMask(Out.PerPoint) == Expected, Path, TEXT("wrong stat bonuses"));
}

// Modular skill crafting (DemoContent._validate_build_card): a build card is a self-contained bundle. Its riders ride a
// damaging hit it carries itself; its pull turns a knockback it carries; its zone carries a payload and pulses from its start
// through its life, any burn beating with it; its creations and riders keep the plain forms the composer merges (no delayed or
// centre-only momentum, no dynamite bag, no trap wire, no pull damage).
bool BuildShape(const FLDDemoCardDefinition& Card, const FOpMask& Mask, FCheck& Check, const FString& Path)
{
    const auto Has = [&Mask](ELDDemoEffectOp Op) { return (Mask & OpBit(Op)).Any(); };
    const FOpMask Riders = OpBit(ELDDemoEffectOp::MomentumGain) | OpBit(ELDDemoEffectOp::MomentumSteal)
        | OpBit(ELDDemoEffectOp::DashBack) | OpBit(ELDDemoEffectOp::SkillLifesteal) | OpBit(ELDDemoEffectOp::Swap);
    const FOpMask ZonePayloads = OpBit(ELDDemoEffectOp::ZoneDamage) | OpBit(ELDDemoEffectOp::ZoneSlow)
        | OpBit(ELDDemoEffectOp::ZoneBurn) | OpBit(ELDDemoEffectOp::ZoneWet);
    // Rule 1: a flight shaper that also shapes knocked bodies names the flies term, so its host has a flight or a push
    // (wall_bounce also turns the host's bags and walls, so it fits any host).
    const FOpMask FlightShapers = OpBit(ELDDemoEffectOp::ProjectileReturn)
        | OpBit(ELDDemoEffectOp::ProjectileFlightAmp) | OpBit(ELDDemoEffectOp::ProjectilePierce);
    if (!Check.Require(!(Mask & Riders).Any() || Has(ELDDemoEffectOp::Damage), Path,
            TEXT("a build card's momentum, dash-back, lifesteal or swap rides a damaging hit it carries"))
        || !Check.Require(!(Mask & FlightShapers).Any() || (Card.RequiresMask & (1u << uint32(ELDSkillClause::Flies))) != 0, Path,
            TEXT("a build card shaping flights and knocked bodies requires a host that flies"))
        || !Check.Require(!Has(ELDDemoEffectOp::Pull) || Has(ELDDemoEffectOp::Knockback), Path,
            TEXT("a build card's pull turns a knockback it carries"))
        || !Check.Require(Has(ELDDemoEffectOp::Zone) == (Mask & ZonePayloads).Any(), Path,
            TEXT("a build card's zone carries a payload and a zone payload its zone")))
    {
        return false;
    }
    const FLDDemoEffectDefinition* Zone = Card.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Row)
        { return Row.GetOp() == ELDDemoEffectOp::Zone; });
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        bool bPlain = true;
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Zone:
            bPlain = Effect.DelayMs == 0 && int64(Effect.Count) * Effect.IntervalMs == Effect.DurationMs;
            break;
        case ELDDemoEffectOp::ZoneBurn:
            bPlain = Zone && Effect.IntervalMs == Zone->IntervalMs;
            break;
        case ELDDemoEffectOp::Pull:
            bPlain = Effect.BaseP2 == 0 && Effect.ADRatioBp == 0;
            break;
        case ELDDemoEffectOp::MomentumGain:
            bPlain = !Effect.bCenterOnly;
            break;
        case ELDDemoEffectOp::MomentumSteal:
            bPlain = Effect.DelayMs == 0 && Effect.ExtraDurationMs == 0;
            break;
        case ELDDemoEffectOp::Bag:
            bPlain = Effect.RatioBp == 0;
            break;
        case ELDDemoEffectOp::ContactTrap:
            bPlain = Effect.ExtraDistanceCm.Numerator == 0;
            break;
        case ELDDemoEffectOp::Dash:
            bPlain = Effect.ExtraDurationMs == 0;
            break;
        case ELDDemoEffectOp::StatScale:
            // A scaled term the host may lack is carried by the same card (its shield, knockback, damage or control), or a
            // displacement the card requires of its host.
            switch (ELDSkillScaleTerm(Effect.ScaleTerm))
            {
            case ELDSkillScaleTerm::Shield: bPlain = Has(ELDDemoEffectOp::Shield); break;
            case ELDSkillScaleTerm::ImpactDamage: case ELDSkillScaleTerm::Knockback:
                bPlain = Has(ELDDemoEffectOp::Knockback) || (Card.RequiresMask & (1u << uint32(ELDSkillClause::Displace))) != 0;
                break;
            case ELDSkillScaleTerm::Momentum: bPlain = Has(ELDDemoEffectOp::Damage); break;
            // Rule 1: a flight's speed and a knocked body's distance belong to a host that flies.
            case ELDSkillScaleTerm::FlightSpeed: case ELDSkillScaleTerm::KnockbackDistance:
                bPlain = (Card.RequiresMask & (1u << uint32(ELDSkillClause::Flies))) != 0;
                break;
            case ELDSkillScaleTerm::Control:
                bPlain = Has(ELDDemoEffectOp::Stun) || Has(ELDDemoEffectOp::Slow) || Has(ELDDemoEffectOp::Knockback);
                break;
            default: break;
            }
            break;
        default:
            break;
        }
        if (!Check.Require(bPlain, Path, TEXT("a build card's effect takes the plain form the composer merges")))
        {
            return false;
        }
    }
    return true;
}

// Spec §6-§7: one build card row (DemoContent._validate_cards refuses the same shapes).
bool Card(const FValue& Value, FLDDemoCardDefinition& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    FString Form, Type;
    if (!NativeIdentity(F, TEXT("cards"), Out.Id, Out.NativeId) || !F.Text(TEXT("form"), Form) || !F.Text(TEXT("type"), Type))
    {
        return false;
    }
    // Indexed by ELDCardForm (0 retired).
    static const TCHAR* const Forms[] = {TEXT(""), TEXT("skill"), TEXT("dash"), TEXT("body"), TEXT("medal"), TEXT("build")};
    static const TCHAR* const Types[] = {TEXT("trigger"), TEXT("modify"), TEXT("convert"), TEXT("grow"), TEXT("element")};
    static_assert(UE_ARRAY_COUNT(Forms) == int32(ELDCardForm::Count) && UE_ARRAY_COUNT(Types) == int32(ELDCardType::Count));
    int32 FormIndex = INDEX_NONE, TypeIndex = INDEX_NONE;
    for (int32 I = 1; I < UE_ARRAY_COUNT(Forms); ++I) { if (Form.Equals(Forms[I], ESearchCase::CaseSensitive)) { FormIndex = I; } }
    for (int32 I = 0; I < UE_ARRAY_COUNT(Types); ++I) { if (Type.Equals(Types[I], ESearchCase::CaseSensitive)) { TypeIndex = I; } }
    if (!Check.Require(FormIndex != INDEX_NONE, Path + TEXT(".form"), TEXT("unknown card form"))
        || !Check.Require(TypeIndex != INDEX_NONE, Path + TEXT(".type"), TEXT("unknown card type"))
        || !VocabField(F, Out.VocabMask, 0, Check, Path))
    {
        return false;
    }
    Out.Form = ELDCardForm(FormIndex);
    Out.Type = ELDCardType(TypeIndex);
    // The stat an installed copy adds one point to (exactly one of the five).
    {
        struct FStatName { const TCHAR* Name; ELDDemoStatId Stat; };
        static const FStatName StatNames[] = {{TEXT("stat_physique"), ELDDemoStatId::StatPhysique},
            {TEXT("stat_thick_skin"), ELDDemoStatId::StatThickSkin}, {TEXT("stat_strength"), ELDDemoStatId::StatStrength},
            {TEXT("stat_brains"), ELDDemoStatId::StatBrains}, {TEXT("stat_agility"), ELDDemoStatId::StatAgility}};
        FString StatName;
        if (!F.Text(TEXT("stat"), StatName)) { return false; }
        const FStatName* Found = nullptr;
        for (const FStatName& Row : StatNames) { if (StatName.Equals(Row.Name, ESearchCase::CaseSensitive)) { Found = &Row; } }
        if (!Check.Require(Found != nullptr, Path + TEXT(".stat"), TEXT("a card names one of the five stats"))) { return false; }
        Out.StatNativeId = uint8(Found->Stat);
    }
    if (F.Has(TEXT("choose_element")))
    {
        const TArray<FValue>* Rows;
        if (!Array(F.Take(TEXT("choose_element")), Rows, Check, Path + TEXT(".choose_element"), 2, 5))
        {
            return false;
        }
        for (const FValue& Row : *Rows)
        {
            FString Name;
            ELDDemoElement Element = ELDDemoElement::None;
            if (!String(Row, Name, Check, Path + TEXT(".choose_element"), 1, 63)
                || !Check.Require(ElementField(Name, Element) && !Out.ChooseElements.Contains(Element), Path + TEXT(".choose_element"),
                    TEXT("unknown or repeated element")))
            {
                return false;
            }
            Out.ChooseElements.Add(Element);
        }
    }
    // Spec §7.2: a skill card may fit only hosts of some deliveries or hosts that control.
    if (F.Has(TEXT("host_hit_types")))
    {
        static const TCHAR* const HitTypes[] = {TEXT("targeted"), TEXT("projectile"), TEXT("area"), TEXT("dash"), TEXT("self")};
        const TArray<FValue>* Rows;
        if (!Array(F.Take(TEXT("host_hit_types")), Rows, Check, Path + TEXT(".host_hit_types"), 1, 4)) { return false; }
        for (const FValue& Row : *Rows)
        {
            FString Name;
            int32 Index = INDEX_NONE;
            if (!String(Row, Name, Check, Path + TEXT(".host_hit_types"), 1, 63)) { return false; }
            for (int32 I = 0; I < UE_ARRAY_COUNT(HitTypes); ++I) { if (Name.Equals(HitTypes[I], ESearchCase::CaseSensitive)) { Index = I; } }
            if (!Check.Require(Index != INDEX_NONE && (Out.HostHitTypes & (1u << Index)) == 0, Path + TEXT(".host_hit_types"),
                TEXT("unknown or repeated host hit type"))) { return false; }
            Out.HostHitTypes |= uint8(1u << Index);
        }
    }
    // Modular skill crafting: the host terms a build card requires.
    if (F.Has(TEXT("requires")))
    {
        static const TCHAR* const Clauses[] = {TEXT("damage"), TEXT("displace"), TEXT("hard_control"), TEXT("slow"), TEXT("element"),
            TEXT("zone"), TEXT("bag"), TEXT("trap"), TEXT("creation"), TEXT("projectile"), TEXT("shield"), TEXT("self_move"),
            TEXT("burn"), TEXT("self_gain"), TEXT("anchor"), TEXT("flies")};
        static_assert(UE_ARRAY_COUNT(Clauses) == int32(ELDSkillClause::Count), "one name per host term");
        const TArray<FValue>* Rows;
        if (!Array(F.Take(TEXT("requires")), Rows, Check, Path + TEXT(".requires"), 1, 4)) { return false; }
        for (const FValue& Row : *Rows)
        {
            FString Name;
            int32 Index = INDEX_NONE;
            if (!String(Row, Name, Check, Path + TEXT(".requires"), 1, 63)) { return false; }
            for (int32 I = 0; I < UE_ARRAY_COUNT(Clauses); ++I) { if (Name.Equals(Clauses[I], ESearchCase::CaseSensitive)) { Index = I; } }
            if (!Check.Require(Index != INDEX_NONE && (Out.RequiresMask & (1u << Index)) == 0, Path + TEXT(".requires"),
                TEXT("unknown or repeated host term"))) { return false; }
            Out.RequiresMask |= uint16(1u << Index);
        }
    }
    if (!Check.Require(Out.Form == ELDCardForm::Build || Out.RequiresMask == 0, Path,
        TEXT("only a build card requires host terms"))) { return false; }
    if (!OptionalFlag(F, TEXT("host_control"), Out.bHostControl)) { return false; }
    if (!OptionalFlag(F, TEXT("camp"), Out.bCamp)) { return false; }
    if (!Check.Require(Out.Form == ELDCardForm::Skill || (Out.HostHitTypes == 0 && !Out.bHostControl), Path,
        TEXT("only a skill card limits its host")))
    {
        return false;
    }
    FOpMask Mask;
    const bool bBuild = Out.Form == ELDCardForm::Build;
    if (!Effects(F.Take(TEXT("effects")), Out.Effects, true, Mask, Check, Path + TEXT(".effects"), bBuild)
        || !Check.Require(!bBuild || (Mask & ~OpBit(ELDDemoEffectOp::CraftCost)).Any(), Path,
            TEXT("a build card carries a payload or a modifier beside its costs")))
    {
        return false;
    }
    if (bBuild && !BuildShape(Out, Mask, Check, Path))
    {
        return false;
    }
    for (const FLDDemoEffectDefinition& Effect : Out.Effects)
    {
        // A build card's burn and breach are payloads in their active form (Effect checked their stacks).
        const bool bStacks = !bBuild && (Effect.GetOp() == ELDDemoEffectOp::Burn || Effect.GetOp() == ELDDemoEffectOp::Breach);
        if (!Check.Require(!bStacks || (Effect.BasicCount > 0 && Effect.Count == 0), Path,
            TEXT("a card applies its stacks with each primary basic hit")))
        {
            return false;
        }
    }
    return Check.Require(!(Mask & ~FormOps[FormIndex]).Any(), Path, TEXT("an operation outside the card's form"))
        && Check.Require(Out.ChooseElements.IsEmpty() != (Mask & (OpBit(ELDDemoEffectOp::ElementAura) | OpBit(ELDDemoEffectOp::GroundMark))).Any(),
            Path, TEXT("an element aura or an element ground names its element choices and nothing else does"))
        && F.Done();
}

bool Cards(const FValue& Value, TArray<FLDDemoCardDefinition>& Out, FCheck& Check)
{
    const TArray<FValue>* Rows;
    if (!Array(Value, Rows, Check, TEXT("content.cards"), 1, 160))
    {
        return false;
    }
    int64 BuildZoneIntervalMs = 0;
    for (int32 I = 0; I < Rows->Num(); ++I)
    {
        FLDDemoCardDefinition Row;
        const FString Path = FString::Printf(TEXT("content.cards[%d]"), I);
        if (!Card((*Rows)[I], Row, Check, Path)
            || !Check.Require(Out.IsEmpty() || Out.Last().NativeId < Row.NativeId, Path,
                TEXT("cards are listed once each in ascending native ID order")))
        {
            return false;
        }
        // Modular skill crafting: every build card's zone pulses at one interval, so the composer lays copies back to back.
        for (const FLDDemoEffectDefinition& Effect : Row.Effects)
        {
            if (Row.Form != ELDCardForm::Build || Effect.GetOp() != ELDDemoEffectOp::Zone) { continue; }
            if (BuildZoneIntervalMs == 0) { BuildZoneIntervalMs = Effect.IntervalMs; }
            if (!Check.Require(Effect.IntervalMs == BuildZoneIntervalMs, Path, TEXT("build card zones pulse at one interval")))
            {
                return false;
            }
        }
        Out.Add(MoveTemp(Row));
    }
    return true;
}

// Recipes (LDSkillCraft::MatchRecipe), in author order: each names its delivery (or any) and the build cards a skill must
// hold, each at least its copies (a card with element choices may name the element its copies hold); a body recipe
// (delivery "body", Phase 4 P4-A, LDSkillCraft::BodyRecipe) names body cards the body must hold and adds body-card rows.
// DemoContent._validate_recipes refuses the same rows.
bool Recipes(const FValue& Value, const TArray<FLDDemoCardDefinition>& Cards, TArray<FLDDemoRecipeDefinition>& Out, FCheck& Check)
{
    const TArray<FValue>* Rows;
    if (!Array(Value, Rows, Check, TEXT("content.recipes"), 0, 64))
    {
        return false;
    }
    static const ELDDemoTargetMode Modes[] = {ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::Unit, ELDDemoTargetMode::Self};
    static const TCHAR* ModeNames[] = {TEXT("GroundPoint"), TEXT("DirectionProjectile"), TEXT("Unit"), TEXT("Self")};
    // The one interval every build card's zone pulses at (Cards); a recipe's own zone pulses at it too.
    int64 BuildZoneIntervalMs = 0;
    for (const FLDDemoCardDefinition& Card : Cards)
    {
        const FLDDemoEffectDefinition* Zone = Card.Form != ELDCardForm::Build ? nullptr
            : Card.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Zone; });
        if (Zone && BuildZoneIntervalMs == 0) { BuildZoneIntervalMs = Zone->IntervalMs; }
    }
    for (int32 I = 0; I < Rows->Num(); ++I)
    {
        const FString Path = FString::Printf(TEXT("content.recipes[%d]"), I);
        FFields F(Check, (*Rows)[I], Path);
        FLDDemoRecipeDefinition Row;
        FString Delivery;
        const TArray<FValue>* Entries = nullptr;
        if (!F.Identifier(TEXT("id"), Row.Id) || !F.Text(TEXT("delivery"), Delivery)
            || !Array(F.Take(TEXT("cards")), Entries, Check, Path + TEXT(".cards"), 1, 6)
            || !Check.Require(Row.Id.StartsWith(TEXT("recipe_"), ESearchCase::CaseSensitive)
                && !Out.ContainsByPredicate([&Row](const FLDDemoRecipeDefinition& Other) { return Other.Id == Row.Id; }),
                Path, TEXT("a recipe id starts with recipe_ and appears once")))
        {
            return false;
        }
        Row.bBody = Delivery.Equals(TEXT("body"), ESearchCase::CaseSensitive);
        Row.bAnyDelivery = Delivery.Equals(TEXT("any"), ESearchCase::CaseSensitive);
        int32 Named = INDEX_NONE;
        for (int32 M = 0; M < UE_ARRAY_COUNT(ModeNames); ++M)
        {
            if (Delivery.Equals(ModeNames[M], ESearchCase::CaseSensitive)) { Named = M; }
        }
        if (!Check.Require(Row.bBody || Row.bAnyDelivery || Named != INDEX_NONE, Path + TEXT(".delivery"), TEXT("unknown crafted delivery")))
        {
            return false;
        }
        if (Named != INDEX_NONE) { Row.Delivery = Modes[Named]; }
        // The deliveries that fit every card of the row (a body recipe has none: its cards sit on the body).
        TArray<ELDDemoTargetMode> Fitting;
        for (const ELDDemoTargetMode Mode : Modes)
        {
            if (!Row.bBody && (Row.bAnyDelivery || Mode == Row.Delivery)) { Fitting.Add(Mode); }
        }
        int32 Copies = 0;
        for (int32 E = 0; E < Entries->Num(); ++E)
        {
            FFields Entry(Check, (*Entries)[E], FString::Printf(TEXT("%s.cards[%d]"), *Path, E));
            FString Card, ElementName;
            int32 Count = 0;
            ELDDemoElement Element = ELDDemoElement::None;
            if (!Entry.Identifier(TEXT("card"), Card) || !Entry.SmallInt(TEXT("copies"), Count, 1, 6)
                || (Entry.Has(TEXT("element")) && (!Entry.Text(TEXT("element"), ElementName)
                    || !Check.Require(ElementField(ElementName, Element), Entry.Path + TEXT(".element"), TEXT("unknown element"))))
                || !Entry.Done())
            {
                return false;
            }
            const FLDDemoCardDefinition* Definition = Cards.FindByPredicate([&Card](const FLDDemoCardDefinition& Item) { return Item.Id == Card; });
            const FName Name(*Card);
            if (!Check.Require(Definition && Definition->Form == (Row.bBody ? ELDCardForm::Body : ELDCardForm::Build), Entry.Path,
                    Row.bBody ? TEXT("a body recipe names body cards") : TEXT("a recipe names build cards"))
                || !Check.Require(Element == ELDDemoElement::None || Definition->ChooseElements.Contains(Element), Entry.Path,
                    TEXT("a recipe names only an element its card offers"))
                || !Check.Require(!Row.Cards.ContainsByPredicate([&Name, Element](const FLDDemoRecipeCard& Other)
                    { return Other.Card == Name && Other.Element == Element; }), Entry.Path, TEXT("a recipe names each card (and element) once")))
            {
                return false;
            }
            if (!Row.bBody) { Fitting.RemoveAll([Definition](ELDDemoTargetMode Mode) { return !LDSkillCraft::Fits(Mode, *Definition); }); }
            Row.Cards.Add({Name, Count, Element});
            Copies += Count;
        }
        const bool bSame = Out.ContainsByPredicate([&Row](const FLDDemoRecipeDefinition& Other)
        {
            if (Other.bBody != Row.bBody || Other.bAnyDelivery != Row.bAnyDelivery
                || (!Row.bBody && !Row.bAnyDelivery && Other.Delivery != Row.Delivery)
                || Other.Cards.Num() != Row.Cards.Num()) { return false; }
            for (const FLDDemoRecipeCard& Card : Row.Cards)
            {
                if (!Other.Cards.ContainsByPredicate([&Card](const FLDDemoRecipeCard& Item)
                    { return Item.Card == Card.Card && Item.Element == Card.Element && Item.Copies == Card.Copies; })) { return false; }
            }
            return true;
        });
        if (!Check.Require(Copies >= 2, Path, TEXT("a recipe names a combination of at least two copies"))
            || !Check.Require(Row.bBody || !Fitting.IsEmpty(), Path, TEXT("no delivery fits every card of the recipe"))
            || !Check.Require(!bSame, Path, TEXT("an earlier recipe has the same delivery and cards")))
        {
            return false;
        }
        // What the completed recipe adds (LDSkillCraft::RecipeRows): build-card rows in the plain forms the composer merges,
        // free of cost. Its zone rows join the ground layer of one of its cards (layer_card): a zone payload joins that card's
        // zone, a zone of its own stands on a card without one. Its ground_mark leaves its ground_element.
        FString LayerName, GroundName;
        if ((F.Has(TEXT("layer_card")) && !F.Identifier(TEXT("layer_card"), LayerName))
            || (F.Has(TEXT("ground_element")) && (!F.Text(TEXT("ground_element"), GroundName)
                || !Check.Require(ElementField(GroundName, Row.GroundElement), Path + TEXT(".ground_element"), TEXT("unknown element")))))
        {
            return false;
        }
        FOpMask Mask;
        if (!Effects(F.Take(TEXT("effects")), Row.Effects, true, Mask, Check, Path + TEXT(".effects"), !Row.bBody)) { return false; }
        const auto HasOp = [&Mask](ELDDemoEffectOp Op) { return (Mask & OpBit(Op)).Any(); };
        // A body recipe adds body-card rows, free of cost, and no ground: its rows act as one more body card (BodyRecipe).
        if (Row.bBody)
        {
            if (!Check.Require(!HasOp(ELDDemoEffectOp::CraftCost) && !HasOp(ELDDemoEffectOp::HpCost)
                    && !(Mask & ~FormOps[int32(ELDCardForm::Body)]).Any(), Path + TEXT(".effects"),
                    TEXT("a body recipe adds body-card operations and costs nothing"))
                || !Check.Require(LayerName.IsEmpty() && Row.GroundElement == ELDDemoElement::None, Path,
                    TEXT("a body recipe joins no ground layer and leaves no ground")))
            {
                return false;
            }
            if (!F.Done()) { return false; }
            Out.Add(MoveTemp(Row));
            continue;
        }
        const FOpMask ZonePayloads = OpBit(ELDDemoEffectOp::ZoneDamage) | OpBit(ELDDemoEffectOp::ZoneSlow)
            | OpBit(ELDDemoEffectOp::ZoneBurn) | OpBit(ELDDemoEffectOp::ZoneWet);
        const FOpMask Riders = OpBit(ELDDemoEffectOp::MomentumGain) | OpBit(ELDDemoEffectOp::MomentumSteal)
            | OpBit(ELDDemoEffectOp::DashBack) | OpBit(ELDDemoEffectOp::SkillLifesteal) | OpBit(ELDDemoEffectOp::Swap)
            | OpBit(ELDDemoEffectOp::Pull);
        const auto IsZone = [](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Zone; };
        const FLDDemoCardDefinition* Layer = LayerName.IsEmpty() ? nullptr
            : Cards.FindByPredicate([&LayerName](const FLDDemoCardDefinition& Item) { return Item.Id == LayerName; });
        const FLDDemoEffectDefinition* LayerZone = Layer ? Layer->Effects.FindByPredicate(IsZone) : nullptr;
        const FLDDemoEffectDefinition* OwnZone = Row.Effects.FindByPredicate(IsZone);
        const FLDDemoEffectDefinition* Zone = OwnZone ? OwnZone : LayerZone;
        const bool bZoneRows = HasOp(ELDDemoEffectOp::Zone) || (Mask & ZonePayloads).Any();
        if (!Check.Require(!HasOp(ELDDemoEffectOp::CraftCost) && !(Mask & ~FormOps[int32(ELDCardForm::Build)]).Any(), Path + TEXT(".effects"),
                TEXT("a recipe adds build-card operations and costs nothing"))
            || !Check.Require(!(Mask & Riders).Any(), Path + TEXT(".effects"), TEXT("a recipe adds no rider that needs a hit or a push of its own"))
            || !Check.Require(HasOp(ELDDemoEffectOp::GroundMark) == (Row.GroundElement != ELDDemoElement::None), Path,
                TEXT("a recipe ground names its element and nothing else does"))
            || !Check.Require(bZoneRows == !LayerName.IsEmpty(), Path, TEXT("a recipe's zone rows name the card whose ground they join, and only they do"))
            || !Check.Require(LayerName.IsEmpty() || (Layer && Row.Cards.ContainsByPredicate([&LayerName](const FLDDemoRecipeCard& Item)
                { return Item.Card == FName(*LayerName); })), Path + TEXT(".layer_card"), TEXT("a recipe's layer card is one of its cards"))
            || !Check.Require(!Layer || ((OwnZone == nullptr) == (LayerZone != nullptr) && (Mask & ZonePayloads).Any()), Path,
                TEXT("a recipe's zone payload joins its layer card's zone; a zone of its own stands on a layer without one")))
        {
            return false;
        }
        Row.LayerCard = Layer ? uint16(Layer->NativeId) : 0;
        for (const FLDDemoEffectDefinition& Effect : Row.Effects)
        {
            const bool bPlain = Effect.GetOp() == ELDDemoEffectOp::Zone
                ? Effect.DelayMs == 0 && int64(Effect.Count) * Effect.IntervalMs == Effect.DurationMs
                    && (BuildZoneIntervalMs == 0 || Effect.IntervalMs == BuildZoneIntervalMs)
                : Effect.GetOp() != ELDDemoEffectOp::ZoneBurn || (Zone && Effect.IntervalMs == Zone->IntervalMs);
            if (!Check.Require(bPlain, Path + TEXT(".effects"), TEXT("a build card's effect takes the plain form the composer merges")))
            {
                return false;
            }
        }
        if (!F.Done())
        {
            return false;
        }
        Out.Add(MoveTemp(Row));
    }
    return true;
}

bool ValidateDisplayText(const FString& Text,bool bAllowDigits,FCheck& Check,const FString& Path);

bool MonsterSkill(const FValue& Value, FLDDemoMonsterSkill& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    FString Pattern;
    const TCHAR* Names[] = {TEXT("Enrage"),TEXT("Cone"),TEXT("Charge"),TEXT("Projectile"),TEXT("Guard"),TEXT("Circle"),TEXT("SweepLine"),TEXT("EchoCircle"),TEXT("Fan"),TEXT("DoubleCircle"),TEXT("RotatingCone")};
    if (!F.Text(TEXT("pattern"), Pattern)) { return false; }
    int32 Index = INDEX_NONE;
    for (int32 I=0; I<UE_ARRAY_COUNT(Names); ++I) { if (Pattern==Names[I]) { Index=I; break; } }
    if (!Check.Require(Index!=INDEX_NONE,Path,TEXT("unknown monster attack pattern"))) { return false; }
    Out.Pattern=static_cast<ELDMonsterPattern>(Index+1);
    return F.Text(TEXT("name"),Out.Name)
        && Check.Require(Out.Name.Len()<=64,Path,TEXT("monster skill name exceeds its display bound"))
        && ValidateDisplayText(Out.Name,false,Check,Path)
        && F.Int(TEXT("every"),Out.Every,1,100)
        && F.Fixed(TEXT("windup"),TEXT("ms"),TEXT("ms"),Out.WindupMs,1)
        && F.Fixed(TEXT("recovery"),TEXT("ms"),TEXT("ms"),Out.RecoveryMs,1)
        && F.Fixed(TEXT("ratio"),TEXT("ratio"),TEXT("bp"),Out.RatioBp,1,22500)
        && F.Fraction(TEXT("range"),TEXT("cm"),Out.RangeCm,true)
        && F.Fraction(TEXT("radius"),TEXT("cm"),Out.RadiusCm,true)
        && F.Int(TEXT("angle"),Out.AngleDegrees,1,180)
        && F.Int(TEXT("pulses"),Out.Pulses,1,3)
        && F.Fixed(TEXT("pulse_interval"),TEXT("ms"),TEXT("ms"),Out.PulseIntervalMs,1)
        && F.Int(TEXT("pulse_angle"),Out.PulseAngleDegrees,0,120)
        && F.Fraction(TEXT("offset"),TEXT("cm"),Out.OffsetCm)
        && F.Fixed(TEXT("passive"),TEXT("ratio"),TEXT("bp"),Out.PassiveBp,0,10000)
        && F.Fixed(TEXT("evolved_passive"),TEXT("ratio"),TEXT("bp"),Out.EvolvedPassiveBp,0,10000)
        && F.Fixed(TEXT("low_hp_threshold"),TEXT("ratio"),TEXT("bp"),Out.LowHPThresholdBp,0,10000)
        && F.Fixed(TEXT("low_hp_haste"),TEXT("ratio"),TEXT("bp"),Out.LowHPHasteBp,0,10000)
        && F.Fixed(TEXT("guard_duration"),TEXT("ms"),TEXT("ms"),Out.GuardDurationMs,1)
        && F.Int(TEXT("evolve_stage"),Out.EvolveStage,1,255)
        && F.Int(TEXT("echo_stage"),Out.EchoStage,1,255)
        && F.Fixed(TEXT("echo_delay"),TEXT("ms"),TEXT("ms"),Out.EchoDelayMs,1)
        && F.Fixed(TEXT("echo_ratio"),TEXT("ratio"),TEXT("bp"),Out.EchoRatioBp,1,22500)
        && F.Fixed(TEXT("evolved_slow"),TEXT("ratio"),TEXT("bp"),Out.EvolvedSlowBp,0,10000)
        && F.Fixed(TEXT("evolved_slow_duration"),TEXT("ms"),TEXT("ms"),Out.EvolvedSlowMs,1)
        && F.Fraction(TEXT("projectile_speed"),TEXT("cm/s"),Out.ProjectileSpeedCmPerSec,true)
        && Check.Require(Out.RatioBp*Out.Pulses<=22500,Path,TEXT("monster skill exceeds its total damage budget"))
        && F.Done();
}

bool Monster(const FValue& Value, FLDDemoMonsterDefinition& Out, FCheck& Check, const FString& Path)
{
    FFields F(Check, Value, Path);
    FString Tier;
    if (!NativeIdentity(F, TEXT("monsters"), Out.Id, Out.NativeId) || !F.Text(TEXT("tier"), Tier)
        || !Check.Require(LDCampGrowth::ParseTier(Tier, Out.Tier), Path, TEXT("unknown camp tier")))
    {
        return false;
    }
    return MonsterSkill(F.Take(TEXT("skill")), Out.Skill, Check, Path+TEXT(".skill"))
        && F.Int(TEXT("count_per_camp"), Out.CountPerCamp, 1)
        && F.Fixed(TEXT("hp"), TEXT("hp"), TEXT("p2"), Out.HPP2, 1)
        && F.Fixed(TEXT("resist"), TEXT("points"), TEXT("p2"), Out.ResistP2)
        && F.Fixed(TEXT("attack"), TEXT("points"), TEXT("p2"), Out.AttackP2, 1)
        && F.Fraction(TEXT("attack_speed"), TEXT("attacks/s"), Out.AttackSpeed, true)
        && F.Fixed(TEXT("attack_windup"), TEXT("ms"), TEXT("ms"), Out.AttackWindupMs, 1)
        && F.Int(TEXT("attack_interval_ms"), Out.AttackIntervalMs, 1)
        && F.Fraction(TEXT("attack_range"), TEXT("cm"), Out.AttackRangeCm, true)
        && F.Fraction(TEXT("move_speed"), TEXT("cm/s"), Out.MoveSpeedCmPerSec, true)
        && F.Fraction(TEXT("collision_radius"), TEXT("cm"), Out.CollisionRadiusCm, true)
        && F.Fraction(TEXT("leash_radius"), TEXT("cm"), Out.LeashRadiusCm, true)
        && F.Fraction(TEXT("perception_radius"), TEXT("cm"), Out.PerceptionRadiusCm, true)
        && F.Fixed(TEXT("lose_target_grace"), TEXT("ms"), TEXT("ms"), Out.LoseTargetGraceMs, 1)
        && F.Int(TEXT("reward_xp"), Out.RewardXP)
        && F.Fraction(TEXT("hp_regen"), TEXT("hp/s"), Out.HPRegenPerSec)
        && F.Fixed(TEXT("ap"), TEXT("points"), TEXT("p2"), Out.APP2, 0, 0)
        && F.Fixed(TEXT("crit_chance"), TEXT("ratio"), TEXT("bp"), Out.CritChanceBp, 0, 0)
        && Check.Require(Out.HPRegenPerSec.Numerator == 0,
            Path, TEXT("unsupported monster regeneration")) && F.Done();
}

// Mirrors DemoContent.display_text: invisible, control, bidirectional and astral characters are
// refused, braces are reserved by FText formatting, and description numbers come from typed fields.
bool ValidateDisplayText(const FString& Text, bool bAllowDigits, FCheck& Check, const FString& Path)
{
    for (const TCHAR C : Text)
    {
        const uint32 Code = static_cast<uint32>(C);
        const bool bForbidden = Code < 0x20 || (Code >= 0x7f && Code <= 0x9f) || (Code >= 0x200b && Code <= 0x200f)
            || (Code >= 0x2028 && Code <= 0x202e) || (Code >= 0x2060 && Code <= 0x206f) || Code == 0xfeff
            || Code == TEXT('{') || Code == TEXT('}') || (Code >= 0xd800 && Code <= 0xdfff);
        if (!Check.Require(!bForbidden, Path, TEXT("display text contains a forbidden character")))
        {
            return false;
        }
    }
    const auto IsEdgeSpace = [](TCHAR C) { return C == TEXT(' ') || static_cast<uint32>(C) == 0x3000; };
    if (!Check.Require(!Text.IsEmpty() && !IsEdgeSpace(Text[0]) && !IsEdgeSpace(Text[Text.Len() - 1]),
        Path, TEXT("display text has leading or trailing space")))
    {
        return false;
    }
    for (const TCHAR C : Text)
    {
        const uint32 Code = static_cast<uint32>(C);
        const bool bDigit = (Code >= TEXT('0') && Code <= TEXT('9')) || (Code >= 0xff10 && Code <= 0xff19);
        if (!Check.Require(bAllowDigits || !bDigit, Path,
            TEXT("display description contains digits; numbers come from typed fields")))
        {
            return false;
        }
    }
    return true;
}

template <typename T, typename ParseRow>
bool Definitions(const FValue& Value, TArray<T>& Out, FCheck& Check, const FString& Path,
    int32 Min, int32 Max, ParseRow Parse)
{
    const TArray<FValue>* Rows;
    if (!Array(Value, Rows, Check, Path, Min, Max))
    {
        return false;
    }
    FString Previous;
    for (int32 I = 0; I < Rows->Num(); ++I)
    {
        T Row;
        if (!Parse((*Rows)[I], Row, Check, FString::Printf(TEXT("%s[%d]"), *Path, I))
            || !Check.Require(Previous.IsEmpty() || Previous < Row.Id, Path, TEXT("duplicate or unsorted definition ID")))
        {
            return false;
        }
        Previous = Row.Id;
        Out.Add(MoveTemp(Row));
    }
    return true;
}

bool Ids(const FValue& Value, TArray<FString>& Out, FCheck& Check, const FString& Path, int32 Min, int32 Max)
{
    const TArray<FValue>* Rows;
    if (!Array(Value, Rows, Check, Path, Min, Max))
    {
        return false;
    }
    for (const auto& Row : *Rows)
    {
        FString Name;
        if (!String(Row, Name, Check, Path, 1, 63) || !Id(Name, Check, Path)
            || !Check.Require(Out.IsEmpty() || Out.Last() < Name, Path, TEXT("duplicate or unsorted ID")))
        {
            return false;
        }
        Out.Add(MoveTemp(Name));
    }
    return true;
}

bool Progression(const FValue& Value, FLDDemoProgressionDefinition& Out, FCheck& Check)
{
    FFields F(Check, Value, TEXT("content.progression"));
    if (!F.SmallInt(TEXT("max_level"), Out.MaxLevel, LDDemoProgression::MaxLevel, LDDemoProgression::MaxLevel)
        || !F.SmallInt(TEXT("active_slots"), Out.ActiveSlots, 3, 3)
        || !F.Int(TEXT("xp_start"), Out.XPStart, 0, 0))
    {
        return false;
    }
    for (const auto& Pair : {TPair<const TCHAR*, TArray<int64>*>(TEXT("xp_thresholds"), &Out.XPThresholds),
        {TEXT("xp_to_next"), &Out.XPToNext}})
    {
        const int32 Count = Pair.Value == &Out.XPThresholds ? 16 : 15;
        const TArray<FValue>* Rows;
        if (!Array(F.Take(Pair.Key), Rows, Check, F.Path, Count, Count))
        {
            return false;
        }
        for (const auto& Row : *Rows)
        {
            int64 Number;
            if (!Integer(Row, Number, Check, F.Path))
            {
                return false;
            }
            Pair.Value->Add(Number);
        }
    }
    return F.Done();
}

bool CardTemplates(const FLDDemoContentDefinitions& Out, FCheck& Check);

bool Content(const FValue& Value, FLDDemoContentDefinitions& Out, FCheck& Check)
{
    FFields F(Check, Value, TEXT("content"));
    FFields Identity(Check, F.Take(TEXT("identity")), TEXT("content.identity"));
    int64 Revision;
    if (!Identity.Int(TEXT("schema_version"), Revision, 10, 10)
        || !Identity.Int(TEXT("handler_revision"), Revision, 18, 18)
        || !Identity.Int(TEXT("projection_revision"), Revision, 12, 12))
    {
        return false;
    }
    FFields Approval(Check, Identity.Take(TEXT("approval")), TEXT("content.identity.approval"));
    if (!Approval.Text(TEXT("status"), Out.Identity.ApprovalStatus)
        || !Check.Require(Out.Identity.ApprovalStatus.Equals(TEXT("approved"), ESearchCase::CaseSensitive), Approval.Path, TEXT("approval metadata required"))
        || !Approval.Text(TEXT("decision"), Out.Identity.ApprovalDecision, 1, 4096)
        || !Check.Require(!Out.Identity.ApprovalDecision.TrimStartAndEnd().IsEmpty(), Approval.Path, TEXT("empty decision reference"))
        || !Approval.Done() || !Identity.Done()
        || !Parameters(F.Take(TEXT("parameters")), Out.Parameters, Check)
        || !Formulas(F.Take(TEXT("formulas")), Out.Formulas, Check)
        || !Policies(F.Take(TEXT("policies")), Out.Policies, Check))
    {
        return false;
    }
    FFields Character(Check, F.Take(TEXT("character")), TEXT("content.character"));
    if (!NativeIdentity(Character, TEXT("character"), Out.Character.Id, Out.Character.NativeId))
    {
        return false;
    }
    FFields Basic(Check, Character.Take(TEXT("basic_attack")), TEXT("content.character.basic_attack"));
    if (!Basic.Literal(TEXT("target_mode"), TEXT("Unit"))
        || !Basic.Fixed(TEXT("ad_ratio"), TEXT("ratio"), TEXT("bp"), Out.Character.BasicADRatioBp, 10000, 10000)
        || !Basic.Int(TEXT("interval_ms"), Out.Character.BasicIntervalMs, 1) || !Basic.Done())
    {
        return false;
    }
    // D19: the innate dash is projected into the single value set Combat executes for every source.
    FFields Dash(Check, Character.Take(TEXT("dash")), TEXT("content.character.dash"));
    FLDDemoDashDefinition& InnateDash = Out.Character.Dash;
    FLDDemoEffectDefinition& DashMove = InnateDash.Values.Effects.AddDefaulted_GetRef();
    InnateDash.Target.Mode = ELDDemoTargetMode::DirectionDash;
    DashMove.Opcode = uint8(ELDDemoEffectOp::Dash);
    if (!Dash.Fixed(TEXT("cooldown"), TEXT("ms"), TEXT("ms"), InnateDash.Values.CooldownMs, 1)
        || !Dash.Fraction(TEXT("distance"), TEXT("cm"), DashMove.DistanceCm, true)
        || !Dash.Fixed(TEXT("duration"), TEXT("ms"), TEXT("ms"), DashMove.DurationMs, 1)
        || !Check.Require(DashMove.DurationMs < InnateDash.Values.CooldownMs, Dash.Path, TEXT("dash outlasts its cooldown"))
        || !Dash.Done() || !Character.Done()
        || !Definitions(F.Take(TEXT("abilities")), Out.Abilities, Check, TEXT("content.abilities"), 12, 12, Ability)
        || !Definitions(F.Take(TEXT("stats")), Out.Stats, Check, TEXT("content.stats"), 5, 5, StatDefinition)
        || !Cards(F.Take(TEXT("cards")), Out.Cards, Check)
        || !Recipes(F.Take(TEXT("recipes")), Out.Cards, Out.Recipes, Check)
        || !Progression(F.Take(TEXT("progression")), Out.Progression, Check))
    {
        return false;
    }
    FFields Camps(Check, F.Take(TEXT("camps")), TEXT("content.camps"));
    if (!Definitions(Camps.Take(TEXT("monsters")), Out.Monsters, Check, TEXT("content.camps.monsters"), 18, 18, Monster))
    {
        return false;
    }
    const TArray<FValue>* Placements;
    if (!Array(Camps.Take(TEXT("placements")), Placements, Check, Camps.Path, 1, LDDemoWorld::MaxCamps))
    {
        return false;
    }
    for (const auto& ValueRow : *Placements)
    {
        FFields Row(Check, ValueRow, TEXT("content.camps.placements"));
        FLDDemoCampPlacement Placement;
        if (!Row.Identifier(TEXT("anchor_id"), Placement.AnchorId) || !Row.Identifier(TEXT("monster_id"), Placement.MonsterId)
            || !Row.Done() || !Check.Require(Out.Camps.IsEmpty() || Out.Camps.Last().AnchorId < Placement.AnchorId,
                Row.Path, TEXT("duplicate or unsorted camp placement")))
        {
            return false;
        }
        Out.Camps.Add(MoveTemp(Placement));
    }
    if (!Camps.Done())
    {
        return false;
    }
    // D26 (#79): the Boss block becomes its rules plus one Boss-tier monster row appended after the camp tiers.
    {
        FFields Boss(Check, F.Take(TEXT("boss")), TEXT("content.boss"));
        FLDDemoMonsterDefinition Body;
        FLDDemoBossDefinition& Rules = Out.Boss;
        Body.Tier = ELDDemoCampTier::Boss;
        Body.CountPerCamp = 1;
        if (!NativeIdentity(Boss, TEXT("monsters"), Body.Id, Body.NativeId)
            || !Boss.Fixed(TEXT("hp"), TEXT("hp"), TEXT("p2"), Body.HPP2, 1)
            || !Boss.Fixed(TEXT("resist"), TEXT("points"), TEXT("p2"), Body.ResistP2)
            || !Boss.Fixed(TEXT("attack"), TEXT("points"), TEXT("p2"), Body.AttackP2, 1)
            || !Boss.Fixed(TEXT("attack_interval"), TEXT("ms"), TEXT("ms"), Body.AttackIntervalMs, 1)
            || !Boss.Fixed(TEXT("attack_windup"), TEXT("ms"), TEXT("ms"), Body.AttackWindupMs, 1)
            || !Boss.Fraction(TEXT("attack_range"), TEXT("cm"), Body.AttackRangeCm, true)
            || !Boss.Fraction(TEXT("move_speed"), TEXT("cm/s"), Body.MoveSpeedCmPerSec, true)
            || !Boss.Fraction(TEXT("collision_radius"), TEXT("cm"), Body.CollisionRadiusCm, true)
            || !Boss.Fraction(TEXT("aggro_radius"), TEXT("cm"), Rules.AggroRadiusCm, true)
            || !Boss.Fixed(TEXT("attacker_memory"), TEXT("ms"), TEXT("ms"), Rules.AttackerMemoryMs, 1)
            || !Boss.Fixed(TEXT("appear_at"), TEXT("ms"), TEXT("ms"), Rules.AppearAtMs, 1)
            || !Boss.Fixed(TEXT("leave_at"), TEXT("ms"), TEXT("ms"), Rules.LeaveAtMs, 1)
            || !Boss.Int(TEXT("reward_xp"), Body.RewardXP)
            || !Boss.Done())
        {
            return false;
        }
        // One attack per interval: attacks/s = 1000 / interval ms, kept exact as a rational.
        const int64 Divisor = FMath::GreatestCommonDivisor(int64(1000), Body.AttackIntervalMs);
        Body.AttackSpeed = {1000 / Divisor, Body.AttackIntervalMs / Divisor};
        Body.LeashRadiusCm = Rules.AggroRadiusCm;
        Body.PerceptionRadiusCm = Rules.AggroRadiusCm;
        Body.LoseTargetGraceMs = Rules.AttackerMemoryMs;
        Body.HPRegenPerSec = {0, 1};
        Rules.Id = Body.Id;
        Out.Monsters.Add(MoveTemp(Body));
    }
    FFields World(Check, F.Take(TEXT("world")), TEXT("content.world"));
    if (!World.Identifier(TEXT("map_id"), Out.World.MapId)
        || !Ids(World.Take(TEXT("spawn_ids")), Out.World.SpawnIds, Check, World.Path + TEXT(".spawn_ids"),
            LDDemoWorld::MinSpawns, LDDemoWorld::MaxSpawns)
        || !Ids(World.Take(TEXT("camp_ids")), Out.World.CampIds, Check, World.Path + TEXT(".camp_ids"), 1, LDDemoWorld::MaxCamps)
        || !World.Identifier(TEXT("capture_id"), Out.World.CaptureId)
        || !World.Done())
    {
        return false;
    }
    TSet<FString> DisplayIds;
    DisplayIds.Add(Out.Character.Id);
    for (const auto& Row : Out.Abilities) { DisplayIds.Add(Row.Id); }
    for (const auto& Row : Out.Stats) { DisplayIds.Add(Row.Id); }
    for (const auto& Row : Out.Cards) { DisplayIds.Add(Row.Id); }
    for (const auto& Row : Out.Recipes) { DisplayIds.Add(Row.Id); }
    for (const auto& Row : Out.Monsters) { DisplayIds.Add(Row.Id); }
    for (const auto& Entry : NativeIds)
    {
        if (FCString::Strcmp(Entry.Category, TEXT("statuses")) == 0) { DisplayIds.Add(Entry.Id); }
    }
    const FValue Display = F.Take(TEXT("display"));
    TArray<FString> DisplayNames;
    const auto ParseDisplay = [&Out, &DisplayIds, &DisplayNames](const FValue& Row, FLDDemoDisplayDefinition& D, FCheck& C, const FString& Path)
    {
        FFields Fields(C, Row, Path);
        if (!Fields.Identifier(TEXT("id"), D.Id) || !Fields.Text(TEXT("namespace"), D.Namespace)
            || !Fields.Text(TEXT("name_key"), D.NameKey, 1, 128)
            || !Fields.Text(TEXT("name_text"), D.NameText, 1, 32)
            || !ValidateDisplayText(D.NameText, true, C, Path + TEXT(".name_text"))
            || !Fields.Text(TEXT("description_key"), D.DescriptionKey, 1, 128)
            || !Fields.Text(TEXT("description_text"), D.DescriptionText, 1, 320)
            || !ValidateDisplayText(D.DescriptionText, false, C, Path + TEXT(".description_text"))
            || !Fields.Identifier(TEXT("icon_id"), D.IconId)
            || !C.Require(DisplayIds.Contains(D.Id) && D.Namespace.Equals(TEXT("DemoContent"), ESearchCase::CaseSensitive)
                && D.NameKey.Equals(D.Id + TEXT(".name"), ESearchCase::CaseSensitive)
                && D.DescriptionKey.Equals(D.Id + TEXT(".description"), ESearchCase::CaseSensitive)
                && D.IconId == TEXT("icon_") + D.Id, Path,
                TEXT("unknown or noncanonical display reference"))
            || !C.Require(!DisplayNames.ContainsByPredicate([&D](const FString& Name)
                { return Name.Equals(D.NameText, ESearchCase::CaseSensitive); }), Path, TEXT("duplicate display name")))
        {
            return false;
        }
        DisplayNames.Add(D.NameText);
        if (D.Id == Out.Character.Id
            && (!Fields.Identifier(TEXT("portrait_icon_id"), D.PortraitIconId)
                || !C.Require(D.PortraitIconId == TEXT("portrait_") + D.Id, Path, TEXT("wrong portrait reference"))))
        {
            return false;
        }
        // P3-D: a card's optional foot line and hover supplementary line, plain prose without placeholders.
        const bool bCard = Out.Cards.ContainsByPredicate([&D](const FLDDemoCardDefinition& Each) { return Each.Id == D.Id; });
        const auto Supplement = [&Fields, &C, &Path, bCard](const TCHAR* SupplementKey, FString& SupplementText, int32 SupplementMax)
        {
            const FString SupplementPath = Path + TEXT(".") + SupplementKey;
            return !Fields.Has(SupplementKey)
                || (C.Require(bCard, SupplementPath, TEXT("supplementary text belongs only to cards"))
                    && Fields.Text(SupplementKey, SupplementText, 1, SupplementMax)
                    && ValidateDisplayText(SupplementText, false, C, SupplementPath)
                    && C.Require(!SupplementText.Contains(TEXT("[")) && !SupplementText.Contains(TEXT("]")), SupplementPath,
                        TEXT("supplementary card text has no placeholders")));
        };
        if (!Supplement(TEXT("foot_text"), D.FootText, 32) || !Supplement(TEXT("detail_text"), D.DetailText, 160))
        {
            return false;
        }
        return Fields.Done();
    };
    TArray<uint8> DisplayBytes;
    FLDDemoContentDigest DisplayDigest;
    return Definitions(Display, Out.Display, Check, TEXT("content.display"), DisplayIds.Num(), DisplayIds.Num(), ParseDisplay)
        && CardTemplates(Out, Check)
        && CanonicalBytes(Display, DisplayBytes, Check) && Hash(DisplayBytes, DisplayDigest, Check, TEXT("content.display"))
        && Check.Require(DisplayDigest == Out.Identity.Display, TEXT("content.display"), TEXT("display digest mismatch")) && F.Done();
}

// #147/#198: every placeholder of an active's or a card's description reads one of its effects; of a stat's, a
// per-point bonus.
bool CardTemplates(const FLDDemoContentDefinitions& Out, FCheck& Check)
{
    const auto Tokens = [&Out, &Check](const FString& Id, TArray<LDDemoCardText::FToken>& Parsed)
    {
        const FLDDemoDisplayDefinition* Display = Out.Display.FindByPredicate([&Id](const FLDDemoDisplayDefinition& Row) { return Row.Id == Id; });
        FString Error;
        return Check.Require(Display != nullptr, TEXT("content.display.") + Id, TEXT("missing card display"))
            && Check.Require(LDDemoCardText::Parse(Display->DescriptionText, Parsed, Error), TEXT("content.display.") + Id, Error);
    };
    for (const FLDDemoAbilityDefinition& Ability : Out.Abilities)
    {
        TArray<LDDemoCardText::FToken> Parsed;
        if (!Tokens(Ability.Id, Parsed))
        {
            return false;
        }
        for (const LDDemoCardText::FToken& Token : Parsed)
        {
            if (Token.bValue && !Check.Require(LDDemoCardText::FindEffect(Ability.Values, Token) != nullptr,
                TEXT("content.display.") + Ability.Id, TEXT("a card placeholder names no effect of this active")))
            {
                return false;
            }
        }
    }
    for (const FLDDemoCardDefinition& Card : Out.Cards)
    {
        TArray<LDDemoCardText::FToken> Parsed;
        if (!Tokens(Card.Id, Parsed))
        {
            return false;
        }
        for (const LDDemoCardText::FToken& Token : Parsed)
        {
            if (Token.bValue && !Check.Require(LDDemoCardText::FindEffect(Card.Effects, Token) != nullptr,
                TEXT("content.display.") + Card.Id, TEXT("a card placeholder names no effect of this card")))
            {
                return false;
            }
        }
    }
    for (const FLDDemoStatDefinition& Stat : Out.Stats)
    {
        TArray<LDDemoCardText::FToken> Parsed;
        if (!Tokens(Stat.Id, Parsed))
        {
            return false;
        }
        for (const LDDemoCardText::FToken& Token : Parsed)
        {
            if (Token.bValue && !Check.Require(LDDemoCardText::FindPerPoint(Stat, Token) != nullptr,
                TEXT("content.display.") + Stat.Id, TEXT("a card placeholder names no per-point bonus of this stat")))
            {
                return false;
            }
        }
    }
    return true;
}

bool ContractBytes(const FLDDemoContentBundle& Bundle, const FLDDemoContentIdentity& Identity, FCheck& Check)
{
    FString DigestBytes;
    for (int32 I = 0; I < 32; ++I)
    {
        if (I) { DigestBytes += TEXT(", "); }
        DigestBytes += FString::Printf(TEXT("0x%02x"), Identity.Root.Bytes[I]);
    }
    const FString ExpectedContent = FString::Printf(
        TEXT("#pragma once\n#define LD_DEMO_CONTENT_SCHEMA_VERSION 10\n#define LD_DEMO_CONTENT_HANDLER_REVISION 18\n")
        TEXT("#define LD_DEMO_CONTENT_PROJECTION_REVISION 12\n#define LD_DEMO_CONTENT_PAYLOAD_SHA256 TEXT(\"%s\")\n")
        TEXT("#define LD_DEMO_CATALOG_SHA256 TEXT(\"%s\")\n#define LD_DEMO_CATALOG_DIGEST_BYTES {%s}\n"),
        *Identity.Content.ToHex(), *Identity.Root.ToHex(), *DigestBytes);
    const FTCHARToUTF8 UTF8(*ExpectedContent);
    if (!Check.Require(Bundle.ContentContract.Num() == UTF8.Length()
        && FMemory::Memcmp(Bundle.ContentContract.GetData(), UTF8.Get(), UTF8.Length()) == 0,
        TEXT("content contract"), TEXT("generated content contract does not match exact root/payload bytes")))
    {
        return false;
    }
    for (uint8 Byte : Bundle.WorldContract)
    {
        if (!Check.Require(Byte < 128, TEXT("world contract"), TEXT("expected ASCII generated contract")))
        {
            return false;
        }
    }
    const FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(Bundle.WorldContract.GetData()), Bundle.WorldContract.Num());
    const FString WorldText(Decoded.Length(), Decoded.Get());
    const FString ExpectedWorld = FString::Printf(
        TEXT("#pragma once\n#define LD_DEMO_WORLD_SCHEMA_VERSION %d\n#define LD_DEMO_WORLD_PROJECTION_REVISION %d\n")
        TEXT("#define LD_DEMO_WORLD_PAYLOAD_SHA256 TEXT(\"%s\")\n"),
        LD_DEMO_WORLD_SCHEMA_VERSION, LD_DEMO_WORLD_PROJECTION_REVISION, *Identity.World.ToHex());
    return Check.Require(WorldText.Replace(TEXT("\r\n"), TEXT("\n")).Equals(ExpectedWorld, ESearchCase::CaseSensitive),
        TEXT("world contract"), TEXT("world schema, projection, byte digest or contract shape differs"));
}

bool Manifest(const FLDDemoContentBundle& Bundle, const FLDDemoContentDigest& ExpectedRoot,
    FLDDemoContentIdentity& Out, FCheck& Check)
{
    if (!Hash(Bundle.Manifest, Out.Root, Check, TEXT("manifest"))
        || !Check.Require(Out.Root == ExpectedRoot, TEXT("manifest"), TEXT("current expected root digest mismatch")))
    {
        return false;
    }
    FValue ManifestValue;
    if (!Parse(Bundle.Manifest, ManifestValue, Check, TEXT("manifest")))
    {
        return false;
    }
    FFields Root(Check, ManifestValue, TEXT("manifest"));
    if (!Root.Literal(TEXT("format"), TEXT("lockdown-demo-content"))
        || !Root.SmallInt(TEXT("schema_version"), Out.SchemaVersion, 10, 10)
        || !Root.SmallInt(TEXT("handler_revision"), Out.HandlerRevision, 18, 18)
        || !Root.SmallInt(TEXT("projection_revision"), Out.ProjectionRevision, 12, 12)
        || !Root.Digest(TEXT("author_schema_sha256"), Out.AuthorSchema)
        || !Root.Digest(TEXT("native_ids_sha256"), Out.NativeIds)
        || !Root.Digest(TEXT("native_contract_sha256"), Out.NativeContract)
        || !Root.Digest(TEXT("display_sha256"), Out.Display))
    {
        return false;
    }
    FFields ContentRef(Check, Root.Take(TEXT("content")), TEXT("manifest.content"));
    FFields WorldRef(Check, Root.Take(TEXT("world")), TEXT("manifest.world"));
    if (!ContentRef.Literal(TEXT("file"), TEXT("demo_content.json")) || !ContentRef.Digest(TEXT("sha256"), Out.Content)
        || !ContentRef.Done() || !WorldRef.Literal(TEXT("file"), TEXT("world.json"))
        || !WorldRef.Digest(TEXT("sha256"), Out.World))
    {
        return false;
    }
    FFields Contract(Check, WorldRef.Take(TEXT("contract")), TEXT("manifest.world.contract"));
    if (!Contract.SmallInt(TEXT("schema_version"), Out.WorldSchemaVersion, LD_DEMO_WORLD_SCHEMA_VERSION, LD_DEMO_WORLD_SCHEMA_VERSION)
        || !Contract.SmallInt(TEXT("projection_revision"), Out.WorldProjectionRevision,
            LD_DEMO_WORLD_PROJECTION_REVISION, LD_DEMO_WORLD_PROJECTION_REVISION)
        || !Contract.Digest(TEXT("sha256"), Out.WorldContract) || !Contract.Done() || !WorldRef.Done() || !Root.Done())
    {
        return false;
    }
    struct FChild { const TCHAR* Name; const TArray<uint8>* Bytes; const FLDDemoContentDigest* Digest; };
    for (const auto& Child : {
        FChild{TEXT("content"), &Bundle.Content, &Out.Content}, {TEXT("world"), &Bundle.World, &Out.World},
        {TEXT("author schema"), &Bundle.AuthorSchema, &Out.AuthorSchema}, {TEXT("native IDs"), &Bundle.NativeIds, &Out.NativeIds},
        {TEXT("native contract"), &Bundle.NativeContract, &Out.NativeContract}, {TEXT("world contract"), &Bundle.WorldContract, &Out.WorldContract}})
    {
        FLDDemoContentDigest Digest;
        if (!Hash(*Child.Bytes, Digest, Check, Child.Name)
            || !Check.Require(Digest == *Child.Digest, Child.Name, TEXT("file bytes differ from root manifest")))
        {
            return false;
        }
    }
    return ContractBytes(Bundle, Out, Check);
}
}

bool Project(const FLDDemoContentBundle& Bundle, const FLDDemoContentDigest& ExpectedRoot,
    FLDDemoContentDefinitions& Out, FString& Error)
{
    Error.Reset();
    FCheck Check(Error);
    FLDDemoContentDefinitions Candidate;
    FValue ContentValue, WorldValue, IdValue;
    if (!Manifest(Bundle, ExpectedRoot, Candidate.Identity, Check)
        || !Parse(Bundle.NativeIds, IdValue, Check, TEXT("native_ids"), false) || !NativeMap(IdValue, Check)
        || !Parse(Bundle.Content, ContentValue, Check, TEXT("content"))
        || !Content(ContentValue, Candidate, Check)
        || !ValidateNumbers(Candidate, Check)
        || !Parse(Bundle.World, WorldValue, Check, TEXT("world"))
        || !ValidateWorld(WorldValue, Candidate, Bundle, Check))
    {
        return false;
    }
    Out = MoveTemp(Candidate);
    return true;
}

bool EffectFields(FFields& F, ELDDemoEffectOp Op, FLDDemoEffectDefinition& Out)
{
    using LDEffectOps::EFieldKind;
    for (const LDEffectOps::FFieldRow& Field : LDEffectOps::Fields(Op))
    {
        // An optional field that is absent leaves its member at its default.
        if (Field.bOptional && !F.Has(Field.Key)) { continue; }
        const TCHAR* const FixedUnit = LDEffectOps::FixedUnit(Field.Unit);
        const TCHAR* const RationalUnit = LDEffectOps::RationalUnit(Field.Unit);
        const bool bRead = FixedUnit && Field.Fixed
            ? F.Fixed(Field.Key, FixedUnit, LDEffectOps::FixedStorage(Field.Unit), Out.*Field.Fixed, Field.Min, Field.Max)
            : RationalUnit && Field.Rational ? F.Fraction(Field.Key, RationalUnit, Out.*Field.Rational, true)
            : Field.Unit == EFieldKind::Count && Field.Int ? IntInto(F, Field.Key, Out.*Field.Int, Field.Min, Field.Max)
            : Field.Unit == EFieldKind::Flag && Field.Bool ? F.Flag(Field.Key, Out.*Field.Bool)
            : F.Check.Require(false, F.Path + TEXT(".") + Field.Key, TEXT("effect field row without a member of its kind"));
        if (!bRead) { return false; }
    }
    return true;
}
}

bool LDDemoCardText::Parse(const FString& Template, TArray<FToken>& Out, FString& Error)
{
    Out.Reset();
    static const TPair<const TCHAR*, EField> Fields[] = {
        {TEXT("amount"), EField::Amount}, {TEXT("duration"), EField::Duration}, {TEXT("ratio"), EField::Ratio},
        {TEXT("count"), EField::Count}, {TEXT("radius"), EField::Radius}, {TEXT("distance"), EField::Distance},
        {TEXT("interval"), EField::Interval}, {TEXT("delay"), EField::Delay}, {TEXT("secondary_ratio"), EField::SecondaryRatio},
        {TEXT("secondary_duration"), EField::SecondaryDuration}, {TEXT("basic_count"), EField::BasicCount},
        {TEXT("refund"), EField::Refund}, {TEXT("burst"), EField::Burst}, {TEXT("limit"), EField::Limit},
        {TEXT("multiplier"), EField::Multiplier}, {TEXT("angle"), EField::Angle}, {TEXT("cost_ratio"), EField::CostRatio},
        {TEXT("extra_duration"), EField::ExtraDuration}, {TEXT("step"), EField::Step}, {TEXT("threshold"), EField::Threshold},
        {TEXT("growth"), EField::Growth}};
    int32 Index = 0;
    while (Index < Template.Len())
    {
        const int32 Open = Template.Find(TEXT("["), ESearchCase::CaseSensitive, ESearchDir::FromStart, Index);
        const int32 Stray = Template.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Index);
        if (Stray != INDEX_NONE && (Open == INDEX_NONE || Stray < Open))
        {
            Error = TEXT("a closing bracket without its placeholder");
            return false;
        }
        if (Open == INDEX_NONE)
        {
            Out.AddDefaulted_GetRef().Literal = Template.Mid(Index);
            break;
        }
        if (Open > Index)
        {
            Out.AddDefaulted_GetRef().Literal = Template.Mid(Index, Open - Index);
        }
        const int32 Close = Template.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
        FString Op, Field;
        if (Close == INDEX_NONE || !Template.Mid(Open + 1, Close - Open - 1).Split(TEXT("."), &Op, &Field)
            || Op.Contains(TEXT("[")) || Field.Contains(TEXT("[")))
        {
            Error = TEXT("a placeholder must read [op.field]");
            return false;
        }
        FToken& Token = Out.AddDefaulted_GetRef();
        Token.bValue = true;
        // #198 stat cards read one bonus of a single point: [per_point.<Stat>].
        Token.bPerPoint = Op.Equals(TEXT("per_point"), ESearchCase::CaseSensitive);
        bool bOp = Token.bPerPoint;
        if (const LDEffectOps::FFacts* Facts = LDEffectOps::Find(Op))
        {
            Token.Op = Facts->Op;
            bOp = true;
        }
        bool bField = false;
        for (const TPair<const TCHAR*, EField>& Pair : Fields)
        {
            if (!Token.bPerPoint && Field.Equals(Pair.Key, ESearchCase::CaseSensitive)) { Token.Field = Pair.Value; bField = true; }
        }
        for (const LDDemoContent::FBonusField& Stat : LDDemoContent::BonusFields)
        {
            if (Field.Equals(Stat.Name, ESearchCase::CaseSensitive)) { Token.Field = EField::Stat; Token.Stat = Stat.Stat; bField = true; }
        }
        if (!bOp || !bField)
        {
            Error = FString::Printf(TEXT("unknown placeholder [%s.%s]"), *Op, *Field);
            return false;
        }
        Index = Close + 1;
    }
    return true;
}

const FLDDemoEffectDefinition* LDDemoCardText::FindEffect(const FLDDemoAbilityValues& Values, const FToken& Token)
{
    return FindEffect(Values.Effects, Token);
}

const FLDDemoEffectDefinition* LDDemoCardText::FindEffect(const TArray<FLDDemoEffectDefinition>& Effects, const FToken& Token)
{
    if (!Token.bValue || Token.bPerPoint)
    {
        return nullptr;
    }
    const FLDDemoEffectDefinition* Effect = Effects.FindByPredicate([&Token](const FLDDemoEffectDefinition& Row) { return Row.GetOp() == Token.Op; });
    if (Effect && Token.Field == EField::Stat
        && !Effect->Stats.ContainsByPredicate([&Token](const FLDDemoStatBonus& Stat) { return Stat.Stat == Token.Stat; }))
    {
        return nullptr;
    }
    return Effect;
}

const FLDDemoStatBonus* LDDemoCardText::FindPerPoint(const FLDDemoStatDefinition& Stat, const FToken& Token)
{
    if (!Token.bValue || !Token.bPerPoint || Token.Field != EField::Stat)
    {
        return nullptr;
    }
    return Stat.PerPoint.FindByPredicate([&Token](const FLDDemoStatBonus& Bonus) { return Bonus.Stat == Token.Stat; });
}
