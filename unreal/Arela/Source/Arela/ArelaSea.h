#pragma once

#include "ArelaGannet.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "arela/ocean.h"
#include "arela/wake.h"

#include <memory>
#include <vector>

#include "ArelaSea.generated.h"

class UInstancedStaticMeshComponent;
class UPostProcessComponent;
class UMaterialInstanceDynamic;
class UTexture2D;
class UTextureRenderTarget2D;
struct FSeaRipples;

// The sea that is drawn and the sea that the bird touches: one arela::Ocean. See docs/sea.md.
//   -ArelaWeather=calm|nordes|clearing|storm|fog   (default clearing)
//   -ArelaSeaCheck   logs the difference between the GPU and the Ocean, and the cost of each pass
UCLASS()
class AArelaSea : public AActor {
    GENERATED_BODY()

  public:
    AArelaSea();
    virtual void PostInitializeComponents() override;
    virtual void Tick(float Seconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    // The weather asked for on the command line.
    static arela::Weather StartWeather();
    // Turns the sea into that of another weather. During a change, the last one asked for waits.
    void SetWeather(const arela::Weather &Next, double Seconds);

    // Now, also while it changes.
    arela::Weather GetWeather() const { return arela::lerp(Weather, Target, Change); }

    // The bird as it is drawn in this frame, for its reflection and what it leaves on the water.
    // Tips: of the wings, left and right. Floats: 0..1, whether it rests on the water. Gives how
    // much each of them cuts the water, 0..1.
    FVector2D Follow(const arela::BirdState &Bird, const FVector (&Tips)[2],
                     TArray<FBirdRod> &&Rods, double Floats);

    // Height of the surface as it is drawn now, whatever time the caller passes.
    const arela::Sea &GetSurface() const { return Surface; }

  private:
    struct FSurface final : arela::Sea {
        const AArelaSea *Owner = nullptr;
        double height(double X, double Y, double) const override {
            return Owner->Ocean->height(X, Y, Owner->GetWorld()->GetTimeSeconds());
        }
    };
    // A window of the foam that follows the camera; two textures, one written from the other.
    struct FFoam {
        double Cell; // m
        int32 Size;
        FVector2D Corner = FVector2D(1e9, 1e9);
        int32 Last = 0;
        double Waited = 0; // s since it was drawn
    };

    // A cloud of drops thrown up by a wave against the rock.
    struct FPuff {
        FVector At, Speed; // core frame, metres
        float Age, Life, Size, Seed;
    };

    void LoadCoast();
    void BuildMesh();
    void FillData(double Now, const arela::Vec3 &Camera);
    FVector2D RestOf(double X, double Y, double Now) const; // of the water that is now there
    void StepFoam(int32 Window, const FVector2D &Eye, double Seconds);
    // Whether the water mirrors what the screen shows, or only the sky.
    void MirrorLand(const FVector2D &Eye, double Seconds);
    void DrawFoam(int32 Window, UMaterialInstanceDynamic *Pen, const FVector2D &Shift,
                  double Seconds, double Ago);
    void Blend(double Seconds);
    void Spray(double Now, double Seconds, const arela::Vec3 &Camera);
    void CheckGpu(double Now);

    FSurface Surface;
    arela::Weather Weather, Target, Waiting;
    double Change = 1, ChangeSeconds = 0, WaitingSeconds = -1;
    std::unique_ptr<const arela::Ocean> From, To, Ocean;
    arela::ShoreField Shore;
    double Before = 0; // time of the last frame
    FVector2D Anchor = FVector2D::ZeroVector;
    int32 AtlasHalf = 0;      // rows of the near tiles in the atlas, for four channels
    FVector2f FarRange{0, 1}; // lowest extra and range of the far level
    FFoam Foams[2] = {{0.5, 1024}, {4, 1024}};
    TSharedPtr<FSeaRipples> Ripples;
    std::vector<arela::ShoreField::Rock> Rocks; // in random order
    int32 NextRock = 0;
    TMap<int32, double> Struck; // when each rock last threw spray
    TArray<FPuff> Puffs;
    FRandomStream Random{3};
    int32 Frames = 0;
    double NearLand = 1; // 0..1, followed
    arela::Wake Wake;
    TArray<FBirdRod> Mirrored; // the bird, while it is near the water
    double Afloat = 0;         // 0..1
    double LastUnder = -1e3;   // s, when the bird was last under water
    double Clear = 0;          // m, of the bird over the water

    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Material;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
    UPROPERTY() TObjectPtr<UPostProcessComponent> Lens;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Pens;
    UPROPERTY() TObjectPtr<UTexture2D> Data;
    UPROPERTY() TObjectPtr<UTexture2D> Noise;
    UPROPERTY() TObjectPtr<UTexture2D> ShoreMap;
    UPROPERTY() TObjectPtr<UTexture2D> ShoreTiles;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> RippleMaps;
    UPROPERTY() TArray<TObjectPtr<UTextureRenderTarget2D>> FoamMaps; // two for each window
};
