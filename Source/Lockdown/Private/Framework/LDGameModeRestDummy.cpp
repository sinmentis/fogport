#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCampDirector.h"
#include "World/LDFieldEcology.h"
#include "Engine/World.h"

// Phase 2B 弹簧假人 (APP_SPEC §2.1 rests): each rest life's own graffiti sandbag. The rules are pure (World/LDRestDummy.h);
// this file finds its open ground, stands, judges, springs back and retires it through the camp owner.

namespace LDGameModeRestDummyDetail
{
double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }
}

bool ALDGameMode::PlaceRestDummy(const FGuid& Holder, const FVector& HolderFootCm, FLDLegalGround& Out) const
{
    using namespace LDGameModeRestDummyDetail;
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!DemoContent || !Registry) { return false; }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    const double MinCm = Cm(P.Explore.RestDummyMinCm), MaxCm = Cm(P.Explore.RestDummyMaxCm), RingCm = Cm(P.TurfDeliveryRadiusCm);
    // The training camps' aggro circles: the coming segment's active camps, each with the widest perception of the approved
    // camp creatures (a member walks off its anchor a little; the ring stays clear of the whole circle).
    double AggroCm = 0.;
    for (const FLDDemoMonsterDefinition& Monster : DemoContent->Get().Monsters)
    {
        if (Monster.Tier != ELDDemoCampTier::Boss) { AggroCm = FMath::Max(AggroCm, Cm(Monster.PerceptionRadiusCm)); }
    }
    TArray<LDRestDummy::FCircle> Circles;
    const uint8 Segment = Timeline.GetRestIndex();
    if (CampPlans.IsValidIndex(Segment))
    {
        for (const FVector& Camp : CampPlans[Segment].ActiveCm) { Circles.Add({Camp, AggroCm}); }
    }
    FVector Nearest = HolderFootCm + FVector(-1., 0., 0.);
    double NearestSq = MAX_dbl;
    for (const LDRestDummy::FCircle& Circle : Circles)
    {
        const double Sq = FVector::DistSquared2D(Circle.CentreCm, HolderFootCm);
        if (Sq < NearestSq) { NearestSq = Sq; Nearest = Circle.CentreCm; }
    }
    TArray<FVector> Taken;
    for (const TPair<FGuid, FRestDummyRow>& Pair : RestDummies)
    {
        if (Pair.Key != Holder && Pair.Value.Body.IsValid()) { Taken.Add(Pair.Value.Home.FootCm); }
    }
    const FRestDummyRow* Own = RestDummies.Find(Holder);
    const TArray<FVector> NoRefusals;
    const TArray<FVector>& Refused = Own ? Own->RefusedCm : NoRefusals;
    TArray<FVector> Aims;
    LDRestDummy::CandidateAims(HolderFootCm, Nearest, MinCm, MaxCm, RingCm * .5, 12, Aims);
    LDFieldEcology::FGroundSampler Sampler;
    FString Why;
    FCollisionShape Capsule;
    if (!Sampler.Initialize(*Registry, *DemoContent, Why) || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Why)) { return false; }
    // Open ground first (the ring's own clearance), then any legal ground off the aggro circles that still keeps two body
    // widths of flat ground around the foot (Phase 4R: never a ledge or step edge the sandbag would slide off).
    for (const double Clearance : {RingCm * .5, 2. * Capsule.GetCapsuleRadius()})
    {
        for (const FVector& Aim : Aims)
        {
            FLDLegalGround Ground;
            if (!LDRestDummy::ClearOfAggro(Aim, RingCm, Circles)
                || Taken.ContainsByPredicate([&](const FVector& Other) { return FVector::Dist2D(Other, Aim) < 2. * RingCm; })
                || !Sampler.Resolve(FVector2D(Aim), Ground, Clearance)
                || Refused.ContainsByPredicate([&](const FVector& Other) { return FVector::Dist2D(Other, Ground.FootCm) < 1.; })) { continue; }
            Out = MoveTemp(Ground);
            return true;
        }
    }
    return false;
}

bool ALDGameMode::AdvanceRestDummies(const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModeRestDummyDetail;
    if (!IsRestPhase(MatchContext) || Timeline.GetRestIndex() == 0 || !Camps || !Combat || !DemoContent || IsVFXTestMode() || IsBrawl())
    {
        Error.Reset();
        return true;
    }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    const double RingCm = Cm(P.TurfDeliveryRadiusCm);
    const int64 ResetMs = P.Explore.RestDummyResetMs;
    const int64 NowMs = Permit.GetBoundary().AtMs;
    for (const FGuid& Holder : RosterOrder)
    {
        FLDCombatBodyRef HolderBody;
        FVector HolderFoot;
        if (!IsMemberPresent(Holder) || !RestLives.Contains(Holder) || !ReadLivingBody(Holder, HolderBody, HolderFoot)) { continue; }
        FRestDummyRow& Row = RestDummies.FindOrAdd(Holder);
        const FLDRestDummyView Before = Row.Judge.View;
        if (!Row.Body.IsValid())
        {
            if (NowMs < Row.RetryAtMs) { continue; }
            // A blocked place is searched again a second later, not on every step of the rest.
            Row.RetryAtMs = NowMs + 1000;
            FLDLegalGround Home;
            if (!PlaceRestDummy(Holder, HolderFoot, Home)) { continue; }
            bool bRefused = false;
            if (!Camps->SpawnRestDummy(Holder, Home, Permit, Row.Body, bRefused, Error)) { return false; }
            if (bRefused)
            {
                // The sandbag would not settle there: that ground is skipped and the next candidate is tried a second later.
                Row.RefusedCm.Add(Home.FootCm);
                continue;
            }
            Row.Home = Home;
            Row.Judge.Reset(Home.FootCm, RingCm);
            Row.bSkillHit = false;
            UE_LOG(LogLDWorld, Display, TEXT("LD_REST_DUMMY_PLACED owner=%s at=%s from_owner_cm=%.0f ring_cm=%.0f"), *LDLog::Id(Holder),
                *LDLog::Cm(Home.FootCm), FVector::Dist2D(Home.FootCm, HolderFoot), RingCm);
        }
        else
        {
            FVector Foot;
            if (!Camps->ReadRestDummyFoot(Row.Body, Foot)) { continue; }
            const FLDRestDummyState::EStep Step = Row.Judge.Step(NowMs, Foot, Row.bSkillHit, RingCm, ResetMs, ResetMs);
            Row.bSkillHit = false;
            if (Step == FLDRestDummyState::EStep::Judged)
            {
                UE_LOG(LogLDWorld, Display, TEXT("LD_REST_DUMMY_PUSH owner=%s out=%d distance_cm=%.0f ring_cm=%.0f"), *LDLog::Id(Holder),
                    Row.Judge.View.Phase == ELDRestDummyPhase::PushedOut ? 1 : 0, Row.Judge.View.DistanceCm, RingCm);
            }
            else if (Step == FLDRestDummyState::EStep::ResetDue)
            {
                if (!Camps->SpringRestDummy(Row.Body, Row.Home, Permit, Error)) { return false; }
                Row.Judge.Reset(Row.Home.FootCm, RingCm);
            }
        }
        if (!(Row.Judge.View == Before))
        {
            if (ALDPlayerController* Controller = FindContenderController(Holder)) { SyncOwner(Controller); }
        }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::RetireRestDummies(const FLDGameplayWritePermit& Permit, FString& Error)
{
    for (TPair<FGuid, FRestDummyRow>& Pair : RestDummies)
    {
        if (Pair.Value.Body.IsValid() && Camps && !Camps->RetireRestDummy(Pair.Value.Body, Permit, Error)) { return false; }
    }
    const TArray<FGuid> Holders = [this]() { TArray<FGuid> Keys; RestDummies.GetKeys(Keys); return Keys; }();
    RestDummies.Reset();
    for (const FGuid& Holder : Holders)
    {
        if (ALDPlayerController* Controller = FindContenderController(Holder)) { SyncOwner(Controller); }
    }
    Error.Reset();
    return true;
}

void ALDGameMode::NoteRestDummyHit(const FGuid& DummyEntity, int64 AtMs)
{
    for (TPair<FGuid, FRestDummyRow>& Pair : RestDummies)
    {
        if (Pair.Value.Body.Victim.EntityId != DummyEntity) { continue; }
        Pair.Value.bSkillHit = true;
        UE_LOG(LogLDWorld, Log, TEXT("LD_REST_DUMMY_HIT owner=%s at_ms=%lld"), *LDLog::Id(Pair.Key), AtMs);
        return;
    }
}
