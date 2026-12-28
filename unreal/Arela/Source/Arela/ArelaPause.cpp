#include "ArelaPause.h"

#include "Algo/AnyOf.h"
#include "ArelaArrival.h"
#include "ArelaBird.h"
#include "ArelaMap.h"
#include "ArelaText.h"
#include "Fonts/CompositeFont.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace {

// Sizes are for a screen 1080 high; Unreal scales them.
constexpr float kLeft = 230, kFadeIn = 0.35f, kFadeOut = 0.25f, kPageFade = 0.22f; // s

TSharedRef<STextBlock> Line(const FText &Text, float Size, int32 Spacing, float Ink) {
    return SNew(STextBlock)
        .Text(Text)
        .Font(SArelaPause::Letter(Size, Spacing))
        .ColorAndOpacity(FLinearColor(1, 1, 1, Ink))
        .ShadowOffset(FVector2D(0, 1))
        .ShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.35f * Ink));
}

float Ease(float V) { return FMath::SmoothStep(0.f, 1.f, V); }

} // namespace

FSlateFontInfo SArelaPause::Letter(float Size, int32 Spacing) {
    static const TSharedRef<const FCompositeFont> Font = MakeShared<FStandaloneCompositeFont>(
        NAME_None, FPaths::ProjectContentDir() / TEXT("Fonts/ArelaSans-Light.ttf"),
        EFontHinting::None, EFontLoadingPolicy::LazyLoad);
    FSlateFontInfo Info(Font, Size);
    Info.LetterSpacing = Spacing;
    return Info;
}

void SArelaPause::Construct(const FArguments &Args) {
    bPad = Args._bPad;
    Kind = Args._Kind;
    Where = Args._Where;
    OnGo = Args._OnGo;
    OnBird = Args._OnBird;
    OnResume = Args._OnResume;
    OnFadedOut = Args._OnFadedOut;
    // clang-format off
    ChildSlot[
        SNew(SOverlay)
        + SOverlay::Slot()[
            SNew(SBackgroundBlur)
            .BlurStrength_Lambda([this] { return 9 * Ease(Shown); })
        ]
        + SOverlay::Slot()[
            SNew(SImage)
            .Image(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .ColorAndOpacity_Lambda([this] { return FLinearColor(0.004f, 0.009f, 0.014f, 0.5f * Ease(Shown)); })
        ]
        + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(kLeft, 0, 0, 0)[
            SAssignNew(Middle, SBox)
        ]
    ];
    // clang-format on
    Middle->SetRenderOpacity(0);
    Open(EPage::Main);
}

void SArelaPause::Open(EPage Next) {
    using ArelaText::Say;
    // Back from a page, its word is still the chosen one.
    Chosen = Next == EPage::Main ? int32(Page)
             : Next == EPage::Places
                 ? ArelaMap::Nearest(Arrivals(), ArelaMap::At({Where.X, Where.Y, 0}))
             : Next == EPage::Birds    ? Kind
             : Next == EPage::Language ? int32(ArelaText::GetLanguage())
                                       : 0;
    Page = Next;
    PageShown = 0;
    switch (Page) {
    case EPage::Main:
        Middle->SetContent(Words({Say(EWord::Resume), Say(EWord::GoTo), Say(EWord::Bird),
                                  Say(EWord::Controls), Say(EWord::Language), Say(EWord::Quit)}));
        break;
    case EPage::Places:
        Middle->SetContent(Places());
        break;
    case EPage::Birds: {
        TArray<FString> All;
        for (int32 I = 0; I < arela::Kinds; ++I)
            All.Add(UTF8_TO_TCHAR(arela::species(arela::Kind(I)).name));
        Middle->SetContent(WithBack(
            Words(All, 40, {Say(EWord::NorIs), Say(EWord::RaiIs), Say(EWord::BrisIs)}), All.Num()));
        break;
    }
    case EPage::Controls:
        Middle->SetContent(WithBack(Controls(), 0));
        break;
    case EPage::Language: {
        TArray<FString> All;
        for (int32 I = 0; I < int32(ELanguage::Count); ++I) // each in its own
            All.Add(ArelaText::In(ELanguage(I), EWord::Itself));
        Middle->SetContent(WithBack(Words(All), All.Num()));
        break;
    }
    case EPage::Leave:
        Middle->SetContent(Words({Say(EWord::Stay), Say(EWord::QuitGame)}));
        break;
    }
}

TSharedRef<SWidget> SArelaPause::Words(const TArray<FString> &All, float Size,
                                       const TArray<FString> &Notes, int32 First) {
    Glow.Init(0, First + All.Num());
    Glow[Chosen] = 1;
    const TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
    for (int32 I = First; I < Glow.Num(); ++I) {
        const TSharedRef<STextBlock> Word = Line(FText::FromString(All[I - First]), Size, 60, 1);
        const auto Indent = TAttribute<FMargin>::CreateLambda(
            [this, I] { return FMargin(Glow.IsValidIndex(I) ? 26 * Ease(Glow[I]) : 0, 0, 60, 0); });
        Word->SetColorAndOpacity(TAttribute<FSlateColor>::CreateLambda([this, I] {
            return FSlateColor(
                FLinearColor(1, 1, 1, Glow.IsValidIndex(I) ? 0.62f + 0.38f * Glow[I] : 0));
        }));
        const TSharedRef<SVerticalBox> Beside = SNew(SVerticalBox);
        Beside->AddSlot().AutoHeight()[Word];
        if (Notes.IsValidIndex(I))
            Beside->AddSlot().AutoHeight().Padding(
                0, 6, 0, 0)[Line(FText::FromString(Notes[I]), 21, 30, 0.78f)];
        // clang-format off
        Column->AddSlot().AutoHeight()[
            SNew(SButton)
            .ButtonStyle(FCoreStyle::Get(), "NoBorder")
            .IsFocusable(false)
            .ContentPadding(FMargin(0, 0.525f * Size))
            .OnHovered_Lambda([this, I] { if (!bPad) Chosen = I; })
            .OnClicked_Lambda([this, I] { Chosen = I; Accept(); return FReply::Handled(); })
            [
                SNew(SHorizontalBox)
                // A short horizon grows beside the chosen one.
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[
                    SNew(SBox)
                    .HeightOverride(1.5f)
                    .WidthOverride_Lambda([this, I] { return Glow.IsValidIndex(I) ? 54 * Ease(Glow[I]) : 0; })
                    [ SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")) ]
                ]
                + SHorizontalBox::Slot().AutoWidth().Padding(Indent)[ Beside ]
            ]
        ];
        // clang-format on
    }
    return Column;
}

TSharedRef<SWidget> SArelaPause::BackWord(int32 Others) {
    return Words({ArelaText::Say(EWord::Back)}, 27, {}, Others);
}

TSharedRef<SWidget> SArelaPause::WithBack(const TSharedRef<SWidget> &Above, int32 Others) {
    // clang-format off
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[ Above ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 40, 0, 0)[ BackWord(Others) ];
    // clang-format on
}

TSharedRef<SWidget> SArelaPause::Places() {
    // clang-format off
    return SNew(SOverlay)
        + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom)[
            BackWord(Arrivals().Num())
        ]
        + SOverlay::Slot().Padding(340, 0, 0, 0)[
            SAssignNew(Map, SArelaMap, Glow)
            .Font(Letter(18, 30))
            .Bird(Where)
            .OnHovered_Lambda([this](int32 I) { if (!bPad) Chosen = I; })
            .OnClicked_Lambda([this](int32 I) { Chosen = I; Accept(); })
        ];
    // clang-format on
}

TSharedRef<SWidget> SArelaPause::Controls() {
    const TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
    for (const TPair<FString, FString> &Row : AArelaBird::Controls(bPad)) {
        // clang-format off
        Column->AddSlot().AutoHeight().Padding(0, 10)[
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth()[
                SNew(SBox).WidthOverride(430)[ Line(FText::FromString(Row.Key), 23, 30, 0.78f) ]
            ]
            + SHorizontalBox::Slot().AutoWidth()[ Line(FText::FromString(Row.Value), 23, 30, 1) ]
        ];
        // clang-format on
    }
    return Column;
}

void SArelaPause::Tick(const FGeometry &, double, float Seconds) {
    Seconds = FMath::Min(Seconds, 0.05f);
    Shown = FMath::Clamp(Shown + (bClosing ? -Seconds / kFadeOut : Seconds / kFadeIn), 0.f, 1.f);
    PageShown = FMath::Min(PageShown + Seconds / kPageFade, 1.f);
    Middle->SetRenderOpacity(Ease(Shown) * Ease(PageShown));
    for (int32 I = 0; I < Glow.Num(); ++I)
        Glow[I] += ((I == Chosen ? 1.f : 0.f) - Glow[I]) * (1 - FMath::Exp(-Seconds / 0.07f));
    if (bClosing && Shown == 0)
        OnFadedOut.ExecuteIfBound(); // the last thing: it lets go of this
}

void SArelaPause::Use(bool bNowPad) {
    if (bPad == bNowPad)
        return;
    bPad = bNowPad;
    if (Page == EPage::Controls)
        Open(Page);
}

void SArelaPause::Move(int32 X, int32 Y) {
    if (Page != EPage::Places) {
        Chosen = (Chosen + Y + Glow.Num()) % Glow.Num();
        return;
    }
    // On the map, "back" lies to the left of everything.
    const int32 Return = Arrivals().Num();
    if (Chosen == Return) {
        if (X > 0 || Y < 0)
            Chosen = Left;
        return;
    }
    const int32 Next = ArelaMap::Next(Arrivals(), Chosen, X, Y);
    if (Next < 0 && X < 0) {
        Left = Chosen;
        Chosen = Return;
    } else if (Next >= 0)
        Chosen = Next;
}

void SArelaPause::Accept() {
    if (bClosing)
        return;
    switch (Page) {
    case EPage::Main:
        Chosen == 0 ? Back() : Open(EPage(Chosen));
        break;
    case EPage::Places:
        if (Chosen == Arrivals().Num()) {
            Open(EPage::Main);
            break;
        }
        Close();
        OnGo.ExecuteIfBound(Chosen);
        break;
    case EPage::Birds:
        if (Chosen == arela::Kinds) {
            Open(EPage::Main);
            break;
        }
        Close();
        OnBird.ExecuteIfBound(Chosen);
        break;
    case EPage::Controls:
        Open(EPage::Main);
        break;
    case EPage::Language: // the menu comes back in it
        if (Chosen < int32(ELanguage::Count))
            ArelaText::SetLanguage(ELanguage(Chosen));
        Open(EPage::Main);
        break;
    case EPage::Leave:
        Chosen == 0 ? Open(EPage::Main) : FPlatformMisc::RequestExit(false);
        break;
    }
}

void SArelaPause::Back() {
    if (bClosing)
        return;
    if (Page != EPage::Main) {
        Open(EPage::Main);
        return;
    }
    Close();
    OnResume.ExecuteIfBound();
}

void SArelaPause::Close() {
    bClosing = true;
    SetVisibility(EVisibility::HitTestInvisible);
}

FReply SArelaPause::OnKeyDown(const FGeometry &Geometry, const FKeyEvent &Event) {
    const FKey Key = Event.GetKey();
    Use(Key.IsGamepadKey());
    const auto Is = [&Key](std::initializer_list<FKey> All) {
        return Algo::AnyOf(All, [&Key](const FKey &K) { return K == Key; });
    };
    if (Is({EKeys::W}))
        Move(0, -1);
    else if (Is({EKeys::S}))
        Move(0, 1);
    else if (Is({EKeys::A}))
        Move(-1, 0);
    else if (Is({EKeys::D}))
        Move(1, 0);
    else if (Event.IsRepeat() || bClosing)
        return SCompoundWidget::OnKeyDown(Geometry, Event);
    else if (Is({EKeys::Escape, EKeys::Gamepad_Special_Right, EKeys::Gamepad_FaceButton_Right}))
        Back();
    else if (Is({EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom}))
        Accept();
    else
        return SCompoundWidget::OnKeyDown(Geometry, Event); // the arrows, as navigation
    return FReply::Handled();
}

FNavigationReply SArelaPause::OnNavigation(const FGeometry &, const FNavigationEvent &Event) {
    Use(Event.GetNavigationGenesis() == ENavigationGenesis::Controller);
    if (Event.GetNavigationType() == EUINavigation::Up)
        Move(0, -1);
    else if (Event.GetNavigationType() == EUINavigation::Down)
        Move(0, 1);
    else if (Event.GetNavigationType() == EUINavigation::Left)
        Move(-1, 0);
    else if (Event.GetNavigationType() == EUINavigation::Right)
        Move(1, 0);
    return FNavigationReply::Stop();
}

// The mouse beside the words does nothing, and leaves the keys working.
FReply SArelaPause::OnMouseButtonDown(const FGeometry &, const FPointerEvent &) {
    return FReply::Handled().SetUserFocus(AsShared());
}

FReply SArelaPause::OnMouseMove(const FGeometry &, const FPointerEvent &Event) {
    if (Event.GetCursorDelta().Size() > 1)
        Use(false);
    return FReply::Unhandled();
}

FCursorReply SArelaPause::OnCursorQuery(const FGeometry &, const FPointerEvent &) const {
    return FCursorReply::Cursor(bPad || bClosing ? EMouseCursor::None : EMouseCursor::Default);
}
