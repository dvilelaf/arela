// A bird in grey, moved by a real flight, without the engine or a graphics card.
//
//   python3 tools/blender/gannet/model.py gannet.bin
//   gannet_preview gannet.bin <flight> <from s> <seconds> <view> <out.mp4> [Nor|Rai|Bris]
//
// flight: a telemetry.csv of the game, the orders of a flight.txt, flown again by the core, or
// "glide", a straight one at cruising speed, "perch", 14 s on a rail and the take-off, or "show",
// what each bird does: cruise, turns, a stoop, the pull-out and beats. For another bird, the mesh
// is that of BIRD=<folder> model.py, and that of the gannet is drawn at its size. view: game (the
// camera of ArelaBird), side, top, back, below, front, film (that of the telemetry), rail (from a
// place that does not move) or both (game or rail, with the side in a corner). out "-" draws
// nothing: it writes a table of what moves.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#include "arela/species.h"
#include "arela/windfield.h"
using namespace arela;

namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180, Fps = 60;
constexpr int W = 1920, H = 1080, Over = 2; // drawn at twice the size and averaged

double mix(double a, double b, double k) { return a + (b - a) * k; }
double clampTo(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
double smooth(double lo, double hi, double v) {
    const double k = clampTo((v - lo) / (hi - lo), 0, 1);
    return k * k * (3 - 2 * k);
}
double follow(double seconds, double time) { return 1 - std::exp(-seconds / time); }

struct Flat : Terrain {
    double height(double, double) const override { return -9999; }
};
struct Still : Sea {
    double height(double, double, double) const override { return 0; }
};

Kind kind = Kind::Nor;
const Species &flown() { return species(kind); }
Skeleton rest; // of the mesh

// --- The mesh ------------------------------------------------------------------------------------

struct Mesh {
    int verts = 0, tris = 0;
    std::vector<int> bones; // for each bone of the file, that of GannetPose, or -1 for the root's
    std::vector<Vec3> heads;
    std::vector<float> at, normal, tone, weight;
    std::vector<int> bone, tri;

    explicit Mesh(const char *path) {
        std::ifstream in(path, std::ios::binary);
        std::string line;
        std::getline(in, line);
        int count = 0;
        if (std::sscanf(line.c_str(), "%d %d %d", &count, &verts, &tris) != 3)
            std::exit((std::fprintf(stderr, "no mesh in %s\n", path), 1));
        rest = gannetBones();
        int found = 0;
        for (int i = 0; i < count; ++i) {
            std::getline(in, line);
            std::istringstream words(line);
            std::string name;
            Vec3 h;
            words >> name >> h.x >> h.y >> h.z;
            int is = -1;
            for (int b = 0; b < bone::Count; ++b)
                if (rest[b].name == name)
                    is = b;
            found += is >= 0;
            if (is >= 0)
                rest[is].head = h;
            bones.push_back(is);
            heads.push_back(h);
        }
        if (found != bone::Count)
            std::exit((std::fprintf(stderr, "only %d bones have a match\n", found), 1));
        const auto read = [&](auto &to, int n) {
            to.resize(n);
            in.read(reinterpret_cast<char *>(to.data()), n * 4);
        };
        read(at, verts * 3);
        read(normal, verts * 3);
        read(tone, verts);
        read(bone, verts * 4);
        read(weight, verts * 4);
        read(tri, tris * 3);
        // The gannet stands in for a bird without a model.
        const double wide = *std::max_element(at.begin(), at.end()) * 0.02;
        if (wide > 1.2 * flown().span) {
            const double k = flown().span / wide;
            rest = scaled(rest, k);
            for (float &v : at)
                v = float(v * k);
        }
    }
};

// --- The flight ----------------------------------------------------------------------------------

struct Moment {
    BirdState s;
    FlightInput hands;
    double aimYaw = 0, aimPitch = 0; // degrees, compass
    bool rail = false;
    double eye[7] = {}; // the camera of a telemetry: where it is, yaw, pitch, roll, angle of view
};

Vec3 compass(double yaw, double pitch) {
    return {std::sin(yaw * Deg) * std::cos(pitch * Deg),
            std::cos(yaw * Deg) * std::cos(pitch * Deg), std::sin(pitch * Deg)};
}

std::vector<Moment> fromTelemetry(const char *path, double from, double seconds) {
    std::ifstream in(path);
    std::string line, word;
    std::getline(in, line);
    std::map<std::string, int> column;
    std::istringstream head(line);
    while (std::getline(head, word, ','))
        column.emplace(word, int(column.size()));
    std::vector<std::vector<double>> rows;
    while (std::getline(in, line)) {
        std::vector<double> row;
        std::istringstream words(line);
        while (std::getline(words, word, ','))
            row.push_back(std::atof(word.c_str()));
        if (row.size() == column.size() && row[0] > from - 1 && row[0] < from + seconds + 1)
            rows.push_back(row);
    }
    std::vector<Moment> all;
    const FlightParams &params = flown().flight;
    double phase = 0, bankBefore = 0;
    std::size_t i = 0;
    for (double t = from; t < from + seconds; t += 1 / Fps) {
        while (i + 2 < rows.size() && rows[i + 1][0] <= t)
            ++i;
        const auto &a = rows[i], &b = rows[i + 1];
        const double k = clampTo((t - a[0]) / std::max(b[0] - a[0], 1e-6), 0, 1);
        const auto get = [&](const char *name) {
            const int c = column.at(name);
            return mix(a[c], b[c], k);
        };
        const auto angle = [&](const char *name, double whole) {
            const int c = column.at(name);
            return a[c] + std::remainder(b[c] - a[c], whole) * k;
        };
        Moment m;
        BirdState &s = m.s;
        s.pos = {get("east"), get("north"), get("up")};
        s.vel = {get("vx"), get("vy"), get("vz")};
        s.airspeed = get("airspeed");
        s.loadFactor = get("load");
        s.bank = angle("bank", 2 * Pi);
        s.fold = get("fold");
        s.stroke = get("stroke");
        s.mode = BirdMode(int(a[column.at("mode")]));
        s.pathForward = normalized(Vec3{get("hx"), get("hy"), get("hz")});
        const Vec3 &f = s.pathForward;
        const Vec3 level = normalized(Vec3{0, 0, 1} - f * f.z), right = cross(f, level);
        s.pathUp = level * std::cos(s.bank) + right * std::sin(s.bank);
        s.forward = f;
        s.up = s.pathUp;
        s.right = cross(f, s.up);
        s.rollRate = all.empty() ? 0 : std::remainder(s.bank - bankBefore, 2 * Pi) * Fps;
        bankBefore = s.bank;
        if (s.stroke > 0.03 || phase > 0) { // as Flight::wings
            const double next = phase + 2 * Pi * params.flapHertz * (0.7 + 0.3 * s.stroke) / Fps;
            phase = next < 2 * Pi ? next : s.stroke > 0.03 ? next - 2 * Pi : 0;
        }
        s.flapPhase = phase;
        m.hands.roll = get("roll");
        m.hands.pitch = get("pitch");
        m.hands.brake = a[column.at("brake")] > 0;
        const char *eye[7] = {"cam_e",     "cam_n",    "cam_up", "cam_yaw",
                              "cam_pitch", "cam_roll", "cam_fov"};
        for (int j = 0; j < 7; ++j)
            m.eye[j] = j == 3 ? angle(eye[j], 360) : get(eye[j]);
        m.aimYaw = angle("aim_yaw", 360);
        m.aimPitch = get("aim_pitch");
        all.push_back(m);
    }
    return all;
}

// Straight and level at its cruise: nothing in the flight moves the bird, only its own life does.
std::vector<Moment> straight(double seconds) {
    std::vector<Moment> all(std::size_t(seconds * Fps));
    for (std::size_t i = 0; i < all.size(); ++i) {
        BirdState &s = all[i].s;
        const double speed = flown().flight.cruiseSpeed;
        s.vel = {0, speed, -1.5};
        s.pos = {0, speed * i / Fps, 60 - 1.5 * i / Fps};
        s.airspeed = speed;
        s.pathForward = s.forward = normalized(s.vel);
        s.pathUp = s.up = cross(s.right, s.forward);
        all[i].aimPitch = -3;
    }
    return all;
}

// On a rail 100 m up, in the wind, and off it after 14 s.
struct Post : Terrain {
    double height(double x, double y) const override {
        return std::fabs(x) < 0.6 && std::fabs(y) < 0.6 ? 100 : 20;
    }
};
std::vector<Moment> perching(const Wind &wind, double from, double seconds) {
    Flight bird;
    Post land;
    Still sea;
    bird.params = flown().flight;
    BirdState s;
    s.mode = BirdMode::Perched;
    s.pos = {0, 0, 100 + Flight::footHeight};
    s.flare = 1;
    bird.restore(s);
    std::vector<Moment> all;
    double t = 0;
    while (t < from + seconds) {
        Moment m;
        m.hands.flap = t > 14;
        for (int i = 0; i < 2; ++i, t += Flight::dt)
            bird.step(m.hands, land, wind, sea, t);
        m.s = bird.state();
        const Vec3 &f = m.s.pathForward;
        m.aimYaw = std::atan2(f.x, f.y) / Deg;
        m.aimPitch = 0;
        m.rail = true;
        if (t > from)
            all.push_back(m);
    }
    return all;
}

// The mouse and keys of a flight.txt, as AArelaBird::Steer reads them.
std::vector<Moment> fromOrders(const char *path, const Wind &wind, double from, double seconds) {
    std::ifstream in(path);
    std::string line;
    Flight bird;
    Flat land;
    Still sea;
    bird.params = flown().flight;
    double yaw = 0, pitch = 0, t = 0;
    std::vector<Moment> all;
    while (std::getline(in, line)) {
        if (line.compare(0, 5, "start") == 0) {
            Vec3 p;
            double azimuth, speed;
            std::sscanf(line.c_str(), "start %lf %lf %lf %lf %lf", &p.x, &p.y, &p.z, &azimuth,
                        &speed);
            bird.reset(p, compass(azimuth, 0) * speed);
            yaw = azimuth;
        }
        double n[11];
        std::istringstream words(line);
        int got = 0;
        while (got < 11 && words >> n[got])
            ++got;
        if (got < 11)
            continue;
        Moment m;
        for (int i = 0; i < int(n[0]); ++i, t += Flight::dt) {
            yaw += n[1] * 0.09;
            pitch = clampTo(pitch + n[2] * 0.09, -88, 80);
            m.hands = steerToward(bird.state(), compass(yaw, pitch), bird.params);
            if (std::fabs(n[3]) > 0.1) {
                m.hands.roll = n[3];
                const Vec3 &f = bird.state().pathForward;
                yaw = std::atan2(f.x, f.y) / Deg;
            }
            m.hands.flap = n[4];
            m.hands.fold = n[5];
            m.hands.brake = int(n[10]) & 2;
            m.hands.acro = int(n[10]) & 1;
            bird.step(m.hands, land, wind, sea, t);
        }
        m.s = bird.state();
        m.aimYaw = yaw;
        m.aimPitch = pitch;
        if (t >= from && t < from + seconds)
            all.push_back(m);
    }
    return all;
}

// What each bird does, from 600 m: 6 s of cruise, 4 of beats, turns to both sides, a stoop of 5 s,
// and out of it.
std::vector<Moment> showing(const Wind &wind, double from, double seconds) {
    Flight bird;
    Flat land;
    Still sea;
    bird.params = flown().flight;
    bird.reset({0, 0, 600}, {0, flown().flight.cruiseSpeed, 0});
    double yaw = 0, pitch = 0, t = 0;
    std::vector<Moment> all;
    while (t < from + seconds) {
        Moment m;
        for (int i = 0; i < 2; ++i, t += Flight::dt) {
            const bool stoops = t > 19 && t < 24;
            yaw += t > 10 && t < 14 ? 60 * Flight::dt : t > 14 && t < 19 ? -80 * Flight::dt : 0;
            pitch += ((stoops ? -76 : 0) - pitch) * follow(Flight::dt, 0.22);
            m.hands = steerToward(bird.state(), compass(yaw, pitch), bird.params);
            m.hands.flap = (t > 6 && t < 10) || t > 28;
            m.hands.fold = stoops;
            bird.step(m.hands, land, wind, sea, t);
        }
        m.s = bird.state();
        m.aimYaw = yaw;
        m.aimPitch = pitch;
        if (t > from)
            all.push_back(m);
    }
    return all;
}

// --- Cameras -------------------------------------------------------------------------------------

struct Camera {
    Vec3 at, ahead, right, up;
    double focal; // half widths per tangent
};

Camera aimed(const Vec3 &at, const Vec3 &ahead, double roll, double fov) {
    Camera c;
    c.at = at;
    c.ahead = normalized(ahead);
    const Vec3 r = normalized(cross(c.ahead, Vec3{0, 0, 1})), u = cross(r, c.ahead);
    c.right = r * std::cos(roll) - u * std::sin(roll);
    c.up = u * std::cos(roll) + r * std::sin(roll);
    c.focal = 1 / std::tan(fov / 2 * Deg);
    return c;
}

// AArelaBird::MoveCamera, for a mouse and without the shake.
struct GameCamera {
    double yaw = 0, pitch = 0, distance = 3.2, fov = 75, roll = 0, diving = 0, side = 1, over = 1,
           perched = 0;
    Vec3 speed{0, 0, 0};
    bool begun = false;

    Camera move(const Moment &m) {
        constexpr double dt = 1 / Fps;
        const Framing &own = flown().framing;
        const BirdState &s = m.s;
        if (!begun) {
            yaw = m.aimYaw;
            pitch = m.aimPitch;
            speed = s.vel;
            perched = s.mode == BirdMode::Perched;
            begun = true;
        }
        yaw += std::remainder(m.aimYaw - yaw, 360) * follow(dt, 0.28 * 0.35 * own.turn);
        pitch += (clampTo(m.aimPitch, -80, 55) - pitch) * follow(dt, 0.28 * 0.35 * own.turn);
        const double v = length(s.vel), fast = smooth(14 * own.pace, 40 * own.pace, v);
        const bool figure = s.figure != Figure::None;
        const Vec3 course = figure ? s.figureAxis * v : s.vel;
        const bool dives = s.fold > 0.7 && s.airspeed > 18;
        diving += ((dives ? 1 : 0) - diving) * follow(dt, 0.6);
        distance +=
            (own.near * mix(mix(3.2, 3.6, fast) * mix(1, 0.5, figure ? 0 : s.fold), 1.9, perched) -
             distance) *
            follow(dt, 0.4);
        fov += (mix(75, 88 + own.fovDive, fast) - fov) * follow(dt, 0.35);
        roll += ((figure ? 0 : 16 * std::sin(s.bank)) - roll) * follow(dt, 0.35);
        if (!figure && std::fabs(s.bank) > 0.45)
            side = s.bank > 0 ? 1 : -1;
        over += (side - over) * follow(dt, 1.1);
        const bool stands = s.mode == BirdMode::Perched;
        perched += (stands - perched) * follow(dt, stands ? 1.1 : 0.5);
        const double open = (1 - diving) * (1 - perched);
        const double share = 0.95 - 0.10 * clampTo((pitch + 80) / 60, 0, 1);
        const double p = clampTo(pitch * share - mix(4, 13, open), -80, 70) - 7 * perched;
        speed = speed + (course - speed) * follow(dt, 0.45);
        Vec3 late = (speed - course) * 0.10;
        if (length(late) > 0.6)
            late = normalized(late) * 0.6;
        late = late * own.near;
        if (late.z < 0)
            late.z *= own.sinks;
        const double aside = (40 * diving + 15 * over * open) * Deg,
                     high = own.near * mix(mix(0.95, 0.45, perched), 0.3, diving);
        const Vec3 view = compass(yaw, p), right = compass(yaw + 90, 0);
        const Vec3 back = view * std::cos(aside) - right * std::sin(aside);
        const Vec3 arm = Vec3{0, 0, high * std::pow(std::cos(p * Deg), 2)} +
                         late * (1 - 0.7 * s.fold) - back * distance;
        const double turn = (24 * diving + 9 * over * open) * Deg;
        return aimed(s.pos - s.figureOffset * 0.75 + arm,
                     view * std::cos(turn) - right * std::sin(turn), roll * Deg, fov);
    }
};

Camera beside(const Moment &m, const std::string &view) {
    const BirdState &s = m.s;
    const double k = flown().span / 1.8;
    if (view == "side")
        return aimed(s.pos + (s.right * -3.0 + s.up * 0.5 - s.forward * 0.6) * k,
                     s.right * 3.0 - s.up * 0.5 + s.forward * 0.6, 0, 34);
    if (view == "film") // of a telemetry: the camera it had
        return aimed({m.eye[0], m.eye[1], m.eye[2]}, compass(m.eye[3], m.eye[4]), m.eye[5] * Deg,
                     m.eye[6]);
    if (view == "rail") { // where the game begins: it looks after the bird from its place
        const Vec3 at{0.9, 3.4, 100.7};
        return aimed(at, s.pos + Vec3{0, 0, 0.12} - at, 0, 32);
    }
    if (view == "back") { // from behind and above, as the game sees a dive
        const Vec3 to = s.forward * 1.5 - s.up * 1.5;
        Camera b = aimed(s.pos - to * k, to, 0, 42);
        b.ahead = normalized(to);
        b.right = s.right;
        b.up = normalized(s.forward + s.up);
        return b;
    }
    if (view == "below") // and a little from the front, as the game sees a stoop that ends
        return aimed(s.pos + (s.forward * 1.2 - s.up * 3 + s.right * 0.8) * k,
                     s.forward * -1.2 + s.up * 3 - s.right * 0.8, 0, 34);
    if (view == "front")
        return aimed(s.pos + (s.forward * 3.2 + s.up * 0.3) * k, s.forward * -3.2 - s.up * 0.3, 0,
                     42);
    Camera c =
        aimed(s.pos + s.up * 3.2 * k, s.up * -1 + s.forward * 1e-3, 0, 42); // top: bill upwards
    c.ahead = s.up * -1;
    c.right = s.right;
    c.up = s.forward;
    return c;
}

// --- The picture ---------------------------------------------------------------------------------

const Vec3 Sun = normalized(Vec3{-0.55, 0.35, 0.62});

float hash(int x, int y) {
    unsigned n = unsigned(x) * 374761393u + unsigned(y) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return float((n ^ (n >> 16)) & 0xffff) / 65535.f;
}
float patches(double x, double y) {
    const double fx = std::floor(x), fy = std::floor(y), kx = smooth(0, 1, x - fx),
                 ky = smooth(0, 1, y - fy);
    const int i = int(fx), j = int(fy);
    return float(
        mix(mix(hash(i, j), hash(i + 1, j), kx), mix(hash(i, j + 1), hash(i + 1, j + 1), kx), ky));
}

struct Canvas {
    int w, h;
    std::vector<float> depth, tone;
    Canvas(int w_, int h_) : w(w_), h(h_), depth(w_ * h_), tone(w_ * h_) {}
};

// Calls draw(pixel, 1/depth, a, b, c) for the pixels of a triangle, with weights that respect
// depth.
template <class F>
void fill(Canvas &c, const double (&x)[3], const double (&y)[3], const double (&q)[3], F draw) {
    const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (std::fabs(area) < 1e-9)
        return;
    const int x0 = std::max(0, int(std::ceil(std::min({x[0], x[1], x[2]}) - 0.5))),
              x1 = std::min(c.w - 1, int(std::floor(std::max({x[0], x[1], x[2]}) - 0.5))),
              y0 = std::max(0, int(std::ceil(std::min({y[0], y[1], y[2]}) - 0.5))),
              y1 = std::min(c.h - 1, int(std::floor(std::max({y[0], y[1], y[2]}) - 0.5)));
    for (int j = y0; j <= y1; ++j)
        for (int i = x0; i <= x1; ++i) {
            const double px = i + 0.5, py = j + 0.5;
            const double a = ((x[1] - px) * (y[2] - py) - (x[2] - px) * (y[1] - py)) / area,
                         b = ((x[2] - px) * (y[0] - py) - (x[0] - px) * (y[2] - py)) / area,
                         d = 1 - a - b;
            if (a < 0 || b < 0 || d < 0)
                continue;
            const double near = a * q[0] + b * q[1] + d * q[2];
            float &z = c.depth[j * c.w + i];
            if (near <= z)
                continue;
            z = float(near);
            draw(j * c.w + i, a * q[0] / near, b * q[1] / near, d * q[2] / near);
        }
}

struct Shape {
    std::array<Quat, bone::Count> turn;
    std::array<Vec3, bone::Count> head; // where each joint is, cm, bird axes
    std::array<double, bone::Count> scale;
};

Shape shaped(const GannetPose &pose) {
    Shape s;
    s.turn = pose.turn;
    for (int b = 0; b < bone::Count; ++b) {
        const int p = rest[b].parent;
        s.head[b] = p < 0 ? rest[b].head + pose.shift
                          : s.head[p] + rotate(s.turn[p], rest[b].head - rest[p].head) * s.scale[p];
        if (b == bone::FootL || b == bone::FootR)
            s.head[b] = s.head[b] + rotate(s.turn[p], pose.hips);
        const bool closed = b >= bone::ClosedL && b <= bone::ClosedTipR;
        s.scale[b] = closed ? std::sqrt(pose.shut) : b >= bone::Wing ? std::sqrt(1 - pose.shut) : 1;
    }
    return s;
}

void draw(const Mesh &mesh, const Shape &shape, const Moment &m, const Camera &cam, Canvas &canvas,
          Canvas &shade, std::vector<unsigned char> &out) {
    const int n = mesh.verts, w = canvas.w, h = canvas.h;
    const BirdState &s = m.s;
    std::vector<Vec3> at(n), normal(n);
    for (int v = 0; v < n; ++v) {
        const Vec3 p{mesh.at[3 * v], mesh.at[3 * v + 1], mesh.at[3 * v + 2]},
            u{mesh.normal[3 * v], mesh.normal[3 * v + 1], mesh.normal[3 * v + 2]};
        Vec3 q{0, 0, 0}, o{0, 0, 0};
        for (int k = 0; k < 4; ++k) {
            const double share = mesh.weight[4 * v + k];
            if (share <= 0)
                continue;
            const int file = mesh.bone[4 * v + k], b = mesh.bones[file];
            const int use = b < 0 ? int(bone::Head) : b; // the jaw
            const Vec3 from = rest[use].head;
            q = q +
                (shape.head[use] + rotate(shape.turn[use], p - from) * shape.scale[use]) * share;
            o = o + rotate(shape.turn[use], u) * share;
        }
        const auto world = [&](const Vec3 &a) {
            return s.forward * a.x - s.right * a.y + s.up * a.z;
        };
        at[v] = world(q) * 0.01;
        normal[v] = normalized(world(o));
    }
    // The shadow the bird throws on itself.
    std::fill(shade.depth.begin(), shade.depth.end(), -1e9f);
    const Vec3 sr = normalized(cross(Sun, Vec3{0, 0, 1})), su = cross(sr, Sun);
    const double scale = shade.w / 2.4;
    const auto onShade = [&](const Vec3 &p) {
        return Vec3{dot(p, sr) * scale + shade.w / 2, dot(p, su) * scale + shade.h / 2,
                    dot(p, Sun)};
    };
    for (int t = 0; t < mesh.tris; ++t) {
        double x[3], y[3], z[3];
        for (int k = 0; k < 3; ++k) {
            const Vec3 p = onShade(at[mesh.tri[3 * t + k]]);
            x[k] = p.x, y[k] = p.y, z[k] = p.z + 10;
        }
        fill(shade, x, y, z, [](int, double, double, double) {});
    }

    std::fill(canvas.depth.begin(), canvas.depth.end(), 0.f);
    const auto onPicture = [&](const Vec3 &world, int k, double(&x)[3], double(&y)[3],
                               double(&q)[3]) {
        const Vec3 p = world - cam.at;
        const double z = dot(p, cam.ahead), f = cam.focal * w / 2;
        q[k] = 1 / z;
        x[k] = w / 2.0 + dot(p, cam.right) * f / z;
        y[k] = h / 2.0 - dot(p, cam.up) * f / z;
        return z > 0.05;
    };
    const double focal = cam.focal * w / 2;
    const Vec3 eye = cam.at - s.pos;
    for (int j = 0; j < h; ++j) // sky and sea, one sample for each final pixel is enough
        for (int i = 0; i < w; i += Over) {
            if (j % Over) {
                canvas.tone[j * w + i] = canvas.tone[(j - 1) * w + i];
                canvas.tone[j * w + i + 1] = canvas.tone[(j - 1) * w + i];
                continue;
            }
            const Vec3 d = normalized(cam.ahead * focal + cam.right * (i + 1 - w / 2.0) -
                                      cam.up * (j + 1 - h / 2.0));
            double tone = mix(0.62, 0.40, smooth(0, 0.6, d.z));
            if (d.z < 0 && cam.at.z > 0) {
                const double far = -cam.at.z / d.z;
                const Vec3 p = cam.at + d * far;
                double water = 0;
                for (const double size : {400.0, 90.0, 20.0, 5.0}) {
                    const double seen = smooth(1.0, 6.0, size * w / Over / far * -d.z);
                    water += seen * (patches(p.x / size, p.y / size) - 0.5);
                }
                tone = mix(0.25 + 0.10 * water, 0.60, smooth(500, 12000, far));
            }
            canvas.tone[j * w + i] = canvas.tone[j * w + i + 1] = float(tone);
        }
    if (m.rail) // a round bar across the feet
        for (int side = 0; side < 16; ++side)
            for (int half = 0; half < 2; ++half) {
                const double a = side * Pi / 8, b = a + Pi / 8;
                const auto corner = [&](double turn, double end) {
                    // it stands across the wind of this weather
                    const Vec3 along{0.68, 0.73, 0}, out{-0.73, 0.68, 0};
                    return along * end + out * (0.02 + 0.025 * std::cos(turn)) +
                           Vec3{0, 0, 99.985 + 0.025 * std::sin(turn)};
                };
                const Vec3 p[3] = {corner(half ? b : a, half ? 2 : -2), corner(b, -2),
                                   corner(a, 2)};
                double x[3], y[3], q[3];
                bool seen = true;
                for (int k = 0; k < 3; ++k)
                    seen &= onPicture(p[k], k, x, y, q);
                const double sun =
                    std::max(0.0, dot({-0.73 * std::cos(a), 0.68 * std::cos(a), std::sin(a)}, Sun));
                if (seen)
                    fill(canvas, x, y, q, [&](int pixel, double, double, double) {
                        canvas.tone[pixel] = float(0.10 + 0.25 * sun);
                    });
            }
    for (int t = 0; t < mesh.tris; ++t) {
        const int *v = &mesh.tri[3 * t];
        double x[3], y[3], q[3];
        bool behind = false;
        for (int k = 0; k < 3; ++k) {
            const Vec3 p = at[v[k]] - eye;
            const double z = dot(p, cam.ahead);
            behind |= z < 0.05;
            q[k] = 1 / z;
            x[k] = w / 2.0 + dot(p, cam.right) * focal * q[k];
            y[k] = h / 2.0 - dot(p, cam.up) * focal * q[k];
        }
        if (behind)
            continue;
        const Vec3 face = cross(at[v[1]] - at[v[0]], at[v[2]] - at[v[0]]);
        const bool back = dot(face, at[v[0]] - eye) > 0;
        fill(canvas, x, y, q, [&](int pixel, double a, double b, double c) {
            Vec3 u = normalized(normal[v[0]] * a + normal[v[1]] * b + normal[v[2]] * c);
            if (back) // as the engine lights the back of a face
                u = u * -1;
            const Vec3 p = at[v[0]] * a + at[v[1]] * b + at[v[2]] * c;
            const Vec3 l = onShade(p + u * 0.012);
            const int sx = int(l.x), sy = int(l.y);
            double lit = 0;
            for (int k = 0; k < 4; ++k) {
                const int i = sx + k % 2, j = sy + k / 2;
                lit += i < 0 || j < 0 || i >= shade.w || j >= shade.h ||
                               shade.depth[j * shade.w + i] < l.z + 10.008
                           ? 0.25
                           : 0;
            }
            const double tone = mesh.tone[v[0]] * a + mesh.tone[v[1]] * b + mesh.tone[v[2]] * c;
            const double sun = std::max(0.0, dot(u, Sun)) * lit;
            const double through = 0.18 * std::max(0.0, -dot(u, Sun)); // thin feathers
            canvas.tone[pixel] = float(tone * (0.36 + 0.10 * u.z + 0.62 * sun + through));
        });
    }
    const int width = w / Over, high = h / Over;
    for (int j = 0; j < high; ++j)
        for (int i = 0; i < width; ++i) {
            double sum = 0;
            for (int b = 0; b < Over; ++b)
                for (int a = 0; a < Over; ++a)
                    sum += canvas.tone[(j * Over + b) * w + i * Over + a];
            out[j * width + i] =
                (unsigned char)(255 * std::pow(clampTo(sum / (Over * Over), 0, 1), 1 / 2.2));
        }
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 7 && argc != 8) {
        std::puts("gannet_preview <mesh> <telemetry.csv | flight.txt> <from> <seconds> "
                  "<game|side|top|front|rail|both> <out.mp4 | -> [Nor|Rai|Bris]");
        return 2;
    }
    kind = kindOf(argc > 7 ? argv[7] : "");
    const Mesh mesh(argv[1]);
    const Flat land;
    const TerrainWind wind(land, weather::clearing(), -1000, -1000, 1000, 1000);
    const double from = std::atof(argv[3]), seconds = std::atof(argv[4]);
    const std::string file = argv[2], view = argv[5], out = argv[6];
    const bool table = file.size() > 4 && file.substr(file.size() - 4) == ".csv";
    // The springs need a moment to settle, which is not drawn.
    const double warm =
        file == "glide" || file == "perch" || file == "show" ? 1.5 : std::min(from, 1.5);
    const std::vector<Moment> all = file == "glide"   ? straight(seconds + warm)
                                    : file == "perch" ? perching(wind, from, seconds + warm)
                                    : file == "show"  ? showing(wind, from, seconds + warm)
                                    : table
                                        ? fromTelemetry(argv[2], from - warm, seconds + warm)
                                        : fromOrders(argv[2], wind, from - warm, seconds + warm);
    const int skip = int(warm * Fps + 0.5), frames = int(all.size());
    std::vector<Shape> shapes;
    std::vector<Camera> cameras;
    GannetPose pose(flown().plumage, rest);
    GameCamera game;
    double fastest = 0;
    for (int i = 0; i < frames; ++i) {
        pose.step(all[i].s, all[i].hands, wind, i / Fps, 1 / Fps);
        const Quat before =
            shapes.empty() ? Quat{} : shapes.back().turn[bone::of(bone::Tip + 9, 0)];
        shapes.push_back(shaped(pose));
        const Quat now = shapes.back().turn[bone::of(bone::Tip + 9, 0)];
        const double same =
            std::fabs(now.w * before.w + now.x * before.x + now.y * before.y + now.z * before.z);
        if (i > skip)
            fastest = std::max(fastest, 2 * std::acos(std::min(1.0, same)) / Deg);
        cameras.push_back(game.move(all[i]));
        if (view == "both" && all[i].rail)
            cameras.back() = beside(all[i], "rail");
        else if (view != "game" && view != "both")
            cameras.back() = beside(all[i], view);
    }

    // How far the tips of three primaries move in the picture, as seen from their own hand.
    std::printf("fastest wingtip: %.1f degrees in a frame\n", fastest);
    for (const int feather : {1, 5, 9}) {
        double sum = 0, square = 0, most = 0, last = 0;
        int n = 0;
        for (int i = skip; i < frames; ++i) {
            const int tip = bone::of(bone::Tip + feather, false),
                      root = bone::of(bone::Wrist, false);
            const Vec3 end =
                shapes[i].head[tip] +
                rotate(shapes[i].turn[tip], (rest[tip].head - rest[tip - 10].head) * 1.38);
            const Vec3 stiff =
                shapes[i].head[root] +
                rotate(shapes[i].turn[root], rest[tip].head +
                                                 (rest[tip].head - rest[tip - 10].head) * 1.38 -
                                                 rest[root].head);
            const double cm = dot(end - stiff, {0, 0, 1});
            const double pixels = cm * 0.01 * cameras[i].focal * W / 2 / game.distance;
            sum += pixels, square += pixels * pixels, ++n;
            if (i > skip)
                most = std::max(most, std::fabs(pixels - last));
            last = pixels;
        }
        const double mean = sum / n;
        std::printf("primary %d: %.1f px of play at 1920 wide, %.1f px at most in a frame\n",
                    feather, std::sqrt(std::max(0.0, square / n - mean * mean)), most);
    }
    if (out == "-") {
        const auto rise = [](const Quat &q, const Vec3 &v) {
            return std::asin(clampTo(rotate(q, v).z, -1, 1)) / Deg;
        };
        std::puts("t,hand_l,hand_r,sweep_l,sweep_r,tip_l,tip_r,p4,roll,pitch,heave,head_z,head_yaw,"
                  "tail,fold,stroke,load");
        for (int i = skip; i < frames; ++i) {
            const Shape &s = shapes[i];
            const auto of = [&](int part, bool right) { return s.turn[bone::of(part, right)]; };
            const auto swept = [&](bool right) {
                const Vec3 v = rotate(of(bone::Wrist, right), {0, right ? -1.0 : 1.0, 0});
                return std::atan2(-v.x, std::fabs(v.y)) / Deg;
            };
            const Vec3 bill = rotate(s.turn[bone::Head], {1, 0, 0});
            std::printf(
                "%.3f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,"
                "%.2f,%.2f\n",
                (i - skip) / Fps, rise(of(bone::Wrist, false), {0, 1, 0}),
                rise(of(bone::Wrist, true), {0, -1, 0}), swept(false), swept(true),
                s.head[bone::of(bone::Tip + 9, false)].z, s.head[bone::of(bone::Tip + 9, true)].z,
                s.head[bone::of(bone::Tip + 4, false)].z, rise(s.turn[bone::Body], {0, 1, 0}),
                rise(s.turn[bone::Body], {1, 0, 0}), s.head[bone::Body].z, s.head[bone::Head].z,
                std::atan2(bill.y, bill.x) / Deg, rise(s.turn[bone::Tail], {-1, 0, 0}),
                all[i].s.fold, all[i].s.stroke, all[i].s.loadFactor);
        }
        return 0;
    }

    const bool both = view == "both";
    constexpr int Small = 720, SmallHigh = 405; // the corner
    char order[512];
    std::snprintf(
        order, sizeof order,
        "ffmpeg -loglevel error -y -f rawvideo -pix_fmt gray -s %dx%d -r 60 -i - -c:v libx264 "
        "-threads 4 -preset fast -crf 19 -pix_fmt yuv420p '%s'",
        W, H, out.c_str());
    FILE *film = popen(order, "w");
    if (!film)
        return 1;
    constexpr int Threads = 4;
    std::vector<std::vector<unsigned char>> pictures(Threads, std::vector<unsigned char>(W * H));
    std::vector<std::thread> crew;
    for (int first = skip; first < frames; first += Threads * 4) {
        // Each thread draws its share of a batch, which is then written in order.
        const int last = std::min(first + Threads * 4, frames);
        std::vector<std::vector<unsigned char>> batch(last - first,
                                                      std::vector<unsigned char>(W * H));
        crew.clear();
        for (int k = 0; k < Threads; ++k)
            crew.emplace_back([&, k] {
                Canvas canvas(W * Over, H * Over), shade(1200, 1200),
                    corner(Small * Over, SmallHigh * Over);
                std::vector<unsigned char> inset(Small * SmallHigh);
                for (int i = first + k; i < last; i += Threads) {
                    auto &whole = batch[i - first];
                    draw(mesh, shapes[i], all[i], cameras[i], canvas, shade, whole);
                    if (!both)
                        continue;
                    draw(mesh, shapes[i], all[i], beside(all[i], "side"), corner, shade, inset);
                    for (int j = 0; j < SmallHigh; ++j)
                        std::memcpy(&whole[(H - SmallHigh + j) * W + W - Small], &inset[j * Small],
                                    Small);
                }
            });
        for (std::thread &t : crew)
            t.join();
        for (const auto &picture : batch)
            fwrite(picture.data(), 1, picture.size(), film);
    }
    return pclose(film) ? 1 : 0;
}
