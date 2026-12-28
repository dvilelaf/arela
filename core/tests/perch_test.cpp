#include "arela/flight.h"
#include "check.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <vector>

using namespace arela;

namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180;

struct Ground : Terrain {
    std::function<double(double, double)> h = [](double, double) { return 10.0; };
    double height(double x, double y) const override { return h(x, y); }
};
struct Air : Wind {
    Vec3 w{0, 0, 0};
    Vec3 at(const Vec3 &, double) const override { return w; }
};
struct Water : Sea {
    double height(double, double, double) const override { return 0; }
};

double angle(const Vec3 &a, const Vec3 &b) {
    return std::atan2(length(cross(a, b)), dot(a, b)) / Deg;
}

struct World {
    Flight bird;
    Ground ground;
    Air air;
    Water water;
    double t = 0;
    bool graze = false, crash = false;
    // Worst seen: position jump (m) and turn (degrees) in a step, depth inside rock (m).
    double jump = 0, turn = 0, inside = 0;

    const BirdState &s() const { return bird.state(); }
    void step(const FlightInput &in) {
        const BirdState was = s();
        bird.step(in, ground, air, water, t);
        t += Flight::dt;
        graze |= s().graze;
        crash |= s().crash;
        const double h = ground.h(s().pos.x, s().pos.y);
        if (h > 0.5)
            inside = std::max(inside, h - s().pos.z);
        // Rock hits and the sea keep the behaviour they always had.
        const bool hit =
            s().graze || s().crash || s().splash || s().mode == BirdMode::Floating ||
            s().mode == BirdMode::Underwater ||
            (!was.landing && was.mode != BirdMode::Perched && h > 0.5 && s().pos.z < h + 0.301);
        if (!hit) {
            const Vec3 moved = s().pos - was.pos - (s().vel + was.vel) * (Flight::dt / 2);
            jump = std::max(jump, length(moved));
            turn = std::max({turn, angle(was.forward, s().forward), angle(was.up, s().up)});
        }
    }
    void run(double seconds, const FlightInput &in) {
        for (int i = 0, n = int(std::lround(seconds / Flight::dt)); i < n; ++i)
            step(in);
    }
    bool perched() const { return s().mode == BirdMode::Perched; }
    bool onFeet() const {
        return std::fabs(s().pos.z - Flight::footHeight - ground.h(s().pos.x, s().pos.y)) < 1e-9;
    }
};

FlightInput braking() {
    FlightInput in;
    in.brake = true;
    return in;
}

void landsOnFlat() {
    World w;
    w.bird.reset({0, 0, 13}, {0, 11, -0.5});
    double flare = 0, nose = 0;
    bool ready = false;
    for (int i = 0; i < 720 && !w.perched(); ++i) {
        w.step(braking());
        ready |= w.s().perchReady;
        CHECK(w.s().flare >= flare);
        flare = w.s().flare;
        nose = std::max(nose, std::asin(w.s().forward.z) / Deg);
    }
    CHECK(w.perched() && ready && w.s().flare == 1 && nose > 30);
    CHECK(w.onFeet() && !w.graze && !w.crash);
    const Vec3 at = w.s().pos;
    w.air.w = {8, 0, 0};
    w.run(5, braking());
    CHECK(length(w.s().pos - at) == 0 && length(w.s().vel) == 0);
    CHECK(angle(w.s().forward, {-1, 0, 0}) < 1); // into the wind
    FlightInput turn;
    turn.roll = 1;
    w.run(1, turn);
    CHECK(angle(w.s().forward, {-1, 0, 0}) > 25 && length(w.s().pos - at) == 0);
    CHECK(w.jump < 0.03 && w.turn < 2);
}

void noAccidents() {
    World w;
    w.bird.reset({0, 0, 13}, {0, 11, -0.5});
    w.run(0.25, braking());
    CHECK(!w.s().landing);
    w.run(0.1, FlightInput{});
    w.run(0.25, braking());
    CHECK(!w.s().landing);
    // Too fast, too high, too steep or over the sea: the brake does what it did.
    for (int kind = 0; kind < 4; ++kind) {
        World v;
        if (kind == 2)
            v.ground.h = [](double x, double) { return 100 + x * std::tan(45 * Deg); };
        if (kind == 3)
            v.ground.h = [](double, double) { return -30.0; };
        const double z = kind == 0 ? 13 : kind == 1 ? 40 : kind == 2 ? 103 : 3;
        v.bird.reset({0, 0, z}, {0, kind == 0 ? 25.0 : 11.0, 0});
        for (int i = 0; i < 60; ++i) {
            v.step(braking());
            CHECK(!v.s().perchReady && !v.s().landing);
        }
    }
}

void abortsWithFlap() {
    World w;
    w.bird.reset({0, 0, 13}, {0, 11, -0.5});
    w.run(0.6, braking());
    CHECK(w.s().landing);
    FlightInput flap;
    flap.flap = 1;
    w.run(4, flap);
    CHECK(!w.perched() && w.s().pos.z > 12 && w.jump < 0.03 && w.turn < 2);
}

// A cliff: land of the given height north of y = 0, sea to the south.
std::function<double(double, double)> cliff(double top) {
    return [top](double, double y) { return y > 0 ? top : -30.0; };
}

void rimFromBelow() {
    for (double below : {1.0, 2.0, 3.0}) {
        World w;
        w.ground.h = cliff(50);
        w.bird.reset({0, -16, 50 - below}, {0, 12, 1});
        for (int i = 0; i < 600 && !w.perched(); ++i)
            w.step(braking());
        CHECK(w.perched() && w.onFeet() && w.s().pos.y > 0);
        CHECK(!w.graze && !w.crash && w.inside == 0 && w.jump < 0.03 && w.turn < 2);
    }
}

// A bird standing on a rim of the given height, facing north (inland).
World onRim(double top, const Vec3 &wind) {
    World w;
    w.ground.h = cliff(top);
    BirdState s;
    s.pos = {0, 2, top + Flight::footHeight};
    s.mode = BirdMode::Perched;
    w.bird.restore(s);
    w.air.w = wind;
    w.run(4, FlightInput{});
    return w;
}

void takesOff() {
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> any(-1, 1);
    for (int n = 0; n < 60; ++n) {
        World w = onRim(35 + 30 * std::fabs(any(rng)), {10 * any(rng), 10 * any(rng), 0});
        CHECK(w.perched());
        FlightInput in;
        const int how = n % 3;
        (how == 0 ? in.flap : how == 1 ? in.fold : in.pitch) = how == 2 ? -1 : 1;
        for (int i = 0; i < 360 && w.perched(); ++i)
            w.step(in);
        CHECK(!w.perched());
        const Vec3 from = w.s().pos;
        double fastest = 0;
        for (int i = 0; i < 120; ++i) {
            w.step(how == 0 ? in : FlightInput{});
            fastest = std::max(fastest, length(w.s().vel));
        }
        FlightInput fly;
        fly.flap = 0.7;
        w.run(5, fly);
        CHECK(w.s().mode == BirdMode::Flying && w.s().airspeed > 11 && w.s().pos.z > 3);
        CHECK(length(w.s().pos - from) > 20 && (how == 0 || fastest > 8));
        CHECK(!w.crash && w.inside == 0 && w.jump < 0.03 && w.turn < 2);
    }
    // Folding on flat ground goes nowhere.
    World w;
    BirdState s;
    s.pos = {0, 0, 10 + Flight::footHeight};
    s.mode = BirdMode::Perched;
    w.bird.restore(s);
    FlightInput fold;
    fold.fold = 1;
    w.run(2, fold);
    CHECK(w.perched() && w.onFeet());
}

// It crouches before it jumps, and a tap of the key is enough.
void crouches() {
    for (double held : {0.05, 1.0}) {
        World w = onRim(50, {0, 6, 0}); // facing the wind and the sea
        const Vec3 at = w.s().pos;
        FlightInput flap;
        flap.flap = 1;
        double left = 0, crouch = 0;
        for (int i = 0; i < 240 && w.perched(); ++i, left += Flight::dt) {
            w.step(left < held ? flap : FlightInput{});
            CHECK(!w.perched() || (length(w.s().pos - at) == 0 && w.s().crouch >= crouch));
            crouch = std::max(crouch, w.s().crouch);
        }
        CHECK(!w.perched() && w.s().crouch == 0);
        CHECK(left > 0.2 && left < 0.3 && crouch > 0.9);
    }
}

// Placed on a rail in the air, it stays there looking where it was told until it is asked to leave.
void startsPerched() {
    World w;
    w.ground.h = cliff(5);
    w.air.w = {0, -8, 0};
    const Vec3 feet{1, 2, 25.5}, look{std::sin(20 * Deg), std::cos(20 * Deg), 0};
    w.bird.perch(feet, look);
    w.run(10, FlightInput{});
    CHECK(w.perched() && length(w.s().pos - feet - Vec3{0, 0, Flight::footHeight}) < 1e-9);
    CHECK(angle(w.s().pathForward, look) < 0.5);
    FlightInput flap;
    flap.flap = 1;
    w.run(3, flap);
    CHECK(w.s().mode == BirdMode::Flying && w.s().airspeed > 15 && w.s().pos.z > 25);
    CHECK(angle({w.s().vel.x, w.s().vel.y, 0}, look) < 10 && w.jump < 0.03 && w.turn < 2);
}

// A rough height field on a 1 m grid, bilinear, like the detailed rock.
std::function<double(double, double)> rough(unsigned seed, double base, double amplitude) {
    const auto at = [=](int i, int j) {
        unsigned h = unsigned(i) * 374761393u + unsigned(j) * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return ((h ^ (h >> 16)) & 1023) / 1023.0;
    };
    return [=](double x, double y) {
        const int i = int(std::floor(x)), j = int(std::floor(y));
        const double fx = x - i, fy = y - j;
        const double bumps = (at(i, j) * (1 - fx) + at(i + 1, j) * fx) * (1 - fy) +
                             (at(i, j + 1) * (1 - fx) + at(i + 1, j + 1) * fx) * fy;
        return base + amplitude * bumps + 1.5 * std::sin(x / 7) * std::cos(y / 9);
    };
}

void randomApproaches() {
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> any(-1, 1), part(0, 1);
    int landed = 0, onRough = 0;
    for (int n = 0; n < 200; ++n) {
        World w;
        const int kind = n % 5;
        const double slope = std::tan(45 * Deg * part(rng));
        if (kind == 0)
            w.ground.h = [=](double, double y) { return 20 + slope * y * 0.5; };
        if (kind == 1)
            w.ground.h = [=](double x, double) { return 60 + slope * x; };
        if (kind == 2)
            w.ground.h = cliff(30 + 40 * part(rng));
        if (kind >= 3)
            w.ground.h = rough(n, 20, kind == 3 ? 0.25 : 1.5);
        const Vec3 pos{any(rng) * 3, -12 - 8 * part(rng), 0};
        const double top = std::max(w.ground.h(0, 1), w.ground.h(pos.x, pos.y));
        const double z = top + (kind == 2 ? -2.5 + 5 * part(rng) : 0.8 + 6 * part(rng));
        const Vec3 wind{6 * any(rng), 6 * any(rng), kind == 2 ? 2 * part(rng) : 0};
        w.air.w = wind;
        w.bird.assist = Assist(n % 3);
        w.bird.reset({pos.x, pos.y, z}, {2 * any(rng), 8 + 8 * part(rng), any(rng)});
        BirdState saved;
        double savedT = 0;
        for (int i = 0; i < 960; ++i) {
            if (i == 60) {
                saved = w.s();
                savedT = w.t;
            }
            w.step(braking());
        }
        landed += w.perched();
        onRough += w.perched() && kind >= 3;
        const bool safe = w.perched() ? w.onFeet() : w.s().pos.z > -0.01;
        if (!safe || w.inside > 1e-9 || w.jump > 0.03 || w.turn > 2)
            std::printf("  approach %d: perched %d inside %.3f jump %.3f turn %.2f\n", n,
                        int(w.perched()), w.inside, w.jump, w.turn);
        CHECK(safe && w.inside <= 1e-9 && w.jump <= 0.03 && w.turn <= 2);

        const Vec3 end = w.s().pos, look = w.s().forward;
        w.bird.restore(saved);
        w.t = savedT;
        w.run((960 - 60) * Flight::dt, braking());
        CHECK(length(w.s().pos - end) == 0 && length(w.s().forward - look) == 0);
    }
    std::printf("  %d of 200 perched, %d of 80 on rough rock\n", landed, onRough);
    CHECK(landed > 80 && onRough > 20);
}

} // namespace

int main() {
    landsOnFlat();
    noAccidents();
    abortsWithFlap();
    rimFromBelow();
    takesOff();
    crouches();
    startsPerched();
    randomApproaches();
    return check_result();
}
