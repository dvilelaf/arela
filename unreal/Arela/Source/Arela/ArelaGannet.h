#pragma once

#include "Components/PoseableMeshComponent.h"
#include "CoreMinimal.h"
#include "arela/species.h"

#include "ArelaGannet.generated.h"

// What moves the gannet, already interpolated for this frame.
struct FGannetMotion {
    arela::BirdState State;
    double FlapPhase = 0; // rad
    double Roll = 0, Pitch = 0;
    bool bBrake = false, bPaddle = false;
    double Turbulence = 0; // 0 calm .. 1 rough air
    double Seconds = 0;    // since the last call
};

// A piece of the bird as a rod with round ends, for its reflection on the sea. World space, cm.
struct FBirdRod {
    FVector A, B;
    double RadiusA, RadiusB, PaleA, PaleB; // pale: albedo
};

// The bird that flies, any of arela::species. In the air and on its feet arela::GannetPose moves
// every bone; on the water it plays two actions. No animation graph.
UCLASS()
class UArelaGannet : public UPoseableMeshComponent {
    GENERATED_BODY()

  public:
    // Puts on the body of a bird, in the pose that it should have now. Without its model, that of
    // the gannet at its size.
    void Load(const arela::Species &Species);
    void StandOn(const arela::BirdState &Bird, const arela::Terrain &Ground) {
        Life.standOn(Bird, Ground);
    }
    void Keep(); // has the bodies of all of them at hand
    void Move(const FGannetMotion &Motion);
    FTransform GetBill() const;            // world space, X towards the tip: where a fish is held
    FVector GetWingTip(bool bRight) const; // world space
    TArray<FBirdRod> GetRods() const;

  private:
    enum EAction { Float, Swim, Actions };
    // Rotation of every bone from the rest pose, in the axes of the bird, and offset of the body.
    struct FPose {
        TArray<FQuat> Turn;
        FVector Shift = FVector::ZeroVector;
    };
    void Sample(EAction Action, double Share, FPose &Out) const; // Share 0..1 of the action
    static void Mix(FPose &To, const FPose &From, double Weight);
    const arela::Wind &GetAir() const;
    void LookAbout(double Seconds, FPose &Pose);
    void Ruffle(const FGannetMotion &Motion, const arela::Vec3 &Wind);

    TArray<FPose> Keys[Actions];
    TArray<FTransform> Rest; // component space
    TArray<int32> Parents;
    TArray<int32> Core;                      // the bone of arela::bone for each of the mesh, or -1
    FVector Joints[arela::bone::Count] = {}; // of each bone of the core now, component space
    double Hidden = 0;                       // 1: the open wings are not drawn
    TMap<FName, int32> Index;
    UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> Feathers;
    UPROPERTY() TObjectPtr<class AArelaWorld> Land;

    arela::GannetPose Life;
    FGannetMotion Last;
    double Scale = 1;  // of the mesh
    double Size = 1;   // of the bird, against Nor
    double Girth = 1;  // of its body, the same
    int32 Longest = 9; // of the primaries: the tip of the wing
    const arela::Species *Own = nullptr;
    UPROPERTY() TArray<TObjectPtr<UObject>> Kept;
    // Followed values, so that nothing jumps.
    double Clock = 0, Afloat = 0, Paddling = 0;
    double Shiver = 0, Wave = 0, Breeze = 0, BreezeWave = 0;
    // On the water it looks around.
    FRandomStream Random{11};
    double Glance = 0, Nod = 0, GlanceTo = 0, NodTo = 0, NextGlance = 1; // degrees, s
    FTransform Bill;
};
