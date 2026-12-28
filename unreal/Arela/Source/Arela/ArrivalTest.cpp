#include "ArelaArrival.h"
#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaMap.h"
#include "ArelaPause.h"
#include "ArelaSky.h"
#include "ArelaWorld.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace {

AArelaBird *FlyingBird() {
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                return *It;
    return nullptr;
}

// Which way to press to go from one place of the map to another.
TArray<FIntPoint> Moves(int32 From, int32 To) {
    TMap<int32, TArray<FIntPoint>> Ways = {{From, {}}};
    TArray<int32> Line = {From};
    for (int32 I = 0; I < Line.Num() && !Ways.Contains(To); ++I)
        for (const FIntPoint Way : {FIntPoint(-1, 0), {1, 0}, {0, -1}, {0, 1}})
            if (const int32 Next = ArelaMap::Next(Arrivals(), Line[I], Way.X, Way.Y);
                Next >= 0 && !Ways.Contains(Next)) {
                TArray<FIntPoint> Path = Ways[Line[I]];
                Path.Add(Way);
                Ways.Add(Next, Path);
                Line.Add(Next);
            }
    return Ways.FindRef(To);
}

} // namespace

// Over the relief of the game: from each place the bird flies on by itself without coming near
// anything, and has before it what it came to see.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArrivalViewTest, "Arela.Arrivals.View",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FArrivalViewTest::RunTest(const FString &) {
    if (!TestNotNull("the game is running with a bird", FlyingBird()))
        return false;
    const AArelaWorld &World = **TActorIterator<AArelaWorld>(FlyingBird()->GetWorld());
    const arela::Terrain &Relief = World.GetTerrain();
    TestTrue("ten places", Arrivals().Num() >= 10);
    for (const FArrival &To : Arrivals()) {
        if (&To == &Arrivals()[0]) // it stands on its rail
            continue;
        const arela::Vec3 Way = To.Sight - To.At;
        const double Far = FMath::Sqrt(Way.x * Way.x + Way.y * Way.y);
        const double Aside = FMath::FindDeltaAngleDegrees(
            To.Azimuth, FMath::RadiansToDegrees(FMath::Atan2(Way.x, Way.y)));
        const double Down = FMath::RadiansToDegrees(FMath::Atan2(-Way.z, Far));
        TestTrue(*FString::Printf(TEXT("%s: in the picture (%.0f aside, %.0f down, at %.0f m)"),
                                  To.Name, Aside, Down, Far),
                 FMath::Abs(Aside) < 15 && Down > -3 && Down < 20 && Far > 500 && Far < 1800);
        for (double D = 20; D < Far - 120; D += 5) {
            const arela::Vec3 P = To.At + Way * (D / Far);
            if (Relief.height(P.x, P.y) > P.z) {
                AddError(FString::Printf(TEXT("%s: hidden at %.0f m"), To.Name, D));
                break;
            }
        }

        arela::Flight Flight;
        const arela::Vec3 Ahead = Frame::ToCore(Frame::Compass(To.Azimuth, 0).Vector() * 100);
        Flight.reset(To.At, Ahead * Flight.params.cruiseSpeed);
        double Nearest = 1e9;
        for (int32 I = 0; I < 6 / arela::Flight::dt; ++I) {
            Flight.step(arela::steerToward(Flight.state(), Ahead, Flight.params), Relief,
                        World.GetWind(), World.GetSea(), I * arela::Flight::dt);
            const arela::Vec3 &P = Flight.state().pos;
            for (int32 A = 0; A < 8; ++A) {
                const double Turn = A * UE_DOUBLE_PI / 4;
                const double Ground =
                    Relief.height(P.x + 60 * FMath::Sin(Turn), P.y + 60 * FMath::Cos(Turn));
                Nearest = FMath::Min(Nearest, P.z - FMath::Max(Ground, 0.0));
            }
        }
        TestTrue(
            *FString::Printf(TEXT("%s: nothing near in six seconds (%.0f m)"), To.Name, Nearest),
            Nearest > 40);
    }
    return true;
}

// The journey itself, from the pause and with real keys.
//   -ArelaArrivalShots=<folder>   also captures the page, the way and every arrival
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArrivalTest, "Arela.Arrivals.Journey",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FArrivalTest::RunTest(const FString &) {
    static AArelaBird *Bird;
    static AArelaHud *Hud;
    static AArelaSky *Sky;
    static APlayerController *Player;
    static double Hour, Cloud;
    Bird = FlyingBird();
    if (!TestNotNull("the game is running with a bird", Bird))
        return false;
    Player = CastChecked<APlayerController>(Bird->GetController());
    Hud = CastChecked<AArelaHud>(Player->GetHUD());
    Sky = *TActorIterator<AArelaSky>(Bird->GetWorld());

    const auto Do = [](TFunction<void()> Action, float Delay) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
    };
    const auto Fly = [](FKey Key, EInputEvent Event) {
        Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key,
                                            Event, Event == IE_Pressed ? 1.f : 0.f, false, 0));
    };
    const auto Press = [](FKey Key) {
        Hud->GetPause()->OnKeyDown(FGeometry(),
                                   FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
    };
    const auto Shot = [](const FString &Name) {
        FString Folder;
        if (FApp::CanEverRender() &&
            FParse::Value(FCommandLine::Get(), TEXT("ArelaArrivalShots="), Folder))
            FScreenshotRequest::RequestScreenshot(Folder / Name + TEXT(".png"), true, false);
    };
    const auto Away = [](const FArrival &To) {
        return arela::length(Bird->GetState().pos - To.At);
    };

    for (int32 I = 0; I < Arrivals().Num(); ++I) {
        const bool bPad = I % 2 == 1;
        Do(
            [Fly, bPad] {
                Hour = Sky->GetHour();
                Cloud = Sky->GetWeather().cloud;
                const FKey Key = bPad ? EKeys::Gamepad_Special_Right : EKeys::Escape;
                Fly(Key, IE_Pressed);
                Fly(Key, IE_Released);
            },
            I == 0 && FApp::CanEverRender() ? 12 : 1);
        Do(
            [this, Press, bPad] {
                const FKey Yes = bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter;
                Press(EKeys::S);
                Press(Yes);
                TestTrue("the places are the second word",
                         Hud->GetPause()->GetPage() == SArelaPause::EPage::Places);
            },
            0.6f);
        Do(
            [this, Press, Shot, I, bPad] {
                for (const FIntPoint Way : Moves(Hud->GetPause()->GetChosen(), I))
                    Press(Way.X < 0   ? EKeys::A
                          : Way.X > 0 ? EKeys::D
                          : Way.Y < 0 ? EKeys::W
                                      : EKeys::S);
                TestEqual("over the map to it", Hud->GetPause()->GetChosen(), I);
                if (I == 0)
                    Shot(TEXT("sitios"));
                if (I > 0)
                    Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
            },
            0.6f);
        if (I == 0)
            Do([Press] { Press(EKeys::Enter); }, 0.4f);
        Do(
            [this] {
                TestTrue("the world goes on and the picture goes away",
                         !Player->IsPaused() && Hud->IsTravelling());
                for (int32 K = 0; K < 100 && Hud->GetPause(); ++K) { // without a screen it stays
                    const auto Old = Hud->GetPause();
                    Old->Tick(FGeometry(), 0, 1);
                }
            },
            0.35f);
        if (I == 7)
            Do([Shot] { Shot(TEXT("camino")); }, 0.f);
        Do(
            [this, Away, Fly, Shot, I] {
                const FArrival &To = Arrivals()[I];
                TestTrue(*FString::Printf(TEXT("%s: there, before it is seen (%.1f m)"), To.Name,
                                          Away(To)),
                         Bird->bWaiting && Away(To) < 1);
                Fly(EKeys::R, IE_Pressed); // the rewind finds nothing behind
                if (I == 7)
                    Shot(TEXT("ceo"));
            },
            1.3f);
        Do(
            [this, Away, Fly, I] {
                const FArrival &To = Arrivals()[I];
                TestTrue("it does not go back over the jump", Away(To) < 60);
                Fly(EKeys::R, IE_Released);
            },
            1.7f);
        Do(
            [this, Shot, Away, I] {
                const FArrival &To = Arrivals()[I];
                const arela::BirdState &S = Bird->GetState();
                TestFalse("the journey is over", Hud->IsTravelling() || Bird->bWaiting);
                TestTrue(*FString::Printf(TEXT("%s: at %.0f m/s, %.0f m on"), To.Name, S.airspeed,
                                          Away(To)),
                         I == 0 ? S.mode == arela::BirdMode::Perched
                                : S.mode == arela::BirdMode::Flying && S.airspeed > 20 &&
                                      Away(To) < 150);
                TestNearlyEqual("the hour is the same", Sky->GetHour(), Hour, 1e-6);
                TestEqual("and the weather", Sky->GetWeather().cloud, Cloud);
                Shot(FString::Printf(TEXT("%02d"), I));
            },
            1.6f);
        Do([Fly] { Fly(EKeys::R, IE_Pressed); }, 0.5f);
        Do(
            [this, Away, Fly, I] {
                TestTrue("rewound for long, it stops where it came to", Away(Arrivals()[I]) < 12);
                Fly(EKeys::R, IE_Released);
            },
            2.5f);
    }
    Do([] { AArelaGameMode::PlaceAtStart(*Bird); }, 0); // for the tests that follow
    return true;
}

#endif
