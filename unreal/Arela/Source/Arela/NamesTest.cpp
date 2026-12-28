#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaPause.h"
#include "ArelaText.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

// The names of the coast with real keys.
//   -ArelaNamesShots=<folder>   also captures them, when the game draws. Start it where some are in
//                               sight: -ArelaStart=-12750,-9500,20
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNamesTest, "Arela.Names",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FNamesTest::RunTest(const FString &) {
    static AArelaBird *Bird;
    static AArelaHud *Hud;
    static APlayerController *Player;
    Bird = nullptr;
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                Bird = *It;
    if (!TestNotNull("the game is running with a bird", Bird))
        return false;
    Player = CastChecked<APlayerController>(Bird->GetController());
    Hud = CastChecked<AArelaHud>(Player->GetHUD());

    const auto Do = [](TFunction<void()> Action, float Delay = 2) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
    };
    const auto Tap = [](FKey Key) {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
            Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0),
                                                Key, Event, Event == IE_Pressed ? 1.f : 0.f, false,
                                                0));
    };
    const auto Shot = [](const TCHAR *Name) {
        FString Folder;
        if (FApp::CanEverRender() &&
            FParse::Value(FCommandLine::Get(), TEXT("ArelaNamesShots="), Folder))
            FScreenshotRequest::RequestScreenshot(Folder / Name, true, false);
    };

    Do(
        [this, Tap] {
            TestFalse("nothing is written until it is asked for", Hud->ShowsNames());
            TestEqual("nor on the screen", Hud->GetNames().Num(), 0);
            Tap(EKeys::N);
        },
        FApp::CanEverRender() ? 12 : 1);
    Do([this, Shot] {
        TestTrue("N shows the names", Hud->ShowsNames());
        if (FApp::CanEverRender())
            TestTrue("and they are drawn", Hud->GetNames().Num() > 0);
        Shot(TEXT("nomes.png"));
    });
    // The pause goes away as it is drawn: without a picture it would stay.
    if (FApp::CanEverRender()) {
        Do([Tap] { Tap(EKeys::Escape); });
        Do([this, Shot] {
            TestTrue("the pause opens", Hud->GetPause().IsValid());
            TestEqual("and the names make way for it", Hud->GetNames().Num(), 0);
            Shot(TEXT("pausa.png"));
        });
        Do([] {
            Hud->GetPause()->OnKeyDown(
                FGeometry(), FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
        });
    }
    Do([this, Tap] {
        TestTrue("they are still asked for", Hud->ShowsNames());
        if (FApp::CanEverRender())
            TestTrue("and come back", Hud->GetNames().Num() > 0);
        Tap(EKeys::Gamepad_Special_Left);
    });
    Do([this, Shot] {
        TestFalse("View of the gamepad takes them away", Hud->ShowsNames());
        TestEqual("to the last one", Hud->GetNames().Num(), 0);
        Shot(TEXT("sen_nomes.png"));
    });

    const TCHAR *const With[] = {TEXT("N"), TEXT("View")};
    for (const bool bPad : {false, true})
        TestTrue("the list of controls has them",
                 AArelaBird::Controls(bPad).Contains(
                     TPair<FString, FString>(ArelaText::Say(EWord::PlaceNames), With[bPad])));
    return true;
}
#endif
