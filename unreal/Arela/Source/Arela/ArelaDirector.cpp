#include "ArelaDirector.h"

#include "Algo/BinarySearch.h"
#include "ArelaArrival.h"
#include "ArelaBatch.h"
#include "ArelaBird.h"
#include "ArelaGameMode.h"
#include "ArelaSky.h"
#include "ArelaWarmUp.h"
#include "ArelaWorld.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "DynamicRHI.h"
#include "DynamicResolutionState.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "RenderUtils.h"
#include "ShaderCompiler.h"
#include "StaticMeshCompiler.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaDirector, Log, All);

namespace {

constexpr double kLap = 30;   // s, length of the scripted flight
constexpr double kEvery = 4;  // s between captures
constexpr double kSettle = 6; // s, for the geometry to stream in, Lumen, clouds and upscaling

// The demo: from the rim down along the wall, over the water and up again. Places in the core
// frame.
struct FMark {
    arela::Vec3 At;
    double Fold, Flap; // on the way to it
};
const FMark kMarks[] = {
    {{575, 167, 441}, 0, 0.3}, {{560, 400, 45}, 1, 0}, {{553, 455, 6}, 0, 0},
    {{545, 590, 5}, 0, 0.3},   {{560, 700, 60}, 0, 1}, {{680, 1050, 200}, 0, 1},
};
// With -ArelaDives: from the rim into the water and out again, three times a minute.
constexpr double kDiveLap = 20; // s
const FMark kDives[] = {{{575, 167, 441}, 0, 0.3}, {{560, 420, -20}, 1, 0}, {{560, 900, 60}, 0, 1}};

float Percentile(TArray<float> &Sorted, double P) {
    return Sorted.IsEmpty() ? 0 : Sorted[FMath::Min(Sorted.Num() - 1, int32(Sorted.Num() * P))];
}

// A place of a recorded route, and how the bird was there.
struct FPlace {
    arela::Vec3 At;
    double Bank, Fold, Stroke;
};
constexpr double kRouteStep = 0.2; // s between places

FPlace OnRoute(const TArray<FPlace> &Route, double Time) {
    const double At = FMath::Clamp(Time / kRouteStep, 0.0, Route.Num() - 1.001);
    const int32 I = int32(At);
    const double K = At - I;
    const auto Near = [&](int32 N) -> const FPlace & {
        return Route[FMath::Clamp(I + N, 0, Route.Num() - 1)];
    };
    const FPlace &A = Near(-1), &B = Near(0), &C = Near(1), &D = Near(2);
    // A uniform cubic B-spline: it cuts the corners a little, and never jerks.
    const auto Blend = [K](auto P, auto Q, auto R, auto S) {
        const double L = 1 - K;
        return P * (L * L * L / 6) + Q * ((3 * K * K * K - 6 * K * K + 4) / 6) +
               R * ((3 * L * L * L - 6 * L * L + 4) / 6) + S * (K * K * K / 6);
    };
    return {Blend(A.At, B.At, C.At, D.At), Blend(A.Bank, B.Bank, C.Bank, D.Bank),
            Blend(A.Fold, B.Fold, C.Fold, D.Fold), Blend(A.Stroke, B.Stroke, C.Stroke, D.Stroke)};
}

} // namespace

AArelaDirector::AArelaDirector() {
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

bool AArelaDirector::IsWanted() {
    return FCString::Stristr(FCommandLine::Get(), TEXT("-ArelaDemo")) ||
           FCString::Stristr(FCommandLine::Get(), TEXT("-ArelaShots")) ||
           FCString::Stristr(FCommandLine::Get(), TEXT("-ArelaStage")) ||
           FCString::Stristr(FCommandLine::Get(), TEXT("-ArelaReplay")) ||
           FParse::Param(FCommandLine::Get(), TEXT("ArelaTelemetry"));
}

bool AArelaDirector::IsPlaying() {
    for (const TCHAR *Script :
         {TEXT("-ArelaDemo"), TEXT("-ArelaShots"), TEXT("-ArelaStage"), TEXT("-ArelaReplay")})
        if (FCString::Stristr(FCommandLine::Get(), Script))
            return false;
    return true;
}

void AArelaDirector::BeginPlay() {
    Super::BeginPlay();
    const TCHAR *Line = FCommandLine::Get();
    Bird = *TActorIterator<AArelaBird>(GetWorld());
    Relief = *TActorIterator<AArelaWorld>(GetWorld());
    Out = FPaths::ProjectSavedDir() / TEXT("Arela") / FDateTime::Now().ToString();
    FParse::Value(Line, TEXT("ArelaOut="), Out);
    IFileManager::Get().MakeDirectory(*Out, true);

    if (FCString::Stristr(Line, TEXT("-ArelaDemo"))) {
        DemoSeconds = kLap;
        FParse::Value(Line, TEXT("ArelaDemo="), DemoSeconds);
    }
    bClip = FParse::Param(Line, TEXT("ArelaClip"));
    bDives = FParse::Param(Line, TEXT("ArelaDives"));
    FParse::Value(Line, TEXT("ArelaEvery="), Every);
    FString List;
    if (FParse::Value(Line, TEXT("ArelaStage="), List)) {
        TArray<FString> Lines;
        FFileHelper::LoadFileToStringArray(Lines, *List);
        for (const FString &Text : Lines) {
            TArray<FString> F;
            if (Text.StartsWith("#") || Text.ParseIntoArrayWS(F) != 17)
                continue;
            const auto N = [&F](int32 I) { return FCString::Atod(*F[I]); };
            Acts.Add({F[0],
                      {N(1), N(2), N(3)},
                      N(4),
                      N(5),
                      {N(6), N(7), N(8), N(9), N(10) > 0, N(11) > 0},
                      N(12),
                      N(13),
                      N(14),
                      N(15),
                      N(16)});
        }
        for (FAct &A : Acts)
            if (A.At.z < 0)
                A.At.z = FMath::Max(0.0, Relief->GetTerrain().height(A.At.x, A.At.y)) - A.At.z;
        Eye = GetWorld()->SpawnActor<ACameraActor>();
        Eye->GetCameraComponent()->SetConstraintAspectRatio(false);
        Eye->GetCameraComponent()->SetFieldOfView(50);
    }
    if (FParse::Value(Line, TEXT("ArelaReplay="), List)) {
        FParse::Value(Line, TEXT("ArelaFrom="), ReplayFrom);
        FParse::Value(Line, TEXT("ArelaFor="), ReplayFor);
        if (!LoadReplay(List)) {
            UE_LOG(LogArelaDirector, Error, TEXT("no flight in %s"), *List);
            Quit();
            return;
        }
    } else if (DemoSeconds <= 0 && Acts.IsEmpty()) {
        HandsFile.Reset(IFileManager::Get().CreateFileWriter(*(Out / TEXT("flight.txt"))));
    }
    if (FParse::Value(Line, TEXT("ArelaShots="), List)) {
        TArray<FString> Lines;
        FFileHelper::LoadFileToStringArray(Lines, *List);
        for (const FString &Text : Lines) {
            TArray<FString> F;
            if (Text.StartsWith("#") || Text.ParseIntoArrayWS(F) != 7)
                continue;
            const auto N = [&F](int32 I) { return FCString::Atod(*F[I]); };
            Shots.Add({F[0], Frame::ToUnreal({N(1), N(2), N(3)}), Frame::Compass(N(4), N(5)),
                       float(N(6))});
        }
        if (Shots.IsEmpty()) {
            UE_LOG(LogArelaDirector, Error, TEXT("no cameras in %s"), *List);
            Quit();
            return;
        }
        Eye = GetWorld()->SpawnActor<ACameraActor>();
        Eye->GetCameraComponent()->SetConstraintAspectRatio(false);
        PlaceShot();
    }
    if (Shots.IsEmpty() || DemoSeconds > 0) {
        Csv.Reset(IFileManager::Get().CreateFileWriter(*(Out / TEXT("telemetry.csv")),
                                                       FILEWRITE_AllowRead));
        FTCHARToUTF8 Head(
            TEXT("t,frame_ms,game_ms,render_ms,gpu_ms,east,north,up,vx,vy,vz,airspeed,")
                TEXT("load,bank,fold,stroke,fatigue,mode,roll,pitch,flap,foldin,acro,brake,")
                    TEXT("hx,hy,hz,aim_yaw,aim_pitch,step,")
                        TEXT("cam_e,cam_n,cam_up,cam_yaw,cam_pitch,cam_roll,cam_fov,scale\n"));
        Csv->Serialize(const_cast<char *>(Head.Get()), Head.Length());
    }
    if (FParse::Param(Line, TEXT("ArelaRocks")))
        SpawnRocks();
}

void AArelaDirector::EndPlay(const EEndPlayReason::Type Reason) {
    Csv.Reset();
    HandsFile.Reset();
    if (Pictures)
        fclose(Pictures);
    Super::EndPlay(Reason);
}

void AArelaDirector::Tick(float Seconds) {
    Super::Tick(Seconds);
    if (bQuitting)
        return;
    if (!Shots.IsEmpty() && DemoSeconds <= 0) {
        TickShots(Seconds);
        return;
    }
    if (!Acts.IsEmpty()) {
        TickStage(Seconds);
        return;
    }
    if (bReplay) {
        TickReplay();
        return;
    }
    if (Began < 0)
        Began = GetWorld()->GetTimeSeconds();
    Record(Seconds);
    WriteHands();
    const double Played = GetWorld()->GetTimeSeconds() - Began;
    if (bClip && DemoSeconds <= 0 && Played > NextCapture) {
        Capture(FString::Printf(TEXT("play_%02d"), NextCapture++));
        if (NextCapture > 18)
            Quit();
    }
    if (DemoSeconds > 0)
        TickDemo(GetWorld()->GetTimeSeconds() - Began);
}

void AArelaDirector::TickDemo(double Now) {
    if (Now >= DemoSeconds) {
        Summarize();
        Quit();
        return;
    }
    if (Mark == 0 && Now == 0)
        From = Bird->GetState().pos;
    if (!Shots.IsEmpty()) {
        FollowPath(Now);
        return;
    }
    const TArrayView<const FMark> Marks =
        bDives ? TArrayView<const FMark>(kDives) : TArrayView<const FMark>(kMarks);
    if (const int32 Count = Now / (bDives ? kDiveLap : kLap); Count != Lap) {
        Lap = Count;
        SkipFrames = 5; // the jump back to the start is no part of a flight
        Mark = 0;
        AArelaGameMode::PlaceAtStart(*Bird);
        From = Bird->GetState().pos;
    }
    const arela::BirdState &S = Bird->GetState();
    const auto Left = [&] { return Marks[Mark].At - S.pos; };
    const auto Passed = [&] { // within 8 m along the ground, in the direction of this leg
        const arela::Vec3 Leg = Marks[Mark].At - From;
        const double Length = FMath::Max(1.0, FMath::Sqrt(Leg.x * Leg.x + Leg.y * Leg.y));
        return Left().x * Leg.x + Left().y * Leg.y < 8 * Length;
    };
    while (Mark + 1 < Marks.Num() && (Passed() || S.mode == arela::BirdMode::Underwater))
        From = Marks[Mark++].At;
    arela::FlightInput In = arela::steerToward(S, Left(), Bird->GetParams());
    In.fold = Marks[Mark].Fold;
    In.flap = Marks[Mark].Flap;
    Bird->Scripted = In;
    if (bClip)
        Capture(FString::Printf(TEXT("clip_%04d"), NextCapture++));
    else if (Lap == 0 && !bDives && Now >= (NextCapture + 0.5) * kEvery)
        Capture(FString::Printf(TEXT("demo_%02d"), NextCapture++));
}

void AArelaDirector::TickStage(float Seconds) {
    ActTime += Seconds;
    auto *Player = GetWorld()->GetFirstPlayerController();
    if (Act < 0 || (Settled > 0 && ++Settled > 6)) { // the capture is served some frames later
        if (++Act >= Acts.Num()) {
            Quit();
            return;
        }
        const FAct &A = Acts[Act];
        Bird->StartAt(A.At, A.Azimuth, A.Speed);
        if (Act == 0)
            ActTime = -kSettle; // light and exposure settle
        else
            ActTime = 0;
        Settled = Taken = 0;
        Player->SetViewTarget(A.EyeDist > 0 ? static_cast<AActor *>(Eye) : Bird.Get());
    }
    const FAct &A = Acts[Act];
    Bird->Scripted = A.In;
    if (Bird->GetState().mode == arela::BirdMode::Underwater)
        Bird->Scripted->fold = 0; // comes back up
    if (ActTime < 0)
        Bird->StartAt(A.At, A.Azimuth, A.Speed);
    const arela::BirdState &S = Bird->GetState();
    const double Course = Frame::Direction(S.pathForward).Rotation().Yaw;
    const FRotator View(-A.EyeUp, Course + A.EyeAzimuth + 180, 0);
    // The picture is taken with the camera of the frame before.
    const FVector Ahead = Frame::ToUnreal(S.vel) * Seconds;
    if (S.mode != arela::BirdMode::Underwater) // it stays to see the splash
        Eye->SetActorLocationAndRotation(
            Bird->GetActorLocation() + Ahead - View.Vector() * A.EyeDist * 100, View);
    const double Turn = S.flapPhase / UE_DOUBLE_TWO_PI;
    if (Every > 0 && Settled == 0 && ActTime > Taken * Every)
        Capture(FString::Printf(TEXT("%s_%02d"), *A.Name, Taken++));
    if (Settled == 0 && ActTime > A.Seconds &&
        (A.Phase < 0 || FMath::Abs(FMath::Frac(Turn - A.Phase + 0.5) - 0.5) < 0.035)) {
        UE_LOG(LogArelaDirector, Display,
               TEXT("%s: %.1f m/s, %.1f g, bank %.0f, fold %.2f, "
                    "stroke %.2f, at %.0f E %.0f N, up %.1f, sea %.1f, mode %d, fish %d"),
               *A.Name, S.airspeed, S.loadFactor, FMath::RadiansToDegrees(S.bank), S.fold, S.stroke,
               S.pos.x, S.pos.y, S.pos.z, Relief->GetSea().height(S.pos.x, S.pos.y, 0),
               int32(S.mode), S.fish);
        Capture(A.Name);
        Settled = 1;
    }
}

void AArelaDirector::FollowPath(double Now) {
    const double At = Now / DemoSeconds * (Shots.Num() - 1);
    const int32 I = FMath::Min(int32(At), Shots.Num() - 1);
    const auto Near = [&](int32 K) { return Shots[FMath::Clamp(I + K, 0, Shots.Num() - 1)]; };
    const FShot A = Near(-1), B = Near(0), C = Near(1), D = Near(2);
    Eye->SetActorLocation(
        FMath::CubicInterp(B.At, (C.At - A.At) / 2, C.At, (D.At - B.At) / 2, At - I));
    Eye->SetActorRotation(FQuat::Slerp(B.View.Quaternion(), C.View.Quaternion(), At - I));
    if (Now >= (NextCapture + 0.5) * kEvery)
        Capture(FString::Printf(TEXT("path_%02d"), NextCapture++));
}

void AArelaDirector::PlaceShot() {
    const FShot &S = Shots[Shot];
    Eye->SetActorLocationAndRotation(S.At, S.View);
    Eye->GetCameraComponent()->SetFieldOfView(S.Fov);
    if (auto *Player = GetWorld()->GetFirstPlayerController())
        Player->SetViewTarget(Eye);
    Settled = 0;
    PlacedAt = FPlatformTime::Seconds();
}

void AArelaDirector::TickShots(float) {
#if WITH_EDITOR
    if (GShaderCompilingManager->IsCompiling())
        PlacedAt = FPlatformTime::Seconds();
#endif
    if (Settled == 0 && FPlatformTime::Seconds() - PlacedAt < kSettle)
        return;
    if (++Settled == 1)
        Capture(Shots[Shot].Name);
    if (Settled < 6) // the request is served at the end of a later frame
        return;
    if (++Shot < Shots.Num())
        PlaceShot();
    else
        Quit();
}

// --- Flying again ---

// flight.txt: how it began, then one line a frame: fixed steps, mouse counts of a step (2), bank,
// flap, fold, stick (2), look (2), buttons and, if it goes to one of the Arrivals first, which.
// The settings of the sky go in "args".
void AArelaDirector::WriteHands() {
    if (!HandsFile || Bird->GetSteps() == 0)
        return;
    FString Text;
    if (HandsFile->Tell() == 0) {
        const auto *Sky = *TActorIterator<AArelaSky>(GetWorld());
        FString Weather = TEXT("clearing");
        FParse::Value(FCommandLine::Get(), TEXT("ArelaWeather="), Weather);
        const arela::BirdState &S = Bird->GetStart();
        Text = FString::Printf(
            TEXT("args -ArelaHour=%.4f -ArelaWeather=%s -ArelaBirdKind=%s\nseed 1\n"),
            Sky->GetHour(), *Weather, UTF8_TO_TCHAR(arela::species(Bird->GetKind()).name));
        if (S.mode == arela::BirdMode::Perched)
            Text += FString::Printf(TEXT("perch %.17g %.17g %.17g %.17g\n"), S.pos.x, S.pos.y,
                                    S.pos.z - arela::Flight::footHeight,
                                    Frame::Direction(S.facing).Rotation().Yaw);
        else
            Text += FString::Printf(TEXT("start %.17g %.17g %.17g %.17g %.17g\n"), S.pos.x, S.pos.y,
                                    S.pos.z, Frame::Direction(S.vel).Rotation().Yaw,
                                    arela::length(S.vel));
        TArray<FString> Changed;
        Bird->Tuning.List(true).ParseIntoArrayLines(Changed);
        for (const FString &Value : Changed)
            Text += TEXT("tune ") + Value + TEXT("\n");
    }
    const FHands &H = Bird->GetHands();
    Text += FString::Printf(TEXT("%d %.9g %.9g %.4g %.4g %.4g %.6g %.6g %.6g %.6g %d"),
                            Bird->GetSteps(), H.Mouse.X, H.Mouse.Y, H.Bank, H.Flap, H.Fold,
                            H.Stick.X, H.Stick.Y, H.Look.X, H.Look.Y, H.Buttons);
    if (H.Goes)
        Text += FString::Printf(TEXT(" %d"), H.Goes);
    Text += TEXT("\n");
    const FTCHARToUTF8 Bytes(*Text);
    HandsFile->Serialize(const_cast<char *>(Bytes.Get()), Bytes.Length());
}

// A flight.txt, or a route: "route", then a line every 0.2 s with east, north, up, bank, fold and
// stroke. The bird of a route goes where the recorded one went, whatever the laws of flight are
// now.
bool AArelaDirector::LoadReplay(const FString &File) {
    TArray<FString> Lines;
    FFileHelper::LoadFileToStringArray(Lines, *File);
    TArray<FPlace> Route;
    for (const FString &Line : Lines) {
        TArray<FString> F;
        Line.ParseIntoArrayWS(F);
        const auto N = [&F](int32 I) { return FCString::Atod(*F[I]); };
        if (F.Num() == 6 && F[0] == TEXT("start"))
            Bird->StartAt({N(1), N(2), N(3)}, N(4), N(5));
        else if (F.Num() == 5 && F[0] == TEXT("perch")) { // where its feet are, and where it looks
            Bird->StartPerched({N(1), N(2), N(3)}, N(4));
            if (FParse::Param(FCommandLine::Get(), TEXT("ArelaOpening")))
                Bird->Open();
        } else if (F.Num() == 3 && F[0] == TEXT("tune"))
            Bird->Tuning.Set(F[1], N(2));
        else if (F.Num() == 2 && F[0] == TEXT("seed"))
            FMath::SRandInit(int32(N(1))), FMath::RandInit(int32(N(1)));
        else if (F.Num() == 6)
            Route.Add({{N(0), N(1), N(2)}, N(3), N(4), N(5)});
        else if (F.Num() == 11 || F.Num() == 12) {
            FHands H;
            H.Mouse = {N(1), N(2)};
            H.Bank = N(3);
            H.Flap = N(4);
            H.Fold = N(5);
            H.Stick = {N(6), N(7)};
            H.Look = {N(8), N(9)};
            H.Buttons = int32(N(10));
            H.Goes = F.Num() == 12 ? FMath::Clamp(int32(N(11)), 0, Arrivals().Num()) : 0;
            for (int32 I = int32(N(0)); I > 0; --I) {
                Bird->Replay.Add(H);
                H.Buttons &= ~FHands::Taps; // pressed once
                H.Goes = 0;
            }
        }
    }
    if (Route.IsEmpty() && Bird->Replay.IsEmpty())
        return false;
    ReplayLasts = Bird->Replay.Num() * arela::Flight::dt;
    if (!Route.IsEmpty()) {
        ReplayLasts = Route.Num() * kRouteStep;
        Bird->Scripted = arela::FlightInput();
        Bird->Guide = [Route](arela::BirdState &S, double Time) {
            constexpr double Step = arela::Flight::dt;
            const FPlace At = OnRoute(Route, Time);
            const arela::Vec3 Before = OnRoute(Route, Time - Step).At;
            const arela::Vec3 Vel = (At.At - Before) * (1 / Step);
            S.loadFactor =
                arela::length((Vel - S.vel) * (1 / Step) + arela::Vec3{0, 0, 9.81}) / 9.81;
            S.pos = At.At;
            S.vel = Vel;
            S.airspeed = arela::length(S.vel);
            S.bank = At.Bank;
            S.fold = At.Fold;
            S.stroke = At.Stroke;
            const double Beat = S.flapPhase + 20 * (0.7 + 0.3 * S.stroke) * Step;
            S.flapPhase = S.stroke > 0.03 || (Beat < UE_DOUBLE_TWO_PI && S.flapPhase > 0)
                              ? FMath::Fmod(Beat, UE_DOUBLE_TWO_PI)
                              : 0;
            if (S.airspeed < 1)
                return;
            const arela::Vec3 F = arela::normalized(S.vel);
            const arela::Vec3 Side = arela::normalized(arela::cross(F, {0, 0, 1}));
            const arela::Vec3 Up = arela::cross(Side, F);
            S.pathForward = S.forward = F;
            S.pathUp = S.up = Up * FMath::Cos(S.bank) + Side * FMath::Sin(S.bank);
            S.right = arela::cross(S.forward, S.up);
        };
    }
    bReplay = Bird->bWaiting = true;
    FString To;
    if (FParse::Value(FCommandLine::Get(), TEXT("ArelaFilm="), To)) {
        FApp::SetFixedDeltaTime(1.0 / 60);
        FApp::SetUseFixedTimeStep(true);
        Pictures = fopen(TCHAR_TO_UTF8(*To), "wb");
        UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &AArelaDirector::Film);
    }
    return true;
}

void AArelaDirector::TickReplay() {
    const double World = GetWorld()->GetTimeSeconds();
    if (AArelaWarmUp::IsAtWork(*GetWorld()))
        return;
    if (Bird->bWaiting) { // first there, and then until the picture settles
        if (PlacedAt == 0) {
            Bird->Skip(ReplayFrom);
            PlacedAt = World;
        } else if (World - PlacedAt > kSettle) {
            Bird->bWaiting = false;
            Began = World;
        }
        return;
    }
    const double Now = World - Began;
    Record(GetWorld()->GetDeltaSeconds());
    if (Now >= ReplayFor || ReplayFrom + Now >= ReplayLasts) {
        Summarize();
        Quit();
    } else if (Pictures) {
        FScreenshotRequest::RequestScreenshot(false);
    }
}

void AArelaDirector::Film(int32 Width, int32 Height, const TArray<FColor> &Picture) {
    if (Pictures)
        fwrite(Picture.GetData(), sizeof(FColor), Width * Height, Pictures);
}

void AArelaDirector::Capture(const FString &Name) {
    FScreenshotRequest::RequestScreenshot(Out / Name + TEXT(".png"), false, false);
    SkipFrames = 5;
}

void AArelaDirector::Record(float Seconds) {
    const double Now = GetWorld()->GetTimeSeconds() - Began;
    const float Ms = Seconds * 1000;
    const float Gpu = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
    if (SkipFrames > 0)
        --SkipFrames;
    else if (Now > 5) {
        Frames.Add(Ms);
        Gpus.Add(Gpu);
    }
    const arela::BirdState &S = Bird->GetState();
    const arela::FlightInput &I = Bird->GetInput();
    const UCameraComponent &Camera = *Bird->FindComponentByClass<UCameraComponent>();
    const arela::Vec3 Lens = Frame::ToCore(Camera.GetComponentLocation());
    const FRotator View = Camera.GetComponentRotation();
    FDynamicResolutionStateInfos Size; // of the picture inside, if it follows the card (else -1)
    GEngine->GetDynamicResolutionCurrentStateInfos(Size);
    const float Scale = Size.ResolutionFractionApproximations[GDynamicPrimaryResolutionFraction];
    const FTCHARToUTF8 Row(*FString::Printf(
        TEXT("%.3f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.2f,%.2f,%"
             ".2f,"
             "%d,") TEXT("%.2f,%.2f,%.2f,%.2f,%d,%d,%.4f,%.4f,%.4f,%.2f,%.2f,%d,")
            TEXT("%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n"),
        Now, Ms, FPlatformTime::ToMilliseconds(GGameThreadTime),
        FPlatformTime::ToMilliseconds(GRenderThreadTime), Gpu, S.pos.x, S.pos.y, S.pos.z, S.vel.x,
        S.vel.y, S.vel.z, S.airspeed, S.loadFactor, S.bank, S.fold, S.stroke, S.fatigue,
        int32(S.mode), I.roll, I.pitch, I.flap, I.fold, I.acro, I.brake, S.pathForward.x,
        S.pathForward.y, S.pathForward.z, Bird->GetAimYaw(), Bird->GetAimPitch(), Bird->Stepped,
        Lens.x, Lens.y, Lens.z, View.Yaw, View.Pitch, View.Roll, Camera.FieldOfView, Scale));
    Csv->Serialize(const_cast<char *>(Row.Get()), Row.Length());
}

void AArelaDirector::Summarize() {
    Frames.Sort();
    Gpus.Sort();
    const int32 Smooth = Algo::UpperBound(Frames, 20);
    const FIntPoint Size = GetWorld()->GetGameViewport()->Viewport->GetSizeXY();
    const FString Text = FString::Printf(
        TEXT(
            "size %dx%d\nframes %d\nframe_ms median %.2f p95 %.2f p99 %.2f max %.2f over_20ms %d\n")
            TEXT("gpu_ms median %.2f p95 %.2f p99 %.2f\n"),
        Size.X, Size.Y, Frames.Num(), Percentile(Frames, 0.5), Percentile(Frames, 0.95),
        Percentile(Frames, 0.99), Percentile(Frames, 1), Frames.Num() - Smooth,
        Percentile(Gpus, 0.5), Percentile(Gpus, 0.95), Percentile(Gpus, 0.99));
    UE_LOG(LogArelaDirector, Display, TEXT("demo summary\n%s"), *Text);
    FFileHelper::SaveStringToFile(Text, *(Out / TEXT("summary.txt")));
}

void AArelaDirector::SpawnRocks() {
    auto *Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Generated/SM_Rock.SM_Rock"));
#if WITH_EDITOR
    FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
#endif
    // Drawn as ordinary meshes these are thousands of millions of triangles: the GPU would
    // hang.
    const bool bNanite = Mesh->HasValidNaniteData() && UseNanite(GMaxRHIShaderPlatform);
    UE_LOG(LogArelaDirector, Display, TEXT("rock: Nanite %d, %d triangles"), bNanite,
           Mesh->GetNumNaniteTriangles());
    if (!bNanite) {
        UE_LOG(LogArelaDirector, Error, TEXT("no Nanite, so no rocks"));
        return;
    }
    auto *Rocks = NewObject<UInstancedStaticMeshComponent>(this);
    Rocks->SetMobility(EComponentMobility::Movable);
    Rocks->SetStaticMesh(Mesh);
    Rocks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetRootComponent(Rocks);
    FRandomStream Random(1);
    TArray<FTransform> Places;
    for (int32 I = 0; I < 20000; ++I) {
        const double E = 750 + Random.FRandRange(-1500, 1500),
                     N = 184 + Random.FRandRange(-1500, 1500);
        const double H = Relief->GetTerrain().height(E, N);
        if (H > -8)
            Places.Add(
                FTransform(FRotator(Random.FRandRange(-40, 40), Random.FRandRange(0, 360), 0),
                           Frame::ToUnreal({E, N, H}), FVector(Random.FRandRange(0.2, 1.4))));
    }
    Rocks->AddInstances(Places, false, true);
    Rocks->RegisterComponent();
    UE_LOG(LogArelaDirector, Display, TEXT("%d Nanite rocks"), Places.Num());
}

void AArelaDirector::Quit() {
    bQuitting = true;
    Csv.Reset();
    if (!ArelaBatch::Next(*GetWorld()))
        FPlatformMisc::RequestExit(false);
}
