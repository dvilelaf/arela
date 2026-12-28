#include "ArelaPen.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "TextureResource.h"

namespace {

constexpr double Points = 72.0 / 96.0; // Slate measures letters in points at 96 dpi
constexpr double Spacing = 0.04;       // between letters, in sizes of the letter

// The letter of the pause.
FSlateFontInfo Letter(double Pixels) {
    static const TSharedRef<const FCompositeFont> Font = MakeShared<FStandaloneCompositeFont>(
        NAME_None, FPaths::ProjectContentDir() / TEXT("Fonts/ArelaSans-Light.ttf"),
        EFontHinting::None, EFontLoadingPolicy::LazyLoad);
    return FSlateFontInfo(Font, float(Pixels * Points));
}

UTexture2D *Spot() {
    constexpr int32 N = 64;
    UTexture2D *Texture = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
    Texture->SRGB = false;
    Texture->AddressX = Texture->AddressY = TA_Clamp;
    FTexture2DMipMap &Mip = Texture->GetPlatformData()->Mips[0];
    FColor *Pixel = static_cast<FColor *>(Mip.BulkData.Lock(LOCK_READ_WRITE));
    for (int32 Y = 0; Y < N; ++Y)
        for (int32 X = 0; X < N; ++X) {
            const double Out = FVector2D(X + 0.5 - N / 2, Y + 0.5 - N / 2).Size() / (N / 2);
            const double Ink = FMath::Cube(FMath::Max(0.0, 1 - Out * Out));
            *Pixel++ = FColor(255, 255, 255, uint8(FMath::RoundToInt(255 * Ink)));
        }
    Mip.BulkData.Unlock();
    Texture->UpdateResource();
    return Texture;
}

} // namespace

const FArelaPen::FStyle FArelaPen::Light{{1, 1, 1, 0.96f}, 2, 0.2, 0.14, 0.28};
const FArelaPen::FStyle FArelaPen::Firm{{1, 0.97f, 0.9f, 1}, 5, 0.34, 0.14, 0.28};

double FArelaPen::Width(const FString &Text) {
    const TSharedRef<FSlateFontMeasure> Measure =
        FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    return Measure->Measure(Text, Letter(100)).X / 100 + Spacing * (Text.Len() - 1);
}

void FArelaPen::Write(UCanvas &Canvas, const FString &Text, const FVector2D &Middle, double Size,
                      double Ink, const FStyle &Style) {
    if (!Face) {
        Face.Reset(NewObject<UFont>());
        Face->FontCacheType = EFontCacheType::Runtime;
        Shade.Reset(Spot());
    }
    const double Wide = Width(Text) * Size;
    const FVector2D At(Middle.X - Wide / 2, Middle.Y);
    FCanvasTextItem Line(At, FText::FromString(Text), Face.Get(), FLinearColor::White);
    Line.SlateFontInfo = Letter(Size);
    Line.HorizSpacingAdjust = Spacing * Size;
    Line.bCentreY = true;
    // Behind, a wide shade as long as the line that fades to nothing: half a spot at each end
    // and its middle stretched between them.
    const double R = Style.Radius * Size;
    const double In = FMath::Min(1.2 * Size, Wide / 2), Long = Wide - 2 * In;
    const auto Tile = [&](double X, double Width, double U0, double U1) {
        FCanvasTileItem Spot(FVector2D(X, At.Y - R), Shade->GetResource(), FVector2D(Width, 2 * R),
                             FVector2D(U0, 0), FVector2D(U1, 1),
                             FLinearColor(0, 0, 0, Style.Shade * Ink));
        Spot.BlendMode = SE_BLEND_Translucent;
        Canvas.DrawItem(Spot);
    };
    Tile(At.X + In - 2 * R, 2 * R, 0, 0.5);
    Tile(At.X + In, Long, 0.5, 0.5);
    Tile(At.X + In + Long, 2 * R, 0.5, 1);
    // Close to the letter, two rings of faint dark copies.
    for (const auto &[Radius, Dark] :
         {TPair<double, double>(0.11, Style.Outer), TPair<double, double>(0.05, Style.Inner)}) {
        for (int32 I = 0; I < 8; ++I) {
            const double Turn = (I + 10 * Radius) * UE_DOUBLE_PI / 4; // each ring turned
            Line.SetColor(FLinearColor(0, 0, 0, Dark * Ink));
            Canvas.DrawItem(Line,
                            At + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * (Radius * Size));
        }
    }
    Line.SetColor(Style.Color.CopyWithNewOpacity(float(Style.Color.A * Ink)));
    Canvas.DrawItem(Line, At);
}

void FArelaPen::Thread(UCanvas &Canvas, const FVector2D &Top, double Foot, double Size,
                       double Ink) {
    // The lower half of the spot, stretched.
    const auto Tile = [&](double Width, const FLinearColor &Color) {
        FCanvasTileItem Spot(FVector2D(Top.X - Width / 2, Top.Y), Shade->GetResource(),
                             FVector2D(Width, Foot - Top.Y), FVector2D(0.5, 0.5),
                             FVector2D(0.5, 0.85), Color);
        Spot.BlendMode = SE_BLEND_Translucent;
        Canvas.DrawItem(Spot);
    };
    const double Width = FMath::Max(1.0, 0.045 * Size);
    Tile(3 * Width, FLinearColor(0, 0, 0, 0.1 * Ink));
    Tile(Width, FLinearColor(1, 1, 1, 0.6 * Ink));
}
