"""The loops and the theme of the game for strings alone, after the sketch David chose (a_strings).

Same key, tempo, length and harmony as layers.py: a solo cello over low strings that never end.
The melodies are bowed by bowing.py. With `bowed=False` they are played as in the first version, kept
in assets/music/strings_first/. The players not chosen still play, unheard, so that chance gives
everybody else the very same sound.
"""

from functools import partial
from itertools import pairwise
from types import SimpleNamespace

import numpy as np
import theme
from bowing import Bowed
from layers import BARS, LOOP, THEME_SECONDS, ground, held
from pieces import arch, sing
from player import Mix, Player, impulse
from theme import BAR, BEAT, chords, melody, ornament, phrases


def halves(line, up=0):
    """A voice of the ground cut at the middle, so that each half breathes as one phrase."""
    for half in (0, 24):
        yield [(at, b, n + up) for at, b, n in line if half <= at < half + 24]


def desks(mix, rng, notes, gain, pan, wet, **how):
    """Two desks of violins on one line: each changes its bow, and recording, when it wants."""
    for k in range(2):
        desk = Bowed("violins", rng, 1, breath=9 - 1.7 * k, vibrato=2, slide=0.2)
        desk.late = 0.12
        mix.play(desk, notes, gain - 4.2, pan + 0.2 * k - 0.1, wet, **how)


def calm(seed=41, bowed=True):
    """Open strings, two violas that move a step now and then, and a cello that says a few notes."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    held(mix, rng, "cello", 38, 3, -11, 0.5, 0.55)
    held(mix, rng, "cello", 45, 3, -12, 0.55, 0.5)
    _, _, low, high = ground()
    for line, pan in ((low, 0.35), (high, -0.35)):
        viola = Player("violas", rng, layer=1, breath=8, vibrato=2, slide=0.25)
        for part in halves(line):
            notes = sing(part, arch(0.4, 0.75, 0.5))
            mix.play(viola, notes, -9, pan, 0.6, attack=2, release=2.5)
    how = {"layer": 3, "breath": 5.2, "vibrato": 22, "slide": 0.14}
    lead = Player("cello", rng, **how)
    arm = Bowed("cello", np.random.default_rng(seed + 100), **how)
    for first, text in (
        (3, "D3:1 | A3:3 | G3:5"),
        (28, "A3:3 | G3:2 | E3:5"),
        (41, "D4:1 | A3:5"),
    ):
        notes = sing(melody(text, first), arch(0.45, 0.68, 0.35))
        for one, heard in ((lead, not bowed), (arm, bowed)):
            place = mix if heard else Mix(1)
            place.play(one, notes, -5, -0.08, 0.45, attack=0.35, release=1.8)
    return mix.sound(impulse(np.random.default_rng(3), 5.2))


def height(seed=42, bowed=True):
    """Air under the wings: high violins, and one far away that remembers the theme."""
    rng = np.random.default_rng(seed)
    own = np.random.default_rng(seed + 100)
    mix = Mix(LOOP, loop=True)
    _, _, low, high = ground()
    for k, (line, up) in enumerate(((high, 12), (low, 24), (high, 12))):
        violin = Player(
            "violins", rng, layer=1, rank=k, breath=9, vibrato=2, slide=0.3, late=0.1
        )
        for part in halves(line, up):
            notes = sing(part, arch(0.35, 0.8, 0.6))
            gain = -13 if up == 24 else -9
            where = (gain, 0.6 * k - 0.6, 0.72)
            place = Mix(1) if bowed else mix
            place.play(violin, notes, *where, attack=2.2, release=2.8)
            if bowed:
                desks(mix, own, notes, *where, attack=2.2, release=2.8)
    for line, pan in ((low, 0.4), (high, -0.2)):
        viola = Player("violas", rng, layer=1, rank=1, breath=8, vibrato=2, slide=0.25)
        for first in (12, 36):
            part = [n for n in line if first <= n[0] < first + 12]
            notes = sing(part, arch(0.2, 0.6))
            mix.play(viola, notes, -8, pan, 0.75, attack=2, release=2.5)
    far = Player("violins", rng, layer=2, rank=1, breath=8, vibrato=3, slide=0.16)
    for first in (11, 38):
        cell = melody("D5:1 | A5:3 | G5:1.5 A5:.5 G5:1 | E5:4", first)
        notes = sing(cell, arch(0.45, 0.7, 0.3))
        if bowed:
            desks(mix, own, notes, -8, 0.3, 0.75, attack=0.5, release=2.2)
            continue
        mix.play(far, notes, -8, 0.3, 0.75, attack=0.5, release=2.2)
    return mix.sound(impulse(np.random.default_rng(5), 5.5, dark=0.4))


def speed(seed=43, bowed=True):
    """Motion without haste: long overlapping bows, one a beat, that swell like the sea."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    _, _, *upper = ground()
    bows = [
        Player("cello", rng, layer=2, rank=k, vibrato=3, late=0.03) for k in range(3)
    ]
    violas = Player("violas", rng, layer=1, breath=8, vibrato=2, late=0.04)
    lines = [[] for _ in [*bows, violas]]
    for bar in range(BARS):
        low, high = (next(n for at, b, n in v if at <= 3 * bar < at + b) for v in upper)
        rock = [low, high, low + 12] if bar % 2 == 0 else [high, low + 12, high]
        for k, note in enumerate(rock):
            wave = 0.56 + 0.24 * np.sin(2 * np.pi * (bar + k / 3) / 4 - 1.2)
            loud = float(np.clip(wave + rng.normal(0, 0.03), 0, 1))
            at = (3 * bar + k) * BEAT + rng.normal(0, 0.015)
            bow = [(at, 1.1 * BEAT, note, (loud, 0.75 * loud))]
            for j, one in enumerate(bows):
                if bowed:
                    lean = rng.normal(0.05 if k == 0 else 0, 0.05)
                    beat = (3 * bar + k) * BEAT + rng.normal(0, 0.018)
                    lines[j].append((beat, note, float(np.clip(loud + lean, 0, 1))))
                    continue
                mix.play(one, bow, -8, 0.5 * j - 0.5, 0.45, attack=0.22, release=0.6)
        for k, note in enumerate(
            (high, low + 12)
        ):  # two against the three of the cellos
            at = (3 * bar + 1.5 * k) * BEAT
            if bowed:
                shift, loud = rng.normal(0, 0.02), 0.5 + rng.normal(0, 0.05)
                lines[-1].append((at + shift, note, loud))
                continue
            bow = [(at, 1.5 * BEAT, note, (0.55, 0.35))]
            mix.play(violas, bow, -10, 0.25, 0.6, attack=0.4, release=0.9)
    for j, line in enumerate(lines if bowed else []):
        # One arm that rocks without stopping. Each player begins the circle at another bar.
        first = (4 * j + 2) * len(line) // BARS
        line = line[first:] + [(at + LOOP, *rest) for at, *rest in line[: first + 1]]
        notes = [
            (at, after[0] - at, note, (loud, 0.75 * loud))
            for (at, note, loud), after in pairwise(line)
        ]
        arm = Bowed("cello", rng, 2, breath=2.6, vibrato=3, slide=0.1, slur=0.35)
        how = (-8, 0.5 * j - 0.5, 0.45)
        if j == len(bows):
            arm = Bowed("violas", rng, 1, breath=4, vibrato=2, slide=0.12, slur=0.35)
            how = (-10, 0.25, 0.6)
        mix.play(arm, notes, *how, attack=0.22, release=0.6)
    return mix.sound(impulse(np.random.default_rng(6), 4.4))


def cliff(seed=44):
    """Rock at arm's length: the lowest strings swell slowly and rub against each other."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    held(mix, rng, "bass", 38, 2, -7, 0.4, 0.55, vibrato=2, layer=1)
    parts = [
        ("cello", 2, "D2:6 F2:6 E2:6 C2:6 D2:6 F2:6 G2:6 E2:6", -6, 0.35),
        ("cellos", 1, "-:3 A2:6 C3:6 B2:6 A2:6 A2:6 C3:6 D3:6 -:3", -8, -0.35),
        ("cellos", 1, "-:4 D3:7 -:1 E3:7 -:5 D3:7 -:1 F3:7 -:1 E3:7 -:1", -7, 0.1),
    ]
    for rank, (name, layer, text, gain, pan) in enumerate(parts):
        one = Player(
            name, rng, layer, rank % 2, breath=7, vibrato=3, slide=0.2, late=0.08
        )
        for at, beats, note in melody(text):
            middle, end = (at + 0.55 * beats) * BEAT, (at + 0.95 * beats) * BEAT
            swell = [
                (at * BEAT, middle - at * BEAT, note, (0.25, 0.85)),
                (middle, end - middle, note, (0.85, 0.25)),
            ]
            mix.play(one, swell, gain, pan, 0.5, attack=1.3, release=1.4)
    return mix.sound(impulse(np.random.default_rng(7), 4.2, dark=0.2), low=36)


def whole_theme(seed=45, bowed=True):
    """The theme of the sketch, in time: a cello alone over the drone, then everyone."""
    rng = np.random.default_rng(seed)
    mix = Mix(THEME_SECONDS)
    first = 1  # the first full bar comes after the pickup
    tune = phrases(theme.THEME, first - 1, octave=-1)
    shapes = [
        arch(0.72, 0.85, 0.3),
        arch(0.7, 0.88),
        arch(0.85, 1.0, 0.25),
        arch(0.7, 0.8, 0.2),
    ]
    own = np.random.default_rng(seed + 100)
    how = {"layer": 3, "breath": 5.2, "vibrato": 27, "slide": 0.12}
    lead, arm = Player("cello", rng, **how), Bowed("cello", own, **how)
    for line, shape in zip(tune, shapes, strict=True):
        turned = sing(ornament(line, (first + 3, first + 18)), shape)
        for one, heard in ((lead, not bowed), (arm, bowed)):
            place = mix if heard else Mix(1)
            place.play(one, turned, 0, -0.08, 0.35, attack=0.12, release=0.9)
    up = [(at, beats, note + 12) for at, beats, note in tune[2] + tune[3]]
    for k in range(2):
        violin = Player("violins", rng, 1 + k, k, 6, vibrato=3, slide=0.14)
        notes = sing(up, arch(0.5, 0.8, 0.3))
        where = (-7 - 2 * k, 0.3 * k - 0.45, 0.62)
        (Mix(1) if bowed else mix).play(violin, notes, *where)
        if bowed:
            violin = Bowed("violins", own, 1 + k, k, 6 - k, vibrato=3, slide=0.14)
            mix.play(violin, notes, *where)
    for note in (38, 45):
        for k in range(3):
            cello = Player("cello", rng, layer=2, rank=k, breath=5.5, vibrato=5)
            long = [(rng.uniform(0, 0.3), (48 + first) * BEAT, note, 0.62)]
            mix.play(cello, long, -11, 0.5 * k - 0.5, 0.55, attack=1.2, release=3)
    bass, tenor, alto, soprano = chords(theme.DARK_CHORDS, first)
    parts = [
        ("bass", bass, -5, 0.35, 0.45, 0),
        ("cellos", tenor, -8, 0.4, 0.5, 0),
        ("violas", alto, -6, 0.2, 0.55, 0),
        ("violas", soprano, -7, -0.2, 0.6, 1),
        ("violins", soprano, -12, -0.5, 0.7, 0),
    ]
    for name, line, gain, pan, wet, rank in parts:
        one = Player(
            name, rng, layer=1, rank=rank, breath=7, vibrato=2, slide=0.2, late=0.06
        )
        notes = sing(line, arch(0.35, 0.85, 0.62))
        mix.play(one, notes, gain, pan, wet, attack=1.4, release=2.2)
    x = mix.sound(impulse(np.random.default_rng(3), 5.2))
    fade = round(1.5 * BAR * theme.SR)
    x[-fade:] *= np.cos(np.linspace(0, np.pi / 2, fade, dtype=np.float32))[:, None] ** 2
    return x


LOOPS = {
    "calm": (calm, -24),
    "height": (height, -24),
    "speed": (speed, -25),
    "cliff": (cliff, -25),
}
BOWED = ("calm", "height", "speed")
FIRST = SimpleNamespace(
    LOOPS={
        **LOOPS,
        **{n: (partial(LOOPS[n][0], bowed=False), LOOPS[n][1]) for n in BOWED},
    },
    whole_theme=partial(whole_theme, bowed=False),
)
