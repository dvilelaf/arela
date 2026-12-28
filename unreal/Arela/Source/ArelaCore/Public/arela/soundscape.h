#pragma once
#include "arela/terrain.h"
#include "arela/vec.h"
#include "arela/voice.h"
#include <cstdint>
#include <memory>

namespace arela {
// What the bird and the world sound like right now.
struct SoundInput {
    double airspeed = 0;    // m/s
    double fold = 0;        // 0 = wings spread, 1 = tucked
    double load_factor = 1; // g
    double stroke = 0;      // wing position: +1 top, -1 bottom, 0 gliding; beats on the way down
    double bank = 0;        // rad, positive = right wing down
    double height_over_sea = 100; // m
    double rock_distance = 1e4;   // m to the nearest wall, from wallDistance()
    double sea_hs = 0;            // m
    double wind_mps = 0;
    double rain = 0;      // 0..1
    double coast_pan = 0; // where the coast is: -1 left, +1 right
    bool underwater = false;
    bool floating = false; // only the music cares
    bool perched = false;  // at rest nothing echoes
    bool splash = false;   // one splash per false -> true change
    Voice voice;           // of the bird that flies
};

// Metres to the nearest rock that stands up beside the bird, steep and higher than it; 1e4 if there
// is none within 100 m. The ground under it is no wall.
double wallDistance(const Terrain &terrain, const Vec3 &pos);

// Procedural stereo sound. set() belongs to one thread (game), render() to another (audio):
// neither blocks the other, and render() does not allocate.
class Soundscape {
  public:
    Soundscape(double rate, uint32_t seed);
    ~Soundscape();
    void set(const SoundInput &in);
    void render(float *interleaved_stereo, int frames);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace arela
