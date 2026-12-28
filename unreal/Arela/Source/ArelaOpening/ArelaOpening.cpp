#include "ArelaOpening.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaOpening, Log, All);

namespace {

constexpr double kLogoFade = 0.7, kWordIn = 0.8, kWordStays = 2.4, kOut = 1.8; // s
constexpr double kSettle = 1.4;                     // s for the light of the game, once it is ready
constexpr double kLogoWide = 0.17, kWordWide = 0.2; // of the width of a 16:9 screen
const FLinearColor kInk(0.956f, 0.913f, 0.831f);    // a warm white, the same for logo and word

// Slate has no smaller copies of its images: it gets one for each half, and draws the next one up.
struct FPicture {
    TArray<TSharedPtr<FSlateDynamicImageBrush>> Sizes; // from the largest

    void Load(const TCHAR *Name) {
        TArray64<uint8> File, Pixels;
        const FString Path = FPaths::ProjectContentDir() / TEXT("Logo") / Name + TEXT(".png");
        const auto Reader = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper")
                                .CreateImageWrapper(EImageFormat::PNG);
        if (!FFileHelper::LoadFileToArray(File, *Path) ||
            !Reader->SetCompressed(File.GetData(), File.Num()) ||
            !Reader->GetRaw(ERGBFormat::BGRA, 8, Pixels)) {
            UE_LOG(LogArelaOpening, Error, TEXT("no picture in %s"), *Path);
            return;
        }
        int32 Wide = Reader->GetWidth(), High = Reader->GetHeight();
        TArray<uint8> Now(Pixels.GetData(), int32(Pixels.Num()));
        for (;;) {
            Sizes.Add(FSlateDynamicImageBrush::CreateWithImageData(
                *FString::Printf(TEXT("Arela.%s.%d"), Name, Wide), FVector2D(Wide, High), Now));
            if (Wide < 256)
                return;
            const int32 W = Wide / 2, H = High / 2;
            TArray<uint8> Half;
            Half.SetNumUninitialized(W * H * 4);
            for (int32 I = 0; I < W * H; ++I) {
                const uint8 *A = &Now[(I / W * Wide + I % W) * 8];
                const uint8 *Four[] = {A, A + 4, A + Wide * 4, A + Wide * 4 + 4};
                int32 Ink = 0, Sum[3] = {};
                for (const uint8 *P : Four) {
                    Ink += P[3];
                    for (int32 C = 0; C < 3; ++C)
                        Sum[C] += P[C] * P[3];
                }
                for (int32 C = 0; C < 3; ++C)
                    Half[4 * I + C] = Ink ? Sum[C] / Ink : 255;
                Half[4 * I + 3] = uint8((Ink + 2) / 4);
            }
            Now = MoveTemp(Half);
            Wide = W, High = H;
        }
    }
};
FPicture Logo, Word;
bool bColour = false;

class SArelaOpening : public SLeafWidget {
  public:
    SLATE_BEGIN_ARGS(SArelaOpening) {}
    SLATE_END_ARGS()
    void Construct(const FArguments &) { ForceVolatile(true); }

    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1, 1); }
    virtual int32 OnPaint(const FPaintArgs &, const FGeometry &Room, const FSlateRect &,
                          FSlateWindowElementList &Out, int32 Layer, const FWidgetStyle &,
                          bool) const override {
        FArelaOpening &Opening = FArelaOpening::Get();
        const double Now = FPlatformTime::Seconds();
        Opening.Advance(Before > 0 ? Now - Before : 0);
        Before = Now;
        const FVector2D Size = Room.GetLocalSize();
        FSlateDrawElement::MakeBox(Out, Layer, Room.ToPaintGeometry(),
                                   FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None,
                                   FLinearColor(0, 0, 0, float(Opening.Black())));
        const auto Show = [&](const FPicture &Picture, double Part, FLinearColor Ink, double A) {
            if (A <= 0 || Picture.Sizes.IsEmpty())
                return;
            const FVector2D Whole = Picture.Sizes[0]->GetImageSize();
            const double Wide = Part * FMath::Min(Size.X, Size.Y * 16 / 9);
            const FVector2D Shown(Wide, Wide * Whole.Y / Whole.X);
            const FSlateBrush *Brush = Picture.Sizes[0].Get();
            for (const auto &Smaller : Picture.Sizes)
                if (Smaller->GetImageSize().X >= Wide * Room.Scale)
                    Brush = Smaller.Get();
            Ink.A = float(A);
            FSlateDrawElement::MakeBox(
                Out, Layer + 1,
                Room.ToPaintGeometry(Shown, FSlateLayoutTransform((Size - Shown) / 2)), Brush,
                ESlateDrawEffect::None, Ink);
        };
        Show(Logo, kLogoWide, bColour ? FLinearColor::White : kInk, Opening.LogoInk());
        Show(Word, kWordWide, kInk, Opening.WordInk());
        return Layer + 1;
    }

  private:
    mutable double Before = 0;
};

class FArelaOpeningModule : public IModuleInterface {
    virtual void StartupModule() override {
        if (!FArelaOpening::IsWanted() || !IsMoviePlayerEnabled() ||
            !FSlateApplication::IsInitialized())
            return;
        FString Kind;
        FParse::Value(FCommandLine::Get(), TEXT("ArelaLogo="), Kind);
        bColour = Kind == TEXT("colour");
        Logo.Load(bColour ? TEXT("toxolabs-colour") : TEXT("toxolabs"));
        Word.Load(TEXT("word"));
        FLoadingScreenAttributes Screen;
        Screen.WidgetLoadingScreen = FArelaOpening::MakeWidget();
        GetMoviePlayer()->SetupLoadingScreen(Screen);
    }
    virtual void ShutdownModule() override {
        Logo.Sizes.Empty();
        Word.Sizes.Empty();
    }
};

} // namespace

IMPLEMENT_MODULE(FArelaOpeningModule, ArelaOpening);

FArelaOpening &FArelaOpening::Get() {
    static FArelaOpening Opening;
    return Opening;
}

bool FArelaOpening::IsWanted() {
    for (const TCHAR *Script : {TEXT("-ArelaBatch"), TEXT("-ArelaDemo"), TEXT("-ArelaShots"),
                                TEXT("-ArelaStage"), TEXT("-ArelaReplay")})
        if (FCString::Stristr(FCommandLine::Get(), Script))
            return false;
    return FApp::CanEverRender();
}

TSharedRef<SWidget> FArelaOpening::MakeWidget() { return SNew(SArelaOpening); }

void FArelaOpening::Update(bool bReady, bool bSkip) {
    if (bSkip && !bSkipped) {
        bSkipped = true;
        LogoLeaves = FMath::Min(LogoLeaves, Clock);
    }
    if (bReady)
        Ready = FMath::Min(Ready, Clock);
    const double Seen = LogoLeaves + kLogoFade + (bSkipped ? 0 : kWordStays);
    if (Leaves == Never && Clock >= FMath::Max(Ready + (bSkipped ? 0.3 : kSettle), Seen))
        Leaves = Clock;
}

double FArelaOpening::LogoInk() const {
    return FMath::SmoothStep(0.0, kLogoFade, Clock) *
           (1 - FMath::SmoothStep(LogoLeaves, LogoLeaves + kLogoFade, Clock));
}

double FArelaOpening::WordInk() const {
    const double From = LogoLeaves + kLogoFade;
    return FMath::SmoothStep(From, From + kWordIn, Clock) * FMath::Square(Black());
}

double FArelaOpening::Black() const { return 1 - FMath::SmoothStep(Leaves, Leaves + kOut, Clock); }
