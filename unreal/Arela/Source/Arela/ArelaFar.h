#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "ArelaFar.generated.h"

// The land out to the horizon, around the coast that AArelaWorld draws: mid_60m and far_240m with
// their aerial photos. Only a picture: the bird never gets there.
UCLASS()
class AArelaFar : public AActor {
    GENERATED_BODY()

  public:
    AArelaFar();

  protected:
    virtual void BeginPlay() override;
};
