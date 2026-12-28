#pragma once
// Schools of fish near the coast: a gift for a good dive, never needed. Deterministic by seed.
// Each step of the game:
//   schools.step(Flight::dt, coast);
//   if (bird.state().splash) schools.splash(bird.state().pos);
//   if (schools.catchAt(bird.state()) >= 0) bird.feed();
#include <cstdint>
#include <vector>

#include "arela/flight.h"
#include "arela/terrain.h"

namespace arela {

struct School {
    Vec3 center{0, 0, 0}; // z = -depth
    double radius = 10;   // m
    double depth = 2;     // m, 1..5
    double density = 0.5; // 0..1, for the birds, the glints and the fish drawn
    Vec3 fright{0, 0, 0}; // m/s, away from the last splash
};

struct FishSign {
    int school = -1;         // -1: there are none
    double distance = 0;     // m over the ground plane
    Vec3 direction{0, 0, 0}; // horizontal, length 1; zero right above
};

class FishSchools {
  public:
    static constexpr int count = 12;
    static constexpr double nearShore = 40, offShore = 600; // m, where they start

    // coast: distance to the shoreline, positive at sea (a *_coastdist raster). The schools are
    // shared out among the anchors, within spread metres of each; one with no water there is left
    // out.
    void reset(std::uint32_t seed, const Terrain &coast,
               const std::vector<Vec3> &anchors = places(), double spread = 1500);
    void step(double dt, const Terrain &coast);
    void splash(const Vec3 &pos);
    // The school a diving bird catches a fish from now, or -1. One fish a dive: none once
    // bird.fish is set.
    int catchAt(const BirdState &bird) const;
    FishSign nearest(const Vec3 &pos) const;
    const std::vector<School> &schools() const { return all; }

    static std::vector<Vec3> places(); // O Limo, Herbeira, Ortegal, Cedeira, Vilarrube

  private:
    std::vector<School> all;
    double time = 0, phase = 0;
};

} // namespace arela
