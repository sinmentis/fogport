#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "Combat/LDCombatTypes.h"
#include "UI/LDUIPaint.h"

class UTexture2D;
struct FLDDemoContentParameters;
struct FLDDemoEffectDefinition;
struct FLDObservedCastView;
enum class ELDDemoElement : uint8;

// The combat HUD's second set of answers (ui-next-20): the own control's big mark, the incoming heavy cast at the screen's
// edge, the kill streak, the field's one goal, the delivery's jump and a windup cancelled by the dash. The rules are pure and
// tested apart from their painters; nothing here is predicted or fed back, and nothing reads more than the owner's own views.
namespace LDHudNext
{
    // ---- Own kills in a row ----
    // A kill within WindowSeconds of the last one of the same match and life counts up; display only, no reward follows it.
    struct LOCKDOWN_API FKillStreak
    {
        static constexpr double WindowSeconds=12.;
        int32 Count=0;
        // The streak this kill makes (1 for the first).
        int32 Kill(uint32 InMatch,uint32 InLife,double Now);
    private:
        uint32 Match=0,Life=0;
        double LastAt=-1.;
    };
    // The kill cue's pitch: three semitones up per kill in a row, at most an octave.
    LOCKDOWN_API float StreakPitch(int32 Count);
    // What a final-field kill pays, each part empty when the content gives none ("35%", "+100", "+2"): below the top level
    // the kill pays its XP share (XP "+"), at the top level SHOWDOWN.KillPoints attribute points instead (LDGrowthDirector).
    struct FKillPay
    {
        FString Heal;
        FString Momentum;
        FString Points;
        FString XP;
        bool IsEmpty() const {return Heal.IsEmpty()&&Momentum.IsEmpty()&&Points.IsEmpty()&&XP.IsEmpty();}
    };
    LOCKDOWN_API FKillPay FinalKillPay(const FLDDemoContentParameters& Parameters,bool bMaxLevel);

    // ---- The own hard control ----
    struct FControl
    {
        uint8 StatusId=0;
        int64 ExpiresAtMs=0;
        bool IsSet() const {return StatusId!=0;}
    };
    // The one control worth the mark: the hardest kind held now (stun, taunt, knockback, silence or root, disarm), the longest
    // of equals; unset without a timed hard control.
    LOCKDOWN_API FControl StrongestControl(TConstArrayView<FLDCombatStatusView> Statuses,int64 NowMs);
    // Follows it: when it landed, the whole time its ring runs over, and when it ended (the shatter).
    struct LOCKDOWN_API FControlWatch
    {
        FControl Now;
        int64 SpanMs=0;
        // The longest span since the body was last free, kept through the shatter.
        int64 LongestMs=0;
        double LandedAt=-1.;
        uint8 EndedId=0;
        double EndedAt=-1.;
        void Observe(uint32 InMatch,uint32 InLife,const FControl& Next,int64 NowMs,double Seconds);
        // The share of its time still to run.
        float Left(int64 NowMs) const;
    private:
        uint32 Match=0,Life=0;
    };
    inline constexpr double ControlShatterSeconds=LDMotionTokens::Burst;
    // The mark's reach round its centre: up to the disc's rim, down to the foot of its words.
    inline constexpr float ControlUp=74.f,ControlDown=122.f;
    // Where it stands: the lower centre (the screen's 66%), raised so that its words end above Floor (the top of the notices
    // over the action bar).
    // 淫人王: where the mark stands instead, from the bottom middle, and the shortest control that shows one.
    inline constexpr float DuelControlLeft=565.f,DuelControlUp=150.f;
    inline constexpr int64 DuelControlMinMs=400;
    LOCKDOWN_API FVector2D ControlCentre(const FVector2D& Size,float Floor);
    LOCKDOWN_API void PaintControl(const LDUIPaint::FContext& P,int32 Layer,FVector2D Centre,UTexture2D* Picture,const FString& Glyph,
        const FString& Name,float Left,double LeftSeconds,double Age,float TextScale);
    LOCKDOWN_API void PaintControlShatter(const LDUIPaint::FContext& P,int32 Layer,FVector2D Centre,UTexture2D* Picture,double Age);

    // ---- What comes from beyond the screen ----
    enum class EEdge : uint8 { None, Left, Right, Top, Bottom };
    // The edge a point beyond the screen lies past, along To (its direction from the screen's middle); None for no direction.
    LOCKDOWN_API EEdge EdgeOf(const FVector2D& To,const FVector2D& Size);
    // A red wedge at that edge: the glow along it, the caster (a seat's avatar, else its name's first character) and the
    // cast's progress under it; Tip and Dir point out to the caster (LDHUD::EdgeMarkPlace).
    struct FIncoming
    {
        EEdge Edge=EEdge::None;
        FVector2D Tip=FVector2D::ZeroVector;
        FVector2D Dir=FVector2D::ZeroVector;
        FVector2D Centre=FVector2D::ZeroVector;
        int32 Seat=INDEX_NONE;
        FString Glyph;
        float Progress=0.f;
    };
    inline const FVector2D IncomingChip(74.,80.);
    LOCKDOWN_API void PaintIncoming(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,const FIncoming& Cast,double Now,double Age);
    inline constexpr double EdgeHitSeconds=LDMotionTokens::Glide;
    LOCKDOWN_API void PaintEdgeHit(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,EEdge Edge,double Age);

    // ---- The field's one goal ----
    struct FFieldSite
    {
        FName Key;
        FVector AtCm=FVector::ZeroVector;
        float RadiusCm=0.f;
        FString Name;
        FString Glyph;
    };
    // The nearest site to the own feet. The one shown before (Current) stays until another is clearly nearer (SwitchShare of
    // its way), so a step back and forth never flips the line. INDEX_NONE without a site.
    inline constexpr double SwitchShare=.85;
    LOCKDOWN_API int32 PickFieldSite(TConstArrayView<FFieldSite> Sites,const FVector& FeetCm,FName Current);

    // ---- The delivery's jump ----
    // TURF.DeliverKillAdvanceSec: the own read gaining its advance at once. Fed the shown read (0..1; negative: none).
    struct LOCKDOWN_API FDeliveryJump
    {
        double At=-1.;
        float From=0.f,To=0.f;
        // True in the sample the read jumped. Only a step of most of the advance beyond the time that passed counts.
        bool Observe(float Progress,int64 TotalMs,int64 AdvanceMs,int64 NowMs,double Seconds);
    private:
        float Last=-1.f;
        int64 LastMs=0;
    };
    inline constexpr double JumpGlowSeconds=LDMotionTokens::Hold,JumpWordsSeconds=1.3;

    // ---- A windup cancelled by the dash ----
    // Reads it off two consecutive own combat views: the own Q/W/E windup is gone before its release and the dash was spent.
    struct LOCKDOWN_API FDashCancelWatch
    {
        double At=-1.;
        ELDCombatEntry Entry=ELDCombatEntry::None;
        // The cancelled skill's recast as the authority runs it: its end and its whole length (0: none runs).
        int64 ReadyAtMs=0;
        int64 RecastMs=0;
        // The cancelled windup's share when it broke off.
        float Share=0.f;
        // True in the view that shows it.
        bool Observe(const FLDCombatOwnerView& View,double Seconds);
        // The running own skill windup's share at NowMs; negative without one or for one too short to read (a 127 ms self Q
        // still shows).
        static constexpr int64 MinShownMs=110;
        float Windup(int64 NowMs) const;
    private:
        struct FSeen
        {
            uint32 Generation=0,Life=0;
            uint64 Revision=0,Token=0;
            ELDCombatEntry Winding=ELDCombatEntry::None;
            int64 StartedMs=0,ReleaseMs=0,SkillReadyMs=0,DashReadyMs=0;
            bool bKnown=false;
        } Last;
    };
    inline constexpr double CancelWordSeconds=1.,CancelFlashSeconds=.32,CastSnapSeconds=.42,CastReleaseSeconds=.24;
    // A head cast bar broken in two along a slanted seam: its halves redden, fall apart and turn as they fade, sparks
    // leaving the seam.
    LOCKDOWN_API void PaintCastSnap(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Bar,double Age);
    // A head cast bar in its windup (Share 0..1), hand-built like the broadcast plates (VFX.md §1): a chamfered two-tone
    // metal frame with lit corner clips, engraved quarter notches, a fill graded from a dark to a lit Ink, a slanted sheen
    // sweeping it, a glass top edge and a breathing blade front. bHeavy (a Commit windup) breathes faster and brighter.
    // Everything stays within 2px of Bar.
    LOCKDOWN_API void PaintCastBar(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Bar,float Share,const FLinearColor& Ink,double Now,bool bHeavy);
    // The full bar's release: a white flash fading out of the frame over CastReleaseSeconds.
    LOCKDOWN_API void PaintCastRelease(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Bar,double Age,const FLinearColor& Ink);
    // A cast's bar ink from its public composition: its main element's broadcast tint softened toward the cast read.
    LOCKDOWN_API FLinearColor CastBarInk(const FLDObservedCastView& Cast);
    // The own skill's one colour (PO 2026-12-19 "基础技能需要consistency"): every stage of the local player's own skill takes it,
    // the held aim (rings, arcs, walls), a tap or self imprint, the windup's ground warning, the own flight's landing, the own
    // cast bar and the hands' and feet's Cobalt effects. Element 0..5 (ELDDemoElement / ELDDemoSkillElement: none, fire, water,
    // electric, chill, rot): its element's aim ink, else the plain aim cyan; never the faction green. Opaque (callers fade it).
    LOCKDOWN_API FLinearColor OwnSkillInk(uint8 Element);
    // The same from a public elements byte (LDObservation::MainElementOf packing: a cast's or a flight's Elements).
    LOCKDOWN_API FLinearColor OwnSkillInkOfPacked(uint8 Packed);

    // ---- The heart ----
    // Which beat of LDFx::Heartbeat runs at Now: a new number is the moment the double thump sounds.
    LOCKDOWN_API int64 HeartBeat(double Now,double Period=1.15);

    // ---- S5: the pointer's hit confirmation and its two state arcs ----
    // The own hit receipt (LDCombatCues: LastDealtFlags) as four 45-degree marks round the pointer: a plain hit warm white,
    // a broken shield a cyan frame leaving outwards, a critical two gold layers, a kill crimson shards. Every receipt marks (flags 0 is a plain hit).
    enum class EHitmark : uint8 { None, Hit, Shield, Critical, Kill };
    struct FHitmark
    {
        EHitmark Kind=EHitmark::None;
        FLinearColor Ink=FLinearColor::White;
        double Seconds=0.;
        int32 Layers=1;
        bool IsSet() const {return Kind!=EHitmark::None&&Seconds>0.;}
    };
    LOCKDOWN_API FHitmark HitmarkOf(uint8 DealtFlags);
    // Its opacity at Age: full at once, faded out at Seconds; 0 outside.
    LOCKDOWN_API float HitmarkAlpha(const FHitmark& Mark,double Age);
    LOCKDOWN_API void PaintHitmark(const LDUIPaint::FContext& P,int32 Layer,FVector2D Pointer,const FHitmark& Mark,double Age);
    // The fine arcs PointerArcRadius round the pointer: on the left the dash's charges (ready ones lit, the next one
    // filling), on the right the share left of a blink_back window.
    inline constexpr float PointerArcRadius=22.f;
    struct FPointerArcs
    {
        int32 DashCharges=0;
        int32 DashReady=0;
        float DashRefill=0.f;
        float BlinkLeft=0.f;
        // HUD motion 11: the dash charge that just came back (its piece, counted like DashReady) flashes white to cyan from
        // FlashAt (world real seconds).
        int32 FlashPiece=INDEX_NONE;
        double FlashAt=-1.;
        bool IsEmpty() const {return DashCharges<=0&&BlinkLeft<=0.f;}
    };
    // The dash track (its ready time, charges and issued cooldown) and a blink window (its end and the span it was first
    // seen with) at NowMs, with the same charge rule as the action bar (LDCombatSourceRules::ChargesReady).
    LOCKDOWN_API FPointerArcs PointerArcsOf(int64 DashReadyAtMs,int32 Charges,int64 CooldownMs,int64 BlinkUntilMs,int64 BlinkSpanMs,int64 NowMs);
    LOCKDOWN_API void PaintPointerArcs(const LDUIPaint::FContext& P,int32 Layer,FVector2D Pointer,const FPointerArcs& Arcs,double Now=-1.);

    // ---- S6: the closing caliper of a heavy windup and the perfect dodge ----
    // A danger frame whose windup lasts at least CaliperMinSeconds gets a bright line closing on its outer frame with the
    // windup's share; it meets the frame at the release, and the frame flashes over the last tenth.
    inline constexpr float CaliperMinSeconds=.25f;
    struct FCaliper
    {
        bool bShown=false;
        float Share=0.f;
        float Flash=0.f;
    };
    LOCKDOWN_API FCaliper CaliperOf(bool bDangerFrame,float WindupSeconds,float Progress);
    // Client-only: the own dash leaving a heavy release's shape within WindowSeconds before it lands. Each sample tells
    // every danger tell (its key, the time its release lands, whether the own body stands in its shape), then the own dash
    // launch if one started, then Settle: true once for a tell that ended with the dash armed and the body outside.
    struct LOCKDOWN_API FPerfectDodgeWatch
    {
        static constexpr double WindowSeconds=.18;
        double At=-1.;
        void Tell(const FGuid& Key,double ReleaseAt,bool bInside,double Now);
        void Dash(double Now);
        bool Settle(double Now);
        void Reset(){Tells.Reset();}
    private:
        struct FSeen
        {
            double ReleaseAt=0.,SeenAt=0.;
            bool bInside=false,bArmed=false;
        };
        TMap<FGuid,FSeen> Tells;
    };
    inline constexpr double PerfectDodgeSeconds=LDMotionTokens::Hold;
    LOCKDOWN_API void PaintPerfectDodge(const LDUIPaint::FContext& P,int32 Layer,FVector2D Above,double Age,float TextScale);

    // ---- S3: a recipe's debut ----
    // The first own skill blow of a slot whose cards complete a recipe shows the recipe's name over the head once a match:
    // Take is true only for a recipe not yet shown in Match (a new match shows each anew), and starts its plate at Now.
    struct LOCKDOWN_API FRecipeDebuts
    {
        double At=-1.;
        FString Name;
        bool Take(uint32 Match,const FString& RecipeId,const FString& InName,double Now);
    private:
        uint32 SeenMatch=0;
        TSet<FString> Seen;
    };
    inline constexpr double RecipeDebutSeconds=LDMotionTokens::Moment;
    LOCKDOWN_API void PaintRecipeDebut(const LDUIPaint::FContext& P,int32 Layer,FVector2D Above,const FString& Name,double Age,float TextScale);

    // ---- S4: the chain badge ----
    // An own chain end of at least ChainBadgeMinSteps shows a slanted badge by the action bar ("N 连反应"); each shows anew
    // with a pop, bRecord stamps it when it set the codex's longest (a new key or a longer run of a known one).
    inline constexpr int32 ChainBadgeMinSteps=4;
    inline constexpr double ChainBadgeSeconds=2.2;
    struct LOCKDOWN_API FChainBadge
    {
        int32 Steps=0;
        double At=-1.;
        bool bRecord=false;
        // The chain's last reaction (ChainStepElement of its last step that has one) tints the figure, rule and burst.
        ELDDemoElement Element{};
        bool Observe(int32 InSteps,bool bInRecord,double Now);
    };
    // A semitone up per step past the fourth (capped at an octave): the badge's rising overtone.
    LOCKDOWN_API float ChainPitch(int32 Steps);
    LOCKDOWN_API void PaintChainBadge(const LDUIPaint::FContext& P,int32 Layer,FVector2D Anchor,const FChainBadge& Badge,double Now,float TextScale);
    // A1: the quarter-second beat (0..3) of an own delivery read's last second (Progress of DeliverMs), -1 before it or when done.
    LOCKDOWN_API int32 DeliverUrgeBeat(float Progress,int64 DeliverMs);
    // Each beat a semitone and a half higher than the one before.
    LOCKDOWN_API float DeliverUrgePitch(int32 Beat);

    // ---- A4: a taken card flies into its slot ----
    // The slot a card sits on (Kind: its ELDCardTargetKind value): 0..2 its skill's Q/W/E (the active slot of the learned
    // definition), 3 the dash, 4 the body; INDEX_NONE in the library or on an active not in Actives.
    inline constexpr int32 BodyInstallSlot=4;
    LOCKDOWN_API int32 InstallSlotOf(uint8 Kind,FName Active,TConstArrayView<TPair<FName,int32>> Actives);
    // Fed the installed cards (serial, slot) each sample: Observe returns the slots of the cards installed since the last
    // sample of the same match; a new match (or the first sample) only remembers what is there.
    struct LOCKDOWN_API FInstallWatch
    {
        TArray<int32> Observe(uint32 Match,TConstArrayView<TPair<int32,int32>> Installed);
    private:
        uint32 SeenMatch=0;
        bool bSeeded=false;
        TMap<int32,int32> Seen;
    };
    inline constexpr double SlotFlightSeconds=LDMotionTokens::Flip;
    inline constexpr double SlotLandSheenSeconds=.5;
    // The orb leaves the picked card's place: Index of Options laid left to right PickCardPitch apart about Centre (the
    // panel's middle); an unknown pick leaves from Centre. Picks older than PickFlightMemorySeconds are not the install's.
    inline constexpr float PickCardPitch=300.f;
    inline constexpr double PickFlightMemorySeconds=2.;
    LOCKDOWN_API FVector2D SlotFlightOrigin(FVector2D Centre,int32 Index,int32 Options,double Pitch);
    // Its colour: the element it went in with, else its stat's (LDRingPaint::StatInk of StatId), else gold.
    LOCKDOWN_API FLinearColor PickInk(ELDDemoElement Element,FName StatId);
    LOCKDOWN_API void PaintSlotFlight(const LDUIPaint::FContext& P,int32 Layer,FVector2D From,FVector2D To,const FLinearColor& Ink,double Age);

    // ---- A6: a stat tier opened ----
    // One bit per stat (ELDMilestoneStat order) whose tier went up between two samples.
    LOCKDOWN_API uint8 RisenTiers(TConstArrayView<uint8> Before,TConstArrayView<uint8> After);
    inline constexpr double TierRiseSeconds=LDMotionTokens::Hold;
    // The halo round the chest and the cell's rim burst.
    LOCKDOWN_API void PaintTierHalo(const LDUIPaint::FContext& P,int32 Layer,FVector2D Chest,const FLinearColor& Ink,double Age);

    // ---- B2: a sonar pulse's wavefront ----
    // A thin gold arc round the own body, centred on the heading to the pulse's place (Heading in screen radians), sweeping
    // in towards the body over SonarWaveSeconds.
    inline constexpr double SonarWaveSeconds=LDMotionTokens::Wave;
    LOCKDOWN_API void PaintSonarWave(const LDUIPaint::FContext& P,int32 Layer,FVector2D Body,float Heading,double Age);

    // ---- S0: where a held self skill moves its caster ----
    // Read off the skill's compiled terms (its installed cards merged, LDHUD::CraftTerms): a dash row runs Cm toward the
    // pointer, or straight away from it when a backward card turned it (bReverse); without one, a dash_back rider (后坐力)
    // leaps Cm back from what the release strikes (bOnHit), drawn away from the pointer. Cm 0: the skill does not move.
    struct FSelfMove
    {
        double Cm=0.;
        bool bBackward=false;
        bool bOnHit=false;
    };
    LOCKDOWN_API FSelfMove SelfMoveOf(TConstArrayView<FLDDemoEffectDefinition> Effects);

    // ---- S4: the chain's last reaction tints its badge ----
    // The element of a chain step's key (reaction_shatter/freeze/frostbite chill, overload/conduct shock, melt/methane fire,
    // fog water, ferment/corrode rot; the bare element of an applied-status step), None for anything else.
    LOCKDOWN_API ELDDemoElement ChainStepElement(FName StepKey);
    // The element of a chain key's last step that has one (None when no step does).
    LOCKDOWN_API ELDDemoElement ChainEndElement(TConstArrayView<FName> Key);
    // B5 连锁图鉴: one step's swatch colour: its element's, live red for the kill, grey for a card step.
    LOCKDOWN_API FLinearColor ChainStepInk(FName StepKey);
}
