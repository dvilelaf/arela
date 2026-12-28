#pragma once

#include "CoreMinimal.h"
#include "arela/species.h"

// Camera and hands. The flight model has its own list in arela/flight.h.
#define ARELA_FEEL_PARAMS(X)                                                                       \
    X(camDistance, 3.2)     /* m behind the bird when slow */                                      \
    X(camDistanceFast, 3.6) /* m at 40 m/s */                                                      \
    X(camHeight, 0.95)      /* m above the bird */                                                 \
    X(camDown, 13.0)        /* degrees that it looks below the course */                           \
    X(camAside, 15.0)       /* degrees round the bird, to see its back and wings */                \
    X(camTurnTime, 0.28)    /* s, how late the camera follows a turn */                            \
    X(camFov, 75.0)         /* degrees */                                                          \
    X(camFovDive, 96.0)                                                                            \
    X(camDive, 30.0)      /* degrees down in a high dive: the horizon stays in the picture */      \
    X(camDiveLow, 58.0)   /* and close to the water, to see where it goes in */                    \
    X(camRoll, 16.0)      /* degrees the horizon leans in a steep turn */                          \
    X(camLag, 0.10)       /* s, how much the bird runs ahead when it speeds up */                  \
    X(camShake, 1.0)      /* in a fast dive; 0 = none */                                           \
    X(stickCurve, 1.5)    /* 1 = linear, more = finer near the centre */                           \
    X(invertPitch, 0.0)   /* 1: pushing the stick up climbs */                                     \
    X(mouseDegrees, 0.09) /* aim degrees per mouse count */                                        \
    X(mouseLook, 0.14)    /* degrees of looking around per mouse count */                          \
    X(mouseAcro, 0.012)   /* stick per mouse count while Shift is held */                          \
    X(airTrails, 1.0)     /* wisps of vapour behind the wing tips; 0 = none */                     \
    X(assist, 1.0)        /* 0 serene, 1 natural, 2 free */

struct FFeel {
#define X(Name, Value) double Name = Value;
    ARELA_FEEL_PARAMS(X)
#undef X
};

// Values from a text file ("name value" per line, # comments), read once, and from the console. The
// flight of a bird other than Nor goes after its name: "Rai.cruiseSpeed 36".
// arela.set name value, arela.list, arela.save. With -ArelaTuningLive the file is read again when
// it changes: not by default, since its disk may be slow and it is looked at between two pictures.
class FTuning {
  public:
    arela::FlightParams Flight[arela::Kinds];
    FFeel Feel;

    FTuning();
    void Poll(); // cheap; call every frame
    bool Set(const FString &Name, double Value);
    void Save() const;
    FString List(bool bChangedOnly) const;

  private:
    void Read();
    void Reset();

    bool bLive = false;
    FString Path;
    FDateTime Stamp;
    double NextCheck = 0;
};
