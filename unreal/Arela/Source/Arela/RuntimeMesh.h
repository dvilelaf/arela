#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;

struct FRuntimeLod {
    TArray<FVector3f> Positions, Normals;
    TArray<uint32> Indices;
};

// A static mesh made at run time, in the editor binary and in a packaged game alike.
// Lods go from fine to coarse; each one takes over at half the screen size of the previous one.
UStaticMesh *MakeRuntimeMesh(UObject *Outer, const TArray<FRuntimeLod> &Lods,
                             UMaterialInterface *Material);
