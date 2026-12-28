#include "ArelaCaption.h"

#include "Engine/Canvas.h"

namespace {

constexpr double kStays = 3.5, kIn = 0.35, kOut = 0.8; // s

} // namespace

void FArelaCaption::Say(const FString &Next) {
    Text = Next;
    Left = kStays;
}

void FArelaCaption::Pass(double Seconds) {
    Ink = FMath::Clamp(Ink + (Left > 0 ? Seconds / kIn : -Seconds / kOut), 0.0, 1.0);
    Left -= Seconds;
    if (Ink == 0)
        Text.Empty();
}

void FArelaCaption::Draw(UCanvas &Canvas, FArelaPen &Pen) const {
    if (Ink > 0)
        Pen.Write(Canvas, Text, FVector2D(Canvas.ClipX / 2, kHigh * Canvas.ClipY),
                  kSize * Canvas.ClipY, GetInk(), FArelaPen::Firm);
}

double FArelaCaption::GetHalfWidth() const {
    return Text.IsEmpty() ? 0 : FArelaPen::Width(Text) * kSize / 2;
}
