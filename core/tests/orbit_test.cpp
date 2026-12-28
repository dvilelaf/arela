#include "arela/flight.h"
#include "arela/orbit.h"
#include "check.h"

#include <algorithm>
#include <cmath>
#include <functional>

using namespace arela;

namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180, Frame = 1.0 / 60;
const Post Lantern{-11999.8, -11482.6, 1.0};
const Vec3 Bird{-12000.605, -11481.206, 25.83};

Vec3 compass(double yaw, double pitch) {
    return {std::sin(yaw * Deg) * std::cos(pitch * Deg),
            std::cos(yaw * Deg) * std::cos(pitch * Deg), std::sin(pitch * Deg)};
}

// The camera of the start: to the left of the bird, a little over it.
Sight asked(double look, double lift, double distance) {
    const double yaw = 20 + look, pitch = -11 + lift;
    const Vec3 back = compass(yaw + 34, pitch) * -distance;
    const double high = 0.45 * std::pow(std::cos(pitch * Deg), 2);
    return {Bird + back + Vec3{0, 0, high}, yaw + 10, pitch};
}

double fromAxis(const Vec3 &p) { return std::hypot(p.x - Lantern.x, p.y - Lantern.y); }

struct Seen {
    double nearest = 1e9, move = 0, turn = 0, aside = 0, below = 0, close = 1e9;
};

// Looks around for a while; the first second it looks ahead.
Seen look(const std::function<Vec3(double)> &hand, double seconds, double share = 1) {
    Seen seen;
    Sight was;
    for (int i = 0; i * Frame < seconds; ++i) {
        const Vec3 h = hand(std::max(0.0, i * Frame - 1));
        const Sight want = asked(h.x, h.y, h.z), s = clearOf(Lantern, want, Bird, share);
        for (int k = 0; k <= 20; ++k) // the lens, and all that is between it and the bird
            seen.nearest = std::min(seen.nearest, fromAxis(Bird + (s.at - Bird) * (k / 20.0)));
        const Vec3 f = compass(s.yaw, s.pitch), r = compass(s.yaw + 90, 0), u = cross(r, f),
                   to = Bird - s.at;
        const double ahead = dot(to, f);
        CHECK(ahead > 0);
        seen.aside = std::max(seen.aside, std::fabs(dot(to, r)) / ahead);
        seen.below = std::max(seen.below, std::fabs(dot(to, u)) / ahead);
        seen.close = std::min(seen.close, length(to));
        if (i > 0) {
            seen.move = std::max(seen.move, length(s.at - was.at));
            const double c = dot(f, compass(was.yaw, was.pitch));
            seen.turn = std::max(seen.turn, std::acos(std::min(1.0, c)) / Deg);
        }
        was = s;
    }
    return seen;
}

void check(const char *name, const Seen &s) {
    std::printf("%s: %.2f m from the axis, %.2f m from the bird, %.2f m and %.1f degrees a frame, "
                "bird at %.2f %.2f\n",
                name, s.nearest, s.close, s.move, s.turn, s.aside, s.below);
    CHECK(s.nearest > Lantern.radius + 0.2);
    CHECK(s.close > 1);
    // Half of the picture is 0.77 wide and 0.43 high.
    CHECK(s.aside < 0.6 && s.below < 0.40);
}

struct Open : Terrain, Wind, Sea {
    double height(double, double) const override { return -100; }
    Vec3 at(const Vec3 &, double) const override { return {}; }
    double height(double, double, double) const override { return 0; }
};

// Flies for 20 s and gives the most that the view trembled, in degrees.
double trembles(const FlightInput &in, double height, double &fastest) {
    const Open world;
    Flight bird;
    bird.reset({0, 0, height}, {0, 31, 0});
    double most = fastest = 0;
    for (double t = 0; t < 20 && bird.state().pos.z > 50; t += Flight::dt) {
        bird.step(in, world, world, world, t);
        most = std::max(most, tremble(bird.state().airspeed, bird.state().fold));
        fastest = std::max(fastest, bird.state().airspeed);
    }
    return most;
}

// It was 0.3 degrees beating at full strength in level flight, and more in a tight turn.
void beatingLeavesTheHorizonStill() {
    double fastest = 0;
    for (double pitch : {0.0, 0.6, 1.0, -0.4})
        for (double roll : {0.0, 0.5, 1.0}) {
            FlightInput in;
            in.flap = 1;
            in.pitch = pitch;
            in.roll = roll;
            CHECK(trembles(in, 1000, fastest) == 0);
            CHECK(fastest > 30);
        }
    FlightInput dive;
    dive.fold = 1;
    const double most = trembles(dive, 1000, fastest);
    std::printf("dive at %.0f m/s: %.3f degrees\n", fastest, most);
    CHECK(fastest > 55 && most > 0.05 && most <= 0.1);
}

} // namespace

int main() {
    beatingLeavesTheHorizonStill();
    // What it is for: without it the camera goes into the lantern.
    double worst = 1e9;
    for (int a = 0; a < 360; ++a)
        worst = std::min(worst, fromAxis(asked(a, 0, 2.2).at));
    CHECK(worst < Lantern.radius);

    // Looking ahead nothing changes, nor far away, nor in flight.
    const auto same = [](const Sight &a, const Sight &b) {
        return length(a.at - b.at) < 1e-6 && std::fabs(a.yaw - b.yaw) < 1e-6 &&
               std::fabs(a.pitch - b.pitch) < 1e-6;
    };
    const Sight ahead = asked(0, 0, 2.2), back = asked(-84, 0, 2.2);
    CHECK(same(clearOf(Lantern, ahead, Bird, 1), ahead));
    CHECK(!same(clearOf(Lantern, back, Bird, 1), back));
    CHECK(same(clearOf(Lantern, back, Bird, 0), back));
    const Vec3 off{40, 0, 0};
    CHECK(same(clearOf(Lantern, {back.at + off, 0, 0}, Bird + off, 1), {back.at + off, 0, 0}));

    // All the way round, slowly and fast, each way, and at every distance of the wheel.
    for (double speed : {30.0, -30.0, 90.0, -90.0}) {
        const Seen s = look([=](double t) { return Vec3{speed * t, 0, 2.2}; }, 2 + 720 / 30.0);
        check("round", s);
        const double own = 2.2 * std::fabs(speed) * Deg * Frame;
        CHECK(s.move < own + 0.16 && s.turn < std::fabs(speed) * Frame + 5);
    }
    for (double distance : {1.2, 4.0, 6.6})
        check("wheel", look([=](double t) { return Vec3{40 * t, 0, distance}; }, 20));
    // Up, down and back and forth in front of the lantern, as a hand does.
    for (double lift : {-60.0, 40.0, 60.0})
        check("up and down", look([=](double t) { return Vec3{40 * t, lift, 2.2}; }, 20));
    check("to and fro", look(
                            [](double t) {
                                return Vec3{-84 + 70 * std::sin(2.3 * t) + 30 * std::sin(5.1 * t),
                                            30 * std::sin(1.7 * t), 2.2};
                            },
                            60));
    // Let go looking back, it returns at 150 degrees a second (kLookBack in ArelaBird.cpp).
    for (double from : {-180.0, 180.0}) {
        const Seen s = look(
            [=](double t) {
                return Vec3{std::copysign(std::max(0.0, 180 - 150 * t), from), 0, 2.2};
            },
            4);
        check("let go", s);
        CHECK(s.move < 0.35 && s.turn < 10);
    }
    return check_result();
}
