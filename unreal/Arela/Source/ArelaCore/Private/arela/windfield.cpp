#include "arela/windfield.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace arela {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kDecay = 150;      // e-folding height of lift and sink above the slope, m
constexpr int kReach = 6;           // cells: how far a slope is felt up and down wind
constexpr double kLee = 8;          // a cliff shelters this many times its height down wind
constexpr double kEddy[2] = {5, 4}; // m/s aside and upwards, at their strongest
constexpr double kReference = 10;   // height of Weather::wind_mps, m

double ramp(double a, double b, double v) {
    const double s = std::clamp((v - a) / (b - a), 0.0, 1.0);
    return s * s * (3 - 2 * s);
}

// 3x3 box blur, edges repeated.
void blur(std::vector<float> &h, int nx, int ny) {
    const std::vector<float> in = h;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            float sum = 0;
            for (int b = -1; b <= 1; ++b)
                for (int a = -1; a <= 1; ++a)
                    sum += in[std::clamp(j + b, 0, ny - 1) * size_t(nx) +
                              std::clamp(i + a, 0, nx - 1)];
            h[j * size_t(nx) + i] = sum / 9;
        }
}
} // namespace

TerrainWind::TerrainWind(const Terrain &terrain, const Weather &weather, double min_x, double min_y,
                         double max_x, double max_y, std::uint32_t seed)
    : min_x_(min_x), min_y_(min_y),
      nx_(std::max(2, static_cast<int>(std::ceil((max_x - min_x) / kCell)) + 1)),
      ny_(std::max(2, static_cast<int>(std::ceil((max_y - min_y) / kCell)) + 1)),
      speed_(weather.wind_mps), gust_(weather.gust_mps), gale_(ramp(10, 15, weather.wind_mps)) {
    const double from = weather.wind_from_deg * kPi / 180;
    dir_x_ = -std::sin(from);
    dir_y_ = -std::cos(from);

    std::vector<float> h(size_t(nx_) * ny_);
    for (int j = 0; j < ny_; ++j)
        for (int i = 0; i < nx_; ++i) // air flows over the sea surface, not the sea bed
            h[j * size_t(nx_) + i] =
                float(std::max(0.0, terrain.height(min_x + i * kCell, min_y + j * kCell)));
    blur(h, nx_, ny_);
    blur(h, nx_, ny_);

    auto height = [&](int i, int j) {
        return double(h[std::clamp(j, 0, ny_ - 1) * size_t(nx_) + std::clamp(i, 0, nx_ - 1)]);
    };
    // Vertical speed the slope under each cell gives the mean wind.
    std::vector<float> slope(h.size());
    for (int j = 0; j < ny_; ++j)
        for (int i = 0; i < nx_; ++i) {
            const double gx = (height(i + 1, j) - height(i - 1, j)) / (2 * kCell);
            const double gy = (height(i, j + 1) - height(i, j - 1)) / (2 * kCell);
            const double grade = std::hypot(gx, gy);
            if (grade < 1e-6)
                continue;
            const double deg = std::atan(grade) * 180 / kPi;
            const double against =
                speed_ * (gx * dir_x_ + gy * dir_y_) / grade; // >0: wind runs uphill
            const double share = ramp(3, 15, deg) * (0.3 + 0.5 * ramp(15, 55, deg));
            slope[j * size_t(nx_) + i] = float(std::clamp(share * against, -kMaxSink, kMaxLift));
        }

    cells_.resize(h.size());
    for (int j = 0; j < ny_; ++j)
        for (int i = 0; i < nx_; ++i) {
            Cell &c = cells_[j * size_t(nx_) + i];
            c.surface = h[j * size_t(nx_) + i];
            c.lift_top = c.sink_top = c.surface;
            // Lift reaches upwind of a face (look downwind); sink trails behind it (look upwind).
            for (int n = 0; n <= kReach; ++n) {
                const float fade = float(1 - double(n) / (kReach + 1));
                for (int side : {1, -1}) {
                    const int a = std::clamp(i + int(std::lround(side * n * dir_x_)), 0, nx_ - 1);
                    const int b = std::clamp(j + int(std::lround(side * n * dir_y_)), 0, ny_ - 1);
                    const float w = slope[b * size_t(nx_) + a] * fade;
                    const float top = std::max(c.surface, h[b * size_t(nx_) + a]);
                    if (side > 0 && w > c.lift)
                        c.lift = w, c.lift_top = top;
                    if (side < 0 && w < c.sink)
                        c.sink = w, c.sink_top = top;
                }
            }
        }

    if (gale_ > 0)
        shade();

    // Gusts: a few travelling sine waves, so they are smooth, repeatable and average zero.
    std::mt19937 rng(seed);
    auto unit = [&rng] { return rng() / 4294967296.0; };
    const double period[4] = {29, 17, 11, 7};
    const double weight[4] = {0.4, 0.3, 0.2, 0.1};
    for (Gust *set : {along_, across_})
        for (int n = 0; n < 4; ++n) {
            const double omega = 2 * kPi / (period[n] * (0.9 + 0.2 * unit()));
            const double k = omega / std::max(speed_, 3.0);
            const double turn = std::atan2(dir_y_, dir_x_) + (unit() - 0.5) * 1.2;
            set[n] = {k * std::cos(turn), k * std::sin(turn), omega, 2 * kPi * unit(), weight[n]};
        }
    const double brief[3] = {4.3, 2.7, 1.7}, force[3] = {0.45, 0.33, 0.22};
    for (auto &set : eddy_)
        for (int n = 0; n < 3; ++n) {
            const double omega = 2 * kPi / (brief[n] * (0.9 + 0.2 * unit()));
            const double k = omega / std::max(speed_, 3.0);
            const double turn = std::atan2(dir_y_, dir_x_) + (unit() - 0.5) * 1.6;
            set[n] = {k * std::cos(turn), k * std::sin(turn), omega, 2 * kPi * unit(), force[n]};
        }
}

// Row by row down wind: each cell is in the shade of the one before, a little lower.
void TerrainWind::shade() {
    const bool wide = std::fabs(dir_x_) > std::fabs(dir_y_);
    const double main = wide ? dir_x_ : dir_y_, slant = (wide ? dir_y_ : dir_x_) / std::fabs(main);
    const int rows = wide ? nx_ : ny_, columns = wide ? ny_ : nx_, step = main > 0 ? 1 : -1;
    const float drop = float(kCell * std::hypot(1, slant) / kLee);
    auto cell = [&](int row, int column) -> Cell & {
        return wide ? cells_[column * size_t(nx_) + row] : cells_[row * size_t(nx_) + column];
    };
    for (int n = 0, row = step > 0 ? 0 : rows - 1; n < rows; ++n, row += step)
        for (int column = 0; column < columns; ++column) {
            Cell &c = cell(row, column);
            c.shade = c.surface;
            if (n == 0)
                continue;
            const double from = std::clamp(column - slant, 0.0, columns - 1.0);
            const int first = std::min(int(from), columns - 2);
            const float k = float(from - first);
            const float before =
                cell(row - step, first).shade * (1 - k) + cell(row - step, first + 1).shade * k;
            c.shade = std::max(c.surface, before - drop);
        }
}

TerrainWind::Cell TerrainWind::sample(double x, double y) const {
    const double col = (x - min_x_) / kCell, row = (y - min_y_) / kCell;
    if (!(col >= 0 && row >= 0 && col <= nx_ - 1 && row <= ny_ - 1))
        return {};
    const int i = std::min(static_cast<int>(col), nx_ - 2),
              j = std::min(static_cast<int>(row), ny_ - 2);
    const float u = float(col - i), v = float(row - j);
    const Cell *p = &cells_[j * size_t(nx_) + i];
    const Cell &a = p[0], &b = p[1], &c = p[nx_], &d = p[nx_ + 1];
    auto mix = [&](float Cell::*m) {
        return (a.*m * (1 - u) + b.*m * u) * (1 - v) + (c.*m * (1 - u) + d.*m * u) * v;
    };
    return {mix(&Cell::surface), mix(&Cell::lift),     mix(&Cell::lift_top),
            mix(&Cell::sink),    mix(&Cell::sink_top), mix(&Cell::shade)};
}

Vec3 TerrainWind::at(const Vec3 &p, double t) const {
    const Cell c = sample(p.x, p.y);
    double along = 0, across = 0;
    for (int n = 0; n < 4; ++n) {
        along += along_[n].amplitude * std::sin(along_[n].kx * p.x + along_[n].ky * p.y -
                                                along_[n].omega * t + along_[n].phase);
        across += across_[n].amplitude * std::sin(across_[n].kx * p.x + across_[n].ky * p.y -
                                                  across_[n].omega * t + across_[n].phase);
    }
    // Power-law gradient: slower close to the surface, a little faster higher up.
    const double agl = std::max(p.z - c.surface, 0.5);
    const double gradient = std::clamp(std::pow(agl / kReference, 0.12), 0.6, 1.35);
    const double forward = std::max(0.0, speed_ + gust_ * along) * gradient;
    const double side = 0.4 * gust_ * across * gradient;

    const double lift = c.lift * std::exp(-std::max(0.0, p.z - c.lift_top) / kDecay);
    const double sink = c.sink * std::exp(-std::max(0.0, p.z - c.sink_top) / kDecay);
    const double gusting = speed_ > 0 ? std::max(0.0, speed_ + gust_ * along) / speed_ : 0;
    const Vec3 wind{dir_x_ * forward - dir_y_ * side, dir_y_ * forward + dir_x_ * side,
                    std::clamp((lift + sink) * gusting, -kMaxSink, kMaxLift)};
    if (gale_ <= 0)
        return wind;

    // A storm: calm behind the cliffs, and torn over their edge, where it climbs and where the calm
    // begins.
    const double tall = ramp(5, 40, c.shade - c.surface), under = c.shade - p.z;
    const double calm = gale_ * ramp(0, 25, under) * ramp(1, 10, c.shade - c.surface);
    const double torn = std::max(tall * std::exp(-under * under / 400), ramp(2, 6, lift));
    const double rough = gale_ * (0.42 + 0.58 * torn) * (1 - 0.8 * calm);
    double eddy[2] = {0, 0};
    for (int i = 0; i < 2; ++i)
        for (const Gust &g : eddy_[i])
            eddy[i] += rough * kEddy[i] * g.amplitude *
                       std::sin(g.kx * p.x + g.ky * p.y - g.omega * t + g.phase);
    Vec3 felt = wind * (1 - 0.75 * calm) + Vec3{-dir_y_ * eddy[0], dir_x_ * eddy[0], eddy[1]};
    felt.z = std::clamp(felt.z, -kMaxSink, kMaxLift);
    return felt;
}
} // namespace arela
