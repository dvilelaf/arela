#include "arela/raster.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace arela {
namespace {
using File = std::unique_ptr<std::FILE, int (*)(std::FILE *)>;
File open(const std::string &path) { return File(std::fopen(path.c_str(), "rb"), &std::fclose); }

// Number after "key": in a flat JSON object.
bool field(const std::string &json, const char *key, double &out) {
    size_t at = json.find('"' + std::string(key) + '"');
    if (at == std::string::npos)
        return false;
    at = json.find(':', at);
    if (at == std::string::npos)
        return false;
    const char *begin = json.c_str() + at + 1;
    char *end = nullptr;
    out = std::strtod(begin, &end);
    return end != begin && std::isfinite(out);
}
} // namespace

bool RasterTerrain::load(const std::string &f32_path) {
    const size_t dot = f32_path.rfind('.');
    if (dot == std::string::npos)
        return false;
    File meta = open(f32_path.substr(0, dot) + ".json");
    if (!meta)
        return false;
    char buffer[4096];
    const std::string json(buffer, std::fread(buffer, 1, sizeof buffer, meta.get()));
    double w, h, cell, east0, north0;
    if (!field(json, "width", w) || !field(json, "height", h) || !field(json, "cell_m", cell) ||
        !field(json, "east0_m", east0) || !field(json, "north0_m", north0))
        return false;
    if (!(w >= 1 && h >= 1 && w <= 65536 && h <= 65536 && cell > 0))
        return false;

    File raw = open(f32_path);
    if (!raw)
        return false;
    std::vector<float> data(static_cast<size_t>(w) * static_cast<size_t>(h));
    // The files are little-endian, as are all the target platforms.
    if (std::fread(data.data(), sizeof(float), data.size(), raw.get()) != data.size())
        return false;

    width_ = static_cast<int>(w);
    rows_ = static_cast<int>(h);
    cell_ = cell;
    east0_ = east0;
    north0_ = north0;
    data_ = std::move(data);
    return true;
}

bool RasterTerrain::contains(double x, double y) const {
    const double col = (x - east0_) / cell_, row = (north0_ - y) / cell_;
    return col >= -0.5 && col <= width_ - 0.5 && row >= -0.5 && row <= rows_ - 0.5;
}

double RasterTerrain::height(double x, double y) const {
    if (!contains(x, y))
        return kOutside;
    const double col = std::clamp((x - east0_) / cell_, 0.0, width_ - 1.0);
    const double row = std::clamp((north0_ - y) / cell_, 0.0, rows_ - 1.0);
    const int c0 = static_cast<int>(col), r0 = static_cast<int>(row);
    const int c1 = std::min(c0 + 1, width_ - 1), r1 = std::min(r0 + 1, rows_ - 1);
    const double fc = col - c0, fr = row - r0;
    auto px = [this](int c, int r) {
        const float v = data_[static_cast<size_t>(r) * width_ + c];
        return v == kNoData || !std::isfinite(v) ? kOutside : static_cast<double>(v);
    };
    const double north = px(c0, r0) * (1 - fc) + px(c1, r0) * fc;
    const double south = px(c0, r1) * (1 - fc) + px(c1, r1) * fc;
    return north * (1 - fr) + south * fr;
}
} // namespace arela
