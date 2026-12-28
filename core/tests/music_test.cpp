#include "arela/music.h"
#include "arela/soundscape.h"
#include "check.h"
#include "true_peak.h"
#include <algorithm>
#include <cmath>
#include <vector>

using namespace arela;

static constexpr double dt = 1.0 / 60;

static double loudest(const MusicMix &m) {
    return std::max({m.calm, m.height, m.speed, m.cliff, m.theme});
}

static MusicInput cruise() {
    MusicInput in;
    in.airspeed = 15;
    in.height_over_sea = 40;
    return in;
}

static MusicMix run(MusicDirector &d, const MusicInput &in, double seconds) {
    MusicMix m;
    for (double t = 0; t < seconds; t += dt)
        m = d.step(dt, in);
    return m;
}

// Flies until layers have been playing for a whole phrase.
static MusicMix settle(MusicDirector &d, const MusicInput &in) {
    MusicMix m;
    for (double t = 0; t < 600; t += dt) {
        m = d.step(dt, in);
        if (m.calm > 0.5 && m.position > 1.9 * MusicDirector::phrase)
            break;
    }
    return m;
}

static MusicMix dive(MusicDirector &d, double seconds = 2) {
    MusicInput in = cruise();
    in.fold = 1;
    run(d, in, seconds);
    in.underwater = true;
    run(d, in, seconds);
    return d.step(dt, cruise());
}

static void folding_silences_at_once() {
    MusicDirector d(1);
    CHECK(loudest(settle(d, cruise())) > 0.5);
    MusicInput in = cruise();
    in.fold = 1;
    CHECK(loudest(run(d, in, MusicDirector::cutTime + dt)) == 0);
    for (double t = 0; t < 60; t += dt)
        CHECK(loudest(d.step(dt, in)) == 0);
    CHECK(loudest(run(d, cruise(), 15)) == 0); // and the silence stays for a while
}

static void theme_enters_out_of_the_water() {
    MusicDirector d(1);
    settle(d, cruise());
    MusicMix m = dive(d);
    CHECK(m.start && m.position == 0);
    m = run(d, cruise(), 0.5);
    CHECK(m.theme == 1);
    CHECK(m.calm + m.height + m.speed + m.cliff == 0); // alone
    CHECK(run(d, cruise(), 40).theme == 1);
    CHECK(loudest(run(d, cruise(), 20)) == 0); // over, and then silence
}

static void theme_is_rare() {
    MusicDirector d(1);
    CHECK(dive(d).start);
    for (int i = 0; i < 5; ++i) {
        run(d, cruise(), 20);
        CHECK(!dive(d).start);
    }
    run(d, cruise(), MusicDirector::themeEvery);
    CHECK(dive(d).start);
    run(d, cruise(), 60);
    MusicInput view = cruise();
    view.reveal = true;
    CHECK(d.step(dt, view).start); // a great view does not wait
    CHECK(!d.step(dt, view).start);
}

static void flight_picks_the_layers() {
    MusicInput in = cruise();
    MusicDirector a(2), b(2), c(2), e(2), f(2);
    MusicMix m = settle(a, in);
    CHECK(m.calm > 0.9 && m.height == 0 && m.speed == 0 && m.cliff == 0);
    in.airspeed = 30; // the cruise of Nor is not speed
    MusicDirector g(2);
    CHECK(settle(g, in).speed == 0);
    in.height_over_sea = 300;
    m = settle(b, in);
    CHECK(m.height > 0.8 && m.speed == 0 && m.cliff == 0);
    in = cruise();
    in.airspeed = 45;
    m = settle(c, in);
    CHECK(m.speed > 0.8 && m.height == 0);
    in = cruise();
    in.rock_distance = 6;
    m = settle(e, in);
    CHECK(m.cliff > 0.8 && m.height == 0);
    in.airspeed = 45;
    in.height_over_sea = 150;
    m = settle(f, in);
    CHECK(m.cliff > 0.8 && m.speed > 0.8 && m.height == 0); // never everything together
}

static void layers_wait_for_the_phrase() {
    MusicDirector d(2);
    MusicMix m = settle(d, cruise());
    MusicInput high = cruise();
    high.height_over_sea = 300;
    while (m.position < 2 * MusicDirector::phrase - 2 * dt) {
        CHECK(m.height == 0);
        m = d.step(dt, high);
    }
    CHECK(run(d, high, 1).height > 0);
}

static void a_third_or_more_is_silence_and_nothing_jumps() {
    for (uint32_t seed = 1; seed <= 5; ++seed) {
        MusicDirector d(seed);
        MusicMix was;
        double silent = 0, total = 0, longest = 0, current = 0;
        for (double t = 0; t < 7200; t += dt) {
            MusicInput in = cruise();
            in.height_over_sea = 120 + 110 * std::sin(t / 37);
            in.airspeed = 20 + 12 * std::sin(t / 23);
            in.rock_distance = 100 + 95 * std::sin(t / 51);
            const double cycle = std::fmod(t, 400); // now and then a dive
            in.fold = cycle > 380 && cycle < 386;
            in.underwater = cycle > 383 && cycle < 386;
            const MusicMix m = d.step(dt, in);
            if (!m.start) {
                const double most = dt / MusicDirector::cutTime + 1e-9;
                CHECK(std::fabs(m.calm - was.calm) <= most);
                CHECK(std::fabs(m.height - was.height) <= most);
                CHECK(std::fabs(m.speed - was.speed) <= most);
                CHECK(std::fabs(m.cliff - was.cliff) <= most);
                CHECK(std::fabs(m.theme - was.theme) <= most);
            } else {
                CHECK(loudest(was) == 0); // files only restart when nothing is heard
            }
            const bool quiet = loudest(m) < 0.03;
            silent += quiet ? dt : 0;
            current = quiet ? current + dt : 0;
            longest = std::max(longest, current);
            total += dt;
            was = m;
        }
        CHECK(silent / total > 1.0 / 3);
        CHECK(silent / total < 0.55);
        CHECK(longest < 130);
    }
}

static void theme_enters_when_taking_off_from_the_sea() {
    MusicDirector d(1);
    settle(d, cruise());
    MusicInput in = cruise();
    in.floating = true;
    in.height_over_sea = 0;
    CHECK(loudest(run(d, in, 5)) == 0);
    CHECK(loudest(run(d, cruise(), 2)) == 0); // falls back into the water
    CHECK(loudest(run(d, in, 5)) == 0);
    in.floating = false; // and now flies, skimming the waves
    in.height_over_sea = 0.5;
    CHECK(run(d, in, 4).theme == 1);
}

static void the_player_can_have_no_music() {
    MusicDirector d(1);
    settle(d, cruise());
    MusicInput in = cruise();
    in.on = false;
    CHECK(loudest(run(d, in, 0.2)) == 0);
    for (double t = 0; t < 300; t += dt)
        CHECK(loudest(d.step(dt, in)) == 0);
    in.underwater = true;
    run(d, in, 2);
    CHECK(run(d, cruise(), 3).calm > 0.2); // asked for again: it comes at once, and no theme
}

// Files of one value, so that what is heard is the gain.
static MusicFiles flat() {
    MusicFiles files;
    for (auto &x : files.sound)
        x.assign(2 * 4800, 8000);
    return files;
}

static constexpr float breeze = 0.05f;

// The next frames of the music alone, played over a steady wind.
static std::vector<float> hear(MusicPlayer &p, int frames) {
    std::vector<float> x(2 * frames, breeze);
    p.render(x.data(), frames);
    std::vector<float> left(frames);
    for (int i = 0; i < frames; ++i) {
        CHECK(x[2 * i] == x[2 * i + 1]);
        left[i] = x[2 * i] - breeze;
    }
    return left;
}

static void folding_is_heard_within_a_fifth_of_a_second() {
    const MusicFiles files = flat();
    for (int late = 0; late < 1024; late += 100) { // the audio asks when it wants
        MusicPlayer p;
        p.load(&files);
        MusicDirector d(1);
        MusicInput in = cruise();
        double game = 0, pressed = -1;
        long heard = late, last = 0;
        for (; pressed < 0 || game < pressed + 1; game += dt) {
            if (pressed < 0 && game > 40) {
                CHECK(last > heard - 1024); // there was music
                pressed = game;
            }
            if (pressed >= 0)
                in.fold = 1 - std::exp(-(game - pressed) / 0.12);
            p.set(d.step(dt, in));
            for (; heard < game * 48000; heard += 1024) {
                const std::vector<float> x = hear(p, 1024);
                for (int i = 0; i < 1024; ++i)
                    if (std::fabs(x[i]) > 1e-6f)
                        last = heard + i;
            }
        }
        CHECK(last / 48000.0 - pressed < 0.2);
    }
}

static void the_player_loops_ends_and_never_jumps() {
    const MusicFiles files = flat();
    MusicPlayer p;
    MusicMix m;
    m.start = true;
    m.theme = 1;
    p.set(m);
    CHECK(hear(p, 64)[63] == 0); // nothing loaded yet
    p.load(&files);
    hear(p, 4700);
    CHECK(hear(p, 100)[99] > 0.01f);
    CHECK(hear(p, 1000)[999] == 0); // the theme is over
    m.start = false;
    m.theme = 0;
    m.calm = 1;
    p.set(m);
    hear(p, 48000); // ten times round
    float was = hear(p, 1)[0];
    CHECK(was > 0.01f);
    // A new beginning while it sounds: it fades first.
    m.start = true;
    p.set(m);
    float lowest = was;
    for (float x : hear(p, 9600)) {
        CHECK(std::fabs(x - was) < 2e-4f);
        lowest = std::min(lowest, x);
        was = x;
    }
    CHECK(lowest <= 0);
    CHECK(was > 0.01f);
}

// Notes of strings, each with its overtones, as loud as the calm loop: -24 LUFS.
static MusicFiles strings() {
    MusicFiles files;
    std::vector<int16_t> x(2 * 48000);
    for (int i = 0; i < 48000; ++i) {
        double v = 0;
        for (int note : {147, 220, 294, 440})
            for (int k = 1; k <= 6; ++k)
                v += std::sin(2 * 3.14159265358979 * note * k * i / 48000 + note * k) / k;
        x[2 * i] = x[2 * i + 1] = static_cast<int16_t>(32767 * 0.026 * v);
    }
    files.sound.fill(x);
    return files;
}

// Power between 200 Hz and 4 kHz, where the strings live.
static double in_band(const std::vector<float> &x) {
    double low = 0, high = 0, sum = 0;
    for (size_t i = 0; i < x.size(); i += 2) {
        low += (x[i] - low) * 0.408;   // 4 kHz
        high += (low - high) * 0.0258; // 200 Hz
        sum += (low - high) * (low - high);
    }
    return sum / (x.size() / 2.0);
}

struct Heard {
    double over;                 // dB of the music over all the rest, in the band
    double room;                 // dB that the rest loses there to the music
    std::vector<float> together; // the whole
};

// The calm loop at full, over the sound of a flight.
static Heard listen(const SoundInput &in) {
    static const MusicFiles files = strings(), none;
    Soundscape sound(48000, 1);
    MusicPlayer with, without; // the second only does to the wind what the first does
    with.load(&files);
    without.load(&none);
    MusicMix mix;
    mix.calm = 1;
    with.set(mix);
    without.set(mix);
    std::vector<float> bare(2 * 48000 * 12);
    sound.set(in);
    sound.render(bare.data(), 48000 * 12);
    std::vector<float> all = bare, rest = bare;
    with.render(all.data(), 48000 * 12);
    without.render(rest.data(), 48000 * 12);
    std::vector<float> music(all.size());
    for (size_t i = 0; i < all.size(); ++i)
        music[i] = all[i] - rest[i];
    const auto db = [](double a, double b) { return 10 * std::log10(a / b); };
    return {db(in_band(music), in_band(rest)), db(in_band(bare), in_band(rest)), all};
}

static SoundInput flying(double speed) {
    SoundInput in; // the weather the game begins with
    in.airspeed = speed;
    in.height_over_sea = 300;
    in.sea_hs = 3.5;
    in.wind_mps = 7;
    return in;
}

static void music_is_heard_over_the_wind() {
    for (double speed : {16.0, 30.0, 45.0}) {
        const Heard h = listen(flying(speed));
        CHECK(h.over > 1);
        CHECK(h.over < 10); // and the wind is still there
        CHECK(h.room > 2);
    }
    CHECK(listen(flying(60)).over > -4); // still there in a dive with open wings
    SoundInput rest = flying(1.5);
    rest.perched = true;
    rest.height_over_sea = 26;
    CHECK(listen(rest).over > 0);
}

static void nothing_clips() {
    SoundInput in = flying(60);
    in.fold = in.rain = 1;
    in.height_over_sea = 0;
    in.rock_distance = 1;
    in.sea_hs = 8;
    in.wind_mps = 30;
    in.splash = true;
    CHECK(true_peak(listen(in).together) < std::pow(10.0, -1.0 / 20));
    MusicFiles files = flat();
    for (auto &x : files.sound) // far louder than any file
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<int16_t>(32767 * std::sin(0.05 * (i / 2)));
    MusicPlayer p;
    p.load(&files);
    MusicMix m;
    m.calm = m.theme = 1;
    p.set(m);
    std::vector<float> x(2 * 48000, 0.5f);
    p.render(x.data(), 48000);
    CHECK(true_peak(x) < std::pow(10.0, -1.0 / 20));
}

static void without_music_the_wind_is_untouched() {
    static const MusicFiles files = strings();
    MusicPlayer p;
    p.load(&files);
    Soundscape sound(48000, 1);
    sound.set(flying(45));
    std::vector<float> x(2 * 48000);
    sound.render(x.data(), 48000);
    const std::vector<float> before = x;
    p.render(x.data(), 48000);
    CHECK(x == before);
}

static void the_game_begins_with_wind_and_sea() {
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        MusicDirector d(seed);
        MusicInput in;
        in.perched = true;
        in.fold = 1; // at rest
        for (double t = 0; t < 120; t += dt)
            CHECK(loudest(d.step(dt, in)) == 0);
        CHECK(loudest(run(d, cruise(), 3.9)) == 0);
        CHECK(loudest(run(d, cruise(), 1)) < 0.2); // softly
        CHECK(run(d, cruise(), 7).calm > 0.9);
        in.fold = 0;
        CHECK(run(d, in, 1).calm > 0.9); // resting later on does not stop it
    }
}

int main() {
    folding_silences_at_once();
    theme_enters_out_of_the_water();
    theme_is_rare();
    flight_picks_the_layers();
    layers_wait_for_the_phrase();
    a_third_or_more_is_silence_and_nothing_jumps();
    theme_enters_when_taking_off_from_the_sea();
    the_player_can_have_no_music();
    folding_is_heard_within_a_fifth_of_a_second();
    the_player_loops_ends_and_never_jumps();
    music_is_heard_over_the_wind();
    nothing_clips();
    without_music_the_wind_is_untouched();
    the_game_begins_with_wind_and_sea();
    return check_result();
}
