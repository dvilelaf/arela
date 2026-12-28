#pragma once
// Gannets that pass in a line over the sea, from beyond where they can be seen to beyond again.
// Deterministic by seed. They go their own way, but they know who flies among them: they scatter
// if he rushes in, and while he stays he has a place in the line, with one of them on each side.
// If he is left behind they wait for him or come back, for some minutes.
#include <cstdint>
#include <random>
#include <vector>

#include "arela/terrain.h"
#include "arela/vec.h"

namespace arela {

// How the wings are held, in radians: positive lifts them. All zero is the mesh as it was modelled.
struct Wing {
    double arm = 0;   // the whole wing, at the shoulder
    double hand = 0;  // the outer half, at the wrist, on top of it
    double sweep = 0; // the outer half drawn back
    double twist = 0; // leading edge down
};

struct FlockBird {
    Vec3 pos{0, 0, 0};
    Vec3 forward{1, 0, 0}; // length 1
    double bank = 0;       // rad, positive to the right
    double size = 1;       // 0 while it is too far to be seen
    double look = 0;       // rad, the head turned to the right
    Wing wing;
};

// Somebody who flies near them.
struct Guest {
    Vec3 pos{0, 0, 0}, speed{0, 0, 0}; // m, m/s
};

class PassingFlock {
  public:
    static constexpr double unseen = 2600; // m from the eye: there they begin and end
    static constexpr double clearance = 9; // m over the ground and the mean sea, at least

    explicit PassingFlock(std::uint32_t seed = 1) : random(seed) {}

    // With dt 0 they stand still. coast: distance to the shoreline, positive at sea. ground:
    // heights. eyeSpeed in m/s.
    void step(double dt, const Vec3 &eye, const Vec3 &eyeSpeed, const Terrain &coast,
              const Terrain &ground, const Guest *guest = nullptr);
    // Puts one there now, whoever is looking; azimuth in radians from the north to the east.
    void place(const Vec3 &at, double azimuth, const Terrain &coast, const Terrain &ground);
    const std::vector<FlockBird> &birds() const { return shown; } // empty between flocks
    double company() const { return joined; } // 0 on their own .. 1 with the guest as one of them

  private:
    struct Member {
        double gap, side, tempo; // m behind the one ahead, m, beats a second
        double seed[4];          // 0..1
        double phase = 0;        // rad, of the beat
        double look = 0;         // rad
        double turn = 0;         // rad/s
        Vec3 pos{0, 0, 0}, speed{0, 0, 0}, push{0, 0, 0}; // m, m/s, m/s2
    };
    double any(double from, double to);
    void gather(const Vec3 &start, double azimuth);
    bool meet(const Vec3 &eye, const Vec3 &eyeSpeed, const Terrain &coast, const Terrain &ground);
    void extend(const Terrain &coast, const Terrain &ground);
    Vec3 on(double way) const;
    double beating(const Member &member, int place) const;
    Vec3 line(int place) const;
    Vec3 slot(int place) const;
    bool open(const Vec3 &from, const Vec3 &to, const Terrain &ground) const;
    void welcome(double dt, const Guest *guest, const Terrain &coast, const Terrain &ground);
    void part(const Terrain &coast, const Terrain &ground);
    void fly(Member &member, const Vec3 &to, const Vec3 &going, double dt,
             const Terrain &ground) const;
    void show(double dt, const Vec3 *eye, const Guest *guest, const Terrain &ground);

    std::mt19937 random;
    std::vector<Vec3> nodes; // of the way, one every so many metres; the birds fly a spline
    std::vector<Member> members;
    std::vector<FlockBird> shown;
    double flown = 0, time = 0, wait = 12; // m, s, s
    double due = 0;                        // m to fly until it is near the eye
    double level = 25;                     // m over the sea
    double course = 0, wander = 0;         // rad: where to, and the turn it is in
    Vec3 him{0, 0, 0}, hisSpeed{0, 0, 0};  // the guest, or the eye without him: m, m/s
    double fond = 0;                       // s that they will still look for him
    bool met = false;                      // he has been near this flock
    double pace = 0, joined = 0;           // m/s; see company()
    double beside = 0, height = 0;         // the course of the guest, rad, and his height, m
    int host = -1;                         // the guest flies behind this one; -1 without him
    double curve = 0;                      // 1/m, of his way, positive to the right
};

} // namespace arela
