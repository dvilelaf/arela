#pragma once

#include "CoreMinimal.h"
#include "arela/terrain.h"
#include "arela/weather.h"

struct FRuntimeLod;

// The detailed coast: Nanite tiles of O Limo (250 m, Scripts/limo.py) and of the strip from
// Vilarrube to Ortegal (512 m, Scripts/coast.py), with what stands on them. See docs/rock.md.
namespace ArelaCliff {

// The square that the tiles replace, in the core frame. Its corner is that of limo_1m.
inline const FBox2D kArea(FVector2D(-448, -1000), FVector2D(1552, 1000));

// Whether a file made by tools/rock/footing.py is there and is not older than its source.
bool IsFresh(const FString &Footing, const FString &Source);

// Heights of the strip as it is drawn. Its tiles stand on whole multiples of their side.
class FStrip final : public arela::Terrain {
  public:
    bool Load(const FString &Folder); // derived/strip
    // Over the square of O Limo its own raster knows better.
    bool Contains(double X, double Y) const {
        return !kArea.IsInside({X, Y}) && Find(X, Y) != nullptr;
    }
    // Whether a tile is drawn there, that of O Limo included.
    bool Covers(double X, double Y) const { return Find(X, Y) != nullptr; }
    double height(double X, double Y) const override;
    const TArray<FIntPoint> &GetTiles() const { return Places; } // column, row
    FVector2D Corner(const FIntPoint &Place) const { return South + FVector2D(Place) * kTile; }

    static constexpr double kTile = 512; // m

  private:
    const int32 *Find(double X, double Y) const;

    FVector2D South = FVector2D::ZeroVector; // the south-west corner of the first tile
    TArray<FIntPoint> Places;
    TMap<FIntPoint, int32> Index;
    int32 Side = 0; // heights along a tile
    TArray<float> Heights;
};

// Adds the tiles of O Limo to an actor at the origin. False if they have not been made: then the
// relief of the raster has to cover the square too.
bool Build(AActor &Owner);

// The tiles of the strip, its woods and its houses.
void BuildStrip(AActor &Owner, const FStrip &Strip);

// How wet the ground is: Rain from 0 to 1, Swell in metres (significant height).
void Wet(UWorld &World, double Rain, double Swell);

// The air among the trees: its speed (m/s) and the way it has gone (m), east and north.
void Blow(UWorld &World, const FVector2D &Wind, const FVector2D &Travel);

// Cuts the square out of a grid of relief whose corner is at Corner: triangles inside it go, and
// those across its border end exactly there. Positions are in Unreal's frame, relative to Corner.
void CutOut(FRuntimeLod &Lod, const FVector2D &Corner, const arela::Terrain &Terrain);

} // namespace ArelaCliff
