#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace arela {
// The shore field baked by tools/geo/shore.py (docs/shore.md).
class ShoreField {
  public:
    struct Point {
        float distance;       // m to the shoreline, positive at sea, cut at 120
        float ground;         // m over the mean sea level
        float extra;          // m of deep water that the swell has lost on its way
        float high;           // height of the swell against that of the open sea
        float turn_x, turn_y; // gradient of the path of the swell
        float sand;           // 1 on a beach, 0 on rock
        float open;           // share of the horizon that is sea
    };

    // Takes the folder. On failure returns false and keeps the previous contents.
    bool load(const std::string &folder);
    // Open sea outside the field.
    Point at(double x, double y) const;
    // Direction of the swell in deep water, which the field was baked for.
    double ahead_x() const { return ahead_x_; }
    double ahead_y() const { return ahead_y_; }

    // The tiling texture of the sea, square, that decides which waves break first. Without it all
    // are alike.
    void set_pattern(std::vector<std::array<std::uint8_t, 4>> pixels);
    std::array<float, 4> pattern(float u, float v) const;

    // The field as one picture for the GPU, read by Scripts/shore_read.hlsl. From the top: the
    // first four channels of the near tiles, kAcross in a row; the other four; the far level, its
    // two halves side by side.
    static constexpr int kAcross = 16;
    struct Atlas {
        int width = 0, height = 0;
        int half = 0;                      // rows of the near tiles, for four channels
        std::vector<std::uint16_t> texels; // four channels
        int count = 0;                     // tiles along each side of the coast
        std::vector<float> tiles;          // column and row in the atlas, lowest extra, its range
        float far_low = 0, far_span = 0;
    };
    Atlas atlas() const;

    struct Rock {
        float x, y;         // on the shoreline
        float out_x, out_y; // towards the sea
    };
    // Points of the shore of rock that the swell reaches, some 4 m apart.
    std::vector<Rock> rocks() const;

  private:
    struct Grid {
        int width = 0, rows = 0;
        std::vector<std::uint16_t> texels; // eight channels
    };
    static Point read(const Grid &grid, size_t first, double col, double row, float low,
                      float span);

    Grid near_, far_;
    std::vector<float> tiles_; // column, row, lowest extra and its range
    std::vector<int> index_;
    double ahead_x_ = 0.70710678, ahead_y_ = -0.70710678;
    double west_ = 0, north_ = 0, tile_ = 1, cell_ = 1, far_west_ = 0, far_north_ = 0,
           far_cell_ = 1;
    float far_low_ = 0, far_span_ = 1;
    int count_ = 0;
    std::vector<std::array<std::uint8_t, 4>> pattern_;
    int side_ = 0; // of the pattern
};
} // namespace arela
