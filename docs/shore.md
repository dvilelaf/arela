# The shore

How the swell reaches land: a field baked once from the terrain, and a wave model that reads it. Card L6.
**State: in the game, seen in pictures and measured; not yet seen moving in Unreal.**

| Piece | File |
|---|---|
| Field | `tools/geo/shore.py`, run with `tools/geo/run-shore`, writes `~/.cache/arela/derived/shore/` (2.5 minutes, 8 GiB) |
| Wave model, one text for the shader and for C++ | `unreal/Arela/Scripts/shore.hlsl`, `ArelaCore` `arela/hlsl.h` |
| Reading the field in C++ and in the shader | `arela/shore.h`, `unreal/Arela/Scripts/shore_read.hlsl` |
| Preview without Unreal | `core/tools/shore_preview.cpp`, videos in `~/.cache/arela/shots/olas` |
| Tests | `core/tests/shore_test.cpp`, `tools/geo/test_shore.py` |

## The field

Eight channels, each a 16-bit fraction (0 to 65535) of its range, together per texel, little-endian:

| Channel | From, to | What it is |
|---|---|---|
| distance | -120, 120 m | to the shoreline, positive at sea; smooth: a curve drawn through the pixels of 4 m |
| ground | -64, 16 m | height of the ground or of the sea floor |
| extra | per tile | metres of deep water that the swell has lost on its way here (see below) |
| high | 0, 4 | height of the swell, before breaking, against that of the open sea |
| turn east, turn north | -8, 8 | gradient of the path: where the crests go, and how much shorter the wave has become |
| sand | 0, 1 | beach or rock |
| open | 0, 1 | share of the horizon that is sea for 3 km: shelter from the wind |

- **`near.u16`**: tiles of 512 m, 130 x 130 texels of 4 m: 128 and one of each neighbour around, so bilinear
  reading has no seam. Only where there is a shore or less than 14 m of water, and the tiles around those.
  Texel (1, 1) has its centre 2 m from the north-west corner. Rows go south.
- **`tiles.f32`**: column, row, lowest extra and range of extra of each tile. Column 0, row 0 has its north-west
  corner at (-14848, 5120).
- **`far.u16`**: the whole coast on 32 m, 875 x 812. Tiles beside a missing one turn into it over 400 m, and it
  turns into plain open sea over its last 1500 m. So no reader has to blend levels.
- **`head.f32`**: the numbers of `shore.json`, in its order.

**Path of the swell.** `path = extra + position . ahead` is the length of deep water that the swell would cross in
the time it needs to get here. It solves the eikonal equation with the speed of a 12 s wave from 315 degrees over the
real depths. Put in the place of `position . ahead` in the phase of any wave of the `Ocean`, that wave slows down,
shortens, bends round the capes and reaches the beaches square on. In deep water extra is constant or nearly so: the
swell of the open sea and that of the shore are the same waves, with no cross-fade.

**Height.** The energy of seven directions (315 +-36 degrees) flows down their paths on cells of 64 m: it gathers on
capes, spreads in coves, fades behind land. Then it grows with the shallows (shoaling).
The bays get more than their real share (`LIFT`: 0.3 of the open sea becomes 0.5), because David wants waves there.

**Ground.** The one the game draws: the strip with the rivers, quays and beaches that `tools/rock/works.py` puts in it
(through `coast.Fields`), and `limo_1m` inside O Limo. **Bake it again after every change of those**, or foam and shore part
ways as they did at Vilarrube. Off beaches the waves feel Dean's profile, `0.08 d^(2/3)`, where the drawn floor is
deeper: that gives a surf zone of 50 to 150 m. From 150 to 400 m out it turns into the drawn floor: without that limit every
cove had a shoal of 4 to 8 m in the open sea, full of breakers, that ended in a straight line.

## The wave model

`swell()` sums the swell of the `Ocean` with the path in the phases, and keeps it as one turning arrow: its length is the
size of the waves now, which grows and shrinks in sets, and its angle says how far the crest is. `surf()` turns that
into water:

1. **Steepens:** the sine turns into a sharp crest with a short front and a long back as height nears depth.
2. **Breaks** when the height passes 0.85 of the depth. Each wave has its own luck along its crest, which travels with it.
   So one part breaks before another, and a small wave may reach the shore whole.
3. **Foam:** a white roller on the front, and behind it lace that dies in some 6 s.
4. **Beach:** each crest throws a sheet of water up the sand. It slows, stops, leaves its line of foam and drains back.
   The sheet lies on the ground of the field and never climbs more than the wave gives.
5. **Rock:** the water bursts, a white belt opens and thins to lace, and `Hit` says with how much height to throw spray.
6. **Ria:** the same rules with the small waves that get in.

It remembers nothing: all is a function of place and time. So it costs the same at any distance, needs no simulation
window, and the bird can ask for it.

## In the game (phase 2)

- **One sea.** `arela::Ocean` takes a `ShoreField`. Its swell goes through `shore.hlsl` everywhere, in the open sea
  too, for the shader and for the bird: there is no edge between two models, so no ring. The waves of the wind stay Gerstner
  waves and shrink with `wind()`. Without a field `Ocean` is the plain sum.
- **The swell has long crests:** a narrower band of periods (0.7 to 1.7 of the main frequency) and of directions (+-12 degrees).
  Its crests are a little sharper than its troughs even in deep water.
- **Texture.** `ShoreField::atlas()` puts near and far levels in one picture, 2080 texels wide, 160 MB, so the material
  uses one sampler more and two less than before. `ShoreTiles` says where each tile is. `shore_read.hlsl` has the sizes written
  in it: change them if `shore.py` changes its areas.
- **Numbers of the frame:** `Ocean::frame()`. The luck of the waves travels as a 12 s swell whatever the weather, so it
  needs no memory. `Grain` keeps the pattern of the floor still when the anchor moves.
- **Lines from the air:** beyond 40 to 140 m the pixels draw the slopes of the swell up to twice as steep, with rougher fronts
  and lighter crests. Only the picture changes: the bird touches the real heights.
- **Wet sand:** the third channel of the foam windows remembers where the water has been and dries in 70 s. A film
  over the sand, as high as waves can reach, darkens what is under it by a quarter. So `M_Terrain` is not touched.
- **Spray:** `ShoreField::rocks()` gives the points of all the coast, O Limo and Ortegal too. 150 per frame, within 700 m, ask
  `Ocean::strike()`.

- **Cost of the pixels:** the vertices sum the swell and hand it over without the phase of its main wave. The rest changes
  over hundreds of metres, so it can be interpolated. The pattern of the foam is read only where there is foam.
- **No V of foam:** the path keeps only the first front that arrives, so where two meet behind a shoal the crests bent in
  a sharp angle. `crossed()` in `shore.py` finds those lines and takes away up to 90 % of the height of the swell there.
- **Breakers in stretches:** from 70 to 120 m off the shore, waves stop breaking all along and break in parts of their crest.
- **Over sand the shallows are murkier,** to hide the edges painted on the sea floor.

**Measured** on 26 and 27 December 2026 (RX 6800 XT, `Shots/sea.txt`, `-ArelaSeaCheck`), sum of the three passes of the sea:

| | Median | Highest |
|---|---|---|
| Before, `docs/sea.md` | | 3.2 ms |
| First version | 3.0 ms | 5.1 ms |
| Now | 2.7 ms | 3.6 ms |

GPU against `Ocean::height`: 5.1 mm at worst, limit 50 mm. The cost of the processor has not been measured.

## What still looks wrong

In the game:

- **Dark stones on the beaches** are drawn by `M_Terrain`, not by the sea: they fill the same pixels whatever the sea does. At
  Cedeira the strip around (-10677, -10830) is not sand in `cover.png`, so it is painted as rock with weed. At Vilarrube,
  around (-12273, -12216), it is sand there and the reason is not known.
- **A straight edge under the water of Cedeira**, around (-10870, -10742), and others at Vilarrube, around (-12435, -11910):
  the sand of `cover.png` ends there at once. The murkier water leaves it faint. The cure is a soft edge in `strip.py`.
- **A thin straight line of water across the beach of Cedeira** at east -10752, in one capture of three. It is the seam of two
  tiles of the coast, and the houses had no windows yet: probably a gap while the tiles load.
- **Parallel flat bands of foam** by the islet of (-4560, -3700): the stretches hardly change them in the one picture taken.
- In shelter the ripples are still a little even beyond 90 m.

In the preview, not checked in the game:

- The wet sand of a narrow bank ends in a hard line along its middle, where the nearest shoreline changes side.
- From above at 30 m the lace that drains back is drawn out in thin streaks.
- Where two trains of waves meet the swell fades; there is no crossed sea.
- The breaking crest has a steep front, but no lip: there are no tubes.

## What was wrong before

- **The straight cuts between blues off Cedeira** were the sea floor: `strip.py` pulled to -1.3 m all the water that the
  orthophoto showed, in square steps where the photograph ended. Corrected.
- **The straight line across the bay of Cedeira** at north -11264, seen by David on 28 December: out in the bay there are no
  tiles, and the relief drawn there had the floor of before `works.py`, 1.8 m higher than that of the tile beside it. `tools/rock/bed.py`
  gives it the same floor, and bends it to the reefs that the tiles invent: 13 more short steps of up to 1.7 m along the coast
  were theirs. The dark blots on one side were the mask of the hollows, which only tiles have:
  `ground.hlsl` leaves it out under the sea. Not seen in the game yet.
- **Bright green patches at the reef of Media Mar:** its flat ledges under the water were painted as pale sand. Rock is now dark with
  weeds at any depth and slope (`ground.hlsl`). Not seen in the game yet.
- **Surf on the banks of the rivers:** the line of foam against rock did not ask whether any swell comes. Now it does.
- **Two waters in the river of O Puntal:** the ribbon of `streets.py` is narrower than the bed there, and the sea filled the rest with waves and
  turquoise. Where no swell comes and no horizon is seen (`salt` in `sea.py`) the sea is now still, dark and without foam, and turns
  into sea little by little at the mouth. The ribbon should still reach the banks: its edge stands higher than the sea.
- **A turquoise halo with a cut edge round the islets of Ortegal:** the tiles have a flat floor at 4 m round their reefs, that ends 30 m
  from the shore in a cliff of up to 6 m. `M_Sea` takes the depth of the field there; the true cure is in `coast.py` and needs its tiles again.
- **The foam across the sand of Vilarrube** comes from the sea reading `coast_16m` and `core_4m`, older than the strip
  and with another shoreline. The game no longer reads them.
