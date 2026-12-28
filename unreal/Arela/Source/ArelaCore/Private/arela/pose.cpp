#include "arela/pose.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

constexpr double Pi = 3.14159265358979323846, Deg = Pi / 180, G = 9.81;
constexpr double Step = 1.0 / 240;
constexpr double Bend = 0.42; // BEND of rig.py

double clampTo(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double mix(double a, double b, double k) { return a + (b - a) * k; }
double smooth(double lo, double hi, double v) {
    const double k = clampTo((v - lo) / (hi - lo), 0, 1);
    return k * k * (3 - 2 * k);
}
void follow(double &v, double target, double time, double h) {
    v += (target - v) * (1 - std::exp(-h / time));
}

// --- Noise: smooth, never repeating, -1..1 -------------------------------------------------------

double lattice(std::int64_t x, std::int64_t y) {
    std::uint64_t n =
        std::uint64_t(x) * 0x9E3779B97F4A7C15ull ^ std::uint64_t(y) * 0xC2B2AE3D27D4EB4Full;
    n = (n ^ (n >> 31)) * 0xBF58476D1CE4E5B9ull;
    n = (n ^ (n >> 29)) * 0x94D049BB133111EBull;
    return double((n ^ (n >> 32)) & 0xFFFFFFFFu) / 2147483647.5 - 1;
}
double noise(double x, double y) {
    const double fx = std::floor(x), fy = std::floor(y);
    const auto ease = [](double k) { return k * k * k * (k * (6 * k - 15) + 10); };
    const double kx = ease(x - fx), ky = ease(y - fy);
    const std::int64_t i = std::int64_t(fx), j = std::int64_t(fy);
    return mix(mix(lattice(i, j), lattice(i + 1, j), kx),
               mix(lattice(i, j + 1), lattice(i + 1, j + 1), kx), ky);
}
// One line of noise for each use.
double wander(double x, int line) { return noise(x, 1000 + 7.0 * line); }

// --- Rotations -----------------------------------------------------------------------------------

Quat about(const Vec3 &axis, double angle) {
    const double s = std::sin(angle / 2);
    return {std::cos(angle / 2), axis.x * s, axis.y * s, axis.z * s};
}
Quat aboutX(double a) { return about({1, 0, 0}, a); }
Quat aboutY(double a) { return about({0, 1, 0}, a); }
Quat aboutZ(double a) { return about({0, 0, 1}, a); }
Quat between(const Quat &a, const Quat &b, double k) {
    const double sign = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z < 0 ? -1 : 1;
    const Quat q{mix(a.w, sign * b.w, k), mix(a.x, sign * b.x, k), mix(a.y, sign * b.y, k),
                 mix(a.z, sign * b.z, k)};
    const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    return {q.w / n, q.x / n, q.y / n, q.z / n};
}
// A place of the left wing: swept in its own plane, then twisted, then lifted.
Quat wingTurn(double sweep, double lift, double twist) {
    return aboutX(lift) * aboutY(-twist) * aboutZ(sweep);
}
Quat mirrored(const Quat &q) { return {q.w, -q.x, q.y, -q.z}; }

// --- The wing ------------------------------------------------------------------------------------

constexpr double At[4] = {0, 0.4, 0.8, 1}; // of the shapes of Plumage

template <int N> double shape(const double (&table)[4][N], int column, double closed) {
    int i = 0;
    while (i < 2 && closed > At[i + 1])
        ++i;
    const double k = clampTo((closed - At[i]) / (At[i + 1] - At[i]), -0.4, 1.15);
    return mix(table[i][column], table[i + 1][column], k) * Deg;
}

// Nor: arm, forearm, and hand with its feathers: length in m, mass in kg, area in m2.
constexpr double Length[3] = {0.20, 0.23, 0.46}, Mass[3] = {0.13, 0.08, 0.06},
                 Area[3] = {0.040, 0.042, 0.050};
constexpr double Stiff[3] = {42, 25, 11};      // Nm/rad at shoulder, elbow and wrist
constexpr double Tough[3] = {0.9, 0.35, 0.10}; // Nms/rad

// Solves the symmetric m x = f.
void solve(const double (&m)[3][3], const double (&f)[3], double (&x)[3]) {
    const double a = m[1][1] * m[2][2] - m[1][2] * m[1][2],
                 b = m[0][2] * m[1][2] - m[0][1] * m[2][2],
                 c = m[0][1] * m[1][2] - m[0][2] * m[1][1];
    const double d = m[0][0] * a + m[0][1] * b + m[0][2] * c;
    const double e = m[0][0] * m[2][2] - m[0][2] * m[0][2],
                 g = m[0][1] * m[0][2] - m[0][0] * m[1][2],
                 i = m[0][0] * m[1][1] - m[0][1] * m[0][1];
    x[0] = (a * f[0] + b * f[1] + c * f[2]) / d;
    x[1] = (b * f[0] + e * f[1] + g * f[2]) / d;
    x[2] = (c * f[0] + g * f[1] + i * f[2]) / d;
}

// --- The skeleton at rest ------------------------------------------------------------------------

struct Fan {
    Vec3 base[10], tip[10];
};
const Vec3 ShoulderAt{7, 5, 3.6}, ElbowAt{1, 24, 5.4}, WristAt{10, 45.3, 7.12};

const Fan &fan() {
    static const Fan f = [] {
        constexpr double Far[10] = {17.0, 18.9, 21.8, 25.4, 29.4, 33.5, 38.0, 42.4, 46.3, 49.4};
        constexpr double Back[10] = {83, 71, 60.5, 52, 45, 39, 34, 30, 27.5, 26};
        Fan r;
        for (int i = 0; i < 10; ++i) {
            const double along = 15 * (0.03 + 0.94 * i / 9);
            const auto height = [](double y) { return 7.12 + 0.5 * smooth(45, 60, y); };
            r.base[i] = WristAt + Vec3{-std::sin(25 * Deg), std::cos(25 * Deg), 0} * along;
            r.tip[i] =
                WristAt + Vec3{-std::sin(Back[i] * Deg), std::cos(Back[i] * Deg), 0} * Far[i];
            r.base[i].z = height(r.base[i].y);
            r.tip[i].z = height(r.tip[i].y);
        }
        return r;
    }();
    return f;
}

} // namespace

Quat operator*(const Quat &a, const Quat &b) {
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
Vec3 rotate(const Quat &q, const Vec3 &v) {
    const Vec3 u{q.x, q.y, q.z}, c = cross(u, v) * 2;
    return v + c * q.w + cross(u, c);
}

const Skeleton &gannetBones() {
    static const auto all = [] {
        using namespace bone;
        Skeleton r;
        r[Body] = {"body", -1, {0, 0, 0}};
        r[Neck1] = {"neck1", Body, {12.5, 0, 0.5}};
        r[Neck2] = {"neck2", Neck1, {19, 0, 1.3}};
        r[Head] = {"head", Neck2, {25, 0, 1.5}};
        r[Tail] = {"tail", Body, {-27, 0, 0.9}};
        r[TailL] = {"tail_l", Tail, {-27.5, 0.6, 0.9}};
        r[TailR] = {"tail_r", Tail, {-27.5, -0.6, 0.9}};
        r[FootL] = {"foot_l", Body, {-14.5, 2.3, -4.2}};
        r[FootR] = {"foot_r", Body, {-14.5, -2.3, -4.2}};
        r[WebL] = {"web_l", FootL, {-24.2, 2, -2.9}};
        r[WebR] = {"web_r", FootR, {-24.2, -2, -2.9}};
        r[ClosedL] = {"closed_l", Body, {5, 5.5, 1.5}};
        r[ClosedR] = {"closed_r", Body, {5, -5.5, 1.5}};
        r[ClosedTipL] = {"closedtip_l", ClosedL, {-15, 3, 2}};
        r[ClosedTipR] = {"closedtip_r", ClosedR, {-15, -3, 2}};
        for (const bool right : {false, true}) {
            const std::string side = right ? "_r" : "_l";
            const auto put = [&](int part, const std::string &name, int parent, Vec3 at) {
                if (right)
                    at.y = -at.y;
                r[of(part, right)] = {name + side, parent < 0 ? int(Body) : of(parent, right), at};
            };
            put(Shoulder, "shoulder", -1, ShoulderAt);
            put(Elbow, "elbow", Shoulder, ElbowAt);
            put(Wrist, "wrist", Elbow, WristAt);
            put(Sheet0, "sheet0", Shoulder, ShoulderAt);
            put(Sheet1, "sheet1", Elbow, ElbowAt);
            put(Sheet2, "sheet2", Wrist, WristAt);
            for (int i = 0; i < 10; ++i) {
                const Vec3 a = fan().base[i], b = fan().tip[i];
                put(Primary + i, "p" + std::to_string(i), Wrist, a);
                put(Tip + i, "t" + std::to_string(i), Primary + i, a + (b - a) * Bend);
            }
        }
        return r;
    }();
    return all;
}

Skeleton scaled(const Skeleton &bones, double by) {
    Skeleton all = bones;
    for (BoneRest &b : all)
        b.head = b.head * by;
    return all;
}

namespace {

Quat legOf(const Plumage &like, int k) {
    return aboutX((k ? -0.2 : 0.2) * like.out[k] * Deg) * aboutY(-like.leg[k] * Deg);
}
// From the body to an ankle on the ground, and to the middle of both.
Vec3 toAnkle(const Skeleton &rest, const Plumage &like, int k) {
    const Vec3 hip = rest[bone::FootL + k].head;
    return rotate(aboutY(-like.stand * Deg), hip + Vec3{like.hip, 0, 0}) +
           rotate(legOf(like, k), rest[bone::WebL + k].head - hip);
}
Vec3 toAnkles(const Skeleton &rest, const Plumage &like) {
    return (toAnkle(rest, like, 0) + toAnkle(rest, like, 1)) * 0.5;
}
double span(const Skeleton &rest) { return rest[bone::of(bone::Tip + 9, false)].head.y; }

} // namespace

GannetPose::GannetPose(const Plumage &plumage, const Skeleton &bones)
    : like_(plumage), rest_(bones) {
    using namespace bone;
    const Skeleton &nor = gannetBones();
    const auto part = [](const Skeleton &r, int i) {
        return length(r[of(i < 2 ? Elbow + i : Tip + 9, false)].head -
                      r[of(Shoulder + i, false)].head);
    };
    static const Plumage Nor;
    pace_ = Nor.cruise / like_.cruise;
    size_ = span(rest_) / span(nor);
    for (int i = 0; i < 3; ++i) {
        const double longer = part(rest_, i) / part(nor, i), heavier = like_.mass / Nor.mass;
        length_[i] = Length[i] * longer;
        mass_[i] = Mass[i] * heavier;
        area_[i] = Area[i] * like_.wing / Nor.wing;
        // Of the same rhythm as that of Nor, but for its snap.
        const double inertia = heavier * longer * longer;
        stiff_[i] = Stiff[i] * inertia * like_.snap * like_.snap;
        tough_[i] = Tough[i] * inertia * like_.snap;
    }
    for (int i = 0; i < 10; ++i)
        axis_[i] = normalized(
            cross(normalized(rest_[of(Tip + i, false)].head - rest_[of(Primary + i, false)].head),
                  {0, 0, 1}));
    // Nor stands with its body here, which leaves its feet 30 cm under the root. So do the others.
    const Vec3 feet = Vec3{9, 0, -8.2} + toAnkles(nor, Nor);
    const double sole = 30 + feet.z;
    const Vec3 ground{feet.x * size_, 0, -30 + sole * size_};
    standing_ = ground - toAnkles(rest_, like_);
    for (int k = 0; k < 2; ++k) {
        foot_[k] = standing_ + toAnkle(rest_, like_, k);
        foot_[k].z = ground.z;
    }
}

void Spring::step(double target, double hertz, double damping, double push, double h) {
    const double w = 2 * Pi * hertz;
    v = (v + h * (w * w * (target - x) + push)) / (1 + h * (2 * damping * w + h * w * w));
    x += h * v;
}

// A beat at phase a: 0 top, pi bottom. The hand follows the arm, and folds on the way up.
GannetPose::Beat GannetPose::beatAt(double a, double rate) const {
    constexpr double Wash[3] = {2, 6, 12};
    const double up = std::pow(std::max(0.0, -std::sin(a - 0.15)), 1.4),
                 down = std::max(0.0, std::sin(a));
    Beat b;
    for (int i = 0; i < 3; ++i) {
        b.lift[i] = (like_.mean[i] + like_.swing[i] * std::cos(a - like_.late[i])) * Deg;
        b.liftV[i] = -like_.swing[i] * std::sin(a - like_.late[i]) * rate * Deg;
        b.sweep[i] = like_.back[i] * up * Deg;
        b.twist[i] = (8 * up - Wash[i] * down) * Deg;
    }
    b.first = 8 * up * Deg;
    b.last = like_.slip * up * Deg;
    return b;
}

double GannetPose::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return (seed_ >> 8) / 16777216.0;
}

// Upward air in m/s at a place across the wing, y in m to the left. The bird flies through eddies
// of every size: the large ones lift both wings, the small ones only one.
double GannetPose::gust(double y, double shortest) const {
    constexpr double Size[5] = {26, 9.7, 3.9, 1.5, 0.6}, Force[5] = {0.8, 0.75, 0.6, 0.38, 0.22};
    double w = 0;
    for (int i = 0; i < 5 && Size[i] >= shortest; ++i)
        w += Force[i] * noise(along_ / Size[i], y / std::max(Size[i] * 0.16, 0.8) + 40.5 * i);
    return w * (0.24 + 1.0 * rough_);
}

void GannetPose::step(const BirdState &s, const FlightInput &hands, const Wind &wind, double t,
                      double seconds) {
    if (seconds <= 0)
        return;
    // The gusts of the world, where each wing is. The steady wind carries the bird and is not felt.
    const Vec3 here = wind.at(s.pos, t);
    if (!begun_) {
        lastAir_ = meanAir_ = here;
        load_ = s.loadFactor - 1;
        begun_ = true;
    }
    meanAir_ = meanAir_ + (here - meanAir_) * (1 - std::exp(-seconds / 1.5));
    const Vec3 side = s.right * 0.55;
    const double air[2] = {dot(wind.at(s.pos - side, t) - meanAir_, s.up),
                           dot(wind.at(s.pos + side, t) - meanAir_, s.up)};
    const bool flying = s.mode == BirdMode::Flying || s.mode == BirdMode::Diving;
    const double change = length(here - lastAir_) / seconds;
    lastAir_ = here;
    follow(rough_,
           flying ? clampTo(0.25 + change / 14 + 0.4 * smooth(26, 58, s.airspeed * pace_), 0, 1)
                  : 0,
           0.4, seconds);
    for (int i = 0; i < 2; ++i)
        wings_[i].air = air[i];
    blow_ = length(here);

    const int n = std::max(1, int(std::ceil(seconds / Step - 1e-6)));
    const double h = seconds / n, was = phase_;
    double turned = std::remainder(s.flapPhase - was, 2 * Pi);
    // A phase that comes back to rest after the last beat is no movement of the wing.
    if (turned < 0)
        turned += 2 * Pi;
    if (s.stroke < 0.03 && s.flapPhase == 0)
        turned = std::min(turned, 0.4);
    rate_ = clampTo(turned / seconds, 0, 40);
    for (int i = 1; i <= n; ++i) {
        const double before = std::fmod(phase_, 2 * Pi);
        phase_ = std::fmod(was + turned * i / n, 2 * Pi);
        if (phase_ < before) // no two beats are alike, nor the two wings in one beat
            for (WingState &w : wings_)
                w.beat = 0;
        advance(s, hands, h);
    }
    phase_ = s.flapPhase;
    write(s);
}

void GannetPose::advance(const BirdState &s, const FlightInput &hands, double h) {
    clock_ += h;
    along_ += std::max(s.airspeed, blow_) * h; // perched, the air comes to the bird
    const bool flying = s.mode == BirdMode::Flying || s.mode == BirdMode::Diving;
    if (wings_[0].beat == 0) {
        const double both = 0.88 + 0.24 * random();
        wings_[0].beat = both + 0.05 * (random() - 0.5);
        wings_[1].beat = both + 0.05 * (random() - 0.5);
    }
    // The large shape of a glide holds, and breathes slowly. The tail trims it oftener.
    trim_ = 0.09 * wander(clock_ * 0.13, 40);
    trimSide_ = 0.05 * wander(clock_ * 0.19, 41);
    nextTrim_ -= h;
    if (nextTrim_ <= 0) {
        nextTrim_ = 0.8 + 2.7 * random();
        tailTwist_ = 26 * (random() - 0.5);
        tailOpen_ = 11 * random() * random() - 1;
    }
    // The muscles take the most of a hard pull.
    const double pull = s.loadFactor - 1;
    follow(load_, flying ? (pull > 0 ? 2.4 : 0.8) * std::tanh(pull / 2.4) : 0, 0.07, h);
    follow(brake_, flying && (hands.brake || s.flare > 0) ? 1 - s.fold : 0, 0.22, h);
    follow(stroke_, std::pow(clampTo(s.stroke, 0, 1), 0.7), 0.05, h);
    follow(bank_, flying ? std::sin(s.bank) : 0, 0.1, h);
    const double was = roll01_;
    follow(roll01_, flying ? clampTo(0.45 * hands.roll + 0.16 * s.rollRate, -1, 1) : 0, 0.07, h);
    // A gust rolls the body, and a moment later the wings bring it back.
    follow(steer_, -(3.2 * roll_.x + 0.5 * roll_.v + 3.0 * s.tossed), 0.07, h);

    perch(s, h);
    moveWing(wings_[0], false, s, h);
    moveWing(wings_[1], true, s, h);
    // The wings begin a roll and the body comes after them.
    const double share = 3 / like_.mass;
    roll_.step(0, 1.25, 0.42,
               0.55 * share * (wings_[0].carried - wings_[1].carried) -
                   5.0 * (roll01_ - was) / h * 0.2,
               h);
    moveBody(s, hands, h);
    look(s, h);
}

void GannetPose::moveWing(WingState &w, bool right, const BirdState &s, double h) {
    const double side = right ? -1 : 1; // + for the left wing
    const int line = right ? 40 : 0;
    const bool flying = s.mode == BirdMode::Flying || s.mode == BirdMode::Diving;
    const double V = std::max(s.airspeed * pace_, 3.0), fold = flying ? clampTo(s.fold, 0, 1) : 1;
    const double lowering = side * roll01_; // > 0: the wing that goes up in this roll
    const double inside = std::max(0.0, -side * bank_);

    // How closed the bird wants this wing.
    double closed = like_.bent * smooth(15, 42, V) * (1 - 0.75 * stroke_) - 0.16 * brake_;
    closed += (trim_ + side * trimSide_) * (1 - stroke_) + 0.012 * wander(clock_ * 1.7, 3 + line);
    closed += 0.16 * std::max(0.0, -lowering) + 0.07 * inside - 0.10 * std::max(0.0, load_) / 2;
    closed -= 0.22 * side * steer_;
    const double tight = mix(1 - 0.20 * like_.looseness, 1, smooth(24, 46, V)) +
                         0.035 * wander(clock_ * 1.3, 4 + line) +
                         0.05 * wander(clock_ * 0.5, 5 + line) + 0.10 * std::max(0.0, -lowering);
    const double steers = like_.works * std::max(0.0, 1.6 * wander(clock_ * 1.6, 47 + line) - 0.2);
    closed = flying ? mix(clampTo(closed, -0.15, 0.6), tight * like_.stoop - steers,
                          smooth(0.05, 0.95, fold))
                    : 1 - 0.55 * crouch_.x;

    // The arm leads, the hand and its feathers follow.
    const Beat beat = beatAt(phase_, rate_);
    const double power = stroke_ * w.beat * (1 - fold) * (1 - 0.5 * brake_);
    constexpr double Hertz[3] = {2.6, 2.2, 1.9};
    const double drag = 0.12 * w.air; // a gust also pushes the wing back a little
    for (int i = 0; i < 3; ++i)
        w.sweep[i].step(shape(like_.sweep, i, closed), Hertz[i] * (1 + 0.5 * fold), 0.55,
                        drag * (i + 1), h);
    // Pressed together, the feathers of a dive tremble as one blade.
    const double tremble = smooth(0.45, 0.95, w.open.x) * rough_ * (flying ? 1 : 0);
    w.open.step(closed, 1.8 * (1 + 0.5 * fold), 0.5, 0, h);

    // Air over each part: the gust it meets, less what the part already moves with it.
    const double large = 0.8 * clampTo(w.air, -2, 2);
    double air[3];
    for (int i = 0; i < 3; ++i) {
        const double out = side * (i == 0 ? 0.12 : i == 1 ? 0.32 : 0.6);
        air[i] = flying ? (large + gust(out, 0.8)) * (1 - like_.holds * fold) : 0;
    }
    // The muscles hold the arm against most of it; the hand gives more, and its feathers all.
    constexpr double Yields[3] = {0.22, 0.25, 0.5};
    const double slope =
        0.5 * 1.225 * std::min(std::max(s.airspeed, 3.0), 34.0) * 5; // N per m2 and m/s
    const double arms = 1 - 0.75 * clampTo(w.open.x, 0, 1);
    const double carries = 0.26 * like_.mass * G / 2 * load_; // what the muscles leave to bend

    double target[3], targetV[3];
    constexpr double Raised[3] = {28, 25, 12};
    for (int i = 0; i < 3; ++i) {
        target[i] =
            shape(like_.lift, i, closed) * (1 - power) + power * beat.lift[i] +
            (brake_ + crouch_.x) * Raised[i] * Deg + side * steer_ * 0.10 +
            (1.6 * wander(clock_ * 0.16, 42) + 0.8 * wander(clock_ * 0.21, 43 + line)) * Deg;
        targetV[i] = power * beat.liftV[i];
    }
    // A chain of three masses, solved together: this is where the lag and the rebound come from.
    double M[3][3], f[3], dv[3];
    const double l0 = length_[0], l1 = length_[1], l2 = length_[2];
    M[0][0] = mass_[0] * l0 * l0 / 3 + (mass_[1] + mass_[2]) * l0 * l0;
    M[1][1] = mass_[1] * l1 * l1 / 3 + mass_[2] * l1 * l1;
    M[2][2] = mass_[2] * l2 * l2 / 3;
    M[0][1] = (mass_[1] / 2 + mass_[2]) * l0 * l1 * arms;
    M[0][2] = mass_[2] / 2 * l0 * l2 * arms;
    M[1][2] = mass_[2] / 2 * l1 * l2 * arms;
    double tau[3], dTau[3];
    for (int i = 0; i < 3; ++i) {
        const double bend = w.lift[i] - (i ? w.lift[i - 1] : 0),
                     wanted = target[i] - (i ? target[i - 1] : 0),
                     bendV = w.liftV[i] - (i ? w.liftV[i - 1] : 0),
                     wantedV = targetV[i] - (i ? targetV[i - 1] : 0);
        const double firm = 1 + 1.2 * power;
        tau[i] = -stiff_[i] * firm * (bend - wanted) - tough_[i] * firm * (bendV - wantedV);
        dTau[i] = firm * (h * tough_[i] + h * h * stiff_[i]);
    }
    const double Share[3] = {0.36, 0.32, 0.32};
    double force[3], damp[3];
    w.carried = 0;
    for (int i = 0; i < 3; ++i) {
        const double own = slope * area_[i] * (i == 2 ? 1 - 0.6 * clampTo(w.open.x, 0, 1) : 1);
        force[i] = own * air[i] * Yields[i] + Share[i] * carries;
        damp[i] = own;
        w.carried += 0.7 * own * air[i];
    }
    const double reach[3] = {l0 / 2 * arms, l1 / 2 * arms, l2 / 2 * arms};
    f[0] = tau[0] - tau[1] + force[0] * reach[0] + (force[1] + force[2]) * l0 * arms;
    f[1] = tau[1] - tau[2] + force[1] * reach[1] + force[2] * l1 * arms;
    f[2] = tau[2] + force[2] * reach[2];
    // The beating wing turns its section to the air, so only the rest of its movement is braked.
    double loose[3];
    for (int i = 0; i < 3; ++i)
        loose[i] = w.liftV[i] - 0.95 * targetV[i];
    const double inner = damp[1] + damp[2];
    const double c0 = damp[0] * reach[0] * reach[0] * 4 / 3 + inner * l0 * l0 * arms * arms,
                 c1 = damp[1] * reach[1] * reach[1] * 4 / 3 + damp[2] * l1 * l1 * arms * arms,
                 c2 = damp[2] * reach[2] * reach[2] * 4 / 3;
    f[0] -= c0 * loose[0];
    f[1] -= c1 * loose[1];
    f[2] -= c2 * loose[2];
    for (double &v : f)
        v *= h;
    M[0][0] += dTau[0] + dTau[1] + h * c0;
    M[1][1] += dTau[1] + dTau[2] + h * c1;
    M[2][2] += dTau[2] + h * c2;
    M[0][1] -= dTau[1];
    M[1][2] -= dTau[2];
    solve(M, f, dv);
    const double handV = w.liftV[2];
    for (int i = 0; i < 3; ++i) {
        w.liftV[i] += dv[i];
        w.lift[i] = clampTo(w.lift[i] + w.liftV[i] * h, -75 * Deg, 85 * Deg);
    }
    const double jerk = clampTo((w.liftV[2] - handV) / h, -400, 400);

    // The leading edge gives way under a gust, and turns to roll.
    constexpr double Wash[3] = {1.2, 3, 6.5}, Give[3] = {0.35, 0.8, 1.5}, Flare[3] = {24, 22, 14};
    for (int i = 0; i < 3; ++i)
        w.twist[i].step(
            shape(like_.turned, i, closed) +
                (Wash[i] * (lowering + 1.6 * side * steer_) - Give[i] * air[i] + Flare[i] * brake_ +
                 0.6 * (i + 1) * wander(clock_ * 0.9, 6 + i + line)) *
                    Deg +
                power * beat.twist[i],
            5.5 - 0.6 * i, 0.4, tremble * (i + 1) * 900 * Deg * wander(clock_ * 9, 46 + line), h);
    // The rear edge of the arm trembles with the passing eddies.
    w.sheet.step((1.3 + 2.2 * rough_) * wander(clock_ * 8.5, 10 + line) * Deg, 7, 0.25,
                 -900 * Deg * 0.12 * air[1], h);

    // Each primary is a spring of its own, longer and softer towards the tip of the wing.
    const double rush = smooth(12, 55, V) * (flying ? 1 : 0);
    const double bends = clampTo(load_ * 6 - 1.15 * (w.liftV[2] - 0.2 * targetV[2]), -9, 24) * Deg;
    const double pressed = smooth(0.45, 0.95, w.open.x);
    double before[10];
    for (int i = 0; i < 10; ++i)
        before[i] = w.primary[i].bend.x;
    for (int i = 0; i < 10; ++i) {
        const double out = i / 9.0, hertz = 11.5 - 4.6 * out + 0.7 * lattice(i, 77 + line);
        // Eddies run along the hand, stronger now and weaker later.
        const double spell =
            0.55 + 0.75 * std::max(0.0, 0.35 + noise(clock_ * 0.8, 3.1 * out + 60 + line));
        const double eddy = noise(clock_ * hertz * 1.15, 1.9 * i + 300 + line) +
                            0.5 * noise(clock_ * 3.1, 0.35 * i + 500 + line);
        const double strength = (0.45 + 0.55 * out) * spell * (3.6 + 2.6 * rough_ + 2.0 * rush);
        const double near =
            ((i > 0 ? before[i - 1] : before[i]) + (i < 9 ? before[i + 1] : before[i])) / 2;
        const double wanted = bends * (0.25 + 0.75 * out * out) * (1 - 0.85 * pressed) +
                              (strength * eddy + 2.6 * out * air[2]) * Deg * (1 - 0.6 * pressed);
        w.primary[i].bend.step(mix(wanted, near, mix(0.3, 0.8, pressed)), hertz, 0.17,
                               -0.10 * (0.3 + out) * jerk, h);
        // The fan: closes with the hand, opens when slow and in a pull, and is never quite even.
        const double fanned =
            mix(shape(like_.sweep, 3, w.open.x), shape(like_.sweep, 4, w.open.x), out);
        const double spread = 6 * brake_ + 3.2 * std::max(0.0, load_) + 5 * std::fabs(bank_) +
                              2.2 * std::fabs(air[2]) + 2.5 * (1 - smooth(11, 20, V));
        const double uneven = (1.1 * wander(clock_ * 0.8 + i * 0.37, 12 + line) +
                               2.4 * out * wander(clock_ * 2.9, 14 + i + line)) *
                              (1 - 0.85 * pressed);
        w.primary[i].fan.step(fanned + (uneven - spread * (out - 0.35) * (1 - pressed)) * Deg,
                              3.6 - 1.2 * out, 0.42, 0, h);
    }
}

// On its feet. The breath, the balance against the wind, the weight that goes from one leg to the
// other, and now and then a shrug of the wings or a shake of the tail.
void GannetPose::perch(const BirdState &s, double h) {
    const bool perched = s.mode == BirdMode::Perched, flying = s.mode == BirdMode::Flying;
    const double wanted = perched ? 1 : flying ? 0.5 * smooth(0.75, 1, s.flare) : 0;
    follow(stand_, wanted, perched ? 0.22 : 0.09, h);
    follow(legs_, perched ? 1 : 0, perched ? 0.1 : 0.5, h);
    breath_ += h * 2 * Pi * (0.33 + 0.08 * wander(clock_ * 0.2, 50));
    const double blow = std::min(blow_, 12.0) / 12, puff = noise(clock_ * 1.1, 51) * blow;

    nextShift_ -= h;
    if (nextShift_ <= 0) {
        nextShift_ = 3 + 6 * random();
        swayTo_ = (swayTo_ > 0 ? -1 : 1) * (0.5 + 1.3 * random());
    }
    nextAct_ -= h;
    if (nextAct_ <= 0) {
        nextAct_ = 4.5 + 8 * random();
        (random() < 0.5 ? shrug_ : wag_) = 1;
    }
    shrug_ = std::max(0.0, shrug_ - h / 0.9);
    wag_ = std::max(0.0, wag_ - h / 0.7);
    const double shaken = std::sin(Pi * shrug_) * std::sin(clock_ * 2 * Pi * 6.5);

    crouch_.step(s.crouch > 0 ? 1 : 0, 3.6, 0.7, 0, h);
    sway_.step(swayTo_ + 0.5 * wander(clock_ * 0.6, 52), 0.8, 0.55, 0, h);
    // Into a stronger wind it leans lower, and a puff rocks it.
    stance_.step((like_.stand - 17 * crouch_.x - 11 * blow + 1.1 * std::sin(breath_) + 5 * puff) *
                     Deg,
                 1.3, 0.35, 0, h);
    lean_.step((2.4 * like_.sway * sway_.x + 3 * blow * wander(clock_ * 0.9, 53) + 2.5 * shaken) *
                   Deg,
               1.6, 0.4, 0, h);
    balance_.step((like_.tail - 9 * puff + 3 * wander(clock_ * 0.5, 54)) * Deg - 1.5 * stance_.v,
                  2.4, 0.3, 0, h);
    for (int k = 0; k < 2; ++k) {
        shield_[k].step((0.9 * std::sin(breath_) + 2.2 * std::max(0.0, puff) +
                         1.6 * blow * wander(clock_ * 2.7, 55 + k) + 9 * std::sin(Pi * shrug_)) *
                            Deg,
                        3.4, 0.28, 0, h);
        blade_[k].step((3.5 * blow * wander(clock_ * 7, 57 + k) + 3 * shaken) * Deg, 7, 0.16, 0, h);
    }
}

void GannetPose::moveBody(const BirdState &s, const FlightInput &hands, double h) {
    const bool flying = s.mode == BirdMode::Flying || s.mode == BirdMode::Diving;
    const double share = 3 / like_.mass, up = share * (wings_[0].carried + wings_[1].carried);
    const double V = s.airspeed * pace_, a = phase_;
    pitch_.step(brake_ * 12 * Deg + stroke_ * 1.4 * Deg * std::sin(a), 1.7, 0.4,
                0.10 * up + (flying ? 0.6 * wander(clock_ * 1.1, 20) : 0), h);
    yaw_.step(0, 0.9, 0.35,
              0.25 * share * (wings_[0].carried - wings_[1].carried) * 0.25 - 0.35 * roll_.x, h);
    // Hung between its wings, the body rises and sinks: with a gust, and against the beat.
    heave_.step((stroke_ * -1.5 * std::cos(a - 0.5) - 0.8 * load_) * size_, 1.5, 0.35,
                14 * up * size_, h);

    // The tail steers all the time, in small corrections.
    const double lively = flying ? 1 : 0.2;
    const double pull = flying ? hands.pitch : 0;
    tailPitch_.step((10 * pull + 26 * -brake_ - 30 * pitch_.x / 0.6 * 0.3 +
                     lively * (2.4 * wander(clock_ * 0.7, 21) + 1.3 * wander(clock_ * 2.3, 22))) *
                        Deg,
                    3.1, 0.3, -3 * pitch_.v, h);
    tailRoll_.step(
        (-20 * roll01_ - 9 * bank_ + lively * (tailTwist_ + 2.5 * wander(clock_ * 0.8, 23))) * Deg +
            0.9 * steer_,
        2.7, 0.32, 0, h);
    tailYaw_.step((-6 * roll01_ + lively * 2.2 * wander(clock_ * 0.8, 24)) * Deg - 0.8 * yaw_.x,
                  2.9, 0.32, 0, h);
    tailSpread_.step((11 * (1 - smooth(11, 21, V)) + 5 * std::fabs(bank_) +
                      3.2 * std::max(0.0, load_) + 24 * brake_ - like_.furl * s.fold +
                      lively * (tailOpen_ + 0.9 * wander(clock_ * 0.7, 25))) *
                         Deg,
                     2.4, 0.45, 0, h);
    const double shiver = (0.8 + 1.6 * rough_) * lively * Deg;
    tailLeft_.step(shiver * wander(clock_ * 9, 26), 9, 0.2, 0, h);
    tailRight_.step(shiver * wander(clock_ * 9, 27), 8.3, 0.2, 0, h);
}

// It hunts: the head keeps still in the world while the body rocks under it, and turns in quick
// looks from one place of the sea to the next.
void GannetPose::look(const BirdState &s, double h) {
    const bool flying = s.mode == BirdMode::Flying || s.mode == BirdMode::Diving;
    const double busy =
        std::max({s.fold, stroke_ * 0.6, smooth(0.25, 0.8, std::fabs(bank_)), brake_});
    nextGaze_ -= h;
    if (nextGaze_ <= 0) {
        const double kind = random();
        gazeToTilt_ = 0;
        if (stand_ > 0.5) { // all round, near and far, sometimes with one eye to the ground
            gazeToYaw_ = kind < 0.25 ? 12 * (random() - 0.5) : 130 * (random() - 0.5);
            gazeToPitch_ = 10 - 34 * random() * random();
            gazeToTilt_ = random() < 0.35 ? 34 * (random() - 0.5) : 0;
        } else if (kind < 0.3 + 0.5 * busy) { // ahead
            gazeToYaw_ = 6 * (random() - 0.5);
            gazeToPitch_ = -3 - 5 * random();
        } else { // down at the water, to one side
            const double way = random() < 0.5 ? -1 : 1;
            gazeToYaw_ = way * (8 + 30 * random()) * (1 - 0.8 * busy) * like_.head;
            gazeToPitch_ = -(4 + 15 * random()) * (1 - 0.8 * busy) * like_.head;
        }
        nextGaze_ = 0.45 + (2.6 + 1.2 * stand_) * random() * random();
    }
    const double calm = flying ? 1 - s.fold : stand_;
    // Into the turn before the turn.
    const double lead = -16 * bank_ - 9 * roll01_;
    gazeYaw_.step((calm * gazeToYaw_ + 1.1 * wander(clock_ * 1.3, 30) + lead * (1 - s.fold)) * Deg,
                  4.2, 0.7, 0, h);
    gazePitch_.step(
        (calm * gazeToPitch_ + 0.9 * wander(clock_ * 1.5, 31) - 2.5 * load_ * calm - 14 * brake_) *
            Deg,
        4.2, 0.7, 0, h);
    gazeTilt_.step((gazeToTilt_ + 1.2 * wander(clock_ * 0.9, 32)) * stand_ * Deg, 3.6, 0.7, 0, h);
    // Level with the horizon, as far as the neck allows.
    const double level = std::sqrt(std::max(0.0, 1 - s.pathForward.z * s.pathForward.z));
    const double lean = std::fabs(s.bank) < 100 * Deg ? s.bank : 0;
    level_.step(flying ? clampTo(0.85 * lean * level, -58 * Deg, 58 * Deg) : 0, 3.4, 0.75, 0, h);
}

void GannetPose::write(const BirdState &s) {
    using namespace bone;
    const Quat body = aboutZ(yaw_.x) * aboutY(-pitch_.x) * aboutX(roll_.x);
    shift = {0, 0, heave_.x};
    turn[Body] = body;
    // The head is placed in the axes of the flight, not of the rocking body.
    const Quat head = aboutX(-level_.x) * aboutZ(gazeYaw_.x) * aboutY(-gazePitch_.x);
    turn[Neck1] = between(body, head, 0.42);
    turn[Neck2] = between(body, head, 0.76);
    turn[Head] = head;
    const Quat tail = body * aboutX(tailRoll_.x) * aboutZ(tailYaw_.x) * aboutY(tailPitch_.x);
    turn[Tail] = tail;
    turn[TailL] = tail * aboutZ(-tailSpread_.x) * aboutY(tailLeft_.x);
    turn[TailR] = tail * aboutZ(tailSpread_.x) * aboutY(tailRight_.x);
    const double down = std::max(brake_, legs_);
    const double legs = mix(-like_.tuck[0], 74, down) * Deg, out = down * 12 * Deg,
                 webs = mix(like_.tuck[1], 48, down) * Deg;
    turn[FootL] = body * aboutX(out) * aboutY(-legs);
    turn[FootR] = body * aboutX(-out) * aboutY(-legs);
    turn[WebL] = turn[FootL] * aboutY(-webs);
    turn[WebR] = turn[FootR] * aboutY(-webs);

    hips = {0, 0, 0};
    turn[ClosedL] = turn[ClosedR] = turn[ClosedTipL] = turn[ClosedTipR] = turn[Body];
    if (stand_ > 1e-3)
        onFeet();
    shut = smooth(0.55, 0.9, stand_) * (1 - smooth(0.5, 0.95, crouch_.x));

    const Beat beat = beatAt(phase_, 0);
    const double fold = clampTo(s.fold, 0, 1);
    for (int k = 0; k < 2; ++k) {
        const WingState &w = wings_[k];
        const double power = stroke_ * w.beat * (1 - fold) * (1 - 0.5 * brake_);
        const auto put = [&](int part, const Quat &q) {
            turn[of(part, k == 1)] = turn[Body] * (k ? mirrored(q) : q);
        };
        double sweep[3], twist[3];
        for (int i = 0; i < 3; ++i) {
            sweep[i] = w.sweep[i].x + power * beat.sweep[i];
            twist[i] = w.twist[i].x;
            put(Shoulder + i, wingTurn(sweep[i], w.lift[i], twist[i]));
        }
        put(Sheet0, wingTurn(0, 0.4 * w.lift[0], 0.3 * twist[0]));
        put(Sheet1,
            wingTurn(0, (w.lift[0] + w.lift[1]) / 2, (twist[0] + twist[1]) / 2 + 0.7 * w.sheet.x));
        put(Sheet2,
            wingTurn(0, (w.lift[1] + w.lift[2]) / 2, (twist[1] + twist[2]) / 2 + w.sheet.x));
        for (int i = 0; i < 10; ++i) {
            const double out01 = i / 9.0, bend = w.primary[i].bend.x;
            const double back = w.primary[i].fan.x + power * mix(beat.first, beat.last, out01);
            // Closed, each feather lies under the one before.
            const double under = -0.35 * i * clampTo(w.open.x, 0, 1) * Deg;
            // The first feathers follow the arm as much as the hand, so the wrist has no crease.
            const double hand = smooth(-0.35, 0.6, out01);
            const double lift = mix((w.lift[1] + w.lift[2]) / 2, w.lift[2], hand);
            const Quat root = wingTurn(back, lift + under, twist[2] * mix(0.8, 1.25, out01)) *
                              about(axis_[i], 0.4 * bend);
            put(Primary + i, root);
            put(Tip + i, root * about(axis_[i], bend));
        }
    }
}

void GannetPose::standOn(const BirdState &s, const Terrain &terrain) {
    const Vec3 ahead = normalized(Vec3{s.forward.x, s.forward.y, 0}), left{-ahead.y, ahead.x, 0};
    for (int k = 0; k < 2; ++k) {
        const Vec3 at = s.pos + (ahead * foot_[k].x + left * foot_[k].y) * 0.01;
        const double h = terrain.height(at.x, at.y), up = 100 * (h - s.pos.z + Flight::footHeight);
        up_[k] = 0;
        tilt_[k] = Quat{};
        if (!(std::fabs(up) < 25)) // a rail, or the edge of a rock
            continue;
        const double most = 9 * size_, reach = 0.04;
        up_[k] = std::max(-most, std::min(most, up));
        const Vec3 n = normalized(Vec3{
            terrain.height(at.x - reach, at.y) - terrain.height(at.x + reach, at.y),
            terrain.height(at.x, at.y - reach) - terrain.height(at.x, at.y + reach), 2 * reach});
        const Vec3 axis = cross({0, 0, 1}, Vec3{dot(n, ahead), dot(n, left), n.z});
        const double much = length(axis);
        if (much > 1e-6)
            tilt_[k] = about(axis * (1 / much), std::min(std::asin(std::min(1.0, much)), 35 * Deg));
    }
}

// The standing bird, over the flying one as far as it stands. Its feet do not move.
void GannetPose::onFeet() {
    using namespace bone;
    const Skeleton &rest = rest_;
    const auto pose = [&](int b, const Quat &q) { turn[b] = between(turn[b], q, stand_); };
    const Quat body = aboutX(lean_.x) * aboutY(-stance_.x);
    Vec3 at = standing_ + Vec3{0, like_.sway * sway_.x, 0.18 * std::sin(breath_)} * size_;
    // The lower foot has its leg stretched. Crouching, it sinks as far as its legs fold.
    const double low = std::min(up_[0], up_[1]);
    at.z += low;
    const Vec3 forward{like_.hip, 0, 0}, waist = (rest[FootL].head + rest[FootR].head) * 0.5,
                                         shin = (rest[WebL].head + rest[WebR].head) * 0.5 - waist,
                                         hold = at + rotate(body, waist + forward);
    hips = forward * stand_;
    const Vec3 ground = (foot_[0] + foot_[1]) * 0.5 + Vec3{0, 0, low};
    const double reachX = hold.x - ground.x, whole = length(shin);
    at.z +=
        crouch_.x * (ground.z + std::sqrt(std::max(whole * whole - reachX * reachX, 1.0)) - hold.z);
    // The neck takes up what the body does, so that the head stays where it looks.
    const double raise =
        like_.neck * Deg - 0.6 * (stance_.x - like_.stand * Deg) - 22 * Deg * crouch_.x;
    const Quat head = aboutZ(gazeYaw_.x) * aboutY(-gazePitch_.x) * aboutX(gazeTilt_.x);
    pose(Body, body);
    pose(Neck1, aboutZ(0.25 * gazeYaw_.x) * aboutX(0.4 * lean_.x) * aboutY(-raise));
    pose(Neck2, aboutZ(0.6 * gazeYaw_.x) * aboutY(-raise - 4 * Deg));
    pose(Head, head);
    const Quat tail = body *
                      aboutZ(9 * Deg * std::sin(Pi * wag_) * std::sin(clock_ * 2 * Pi * 5.5)) *
                      aboutY(balance_.x);
    pose(Tail, tail);
    pose(TailL, tail * aboutZ(3 * Deg - tailSpread_.x * 0.5) * aboutY(tailLeft_.x));
    pose(TailR, tail * aboutZ(-3 * Deg + tailSpread_.x * 0.5) * aboutY(tailRight_.x));
    for (int k = 0; k < 2; ++k) {
        const double side = k ? -1 : 1;
        const Quat shield = body * aboutX(side * shield_[k].x);
        turn[ClosedL + k] = shield;
        turn[ClosedTipL + k] = shield * aboutY(blade_[k].x) * aboutZ(-side * 0.6 * blade_[k].x);
        // The leg reaches from the hip, wherever it is now, to where the foot stands.
        const Quat leg = legOf(like_, k);
        const Vec3 hip = rest[FootL + k].head, shank = rest[WebL + k].head - hip;
        Vec3 to = foot_[k] + Vec3{0, 0, up_[k]} - at - rotate(body, hip + forward);
        // To a higher place it goes a little forward or back, since it has no knee to fold.
        if (up_[k] > low)
            to.x = std::copysign(
                std::sqrt(std::max(0.0, dot(shank, shank) - to.y * to.y - to.z * to.z)), to.x);
        const Vec3 now = normalized(to), was = normalized(rotate(leg, shank)),
                   axis = cross(was, now);
        const double much = length(axis);
        const Quat reach =
            much > 1e-6 ? about(axis * (1 / much), std::asin(std::min(1.0, much))) : Quat{};
        pose(FootL + k, reach * leg);
        pose(WebL + k,
             tilt_[k] * aboutZ((k ? -1 : 1) * like_.out[k] * Deg) * aboutY(-like_.toes * Deg));
    }
    shift = shift + (at - shift) * stand_;
}

} // namespace arela
