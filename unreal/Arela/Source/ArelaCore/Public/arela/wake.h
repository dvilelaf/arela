#pragma once
#include "arela/weather.h"
#include <vector>

namespace arela {

// What a fast bird leaves on the water close under it, for the material of the sea: ripples where
// its wings press the air down, and a line of foam from each wing tip that skims. The places are
// those where the water rests, so the waves carry the trail with them.
class Wake {
  public:
    static constexpr int kMost = 96, kGroup = 8; // points, and segments that share a circle
    static constexpr double kLife = 4;           // s, the longest that anything lasts
    static constexpr double kLead = 1.6;         // m, how far ahead of the bird the ripples begin
    static constexpr double kGap = 3;            // m, the most between points

    struct Tip {
        double x, y;  // m, where the water under it rests
        double clear; // m over the water
    };
    struct Point {
        double x[2], y[2]; // under the left tip and the right one
        double t;
        double press;   // 0..1
        double foam[2]; // 0..1
        bool any() const { return press > 0 || foam[0] > 0 || foam[1] > 0; }
        double cx() const { return (x[0] + x[1]) / 2; }
        double cy() const { return (y[0] + y[1]) / 2; }
    };
    struct Circle {
        double x, y, r;
    };

    // Speed over the water in m/s; clear: of the body, m.
    void step(double t, const Tip &left, const Tip &right, double clear, double speed);
    void clear() { points_.clear(); }

    // Newest first. The first one goes with the bird.
    const std::vector<Point> &points() const { return points_; }
    // The same after the place kLead ahead of the bird, on its course, where the ripples begin to
    // open: it comes with an age under 0 and no foam. Empty while there is no course.
    std::vector<Point> drawn() const;
    // A circle around the segments of drawn(), kGroup * i to kGroup * i + kGroup - 1 and all that
    // they draw.
    std::vector<Circle> groups() const;

    static double press(double speed, double clear);
    static double foam(double speed, double clear);

  private:
    std::vector<Point> points_;
    double last_ = 0;
};

// How much shows, 0..1, of the wisp of vapour behind a wing tip: only in the hardest pull.
double vapour(double airspeed, double load, const Weather &weather);

} // namespace arela
