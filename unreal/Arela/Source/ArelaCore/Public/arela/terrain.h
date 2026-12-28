#pragma once

#include "arela/vec.h"

namespace arela {

class Solids;

struct Terrain {
    virtual ~Terrain() = default;
    // Where feet can stand: the land with all that is on it.
    virtual double height(double x, double y) const = 0;
    // The land alone, with the streets that lie on it. What is built on it is met as solids().
    virtual double land(double x, double y) const { return height(x, y); }
    virtual const Solids *solids() const { return nullptr; }
    // A narrow place made for landing on it, where the feet go. The bird prefers it.
    virtual const Vec3 *perch() const { return nullptr; }
};

} // namespace arela
