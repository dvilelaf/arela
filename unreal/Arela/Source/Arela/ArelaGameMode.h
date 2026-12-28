#pragma once

#include "ArelaCaption.h"
#include "ArelaNames.h"
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"

#include "ArelaGameMode.generated.h"

class AArelaBird;

UCLASS()
class AArelaGameMode : public AGameModeBase {
    GENERATED_BODY()

  public:
    AArelaGameMode();
    virtual void InitGame(const FString &Map, const FString &Options, FString &Error) override;
    virtual void RestartPlayer(AController *Player) override;

    // In the updraft off the edge of O Limo, along the wall.
    static void PlaceAtStart(AArelaBird &Bird);
};

// The title that gives way to the flight, and the pause. While flying there is nothing on screen,
// but for the names of the coast when asked for, a word on the hour or the weather that comes, and
// the numbers when arela.debug is 1.
UCLASS()
class AArelaHud : public AHUD {
    GENERATED_BODY()

  public:
    AArelaHud();
    virtual void BeginPlay() override;
    virtual void DrawHUD() override;
    virtual void Tick(float Seconds) override;
    TSharedPtr<class SArelaPause> GetPause() const { return Pause; } // none while flying
    bool IsTravelling() const { return Goes >= 0; }
    bool ShowsNames() const { return bNames; }
    const FArelaNames &GetNames() const { return Names; }
    const FArelaCaption &GetCaption() const { return Caption; }

  private:
    void OpenPause();
    void Resume();
    void Travel(double Seconds);

    TSharedPtr<class SWidget> Opening; // the logo and the title, until they are over
    TSharedPtr<class SArelaPause> Pause;
    FArelaPen Pen;
    FArelaNames Names;
    FArelaCaption Caption;
    int32 Orders = 0;    // of the sky, told already
    bool bNames = false; // -ArelaNames starts with them, to film a recorded flight
    // On the way to one of the Arrivals the picture goes into the colour of the sky, and comes out
    // of it there.
    int32 Goes = -1;
    bool bHeld = false;             // it is there already, and waits for the ground
    double Travelled = 0, Veil = 0; // s; 0..1
};
