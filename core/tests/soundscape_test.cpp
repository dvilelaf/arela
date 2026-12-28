#include "arela/soundscape.h"
#include "check.h"
#include "true_peak.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <thread>
#include <vector>

using namespace arela;

static constexpr double rate = 48000;
static constexpr double pi = 3.14159265358979323846;

static SoundInput cruise() {
    SoundInput in;
    in.airspeed = 16;
    in.height_over_sea = 40;
    in.sea_hs = 1.5;
    in.wind_mps = 7;
    return in;
}

// Renders `seconds` after letting the sound settle for one second.
static std::vector<float> play(const SoundInput &in, double seconds = 8, uint32_t seed = 1) {
    Soundscape s(rate, seed);
    s.set(in);
    std::vector<float> out(2 * static_cast<size_t>(rate * (seconds + 1)));
    s.render(out.data(), static_cast<int>(out.size() / 2));
    out.erase(out.begin(), out.begin() + 2 * static_cast<long>(rate));
    return out;
}

static double rms(const std::vector<float> &x) {
    double sum = 0;
    for (float v : x)
        sum += static_cast<double>(v) * v;
    return std::sqrt(sum / static_cast<double>(x.size()));
}

static void fft(std::vector<std::complex<double>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const auto w = std::polar(1.0, -2 * pi / static_cast<double>(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> t = 1;
            for (size_t k = 0; k < len / 2; ++k, t *= w) {
                const auto u = a[i + k], v = a[i + k + len / 2] * t;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

// Average power spectrum of the left channel.
static std::vector<double> spectrum(const std::vector<float> &x) {
    constexpr size_t n = 4096;
    std::vector<double> power(n / 2, 0.0);
    for (size_t start = 0; start + n <= x.size() / 2; start += n / 2) {
        std::vector<std::complex<double>> a(n);
        for (size_t i = 0; i < n; ++i)
            a[i] = x[2 * (start + i)] * (0.5 - 0.5 * std::cos(2 * pi * i / n));
        fft(a);
        for (size_t i = 0; i < n / 2; ++i)
            power[i] += std::norm(a[i]);
    }
    return power;
}

static double share_above(const std::vector<double> &power, double hz) {
    double above = 0, all = 0;
    for (size_t i = 0; i < power.size(); ++i) {
        all += power[i];
        if (i * rate / (2.0 * power.size()) > hz)
            above += power[i];
    }
    return above / all;
}

static double centroid(const std::vector<double> &power) {
    double sum = 0, all = 0;
    for (size_t i = 0; i < power.size(); ++i) {
        sum += power[i] * i * rate / (2.0 * power.size());
        all += power[i];
    }
    return sum / all;
}

static double max_step(const std::vector<float> &x) {
    double step = 0;
    for (size_t i = 2; i < x.size(); ++i)
        step = std::max(step, std::fabs(static_cast<double>(x[i]) - x[i - 2]));
    return step;
}

static SoundInput loudest() {
    SoundInput in;
    in.airspeed = 45;
    in.fold = 1;
    in.load_factor = 4;
    in.height_over_sea = 0;
    in.rock_distance = 1;
    in.sea_hs = 8;
    in.wind_mps = 30;
    in.rain = 1;
    return in;
}

static void speed_is_heard() {
    SoundInput in = cruise();
    double loud = 0, bright = 0;
    for (double v : {12.0, 20.0, 30.0, 40.0}) {
        in.airspeed = v;
        const auto x = play(in);
        CHECK(rms(x) > loud);
        CHECK(centroid(spectrum(x)) > bright);
        loud = rms(x);
        bright = centroid(spectrum(x));
    }
    in.airspeed = 12;
    CHECK(loud > 2 * rms(play(in)));
}

// Speed is told while it grows; what lasts for minutes is quieter.
static void a_steady_wind_steps_back() {
    Soundscape s(rate, 1);
    SoundInput in = cruise();
    std::vector<float> x(2 * 96000);
    const auto next = [&] {
        s.set(in);
        s.render(x.data(), 96000);
        return rms(x);
    };
    for (int i = 0; i < 5; ++i)
        next();
    in.airspeed = 35;
    next();
    const double fresh = next();
    for (int i = 0; i < 20; ++i)
        next();
    double later = 0;
    for (int i = 0; i < 5; ++i)
        later += next() / 5;
    CHECK(fresh > 1.2 * later);
}

static void a_dive_is_heard_over_a_fast_glide() {
    SoundInput in = cruise();
    in.airspeed = 45;
    const auto fast = play(in);
    in.airspeed = 60;
    const auto dive = play(in);
    CHECK(rms(dive) > 1.25 * rms(fast));
    CHECK(centroid(spectrum(dive)) > centroid(spectrum(fast)));
}

static void folding_is_heard() {
    SoundInput in = cruise();
    in.airspeed = 35;
    const auto open = spectrum(play(in));
    in.fold = 1;
    const auto tucked = spectrum(play(in));
    CHECK(share_above(tucked, 1500) > 1.5 * share_above(open, 1500));
}

static void sea_and_rock_are_heard() {
    SoundInput in = cruise();
    in.height_over_sea = 150;
    const auto high = play(in, 20);
    in.height_over_sea = 1;
    const auto low = play(in, 20);
    CHECK(rms(low) > 1.15 * rms(high));
    CHECK(share_above(spectrum(low), 1500) > 1.5 * share_above(spectrum(high), 1500));
    const auto open = play(cruise());
    in = cruise();
    in.rock_distance = 4;
    CHECK(rms(play(in)) > 1.08 * rms(open));
}

// How much the sound repeats itself after a few milliseconds, which is heard as a tube.
static double tube(const SoundInput &in) {
    const auto x = play(in, 20);
    double best = 0, power = 0;
    const size_t frames = x.size() / 2, from = frames / 4;
    for (size_t i = from; i < frames; i += 3)
        power += x[2 * i] * x[2 * i];
    for (size_t lag = 200; lag < 1440; lag += 4) {
        double sum = 0;
        for (size_t i = from + lag; i < frames; i += 3)
            sum += x[2 * i] * x[2 * (i - lag)];
        best = std::max(best, sum / power);
    }
    return best;
}

static void no_tube_at_rest() {
    SoundInput in;
    in.wind_mps = 8;
    in.sea_hs = 2;
    in.airspeed = 8;
    const double open = tube(in);
    in.rock_distance = 1;
    CHECK(tube(in) > open + 0.2);
    in.perched = true;
    CHECK(tube(in) < open + 0.02);
}

struct Step : Terrain { // flat at 10 m; from x = 20 on it rises to 60 m
    double wide = 1;
    double height(double x, double) const override {
        return 10 + 50 * std::clamp((x - 20) / wide, 0.0, 1.0);
    }
};

static void only_walls_echo() {
    Step rock;
    CHECK(std::fabs(wallDistance(rock, {0, 0, 11}) - 20) < 4);
    CHECK(std::fabs(wallDistance(rock, {12, 0, 30}) - 8) < 4);
    CHECK(wallDistance(rock, {0, 0, 70}) == 1e4);    // over everything
    CHECK(wallDistance(rock, {60, 0, 60.5}) == 1e4); // at rest on the top
    CHECK(wallDistance(rock, {-200, 0, 11}) == 1e4); // far
    rock.wide = 200;
    CHECK(wallDistance(rock, {0, 0, 15}) == 1e4); // a hillside is no wall
}

static void water_muffles() {
    SoundInput in = cruise();
    in.rain = 0.5;
    in.height_over_sea = 1;
    const double dry = share_above(spectrum(play(in)), 2000);
    in.underwater = true;
    CHECK(share_above(spectrum(play(in)), 2000) < 0.02 * dry);
}

static void splash_is_heard_once() {
    Soundscape s(rate, 1);
    SoundInput in;
    std::vector<float> x(2 * 4800);
    const auto next = [&] {
        s.set(in);
        s.render(x.data(), 4800);
        return rms(x);
    };
    const double quiet = next();
    in.splash = true;
    in.splash = true;
    s.set(in);
    in.splash = false;
    CHECK(next() > 10 * quiet + 0.02); // not lost although overwritten before the render
    in.splash = true;
    for (int i = 0; i < 40; ++i)
        next();
    CHECK(rms(x) < 0.01); // held true: no new splashes
}

static void never_harsh_or_too_loud() {
    for (const SoundInput &in : {cruise(), loudest()}) {
        const auto x = play(in, 20);
        CHECK(true_peak(x) < std::pow(10.0, -3.0 / 20));
        CHECK(share_above(spectrum(x), 6000) < 0.05);
        double mean[2] = {0, 0};
        for (size_t i = 0; i < x.size(); ++i)
            mean[i % 2] += x[i] / (x.size() / 2.0);
        for (double m : mean)
            CHECK(std::fabs(m) < std::pow(10.0, -50.0 / 20));
    }
    // Long-term loudness holds: 10 s stretches of a steady flight within 2 dB.
    const auto x = play(cruise(), 60);
    double lo = 1, hi = 0;
    for (size_t i = 0; i < 6; ++i) {
        const size_t len = x.size() / 6;
        const double r = rms({x.begin() + i * len, x.begin() + (i + 1) * len});
        lo = std::min(lo, r);
        hi = std::max(hi, r);
    }
    CHECK(hi < 1.26 * lo);
}

static void jumps_make_no_clicks() {
    Soundscape s(rate, 3);
    uint32_t r = 12345;
    const auto uni = [&r] {
        r = r * 1664525u + 1013904223u;
        return r / 4294967296.0;
    };
    std::vector<float> all, x(2 * 400);
    for (int i = 0; i < 2000; ++i) {
        SoundInput in;
        in.airspeed = 45 * uni();
        in.fold = uni();
        in.load_factor = 6 * uni() - 1;
        in.stroke = 2 * uni() - 1;
        in.bank = 6 * uni() - 3;
        in.height_over_sea = uni() < 0.5 ? 3 * uni() : 200 * uni();
        in.rock_distance = uni() < 0.5 ? 10 * uni() : 500 * uni();
        in.sea_hs = 8 * uni();
        in.wind_mps = 30 * uni();
        in.rain = uni();
        in.coast_pan = 2 * uni() - 1;
        in.underwater = uni() < 0.2;
        in.splash = uni() < 0.05;
        if (i % 97 == 0)
            in.airspeed = in.rock_distance = std::numeric_limits<double>::quiet_NaN();
        if (i % 89 == 0)
            in.height_over_sea = std::numeric_limits<double>::infinity();
        s.set(in);
        s.render(x.data(), 400);
        all.insert(all.end(), x.begin(), x.end());
    }
    for (float v : all)
        if (!std::isfinite(v)) {
            CHECK(std::isfinite(v));
            return;
        }
    CHECK(true_peak(all) < std::pow(10.0, -3.0 / 20));
    // No sharper edge than steady full-speed noise already has.
    CHECK(max_step(all) < 1.25 * max_step(play(loudest(), 20)));
    CHECK(max_step(all) < 0.5);
}

static void same_seed_same_sound() {
    const auto a = play(cruise(), 1, 7);
    CHECK(a == play(cruise(), 1, 7));
    CHECK(a != play(cruise(), 1, 8));
    Soundscape s(rate, 7); // whatever the size of the audio callbacks
    s.set(cruise());
    std::vector<float> b(2 * 96000);
    for (size_t done = 0; done < 96000;) {
        const size_t n = std::min<size_t>(317, 96000 - done);
        s.render(b.data() + 2 * done, static_cast<int>(n));
        done += n;
    }
    CHECK(std::equal(a.begin(), a.end(), b.begin() + 2 * 48000));
}

static void fast_and_thread_safe() {
    Soundscape s(rate, 1);
    s.set(loudest());
    std::vector<float> x(2 * 480);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i)
        s.render(x.data(), 480);
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    CHECK(took.count() / 100 < 0.001);

    std::thread game([&s] {
        for (int i = 0; i < 20000; ++i)
            s.set(i % 2 ? loudest() : cruise());
    });
    for (int i = 0; i < 200; ++i)
        s.render(x.data(), 480);
    game.join();
    CHECK(std::isfinite(x.back()));
}

int main() {
    speed_is_heard();
    a_steady_wind_steps_back();
    a_dive_is_heard_over_a_fast_glide();
    folding_is_heard();
    sea_and_rock_are_heard();
    no_tube_at_rest();
    only_walls_echo();
    water_muffles();
    splash_is_heard_once();
    never_harsh_or_too_loud();
    jumps_make_no_clicks();
    same_seed_same_sound();
    fast_and_thread_safe();
    return check_result();
}
