#include "ArelaCaption.h"
#include "ArelaText.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "arela/names.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptionTest, "Arela.Text.Caption",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FCaptionTest::RunTest(const FString &) {
    FArelaCaption Caption;
    const auto Pass = [&Caption](double Seconds) {
        for (int32 I = FMath::RoundToInt32(Seconds * 60); I > 0; --I)
            Caption.Pass(1 / 60.0);
    };
    Caption.Say(TEXT("Solpor"));
    Caption.Pass(1 / 60.0);
    TestTrue("it comes softly", Caption.GetInk() < 0.1);
    Pass(1);
    TestEqual("to be read", Caption.GetInk(), 1.0);
    TestTrue("the names of the coast leave it room", Caption.GetHalfWidth() > 0.03);
    Caption.Say(TEXT("Noite"));
    Caption.Pass(1 / 60.0);
    TestTrue("the next takes its place, without a blink",
             Caption.GetText() == TEXT("Noite") && Caption.GetInk() == 1);
    Pass(3.3);
    TestEqual("for its own three seconds and a half", Caption.GetInk(), 1.0);
    Pass(0.6);
    TestTrue("it goes softly", Caption.GetInk() > 0.1 && Caption.GetInk() < 0.9);
    Pass(1);
    TestTrue("and nothing is left",
             Caption.GetText().IsEmpty() && Caption.GetInk() == 0 && Caption.GetHalfWidth() == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWordsTest, "Arela.Text.Words",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FWordsTest::RunTest(const FString &) {
    const FFontData Font(FPaths::ProjectContentDir() / TEXT("Fonts/ArelaSans-Light.ttf"),
                         EFontHinting::None, EFontLoadingPolicy::LazyLoad);
    const TSharedRef<FSlateFontCache> Cache =
        FSlateApplication::Get().GetRenderer()->GetFontCache();
    const auto Written = [&](const FString &Text) {
        for (const TCHAR C : Text)
            if (!Cache->CanLoadCodepoint(Font, C))
                AddError(FString::Printf(TEXT("the font has no %c, in %s"), C, *Text));
    };
    for (int32 L = 0; L < int32(ELanguage::Count); ++L)
        for (int32 W = 0; W < int32(EWord::Count); ++W) {
            const FString &Text = ArelaText::In(ELanguage(L), EWord(W));
            TestFalse(*FString::Printf(TEXT("word %d in language %d"), W, L),
                      Text.TrimStartAndEnd().IsEmpty());
            Written(Text);
        }
    for (const arela::Place &Place : arela::places())
        Written(UTF8_TO_TCHAR(Place.name));

    using ArelaText::Closest;
    TestTrue("Galician", Closest(TEXT("gl_ES")) == ELanguage::Galician);
    TestTrue("Spanish, of anywhere", Closest(TEXT("es")) == ELanguage::Spanish &&
                                         Closest(TEXT("es-MX")) == ELanguage::Spanish);
    TestTrue("English for the rest", Closest(TEXT("en_GB")) == ELanguage::English &&
                                         Closest(TEXT("fr_FR")) == ELanguage::English &&
                                         Closest(TEXT("est")) == ELanguage::English &&
                                         Closest(TEXT("C")) == ELanguage::English);
    return true;
}

#endif
