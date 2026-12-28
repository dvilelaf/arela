#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "arela/vec.h"

#include "ArelaSplash.generated.h"

class AArelaWorld;
class UCameraComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// What a gannet does to the water: the plume and its crown when it goes in, the burst when it comes
// out, the bubbles below, and the look of the sea from inside.
UCLASS()
class AArelaSplash : public AActor {
    GENERATED_BODY()

  public:
    AArelaSplash();
    virtual void PostInitializeComponents() override;
    virtual void Tick(float Seconds) override;

    // Going in at speed: Power 1 is a full dive.
    void Plunge(const arela::Vec3 &At, const arela::Vec3 &Velocity, double Power);
    // Coming out: Power 1 is Nor beating up after a plunge.
    void Burst(const arela::Vec3 &At, const arela::Vec3 &Velocity, double Power);
    void Drip(const arela::Vec3 &At, const arela::Vec3 &Velocity); // from wet feathers
    // A wing tip that cuts the water, or nearly: Strength 0..1.
    void Skim(const arela::Vec3 &At, const arela::Vec3 &Velocity, double Strength, double Seconds);
    // Vapour in the air, between two pictures, from one place to another of the core frame.
    void Thread(const arela::Vec3 &From, const arela::Vec3 &To, double Strength);
    // A wisp of mist round the bird, Wide metres from tip to tip, that goes with it for less than a
    // second: in it, another bird takes its place.
    void Wrap(const arela::Vec3 &Ahead, const arela::Vec3 &Right, double Wide);
    // One of each kind, for the warm-up: what is not drawn behind the title stops the picture
    // when it is first seen.
    void Rehearse(const arela::Vec3 &At);
    void Carry(const arela::Vec3 &Bird) { Carried = {Bird.x, Bird.y, Bird.z}; }
    void Bubble(const arela::Vec3 &At, const arela::Vec3 &Velocity, int32 Count);
    // True while the first frames of the game, behind the title, draw everything once: otherwise
    // the first splash would wait for its shaders.
    bool IsWarming() const { return GetWorld()->GetTimeSeconds() < 2; }
    // Colours what the camera sees if it is under the surface.
    void Look(UCameraComponent &Camera, double Surface);

    // The light on the sea, 1 on a clear day: for what glows by itself in the picture.
    double GetDay() const { return FMath::Min(Lux / 50000, 1.0); }

  private:
    void Measure();
    double Lux = 50000;
    FVector Shines = FVector::UpVector; // towards the brightest light
    enum EKind { Mist, Drop, Bubbles, Crown, Threads, Wisps, Kinds };
    struct FBit {
        FVector At, Speed; // core frame, metres; of a thread, its middle and its length;
                           // of a wisp, from the bird
        double Age, Life, Size, Seed;
    };
    void Throw(EKind Kind, const FBit &Bit);
    double Any(double From, double To) { return Random.FRandRange(float(From), float(To)); }

    // Many small ones and a few large.
    double Fine(double From, double To) { return FMath::Lerp(From, To, FMath::Cube(Any(0, 1))); }

    FVector Carried = FVector::ZeroVector; // of the bird
    bool bUnder = false;                   // the camera is under water
    double Film = 0;                       // of water on the glass: 1 as it comes out, 0 when dry
    TArray<FBit> Bits[Kinds];
    FRandomStream Random{5};
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Shown; // one for each kind
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Under;
    UPROPERTY() TObjectPtr<AArelaWorld> World;
    UPROPERTY() TArray<TObjectPtr<class UDirectionalLightComponent>> Lights; // sun and moon
};
