#include "ArelaSky.h"
#include "ArelaBird.h"

#include "ArelaSea.h"
#include "ArelaWorld.h"
#include "Async/ParallelFor.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "ShaderCompiler.h"
#include "UObject/ConstructorHelpers.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaSky, Log, All);

namespace {

constexpr double kLatitude = 43.75, kLongitude = -7.9;

struct FKind {
    const TCHAR *Key;
    arela::Weather (*Make)();
    EWord Name;
};
const FKind kKinds[] = {
    {TEXT("clearing"), arela::weather::clearing, EWord::Clearing},
    {TEXT("nordes"), arela::weather::nordes, EWord::Nordes},
    {TEXT("calm"), arela::weather::calm, EWord::Calm},
    {TEXT("fog"), arela::weather::fog, EWord::Fog},
    {TEXT("storm"), arela::weather::storm, EWord::Storm},
};
constexpr int32 kKindCount = UE_ARRAY_COUNT(kKinds);

int32 KindOf(const FString &Key) {
    for (int32 I = 0; I < kKindCount; ++I)
        if (Key.Equals(kKinds[I].Key, ESearchCase::IgnoreCase))
            return I;
    return 0;
}

double Step(double A, double B, double V) { return FMath::SmoothStep(A, B, V); }

// Light of a clear sky with its sun on level ground (lux), by the height of the sun.
double Daylight(double Degrees) {
    static const double Heights[] = {-18, -12, -9, -6, -3, 0, 3, 6, 10, 20, 30, 60};
    static const double Lux[] = {5e-3, 0.2,  3,     24,    230,   850,
                                 3500, 8000, 16000, 38000, 60000, 1.05e5};
    if (Degrees <= Heights[0])
        return Lux[0];
    for (int32 I = 1; I < int32(UE_ARRAY_COUNT(Lux)); ++I)
        if (Degrees < Heights[I])
            return FMath::Exp(
                FMath::Lerp(FMath::Loge(Lux[I - 1]), FMath::Loge(Lux[I]),
                            (Degrees - Heights[I - 1]) / (Heights[I] - Heights[I - 1])));
    return Lux[UE_ARRAY_COUNT(Lux) - 1];
}

// Full moon, in lux: the real one gives 0.25. This one is brighter so that the numbers stay in the
// comfortable range of the renderer; the exposure takes it back.
constexpr double kMoonLux = 7;
// Stops that a night stays under what the eye would open to: with none, moonlight is an afternoon,
// and brighter than the dusk before it.
constexpr double kNight = 1.75;

} // namespace

Heavens::FLight Heavens::Light(const FBodies &B, double Closed) {
    const double SunHeight = FMath::RadiansToDegrees(FMath::Asin(B.Sun.z));
    const double MoonHeight = FMath::RadiansToDegrees(FMath::Asin(B.Moon.z));
    FLight L;
    // The sun lights the air until it is well under the horizon; then the moon takes over.
    // Clouds and fog spread it and stay lit longer: with an early night on top, the dusk would
    // swell.
    L.Dark = Step(3 + 3 * Closed, 9 + 3 * Closed, -SunHeight);
    // Without a moon the stars take its place: a dim light from high up, so that no night is black.
    // A rising moon only grazes the ground: it takes over little by little.
    const double Shining = FMath::Pow(B.MoonLit, 1.6) * Step(-1, 18, MoonHeight);
    L.Stars = 1 - Step(0.1, 0.8, Shining);
    L.MoonLux = kMoonLux * L.Dark * FMath::Max(Shining, 0.25);
    L.Lux = Daylight(SunHeight) * FMath::Lerp(1.0, 0.19, Closed) + 0.9 + L.MoonLux * 0.8;
    L.Bright = FMath::Log2(L.Lux / 2.5) - 0.3 - L.Dark * (1.1 + 0.4 * Closed);
    return L;
}

EWord Heavens::Name(double Day) {
    const arela::Vec3 Sun = At(Day).Sun;
    const double Height = FMath::RadiansToDegrees(FMath::Asin(Sun.z));
    // In an hour the sun moves up to eleven degrees: at that pace neither end of the day is
    // skipped.
    if (Sun.x > 0) // to the east
        return Height < -9    ? EWord::Night
               : Height < 6   ? EWord::Sunrise
               : Sun.x > 0.45 ? EWord::Morning
                              : EWord::Midday;
    return Height < -12    ? EWord::Night
           : Height < -1   ? EWord::Dusk
           : Height < 10.5 ? EWord::Sunset
           : Sun.x < -0.2  ? EWord::Afternoon
                           : EWord::Midday;
}

namespace {

// ---- Noise --------------------------------------------------------------------------------------

uint32 Mix(int32 X, int32 Y, int32 Z, uint32 Seed) {
    uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Z) * 2246822519u +
               Seed * 3266489917u;
    H = (H ^ (H >> 13)) * 1274126177u;
    H = (H ^ (H >> 15)) * 2246822519u;
    return H ^ (H >> 16);
}
float Unit(uint32 H) { return H / 4294967296.0f; }
int32 Wrap(int32 I, int32 N) { return ((I % N) + N) % N; }

// Gradient noise that repeats every N cells, about -1 to 1. P in cells.
float Waves(const FVector3f &P, int32 N, uint32 Seed) {
    const int32 X = FMath::FloorToInt(P.X), Y = FMath::FloorToInt(P.Y), Z = FMath::FloorToInt(P.Z);
    const FVector3f F(P.X - X, P.Y - Y, P.Z - Z);
    const auto Fade = [](float T) { return T * T * T * (T * (T * 6 - 15) + 10); };
    const auto Corner = [&](int32 I, int32 J, int32 K) {
        const uint32 H = Mix(Wrap(X + I, N), Wrap(Y + J, N), Wrap(Z + K, N), Seed);
        const float A = Unit(H) * UE_TWO_PI, C = 2 * Unit(H * 2654435761u) - 1;
        const float S = FMath::Sqrt(1 - C * C);
        return (F.X - I) * S * FMath::Cos(A) + (F.Y - J) * S * FMath::Sin(A) + (F.Z - K) * C;
    };
    const float U = Fade(F.X), V = Fade(F.Y), W = Fade(F.Z);
    const auto Face = [&](int32 K) {
        return FMath::Lerp(FMath::Lerp(Corner(0, 0, K), Corner(1, 0, K), U),
                           FMath::Lerp(Corner(0, 1, K), Corner(1, 1, K), U), V);
    };
    return FMath::Lerp(Face(0), Face(1), W) * 1.6f;
}

// 1 at scattered points, 0 far from them: round heads. Repeats every N cells.
float Heads(const FVector3f &P, int32 N, uint32 Seed) {
    const int32 X = FMath::FloorToInt(P.X), Y = FMath::FloorToInt(P.Y), Z = FMath::FloorToInt(P.Z);
    float Near = 1;
    for (int32 I = -1; I <= 1; ++I)
        for (int32 J = -1; J <= 1; ++J)
            for (int32 K = -1; K <= 1; ++K) {
                const uint32 H = Mix(Wrap(X + I, N), Wrap(Y + J, N), Wrap(Z + K, N), Seed);
                const FVector3f At(X + I + Unit(H), Y + J + Unit(H * 2654435761u),
                                   Z + K + Unit(H * 1597334677u));
                Near = FMath::Min(Near, FVector3f::DistSquared(At, P));
            }
    return 1 - FMath::Sqrt(Near);
}

// Values to bytes, evenly spread from 0 to 255: a threshold then cuts an exact share.
TArray<uint8> Even(const TArray<float> &In) {
    TArray<int32> Order;
    Order.SetNumUninitialized(In.Num());
    for (int32 I = 0; I < In.Num(); ++I)
        Order[I] = I;
    Order.Sort([&In](int32 A, int32 B) { return In[A] < In[B]; });
    TArray<uint8> Out;
    Out.SetNumUninitialized(In.Num());
    for (int32 I = 0; I < In.Num(); ++I)
        Out[Order[I]] = uint8(int64(I) * 256 / In.Num());
    return Out;
}

// Values to bytes, from the lowest to the highest once the rare ends are cut.
TArray<uint8> Stretch(const TArray<float> &In) {
    double Sum = 0, Square = 0;
    for (float V : In) {
        Sum += V;
        Square += V * V;
    }
    const double Mean = Sum / In.Num();
    const double Wide = 2.3 * FMath::Sqrt(Square / In.Num() - Mean * Mean);
    TArray<uint8> Out;
    Out.SetNumUninitialized(In.Num());
    for (int32 I = 0; I < In.Num(); ++I)
        Out[I] = uint8(FMath::Clamp((In[I] - Mean) / Wide * 0.5 + 0.5, 0.0, 1.0) * 255);
    return Out;
}

template <typename T> void Fill(FTexture2DMipMap &Mip, const TArray<T> &Data) {
    FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Data.GetData(), Data.Num() * sizeof(T));
    Mip.BulkData.Unlock();
}

UVolumeTexture *Solid(int32 N, TArray<uint8> Data) {
    auto *Texture = UVolumeTexture::CreateTransient(N, N, N, PF_G8);
    Texture->SRGB = false;
    Texture->NeverStream = true;
    Texture->Filter = TF_Trilinear;
    Texture->AddressMode = TA_Wrap;
    TIndirectArray<FTexture2DMipMap> &Mips = Texture->GetPlatformData()->Mips;
    Fill(Mips[0], Data);
    for (int32 M = N / 2; M >= 4; M /= 2) {
        TArray<uint8> Half;
        Half.SetNumUninitialized(M * M * M);
        const int32 W = M * 2;
        for (int32 Z = 0; Z < M; ++Z)
            for (int32 Y = 0; Y < M; ++Y)
                for (int32 X = 0; X < M; ++X) {
                    int32 Sum = 4;
                    for (int32 C = 0; C < 8; ++C)
                        Sum += Data[((2 * Z + C / 4) * W + 2 * Y + C / 2 % 2) * W + 2 * X + C % 2];
                    Half[(Z * M + Y) * M + X] = uint8(Sum / 8);
                }
        auto *Mip = new FTexture2DMipMap(M, M, M);
        Mips.Add(Mip);
        Mip->BulkData.Lock(LOCK_READ_WRITE);
        Mip->BulkData.Realloc(int64(M) * M * M);
        Mip->BulkData.Unlock();
        Fill(*Mip, Half);
        Data = MoveTemp(Half);
    }
    Texture->UpdateResource();
    return Texture;
}

UTexture2D *Flat(int32 N, TArray<FColor> Data) {
    auto *Texture = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
    Texture->SRGB = false;
    Texture->NeverStream = true;
    Texture->Filter = TF_Trilinear;
    Texture->AddressX = Texture->AddressY = TA_Wrap;
    TIndirectArray<FTexture2DMipMap> &Mips = Texture->GetPlatformData()->Mips;
    Fill(Mips[0], Data);
    for (int32 M = N / 2; M >= 1; M /= 2) {
        TArray<FColor> Half;
        Half.SetNumUninitialized(M * M);
        for (int32 Y = 0; Y < M; ++Y)
            for (int32 X = 0; X < M; ++X) {
                FIntVector4 Sum(2, 2, 2, 2);
                for (int32 C = 0; C < 4; ++C) {
                    const FColor &V = Data[(2 * Y + C / 2) * M * 2 + 2 * X + C % 2];
                    Sum = Sum + FIntVector4(V.R, V.G, V.B, V.A);
                }
                Half[Y * M + X] = FColor(Sum.X / 4, Sum.Y / 4, Sum.Z / 4, Sum.W / 4);
            }
        auto *Mip = new FTexture2DMipMap(M, M, 1);
        Mips.Add(Mip);
        Mip->BulkData.Lock(LOCK_READ_WRITE);
        Mip->BulkData.Realloc(int64(M) * M * sizeof(FColor));
        Mip->BulkData.Unlock();
        Fill(*Mip, Half);
        Data = MoveTemp(Half);
    }
    Texture->UpdateResource();
    return Texture;
}

// ---- Stars --------------------------------------------------------------------------------------

struct FStar {
    float Hours, Degrees, Magnitude; // right ascension, declination
};
// The ones that make the figures people know: Orion, the Plough, Cassiopeia...
const FStar kStars[40] = {
    {6.752f, -16.72f, -1.46f}, {14.261f, 19.18f, -.05f}, {18.616f, 38.78f, .03f},
    {5.278f, 46.00f, .08f},    {5.242f, -8.20f, .13f},   {7.655f, 5.22f, .34f},
    {5.919f, 7.41f, .5f},      {19.846f, 8.87f, .77f},   {4.599f, 16.51f, .85f},
    {16.490f, -26.43f, .96f},  {13.420f, -11.16f, .97f}, {7.755f, 28.03f, 1.14f},
    {22.961f, -29.62f, 1.16f}, {20.690f, 45.28f, 1.25f}, {10.139f, 11.97f, 1.35f},
    {7.577f, 31.89f, 1.58f},   {5.419f, 6.35f, 1.64f},   {5.438f, 28.61f, 1.65f},
    {5.604f, -1.20f, 1.69f},   {5.679f, -1.94f, 1.77f},  {5.533f, -.30f, 2.23f},
    {5.796f, -9.67f, 2.09f},   {11.062f, 61.75f, 1.79f}, {11.031f, 56.38f, 2.37f},
    {11.897f, 53.69f, 2.44f},  {12.257f, 57.03f, 3.31f}, {12.900f, 55.96f, 1.77f},
    {13.399f, 54.93f, 2.04f},  {13.792f, 49.31f, 1.86f}, {2.530f, 89.26f, 1.98f},
    {14.845f, 74.16f, 2.08f},  {.675f, 56.54f, 2.23f},   {.153f, 59.15f, 2.27f},
    {.945f, 60.72f, 2.47f},    {1.430f, 60.24f, 2.68f},  {1.907f, 63.67f, 3.37f},
    {11.818f, 14.57f, 2.13f},  {20.370f, 40.26f, 2.2f},  {19.512f, 27.96f, 3.1f},
    {9.460f, -8.66f, 1.98f},
};

UTexture2D *StarList() {
    auto *Texture = UTexture2D::CreateTransient(64, 1, PF_A32B32G32R32F);
    Texture->SRGB = false;
    Texture->NeverStream = true;
    Texture->Filter = TF_Nearest;
    TArray<FVector4f> Data;
    Data.SetNumZeroed(64);
    for (int32 I = 0; I < 40; ++I) {
        const float A = kStars[I].Hours * UE_PI / 12,
                    D = FMath::DegreesToRadians(kStars[I].Degrees);
        Data[I] = FVector4f(FMath::Cos(D) * FMath::Cos(A), FMath::Cos(D) * FMath::Sin(A),
                            FMath::Sin(D), 1.8f * FMath::Pow(10, -0.28f * kStars[I].Magnitude));
    }
    Fill(Texture->GetPlatformData()->Mips[0], Data);
    Texture->UpdateResource();
    return Texture;
}

FLinearColor Four(const FVector &V, double W = 0) { return FLinearColor(V.X, V.Y, V.Z, W); }

} // namespace

// ---- Heavens ------------------------------------------------------------------------------------

// After P. Schlyter, "How to compute planetary positions": good to a few hundredths of a degree
// for the sun and to about a fifth for the moon.
namespace Heavens {

double Day(int32 Year, int32 Month, int32 Date, double Hour) {
    const auto Number = [](int32 Y, int32 M, int32 D) {
        return 367 * Y - 7 * (Y + (M + 9) / 12) / 4 + 275 * M / 9 + D - 730530;
    };
    // Summer time: from 1 h UT of the last Sunday of March to that of October.
    const auto LastSunday = [&](int32 M) {
        const int32 Last = Number(Year, M, 31);
        return Last - (Last + 5) % 7; // day 2 was a Sunday
    };
    const double Universal = Number(Year, Month, Date) + (Hour - 1) / 24;
    const bool bSummer =
        Universal >= LastSunday(3) + 1.0 / 24 && Universal < LastSunday(10) + 1.0 / 24;
    return Universal - (bSummer ? 1.0 / 24 : 0);
}

FBodies At(double D) {
    const auto Rad = [](double Degrees) {
        return FMath::DegreesToRadians(FMath::Fmod(Degrees, 360.0));
    };
    const auto Sin = [](double V) { return FMath::Sin(V); };
    const auto Cos = [](double V) { return FMath::Cos(V); };
    const double Tilt = Rad(23.4393 - 3.563e-7 * D);

    const double Ws = Rad(282.9404 + 4.70935e-5 * D), Ms = Rad(356.0470 + 0.9856002585 * D);
    const double Es = 0.016709 - 1.151e-9 * D;
    const double E0 = Ms + Es * Sin(Ms) * (1 + Es * Cos(Ms));
    const double SunLong = Ws + FMath::Atan2(FMath::Sqrt(1 - Es * Es) * Sin(E0), Cos(E0) - Es);

    const double N = Rad(125.1228 - 0.0529538083 * D), I = Rad(5.1454);
    const double W = Rad(318.0634 + 0.1643573223 * D), M = Rad(115.3654 + 13.0649929509 * D);
    constexpr double E = 0.0549;
    double Em = M + E * Sin(M) * (1 + E * Cos(M));
    for (int32 K = 0; K < 4; ++K)
        Em -= (Em - E * Sin(Em) - M) / (1 - E * Cos(Em));
    const double X = Cos(Em) - E, Y = FMath::Sqrt(1 - E * E) * Sin(Em);
    const double V = FMath::Atan2(Y, X) + W;
    const double Xh = Cos(N) * Cos(V) - Sin(N) * Sin(V) * Cos(I);
    const double Yh = Sin(N) * Cos(V) + Cos(N) * Sin(V) * Cos(I);
    const double Lm = N + W + M, Ls = Ms + Ws, Dm = Lm - Ls, F = Lm - N;
    const double MoonLong =
        FMath::Atan2(Yh, Xh) +
        Rad(-1.274 * Sin(M - 2 * Dm) + 0.658 * Sin(2 * Dm) - 0.186 * Sin(Ms) -
            0.059 * Sin(2 * M - 2 * Dm) - 0.057 * Sin(M - 2 * Dm + Ms) + 0.053 * Sin(M + 2 * Dm) +
            0.046 * Sin(2 * Dm - Ms) + 0.041 * Sin(M - Ms) - 0.035 * Sin(Dm) - 0.031 * Sin(M + Ms));
    const double MoonLat =
        FMath::Asin(Sin(V) * Sin(I)) + Rad(-0.173 * Sin(F - 2 * Dm) - 0.055 * Sin(M - F - 2 * Dm) -
                                           0.046 * Sin(M + F - 2 * Dm) + 0.033 * Sin(F + 2 * Dm));

    // Ecliptic to equatorial, then to the horizon of the coast.
    const auto Equatorial = [&](double Long, double Lat) {
        const double Ex = Cos(Lat) * Cos(Long), Ey = Cos(Lat) * Sin(Long), Ez = Sin(Lat);
        return arela::Vec3{Ex, Ey * Cos(Tilt) - Ez * Sin(Tilt), Ey * Sin(Tilt) + Ez * Cos(Tilt)};
    };
    const double Universal = (D - FMath::FloorToDouble(D)) * 360;
    const double Star = Ls + UE_DOUBLE_PI + Rad(Universal + kLongitude); // local sidereal time
    const double Phi = FMath::DegreesToRadians(kLatitude);
    // East, north and up of the three equatorial axes.
    FBodies B;
    B.EastX = {-Sin(Star), -Sin(Phi) * Cos(Star), Cos(Phi) * Cos(Star)};
    B.EastY = {Cos(Star), -Sin(Phi) * Sin(Star), Cos(Phi) * Sin(Star)};
    B.EastZ = {0, Cos(Phi), Sin(Phi)};
    const auto Local = [&B](const arela::Vec3 &P) {
        return B.EastX * P.x + B.EastY * P.y + B.EastZ * P.z;
    };
    const arela::Vec3 S = Equatorial(SunLong, 0), O = Equatorial(MoonLong, MoonLat);
    B.Sun = Local(S);
    B.Moon = Local(O);
    B.MoonLit = (1 - (S.x * O.x + S.y * O.y + S.z * O.z)) / 2;
    // The moon is near enough to look lower from the ground than from the centre of the Earth.
    B.Moon.z -= 1 / 60.3;
    B.Moon =
        B.Moon * (1 / FMath::Sqrt(B.Moon.x * B.Moon.x + B.Moon.y * B.Moon.y + B.Moon.z * B.Moon.z));
    return B;
}

} // namespace Heavens

// ---- Weather to sky -----------------------------------------------------------------------------

FSkyLook::FSkyLook(const arela::Weather &W) {
    const double Bank = 1 - Step(FMath::Loge(400.0), FMath::Loge(3000.0),
                                 FMath::Loge(W.visibility_m)); // fog lying on the sea
    const double Wet = Step(0.05, 0.8, W.rain), Heaped = Step(0.08, 0.45, W.cloud);
    Cover = FMath::Lerp(W.cloud, 0.93, Bank);
    Showers = FMath::Sqrt(FMath::Max(W.rain, 0.0)) * 0.42;
    const double Low = Step(0.25, 0.75, Bank);
    Base = FMath::Lerp(FMath::Lerp(1050.0, 720.0, Wet), 0.0, Low);
    Thickness = FMath::Lerp(FMath::Lerp(420.0, 1500.0, Heaped) + 500 * Wet, 230.0, Low);
    Sheet = FMath::Max(Step(0.6, 0.95, W.cloud), Bank);
    Dense = FMath::Lerp(FMath::Lerp(0.065, 0.030, Wet), 0.020, Low);
    Bite = FMath::Lerp(0.74, 0.22, Bank);
    Ice = 0.55 * (1 - Step(0.6, 0.9, W.cloud)) * FMath::Lerp(0.75, 1.0, Heaped);
    // Koschmieder: contrast falls to 2 % at the visibility. In fog the bank does that, not the
    // haze.
    const double Seen = FMath::Lerp(W.visibility_m, 60000.0, Bank);
    Haze = 3.912 / FMath::Max(Seen, 200.0);
    HazeHalf = FMath::Lerp(520.0, 380.0, Bank);
    Mist = Bank * 3.912 / FMath::Max(W.visibility_m, 60.0);
    MistHalf = Bank > 0 ? 45 : 360;
    // Wet north-easterlies hang a cloud on the ridge.
    const double Easterly = FMath::Cos(FMath::DegreesToRadians(W.wind_from_deg - 45));
    Cap = Step(0.5, 0.95, Easterly) * Step(3, 7, W.wind_mps) * (1 - Bank);
    Overcast = Step(0.55, 0.95, Cover) * FMath::Lerp(1.0, 0.8, Low);
}

FSkyLook FSkyLook::Between(const FSkyLook &A, const FSkyLook &B, double S) {
    if (S <= 0 || S >= 1)
        return S <= 0 ? A : B;
    // What the eye sees of fog and cloud goes by ratios: in 1/m, nothing would seem to happen until
    // the end and then all of it at once.
    const auto Ratio = [](double From, double To, double Least, double Way) {
        const double Now = FMath::Max(From, Least) *
                           FMath::Pow(FMath::Max(To, Least) / FMath::Max(From, Least), Way);
        return Now * FMath::Lerp(From > 0 ? 1.0 : 0.0, To > 0 ? 1.0 : 0.0, Way);
    };
    const double Way = Step(0, 1, S);
    // A bank of fog does not climb to become the clouds, or it would run over the camera in a
    // blink: one layer thins out where it is while the other forms in its place, and there is only
    // one.
    const bool bApart = FMath::Abs(A.Base - B.Base) > 500;
    FSkyLook L = S < 0.5 ? A : B;
    if (bApart) {
        const double Gone = S < 0.5 ? 2 * S : 2 - 2 * S;
        const double Depth = FMath::Max(L.Dense * L.Thickness, 0.05);
        L.Dense *= FMath::Pow(0.05 / Depth, Gone) * (1 - Step(0.7, 1, Gone));
        L.Cover *= 1 - 0.3 * Gone;
        L.Showers *= 1 - Step(0, 0.9, Gone);
    } else {
        const auto Mix = [&](double FSkyLook::*What) {
            L.*What = FMath::Lerp(A.*What, B.*What, Way);
        };
        for (const auto What :
             {&FSkyLook::Cover, &FSkyLook::Showers, &FSkyLook::Base, &FSkyLook::Thickness,
              &FSkyLook::Sheet, &FSkyLook::Cap, &FSkyLook::Bite})
            Mix(What);
        L.Dense = Ratio(A.Dense, B.Dense, 1e-5, Way);
    }
    L.Ice = FMath::Lerp(A.Ice, B.Ice, Way);
    L.Overcast = FMath::Lerp(A.Overcast, B.Overcast, Way);
    // The haze waits for the fog that takes its place, or the air would be clear for a moment.
    L.Haze = Ratio(A.Haze, B.Haze, 1e-6,
                   !bApart           ? Way
                   : A.Haze > B.Haze ? Step(0.2, 1, S)
                                     : Step(0, 0.8, S));
    L.HazeHalf = FMath::Lerp(A.HazeHalf, B.HazeHalf, Way);
    L.Mist = Ratio(A.Mist, B.Mist, 1e-4, Way);
    // Thin fog stands tall and settles as it thickens. A thin low one doubles so often on its way
    // down that the coarse cells of the volumetric fog under the sea shine over the horizon.
    const double Settled = A.MistHalf > B.MistHalf ? Step(0.5, 1, Way) : Step(0, 0.5, Way);
    L.MistHalf = A.MistHalf * FMath::Pow(B.MistHalf / A.MistHalf, Settled);
    return L;
}

// ---- The actor ----------------------------------------------------------------------------------

AArelaSky::AArelaSky() {
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera
    RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
    const auto Lamp = [this](const TCHAR *Name, int32 Index) {
        auto *L = CreateDefaultSubobject<UDirectionalLightComponent>(Name);
        L->SetupAttachment(RootComponent);
        L->SetMobility(EComponentMobility::Movable);
        L->bAtmosphereSunLight = true;
        L->AtmosphereSunLightIndex = Index;
        L->bPerPixelAtmosphereTransmittance = false; // see TransmittanceMinLightElevationAngle
        L->DynamicShadowDistanceMovableLight = 300000;
        L->bCastCloudShadows = true;
        L->CloudShadowExtent = 14; // km
        // Coarse, and blurred by r.VolumetricCloud.ShadowMap.SpatialFiltering: soft edges.
        L->CloudShadowMapResolutionScale = 1;
        L->CloudShadowOnAtmosphereStrength = 0.9f;
        return L;
    };
    Sun = Lamp(TEXT("Sun"), 0);
    Moon = Lamp(TEXT("Moon"), 1);
    // Wider than the real ones: the shadow of a cliff 500 m high ends softly on the sea.
    Sun->SetLightSourceAngle(1.2f);
    Moon->SetLightSourceAngle(6);

    Air = CreateDefaultSubobject<USkyAtmosphereComponent>("Atmosphere");
    Air->SetupAttachment(RootComponent);

    Clouds = CreateDefaultSubobject<UVolumetricCloudComponent>("Clouds");
    Clouds->SetupAttachment(RootComponent);
    Clouds->TracingMaxDistanceMode =
        EVolumetricCloudTracingMaxDistanceMode::DistanceFromPointOfView;
    Clouds->TracingMaxDistance = 55; // km
    Clouds->ShadowViewSampleCountScale = 1.4f;
    Clouds->StopTracingTransmittanceThreshold = 0.02f;
    Clouds->TracingStartMaxDistance = 55;
    Clouds->bUsePerSampleAtmosphericLightTransmittance = true;
    Clouds->SkyLightCloudBottomOcclusion = 0.45f;
    Clouds->ShadowTracingDistance = 1.6f;

    Ambient = CreateDefaultSubobject<USkyLightComponent>("SkyLight");
    Ambient->SetupAttachment(RootComponent);
    Ambient->SetMobility(EComponentMobility::Movable);
    Ambient->bRealTimeCapture = true;
    Ambient->bLowerHemisphereIsBlack = true; // that is, of the colour set below

    Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>("Fog");
    Fog->SetupAttachment(RootComponent);
    Fog->bEnableVolumetricFog = true;
    Fog->VolumetricFogScatteringDistribution = 0.55f;
    Fog->VolumetricFogDistance = 900000;

    Lens = CreateDefaultSubobject<UPostProcessComponent>("Lens");
    Lens->SetupAttachment(RootComponent);
    Lens->bUnbound = true;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Ball(TEXT("/Engine/BasicShapes/Sphere"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Tube(
        TEXT("/Engine/BasicShapes/Cylinder"));
    const auto Shell = [this](const TCHAR *Name, UStaticMesh *Mesh) {
        auto *Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Part->SetStaticMesh(Mesh);
        Part->SetupAttachment(RootComponent);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(false);
        Part->SetAffectDistanceFieldLighting(false);
        Part->bAffectDynamicIndirectLighting = false;
        return Part;
    };
    Dome = Shell(TEXT("Dome"), Ball.Object);
    Dome->SetRelativeScale3D(FVector(600000)); // 300 km around: past the sea and the far relief
    Rain = Shell(TEXT("Rain"), Tube.Object);
    Rain->SetVisibility(false);
    Showers = Shell(TEXT("Showers"), Ball.Object);
    Showers->SetRelativeScale3D(FVector(6800)); // nearer rock and birds hide them
    Showers->SetVisibility(false);
}

void AArelaSky::BeginPlay() {
    Super::BeginPlay();
    const TCHAR *Line = FCommandLine::Get();
    FString Text;
    FDateTime Date(2027, 4, 21); // late April, with a moon just past full
    if (FParse::Value(Line, TEXT("ArelaDate="), Text) &&
        !FDateTime::ParseIso8601(*(Text + TEXT("T00:00:00Z")), Date))
        UE_LOG(LogArelaSky, Error, TEXT("-ArelaDate= wants 2027-04-21, not %s"), *Text);
    GAreScreenMessagesEnabled = false; // the warnings of the engine are for its log
    Blown = FVector2D(-7900, 30600);   // a sky that opens the game well
    Midnight = Heavens::Day(Date.GetYear(), Date.GetMonth(), Date.GetDay(), 0);
    Clock = 19.6;
    FParse::Value(Line, TEXT("ArelaHour="), Clock);
    FString Name;
    FParse::Value(Line, TEXT("ArelaWeather="), Name);
    Current = KindOf(Name);
    From = To = kKinds[Current].Make();
    if (!FApp::CanEverRender())
        return;

    const auto Paint = [this](const TCHAR *Of) {
        return UMaterialInstanceDynamic::Create(
            LoadObject<UMaterialInterface>(nullptr,
                                           *FString::Printf(TEXT("/Game/Generated/%s.%s"), Of, Of)),
            this);
    };
    CloudPaint = Paint(TEXT("M_Cloud"));
    DomePaint = Paint(TEXT("M_SkyDome"));
    RainPaint = Paint(TEXT("M_Rain"));
    ShowerPaint = Paint(TEXT("M_Showers"));
    PaintNoise();
    Clouds->SetMaterial(CloudPaint);
    Dome->SetMaterial(0, DomePaint);
    Rain->SetMaterial(0, RainPaint);
    Showers->SetMaterial(0, ShowerPaint);
    MakeLamps();
    LoadShots();
}

void AArelaSky::PaintNoise() {
    const double Began = FPlatformTime::Seconds();
    // The body of the clouds: broad waves full of round heads.
    constexpr int32 N = 128;
    TArray<float> Big, Small;
    Big.SetNumUninitialized(N * N * N);
    ParallelFor(N, [&](int32 Z) {
        for (int32 Y = 0; Y < N; ++Y)
            for (int32 X = 0; X < N; ++X) {
                const FVector3f P = FVector3f(X, Y, Z) / N;
                const float W =
                    Waves(P * 5, 5, 1) + 0.5f * Waves(P * 10, 10, 2) + 0.25f * Waves(P * 20, 20, 3);
                const float H = 0.6f * Heads(P * 7, 7, 4) + 0.28f * Heads(P * 14, 14, 5) +
                                0.12f * Heads(P * 28, 28, 6);
                Big[(Z * N + Y) * N + X] = W * 0.42f + H * 1.1f;
            }
    });
    constexpr int32 S = 64;
    Small.SetNumUninitialized(S * S * S);
    ParallelFor(S, [&](int32 Z) {
        for (int32 Y = 0; Y < S; ++Y)
            for (int32 X = 0; X < S; ++X) {
                const FVector3f P = FVector3f(X, Y, Z) / S;
                Small[(Z * S + Y) * S + X] = 0.55f * Heads(P * 5, 5, 7) +
                                             0.3f * Heads(P * 10, 10, 8) +
                                             0.15f * Heads(P * 20, 20, 9);
            }
    });
    // Seen from above: where there are clouds, how tall, and where it rains.
    constexpr int32 M = 512;
    TArray<float> Where, Tall, Wet;
    for (TArray<float> *A : {&Where, &Tall, &Wet})
        A->SetNumUninitialized(M * M);
    ParallelFor(M, [&](int32 Y) {
        for (int32 X = 0; X < M; ++X) {
            const FVector3f P = FVector3f(X, Y, 0) / M;
            const auto Sum = [&P](int32 Cells, int32 Octaves, float Keep, uint32 Seed) {
                float V = 0, A = 1;
                for (int32 O = 0; O < Octaves; ++O, A *= Keep)
                    V += A * Waves(P * float(Cells << O) + FVector3f(0, 0, 0.37f), Cells << O,
                                   Seed + O);
                return V;
            };
            Where[Y * M + X] = 0.75f * Sum(4, 6, 0.62f, 20) + 0.8f * Heads(P * 13, 13, 30) +
                               0.35f * Heads(P * 29, 29, 31);
            Tall[Y * M + X] = Sum(9, 4, 0.55f, 40);
            Wet[Y * M + X] = Sum(6, 4, 0.5f, 50);
        }
    });
    const TArray<uint8> A = Even(Where), B = Stretch(Tall), C = Even(Wet);
    TArray<FColor> Pixels;
    Pixels.SetNumUninitialized(M * M);
    for (int32 I = 0; I < M * M; ++I)
        Pixels[I] = FColor(A[I], B[I], C[I], 255);

    UTexture *Map = Flat(M, MoveTemp(Pixels)), *Shape = Solid(N, Stretch(Big)),
             *Detail = Solid(S, Stretch(Small)), *Stars = StarList();
    Noises = {Map, Shape, Detail, Stars}; // keeps them alive
    CloudPaint->SetTextureParameterValue("Map", Map);
    CloudPaint->SetTextureParameterValue("Shape", Shape);
    CloudPaint->SetTextureParameterValue("Detail", Detail);
    DomePaint->SetTextureParameterValue("Map", Map);
    ShowerPaint->SetTextureParameterValue("Map", Map);
    DomePaint->SetTextureParameterValue("Shape", Shape);
    DomePaint->SetTextureParameterValue("Stars", Stars);
    UE_LOG(LogArelaSky, Display, TEXT("sky noise in %.2f s"), FPlatformTime::Seconds() - Began);
}

// ---- Lamps --------------------------------------------------------------------------------------

namespace {

// Lighthouses with their rhythm: the lit stretches of each period, in seconds. Positions, heights
// and rhythms: reports of the port authority of Ferrol (2018, 2021) and, for Robaleira, the Libro
// de Faros (2022), which also gives that of Media Mar. The lengths of the flashes of Ortegal and of
// the breakwater are invented. Their towers: tools/rock/harbour.py and baliza.py.
const FLinearColor kWhite(1, 0.93, 0.80), kRed(1, 0.06, 0.03);
struct FLighthouse {
    double East, North, Up, Period;
    TArray<FVector2D> Lit;
    FLinearColor Tint = kWhite;
    double Strength = 1;
    // Bearings of the light, as seen from the sea, between which it is white and not red.
    FVector2D White = FVector2D::ZeroVector;
};
const TArray<FLighthouse> &Lighthouses() {
    static const TArray<FLighthouse> All = {
        // Ortegal, Fl(2+1) 15 s
        {3967.7, 2067.3, 124, 15, {{0, 0.5}, {3, 3.5}, {9, 9.5}}},
        // Estaca de Bares, Fl(2) 7.5 s
        {18831, 3979, 101, 7.5, {{0, 0.2}, {1.7, 1.9}}},
        // Candieira, Fl(3+1) 24 s
        {-10226.7, -4796.5, 89, 24, {{0, 0.6}, {3, 3.6}, {6, 6.6}, {15, 15.6}}},
        // Robaleira, Fl(3) 10 s [0.5; 1.5; 0.5; 1.5; 0.5; 5.5], as in the Libro de Faros
        {-11999.8, -11482.6, 26, 10, {{0, 0.5}, {2, 2.5}, {4, 4.5}}, kWhite, 0.4},
        // Pedras de Media Mar, no. 03195, Fl(2) 7 s [0.5; 1.5; 0.5; 4.5]
        {-12823.8, -10913.0, 14, 7, {{0, 0.5}, {2, 2.5}}, kWhite, 0.25},
        // Sarridal, Oc WR 6 s
        {-12448.3, -10451.8, 41, 6, {{0, 4}}, kRed, 0.4, {145, 172}},
        // The breakwater of Cedeira, Fl(2) R 7 s
        {-12018.9, -10981.6, 12.5, 7, {{0, 0.5}, {2, 2.5}}, kRed, 0.25},
    };
    return All;
}

struct FVillage {
    double East, North, Radius;
    int32 Lamps;
};
const FVillage kVillages[] = {
    {4071, -1272, 450, 60},  {-5037, -4644, 110, 9},    {-10805, -10400, 700, 80},
    {5606, -7471, 600, 60},  {8450, -3377, 350, 26},    {17448, -1742, 350, 22},
    {19867, -1870, 300, 20}, {-17038, -15855, 900, 40}, {12841, -702, 400, 10},
    {1700, -4200, 900, 7},   {-7600, -7300, 1500, 10},  {4800, -4300, 900, 12},
};

} // namespace

void AArelaSky::MakeLamps() {
    const arela::Terrain &Relief = (*TActorIterator<AArelaWorld>(GetWorld()))->GetTerrain();
    UStaticMesh *Ball = Dome->GetStaticMesh();
    auto *Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/M_Lamp.M_Lamp"));
    const auto Set = [&](UStaticMeshComponent *Part, FLinearColor Tint, float Size) {
        auto *Paint = UMaterialInstanceDynamic::Create(Base, this);
        Paint->SetVectorParameterValue("Tint", Tint);
        Paint->SetScalarParameterValue("Size", Size);
        Part->SetStaticMesh(Ball);
        Part->SetMaterial(0, Paint);
        Part->SetupAttachment(RootComponent);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(false);
        Part->SetAffectDistanceFieldLighting(false);
        Part->bAffectDynamicIndirectLighting = false;
        Part->BoundsScale = 100; // they grow with the distance
        return Paint;
    };
    for (const FLighthouse &L : Lighthouses()) {
        auto *Part = NewObject<UStaticMeshComponent>(this);
        LighthousePaint.Add(Set(Part, L.Tint, 3));
        Part->SetRelativeLocation(Frame::ToUnreal({L.East, L.North, L.Up}));
        Part->RegisterComponent();
    }
    auto *Lights = NewObject<UInstancedStaticMeshComponent>(this);
    VillagePaint = Set(Lights, FLinearColor(1, 0.62, 0.30), 0.9f);
    FRandomStream Random(7);
    TArray<FTransform> Places;
    for (const FVillage &V : kVillages)
        for (int32 I = 0; I < V.Lamps; ++I) {
            const double A = Random.FRandRange(0, UE_TWO_PI),
                         R = V.Radius * FMath::Sqrt(Random.FRand());
            const double E = V.East + R * FMath::Cos(A), N = V.North + R * FMath::Sin(A);
            const double H = Relief.height(E, N);
            if (H > 3)
                Places.Add(
                    FTransform(FRotator::ZeroRotator, Frame::ToUnreal({E, N, H + 6}), FVector(1)));
        }
    Lights->AddInstances(Places, false, true);
    Lights->RegisterComponent();
}

// ---- Clock and weather --------------------------------------------------------------------------

double AArelaSky::GetHour() const { return Clock - 24 * FMath::FloorToDouble(Clock / 24); }
void AArelaSky::SetHour(double Hour) {
    Clock = 24 * FMath::FloorToDouble(Clock / 24) + Hour;
    Glide = 0;
}

void AArelaSky::Show(const arela::Weather &Now, double Hour) {
    From = To = Now;
    Share = 1;
    SetHour(Hour);
    Jumped = 1;
}

arela::Weather AArelaSky::Between(const arela::Weather &A, const arela::Weather &B, double S) {
    arela::Weather W = arela::lerp(A, B, S);
    W.visibility_m = A.visibility_m * FMath::Pow(B.visibility_m / A.visibility_m, S);
    return W;
}

void AArelaSky::SetWeather(const arela::Weather &Next, double Seconds) {
    Old = FSkyLook::Between(Old, FSkyLook(To), Share);
    OldShut = Shut;
    From = GetWeather();
    To = Next;
    Share = 0;
    ChangeSeconds = FMath::Max(Seconds, 1e-3);
    // The sea is slower than the sky.
    (*TActorIterator<AArelaWorld>(GetWorld()))->SetWeather(Next, Seconds);
}

// An hour passes in a couple of seconds, but not faster than 3 stops of light a second: dusk, ten
// stops in less than an hour, is slower than noon.
double AArelaSky::Stride(double Day, double Hours, double Seconds) {
    double Pace = FMath::Min(Seconds * (0.4 + 1.5 * FMath::Abs(Hours)), FMath::Abs(Hours)) *
                  FMath::Sign(Hours);
    const double Now = Heavens::Light(Heavens::At(Day), 0).Bright;
    for (int32 I = 0; I < 3; ++I) { // the light is not a straight line
        const double Then = Heavens::Light(Heavens::At(Day + Pace / 24), 0).Bright;
        Pace *= FMath::Min(1.0, 3 * Seconds / FMath::Max(FMath::Abs(Then - Now), 1e-9));
    }
    return Pace;
}

void AArelaSky::Keys(double Seconds) {
    const auto *Player = GetWorld()->GetFirstPlayerController();
    if (!Player)
        return;
    const auto Tapped = [Player](FHands::EButton Button) {
        return int32(AArelaBird::Tapped(*Player, Button));
    };
    const int32 Hour = Tapped(FHands::HourUp) - Tapped(FHands::HourDown);
    const int32 Kind = Tapped(FHands::WeatherUp) - Tapped(FHands::WeatherDown);
    Orders += Hour || Kind;
    if (Hour) {
        Glide += Hour;
        const int32 Minutes = FMath::RoundToInt32((GetHour() + Glide + 48) * 60) % (24 * 60);
        Order = FString::Printf(TEXT("%s  ·  %d:%02d"),
                                *ArelaText::Say(Heavens::Name(Midnight + (Clock + Glide) / 24)),
                                Minutes / 60, Minutes % 60);
    }
    if (Kind) {
        Current = (Current + Kind + kKindCount) % kKindCount;
        SetWeather(kKinds[Current].Make(), 7);
        Order = ArelaText::Say(kKinds[Current].Name);
    }
    const double Pace = Stride(Midnight + Clock / 24, Glide, Seconds);
    Clock += Pace;
    Glide -= Pace;
    // The light of the sky, caught over many pictures, came half a second late: with the eye
    // already open for the night, the evening burnt white.
    static IConsoleVariable *Slices = IConsoleManager::Get().FindConsoleVariable(
        TEXT("r.SkyLight.RealTimeReflectionCapture.TimeSlice"));
    if (const int32 Wanted = Pace != 0 ? 0 : 1; Slices->GetInt() != Wanted)
        Slices->Set(Wanted, ECVF_SetByCode);
}

void AArelaSky::Tick(float Seconds) {
    Super::Tick(Seconds);
    const auto *Player = GetWorld()->GetFirstPlayerController();
    if (Shots.IsEmpty())
        Keys(Seconds);
    else
        TickShots();
    Share = FMath::Min(Share + Seconds / ChangeSeconds, 1.0);
    Life += Seconds;
    Jumped -= Seconds;
    if (FApp::CanEverRender() && Player && Player->PlayerCameraManager)
        // In a time-lapse the clouds hurry too.
        Light(LapseFrames ? Seconds * 5 : Seconds,
              Player->PlayerCameraManager->GetCameraLocation());
}

FLinearColor AArelaSky::GetVeil() const {
    // By the height of the sun, under a clear sky and under a closed one: read from pictures of
    // the game.
    struct FTone {
        double Height;
        FColor Clear, Closed;
    };
    static const FTone Tones[] = {{-14, FColor(42, 51, 62), FColor(33, 38, 44)},
                                  {-8, FColor(95, 120, 152), FColor(84, 93, 105)},
                                  {-1, FColor(202, 188, 172), FColor(112, 119, 126)},
                                  {4, FColor(198, 192, 182), FColor(126, 133, 138)},
                                  {17, FColor(152, 167, 177), FColor(132, 139, 144)}};
    const double High =
        FMath::RadiansToDegrees(FMath::Asin(Heavens::At(Midnight + Clock / 24).Sun.z));
    int32 I = 1;
    while (I + 1 < int32(UE_ARRAY_COUNT(Tones)) && High > Tones[I].Height)
        ++I;
    const FTone &A = Tones[I - 1], &B = Tones[I];
    const float Part = float(Step(A.Height, B.Height, High));
    return FMath::Lerp(FMath::Lerp(FLinearColor(A.Clear), FLinearColor(B.Clear), Part),
                       FMath::Lerp(FLinearColor(A.Closed), FLinearColor(B.Closed), Part),
                       float(Shut));
}

// ---- Light --------------------------------------------------------------------------------------

void AArelaSky::Light(double Seconds, const FVector &Eye) {
    const arela::Weather W = GetWeather();
    const FSkyLook New(To), L = FSkyLook::Between(Old, New, Share);
    const Heavens::FBodies B = Heavens::At(Midnight + Clock / 24);
    const FVector ToSun = Frame::Direction(B.Sun), ToMoon = Frame::Direction(B.Moon);
    // Under a closed sky everything is darker; above the fog it is a clear day.
    const double Above =
        Step(New.Base + 0.5 * New.Thickness, New.Base + New.Thickness + 60, Eye.Z / 100);
    Shut = FMath::Lerp(OldShut, New.Overcast * (1 - Above), Step(0, 1, Share));
    const double Closed = Shut;
    // Clouds spread the light, so under them it falls from high up, whatever the hour: a low sun
    // would slip in under their edge and paint the storm orange.
    const auto Lifted = [Closed](const FVector &Way) {
        const double High = FMath::Max(Way.Z, FMath::Lerp(Way.Z, 0.6, Step(0.4, 1, Closed)));
        return FVector(FVector2D(Way).GetSafeNormal() * FMath::Sqrt(1 - High * High), High);
    };
    const double SunHeight = FMath::RadiansToDegrees(FMath::Asin(B.Sun.z));
    const double MoonHeight = FMath::RadiansToDegrees(FMath::Asin(B.Moon.z));

    const auto [Dark, Stars, MoonLux, Lux, Bright] = Heavens::Light(B, Closed);
    const FVector SunFrom = Lifted(ToSun);
    const double Seen = FMath::RadiansToDegrees(FMath::Asin(SunFrom.Z)); // height it shines from
    // Not from under the sea, whose edge would draw a line of shadow on the walls, until its light
    // is nearly gone. It has to sink without a jump, or the evening goes out in one picture.
    const double Shown = FMath::Lerp(Seen, FMath::Max(Seen, 0.86), Step(-1.5, 0, Seen));
    const FVector2D Side = FVector2D(SunFrom).GetSafeNormal();
    Sun->SetWorldRotation((-FVector(Side * FMath::Cos(FMath::DegreesToRadians(Shown)),
                                    FMath::Sin(FMath::DegreesToRadians(Shown))))
                              .Rotation());
    Sun->SetSpecularScale(1 - 0.97 * Closed); // no glitter without a sun
    // The eye gets used to the red of a low sun; without this the whole scene is blood.
    const double Low = Step(-14, -2, -Seen);
    // Dawn is paler than dusk: the night has washed the air.
    const FLinearColor Early =
        B.Sun.x > 0 ? FLinearColor(0.82, 1.16, 2.2) : FLinearColor(0.84, 1.08, 1.60);
    // The engine's twilight is magenta; the real one is blue.
    const FLinearColor Under = FMath::Lerp(FLinearColor(0.58, 1.08, 1.45),
                                           FLinearColor(0.42, 1.08, 1.5), float(Step(4, 9, -Seen)));
    Sun->SetLightColor(FMath::Lerp(FLinearColor::White,
                                   FMath::Lerp(Early, Under, float(Step(0.8, 4, -Seen))),
                                   float(Low)),
                       false);
    Sun->SetIntensity(120000 * FMath::Lerp(1.0, 0.6, Closed) *
                      FMath::Min(1.0, Daylight(SunHeight) / Daylight(Seen)));
    // On the ground the last sun is gold, not blood, and it goes out as it touches the horizon. The
    // clouds, higher, still get all the red.
    Air->SetTransmittanceMinLightElevationAngle(
        FMath::Lerp(Seen, FMath::Max(Seen, 3.2), Step(-0.9, 1.2, Seen)));
    Sun->SetVisibility(SunHeight > -11);
    Sun->SetCastShadows(Seen > -1);
    const FVector MoonFrom =
        FMath::Lerp(Lifted(ToMoon), FVector(FVector2D(ToMoon).GetSafeNormal() * 0.7, 0.7), Stars)
            .GetSafeNormal();
    Moon->SetWorldRotation((-MoonFrom).Rotation());
    // A low moon is orange, but not as much as the air of the engine makes it.
    Moon->SetLightColor(FMath::Lerp(FLinearColor(0.80, 0.89, 1), FLinearColor(0.58, 0.95, 1.6),
                                    float((1 - Step(0, 14, MoonHeight)) * (1 - Stars))));
    Moon->SetIntensity(MoonLux);
    Moon->SetSpecularScale((1 - 0.97 * Closed) * (1 - 0.8 * Stars));
    Moon->SetVisibility(MoonLux > 0.01);
    // Clouds lit by the second light of the atmosphere cost double: at night the moon is the first.
    const bool bDay = SunHeight > -11;
    Sun->SetAtmosphereSunLightIndex(bDay ? 0 : 1);
    Moon->SetAtmosphereSunLightIndex(bDay ? 1 : 0);

    // Clouds let light through: with the light of the sky, their shade keeps a third. Not in a
    // storm, or the sun lights the haze under it. The engine only reads this when it makes the
    // light again.
    const float Shadow = FMath::Lerp(0.8, 1.0, Closed);
    for (UDirectionalLightComponent *Lamp : {Sun.Get(), Moon.Get()})
        if (!FMath::IsNearlyEqual(Lamp->CloudShadowOnSurfaceStrength, Shadow, 0.002f)) {
            Lamp->CloudShadowOnSurfaceStrength = Shadow;
            Lamp->MarkRenderStateDirty();
        }

    // Everything the wind carries. Time runs faster than life, and the clouds a little too.
    const double Towards = FMath::DegreesToRadians(W.wind_from_deg + 180);
    const FVector2D Wind(FMath::Cos(Towards), FMath::Sin(Towards)); // north, east
    const double Aloft = 3 + 1.6 * W.wind_mps;
    Blown += Wind * Aloft * Seconds;
    BlownIce += FVector2D(-0.3, 0.95) * 32 * Seconds;
    Risen += 1.2 * Seconds;

    const auto Set = [](UMaterialInstanceDynamic *Paint, FName Name, double X, double Y, double Z,
                        double A) {
        Paint->SetVectorParameterValue(Name, FLinearColor(X, Y, Z, A));
    };
    for (UMaterialInstanceDynamic *Paint : {CloudPaint, ShowerPaint}) {
        Set(Paint, "Move", Blown.X, Blown.Y, Risen, 0);
        Set(Paint, "Form", L.Base, L.Thickness, L.Sheet, L.Dense);
        Set(Paint, "Fill", L.Cover, L.Showers, L.Bite, FMath::Min(W.wind_mps * 0.09, 0.8));
        Set(Paint, "Lean", -Wind.X, -Wind.Y, L.Cap, 0);
    }
    // The curtains of rain apart from the clouds: in the same layer they would stretch it down to
    // the sea, and its shadow would jump. From above, the clouds hide them.
    const double Curtains = 1 - Step(L.Base - 100, L.Base + 150, Eye.Z / 100);
    Showers->SetVisibility(L.Showers > 0.01 && Curtains > 0.01);
    Showers->SetWorldLocation(Eye);
    Set(ShowerPaint, "Air", Curtains, 1 - Closed, 0, 0);
    ShowerPaint->SetVectorParameterValue("Sun", Four(SunFrom));
    const double Top = FMath::Max(L.Base + L.Thickness * FMath::Lerp(1.45, 1.25, L.Sheet) + 60,
                                  900.0 * (L.Cap > 0));
    const double Bottom = FMath::Max((L.Cap > 0 ? FMath::Min(L.Base, 480.0) : L.Base) - 80, 0.0);
    // A step every 90 m: longer ones turn the edges into grain. A closed sky has few edges.
    // While sun and moon shine together each step costs double.
    const double Steps = bDay && MoonLux > 0.01 ? 0.6 : 1;
    Clouds->SetViewSampleCountScale(FMath::Lerp(5.2, 3.5, L.Sheet) * Steps);
    // With few steps the shadows of the clouds crumble while the sun or the layer move.
    static IConsoleVariable *ShadowSteps = IConsoleManager::Get().FindConsoleVariable(
        TEXT("r.VolumetricCloud.ShadowMap.RaySampleHorizonMultiplier"));
    if (const float Wanted = Glide != 0 || Share < 1 ? 16 : 2; ShadowSteps->GetFloat() != Wanted)
        ShadowSteps->Set(Wanted, ECVF_SetByCode);
    // Rebuilt at full size, or their edges crawl with square dots that last one picture. But only
    // the default mode blends with the rock inside the fog.
    static IConsoleVariable *Rebuilt =
        IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget.Mode"));
    if (const int32 Wanted = L.Base < 400 ? 0 : 2; Rebuilt->GetInt() != Wanted)
        Rebuilt->Set(Wanted, ECVF_SetByCode);
    Clouds->SetLayerBottomAltitude(Bottom / 1000);
    Clouds->SetLayerHeight((Top - Bottom) / 1000);

    // Haze: 1/m to the engine's units, whose exponentials have base 2.
    const auto Density = [](double PerMetre) { return float(PerMetre * 10 / 0.693147); };
    const auto Falloff = [](double Half) { return float(10 / Half); };
    Fog->SetFogDensity(Density(L.Haze));
    Fog->SetFogHeightFalloff(Falloff(L.HazeHalf));
    FExponentialHeightFogData Lying;
    Lying.FogDensity = Density(L.Mist);
    Lying.FogHeightFalloff = Falloff(L.MistHalf);
    Fog->SetSecondFogData(Lying);
    // Under a closed sky the haze gets no sun, only the light of the clouds.
    const double Shade = FMath::Lerp(1.0, 0.30, Closed);
    Air->SetHeightFogContribution(Shade);
    Air->SetSkyAndAerialPerspectiveLuminanceFactor(
        FMath::Lerp(FLinearColor::White, FLinearColor(1.15, 0.82, 0.60), float(Closed)));
    // The light that a closed sky lets through is grey, not the blue of the air above it.
    Fog->SetSkyAtmosphereAmbientContributionColorScale(FMath::Lerp(
        FMath::Lerp(FLinearColor(1.7, 1.6, 1.55), FLinearColor(1.15, 1.25, 1.42), float(Low)),
        FLinearColor(2.6, 2.2, 2), float(Closed)));

    // Exposure follows the light that there is; the eye only adapts around it.
    const double Deep = Step(7, 12, -SunHeight); // the blue hour is dark enough by itself
    FPostProcessSettings &P = Lens->Settings;
    P.bOverride_AutoExposureMinBrightness = P.bOverride_AutoExposureMaxBrightness = true;
    P.AutoExposureMinBrightness = Bright - 1.0;
    P.AutoExposureMaxBrightness = Bright + 0.8;
    // While an hour passes the eye keeps up; its own pace, a stop a second, left the dusk black.
    // From one light to another it is there at once: the game begins right after the warm-up.
    P.bOverride_AutoExposureSpeedUp = P.bOverride_AutoExposureSpeedDown = true;
    P.AutoExposureSpeedUp = Jumped > 0 ? 60 : Glide != 0 ? 20 : 3;
    P.AutoExposureSpeedDown = Jumped > 0 ? 60 : Glide != 0 ? 20 : 1;
    P.bOverride_AutoExposureBias = true;
    P.AutoExposureBias = -kNight * Deep;
    P.bOverride_LocalExposureHighlightContrastScale = true;
    P.LocalExposureHighlightContrastScale = 0.72f;
    P.bOverride_LocalExposureShadowContrastScale = true;
    P.LocalExposureShadowContrastScale = 0.78f;
    P.bOverride_LocalExposureDetailStrength = true;
    P.LocalExposureDetailStrength = 1.5f;
    P.bOverride_BloomIntensity = true;
    P.BloomIntensity = 0.45f;
    P.bOverride_LensFlareIntensity = true;
    P.LensFlareIntensity = 0;
    P.bOverride_VignetteIntensity = true;
    P.VignetteIntensity = 0.2f;
    P.bOverride_MotionBlurAmount = true;
    P.MotionBlurAmount = 0.15f;
    // A softer curve than the default: long shoulder, open toe.
    P.bOverride_FilmSlope = P.bOverride_FilmToe = P.bOverride_FilmShoulder = true;
    P.FilmSlope = 0.80f;
    P.FilmToe = 0.48f;
    P.FilmShoulder = 0.30f;
    P.bOverride_ColorSaturation = true;
    P.ColorSaturation = FVector4(1, 1, 1, FMath::Lerp(0.92, 0.75, Dark) - 0.2 * Deep);

    P.bOverride_WhiteTemp = true;
    P.WhiteTemp = FMath::Lerp(FMath::Lerp(7000.0, 6100.0, Low), 6300.0, Dark) - 600 * Deep;

    // The sky away from a low sun is cool, and so are the shadows; the capture sees too much of its
    // clouds.
    Ambient->SetLightColor(FMath::Lerp(FLinearColor::White, FLinearColor(0.70, 0.86, 1.28),
                                       float(Low * (1 - Dark) * (1 - Closed))));
    Ambient->SetIntensity(FMath::Lerp(1.4, 3.2, Dark));
    const double Sea = Lux * 0.032 / UE_DOUBLE_PI; // light that the sea sends back up (cd/m2)
    Ambient->SetLowerHemisphereColor(
        FMath::Lerp(FLinearColor(0.85, 1, 1.08), FLinearColor(0.6, 0.9, 1.3), float(Low)) * Sea);

    // What the dome draws has to suit the exposure, or it burns or vanishes.
    const double Kept = FMath::Exp2(kNight * Deep);        // moon and stars stay as they were
    const double White = FMath::Exp2(Bright) * 1.2 * Kept; // cd/m2
    Dome->SetWorldLocation(Eye);
    Set(DomePaint, "Moon", ToMoon.X, ToMoon.Y, ToMoon.Z, 0.0062);
    const double MoonGlow = FMath::Min(White * 2.2, 2500.0) * Step(-1.5, 3, MoonHeight);
    const double Red = 1 - Step(0, 14, MoonHeight); // low moons are orange
    Set(DomePaint, "MoonLight", MoonGlow, MoonGlow * FMath::Lerp(0.96, 0.70, Red),
        MoonGlow * FMath::Lerp(0.88, 0.42, Red), Dark);
    DomePaint->SetVectorParameterValue("Sun", Four(ToSun));
    DomePaint->SetVectorParameterValue("EastX", Four(Frame::Direction(B.EastX)));
    DomePaint->SetVectorParameterValue("EastY", Four(Frame::Direction(B.EastY)));
    DomePaint->SetVectorParameterValue("EastZ", Four(Frame::Direction(B.EastZ)));
    Set(DomePaint, "Ice", L.Ice, BlownIce.X, BlownIce.Y, 0);
    Set(DomePaint, "Comb", 0.80, 0.60, 0, 0);
    // No stars while the sky is still light, few with a moon, and none through haze, fog or cloud.
    const auto Over = [&Eye](double PerMetre, double Half) {
        return PerMetre * Half / 0.693 * FMath::Pow(2, -FMath::Max(Eye.Z / 100, 0.0) / Half);
    };
    const double Veil = Over(L.Haze, L.HazeHalf) + Over(L.Mist, L.MistHalf) + 2 * L.Overcast;
    DomePaint->SetScalarParameterValue("Night", 2.4 * Kept * Step(12, 17, -SunHeight) *
                                                    FMath::Lerp(0.3, 1.0, Stars) *
                                                    FMath::Exp(-2 * Veil));
    DomePaint->SetScalarParameterValue("Limit", bDay ? White * 60 * (1 - Closed) : 0);
    DomePaint->SetScalarParameterValue("Clock", FMath::Fmod(Life, 1000.0));

    // Rain around the camera, along the path of the drops as the camera meets them.
    const double Pour = Step(0.12, 0.7, W.rain) * (1 - Step(L.Base, L.Base + 200, Eye.Z / 100));
    Rain->SetVisibility(Pour > 0.01);
    if (Pour > 0.01 && Seconds > 0) {
        const FVector Own = (Eye - EyeBefore) / 100 / Seconds;
        // Never flatter than this: drops that come straight at the eye would not be seen at all.
        const FVector Past = FVector(Wind.X, Wind.Y, 0) * W.wind_mps * 0.6 - Own;
        const FVector Drops = Past.GetClampedToMaxSize2D(9) * FVector(1, 1, 0) -
                              FVector(0, 0, 9 + FMath::Clamp(Own.Z, -4.0, 20.0));
        Fallen += Drops.Size() * Seconds;
        Rain->SetWorldLocationAndRotation(Eye, FRotationMatrix::MakeFromZ(-Drops).Rotator());
        Rain->SetWorldScale3D(FVector(9, 9, 22));
        RainPaint->SetScalarParameterValue("Fall", FMath::Fmod(Fallen * 32 / 22, 1000.0));
        RainPaint->SetScalarParameterValue("Amount", Pour);
        RainPaint->SetVectorParameterValue("Axis", Four(Drops.GetSafeNormal()));
    }
    EyeBefore = Eye;

    // Lamps come on at dusk. A lighthouse shines through the fog.
    const double Lit = Step(2, 6, -SunHeight + 1);
    VillagePaint->SetScalarParameterValue("Power", Lit * 26);
    for (int32 I = 0; I < LighthousePaint.Num(); ++I) {
        const FLighthouse &House = Lighthouses()[I];
        const double T = FMath::Fmod(Life, House.Period);
        double Flash = 0;
        for (const FVector2D &On : House.Lit)
            Flash =
                FMath::Max(Flash, Step(On.X, On.X + 0.12, T) * (1 - Step(On.Y - 0.12, On.Y, T)));
        LighthousePaint[I]->SetScalarParameterValue("Power", Flash * Lit * 420 * House.Strength);
        if (House.White.Y > 0) {
            const arela::Vec3 Viewer = Frame::ToCore(Eye);
            const double Bearing = FMath::RadiansToDegrees(
                FMath::Atan2(House.East - Viewer.x, House.North - Viewer.y));
            const bool bWhite = Bearing > House.White.X && Bearing < House.White.Y;
            LighthousePaint[I]->SetVectorParameterValue("Tint", bWhite ? kWhite : House.Tint);
        }
    }
}

// ---- Captures -----------------------------------------------------------------------------------

void AArelaSky::LoadShots() {
    const TCHAR *Line = FCommandLine::Get();
    FString List, Lapse;
    if (!FParse::Value(Line, TEXT("ArelaShotsSky="), List))
        return;
    FParse::Value(Line, TEXT("ArelaOut="), Out);
    TArray<FString> Lines;
    FFileHelper::LoadFileToStringArray(Lines, *List);
    for (const FString &Text : Lines) {
        TArray<FString> F;
        if (Text.ParseIntoArrayWS(F) != 9)
            continue;
        const auto N = [&F](int32 I) { return FCString::Atod(*F[I]); };
        Shots.Add({F[0], Frame::ToUnreal({N(1), N(2), N(3)}), Frame::Compass(N(4), N(5)),
                   float(N(6)), N(7), F[8]});
    }
    TArray<FString> Parts;
    if (FParse::Value(Line, TEXT("ArelaLapse="), Lapse, false) &&
        Lapse.ParseIntoArray(Parts, TEXT(",")) == 3) {
        LapseFrom = FCString::Atod(*Parts[0]);
        LapseTo = FCString::Atod(*Parts[1]);
        LapseFrames = FCString::Atoi(*Parts[2]);
    }
    if (Shots.IsEmpty()) {
        UE_LOG(LogArelaSky, Error, TEXT("no cameras in %s"), *List);
        FPlatformMisc::RequestExit(false);
        return;
    }
    Camera = GetWorld()->SpawnActor<ACameraActor>();
    Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
    PlaceShot();
}

void AArelaSky::PlaceShot() {
    const FShot &S = Shots[Shot];
    Camera->SetActorLocationAndRotation(S.At, S.View);
    Camera->GetCameraComponent()->SetFieldOfView(S.Fov);
    SetHour(LapseFrames ? LapseFrom : S.Hour);
    if (Shot == 0 || Shots[Shot - 1].Weather != S.Weather)
        SetWeather(kKinds[KindOf(S.Weather)].Make(), 0);
    Settled = Waited = 0;
    PlacedAt = FPlatformTime::Seconds();
}

void AArelaSky::TickShots() {
    GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
#if WITH_EDITOR
    if (GShaderCompilingManager->IsCompiling())
        PlacedAt = FPlatformTime::Seconds();
#endif
    const double Wait = Shot == 0 ? 7 : 3.5; // s, for the ground, the light and the exposure
    if (Settled == 0 && (++Waited < 90 || FPlatformTime::Seconds() - PlacedAt < Wait))
        return;
    ++Settled;
    const auto Take = [this](const FString &Name) {
        FScreenshotRequest::RequestScreenshot(Out / Name + TEXT(".png"), false, false);
    };
    if (LapseFrames) {
        // The light of the sky takes some frames to follow the clock: eight for each picture.
        if (Settled > LapseFrames * 8) {
            FPlatformMisc::RequestExit(false);
            return;
        }
        Clock = FMath::Lerp(LapseFrom, LapseTo, Settled / (LapseFrames * 8.0));
        if (Settled % 8 == 0)
            Take(FString::Printf(TEXT("lapse_%04d"), Settled / 8));
        return;
    }
    if (Settled == 1)
        Take(Shots[Shot].Name);
    if (Settled == 5 && FParse::Param(FCommandLine::Get(), TEXT("ArelaCost"))) {
        UE_LOG(LogArelaSky, Display, TEXT("cost of %s"), *Shots[Shot].Name);
        GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
    }
    if (Settled < 12) // the request is served at the end of a later frame
        return;
    if (++Shot < Shots.Num())
        PlaceShot();
    else
        FPlatformMisc::RequestExit(false);
}
