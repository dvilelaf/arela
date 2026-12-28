#include "arela/lighthouse.h"
#include "check.h"
#include "models.h"

#include <algorithm>
#include <cmath>
#include <string>

using namespace arela;

namespace {

constexpr double Deg = 3.14159265358979323846 / 180;

// A piece of what the game reads: the lights, the hut, the beacon and the old town of Cedeira
// (tools/rock/solids.py).
const Solids &built() {
    static const Solids solids = [] {
        Solids s;
        CHECK(s.load(SolidsFile));
        return s;
    }();
    return solids;
}

// The yard of the light, and slopes down to the sea all round.
struct Yard : Terrain {
    double height(double x, double y) const override {
        const double r = std::hypot(x - RobaleiraLantern.x, y - RobaleiraLantern.y);
        return 19 - std::max(0.0, r - 16);
    }
};
struct Air : Wind {
    Vec3 w{0, 0, 0};
    Vec3 at(const Vec3 &, double) const override { return w; }
};
struct Water : Sea {
    double height(double, double, double) const override { return 0; }
};

struct World {
    Flight bird;
    Yard yard;
    Air air;
    Water water;
    double t = 0, inside = 0; // m, the deepest it was in the light

    const BirdState &s() const { return bird.state(); }
    double away() const {
        return std::hypot(s().pos.x - RobaleiraLantern.x, s().pos.y - RobaleiraLantern.y);
    }
    void step(const FlightInput &in, bool light = true) {
        const BirdState was = s();
        if (light)
            bird.step(in, Built(yard, &built(), was), air, water, t);
        else
            bird.step(in, yard, air, water, t);
        t += Flight::dt;
        BirdState any;   // the light is there for it
        if (away() < 14) // the shore round it is not what is tried here
            inside = std::max(inside,
                              Built(yard, &built(), any).height(s().pos.x, s().pos.y) - s().pos.z);
    }
    bool atThePerch() const {
        return s().mode == BirdMode::Perched &&
               length(s().pos - RobaleiraPerch - Vec3{0, 0, Flight::footHeight}) < 1e-9;
    }
};

Vec3 along(double azimuth) { return {std::sin(azimuth * Deg), std::cos(azimuth * Deg), 0}; }

FlightInput flapping(const World &w, const Vec3 &aim) {
    FlightInput in = steerToward(w.s(), aim, w.bird.params);
    in.flap = 1;
    return in;
}

// The take-off of the start is the one it was without the light.
void firstTakeOff() {
    for (int wind = 0; wind < 8; ++wind) {
        World with, without;
        for (World *w : {&with, &without}) {
            w->air.w = along(45 * wind) * 7;
            w->bird.perch(RobaleiraPerch, along(20));
        }
        for (int i = 0; i < 15 * 120; ++i) {
            const bool waits = i < 240;
            with.step(waits ? FlightInput{} : flapping(with, along(20)));
            without.step(waits ? FlightInput{} : flapping(without, along(20)), false);
            CHECK(length(with.s().pos - without.s().pos) == 0);
            CHECK(length(with.s().forward - without.s().forward) == 0);
        }
        CHECK(with.s().mode == BirdMode::Flying && with.away() > 100 && with.inside <= 0);
    }
}

void approaches() {
    const char *names[] = {"brake", "glide", "dive", "flap"};
    for (int how = 0; how < 4; ++how) {
        int perched = 0, elsewhere = 0, tries = 0;
        double inside = -1e9;
        for (int bearing = 0; bearing < 16; ++bearing)
            for (double up : {21.0, 24.0, 26.5, 30.0, 45.0})
                for (double speed : {10.0, 14.0, 28.0})
                    for (Assist assist : {Assist::Natural, Assist::Free})
                        for (double wind : {0.0, 8.0}) {
                            World w;
                            w.bird.assist = assist;
                            w.air.w = along(230) * wind;
                            const Vec3 from = along(22.5 * bearing);
                            w.bird.reset({RobaleiraPerch.x + from.x * 40,
                                          RobaleiraPerch.y + from.y * 40, up},
                                         from * -speed);
                            for (int i = 0; i < 12 * 120; ++i) {
                                const Vec3 to =
                                    RobaleiraPerch + Vec3{0, 0, how == 2 ? -6.0 : 0.5} - w.s().pos;
                                FlightInput in = steerToward(
                                    w.s(), to * (1 / std::max(length(to), 0.1)), w.bird.params);
                                in.brake = how == 0;
                                in.fold = how == 2;
                                in.flap = how == 3;
                                w.step(in);
                            }
                            ++tries;
                            perched += w.atThePerch();
                            elsewhere += w.s().mode == BirdMode::Perched && !w.atThePerch();
                            // And out of there, wherever it ended, with its back to the lantern.
                            const Vec3 off = w.s().pos - Vec3{RobaleiraLantern.x,
                                                              RobaleiraLantern.y, w.s().pos.z};
                            const Vec3 out =
                                w.atThePerch() ? along(20) : off * (1 / std::max(0.1, length(off)));
                            double farthest = 0;
                            for (int i = 0; i < 12 * 120; ++i) {
                                w.step(flapping(w, out));
                                farthest = std::max(farthest, w.away());
                            }
                            if (farthest < 40 || w.inside > 0)
                                std::printf("  %s from %.1f at %.1f m, %.0f m/s, assist %d, wind "
                                            "%.0f: inside %.2f, away %.1f\n",
                                            names[how], 22.5 * bearing, up, speed, int(assist),
                                            wind, w.inside, farthest);
                            CHECK(farthest >= 40 && w.inside <= 0);
                            inside = std::max(inside, w.inside);
                        }
        std::printf("%s: %d of %d at the perch, %d standing elsewhere, deepest %.2f\n", names[how],
                    perched, tries, elsewhere, inside);
        CHECK(how != 0 || perched > tries / 10);
    }
}

// The hut of Herbeira and the beacon of Media Mar: the bird can stand on them, leaves them, and
// never gets into them. foot: height of the land or of the sea floor around.
void perches(const char *name, const Vec3 &perch, double foot) {
    struct Hill : Terrain {
        double foot;
        explicit Hill(double foot) : foot(foot) {}
        double height(double, double) const override { return foot; }
    } hill(foot);
    int perched = 0, tries = 0;
    for (int bearing = 0; bearing < 16; ++bearing)
        for (double up : {1.0, 3.0, 8.0})
            for (double speed : {10.0, 14.0, 28.0}) {
                Flight bird;
                Air air;
                Water water;
                double t = 0;
                const Vec3 from = along(22.5 * bearing);
                bird.reset(perch + from * 40 + Vec3{0, 0, up}, from * -speed);
                const auto step = [&](const FlightInput &in) {
                    const Built ground(hill, &built(), bird.state());
                    bird.step(in, ground, air, water, t);
                    t += Flight::dt;
                    const Vec3 &p = bird.state().pos;
                    CHECK(p.z >= ground.height(p.x, p.y));
                };
                for (int i = 0; i < 12 * 120; ++i) {
                    const Vec3 to = perch + Vec3{0, 0, 0.5} - bird.state().pos;
                    FlightInput in = steerToward(bird.state(), to * (1 / std::max(length(to), 0.1)),
                                                 bird.params);
                    in.brake = length(to) < 20; // sooner it lands on the grass before the hut
                    step(in);
                }
                ++tries;
                perched += bird.state().mode == BirdMode::Perched &&
                           length(bird.state().pos - perch - Vec3{0, 0, Flight::footHeight}) < 1e-9;
                double farthest = 0;
                for (int i = 0; i < 12 * 120; ++i) {
                    FlightInput in = steerToward(bird.state(), from, bird.params);
                    in.flap = 1;
                    step(in);
                    farthest = std::max(farthest, length(bird.state().pos - perch));
                }
                CHECK(farthest > 40);
            }
    std::printf("%s: %d of %d on its top\n", name, perched, tries);
    CHECK(perched > tries / 4);
}

} // namespace

int main() {
    if (without_models())
        return Skipped;
    perches("garita", GaritaPerch, Garita.z);
    perches("beacon", MediaMarPerch, -9);
    firstTakeOff();
    approaches();
    return check_result();
}
