#pragma once

#include "ArelaText.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "arela/vec.h"
#include "arela/weather.h"

#include "ArelaSky.generated.h"

class UMaterialInstanceDynamic;

// Where the sun and the moon are, seen from the coast (43.75 N, 7.9 W).
namespace Heavens {

// A day number that counts from 0 h UT of 31 December 1999, from official Spanish time.
double Day(int32 Year, int32 Month, int32 Date, double Hour);

struct FBodies {
    arela::Vec3 Sun, Moon;           // unit vectors towards them, core frame
    double MoonLit;                  // share of the disc in sunlight, 0 to 1
    arela::Vec3 EastX, EastY, EastZ; // axes of the sky: spring point, 6 h, north pole
};
FBodies At(double Day);

// The light on level ground, with a share of the sky closed by clouds.
struct FLight {
    double Dark;    // 0 to 1, from day to night
    double Stars;   // 0 to 1, how much they stand in for a moon
    double MoonLux; // of the moon, or of the stars
    double Lux;     // of everything
    double Bright;  // what the eye gets used to, in stops
};
FLight Light(const FBodies &B, double Closed);
EWord Name(double Day); // what people call that moment of the day

} // namespace Heavens

// What the sky does with a weather. Every number changes smoothly with it.
struct FSkyLook {
    double Cover, Showers;                 // shares of the sky
    double Base, Thickness, Sheet, Dense;  // of the clouds: m, m, 0 towers to 1 sheet, 1/m
    double Cap;                            // the cloud on the ridge, 0 to 1
    double Bite, Ice;                      // small noise at their edges; high ice clouds
    double Haze, HazeHalf, Mist, MistHalf; // 1/m at sea level, and m to halve it
    double Overcast;                       // 0 to 1, how much of the sun the clouds take on average

    explicit FSkyLook(const arela::Weather &W);
    // On the way from one to another, S from 0 to 1: everything at once and without a jump.
    static FSkyLook Between(const FSkyLook &A, const FSkyLook &B, double S);
};

// Sun, moon, stars, clouds, haze, rain, lamps and exposure, from one clock and one weather.
//   -ArelaHour=21.25  -ArelaDate=2027-04-21  -ArelaWeather=calm|nordes|clearing|storm|fog
//   -ArelaShotsSky=<file>  captures: name east north up azimuth elevation fov hour weather
//   -ArelaLapse=<from>,<to>,<frames>  with it: from the first camera, one picture a frame
// T and the D-pad up and down move the hour, Y and left and right the weather.
UCLASS()
class AArelaSky : public AActor {
    GENERATED_BODY()

  public:
    AArelaSky();
    virtual void BeginPlay() override;
    virtual void Tick(float Seconds) override;

    // The weather asked for, over the whole game: sky, sea and the wind of the flight.
    void SetWeather(const arela::Weather &Next, double Seconds);
    arela::Weather GetWeather() const { return Between(From, To, Share); }
    // Visibility changes by ratios: in metres, fog would come all in the last seconds.
    static arela::Weather Between(const arela::Weather &A, const arela::Weather &B, double S);
    // How many of the hours left pass in this time.
    static double Stride(double Day, double Hours, double Seconds);
    void SetHour(double Hour);
    double GetHour() const;
    // What the keys have asked for: how many times, and in words what comes with the last one.
    int32 GetOrders() const { return Orders; }
    const FString &GetOrder() const { return Order; }
    // More or less that of the air at the horizon as it is seen, to cover the picture with it.
    FLinearColor GetVeil() const;
    // Only the sky, at once: the sea and the wind stay as they are.
    void Show(const arela::Weather &Now, double Hour);

  private:
    struct FShot {
        FString Name;
        FVector At;
        FRotator View;
        float Fov;
        double Hour;
        FString Weather;
    };

    void PaintNoise();
    void MakeLamps();
    void Keys(double Seconds);
    void Light(double Seconds, const FVector &Eye);
    void LoadShots();
    void TickShots();
    void PlaceShot();

    double Midnight = 0, Clock = 0; // day number of the date's midnight, hours since then
    double Glide = 0;               // hours still to pass quickly
    arela::Weather From, To;
    double Share = 1, ChangeSeconds = 1;
    FSkyLook Old{arela::weather::clearing()}; // the look when the change began, and how much the
    double OldShut = 0, Shut = 0;             // clouds closed the sky over the camera; now
    int32 Current = 0, Orders = 0;
    FString Order;
    FVector2D Blown = FVector2D::ZeroVector, BlownIce = FVector2D::ZeroVector; // m north, east
    double Risen = 0, Fallen = 0, Life = 0;
    double Jumped = 1; // s that the eye still takes to be in another light at once
    FVector EyeBefore = FVector::ZeroVector;

    TArray<FShot> Shots;
    int32 Shot = 0, Settled = 0, Waited = 0; // frames
    double PlacedAt = 0;
    double LapseFrom = 0, LapseTo = 0;
    int32 LapseFrames = 0;
    FString Out;

    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Sun;
    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Moon;
    UPROPERTY() TObjectPtr<class USkyAtmosphereComponent> Air;
    UPROPERTY() TObjectPtr<class UVolumetricCloudComponent> Clouds;
    UPROPERTY() TObjectPtr<class USkyLightComponent> Ambient;
    UPROPERTY() TObjectPtr<class UExponentialHeightFogComponent> Fog;
    UPROPERTY() TObjectPtr<class UPostProcessComponent> Lens;
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Dome;
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Rain;
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Showers;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CloudPaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DomePaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RainPaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ShowerPaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VillagePaint;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> LighthousePaint;
    UPROPERTY() TArray<TObjectPtr<class UTexture>> Noises;
    UPROPERTY() TObjectPtr<class ACameraActor> Camera;
};
