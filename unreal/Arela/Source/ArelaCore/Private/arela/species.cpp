#include "arela/species.h"

#include <algorithm>
#include <cctype>

namespace arela {
namespace {

// The tables of a plumage: those of the wing as it closes, and those of the beat.
void close(Plumage &p, const double (&sweep)[4][5], const double (&turned)[4][3],
           const double (&lift)[4][3]) {
    std::copy(&sweep[0][0], &sweep[0][0] + 20, &p.sweep[0][0]);
    std::copy(&turned[0][0], &turned[0][0] + 12, &p.turned[0][0]);
    std::copy(&lift[0][0], &lift[0][0] + 12, &p.lift[0][0]);
}
void tint(Species &s, const double (&pale)[6][2]) {
    std::copy(&pale[0][0], &pale[0][0] + 12, &s.pale[0][0]);
}
void beat(Plumage &p, const double (&mean)[3], const double (&swing)[3], const double (&late)[3],
          const double (&back)[3]) {
    std::copy(mean, mean + 3, p.mean);
    std::copy(swing, swing + 3, p.swing);
    std::copy(late, late + 3, p.late);
    std::copy(back, back + 3, p.back);
}

Species nor() {
    Species s;
    s.name = "Nor";
    s.folder = "gannet";
    s.model = "Gannet";
    s.mass = 3.0;
    s.span = 1.80;
    s.wing = 0.264;
    s.rolls = 1;
    return s;
}

// The peregrine: quick shallow beats in bursts, and the stoop.
Species rai() {
    Species s;
    s.name = "Rai";
    s.folder = "falcon";
    s.model = "Falcon";
    s.mass = 0.85;
    s.span = 1.00;
    s.wing = 0.13;
    // From below, cream and barred, with the dark hood.
    tint(s, {{0.2, 0.3}, {0.32, 0.42}, {0.45, 0.12}, {0.08, 0.08}, {0.28, 0.25}, {0.22, 0.08}});

    FlightParams &f = s.flight;
    f.cruiseSpeed = 34;
    f.cruiseBand = 1.7; // a burst, and a short glide
    f.cruiseEase = 0.1;
    f.beatsFor = 1.5;
    f.restsFor = 0.8;
    f.cruiseStroke = 0.8;
    f.flapHertz = 5.6;
    f.flapThrust = 14;
    f.flapTopSpeed = 1.55;
    f.trimSpeed = 15.5;
    f.glideSpeed = 24;
    f.glideRatio = 11;
    f.stallSpeed = 12;
    f.openLimitSpeed = 88;
    f.divePush = 15;
    f.diveTipDeg = 170;
    f.diveTurnDeg = 110;
    f.diveDeg = 87;
    f.foldedMaxSpeed = 97;
    f.foldTime = 0.09;
    f.energyAid = 0.45;
    f.maxLoad = 13;
    f.acroLoad = 12;
    f.rollRateDeg = 270;
    f.acroRollRateDeg = 460;
    f.bankNaturalDeg = 78;
    f.bankFreeDeg = 84;
    f.bankTime = 0.10;
    f.pathTime = 0.19;
    f.aimTime = 0.48;
    f.barrelTime = 1.15;
    f.barrelRadius = 0.6;
    f.exitSpeed = 20;
    f.perchSpeed = 20;
    f.plunges = f.floats = 0;

    Plumage &p = s.plumage;
    // The last shape is DIVE of tools/blender/falcon/rig.py: a drop.
    close(p, {{0, 0, 0, 0, 0}, {28, -14, 28, 8, 18}, {69, -34, 76, 19, 44}, {84, -41, 93, 23, 54}},
          {{0, 0, 0}, {5, -3, 0}, {11, -8, -1}, {14, -10, -1}},
          {{0, 0, 0}, {4, 1, -4}, {-13, -9, -9}, {-20, -12, -12}});
    p.snap = 1.7;
    p.cruise = 34;
    p.bent = 0.34;
    p.looseness = 0.7;
    p.works = 0.1;
    p.furl = 12;
    // Stiff and shallow: the hand does most of it, and hardly folds on the way up.
    beat(p, {4, 1, -2}, {17, 21, 27}, {0, 0.15, 0.4}, {10, -9, 16});
    p.slip = 26;
    p.stand = 58;
    p.leg[0] = p.leg[1] = 100; // with toes of 180, _stand of its rig.py
    p.toes = 180;
    p.neck = 66;
    p.tail = 4;
    p.head = 0.6;

    Voice &v = s.voice;
    v.air = 0.9;
    v.bright = 1.25;
    v.body = 0.6;
    v.shake = 0.7;
    v.whistle = 1.5;
    v.note = 0.85;
    v.roar = 1.8;
    v.wing = 0.6;
    v.wingHz = 1.7;
    // Kak-kak-kak: short, harsh and even.
    v.call = 0.5;
    v.hz = 880;
    v.peak = 1.16;
    v.end = 0.86;
    v.length = 0.085;
    v.gap = 0.095;
    v.hurry = 1.01;
    v.least = 5;
    v.most = 11;
    v.throat = 2700;
    v.narrow = 1100;
    v.rough = 0.55;
    v.roughHz = 125;
    v.breath = 0.35;
    v.every = 55;
    v.resting = 30;

    s.framing.near = 0.62;
    s.framing.turn = 0.8;
    s.framing.pace = 1.35;
    s.framing.sinks = -0.6; // thin and grey: always seen from above
    s.framing.fovDive = 8;
    return s;
}

// The yellow-legged gull: slow, light, carried by the wind.
Species bris() {
    Species s;
    s.name = "Bris";
    s.folder = "gull";
    s.model = "Gull";
    s.draws = 2.2;
    s.mass = 1.1;
    s.span = 1.35;
    s.wing = 0.24;
    // White, but for the bill and the black tips.
    tint(s, {{0.7, 0.75}, {0.75, 0.75}, {0.75, 0.75}, {0.7, 0.4}, {0.7, 0.6}, {0.5, 0.05}});

    FlightParams &f = s.flight;
    f.cruiseSpeed = 19;
    f.cruiseBand = 1.8; // she glides nearly always
    f.cruiseEase = 0.6;
    f.beatsFor = 1.9;
    f.restsFor = 2.6;
    f.cruiseStroke = 0.5;
    f.cruiseClimb = 2.5;
    f.flapHertz = 2.5;
    f.flapThrust = 9;
    f.flapTopSpeed = 1.6;
    f.trimSpeed = 8.6;
    f.glideSpeed = 13;
    f.glideRatio = 18;
    f.stallSpeed = 6.5;
    f.openLimitSpeed = 40;
    f.divePush = 2;
    f.diveTipDeg = 80;
    f.diveDeg = 72;
    f.foldedMaxSpeed = 42;
    f.foldTime = 0.2;
    f.maxLoad = 5;
    f.acroLoad = 6;
    f.rollRateDeg = 200;
    f.acroRollRateDeg = 240;
    f.bankNaturalDeg = 74;
    f.bankTime = 0.16;
    f.pathTime = 0.3;
    f.aimTime = 0.6;
    f.barrelTime = 1.9;
    f.barrelSpeed = 9;
    f.brakeDrag = 5;
    f.exitSpeed = 13;
    f.swimSpeed = 1.2;
    f.perchSpeed = 15;
    f.perchHeight = 8;
    f.perchSlopeDeg = 42;
    f.plunges = 0;
    f.soars = f.hangs = 1;
    f.floatDrift = 0.06;
    f.tossMostDeg = 38;
    f.tossDeg = 11; // light, with long wings

    Plumage &p = s.plumage;
    // The last shape is DIVE of tools/blender/gull/rig.py.
    close(p, {{0, 0, 0, 0, 0}, {23, -15, 17, 6, 29}, {58, -36, 62, 12, 54}, {72, -44, 84, 18, 70}},
          {{0, 0, 0}, {0, 0, 0}, {0, 3, 7}, {0, 5, 11}},
          {{0, 0, 0}, {9, 3, -9}, {20, 9, 3}, {-7, -13, -11}});
    p.snap = 1.15;
    p.cruise = 19;
    p.bent = 0.22;  // the arms of an M, always a little
    p.stoop = 0.64; // and more of it in a stoop, never closed
    p.works = 0.1;
    p.holds = 0.7;
    p.furl = 9;
    p.tuck[0] = 30;
    p.tuck[1] = 185;
    // Slow, deep and supple: the hand comes well after the arm.
    beat(p, {9, 5, -1}, {27, 31, 37}, {0, 0.3, 0.75}, {17, -17, 30});
    p.slip = 38;
    p.stand = 12;
    p.hip = 3.2;
    p.sway = 0.4;
    p.leg[0] = 103; // a leg a little before the other
    p.leg[1] = 94;
    p.toes = 194;
    p.out[0] = 10;
    p.out[1] = 7;
    p.neck = 74;
    p.tail = 2;
    p.head = 1.3;

    Voice &v = s.voice;
    v.air = 1.05;
    v.bright = 0.85;
    v.body = 1.2;
    v.whistle = 0.4;
    v.roar = 0.5;
    v.wing = 0.9;
    v.wingHz = 0.75;
    // The laugh: kyow, kyow, kyow, a little faster each time.
    v.call = 0.55;
    v.hz = 620;
    v.peak = 1.5;
    v.end = 0.82;
    v.length = 0.25;
    v.gap = 0.10;
    v.hurry = 0.94;
    v.least = 3;
    v.most = 9;
    v.throat = 1650;
    v.narrow = 800;
    v.rough = 0.18;
    v.roughHz = 62;
    v.breath = 0.10;
    v.every = 32;
    v.resting = 18;

    s.framing.near = 0.79;
    s.framing.turn = 1.3;
    s.framing.pace = 0.65;
    s.framing.fovDive = -6;
    return s;
}

Species whole(Species s) {
    s.plumage.mass = s.mass;
    s.plumage.wing = s.wing;
    return s;
}

} // namespace

const Species &species(Kind kind) {
    static const std::array<Species, Kinds> all = {whole(nor()), whole(rai()), whole(bris())};
    return all[static_cast<int>(kind)];
}

Kind kindOf(const std::string &name) {
    const auto same = [&](const std::string &other) {
        if (name.size() != other.size())
            return false;
        for (std::size_t i = 0; i < name.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(name[i])) !=
                std::tolower(static_cast<unsigned char>(other[i])))
                return false;
        return true;
    };
    for (int i = 0; i < Kinds; ++i)
        if (same(species(Kind(i)).name) || same(species(Kind(i)).folder))
            return Kind(i);
    return Kind::Nor;
}

} // namespace arela
