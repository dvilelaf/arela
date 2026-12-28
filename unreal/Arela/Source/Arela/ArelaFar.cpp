#include "ArelaFar.h"

#include "Async/ParallelFor.h"
#include "Components/StaticMeshComponent.h"
#include "Derived.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Frame.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RuntimeMesh.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "arela/raster.h"

DEFINE_LOG_CATEGORY_STATIC(LogArelaFar, Log, All);

namespace {

constexpr int32 kSide = 128; // cells along a piece

struct FLayer {
    arela::RasterTerrain Raster;
    double Cell = 0;
    FBox2D Bounds; // pixel centres, core frame
    bool Load(const FString &Name) {
        const FString Path = DerivedDir() / Name;
        FString Text;
        TSharedPtr<FJsonObject> Json;
        if (!Raster.load(TCHAR_TO_UTF8(*(Path + TEXT(".f32")))) ||
            !FFileHelper::LoadFileToString(Text, *(Path + TEXT(".json"))) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json))
            return false;
        Cell = Json->GetNumberField(TEXT("cell_m"));
        const FVector2D NorthWest(Json->GetNumberField(TEXT("east0_m")),
                                  Json->GetNumberField(TEXT("north0_m")));
        const FVector2D Size((Json->GetNumberField(TEXT("width")) - 1) * Cell,
                             (Json->GetNumberField(TEXT("height")) - 1) * Cell);
        Bounds = FBox2D(NorthWest - FVector2D(0, Size.Y), NorthWest + FVector2D(Size.X, 0));
        return true;
    }
};

// Cells from Corner with land in them and not wholly inside Hole. Their corners inside the hole go
// down a little, under the finer relief that fills it: that is the skirt.
FRuntimeLod Piece(const FLayer &Layer, const FVector2D &Corner, const FBox2D &Hole, double Skirt) {
    FRuntimeLod Lod;
    TArray<int32> Used;
    Used.Init(INDEX_NONE, (kSide + 1) * (kSide + 1));
    const auto At = [&](int32 C, int32 R) { return Corner + FVector2D(C, R) * Layer.Cell; };
    const auto Height = [&](const FVector2D &P) { return Layer.Raster.height(P.X, P.Y); };
    const auto Vertex = [&](int32 C, int32 R) {
        int32 &Slot = Used[R * (kSide + 1) + C];
        if (Slot == INDEX_NONE) {
            const FVector2D P = At(C, R);
            const FVector2D E(Layer.Cell, 0), N(0, Layer.Cell);
            const double Z = Height(P) - (Hole.IsInside(P) ? Skirt : 0);
            const arela::Vec3 Up{(Height(P - E) - Height(P + E)) / (2 * Layer.Cell),
                                 (Height(P - N) - Height(P + N)) / (2 * Layer.Cell), 1};
            Slot =
                Lod.Positions.Add(FVector3f(Frame::ToUnreal({C * Layer.Cell, R * Layer.Cell, Z})));
            Lod.Normals.Add(FVector3f(Frame::Direction(Up).GetSafeNormal()));
        }
        return uint32(Slot);
    };
    for (int32 R = 0; R < kSide; ++R)
        for (int32 C = 0; C < kSide; ++C) {
            const FVector2D SouthWest = At(C, R), NorthEast = At(C + 1, R + 1);
            if (!Layer.Bounds.IsInsideOrOn(SouthWest) || !Layer.Bounds.IsInsideOrOn(NorthEast) ||
                (Hole.IsInside(SouthWest) && Hole.IsInside(NorthEast)))
                continue;
            if (FMath::Max(FMath::Max(Height(SouthWest), Height(NorthEast)),
                           FMath::Max(Height(At(C + 1, R)), Height(At(C, R + 1)))) < 0)
                continue;
            const uint32 A = Vertex(C, R), B = Vertex(C + 1, R), D = Vertex(C, R + 1),
                         E = Vertex(C + 1, R + 1);
            Lod.Indices.Append({A, B, D, B, E, D});
        }
    return Lod;
}

} // namespace

AArelaFar::AArelaFar() { RootComponent = CreateDefaultSubobject<USceneComponent>("Root"); }

void AArelaFar::BeginPlay() {
    Super::BeginPlay();
    const double Began = FPlatformTime::Seconds();
    FLayer Coast, Mid, Far;
    if (!Coast.Load(TEXT("coast_16m")) || !Mid.Load(TEXT("mid_60m")) ||
        !Far.Load(TEXT("far_240m"))) {
        UE_LOG(LogArelaFar, Warning, TEXT("no distant relief: run tools/geo/run"));
        return;
    }
    // AArelaWorld covers the coast with whole squares of 1024 m.
    const auto Down = [](double V) { return FMath::FloorToDouble(V / 1024) * 1024; };
    const auto Up = [](double V) { return FMath::CeilToDouble(V / 1024) * 1024; };
    const FBox2D Covered(FVector2D(Down(Coast.Bounds.Min.X), Down(Coast.Bounds.Min.Y)),
                         FVector2D(Up(Coast.Bounds.Max.X), Up(Coast.Bounds.Max.Y)));
    auto *Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Generated/M_Far.M_Far"));
    const auto Build = [&](const FLayer &Layer, const FBox2D &Hole, double Skirt,
                           const TCHAR *Photo) {
        auto *Paint = UMaterialInstanceDynamic::Create(Base, this);
        const FString Path = FString::Printf(TEXT("/Game/Generated/%s.%s"), Photo, Photo);
        Paint->SetTextureParameterValue("Photo", LoadObject<UTexture2D>(nullptr, *Path));
        const FVector2D Size = Layer.Bounds.GetSize() + FVector2D(Layer.Cell, Layer.Cell);
        // West and minus north of the outer corner of the photo.
        Paint->SetVectorParameterValue("Box",
                                       FLinearColor(Layer.Bounds.Min.X - Layer.Cell / 2,
                                                    -Layer.Bounds.Max.Y - Layer.Cell / 2, 0));
        Paint->SetVectorParameterValue("Size", FLinearColor(Size.X, Size.Y, 0));
        TArray<FVector2D> Corners;
        const double Side = kSide * Layer.Cell;
        for (double E = Layer.Bounds.Min.X; E < Layer.Bounds.Max.X; E += Side)
            for (double N = Layer.Bounds.Min.Y; N < Layer.Bounds.Max.Y; N += Side)
                Corners.Add(FVector2D(E, N));
        TArray<FRuntimeLod> Pieces;
        Pieces.SetNum(Corners.Num());
        ParallelFor(Corners.Num(),
                    [&](int32 I) { Pieces[I] = Piece(Layer, Corners[I], Hole, Skirt); });
        for (int32 I = 0; I < Pieces.Num(); ++I) {
            if (Pieces[I].Indices.IsEmpty())
                continue;
            auto *Part = NewObject<UStaticMeshComponent>(this);
            Part->SetStaticMesh(MakeRuntimeMesh(this, {Pieces[I]}, Paint));
            Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Part->SetCastShadow(false);
            Part->SetAffectDistanceFieldLighting(false);
            Part->SetupAttachment(RootComponent);
            Part->SetRelativeLocation(Frame::ToUnreal({Corners[I].X, Corners[I].Y, 0}));
            Part->RegisterComponent();
        }
    };
    Build(Mid, Covered, 15, TEXT("T_mid_60m"));
    Build(Far, Mid.Bounds, 40, TEXT("T_far_240m"));
    UE_LOG(LogArelaFar, Display, TEXT("distant relief in %.1f s"),
           FPlatformTime::Seconds() - Began);
}
