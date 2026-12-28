#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "arela/fish.h"
#include "arela/flock.h"
#include "arela/raster.h"

#include "ArelaFish.generated.h"

class AArelaSplash;
class AArelaWorld;
class UInstancedStaticMeshComponent;

// The schools of arela::FishSchools and what gives them away: fish under the surface, darker water,
// glints, and other gannets that circle and dive over them. And the gannets that pass in a line.
//   -ArelaFlock=<east>,<north>,<up>,<azimuth>  a line there from the start, for captures
//   -ArelaFlock=none                           no line, to measure what it costs
UCLASS()
class AArelaFish : public AActor {
    GENERATED_BODY()

  public:
    AArelaFish();
    virtual void PostInitializeComponents() override;
    virtual void Tick(float Seconds) override;

    // One step of the flight. True when the bird has just caught a fish.
    bool Step(const arela::BirdState &Bird);
    arela::Vec3 GetSchool() const { return Schools.schools().front().center; }

  private:
    // A gannet of a flock: circles, dives, comes out and climbs back, over and over.
    struct FBird {
        int32 School;
        double Radius, Height, Turn, Start, Side, Circle, Offset; // m, rad, s
        int32 Dives = 0;
    };
    enum EPose { Glide, Beat0, Beat1, Beat2, Beat3, Arrow, Poses };
    enum ESign { Dark, Glint, Signs };

    FVector Place(const FBird &Bird, double Now, double &Into) const; // core frame, m
    void DrawFlock(double Now, double Seconds, const FVector &Eye);
    void DrawSchools(double Now, const FVector &Eye);
    void DrawLine(double Seconds, const FVector &Eye);

    arela::FishSchools Schools;
    arela::RasterTerrain Coast; // distance to it
    TArray<FBird> Flock;
    arela::PassingFlock Passing;
    arela::Guest Nor;
    bool bPlaced = false; // by -ArelaFlock: it tells in the log, each second, where they are
    double LineTime = 0;  // s
    TArray<FTransform> LineBefore;
    TArray<float> WingsBefore;
    FVector EyeBefore = FVector::ZeroVector, EyeSpeed = FVector::ZeroVector; // Unreal frame
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Birds;     // one for each pose
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Marks;     // one for each sign
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fish;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Line; // null: none
    UPROPERTY() TObjectPtr<AArelaWorld> World;
    UPROPERTY() TObjectPtr<AArelaSplash> Splash;
};
