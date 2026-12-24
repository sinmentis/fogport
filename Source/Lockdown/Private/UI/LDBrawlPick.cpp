#include "UI/LDBrawlPick.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Engine/Texture2D.h"
#include "Framework/LDBrawlBoard.h"
#include "UI/LDBrawlHud.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDFxPaint.h"
#include "UI/LDMotionTokens.h"
#include "UI/LDTween.h"
#include "UI/LDUIIcons.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorkshop.h"

namespace
{
    // Design pixels of the 1080p page.
    constexpr float PickBuildTop = 128.f, PickBuildH = 178.f, PickBuildW = 660.f, PickCardTop = 372.f, PickCardH = 500.f, PickCardGap = 28.f;

    FSlateFontInfo PickHeavy(float Px) { return LDBroadcastPaint::LabelFont(Px, true); }
    FSlateFontInfo PickPlain(float Px) { return LDBroadcastPaint::LabelFont(Px, false); }
    float PickWidth(const FString& Text, const FSlateFontInfo& Font) { return float(LDBroadcastPaint::Measure(Text, Font).X); }

    // The faces of a row by name, copies counted.
    FString PickNames(const TArray<LDBuildRing::FCard>& Cards)
    {
        TArray<FString> Names;
        for (const LDBuildRing::FCard& Card : Cards)
        {
            FString Name = Card.Name;
            if (!Card.Element.IsEmpty()) { Name += TEXT("·") + Card.Element; }
            Names.Add(Card.Copies > 1 ? FString::Printf(TEXT("%s ×%d"), *Name, Card.Copies) : Name);
        }
        return FString::Join(Names, TEXT("、"));
    }

    void PickIcon(const LDUIPaint::FContext& P, int32 Layer, const FBox2D& Box, const FString& IconId, const FString& Name)
    {
        UTexture2D* Texture = IconId.IsEmpty() ? nullptr : LDUIIcons::Find(IconId);
        LDBroadcastPaint::Block(P, Layer, Box, LDBroadcast::Ink);
        if (Texture)
        {
            LDUIPaint::Picture(P.Elements, Layer + 1, P.Geometry, LDUIPaint::EShape::Rounded, Box, 0.f, Texture, FLinearColor::White.CopyWithNewOpacity(P.Opacity));
        }
        else { LDBroadcastPaint::Text(P, Layer + 1, LDHUD::IconGlyph(Name), PickHeavy(float(Box.GetSize().Y) * .55f), Box.GetCenter(), LDBroadcast::White, FVector2D(.5, .5)); }
    }
}

LDBrawlPick::FBuild LDBrawlPick::BuildOf(const LDBuildRing::FView& Ring, const FString& Name, const FString& Family, int32 Seat, bool bSelf)
{
    FBuild Build;
    Build.Name = Name;
    Build.Seat = Seat;
    Build.bSelf = bSelf;
    TArray<FString> Formed;
    for (int32 Slot = 0; Slot < 3; ++Slot)
    {
        if (!Ring.Hosts.IsValidIndex(Slot + 1)) { continue; }
        const LDBuildRing::FHost& Host = Ring.Hosts[Slot + 1];
        FSkill& Skill = Build.Skills[Slot];
        Skill.Key = Host.Key;
        Skill.bEmpty = Host.bEmpty || Host.bLocked;
        Skill.Name = Host.Name;
        Skill.IconId = Host.IconId;
        Skill.Cards = PickNames(Host.Cards);
        for (const LDRecipeView::FFormed& Recipe : Host.Recipes) { Formed.AddUnique(Recipe.Name); }
    }
    if (Ring.Hosts.IsValidIndex(0)) { Build.Body = PickNames(Ring.Hosts[0].Cards); }
    Build.Family = !Family.IsEmpty() ? Family : Formed.IsEmpty() ? FString(TEXT("还没成型")) : FString::Join(Formed, TEXT(" · "));
    return Build;
}

LDBuildRing::FView LDBrawlPick::PublicRing(const FLDBrawlBoardRow& Row, const FLDDemoContentDefinitions& Content, const LDHUD::FSlotKeys& Keys)
{
    FLDProgressionView Progression;
    Progression.bValid = true;
    Progression.Level = 1;
    for (const FLDResultBuildActive& Active : Row.Actives)
    {
        FLDActiveSlotView& Slot = Progression.Actives.AddDefaulted_GetRef();
        Slot.DefinitionId = Active.DefinitionId;
        Slot.Slot = Active.Slot;
    }
    for (const FLDResultBuildCard& Card : Row.Cards)
    {
        FLDCardInstanceView& Put = Progression.Cards.AddDefaulted_GetRef();
        Put.Serial = uint16(Progression.Cards.Num());
        Put.DefinitionId = Card.DefinitionId;
        Put.Target.Kind = Card.Target == ELDResultBuildTarget::Active ? ELDCardTargetKind::Skill
            : Card.Target == ELDResultBuildTarget::Dash ? ELDCardTargetKind::Dash : ELDCardTargetKind::Body;
        Put.Target.Active = Card.TargetId;
        Put.Target.Element = Card.Element;
    }
    const LDHUD::FStorageView Storage = LDHUD::CardStorage(Progression, &Content);
    LDBuildRing::FInputs In;
    In.Progression = &Progression;
    In.Storage = &Storage;
    In.Content = &Content;
    In.Keys = Keys;
    In.bSkipBatchPreview = true;
    return LDBuildRing::Build(In);
}

FString LDBrawlPick::WayOf(FName Id)
{
    // How each one wins its duel, after its cards and its opponent's habits (docs/systems/BRAWL_COMBAT.md).
    static const TPair<const TCHAR*, const TCHAR*> Ways[] = {
        {TEXT("fists"), TEXT("贴到脸上，用拳头打死他")}, {TEXT("push"), TEXT("把他推出圈，不用打空血")},
        {TEXT("element"), TEXT("站远处烧他，伤害一直跳")}, {TEXT("burst"), TEXT("远处连着扔，一轮打掉半管血")},
        {TEXT("zone"), TEXT("地上埋雷，让他没地方站")}, {TEXT("counter"), TEXT("等他出手，挡住再还手")},
        {TEXT("tempo"), TEXT("技能转得快，一直压着他")}, {TEXT("hook"), TEXT("把他钩过来打，打完就冲走")}};
    for (const auto& Way : Ways) { if (Id == Way.Key) { return Way.Value; } }
    return FString();
}

bool LDBrawlPick::FamilyOf(const FLDDemoContentDefinitions& Content, FName Core, const LDHUD::FSlotKeys& Keys, FFamily& Out)
{
    Out = FFamily();
    const FLDBrawlFamily* Family = Content.Build.FamilyOfCore(Core);
    if (!Family) { return false; }
    Out.Name = Family->Name;
    Out.How = WayOf(Family->Id);
    for (int32 Slot = 0; Slot < 3 && Slot < Family->Skills.Num(); ++Slot)
    {
        FSkill& Skill = Out.Skills[Slot];
        Skill.Key = Keys.Keys[Slot];
        Skill.bEmpty = false;
        Skill.IconId = LDHUD::ContentIconId(&Content, Family->Skills[Slot].ToString());
        // "锁定·Q": the key stands beside it already.
        Skill.Name = LDHUD::ContentName(&Content, Family->Skills[Slot].ToString());
        FString Head, Tail;
        if (Skill.Name.Split(TEXT("·"), &Head, &Tail)) { Skill.Name = Head; }
    }
    return true;
}

TArray<FString> LDBrawlPick::Wrap(const FString& Text, float Width, int32 Lines, TFunctionRef<float(const FString&)> Measure)
{
    // Closing marks never open a line.
    static const FString Closing(TEXT("，。、；：）」】！？%”"));
    TArray<FString> Out;
    FString Line;
    for (int32 At = 0; At < Text.Len() && Lines > 0; ++At)
    {
        const TCHAR Next = Text[At];
        if (Next == TEXT('\n') || (Line.Len() > 0 && Measure(Line + Next) > Width))
        {
            FString Carry;
            int32 Closer = INDEX_NONE;
            if (Next != TEXT('\n') && Closing.FindChar(Next, Closer) && Line.Len() > 1) { Carry = Line.Right(1); Line.LeftChopInline(1); }
            // A figure or a Latin word moves down whole.
            else if (Next != TEXT('\n') && FChar::IsAlnum(Next) && Next < 128)
            {
                int32 Cut = Line.Len();
                while (Cut > 0 && Line[Cut - 1] < 128 && (FChar::IsAlnum(Line[Cut - 1]) || Line[Cut - 1] == TEXT('.'))) { --Cut; }
                if (Cut > 0 && Cut < Line.Len()) { Carry = Line.Mid(Cut); Line.LeftInline(Cut); }
            }
            if (Out.Num() == Lines - 1)
            {
                while (Line.Len() > 1 && Measure(Line + TEXT("…")) > Width) { Line.LeftChopInline(1); }
                Out.Add(Line + TEXT("…"));
                return Out;
            }
            Out.Add(Line);
            Line = Carry;
            if (Next == TEXT('\n')) { continue; }
        }
        Line.AppendChar(Next);
    }
    if (!Line.IsEmpty()) { Out.Add(Line); }
    return Out;
}

TArray<FBox2D> LDBrawlPick::CardBoxes(int32 Count, const FVector2D& Size)
{
    TArray<FBox2D> Out;
    if (Count <= 0) { return Out; }
    const double Room = FMath::Min(Size.X - 80., 1720.);
    const double Width = FMath::Min(400., (Room - PickCardGap * (Count - 1)) / Count);
    const double Left = Size.X * .5 - (Width * Count + PickCardGap * (Count - 1)) * .5;
    for (int32 I = 0; I < Count; ++I)
    {
        const double X = Left + I * (Width + PickCardGap);
        Out.Emplace(FVector2D(X, PickCardTop), FVector2D(X + Width, PickCardTop + PickCardH));
    }
    return Out;
}

TSharedRef<SWidget> ULDBrawlPick::RebuildWidget()
{
    TSharedRef<SWidget> Widget = Super::RebuildWidget();
    SetVisibility(ESlateVisibility::Collapsed);
    return Widget;
}

void ULDBrawlPick::Present(const FInput& Input)
{
    const double Now = FPlatformTime::Seconds();
    const bool bWas = bShown;
    bShown = Input.bShown && Input.Page && Input.Content && Input.Me;
    const ESlateVisibility Wanted = bShown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
    if (GetVisibility() != Wanted) { SetVisibility(Wanted); }
    if (!bShown) { Asking = INDEX_NONE; Sent = INDEX_NONE; Model = 0; Offer.Invalidate(); Cards.Reset(); return; }
    if (!bWas) { ShownAt = Now; Hovered = FHit(); }
    // A refused pick gives the cards back.
    if (Sent != INDEX_NONE && Now - SentAt > 1. && !(Choices.IsValid() && Choices->HasPendingRequest())) { Sent = INDEX_NONE; }
    for (int32 I = 0; I < 4; ++I) { PickKeys[I] = Input.PickKeys[I]; }
    // The page's model answers for the own side; the opponent's cards change with the board.
    uint32 Key = HashCombineFast(GetTypeHash(Input.Page->Serial()), GetTypeHash(Input.Me->Contender));
    Key = HashCombineFast(Key, GetTypeHash(Input.OwnFamily));
    Key = HashCombineFast(Key, GetTypeHash(Input.Keys.Keys[0] + Input.Keys.Keys[1] + Input.Keys.Keys[2]));
    if (Input.Foe)
    {
        Key = HashCombineFast(Key, GetTypeHash(Input.Foe->Contender));
        for (const FLDResultBuildCard& Card : Input.Foe->Cards) { Key = HashCombineFast(Key, HashCombineFast(GetTypeHash(Card.DefinitionId), GetTypeHash(Card.TargetId))); }
        for (const FLDResultBuildActive& Active : Input.Foe->Actives) { Key = HashCombineFast(Key, GetTypeHash(Active.DefinitionId)); }
    }
    Key = FMath::Max(1u, Key);
    if (Key == Model) { return; }
    Model = Key;
    const LDBuildRing::FView& Ring = Input.Page->View();
    // A player's family is its own view's; the board names only the roster opponents'.
    const FLDBrawlFamily* Taken = Input.Content->Build.Family(Input.OwnFamily);
    Mine = LDBrawlPick::BuildOf(Ring, Input.Me->Name, Taken ? Taken->Name : Input.Me->Family, Input.MySeat, true);
    Theirs = LDBrawlPick::FBuild();
    if (Input.Foe) { Theirs = LDBrawlPick::BuildOf(LDBrawlPick::PublicRing(*Input.Foe, *Input.Content, Input.Keys), Input.Foe->Name, Input.Foe->Family, Input.FoeSeat, false); }
    Rerolls = Ring.Rerolls;
    SkipPoints = Ring.SkipPoints;
    Waiting = Ring.Batches.Num();
    const FGuid Next = Ring.Batches.IsEmpty() ? FGuid() : Ring.Batches[0].Offer;
    TArray<FName> Before;
    for (const FCard& Card : Cards) { Before.Add(Card.Id); }
    Cards.Reset();
    Source.Reset();
    bFamily = !Ring.Batches.IsEmpty() && Ring.Batches[0].bFamily;
    if (!Ring.Batches.IsEmpty())
    {
        const LDBuildRing::FBatch& Batch = Ring.Batches[0];
        Source = Batch.Source;
        for (int32 I = 0; I < Batch.Options.Num(); ++I)
        {
            const LDBuildRing::FOption& Option = Batch.Options[I];
            FCard& Card = Cards.AddDefaulted_GetRef();
            Card.Id = Option.Id;
            Card.Name = Option.Name;
            Card.IconId = Option.IconId;
            Card.Text = Option.Text;
            Card.Host = Option.TargetHost;
            Card.bPinned = Option.bPinned;
            Card.bInstalls = !Option.bToBag && Option.bSuggestedFits && Ring.Hosts.IsValidIndex(Option.TargetHost);
            if (Card.bInstalls)
            {
                Card.Place = Option.TargetHost == 0 ? FString(TEXT("装在身上")) : TEXT("装到 ") + Ring.Hosts[Option.TargetHost].Key;
                if (const LDHUD::FCraftSlotPreview* Preview = Input.Page->OptionPreview(0, I); Preview && Preview->Fit == LDHUD::ECraftFit::Fits)
                {
                    Card.After = Preview->Changes;
                    if (!Preview->After.IsEmpty()) { Card.After.Add(Preview->After); }
                }
            }
            else if (bFamily) { Card.bInstalls = true; }
            else { Card.Place = TEXT("先进背包") + (Option.Miss.IsEmpty() ? FString() : TEXT(" · ") + Option.Miss); }
            Card.Radar = Option.Radar.Kind;
            if (Option.Radar.Kind == LDBuildRing::ERadar::Completes || Option.Radar.Kind == LDBuildRing::ERadar::OneAway)
            {
                Card.RadarLine = Option.Radar.Lines.IsEmpty() ? FString() : Option.Radar.Lines[0];
            }
            if (const FLDDemoCardDefinition* Definition = LDHUD::CardDefinitionOf(Input.Content, Option.Id); Definition && Card.bInstalls && Definition->ChooseElements.Num() >= 2)
            {
                Card.Elements = Definition->ChooseElements;
            }
            if (bFamily)
            {
                // It takes the family's own three skills: what the card would do on the present ones says nothing.
                LDBrawlPick::FamilyOf(*Input.Content, Option.Id, Input.Keys, Card.Family);
                Card.After.Reset(); Card.Elements.Reset(); Card.RadarLine.Reset();
                Card.Radar = LDBuildRing::ERadar::None;
            }
        }
    }
    TArray<FName> After;
    for (const FCard& Card : Cards) { After.Add(Card.Id); }
    if (Next != Offer || Before != After) { Offer = Next; BatchAt = Now; Asking = INDEX_NONE; Sent = INDEX_NONE; }
}

TArray<TPair<ULDBrawlPick::FHit, FBox2D>> ULDBrawlPick::Boxes(const FVector2D& Size) const
{
    TArray<TPair<FHit, FBox2D>> Out;
    const TArray<FBox2D> Faces = LDBrawlPick::CardBoxes(Cards.Num(), Size);
    if (Cards.IsValidIndex(Asking) && Faces.IsValidIndex(Asking))
    {
        // The asked card's elements stand over its lower half and take the pointer before the card.
        const FBox2D& Face = Faces[Asking];
        const int32 Count = Cards[Asking].Elements.Num();
        const double Row = FMath::Min(52., 230. / FMath::Max(1, Count));
        for (int32 I = 0; I < Count; ++I)
        {
            const double Y = Face.Max.Y - 24. - (Count - I) * Row;
            Out.Emplace(FHit{EHit::Element, I}, FBox2D(FVector2D(Face.Min.X + 20., Y), FVector2D(Face.Max.X - 20., Y + Row - 6.)));
        }
    }
    for (int32 I = 0; I < Faces.Num(); ++I) { Out.Emplace(FHit{EHit::Card, I}, Faces[I]); }
    const double Y = PickCardTop + PickCardH + 26.;
    double X = Size.X * .5 - 330.;
    if (!Cards.IsEmpty())
    {
        Out.Emplace(FHit{EHit::Reroll, 0}, FBox2D(FVector2D(X, Y), FVector2D(X + 210., Y + 46.)));
        if (!bFamily) { Out.Emplace(FHit{EHit::Skip, 0}, FBox2D(FVector2D(X + 225., Y), FVector2D(X + 435., Y + 46.))); }
    }
    Out.Emplace(FHit{EHit::Arrange, 0}, FBox2D(FVector2D(X + 450., Y), FVector2D(X + 660., Y + 46.)));
    return Out;
}

ULDBrawlPick::FHit ULDBrawlPick::HitAt(const FGeometry& Geometry, FVector2D Absolute) const
{
    const FVector2D At(Geometry.AbsoluteToLocal(Absolute));
    for (const TPair<FHit, FBox2D>& Each : Boxes(FVector2D(Geometry.GetLocalSize()))) { if (Each.Value.IsInside(At)) { return Each.Key; } }
    return FHit();
}

bool ULDBrawlPick::ProbeBox(EPart Part, int32 Index, FVector2D& OutAbsolute) const
{
    static_assert(uint8(EPart::Card) == uint8(EHit::Card) && uint8(EPart::Arrange) == uint8(EHit::Arrange), "The parts are the page's hits.");
    if (!bShown || !GetCachedWidget().IsValid()) { return false; }
    const FHit Hit{EHit(uint8(Part)), Index};
    for (const TPair<FHit, FBox2D>& Each : Boxes(FVector2D(GetCachedGeometry().GetLocalSize())))
    {
        if (Each.Key == Hit) { OutAbsolute = FVector2D(GetCachedGeometry().LocalToAbsolute(Each.Value.GetCenter())); return true; }
    }
    return false;
}

bool ULDBrawlPick::IsHit(FVector2D Absolute) const
{
    // The whole page takes the pointer: nobody walks or strikes in the pick window.
    return bShown && GetCachedGeometry().IsUnderLocation(Absolute);
}

bool ULDBrawlPick::HandleKey(int32 Index)
{
    if (!bShown || Index == INDEX_NONE) { return false; }
    if (Cards.IsValidIndex(Asking)) { if (Cards[Asking].Elements.IsValidIndex(Index)) { Click({EHit::Element, Index}); } return true; }
    if (Cards.IsValidIndex(Index)) { Click({EHit::Card, Index}); }
    return true;
}

FReply ULDBrawlPick::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Event.GetEffectingButton() == EKeys::RightMouseButton && Asking != INDEX_NONE) { Asking = INDEX_NONE; return FReply::Handled(); }
    if (Event.GetEffectingButton() == EKeys::LeftMouseButton) { Click(HitAt(Geometry, FVector2D(Event.GetScreenSpacePosition()))); }
    return FReply::Handled();
}

FReply ULDBrawlPick::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
    const FHit Hit = HitAt(Geometry, FVector2D(Event.GetScreenSpacePosition()));
    if (!(Hit == Hovered))
    {
        Hovered = Hit;
        HoveredAt = FPlatformTime::Seconds();
        if (Hit.Kind != EHit::None) { LDWidgets::PlayCue(this, ELDAudioCue::UIHover); }
    }
    return FReply::Handled();
}

void ULDBrawlPick::NativeOnMouseLeave(const FPointerEvent& Event)
{
    Super::NativeOnMouseLeave(Event);
    Hovered = FHit();
}

void ULDBrawlPick::Click(const FHit& Hit)
{
    ULDChoicesPanel* Tray = Choices.Get();
    if (!Tray) { return; }
    switch (Hit.Kind)
    {
    case EHit::Card:
        if (!Cards.IsValidIndex(Hit.Index) || Tray->HasPendingRequest()) { return; }
        if (!Cards[Hit.Index].Elements.IsEmpty())
        {
            Asking = Asking == Hit.Index ? INDEX_NONE : Hit.Index;
            LDWidgets::PlayCue(this, ELDAudioCue::UIChoose);
            return;
        }
        Take(Hit.Index, ELDDemoElement::None);
        return;
    case EHit::Element:
        if (Cards.IsValidIndex(Asking) && Cards[Asking].Elements.IsValidIndex(Hit.Index)) { Take(Asking, Cards[Asking].Elements[Hit.Index]); }
        return;
    case EHit::Reroll: Asking = INDEX_NONE; Tray->RerollCards(Offer); return;
    case EHit::Skip: Asking = INDEX_NONE; Tray->SkipCards(Offer); return;
    case EHit::Arrange: if (Arrange) { Arrange(); } return;
    default: Asking = INDEX_NONE; return;
    }
}

void ULDBrawlPick::Take(int32 Index, ELDDemoElement Element)
{
    ULDChoicesPanel* Tray = Choices.Get();
    if (!Tray || !Cards.IsValidIndex(Index)) { return; }
    const FCard& Card = Cards[Index];
    // The same places as a click on the build page: a chosen element or a pinned card names its row, the rest take the default.
    const bool bNamed = !bFamily && Card.bInstalls && (Card.bPinned || Element != ELDDemoElement::None);
    const bool bTaken = bNamed && Card.Host >= 1 && Card.Host <= 3 ? Tray->PickCardOn(Offer, Index, uint8(Card.Host - 1), Element)
        : Tray->PickCard(Offer, Index, true, Element);
    if (bTaken) { Sent = Index; SentAt = FPlatformTime::Seconds(); Asking = INDEX_NONE; LDWidgets::PlayCue(this, ELDAudioCue::UIPickup); }
}

void ULDBrawlPick::PaintBuild(const LDUIPaint::FContext& P, int32 Layer, const LDBrawlPick::FBuild& Build, const FBox2D& Box) const
{
    using namespace LDBroadcastPaint;
    FillSlab(P, Layer, Box, LDBroadcast::Ink.CopyWithNewOpacity(.9f), Build.bSelf, !Build.bSelf);
    const FLinearColor Ink = Build.bSelf ? LDBroadcast::Orange : Build.Seat >= 0 && Build.Seat < 8 ? LDBroadcast::SeatInk(uint8(Build.Seat)) : LDBroadcast::Grey;
    Rule(P, Layer + 1, Box.Min, FVector2D(Box.Max.X, Box.Min.Y), Ink, 3.f);
    const float X = float(Box.Min.X) + 28.f, Right = float(Box.Max.X) - 28.f;
    const FString Head = Build.bSelf ? FString(TEXT("你")) : Build.Name;
    Text(P, Layer + 2, Head, PickHeavy(24.f), FVector2D(X, Box.Min.Y + 24.), LDBroadcast::White, FVector2D(0., .5));
    Text(P, Layer + 2, Build.Family, PickHeavy(24.f), FVector2D(X + PickWidth(Head, PickHeavy(24.f)) + 16.f, Box.Min.Y + 24.), Ink, FVector2D(0., .5));
    for (int32 SkillRow = 0; SkillRow < 3; ++SkillRow)
    {
        const LDBrawlPick::FSkill& Skill = Build.Skills[SkillRow];
        const float Y = float(Box.Min.Y) + 46.f + SkillRow * 34.f;
        const FBox2D Icon(FVector2D(X, Y), FVector2D(X + 30., Y + 30.));
        const FBox2D Key(FVector2D(X + 36., Y + 4.), FVector2D(X + 60., Y + 26.));
        PickIcon(P, Layer + 2, Icon, Skill.bEmpty ? FString() : Skill.IconId, Skill.Name);
        Block(P, Layer + 2, Key, LDBroadcast::White);
        Text(P, Layer + 3, Skill.Key, PickHeavy(16.f), Key.GetCenter(), LDBroadcast::Ink, FVector2D(.5, .5));
        Text(P, Layer + 2, Skill.bEmpty ? FString(TEXT("空")) : Skill.Name, PickHeavy(18.f), FVector2D(X + 72., Y + 15.), LDBroadcast::White, FVector2D(0., .5));
        const float From = X + 72.f + FMath::Max(130.f, PickWidth(Skill.Name, PickHeavy(18.f)) + 16.f);
        const FSlateFontInfo Font = PickPlain(17.f);
        const TArray<FString> Line = LDBrawlPick::Wrap(Skill.Cards.IsEmpty() ? FString(TEXT("还没有牌")) : Skill.Cards, Right - From, 1, [&Font](const FString& Piece) { return PickWidth(Piece, Font); });
        if (!Line.IsEmpty()) { Text(P, Layer + 2, Line[0], Font, FVector2D(From, Y + 15.), LDBroadcast::Grey, FVector2D(0., .5)); }
    }
    const FSlateFontInfo Font = PickPlain(17.f);
    const TArray<FString> Body = LDBrawlPick::Wrap(TEXT("身上：") + (Build.Body.IsEmpty() ? FString(TEXT("没有牌")) : Build.Body), Right - X, 1, [&Font](const FString& Piece) { return PickWidth(Piece, Font); });
    if (!Body.IsEmpty()) { Text(P, Layer + 2, Body[0], Font, FVector2D(X, Box.Max.Y - 16.), LDBroadcast::Grey, FVector2D(0., .5)); }
}

void ULDBrawlPick::PaintCard(const LDUIPaint::FContext& P, int32 Layer, int32 Index, const FBox2D& Place, double Now) const
{
    using namespace LDBroadcastPaint;
    const FCard& Card = Cards[Index];
    // Dealt one after another; the taken one stays lit while the others go.
    const float Deal = LDTween::Progress(Now - BatchAt - .07 * Index, LDMotionTokens::Flip, LDTween::ECurve::Back);
    if (Deal <= 0.f) { return; }
    const bool bSent = Sent == Index, bOther = Sent != INDEX_NONE && !bSent;
    const float Away = bOther ? LDTween::Progress(Now - SentAt, .18, LDTween::ECurve::EaseOut) : 0.f;
    const bool bHot = (Hovered.Kind == EHit::Card && Hovered.Index == Index) || Asking == Index || bSent;
    const float Lift = bHot ? 10.f * LDTween::Progress(Now - FMath::Max(HoveredAt, 0.), LDMotionTokens::Enter, LDTween::ECurve::EaseOut) : 0.f;
    const FBox2D Box = Place.ShiftBy(FVector2D(0., (1. - Deal) * 90. - Lift));
    const LDUIPaint::FContext In = P.WithOpacity(FMath::Clamp(Deal, 0.f, 1.f) * (1.f - .8f * Away));
    if (bHot) { In.Halo(Layer, LDUIPaint::EShape::Rounded, Box, 4.f, LDBroadcast::Orange.CopyWithNewOpacity(.35f), 40.f); }
    Block(In, Layer + 1, Box, LDBroadcast::Raised);
    Frame(In, Layer + 3, Box, bHot ? LDBroadcast::Orange : LDBroadcast::White.CopyWithNewOpacity(.22f), bHot ? 3.f : 2.f);
    if (!Card.Family.Name.IsEmpty())
    {
        PaintFamily(In, Layer, Card, Box);
        if (Index < 4 && !PickKeys[Index].IsEmpty())
        {
            const FBox2D Key(FVector2D(Box.Max.X - 58., Box.Min.Y + 20.), FVector2D(Box.Max.X - 20., Box.Min.Y + 58.));
            Frame(In, Layer + 2, Key, LDBroadcast::White.CopyWithNewOpacity(.6f), 2.f);
            Text(In, Layer + 2, PickKeys[Index], PickHeavy(20.f), Key.GetCenter(), LDBroadcast::White, FVector2D(.5, .5));
        }
        if (bSent) { LDFx::Burst(P, Layer + 4, Box, LDBroadcast::Orange, Now - SentAt, 1.15f); }
        return;
    }
    const float X = float(Box.Min.X) + 24.f, W = float(Box.GetSize().X) - 48.f;
    const FBox2D Icon(FVector2D(X, Box.Min.Y + 24.), FVector2D(X + 92., Box.Min.Y + 116.));
    PickIcon(In, Layer + 2, Icon, Card.IconId, Card.Name);
    if (Index < 4 && !PickKeys[Index].IsEmpty())
    {
        const FBox2D Key(FVector2D(Box.Max.X - 58., Box.Min.Y + 20.), FVector2D(Box.Max.X - 20., Box.Min.Y + 58.));
        Frame(In, Layer + 2, Key, LDBroadcast::White.CopyWithNewOpacity(.6f), 2.f);
        Text(In, Layer + 2, PickKeys[Index], PickHeavy(20.f), Key.GetCenter(), LDBroadcast::White, FVector2D(.5, .5));
    }
    float NamePx = 36.f;
    const float NameRoom = W - 108.f;
    while (NamePx > 22.f && PickWidth(Card.Name, PickHeavy(NamePx)) > NameRoom) { NamePx -= 2.f; }
    Text(In, Layer + 2, Card.Name, PickHeavy(NamePx), FVector2D(X + 108., Box.Min.Y + 96.), LDBroadcast::White, FVector2D(0., .5));
    const FSlateFontInfo Body = PickPlain(20.f);
    const auto Wide = [&Body](const FString& Piece) { return PickWidth(Piece, Body); };
    float Y = float(Box.Min.Y) + 134.f;
    for (const FString& Line : LDBrawlPick::Wrap(Card.Text, W, 4, Wide)) { Text(In, Layer + 2, Line, Body, FVector2D(X, Y), LDBroadcast::White); Y += 29.f; }
    // Where it goes, as a band; under it what that key does then.
    const float BandY = float(Box.Min.Y) + 268.f;
    const FBox2D Band(FVector2D(Box.Min.X, BandY), FVector2D(Box.Max.X, BandY + 40.));
    Block(In, Layer + 2, Band, Card.bInstalls ? LDBroadcast::Orange : LDBroadcast::White.CopyWithNewOpacity(.12f));
    const TArray<FString> Where = LDBrawlPick::Wrap(Card.Place, W, 1, Wide);
    Text(In, Layer + 3, Where.IsEmpty() ? FString() : Where[0], PickHeavy(Card.bInstalls ? 23.f : 19.f), FVector2D(X, Band.GetCenter().Y), Card.bInstalls ? LDBroadcast::Ink : LDBroadcast::Grey, FVector2D(0., .5));
    if (Asking != Index)
    {
        const FSlateFontInfo Small = PickPlain(18.f);
        const auto Narrow = [&Small](const FString& Piece) { return PickWidth(Piece, Small); };
        Y = BandY + 52.f;
        int32 Left = 5;
        for (const FString& Change : Card.After)
        {
            for (const FString& Line : LDBrawlPick::Wrap(Change, W, Left, Narrow)) { Text(In, Layer + 2, Line, Small, FVector2D(X, Y), LDBroadcast::White.CopyWithNewOpacity(.86f)); Y += 26.f; --Left; }
            if (Left <= 0) { break; }
        }
        if (!Card.RadarLine.IsEmpty())
        {
            const bool bDone = Card.Radar == LDBuildRing::ERadar::Completes;
            const FBox2D Foot(FVector2D(Box.Min.X, Box.Max.Y - 40.), Box.Max);
            Block(In, Layer + 2, Foot, bDone ? LDBrawlStyle::Neon.CopyWithNewOpacity(.9f) : LDBrawlStyle::Bulb.CopyWithNewOpacity(.16f));
            const FString Said = bDone ? TEXT("就差这一张 · ") + Card.RadarLine.Replace(TEXT("★ "), TEXT("")) : Card.RadarLine;
            const TArray<FString> Line = LDBrawlPick::Wrap(Said, W, 1, Narrow);
            Text(In, Layer + 3, Line.IsEmpty() ? FString() : Line[0], PickHeavy(18.f), FVector2D(X, Foot.GetCenter().Y), bDone ? LDBroadcast::Ink : LDBrawlStyle::Bulb, FVector2D(0., .5));
        }
    }
    if (bSent) { LDFx::Burst(P, Layer + 4, Box, LDBroadcast::Orange, Now - SentAt, 1.15f); }
}

void ULDBrawlPick::PaintFamily(const LDUIPaint::FContext& In, int32 Layer, const FCard& Card, const FBox2D& Box) const
{
    using namespace LDBroadcastPaint;
    const float X = float(Box.Min.X) + 24.f, W = float(Box.GetSize().X) - 48.f;
    float NamePx = 50.f;
    while (NamePx > 28.f && PickWidth(Card.Family.Name, PickHeavy(NamePx)) > W - 50.f) { NamePx -= 2.f; }
    Text(In, Layer + 2, Card.Family.Name, PickHeavy(NamePx), FVector2D(X, Box.Min.Y + 52.), LDBroadcast::White, FVector2D(0., .5));
    const FSlateFontInfo Body = PickPlain(20.f), Small = PickPlain(18.f);
    const auto Wide = [&Body](const FString& Piece) { return PickWidth(Piece, Body); };
    const auto Narrow = [&Small](const FString& Piece) { return PickWidth(Piece, Small); };
    float Y = float(Box.Min.Y) + 92.f;
    for (const FString& Line : LDBrawlPick::Wrap(Card.Family.How, W, 2, Wide)) { Text(In, Layer + 2, Line, Body, FVector2D(X, Y), LDBroadcast::Orange); Y += 29.f; }
    // Its three skills.
    for (int32 SkillRow = 0; SkillRow < 3; ++SkillRow)
    {
        const LDBrawlPick::FSkill& Skill = Card.Family.Skills[SkillRow];
        const double Row = Box.Min.Y + 160. + SkillRow * 52.;
        const FBox2D Icon(FVector2D(X, Row), FVector2D(X + 44., Row + 44.));
        const FBox2D Key(FVector2D(X + 54., Row + 8.), FVector2D(X + 82., Row + 36.));
        PickIcon(In, Layer + 2, Icon, Skill.IconId, Skill.Name);
        Block(In, Layer + 2, Key, LDBroadcast::White);
        Text(In, Layer + 3, Skill.Key, PickHeavy(18.f), Key.GetCenter(), LDBroadcast::Ink, FVector2D(.5, .5));
        Text(In, Layer + 2, Skill.Name, PickHeavy(22.f), FVector2D(X + 96., Row + 22.), LDBroadcast::White, FVector2D(0., .5));
    }
    // The core card that comes with it, already on.
    const double Core = Box.Min.Y + 330.;
    const FBox2D Band(FVector2D(Box.Min.X, Core), FVector2D(Box.Max.X, Core + 36.));
    Block(In, Layer + 2, Band, LDBroadcast::Orange);
    Text(In, Layer + 3, TEXT("送这张牌，已经装好"), PickHeavy(19.f), FVector2D(X, Band.GetCenter().Y), LDBroadcast::Ink, FVector2D(0., .5));
    const FBox2D Icon(FVector2D(X, Core + 50.), FVector2D(X + 64., Core + 114.));
    PickIcon(In, Layer + 2, Icon, Card.IconId, Card.Name);
    Text(In, Layer + 2, Card.Name, PickHeavy(22.f), FVector2D(X + 78., Core + 62.), LDBroadcast::White, FVector2D(0., .5));
    Y = float(Core) + 80.f;
    for (const FString& Line : LDBrawlPick::Wrap(Card.Text, W - 78.f, 3, Narrow)) { Text(In, Layer + 2, Line, Small, FVector2D(X + 78., Y), LDBroadcast::White.CopyWithNewOpacity(.86f)); Y += 25.f; }
}

int32 ULDBrawlPick::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Elements,
    int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
    const int32 Base = Super::NativePaint(Args, Geometry, Culling, Elements, Layer, Style, bEnabled);
    if (!bShown) { return Base; }
    using namespace LDBroadcastPaint;
    const double Now = FPlatformTime::Seconds();
    const LDUIPaint::FContext P(Elements, Base, Geometry, Style.GetColorAndOpacityTint().A * LDTween::Progress(Now - ShownAt, .16, LDTween::ECurve::EaseOut));
    const FVector2D Size(Geometry.GetLocalSize());
    const float Cx = float(Size.X) * .5f;
    Block(P, Base, FBox2D(FVector2D::ZeroVector, Size), LDBroadcast::Ink.CopyWithNewOpacity(.72f));
    const float Slide = LDTween::Progress(Now - ShownAt, LDMotionTokens::Flip, LDTween::ECurve::EaseOut);
    const FVector2D Out((1. - Slide) * 60., 0.);
    PaintBuild(P, Base + 1, Mine, FBox2D(FVector2D(Cx - 16. - PickBuildW, PickBuildTop), FVector2D(Cx - 16., PickBuildTop + PickBuildH)).ShiftBy(-Out));
    if (!Theirs.Name.IsEmpty()) { PaintBuild(P, Base + 1, Theirs, FBox2D(FVector2D(Cx + 16., PickBuildTop), FVector2D(Cx + 16. + PickBuildW, PickBuildTop + PickBuildH)).ShiftBy(Out)); }
    const FString Title = bFamily ? FString(TEXT("选一种打法 · 三个技能都换成它的，选完再发牌")) : Cards.IsEmpty() ? FString(TEXT("选完了，等开打")) : Waiting > 1 ? FString::Printf(TEXT("选一张 · 后面还有 %d 组"), Waiting - 1) : FString(TEXT("选一张 · 这是最后一组"));
    Text(P, Base + 1, Title, PickHeavy(26.f), FVector2D(Cx, PickBuildTop + PickBuildH + 34.f), LDBroadcast::White, FVector2D(.5, .5));
    const TArray<FBox2D> Faces = LDBrawlPick::CardBoxes(Cards.Num(), Size);
    for (int32 I = 0; I < Cards.Num(); ++I) { PaintCard(P, Base + 2, I, Faces[I], Now); }
    for (const TPair<FHit, FBox2D>& Each : Boxes(Size))
    {
        const bool bHot = Hovered == Each.Key;
        if (Each.Key.Kind == EHit::Element)
        {
            Block(P, Base + 7, Each.Value, bHot ? LDBroadcast::Orange : LDBroadcast::White.CopyWithNewOpacity(.14f));
            Text(P, Base + 8, LDHUD::ElementName(Cards[Asking].Elements[Each.Key.Index]), PickHeavy(22.f), Each.Value.GetCenter(), bHot ? LDBroadcast::Ink : LDBroadcast::White, FVector2D(.5, .5));
            continue;
        }
        if (Each.Key.Kind == EHit::Card) { continue; }
        const bool bReroll = Each.Key.Kind == EHit::Reroll, bOff = bReroll && Rerolls <= 0;
        const FString Label = bReroll ? (bOff ? FString(TEXT("重抽用完了")) : FString::Printf(TEXT("重抽 · 剩 %d 次"), Rerolls))
            : Each.Key.Kind == EHit::Skip ? FString::Printf(TEXT("不要 · 得 %d 点"), SkipPoints) : FString(TEXT("打开构筑"));
        Block(P, Base + 3, Each.Value, bHot && !bOff ? LDBroadcast::White : LDBroadcast::Ink.CopyWithNewOpacity(.9f));
        Frame(P, Base + 4, Each.Value, LDBroadcast::White.CopyWithNewOpacity(bOff ? .12f : .4f), 2.f);
        Text(P, Base + 4, Label, PickHeavy(19.f), Each.Value.GetCenter(), bOff ? LDBroadcast::Grey.CopyWithNewOpacity(.5f) : bHot ? LDBroadcast::Ink : LDBroadcast::White, FVector2D(.5, .5));
    }
    return Base + 12;
}
