#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "Tuning.h"
#include "arela/opening.h"
#include "arela/solids.h"
#include "arela/species.h"

#include "ArelaBird.generated.h"

class AArelaWorld;
class UCameraComponent;
class UArelaGannet;
class UArelaSound;
class AArelaFish;
class AArelaSplash;

// What the player's hands do during one fixed step, before anything is made of it. The recordings
// of scripts/play keep these, so a flight can be flown again exactly.
struct FHands {
    FVector2D Stick = FVector2D::ZeroVector, Look = FVector2D::ZeroVector,
              Mouse = FVector2D::ZeroVector; // mouse counts since the step before
    double Bank = 0, Flap = 0, Fold = 0;
    enum EButton {
        Acro = 1,
        Brake = 2,
        Land = 4,
        Gaze = 8,
        Rewind = 16,
        Pad = 32, // the gamepad is what flies
        HourUp = 64,
        HourDown = 128,
        WeatherUp = 256,
        WeatherDown = 512,
        Nearer = 1024,
        Farther = 2048,
        Around = 4096, // the mouse looks around instead of steering
        Pause = 8192,
        Music = 16384,
        Names = 32768,
        Change = 65536,      // of bird: only to try them, the player does it in the pause
        ChangeBack = 131072, // to the one before; with three birds, these two reach any
        Taps = Change | ChangeBack | Names | Music | Pause | HourUp | HourDown | WeatherUp |
               WeatherDown | Nearer | Farther
    };
    int32 Buttons = 0;
    int32 Goes = 0; // to one of the Arrivals, counted from 1, before the step
    bool Has(EButton B) const { return (Buttons & B) != 0; }
    bool Press() const { // more than the mouse moving
        return Bank != 0 || Flap > 0.15 || Fold > 0.15 ||
               FMath::Max(Stick.Size(), Look.Size()) > 0.25 || (Buttons & ~Pad) != 0;
    }
};

// The player: steps arela::Flight at its fixed rate, draws it interpolated, and owns the camera.
UCLASS()
class AArelaBird : public APawn {
    GENERATED_BODY()

  public:
    AArelaBird();

    void StartAt(const arela::Vec3 &Pos, double Azimuth, double Speed);
    void StartPerched(const arela::Vec3 &Feet, double Azimuth);
    // To one of the Arrivals, at the next frame: as if the game began there, but for the hour,
    // the weather and what the player likes of the camera.
    void GoTo(int32 Place) { Going = Place + 1; }
    // The camera comes in from the sea to the bird on its rail, as soon as it no longer waits. Any
    // key hurries it, and does nothing else.
    void Open() {
        Opening = arela::Opening();
        bDeaf = true;
    }
    bool IsOpening() const { return Opening.IsSet(); }
    // Another bird from the next step on, as with the key.
    void Choose(arela::Kind Next) {
        const int32 On = (int32(Next) - int32(Kind) + arela::Kinds) % arela::Kinds;
        Changes = On == 1 ? FHands::Change : On == 2 ? FHands::ChangeBack : 0;
    }
    const arela::BirdState &GetState() const { return Flight.state(); }
    const arela::BirdState &GetStart() const { return Start; } // where it was put
    const arela::FlightInput &GetInput() const { return Input; }

    TOptional<arela::FlightInput> Scripted; // set by the demo: replaces the player
    TArray<FHands> Replay;                  // one for each step: replaces the player too
    int32 Stepped = 0;                      // fixed steps since the beginning
    // Moves the bird instead of its flight: the state to fill and the time to come.
    TFunction<void(arela::BirdState &, double)> Guide;
    double GetAimYaw() const { return AimYaw; }
    double GetAimPitch() const { return AimPitch; }
    FVector2D GetLook() const { return LookOffset; } // degrees off the course, looking around
    double GetZoom() const { return Zoom; }
    const FHands &GetHands() const { return Hands; }
    int32 GetSteps() const { return Steps; } // fixed steps in this frame
    // Another bird takes its place, in the air or at rest: it goes on from where this one was, as
    // fast and to the same side, and while a wisp of mist passes by its body changes. bNow: at
    // once.
    void Become(arela::Kind Bird, bool bNow = false);
    arela::Kind GetKind() const { return Kind; }
    const arela::FlightParams &GetParams() const { return Flight.params; }
    // Flies ahead without drawing.
    void Skip(double Seconds);
    FTuning Tuning;
    bool bRewinding = false;
    bool bWaiting = false; // held still, behind the title or the question before leaving
    bool UsesGamepad() const { return Hands.Has(FHands::Pad); }
    // What the hands can do with each device, and with which keys: from the bindings themselves.
    static TArray<TPair<FString, FString>> Controls(bool bPad);
    static bool Tapped(const APlayerController &Player, FHands::EButton Button); // just now
    void Hush(bool bHush); // the sound fades away, or comes back

  protected:
    virtual void BeginPlay() override;
    virtual void Tick(float Seconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent *Component) override;

  private:
    void MakeActions();
    FVector2D Value(FName Action) const;
    void ReadHands();
    void PassOpening(double Seconds);
    void Steer();
    void Return();
    void Arrive(int32 Place);
    void Step();
    void PoseBird(double Alpha, float Seconds);
    void MoveCamera(float Seconds);
    void MakeSound(float Seconds);
    void HoldFish();
    void PutOn(); // the body of the bird that flies
    void LeaveTrails(float Seconds);

    UPROPERTY() TMap<FName, TObjectPtr<class UInputAction>> Actions;
    UPROPERTY() TObjectPtr<class UInputMappingContext> Context;
    UPROPERTY() TObjectPtr<UCameraComponent> Camera;
    UPROPERTY() TObjectPtr<UArelaGannet> Body;
    UPROPERTY() TObjectPtr<UArelaSound> Sound;
    UPROPERTY() TObjectPtr<AArelaWorld> World;
    UPROPERTY() TObjectPtr<AArelaFish> Fish;
    UPROPERTY() TObjectPtr<AArelaSplash> Splash;
    UPROPERTY() TObjectPtr<class AArelaSea> Water;
    TSharedPtr<class FArelaStill> Still;
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Catch; // the fish in the bill

    arela::Flight Flight;
    arela::Kind Kind = arela::Kind::Nor;
    int32 Changes = 0;          // chosen in the pause, for the next hands
    arela::FlightParams FlewAs; // how it flew when it began to change
    double Changed = 1e9;       // s since then
    bool bWears = true;         // its own body
    arela::FlightInput Input;
    arela::BirdState Previous, Start;
    TArray<arela::BirdState> Past; // up to 8 s, oldest first
    double Accumulated = 0, Clock = 0;
    double CrashTimer = 0;

    FHands Hands;                      // of this frame, the mouse divided among its steps
    int32 Steps = 0, InFrame = 0;      // and the one being done
    int32 Going = 0;                   // see GoTo
    TOptional<arela::Opening> Opening; // the first picture of the game, while it lasts
    bool bDeaf = false;                // to the hands: until the key that hurried it is let go
    bool bPadBefore = false;
    double AimYaw = 0, AimPitch = 0; // degrees, compass; mouse flight
    FVector2D MouseStick = FVector2D::ZeroVector;
    bool bFree = false;                           // the mouse flies it as a stick
    FVector2D LookOffset = FVector2D::ZeroVector; // degrees
    FVector DrawnAt = FVector::ZeroVector;
    FVector Aside = FVector::ZeroVector; // from the axis of the figure to the bird
    double CamYaw = 0, CamPitch = 0, CamDistance = 4, CamFov = 75, CamClear = 1, CamNear = 0;
    FVector Slope = FVector::UpVector; // of the water that it floats on
    double Rolled = 0, RollSide = 1;   // turned over in a plunge, 0..1, and which way
    double CamRoll = 0, Buffet = 0;
    arela::Boom CamArm;
    FVector CamSpeed = FVector::ZeroVector; // follows the bird's velocity, m/s, Unreal axes
    double GazeAngle = 0;
    double CamSize = 1;           // times the distance and the height, for the size of the bird
    double CamZoom = 1, Zoom = 1; // times the distance: drawn, and asked for
    double CamSide = 1, Side = 1; // which side the camera is on: -1 left, 1 right
    double Perched = 0, Diving = 0, Sunk = 0, OnRail = 0; // 0..1, how much of the camera of each
    bool bLandHeld = false, bLeaves = false;
    double CatchLeft = 0; // s until the fish is swallowed
    double Wet = 0;       // s of dripping left
    double Turbulence = 0;
    FVector Tips[2] = {FVector::ZeroVector, FVector::ZeroVector}; // of the wings, as last drawn
    double Vapour = 0;                                            // behind them, 0..1
    arela::Vec3 LastAir;
    double SplashLeft = 0; // s that the splash is still told to the sound
    double RockDistance = 1e4, CoastPan = 0, NextLook = 0;
    bool bGazing = false, bGazeHeld = false;
    double Swoop = 0;     // s that the aim still comes up after a dive
    bool bSoaked = false; // out of the water with the wings still held closed
};
