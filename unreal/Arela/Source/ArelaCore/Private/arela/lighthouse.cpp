#include "arela/lighthouse.h"

#include <algorithm>
#include <cmath>

namespace arela {

double Built::height(double x, double y) const {
    const double ground = under.height(x, y);
    if (!made)
        return ground;
    double top = made->top(x, y);
    if (std::hypot(x - near.x, y - near.y) < 0.5) // rough stones do not hide the perch
        top = std::min(top, near.z);
    return std::max(ground, top);
}

double Built::land(double x, double y) const {
    const double ground = under.height(x, y);
    if (!made)
        return ground;
    // The edge of a street may stand out over a bank: from under it, it is no ground.
    const double street = made->pavement(x, y, true);
    return street < up + 0.3 ? std::max(ground, street) : ground;
}

} // namespace arela
