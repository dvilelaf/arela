# Terrain data

`tools/geo/run` regenerates everything. Downloads are cached in `~/.cache/arela/data/geo` (about 0.8 GB);
rasters go to `~/.cache/arela/derived`, pictures to `~/.cache/arela/shots/geo`. Only the processing step
takes the machine-wide lock.

## Verdict: O Limo, by a small margin over the criterion

| On rasters of 4 m | Criterion | O Limo (LiDAR) | Herbeira (`core_4m`) |
|---|---|---|---|
| Highest ground within 200 m of the sea, best point | 300 m | **313 m** at (522, 310) | 238 m |
| The same, median of the shoreline | | 214 m | 157 m |
| Shoreline with 300 m within 200 m | | 1 % | 0 % |
| Highest ground within 300 m, best point | | 453 m | 324 m |
| Shoreline with 300 m within 300 m | | 54 % | 10 % |
| Continuous slope over 35° facing W to N | 1 km | 2.1 km | 2.6 km |
| Ground over 60° (area in plan) | | 20.9 ha | 2.8 ha |
| Summit | | 555 m | 613 m |

- O Limo passes, but **300 m within 200 m happens at one spot, not along the wall**. The usual wall is
  about 215 m high within 200 m of the sea and 300 m within 300 m. The 320-430 m in 100-240 m of the plan
  are too optimistic: the best line needs about 260 m to reach 423 m.
- The LiDAR confirms what the 5 m models said, that best spot included.
- Herbeira fails the height criterion and is clearly less steep. It is the wide, high slope of the plan.
- Light, room to fly and photographs, the other criteria of the plan, were not checked here.

Heights along the best line, metres from the shoreline : metres above the sea.
- O Limo, from (522, 310): 0:0, 40:85, 80:164, 120:215, 160:229, 200:318, 240:396, 260:423, 320:429, 400:430
- Herbeira, from (-2670, -2818): 0:1, 40:59, 80:113, 120:159, 160:195, 200:239, 240:266, 300:306, 400:372

## Coverage found

- **MDT05** (ground, 5 m) ends in a straight line at northing 4856437 of EPSG:25830, which crosses O Limo
  at local north 275 to 350. North of it the service returns 0. Its TIFF output is rounded to whole
  metres, so the scripts ask for the ASCII format, which keeps the decimals.
- **MDS05** (surface, 5 m) covers everything, Ortegal and Os Aguillóns included. It fills the gap, faded
  over 100 m. On slopes under 30° the vegetation and building heights are taken off; on cliffs it is used
  as it is. South of the line, where both exist, it differs from MDT05 by 0.2 m (median) and 1.0 m (RMS) on
  gentle ground, and by -1.2 m and 2.5 m on slopes over 30°, with no offset in position.
- **LiDAR** (third coverage, 2024, about 5 points per square metre, with colour and near infrared): five
  tiles around O Limo, local E -1000 to 2000, N -1000 to 1000 except the square of sea in the north-west.
  The CNIG download centre asks for a reCAPTCHA, so **a person downloads them by hand**: files
  `PNOA_2024_GAL_<E>-<N>_H29_NPC01.LAZ` into `~/.cache/arela/data/lidar`.

## `limo_1m` from the LiDAR

`tools/geo/lidar.py` draws the solid surface: ground on gentle land, bare rock on the cliffs, no plants.

- The supplier's classes hold on gentle ground. **On the cliffs they call much of the rock vegetation or
  even buildings**, a whole islet included, so there a point also counts when neither it nor its
  surroundings are green in the infrared, or when it lies on the surface of the accepted points.
- Dropped: points classed as noise, water, foam (the tide was at 0.76 m), and trees, which let the ground
  show through where rock does not.
- Every pixel is the mean of its points, each taken along the slope to the centre of the pixel. 1 % of the
  pixels of gentle land have no point, 4-8 % of those from 50 to 70 degrees and 16 % of the steeper ones:
  they are filled from their surroundings.
- Against the older 5 m version (kept as `limo_1m_5mbase`): median difference -0.3 m on land, 90 % of it
  between -5.0 and +1.3 m. The large ones are gullies, ledges and edges that 5 m rounded off.
- A raster cannot hold overhangs. `limo_points/` keeps the points themselves, sorted in blocks of 50 m, with
  `solid.npy` telling which were used.
- `core_4m` and `coast_16m` still come from the 5 m models.

## Rasters

Format and frame: docs/formats.md. Edges in local metres.

| Name | West, south, east, north | Pixels |
|---|---|---|
| `limo_1m`, `limo_1m_5mbase` | -448, -1000, 1552, 1000 | 2000 x 2000 |
| `core_4m` | -4000, -5600, 6000, 4400 | 2500 x 2500 |
| `coast_16m` | -18000, -18000, 10000, 8000 | 1750 x 1625 |

- Each raster fades into the coarser one at its border (40 m and 160 m), so there is no step between them.
- `<name>_coastdist`: metres to the shoreline, **positive over the sea, negative over land**.
- The shoreline is the official one at mean sea level, plus the rocks seen by the elevation models. Tidal
  flats of the rías count as flat land a few centimetres high.
- **The sea floor is an interpretation**: it goes down from the shoreline to the depth of EMODnet over
  some 200 m. EMODnet uses another vertical reference (lowest tide), not corrected.
- In `coast_16m` every pixel is a mean, so pixels on the shoreline may be a few metres high and still count as sea.
- `<name>_ortho.png`: orthophoto, 4096 pixels on the long side. It has the shadows of the day baked in.
- `<name>_class.png`: 0 water, 1 rock, 2 scrub, 3 grass. Rough, from slope and colour: woods count as
  scrub, sand counts as rock or grass, and shaded cliffs often come out as scrub.

## Tiles

`<coverage>/<row>_<column>.npy`, 800 x 800 native pixels each, counted from the north-west corner of the
coverage in EPSG:25830.

- `Elevacion25830_5`: rows 0-7, columns 25-33, 72 tiles
- `mds05`: rows 0-3, columns 273-281, 36 tiles
- `mdsn_v025`, `mdsn_e025`: rows 0-13, columns 544-559

## Out to the horizon, and the ends of the coast

After `tools/geo/run`: `uv run python tools/geo/far.py` (IGN MDT25 and MDT200, about 0.3 GB of downloads;
processing takes seconds under the lock). Pictures: `<name>_hillshade.png` in `~/.cache/arela/shots/geo`.

| Name | West, south, east, north | Pixels | Source outside the finer raster |
|---|---|---|---|
| `mid_60m` | -34080, -34080, 25920, 25920 | 1000 x 1000 | MDT25 |
| `far_240m` | -126720, -126720, 119040, 119040 | 1024 x 1024 | MDT200 |

- Each has `_coastdist` and `_ortho.png` (2048 pixels, Sentinel-2 mosaic, one water colour).
- **Nesting:** `far_240m` contains `mid_60m`, which contains `coast_16m`. Draw each with a hole where the
  finer one is. Inside, a coarse raster holds the finer one resampled; `coast_16m` is not touched.
- **Borders:** `mid_60m` against `far_240m` is exact. `coast_16m` against `mid_60m` differs by 1.7 m RMS
  in height, 26 m at worst (one cliff), so the drawn edge may need a short skirt. Distances to the shore
  differ by 5.4 m RMS there.
- **Earth curvature is not in the data.** The renderer lowers each point by `d*d * (1 - 0.13) / (2 * 6371000)`,
  d = metres from the eye (`far.CURVATURE`, 6.83e-8 per m): 68 m at 31.6 km, 553 m at 90 km.
- Sea is where the ground model has 0.5 m or less, so lakes at sea level and tidal flats count as sea.
  Heights are means over the cell: summits lose some metres (O Xistral 997 m in `far_240m`, 1032 m real).
- Clouds of the mosaic over Asturias are filled with the colour around them: blurred there.

**Ends of the coast** (`arela/boundary.h`): `BoundaryWind` wraps the weather. Within 5 km of the shoreline
from Vilarrube to Ortegal nothing changes; over the next 1.5 km a wind towards home grows to 24 m/s.
**The wind alone cannot turn the bird**: with the stick still it ends up hovering against it, just outside.
The game must pass its input through `turnBack`, which leans the roll towards `inward()`.

## The strip from Vilarrube to Ortegal

`tools/geo/strip.py download | cover` (part of `tools/geo/run`) writes `derived/strip/`, over the square of 20480 m
with its south-west corner at local (-14848, -15360): whole tiles of 512 m.

| File | Pixels | What it is |
|---|---|---|
| `height`, `shore` (`.f32`) | 4 m | Height and distance to the shoreline from the 5 m models, as in `core_4m`, with the changes below |
| `relief.f32` | 8 m | The same height, for the ground between the strip and the horizon |
| `plants.f32` | 4 m | Height of the vegetation over the ground (MDSn, 2.5 m) |
| `colour.png` | 2.5 m | PNOA orthophoto of 8192 pixels, without the blue of the air; shadows are lifted, and water, foam and roofs filled from around. Only a guide for the colour |
| `cover.png` | 2.5 m | R sand, G meadow, B wood, A houses and roads. What is left is heath, or rock where it is steep |

- **Sand** is pale, not bluish, low and flat, in patches of over 0.5 ha and not at the foot of a cliff. Banks that the
  shoreline leaves in the water, but the photograph shows dry, stand up to 0.6 m out of it.
- **Channels** of the estuary of Vilarrube: the ground model has them at the height of the tide of that day. Where the
  photograph shows water, the bed goes down to -1.3 m. The depth is invented.
- **Woods** come from the measured height of the plants. Plantations younger than that model are only dark in the
  photograph, so their height (4 to 13 m) is invented.
- **Houses:** cadastre (INSPIRE), read by `tools/geo/houses.py`; only footprints and floors leave those files. Kind of
  roof: the orthophoto at 0.8 m over each footprint (`tools/geo/roofs.py`). Tiles are the rule; a roof is grey only
  where the photograph leaves no doubt, because haze, shade and leaning buildings make tiles look grey. That gives 89 %
  of tiles on the whole coast, 86 % in Cedeira, 96 % in its old town and 79 % in San Andres.
- **`lines.json`:** roads (with the height of their decks) and rivers of the IGN, from `tools/geo/lines.py`.
  OpenStreetMap was only looked at to check them: none of its data is in the game.
- **`ways.png`** (`tools/rock/ways.py`, written by `village.py`): the lines of tracks, lanes and roads, from which `ground.hlsl`
  paints them on the ground. Only roads over 6 m and bridges have a deck, 5 cm over the ground; the streets of the villages are painted. The IGN cuts
  the roads at every crossing: `streets.whole` joins the pieces first, so that each road has one curve and one profile, which bends
  2 degrees at most every 1.5 m (more only at some steep crossings), and a road that ends on another takes its height. A
  bridge has the height that the IGN measured on it (9 m over the sea at O Puntal), and at least 1.2 m over its river; one that rises
  over 1.5 m above the line between its ends stops the generation, unless its place is in `streets.ARCHED`. A
  deck has 35 cm of gravel beside the asphalt; the rest of the shoulder is painted. Ruts, wear
  and widths of the tracks are invented.
- **What people built** (`tools/rock/works.py`): quays, shelves of the roads and river beds are drawn into the height
  when `coast.py` starts; `height.f32` stays as measured. Plans come from the orthophoto; depths, banks, the level of
  the rivers and the height of the walls are invented.
  So is the water at the foot of the breakwater of Cedeira, 2 to 5 m deep in its first 40 m (`foot_of_breakwater`):
  the elevation model draws a shoal there.
  A road with a deck is cut into the slope wherever the 5 m model stands up to 9 m over it, and `coast.py` invents no ribs nor
  blocks within 1.5 m of it, and all of them only from 9 m: the road from San Andrés climbed over them, 9 m up in the air. Heights of
  the IGN that are wrong on lanes (up to 59 m under the ground) are left alone: lanes are painted on the ground.
- **David's models** (`assets/landmarks/`, painted and placed by `tools/rock/landmarks.py`): lights of Robaleira and
  Candieira, O Pericoto (its beds and cracks are added by `carve`) and its statue, chapel and cross of San Antón, mansion, bandstand, open boats. `things/perch.json`
  is where the bird stands at the start: east, north, up (metres, of the plate under its feet), heading (degrees from
  north) and `flat_m`, the side of the plate, over the eastern corner of the railing of Robaleira.
- **What cannot be flown through** (`tools/rock/solids.py`, `arela/solids.h`): `things/solids.bin`, written with the houses. Each
  solid is a closed plan, a height under it and a roof (the lowest of its slopes). Whatever builds a house, quay, wall or
  bridge says its own with `Shape.solid`; the models, the hut and the beacon are cut from their triangles into slabs.
  Trees, lamp posts, masts and the small moored boats are not solid; the blocks of the breakwater are a smooth slope.
  Feet stand on what is drawn: the file also has the very triangles of streets, quays, decks of bridges and heaps of gear
  (`Shape.floor`), to the millimetre. Where a lane is only painted there are none, and the ground itself holds the bird.
  So it must be written again whenever streets or houses change: `village.py` does, or alone `village.py solids <path>`.
  `core/tests/data/solids.bin` is a piece of it, the old town, the lights and what lies round the points of `streets.txt`:
  `python tools/rock/solids.py <solids.bin> core/tests/data`. Those points were measured on `houses_*.glb`: east, north, the highest
  triangle there, the ground under it; `ground.u16` is the footing of the old town every 4 m.
- **Garita da Herbeira** (`tools/rock/garita.py`): a mesh of its own, that `scripts/ue-build` makes and imports in seconds. Its
  place is that of the inventory of the Xunta, and its plan, the wall and the benches are measured on the PNOA orthophoto.
  Heights and openings are by eye, from the photographs of that inventory (only looked at); every stone is invented.
- **Pedras de Media Mar** (`tools/rock/baliza.py`): the beacon in the middle of the ria, two meshes of its own: the tower, and
  the reef, that wears the rock of the coast. Its place, girth and rocks are measured on the PNOA orthophoto; colours, heights and rhythm are those of the Libro de Faros (2022, no. 03195).
  Its foam is a few circles in `unreal/Arela/Scripts/sea.py`: the field of `tools/geo/shore.py` does not know the reef.
- **Lights:** positions, heights and rhythms from the yearly reports of the port authority of Ferrol (2018, 2021).
- **1 m ground model of the Xunta** (`MDT_1m_h50_1`, `_7`): not used; it had not been downloaded when this was made.

## Place names

`uv run python tools/geo/names.py download`, then `build`, writes `ArelaCore/Private/arela/places.cpp`: 192 places of the
IGN gazetteer (NGBE), chosen by hand in the list at the top of the script, with the height of our relief. The report
`~/.cache/arela/shots/nomes/places.txt` marks with `?` what OpenStreetMap writes or places in another way.

- The gazetteer puts Punta Robaliceira 740 m inland, at 514 m of height, and O Tiñoso and Choupona 250 m or more from
  their rocks: they are left out, not moved by hand. Punta Ardillosa is left out too, in doubt.
- It lacks three places that David asked for, so their positions are ours: Praia de Teixidelo (the dark sand in the
  PNOA orthophoto), and O Pericoto and A Peixeira (where his models stand).
- On 28 December 2026 David missed names while flying by them, and wanted all the capes and the villages. Those he said were in
  the list: `names.cpp` kept them out, behind the bird or because the foot of the cape was hidden. Now a name stands aside
  instead. 78 capes, points and villages were added from the same gazetteer, by its Galician labels.
- David checked the list on 26 December 2026: Os Aguillóns, Garita da Herbeira and Punta Langosteira are right, A Gabeira and
  As Brancas stay in that form, and the other doubtful ones stay as in the gazetteer.
