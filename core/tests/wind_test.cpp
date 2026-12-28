#include "arela/weather.h"
#include "arela/windfield.h"
#include "check.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

using namespace arela;

// A straight 45 degree face looking NW: the ground rises from the sea towards the SE, up to 200 m.
struct Face : Terrain {
    double height(double x, double y) const override {
        return std::clamp((x - y) / std::sqrt(2.0), -30.0, 200.0);
    }
};

static Weather steady(double from, double mps) {
    Weather w = weather::clearing();
    w.wind_from_deg = from;
    w.wind_mps = mps;
    w.gust_mps = 0;
    return w;
}

static TerrainWind build(const Weather &w) { return TerrainWind(Face(), w, -800, -800, 800, 800); }

// Point over the face at distance u up-slope from the shore line, at height z.
static Vec3 point(double u, double z) { return {u / std::sqrt(2.0), -u / std::sqrt(2.0), z}; }

int main() {
    const Vec3 mid = point(100, 115); // 15 m over the middle of the face
    const double nw = build(steady(315, 7)).at(mid, 0).z;
    CHECK(nw > 0.3 * 7 && nw < 0.8 * 7);
    CHECK(std::fabs(build(steady(45, 7)).at(mid, 0).z) < 0.2); // along the face
    CHECK(std::fabs(build(steady(225, 7)).at(mid, 0).z) < 0.2);
    const double se = build(steady(135, 7)).at(mid, 0).z; // lee
    CHECK(se < -1 && se >= -3);

    const TerrainWind wind = build(steady(315, 7));
    CHECK(wind.at(point(-40, 60), 0).z > 1);                 // lift reaches out over the sea
    CHECK(wind.at(point(100, 600), 0).z < 0.25 * nw);        // and fades with height
    CHECK(std::fabs(wind.at(point(-500, 20), 0).z) < 0.01);  // none offshore
    CHECK(std::fabs(wind.at({5000, 5000, 20}, 0).z) < 0.01); // none outside the grid

    const Vec3 open = point(-500, 10);
    const Vec3 v = wind.at(open, 0);
    CHECK(std::fabs(v.x - 7 / std::sqrt(2.0)) < 0.01 && std::fabs(v.y + 7 / std::sqrt(2.0)) < 0.01);
    auto speed = [&](double z) {
        Vec3 a = wind.at(point(-500, z), 0);
        return std::hypot(a.x, a.y);
    };
    CHECK(speed(1) < speed(10) && speed(10) < speed(100));

    // Caps in an absurd gale.
    for (double from : {315.0, 135.0}) {
        Weather w = steady(from, 40);
        w.gust_mps = 10;
        const TerrainWind gale = build(w);
        double top = 0, bottom = 0;
        for (double u = -100; u <= 300; u += 10)
            for (double t = 0; t < 60; t += 3) {
                const double z = gale.at(point(u, std::max(u, 0.0) + 10), t).z;
                top = std::max(top, z);
                bottom = std::min(bottom, z);
            }
        CHECK(top <= 6 && bottom >= -3);
        CHECK(from == 315 ? top > 5.9 : bottom < -2.9);
    }

    // Gusts: mean about zero, bounded, smooth, repeatable.
    Weather gusty = steady(315, 9);
    gusty.gust_mps = 3;
    const TerrainWind a = build(gusty), b = build(gusty), calm_air = build(steady(315, 9));
    const double base = std::hypot(calm_air.at(open, 0).x, calm_air.at(open, 0).y);
    double sum = 0, biggest = 0, jump = 0, last = 0;
    const int n = 60000;
    for (int i = 0; i < n; ++i) {
        const Vec3 g = a.at(open, i * 0.1);
        const double extra = (g.x - g.y) / std::sqrt(2.0) - base;
        sum += extra;
        biggest = std::max(biggest, std::fabs(extra));
        if (i)
            jump = std::max(jump, std::fabs(extra - last));
        last = extra;
    }
    CHECK(std::fabs(sum / n) < 0.1);
    CHECK(biggest > 1.5 && biggest < 3.01);
    CHECK(jump < 0.3);
    CHECK(a.at(mid, 12.3).x == b.at(mid, 12.3).x && a.at(mid, 12.3).z == b.at(mid, 12.3).z);

    const auto start = std::chrono::steady_clock::now();
    double sink = 0;
    const int samples = 200000;
    for (int i = 0; i < samples; ++i)
        sink += a.at({(i % 700) - 350.0, (i % 613) - 300.0, 50.0}, i * 0.01).z;
    const double us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start)
            .count() /
        samples;
    std::printf("wind sample %.3f us (%g)\n", us, sink);
    CHECK(us < 5); // target 1 us, wide margin for unoptimised CI builds

    const Weather half = lerp(steady(350, 4), steady(30, 8), 0.5);
    CHECK(std::fabs(half.wind_from_deg - 10) < 1e-9 && half.wind_mps == 6);
    return check_result();
}
