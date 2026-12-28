# Detailed rock of O Limo

`tools/rock/run` rebuilds everything from `limo_1m` and the LiDAR points (`tools/geo/run`, `docs/data.md`),
one tile at a time. `tools/rock/run preview [view ...]` renders it with Blender into
`~/.cache/arela/shots/rock`.

## What is real and what is invented

| | Real, from the LiDAR | Invented |
|---|---|---|
| Shape | Buttresses, gullies, ribs, ledges, islets and large boulders, down to about 1 m; on the steepest walls, 1.5-2 m from top to bottom | Blocks and joints of 1-4 m on rock; on walls over some 55 degrees, where the points are sparse, also buttresses, shelves and joints of 3-8 m; stones of 1-2 m on scree and shore; tussocks. Never more than 2.5 m from the measured surface |
| Rock or scrub | The infrared of the points, helped by the slope | Turf on small ledges, and the ragged line where rock and turf meet, with its small outcrops; everything in the 44 m next to the edge of the raster comes from the slope alone |
| Direction of the layers | Strike: the ribs run almost north to south, straight over 400 m of relief, so they are steep | The exact dip, 75 degrees towards azimuth 95, and the joints |
| Overhangs | Hints only: the plane sees a wall from above, at 22 degrees at most | Undersides of blocks |

- Points hidden from the plane leave gaps on 16 % of the ground steeper than 70 degrees. They are filled
  smoothly, with invented blocks on top.
- On those walls the points are also averaged some 3 m along the level: single returns left vertical grooves.
- The infrared says little in deep shade. There the slope decides, so some shaded turf may count as rock.

## `limo_mesh/`

Tiles of 250 m, `limo_<column>_<row>.glb`, counted east and north from the south-west corner of the raster
(local -448, -1000). Tiles with neither land nor water within 40 m of it do not exist. `tiles.json` has the
origin, the triangle count, the faults found (always 0) and a fingerprint of each border.

- **Why glTF binary:** Unreal imports it through Interchange from Python, it carries 16-bit vertex colours,
  its axes have one meaning, and plain Python writes it. FBX needs Blender or its closed library.
- **Placing:** the vertices are relative to the tile. Put the actor at `origin_unreal_cm`, with no rotation
  and scale 1. In the file x = north, y = up, z = east, in metres; Unreal turns that into X = north,
  Y = east, Z = up in centimetres. Checked in the editor against `limo_1m_detail` ("In Unreal", below).
- **Turn on Nanite** and turn off generated lightmap UVs. Keep "recompute normals" off: the normals of the
  shared borders are equal only as they come.
- **There are no UVs: use triplanar (world-aligned) materials.** No single projection suits walls, ledges
  and overhangs at once.
- **Collision:** `limo_1m_detail` for the flight; the meshes need none.
- At the edge of the raster the mesh is exactly `limo_1m`, and it departs from it over 24 m.

| Vertex colour | 0 | 1 |
|---|---|---|
| R rock | none | bare rock |
| G scrub | none | heath, grass, gorse; also on ledges |
| B wetness | dry, above some 11 m | always wet, under 1.5 m |
| A cavity | deep in a crack or between stones | exposed |

- R and G both low: loose stones, scree or the boulders of the shore.
- The material's Vertex Color node gives the values of the table. In the file, R, G and B are stored through
  the sRGB curve, because Unreal applies the opposite one when it builds the mesh.

### How it is made

- `limo_1m`, smoothed over 3 m, is a base. Every point of the LiDAR is carried to it along a slowly changing
  normal, and its distance is kept in a raster of 0.5 m. So a wall keeps the points it has at several heights
  over the same place, which a raster of heights cannot.
- Every vertex is that measured position plus the invented relief, along the same normal.
- An edge is cut while it is longer, on the measured surface, than a limit that depends only on its place:
  0.95 m on walls, 1.7 m on other rock, 5 m on the plateau, 8 m under the sea. Neighbours always decide the
  same, so there are no cracks. A step across the rock is one
  triangle wide, and stays sharp; steps along the level are rounded over 1-2 m, or they would show teeth.
- Where the invented relief would fold a triangle over, its corners go back towards the measured surface.

## `limo_1m_detail`

Highest point of the mesh in every pixel, same grid and format as `limo_1m`; beyond the tiles, `limo_1m`
itself. It is sampled every 0.3 m, so it can be low by that much. Between pixel centres of a wall, a linear
interpolation can pass inside the rock by a metre or so.

## `textures/`

Six sets of 2K from Poly Haven, CC0 (`docs/licenses.md`), 67 MB. Each has `colour`, `normal_dx` (Unreal's
convention), `ao_rough_metal` (packed in R, G, B) and `height`. Only `colour` is sRGB.

| Set | Real size | Use |
|---|---|---|
| `rock_dark` | 2.0 m | Main rock; tint it greenish |
| `rock_ochre` | 2.0 m | Weathered faces, in patches |
| `scree` | 1.8 m | Loose stones |
| `heath` | 2.5 m | Heath and grass |
| `scrub` | 2.0 m | Under the gorse |
| `sand_wet` | 1.9 m | Sea level, between boulders |

## Material recipe

`rock_material` in `tools/rock/preview.py` is the reference: copy it in Unreal. The textures give only light
and dark (brightness divided by its mean) and height; every colour is a constant. Colours are linear.

1. **Triplanar**, weights `|normal|^5`, normalised.
2. **No repetition.** On each plane, cut the ground into Voronoi cells 1.2 times the size of the texture, and in
   each cell turn and shift the texture at random. Turn rock by 26 degrees at most either way, to keep its
   layers; turn the rest freely. Read it a second time with other cells, and show that one only along the
   borders of the first (`smoothstep(0.02, 0.16, distance to the border)`). Hex tiling does the same job.
   Turn the normal map by the opposite angle, or take the normal from the height.
3. **Two sizes**, multiplied: see the table. The small one fades to 1 between 50 and 250 m from the camera; the
   large one fades to 35 % between 300 and 1200 m.
4. **Macro colour of the rock**, by noise: patches of 38 m from the dark to the mid tone; bands along the layers
   (2.6 m thick, some 40 m long) half-way to the pale one; ochre on patches of 17 m broken by 2.3 m, only
   where the noise is over 0.66.
5. **Ragged borders.** For a share `m` (R or G), with `h` the heights of the textures over their mean:
   `push = h_above - h_below + noise(1.3 m) - 0.5 + 0.6 - A`, then
   `smoothstep(0.4, 0.6, m + 4 m (1 - m) * 0.6 * push)`. So grass fills cracks and rock pokes out. First rock
   over loose stones, with `m = R / (1 - G)`; then turf over both, with `m = G`.
6. **Cavity:** multiply the colour by 0.35 (A = 0) to 1 (A = 1). **Wetness:** B darkens to a third and takes
   the roughness from 0.92 to 0.35.

| | Texture | Mean brightness, height | Sizes | Colours |
|---|---|---|---|---|
| Rock | `rock_dark` | 0.0313, 0.60 | 3.1 and 13 m | dark (0.030, 0.037, 0.029), mid (0.064, 0.074, 0.056), pale (0.098, 0.105, 0.080), ochre (0.120, 0.083, 0.044) |
| Loose stones | `scree` | 0.175, 0.40 | 2.3 and 9 m | (0.075, 0.080, 0.068) |
| Turf | `heath` | 0.122, 0.344 | 2.7 and 11 m | (0.052, 0.074, 0.021) to (0.090, 0.098, 0.034); heath and gorse in soft patches of 6 m, up to 60 % (0.024, 0.037, 0.014) |

`rock_ochre`, `scrub` and `sand_wet` are not used by the Blender preview; Unreal uses all six.

## In Unreal

**One command: `scripts/ue-build`**, once `tools/geo/run` and `tools/rock/run` have made the data. It makes
again only what has changed:

1. `tools/rock/finish.py` writes `derived/limo_ready/`, shared by all the worktrees. It pulls back the vertices
   that stood out as rows of teeth, cuts the rock down to edges of 0.75 m, rounds the large flat triangles, adds
   bumps of 1.5-5 m, puts a skirt of 3 m behind every border, packs every texture set in one picture (light,
   height, two slopes of the normal), and says where every tuft of grass goes (`tufts.f32`).
2. `unreal/Arela/Scripts/limo.py` imports textures, photographs and tiles to `/Game/Generated`, with Nanite, and
   makes three materials from `ground.hlsl`: `M_Cliff` (masks from the vertex colours), `M_Terrain` for the rest
   of the relief (masks from the slope, by the rule that the cliff follows on its own border) and `M_Grass`.
   It checks that the box of every tile is where the file says, to 2 cm.

| Point | How it is |
|---|---|
| Border of the square | The runtime relief is cut exactly there (`ArelaCliff::CutOut`), at the heights of the raster; the skirts hide what is left |
| Borders between tiles | Nanite simplifies every tile on its own, and coarsely until it has streamed in: light showed through the cracks. The skirts cover them |
| Shadows | Unreal does not draw them again when finer rock streams in, and they came out as dark blots: `ArelaCliff.cpp` renews them in one frame every 2 s |
| Grass | Tufts on the turf less than 140 m from steep ground, drawn up to 150 m from the camera, without shadows |
| Collision and flight | `<raster>_detail.f32` is used instead of `<raster>.f32` when it exists |
| No repetition | Hex tiling, up to three reads per plane; planes and layers with no weight are not read |
| Colour of the turf | Recipe on slopes; on the flat, the PNOA photograph, except where it is dark, blue or white |
| Light | `AArelaSky`: see `docs/sky.md` |
| Cameras | `unreal/Arela/Shots/cliff.txt`: `scripts/ue-shot /Engine/Maps/Entry unreal/Arela/Shots/cliff.txt <folder>`. With `cliff_path.txt` and `SHOT_ARGS=-ArelaDemo=20`, a flight along the wall with frame times |

Measured on the RX 6800 XT at 2560x1440 along `cliff_path.txt`, with the sea and no frame cap: GPU 9.7 ms median and
10.9 ms p99, frame 10.3 and 13.9 ms, 5.9 GiB of video memory in use on the whole card.

Still looks fake: the shade is too blue; the north wall has a scale-like pattern; the turf blurs from some 200 m on;
grass seen from above is dark specks; for the first 2 s after the start the rock and its shadows are rough.

## How much wood fits (card P5, 26 December)

RX 6800 XT, 4K at 50 %, all the 218 groups of houses, provisional trees, flights of `Shots/coast_woods.txt`
(`-ArelaDemo=64`). Trees per hectare: 90 % point of the 50 m squares with trees near the sea. ms: GPU p99 / frame p99,
without the 0.7 s around each saved picture. Memory: the whole card.

| Trees per ha | In all | Edge | Wall | Ria | GiB |
|---|---|---|---|---|---|
| 0 * | 0 | 16.6 / 19.7 | 19.9 / 28.1 | 18.9 / 24.8 | 6.7 |
| 176 * | 0.47 M | 22.4 / 68 | 15.3 / 16.7 | 16.7 / 16.7 | 6.6 |
| 352 | 0.95 M | 22.1 / 24.1 | 15.8 / 16.7 | 18.8 / 20.4 | 7.0 |
| 704 | 1.89 M | 25.8 / 27.8 | 16.9 / 16.7 | 22.7 / 23.9 | 6.9 |
| 1052 * | 2.84 M | 37.7 / 139 | 21.2 / 42 | 26.6 / 29.0 | 7.3 |
| 1404 | 3.79 M | 33.1 / 35.3 | 18.7 / 19.9 | 30.3 / 32.2 | 7.7 |

\* Other work of the machine disturbed these flights; the fit uses only 352, 704 and 1404.

- The edge, looking inland over the woods, is the worst place: about 18.4 ms + 3.7 ms for every 352 trees per ha.
- **Budget: 350 trees per ha in full woods, 0.95 M in all.** It keeps 40 fps; the frame (24.1 ms) is over the limit
  of 22 ms by 2 ms at the edge, though the card is at it. The woods already look closed; more trees do not show.
- To be inside 22 ms, the trees must cost at the edge some 2 ms less than the provisional ones.
