#include "ArelaSplash.h"

#include "ArelaSea.h"
#include "ArelaWorld.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RuntimeMesh.h"

namespace {

constexpr int32 kMost[] = {160, 1200, 1400, 6, 260, 40}; // of each kind at once
const TCHAR *const kLook[] = {TEXT("M_Mist"),  TEXT("M_Drop"),   TEXT("M_Bubble"),
                              TEXT("M_Crown"), TEXT("M_Thread"), TEXT("M_Mist")};
constexpr double kGravity = 9.81;

// A square of one metre that faces X.
FRuntimeLod Square() {
    FRuntimeLod Lod;
    Lod.Positions = {{0, -50, -50}, {0, 50, -50}, {0, -50, 50}, {0, 50, 50}};
    Lod.Normals.Init(FVector3f(1, 0, 0), 4);
    Lod.Indices = {0, 1, 2, 1, 3, 2, 0, 2, 1, 1, 2, 3};
    return Lod;
}

// A cup without a bottom, open outwards: radius 0.55 m at the foot and 1 m at the rim, 1 m high.
FRuntimeLod Cup() {
    constexpr int32 Around = 48, Up = 10;
    FRuntimeLod Lod;
    for (int32 J = 0; J <= Up; ++J)
        for (int32 I = 0; I <= Around; ++I) {
            const double A = I * UE_DOUBLE_TWO_PI / Around, V = double(J) / Up;
            const double R = 55 + 45 * FMath::Pow(V, 1.8);
            Lod.Positions.Add(FVector3f(R * FMath::Cos(A), R * FMath::Sin(A), 100 * V));
            Lod.Normals.Add(FVector3f(FMath::Cos(A), FMath::Sin(A), 0.3f).GetSafeNormal());
        }
    for (int32 J = 0; J < Up; ++J)
        for (int32 I = 0; I < Around; ++I) {
            const uint32 A = J * (Around + 1) + I, B = A + 1, C = A + Around + 1, D = C + 1;
            Lod.Indices.Append({A, B, C, B, D, C});
        }
    return Lod;
}

} // namespace

AArelaSplash::AArelaSplash() {
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera has moved
    RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

void AArelaSplash::PostInitializeComponents() {
    Super::PostInitializeComponents();
    if (!GetWorld()->IsGameWorld())
        return;
    World = *TActorIterator<AArelaWorld>(GetWorld());
    const auto Look = [](const TCHAR *Name) {
        return LoadObject<UMaterialInterface>(
            nullptr, *FString::Printf(TEXT("/Game/Generated/%s.%s"), Name, Name));
    };
    for (int32 K = 0; K < Kinds; ++K) {
        auto *Part = NewObject<UInstancedStaticMeshComponent>(this);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetStaticMesh(
            MakeRuntimeMesh(this, {K == Crown ? Cup() : Square()},
                            UMaterialInstanceDynamic::Create(Look(kLook[K]), this)));
        if (K == Wisps) // they hide a bird
            Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0))
                ->SetScalarParameterValue("Thick", 0.6);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(false);
        Part->bAffectDistanceFieldLighting = false;
        Part->NumCustomDataFloats = 2;
        Part->SetupAttachment(RootComponent);
        TArray<FTransform> None;
        None.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), kMost[K]);
        Part->AddInstances(None, false, true);
        Part->RegisterComponent();
        Shown.Add(Part);
    }
    Under = UMaterialInstanceDynamic::Create(Look(TEXT("M_Under")), this);
}

void AArelaSplash::Throw(EKind Kind, const FBit &Bit) {
    if (Bits[Kind].Num() < kMost[Kind])
        Bits[Kind].Add(Bit);
}

void AArelaSplash::Rehearse(const arela::Vec3 &At) {
    for (int32 K = 0; K < Kinds; ++K)
        Throw(EKind(K), {FVector(At.x, At.y, At.z) - (K == Wisps ? Carried : FVector::ZeroVector),
                         FVector(0, 0, 0.1), 0, 1, 0.1, 0.5});
}

void AArelaSplash::Plunge(const arela::Vec3 &At, const arela::Vec3 &Velocity, double Power) {
    const FVector P(At.x, At.y, World->GetSea().height(At.x, At.y, 0));
    const FVector Along(Velocity.x * 0.10, Velocity.y * 0.10, 0);
    const double Tall = FMath::Sqrt(Power);
    if (Power > 1) // only a heavy bird in a full dive opens the sea
        Throw(Crown, {P, Along, 0, 0.75 + 0.35 * Tall, 0.75 * Tall, Any(0, 1)});
    // Foam where the sheet leaves the water.
    for (int32 I = 0; I < int32(26 * Power); ++I) {
        const double A = Any(0, UE_TWO_PI), R = 0.55 * Tall;
        const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
        Throw(Mist, {P + Way * R, Along + Way * Any(0.5, 1.6) + FVector(0, 0, Any(1, 2.6)), 0,
                     Any(0.4, 0.8), Any(0.1, 0.26) * Tall, Any(0, 1)});
    }
    // The crown: a ring of drops outwards.
    for (int32 I = 0; I < int32(330 * Power); ++I) {
        const double A = Any(0, UE_TWO_PI), Out = Any(1.6, 3.6) * Tall;
        const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
        const double Up = Any(2.4, 5.6) * Tall;
        Throw(Drop, {P + Way * 0.3, Along + Way * Out + FVector(0, 0, Up), 0,
                     2 * Up / kGravity * Any(0.9, 1.2), Fine(0.005, 0.018), Any(0, 1)});
    }
    // The plume: a narrow column that rises a moment later, where the hole closes.
    for (int32 I = 0; I < int32(270 * Power); ++I) {
        const double Up = Any(4, 10.5) * Tall, A = Any(0, UE_TWO_PI), Out = Any(0, 0.9);
        Throw(Drop,
              {P, Along + FVector(Out * FMath::Cos(A), Out * FMath::Sin(A), Up), -Any(0.05, 0.16),
               2 * Up / kGravity * Any(0.9, 1.1), Fine(0.005, 0.02), Any(0, 1)});
    }
    for (int32 I = 0; I < int32(34 * Power); ++I) {
        const double Up = Any(1.5, 9) * Tall, A = Any(0, UE_TWO_PI), Out = Any(0, 1.3);
        Throw(Mist,
              {P, Along + FVector(Out * FMath::Cos(A), Out * FMath::Sin(A), Up), -Any(0, 0.14),
               2 * Up / kGravity * Any(0.9, 1.4), Any(0.2, 0.5) * Tall, Any(0, 1)});
    }
}

void AArelaSplash::Burst(const arela::Vec3 &At, const arela::Vec3 &Velocity, double Power) {
    const FVector P(At.x, At.y, World->GetSea().height(At.x, At.y, 0));
    const FVector Along(Velocity.x * 0.45, Velocity.y * 0.45, 0);
    // No crown: a few sheets of water torn into drops, each to a side and at a moment of its own.
    const double Tall = FMath::Sqrt(Power), Turn = Any(0, UE_TWO_PI);
    const int32 Sheets = 4 + int32(Any(0, 4));
    for (int32 K = 0; K < Sheets; ++K) {
        const double Middle = Turn + (K + Any(-0.4, 0.4)) * UE_TWO_PI / Sheets, Late = Any(0, 0.12);
        const double Out = Any(0.4, 1.7) * Tall, Up = Any(0.9, 2.9) * Tall, Wide = Any(0.15, 0.5);
        for (int32 I = int32(Any(25, 60) * Power); I > 0; --I) {
            const double A = Middle + Wide * Any(-1, 1), Share = Any(0.25, 1);
            const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
            Throw(Drop, {P + Way * Any(0.1, 0.25) * Tall,
                         Along * Any(0.3, 1) + (Way * Out + FVector(0, 0, Up)) * Share, -Late,
                         2 * Up * Share / kGravity * Any(0.9, 1.2), Fine(0.004, 0.014), Any(0, 1)});
        }
        const FVector Way(FMath::Cos(Middle), FMath::Sin(Middle), 0);
        Throw(Mist, {P + Way * 0.15 * Tall, Along * 0.5 + (Way * Out + FVector(0, 0, Up)) * 0.6,
                     -Late, Any(0.25, 0.45), Any(0.1, 0.2) * Tall, Any(0, 1)});
    }
    // What the body and the wings drag along.
    for (int32 I = 0; I < int32(110 * Power); ++I) {
        const double Up = Any(0.8, 3.6) * Tall;
        Throw(Drop, {P, Along * Any(0.7, 1.5) + FVector(Any(-0.6, 0.6), Any(-0.6, 0.6), Up) * Tall,
                     -Any(0, 0.25), 2 * Up / kGravity, Fine(0.004, 0.014), Any(0, 1)});
    }
    for (int32 I = 0; I < 10; ++I) { // a broken ring of foam round it
        const double A = Any(0, UE_TWO_PI);
        const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
        Throw(Mist, {P + Way * 0.3 * Tall, Along * 0.2 + Way * 0.6 + FVector(0, 0, Any(0.2, 0.6)),
                     0, Any(0.3, 0.6), Any(0.07, 0.15) * Tall, Any(0, 1)});
    }
}

void AArelaSplash::Drip(const arela::Vec3 &At, const arela::Vec3 &Velocity) {
    const FVector P(At.x + Any(-0.08, 0.08), At.y + Any(-0.08, 0.08), At.z - 0.05);
    Throw(Drop, {P, FVector(Velocity.x, Velocity.y, Velocity.z) * Any(0.75, 0.95), 0, Any(0.4, 0.9),
                 Fine(0.005, 0.014), Any(0, 1)});
}

void AArelaSplash::Skim(const arela::Vec3 &At, const arela::Vec3 &Velocity, double Strength,
                        double Seconds) {
    const FVector P(At.x, At.y, World->GetSea().height(At.x, At.y, 0));
    const FVector Along(Velocity.x, Velocity.y, 0);
    for (int32 I = int32(90 * Strength * Seconds + Any(0, 1)); I > 0; --I) {
        const double Up = Any(0.5, 2.3), Any1 = Any(-0.7, 0.7), Any2 = Any(-0.7, 0.7);
        Throw(Drop, {P - Along * Any(0, Seconds), Along * Any(0.1, 0.5) + FVector(Any1, Any2, Up),
                     0, 2 * Up / kGravity * 1.1, Fine(0.005, 0.017), Any(0, 1)});
    }
    if (Any(0, 1) < 16 * Strength * Seconds)
        Throw(Mist, {P - Along * Any(0, Seconds), Along * 0.12 + FVector(0, 0, Any(0.3, 0.9)), 0,
                     Any(0.3, 0.6), Any(0.07, 0.16), Any(0, 1)});
}

void AArelaSplash::Thread(const arela::Vec3 &From, const arela::Vec3 &To, double Strength) {
    const arela::Vec3 Middle = (From + To) * 0.5, Way = To - From;
    const double Metres = arela::length(Way) / FMath::Max(GetWorld()->GetDeltaSeconds(), 1e-3f);
    Throw(Threads, {FVector(Middle.x, Middle.y, Middle.z), FVector(Way.x, Way.y, Way.z), 0,
                    FMath::Min(6 / FMath::Max(Metres, 1.0), 0.3), 0.035, 0.12 * Strength});
}

void AArelaSplash::Wrap(const arela::Vec3 &Ahead, const arela::Vec3 &Right, double Wide) {
    const FVector Along(Ahead.x, Ahead.y, Ahead.z), Across(Right.x, Right.y, Right.z);
    Bits[Wisps].Reset();
    for (int32 I = 0; I < kMost[Wisps]; ++I) {
        // From one wing tip to the other, denser over the body, and left behind little by little.
        const double Out = (2.0 * I / (kMost[Wisps] - 1) - 1) * Any(0.5, 1);
        const FVector Puff(Any(-0.06, 0.06), Any(-0.06, 0.06), Any(-0.06, 0.1));
        Throw(Wisps, {(Across * 0.5 * Out + Along * Any(-0.22, 0.16) + Puff) * Wide,
                      (Puff * 5 - Along * Any(0.1, 0.8)) * Wide, -Any(0, 0.1), Any(0.55, 0.75),
                      Any(0.17, 0.27) * Wide, Any(0, 1)});
    }
}

void AArelaSplash::Bubble(const arela::Vec3 &At, const arela::Vec3 &Velocity, int32 Count) {
    const FVector Speed(Velocity.x, Velocity.y, Velocity.z);
    for (int32 I = 0; I < Count; ++I) {
        const FVector Off(Any(-0.16, 0.16), Any(-0.16, 0.16), Any(-0.12, 0.12));
        Throw(Bubbles, {FVector(At.x, At.y, At.z) + Off - Speed * Any(0, 0.05),
                        Speed * Any(0, 0.35), 0, Any(0.8, 2.2), Fine(0.004, 0.018), Any(0, 1)});
    }
}

void AArelaSplash::Tick(float Seconds) {
    Super::Tick(Seconds);
    const auto *Player = GetWorld()->GetFirstPlayerController();
    if (Shown.IsEmpty() || !Player || !Player->PlayerCameraManager)
        return;
    Measure();
    for (const auto &Part : Shown)
        Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0))
            ->SetScalarParameterValue("Day", GetDay());
    const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
    for (int32 K = 0; K < Kinds; ++K) {
        TArray<FBit> &All = Bits[K];
        Shown[K]->SetVisibility((!All.IsEmpty() && (K == Bubbles || !bUnder)) || IsWarming());
        if (All.IsEmpty())
            continue;
        TArray<FTransform> Places;
        TArray<float> Numbers;
        for (int32 I = All.Num() - 1; I >= 0; --I) {
            FBit &B = All[I];
            B.Age += Seconds;
            if (B.Age < 0) // has not begun
                continue;
            if (K == Bubbles) {
                B.Speed +=
                    (FVector(0, 0, 0.5 + 9 * B.Size) - B.Speed) * FMath::Min(Seconds * 5, 1.f);
                const double Wobble = 0.25 * FMath::Sin(B.Age * 14 + B.Seed * 50);
                B.At += (B.Speed + FVector(Wobble, -Wobble, 0)) * Seconds;
                if (B.At.Z > World->GetSea().height(B.At.X, B.At.Y, 0) - 0.03)
                    B.Age = B.Life + 1;
            } else if (K == Mist || K == Drop) {
                B.Speed.Z -= kGravity * Seconds;
                B.Speed *= FMath::Exp(-Seconds * (K == Mist ? 1.1 : 0.25));
                B.At += B.Speed * Seconds;
            } else if (K == Wisps)
                B.At += B.Speed * Seconds;
            if (B.Age > B.Life)
                All.RemoveAtSwap(I);
        }
        for (int32 I = 0; I < kMost[K]; ++I) {
            const FBit *B = All.IsValidIndex(I) && All[I].Age >= 0 ? &All[I] : nullptr;
            if (!B) {
                Places.Add(FTransform(FQuat::Identity, Eye, FVector::ZeroVector));
                Numbers.Append({1, 0});
                continue;
            }
            const float Old = B->Age / B->Life;
            const FVector Where = K == Wisps ? Carried + B->At : B->At;
            const FVector At = Frame::ToUnreal({Where.X, Where.Y, Where.Z});
            if (K == Crown) {
                const double Up = FMath::Sin(UE_DOUBLE_PI * FMath::Pow(Old, 0.7));
                const double Wide = B->Size * (0.55 + 1.25 * FMath::Sqrt(Old));
                Places.Add(FTransform(FQuat(FVector::UpVector, B->Seed * 6), At - FVector(0, 0, 12),
                                      FVector(Wide, Wide, FMath::Max(0.02, 1.5 * B->Size * Up))));
            } else if (K == Threads) {
                const FVector Way = Frame::Direction({B->Speed.X, B->Speed.Y, B->Speed.Z});
                Places.Add(FTransform(FRotationMatrix::MakeFromZX(Way, Eye - At).ToQuat(), At,
                                      FVector(1, B->Size * (1 + 4 * Old), Way.Size())));
                // Not across the face of the camera.
                Numbers.Append(
                    {Old, float(B->Seed * FMath::SmoothStep(60.0, 220.0, FVector::Dist(Eye, At)))});
                continue;
            } else {
                // Drops stretch along their way.
                const FVector To = Eye - At;
                const FVector Way = Frame::Direction({B->Speed.X, B->Speed.Y, B->Speed.Z});
                const bool bLong = K == Drop && Way.SizeSquared() > 1;
                const FQuat Turn =
                    (bLong ? FRotationMatrix::MakeFromXZ(To, Way) : FRotationMatrix::MakeFromX(To))
                        .ToQuat();
                const double Size = B->Size * (K == Mist || K == Wisps ? 1 + 2.4 * Old : 1);
                Places.Add(FTransform(
                    Turn, At,
                    FVector(1, Size,
                            bLong ? Size * (1 + 0.22 * FMath::Min(Way.Size(), 9.0)) : Size)));
            }
            Numbers.Append({Old, float(B->Seed)});
        }
        Shown[K]->BatchUpdateInstancesTransforms(0, Places, true, false, true);
        Shown[K]->SetCustomData(0, kMost[K] - 1, Numbers);
        // Not the whole render state: made anew in every frame, it stalls all the threads.
        Shown[K]->UpdateBounds();
        Shown[K]->MarkRenderTransformDirty();
    }
}

void AArelaSplash::Look(UCameraComponent &Camera, double Surface) {
    double Depth = Surface - Camera.GetComponentLocation().Z / 100;
    if (IsWarming())
        Depth = FMath::Max(Depth, 1.0);
    const auto *Player = GetWorld()->GetFirstPlayerController();
    const bool bNow = Depth > 0 && Player && Player->GetViewTarget() == Camera.GetOwner();
    // Coming out, the surface goes down over the glass and water runs off it for a moment.
    Film = bNow ? 1 : FMath::Max(0.0, Film - GetWorld()->GetDeltaSeconds() / 0.3);
    Camera.PostProcessBlendWeight = Depth > 0 || Film > 0 ? 1 : 0;
    if (bUnder != bNow) {
        // The spray of the coast is drawn over everything: from under water it would show for
        // hundreds of metres.
        bUnder = bNow;
        for (TActorIterator<AArelaSea> It(GetWorld()); It; ++It)
            It->ForEachComponent<UInstancedStaticMeshComponent>(
                false, [this](auto *Spray) { Spray->SetVisibility(!bUnder); });
    }
    if (Camera.PostProcessBlendWeight == 0)
        return;
    if (Camera.PostProcessSettings.WeightedBlendables.Array.IsEmpty())
        Camera.PostProcessSettings.AddBlendable(Under, 1);
    Under->SetScalarParameterValue("Level", Depth);
    Under->SetScalarParameterValue("Glass", 0.8 * (Depth > 0 ? 1 : Film));
    Under->SetScalarParameterValue("Film", Depth > 0 ? 0 : Film);
    // The light as it goes on in the water, and how much there is.
    const FVector Bent(Shines.X / 1.33, Shines.Y / 1.33,
                       FMath::Sqrt(1 - FMath::Square(Shines.Size2D() / 1.33)));
    Under->SetVectorParameterValue("Sun", FLinearColor(Bent));
    Under->SetScalarParameterValue("Glow", 0.225 * Lux);
}

void AArelaSplash::Measure() {
    for (TActorIterator<AActor> It(GetWorld()); It && Lights.IsEmpty(); ++It)
        It->ForEachComponent<UDirectionalLightComponent>(
            false, [this](auto *Light) { Lights.Add(Light); });
    double Most = -1, Height = -90;
    Lux = 0.3; // stars
    for (const UDirectionalLightComponent *Light : Lights) {
        const FVector To = -Light->GetForwardVector();
        const double Here = Light->IsVisible() ? Light->Intensity * FMath::Max(0.0, To.Z) : 0;
        Lux += Here;
        if (Here > Most) {
            Most = Here;
            Shines = To;
        }
        if (Light->Intensity > 1000) // the sun; the moon has a few lux at most
            Height = FMath::RadiansToDegrees(FMath::Asin(To.Z));
    }
    Lux += 400 * FMath::Pow(10, FMath::Min(Height, 0.0) / 2.9); // twilight
}
