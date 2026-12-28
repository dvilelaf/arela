#pragma once

#include "ArelaPen.h"
#include "CoreMinimal.h"
#include "arela/names.h"

#include <memory>

class APlayerController;
class FArelaCaption;
class UCanvas;

// The names of the coast over the flight (key N). The HUD owns one and calls Draw every frame.
class FArelaNames {
  public:
    // BirdAt is where the bird is drawn, in world coordinates, and BirdBank its bank in radians.
    void Draw(UCanvas &Canvas, const APlayerController &Player, const arela::Terrain &Relief,
              const FVector &BirdAt, double BirdBank, bool bOn, const FArelaCaption &Caption,
              double Seconds, FArelaPen &Pen);

    int32 Num() const { return Names ? int32(Names->shown().size()) : 0; } // on the screen

  private:
    std::unique_ptr<arela::PlaceNames> Names; // made at the first frame, when the font can measure
};
