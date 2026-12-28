#include "arela/solids.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace arela {

namespace {

constexpr char Magic[8] = {'S', 'O', 'L', 'I', 'D', 'S', '0', '2'};

constexpr double Tile = 4; // m

std::int64_t tile(double v) { return std::int64_t(std::floor(v / Tile)) + (1 << 20); }

std::uint64_t key(std::int64_t x, std::int64_t y) {
    return std::uint64_t(y) << 32 | std::uint64_t(x);
}

} // namespace

std::size_t Solids::bytes() const {
    sort();
    return parts.size() * sizeof(Part) + points.size() * sizeof(Point) +
           slopes.size() * sizeof(Slope) + 4 * (starts.size() + inside.size()) +
           faces.size() * sizeof(Face) + 8 * tiles.size() + 4 * (firsts.size() + touching.size());
}

void Solids::pave(const Vec3 (&corners)[4], bool over) {
    Face f{float(corners[0].x), float(corners[0].y), float(corners[0].z), {}, {}, {}, over};
    const auto mm = [](double to, float from) {
        return std::int16_t(std::lround(1000 * (to - from)));
    };
    for (int i = 0; i < 3; ++i) {
        f.dx[i] = mm(corners[i + 1].x, f.x);
        f.dy[i] = mm(corners[i + 1].y, f.y);
        f.dz[i] = mm(corners[i + 1].z, f.z);
    }
    faces.push_back(f);
    sorted = false;
}

void Solids::add(const std::vector<Vec3> &plan, double low, const std::vector<Slope> &roof) {
    add(plan, low, roof, 0, 0);
}

void Solids::add(const std::vector<Vec3> &plan, double low, const std::vector<Slope> &roof,
                 double share, double away) {
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, high = -1e9;
    for (const Vec3 &v : plan) {
        x0 = std::min(x0, v.x), x1 = std::max(x1, v.x);
        y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
    }
    const Vec3 &first = plan.front();
    // Its slopes count from the first corner; here, from the corner of the box.
    for (Slope s : roof) {
        s.c += float(s.a * (x0 - first.x) + s.b * (y0 - first.y));
        slopes.push_back(s);
    }
    for (const Vec3 &v : plan) {
        points.push_back({float(v.x - x0), float(v.y - y0)});
        double least = 1e9;
        for (const Slope &s : roof)
            least = std::min(least, s.a * (v.x - first.x) + s.b * (v.y - first.y) + s.c);
        high = std::max(high, least);
    }
    // A roof may be higher in its middle: the slopes at the middle of the box, as far as it goes.
    double most = 1e9;
    for (const Slope &s : roof) {
        const double span = std::fabs(s.a) * (x1 - x0) + std::fabs(s.b) * (y1 - y0);
        most = std::min(most, s.a * ((x0 + x1) / 2 - first.x) + s.b * ((y0 + y1) / 2 - first.y) +
                                  s.c + span / 2);
    }
    high = std::max(high, most) + std::max(share * away, 0.0);
    parts.push_back({float(x0), float(y0), float(x1), float(y1), float(low), float(high),
                     float(share), float(away), std::uint32_t(points.size() - plan.size()),
                     std::uint32_t(slopes.size() - roof.size()), std::uint16_t(plan.size()),
                     std::uint16_t(roof.size())});
    sorted = false;
}

bool Solids::load(const std::string &path) {
    *this = {};
    const std::unique_ptr<std::FILE, int (*)(std::FILE *)> file(std::fopen(path.c_str(), "rb"),
                                                                std::fclose);
    if (!file)
        return false;
    char magic[8];
    std::uint32_t count = 0;
    bool ok = std::fread(magic, 8, 1, file.get()) == 1 && std::equal(magic, magic + 8, Magic) &&
              std::fread(&count, 4, 1, file.get()) == 1;
    std::vector<Vec3> plan;
    std::vector<Slope> roof;
    for (std::uint32_t i = 0; ok && i < count; ++i) {
        std::uint16_t sizes[2]; // corners and slopes
        float head[3];          // low, share, away
        ok = std::fread(sizes, 2, 2, file.get()) == 2 && std::fread(head, 4, 3, file.get()) == 3 &&
             sizes[0] > 2 && sizes[1] > 0;
        plan.resize(sizes[0]);
        roof.resize(sizes[1]);
        for (Vec3 &v : plan) {
            float at[2];
            ok = ok && std::fread(at, 4, 2, file.get()) == 2;
            v = {at[0], at[1], 0};
        }
        ok = ok && std::fread(roof.data(), sizeof(Slope), roof.size(), file.get()) == roof.size();
        if (ok)
            add(plan, head[0], roof, head[1], head[2]);
    }
    static_assert(sizeof(Face) == 32);
    ok = ok && std::fread(&count, 4, 1, file.get()) == 1 && count < 10'000'000;
    if (ok) {
        faces.resize(count);
        ok = std::fread(faces.data(), sizeof(Face), count, file.get()) == count;
    }
    if (!ok)
        *this = {};
    sort();
    return ok;
}

void Solids::sort() const {
    if (sorted)
        return;
    sorted = true;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> pairs;
    for (std::uint32_t i = 0; i < faces.size(); ++i) {
        const Face &f = faces[i];
        const auto [x0, x1] = std::minmax({0, int(f.dx[0]), int(f.dx[1]), int(f.dx[2])});
        const auto [y0, y1] = std::minmax({0, int(f.dy[0]), int(f.dy[1]), int(f.dy[2])});
        for (std::int64_t y = tile(f.y + y0 / 1e3); y <= tile(f.y + y1 / 1e3); ++y)
            for (std::int64_t x = tile(f.x + x0 / 1e3); x <= tile(f.x + x1 / 1e3); ++x)
                pairs.emplace_back(key(x, y), i);
    }
    std::sort(pairs.begin(), pairs.end());
    tiles.clear();
    firsts.clear();
    touching.clear();
    touching.reserve(pairs.size());
    for (const auto &[at, face] : pairs) {
        if (tiles.empty() || tiles.back() != at) {
            tiles.push_back(at);
            firsts.push_back(std::uint32_t(touching.size()));
        }
        touching.push_back(face);
    }
    firsts.push_back(std::uint32_t(touching.size()));
    starts.assign(2, 0);
    inside.clear();
    wide = tall = 1;
    if (parts.empty())
        return;
    const auto cell = [](double v) { return int(std::floor(v / Cell)); };
    int east = -1000000, north = -1000000;
    west = south = 1000000;
    for (const Part &p : parts) {
        west = std::min(west, cell(p.west)), south = std::min(south, cell(p.south));
        east = std::max(east, cell(p.east)), north = std::max(north, cell(p.north));
    }
    wide = east - west + 1;
    tall = north - south + 1;
    starts.assign(std::size_t(wide) * tall + 1, 0);
    for (int pass = 0; pass < 2; ++pass) {
        for (std::uint32_t i = 0; i < parts.size(); ++i) {
            const Part &p = parts[i];
            for (int y = cell(p.south); y <= cell(p.north); ++y)
                for (int x = cell(p.west); x <= cell(p.east); ++x) {
                    std::uint32_t &at = starts[std::size_t(y - south) * wide + (x - west)];
                    if (pass)
                        inside[--at] = i;
                    else
                        ++at;
                }
        }
        if (!pass) { // every cell first knows where it ends
            for (std::size_t i = 1; i < starts.size(); ++i)
                starts[i] += starts[i - 1];
            inside.resize(starts.back());
        }
    }
    // The highest first: under it, the rest of a pile of slabs need not be looked at.
    for (std::size_t i = 0; i + 1 < starts.size(); ++i)
        std::sort(inside.begin() + starts[i], inside.begin() + starts[i + 1],
                  [&](std::uint32_t a, std::uint32_t b) {
                      return parts[a].high != parts[b].high ? parts[a].high > parts[b].high : a < b;
                  });
}

template <class F> void Solids::around(double x, double y, double reach, F &&visit) const {
    sort();
    const int x0 = std::max(int(std::floor((x - reach) / Cell)) - west, 0),
              x1 = std::min(int(std::floor((x + reach) / Cell)) - west, wide - 1),
              y0 = std::max(int(std::floor((y - reach) / Cell)) - south, 0),
              y1 = std::min(int(std::floor((y + reach) / Cell)) - south, tall - 1);
    for (int r = y0; r <= y1; ++r)
        for (int c = x0; c <= x1; ++c) {
            const std::size_t i = std::size_t(r) * wide + c;
            for (std::uint32_t k = starts[i]; k < starts[i + 1]; ++k)
                visit(parts[inside[k]]);
        }
}

// Metres to the plan, less than 0 inside, and the point of its rim that is nearest. All from the
// corner of the box.
double Solids::rim(const Part &p, double x, double y, double &ox, double &oy) const {
    const Point *ring = &points[p.corner];
    double best = 1e18;
    bool in = false;
    for (int i = 0, j = p.corners - 1; i < p.corners; j = i++) {
        const double ax = ring[j].x, ay = ring[j].y, bx = ring[i].x - ax, by = ring[i].y - ay;
        const double px = x - ax, py = y - ay, long2 = bx * bx + by * by;
        const double t = long2 > 0 ? std::clamp((px * bx + py * by) / long2, 0.0, 1.0) : 0;
        const double dx = px - t * bx, dy = py - t * by, d2 = dx * dx + dy * dy;
        if (d2 < best) {
            best = d2;
            ox = ax + t * bx;
            oy = ay + t * by;
        }
        if ((ring[i].y > y) != (ring[j].y > y) && x < ax + (y - ay) * bx / by)
            in = !in;
    }
    return in ? -std::sqrt(best) : std::sqrt(best);
}

// Height of the roof at a point of the plan, in metres from the rim.
double Solids::roof(const Part &p, double x, double y, double in, Vec3 &normal) const {
    const Slope *low = nullptr;
    double z = 1e9;
    for (int i = 0; i < p.slopes; ++i) {
        const Slope &s = slopes[p.slope + i];
        if (const double at = s.a * x + s.b * y + s.c; at < z) {
            z = at;
            low = &s;
        }
    }
    normal = normalized(Vec3{-low->a, -low->b, 1});
    return z + p.share * std::min(in, double(p.away));
}

double Solids::pavement(double x, double y, bool laidOnly) const {
    sort();
    double best = kNone;
    const std::uint64_t here = key(tile(x), tile(y));
    const auto at = std::lower_bound(tiles.begin(), tiles.end(), here);
    if (at == tiles.end() || *at != here)
        return best;
    const std::size_t cell = std::size_t(at - tiles.begin());
    for (std::uint32_t k = firsts[cell]; k < firsts[cell + 1]; ++k) {
        const Face &f = faces[touching[k]];
        if (laidOnly && f.over)
            continue;
        const double px = 1000 * (x - f.x), py = 1000 * (y - f.y);
        for (int i = 0; i < 2; ++i) {
            const double ax = f.dx[i], ay = f.dy[i], bx = f.dx[i + 1], by = f.dy[i + 1];
            const double all = ax * by - ay * bx;
            if (all <= 0)
                continue;
            const double u = (px * by - py * bx) / all, v = (ax * py - ay * px) / all;
            constexpr double Seam = -2e-3; // no gaps between two of them
            if (u >= Seam && v >= Seam && u + v <= 1 - Seam)
                best = std::max(best, f.z + (u * f.dz[i] + v * f.dz[i + 1]) / 1000);
        }
    }
    return best;
}

double Solids::top(double x, double y) const {
    double best = pavement(x, y, false);
    around(x, y, 0, [&](const Part &p) {
        if (x < p.west || x > p.east || y < p.south || y > p.north || p.high <= best)
            return;
        double ox, oy;
        Vec3 n;
        const double d = rim(p, x - p.west, y - p.south, ox, oy);
        if (d <= 0)
            best = std::max(best, roof(p, x - p.west, y - p.south, -d, n));
    });
    return best;
}

Solids::Near Solids::nearest(const Vec3 &q, double reach) const {
    Near best{reach, {0, 0, 1}};
    const auto box = [&](const Part &p) { // square of the metres to it
        const double bx = std::max({p.west - q.x, q.x - p.east, 0.0}),
                     by = std::max({p.south - q.y, q.y - p.north, 0.0}),
                     bz = std::max({p.low - q.z, q.z - p.high, 0.0});
        return bx * bx + by * by + bz * bz;
    };
    // The one with the nearest box goes first: after it, most of the others are too far.
    const Part *first = nullptr;
    double close = reach * reach;
    around(q.x, q.y, reach, [&](const Part &p) {
        if (const double d = box(p); d < close) {
            close = d;
            first = &p;
        }
    });
    const auto look = [&](const Part &p) {
        const double x = q.x - p.west, y = q.y - p.south;
        double ox, oy;
        const double d = rim(p, x, y, ox, oy);
        Vec3 up;
        const double z = d > 0 ? roof(p, ox, oy, 0, up) : roof(p, x, y, -d, up);
        const double over = q.z - z, under = p.low - q.z;
        Near here;
        if (d > 0) {
            const double v = std::max({over, under, 0.0});
            here.distance = std::sqrt(d * d + v * v);
            here.normal = normalized(Vec3{x - ox, y - oy,
                                          over > 0    ? over
                                          : under > 0 ? -under
                                                      : 0.0});
        } else if (over >= 0)
            here = {over, up};
        else if (under >= 0)
            here = {under, {0, 0, -1}};
        else if (d > over && d > under) // inside, and a wall is the nearest way out
            here = {d, normalized(Vec3{ox - x, oy - y, 0})};
        else
            here = over > under ? Near{over, up} : Near{under, {0, 0, -1}};
        if (here.distance < best.distance)
            best = here;
    };
    if (!first)
        return best;
    look(*first);
    around(q.x, q.y, reach, [&](const Part &p) {
        const double d = box(p);
        if (&p != first && (best.distance > 0 ? d < best.distance * best.distance : d <= 0))
            look(p);
    });
    return best;
}

double Solids::sweep(const Vec3 &from, const Vec3 &way, double reach, double radius) const {
    constexpr double Look = 12;
    double t = 0;
    for (int i = 0; i < 64 && t < reach; ++i) {
        const Near n = nearest(from + way * t, std::min(Look, reach - t + radius + 0.1));
        const double gap = n.distance - radius;
        if (gap < 0.02 && dot(way, n.normal) < 0)
            return t;
        t += std::max(gap, 0.05);
    }
    return std::min(t, reach);
}

Vec3 Solids::slide(const Vec3 &from, const Vec3 &to, double radius,
                   std::vector<Vec3> &normals) const {
    normals.clear();
    const Vec3 way = to - from;
    const double far = length(way);
    if (nearest(from + way * 0.5, far / 2 + radius).distance >= far / 2 + radius)
        return to;
    const int steps = 1 + int(far / (radius * 0.6));
    Vec3 p = from;
    for (int i = 0; i < steps; ++i) {
        const Vec3 was = p;
        p = p + way * (1.0 / steps);
        Near n{};
        for (int k = 0; k < 8; ++k) {
            n = nearest(p, radius + 0.01);
            if (n.distance >= radius - 1e-4)
                break;
            normals.push_back(n.normal);
            p = p + n.normal * (radius - n.distance);
        }
        // A corner too narrow for it: it stays where there was room. If there was none, up.
        if (n.distance < radius * 0.5) {
            p = was;
            if (nearest(p, radius).distance < radius * 0.25)
                p.z = std::max(p.z, top(p.x, p.y) + radius);
            normals.push_back({0, 0, 1});
        }
    }
    return p;
}

Vec3 Boom::step(const Solids *solids, const Vec3 &from, const Vec3 &arm, double seconds) {
    constexpr double Lens = 0.3;  // m kept free round it
    constexpr double Early = 3.5; // m/radian: how soon it gives way to a wall at its side
    constexpr double Late = 0.5;  // m/s: and to one that comes
    const Vec3 going = (from - last) * (1 / std::max(seconds, 1e-3));
    const double moved = length(going); // m/s; more than a bird can: it was put elsewhere
    last = from;
    const double far = length(arm);
    if (!solids || far < 0.1) {
        share += (1 - share) * (1 - std::exp(-seconds / 0.7));
        return from + arm * share;
    }
    const Vec3 way = arm * (1 / far);
    const Vec3 side = normalized(Vec3{way.y, -way.x, 1e-9}), up = cross(side, way);
    const double room = solids->sweep(from, way, far, Lens);
    double wanted = room;
    for (double angle : {0.12, 0.28, 0.5})
        for (const Vec3 &to : {side, side * -1, up, up * -1}) {
            const Vec3 ray = way * std::cos(angle) + to * std::sin(angle);
            const double spare = Early * angle;
            if (spare < wanted)
                wanted = std::min(wanted, spare + solids->sweep(from, ray, far, Lens));
        }
    // And to the one that will be there in an instant, where the bird is going.
    for (double ahead : {0.1, 0.2, 0.3}) {
        const Vec3 there = from + going * ahead;
        if (moved < 100 && solids->nearest(there, Lens).distance > Lens - 0.01)
            wanted = std::min(wanted, Late * ahead + solids->sweep(there, way, far, Lens));
    }
    const double to = wanted / far;
    share += (to - share) * (1 - std::exp(-seconds / (to < share ? 0.1 : 0.7)));
    // A corner that comes between them may hide the bird for an instant, but the lens goes round
    // it and never into it.
    Vec3 at = from + way * (far * share);
    for (int i = 0; i < 6; ++i) {
        const Solids::Near n = solids->nearest(at, Lens);
        if (n.distance >= Lens - 0.001)
            return at;
        at = at + n.normal * (Lens - n.distance);
    }
    if (solids->nearest(at, Lens).distance > 0.1)
        return at;
    share = std::min(share, room / far);
    return from + way * (far * share);
}

} // namespace arela
