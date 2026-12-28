#pragma once
// How a bird moves in the air. The flight says what the bird wants; here its wings, feathers,
// tail, neck and body have weight: every joint is a spring that arrives late, overshoots and is
// pushed by the air, which is different at each wing. Nothing is a clip, so nothing repeats.
//
// Bird axes: x forward, y left, z up; rest lengths in cm. The rest pose is the open wing of the
// glide. The lengths come from the model of each bird (docs/birds.md), the rest from its
// Plumage. Angles inside are written for the left wing, + sweeps back, lifts the tip, raises the
// leading edge.
#include <array>
#include <cstdint>
#include <string>

#include "arela/flight.h"

namespace arela {

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
};
Quat operator*(const Quat &a, const Quat &b);
Vec3 rotate(const Quat &q, const Vec3 &v);

// Bones, with the names of tools/blender/gannet/rig.py. Those of the right wing follow the left.
namespace bone {
enum : int {
    Body,
    Neck1,
    Neck2,
    Head,
    Tail,
    TailL,
    TailR,
    FootL,
    FootR,
    WebL,
    WebR,
    ClosedL,
    ClosedR,
    ClosedTipL,
    ClosedTipR,
    Wing
};
enum : int { Shoulder, Elbow, Wrist, Sheet0, Sheet1, Sheet2, Primary, Tip = Primary + 10 };
constexpr int PerWing = Tip + 10, Count = Wing + 2 * PerWing;
constexpr int of(int part, bool right) { return Wing + part + (right ? PerWing : 0); }
} // namespace bone

struct BoneRest {
    std::string name;
    int parent; // -1: the root
    Vec3 head;  // cm
};
using Skeleton = std::array<BoneRest, bone::Count>;
const Skeleton &gannetBones();
Skeleton scaled(const Skeleton &bones, double by);

// What makes the movement of one bird different from that of another, beside its lengths. As
// written here, Nor.
struct Plumage {
    double mass = 3.0, wing = 0.264; // kg; m2 of both wings
    double snap = 1;                 // how much quicker its joints answer, for its size
    double cruise = 30;              // m/s: slower than this the wings are open, faster half closed
    // Shapes of the wing from open to closed, in degrees: 0 the glide, 0.4 the bent wing of a fast
    // glide, 0.8 the half-closed wing of a stoop, 1 the tightest. Upper arm, forearm, hand, first
    // and last primary.
    double sweep[4][5] = {
        {0, 0, 0, 0, 0}, {25, -17, 17, 6, 29}, {60, -41, 43, 9, 58}, {72, -52, 60, 19, 77}};
    double turned[4][3] = {{0, 0, 0}, {0, 0, 0}, {0, 3, 7}, {0, 5, 11}};
    double lift[4][3] = {{0, 0, 0}, {9, 3, -9}, {0, -8, -12}, {-7, -13, -11}};
    double bent = 0.40;      // how closed when it is fast
    double looseness = 1;    // of the stoop: 0 is always at its tightest
    double stoop = 1;        // how closed it drops: less than 1, with angled wings
    double works = 0;        // how far it opens a shoulder now and then as it drops, to steer
    double holds = 0;        // how much of the gusts its wings refuse in a stoop
    double furl = 5;         // degrees that the tail closes in a stoop
    double tuck[2] = {0, 0}; // in flight, the legs up into the feathers and the toes under them
    // The beat, in degrees: middle and size at the arm, the forearm and the hand, how late each
    // one comes (rad), how it folds on the way up, and how far its last primary does.
    double mean[3] = {6, 3, 0}, swing[3] = {31, 32, 34}, late[3] = {0, 0.2, 0.5};
    double back[3] = {21, -18, 27}, slip = 42;
    // Standing: the body, the neck and the tail against it, in degrees.
    double stand = 34, neck = 68, tail = 20;
    double leg[2] = {110, 110}, toes = 184; // left and right, against the rest pose; flat
    double out[2] = {0, 0};                 // how far each foot is turned outwards
    double hip = 0;                         // cm that its legs come forward, under its weight
    double sway = 1;                        // from one leg to the other
    double head = 1;                        // how much it looks about in flight
};

// A value with mass on a spring.
struct Spring {
    double x = 0, v = 0;
    void step(double target, double hertz, double damping, double push, double h);
};

class GannetPose {
  public:
    explicit GannetPose(const Plumage &plumage = {}, const Skeleton &bones = gannetBones());

    // Moves on by `seconds`; t is the time given to the wind.
    void step(const BirdState &state, const FlightInput &hands, const Wind &wind, double t,
              double seconds);

    // The ground under each foot of a standing bird: its legs reach it, and its toes lie on it.
    void standOn(const BirdState &state, const Terrain &terrain);

    // Rotation of every bone from its rest pose, in bird axes, not relative to its parent.
    std::array<Quat, bone::Count> turn;
    Vec3 shift{0, 0, 0}; // of the body, cm
    Vec3 hips{0, 0, 0};  // of both legs, in the axes of the body, cm
    // How far the closed wing of a standing bird (a mesh of its own) has taken the place of the
    // open one: scale the bones closed* by its root, and those of the open wing by that of 1 -
    // shut.
    double shut = 0;

  private:
    struct Beat {
        double lift[3], liftV[3], sweep[3], first, last, twist[3];
    };
    Beat beatAt(double a, double rate) const;
    struct Feather {
        Spring bend, fan;
    };
    struct WingState {
        Spring sweep[3], open, flex, twist[3];
        double lift[3] = {0, 0, 0}, liftV[3] = {0, 0, 0}; // rad, a chain of three masses
        Feather primary[10];
        Spring sheet;
        double air = 0;     // m/s upwards at this wing, from the gusts of the world
        double beat = 1;    // strength of this beat in this wing
        double carried = 0; // N on this wing over its share of the weight
    };
    void advance(const BirdState &s, const FlightInput &hands, double h);
    void moveWing(WingState &w, bool right, const BirdState &s, double h);
    void moveBody(const BirdState &s, const FlightInput &hands, double h);
    void perch(const BirdState &s, double h);
    void onFeet();
    void look(const BirdState &s, double h);
    void write(const BirdState &s);
    double gust(double y, double shortest) const;
    double random(); // 0..1

    Plumage like_;
    Skeleton rest_;
    double length_[3], mass_[3], area_[3], stiff_[3], tough_[3]; // of a wing, by its three parts
    double pace_;                                                // of Nor for this bird, by speed
    double size_;                                                // against Nor
    Vec3 standing_;         // where the body is on its feet, cm
    Vec3 foot_[2];          // and its ankles, on level ground
    double up_[2] = {0, 0}; // cm of the ground under each one, over that
    Quat tilt_[2];
    Vec3 axis_[10]; // about it each primary bends upwards

    WingState wings_[2]; // left, right
    Spring roll_, pitch_, yaw_, heave_;
    Spring tailPitch_, tailRoll_, tailYaw_, tailSpread_, tailLeft_, tailRight_;
    Spring gazeYaw_, gazePitch_, gazeTilt_, level_;
    Spring sway_, stance_, lean_, balance_, shield_[2], blade_[2]; // standing
    Spring crouch_;                                                // 0..1, before it jumps
    double stand_ = 0, legs_ = 0, breath_ = 0, blow_ = 0;
    double swayTo_ = 0, nextShift_ = 2, nextAct_ = 4, shrug_ = 0, wag_ = 0, gazeToTilt_ = 0;
    double clock_ = 0, along_ = 0;            // s; m of air flown through
    double rough_ = 0.2, brake_ = 0;          // 0 calm .. 1 rough
    double load_ = 0, bank_ = 0, roll01_ = 0; // followed
    double steer_ = 0;                        // what the wings do against the roll of the body
    double rate_ = 0, phase_ = 0, stroke_ = 0;
    double gazeToYaw_ = 0, gazeToPitch_ = 0, nextGaze_ = 0.8;
    double trim_ = 0, trimSide_ = 0, tailTwist_ = 0, tailOpen_ = 2, nextTrim_ = 0.5;
    Vec3 lastAir_{0, 0, 0}, meanAir_{0, 0, 0};
    bool begun_ = false;
    std::uint32_t seed_ = 7;
};

} // namespace arela
