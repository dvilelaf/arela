#include "ArelaGameMode.h"

#include "ArelaBatch.h"
#include "ArelaBird.h"
#include "ArelaDirector.h"
#include "ArelaFar.h"
#include "ArelaOpening.h"
#include "ArelaPause.h"
#include "ArelaSky.h"
#include "ArelaWarmUp.h"
#include "ArelaWorld.h"
#include "Containers/Ticker.h"
#include "Derived.h"
#include "Dom/JsonObject.h"
#include "DynamicResolutionState.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "RHIStats.h"
#include "Scalability.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealEngine.h"

DEFINE_LOG_CATEGORY_STATIC(LogArela, Log, All);

namespace {

TAutoConsoleVariable<int32> CVarDebug(TEXT("arela.debug"), 0, TEXT("1: flight numbers on screen"));

AArelaBird *FindBird(UWorld *World) {
    TActorIterator<AArelaBird> It(World);
    return It ? *It : nullptr;
}

FAutoConsoleCommandWithWorldAndArgs
    SetCommand(TEXT("arela.set"), TEXT("arela.set <name> <value>: change a tuning value"),
               FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &Args,
                                                                        UWorld *World) {
                   AArelaBird *Bird = FindBird(World);
                   if (!Bird || Args.Num() != 2 || !Args[1].IsNumeric() ||
                       !Bird->Tuning.Set(Args[0], FCString::Atod(*Args[1])))
                       UE_LOG(LogArela, Warning, TEXT("arela.set: unknown name or bad value"));
               }));

FAutoConsoleCommandWithWorldAndArgs
    ListCommand(TEXT("arela.list"), TEXT("Every tuning value"),
                FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &,
                                                                         UWorld *World) {
                    if (AArelaBird *Bird = FindBird(World))
                        UE_LOG(LogArela, Display, TEXT("\n%s"), *Bird->Tuning.List(false));
                }));

FAutoConsoleCommandWithWorldAndArgs
    SaveCommand(TEXT("arela.save"), TEXT("Write the changed values to the tuning file"),
                FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString> &,
                                                                         UWorld *World) {
                    if (AArelaBird *Bird = FindBird(World))
                        Bird->Tuning.Save();
                }));

// With less than 7 GB of its own (measured on a GTX 1660 of 6: docs/building.md) the card gets three
// quality levels that hardly show, for a third more pictures a second over Cedeira. Only while it
// runs: nothing is saved. Any other card, and one that does not say what it has, stays as it was.
void SpareASmallCard() {
    if (!FApp::CanEverRender())
        return;
    FTextureMemoryStats Card;
    RHIGetTextureMemoryStats(Card);
    int32 Small = Card.DedicatedVideoMemory > 0 && Card.DedicatedVideoMemory < (7ll << 30);
    FParse::Value(FCommandLine::Get(), TEXT("ArelaSmallCard="), Small);
    if (!Small)
        return;
    UE_LOG(LogArela, Display, TEXT("small card: %lld MB"), Card.DedicatedVideoMemory >> 20);
    Scalability::FQualityLevels Levels = Scalability::GetQualityLevels();
    Levels.SetGlobalIlluminationQuality(1);
    Levels.SetEffectsQuality(2);
    Levels.SetPostProcessQuality(2);
    Scalability::ToggleTemporaryQualityLevels(true, Levels); // what is saved are those of before
    const auto Set = [](const TCHAR *Name, int32 Value) {
        IConsoleManager::Get().FindConsoleVariable(Name)->Set(Value);
    };
    Set(TEXT("sg.GlobalIlluminationQuality"), Levels.GlobalIlluminationQuality);
    Set(TEXT("sg.EffectsQuality"), Levels.EffectsQuality);
    Set(TEXT("sg.PostProcessQuality"), Levels.PostProcessQuality);
    Set(TEXT("r.DynamicRes.MinScreenPercentage"), 33);
}

// The size of the picture inside goes down when the graphics card is late, from the limit in
// r.DynamicRes.MaxScreenPercentage (the rest is in DefaultEngine.ini). The engine
// begins it at the full size of the screen, for some pictures: 2 GB more of video memory. Until it
// takes over, behind the title, the upscaler gives a smaller picture.
void FollowTheCard() {
    const auto Find = [](const TCHAR *Name) {
        return IConsoleManager::Get().FindConsoleVariable(Name);
    };
    if (!FApp::CanEverRender())
        return;
    float Most = Find(TEXT("r.DynamicRes.MaxScreenPercentage"))->GetFloat();
    const TCHAR *Line = FCommandLine::Get();
    if (Most >= 100 &&
        (AArelaDirector::IsPlaying() || FParse::Param(Line, TEXT("ArelaAsPlayed")))) {
        // 1080 lines inside, whatever the screen. Shipping does not read -dpcvars.
        Most = FMath::Clamp(108000.f / GSystemResolution.ResY, 42.f, 99.f);
        FParse::Value(Line, TEXT("ArelaPercent="), Most);
        Find(TEXT("r.ScreenPercentage"))->Set(Most);
        Find(TEXT("r.DynamicRes.MaxScreenPercentage"))->Set(Most);
    }
    if (Most >= 100)
        return;
    Find(TEXT("r.SecondaryScreenPercentage.GameViewport"))->Set(Most);
    Find(TEXT("r.DynamicRes.OperationMode"))->Set(2);
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Find](float) {
        FDynamicResolutionStateInfos Size;
        GEngine->GetDynamicResolutionCurrentStateInfos(Size);
        const float Now = Size.ResolutionFractionUpperBounds[GDynamicPrimaryResolutionFraction];
        if (Size.Status != EDynamicResolutionStatus::Enabled || Now >= 1)
            return true;
        Find(TEXT("r.SecondaryScreenPercentage.GameViewport"))->Set(100);
        return false;
    }));
}

} // namespace

AArelaGameMode::AArelaGameMode() {
    DefaultPawnClass = nullptr;
    HUDClass = AArelaHud::StaticClass();
}

void AArelaGameMode::InitGame(const FString &Map, const FString &Options, FString &Error) {
    ArelaBatch::Begin();
    Super::InitGame(Map, Options, Error);
    GAreScreenMessagesEnabled = false; // the engine writes in its log, not over the picture
    // Uncapped, the GPU of the reference machine goes up to 98 C.
    GEngine->SetMaxFPS(FParse::Param(FCommandLine::Get(), TEXT("ArelaUncapped")) ? 0 : 60);
    SpareASmallCard();
    FollowTheCard();
    GetWorld()->SpawnActor<AArelaWorld>();
    GetWorld()->SpawnActor<AArelaFar>();
}

void AArelaGameMode::RestartPlayer(AController *Player) {
    AArelaBird *Bird = GetWorld()->SpawnActor<AArelaBird>();
    PlaceAtStart(*Bird);
    Bird->bWaiting = AArelaDirector::IsPlaying() && FApp::CanEverRender(); // the title frees it
    Player->Possess(Bird);
    if (AArelaDirector::IsWanted())
        GetWorld()->SpawnActor<AArelaDirector>();
    const TCHAR *Line = FCommandLine::Get();
    if (FApp::CanEverRender() && !FParse::Param(Line, TEXT("ArelaNoWarmUp")) &&
        (AArelaDirector::IsPlaying() || FCString::Stristr(Line, TEXT("-ArelaReplay"))))
        GetWorld()->SpawnActor<AArelaWarmUp>();
}

void AArelaGameMode::PlaceAtStart(AArelaBird &Bird) {
    const arela::Terrain &Relief = (*TActorIterator<AArelaWorld>(Bird.GetWorld()))->GetTerrain();
    double East = 566, North = 156, Up = 440, Azimuth = 40;
    FString Custom; // -ArelaStart=east,north,azimuth
    if (FParse::Value(FCommandLine::Get(), TEXT("ArelaStart="), Custom, false)) {
        TArray<FString> Parts;
        if (Custom.ParseIntoArray(Parts, TEXT(",")) == 3) {
            East = FCString::Atod(*Parts[0]);
            North = FCString::Atod(*Parts[1]);
            Azimuth = FCString::Atod(*Parts[2]);
            Up = 0;
        }
    } else if (AArelaDirector::IsPlaying() && FApp::CanEverRender()) {
        // On the rail of the light of Robaleira, if tools/rock/village.py has built its perch.
        FString Text;
        TSharedPtr<FJsonObject> Json;
        if (FFileHelper::LoadFileToString(Text,
                                          *(DerivedDir() / TEXT("strip/things/perch.json"))) &&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json)) {
            Bird.StartPerched({Json->GetNumberField(TEXT("east")),
                               Json->GetNumberField(TEXT("north")),
                               Json->GetNumberField(TEXT("up"))},
                              Json->GetNumberField(TEXT("heading")));
            if (FArelaOpening::IsWanted() &&
                !FCString::Stristr(FCommandLine::Get(), TEXT("Automation RunTests")))
                Bird.Open();
            return;
        }
        East = -11998, North = -11483, Up = 35, Azimuth = 20;
    }
    Up = FMath::Max(Up, FMath::Max(Relief.height(East, North), 0.0) + 25);
    Bird.StartAt({East, North, Up}, Azimuth, 16);
}

AArelaHud::AArelaHud() { bNames = FParse::Param(FCommandLine::Get(), TEXT("ArelaNames")); }

// It goes on where the loading screen left it.
void AArelaHud::BeginPlay() {
    Super::BeginPlay();
    if (!FArelaOpening::IsWanted())
        return;
    Opening = FArelaOpening::MakeWidget();
    GetWorld()->GetGameViewport()->AddViewportWidgetContent(Opening.ToSharedRef());
}

void AArelaHud::Tick(float Seconds) {
    Super::Tick(Seconds);
    Travel(FMath::Min(Seconds, 0.05f));
    const AArelaBird *Bird = Cast<AArelaBird>(GetOwningPawn());
    if (IsTravelling() || Pause || !Bird || Bird->bWaiting || Bird->IsOpening())
        return;
    const APlayerController &Player = *GetOwningPlayerController();
    if (const AArelaSky &Sky = **TActorIterator<AArelaSky>(GetWorld()); Sky.GetOrders() != Orders) {
        Orders = Sky.GetOrders();
        Caption.Say(Sky.GetOrder());
    }
    if (AArelaBird::Tapped(Player, FHands::Names))
        bNames = !bNames;
    if (AArelaBird::Tapped(Player, FHands::Pause))
        OpenPause();
}

void AArelaHud::OpenPause() {
    APlayerController *Player = GetOwningPlayerController();
    auto *Bird = CastChecked<AArelaBird>(GetOwningPawn());
    Player->SetPause(true);
    Caption.Hush();
    Bird->Hush(true);
    const arela::BirdState &S = Bird->GetState();
    SAssignNew(Pause, SArelaPause)
        .bPad(Bird->UsesGamepad())
        .Kind(int32(Bird->GetKind()))
        .Where({S.pos.x, S.pos.y, FMath::RadiansToDegrees(FMath::Atan2(S.forward.x, S.forward.y))})
        .OnBird_Lambda([this, Bird](int32 Kind) {
            Bird->Choose(arela::Kind(Kind));
            Resume();
        })
        .OnGo_Lambda([this](int32 Place) {
            Goes = Place;
            Travelled = 0;
            Resume();
        })
        .OnResume_UObject(this, &AArelaHud::Resume)
        .OnFadedOut_Lambda([this] {
            GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Pause.ToSharedRef());
            Pause.Reset();
        });
    GetWorld()->GetGameViewport()->AddViewportWidgetContent(Pause.ToSharedRef());
    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(Pause);
    Player->SetInputMode(Mode);
    Player->bShowMouseCursor = true;
}

// The keys that were down when it stopped may be up by now.
void AArelaHud::Resume() {
    APlayerController *Player = GetOwningPlayerController();
    Player->bShowMouseCursor = false;
    Player->SetInputMode(FInputModeGameOnly());
    Player->FlushPressedKeys();
    CastChecked<AArelaBird>(GetOwningPawn())->Hush(IsTravelling());
    Player->SetPause(false);
}

void AArelaHud::Travel(double Seconds) {
    constexpr double Out = 0.6, Load = 1.8, In = 1.0; // s
    if (!IsTravelling())
        return;
    auto *Bird = CastChecked<AArelaBird>(GetOwningPawn());
    Travelled += Seconds;
    if (!bHeld && Travelled >= Out && Travelled < Out + Load) {
        Bird->GoTo(Goes);
        Bird->bWaiting = bHeld = true;
    } else if (bHeld && Travelled >= Out + Load) {
        Bird->bWaiting = bHeld = false;
        Bird->Hush(false);
    }
    Veil = Travelled < Out ? FMath::SmoothStep(0.0, Out, Travelled)
                           : 1 - FMath::SmoothStep(Out + Load, Out + Load + In, Travelled);
    if (Travelled >= Out + Load + In)
        Goes = -1;
}

void AArelaHud::DrawHUD() {
    Super::DrawHUD();
    AArelaBird *Bird = Cast<AArelaBird>(GetOwningPawn());
    if (!Bird)
        return;
    const bool bWarming = AArelaWarmUp::IsAtWork(*GetWorld());
    // In real time: they make way for the pause, while the world stands still.
    const double Seconds = FMath::Min(FApp::GetDeltaTime(), 0.05);
    Caption.Pass(Seconds);
    Names.Draw(*Canvas, *GetOwningPlayerController(),
               (*TActorIterator<AArelaWorld>(GetWorld()))->GetTerrain(), Bird->GetActorLocation(),
               Bird->GetState().bank, (bNames && !Pause && !IsTravelling()) || bWarming, Caption,
               Seconds, Pen);
    Caption.Draw(*Canvas, Pen);
    if (Veil > 0) {
        FLinearColor Air = (*TActorIterator<AArelaSky>(GetWorld()))->GetVeil();
        Air.A = float(Veil);
        DrawRect(Air, 0, 0, Canvas->ClipX, Canvas->ClipY);
    }
    if (Opening) { // the bird waits behind it
        FArelaOpening &Clock = FArelaOpening::Get();
        Clock.Update(!bWarming, GetOwningPlayerController()->WasInputKeyJustPressed(EKeys::AnyKey));
        Bird->bWaiting = !Clock.GivesWay();
        if (Clock.IsOver()) {
            GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Opening.ToSharedRef());
            Opening.Reset();
        }
    }
    if (CVarDebug.GetValueOnGameThread() > 0) {
        const arela::BirdState &S = Bird->GetState();
        DrawText(FString::Printf(TEXT("%.1f m/s   %.0f m   %.1f g   climb %+.1f   %.1f ms"),
                                 S.airspeed, S.pos.z, S.loadFactor, S.vel.z,
                                 GetWorld()->GetDeltaSeconds() * 1000),
                 FLinearColor::White, 40, 40, GEngine->GetMediumFont(), 1.5f);
    }
}
