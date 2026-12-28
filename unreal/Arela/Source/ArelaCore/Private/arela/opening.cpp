#include "arela/opening.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180;
constexpr double Far = 230, Bearing = 318; // m and degrees from the bird to where it begins
constexpr double Low = -11;                // m, over the bird: 14 over the sea
constexpr double Narrow = 46;              // degrees: the light is not lost in the bay

double smooth(double v) {
    v = std::clamp(v, 0.0, 1.0);
    return v * v * v * (10 + v * (6 * v - 15));
}

double mix(double a, double b, double share) { return a + (b - a) * share; }

} // namespace

void Opening::step(double seconds) {
    if (hurries < 0) {
        way = std::min(1.0, way + seconds / Lasts);
        return;
    }
    since += seconds;
    // From the pace that it had.
    const double t = std::min(1.0, since / hurries), left = 1 - from, pace = hurries / Lasts;
    way = t >= 1 ? 1 : from + pace * t + (left - pace) * t * t * (2 - t);
}

void Opening::skip() {
    if (hurries >= 0 || over())
        return;
    from = way;
    hurries = std::min(Hurry * (0.5 + 0.5 * (1 - way)), (1 - way) * Lasts); // sooner from near
}

Opening::Shot Opening::shot(const Shot &end, const Vec3 &bird) const {
    if (over())
        return end;
    const double u = way, left = 1 - u;
    const Vec3 arm = end.sight.at - bird;
    // An even pace over the water, and all the time in the world to arrive.
    const double flat = mix(std::hypot(arm.x, arm.y), Far, left * left * left * (1 + 1.5 * u));
    const double to = std::atan2(arm.x, arm.y);
    const double turn = std::remainder(Bearing * Deg - to, 2 * Pi);
    const double at = to + turn * (1 - smooth((u - 0.15) / 0.85));
    const double up = mix(Low, arm.z, smooth(u / 0.75));

    Shot now;
    now.sight.at = bird + Vec3{flat * std::sin(at), flat * std::cos(at), up};
    // It looks at the bird, and at the end past it, as the game does.
    const double aside = std::remainder(end.sight.yaw * Deg - to - Pi, 2 * Pi);
    const double tilt = end.sight.pitch * Deg + std::atan2(arm.z, std::hypot(arm.x, arm.y));
    const double share = smooth((u - 0.45) / 0.55);
    now.sight.yaw =
        end.sight.yaw + std::remainder(at + Pi + aside * share - end.sight.yaw * Deg, 2 * Pi) / Deg;
    now.sight.pitch = (tilt * share - std::atan2(up, flat)) / Deg;
    now.fov = mix(Narrow, end.fov, smooth((u - 0.2) / 0.8));
    return now;
}

} // namespace arela
