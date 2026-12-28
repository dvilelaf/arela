#pragma once

#include "CoreMinimal.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"

class UCanvas;

// Writes over the flight in the letter of the pause, with a soft shade that holds it on a bright
// cloud.
class FArelaPen {
  public:
    struct FStyle {
        FLinearColor Color;
        double Radius, Shade; // of the wide shade, in sizes of the letter, and its ink
        double Outer, Inner;  // ink of the dark copies close to the letter
    };
    static const FStyle Light, Firm; // for the names; to be read at a glance over anything

    static double Width(const FString &Text); // in sizes of the letter
    // Middle and Size in pixels, Ink from 0 to 1.
    void Write(UCanvas &Canvas, const FString &Text, const FVector2D &Middle, double Size,
               double Ink, const FStyle &Style = Light);
    // A fine upright line from a name down to its place, where it fades. After a Write.
    void Thread(UCanvas &Canvas, const FVector2D &Top, double Foot, double Size, double Ink);

  private:
    TStrongObjectPtr<UFont> Face;       // the canvas asks for one; the letter itself is of Slate
    TStrongObjectPtr<UTexture2D> Shade; // a round soft spot
};
