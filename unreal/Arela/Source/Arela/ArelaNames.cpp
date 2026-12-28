#include "ArelaNames.h"

#include "ArelaCaption.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"

namespace {

constexpr double Wing = 110; // cm around the bird without names

} // namespace

void FArelaNames::Draw(UCanvas &Canvas, const APlayerController &Player,
                       const arela::Terrain &Relief, const FVector &BirdAt, double BirdBank,
                       bool bOn, const FArelaCaption &Caption, double Seconds, FArelaPen &Pen) {
    if (!Player.PlayerCameraManager)
        return;
    if (!Names) {
        if (!bOn)
            return;
        Names = std::make_unique<arela::PlaceNames>(arela::places(), [](const char *Name) {
            return FArelaPen::Width(UTF8_TO_TCHAR(Name));
        });
    }

    FVector Eye;
    FRotator Look;
    Player.PlayerCameraManager->GetCameraViewPoint(Eye, Look);
    const FRotationMatrix Axes(Look);
    const auto Core = [](const FVector &V) { return arela::Vec3{V.Y, V.X, V.Z}; };
    const double High = Canvas.ClipY;
    arela::NameView View{
        Frame::ToCore(Eye),
        Core(Axes.GetScaledAxis(EAxis::X)),
        Core(Axes.GetScaledAxis(EAxis::Y)),
        Core(Axes.GetScaledAxis(EAxis::Z)),
        FMath::Tan(FMath::DegreesToRadians(Player.PlayerCameraManager->GetFOVAngle() / 2)),
        Canvas.ClipX / High};
    View.caption_half = Caption.GetHalfWidth();
    View.caption_high = FArelaCaption::kSize;
    View.caption_y = FArelaCaption::kHigh;
    const FVector Way = BirdAt - Eye;
    const double Depth = Way | Axes.GetScaledAxis(EAxis::X);
    if (Depth > 1) {
        const double Scale = 0.5 * View.aspect / View.tan_half_width / Depth;
        View.bird_x = 0.5 * View.aspect + Scale * (Way | Axes.GetScaledAxis(EAxis::Y));
        View.bird_y = 0.5 - Scale * (Way | Axes.GetScaledAxis(EAxis::Z));
        View.bird_radius = Scale * Wing;
        // Level, the wings are long and low; banked, they stand up.
        View.bird_high =
            View.bird_radius *
            (0.45 + 0.55 * FMath::Abs(FMath::Sin(BirdBank - FMath::DegreesToRadians(Look.Roll))));
    }
    Names->update(View, Relief, bOn, Seconds);

    for (const arela::NameOnScreen &Name : Names->shown()) {
        Pen.Write(Canvas, UTF8_TO_TCHAR(Name.place->name), FVector2D(Name.x, Name.y) * High,
                  Name.size * High, Name.ink);
        if (Name.foot > 0)
            Pen.Thread(Canvas, FVector2D(Name.foot_x, Name.y + 0.8 * Name.size) * High,
                       Name.foot * High, Name.size * High, Name.ink);
    }
}
