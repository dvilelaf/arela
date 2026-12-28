#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaPause.h"
#include "ArelaText.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

// The pause with real keys: the world stands still behind it and goes on as if nothing had
// happened.
//   -ArelaPauseShots=<folder>   also captures each page, when the game draws
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPauseTest, "Arela.Pause",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FPauseTest::RunTest(const FString &) {
    static AArelaBird *Bird;
    static AArelaHud *Hud;
    static APlayerController *Player;
    static arela::Vec3 Place;
    static int32 Steps;
    static double Aim;
    static ELanguage Before;
    Before = ArelaText::GetLanguage();
    Bird = nullptr;
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                Bird = *It;
    if (!TestNotNull("the game is running with a bird", Bird))
        return false;
    Player = CastChecked<APlayerController>(Bird->GetController());
    Hud = CastChecked<AArelaHud>(Player->GetHUD());

    const auto Do = [](TFunction<void()> Action, float Delay = 0.8f) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
    };
    const auto Fly = [](FKey Key) {
        for (const EInputEvent Event : {IE_Pressed, IE_Released})
            Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0),
                                                Key, Event, Event == IE_Pressed ? 1.f : 0.f, false,
                                                0));
    };
    // Straight to the pause: a test has no window with the focus.
    const auto Press = [](FKey Key) {
        Hud->GetPause()->OnKeyDown(FGeometry(),
                                   FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
    };
    const auto Shot = [](const TCHAR *Name) {
        FString Folder;
        if (FApp::CanEverRender() &&
            FParse::Value(FCommandLine::Get(), TEXT("ArelaPauseShots="), Folder))
            FScreenshotRequest::RequestScreenshot(Folder / Name, true, false);
    };
    using EPage = SArelaPause::EPage;

    Do(
        [Fly] {
            Fly(EKeys::MouseX); // the mouse flies
            Fly(EKeys::Escape);
        },
        FApp::CanEverRender() ? 12 : 1);
    Do([this, Shot] {
        TestTrue("Escape stops the world", Hud->GetPause().IsValid() && Player->IsPaused());
        Place = Bird->GetState().pos;
        Steps = Bird->Stepped;
        Aim = Bird->GetAimYaw();
        Shot(TEXT("pausa.png"));
    });
    Do([Press] {
        for (int32 I = 0; I < 3; ++I)
            Press(EKeys::S);
        Press(EKeys::Enter);
    });
    Do([this, Press, Shot] {
        TestTrue("down three times and Enter: the controls",
                 Hud->GetPause()->GetPage() == EPage::Controls);
        Shot(TEXT("controis.png"));
    });
    Do([Press] { Press(EKeys::Gamepad_LeftShoulder); }); // any of its buttons changes the list
    Do([Shot] { Shot(TEXT("controis_mando.png")); });
    Do([this, Press] {
        Press(EKeys::Gamepad_FaceButton_Right);
        TestTrue("B goes back", Hud->GetPause()->GetPage() == EPage::Main);
        TestEqual("to the same word", Hud->GetPause()->GetChosen(), int32(EPage::Controls));
        Press(EKeys::S);
        Press(EKeys::Enter);
        TestTrue("then the languages", Hud->GetPause()->GetPage() == EPage::Language);
        TestEqual("on the one there is", Hud->GetPause()->GetChosen(), int32(Before));
    });
    // Each one, one of them with the gamepad: at once, and written down for the next time.
    static const TCHAR *const Codes[] = {TEXT("gl"), TEXT("es"), TEXT("en")};
    for (int32 I = 0; I < int32(ELanguage::Count); ++I) {
        Do([this, Press, Shot, I] {
            if (Hud->GetPause()->GetPage() == EPage::Main)
                Press(EKeys::Enter);
            if (I == 0)
                Shot(TEXT("linguas.png"));
        });
        Do([this, Press, I] {
            const bool bPad = I == 1;
            while (Hud->GetPause()->GetChosen() != I)
                Press(EKeys::S);
            Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
            FString Kept;
            GConfig->GetString(TEXT("Arela"), TEXT("Language"), Kept, GGameUserSettingsIni);
            TestTrue("the language changes at once", ArelaText::GetLanguage() == ELanguage(I));
            TestEqual("and is remembered", Kept, FString(Codes[I]));
            TestEqual("the menu is back on its word", Hud->GetPause()->GetChosen(),
                      int32(EPage::Language));
        });
        Do([Shot, I] { Shot(*FString::Printf(TEXT("pausa_%s.png"), Codes[I])); });
        Do([Press] {
            Press(EKeys::W);
            Press(EKeys::Enter);
        });
        Do([Shot, I] { Shot(*FString::Printf(TEXT("controis_%s.png"), Codes[I])); });
        Do([Press] {
            Press(EKeys::Escape);
            Press(EKeys::S);
        });
    }
    Do([this, Press] {
        ArelaText::SetLanguage(Before);
        Press(EKeys::S);
        Press(EKeys::Gamepad_FaceButton_Bottom);
        TestTrue("leaving asks first", Hud->GetPause()->GetPage() == EPage::Leave);
        TestEqual("and staying is the chosen one", Hud->GetPause()->GetChosen(), 0);
    });
    Do([this, Press, Shot] {
        Shot(TEXT("sair.png"));
        TestEqual("no step meanwhile", Bird->Stepped, Steps);
        TestEqual("nor any movement", arela::length(Bird->GetState().pos - Place), 0.0);
    });
    Do([this, Press] {
        Press(EKeys::Escape);
        TestTrue("Escape goes back too", Hud->GetPause()->GetPage() == EPage::Main);
        Press(EKeys::Escape);
        TestFalse("and then the world goes on", Player->IsPaused());
    });
    Do(
        [this] {
            const double Moved = arela::length(Bird->GetState().pos - Place);
            const double Time = (Bird->Stepped - Steps) * arela::Flight::dt;
            TestTrue("it flies on from there", Time > 0.2 && Moved < 1.3 * Time * 70);
            TestTrue("without a jump", Time < 1);
            TestTrue("nor of the aim", FMath::Abs(Bird->GetAimYaw() - Aim) < 0.01);
            if (FApp::CanEverRender()) // it fades as it is drawn
                TestFalse("the pause is gone from the screen", Hud->GetPause().IsValid());
            for (int32 I = 0; I < 100 && Hud->GetPause(); ++I) { // for the tests that follow
                const auto Old = Hud->GetPause();
                Old->Tick(FGeometry(), 0, 1);
            }
        },
        0.6f);

    // What the page says comes from the bindings: nothing may be left without a name.
    for (int32 L = 0; L < int32(ELanguage::Count); ++L) {
        ArelaText::SetLanguage(ELanguage(L));
        for (const bool bPad : {false, true}) {
            const TArray<TPair<FString, FString>> All = AArelaBird::Controls(bPad);
            TestTrue("there are controls", All.Num() >= 12);
            for (const auto &[Does, With] : All)
                TestFalse(*("in words of the game: " + Does + ": " + With),
                          Does.IsEmpty() || With.IsEmpty() || With.Contains(TEXT("Gamepad")) ||
                              With.Contains(TEXT("Axis")) || With.Contains(TEXT("Button")));
        }
    }
    ArelaText::SetLanguage(Before);
    return true;
}
#endif
