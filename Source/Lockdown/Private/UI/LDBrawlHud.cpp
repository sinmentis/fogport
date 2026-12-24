#include "UI/LDBrawlHud.h"
#include "Framework/LDBrawlBoard.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDMotionTokens.h"
#include "UI/LDTween.h"

namespace
{
    using LDUIPaint::FContext;
    using namespace LDBroadcastPaint;

    // Board stages (ALDBrawlGameMode::EStage) and ring balls (EBall) as published.
    constexpr uint8 BallLive = 3;
    constexpr uint8 BallReset = 2;
    constexpr uint8 BallPlacing = 1;

    float Seconds(int64 Ms) { return float(double(Ms) / 1000.); }

    // ---- small painters ----
    FSlateFontInfo Heavy(float Px) { return LabelFont(Px, true); }
    FSlateFontInfo Plain(float Px) { return LabelFont(Px, false); }

    // A word on the north wall's neon tube: a wide soft glow, the tube, the hot core. Lit 0 is the cold tube (dark glass),
    // 1 fully on.
    FBox2D NeonText(const FContext& P, int32 Layer, const FString& Word, float Px, FVector2D At, float Lit, FVector2D Align = FVector2D(.5, .5))
    {
        Lit = FMath::Clamp(Lit, 0.f, 1.f);
        const FVector2D Size = Measure(Word, Heavy(Px));
        const FVector2D TopLeft(At.X - Size.X * Align.X, At.Y - Size.Y * Align.Y);
        const FBox2D Box(TopLeft, TopLeft + Size);
        if (Lit > 0.f)
        {
            P.Halo(Layer, LDUIPaint::EShape::Rounded, Box.ExpandBy(FVector2D(-Px * .2, -Px * .28)), Px * .3f,
                LDBrawlStyle::Neon.CopyWithNewOpacity(.22f * Lit), Px * .9f);
        }
        FSlateFontInfo Glow = Heavy(Px);
        Glow.OutlineSettings.OutlineSize = FMath::Max(2, FMath::RoundToInt(Px * .08f));
        Glow.OutlineSettings.OutlineColor = LDBrawlStyle::Neon.CopyWithNewOpacity(.55f * Lit * P.Opacity);
        const FLinearColor Glass(FColor(0x3A, 0x16, 0x1B));
        Text(P, Layer + 1, Word, Glow, At, FMath::Lerp(Glass, LDBrawlStyle::Neon, Lit), Align);
        if (Lit > .05f)
        {
            Text(P, Layer + 2, Word, Heavy(Px), At, LDBrawlStyle::NeonCore.CopyWithNewOpacity(Lit), Align);
        }
        return Box;
    }

    // A neon tube switching on: two stutters, a dim catch, then full with a faint hum; 1 after Settle seconds.
    float NeonFlicker(double Age, double Now)
    {
        if (Age < 0.) { return 0.f; }
        if (Age < .06) { return 1.f; }
        if (Age < .16) { return 0.f; }
        if (Age < .21) { return .8f; }
        if (Age < .38) { return .05f; }
        if (Age < .62) { return .55f + .2f * float(Age - .38) / .24f; }
        return .94f + .06f * FMath::Sin(float(Now) * 47.f) * FMath::Sin(float(Now) * 3.1f);
    }

    FLinearColor SeatInkOf(const LDBrawlHud::FSide& Side)
    {
        return Side.Seat >= 0 && Side.Seat < 8 ? LDBroadcast::SeatInk(uint8(Side.Seat)) : LDBroadcast::Grey;
    }

    // Fit a name into Width at Px, shrinking down to 70 % before it is cut with "…".
    FString Fitted(const FString& Name, float Px, float Width, float& OutPx)
    {
        OutPx = Px;
        for (float Try = Px; Try >= Px * .7f; Try -= 2.f)
        {
            if (Measure(Name, Heavy(Try)).X <= Width) { OutPx = Try; return Name; }
        }
        OutPx = Px * .7f;
        FString Cut = Name;
        while (Cut.Len() > 1 && Measure(Cut + TEXT("…"), Heavy(OutPx)).X > Width) { Cut.LeftChopInline(1); }
        return Cut + TEXT("…");
    }

    // One side of the duel bar: the seat plate at the outer end, the name and record, the life bar toward the centre.
    void PaintFighter(const FContext& P, int32 Layer, const LDBrawlHud::FSide& Side, const FBox2D& Box, bool bLeft, double Now, double HitAge)
    {
        FillSlab(P, Layer, Box, LDBroadcast::Ink.CopyWithNewOpacity(.88f), !bLeft, bLeft);
        const float H = float(Box.GetSize().Y);
        const FLinearColor Ink = Side.bSelf ? LDBroadcast::Orange : SeatInkOf(Side);
        // The plate stands at the outer end.
        const float Plate = H - 12.f;
        const FBox2D PlateBox = bLeft ? FBox2D(Box.Min + FVector2D(10., 6.), Box.Min + FVector2D(10. + Plate, 6. + Plate))
            : FBox2D(FVector2D(Box.Max.X - 10. - Plate, Box.Min.Y + 6.), FVector2D(Box.Max.X - 10., Box.Min.Y + 6. + Plate));
        SeatPlate(P, Layer + 1, PlateBox, Side.Seat);
        const double TextX = bLeft ? PlateBox.Max.X + 14. : PlateBox.Min.X - 14.;
        const FVector2D Align(bLeft ? 0. : 1., 0.);
        float NamePx = 26.f;
        const float NameRoom = float(Box.GetSize().X) - Plate - 40.f - 90.f;
        const FString Name = Fitted(Side.Name, 26.f, NameRoom, NamePx);
        Text(P, Layer + 2, Name, Heavy(NamePx), FVector2D(TextX, Box.Min.Y + 8.), LDBroadcast::White, Align);
        // Family and record after the name, quieter.
        FString Tag = LDBrawlHud::Record(Side);
        if (!Side.Family.IsEmpty()) { Tag = Side.Family + TEXT(" · ") + Tag; }
        const FVector2D NameSize = Measure(Name, Heavy(NamePx));
        const double TagX = bLeft ? TextX + NameSize.X + 12. : TextX - NameSize.X - 12.;
        Text(P, Layer + 2, Tag, Plain(17.f), FVector2D(TagX, Box.Min.Y + 14.), LDBroadcast::Grey, Align);
        // The life bar, leaning with the slab.
        const double BarW = Box.GetSize().X - Plate - 40.;
        const FBox2D Bar = bLeft ? FBox2D(FVector2D(TextX, Box.Max.Y - 22.), FVector2D(TextX + BarW, Box.Max.Y - 10.))
            : FBox2D(FVector2D(TextX - BarW, Box.Max.Y - 22.), FVector2D(TextX, Box.Max.Y - 10.));
        FBar Life;
        Life.Fraction = Side.Life < 0.f ? 0.f : Side.Life;
        Life.Fill = Side.Life >= 0.f && Side.Life < .3f ? LDBroadcast::LiveRed : Ink;
        Life.Track = FLinearColor(1.f, 1.f, 1.f, .08f);
        Life.Segment = .1f;
        Life.Time = Now;
        Life.CutAge = HitAge;
        Life.bLean = true;
        if (!bLeft)
        {
            // The opponent's bar empties toward the centre too: paint it mirrored by filling from the right.
            LDBroadcastPaint::Block(P, Layer + 2, Bar, Life.Track);
            const double Fill = Bar.GetSize().X * Life.Fraction;
            LDBroadcastPaint::Block(P, Layer + 3, FBox2D(FVector2D(Bar.Max.X - Fill, Bar.Min.Y), Bar.Max), Life.Fill);
            for (int32 Cut = 1; Cut < 10; ++Cut)
            {
                const double X = Bar.Min.X + Bar.GetSize().X * Cut / 10.;
                LDBroadcastPaint::Block(P, Layer + 4, FBox2D(FVector2D(X - .5, Bar.Min.Y), FVector2D(X + .5, Bar.Max.Y)), LDBroadcast::Ink.CopyWithNewOpacity(.6f));
            }
        }
        else { LDBroadcastPaint::Bar(P, Layer + 2, Bar, Life); }
        if (Side.Life < 0.f)
        {
            Text(P, Layer + 5, TEXT("不在场"), Plain(15.f), Bar.GetCenter(), LDBroadcast::Mute, FVector2D(.5, .5));
        }
        if (Side.bLeader)
        {
            NeonText(P, Layer + 6, TEXT("王"), 20.f, FVector2D(PlateBox.GetCenter().X, PlateBox.Min.Y - 2.), .9f);
        }
    }

    // A row of pips: Target squares, the first Lit filled with Ink; the newest one bursts when it just lit.
    void PaintPips(const FContext& P, int32 Layer, FVector2D Anchor, int32 Target, int32 Lit, const FLinearColor& Ink, bool bRightward,
        double LitAge)
    {
        const float S = 14.f, Gap = 6.f;
        for (int32 I = 0; I < Target; ++I)
        {
            const double X = bRightward ? Anchor.X + I * (S + Gap) : Anchor.X - (I + 1) * (S + Gap) + Gap;
            const FBox2D Pip(FVector2D(X, Anchor.Y), FVector2D(X + S, Anchor.Y + S));
            if (I < Lit) { Block(P, Layer, Pip, Ink); }
            else { Frame(P, Layer, Pip, LDBroadcast::White.CopyWithNewOpacity(.45f), 2.f); }
            if (I == Lit - 1 && LitAge >= 0. && LitAge < LDMotionTokens::Ring)
            {
                LDFx::Burst(P, Layer + 1, Pip, Ink, LitAge, 2.2f);
            }
        }
    }

    // ---- the duel bar (top centre) ----
    void PaintDuelBar(const FContext& P, const LDBrawlHud::FModel& M, const LDBrawlHud::FMoments& Moments, double Now, float Cx)
    {
        const int32 L = P.Layer + 10;
        const float Top = 18.f, H = 76.f, CentreW = 236.f, SideW = 440.f;
        const FBox2D Centre(FVector2D(Cx - CentreW * .5, Top), FVector2D(Cx + CentreW * .5, Top + H));
        Block(P, L, Centre, LDBroadcast::Ink.CopyWithNewOpacity(.94f));
        Rule(P, L + 1, Centre.Min, FVector2D(Centre.Max.X, Centre.Min.Y), M.bFinal ? LDBrawlStyle::Neon : LDBroadcast::White, 2.f);
        const double ForAge = Moments.Age(LDBrawlHud::EMoment::ScoreFor, Now);
        const double AgainstAge = Moments.Age(LDBrawlHud::EMoment::ScoreAgainst, Now);
        const double WonAge = Moments.Age(LDBrawlHud::EMoment::DuelWon, Now);
        const double LostAge = Moments.Age(LDBrawlHud::EMoment::DuelLost, Now);
        PaintFighter(P, L, M.Me, FBox2D(FVector2D(Centre.Min.X - SideW - 6., Top + 6.), FVector2D(Centre.Min.X - 6., Top + H - 6.)), true, Now, AgainstAge);
        PaintFighter(P, L, M.Foe, FBox2D(FVector2D(Centre.Max.X + 6., Top + 6.), FVector2D(Centre.Max.X + SideW + 6., Top + H - 6.)), false, Now, ForAge);
        // The round over the score.
        Text(P, L + 2, LDBrawlHud::RoundTitle(M), Plain(15.f), FVector2D(Cx, Top + 6.), M.bFinal ? LDBrawlStyle::Neon : LDBroadcast::Grey,
            FVector2D(.5, 0.));
        if (M.Stage == LDBrawlHud::EStage::Pick)
        {
            // The pick window: its countdown stands where the score will.
            const int32 Left = LDBrawlHud::CeilSeconds(M.StageLeft);
            const bool bLate = M.StageLeft >= 0.f && M.StageLeft <= 5.f;
            Text(P, L + 2, TEXT("选牌"), Heavy(18.f), FVector2D(Cx - 14., Top + 44.), LDBroadcast::White, FVector2D(1., .5));
            Text(P, L + 2, M.StageLeft >= 0.f ? FString::FromInt(Left) : FString(TEXT("—")), FigureFont(40.f), FVector2D(Cx - 4., Top + 44.),
                bLate ? LDBroadcast::LiveRed : LDBroadcast::Orange, FVector2D(0., .5));
            return;
        }
        // The score, knocked when it changes.
        const double Knock = FMath::Max(ForAge >= 0. ? 1. - LDTween::Progress(ForAge, LDMotionTokens::Roll, LDTween::ECurve::EaseOut) : 0.,
            AgainstAge >= 0. ? 1. - LDTween::Progress(AgainstAge, LDMotionTokens::Roll, LDTween::ECurve::EaseOut) : 0.);
        const float Px = 44.f + FMath::RoundToFloat(float(Knock) * 6.f) * 2.f;
        Text(P, L + 2, FString::FromInt(M.Me.KOs), FigureFont(Px), FVector2D(Cx - 16., Top + 40.), LDBroadcast::White, FVector2D(1., .5));
        Text(P, L + 2, TEXT(":"), FigureFont(36.f), FVector2D(Cx, Top + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(P, L + 2, FString::FromInt(M.Foe.KOs), FigureFont(Px), FVector2D(Cx + 16., Top + 40.), LDBroadcast::White, FVector2D(0., .5));
        PaintPips(P, L + 3, FVector2D(Cx - 12., Top + H - 18.), M.Target, M.Me.KOs, LDBroadcast::Orange, false,
            Moments.LastScorer() == 0 ? FMath::Max(ForAge, WonAge) : -1.);
        PaintPips(P, L + 3, FVector2D(Cx + 12., Top + H - 18.), M.Target, M.Foe.KOs, SeatInkOf(M.Foe), true,
            Moments.LastScorer() == 1 ? FMath::Max(AgainstAge, LostAge) : -1.);
        if (ForAge >= 0. && ForAge < LDMotionTokens::Sheen) { LDFx::Sheen(P, L + 4, Centre, ForAge, LDBroadcast::Orange.CopyWithNewOpacity(.6f)); }
        // The ball clock under the centre: time left of this ball, red in its last five seconds, or the countdown to it.
        if (M.bBallClock && M.bBallLive && !M.bDuelDone)
        {
            const float Left = FMath::Max(0.f, M.BallCapSec - M.BallSec);
            const bool bLate = Left <= 5.f;
            const FBox2D Clock(FVector2D(Cx - 70., Top + H + 4.), FVector2D(Cx + 70., Top + H + 30.));
            Block(P, L, Clock, LDBroadcast::Ink.CopyWithNewOpacity(.85f));
            const double Fill = Clock.GetSize().X * FMath::Clamp(Left / FMath::Max(1.f, M.BallCapSec), 0.f, 1.f);
            Block(P, L + 1, FBox2D(FVector2D(Clock.Min.X, Clock.Max.Y - 3.), FVector2D(Clock.Min.X + Fill, Clock.Max.Y)),
                bLate ? LDBroadcast::LiveRed : LDBroadcast::White.CopyWithNewOpacity(.6f));
            Text(P, L + 2, FString::Printf(TEXT("第 %d 球"), M.Ball + 1), Plain(15.f), FVector2D(Clock.Min.X + 8., Clock.GetCenter().Y - 1.),
                LDBroadcast::Grey, FVector2D(0., .5));
            Text(P, L + 2, FString::Printf(TEXT("%d"), LDBrawlHud::CeilSeconds(Left)), FigureFont(22.f), FVector2D(Clock.Max.X - 8., Clock.GetCenter().Y - 1.),
                bLate ? LDBroadcast::LiveRed : LDBroadcast::White, FVector2D(1., .5));
        }
        else if (M.bDuelDone)
        {
            const bool bWon = M.Me.KOs > M.Foe.KOs;
            const FBox2D Tag(FVector2D(Cx - 70., Top + H + 4.), FVector2D(Cx + 70., Top + H + 30.));
            FillSlab(P, L, Tag, bWon ? LDBroadcast::Orange : LDBroadcast::Raised);
            Text(P, L + 1, bWon ? TEXT("这一场赢了") : TEXT("这一场输了"), Heavy(17.f), Tag.GetCenter(), bWon ? LDBroadcast::Ink : LDBroadcast::Grey,
                FVector2D(.5, .5));
        }
    }

    // ---- the reveal: who steps up next ----
    void PaintReveal(const FContext& P, const LDBrawlHud::FModel& M, double Age, bool bFinal, FVector2D Size)
    {
        const double Span = LDBrawlHud::MomentSeconds(bFinal ? LDBrawlHud::EMoment::FinalIntro : LDBrawlHud::EMoment::Reveal);
        if (Age < 0. || Age > Span) { return; }
        const float In = LDTween::Progress(Age, LDMotionTokens::Flip, LDTween::ECurve::EaseOut);
        const float Out = 1.f - LDTween::Progress(Age - (Span - LDMotionTokens::Enter * 2.), LDMotionTokens::Enter * 2., LDTween::ECurve::EaseIn);
        const FContext Q = P.WithOpacity(Out);
        const int32 L = P.Layer + 30;
        const float Cx = float(Size.X) * .5f, Cy = float(Size.Y) * .36f;
        const float BandH = 210.f;
        // The band sweeps across from the right.
        const double Sweep = FMath::Lerp(double(Size.X), 0., double(In));
        const FBox2D Band(FVector2D(Sweep - 40., Cy - BandH * .5), FVector2D(Sweep + Size.X + 40., Cy + BandH * .5));
        FillSlab(Q, L, Band, LDBroadcast::Ink.CopyWithNewOpacity(.9f));
        const FLinearColor Edge = bFinal ? LDBrawlStyle::Neon : LDBroadcast::White;
        Rule(Q, L + 1, FVector2D(Band.Min.X, Band.Min.Y), FVector2D(Band.Max.X, Band.Min.Y), Edge, 2.f);
        Rule(Q, L + 1, FVector2D(Band.Min.X, Band.Max.Y), FVector2D(Band.Max.X, Band.Max.Y), Edge, 2.f);
        // The two plates meet: mine slides from the left, his from the right, and the VS is stamped between them.
        const float Meet = LDTween::Progress(Age - .08, LDMotionTokens::Flip, LDTween::ECurve::Back);
        const float Plate = 128.f;
        const double LeftX = FMath::Lerp(-Plate * 2., double(Cx - 380.), double(Meet));
        const double RightX = FMath::Lerp(double(Size.X) + Plate, double(Cx + 380. - Plate), double(Meet));
        SeatPlate(Q, L + 2, FBox2D(FVector2D(LeftX, Cy - Plate * .5), FVector2D(LeftX + Plate, Cy + Plate * .5)), M.Me.Seat);
        SeatPlate(Q, L + 2, FBox2D(FVector2D(RightX, Cy - Plate * .5), FVector2D(RightX + Plate, Cy + Plate * .5)), M.Foe.Seat);
        const float Words = LDTween::Progress(Age - .2, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
        const FContext W = Q.WithOpacity(Words);
        const double Lift = (1. - Words) * 14.;
        // Header line.
        if (bFinal) { NeonText(W, L + 3, TEXT("冠军战"), 40.f, FVector2D(Cx, Cy - BandH * .5 + 30.), NeonFlicker(Age - .2, Age)); }
        else { Text(W, L + 3, TEXT("下一个对手"), Heavy(22.f), FVector2D(Cx, Cy - BandH * .5 + 26.), LDBroadcast::Grey, FVector2D(.5, .5)); }
        // His name, big, right of the VS; mine small on the outer side of my plate, so the VS stamp never covers it.
        float NamePx = 64.f;
        const FString Name = Fitted(M.Foe.Name, 64.f, 280.f, NamePx);
        Text(W, L + 3, Name, Heavy(NamePx), FVector2D(Cx + 360. - Plate - 20., Cy - 8. + Lift), LDBroadcast::White, FVector2D(1., .5));
        FString Sub = M.Foe.Family.IsEmpty() ? FString(TEXT("真人")) : M.Foe.Family;
        Sub += TEXT("  ·  ") + LDBrawlHud::Record(M.Foe);
        Text(W, L + 3, Sub, Plain(20.f), FVector2D(Cx + 360. - Plate - 20., Cy + 40. + Lift), LDBroadcast::Grey, FVector2D(1., .5));
        Text(W, L + 3, M.Me.Name, Heavy(26.f), FVector2D(LeftX - 20., Cy - 8. + Lift), LDBroadcast::Orange, FVector2D(1., .5));
        Text(W, L + 3, LDBrawlHud::Record(M.Me), Plain(18.f), FVector2D(LeftX - 20., Cy + 26. + Lift), LDBroadcast::Grey, FVector2D(1., .5));
        // VS stamp.
        const float Stamp = LDTween::Progress(Age - .26, LDMotionTokens::Land, LDTween::ECurve::EaseOut);
        if (Stamp > 0.f)
        {
            const float Px = FMath::RoundToFloat(FMath::Lerp(64.f * LDMotionTokens::StampScale, 64.f, Stamp) / 2.f) * 2.f;
            const FBox2D VS(FVector2D(Cx - 150. - 42., Cy - 34.), FVector2D(Cx - 150. + 42., Cy + 34.));
            FillSlab(Q.WithOpacity(Stamp), L + 3, VS, bFinal ? LDBrawlStyle::Neon : LDBroadcast::Orange);
            Text(Q.WithOpacity(Stamp), L + 4, TEXT("VS"), FigureFont(Px * .62f), VS.GetCenter(), LDBroadcast::Ink, FVector2D(.5, .5));
            if (Age - .26 < LDMotionTokens::Ring) { LDFx::Burst(Q, L + 4, VS, LDBroadcast::White, Age - .26, 1.6f); }
        }
        // What the championship asks, or what the past says.
        FString Foot;
        if (bFinal)
        {
            const bool bHead = M.Me.KOs > 0 || M.Foe.KOs > 0;
            Foot = FString::Printf(TEXT("先拿 %d 次击倒"), M.Target);
            if (bHead) { Foot += M.Me.KOs > 0 ? TEXT("  ·  你是榜首，带 1 次领先") : TEXT("  ·  他是榜首，带 1 次领先"); }
        }
        else if (M.Me.LostTo(M.Foe)) { Foot = TEXT("循环赛里他赢过你"); }
        else if (M.Me.Beat(M.Foe)) { Foot = TEXT("循环赛里你赢过他"); }
        else if (M.bPlacement) { Foot = FString::Printf(TEXT("名次战  ·  先拿 %d 次击倒"), M.Target); }
        else { Foot = FString::Printf(TEXT("先拿 %d 次击倒  ·  看他的牌，选你的"), M.Target); }
        Text(W, L + 3, Foot, Plain(19.f), FVector2D(Cx, Cy + BandH * .5 - 24.), bFinal ? LDBrawlStyle::NeonCore : LDBroadcast::White,
            FVector2D(.5, .5));
    }

    // ---- the centre callouts ----
    // The F slot (duel parry) above the classic strip's last slot: a guard glyph on ink, the key band orange when ready,
    // the cooldown draining from the top with its seconds, the open window framed white, 架住 / 架空 for a beat after it.
    void PaintParry(const FContext& P, const LDBrawlHud::FModel& M, const LDBrawlHud::FMoments& Moments, double Now, FVector2D Size)
    {
        const int32 L = P.Layer + 30;
        constexpr float S = 56.f, Band = 18.f;
        FVector2D At(Size.X * .5 + 300., Size.Y - 170.);
        // The anchor is in the HUD's own full-screen space, the same as this layer's.
        if (M.ParryAnchor.bIsValid && M.ParryAnchor.Max.X <= Size.X + 1. && M.ParryAnchor.Max.Y <= Size.Y + 1.)
        {
            At = FVector2D(M.ParryAnchor.Max.X - S, M.ParryAnchor.Min.Y - S - Band - 12.);
        }
        const FBox2D Face(At, At + FVector2D(S, S));
        const FBox2D KeyBox(FVector2D(Face.Min.X, Face.Max.Y), FVector2D(Face.Max.X, Face.Max.Y + Band));
        const bool bReady = M.ParryReadyIn <= 0.f && M.ActLockIn <= 0.f;
        Block(P, L, Face, LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        Text(P, L + 1, TEXT("架"), Heavy(30.f), Face.GetCenter(), bReady ? LDBroadcast::White : LDBroadcast::Mute, FVector2D(.5, .5));
        if (M.ParryReadyIn > 0.f)
        {
            const float Share = FMath::Clamp(M.ParryReadyIn / FMath::Max(1.f, Moments.ParryCooldownSec()), 0.f, 1.f);
            Block(P, L + 2, FBox2D(Face.Min, FVector2D(Face.Max.X, Face.Min.Y + S * Share)), LDBroadcast::Ink.CopyWithNewOpacity(.6f));
            Text(P, L + 3, FString::FromInt(LDBrawlHud::CeilSeconds(M.ParryReadyIn)), FigureFont(24.f), Face.GetCenter(), LDBroadcast::White, FVector2D(.5, .5));
        }
        Block(P, L + 1, KeyBox, M.ActLockIn > 0.f ? LDBroadcast::LiveRed : bReady ? LDBroadcast::Orange : LDBroadcast::Raised);
        Text(P, L + 2, M.ActLockIn > 0.f ? FString(TEXT("硬直")) : FString(TEXT("F 架招")), Plain(13.f), KeyBox.GetCenter(),
            bReady ? LDBroadcast::Ink : LDBroadcast::White, FVector2D(.5, .5));
        if (M.bParryOpen) { Frame(P, L + 4, Face.ExpandBy(2.), LDBroadcast::White, 3.f); }
        const double ReadyAge = Moments.ParryReadyAge(Now);
        if (ReadyAge >= 0. && ReadyAge < LDMotionTokens::Ring) { LDFx::Burst(P, L + 4, Face, LDBroadcast::Orange, ReadyAge, 1.2f); }
        const double Caught = Moments.ParryCaughtAge(Now), Whiff = Moments.ParryWhiffAge(Now);
        const bool bCaught = Caught >= 0. && Caught < .9 && (Whiff < 0. || Caught < Whiff);
        const bool bWhiff = !bCaught && Whiff >= 0. && Whiff < .9;
        if (bCaught || bWhiff)
        {
            const double Age = bCaught ? Caught : Whiff;
            const float Fade = 1.f - LDTween::Progress(Age - .5, .4, LDTween::ECurve::EaseIn);
            const FContext Q = P.WithOpacity(Fade);
            const FVector2D Word(Face.GetCenter().X, Face.Min.Y - 20. - 8. * LDTween::Progress(Age, .2, LDTween::ECurve::EaseOut));
            Text(Q, L + 5, bCaught ? TEXT("架住") : TEXT("架空"), Heavy(22.f), Word, bCaught ? LDBroadcast::White : LDBroadcast::LiveRed, FVector2D(.5, .5));
            if (bCaught && Age < LDMotionTokens::Ring) { LDFx::Burst(P, L + 4, Face, LDBroadcast::White, Age, 1.5f); }
        }
    }

    void PaintCallout(const FContext& P, const LDBrawlHud::FModel& M, const LDBrawlHud::FMoments& Moments, double Now, FVector2D Size)
    {
        using LDBrawlHud::EMoment;
        const EMoment Kind = Moments.Current(Now);
        const double Age = Moments.Age(Kind, Now);
        const double Span = LDBrawlHud::MomentSeconds(Kind);
        const float Cx = float(Size.X) * .5f, Cy = float(Size.Y) * (M.Stage == LDBrawlHud::EStage::Settle ? .2f : .3f);
        const int32 L = P.Layer + 40;
        FString Word, Sub;
        FLinearColor Slab = LDBroadcast::Ink, Ink = LDBroadcast::White, Edge = LDBroadcast::White;
        float Px = 64.f;
        switch (Kind)
        {
        case EMoment::BallLive:
            Word = M.bBallClock ? TEXT("开打") : TEXT("上擂台");
            Sub = M.bBallClock && M.Ball > 0 ? FString::Printf(TEXT("第 %d 球"), M.Ball + 1) : FString();
            break;
        case EMoment::ScoreFor:
            Word = M.LastEnd == 2 ? TEXT("拿下一球") : TEXT("击倒");
            Sub = M.LastEnd == 2 ? FString(TEXT("时间到，你的血多")) : FString(TEXT("拿下一球"));
            Slab = LDBroadcast::Orange; Ink = LDBroadcast::Ink; Edge = LDBroadcast::White;
            break;
        case EMoment::ScoreAgainst:
            Word = M.LastEnd == 2 ? TEXT("丢了一球") : TEXT("被击倒");
            Sub = M.LastEnd == 2 ? FString(TEXT("时间到，他的血多")) : FString(TEXT("丢了一球"));
            Slab = LDBroadcast::Panel; Ink = LDBroadcast::Grey; Edge = LDBroadcast::LiveRed;
            break;
        case EMoment::DuelWon:
            Word = M.bFinal ? TEXT("冠军战赢了") : TEXT("赢下这一场");
            Sub = FString::Printf(TEXT("%d : %d  ·  %s"), M.Me.KOs, M.Foe.KOs, *LDBrawlHud::Record(M.Me));
            Slab = LDBroadcast::Orange; Ink = LDBroadcast::Ink; Px = 72.f;
            break;
        case EMoment::DuelLost:
            Word = TEXT("这一场输了");
            Sub = FString::Printf(TEXT("%d : %d  ·  %s"), M.Me.KOs, M.Foe.KOs, *LDBrawlHud::Record(M.Me));
            Slab = LDBroadcast::Panel; Ink = LDBroadcast::Grey; Edge = LDBroadcast::Mute; Px = 60.f;
            break;
        default: break;
        }
        // The ball countdown is its own big figure (3, 2, 1) before 开打.
        if (M.bBallClock && !M.bBallLive && M.LiveInSec > 0.f && M.LiveInSec <= 3.f && !M.bDuelDone && M.Stage == LDBrawlHud::EStage::Fight)
        {
            const int32 N = FMath::Max(1, LDBrawlHud::CeilSeconds(M.LiveInSec));
            const float Within = float(N) - M.LiveInSec; // 0 at the tick, toward 1
            const float Fig = FMath::RoundToFloat(FMath::Lerp(150.f, 120.f, LDTween::Ease(LDTween::ECurve::EaseOut, Within * 3.f)) / 4.f) * 4.f;
            Text(P.WithOpacity(1.f - Within * .6f), L, FString::FromInt(N), FigureFont(Fig), FVector2D(Cx, Cy), LDBroadcast::White, FVector2D(.5, .5));
            return;
        }
        if (Word.IsEmpty() || Age < 0. || Age > Span) { return; }
        const float Stamp = LDTween::Progress(Age, LDMotionTokens::Land, LDTween::ECurve::EaseOut);
        const float Out = 1.f - LDTween::Progress(Age - (Span - .3), .3, LDTween::ECurve::EaseIn);
        const FContext Q = P.WithOpacity(Out * FMath::Min(1.f, Stamp * 2.f));
        const float Big = FMath::RoundToFloat(FMath::Lerp(Px * LDMotionTokens::StampScale, Px, Stamp) / 2.f) * 2.f;
        const FVector2D WordSize = Measure(Word, Heavy(Big));
        const FBox2D Box(FVector2D(Cx - WordSize.X * .5 - 48., Cy - WordSize.Y * .5 - 10.), FVector2D(Cx + WordSize.X * .5 + 48., Cy + WordSize.Y * .5 + 10.));
        if (Kind == EMoment::DuelWon)
        {
            // The bulbs' warm light falls on a win.
            Q.Halo(L, LDUIPaint::EShape::Rounded, Box, 8.f, LDBrawlStyle::Bulb.CopyWithNewOpacity(.35f), 90.f);
        }
        FillSlab(Q, L + 1, Box, Slab);
        Rule(Q, L + 2, FVector2D(Box.Min.X, Box.Max.Y), FVector2D(Box.Max.X, Box.Max.Y), Edge, 3.f);
        Text(Q, L + 3, Word, Heavy(Big), Box.GetCenter(), Ink, FVector2D(.5, .5));
        if (Age < LDMotionTokens::Ring) { LDFx::Burst(Q, L + 3, Box, Slab == LDBroadcast::Orange ? LDBroadcast::Orange : LDBroadcast::White, Age, 1.25f); }
        if (!Sub.IsEmpty())
        {
            Text(Q, L + 3, Sub, Plain(22.f), FVector2D(Cx, Box.Max.Y + 24.), LDBroadcast::White, FVector2D(.5, .5));
        }
    }

    // ---- the standings ----
    void PaintTable(const FContext& P, const LDBrawlHud::FModel& M, double Age, FVector2D Size)
    {
        const int32 L = P.Layer + 50;
        const float RowH = 54.f, W = 760.f;
        const float H = 74.f + RowH * M.Table.Num();
        const float Cx = float(Size.X) * .5f;
        const float Top = FMath::Max(150.f, float(Size.Y) * .5f - H * .5f);
        const float In = Age < 0. ? 1.f : LDTween::Progress(Age, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
        const FContext Q = P.WithOpacity(In);
        const FBox2D Box(FVector2D(Cx - W * .5, Top + (1. - In) * 24.), FVector2D(Cx + W * .5, Top + H + (1. - In) * 24.));
        Q.Panel(L, Box, true);
        const bool bOver = M.Stage == LDBrawlHud::EStage::Over;
        const FString Title = bOver ? FString(TEXT("最终名次")) : M.Stage == LDBrawlHud::EStage::Settle
            ? FString::Printf(TEXT("%s 结束"), *LDBrawlHud::RoundTitle(M)) : FString(TEXT("循环赛战绩"));
        Text(Q, L + 1, Title, Heavy(26.f), FVector2D(Box.Min.X + 28., Box.Min.Y + 36.), LDBroadcast::White, FVector2D(0., .5));
        Text(Q, L + 1, TEXT("胜"), Plain(16.f), FVector2D(Box.Max.X - 196., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(Q, L + 1, TEXT("负"), Plain(16.f), FVector2D(Box.Max.X - 146., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(Q, L + 1, TEXT("净击倒"), Plain(16.f), FVector2D(Box.Max.X - 70., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        for (int32 I = 0; I < M.Table.Num(); ++I)
        {
            const LDBrawlHud::FSide& Row = M.Table[I];
            const float RowIn = Age < 0. ? 1.f : LDTween::Progress(Age - .08 - I * LDMotionTokens::StaggerStep, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
            const FContext R = Q.WithOpacity(RowIn);
            const double Y = Box.Min.Y + 66. + I * RowH + (1. - RowIn) * 10.;
            const FBox2D Line(FVector2D(Box.Min.X + 14., Y), FVector2D(Box.Max.X - 14., Y + RowH - 6.));
            if (Row.bSelf)
            {
                Block(R, L + 1, Line, LDBroadcast::Raised);
                Block(R, L + 2, FBox2D(Line.Min, FVector2D(Line.Min.X + 4., Line.Max.Y)), LDBroadcast::Orange);
            }
            const bool bTop = (bOver && I == 0) || Row.bLeader;
            Text(R, L + 3, FString::FromInt(Row.Rank + 1), FigureFont(30.f), FVector2D(Line.Min.X + 30., Line.GetCenter().Y),
                bTop ? LDBrawlStyle::Neon : LDBroadcast::White, FVector2D(.5, .5));
            SeatPlate(R, L + 3, FBox2D(FVector2D(Line.Min.X + 58., Line.Min.Y + 4.), FVector2D(Line.Min.X + 98., Line.Max.Y - 4.)), Row.Seat);
            const FBox2D NameBox = Text(R, L + 3, Row.Name, Heavy(22.f), FVector2D(Line.Min.X + 114., Line.GetCenter().Y),
                Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White, FVector2D(0., .5));
            if (!Row.Family.IsEmpty())
            {
                Text(R, L + 3, Row.Family, Plain(16.f), FVector2D(NameBox.Max.X + 12., Line.GetCenter().Y + 2.), LDBroadcast::Grey, FVector2D(0., .5));
            }
            if (bTop) { NeonText(R, L + 4, bOver ? TEXT("淫人王") : TEXT("王"), 20.f, FVector2D(Line.Max.X - 290., Line.GetCenter().Y), .95f); }
            // The round-robin results as five marks: filled for a win, framed for a loss.
            int32 Mark = 0;
            for (int32 Other = 0; Other < 8 && Mark < 6; ++Other)
            {
                const bool bWon = (Row.BeatMask >> Other & 1) != 0, bLost = (Row.LostMask >> Other & 1) != 0;
                if (!bWon && !bLost) { continue; }
                const FBox2D Dot(FVector2D(Line.Max.X - 270. + Mark * 14., Line.GetCenter().Y - 5.), FVector2D(Line.Max.X - 260. + Mark * 14., Line.GetCenter().Y + 5.));
                if (bWon) { Block(R, L + 3, Dot, Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White); }
                else { Frame(R, L + 3, Dot, LDBroadcast::Mute, 2.f); }
                ++Mark;
            }
            Text(R, L + 3, FString::FromInt(Row.Wins), FigureFont(26.f), FVector2D(Line.Max.X - 182., Line.GetCenter().Y), LDBroadcast::White, FVector2D(.5, .5));
            Text(R, L + 3, FString::FromInt(Row.Losses), FigureFont(26.f), FVector2D(Line.Max.X - 132., Line.GetCenter().Y), LDBroadcast::Grey, FVector2D(.5, .5));
            Text(R, L + 3, FString::Printf(TEXT("%+d"), Row.NetKOs), FigureFont(24.f), FVector2D(Line.Max.X - 56., Line.GetCenter().Y),
                Row.NetKOs > 0 ? LDBroadcast::White : LDBroadcast::Grey, FVector2D(.5, .5));
        }
        if (!bOver && M.Stage == LDBrawlHud::EStage::Settle && M.StageLeft >= 0.f)
        {
            // Under the panel, clear of the column heads.
            const FString Left = FString::Printf(TEXT("%d 秒后进下一回合"), LDBrawlHud::CeilSeconds(M.StageLeft));
            const FVector2D At(Cx, Box.Max.Y + 26.);
            const FVector2D TextSize = Measure(Left, Plain(18.f));
            FillSlab(Q, L, FBox2D(At - FVector2D(TextSize.X * .5 + 18., 17.), At + FVector2D(TextSize.X * .5 + 18., 17.)), LDBroadcast::Ink.CopyWithNewOpacity(.85f));
            Text(Q, L + 1, Left, Plain(18.f), At, LDBroadcast::Grey, FVector2D(.5, .5));
        }
    }

    // The compact standings at the left edge during play: rank, seat ink, name, wins-losses.
    void PaintStrip(const FContext& P, const LDBrawlHud::FModel& M, FVector2D Size)
    {
        const int32 L = P.Layer + 5;
        const float X = 28.f, Top = float(Size.Y) * .3f, RowH = 30.f;
        Block(P, L, FBox2D(FVector2D(X - 10., Top - 34.), FVector2D(X + 226., Top + RowH * M.Table.Num() + 6.)), LDBroadcast::Ink.CopyWithNewOpacity(.55f));
        Text(P, L + 1, TEXT("战绩  Tab 展开"), Plain(14.f), FVector2D(X, Top - 18.), LDBroadcast::Mute, FVector2D(0., .5));
        for (int32 I = 0; I < M.Table.Num(); ++I)
        {
            const LDBrawlHud::FSide& Row = M.Table[I];
            const double Y = Top + I * RowH + RowH * .5;
            Text(P, L + 1, FString::FromInt(Row.Rank + 1), FigureFont(18.f), FVector2D(X + 8., Y), Row.bLeader ? LDBrawlStyle::Neon : LDBroadcast::Grey,
                FVector2D(.5, .5));
            Block(P, L + 1, FBox2D(FVector2D(X + 22., Y - 8.), FVector2D(X + 26., Y + 8.)), SeatInkOf(Row));
            float NamePx = 17.f;
            Text(P, L + 1, Fitted(Row.Name, 17.f, 128.f, NamePx), Heavy(NamePx), FVector2D(X + 34., Y), Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White,
                FVector2D(0., .5));
            Text(P, L + 1, FString::Printf(TEXT("%d-%d"), Row.Wins, Row.Losses), FigureFont(18.f), FVector2D(X + 214., Y), LDBroadcast::White, FVector2D(1., .5));
        }
    }

    // While the own duel is over and the round is not: the other rings' scores.
    void PaintOthers(const FContext& P, const LDBrawlHud::FModel& M, FVector2D Size)
    {
        if (M.Others.IsEmpty()) { return; }
        const int32 L = P.Layer + 20;
        // Under the duel bar: the bottom of the screen belongs to the classic HUD's own lines.
        const float Cx = float(Size.X) * .5f, Y = 156.f;
        TArray<FString> Parts;
        for (const LDBrawlHud::FDuel& Duel : M.Others)
        {
            Parts.Add(FString::Printf(TEXT("%s %d : %d %s%s"), *Duel.Side[0].Name, Duel.Side[0].KOs, Duel.Side[1].KOs, *Duel.Side[1].Name,
                Duel.bDone ? TEXT("（完）") : TEXT("")));
        }
        const FString Line = TEXT("等另外两场    ") + FString::Join(Parts, TEXT("    "));
        const FVector2D TextSize = Measure(Line, Plain(20.f));
        const FBox2D Box(FVector2D(Cx - TextSize.X * .5 - 24., Y - 22.), FVector2D(Cx + TextSize.X * .5 + 24., Y + 22.));
        FillSlab(P, L, Box, LDBroadcast::Ink.CopyWithNewOpacity(.85f));
        Text(P, L + 1, Line, Plain(20.f), Box.GetCenter(), LDBroadcast::White, FVector2D(.5, .5));
    }

    // ---- the crown ----
    void PaintCrown(const FContext& P, const LDBrawlHud::FModel& M, double Age, double Now, FVector2D Size)
    {
        if (M.Champion.Row == INDEX_NONE) { return; }
        const int32 L = P.Layer + 60;
        const float Cx = float(Size.X) * .5f;
        const double A = Age < 0. ? 10. : Age;
        // The court dims, the sign switches on, the champion steps into its light, then the places.
        Block(P.WithOpacity(LDTween::Progress(A, .4, LDTween::ECurve::EaseOut)), L, FBox2D(FVector2D::ZeroVector, Size), LDBroadcast::Ink.CopyWithNewOpacity(.78f));
        const float SignY = float(Size.Y) * .17f;
        NeonText(P, L + 2, TEXT("淫人王"), 112.f, FVector2D(Cx, SignY), NeonFlicker(A - .3, Now));
        const float Step = LDTween::Progress(A - 1.0, LDMotionTokens::Glide, LDTween::ECurve::Back);
        if (Step <= 0.f) { return; }
        const FContext S = P.WithOpacity(FMath::Min(1.f, Step));
        const float PlateY = float(Size.Y) * .36f, Plate = 150.f;
        const FBox2D PlateBox(FVector2D(Cx - Plate * .5, PlateY - Plate * .5 + (1. - Step) * 30.), FVector2D(Cx + Plate * .5, PlateY + Plate * .5 + (1. - Step) * 30.));
        S.Halo(L + 3, LDUIPaint::EShape::Rounded, PlateBox, 10.f, LDBrawlStyle::Bulb.CopyWithNewOpacity(.4f), 140.f);
        SeatPlate(S, L + 4, PlateBox, M.Champion.Seat);
        Text(S, L + 5, M.Champion.Name, Heavy(56.f), FVector2D(Cx, PlateBox.Max.Y + 44.), M.bSelfChampion ? LDBroadcast::Orange : LDBroadcast::White, FVector2D(.5, .5));
        Text(S, L + 5, M.bSelfChampion ? FString(TEXT("你是这条后街的淫人王")) : FString::Printf(TEXT("%s  ·  %s"), *LDBrawlHud::Record(M.Champion),
            M.Champion.Family.IsEmpty() ? TEXT("真人") : *M.Champion.Family), Plain(22.f), FVector2D(Cx, PlateBox.Max.Y + 92.), LDBroadcast::Grey, FVector2D(.5, .5));
        if (A - 1.0 < LDMotionTokens::Ring * 1.5) { LDFx::Burst(P, L + 5, PlateBox, LDBrawlStyle::Bulb, (A - 1.0) / 1.5, 1.8f); }
        // The final places, one line, under the champion.
        const float Places = LDTween::Progress(A - 1.8, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
        if (Places <= 0.f) { return; }
        const FContext Q = P.WithOpacity(Places);
        const float RowY = float(Size.Y) * .66f;
        const float Each = 230.f;
        const int32 Count = M.Table.Num();
        for (int32 I = 1; I < Count; ++I)
        {
            const LDBrawlHud::FSide& Row = M.Table[I];
            const double X = Cx + (I - 1 - (Count - 2) * .5) * Each;
            const FBox2D Cell(FVector2D(X - Each * .5 + 8., RowY), FVector2D(X + Each * .5 - 8., RowY + 64.));
            Block(Q, L + 6, Cell, Row.bSelf ? LDBroadcast::Raised : LDBroadcast::Panel);
            if (Row.bSelf) { Block(Q, L + 7, FBox2D(Cell.Min, FVector2D(Cell.Max.X, Cell.Min.Y + 3.)), LDBroadcast::Orange); }
            Text(Q, L + 7, FString::FromInt(I + 1), FigureFont(30.f), FVector2D(Cell.Min.X + 22., Cell.GetCenter().Y), LDBroadcast::White, FVector2D(.5, .5));
            SeatPlate(Q, L + 7, FBox2D(FVector2D(Cell.Min.X + 42., Cell.Min.Y + 12.), FVector2D(Cell.Min.X + 82., Cell.Max.Y - 12.)), Row.Seat);
            float Px = 19.f;
            Text(Q, L + 7, Fitted(Row.Name, 19.f, 120.f, Px), Heavy(Px), FVector2D(Cell.Min.X + 92., Cell.GetCenter().Y - 10.),
                Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White, FVector2D(0., .5));
            Text(Q, L + 7, LDBrawlHud::Record(Row), Plain(15.f), FVector2D(Cell.Min.X + 92., Cell.GetCenter().Y + 14.), LDBroadcast::Grey, FVector2D(0., .5));
        }
    }
}

// ---------------------------------------------------------------- read model

FString LDBrawlHud::Record(const FSide& Side)
{
    return FString::Printf(TEXT("%d胜%d负"), Side.Wins, Side.Losses);
}

int32 LDBrawlHud::CeilSeconds(float Seconds)
{
    return FMath::Max(0, FMath::CeilToInt(Seconds - 1e-3f));
}

FString LDBrawlHud::RoundTitle(const FModel& Model)
{
    if (Model.bPlacement) { return Model.bFinal ? FString(TEXT("冠军战")) : FString(TEXT("名次战")); }
    return FString::Printf(TEXT("第 %d / %d 回合"), Model.Round + 1, FMath::Max(1, Model.Rounds - 1));
}

LDBrawlHud::FModel LDBrawlHud::Build(const FInputs& In)
{
    FModel M;
    const FLDBrawlBoardView* View = In.View;
    if (!View || View->Rows.IsEmpty()) { return M; }
    M.Stage = EStage(FMath::Min<int32>(View->Stage, 4) + 1);
    M.Round = View->Round;
    M.Rounds = FMath::Max<int32>(1, View->Rounds);
    M.bPlacement = M.Round + 1 == M.Rounds;
    if (In.bClock && View->StageEndsMs > 0) { M.StageLeft = FMath::Max(0.f, Seconds(View->StageEndsMs - In.NowMs)); }
    const bool bAnyPlayed = View->Rows.ContainsByPredicate([](const FLDBrawlBoardRow& Row) { return Row.Played > 0; });
    auto SideOf = [&](int32 Index)
    {
        FSide Side;
        const FLDBrawlBoardRow& Row = View->Rows[Index];
        Side.Id = Row.Contender;
        Side.Row = Index;
        Side.Name = Row.Name;
        Side.Family = Row.Family;
        Side.Seat = In.SeatOf ? In.SeatOf(Row.Contender) : INDEX_NONE;
        Side.Wins = Row.Wins;
        Side.Losses = FMath::Max(0, int32(Row.Played) - int32(Row.Wins));
        Side.NetKOs = Row.NetKOs;
        Side.Rank = Row.Rank;
        Side.KOs = Row.KOs;
        Side.Life = In.LifeOf ? In.LifeOf(Row.Contender) : -1.f;
        Side.bSelf = Row.Contender == In.Self && In.Self.IsValid();
        Side.bLeader = Row.Rank == 0 && bAnyPlayed && View->Stage != 4;
        Side.bLostLast = Row.bLostLast;
        Side.BeatMask = Row.BeatMask;
        Side.LostMask = Row.LostMask;
        return Side;
    };
    for (int32 I = 0; I < View->Rows.Num(); ++I) { M.Table.Add(SideOf(I)); }
    M.Table.StableSort([](const FSide& A, const FSide& B) { return A.Rank < B.Rank; });
    const int32 Mine = View->Rows.IndexOfByPredicate([&In](const FLDBrawlBoardRow& Row) { return In.Self.IsValid() && Row.Contender == In.Self; });
    M.bSeated = Mine != INDEX_NONE;
    if (M.bSeated)
    {
        const FLDBrawlBoardRow& Row = View->Rows[Mine];
        M.Me = SideOf(Mine);
        if (View->Rows.IsValidIndex(Row.Opponent) && View->Stage != 4)
        {
            M.bHasDuel = true;
            M.Foe = SideOf(Row.Opponent);
            M.Foe.KOs = Row.OpponentKOs;
            M.Target = FMath::Max<int32>(1, Row.Target);
            M.OwnRing = Row.Ring;
            M.bDuelDone = Row.bDuelDone;
            M.bFinal = M.bPlacement && Row.Ring == 0;
            if (View->RingViews.IsValidIndex(Row.Ring) && View->BallCapMs > 0)
            {
                const FLDBrawlBoardRing& Ring = View->RingViews[Row.Ring];
                M.bBallClock = In.bClock;
                M.bBallLive = Ring.Ball == BallLive;
                M.BallCapSec = Seconds(View->BallCapMs);
                M.Ball = Ring.Balls;
                M.LastEnd = Ring.LastEnd;
                if (M.bBallLive && In.bClock) { M.BallSec = FMath::Max(0.f, Seconds(In.NowMs - Ring.BallStartMs)); }
                if ((Ring.Ball == BallReset || Ring.Ball == BallPlacing) && In.bClock && Ring.LiveAtMs > 0) { M.LiveInSec = Seconds(Ring.LiveAtMs - In.NowMs); }
            }
        }
    }
    // The other rings of the round.
    for (int32 I = 0; I < View->Rows.Num(); ++I)
    {
        const FLDBrawlBoardRow& Row = View->Rows[I];
        if (Row.Ring == 255 || int32(Row.Ring) == M.OwnRing || !View->Rows.IsValidIndex(Row.Opponent) || int32(Row.Opponent) < I || View->Stage == 4) { continue; }
        FDuel& Duel = M.Others.AddDefaulted_GetRef();
        Duel.Side[0] = SideOf(I);
        Duel.Side[1] = SideOf(Row.Opponent);
        Duel.Side[1].KOs = Row.OpponentKOs;
        Duel.Ring = Row.Ring;
        Duel.Target = Row.Target;
        Duel.bDone = Row.bDuelDone;
        Duel.bFinal = M.bPlacement && Row.Ring == 0;
    }
    M.Others.Sort([](const FDuel& A, const FDuel& B) { return A.Ring < B.Ring; });
    if (In.bParry)
    {
        M.bParry = true;
        if (In.bClock)
        {
            M.ParryReadyIn = In.ParryReadyAtMs > In.NowMs ? Seconds(In.ParryReadyAtMs - In.NowMs) : 0.f;
            M.bParryOpen = In.ParryUntilMs > In.NowMs;
            M.ActLockIn = In.ActLockUntilMs > In.NowMs ? Seconds(In.ActLockUntilMs - In.NowMs) : 0.f;
        }
    }
    if (View->Rows.IsValidIndex(View->Champion))
    {
        M.Champion = SideOf(View->Champion);
        M.bSelfChampion = M.Champion.bSelf;
    }
    return M;
}

FLDBrawlBoardView LDBrawlHud::PreviewView(const FLDBrawlBoardView& Real, const FGuid& Self, int64 ElapsedMs, int64 NowMs)
{
    FLDBrawlBoardView V = Real;
    const int32 N = V.Rows.Num();
    const int32 Me = V.Rows.IndexOfByPredicate([&Self](const FLDBrawlBoardRow& Row) { return Row.Contender == Self; });
    if (N < 4 || Me == INDEX_NONE) { return V; }
    const double T = double(ElapsedMs % 60000) / 1000.;
    const auto Ms = [NowMs, T](double At) { return NowMs + int64((At - T) * 1000.); };
    TArray<int32> Others;
    for (int32 I = 0; I < N; ++I) { if (I != Me) { Others.Add(I); } }
    const bool bFinalHalf = T >= 30.;
    const int32 Foe = bFinalHalf ? Others[1] : Others[0];
    V.Rounds = FMath::Max<uint8>(V.Rounds, 2);
    V.Round = bFinalHalf ? V.Rounds - 1 : 1;
    V.BallCapMs = V.BallCapMs > 0 ? V.BallCapMs : 30000;
    V.RingViews.SetNum(FMath::Max(3, V.RingViews.Num()));
    for (FLDBrawlBoardRing& Ring : V.RingViews) { Ring = FLDBrawlBoardRing(); }
    // Records: everyone has one duel behind them; the duel replayed here adds a second to me and my first foe after it ends.
    const bool bFirstDone = T >= 18.;
    for (int32 I = 0; I < N; ++I)
    {
        FLDBrawlBoardRow& Row = V.Rows[I];
        Row.Played = 1; Row.Wins = (I % 2 == 0) ? 1 : 0; Row.NetKOs = Row.Wins ? 1 : -1;
        Row.BeatMask = 0; Row.LostMask = 0; Row.KOs = 0; Row.OpponentKOs = 0; Row.bDuelDone = false; Row.bLostLast = !Row.Wins;
        Row.Ring = 255; Row.Opponent = 255; Row.Target = 2;
    }
    V.Rows[Me].Wins = 1; V.Rows[Me].NetKOs = 1; V.Rows[Me].bLostLast = false;
    V.Rows[Others[0]].Wins = 1; V.Rows[Others[0]].NetKOs = 2;
    if (bFirstDone)
    {
        V.Rows[Me].Played = 2; V.Rows[Me].Wins = 2; V.Rows[Me].NetKOs = 2; V.Rows[Me].BeatMask |= 1 << Others[0];
        V.Rows[Others[0]].Played = 2; V.Rows[Others[0]].NetKOs = 1; V.Rows[Others[0]].LostMask |= 1 << Me; V.Rows[Others[0]].bLostLast = true;
    }
    // Rank: wins, then net knock-outs, then seat order.
    TArray<int32> Order;
    for (int32 I = 0; I < N; ++I) { Order.Add(I); }
    Order.StableSort([&V](int32 A, int32 B) { const FLDBrawlBoardRow &X = V.Rows[A], &Y = V.Rows[B]; return X.Wins != Y.Wins ? X.Wins > Y.Wins : X.NetKOs > Y.NetKOs; });
    for (int32 R = 0; R < N; ++R) { V.Rows[Order[R]].Rank = uint8(R); }
    // Pairings: me and my foe in ring 1 (ring 0 in the championship), the rest two by two.
    TArray<int32> Rest = Others;
    Rest.Remove(Foe);
    const auto Pair = [&V](int32 A, int32 B, uint8 Ring) { V.Rows[A].Ring = Ring; V.Rows[B].Ring = Ring; V.Rows[A].Opponent = uint8(B); V.Rows[B].Opponent = uint8(A); };
    Pair(Me, Foe, bFinalHalf ? 0 : 1);
    uint8 NextRing = bFinalHalf ? 1 : 0;
    for (int32 I = 0; I + 1 < Rest.Num(); I += 2) { Pair(Rest[I], Rest[I + 1], NextRing); NextRing = NextRing == 0 ? 2 : NextRing + 1; }
    // The script.
    const double FightAt = bFinalHalf ? 36. : 8.;
    const double Scores[3] = { FightAt + 4., FightAt + (bFinalHalf ? 8. : 7.), FightAt + 10. };
    const bool bMeSecond = bFinalHalf; // in the championship I take both balls
    if (T < 8.) { V.Stage = 1; V.StageEndsMs = Ms(8.); }
    else if (T < 20.) { V.Stage = 2; V.StageEndsMs = 0; }
    else if (T < 30.) { V.Stage = 3; V.StageEndsMs = Ms(30.); }
    else if (T < 36.) { V.Stage = 1; V.StageEndsMs = Ms(36.); }
    else if (T < 46.) { V.Stage = 2; V.StageEndsMs = 0; }
    else { V.Stage = 4; V.StageEndsMs = 0; V.Champion = uint8(Me); }
    if (V.Stage == 2)
    {
        int32 Mine = 0, His = 0, Balls = 1;
        double LastScore = FightAt;
        for (int32 K = 0; K < 3; ++K)
        {
            if (T < Scores[K]) { break; }
            const bool bMine = K != 1 || bMeSecond;
            (bMine ? Mine : His) += 1; ++Balls; LastScore = Scores[K];
            V.RingViews[V.Rows[Me].Ring].LastEnd = 1;
            V.RingViews[V.Rows[Me].Ring].LastScorerSide = bMine ? 0 : 1;
        }
        V.Rows[Me].KOs = uint8(Mine); V.Rows[Me].OpponentKOs = uint8(His);
        V.Rows[Foe].KOs = uint8(His); V.Rows[Foe].OpponentKOs = uint8(Mine);
        const bool bDone = Mine >= 2;
        V.Rows[Me].bDuelDone = bDone; V.Rows[Foe].bDuelDone = bDone;
        FLDBrawlBoardRing& Ring = V.RingViews[V.Rows[Me].Ring];
        Ring.Balls = uint8(FMath::Min(Balls, 3));
        const double LiveAt = LastScore + (LastScore == FightAt ? 1. : 2.);
        if (bDone) { Ring.Ball = 4; }
        else if (T < LiveAt) { Ring.Ball = LastScore == FightAt ? BallPlacing : BallReset; Ring.LiveAtMs = Ms(LiveAt); }
        else { Ring.Ball = BallLive; Ring.BallStartMs = Ms(LiveAt); }
    }
    return V;
}

// ---------------------------------------------------------------- moments

double LDBrawlHud::MomentSeconds(EMoment Moment)
{
    switch (Moment)
    {
    case EMoment::Reveal: return 3.4;
    case EMoment::FinalIntro: return 4.2;
    case EMoment::BallLive: return 1.0;
    case EMoment::ScoreFor: case EMoment::ScoreAgainst: return 1.5;
    case EMoment::DuelWon: return 2.6;
    case EMoment::DuelLost: return 2.2;
    default: return 0.;
    }
}

ELDAudioCue LDBrawlHud::MomentCue(EMoment Moment)
{
    switch (Moment)
    {
    case EMoment::Reveal: return ELDAudioCue::BrawlReveal;
    case EMoment::FinalIntro: return ELDAudioCue::BrawlFinalIntro;
    case EMoment::BallLive: return ELDAudioCue::BrawlBell;
    case EMoment::ScoreFor: return ELDAudioCue::BrawlScoreFor;
    case EMoment::ScoreAgainst: return ELDAudioCue::BrawlScoreAgainst;
    case EMoment::DuelWon: return ELDAudioCue::BrawlDuelWon;
    case EMoment::DuelLost: return ELDAudioCue::BrawlDuelLost;
    case EMoment::Table: return ELDAudioCue::UIScoreboard;
    case EMoment::Champion: return ELDAudioCue::BrawlChampion;
    case EMoment::Crowned: return ELDAudioCue::BrawlCrowned;
    default: return ELDAudioCue::None;
    }
}

void LDBrawlHud::FMoments::Reset()
{
    *this = FMoments();
}

void LDBrawlHud::FMoments::Start(EMoment Moment, double Now, TArray<ELDAudioCue>& OutCues)
{
    At[int32(Moment)] = Now;
    if (MomentSeconds(Moment) > 0.) { Latest = Moment; }
    const ELDAudioCue Cue = MomentCue(Moment);
    if (Cue != ELDAudioCue::None) { OutCues.Add(Cue); }
}

LDBrawlHud::EMoment LDBrawlHud::FMoments::Current(double Now) const
{
    if (Latest == EMoment::None) { return EMoment::None; }
    const double Age = Now - At[int32(Latest)];
    return Age >= 0. && Age <= MomentSeconds(Latest) ? Latest : EMoment::None;
}

void LDBrawlHud::FMoments::Observe(const FModel& M, double Now, TArray<ELDAudioCue>& OutCues)
{
    if (M.Stage == EStage::Hidden) { if (bSeen) { Reset(); } return; }
    const bool bFirst = !bSeen;
    bSeen = true;
    // The next opponent steps up once per round's pick window (also on the first look: joining shows who is next).
    if (M.Stage == EStage::Pick && M.bHasDuel && (M.Round != Round || Stage != EStage::Pick))
    {
        if (M.Round != Round) { Start(M.bFinal ? EMoment::FinalIntro : EMoment::Reveal, Now, OutCues); }
    }
    const bool bSameDuel = !bFirst && M.bHasDuel && M.Round == Round && M.Foe.Id == Foe;
    if (bSameDuel)
    {
        const bool bMine = M.Me.KOs > MyKOs, bTheirs = M.Foe.KOs > FoeKOs;
        if (bMine) { Scorer = 0; } else if (bTheirs) { Scorer = 1; }
        if (M.bDuelDone && !bDone) { Start(M.Me.KOs > M.Foe.KOs ? EMoment::DuelWon : EMoment::DuelLost, Now, OutCues); }
        else if (bMine) { Start(EMoment::ScoreFor, Now, OutCues); }
        else if (bTheirs) { Start(EMoment::ScoreAgainst, Now, OutCues); }
    }
    // The ball going live: from the ring's clock when the board carries it, else when the round's fight begins.
    if (!bFirst && M.Stage == EStage::Fight && M.bHasDuel && !M.bDuelDone)
    {
        if (M.bBallClock)
        {
            if (M.bBallLive && !bLive) { Start(EMoment::BallLive, Now, OutCues); LastTick = 0; }
            if (!M.bBallLive && M.LiveInSec > 0.f)
            {
                const int32 Tick = CeilSeconds(M.LiveInSec);
                // The knock's own sting covers the reset's first second: no tick on top of it.
                const auto Fresh = [this, Now](EMoment Moment) { const double A = Age(Moment, Now); return A >= 0. && A < .6; };
                const bool bQuiet = Fresh(EMoment::ScoreFor) || Fresh(EMoment::ScoreAgainst);
                if (Tick >= 1 && Tick <= 3 && Tick != LastTick) { LastTick = Tick; if (!bQuiet) { OutCues.Add(ELDAudioCue::CountdownTick); } }
            }
        }
        else if (Stage == EStage::Pick) { Start(EMoment::BallLive, Now, OutCues); }
    }
    if (!bFirst && M.Stage == EStage::Settle && Stage != EStage::Settle) { Start(EMoment::Table, Now, OutCues); }
    if (M.Stage == EStage::Over && Stage != EStage::Over && M.Champion.Row != INDEX_NONE)
    {
        Start(M.bSelfChampion ? EMoment::Champion : EMoment::Crowned, Now, OutCues);
    }
    // The F slot. A window that closes into the act lock was a whiff; one that closes without it (given the lock a moment
    // to arrive) caught something, whose own sound (SelfParry, from the CardParry effect) already plays in the world.
    if (M.bParry)
    {
        if (!bFirst)
        {
            if (bParryWasOpen && !M.bParryOpen) { ParryClosedAt = Now; }
            if (ParryClosedAt >= 0. && M.ActLockIn > 0.f) { ParryClosedAt = -1.; ParryWhiffAt = Now; OutCues.Add(ELDAudioCue::LockoutOn); }
            else if (ParryClosedAt >= 0. && Now - ParryClosedAt >= .15) { ParryClosedAt = -1.; ParryCaughtAt = Now; }
            if (ParryWasIn > 0.f && M.ParryReadyIn <= 0.f) { ParryReadyAt = Now; OutCues.Add(ELDAudioCue::UISlotReady); }
        }
        if (M.ParryReadyIn > ParryWasIn + .5f) { ParryTotal = FMath::Max(1.f, M.ParryReadyIn); }
        bParryWasOpen = M.bParryOpen;
        ParryWasIn = M.ParryReadyIn;
    }
    Stage = M.Stage;
    Round = M.Round;
    Foe = M.bHasDuel ? M.Foe.Id : FGuid();
    MyKOs = M.Me.KOs;
    FoeKOs = M.Foe.KOs;
    bDone = M.bDuelDone;
    bLive = M.bBallLive;
    Ball = M.Ball;
}

// ---------------------------------------------------------------- paint

void LDBrawlHud::Paint(const LDUIPaint::FContext& P, const FModel& M, const FMoments& Moments, double Now, bool bTableHeld)
{
    if (M.Stage == EStage::Hidden) { return; }
    const FVector2D Size(P.Geometry.GetLocalSize());
    const float Cx = float(Size.X) * .5f;
    if (M.Stage == EStage::Over)
    {
        const double Age = Moments.Age(M.bSelfChampion ? EMoment::Champion : EMoment::Crowned, Now);
        PaintCrown(P, M, Age, Now, Size);
        return;
    }
    const bool bTable = bTableHeld || M.Stage == EStage::Settle || M.Stage == EStage::Waiting;
    if (M.bHasDuel) { PaintDuelBar(P, M, Moments, Now, Cx); }
    if (!bTable) { PaintStrip(P, M, Size); }
    if (M.Stage == EStage::Fight && M.bDuelDone) { PaintOthers(P, M, Size); }
    if (M.Stage == EStage::Pick && M.bHasDuel)
    {
        const EMoment Kind = M.bFinal ? EMoment::FinalIntro : EMoment::Reveal;
        PaintReveal(P, M, Moments.Age(Kind, Now), M.bFinal, Size);
    }
    if (bTable) { PaintTable(P, M, bTableHeld ? -1. : Moments.Age(EMoment::Table, Now), Size); }
    if (M.Stage == EStage::Fight || M.Stage == EStage::Settle) { PaintCallout(P, M, Moments, Now, Size); }
    if (M.bParry && (M.Stage == EStage::Pick || M.Stage == EStage::Fight)) { PaintParry(P, M, Moments, Now, Size); }
}

FString LDBrawlHud::LobbyRuleLine()
{
    return TEXT("六人循环斗牛 · 先拿 2 次击倒赢一场");
}

void LDBrawlHud::PaintLobbySign(const LDUIPaint::FContext& P, double OnAge, double Now)
{
    if (OnAge < 0.) { return; }
    const FVector2D Size(P.Geometry.GetLocalSize());
    const FVector2D At(Size.X * .79, Size.Y * .3);
    const float Lit = NeonFlicker(OnAge, Now);
    const FBox2D Word = NeonText(P, P.Layer + 1, TEXT("淫人王"), 88.f, At, Lit);
    const float Words = LDTween::Progress(OnAge - .5, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
    const FContext W = P.WithOpacity(Words);
    const FVector2D Line(At.X, Word.Max.Y + 22.);
    FillSlab(W, P.Layer, FBox2D(FVector2D(Line.X - 230., Line.Y - 17.), FVector2D(Line.X + 230., Line.Y + 17.)), LDBroadcast::Ink.CopyWithNewOpacity(.8f));
    Text(W, P.Layer + 1, TEXT("五场循环赛 · 第一对第二打冠军战 · 约 10 分钟"), Plain(18.f), Line, LDBroadcast::White, FVector2D(.5, .5));
}
