#pragma once
#include "arela/terrain.h"
#include "arela/weather.h"
#include "arela/wind.h"
#include <cstdint>
#include <vector>

namespace arela {
// Wind over the relief for one weather; build a new one when the weather changes.
class TerrainWind : public Wind {
  public:
    static constexpr double kCell = 16;
    static constexpr double kMaxLift = 6, kMaxSink = 3;

    // Precomputes the box [min, max] (local metres). Outside it there is no lift or sink.
    TerrainWind(const Terrain &terrain, const Weather &weather, double min_x, double min_y,
                double max_x, double max_y, std::uint32_t seed = 1);
    // Air velocity (the direction it moves towards), m/s.
    Vec3 at(const Vec3 &p, double t) const override;
    double gale() const override { return gale_; }

  private:
    struct Cell {
        float surface = 0;            // smoothed ground or sea level
        float lift = 0, lift_top = 0; // updraft and the ground height that causes it
        float sink = 0, sink_top = 0; // lee sink (negative) and its ground height
        float shade = 0;              // a storm passes over what is under this height
    };
    struct Gust {
        double kx, ky, omega, phase, amplitude;
    };
    void shade();
    Cell sample(double x, double y) const;

    double min_x_, min_y_;
    int nx_, ny_;
    std::vector<Cell> cells_;
    double dir_x_, dir_y_, speed_, gust_, gale_;
    Gust along_[4], across_[4];
    Gust eddy_[2][3]; // of a storm: aside and upwards
};
} // namespace arela
