#pragma once

// The only place where the core frame (metres, X east, Y north, Z up, right-handed) meets the
// Unreal frame (centimetres, X north, Y east, Z up, left-handed). Swapping X and Y is the
// handedness change, so directions and cross products keep their meaning on both sides.
#include "CoreMinimal.h"
#include "arela/vec.h"

namespace Frame {

inline FVector Direction(const arela::Vec3 &V) { return FVector(V.y, V.x, V.z); }
inline FVector ToUnreal(const arela::Vec3 &V) { return Direction(V) * 100.0; }
inline arela::Vec3 ToCore(const FVector &V) { return {V.Y / 100.0, V.X / 100.0, V.Z / 100.0}; }

// A body whose nose points along Forward and whose back points along Up (core directions).
inline FQuat Rotation(const arela::Vec3 &Forward, const arela::Vec3 &Up) {
    return FRotationMatrix::MakeFromXZ(Direction(Forward), Direction(Up)).ToQuat();
}

// Compass azimuth (0 north, 90 east) and elevation, in degrees. Unreal's yaw is the azimuth.
inline FRotator Compass(double Azimuth, double Elevation) {
    return FRotator(Elevation, Azimuth, 0.0);
}

} // namespace Frame
