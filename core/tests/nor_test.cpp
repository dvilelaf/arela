// Nor flies as it always did, step by step, whatever is done for the other birds: the recorded
// flights with orders, and five minutes of nonsense among cliffs and waves which go through every
// mode. The track is of 28 December 2026, when David asked for another way out of the water and for
// rests between his beats.
//
//   nor_test write    writes it again: only when David wants Nor to fly in another way
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "arela/pose.h"
#include "check.h"
using namespace arela;

namespace {

constexpr double Deg = 3.14159265358979323846 / 180;

struct Coast : Terrain {
    double height(double x, double y) const override { // hills, cliffs and sea
        const double h = 120 * std::sin(x / 90) * std::cos(y / 110) + 25;
        return h > 20 ? h + 60 : h;
    }
};
struct Flat : Terrain {
    double height(double, double) const override { return -9999; }
};
struct Gusts : Wind {
    Vec3 at(const Vec3 &p, double t) const override {
        return {9 * std::sin(t / 7), 7 * std::cos(p.x / 50), 4 * std::sin(p.y / 40 + t)};
    }
};
struct Swell : Sea {
    double height(double x, double, double t) const override { return std::sin(x * 0.1 + t); }
};

Vec3 compass(double yaw, double pitch) {
    return {std::sin(yaw * Deg) * std::cos(pitch * Deg),
            std::cos(yaw * Deg) * std::cos(pitch * Deg), std::sin(pitch * Deg)};
}

// What a flight left: its place every second, and a sum of every bit of every step.
class Track {
  public:
    void add(const BirdState &s, const FlightInput &in, const Wind &wind, double t) {
        const double all[] = {s.pos.x,     s.pos.y,        s.pos.z,          s.vel.x,
                              s.vel.y,     s.vel.z,        s.forward.x,      s.forward.y,
                              s.forward.z, s.up.x,         s.up.y,           s.up.z,
                              s.bank,      s.airspeed,     s.loadFactor,     s.fold,
                              s.flapPhase, s.stroke,       s.fatigue,        s.flare,
                              s.crouch,    double(s.mode), double(s.figure), s.figurePhase};
        for (double v : all) {
            std::uint64_t bits;
            std::memcpy(&bits, &v, sizeof bits);
            sum_ = (sum_ ^ bits) * 1099511628211ull;
        }
        if (n_ % 2 == 0)
            pose_.step(s, in, wind, t, 2 * Flight::dt);
        if (++n_ % 120)
            return;
        const Vec3 wrist = rotate(pose_.turn[bone::of(bone::Wrist, false)], {10, 45, 7}),
                   tip = rotate(pose_.turn[bone::of(bone::Tip + 9, true)], {-20, -90, 7}),
                   foot = rotate(pose_.turn[bone::WebL], {-24, 2, -3}) + pose_.shift;
        char line[400];
        std::snprintf(line, sizeof line,
                      "%.17g %.17g %.17g %.17g %016llx %.4f %.4f %.4f %.4f %.4f %.4f\n", s.pos.x,
                      s.pos.y, s.pos.z, s.airspeed, (unsigned long long)sum_, wrist.x, wrist.z,
                      tip.y, tip.z, foot.x, foot.z);
        text += line;
    }
    std::string text;

  private:
    GannetPose pose_;
    std::uint64_t sum_ = 14695981039346656037ull;
    int n_ = 0;
};

// The mouse and keys of flights/<name>.txt, as AArelaBird::Steer reads them.
void orders(Track &track, const std::string &name) {
    std::ifstream in(std::string(ARELA_REPO "/flights/") + name);
    CHECK(in.good());
    Flight bird;
    double yaw = 0, pitch = 0, t = 0;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string first;
        double n[11] = {};
        if (words >> first, first == "start" || first == "perch") {
            for (int i = 0; i < 5; ++i)
                words >> n[i];
            yaw = n[3];
            if (first == "start")
                bird.reset({n[0], n[1], n[2]}, compass(yaw, 0) * n[4]);
            else
                bird.perch({n[0], n[1], n[2]}, compass(yaw, 0));
        }
        std::istringstream numbers(line);
        int got = 0;
        while (got < 11 && numbers >> n[got])
            ++got;
        for (int i = 0; got == 11 && i < int(n[0]); ++i, t += Flight::dt) {
            yaw += n[1] * 0.09;
            pitch = std::max(-88.0, std::min(80.0, pitch + n[2] * 0.09));
            FlightInput hands = steerToward(bird.state(), compass(yaw, pitch), bird.params);
            if (std::fabs(n[3]) > 0.1) {
                hands.roll = n[3];
                const Vec3 &f = bird.state().pathForward;
                yaw = std::atan2(f.x, f.y) / Deg;
            }
            hands.flap = n[4];
            hands.fold = n[5];
            hands.brake = int(n[10]) & 6;
            hands.acro = int(n[10]) & 1;
            bird.step(hands, Flat{}, Gusts{}, Swell{}, t);
            track.add(bird.state(), hands, Gusts{}, t);
        }
    }
}

void nonsense(Track &track) {
    std::mt19937 rng(6);
    const auto any = [&] { return rng() / 2147483648.0 - 1; };
    Flight bird;
    bird.reset({0, 0, 150}, {0, 15, 0});
    FlightInput in;
    int modes = 0;
    for (int i = 0; i < 5 * 60 * 120; ++i) {
        if (i % 180 == 0) { // a bird that lands and dives as often as it turns
            const double what = any();
            in = {any(),       any(),      std::max(0.0, any()), what > 0.5 ? 1.0 : 0.0,
                  any() > 0.5, what < -0.1};
            if (in.brake)
                in = {0, 0, 0, 0, false, true};
            bird.assist = Assist(i / 7200 % 3);
        }
        const double t = i * Flight::dt;
        bird.step(in, Coast{}, Gusts{}, Swell{}, t);
        modes |= 1 << int(bird.state().mode);
        track.add(bird.state(), in, Gusts{}, t);
    }
    CHECK(modes == 31); // it went through every one
}

} // namespace

int main(int argc, char **) {
    Track track;
    orders(track, "clumsy.txt");
    orders(track, "ortegal-orders.txt");
    nonsense(track);
    const char *const path = ARELA_REPO "/core/tests/data/nor.txt";
    if (argc > 1) {
        std::ofstream(path) << track.text;
        return 0;
    }
    std::ifstream file(path);
    std::istringstream now(track.text);
    std::string was, is;
    double worst = 0, loose = 0;
    int seconds = 0, same = 0;
    while (std::getline(file, was)) {
        CHECK(bool(std::getline(now, is)));
        double a[10], b[10];
        char sumA[17] = "", sumB[17] = "";
        const char *form = "%lf %lf %lf %lf %16s %lf %lf %lf %lf %lf %lf";
        CHECK(std::sscanf(was.c_str(), form, a, a + 1, a + 2, a + 3, sumA, a + 4, a + 5, a + 6,
                          a + 7, a + 8, a + 9) == 11);
        CHECK(std::sscanf(is.c_str(), form, b, b + 1, b + 2, b + 3, sumB, b + 4, b + 5, b + 6,
                          b + 7, b + 8, b + 9) == 11);
        for (int i = 0; i < 10; ++i)
            (i < 4 ? worst : loose) = std::max(i < 4 ? worst : loose, std::fabs(a[i] - b[i]));
        same += !std::strcmp(sumA, sumB);
        ++seconds;
    }
    std::printf("Nor: %d seconds, %d with every bit of every step the same; %.3g m and %.3g cm of "
                "feathers at most\n",
                seconds, same, worst, loose);
    CHECK(seconds > 700 && !std::getline(now, is));
    // Another compiler rounds in another way, and a flight carries it on.
    CHECK(worst < 1e-5 && loose < 0.02);
    return check_result();
}
