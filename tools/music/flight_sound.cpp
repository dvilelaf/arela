// What the game would do in a flight: everything but the music, the music, and its gains; and of
// the first, what are the sea and the wing beats alone.
//   flight_sound <folder of the .s16> <wind.f32> <music.f32> <gains.txt> <sea.f32> <beats.f32> <
//   keys
// A key is "t airspeed fold height rock load flap water", with water 1 = under it, 2 = floating and
// 3 = perched; sound is kept from t = 0 on.
#include "arela/music.h"
#include "arela/soundscape.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char **argv) {
    if (argc != 7)
        return 2;
    std::vector<std::vector<double>> keys;
    for (std::vector<double> k(8); std::cin >> k[0];) {
        for (int i = 1; i < 8; ++i)
            std::cin >> k[i];
        keys.push_back(k);
    }
    arela::MusicFiles files;
    for (int i = 0; i < files.count; ++i) {
        const std::string path = std::string(argv[1]) + "/" + files.names[i] + ".s16";
        std::FILE *f = std::fopen(path.c_str(), "rb");
        if (!f)
            return 1;
        std::fseek(f, 0, SEEK_END);
        files.sound[i].resize(std::ftell(f) / 2);
        std::rewind(f);
        const size_t got = std::fread(files.sound[i].data(), 2, files.sound[i].size(), f);
        std::fclose(f);
        if (got != files.sound[i].size())
            return 1;
    }
    constexpr int rate = 48000, hertz = 120, tick = rate / hertz;
    // The same noise three times: whole, without beats and the sea alone. A player without files
    // does to them what the music does to the wind.
    arela::Soundscape sound(rate, 4), glide(rate, 4), water(rate, 4);
    arela::MusicPlayer bed, glide_bed, water_bed;
    const arela::MusicFiles none;
    for (arela::MusicPlayer *p : {&bed, &glide_bed, &water_bed})
        p->load(&none);
    arela::MusicDirector director(3);
    arela::MusicPlayer player;
    player.load(&files);
    std::vector<float> block(2 * tick), smooth(2 * tick), sea(2 * tick);
    std::FILE *wind = std::fopen(argv[2], "wb"), *music = std::fopen(argv[3], "wb"),
              *gains = std::fopen(argv[4], "w"), *seas = std::fopen(argv[5], "wb"),
              *beats = std::fopen(argv[6], "wb");
    if (!wind || !music || !gains || !seas || !beats || keys.size() < 2)
        return 1;
    double phase = 0;
    size_t k = 0;
    const int first = static_cast<int>(keys.front()[0] * hertz);
    const int last = static_cast<int>(keys.back()[0] * hertz);
    for (int i = first; i < last; ++i) {
        const double t = i / double(hertz);
        while (t >= keys[k + 1][0])
            ++k;
        const double u = (t - keys[k][0]) / (keys[k + 1][0] - keys[k][0]);
        const auto at = [&](int c) { return keys[k][c] + (keys[k + 1][c] - keys[k][c]) * u; };
        phase += 2 * 3.14159265358979 * 3.2 / hertz;
        arela::SoundInput s;
        s.airspeed = at(1);
        s.fold = at(2);
        s.height_over_sea = at(3);
        s.rock_distance = at(4);
        s.load_factor = at(5);
        s.stroke = at(6) * std::sin(phase);
        s.underwater = keys[k][7] == 1;
        s.perched = keys[k][7] == 3;
        s.splash = keys[k][7] == 1 || keys[k][7] == 2;
        s.sea_hs = 3.5; // the weather the game begins with
        s.wind_mps = 7;
        s.coast_pan = 0.4;
        sound.set(s);
        sound.render(block.data(), tick);
        s.stroke = 0;
        glide.set(s);
        glide.render(smooth.data(), tick);
        arela::SoundInput still = s;
        still.airspeed = still.fold = still.wind_mps = 0;
        water.set(still);
        water.render(sea.data(), tick);
        arela::MusicInput m;
        m.airspeed = s.airspeed;
        m.fold = s.fold;
        m.height_over_sea = s.height_over_sea;
        m.rock_distance = s.rock_distance;
        m.underwater = s.underwater;
        m.floating = keys[k][7] == 2;
        m.perched = s.perched;
        const arela::MusicMix &g = director.step(1.0 / hertz, m);
        for (arela::MusicPlayer *p : {&player, &bed, &glide_bed, &water_bed})
            p->set(g);
        std::vector<float> alone = block;
        player.render(block.data(), tick);
        bed.render(alone.data(), tick);
        glide_bed.render(smooth.data(), tick);
        water_bed.render(sea.data(), tick);
        std::transform(block.begin(), block.end(), alone.begin(), block.begin(), std::minus<>());
        if (i < 0)
            continue;
        std::transform(alone.begin(), alone.end(), smooth.begin(), smooth.begin(), std::minus<>());
        std::fwrite(alone.data(), sizeof(float), alone.size(), wind);
        std::fwrite(sea.data(), sizeof(float), sea.size(), seas);
        std::fwrite(smooth.data(), sizeof(float), smooth.size(), beats);
        std::fwrite(block.data(), sizeof(float), block.size(), music);
        std::fprintf(gains, "%.5f %.4f %.4f %.4f %.4f %.4f\n", g.position, g.calm, g.height,
                     g.speed, g.cliff, g.theme);
    }
    return std::fclose(wind) | std::fclose(music) | std::fclose(gains) | std::fclose(seas) |
           std::fclose(beats);
}
