#pragma once

#include "CoreMinimal.h"
#include "arela/vec.h"

// The places of "go to" in the pause: where the bird comes flying, and towards what. The first one
// is where the game begins, and there it stands.
struct FArrival {
    const TCHAR *Name; // the official one, in every language
    arela::Vec3 At;
    double Azimuth;
    arela::Vec3 Sight; // the place itself
};

const TArray<FArrival> &Arrivals();
