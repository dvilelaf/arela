#pragma once
// The birds the player can be. Each one is numbers: the flight, the pose, the sound, the camera and
// the game read them and never ask which bird it is.
#include <array>
#include <string>

#include "arela/flight.h"
#include "arela/pose.h"
#include "arela/voice.h"

namespace arela {

enum class Kind { Nor, Rai, Bris };
constexpr int Kinds = 3;

// The camera, against that of Nor.
struct Framing {
    double near = 1;    // times the distance and the height, so that each one looks as large
    double turn = 1;    // times the time it takes to follow a turn
    double pace = 1;    // times the speed at which it opens and draws back
    double sinks = 1;   // times what it drops as the bird pulls out; less than 0, it rises
    double fovDive = 0; // degrees more in the fastest dive
};

struct Species {
    const char *name;           // its own, as in the menu
    const char *folder, *model; // assets/<folder>/SK_<model>.fbx
    double mass, span, wing;    // kg, m, m2
    FlightParams flight;
    Plumage plumage;
    Voice voice;
    Framing framing;
    // Of its reflection on the sea, how light at both ends: tail, body, neck, bill, arm and hand.
    double pale[6][2] = {{0.5, 0.7}, {0.7, 0.75}, {0.75, 0.6},
                         {0.6, 0.3}, {0.7, 0.65}, {0.4, 0.04}};
    double rolls = 0; // 1: it turns over in a plunge
    double draws = 0; // cm that it sits deeper in the water than its clip "float"
};

const Species &species(Kind kind);
// By its name or that of its folder, in any case; Nor if there is none.
Kind kindOf(const std::string &name);

} // namespace arela
