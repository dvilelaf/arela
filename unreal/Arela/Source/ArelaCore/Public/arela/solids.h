#pragma once

#include "arela/vec.h"

#include <cstdint>
#include <string>
#include <vector>

namespace arela {

// What people have built, as the bird and the camera meet it: upright walls over exact plans, with
// their roofs. Made by tools/rock/solids.py from what builds the houses. It is one field of
// distances, so that nothing catches where two houses meet.
class Solids {
  public:
    static constexpr double kNone = -1e6;

    struct Slope { // z = a x + b y + c, from the first corner of the plan
        float a, b, c;
    };
    struct Near {
        double distance; // m, less than 0 inside
        Vec3 normal;     // the way out
    };

    // On failure returns false and stays empty.
    bool load(const std::string &path);
    // A closed plan, walls from low up, and the roof: the lowest of its slopes at every point.
    void add(const std::vector<Vec3> &plan, double low, const std::vector<Slope> &roof);
    // From the rim inwards it also climbs, share metres for each one, until away metres.
    void add(const std::vector<Vec3> &plan, double low, const std::vector<Slope> &roof,
             double share, double away);
    // A piece of a street, a quay or the deck of a bridge as it is drawn: the triangles 0 1 2 and
    // 0 2 3. over: it hangs over air or a solid; else it lies on the ground.
    void pave(const Vec3 (&corners)[4], bool over);
    std::size_t count() const { return parts.size(); }
    std::size_t paved() const { return faces.size(); }
    std::size_t bytes() const;

    // The highest roof or pavement over a point of the plan, or kNone.
    double top(double x, double y) const;
    // The highest pavement, or only of what lies on the ground.
    double pavement(double x, double y, bool laidOnly) const;
    // The nearest surface, if it is not farther than reach. Else its distance is reach.
    Near nearest(const Vec3 &p, double reach) const;
    // How far a ball gets from a place along a unit vector, at most reach.
    double sweep(const Vec3 &from, const Vec3 &way, double reach, double radius) const;
    // Where a ball ends that is moved from a free place: it slides along what it meets. normals:
    // of what it met.
    Vec3 slide(const Vec3 &from, const Vec3 &to, double radius, std::vector<Vec3> &normals) const;

  private:
    static constexpr double Cell = 16;
    struct Part {
        float west, south, east, north, low, high; // its box
        float share, away;
        std::uint32_t corner, slope;
        std::uint16_t corners, slopes;
    };
    struct Point {
        float x, y;
    };
    std::vector<Part> parts;
    std::vector<Point> points; // from the south-west of the box of their part
    std::vector<Slope> slopes;
    // The parts that touch every cell of the plan.
    mutable std::vector<std::uint32_t> starts, inside;
    mutable int west = 0, south = 0, wide = 0, tall = 0;
    mutable bool sorted = true;

    struct Face {
        float x, y, z;                    // the first corner
        std::int16_t dx[3], dy[3], dz[3]; // mm, to the others
        std::int16_t over;
    };
    std::vector<Face> faces;
    // The small cells with faces, in order, and the faces that touch each one.
    mutable std::vector<std::uint64_t> tiles;
    mutable std::vector<std::uint32_t> firsts, touching;

    void sort() const;
    double rim(const Part &p, double x, double y, double &ox, double &oy) const;
    double roof(const Part &p, double x, double y, double in, Vec3 &normal) const;
    template <class F> void around(double x, double y, double reach, F &&visit) const;
};

// The camera on its arm behind the bird. Before a wall gets in its way it already comes nearer, and
// it goes back slowly, so that a street full of corners does not shake it.
class Boom {
  public:
    // Where the lens goes, that was asked to be at from + arm. from: the bird.
    Vec3 step(const Solids *solids, const Vec3 &from, const Vec3 &arm, double seconds);

  private:
    double share = 1;
    Vec3 last{1e9, 0, 0};
};

} // namespace arela
