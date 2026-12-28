#pragma once
// The ends of the world without walls: beyond the playable coast a wind grows that blows the bird
// back. Inside, the wrapped wind is untouched.
#include "arela/flight.h"
#include "arela/wind.h"

namespace arela {

class BoundaryWind : public Wind {
  public:
    static constexpr double playable = 5000; // m around the shoreline
    static constexpr double ramp = 1500;     // m over which the wind grows
    static constexpr double speed = 24;      // m/s at full strength, before gusts
    static constexpr double gust = 0.1;      // share of the speed, at full strength

    explicit BoundaryWind(const Wind &inner) : base(inner) {}
    Vec3 at(const Vec3 &p, double t) const override;
    double gale() const override { return base.gale(); }

    // 0 inside, 1 from ramp metres outside. For the camera, the spray and the sound.
    double strength(const Vec3 &p) const;
    // Horizontal, towards the playable area: length 1, less where two stretches of coast pull
    // apart.
    Vec3 inward(const Vec3 &p) const;
    // The wind alone only stops a bird: it cannot turn it. Pass the player's input through this and
    // outside the area the roll leans towards home, more with the strength.
    FlightInput turnBack(const FlightInput &in, const BirdState &state,
                         const FlightParams &params) const;

    // Metres over the ground plane to the shoreline, Vilarrube to Ortegal.
    static double coastDistance(const Vec3 &p);

  private:
    const Wind &base;
};

} // namespace arela
