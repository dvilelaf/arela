#include "arela/hlsl.h"
#include "arela/ocean.h"
#include "arela/shore.h"
#include "check.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace arela;
using namespace arela::hlsl;

namespace arela::hlsl { // so that the words of the shader are not taken for those of <cmath>
constexpr float kTurn = 6.2831853f;

struct Shore { // the shader, with one smooth stand-in for the noise texture
    std::vector<float4> waves;
    float2 Ahead = float2(0.70710678f, -0.70710678f), Rank, Grain;
    float Pulse = 0.48f, Usual = 1.2f;
    float4 wave(int i) const { return waves[static_cast<size_t>(i)]; }
    float4 pattern(float2 uv) const {
        const float v = 0.5f + 0.5f * sin(uv.x * 40) * cos(uv.y * 40);
        return {v, v, v, 0.5f};
    }
#include "../../unreal/Arela/Scripts/shore.hlsl"

    // One regular swell of this height seen when its crest is `ahead` radians away.
    void regular(float height, float ahead, float distance, float ground, float sand) {
        waves = {{0.0208f * 0.7071f, -0.0208f * 0.7071f, height / 2, kTurn / 4 + ahead}};
        swell(float2(), 0, 1);
        surf(float2(), {distance, ground, 0, 1}, {0.7071f, -0.7071f, sand, 1});
    }
};
} // namespace arela::hlsl

namespace {
void open_sea_is_the_ocean() {
    const Ocean ocean(weather::clearing());
    const double t = 1234.5;
    Shore s;
    for (size_t i = 0; i < ocean.waves().size() / 2; ++i) {
        const Wave &w = ocean.waves()[i];
        s.waves.push_back({float(w.k * w.dir_x), float(w.k * w.dir_y), float(w.amplitude),
                           float(std::remainder(w.phase - w.omega * t, double(kTurn)))});
    }
    double worst = 0, error = 0, energy = 0;
    for (int i = 0; i < 500; ++i) {
        const float2 p(float(i % 23) * 17, float(i % 31) * -13);
        double height = 0;
        for (const float4 &w : s.waves) {
            const double a = w.x * p.x + w.y * p.y + w.w;
            height += w.z * std::sin(a);
        }
        s.swell(p, 0, static_cast<int>(s.waves.size()));
        s.surf(p, {120, -90, 0, 1}, {s.Ahead.x, s.Ahead.y, 0, 1});
        worst = std::max(worst, std::fabs(s.Height - height));
        error += (s.Height - height) * (s.Height - height);
        energy += height * height;
        CHECK(s.Fresh == 0 && s.Lace == 0);
    }
    // The same waves, only with sharper crests and flatter troughs.
    std::printf("open sea: %.2f m of difference at most, %.2f of the height\n", worst,
                std::sqrt(error / energy));
    CHECK(error < 0.35 * 0.35 * energy);
}

void waves_steepen_and_break_in_the_shallows() {
    Shore s;
    const auto measure = [&s](float ground, float &height, float &front, float &foam) {
        float low = 9, high = -9;
        front = foam = 0;
        for (int i = 0; i < 200; ++i) {
            s.regular(1.5f, kTurn * i / 200, 60, ground, 1);
            low = std::min(low, s.Height);
            high = std::max(high, s.Height);
            front = std::max(front, length(s.Slope));
            foam = std::max(foam, s.Fresh);
        }
        height = high - low;
    };
    float deep, shallow, front_deep, front_shallow, foam_deep, foam_shallow;
    measure(-40, deep, front_deep, foam_deep);
    measure(-2.6f, shallow, front_shallow, foam_shallow);
    CHECK(foam_deep == 0 && foam_shallow < 0.1f);
    CHECK(front_shallow > 1.5f * front_deep);
    measure(-1.2f, shallow, front_shallow, foam_shallow);
    CHECK(foam_shallow > 0.8f);
    CHECK(shallow < 1.2f); // it cannot be higher than the water allows
}

void the_wash_climbs_and_drains() {
    Shore s;
    // Beach 12 m inland: dry, then under water, then dry with lace on it.
    const auto at = [&s](float age) {
        s.regular(1.2f, -age * s.Pulse, -12, 0.2f, 1);
        return s.Height - 0.2f;
    };
    CHECK(at(0.3f) < 0);
    CHECK(at(4.5f) > 0.02f);
    at(10.5f);
    CHECK(s.Fresh < 0.2f && s.Lace > 0.05f);
    s.regular(1.2f, -4.5f * s.Pulse, -60, 1.4f, 1); // it does not flood the dunes
    CHECK(s.Height < 1.4f && s.Fresh == 0);
}

void rock_is_struck_once_per_wave() {
    Shore s;
    s.regular(2, -0.1f, 1, -4, 0);
    CHECK(s.Hit > 1 && s.Fresh > 0.7f);
    const float then = s.Fresh;
    s.regular(2, -5 * s.Pulse, 1, -4, 0);
    CHECK(s.Fresh < 0.3f * then && s.Lace > 0.2f);
}

// A straight beach of 4 % along the middle of one tile, with the sea to the east.
ShoreField beach() {
    const std::string dir = "shore_test_tmp";
    std::filesystem::create_directory(dir);
    const auto write = [&dir](const char *name, const auto &numbers) {
        std::ofstream(dir + "/" + name, std::ios::binary)
            .write(reinterpret_cast<const char *>(numbers.data()),
                   static_cast<std::streamsize>(numbers.size() * sizeof(numbers[0])));
    };
    const std::vector<float> head = {0.70710678f, -0.70710678f, 0,  512, 512, 4, 1,
                                     90000,       90000,        32, 2,   2,   0, 1};
    const std::vector<float> tiles = {0, 0, 0, 50};
    std::vector<std::uint16_t> near, far(2 * 2 * 8, 30000);
    const auto put = [&near](double v) {
        near.push_back(static_cast<std::uint16_t>(std::lround(std::clamp(v, 0.0, 1.0) * 65535)));
    };
    for (int row = 0; row < 130; ++row)
        for (int col = 0; col < 130; ++col) {
            const double out = (col - 0.5) * 4 - 256;
            put((std::clamp(out, -120.0, 120.0) + 120) / 240);
            put((-0.04 * out + 64) / 80);
            put(std::max(0.0, 100 - out) / 400); // the swell is slower there
            put(0.25);
            put((0.8 + 8) / 16);
            put((-0.8 + 8) / 16);
            put(row < 65 ? 1 : 0); // sand in the north, rock in the south
            put(1);
        }
    write("head.f32", head);
    write("tiles.f32", tiles);
    write("near.u16", near);
    write("far.u16", far);
    ShoreField field;
    CHECK(field.load(dir));
    std::filesystem::remove_all(dir);
    std::vector<std::array<std::uint8_t, 4>> pattern;
    for (int i = 0; i < 64 * 64; ++i) {
        const auto v = static_cast<std::uint8_t>(127 + 100 * std::sin(i % 64 * kTurn / 64) *
                                                           std::cos(i / 64 * kTurn / 64));
        pattern.push_back({v, v, v, v});
    }
    field.set_pattern(pattern);
    return field;
}

void the_atlas_holds_the_field(const ShoreField &field) {
    const ShoreField::Atlas a = field.atlas();
    CHECK(a.width == 2080 && a.half == 130 && a.height == 262 && a.tiles[3] == 50);
    for (int i = 0; i < 128 * 128; i += 37) { // the centres of the texels, as shore_read.hlsl
        const int col = i % 128, row = i / 128;
        const ShoreField::Point p = field.at(col * 4 + 2, 512 - row * 4 - 2);
        const std::uint16_t *u = &a.texels[(static_cast<size_t>(row + 1) * a.width + col + 1) * 4];
        const std::uint16_t *v = u + static_cast<size_t>(a.half) * a.width * 4;
        CHECK(std::fabs(u[0] / 65535.f * 240 - 120 - p.distance) < 0.01f);
        CHECK(std::fabs(u[2] / 65535.f * 50 - p.extra) < 0.01f);
        CHECK(std::fabs(v[2] / 65535.f - p.sand) < 0.01f);
    }
}

void the_bird_touches_the_same_waves(const ShoreField &field) {
    const Ocean sea(weather::clearing(), 1, &field);
    CHECK(sea.swells() == Ocean::kMaxWaves / 2);
    const double t = 21600.5;
    double worst = 0, low = 9, high = -9;
    for (int i = 0; i < 4000; ++i) {
        const double x = 270 + (i * 37) % 230, y = 20 + (i * 53) % 470;
        const Vec3 d = sea.displacement(x, y, t);
        worst = std::max(worst, std::fabs(sea.height(x + d.x, y + d.y, t) - d.z));
        low = std::min(low, d.z);
        high = std::max(high, d.z);
    }
    std::printf("over a beach: waves from %.2f to %.2f m, height off by %.3f m\n", low, high,
                worst);
    CHECK(worst < 0.1);
    CHECK(high - low > 1);
    // On the dunes there is no water.
    CHECK(sea.height(180, 400, t) < 3);

    // An anchor far away and hours later gives the shader the same place in the texture.
    const Ocean::Frame a = sea.frame(0, 0, t), b = sea.frame(47 * 64, 0, t);
    CHECK(std::fabs(a.grain_x - b.grain_x) < 1e-3);
    CHECK(a.usual > 3 && a.usual < 3.7f);

    double hit = 0;
    for (int i = 0; i < 120; ++i)
        hit = std::max(hit, sea.strike(257, 100, t + i * 0.5).hit);
    CHECK(hit > 1);
    CHECK(sea.strike(257, 400, t).hit < 0.01); // sand
    CHECK(!field.rocks().empty() && field.rocks()[0].out_x > 0.9f && field.rocks()[0].y < 262);

    const auto start = std::chrono::steady_clock::now();
    double total = 0;
    for (int i = 0; i < 20000; ++i)
        total += sea.height(260 + i % 200, i % 500, i * 0.01);
    const double us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start)
            .count() /
        20000;
    std::printf("height by the shore %.2f us (%g)\n", us, total);
    CHECK(us < 50);
}

void nothing_jumps() {
    // Along the shore, in time and across the shoreline: no step in the height of the water.
    Shore s;
    float before = 0, worst = 0;
    for (int i = 0; i < 6000; ++i) {
        s.regular(1.5f, kTurn * i / 6000 * 2, 5, -0.5f, 1);
        if (i)
            worst = std::max(worst, std::fabs(s.Height - before));
        before = s.Height;
    }
    CHECK(worst < 0.03f);
}
} // namespace

int main() {
    open_sea_is_the_ocean();
    waves_steepen_and_break_in_the_shallows();
    the_wash_climbs_and_drains();
    rock_is_struck_once_per_wave();
    nothing_jumps();
    const ShoreField field = beach();
    the_atlas_holds_the_field(field);
    the_bird_touches_the_same_waves(field);
    CHECK(!ShoreField().load("/nowhere"));
    CHECK(ShoreField().at(0, 0).high == 1); // open sea
    return check_result();
}
