#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaOpening.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "arela/lighthouse.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpeningTest, "Arela.Opening",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FOpeningTest::RunTest(const FString &) {
    constexpr double Step = 1 / 60.0;
    // When the bird is free, if the game is ready at one time and a key is pressed at another. On
    // the way nothing jumps, and logo and word are never together.
    const auto Free = [this](double Ready, double Key) {
        FArelaOpening Opening;
        double Freed = 0, Logo = 0, Word = 0, Black = 1, Most = 0;
        for (double Now = Step; Now < 60 && !Opening.IsOver(); Now += Step) {
            Opening.Advance(Step);
            if (Now >= Ready)
                Opening.Update(true, FMath::Abs(Now - Key) < Step / 2 + 1e-9);
            if (FMath::Max3(FMath::Abs(Opening.LogoInk() - Logo),
                            FMath::Abs(Opening.WordInk() - Word),
                            FMath::Abs(Opening.Black() - Black)) > 0.05)
                AddError(
                    FString::Printf(TEXT("ready %.1f, key %.1f: jump at %.2f s"), Ready, Key, Now));
            Logo = Opening.LogoInk(), Word = Opening.WordInk(), Black = Opening.Black();
            Most = FMath::Max(Most, FMath::Min(Logo, Word));
            if (Freed == 0 && Opening.GivesWay())
                Freed = Now;
        }
        TestTrue("logo and word are never together", Most <= 0);
        TestTrue("it ends", Opening.IsOver());
        return Freed;
    };
    TestNearlyEqual("a slow start waits for nothing but the light", Free(9, -1), 10.4, 0.05);
    TestNearlyEqual("a fast one still shows both", Free(0.5, -1), 5.4, 0.05);
    TestNearlyEqual("a key leaves the logo", Free(0.5, 1.5), 2.2, 0.05);
    TestNearlyEqual("and the word", Free(3.5, 4.5), 4.5, 0.05);
    // A long picture while loading does not swallow the logo.
    FArelaOpening Opening;
    Opening.Advance(4);
    TestTrue("hitches do not count", Opening.LogoInk() < 0.1 && Opening.Black() == 1);
    return true;
}

// The first picture, in the game and with real keys: its way is tried in core/tests.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFirstPictureTest, "Arela.Opening.Camera",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FFirstPictureTest::RunTest(const FString &) {
    static AArelaBird *Bird;
    static arela::Vec3 End;
    Bird = nullptr;
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                Bird = *It;
    if (!TestNotNull("the game is running with a bird", Bird))
        return false;
    const auto Do = [](TFunction<void()> Action, float Delay) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
    };
    const auto Send = [](FKey Key, EInputEvent Event) {
        CastChecked<APlayerController>(Bird->GetController())
            ->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key,
                                          Event, Event == IE_Pressed ? 1.f : 0.f, false, 0));
    };
    const auto Lens = [] {
        return Frame::ToCore(
            Bird->FindComponentByClass<UCameraComponent>()->GetComponentLocation());
    };
    const auto Stands = [] { return Bird->GetState().mode == arela::BirdMode::Perched; };
    const auto Away = [Lens] { return arela::length(Lens() - Bird->GetState().pos); };

    Do([] { Bird->StartPerched(arela::RobaleiraPerch, 20); }, 0);
    Do(
        [Lens] { // where the camera stays without it
            End = Lens();
            Bird->Open();
        },
        5);
    Do(
        [this, Send, Away] {
            TestTrue("it begins far away", Bird->IsOpening() && Away() > 100);
            Send(EKeys::W, IE_Pressed);
            Send(EKeys::Escape, IE_Pressed);
            Send(EKeys::Escape, IE_Released);
        },
        1);
    Do(
        [this, Lens, Stands] {
            TestFalse("a key hurries it", Bird->IsOpening());
            TestTrue("to the camera of the game", arela::length(Lens() - End) < 0.02);
            TestTrue("and nothing else: no wing beat", Stands() && Bird->GetInput().flap == 0);
            TestFalse("nor pause", Bird->GetWorld()->IsPaused());
        },
        float(arela::Opening::Hurry) + 0.6f);
    Do([Send] { Send(EKeys::W, IE_Released); }, 0);
    Do([Send] { Send(EKeys::W, IE_Pressed); }, 0.3f);
    Do(
        [this, Send, Stands] {
            TestFalse("pressed again it takes off", Stands());
            Send(EKeys::W, IE_Released);
            AArelaGameMode::PlaceAtStart(*Bird); // for the tests that follow
        },
        2);
    return true;
}

#endif
