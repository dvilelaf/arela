#pragma once
#include "arela/sea.h"
#include "arela/shore.h"
#include "arela/vec.h"
#include "arela/weather.h"
#include <cstdint>
#include <vector>

namespace arela {
// One Gerstner component. For the rest point p0 at time t:
//   theta = k * dot(dir, p0) - omega * t + phase
//   horizontal offset += dir * steepness * amplitude * cos(theta)
//   z                 += amplitude * sin(theta)
// Over a ShoreField only the waves of the wind move so, smaller in shelter and in the shallows. The
// swell goes through Scripts/shore.hlsl (docs/shore.md), in the open sea too, so the two never
// join.
struct Wave {
    double amplitude;    // m
    double dir_x, dir_y; // unit travel direction (east, north)
    double k;            // rad/m
    double omega;        // rad/s, omega^2 = g k
    double phase;        // rad
    double steepness;    // Gerstner Q in 0..1
    bool swell = false;  // of the swell, not of the wind
};

// The sea of one weather; the same Gerstner sum for the bird and for the GPU.
class Ocean : public Sea {
  public:
    static constexpr int kMaxWaves = 48; // twice as many while two seas blend

    // The field (optional) must outlive the ocean.
    explicit Ocean(const Weather &weather, std::uint32_t seed = 1,
                   const ShoreField *shore = nullptr);

    // One sea turning into another: s = 0 is a, s = 1 is b. The waves of both stay, with their own
    // phases, and only their amplitudes change, so nothing jumps however long the game has run.
    Ocean(const Ocean &a, const Ocean &b, double s);

    // The swell first.
    const std::vector<Wave> &waves() const { return waves_; }
    int swells() const { return swells_; }

    // What shore.hlsl needs to know, besides the waves, at an anchor (x, y) and a time.
    struct Frame {
        float pulse, usual;     // rad/s and significant height of the swell
        float rank_x, rank_y;   // luck of the waves, in turns of the texture
        float grain_x, grain_y; // the anchor over 47 m, its fraction
    };
    Frame frame(double x, double y, double t) const;

    // How the swell strikes at a point of the shore.
    struct Strike {
        double hit; // m of wave against the rock
        double age; // s since the crest
    };
    Strike strike(double x, double y, double t) const;

    // Offset of the surface particle whose rest position is (x, y).
    Vec3 displacement(double x, double y, double t) const;
    // Surface height at the world position (x, y).
    double height(double x, double y, double t) const override;

  private:
    void sort();

    std::vector<Wave> waves_;
    int swells_ = 0;
    double pulse_ = 0, usual_ = 0;
    const ShoreField *shore_;
};
} // namespace arela
