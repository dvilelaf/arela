#include "ArelaGameMode.h"
#include "ArelaSky.h"
#include "ArelaText.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHeavensTest, "Arela.Sky.Heavens",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

namespace {
double Height(const arela::Vec3 &V) { return FMath::RadiansToDegrees(FMath::Asin(V.z)); }
double Azimuth(const arela::Vec3 &V) {
    return FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(V.x, V.y)) + 360, 360.0);
}
double Apart(const arela::Vec3 &A, const arela::Vec3 &B) {
    return FMath::RadiansToDegrees(FMath::Acos(A.x * B.x + A.y * B.y + A.z * B.z));
}
} // namespace

bool FHeavensTest::RunTest(const FString &) {
    using namespace Heavens;
    // Midsummer: the highest sun of the year is 90 - 43.75 + 23.44 degrees, due south, and with
    // summer time it comes at 14:33.
    const FBodies Noon = At(Day(2027, 6, 21, 14.56));
    TestNearlyEqual("height at midsummer noon", Height(Noon.Sun), 69.69, 0.1);
    TestNearlyEqual("azimuth at midsummer noon", Azimuth(Noon.Sun), 180.0, 1.5);
    // Equinox: it rises due east and sets due west.
    double Set = 16;
    while (Height(At(Day(2027, 3, 20, Set)).Sun) > 0)
        Set += 0.01;
    TestNearlyEqual("azimuth of the equinox sunset", Azimuth(At(Day(2027, 3, 20, Set)).Sun), 270.0,
                    0.7);
    // Late April: the sun sets towards 285-290 and lights the wall.
    Set = 18;
    while (Height(At(Day(2027, 4, 21, Set)).Sun) > 0)
        Set += 0.01;
    TestNearlyEqual("azimuth of the April sunset", Azimuth(At(Day(2027, 4, 21, Set)).Sun), 286.5,
                    1.5);
    TestNearlyEqual("time of the April sunset", Set, 21.2, 0.15);

    // The total eclipse seen from this very coast on 12 August 2026, at 20:28.
    const FBodies Eclipse = At(Day(2026, 8, 12, 20.47));
    TestTrue("the moon covers the sun", Apart(Eclipse.Sun, Eclipse.Moon) < 0.4);
    TestTrue("new moon", Eclipse.MoonLit < 0.001);
    // Full moon of 20 April 2027, at 22:27 UT.
    const FBodies Full = At(Day(2027, 4, 21, 0.45));
    TestTrue("full moon", Full.MoonLit > 0.995);
    TestTrue("the full moon is up at midnight", Height(Full.Moon) > 20);
    // The north pole of the sky is as high as the latitude.
    TestNearlyEqual("height of the pole", Height(Full.EastZ), 43.75, 0.01);

    // Winter and summer time, on both sides of the last Sunday of March (28 in 2027).
    TestNearlyEqual("winter time",
                    Day(2027, 3, 27, 12) - FMath::FloorToDouble(Day(2027, 3, 27, 12)), 11 / 24.0,
                    1e-6);
    TestNearlyEqual("summer time",
                    Day(2027, 3, 28, 12) - FMath::FloorToDouble(Day(2027, 3, 28, 12)), 10 / 24.0,
                    1e-6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkyLookTest, "Arela.Sky.Weather",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FSkyLookTest::RunTest(const FString &) {
    using namespace arela;
    const FSkyLook Storm(weather::storm()), Clear(weather::clearing()), Fog(weather::fog()),
        Breeze(weather::nordes());
    TestTrue("the storm closes the sky", Storm.Cover > 0.9 && Storm.Overcast > 0.9);
    TestTrue("the nordes leaves it open", Breeze.Cover < 0.2 && Breeze.Overcast < 0.01);
    TestTrue("the storm lowers the clouds", Storm.Base < 750 && Clear.Base > 900);
    TestTrue("fog lies on the sea and has a top below the rim",
             Fog.Base < 1 && Fog.Thickness < 350);
    TestTrue("showers far away after the front", Clear.Showers > 0.05 && Clear.Showers < 0.2);
    // Nothing jumps on the way from one weather to another.
    FSkyLook Last = Clear;
    for (int32 I = 1; I <= 200; ++I) {
        const FSkyLook Next(AArelaSky::Between(weather::clearing(), weather::fog(), I / 200.0));
        if (FMath::Abs(Next.Base - Last.Base) > 60 || FMath::Abs(Next.Cover - Last.Cover) > 0.03)
            AddError(
                FString::Printf(TEXT("jump at %d: base %.0f to %.0f"), I, Last.Base, Next.Base));
        Last = Next;
    }
    // Nor does the sky while it changes: seen from the ground, a layer is never swapped for
    // another.
    const arela::Weather All[] = {weather::clearing(), weather::nordes(), weather::calm(),
                                  weather::fog(), weather::storm()};
    const auto Depth = [](const FSkyLook &L) { return 1 - FMath::Exp(-L.Dense * L.Thickness); };
    const auto Air = [](const FSkyLook &L) { return FMath::Exp(-1000 * (L.Haze + L.Mist)); };
    for (const arela::Weather &From : All)
        for (const arela::Weather &To : All) {
            const FSkyLook A(From), B(To);
            FSkyLook Before = A;
            for (int32 I = 1; I <= 420; ++I) { // 7 s
                const FSkyLook Now = FSkyLook::Between(A, B, I / 420.0);
                if (FMath::Abs(Depth(Now) - Depth(Before)) > 0.03 ||
                    FMath::Abs(Air(Now) - Air(Before)) > 0.02 ||
                    FMath::Abs(Now.Overcast - Before.Overcast) > 0.01 ||
                    (FMath::Abs(Now.Base - Before.Base) > 5 && Depth(Now) > 0.02))
                    AddError(FString::Printf(TEXT("%.0f m to %.0f m of visibility: jump at %d"),
                                             From.visibility_m, To.visibility_m, I));
                // From one thick air to another it never clears on the way.
                if (Air(Now) < FMath::Min(Air(A), Air(B)) - 0.01 ||
                    Air(Now) > FMath::Max(Air(A), Air(B)) + 0.25)
                    AddError(FString::Printf(TEXT("%.0f m to %.0f m of visibility: %.2f at %d"),
                                             From.visibility_m, To.visibility_m, Air(Now), I));
                Before = Now;
            }
        }
    return true;
}

// An hour that passes is never a flash: the light changes at a bearable pace all day long.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkyHoursTest, "Arela.Sky.Hours",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FSkyHoursTest::RunTest(const FString &) {
    using namespace Heavens;
    for (const double Way : {1.0, -1.0}) {
        double Hour = 12, Left = 24 * Way, Seconds = 0;
        while (FMath::Abs(Left) > 1e-6 && Seconds < 100) {
            const double Now = Day(2027, 4, 21, 0) + Hour / 24;
            // Two hours asked for at a time, as a hurried player does.
            const double Pace = AArelaSky::Stride(Now, FMath::Clamp(Left, -2.0, 2.0), 1 / 60.0);
            const double Change = Light(At(Now + Pace / 24), 0).Bright - Light(At(Now), 0).Bright;
            if (FMath::Abs(Change) > 3.1 / 60)
                AddError(FString::Printf(TEXT("%.2f stops in a picture at %.2f h"), Change, Hour));
            Hour += Pace;
            Left -= Pace;
            Seconds += 1 / 60.0;
        }
        TestTrue("a whole day passes in less than 40 s", Seconds < 40);
    }
    // Hour by hour, from any minute, the names of a spring day come in order and none is skipped.
    for (double From = 0; From < 1; From += 0.1) {
        TArray<EWord> Names;
        for (double Hour = 2 + From; Hour < 25; ++Hour)
            if (const EWord Next = Heavens::Name(Day(2027, 4, 21, Hour));
                Names.IsEmpty() || Names.Last() != Next)
                Names.Add(Next);
        TestTrue("the names of the day",
                 Names == TArray<EWord>{EWord::Night, EWord::Sunrise, EWord::Morning, EWord::Midday,
                                        EWord::Afternoon, EWord::Sunset, EWord::Dusk,
                                        EWord::Night});
    }
    // From the afternoon until the moon rises the light only falls.
    double Last = 100;
    for (double Hour = 15; Hour < 22.7; Hour += 0.02) {
        const double Now = Light(At(Day(2027, 4, 21, Hour)), 0).Bright;
        if (Now > Last + 0.02)
            AddError(FString::Printf(TEXT("the light grows at %.2f h: %.2f"), Hour, Now - Last));
        Last = Now;
    }
    return true;
}

// Real keys on the running game.
//   -ArelaSkyShots=<folder>   also captures what is written, when the game draws
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkyKeysTest, "Arela.Sky.Keys",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FSkyKeysTest::RunTest(const FString &) {
    static AArelaSky *Sky;
    Sky = nullptr;
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaSky> It(Context.World()); It)
                Sky = *It;
    if (!TestNotNull("the game is running with a sky", Sky))
        return false;
    const auto Tap = [](FKey Key) {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
            Sky->GetWorld()->GetFirstPlayerController()->InputKey(
                FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key, Event,
                                   Event == IE_Pressed ? 1.f : 0.f, false, 0));
    };
    const auto Do = [](TFunction<void()> Action, float Delay) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
    };
    // The caption on the screen says what was asked for last.
    const auto Says = [this](EWord Word) {
        const AHUD *Hud = Sky->GetWorld()->GetFirstPlayerController()->GetHUD();
        const FString &Text = CastChecked<AArelaHud>(Hud)->GetCaption().GetText();
        TestTrue(*("the caption: " + Text), Text.StartsWith(ArelaText::Say(Word)));
    };
    static double Hour, Cloud;
    const auto Shot = [](const TCHAR *Name) {
        FString Folder;
        if (FApp::CanEverRender() &&
            FParse::Value(FCommandLine::Get(), TEXT("ArelaSkyShots="), Folder))
            FScreenshotRequest::RequestScreenshot(Folder / Name, true, false);
    };
    // The sun waits for the keys: the hour is exactly the one asked for.
    Do(
        [Tap] {
            Hour = Sky->GetHour();
            Tap(EKeys::Q);
        },
        0.1f);
    Do(
        [Says, Shot] {
            Says(EWord::Sunset);
            Shot(TEXT("caption_hour.png"));
        },
        1);
    Do(
        [this, Tap] {
            TestNearlyEqual("Q passes an hour", Sky->GetHour() - Hour, 1.0, 1e-6);
            Tap(EKeys::Gamepad_DPad_Down);
        },
        5);
    Do(
        [this, Tap] {
            TestNearlyEqual("D-pad down takes it back", Sky->GetHour() - Hour, 0.0, 1e-6);
            Cloud = Sky->GetWeather().cloud;
            Tap(EKeys::E);
        },
        5);
    Do(
        [this, Says, Shot] {
            const double Now = Sky->GetWeather().cloud;
            TestTrue("E changes the weather little by little",
                     Now < Cloud - 0.002 && Now > arela::weather::nordes().cloud + 0.002);
            Says(EWord::Nordes);
            Shot(TEXT("caption_weather.png"));
        },
        2);
    Do(
        [this, Tap] {
            TestEqual("and it is there in 7 s", Sky->GetWeather().cloud,
                      arela::weather::nordes().cloud);
            Tap(EKeys::Gamepad_DPad_Left);
        },
        6);
    Do([Says] { Says(EWord::Clearing); }, 1);
    Do(
        [this] {
            TestEqual("D-pad left goes back to the one before", Sky->GetWeather().cloud, Cloud);
            Sky->SetWeather(arela::weather::clearing(), 0);
        },
        7);
    return true;
}

#endif
