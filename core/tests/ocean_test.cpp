#include "arela/ocean.h"
#include "check.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

using namespace arela;

static double measured_hs(const Ocean &sea) {
    double sum = 0, squares = 0;
    const int n = 20000;
    for (int i = 0; i < n; ++i) {
        const double z = sea.height((i * 137) % 2003, (i * 89) % 1999, i * 0.73);
        sum += z;
        squares += z * z;
    }
    return 4 * std::sqrt(squares / n - (sum / n) * (sum / n));
}

// The vertex shader of the sea (WAVES in Scripts/sea.py) in the same single precision: the phases
// are reduced in double around an anchor near the camera, the rest is float.
static Vec3 gpu_displacement(const Ocean &sea, double ax, double ay, float x, float y, double t) {
    const double turn = 2 * std::acos(-1.0);
    float dx = 0, dy = 0, dz = 0;
    for (const Wave &w : sea.waves()) {
        const float kx = float(w.k * w.dir_x), ky = float(w.k * w.dir_y), a = float(w.amplitude);
        const float phase = float(
            std::remainder(w.phase - w.omega * t + w.k * (w.dir_x * ax + w.dir_y * ay), turn));
        const float theta = kx * x + ky * y + phase, side = float(w.steepness) * a / float(w.k);
        dx += kx * side * std::cos(theta);
        dy += ky * side * std::cos(theta);
        dz += a * std::sin(theta);
    }
    return {dx, dy, dz};
}

int main() {
    // What is drawn is what the bird touches: at Vilarrube, after six hours of play.
    for (const Weather &w : {weather::calm(), weather::clearing(), weather::storm()}) {
        const Ocean sea(w);
        const double ax = -12352, ay = -12416, t = 21600.123;
        double worst = 0;
        for (int i = 0; i < 5000; ++i) {
            const float x = float((i * 37) % 911) * 0.25f, y = float((i * 53) % 877) * 0.25f;
            const Vec3 d = gpu_displacement(sea, ax, ay, x, y, t);
            worst = std::max(worst, std::fabs(sea.height(ax + x + d.x, ay + y + d.y, t) - d.z));
        }
        std::printf("GPU formula against height: %.1f mm\n", worst * 1000);
        CHECK(worst < 0.05);
    }

    // Blending two seas: the ends are the seas themselves, the middle has a height in between.
    {
        const Ocean a(weather::calm()), b(weather::storm());
        CHECK(std::fabs(Ocean(a, b, 0).height(5, 6, 7e4) - a.height(5, 6, 7e4)) < 1e-6);
        CHECK(std::fabs(Ocean(a, b, 1).height(5, 6, 7e4) - b.height(5, 6, 7e4)) < 1e-6);
        const double hs = measured_hs(Ocean(a, b, 0.5));
        CHECK(hs > measured_hs(a) && hs < measured_hs(b));
        const double step =
            Ocean(a, b, 0.5).height(5, 6, 7e4) - Ocean(a, b, 0.501).height(5, 6, 7e4);
        CHECK(std::fabs(step) < 0.03);
    }

    for (const Weather &w : {weather::clearing(), weather::storm(), weather::calm(),
                             weather::nordes(), weather::fog()}) {
        const Ocean sea(w);
        const double asked = std::hypot(w.swell_hs_m, w.windsea_hs_m);
        const double got = measured_hs(sea);
        std::printf("Hs asked %.2f measured %.2f\n", asked, got);
        CHECK(std::fabs(got - asked) < 0.1 * asked);
        CHECK(!sea.waves().empty() && sea.waves().size() <= 48);
        for (const Wave &v : sea.waves()) {
            CHECK(std::fabs(v.omega * v.omega - 9.81 * v.k) < 1e-9);
            CHECK(std::fabs(std::hypot(v.dir_x, v.dir_y) - 1) < 1e-9);
            CHECK(v.steepness >= 0 && v.steepness <= 1);
        }

        double worst = 0;
        for (int i = 0; i < 5000; ++i) {
            const double x = (i * 37) % 911 - 400.0, y = (i * 53) % 877 - 400.0, t = i * 0.37;
            const Vec3 d = sea.displacement(x, y, t);
            worst = std::max(worst, std::fabs(sea.height(x + d.x, y + d.y, t) - d.z));
        }
        CHECK(worst < 0.1);
    }
    CHECK(std::fabs(std::hypot(weather::storm().swell_hs_m, weather::storm().windsea_hs_m) - 6) <
          0.01);
    CHECK(std::fabs(std::hypot(weather::clearing().swell_hs_m, weather::clearing().windsea_hs_m) -
                    3.5) < 0.01);

    // The sea travels where it is told: NW swell moves towards the SE.
    Weather swell = weather::clearing();
    swell.windsea_hs_m = 0;
    double east = 0, north = 0;
    for (const Wave &v : Ocean(swell).waves())
        east += v.dir_x, north += v.dir_y;
    CHECK(east > 0 && north < 0 && std::fabs(east + north) < 0.3 * east);

    // The GPU can rebuild the sum from waves() alone.
    const Weather w = weather::storm();
    const Ocean sea(w, 7), same(w, 7), other(w, 8);
    Vec3 sum{};
    for (const Wave &v : sea.waves()) {
        const double theta = v.k * (v.dir_x * 12 + v.dir_y * -34) - v.omega * 56 + v.phase;
        sum.x += v.dir_x * v.steepness * v.amplitude * std::cos(theta);
        sum.y += v.dir_y * v.steepness * v.amplitude * std::cos(theta);
        sum.z += v.amplitude * std::sin(theta);
    }
    const Vec3 d = sea.displacement(12, -34, 56);
    CHECK(std::fabs(d.x - sum.x) + std::fabs(d.y - sum.y) + std::fabs(d.z - sum.z) < 1e-9);
    CHECK(sea.height(12, -34, 56) == same.height(12, -34, 56));
    CHECK(sea.height(12, -34, 56) != other.height(12, -34, 56));

    const auto start = std::chrono::steady_clock::now();
    double total = 0;
    const int samples = 20000;
    for (int i = 0; i < samples; ++i)
        total += sea.height(i % 700, i % 613, i * 0.01);
    const double us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start)
            .count() /
        samples;
    std::printf("sea height %.2f us (%g)\n", us, total);
    CHECK(us < 50); // target 10 us, wide margin for unoptimised CI builds
    return check_result();
}
