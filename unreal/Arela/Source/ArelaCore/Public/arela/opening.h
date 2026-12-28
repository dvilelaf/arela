#pragma once

#include "arela/orbit.h"

namespace arela {

// The first picture of the game: the camera comes in from the sea to the bird on the rail of the
// light of Robaleira, with the ria behind, goes round it and settles behind.
class Opening {
  public:
    struct Shot {
        Sight sight;
        double fov; // degrees
    };
    static constexpr double Lasts = 10, Hurry = 1.8; // s, and at most once skipped

    void step(double seconds);
    void skip(); // along the same way, but soon there
    bool over() const { return way >= 1; }
    // end: the camera that the game goes on with. The last shot is that one exactly.
    Shot shot(const Shot &end, const Vec3 &bird) const;

  private:
    double way = 0;                           // 0 to 1, evenly in time
    double from = 0, since = 0, hurries = -1; // where it was skipped, s since then and s in all
};

} // namespace arela
