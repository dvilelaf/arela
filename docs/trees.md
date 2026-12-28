# Woods that move (card L4)

`tools/trees/run` makes the models and says which tree stands where, from the measured height of the plants and the photograph.
`tools/trees/run preview sheet | levels | hill <scene.npz> | breeze` looks at them in Blender
(`~/.cache/arela/shots/arboles`); `plant.py scene <name> <eye> <east north up azimuth elevation>` cuts out the place.
`tools/trees/run plant` only plants again, when the ground of the tiles has changed; `ARELA_DERIVED` says of which folder.
The game plants these woods; `-ArelaTrees=old` brings back those of `town.py`.

## Why today's trees are black

| Cause | Where | Weight |
|---|---|---|
| The normal of half the leaves points into the crown. The code multiplies it by `TwoSidedSign` to undo a flip that the engine only does with tangent-space normals (`MaterialTemplate.ush`, `#if MATERIAL_TANGENTSPACENORMAL`); this material has world-space ones | `Scripts/coast.py`, `TREE` | Large, one line |
| No light goes through the leaves: default lit. Against the sun, as in both pictures, a crown shows only its shaded side | `Scripts/coast.py`, `material` | Large |
| The leaves are three times too dark: albedo 0.03-0.07 (green). A lit crown in the PNOA is 0.10-0.17 already with its own shadows in it | `town.py`, `green` | Large |
| Crowns of 3,000-4,000 opaque blades in closed balls: no gaps, so no light inside and no sky behind | `town.py`, `tree` | Middle; also the broccoli |
| One model of each kind, 5 in all, and round clumps | `town.py` | The repetition |

These come from reading the code of the game and of the engine; they were not tested one by one.

## Kinds

| Kind | Height as modelled | What makes it that tree |
|---|---|---|
| `gum`, Eucalyptus globulus | 22 m | Bare pale pole, high open crown in uneven storeys, sickles that hang, blue-grey green |
| `pine`, Pinus pinaster | 16 m | Dark grey-brown trunk, a closed roof of rounded clumps, dark olive; forms 0 and 1, up to 10.5 m, are cones full to the ground |
| `oak`, Quercus robur or chestnut | 12 m | Forks low into heavy limbs, wide uneven crown |
| `scrub`, willow, laurel, tall gorse | 3.6 m | Many stems from the ground |

Six forms each. Forms 4 and 5 are bent by the wind towards the local east of the model, burnt on the side of the sea and
drawn out on the other; `plant.py` turns them away from the sea.

**Colour.** Hue of the lit crowns in open photographs (red and blue over green, linear): eucalyptus of Carreço 0.96 and
0.48-0.63, in a low sun; of Gippsland 0.78-0.95 and 0.59-0.79, in shade; maritime pine 0.74-0.80 and 0.45-0.63 in one, 1.0
and 0.2-0.4 in another in a low sun. How light they are comes from the PNOA, whose blue is not used as such: it has the haze
of the air in it. Its differences from place to place do say where the eucalyptus is.

## Where they stand

On 27 December 2026 there were still too few. Crowns over the ground of the strip, in %, real against drawn:

| Metres from the sea | Real | Drawn before | Drawn now |
|---|---|---|---|
| 0-150 | 23 | 11 | 17 |
| 150-300 | 32 | 15 | 27 |
| 300-600 | 39 | 19 | 31 |
| 600-1,000 | 47 | 20 | 35 |
| 1,000-1,300 | 55 | 15 | 42 |
| 1,300-1,800 | 61 | 13 | 45 |
| 1,800-2,300 | 60 | 13 | 45 |
| 2,300-2,700 | 64 | 7 | 48 |
| over 2,700 (80 km²) | 65 | **0** | 47 |
| **All, 228 km²** | **54** | **9** | **40** |
| Within 1.5 km of the flight of David | 32 | 13 | 26 |

What is drawn stays under the real one: crowns overlap by chance, and their discs leave out the gaps among the leaves.

Real: plants over 3 m in the MDSn, or a young wood in the photograph. Drawn: the crowns of `forest.f32` seen from above.

What was wrong, by weight:

1. **No tree at all from 2.7 km inland**, and from 600 m on only a third of them (`dense` in `town.py`). Half of the land.
2. **Plantations younger than the MDSn**: a fifth of the land. Now `canopy` takes as wood what is as dark as one in the
   photograph (96 % of the measured woods are; 5 % of the open ground) and has trees in ESA WorldCover. Neither is enough
   alone: WorldCover takes gorse for trees, and cliffs in shade are dark. Their height (5 to 15 m) is invented.
3. **Single pines on the heath**: `lone_pines`, dark dots of the photograph where the MDSn has something.
4. **Gorse and willow of 1 to 3 m**, which were left out: bushes, thinner inland.
5. Trees stood in the place of the wind turbines of A Capelada: `mills` takes them out. The bare heath stays bare.

The heart of the woods is made of **groves**, four trees in one model (`gums_`, `pines_`, `oaks_`, four forms each): four times
the trees for the same instances. Not within 250 m of the sea, 320 m of the light of Robaleira nor on slopes over 25 degrees.
Their trunks go 2 m into the ground, for the slope.

### Three plantings

Each is a folder of derived data; the models are the same. `~/.cache/arela/shots/arboles/r4/variants_top.png` shows them from above.
In picture: instances ahead of the bird on two minutes of David's flight, Candieira and Herbeira, by a simple count without
what the hills hide.

| | `plant.py` | Instances | Drawn, % of the ground | In picture | with `-ArelaTreesFar=4000` |
|---|---|---|---|---|---|
| Before 27 December | | 0.94 M | 9 | 45, 119 k | |
| `arboles_r1` | rows like bricks | 2.39 M | 40 | 97, 258 k | 57, 144 k |
| `arboles_loose/ready` | `loose` | 2.26 M | 40 | 86, 231 k | 52, 132 k |
| `arboles_thin/ready` | `thin` of the loose one | 1.62 M | 35 | 86, 209 k | 51, 116 k |

- Loose: groves at random, never nearer than 8.7 m. No rows, the same cover, fewer instances.
- Thin: fewer and larger trees in closed woods from 1.2 km of the shore and of David's route on, all of it at 2.6 km. Borders,
  hedges and lone trees stay. Of the shores over 4.5 km from the route only some 300 m stay as they were.
- `-ArelaTreesFar=` (m): beyond, every second single tree goes; from half of it on, the bushes, which are 2 pixels tall there.

- `-ArelaTreeShadowFar=` (m): groups (squares of 2 km) farther than this cast no shadow; negative, no tree casts any; 0, the default
  (`kShadowFar`), all do. `-ArelaShadowRefresh=` (768): pages of shadow drawn again in a frame because Nanite had not
  streamed in their finest shape yet; 0, never. Both are there to look for time; neither has been measured.

No trunk stands on a road or a track, nor within 2 m of its edge (`plant.cleared`). The roads are those of `ways.png`, as they are
drawn. A grove that touches one goes, and those of its four trees that do not touch it stay as single trees. In B, of 4.55 M
trunks, 20 900 stood on a road and 36 800 more within 2 m. `~/.cache/arela/derived/arboles_b3/ready` is B without them, and its ground.

Nor does anything stand in water (ground under 1 m over the sea, or a river that is drawn) or on what is built: everything in
`things/houses_*.glb` and `things/solids.bin` as seen from above, with 0.75 m round it for trees and 1.5 m for bushes. So a new
village or new roads need `ARELA_DERIVED=<folder> plant.py clear <forest.f32>` and then `floor.py` again.
`~/.cache/arela/derived/arboles_b5/ready` has it, on the houses of `pueblo_r3`; `shots/arboles/r5/cedeira_plan.png` shows what went.

### The ground under them

The shade and litter under the trees is not in the tiles of the ground but in two textures, `cover.png` (B) and `colour.png`,
which `strip.py` made from the model of heights: it left round dark spots on the heath of Herbeira, under turbines taken for trees.
`tools/trees/floor.py <folder>/strip` makes both again from the `forest.f32` there: litter under every tree, a ragged half
patch under a lone one, nothing elsewhere. After every planting, run it; only those two textures are imported again.
`~/.cache/arela/derived/arboles_b2/ready` is the loose planting with this ground and the colours below.

### Colours seen in the game

Closed woods were nearly black and the oaks a green blot among them: at `near_top`, crowns of pines gave 0.4 of the light of
those of oaks. Pines have 1.4 times the albedo now, oaks 0.8 and less saturated; `tree.hlsl` spreads the light from tree to
tree over 0.72-1.32 (it was 0.80-1.22), and the litter in `ground.hlsl` is 1.5 times lighter.

Needles: from 20 m the tufts of the pines looked like palm leaves, 28 needles of 50 x 6 cm from one point. They are 84 of 30 x 3.4 cm
now, like a brush along the end of the twig, as in photographs of maritime pines (iNaturalist, only looked at): a pine has 33 000
to 40 000 triangles (it had 14 000) and a grove 143 000 to 155 000 (52 000 to 57 000). Only the model near; Nanite makes the far
ones of it. Pictures: `shots/arboles/r5/needles.jpg`, before on the left.

## Levels

| | Triangles | From |
|---|---|---|
| 0 | 5,900-18,200 | 0 m |
| 1 | 1,280 | 260 m |
| 2 | 128, one cluster of Nanite | 1,000 m |

All three have the same skeleton and the same sprays. The leaves of 1 and 2 are fewer and are made as large as it takes to
cover the same area from four sides and from above (within 3 %, tested); their mean colour is the same within 6 %.
Every tree changes at its own distance (12 % either way), so no line crosses the wood.

## Wind

`unreal/Arela/Scripts/tree.hlsl`; `tools/trees/wind.py` is its copy in Python. Vertices carry phase and give of the limb
(UV0), flutter of the leaf and height share (UV1), and leaf or bark (alpha). Four movements: the trunk bends and swings
in its own time (0.45 Hz at 22 m, 1.1 Hz at 3.6 m), the limbs lag and nod, the leaves tremble, and the pale side of the leaves
shows in the gust. Gusts of 70 and 25 m cross the wood with the air.

- The game must add up `Travel += Wind * dt` and put it in `MPC_Wind`: with `Wind * Time` everything jumps when the
  weather changes.
- Offsets fade to nothing at 100 m (`-ArelaTreeWind=`), and beyond Nanite draws them with its plain raster. The light of the
  gust goes on beyond, in the pixel shader, so far woods still live.

## By the sea

No tree nor tall scrub grows on islets under 4 ha, nor with its foot under 4 m where the swell within 40 m is over half of
that of the open sea (`high` of `derived/shore`, docs/shore.md). Those by calm water and in the river meadows stay.

## Robaleira

Within 60 m of the light, where the game begins, `heath.py` adds gorse and heather (three forms each) and bracken (two),
spine by spine and bell by bell, on the turf of the tiles. No tree stands within 60 m of the lamp: they hid the view from
the perch, and even to the south the ground rises over the gallery. Up to 150 m the young pines, whose brushes look like
stars from close, are grown ones, and there are at most 250 trees per hectare. The pines with needles one by one
(`pine_*_fine`, 128,000-154,000 triangles) are made but not planted: they cost 17 ms at the worst.

## Cost

GPU ms, median / p99, at 4K and 50 %, one flight of 17 s over each place (27 December). The first table adds one saving
after the other to the first woods; the second is with the woods and the sky of that night.

| | Rim | Robaleira |
|---|---|---|
| Woods of `town.py` | 19.6 / 21.8 | 14.4 / 16.8 |
| New, nothing saved | 22.1 / 24.2 | 21.3 / 41.8 |
| Wind only to 100 m | 19.5 / 21.3 | 21.1 / 41.9 |
| No light through the leaves beyond 150 m | 19.2 / 21.3 | 21.2 / 41.4 |
| Needles only within 30 m of the light | 19.2 / 21.2 | 18.5 / 24.2 |
| 250 trees per hectare | 18.5 / 20.3 | 15.9 / 17.0 |
| Shadows of the sun at a lower resolution | 16.1 / 18.1 | 14.1 / 15.1 |

| | Rim | Robaleira |
|---|---|---|
| Old, full shadows | 13.1 / 18.1 | 12.4 / 15.0 |
| New, full shadows (two flights) | 14.0 / 18.4-18.5 | 13.4 / 14.1-14.2 |
| Old, cheap shadows | 12.6 / 14.1 | 12.9 / 13.8 |
| **New, cheap shadows: the game** | 13.2 / 15.4 | 12.8 / 13.5 |

- The light through the leaves stays at every distance (`-ArelaTreeLight=`): without it a line shows, green before and
  black beyond, and it saves nothing at the rim.
- `-ArelaTreesPerHa=250` for the whole coast saves 1 ms at the rim, but opens bald places in the eucalyptus.
- `r.Shadow.Virtual.ResolutionLodBiasDirectional=0`, in `DefaultEngine.ini`, is for everything that casts a shadow. In six
  pairs of pictures at 4K (cliffs, light, woods) no difference was seen, not even in the places that differed most.
- `-ArelaTreeShadows` lets the shadows move with the wind, for about 1 ms at the rim and 1.5 over the ria.

## In Unreal

`Scripts/trees.py` makes `MPC_Wind`, `M_Woods` (two-sided foliage, the normal of the vertex as it comes, light through the
leaves) and one Nanite mesh for each line of `forest/models.txt`: level 0 with `PRESERVE_AREA`, which needs no change of
level at all. Levels 1 and 2 are not used. `M_Woods` makes the leaves lighter than the models have them, because the shade
painted in them is added to that of the engine; eucalyptus is lighter and bluer. `ArelaCliff.cpp` plants `forest.f32` and
gives every tree its height; `ArelaWorld::MoveTrees` moves the air. The floor of the wood is of `ground.hlsl` (`cover.b`).

Still to better: from the air eucalyptus and pine are not told apart at a glance.
