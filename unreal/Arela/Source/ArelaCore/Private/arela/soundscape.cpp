#include "arela/soundscape.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace arela {
namespace sound_detail {

constexpr double pi = 3.14159265358979323846;
constexpr int block = 32;       // samples between parameter updates
constexpr float ceiling = 0.6f; // about -4.4 dBFS, leaving room for inter-sample peaks

inline double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }
inline double smooth01(double a, double b, double x) {
    const double s = clamp01((x - a) / (b - a));
    return s * s * (3 - 2 * s);
}

struct Rng {
    uint32_t s = 1;
    void seed(uint32_t v) { s = v * 2654435761u | 1u; }
    double uni() { // 0..1
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s * (1.0 / 4294967296.0);
    }
    float noise() { return static_cast<float>((uni() * 2 - 1) * 1.7320508); } // unit RMS
};

// Trapezoidal state variable filter: stable while its cutoff moves.
struct Svf {
    float a1 = 0, a2 = 0, a3 = 0, k = 1.41f, s1 = 0, s2 = 0;
    void tune(double hz, double q, double rate) {
        const double g = std::tan(pi * std::clamp(hz, 10.0, 0.45 * rate) / rate);
        k = static_cast<float>(1 / q);
        a1 = static_cast<float>(1 / (1 + g * (g + 1 / q)));
        a2 = static_cast<float>(g) * a1;
        a3 = static_cast<float>(g) * a2;
    }
    void run(float x, float &low, float &band) {
        const float v3 = x - s2;
        band = a1 * s1 + a2 * v3;
        low = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * band - s1;
        s2 = 2 * low - s2;
    }
    float lp(float x) {
        float l, b;
        run(x, l, b);
        return l;
    }
    float bp(float x) { // unity gain at the centre
        float l, b;
        run(x, l, b);
        return k * b;
    }
    float hp(float x) {
        float l, b;
        run(x, l, b);
        return x - k * b - l;
    }
};

// A gain that glides to its target over one block.
struct Ramp {
    float v = 0, d = 0;
    void to(double target) { d = (static_cast<float>(target) - v) / block; }
    float next() { return v += d; }
};

// A filtered noise source, one per ear, whose level is set directly as RMS.
struct Band {
    Rng rng[2];
    Svf f[2];
    Ramp gain[2];
    double comp = 1; // makes up for what the filter removes from the noise
    void seed(uint32_t s) {
        rng[0].seed(s);
        rng[1].seed(s + 7919);
    }
    void tune(double hz, double q, bool bandpass, double rate) {
        for (auto &x : f)
            x.tune(hz, q, rate);
        const double width = bandpass ? 1.5708 * hz / q : 1.11 * hz;
        comp = std::sqrt(0.5 * rate / std::min(width, 0.5 * rate));
    }
    void level(double rms, double pan = 0) {
        gain[0].to(rms * comp * std::sqrt(1 - 0.8 * pan));
        gain[1].to(rms * comp * std::sqrt(1 + 0.8 * pan));
    }
    float low(int c) { return f[c].lp(rng[c].noise()) * gain[c].next(); }
    float band(int c) { return f[c].bp(rng[c].noise()) * gain[c].next(); }
};

// Slow random wander in -1..1.
struct Wander {
    Rng rng;
    double v = 0, mid = 0, target = 0, wait = 0;
    double step(double dt, double hz) {
        if ((wait -= dt) <= 0) {
            target = rng.uni() * 2 - 1;
            wait = (0.5 + rng.uni()) / hz;
        }
        const double a = 1 - std::exp(-dt * hz * 3);
        mid += (target - mid) * a;
        return v += (mid - v) * a;
    }
};

struct Breaker {
    double age = 0, rise = 1, fall = 1, size = 0, pan = 0;
};

struct Bubble {
    double phase = 0, hz = 0, amp = 0, age = 0, decay = 0.05, pan = 0;
};

struct Drop {
    Svf f;
    float kick = 0, pan = 0;
};

// A bird that calls: a row of notes, each one a buzz of harmonics that slides, through a throat.
struct Caller {
    static constexpr int Harmonics = 12;
    Rng rng;
    Voice v;         // that of this row: the bird may change meanwhile
    int left = 0;    // notes
    double wait = 6; // s until the next note, or the next row
    double age = 1, lasts = 0.1, hz = 800, loud = 0, faster = 1;
    double phase = 0, rasp = 0, pan = 0;
    float weight[Harmonics] = {};
    Svf throat;

    void begin(const Voice &voice) {
        v = voice;
        left = v.least + int(rng.uni() * (v.most - v.least + 1));
        faster = 1;
        wait = 0;
        pan = 0.3 * (rng.uni() - 0.5);
    }
    // Every block. mute: it stops after the note it is in.
    void step(double dt, const Voice &voice, bool resting, bool mute, double rate) {
        if (mute || voice.call <= 0) {
            left = 0;
            wait = std::max(wait, 3.0);
            return;
        }
        if ((wait -= dt) > 0)
            return;
        if (left <= 0) {
            begin(voice);
            return;
        }
        // No two notes are alike.
        const auto near = [&](double x, double by) { return x * (1 + by * (2 * rng.uni() - 1)); };
        --left;
        age = 0;
        lasts = near(v.length * faster, 0.12);
        hz = near(v.hz, 0.05);
        loud = near(v.call, 0.2);
        faster *= v.hurry;
        wait = lasts + near(v.gap * faster, 0.15);
        if (left == 0)
            wait = (0.4 + 1.2 * rng.uni()) * (resting ? voice.resting : voice.every);
        for (int k = 0; k < Harmonics; ++k) {
            const double f = hz * (k + 1), off = (f - v.throat) / v.narrow;
            weight[k] =
                f * v.peak > 0.4 * rate ? 0 : float((0.12 + std::exp(-off * off)) / (1 + 0.15 * k));
        }
        throat.tune(v.throat, v.throat / v.narrow, rate);
    }
    float next(double rate) {
        if (age > lasts)
            return 0;
        const double at = age / lasts;
        age += 1 / rate;
        // Up quickly to its peak, and down.
        const double slide = at < 0.25 ? 1 + (v.peak - 1) * smooth01(0, 0.25, at)
                                       : v.peak + (v.end - v.peak) * smooth01(0.25, 1, at);
        phase += hz * slide / rate;
        phase -= std::floor(phase);
        rasp += v.roughHz / rate;
        rasp -= std::floor(rasp);
        double x = 0;
        for (int k = 0; k < Harmonics; ++k)
            if (weight[k] > 0)
                x += weight[k] * std::sin(2 * pi * phase * (k + 1));
        const double rough = 1 - v.rough * (0.5 + 0.5 * std::sin(2 * pi * rasp));
        const double shape = smooth01(0, 0.10, at) * (1 - smooth01(0.55, 1, at));
        x = 0.22 * x + v.breath * throat.bp(rng.noise());
        return float(0.45 * loud * shape * rough * x);
    }
};

struct Message {
    SoundInput in;
    uint32_t splashes = 0;
};

} // namespace sound_detail

struct Soundscape::Impl {
    using Band = sound_detail::Band;

    double rate, dt;

    // Triple buffer: the writer owns `back`, the reader `front`, the third waits in `middle`.
    sound_detail::Message slot[3];
    std::atomic<unsigned> middle{1};
    unsigned back = 0, front = 2;
    uint32_t splashes_sent = 0;
    bool splash_was = false;

    SoundInput p; // smoothed
    double under = 0, near_wall = 0;
    double used = 0; // m/s the ear is used to
    uint32_t splashes_seen = 0;
    bool was_under = false, first = true;
    int left = 0;

    sound_detail::Rng rng;
    Band air, body, press, whistle_a, whistle_b, rustle, wing, ambient, surf, breaker[3], hiss,
        rain, splash, depth;
    sound_detail::Svf air_hp[2], muffle[2][2], top[2];
    sound_detail::Wander flutter, gust, pitch, lap, swell;
    sound_detail::Breaker wave[3];
    double wave_wait = 2;
    int next_wave = 0;
    double stroke_was = 0, fold_was = 0, beat = 0, cloth = 0;
    double splash_age = 100, splash_size = 0, thump_phase = 0;
    double bubble_wait = 0;
    sound_detail::Bubble bubble[8];
    int next_bubble = 0;
    sound_detail::Caller caller;
    bool was_perched = false;
    sound_detail::Drop drop[6];
    int next_drop = 0;

    std::vector<float> echo[2];
    size_t head = 0;
    double delay = 0, delay_target = 0;
    sound_detail::Ramp echo_wet, thump;
    float echo_damp[2] = {0, 0}, dc_x[2] = {0, 0}, dc_y[2] = {0, 0};
    float dc_r = 0.997f, damp_a = 0.3f;

    Impl(double sample_rate, uint32_t seed) : rate(sample_rate), dt(sound_detail::block / rate) {
        Band *bands[] = {&air,  &body,    &press,  &whistle_a,  &whistle_b,  &rustle,
                         &wing, &ambient, &surf,   &breaker[0], &breaker[1], &breaker[2],
                         &hiss, &rain,    &splash, &depth};
        uint32_t s = seed * 101u + 17u;
        for (Band *b : bands)
            b->seed(s += 104729);
        rng.seed(s += 104729);
        for (sound_detail::Wander *w : {&flutter, &gust, &pitch, &lap, &swell})
            w->rng.seed(s += 104729);
        caller.rng.seed(s + 15485863);
        for (auto &e : echo)
            e.assign(static_cast<size_t>(0.3 * rate) + 4, 0.0f);
        for (int c = 0; c < 2; ++c)
            top[c].tune(7000, 0.6, rate);
        dc_r = static_cast<float>(1 - 2 * sound_detail::pi * 40 / rate);
        damp_a = static_cast<float>(1 - std::exp(-2 * sound_detail::pi * 2500 / rate));
    }

    void control();
    void render(float *out, int frames);
};

void Soundscape::Impl::control() {
    using namespace sound_detail;
    if (middle.load(std::memory_order_relaxed) & 4u)
        front = middle.exchange(front, std::memory_order_acq_rel) & 3u;
    const Message &m = slot[front];
    const SoundInput &t = m.in;

    const double a = first ? 1 : 1 - std::exp(-dt / 0.06);
    const auto glide = [a](double &v, double to) { v += (to - v) * a; };
    glide(p.airspeed, t.airspeed);
    glide(p.fold, t.fold);
    glide(p.load_factor, t.load_factor);
    glide(p.bank, t.bank);
    glide(p.height_over_sea, t.height_over_sea);
    glide(p.sea_hs, t.sea_hs);
    glide(p.wind_mps, t.wind_mps);
    glide(p.rain, t.rain);
    glide(p.coast_pan, t.coast_pan);
    p.stroke = t.stroke;
    under += ((t.underwater ? 1.0 : 0.0) - under) * (first ? 1 : 1 - std::exp(-dt / 0.035));
    const double dry = 1 - under;

    if (first) {
        stroke_was = p.stroke;
        fold_was = p.fold;
        was_under = t.underwater;
        used = p.airspeed;
        delay = delay_target = std::min(2 * t.rock_distance / 343, 0.28) * rate;
        first = false;
    }
    if (m.splashes != splashes_seen) {
        splashes_seen = m.splashes;
        splash_age = 0;
        splash_size = 0.5 + 0.5 * clamp01(p.airspeed / 25);
    }
    if (was_under && !t.underwater && splash_age > 0.3) { // coming out
        splash_age = 0;
        splash_size = 0.35;
    }
    was_under = t.underwater;

    const double v = std::max(p.airspeed, 0.0), fold = p.fold;
    const Voice &voice = t.voice;
    // It calls as it leaves its perch and, else, now and then: not in a stoop, nor under water.
    if (was_perched && !t.perched && voice.call > 0 && caller.rng.uni() < 0.6)
        caller.begin(voice);
    was_perched = t.perched;
    caller.step(dt, voice, t.perched || t.floating, t.underwater || fold > 0.5 || v > 45, rate);
    const double speed = clamp01(v / 45);
    used += (v - used) * (1 - std::exp(-dt / 10));
    const double near_sea = std::exp(-std::max(p.height_over_sea, 0.0) / 9);
    const double sea_far = 1 / (1 + std::max(p.height_over_sea, 0.0) / 120);
    const double sea = clamp01(p.sea_hs / 4);

    // Air over the feathers. A steady flight is quiet, because it lasts for minutes and leaves room
    // for the music: speed is told by the colour, and by a swell while it grows. Tucked wings, when
    // there is never music, are loud, lose body and flutter and turn thin.
    const double fl = flutter.step(dt, 9 + 0.2 * v);
    const double shake = 1 + fl * (1 - 0.85 * fold) *
                                 (0.12 + 0.12 * clamp01(std::fabs(p.load_factor - 1))) *
                                 voice.shake;
    const double bank_pan = 0.25 * std::sin(p.bank);
    const double swelling = 1 + 0.5 * std::clamp((v - used) / 15, -0.5, 1.0);
    const double flow = (0.004 + 0.028 * std::pow(std::min(v, 62.0) / 30, 1.5)) * swelling *
                        (1 + 0.6 * fold) * smooth01(0, 6, v) * dry * voice.air;
    air.tune(voice.bright * std::min(520 * std::pow(2.0, (v - 12) / 15) * (1 + 0.6 * fold), 3800.0),
             0.6, false, rate);
    air.level(flow * shake, bank_pan);
    for (auto &f : air_hp)
        f.tune(40 + 5 * v + 500 * fold, 0.7, rate);
    body.tune(180 + 6 * v, 0.7, false, rate);
    body.level(flow * voice.body * 0.3 * (1 - 0.8 * fold) *
                   (1 + 0.3 * std::max(p.load_factor - 1, 0.0)) * shake,
               -bank_pan);

    // Folded and fast: two wandering whistles and pressure on the ears.
    const double tuck = smooth01(0.35, 0.9, fold) * smooth01(25, 40, v) * dry;
    const double note =
        voice.note * (850 + 22 * std::max(v - 25, 0.0)) * (1 + 0.03 * pitch.step(dt, 2.5));
    whistle_a.tune(note, 14, true, rate);
    whistle_b.tune(note * 1.52, 18, true, rate);
    whistle_a.level(0.05 * tuck * voice.whistle, -0.2);
    whistle_b.level(0.022 * tuck * voice.whistle, 0.2);
    press.tune(85, 0.8, false, rate);
    press.level(0.045 * tuck * voice.roar);

    // Cloth-like rustle while the wings are moving in or out.
    cloth = std::max(cloth * std::exp(-dt / 0.12), clamp01(std::fabs(fold - fold_was) / dt / 3));
    fold_was = fold;
    rustle.tune(1500, 0.9, true, rate);
    rustle.level(0.045 * cloth * dry);

    // Wing beat: a soft push of air while the wing comes down.
    const double down = clamp01((stroke_was - p.stroke) / dt / 12);
    stroke_was = p.stroke;
    beat += (down - beat) * (1 - std::exp(-dt / (down > beat ? 0.025 : 0.07)));
    wing.tune((180 + 420 * beat) * voice.wingHz, 0.8, false, rate);
    wing.level(0.085 * beat * dry * voice.wing);

    // Ambient wind with gusts.
    const double g = gust.step(dt, 0.35);
    const double w = clamp01(p.wind_mps / 25);
    ambient.tune(220 + 450 * w + 160 * g, 0.9, true, rate);
    ambient.level((0.003 + 0.03 * w) * clamp01(p.wind_mps / 3) * (1 + 0.35 * g) * dry);

    // Sea: far rumble, single breaking waves, hiss close to the water.
    surf.tune(130 + 90 * sea, 0.7, false, rate);
    surf.level((0.008 + 0.045 * sea) * sea_far * (1 + 0.3 * swell.step(dt, 0.12)) * dry,
               0.7 * p.coast_pan);
    if ((wave_wait -= dt) <= 0) {
        Breaker &b = wave[next_wave];
        next_wave = (next_wave + 1) % 3;
        b.age = 0;
        b.rise = 0.8 + 1.4 * rng.uni();
        b.fall = 1.2 + 1.8 * rng.uni();
        b.size = 0.4 + 0.6 * rng.uni();
        b.pan = std::clamp(p.coast_pan + 0.7 * (rng.uni() - 0.5), -1.0, 1.0);
        wave_wait = 3.5 + 6 * rng.uni();
    }
    for (int i = 0; i < 3; ++i) {
        Breaker &b = wave[i];
        b.age += dt;
        const double env =
            b.age < b.rise ? smooth01(0, b.rise, b.age) : std::exp(-(b.age - b.rise) / b.fall * 2);
        breaker[i].tune(250 + 1100 * env * b.size, 0.6, false, rate);
        breaker[i].level((0.01 + 0.07 * sea) * sea_far * b.size * env * dry, b.pan);
    }
    const double wash = lap.step(dt, 1.3);
    hiss.tune(2600 + 500 * wash, 0.8, true, rate);
    hiss.level(near_sea * (0.015 + 0.025 * sea + 0.02 * speed) * (1 + 0.5 * wash) * dry);

    rain.tune(2800, 0.5, true, rate);
    rain.level(0.04 * p.rain * dry);
    if (rng.uni() < 60 * p.rain * dry * dt) {
        Drop &d = drop[next_drop];
        next_drop = (next_drop + 1) % 6;
        d.f.tune(1500 + 2500 * rng.uni(), 12, rate);
        d.kick = static_cast<float>(0.15 + 0.35 * rng.uni());
        d.pan = static_cast<float>(rng.uni() * 2 - 1);
    }

    // Splash, then the water closing in.
    splash_age += dt;
    const double hit =
        splash_age < 4 ? smooth01(0, 0.012, splash_age) * std::exp(-splash_age / 0.35) * splash_size
                       : 0;
    splash.tune(350 + 3000 * std::exp(-splash_age / 0.25), 0.6, false, rate);
    splash.level(0.25 * hit);
    thump.to(0.18 * hit);
    depth.tune(140, 0.8, false, rate);
    depth.level(0.05 * under);
    if ((bubble_wait -= dt) <= 0 && under > 0.5) {
        Bubble &b = bubble[next_bubble];
        next_bubble = (next_bubble + 1) % 8;
        b.phase = 0;
        b.age = 0;
        b.hz = 250 + 650 * rng.uni();
        b.decay = 0.03 + 0.07 * rng.uni();
        b.amp = 0.02 + 0.04 * rng.uni();
        b.pan = rng.uni() * 2 - 1;
        const double busy = 4 + 30 * std::exp(-splash_age / 1.5) + 0.4 * v;
        bubble_wait = -std::log(1 - rng.uni()) / busy;
    }

    for (int c = 0; c < 2; ++c) {
        const double hz = 15000 * std::pow(420.0 / 15000, under);
        muffle[c][0].tune(hz, 0.54, rate);
        muffle[c][1].tune(hz, 1.0, rate);
    }

    // The wall may appear or end at once: its echo comes and goes in a third of a second, and what
    // is left of it keeps the distance it had.
    const double wall = t.perched ? 0 : std::exp(-t.rock_distance / 22);
    near_wall += (wall - near_wall) * (1 - std::exp(-dt / 0.3));
    if (wall > 0.01)
        delay_target = std::min(2 * std::max(t.rock_distance, 1.0) / 343, 0.28) * rate;
    echo_wet.to(0.75 * near_wall * dry);
}

void Soundscape::Impl::render(float *out, int frames) {
    using namespace sound_detail;
    const size_t size = echo[0].size();
    for (int n = 0; n < frames; ++n) {
        if (left == 0) {
            control();
            left = block;
        }
        --left;

        float mix[2];
        const float call = caller.next(rate);
        for (int c = 0; c < 2; ++c) {
            float x = air_hp[c].hp(air.low(c)) + body.low(c) + press.low(c) + whistle_a.band(c) +
                      whistle_b.band(c) + rustle.band(c) + wing.low(c) + ambient.band(c);
            x += surf.low(c) + breaker[0].low(c) + breaker[1].low(c) + breaker[2].low(c) +
                 hiss.band(c);
            mix[c] = x + call * static_cast<float>(c ? 1 + caller.pan : 1 - caller.pan);
        }

        // Rock: what was just heard comes back, sooner and louder the closer it is.
        delay += std::clamp((delay_target - delay) * 0.001, -0.25, 0.25);
        double at = static_cast<double>(head) - std::max(delay, 1.0);
        if (at < 0)
            at += static_cast<double>(size);
        const size_t i0 = static_cast<size_t>(at) % size, i1 = (i0 + 1) % size;
        const float frac = static_cast<float>(at - std::floor(at));
        const float wet = echo_wet.next();
        for (int c = 0; c < 2; ++c) {
            const float back_sound = echo[c][i0] + (echo[c][i1] - echo[c][i0]) * frac;
            echo_damp[c] += damp_a * (back_sound - echo_damp[c]);
            echo[c][head] = mix[c] + 0.25f * echo_damp[c];
            mix[c] += wet * echo_damp[c];
        }
        head = (head + 1) % size;

        for (int c = 0; c < 2; ++c)
            mix[c] += rain.band(c) + splash.low(c);
        for (Drop &d : drop) {
            const float y = d.f.bp(d.kick) * 0.35f;
            d.kick = 0;
            mix[0] += y * (1 - d.pan) * 0.5f;
            mix[1] += y * (1 + d.pan) * 0.5f;
        }
        thump_phase += 2 * pi * 68 / rate;
        if (thump_phase > 2 * pi)
            thump_phase -= 2 * pi;
        const float boom = thump.next() * static_cast<float>(std::sin(thump_phase));
        for (int c = 0; c < 2; ++c) {
            mix[c] += boom;
            mix[c] = muffle[c][1].lp(muffle[c][0].lp(mix[c])) + depth.low(c);
        }
        for (Bubble &b : bubble) {
            if (b.amp == 0)
                continue;
            b.age += 1 / rate;
            b.phase += 2 * pi * b.hz * (1 + 3 * b.age) / rate;
            const double env = smooth01(0, 0.004, b.age) * std::exp(-b.age / b.decay);
            const float y = static_cast<float>(b.amp * env * under * std::sin(b.phase));
            mix[0] += y * static_cast<float>(1 - 0.6 * b.pan);
            mix[1] += y * static_cast<float>(1 + 0.6 * b.pan);
            if (b.age > 8 * b.decay)
                b.amp = 0;
        }

        for (int c = 0; c < 2; ++c) {
            const float x = top[c].lp(mix[c]);
            dc_y[c] = x - dc_x[c] + dc_r * dc_y[c];
            dc_x[c] = x;
            out[2 * n + c] = ceiling * std::tanh(dc_y[c] / ceiling);
        }
    }
}

double wallDistance(const Terrain &terrain, const Vec3 &pos) {
    constexpr double step = 4, reach = 100, steep = 0.8;
    double nearest = 1e4;
    for (int a = 0; a < 16; ++a) {
        const double east = std::sin(a * sound_detail::pi / 8);
        const double north = std::cos(a * sound_detail::pi / 8);
        double before = terrain.height(pos.x, pos.y);
        for (double r = step; r <= std::min(reach, nearest + step); r += step) {
            const double here = terrain.height(pos.x + east * r, pos.y + north * r);
            if (here >= pos.z) {
                if (before < pos.z && here - before > steep * step)
                    nearest = std::min(nearest, r - step * (here - pos.z) / (here - before));
                break; // what is behind does not count
            }
            before = here;
        }
    }
    return nearest;
}

Soundscape::Soundscape(double rate, uint32_t seed) : impl_(std::make_unique<Impl>(rate, seed)) {}
Soundscape::~Soundscape() = default;

void Soundscape::set(const SoundInput &in) {
    Impl &s = *impl_;
    sound_detail::Message &m = s.slot[s.back];
    // A broken number from the game must not poison the filters for ever.
    const auto safe = [](double x, double fallback, double lo, double hi) {
        return std::isfinite(x) ? std::clamp(x, lo, hi) : fallback;
    };
    m.in = in;
    m.in.airspeed = safe(in.airspeed, 0, 0, 120);
    m.in.fold = safe(in.fold, 0, 0, 1);
    m.in.load_factor = safe(in.load_factor, 1, -10, 10);
    m.in.stroke = safe(in.stroke, 0, -1, 1);
    m.in.bank = safe(in.bank, 0, -10, 10);
    m.in.height_over_sea = safe(in.height_over_sea, 100, -100, 1e4);
    m.in.rock_distance = safe(in.rock_distance, 1e4, 0, 1e4);
    m.in.sea_hs = safe(in.sea_hs, 0, 0, 15);
    m.in.wind_mps = safe(in.wind_mps, 0, 0, 60);
    m.in.rain = safe(in.rain, 0, 0, 1);
    m.in.coast_pan = safe(in.coast_pan, 0, -1, 1);
    if (in.splash && !s.splash_was)
        ++s.splashes_sent;
    s.splash_was = in.splash;
    m.splashes = s.splashes_sent;
    s.back = s.middle.exchange(s.back | 4u, std::memory_order_acq_rel) & 3u;
}

void Soundscape::render(float *interleaved_stereo, int frames) {
    impl_->render(interleaved_stereo, frames);
}

} // namespace arela
