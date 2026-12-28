# Music

Sober, wide and with much silence. Everything is composed as text and played by code from CC0 recordings of real instruments (`docs/licenses.md`). Nothing is final until David has chosen by ear.

## The idea

- **The theme is three notes: D, A, G.** A leap that opens and a step that does not arrive. The third of the chord is held back; the full theme (16 bars) finds it only at the end, as F natural in the dark version and F sharp in the bright one.
- **Galician only underneath:** Dorian and Mixolydian modes, open-string drones, a quick turn from above as in unaccompanied singing. No bagpipe, no folk tune, no drums.
- **One grid:** D, 3/4, 56.25 beats a minute. A beat is exactly 51,200 samples at 48 kHz and a bar 3.2 s, about a quarter of a long Atlantic swell.

## Three sketches to choose from

| File | What it is |
|---|---|
| `a_strings.wav` | Solo cello over a drone of open strings; one long theme, joined by a string section at the climax; the three notes return far and high |
| `b_piano_air.wav` | Soft piano, a trace of breath and a distant recorder; more silence than notes |
| `c_winds_voices_harp.wav` | Harp, horn, clarinet, recorders, flute and far low voices, in the bright mode; at the end the G finds its F sharp |

`d_signature_dive.wav` is the signature moment and `e_layers_crossing.wav` a flight through the loops and into silence. Both use the game's own `Soundscape` and `MusicDirector`.

## In the game

The game plays `assets/music/strings/`, made by `strings.py` after the sketch David chose: a solo cello over low strings that never end, violas and violins behind. 48 kHz stereo FLAC:

| File | Length | Heard when |
|---|---|---|
| `calm` | 51.2 s loop | Whenever there are loops: drone, violas, a few notes of the cello |
| `height` | 51.2 s loop | High over the sea (from 100 m, full at 320 m): violins, one of them far away |
| `speed` | 51.2 s loop | Faster than the cruise of 30 m/s (from 33 m/s, full at 45 m/s): long overlapping bows, one a beat |
| `cliff` | 51.2 s loop | Close to rock (from 60 m, full at 12 m): the lowest strings |
| `theme` | 57.6 s, once | Out of the water: the theme of the sketch, dark ending included |

The loops share harmony, key and tempo and close without a seam, so any of them can fade at any moment. The first set, with piano, harp, winds and voices and a bright ending, is kept in `assets/music/` (`make.py mixed`).

**`MusicDirector`** (`ArelaCore/Public/arela/music.h`) decides the gains, a position and a `start` flag. Its rules:

1. Folding the wings (over 0.3) or water silences everything in 100 ms, and the silence lasts 20 to 35 s unless the theme enters. With what the picture and the audio blocks add, under 0.2 s after the key (tested); the sound card's own buffer comes on top.
2. Out of the water the theme enters at once, alone; after floating, once it has been 3 s in the air, because some take-offs fall back. It is earned at most every 3 minutes; other dives come out into silence. `reveal`, for the one great view of each zone, does not wait; the game does not use it yet.
3. Otherwise loops play for 4 to 7 phrases (51 to 90 s) and then rest for 60 to 85 % of that time. In two simulated hours of flight more than a third is silence, dives included (tested).
4. The flight does not drive the music directly. Its averages over some seconds are read once per phrase (12.8 s) and pick the next layers, never more than two over the calm one. Layers rise in 6.4 s and leave in 9.6 s.
5. M turns the music off and on, and the game remembers it. Turned on again, it does not wait for a silence to end.
6. The game begins with Nor at rest: only wind and sea until the first take-off and 4 s more. Then the calm loop rises over 6.4 s.

**`MusicPlayer`** (same file) adds the five files to the sound of `Soundscape`, sample by sample, with every gain smoothed over 1024 frames. While they sound it takes up to 6 dB from the wind around 800 Hz, where the strings live, and the music rises a little (2.5 dB at most) with the loudness of the wind, followed over 3 s. The sum is limited to -1.5 dBFS; without music the wind passes untouched. `ArelaSound` only loads the files, reads M and calls both.

**The wind** (`Soundscape`) tells speed by its colour, and by a swell while the speed grows, because David found it so loud that it covered the music (27 Dec 2026). A steady flight is quiet; after some 10 s at the same speed the swell has gone. With folded wings, when there is never music, it is as loud as it was.

`make.py levels` measures it. Median loudness in LUFS with music playing, before and after that change, and music over all the rest between 200 Hz and 4 kHz:

| Flight | Wind before | after | Music before | after | Music over the rest, before | after |
|---|---|---|---|---|---|---|
| Standing | -30.2 | -39.0 | -33.1 | -26.3 | -6.4 dB | +4.3 dB |
| Cruise, 30 m/s | -21.3 | -30.5 | -29.5 | -25.8 | -7.9 dB | +5.3 dB |
| Fast, 45 m/s | -14.8 | -24.5 | -21.9 | -21.8 | -5.7 dB | +4.4 dB |
| Dive, 60 m/s, wings open | -14.4 | -20.2 | -22.1 | -21.1 | -5.4 dB | +2.0 dB |
| Dive, 60 m/s, folded | -13.5 | -14.2 | none | none | | |

In his own flight of 27 Dec (15.6 minutes) the music goes from 6.4 dB under the rest to 6.3 over it in cruise, and from 5.7 under to 1.8 over in dives with open wings. True peak -5.1 dBTP.

**Files:** `make.py files` (run by `scripts/ue-build`) writes them as bare 16-bit samples to `~/.cache/arela/derived/music/`. They are loaded whole on a background thread, 49 MB, so nothing is read from the disk while it plays.

## Making it

```
uv run python tools/music/samples.py          # once: 772 MB of CC0 recordings to ~/.cache/arela/data/music
uv run python tools/music/make.py sketches    # and game, mixed, files, flights; under a minute each
uv run python tools/music/make.py flights ~/.cache/arela/ue/*/Saved/Arela/*/telemetry.csv
```

`theme.py` has the notes, `pieces.py` the sketches, `strings.py` the loops and the theme of the game, `layers.py` those of the first set, `player.py` the way of playing: other takes for every bow, slides between notes, late vibrato, phrase dynamics, and our own impulse for the room. `checks.py` measures loudness, true peak, clicks, loop seams and harshness; `make.py` prints them and draws a spectrogram.

## What still sounds artificial

Judged by measurements and spectrograms, **not by ear**:

In the strings of the game: the violins of `height` and of the climax are the weakest, and `speed` still repeats its rocking for 51 s. The rest, for all the pieces:

- **Best:** harp and piano (real notes, only levelled), and the drone.
- **Good:** the solo cello. Joins between notes are slides and crossfades, not recorded legato, so a cellist will notice; the vibrato is ours.
- **Weaker:** the violin and viola sections, whose recorded vibrato repeats when a take is prolonged, and horn and clarinet in exposed lines, which have few takes.
- **Weakest:** the voices. They are one man singing "a", layered and moved up to four semitones; they only work far away.

**In the engine:** `engine.py run <folder>` flies the test `Arela.Sound` with real keys (rest, take-off, cruise, pause, M, dive) and records what the sound card would get, without playing it; `engine.py measure <folder>` gives loudness, clicks and a picture. Behind the pause the music fades with the wind, waits, and goes on where it was.

## How the melodies are bowed

`bowing.py`: pitch, vibrato and level are one curve over the phrase; notes are slurred within a bow; the solo cello alternates its two recordings of each note, `_d` and `_g`, taken to be down and up bow; high violins are two desks that change bow at different moments. David did not mind either way (26 Dec 2026), so the game uses it. The first way of playing the same notes is kept in `assets/music/strings_first/` (`make.py first`).

Measured on each part alone (there are no recordings of a real legato to compare with): where notes join, the cello dips as much as in the middle of a note, instead of 2.4 dB more; bows of the same note in `speed` look less alike (0.48 against 0.69). In the whole of `speed`, with its harmony that returns every eight bars, the difference cannot be measured.

## Style chosen

26 Dec 2026: David chose **strings** (`a_strings`) for now. The other sketches are kept in `assets/music/sketches/` as
alternatives; do not delete them.
