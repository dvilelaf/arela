#pragma once

#include "ArelaCliff.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "arela/raster.h"
#include "arela/sea.h"
#include "arela/solids.h"
#include "arela/weather.h"
#include "arela/wind.h"

#include "Async/Future.h"

#include <memory>
#include <vector>

#include "ArelaWorld.generated.h"

// The level: relief, sea, sky and the wind of the flight. Everything is made in code at load, and
// the bird collides with the raster itself, not with the mesh.
UCLASS()
class AArelaWorld : public AActor {
    GENERATED_BODY()

  public:
    AArelaWorld();
    virtual void PostInitializeComponents() override;
    virtual void Tick(float Seconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    const arela::Terrain &GetTerrain() const { return *Terrain; }
    // What people have built; none of them if it has not been made.
    const arela::Solids &GetSolids() const { return Solids; }
    const arela::Wind &GetWind() const { return Air; }
    const arela::Sea &GetSea() const;
    // The sea and the wind of another weather. Only the sky calls this: see AArelaSky::SetWeather.
    void SetWeather(const arela::Weather &Next, double Seconds);

  private:
    void LoadTerrain();
    void BuildTerrainMesh();
    void WetGround(double Seconds);
    void MoveTrees(double Seconds);
    void Arrive();
    std::unique_ptr<const arela::Wind> Blow(const arela::Weather &Weather) const;

    // One wind over the relief turning into another.
    struct FAir final : arela::Wind {
        std::unique_ptr<const arela::Wind> From, To;
        double Share = 1;
        arela::Vec3 at(const arela::Vec3 &P, double T) const override {
            const arela::Vec3 Next = To->at(P, T);
            return Share < 1 ? From->at(P, T) * (1 - Share) + Next * Share : Next;
        }
        double gale() const override {
            return Share < 1 ? From->gale() * (1 - Share) + To->gale() * Share : To->gale();
        }
    };

    std::shared_ptr<const arela::Terrain> Terrain;
    arela::Solids Solids;
    std::shared_ptr<const ArelaCliff::FStrip> Strip; // null if it has not been made
    double FirstPicture = -1;                        // s
    bool bArrived = false;
    double Rain = 0, Swell = 0; // on the ground now, behind the weather
    arela::Weather Sky;         // the weather that the ground follows
    FVector2D Breeze = FVector2D::ZeroVector, Travel = FVector2D::ZeroVector; // see Blow
    FAir Air;
    TFuture<std::unique_ptr<const arela::Wind>> NextAir; // worked out on another thread
    TOptional<arela::Weather> Wanted;
    double AirSeconds = 1;
    FBox2D Flown; // where the wind is worked out, core frame
    UPROPERTY() TObjectPtr<class AArelaSea> Sea;
    FBox2D Bounds; // core frame, metres
    struct FDetail {
        FBox2D Bounds;
        double Cell; // m
    };
    TArray<FDetail> Detail; // finest first
};
