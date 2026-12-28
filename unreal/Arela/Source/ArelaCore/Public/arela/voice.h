#pragma once

namespace arela {

// How a bird sounds. Against Nor, whose sound is the one everything was tuned with, and its call,
// which Nor, silent at sea, does not have.
struct Voice {
    double air = 1, bright = 1; // of the wind over it: how loud, and how high
    double body = 1;            // its low part
    double shake = 1;           // how much it flutters
    double whistle = 1, note = 1,
           roar = 1;             // of a stoop: the whistles, how high they are, the pressure
    double wing = 1, wingHz = 1; // the beat
    // A call is a row of notes, each one with a rise and a fall.
    double call = 0;                           // how loud; 0: silent
    double hz = 800;                           // where a note begins
    double peak = 1.2, end = 0.8;              // times that, near its beginning and at its end
    double length = 0.2, gap = 0.1, hurry = 1; // s, and how the rest of the row shortens each time
    int least = 3, most = 6;                   // notes
    double throat = 1800, narrow = 900; // Hz: the resonance over its harmonics, and its width
    double rough = 0, roughHz = 100;    // how it rasps
    double breath = 0.1;
    double every = 40, resting = 25; // s between calls, in the air and on its feet
};

} // namespace arela
