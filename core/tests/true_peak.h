#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// Largest value between samples, by 4x windowed-sinc interpolation.
inline double true_peak(const std::vector<float> &x) {
    constexpr double pi = 3.14159265358979323846;
    double peak = 0;
    double taps[4][16];
    for (int p = 0; p < 4; ++p)
        for (int k = 0; k < 16; ++k) {
            const double t = k - 7 - p / 4.0;
            const double sinc = t == 0 ? 1 : std::sin(pi * t) / (pi * t);
            taps[p][k] = sinc * (0.5 + 0.5 * std::cos(pi * t / 9));
        }
    for (size_t i = 0; i + 32 <= x.size(); i += 2)
        for (size_t c = 0; c < 2; ++c)
            for (int p = 0; p < 4; ++p) {
                double v = 0;
                for (int k = 0; k < 16; ++k)
                    v += taps[p][k] * x[i + c + 2 * k];
                peak = std::max(peak, std::fabs(v));
            }
    return peak;
}
