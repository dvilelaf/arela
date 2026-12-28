#include "arela/wake.h"
#include "check.h"

#include <cmath>

using namespace arela;

namespace {

// Flies north at a speed for some seconds, its middle and its left tip at these heights.
void fly(Wake &w, double &t, double &y, double seconds, double speed, double clear, double tip) {
    for (const double end = t + seconds; t < end; t += 1.0 / 60) {
        y += speed / 60;
        w.step(t, {-0.9, y, tip}, {0.9, y, clear}, clear, speed);
    }
}

bool nothing(const Wake &w) {
    for (const Wake::Circle &c : w.groups())
        if (c.r > 0)
            return false;
    return true;
}

} // namespace

int main() {
    // Fast and low it shows, more the faster and the lower; high or slow, nothing.
    CHECK(Wake::press(40, 2) > 0.3 && Wake::press(40, 1) > Wake::press(40, 2));
    CHECK(Wake::press(40, 1) > Wake::press(28, 1) && Wake::press(28, 1) > 0.1);
    CHECK(Wake::press(40, 3.5) == 0 && Wake::press(15, 0.5) == 0);
    CHECK(Wake::foam(40, 0) == 1 && Wake::foam(40, 0.6) == 0 && Wake::foam(10, 0) == 0);

    Wake w;
    double t = 0, y = 0;
    fly(w, t, y, 3, 40, 20, 20);
    CHECK(nothing(w));
    CHECK(w.points().size() < 4);

    // Down to the water: the trail begins there, not where it flew high, and goes with the bird.
    const double from = y;
    fly(w, t, y, 3, 40, 1, 0.05);
    CHECK(w.points()[0].cy() == y && w.points()[0].press > 0.5);
    double first = y;
    for (const Wake::Point &p : w.points())
        if (p.any()) {
            first = p.cy();
            CHECK(p.foam[0] > 0.9 && p.foam[1] == 0);
        }
    CHECK(std::fabs(first - from) < 2 * Wake::kGap);
    CHECK(int(w.drawn().size()) <= Wake::kMost);
    // The ripples open from a place ahead on the course, so that no round end is seen under it.
    const Wake::Point apex = w.drawn()[0];
    CHECK(std::fabs(apex.cy() - y - Wake::kLead) < 1e-6 && std::fabs(apex.cx()) < 1e-9);
    CHECK(apex.t > w.points()[0].t && apex.press > 0.5 && apex.foam[0] == 0);
    // The points are close enough, and each segment is in the circle of its group.
    const auto groups = w.groups();
    for (std::size_t i = 0; i + 1 < w.drawn().size(); ++i) {
        const Wake::Point a = w.drawn()[i], b = w.drawn()[i + 1];
        if (!a.any() && !b.any())
            continue;
        CHECK(std::hypot(a.cx() - b.cx(), a.cy() - b.cy()) < 2 * Wake::kGap);
        const Wake::Circle &c = groups[i / Wake::kGroup];
        for (const Wake::Point &p : {a, b})
            CHECK(std::hypot(p.x[0] - c.x, p.y[0] - c.y) < c.r - 3.9);
    }

    // The top speed too fits in the buffer for as long as foam is to be seen.
    fly(w, t, y, 5, 60, 1, 0.05);
    CHECK(t - w.points().back().t > 2.5);

    // Up again: nothing new, and the old goes away.
    fly(w, t, y, 1, 40, 20, 20);
    CHECK(!nothing(w) && !w.points()[0].any());
    fly(w, t, y, 4, 40, 20, 20);
    CHECK(nothing(w));

    // Taken back to another place, no line joins the two.
    fly(w, t, y, 1, 40, 1, 0.05);
    y -= 500;
    fly(w, t, y, 0.1, 40, 1, 0.05);
    for (const Wake::Point &p : w.points())
        CHECK(std::fabs(p.cy() - y) < 10);

    // In the air: only in the hardest pull, never for speed alone, and more when it is damp.
    const Weather dry = weather::nordes(), damp = weather::storm();
    CHECK(vapour(90, 1, damp) == 0 && vapour(90, 4, damp) == 0 && vapour(18, 6, damp) == 0);
    CHECK(vapour(60, 6.5, dry) > 0.3 && vapour(60, 6.5, damp) > 1.5 * vapour(60, 6.5, dry));
    CHECK(vapour(40, 6.2, damp) > 0.8);
    return check_result();
}
