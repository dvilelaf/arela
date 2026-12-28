#pragma once

#include "CoreMinimal.h"

class SWidget;

// The start of the game, on black: the logo of Toxolabs while the world loads, then the word of the
// title, and it gives way to the flight. One widget is drawn first by the loading thread of the
// engine and then over the game, and this clock goes on from one to the other.
//   -ArelaLogo=colour   the logo in the colours of the brand
class ARELAOPENING_API FArelaOpening {
  public:
    static FArelaOpening &Get();
    // Some other start (captures, recorded flights) has no opening.
    static bool IsWanted();
    static TSharedRef<SWidget> MakeWidget();

    void Advance(double Seconds) { Clock += FMath::Min(Seconds, 0.05); } // hitches do not count
    // From the game. bReady: it could already be flown. bSkip: a key was pressed.
    void Update(bool bReady, bool bSkip);

    double LogoInk() const;
    double WordInk() const;
    double Black() const;
    bool GivesWay() const { return Clock >= Leaves; } // the bird is free
    bool IsOver() const { return Black() <= 0; }

  private:
    static constexpr double Never = 1e9;

    double Clock = 0;        // s since it is on the screen
    double LogoLeaves = 2.3; // s, and the word comes when it is gone
    double Ready = Never, Leaves = Never;
    bool bSkipped = false;
};
