#include "arela/boundary.h"

#include <algorithm>
#include <cmath>

#include "check.h"

using namespace arela;

namespace {

struct Steady : Wind {
    Vec3 v{0, 0, 0};
    Vec3 at(const Vec3 &, double) const override { return v; }
};
struct Open : Terrain {
    double height(double, double) const override { return -9999; }
};
struct Calm : Sea {
    double height(double, double, double) const override { return 0; }
};

// A point of the coast in the middle of the playable stretch, to shoot rays from.
const Vec3 Middle{-6584, -5432, 0};

Vec3 bearing(int i) {
    const double a = i * 3.14159265358979323846 / 4;
    return {std::sin(a), std::cos(a), 0};
}

// The point on the ray from Middle that is `metres` from the coast.
Vec3 outAt(const Vec3 &way, double metres) {
    double lo = 0, hi = 60000;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lo + hi) / 2;
        (BoundaryWind::coastDistance(Middle + way * mid) < metres ? lo : hi) = mid;
    }
    return Middle + way * lo;
}

void zeroInsideAndFullOutside() {
    Steady base;
    base.v = {3, -2, 1};
    const BoundaryWind wind(base);
    const Vec3 places[] = {{750, 184, 300},
                           {-1862, -3349, 50},
                           {3944, 2093, 10},
                           {-10804, -10455, 5},
                           {-12396, -12361, 600}};
    for (const Vec3 &p : places) {
        CHECK(wind.strength(p) == 0);
        CHECK(length(wind.at(p, 7) - base.v) == 0);
    }
    for (int i = 0; i < 8; ++i) {
        const Vec3 p = outAt(bearing(i), 6600);
        CHECK(wind.strength(p) == 1);
        const Vec3 extra = wind.at(p, 3) - base.v;
        CHECK(length(extra) > 20 && length(extra) < 27 && extra.z == 0);
        // Blowing towards home: a step downwind gets nearer the coast.
        CHECK(BoundaryWind::coastDistance(p + wind.inward(p) * 100) < 6600 - 70);
    }
}

void noJumps() {
    const Steady base;
    const BoundaryWind wind(base);
    double worst = 0;
    for (double x = -24000; x <= 16000; x += 173) {
        Vec3 before = wind.at({x, -24000, 100}, 5);
        for (double y = -23999; y <= 14000; y += 1) {
            const Vec3 now = wind.at({x, y, 100}, 5);
            worst = std::max(worst, length(now - before));
            before = now;
        }
    }
    for (double y = -24000; y <= 14000; y += 173) {
        Vec3 before = wind.at({-24000, y, 100}, 5);
        for (double x = -23999; x <= 16000; x += 1) {
            const Vec3 now = wind.at({x, y, 100}, 5);
            worst = std::max(worst, length(now - before));
            before = now;
        }
    }
    CHECK(worst < 0.5);
}

struct Trip {
    double end, farthest; // distance to the coast
    bool back, crash;
};

// From just inside, straight out at 18 m/s for 90 s, hands off the roll.
Trip fly(int way, double flap, bool guided, const Vec3 &blowing) {
    Steady base;
    const Vec3 out = bearing(way);
    base.v = out * length(blowing);
    const BoundaryWind wind(base);
    const Open ground;
    const Calm sea;
    Flight bird;
    bird.reset(outAt(out, 4800) + Vec3{0, 0, 150}, out * 18);
    Trip trip{0, 0, false, false};
    bool left = false;
    for (int i = 0; i < int(90 / Flight::dt); ++i) {
        FlightInput in;
        in.flap = flap;
        if (guided)
            in = wind.turnBack(in, bird.state(), bird.params);
        bird.step(in, ground, wind, sea, i * Flight::dt);
        trip.end = BoundaryWind::coastDistance(bird.state().pos);
        trip.farthest = std::max(trip.farthest, trip.end);
        trip.crash |= bird.state().crash;
        left |= trip.end > BoundaryWind::playable;
        trip.back = left && trip.end < BoundaryWind::playable;
    }
    return trip;
}

void theBirdComesBack() {
    for (int way = 0; way < 8; ++way)
        for (double flap : {0.0, 1.0}) {
            for (double against : {0.0, 8.0}) { // and with the weather blowing outwards
                const Trip home = fly(way, flap, true, {against, 0, 0});
                CHECK(home.back && !home.crash && home.farthest < 6500);
                if (!(home.back && !home.crash))
                    std::printf("way %d flap %g against %g: end %g farthest %g\n", way, flap,
                                against, home.end, home.farthest);
            }
            // The wind alone, without the lean, still holds the bird near the edge.
            const Trip held = fly(way, flap, false, {0, 0, 0});
            CHECK(!held.crash && held.farthest < 6600 && held.end < 6600);
        }
}

} // namespace

int main() {
    zeroInsideAndFullOutside();
    noJumps();
    theBirdComesBack();
    return check_result();
}
