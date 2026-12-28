#pragma once
#include "arela/vec.h"

namespace arela {

// Where the sea shows the bird mirrored. The camera flies just over the bird, so from 2 m over the
// water the true reflection is already below the picture. While it fits, this is the true one.
// After that it stays under the bird, by the edge of the picture, as far away as the true one would
// be.
struct Mirror {
    Vec3 shift; // m, from the bird to the one whose reflection is seen
    double stretch =
        1; // how much more than its own the waves bend and blur it, as if from the true height
    double strength = 0; // 0..1
};
// lowest: angle under the horizon, rad, of the lowest place in the picture where it fits.
Mirror mirror(const Vec3 &camera, const Vec3 &bird, double sea, double lowest);

} // namespace arela
