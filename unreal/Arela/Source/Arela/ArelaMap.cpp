#include "ArelaMap.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"

namespace {

constexpr double kLine = 26, kGap = 20, kDot = 6; // height of a name, from its dot, and the dot
constexpr double kBird = 24;                      // from the middle of the arrow to a name
constexpr double kEdge = 8;                       // to the border of the map

// Where a name can be, the best first: its side, or over or under its dot, and how many lines down.
constexpr double kSpots[][2] = {{-1, 0},    {1, 0},    {-1, -.55}, {1, -.55}, {-1, .55}, {1, .55},
                                {-1, -1.1}, {1, -1.1}, {-1, 1.1},  {1, 1.1},  {0, -1},   {0, 1}};

FBox2D Beside(const FVector2D &Dot, double Long, const double (&Spot)[2], double Gap) {
    FVector2D From(Dot.X + Spot[0] * Gap - (Spot[0] < 0 ? Long : 0),
                   Dot.Y + (Spot[1] - 0.5) * kLine);
    if (Spot[0] == 0)
        From = Dot + FVector2D(-Long / 2, Spot[1] * (Gap + kLine / 2) - kLine / 2);
    return FBox2D(From, From + FVector2D(Long, kLine));
}

// One name after another, and back when there is no room for the next. It gives up in the end.
bool Fit(const TArray<TArray<FBox2D>> &Free, const TArray<int32> &Order, int32 Turn,
         TArray<FBox2D> &Taken, int32 &Tries) {
    if (Turn == Order.Num())
        return true;
    if (++Tries > 5000)
        return false;
    for (const FBox2D &Here : Free[Order[Turn]]) {
        const FBox2D Room = Here.ExpandBy(FVector2D(4, 2));
        bool bFree = true;
        for (int32 I = 0; I < Turn && bFree; ++I)
            bFree = !Room.Intersect(Taken[Order[I]]);
        Taken[Order[Turn]] = Here;
        if (bFree && Fit(Free, Order, Turn + 1, Taken, Tries))
            return true;
    }
    return false;
}

TSharedPtr<FSlateDynamicImageBrush> Picture(const TCHAR *Name, const FVector2D &Size) {
    return MakeShared<FSlateDynamicImageBrush>(
        FName(FPaths::ProjectContentDir() / TEXT("Map") / Name), Size);
}

} // namespace

FVector2D ArelaMap::At(const arela::Vec3 &Place) {
    return FVector2D(Place.x - West, North - Place.y) * Scale;
}

TArray<FBox2D> ArelaMap::Labels(const TArray<FArrival> &Places, const FSlateFontInfo &Font,
                                const FVector2D &Bird) {
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const FBox2D Whole(FVector2D(kEdge), FVector2D(Wide - kEdge, High - kEdge));
    TArray<TArray<FBox2D>> Free;
    TArray<int32> Order;
    for (const FArrival &To : Places) {
        TArray<FBox2D> &Mine = Free.AddDefaulted_GetRef();
        Order.Add(Order.Num());
        const double Long = Measure->Measure(To.Name, Font).X;
        const auto Try = [&](const double(&Spot)[2], double Gap) {
            const FBox2D Here = Beside(At(To.Sight), Long, Spot, Gap);
            const bool bCovers = Places.ContainsByPredicate([&](const FArrival &Other) {
                return &Other != &To && Here.ExpandBy(kDot).IsInside(At(Other.Sight));
            });
            if (Whole.IsInside(Here) && !bCovers && !Here.ExpandBy(kBird).IsInside(Bird))
                Mine.Add(Here);
        };
        // Farther from the dot when the bird is on it.
        for (const double Gap : {kGap, kGap + 6})
            for (const auto &Spot : kSpots)
                Try(Spot, Gap);
    }
    Order.StableSort([&Free](int32 A, int32 B) { return Free[A].Num() < Free[B].Num(); });
    TArray<FBox2D> Taken;
    Taken.Init(FBox2D(ForceInit), Places.Num());
    int32 Tries = 0;
    if (!Fit(Free, Order, 0, Taken, Tries) && Bird.X > 0)
        return Labels(Places, Font, FVector2D(-1000)); // under the bird, rather than one on another
    return Taken;
}

int32 ArelaMap::Next(const TArray<FArrival> &Places, int32 From, int32 X, int32 Y) {
    int32 Best = -1;
    double Least = 1e9;
    for (int32 I = 0; I < Places.Num(); ++I) {
        const FVector2D Way = At(Places[I].Sight) - At(Places[From].Sight);
        const double Ahead = Way.X * X + Way.Y * Y, Aside = FMath::Abs(Way.X * Y - Way.Y * X);
        if (I == From || Ahead <= 4 || Aside > 2.5 * Ahead || Ahead + 2 * Aside >= Least)
            continue;
        Least = Ahead + 2 * Aside;
        Best = I;
    }
    return Best;
}

int32 ArelaMap::Nearest(const TArray<FArrival> &Places, const FVector2D &To) {
    int32 Best = 0;
    for (int32 I = 1; I < Places.Num(); ++I)
        if (FVector2D::DistSquared(At(Places[I].Sight), To) <
            FVector2D::DistSquared(At(Places[Best].Sight), To))
            Best = I;
    return Best;
}

void SArelaMap::Construct(const FArguments &Args, const TArray<float> &InGlow) {
    Font = Args._Font;
    Bird = Args._Bird;
    OnHovered = Args._OnHovered;
    OnClicked = Args._OnClicked;
    Glow = &InGlow;
    // Beyond the map it waits at the border.
    Here = ArelaMap::At({Bird.X, Bird.Y, 0});
    Here.X = FMath::Clamp(Here.X, 20.0, ArelaMap::Wide - 20);
    Here.Y = FMath::Clamp(Here.Y, 20.0, ArelaMap::High - 20);
    Names = ArelaMap::Labels(Arrivals(), Font, Here);
    const FVector2D Size(ArelaMap::Wide, ArelaMap::High);
    Coast = Picture(TEXT("coast_940.png"), Size);
    FineCoast = Picture(TEXT("coast_1880.png"), Size);
    Arrow = Picture(TEXT("bird.png"), FVector2D(40));
    Shade = Picture(TEXT("shade.png"), FVector2D(72));
    Shade->DrawAs = ESlateBrushDrawType::Box; // its middle grows with the name, not its ends
    Shade->Margin = FMargin(0.5f);
}

FVector2D SArelaMap::ComputeDesiredSize(float) const {
    return FVector2D(ArelaMap::Wide, ArelaMap::High);
}

int32 SArelaMap::Over(const FVector2D &Point) const {
    const int32 Near = ArelaMap::Nearest(Arrivals(), Point);
    if (FVector2D::Distance(ArelaMap::At(Arrivals()[Near].Sight), Point) < kGap)
        return Near;
    return Names.IndexOfByPredicate([&](const FBox2D &Name) { return Name.IsInside(Point); });
}

int32 SArelaMap::OnPaint(const FPaintArgs &, const FGeometry &Geometry, const FSlateRect &,
                         FSlateWindowElementList &Out, int32 Layer, const FWidgetStyle &Style,
                         bool) const {
    const float Ink = Style.GetColorAndOpacityTint().A;
    const auto Place = [&Geometry](const FVector2D &From, const FVector2D &Size) {
        return Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(From)));
    };
    constexpr ESlateDrawEffect None = ESlateDrawEffect::None;
    FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(),
                               Geometry.Scale > 1.1f ? FineCoast.Get() : Coast.Get(), None,
                               FLinearColor(1, 1, 1, Ink));

    static const FSlateRoundedBoxBrush Dot(FLinearColor::White, FVector2f(12, 12));
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const auto Round = [&](int32 At, const FVector2D &Middle, double Radius, FLinearColor Color) {
        FSlateDrawElement::MakeBox(Out, At, Place(Middle - Radius, FVector2D(2 * Radius)), &Dot,
                                   None, Color);
    };
    for (int32 I = 0; I < Arrivals().Num(); ++I) {
        const float Lit = Glow->IsValidIndex(I) ? FMath::SmoothStep(0.f, 1.f, (*Glow)[I]) : 0;
        const FVector2D Middle = ArelaMap::At(Arrivals()[I].Sight);
        Round(Layer + 2, Middle, 6 + 3 * Lit, FLinearColor(0.002f, 0.005f, 0.008f, 0.45f * Ink));
        Round(Layer + 3, Middle, 4.2 + 2.8 * Lit, FLinearColor(1, 1, 1, (0.8f + 0.2f * Lit) * Ink));

        const FString Name = Arrivals()[I].Name;
        const FBox2D &Box = Names[I];
        const FVector2D From(Box.Min.X, Box.GetCenter().Y - Measure->Measure(Name, Font).Y / 2);
        FSlateDrawElement::MakeBox(
            Out, Layer + 1,
            Place({Box.Min.X - 26, Box.GetCenter().Y - 36}, {Box.GetSize().X + 52, 72}),
            Shade.Get(), None, FLinearColor(1, 1, 1, 0.55f * Ink));
        const auto Write = [&](int32 At, const FVector2D &Off, const FLinearColor &Color) {
            FSlateDrawElement::MakeText(Out, At, Place(From + Off, Box.GetSize()), Name, Font, None,
                                        Color);
        };
        // A soft dark rim holds the letter on the bright land.
        for (const FVector2D Off : {FVector2D(-1, 0), FVector2D(1, 0), FVector2D(0, -1),
                                    FVector2D(0, 1), FVector2D(0, 2)})
            Write(Layer + 2, Off, FLinearColor(0.002f, 0.005f, 0.008f, 0.3f * Ink));
        Write(Layer + 3, FVector2D::ZeroVector, FLinearColor(1, 1, 1, (0.82f + 0.18f * Lit) * Ink));
        // The short horizon of the menu, under the one that is chosen.
        FSlateDrawElement::MakeBox(
            Out, Layer + 3, Place({Box.Min.X, Box.Max.Y}, {Box.GetSize().X * Lit, 1.5}),
            FCoreStyle::Get().GetBrush("WhiteBrush"), None, FLinearColor(1, 1, 1, Lit * Ink));
    }

    FSlateDrawElement::MakeRotatedBox(Out, Layer + 4, Place(Here - 20, FVector2D(40)), Arrow.Get(),
                                      None, float(FMath::DegreesToRadians(Bird.Z)),
                                      TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement,
                                      FLinearColor(1, 1, 1, Ink));
    return Layer + 4;
}

FReply SArelaMap::OnMouseMove(const FGeometry &Geometry, const FPointerEvent &Event) {
    // Slate tells of a mouse that rests, too: the keys may have gone on to another place.
    const int32 Place = Over(FVector2D(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())));
    if (Place >= 0 && !Event.GetCursorDelta().IsNearlyZero())
        OnHovered.ExecuteIfBound(Place);
    return FReply::Unhandled();
}

FReply SArelaMap::OnMouseButtonDown(const FGeometry &Geometry, const FPointerEvent &Event) {
    const int32 Place = Over(FVector2D(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())));
    if (Place < 0 || Event.GetEffectingButton() != EKeys::LeftMouseButton)
        return FReply::Unhandled();
    OnClicked.ExecuteIfBound(Place);
    return FReply::Handled();
}
