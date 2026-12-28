# The birds that fly: Nor, Rai and Bris

|Name|Species|`<bird>` (folder)|`<Bird>` (files)|Span|Length|
|---|---|---|---|---|---|
|Nor|Morus bassanus|`gannet`|`Gannet`|180 cm|95 cm|
|Rai|Falco peregrinus|`falcon`|`Falcon`|100 cm|45 cm|
|Bris|Larus michahellis|`gull`|`Gull`|135 cm|60 cm|

One skeleton, one pose code (`arela/pose.h`), one material. What changes is the model and the numbers of the species.
**The core learns the lengths from the model:** it reads where each bone rests in `SK_<Bird>.fbx`. Nobody copies lengths
into C++, and a bone moved in `rig.py` moves in the game. So the names and the meaning of the bones are the contract.

## How to build

`BIRD=falcon tools/blender/gannet/build.sh [check|shots|review]`, the same script and the same checks for all.
`tools/blender/<bird>/` holds **only the modules that differ** (`planform.py`, `body.py`, `rig.py`, `textures.py`, ...): they
are found before those of the gannet, and the rest is shared. Do not copy a module to leave it as it is.
The results go to `assets/<bird>/`, the renders to `~/.cache/arela/shots/<bird>/`. `BIRD_OUT` sends the files elsewhere.

## The skeleton: fixed

- **Units:** centimetres, one Blender unit is one. **Axes:** x to the bill, y to the left wing, z up. FBX as exported now.
- **Origin:** the root, at the centre of mass, is (0, 0, 0) in the file. In the scripts x is measured `COM_X` = 4 further
  back: shift your drawing, not `COM_X`.
- **69 bones, these names, these parents, no other.** Left `_l`, right `_r`, mirrored exactly.

|Bone|Parent|What it is|Nor, cm from the root|
|---|---|---|---|
|`root`|-|the centre of mass|0, 0, 0|
|`body`|`root`|the same place|0, 0, 0|
|`neck1`, `neck2`, `head`|chain from `body`|base and middle of the neck, base of the skull|12.5 / 19 / 25, 0, 0.5 / 1.3 / 1.5|
|`jaw`|`head`|hinge of the lower bill|30.6, 0, 0.2|
|`tail`|`body`|root of the tail|-27, 0, 0.9|
|`tail_l/r`|`tail`|each half of the fan|-27.5, 0.6, 0.9|
|`foot_l/r`|`body`|hip: the visible leg turns here|-14.5, 2.3, -4.2|
|`web_l/r`|`foot`|ankle: the foot with its toes, webbed or not|-24.2, 2, -2.9|
|`closed_l/r`|`body`|the closed wing, a mesh of its own|5, 5.5, 1.5|
|`closedtip_l/r`|`closed`|its crossed tips|-15, 3, 2|
|`shoulder`, `elbow`, `wrist`|chain from `body`|the real joints|7, 5, 3.6 / 1, 24, 5.4 / 10, 45.3, 7.1|
|`sheet0/1/2`|`shoulder` / `elbow` / `wrist`|same places: the skin and feathers of the arm|the same|
|`p0` .. `p9`|`wrist`|the ten primaries, innermost first|along the hand|
|`t0` .. `t9`|their `p`|the outer 58 % of each (`BEND` = 0.42)|on the line from base to tip|

The game reads the **heads** only; the ends and the roll of the bones do not matter to it.

- **Rest pose:** the glide, wings open and nearly flat, neck stretched along x, legs folded back under the tail, bill shut.
  Every movement is a rotation from it, about the axes of the bird.
- Real proportions may change every head, but keep the order: `head` > `neck2` > `neck1` > 0 > `foot` > `web` in x, and
  `shoulder` < `elbow` < `wrist` in y. The bones of the arm rest as a shallow W, elbow behind and wrist ahead. The core closes the wing
  by the angles of your `DIVE`, not by those of Nor, so say them in the report.

## What may change

- **Lengths, planform, section, body, head, bill, feet**, everything: they are what makes the silhouette. `SPAN` and `LENGTH` of
  `planform.py` are checked to 2.5 %.
- **Feather count of each group:** free for secondaries, tertials, coverts, scapulars and tail. **The primaries are ten**, one
  for each `p`/`t`, with the length and the notch of the species. All the tail hangs from `tail`, `tail_l`, `tail_r`.
- **Rai:** pointed wing with the hand longer than the arm, p8 the longest, one notch near the tip; long narrow tail that closes
  parallel; deep chest, no neck; long yellow toes with claws; standing, 55 to 60 degrees upright. Stooping it is a drop.
- **Bris:** long narrow arm, blunt hand with slight bend at the wrist, p9 the longest; short square tail; webbed yellow feet;
  heavy bill; standing, about 12 degrees, wingtips crossed beyond the tail.
- **Closed wing** (`closed.py`): a mesh of its own on the flank, drawn in the rest pose of the body. Any shape and count.
  The game shows it, or the open wing, by the scale of `closed_*` and `shoulder_*`. It is for standing and floating;
  **a stoop is the open wing folded**, so that one must fold well: see `DIVE`.

`rig.py` has the poses of its own species. The numbers that the core needs from you, in the report and in this table:

|From `rig.py`|What for|
|---|---|
|`DIVE` (sweep, lift, twist)|the tightest wing of a stoop: Rai as a drop, wrists at the neck, tips on the tail, no gap with the body. Relative to your own rest pose|
|`_stand`: body pitch, neck, tail, `feet`, `webs`|how it stands. The core moves the body so that the `web` bones are 30 cm under the root, as flight wants; draw it anywhere|
|`_float`: body pitch, `z`|how deep Bris floats: high, tail and tips out of the water. Water at height 0|

## Files

`assets/<bird>/`: `SK_<Bird>.fbx`; `T_<Bird>_BC.png`, `_N.png`, `_R.png`; and the clips that the game plays:

- `A_Gull_float.fbx` (60 frames at 30 a second) and `A_Gull_swim.fbx` (30), looped, last frame equal to the first.
- Rai has none: it never floats. In the air and on its feet the core moves the bones, not clips.
- `stand` and any other action may exist to be looked at. Keep them out of `assets/` or leave them: they are not imported.
- `STILLS` of `rig.py` (glide, four moments of the beat, arrow) are kept for the renders, not exported: flocks still use Nor's.

## Material and textures

One slot, one UV map, one material made by the game from the three textures. Two-sided, with light through thin feathers.

- **`_BC` is the real colour, and the game uses it as it is** (Nor's is painted bright and corrected in its material; yours is
  not). In linear light: the purest white 0.40, never over 0.45 or it burns in the sun; the blackest feather 0.02.
- `_N`: green down, linear. `_R`: roughness, linear, grey: feathers 0.5 to 0.9, black ones not under 0.8, wet eye 0.1.
- Vertex colours (`masks.py`) say what flutters, lets light through and is ruffled. `build.py` makes them from your planform and
  weights: nothing to do, but `LE` and `TE` must be the true edges of the wing.
- No bare plane where the wing meets the body: scapulars and tertials cover the joint in the glide, in a beat and folded.

## Budget: that of Nor

53,608 triangles of mesh (43,264 with the open wing, 10,344 of the closed one): **55,000 at most**. Three textures of
2048 x 2048 at most. Four bones per vertex. One draw. On the screen the smaller birds are as large as Nor, because the
camera comes closer: put the triangles in silhouette, primaries, head and feet.

## How it is judged

In motion, at the camera of the game, 3840x2160. `core/tools/gannet_preview` moves your model with the real flight and pose; run
`BIRD=<bird> python3 tools/blender/gannet/model.py <file>` to give it the model. The renders show
the rest: glide from behind and above, folded, standing. First fault to look for: that the
silhouette in the glide could be taken for a small Nor.
