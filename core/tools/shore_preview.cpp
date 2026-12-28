// Draws the shore model of Scripts/shore.hlsl over the real coast, without Unreal: four views in
// one picture (30 and 150 m high; oblique on the left, from above on the right).
//   shore_preview <derived folder> <colour of the strip, raw> <limo|cedeira|vilarrube>
//                 <calm|nordes|clearing|storm> <seconds> <fps> <start>  > raw rgb24 of 1920x1080
#include "arela/hlsl.h"
#include "arela/ocean.h"
#include "arela/raster.h"
#include "arela/shore.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

using namespace arela;
using namespace arela::hlsl;

namespace {
constexpr int kWide = 960, kHigh = 540;
constexpr float kTurn = 6.2831853f;

void parallel(int count, const std::function<void(int)> &work) {
    std::vector<std::thread> threads;
    const int n = 10;
    for (int t = 0; t < n; ++t)
        threads.emplace_back([=, &work] {
            for (int i = t; i < count; i += n)
                work(i);
        });
    for (std::thread &t : threads)
        t.join();
}

// ---- The noise texture of the game, as ArelaSea.cpp paints it ----

std::uint32_t hash(std::uint32_t x, std::uint32_t y, std::uint32_t seed) {
    std::uint32_t h = x * 374761393u + y * 668265263u + seed * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = (h ^ (h >> 15)) * 2246822519u;
    return h ^ (h >> 16);
}
float unit(std::uint32_t h) { return static_cast<float>(h) * (1.f / 4294967296.f); }
int wrap(int a, int n) { return (a % n + n) % n; }

float value(float u, float v, int period, std::uint32_t seed) {
    const float x = u * period, y = v * period;
    const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
    const auto at = [&](int a, int b) {
        return unit(hash(wrap(a, period), wrap(b, period), seed));
    };
    const float a = x - i, b = y - j;
    const float s = a * a * a * (a * (a * 6 - 15) + 10), t = b * b * b * (b * (b * 6 - 15) + 10);
    return lerp(lerp(at(i, j), at(i + 1, j), s), lerp(at(i, j + 1), at(i + 1, j + 1), s), t);
}
float fbm(float u, float v, int period, int octaves, std::uint32_t seed) {
    float sum = 0, weight = 0.5f;
    for (int o = 0; o < octaves; ++o, period *= 2, weight *= 0.5f)
        sum += weight * value(u, v, period, seed + o);
    return sum;
}
float walls(float u, float v, int period, std::uint32_t seed) {
    const float x = u * period, y = v * period;
    const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
    float first = 9, second = 9;
    for (int b = j - 1; b <= j + 1; ++b)
        for (int a = i - 1; a <= i + 1; ++a) {
            const std::uint32_t h = hash(wrap(a, period), wrap(b, period), seed);
            const float dx = a + unit(h) - x, dy = b + unit(h * 48271u + 11) - y;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d < first) {
                second = first;
                first = d;
            } else if (d < second) {
                second = d;
            }
        }
    return second - first;
}

struct Noise {
    static constexpr int n = 1024;
    std::vector<float4> pixels = std::vector<float4>(n * n);
    Noise() {
        std::vector<float> c[4];
        for (auto &a : c)
            a.resize(n * n);
        parallel(n, [&](int row) {
            for (int col = 0; col < n; ++col) {
                const float u0 = (col + 0.5f) / n, v0 = (row + 0.5f) / n;
                const float u = u0 + 0.10f * (fbm(u0, v0, 5, 5, 1) - 0.5f);
                const float v = v0 + 0.10f * (fbm(u0, v0, 5, 5, 11) - 0.5f);
                const int i = row * n + col;
                c[0][i] = std::exp(-7 * walls(u, v, 9, 31)) * 0.8f +
                          std::exp(-6 * walls(u, v, 23, 41)) * 0.55f +
                          std::exp(-5 * walls(u, v, 61, 51)) * 0.3f + 1.5f * fbm(u0, v0, 4, 5, 21) +
                          0.35f * fbm(u0, v0, 64, 3, 61);
                c[1][i] = std::exp(-5 * walls(u, v, 97, 71)) * 0.6f + fbm(u0, v0, 24, 5, 81) * 1.6f;
                c[2][i] = fbm(u, v, 4, 6, 91);
                c[3][i] = fbm(u, v, 14, 5, 101);
            }
        });
        parallel(4, [&](int k) {
            std::vector<int> order(n * n);
            std::iota(order.begin(), order.end(), 0);
            std::sort(order.begin(), order.end(), [&](int a, int b) { return c[k][a] < c[k][b]; });
            for (int i = 0; i < n * n; ++i)
                c[k][order[i]] = static_cast<float>(i) / (n * n);
        });
        for (int i = 0; i < n * n; ++i)
            pixels[i] = {c[0][i], c[1][i], c[2][i], c[3][i]};
    }
    float4 at(float2 uv) const {
        const float x = uv.x * n - 0.5f, y = uv.y * n - 0.5f;
        const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
        const float a = x - i, b = y - j;
        const auto px = [this](int c, int r) -> const float4 & {
            return pixels[(r & (n - 1)) * n + (c & (n - 1))];
        };
        const float4 &p = px(i, j), &q = px(i + 1, j), &r = px(i, j + 1), &s = px(i + 1, j + 1);
        const auto mix = [&](float A, float B, float C, float D) {
            return lerp(lerp(A, B, a), lerp(C, D, a), b);
        };
        return {mix(p.x, q.x, r.x, s.x), mix(p.y, q.y, r.y, s.y), mix(p.z, q.z, r.z, s.z),
                mix(p.w, q.w, r.w, s.w)};
    }
};

// ---- The model ----

} // namespace

namespace arela::hlsl { // so that the words of the shader are not taken for those of <cmath>
struct Frame {          // what the game writes in its data texture once per frame
    std::function<float4(float2)> texture;
    std::vector<float4> swell, wind;
    float2 Ahead, Rank, Grain;
    float Pulse, Usual;
};

struct Shore {
    const Frame &frame;
    float2 Ahead, Rank, Grain;
    float Pulse, Usual;
    explicit Shore(const Frame &f)
        : frame(f), Ahead(f.Ahead), Rank(f.Rank), Grain(f.Grain), Pulse(f.Pulse), Usual(f.Usual) {}
    float4 wave(int i) const { return frame.swell[i]; }
    float4 pattern(float2 uv) const { return frame.texture(uv); }
#include "../../unreal/Arela/Scripts/shore.hlsl"
};
} // namespace arela::hlsl

namespace {

struct Colour {
    float r = 0, g = 0, b = 0;
};
Colour operator+(Colour a, Colour b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
Colour operator*(Colour a, float s) { return {a.r * s, a.g * s, a.b * s}; }
Colour operator*(Colour a, Colour b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
Colour mix(Colour a, Colour b, float s) { return a * (1 - s) + b * s; }

Vec3 unit(Vec3 v) { return v * (1 / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z)); }
Vec3 crossed(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct World {
    ShoreField field;
    RasterTerrain strip, limo;
    std::vector<unsigned char> colour;
    Noise noise;
    Vec3 anchor{};
    Vec3 sun = unit(Vec3{-0.72, 0.12, 0.42}); // the west, late in the afternoon

    double ground(double x, double y) const {
        // At sea the floor of the field: that of the strip has steps (docs/shore.md).
        const ShoreField::Point s = field.at(x, y);
        const double land = limo.contains(x, y) ? limo.height(x, y) : strip.height(x, y);
        return lerp(static_cast<float>(land), s.ground, saturate(s.distance / 6 - 0.3f));
    }
    Colour paint(double x, double y) const {
        const int c = std::clamp(static_cast<int>((x + 14848) / 2.5), 0, 8191);
        const int r = std::clamp(static_cast<int>((5120 - y) / 2.5), 0, 8191);
        const unsigned char *p = &colour[(static_cast<size_t>(r) * 8192 + c) * 3];
        const auto linear = [](unsigned char v) { return std::pow(v / 255.f, 2.2f); };
        return {linear(p[0]), linear(p[1]), linear(p[2])};
    }
};

Colour sky(double up) {
    const float t = std::pow(saturate(1 - static_cast<float>(up)), 3.f);
    return mix({0.12f, 0.25f, 0.50f}, {0.62f, 0.66f, 0.68f}, t);
}

struct Wet { // the sea at one point
    float z, fresh, lace, wet;
    float2 slope, slide, swell;
};
Wet sea(const World &w, const Frame &f, double x, double y, bool fine) {
    const ShoreField::Point s = w.field.at(x, y);
    const float2 p(static_cast<float>(x - w.anchor.x), static_cast<float>(y - w.anchor.y));
    Shore m(f);
    m.swell(p, s.extra, static_cast<int>(f.swell.size()));
    m.surf(p, {s.distance, s.ground, s.extra, s.high}, {s.turn_x, s.turn_y, s.sand, s.open});
    Wet out{m.Height, m.Fresh, m.Lace, m.Wet, m.Slope, m.Slide, m.Slope};
    if (fine) {
        const float share = m.wind(s.distance, s.ground, s.open);
        for (const float4 &v : f.wind) {
            const float c = std::cos(v.x * p.x + v.y * p.y + v.w) * v.z * share;
            out.slope = out.slope + float2(v.x * c, v.y * c);
        }
    }
    return out;
}

struct View {
    Vec3 eye, ahead, right, up;
    std::vector<Vec3> rays;
    std::vector<float> land; // distance to the ground
    std::vector<Colour> back;
};

View look(const World &w, Vec3 eye, Vec3 at, Vec3 up) {
    View v{eye, unit(at - eye), {}, {}, {}, {}, {}};
    v.right = unit(crossed(v.ahead, up));
    v.up = crossed(v.right, v.ahead);
    v.rays.resize(kWide * kHigh);
    v.land.assign(kWide * kHigh, 1e9f);
    v.back.resize(kWide * kHigh);
    const double lens = std::tan(75 * kTurn / 720) * 2 / kWide;
    parallel(kHigh, [&](int row) {
        for (int col = 0; col < kWide; ++col) {
            const int i = row * kWide + col;
            const Vec3 ray = unit(v.ahead + v.right * ((col + 0.5 - kWide / 2) * lens) +
                                  v.up * ((kHigh / 2 - row - 0.5) * lens));
            v.rays[i] = ray;
            v.back[i] = sky(std::max(ray.z, 0.0));
            double near = 0, far = -1;
            for (double t = 1; t < 9000;) {
                const Vec3 p = eye + ray * t;
                const double over = p.z - w.ground(p.x, p.y);
                if (over < 0) {
                    far = t;
                    break;
                }
                near = t;
                t += std::max(0.25 + t * 0.002, over * 0.35);
            }
            if (far < 0)
                continue;
            for (int k = 0; k < 12; ++k) {
                const double mid = (near + far) / 2;
                const Vec3 p = eye + ray * mid;
                (p.z < w.ground(p.x, p.y) ? far : near) = mid;
            }
            const Vec3 p = eye + ray * far;
            const double e = 1.5;
            const Vec3 n = unit({w.ground(p.x - e, p.y) - w.ground(p.x + e, p.y),
                                 w.ground(p.x, p.y - e) - w.ground(p.x, p.y + e), 2 * e});
            const float4 grain = w.noise.at(float2(static_cast<float>(std::fmod(p.x, 512.0) / 16),
                                                   static_cast<float>(std::fmod(p.y, 512.0) / 16)));
            const float light = 0.35f + 1.1f * std::max(0.f, static_cast<float>(dot3(n, w.sun)));
            const float steep = smoothstep(0.85f, 0.6f, static_cast<float>(n.z));
            // Under water, plain sand or rock: the old picture of the strip has edges there.
            const ShoreField::Point s = w.field.at(p.x, p.y);
            const Colour bed =
                mix({0.10f, 0.10f, 0.08f}, {0.36f, 0.32f, 0.23f}, 0.35f + 0.65f * s.sand);
            const Colour dry = mix(w.paint(p.x, p.y), bed, smoothstep(-6, 4, s.distance));
            const Colour rock = mix(dry, {0.10f, 0.09f, 0.075f}, steep);
            v.land[i] = static_cast<float>(far);
            v.back[i] = rock * (light * (0.75f + 0.5f * grain.y));
        }
    });
    return v;
}

Colour shade(const World &w, const Frame &f, const View &v, int i) {
    const Vec3 ray = v.rays[i];
    if (ray.z > -0.004)
        return v.back[i];
    double t = -v.eye.z / ray.z;
    if (t > v.land[i] + 40)
        return v.back[i];
    Wet s{};
    for (int k = 0; k < 4; ++k) {
        s = sea(w, f, v.eye.x + ray.x * t, v.eye.y + ray.y * t, k == 3);
        if (k < 3)
            t = (s.z - v.eye.z) / ray.z;
    }
    if (t > v.land[i])
        return v.back[i];
    const Vec3 p = v.eye + ray * t;
    const float2 q(static_cast<float>(p.x - w.anchor.x), static_cast<float>(p.y - w.anchor.y));
    const float px = static_cast<float>(t * 2 * std::tan(75 * kTurn / 720) / kWide);

    // The pattern of the foam: the one of SURFACE in sea.py.
    const float2 r = q - s.slide;
    const auto turned = [](float2 a, float angle, float along, float across) {
        const float c = std::cos(angle), d = std::sin(angle);
        return float2((a.x * c + a.y * d) / along, (a.y * c - a.x * d) / across);
    };
    const float lace = w.noise.at(turned(r, 0.3f, 31, 21)).x;
    const float lace2 = w.noise.at(turned(r, -0.7f, 12.7f, 9.1f)).x;
    const float fine = lerp(w.noise.at(turned(r, 1.1f, 3.7f, 3.7f)).y, 0.5f,
                            smoothstep(0.03f, 0.12f, px)); // as its mip maps
    const float blur = saturate(px / 0.45f - 0.25f);
    const float old = saturate(s.lace * 0.8f), fresh = saturate(s.fresh) * 0.9f;
    const float web = saturate(lace * 0.45f + lace2 * 0.27f + fine * 0.28f);
    const float veil =
        lerp(smoothstep(1 - old, 1.28f - old, web), old * 0.55f, blur) * saturate(0.25f + s.lace);
    const float cap =
        lerp(smoothstep(1 - fresh, 1.3f - fresh, fine * 0.5f + lace2 * 0.2f + lace * 0.3f),
             fresh * 0.8f, blur);
    const float white = saturate(std::max(cap, veil * 0.8f)) * (0.82f + 0.18f * fine);

    const float4 g1 = w.noise.at(turned(q, 0.4f, 9, 7));
    const float4 g2 = w.noise.at(turned(q, -0.9f, 23, 17));
    const float2 small((g1.w - 0.5f) * 0.10f + (g2.w - 0.5f) * 0.10f,
                       (g1.z - 0.5f) * 0.10f + (g2.y - 0.5f) * 0.05f);
    // The lines of the swell from the air, as in SURFACE.
    const float afar = smoothstep(40, 140, static_cast<float>(t));
    const float front = clamp(-dot(s.swell, f.Ahead) * 12, -1, 1) * afar;
    const float back = clamp(1.6f * s.z / f.Usual, -1, 1) * afar *
                       smoothstep(0, 12, w.field.at(p.x, p.y).distance);
    const float2 slope =
        s.slope + s.swell * afar + small * (smoothstep(1.2f, 0.1f, px) * (1 + 0.3f * front));
    const Vec3 n = unit({-slope.x, -slope.y, 1});
    const float facing = std::max(0.02f, static_cast<float>(-dot3(n, ray)));
    Vec3 up = ray + n * (2 * facing);
    up.z = std::max(std::fabs(up.z), 0.03);
    const float mirror = 0.02f + 0.98f * std::pow(1 - facing, 5.f);
    const float glare =
        std::pow(std::max(0.f, static_cast<float>(dot3(unit(up), w.sun))), 180.f) * 6;

    // Water over the ground: its own colour, and the sand that shows through the shallows.
    const float thick = std::max(0.f, static_cast<float>(v.land[i] - t));
    const Colour through{std::exp(-0.42f * thick), std::exp(-0.13f * thick),
                         std::exp(-0.12f * thick)};
    const float milk = saturate(s.lace * 0.5f + s.fresh);
    const float lit = 0.45f + 1.3f * std::max(0.f, static_cast<float>(dot3(n, w.sun)));
    const Colour body = mix({0.012f, 0.055f, 0.075f}, {0.10f, 0.20f, 0.20f}, milk * 0.6f) *
                        (lit * (1 + 0.45f * back));
    const float shine = saturate(thick * 8 + 0.12f * s.wet);
    const float damp = 1 - 0.45f * s.wet;
    const Colour under =
        v.back[i] * damp * through + body * Colour{1 - through.r, 1 - through.g, 1 - through.b};
    const float light = 0.55f + 0.6f * std::max(0.f, static_cast<float>(dot3(n, w.sun)));
    const Colour water = mix(under, sky(up.z) + Colour{1, 0.85f, 0.65f} * glare, mirror * shine);
    return mix(water, Colour{0.92f, 0.93f, 0.93f} * light, white);
}

struct Rock {
    Vec3 at;
    float2 out; // away from land
};

std::vector<Rock> rocks(const World &w, Vec3 middle) {
    std::vector<Rock> out;
    for (double y = middle.y - 400; y < middle.y + 400; y += 3)
        for (double x = middle.x - 400; x < middle.x + 400; x += 3) {
            const auto s = w.field.at(x, y);
            if (std::fabs(s.distance) > 2 || s.sand > 0.5 || s.high < 0.15)
                continue;
            const float2 n(w.field.at(x + 4, y).distance - w.field.at(x - 4, y).distance,
                           w.field.at(x, y + 4).distance - w.field.at(x, y - 4).distance);
            out.push_back({{x, y, 0}, n / std::max(length(n), 0.1f)});
        }
    return out;
}

// Drops thrown where a crest strikes: a function of the time since then, with nothing to remember.
void spray(const World &w, const Frame &f, const View &v, const std::vector<Rock> &all,
           std::vector<Colour> &image) {
    const double lens = kWide / (2 * std::tan(75 * kTurn / 720));
    for (size_t j = 0; j < all.size(); ++j) {
        const Rock &rock = all[j];
        const auto s = w.field.at(rock.at.x, rock.at.y);
        const float2 p(static_cast<float>(rock.at.x - w.anchor.x),
                       static_cast<float>(rock.at.y - w.anchor.y));
        Shore m(f);
        m.swell(p, s.extra, static_cast<int>(f.swell.size()));
        m.surf(p, {s.distance, s.ground, s.extra, s.high}, {s.turn_x, s.turn_y, s.sand, s.open});
        const float power = m.Hit * (0.3f + unit(hash(static_cast<std::uint32_t>(j), 3, 7)));
        if (power < 0.8f || m.Age > 3.5f)
            continue;
        for (std::uint32_t k = 0; k < 16; ++k) {
            const auto u = [&](std::uint32_t n) {
                return unit(hash(static_cast<std::uint32_t>(j), k, n));
            };
            const float rise = std::sqrt(2 * 9.81f * power * (0.3f + 1.6f * u(1)));
            const float age = m.Age - 0.35f * u(2), life = 2.1f * rise / 9.81f;
            if (age < 0 || age > life)
                continue;
            const float out = (0.5f + 2 * u(3)) * age;
            const Vec3 at{rock.at.x + rock.out.x * out + 3 * u(4) + 2.5 * age,
                          rock.at.y + rock.out.y * out + 3 * u(5) - 2.5 * age,
                          rise * age - 4.9 * age * age + 0.5};
            const Vec3 d = at - v.eye;
            const double depth = dot3(d, v.ahead);
            if (depth < 2)
                continue;
            const double cx = kWide / 2 + dot3(d, v.right) / depth * lens;
            const double cy = kHigh / 2 - dot3(d, v.up) / depth * lens;
            const double r = (0.5 + 0.45 * power * (0.35 + age)) / depth * lens;
            const float fade = 0.75f * saturate(age * 8) * (1 - age / life);
            const float2 seed(u(6) * 9, u(7) * 9);
            for (int row = std::max(0, static_cast<int>(cy - r));
                 row <= std::min(kHigh - 1.0, cy + r); ++row)
                for (int col = std::max(0, static_cast<int>(cx - r));
                     col <= std::min(kWide - 1.0, cx + r); ++col) {
                    const float a = static_cast<float>((col - cx) / r),
                                b = static_cast<float>((row - cy) / r);
                    const float in = 1 - a * a - b * b;
                    const size_t i = static_cast<size_t>(row) * kWide + col;
                    if (in <= 0 || depth > v.land[i] + 3)
                        continue;
                    const float torn = w.noise.at(seed + float2(a, b) * 0.11f).x;
                    const float cover =
                        saturate(in * 0.9f + torn * 1.5f - 1.0f) * saturate(in * 2) * fade;
                    image[i] = mix(image[i], {0.86f, 0.87f, 0.87f}, cover);
                }
        }
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 8)
        return 2;
    const std::string dir = argv[1], place = argv[3], sky_name = argv[4];
    const double seconds = std::atof(argv[5]), fps = std::atof(argv[6]), start = std::atof(argv[7]);
    World w;
    w.colour.resize(8192ull * 8192 * 3);
    std::ifstream paint(argv[2], std::ios::binary);
    if (!paint.read(reinterpret_cast<char *>(w.colour.data()),
                    static_cast<std::streamsize>(w.colour.size())) ||
        !w.field.load(dir + "/shore") || !w.strip.load(dir + "/strip/height.f32") ||
        !w.limo.load(dir + "/limo_1m.f32"))
        return 1;
    const Weather weather = sky_name == "calm"     ? weather::calm()
                            : sky_name == "nordes" ? weather::nordes()
                            : sky_name == "storm"  ? weather::storm()
                                                   : weather::clearing();
    const Ocean ocean(weather, 1, &w.field);

    // The nearest shoreline to the place, and the way out to sea.
    Vec3 middle = place == "limo"        ? Vec3{430, 330, 0}
                  : place == "vilarrube" ? Vec3{-12330, -12090, 0}
                                         : Vec3{-10640, -10800, 0};
    for (int i = 0; i < 60; ++i) {
        const auto s = w.field.at(middle.x, middle.y);
        const float2 g(w.field.at(middle.x + 6, middle.y).distance -
                           w.field.at(middle.x - 6, middle.y).distance,
                       w.field.at(middle.x, middle.y + 6).distance -
                           w.field.at(middle.x, middle.y - 6).distance);
        const float size = std::max(length(g), 1e-3f);
        middle = middle - Vec3{g.x / size, g.y / size, 0} * clamp(s.distance, -20, 20) * 0.7;
    }
    const float2 g(w.field.at(middle.x + 60, middle.y).distance -
                       w.field.at(middle.x - 60, middle.y).distance,
                   w.field.at(middle.x, middle.y + 60).distance -
                       w.field.at(middle.x, middle.y - 60).distance);
    const Vec3 out = unit({g.x, g.y, 0}), along{-out.y, out.x, 0}, up{0, 0, 1};
    std::fprintf(stderr, "%s: shore at %.0f %.0f, sea to %.2f %.2f, high %.2f, sand %.2f\n",
                 place.c_str(), middle.x, middle.y, out.x, out.y,
                 w.field.at(middle.x, middle.y).high, w.field.at(middle.x, middle.y).sand);
    w.anchor = {std::floor(middle.x / 64) * 64, std::floor(middle.y / 64) * 64, 0};
    const std::vector<View> views = {
        look(w, middle + out * 45 + along * 55 + up * 30, middle + along * -15, up),
        look(w, middle + out * 10 + up * 30, middle + out * 10, out),
        look(w, middle + out * 230 + along * 230 + up * 150, middle + along * -60, up),
        look(w, middle + out * 45 + up * 150, middle + out * 45, out)};
    const std::vector<Rock> rocky = rocks(w, middle);

    std::vector<std::vector<Colour>> images(4, std::vector<Colour>(kWide * kHigh));
    std::vector<unsigned char> bytes(kWide * kHigh * 4 * 3);
    for (int shot = 0; shot < static_cast<int>(seconds * fps); ++shot) {
        const double t = start + shot / fps;
        Frame f{[&w](float2 uv) { return w.noise.at(uv); }, {}, {}, {}, {}, {}, 0, 0};
        f.Ahead =
            float2(static_cast<float>(w.field.ahead_x()), static_cast<float>(w.field.ahead_y()));
        for (const Wave &v : ocean.waves()) {
            const double phase = std::remainder(
                v.phase + v.k * (v.dir_x * w.anchor.x + v.dir_y * w.anchor.y) - v.omega * t,
                2 * std::acos(-1.0));
            (v.swell ? f.swell : f.wind)
                .push_back({static_cast<float>(v.k * v.dir_x), static_cast<float>(v.k * v.dir_y),
                            static_cast<float>(v.amplitude), static_cast<float>(phase)});
        }
        const Ocean::Frame n = ocean.frame(w.anchor.x, w.anchor.y, t);
        f.Pulse = n.pulse;
        f.Usual = n.usual;
        f.Rank = float2(n.rank_x, n.rank_y);
        f.Grain = float2(n.grain_x, n.grain_y);
        parallel(kHigh * 4, [&](int line) {
            const int v = line / kHigh, row = line % kHigh;
            for (int col = 0; col < kWide; ++col)
                images[v][row * kWide + col] = shade(w, f, views[v], row * kWide + col);
        });
        parallel(4, [&](int v) {
            spray(w, f, views[v], rocky, images[v]);
            for (int row = 0; row < kHigh; ++row)
                for (int col = 0; col < kWide; ++col) {
                    const Colour &c = images[v][row * kWide + col];
                    unsigned char *to =
                        &bytes[((v / 2 * kHigh + row) * 2 * kWide + v % 2 * kWide + col) * 3];
                    const auto film = [](float x) {
                        x = x * 1.15f;
                        x = x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f);
                        return static_cast<unsigned char>(std::pow(saturate(x), 1 / 2.2f) * 255 +
                                                          0.5f);
                    };
                    to[0] = film(c.r);
                    to[1] = film(c.g);
                    to[2] = film(c.b);
                }
        });
        std::fwrite(bytes.data(), 1, bytes.size(), stdout);
    }
    return 0;
}
