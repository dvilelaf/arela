#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaPause.h"
#include "ArelaSound.h"
#include "ArelaWorld.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"

#if WITH_DEV_AUTOMATION_TESTS

// The music of a whole flight with real keys: at rest, take-off, cruise, M, pause and dive.
// tools/music/engine.py runs it and measures what reaches the audio device.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoundTest, "Arela.Sound",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

DEFINE_LOG_CATEGORY_STATIC(LogArelaSoundTest, Log, All);

bool FSoundTest::RunTest(const FString &) {
    static AArelaBird *Bird;
    static UArelaSound *Sound;
    static APlayerController *Player;
    static bool bBefore;
    Bird = nullptr;
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                Bird = *It;
    if (!TestNotNull("the game is running with a bird", Bird))
        return false;
    Player = CastChecked<APlayerController>(Bird->GetController());
    Sound = Bird->FindComponentByClass<UArelaSound>();
    bBefore = Sound->HasMusic();

    const auto Send = [](FKey Key, bool bDown) {
        Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key,
                                            bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f,
                                            false, 0));
    };
    // After `Delay`, does it and leaves the moment in the log, to find it in the recording.
    const auto Do = [](const TCHAR *Name, float Delay, TFunction<void()> Action) {
        FAutomationTestFramework::Get().EnqueueLatentCommand(
            MakeShared<FDelayedFunctionLatentCommand>(
                [Name, Action = MoveTemp(Action)] {
                    UE_LOG(LogArelaSoundTest, Display, TEXT("mark %s %lld"), Name,
                           Sound->GetHeard());
                    Action();
                },
                Delay));
    };
    const auto Loud = [] {
        const arela::MusicMix &M = Sound->GetMix();
        return FMath::Max(FMath::Max3(M.calm, M.height, M.speed), FMath::Max(M.cliff, M.theme));
    };

    Do(TEXT("start"), 0.1f, [Send] {
        if (!bBefore) { // as a player who wants it
            Send(EKeys::M, true);
            Send(EKeys::M, false);
        }
        // The pause of an earlier test: without a screen nothing fades it out.
        const auto Hud = CastChecked<AArelaHud>(Player->GetHUD());
        for (int32 I = 0; I < 100 && Hud->GetPause(); ++I) {
            const auto Old = Hud->GetPause();
            Old->Tick(FGeometry(), 0, 1);
        }
    });
    Do(TEXT("land"), 0.1f, [Send] {
        Sound->Restart(); // the tests before have flown already
        const arela::Terrain &Relief =
            (*TActorIterator<AArelaWorld>(Bird->GetWorld()))->GetTerrain();
        Bird->StartAt({968, 541, Relief.height(968, 541) + 2.5}, 300, 10);
        Send(EKeys::LeftMouseButton, true);
    });
    Do(TEXT("rest"), 4, [this, Send] {
        TestTrue("at rest", Bird->GetState().mode == arela::BirdMode::Perched);
        if (Sound->GetHeard() > 0) // not with -nosound
            TestTrue("the music is loaded", Sound->IsLoaded());
        Send(EKeys::LeftMouseButton, false);
    });
    Do(TEXT("takeoff"), 16, [this, Send, Loud] {
        TestEqual("only wind and sea at rest", Loud(), 0.0);
        Send(EKeys::W, true);
    });
    Do(TEXT("fly"), 3, [this, Send, Loud] {
        TestTrue("it flies", Bird->GetState().mode == arela::BirdMode::Flying);
        TestEqual("still only wind and sea", Loud(), 0.0);
        Send(EKeys::W, false);
    });
    Do(TEXT("cruise"), 14, [this, Loud] { TestTrue("the strings entered", Loud() > 0.5); });
    Do(TEXT("pause"), 8, [this, Send] {
        Send(EKeys::Escape, true);
        Send(EKeys::Escape, false);
    });
    Do(TEXT("resume"), 5, [this] {
        TestTrue("paused", Player->IsPaused());
        const auto Hud = CastChecked<AArelaHud>(Player->GetHUD());
        if (Hud->GetPause())
            Hud->GetPause()->OnKeyDown(
                FGeometry(), FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
    });
    Do(TEXT("off"), 6, [this, Send, Loud] {
        TestTrue("it goes on after the pause", Loud() > 0.5);
        Send(EKeys::M, true);
        Send(EKeys::M, false);
    });
    Do(TEXT("on"), 3, [this, Send, Loud] {
        bool bKept = true;
        GConfig->GetBool(TEXT("Arela"), TEXT("Music"), bKept, GGameUserSettingsIni);
        TestFalse("M silences it", Sound->HasMusic());
        TestFalse("and it is remembered", bKept);
        TestEqual("nothing sounds", Loud(), 0.0);
        Send(EKeys::M, true);
        Send(EKeys::M, false);
    });
    Do(TEXT("dive"), 9, [this, Send, Loud] {
        TestTrue("M brings it back", Sound->HasMusic() && Loud() > 0.5);
        Send(EKeys::SpaceBar, true);
    });
    Do(TEXT("open"), 1.2f, [this, Send, Loud] {
        TestEqual("the dive is silent", Loud(), 0.0);
        Send(EKeys::SpaceBar, false);
    });
    Do(TEXT("end"), 8, [this, Send, Loud] {
        TestEqual("and silence follows", Loud(), 0.0);
        if (!bBefore) {
            Send(EKeys::M, true);
            Send(EKeys::M, false);
        }
    });
    Do(TEXT("done"), 0.5f, [this] { TestEqual("M as it was", Sound->HasMusic(), bBefore); });
    return true;
}
#endif
