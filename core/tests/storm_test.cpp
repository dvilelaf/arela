// The storm in the flight: it is felt, and the bird still goes where the player wants.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arela/boundary.h"
#include "arela/pose.h"
#include "arela/species.h"
#include "arela/windfield.h"
#include "check.h"
using namespace arela;

namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180;
constexpr Kind All[] = {Kind::Nor, Kind::Rai, Kind::Bris};

struct Water : Sea {
    double height(double, double, double) const override { return 0; }
};
struct Open : Terrain {
    double height(double, double) const override { return -30; }
};
// A cliff 100 m high towards the north west, flat on top, and as high a one down to a plain behind.
struct Cliff : Terrain {
    double height(double x, double y) const override {
        const double u = (x - y) / std::sqrt(2.0); // down the storm
        return u < 0 ? -30 : std::min({4 * u, 100.0, std::max(10.0, 100 - 4 * (u - 300))});
    }
};
const Open open;
const Cliff cliff;
const Water sea;

TerrainWind over(const Terrain &land, const Weather &w) {
    return TerrainWind(land, w, -1500, -1500, 1500, 1500);
}
Vec3 along(double u, double z) { return {u / std::sqrt(2.0), -u / std::sqrt(2.0), z}; }
double flat(const Vec3 &v) { return std::hypot(v.x, v.y); }
Vec3 towards(double azimuth) { return {std::sin(azimuth * Deg), std::cos(azimuth * Deg), 0}; }

struct Way {
    double mean = 0, least = 1e9, slowest = 1e9; // m/s made good, and the least airspeed
    double rocks = 0, off = 0, nose = 0;         // rad: bank (rms), course and path away from it
    double jolt = 0;                             // m/s2
};
// A minute at 60 m, aiming along an azimuth or, without hands, let go on it.
Way fly(Kind kind, const Wind &wind, double azimuth, bool hands = true) {
    Flight bird;
    bird.params = species(kind).flight;
    const Vec3 to = towards(azimuth);
    bird.reset({0, 0, 60}, to * bird.params.cruiseSpeed);
    Way w;
    const int start = 10 * 120, n = 70 * 120;
    for (int i = 0; i < n; ++i) {
        const Vec3 before = bird.state().vel;
        bird.step(hands ? steerToward(bird.state(), to, bird.params) : FlightInput{}, open, wind,
                  sea, i * Flight::dt);
        if (i < start)
            continue;
        const BirdState &s = bird.state();
        const Vec3 &f = s.pathForward;
        w.mean += dot(s.vel, to) / (n - start);
        w.least = std::min(w.least, dot(s.vel, to));
        w.slowest = std::min(w.slowest, s.airspeed);
        w.rocks += s.bank * s.bank / (n - start);
        w.off = std::max(w.off, std::fabs(std::atan2(f.x * to.y - f.y * to.x, dot(f, to))));
        w.nose = std::max(w.nose, std::fabs(std::asin(f.z)));
        w.jolt = std::max(w.jolt, length(s.vel - before) / Flight::dt);
    }
    w.rocks = std::sqrt(w.rocks);
    return w;
}

// 18 to 20 m/s where the birds fly: hard against it, shot along with it, rocked all the time. But
// all of them make way, and none leaves its course nor nods, which is what the camera follows.
void felt() {
    const TerrainWind wind = over(open, weather::storm()), before = over(open, weather::clearing());
    double mean = 0;
    for (int i = 0; i < 6000; ++i)
        mean += flat(wind.at({0, 0, 50}, 0.3 * i)) / 6000;
    CHECK(mean > 18 && mean < 20);
    double rocks[3] = {0, 0, 0};
    for (Kind kind : All) {
        const double cruise = species(kind).flight.cruiseSpeed;
        const Way against = fly(kind, wind, 315), with = fly(kind, wind, 135);
        std::printf("%-4s of %.0f m/s: %.1f against (%.1f at least), %.1f with it\n",
                    species(kind).name, cruise, against.mean, against.least, with.mean);
        CHECK(against.mean < 0.65 * cruise && against.least > 0.3 * cruise);
        CHECK(with.mean > 1.3 * cruise);
        for (double to : {315.0, 135.0, 45.0})
            for (bool hands : {true, false}) {
                const Way w = fly(kind, wind, to, hands), calm = fly(kind, before, to, hands);
                std::printf("  %3.0f %s: rocks %.1f degrees, off %.1f, nose %.1f, %.1f m/s2\n", to,
                            hands ? "aimed" : "let go", w.rocks / Deg, w.off / Deg, w.nose / Deg,
                            w.jolt);
                CHECK(w.rocks > 6 * Deg && w.rocks < 16 * Deg && calm.rocks < 1 * Deg);
                CHECK(w.off < (hands ? 3 : 15) * Deg);
                CHECK(w.nose < calm.nose + 1.5 * Deg);
                CHECK(w.slowest > 0.85 * cruise && w.jolt < 14);
                rocks[int(kind)] += w.rocks / 6;
            }
    }
    CHECK(rocks[int(Kind::Bris)] > 1.3 * rocks[int(Kind::Nor)]);
}

// The player turns as in any other wind.
void turns() {
    const TerrainWind wind = over(open, weather::storm()), before = over(open, weather::clearing());
    for (Kind kind : All)
        for (double from : {0.0, 90.0, 180.0, 270.0}) {
            double seconds[2] = {0, 0};
            for (int n = 0; n < 2; ++n) {
                Flight bird;
                bird.params = species(kind).flight;
                bird.reset({0, 0, 60}, towards(from) * bird.params.cruiseSpeed);
                const Vec3 to = towards(from + 90);
                while (dot(bird.state().pathForward, to) < std::cos(5 * Deg) && seconds[n] < 20) {
                    bird.step(steerToward(bird.state(), to, bird.params), open, n ? wind : before,
                              sea, 40 + seconds[n]);
                    seconds[n] += Flight::dt;
                }
            }
            if (seconds[1] > 1.3 * seconds[0])
                std::printf("%s from %.0f: turns in %.2f s, not %.2f\n", species(kind).name, from,
                            seconds[1], seconds[0]);
            CHECK(seconds[1] < 1.3 * seconds[0]);
        }
}

// Torn at the edge of the cliff and calm behind it; the other weathers know nothing of this.
void cliffs() {
    const TerrainWind wind = over(cliff, weather::storm());
    struct Place {
        double mean = 0, rough = 0;
    };
    const auto at = [&](double u, double z) {
        Place p;
        double rise = 0;
        for (int i = 0; i < 4000; ++i) {
            const Vec3 v = wind.at(along(u, z), 0.3 * i);
            p.mean += flat(v) / 4000;
            rise += v.z / 4000;
        }
        for (int i = 0; i < 4000; ++i)
            p.rough += std::pow(wind.at(along(u, z), 0.3 * i).z - rise, 2) / 4000;
        p.rough = std::sqrt(p.rough);
        return p;
    };
    const Place away = at(-400, 60), face = at(0, 60), lee = at(400, 40), edge = at(400, 100);
    std::printf("m/s and roughness: open %.1f %.2f, face %.1f %.2f, lee %.1f %.2f, over it %.1f "
                "%.2f\n",
                away.mean, away.rough, face.mean, face.rough, lee.mean, lee.rough, edge.mean,
                edge.rough);
    CHECK(face.rough > 1.8 * away.rough && edge.rough > 1.3 * away.rough);
    CHECK(lee.mean < 0.4 * away.mean && lee.rough < 0.5 * away.rough);
    // No walls in the air: a metre more never changes it much.
    double jump = 0;
    for (double z : {20.0, 60.0, 105.0, 130.0})
        for (double u = -600; u < 1200; u += 1)
            if (z > cliff.height(along(u, 0).x, along(u, 0).y) + 1)
                jump =
                    std::max(jump, length(wind.at(along(u + 1, z), 5) - wind.at(along(u, z), 5)));
    CHECK(jump < 1.5);
    for (const Weather &w :
         {weather::clearing(), weather::calm(), weather::nordes(), weather::fog()}) {
        const TerrainWind other = over(cliff, w);
        CHECK(other.gale() == 0);
        Flight bird;
        bird.reset(along(-300, 130), towards(135) * 30);
        for (int i = 0; i < 20 * 120; ++i)
            bird.step({}, cliff, other, sea, i * Flight::dt);
        CHECK(length(bird.state().carried) == 0 && bird.state().tossed == 0);
    }
}

// On top of the cliff, from any side: aiming at a place and braking. If it goes by, round again.
void lands() {
    const TerrainWind wind = over(cliff, weather::storm());
    const Vec3 place = along(150, 100);
    for (Kind kind : All)
        for (double from = 0; from < 360; from += 45) {
            Flight bird;
            bird.params = species(kind).flight;
            const Vec3 way = towards(from);
            bird.reset(place - way * 110 + Vec3{0, 0, 14}, way * bird.params.cruiseSpeed);
            double t = 0;
            bool crash = false;
            for (; t < 15 && bird.state().mode != BirdMode::Perched; t += Flight::dt) {
                const Vec3 to = place + Vec3{0, 0, 1.5} - bird.state().pos;
                FlightInput in =
                    steerToward(bird.state(), dot(to, way) > 5 ? to : way, bird.params);
                in.brake = true;
                bird.step(in, cliff, wind, sea, 30 + t);
                crash |= bird.state().crash;
            }
            if (bird.state().mode != BirdMode::Perched || crash)
                std::printf("%s from %.0f: %.1f s, %.1f m/s, %.1f m over it\n", species(kind).name,
                            from, t, length(bird.state().vel), bird.state().pos.z - 100);
            CHECK(bird.state().mode == BirdMode::Perched && !crash);
        }
}

// One weather into the other in 5 s, as in the game: nothing jumps, in flight or in the air.
struct Changing : Wind {
    const Wind &from, &to;
    double share = 0;
    Changing(const Wind &a, const Wind &b) : from(a), to(b) {}
    Vec3 at(const Vec3 &p, double t) const override {
        return from.at(p, t) * (1 - share) + to.at(p, t) * share;
    }
    double gale() const override { return from.gale() * (1 - share) + to.gale() * share; }
};
void changes() {
    const TerrainWind storm = over(open, weather::storm()), fair = over(open, weather::clearing());
    for (Kind kind : All)
        for (double to : {315.0, 135.0, 45.0})
            for (bool worse : {true, false}) {
                Changing air(worse ? fair : storm, worse ? storm : fair);
                Flight bird;
                bird.params = species(kind).flight;
                bird.reset({0, 0, 60}, towards(to) * bird.params.cruiseSpeed);
                double jolt = 0, slowest = 1e9;
                for (int i = 0; i < 30 * 120; ++i) {
                    const double t = i * Flight::dt;
                    air.share = std::clamp((t - 10) / 5, 0.0, 1.0);
                    const Vec3 before = bird.state().vel;
                    bird.step(steerToward(bird.state(), towards(to), bird.params), open, air, sea,
                              t);
                    if (t > 5) {
                        jolt = std::max(jolt, length(bird.state().vel - before) / Flight::dt);
                        slowest = std::min(slowest, bird.state().airspeed);
                    }
                }
                CHECK(jolt < 14 && slowest > 0.85 * bird.params.cruiseSpeed);
            }
}

// The end of the world turns back every bird, also with the storm behind it, and only there does
// the wind turn it round.
void comesBack() {
    const TerrainWind wind = over(open, weather::storm());
    const BoundaryWind air(wind);
    for (Kind kind : All)
        for (int way = 0; way < 360; way += 45) {
            Flight bird;
            bird.params = species(kind).flight;
            const Vec3 out = towards(way);
            double lo = 0, hi = 60000;
            const Vec3 middle{-6000, -5000, 150};
            while (hi - lo > 1)
                (BoundaryWind::coastDistance(middle + out * ((lo + hi) / 2)) < 4800 ? lo : hi) =
                    (lo + hi) / 2;
            bird.reset(middle + out * lo, out * bird.params.cruiseSpeed);
            double farthest = 0, end = 0;
            for (int i = 0; i < 120 * 120; ++i) {
                bird.step(air.turnBack({}, bird.state(), bird.params), open, air, sea,
                          i * Flight::dt);
                end = BoundaryWind::coastDistance(bird.state().pos);
                farthest = std::max(farthest, end);
            }
            if (!(farthest < 6600 && end < BoundaryWind::playable + 300))
                std::printf("%s to %d: farthest %.0f, end %.0f\n", species(kind).name, way,
                            farthest, end);
            CHECK(farthest < 6600 && end < BoundaryWind::playable + 300);
        }
}

// Held against it over the edge of a cliff, Bris stays there, as in a lighter wind.
void hangs() {
    const TerrainWind wind = over(cliff, weather::storm());
    Flight bird;
    bird.params = species(Kind::Bris).flight;
    bird.reset(along(20, 125), towards(315) * 17);
    FlightInput in;
    in.brake = true;
    Vec3 at{0, 0, 0};
    double strays = 0;
    for (int i = 0; i < 26 * 120; ++i) {
        bird.step(in, cliff, wind, sea, i * Flight::dt);
        if (i == 6 * 120)
            at = bird.state().pos;
        if (i > 6 * 120)
            strays = std::max(strays, length(bird.state().pos - at));
    }
    std::printf("Bris hangs: strays %.1f m, hang %.2f\n", strays, bird.state().hang);
    CHECK(bird.state().hang > 0.9 && strays < 25);
}

// How high a wing tip is over its shoulder, cm.
double tip(const GannetPose &p, bool right) {
    const auto &rest = gannetBones();
    Vec3 at{0, 0, 0};
    for (int b = bone::of(bone::Primary + 9, right); b != bone::of(0, right); b = rest[b].parent)
        at = at + rotate(p.turn[rest[b].parent], rest[b].head - rest[rest[b].parent].head);
    return at.z;
}

// The wings answer each gust, one up and the other down, much more than in a light wind.
void corrects() {
    const TerrainWind storm = over(open, weather::storm()), fair = over(open, weather::clearing());
    double works[3][2];
    for (Kind kind : All)
        for (int n = 0; n < 2; ++n) {
            const Wind &wind = n ? storm : fair;
            Flight bird;
            bird.params = species(kind).flight;
            const Vec3 to = towards(315);
            bird.reset({0, 0, 60}, to * bird.params.cruiseSpeed);
            GannetPose pose(species(kind).plumage);
            double sum = 0;
            for (int i = 0; i < 40 * 120; ++i) {
                const FlightInput in = steerToward(bird.state(), to, bird.params);
                bird.step(in, open, wind, sea, i * Flight::dt);
                if (i % 2)
                    continue;
                pose.step(bird.state(), in, wind, i * Flight::dt, 2 * Flight::dt);
                sum += std::pow(tip(pose, false) - tip(pose, true), 2) / (20 * 120);
            }
            works[int(kind)][n] = std::sqrt(sum);
        }
    for (Kind kind : All)
        std::printf("%-4s wing tips apart: %.1f cm, %.1f in the storm\n", species(kind).name,
                    works[int(kind)][0], works[int(kind)][1]);
    for (Kind kind : All)
        CHECK(works[int(kind)][1] > 1.5 * works[int(kind)][0]);
}

// It beats in fits of uneven length, more against the storm than with it, and none is as another.
void fights() {
    const TerrainWind storm = over(open, weather::storm()), fair = over(open, weather::clearing());
    const auto beats = [](Kind kind, const Wind &wind, double way, double &shortest,
                          double &longest) {
        Flight bird;
        bird.params = species(kind).flight;
        const Vec3 to = towards(way);
        bird.reset({0, 0, 60}, to * bird.params.cruiseSpeed);
        double share = 0, since = 0;
        shortest = 1e9, longest = 0;
        bool was = false;
        for (int i = 0; i < 60 * 120; ++i) {
            bird.step(steerToward(bird.state(), to, bird.params), open, wind, sea, i * Flight::dt);
            const bool now = bird.state().stroke > 0.2;
            share += now / (60 * 120.0);
            since += Flight::dt;
            if (now != was) {
                if (!now)
                    shortest = std::min(shortest, since), longest = std::max(longest, since);
                since = 0;
            }
            was = now;
        }
        return share;
    };
    for (Kind kind : All) {
        double shortest, longest, a, b;
        const double calm = beats(kind, fair, 315, a, b), with = beats(kind, storm, 135, a, b),
                     against = beats(kind, storm, 315, shortest, longest);
        std::printf("%-4s beats %.0f %% of the time, %.0f with the storm, %.0f against it: fits of "
                    "%.1f to %.1f s\n",
                    species(kind).name, 100 * calm, 100 * with, 100 * against, shortest, longest);
        CHECK(against > 0.4 && against < 0.8 && against > 1.3 * with && against > 1.3 * calm);
        CHECK(longest > 1.6 * shortest);
    }
}
} // namespace

int main() {
    felt();
    turns();
    cliffs();
    lands();
    changes();
    comesBack();
    hangs();
    corrects();
    fights();
    return check_result();
}
