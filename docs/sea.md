# The sea

`AArelaSea` draws the same `arela::Ocean` that the bird touches. It uses no Water plugin: one mesh, one
Single Layer Water material and two foam simulations.

| Piece | File |
|---|---|
| Mesh, textures, ripples, foam steps, spray, weather | `unreal/Arela/Source/Arela/ArelaSea.cpp` |
| Shaders and materials (`M_Sea`, `M_SeaFoam`, `M_Spray`, `M_SeaCheck`) | `unreal/Arela/Scripts/sea.py`, run by `generate.py` |
| Waves | `ArelaCore`, `arela/ocean.h` |
| Cameras of the captures | `unreal/Arela/Shots/sea.txt` |

## How it works

- **Mesh:** one grid of 14 nested rings around the camera, 352 256 triangles. Cells are 0.25 m near the
  camera and double at each ring; above 60 m of height all of them grow with it. The vertex shader snaps the rings to the world and morphs each one into the
  next, so there are no cracks and vertices do not swim.
- **Waves:** a small float texture carries every number of the frame: waves, shore, wind. The vertex
  shader sums the Gerstner waves of `Ocean`, and the pixel shader takes their slopes. To save time the pixels skip waves
  that hardly tilt the water. A wave smaller than a pixel
  gives its slope to the roughness instead, so the glitter widens with distance.
- **Ripples:** what `Ocean` does not have, from 3 cm to tens of metres, comes from three spectra (211, 29 and
  3.7 m tiles) transformed on worker threads each frame and read twice at different angles. They are only
  shading: they do not move the surface. A fourth tile (530 m) replaces the two dozen wind waves of `Ocean`
  from about 45 to 220 m away, because so few waves look like woven cloth from the air.
- **Foam:** two windows that follow the camera (0.5 m cells over 512 m, 4 m cells over 4 km). Each keeps fresh
  and old foam: crests that bend too much and the swell against the rock add it, and it dissolves in seconds.
  The windows take turns, one per
  frame. Beyond them the average cover of the weather is used.
- **Shore:** the swell of `Ocean` goes through the shore field and `shore.hlsl`: [shore.md](shore.md).
- **Spray:** up to 600 puffs thrown where a crest strikes the rocks of the field, within 700 m of the camera.

## The bird on the water

`AArelaBird::LeaveTrails` tells the sea in every frame where the bird is drawn (`AArelaSea::Follow`). Nothing here is seen from
more than 10 m over the water, but for the reflection. `flights/skim.txt` flies through all of it.

- **Wake:** `arela/wake.h` keeps up to 96 points for 4 s, at the places where the water rests, so the waves carry them. They go
  in rows 7 to 9 of the data texture. The pixels inside its circles ruffle the water (from 17 m/s and under 3.4 m) in a streak
  that opens backwards like an arrow, from 1.6 m ahead of the bird (`Wake::drawn`), with crests along both edges. Drawn by the
  distance to the trail alone, its round end looked like the rings of a stone. Behind each wing tip closer to the water than
  45 cm they draw a thin line of foam, always in shreds and at most 0.4 as white as a breaker, for 2 to 3 s. The drops are those
  of `AArelaSplash`.
- **Reflection:** the pixels send their reflected ray against the bird, told as up to eight rods in proportion to its arm (rows
  10 to 12), so it follows pose and wings of any species. The waves break it, and rough water blurs it away. It is stronger than
  real, 0.42 of the light in calm and 0.13 on a rough sea where water mirrors some 0.04, and darkens the water under it.
- **Its place** (`arela/mirror.h`): in David's flight of 28 December the true reflection was below the picture 96 % of the time from
  2 m up, because the camera flies just over the bird. While it fits it is the true one. Higher up it stays under the bird, 6 degrees over the edge,
  at the distance of the true one, and fades: 0.95 at 2 m, 0.76 at 5 m, 0.26 at 15 m, nothing from 28 m.
- **The slopes bend it only a third as much** as they should, and a blur does the rest: with all of them it broke into loose specks, even in
  calm. How soft and dim it is follows the waves of that place, so it is clear in a ria and faint on the open sea. A bird that flies gets it little by little, from 0.1 to 0.6 m over the water, and in no
  less than half a second after it has been under.
- **Why not the reflections of Unreal:** `r.Water.SingleLayer.Reflection 3` means screen space only. It does not know the
  thickness of the bird: rays that pass behind the head hit it, and a dark block with straight edges hung from the bill. While he
  floats, the water around him mirrors only the sky and the rods. The glitter of the sun is lost in that circle.
- **Screen reflections only near land** (`AArelaSea::MirrorLand`): they know the sky up to the edge of the picture; beyond it the
  water mirrors the capture of the sky light. With no land within 1 km it mirrors the capture alone; from 500 m the screen again.
- **Brown patches at dusk** are clouds: the water mirrors, at some 8 %, the sunlit side of a cloud that is out of the picture. They
  keep their direction in the world, so they go with the bird. Over the open sea the roughness is 0.22 or more to blur their edge.
- **In the air:** a short wisp behind the wing tips (`M_Thread`), 6 m long, only in the hardest pulls (over 4.2 g for Nor), and stronger in
  damp weather (`arela::vapour`). `airTrails 0` in `Tuning.txt` turns them off.

## Weather

`SetWeather(weather, seconds)` turns one sea into another. Both sets of waves stay with their own phases and only
their amplitudes change, so the bird and the picture stay together and nothing jumps. If another change is
asked for meanwhile, the last one waits. `-ArelaWeather=calm|nordes|clearing|storm|fog` sets the first one.

Ask for heights with `GetSurface()`. It always answers for the frame that is drawn.

## Checks

`-ArelaSeaCheck` reads the heights back from the GPU, logs the worst difference with `Ocean::height`, and profiles
the GPU every 80 frames. In `ProfileGPU` the sea is `SingleLayerWaterDepthPrepass`, `SingleLayerWater` and
`DrawMaterialToRenderTarget`.

Measured on 26 December 2026, RX 6800 XT, output of 2560x1440 (the engine renders 1552x873 and upscales), 60 fps cap:

| | Result | Target |
|---|---|---|
| GPU against `Ocean::height`, worst point in calm, clearing and storm | 7.2 mm | 50 mm |
| Cost at the cliff foot | 2.1 to 2.4 ms | 2.5 ms |
| Cost over open sea, near the water and at 30 m | 2.3 to 3.2 ms | 2.5 ms |
| Cost from 500 m | 2.8 to 3.2 ms | 2.5 ms |

These costs are of before the shore; the new ones are in `docs/shore.md`.

**The cost misses its target in most views.** The card ran at about 1.5 GHz, because the load does not ask for more;
at its full clock it would take less, but that was not measured. Compare runs by the time of a foam
step, which is always the same work. More than half of the pixel cost was the sum of up to 48 waves. The next savings are
there: fewer waves (32 broke the drift check of `ocean_test`) or the swell's slopes from a texture.

The first capture after the materials change can come out without water, probably while shaders compile. Repeat it.
The first picture of every run is burnt, before the exposure settles: `start` in `Shots/sea.txt` is there for that.

## What still looks fake

- No wind rows in a storm: three attempts looked like scratches, gravel or stripes, so they were removed.
- **Whitecaps are alike all over the open sea for one wind** (`FOAM`). Only the 0.4 % highest waves break in a wind of 8 m/s, so any slow
  noise in the threshold is multiplied: the broad gusts made bands with 23 times the foam of the next ones. Their share is now
  0.2, groups of some 50 m have 1.6, and the swell counts a fifth, because it set them in rows. Simulated: 4 times between squares of 256 m.
  From 700 m to 2 km away they melt into their mean.
- **Smooth patches in calm** (`gust` in `SURFACE`): the wind leaves slicks, and one mirrors the pale sky of the horizon. With the slopes at
  0.41 to 1.48 of their mean they were a flat pale band with an edge, 140 m away. In the open and from afar they are now 0.8 to 1.4, and 1.0 to 1.25 from 300 m on.
- **Foam under a closed sky:** water gets the sun without the shade of the clouds (`r.Water.SingleLayerWater.SupportCloudShadow` is 0), so foam
  shone in the storm. `White` takes that sun away as the sky closes (cloud 0.55 to 0.95), and nothing with less cloud.
- Whitecaps are patches of lace. They have no steep breaking edge, and from afar they look like round spots.
- Waves do not plunge: against the rock they are a white belt and puffs of spray, with no water running down.
- The sun's path is still burnt white in its middle.
- Below 3 m the ripples look a little soft.
- The wet band on the rock is the one of `M_Terrain`; it does not follow the waves.
