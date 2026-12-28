#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "arela/flight.h"

#include "ArelaDirector.generated.h"

class AArelaBird;

// Writes the telemetry, and runs the game without a player:
//   -ArelaDemo[=seconds]     scripted flight (default 30 s, repeated every 30 s), then quits
//   -ArelaShots=<file>       one capture per line: name east north up azimuth elevation fov
//                            with -ArelaDemo too, one flight through all of them in those seconds
//   -ArelaOut=<folder>       captures and summary (default Saved/Arela)
//   -ArelaStage=<file>       puts the bird in the poses of the file and captures each one
//   -ArelaEvery=<seconds>    with -ArelaStage, a capture every so often on the way too
//   -ArelaClip               every frame of the demo, or one a second of the first 18 s of a game
//   -ArelaRocks              thousands of dense Nanite rocks, for the stability test
//   -ArelaTelemetry          CSV of a normal game too, and flight.txt: what the hands did
//   -ArelaReplay=<file>      flies a flight.txt again, or follows a route. See scripts/ue-replay
//   -ArelaFrom=<s> -ArelaFor=<s>  only that part
//   -ArelaAsPlayed           the picture inside follows the graphics card, as when a person plays
//   -ArelaPercent=<n>        and begins at this % of the lines of the screen (default: 1080 lines)
//   -ArelaSmallCard=<0|1>    as if the card had less than 7 GB of its own, or more
//   -ArelaOpening            and with the first picture of the game, if it begins on the rail
//   -ArelaFilm=<file>        every picture of it, raw, at a fixed 60 a second
UCLASS()
class AArelaDirector : public AActor {
    GENERATED_BODY()

  public:
    AArelaDirector();
    static bool IsWanted();
    static bool IsPlaying(); // a person flies: no script on the command line

  protected:
    virtual void BeginPlay() override;
    virtual void Tick(float Seconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

  private:
    struct FShot {
        FString Name;
        FVector At;
        FRotator View;
        float Fov;
    };

    // A line of the stage file. The bird starts there, flies with fixed input and is captured after
    // Seconds, at the next flap phase if one is asked for. Dist 0 = the camera of the game.
    // A height under zero counts up from the ground or the sea below.
    struct FAct {
        FString Name;
        arela::Vec3 At;
        double Azimuth, Speed;
        arela::FlightInput In;
        double Seconds, Phase;             // Phase in turns, -1 = any
        double EyeAzimuth, EyeUp, EyeDist; // degrees from the course of the bird, degrees, m
    };

    void TickDemo(double Now);
    void TickShots(float Seconds);
    void TickStage(float Seconds);
    void FollowPath(double Now);
    bool LoadReplay(const FString &File);
    void TickReplay();
    void WriteHands();
    void Film(int32 Width, int32 Height, const TArray<FColor> &Picture);
    void PlaceShot();
    void Capture(const FString &Name);
    void Record(float Seconds);
    void Summarize();
    void SpawnRocks();
    void Quit();

    UPROPERTY() TObjectPtr<AArelaBird> Bird;
    UPROPERTY() TObjectPtr<class AArelaWorld> Relief;
    UPROPERTY() TObjectPtr<class ACameraActor> Eye;

    FString Out;
    TUniquePtr<FArchive> Csv;
    TUniquePtr<FArchive> HandsFile; // what the hands do
    TArray<float> Frames, Gpus;     // ms, without the first seconds and without captures
    double DemoSeconds = 0, Began = -1;
    int32 Mark = 0; // of the demo, the one ahead
    arela::Vec3 From{0, 0, 0};
    double PlacedAt = 0; // s
    int32 Lap = 0, NextCapture = 0, SkipFrames = 0;
    TArray<FShot> Shots;
    int32 Shot = 0, Settled = 0;
    TArray<FAct> Acts;
    int32 Act = -1;
    double ActTime = 0, Every = 0; // s
    int32 Taken = 0;               // captures on the way
    bool bDives = false;
    bool bReplay = false;
    double ReplayFrom = 0, ReplayFor = 60, ReplayLasts = 0; // s
    FILE *Pictures = nullptr;
    bool bClip = false;
    bool bQuitting = false;
};
