"""Recorded notes: finding, decoding, measuring and choosing them.

Labels in sample libraries use different octave names and the players drift, so every
recording is measured once: true pitch, start, end and level. The result is an index in the cache.
"""

import json
import re
import subprocess
from functools import lru_cache
from pathlib import Path

import numpy as np

SR = 48000
ROOT = Path.home() / ".cache/arela/data/music"
NAMES = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}
NOTE = re.compile(r"(?:^|_)([A-Ga-g])([#b]?)(-?\d)(?=[_.])")
LAYER = re.compile(r"_(?:vl|v)(\d)|_(f|mf|mp|p)\d?(?=[_.])")
# How far each library writes its octaves from the usual names (A4 = 440 Hz), in semitones.
OCTAVE = {"harp": 0, "voice": -12}
SOFTNESS = {"p": 1, "mp": 2, "mf": 3, "f": 4}


def decode(path):
    """Any audio file as float32 stereo at 48 kHz, shape (n, 2)."""
    raw = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", str(path)]
        + ["-f", "f32le", "-ac", "2", "-ar", str(SR), "-"],
        capture_output=True,
        check=True,
    ).stdout
    return np.frombuffer(raw, np.float32).reshape(-1, 2).copy()


def label(name):
    """(MIDI note, layer) as written in a file name; the octave may be off by any number."""
    letter, accidental, octave = NOTE.search(name).groups()
    semitone = NAMES[letter.lower()] + {"#": 1, "b": -1, "": 0}[accidental]
    found = LAYER.search(name)
    layer = 1
    if found:
        layer = int(found[1]) if found[1] else SOFTNESS[found[2]]
    return 12 * (int(octave) + 1) + semitone, layer


def pitch(x, near, sr=SR):
    """Fundamental in Hz of mono `x`, known to be less than a semitone from MIDI note `near`."""
    n = min(len(x), 1 << 16)
    x = x[:n] * np.hanning(n)
    spectrum = np.abs(np.fft.rfft(x, 4 * n))
    step = sr / (4 * n)
    best = (-1.0, 0.0)
    for cents in range(-90, 91, 5):
        f = 440 * 2 ** ((near - 69 + cents / 100) / 12)
        at = np.arange(1, 9) * f
        at = np.round(at[at < 0.4 * sr] / step).astype(int)
        wide = max(int(0.002 * f / step), 1)
        near_peak = [np.sqrt(spectrum[i - wide : i + wide + 1].max()) for i in at]
        best = max(best, (float(np.sum(near_peak * 0.86 ** np.arange(len(at)))), f))
    f = best[1]
    # Refine on the strongest of the first four harmonics.
    refined = []
    for k in range(1, 5):
        lo, hi = int(k * f * 0.994 / step), int(k * f * 1.006 / step) + 2
        if hi < len(spectrum):
            i = lo + int(np.argmax(spectrum[lo:hi]))
            refined.append((spectrum[i], i * step / k))
    return float(max(refined)[1])


BANDS = 125 * 2.0 ** np.arange(
    7
)  # centres of the octaves in which tone colour is compared


def colour(x):
    """Level of each octave of BANDS in dB, against the whole sound."""
    power = np.abs(np.fft.rfft(x)) ** 2
    f = np.fft.rfftfreq(len(x), 1 / SR)
    parts = [power[(f >= b / 2**0.5) & (f < b * 2**0.5)].sum() for b in BANDS]
    return [
        round(float(v), 2) for v in 10 * np.log10(np.array(parts) / power.sum() + 1e-9)
    ]


def evening(entry):
    """dB to add to each octave so that a take sounds like the same instrument as its neighbours."""
    name = entry["file"].split("/")[0]
    family = [
        e["colour"]
        for e in index()[name]
        if e["layer"] == entry["layer"] and abs(e["midi"] - entry["midi"]) < 6.5
    ]
    own = np.array(entry["colour"])
    return np.where(
        own > -40, np.clip(0.75 * (np.mean(family, axis=0) - own), -8, 8), 0
    )


def measure(path):
    note, layer = label(path.name)
    note += OCTAVE.get(path.parent.name, 12)
    x = decode(path)
    mono = x.mean(axis=1)
    hop = SR // 100
    level = np.sqrt(
        np.mean(mono[: len(mono) // hop * hop].reshape(-1, hop) ** 2, axis=1)
    )
    loud = np.flatnonzero(level > 0.05 * level.max())
    start, end = int(loud[0]) * hop, int(loud[-1] + 1) * hop
    a = start + int(min(0.35 * SR, 0.2 * (end - start)))
    body = mono[a:end]
    f = pitch(body, note)
    held = body[: max(int(0.6 * len(body)), 1)]
    return {
        "file": str(path.relative_to(ROOT)),
        "midi": round(69 + 12 * np.log2(f / 440), 3),
        "layer": layer,
        "start": start,
        "end": end,
        "rms": float(np.sqrt(np.mean(held**2))),
        "colour": colour(held),
    }


@lru_cache
def index():
    """{instrument: [measured recordings]}, computed once and kept in the cache."""
    kept = ROOT / "index.json"
    if not kept.exists():
        table = {}
        for folder in sorted(p for p in ROOT.iterdir() if p.is_dir()):
            files = sorted([*folder.glob("*.wav"), *folder.glob("*.flac")])
            table[folder.name] = [measure(f) for f in files]
        kept.write_text(json.dumps(table, indent=0))
    return json.loads(kept.read_text())


@lru_cache(maxsize=160)
def audio(file):
    return decode(ROOT / file)


def choose(entries, midi, layer=None, rank=0):
    """The recording nearest to a note; `rank` 1, 2... gives other ones, for other players.

    None is moved more than four semitones if there is a nearer one: the body of the instrument
    would shrink or grow with it.
    """
    layers = sorted({e["layer"] for e in entries})
    if layer is not None:
        wanted = min(layers, key=lambda v: abs(v - layer))
        entries = [e for e in entries if e["layer"] == wanted]
    ordered = sorted(
        entries, key=lambda e: (round(abs(e["midi"] - midi), 1), e["file"])
    )
    near = [e for e in ordered if abs(e["midi"] - midi) < 4.1] or ordered[:1]
    return near[min(rank, len(near) - 1)]
