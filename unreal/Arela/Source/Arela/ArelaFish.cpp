#include "ArelaFish.h"

#include "ArelaBird.h"
#include "ArelaDirector.h"
#include "ArelaSplash.h"
#include "ArelaWorld.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Derived.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RuntimeMesh.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif
#include <algorithm>

DEFINE_LOG_CATEGORY_STATIC(LogArelaFish, Log, All);

namespace {

constexpr int32 kFish = 90, kDark = 14, kGlints = 40;   // of one school
constexpr int32 kSeen = 3;                              // schools drawn at once, the nearest
constexpr double kFar = 1800;                           // m, no signs beyond
constexpr int32 kLine = 15, kWing = 5;                  // gannets that pass, numbers of a pose
constexpr double kDive = 2.3, kBelow = 2.4, kClimb = 8; // s

// A fixed number 0..1 for each pair.
double Luck(int32 A, int32 B) {
    const double V = FMath::Sin(A * 127.1 + B * 311.7) * 43758.5453;
    return V - FMath::FloorToDouble(V);
}

FQuat Along(const FVector &Way, double Bank) { // core frame
    const FVector Nose = Frame::Direction({Way.X, Way.Y, Way.Z});
    return FRotationMatrix::MakeFromXZ(Nose, FVector::UpVector).ToQuat() *
           FQuat(FVector(1, 0, 0), -Bank);
}

const FTransform kHidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);

// Before: where each one was in the last frame, without which temporal upscaling smears it away.
void Put(UInstancedStaticMeshComponent &Part, TArray<FTransform> &Places,
         TArray<FTransform> *Before = nullptr) {
    while (Places.Num() < Part.GetInstanceCount())
        Places.Add(kHidden);
    if (Before) {
        while (Before->Num() < Places.Num())
            Before->Add(kHidden);
        Part.BatchUpdateInstancesTransforms(0, Places, *Before, true, false, false);
    } else {
        Part.BatchUpdateInstancesTransforms(0, Places, true, false, true);
    }
    // Not marked as dirty: a new render state in every frame has no last frame, and the memory it
    // takes stalls all the threads.
    Part.UpdateBounds();
    Part.MarkRenderTransformDirty();
}

} // namespace

AArelaFish::AArelaFish() {
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

void AArelaFish::PostInitializeComponents() {
    Super::PostInitializeComponents();
    if (!GetWorld()->IsGameWorld())
        return;
    World = *TActorIterator<AArelaWorld>(GetWorld());
    Splash = *TActorIterator<AArelaSplash>(GetWorld());
    if (!Coast.load(TCHAR_TO_UTF8(*(DerivedDir() / TEXT("coast_16m_coastdist.f32"))))) {
        UE_LOG(LogArelaFish, Warning, TEXT("no distances to the coast, so no fish"));
        return;
    }
    Schools.reset(1, Coast);

    const auto Make = [this](UStaticMesh *Mesh, int32 Count, int32 Numbers) {
        auto *Part = NewObject<UInstancedStaticMeshComponent>(this);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetStaticMesh(Mesh);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(false);
        Part->bAffectDistanceFieldLighting = false;
        Part->NumCustomDataFloats = Numbers;
        Part->SetupAttachment(RootComponent);
        TArray<FTransform> None;
        None.Init(kHidden, Count);
        Part->AddInstances(None, false, true);
        Part->RegisterComponent();
        return Part;
    };
    const auto Load = [](const FString &Name) {
        auto *Mesh = LoadObject<UStaticMesh>(
            nullptr, *FString::Printf(TEXT("/Game/Generated/%s.%s"), *Name, *Name));
#if WITH_EDITOR
        FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
#endif
        return Mesh;
    };
    const auto Look = [](const TCHAR *Name) {
        return LoadObject<UMaterialInterface>(
            nullptr, *FString::Printf(TEXT("/Game/Generated/%s.%s"), Name, Name));
    };

    const std::vector<arela::School> &All = Schools.schools();
    for (int32 S = 0; S < int32(All.size()); ++S) {
        const arela::School &At = All[S];
        UE_LOG(LogArelaFish, Display, TEXT("school %d: %.0f E, %.0f N, %.1f m deep, density %.2f"),
               S, At.center.x, At.center.y, At.depth, At.density);
        const int32 Count = FMath::RoundToInt(5 + 12 * At.density);
        for (int32 I = 0; I < Count; ++I) {
            const int32 K = Flock.Num();
            Flock.Add({S, 22 + 34 * Luck(K, 1), 20 + 28 * Luck(K, 2), UE_DOUBLE_TWO_PI * Luck(K, 3),
                       0, Luck(K, 4) < 0.7 ? 1.0 : -1.0, 9 + 16 * Luck(K, 5), 40 * Luck(K, 6)});
        }
    }
    for (const TCHAR *Pose : {TEXT("glide"), TEXT("beat0"), TEXT("beat1"), TEXT("beat2"),
                              TEXT("beat3"), TEXT("arrow")}) {
        Birds.Add(Make(Load(FString(TEXT("SM_Gannet_")) + Pose), Flock.Num(), 0));
        Birds.Last()->SetHasPerInstancePrevTransforms(true);
        Birds.Last()->MarkRenderStateDirty();
    }
    Fish = Make(Load(TEXT("SM_Fish")), kFish * kSeen, 0);
    FRuntimeLod Flat; // a square metre on the water
    Flat.Positions = {{-50, -50, 0}, {50, -50, 0}, {-50, 50, 0}, {50, 50, 0}};
    Flat.Normals.Init(FVector3f(0, 0, 1), 4);
    Flat.Indices = {0, 2, 1, 1, 2, 3};
    Marks.Add(
        Make(MakeRuntimeMesh(this, {Flat},
                             UMaterialInstanceDynamic::Create(Look(TEXT("M_FishDark")), this)),
             kDark * kSeen, 2));
    Marks.Add(Make(MakeRuntimeMesh(this, {Flat}, Look(TEXT("M_FishGlint"))), kGlints * kSeen, 2));

    FString Where;
    FParse::Value(FCommandLine::Get(), TEXT("ArelaFlock="), Where, false);
    if (Where == TEXT("none"))
        return;
    Passing = arela::PassingFlock(AArelaDirector::IsPlaying() ? FPlatformTime::Cycles() : 1);
    TArray<FString> F;
    bPlaced = Where.ParseIntoArray(F, TEXT(",")) == 4;
    if (bPlaced)
        Passing.place({FCString::Atod(*F[0]), FCString::Atod(*F[1]), FCString::Atod(*F[2])},
                      FMath::DegreesToRadians(FCString::Atod(*F[3])), Coast, World->GetTerrain());
    Line = Make(Load(TEXT("SM_Gannet_glide")), kLine, 2 * kWing);
    Line->SetMaterial(0, Look(TEXT("M_GannetFlock")));
    Line->SetHasPerInstancePrevTransforms(true);
    Line->MarkRenderStateDirty();
}

bool AArelaFish::Step(const arela::BirdState &Bird) {
    Schools.step(arela::Flight::dt, Coast);
    if (Bird.splash)
        Schools.splash(Bird.pos);
    const int32 Caught = Schools.catchAt(Bird);
    if (Bird.splash || Caught >= 0) {
        const arela::FishSign Near = Schools.nearest(Bird.pos);
        UE_LOG(LogArelaFish, Display, TEXT("%s: school %d, %.1f m away"),
               Caught >= 0 ? TEXT("caught") : TEXT("plunge"), Near.school, Near.distance);
    }
    return Caught >= 0;
}

// Into: seconds into the dive; negative while circling, over kDive below the water and beyond.
FVector AArelaFish::Place(const FBird &B, double Now, double &Into) const {
    const arela::Vec3 &C = Schools.schools()[B.School].center;
    const double Radius = Schools.schools()[B.School].radius;
    const double Cycle = B.Circle + kDive + kBelow + kClimb;
    const double T = Now + B.Offset + 100;
    const int32 Turns = int32(T / Cycle);
    const double U = T - Turns * Cycle;
    const double Rate = B.Side * 13 / B.Radius;
    const auto Ring = [&](double Time) {
        const double A = B.Turn + Rate * Time;
        return FVector(C.x + B.Radius * FMath::Cos(A), C.y + B.Radius * FMath::Sin(A),
                       B.Height + 2 * FMath::Sin(Time * 0.7));
    };
    Into = U - B.Circle;
    if (Into < 0)
        return Ring(U);
    const double Way = UE_DOUBLE_TWO_PI * Luck(Turns, B.School),
                 Off = 0.7 * Radius * Luck(Turns, 9);
    const FVector Hit(C.x + Off * FMath::Cos(Way), C.y + Off * FMath::Sin(Way), 0);
    if (Into < kDive) { // leaves the ring along it and falls faster and faster
        const double S = Into / kDive;
        const FVector From = Ring(B.Circle);
        const FVector Go = (Ring(B.Circle + 0.1) - From) * 10 * kDive;
        FVector At = From + Go * S * FMath::Square(1 - S);
        At += (Hit - From) * S * S * (2 - S);
        At.Z = From.Z * (1 - FMath::Pow(S, 2.2));
        return At;
    }
    if (Into < kDive + kBelow)
        return Hit - FVector(0, 0, 3);
    const double S = (Into - kDive - kBelow) / kClimb;
    const FVector To = Ring(0), Go = (Ring(0) - Ring(-0.1)) * 10 * kClimb;
    FVector At = Hit + (To - Hit) * S * S * (3 - 2 * S) - Go * S * S * (1 - S);
    At.Z = To.Z * FMath::SmoothStep(-0.1, 1.0, S);
    return At;
}

void AArelaFish::DrawFlock(double Now, double Seconds, const FVector &Eye) {
    TArray<FTransform> Places[Poses], Before[Poses];
    for (int32 I = 0; I < Flock.Num(); ++I) {
        FBird &B = Flock[I];
        double Into, Unused;
        const FVector At = Place(B, Now, Into), Next = Place(B, Now + 0.05, Unused),
                      Later = Place(B, Now + 0.1, Unused);
        const bool bBelow = Into >= kDive && Into < kDive + kBelow;
        if (Into >= kDive && Into < kDive + 0.5 && Now > B.Start) {
            B.Start = Now + 2; // one splash a dive
            if (FVector::Dist(Eye, Frame::ToUnreal({At.X, At.Y, 0})) < 60000)
                Splash->Plunge({At.X, At.Y, 0}, {0, 0, -20}, 0.35);
        }
        if (bBelow)
            continue;
        const FVector Way = Next - At, Bend = Later - 2 * Next + At;
        const double Speed = FMath::Max(Way.Size2D(), 1e-3) / 0.05;
        const double Left = (Way.X * Bend.Y - Way.Y * Bend.X) / FMath::Max(Way.Size2D(), 1e-3);
        const double Bank = FMath::Clamp(FMath::Atan(Left / 0.0025 / 9.81), -1.0, 1.0);
        int32 Pose = Glide;
        const bool bClimbs = Into > kDive;
        if (Into > 0.7 && !bClimbs)
            Pose = Arrow;
        else if (bClimbs || (Into < 0 && FMath::Frac(Now * 0.11 + Luck(I, 7)) < 0.35))
            Pose = Beat0 + int32(FMath::Frac(Now * 3.1 + Luck(I, 8)) * 4);
        const FQuat Turn = Along(Speed > 0.1 ? Way : FVector(0, 1, 0), -Bank);
        // From afar they are drawn larger: a real one is lost there between the pixels.
        const FVector Here = Frame::ToUnreal({At.X, At.Y, At.Z});
        const FVector Size(FMath::Clamp(FVector::Dist(Eye, Here) / 9000, 1.0, 3.0));
        Places[Pose].Add(FTransform(Turn, Here, Size));
        const FVector Was = At - (Next - At) * Seconds / 0.05;
        Before[Pose].Add(FTransform(Turn, Frame::ToUnreal({Was.X, Was.Y, Was.Z}), Size));
    }
    for (int32 P = 0; P < Poses; ++P)
        Put(*Birds[P], Places[P], &Before[P]);
}

void AArelaFish::DrawLine(double Seconds, const FVector &Eye) {
    if (!Line || Seconds <= 0)
        return;
    const FVector Speed = (Eye - EyeBefore) / Seconds;
    if (Speed.Size() < 20000) // the camera has not jumped
        EyeSpeed += (Speed - EyeSpeed) * (1 - FMath::Exp(-Seconds / 2));
    EyeBefore = Eye;
    // Until a film begins they stand still with him: warming up takes as long as it takes.
    const auto *Bird = Cast<AArelaBird>(GetWorld()->GetFirstPlayerController()->GetPawn());
    const bool bHeld = Bird && Bird->bWaiting && !AArelaDirector::IsPlaying();
    // Asked here and not told in Step(), which the films of a route never call.
    bool bNorFlies = false;
    if (Bird) {
        const arela::BirdState &S = Bird->GetState();
        Nor = {S.pos, S.vel};
        bNorFlies = S.mode == arela::BirdMode::Flying || S.mode == arela::BirdMode::Diving;
    }
    Passing.step(bHeld ? 0 : Seconds, Frame::ToCore(Eye), Frame::ToCore(EyeSpeed), Coast,
                 World->GetTerrain(), bNorFlies ? &Nor : nullptr);
    if (bPlaced && int32(LineTime + Seconds) != int32(LineTime) && !Passing.birds().empty()) {
        const auto &All = Passing.birds();
        const auto Nearest =
            std::min_element(All.begin(), All.end(), [&](const auto &A, const auto &B) {
                return arela::length(A.pos - Nor.pos) < arela::length(B.pos - Nor.pos);
            });
        const auto Tell = [](const arela::Vec3 &P, const arela::Vec3 &V) {
            return FString::Printf(TEXT("%.1f %.1f %.1f, %.1f m/s to %.0f"), P.x, P.y, P.z,
                                   arela::length(V),
                                   FMath::RadiansToDegrees(FMath::Atan2(V.x, V.y)));
        };
        UE_LOG(LogArelaFish, Display,
               TEXT("line %.1f s%s: Nor %s; first %s; nearest %d, %s, %.1f m; company %.2f"),
               LineTime + Seconds, bHeld ? TEXT(" held") : TEXT(""), *Tell(Nor.pos, Nor.speed),
               *Tell(All[0].pos, All[0].forward), int32(Nearest - All.begin()),
               *Tell(Nearest->pos, Nearest->forward), arela::length(Nearest->pos - Nor.pos),
               Passing.company());
    }
    LineTime += Seconds;
    TArray<FTransform> Places;
    TArray<float> Wings;
    for (const arela::FlockBird &B : Passing.birds()) {
        const FVector Here = Frame::ToUnreal(B.pos);
        // From afar a little larger, as the others.
        const double Size = B.size * FMath::Clamp(FVector::Dist(Eye, Here) / 11000, 1.0, 2.6);
        Places.Add(FTransform(Along({B.forward.x, B.forward.y, B.forward.z}, B.bank), Here,
                              FVector(Size)));
        Wings.Append({float(B.wing.arm), float(B.wing.hand), float(B.wing.sweep),
                      float(B.wing.twist), float(B.look)});
    }
    if (Places.IsEmpty() && LineBefore.IsEmpty())
        return;
    if (LineBefore.Num() != Places.Num()) { // a new one, or none any more
        LineBefore = Places;
        WingsBefore = Wings;
    }
    TArray<float> Numbers;
    Numbers.SetNumZeroed(kLine * 2 * kWing);
    for (int32 I = 0; I < Wings.Num(); ++I) {
        const int32 At = I / kWing * 2 * kWing + I % kWing;
        Numbers[At] = Wings[I];
        Numbers[At + kWing] = WingsBefore[I];
    }
    Line->SetCustomData(0, kLine - 1, Numbers);
    TArray<FTransform> Shown = Places;
    Put(*Line, Shown, &LineBefore);
    LineBefore = MoveTemp(Places);
    WingsBefore = MoveTemp(Wings);
}

void AArelaFish::DrawSchools(double Now, const FVector &Eye) {
    const std::vector<arela::School> &All = Schools.schools();
    const arela::Vec3 Me = Frame::ToCore(Eye);
    TArray<int32> Near;
    for (int32 S = 0; S < int32(All.size()); ++S)
        Near.Add(S);
    const auto Away = [&](int32 S) {
        return FMath::Sqrt(FMath::Square(All[S].center.x - Me.x) +
                           FMath::Square(All[S].center.y - Me.y));
    };
    Near.Sort([&](int32 A, int32 B) { return Away(A) < Away(B); });
    Near.SetNum(FMath::Min(Near.Num(), kSeen));

    Cast<UMaterialInstanceDynamic>(Marks[Dark]->GetMaterial(0))
        ->SetScalarParameterValue("Day", Splash->GetDay());
    const arela::Sea &Sea = World->GetSea();
    TArray<FTransform> Swim, Signs2[Signs];
    TArray<float> Numbers[Signs];
    for (const int32 S : Near) {
        const arela::School &At = All[S];
        const double Far = Away(S);
        if (Far > kFar)
            continue;
        const double Fade = 1 - FMath::SmoothStep(0.7 * kFar, kFar, Far);
        // A ball that turns: each fish keeps its ring and its depth.
        const double Level = Sea.height(At.center.x, At.center.y, 0);
        for (int32 I = 0; I < kFish && Far < 250; ++I) {
            const double R = At.radius * (0.15 + 0.8 * FMath::Sqrt(Luck(I, S)));
            const double A =
                UE_DOUBLE_TWO_PI * Luck(I, 20) + Now * (1.1 + 0.5 * Luck(I, 21)) / R * 1.6;
            const double Deep =
                At.depth * (0.35 + 0.8 * Luck(I, 22)) + 0.2 * FMath::Sin(Now * 1.3 + I);
            const FVector Out(FMath::Cos(A), FMath::Sin(A), 0);
            Swim.Add(FTransform(
                Along(FVector(-Out.Y, Out.X, 0.15 * FMath::Sin(Now + I)),
                      0.9 * FMath::Max(0.0, FMath::Sin(Now * 1.7 + I * 2.4) - 0.6)),
                Frame::ToUnreal({At.center.x + R * Out.X, At.center.y + R * Out.Y, Level - Deep}),
                FVector(1.5)));
        }
        const auto Lay = [&](ESign Sign, double X, double Y, double Size, double Lift,
                             double Strength, double Seed) {
            const auto H = [&](double Dx, double Dy) { return Sea.height(X + Dx, Y + Dy, 0); };
            const FVector Up = Frame::Direction({H(-0.5, 0) - H(0.5, 0), H(0, -0.5) - H(0, 0.5), 1})
                                   .GetSafeNormal();
            Signs2[Sign].Add(FTransform(FQuat::FindBetweenNormals(FVector::UpVector, Up),
                                        Frame::ToUnreal({X, Y, H(0, 0) + Lift}), FVector(Size)));
            Numbers[Sign].Append({float(Strength * Fade), float(Seed)});
        };
        for (int32 I = 0; I < kDark; ++I) {
            const double R = 0.75 * At.radius * FMath::Sqrt((I + 0.5) / kDark);
            const double A = I * 2.4 + 0.05 * Now;
            Lay(Dark, At.center.x + R * FMath::Cos(A), At.center.y + R * FMath::Sin(A),
                0.85 * At.radius, 0.10, 0.4 + 0.4 * At.density, Luck(I, S));
        }
        for (int32 I = 0; I < kGlints; ++I) { // each one flashes somewhere else every time
            const double Beat = Now * (0.5 + 0.6 * Luck(I, 30)) + Luck(I, 31);
            const int32 N = int32(Beat);
            const double Flash = FMath::Pow(FMath::Sin(UE_DOUBLE_PI * (Beat - N)), 6);
            const double R = At.radius * FMath::Sqrt(Luck(N, I)), A = 6.283 * Luck(I, N + 50);
            // From afar a flash is never smaller than a pixel or so.
            const double Size = FMath::Max(0.45, Far * 0.0025) * (0.6 + 0.8 * Luck(I, 32));
            Lay(Glint, At.center.x + R * FMath::Cos(A), At.center.y + R * FMath::Sin(A), Size, 0.16,
                Flash * (0.4 + 0.6 * At.density), Luck(N, I + 33));
        }
    }
    Put(*Fish, Swim);
    for (int32 K = 0; K < Signs; ++K) {
        Numbers[K].SetNumZeroed(2 * Marks[K]->GetInstanceCount());
        Marks[K]->SetCustomData(0, Marks[K]->GetInstanceCount() - 1, Numbers[K]);
        Put(*Marks[K], Signs2[K]);
    }
}

void AArelaFish::Tick(float Seconds) {
    Super::Tick(Seconds);
    const auto *Player = GetWorld()->GetFirstPlayerController();
    if (Birds.IsEmpty() || !Player || !Player->PlayerCameraManager)
        return;
    const double Now = GetWorld()->GetTimeSeconds();
    const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
    DrawFlock(Now, Seconds, Eye);
    DrawSchools(Now, Eye);
    DrawLine(Seconds, Eye);
}
