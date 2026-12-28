#include "arela/weather.h"
#include <cmath>

namespace arela {
namespace weather {
// from, mps, gust, swell from, swell Hs, Tp, wind sea Hs, visibility, cloud, rain.
// Total Hs = sqrt(swell^2 + windsea^2): 3.5 m clearing, 6 m storm.
Weather clearing() { return {315, 7, 1.5, 315, 3.354, 13, 1.0, 30000, 0.45, 0.05}; }
Weather storm() { return {315, 15.5, 5, 310, 4.8, 14, 3.6, 4000, 0.95, 0.8}; }
Weather calm() { return {270, 2, 0.4, 310, 0.8, 10, 0.1, 15000, 0.25, 0}; }
Weather nordes() { return {45, 8, 1.5, 315, 1.2, 9, 1.2, 40000, 0.1, 0}; }
Weather fog() { return {270, 2.5, 0.3, 300, 1.2, 11, 0.2, 250, 0.7, 0}; }
} // namespace weather

Weather lerp(const Weather &a, const Weather &b, double s) {
    auto mix = [s](double u, double v) { return u + (v - u) * s; };
    auto turn = [s](double u, double v) {
        double deg = std::fmod(u + std::remainder(v - u, 360.0) * s, 360.0);
        return deg < 0 ? deg + 360 : deg;
    };
    return {turn(a.wind_from_deg, b.wind_from_deg),
            mix(a.wind_mps, b.wind_mps),
            mix(a.gust_mps, b.gust_mps),
            turn(a.swell_from_deg, b.swell_from_deg),
            mix(a.swell_hs_m, b.swell_hs_m),
            mix(a.swell_tp_s, b.swell_tp_s),
            mix(a.windsea_hs_m, b.windsea_hs_m),
            mix(a.visibility_m, b.visibility_m),
            mix(a.cloud, b.cloud),
            mix(a.rain, b.rain)};
}
} // namespace arela
