// Writes 60 s of a scripted flight to ~/.cache/arela/shots/sound/ with its spectrogram.
//   render_sound [output directory]
#include "arela/soundscape.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

using namespace arela;

struct Key {
    double t, airspeed, fold, height, rock, load, flap;
};

// cruise, cliff, dive, splash (t = 34), under water, exit (t = 37), calm glide
static const Key script[] = {
    {0, 16, 0, 40, 500, 1, 0},   {10, 17, 0, 35, 300, 1, 0},  {15, 18, 0, 30, 8, 1.5, 0},
    {20, 17, 0, 30, 5, 2, 0},    {24, 16, 0, 80, 200, 1, 1},  {27, 16, 0, 110, 400, 1, 0},
    {30, 28, 1, 70, 400, 1, 0},  {34, 40, 1, 1, 400, 1, 0},   {34.3, 8, 1, -3, 400, 1, 0},
    {37, 8, 0.5, -1, 400, 1, 0}, {37.5, 11, 0, 2, 400, 2, 1}, {43, 14, 0, 14, 400, 1, 1},
    {46, 13, 0, 18, 400, 1, 0},  {60, 13, 0, 8, 400, 1, 0},
};

static void put(std::FILE *f, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i)
        std::fputc(static_cast<int>(v >> (8 * i)) & 0xff, f);
}

int main(int argc, char **argv) {
    const char *home = std::getenv("HOME");
    const std::filesystem::path dir =
        argc > 1 ? argv[1] : std::string(home ? home : ".") + "/.cache/arela/shots/sound";
    std::filesystem::create_directories(dir);
    const std::string wav = (dir / "flight.wav").string();

    constexpr int rate = 48000, tick = rate / 120, ticks = 60 * 120;
    Soundscape sound(rate, 1);
    std::vector<float> block(2 * tick);
    std::FILE *f = std::fopen(wav.c_str(), "wb");
    if (!f) {
        std::perror(wav.c_str());
        return 1;
    }
    const uint32_t bytes = ticks * tick * 4;
    std::fputs("RIFF", f);
    put(f, 36 + bytes, 4);
    std::fputs("WAVEfmt ", f);
    put(f, 16, 4);
    put(f, 1, 2); // PCM
    put(f, 2, 2);
    put(f, rate, 4);
    put(f, rate * 4, 4);
    put(f, 4, 2);
    put(f, 16, 2);
    std::fputs("data", f);
    put(f, bytes, 4);

    double phase = 0;
    size_t k = 0;
    for (int i = 0; i < ticks; ++i) {
        const double t = i / 120.0;
        while (t >= script[k + 1].t)
            ++k;
        const Key &a = script[k], &b = script[k + 1];
        const double u = (t - a.t) / (b.t - a.t);
        const auto mix = [u](double x, double y) { return x + (y - x) * u; };
        SoundInput in;
        in.airspeed = mix(a.airspeed, b.airspeed);
        in.fold = mix(a.fold, b.fold);
        in.height_over_sea = mix(a.height, b.height);
        in.rock_distance = mix(a.rock, b.rock);
        in.load_factor = mix(a.load, b.load);
        phase += 2 * 3.14159265358979 * 3.2 / 120;
        in.stroke = mix(a.flap, b.flap) * std::sin(phase);
        in.bank = t > 12 && t < 22 ? 0.6 : 0;
        in.coast_pan = t > 12 && t < 22 ? 0.8 : 0.3;
        in.sea_hs = 2;
        in.wind_mps = 8;
        in.underwater = t >= 34.05 && t < 37;
        in.splash = t >= 34 && t < 34.1;
        sound.set(in);
        sound.render(block.data(), tick);
        for (float x : block)
            put(f, static_cast<uint32_t>(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767)), 2);
    }
    if (std::fclose(f) != 0)
        return 1;

    const std::string png = (dir / "flight.png").string();
    const std::string cmd = "ffmpeg -v error -y -i '" + wav +
                            "' -lavfi showspectrumpic=s=1600x800:fscale=log '" + png + "'";
    std::printf("%s\n", wav.c_str());
    return std::system(cmd.c_str()) == 0 ? 0 : 1;
}
