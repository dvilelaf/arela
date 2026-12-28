#include "arela/orbit.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180;
constexpr double Reach = 10;      // m from the post to the bird: farther there is nothing to do
constexpr double Margin = 0.25;   // m from the lens to the wall
constexpr double Nearest = 1.4;   // m from the lens to the bird
constexpr double Wide = 32 * Deg; // over which it rises, before the line that grazes the wall
constexpr double Off = 15 * Deg;  // the bird is never higher or lower in the picture

double smooth(double v) {
    v = std::clamp(v, 0.0, 1.0);
    return v * v * v * (10 + v * (6 * v - 15));
}

} // namespace

Sight clearOf(const Post &post, const Sight &wanted, const Vec3 &bird, double share) {
    const double px = post.x - bird.x, py = post.y - bird.y, away = std::hypot(px, py);
    const double keep = post.radius + Margin;
    if (share <= 0 || away > Reach || away <= keep)
        return wanted;
    share *= 1 - smooth((away - Reach / 3) / (Reach * 2 / 3)); // it ends little by little
    const Vec3 arm = wanted.at - bird;
    const double flat = std::hypot(arm.x, arm.y), to = std::atan2(arm.x, arm.y);
    const double angle = std::fabs(std::remainder(to - std::atan2(px, py), 2 * Pi));
    const double s = smooth((std::asin(keep / away) + Wide - angle) / Wide);
    // Never under the bird: there is the floor of the gallery. Then, where the line to the camera
    // meets the wall, as near as there is room for in front of it, and over the bird.
    const double low = arm.z + share * (std::max(arm.z, 0.0) - arm.z);
    const double room = std::min(flat, away - keep);
    const double top = std::max(low, std::sqrt(std::max(0.0, Nearest * Nearest - room * room)));
    const double from = std::hypot(flat, low), rise = std::atan2(low, flat);
    const double length = from + share * s * (std::hypot(room, top) - from);
    const double lift = rise + share * s * (std::atan2(top, room) - rise);
    const double r = length * std::cos(lift), z = length * std::sin(lift);

    Sight out = wanted;
    out.at = bird + Vec3{r * std::sin(to), r * std::cos(to), z};
    const double off = wanted.pitch * Deg + std::atan2(arm.z, flat);
    out.pitch = (off + share * s * (std::clamp(off, -Off, Off) - off) - std::atan2(z, r)) / Deg;
    return out;
}

double tremble(double airspeed, double fold) { return 0.1 * fold * smooth((airspeed - 42) / 20); }

} // namespace arela
