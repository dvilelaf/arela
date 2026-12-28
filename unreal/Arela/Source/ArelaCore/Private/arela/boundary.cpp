#include "arela/boundary.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace arela {
namespace {

// The shoreline from Vilarrube by Cedeira, San Andres, Herbeira and O Limo to Ortegal, local metres
// (east, north): the official line as in the coast_16m raster, simplified to 150 m.
constexpr double Shore[][2] = {
    {-12408, -12248}, {-12136, -12104}, {-12024, -11480}, {-10728, -11672}, {-10552, -11304},
    {-10856, -10504}, {-11576, -10728}, {-11864, -10504}, {-12104, -10792}, {-12472, -10456},
    {-12200, -10280}, {-12440, -9512},  {-12264, -9416},  {-12392, -9032},  {-12136, -8872},
    {-12472, -8104},  {-12232, -7880},  {-11784, -7912},  {-11880, -6568},  {-11560, -6264},
    {-11592, -5608},  {-11128, -5480},  {-10232, -4488},  {-10024, -4808},  {-9576, -4472},
    {-9080, -4440},   {-8488, -4952},   {-8280, -4680},   {-7768, -4632},   {-7000, -5400},
    {-6584, -5432},   {-2568, -2712},   {-2248, -2184},   {-2504, -1304},   {-1992, -1160},
    {-808, -1480},    {-344, -1144},    {1192, 1768},     {1576, 1368},     {2344, 1176},
    {3432, 1560},     {3928, 2152}};
constexpr int ShoreSegments = int(std::size(Shore)) - 1;
// How far from the nearest stretch another one still counts for the direction home.
constexpr double ShoreBlend = 500;

// From p to the nearest point of segment i.
Vec3 toShore(const Vec3 &p, int i) {
    const Vec3 a{Shore[i][0], Shore[i][1], 0}, ab = Vec3{Shore[i + 1][0], Shore[i + 1][1], 0} - a;
    const Vec3 flat{p.x, p.y, 0};
    const double k = std::clamp(dot(flat - a, ab) / dot(ab, ab), 0.0, 1.0);
    return a + ab * k - flat;
}

} // namespace

double BoundaryWind::coastDistance(const Vec3 &p) {
    double nearest = length(toShore(p, 0));
    for (int i = 1; i < ShoreSegments; ++i)
        nearest = std::min(nearest, length(toShore(p, i)));
    return nearest;
}

double BoundaryWind::strength(const Vec3 &p) const {
    const double k = std::clamp((coastDistance(p) - playable) / ramp, 0.0, 1.0);
    return k * k * (3 - 2 * k);
}

Vec3 BoundaryWind::inward(const Vec3 &p) const {
    const double nearest = coastDistance(p);
    Vec3 sum{0, 0, 0};
    double total = 0;
    // A mean over the near stretches: the nearest point alone would jump from one to another.
    for (int i = 0; i < ShoreSegments; ++i) {
        const Vec3 to = toShore(p, i);
        const double weight = std::exp((nearest - length(to)) / ShoreBlend);
        sum = sum + normalized(to) * weight;
        total += weight;
    }
    return sum * (1 / total);
}

Vec3 BoundaryWind::at(const Vec3 &p, double t) const {
    const Vec3 wind = base.at(p, t);
    const double s = strength(p);
    if (s <= 0)
        return wind;
    const double wave = 0.6 * std::sin(0.9 * t + p.x / 300) + 0.4 * std::sin(2.2 * t + p.y / 170);
    return wind + inward(p) * (speed * s * (1 + gust * s * wave));
}

FlightInput BoundaryWind::turnBack(const FlightInput &in, const BirdState &state,
                                   const FlightParams &params) const {
    const double s = strength(state.pos);
    if (s <= 0)
        return in;
    const double share = std::min(1.0, 3 * s);
    FlightInput out = in;
    out.roll += (steerToward(state, inward(state.pos), params).roll - in.roll) * share;
    return out;
}

} // namespace arela
