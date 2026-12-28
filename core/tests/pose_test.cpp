#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "arela/pose.h"
#include "check.h"
using namespace arela;

namespace {

constexpr double Pi = 3.14159265358979323846, Frame = 1.0 / 60;

struct Calm : Wind {
    Vec3 at(const Vec3 &, double) const override { return {0, 0, 0}; }
};
// Rising air on one side of the bird only, from t = 1 s.
struct GustRight : Wind {
    Vec3 at(const Vec3 &p, double t) const override { return {0, 0, t > 1 && p.x > 0.1 ? 3.0 : 0}; }
};

BirdState gliding(double speed) {
    BirdState s;
    s.pos = {0, 0, 200};
    s.vel = {0, speed, 0};
    s.airspeed = speed;
    return s;
}

using Joints = std::array<Vec3, bone::Count>;
Joints joints(const GannetPose &p) {
    Joints at;
    const auto &rest = gannetBones();
    for (int b = 0; b < bone::Count; ++b) {
        const int up = rest[b].parent;
        at[b] = up < 0 ? rest[b].head + p.shift
                       : at[up] + rotate(p.turn[up], rest[b].head - rest[up].head);
    }
    return at;
}
Vec3 featherTip(const GannetPose &p, int feather, bool right) {
    const int t = bone::of(bone::Tip + feather, right);
    const auto &rest = gannetBones();
    return joints(p)[t] + rotate(p.turn[t], (rest[t].head - rest[rest[t].parent].head) * 1.38);
}
double angle(const Quat &a, const Quat &b) {
    const double same = std::fabs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
    return 2 * std::acos(std::min(1.0, same)) * 180 / Pi;
}
double spread(const std::vector<double> &v) {
    double sum = 0, square = 0;
    for (double x : v)
        sum += x, square += x * x;
    return std::sqrt(std::max(0.0, square / v.size() - sum * sum / v.size() / v.size()));
}
double alike(const std::vector<double> &a, const std::vector<double> &b, int late = 0) {
    const int n = int(a.size()) - late;
    double ma = 0, mb = 0, ab = 0, aa = 0, bb = 0;
    for (int i = 0; i < n; ++i)
        ma += a[i] / n, mb += b[i + late] / n;
    for (int i = 0; i < n; ++i) {
        const double x = a[i] - ma, y = b[i + late] - mb;
        ab += x * y, aa += x * x, bb += y * y;
    }
    return ab / std::sqrt(aa * bb);
}

void fly(
    GannetPose &p, double seconds, const std::function<void(BirdState &, double)> &change,
    const std::function<void()> &look = [] {}, const Wind &wind = Calm{}, double speed = 30) {
    for (int i = 0; i < seconds / Frame; ++i) {
        BirdState s = gliding(speed);
        change(s, i * Frame);
        p.step(s, {}, wind, i * Frame, Frame);
        look();
    }
}
const auto still = [](BirdState &, double) {};

// Twenty seconds of glide without a beat: nothing stops and nothing comes round again.
void neverStill() {
    GannetPose p;
    fly(p, 2, still);
    std::array<Quat, bone::Count> second = p.turn;
    std::array<double, bone::Count> moved{};
    double stillest = 1e9;
    std::string quiet;
    int frame = 0;
    std::vector<double> left, right, inner, outer;
    fly(p, 20, still, [&] {
        for (int b = 0; b < bone::Count; ++b)
            moved[b] = std::max(moved[b], angle(p.turn[b], second[b]));
        if (++frame % 60 == 0) {
            for (int b = 0; b < bone::Count; ++b) {
                const bool foot = b >= bone::FootL && b <= bone::WebR; // tucked in the feathers
                if (!foot && moved[b] < stillest) {
                    stillest = moved[b];
                    quiet = gannetBones()[b].name;
                }
            }
            moved = {};
            second = p.turn;
        }
        const Joints at = joints(p);
        left.push_back(at[bone::of(bone::Primary + 9, false)].z);
        right.push_back(at[bone::of(bone::Primary + 9, true)].z);
        const auto play = [&](int i) { // cm that the tip moves against its own hand, upwards
            const Quat &hand = p.turn[bone::of(bone::Wrist, false)];
            const Vec3 d = featherTip(p, i, false) - at[bone::of(bone::Wrist, false)];
            return dot(d, rotate(hand, {0, 0, 1}));
        };
        inner.push_back(play(3));
        outer.push_back(play(9));
    });
    double again = 0;
    for (int late = 60; late < 600; ++late)
        again = std::max(again, alike(left, left, late));
    std::printf(
        "glide: stillest joint, %s, %.2f degrees in a second, wings alike %.2f, feathers alike "
        "%.2f, outer feather %.2f cm, repeats %.2f\n",
        quiet.c_str(), stillest, alike(left, right), alike(inner, outer), spread(outer), again);
    CHECK(stillest > 0.15); // degrees that the stillest joint moves in its stillest second
    CHECK(std::fabs(alike(left, right)) < 0.8);
    CHECK(std::fabs(alike(inner, outer)) < 0.8);
    // At the game camera a centimetre is about 3 pixels of a picture 1920 wide.
    CHECK(spread(outer) > 0.7);
    CHECK(again < 0.75);
}

void gustOnOneSide() {
    GannetPose calm, gusty;
    std::vector<double> l, r;
    const auto height = [](const GannetPose &p, bool right) {
        return joints(p)[bone::of(bone::Primary + 9, right)].z;
    };
    std::vector<double> a, b, c, d;
    fly(calm, 1.4, still,
        [&] { a.push_back(height(calm, false)), b.push_back(height(calm, true)); });
    fly(
        gusty, 1.4, still,
        [&] { c.push_back(height(gusty, false)), d.push_back(height(gusty, true)); }, GustRight{});
    double left = 0, right = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        left = std::max(left, c[i] - a[i]);
        right = std::max(right, d[i] - b[i]);
    }
    CHECK(right > 3); // cm
    CHECK(right > 2 * left);
}

void loadBends() {
    GannetPose p;
    fly(p, 1, still);
    double before = 0, during = 0;
    const auto tip = [&] { return featherTip(p, 9, false).z - joints(p)[bone::of(0, false)].z; };
    fly(p, 1, still, [&] { before += tip() / 60; });
    fly(p, 0.5, [](BirdState &s, double) { s.loadFactor = 5; });
    fly(
        p, 1, [](BirdState &s, double) { s.loadFactor = 5; }, [&] { during += tip() / 60; });
    CHECK(during > before + 8);
    // Let go, it swings past where it was going: it has weight.
    double lowest = 1e9, after = 0;
    fly(p, 1, still, [&] { lowest = std::min(lowest, tip()); });
    fly(p, 2, still, [&] { after += tip() / 120; });
    CHECK(lowest < after - 0.5);
}

void beats() {
    GannetPose p;
    double top = -1e9, bottom = 1e9;
    std::vector<double> peaks;
    fly(
        p, 4,
        [](BirdState &s, double t) {
            s.stroke = 1;
            s.flapPhase = std::fmod(t * 20, 2 * Pi);
        },
        [&] {
            const Joints at = joints(p);
            const double z = at[bone::of(bone::Primary + 9, false)].z;
            top = std::max(top, z), bottom = std::min(bottom, z);
        });
    CHECK(top > 20);
    CHECK(bottom < -12);
}

// Closed, the wing is a dart along the body, with its own bones and no other piece.
void folds() {
    GannetPose p;
    const auto dive = [](BirdState &s, double) { s.fold = 1; };
    fly(
        p, 1.5, dive, [] {}, Calm{}, 50);
    double widest = 0, moved = 0;
    Quat last = p.turn[bone::of(bone::Tip + 9, true)];
    fly(
        p, 3, dive,
        [&] {
            for (const bool right : {false, true})
                for (int i = 0; i < 10; ++i)
                    widest = std::max(widest, std::fabs(featherTip(p, i, right).y));
            const Quat now = p.turn[bone::of(bone::Tip + 9, true)];
            moved += angle(now, last);
            last = now;
        },
        Calm{}, 50);
    CHECK(widest < 27); // of 87 open
    CHECK(featherTip(p, 9, false).x < -28);
    CHECK(moved / 3 > 3); // degrees a second: it lives in the dive too
}

void levelHead() {
    GannetPose p;
    fly(p, 1.5, [](BirdState &s, double) { s.bank = 0.7; });
    // Bank to the right lifts the left side; the head leans back, right side up in bird axes.
    CHECK(rotate(p.turn[bone::Head], {0, 1, 0}).z < -0.35);
}

// On its feet it breathes, shifts its weight and looks about, and its feet stay where they are.
void perches() {
    GannetPose p;
    const auto stand = [](BirdState &s, double) {
        s.mode = BirdMode::Perched;
        s.flare = 1;
    };
    fly(
        p, 3, stand, [] {}, Calm{}, 0);
    CHECK(p.shut > 0.99);
    const Vec3 foot = joints(p)[bone::WebL];
    std::vector<double> body, bill;
    double slips = 0;
    fly(
        p, 20, stand,
        [&] {
            body.push_back(angle(p.turn[bone::Body], {}));
            const Vec3 v = rotate(p.turn[bone::Head], {1, 0, 0});
            bill.push_back(std::atan2(v.y, v.x) * 180 / Pi);
            slips = std::max(slips, length(joints(p)[bone::WebL] - foot));
        },
        Calm{}, 0);
    std::printf("perched: body %.2f degrees, bill %.1f, feet %.2f cm\n", spread(body), spread(bill),
                slips);
    CHECK(slips < 0.6); // cm
    CHECK(spread(body) > 0.4);
    CHECK(spread(bill) > 12);

    // Before the jump it sinks on its legs and its wings come out.
    const double chest = p.shift.z;
    double moved = 0;
    fly(
        p, 0.25,
        [&](BirdState &s, double t) {
            stand(s, t);
            s.crouch = std::min(0.99, t / 0.25 + 0.01);
        },
        [&] { moved = std::max(moved, length(joints(p)[bone::WebL] - foot)); }, Calm{}, 0);
    std::printf("crouch: %.1f cm down, feet %.2f cm\n", chest - p.shift.z, moved);
    CHECK(chest - p.shift.z > 1.5 && moved < 1);
    CHECK(p.shut < 0.1);

    // It leaves on open wings, and tucks its legs a moment later.
    const auto leave = [](BirdState &s, double t) {
        s.stroke = 0.8;
        s.flapPhase = std::fmod(t * 20, 2 * Pi);
    };
    fly(
        p, 0.15, leave, [] {}, Calm{}, 4);
    CHECK(p.shut < 0.01);
    double widest = 0;
    fly(
        p, 0.35, leave,
        [&] { widest = std::max(widest, featherTip(p, 9, false).y - featherTip(p, 9, true).y); },
        Calm{}, 5);
    CHECK(widest > 130); // cm
    CHECK(rotate(p.turn[bone::FootL], {-1, 0, 0}).z < -0.3);
    fly(p, 3, still);
    CHECK(rotate(p.turn[bone::FootL], {-1, 0, 0}).z > -0.1);
}

// From any state into any other, at the rate of the flight model: no joint jumps.
void noPops() {
    GannetPose p;
    std::array<Quat, bone::Count> last = p.turn;
    double worst = 0, fold = 0, stroke = 0, load = 1, bank = 0, phase = 0;
    std::string joint;
    const auto follow = [](double &v, double to, double time) {
        v += (to - v) * (1 - std::exp(-Frame / time));
    };
    for (int i = 0; i < 60 * 40; ++i) {
        BirdState s = gliding(12 + 45 * std::fabs(std::sin(i * 0.004)));
        const int act = i / 45 % 6;
        FlightInput hands;
        follow(fold, act == 1 || act == 4, 0.12);
        follow(stroke, act == 2, 0.1);
        follow(load, act == 3 ? 7 : act == 5 ? -2 : 1, 0.05);
        follow(bank, act == 3 ? 1.2 : -0.6, 0.16);
        s.fold = fold;
        s.stroke = stroke;
        s.loadFactor = load;
        s.bank = bank;
        if (stroke > 0.03 || phase > 0) // like the flight model, it finishes the last beat
            phase = phase + 0.33 < 2 * Pi ? phase + 0.33
                    : stroke > 0.03       ? phase + 0.33 - 2 * Pi
                                          : 0;
        s.flapPhase = phase;
        hands.roll = act == 3 ? 1 : -1;
        hands.brake = act == 5;
        p.step(s, hands, Calm{}, i * Frame, Frame);
        for (int b = 0; b < bone::Count; ++b)
            if (angle(p.turn[b], last[b]) > worst) {
                worst = angle(p.turn[b], last[b]);
                joint = gannetBones()[b].name + " in act " + std::to_string(act);
            }
        last = p.turn;
    }
    std::printf("fastest joint: %s, %.1f degrees in a frame\n", joint.c_str(), worst);
    CHECK(worst < 30); // the tip of a wing in full beat makes 18 without the lag of its feathers
    GannetPose slow;
    for (int i = 0; i < 100; ++i) {
        BirdState s = gliding(60);
        s.loadFactor = i % 2 ? 7 : -5;
        slow.step(s, {}, Calm{}, i * 0.1, 0.1);
    }
    for (const Vec3 &j : joints(slow))
        CHECK(length(j) < 120);
}

} // namespace

int main() {
    neverStill();
    gustOnOneSide();
    loadBends();
    beats();
    folds();
    levelHead();
    perches();
    noPops();
    return check_result();
}
