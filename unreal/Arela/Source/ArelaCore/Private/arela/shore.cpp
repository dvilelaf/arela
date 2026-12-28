#include "arela/shore.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

namespace arela {
namespace {
template <typename T> bool read_all(const std::string &path, std::vector<T> &out) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        return false;
    out.resize(static_cast<size_t>(file.tellg()) / sizeof(T));
    file.seekg(0);
    file.read(reinterpret_cast<char *>(out.data()),
              static_cast<std::streamsize>(out.size() * sizeof(T)));
    return static_cast<bool>(file);
}
} // namespace

bool ShoreField::load(const std::string &folder) {
    ShoreField next;
    std::vector<float> head;
    // The numbers of shore.json in the order of its "head"; the file is little-endian.
    if (!read_all(folder + "/head.f32", head) || head.size() != 14 ||
        !read_all(folder + "/tiles.f32", next.tiles_) ||
        !read_all(folder + "/near.u16", next.near_.texels) ||
        !read_all(folder + "/far.u16", next.far_.texels))
        return false;
    next.ahead_x_ = head[0];
    next.ahead_y_ = head[1];
    next.west_ = head[2];
    next.north_ = head[3];
    next.tile_ = head[4];
    next.cell_ = head[5];
    next.count_ = static_cast<int>(head[6]);
    next.far_west_ = head[7];
    next.far_north_ = head[8];
    next.far_cell_ = head[9];
    next.far_.width = static_cast<int>(head[10]);
    next.far_.rows = static_cast<int>(head[11]);
    next.far_low_ = head[12];
    next.far_span_ = head[13];
    next.near_.width = next.near_.rows = static_cast<int>(next.tile_ / next.cell_) + 2;
    const size_t tiles = next.tiles_.size() / 4;
    if (next.near_.texels.size() != tiles * next.near_.width * next.near_.rows * 8 ||
        next.far_.texels.size() != static_cast<size_t>(next.far_.width) * next.far_.rows * 8)
        return false;
    next.index_.assign(static_cast<size_t>(next.count_) * next.count_, -1);
    for (size_t i = 0; i < tiles; ++i)
        next.index_[static_cast<size_t>(next.tiles_[4 * i + 1]) * next.count_ +
                    static_cast<size_t>(next.tiles_[4 * i])] = static_cast<int>(i);
    *this = std::move(next);
    return true;
}

ShoreField::Point ShoreField::read(const Grid &grid, size_t first, double col, double row,
                                   float low, float span) {
    col = std::clamp(col, 0.0, grid.width - 1.001);
    row = std::clamp(row, 0.0, grid.rows - 1.001);
    const int c = static_cast<int>(col), r = static_cast<int>(row);
    const float u = static_cast<float>(col - c), v = static_cast<float>(row - r);
    const std::uint16_t *a = &grid.texels[first + (static_cast<size_t>(r) * grid.width + c) * 8];
    const std::uint16_t *b = a + static_cast<size_t>(grid.width) * 8;
    float s[8];
    for (int i = 0; i < 8; ++i)
        s[i] = ((a[i] * (1 - u) + a[i + 8] * u) * (1 - v) + (b[i] * (1 - u) + b[i + 8] * u) * v) /
               65535;
    return {s[0] * 240 - 120,
            s[1] * 80 - 64,
            s[2] * span + low,
            s[3] * 4,
            s[4] * 16 - 8,
            s[5] * 16 - 8,
            s[6],
            s[7]};
}

ShoreField::Point ShoreField::at(double x, double y) const {
    const double col = (x - west_) / tile_, row = (north_ - y) / tile_;
    if (col >= 0 && row >= 0 && col < count_ && row < count_) {
        const int c = static_cast<int>(col), r = static_cast<int>(row);
        const int tile = index_[static_cast<size_t>(r) * count_ + c];
        if (tile >= 0) {
            const double texels = tile_ / cell_;
            const size_t size = static_cast<size_t>(near_.width) * near_.rows * 8;
            return read(near_, tile * size, (col - c) * texels + 0.5, (row - r) * texels + 0.5,
                        tiles_[4 * tile + 2], tiles_[4 * tile + 3]);
        }
    }
    const double u = (x - far_west_) / far_cell_, v = (far_north_ - y) / far_cell_;
    if (u >= 0 && v >= 0 && u <= far_.width && v <= far_.rows && far_.width)
        return read(far_, 0, u - 0.5, v - 0.5, far_low_, far_span_);
    return {120, -64, 0, 1, static_cast<float>(ahead_x_), static_cast<float>(ahead_y_), 0, 1};
}

void ShoreField::set_pattern(std::vector<std::array<std::uint8_t, 4>> pixels) {
    pattern_ = std::move(pixels);
    side_ = static_cast<int>(std::lround(std::sqrt(static_cast<double>(pattern_.size()))));
}

std::array<float, 4> ShoreField::pattern(float u, float v) const {
    if (pattern_.empty())
        return {0.5f, 0.5f, 0.5f, 0.5f};
    const auto split = [this](float t, int &a, int &b) {
        const float at = (t - std::floor(t)) * static_cast<float>(side_) - 0.5f;
        const float low = std::floor(at);
        a = (static_cast<int>(low) + side_) % side_;
        b = (a + 1) % side_;
        return at - low;
    };
    int c0, c1, r0, r1;
    const float s = split(u, c0, c1), t = split(v, r0, r1);
    const auto pixel = [this](int c, int r) -> const std::array<std::uint8_t, 4> & {
        return pattern_[static_cast<size_t>(r) * side_ + c];
    };
    const auto &p = pixel(c0, r0), &q = pixel(c1, r0), &m = pixel(c0, r1), &n = pixel(c1, r1);
    std::array<float, 4> out;
    for (size_t i = 0; i < 4; ++i)
        out[i] = ((p[i] * (1 - s) + q[i] * s) * (1 - t) + (m[i] * (1 - s) + n[i] * s) * t) / 255;
    return out;
}

ShoreField::Atlas ShoreField::atlas() const {
    Atlas out;
    const int tiles = static_cast<int>(tiles_.size() / 4), side = near_.width;
    out.count = count_;
    out.half = (tiles + kAcross - 1) / kAcross * side;
    out.width = std::max(kAcross * side, 2 * far_.width);
    out.height = 2 * out.half + far_.rows;
    out.texels.assign(static_cast<size_t>(out.width) * out.height * 4, 0);
    out.tiles.assign(static_cast<size_t>(count_) * count_ * 4, 0);
    out.far_low = far_low_;
    out.far_span = far_span_;
    // Splits rows of eight channels into two places of four.
    const auto put = [&out](const std::uint16_t *from, int width, int rows, int col, int row,
                            int right, int down) {
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < width; ++c, from += 8) {
                const auto at = [&](int x, int y) {
                    return &out.texels[(static_cast<size_t>(row + r + y) * out.width + col + c +
                                        x) *
                                       4];
                };
                std::copy_n(from, 4, at(0, 0));
                std::copy_n(from + 4, 4, at(right, down));
            }
    };
    for (int i = 0; i < tiles; ++i) {
        const int col = i % kAcross, row = i / kAcross;
        put(&near_.texels[static_cast<size_t>(i) * side * side * 8], side, side, col * side,
            row * side, 0, out.half);
        const float *tile = &tiles_[static_cast<size_t>(i) * 4];
        float *to =
            &out.tiles[(static_cast<size_t>(tile[1]) * count_ + static_cast<size_t>(tile[0])) * 4];
        to[0] = static_cast<float>(col);
        to[1] = static_cast<float>(row);
        to[2] = tile[2];
        to[3] = std::max(tile[3], 1e-3f); // 0 marks the places without a tile
    }
    if (far_.width)
        put(far_.texels.data(), far_.width, far_.rows, 0, 2 * out.half, far_.width, 0);
    return out;
}

std::vector<ShoreField::Rock> ShoreField::rocks() const {
    std::vector<Rock> out;
    const int side = near_.width - 2;
    for (size_t i = 0; i < tiles_.size() / 4; ++i)
        for (int r = 0; r < side; ++r)
            for (int c = 0; c < side; ++c) {
                const double x = west_ + tiles_[4 * i] * tile_ + (c + 0.5) * cell_;
                const double y = north_ - tiles_[4 * i + 1] * tile_ - (r + 0.5) * cell_;
                const Point p = at(x, y);
                if (std::fabs(p.distance) > 2.2f || p.sand > 0.5f || p.high < 0.15f)
                    continue;
                const float east = at(x + 4, y).distance - at(x - 4, y).distance;
                const float north = at(x, y + 4).distance - at(x, y - 4).distance;
                const float size = std::max(std::hypot(east, north), 0.1f);
                out.push_back(
                    {static_cast<float>(x), static_cast<float>(y), east / size, north / size});
            }
    return out;
}
} // namespace arela
