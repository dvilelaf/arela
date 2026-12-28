// Prints the names read from the cameras of a shots file, one per line and tab separated:
// view, name, x, y, size, ink. Usage: names_at <relief.f32> <shots.txt> [aspect]
// With "turn" after the aspect only the first camera is used: it turns 20 degrees a second for 6 s,
// printed 30 times a second.
#include "arela/names.h"
#include "arela/raster.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace arela;

// Near enough to Josefin Sans Light with its letter spacing; the game measures the real one.
static double width(const char *name) {
    int letters = 0;
    for (; *name; ++name)
        letters += (*name & 0xC0) != 0x80;
    return 0.55 * letters;
}

static NameView look(Vec3 eye, double azimuth, double elevation, double fov, double aspect) {
    const double a = azimuth * M_PI / 180, e = elevation * M_PI / 180;
    const Vec3 forward{std::sin(a) * std::cos(e), std::cos(a) * std::cos(e), std::sin(e)};
    const Vec3 right{std::cos(a), -std::sin(a), 0};
    return {eye, forward, right, cross(right, forward), std::tan(fov * M_PI / 360), aspect};
}

static void print(const std::string &view, const PlaceNames &names) {
    for (const NameOnScreen &n : names.shown())
        std::printf("%s\t%s\t%.5f\t%.5f\t%.5f\t%.3f\n", view.c_str(), n.place->name, n.x, n.y,
                    n.size, n.ink);
}

int main(int argc, char **argv) {
    RasterTerrain relief;
    if (argc < 3 || !relief.load(argv[1])) {
        std::fputs("names_at <relief.f32> <shots.txt> [aspect] [turn]\n", stderr);
        return 1;
    }
    const double aspect = argc > 3 ? std::atof(argv[3]) : 16.0 / 9;
    std::ifstream shots(argv[2]);
    double worst = 0, total = 0;
    int frames = 0;
    for (std::string line; std::getline(shots, line);) {
        std::istringstream words(line);
        std::string name;
        double e, n, u, azimuth, elevation, fov;
        if (line[0] == '#' || !(words >> name >> e >> n >> u >> azimuth >> elevation >> fov))
            continue;
        PlaceNames names(places(), width);
        const bool turn = argc > 4;
        for (int i = 0; i < 360; ++i) {
            const double now = azimuth + (turn ? i / 3.0 : 0);
            const auto start = std::chrono::steady_clock::now();
            names.update(look({e, n, u}, now, elevation, fov, aspect), relief, true, 1 / 60.0);
            const std::chrono::duration<double, std::milli> ms =
                std::chrono::steady_clock::now() - start;
            worst = std::max(worst, ms.count());
            total += ms.count();
            ++frames;
            if (turn && i % 2 == 0)
                print(std::to_string(i / 2), names);
        }
        if (turn)
            break;
        print(name, names);
    }
    std::fprintf(stderr, "%.3f ms a frame, %.3f the worst\n", total / frames, worst);
    return 0;
}
