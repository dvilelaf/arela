#pragma once
// A bird: a point mass with lift and drag from the relative wind, and attitude set by rules.
// It is faster than the real one and goes where it points: the wind lifts it, but only a storm
// pushes it aside. It beats by itself to keep its cruise. Apart from beats and the push into a
// dive, in still air, total energy never increases.
#include <string>
#include <vector>

#include "arela/sea.h"
#include "arela/terrain.h"
#include "arela/vec.h"
#include "arela/wind.h"

namespace arela {

struct FlightInput {
    double roll = 0, pitch = 0; // -1..1; roll +1 = right, pitch +1 = pull up
    double flap = 0, fold = 0;  // 0..1
    bool acro = false, brake = false;
};

enum class Assist { Serene, Natural, Free };
enum class BirdMode { Flying, Diving, Underwater, Floating, Perched };
// Acrobatics, each with a beginning, a middle and an end. Barrel: a roll along a helix. Loop: all
// the way round. HalfLoop: up and over, rolling upright at the top, to fly back the way it came.
// WingOver: a steep pull-up, a turn on one wing and a stoop back. Snap: a burst of speed with a
// quick roll that hangs for an instant on its back.
enum class Figure { None, Barrel, Loop, HalfLoop, WingOver, Snap };

// Every tunable: X(name, default). Speeds in m/s, times in s, loads in g, angles in degrees.
#define ARELA_FLIGHT_PARAMS(X)                                                                     \
    X(cruiseSpeed, 30.0)  /* kept by itself in level flight: 24 calm, 36 fast */                   \
    X(cruiseStroke, 0.55) /* strength of those beats; 0 = none */                                  \
    X(cruiseClimb, 3.0)   /* m/s: climbing faster than this it does not beat by itself */          \
    X(windShare, 0.35)    /* of a light wind, how much pushes the bird */                          \
    X(windMost, 0.06)     /* share of the airspeed that no wind can take or push aside */          \
    X(windTurns, 18.0)    /* m/s: a wind stronger than any weather turns the bird round */         \
    X(galeShare, 0.45)    /* share of the airspeed that a storm of 25 m/s takes or gives */        \
    X(galeAside, 0.5)     /* of that, how much when it blows across */                             \
    X(tossDeg, 6.0)       /* degrees of bank for each m/s of a gust of a storm from the side */    \
    X(tossMostDeg, 30.0)  /* and never more */                                                     \
    X(trimSpeed, 14.5)    /* under it the nose drops */                                            \
    X(divePush, 6.0)      /* m/s2 along a folded dive, until it is fast */                         \
    X(diveTipDeg, 110.0)  /* degrees/s that it tips over into a dive */                            \
    X(diveTurnDeg, 80.0)  /* degrees/s of heading at full stick in a dive */                       \
    X(glideSpeed, 22.0)   /* best glide */                                                         \
    X(glideRatio, 15.0)                                                                            \
    X(stallSpeed, 12.0)     /* straight flight */                                                  \
    X(openLimitSpeed, 62.0) /* open wings: drag equals weight about here */                        \
    X(foldedMaxSpeed, 64.0) /* folded wings: terminal speed */                                     \
    X(foldedLift, 0.12)     /* share of the lift left with folded wings */                         \
    X(energyAid, 0.15)      /* share of a dive's energy that can offset drag in the pull-out */    \
    X(acroDrag, 0.5)        /* drag factor in acrobatics */                                        \
    X(rollRateDeg, 170.0)                                                                          \
    X(acroRollRateDeg, 300.0)                                                                      \
    X(bankSereneDeg, 58.0)                                                                         \
    X(bankNaturalDeg, 72.0)                                                                        \
    X(bankFreeDeg, 80.0)                                                                           \
    X(bankTime, 0.16)       /* time constant towards the wanted bank */                            \
    X(pathTime, 0.24)       /* time constant towards the wanted path angle */                      \
    X(freeLevelFactor, 2.5) /* Free levels off this much slower */                                 \
    X(liftTime, 0.05)       /* lag of lift behind the stick */                                     \
    X(aimTime, 0.55)        /* mouse: time constant towards the aimed heading */                   \
    X(climbDeg, 55.0)       /* path angle at full pull */                                          \
    X(descendDeg, 50.0)     /* path angle at full push, open wings */                              \
    X(diveDeg, 84.0)        /* path angle with folded wings */                                     \
    X(maxLoad, 7.0)                                                                                \
    X(acroLoad, 8.0)                                                                               \
    X(softStallDegPerMs, 7.0) /* how fast the nose drops below trim speed */                       \
    X(foldTime, 0.12)                                                                              \
    X(flapThrust, 12.0)   /* m/s2 at full flap and low speed */                                    \
    X(flapTopSpeed, 1.47) /* times the cruise: flapping gives no thrust above this */              \
    X(flapClimbDeg, 6.0)  /* path angle added by full flap */                                      \
    X(flapHertz, 3.2)                                                                              \
    X(tireTime, 60.0) /* strong flapping until tired */                                            \
    X(restTime, 25.0)                                                                              \
    X(brakeDrag, 7.0)     /* m/s2, less when slow */                                               \
    X(avoidSeconds, 2.0)  /* how far ahead rock is seen */                                         \
    X(avoidBankDeg, 55.0) /* strongest steer-away */                                               \
    X(clearance, 2.5)     /* m kept over rock by the assist */                                     \
    X(crashSpeed, 6.0)    /* speed into the rock that counts as frontal */                         \
    X(grazeKeep, 0.85)    /* speed kept after a graze */                                           \
    X(barrelTime, 1.6)    /* s, a whole barrel roll */                                             \
    X(barrelRadius, 0.9)  /* m, of its helix */                                                    \
    X(barrelSpeed, 12.0)  /* slower than this it does not begin one */                             \
    X(waterDrag, 0.36)    /* 1/m */                                                                \
    X(buoyancy, 9.0)      /* m/s2, net */                                                          \
    X(swimSpeed, 2.5)                                                                              \
    X(swimHoldTime, 0.7) /* longest time down holding the wings folded */                          \
    X(swimMaxDepth, 8.0)                                                                           \
    X(exitSpeed, 22.0)  /* airspeed at which it has left the water, and flies */                   \
    X(exitTime, 2.4)    /* s of beating hard until then */                                         \
    X(perchSpeed, 17.0) /* ground speed under which a braking bird can land */                     \
    X(perchHeight, 6.0) /* highest the feet may be over the touch point */                         \
    X(perchSlopeDeg, 35.0)                                                                         \
    X(perchHold, 0.3) /* brake held this long before a landing begins */                           \
    X(fishSpeed, 6.0) /* extra airspeed leaving the water with a fish */                           \
    X(fedTime, 60.0)  /* strong flapping without fatigue after a fish */                           \
    /* What not every bird does. As written here, Nor. */                                          \
    X(cruiseBand, 1.6)   /* m/s over and under its cruise where it stops beating and begins */     \
    X(cruiseEase, 0.4)   /* share of the drag spared in those glides: longer rests */              \
    X(beatsFor, 3.2)     /* s of a series of beats while the player asks for them, about */        \
    X(restsFor, 1.5)     /* s of the glide after it, that loses no speed */                        \
    X(soars, 0.0)        /* 1: where the air rises it lets itself be carried, without beating */   \
    X(plunges, 1.0)      /* 1: folded it swims under the water; 0: it only dips */                 \
    X(floats, 1.0)       /* 1: it rests on the water; 0: it leaves it at once, always */           \
    X(hangs, 0.0)        /* 1: braking against the wind it hangs still in it */                    \
    X(hangWind, 4.0)     /* m/s against it that this takes */                                      \
    X(hangSpeed, 16.0)   /* airspeed under which it begins */                                      \
    X(hangTurnDeg, 50.0) /* degrees/s that it turns meanwhile */                                   \
    X(floatDrift, 0.03)  /* share of the wind that pushes it on the water */

struct FlightParams {
#define X(name, value) double name = value;
    ARELA_FLIGHT_PARAMS(X)
#undef X
    bool set(const std::string &name, double v); // false if the name is unknown or v is not finite
    static const std::vector<std::string> &names();
    // On the way from one bird to another: k 0 is a, 1 is b.
    static FlightParams between(const FlightParams &a, const FlightParams &b, double k);
};

// Everything that changes in flight: copying it and calling restore() rewinds exactly.
struct BirdState {
    Vec3 pos{0, 0, 0}, vel{0, 0, 0};
    Vec3 forward{0, 1, 0}, up{0, 0, 1}, right{1, 0, 0}; // body, including angle of attack
    double bank = 0;                                    // radians, right positive, +-pi inverted
    double airspeed = 0, loadFactor = 1;
    double fold = 0;      // 0 open, 1 folded
    double flapPhase = 0; // radians, 0..2 pi; downstroke in the first half
    double stroke = 0;    // 0..1 strength of the beat
    double power = 0;     // 0..1 what it pushes: it goes on in the short rests between beats
    double fatigue = 0;   // 0..1
    BirdMode mode = BirdMode::Flying;
    bool splash = false, surface = false, graze = false, crash = false; // events of this step
    bool perchReady = false; // braking with a place to land: the flare begins or is under way
    double flare = 0;        // 0..1 progress of a landing; 1 while perched
    bool fish = false;       // caught in this dive; cleared by the next plunge
    double fedLeft = 0;      // s of flapping without fatigue
    Figure figure = Figure::None;
    double figurePhase = 0;     // 0..1: under 0.15 it gathers itself, over 0.85 it recovers
    int figureSide = 1;         // 1 to the right, -1 to the left
    Vec3 figureAxis{0, 1, 0};   // the course of the figure, without its helix
    Vec3 figureOffset{0, 0, 0}; // m from that course to the bird
    double figureBank = 0;      // when it began
    bool fighting = false;      // beating against a storm, in fits
    double fightTime = 0;       // s left of this fit, or of the rest after it
    int fights = 0;
    double tossed = 0;     // radians of the bank that the gusts of a storm put, not the player
    bool cruising = false; // beating lightly by itself to keep its speed; stroke says how much
    bool resting = false;  // a glide between two series of beats that the player asks for

    // Internal.
    Vec3 pathForward{0, 1, 0}, pathUp{0, 0, 1};
    double seriesTime = 0; // s of this series of beats, or of this rest
    int series = 0;        // how many: no two are as long
    double lift = 1;       // lift coefficient, 1 at the best glide
    double rollRate = 0;
    double aid = 0;     // J/kg left to offset drag
    bool exits = false; // beating out of the water, until it has the speed to fly
    bool skims = false; // out of a stoop by itself, along the water
    double afloat = 0;  // m over the surface while floating: it bobs
    double waterTime = 0;
    double grazeWait = 0;
    double maxBank = 1.1; // bank at full stick with the current assist
    int avoidSide = 0;
    // Landing: a curve from landFrom (velocity landVel) to landTo, raised by landHump.
    bool landing = false;
    double brakeTime = 0;
    Vec3 landFrom{0, 0, 0}, landVel{0, 0, 0}, landTo{0, 0, 0}, landHeading{0, 1, 0};
    double landHump = 0, landTime = 1, landElapsed = 0;
    double nose = 0, noseFrom = 0; // nose over the path while landing or perched
    // Perched, and leaving from there or from the water.
    Vec3 facing{0, 1, 0}, leaveDir{0, 1, 0}; // heading with no wind, and of the take-off
    double perchTurn = 0;                    // heading asked by the player, from into the wind
    bool keepsFacing = false;                // it looks where it was placed, not into the wind
    bool leaving = false, falling = false;
    double crouch = 0;     // 0..1 of the crouch before leaving; once begun, it leaves
    double leaveRise = 0;  // vertical speed of the hop off a rim
    double launchLeft = 0; // s of take-off
    double hang = 0;       // 0..1: held up by the wind, still over the ground
    Vec3 meanAir{0, 0, 0}; // the wind without its gusts
    Vec3 carried{0, 0, 0}; // m/s that a storm takes it along, without changing its airspeed
    double smoothLeft = 0; // s during which the body turns slowly towards its attitude
};

// Mouse flight: the roll and pitch that take the bird smoothly to a world direction.
// The caller adds flap, fold, brake, acrobatics and the A/D roll.
FlightInput steerToward(const BirdState &state, const Vec3 &aimDir, const FlightParams &params);

class Flight {
  public:
    static constexpr double dt = 1.0 / 120.0;
    static constexpr double footHeight = 0.3; // perched, the feet are this far under pos

    FlightParams params;
    Assist assist = Assist::Natural;

    void reset(const Vec3 &pos, const Vec3 &vel);
    // Standing, with the feet at a place and looking along a heading.
    void perch(const Vec3 &feet, const Vec3 &heading);
    void restore(const BirdState &s) { b = s; }
    const BirdState &state() const { return b; }
    // A fish was caught in this dive (see fish.h): a stronger exit and a while without fatigue.
    void feed() { b.fish = true; }
    // Advances exactly dt; the caller accumulates frame time. t is the time given to wind and sea.
    void step(const FlightInput &in, const Terrain &terrain, const Wind &wind, const Sea &sea,
              double t);

  private:
    BirdState b;
    void wings(const FlightInput &in, double rising, double gale);
    Vec3 felt(const Vec3 &wind) const;
    void carry(const Vec3 &wind, double gale);
    void fly(const FlightInput &in, const Terrain &terrain, const Vec3 &wind, double seaHeight);
    bool beginsBarrel(const FlightInput &in);
    void barrel(const FlightInput &in, const Terrain &terrain, const Vec3 &wind, double seaHeight);
    void turnedByGale(const Vec3 &wind, double gale);
    bool hangsHere(const FlightInput &in, const Vec3 &wind) const;
    void hang(const FlightInput &in, const Vec3 &wind);
    bool pullsOut(const Terrain &terrain, double seaHeight) const;
    void leaveWater();
    void beatOut(const FlightInput &in, const Terrain &terrain, const Vec3 &wind, double seaHeight);
    void wayOut(const Terrain &terrain, const Vec3 &wind);
    void swim(const FlightInput &in, double seaHeight);
    void floatOnSea(const FlightInput &in, const Terrain &terrain, const Vec3 &wind,
                    double seaHeight);
    void touchSea(const FlightInput &in, double seaHeight);
    void meet(const Solids &solids, const Vec3 &before); // meet.cpp
    void course(const Vec3 &wanted, double most);
    void touchRock(const Terrain &terrain, const Vec3 &before, double seaHeight);
    void seekPerch(const FlightInput &in, const Terrain &terrain, double seaHeight);
    bool planLanding(const Terrain &terrain, double seaHeight);
    void flareDown(const FlightInput &in, const Terrain &terrain);
    void perched(const FlightInput &in, const Terrain &terrain, const Vec3 &wind);
    void launch(const Vec3 &wind);
    double wantedBank(const FlightInput &in, const Terrain &terrain, double seaHeight,
                      double &minPath);
};

} // namespace arela
