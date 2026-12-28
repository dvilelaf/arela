#include "arela/flight.h"
#include "arela/solids.h"

#include <algorithm>
#include <cmath>

namespace arela {
namespace {

constexpr double G = 9.81, Pi = 3.14159265358979323846, Deg = Pi / 180;
constexpr double BodyRadius = 0.3;
constexpr double FoldedPullDeg = 10; // how much a full pull raises a folded dive: it always falls
constexpr double RockMin = 0.5;      // terrain below this is beach or sea bed, not rock
const Vec3 Z{0, 0, 1};

Vec3 unitOr(const Vec3 &a, const Vec3 &fallback) {
    const double n = length(a);
    return n > 1e-6 ? a * (1 / n) : fallback;
}
double clampTo(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double mix(double a, double b, double k) { return a + (b - a) * k; }
double smooth(double lo, double hi, double v) {
    const double k = clampTo((v - lo) / (hi - lo), 0, 1);
    return k * k * (3 - 2 * k);
}
double approach(double v, double target, double time) {
    return v + (target - v) * (1 - std::exp(-Flight::dt / std::max(time, 1e-3)));
}
double stick(double v, double lo) { return std::isfinite(v) ? clampTo(v, lo, 1) : 0; }
Vec3 turned(const Vec3 &v, const Vec3 &axis, double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c));
}

// Turns the frame (f, u) so that f moves towards d, at most maxAngle.
void turnFrame(Vec3 &f, Vec3 &u, const Vec3 &d, double maxAngle) {
    const Vec3 c = cross(f, d);
    const double s = length(c), angle = std::atan2(s, dot(f, d));
    // Straight behind: pitch over, which is how a bird falls out of a vertical climb.
    const Vec3 axis = s > 1e-9 ? c * (1 / s) : cross(f, u);
    const double a = std::min(angle, maxAngle);
    f = unitOr(turned(f, axis, a), f);
    u = turned(u, axis, a);
    u = unitOr(u - f * dot(u, f), Z);
}

// Horizontal heading, also defined when flying straight up or down.
Vec3 heading(const Vec3 &f, const Vec3 &u) {
    Vec3 h{f.x, f.y, 0};
    if (length(h) < 0.2)
        h = Vec3{u.x, u.y, 0} * (f.z < 0 ? 1.0 : -1.0);
    return unitOr(h, {0, 1, 0});
}

double bankOf(const Vec3 &f, const Vec3 &u) {
    const Vec3 level = Z - f * f.z;
    if (length(level) < 1e-4)
        return 0;
    return std::atan2(dot(u, cross(f, level)), dot(u, level));
}

// The tightest bank the speed can hold in level flight.
double holdableBank(double airspeed, const FlightParams &p) {
    const double share = std::pow(p.stallSpeed / std::max(airspeed, 1.0), 2);
    return std::max(std::acos(std::min(1.0, 1.05 * share)), 15 * Deg);
}

// Rock under a point; far below everything where there is no data.
double groundAt(const Terrain &t, double x, double y) {
    const double h = t.height(x, y);
    return h > -1000 ? h : -1e6;
}

// The same without what is built on it.
double landAt(const Terrain &t, double x, double y) {
    const double h = t.land(x, y);
    return h > -1000 ? h : -1e6;
}

// Can a bird stand here: land, not too steep and even over its feet. h: the ground.
bool standable(const Terrain &t, double x, double y, double slopeDeg, double &h) {
    constexpr double e = 0.4;
    h = groundAt(t, x, y);
    if (h < RockMin)
        return false;
    const double gx = (groundAt(t, x + e, y) - groundAt(t, x - e, y)) / (2 * e),
                 gy = (groundAt(t, x, y + e) - groundAt(t, x, y - e)) / (2 * e);
    if (std::hypot(gx, gy) > std::tan(slopeDeg * Deg))
        return false;
    for (int i = 0; i < 8; ++i) {
        const double dx = e * std::cos(i * Pi / 4), dy = e * std::sin(i * Pi / 4);
        if (std::fabs(groundAt(t, x + dx, y + dy) - h - gx * dx - gy * dy) > 0.15)
            return false;
    }
    return true;
}

// The landing curve at s, 0..1: from p0 with velocity v0 to p1, arriving gently from above.
Vec3 onLanding(const BirdState &b, double s) {
    const double s2 = s * s, s3 = s2 * s;
    const Vec3 end{0, 0, -0.3};
    return b.landFrom * (2 * s3 - 3 * s2 + 1) + b.landVel * (b.landTime * (s3 - 2 * s2 + s)) +
           b.landTo * (3 * s2 - 2 * s3) + end * (b.landTime * (s3 - s2)) +
           Z * (16 * b.landHump * s2 * (1 - s) * (1 - s));
}

bool landingClear(const BirdState &b, const Terrain &t, double seaHeight) {
    // Under the eaves of a house, the roof over it is no ground to begin from.
    if (t.solids() && b.landFrom.z < groundAt(t, b.landFrom.x, b.landFrom.y))
        return false;
    const int n = 20 + int((length(b.landTo - b.landFrom) + 2 * b.landHump) / 0.15);
    for (int i = 1; i <= n; ++i) {
        const Vec3 q = onLanding(b, double(i) / n);
        if (q.z < groundAt(t, q.x, q.y) + Flight::footHeight - 0.01 || q.z < seaHeight + 0.2 ||
            (t.solids() && t.solids()->nearest(q, 0.25).distance < 0.2)) // nor along a wall
            return false;
    }
    return true;
}

// Is there air to flap into from p along d.
bool openAir(const Terrain &t, const Vec3 &p, const Vec3 &d) {
    for (int r = 1; r <= 30; ++r)
        if (groundAt(t, p.x + d.x * r, p.y + d.y * r) > p.z - Flight::footHeight + 0.2 * r)
            return false;
    return true;
}

constexpr double HopSpeed = 6, HopTime = 1, CrouchTime = 0.25;

// Does a hop from p along d fall clear of the rock into a drop.
bool dropsOff(const Terrain &t, const Vec3 &p, const Vec3 &d, double rise) {
    Vec3 q = p;
    for (int i = 1; i <= 60; ++i) {
        const double s = HopTime * i / 60;
        q = p + d * (HopSpeed * s) + Z * (rise * s - G * s * s / 2);
        if (q.z < groundAt(t, q.x, q.y) + Flight::footHeight - 0.01)
            return false;
    }
    return groundAt(t, q.x, q.y) < p.z - Flight::footHeight - 4;
}

// Turns a frame towards level flight along h, at most maxAngle for each of heading and roll.
void levelTowards(Vec3 &f, Vec3 &u, const Vec3 &h, double maxAngle) {
    turnFrame(f, u, h, maxAngle);
    u = turned(u, f, -clampTo(bankOf(f, u), -maxAngle, maxAngle));
}

} // namespace

bool FlightParams::set(const std::string &name, double v) {
    if (!std::isfinite(v))
        return false;
#define X(field, value)                                                                            \
    if (name == #field) {                                                                          \
        field = v;                                                                                 \
        return true;                                                                               \
    }
    ARELA_FLIGHT_PARAMS(X)
#undef X
    return false;
}

const std::vector<std::string> &FlightParams::names() {
    static const std::vector<std::string> all = {
#define X(field, value) #field,
        ARELA_FLIGHT_PARAMS(X)
#undef X
    };
    return all;
}

FlightParams FlightParams::between(const FlightParams &a, const FlightParams &b, double k) {
    FlightParams p;
#define X(field, value) p.field = mix(a.field, b.field, k);
    ARELA_FLIGHT_PARAMS(X)
#undef X
    return p;
}

FlightInput steerToward(const BirdState &s, const Vec3 &aimDir, const FlightParams &p) {
    FlightInput in;
    const bool figure = s.figure != Figure::None;
    const Vec3 aim = unitOr(aimDir, s.pathForward),
               h = figure ? heading(s.figureAxis, Z) : heading(s.pathForward, s.pathUp);
    const double across = std::sqrt(aim.x * aim.x + aim.y * aim.y);
    double error =
        std::atan2(aim.x * h.y - aim.y * h.x, aim.x * h.x + aim.y * h.y); // right positive
    // Behind the bird either side will do: keep the turn already begun.
    if (std::fabs(error) > 150 * Deg && error * s.bank < 0 && std::fabs(s.bank) > 5 * Deg)
        error = -error;
    const double turnRate = error * smooth(0.05, 0.3, across) / p.aimTime;
    const double hold = std::min(holdableBank(s.airspeed, p), s.maxBank);
    in.roll = clampTo(std::atan(s.airspeed * turnRate / G), -hold, hold) / s.maxBank;

    const double path = std::asin(clampTo(aim.z, -1, 1)) / Deg;
    const double open = path - s.power * p.flapClimbDeg;
    const double folded = (path + p.diveDeg) / FoldedPullDeg;
    in.pitch = clampTo(
        mix(open / (open > 0 ? p.climbDeg : p.descendDeg), folded, smooth(0.2, 0.8, s.fold)), -1,
        1);
    // Pulling up in a steep bank would only turn it past the aim: first the wings, then up.
    const double excess = (s.bank - in.roll * s.maxBank) * (s.bank < 0 ? -1 : 1) / Deg;
    in.pitch = std::min(in.pitch, 1 - smooth(10, 40, excess) * (1 - s.fold));
    if (figure) // its wings close and beat by themselves
        in.pitch = clampTo(path / (path > 0 ? p.climbDeg : p.descendDeg), -1, 1);
    return in;
}

void Flight::reset(const Vec3 &pos, const Vec3 &vel) {
    b = BirdState{};
    b.pos = pos;
    b.vel = vel;
    b.airspeed = length(vel);
    b.pathForward = unitOr(vel, {0, 1, 0});
    const Vec3 r = unitOr(cross(b.pathForward, Z), {1, 0, 0});
    b.pathUp = cross(r, b.pathForward);
    b.forward = b.pathForward;
    b.up = b.pathUp;
    b.right = r;
}

void Flight::perch(const Vec3 &feet, const Vec3 &to) {
    reset(feet + Z * footHeight, heading(to, Z));
    b.vel = {0, 0, 0};
    b.airspeed = 0;
    b.mode = BirdMode::Perched;
    b.flare = 1;
    b.lift = 0;
    b.facing = b.pathForward;
    b.keepsFacing = true;
}

void Flight::step(const FlightInput &raw, const Terrain &terrain, const Wind &wind, const Sea &sea,
                  double t) {
    FlightInput in = raw;
    in.roll = stick(raw.roll, -1);
    in.pitch = stick(raw.pitch, -1);
    in.flap = stick(raw.flap, 0);
    in.fold = stick(raw.fold, 0);
    b.splash = b.surface = b.graze = b.crash = false;
    b.grazeWait = std::max(0.0, b.grazeWait - dt);
    b.fedLeft = std::max(0.0, b.fedLeft - dt);
    const Vec3 before = b.pos;
    Vec3 blows = wind.at(b.pos, t);
    const double gale = wind.gale();
    carry(blows, gale);
    blows.z = mix(blows.z, b.meanAir.z, gale); // the rest of it is in what carries the bird
    double seaHeight = sea.height(b.pos.x, b.pos.y, t);
    if (params.floats < 0.5 && b.mode != BirdMode::Floating) { // over the crests to come
        const double here = seaHeight;
        for (double s : {0.2, 0.4, 0.7})
            seaHeight =
                std::max(seaHeight, sea.height(b.pos.x + b.vel.x * s, b.pos.y + b.vel.y * s, t));
        b.skims = in.fold > 0.1 && pullsOut(terrain, seaHeight);
        if (b.skims) {
            in.fold = 0;
            // Down to the water, and there it goes on by itself, unless the player pulls up.
            if (in.pitch < 0.3)
                in.pitch = b.pos.z < here + 6 ? -0.2 : -1;
            in.acro = in.brake = false;
            seaHeight += 0.5;
        }
    } else
        b.skims = false;
    wings(in, blows.z, gale);
    const Vec3 wasForward = b.forward, wasUp = b.up;

    const Vec3 light = felt(blows), w = light + (blows - light) * b.hang + b.carried;
    if (b.mode == BirdMode::Underwater)
        swim(in, seaHeight);
    else if (b.mode == BirdMode::Floating)
        floatOnSea(in, terrain, blows, seaHeight);
    else if (b.mode == BirdMode::Perched)
        perched(in, terrain, blows);
    else {
        seekPerch(in, terrain, seaHeight);
        if (b.landing)
            flareDown(in, terrain);
        else {
            const bool hangs = hangsHere(in, blows);
            b.hang = approach(b.hang, hangs, hangs ? 0.5 : 1.5); // it gathers speed again
            if (b.launchLeft > 0)
                launch(w);
            else if (b.exits)
                beatOut(in, terrain, w, seaHeight);
            else if (hangs)
                hang(in, blows);
            else if (b.figure != Figure::None || beginsBarrel(in))
                barrel(in, terrain, w, seaHeight);
            else {
                in.acro &= std::fabs(in.pitch) >= 0.6; // too slow for a figure: it just flies on
                turnedByGale(blows, gale);
                fly(in, terrain, w, seaHeight);
            }
            touchSea(in, sea.height(b.pos.x, b.pos.y, t));
        }
    }
    const bool onFeet = b.landing || b.mode == BirdMode::Perched;
    if (!onFeet)
        touchRock(terrain, before, seaHeight);
    // The last, so that no slope of the ground pushes it into a wall.
    if (const Solids *built = onFeet ? nullptr : terrain.solids())
        meet(*built, before);
    if (b.graze || b.crash || (b.mode != BirdMode::Flying && b.mode != BirdMode::Diving)) {
        b.figure = Figure::None;
        b.figureOffset = {0, 0, 0};
    }
    if (onFeet || b.mode == BirdMode::Underwater || b.mode == BirdMode::Floating)
        b.hang = 0;

    b.airspeed = b.mode == BirdMode::Underwater ? length(b.vel) : length(b.vel - w);
    b.bank = bankOf(b.pathForward, b.pathUp);
    b.right = cross(b.pathForward, b.pathUp);
    const bool inAir = b.mode == BirdMode::Flying || b.mode == BirdMode::Diving;
    const double attack = onFeet ? b.nose : inAir ? (6 * b.lift - 2) * Deg * (1 - b.fold) : 0;
    Vec3 forward = turned(b.pathForward, b.right, attack), up = turned(b.pathUp, b.right, attack);
    // Braking slows the body down to where the lift jumps, and landings and take-offs change its
    // attitude at once: the body follows at under 2 degrees a step, until it has caught up.
    if (in.brake && !in.acro && inAir)
        b.smoothLeft = std::max(b.smoothLeft, dt);
    if (onFeet || b.smoothLeft > 0) {
        Vec3 f = wasForward, u = wasUp;
        turnFrame(f, u, forward, 1.2 * Deg);
        const Vec3 wanted = unitOr(up - f * dot(up, f), u);
        const double roll = std::atan2(dot(cross(u, wanted), f), dot(u, wanted));
        u = turned(u, f, clampTo(roll, -0.7 * Deg, 0.7 * Deg));
        b.smoothLeft = std::max(0.0, b.smoothLeft - dt);
        if (dot(f, forward) < std::cos(0.5 * Deg) || dot(u, up) < std::cos(0.5 * Deg))
            b.smoothLeft = std::max(b.smoothLeft, dt);
        forward = f;
        up = u;
        b.right = unitOr(cross(f, u), b.right);
    }
    b.forward = forward;
    b.up = up;
}

// What the wind does to the path: up and down all of it, and along the ground a little, so that the
// bird goes where it points and gets there.
Vec3 Flight::felt(const Vec3 &wind) const {
    const double flat = std::hypot(wind.x, wind.y);
    if (flat < 1e-6)
        return wind;
    const double most = params.windMost * std::max(b.airspeed, 10.0);
    const double keep = most * std::tanh(params.windShare * flat / most) / flat;
    return {wind.x * keep, wind.y * keep, wind.z};
}

// A storm takes the bird along: hard going against it, fast with it, and with every gust. It moves
// with that air, so its airspeed does not change. The gusts from the side put it on one wing.
void Flight::carry(const Vec3 &wind, double gale) {
    if (length(b.meanAir) == 0) // it was not there before
        b.meanAir = wind;
    b.meanAir = b.meanAir + (wind - b.meanAir) * (1 - std::exp(-dt / 3));
    const bool flies = (b.mode == BirdMode::Flying || b.mode == BirdMode::Diving) && !b.landing &&
                       b.launchLeft <= 0 && !b.exits;
    if (!flies) {
        b.carried = {0, 0, 0};
        b.tossed = approach(b.tossed, 0, 0.3);
        return;
    }
    const Vec3 h = heading(b.pathForward, b.pathUp), side = cross(h, Z), gust = wind - b.meanAir;
    const double share = gale * (1 - b.hang) * std::min(params.galeShare * b.airspeed / 25, 0.7);
    Vec3 to = (h * dot(wind, h) + side * (params.galeAside * dot(wind, side))) * share;
    to.z = gale * (1 - b.hang) * gust.z;
    const Vec3 more = (to - b.carried) * (1 - std::exp(-dt / 0.6));
    b.carried = b.carried + more;
    b.vel = b.vel + more;
    const double puff = std::tanh(params.tossDeg * dot(gust, side) / params.tossMostDeg);
    b.tossed = approach(b.tossed, gale * params.tossMostDeg * Deg * puff, 0.15);
}

void Flight::wings(const FlightInput &raw, double rising, double gale) {
    const bool wet = b.mode == BirdMode::Underwater ||
                     (b.mode == BirdMode::Floating && b.afloat < -0.25); // it dips
    FlightInput in = raw;
    // Left alone it beats lightly for a moment and glides for a while, around its cruise. It does
    // not climb hard that way: that is for the player's own beats, or for the speed it has.
    const bool alone = (b.mode == BirdMode::Flying) && !in.acro && !in.brake && in.fold < 0.1 &&
                       in.flap < 0.05 && in.pitch > -0.25 && !b.landing;
    const double cruise =
        mix(params.cruiseSpeed, params.glideSpeed, params.soars * smooth(0.4, 1.4, rising));
    const double luck = std::fmod(b.series * 0.618, 1); // no two series or glides are as long
    const double band = params.cruiseBand * (0.75 + 0.5 * luck);
    const bool cruised = b.cruising;
    b.cruising = alone && b.airspeed < cruise + (b.cruising ? band : -band);
    b.series += cruised && !b.cruising;
    if (b.cruising)
        in.flap = params.cruiseStroke * smooth(params.cruiseClimb + 0.5, params.cruiseClimb - 0.5,
                                               b.airspeed * b.pathForward.z);
    if (b.figure == Figure::Barrel) { // half closed as it turns, and a beat to come out of it
        in.fold = b.figurePhase > 0.08 && b.figurePhase < 0.68 ? 0.5 : 0;
        in.flap = b.figurePhase > 0.80 ? 0.7 : 0;
    }
    if (b.exits) {
        in.flap = raw.flap > 0.2 ? 1 : 0.8; // by itself; asked to beat, harder
        in.fold = 0;
    }
    if (b.hang > 0.1) // the weaker the air, the more it beats
        in.flap = 0.5 * b.hang * smooth(1.2, 0.2, rising) *
                  smooth(1.6, 1, b.airspeed / params.stallSpeed);
    b.fold = approach(b.fold, wet ? 1 : in.fold, params.foldTime);
    const double strongest = 1 - 0.25 * b.fatigue;
    const double push = wet ? 0 : std::min(in.flap, strongest) * (1 - b.fold);
    // Asked to beat it does so in series, once it is fast and unless it climbs: in the short glide
    // between two its power goes on, so that it loses neither speed nor height.
    if (raw.flap < 0.5 || b.mode != BirdMode::Flying || in.acro || in.brake || b.fold > 0.1 ||
        b.exits || b.launchLeft > 0 || b.landing || b.hang > 0.1 ||
        b.airspeed < 0.95 * params.cruiseSpeed || b.pathForward.z > std::sin(9 * Deg)) {
        b.resting = false;
        b.seriesTime = 0;
    } else if ((b.seriesTime += dt) >
               (b.resting ? params.restsFor : params.beatsFor) * (0.7 + 0.6 * luck)) {
        b.resting = !b.resting;
        b.seriesTime = 0;
        b.series += b.resting;
    }
    b.power = approach(b.power, push, 0.1);
    // In a storm it fights: beats in fits, longer against it, that hold it and give no speed.
    const double against =
        smooth(-10, 15, -dot(b.meanAir, heading(b.pathForward, b.pathUp))) * gale;
    if ((b.fightTime -= dt) <= 0) {
        b.fighting = !b.fighting;
        const double other = std::fmod(++b.fights * 0.618, 1);
        b.fightTime =
            b.fighting ? 0.5 + (0.3 + 0.9 * against) * other : 2.6 - 1.9 * against * other;
    }
    const bool fights = b.fighting && b.mode == BirdMode::Flying && !in.acro && !in.brake &&
                        b.fold < 0.1 && !b.landing && b.launchLeft <= 0 && b.hang <= 0.1;
    const double fight = fights ? (0.35 + 0.35 * against) * gale : 0;
    b.stroke = approach(b.stroke, std::max(b.resting ? 0 : push, fight), 0.1);
    if (b.power > 0.6 && b.fedLeft <= 0)
        b.fatigue = std::min(1.0, b.fatigue + dt / params.tireTime);
    else
        b.fatigue = std::max(0.0, b.fatigue - dt / params.restTime);
    // A started beat is always finished.
    if (b.stroke > 0.03 || b.flapPhase > 0) {
        const double next = b.flapPhase + 2 * Pi * params.flapHertz * (0.7 + 0.3 * b.stroke) * dt;
        b.flapPhase = next < 2 * Pi ? next : b.stroke > 0.03 ? next - 2 * Pi : 0;
    }
}

// Bank asked by the player plus the steer-away from rock. minPath: lowest path angle the assist
// allows.
double Flight::wantedBank(const FlightInput &in, const Terrain &terrain, double seaHeight,
                          double &minPath) {
    b.maxBank = (assist == Assist::Serene    ? params.bankSereneDeg
                 : assist == Assist::Natural ? params.bankNaturalDeg
                                             : params.bankFreeDeg) *
                Deg;
    double bank = in.roll * b.maxBank;
    if (assist != Assist::Free) {
        const double hold = holdableBank(b.airspeed, params);
        bank = clampTo(bank, -hold, hold);
    }
    minPath = -Pi;
    if (!b.skims && (assist == Assist::Free || in.pitch < -0.3 || b.perchReady)) {
        b.avoidSide = 0;
        return bank;
    }

    const double speed = std::max(length(b.vel), 8.0);
    const Vec3 course = unitOr({b.vel.x, b.vel.y, 0}, heading(b.pathForward, b.pathUp));
    const Vec3 side{course.y, -course.x, 0};
    const double along = std::sqrt(b.vel.x * b.vel.x + b.vel.y * b.vel.y) / speed,
                 climb = b.vel.z / speed;
    double danger[3] = {0, 0, 0}; // left, ahead, right
    double floor = seaHeight + 0.6;
    for (int i = 0; i < 3; ++i) {
        const Vec3 dir = unitOr(course + side * (0.8 * (i - 1)), course);
        for (int k = 1; k <= 5; ++k) {
            const double share = k / 5.0, reach = speed * params.avoidSeconds * share;
            const double rock =
                landAt(terrain, b.pos.x + dir.x * reach * along, b.pos.y + dir.y * reach * along);
            if (rock < RockMin)
                continue;
            const double sunk = rock + params.clearance - (b.pos.z + climb * reach);
            const double over = std::atan2(rock + params.clearance - b.pos.z, reach);
            danger[i] = std::max(danger[i],
                                 clampTo(sunk / 8, 0, 1) * (1.3 - share) *
                                     smooth(10 * Deg, 30 * Deg, std::atan2(rock - b.pos.z, reach)));
            // Rock that can be passed over raises the path; the rest is steered around.
            if (i == 1 && over < 35 * Deg)
                minPath = std::max(minPath, over);
        }
    }
    const double under = landAt(terrain, b.pos.x, b.pos.y);
    if (under > RockMin)
        floor = std::max(floor, under + params.clearance);
    // Steepest descent from which a gentle pull-out still clears the surface below.
    if (b.fold < 0.4) {
        const double radius = speed * speed / (4 * G * (params.maxLoad / 7));
        const double late = b.skims ? std::max(-b.vel.z, 0.0) * 0.2 : 0; // it takes a while to turn
        minPath =
            std::max(minPath, -std::acos(clampTo(1 - (b.pos.z - floor - late) / radius, -1, 1)));
        if (params.floats < 0.5 && b.pos.z < floor) // over the waves as they come
            minPath = std::max(minPath, clampTo((floor - b.pos.z) / (0.3 * speed), 0, 0.4));
    }

    if (danger[1] <= 0) {
        b.avoidSide = 0;
        return bank;
    }
    if (b.avoidSide == 0) {
        const double difference = danger[0] - danger[2];
        b.avoidSide = std::fabs(difference) > 0.05              ? (difference > 0 ? 1 : -1)
                      : bankOf(b.pathForward, b.pathUp) < -0.05 ? -1
                                                                : 1;
    }
    if (in.roll * b.avoidSide < -0.3)
        return bank; // the player insists
    const double steer = b.avoidSide * std::min(1.0, 1.5 * danger[1]) * params.avoidBankDeg * Deg;
    return clampTo(bank + steer, -std::max(b.maxBank, std::fabs(steer)),
                   std::max(b.maxBank, std::fabs(steer)));
}

void Flight::fly(const FlightInput &in, const Terrain &terrain, const Vec3 &wind,
                 double seaHeight) {
    Vec3 &f = b.pathForward;
    Vec3 &u = b.pathUp;
    Vec3 air = b.vel - wind;

    const double speed = length(air);
    // A gust puts it on one wing, less in a turn or a dive, but the course is the player's.
    const double rock = b.tossed * (1 - 0.8 * smooth(0.2, 0.7, std::fabs(in.roll))) * (1 - b.fold);
    if (!in.acro && rock != 0) {
        const double turn = G * std::tan(rock) / std::max(speed, 8.0) * dt;
        for (Vec3 *v : {&air, &f, &u})
            *v = turned(*v, Z, turn);
    }
    Vec3 d = speed > 0.5 ? air * (1 / speed) : f;
    const double off = std::acos(clampTo(dot(f, d), -1, 1));
    turnFrame(f, u, d, std::min(off * 0.6, 9 * clampTo(speed / 8, 0.1, 1) * dt));

    const double path = std::asin(clampTo(d.z, -1, 1)), level = std::cos(path);
    double bank = bankOf(f, u);
    const double relative = speed / params.glideSpeed,
                 q = relative * relative; // lift = G * q * coefficient
    const double maxLift =
        std::pow(params.glideSpeed / params.stallSpeed, 2) * mix(1, params.foldedLift, b.fold) +
        0.4 * b.power + (in.brake ? 0.4 : 0);

    // Attitude rules: a wanted roll rate and a wanted lift, in m/s2.
    double wantedRate, lift, maxLoad = params.maxLoad;
    if (in.acro) {
        b.avoidSide = 0;
        wantedRate = in.roll * params.acroRollRateDeg * Deg;
        maxLoad = params.acroLoad;
        lift = G * u.z + in.pitch * (in.pitch > 0 ? maxLoad : 2.0) * G;
    } else {
        double minPath;
        const double target = wantedBank(in, terrain, seaHeight, minPath) + rock;
        const double slow = assist == Assist::Free ? params.freeLevelFactor : 1;
        const double limit =
            (std::fabs(bank) > 100 * Deg ? 0.8 * params.acroRollRateDeg : params.rollRateDeg) * Deg;
        wantedRate =
            clampTo((target - bank) / (params.bankTime * (std::fabs(in.roll) < 0.02 ? slow : 1)),
                    -limit, limit) *
            smooth(0.02, 0.3, level);

        const double load = 1 / std::max(std::cos(target), 0.2);
        const double trim =
            params.trimSpeed - 1.5 * std::max(in.pitch, 0.0) - 1.5 * b.power - (in.brake ? 3.5 : 0);
        double slowest = -load / params.glideRatio +
                         params.softStallDegPerMs * Deg * (speed - trim * std::pow(load, 0.4));
        // Beating hard gives enough thrust to keep the nose up even when slow.
        const double powered = (10 * b.power - 4 * load) * Deg;
        slowest = std::max(slowest, mix(-Pi / 2, powered, smooth(0.3, 0.6, b.power)));
        double wanted = in.pitch * (in.pitch > 0 ? params.climbDeg : params.descendDeg) * Deg +
                        b.power * params.flapClimbDeg * Deg;
        wanted = std::max(wanted, minPath);
        wanted = std::max(std::min(wanted, slowest), -params.descendDeg * Deg);
        const double dive = (-params.diveDeg + FoldedPullDeg * std::max(in.pitch, 0.0)) * Deg;
        wanted = mix(wanted, dive, smooth(0.2, 0.8, b.fold));

        const double time = params.pathTime * (std::fabs(in.pitch) < 0.02 ? slow : 1);
        const double upwards = speed * (wanted - path) / time + G * level;
        const double c = std::cos(bank);
        // Only the player pushes the bird down; a slow bird just lets its nose drop.
        const double least =
            in.pitch < -0.02 || b.fold > 0.2 || speed > params.trimSpeed + 1 ? -G : 0;
        lift = clampTo(upwards, least, maxLoad * G) / std::max(c, 0.17) * smooth(-0.1, 0.2, c);
    }
    b.rollRate = approach(b.rollRate, wantedRate, 0.05);
    u = turned(u, f, b.rollRate * dt);

    lift = clampTo(lift, -maxLoad * G, maxLoad * G);
    const double coefficient = clampTo(lift / (G * std::max(q, 0.01)), -0.65 * maxLift, maxLift);
    b.lift = approach(b.lift, coefficient, params.liftTime);
    const double aligned = std::max(0.0, dot(f, d));
    lift = G * q * b.lift * aligned;
    b.loadFactor = lift / G;

    // Drag, m/s2.
    const double unit = G / (2 * params.glideRatio) * q;
    const double open = unit + G * std::pow(speed / params.openLimitSpeed, 8);
    const double folded = G * std::pow(speed / params.foldedMaxSpeed, 2.5);
    double drag = mix(open, folded, b.fold) + unit * b.lift * b.lift;
    if (in.acro)
        drag *= params.acroDrag;
    if (in.brake)
        drag += params.brakeDrag * std::min(1.0, speed / 20);
    drag += unit * 20 * (1 - aligned);
    if (!b.cruising && b.power < 0.1 && b.fold < 0.1 && !in.brake && !in.acro)
        drag *= 1 - params.cruiseEase * smooth(8, 3, std::fabs(speed - params.cruiseSpeed));
    // One that soars takes from the rising air, beside the height, what it needs to keep its speed.
    drag -= params.soars * (1 - b.fold) *
            std::min(drag, G * std::max(wind.z, 0.0) / std::max(speed, 5.0));

    b.mode = path < -35 * Deg && (b.fold > 0.5 || path < -50 * Deg) ? BirdMode::Diving
                                                                    : BirdMode::Flying;
    if (b.mode == BirdMode::Diving && assist != Assist::Free) {
        b.aid = std::min(b.aid - params.energyAid * G * air.z * dt,
                         params.energyAid * speed * speed / 2);
    } else {
        if (b.loadFactor > 1.2 && speed > 1) {
            const double relief = std::min(drag, b.aid / (speed * dt));
            drag -= relief;
            b.aid -= relief * speed * dt;
        }
        b.aid = approach(b.aid, 0, 2);
    }

    if (!in.acro && b.fold > 0.2) { // a dive is steered by the tail
        const double turn = -in.roll * params.diveTurnDeg * Deg * smooth(0.2, 0.8, b.fold) * dt;
        const double most = params.diveTipDeg * Deg * smooth(0.2, 0.8, b.fold) * dt;
        const double dive = (-params.diveDeg + FoldedPullDeg * std::max(in.pitch, 0.0)) * Deg;
        const double tip = clampTo((dive - path) * dt / 0.15, -most, most);
        const Vec3 across = cross(heading(f, u), Z);
        for (Vec3 *v : {&d, &f, &u, &air})
            *v = turned(turned(*v, across, tip), Z, turn);
    }
    // Lift only turns the velocity, so it cannot add energy; the height uses the mean speed for the
    // same reason.
    const Vec3 side = unitOr(u - d * dot(u, d), u);
    air = speed > 0.5 ? turned(d, cross(d, side), lift * dt / speed) * speed : air;
    air = air * std::max(0.0, 1 - drag * dt / std::max(speed, 0.5));
    const Vec3 mean = air;
    const double beat = 1 + 0.5 * std::sin(b.flapPhase);
    const double lacking = clampTo(1 - dot(air, f) / params.stallSpeed, 0, 1);
    const double thrust =
        params.flapThrust * b.power * beat * (1 + 1.5 * lacking) *
        std::max(0.0, 1 - std::pow(speed / (params.flapTopSpeed * params.cruiseSpeed), 2));
    // Beating hard holds the bird up below flying speed: it can always take off.
    const double support = std::min(1.0, 1.5 * b.power) * G * 1.15 * smooth(0, 0.35, lacking);
    const Vec3 push = lacking > 0 ? unitOr(heading(f, u) * lacking + f * (1 - lacking), f) : f;
    // It throws itself down: a dive is fast soon.
    const double dives = params.divePush * smooth(0.5, 0.9, b.fold) * smooth(0.5, 0.9, -d.z) *
                         (1 - smooth(0.8, 1, speed / params.foldedMaxSpeed));
    air = air + push * (thrust * dt) + d * (dives * dt) + Z * ((support - G) * dt);
    b.vel = air + wind;
    b.pos = b.pos + (mean + air) * (dt / 2) + wind * dt;
}

bool Flight::beginsBarrel(const FlightInput &in) {
    // Pulling or pushing is for other figures.
    if (!in.acro || std::fabs(in.pitch) >= 0.6 || b.exits || b.fold > 0.5 ||
        b.airspeed < params.barrelSpeed || std::fabs(b.pathForward.z) > std::sin(50 * Deg))
        return false;
    const double bank = bankOf(b.pathForward, b.pathUp);
    const double side = std::fabs(in.roll) > 0.05 ? in.roll : bank;
    if (std::fabs(side) > 0.02)
        b.figureSide = side > 0 ? 1 : -1;
    b.figure = Figure::Barrel;
    b.figurePhase = 0;
    b.figureAxis = b.pathForward;
    b.figureBank = bank;
    b.rollRate = 0;
    b.aid = 0;
    return true;
}

// Round a straight helix that begins and ends at its lowest point: over the top it is on its back.
// Its axis goes on turning to where the player asks, so that it comes out on the course it had.
void Flight::barrel(const FlightInput &in, const Terrain &terrain, const Vec3 &wind,
                    double seaHeight) {
    const double speed = std::max(length(b.vel - wind), params.barrelSpeed);
    double minPath;
    const double bank = wantedBank(in, terrain, seaHeight, minPath);
    const double path = std::asin(clampTo(b.figureAxis.z, -1, 1));
    double wanted = in.pitch * (in.pitch > 0 ? params.climbDeg : params.descendDeg) * Deg;
    wanted = clampTo(std::max(wanted, minPath), -50 * Deg, 50 * Deg);
    const double turn = G * std::tan(clampTo(bank, -1.2, 1.2)) / speed;
    const Vec3 level = turned(heading(b.figureAxis, Z), Z, -turn * dt);
    const double climb = approach(path, wanted, 2 * params.pathTime);
    b.figureAxis = level * std::cos(climb) + Z * std::sin(climb);

    const double was = b.rollRate;
    b.figurePhase = std::min(1.0, b.figurePhase + dt / params.barrelTime);
    const double p = b.figurePhase;
    // A little to the other side to gather itself, then round, and a soft end.
    const double round = clampTo((p - 0.10) / 0.86, 0, 1);
    const double share = round * round * round * (10 + round * (6 * round - 15));
    const double gather = std::sin(Pi * clampTo(p / 0.24, 0, 1));
    const double roll = b.figureSide * (2 * Pi * share - 14 * Deg * gather * gather) +
                        mix(b.figureBank, bank, smooth(0, 1, p));

    const Vec3 right = cross(level, Z), up = cross(right, b.figureAxis);
    const double angle = 2 * Pi * share;
    const Vec3 offset = up * (params.barrelRadius * (1 - std::cos(angle))) +
                        right * (params.barrelRadius * b.figureSide * std::sin(angle));
    Vec3 across = (offset - b.figureOffset) * (1 / dt);
    across = across - b.figureAxis * dot(across, b.figureAxis);
    b.figureOffset = offset;
    const Vec3 air =
        b.figureAxis * std::sqrt(std::max(speed * speed - dot(across, across), 1.0)) + across;
    const Vec3 before = b.vel;
    b.vel = air + wind;
    b.pos = b.pos + b.vel * dt;

    const Vec3 f = unitOr(air, b.figureAxis);
    const Vec3 side = unitOr(cross(f, Z), right);
    const Vec3 wasUp = b.pathUp;
    b.pathForward = f;
    b.pathUp = cross(side, f) * std::cos(roll) + side * std::sin(roll);
    b.rollRate = mix(was, dot(cross(wasUp, b.pathUp), f) / dt, 0.3);
    const Vec3 pull = (b.vel - before) * (1 / dt) + Z * G;
    b.loadFactor = approach(b.loadFactor, clampTo(dot(pull, b.pathUp) / G, 0, 5), 0.05);
    b.lift = approach(b.lift, 1, 0.2);
    b.mode = BirdMode::Flying;
    if (p < 1)
        return;
    b.figure = Figure::None;
    b.figureOffset = {0, 0, 0};
    b.rollRate = 0;
}

// Beyond the ends of the world (boundary.h) the wind would only slow the bird down a little: it
// also turns it round, like a vane.
void Flight::turnedByGale(const Vec3 &wind, double gale) {
    const double excess = std::hypot(wind.x, wind.y) - params.windTurns * (1 + gale);
    if (excess <= 0)
        return;
    const Vec3 h = heading(b.pathForward, b.pathUp), to = unitOr({wind.x, wind.y, 0}, h);
    const double angle = std::atan2(h.x * to.y - h.y * to.x, dot(h, to)); // left positive
    const double turn = clampTo(angle, -1, 1) * std::min(0.25 * excess, 1.2) * dt;
    b.vel = turned(b.vel, Z, turn);
    b.pathForward = turned(b.pathForward, Z, turn);
    b.pathUp = turned(b.pathUp, Z, turn);
}

// Against enough wind, slow and with the brake held: a gull over the edge of a cliff.
bool Flight::hangsHere(const FlightInput &in, const Vec3 &wind) const {
    if (params.hangs < 0.5 || !in.brake || in.acro || in.flap > 0.2 || in.fold > 0.3 || b.exits ||
        b.launchLeft > 0 || b.figure != Figure::None)
        return false;
    const double against = -dot(wind, heading(b.pathForward, b.pathUp));
    const double most = b.hang > 0.05 ? 1.3 : 1;
    return against > params.hangWind / most && b.airspeed < params.hangSpeed * most * most;
}

// The wind carries its weight: it stops over the ground, and the stick turns it, raises it and
// lowers it. A weak wind takes some light beats, which the wings give by themselves.
void Flight::hang(const FlightInput &in, const Vec3 &wind) {
    const Vec3 &f = b.pathForward;
    const double path = std::asin(clampTo(f.z, -1, 1)), bank = bankOf(f, b.pathUp);
    const double turn = approach(b.rollRate, in.roll, 0.3); // kept as a share of the stick
    b.rollRate = turn;
    const Vec3 h = turned(heading(f, b.pathUp), Z, -turn * params.hangTurnDeg * Deg * dt);
    const Vec3 side = cross(h, Z);
    // A puff pushes it a little, back and up, and it comes forward again.
    const Vec3 puff{0.06 * wind.x, 0.06 * wind.y, 0.25 * clampTo(wind.z, -3, 3)};
    const Vec3 wanted = h * 0.5 + side * (1.2 * turn) + puff + Z * (2.8 * in.pitch - 0.25);
    b.vel = b.vel + (wanted - b.vel) * (1 - std::exp(-dt / 1.5));
    b.pos = b.pos + b.vel * dt;
    const double level = approach(path, 0, 0.5);
    const Vec3 forward = h * std::cos(level) + Z * std::sin(level);
    const double lean = approach(bank, 20 * Deg * turn, 0.25);
    b.pathUp = cross(side, forward) * std::cos(lean) + side * std::sin(lean);
    b.pathForward = forward;
    b.lift = approach(b.lift, 1.2, 0.3);
    b.loadFactor = approach(b.loadFactor, 1, 0.2);
    b.mode = BirdMode::Flying;
    b.aid = 0;
}

// Whether a bird that never goes into the water has to open its wings now, or it would.
bool Flight::pullsOut(const Terrain &terrain, double seaHeight) const {
    if ((b.mode != BirdMode::Flying && b.mode != BirdMode::Diving) || b.exits || b.launchLeft > 0 ||
        b.landing || landAt(terrain, b.pos.x, b.pos.y) > RockMin)
        return false;
    const double speed = length(b.vel), sinks = std::max(-b.vel.z, 0.0);
    const double level = std::hypot(b.vel.x, b.vel.y) / std::max(speed, 1.0);
    const double load =
        std::min(0.8 * params.maxLoad, 0.8 * std::pow(speed / params.stallSpeed, 2));
    const double takes =
        speed * speed / (G * std::max(load - 1, 1.0)) * (sinks > 0 ? 1 - level : 0);
    // Once out, it stays low until the player lets go or has climbed well away.
    return (b.skims && sinks > 1) || b.pos.z - seaHeight < takes + sinks * 0.2 + (b.skims ? 25 : 3);
}

void Flight::touchSea(const FlightInput &in, double seaHeight) {
    if (b.exits)
        return;
    // The water holds what has touched it, for a moment.
    if (b.grazeWait > 0.15 && b.pos.z < seaHeight + 1)
        b.vel = b.vel * std::pow(params.grazeKeep, dt / 0.15);
    if (b.pos.z > seaHeight || b.vel.z > 8 * (seaHeight - b.pos.z))
        return;
    const double speed = length(b.vel);
    if (b.fold > 0.5 && b.vel.z < -5 && params.plunges > 0.5) {
        b.mode = BirdMode::Underwater;
        b.splash = true;
        b.fish = false;
        b.waterTime = 0;
        b.aid = 0;
        return;
    }
    if (b.airspeed > params.stallSpeed && -b.vel.z < 0.25 * speed && !in.brake) { // skims
        b.graze = b.grazeWait <= 0;
        if (b.graze)
            b.grazeWait = 0.3;
        b.vel.z = std::min(0.5 + 8 * (seaHeight - b.pos.z), b.vel.z + 400 * dt);
        return;
    }
    b.splash = true;
    b.aid = 0;
    b.waterTime = 0;
    b.mode = BirdMode::Floating;
    b.afloat = b.pos.z - seaHeight;
}

// It begins to beat out of the water, with the way it has.
void Flight::leaveWater() {
    b.mode = BirdMode::Flying;
    b.exits = true;
    b.leaving = b.falling = false;
    b.smoothLeft = 1;
}

// The nearest way that is clear of rock and, if there is one, not with the wind from behind.
void Flight::wayOut(const Terrain &terrain, const Vec3 &wind) {
    const Vec3 h = heading(b.pathForward, b.pathUp);
    b.leaveDir = h;
    double best = 1e9;
    for (double turn : {0, 45, -45, 90, -90, 135, -135, 180}) {
        const Vec3 d = turned(h, Z, turn * Deg);
        const double cost = std::fabs(turn) + (dot(d, wind) > 3 ? 200 : 0) +
                            (openAir(terrain, b.pos, d) ? 0 : 1000);
        if (cost < best) {
            best = cost;
            b.leaveDir = d;
        }
    }
}

// Along the surface with hard beats, each a push, and up as its speed grows.
void Flight::beatOut(const FlightInput &in, const Terrain &terrain, const Vec3 &wind,
                     double seaHeight) {
    const double fast = params.exitSpeed + (b.fish ? params.fishSpeed : 0);
    Vec3 h = turned(heading(b.pathForward, b.pathUp), Z, -0.7 * in.roll * dt);
    if (!openAir(terrain, b.pos, h)) { // rock or a wall ahead
        wayOut(terrain, wind);
        const double angle =
            std::atan2(h.x * b.leaveDir.y - h.y * b.leaveDir.x, dot(h, b.leaveDir));
        h = turned(h, Z, clampTo(angle, -2 * dt, 2 * dt));
    }
    Vec3 air = b.vel - wind;
    const double ahead = dot(air, h), share = clampTo(ahead / fast, 0, 1);
    const double push = fast / params.exitTime * (1.15 + 0.5 * std::sin(b.flapPhase)) * b.stroke;
    const Vec3 across = Vec3{air.x, air.y, 0} - h * ahead;
    // It comes up out of a wave that covers it.
    const double over = b.pos.z - seaHeight;
    const double climb =
        std::max(mix(1, b.fish ? 6 : 3, share) + 0.5 * std::sin(b.flapPhase), 4 * (0.4 - over));
    air = h * (ahead + push * dt) + across * std::exp(-dt / 0.5) +
          Z * approach(air.z, climb, over < 0 ? 0.15 : 0.45);
    const Vec3 nose = h * std::max(ahead, 7.0) + Z * clampTo(air.z, 0, 5);
    turnFrame(b.pathForward, b.pathUp, unitOr(nose, h), 2.5 * dt);
    b.pathUp = turned(b.pathUp, b.pathForward,
                      -3 * dt * (bankOf(b.pathForward, b.pathUp) - 0.35 * in.roll));
    b.lift = 1;
    b.loadFactor = 1;
    b.rollRate = 0;
    b.vel = air + wind;
    b.pos = b.pos + b.vel * dt;
    b.mode = BirdMode::Flying;
    b.exits = ahead < fast;
}

void Flight::swim(const FlightInput &in, double seaHeight) {
    b.waterTime += dt;
    Vec3 h = turned(heading(b.pathForward, b.pathUp), Z, -1.5 * in.roll * dt);
    const double depth = seaHeight - b.pos.z;
    const bool hold = in.fold > 0.5 && b.waterTime < params.swimHoldTime;
    b.leaving = !in.brake; // it flies on by itself, unless the player wants to rest there
    // Holding swims where the stick points; otherwise, once the plunge is spent, it floats up.
    double rise = 0, ahead = params.waterDrag * params.swimSpeed * params.swimSpeed;
    if (hold)
        rise = depth < 1 ? -1 : depth > params.swimMaxDepth ? 3 : 4 * in.pitch;
    else if (b.waterTime > 0.6) {
        // To fly it comes up with way on, half open; to rest, it slows as it nears the surface.
        const bool flies = b.leaving || params.floats < 0.5;
        rise = params.buoyancy * (flies ? 1 : clampTo(depth / 2.5, 0.12, 1));
        ahead *= flies ? 3 : 1;
    }
    const double speed = length(b.vel);
    b.vel = b.vel * (1 / (1 + params.waterDrag * speed * dt)) + (h * ahead + Z * rise) * dt;
    b.pos = b.pos + b.vel * dt;
    b.lift = 0;
    b.loadFactor = 0;
    turnFrame(b.pathForward, b.pathUp, unitOr(b.vel, b.pathForward), 4 * dt);
    b.pathUp = turned(b.pathUp, b.pathForward, -4 * dt * bankOf(b.pathForward, b.pathUp));

    if (b.pos.z < seaHeight)
        return;
    b.surface = true;
    if (b.fish) {
        b.fedLeft = params.fedTime;
        b.fatigue = 0;
    }
    if (!b.leaving && params.floats > 0.5) {
        b.mode = BirdMode::Floating;
        b.afloat = b.pos.z - seaHeight;
    } else
        leaveWater();
}

void Flight::floatOnSea(const FlightInput &in, const Terrain &terrain, const Vec3 &wind,
                        double seaHeight) {
    Vec3 h = turned(heading(b.pathForward, b.pathUp), Z, -1.2 * in.roll * dt);
    // One touch is enough: it turns on the water to the nearest way out, and goes.
    if (in.flap > 0.2 && !b.leaving) {
        b.leaving = true;
        wayOut(terrain, wind);
    }
    if (b.leaving) {
        const Vec3 &to = b.leaveDir;
        const double angle = std::atan2(h.x * to.y - h.y * to.x, dot(h, to));
        h = turned(h, Z, clampTo(angle, -2.5 * dt, 2.5 * dt));
    }
    turnFrame(b.pathForward, b.pathUp, h, 4 * dt);
    b.pathUp = turned(b.pathUp, b.pathForward, -4 * dt * bankOf(b.pathForward, b.pathUp));
    const Vec3 drift{wind.x * params.floatDrift, wind.y * params.floatDrift, 0};
    // It falls into the water as deep as its speed takes it, and comes up.
    const double held = 4 * smooth(0, 0.6, -b.afloat) * std::fabs(b.vel.z);
    const double bob = std::min((b.vel.z + (-30 * b.afloat - 7 * b.vel.z) * dt) / (1 + held * dt),
                                b.vel.z + 8); // never all at once
    b.vel = b.vel + (drift - b.vel) * (1 - std::exp(-dt / 0.5));
    b.vel.z = std::fabs(bob) + std::fabs(b.afloat) < 1e-3 ? 0 : bob; // it comes to rest
    b.afloat = b.vel.z == 0 ? 0 : b.afloat + b.vel.z * dt;
    b.pos = b.pos + b.vel * dt;
    b.pos.z = seaHeight + b.afloat;
    b.lift = 0;
    b.loadFactor = 1;
    b.rollRate = 0;
    // The one that dips rests a moment, though the player goes on asking it to beat.
    b.waterTime += dt;
    const bool up = b.afloat > -0.15 && b.vel.z > -0.5 &&
                    (params.floats < 0.5 || params.plunges > 0.5 || b.waterTime > 1.8);
    if (up && (params.floats < 0.5 || (b.leaving && dot(h, b.leaveDir) > std::cos(3 * Deg))))
        leaveWater();
}

void Flight::touchRock(const Terrain &terrain, const Vec3 &before, double seaHeight) {
    const double rock = landAt(terrain, b.pos.x, b.pos.y);
    if (b.pos.z >= rock + BodyRadius)
        return;
    if (rock < RockMin) { // sea bed, or a beach the sea covers
        if (b.mode == BirdMode::Underwater && rock < seaHeight - 1) {
            b.pos.z = rock + BodyRadius;
            b.vel.z = std::max(b.vel.z, 0.0);
        }
        return;
    }
    const double e = 0.5;
    const Vec3 normal = unitOr(
        {landAt(terrain, b.pos.x - e, b.pos.y) - landAt(terrain, b.pos.x + e, b.pos.y),
         landAt(terrain, b.pos.x, b.pos.y - e) - landAt(terrain, b.pos.x, b.pos.y + e), 2 * e},
        Z);
    const double into = -dot(b.vel, normal), speed = length(b.vel);
    // On a wall go back to where it was; on a slope stay on the surface.
    const bool cameFromAir = before.z >= landAt(terrain, before.x, before.y) + BodyRadius;
    if (rock + BodyRadius - b.pos.z > 1.0 && cameFromAir)
        b.pos = before;
    else
        b.pos.z = rock + BodyRadius;
    if (b.mode == BirdMode::Floating) {
        b.vel = {0, 0, 0};
        b.afloat = 0; // aground
        return;
    }
    if (into <= 0)
        return;

    b.vel = b.vel + normal * into;
    if (into > params.crashSpeed && into > 0.57 * speed) { // more than 35 degrees into it
        b.crash = true;
        b.vel = b.vel * 0.3 + normal * 2;
    } else if (b.grazeWait <= 0 && speed > 2) {
        b.graze = true;
        b.grazeWait = 0.3;
        b.vel = b.vel * params.grazeKeep + normal * std::min(1.0, 0.1 * speed);
    } else {
        b.vel = b.vel * (1 - 2 * (1 - b.power) * dt); // slides to rest unless it beats
    }
}

void Flight::seekPerch(const FlightInput &in, const Terrain &terrain, double seaHeight) {
    if (b.landing)
        return;
    b.flare = 0;
    const bool asked =
        in.brake && !in.acro && in.flap <= 0.2 && in.fold < 0.5 && !b.exits && b.launchLeft <= 0;
    if (!asked) {
        b.brakeTime = 0;
        b.perchReady = false;
        return;
    }
    // Looked for 20 times a second.
    const bool look = std::lround(b.brakeTime / dt) % 6 == 0;
    b.brakeTime += dt;
    if (!look && !(b.perchReady && b.brakeTime >= params.perchHold))
        return;
    b.perchReady = planLanding(terrain, seaHeight);
    if (!b.perchReady || b.brakeTime < params.perchHold)
        return;
    b.landing = true;
    b.landElapsed = 0;
    b.noseFrom = std::asin(clampTo(dot(b.forward, Z), -1, 1));
    b.aid = 0;
    b.rollRate = 0;
    b.avoidSide = 0;
}

// Looks ahead for a place to stand and a curve to it that keeps clear of the rock.
bool Flight::planLanding(const Terrain &terrain, double seaHeight) {
    const double speed = length(b.vel), flat = std::hypot(b.vel.x, b.vel.y);
    const double feet = b.pos.z - footHeight, under = groundAt(terrain, b.pos.x, b.pos.y);
    if (speed >= params.perchSpeed + length(b.carried)) // before a storm it comes in faster
        return false;
    const Vec3 course = unitOr({b.vel.x, b.vel.y, 0}, heading(b.pathForward, b.pathUp));
    // Stopping at a steady 4.5 m/s2 is best; never more than 12.
    const double nearest = speed * speed / 24, farthest = std::max(1.25 * speed, 2.5);
    const double best = clampTo(speed * speed / 9, nearest, farthest);
    const double rise = std::min(5.0, flat * flat / (2 * G) + 0.5);
    b.landFrom = b.pos;
    b.landVel = b.vel;
    const auto reaches = [&](const Vec3 &place, const Vec3 &dir, double d) {
        b.landTo = place + Z * footHeight;
        b.landHeading = dir;
        b.landTime = clampTo(2 * d / std::max(speed, 2.0), 0.6, 2.5);
        for (double hump : {0.0, 0.6, 1.2, 2.0, 3.0, 4.5}) {
            b.landHump = hump;
            if (landingClear(b, terrain, seaHeight))
                return true;
        }
        return false;
    };
    if (const Vec3 *perch = terrain.perch()) {
        const Vec3 way{perch->x - b.pos.x, perch->y - b.pos.y, 0};
        const double d = length(way);
        if (d >= nearest && d <= farthest && dot(way, course) > 0.6 * d &&
            feet - perch->z <= params.perchHeight && perch->z - feet <= rise &&
            reaches(*perch, way * (1 / std::max(d, 1e-6)), d))
            return true;
    }
    if (under >= RockMin && feet - under > params.perchHeight)
        return false;
    int tries = 0;
    for (int k = 0; k < 80; ++k) {
        const double d = best + (k % 2 ? 0.5 : -0.5) * ((k + 1) / 2);
        if (d < nearest || d > farthest)
            continue;
        for (double angle : {0.0, 0.15, -0.15, 0.35, -0.35}) {
            const Vec3 dir = turned(course, Z, angle);
            const double x = b.pos.x + dir.x * d, y = b.pos.y + dir.y * d;
            double h;
            if (!standable(terrain, x, y, params.perchSlopeDeg, h) ||
                feet - h > params.perchHeight || h - feet > rise ||
                h + footHeight < seaHeight + 0.5)
                continue;
            if (reaches({x, y, h}, dir, d))
                return true;
            if (++tries >= 24)
                return false;
        }
    }
    return false;
}

void Flight::flareDown(const FlightInput &in, const Terrain &terrain) {
    double s = std::min(1.0, (b.landElapsed + dt) / b.landTime);
    // Flapping goes away at once; letting go of the brake only before the last part.
    if (in.flap > 0.2 || in.acro || (!in.brake && s < 0.7)) {
        b.landing = b.perchReady = false;
        b.flare = 0;
        b.brakeTime = 0;
        b.lift = 1;
        b.smoothLeft = 1;
        if (in.flap > 0.2)
            b.stroke = b.power = std::max(b.power, 0.7);
        b.pos = b.pos + b.vel * dt;
        return;
    }
    b.landElapsed += dt;
    Vec3 q = onLanding(b, s);
    q.z = std::max(q.z, groundAt(terrain, q.x, q.y) + footHeight);
    b.vel = (q - b.pos) * (1 / dt);
    b.pos = q;
    b.flare = s;
    b.lift = 0;
    b.loadFactor = 1;
    b.mode = BirdMode::Flying;
    levelTowards(b.pathForward, b.pathUp, b.landHeading, 4 * dt);
    b.nose = mix(b.noseFrom, 0, s) + 50 * Deg * std::sin(Pi * s);
    if (s < 1)
        return;
    b.pos = b.landTo;
    b.vel = {0, 0, 0};
    b.mode = BirdMode::Perched;
    b.landing = b.perchReady = false;
    b.brakeTime = 0;
    b.nose = 0;
    b.perchTurn = 0;
    b.facing = b.landHeading;
    b.keepsFacing = false;
    b.leaving = false;
}

void Flight::perched(const FlightInput &in, const Terrain &terrain, const Vec3 &wind) {
    b.vel = {0, 0, 0};
    b.lift = 0;
    b.loadFactor = 1;
    b.flare = 1;
    const bool flap = in.flap > 0.2, fall = !flap && (in.fold > 0.5 || in.pitch < -0.5);
    if (b.leaving && b.falling != fall && b.crouch == 0)
        b.leaving = false;
    const Vec3 now = heading(b.pathForward, b.pathUp);
    if (!b.leaving && (flap || fall)) {
        // The nearest way out from where it faces.
        for (double turn : {0, 45, -45, 90, -90, 135, -135, 180}) {
            const Vec3 d = turned(now, Z, turn * Deg);
            for (double rise : {2.5, 3.5}) {
                if (!b.leaving &&
                    (fall ? dropsOff(terrain, b.pos, d, rise) : openAir(terrain, b.pos, d))) {
                    b.leaving = true;
                    b.leaveDir = d;
                    b.leaveRise = rise;
                }
            }
        }
        if (!b.leaving && flap) { // walled in: up and out where it faces
            b.leaving = true;
            b.leaveDir = now;
        }
        b.falling = fall;
    }
    if (!flap && !fall && b.crouch == 0)
        b.leaving = false;

    if (!b.leaving) {
        b.perchTurn = std::remainder(b.perchTurn + 0.8 * in.roll * dt, 2 * Pi);
        const Vec3 into = !b.keepsFacing && length(Vec3{wind.x, wind.y, 0}) > 1
                              ? unitOr({-wind.x, -wind.y, 0}, b.facing)
                              : b.facing;
        levelTowards(b.pathForward, b.pathUp, turned(into, Z, -b.perchTurn), 1.0 * dt);
        return;
    }
    levelTowards(b.pathForward, b.pathUp, b.leaveDir, 2.5 * dt);
    if (dot(heading(b.pathForward, b.pathUp), b.leaveDir) < std::cos(3 * Deg))
        return;
    b.crouch += dt / CrouchTime;
    if (b.crouch < 1)
        return;
    b.mode = BirdMode::Flying;
    b.leaving = false;
    b.crouch = 0;
    b.flare = 0;
    b.smoothLeft = 1.5;
    b.lift = 1;
    b.launchLeft = b.falling ? HopTime : 0.9;
    b.vel = b.falling ? b.leaveDir * HopSpeed + Z * b.leaveRise : b.leaveDir + Z * 2.5;
    b.pos = b.pos + b.vel * dt;
    if (!b.falling)
        b.stroke = b.power = std::max(b.power, 0.7);
}

// The first moments off the ground or the water: a fall off a rim, or a push to flying speed.
void Flight::launch(const Vec3 &wind) {
    b.launchLeft -= dt;
    if (b.falling)
        b.vel.z -= G * dt;
    else {
        const Vec3 &d = b.leaveDir;
        const double tail = dot(wind, d);
        const Vec3 across = Vec3{wind.x, wind.y, 0} - d * tail;
        const Vec3 wanted =
            d * std::max(params.exitSpeed + tail, 4.0) + across + Z * (3.5 + std::max(wind.z, 0.0));
        b.vel = b.vel + (wanted - b.vel) * (1 - std::exp(-dt / 0.35));
    }
    b.pos = b.pos + b.vel * dt;
    levelTowards(b.pathForward, b.pathUp, unitOr({b.vel.x, b.vel.y, 0}, b.leaveDir), 2 * dt);
    b.loadFactor = 1;
    b.mode = BirdMode::Flying;
}

} // namespace arela
