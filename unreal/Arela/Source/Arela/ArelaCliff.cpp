#include "ArelaCliff.h"

#include "Algo/RemoveIf.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Derived.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Frame.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RuntimeMesh.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"
#include "arela/lighthouse.h"
#include "arela/raster.h"

#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogArelaCliff, Log, All);

namespace {

// Tufts of grass on the turf near the cliff, in cells, drawn up to 150 m away.
void Plant(AActor &Owner) {
    const FString Path = DerivedDir() / TEXT("limo_ready/tufts.f32");
    const TCHAR *Name = TEXT("/Game/Generated/Limo/tuft");
    TArray<uint8> Raw;
    if (!FPackageName::DoesPackageExist(Name) || !FFileHelper::LoadFileToArray(Raw, *Path))
        return;
    auto *Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Generated/Limo/tuft.tuft"));
#if WITH_EDITOR
    FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
#endif
    struct FTuft {
        float East, North, Up, Turn, Size, LeanEast, LeanNorth;
    };
    constexpr double Cell = 125; // m
    const TArrayView<const FTuft> Tufts(reinterpret_cast<const FTuft *>(Raw.GetData()),
                                        Raw.Num() / sizeof(FTuft));
    TMap<FIntPoint, TArray<FTransform>> Cells;
    for (const FTuft &T : Tufts) {
        const double Up = FMath::Sqrt(FMath::Max(0.1, 1 - FMath::Square(double(T.LeanEast)) -
                                                          FMath::Square(double(T.LeanNorth))));
        // Half-way between the ground's own direction and straight up, as grass grows.
        const FVector Axis = Frame::Direction({T.LeanEast, T.LeanNorth, 1 + Up}).GetSafeNormal();
        const FQuat Turn = FQuat::FindBetweenNormals(FVector::UpVector, Axis) *
                           FQuat(FVector::UpVector, double(T.Turn));
        Cells
            .FindOrAdd(
                FIntPoint(FMath::FloorToInt32(T.East / Cell), FMath::FloorToInt32(T.North / Cell)))
            .Add(FTransform(Turn, Frame::ToUnreal({T.East, T.North, T.Up}), FVector(T.Size)));
    }
    for (const auto &[Where, Places] : Cells) {
        auto *Part = NewObject<UInstancedStaticMeshComponent>(&Owner);
        Part->SetStaticMesh(Mesh);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(false);
        Part->SetAffectDistanceFieldLighting(false);
        Part->SetCullDistances(11000, 15000);
        Part->SetupAttachment(Owner.GetRootComponent());
        Part->AddInstances(Places, false, true);
        Part->RegisterComponent();
    }
    UE_LOG(LogArelaCliff, Display, TEXT("grass: %d tufts in %d cells"), Tufts.Num(), Cells.Num());
}

// Unreal keeps the shadows it has drawn, also those of rock that had not streamed in yet, whose
// rough shape leaves dark blots on the fine one. This draws them again when the rock arrives, a
// part of them in every frame: -ArelaShadowRefresh= pages of 128 x 128, 0 never.
void RefreshShadows() {
    int32 Pages = 768;
    FParse::Value(FCommandLine::Get(), TEXT("ArelaShadowRefresh="), Pages);
    auto &Console = IConsoleManager::Get();
    Console.FindConsoleVariable(TEXT("r.Nanite.VSMInvalidateOnLODDelta"))
        ->Set(Pages != 0 ? 1 : 0, ECVF_SetByCode);
    Console.FindConsoleVariable(TEXT("r.Shadow.Virtual.DeferredInvalidationBudget"))
        ->Set(Pages, ECVF_SetByCode);
}

} // namespace

namespace {

struct FCount {
    int32 Made = 0;
    int64 Triangles = 0;
};

UStaticMesh *Load(const FString &Name) { // below /Game/Generated
    const FString Package = TEXT("/Game/Generated/") + Name;
    if (!FPackageName::DoesPackageExist(Package))
        return nullptr;
    auto *Mesh = LoadObject<UStaticMesh>(
        nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)));
#if WITH_EDITOR
    FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
#endif
    if (!Mesh || !Mesh->HasValidNaniteData()) {
        UE_LOG(LogArelaCliff, Error, TEXT("%s has no Nanite data"), *Name);
        return nullptr;
    }
    return Mesh;
}

// Reads many meshes at once: one after another, the disk waits for the processor and the reverse.
void Fetch(const TArray<FString> &Names) {
    TArray<FString> Packages;
    for (const FString &Name : Names) {
        const FString Package = TEXT("/Game/Generated/") + Name;
        if (FPackageName::DoesPackageExist(Package)) {
            LoadPackageAsync(Package);
            Packages.Add(Package);
        }
    }
    FlushAsyncLoading();
#if WITH_EDITOR
    TArray<UStaticMesh *> Meshes;
    for (const FString &Package : Packages)
        if (auto *Mesh = FindObject<UStaticMesh>(
                nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package))))
            Meshes.Add(Mesh);
    FStaticMeshCompilingManager::Get().FinishCompilation(Meshes);
#endif
}

// A tile whose south-west corner is given, if it exists: those of open sea do not.
void Place(AActor &Owner, const FString &Name, const FVector2D &Corner, FCount &Count) {
    UStaticMesh *Mesh = Load(Name);
    if (!Mesh)
        return;
    auto *Part = NewObject<UStaticMeshComponent>(&Owner);
    Part->SetStaticMesh(Mesh);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetupAttachment(Owner.GetRootComponent());
    Part->SetRelativeLocation(Frame::ToUnreal({Corner.X, Corner.Y, 0}));
    Part->RegisterComponent();
    ++Count.Made;
    Count.Triangles += Mesh->GetNumNaniteTriangles();
}

// Groups of trees farther from the eye than this (m) cast no shadow. 0: all cast; below 0: none.
constexpr float kShadowFar = 0;

struct FWood {
    TWeakObjectPtr<UInstancedStaticMeshComponent> Part;
    FBox Box;
};

// Turns the shadows of the woods on and off as the eye moves. The engine makes a group again for
// that, so only a few at a time, unless the eye has jumped.
void ShadeNear(AActor &Owner, TArray<FWood> Woods, double Far) {
    FTimerHandle Handle;
    Owner.GetWorldTimerManager().SetTimer(
        Handle,
        FTimerDelegate::CreateWeakLambda(
            &Owner,
            [&Owner, Woods = MoveTemp(Woods), Far, Last = FVector::ZeroVector]() mutable {
                const auto *Player = Owner.GetWorld()->GetFirstPlayerController();
                if (!Player || !Player->PlayerCameraManager)
                    return;
                const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
                int32 Left = FVector::Dist(Eye, Last) > 50000 ? MAX_int32 : 4;
                Last = Eye;
                for (const FWood &Wood : Woods) {
                    UInstancedStaticMeshComponent *Part = Wood.Part.Get();
                    if (!Part)
                        continue;
                    const double Away = FMath::Sqrt(Wood.Box.ComputeSquaredDistanceToPoint(Eye));
                    // 200 m between on and off, or a circling bird would switch them all the time.
                    const bool bCast = Away < Far + (Part->CastShadow ? 20000 : 0);
                    if (bCast == bool(Part->CastShadow))
                        continue;
                    Part->SetCastShadow(bCast);
                    if (--Left == 0)
                        break;
                }
            }),
        0.1f, true);
}

// The woods: rows of east, north, up, turn, size and kind of tree, sorted by tile and kind.
// Those of tools/trees (docs/trees.md); -ArelaTrees=old plants those of
// tools/rock/town.py, to compare both in the same flight; -ArelaTreeShadows makes their shadows
// move with the wind. Metres and trees per hectare that trade looks for time:
// -ArelaTreeWind= (beyond, still), -ArelaTreeLight= (beyond, no light through the leaves),
// -ArelaTreeNeedles= (from the light of Robaleira: beyond, common pines), -ArelaTreesPerHa=,
// -ArelaTreesFar= (beyond, only every second single tree; from half of it on, no bushes),
// -ArelaTreeShadowFar= (kShadowFar).
void PlantTrees(AActor &Owner) {
    FString Which;
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTrees="), Which);
    const bool bNew = Which != TEXT("old");
    const bool bShadows = FParse::Param(FCommandLine::Get(), TEXT("ArelaTreeShadows"));
    const FString Strip = DerivedDir() / TEXT("strip");
    const FString Path = Strip / (bNew ? TEXT("forest.f32") : TEXT("trees.f32"));
    TArray<FString> Models; // the new ones, by their number: name and height (m)
    if (bNew)
        FFileHelper::LoadFileToStringArray(Models, *(Strip / TEXT("forest/models.txt")));
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Raw, *Path))
        return;
    struct FTree {
        float East, North, Up, Turn, Size, Kind;
    };
    TArrayView<FTree> Trees(reinterpret_cast<FTree *>(Raw.GetData()), Raw.Num() / sizeof(FTree));
    // Punta Sarridal is bare rock and heath: the map of the woods takes its crags for trees.
    const FBox2D Bare({-12495, -10486}, {-12345, -10335});
    Trees = Trees.Left(Algo::RemoveIf(
        Trees, [&](const FTree &T) { return Bare.IsInside(FVector2D(T.East, T.North)); }));
    float Windy = 100, Light = 1e6, Needles = 30, PerHa = 0, Far = 0, ShadowFar = kShadowFar;
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTreeWind="), Windy);
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTreeLight="), Light);
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTreeNeedles="), Needles);
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTreesPerHa="), PerHa);
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTreesFar="), Far);
    FParse::Value(FCommandLine::Get(), TEXT("ArelaTreeShadowFar="), ShadowFar);
    // In the middle of a closed wood only its roof is seen. Trees in a square of 48 m round each.
    constexpr double Plot = 16; // m
    const auto PlotOf = [](const FTree &T) {
        return FIntPoint(FMath::FloorToInt32(T.East / Plot), FMath::FloorToInt32(T.North / Plot));
    };
    TMap<FIntPoint, int32> Count;
    if (bNew)
        for (const FTree &T : Trees)
            ++Count.FindOrAdd(PlotOf(T));
    const auto FromLight = [](const FTree &T) { // of Robaleira, where the game begins
        return FVector2D::Distance({T.East, T.North}, {-12000, -11483});
    };
    const auto Spare = [&](const FTree &T) {
        const double Limit = FromLight(T) < 150 ? 250 : PerHa;
        if (Limit <= 0)
            return false;
        int32 Around = 0;
        for (int32 I = 0; I < 9; ++I)
            Around += Count.FindRef(PlotOf(T) + FIntPoint(I % 3 - 1, I / 3 - 1));
        const double Most = Limit * FMath::Square(3 * Plot) / 1e4;
        // The turn of a tree is as good a random number as any.
        return FMath::Frac(T.Turn * 1000.0) * Around > Most;
    };
    // Numbers of the models in tools/trees/grow.py.
    constexpr int32 Pine = 6, Bush = 18, Fine = 24, Shrub = 30, Second = 1000;
    if (bNew)
        for (FTree &T : Trees)
            if (T.Kind >= Fine && T.Kind < Shrub && FromLight(T) > Needles)
                T.Kind += Pine - Fine;
    const double Cell = bNew ? 2048 : 1024; // m; there are five times as many of the new models
    TMap<FIntVector, TArray<FTransform>> Cells;
    int32 Planted = 0;
    for (const FTree &T : Trees) {
        if (bNew && T.Kind < Fine && Spare(T))
            continue;
        ++Planted;
        // The trees that go in the distance have groups of their own.
        const bool bSecond = Far > 0 && T.Kind < Bush && FMath::Frac(T.Turn * 777.0) < 0.5;
        Cells
            .FindOrAdd(FIntVector(FMath::FloorToInt32(T.East / Cell),
                                  FMath::FloorToInt32(T.North / Cell),
                                  int32(T.Kind) + (bSecond ? Second : 0)))
            .Add(FTransform(FQuat(FVector::UpVector, double(T.Turn)),
                            Frame::ToUnreal({T.East, T.North, T.Up}), FVector(T.Size)));
    }
    TMap<int32, UStaticMesh *> Meshes;
    TArray<FWood> Woods;
    for (const auto &[Group, Places] : Cells) {
        const FIntVector Where(Group.X, Group.Y, Group.Z % Second);
        UStaticMesh **Known = Meshes.Find(Where.Z);
        FString Name = FString::Printf(TEXT("Coast/tree_%d"), Where.Z), Tall;
        if (Models.IsValidIndex(Where.Z) && Models[Where.Z].Split(TEXT(" "), &Name, &Tall))
            Name = TEXT("Trees/") + Name;
        UStaticMesh *Mesh = Known ? *Known : Meshes.Add(Where.Z, Load(Name));
        if (!Mesh)
            continue;
        auto *Part = NewObject<UInstancedStaticMeshComponent>(&Owner);
        Part->SetStaticMesh(Mesh);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetAffectDistanceFieldLighting(false);
        if (bNew) {
            // The wind of tree.hlsl has faded out here. Shadows that move are drawn again every
            // frame.
            Part->WorldPositionOffsetDisableDistance = Windy * 100;
            if (!bShadows)
                // Static besides: a group made again is not taken for one that moves.
                Part->ShadowCacheInvalidationBehavior =
                    ShadowFar > 0 ? EShadowCacheInvalidationBehavior::Static
                                  : EShadowCacheInvalidationBehavior::Rigid;
            Part->SetNumCustomDataFloats(1); // the height of each tree
            const bool bBush = Where.Z >= Bush && Where.Z < Fine;
            if (Far > 0 && (bBush || Group.Z >= Second))
                Part->SetCullDistances(0, FMath::RoundToInt32(Far * (bBush ? 50 : 100)));
        }
        Part->SetupAttachment(Owner.GetRootComponent());
        Part->AddInstances(Places, false, true);
        for (int32 I = 0; bNew && I < Places.Num(); ++I)
            Part->SetCustomDataValue(I, 0, FCString::Atof(*Tall) * Places[I].GetScale3D().Z);
        if (ShadowFar < 0)
            Part->SetCastShadow(false);
        Part->RegisterComponent();
        if (ShadowFar > 0)
            Woods.Add({Part, Part->Bounds.GetBox()});
    }
    if (ShadowFar > 0)
        ShadeNear(Owner, MoveTemp(Woods), ShadowFar * 100);
    UE_LOG(LogArelaCliff, Display, TEXT("woods: %d trees in %d groups"), Planted, Cells.Num());
    static const FSoftObjectPath Shared(TEXT("/Game/Generated/MPC_Wind.MPC_Wind"));
    if (auto *Wind = Cast<UMaterialParameterCollection>(Shared.TryLoad()))
        Owner.GetWorld()->GetParameterCollectionInstance(Wind)->SetVectorParameterValue(
            "Far", FLinearColor(Windy, Light, 0, 0));
}

} // namespace

namespace ArelaCliff {

bool IsFresh(const FString &Footing, const FString &Source) {
    IFileManager &Files = IFileManager::Get();
    const FDateTime Made = Files.GetTimeStamp(*Footing);
    return Made != FDateTime::MinValue() && Made >= Files.GetTimeStamp(*Source);
}

bool FStrip::Load(const FString &Folder) {
    FString Text;
    TSharedPtr<FJsonObject> Json;
    TArray<uint8> Raw;
    const FString Tiles = Folder / TEXT("tiles");
    if (!FFileHelper::LoadFileToString(Text, *(Tiles / TEXT("tiles.json"))) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json))
        return false;
    South = FVector2D(Json->GetNumberField(TEXT("west")), Json->GetNumberField(TEXT("south")));
    for (const auto &Value : Json->GetArrayField(TEXT("tiles"))) {
        const auto Entry = Value->AsObject();
        const FIntPoint Place(Entry->GetIntegerField(TEXT("column")),
                              Entry->GetIntegerField(TEXT("row")));
        Index.Add(Place, Places.Add(Place));
    }
    const FString Plain = Tiles / TEXT("heights.f32"), Footing = Tiles / TEXT("footing.u16");
    if (IsFresh(Footing, Plain) && FFileHelper::LoadFileToArray(Raw, *Footing) &&
        Raw.Num() == Places.Num() * 513 * 513 * 2) {
        Side = 513;
        Heights.SetNumUninitialized(Raw.Num() / 2);
        const auto *Marks = reinterpret_cast<const uint16 *>(Raw.GetData());
        for (int32 I = 0; I < Heights.Num(); ++I)
            Heights[I] = Marks[I] / 50.f - 100;
        return true;
    }
    UE_LOG(LogArelaCliff, Warning, TEXT("no fresh footing.u16: run tools/rock/footing.py"));
    if (FFileHelper::LoadFileToArray(Raw, *Plain) &&
        Raw.Num() == Places.Num() * 257 * 257 * int32(sizeof(float))) {
        Side = 257;
        Heights.SetNumUninitialized(Raw.Num() / sizeof(float));
        FMemory::Memcpy(Heights.GetData(), Raw.GetData(), Raw.Num());
        return true;
    }
    Places.Empty();
    Index.Empty();
    return false;
}

const int32 *FStrip::Find(double X, double Y) const {
    return Index.Find(FIntPoint(FMath::FloorToInt32((X - South.X) / kTile),
                                FMath::FloorToInt32((Y - South.Y) / kTile)));
}

double FStrip::height(double X, double Y) const {
    const int32 *Which = Find(X, Y);
    if (!Which)
        return arela::RasterTerrain::kOutside;
    // Rows go from north to south.
    const double Cell = kTile / (Side - 1);
    const double C = FMath::Fmod(X - South.X, kTile) / Cell;
    const double R = (kTile - FMath::Fmod(Y - South.Y, kTile)) / Cell;
    const int32 I = FMath::Min(int32(C), Side - 2), J = FMath::Min(int32(R), Side - 2);
    const float *P = &Heights[(*Which * Side + J) * Side + I];
    return FMath::BiLerp(double(P[0]), double(P[1]), double(P[Side]), double(P[Side + 1]), C - I,
                         R - J);
}

void Wet(UWorld &World, double Rain, double Swell) {
    static const FSoftObjectPath Path(TEXT("/Game/Generated/MPC_Ground.MPC_Ground"));
    auto *Shared = Cast<UMaterialParameterCollection>(Path.TryLoad());
    if (!Shared)
        return;
    UMaterialParameterCollectionInstance *Own = World.GetParameterCollectionInstance(Shared);
    Own->SetScalarParameterValue("RAIN", Rain);
    Own->SetScalarParameterValue("SWELL", Swell);
}

void Blow(UWorld &World, const FVector2D &Wind, const FVector2D &Travel) {
    static const FSoftObjectPath Path(TEXT("/Game/Generated/MPC_Wind.MPC_Wind"));
    if (auto *Shared = Cast<UMaterialParameterCollection>(Path.TryLoad()))
        World.GetParameterCollectionInstance(Shared)->SetVectorParameterValue(
            "Wind", FLinearColor(Wind.X, Wind.Y, Travel.X, Travel.Y));
}

void BuildStrip(AActor &Owner, const FStrip &Strip) {
    constexpr int32 kAlong = 40; // tiles on each side of the square of tools/geo/strip.py
    const double Started = FPlatformTime::Seconds();
    TArray<FString> Names;
    for (int32 I = 0; I < kAlong * kAlong; ++I)
        for (const TCHAR *Kind : {TEXT("ground"), TEXT("houses")})
            Names.Add(FString::Printf(TEXT("Coast/%s_%d_%d"), Kind, I % kAlong, I / kAlong));
    Fetch(Names);
    UE_LOG(LogArelaCliff, Display, TEXT("strip: read in %.1f s"),
           FPlatformTime::Seconds() - Started);
    FCount Ground, Houses;
    for (const FIntPoint &Where : Strip.GetTiles()) {
        const FVector2D Corner = Strip.Corner(Where);
        const FString Name = FString::Printf(TEXT("%d_%d"), Where.X, Where.Y);
        Place(Owner, TEXT("Coast/ground_") + Name, Corner, Ground);
    }
    // There are houses further inland than the tiles of the ground.
    for (int32 I = 0; I < kAlong * kAlong; ++I) {
        const FIntPoint Where(I % kAlong, I / kAlong);
        Place(Owner, FString::Printf(TEXT("Coast/houses_%d_%d"), Where.X, Where.Y),
              Strip.Corner(Where), Houses);
    }
    Place(Owner, TEXT("Garita"), {arela::Garita.x, arela::Garita.y}, Houses);
    for (const TCHAR *Name : {TEXT("Baliza"), TEXT("Arrecife")})
        Place(Owner, Name, {arela::MediaMar.x, arela::MediaMar.y}, Houses);
    PlantTrees(Owner);
    UE_LOG(LogArelaCliff, Display,
           TEXT("strip: %d tiles, %lld triangles; %d tiles with houses, %lld triangles"),
           Ground.Made, Ground.Triangles, Houses.Made, Houses.Triangles);
}

bool Build(AActor &Owner) {
    constexpr int32 Side = 8;
    constexpr double Size = 250; // m
    FCount Count;
    TArray<FString> Names;
    for (int32 I = 0; I < Side * Side; ++I)
        Names.Add(FString::Printf(TEXT("Limo/limo_%d_%d"), I / Side, I % Side));
    Fetch(Names);
    for (int32 Column = 0; Column < Side; ++Column)
        for (int32 Row = 0; Row < Side; ++Row)
            Place(Owner, FString::Printf(TEXT("Limo/limo_%d_%d"), Column, Row),
                  kArea.Min + FVector2D(Column, Row) * Size, Count);
    UE_LOG(LogArelaCliff, Display, TEXT("cliff: %d tiles, %lld triangles"), Count.Made,
           Count.Triangles);
    if (Count.Made > 0) {
        Plant(Owner);
        RefreshShadows();
    }
    return Count.Made > 0;
}

void CutOut(FRuntimeLod &Lod, const FVector2D &Corner, const arela::Terrain &Terrain) {
    TBitArray<> Inside(false, Lod.Positions.Num());
    for (int32 I = 0; I < Lod.Positions.Num(); ++I) {
        const FVector2D P = Corner + FVector2D(Lod.Positions[I].Y, Lod.Positions[I].X) / 100;
        Inside[I] =
            P.X > kArea.Min.X && P.X < kArea.Max.X && P.Y > kArea.Min.Y && P.Y < kArea.Max.Y;
    }
    TArray<uint32> Kept;
    TSet<uint32> Across; // inside, but of a triangle that reaches outside
    for (int32 I = 0; I < Lod.Indices.Num(); I += 3) {
        const uint32 *T = &Lod.Indices[I];
        if (Inside[T[0]] && Inside[T[1]] && Inside[T[2]])
            continue;
        Kept.Append(T, 3);
        for (int32 C = 0; C < 3; ++C)
            if (Inside[T[C]])
                Across.Add(T[C]);
    }
    // They move to the nearest point of the border, or past the corner to the corner itself.
    double Step = 0;
    for (int32 I = 0; I + 1 < Lod.Positions.Num() && Step <= 0; ++I)
        Step = FMath::Abs(Lod.Positions[I + 1].Y - Lod.Positions[I].Y) / 100;
    for (uint32 I : Across) {
        FVector3f &V = Lod.Positions[I];
        const FVector2D P = Corner + FVector2D(V.Y, V.X) / 100;
        FVector2D To = P;
        for (int32 Axis = 0; Axis < 2; ++Axis) {
            if (P[Axis] - kArea.Min[Axis] < Step)
                To[Axis] = kArea.Min[Axis];
            else if (kArea.Max[Axis] - P[Axis] < Step)
                To[Axis] = kArea.Max[Axis];
        }
        // The raster ends half a pixel before the square does.
        const auto Height = [&Terrain](const FVector2D &At) {
            return Terrain.height(FMath::Clamp(At.X, kArea.Min.X + 0.5, kArea.Max.X - 0.5),
                                  FMath::Clamp(At.Y, kArea.Min.Y + 0.5, kArea.Max.Y - 0.5));
        };
        V.X = (To.Y - Corner.Y) * 100;
        V.Y = (To.X - Corner.X) * 100;
        V.Z += (Height(To) - Height(P)) * 100;
    }
    Lod.Indices = MoveTemp(Kept);
}

} // namespace ArelaCliff
