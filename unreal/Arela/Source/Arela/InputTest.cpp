#include "ArelaBird.h"
#include "ArelaWorld.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// Presses real keys on the player controller of the running game and looks at what reaches the
// bird.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputTest, "Arela.Input",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

namespace {

AArelaBird *GameBird() {
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                return *It;
    return nullptr;
}

void Send(FKey Key, float Amount) {
    auto *Player = CastChecked<APlayerController>(GameBird()->GetController());
    const FInputDeviceId Device = FInputDeviceId::CreateFromInternalId(0);
    if (Key.IsAxis1D())
        Player->InputKey(FInputKeyEventArgs(nullptr, Device, Key, Amount, 1 / 60.f, 1, 0));
    else
        Player->InputKey(FInputKeyEventArgs(
            nullptr, Device, Key, Amount > 0 ? IE_Pressed : IE_Released, Amount, false, 0));
}

} // namespace

bool FInputTest::RunTest(const FString &) {
    if (!TestNotNull("the game is running with a bird", GameBird()))
        return false;

    const auto Do = [](TFunction<void()> Action, float Delay = 0.4f) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
    };
    using K = EKeys;
    const auto In = [] { return GameBird()->GetInput(); };
    const auto Aiming = [] { return !GameBird()->UsesGamepad(); };

    static arela::Vec3 Before;

    // Each step checks the keys of the previous one, 0.4 s later, and presses the next ones.
    Do([] {
        Send(K::Gamepad_LeftX, 1);
        Send(K::Gamepad_LeftY, -0.7f);
    });
    Do([this, In, Aiming] {
        TestTrue("pad: stick right rolls right", In().roll > 0.5);
        TestTrue("pad: stick back climbs", In().pitch > 0.2);
        TestFalse("pad: no mouse aim", Aiming());
        Send(K::Gamepad_LeftX, 0);
        Send(K::Gamepad_LeftY, 0);
        Send(K::Gamepad_RightTriggerAxis, 0.5f);
        Send(K::Gamepad_LeftTriggerAxis, 1);
        Send(K::Gamepad_RightShoulder, 1);
        Send(K::Gamepad_LeftShoulder, 1);
    });
    Do([this, In] {
        TestEqual("pad: stick released", In().roll, 0.0);
        TestEqual("pad: RT flaps in proportion", In().flap, 0.5, 0.05);
        TestEqual("pad: LT folds", In().fold, 1.0, 0.05);
        TestTrue("pad: RB is acrobatics", In().acro);
        TestTrue("pad: LB brakes", In().brake);
        Send(K::Gamepad_RightTriggerAxis, 0);
        Send(K::Gamepad_LeftTriggerAxis, 0);
        Send(K::Gamepad_RightShoulder, 0);
        Send(K::Gamepad_LeftShoulder, 0);
        Send(K::Gamepad_FaceButton_Bottom, 1);
    });
    Do([this, In] {
        TestTrue("pad: A slows down to land", In().brake);
        Send(K::Gamepad_FaceButton_Bottom, 0);
        Send(K::Gamepad_FaceButton_Right, 1);
    });
    Do([this] {
        TestTrue("pad: B rewinds", GameBird()->bRewinding);
        Send(K::Gamepad_FaceButton_Right, 0);
        Before = GameBird()->GetState().pathForward;
        Send(K::MouseX, 300);
        Send(K::MouseY, 200);
    });
    Do([this, In, Aiming] {
        TestTrue("the mouse takes over", Aiming());
        // It may be there already, and rolling out.
        const arela::Vec3 &Now = GameBird()->GetState().pathForward;
        TestTrue("mouse to the right turns right", Now.x * Before.y - Now.y * Before.x > 0.1);
        TestTrue("mouse up climbs", In().pitch > 0.05);
        Send(K::W, 1);
        Send(K::S, 1);
        Send(K::A, 1);
        Send(K::SpaceBar, 1);
    });
    Do([this, In] {
        TestEqual("W flaps", In().flap, 1.0);
        TestTrue("S brakes", In().brake);
        TestEqual("A banks left", In().roll, -1.0);
        TestEqual("space folds", In().fold, 1.0);
        for (const FKey &Key : {K::W, K::S, K::A, K::SpaceBar})
            Send(Key, 0);
        Send(K::D, 1);
        Send(K::LeftShift, 1);
    });
    Do([this, In] {
        TestEqual("D banks right", In().roll, 1.0);
        TestTrue("shift is acrobatics", In().acro);
        Send(K::D, 0);
        Send(K::LeftShift, 0);
        Send(K::R, 1);
    });
    Do([this] {
        TestTrue("R rewinds", GameBird()->bRewinding);
        Send(K::R, 0);
        Send(K::RightMouseButton, 1);
        Send(K::MouseX, 400);
    });
    static double AimBefore;
    Do([this] {
        TestTrue("right click looks around", GameBird()->GetLook().X > 20);
        AimBefore = GameBird()->GetAimYaw();
        Send(K::MouseX, 400);
    });
    Do([this] {
        TestEqual("looking around does not steer", GameBird()->GetAimYaw(), AimBefore);
        Send(K::RightMouseButton, 0);
    });
    Do([this] {
        TestTrue("let go, it looks ahead again", FMath::Abs(GameBird()->GetLook().X) < 35);
        for (const float On : {1.f, 0.f})
            Send(K::MouseScrollDown, On);
    });
    Do([this] {
        TestEqual("the wheel moves the camera away", GameBird()->GetZoom(), 1.2, 0.01);
        for (const float On : {1.f, 0.f})
            Send(K::MouseScrollUp, On);
    });
    Do([this] {
        TestEqual("and back", GameBird()->GetZoom(), 1.0, 0.01);
        Send(K::SpaceBar, 1);
    });
    Do([this] {
        TestTrue("folding looks down", GameBird()->GetAimPitch() < -45);
        Send(K::SpaceBar, 0);
        Send(K::Gamepad_LeftX, -1);
    });
    Do([this, In, Aiming] {
        TestTrue("pad again: rolls left", In().roll < -0.5);
        TestFalse("pad again: no mouse aim", Aiming());
        Send(K::Gamepad_LeftX, 0);
    });

    // One key lands on the rim of O Limo and, pressed again, takes off.
    const auto Mode = [] { return GameBird()->GetState().mode; };
    Do([] {
        const auto &Relief = (*TActorIterator<AArelaWorld>(GameBird()->GetWorld()))->GetTerrain();
        GameBird()->StartAt({968, 541, Relief.height(968, 541) + 2.5}, 300, 10);
        Send(K::LeftMouseButton, 1);
    });
    Do(
        [this, Mode] {
            TestTrue("a click lands, and held it stays", Mode() == arela::BirdMode::Perched);
            Send(K::LeftMouseButton, 0);
        },
        4);
    Do([] { Send(K::LeftMouseButton, 1); });
    Do(
        [this, Mode] {
            TestTrue("a click again takes off", Mode() == arela::BirdMode::Flying);
            Send(K::LeftMouseButton, 0);
        },
        3);

    // Out of the water, with the fold key still down, the look comes up level.
    static bool bWet;
    static double Since;
    Do([] {
        Send(K::MouseX, 1);
        GameBird()->StartAt({968, 2000, 45}, 0, 14);
        Send(K::SpaceBar, 1);
        bWet = false;
        Since = FPlatformTime::Seconds();
    });
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([Mode] {
        bWet |= Mode() == arela::BirdMode::Underwater;
        return (bWet && Mode() == arela::BirdMode::Flying) || FPlatformTime::Seconds() - Since > 15;
    }));
    Do(
        [this] {
            TestTrue("it has been under water", bWet);
            TestTrue("and then looks level", FMath::Abs(GameBird()->GetAimPitch()) < 10);
            Send(K::SpaceBar, 0);
        },
        1.5f);
    return true;
}
#endif
