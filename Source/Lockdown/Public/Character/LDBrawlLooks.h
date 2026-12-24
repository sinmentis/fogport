#pragma once
#include "CoreMinimal.h"

// 淫人王: what each roster opponent wears over the shared player body, so the six are told apart by outline and not by shirt
// colour alone. Pieces are engine shapes in the house surface, hung on the body's bones; display only (no collision, no
// gameplay size). Keyed on the family label the board publishes, so a client needs nothing else.
namespace LDBrawlLooks
{
    enum class EShape : uint8 { Box, Ball, Drum, Cone };
    struct FPiece
    {
        FName Bone;
        EShape Shape = EShape::Box;
        // Centre from the bone, turn and size (cm) with the body standing in its reference pose: +X ahead, +Y its right, +Z up.
        // On the head bone every length is for a head HeadCm tall and grows with the real one.
        FVector At = FVector::ZeroVector;
        FRotator Turn = FRotator::ZeroRotator;
        FVector SizeCm = FVector(10.);
        FLinearColor Ink = FLinearColor::White;
        // Takes the seat's colour instead of Ink.
        bool bSeat = false;
    };
    struct FLook
    {
        FString Family;
        // The body's breadth and height against the shared one.
        double Breadth = 1., Height = 1.;
        TArray<FPiece> Pieces;
    };
    inline constexpr double HeadCm = 24.;
    // In the roster's order (LDBrawlRoster::Entries).
    LOCKDOWN_API const TArray<FLook>& All();
    // The look of a family label; null for a human's empty one.
    LOCKDOWN_API const FLook* OfFamily(const FString& Family);
}
