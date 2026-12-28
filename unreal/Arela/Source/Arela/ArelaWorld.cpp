#include "ArelaWorld.h"

#include "ArelaBird.h"
#include "ArelaDirector.h"
#include "ArelaGameMode.h"
#include "ArelaSea.h"
#include "ArelaSky.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Derived.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Frame.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RuntimeMesh.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "arela/windfield.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaWorld, Log, All);

namespace {

double Ramp(double A, double B, double V) { return FMath::SmoothStep(A, B, V); }

// Stand-in until the real relief exists: a 400 m wall at O Limo that faces north-west.
struct FProceduralCoast final : arela::Terrain {
    double height(double X, double Y) const override {
        const double U = (X - 750) * UE_HALF_SQRT_2 - (Y - 184) * UE_HALF_SQRT_2; // inland
        const double V = (X - 750) * UE_HALF_SQRT_2 + (Y - 184) * UE_HALF_SQRT_2; // along the coast
        const double Coast = 130 * FMath::Sin(V / 410) + 45 * FMath::Sin(V / 97 + 1) +
                             14 * FMath::Sin(V / 31) + 5 * FMath::Sin(V / 11);
        const double D = U + Coast;
        const double Ledges = 7 * FMath::Sin(D / 9 + FMath::Sin(V / 40));
        const double Wall = 400 * Ramp(0, 190, D + Ledges * Ramp(0, 30, D));
        const double Plateau =
            0.10 * FMath::Max(0.0, D - 190) + 6 * FMath::Sin(D / 140) * FMath::Sin(V / 170);
        const double Bed = -30 * Ramp(0, 80, -D);
        return D < 0 ? Bed : Wall + Plateau * Ramp(150, 350, D);
    }
};

// Finest raster first; a point belongs to the first one that contains it, or to the strip.
struct FRasters final : arela::Terrain {
    std::vector<arela::RasterTerrain> Rasters;
    std::shared_ptr<const ArelaCliff::FStrip> Strip;
    double height(double X, double Y) const override {
        if (Strip && Strip->Contains(X, Y))
            return Strip->height(X, Y);
        for (const arela::RasterTerrain &R : Rasters)
            if (R.contains(X, Y))
                return R.height(X, Y);
        return arela::RasterTerrain::kOutside;
    }
};

struct FRasterFile {
    FString Path;
    double Cell;
    FBox2D Bounds;
};

// The relief of the derived data folder (limo_1m.f32, core_4m.f32...), finest first.
TArray<FRasterFile> FindRasters() {
    const FString Dir = DerivedDir();
    TArray<FString> Names;
    IFileManager::Get().FindFiles(Names, *(Dir / TEXT("*m.f32")), true, false);
    if (IFileManager::Get().FileExists(*(Dir / TEXT("strip/relief.f32"))))
        Names.Add(TEXT("strip/relief.f32"));
    TArray<FRasterFile> Found;
    for (const FString &Name : Names) {
        FString Path = Dir / Name;
        FString Text;
        TSharedPtr<FJsonObject> Json;
        if (!FFileHelper::LoadFileToString(Text, *FPaths::ChangeExtension(Path, TEXT("json"))) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json))
            continue;
        // The bird meets the ground that is drawn: with its blocks and stones, if there is one.
        const FString Detailed = FPaths::GetBaseFilename(Path, false) + TEXT("_detail.f32");
        if (IFileManager::Get().FileExists(*Detailed))
            Path = Detailed;
        const FString Footing =
            FPaths::GetBaseFilename(Path, false).Replace(TEXT("_detail"), TEXT("_footing"));
        if (ArelaCliff::IsFresh(Footing + TEXT(".f32"), Path))
            Path = Footing + TEXT(".f32");
        const double Cell = Json->GetNumberField(TEXT("cell_m"));
        const FVector2D NorthWest(Json->GetNumberField(TEXT("east0_m")),
                                  Json->GetNumberField(TEXT("north0_m")));
        const FVector2D Size((Json->GetNumberField(TEXT("width")) - 1) * Cell,
                             (Json->GetNumberField(TEXT("height")) - 1) * Cell);
        Found.Add({Path, Cell,
                   FBox2D(NorthWest - FVector2D(0, Size.Y), NorthWest + FVector2D(Size.X, 0))});
    }
    Found.Sort([](const FRasterFile &A, const FRasterFile &B) { return A.Cell < B.Cell; });
    return Found;
}

UMaterialInterface *Generated(const TCHAR *Name) {
    return LoadObject<UMaterialInterface>(
        nullptr, *FString::Printf(TEXT("/Game/Generated/%s.%s"), Name, Name));
}

constexpr double kRoot = 16384; // m, the largest square of relief

// Side of the squares for a raster: 256 m for the finest, about 64 cells for the rest.
double SquareSize(double Cell) {
    return FMath::Clamp(double(FMath::RoundUpToPowerOfTwo(uint32(Cell * 64))), 256.0, kRoot);
}

// One square of relief with its lower south-west corner at Corner, as a grid of N x N quads plus a
// skirt that hides the cracks between different levels of detail.
FRuntimeLod MakeLod(const arela::Terrain &Terrain, const FVector2D &Corner, double Size, int32 N) {
    const double Step = Size / N;
    const int32 Side = N + 3; // one ring of skirt around the N+1 grid
    FRuntimeLod Lod;
    Lod.Positions.Reserve(Side * Side);
    Lod.Normals.Reserve(Side * Side);
    Lod.Indices.Reserve((Side - 1) * (Side - 1) * 6);
    for (int32 R = 0; R < Side; ++R) {
        for (int32 C = 0; C < Side; ++C) {
            const int32 I = FMath::Clamp(C - 1, 0, N), J = FMath::Clamp(R - 1, 0, N);
            const double E = Corner.X + I * Step, Nn = Corner.Y + J * Step;
            const bool bSkirt = I != C - 1 || J != R - 1;
            const double Z = Terrain.height(E, Nn) - (bSkirt ? 3 * Step : 0);
            const double D = FMath::Max(Step, 1.0);
            const double Dx = (Terrain.height(E + D, Nn) - Terrain.height(E - D, Nn)) / (2 * D);
            const double Dy = (Terrain.height(E, Nn + D) - Terrain.height(E, Nn - D)) / (2 * D);
            Lod.Positions.Add(FVector3f(Frame::ToUnreal({I * Step, J * Step, Z})));
            Lod.Normals.Add(FVector3f(Frame::Direction({-Dx, -Dy, 1}).GetSafeNormal()));
        }
    }
    for (int32 R = 0; R + 1 < Side; ++R) {
        for (int32 C = 0; C + 1 < Side; ++C) {
            const uint32 A = R * Side + C, B = A + 1, D = A + Side, E = D + 1;
            // Rows go north (Unreal X), columns east (Unreal Y).
            Lod.Indices.Append({A, B, D, B, E, D});
        }
    }
    return Lod;
}

} // namespace

AArelaWorld::AArelaWorld() {
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

void AArelaWorld::PostInitializeComponents() {
    Super::PostInitializeComponents();
    if (!GetWorld()->IsGameWorld())
        return;
    LoadTerrain();
    BuildTerrainMesh();
    Sky = AArelaSea::StartWeather();
    Rain = Sky.rain;
    Swell = Sky.swell_hs_m;
    MoveTrees(1e3); // the wind blows already
    Sea = GetWorld()->SpawnActor<AArelaSea>();
    // The wind is worked out where the bird flies, not over the distant relief of the horizon.
    Flown = FBox2D(ForceInit);
    for (const FDetail &D : Detail)
        if (D.Cell <= arela::TerrainWind::kCell)
            Flown += D.Bounds;
    Air.To = Blow(AArelaSea::StartWeather());
    GetWorld()->SpawnActor<AArelaSky>();
}

std::unique_ptr<const arela::Wind> AArelaWorld::Blow(const arela::Weather &Weather) const {
    return std::make_unique<arela::TerrainWind>(*Terrain, Weather, Flown.Min.X, Flown.Min.Y,
                                                Flown.Max.X, Flown.Max.Y);
}

void AArelaWorld::SetWeather(const arela::Weather &Next, double Seconds) {
    Sea->SetWeather(Next, 2.5 * Seconds); // the sea takes longer than the sky
    Wanted = Sky = Next;
    AirSeconds = FMath::Max(Seconds, 1e-3);
}

// Rain wets the ground in half a minute, and it takes some four to dry.
void AArelaWorld::WetGround(double Seconds) {
    const auto Follow = [Seconds](double &Now, double To, double Time) {
        Now += (To - Now) * (1 - FMath::Exp(-Seconds / Time));
    };
    Follow(Rain, FMath::Min(1.0, 1.5 * Sky.rain), Sky.rain > Rain ? 12 : 90);
    Follow(Swell, Sky.swell_hs_m, 40);
    ArelaCliff::Wet(*GetWorld(), Rain, Swell);
}

// Gusts cross the woods with the air. The way it has gone is added up frame by frame, because the
// speed times the time would jump whenever the wind changes.
void AArelaWorld::MoveTrees(double Seconds) {
    const double Towards = FMath::DegreesToRadians(Sky.wind_from_deg + 180);
    const FVector2D Next = FVector2D(FMath::Sin(Towards), FMath::Cos(Towards)) * Sky.wind_mps;
    Breeze += (Next - Breeze) * (1 - FMath::Exp(-Seconds / 8));
    Travel += Breeze * Seconds;
    ArelaCliff::Blow(*GetWorld(), Breeze, Travel);
}

// The fine rock takes a couple of seconds to come from the disk: the flight waits behind black.
void AArelaWorld::Arrive() {
    constexpr double Hidden = 1.8, Clear = 1.2; // s
    auto *Player = GetWorld()->GetFirstPlayerController();
    if (bArrived || !Player || !Player->PlayerCameraManager)
        return;
    const double Now = FPlatformTime::Seconds();
    if (FirstPicture < 0)
        FirstPicture = Now;
    const double Shown = (Now - FirstPicture - Hidden) / Clear;
    bArrived = Shown >= 1 || !AArelaDirector::IsPlaying();
    if (bArrived) {
        Player->PlayerCameraManager->StopCameraFade();
        return;
    }
    Player->PlayerCameraManager->SetManualCameraFade(FMath::Clamp(1 - Shown, 0.0, 1.0),
                                                     FLinearColor::Black, false);
    if (Shown < 0)
        for (AArelaBird *Bird : TActorRange<AArelaBird>(GetWorld()))
            AArelaGameMode::PlaceAtStart(*Bird);
}

void AArelaWorld::Tick(float Seconds) {
    Super::Tick(Seconds);
    WetGround(Seconds);
    MoveTrees(Seconds);
    Arrive();
    if (Air.Share < 1) {
        Air.Share = FMath::Min(Air.Share + Seconds / AirSeconds, 1.0);
    } else if (NextAir.IsValid() && NextAir.IsReady()) {
        Air.From = std::move(Air.To);
        Air.To = NextAir.Consume();
        Air.Share = 0;
    } else if (Wanted && !NextAir.IsValid()) {
        NextAir =
            Async(EAsyncExecution::ThreadPool, [this, Weather = *Wanted] { return Blow(Weather); });
        Wanted.Reset();
    }
}

void AArelaWorld::EndPlay(const EEndPlayReason::Type Reason) {
    if (NextAir.IsValid())
        NextAir.Wait();
    Super::EndPlay(Reason);
}

const arela::Sea &AArelaWorld::GetSea() const { return Sea->GetSurface(); }

void AArelaWorld::LoadTerrain() {
    auto Rasters = std::make_shared<FRasters>();
    auto Fine = std::make_shared<ArelaCliff::FStrip>();
    if (Fine->Load(DerivedDir() / TEXT("strip")))
        Strip = Rasters->Strip = Fine;
    if (Strip) {
        const bool bBuilt =
            Solids.load(TCHAR_TO_UTF8(*(DerivedDir() / TEXT("strip/things/solids.bin"))));
        UE_LOG(LogArelaWorld, Display, TEXT("solids: %d, pieces of street: %d, %d kB%s"),
               int32(Solids.count()), int32(Solids.paved()), int32(Solids.bytes() / 1000),
               bBuilt ? TEXT("") : TEXT(", cannot read them"));
    }
    for (const FRasterFile &File : FindRasters()) {
        arela::RasterTerrain Raster;
        if (!Raster.load(TCHAR_TO_UTF8(*File.Path))) {
            UE_LOG(LogArelaWorld, Error, TEXT("cannot read %s"), *File.Path);
            continue;
        }
        UE_LOG(LogArelaWorld, Display, TEXT("relief: %s, %.1f m"), *File.Path, File.Cell);
        if (Rasters->Rasters.empty()) {
            Bounds = File.Bounds;
        } else {
            Bounds += File.Bounds;
        }
        Rasters->Rasters.push_back(std::move(Raster));
        Detail.Add({File.Bounds, File.Cell});
    }
    if (!Rasters->Rasters.empty()) {
        Terrain = Rasters;
        return;
    }
    UE_LOG(LogArelaWorld, Display, TEXT("relief: procedural cliff, no raster found"));
    Terrain = std::make_shared<FProceduralCoast>();
    Bounds = FBox2D(FVector2D(-2500, -3000), FVector2D(4000, 3500));
    Detail.Add({Bounds, 4});
}

void AArelaWorld::BuildTerrainMesh() {
    const double Began = FPlatformTime::Seconds();
    const bool bCliff = ArelaCliff::Build(*this);
    if (Strip)
        ArelaCliff::BuildStrip(*this, *Strip);
    // Squares from coarse to fine, split until each one suits the finest raster that touches it.
    struct FSquare {
        FVector2D Corner;
        double Size, Cell;
    };
    TArray<FSquare> Pending, Squares;
    for (double E = FMath::FloorToDouble(Bounds.Min.X / kRoot) * kRoot; E < Bounds.Max.X;
         E += kRoot)
        for (double N = FMath::FloorToDouble(Bounds.Min.Y / kRoot) * kRoot; N < Bounds.Max.Y;
             N += kRoot)
            Pending.Add({FVector2D(E, N), kRoot, 0});
    while (!Pending.IsEmpty()) {
        FSquare S = Pending.Pop();
        const FBox2D Box(S.Corner + FVector2D(1, 1), S.Corner + FVector2D(S.Size - 1, S.Size - 1));
        const FDetail *Finest =
            Detail.FindByPredicate([&Box](const FDetail &D) { return D.Bounds.Intersect(Box); });
        if (!Finest || Finest->Cell > arela::TerrainWind::kCell) // the rest is AArelaFar's
            continue;
        if (S.Size > SquareSize(Finest->Cell)) {
            const double Half = S.Size / 2;
            for (int32 I = 0; I < 4; ++I)
                Pending.Add({S.Corner + FVector2D(I % 2, I / 2) * Half, Half, 0});
            continue;
        }
        S.Cell = Finest->Cell;
        Squares.Add(S);
    }

    TArray<TArray<FRuntimeLod>> Chunks;
    Chunks.SetNum(Squares.Num());
    ParallelFor(Squares.Num(), [&](int32 Index) {
        const FSquare &S = Squares[Index];
        const FBox2D Box(S.Corner, S.Corner + FVector2D(S.Size, S.Size));
        if (bCliff && ArelaCliff::kArea.IsInside(Box))
            return;
        // The squares are never larger than the tiles of the strip where there are any, and both
        // stand on multiples of their side.
        if (Strip && Strip->Covers(Box.GetCenter().X, Box.GetCenter().Y))
            return;
        // The bed shows through the water down to some 25 m; deeper squares are never seen.
        double Top = arela::RasterTerrain::kOutside;
        const double Look = FMath::Max(S.Cell, 4.0);
        for (double E = 0; E <= S.Size; E += Look)
            for (double N = 0; N <= S.Size; N += Look)
                Top = FMath::Max(Top, Terrain->height(S.Corner.X + E, S.Corner.Y + N));
        if (Top < -25)
            return;
        int32 Quads = 16;
        while (Quads < 256 && S.Size / Quads > S.Cell)
            Quads *= 2;
        for (; Quads >= 8; Quads /= 2)
            Chunks[Index].Add(MakeLod(*Terrain, S.Corner, S.Size, Quads));
        if (bCliff && ArelaCliff::kArea.Intersect(Box))
            for (FRuntimeLod &Lod : Chunks[Index])
                ArelaCliff::CutOut(Lod, S.Corner, *Terrain);
    });

    UMaterialInterface *Material = Generated(TEXT("M_Terrain"));
    int32 Made = 0;
    for (int32 I = 0; I < Chunks.Num(); ++I) {
        if (Chunks[I].IsEmpty())
            continue;
        auto *Part = NewObject<UStaticMeshComponent>(this);
        Part->SetStaticMesh(MakeRuntimeMesh(this, Chunks[I], Material));
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetupAttachment(RootComponent);
        Part->SetRelativeLocation(Frame::ToUnreal({Squares[I].Corner.X, Squares[I].Corner.Y, 0}));
        Part->RegisterComponent();
        Chunks[I].Empty();
        ++Made;
    }
    UE_LOG(LogArelaWorld, Display, TEXT("relief mesh: %d chunks in %.1f s"), Made,
           FPlatformTime::Seconds() - Began);
}
