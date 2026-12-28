#include "arela/mirror.h"
#include "check.h"

#include <cmath>
#include <initializer_list>

using namespace arela;

namespace {

constexpr double kDegree = 3.14159265358979 / 180;

// Angle under the horizon at which the camera sees the reflection.
double seen(const Vec3 &camera, const Vec3 &bird, const Mirror &m) {
    const double flat = std::hypot(bird.x + m.shift.x - camera.x, bird.y + m.shift.y - camera.y);
    return std::atan2(camera.z + bird.z + m.shift.z, flat) / kDegree;
}

} // namespace

int main() {
    const double lowest = 40 * kDegree;
    // Close to the water it is the true one.
    const Mirror low = mirror({0, -4, 1.2}, {0, 0, 0.3}, 0, lowest);
    CHECK(std::hypot(low.shift.x, low.shift.y) < 0.1 && std::fabs(low.shift.z) < 0.05);
    CHECK(low.strength > 0.9 && low.stretch < 1.2);
    // Higher up it stays in the picture, under the bird, and fades.
    double before = 1;
    for (double up : {2.0, 5.0, 15.0}) {
        const Vec3 camera{0, -4, up + 1.4}, bird{0, 0, up};
        const Mirror m = mirror(camera, bird, 0, lowest);
        CHECK(seen(camera, bird, m) < 40.1 && seen(camera, bird, m) > 33);
        CHECK(bird.z + m.shift.z > 0.2 && std::fabs(m.shift.x) < 1e-9);
        CHECK(m.strength > 0.1 && m.strength < before);
        before = m.strength;
    }
    CHECK(mirror({0, -4, 31.4}, {0, 0, 30}, 0, lowest).strength == 0);
    // It does not jump as the bird climbs.
    Vec3 last{};
    for (double up = 0.05; up < 25; up += 0.05) {
        const Vec3 camera{0, -4, up + 1.4}, bird{0, 0, up};
        const Mirror m = mirror(camera, bird, 0, lowest);
        const Vec3 at{0, bird.y + m.shift.y, bird.z + m.shift.z};
        if (up > 0.06)
            CHECK(std::hypot(at.y - last.y, at.z - last.z) < 0.2);
        last = at;
    }
    // The picture ends above the bird, or the camera is under the water: none.
    CHECK(mirror({0, -4, 6.4}, {0, 0, 5}, 0, 0.35).strength < 0.05);
    CHECK(mirror({0, -4, -1}, {0, 0, 1}, 0, lowest).strength == 0);
    return check_result();
}
