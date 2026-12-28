#include "arela/ocean.h"
#include "arela/hlsl.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace arela {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kGravity = 9.81;
constexpr int kPerSystem = Ocean::kMaxWaves / 2;
constexpr double kMaxSlopeSum = 0.6; // sum of Q A k; below 1 the surface never loops

// JONSWAP shape (gamma 3.3) at f = r * peak frequency, up to a constant.
double jonswap(double r) {
    const double sigma = r <= 1 ? 0.07 : 0.09;
    const double peak = std::exp(-(r - 1) * (r - 1) / (2 * sigma * sigma));
    return std::pow(r, -5) * std::exp(-1.25 * std::pow(r, -4)) * std::pow(3.3, peak);
}

// Adds one wave system whose significant height is exactly hs. The swell comes from far: its waves
// are alike and run together, so their crests are long and arrive in sets.
void add_system(std::vector<Wave> &out, std::mt19937 &rng, double hs, double tp, double from_deg,
                double spread_deg, bool swell) {
    if (!(hs > 0 && tp > 0))
        return;
    auto unit = [&rng] { return rng() / 4294967296.0; };
    const double low = std::log(0.7), high = std::log(swell ? 1.7 : 2.8);
    const double step = (high - low) / kPerSystem;
    const size_t first = out.size();
    double energy = 0;
    for (int n = 0; n < kPerSystem; ++n) {
        const double r = std::exp(low + (n + unit()) * step);
        const double a = std::sqrt(jonswap(r) * r * step); // S(f) df with df = f step
        const double omega = 2 * kPi * r / tp;
        const double to = (from_deg + 180 + spread_deg * (unit() + unit() - 1)) * kPi / 180;
        out.push_back({a, std::sin(to), std::cos(to), omega * omega / kGravity, omega,
                       2 * kPi * unit(), 0, swell});
        energy += a * a / 2;
    }
    const double scale = hs / 4 / std::sqrt(energy);
    for (size_t n = first; n < out.size(); ++n)
        out[n].amplitude *= scale;
}
} // namespace

Ocean::Ocean(const Weather &w, std::uint32_t seed, const ShoreField *shore) : shore_(shore) {
    std::mt19937 rng(seed);
    add_system(waves_, rng, w.swell_hs_m, w.swell_tp_s, w.swell_from_deg, 12, true);
    add_system(waves_, rng, w.windsea_hs_m, std::max(2.0, 4.4 * std::sqrt(w.windsea_hs_m)),
               w.wind_from_deg, 60, false);
    double slopes = 0;
    for (const Wave &v : waves_)
        slopes += v.amplitude * v.k;
    for (Wave &v : waves_)
        v.steepness = std::min(1.0, kMaxSlopeSum / slopes);
    sort();
}

Ocean::Ocean(const Ocean &a, const Ocean &b, double s) : shore_(a.shore_) {
    // Cosine and sine keep the energy, and so the wave height, between that of both seas.
    const double share[] = {std::cos(s * kPi / 2), std::sin(s * kPi / 2)};
    for (int n = 0; n < 2; ++n)
        for (Wave w : (n ? b : a).waves_) {
            w.amplitude *= share[n];
            waves_.push_back(w);
        }
    sort();
}

void Ocean::sort() {
    const auto end =
        std::stable_partition(waves_.begin(), waves_.end(), [](const Wave &w) { return w.swell; });
    swells_ = static_cast<int>(end - waves_.begin());
    double energy = 0, turning = 0;
    for (int i = 0; i < swells_; ++i) {
        const double e = waves_[i].amplitude * waves_[i].amplitude;
        energy += e;
        turning += e * waves_[i].omega;
    }
    pulse_ = energy > 0 ? turning / energy : 0.5;
    usual_ = 4 * std::sqrt(energy / 2);
}

Ocean::Frame Ocean::frame(double x, double y, double t) const {
    const ShoreField open;
    const ShoreField &f = shore_ ? *shore_ : open;
    const auto fraction = [](double v) { return static_cast<float>(v - std::floor(v)); };
    const double turn = 2 * kPi, omega = turn / 12, k = omega * omega / kGravity;
    const double walked = x * f.ahead_x() + y * f.ahead_y();
    const double aside = -x * f.ahead_y() + y * f.ahead_x();
    return {static_cast<float>(pulse_),
            static_cast<float>(usual_),
            fraction((k * walked - omega * t) / turn / 6),
            fraction(aside / 560),
            fraction(x / 47),
            fraction(y / 47)};
}

} // namespace arela

namespace arela::hlsl { // so that the words of the shader are not taken for those of <cmath>
namespace {
// The shader, asked at one point, which is its anchor.
struct Swell {
    const Ocean &sea;
    const ShoreField &shore;
    double x, y, t;
    ShoreField::Point point;
    float2 Ahead, Rank, Grain;
    float Pulse = 0, Usual = 0;

    Swell(const Ocean &o, const ShoreField &f, double east, double north, double time)
        : sea(o), shore(f), x(east), y(north), t(time), point(f.at(east, north)),
          Ahead(static_cast<float>(f.ahead_x()), static_cast<float>(f.ahead_y())) {}
    float share() { return wind(point.distance, point.ground, point.open); }
    void run() {
        const Ocean::Frame n = sea.frame(x, y, t);
        Rank = float2(n.rank_x, n.rank_y);
        Grain = float2(n.grain_x, n.grain_y);
        Pulse = n.pulse;
        Usual = n.usual;
        swell(float2(), point.extra, sea.swells());
        surf(float2(), {point.distance, point.ground, point.extra, point.high},
             {point.turn_x, point.turn_y, point.sand, point.open});
    }
    float4 wave(int i) const {
        const Wave &w = sea.waves()[static_cast<size_t>(i)];
        const double at = w.k * (w.dir_x * x + w.dir_y * y) - w.omega * t + w.phase;
        return {static_cast<float>(w.k * w.dir_x), static_cast<float>(w.k * w.dir_y),
                static_cast<float>(w.amplitude), static_cast<float>(std::remainder(at, 2 * kPi))};
    }
    float4 pattern(float2 uv) const {
        const std::array<float, 4> v = shore.pattern(uv.x, uv.y);
        return {v[0], v[1], v[2], v[3]};
    }
#include "../../../../Scripts/shore.hlsl"
};
} // namespace
} // namespace arela::hlsl

namespace arela {
Ocean::Strike Ocean::strike(double x, double y, double t) const {
    if (!shore_)
        return {0, 0};
    hlsl::Swell s(*this, *shore_, x, y, t);
    s.run();
    return {s.Hit, s.Age};
}

Vec3 Ocean::displacement(double x, double y, double t) const {
    Vec3 d{};
    for (const Wave &w : waves_) {
        if (shore_ && w.swell)
            continue;
        const double theta = w.k * (w.dir_x * x + w.dir_y * y) - w.omega * t + w.phase;
        const double side = w.steepness * w.amplitude * std::cos(theta);
        d.x += w.dir_x * side;
        d.y += w.dir_y * side;
        d.z += w.amplitude * std::sin(theta);
    }
    if (!shore_)
        return d;
    hlsl::Swell s(*this, *shore_, x, y, t);
    s.run();
    d = d * s.share();
    d.z += s.Height;
    return d;
}

double Ocean::height(double x, double y, double t) const {
    // Newton iteration for the rest point that is displaced onto (x, y).
    double px = x, py = y, z = 0;
    for (int iteration = 0;; ++iteration) {
        z = 0;
        double dx = 0, dy = 0, jxx = 0, jxy = 0, jyy = 0;
        for (const Wave &w : waves_) {
            if (shore_ && w.swell)
                continue;
            const double theta = w.k * (w.dir_x * px + w.dir_y * py) - w.omega * t + w.phase;
            const double s = std::sin(theta), c = std::cos(theta);
            const double side = w.steepness * w.amplitude;
            const double stretch = side * w.k * s;
            dx += w.dir_x * side * c;
            dy += w.dir_y * side * c;
            z += w.amplitude * s;
            jxx += w.dir_x * w.dir_x * stretch;
            jxy += w.dir_x * w.dir_y * stretch;
            jyy += w.dir_y * w.dir_y * stretch;
        }
        const double a = shore_ ? hlsl::Swell(*this, *shore_, px, py, t).share() : 1;
        const double ex = px + a * dx - x, ey = py + a * dy - y;
        if (iteration == 4 || ex * ex + ey * ey < 0.02 * 0.02) {
            z *= a;
            break;
        }
        const double m00 = 1 - a * jxx, m01 = -a * jxy, m11 = 1 - a * jyy;
        const double det = m00 * m11 - m01 * m01;
        px -= (m11 * ex - m01 * ey) / det;
        py -= (m00 * ey - m01 * ex) / det;
    }
    if (!shore_)
        return z;
    hlsl::Swell s(*this, *shore_, px, py, t);
    s.run();
    return z + s.Height;
}
} // namespace arela
