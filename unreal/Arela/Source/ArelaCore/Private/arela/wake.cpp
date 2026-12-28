#include "arela/wake.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

double smooth(double lo, double hi, double v) {
    const double k = std::min(std::max((v - lo) / (hi - lo), 0.0), 1.0);
    return k * k * (3 - 2 * k);
}

} // namespace

double Wake::press(double speed, double clear) {
    return smooth(17, 42, speed) * smooth(3.4, 0.5, clear);
}

double Wake::foam(double speed, double clear) {
    return smooth(14, 28, speed) * smooth(0.45, 0.08, clear);
}

void Wake::step(double t, const Tip &left, const Tip &right, double clear, double speed) {
    const Point now{{left.x, right.x},
                    {left.y, right.y},
                    t,
                    press(speed, clear),
                    {foam(speed, left.clear), foam(speed, right.clear)}};
    const auto away = [&now](const Point &p) {
        return std::hypot(p.cx() - now.cx(), p.cy() - now.cy());
    };
    // Taken elsewhere, or not told for a while: the old trail is not joined to the new one.
    if (!points_.empty() && (t < last_ || t - last_ > 0.5 || away(points_[0]) > 30))
        points_.clear();
    last_ = t;
    while (!points_.empty() && t - points_.back().t > kLife)
        points_.pop_back();
    if (points_.size() > 1 &&
        (away(points_[1]) < kGap || !(now.any() || points_[0].any() || points_[1].any())))
        points_[0] = now;
    else
        points_.insert(points_.begin(), now);
    if (int(points_.size()) >= kMost) // and one ahead of the bird
        points_.pop_back();
}

std::vector<Wake::Point> Wake::drawn() const {
    for (const Point &p : points_) {
        const Point &now = points_[0];
        const double x = now.cx() - p.cx(), y = now.cy() - p.cy(), way = std::hypot(x, y);
        if (way < 1)
            continue;
        Point ahead = now;
        for (int s = 0; s < 2; ++s) {
            ahead.x[s] += x / way * kLead;
            ahead.y[s] += y / way * kLead;
            ahead.foam[s] = 0;
        }
        ahead.t += (now.t - p.t) / way * kLead;
        std::vector<Point> out{ahead};
        out.insert(out.end(), points_.begin(), points_.end());
        return out;
    }
    return {};
}

std::vector<Wake::Circle> Wake::groups() const {
    std::vector<Circle> out;
    const std::vector<Point> points = drawn();
    for (std::size_t first = 0; first + 1 < points.size(); first += kGroup) {
        const std::size_t end = std::min(first + kGroup + 1, points.size());
        double lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9};
        bool any = false;
        for (std::size_t i = first; i < end; ++i) {
            const Point &p = points[i];
            any = any || p.any();
            for (int s = 0; s < 2; ++s) {
                lo[0] = std::min(lo[0], p.x[s]);
                hi[0] = std::max(hi[0], p.x[s]);
                lo[1] = std::min(lo[1], p.y[s]);
                hi[1] = std::max(hi[1], p.y[s]);
            }
        }
        // The ripples reach some 4 m from the middle at most: see WAKE in sea.py.
        const double r = std::hypot(hi[0] - lo[0], hi[1] - lo[1]) / 2 + 4;
        out.push_back({(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, any ? r : 0});
    }
    return out;
}

double vapour(double airspeed, double load, const Weather &w) {
    const double pull = smooth(4.2, 6.2, load) * smooth(24, 34, airspeed);
    const double damp = std::max({w.rain, 0.6 * w.cloud, smooth(30000, 2000, w.visibility_m)});
    return pull * (0.4 + 0.6 * std::min(damp, 1.0));
}

} // namespace arela
