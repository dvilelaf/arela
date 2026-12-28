#pragma once
namespace arela {
// The one weather state shared by flight, picture, sea and sound.
// "from" directions are compass degrees: 0 = north, 90 = east.
struct Weather {
    double wind_from_deg, wind_mps, gust_mps; // wind at 10 m; gusts reach +-gust_mps
    double swell_from_deg, swell_hs_m, swell_tp_s;
    double windsea_hs_m;              // travels with the wind
    double visibility_m, cloud, rain; // cloud and rain in 0..1
};
namespace weather {
Weather clearing();
Weather storm();
Weather calm();
Weather nordes();
Weather fog();
} // namespace weather
// s = 0 gives a, s = 1 gives b; directions turn the short way.
Weather lerp(const Weather &a, const Weather &b, double s);
} // namespace arela
