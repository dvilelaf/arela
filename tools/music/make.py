"""Render, measure and save the music.

    uv run python tools/music/make.py sketches [name...]   three ideas, about 90 s each
    uv run python tools/music/make.py game [name...]       loops and theme of assets/music/strings/
    uv run python tools/music/make.py mixed [name...]      those with piano, harp, winds and voices
    uv run python tools/music/make.py first [name...]      the same with the first way of bowing
    uv run python tools/music/make.py flights [file...]    what the game sounds like on two scripted
                                                           flights, or on those telemetry files
    uv run python tools/music/make.py levels [name...]     music against wind, sea and wing beats, in
                                                           each way of flying
    uv run python tools/music/make.py files                what the game reads, in the derived data

Sketches and flights go to ~/.cache/arela/shots/music/ with a spectrogram.
"""

import json
import subprocess
import sys
import tempfile
from pathlib import Path

import checks
import layers
import numpy as np
import pieces
import recorded
import strings
from player import SR

SHOTS = Path.home() / ".cache/arela/shots/music"
REPO = Path(__file__).parents[2]
ASSETS = REPO / "assets/music"
GAME = Path.home() / ".cache/arela/derived/music"
MUSIC = [*layers.LOOPS, "theme"]
LOUDNESS = -20.0

# t airspeed fold height rock load flap underwater. Before t = 0 the flight only sets the scene.
SIGNATURE = """
-80 15 0 210 400 1 0 0
0 15 0 190 400 1 0 0
4 16 0 165 300 1.2 0 0
9 15 0 150 300 1 0 0
9.12 15 1 150 300 1 0 0
11 30 1 95 300 1 0 0
13.4 43 1 0.5 300 1 0 0
13.5 10 1 -3 300 1 0 1
15 4 0.6 -5 300 1 0 1
16.4 6 0.2 -0.5 300 1 0 0
16.8 14 0 1 300 2 1 0
19 14 0 7 300 1 1 0
21 14 0 14 300 1 0 0
28 14 0 22 300 1 0.6 0
32 15 0 30 250 1 0 0
40 15 0 34 250 1 0 0
"""
CROSSING = """
-30 14 0 30 400 1 0 0
0 14 0 30 400 1 0 0
8 14 0 60 400 1 0.8 0
14 15 0 210 300 1 0 0
30 15 0 230 300 1 0 0
36 45 0 90 200 1 0 0
50 45 0 40 150 1 0 0
54 16 0 30 8 1.5 0 0
76 16 0 30 7 1.5 0 0
84 14 0 40 300 1 0 0
150 14 0 40 300 1 0 0
"""


def deliver(name, x):
    checks.save(x, SHOTS / f"{name}.wav")
    checks.picture(x, SHOTS / f"{name}.png")
    print(name, json.dumps(checks.report(x)), flush=True)


def game(names, score, folder):
    for name, (compose, lufs) in score.LOOPS.items():
        if not names or name in names:
            x = compose()
            twice = np.concatenate(
                [x, x]
            )  # so that loudness is measured across the loop point
            x = x * 10 ** ((lufs - checks.loudness(twice)[0]) / 20)
            checks.save(x, folder / f"{name}.flac")
            checks.picture(
                np.concatenate([x[-SR * 10 :], x[: SR * 10]]),
                SHOTS / f"seam_{name}.png",
            )
            print(
                name,
                "seam",
                round(checks.seam(x), 2),
                json.dumps(checks.report(x)),
                flush=True,
            )
    if not names or "theme" in names:
        x = checks.master(score.whole_theme(), LOUDNESS)
        checks.save(x, folder / "theme.flac")
        deliver("theme", x)


def files():
    """The files as the game reads them: bare 16-bit samples. Only those that have changed."""
    GAME.mkdir(parents=True, exist_ok=True)
    for name in MUSIC:
        flac, bare = ASSETS / f"strings/{name}.flac", GAME / f"{name}.s16"
        if bare.exists() and bare.stat().st_mtime > flac.stat().st_mtime:
            continue
        subprocess.run(
            ["ffmpeg", "-v", "error", "-y", "-i", flac, "-f", "s16le", bare], check=True
        )


def simulate(keys, build, music):
    """Wind, music and music gains of a flight, from the game's own C++."""
    core = REPO / "unreal/Arela/Source/ArelaCore"
    tool = build / "flight_sound"
    sources = [core / f"Private/arela/{name}.cpp" for name in ("music", "soundscape")]
    subprocess.run(
        ["g++", "-std=c++17", "-O2", "-I", core / "Public", "-o", tool]
        + [REPO / "tools/music/flight_sound.cpp", *sources],
        check=True,
    )
    names = ["wind.f32", "music.f32", "gains.txt", "sea.f32", "beats.f32"]
    out = [build / name for name in names]
    subprocess.run([tool, music, *out], input=keys.encode(), check=True)
    sound = [np.fromfile(path, np.float32).reshape(-1, 2) for path in out[:2]]
    return *sound, np.loadtxt(out[2], dtype=np.float32)


def held(speed, height, fold=0, load=1, flap=0, water=0):
    """Forty seconds of cruise and five minutes of the same."""
    start = "-80 30 0 300 400 1 0 0\n-41 30 0 300 400 1 0 0\n"
    return start + "".join(
        f"{t} {speed} {fold} {height} 400 {load} {flap} {water}\n" for t in (-40, 300)
    )


HELD = {
    "standing": held(1.5, 26, water=3),
    "slow 16": held(16, 40),
    "cruise 30": held(30, 540),
    "cruise 30, beating": held(30, 540, flap=1),
    "cruise 30, by the sea": held(30, 10),
    "fast 45": held(45, 300),
    "dive 60, open": held(60, 300),
    "dive 60, folded": held(60, 300, fold=1),
}


def levels(names):
    """How loud wind, sea, beats and music are in each way of flying (the median, in LUFS), and the
    music over all the rest between 200 Hz and 4 kHz (10, 50 and 90 %), in dB."""
    files()
    print("wind sea beats music | music over the rest: LU, dB in band 10 50 90 | peak")
    for name, flight in HELD.items():
        if names and name not in names:
            continue
        with tempfile.TemporaryDirectory(dir=SHOTS) as build:
            rest, music, gains = simulate(flight, Path(build), GAME)
            sea, beats = (
                np.fromfile(Path(build) / f"{n}.f32", np.float32).reshape(-1, 2)
                for n in ("sea", "beats")
            )
        playing = gains[:, 1:].max(axis=1)[: len(gains) // 120 * 120].reshape(-1, 120)
        full = np.array(
            [playing[i : i + 3].min() > 0.55 for i in range(len(playing) - 2)]
        )
        heard = full if full.any() else ~full
        loud = [
            checks.short_term(x)[heard] for x in (rest - sea - beats, sea, beats, music)
        ]
        apart = (checks.short_term(music) - checks.short_term(rest))[heard]
        band = (checks.in_band(music) - checks.in_band(rest))[heard]
        numbers = [*(np.median(x) for x in loud), np.median(apart)]
        numbers += [
            *np.percentile(band, [10, 50, 90]),
            20 * np.log10(checks.true_peak(rest + music)),
        ]
        print(f"{name:22s}", " ".join(f"{v:6.1f}" for v in numbers), flush=True)


def flights(names):
    """Two scripted flights, or recorded ones given as files."""
    files()
    keys = {"d_signature_dive": SIGNATURE, "e_layers_crossing": CROSSING}
    if names:
        keys = {Path(n).stem: recorded.keys(Path(n)) for n in names}
    for name, flight in keys.items():
        with tempfile.TemporaryDirectory(dir=SHOTS) as build:
            wind, music, gains = simulate(flight, Path(build), GAME)
        print(name, json.dumps(checks.balance(wind, music, gains)), flush=True)
        deliver(name, wind + music)


def main(what, *names):
    if what == "sketches":
        for name, compose in pieces.ALL.items():
            if not names or name in names:
                deliver(name, checks.master(compose(), LOUDNESS))
    elif what == "game":
        game(names, strings, ASSETS / "strings")
    elif what == "mixed":
        game(names, layers, ASSETS)
    elif what == "flights":
        flights(names)
    elif what == "levels":
        levels(names)
    elif what == "first":
        game(names, strings.FIRST, ASSETS / "strings_first")
    elif what == "files":
        files()


if __name__ == "__main__":
    main(*sys.argv[1:])
