#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaMap.h"
#include "ArelaPause.h"
#include "ArelaText.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "UnrealClient.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace {

AArelaBird *Bird;
AArelaHud *Hud;
APlayerController *Player;

bool FindGame() {
    Bird = nullptr;
    for (const FWorldContext &Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World())
            if (TActorIterator<AArelaBird> It(Context.World()); It)
                Bird = *It;
    if (!Bird)
        return false;
    Player = CastChecked<APlayerController>(Bird->GetController());
    Hud = CastChecked<AArelaHud>(Player->GetHUD());
    return true;
}

void Do(TFunction<void()> Action, float Delay = 0.6f) {
    FAutomationTestFramework::Get().EnqueueLatentCommand(
        MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Action), Delay));
}

void OpenPause() {
    for (const EInputEvent Event : {IE_Pressed, IE_Released})
        Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0),
                                            EKeys::Escape, Event, Event == IE_Pressed ? 1.f : 0.f,
                                            false, 0));
}

void Press(FKey Key) {
    Hud->GetPause()->OnKeyDown(FGeometry(), FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
}

// The cross of the gamepad, or the arrows.
void Go(EUINavigation Way, bool bPad) {
    Hud->GetPause()->OnNavigation(
        FGeometry(),
        FNavigationEvent(FModifierKeysState(), 0, Way,
                         bPad ? ENavigationGenesis::Controller : ENavigationGenesis::Keyboard));
}

// The mouse at a point of the map, that lies at its own size at the corner of a screen.
FPointerEvent Mouse(const FVector2D &At, const FVector2D &Moved) {
    return FPointerEvent(0, 0, At, At - Moved, TSet<FKey>(), EKeys::LeftMouseButton, 0,
                         FModifierKeysState());
}

FGeometry WholeMap() {
    return FGeometry::MakeRoot(FVector2f(ArelaMap::Wide, ArelaMap::High), FSlateLayoutTransform());
}

void Shot(const FString &Name) {
    FString Folder;
    if (FApp::CanEverRender() &&
        FParse::Value(FCommandLine::Get(), TEXT("ArelaMenuShots="), Folder))
        FScreenshotRequest::RequestScreenshot(Folder / Name + TEXT(".png"), true, false);
}

// Without a screen it stays, and would hold the tests that follow.
void EndPause() {
    for (int32 I = 0; I < 100 && Hud->GetPause(); ++I) {
        const auto Old = Hud->GetPause();
        Old->Tick(FGeometry(), 0, 1);
    }
}

} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapTest, "Arela.Map.Names",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FMapTest::RunTest(const FString &) {
    const TArray<FArrival> &All = Arrivals();
    // The bird at each place, and going from one to the next.
    TArray<FVector2D> Birds;
    for (int32 I = 0; I < All.Num(); ++I)
        for (const double Part : {0.0, 0.25, 0.5, 0.75})
            Birds.Add(FMath::Lerp(ArelaMap::At(All[I].Sight),
                                  ArelaMap::At(All[(I + 1) % All.Num()].Sight), Part));
    const auto Read = [&All](const FVector2D &At) {
        return ArelaMap::Labels(All, SArelaPause::Letter(18, 30), At);
    };
    for (const FVector2D &At : Birds) {
        const TArray<FBox2D> Names = Read(At);
        for (int32 I = 0; I < All.Num(); ++I) {
            // With the ones to try (-ArelaMoreArrivals) there is not always room for the bird.
            bool bClear =
                Names[I].bIsValid && (All.Num() > 10 || !Names[I].ExpandBy(16).IsInside(At));
            for (int32 J = 0; J < I; ++J)
                bClear &= !Names[I].Intersect(Names[J]);
            TestTrue(FString::Printf(TEXT("%s, with the bird at %s"), All[I].Name, *At.ToString()),
                     bClear);
        }
    }
    const TArray<FBox2D> Names = Read(Birds[0]);
    const FBox2D Whole(FVector2D::ZeroVector, FVector2D(ArelaMap::Wide, ArelaMap::High));
    for (int32 I = 0; I < All.Num(); ++I) {
        TestTrue(FString(All[I].Name) + TEXT(" is on the map"),
                 Whole.ExpandBy(-20).IsInside(ArelaMap::At(All[I].Sight)) &&
                     Whole.ExpandBy(-20).IsInside(ArelaMap::At(All[I].At)));
        TestTrue(FString(All[I].Name) + TEXT(": its name is whole"),
                 Names[I].bIsValid && Whole.IsInside(Names[I]) && Names[I].GetSize().X > 40);
        for (int32 J = 0; J < All.Num(); ++J)
            TestFalse(FString::Printf(TEXT("%s over %s"), All[I].Name, All[J].Name),
                      (J < I && Names[I].Intersect(Names[J])) ||
                          (J != I && Names[I].IsInside(ArelaMap::At(All[J].Sight))));
        // From here, in the direction pressed, to every other one.
        TSet<int32> Reached = {I};
        TArray<int32> Line = {I};
        for (int32 K = 0; K < Line.Num(); ++K)
            for (const FIntPoint Way : {FIntPoint(-1, 0), {1, 0}, {0, -1}, {0, 1}})
                if (const int32 Next = ArelaMap::Next(All, Line[K], Way.X, Way.Y);
                    Next >= 0 && !Reached.Contains(Next)) {
                    Reached.Add(Next);
                    Line.Add(Next);
                }
        TestEqual(FString(All[I].Name) + TEXT(": the ways lead everywhere"), Reached.Num(),
                  All.Num());
    }
    return true;
}

//   -ArelaMenuShots=<folder>   also captures the map and the birds, when the game draws
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapHandsTest, "Arela.Map.Hands",
                                 EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FMapHandsTest::RunTest(const FString &) {
    static ELanguage Before;
    Before = ArelaText::GetLanguage();
    if (!TestTrue("the game is running with a bird", FindGame()))
        return false;
    using EPage = SArelaPause::EPage;
    static const TCHAR *const Codes[] = {TEXT("gl"), TEXT("es"), TEXT("en")};

    Do([] { OpenPause(); }, FApp::CanEverRender() ? 12 : 1);
    for (int32 L = 0; L < int32(ELanguage::Count); ++L) {
        Do([this, L] {
            ArelaText::SetLanguage(ELanguage(L));
            Press(EKeys::Escape); // back to flight, and the menu again in its language
            EndPause();
        });
        Do([] { OpenPause(); });
        Do([this] {
            Press(EKeys::S);
            Press(EKeys::Enter);
            const auto Pause = Hud->GetPause();
            TestTrue("the map is the second word", Pause->GetPage() == EPage::Places);
            const arela::Vec3 &P = Bird->GetState().pos;
            TestEqual("and opens at the nearest place", Pause->GetChosen(),
                      ArelaMap::Nearest(Arrivals(), ArelaMap::At(P)));
        });
        Do([this, L] {
            // The mouse: over a name, over a dot, over the sea.
            const auto Pause = Hud->GetPause();
            const auto Map = Pause->GetMap();
            Pause->OnMouseMove(WholeMap(), Mouse(FVector2D(9), FVector2D(9)));
            const FVector2D Name = Map->GetLabels()[4].GetCenter();
            Map->OnMouseMove(WholeMap(), Mouse(Name, FVector2D(9)));
            TestEqual("the mouse lights the name under it", Pause->GetChosen(), 4);
            Map->OnMouseMove(WholeMap(), Mouse(ArelaMap::At(Arrivals()[6].Sight), FVector2D(9)));
            TestEqual("and the dot", Pause->GetChosen(), 6);
            Map->OnMouseMove(WholeMap(), Mouse(FVector2D(300, 200), FVector2D(9)));
            Map->OnMouseMove(WholeMap(), Mouse(Name, FVector2D::ZeroVector));
            TestEqual("the sea does not, nor a mouse that rests", Pause->GetChosen(), 6);
        });
        Do([L] { Shot(FString::Printf(TEXT("mapa_raton_%s"), Codes[L])); });
        Do([this] {
            const auto Pause = Hud->GetPause();
            Go(EUINavigation::Left, true);
            TestEqual("the gamepad goes to the left of the Garita", Pause->GetChosen(),
                      ArelaMap::Next(Arrivals(), 6, -1, 0));
            for (int32 I = 0; I < 20 && Pause->GetChosen() < Arrivals().Num(); ++I)
                Go(EUINavigation::Left, true);
            TestEqual("and at the end, to the word back", Pause->GetChosen(), Arrivals().Num());
            Go(EUINavigation::Right, true);
            TestTrue("that leads again to the map", Pause->GetChosen() < Arrivals().Num());
        });
        Do([L] { Shot(FString::Printf(TEXT("mapa_mando_%s"), Codes[L])); });
        Do([this] {
            Press(EKeys::Gamepad_FaceButton_Right);
            const auto Pause = Hud->GetPause();
            TestTrue("B goes back", Pause->GetPage() == EPage::Main);
            Go(EUINavigation::Down, true);
            Press(EKeys::Gamepad_FaceButton_Bottom);
            TestTrue("under the map, the birds", Pause->GetPage() == EPage::Birds);
            TestEqual("on the one that flies", Pause->GetChosen(), int32(Bird->GetKind()));
        });
        Do([L] { Shot(FString::Printf(TEXT("ave_%s"), Codes[L])); });
        Do([this] {
            // The way back is the last word of each page: with the gamepad and with the keys.
            Go(EUINavigation::Down, true);
            while (Hud->GetPause()->GetChosen() != arela::Kinds)
                Go(EUINavigation::Down, true);
            Press(EKeys::Gamepad_FaceButton_Bottom);
            TestTrue("back from the birds", Hud->GetPause()->GetPage() == EPage::Main);
            TestEqual("to their word", Hud->GetPause()->GetChosen(), int32(EPage::Birds));
            Press(EKeys::S);
            Press(EKeys::Enter);
            TestTrue("the controls", Hud->GetPause()->GetPage() == EPage::Controls);
            Press(EKeys::Enter);
            Press(EKeys::S);
            Press(EKeys::Enter);
            TestTrue("the languages", Hud->GetPause()->GetPage() == EPage::Language);
            while (Hud->GetPause()->GetChosen() != int32(ELanguage::Count))
                Press(EKeys::S);
        });
        Do([L] { Shot(FString::Printf(TEXT("lingua_%s"), Codes[L])); });
        Do([this, L] {
            Press(EKeys::Enter);
            TestTrue("back from the languages", Hud->GetPause()->GetPage() == EPage::Main);
            TestTrue("and in the same one", ArelaText::GetLanguage() == ELanguage(L));
        });
    }
    // Each bird after each other: all six changes, half of them with the gamepad.
    Do([] {
        Press(EKeys::Escape);
        EndPause();
    });
    int32 Turn = 0;
    for (const int32 Kind : {1, 2, 0, 2, 1, 0}) {
        const bool bPad = Turn++ % 2 == 0;
        Do([] { OpenPause(); });
        Do([this, Kind, bPad] {
            const auto Pause = Hud->GetPause();
            Go(EUINavigation::Down, bPad);
            Go(EUINavigation::Down, bPad);
            Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
            while (Pause->GetChosen() != Kind)
                Go(EUINavigation::Down, bPad);
            Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
            TestFalse("the world goes on", Player->IsPaused());
            EndPause();
        });
        Do([this, Kind] {
            TestEqual("with the bird that was chosen", int32(Bird->GetKind()), Kind);
        });
    }
    // The click, last of all: it goes there.
    Do([] { OpenPause(); });
    Do([this] {
        Press(EKeys::S);
        Press(EKeys::Enter);
        const auto Map = Hud->GetPause()->GetMap();
        const FPointerEvent Click = Mouse(ArelaMap::At(Arrivals()[0].Sight), FVector2D::ZeroVector);
        TestTrue("a click", Map->OnMouseButtonDown(WholeMap(), Click).IsEventHandled());
        TestTrue("sets off", Hud->IsTravelling() && !Player->IsPaused());
        EndPause();
    });
    Do(
        [this] {
            TestTrue("and arrives",
                     !Hud->IsTravelling() && Bird->GetState().mode == arela::BirdMode::Perched);
            ArelaText::SetLanguage(Before);
            AArelaGameMode::PlaceAtStart(*Bird); // for the tests that follow
        },
        5);
    return true;
}

#endif
