#include "UI/LDBrawlHud.h"
#include "Character/LDBrawlPortraits.h"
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
    // FLDBrawlBoardRing::LastEnd values the painting treats apart (Ruling words them all).
    constexpr int32 EndCapTie = 3, EndRingOut = 8, EndBothDown = 9;
    constexpr uint8 BallLive = 3, BallDone = 4, BallFinish = 5;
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
        SeatPlate(P, Layer + 1, PlateBox, Side.Seat, Side.Bust.Get());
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
        const float Top = 18.f, H = 92.f, CentreW = 236.f, SideW = 440.f;
        const FBox2D Centre(FVector2D(Cx - CentreW * .5, Top), FVector2D(Cx + CentreW * .5, Top + H));
        Block(P, L, Centre, LDBroadcast::Ink.CopyWithNewOpacity(.94f));
        Rule(P, L + 1, Centre.Min, FVector2D(Centre.Max.X, Centre.Min.Y), M.bFinal ? LDBrawlStyle::Neon : LDBroadcast::White, 2.f);
        const double ForAge = Moments.Age(LDBrawlHud::EMoment::ScoreFor, Now);
        const double AgainstAge = Moments.Age(LDBrawlHud::EMoment::ScoreAgainst, Now);
        const double WonAge = Moments.Age(LDBrawlHud::EMoment::DuelWon, Now);
        const double LostAge = Moments.Age(LDBrawlHud::EMoment::DuelLost, Now);
        PaintFighter(P, L, M.Me, FBox2D(FVector2D(Centre.Min.X - SideW - 6., Top + 6.), FVector2D(Centre.Min.X - 6., Top + 70.)), true, Now, AgainstAge);
        PaintFighter(P, L, M.Foe, FBox2D(FVector2D(Centre.Max.X + 6., Top + 6.), FVector2D(Centre.Max.X + SideW + 6., Top + 70.)), false, Now, ForAge);
        // The round over the score.
        Text(P, L + 2, LDBrawlHud::RoundTitle(M), Plain(15.f), FVector2D(Cx, Top + 6.), M.bFinal ? LDBrawlStyle::Neon : LDBroadcast::Grey,
            FVector2D(.5, 0.));
        if (M.Stage == LDBrawlHud::EStage::Pick)
        {
            // The pick window: its countdown stands where the score will.
            const int32 Left = LDBrawlHud::CeilSeconds(M.StageLeft);
            const bool bLate = M.StageLeft >= 0.f && M.StageLeft <= 5.f;
            if (M.bWaitingForLoad)
            {
                Text(P, L + 2, TEXT("等待加载"), Heavy(24.f), FVector2D(Cx, Top + 54.), LDBroadcast::Orange, FVector2D(.5, .5));
                return;
            }
            Text(P, L + 2, TEXT("选牌"), Heavy(18.f), FVector2D(Cx - 14., Top + 54.), LDBroadcast::White, FVector2D(1., .5));
            Text(P, L + 2, M.StageLeft >= 0.f ? FString::FromInt(Left) : FString(TEXT("—")), FigureFont(40.f), FVector2D(Cx - 4., Top + 54.),
                bLate ? LDBroadcast::LiveRed : LDBroadcast::Orange, FVector2D(0., .5));
            return;
        }
        // The score, knocked when it changes.
        const double Knock = FMath::Max(ForAge >= 0. ? 1. - LDTween::Progress(ForAge, LDMotionTokens::Roll, LDTween::ECurve::EaseOut) : 0.,
            AgainstAge >= 0. ? 1. - LDTween::Progress(AgainstAge, LDMotionTokens::Roll, LDTween::ECurve::EaseOut) : 0.);
        const float Px = 44.f + FMath::RoundToFloat(float(Knock) * 6.f) * 2.f;
        Text(P, L + 2, FString::FromInt(M.Me.KOs), FigureFont(Px), FVector2D(Cx - 16., Top + 50.), LDBroadcast::White, FVector2D(1., .5));
        Text(P, L + 2, TEXT(":"), FigureFont(36.f), FVector2D(Cx, Top + 48.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(P, L + 2, FString::FromInt(M.Foe.KOs), FigureFont(Px), FVector2D(Cx + 16., Top + 50.), LDBroadcast::White, FVector2D(0., .5));
        PaintPips(P, L + 3, FVector2D(Cx - 12., Top + H - 18.), M.Target, M.Me.KOs, M.bWatched ? SeatInkOf(M.Me) : LDBroadcast::Orange, false,
            Moments.LastScorer() == 0 ? FMath::Max(ForAge, WonAge) : -1.);
        PaintPips(P, L + 3, FVector2D(Cx + 12., Top + H - 18.), M.Target, M.Foe.KOs, SeatInkOf(M.Foe), true,
            Moments.LastScorer() == 1 ? FMath::Max(AgainstAge, LostAge) : -1.);
        if (ForAge >= 0. && ForAge < LDMotionTokens::Sheen) { LDFx::Sheen(P, L + 4, Centre, ForAge, LDBroadcast::Orange.CopyWithNewOpacity(.6f)); }
        // The edge's clock under the centre: when the rails drop, then how long the ring still shrinks. A ball has no time limit.
        if (M.bBallClock && M.bBallLive && !M.bDuelDone && M.Edge != LDBrawlHud::EEdge::None)
        {
            const bool bUp = M.Edge == LDBrawlHud::EEdge::RailsUp, bShrunk = M.Edge == LDBrawlHud::EEdge::Shrunk;
            const bool bHot = !bUp || M.EdgeLeft <= 5.f;
            const FBox2D Clock(FVector2D(Cx - 84., Top + H + 4.), FVector2D(Cx + 84., Top + H + 34.));
            Block(P, L, Clock, bUp ? LDBroadcast::Ink.CopyWithNewOpacity(.85f) : LDBroadcast::LiveRed);
            const double Fill = Clock.GetSize().X * FMath::Clamp(M.EdgeLeft / FMath::Max(1.f, M.EdgeSpan), 0.f, 1.f);
            Block(P, L + 1, FBox2D(FVector2D(Clock.Min.X, Clock.Max.Y - 3.), FVector2D(Clock.Min.X + Fill, Clock.Max.Y)),
                bUp ? bHot ? LDBroadcast::LiveRed : LDBroadcast::White.CopyWithNewOpacity(.6f) : LDBroadcast::White);
            const FString Label = bUp ? TEXT("落栏") : bShrunk ? TEXT("圈缩到底了") : TEXT("缩圈");
            Text(P, L + 2, Label, Heavy(18.f), bShrunk ? Clock.GetCenter() : FVector2D(Clock.Min.X + 12., Clock.GetCenter().Y - 1.),
                LDBroadcast::White, FVector2D(bShrunk ? .5 : 0., .5));
            if (!bShrunk)
            {
                Text(P, L + 2, FString::FromInt(LDBrawlHud::CeilSeconds(M.EdgeLeft)), FigureFont(25.f), FVector2D(Clock.Max.X - 12., Clock.GetCenter().Y - 1.),
                    bUp && bHot ? LDBroadcast::LiveRed : LDBroadcast::White, FVector2D(1., .5));
            }
        }
        else if (M.bDuelDone && !M.bWatched)
        {
            const bool bWon = M.Outcome == LDBrawlHud::EOutcome::Won, bDrawn = M.Outcome == LDBrawlHud::EOutcome::Drawn;
            const FBox2D Tag(FVector2D(Cx - 70., Top + H + 4.), FVector2D(Cx + 70., Top + H + 30.));
            FillSlab(P, L, Tag, bWon ? LDBroadcast::Orange : LDBroadcast::Raised);
            Text(P, L + 1, bWon ? TEXT("这一场赢了") : bDrawn ? TEXT("这一场平了") : TEXT("这一场输了"), Heavy(17.f), Tag.GetCenter(),
                bWon ? LDBroadcast::Ink : bDrawn ? LDBroadcast::White : LDBroadcast::Grey, FVector2D(.5, .5));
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
        // Both fighters stand half-length on the band and over its edge; without their pictures, their plates do.
        const bool bBusts = M.Me.Bust.IsValid() && M.Foe.Bust.IsValid();
        const float BustH = 310.f, Plate = bBusts ? BustH * LDBrawlPortraits::Wide / LDBrawlPortraits::Tall : 128.f;
        const double LeftX = FMath::Lerp(-Plate * 2., double(Cx - 96. - Plate), double(Meet));
        const double RightX = FMath::Lerp(double(Size.X) + Plate, double(Cx + 96.), double(Meet));
        if (bBusts)
        {
            const auto Stand = [&](const LDBrawlHud::FSide& Side, double X)
            {
                const FBox2D Back(FVector2D(X, Band.Min.Y + 2.), FVector2D(X + Plate, Band.Max.Y - 2.));
                if (Side.Seat >= 0) { FillSlab(Q, L + 1, Back, LDBroadcast::SeatInk(uint8(Side.Seat)).CopyWithNewOpacity(.38f)); }
                const FBox2D Bust(FVector2D(X, Band.Max.Y - 1. - BustH), FVector2D(X + Plate, Band.Max.Y - 1.));
                Q.PicturePolygon(L + 2, {Bust.Min, FVector2D(Bust.Max.X, Bust.Min.Y), Bust.Max, FVector2D(Bust.Min.X, Bust.Max.Y)}, Bust, Side.Bust.Get());
            };
            Stand(M.Me, LeftX);
            Stand(M.Foe, RightX);
        }
        else
        {
            SeatPlate(Q, L + 2, FBox2D(FVector2D(LeftX, Cy - Plate * .5), FVector2D(LeftX + Plate, Cy + Plate * .5)), M.Me.Seat, M.Me.Bust.Get());
            SeatPlate(Q, L + 2, FBox2D(FVector2D(RightX, Cy - Plate * .5), FVector2D(RightX + Plate, Cy + Plate * .5)), M.Foe.Seat, M.Foe.Bust.Get());
        }
        const float Words = LDTween::Progress(Age - .2, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
        const FContext W = Q.WithOpacity(Words);
        const double Lift = (1. - Words) * 14.;
        // Header line.
        if (bFinal) { NeonText(W, L + 3, TEXT("冠军战"), 40.f, FVector2D(Cx, Cy - BandH * .5 + 30.), NeonFlicker(Age - .2, Age)); }
        else { Text(W, L + 3, TEXT("下一个对手"), Heavy(22.f), FVector2D(Cx, Cy - BandH * .5 + 26.), LDBroadcast::Grey, FVector2D(.5, .5)); }
        // Both names on the outer sides of their plates, his the bigger one.
        const float Room = float(Size.X) * .5f - 96.f - Plate - 60.f;
        float NamePx = 72.f, OwnPx = 52.f;
        const FString Name = Fitted(M.Foe.Name, 72.f, Room, NamePx), OwnName = Fitted(M.Me.Name, 52.f, Room, OwnPx);
        Text(W, L + 3, Name, Heavy(NamePx), FVector2D(RightX + Plate + 24., Cy - 12. + Lift), LDBroadcast::White, FVector2D(0., .5));
        FString Sub = M.Foe.Family.IsEmpty() ? FString(TEXT("真人")) : M.Foe.Family;
        Sub += TEXT("  ·  ") + LDBrawlHud::Record(M.Foe);
        Text(W, L + 3, Sub, Plain(22.f), FVector2D(RightX + Plate + 26., Cy + 42. + Lift), LDBroadcast::Grey, FVector2D(0., .5));
        Text(W, L + 3, OwnName, Heavy(OwnPx), FVector2D(LeftX - 24., Cy - 12. + Lift), LDBroadcast::Orange, FVector2D(1., .5));
        Text(W, L + 3, LDBrawlHud::Record(M.Me), Plain(22.f), FVector2D(LeftX - 26., Cy + 42. + Lift), LDBroadcast::Grey, FVector2D(1., .5));
        // VS stamp.
        const float Stamp = LDTween::Progress(Age - .26, LDMotionTokens::Land, LDTween::ECurve::EaseOut);
        if (Stamp > 0.f)
        {
            const float Px = FMath::RoundToFloat(FMath::Lerp(64.f * LDMotionTokens::StampScale, 64.f, Stamp) / 2.f) * 2.f;
            const FBox2D VS(FVector2D(Cx - 52., Cy - 42.), FVector2D(Cx + 52., Cy + 42.));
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
        Block(P, L + 1, KeyBox, bReady ? LDBroadcast::Orange : LDBroadcast::Raised);
        if (M.ActLockIn > 0.f)
        {
            // The recovery runs out to the left, on the key band and round the face: hands back when it is gone.
            const float Left = Moments.ActLockShare();
            Block(P, L + 1, FBox2D(KeyBox.Min, FVector2D(KeyBox.Min.X + S * Left, KeyBox.Max.Y)), LDBroadcast::LiveRed);
            Frame(P, L + 4, Face, LDBroadcast::LiveRed, 2.f);
        }
        Text(P, L + 2, M.ActLockIn > 0.f ? FString(TEXT("收招")) : FString(TEXT("F 架招")), Plain(13.f), KeyBox.GetCenter(),
            bReady ? LDBroadcast::Ink : LDBroadcast::White, FVector2D(.5, .5));
        if (M.bParryOpen) { Frame(P, L + 4, Face.ExpandBy(2.), LDBroadcast::White, 3.f); }
        const double Refused = Moments.ParryRefusedAge(Now);
        if (!M.bParryOpen && Refused >= 0. && Refused < .35)
        {
            Frame(P.WithOpacity(1.f - LDTween::Progress(Refused, .35, LDTween::ECurve::EaseIn)), L + 4, Face.ExpandBy(2.), LDBroadcast::LiveRed, 3.f);
        }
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

    // One line on an ink slab, centred on At.
    void PaintNote(const FContext& P, int32 L, const FString& Line, const FVector2D& At, const FLinearColor& Ink)
    {
        const FVector2D Half(Measure(Line, Plain(20.f)).X * .5 + 20., 18.);
        FillSlab(P, L, FBox2D(At - Half, At + Half), LDBroadcast::Ink.CopyWithNewOpacity(.85f));
        Text(P, L + 1, Line, Plain(20.f), At, Ink, FVector2D(.5, .5));
    }

    // Under a decided duel: the figures, and how the last ball was ruled when it was no knockout. The record waits for the
    // settle, where the server has entered the round.
    FString DuelLine(const LDBrawlHud::FModel& M)
    {
        const FString Ruled = LDBrawlHud::Ruling(M, M.Outcome == LDBrawlHud::EOutcome::Won ? 0 : 1);
        return FString::Printf(TEXT("%d : %d"), M.Me.KOs, M.Foe.KOs) + (Ruled.IsEmpty() ? FString() : TEXT("  ·  ") + Ruled);
    }

    void PaintCallout(const FContext& P, const LDBrawlHud::FModel& M, const LDBrawlHud::FMoments& Moments, double Now, FVector2D Size)
    {
        using LDBrawlHud::EMoment;
        const EMoment Kind = Moments.Current(Now);
        const double Age = Moments.Age(Kind, Now);
        const double Span = LDBrawlHud::MomentSeconds(Kind);
        // High over the ring: the bodies the word is about stand and fall round the middle of the picture.
        const float Cx = float(Size.X) * .5f, Cy = float(Size.Y) * (M.Stage == LDBrawlHud::EStage::Settle ? .2f : .23f);
        const int32 L = P.Layer + 40;
        FString Word, Sub;
        FLinearColor Slab = LDBroadcast::Ink, Ink = LDBroadcast::White, Edge = LDBroadcast::White;
        float Px = 64.f;
        switch (Kind)
        {
        case EMoment::BallLive:
            Word = M.bBallClock ? M.bFinal && M.Ball == 0 ? TEXT("冠军战") : TEXT("开打") : TEXT("上擂台");
            Sub = M.bBallClock && M.Ball > 0 ? FString::Printf(TEXT("第 %d 球"), M.Ball + 1) : FString();
            // The round's last duel starts with its rails down.
            if (M.Edge == LDBrawlHud::EEdge::Shrinking || M.Edge == LDBrawlHud::EEdge::Shrunk) { Sub = TEXT("只剩这一场，栏杆已经落了，出圈就输"); }
            break;
        case EMoment::RailsDown:
            Word = TEXT("栏杆落了");
            Sub = TEXT("圈在缩，出圈就输");
            Edge = LDBroadcast::LiveRed; Px = 48.f;
            break;
        case EMoment::ScoreFor:
            Sub = LDBrawlHud::Ruling(M, 0);
            Word = M.LastEnd <= 1 ? TEXT("击倒") : TEXT("拿下一球");
            if (M.LastEnd == EndRingOut) { Swap(Word, Sub); }
            else if (Sub.IsEmpty() && M.LastEnd <= 1) { Sub = TEXT("拿下一球"); }
            Slab = LDBroadcast::Orange; Ink = LDBroadcast::Ink; Edge = LDBroadcast::White;
            break;
        case EMoment::ScoreAgainst:
            Sub = LDBrawlHud::Ruling(M, 1);
            Word = M.LastEnd <= 1 ? TEXT("被击倒") : TEXT("丢了一球");
            if (M.LastEnd == EndRingOut) { Swap(Word, Sub); }
            else if (Sub.IsEmpty() && M.LastEnd <= 1) { Sub = TEXT("丢了一球"); }
            Slab = LDBroadcast::Panel; Ink = LDBroadcast::Grey; Edge = LDBroadcast::LiveRed;
            break;
        case EMoment::BallTied:
            Word = TEXT("这一球平了");
            Sub = LDBrawlHud::Ruling(M, INDEX_NONE);
            Px = 56.f;
            break;
        case EMoment::DuelDrawn:
            Word = TEXT("这一场平了");
            Sub = DuelLine(M);
            Px = 60.f;
            break;
        case EMoment::DuelWon:
            Word = M.bFinal ? TEXT("冠军战赢了") : TEXT("赢下这一场");
            Sub = DuelLine(M);
            Slab = LDBroadcast::Orange; Ink = LDBroadcast::Ink; Px = 72.f;
            break;
        case EMoment::DuelLost:
            Word = TEXT("这一场输了");
            Sub = DuelLine(M);
            Slab = LDBroadcast::Panel; Ink = LDBroadcast::Grey; Edge = LDBroadcast::Mute; Px = 60.f;
            break;
        default: break;
        }
        // Someone else's duel: the names say who it went to, in the chrome's own ink.
        if (M.bWatched && Kind != EMoment::BallLive && Kind != EMoment::RailsDown && !Word.IsEmpty())
        {
            const bool bFirst = Kind == EMoment::ScoreFor || Kind == EMoment::DuelWon, bOver = Kind == EMoment::DuelWon || Kind == EMoment::DuelLost;
            const LDBrawlHud::FSide& Taker = bFirst ? M.Me : M.Foe;
            Slab = LDBroadcast::Ink; Ink = LDBroadcast::White; Edge = SeatInkOf(Taker); Px = 48.f;
            Sub.Reset();
            if (bOver) { Word = Taker.Name + (M.bFinal ? TEXT(" 赢下冠军战") : TEXT(" 赢了")); Sub = FString::Printf(TEXT("%d : %d"), M.Me.KOs, M.Foe.KOs); }
            else if (Kind == EMoment::ScoreFor || Kind == EMoment::ScoreAgainst) { Word = Taker.Name + TEXT(" 拿下一球"); }
            else { Edge = LDBroadcast::White; }
        }
        // The ball countdown is its own big figure (3, 2, 1) before 开打.
        if (M.bBallClock && !M.bBallLive && M.LiveInSec > 0.f && M.LiveInSec <= 3.f && !M.bDuelDone && M.Stage == LDBrawlHud::EStage::Fight)
        {
            const int32 N = FMath::Max(1, LDBrawlHud::CeilSeconds(M.LiveInSec));
            const float Within = float(N) - M.LiveInSec; // 0 at the tick, toward 1
            const float Fig = FMath::RoundToFloat(FMath::Lerp(150.f, 120.f, LDTween::Ease(LDTween::ECurve::EaseOut, Within * 3.f)) / 4.f) * 4.f;
            Text(P.WithOpacity(1.f - Within * .6f), L, FString::FromInt(N), FigureFont(Fig), FVector2D(Cx, Cy), LDBroadcast::White, FVector2D(.5, .5));
            // The callout gives way to the figure after a second, too soon to read a ruling: it stays under the countdown.
            const FString Ruled = M.Ball > 0 && !M.bWatched ? LDBrawlHud::Ruling(M, Moments.LastScorer()) : FString();
            if (!Ruled.IsEmpty()) { PaintNote(P, L, Ruled, FVector2D(Cx, Cy + 104.), LDBroadcast::White); }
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
        const float RowH = 54.f, Cx = float(Size.X) * .5f;
        const float In = Age < 0. ? 1.f : LDTween::Progress(Age, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
        const FContext Q = P.WithOpacity(In);
        const FBox2D Box = LDBrawlHud::TableBox(M.Table.Num(), Size).ShiftBy(FVector2D(0., (1. - In) * 24.));
        Q.Panel(L, Box, true);
        const bool bOver = M.Stage == LDBrawlHud::EStage::Over;
        const FString Title = bOver ? FString(TEXT("最终名次")) : M.Stage == LDBrawlHud::EStage::Settle
            ? FString::Printf(TEXT("%s 结束"), *LDBrawlHud::RoundTitle(M)) : FString(TEXT("循环赛战绩"));
        Text(Q, L + 1, Title, Heavy(26.f), FVector2D(Box.Min.X + 28., Box.Min.Y + 36.), LDBroadcast::White, FVector2D(0., .5));
        Text(Q, L + 1, TEXT("胜"), Plain(16.f), FVector2D(Box.Max.X - 246., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(Q, L + 1, TEXT("平"), Plain(16.f), FVector2D(Box.Max.X - 196., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(Q, L + 1, TEXT("负"), Plain(16.f), FVector2D(Box.Max.X - 146., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(Q, L + 1, TEXT("净击倒"), Plain(16.f), FVector2D(Box.Max.X - 70., Box.Min.Y + 38.), LDBroadcast::Grey, FVector2D(.5, .5));
        for (int32 I = 0; I < M.Table.Num(); ++I)
        {
            const LDBrawlHud::FSide& Row = M.Table[I];
            const float RowIn = Age < 0. ? 1.f : LDTween::Progress(Age - .08 - I * LDMotionTokens::StaggerStep, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
            const FContext R = Q.WithOpacity(RowIn);
            // The settle opens on the standings the round was paired by, then each row rolls to its new place.
            const bool bRolls = Age >= 0. && M.Stage == LDBrawlHud::EStage::Settle && !M.bPlacement;
            const float Roll = bRolls ? LDTween::Progress(Age - .9, .5, LDTween::ECurve::EaseOut) : 1.f;
            const int32 Moved = bRolls ? Row.WasRank - Row.Rank : 0;
            const double Y = Box.Min.Y + 66. + FMath::Lerp(double(bRolls ? Row.WasRank : I), double(I), double(Roll)) * RowH + (1. - RowIn) * 10.;
            const FBox2D Line(FVector2D(Box.Min.X + 14., Y), FVector2D(Box.Max.X - 14., Y + RowH - 6.));
            if (Row.bSelf)
            {
                Block(R, L + 1, Line, LDBroadcast::Raised);
                Block(R, L + 2, FBox2D(Line.Min, FVector2D(Line.Min.X + 4., Line.Max.Y)), LDBroadcast::Orange);
            }
            const bool bTop = (bOver && I == 0) || Row.bLeader;
            if (Moved != 0 && Roll > .5f)
            {
                Text(R, L + 3, FString::Printf(TEXT("%s%d"), Moved > 0 ? TEXT("▲") : TEXT("▼"), FMath::Abs(Moved)), Plain(14.f), FVector2D(Line.Min.X - 8., Line.GetCenter().Y),
                    Moved > 0 ? LDBroadcast::Orange : LDBroadcast::Grey, FVector2D(1., .5));
            }
            Text(R, L + 3, FString::FromInt((Roll > .5f ? Row.Rank : Row.WasRank) + 1), FigureFont(30.f), FVector2D(Line.Min.X + 30., Line.GetCenter().Y),
                bTop ? LDBrawlStyle::Neon : LDBroadcast::White, FVector2D(.5, .5));
            SeatPlate(R, L + 3, FBox2D(FVector2D(Line.Min.X + 58., Line.Min.Y + 4.), FVector2D(Line.Min.X + 98., Line.Max.Y - 4.)), Row.Seat, Row.Bust.Get());
            float NamePx = 22.f;
            const FString RowName = Fitted(Row.Name, 22.f, 150.f, NamePx);
            const FBox2D NameBox = Text(R, L + 3, RowName, Heavy(NamePx), FVector2D(Line.Min.X + 114., Line.GetCenter().Y),
                Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White, FVector2D(0., .5));
            if (!Row.Family.IsEmpty())
            {
                Text(R, L + 3, Row.Family, Plain(16.f), FVector2D(NameBox.Max.X + 12., Line.GetCenter().Y + 2.), LDBroadcast::Grey, FVector2D(0., .5));
            }
            if (bTop) { NeonText(R, L + 4, bOver ? TEXT("淫人王") : TEXT("王"), 20.f, FVector2D(Line.Max.X - 345., Line.GetCenter().Y), .95f); }
            // The round-robin results as five marks: filled for a win, framed for a loss, then a dash for each draw.
            // The placement round shows its own duel's score instead.
            const bool bPlaced = M.bPlacement && M.Stage == LDBrawlHud::EStage::Settle && Row.FoeRow != INDEX_NONE;
            if (bPlaced)
            {
                Text(R, L + 3, FString::Printf(TEXT("%s  %d : %d"), Row.Ring == 0 ? TEXT("冠军战") : TEXT("名次战"), Row.KOs, Row.FoeKOs), Heavy(20.f),
                    FVector2D(Line.Max.X - 262., Line.GetCenter().Y), Row.Ring == 0 ? LDBrawlStyle::Neon : LDBroadcast::White, FVector2D(1., .5));
            }
            int32 Mark = bPlaced ? 6 : 0;
            for (int32 Other = 0; Other < 8 && Mark < 6; ++Other)
            {
                const bool bWon = (Row.BeatMask >> Other & 1) != 0, bLost = (Row.LostMask >> Other & 1) != 0;
                if (!bWon && !bLost) { continue; }
                const FBox2D Dot(FVector2D(Line.Max.X - 320. + Mark * 14., Line.GetCenter().Y - 5.), FVector2D(Line.Max.X - 310. + Mark * 14., Line.GetCenter().Y + 5.));
                if (bWon) { Block(R, L + 3, Dot, Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White); }
                else { Frame(R, L + 3, Dot, LDBroadcast::Mute, 2.f); }
                ++Mark;
            }
            for (int32 Drawn = 0; Drawn < Row.Draws && Mark < 6; ++Drawn, ++Mark)
            {
                Block(R, L + 3, FBox2D(FVector2D(Line.Max.X - 320. + Mark * 14., Line.GetCenter().Y - 1.5), FVector2D(Line.Max.X - 310. + Mark * 14., Line.GetCenter().Y + 1.5)),
                    LDBroadcast::Grey);
            }
            Text(R, L + 3, FString::FromInt(Row.Wins), FigureFont(26.f), FVector2D(Line.Max.X - 232., Line.GetCenter().Y), LDBroadcast::White, FVector2D(.5, .5));
            Text(R, L + 3, FString::FromInt(Row.Draws), FigureFont(26.f), FVector2D(Line.Max.X - 182., Line.GetCenter().Y), LDBroadcast::Grey, FVector2D(.5, .5));
            Text(R, L + 3, FString::FromInt(Row.Losses), FigureFont(26.f), FVector2D(Line.Max.X - 132., Line.GetCenter().Y), LDBroadcast::Grey, FVector2D(.5, .5));
            Text(R, L + 3, Row.NetKOs == 0 ? FString(TEXT("0")) : FString::Printf(TEXT("%+d"), Row.NetKOs), FigureFont(24.f), FVector2D(Line.Max.X - 56., Line.GetCenter().Y),
                Row.NetKOs > 0 ? LDBroadcast::White : LDBroadcast::Grey, FVector2D(.5, .5));
        }
        if (!bOver && M.Stage == LDBrawlHud::EStage::Settle && M.StageLeft >= 0.f)
        {
            // Under the panel, clear of the column heads: how the own duel was ruled when it took a ruling, and what comes next.
            FString Line = FString::Printf(TEXT("%d 秒后%s"), LDBrawlHud::CeilSeconds(M.StageLeft),
                M.bPlacement ? TEXT("加冕") : M.Round + 2 == M.Rounds ? TEXT("进名次战") : TEXT("进下一回合"));
            const FString Ruled = M.bHasDuel && M.bDuelDone ? LDBrawlHud::Ruling(M, M.Outcome == LDBrawlHud::EOutcome::Won ? 0 : 1) : FString();
            if (!Ruled.IsEmpty()) { Line = FString::Printf(TEXT("你 %d : %d %s，%s    %s"), M.Me.KOs, M.Foe.KOs, *M.Foe.Name, *Ruled, *Line); }
            PaintNote(Q, L, Line, FVector2D(Cx, Box.Max.Y + 28.), LDBroadcast::White);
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
            // With a draw the record needs its 平 at the row's end, so the name gives it room.
            const double RecordX = Row.Draws > 0 ? X + 180. : X + 214.;
            if (Row.Draws > 0) { Text(P, L + 1, FString::Printf(TEXT("%d平"), Row.Draws), Plain(14.f), FVector2D(X + 214., Y), LDBroadcast::Grey, FVector2D(1., .5)); }
            Text(P, L + 1, Fitted(Row.Name, 17.f, Row.Draws > 0 ? 96.f : 128.f, NamePx), Heavy(NamePx), FVector2D(X + 34., Y), Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White,
                FVector2D(0., .5));
            Text(P, L + 1, FString::Printf(TEXT("%d-%d"), Row.Wins, Row.Losses), FigureFont(18.f), FVector2D(RecordX, Y), LDBroadcast::White, FVector2D(1., .5));
        }
    }

    // While the own duel is over and the round is not: the other rings' scores.
    void PaintOthers(const FContext& P, const LDBrawlHud::FModel& M, FVector2D Size, bool bWatching)
    {
        if (M.Others.IsEmpty()) { return; }
        const int32 L = P.Layer + 20;
        // Under the duel bar: the bottom of the screen belongs to the classic HUD's own lines.
        const float Cx = float(Size.X) * .5f, Y = 170.f;
        TArray<FString> Parts;
        for (const LDBrawlHud::FDuel& Duel : M.Others)
        {
            Parts.Add(FString::Printf(TEXT("%s %d : %d %s%s"), *Duel.Side[0].Name, Duel.Side[0].KOs, Duel.Side[1].KOs, *Duel.Side[1].Name,
                !Duel.bDone ? TEXT("") : Duel.bDrawn ? TEXT("（平）") : TEXT("（完）")));
        }
        int32 Left = 0;
        for (const LDBrawlHud::FDuel& Duel : M.Others) { Left += Duel.bDone ? 0 : 1; }
        FString Line = (M.bFinalWaiting ? FString(TEXT("名次战打完就轮到你    ")) : Left > 0 ? FString::Printf(TEXT("还有 %d 场在打    "), Left) : FString())
            + FString::Join(Parts, TEXT("    "));
        if (bWatching && M.OpenDuels > 1) { Line += TEXT("    ←  →  换一场看"); }
        const FVector2D TextSize = Measure(Line, Plain(20.f));
        const FBox2D Box(FVector2D(Cx - TextSize.X * .5 - 24., Y - 22.), FVector2D(Cx + TextSize.X * .5 + 24., Y + 22.));
        FillSlab(P, L, Box, LDBroadcast::Ink.CopyWithNewOpacity(.85f));
        Text(P, L + 1, Line, Plain(20.f), Box.GetCenter(), LDBroadcast::White, FVector2D(.5, .5));
    }

    // ---- the championship's card while it waits ----
    void PaintFinalCard(const FContext& P, const LDBrawlHud::FModel& M, double Now, FVector2D Size)
    {
        const int32 L = P.Layer + 24;
        const FBox2D Card = LDBrawlHud::FinalCardBox(Size);
        P.Panel(L, Card, true);
        Rule(P, L + 1, Card.Min, FVector2D(Card.Max.X, Card.Min.Y), LDBrawlStyle::Neon, 3.f);
        // The two finalists over the left two thirds; the opponent's build (ULDUIRoot) beside them.
        const double Left = Card.Min.X + 28., Right = Card.Max.X - 500., Cx = (Left + Right) * .5, Mid = Card.Min.Y + 104.;
        constexpr double Plate = 92.;
        const FBox2D Mine(FVector2D(Left, Mid - Plate * .5), FVector2D(Left + Plate, Mid + Plate * .5));
        const FBox2D His(FVector2D(Right - Plate, Mid - Plate * .5), FVector2D(Right, Mid + Plate * .5));
        SeatPlate(P, L + 2, Mine, M.Me.Seat, M.Me.Bust.Get());
        SeatPlate(P, L + 2, His, M.Foe.Seat, M.Foe.Bust.Get());
        const float Room = float(Cx - 70. - Mine.Max.X - 18.);
        float MyPx = 34.f, HisPx = 34.f;
        const FString MyName = Fitted(M.Me.Name, 34.f, Room, MyPx), HisName = Fitted(M.Foe.Name, 34.f, Room, HisPx);
        Text(P, L + 2, MyName, Heavy(MyPx), FVector2D(Mine.Max.X + 18., Mid - 16.), LDBroadcast::Orange, FVector2D(0., .5));
        Text(P, L + 2, LDBrawlHud::Record(M.Me), Plain(19.f), FVector2D(Mine.Max.X + 18., Mid + 20.), LDBroadcast::Grey, FVector2D(0., .5));
        Text(P, L + 2, HisName, Heavy(HisPx), FVector2D(His.Min.X - 18., Mid - 16.), LDBroadcast::White, FVector2D(1., .5));
        const FString Family = M.Foe.Family.IsEmpty() ? FString() : M.Foe.Family + TEXT("  ·  ");
        Text(P, L + 2, Family + LDBrawlHud::Record(M.Foe), Plain(19.f), FVector2D(His.Min.X - 18., Mid + 20.), LDBroadcast::Grey, FVector2D(1., .5));
        NeonText(P, L + 3, TEXT("冠军战"), 34.f, FVector2D(Cx, Card.Min.Y + 30.), NeonFlicker(10., Now));
        Text(P, L + 2, TEXT("VS"), FigureFont(36.f), FVector2D(Cx, Mid), LDBrawlStyle::NeonCore, FVector2D(.5, .5));
        FString Foot = FString::Printf(TEXT("先拿 %d 次击倒"), M.Target);
        if (M.Me.KOs > 0) { Foot += TEXT("  ·  你是榜首，带 1 次领先"); } else if (M.Foe.KOs > 0) { Foot += TEXT("  ·  他是榜首，带 1 次领先"); }
        if (M.Me.LostTo(M.Foe)) { Foot += TEXT("  ·  循环赛里他赢过你"); } else if (M.Me.Beat(M.Foe)) { Foot += TEXT("  ·  循环赛里你赢过他"); }
        Text(P, L + 2, Foot, Plain(18.f), FVector2D(Cx, Card.Max.Y - 24.), LDBroadcast::White, FVector2D(.5, .5));
        Block(P, L + 1, FBox2D(FVector2D(Right + 24., Card.Min.Y + 20.), FVector2D(Right + 26., Card.Max.Y - 20.)), LDBroadcast::White.CopyWithNewOpacity(.15f));
    }

    // ---- the crown ----
    // The champion dances in the ring itself (ALDPlayerController's crown camera): the sign over them, the name under them.
    void PaintCrown(const FContext& P, const LDBrawlHud::FModel& M, double Age, double Now, FVector2D Size)
    {
        if (M.Champion.Row == INDEX_NONE) { return; }
        const int32 L = P.Layer + 60;
        const float Cx = float(Size.X) * .5f;
        const double A = Age < 0. ? 10. : Age;
        // Ink above and below only: the court stays lit behind the champion.
        const FContext Shade = P.WithOpacity(LDTween::Progress(A, .4, LDTween::ECurve::EaseOut));
        for (int32 Step = 0; Step < 6; ++Step)
        {
            const double H = Size.Y * .045;
            Block(Shade, L, FBox2D(FVector2D(0., Step * H), FVector2D(Size.X, (Step + 1) * H)), LDBroadcast::Ink.CopyWithNewOpacity(.7f * (1.f - Step / 6.f)));
            Block(Shade, L, FBox2D(FVector2D(0., Size.Y - (Step + 1) * H), FVector2D(Size.X, Size.Y - Step * H)), LDBroadcast::Ink.CopyWithNewOpacity(.85f * (1.f - Step / 6.f)));
        }
        NeonText(P, L + 2, TEXT("淫人王"), 112.f, FVector2D(Cx, Size.Y * .12), NeonFlicker(A - .3, Now));
        const float Step = LDTween::Progress(A - 1.0, LDMotionTokens::Glide, LDTween::ECurve::Back);
        if (Step <= 0.f) { return; }
        const FContext S = P.WithOpacity(FMath::Min(1.f, Step));
        const float Y = float(Size.Y) * .765f, Plate = 84.f;
        const FVector2D NameSize = Measure(M.Champion.Name, Heavy(60.f));
        FString Under = LDBrawlHud::Record(M.Champion);
        if (M.Champion.FoeRow != INDEX_NONE) { Under += FString::Printf(TEXT("  ·  冠军战 %d : %d"), M.Champion.KOs, M.Champion.FoeKOs); }
        const double Half = (FMath::Max(NameSize.X, Measure(Under, Plain(20.f)).X) + Plate + 28.) * .5 + 36.;
        const FBox2D Slab(FVector2D(Cx - Half, Y - 54. + (1. - Step) * 30.), FVector2D(Cx + Half, Y + 54. + (1. - Step) * 30.));
        S.Halo(L + 3, LDUIPaint::EShape::Rounded, Slab, 10.f, LDBrawlStyle::Bulb.CopyWithNewOpacity(.35f), 110.f);
        FillSlab(S, L + 4, Slab, LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        Rule(S, L + 5, FVector2D(Slab.Min.X, Slab.Max.Y), Slab.Max, LDBrawlStyle::Neon, 3.f);
        const FVector2D PlateAt(Slab.Min.X + 36., Slab.GetCenter().Y - Plate * .5);
        SeatPlate(S, L + 5, FBox2D(PlateAt, PlateAt + FVector2D(Plate, Plate)), M.Champion.Seat, M.Champion.Bust.Get());
        Text(S, L + 5, M.Champion.Name, Heavy(60.f), FVector2D(PlateAt.X + Plate + 28., Slab.GetCenter().Y - 12.), M.bSelfChampion ? LDBroadcast::Orange : LDBroadcast::White, FVector2D(0., .5));
        Text(S, L + 5, Under, Plain(20.f), FVector2D(PlateAt.X + Plate + 28., Slab.GetCenter().Y + 34.), LDBroadcast::Grey, FVector2D(0., .5));
        if (A - 1.0 < LDMotionTokens::Ring * 1.5) { LDFx::Burst(P, L + 6, Slab, LDBrawlStyle::Bulb, (A - 1.0) / 1.5, 1.4f); }
    }

    // ---- the results: the six places beside the champion ----
    void PaintResults(const FContext& P, const LDBrawlHud::FModel& M, double Age, FVector2D Size)
    {
        if (Age < 0.) { return; }
        const int32 L = P.Layer + 70;
        const float In = LDTween::Progress(Age, LDMotionTokens::Enter * 1.5, LDTween::ECurve::EaseOut);
        const FContext Q = P.WithOpacity(In);
        const FBox2D Box = LDBrawlHud::ResultsBox(M.Table.Num(), Size).ShiftBy(FVector2D((1. - In) * 60., 0.));
        Q.Panel(L, Box, true);
        const double HeadY = Box.Min.Y + 34.;
        Text(Q, L + 1, TEXT("最终名次"), Heavy(26.f), FVector2D(Box.Min.X + 28., HeadY), LDBroadcast::White, FVector2D(0., .5));
        const double MarksX = Box.Max.X - 372., ScoreX = Box.Max.X - 150., NetX = Box.Max.X - 54.;
        Text(Q, L + 1, TEXT("循环赛五场"), Plain(15.f), FVector2D(MarksX, HeadY + 2.), LDBroadcast::Grey, FVector2D(0., .5));
        Text(Q, L + 1, TEXT("名次战"), Plain(15.f), FVector2D(ScoreX, HeadY + 2.), LDBroadcast::Grey, FVector2D(.5, .5));
        Text(Q, L + 1, TEXT("净击倒"), Plain(15.f), FVector2D(NetX, HeadY + 2.), LDBroadcast::Grey, FVector2D(.5, .5));
        constexpr double RowH = 74.;
        for (int32 I = 0; I < M.Table.Num(); ++I)
        {
            const LDBrawlHud::FSide& Row = M.Table[I];
            // Last place first, the champion's line last.
            const float RowIn = LDTween::Progress(Age - .15 - (M.Table.Num() - 1 - I) * .09, LDMotionTokens::Enter, LDTween::ECurve::EaseOut);
            const FContext R = Q.WithOpacity(RowIn);
            const double Y = Box.Min.Y + 62. + I * RowH;
            const FBox2D Line(FVector2D(Box.Min.X + 14. + (1. - RowIn) * 24., Y), FVector2D(Box.Max.X - 14., Y + RowH - 6.));
            Block(R, L + 1, Line, Row.bSelf ? LDBroadcast::Raised : LDBroadcast::White.CopyWithNewOpacity(.03f));
            if (Row.bSelf || I == 0) { Block(R, L + 2, FBox2D(Line.Min, FVector2D(Line.Min.X + 4., Line.Max.Y)), Row.bSelf ? LDBroadcast::Orange : LDBrawlStyle::Neon); }
            const double Mid = Line.GetCenter().Y;
            Text(R, L + 3, FString::FromInt(I + 1), FigureFont(38.f), FVector2D(Line.Min.X + 34., Mid), I == 0 ? LDBrawlStyle::Neon : LDBroadcast::White, FVector2D(.5, .5));
            SeatPlate(R, L + 3, FBox2D(FVector2D(Line.Min.X + 64., Mid - 25.), FVector2D(Line.Min.X + 114., Mid + 25.)), Row.Seat, Row.Bust.Get());
            float Px = 24.f;
            Text(R, L + 3, Fitted(Row.Name, 24.f, FMath::Max(60.f, float(MarksX - Line.Min.X) - 142.f), Px), Heavy(Px), FVector2D(Line.Min.X + 130., Mid - 12.), Row.bSelf ? LDBroadcast::Orange : LDBroadcast::White, FVector2D(0., .5));
            const FString Won = LDBrawlHud::Record(Row);
            Text(R, L + 3, Won, Plain(16.f), FVector2D(Line.Min.X + 130., Mid + 16.), LDBroadcast::Grey, FVector2D(0., .5));
            if (Row.LadderTo > 0)
            {
                const FString Place = FString::Printf(TEXT("后街第 %d"), Row.LadderTo);
                const double PlaceX = Line.Min.X + 130. + Measure(Won, Plain(16.f)).X + 14.;
                Text(R, L + 3, Place, Plain(16.f), FVector2D(PlaceX, Mid + 16.), LDBroadcast::White, FVector2D(0., .5));
                if (const FString Move = LDBrawlHud::LadderMove(Row); !Move.IsEmpty())
                {
                    Text(R, L + 3, Move, Heavy(16.f), FVector2D(PlaceX + Measure(Place, Plain(16.f)).X + 6., Mid + 16.),
                        Row.LadderTo < Row.LadderFrom ? LDBroadcast::Orange : LDBroadcast::Grey, FVector2D(0., .5));
                }
            }
            // Each round-robin duel against the opponent whose ink it wears: filled won, framed lost, a bar drawn.
            int32 Mark = 0;
            for (const LDBrawlHud::FSide& Other : M.Table)
            {
                if (Other.Row == Row.Row) { continue; }
                const FBox2D Dot(FVector2D(MarksX + Mark * 30., Mid - 11.), FVector2D(MarksX + Mark * 30. + 22., Mid + 11.));
                const FLinearColor Ink = SeatInkOf(Other);
                if (Row.Beat(Other)) { Block(R, L + 3, Dot, Ink); }
                else if (Row.LostTo(Other)) { Frame(R, L + 3, Dot, Ink.CopyWithNewOpacity(.55f), 2.f); }
                else { Block(R, L + 3, FBox2D(FVector2D(Dot.Min.X, Mid - 2.), FVector2D(Dot.Max.X, Mid + 2.)), Ink.CopyWithNewOpacity(.7f)); }
                ++Mark;
            }
            if (Row.FoeRow != INDEX_NONE)
            {
                Text(R, L + 3, FString::Printf(TEXT("%d : %d"), Row.KOs, Row.FoeKOs), FigureFont(26.f), FVector2D(ScoreX, Mid), LDBroadcast::White, FVector2D(.5, .5));
            }
            Text(R, L + 3, Row.NetKOs == 0 ? FString(TEXT("0")) : FString::Printf(TEXT("%+d"), Row.NetKOs), FigureFont(24.f), FVector2D(NetX, Mid), Row.NetKOs > 0 ? LDBroadcast::White : LDBroadcast::Grey, FVector2D(.5, .5));
        }
    }

    // 架住 over the body that caught the blow.
    void PaintParryWord(const FContext& P, const LDBrawlHud::FModel& M)
    {
        if (M.ParryWordAge < 0.f || M.ParryWordAge > .9f) { return; }
        const int32 L = P.Layer + 45;
        const float Stamp = LDTween::Progress(M.ParryWordAge, LDMotionTokens::Land, LDTween::ECurve::EaseOut);
        const FContext Q = P.WithOpacity(FMath::Min(1.f, Stamp * 3.f) * (1.f - LDTween::Progress(M.ParryWordAge - .6, .3, LDTween::ECurve::EaseIn)));
        const float Px = FMath::RoundToFloat(FMath::Lerp(84.f, 52.f, Stamp) / 2.f) * 2.f;
        const FVector2D Word = Measure(TEXT("架住"), Heavy(Px));
        const FBox2D Box(M.ParryWordAt - Word * .5 - FVector2D(18., 4.), M.ParryWordAt + Word * .5 + FVector2D(18., 4.));
        Q.Halo(L, LDUIPaint::EShape::Rounded, Box, 8.f, LDBrawlStyle::Bulb.CopyWithNewOpacity(.55f), 60.f);
        FillSlab(Q, L + 1, Box, LDBrawlStyle::Bulb);
        Text(Q, L + 2, TEXT("架住"), Heavy(Px), Box.GetCenter(), LDBroadcast::Ink, FVector2D(.5, .5));
        if (M.ParryWordAge < LDMotionTokens::Ring) { LDFx::Burst(P, L + 2, Box, LDBroadcast::White, M.ParryWordAge, 1.6f); }
    }

    // 破绽 over the opponent for as long as it stands open: the moment to go in.
    void PaintOpenWord(const FContext& P, const LDBrawlHud::FModel& M)
    {
        if (M.OpenWordAge < 0.f) { return; }
        const int32 L = P.Layer + 44;
        const float Stamp = LDTween::Progress(M.OpenWordAge, LDMotionTokens::Land, LDTween::ECurve::EaseOut);
        const float Px = FMath::RoundToFloat(FMath::Lerp(60.f, 36.f, Stamp) / 2.f) * 2.f;
        const FVector2D Word = Measure(TEXT("破绽"), Heavy(Px));
        const FBox2D Box(M.OpenWordAt - Word * .5 - FVector2D(14., 2.), M.OpenWordAt + Word * .5 + FVector2D(14., 2.));
        const FContext Q = P.WithOpacity(FMath::Min(1.f, Stamp * 3.f));
        FillSlab(Q, L, Box, LDBroadcast::Orange);
        Text(Q, L + 1, TEXT("破绽"), Heavy(Px), Box.GetCenter(), LDBroadcast::Ink, FVector2D(.5, .5));
        if (M.OpenWordAge < LDMotionTokens::Ring) { LDFx::Burst(P, L + 1, Box, LDBroadcast::Orange, M.OpenWordAge, 1.3f); }
    }
}

// ---------------------------------------------------------------- read model

FString LDBrawlHud::Record(const FSide& Side)
{
    return Side.Draws > 0 ? FString::Printf(TEXT("%d胜%d平%d负"), Side.Wins, Side.Draws, Side.Losses) : FString::Printf(TEXT("%d胜%d负"), Side.Wins, Side.Losses);
}

FString LDBrawlHud::LadderMove(const FSide& Side)
{
    if (Side.LadderFrom <= 0 || Side.LadderTo <= 0 || Side.LadderFrom == Side.LadderTo) { return FString(); }
    return FString::Printf(TEXT("%s%d"), Side.LadderTo < Side.LadderFrom ? TEXT("▲") : TEXT("▼"), FMath::Abs(Side.LadderFrom - Side.LadderTo));
}

FString LDBrawlHud::Ruling(const FModel& M, int32 Side)
{
    const bool bMine = Side == 0;
    // FLDBrawlBoardRing::LastEnd. 3, 6 and 9 have no side; the others name the one the ball (or the title) went to.
    switch (M.LastEnd)
    {
    case EndBothDown: return TEXT("两人同时倒下，这一球重打");
    case EndCapTie: return TEXT("时间到，血量一样，这一球重打");
    case 6: return TEXT("又打平，伤害也一样，算平局");
    default: break;
    }
    if (Side != 0 && Side != 1) { return FString(); }
    switch (M.LastEnd)
    {
    case 2: return bMine ? TEXT("时间到，你剩的血多") : TEXT("时间到，他剩的血多");
    case 4: return bMine ? TEXT("对手离场") : TEXT("你离场了");
    case 5: return bMine ? TEXT("又打平，这一场你的伤害多") : TEXT("又打平，这一场他的伤害多");
    case 10: return bMine ? TEXT("又打平，你的击倒多") : TEXT("又打平，他的击倒多");
    case 7: return bMine ? TEXT("又打平，伤害也一样，你名次高") : TEXT("又打平，伤害也一样，他名次高");
    case EndRingOut: return bMine ? TEXT("他出圈了") : TEXT("你出圈了");
    default: return FString();
    }
}

FBox2D LDBrawlHud::TableBox(int32 Rows, const FVector2D& Size)
{
    const double W = 760., H = 74. + 54. * Rows, Top = FMath::Max(150., Size.Y * .5 - H * .5);
    return FBox2D(FVector2D(Size.X * .5 - W * .5, Top), FVector2D(Size.X * .5 + W * .5, Top + H));
}

FBox2D LDBrawlHud::ResultsBox(int32 Rows, const FVector2D& Size)
{
    const double W = FMath::Min(760., Size.X * .42), H = 70. + 74. * Rows, Top = FMath::Max(130., Size.Y * .46 - H * .5);
    return FBox2D(FVector2D(Size.X - W - 36., Top), FVector2D(Size.X - 36., Top + H));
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

namespace
{
    // The ball of ring Index on M: its clock, count and last ruling.
    void ReadRing(const LDBrawlHud::FInputs& In, int32 Index, LDBrawlHud::FModel& M)
    {
        const FLDBrawlBoardView* View = In.View;
        if (!View->RingViews.IsValidIndex(Index) || View->BallCapMs <= 0) { return; }
        const FLDBrawlBoardRing& Ring = View->RingViews[Index];
        M.bBallClock = In.bClock;
        M.bBallLive = Ring.Ball == BallLive;
        M.BallCapSec = Seconds(View->BallCapMs);
        M.Ball = Ring.Balls;
        M.LastEnd = Ring.LastEnd;
        if (M.bBallLive && In.bClock) { M.BallSec = FMath::Max(0.f, Seconds(In.NowMs - Ring.BallStartMs)); }
        if (M.bBallLive && In.bClock && Ring.RailDropAtMs > 0)
        {
            const int64 Since = In.NowMs - Ring.RailDropAtMs;
            M.Edge = Since < 0 ? LDBrawlHud::EEdge::RailsUp : Since < View->ShrinkMs ? LDBrawlHud::EEdge::Shrinking : LDBrawlHud::EEdge::Shrunk;
            M.EdgeSpan = Seconds(Since < 0 ? View->RailDropMs : View->ShrinkMs);
            M.EdgeLeft = Since < 0 ? Seconds(-Since) : FMath::Max(0.f, Seconds(View->ShrinkMs - Since));
        }
        if ((Ring.Ball == BallReset || Ring.Ball == BallPlacing) && In.bClock && Ring.LiveAtMs > 0) { M.LiveInSec = Seconds(Ring.LiveAtMs - In.NowMs); }
    }
}

LDBrawlHud::FModel LDBrawlHud::BuildWatched(const FInputs& In)
{
    FModel M;
    if (!In.View || !In.WatchFocus.IsValid() || In.View->Stage != 2) { return M; }
    const int32 Focus = In.View->Rows.IndexOfByPredicate([&In](const FLDBrawlBoardRow& Row) { return Row.Contender == In.WatchFocus; });
    if (Focus == INDEX_NONE || !In.View->Rows.IsValidIndex(In.View->Rows[Focus].Opponent)) { return M; }
    // Seen from the lower row, so the sides keep their places whichever of the two is followed.
    FInputs Seen = In;
    Seen.Self = In.View->Rows[FMath::Min<int32>(Focus, In.View->Rows[Focus].Opponent)].Contender;
    Seen.bParry = false;
    M = Build(Seen);
    M.bWatched = true;
    M.bFinalWaiting = false;
    // Neither side is the player's.
    M.Me.bSelf = false;
    for (FSide& Row : M.Table) { Row.bSelf = Row.Id == In.Self && In.Self.IsValid(); }
    return M;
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
    // The result of a row's duel this round. A draw and a title given to the higher standing leave the figures undecided.
    auto OutcomeOf = [&](int32 Index)
    {
        const FLDBrawlBoardRow& Row = View->Rows[Index];
        if (!Row.bDuelDone || !View->Rows.IsValidIndex(Row.Opponent)) { return EOutcome::None; }
        const int32 End = View->RingViews.IsValidIndex(Row.Ring) ? View->RingViews[Row.Ring].LastEnd : 0;
        if (End == 7)
        {
            const bool bPaired = In.PairedRanks.Num() == View->Rows.Num();
            const uint8 Own = bPaired ? In.PairedRanks[Index] : Row.Rank, Other = bPaired ? In.PairedRanks[Row.Opponent] : View->Rows[Row.Opponent].Rank;
            return Own < Other ? EOutcome::Won : EOutcome::Lost;
        }
        if (End == 6 || Row.KOs == Row.OpponentKOs) { return EOutcome::Drawn; }
        return Row.KOs > Row.OpponentKOs ? EOutcome::Won : EOutcome::Lost;
    };
    // The closed match pairs nobody: the placement round's scores stay as last seen.
    const auto PlacedOf = [&](int32 Index) { return View->Stage == 4 && In.Placed.Num() == View->Rows.Num() ? &In.Placed[Index] : nullptr; };
    // The records and the ranks are the server's: it enters a round as its settle starts (FLDBrawlTournament::TallyRound).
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
        Side.Bust = In.BustOf ? In.BustOf(Side.Seat) : nullptr;
        Side.Wins = Row.Wins;
        Side.Losses = FMath::CountBits(uint32(Row.LostMask));
        Side.Draws = FMath::Max(0, int32(Row.Played) - Side.Wins - Side.Losses);
        Side.NetKOs = Row.NetKOs;
        Side.Rank = Row.Rank;
        Side.KOs = Row.KOs;
        Side.FoeRow = View->Rows.IsValidIndex(Row.Opponent) ? int32(Row.Opponent) : INDEX_NONE;
        Side.FoeKOs = Row.OpponentKOs;
        Side.Ring = Row.Ring == 255 ? INDEX_NONE : int32(Row.Ring);
        if (const FInputs::FPlaced* Placed = Side.FoeRow == INDEX_NONE ? PlacedOf(Index) : nullptr; Placed && Placed->Foe != INDEX_NONE)
        {
            Side.KOs = Placed->KOs; Side.FoeRow = Placed->Foe; Side.FoeKOs = Placed->FoeKOs; Side.Ring = Placed->Ring;
        }
        if (In.Ladder.IsValidIndex(Index)) { Side.LadderFrom = In.Ladder[Index].X; Side.LadderTo = In.Ladder[Index].Y; }
        Side.WasRank = In.PairedRanks.IsValidIndex(Index) ? int32(In.PairedRanks[Index]) : Row.Rank;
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
            M.Outcome = OutcomeOf(Mine);
            M.bFinal = M.bPlacement && Row.Ring == 0;
            ReadRing(In, Row.Ring, M);
            M.bFinalWaiting = M.bFinal && M.Stage == EStage::Fight && !M.bDuelDone && View->RingViews.IsValidIndex(0) && View->RingViews[0].Ball == 0;
        }
    }
    M.bWaitingForLoad = View->bWaitingForLoad;
    if (M.Stage == EStage::Fight)
    {
        for (const FLDBrawlBoardRing& Ring : View->RingViews) { M.OpenDuels += Ring.Ball != 0 && Ring.Ball != BallDone ? 1 : 0; }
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
        Duel.bDrawn = OutcomeOf(I) == EOutcome::Drawn;
        Duel.bFinal = M.bPlacement && Row.Ring == 0;
    }
    M.Others.Sort([](const FDuel& A, const FDuel& B) { return A.Ring < B.Ring; });
    if (In.bParry)
    {
        M.bParry = true;
        M.ParryRefusals = In.ParryRefusals;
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
    if (N != 6 || Me == INDEX_NONE) { return V; }
    const double T = double(ElapsedMs % 60000) / 1000.;
    // Even minutes are won by knockouts and duel damage; odd ones show the rulings nobody scored (a draw, a title by standing).
    const bool bTies = (ElapsedMs / 60000) % 2 == 1;
    const auto Ms = [NowMs, T](double At) { return NowMs + int64((At - T) * 1000.); };
    TArray<int32> Others;
    for (int32 I = 0; I < N; ++I) { if (I != Me) { Others.Add(I); } }
    const bool bFinalHalf = T >= 30.;
    const int32 Foe = bFinalHalf ? Others[1] : Others[0];
    V.Rounds = 6;
    V.Round = bFinalHalf ? 5 : 1;
    V.Champion = 255;
    V.BallCapMs = V.BallCapMs > 0 ? V.BallCapMs : 35000;
    V.RailDropMs = 18000;
    V.ShrinkMs = 17000;
    V.RingViews.Reset();
    V.RingViews.SetNum(3);
    for (FLDBrawlBoardRow& Row : V.Rows)
    {
        Row.Played = 0; Row.Wins = 0; Row.NetKOs = 0; Row.BeatMask = 0; Row.LostMask = 0; Row.KOs = 0; Row.OpponentKOs = 0;
        Row.bDuelDone = false; Row.bLostLast = false; Row.Target = 2;
    }
    // Entered results, as TallyRound leaves them: the round before, and from its settle on the round the script plays (whose
    // knockouts Play counts while that round is on the board).
    const auto Enter = [&V](int32 Winner, int32 Loser, bool bDraw, int32 Net)
    {
        FLDBrawlBoardRow &W = V.Rows[Winner], &L = V.Rows[Loser];
        ++W.Played; ++L.Played;
        if (bDraw) { return; }
        ++W.Wins; W.NetKOs += int8(Net); L.NetKOs -= int8(Net);
        W.BeatMask |= uint8(1u << Loser); L.LostMask |= uint8(1u << Winner);
    };
    Enter(Me, Others[4], false, 2);
    Enter(Others[0], Others[2], false, 1);
    Enter(Others[1], Others[3], false, 2);
    if (T >= 20.)
    {
        Enter(Me, Others[0], bTies, bFinalHalf ? 2 : 0);
        Enter(Others[1], Others[2], false, bFinalHalf ? 1 : 0);
        Enter(Others[3], Others[4], true, 0);
    }
    const auto RankRows = [&V, N]()
    {
        TArray<int32> Order;
        for (int32 I = 0; I < N; ++I) { Order.Add(I); }
        Order.StableSort([&V](int32 A, int32 B) { const FLDBrawlBoardRow &X = V.Rows[A], &Y = V.Rows[B]; return X.Wins != Y.Wins ? X.Wins > Y.Wins : X.NetKOs > Y.NetKOs; });
        for (int32 R = 0; R < N; ++R) { V.Rows[Order[R]].Rank = uint8(R); }
    };
    // Pairings: me and my foe in ring 1 (ring 0 in the championship), the rest two by two.
    TArray<int32> Rest = Others;
    Rest.Remove(Foe);
    const auto Pair = [&V](int32 A, int32 B, uint8 Ring) { V.Rows[A].Ring = Ring; V.Rows[B].Ring = Ring; V.Rows[A].Opponent = uint8(B); V.Rows[B].Opponent = uint8(A); };
    Pair(Me, Foe, bFinalHalf ? 0 : 1);
    Pair(Rest[0], Rest[1], bFinalHalf ? 1 : 0);
    Pair(Rest[2], Rest[3], 2);
    const double FightAt = bFinalHalf ? 36. : 8.;
    if (T < 8.) { V.Stage = 1; V.StageEndsMs = Ms(8.); }
    else if (T < 20.) { V.Stage = 2; V.StageEndsMs = 0; }
    else if (T < 30.) { V.Stage = 3; V.StageEndsMs = Ms(30.); }
    else if (T < 36.) { V.Stage = 1; V.StageEndsMs = Ms(36.); }
    else if (T < 46.) { V.Stage = 2; V.StageEndsMs = 0; }
    else { V.Stage = 4; V.StageEndsMs = 0; V.Champion = uint8(Me); }
    if (V.Stage != 2 && V.Stage != 3) { RankRows(); return V; }
    // A ball of the script: when it ends, how (FLDBrawlBoardRing::LastEnd), who scored it (0 the first side, 1, 255 nobody)
    // and whether it decides the duel.
    struct FBall { double At; uint8 End; uint8 Side; bool bLast; };
    const auto Play = [&](int32 A, int32 B, TArrayView<const FBall> Balls)
    {
        FLDBrawlBoardRow &X = V.Rows[A], &Y = V.Rows[B];
        FLDBrawlBoardRing& Ring = V.RingViews[X.Ring];
        double Last = FightAt;
        bool bDone = false;
        for (const FBall& Ball : Balls)
        {
            if (T < Ball.At) { break; }
            ++Ring.Balls; Ring.LastEnd = Ball.End; Ring.LastScorerSide = Ball.Side; Last = Ball.At; bDone = Ball.bLast;
            if (Ball.Side == 0) { ++X.KOs; ++X.NetKOs; --Y.NetKOs; } else if (Ball.Side == 1) { ++Y.KOs; ++Y.NetKOs; --X.NetKOs; }
        }
        X.OpponentKOs = Y.KOs; Y.OpponentKOs = X.KOs; X.bDuelDone = bDone; Y.bDuelDone = bDone;
        // As the rules run it: a scored ball stands still for 1.5 s, then the reset counts down.
        const double LiveAt = Last + (Ring.Balls == 0 ? 1. : 3.);
        if (Ring.Balls > 0 && T < Last + 1.5) { Ring.Ball = BallFinish; Ring.LiveAtMs = bDone ? 0 : Ms(LiveAt); }
        else if (bDone) { Ring.Ball = BallDone; }
        else if (T < LiveAt) { Ring.Ball = Ring.Balls == 0 ? BallPlacing : BallReset; Ring.LiveAtMs = Ms(LiveAt); }
        // The script's balls are short: its rails drop a second into each.
        else { Ring.Ball = BallLive; Ring.BallStartMs = Ms(LiveAt); Ring.RailDropAtMs = Ms(LiveAt + 1.); }
    };
    if (!bFinalHalf)
    {
        if (bTies) { const FBall Mine[] = {{12., 9, 255, false}, {16., 6, 255, true}}; Play(Me, Foe, Mine); }
        else { const FBall Mine[] = {{11., 1, 0, false}, {14., 3, 255, false}, {17.5, 5, 0, true}}; Play(Me, Foe, Mine); }
        const FBall First[] = {{12.5, 1, 0, false}, {17., 2, 0, true}}, Second[] = {{13., 3, 255, false}, {19., 6, 255, true}};
        Play(Rest[0], Rest[1], First);
        Play(Rest[2], Rest[3], Second);
    }
    else
    {
        if (bTies) { const FBall Mine[] = {{39., 3, 255, false}, {43., 7, 255, true}}; Play(Me, Foe, Mine); }
        else { const FBall Mine[] = {{39., 8, 0, false}, {43., 1, 0, true}}; Play(Me, Foe, Mine); }
        const FBall First[] = {{40., 1, 1, false}, {44., 1, 1, true}}, Second[] = {{41., 1, 0, false}, {45., 1, 0, true}};
        Play(Rest[0], Rest[1], First);
        Play(Rest[2], Rest[3], Second);
    }
    RankRows();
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
    case EMoment::RailsDown: return 1.6;
    case EMoment::ScoreFor: case EMoment::ScoreAgainst: return 1.5;
    case EMoment::BallTied: return 1.5;
    case EMoment::DuelDrawn: return 2.6;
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
    // The pipe that opened the ball also closes a duel nobody won.
    case EMoment::DuelDrawn: return ELDAudioCue::BrawlBell;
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
        if (M.bDuelDone && !bDone)
        {
            Start(M.Outcome == EOutcome::Won ? EMoment::DuelWon : M.Outcome == EOutcome::Drawn ? EMoment::DuelDrawn : EMoment::DuelLost, Now, OutCues);
        }
        else if (bMine) { Start(EMoment::ScoreFor, Now, OutCues); }
        else if (bTheirs) { Start(EMoment::ScoreAgainst, Now, OutCues); }
        else if (!M.bDuelDone && (M.LastEnd == EndCapTie || M.LastEnd == EndBothDown) && M.Ball > Ball) { Start(EMoment::BallTied, Now, OutCues); }
    }
    // The ball going live: from the ring's clock when the board carries it, else when the round's fight begins.
    if (!bFirst && M.Stage == EStage::Fight && M.bHasDuel && !M.bDuelDone)
    {
        if (M.bBallClock)
        {
            if (M.bBallLive && !bLive) { Start(EMoment::BallLive, Now, OutCues); LastTick = 0; }
            // The rails' last three seconds tick, and their drop has its word (its sound is the arena's: ULDBrawlStage).
            if (bLive && M.bBallLive && Edge == EEdge::RailsUp && (M.Edge == EEdge::Shrinking || M.Edge == EEdge::Shrunk)) { Start(EMoment::RailsDown, Now, OutCues); }
            if (M.bBallLive && M.Edge == EEdge::RailsUp && M.EdgeLeft > 0.f)
            {
                const int32 Tick = CeilSeconds(M.EdgeLeft);
                if (Tick >= 1 && Tick <= 3 && Tick != LastTick) { LastTick = Tick; OutCues.Add(ELDAudioCue::CountdownTick); }
            }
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
            if (M.ParryRefusals != ParryRefusalsSeen) { ParryRefusedAt = Now; }
            if (ParryWasIn > 0.f && M.ParryReadyIn <= 0.f) { ParryReadyAt = Now; OutCues.Add(ELDAudioCue::UISlotReady); }
        }
        if (M.ParryReadyIn > ParryWasIn + .5f) { ParryTotal = FMath::Max(1.f, M.ParryReadyIn); }
        ParryRefusalsSeen = M.ParryRefusals;
        bParryWasOpen = M.bParryOpen;
        ParryWasIn = M.ParryReadyIn;
        if (M.ActLockIn <= 0.f) { LockTotal = 0.f; }
        else if (LockTotal <= 0.f || M.ActLockIn > LockWasIn + .05f) { LockTotal = M.ActLockIn; }
        LockWasIn = M.ActLockIn;
    }
    Stage = M.Stage;
    Round = M.Round;
    Foe = M.bHasDuel ? M.Foe.Id : FGuid();
    MyKOs = M.Me.KOs;
    FoeKOs = M.Foe.KOs;
    bDone = M.bDuelDone;
    bLive = M.bBallLive;
    Edge = M.Edge;
    Ball = M.Ball;
}

// ---------------------------------------------------------------- paint

FBox2D LDBrawlHud::FinalCardBox(const FVector2D& Size)
{
    const double W = FMath::Min(1480., Size.X - 48.), H = 208.;
    return FBox2D(FVector2D((Size.X - W) * .5, Size.Y - H - 20.), FVector2D((Size.X + W) * .5, Size.Y - 20.));
}

void LDBrawlHud::Paint(const LDUIPaint::FContext& P, const FModel& M, const FMoments& Moments, double Now, bool bTableHeld, const FModel* Watched,
    const FMoments* WatchedMoments)
{
    if (M.Stage == EStage::Hidden) { return; }
    const FVector2D Size(P.Geometry.GetLocalSize());
    const float Cx = float(Size.X) * .5f;
    if (M.Stage == EStage::Over)
    {
        const double Age = Moments.Age(M.bSelfChampion ? EMoment::Champion : EMoment::Crowned, Now);
        PaintCrown(P, M, Age, Now, Size);
        PaintResults(P, M, M.ResultsAge, Size);
        return;
    }
    const bool bTable = bTableHeld || M.Stage == EStage::Settle || M.Stage == EStage::Waiting;
    // The own duel is over or still waits: the bar shows the one being watched.
    const bool bWatching = Watched && WatchedMoments && Watched->Stage == EStage::Fight && (M.bDuelDone || M.bFinalWaiting || !M.bHasDuel);
    if (bWatching) { PaintDuelBar(P, *Watched, *WatchedMoments, Now, Cx); }
    else if (M.bHasDuel) { PaintDuelBar(P, M, Moments, Now, Cx); }
    // The fight has the screen to itself: the standings stand beside it only while the own duel does not run.
    if (!bTable && (M.Stage == EStage::Pick || M.bDuelDone || !M.bHasDuel)) { PaintStrip(P, M, Size); }
    if (M.Stage == EStage::Fight && (M.bDuelDone || M.bFinalWaiting || bWatching)) { PaintOthers(P, M, Size, bWatching); }
    if (M.bFinalWaiting && !bTable) { PaintFinalCard(P, M, Now, Size); }
    if (M.Stage == EStage::Pick && M.bWaitingForLoad) { PaintNote(P, P.Layer + 40, TEXT("有玩家还在加载，马上开打"), FVector2D(Cx, Size.Y * .23), LDBroadcast::White); }
    if (M.Stage == EStage::Pick && M.bHasDuel)
    {
        const EMoment Kind = M.bFinal ? EMoment::FinalIntro : EMoment::Reveal;
        PaintReveal(P, M, Moments.Age(Kind, Now), M.bFinal, Size);
    }
    if (bTable) { PaintTable(P, M, bTableHeld ? -1. : Moments.Age(EMoment::Table, Now), Size); }
    // The own duel's last word first, then the watched one's.
    if (bWatching && Moments.Current(Now) == EMoment::None) { PaintCallout(P, *Watched, *WatchedMoments, Now, Size); }
    else if (M.Stage == EStage::Fight || M.Stage == EStage::Settle) { PaintCallout(P, M, Moments, Now, Size); }
    PaintOpenWord(P, M);
    PaintParryWord(P, M);
    if (M.bParry && !bWatching && !M.bFinalWaiting && (M.Stage == EStage::Pick || M.Stage == EStage::Fight)) { PaintParry(P, M, Moments, Now, Size); }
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

TArray<LDBrawlHud::FDuel> LDBrawlHud::RoundDuels(const FModel& Model)
{
    TArray<FDuel> Duels = Model.Others;
    if (Model.bHasDuel)
    {
        FDuel& Own = Duels.AddDefaulted_GetRef();
        Own.Side[0] = Model.Me;
        Own.Side[1] = Model.Foe;
        Own.Ring = Model.OwnRing;
        Own.Target = Model.Target;
        Own.bFinal = Model.bFinal;
    }
    Duels.Sort([](const FDuel& A, const FDuel& B) { return A.Ring < B.Ring; });
    return Duels;
}

void LDBrawlHud::PaintEntry(const LDUIPaint::FContext& P, const FEntryView& View, double Now)
{
    if (View.Age < 0.) { return; }
    // Painted in 1080p units: the curtain hangs on the raw viewport, outside the interface's own scale.
    const FVector2D Raw(P.Geometry.GetLocalSize());
    if (Raw.X <= 0. || Raw.Y <= 0.) { return; }
    const float Scale = float(Raw.Y / 1080.);
    const FGeometry Whole = P.Geometry.MakeChild(FVector2f(float(Raw.X), float(Raw.Y)) / Scale, FSlateLayoutTransform(Scale));
    const FVector2D Size(Whole.GetLocalSize());
    // It lifts away upward, faster as it goes.
    const float Leave = View.LeaveAge < 0. ? 0.f : LDTween::Progress(View.LeaveAge, EntryLeaveSeconds, LDTween::ECurve::EaseIn);
    const FGeometry Moved = Whole.MakeChild(Whole.GetLocalSize(), FSlateLayoutTransform(FVector2f(0.f, -Leave * float(Size.Y + 40.))));
    const FContext C(P.Elements, P.Layer, Moved, P.Opacity * LDTween::Progress(View.Age, .2, LDTween::ECurve::EaseOut));
    const int32 L = P.Layer;
    const float Cx = float(Size.X) * .5f;
    Block(C, L, FBox2D(FVector2D(-4., -4.), Size + FVector2D(4., 4.)), LDBroadcast::Ink);
    // The court's bulb light falls behind the sign.
    C.Halo(L + 1, LDUIPaint::EShape::Rounded, FBox2D(FVector2D(Cx - 260., 150.), FVector2D(Cx + 260., 210.)), 30.f, LDBrawlStyle::Neon.CopyWithNewOpacity(.10f), 320.f);
    NeonText(C, L + 2, TEXT("淫人王"), 120.f, FVector2D(Cx, 180.), NeonFlicker(View.Age - .25, Now));
    Text(C, L + 2, TEXT("六个人 · 五场循环 · 第一对第二打冠军战"), Plain(24.f), FVector2D(Cx, 286.), LDBroadcast::Grey, FVector2D(.5, .5));

    // Three rings, three pairings: empty plates while the arena loads, then each pair lands in its row.
    constexpr float RowH = 132.f, RowGap = 22.f, Plate = 96.f, Half = 640.f;
    const float Top = 372.f;
    for (int32 Row = 0; Row < 3; ++Row)
    {
        const float Y = Top + Row * (RowH + RowGap), Mid = Y + RowH * .5f;
        const FBox2D Lane(FVector2D(Cx - Half, Y), FVector2D(Cx + Half, Y + RowH));
        const bool bPaired = View.PairedAge >= 0. && View.Duels.IsValidIndex(Row);
        const FDuel* Duel = bPaired ? &View.Duels[Row] : nullptr;
        const bool bMine = Duel && (Duel->Side[0].bSelf || Duel->Side[1].bSelf);
        const double Age = bPaired ? View.PairedAge - .14 * Row : -1.;
        const float In = Age < 0. ? 0.f : LDTween::Progress(Age, LDMotionTokens::Flip, LDTween::ECurve::Back);
        FillSlab(C, L + 1, Lane, bMine ? LDBroadcast::Raised : LDBroadcast::White.CopyWithNewOpacity(.045f));
        if (bMine) { Rule(C, L + 2, FVector2D(Lane.Min.X, Lane.Max.Y), Lane.Max, LDBroadcast::Orange, 3.f); }
        if (Age < 0.)
        {
            // A light runs along the empty lanes while the arena loads.
            const double Run = FMath::Frac(Now * .45 - Row * .16);
            const double X = Lane.Min.X + Lane.GetSize().X * Run;
            Block(C.WithOpacity(float(FMath::Sin(Run * UE_DOUBLE_PI))), L + 2, FBox2D(FVector2D(FMath::Max(Lane.Min.X, X - 60.), Lane.Max.Y - 3.),
                FVector2D(FMath::Min(Lane.Max.X, X + 60.), Lane.Max.Y)), LDBrawlStyle::Neon);
        }
        Text(C, L + 3, TEXT("VS"), FigureFont(40.f), FVector2D(Cx, Mid), bMine ? LDBroadcast::Orange : LDBroadcast::White.CopyWithNewOpacity(Age < 0. ? .2f : .8f), FVector2D(.5, .5));
        for (int32 Hand = 0; Hand < 2; ++Hand)
        {
            const double Out = Hand == 0 ? -1. : 1.;
            const double PlateX = Cx + Out * (90. + Plate * .5 + (1. - double(In)) * (Age < 0. ? 0. : 220.));
            const FBox2D At(FVector2D(PlateX - Plate * .5, Mid - Plate * .5), FVector2D(PlateX + Plate * .5, Mid + Plate * .5));
            if (Age < 0.) { Frame(C, L + 2, At, LDBroadcast::White.CopyWithNewOpacity(.12f), 2.f); continue; }
            // My own side reads on the left.
            const FSide& Side = Duel->Side[Duel->Side[1].bSelf ? 1 - Hand : Hand];
            const FContext S = C.WithOpacity(FMath::Clamp(In, 0.f, 1.f));
            SeatPlate(S, L + 3, At, Side.Seat, Side.Bust.Get());
            const double TextX = PlateX + Out * (Plate * .5 + 26.);
            const FVector2D Align(Hand == 0 ? 1. : 0., .5);
            float NamePx = 46.f;
            const FString Name = Fitted(Side.Name, 46.f, Half - 90.f - Plate - 60.f, NamePx);
            Text(S, L + 3, Name, Heavy(NamePx), FVector2D(TextX, Mid - 16.), Side.bSelf ? LDBroadcast::Orange : LDBroadcast::White, Align);
            Text(S, L + 3, Side.bSelf ? FString(TEXT("你")) : Side.Family.IsEmpty() ? FString(TEXT("真人")) : Side.Family, Plain(22.f), FVector2D(TextX, Mid + 28.),
                LDBroadcast::Grey, Align);
        }
    }
    const FString Foot = View.PairedAge < 0. ? FString(TEXT("正在进场")) : FString(TEXT("第一回合 · 先选牌，再开打"));
    Text(C, L + 3, Foot, Plain(22.f), FVector2D(Cx, Top + 3 * (RowH + RowGap) + 40.f), LDBroadcast::White.CopyWithNewOpacity(.8f), FVector2D(.5, .5));
}
