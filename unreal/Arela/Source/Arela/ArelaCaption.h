#pragma once

#include "ArelaPen.h"
#include "CoreMinimal.h"

// One line, high in the middle of the picture over the bird and the foam, for the hour or the
// weather that comes. It goes out by itself, and a newer one takes its place.
class FArelaCaption {
  public:
    void Say(const FString &Next);
    void Hush() { Left = 0; } // it goes out now
    void Pass(double Seconds);
    void Draw(UCanvas &Canvas, FArelaPen &Pen) const;

    const FString &GetText() const { return Text; } // empty once it has gone
    double GetInk() const { return FMath::SmoothStep(0.0, 1.0, Ink); }
    double GetHalfWidth() const; // in heights of the picture, 0 when nothing is written

    static constexpr double kHigh = 0.17, kSize = 0.054; // heights of the picture

  private:
    FString Text;
    double Left = 0, Ink = 0; // s before it goes out; 0..1
};
