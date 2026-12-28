#pragma once
#include "arela/terrain.h"
#include "arela/vec.h"
#include <functional>
#include <vector>

namespace arela {

enum class PlaceKind { Cape, Islet, Beach, Water, Hill, Town, Village, Light, Building, Harbour };

struct Place {
    const char *name; // UTF-8
    PlaceKind kind;
    int rank; // 1 is read from farthest, 4 only from near
    Vec3 pos; // on the ground
};

// The coast from Vilarrube to Ortegal, written by tools/geo/names.py.
const std::vector<Place> &places();

// The camera. On the screen x and y go from the top left corner in heights of the picture, so x
// ends at `aspect` and y at 1.
struct NameView {
    Vec3 eye, forward, right, up;
    double tan_half_width; // of the horizontal field of view
    double aspect;
    // No name is written over the bird: half its span, and half its height.
    double bird_x = 0, bird_y = 0, bird_radius = 0, bird_high = 0;
    // Nor over the caption of the hour, in the middle: half its length and height, and its line.
    double caption_half = 0, caption_high = 0, caption_y = 0;
};

struct NameOnScreen {
    const Place *place;
    double x, y;  // middle of the line, in heights of the picture
    double size;  // of the letter, in heights of the picture
    double ink;   // 0 to 1
    double width; // of the line, in sizes of the letter
    // A name that had to stand aside: a fine upright line at `foot_x`, from under it down to
    // `foot`. 0 if there is none.
    double foot_x, foot;
};

// Chooses which names are read and fades them. One per screen; call update() every frame.
class PlaceNames {
  public:
    static constexpr int kMost = 4;
    static constexpr int kMostFar = 2; // of them, places that are not being passed by

    // `width` measures a name in sizes of the letter. `list` must outlive this.
    PlaceNames(const std::vector<Place> &list, const std::function<double(const char *)> &width);

    // `on` is the key. Names go out softly when it is off.
    void update(const NameView &view, const Terrain &relief, bool on, double seconds);
    const std::vector<NameOnScreen> &shown() const { return shown_; }

  private:
    struct State {
        double width;
        double sight = -1; // 0 hidden by the ground to 1 in sight, smoothed; -1 not looked at yet
        bool clear = false;
        bool chosen = false;
        double ink = 0;
        double rest = 0; // s before it may come back, after giving up its place
        double x = 0, y = 0, edge = 0, score = 0;
        double place_x = 0, place_y = 0; // on the screen
        double lift = 0, to = 0;         // over its place, to leave room, and where it goes
        double free = 0;                 // s that a lower height has been free
        double ready = 0;                // s that it has deserved a place without having it
        double age = 0;                  // s since it was chosen
        double run_x = 0, run_y = 0;     // of its place over the screen, 1/s
        bool ahead = false;              // it was before the camera
    };
    const std::vector<Place> &list_;
    std::vector<State> state_;
    std::vector<NameOnScreen> shown_;
    std::vector<std::size_t> order_;
    std::size_t next_ = 0; // whose line of sight is looked at next
};

} // namespace arela
