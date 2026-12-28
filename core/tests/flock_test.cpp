#include "arela/flock.h"
#include "check.h"

#include <algorithm>
#include <cmath>

using namespace arela;

namespace {

constexpr double dt = 1.0 / 30;
const Vec3 calm{0, 0, 0};

struct Everywhere : Terrain {
    double value;
    explicit Everywhere(double v) : value(v) {}
    double height(double, double) const override { return value; }
};
const Everywhere open(5000), deep(-30);

// A cape 300 m high to the north of the way, and an island in the middle of it.
double toLand(double x, double y) {
    const double cape = 900 - y + 250 * std::sin(x / 700), island = std::hypot(x - 2600, y) - 220;
    return std::fmin(cape, island);
}
struct Shore : Terrain {
    double height(double x, double y) const override { return toLand(x, y); }
};
struct Relief : Terrain {
    double height(double x, double y) const override {
        return std::clamp(-toLand(x, y) * 4, -30.0, 300.0);
    }
};
const Shore shore;
const Relief relief;

Vec3 towards(double azimuth) { return {std::sin(azimuth), std::cos(azimuth), 0}; }

double flat(const Vec3 &v) { return std::hypot(v.x, v.y); }

// Until one is there. False if none came.
bool await(PassingFlock &f, const Vec3 &eye, const Terrain &coast, const Terrain &ground) {
    for (int i = 0; i < 30 * 600 && f.birds().empty(); ++i)
        f.step(dt, eye, calm, coast, ground);
    return !f.birds().empty();
}

void passesNearAndLeavesUnseen() {
    const Vec3 eye{0, 0, 40};
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        PassingFlock f(seed);
        CHECK(await(f, eye, open, deep));
        const size_t count = f.birds().size();
        CHECK(count >= 8 && count <= 15);
        for (const FlockBird &b : f.birds())
            CHECK(b.size == 0);
        double nearest = 1e9, jump = 0, grown = 0;
        std::vector<FlockBird> last = f.birds();
        for (int i = 0; i < 30 * 900 && !f.birds().empty(); ++i) {
            f.step(dt, eye, calm, open, deep);
            for (size_t b = 0; b < f.birds().size(); ++b) {
                nearest = std::min(nearest, length(f.birds()[b].pos - eye));
                jump = std::max(jump, length(f.birds()[b].pos - last[b].pos) / dt);
                grown = std::max(grown, std::fabs(f.birds()[b].size - last[b].size) / dt);
            }
            if (!f.birds().empty())
                last = f.birds();
        }
        CHECK(f.birds().empty()); // gone
        for (const FlockBird &b : last)
            CHECK(b.size < 0.01);
        CHECK(nearest > 15 && nearest < 260);
        CHECK(jump < 24);    // m/s
        CHECK(grown < 0.08); // of its size in a second
    }
}

void aLooseLine() {
    PassingFlock f(3);
    f.place({0, 0, 30}, 1, open, deep);
    const int count = int(f.birds().size());
    std::vector<double> least(count, 1e9), most(count, 0);
    double closest = 1e9, turn = 0;
    std::vector<FlockBird> last;
    for (int i = 0; i < 30 * 150; ++i) {
        last = f.birds();
        f.step(dt, f.birds()[0].pos, calm, open, deep);
        for (int b = 0; b < count; ++b) {
            const FlockBird &one = f.birds()[b];
            for (int c = 0; c < b; ++c)
                closest = std::min(closest, length(one.pos - f.birds()[c].pos));
            if (b > 0) {
                const double gap = flat(one.pos - f.birds()[b - 1].pos);
                least[b] = std::min(least[b], gap);
                most[b] = std::max(most[b], gap);
            }
            turn = std::max(turn, std::acos(std::min(1.0, dot(one.forward, last[b].forward))) / dt);
        }
    }
    CHECK(closest > 2.2); // nearly two metres from wing to wing
    CHECK(turn < 0.2);    // rad/s
    double narrow = 1e9, wide = 0;
    for (int b = 1; b < count; ++b) {
        CHECK(most[b] - least[b] > 1); // it breathes
        CHECK(most[b] < 26);
        narrow = std::min(narrow, least[b]);
        wide = std::max(wide, most[b]);
    }
    CHECK(wide > 1.5 * narrow); // and is not even
}

void beatsRunDownTheLine() {
    PassingFlock f(5);
    f.place({0, 0, 30}, 0, open, deep);
    const int count = int(f.birds().size()), ticks = 30 * 240;
    std::vector<std::vector<double>> arm(count);
    for (int i = 0; i < ticks; ++i) {
        f.step(dt, f.birds()[0].pos, calm, open, deep);
        for (int b = 0; b < count; ++b)
            arm[b].push_back(f.birds()[b].wing.arm);
    }
    // Beating at a moment: the wing moves much within the third of a second around it.
    std::vector<std::vector<char>> busy(count, std::vector<char>(ticks));
    for (int b = 0; b < count; ++b) {
        int beats = 0;
        for (int i = 6; i < ticks - 6; ++i) {
            const auto [low, high] = std::minmax_element(&arm[b][i - 6], &arm[b][i + 6]);
            beats += busy[b][i] = *high - *low > 0.35;
        }
        CHECK(beats > 0.15 * ticks && beats < 0.7 * ticks); // beats and glides
    }
    const auto agree = [&](int late) { // of the last with the first, so many ticks before
        int same = 0;
        for (int i = 300; i < ticks; ++i)
            same += busy[count - 1][i] == busy[0][i - late];
        return same / double(ticks - 300);
    };
    const int late = int(0.42 * (count - 1) / dt);
    CHECK(agree(late) > agree(0) + 0.08);
    CHECK(agree(late) < 0.97); // each with its own
    double together = 0;       // the wings of neighbours do not go up and down as one
    for (int i = 0; i < ticks; ++i)
        together = std::max(together, std::fabs(arm[1][i] - arm[0][i]));
    CHECK(together > 0.5);
}

void neverThroughLand() {
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        PassingFlock f(seed);
        f.place({0, 0, 20}, 1.5708 + 0.02 * (int(seed) - 20), shore, relief); // at the island
        double least = 1e9;
        for (int i = 0; i < 30 * 600; ++i) {
            f.step(dt, f.birds()[0].pos, calm, shore, relief);
            for (const FlockBird &b : f.birds())
                least = std::min(least, b.pos.z - std::max(0.0, relief.height(b.pos.x, b.pos.y)));
        }
        CHECK(least > PassingFlock::clearance);
    }
}

void placedBeforeTheEyeArrives() {
    PassingFlock f(1);
    f.place({0, 0, 30}, 0, open, deep);
    f.step(dt, {5000, 0, 30}, calm, open, deep);
    f.step(dt, {0, -100, 30}, calm, open, deep);
    CHECK(!f.birds().empty() && f.birds()[0].size == 1);
}

// Nor beside the fourth bird for a while, then through the middle of them at full speed.
void theyAnswerToAGuest() {
    PassingFlock f(4);
    f.place({0, 0, 40}, 0, open, deep);
    const auto go = [&](const Guest &g) { f.step(dt, g.pos, g.speed, open, deep, &g); };
    const Vec3 way0 = f.birds()[3].forward;
    Guest g{f.birds()[3].pos + Vec3{3, 0, 0}, way0 * 21};
    double nearest = 1e9, jump = 0;
    std::vector<FlockBird> last = f.birds();
    const auto watch = [&] {
        for (size_t b = 0; b < last.size(); ++b) {
            nearest = std::min(nearest, length(f.birds()[b].pos - g.pos));
            const Vec3 turn = f.birds()[b].forward - last[b].forward;
            jump = std::max(jump, length(turn) / dt);
        }
        last = f.birds();
    };
    for (int i = 0; i < 30 * 25; ++i) { // he keeps to the side of one of them, at his own speed
        const FlockBird &by = f.birds()[3];
        const Vec3 side = normalized(Vec3{by.forward.y, -by.forward.x, 0});
        Vec3 to = by.pos + side * 5 - g.pos;
        g.speed = by.forward * 21 + to * 0.6;
        if (length(g.speed) > 24)
            g.speed = normalized(g.speed) * 24;
        g.pos = g.pos + g.speed * dt;
        go(g);
        watch();
    }
    CHECK(f.company() > 0.9);
    CHECK(nearest > 1.8);
    const Vec3 middle = f.birds()[4].pos;
    const Vec3 ahead = f.birds()[4].forward;
    const Vec3 across = normalized(Vec3{ahead.y, -ahead.x, 0});
    g.speed = across * 34;
    g.pos = middle + ahead * 40 - across * 68;
    nearest = 1e9;
    PassingFlock still = f;
    double moved = 0;
    for (int i = 0; i < 30 * 4; ++i) {
        g.pos = g.pos + g.speed * dt;
        still.step(dt, g.pos, g.speed, open, deep);
        go(g);
        watch();
        for (size_t b = 0; b < last.size(); ++b)
            moved = std::max(moved, length(f.birds()[b].pos - still.birds()[b].pos));
    }
    CHECK(moved > 3);     // they open for him
    CHECK(nearest > 1.5); // and nobody is hit
    CHECK(jump < 3);      // rad/s: a swerve, not a twitch
    for (int i = 0; i < 30 * 30; ++i)
        f.step(dt, f.birds()[0].pos, calm, open, deep);
    CHECK(f.company() < 0.05);
    for (size_t b = 1; b < last.size(); ++b) // the line is whole again
        CHECK(length(f.birds()[b].pos - f.birds()[b - 1].pos) < 26);
}

// Each has another 4 to 10 m away, almost always, and their places are never quite the same.
void gatheredButNotInFormation() {
    for (std::uint32_t seed = 1; seed <= 8; ++seed) {
        PassingFlock f(seed);
        f.place({0, 0, 24}, 1, open, deep);
        const int count = int(f.birds().size()), ticks = 30 * 120;
        int good = 0, looks = 0;
        std::vector<double> low(count, 1e9), high(count, -1e9);
        for (int i = 0; i < ticks; ++i) {
            f.step(dt, f.birds()[0].pos, calm, open, deep);
            for (int b = 0; b < count; ++b) {
                const FlockBird &one = f.birds()[b];
                double next = 1e9;
                for (int c = 0; c < count; ++c)
                    if (c != b)
                        next = std::min(next, length(one.pos - f.birds()[c].pos));
                good += next > 4 && next < 10;
                looks += std::fabs(one.look) > 0.3;
                CHECK(next > 2.2 && next < 13);
                CHECK(one.pos.z > 15); // high enough to be seen from below
                if (b > 0) {
                    const double rise = one.pos.z - f.birds()[b - 1].pos.z;
                    low[b] = std::min(low[b], rise);
                    high[b] = std::max(high[b], rise);
                }
            }
        }
        CHECK(good > 0.9 * ticks * count);
        CHECK(looks > 0.05 * ticks * count && looks < 0.5 * ticks * count);
        for (int b = 1; b < count; ++b)
            CHECK(high[b] - low[b] > 1);
    }
}

// He joins wherever he likes and then flies a loose course of his own: from there on he has birds
// at 5 to 12 m ahead of him, within what the camera behind him shows to each side.
void heHasAPlaceInTheLine() {
    int ticks = 0, one = 0, two = 0;
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        PassingFlock f(seed);
        f.place({0, 0, 40}, 0, open, deep);
        const int by = 2 + int(seed) % 5;
        Guest g{f.birds()[by].pos + Vec3{seed % 2 ? 6.0 : -6.0, -7, -2}, {0, 18, 0}};
        for (int i = 0; i < 30 * 50; ++i) {
            const double t = i * dt, turn = 0.12 * std::sin(t * 0.33 + seed);
            g.speed = {18 * std::sin(turn), 18 * std::cos(turn), std::sin(t * 0.45)};
            g.pos = g.pos + g.speed * dt;
            f.step(dt, g.pos, g.speed, open, deep, &g);
            if (t < 6)
                continue;
            int near = 0;
            const Vec3 ahead = normalized(g.speed), lens = g.pos - ahead * 3.2;
            for (const FlockBird &b : f.birds()) {
                const double far = length(b.pos - g.pos);
                CHECK(far > 2.5);
                near += far > 5 && far < 12 && dot(normalized(b.pos - lens), ahead) > 0.82;
            }
            ++ticks;
            one += near >= 1;
            two += near >= 2;
        }
        CHECK(f.company() > 0.9);
    }
    CHECK(one > 0.95 * ticks);
    CHECK(two > 0.5 * ticks);
}

// As he is really flown: at his 30 m/s, braking and hurrying, turning by hand, up and down. They
// are the ones who keep to him.
void theyStayWithHimHoweverHeFlies() {
    for (int way = 0; way < 5; ++way) {
        int ticks = 0, one = 0, two = 0;
        for (std::uint32_t seed = 1; seed <= 10; ++seed) {
            PassingFlock f(seed);
            f.place({0, 0, 45}, 0, open, deep);
            Guest g{f.birds()[4].pos + Vec3{4, -7, -1}, {0, 0, 0}};
            double course = 0, speed = way == 0 ? 30 : 18;
            for (int i = 0; i < 60 * 40; ++i) {
                const double t = i / 60.0;
                double wish = 30, turn = 0, climb = 0;
                if (way == 1) // brakes
                    wish = std::fmod(t, 16) > 8 ? 14 : 30;
                if (way == 2) // 30 degrees a second for four seconds
                    turn = std::fmod(t, 14) > 10 ? (std::fmod(t, 28) > 14 ? -0.52 : 0.52) : 0;
                if (way == 3)
                    climb = 5 * std::sin(t * 0.5);
                if (way == 4)
                    wish = 38;
                speed += std::clamp(wish - speed, -8 / 60.0, 6 / 60.0);
                course += turn / 60;
                g.speed = {speed * std::sin(course), speed * std::cos(course), climb};
                g.pos = g.pos + g.speed * (1 / 60.0);
                f.step(1 / 60.0, g.pos, g.speed, open, deep, &g);
                if (t < 2)
                    continue;
                int near = 0;
                const Vec3 ahead = towards(course), lens = g.pos - ahead * 3.2;
                for (const FlockBird &b : f.birds()) {
                    const double far = length(b.pos - g.pos);
                    CHECK(far > 2.5);
                    near += far < 12 && dot(normalized(b.pos - lens), ahead) > 0.8;
                }
                ++ticks;
                one += near >= 1;
                two += near >= 2;
            }
        }
        CHECK(one > 0.97 * ticks);
        CHECK(two > 0.75 * ticks);
    }
}

// He tries to take them against the cape.
void heDoesNotLeadThemIntoLand() {
    for (std::uint32_t seed = 1; seed <= 10; ++seed) {
        PassingFlock f(seed);
        f.place({0, 0, 40}, 1.5708, shore, relief);
        Guest g{f.birds()[3].pos + Vec3{-6, 4, 0}, {0, 0, 0}};
        double least = 1e9;
        for (int i = 0; i < 30 * 120; ++i) {
            const FlockBird &by = f.birds()[3];
            const Vec3 left = normalized(Vec3{-by.forward.y, by.forward.x, 0});
            g.speed = by.forward * 18 + left * 5;
            g.pos = i % 600 ? g.pos + g.speed * dt : by.pos + left * 6;
            f.step(dt, g.pos, g.speed, shore, relief, &g);
            for (const FlockBird &b : f.birds())
                least = std::min(least, b.pos.z - std::max(0.0, relief.height(b.pos.x, b.pos.y)));
        }
        CHECK(least > PassingFlock::clearance);
    }
}

// Seconds until he has company again; he flies straight and level. 1e9 if he never has.
double again(PassingFlock &f, Guest &g, double most) {
    for (double t = 0; t < most; t += dt) {
        g.pos = g.pos + g.speed * dt;
        f.step(dt, g.pos, g.speed, open, deep, &g);
        if (f.company() > 0.9)
            return t;
    }
    return 1e9;
}

// A film holds him for as long as it takes to warm up, and 6 s more: they stand still with him.
void heldWithHimBeforeAFilm() {
    PassingFlock f(1), fresh(1);
    for (PassingFlock *one : {&f, &fresh})
        one->place({0, 0, 40}, 0, open, deep);
    Guest g{f.birds()[8].pos + Vec3{0, -6, -1}, {0, 0, 0}};
    for (int i = 0; i < 60 * (40 + 6); ++i)
        f.step(0, g.pos, g.speed, open, deep, &g);
    g.speed = {0, 17.5, 0};
    for (int i = 0; i < 30 * 20; ++i) {
        for (PassingFlock *one : {&f, &fresh})
            one->step(dt, g.pos, g.speed, open, deep, &g);
        g.pos = g.pos + g.speed * dt;
        for (size_t b = 0; b < f.birds().size(); ++b)
            CHECK(length(f.birds()[b].pos - fresh.birds()[b].pos) < 1e-6);
        int near = 0;
        for (const FlockBird &b : f.birds())
            near += length(b.pos - g.pos) < 12 && b.pos.y > g.pos.y;
        CHECK(near >= 1);
    }
}

// He flies with them, and then is still for a while, or glides slowly, turns away or goes
// elsewhere.
void theyComeBackToHim() {
    for (std::uint32_t seed = 1; seed <= 12; ++seed)
        for (int way = 0; way < 6; ++way) {
            PassingFlock f(seed);
            f.place({0, 0, 40}, 0, open, deep);
            Guest g{f.birds()[4].pos + Vec3{5, -6, 0}, {0, 18, 0}};
            CHECK(again(f, g, 20) < 20);
            const auto wait = [&](double s, const Guest *guest) {
                for (double t = 0; t < s; t += dt)
                    f.step(dt, g.pos, g.speed, open, deep, guest);
            };
            double most = 240;
            if (way == 0 || way == 1) { // 6 s as before a film, then a long rest
                g.speed = {0, 0, 0};
                wait(way ? 90 : 6, nullptr);
                most = way ? 240 : 60;
                g.speed = {0, 18, 0};
            } else if (way == 2) // a slow glide
                g.speed = {0, 11, 0};
            else if (way == 3) { // the other way
                g.speed = {0, -18, 0};
            } else { // somewhere else, near or out of their sight
                g.pos = g.pos + Vec3{way == 4 ? 900.0 : 9000.0, 300, 0};
                g.speed = {18, 0, 0};
            }
            if (way > 1)
                for (double t = 0; t < 15; t += dt) {
                    g.pos = g.pos + g.speed * dt;
                    f.step(dt, g.pos, g.speed, open, deep, &g);
                }
            CHECK(again(f, g, most) < most);
        }
}

// He is in the air from the first moment and nobody places them. In half of the flights he also
// goes elsewhere at once, rests on a rock, stops, or the game pauses or stumbles.
void theyArriveByThemselvesWhileHeFlies() {
    int came = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        PassingFlock f(seed);
        Guest g{{0, 0, 40}, {0, 0, 0}};
        bool there = false;
        for (int i = 0; i < 30 * 600; ++i) {
            const double t = i * dt, turn = seed + 0.6 * std::sin(t * 0.02);
            const int odd = seed % 2 ? 0 : i / 30 % 97;
            g.speed = Vec3{18 * std::sin(turn), 18 * std::cos(turn), 0} * (odd == 40 ? 0 : 1);
            if (seed % 2 == 0 && i % 5400 == 5399)
                g.pos = g.pos + Vec3{i % 10800 == 5399 ? 700.0 : 9000.0, 0, 0};
            const double s = odd == 50 ? 0 : odd == 60 && i % 30 == 0 ? 2.5 : dt;
            g.pos = g.pos + g.speed * s;
            f.step(s, g.pos, g.speed, open, deep, odd > 80 ? nullptr : &g);
            came += !there && !f.birds().empty();
            there = !f.birds().empty();
            for (const FlockBird &b : f.birds())
                CHECK(std::isfinite(length(b.pos) + length(b.forward) + b.bank + b.look + b.size) &&
                      b.pos.z > PassingFlock::clearance && b.pos.z < 200);
        }
    }
    CHECK(came >= 20);
}

// He comes from behind and passes slowly along the line, faster than they go by themselves.
void theyKeepUpWithHim() {
    PassingFlock f(4), alone(4);
    for (PassingFlock *one : {&f, &alone})
        one->place({0, 0, 40}, 0, open, deep);
    Guest g{f.birds().back().pos + Vec3{7, -15, 0}, {0, 22, 0}};
    for (int i = 0; i < 30 * 15; ++i) {
        g.pos = g.pos + g.speed * dt;
        f.step(dt, g.pos, g.speed, open, deep, &g);
        alone.step(dt, g.pos, g.speed, open, deep);
    }
    const double gained = f.birds()[0].pos.y - alone.birds()[0].pos.y;
    CHECK(gained > 20 && gained < 90);
}

void noneWithoutSea() {
    PassingFlock f(1);
    const Everywhere inland(-3000), high(200);
    CHECK(!await(f, {0, 0, 260}, inland, high));
}

void sameSeedSameFlock() {
    PassingFlock a(9), b(9), c(10);
    for (PassingFlock *f : {&a, &b, &c})
        for (int i = 0; i < 3000; ++i)
            f->step(dt, {20 * dt * i, 0, 40}, {20, 0, 0}, open, deep);
    CHECK(!a.birds().empty() && a.birds().size() == b.birds().size());
    CHECK(length(a.birds()[2].pos - b.birds()[2].pos) == 0);
    CHECK(c.birds().empty() || length(a.birds()[2].pos - c.birds()[2].pos) > 1);
}

} // namespace

int main() {
    passesNearAndLeavesUnseen();
    aLooseLine();
    beatsRunDownTheLine();
    neverThroughLand();
    placedBeforeTheEyeArrives();
    theyAnswerToAGuest();
    theyKeepUpWithHim();
    heldWithHimBeforeAFilm();
    theyArriveByThemselvesWhileHeFlies();
    theyComeBackToHim();
    gatheredButNotInFormation();
    heHasAPlaceInTheLine();
    theyStayWithHimHoweverHeFlies();
    heDoesNotLeadThemIntoLand();
    noneWithoutSea();
    sameSeedSameFlock();
    return check_result();
}
