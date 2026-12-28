#include "ArelaSea.h"

#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Derived.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Frame.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "RuntimeMesh.h"
#include "StaticMeshResources.h"
#include "Tasks/Task.h"
#include "TextureResource.h"
#include "arela/mirror.h"

#include <algorithm>
#include <array>

DEFINE_LOG_CATEGORY_STATIC(LogArelaSea, Log, All);

namespace {

// The grid: levels of 2 kHalf x 2 kHalf cells around the camera, each with cells twice as large.
constexpr int32 kHalf = 64, kLevels = 14;
constexpr double kCell = 0.25;     // m, for a camera under kFineHeight
constexpr double kFineHeight = 60; // m
constexpr double kAnchor = 64;     // m
constexpr double kGravity = 9.81;  // m/s2
constexpr int32 kColumns = 2 * arela::Ocean::kMaxWaves, kRows = 13;
constexpr int32 kPuffs = 600;
constexpr int32 kPast = 24; // steps of one second that fill an empty window of foam

UTexture2D *MakeTexture(int32 W, int32 H, EPixelFormat Format, int32 Mips, TextureAddress Address,
                        TextureFilter Filter) {
    UTexture2D *T = UTexture2D::CreateTransient(W, H, Format);
    T->SRGB = false;
    T->NeverStream = true;
    T->AddressX = T->AddressY = Address;
    T->Filter = Filter;
    T->LODGroup = TEXTUREGROUP_World; // anisotropic
    FTexturePlatformData *Platform = T->GetPlatformData();
    // It comes with whatever the memory had, and LoadMap draws a picture before the first Tick.
    FByteBulkData &First = Platform->Mips[0].BulkData;
    FMemory::Memzero(First.Lock(LOCK_READ_WRITE), First.GetBulkDataSize());
    First.Unlock();
    for (int32 M = 1; M < Mips; ++M) {
        auto *Mip = new FTexture2DMipMap(FMath::Max(W >> M, 1), FMath::Max(H >> M, 1), 1);
        Platform->Mips.Add(Mip);
        Mip->BulkData.Lock(LOCK_READ_WRITE);
        void *Bytes = Mip->BulkData.Realloc(int64(Mip->SizeX) * Mip->SizeY *
                                            GPixelFormats[Format].BlockBytes);
        FMemory::Memzero(Bytes, Mip->BulkData.GetBulkDataSize());
        Mip->BulkData.Unlock();
    }
    return T;
}

template <typename T> void FillMip(UTexture2D *Texture, int32 Mip, const TArray<T> &Pixels) {
    FByteBulkData &Bulk = Texture->GetPlatformData()->Mips[Mip].BulkData;
    FMemory::Memcpy(Bulk.Lock(LOCK_READ_WRITE), Pixels.GetData(), Pixels.Num() * sizeof(T));
    Bulk.Unlock();
}

// Copies the pixels to the GPU; the array lives until the render thread has read it.
template <typename T> void Upload(UTexture2D *Texture, int32 Mip, int32 Side, TArray<T> &&Pixels) {
    auto *Kept = new TArray<T>(MoveTemp(Pixels));
    auto *Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Side, Kept->Num() / Side);
    Texture->UpdateTextureRegions(Mip, 1, Region, Side * sizeof(T), sizeof(T),
                                  reinterpret_cast<uint8 *>(Kept->GetData()),
                                  [Kept](uint8 *, const FUpdateTextureRegion2D *R) {
                                      delete Kept;
                                      delete R;
                                  });
}

// ---- Tiling noise -------------------------------------------------------------------------------

uint32 Hash(uint32 X, uint32 Y, uint32 Seed) {
    uint32 H = X * 374761393u + Y * 668265263u + Seed * 2147483647u;
    H = (H ^ (H >> 13)) * 1274126177u;
    H = (H ^ (H >> 15)) * 2246822519u;
    return H ^ (H >> 16);
}
float Unit(uint32 H) { return H * (1.f / 4294967296.f); }

float ValueNoise(float U, float V, int32 Period, uint32 Seed) {
    const float X = U * Period, Y = V * Period;
    const int32 I = FMath::FloorToInt(X), J = FMath::FloorToInt(Y);
    const auto At = [&](int32 A, int32 B) {
        return Unit(Hash((A % Period + Period) % Period, (B % Period + Period) % Period, Seed));
    };
    const float A = X - I, B = Y - J;
    const float S = A * A * A * (A * (A * 6 - 15) + 10), T = B * B * B * (B * (B * 6 - 15) + 10);
    return FMath::Lerp(FMath::Lerp(At(I, J), At(I + 1, J), S),
                       FMath::Lerp(At(I, J + 1), At(I + 1, J + 1), S), T);
}

float Fbm(float U, float V, int32 Period, int32 Octaves, uint32 Seed) {
    float Sum = 0, Weight = 0.5f;
    for (int32 O = 0; O < Octaves; ++O, Period *= 2, Weight *= 0.5f)
        Sum += Weight * ValueNoise(U, V, Period, Seed + O);
    return Sum;
}

// Distance to the walls between random cells: 0 on a wall.
float Walls(float U, float V, int32 Period, uint32 Seed) {
    const float X = U * Period, Y = V * Period;
    const int32 I = FMath::FloorToInt(X), J = FMath::FloorToInt(Y);
    float First = 9, Second = 9;
    for (int32 B = J - 1; B <= J + 1; ++B)
        for (int32 A = I - 1; A <= I + 1; ++A) {
            const uint32 H =
                Hash((A % Period + Period) % Period, (B % Period + Period) % Period, Seed);
            const float D = FMath::Sqrt(FMath::Square(A + Unit(H) - X) +
                                        FMath::Square(B + Unit(H * 48271u + 11) - Y));
            if (D < First) {
                Second = First;
                First = D;
            } else if (D < Second) {
                Second = D;
            }
        }
    return Second - First;
}

// Replaces each value by its rank, so that "above 1 - c" covers a share c of the texture.
void Equalise(TArray<float> &V) {
    TArray<int32> Order;
    Order.SetNumUninitialized(V.Num());
    for (int32 I = 0; I < V.Num(); ++I)
        Order[I] = I;
    Order.Sort([&V](int32 A, int32 B) { return V[A] < V[B]; });
    for (int32 I = 0; I < V.Num(); ++I)
        V[Order[I]] = float(I) / V.Num();
}

// Red: lace of foam. Green: fine bubbles. Blue: broad patches. Alpha: ragged edges. The waves break
// by it, so the field keeps a copy for the bird.
UTexture2D *PaintNoise(arela::ShoreField &Field) {
    constexpr int32 N = 1024, Mips = 11;
    TArray<float> C[4];
    for (TArray<float> &A : C)
        A.SetNumUninitialized(N * N);
    ParallelFor(N, [&C](int32 Row) {
        for (int32 Col = 0; Col < N; ++Col) {
            const float U0 = (Col + 0.5f) / N, V0 = (Row + 0.5f) / N;
            // Bent twice, so that the cells look torn and not like a honeycomb.
            const float U = U0 + 0.10f * (Fbm(U0, V0, 5, 5, 1) - 0.5f);
            const float V = V0 + 0.10f * (Fbm(U0, V0, 5, 5, 11) - 0.5f);
            const float Patch = Fbm(U0, V0, 4, 5, 21);
            const float Large = FMath::Exp(-7 * Walls(U, V, 9, 31));
            const float Middle = FMath::Exp(-6 * Walls(U, V, 23, 41));
            const float Small = FMath::Exp(-5 * Walls(U, V, 61, 51));
            const int32 I = Row * N + Col;
            C[0][I] = Large * 0.8f + Middle * 0.55f + Small * 0.3f + 1.5f * Patch +
                      0.35f * Fbm(U0, V0, 64, 3, 61);
            C[1][I] = FMath::Exp(-5 * Walls(U, V, 97, 71)) * 0.6f + Fbm(U0, V0, 24, 5, 81) * 1.6f;
            C[2][I] = Fbm(U, V, 4, 6, 91);
            C[3][I] = Fbm(U, V, 14, 5, 101);
        }
    });
    ParallelFor(4, [&C](int32 I) { Equalise(C[I]); });
    UTexture2D *T = MakeTexture(N, N, PF_B8G8R8A8, Mips, TA_Wrap, TF_Default);
    for (int32 M = 0, S = N; M < Mips; ++M, S /= 2) {
        TArray<FColor> Pixels;
        Pixels.SetNumUninitialized(S * S);
        for (int32 I = 0; I < S * S; ++I)
            Pixels[I] = FColor(uint8(C[0][I] * 255.f + 0.5f), uint8(C[1][I] * 255.f + 0.5f),
                               uint8(C[2][I] * 255.f + 0.5f), uint8(C[3][I] * 255.f + 0.5f));
        FillMip(T, M, Pixels);
        if (M == 0) {
            std::vector<std::array<uint8, 4>> Copy;
            for (const FColor &P : Pixels)
                Copy.push_back({P.R, P.G, P.B, P.A});
            Field.set_pattern(std::move(Copy));
        }
        const int32 H = S / 2;
        for (TArray<float> &A : C)
            for (int32 R = 0; R < H; ++R)
                for (int32 K = 0; K < H; ++K) {
                    const int32 I = 2 * R * S + 2 * K;
                    A[R * H + K] = (A[I] + A[I + 1] + A[I + S] + A[I + S + 1]) / 4;
                }
    }
    T->UpdateResource();
    return T;
}

// ---- Numbers of the weather ---------------------------------------------------------------------

// Wind that raises such a wind sea. That of the storm is for the birds: its foam is of its waves.
double SeaWind(const arela::Weather &W) {
    return FMath::Max(FMath::Min(W.wind_mps + 0.5 * W.gust_mps, 12.0),
                      FMath::Sqrt(W.windsea_hs_m * kGravity / 0.24));
}
// Mean square slope of the whole sea surface (Cox and Munk, 1954).
double SlopeVariance(const arela::Weather &W) { return 0.003 + 0.00512 * SeaWind(W); }
// Share of the surface under breaking waves (Monahan and O'Muircheartaigh, 1980).
double Whitecaps(const arela::Weather &W) {
    return FMath::Min(3.84e-6 * FMath::Pow(SeaWind(W), 3.41), 0.08);
}
double WaveSlopes(const arela::Ocean &O) {
    double Sum = 0;
    for (const arela::Wave &W : O.waves())
        Sum += FMath::Square(W.amplitude * W.k) / 2;
    return Sum;
}
// Values above which a Gaussian spends a share P of its time.
double Exceeded(double P) {
    double Low = 0, High = 6;
    for (int32 I = 0; I < 40; ++I) {
        const double Mid = (Low + High) / 2;
        (0.5 * std::erfc(Mid / UE_DOUBLE_SQRT_2) > P ? Low : High) = Mid;
    }
    return Low;
}

} // namespace

// ---- Ripples ------------------------------------------------------------------------------------

// Four tiles of short waves with their real speeds, by a Fourier transform on a worker thread. Red
// and green: slope to the east and to the north. Blue: its square, which gives the roughness of the
// detail that the mip maps lose. The last tile stands in, from far away, for the wind waves of the
// Ocean: those are two dozen, and from the air so few make a weave.
struct FSeaRipples {
    static constexpr int32 N = 256, kMips = 9, kTurn = 4096;
    static constexpr double Tile[4] = {211, 29, 3.7, 530};                         // m
    static constexpr double Low[4] = {0, 3.0, 22, 0}, High[4] = {3.0, 22, 170, 0}; // rad/m

    struct FMode {
        float Kx, Ky, K, Omega, Re, Im, Weight;
    };
    TArray<FMode> Modes[4];
    TArray<TArray<uint64>> Pixels[4];
    float Cos[kTurn], Sin[kTurn];
    UE::Tasks::FTask Work;
    struct FLook {
        double FarStrength = 0;
        double Split = 0.15; // rad/m, between the swell and the waves of the wind
        double Strength = 1; // root of the slope variance for each unit of ln k
        double Cut = 0;      // the longest ripples: where the waves of the Ocean stop
        FVector2D To = FVector2D::ZeroVector;
        bool operator==(const FLook &) const = default;
    };
    FLook Wanted, Look; // by the game, and the one the worker has

    FSeaRipples() {
        for (int32 I = 0; I < kTurn; ++I)
            FMath::SinCos(&Sin[I], &Cos[I], float(I * UE_DOUBLE_TWO_PI / kTurn));
        for (int32 T = 0; T < 4; ++T) {
            Modes[T].SetNumZeroed(N * N);
            for (int32 I = 0; I < N * N; ++I) {
                const int32 A = I % N, B = I / N;
                FMode &M = Modes[T][I];
                const double Dk = UE_DOUBLE_TWO_PI / Tile[T];
                M.Kx = Dk * (A < N / 2 ? A : A - N);
                M.Ky = Dk * (B < N / 2 ? B : B - N);
                M.K = FMath::Sqrt(M.Kx * M.Kx + M.Ky * M.Ky);
                M.Omega =
                    FMath::Sqrt(kGravity * M.K + 7.4e-5 * M.K * M.K * M.K); // with capillarity
                const float R =
                    FMath::Sqrt(-2 * FMath::Loge(Unit(Hash(A, B, 2 * T + 200)) + 1e-9f));
                const float P = Unit(Hash(A, B, 2 * T + 201)) * UE_TWO_PI;
                M.Re = R * FMath::Cos(P);
                M.Im = R * FMath::Sin(P);
            }
        }
    }

    // Wavelets of 0.4 to 3 m carry the most: with the same slope at every size water looks like
    // cloud.
    static double Shape(double K) {
        return 0.45 + 1.9 * FMath::Exp(-FMath::Square(FMath::Loge(K / 5) / 1.1));
    }

    void Tune(int32 T) {
        for (FMode &M : Modes[T]) {
            const double Limit = 0.42 * N * UE_DOUBLE_TWO_PI / Tile[T];
            M.Weight = 0;
            if (M.K <= 0 || M.K > Limit)
                continue;
            const double L = FMath::Loge(M.K);
            const auto Edge = [L](double K) {
                const double E = FMath::Loge(K);
                return FMath::SmoothStep(E - 0.35, E + 0.35, L);
            };
            const double Bottom = T == 0   ? FMath::Max(Look.Cut, 3 * UE_DOUBLE_TWO_PI / Tile[0])
                                  : T == 3 ? Look.Split
                                           : Low[T];
            const double Share =
                Edge(Bottom) * (1 - Edge(T == 3 ? FMath::Max(Look.Cut, 0.3) : High[T]));
            const double Ahead = (M.Kx * Look.To.X + M.Ky * Look.To.Y) / M.K;
            // The longer ripples run with the wind, the shortest go almost everywhere.
            const double Half = FMath::Max(0.5 + 0.5 * Ahead, 0.0); // rounding can go under 0
            const double Spread = T == 2
                                      ? FMath::Square(Half) / (UE_DOUBLE_TWO_PI * 0.375)
                                      : FMath::Pow(Half, 7.0) / (UE_DOUBLE_TWO_PI * 3432 / 16384);
            // Variance of the height of the mode for a flat spectrum of slopes over ln k.
            const double Dk = UE_DOUBLE_TWO_PI / Tile[T];
            const double E =
                Share * Spread * Dk * Dk / FMath::Pow(M.K, 4.0) * (T == 3 ? 1.0 : Shape(M.K));
            M.Weight = FMath::Sqrt(E / 4); // two directions, complex amplitudes of variance 2
        }
    }

    static void Transform(TArray<float> &Re, TArray<float> &Im) { // inverse, along the columns
        TArray<float> Re2, Im2;
        Re2.SetNumUninitialized(N * N);
        Im2.SetNumUninitialized(N * N);
        for (int32 Half = N / 2, Step = 1; Half >= 1; Half /= 2, Step *= 2) {
            for (int32 J = 0; J < Half; ++J) {
                const float Angle = UE_TWO_PI * J * Step / N;
                const float C = FMath::Cos(Angle), S = FMath::Sin(Angle);
                for (int32 K = 0; K < Step; ++K) {
                    const float *RESTRICT Ar = &Re[(J * Step + K) * N];
                    const float *RESTRICT Ai = &Im[(J * Step + K) * N];
                    const float *RESTRICT Br = Ar + Half * Step * N;
                    const float *RESTRICT Bi = Ai + Half * Step * N;
                    float *RESTRICT Pr = &Re2[(2 * J * Step + K) * N];
                    float *RESTRICT Pi = &Im2[(2 * J * Step + K) * N];
                    float *RESTRICT Qr = Pr + Step * N;
                    float *RESTRICT Qi = Pi + Step * N;
                    for (int32 I = 0; I < N; ++I) {
                        const float X = Ar[I] - Br[I], Y = Ai[I] - Bi[I];
                        Pr[I] = Ar[I] + Br[I];
                        Pi[I] = Ai[I] + Bi[I];
                        Qr[I] = C * X - S * Y;
                        Qi[I] = C * Y + S * X;
                    }
                }
            }
            Swap(Re, Re2);
            Swap(Im, Im2);
        }
    }

    static void Turn(TArray<float> &A) {
        for (int32 R = 0; R < N; ++R)
            for (int32 C = R + 1; C < N; ++C)
                Swap(A[R * N + C], A[C * N + R]);
    }

    void Make(int32 T, double Time) {
        const TArray<FMode> &M = Modes[T];
        TArray<float> Re, Im, Dx, Dy;
        for (TArray<float> *A : {&Re, &Im, &Dx, &Dy})
            A->SetNumUninitialized(N * N);
        for (int32 B = 0; B < N; ++B)
            for (int32 A = 0; A < N; ++A) {
                const FMode &P = M[B * N + A], &Q = M[(N - B) % N * N + (N - A) % N];
                const double Phase = P.Omega * Time * (kTurn / UE_DOUBLE_TWO_PI);
                const int32 I = int32(int64(Phase) & (kTurn - 1));
                const float C = Cos[I], S = Sin[I];
                // h = p exp(-i w t) + conj(q) exp(i w t)
                const float Hr =
                    P.Weight * (P.Re * C + P.Im * S) + Q.Weight * (Q.Re * C + Q.Im * S);
                const float Hi =
                    P.Weight * (P.Im * C - P.Re * S) - Q.Weight * (Q.Im * C - Q.Re * S);
                // East in the real part of the result, north in the imaginary: the slope i k h and,
                // in texels, the sideways move i k h / |k| of the water of each wave.
                const int32 To = B * N + A;
                Re[To] = -P.Kx * Hi - P.Ky * Hr;
                Im[To] = P.Kx * Hr - P.Ky * Hi;
                const float Side = P.K > 0 ? float(N / Tile[T]) / P.K : 0;
                Dx[To] = Re[To] * Side;
                Dy[To] = Im[To] * Side;
            }
        for (int32 Pass = 0; Pass < 2; ++Pass) {
            Transform(Re, Im);
            Transform(Dx, Dy);
            for (TArray<float> *A : {&Re, &Im, &Dx, &Dy})
                Turn(*A);
        }
        // Crests sharpen and troughs widen when each slope is taken from where its water came from.
        TArray<float> East, North, Square;
        for (TArray<float> *A : {&East, &North, &Square})
            A->SetNumUninitialized(N * N);
        const float Sharp = 1.3f * float(T == 3 ? Look.FarStrength : Look.Strength);
        for (int32 B = 0; B < N; ++B)
            for (int32 A = 0; A < N; ++A) {
                const int32 I = B * N + A;
                const float X = A - Sharp * Dx[I], Y = B - Sharp * Dy[I];
                const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
                const float U = X - X0, V = Y - Y0;
                const int32 A0 = X0 & (N - 1), A1 = (X0 + 1) & (N - 1);
                const int32 B0 = (Y0 & (N - 1)) * N, B1 = ((Y0 + 1) & (N - 1)) * N;
                const auto Read = [&](const TArray<float> &F) {
                    return FMath::Lerp(FMath::Lerp(F[B0 + A0], F[B0 + A1], U),
                                       FMath::Lerp(F[B1 + A0], F[B1 + A1], U), V);
                };
                East[I] = Read(Re);
                North[I] = Read(Im);
                Square[I] = East[I] * East[I] + North[I] * North[I];
            }
        Swap(Re, East);
        Swap(Im, North);
        Pixels[T].SetNum(kMips);
        for (int32 Mip = 0, S = N; Mip < kMips; ++Mip, S /= 2) {
            TArray<uint64> &Out = Pixels[T][Mip];
            Out.SetNumUninitialized(S * S);
            const auto Pack = [](float V) { return uint64(FMath::Clamp(V, 0.f, 1.f) * 65535.f); };
            for (int32 I = 0; I < S * S; ++I)
                Out[I] = Pack(Re[I] / 12 + 0.5f) | Pack(Im[I] / 12 + 0.5f) << 16 | // up to 6 and 72
                         Pack(Square[I] / 72) << 32;
            const int32 H = S / 2;
            for (TArray<float> *A : {&Re, &Im, &Square})
                for (int32 R = 0; R < H; ++R)
                    for (int32 C = 0; C < H; ++C) {
                        const int32 I = 2 * R * S + 2 * C;
                        (*A)[R * H + C] =
                            ((*A)[I] + (*A)[I + 1] + (*A)[I + S] + (*A)[I + S + 1]) / 4;
                    }
        }
    }

    void Start(double Time) {
        const bool bTune = !(Look == Wanted);
        Look = Wanted;
        Work = UE::Tasks::Launch(TEXT("ArelaRipples"), [this, Time, bTune] {
            ParallelFor(4, [this, Time, bTune](int32 T) {
                if (bTune)
                    Tune(T);
                Make(T, Time);
            });
        });
    }
};

// ---- The actor ----------------------------------------------------------------------------------

AArelaSea::AArelaSea() {
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera
    RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
    Lens = CreateDefaultSubobject<UPostProcessComponent>("Lens");
    Lens->SetupAttachment(RootComponent);
    Lens->bUnbound = true;
    Lens->Settings.bOverride_ScreenSpaceReflectionIntensity = true;
    Surface.Owner = this;
}

arela::Weather AArelaSea::StartWeather() {
    FString Name;
    FParse::Value(FCommandLine::Get(), TEXT("ArelaWeather="), Name);
    return Name == TEXT("calm")     ? arela::weather::calm()
           : Name == TEXT("nordes") ? arela::weather::nordes()
           : Name == TEXT("storm")  ? arela::weather::storm()
           : Name == TEXT("fog")    ? arela::weather::fog()
                                    : arela::weather::clearing();
}

void AArelaSea::PostInitializeComponents() {
    Super::PostInitializeComponents();
    if (!GetWorld()->IsGameWorld())
        return;
    // Of the screen and the sky: Lumen on the water costs more than the rest of the sea together.
    IConsoleManager::Get()
        .FindConsoleVariable(TEXT("r.Water.SingleLayer.Reflection"))
        ->Set(3, ECVF_SetByProjectSetting);
    LoadCoast();
    Noise = PaintNoise(Shore);
    Weather = Target = StartWeather();
    To = std::make_unique<arela::Ocean>(Weather, 1, &Shore);
    Ocean = std::make_unique<arela::Ocean>(*To);
    if (!FApp::CanEverRender())
        return;

    const double Began = FPlatformTime::Seconds();
    Data = MakeTexture(kColumns, kRows, PF_A32B32G32R32F, 1, TA_Clamp, TF_Nearest);
    Data->UpdateResource();
    Ripples = MakeShared<FSeaRipples>();
    for (int32 I = 0; I < 4; ++I) {
        RippleMaps.Add(MakeTexture(FSeaRipples::N, FSeaRipples::N, PF_A16B16G16R16,
                                   FSeaRipples::kMips, TA_Wrap, TF_Default));
        RippleMaps[I]->UpdateResource();
    }
    for (const FFoam &F : Foams)
        for (int32 I = 0; I < 2; ++I) {
            auto *Map = NewObject<UTextureRenderTarget2D>(this);
            Map->RenderTargetFormat = RTF_RGBA16f;
            Map->ClearColor = FLinearColor::Black;
            Map->AddressX = Map->AddressY = TA_Clamp;
            Map->Filter = TF_Bilinear;
            Map->InitAutoFormat(F.Size, F.Size);
            Map->UpdateResourceImmediate(true);
            FoamMaps.Add(Map);
        }

    Material = UMaterialInstanceDynamic::Create(
        LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/M_Sea.M_Sea")), this);
    auto *Foam =
        LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/M_SeaFoam.M_SeaFoam"));
    for (int32 I = 0; I < 2 * (kPast + 1); ++I)
        Pens.Add(UMaterialInstanceDynamic::Create(Foam, this));
    const auto Share = [this](UMaterialInstanceDynamic *M) {
        M->SetTextureParameterValue("Sea", Data);
        M->SetTextureParameterValue("Noise", Noise);
        M->SetTextureParameterValue("Shore", ShoreMap);
        M->SetTextureParameterValue("ShoreTiles", ShoreTiles);
    };
    Share(Material);
    for (UMaterialInstanceDynamic *Pen : Pens)
        Share(Pen);
    for (int32 I = 0; I < 4; ++I)
        Material->SetTextureParameterValue(FName(*FString::Printf(TEXT("Ripple%d"), I)),
                                           RippleMaps[I]);
    BuildMesh();
    Blend(0);
    FillData(0, {}); // for the picture that LoadMap draws before the first Tick
    Ripples->Start(0);
    UE_LOG(LogArelaSea, Display, TEXT("sea ready in %.1f s"), FPlatformTime::Seconds() - Began);
}

void AArelaSea::EndPlay(const EEndPlayReason::Type Reason) {
    if (Ripples)
        Ripples->Work.Wait();
    Super::EndPlay(Reason);
}

void AArelaSea::LoadCoast() {
    const FString Dir = DerivedDir() / TEXT("shore");
    if (!Shore.load(TCHAR_TO_UTF8(*Dir)))
        UE_LOG(LogArelaSea, Warning, TEXT("no shore field in %s: open sea everywhere"), *Dir);
    Rocks = Shore.rocks();
    for (int32 I = int32(Rocks.size()) - 1; I > 0; --I)
        std::swap(Rocks[I], Rocks[Random.RandRange(0, I)]);
    if (!FApp::CanEverRender())
        return;
    const auto Make = [](const auto &Texels, int32 W, int32 H, EPixelFormat Format,
                         TextureFilter Filter) {
        UTexture2D *T =
            MakeTexture(FMath::Max(W, 1), FMath::Max(H, 1), Format, 1, TA_Clamp, Filter);
        if (!Texels.empty()) {
            FByteBulkData &Bulk = T->GetPlatformData()->Mips[0].BulkData;
            FMemory::Memcpy(Bulk.Lock(LOCK_READ_WRITE), Texels.data(),
                            Texels.size() * sizeof(Texels[0]));
            Bulk.Unlock();
        }
        T->UpdateResource();
        return T;
    };
    const arela::ShoreField::Atlas A = Shore.atlas();
    ShoreMap = Make(A.texels, A.width, A.height, PF_A16B16G16R16, TF_Bilinear);
    ShoreTiles = Make(A.tiles, A.count, A.count, PF_A32B32G32R32F, TF_Nearest);
    AtlasHalf = A.half;
    FarRange = FVector2f(A.far_low, A.far_span);
    UE_LOG(LogArelaSea, Display, TEXT("shore: atlas of %d x %d, %d rocks"), A.width, A.height,
           int32(Rocks.size()));
}

void AArelaSea::BuildMesh() {
    // The vertices only carry their place in the grid; the material puts them around the camera.
    TArray<FVector3f> Positions;
    TArray<FVector2f> Places, Levels;
    TArray<uint32> Indices;
    for (int32 L = 0; L < kLevels; ++L) {
        const int32 Hole = L ? kHalf / 2 : 0, Side = 2 * kHalf + 1;
        TArray<int32> Index;
        Index.Init(INDEX_NONE, Side * Side);
        const auto Vertex = [&](int32 I, int32 J) {
            int32 &V = Index[(J + kHalf) * Side + I + kHalf];
            if (V == INDEX_NONE) {
                const double Cell = kCell * (1 << L);
                V = Positions.Add(FVector3f(Frame::ToUnreal({I * Cell, J * Cell, 0})));
                Places.Add(FVector2f(I, J));
                const bool bInner = Hole && FMath::Max(FMath::Abs(I), FMath::Abs(J)) == Hole;
                Levels.Add(FVector2f(L, bInner));
            }
            return uint32(V);
        };
        for (int32 J = -kHalf; J < kHalf; ++J)
            for (int32 I = -kHalf; I < kHalf; ++I) {
                if (I >= -Hole && I < Hole && J >= -Hole && J < Hole)
                    continue;
                const uint32 A = Vertex(I, J), B = Vertex(I + 1, J), C = Vertex(I, J + 1),
                             D = Vertex(I + 1, J + 1);
                Indices.Append({A, B, C, B, D, C});
            }
    }

    UStaticMesh *Mesh = NewObject<UStaticMesh>(this);
    Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, "Default"));
    Mesh->GetStaticMaterials().Last().UVChannelData = FMeshUVChannelInfo(1);
    Mesh->NeverStream = true;
    TUniquePtr<FStaticMeshRenderData> Render = MakeUnique<FStaticMeshRenderData>();
    Render->AllocateLODResources(1);
    FStaticMeshLODResources &Lod = Render->LODResources[0];
    Lod.VertexBuffers.PositionVertexBuffer.Init(Positions);
    FStaticMeshVertexBuffer &Buffer = Lod.VertexBuffers.StaticMeshVertexBuffer;
    Buffer.SetUseFullPrecisionUVs(true);
    Buffer.Init(Positions.Num(), 2);
    for (int32 I = 0; I < Positions.Num(); ++I) {
        Buffer.SetVertexTangents(I, FVector3f(1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, 0, 1));
        Buffer.SetVertexUV(I, 0, Places[I]);
        Buffer.SetVertexUV(I, 1, Levels[I]);
    }
    Lod.IndexBuffer.SetIndices(Indices, EIndexBufferStride::Force32Bit);
    FStaticMeshSection &Section = Lod.Sections.AddDefaulted_GetRef();
    Section.NumTriangles = Indices.Num() / 3;
    Section.MaxVertexIndex = Positions.Num() - 1;
    Lod.bBuffersInlined = true;
    Render->ScreenSize[0].Default = 1;
    Render->Bounds = FBoxSphereBounds(FBox(FVector(-3e7, -3e7, -3000), FVector(3e7, 3e7, 3000)));
    Mesh->SetRenderData(MoveTemp(Render));
    Mesh->InitResources();
    Mesh->CalculateExtendedBounds();

    auto *Part = NewObject<UStaticMeshComponent>(this);
    Part->SetMobility(EComponentMobility::Movable);
    Part->SetStaticMesh(Mesh);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetCastShadow(false);
    Part->bAffectDistanceFieldLighting = false;
    Part->SetupAttachment(RootComponent);
    Part->RegisterComponent();

    FRuntimeLod Square;
    Square.Positions = {{0, -50, -50}, {0, 50, -50}, {0, -50, 50}, {0, 50, 50}};
    Square.Normals.Init(FVector3f(1, 0, 0), 4);
    Square.Indices = {0, 1, 2, 1, 3, 2, 0, 2, 1, 1, 2, 3};
    auto *Look = UMaterialInstanceDynamic::Create(
        LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/M_Spray.M_Spray")), this);
    Look->SetTextureParameterValue("Noise", Noise);
    Drops = NewObject<UInstancedStaticMeshComponent>(this);
    Drops->SetMobility(EComponentMobility::Movable);
    Drops->SetStaticMesh(MakeRuntimeMesh(this, {Square}, Look));
    Drops->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Drops->SetCastShadow(false);
    Drops->NumCustomDataFloats = 2;
    Drops->SetupAttachment(RootComponent);
    TArray<FTransform> None;
    None.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), kPuffs);
    Drops->AddInstances(None, false, true);
    Drops->RegisterComponent();
    UE_LOG(LogArelaSea, Display, TEXT("sea grid: %d triangles"), Indices.Num() / 3);
}

void AArelaSea::Spray(double Now, double Seconds, const arela::Vec3 &Camera) {
    constexpr double Reach = 700; // m
    constexpr int32 Looks = 150;  // each one asks for a wave, some 2 us
    const FVector2D Eye(Camera.x, Camera.y);
    // Every rock is looked at some ten times a second; a crest that arrives there throws drops.
    for (int32 Seen = 0, Asked = 0; Seen < int32(Rocks.size()) && Asked < Looks; ++Seen) {
        const int32 Index = NextRock++ % int32(Rocks.size());
        const arela::ShoreField::Rock &R = Rocks[Index];
        if (FVector2D::DistSquared(FVector2D(R.x, R.y), Eye) > Reach * Reach)
            continue;
        if (const double *Last = Struck.Find(Index); Last && Now - *Last < 5)
            continue;
        ++Asked;
        const arela::Ocean::Strike S = Ocean->strike(R.x, R.y, Now);
        if (S.hit < 0.8 || S.age > 0.5)
            continue;
        Struck.Add(Index, Now);
        if (Random.FRand() > 0.35f) // the rest stay quiet for this wave
            continue;
        const double Power = S.hit * Random.FRandRange(0.3f, 1.3f);
        for (int32 K = 0; K < 9 && Puffs.Num() < kPuffs; ++K) {
            const double Up = FMath::Sqrt(2 * kGravity * Power * Random.FRandRange(0.4f, 2.f));
            const double Out = Random.FRandRange(0.3f, 2.5f);
            Puffs.Add({FVector(R.x + Random.FRandRange(-3.f, 3.f),
                               R.y + Random.FRandRange(-3.f, 3.f), 0.5),
                       FVector(R.out_x * Out + Random.FRandRange(-1.f, 1.f),
                               R.out_y * Out + Random.FRandRange(-1.f, 1.f), Up),
                       0, float(Up / kGravity * 2 * Random.FRandRange(0.8f, 1.3f)),
                       float((1 + 0.7 * Power) * Random.FRandRange(0.8f, 1.8f)), Random.FRand()});
        }
    }
    const arela::Weather W = arela::lerp(Weather, Target, Change);
    const double Towards = FMath::DegreesToRadians(W.wind_from_deg + 180);
    const FVector Air = FVector(FMath::Sin(Towards), FMath::Cos(Towards), 0) * W.wind_mps * 0.5;
    TArray<FTransform> Places;
    TArray<float> Numbers;
    for (int32 I = Puffs.Num() - 1; I >= 0; --I) {
        FPuff &P = Puffs[I];
        P.Age += Seconds;
        if (P.Age > P.Life) {
            Puffs.RemoveAtSwap(I);
            continue;
        }
        P.Speed.Z -= kGravity * Seconds;
        P.Speed += (Air - P.Speed) * FMath::Min(Seconds * 0.6, 1.0);
        P.At += P.Speed * Seconds;
    }
    for (int32 I = 0; I < kPuffs; ++I) {
        const FPuff *P = Puffs.IsValidIndex(I) ? &Puffs[I] : nullptr;
        const FVector At = P ? Frame::ToUnreal({P->At.X, P->At.Y, P->At.Z}) : FVector::ZeroVector;
        const float Old = P ? P->Age / P->Life : 1;
        Places.Add(
            FTransform((Frame::ToUnreal(Camera) - At).Rotation(), At,
                       P ? FVector(1, 1, 1.5) * (P->Size * (1 + 2.2 * Old)) : FVector::ZeroVector));
        Numbers.Append({Old, P ? P->Seed : 0});
    }
    Drops->BatchUpdateInstancesTransforms(0, Places, true, false, true);
    Drops->SetCustomData(0, kPuffs - 1, Numbers);
    // Not the whole render state: made anew in every frame, it stalls all the threads.
    Drops->UpdateBounds();
    Drops->MarkRenderTransformDirty();
}

void AArelaSea::SetWeather(const arela::Weather &Next, double Seconds) {
    if (Change < 1) {
        Waiting = Next;
        WaitingSeconds = Seconds;
        return;
    }
    From = std::move(To);
    Weather = Target;
    To = std::make_unique<arela::Ocean>(Next, 1, &Shore);
    Target = Next;
    Change = 0;
    ChangeSeconds = FMath::Max(Seconds, 1e-3);
}

void AArelaSea::Blend(double Seconds) {
    if (Change < 1) {
        Change = FMath::Min(Change + Seconds / ChangeSeconds, 1.0);
        Ocean = Change < 1 ? std::make_unique<arela::Ocean>(*From, *To, Change)
                           : std::make_unique<arela::Ocean>(*To);
    } else if (WaitingSeconds >= 0) {
        SetWeather(Waiting, WaitingSeconds);
        WaitingSeconds = -1;
    } else if (Frames > 0) {
        return;
    }
    const arela::Weather Now = arela::lerp(Weather, Target, Change);
    double Shortest = 0;
    for (const arela::Wave &W : Ocean->waves())
        Shortest = FMath::Max(Shortest, W.amplitude > 0.002 ? W.k : 0.0);
    const double Missing =
        FMath::Max(SlopeVariance(Now) - WaveSlopes(*Ocean), 0.4 * SlopeVariance(Now));
    FSeaRipples::FLook &Look = Ripples->Wanted;
    Look.Strength = FMath::Sqrt(Missing / FMath::Loge(700 / FMath::Clamp(Shortest, 0.2, 5.0)));
    const double Period = FMath::Max(2.0, 4.4 * FMath::Sqrt(Now.windsea_hs_m)); // as in the Ocean
    Look.Split =
        FMath::Clamp(0.8 * FMath::Square(UE_DOUBLE_TWO_PI / Period) / kGravity, 0.045, 0.15);
    double Slopes = 0;
    for (const arela::Wave &W : Ocean->waves())
        Slopes += !W.swell && W.k > Look.Split ? FMath::Square(W.amplitude * W.k) / 2 : 0;
    Look.FarStrength = FMath::Sqrt(Slopes / FMath::Loge(FMath::Max(Shortest, 0.3) / Look.Split));
    const double Towards = FMath::DegreesToRadians(Now.wind_from_deg + 180);
    Look.Cut = Shortest;
    Look.To = FVector2D(FMath::Sin(Towards), FMath::Cos(Towards));
}

FVector2D AArelaSea::RestOf(double X, double Y, double Now) const {
    FVector2D Rest(X, Y);
    for (int32 I = 0; I < 3; ++I) {
        const arela::Vec3 Off = Ocean->displacement(Rest.X, Rest.Y, Now);
        Rest = FVector2D(X - Off.x, Y - Off.y);
    }
    return Rest;
}

FVector2D AArelaSea::Follow(const arela::BirdState &Bird, const FVector (&Tips)[2],
                            TArray<FBirdRod> &&Rods, double Floats) {
    constexpr double Highest = 10;  // m, where the wake is not seen
    constexpr double Faintest = 28; // m, nor the reflection: arela/mirror.h
    const double Now = GetWorld()->GetTimeSeconds();
    Clear = 1e3;
    if (Bird.mode != arela::BirdMode::Underwater && Bird.pos.z < Faintest + 15)
        Clear = Bird.pos.z - Ocean->height(Bird.pos.x, Bird.pos.y, Now);
    const double Speed = FMath::Sqrt(FMath::Square(Bird.vel.x) + FMath::Square(Bird.vel.y));
    if (Bird.mode == arela::BirdMode::Underwater)
        LastUnder = Now;
    Mirrored = MoveTemp(Rods);
    if (Clear > Faintest)
        Mirrored.Reset();
    Afloat = Floats * (1 - FMath::SmoothStep(0.35, 0.8, Clear)) *
             (1 - FMath::SmoothStep(4.0, 12.0, Speed));
    arela::Wake::Tip Ends[2];
    for (int32 I = 0; I < 2; ++I) {
        const arela::Vec3 P = Frame::ToCore(Tips[I]);
        Ends[I] = {P.x, P.y, 1e3};
        if (Clear < Highest) {
            const FVector2D Rest = RestOf(P.x, P.y, Now);
            Ends[I] = {Rest.X, Rest.Y, P.z - Ocean->height(P.x, P.y, Now)};
        }
    }
    const bool bFlies =
        Bird.mode == arela::BirdMode::Flying || Bird.mode == arela::BirdMode::Diving;
    Wake.step(Now, Ends[0], Ends[1], Clear, bFlies ? Speed : 0);
    const arela::Wake::Point &Last = Wake.points()[0];
    return FVector2D(Last.foam[0], Last.foam[1]);
}

void AArelaSea::FillData(double Now, const arela::Vec3 &Camera) {
    const FVector2D Eye(Camera.x, Camera.y);
    const double Height = Camera.z;
    TArray<FVector4f> D;
    D.SetNumZeroed(kColumns * kRows);
    const auto At = [&D](int32 Row, int32 Col) -> FVector4f & { return D[Row * kColumns + Col]; };
    const arela::Weather W = arela::lerp(Weather, Target, Change);

    // The phases are worked out here in double, around the anchor, so that the GPU's floats stay
    // exact far from the origin and after hours of play.
    double Bend = 0, Lift = 0;
    // After the swell, the long waves of the wind: from afar the pixels read only those and the
    // swell.
    std::vector<arela::Wave> Waves = Ocean->waves();
    const auto Longs =
        std::stable_partition(Waves.begin(), Waves.end(), [this](const arela::Wave &V) {
            return V.swell || V.k <= Ripples->Wanted.Split;
        });
    double Tilts[2] = {0, 0}, Left = 0;
    for (auto V = Waves.begin(); V != Waves.end(); ++V)
        Tilts[V < Longs] += V->swell ? 0 : FMath::Square(V->amplitude * V->k);
    int32 Read = 0, ReadLong = 0;
    for (int32 I = 0; I < int32(Waves.size()); ++I) {
        const arela::Wave &V = Waves[I];
        const double Place = V.phase + V.k * (V.dir_x * Anchor.X + V.dir_y * Anchor.Y);
        At(0, I) =
            FVector4f(V.k * V.dir_x, V.k * V.dir_y, V.amplitude, V.steepness * V.amplitude / V.k);
        At(1, I) =
            FVector4f(std::remainder(Place - V.omega * Now, UE_DOUBLE_TWO_PI),
                      std::remainder(Place - V.omega * Before, UE_DOUBLE_TWO_PI), V.omega, V.k);
        // Waves that hardly tilt the water, for their group, fade out of the pixels' list; the
        // roughness takes them.
        const bool bLong = I < Longs - Waves.begin();
        const double Tilt = FMath::Square(V.amplitude * V.k);
        const double Kept =
            V.swell ? 1 // Scripts/shore.hlsl makes one wave of all of it
                    : FMath::SmoothStep(0.012, 0.03, Tilt / FMath::Max(Tilts[bLong], 1e-9));
        Left += Tilt * (1 - Kept * Kept) / 2;
        if (Kept > 0) {
            At(6, Read++) = FVector4f(At(0, I).X, At(0, I).Y, V.amplitude * Kept,
                                      FMath::FloorToDouble(V.steepness * 256) +
                                          FMath::Clamp(At(1, I).X / UE_TWO_PI + 0.5, 0.0, 0.9999));
            ReadLong += bLong;
        }
        Bend += FMath::Square(V.steepness * V.amplitude * V.k / (1 + 2.8 * V.k * V.k)) / 2;
        Lift += FMath::Square(V.amplitude) / 2;
    }

    const double Towards = FMath::DegreesToRadians(W.wind_from_deg + 180);
    const FVector2D Wind(FMath::Sin(Towards), FMath::Cos(Towards));
    // Tiles: angle, size along and across in metres, drift in m/s with the wind.
    const auto Tile = [&](int32 I, double Angle, double Along, double Across, double Drift) {
        const FVector2D U(FMath::Cos(Angle), FMath::Sin(Angle)), V(-U.Y, U.X);
        const FVector2D O = Anchor - Wind * Drift * Now;
        const double A = (O | U) / Along, B = (O | V) / Across;
        At(2, I) = FVector4f(U.X / Along, U.Y / Along, A - FMath::FloorToDouble(A), 0);
        At(3, I) = FVector4f(V.X / Across, V.Y / Across, B - FMath::FloorToDouble(B), 0);
    };
    const double Turns[6] = {0.05, 0.41, -0.13, -0.57, 0.27, 0.9};
    const double Sizes[6] = {1, 0.73, 1, 1.31, 1, 0.77};
    for (int32 I = 0; I < 6; ++I) {
        const double L = FSeaRipples::Tile[I / 2] * Sizes[I];
        Tile(I, Turns[I], L, L, 0);
    }
    const double Down = FMath::Atan2(Wind.Y, Wind.X);
    const double Blow = SeaWind(W);
    Tile(6, Down + 0.2, 2900, 1700, Blow * 0.6);
    Tile(7, Down - 0.5, 790, 530, Blow * 0.6);
    Tile(8, Down + 0.3, 31, 21, 0);
    Tile(9, Down - 0.7, 12.7, 9.1, 0);
    Tile(10, 1.1, 3.7, 3.7, 0);
    Tile(11, -0.21, FSeaRipples::Tile[3], FSeaRipples::Tile[3], 0);
    Tile(12, 0.33, 0.77 * FSeaRipples::Tile[3], 0.77 * FSeaRipples::Tile[3], 0);

    const double Caps = Whitecaps(W);
    // Higher up the cells grow with the pixels. Before they double, the finest level has already
    // taken the shape of the next one, so the change does not show.
    const double Doublings = FMath::Log2(FMath::Max(Height / kFineHeight, 1.0));
    const double Cell = kCell * FMath::Exp2(FMath::FloorToDouble(Doublings));
    At(4, 0) = FVector4f(Eye.X - Anchor.X, Eye.Y - Anchor.Y, kHalf, Cell);
    At(4, 1) = FVector4f(Waves.size(), FarRange.X, FarRange.Y, FMath::Fmod(Now, 1000.0));
    const arela::Ocean::Frame Swell = Ocean->frame(Anchor.X, Anchor.Y, Now);
    At(4, 2) = FVector4f(Shore.ahead_x(), Shore.ahead_y(), Swell.pulse, Ocean->swells());
    At(4, 3) = FVector4f(Swell.rank_x, Swell.rank_y, AtlasHalf, Swell.usual);
    At(4, 10) = FVector4f(Swell.grain_x, Swell.grain_y, 0, 0);
    for (int32 I = 0; I < 2; ++I)
        At(4, 4 + I) = FVector4f(Foams[I].Corner.X - Anchor.X, Foams[I].Corner.Y - Anchor.Y,
                                 1 / (Foams[I].Cell * Foams[I].Size), Foams[I].Cell);
    const double Patchy =
        FMath::GetMappedRangeValueClamped(FVector2D(2, 14), FVector2D(0.6, 0.25), Blow);
    At(4, 6) = FVector4f(Wind.X, Wind.Y, Blow, Patchy);
    At(4, 7) = FVector4f(FMath::Max(FMath::Sqrt(Bend), 1e-4), Exceeded(Caps),
                         FMath::Max(FMath::Sqrt(Lift), 1e-3), Caps);
    // What no texture holds: ripples of less than 4 cm, most of them already in their mip maps.
    const double Tiny =
        FMath::Square(Ripples->Wanted.Strength) * FMath::Loge(700.0 / 170) * 0.2 + 0.0003;
    At(4, 8) = FVector4f(Tiny + Left, 4 * FMath::Sqrt(Lift), Read, Ripples->Wanted.Strength);
    At(4, 9) = FVector4f(Anchor.X, Anchor.Y, Ripples->Wanted.FarStrength, ReadLong);

    const std::vector<arela::Wake::Point> &Trail = Wake.drawn();
    for (int32 I = 0; I < int32(Trail.size()); ++I) {
        const arela::Wake::Point &P = Trail[I];
        At(7, I) =
            FVector4f(P.x[0] - Anchor.X, P.y[0] - Anchor.Y, P.x[1] - Anchor.X, P.y[1] - Anchor.Y);
        At(8, I) = FVector4f(Now - P.t, P.press, P.foam[0], P.foam[1]);
    }
    const double Lead = Trail.empty() ? 1 : Trail[0].t - Now;
    // The last one: how closed the sky is, as in ArelaSky.cpp.
    At(4, 15) = FVector4f(arela::Wake::kLead / Lead, arela::Wake::kLead, NearLand,
                          FMath::SmoothStep(0.55, 0.95, W.cloud));
    const std::vector<arela::Wake::Circle> Groups = Wake.groups();
    FBox2D Whole(ForceInit);
    for (int32 I = 0; I < int32(Groups.size()); ++I) {
        const arela::Wake::Circle &C = Groups[I];
        const FVector2D Middle(C.x - Anchor.X, C.y - Anchor.Y);
        At(9, I) = FVector4f(
            Middle.X, Middle.Y, C.r,
            FMath::Min(arela::Wake::kGroup, int32(Trail.size()) - 1 - I * arela::Wake::kGroup));
        if (C.r > 0)
            Whole += FBox2D(Middle - C.r, Middle + C.r);
    }
    if (Whole.bIsValid)
        At(4, 12) = FVector4f(Whole.GetCenter().X, Whole.GetCenter().Y, Whole.GetExtent().Size(),
                              Groups.size());

    // From the camera, as the pixels know their place best.
    const auto Seen = [&Camera](const FVector &P, double Extra) {
        const arela::Vec3 V = Frame::ToCore(P) - Camera;
        return FVector4f(V.x, V.y, V.z, Extra);
    };
    FBox Bird(ForceInit);
    for (const FBirdRod &R : Mirrored) {
        Bird += R.A;
        Bird += R.B;
    }
    arela::Mirror Image;
    if (Bird.IsValid) {
        const auto *Player = GetWorld()->GetFirstPlayerController();
        const FMinimalViewInfo View = Player->PlayerCameraManager->GetCameraCacheView();
        int32 Wide = 16, High = 9;
        Player->GetViewportSize(Wide, High);
        const double Below = FMath::Atan(FMath::Tan(FMath::DegreesToRadians(View.FOV / 2)) * High /
                                         FMath::Max(Wide, 1));
        const arela::Vec3 Middle = Frame::ToCore(Bird.GetCenter());
        // 6 degrees over the edge of the picture, so that the wings fit.
        Image = arela::mirror(
            Camera, Middle, Middle.z - Clear,
            Below - FMath::DegreesToRadians(FRotator::NormalizeAxis(View.Rotation.Pitch) + 6));
    }
    const FVector Shift = Frame::ToUnreal(Image.shift);
    for (int32 I = 0; I < Mirrored.Num(); ++I) {
        const FBirdRod &R = Mirrored[I];
        At(10, I) = Seen(R.A + Shift, R.RadiusA / 100);
        At(11, I) = Seen(R.B + Shift, R.RadiusB / 100);
        At(12, I) = FVector4f(R.PaleA, R.PaleB, 0, 0);
    }
    if (Bird.IsValid) {
        At(4, 13) = Seen(Bird.GetCenter() + Shift, Bird.GetExtent().Size() / 100 + 0.1);
        // Half out of the water, with its wings folded, it would be a pale slab, all at once.
        const double Out = FMath::Max(Afloat, FMath::SmoothStep(0.1, 0.6, Clear)) *
                           FMath::SmoothStep(0.0, 0.5, Now - LastUnder);
        At(4, 14) = FVector4f(Mirrored.Num(), Image.strength * Out, Afloat, Image.stretch);
    }

    for (int32 L = 0; L < kLevels; ++L) {
        const double Step = 2 * Cell * (1 << L);
        At(5, L) = FVector4f(FMath::FloorToDouble(Eye.X / Step) * Step - Anchor.X,
                             FMath::FloorToDouble(Eye.Y / Step) * Step - Anchor.Y,
                             L ? 0 : FMath::Frac(Doublings), kCell * (1 << L));
    }
    Upload(Data, 0, kColumns, MoveTemp(D));
}

// The reflections of the screen know the sky only as far as the edge of the picture. Beyond, the
// water takes it from the capture of the sky light. Over the open sea the capture alone is enough,
// with no step between the two; near land the cliffs have to be mirrored.
void AArelaSea::MirrorLand(const FVector2D &Eye, double Seconds) {
    constexpr double Near = 500, Far = 1000, Step = 100; // m
    double Land = Far;
    for (double R = 0; R < Land; R += Step)
        for (int32 I = 0; I < 16; ++I) {
            const double A = I * UE_DOUBLE_TWO_PI / 16;
            if (Shore.at(Eye.X + R * FMath::Cos(A), Eye.Y + R * FMath::Sin(A)).distance < 0) {
                Land = R;
                break;
            }
        }
    const double Wanted = 1 - FMath::SmoothStep(Near, Far, Land);
    NearLand =
        Frames == 0 ? Wanted : NearLand + (Wanted - NearLand) * (1 - FMath::Exp(-Seconds / 1.5));
    Lens->Settings.ScreenSpaceReflectionIntensity = 100 * NearLand; // under 1 the pass is left out
}

void AArelaSea::DrawFoam(int32 Window, UMaterialInstanceDynamic *Pen, const FVector2D &Shift,
                         double Seconds, double Ago) {
    FFoam &F = Foams[Window];
    Pen->SetTextureParameterValue("Before", FoamMaps[2 * Window + F.Last]);
    Pen->SetScalarParameterValue("N", 4 + Window);
    Pen->SetVectorParameterValue("Data", FLinearColor(Shift.X, Shift.Y, Seconds, Ago));
    F.Last = 1 - F.Last;
    UKismetRenderingLibrary::DrawMaterialToRenderTarget(this, FoamMaps[2 * Window + F.Last], Pen);
}

void AArelaSea::Tick(float Seconds) {
    Super::Tick(Seconds);
    const APlayerController *Player = GetWorld()->GetFirstPlayerController();
    if (!Material || !Player || !Player->PlayerCameraManager)
        return;
    const arela::Vec3 Camera = Frame::ToCore(Player->PlayerCameraManager->GetCameraLocation());
    const FVector2D Eye(Camera.x, Camera.y);
    const double Now = GetWorld()->GetTimeSeconds();
    Blend(Seconds);

    // Each window moves by whole cells, so its old contents are copied without blur.
    Anchor =
        FVector2D(FMath::FloorToDouble(Eye.X / kAnchor), FMath::FloorToDouble(Eye.Y / kAnchor)) *
        kAnchor;
    FVector2D Shift[2];
    bool bDraw[2];
    for (int32 I = 0; I < 2; ++I) {
        FFoam &F = Foams[I];
        const FVector2D Corner =
            FVector2D(FMath::FloorToDouble(Eye.X / F.Cell), FMath::FloorToDouble(Eye.Y / F.Cell)) *
                F.Cell -
            FVector2D(1, 1) * (F.Cell * F.Size / 2);
        Shift[I] = (Corner - F.Corner) / (F.Cell * F.Size);
        F.Waited += Seconds;
        // They take turns, one per frame.
        bDraw[I] = Frames % 2 == I || Shift[I].GetAbsMax() > 0.25;
        if (bDraw[I])
            F.Corner = Corner;
    }
    FillData(Now, Camera);
    MirrorLand(Eye, Seconds);
    for (int32 I = 0; I < 2; ++I) {
        if (!bDraw[I])
            continue;
        const int32 First = I * (kPast + 1);
        if (Shift[I].GetAbsMax() > 0.25) {
            for (int32 S = kPast; S > 0; --S)
                DrawFoam(I, Pens[First + S], S == kPast ? FVector2D(9, 9) : FVector2D::ZeroVector,
                         1, S);
            Shift[I] = FVector2D::ZeroVector;
        }
        DrawFoam(I, Pens[First], Shift[I], FMath::Min(Foams[I].Waited, 0.2), 0);
        Foams[I].Waited = 0;
        Material->SetTextureParameterValue(I ? "FoamFar" : "FoamNear",
                                           FoamMaps[2 * I + Foams[I].Last]);
    }

    Ripples->Work.Wait();
    for (int32 T = 0; T < 4; ++T)
        for (int32 Mip = 0; Mip < Ripples->Pixels[T].Num(); ++Mip)
            Upload(RippleMaps[T], Mip, FSeaRipples::N >> Mip, MoveTemp(Ripples->Pixels[T][Mip]));
    Ripples->Start(Now);

    if (!Rocks.empty())
        Spray(Now, Seconds, Camera);
    if (++Frames == 30 && FParse::Param(FCommandLine::Get(), TEXT("ArelaSeaCheck")))
        CheckGpu(Now);
    if (Frames % 80 == 70 && FParse::Param(FCommandLine::Get(), TEXT("ArelaSeaCheck")))
        GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
    Before = Now;
}

void AArelaSea::CheckGpu(double Now) {
    constexpr int32 N = 64;
    constexpr float Raised = 50; // the canvas cuts negative numbers
    auto *Map = NewObject<UTextureRenderTarget2D>(this);
    Map->RenderTargetFormat = RTF_RGBA32f;
    Map->InitAutoFormat(N, N);
    Map->UpdateResourceImmediate(true);
    auto *Pen = UMaterialInstanceDynamic::Create(
        LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/M_SeaCheck.M_SeaCheck")),
        this);
    Pen->SetTextureParameterValue("Sea", Data);
    Pen->SetTextureParameterValue("Noise", Noise);
    Pen->SetTextureParameterValue("Shore", ShoreMap);
    Pen->SetTextureParameterValue("ShoreTiles", ShoreTiles);
    UKismetRenderingLibrary::DrawMaterialToRenderTarget(this, Map, Pen);
    TArray<FLinearColor> Pixels;
    Map->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
    const arela::Vec3 Camera = Frame::ToCore(
        GetWorld()->GetFirstPlayerController()->PlayerCameraManager->GetCameraLocation());
    double Worst = 0, Highest = 0;
    for (int32 I = 0; I < Pixels.Num(); ++I) {
        const double X = Camera.x + ((I % N + 0.5) / N - 0.5) * 40;
        const double Y = Camera.y + ((I / N + 0.5) / N - 0.5) * 40;
        const FLinearColor P = Pixels[I] - FLinearColor(Raised, Raised, Raised);
        Worst = FMath::Max(Worst, FMath::Abs(P.B - Ocean->height(X + P.R, Y + P.G, Now)));
        Highest = FMath::Max(Highest, FMath::Abs(double(P.B)));
    }
    UE_LOG(LogArelaSea, Display, TEXT("GPU against Ocean::height: worst %.1f mm, waves to %.2f m"),
           Worst * 1000, Highest);
}
