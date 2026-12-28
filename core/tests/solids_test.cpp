#include "arela/lighthouse.h"
#include "arela/species.h"
#include "check.h"
#include "models.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <random>
#include <string>

using namespace arela;

namespace {

constexpr double Deg = 3.14159265358979323846 / 180;
constexpr Vec3 Town{-10990, -10400, 0};
const std::string Data = std::string(__FILE__, std::string(__FILE__).find_last_of("/")) + "/data/";

// The land round the old town: every 4 m, from the south-west, in cm over 100 m under the sea.
struct Ground {
    static constexpr int Side = 151;
    std::vector<std::uint16_t> up = std::vector<std::uint16_t>(Side * Side);
    Ground() {
        std::ifstream file(Data + "ground.u16", std::ios::binary);
        CHECK(file.read(reinterpret_cast<char *>(up.data()), Side * Side * 2));
    }
    double at(double x, double y) const {
        const double e = std::clamp((x - Town.x + 300) / 4, 0.0, Side - 1.001),
                     n = std::clamp((y - Town.y + 300) / 4, 0.0, Side - 1.001);
        const int i = int(e), j = int(n);
        const auto h = [&](int a, int b) { return up[(j + b) * Side + i + a] / 100.0 - 100; };
        const double low = h(0, 0) + (h(1, 0) - h(0, 0)) * (e - i),
                     high = h(0, 1) + (h(1, 1) - h(0, 1)) * (e - i);
        return low + (high - low) * (n - j);
    }
};

struct Calm : Terrain, Wind, Sea {
    double height(double x, double y) const override {
        static const Ground ground;
        return ground.at(x, y);
    }
    Vec3 at(const Vec3 &, double) const override { return {0, 0, 0}; }
    double height(double, double, double) const override { return 0; }
};

Vec3 along(double azimuth, double up = 0) {
    return {std::sin(azimuth * Deg) * std::cos(up * Deg),
            std::cos(azimuth * Deg) * std::cos(up * Deg), std::sin(up * Deg)};
}

// A box of 10 by 10 m and 8 m high, a taller one that touches it, and a gable.
void shapes() {
    Solids s;
    const std::vector<Vec3> box{{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}};
    s.add(box, -1000, {{0, 0, 8}});
    CHECK(s.top(5, 5) == 8 && s.top(11, 5) == Solids::kNone);
    const auto near = [&](double x, double y, double z) { return s.nearest({x, y, z}, 5); };
    CHECK(std::fabs(near(13, 5, 4).distance - 3) < 1e-6 && near(13, 5, 4).normal.x > 0.999);
    CHECK(std::fabs(near(5, 5, 10).distance - 2) < 1e-6 && near(5, 5, 10).normal.z > 0.999);
    CHECK(std::fabs(near(13, 5, 12).distance - 5) < 1e-6);
    CHECK(near(9, 5, 4).distance < -0.99 && near(9, 5, 4).normal.x > 0.999);
    CHECK(near(5, 5, 7.5).distance < 0 && near(5, 5, 7.5).normal.z > 0.999);
    CHECK(std::fabs(s.sweep({20, 5, 4}, {-1, 0, 0}, 40, 0.4) - 9.6) < 0.05);
    CHECK(s.sweep({20, 5, 9}, {-1, 0, 0}, 40, 0.4) == 40);
    // Along two houses in a row it slides without a jolt where they meet.
    s.add({{10, 0, 0}, {20, 0, 0}, {20, 10, 0}, {10, 10, 0}}, -1000, {{0, 0, 12}});
    std::vector<Vec3> walls;
    Vec3 p{1, -0.5, 4};
    for (int i = 0; i < 90; ++i) {
        const Vec3 was = p;
        p = s.slide(p, p + Vec3{0.2, 0.1, 0}, 0.4, walls);
        CHECK(std::fabs(p.y + 0.4) < 0.11 && std::fabs(p.x - was.x - 0.2) < 1e-6);
    }
    // Under a roof with a gable, and air under a gallery.
    s.add({{40, 0, 0}, {50, 0, 0}, {50, 6, 0}, {40, 6, 0}}, 3, {{0, 0.5, 6}, {0, -0.5, 9}});
    CHECK(std::fabs(s.top(45, 3) - 7.5) < 1e-6 && std::fabs(s.top(45, 1) - 6.5) < 1e-6);
    CHECK(near(45, 3, 1).distance > 1.99 && near(45, 3, 1).normal.z < -0.999);
}

// Braking under the eaves of a house, the bird lands in the street, not at once on the roof.
void eaves() {
    Solids s;
    s.add({{0, -20, 0}, {60, -20, 0}, {60, 3, 0}, {0, 3, 0}}, 8, {{0, 0, 30}});
    const Calm world;
    for (Kind kind : {Kind::Nor, Kind::Rai, Kind::Bris})
        for (double y = -8; y < 3; y += 0.1)
            for (double speed : {8.0, 12.0}) {
                Flight bird;
                bird.params = species(kind).flight;
                bird.reset({5, y, 5}, {0, speed, 0}); // out into the street
                FlightInput in;
                in.brake = true;
                double highest = 0;
                for (int i = 0; i < 480; ++i) {
                    bird.step(in, Built(world, &s, bird.state()), world, world, i * Flight::dt);
                    highest = std::max(highest, bird.state().pos.z);
                }
                CHECK(highest < 9);
            }
}

// A street on the ground, and a bridge with air under it.
void pavements() {
    struct Hill : Terrain {
        double height(double x, double) const override { return 0.1 * x; }
    } hill;
    Solids s;
    CHECK(s.top(5, 1) == Solids::kNone);
    s.pave({{0, 0, 1}, {20, 0, 3}, {20, 4, 3}, {0, 4, 1}}, false);
    s.pave({{0, 0, 9}, {20, 0, 9}, {20, 4, 9}, {20, 4, 9}}, true);
    CHECK(std::fabs(s.top(5, 3) - 1.5) < 1e-6 && std::fabs(s.top(5, 0.5) - 9) < 1e-6);
    CHECK(s.top(10, 5) == Solids::kNone && s.top(21, 1) == Solids::kNone);
    BirdState bird;
    bird.pos = {15, 1, 4};
    const Built built(hill, &s, bird);
    CHECK(std::fabs(built.land(15, 1) - 2.5) < 1e-6 && std::fabs(built.height(15, 1) - 9) < 1e-6);
    CHECK(built.land(30, 1) == hill.height(30, 1));
    bird.pos.z = 2;
    CHECK(Built(hill, &s, bird).land(15, 1) == 1.5); // under the edge of the street
}

// Where feet stand in streets and quays of Cedeira, against the highest triangle that is drawn
// there, taken from the meshes of the game. Lines: east, north, what is drawn, the ground under it.
void streets(const Solids &solids) {
    struct Flat : Calm {
        double up = 0;
        double height(double, double) const override { return up; }
    } world;
    std::ifstream file(Data + "streets.txt");
    double x = 0, y = 0, drawn = 0, worst = 0, sunk = 0;
    int count = 0, stood = 0;
    while (file >> x >> y >> drawn >> world.up) {
        ++count;
        const double off = std::fabs(Built(world, &solids, BirdState{}).height(x, y) - drawn);
        if (off > 0.02)
            std::printf("  %.2f %.2f: drawn at %.3f, the feet %.3f m off\n", x, y, drawn, off);
        worst = std::max(worst, off);
        // And it comes down there, over a ground so low that only the street holds it.
        world.up = drawn - 3;
        Flight bird;
        bird.reset({x, y, drawn + 1.5}, {0, 0.5, -0.5});
        FlightInput in;
        in.brake = true;
        double t = 0;
        for (int still = 0; still < 120 && t < 8; t += Flight::dt) {
            still += bird.state().mode == BirdMode::Perched;
            bird.step(in, Built(world, &solids, bird.state()), world, world, t);
        }
        const Vec3 at = bird.state().pos;
        if (bird.state().mode != BirdMode::Perched)
            continue;
        ++stood;
        const Built built(world, &solids, bird.state());
        sunk = std::max(sunk, std::fabs(at.z - Flight::footHeight - built.height(at.x, at.y)));
    }
    std::printf("streets: %d places, the feet %.3f m off at most; %d stood, %.3f m off\n", count,
                worst, stood, sunk);
    CHECK(count >= 200 && worst < 0.02 && stood > count * 3 / 4 && sunk < 0.02);
}

struct Worst {
    double depth = 1e9, slower = 1, jump = 0, turn = 0, lens = 1e9, shake = 0;
    double fastest = 0;
    int perched = 0, stuck = 0, tries = 0, blows = 0; // blows: more than 25 degrees at once
    int jolts = 0;                                    // of the lens, more than 0.25 m
    double seconds = 0;
    long steps = 0;
};

// One flight towards a place in the town, and out of it again.
void approach(Kind kind, const Solids &town, const Vec3 &to, double bearing, double up,
              double speed, int how, Worst &w) {
    const Calm world;
    Flight bird;
    bird.params = species(kind).flight;
    Boom boom;
    double t = 0;
    const Vec3 from = along(bearing);
    Vec3 start = to + from * 70;
    start.z = std::max(world.height(start.x, start.y), town.top(start.x, start.y)) + up;
    bird.reset(start, from * -speed);
    Vec3 lens = start, look = from * -1; // the camera turns late, as in the game
    Vec3 held = from * 3.4 + Vec3{0, 0, 0.9};
    const auto step = [&](const FlightInput &in, const Vec3 &aim) {
        const BirdState was = bird.state();
        const Built ground(world, &town, was);
        const auto began = std::chrono::steady_clock::now();
        bird.step(in, ground, world, world, t);
        w.seconds +=
            std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        ++w.steps;
        t += Flight::dt;
        const BirdState &s = bird.state();
        const double room = town.nearest(s.pos, 1).distance;
        w.depth = std::min(w.depth, room);
        w.fastest = std::max(w.fastest, s.airspeed);
        const double v = length(was.vel), now = length(s.vel);
        if (!s.landing && !was.landing && s.mode != BirdMode::Perched && v > 8 && t > 0.5 &&
            std::min(s.pos.z, was.pos.z) > ground.land(s.pos.x, s.pos.y) + 1.5) {
            w.slower = std::min(w.slower, now / v);
            w.blows += dot(was.vel, s.vel) < v * now * std::cos(25 * Deg);
            w.turn =
                std::max(w.turn, std::acos(std::min(1.0, dot(was.vel, s.vel) / v / now)) / Deg);
            w.jump = std::max(w.jump, length(s.pos - was.pos) - std::max(v, now) * Flight::dt);
        }
        look = normalized(look + (aim - look) * (Flight::dt / 0.1));
        const Vec3 arm = look * -3.4 + Vec3{0, 0, 0.9};
        const Vec3 before = lens;
        lens = boom.step(&town, s.pos, arm, Flight::dt);
        if (s.mode != BirdMode::Perched)
            w.lens = std::min(w.lens, town.nearest(lens, 1).distance);
        // What it moves more than the bird and the hand do.
        if (t > 0.5) {
            const double own = length(lens - before) - length(s.pos - was.pos) - length(arm - held);
            w.shake = std::max(w.shake, own);
            w.jolts += own > 0.25;
        }
        held = arm;
    };
    for (int i = 0; i < 7 * 120; ++i) {
        const Vec3 way = to - bird.state().pos;
        const Vec3 aim = way * (1 / std::max(length(way), 0.1));
        FlightInput in = steerToward(bird.state(), aim, bird.params);
        in.brake = how == 2 && length(way) < 45;
        in.fold = how == 1 || how == 4;
        in.flap = how == 3;
        step(in, aim);
        if (bird.state().mode == BirdMode::Perched)
            break;
    }
    ++w.tries;
    w.perched += bird.state().mode == BirdMode::Perched;
    const Vec3 last = bird.state().pos;
    double away = 0;
    // A slow bird takes longer to climb out of a yard.
    const double seconds = 10 * std::max(1.0, 30 / bird.params.cruiseSpeed);
    for (int i = 0; i < seconds * 120 && away < 60; ++i) {
        const Vec3 aim = along(bearing, 25);
        FlightInput in = steerToward(bird.state(), aim, bird.params);
        in.flap = 1;
        step(in, aim);
        away = std::max(away, length(bird.state().pos - last));
    }
    if (away < 60) {
        ++w.stuck;
        std::printf("  stuck: how %d bearing %.0f up %.0f speed %.0f to %.1f %.1f %.1f, at %.1f "
                    "%.1f %.1f\n",
                    how, bearing, up, speed, to.x, to.y, to.z, bird.state().pos.x,
                    bird.state().pos.y, bird.state().pos.z);
    }
}

void town(Kind kind, const Solids &solids, int targets) {
    const char *names[] = {"cruise", "dive", "brake", "flap", "stoop from 300 m"};
    std::printf("%s\n", species(kind).name);
    for (int how = 0; how < 5; ++how) {
        std::mt19937 random(how + 1);
        std::uniform_real_distribution<double> any(0, 1);
        Worst w;
        for (int k = 0; k < targets; ++k) {
            Vec3 to{Town.x + 300 * any(random) - 150, Town.y + 300 * any(random) - 150, 0};
            const double roof = solids.top(to.x, to.y);
            to.z = roof > 0 ? roof * (0.4 + 0.7 * any(random)) : 6; // a wall, a roof or a street
            to.z = std::max(to.z, Calm().height(to.x, to.y) + 3);
            for (int bearing = 0; bearing < 16; ++bearing)
                approach(kind, solids, to, 22.5 * bearing + 10 * any(random),
                         (how == 4 ? 260 : 3) + 40 * any(random),
                         how == 2 ? 14 : 20 + 25 * any(random), how, w);
        }
        std::printf(
            "%s: %.0f m/s, %d tries, nearest %.2f m, %d standing, %d stuck, %d blows; a step keeps "
            "%.2f of the speed, turns %.1f degrees and jumps %.3f m; lens %.2f m from a "
            "wall and %.3f m a step, %d jolts in %.0f s; %.1f us a step\n",
            names[how], w.fastest, w.tries, w.depth, w.perched, w.stuck, w.blows, w.slower, w.turn,
            w.jump, w.lens, w.shake, w.jolts, double(w.steps) * Flight::dt,
            1e6 * w.seconds / double(w.steps));
        CHECK(w.depth > 0.05 && w.stuck == 0 && w.fastest < 100);
        CHECK(w.slower > 0.8 && w.jump < 0.2);
        CHECK(w.blows <= w.tries / 10);
        CHECK(w.lens > 0.05 && w.jolts < 0.1 * double(w.steps) * Flight::dt);
        CHECK(w.seconds / double(w.steps) < 1e-4);
        CHECK(how != 2 || w.perched > w.tries / 3);
    }
}

} // namespace

int main(int count, char **args) {
    shapes();
    eaves();
    pavements();
    if (count < 2 && without_models())
        return check_result() ? 1 : Skipped;
    Solids solids;
    CHECK(solids.load(count > 1 ? args[1] : SolidsFile));
    if (count < 2)
        streets(solids);
    std::printf("%zu solids, %zu kB\n", solids.count(), solids.bytes() / 1000);
    for (Kind kind : {Kind::Nor, Kind::Rai, Kind::Bris})
        town(kind, solids, count > 2 ? std::stoi(args[2]) : kind == Kind::Nor ? 12 : 5);
    return check_result();
}
