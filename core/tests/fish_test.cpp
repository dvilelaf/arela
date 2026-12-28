#include "arela/fish.h"
#include "check.h"

#include <cmath>

using namespace arela;

namespace {

// Land south of y = 0; a rock islet at sea.
struct Coast : Terrain {
    double height(double x, double y) const override {
        return std::fmin(y, std::hypot(x - 200, y - 200) - 50);
    }
};
struct Flat : Terrain {
    double height(double, double) const override { return -30; }
};
struct Still : Wind {
    Vec3 at(const Vec3 &, double) const override { return {0, 0, 0}; }
};
struct Level : Sea {
    double height(double, double, double) const override { return 0; }
};

const Coast coast;
const std::vector<Vec3> anchors{{0, 100, 0}, {800, 200, 0}};

void placesAndDrift() {
    FishSchools a, b, c;
    a.reset(7, coast, anchors, 400);
    b.reset(7, coast, anchors, 400);
    c.reset(8, coast, anchors, 400);
    CHECK(int(a.schools().size()) == FishSchools::count);
    CHECK(a.schools()[0].center.x != c.schools()[0].center.x);
    const Vec3 start = a.schools()[0].center;
    bool wet = true;
    for (int i = 0; i < 40000; ++i) { // over an hour
        a.step(0.1, coast);
        b.step(0.1, coast);
        for (const School &s : a.schools())
            wet = wet && coast.height(s.center.x, s.center.y) > 0 && s.depth >= 1 && s.depth <= 5 &&
                  s.radius > 0 && s.density > 0 && s.density <= 1 && s.center.z == -s.depth;
    }
    CHECK(wet);
    CHECK(length(a.schools()[0].center - start) > 1);
    for (int i = 0; i < FishSchools::count; ++i)
        CHECK(length(a.schools()[i].center - b.schools()[i].center) == 0);

    FishSchools none;
    const Flat land;
    none.reset(1, land);
    CHECK(none.schools().empty() && none.nearest({0, 0, 0}).school == -1);
}

void signsAndSplash() {
    FishSchools f;
    f.reset(2, coast, anchors, 400);
    const Vec3 c = f.schools()[3].center;
    const FishSign sign = f.nearest({c.x - 1, c.y, 30});
    CHECK(sign.school >= 0 && sign.distance <= 1.000001 &&
          std::fabs(length(sign.direction) - 1) < 1e-9);
    const Vec3 from{c.x - 3, c.y, 0};
    FishSchools calm = f;
    f.splash(from);
    for (int i = 0; i < 100; ++i) {
        f.step(0.1, coast);
        calm.step(0.1, coast);
    }
    const double fled = f.schools()[3].center.x - calm.schools()[3].center.x;
    CHECK(fled > 3 && fled < 12);
}

// Dives from 30 m over the school; true if it caught a fish.
bool dive(Flight &bird, const FishSchools &f, const Vec3 &over, double fold, int &fish) {
    const Flat bottom;
    const Still wind;
    const Level sea;
    bird.reset({over.x, over.y - 3, 30}, {0, 1, 0});
    FlightInput in;
    in.fold = fold;
    fish = 0;
    for (int i = 0; i < 2400; ++i) {
        bird.step(in, bottom, wind, sea, i * Flight::dt);
        if (f.catchAt(bird.state()) >= 0) {
            bird.feed();
            ++fish;
        }
        if (bird.state().surface)
            return fish > 0;
    }
    return fish > 0;
}

void catching() {
    FishSchools f;
    f.reset(2, coast, anchors, 400);
    const School s = f.schools()[0];
    Flight bird, hungry;
    int fish = 0;
    CHECK(dive(bird, f, s.center, 1, fish));
    CHECK(fish == 1);
    CHECK(bird.state().surface && bird.state().fedLeft == bird.params.fedTime);
    CHECK(!dive(hungry, f, {s.center.x + 300, s.center.y, 0}, 1, fish));
    CHECK(!dive(hungry, f, s.center, 0, fish)); // a flat splash

    // A stronger exit, and a minute of flapping without tiring.
    const Flat bottom;
    const Still wind;
    const Level sea;
    Flight plain;
    dive(plain, FishSchools{}, s.center, 1, fish);
    FlightInput flap;
    flap.flap = 1;
    double fed = 0, unfed = 0; // m, in the first 5 s
    for (int i = 0; i < 5 * 120; ++i) {
        bird.step(flap, bottom, wind, sea, 0);
        plain.step(flap, bottom, wind, sea, 0);
        fed = std::fmax(fed, bird.state().pos.z);
        unfed = std::fmax(unfed, plain.state().pos.z);
    }
    std::printf("%.1f m up in 5 s with a fish, %.1f without\n", fed, unfed);
    CHECK(fed > unfed + 3);
    for (int i = 0; i < 55 * 120; ++i) {
        bird.step(flap, bottom, wind, sea, 0);
        plain.step(flap, bottom, wind, sea, 0);
    }
    CHECK(bird.state().fatigue == 0 && plain.state().fatigue > 0.5);
    for (int i = 0; i < 30 * 120; ++i)
        bird.step(flap, bottom, wind, sea, 0);
    CHECK(bird.state().fatigue > 0.2);
}

} // namespace

int main() {
    placesAndDrift();
    signsAndSplash();
    catching();
    return check_result();
}
