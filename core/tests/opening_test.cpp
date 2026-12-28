#include "arela/lighthouse.h"
#include "arela/opening.h"
#include "check.h"
#include "models.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace arela;

namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180, Frame = 1.0 / 60;
const Vec3 Bird = RobaleiraPerch + Vec3{0, 0, Flight::footHeight};

const Solids &built() {
    static const Solids solids = [] {
        Solids s;
        CHECK(s.load(SolidsFile));
        return s;
    }();
    return solids;
}

// The land round the light, m, every 4 m from north-west to south-east: the relief of the game.
constexpr int Wide = 64, Tall = 84;
constexpr double West = -12194, North = -11190;
const std::vector<unsigned char> &land() {
    static const std::vector<unsigned char> heights = [] {
        std::string path = __FILE__;
        std::ifstream file(path.substr(0, path.find_last_of("/")) + "/data/robaleira.u8",
                           std::ios::binary);
        return std::vector<unsigned char>(std::istreambuf_iterator<char>(file), {});
    }();
    return heights;
}

// The highest of what is there round a place.
double ground(const Vec3 &p) {
    const int i = int(std::floor((p.x - West) / 4)), j = int(std::floor((North - p.y) / 4));
    CHECK(i >= 0 && i + 1 < Wide && j >= 0 && j + 1 < Tall);
    double top = 0;
    for (int k : {j * Wide + i, j * Wide + i + 1, (j + 1) * Wide + i, (j + 1) * Wide + i + 1})
        top = std::max(top, double(land().at(k)));
    return top;
}

Vec3 compass(double yaw, double pitch) {
    return {std::sin(yaw * Deg) * std::cos(pitch * Deg),
            std::cos(yaw * Deg) * std::cos(pitch * Deg), std::sin(pitch * Deg)};
}

// The camera that the game begins with, as AArelaBird puts it, for a bird of this size.
Opening::Shot behind(double size) {
    const Vec3 at = Bird - compass(54, -11) * 2.2 * size + Vec3{0, 0, 0.434 * size};
    return {clearOf(RobaleiraLantern, {at, 30, -11}, Bird, 1), 75};
}

double angle(const Sight &a, const Sight &b) {
    return std::acos(std::clamp(dot(compass(a.yaw, a.pitch), compass(b.yaw, b.pitch)), -1.0, 1.0)) /
           Deg;
}

// All of it, frame by frame, skipped or not. Gives how long it lasts.
double watch(const Opening::Shot &end, double skipped) {
    const bool calm = skipped < 0;
    Opening opening;
    Opening::Shot was = opening.shot(end, Bird);
    double t = 0, speed = -1, turn = 0;
    while (!opening.over() && t < 60) {
        if (!calm && t >= skipped)
            opening.skip();
        opening.step(Frame);
        t += Frame;
        const Opening::Shot now = opening.shot(end, Bird);
        const Vec3 &p = now.sight.at;
        CHECK(p.z > 13);
        // Over the land with its bushes, and never nearer the light than the end is.
        CHECK(p.z - ground(p) > 5);
        CHECK(built().nearest(p, 5).distance >
              std::min(3.0, built().nearest(end.sight.at, 5).distance - 0.01));

        const double fast = length(p - was.sight.at) / Frame;
        const double round = angle(now.sight, was.sight) / Frame;
        CHECK(fast < (calm ? 45 : 270) && round < (calm ? 30 : 180));
        CHECK(std::fabs(now.fov - was.fov) < (calm ? 0.2 : 1.5));
        if (speed >= 0) { // no jerk, neither in the way nor in the look
            CHECK(std::fabs(fast - speed) < (calm ? 0.5 : 20));
            CHECK(std::fabs(round - turn) < (calm ? 0.6 : 20));
        }
        speed = fast, turn = round;

        // The bird is always in the picture, also in one of 4:3.
        const Vec3 f = compass(now.sight.yaw, now.sight.pitch), r = compass(now.sight.yaw + 90, 0),
                   to = Bird - p;
        const double half = std::tan(now.fov / 2 * Deg), ahead = dot(to, f);
        CHECK(ahead > 0 && std::fabs(dot(to, r)) < 0.75 * half * ahead);
        CHECK(std::fabs(dot(to, cross(r, f))) < 0.4 * half * ahead);
        was = now;
    }
    CHECK(speed < (calm ? 0.05 : 5)); // it arrives, it does not stop
    CHECK(length(was.sight.at - end.sight.at) == 0 && was.sight.yaw == end.sight.yaw &&
          was.sight.pitch == end.sight.pitch && was.fov == end.fov);
    return t;
}

void begins() {
    const Opening::Shot first = Opening().shot(behind(1), Bird);
    const double away = length(first.sight.at - Bird);
    CHECK(away > 200 && away < 300);
    CHECK(ground(first.sight.at) <= 0 && first.sight.at.z < Bird.z - 5); // low over the water
}

void lasts() {
    for (double size : {0.6, 1.0, 1.3}) {
        const Opening::Shot end = behind(size);
        const double whole = watch(end, -1);
        CHECK(whole >= 8 && whole < 10.1);
        for (double at : {0.0, 1.0, 3.0, 5.0, 7.0, 8.0, 9.5}) {
            const double t = watch(end, at);
            CHECK(t - at < Opening::Hurry + 0.05 && t <= whole + 1e-9);
        }
    }
}

} // namespace

int main() {
    if (without_models())
        return Skipped;
    begins();
    lasts();
    return check_result();
}
