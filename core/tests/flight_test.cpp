#include "arela/flight.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>

using namespace arela;

namespace {

int failures = 0;
#define CHECK(ok, ...)                                                                             \
    do {                                                                                           \
        if (!(ok)) {                                                                               \
            ++failures;                                                                            \
            std::printf("  FAILED line %d: %s | ", __LINE__, #ok);                                 \
            std::printf(__VA_ARGS__);                                                              \
            std::printf("\n");                                                                     \
        }                                                                                          \
    } while (0)

constexpr double G = 9.81, Pi = 3.14159265358979323846, Deg = Pi / 180;

struct Ground : Terrain {
    std::function<double(double, double)> h = [](double, double) { return -9999.0; };
    double height(double x, double y) const override { return h(x, y); }
};
struct Air : Wind {
    std::function<Vec3(const Vec3 &, double)> w = [](const Vec3 &, double) {
        return Vec3{0, 0, 0};
    };
    Vec3 at(const Vec3 &p, double t) const override { return w(p, t); }
};
struct Water : Sea {
    double swell = 0;
    double height(double x, double, double t) const override {
        return swell * std::sin(x * 0.1 + t);
    }
};

struct World {
    Flight bird;
    Ground ground;
    Air air;
    Water water;
    double t = 0;
    bool splash = false, surface = false, graze = false, crash = false; // seen so far

    World(const Vec3 &pos, const Vec3 &vel) { bird.reset(pos, vel); }
    const BirdState &s() const { return bird.state(); }
    void step(const FlightInput &in) {
        bird.step(in, ground, air, water, t);
        t += Flight::dt;
        splash |= s().splash;
        surface |= s().surface;
        graze |= s().graze;
        crash |= s().crash;
    }
    void run(double seconds, const FlightInput &in) {
        for (int i = 0, n = int(std::lround(seconds / Flight::dt)); i < n; ++i)
            step(in);
    }
};

FlightInput input(double roll = 0, double pitch = 0, double flap = 0, double fold = 0,
                  bool acro = false) {
    FlightInput in;
    in.roll = roll;
    in.pitch = pitch;
    in.flap = flap;
    in.fold = fold;
    in.acro = acro;
    return in;
}
double energy(const BirdState &s) {
    return G * s.pos.z + (s.vel.x * s.vel.x + s.vel.y * s.vel.y + s.vel.z * s.vel.z) / 2;
}
double pathOf(const BirdState &s) { return std::atan2(s.vel.z, std::hypot(s.vel.x, s.vel.y)); }
bool finite(const BirdState &s) {
    const double all[] = {s.pos.x,     s.pos.y,     s.pos.z,     s.vel.x,  s.vel.y,    s.vel.z,
                          s.forward.x, s.forward.y, s.forward.z, s.up.x,   s.up.y,     s.up.z,
                          s.right.x,   s.right.y,   s.right.z,   s.bank,   s.airspeed, s.loadFactor,
                          s.fold,      s.flapPhase, s.stroke,    s.fatigue};
    return std::all_of(std::begin(all), std::end(all), [](double v) { return std::isfinite(v); });
}

// Neither beats nor pushes itself down: only the air and its weight.
void passive(World &w) {
    CHECK(w.bird.params.set("cruiseStroke", 0) && w.bird.params.set("divePush", 0), "parameters");
}

void glide() {
    World w({0, 0, 300}, {0, 15, 0});
    passive(w);
    w.run(10, input());
    const Vec3 from = w.s().pos;
    w.run(20, input());
    const double ratio = (w.s().pos.y - from.y) / (from.z - w.s().pos.z);
    CHECK(ratio > 10 && ratio < 16, "ratio %.2f", ratio);
    CHECK(w.s().airspeed > 13 && w.s().airspeed < 16, "speed %.2f", w.s().airspeed);
}

void energyInStillAir() {
    for (Assist assist : {Assist::Serene, Assist::Natural, Assist::Free}) {
        World w({0, 0, 300}, {0, 15, 0});
        w.bird.assist = assist;
        passive(w);
        const double start = energy(w.s());
        double most = start, last = start, rise = 0;
        for (int i = 0; i < 1800; ++i) {
            const double t = i * Flight::dt;
            w.step(input(0, t > 3 && t < 6 ? 1 : 0, 0, t < 3 ? 1 : 0));
            rise = std::max(rise, energy(w.s()) - last);
            last = energy(w.s());
            most = std::max(most, last);
        }
        CHECK(most <= start * 1.0001, "gained %.2f J/kg", most - start);
        CHECK(rise < 0.01, "one step gained %.4f J/kg", rise);
    }
    // The aid: with it a dive and pull-out keeps more energy, never more than 10 % of the energy of
    // the dive.
    double kept[2];
    for (int i = 0; i < 2; ++i) {
        World w({0, 0, 300}, {0, 15, 0});
        passive(w);
        CHECK(w.bird.params.set("energyAid", i ? 0.15 : 0), "parameter");
        w.run(3, input(0, 0, 0, 1));
        w.run(3, input(0, 1));
        kept[i] = energy(w.s());
    }
    CHECK(kept[1] > kept[0] && kept[1] - kept[0] < 0.15 * 45 * 45 / 2, "aid %.1f J/kg",
          kept[1] - kept[0]);
}

void foldedDrop() {
    for (double speed : {0.0, 13.0}) {
        World w({0, 0, 30}, {0, speed, 0});
        double entry = 0;
        for (int i = 0; i < 600 && !w.splash; ++i) {
            w.step(input(0, 0, 0, 1));
            entry = w.s().airspeed;
        }
        CHECK(w.splash && w.s().mode == BirdMode::Underwater, "no plunge");
        CHECK(entry > 28 && entry < 34, "entry %.2f from %.0f", entry, speed);
    }
}

void loop() {
    World w({0, 0, 200}, {0, 32, 0});
    double turned = 0, top = 0, before = 0;
    int i = 0;
    for (; i < 720 && turned < 2 * Pi; ++i) {
        w.step(input(0, 1, 0, 0, true));
        const double a = std::atan2(w.s().vel.z, w.s().vel.y);
        turned += std::remainder(a - before, 2 * Pi);
        before = a;
        top = std::max(top, w.s().pos.z - 200);
    }
    CHECK(turned >= 2 * Pi, "turned %.0f degrees", turned / Deg);
    CHECK(i * Flight::dt < 5, "took %.2f s", i * Flight::dt);
    CHECK(top > 22 && top < 32, "height %.1f", top);
    CHECK(std::fabs(w.s().pos.z - 200) < 6, "closes at %.1f", w.s().pos.z - 200);
    CHECK(std::fabs(w.s().pos.x) < 0.5, "drift %.2f", w.s().pos.x);
    w.run(2, input());
    CHECK(std::fabs(w.s().bank) < 5 * Deg && std::fabs(pathOf(w.s())) < 8 * Deg,
          "not level after the loop");
}

void slowLoopDegrades() {
    World w({0, 0, 200}, {0, 20, 0});
    for (int i = 0; i < 600; ++i) {
        w.step(input(0, 1, 0, 0, true));
        CHECK(finite(w.s()), "step %d", i);
    }
    w.run(4, input());
    CHECK(!w.crash && w.s().pos.z > 150, "z %.1f", w.s().pos.z);
    CHECK(std::fabs(w.s().bank) < 5 * Deg && w.s().airspeed > 11, "bank %.1f speed %.1f",
          w.s().bank / Deg, w.s().airspeed);
}

Vec3 towards(double azimuth, double up) {
    return {std::sin(azimuth * Deg) * std::cos(up * Deg),
            std::cos(azimuth * Deg) * std::cos(up * Deg), std::sin(up * Deg)};
}

void acroRoll() {
    World w({0, 0, 200}, {0, 20, 0});
    double turned = 0, before = 0;
    int i = 0;
    for (; i < 360 && turned < 2 * Pi; ++i) {
        w.step(input(1, 0, 0, 0, true));
        turned += std::remainder(w.s().bank - before, 2 * Pi);
        before = w.s().bank;
    }
    CHECK(i * Flight::dt > 1.1 && i * Flight::dt < 1.4, "took %.2f s", i * Flight::dt);
    CHECK(w.s().pos.z > 192, "lost %.1f m", 200 - w.s().pos.z);
    w.run(1, input());
    CHECK(std::fabs(w.s().bank) < 5 * Deg, "bank %.1f", w.s().bank / Deg);
}

// Pointing level and doing nothing else it keeps the cruise chosen; W goes well over it.
void cruise() {
    for (double speed : {24.0, 30.0, 36.0}) {
        World w({0, 0, 300}, {0, 16, 0});
        w.bird.params.cruiseSpeed = speed;
        const auto ahead = [&] { return steerToward(w.s(), towards(0, 0), w.bird.params); };
        while (w.t < 5)
            w.step(ahead());
        double slowest = 99, fastest = 0;
        bool beats = false, glides = false;
        while (w.t < 40) {
            w.step(ahead());
            slowest = std::min(slowest, w.s().airspeed);
            fastest = std::max(fastest, w.s().airspeed);
            (w.s().cruising ? beats : glides) = true;
        }
        CHECK(slowest > speed - 2.3 && fastest < speed + 2.3, "%.0f: %.1f to %.1f", speed, slowest,
              fastest);
        CHECK(std::fabs(w.s().pos.z - 300) < 5 && beats && glides, "%.0f: z %.1f", speed,
              w.s().pos.z);
        while (w.t < 55) {
            FlightInput in = ahead();
            in.flap = 1;
            w.step(in);
        }
        CHECK(w.s().airspeed > 1.25 * speed, "%.0f: %.1f with W", speed, w.s().airspeed);
    }
}

// Doing nothing it climbs only gently, however high the player points: a zoom spends the speed. W
// is what climbs.
void climbs() {
    double alone = 0;
    for (double up : {5.0, 12.0, 30.0, 60.0})
        for (double flap : {0.0, 1.0}) {
            World w({0, 0, 300}, {0, 30, 0});
            const auto fly = [&](double until) {
                while (w.t < until) {
                    FlightInput in = steerToward(w.s(), towards(0, up), w.bird.params);
                    in.flap = flap;
                    w.step(in);
                }
            };
            fly(12);
            const double from = w.s().pos.z;
            fly(42);
            const double rate = (w.s().pos.z - from) / 30;
            if (flap == 0) {
                alone = rate;
                CHECK(rate > 1.5 && rate < 3.8, "aiming %.0f up: climbs %.1f m/s", up, rate);
                CHECK(w.s().airspeed > (up < 6 ? 28 : 12), "aiming %.0f up: %.1f m/s", up,
                      w.s().airspeed);
            } else if (up > 6)
                CHECK(rate > 1.8 * alone, "aiming %.0f up with W: %.1f, not %.1f", up, rate, alone);
        }
}

// Folding falls, wherever the player looks and whatever the stick does.
void divesAlways() {
    for (double up : {80.0, 40.0, 0.0, -40.0, -88.0})
        for (double side : {0.0, 70.0, -150.0}) {
            World w({0, 0, 400}, {0, 30, 0});
            double steepAt = 0, fastAt = 0;
            while (w.t < 4) {
                FlightInput in = steerToward(w.s(), towards(side, up), w.bird.params);
                in.fold = 1;
                w.step(in);
                if (steepAt == 0 && pathOf(w.s()) < -70 * Deg)
                    steepAt = w.t;
                if (fastAt == 0 && w.s().airspeed > 55)
                    fastAt = w.t;
            }
            CHECK(steepAt > 0 && steepAt < 1.2, "aim %.0f %.0f: 70 degrees at %.1f s", side, up,
                  steepAt);
            CHECK(fastAt > 0 && fastAt < 3.2, "aim %.0f %.0f: 55 m/s at %.1f s", side, up, fastAt);
            CHECK(pathOf(w.s()) < -70 * Deg, "aim %.0f %.0f: path %.0f", side, up,
                  pathOf(w.s()) / Deg);
            const double off = std::remainder(
                std::atan2(w.s().pathForward.x, w.s().pathForward.y) - side * Deg, 2 * Pi);
            CHECK(up < -80 || std::fabs(off) < 10 * Deg, "aim %.0f %.0f: heading off by %.0f", side,
                  up, off / Deg);
            // Opening the wings it comes out level and keeps the speed for a while.
            while (w.t < 7)
                w.step(steerToward(w.s(), towards(side, 0), w.bird.params));
            CHECK(w.s().airspeed > 45 && std::fabs(pathOf(w.s())) < 6 * Deg,
                  "aim %.0f %.0f: %.1f m/s, path %.0f after it", side, up, w.s().airspeed,
                  pathOf(w.s()) / Deg);
        }
}

// It goes where it points, whatever the wind: 5 degrees across and 10 % of the speed at most.
void straightInWind() {
    for (double blow : {5.0, 9.0, 16.0})
        for (double from = 0; from < 360; from += 45)
            for (double flap : {0.0, 1.0}) {
                World w({0, 0, 300}, {0, 30, 0});
                const Vec3 wind = towards(from + 180, 0) * blow;
                w.air.w = [=](const Vec3 &, double t) {
                    return wind * (1 + 0.3 * std::sin(t)) + Vec3{0, 0, 2 * std::sin(t / 2)};
                };
                double worst = 0, air = 0;
                while (w.t < 20) {
                    FlightInput in = steerToward(w.s(), towards(0, 0), w.bird.params);
                    in.flap = flap;
                    w.step(in);
                    air += w.s().airspeed * Flight::dt;
                    const Vec3 &f = w.s().pathForward, &v = w.s().vel;
                    worst =
                        std::max(worst, std::fabs(std::remainder(
                                            std::atan2(f.x, f.y) - std::atan2(v.x, v.y), 2 * Pi)));
                }
                CHECK(worst < 5 * Deg, "wind %.0f from %.0f: %.1f degrees across", blow, from,
                      worst / Deg);
                CHECK(w.s().pos.y > 0.9 * air, "wind %.0f from %.0f: %.0f m of %.0f", blow, from,
                      w.s().pos.y, air);
            }
}

// Nor in the hardest turns, slow or fast.
void straightInTurns() {
    for (double speed : {20.0, 30.0, 45.0})
        for (double side : {-1.0, 1.0}) {
            World w({0, 0, 300}, {0, speed, 0});
            w.air.w = [](const Vec3 &, double) { return towards(90, 0) * 9; };
            double worst = 0;
            while (w.t < 8) {
                w.step(input(side, 0.2, 1));
                const Vec3 &f = w.s().pathForward, &v = w.s().vel;
                worst = std::max(worst, std::fabs(std::remainder(
                                            std::atan2(f.x, f.y) - std::atan2(v.x, v.y), 2 * Pi)));
            }
            CHECK(worst < 5 * Deg, "from %.0f m/s: %.1f degrees across", speed, worst / Deg);
        }
}

// Out of a steep turn it stops where the player points, without going past it and coming back.
void stopsAtTheAim() {
    for (double speed : {16.0, 24.0, 30.0, 45.0})
        for (double side : {-1.0, 1.0})
            for (double up : {0.0, 20.0, 44.0}) {
                const double more = 22;
                World w({0, 0, 300}, {0, speed, 0});
                w.run(1, input(side, 0.5));
                const Vec3 f = w.s().pathForward;
                const double aim = std::atan2(f.x, f.y) / Deg + side * more;
                double past = 0, off = 0;
                for (const double until = w.t + 5; w.t < until;) {
                    w.step(steerToward(w.s(), towards(aim, up), w.bird.params));
                    const Vec3 &now = w.s().pathForward;
                    off = side * std::remainder(std::atan2(now.x, now.y) - aim * Deg, 2 * Pi) / Deg;
                    if (std::fabs(off) < 90)
                        past = std::max(past, off);
                }
                CHECK(past < 6, "%.0f m/s, aiming %.0f up: %.1f past it", speed, up, past);
                CHECK(std::fabs(off) < 2, "%.0f m/s: ends %.1f degrees off", speed, off);
            }
}

void turn() {
    World w({0, 0, 300}, {0, 30, 0});
    w.run(3, input(1));
    CHECK(w.s().bank > 55 * Deg, "bank %.1f", w.s().bank / Deg);
    CHECK(w.s().airspeed > 15 && w.s().pos.z > 270, "speed %.1f z %.1f", w.s().airspeed,
          w.s().pos.z);
    const double before = std::atan2(w.s().vel.x, w.s().vel.y);
    w.run(0.5, input(1));
    const double rate = std::remainder(std::atan2(w.s().vel.x, w.s().vel.y) - before, 2 * Pi) / 0.5;
    const double radius = std::hypot(w.s().vel.x, w.s().vel.y) / rate;
    CHECK(rate > 0 && radius < 42, "radius %.1f", radius);
}

void slopeLift() {
    // A 30 degree slope facing north-west, with 10 m/s from there pushed up by it.
    World w({-60, 60, 80}, {0, 0, 0});
    const double r = std::sqrt(0.5);
    w.ground.h = [=](double x, double y) { return std::max(0.0, (x - y) * r + 120) * 0.577; };
    w.air.w = [=](const Vec3 &, double) { return Vec3{8.7 * r, -8.7 * r, 4.0}; };
    w.bird.reset({-60, 60, 80}, {13 * r + 6, 13 * r - 6, 0}); // along the slope
    const double start = w.s().pos.z;
    w.run(10, input());
    CHECK(w.s().pos.z > start + 15, "climbed %.1f", w.s().pos.z - start);
}

void headwind() {
    World w({0, 0, 40}, {0, 5, 0});
    w.air.w = [](const Vec3 &, double) { return Vec3{0, -9, 0}; };
    while (w.t < 120 && w.s().pos.y < 500)
        w.step(input(0, 0, 0.7));
    CHECK(w.t < 90, "%.1f s", w.t);
    CHECK(w.s().pos.z > 35, "z %.1f", w.s().pos.z);
}

void levelsOff() {
    for (const FlightInput &held :
         {input(1, 0), input(-1, 0), input(0, 0.6), input(0, -0.6), input(0.7, -0.5)}) {
        World w({0, 0, 300}, {0, 20, 0});
        w.run(1, held);
        w.run(0.8, input());
        CHECK(std::fabs(w.s().bank) < 5 * Deg, "bank %.1f", w.s().bank / Deg);
        CHECK(std::fabs(pathOf(w.s())) < 6 * Deg, "path %.1f (roll %.1f pitch %.1f)",
              pathOf(w.s()) / Deg, held.roll, held.pitch);
    }
}

void fishingCycle() {
    World w({0, 0, 30}, {0, 14, 0});
    for (int cycle = 0; cycle < 3; ++cycle) {
        w.splash = w.surface = false;
        while (!w.splash && w.t < 200)
            w.step(input(0, 0, 0, 1));
        const double in = w.t;
        while (!w.surface && w.t < 200)
            w.step(input());
        CHECK(w.t - in >= 1.5 && w.t - in <= 8, "under for %.1f s", w.t - in);
        CHECK(w.s().mode == BirdMode::Flying, "not flying");
        const double out = w.t;
        while (w.s().pos.z < 30 && w.t < out + 40)
            w.step(input(0, 0.5, 1));
        CHECK(w.s().pos.z >= 30, "z %.1f after 40 s", w.s().pos.z);
    }
}

// Shift alone: one whole turn, to the side of the turn or of the key, without losing speed.
void barrelRoll() {
    for (double roll : {0.4, -0.4, 1.0, -1.0, 0.0}) {
        World w({0, 0, 200}, {0, 30, 0});
        w.run(1, input(roll));
        const double before = w.s().airspeed;
        w.step(input(roll, 0, 0, 0, true)); // a tap
        CHECK(w.s().figure == Figure::Barrel, "no figure with %.1f", roll);
        double turned = 0, bank = w.s().bank, slowest = 1e3, fold = 0, jump = 0;
        const double side = roll < 0 ? -1 : 1;
        const double low = w.s().pos.z;
        Vec3 up = w.s().up;
        double took = 0;
        for (; w.s().figure != Figure::None && took < 3; took += Flight::dt) {
            w.step(input());
            turned += std::remainder(w.s().bank - bank, 2 * Pi);
            bank = w.s().bank;
            slowest = std::min(slowest, w.s().airspeed);
            fold = std::max(fold, w.s().fold);
            jump = std::max(jump, std::acos(std::min(1.0, dot(up, w.s().up))) / Deg);
            up = w.s().up;
        }
        CHECK(took > 1 && took < 1.8, "took %.2f s", took);
        CHECK(turned * side > 270 * Deg, "turned %.0f to %.0f", turned / Deg, side);
        CHECK(slowest > before - 0.5 && w.s().airspeed > before - 0.5, "%.1f, then %.1f", before,
              w.s().airspeed);
        CHECK(fold > 0.35 && fold < 0.6 && w.s().fold < 0.1, "fold %.2f", fold);
        CHECK(jump < 6, "%.1f degrees in a step", jump);
        w.run(1.5, input());
        CHECK(std::fabs(w.s().bank) < 3 * Deg && w.s().pos.z > low - 1, "bank %.1f, %.1f m",
              w.s().bank / Deg, w.s().pos.z - low);
    }
}

// Ten, one after another, to an aim off to one side: they end pointing at it, at the same height.
void tenBarrels() {
    for (double azimuth : {40.0, -40.0}) {
        World w({0, 0, 200}, {0, 30, 0});
        const Vec3 aim = towards(azimuth, 0);
        int figures = 0;
        while (figures < 10 && w.t < 30) {
            const bool was = w.s().figure != Figure::None;
            FlightInput in = steerToward(w.s(), aim, w.bird.params);
            in.acro = true; // held: one follows another
            w.step(in);
            figures += !was && w.s().figure != Figure::None;
        }
        while (w.s().figure != Figure::None)
            w.step(steerToward(w.s(), aim, w.bird.params));
        const Vec3 h = normalized(Vec3{w.s().vel.x, w.s().vel.y, 0});
        const double off = std::acos(std::min(1.0, dot(h, aim))) / Deg;
        CHECK(figures == 10 && w.t < 18, "%d in %.1f s", figures, w.t);
        CHECK(off < 3, "%.1f degrees off", off);
        CHECK(std::fabs(w.s().pos.z - 200) < 3, "ends at %.1f", w.s().pos.z);
        CHECK(w.s().airspeed > 29.5, "speed %.1f", w.s().airspeed);
    }
}

// A dive from high up comes back out in some 3 s, holding the key or not.
void backFromTheWater() {
    for (double held : {0.0, 1.0}) {
        World w({0, 0, 400}, {0, 25, 0});
        while (!w.splash && w.t < 30)
            w.step(input(0, 0, 0, 1));
        const double in = w.t;
        while (!w.surface && w.t < in + 20)
            w.step(input(0, 0, 0, held));
        CHECK(w.t - in > 2.4 && w.t - in < 3.4, "%.2f s, held %.0f", w.t - in, held);
    }
}

void timeUnderwater() {
    for (double height : {4.0, 10.0, 30.0, 80.0})
        for (double fold : {0.0, 1.0})
            for (double pitch : {-1.0, 0.0, 1.0}) {
                World w({0, 0, height}, {0, 14, -4});
                w.water.swell = 1.5;
                while (!w.splash && w.t < 30)
                    w.step(input(0, 0, 0, 1));
                if (w.s().mode != BirdMode::Underwater) {
                    CHECK(false, "no plunge from %.0f", height);
                    continue;
                }
                const double in = w.t;
                double deepest = 0;
                while (!w.surface && w.t < in + 20) {
                    w.step(input(0, pitch, 0, fold));
                    deepest = std::min(deepest, w.s().pos.z);
                }
                CHECK(w.t - in > 1.2 && w.t - in < 8, "%.1f s from %.0f m, fold %.0f, pitch %.0f",
                      w.t - in, height, fold, pitch);
                CHECK(deepest > -14, "depth %.1f", -deepest);
            }
}

void floatsAndTakesOff() {
    World w({0, 0, 3}, {0, 12, -1});
    FlightInput brake;
    brake.brake = true;
    w.run(15, brake);
    CHECK(w.s().mode == BirdMode::Floating, "mode %d", int(w.s().mode));
    CHECK(std::fabs(w.s().pos.z) < 0.01, "z %.2f", w.s().pos.z);
    const BirdState afloat = w.s();
    for (double wind : {-15.0, 0.0, 15.0}) {
        w.bird.restore(afloat);
        w.air.w = [=](const Vec3 &, double) { return Vec3{0, wind, 0}; };
        double lowest = 1;
        for (int i = 0; i < 1200; ++i) {
            w.step(input(0, 0, 0.6));
            if (w.s().mode == BirdMode::Floating)
                continue;
            lowest = std::min(lowest, w.s().pos.z);
            CHECK(std::fabs(w.s().bank) < 30 * Deg, "wind %.0f: tumbled", wind);
        }
        CHECK(w.s().mode == BirdMode::Flying && w.s().pos.z > 5 && lowest > -0.01,
              "wind %.0f: z %.1f, lowest %.2f", wind, w.s().pos.z, lowest);
        CHECK(w.s().airspeed > 11, "wind %.0f: speed %.1f", wind, w.s().airspeed);
    }
}

// Out of a dive it is one movement, by itself: it comes up with way on, and beats out gaining speed
// little by little, sooner with W. With the brake held it stays floating, until W.
void beatsOutOfTheWater() {
    double took[2] = {};
    for (double height : {5.0, 30.0, 120.0})
        for (double swell : {0.0, 1.5}) {
            World w({0, 0, height}, {0, 14, -4});
            w.water.swell = swell;
            while (!w.splash && w.t < 30)
                w.step(input(0, 0, 0, 1));
            const BirdState under = w.s();
            const double in = w.t;
            for (int flap : {0, 1}) {
                w.bird.restore(under);
                w.surface = false;
                w.t = in;
                while (!w.surface && w.t < in + 20)
                    w.step(input(0, 0, flap));
                CHECK(w.s().vel.z > 3 && w.s().vel.y > 2, "breaks the surface at %.1f, %.1f up",
                      w.s().vel.y, w.s().vel.z);
                const double out = w.t;
                double jump = 0, least = 9, low = 9;
                while (w.s().vel.y < 20 && w.t < out + 10) {
                    const Vec3 was = w.s().vel;
                    w.step(input(0, 0, flap));
                    jump = std::max(jump, length(w.s().vel - was));
                    least = std::min(least, w.s().vel.z);
                    low = std::min(low, w.s().pos.z - w.water.height(0, w.s().pos.y, w.t));
                    CHECK(w.s().mode == BirdMode::Flying, "mode %d", int(w.s().mode));
                }
                CHECK(w.t - out > 1.4 && w.t - out < 3.3, "20 m/s after %.2f s", w.t - out);
                CHECK(jump < 0.3 && least > 0.5 && low > -0.1, "step %.2f, climb %.2f, height %.2f",
                      jump, least, low);
                took[flap] = w.t - out;
            }
            CHECK(took[1] < took[0] - 0.2, "%.2f s with W, %.2f without", took[1], took[0]);

            w.bird.restore(under);
            w.surface = false;
            FlightInput brake;
            brake.brake = true;
            double jump = 0;
            double top = 0;
            w.t = in;
            while (w.t < in + 12) {
                const Vec3 was = w.s().vel;
                w.step(brake);
                if (w.surface)
                    jump = std::max(jump, length(w.s().vel - was));
                if (w.s().mode == BirdMode::Floating)
                    top = std::max(top, w.s().pos.z - w.water.height(0, w.s().pos.y, w.t));
            }
            CHECK(w.s().mode == BirdMode::Floating && jump < 0.4 && top < 0.5,
                  "mode %d, step %.2f, %.2f m over the water", int(w.s().mode), jump, top);
            w.run(5, {}); // let go, it goes on resting
            CHECK(w.s().mode == BirdMode::Floating, "left without W");
            w.run(4, input(0, 0, 1));
            CHECK(w.s().mode == BirdMode::Flying, "does not leave with W");
        }
}

// A touch of the flap is enough, wherever the player looks, in a cove and with any wind.
void alwaysLeavesTheSea() {
    for (double wall : {1e9, 8.0})
        for (double wind : {-9.0, 0.0, 9.0})
            for (double look : {0.0, -12.0, -30.0})
                for (double touch : {0.1, 8.0})
                    for (int k = 0; k < 8; ++k) {
                        const double yaw = k * 45 * Deg, down = look * Deg;
                        World w({0, 0, 0}, {std::sin(yaw), std::cos(yaw), 0});
                        w.water.swell = 1.5;
                        w.ground.h = [=](double x, double y) {
                            return y > wall || std::fabs(x) > wall ? 60.0 : -20.0;
                        };
                        w.air.w = [=](const Vec3 &, double) { return Vec3{0, wind, 0}; };
                        BirdState s = w.s();
                        s.mode = BirdMode::Floating;
                        w.bird.restore(s);
                        Vec3 aim{std::sin(yaw) * std::cos(down), std::cos(yaw) * std::cos(down),
                                 std::sin(down)};
                        double dry = 0;
                        while (w.t < 8) {
                            FlightInput in = steerToward(w.s(), aim, w.bird.params);
                            in.flap = w.t < touch ? 1 : 0;
                            const BirdMode before = w.s().mode;
                            w.step(in);
                            // The game levels the look as it leaves (AArelaBird::Step).
                            if (before == BirdMode::Floating && w.s().mode != before)
                                aim = {w.s().pathForward.x, w.s().pathForward.y, 0};
                            dry = w.s().mode == BirdMode::Flying ? dry + Flight::dt : 0;
                        }
                        CHECK(dry > 5 && w.s().airspeed > 14 && !w.crash,
                              "wall %.0f, wind %.0f, look %.0f, touch %.1f, heading %.0f: %.1f s "
                              "in the air, %.1f m/s, crash %d",
                              wall, wind, look, touch, yaw / Deg, dry, w.s().airspeed, w.crash);
                    }
}

void rock() {
    const auto pillar = [](double x, double y) {
        return std::hypot(x, y - 150) < 40 ? 200.0 : -20.0;
    };
    { // Hands off: it goes round.
        World w({5, 0, 100}, {0, 18, 0});
        w.ground.h = pillar;
        w.run(14, input(0, 0, 0.5));
        CHECK(!w.crash && !w.graze, "touched the pillar");
    }
    { // Pushed into it: frontal, and still above the rock afterwards.
        World w({0, 0, 100}, {0, 18, 0});
        w.ground.h = pillar;
        for (int i = 0; i < 1200 && !w.crash; ++i)
            w.step(input(0, -0.35, 0.5));
        CHECK(w.crash, "no crash");
        CHECK(w.s().pos.z > pillar(w.s().pos.x, w.s().pos.y), "inside the rock");
    }
    { // Pushed onto a flat top: a graze that costs speed.
        World w({0, 0, 53}, {0, 18, 0});
        w.ground.h = [](double, double) { return 50.0; };
        double before = 0;
        for (int i = 0; i < 600 && !w.graze; ++i) {
            before = w.s().airspeed;
            w.step(input(0, -0.35));
        }
        CHECK(w.graze && !w.crash, "graze %d crash %d", w.graze, w.crash);
        CHECK(w.s().airspeed < 0.95 * before, "%.1f to %.1f", before, w.s().airspeed);
        w.run(5, input()); // comes to rest, and can leave again
        w.run(8, input(0, 0.3, 1));
        CHECK(w.s().pos.z > 55, "z %.1f after taking off from rock", w.s().pos.z);
    }
    { // Hands off over rising ground: it follows the slope.
        World w({0, 0, 20}, {0, 18, 0});
        w.ground.h = [](double, double y) { return 5 + 0.15 * std::max(0.0, y); };
        w.run(8, input(0, 0, 0.6));
        CHECK(!w.graze && !w.crash, "touched the slope");
    }
}

void aimWithMouse() {
    const auto dir = [](double side, double up) {
        return Vec3{std::sin(side * Deg) * std::cos(up * Deg),
                    std::cos(side * Deg) * std::cos(up * Deg), std::sin(up * Deg)};
    };
    const double cases[][3] = {{60, 0, 16},  {-60, 0, 16},  {0, 25, 30},
                               {0, -25, 16}, {60, -20, 16}, {-120, 0, 16}};
    for (Assist assist : {Assist::Serene, Assist::Natural, Assist::Free})
        for (const auto &c : cases) {
            World w({0, 0, 400}, {0, c[2], 0});
            w.bird.assist = assist;
            const Vec3 aim = dir(c[0], c[1]);
            double best = 180, pastSide = 0, pastUp = 0;
            const int upTo =
                int((c[1] > 0 ? 1.8 : 7) / Flight::dt); // a climb lasts while the speed does
            for (int i = 0; i < upTo; ++i) {
                FlightInput in = steerToward(w.s(), aim, w.bird.params);
                in.flap = c[1] == 0 ? 0.35 : 0; // cruising
                w.step(in);
                const Vec3 &v = w.s().vel;
                const double speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
                best = std::acos(std::min(1.0, (v.x * aim.x + v.y * aim.y + v.z * aim.z) / speed)) /
                       Deg;
                if (c[0] != 0)
                    pastSide = std::max(pastSide,
                                        (std::atan2(v.x, v.y) / Deg - c[0]) * (c[0] > 0 ? 1 : -1));
                if (c[1] != 0)
                    pastUp = std::max(pastUp, (pathOf(w.s()) / Deg - c[1]) * (c[1] > 0 ? 1 : -1));
            }
            CHECK(best < 3, "aim %.0f %.0f, assist %d: off by %.1f", c[0], c[1], int(assist), best);
            CHECK((std::fabs(c[0]) > 100 || pastSide < 5) && pastUp < 5,
                  "aim %.0f %.0f: overshoot %.1f %.1f", c[0], c[1], pastSide, pastUp);
            if (c[1] <= 0)
                CHECK(std::fabs(w.s().bank) < 4 * Deg, "aim %.0f %.0f: bank %.1f", c[0], c[1],
                      w.s().bank / Deg);
        }
    for (const Vec3 &aim : {Vec3{0, -1, 0}, Vec3{0, 0, -1}, Vec3{0, 0, 1}, Vec3{0, 0, 0}})
        for (double fold : {0.0, 1.0}) {
            World w({0, 0, 400}, {0, 16, 0});
            for (int i = 0; i < 960; ++i) {
                FlightInput in = steerToward(w.s(), aim, w.bird.params);
                CHECK(std::fabs(in.roll) <= 1 && std::fabs(in.pitch) <= 1, "stick out of range");
                in.fold = fold;
                w.step(in);
                if (!finite(w.s())) {
                    CHECK(false, "not finite");
                    break;
                }
            }
            if (aim.y < 0 && fold == 0)
                CHECK(w.s().vel.y < -10, "did not turn back: %.1f", w.s().vel.y);
        }
}

void parametersAndRewind() {
    Flight f;
    CHECK(FlightParams::names().size() > 30, "%zu names", FlightParams::names().size());
    for (const std::string &name : FlightParams::names())
        CHECK(f.params.set(name, 1), "%s", name.c_str());
    CHECK(!f.params.set("nothing", 1) && !f.params.set("glideSpeed", NAN), "accepted nonsense");

    World w({0, 0, 100}, {0, 18, 0});
    w.run(1, input(0.5, 0.3, 0.8));
    const BirdState saved = w.s();
    const double t = w.t;
    w.run(3, input(-1, 0.5, 1, 0, true));
    const Vec3 first = w.s().pos;
    w.bird.restore(saved);
    w.t = t;
    w.run(3, input(-1, 0.5, 1, 0, true));
    CHECK(first.x == w.s().pos.x && first.y == w.s().pos.y && first.z == w.s().pos.z,
          "not deterministic");
}

void randomFlight() {
    for (unsigned seed = 1; seed <= 6; ++seed) {
        std::mt19937 rng(seed);
        std::uniform_real_distribution<double> any(-1, 1);
        World w({0, 0, 150}, {0, 15, 0});
        w.bird.assist = Assist(seed % 3);
        w.water.swell = 2;
        w.ground.h = [](double x, double y) { // hills, cliffs and sea
            const double h = 120 * std::sin(x / 90) * std::cos(y / 110) + 25;
            return h > 20 ? h + 60 : h;
        };
        w.air.w = [](const Vec3 &p, double t) {
            return Vec3{9 * std::sin(t / 7), 7 * std::cos(p.x / 50), 4 * std::sin(p.y / 40 + t)};
        };
        FlightInput in;
        int bad = 0;
        const int steps = 10 * 60 * 120;
        for (int i = 0; i < steps; ++i) {
            if (i % 60 == 0) {
                in = input(any(rng), any(rng), std::max(0.0, any(rng)), any(rng) > 0.4 ? 1 : 0,
                           any(rng) > 0.3);
                in.brake = any(rng) > 0.7;
            }
            w.step(in);
            const double h = w.ground.h(w.s().pos.x, w.s().pos.y);
            if (!finite(w.s()) || w.s().airspeed > 80 || (h > 0.5 && w.s().pos.z <= h))
                ++bad;
        }
        CHECK(bad == 0, "seed %u: %d bad steps", seed, bad);
    }
}

void fastEnough() {
    World w({0, 0, 60}, {0, 15, 0});
    w.ground.h = [](double x, double y) { return 30 * std::sin(x / 90) * std::cos(y / 110); };
    const auto start = std::chrono::steady_clock::now();
    const int n = 100000;
    for (int i = 0; i < n; ++i)
        w.step(input(0.3, 0, 0.6));
    const double each =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start)
            .count() /
        n;
    std::printf("  %.2f us per step\n", each);
    CHECK(each < 20, "%.2f us", each);
}

} // namespace

int main() {
    const std::pair<const char *, void (*)()> tests[] = {
        {"glide", glide},
        {"energy in still air", energyInStillAir},
        {"folded drop", foldedDrop},
        {"loop", loop},
        {"slow loop degrades", slowLoopDegrades},
        {"acro roll", acroRoll},
        {"cruise", cruise},
        {"climbs", climbs},
        {"dives always", divesAlways},
        {"straight in wind", straightInWind},
        {"straight in turns", straightInTurns},
        {"stops at the aim", stopsAtTheAim},
        {"turn", turn},
        {"slope lift", slopeLift},
        {"headwind", headwind},
        {"levels off", levelsOff},
        {"fishing cycle", fishingCycle},
        {"barrel roll", barrelRoll},
        {"ten barrels", tenBarrels},
        {"back from the water", backFromTheWater},
        {"time underwater", timeUnderwater},
        {"beats out of the water", beatsOutOfTheWater},
        {"floats and takes off", floatsAndTakesOff},
        {"always leaves the sea", alwaysLeavesTheSea},
        {"rock", rock},
        {"aim with mouse", aimWithMouse},
        {"parameters and rewind", parametersAndRewind},
        {"random flight", randomFlight},
        {"fast enough", fastEnough},
    };
    for (const auto &test : tests) {
        std::printf("%s\n", test.first);
        test.second();
    }
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
