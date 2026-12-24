#include "Character/LDBrawlLooks.h"

// Named: an anonymous namespace would leak these names into its unity neighbours (LDSliceVfx has an FLook too).
namespace LDBrawlLooksDetail
{
    using LDBrawlLooks::EShape;
    using LDBrawlLooks::FLook;
    using LDBrawlLooks::FPiece;

    const FName LookHead(TEXT("head")), LookBack(TEXT("spine_03")), LookHandR(TEXT("hand_r")), LookHandL(TEXT("hand_l")), LookArmR(TEXT("upperarm_r")),
        LookArmL(TEXT("upperarm_l"));
    const FLinearColor LookBlack(.015f, .015f, .018f), LookSteel(.075f, .08f, .095f), LookPale(.55f, .54f, .5f), LookRed(.5f, .02f, .02f),
        LookYellow(.75f, .42f, .01f), LookOrange(.75f, .16f, .01f), LookOlive(.05f, .06f, .018f), LookTan(.2f, .11f, .04f), LookCyan(.02f, .55f, .6f),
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
            // The reference pose holds the arms straight out to the sides: along the arm is Y.
            for (const double Out : {1., -1.})
            {
                const FName Hand = Out > 0. ? LookHandR : LookHandL;
                L.Pieces.Add(LookPiece(Hand, EShape::Ball, FVector(0., Out * 10., 0.), FVector(25., 32., 25.), LookRed));
                L.Pieces.Add(LookPiece(Hand, EShape::Ball, FVector(11., Out * 4., 0.), FVector(11., 17., 13.), LookRed));
                L.Pieces.Add(LookPiece(Hand, EShape::Drum, FVector(0., Out * -6., 0.), FVector(17., 17., 9.), LookPale, FRotator(0., 0., 90.)));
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
            L.Pieces.Add(LookPiece(LookBack, EShape::Drum, FVector(-15., 0., -8.), FVector(5., 5., 96.), LookTan, FRotator(0., 0., 48.)));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-15., 36., 24.), FVector(16., 17., 36.), LookSteel, FRotator(0., 0., -42.)));
        }
        // 风筝, 元素: a kite taller than its flyer, strapped on, with its tail.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("元素");
            L.Breadth = .93;
            L.Height = 1.04;
            const FRotator Lean(24., 0., 0.);
            const FVector Up = Lean.RotateVector(FVector::UpVector);
            const FVector Mid(-19., 0., 4.);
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
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-21., 0., -19.), FVector(26., 42., 54.), LookOlive));
            L.Pieces.Add(LookPiece(LookBack, EShape::Drum, FVector(-19., 0., 15.), FVector(18., 18., 66.), LookTan, FRotator(0., 0., 90.)));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-21., 26., -25.), FVector(20., 12., 26.), LookTan));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-21., -26., -25.), FVector(20., 12., 26.), LookTan));
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, FVector(-35., 0., -21.), FVector(4., 26., 22.), LookOrange));
            L.Pieces.Add(LookPiece(LookHead, EShape::Ball, FVector(-1., 0., 17.), FVector(27., 25., 16.), LookOlive));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(15., 0., 15.), FVector(15., 19., 2.), LookOlive));
        }
        // 铁门, 架招反打: a walking door. The steel leaf on the back, plates on the shoulders, a welder's mask.
        {
            FLook& L = Looks.AddDefaulted_GetRef();
            L.Family = TEXT("架招反打");
            L.Breadth = 1.12;
            L.Height = 1.;
            // The leaf with its frame, two panels and a bar handle, all on one lean.
            const FRotator Lean(8., 0., 0.);
            const auto OnDoor = [&Lean](double Out, double Right, double Up) { return FVector(-17., 0., -12.) + Lean.RotateVector(FVector(-Out, Right, Up)); };
            L.Pieces.Add(LookPiece(LookBack, EShape::Box, OnDoor(0., 0., 0.), FVector(5., 54., 84.), LookSteel, Lean));
            for (const double Edge : {1., -1.})
            {
                L.Pieces.Add(LookPiece(LookBack, EShape::Box, OnDoor(2., Edge * 25., 0.), FVector(6., 5., 86.), LookBlack, Lean));
                L.Pieces.Add(LookPiece(LookBack, EShape::Box, OnDoor(2., 0., Edge * 40.5), FVector(6., 54., 5.), LookBlack, Lean));
                L.Pieces.Add(LookPiece(LookBack, EShape::Box, OnDoor(2.6, -4., Edge * 19.), FVector(2., 32., 28.), LookBlack * 2.2f, Lean));
            }
            L.Pieces.Add(LookPiece(LookBack, EShape::Drum, OnDoor(7., 17., 0.), FVector(4., 4., 24.), LookYellow, Lean));
            L.Pieces.Add(LookPiece(LookArmR, EShape::Ball, FVector(0., 6., 3.), FVector(27., 26., 22.), LookSteel));
            L.Pieces.Add(LookPiece(LookArmL, EShape::Ball, FVector(0., -6., 3.), FVector(27., 26., 22.), LookSteel));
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
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(-34., 7., -4.), FVector(56., 13., 2.4), LookLime, FRotator(-10., 12., 0.)));
            L.Pieces.Add(LookPiece(LookHead, EShape::Box, FVector(-28., -6., -6.), FVector(46., 12., 2.4), LookLime, FRotator(-18., -10., 0.)));
            for (const double Out : {1., -1.}) { L.Pieces.Add(LookPiece(Out > 0. ? LookHandR : LookHandL, EShape::Drum, FVector(0., Out * -5., 0.), FVector(12., 12., 8.), LookLime, FRotator(0., 0., 90.))); }
        }
        return Looks;
    }
}

const TArray<LDBrawlLooks::FLook>& LDBrawlLooks::All()
{
    static const TArray<FLook> Looks = LDBrawlLooksDetail::MakeLooks();
    return Looks;
}

const LDBrawlLooks::FLook* LDBrawlLooks::OfFamily(const FString& Family)
{
    return Family.IsEmpty() ? nullptr : All().FindByPredicate([&Family](const FLook& Each) { return Each.Family == Family; });
}
