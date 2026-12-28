#pragma once
#include "arela/terrain.h"
#include <string>
#include <vector>

namespace arela {
// Heightfield in the docs/formats.md terrain raster format: <name>.f32 plus <name>.json.
class RasterTerrain : public Terrain {
  public:
    static constexpr double kOutside = -30;
    static constexpr float kNoData = -9999;

    // Takes the path of the .f32 file. On failure returns false and keeps the previous contents.
    bool load(const std::string &f32_path);
    bool contains(double x, double y) const;
    // Bilinear; kOutside outside the raster, and no-data pixels count as kOutside.
    double height(double x, double y) const override;

  private:
    int width_ = 0, rows_ = 0;
    double cell_ = 1, east0_ = 0, north0_ = 0;
    std::vector<float> data_;
};
} // namespace arela
