#pragma once

#include "arela/vec.h"

namespace arela {

struct Wind {
    virtual ~Wind() = default;
    virtual Vec3 at(const Vec3 &p, double t) const = 0;
    // 0..1: a storm, which pushes and tosses the birds. In any other wind they go where they point.
    virtual double gale() const { return 0; }
};

} // namespace arela
