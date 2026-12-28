#include "arela/music.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace music_detail {

inline double ramp(double from, double to, double x) {
    const double s = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return s * s * (3 - 2 * s);
}

inline void approach(double &gain, double target, double step) {
    gain += std::clamp(target - gain, -step, step);
}

// The music rises a little with the loudness of the wind. Measured in docs/music.md.
constexpr double followTime = 3;           // s
constexpr double overWind = 18;            // level of the files for a wind of RMS 1,
constexpr double least = 0.75, most = 1.0; // within these

// While there is music, the wind makes room where the strings live: a wide dip around 800 Hz.
constexpr double dipDepth = 0.5; // of the amplitude, at its centre
constexpr double dipG = 0.0524;  // tan(pi * 800 / 48000)
constexpr double dipK = 2;       // 1 / Q

// Nothing is touched under the knee, which the wind alone never passes; nothing passes the top.
inline float limited(float x) {
    constexpr float knee = 0.6f, room = 0.24f;
    const float over = std::fabs(x) - knee;
    return over <= 0 ? x : std::copysign(knee + room * std::tanh(over / room), x);
}

} // namespace music_detail

double MusicDirector::between(double lo, double hi) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return lo + (hi - lo) * (rng * (1.0 / 4294967296.0));
}

void MusicDirector::rest(double seconds) {
    stage = Stage::Silence;
    left = seconds;
    target = {};
}

void MusicDirector::begin(Stage next) {
    stage = next;
    waiting = false;
    out = target = {};
    out.start = true;
    played = 0;
    if (next == Stage::Theme) {
        target.theme = 1;
        sinceTheme = 0;
    } else {
        phrases = static_cast<int>(between(4, 8));
        choose();
    }
}

// The flight of the last seconds picks the layers of the next phrase.
void MusicDirector::choose() {
    using music_detail::ramp;
    target.height = ramp(100, 320, height);
    target.speed = ramp(33, 45, speed);
    target.cliff = ramp(60, 12, rock);
    // Two at most over the calm one: the weakest leaves.
    double *weakest = &target.height;
    for (double *g : {&target.speed, &target.cliff})
        if (*g < *weakest)
            weakest = g;
    *weakest = 0;
    target.calm = 1 - 0.4 * std::max({target.height, target.speed, target.cliff});
}

const MusicMix &MusicDirector::step(double dt, const MusicInput &in) {
    using music_detail::approach;
    const double a = 1 - std::exp(-dt / 4);
    speed += (in.airspeed - speed) * a;
    height += (in.height_over_sea - height) * a;
    rock += (std::min(in.rock_distance, 500.0) - rock) * a;

    out.start = false;
    out.position += dt;
    sinceTheme += dt;

    afloat = in.floating ? takeOff : afloat - dt;
    const bool wet = in.underwater || afloat > 0, folded = in.fold > 0.3 && !in.perched;
    const bool cut = folded || wet || !in.on;
    dived = in.on && (dived || wet);
    if (in.on && !wasOn)
        left = 0; // asked for: no silence first
    wasOn = in.on;
    waiting = waiting && in.on;
    if (waiting && in.perched)
        left = firstWait;
    if (cut) {
        if (stage != Stage::Silence || left < 20)
            rest(between(20, 35));
    } else if (in.reveal || (dived && sinceTheme > themeEvery)) {
        if (stage != Stage::Theme)
            begin(Stage::Theme);
    } else if (stage == Stage::Silence) {
        if ((left -= dt) <= 0)
            begin(Stage::Layers);
    } else if (stage == Stage::Theme) {
        if (out.position >= loop + themeTail)
            rest(between(40, 70));
    } else if (out.position >= (played + 1) * phrase) {
        if (++played < phrases)
            choose();
        else
            rest(played * phrase * between(0.6, 0.85));
    }
    if (!cut)
        dived = false;

    const double fast = dt / cutTime, up = dt / (2 * bar), down = dt / (3 * bar);
    const auto move = [&](double &gain, double to) {
        approach(gain, to, cut ? fast : to > gain ? up : down);
    };
    move(out.calm, target.calm);
    move(out.height, target.height);
    move(out.speed, target.speed);
    move(out.cliff, target.cliff);
    approach(out.theme, target.theme, cut ? fast : dt / 0.4);
    return out;
}

void MusicPlayer::load(const MusicFiles *music) { files.store(music, std::memory_order_release); }

void MusicPlayer::set(const MusicMix &mix) {
    const double gains[] = {mix.calm, mix.height, mix.speed, mix.cliff, mix.theme};
    for (int i = 0; i < MusicFiles::count; ++i)
        wanted[i].store(static_cast<float>(gains[i]), std::memory_order_relaxed);
    if (mix.start)
        starts.fetch_add(1, std::memory_order_release);
}

void MusicPlayer::render(float *out, int frames) {
    using namespace music_detail;
    const MusicFiles *music = files.load(std::memory_order_acquire);
    if (!music)
        return;
    for (int from = 0; from < frames; from += block) {
        const int n = std::min(block, frames - from);
        double power = 0;
        for (int k = 2 * from; k < 2 * (from + n); ++k)
            power += out[k] * out[k] / (2.0 * n);
        wind += (power - wind) * n / (followTime * 48000);
        const float before = level;
        level = static_cast<float>(std::clamp(overWind * std::sqrt(wind), least, most));
        const float rise = (level - before) / n;
        // A new beginning waits until what was playing is silent.
        const uint32_t begun = starts.load(std::memory_order_acquire);
        const bool quiet =
            std::all_of(gain, gain + MusicFiles::count, [](float g) { return g == 0; });
        if (begun != started && quiet) {
            started = begun;
            at = 0;
        }
        const double deep = dip;
        dip = dipDepth * *std::max_element(gain, gain + MusicFiles::count);
        for (int k = 0; k < 2 * n; ++k) {
            double *s = room[k % 2];
            float &x = out[2 * from + k];
            const double v = x - s[1];
            const double band = (s[0] + dipG * v) / (1 + dipG * (dipG + dipK));
            const double low = s[1] + dipG * band;
            s[0] = 2 * band - s[0];
            s[1] = 2 * low - s[1];
            x -= static_cast<float>((deep + (dip - deep) * (k / 2 + 1) / n) * dipK * band);
        }
        for (int i = 0; i < MusicFiles::count; ++i) {
            const float to = begun == started ? wanted[i].load(std::memory_order_relaxed) : 0;
            if (to != target[i]) {
                target[i] = to;
                left[i] = smooth;
                slope[i] = (to - gain[i]) / smooth;
            }
            const std::vector<int16_t> &x = music->sound[i];
            const size_t length = x.size() / 2;
            const bool once = i == MusicFiles::count - 1;
            if (gain[i] == 0 && left[i] == 0)
                continue;
            float g = gain[i];
            for (int k = 0; k < n; ++k) {
                if (left[i] > 0)
                    g = --left[i] == 0 ? target[i] : g + slope[i];
                if (length == 0 || (once && at + k >= length))
                    continue;
                const size_t s = 2 * ((at + k) % length);
                const float loud = g * (before + rise * (k + 1)) / 32768;
                out[2 * (from + k)] += loud * x[s];
                out[2 * (from + k) + 1] += loud * x[s + 1];
            }
            gain[i] = g;
        }
        std::transform(out + 2 * from, out + 2 * (from + n), out + 2 * from, limited);
        at += n;
    }
}

} // namespace arela
