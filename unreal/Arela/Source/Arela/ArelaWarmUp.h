#pragma once

#include "ArelaSky.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "ArelaWarmUp.generated.h"

// Behind the title it draws a few pictures of what comes later in a flight: night, storm, fog, the
// grass of O Limo, a school with its gannets, the names, the other birds that Nor can be, spray and
// vapour. The graphics card gets its programs ready the first time that each thing is drawn, and in
// flight that stops the picture for up to 0.4 s. The water from inside warms up by itself
// (AArelaSplash). It goes away when done. -ArelaNoWarmUp: without it, to compare.
UCLASS()
class AArelaWarmUp : public AActor {
    GENERATED_BODY()

  public:
    AArelaWarmUp();
    static bool IsAtWork(const UWorld &World);
    virtual void Tick(float Seconds) override;

  private:
    void Show(int32 Look);

    int32 Pictures = 0;
    double Started = 0, Ended = 0, Hour = 0;
    arela::Weather Weather;
    UPROPERTY() TObjectPtr<AArelaSky> Sky;
    UPROPERTY() TObjectPtr<class ACameraActor> Eye;
};
