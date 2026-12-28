# Frames and formats

What the tools, the core and the game agree on.

- **Core frame:** metres, seconds, radians, double precision. X east, Y north, Z up. Local origin = EPSG:25829 E 587000, N 4845000, height 0 = REDNAP mean sea level.
- **Unreal frame:** centimetres, left-handed. `UE.X = north*100`, `UE.Y = east*100`, `UE.Z = up*100`.
- **Places (local east, north):** O Limo (750, 184); Herbeira (-1862, -3349); Ortegal (3944, 2093); Cedeira (-10804, -10455); Vilarrube (-12396, -12361).
- **Terrain raster:** little-endian float32 `.f32` rows from north to south, columns west to east, pixel centres, no-data = -9999; beside it `<name>.json` with `width, height, cell_m, east0_m, north0_m` (centre of the first pixel, local frame).
- **Sound:** `Soundscape::set` wants `stroke` as wing position (+1 top, -1 bottom, 0 gliding); the game derives it from the flap phase and strength.
- **Core interfaces** (`ArelaCore/Public/arela/`): `vec.h` (`struct Vec3 {double x,y,z;}` with operators), `terrain.h` (`struct Terrain { virtual double height(double x,double y) const=0; }`), `wind.h` (`struct Wind { virtual Vec3 at(const Vec3& p,double t) const=0; }`), `sea.h` (`struct Sea { virtual double height(double x,double y,double t) const=0; }`), `flight.h` (the bird).
