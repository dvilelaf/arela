#include "arela/flock.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

constexpr double kTurn = 6.283185307179586;
constexpr double kStep = 150;           // m between nodes
constexpr double kSpeed = 16.5;         // m/s, on their own
constexpr double kSlow = 9, kFast = 50; // m/s, the least and the most, to keep up with a guest
constexpr double kAhead = 160;          // m of way known before the leader: what the spline needs
constexpr double kSlope = 0.16;         // steepest climb of the way
constexpr double kOver = 25;     // m of the way over the ground: the birds keep their own play
constexpr double kOffshore = 90; // m, no nearer to the shore if there is a choice
constexpr double kSlot = 8.5;    // s from one run of beats to the next
constexpr double kWait = 12;     // m/s, for him to catch up
constexpr double kHurry = 40;    // m/s, after him from far away
constexpr double kReach = 400;   // m from which they fly straight to their places beside him
constexpr double kFond = 300;    // s that they look for him after he has flown with them
constexpr double kGone = 3500;   // m: too far to come back, others come instead
constexpr double kLow = 24, kHigh = 110; // m over the sea: from below they are seen on the sky
// Where the guest has his neighbours, in m: one on each side, ahead enough to be in his sight.
constexpr double kHostAhead = 5.2, kHostAside = 3.9, kMateAhead = 6.6, kMateAside = 4.6;
constexpr double kOverHim = 0.8; // m

double smooth(double from, double to, double v) {
    const double s = std::clamp((v - from) / (to - from), 0.0, 1.0);
    return s * s * (3 - 2 * s);
}

// A fixed number 0..1 for each pair.
double luck(double a, double b) {
    const double v = std::sin(a * 127.1 + b * 311.7) * 43758.5453;
    return v - std::floor(v);
}

// Slow and without a period that can be noticed, -1..1.
double breath(double t, double seed) {
    return 0.6 * std::sin(t * 0.23 + seed * 40) + 0.4 * std::sin(t * 0.37 + seed * 91);
}

// Now and then, for some seconds, off to one side: -1..1.
double stray(double t, double seed) {
    const double at = t / 7 + seed * 30, turn = std::floor(at), into = (at - turn) * 1.3;
    if (into > 1 || luck(turn, seed * 50) > 0.45)
        return 0;
    const double s = std::sin(kTurn / 2 * into);
    return s * s * (luck(turn, seed * 90) < 0.5 ? -1 : 1);
}

Vec3 towards(double azimuth) { return {std::sin(azimuth), std::cos(azimuth), 0}; }

// Highest ground in a band under a straight piece of way, and the nearest that it gets to land.
struct Under {
    double ground = 0, offshore = 1e9;
};
Under under(const Vec3 &from, const Vec3 &to, const Terrain &coast, const Terrain &ground) {
    const Vec3 way = to - from;
    const Vec3 side = normalized(Vec3{way.y, -way.x, 0});
    Under found;
    for (int i = 1; i <= 6; ++i)
        for (int j = -1; j <= 1; ++j) {
            const Vec3 p = from + way * (i / 6.0) + side * (60.0 * j);
            found.ground = std::max(found.ground, ground.height(p.x, p.y));
            if (j == 0)
                found.offshore = std::min(found.offshore, coast.height(p.x, p.y));
        }
    return found;
}

} // namespace

double PassingFlock::any(double from, double to) {
    return from + (to - from) * (random() / 4294967296.0);
}

void PassingFlock::gather(const Vec3 &start, double azimuth) {
    flown = due = wander = joined = 0;
    pace = kSpeed;
    course = azimuth;
    level = std::clamp(start.z, kLow, kHigh);
    host = -1;
    met = false;
    // The line trails behind the leader, so the way begins well behind it.
    nodes.clear();
    for (int i = -3; i <= 1; ++i)
        nodes.push_back(start + towards(azimuth) * (i * kStep));
    members.clear();
    const int count = 8 + int(any(0, 7.999));
    double lean = any(0, 1) < 0.5 ? -1 : 1; // the side to which the line trails
    double side = 0;
    for (int i = 0; i < count; ++i) {
        Member m;
        // Each one beside and behind another, some closer than others; here and there it bends.
        m.gap = i == 0 ? 0 : any(0, 1) < 0.15 ? any(6, 7.5) : any(3.6, 6.2);
        if (i > 1 && any(0, 1) < 0.2)
            lean = -lean;
        side += i == 0 ? 0 : lean * any(1.8, 4);
        m.side = side;
        m.tempo = any(2.9, 3.5);
        for (double &s : m.seed)
            s = any(0, 1);
        m.phase = any(0, kTurn);
        members.push_back(m);
    }
}

void PassingFlock::place(const Vec3 &at, double azimuth, const Terrain &coast,
                         const Terrain &ground) {
    gather(at, azimuth);
    due = 30 * kSpeed; // the eye may still be on its way there
    extend(coast, ground);
    show(0, nullptr, nullptr, ground);
}

// A way that crosses ahead of the eye when it gets there. False if there is none now.
bool PassingFlock::meet(const Vec3 &eye, const Vec3 &eyeSpeed, const Terrain &coast,
                        const Terrain &ground) {
    const double after = any(55, 170);
    const double heading = any(0, kTurn), off = any(30, 85) * (any(0, 1) < 0.5 ? -1 : 1);
    Vec3 near = eye + eyeSpeed * after + towards(heading + kTurn / 4) * off;
    near.z = std::clamp(eye.z + eyeSpeed.z * 4 + any(2, 16), kLow, kHigh);
    const Vec3 start = near - towards(heading) * (kSpeed * after);
    if (std::hypot(start.x - eye.x, start.y - eye.y) < unseen + 50)
        return false;
    // All of it over open water: the coast is for those that nest there.
    Vec3 from = start - towards(heading) * (3 * kStep);
    const int pieces = int(std::ceil(kSpeed * after / kStep)) + 7; // and room to turn after it
    for (int i = 0; i < pieces; ++i) {
        const Vec3 to = from + towards(heading) * kStep;
        const Under u = under(from, to, coast, ground);
        if (u.offshore < kOffshore || u.ground > near.z - kOver)
            return false;
        from = to;
    }
    gather(start, heading);
    due = kSpeed * after;
    // Straight at first, with the slow swing of a line that finds its way.
    const Vec3 across = towards(heading + kTurn / 4);
    const double swing = any(-1, 1) * 40, turns = any(0.6, 1.4);
    for (int i = 2; i * kStep < kSpeed * after; ++i) {
        const double s = i * kStep / (kSpeed * after);
        nodes.push_back(start + towards(heading) * (i * kStep) +
                        across * (swing * std::sin(kTurn / 2 * s) * std::sin(kTurn * turns * s)));
    }
    return true;
}

// The next pieces of the way: a wide turn is kept or changed little by little, and land pushes it
// out to sea or, where there is no other way, up.
void PassingFlock::extend(const Terrain &coast, const Terrain &ground) {
    const auto cost = [&](const Vec3 &from, double azimuth, Vec3 &to) {
        to = from + towards(azimuth) * kStep;
        const Under u = under(from, to, coast, ground);
        const double want = std::max(level, u.ground + kOver);
        to.z = std::clamp(want, from.z - kSlope * kStep, from.z + kSlope * kStep);
        const double inside = std::max(0.0, u.ground + kOver - to.z);
        return inside * 50 + 0.05 * std::max(0.0, u.ground) +
               0.02 * std::max(0.0, 300 - u.offshore) + 4 * (u.offshore < kOffshore);
    };
    while ((double(nodes.size()) - 4) * kStep < flown + kAhead) {
        const Vec3 last = nodes.back(), way = last - nodes[nodes.size() - 2];
        const double now = std::atan2(way.x, way.y);
        // They are going somewhere: they swing about a course that only land changes for good.
        const double off = std::remainder(course - now, kTurn);
        course = now + 0.85 * off;
        wander = 0.7 * wander + 0.12 * off + any(-0.11, 0.11);
        const double seeks = fond > 0 ? 1 : 0;
        if (seeks > 0) {
            // Where he will be when they are at the end of the way. On his course they come in
            // beside him; far ahead of him or if he hardly moves, straight to him.
            const double speed = std::hypot(hisSpeed.x, hisSpeed.y);
            const double later = (kStep * (double(nodes.size()) - 4) - flown) / pace;
            const Vec3 to = him + hisSpeed * later - last;
            const double heading = std::atan2(hisSpeed.x, hisSpeed.y);
            const Vec3 along = towards(heading);
            const double lead = -dot(to, along), aside = dot(to, Vec3{along.y, -along.x, 0});
            const double want = speed < 8 || lead > 900
                                    ? std::atan2(to.x, to.y)
                                    : heading + std::clamp(0.006 * aside, -1.2, 1.2);
            const double turn = std::remainder(want - now, kTurn);
            course = now + turn;
            wander = std::clamp(turn, -0.6, 0.6);
        }
        level += any(-4, 4) + 0.6 * seeks * (height + kOverHim - level);
        level = std::clamp(level, kLow, kHigh);
        Vec3 best = last;
        double least = 1e18;
        for (int i = -3; i <= 3; ++i) {
            const double bend = i * (seeks > 0.5 ? 0.2 : 0.14); // they turn tighter for him
            Vec3 to, then;
            const double here = cost(last, now + bend, to) + 2 * std::abs(bend - wander);
            double next = 1e18; // and what it leads to
            for (int j = -1; j <= 1; ++j) {
                double ahead = 0;
                Vec3 on = to;
                for (int k = 1; k <= 4; ++k) {
                    ahead += cost(on, now + bend + j * 0.42 * k, then);
                    on = then;
                }
                next = std::min(next, ahead);
            }
            if (here + next < least) {
                least = here + next;
                best = to;
            }
        }
        nodes.push_back(best);
    }
}

// A uniform cubic B-spline: turns begin and end softly.
Vec3 PassingFlock::on(double way) const {
    const double at = std::clamp(way / kStep + 3, 1.0, double(nodes.size()) - 2.001);
    const int i = int(at);
    const double k = at - i, l = 1 - k;
    return nodes[i - 1] * (l * l * l / 6) + nodes[i] * ((3 * k * k * k - 6 * k * k + 4) / 6) +
           nodes[i + 1] * ((3 * l * l * l - 6 * l * l + 4) / 6) + nodes[i + 2] * (k * k * k / 6);
}

// Runs of beats that the leader begins and that go down the line. Each bird takes them up a little
// early or late, makes them longer or shorter, now and then lets one pass or beats alone.
double PassingFlock::beating(const Member &m, int place) const {
    const double t = time - 0.42 * place + 100 * kSlot;
    double most = 0;
    for (int back = 0; back < 2; ++back) {
        const double slot = std::floor(t / kSlot) - back;
        const double own = luck(slot, m.seed[0] * 50);
        const double start = slot * kSlot + 3.4 * luck(slot, 3) + 0.9 * (own - 0.5);
        const double lasts = (1.5 + 2.6 * luck(slot, 5)) *
                             (0.7 + 0.6 * luck(slot, m.seed[1] * 50)) *
                             (1 + 1.3 * std::max(0.0, pace - kSpeed) / 14); // speed costs beats

        if (place > 0 && own < 0.12)
            continue;
        most =
            std::max(most, smooth(0, 0.35, t - start) * (1 - smooth(-0.5, 0, t - start - lasts)));
    }
    const double alone = std::floor(time / 5.3 + m.seed[2]);
    const double into = (time / 5.3 + m.seed[2] - alone) * 5.3;
    if (luck(alone, m.seed[3] * 50) < 0.22)
        most = std::max(most, smooth(0, 0.35, into) * (1 - smooth(0.9, 1.4, into)));
    return most;
}

// Where one flies: x m behind the leader along the way, y to its right, z over it. Holes open and
// close, and each one passes it on to all those behind.
Vec3 PassingFlock::line(int place) const {
    Vec3 at{0, members[place].side * (1 + 0.15 * breath(time * 0.7, 0.3)), 0};
    for (int i = 0; i <= place; ++i)
        at.x += members[i].gap * (1 + 0.18 * breath(time, members[i].seed[0]));
    return at;
}

// The place of a guest behind that one.
Vec3 PassingFlock::slot(int place) const {
    const double lean = members[place + 1].side > members[place].side ? 1 : -1;
    return line(place) + Vec3{kHostAhead, lean * kHostAside, -kOverHim};
}

// Whether the open sea goes on for that long under them.
bool PassingFlock::open(const Vec3 &from, const Vec3 &to, const Terrain &ground) const {
    for (int i = 0; i <= 8; ++i) {
        const Vec3 p = from + (to - from) * (i / 8.0);
        if (ground.height(p.x, p.y) > std::max(3.0, p.z - 20))
            return false;
    }
    return true;
}

// While the guest is there the line has no way of its own: every place in it goes with him.
void PassingFlock::welcome(double dt, const Guest *guest, const Terrain &coast,
                           const Terrain &ground) {
    double nearest = 1e9;
    bool along = false;
    for (const FlockBird &b : shown) {
        const double far = length(b.pos - him);
        nearest = std::min(nearest, far);
        along = along || (far < 60 && dot(b.forward, normalized(hisSpeed)) > 0.6);
    }
    if (guest && !met && nearest < 150) { // they have seen him
        met = true;
        fond = std::max(fond, kFond / 5);
    }
    const double speed = std::hypot(hisSpeed.x, hisSpeed.y);
    const Vec3 ahead = him + Vec3{hisSpeed.x, hisSpeed.y, 0} * 7;
    const bool with = guest && speed > (host < 0 ? 8 : 6) && std::abs(hisSpeed.z) < 14 &&
                      (host >= 0 || along || fond > 0) && nearest < kReach && him.z < 2.5 * kHigh &&
                      open(him, ahead, ground) && open(shown.front().pos, him, ground) &&
                      open(shown.back().pos, him, ground);
    if (with) {
        fond = kFond;
        const double now = std::atan2(hisSpeed.x, hisSpeed.y);
        if (host < 0) { // the place that is nearest to him, not the first nor the last
            beside = now;
            curve = 0;
            double least = 1e18;
            for (int i = 0; i + 2 < int(members.size()); ++i)
                if (const double far = length(shown[i + 1].pos - him); far < least) {
                    least = far;
                    host = i;
                }
        }
        const double turn = std::remainder(now - beside, kTurn) * (1 - std::exp(-dt / 0.35));
        beside += turn;
        if (dt > 0)
            curve +=
                (std::clamp(turn / dt / speed, -0.05, 0.05) - curve) * (1 - std::exp(-dt / 0.4));
        pace = speed;
    } else {
        if (host >= 0)
            part(coast, ground);
        host = -1;
        double wanted = kSpeed;
        if (fond > 0) { // they wait for him, or hurry after him
            const Vec3 gap = him - shown[shown.size() / 2].pos;
            if (dot(shown[0].forward, hisSpeed) > 0.7 * speed && speed > 8)
                wanted = std::clamp(speed + 0.05 * dot(gap, shown[0].forward), kWait, kHurry);
            else if (length(gap) > 500)
                wanted = kHurry;
        }
        pace += std::clamp((wanted - pace) / 4, -2.5, 2.5) * dt;
    }
    height = him.z;
    joined += ((with ? 1 : 0) - joined) * (1 - std::exp(-dt / (with ? 1 : 4)));
}

// A way of their own again, from where the first one is and the nearest course that is free.
void PassingFlock::part(const Terrain &coast, const Terrain &ground) {
    const FlockBird &first = shown[0];
    const double now = std::atan2(first.forward.x, first.forward.y);
    course = now;
    for (int i = 0; i < 25; ++i) {
        const double azimuth = now + (i % 2 ? -1 : 1) * ((i + 1) / 2) * kTurn / 24;
        const Under u = under(first.pos, first.pos + towards(azimuth) * (4 * kStep), coast, ground);
        if (u.ground < std::max(3.0, first.pos.z - kOver)) {
            course = azimuth;
            break;
        }
    }
    nodes.clear();
    for (int i = -3; i <= 1; ++i)
        nodes.push_back(first.pos + towards(course) * (i * kStep));
    flown = wander = 0;
    due = 0;
    level = std::clamp(first.pos.z, kLow, kHigh);
}

// One gannet to its place: it turns, hurries and climbs as a bird can, never sideways nor back.
void PassingFlock::fly(Member &m, const Vec3 &to, const Vec3 &going, double dt,
                       const Terrain &ground) const {
    const Vec3 gap = to - m.pos, flat{gap.x, gap.y, 0};
    const Vec3 want =
        Vec3{going.x, going.y, 0} + flat * std::min(0.9, 20 / std::max(1.0, length(flat))) + m.push;
    const double fast = std::max(1.0, std::hypot(m.speed.x, m.speed.y));
    const double now = std::atan2(m.speed.x, m.speed.y);
    const double off = std::remainder(std::atan2(want.x, want.y) - now, kTurn);
    const double most = std::min(1.8, 28 / fast); // rad/s: he turns as hard himself
    const double turn = std::clamp(off / 0.25 + (host < 0 ? 0 : curve * pace), -most, most);
    m.turn += (turn - m.turn) * (1 - std::exp(-dt / 0.15));
    const double wanted = std::clamp(length(want) * (std::abs(off) > 1.2 ? 0.8 : 1), kSlow, kFast);
    const double faster = std::clamp((wanted - fast) / 0.35, -14.0, 14.0);
    const Vec3 along = towards(now + m.turn * dt) * (fast + faster * dt);
    // Over what is under it now and in a second and a half.
    double floor = 0;
    for (const double soon : {0.0, 0.7, 1.5})
        floor = std::max(floor, ground.height(m.pos.x + along.x * soon, m.pos.y + along.y * soon));
    const double high = std::max(to.z, floor + clearance + 3);
    const double rise = std::clamp(going.z + 1.1 * (high - m.pos.z) + m.push.z, -12.0, 9.0);
    m.speed = {along.x, along.y, m.speed.z + (rise - m.speed.z) * (1 - std::exp(-dt / 0.35))};
    m.pos = m.pos + m.speed * dt;
    const double low = std::max(0.0, ground.height(m.pos.x, m.pos.y)) + clearance;
    m.pos.z = std::max(m.pos.z, low + 0.1);
}

void PassingFlock::show(double dt, const Vec3 *eye, const Guest *guest, const Terrain &ground) {
    const std::vector<FlockBird> last = shown;
    shown.resize(members.size());
    for (int i = 0; i < int(members.size()); ++i) {
        Member &m = members[i];
        const Vec3 place = line(i);
        // Each one has its own play, and a rise of the leader runs down the line.
        const auto side = [&](double t) {
            return place.y + 0.6 * breath(t * 1.3, m.seed[1]) + 1.6 * stray(t, m.seed[3]);
        };
        const auto lift = [&](double t) {
            return 0.8 * breath((t - 0.42 * i) * 1.6, 0.7) + 0.5 * breath(t * 1.4, m.seed[2]) +
                   0.9 * stray(t, m.seed[0]);
        };
        constexpr double h = 0.25;
        Vec3 to, going; // its place and how fast it moves
        if (host >= 0) {
            // Ahead of him or behind along the curve that he flies, and to a side of it.
            const Vec3 his = slot(host);
            double before = his.x - place.x, right = side(time) - his.y;
            const double drift = (side(time + h) - side(time - h)) * (0.5 / h);
            if (i == host + 1) { // the one whose place he has flies at his other side
                before = kMateAhead + 0.8 * breath(time, m.seed[0]);
                right = (his.y > line(host).y ? 1 : -1) * kMateAside + right - (place.y - his.y);
            }
            const double bend = std::clamp(before * curve, -1.2, 1.2), half = bend / 2;
            const double chord = std::abs(half) > 1e-4 ? std::sin(half) / half : 1;
            const Vec3 ahead = towards(beside + bend), aside = towards(beside + bend + kTurn / 4);
            to = him + towards(beside + half) * (before * chord) + aside * right;
            to.z = him.z + kOverHim + lift(time);
            going = ahead * (pace * std::clamp(1 - curve * right, 0.7, 1.3)) + aside * drift;
            going.z = hisSpeed.z + (lift(time + h) - lift(time - h)) * (0.5 / h);
        } else {
            const auto at = [&](double ahead) { // s
                const double way = flown + pace * ahead - place.x;
                const Vec3 p = on(way), d = on(way + 1) - p;
                return p + normalized(Vec3{d.y, -d.x, 0}) * side(time + ahead) +
                       Vec3{0, 0, lift(time + ahead)};
            };
            to = at(0);
            going = (at(h) - at(-h)) * (0.5 / h);
        }
        if (int(last.size()) <= i) {
            m.pos = to;
            m.speed = going;
        }
        // What it has just been pushed with is what it beats against.
        const double e = std::max(beating(m, i), smooth(0.8, 4, length(m.push)));
        m.phase = std::fmod(m.phase + kTurn * m.tempo * (0.9 + 0.1 * e) * dt, kTurn);
        if (dt > 0) {
            Vec3 push{0, 0, 0};
            if (guest) { // away from where he will be when he is nearest, within a second or so
                const Vec3 gap = m.pos - guest->pos, rate = m.speed - guest->speed;
                const double fast = length(rate);
                const double soon = std::clamp(-dot(gap, rate) / (fast * fast + 1), 0.0, 1.3);
                Vec3 miss = gap + rate * soon;
                const double room = 5 + (host < 0 ? 0.45 : 0.1) * fast, near = length(miss);
                // Up or down, each its own way; those that go with him, over him.
                miss.z = 0.6 * miss.z + (host < 0 ? 0.4 * (m.seed[0] - 0.4) : 1.2);
                if (near < room && length(gap) < 60)
                    push = normalized(miss) *
                           (15 * (1 - near / room) + 50 * std::max(0.0, 1 - near / 3.5));
            }
            for (int j = 0; j < int(last.size()); ++j) { // nor into each other
                const Vec3 gap = m.pos - last[j].pos;
                const double near = length(gap);
                if (j != i && near < 3.4)
                    push = push + normalized(gap) * (9 * (1 - near / 3.4));
            }
            // Some see it sooner than others.
            m.push =
                m.push + (push - m.push) *
                             (1 - std::exp(-dt / (0.12 + (host < 0 ? 0.25 : 0.08) * m.seed[1])));
            fly(m, to, going, dt, ground);
        }
        const double fast = std::max(1.0, std::hypot(m.speed.x, m.speed.y));
        FlockBird &b = shown[i];
        b.forward = normalized(m.speed);
        const Vec3 right = normalized(Vec3{m.speed.y, -m.speed.x, 0});
        b.bank = std::atan(std::clamp(fast * m.turn / 9.81, -1.8, 1.8)) +
                 0.05 * breath(time * 2.1, m.seed[3]);

        const double up = std::max(0.0, -std::sin(m.phase)),
                     down = std::max(0.0, std::sin(m.phase));
        const double held = breath(time * 2.3, m.seed[2]); // a glide is never quite still
        b.wing.arm = 0.05 + 0.02 * held + e * (0.05 + 0.52 * std::cos(m.phase));
        b.wing.hand = -0.05 + 0.025 * breath(time * 1.9, m.seed[1]) + e * (0.12 * down - 0.62 * up);
        b.wing.sweep = 0.06 + 0.04 * held + 0.42 * e * up;
        b.wing.twist = e * (0.16 * down - 0.12 * up);
        b.pos = m.pos - Vec3{0, 0, 0.05 * e * std::cos(m.phase)}; // the body answers the wings
        // Heads turn quickly and stay: ahead, to a side or, often, to who flies among them.
        const double glance = std::floor(time / 2.6 + m.seed[1] * 9);
        const double why = luck(glance, m.seed[2] * 50);
        double look = why < 0.3 ? 5 * (why - 0.15) : 0;
        if (guest && why > 0.5 && length(guest->pos - b.pos) < 18) {
            const Vec3 eyes = guest->pos - b.pos;
            look = std::clamp(std::atan2(dot(eyes, right), dot(eyes, b.forward)), -1.0, 1.0);
        }
        m.look += (look - m.look) * (1 - std::exp(-dt / 0.16));
        b.look = m.look;
        b.size = eye ? 1 - smooth(unseen - 700, unseen - 100, length(b.pos - *eye)) : 1;
    }
}

void PassingFlock::step(double dt, const Vec3 &eye, const Vec3 &eyeSpeed, const Terrain &coast,
                        const Terrain &ground, const Guest *guest) {
    dt = std::min(dt, 0.1); // a stumble of the game slows them down, as it does him
    time += dt;
    if (guest && length(guest->speed) < 3) // on a rock, or held until the film begins
        guest = nullptr;
    him = guest ? guest->pos : eye;
    hisSpeed = guest ? guest->speed : eyeSpeed;
    if (shown.empty()) {
        wait -= dt;
        if (wait > 0)
            return;
        wait = 0.5; // looked for a few times a second at most
        if (!meet(eye, eyeSpeed, coast, ground))
            return;
        fond = fond > 0 ? kFond : 0;  // others of theirs, who look for him too
        show(0, &eye, guest, ground); // the rest reads where they are
    }
    fond = std::max(0.0, fond - dt);
    welcome(dt, guest, coast, ground);
    if (host < 0) {
        flown += pace * dt;
        extend(coast, ground);
    }
    show(dt, &eye, guest, ground);
    if (std::all_of(shown.begin(), shown.end(), [](const FlockBird &b) { return b.size <= 0; }) &&
        (fond > 0 ? length(shown[0].pos - eye) > kGone : flown > due)) {
        shown.clear();
        wait = fond > 0 ? any(2, 5) : any(50, 150);
    }
}

} // namespace arela
