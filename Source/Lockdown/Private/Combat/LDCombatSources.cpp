#include "Combat/LDCombatDirector.h"
#include "Character/LDCastLook.h"
#include "Combat/LDSkillCraft.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDPacingTypes.h"
#include "Core/LDLog.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDVisionDirector.h"
#include "Character/LDCharacterMovementComponent.h"

namespace LDCombatSourcesDetail
{
    constexpr ELDCombatEntry LearnedEntries[]={ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E};
    constexpr ELDCombatEntry OwnerEntries[]={ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E,ELDCombatEntry::Dash};

    // ST-03: the applier when it is another contender of the locked start roster; invalid for none, the owner itself or a
    // body outside the roster (camps). A dead, unseen or departed applier is still named: the client resolves it by id.
    FGuid RosterSourceOf(const TArray<FGuid>& Roster, const FGuid& Entity, const FGuid& Self)
    {
        return Entity.IsValid() && Entity!=Self && Roster.Contains(Entity) ? Entity : FGuid();
    }

    // The applier of the instance a status row shows: the newest one ending at the row's deadline.
    template<typename TRow>
    FGuid SourceAt(const TArray<TRow>& Rows, int64 UntilMs)
    {
        for (int32 Index=Rows.Num()-1; Index>=0; --Index) { if (Rows[Index].ExpiresAtMs==UntilMs) { return Rows[Index].SourceEntity; } }
        return FGuid();
    }

    int32 LearnedSlot(ELDCombatEntry Entry)
    { return Entry==ELDCombatEntry::Q ? 0 : Entry==ELDCombatEntry::W ? 1 : Entry==ELDCombatEntry::E ? 2 : INDEX_NONE; }

    const FLDLearnedActiveValue* FindLearned(const FLDBuildProjectionInput& Build, ELDCombatEntry Entry)
    {
        return LearnedSlot(Entry)==INDEX_NONE ? nullptr
            : Build.Actives.FindByPredicate([Entry](const FLDLearnedActiveValue& Candidate) { return Candidate.Entry==Entry; });
    }


    double RationalValue(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    int32 DisplayCm(double Cm)
    {
        return FMath::IsFinite(Cm) ? FMath::RoundToInt32(FMath::Clamp(Cm,0.,double(MAX_int32))) : 0;
    }

    bool NativeWalkSpeed(const FLDDemoRational& Speed, float& Out)
    {
        const double CmPerSec=Speed.Denominator>0 && Speed.Numerator>0 ? RationalValue(Speed) : 0.;
        if (!FMath::IsFinite(CmPerSec) || CmPerSec<=0 || CmPerSec>MAX_flt) { return false; }
        Out=float(CmPerSec);
        return true;
    }

    int64 CommonDivisor(int64 Left, int64 Right)
    {
        while (Right!=0)
        {
            const int64 Next=Left%Right;
            Left=Right;
            Right=Next;
        }
        return Left<0 ? -Left : Left;
    }

    // Exact reduced sum of two nonnegative ratios; false when it does not fit int64.
    bool AddRatios(const FLDDemoRational& Left, const FLDDemoRational& Right, FLDDemoRational& Out)
    {
        if (Left.Denominator<=0 || Right.Denominator<=0 || Left.Numerator<0 || Right.Numerator<0) { return false; }
        const int64 Shared=CommonDivisor(Left.Denominator,Right.Denominator);
        const int64 LeftScale=Right.Denominator/Shared, RightScale=Left.Denominator/Shared;
        if (Left.Numerator>MAX_int64/LeftScale || Right.Numerator>MAX_int64/RightScale || Left.Denominator>MAX_int64/LeftScale)
        { return false; }
        const int64 LeftPart=Left.Numerator*LeftScale, RightPart=Right.Numerator*RightScale;
        if (LeftPart>MAX_int64-RightPart) { return false; }
        const int64 SumNumerator=LeftPart+RightPart, SumDenominator=Left.Denominator*LeftScale;
        const int64 Divisor=CommonDivisor(SumNumerator,SumDenominator);
        Out.Numerator=SumNumerator/Divisor;
        Out.Denominator=SumDenominator/Divisor;
        return true;
    }

    uint8 RootControlBlocks(const FLDDemoPolicies& Policies)
    {
        uint8 Blocks=0;
        for (const ELDDemoRootBlock Block : Policies.RootBlocks)
        {
            const ELDCombatControlBlock Control=Block==ELDDemoRootBlock::Move ? ELDCombatControlBlock::Move : ELDCombatControlBlock::Displacement;
            Blocks=static_cast<uint8>(Blocks|static_cast<uint8>(Control));
        }
        return Blocks;
    }

    FLDCombatPrepareResult PrepareFailure(ELDCombatPrepareError Code, const FString& Message)
    {
        FLDCombatPrepareResult Refused;
        Refused.Error=Code;
        Refused.Message=Message;
        return Refused;
    }

    FLDCampResetPrepareResult CampResetFailure(ELDCombatPrepareError Code, const FString& Message)
    {
        FLDCampResetPrepareResult Refused;
        Refused.Error=Code;
        Refused.Message=Message;
        return Refused;
    }

    ELDCombatPrepareError FromProjectionError(ELDAttributeProjectionError Code)
    {
        switch (Code)
        {
        case ELDAttributeProjectionError::Catalog: return ELDCombatPrepareError::Catalog;
        case ELDAttributeProjectionError::NumericUnderflow: return ELDCombatPrepareError::NumericUnderflow;
        case ELDAttributeProjectionError::NumericDomain:
        case ELDAttributeProjectionError::OutOfBounds:
        case ELDAttributeProjectionError::Overflow: return ELDCombatPrepareError::NumericDomain;
        default: return ELDCombatPrepareError::InvalidInput;
        }
    }

    FLDAttributeProjectionResult ProjectInput(const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content)
    {
        return LDCombatSourceRules::ProjectBuildInput(Build,Content);
    }

    bool ProjectedBasicTiming(const FLDAttributeProjection& Projection, const FLDDemoContentSnapshot& Content,
        FLDBasicTiming& Out, ELDCombatPrepareError& Code, FString& Error)
    {
        const FLDDemoContentParameters& Parameters=Content.Get().Parameters;
        FLDBasicTimingInput Basic;
        Basic.BaseAttackSpeed=Parameters.AttackSpeed.Base;
        Basic.CurrentAttackSpeed=Projection.Final.AttackSpeed;
        Basic.BaseWindupMs=Parameters.BasicAttackWindupMs;
        const FLDBasicTimingResult Evaluated=LDTactical::EvaluateBasicTiming(Basic,Content);
        if (!Evaluated.IsSuccess())
        {
            Code=Evaluated.Error.Code==ELDCombatEvaluationError::Definition ? ELDCombatPrepareError::Catalog
                : ELDCombatPrepareError::NumericDomain;
            Error=FString::Printf(TEXT("Basic timing refused: %s: %s"),*Evaluated.Error.Field,*Evaluated.Error.Message);
            return false;
        }
        Out=Evaluated.Value.GetValue();
        return true;
    }

    // Shape of the complete post-change build; the allocated points are checked by the attribute projection.
    bool ValidateBuildInput(const FLDBuildProjectionInput& Input, const FLDExpectedBuildVersions& Installed,
        const FLDDemoContentSnapshot& Content, FString& Error)
    {
        const FLDDemoProgressionDefinition& Progression=Content.Get().Progression;
        if (Input.Level<1 || int32(Input.Level)>Progression.MaxLevel)
        {
            Error=FString::Printf(TEXT("InvalidInput: level %d is outside 1..%d."),int32(Input.Level),Progression.MaxLevel);
            return false;
        }
        if (Input.ResultBuildRevision<=Installed.BuildRevision)
        {
            Error=TEXT("InvalidInput: the build revision must advance.");
            return false;
        }
        if (Input.Actives.Num()>Progression.ActiveSlots)
        {
            Error=TEXT("InvalidInput: more held actives than the approved active slots.");
            return false;
        }
        FString LookupError;
        for (int32 Index=0; Index<Input.Actives.Num(); ++Index)
        {
            const FLDLearnedActiveValue& Learned=Input.Actives[Index];
            const int32 Slot=LearnedSlot(Learned.Entry);
            const FLDDemoAbilityDefinition* Ability=nullptr;
            const bool bKnown=!Learned.AbilityId.IsNone() && Content.FindAbilityByName(Learned.AbilityId,Ability,LookupError)
                && Ability && Content.FindValues(*Ability,Input.Level);
            bool bDuplicate=false;
            for (int32 Earlier=0; Earlier<Index; ++Earlier)
            {
                if (Input.Actives[Earlier].Entry==Learned.Entry || Input.Actives[Earlier].AbilityId==Learned.AbilityId) { bDuplicate=true; }
            }
            if (Slot==INDEX_NONE || Slot>=Progression.ActiveSlots || !bKnown || bDuplicate)
            {
                Error=FString::Printf(TEXT("InvalidInput: learned active %d (%s) has an unknown, duplicate or out-of-domain entry or id."),
                    Index,*Learned.AbilityId.ToString());
                return false;
            }
        }
        return true;
    }
}

// COMBAT_AND_GROWTH sources and cooldowns: each learned fixed definition keeps one track and its end time; the crafted rows of
// one slot share their cooldown family's single track, so changing the slot's delivery keeps its ReadyAtMs.
bool LDCombatSourceRules::PlanTrackBindings(const FLDCombatEntityRecord& Record, const FLDBuildProjectionInput& Input, int64 NowMs,
    const FLDDemoContentSnapshot& Content, TArray<FLDCombatBindingPlan>& Out, ELDCombatPrepareError& Code, FString& Error)
{
    Out.Reset();
    Code=ELDCombatPrepareError::None;
    TArray<FGuid> Claimed;
    const auto CraftedFamily=[&Content](FName Id) -> const FString*
    {
        const FLDDemoAbilityDefinition* Ability=nullptr;
        FString LookupError;
        return Content.FindAbilityByName(Id,Ability,LookupError) && Ability ? &Ability->CooldownFamily : nullptr;
    };
    for (const ELDCombatEntry Slot : LDCombatSourcesDetail::LearnedEntries)
    {
        const FLDLearnedActiveValue* Learned=LDCombatSourcesDetail::FindLearned(Input,Slot);
        if (!Learned) { continue; }
        FLDCombatBindingPlan Row;
        Row.Entry=Slot;
        Row.Source.Kind=ELDCombatSourceKind::Learned;
        Row.Source.DefinitionId=Learned->AbilityId;
        // A relearned definition returns to its original track and end time; a crafted row takes its family's track.
        const FLDCombatTrack* Existing=Record.Tracks.FindByPredicate([Learned](const FLDCombatTrack& Candidate)
            { return Candidate.Kind==ELDCombatSourceKind::Learned && Candidate.DefinitionId==Learned->AbilityId; });
        if (const FString* Family=Existing ? nullptr : CraftedFamily(Learned->AbilityId))
        {
            Existing=Record.Tracks.FindByPredicate([&CraftedFamily,Family](const FLDCombatTrack& Candidate)
            {
                const FString* Held=Candidate.Kind==ELDCombatSourceKind::Learned ? CraftedFamily(Candidate.DefinitionId) : nullptr;
                return Held && *Held==*Family;
            });
            Row.bRebind=Existing!=nullptr;
        }
        if (Existing)
        {
            Row.IssuedCooldownId=Existing->IssuedCooldownId;
            Row.ReadyAtMs=Existing->ReadyAtMs;
        }
        else
        {
            Row.IssuedCooldownId=FGuid::NewGuid();
            Row.bNewTrack=true;
        }
        if (Claimed.Contains(Row.IssuedCooldownId))
        {
            Code=ELDCombatPrepareError::InvalidInput;
            Error=FString::Printf(TEXT("InvalidInput: %s is learned in two entries."),*Learned->AbilityId.ToString());
            return false;
        }
        Claimed.Add(Row.IssuedCooldownId);
        Out.Add(Row);
    }
    return true;
}

bool LDCombatSourceRules::TouchesSkill(const FLDBuildProjectionInput& Before, const FLDBuildProjectionInput& After, ELDCombatEntry Entry,
    FName DefinitionId)
{
    const FLDLearnedActiveValue* Was=LDCombatSourcesDetail::FindLearned(Before,Entry);
    const FLDLearnedActiveValue* Now=LDCombatSourcesDetail::FindLearned(After,Entry);
    if (!Was || !Now || Was->AbilityId!=Now->AbilityId || Was->bNonAttack!=Now->bNonAttack) { return true; }
    const auto OnSkill=[DefinitionId](const FLDBuildProjectionInput& Build)
    {
        return Build.Cards.FilterByPredicate([DefinitionId](const FLDInstalledCardValue& Card)
            { return Card.TargetKind==ELDCardTargetKind::Skill && Card.Active==DefinitionId; });
    };
    return OnSkill(Before)!=OnSkill(After);
}

bool ALDCombatDirector::BuildChangeTouchesWindup(const FGuid& Contender, const FLDBuildProjectionInput& After) const
{
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    const FLDBodyCombatState* Body=FindEntityBody(Contender);
    if (!Record || !Body || Body->bPendingDeath || !Body->Action.IsSet()) { return false; }
    const FLDCombatAction& Action=Body->Action.GetValue();
    return Action.Kind==ELDCombatActionKind::Ability && Action.Source.Kind==ELDCombatSourceKind::Learned
        && LDCombatSourceRules::TouchesSkill(Record->Build,After,Action.Entry,Action.Source.DefinitionId);
}

const FName& LDCombatSourceRules::InnateDashId()
{
    static const FName Id(TEXT("innate_dash"));
    return Id;
}

bool LDCombatSourceRules::InnateDashTerms(const FLDDemoContentSnapshot& Content, FLDInnateDashTerms& Out, FString& Error)
{
    Out=FLDInnateDashTerms();
    const FLDDemoDashDefinition& Dash=Content.Get().Character.Dash;
    const FLDDemoEffectDefinition* Move=Dash.Values.Effects.Num()==1 && Dash.Values.Effects[0].GetOp()==ELDDemoEffectOp::Dash
        ? &Dash.Values.Effects[0] : nullptr;
    if (Dash.Target.Mode!=ELDDemoTargetMode::DirectionDash || !Move || Move->DistanceCm.Numerator<=0 || Move->DistanceCm.Denominator<=0
        || Move->DurationMs<=0 || Dash.Values.CooldownMs<=Move->DurationMs || Dash.Values.MomentumCostP2!=0)
    {
        Error=TEXT("Catalog: the approved character has no executable innate dash.");
        return false;
    }
    Out.DistanceCm=Move->DistanceCm;
    Out.DurationMs=Move->DurationMs;
    Out.CooldownMs=Dash.Values.CooldownMs;
    Error.Reset();
    return true;
}
int32 LDCombatSourceRules::SkillCharges(const FLDDemoAbilityValues& Values, int32 DoubleStallCopies, bool bCrafted)
{
    if (bCrafted) { return 1; }
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        if (Effect.GetOp()==ELDDemoEffectOp::Bag) { return FMath::Max(Effect.Count,1)+FMath::Max(DoubleStallCopies,0); }
    }
    return 1;
}

int32 LDCombatSourceRules::ChargesReady(int64 ReadyAtMs, int64 NowMs, int32 Charges, int64 ChargeMs)
{
    const int32 Full=FMath::Max(Charges,1);
    if (ReadyAtMs<=NowMs) { return Full; }
    if (Full==1 || ChargeMs<=0) { return 0; }
    // Charges still recovering: the remaining time over one charge's recovery, rounded up.
    const int64 Remaining=ReadyAtMs-NowMs;
    const int64 Recovering=Remaining/ChargeMs+(Remaining%ChargeMs!=0 ? 1 : 0);
    return int32(FMath::Max<int64>(0,Full-Recovering));
}

bool LDCombatSourceRules::SpendCharge(int64 ReadyAtMs, int64 NowMs, int64 DurationMs, int64& OutReadyAtMs)
{
    const int64 From=FMath::Max(ReadyAtMs,NowMs);
    if (DurationMs<0 || From>MAX_int64-DurationMs) { return false; }
    OutReadyAtMs=From+DurationMs;
    return true;
}

ELDCombatReject LDCombatSourceRules::ActiveGate(const FLDActiveGateInput& Input, const FLDDemoPolicies& Policies)
{
    if (Input.bControlBlocked) { return ELDCombatReject::ControlBlocked; }
    if (Input.bCheckBusy && Input.bAbilityInProgress) { return ELDCombatReject::Busy; }
    if (ChargesReady(Input.ReadyAtMs,Input.NowMs,Input.Charges,Input.ChargeMs)<=0) { return ELDCombatReject::Cooldown; }
    if (Input.MomentumP2<Input.MomentumCostP2) { return ELDCombatReject::MomentumShort; }
    if (Input.bDash && (Input.bDisplacementBlocked
        || (Input.Roots && LDTactical::RootBlocks(*Input.Roots,Input.NowMs,Policies,ELDDemoRootBlock::Dash))))
    { return ELDCombatReject::ControlBlocked; }
    return ELDCombatReject::None;
}

ELDDirectSequenceVerdict LDCombatSourceRules::DirectSequenceVerdict(bool bRecorded, bool bSameTerms, uint64 Sequence,
    uint64 HighWater, bool bQueuedStep)
{
    if (bRecorded) { return bSameTerms ? ELDDirectSequenceVerdict::Replay : ELDDirectSequenceVerdict::Conflict; }
    return Sequence<=HighWater && !bQueuedStep ? ELDDirectSequenceVerdict::Expired : ELDDirectSequenceVerdict::Fresh;
}

ELDCombatReject LDCombatSourceRules::BasicReleaseGate(const FLDBasicReleaseInput& Input)
{
    if (Input.bAttackBlocked) { return ELDCombatReject::ControlBlocked; }
    if (Input.bSelf || !Input.Committed.IsValid() || Input.Current!=Input.Committed || Input.bCurrentPendingDeath
        || !Input.bTargetPresent || !Input.bObserved)
    { return ELDCombatReject::TargetUnavailable; }
    if (!Input.bTauntAllows) { return ELDCombatReject::ControlBlocked; }
    if (!Input.bClearSight) { return ELDCombatReject::Blocked; }
    return ELDCombatReject::None;
}

bool LDCombatSourceRules::BasicReleaseMissed(const FLDBasicReleaseInput& Input)
{
    if (Input.bAttackBlocked || !Input.bTauntAllows || Input.bSelf || !Input.Committed.IsValid() || Input.Current!=Input.Committed
        || Input.bCurrentPendingDeath || !Input.bTargetPresent) { return false; }
    return !Input.bObserved || !Input.bClearSight;
}

int64 LDCombatSourceRules::ReduceReadyAt(int64 ReadyAtMs, int64 NowMs, int64 AmountMs)
{
    if (AmountMs<=0 || ReadyAtMs<=NowMs) { return ReadyAtMs; }
    return AmountMs>=ReadyAtMs-NowMs ? NowMs : ReadyAtMs-AmountMs;
}

int64 LDCombatSourceRules::ReduceReadyAt(int64 ReadyAtMs, int64 NowMs, int64 AmountMs, int64 FloorAtMs)
{
    const int64 Cut=ReduceReadyAt(ReadyAtMs,NowMs,AmountMs);
    return Cut==ReadyAtMs ? ReadyAtMs : FMath::Max(Cut,FMath::Min(ReadyAtMs,FloorAtMs));
}

void FLDCombatTrack::CutReadyAt(int64 NowMs, int64 AmountMs)
{
    ReadyAtMs=LDCombatSourceRules::ReduceReadyAt(ReadyAtMs,NowMs,AmountMs,ReuseFloorAtMs);
}

void FLDCombatTrack::RefreshReadyAt(int64 NowMs)
{
    ReadyAtMs=LDCombatSourceRules::RefreshReadyAt(ReadyAtMs,NowMs,ReuseFloorAtMs);
}

int64 LDCombatSourceRules::RefreshReadyAt(int64 ReadyAtMs, int64 NowMs, int64 FloorAtMs)
{
    return ReadyAtMs<=NowMs ? ReadyAtMs : FMath::Min(ReadyAtMs,FMath::Max(NowMs,FloorAtMs));
}

int32 LDCombatSourceRules::SlotOf(const FLDDemoContentDefinitions& Content, FName DefinitionId)
{
    const FString Id=DefinitionId.ToString();
    const FLDDemoAbilityDefinition* Ability=Content.Abilities.FindByPredicate([&Id](const FLDDemoAbilityDefinition& Row) { return Row.Id==Id; });
    return Ability ? LDProgression::CraftedSlot(*Ability) : INDEX_NONE;
}

int64 LDCombatSourceRules::MinReuseMs(const FLDDemoContentDefinitions& Content, FName DefinitionId)
{
    return FMath::Max<int64>(Content.Parameters.Slots.MinReuseMs(SlotOf(Content,DefinitionId)),0);
}

LDCombatSourceRules::FLDWallImpactOutcome LDCombatSourceRules::WallImpactOutcome(const FLDDemoGrammarParameters& Grammar, double RemainingCm,
    int64 UpgradeStunMs)
{
    FLDWallImpactOutcome Out;
    const FLDDemoRational& Min=Grammar.PinMinRemainingCm;
    const double MinCm=Min.Denominator>0 ? double(Min.Numerator)/double(Min.Denominator) : 0.;
    if (!FMath::IsFinite(RemainingCm) || RemainingCm<MinCm || RemainingCm<=0.) { return Out; }
    Out.bPinned=true;
    if (UpgradeStunMs>0) { Out.StunMs=UpgradeStunMs; }
    else { Out.PinMs=FMath::Max<int64>(Grammar.PinMs,0); }
    return Out;
}

int64 LDCombatSourceRules::PinImpactP2(const FLDDemoGrammarParameters& Grammar, int64 PusherADP2)
{
    const int64 AD=FMath::Max<int64>(PusherADP2,0), RatioBp=FMath::Max<int64>(Grammar.PinImpactADRatioBp,0);
    return FMath::Max<int64>(Grammar.PinImpactP2,0)+AD/10000*RatioBp+AD%10000*RatioBp/10000;
}

int64 LDCombatSourceRules::PassivePushKeepBp(int64 ResistSumBp, int64 FloorBp)
{
    const int64 Floor=FMath::Clamp<int64>(FloorBp,0,10000);
    const int64 Sum=FMath::Max<int64>(ResistSumBp,0);
    return FMath::Max(Floor,int64(10000)*10000/(10000+Sum));
}

int64 LDCombatSourceRules::MalletBonusBp(double UncappedPerSec, double ThresholdPerSec, int64 RatioBpSum, int64 CapBp, int64 ShareBp)
{
    if (!(ThresholdPerSec>0.) || !FMath::IsFinite(UncappedPerSec) || UncappedPerSec<=ThresholdPerSec || RatioBpSum<=0) { return 0; }
    // Whole percents over the threshold, bounded so the product stays inside int64 long before the cap.
    const int64 ExcessPercent=FMath::Min<int64>(int64(FMath::FloorToDouble((UncappedPerSec-ThresholdPerSec)/ThresholdPerSec*100.+1e-9)),1000000);
    const int64 Raw=ExcessPercent*FMath::Min<int64>(RatioBpSum,1000000);
    const int64 Shared=Raw/10000*FMath::Clamp<int64>(ShareBp,0,10000)+Raw%10000*FMath::Clamp<int64>(ShareBp,0,10000)/10000;
    return FMath::Clamp<int64>(Shared,0,FMath::Max<int64>(CapBp,0));
}

int64 LDCombatSourceRules::CommitWindowMs(const FLDDemoGrammarParameters& Grammar, ELDDemoTargetMode Mode)
{
    switch (Mode)
    {
    case ELDDemoTargetMode::DirectionProjectile: case ELDDemoTargetMode::DirectionLine: return FMath::Max<int64>(Grammar.CommitProjectileMs,0);
    case ELDDemoTargetMode::GroundPoint: case ELDDemoTargetMode::DirectionCone: case ELDDemoTargetMode::Self:
        return FMath::Max<int64>(Grammar.CommitGroundMs,0);
    case ELDDemoTargetMode::Unit: return FMath::Max<int64>(Grammar.CommitLockMs,0);
    default: return 0;
    }
}

bool LDCombatSourceRules::ApplyCommitWindow(const FLDDemoContentParameters& Parameters, FLDCombatActiveTerms& Terms)
{
    const FLDDemoRational& Displace=Parameters.Grammar.CommitDisplaceCm;
    const double DisplaceCm=Displace.Denominator>0 ? double(Displace.Numerator)/double(Displace.Denominator) : 0.;
    if (!LDCastLook::HeavyMoveOf(Terms.Values,DisplaceCm,Terms.bAceEmpowered).bHeavy) { return false; }
    Terms.bHeavyCommit=true;
    const int64 WindowMs=CommitWindowMs(Parameters.Grammar,Terms.Target.Mode);
    if (WindowMs<=Terms.WindupMs) { return false; }
    Terms.WindupMs=WindowMs;
    return true;
}

ELDWallSurface LDCombatSourceRules::WallSurfaceOf(bool bCreation, FStringView MeshName, TConstArrayView<FName> Tags)
{
    if (bCreation) { return ELDWallSurface::Creation; }
    for (const FName Tag : Tags)
    {
        const FString Text=Tag.ToString();
        if (Text.Equals(TEXT("LDSurface:Rail"),ESearchCase::IgnoreCase)) { return ELDWallSurface::Rail; }
        if (Text.Equals(TEXT("LDSurface:Concrete"),ESearchCase::IgnoreCase)) { return ELDWallSurface::Concrete; }
    }
    static const TCHAR* const MetalWords[]={TEXT("fence"),TEXT("rail"),TEXT("rails"),TEXT("railing"),TEXT("railings"),
        TEXT("guardrail"),TEXT("gate"),TEXT("iron"),TEXT("metal"),TEXT("steel"),TEXT("lamp"),TEXT("pole"),TEXT("hoop"),
        TEXT("container"),TEXT("ship"),TEXT("grille"),TEXT("grate"),TEXT("hydrant"),TEXT("car"),TEXT("sedan"),TEXT("van"),
        TEXT("truck"),TEXT("bus")};
    const auto IsMetal=[](FStringView Word)
    {
        for (const TCHAR* Metal : MetalWords) { if (Word.Equals(FStringView(Metal),ESearchCase::IgnoreCase)) { return true; } }
        return false;
    };
    int32 Start=0;
    for (int32 Index=1; Index<=MeshName.Len(); ++Index)
    {
        const bool bEnd=Index==MeshName.Len();
        const bool bBreak=bEnd || MeshName[Index]==TCHAR('_') || MeshName[Index]==TCHAR(' ')
            || (FChar::IsUpper(MeshName[Index]) && FChar::IsLower(MeshName[Index-1]));
        if (!bBreak) { continue; }
        FStringView Word=MeshName.Mid(Start,Index-Start);
        while (!Word.IsEmpty() && (Word[0]==TCHAR('_') || Word[0]==TCHAR(' '))) { Word.RightChopInline(1); }
        if (IsMetal(Word)) { return ELDWallSurface::Rail; }
        Start=Index;
    }
    return ELDWallSurface::Concrete;
}

int64 LDCombatSourceRules::BrainsAPPerPointP2(const FLDDemoContentDefinitions& Content)
{
    const FString Brains=LDMilestones::StatIdOf(ELDMilestoneStat::Brains);
    for (const FLDDemoStatDefinition& Stat : Content.Stats)
    {
        if (Stat.Id!=Brains) { continue; }
        int64 Out=0;
        for (const FLDDemoStatBonus& Bonus : Stat.PerPoint) { if (Bonus.Stat==ELDDemoBonusStat::APFlat) { Out+=FMath::Max<int64>(Bonus.Amount,0); } }
        return Out;
    }
    return 0;
}

int64 LDCombatSourceRules::BlankScaleTermP2(const LDMilestones::FStatPoints& Points, const FLDProjectedAttributes& Final,
    const FLDDemoSlotParameters& Slots, int64 BrainsAPPerPointP2, int64 RatioBp)
{
    if (RatioBp<=0) { return 0; }
    const int64 PerPoint[LDMilestones::StatCount]={Slots.PhysiquePerPointP2,Slots.ThickSkinPerPointP2,Slots.StrengthPerPointP2,
        Slots.BrainsPerPointP2,Slots.AgilityPerPointP2};
    double ScaleP2=0.;
    for (int32 Stat=0; Stat<LDMilestones::StatCount; ++Stat)
    { ScaleP2+=double(FMath::Max(Points.Points[Stat],0))*double(FMath::Max<int64>(PerPoint[Stat],0)); }
    // The ability power no brains point explains still scales the blank as it always did.
    const double PointAPP2=double(FMath::Max(Points.Of(ELDMilestoneStat::Brains),0))*double(FMath::Max<int64>(BrainsAPPerPointP2,0));
    ScaleP2+=FMath::Max(double(FMath::Max<int64>(Final.APP2,0))-PointAPP2,0.);
    const double TermP2=FMath::FloorToDouble(ScaleP2*double(RatioBp)/10000.+1.e-6);
    return TermP2>=double(MAX_int64/2) ? MAX_int64/2 : int64(TermP2);
}

FVector LDCombatSourceRules::CraftDashHeading(const FVector& AimDirection, ELDDemoTargetMode Mode, const FVector& Foot,
    const FVector& TargetPoint, const FVector& TargetFoot, const FVector& Facing)
{
    const FVector Aim=AimDirection.GetSafeNormal2D();
    if (!Aim.IsNearlyZero()) { return Aim; }
    const FVector Toward=Mode==ELDDemoTargetMode::GroundPoint ? (TargetPoint-Foot).GetSafeNormal2D()
        : Mode==ELDDemoTargetMode::Unit ? (TargetFoot-Foot).GetSafeNormal2D() : FVector::ZeroVector;
    return Toward.IsNearlyZero() ? Facing.GetSafeNormal2D() : Toward;
}

FVector LDCombatSourceRules::PlanarHeading(const FVector& Heading)
{
    const bool bHeading=!Heading.ContainsNaN() && FMath::Abs(Heading.Z)<=.01 && FMath::IsNearlyEqual(Heading.Size2D(),1.,.02);
    return bHeading ? Heading.GetSafeNormal2D() : FVector::ZeroVector;
}

FVector LDCombatSourceRules::SelfReleaseAim(const FLDDemoAbilityValues& Values, const FVector& PointerHeading)
{
    return DisplacesCaster(Values) ? PlanarHeading(PointerHeading) : FVector::ZeroVector;
}

bool LDCombatSourceRules::DisplacesCaster(const FLDDemoAbilityValues& Values)
{
    return Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    {
        return Effect.GetOp()==ELDDemoEffectOp::Dash;
    });
}

bool LDCombatSourceRules::IsOffensive(const FLDDemoAbilityValues& Values)
{
    return Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Breach:
        case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Knockback:
        case ELDDemoEffectOp::Zone: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::ZoneSlow: case ELDDemoEffectOp::ZoneBurn:
        case ELDDemoEffectOp::Wet: case ELDDemoEffectOp::Electrify:
        case ELDDemoEffectOp::ZoneWet: case ELDDemoEffectOp::Rot: case ELDDemoEffectOp::Chill:
            return true;
        default:
            return false;
        }
    });
}

int64 LDCombatSourceRules::BuildSafeAtMs(int64 LastUnsafeAtMs, int64 WindowMs)
{
    if (LastUnsafeAtMs<=0) { return 0; }
    return WindowMs>MAX_int64-LastUnsafeAtMs ? MAX_int64 : LastUnsafeAtMs+FMath::Max<int64>(WindowMs,0);
}

FLDAttributeProjectionResult LDCombatSourceRules::ProjectBuildInput(const FLDBuildProjectionInput& Build,
    const FLDDemoContentSnapshot& Content)
{
    FLDAttributeBuildValues Values(Build.Level,Build.StatPoints);
    Values.Cards=Build.Cards;
    for (const FLDLearnedActiveValue& Active : Build.Actives)
    {
        if (Active.bNonAttack) { Values.NonAttackActives.Add(Active.AbilityId); }
    }
    Values.DevBonuses=Build.DevBonuses;
    Values.CardGrowth=Build.CardGrowth;
    FLDAttributeProjectionResult Result=LDAttributeProjection::Project(Values,Content);
    if (Build.DailyGrowBp>0 && Result.IsSuccess())
    {
        FLDAttributeProjection& Projection=Result.Value.GetValue();
        const int64 Grown=Projection.Final.MaxHPP2+LDSkillCraft::ShareP2(Projection.Final.MaxHPP2,Build.DailyGrowBp);
        Projection.Final.MaxHPP2=Grown;
        if (FLDAttributeContributions* Row=Projection.Contributions.FindByPredicate([](const FLDAttributeContributions& Item)
            { return Item.Attribute==ELDProjectedAttribute::MaxHP; }))
        {
            int64 Divisor=FMath::Max<int64>(Grown,1), Other=100;
            while (Other!=0) { const int64 Rest=Divisor%Other; Divisor=Other; Other=Rest; }
            Row->Final.Numerator=Grown/Divisor;
            Row->Final.Denominator=100/Divisor;
        }
    }
    return Result;
}

bool ALDCombatDirector::ProjectBuild(const FLDBuildProjectionInput& Build, FLDAttributeProjection& Out, FString& Error) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content)
    {
        Error=TEXT("Build projection requires the approved Demo content.");
        return false;
    }
    const FLDAttributeProjectionResult Projected=LDCombatSourcesDetail::ProjectInput(Build,*Content);
    if (!Projected.IsSuccess())
    {
        Error=FString::Printf(TEXT("Build projection refused: %s: %s"),*Projected.Error.Field,*Projected.Error.Message);
        return false;
    }
    Out=Projected.Value.GetValue();
    Error.Reset();
    return true;
}

const FLDCombatTrack* ALDCombatDirector::TrackFor(const FLDCombatEntityRecord& Record, ELDCombatEntry Entry) const
{
    if (Entry==ELDCombatEntry::Dash)
    {
        return Record.Tracks.FindByPredicate([](const FLDCombatTrack& Track) { return Track.Kind==ELDCombatSourceKind::Innate; });
    }
    if (const FLDLearnedActiveValue* Learned=LDCombatSourcesDetail::FindLearned(Record.Build,Entry))
    {
        return Record.Tracks.FindByPredicate([Learned](const FLDCombatTrack& Track)
        { return Track.Kind==ELDCombatSourceKind::Learned && Track.DefinitionId==Learned->AbilityId; });
    }
    return nullptr;
}

FLDCombatTrack* ALDCombatDirector::TrackFor(FLDCombatEntityRecord& Record, ELDCombatEntry Entry)
{
    return const_cast<FLDCombatTrack*>(
        static_cast<const ALDCombatDirector*>(this)->TrackFor(static_cast<const FLDCombatEntityRecord&>(Record),Entry));
}

bool ALDCombatDirector::ResolveEntry(const FLDCombatEntityRecord& Record, ELDCombatEntry Entry, FLDCombatSourceRef& OutSource,
    const FLDDemoAbilityDefinition*& OutAbility) const
{
    OutSource=FLDCombatSourceRef();
    OutAbility=nullptr;
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return false; }
    FString LookupError;
    if (Entry==ELDCombatEntry::Dash)
    {
        // Every contender holds the innate dash; camp members have no D entry.
        if (Record.Kind!=ELDVictimKind::Contender || Content->Get().Character.Dash.Values.Effects.IsEmpty()) { return false; }
        OutSource.Kind=ELDCombatSourceKind::Innate;
        OutSource.DefinitionId=LDCombatSourceRules::InnateDashId();
        return true;
    }
    if (const FLDLearnedActiveValue* Learned=LDCombatSourcesDetail::FindLearned(Record.Build,Entry))
    {
        const FLDDemoAbilityDefinition* Ability=nullptr;
        if (Learned->AbilityId.IsNone() || !Content->FindAbilityByName(Learned->AbilityId,Ability,LookupError) || !Ability)
        { return false; }
        OutSource.Kind=ELDCombatSourceKind::Learned;
        OutSource.DefinitionId=Learned->AbilityId;
        OutAbility=Ability;
        return true;
    }
    return false;
}

bool ALDCombatDirector::ActiveOf(const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source,
    const FLDDemoAbilityDefinition* Ability, FLDCombatActiveTerms& Out, const FLDRunUpSample* LockedRunUp) const
{
    Out=FLDCombatActiveTerms();
    const FLDDemoContentSnapshot* Content=Catalog();
    const FLDDemoAbilityValues* Values=nullptr;
    if (Ability && Content)
    {
        // The release snapshot: the delivery's value set grown for the owner's level.
        Values=Content->FindValues(*Ability,Record.Build.Level);
        if (!Values) { return false; }
        Out.Target=Ability->Target;
        Out.WindupMs=Ability->WindupMs;
    }
    else if (Source.Kind==ELDCombatSourceKind::Innate && Content)
    {
        const FLDDemoDashDefinition& Dash=Content->Get().Character.Dash;
        Values=&Dash.Values;
        Out.Target=Dash.Target;
        Out.WindupMs=Dash.WindupMs;
    }
    if (!Values) { return false; }
    Out.Values=*Values;
    // #198 F: the installed mods of this active rewrite its terms (an unresolvable build is no executable active).
    FString Error;
    // 连珠炮 (stat_scale attack speed) reads the attack speed the body really has now: its temporary terms (上头, 盯死一个,
    // 溜冰场) included; every other term compiles from the build.
    const FLDAttributeProjection* Compiled=&Record.Projection;
    FLDAttributeProjection Live;
    const FLDBodyCombatState* Body=FindEntityBody(Record.Entity);
    if (LockedRunUp) { Out.RunUp=*LockedRunUp; }
    else if (Body && !Body->bPendingDeath && Record.Projection.RunUpWindowMs>0)
    {
        const auto* Mode=Core();
        if (!Mode || !EffectiveMoveSpeed(*Body,Out.RunUp.SpeedCmPerSec)) { return false; }
        Out.RunUp.NetCm=Body->RunUp.NetCm(double(Mode->GetAuthorityNowMs())/1000.,Record.Projection.RunUpWindowMs);
    }
    if (Body && !Body->bPendingDeath && (Body->AttributeProjection.Final.AttackSpeed.Numerator!=Record.Projection.Final.AttackSpeed.Numerator
        || Body->AttributeProjection.Final.AttackSpeed.Denominator!=Record.Projection.Final.AttackSpeed.Denominator))
    {
        Live=Record.Projection;
        Live.Final.AttackSpeed=Body->AttributeProjection.Final.AttackSpeed;
        Compiled=&Live;
    }
    // CARDS.SkillScale* reads the caster's attributes now (temporary AD, AP, resistance and max HP included), as its hover does.
    const FLDProjectedAttributes* ScaleFinal=Body && !Body->bPendingDeath ? &Body->AttributeProjection.Final : nullptr;
    if (!CompileActive(*Compiled,Source,Out,Error,ScaleFinal))
    {
        UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_WORKSHOP_COMPILE_FAILED entity=%s source=%s error=%s"),*LDLog::Id(Record.Entity),
            *LDLog::Source(Source),*Error);
        return false;
    }
    // Auto-empower: while the experiment runs a learned Q/W/E costs no momentum (only its cooldown limits it).
    if (Record.bUnlimitedSkills || (Source.Kind==ELDCombatSourceKind::Learned && EmpowerTerms())) { Out.Values.MomentumCostP2=0; }
    return true;
}

bool ALDCombatDirector::InnateDashFor(FLDInnateDashTerms& Out, FString& Error) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content)
    {
        Error=TEXT("The innate dash requires the approved Demo content.");
        return false;
    }
    return LDCombatSourceRules::InnateDashTerms(*Content,Out,Error);
}

bool ALDCombatDirector::AbilityCooldownMs(const FLDDemoContentSnapshot& Content, const FLDBodyCombatState& Body,
    bool bInnate, int64 BaseMs, int64& Out, FString& Error) const
{
    const auto& Params=Content.Get().Parameters;
    const ILDLifeAuthority* Life=Authority();
    Out=BaseMs;
    if (bInnate)
    {
        if (Life && Life->HasDaily(ELDDailyModifier::Bumper))
        { Out=LDPacing::CutCooldownMs(Out,Params.Daily.BumperDashCooldownCutBp); }
        int64 IceCutBp=0;
        if (!IceDashCutBp(Body,IceCutBp,Error)) { return false; }
        if (IceCutBp>0) { Out=LDPacing::CutCooldownMs(Out,IceCutBp); }
    }
    else
    {
        if (!LDTactical::CooldownDurationMs(BaseMs,Body.AttributeProjection.Final.CooldownHasteP2,
            Content.Get().Formulas.HasteScaleP2,Out,Error)) { return false; }
        if (Life && Life->HasDaily(ELDDailyModifier::FreeSkills))
        { Out=LDPacing::CutCooldownMs(Out,Params.Daily.FreeSkillCooldownCutBp); }
        // Phase 2B 擂台战意: a learned cooldown started inside the open arena runs OBJECTIVE.ArenaCooldownHaste faster; the
        // slot's shortest reuse (Track.ReuseFloorAtMs) still holds.
        if (Life && Body.Victim.Kind==ELDVictimKind::Contender)
        {
            if (const int64 HasteBp=Life->ArenaCooldownHasteBp(Body.Victim.EntityId); HasteBp>0) { Out=LDPacing::HasteCooldownMs(Out,HasteBp); }
        }
    }
    if (IsRestContender(Body)) { Out=LDPacing::CutCooldownMs(Out,RestCooldownReductionBp); }
    // Respect the technical floor of a learned active's animation and networking.
    if (!bInnate) { Out=FMath::Max(Out,Params.SkillRanks.CooldownFloorMs); }
    return true;
}

bool ALDCombatDirector::InstallmentCooldownMs(const FLDDemoContentSnapshot& Content, const FLDBodyCombatState& Body,
    int64 InstallmentMs, bool bFreeSkillDay, int64& Out, FString& Error) const
{
    Out=0;
    if (!LDTactical::CooldownDurationMs(InstallmentMs,Body.AttributeProjection.Final.CooldownHasteP2,
            Content.Get().Formulas.HasteScaleP2,Out,Error)) { return false; }
    if (bFreeSkillDay) { Out=LDPacing::CutCooldownMs(Out,Content.Get().Parameters.Daily.FreeSkillCooldownCutBp); }
    if (IsRestContender(Body)) { Out=LDPacing::ShareBp(Out,10000-RestCooldownReductionBp); }
    return true;
}

FLDCombatEntryView ALDCombatDirector::EntryView(const FLDCombatEntityRecord& Record, const FLDBodyCombatState* Body,
    ELDCombatEntry Entry, int64 NowMs) const
{
    FLDCombatEntryView View;
    View.Entry=Entry;
    FLDCombatSourceRef Source;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    if (!ResolveEntry(Record,Entry,Source,Ability))
    {
        // An occupied slot whose definition cannot resolve still names what the owner holds.
        if (const FLDLearnedActiveValue* Learned=LDCombatSourcesDetail::FindLearned(Record.Build,Entry))
        {
            View.SourceKind=ELDCombatSourceKind::Learned;
            View.DefinitionId=Learned->AbilityId;
        }
        View.Unavailable=ELDCombatReject::SourceUnavailable;
        return View;
    }
    View.SourceKind=Source.Kind;
    View.DefinitionId=Source.DefinitionId;
    FLDCombatActiveTerms Terms;
    if (!ActiveOf(Record,Source,Ability,Terms))
    {
        View.Unavailable=ELDCombatReject::SourceUnavailable;
        return View;
    }
    if (Body) { ApplyArcaneRune(*Body, Source, NowMs, Terms); }
    const FLDDemoTargetDefinition* Target=&Terms.Target;
    const FLDDemoAbilityValues* Values=&Terms.Values;
    View.TargetMode=static_cast<uint8>(Target->Mode);
    View.MomentumCostP2=Values->MomentumCostP2;
    View.bPrecisePlacement=Target->Mode==ELDDemoTargetMode::GroundPoint && LDSkillCraft::PrecisePlacement(Values->Effects);
    // P1-C 单一权威几何: the radii this release would hit with now (its body's growth once it has one).
    const FLDReleaseGeometry Geometry=Body ? ReleaseGeometryOf(*Body,Terms)
        : LDCombatSourceRules::ReleaseGeometryOf(Terms.Target,Terms.Values,1.,1.);
    View.AreaRadiusCm=float(Target->Mode==ELDDemoTargetMode::Self || Geometry.ImpactCm<=0. ? Geometry.SelfAreaCm : Geometry.ImpactCm);
    View.ZoneRadiusCm=float(Geometry.ZoneCm);
    View.ProjectileRadiusCm=float(Geometry.FlightHalfWidthCm);
    for (const FLDDemoEffectDefinition& Effect : Values->Effects)
    {
        const auto Cm=[](const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; };
        // A wall's blocker runs its length plus its half thickness at each end (ShapeBagBlocker), grown by 越杀越大 and held to
        // its cap as the release raises it (GrownBagOf).
        if (Effect.GetOp()==ELDDemoEffectOp::Tape)
        { View.TapeLengthCm=FMath::Max(View.TapeLengthCm,int32(FMath::RoundToDouble(Cm(Effect.DistanceCm)))); }
        else if (Effect.GetOp()==ELDDemoEffectOp::Bag && Effect.ExtraDistanceCm.Numerator>0)
        {
            const FGrownBag Grown=GrownBagOf(Effect,Geometry.GrowScale,Terms.WallLengthCap);
            View.WallLengthCm=FMath::Max(View.WallLengthCm,int32(FMath::RoundToDouble(Grown.WholeLengthCm())));
            View.WallThickCm=FMath::Max(View.WallThickCm,int32(FMath::RoundToDouble(2.*Grown.BodyCm)));
        }
        // The spring trap's catch (its blast radius, grown as the release lays it) and launch (COMBAT.TrapLaunchCm).
        else if (Effect.GetOp()==ELDDemoEffectOp::ContactTrap)
        {
            View.TrapRadiusCm=FMath::Max(View.TrapRadiusCm,int32(FMath::RoundToDouble(Cm(Effect.RadiusCm)*Geometry.GrowScale)));
            if (const FLDDemoContentSnapshot* TrapContent=Catalog())
            { View.TrapLaunchCm=int32(FMath::RoundToDouble(Cm(TrapContent->Get().Parameters.Grammar.TrapLaunchCm))); }
        }
        else if (Effect.GetOp()==ELDDemoEffectOp::EscortBag)
        {
            View.BoardWidthCm=FMath::Max(View.BoardWidthCm,int32(FMath::RoundToDouble(2.*Cm(Effect.RadiusCm))));
            View.BoardAheadCm=int32(FMath::RoundToDouble(Cm(Effect.DistanceCm)));
        }
        else if (Effect.GetOp()==ELDDemoEffectOp::WallBounce)
        { View.FlightBounces=uint8(FMath::Clamp(int32(View.FlightBounces)+Effect.Count,0,255)); }
        else if (Effect.GetOp()==ELDDemoEffectOp::ProjectileReturn) { View.bFlightReturns=true; }
        else if (Effect.GetOp()==ELDDemoEffectOp::Knockback)
        { View.KnockCm=FMath::Max(View.KnockCm,int32(FMath::RoundToDouble(Cm(Effect.DistanceCm)))); }
        // The stake's post: PlaceStake's bag body (its radius, not grown) where StakeAtCasterFoot stands it.
        else if (Effect.GetOp()==ELDDemoEffectOp::LinkLine && View.StakeRadiusCm==0)
        {
            View.StakeRadiusCm=FMath::Max(int32(FMath::RoundToDouble(Cm(Effect.RadiusCm))),1);
            View.bStakeAtFeet=LDCombatSourceRules::StakeAtCasterFoot(Target->Mode,*Values);
        }
        // The first fan row is the one the release spreads with (StartSkillDelivery's FindOp).
        else if (Effect.GetOp()==ELDDemoEffectOp::ProjectileFan && Target->Mode==ELDDemoTargetMode::GroundPoint && View.GroundFanCount==0)
        {
            View.GroundFanCount=uint8(FMath::Clamp(Effect.Count,1,255));
            View.GroundFanAngleDegrees=float(Cm(Effect.AngleDegrees));
        }
    }
    // The owner's card text reads what this release would do now: its damage factors and its hasted cooldown.
    if (Source.Kind==ELDCombatSourceKind::Learned && Body && Catalog())
    {
        const FLDDemoContentSnapshot& Content=*Catalog();
        TArray<FLDDamageFactor> Factors;
        FString FactorError;
        int64 FactorBp=10000;
        bool bCapped=false;
        if (ReleaseFactors(*Body,Record,Source,TrackFor(Record,Entry),NowMs,Factors,FactorError))
        {
            for (const FLDDamageFactor& Factor : Factors)
            {
                const int32 At=View.FactorKeys.Find(Factor.Key);
                if (At==INDEX_NONE) { View.FactorKeys.Add(Factor.Key); View.FactorBps.Add(Factor.Bp); }
                else { View.FactorBps[At]+=Factor.Bp; }
            }
            if (Body->HasRune(ELDFieldPickupKind::Damage, NowMs))
            { Factors.Add({FName(TEXT("rune_spell_damage")), Content.Get().Parameters.RuneDamageSpellAmpBp}); }
            if (LDTactical::DamageFactorProduct(Factors,Content.Get().Parameters.DamageFactorTechCapBp,FactorBp,bCapped,FactorError))
            { View.DamageFactorBp=FactorBp; }
        }
        if (!Record.bUnlimitedSkills)
        {
            int64 DurationMs=0;
            FString CooldownError;
            if (AbilityCooldownMs(Content,*Body,false,Values->CooldownMs,DurationMs,CooldownError))
            {
                View.NextCooldownMs=IsRestContender(*Body) ? DurationMs
                    : FMath::Max(DurationMs,LDCombatSourceRules::MinReuseMs(Content.Get(),Source.DefinitionId));
            }
        }
    }
    // A dash has no authored target range; its reach is the Dash effect distance of the active.
    const FLDDemoEffectDefinition* Dash=Target->Mode==ELDDemoTargetMode::DirectionDash
        ? Values->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==ELDDemoEffectOp::Dash; })
        : nullptr;
    const FLDDemoRational& Reach=Dash ? Dash->DistanceCm : Target->RangeCm;
    double RangeCm=LDCombatSourcesDetail::RationalValue(Reach);
    if (Body && Source.Kind!=ELDCombatSourceKind::Innate && !Dash)
    {
        FString RangeError;
        double LiveRangeCm=0.;
        if (CastRangeCm(*Body,*Target,LiveRangeCm,RangeError)) { RangeCm=LiveRangeCm; }
    }
    View.RangeCm=LDCombatSourcesDetail::DisplayCm(LDCombatSourceRules::FlightRangeCm(Target->Mode,*Values,RangeCm));
    FLDInnateDashTerms Innate;
    FString TermsError;
    if (Source.Kind==ELDCombatSourceKind::Innate)
    {
        if (!InnateDashFor(Innate,TermsError))
        {
            View.Unavailable=ELDCombatReject::AuthorityDataUnavailable;
            return View;
        }
        // D05: one dash of the charged D runs the card's distance (ScaleInnateDash).
        const FLDDemoRational& RangeBase=Terms.DashExtraCharges>0 && Terms.DashChargeDistanceCm.Denominator>0 ? Terms.DashChargeDistanceCm : Innate.DistanceCm;
        View.RangeCm=int32(FMath::RoundToDouble(double(LDCombatSourcesDetail::DisplayCm(LDCombatSourcesDetail::RationalValue(RangeBase)))*double(Terms.DashScaleBp)/10000.));
        View.MomentumCostP2=0;
        if (const auto* Content=Catalog(); Body && Content && !Record.bUnlimitedSkills)
        {
            LDCombatSourceRules::ScaleInnateDash(Innate,Terms);
            AbilityCooldownMs(*Content,*Body,true,Innate.CooldownMs,View.NextCooldownMs,TermsError);
        }
    }
    if (const FLDCombatTrack* Track=TrackFor(Record,Entry))
    {
        View.IssuedCooldownId=Track->IssuedCooldownId;
        if (!Record.bUnlimitedSkills)
        {
            View.ReadyAtMs=Track->ReadyAtMs;
            View.CooldownMs=Track->LastDurationMs;
            View.InstallmentMs=Track->LastInstallmentMs;
        }
    }
    if (Body) { View.BlinkUntilMs=BlinkUntilMs(*Body,Source,NowMs); }
    if (Body && QuickWitCutBp(*Body,Source,NowMs)>0) { View.QuickWitUntilMs=Body->QuickWitUntilMs; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Body || Body->bPendingDeath || !Content) { View.Unavailable=ELDCombatReject::Dead; return View; }
    // The cost the release would take now (ReleaseAbility): nothing for the innate dash or a K12 health payment, the
    // quick-wit cut taken off (EffectiveMomentumCostP2, the admission's price), so the owner and the AI read what it pays.
    View.MomentumCostP2=EffectiveMomentumCostP2(*Body,Source,Terms,NowMs);
    FLDActiveGateInput Gate;
    Gate.NowMs=NowMs;
    Gate.ReadyAtMs=View.ReadyAtMs;
    {
        // D05's dash charges ride on the D track too; a Q/W/E reads its own charges (ActiveChargesOf).
        FString ChargeError;
        int32 Charges=1;
        if (!ActiveChargesOf(*Body,Source,Terms,Charges,ChargeError))
        {
            View.Unavailable=ELDCombatReject::AuthorityDataUnavailable;
            return View;
        }
        Gate.Charges=Charges;
        Gate.ChargeMs=View.CooldownMs;
        View.Charges=uint8(FMath::Clamp(Charges,1,255));
    }
    Gate.MomentumP2=Body->Resources.MomentumP2;
    Gate.MomentumCostP2=View.MomentumCostP2;
    // 分期: a holder short of the cost can still release it (the shortfall becomes cooldown).
    if (InstallmentApplies(*Body,Source.Kind==ELDCombatSourceKind::Innate,Terms.HPCostBpPerMomentum>0,
            Gate.MomentumCostP2))
    { Gate.MomentumCostP2=Gate.MomentumP2; }
    // Only an action that displaces its caster is a dash for the root matrix (a ground zone is not).
    Gate.bDash=LDCombatSourceRules::DisplacesCaster(*Values);
    Gate.Roots=&Body->Roots;
    Gate.bControlBlocked=IsCastBlocked(*Body,Source.Kind);
    Gate.bDisplacementBlocked=IsActionBlocked(*Body,ELDCombatControlAction::Displacement);
    View.Unavailable=LDCombatSourceRules::ActiveGate(Gate,Content->Get().Policies);
    // 技能不要钱: a Q/W/E the body cannot pay DAILY.FreeSkillHPCost for and live is refused (the AI and the key read it).
    if (View.Unavailable==ELDCombatReject::None && Source.Kind!=ELDCombatSourceKind::Innate)
    {
        const ILDLifeAuthority* DailyMode=Authority();
        if (DailyMode && DailyMode->HasDaily(ELDDailyModifier::FreeSkills)
            && Body->Resources.HpP2<=LDSkillCraft::ShareP2(Body->Resources.MaxHpP2,Content->Get().Parameters.Daily.FreeSkillHPCostBp))
        { View.Unavailable=ELDCombatReject::HealthShort; }
    }
    // blink_back: inside its release's window the cooling key stays pressable (ProcessDirect turns the press into the blink).
    if (View.Unavailable==ELDCombatReject::Cooldown && !Gate.bControlBlocked && !Gate.bDisplacementBlocked && HasBlinkBack(*Body,Source,NowMs))
    { View.Unavailable=ELDCombatReject::None; }
    if (View.Unavailable==ELDCombatReject::None && Body->Action.IsSet() && Body->Action->Kind==ELDCombatActionKind::Ability
        && !DashCancelsOwnWindup(*Body,Entry,NowMs))
    { View.Unavailable=ELDCombatReject::Busy; }
    if (const ALDGameMode* Mode=Core(); Mode && Body->Victim.Kind==ELDVictimKind::Contender && !Mode->ModeActionsOpen(Body->Victim.EntityId))
    { View.Unavailable=ELDCombatReject::NotStarted; }
    return View;
}

bool ALDCombatDirector::SkillChargesOf(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoAbilityValues& Values,
    int32& Out, FString& Error) const
{
    // Every learned Q/W/E skill is a crafted delivery.
    const bool bCrafted=Source.Kind==ELDCombatSourceKind::Learned;
    TArray<FLDPassiveEffectRef> Stalls;
    if (!HostedOn(Body.AttributeProjection, ELDDemoEffectOp::DoubleStall, Source, Stalls, Error)) { return false; }
    Out=LDCombatSourceRules::SkillCharges(Values, Stalls.Num(), bCrafted);
    return true;
}

bool ALDCombatDirector::ActiveChargesOf(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
    int32& Out, FString& Error) const
{
    Out=1;
    if (Source.Kind!=ELDCombatSourceKind::Innate && !SkillChargesOf(Body,Source,Terms.Values,Out,Error)) { return false; }
    Out=FMath::Max(Out,1)+FMath::Max(Terms.DashExtraCharges,0);
    return true;
}

void ALDCombatDirector::MarkViewChanged(const FGuid& Entity)
{
    if (FLDCombatEntityRecord* Record=FindRecord(Entity)) { ++Record->ViewRevision; }
}

void ALDCombatDirector::MarkBuildUnsafe(const FGuid& Entity, int64 NowMs)
{
    FLDCombatEntityRecord* Record=FindRecord(Entity);
    if (!Record || Record->Kind!=ELDVictimKind::Contender || NowMs<=Record->LastBuildUnsafeAtMs) { return; }
    Record->LastBuildUnsafeAtMs=NowMs;
    // The owner Combat view republishes the new BuildSafeAtMs (#222: only the HUD's combat fold reads it).
    ++Record->ViewRevision;
}

int64 ALDCombatDirector::ReadBuildSafeAtMs(const FGuid& Contender) const
{
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Record || Record->Kind!=ELDVictimKind::Contender || !Content) { return 0; }
    return LDCombatSourceRules::BuildSafeAtMs(Record->LastBuildUnsafeAtMs,Content->Get().Parameters.BuildSafeWindowMs);
}

FLDCombatPrepareResult ALDCombatDirector::PrepareBuildChange(const FLDCombatCaller& Caller, const FLDBuildProjectionInput& Input,
    const FLDExpectedBuildVersions& Expected) const
{
    using EPrepare=ELDCombatPrepareError;
    const ALDGameMode* Mode=Core();
    if (!HasAuthority() || !Mode)
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::NotAuthority,TEXT("NotAuthority: only the authority Combat owner prepares builds.")); }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content)
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::Catalog,TEXT("Catalog: the approved Demo content is not loaded.")); }
    if (!Caller.Match.IsValid() || Caller.Match!=Mode->GetMatchContext())
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::StaleMatch,TEXT("StaleMatch: the caller is not bound to the current match.")); }
    const FLDCombatEntityRecord* Record=Caller.Kind==ELDVictimKind::Contender ? FindRecord(Caller.EntityId) : nullptr;
    if (!Record || Record->Kind!=ELDVictimKind::Contender)
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::UnknownContender,TEXT("UnknownContender: no persistent Combat record.")); }
    if (Expected.BuildRevision!=Record->Installed.BuildRevision)
    {
        return LDCombatSourcesDetail::PrepareFailure(EPrepare::StaleBuild,FString::Printf(
            TEXT("StaleBuild: expected %llu but Combat installed %llu."),Expected.BuildRevision,Record->Installed.BuildRevision));
    }
    // Growth never names the DEV test layer or the grow cards' match growth. The DEV layer rides along; the match growth is
    // recomputed from the proposed cards and the match counters, so removing a grow card drops its growth at once and a
    // new copy adds the counters' share at once.
    if (!Input.DevBonuses.IsEmpty() || !Input.CardGrowth.IsEmpty())
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::InvalidInput,TEXT("InvalidInput: only Combat holds the DEV layer and card growth.")); }
    FLDBuildProjectionInput Effective=Input;
    Effective.DevBonuses=Record->Build.DevBonuses;
    FString Reason;
    if (!LDCombatSourcesDetail::ValidateBuildInput(Effective,Record->Installed,*Content,Reason))
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::InvalidInput,Reason); }
    const FLDAttributeProjectionResult Proposed=LDCombatSourcesDetail::ProjectInput(Effective,*Content);
    if (!Proposed.IsSuccess())
    {
        return LDCombatSourcesDetail::PrepareFailure(LDCombatSourcesDetail::FromProjectionError(Proposed.Error.Code),
            FString::Printf(TEXT("Projection refused: %s: %s"),*Proposed.Error.Field,*Proposed.Error.Message));
    }
    if (!CardGrowthTerms(Proposed.Value.GetValue(),Record->CardGrowth,Effective.CardGrowth,Reason))
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::Catalog,Reason); }
    return PrepareProjected(*Mode,*Content,*Record,Caller.EntityId,Effective,Expected);
}

FLDCombatPrepareResult ALDCombatDirector::PrepareProjected(const ALDGameMode& ModeRef, const FLDDemoContentSnapshot& ContentRef,
    const FLDCombatEntityRecord& RecordRef, const FGuid& Contender, const FLDBuildProjectionInput& Input,
    const FLDExpectedBuildVersions& Expected) const
{
    using EPrepare=ELDCombatPrepareError;
    const ALDGameMode* Mode=&ModeRef;
    const FLDDemoContentSnapshot* Content=&ContentRef;
    const FLDCombatEntityRecord* Record=&RecordRef;
    FString Reason;
    const FLDAttributeProjectionResult Projected=LDCombatSourcesDetail::ProjectInput(Input,*Content);
    if (!Projected.IsSuccess())
    {
        return LDCombatSourcesDetail::PrepareFailure(LDCombatSourcesDetail::FromProjectionError(Projected.Error.Code),
            FString::Printf(TEXT("Projection refused: %s: %s"),*Projected.Error.Field,*Projected.Error.Message));
    }
    const FLDAttributeProjection& Projection=Projected.Value.GetValue();
    EPrepare Code=EPrepare::None;
    FLDBasicTiming Timing;
    float WalkSpeed=0;
    if (!LDCombatSourcesDetail::ProjectedBasicTiming(Projection,*Content,Timing,Code,Reason))
    { return LDCombatSourcesDetail::PrepareFailure(Code,Reason); }
    if (!LDCombatSourcesDetail::NativeWalkSpeed(Projection.Final.MoveSpeedCmPerSec,WalkSpeed))
    { return LDCombatSourcesDetail::PrepareFailure(EPrepare::NumericDomain,TEXT("NumericDomain: the projected move speed has no native value.")); }
    TArray<FLDCombatBindingPlan> Plan;
    if (!LDCombatSourceRules::PlanTrackBindings(*Record,Input,Mode->GetAuthorityNowMs(),*Content,Plan,Code,Reason))
    { return LDCombatSourcesDetail::PrepareFailure(Code,Reason); }
    FLDPreparedCombatProjection Prepared;
    const FLDBodyCombatState* Body=FindEntityBody(Contender);
    if (Body && !Body->bPendingDeath)
    {
        // One final-maximum conversion of HP; momentum has a fixed maximum and keeps its value. A dead contender
        // changes only the persistent build.
        FLDResourceMaxChangeInput HpChange;
        HpChange.Pool=ELDResourcePool::HP;
        HpChange.OldCurrentP2=Body->Resources.HpP2;
        HpChange.OldMaxP2=Body->Resources.MaxHpP2;
        HpChange.NewMaxP2=Projection.Final.MaxHPP2;
        const FLDResourceMaxChangeResult Hp=LDAttributeProjection::ResourceMaxChange(HpChange,*Content);
        if (!Hp.IsSuccess())
        {
            return LDCombatSourcesDetail::PrepareFailure(LDCombatSourcesDetail::FromProjectionError(Hp.Error.Code),
                FString::Printf(TEXT("HP maximum change refused: %s: %s"),*Hp.Error.Field,*Hp.Error.Message));
        }
        Prepared.bAlive=true;
        Prepared.Body={Body->Victim,Body->Identity};
        Prepared.ExpectedResourceRevision=Body->Resources.Revision;
        Prepared.NewHPP2=Hp.Value->NewCurrentP2;
        Prepared.NewMaxHPP2=Projection.Final.MaxHPP2;
    }
    Prepared.Match=Mode->GetMatchContext();
    Prepared.Contender=Contender;
    Prepared.Expected=Expected;
    Prepared.Input=Input;
    Prepared.Projection=Projection;
    Prepared.BindingPlan=MoveTemp(Plan);
    Prepared.ExpectedSourceRevision=Record->SourceRevision;
    FLDCombatPrepareResult Result;
    Result.Value.Emplace(MoveTemp(Prepared));
    return Result;
}

bool ALDCombatDirector::PublicActivesOf(const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content,
    FLDObservedActivesView& Out)
{
    Out=FLDObservedActivesView();
    for (const FLDLearnedActiveValue& Active : Build.Actives)
    {
        const int32 Slot=Active.Entry==ELDCombatEntry::Q ? 0 : Active.Entry==ELDCombatEntry::W ? 1
            : Active.Entry==ELDCombatEntry::E ? 2 : INDEX_NONE;
        const FLDDemoAbilityDefinition* Ability=nullptr;
        FString LookupError;
        if (Slot==INDEX_NONE || Out.Abilities[Slot]!=0
            || !Content.FindAbilityByName(Active.AbilityId,Ability,LookupError) || !Ability || Ability->NativeId==0)
        { return false; }
        Out.Abilities[Slot]=Ability->NativeId;
    }
    return true;
}

void ALDCombatDirector::ApplyBuildChange(FLDPreparedCombatProjection&& Prepared, const FLDGameplayWritePermit& Permit)
{
    ALDGameMode* Mode=Core();
    if (!Mode)
    {
        UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_BUILD_APPLY_NO_CORE contender=%s"),*Prepared.Contender.ToString());
        return;
    }
    const FLDDemoContentSnapshot* Content=Catalog();
    const ELDCommitPhase Phase=Permit.GetPhase();
    const bool bGrowthPhase=Phase==ELDCommitPhase::DeathsAndRewards || Phase==ELDCommitPhase::RespawnsAndWorld
        || Phase==ELDCommitPhase::Transactions;
    FLDCombatEntityRecord* Record=FindRecord(Prepared.Contender);
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=Prepared.bAlive ? FindBody(Prepared.Body,&Actor) : nullptr;
    const FLDBodyCombatState* Current=FindEntityBody(Prepared.Contender);
    bool bValid=bGrowthPhase && Mode->ValidateWritePermit(Permit,Phase)==ELDCommitReject::None && Content!=nullptr
        && Prepared.Match==Mode->GetMatchContext() && Record && Record->Kind==ELDVictimKind::Contender
        && Record->Installed.BuildRevision==Prepared.Expected.BuildRevision
        && Record->SourceRevision==Prepared.ExpectedSourceRevision
        && (Prepared.bAlive
            ? Body && Actor && Actor->GetCharacterMovement() && !Body->bPendingDeath
                && Body->Resources.Revision==Prepared.ExpectedResourceRevision
            : !Current || Current->bPendingDeath);
    TArray<FGuid> PlannedIds;
    for (int32 Index=0; bValid && Index<Prepared.BindingPlan.Num(); ++Index)
    {
        const FLDCombatBindingPlan& Row=Prepared.BindingPlan[Index];
        const FLDCombatTrack* Existing=Record->Tracks.FindByPredicate([&Row](const FLDCombatTrack& Candidate)
        { return Candidate.IssuedCooldownId==Row.IssuedCooldownId; });
        bValid=Row.Source.Kind==ELDCombatSourceKind::Learned && Row.IssuedCooldownId.IsValid()
            && !PlannedIds.Contains(Row.IssuedCooldownId)
            && (Row.bNewTrack ? Existing==nullptr
                : Existing && Existing->Kind==Row.Source.Kind && (Row.bRebind || Existing->DefinitionId==Row.Source.DefinitionId));
        PlannedIds.Add(Row.IssuedCooldownId);
    }
    FLDBasicTiming Timing;
    FLDObservedActivesView PublicActives;
    float WalkSpeed=0;
    if (bValid && Body)
    {
        ELDCombatPrepareError Code=ELDCombatPrepareError::None;
        FString Reason;
        bValid=LDCombatSourcesDetail::ProjectedBasicTiming(Prepared.Projection,*Content,Timing,Code,Reason)
            && LDCombatSourcesDetail::NativeWalkSpeed(Prepared.Projection.Final.MoveSpeedCmPerSec,WalkSpeed)
            && PublicActivesOf(Prepared.Input,*Content,PublicActives)
            && Prepared.NewMaxHPP2==Prepared.Projection.Final.MaxHPP2;
    }
    if (!bValid)
    {
        // Prepare and Apply share one permit scope, so any drift is a contract violation: nothing is installed.
        Mode->FaultAuthority(FString::Printf(TEXT("Combat build install for %s lost its permit, versions, body or bindings."),
            *Prepared.Contender.ToString()));
        return;
    }
    const FLDBuildProjectionInput Previous=Record->Build;
    Record->Build=Prepared.Input;
    LedgerBuildInstalled(Prepared.Contender,Previous);
    Record->Installed.BuildRevision=Prepared.Input.ResultBuildRevision;
    Record->Projection=Prepared.Projection;
    for (const FLDCombatBindingPlan& Row : Prepared.BindingPlan)
    {
        FLDCombatTrack* Track=Row.bNewTrack ? &Record->Tracks.AddDefaulted_GetRef()
            : Record->Tracks.FindByPredicate([&Row](const FLDCombatTrack& Candidate) { return Candidate.IssuedCooldownId==Row.IssuedCooldownId; });
        if (Row.bNewTrack)
        {
            Track->IssuedCooldownId=Row.IssuedCooldownId;
            Track->Kind=Row.Source.Kind;
            Track->DefinitionId=Row.Source.DefinitionId;
        }
        // A crafted slot's new delivery takes over its family's track, ReadyAtMs and all.
        if (Row.bRebind) { Track->DefinitionId=Row.Source.DefinitionId; }
        // A relearned definition keeps the absolute ReadyAt: a source change never washes or extends cooldown debt.
    }
    ++Record->SourceRevision;
    if (Body)
    {
        Body->BasicTiming=Timing;
        Body->Resources.MaxHpP2=Prepared.NewMaxHPP2;
        Body->Resources.HpP2=Prepared.NewHPP2;
        // The sub-P2 remainder stays an unbooked part of the old points; a full pool banks nothing.
        if (Body->Resources.HpP2>=Body->Resources.MaxHpP2) { Body->HpRegenMicroP2=0; }
        ++Body->Resources.Revision;
        if (!Body->PublicFacts.IsSet()) { Body->PublicFacts.Emplace(); }
        Body->PublicFacts->Level=Prepared.Input.Level;
        Body->PublicFacts->Actives=PublicActives;
        Actor->GetCharacterMovement()->MaxWalkSpeed=WalkSpeed;
        // The new build keeps this life's slows, timed bonuses and HP condition on top of it.
        FString Error;
        if (!InstallBodyProjection(*Body,Actor,Prepared.Projection,Mode->GetAuthorityNowMs(),Error))
        {
            Mode->FaultAuthority(FString::Printf(TEXT("Combat build install for %s lost its temporary attributes: %s"),
                *Prepared.Contender.ToString(),*Error));
            return;
        }
    }
    MarkViewChanged(Prepared.Contender);
}

FLDCombatEntryView ALDCombatDirector::QueryAvailability(const FLDCombatCaller& Caller, ELDCombatEntry Entry) const
{
    FLDCombatEntryView Refused;
    Refused.Entry=Entry;
    const ALDGameMode* Mode=Core();
    if (!Mode || !Catalog()) { Refused.Unavailable=ELDCombatReject::AuthorityDataUnavailable; return Refused; }
    if (!Caller.Match.IsValid() || Caller.Match!=Mode->GetMatchContext()) { Refused.Unavailable=ELDCombatReject::StaleMatch; return Refused; }
    if (!Mode->IsGameplayWriteOpen(Caller.Match)) { Refused.Unavailable=ELDCombatReject::MatchClosed; return Refused; }
    if (LDCombatSourcesDetail::LearnedSlot(Entry)==INDEX_NONE && Entry!=ELDCombatEntry::Dash)
    { Refused.Unavailable=ELDCombatReject::InvalidRequest; return Refused; }
    const FLDCombatEntityRecord* Record=Caller.Kind==ELDVictimKind::Contender ? FindRecord(Caller.EntityId) : nullptr;
    if (!Record || Record->Kind!=ELDVictimKind::Contender) { Refused.Unavailable=ELDCombatReject::NotOwner; return Refused; }
    return EntryView(*Record,FindEntityBody(Caller.EntityId),Entry,Mode->GetAuthorityNowMs());
}

bool ALDCombatDirector::OwnerCardStacks(const FLDCombatEntityRecord& Record, const FLDBodyCombatState* Body,
    const FLDAttributeProjection& Projection, int64 NowMs, TArray<FLDCombatCardStackView>& Out) const
{
    Out.Reset();
    FString Error;
    TArray<FLDPassiveEffectRef> Refs;
    const auto Add=[&Out](const FLDPassiveEffectRef& Ref, int64 Count)
    {
        if (Count<=0) { return; }
        FLDCombatCardStackView& Row=Out.AddDefaulted_GetRef();
        Row.Serial=Ref.Serial;
        Row.CardId=Ref.Key;
        Row.Count=int32(FMath::Min<int64>(Count,MAX_int32));
    };
    const auto Steps=[](int64 FromMs, int64 ToMs, int64 IntervalMs) { return IntervalMs>0 && ToMs>FromMs ? (ToMs-FromMs)/IntervalMs : 0; };
    // K17: the match's contender hits of the host, living or dead.
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::SkillGrowth,Refs,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refs)
    {
        const int64* HostLayers=Record.CardGrowth.SkillLayersC.Find(Ref.Serial);
        Add(Ref,HostLayers ? *HostLayers/100 : 0);
    }
    if (!Body) { return true; }
    // K16: whole intervals the host stood ready and idle (ReleaseFactors).
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::IdleReadyAmp,Refs,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refs)
    {
        const FLDCombatTrack* Track=Record.Tracks.FindByPredicate([&Ref](const FLDCombatTrack& Row)
            { return Row.Kind==ELDCombatSourceKind::Learned && Row.DefinitionId==Ref.Active; });
        if (Track && Track->ReadyAtMs<=NowMs)
        { Add(Ref,Steps(FMath::Max3<int64>(Track->ReadyAtMs,0,IdleCountFloorMs(*Body,NowMs)),NowMs,Ref.Effect.IntervalMs)); }
    }
    // K18: the other skills released inside the card's window (ReleaseFactors).
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::RecentCastAmp,Refs,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refs)
    {
        int64 Others=0;
        for (const TPair<FName,int64>& Cast : Body->RecentCasts)
        { Others+=Cast.Key!=Ref.Active && Cast.Value<=NowMs && NowMs-Cast.Value<=Ref.Effect.IntervalMs ? 1 : 0; }
        Add(Ref,Others);
    }
    // Y22: whole intervals without damage, up to the card's max stacks (HitFactors).
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::IdleCharge,Refs,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refs)
    {
        if (Body->IdleSinceMs>0)
        {
            Add(Ref,FMath::Min<int64>(Steps(FMath::Max<int64>(Body->IdleSinceMs,IdleCountFloorMs(*Body,NowMs)),NowMs,
                Ref.Effect.IntervalMs),Ref.Effect.Count));
        }
    }
    // Y23: whole intervals on the own ground state (GroundFactors).
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::GroundGrowth,Refs,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refs)
    {
        if (Body->TurfSinceMs>0) { Add(Ref,Steps(Body->TurfSinceMs,NowMs,Ref.Effect.IntervalMs)); }
    }
    // Y24: the open marks until a pause longer than the card's window clears them (OnTallyHit).
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::Tally,Refs,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refs)
    {
        if (Body->TallyMarks>0 && NowMs-Body->TallyAtMs<=Ref.Effect.DurationMs) { Add(Ref,Body->TallyMarks); }
    }
    return true;
}

bool ALDCombatDirector::BuildOwnerView(const FLDCombatCaller& Caller, FLDCombatOwnerView& Out) const
{
    Out=FLDCombatOwnerView();
    const ALDGameMode* Mode=Core();
    const FLDDemoContentSnapshot* Content=Catalog();
    const FLDCombatEntityRecord* Record=Caller.Kind==ELDVictimKind::Contender ? FindRecord(Caller.EntityId) : nullptr;
    if (!Mode || !Content || !Caller.Match.IsValid() || Caller.Match!=Mode->GetMatchContext()
        || !Record || Record->Kind!=ELDVictimKind::Contender)
    { return false; }
    ALDCharacter* BodyActor=nullptr;
    const FLDBodyCombatState* Body=FindEntityBody(Caller.EntityId,&BodyActor);
    const int64 NowMs=Mode->GetAuthorityNowMs();
    const FLDDemoPolicies& Policies=Content->Get().Policies;
    // A body explains its installed projection; a dead contender explains the persistent build of the next life.
    const FLDAttributeProjection& Projection=Body ? Body->AttributeProjection : Record->Projection;
    Out.Generation=Caller.Match.Generation;
    const auto* LifeRecord=Mode->Lives.Find(Caller.EntityId);
    if (Body) { Out.Life=Body->Victim.Life; }
    else if (LifeRecord) { Out.Life=LifeRecord->Life; }
    if (!Body && LifeRecord && LifeRecord->Phase==ELDLifePhase::Dead) { Out.RespawnDurationMs=LifeRecord->RespawnDurationMs; }
    Out.Revision=Record->ViewRevision;
    Out.AsOfMs=NowMs;
    Out.bHasBody=Body!=nullptr;
    Out.bUnlimitedSkills=Record->bUnlimitedSkills;
    Out.SourceRevision=Record->SourceRevision;
    Out.InstalledBuildRevision=Record->Installed.BuildRevision;
    Out.bPreviewLiving=Body && !Body->bPendingDeath;
    Out.bPreviewFinalField=Mode->IsShowdown();
    Out.PreviewDevBonuses=Record->Build.DevBonuses;
    Out.CardGrowth=Record->Build.CardGrowth;
    if (!OwnerCardStacks(*Record,Body && !Body->bPendingDeath ? Body : nullptr,Projection,NowMs,Out.CardStacks)) { return false; }
    if (Out.bPreviewLiving)
    {
        if (Body->FocusHits>0 && NowMs<=Body->FocusUntilMs) { Out.PreviewFocusHits=Body->FocusHits; }
        for (const FLDCombatTimedBonus& Bonus : Body->TimedBonuses)
        {
            if (Bonus.ExpiresAtMs<=NowMs) { continue; }
            FLDCombatPreviewBonus& Row=Out.PreviewBonuses.AddDefaulted_GetRef();
            Row.Stats=Bonus.Stats;
            Row.ExpiresAtMs=Bonus.ExpiresAtMs;
            Row.SourceDefinition=Bonus.SourceDefinition;
        }
        const auto CopySlows=[NowMs](const TArray<FLDCombatSlow>& Source, TArray<FLDCombatPreviewSlow>& Destination)
        {
            for (const FLDCombatSlow& Slow : Source)
            {
                if (Slow.ExpiresAtMs<=NowMs) { continue; }
                FLDCombatPreviewSlow& Row=Destination.AddDefaulted_GetRef();
                Row.RatioBp=Slow.RatioBp;
                Row.ExpiresAtMs=Slow.ExpiresAtMs;
            }
        };
        CopySlows(Body->Slows,Out.PreviewMoveSlows);
        CopySlows(Body->AttackSlows,Out.PreviewAttackSlows);
    }
    Out.NextAttackAtMs=Record->NextAttackAtMs;
    Out.LeashHeldCount=Record->LeashHeldCount;
    Out.KnockedCount=Record->KnockedCount;
    Out.KnockedOffCount=Record->KnockedOffCount;
    Out.ZoneChannelHoldCount=Record->ZoneChannelHoldCount;
    Out.HeavyCarryCount=Record->HeavyCarryCount;
    Out.BoostCount=Record->BoostCount;
    Out.BuildSafeAtMs=LDCombatSourceRules::BuildSafeAtMs(Record->LastBuildUnsafeAtMs,Content->Get().Parameters.BuildSafeWindowMs);
    // The chain history belongs to the contender: an eliminated one without a body still receives its last chain ends.
    ReadOwnerChains(Caller.EntityId,Out.Chains);
    if (const FLDDemoEmpowerParameters* Empower=EmpowerTerms())
    {
        Out.bEmpowerEnabled=true;
        Out.EmpowerHost=EmpowerHostOf(*Record);
        Out.EmpowerProcessor=uint8(EmpowerProcessorOf(*Record,Out.EmpowerHost));
        Out.bEmpowerHostChosen=Record->EmpowerHost!=ELDCombatEntry::None;
        Out.EmpowerHostSequence=Record->EmpowerHostSequence;
        Out.EmpowerThresholdP2=Record->bUnlimitedSkills ? 0 : Empower->ThresholdP2;
        Out.EmpowerCostP2=Record->bUnlimitedSkills ? 0 : Empower->CostP2;
        if (Body)
        {
            Out.Empowerments=Body->Empowerments;
            Out.LastEmpowerAtMs=Body->LastEmpowerAtMs;
        }
    }
    if (DuelRules().bParry || DuelRules().bWhiff)
    {
        Out.bDuelParry=DuelRules().bParry;
        if (Body)
        {
            Out.DuelParryReadyAtMs=Body->DuelParryReadyAtMs;
            Out.DuelParryUntilMs=Body->bDuelParryOpen ? Body->DuelParryUntilMs : 0;
            Out.DuelActLockUntilMs=DuelOpenUntil(*Body,NowMs);
        }
    }
    if (Body)
    {
        Out.HPP2=Body->Resources.HpP2;
        Out.MaxHPP2=Body->Resources.MaxHpP2;
        Out.MomentumP2=Body->Resources.MomentumP2;
        Out.ShieldP2=Body->Resources.ShieldP2;
        if (Body->ReclaimP2>0 && NowMs<Body->ReclaimUntilMs) { Out.ReclaimP2=Body->ReclaimP2; Out.ReclaimUntilMs=Body->ReclaimUntilMs; }
        ReadOwnerMilestones(*Body,NowMs,Out);
        Out.ComboStep=Body->ComboStep;
        Out.ComboStartMs=Body->ComboStartMs;
        if (!Body->bPendingDeath)
        {
            const int64 RootedUntilMs=LDTactical::ActiveRootUntilMs(Body->Roots,NowMs);
            if (RootedUntilMs>0)
            {
                FLDCombatStatusView& RootStatus=Out.Statuses.AddDefaulted_GetRef();
                RootStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Root);
                RootStatus.ExpiresAtMs=RootedUntilMs;
                RootStatus.ControlBlocks=LDCombatSourcesDetail::RootControlBlocks(Policies);
            }
            if (const int64 DisarmedUntilMs=LDTactical::ActiveRootUntilMs(Body->Disarms,NowMs); DisarmedUntilMs>0)
            {
                FLDCombatStatusView& DisarmStatus=Out.Statuses.AddDefaulted_GetRef();
                DisarmStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Disarm);
                DisarmStatus.ExpiresAtMs=DisarmedUntilMs;
                DisarmStatus.ControlBlocks=LDCombatControl::DisarmBlockBits();
            }
            if (const int64 StunnedUntilMs=LDTactical::ActiveRootUntilMs(Body->Stuns,NowMs); StunnedUntilMs>0)
            {
                FLDCombatStatusView& StunStatus=Out.Statuses.AddDefaulted_GetRef();
                StunStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Stun);
                StunStatus.ExpiresAtMs=StunnedUntilMs;
                StunStatus.ControlBlocks=LDCombatControl::StunBlockBits();
            }
            // #147: a silence locks the Q/W bar (the dash stays).
            if (const int64 SilencedUntilMs=LDTactical::ActiveRootUntilMs(Body->Silences,NowMs); SilencedUntilMs>0)
            {
                FLDCombatStatusView& SilenceStatus=Out.Statuses.AddDefaulted_GetRef();
                SilenceStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Silence);
                SilenceStatus.ExpiresAtMs=SilencedUntilMs;
                SilenceStatus.ControlBlocks=LDCombatControl::SilenceBlockBits();
            }
            // The pending empowered-basic packages (empower_basic: S11, S17, B12) are the owner's one Empowered status, until
            // the latest of them lapses.
            int64 EmpoweredUntilMs=0;
            for (const FLDCombatEmpower& Package : Body->Empowers)
            {
                if (Package.ExpiresAtMs>NowMs) { EmpoweredUntilMs=FMath::Max(EmpoweredUntilMs,Package.ExpiresAtMs); }
            }
            if (EmpoweredUntilMs>0)
            {
                FLDCombatStatusView& EmpowerStatus=Out.Statuses.AddDefaulted_GetRef();
                EmpowerStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Empowered);
                EmpowerStatus.ExpiresAtMs=EmpoweredUntilMs;
            }
            if (Body->Shield.IsSet() && Body->Shield->ExpiresAtMs>NowMs && Body->Resources.ShieldP2>0)
            {
                FLDCombatStatusView& ShieldStatus=Out.Statuses.AddDefaulted_GetRef();
                ShieldStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Shield);
                // A lasting shield (存粮, 千层) has no countdown: it ends only when it breaks.
                ShieldStatus.ExpiresAtMs=Body->Shield->ExpiresAtMs==MAX_int64 ? 0 : Body->Shield->ExpiresAtMs;
                ShieldStatus.AmountP2=Body->Resources.ShieldP2;
            }
            // Own temporary terms: the same public slow/boost/mark cues.
            TArray<FLDObservedStatus> Temporary;
            if (const int64 SlowUntil=LDTactical::StrongestSlowUntilMs(Body->Slows,NowMs); SlowUntil>0)
            { Temporary.Add({uint8(ELDDemoStatusId::Slow),1,SlowUntil}); }
            int64 BoostUntil=0;
            for (const auto& Bonus : Body->TimedBonuses) { if (Bonus.ExpiresAtMs>NowMs) { BoostUntil=FMath::Max(BoostUntil,Bonus.ExpiresAtMs); } }
            if (BoostUntil>0) { Temporary.Add({uint8(ELDDemoStatusId::StatBoost),1,BoostUntil}); }
            // #147: breach x stacks and burn x stacks (the silence is shown above with its blocks).
            {
                TArray<FLDObservedStatus> Keywords;
                AppendKeywordStatuses(*Body,NowMs,Keywords);
                for (const FLDObservedStatus& Status : Keywords)
                {
                    if (Status.StatusId!=uint8(ELDDemoStatusId::Silence)) { Temporary.Add(Status); }
                }
            }
            AppendMechanicsStatuses(*Body,NowMs,Temporary);
            for (const FLDObservedStatus& Status : Temporary)
            {
                FLDCombatStatusView& View=Out.Statuses.AddDefaulted_GetRef();
                View.StatusId=Status.StatusId;
                View.ExpiresAtMs=Status.ExpiresAtServerMs;
                View.Stacks=Status.Stacks;
            }
            // The taunt is public (AppendObservedStatuses); its control blocks and who taunts (SourceSeat) stay in this view.
            if (LDControl::IsTaunted(Body->Taunt,NowMs))
            {
                FLDCombatStatusView& TauntStatus=Out.Statuses.AddDefaulted_GetRef();
                TauntStatus.StatusId=static_cast<uint8>(ELDDemoStatusId::Taunt);
                TauntStatus.ExpiresAtMs=Body->Taunt->ExpiresAtMs;
                TauntStatus.ControlBlocks=uint8(ELDCombatControlBlock::Move)|uint8(ELDCombatControlBlock::Cast);
            }
            // ST-03 owner-only windows: guards, stances and marks the owner otherwise could not see.
            const auto AddWindow=[&Out](ELDDemoStatusId Id, int64 UntilMs, int32 Stacks)
            {
                FLDCombatStatusView& Window=Out.Statuses.AddDefaulted_GetRef();
                Window.StatusId=uint8(Id);
                Window.ExpiresAtMs=UntilMs;
                Window.Stacks=uint8(FMath::Clamp(Stacks,1,255));
            };
            if (NowMs>=Body->GuardFromMs && NowMs<Body->GuardUntilMs && Body->GuardLeft!=0)
            { AddWindow(ELDDemoStatusId::ControlGuarded,Body->GuardUntilMs,Body->GuardLeft); }
            if (Body->ResistUntilMs>NowMs) { AddWindow(ELDDemoStatusId::PushResist,Body->ResistUntilMs,1); }
            if (Body->FlopUntilMs>NowMs) { AddWindow(ELDDemoStatusId::FlopReady,Body->FlopUntilMs,1); }
            if (Body->UnlockableUntilMs>NowMs) { AddWindow(ELDDemoStatusId::LockFree,Body->UnlockableUntilMs,1); }
            // The same test the hit applies (LDCombatEffects): the mark holds only while the push it rides still moves the body.
            const auto* Flying=BodyActor ? Cast<ULDCharacterMovementComponent>(BodyActor->GetCharacterMovement()) : nullptr;
            const bool bJuggled=Body->JuggleHolder.IsValid() && Body->JuggleUntilMs>NowMs && Body->JuggleSerial==Body->KnockbackSerial
                && Flying && Flying->IsDashing();
            if (bJuggled) { AddWindow(ELDDemoStatusId::Juggled,Body->JuggleUntilMs,1); }
            if (Body->ShatterBp>0 && Body->ShatterUntilMs>NowMs) { AddWindow(ELDDemoStatusId::Shattered,Body->ShatterUntilMs,1); }
            // Who put each harmful row on the owner, by roster seat (self-buffs, the shared breach and shatter keep none).
            const int64 StrongestSlow=LDTactical::StrongestSlowBp(Body->Slows,NowMs);
            for (FLDCombatStatusView& Row : Out.Statuses)
            {
                using namespace LDCombatSourcesDetail;
                FGuid Applier;
                switch (ELDDemoStatusId(Row.StatusId))
                {
                case ELDDemoStatusId::Root: Applier=SourceAt(Body->Roots,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::Disarm: Applier=SourceAt(Body->Disarms,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::Stun: Applier=SourceAt(Body->Stuns,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::Silence: Applier=SourceAt(Body->Silences,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::Knockback: Applier=SourceAt(Body->Knockbacks,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::AttackSlowed: Applier=SourceAt(Body->AttackSlows,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::Burn: Applier=SourceAt(Body->Burn.Layers,Row.ExpiresAtMs); break;
                case ELDDemoStatusId::Slow:
                    for (int32 Index=Body->Slows.Num()-1; Index>=0; --Index)
                    {
                        const FLDCombatSlow& Slow=Body->Slows[Index];
                        if (Slow.ExpiresAtMs==Row.ExpiresAtMs && Slow.RatioBp==StrongestSlow) { Applier=Slow.SourceEntity; break; }
                    }
                    break;
                case ELDDemoStatusId::Shield: Applier=Body->Shield.IsSet() ? Body->Shield->SourceEntity : FGuid(); break;
                case ELDDemoStatusId::Taunt: Applier=Body->Taunt.IsSet() ? Body->Taunt->SourceEntity : FGuid(); break;
                case ELDDemoStatusId::Wet:
                case ELDDemoStatusId::Electrified:
                case ELDDemoStatusId::Chilled:
                case ELDDemoStatusId::Rotten: Applier=Body->ElementMark.Applier.SourceEntity; break;
                case ELDDemoStatusId::Juggled: Applier=Body->JuggleHolder; break;
                // 连体婴: the row names the other end of the rope.
                case ELDDemoStatusId::Tethered: DailyTetherOf(*Body,&Applier); break;
                default: break;
                }
                Row.SourceContender=RosterSourceOf(Mode->GetRosterOrder(),Applier,Caller.EntityId);
            }
            if (Body->Action.IsSet())
            {
                Out.ActionEntry=Body->Action->Entry;
                Out.ActionPhase=ELDCombatPhase::Accepted;
                Out.ActionToken=Body->Action->Token;
                Out.ActionReleaseAtMs=Body->Action->ReleaseAtMs;
            }
            // 连珠炮 (Review1-A): the open barrage the owner client keeps aiming (ServerBarrageAim) until its last shot.
            if (Body->BarrageAim.BarrageId.IsValid() && Body->BarrageAim.DirectSequence>0 && Body->BarrageAim.UntilMs>=NowMs)
            {
                Out.BarrageSequence=Body->BarrageAim.DirectSequence;
                Out.BarrageUntilMs=Body->BarrageAim.UntilMs;
            }
            Out.Cues=CueFactsOf(*Body);
            if (const TArray<FLDCardTriggerCue>* Triggers=CardTriggerCues.Find(Body->Victim.EntityId)) { Out.Cues.CardTriggers=*Triggers; }
            if (Out.Cues.LastHitId.IsValid())
            {
                Out.Cues.LastHitId=LDObservation::ScopedHitId(Body->Identity,Out.Cues.LastHitId);
                if (!Out.Cues.LastHitId.IsValid())
                {
                    UE_LOG(LogLDCombat,Error,TEXT("LD_OWNER_HIT_ID scope=failed"));
                    return false;
                }
            }
            Out.bRooted=NowMs<Body->DuelStaggerUntilMs
                || LDCombatControl::Blocks(Body->Roots,Body->Disarms,Body->Stuns,NowMs,Policies,ELDCombatControlAction::Move)
                || Body->Knockbacks.ContainsByPredicate([NowMs](const FLDCombatRoot& Row) { return Row.ExpiresAtMs>NowMs; });
            const auto& Parameters=Content->Get().Parameters;
            const LDTactical::FOutOfCombatRecovery Recovery{Parameters.OutOfCombatRegenDelayMs,Parameters.OutOfCombatMaxHPRegenBp};
            const auto Regen=LDTactical::RegenRates(Projection,&Recovery,Out.MaxHPP2,Body->LastCombatAtMs,NowMs);
            Out.HPRegenPerSec=Regen.HP;
            // The D21 contender recovery (this view is a contender's) is running.
            Out.bOutOfCombatRegenActive=LDTactical::OutOfCombatAt(Body->LastCombatAtMs,Recovery.DelayMs,NowMs);
        }
    }
    else
    {
        Out.MaxHPP2=Projection.Final.MaxHPP2;
    }
    Out.MaxMomentumP2=Content->Get().Parameters.Momentum.MaxP2;
    for (const ELDCombatEntry Slot : LDCombatSourcesDetail::OwnerEntries) { Out.Entries.Add(EntryView(*Record,Body,Slot,NowMs)); }
    double MoveSpeed=LDCombatSourcesDetail::RationalValue(Projection.Final.MoveSpeedCmPerSec);
    // The owning client predicts with the same effective speed the authority moves its body at.
    if (Body && !Body->bPendingDeath && !EffectiveMoveSpeed(*Body,MoveSpeed))
    { MoveSpeed=LDCombatSourcesDetail::RationalValue(Projection.Final.MoveSpeedCmPerSec); }
    Out.MoveSpeedCmPerSec=float(MoveSpeed);
    Out.MoveAccelScale=Body && !Body->bPendingDeath ? MoveAccelScaleOf(*Body) : 1.f;
    Out.MoveBrakeScale=Body && !Body->bPendingDeath ? MoveBrakeScaleOf(*Body) : 1.f;
    Out.MoveFrictionScale=Body && !Body->bPendingDeath ? MoveFrictionScaleOf(*Body) : 1.f;
    Out.GrowPct=Body && !Body->bPendingDeath ? Body->DailyGrowPct : 0;
    Out.AttackRangeCm=float(LDCombatSourcesDetail::RationalValue(Projection.Final.AttackRangeCm));
    for (const FLDAttributeContributions& Row : Projection.Contributions)
    {
        FLDCombatAttributeRowView& RowView=Out.Attributes.AddDefaulted_GetRef();
        RowView.Attribute=static_cast<uint8>(Row.Attribute);
        RowView.Base=Row.Base;
        RowView.Level=Row.LevelGrowth.Flat;
        RowView.Choices=Row.PermanentChoices.Flat;
        RowView.Cards=Row.Cards.Flat;
        RowView.Dev=Row.Dev.Flat;
        RowView.DevPercent=Row.Dev.AdditiveRatio;
        RowView.Temporary=Row.Temporary.Flat;
        RowView.TemporaryPercent=Row.Temporary.AdditiveRatio;
        RowView.Final=Row.Final;
        RowView.bClamped=Row.bClamped;
        FLDDemoRational BuildPercent;
        if (!LDCombatSourcesDetail::AddRatios(Row.LevelGrowth.AdditiveRatio,Row.PermanentChoices.AdditiveRatio,BuildPercent)
            || !LDCombatSourcesDetail::AddRatios(BuildPercent,Row.Cards.AdditiveRatio,RowView.PercentBonus))
        {
            UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_OWNER_VIEW_RATIO contender=%s attribute=%u"),
                *Caller.EntityId.ToString(),uint32(Row.Attribute));
            Out=FLDCombatOwnerView();
            return false;
        }
    }
    return true;
}

FLDCampResetPrepareResult ALDCombatDirector::PrepareCampReset(const FLDCampResetInput& Input, const FLDGameplayWritePermit& Permit) const
{
    using EPrepare=ELDCombatPrepareError;
    const ALDGameMode* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None)
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::NotAuthority,
            TEXT("NotAuthority: a camp reset needs the current RespawnsAndWorld permit."));
    }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return LDCombatSourcesDetail::CampResetFailure(EPrepare::Catalog,TEXT("Catalog: the approved Demo content is not loaded.")); }
    if (!Input.Body.IsValid() || Input.Body.Victim.Kind!=ELDVictimKind::CampMember || Input.ReturnEpoch==0)
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::InvalidInput,
            TEXT("InvalidInput: a camp reset names one camp member life and a nonzero return epoch."));
    }
    ALDCharacter* Actor=nullptr;
    const FLDBodyCombatState* Body=FindBody(Input.Body,&Actor);
    if (!Body || !Actor)
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::UnknownContender,
            TEXT("UnknownContender: the camp member life is not a registered Combat body."));
    }
    // The same key was already installed: replay without a second apply.
    if (Input.ReturnEpoch<=Body->ResetThroughEpoch)
    {
        FLDCampResetPrepareResult Replayed;
        Replayed.bAlreadyApplied=true;
        return Replayed;
    }
    if (Body->bPendingDeath || Body->Resources.HpP2<=0)
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::InvalidInput,
            TEXT("InvalidInput: a lethal camp member keeps its death instead of a reset."));
    }
    if (Body->Resources.Revision!=Input.ExpectedResourceRevision || Body->StateRevision!=Input.ExpectedStateRevision)
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::StaleBuild,
            TEXT("StaleBuild: the camp member's resources or statuses changed after the reset was read."));
    }
    const double ArrivalCm=LDCombatSourcesDetail::RationalValue(Content->Get().Parameters.CampResetArrivalRadiusCm);
    if (!(ArrivalCm>0) || (!Input.bInPlace && FVector::DistSquared2D(FootOf(*Actor),Input.HomeFootCm)>ArrivalCm*ArrivalCm))
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::InvalidInput,
            TEXT("InvalidInput: the camp member foot is outside CAMP.ResetArrivalRadiusCm of its home."));
    }
    const FLDDemoMonsterDefinition* BaseMonster=nullptr;
    FLDDemoMonsterDefinition Grown;
    const FLDDemoMonsterDefinition* Monster=&Grown;
    FString LookupError;
    if (Body->MonsterId.IsNone() || !Content->FindMonsterByName(Body->MonsterId,BaseMonster,LookupError) || !BaseMonster
        || !LDCampGrowth::ScaleBody(Content->Get().Parameters,*BaseMonster,Body->CampStage,Grown,LookupError)
        || !LDCampGrowth::ApplySpawnTerms(Content->Get().Parameters,Body->CampAffix,Body->bPeddler,Grown,LookupError)
        || Monster->HPP2<=0)
    {
        return LDCombatSourcesDetail::CampResetFailure(EPrepare::Catalog,
            FString::Printf(TEXT("Catalog: monster %s has no executable maxima. %s"),*Body->MonsterId.ToString(),*LookupError));
    }
    // Every temporary state is cleared, so the post-reset maxima are the monster's maxima at this life's growth stage
    // (#97): a return reset never moves a grown life back to the base values.
    FLDPreparedCampReset Prepared;
    Prepared.Input=Input;
    Prepared.Match=Mode->GetMatchContext();
    Prepared.MaxHPP2=Monster->HPP2;
    FLDCampResetPrepareResult Result;
    Result.Value.Emplace(MoveTemp(Prepared));
    return Result;
}

void ALDCombatDirector::ApplyCampReset(FLDPreparedCampReset&& Prepared, const FLDGameplayWritePermit& Permit)
{
    ALDGameMode* Mode=Core();
    if (!Mode)
    {
        UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_CAMP_RESET_NO_CORE member=%s"),*Prepared.Input.Body.Victim.EntityId.ToString());
        return;
    }
    FLDBodyCombatState* Body=FindBody(Prepared.Input.Body);
    if (Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || Prepared.Match!=Mode->GetMatchContext() || !Body || Body->bPendingDeath || Body->Resources.HpP2<=0
        || Body->Victim.Kind!=ELDVictimKind::CampMember
        || Body->Resources.Revision!=Prepared.Input.ExpectedResourceRevision
        || Body->StateRevision!=Prepared.Input.ExpectedStateRevision
        || Prepared.Input.ReturnEpoch<=Body->ResetThroughEpoch || Prepared.MaxHPP2<=0)
    {
        Mode->FaultAuthority(FString::Printf(TEXT("Combat camp reset of %s lost its permit, life or revisions."),
            *Prepared.Input.Body.Victim.EntityId.ToString()));
        return;
    }
    LDTactical::DispelRoots(Body->Roots);
    Body->Slows.Reset();
    Body->AttackSlows.Reset();
    Body->TimedBonuses.Reset();
    // Spec §11.2 layoff affix: the surviving member keeps its fallen-mate stacks for its whole life.
    ApplyLayoffBonus(*Body);
    Body->Disarms.Reset();
    Body->Stuns.Reset();
    Body->Empowers.Reset();
    Body->Shield.Reset();
    Body->WaveAfterExemptChainId.Invalidate();
    // #147 keyword records end with the reset too (the camp's burn clears on its return).
    Body->Silences.Reset();
    Body->SharedBreach=FLDCombatSharedBreach();
    Body->Burn=FLDCombatBurn();
    // The #112 knockback window ends with the reset too.
    Body->Knockbacks.Reset();
    AbandonAction(*Body,ELDCombatReject::Cancelled);
    Body->Resources.ShieldP2=0;
    // 游斗: a member that leashed away from a holder keeps its HP and regains at most RegainBp of its maximum.
    const int64 HpBeforeP2=Body->Resources.HpP2;
    Body->Resources.MaxHpP2=Prepared.MaxHPP2;
    Body->Resources.HpP2=LDMilestones::LeashReturnHpP2(HpBeforeP2,Prepared.MaxHPP2,Prepared.Input.RegainBp);
    const int64 ResetNowMs=Mode->GetAuthorityNowMs();
    Body->HpRegenMicroP2=0;
    Body->LastCombatAtMs=ResetNowMs;
    Body->MomentumEngagedAtMs.Reset();
    Body->FightStartedAtMs=0;
    Body->IdleSinceMs=ResetNowMs;
    Body->bLastStandUsed=false;
    Body->LastStandUntilMs=0;
    Body->FocusHits=0;
    Body->FocusTarget=FLDCombatBodyRef();
    Body->FocusUntilMs=0;
    Body->EagleLingerUntilMs=0;
    Body->MonsterNextAttackAtMs=0;
    Body->MonsterAttackCount=0;Body->bMonsterEnraged=false;Body->MonsterGuardUntilMs=0;Body->MonsterRecoverUntilMs=0;
    Body->ResetThroughEpoch=Prepared.Input.ReturnEpoch;
    FString Error;
    if ((Body->ChaseStacks>0 && !EndChase(*Body,ResetNowMs,Error))
        || !RefreshTemporary(*Body,ActorOf(*Body),ResetNowMs,Error))
    {
        Mode->FaultAuthority(FString::Printf(TEXT("Combat camp reset of %s could not restore its attributes: %s"),
            *Prepared.Input.Body.Victim.EntityId.ToString(),*Error));
        return;
    }
    ++Body->Resources.Revision;
    ++Body->StateRevision;
    MarkViewChanged(Prepared.Input.Body.Victim.EntityId);
}
