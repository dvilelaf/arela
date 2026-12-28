#include "arela/flight.h"
#include "arela/solids.h"

#include <algorithm>
#include <cmath>

// The bird and what people have built. It sees a wall coming and turns along it or climbs over its
// roof; what is left of the blow becomes a slide. It never stops dead, and it is never punished.
namespace arela {

namespace {

constexpr double Ball = 0.4;   // m, of the body with half its wings
constexpr double Look = 1.3;   // s, how far ahead a wall is seen
constexpr double Calm = 2.0;   // radians/s: it turns as late as this allows
constexpr double Hardest = 14; // radians/s
constexpr double Deg = 3.14159265358979323846 / 180;
constexpr double Quarter = 1.5707963267948966, Widest = 1.8; // radians

Vec3 unit(const Vec3 &a, const Vec3 &fallback) {
    const double n = length(a);
    return n > 1e-6 ? a * (1 / n) : fallback;
}

Vec3 turned(const Vec3 &v, const Vec3 &axis, double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c));
}

} // namespace

void Flight::course(const Vec3 &wanted, double most) {
    const double speed = length(b.vel);
    if (speed < 1e-3)
        return;
    const Vec3 now = b.vel * (1 / speed);
    Vec3 axis = cross(now, wanted);
    if (length(axis) < 1e-6) {
        if (dot(now, wanted) > 0)
            return;
        axis = std::fabs(now.z) < 0.9 ? Vec3{now.y, -now.x, 0} : Vec3{1, 0, 0}; // right about: up
    }
    axis = normalized(axis);
    const double angle = std::min(most, std::acos(std::max(-1.0, std::min(1.0, dot(now, wanted)))));
    for (Vec3 *v : {&b.vel, &b.pathForward, &b.pathUp})
        *v = turned(*v, axis, angle);
}

void Flight::meet(const Solids &solids, const Vec3 &before) {
    const double speed = length(b.vel);
    std::vector<Vec3> walls;
    // Off its feet it is nearer than that to the roof: the ball grows as it gets away.
    const double ball =
        std::max(0.15, std::min(Ball, solids.nearest(before, Ball).distance + 0.01));
    b.pos = solids.slide(before, b.pos, ball, walls);
    if (!walls.empty()) {
        Vec3 v = b.vel;
        for (int k = 0; k < 3; ++k)
            for (const Vec3 &n : walls)
                v = v - n * std::min(0.0, dot(v, n));
        for (const Vec3 &n : walls) // shut in on both sides: up
            if (dot(v, n) < -0.01 * speed)
                v = {0, 0, 0};
        const double kept = length(v);
        if (kept < 0.5 * speed) // straight into it: up along the wall
            v = v + Vec3{0, 0, 1} * (0.5 * speed - kept);
        if (speed > 0.1 && length(v) > 1e-3) {
            course(unit(v, b.pathForward), 10);
            b.vel = unit(v, b.pathForward) *
                    std::max({length(v), std::min(0.95 * speed, 20.0), 0.82 * speed});
        }
    }

    if (speed < 5 || b.mode == BirdMode::Underwater || b.mode == BirdMode::Floating)
        return;
    const Vec3 way = unit(b.vel, b.pathForward);
    const double reach = speed * Look;
    // Thinner than the ball that slides, or it sees the wall beside it.
    const double free = solids.sweep(b.pos, way, reach, std::max(ball - 0.05, 0.1));
    if (free >= reach)
        return;
    // The least turn that leaves the way free: to a side, over the roof or between both.
    const Vec3 right = unit({way.y, -way.x, 0}, {1, 0, 0}), up = cross(right, way);
    const double left = free / speed, clear = std::min(reach, std::max(speed * 0.9, 6.0));
    if (Widest / std::max(left, 1e-3) < Calm)
        return;
    double most = free, angle = 0;
    Vec3 to = way;
    for (double turn = 0.12; turn < Widest && most < clear; turn *= 1.45) {
        const double least = most + 0.5;
        double best = 0;
        for (int k = 0; k < 5; ++k) {
            const double lean = k * Quarter / 2; // from right, over the bird, to left
            const Vec3 side = right * std::cos(lean) + up * std::sin(lean);
            const Vec3 ray = way * std::cos(turn) + side * std::sin(turn);
            const double far = solids.sweep(b.pos, ray, clear, std::max(ball - 0.05, 0.1));
            const double score = far + 2 * dot(side, b.pathUp); // where it leans already
            if (far > least && score > best) {
                best = score;
                most = std::max(most, far);
                angle = turn;
                to = ray;
            }
        }
    }
    if (const double rate = angle / std::max(left, 0.03); rate > Calm)
        // Against the pull of a stoop, which goes on.
        course(to, std::min(1.7 * rate + b.fold * params.diveTipDeg * Deg, Hardest) * dt);
}

} // namespace arela
