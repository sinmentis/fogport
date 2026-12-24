#include "Character/LDBrawlLooks.h"

namespace
{
    using LDBrawlLooks::EShape;
    using LDBrawlLooks::FLook;
    using LDBrawlLooks::FPiece;

    const FName LookHead(TEXT("head")), LookBack(TEXT("spine_03")), LookHandR(TEXT("hand_r")), LookHandL(TEXT("hand_l")), LookArmR(TEXT("upperarm_r")),
        LookArmL(TEXT("upperarm_l"));
    const FLinearColor LookBlack(.015f, .015f, .018f), LookSteel(.16f, .17f, .19f), LookPale(.55f, .54f, .5f), LookRed(.5f, .02f, .02f),
        LookYellow(.75f, .42f, .01f), LookOrange(.75f, .16f, .01f), LookOlive(.09f, .1f, .035f), LookTan(.32f, .2f, .09f), LookCyan(.02f, .55f, .6f),
        LookViolet(.3f, .05f, .55f), LookLime(.35f, .75f, .02f);

    FPiece LookPiece(FName Bone, EShape Shape, FVector At, FVector Size, FLinearColor Ink, FRotator Turn = FRotator::ZeroRotator)
    {
        FPiece Piece;
        Piece.Bone = Bone;
        Piece.Shape = Shape;
        Piece.At = At;
        Piece.SizeCm = Size;
        Piece.Ink = Ink;
        Piece.Turn = Turn;
        return Piece;
    }
    FPiece LookSeat(FPiece Piece) { Piece.bSeat = true; return Piece; }

    TArray<FLook> MakeLooks()
    {
        TArray<FLook> Looks;
        // 莽子, 拳脚: a boxer. Big red gloves and a padded head guard.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("拳脚");
            L.Breadth = 1.08;
            L.Height = .98;
            for (const FName Hand : {LookHandR, LookHandL})
            {
                L.Pieces.Add(LookPiece(Hand, EShape::Ball, FVector(4., 0., -6.), FVector(27., 25., 27.), LookRed));
                L.Pieces.Add(LookPiece(Hand, EShape::Drum, FVector(0., 0., 7.), FVector(17., 17., 9.), LookPale));
            }
            L.Pieces.Add(LookPiece(LookHead, EShape::Drum, FVector(0., 0., 17.), FVector(27., 25., 8.), LookRed));
            L.Pieces.Add(LookPiece(LookHead, EShape::Ball, FVector(0., 12., 10.), FVector(12., 8., 14.), LookRed));
            L.Pieces.Add(LookPiece(LookHead, EShape::Ball, FVector(0., -12., 10.), FVector(12., 8., 14.), LookRed));
        }
        // 钉哥, 推人撞墙: a site worker. Yellow hard hat, a sledgehammer across the back.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("推人撞墙");
            L.Breadth = 1.05;
            L.Height = 1.03;
            L.Pieces.Add(LookPiece(LookHead, EShape::Ball, FVector(0., 0., 17.), FVector(31., 28., 22.), LookYellow));
            L.Pieces.Add(LookPiece(LookHead, EShape::Drum, FVector(3., 0., 14.), FVector(41., 33., 2.4), LookYellow));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(0., 0., 27.5), FVector(27., 5., 3.), LookPale));
            L.Pieces.Add(LookPiece(LookBack, EShape::Drum, FVector(-20., 0., 2.), FVector(5., 5., 96.), LookTan, FRotator(0., 0., 48.)));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-20., 36., 34.), FVector(16., 17., 36.), LookSteel, FRotator(0., 0., -42.)));
        }
        // 风筝, 元素: a kite taller than its flyer, strapped on, with its tail.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("元素");
            L.Breadth = .93;
            L.Height = 1.04;
            const FRotator Lean(24., 0., 0.);
            const FVector Up = Lean.RotateVector(FVector::UpVector);
            const FVector Mid(-28., 0., 24.);
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, Mid, FVector(1.6, 66., 66.), LookViolet, (Lean.Quaternion() * FRotator(0., 0., 45.).Quaternion()).Rotator()));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, Mid + Up * 15., FVector(2.4, 34., 34.), LookCyan, (Lean.Quaternion() * FRotator(0., 0., 45.).Quaternion()).Rotator()));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, Mid, FVector(3., 2.4, 92.), LookPale, Lean));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, Mid, FVector(3., 92., 2.4), LookPale, Lean));
            for (int32 I = 0; I < 3; ++I)
            {
                L.Pieces.Add(LookPiece(LookBack, EShape::Box, Mid - Up * (54. + 13. * I), FVector(2., 15. - 2. * I, 6.), I % 2 == 0 ? LookCyan : LookViolet, Lean));
            }
        }
        // 老包, 摆件阵地: everything they own on their back. A frame pack, a rolled mat on top, side pouches, a cap.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("摆件阵地");
            L.Breadth = 1.08;
            L.Height = .95;
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-30., 0., -6.), FVector(30., 44., 56.), LookOlive));
            L.Pieces.Add(LookPiece(LookBack, EShape::Drum, FVector(-30., 0., 32.), FVector(19., 19., 68.), LookTan, FRotator(0., 0., 90.)));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-30., 26., -12.), FVector(20., 12., 26.), LookTan));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-30., -26., -12.), FVector(20., 12., 26.), LookTan));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-46., 0., -8.), FVector(4., 26., 22.), LookOrange));
            L.Pieces.Add(LookPiece(LookHead, EShape::Ball, FVector(-1., 0., 17.), FVector(27., 25., 16.), LookOlive));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(15., 0., 15.), FVector(15., 19., 2.), LookOlive));
        }
        // 铁门, 架招反打: a walking door. The steel leaf on the back, plates on the shoulders, a welder's mask.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("架招反打");
            L.Breadth = 1.12;
            L.Height = 1.;
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-24., 0., -4.), FVector(6., 58., 92.), LookSteel, FRotator(8., 0., 0.)));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-28., 0., 16.), FVector(3., 40., 26.), LookBlack, FRotator(8., 0., 0.)));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-30., 22., -12.), FVector(6., 4., 16.), LookYellow, FRotator(8., 0., 0.)));
            L.Pieces.Add(LookPiece(LookArmR, EShape::Box, FVector(0., 3., 6.), FVector(30., 26., 9.), LookSteel, FRotator(0., 0., 22.)));
            L.Pieces.Add(LookPiece(LookArmL, EShape::Box, FVector(0., -3., 6.), FVector(30., 26., 9.), LookSteel, FRotator(0., 0., -22.)));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(9., 0., 9.), FVector(12., 25., 28.), LookBlack));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(16., 0., 14.), FVector(2., 17., 6.), LookLime));
            L.Pieces.Add(LookPiece(LookHead, EShape::Drum, FVector(0., 0., 17.), FVector(27., 26., 5.), LookBlack));
        }
        // 快手, 快手: a street racer. Slim, a visor, lit wristbands and a scarf blown straight back.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("快手");
            L.Breadth = .94;
            L.Height = .97;
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(10., 0., 12.), FVector(8., 23., 7.), LookLime));
            L.Pieces.Add(LookPiece(LookHead, EShape::Drum, FVector(0., 0., 12.), FVector(26., 24., 4.), LookBlack));
            L.Pieces.Add(LookPiece(LookHead, EShape::Drum, FVector(0., 0., -3.), FVector(24., 26., 8.), LookLime));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(-30., 7., -3.), FVector(46., 10., 2.4), LookLime, FRotator(-10., 12., 0.)));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(-24., -6., -5.), FVector(36., 9., 2.4), LookLime, FRotator(-18., -10., 0.)));
            for (const FName Hand : {LookHandR, LookHandL}) { L.Pieces.Add(LookPiece(Hand, EShape::Drum, FVector(0., 0., 5.), FVector(14., 14., 7.), LookLime)); }
        }
        return Looks;
    }
}

const TArray<FLook>& LDBrawlLooks::All()
{
    static const TArray<FLook> Looks = MakeLooks();
    return Looks;
}

const LDBrawlLooks::FLook* LDBrawlLooks::OfFamily(const FString& Family)
{
    return Family.IsEmpty() ? nullptr : All().FindByPredicate([&Family](const FLook& Each) { return Each.Family == Family; });
}
