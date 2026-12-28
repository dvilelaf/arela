#include "arela/mirror.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

double smooth(double lo, double hi, double v) {
    const double k = std::min(std::max((v - lo) / (hi - lo), 0.0), 1.0);
    return k * k * (3 - 2 * k);
}

} // namespace

Mirror mirror(const Vec3 &camera, const Vec3 &bird, double sea, double lowest) {
    constexpr double kSoft = 0.05; // rad, so that it does not stop at once
    Mirror out;
    const double x = bird.x - camera.x, y = bird.y - camera.y;
    const double flat = std::max(std::hypot(x, y), 0.05);
    const double eye = camera.z - sea, up = std::max(bird.z - sea, 0.0);
    if (eye < 0.05 || lowest < 0.1)
        return out;
    const double real = std::atan2(eye + up, flat), direct = std::atan2(eye - up, flat);
    const double angle = real - kSoft * std::log1p(std::exp((real - lowest) / kSoft));
    const double way = std::hypot(flat, eye + up);
    // The height of the one whose reflection is there, and how far it has to be from the camera.
    const double low = std::max(way * std::sin(angle) - eye, std::min(up, 0.35));
    const double far = (eye + low) / std::tan(std::max(angle, 0.05));
    out.shift = {x / flat * far - x, y / flat * far - y, low - up};
    out.stretch = std::min(std::max(up, 0.01) / std::max(low, 0.01), 3.0);
    out.strength = smooth(28, 18, up) / (1 + up * up / 81);
    // With no room under the bird there is none.
    out.strength *=
        smooth(0.3, 0.9, (angle - direct) / std::max(std::min(real - direct, 0.17), 1e-3));
    return out;
}

} // namespace arela
