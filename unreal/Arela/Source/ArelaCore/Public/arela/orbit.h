#pragma once

#include "arela/vec.h"

namespace arela {

// An upright round wall: the lantern of a lighthouse.
struct Post {
    double x, y, radius; // m
};

// Where a camera is and looks.
struct Sight {
    Vec3 at;
    double yaw, pitch; // degrees: yaw from north to east, pitch up
};

// The camera of a standing bird beside a post. Where the post is in its way it comes nearer and
// rises over the bird, looking down at it. It depends only on where it was asked to be, so it moves
// as softly as the hand. share: how much of it is done, 0 to 1.
Sight clearOf(const Post &post, const Sight &wanted, const Vec3 &bird, double share);

// Degrees that the view of a flying bird trembles at most: only in a fast dive with closed wings,
// and little. The wings and the body show the force of a beat or a turn, never the horizon.
double tremble(double airspeed, double fold);

} // namespace arela
