// Each bird flies in its own way, and all of them go where they point, land, leave the water and
// keep out of the rock.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

#include "arela/lighthouse.h"
#include "arela/species.h"
#include "check.h"
#include "models.h"
using namespace arela;

namespace {

constexpr double G = 9.81, Pi = 3.14159265358979323846, Deg = Pi / 180;
constexpr Kind All[] = {Kind::Nor, Kind::Rai, Kind::Bris};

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
    bool splash = false, graze = false, crash = false;
    int modes = 0;

    World(Kind kind, const Vec3 &pos, const Vec3 &vel) {
        bird.params = species(kind).flight;
        bird.reset(pos, vel);
    }
    const BirdState &s() const { return bird.state(); }
    void step(const FlightInput &in) {
        bird.step(in, ground, air, water, t);
        t += Flight::dt;
        splash |= s().splash;
        graze |= s().graze;
        crash |= s().crash;
        modes |= 1 << int(s().mode);
    }
    void run(double seconds, const FlightInput &in) {
        for (int i = 0, n = int(std::lround(seconds / Flight::dt)); i < n; ++i)
            step(in);
    }
    void aim(double seconds, const Vec3 &to, double flap = 0) {
        for (int i = 0, n = int(std::lround(seconds / Flight::dt)); i < n; ++i) {
            FlightInput in = steerToward(s(), to, bird.params);
            in.flap = flap;
            step(in);
        }
    }
    bool was(BirdMode mode) const { return modes >> int(mode) & 1; }
};

FlightInput input(double roll, double pitch = 0, double flap = 0, double fold = 0,
                  bool brake = false) {
    FlightInput in;
    in.roll = roll;
    in.pitch = pitch;
    in.flap = flap;
    in.fold = fold;
    in.brake = brake;
    return in;
}
Vec3 towards(double azimuth, double up) {
    return {std::sin(azimuth * Deg) * std::cos(up * Deg),
            std::cos(azimuth * Deg) * std::cos(up * Deg), std::sin(up * Deg)};
}
double pathOf(const BirdState &s) { return std::atan2(s.vel.z, std::hypot(s.vel.x, s.vel.y)); }
double courseOf(const BirdState &s) { return std::atan2(s.vel.x, s.vel.y); }

struct Figures {
    double cruise = 0, slowest = 1e9, fastest = 0, beats = 0; // with nothing pressed, 30 s
    double sprint = 0;                                        // with W
    double toFast = 0, stoop = 0, fell = 0; // s to 90 % of it, m/s, m lost until then
    double out = 0;                         // m from opening the wings to level
    double radius = 1e9, seconds = 0;       // tightest circle, and its time
    double slow = 0;                        // m/s, held without falling
    double sink = 0;                        // m/s, gliding
    double dash = 0;                        // s from a right turn asked for to flown
};

Figures measure(Kind kind) {
    Figures f;
    const double cruise = species(kind).flight.cruiseSpeed;
    {
        World w(kind, {0, 0, 500}, {0, cruise, 0});
        w.aim(5, towards(0, 0));
        const double from = w.s().pos.y;
        double before = w.s().flapPhase;
        for (int i = 0; i < 30 * 120; ++i) {
            w.step(steerToward(w.s(), towards(0, 0), w.bird.params));
            f.slowest = std::min(f.slowest, w.s().airspeed);
            f.fastest = std::max(f.fastest, w.s().airspeed);
            f.beats += w.s().flapPhase < before;
            before = w.s().flapPhase;
        }
        f.cruise = (w.s().pos.y - from) / 30;
        CHECK(std::fabs(w.s().pos.z - 500) < 8);
        w.aim(15, towards(0, 0), 1);
        f.sprint = w.s().airspeed;
    }
    {
        World w(kind, {0, 0, 1500}, {0, cruise, 0});
        for (int i = 0; i < 12 * 120; ++i)
            w.step(input(0, 0, 0, 1));
        f.stoop = w.s().airspeed;
        World v(kind, {0, 0, 1500}, {0, cruise, 0});
        while (v.s().airspeed < 0.9 * f.stoop && v.t < 20)
            v.step(input(0, 0, 0, 1));
        f.toFast = v.t;
        f.fell = 1500 - v.s().pos.z;
        const double high = v.s().pos.z;
        while (pathOf(v.s()) < -5 * Deg && v.t < 40)
            v.step(input(0, 1));
        f.out = high - v.s().pos.z;
    }
    for (double speed = 0.4 * cruise; speed < 1.3 * cruise; speed += 1) {
        World w(kind, {0, 0, 500}, {0, speed, 0});
        w.run(1.5, input(1, 0, 0.8));
        const double from = courseOf(w.s()), z = w.s().pos.z;
        double turned = 0, before = from, way = 0;
        const double began = w.t;
        while (turned < 2 * Pi && w.t < 30) {
            w.step(input(1, 0, 0.8));
            const double now = courseOf(w.s());
            turned += std::remainder(now - before, 2 * Pi);
            before = now;
            way += length(w.s().vel) * Flight::dt;
        }
        if (turned >= 2 * Pi && z - w.s().pos.z < 12 && way / (2 * Pi) < f.radius) {
            f.radius = way / (2 * Pi);
            f.seconds = w.t - began;
        }
    }
    {
        World w(kind, {0, 0, 500}, {0, cruise, 0});
        w.bird.params.cruiseStroke = 0;
        w.aim(40, towards(0, 0));
        const double z = w.s().pos.z;
        w.aim(20, towards(0, 0));
        f.slow = w.s().airspeed;
        f.sink = (z - w.s().pos.z) / 20;
    }
    {
        World w(kind, {0, 0, 500}, {0, cruise, 0});
        while (std::fabs(std::remainder(courseOf(w.s()) - Pi / 2, 2 * Pi)) > 5 * Deg && w.t < 20)
            w.step(steerToward(w.s(), towards(90, 0), w.bird.params));
        f.dash = w.t;
    }
    return f;
}

void theirNumbers() {
    Figures f[Kinds];
    for (Kind kind : All) {
        Figures &m = f[int(kind)];
        m = measure(kind);
        std::printf(
            "%-4s cruise %.1f (%.1f-%.1f), %.0f beats in 30 s, sprint %.1f | stoop %.1f, 90 %% in "
            "%.1f s and %.0f m, out in %.0f m | circle %.1f m in %.1f s, 90 degrees in %.1f s | "
            "slow glide %.1f, sinks %.2f\n",
            species(kind).name, m.cruise, m.slowest, m.fastest, m.beats, m.sprint, m.stoop,
            m.toFast, m.fell, m.out, m.radius, m.seconds, m.dash, m.slow, m.sink);
    }
    const Figures &nor = f[0], &rai = f[1], &bris = f[2];
    CHECK(rai.stoop > 90 && rai.stoop < 105 && rai.stoop > 1.4 * nor.stoop);
    CHECK(rai.fell < 450 && rai.out < 120);
    CHECK(rai.dash < 0.8 * nor.dash);
    CHECK(rai.cruise > nor.cruise + 2 && bris.cruise < 0.75 * nor.cruise);
    CHECK(bris.radius < 9 && bris.radius < 0.5 * nor.radius);
    CHECK(bris.slow < 0.7 * nor.slow && bris.sink < 0.8 * nor.sink);
    CHECK(bris.stoop < 50);
}

// Out of a turn it stops where the player points, and a crosswind does not make it fly crossed.
void theyGoWhereTheyPoint() {
    for (Kind kind : All) {
        const double cruise = species(kind).flight.cruiseSpeed;
        double past = 0, off = 0, across = 0;
        for (double speed : {0.7, 1.0, 1.5})
            for (double side : {-1.0, 1.0})
                for (double up : {0.0, 20.0, 44.0}) {
                    World w(kind, {0, 0, 400}, {0, speed * cruise, 0});
                    w.run(1, input(side, 0.5));
                    const double aim =
                        std::atan2(w.s().pathForward.x, w.s().pathForward.y) / Deg + side * 25;
                    double left = 0;
                    for (const double until = w.t + 5; w.t < until;) {
                        w.step(steerToward(w.s(), towards(aim, up), w.bird.params));
                        const Vec3 &now = w.s().pathForward;
                        left = side * std::remainder(std::atan2(now.x, now.y) - aim * Deg, 2 * Pi) /
                               Deg;
                        if (std::fabs(left) < 90)
                            past = std::max(past, left);
                    }
                    off = std::max(off, std::fabs(left));
                }
        for (double from = 0; from < 360; from += 45) {
            World w(kind, {0, 0, 300}, {0, cruise, 0});
            const Vec3 wind = towards(from, 0) * 9;
            w.air.w = [=](const Vec3 &, double t) { return wind * (1 + 0.3 * std::sin(t)); };
            while (w.t < 15) {
                w.step(steerToward(w.s(), towards(0, 0), w.bird.params));
                const Vec3 &f = w.s().pathForward, &v = w.s().vel;
                across = std::max(
                    across,
                    std::fabs(std::remainder(std::atan2(f.x, f.y) - std::atan2(v.x, v.y), 2 * Pi)) /
                        Deg);
            }
        }
        std::printf("%-4s %.1f degrees past the aim, %.1f off at the end, %.1f across the wind\n",
                    species(kind).name, past, off, across);
        CHECK(past < 7 && off < 2.5 && across < 7);
    }
}

// In a storm too: each into the sea from a stoop, and out of it, against the wind and with it.
void theSeaInAStorm() {
    struct Storm : Wind {
        Vec3 at(const Vec3 &p, double t) const override {
            return {4 * std::sin(p.x / 40 + t), 19 + 5 * std::sin(t), 2 * std::sin(p.y / 60 + t)};
        }
        double gale() const override { return 1; }
    };
    struct Waves : Sea {
        double height(double x, double y, double t) const override {
            return 3 * std::sin(0.06 * y + 0.75 * t) + 0.3 * std::sin(0.3 * x);
        }
    };
    const Storm wind;
    const Waves sea;
    const Ground deep;
    for (Kind kind : All)
        for (double way : {1.0, -1.0}) {
            Flight bird;
            bird.params = species(kind).flight;
            bird.reset({0, 0, 60}, {0, way * species(kind).flight.cruiseSpeed, 0});
            double jump = 0, lowest = 0;
            for (int i = 0; i < 25 * 120; ++i) {
                const double t = i * Flight::dt;
                const Vec3 was = bird.state().vel;
                bird.step(input(0, 0, t > 12, t < 5), deep, wind, sea, t);
                const BirdState &s = bird.state();
                jump = std::max(jump, length(s.vel - was));
                if (s.mode != BirdMode::Underwater)
                    lowest = std::min(lowest, s.pos.z - sea.height(s.pos.x, s.pos.y, t));
            }
            std::printf("%-4s in a storm: step %.1f, %.1f m under a wave, %.0f m/s at the end\n",
                        species(kind).name, jump, -lowest, bird.state().airspeed);
            CHECK(jump < 8.5 && lowest > -2 && bird.state().mode == BirdMode::Flying);
            CHECK(bird.state().airspeed > 0.6 * species(kind).flight.cruiseSpeed);
        }
}

// Rests: beats in series with short glides while W is held, without losing speed, and long glides
// without it. The gull glides nearly always, the gannet takes turns, the falcon has quick bursts.
void theyRest() {
    double glides[2][3], longest[2][3];
    for (Kind kind : All)
        for (int flap : {0, 1}) {
            const int k = int(kind);
            World w(kind, {0, 0, 500}, {0, species(kind).flight.cruiseSpeed, 0}), never = w;
            never.bird.params.restsFor = 0;
            w.aim(12, towards(0, 0), flap);
            never.aim(12, towards(0, 0), flap);
            double still = 0, glide = 0, all = 0, low = 1e9, jump = 0;
            double lowest = 1e9, highest = 0;
            const double from = w.s().pos.z;
            int rests = 0;
            for (int i = 0; i < 60 * 120; ++i) {
                const Vec3 was = w.s().vel;
                w.aim(Flight::dt, towards(0, 0), flap);
                never.aim(Flight::dt, towards(0, 0), flap);
                jump = std::max(jump, length(w.s().vel - was));
                low = std::min(low, w.s().airspeed - never.s().airspeed);
                lowest = std::min(lowest, w.s().pos.z - from);
                highest = std::max(highest, w.s().pos.z - from);
                const bool rest = w.s().stroke < 0.1;
                still += rest;
                rests += !rest && glide > 0;
                glide = rest ? glide + Flight::dt : 0;
                all = std::max(all, glide);
            }
            glides[flap][k] = still / (60 * 120);
            longest[flap][k] = all;
            std::printf("%-4s %s: gliding %.0f %% of the time, %d rests in a minute, %.1f s the "
                        "longest, step %.2f, height %+.1f to %+.1f, %+.1f at the end\n",
                        species(kind).name, flap ? "with W" : "alone ", 100 * glides[flap][k],
                        rests, all, jump, lowest, highest, w.s().pos.z - from);
            CHECK(jump < 0.15 && lowest > -3 && highest < 8 && rests >= 3);
            CHECK(!flap || low > -0.8);
        }
    const int n = int(Kind::Nor), r = int(Kind::Rai), b = int(Kind::Bris);
    CHECK(glides[0][b] > 0.85 && glides[0][n] > 0.7 && glides[0][n] < 0.85);
    CHECK(longest[0][b] > 9 && longest[0][n] > 5 && longest[0][r] > 2 && longest[0][r] < 5);
    CHECK(glides[1][b] > 0.45 && glides[1][n] > 0.2 && glides[1][n] < 0.45);
    CHECK(glides[1][r] > 0.2 && longest[1][r] < 1.4);
}

// In a stoop to the sea with the key held he opens his wings in time and skims it.
void raiSkims() {
    for (double height : {15.0, 40.0, 100.0, 900.0})
        for (double swell : {0.0, 1.5}) {
            World w(Kind::Rai, {0, 0, height}, {34, 0, 0});
            w.water.swell = swell;
            double look = 0, jump = 0, lowest = 1e9, fastest = 0, low = 0;
            while (w.t < 30) {
                // The game levels the look as he pulls out.
                look += ((w.s().skims ? 0 : -76) - look) * Flight::dt / 0.25;
                FlightInput in = steerToward(w.s(), towards(90, look), w.bird.params);
                in.fold = 1;
                const Vec3 was = w.s().vel;
                w.step(in);
                const double over = w.s().pos.z - w.water.height(w.s().pos.x, 0, w.t);
                jump = std::max(jump, length(w.s().vel - was));
                lowest = std::min(lowest, over);
                fastest = std::max(fastest, w.s().airspeed);
                low += over < 4 ? Flight::dt : 0;
            }
            std::printf("Rai from %.0f m, swell %.1f: %.0f m/s, %.2f m over the sea, %.1f s under "
                        "4 m, step %.2f\n",
                        height, swell, fastest, lowest, low, jump);
            CHECK(!w.splash && jump < 4 && lowest > -1 && low > 3);
        }
}

// Too low to pull out he hits it, and loses his speed: he beats out as the gannet does.
void raiHitsTheSea() {
    for (double speed : {30.0, 60.0, 90.0}) {
        World w(Kind::Rai, {0, 0, 0.05 * speed}, {0, 0.3 * speed, -speed});
        double jump = 0, slowest = 1e9, least = 1e9;
        while (w.t < 9) {
            const Vec3 was = w.s().vel;
            w.step(input(0, 0, 1, w.t < 0.3 ? 1 : 0));
            jump = std::max(jump, length(w.s().vel - was));
            slowest = std::min(slowest, length(w.s().vel));
            least = std::min(least, w.s().pos.z);
        }
        std::printf("Rai into the sea at %.0f m/s: %.1f m under, down to %.1f m/s, step %.1f\n",
                    speed, -least, slowest, jump);
        CHECK(w.splash && !w.was(BirdMode::Underwater) && jump < 8.5 && slowest < 9);
        CHECK(w.s().mode == BirdMode::Flying && w.s().pos.z > 3 && w.s().airspeed > 20);
    }
}

// The falcon only touches the water, whatever it does there.
void raiLeavesTheWater() {
    for (double height : {3.0, 30.0, 300.0})
        for (double fold : {0.0, 1.0})
            for (bool brake : {false, true}) {
                World w(Kind::Rai, {0, 0, height}, {0, 18, -4});
                w.water.swell = 1.5;
                while (!w.splash && w.t < 60)
                    w.step(input(0, -1, 0, fold, brake));
                CHECK(w.splash || fold > 0); // in a stoop he skims it
                w.aim(4, towards(0, 5));
                CHECK(!w.was(BirdMode::Underwater) && w.s().mode == BirdMode::Flying);
                CHECK(w.s().pos.z > 1.5 && w.s().airspeed > 13);
            }
    // The brake held over the sea, for a minute.
    World w(Kind::Rai, {0, 0, 5}, {0, 15, 0});
    w.run(60, input(0, 0, 0, 0, true));
    CHECK(w.s().pos.z > -0.6);
}

// The gull dips in, and comes up floating.
void brisFloats() {
    for (double height : {10.0, 300.0}) {
        World d(Kind::Bris, {0, 0, height}, {0, 14, 0});
        double jump = 0, least = 0, top = -1;
        while (d.t < 16) {
            const Vec3 was = d.s().vel;
            d.step(input(0, 0, 0, 1));
            jump = std::max(jump, length(d.s().vel - was));
            least = std::min(least, d.s().pos.z);
            if (d.s().mode == BirdMode::Floating)
                top = std::max(top, d.s().pos.z);
        }
        std::printf("Bris from %.0f m: %.2f m under, %.2f over, step %.1f\n", height, -least, top,
                    jump);
        CHECK(least < -0.3 && least > -1.2 && top < 0.4 && jump < 8.5);
        CHECK(d.s().mode == BirdMode::Floating && length(d.s().vel) < 0.1);
    }
    World w(Kind::Bris, {0, 0, 40}, {0, 14, 0});
    w.run(8, input(0, 0, 0, 1));
    CHECK(w.splash && !w.was(BirdMode::Underwater) && w.s().mode == BirdMode::Floating);
    w.air.w = [](const Vec3 &, double) { return Vec3{0, 9, 0}; };
    w.run(6, {});
    CHECK(w.s().vel.y > 0.4 && std::fabs(w.s().pos.z) < 0.01);
    w.run(0.1, input(0, 0, 1));
    w.run(5, {});
    CHECK(w.s().mode == BirdMode::Flying && w.s().pos.z > 1 && w.s().airspeed > 9);
    // With W held all the time she rests a moment, and goes.
    World h(Kind::Bris, {0, 0, 40}, {0, 14, 0});
    while (!h.splash && h.t < 20)
        h.step(input(0, 0, 1, 1));
    h.run(1.5, input(0, 0, 1));
    CHECK(h.s().mode == BirdMode::Floating);
    h.run(2, input(0, 0, 1));
    CHECK(h.s().mode == BirdMode::Flying);
}

// Over the edge of a cliff, against the wind that climbs it, it stays where it is, hardly beating,
// and turns, rises and sinks when asked. Let go, it flies on without falling.
void brisHangs() {
    World w(Kind::Bris, {0, -30, 125}, {0, -17, 0});
    w.ground.h = [](double, double y) { return y > 0 ? 100.0 : -20.0; };
    w.air.w = [](const Vec3 &p, double t) {
        return Vec3{0, 9 + std::sin(t), 1.6 * std::exp(-std::pow((p.y + 30) / 60, 2))};
    };
    w.run(6, input(0, 0, 0, 0, true));
    const Vec3 at = w.s().pos;
    double beats = 0, jolt = 0;
    for (int i = 0; i < 20 * 120; ++i) {
        const Vec3 v = w.s().vel;
        w.step(input(0, 0, 0, 0, true));
        beats += w.s().stroke / (20 * 120);
        jolt = std::max(jolt, length(w.s().vel - v) / Flight::dt);
    }
    const Vec3 moved = w.s().pos - at;
    std::printf(
        "Bris hangs: %.1f m along and %.1f m up in 20 s, stroke %.2f, %.1f m/s of air, %.1f "
        "m/s2 at most\n",
        std::hypot(moved.x, moved.y), moved.z, beats, w.s().airspeed, jolt);
    CHECK(std::hypot(moved.x, moved.y) < 12 && std::fabs(moved.z) < 8 && beats < 0.1);
    CHECK(w.s().airspeed > 7 && jolt < 6);
    const double high = w.s().pos.z;
    w.run(2, input(0, 1, 0, 0, true));
    CHECK(w.s().pos.z > high + 2);
    const double heading = std::atan2(w.s().pathForward.x, w.s().pathForward.y);
    w.run(1, input(1, 0, 0, 0, true));
    CHECK(std::remainder(std::atan2(w.s().pathForward.x, w.s().pathForward.y) - heading, 2 * Pi) >
          0.3);
    const double before = w.s().pos.z;
    double lowest = 1e9;
    for (int i = 0; i < 6 * 120; ++i) {
        w.step(steerToward(w.s(), towards(180, 0), w.bird.params));
        lowest = std::min(lowest, w.s().pos.z);
    }
    std::printf("  and flies on: %.1f m down, %.1f m/s after 6 s\n", before - lowest,
                w.s().airspeed);
    CHECK(before - lowest < 8 && w.s().airspeed > 12);
    // Without wind it does not: the brake slows it, as always.
    World v(Kind::Bris, {0, 0, 200}, {0, 17, 0});
    v.run(5, input(0, 0, 0, 0, true));
    CHECK(v.s().hang == 0);
}

// Where the air rises it does not beat.
void brisSoars() {
    double beats[2];
    for (double rising : {0.0, 1.6}) {
        World w(Kind::Bris, {0, 0, 100}, {0, 19, 0});
        w.air.w = [=](const Vec3 &, double) { return Vec3{0, 0, rising}; };
        double sum = 0;
        for (int i = 0; i < 40 * 120; ++i) {
            w.step(steerToward(w.s(), towards(0, 0), w.bird.params));
            sum += w.s().stroke;
        }
        beats[rising > 0] = sum;
        CHECK(w.s().pos.z > 95);
    }
    CHECK(beats[1] < 0.3 * beats[0]);
}

// Another bird in the same place: it goes on as it went, whatever it was doing.
void theyTakeTurns() {
    const auto change = [](World &w, Kind from, Kind to, const FlightInput &in, double seconds) {
        double jolt = 0;
        const FlightParams &a = species(from).flight, &b = species(to).flight;
        for (int i = 0, n = int(seconds / Flight::dt); i < n; ++i) {
            w.bird.params = FlightParams::between(a, b, std::min(1.0, i * Flight::dt / 1.5));
            const Vec3 v = w.s().vel;
            w.step(in);
            jolt = std::max(jolt, length(w.s().vel - v) / Flight::dt);
        }
        return jolt;
    };
    for (Kind from : All)
        for (Kind to : All) {
            World w(from, {0, 0, 900}, {0, species(from).flight.cruiseSpeed, 0});
            w.run(2, input(0.3));
            const Vec3 at = w.s().pos, v = w.s().vel;
            const double still = change(w, from, to, input(0.3), 1);
            CHECK(length(w.s().pos - at - v) < 8 && still < 40);
            World d(from, {0, 0, 900}, {0, 25, 0});
            d.run(4, input(0, 0, 0, 1));
            const double falls = change(d, from, to, input(0, 0, 0, 1), 5);
            CHECK(falls < 45);
            CHECK(d.s().airspeed < 1.15 * species(to).flight.foldedMaxSpeed);

            World p(from, {}, {});
            p.ground.h = [](double, double) { return 10.0; };
            p.bird.perch({1, 2, 10}, {1, 0, 0});
            change(p, from, to, {}, 2);
            CHECK(p.s().mode == BirdMode::Perched &&
                  length(p.s().pos - Vec3{1, 2, 10 + Flight::footHeight}) < 1e-9);
        }
    for (Kind from : {Kind::Nor, Kind::Bris}) { // resting on the water, a falcon goes
        World w(from, {0, 0, 1}, {0, 10, -1});
        w.run(8, input(0, 0, 0, 0, true));
        CHECK(w.s().mode == BirdMode::Floating);
        change(w, from, Kind::Rai, {}, 5);
        CHECK(w.s().mode == BirdMode::Flying && w.s().pos.z > 2);
    }
    World w(Kind::Nor, {0, 0, 40}, {0, 14, 0}); // and under it, it comes out first
    while (w.s().mode != BirdMode::Underwater && w.t < 20)
        w.step(input(0, 0, 0, 1));
    change(w, Kind::Nor, Kind::Rai, input(0, 0, 0, 0, true), 9);
    w.run(3, {}); // with the brake held he goes on touching the water
    CHECK(w.s().mode == BirdMode::Flying);
}

// How they drop: the falcon closed, the gull with angled wings that neither cross nor swing. In the
// air she keeps her feet in her feathers, and lets them hang as she brakes.
void theirStoop() {
    for (Kind kind : {Kind::Rai, Kind::Bris}) {
        const Skeleton rest = scaled(gannetBones(), species(kind).span / species(Kind::Nor).span);
        const bool rai = kind == Kind::Rai;
        GannetPose p(species(kind).plumage, rest);
        World w(kind, {0, 0, 900}, {0, species(kind).flight.cruiseSpeed, 0});
        const auto frame = [&](const FlightInput &in) {
            w.step(in);
            w.step(in);
            p.step(w.s(), in, w.air, w.t, 2 * Flight::dt);
        };
        const auto toes = [&] { return rotate(p.turn[bone::WebL], {-1, 0, 0}).x; };
        const auto shank = [&] { return rotate(p.turn[bone::FootL], {-1, 0, 0}).z; };
        const auto tip = [&](bool right) { // across the bird, + is its own side, in cm
            Vec3 at{0, 0, 0};
            int b = bone::of(bone::Tip + 9, right);
            for (int up = rest[b].parent; up >= 0; b = up, up = rest[b].parent)
                at = at + rotate(p.turn[up], rest[b].head - rest[up].head);
            return right ? -at.y : at.y;
        };
        for (int i = 0; i < 120; ++i)
            frame({});
        if (!rai)
            CHECK(shank() > 0.4 && toes() > 0.8); // up, and folded forwards
        double least = 1e9, most = -1e9;
        for (int i = 0; i < 300; ++i) {
            frame(input(0, 0, 0, 1));
            for (bool right : {false, true})
                if (i > 90)
                    least = std::min(least, tip(right)), most = std::max(most, tip(right));
        }
        std::printf("%-4s drops with its wing tips %.1f to %.1f cm out\n", species(kind).name,
                    least, most);
        CHECK(rai ? most < 15 : least > 5 && most < 45);
        FlightInput slow;
        slow.brake = true;
        for (int i = 0; i < 300; ++i)
            frame(slow);
        CHECK(shank() < -0.5);
    }
}

// They stand where the game begins, and leave.
void theyStandOnTheLight() {
    if (without_models())
        return;
    Solids light;
    CHECK(light.load(SolidsFile));
    for (Kind kind : All) {
        World w(kind, {}, {});
        w.bird.perch(RobaleiraPerch, {0.3, 0.95, 0});
        w.air.w = [](const Vec3 &, double) { return Vec3{4, -7, 0.5}; };
        const auto step = [&](const FlightInput &in) {
            w.bird.step(in, Built(w.ground, &light, w.s()), w.air, w.water, w.t);
            w.t += Flight::dt;
            w.graze |= w.s().graze;
            w.crash |= w.s().crash;
        };
        for (int i = 0; i < 240; ++i)
            step({});
        CHECK(length(w.s().pos - RobaleiraPerch - Vec3{0, 0, Flight::footHeight}) < 1e-9);
        for (int i = 0; i < 480; ++i)
            step(input(0, 0, 1));
        CHECK(w.s().mode == BirdMode::Flying && !w.graze && !w.crash);
        CHECK(length(w.s().pos - RobaleiraPerch) > 30 && w.s().pos.z > 15);
    }
}

// On a rock that leans to a side, or goes up ahead, each foot is on it and lies along it.
void theirFeetFindTheRock() {
    for (Kind kind : All)
        for (double across : {0.0, 0.25, -0.25})
            for (double along : {0.0, 0.2, -0.2}) {
                Ground rock;
                rock.h = [=](double x, double y) { return 10 + across * x + along * y; };
                BirdState s;
                s.mode = BirdMode::Perched;
                s.pos = {0, 0, 10 + Flight::footHeight};
                GannetPose pose(species(kind).plumage,
                                scaled(gannetBones(), species(kind).span / 1.8));
                const Skeleton rest = scaled(gannetBones(), species(kind).span / 1.8);
                Air calm;
                Vec3 up[2]; // of the sole, in its bone
                for (int i = 0; i < 300; ++i)
                    pose.step(s, {}, calm, i / 60.0, 1 / 60.0);
                for (int k = 0; k < 2; ++k) {
                    const Quat q = pose.turn[bone::WebL + k];
                    up[k] = rotate({q.w, -q.x, -q.y, -q.z}, {0, 0, 1});
                }
                pose.standOn(s, rock);
                for (int i = 0; i < 300; ++i)
                    pose.step(s, {}, calm, i / 60.0, 1 / 60.0);
                double sole[2];
                for (int k = 0; k < 2; ++k) {
                    const Vec3 hip = rest[bone::FootL + k].head,
                               shank = rest[bone::WebL + k].head - hip;
                    const Vec3 at = pose.shift + rotate(pose.turn[bone::Body], hip + pose.hips) +
                                    rotate(pose.turn[bone::FootL + k], shank);
                    // Forward is north, and left is west.
                    sole[k] = at.z - 100 * (rock.h(-at.y / 100, at.x / 100) - s.pos.z);
                    const Vec3 n = rotate(pose.turn[bone::WebL + k], up[k]);
                    CHECK(length(n - normalized(Vec3{-along, across, 1})) < 0.03);
                }
                CHECK(std::fabs(sole[0] - sole[1]) < 0.8);
            }
}

// Standing for a while, she keeps her weight over her feet: neither to one side nor before them.
void brisOverHerFeet() {
    // Of her own model: her hip, her ankle and the middle of her body, in cm.
    const Vec3 hip{-9.2, 2.5, -3.6}, ankle{-18.6, 2.2, -2.5}, weight{-5.5, 0, -0.5};
    Skeleton own = scaled(gannetBones(), species(Kind::Bris).span / species(Kind::Nor).span);
    for (int k = 0; k < 2; ++k) {
        const double side = k ? -1 : 1;
        own[bone::FootL + k].head = {hip.x, side * hip.y, hip.z};
        own[bone::WebL + k].head = {ankle.x, side * ankle.y, ankle.z};
    }
    GannetPose p(species(Kind::Bris).plumage, own);
    BirdState s;
    s.mode = BirdMode::Perched;
    Air calm;
    double aside = 0, ahead = 0;
    for (int i = 0; i < 60 * 60; ++i) {
        p.step(s, {}, calm, i / 60.0, 1 / 60.0);
        if (i < 120)
            continue;
        Vec3 feet{0, 0, 0};
        for (int k = 0; k < 2; ++k) {
            const Vec3 h = own[bone::FootL + k].head;
            feet = feet + (p.shift + rotate(p.turn[bone::Body], h + p.hips) +
                           rotate(p.turn[bone::FootL + k], own[bone::WebL + k].head - h)) *
                              0.5;
        }
        const Vec3 off = p.shift + rotate(p.turn[bone::Body], weight) - feet;
        aside = std::max(aside, std::fabs(off.y));
        ahead = std::max(ahead, std::fabs(off.x));
    }
    std::printf("Bris stands with her weight %.1f cm aside and %.1f before or behind her ankles\n",
                aside, ahead);
    CHECK(aside < 1 && ahead < 1.5);
}

// Among hills, cliffs and waves with any hands, and changing of bird: nothing breaks.
void nonsense() {
    for (int seed = 0; seed < 9; ++seed) {
        std::mt19937 rng(seed);
        std::uniform_real_distribution<double> any(-1, 1);
        Kind kind = All[seed % 3];
        World w(kind, {0, 0, 150}, {0, 18, 0});
        w.bird.assist = Assist(seed / 3);
        w.water.swell = 2;
        w.ground.h = [](double x, double y) {
            const double h = 120 * std::sin(x / 90) * std::cos(y / 110) + 25;
            return h > 20 ? h + 60 : h;
        };
        w.air.w = [](const Vec3 &p, double t) {
            return Vec3{9 * std::sin(t / 7), 7 * std::cos(p.x / 50), 4 * std::sin(p.y / 40 + t)};
        };
        FlightInput in;
        int bad = 0;
        double top = 0;
        for (int i = 0; i < 10 * 60 * 120; ++i) {
            if (i % 60 == 0) {
                in = input(any(rng), any(rng), std::max(0.0, any(rng)), any(rng) > 0.4 ? 1 : 0,
                           any(rng) > 0.5);
                in.acro = any(rng) > 0.6;
            }
            if (seed >= 6 && i % 1500 == 0) {
                kind = All[rng() % 3];
                w.bird.params = species(kind).flight;
            }
            w.step(in);
            const BirdState &s = w.s();
            const double h = w.ground.h(s.pos.x, s.pos.y);
            top = std::max(top, s.airspeed);
            bad += !std::isfinite(s.pos.x + s.pos.z + s.up.x + s.forward.z + s.airspeed) ||
                   s.airspeed > 125 || (h > 0.5 && s.pos.z <= h);
        }
        std::printf("nonsense %d, %s: %.0f m/s at most, modes %d\n", seed, species(kind).name, top,
                    w.modes);
        CHECK(bad == 0);
        if (seed % 3 == 1 && seed < 6)
            CHECK(!w.was(BirdMode::Underwater));
        if (seed % 3 == 2 && seed < 6)
            CHECK(!w.was(BirdMode::Underwater));
    }
}

void theirNames() {
    CHECK(kindOf("rai") == Kind::Rai && kindOf("Falcon") == Kind::Rai);
    CHECK(kindOf("BRIS") == Kind::Bris && kindOf("gull") == Kind::Bris);
    CHECK(kindOf("nor") == Kind::Nor && kindOf("") == Kind::Nor && kindOf("hen") == Kind::Nor);
    // Nor is what the flight and the pose have by themselves.
    const FlightParams plain;
    for (const std::string &name : FlightParams::names())
        CHECK(!name.empty());
    const FlightParams half = FlightParams::between(plain, species(Kind::Rai).flight, 0.5);
    CHECK(std::fabs(half.cruiseSpeed - (30 + species(Kind::Rai).flight.cruiseSpeed) / 2) < 1e-9);
}

} // namespace

int main() {
    theirNumbers();
    theyGoWhereTheyPoint();
    theSeaInAStorm();
    theyRest();
    raiSkims();
    raiHitsTheSea();
    raiLeavesTheWater();
    brisFloats();
    brisHangs();
    brisSoars();
    theyTakeTurns();
    theirStoop();
    theyStandOnTheLight();
    theirFeetFindTheRock();
    brisOverHerFeet();
    nonsense();
    theirNames();
    return check_result();
}
