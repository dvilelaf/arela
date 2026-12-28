#pragma once

#include "ArelaArrival.h"
#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Widgets/SLeafWidget.h"

struct FSlateDynamicImageBrush;

DECLARE_DELEGATE_OneParam(FArelaPlace, int32);

// The small map of "go to": the coast that tools/geo/chart.py draws, seen from above with the north
// up. Sizes are for a screen 1080 high.
namespace ArelaMap {

constexpr double West = -17600, South = -15400, East = 8000, North = 5000; // as in chart.py, m
constexpr double High = 940, Scale = High / (North - South), Wide = Scale * (East - West);

FVector2D At(const arela::Vec3 &Place);
// Where each name is written: beside its place, whole, and over no other one nor the bird, that is
// at a point of the map.
TArray<FBox2D> Labels(const TArray<FArrival> &Places, const FSlateFontInfo &Font,
                      const FVector2D &Bird);
// The place that comes next in a direction, or -1. X to the right and Y down, one of them 0.
int32 Next(const TArray<FArrival> &Places, int32 From, int32 X, int32 Y);
int32 Nearest(const TArray<FArrival> &Places, const FVector2D &To);

} // namespace ArelaMap

class SArelaMap : public SLeafWidget {
  public:
    SLATE_BEGIN_ARGS(SArelaMap) {}
    SLATE_ARGUMENT(FSlateFontInfo, Font)
    SLATE_ARGUMENT(FVector, Bird)       // east and north, m, and where it looks, degrees
    SLATE_EVENT(FArelaPlace, OnHovered) // the mouse is on one of the Arrivals
    SLATE_EVENT(FArelaPlace, OnClicked)
    SLATE_END_ARGS()

    void Construct(const FArguments &Args, const TArray<float> &InGlow);

    int32 Over(const FVector2D &Point) const; // the place there, by its dot or its name, or -1
    const TArray<FBox2D> &GetLabels() const { return Names; }

    virtual FVector2D ComputeDesiredSize(float) const override;
    virtual int32 OnPaint(const FPaintArgs &Args, const FGeometry &Geometry, const FSlateRect &Cull,
                          FSlateWindowElementList &Out, int32 Layer, const FWidgetStyle &Style,
                          bool bEnabled) const override;
    virtual FReply OnMouseMove(const FGeometry &Geometry, const FPointerEvent &Event) override;
    virtual FReply OnMouseButtonDown(const FGeometry &Geometry,
                                     const FPointerEvent &Event) override;

  private:
    FArelaPlace OnHovered, OnClicked;
    FSlateFontInfo Font;
    FVector Bird;
    FVector2D Here; // the bird on the map
    TArray<FBox2D> Names;
    const TArray<float> *Glow = nullptr; // 0..1, of each place; the pause has it
    TSharedPtr<FSlateDynamicImageBrush> Coast, FineCoast, Arrow, Shade;
};
