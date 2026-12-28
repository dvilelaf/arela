#pragma once

namespace arela {

struct Sea {
    virtual ~Sea() = default;
    virtual double height(double x, double y, double t) const = 0;
};

} // namespace arela
