# The sky

`AArelaSky` owns all the light: sun, moon, air, clouds, haze, fog, rain, stars, lamps, exposure and colour. It also
owns the clock and the weather. `AArelaWorld` spawns it.

| Piece | File |
|---|---|
| Everything above, keys, captures | `unreal/Arela/Source/Arela/ArelaSky.cpp` |
| Materials (`M_Cloud`, `M_SkyDome`, `M_Rain`, `M_Showers`, `M_Lamp`) | `unreal/Arela/Scripts/sky.py`, run by `scripts/ue-build` |
| Checks of astronomy and of weather to sky | `unreal/Arela/Source/Arela/SkyTest.cpp` |
| Cameras of the captures | `unreal/Arela/Shots/sky.txt` |

## Use

| | |
|---|---|
| `Q`, D-pad up / down | An hour later / earlier. The sun stands still until then |
| `E`, D-pad right / left | Next / previous weather, which arrives in 7 s (the sea, in 17) |
| `-ArelaHour=19.6` | Local hour at the start (summer time included) |
| `-ArelaDate=2027-04-21` | Date |
| `-ArelaWeather=clearing\|nordes\|calm\|fog\|storm` | Weather at the start |

From code, `AArelaSky::SetWeather(weather, seconds)` is the only entry: it changes the sky, the sea (2.5 times slower)
and the wind that carries the bird, all from the same `arela::Weather`.

## How it works

- **Sun and moon:** real positions for 43.75 N, 7.9 W (formulas of Schlyter), with the phase of the moon. The moon is
  far brighter than the real one, so that the night can be flown. From 12 degrees of sun under the horizon the picture
  stays 1.75 stops under what the eye would open to (`kNight`): without it the night was a pale afternoon, brighter than
  the dusk. The dome paints 40 real stars, thousands of invented ones and the Milky Way, all turning with the hour.
- **Clouds:** the engine's volumetric clouds with our own material. A map says where there are clouds, how tall and
  where it rains; two volumes of noise, painted when the game starts, carve them. `FSkyLook` turns the weather into
  height, thickness, cover and density with no jumps. The fog bank is made in the same volume.
  Between fog and any other weather the bank melts where it lies and then the clouds form higher up: when it climbed
  instead, it ran over the camera in 0.3 s, and the engine drew the outlines of the sea bed.
- **Rain curtains:** a shell 3.4 km around the camera marches through the rain under the clouds. They were in the volume of
  the clouds, but stretched it down to the sea: its shadow map took steps too long, and the shadows jumped. In a storm
  they also climb in front of the far clouds, whose base was a ruled line over the horizon.
- **Shadows of the clouds:** crumble when the sun moves, because its rays meet the clouds at other steps. So the sun is
  still, and while the hour or the weather change the shadow takes eight times more steps (about 1 ms).
  They take 80 % of the sun (`CloudShadowOnSurfaceStrength`; `CloudShadowStrength` is only the density of the shadow map),
  so that with the light of the sky a third is left, and all of it under a closed sky, or the haze of a storm is lit.
- **The cap:** with a north-easterly, a cloud hangs on the ridge of A Capelada and spills behind it, as in the photos of
  the place. Its line is written by hand in `ridge()` of `sky.py`.
- **Haze:** the density comes from the visibility of the weather (2 % of contrast left at that distance).
- **Closed skies:** under a full cover the sun shines from at least 37 degrees up, at the strength of its real height. Real clouds
  spread the light; here a low sun slipped under their edge and painted the storm orange.
- **Low sun:** its light is corrected towards white, as the eye does, more at dawn than at dusk. Without this the whole
  scene turned red.
- **Exposure:** follows a table of daylight by the height of the sun. The camera adapts only one stop down and 0.8 up
  around it, so looking at the sun's path does not black out the cliff.
- **Changing weather:** `FSkyLook::Between` moves clouds, light, haze and fog together, by ratios. A bank of fog and a
  layer of clouds never turn into each other: one thins out while the other forms. Fog starts tall and thin and settles
  as it thickens, because thin low fog makes the volumetric fog shine over the horizon.
- **Passing hours:** `Stride` lets the light change 3 stops a second at most. Meanwhile the light of the sky is caught
  whole in every picture and the eye keeps up, or the dusk would flash white.

## Captures

`scripts/ue-sky <folder> [names, a regex]` takes the views of `sky.txt` in one run. A time-lapse, one picture a frame:
`scripts/ue-sky <folder> <name> -ArelaLapse=<from hour>,<to>,<frames> -UseFixedTimeStep -FPS=30`. With `-ArelaCost` it
also writes a `ProfileGPU` of each view in `log.txt`.

## Cost

Clouds alone, on 26 December 2026 with `-ArelaCost`: RX 6800 XT, output of 3840x2160 drawn at half, one frame per view.

| Views | Clouds |
|---|---|
| Wall of O Limo, clearing | 2.4 to 2.8 ms |
| Over the rim, clearing | 2.1 ms |
| Storm | 1.3 to 1.7 ms |
| Fog | 0.4 to 1.1 ms |

The target is 3 ms. What costs is the number of steps through the
clouds (`SetViewSampleCountScale`). A second light in the atmosphere doubles it, so at night the moon takes the place of
the sun, and in the twilight, when both shine, there are fewer steps.

## What still looks fake

- A lone puff in the middle of the sky still looks cut out, above all against the sun.
- At dawn, the edge of the fog bank against the near rock is grainy.
- Some grain is left in the base of the cloud on the ridge.
- The rock does not get wet in the rain: its material has no parameter for it.
- The middle of the sun's path is still nearly white.
- The storm hides nearly all the relief of the wall: it is true to 4 km of visibility, but flat.
