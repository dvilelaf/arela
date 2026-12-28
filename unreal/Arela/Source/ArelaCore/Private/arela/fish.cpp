#include "arela/fish.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace arela {
namespace {

constexpr double FishDrift = 0.25, FishFlee = 1.2; // m/s
constexpr double FishShore = 25;                   // m, no school comes closer to land
constexpr double FishScare = 40;                   // m around a splash

} // namespace

std::vector<Vec3> FishSchools::places() {
    return {{750, 184, 0},
            {-1862, -3349, 0},
            {3944, 2093, 0},
            {-10804, -10455, 0},
            {-12396, -12361, 0}};
}

void FishSchools::reset(std::uint32_t seed, const Terrain &coast, const std::vector<Vec3> &anchors,
                        double spread) {
    std::mt19937 rng(seed);
    // Not std::uniform_real_distribution: it differs between standard libraries.
    const auto unit = [&rng] { return rng() * (1.0 / 4294967296.0); };
    all.clear();
    time = 0;
    phase = 6.283185307179586 * unit();
    for (int i = 0; i < count && !anchors.empty(); ++i) {
        const Vec3 &a = anchors[i % anchors.size()];
        for (int tries = 0; tries < 4000; ++tries) {
            const double x = a.x + spread * (2 * unit() - 1), y = a.y + spread * (2 * unit() - 1);
            const double d = coast.height(x, y);
            if (d < nearShore || d > offShore)
                continue;
            School s;
            s.depth = 1 + 4 * unit();
            s.radius = 6 + 8 * unit();
            s.density = 0.3 + 0.7 * unit();
            s.center = {x, y, -s.depth};
            all.push_back(s);
            break;
        }
    }
}

void FishSchools::step(double dt, const Terrain &coast) {
    time += dt;
    const double fade = std::exp(-dt / 8);
    for (School &s : all) {
        Vec3 &c = s.center;
        // A slow current that turns with the place and the time.
        const double way = phase + c.x / 230 + c.y / 310 + time / 90;
        const Vec3 v = Vec3{std::cos(way), std::sin(way), 0} * FishDrift + s.fright;
        const Vec3 to = c + v * dt;
        const double there = coast.height(to.x, to.y);
        if (there >= FishShore && (there <= offShore + 200 || there < coast.height(c.x, c.y))) {
            c = to;
        } else { // towards the shore or away from it, whichever it needs
            constexpr double e = 8;
            const Vec3 out =
                normalized({coast.height(c.x + e, c.y) - coast.height(c.x - e, c.y),
                            coast.height(c.x, c.y + e) - coast.height(c.x, c.y - e), 0});
            const Vec3 back = c + out * ((there < FishShore ? FishDrift : -FishDrift) * dt);
            if (coast.height(back.x, back.y) >= FishShore)
                c = back;
        }
        s.fright = s.fright * fade;
    }
}

void FishSchools::splash(const Vec3 &pos) {
    for (School &s : all) {
        const Vec3 away{s.center.x - pos.x, s.center.y - pos.y, 0};
        const double d = length(away);
        if (d < FishScare)
            s.fright = (d > 0.1 ? away * (1 / d) : Vec3{1, 0, 0}) * FishFlee;
    }
}

int FishSchools::catchAt(const BirdState &bird) const {
    if (bird.mode != BirdMode::Underwater || bird.fish)
        return -1;
    for (int i = 0; i < int(all.size()); ++i) {
        const School &s = all[i];
        if (std::hypot(bird.pos.x - s.center.x, bird.pos.y - s.center.y) <= s.radius &&
            -bird.pos.z >= s.depth - 0.5)
            return i;
    }
    return -1;
}

FishSign FishSchools::nearest(const Vec3 &pos) const {
    FishSign sign;
    for (int i = 0; i < int(all.size()); ++i) {
        const Vec3 to{all[i].center.x - pos.x, all[i].center.y - pos.y, 0};
        const double d = length(to);
        if (sign.school < 0 || d < sign.distance)
            sign = {i, d, normalized(to)};
    }
    return sign;
}

} // namespace arela
