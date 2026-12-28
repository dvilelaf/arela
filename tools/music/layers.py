"""The game's music: four loops that fit on top of each other, and the theme that is played once.

Every loop is sixteen bars of the same harmony, so any of them can fade in or out at any moment.
They are written on a circle: bows, tails and room cross the loop point like any other bar line.
"""

import numpy as np
import theme
from pieces import PIANO, arch, choir, sing
from player import Mix, Player, impulse, struck
from theme import BAR, BEAT, chords, melody, midi, ornament, phrases

BARS = 16
LOOP = BARS * BAR
THEME_SECONDS = LOOP + 2 * BAR


def ground():
    """The four voices of the shared harmony over the sixteen bars."""
    return chords(theme.LAYER_CHORDS.strip() + "\n" + theme.LAYER_CHORDS.strip())


def held(mix, rng, name, note, players, gain, wet, loud, vibrato=4, layer=2):
    """An open string that never ends. Every player crosses the loop point at another moment."""
    for k in range(players):
        one = Player(name, rng, layer=layer, rank=k, breath=6, vibrato=vibrato)
        start = LOOP * (k + rng.random()) / players
        pan = -0.6 + 1.2 * (k + 0.5) / players
        mix.play(
            one, [(start, LOOP, note, loud)], gain, pan, wet, attack=0.8, release=0.8
        )


def calm(seed=31):
    """Open strings, two violas that move a step now and then, and a few piano notes."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    held(mix, rng, "cello", 38, 3, -11, 0.5, 0.55)
    held(mix, rng, "cello", 45, 3, -12, 0.55, 0.5)
    _, _, low, high = ground()
    for line, gain, pan in ((low, -9, 0.35), (high, -9, -0.35)):
        viola = Player("violas", rng, layer=1, breath=8, vibrato=2, slide=0.25)
        for half in (0, 24):
            part = [n for n in line if half <= n[0] < half + 24]
            mix.play(
                viola,
                sing(part, arch(0.4, 0.75, 0.5)),
                gain,
                pan,
                0.6,
                attack=2,
                release=2.5,
            )
    few = "3:D4:.36 4:A4:.42 7:G4:.36 28:A4:.3 31:G4:.32 33:E4:.3 41:D5:.26 42:A4:.3"
    for word in few.split():
        beat, note, loud = word.split(":")
        x = struck(PIANO, midi(note), float(loud), rng, clear=2.0)
        mix.add(float(beat) * BEAT + rng.normal(0, 0.02), x, 1, 0.1, 0.45, 0.9)
    return mix.sound(impulse(np.random.default_rng(3), 5.2))


def height(seed=32):
    """Air under the wings: high violins, far voices and a flute that remembers the theme."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    _, _, low, high = ground()
    for k, (line, up) in enumerate(((high, 12), (low, 24), (high, 12))):
        violin = Player(
            "violins", rng, layer=1, rank=k, breath=9, vibrato=2, slide=0.3, late=0.1
        )
        for half in (0, 24):
            part = [(at, b, n + up) for at, b, n in line if half <= at < half + 24]
            shape = arch(0.35, 0.8, 0.6)
            mix.play(
                violin,
                sing(part, shape),
                -9,
                -0.6 + 0.6 * k,
                0.72,
                attack=2.2,
                release=2.8,
            )
    for line in (low, high):
        choir(mix, rng, [n for n in line if n[0] >= 12 and n[0] < 24], -7, 0.8)
        choir(mix, rng, [n for n in line if n[0] >= 36], -7, 0.8)
    flute = Player("flute", rng, layer=1, breath=8, vibrato=10, slide=0.08)
    for first in (11, 38):
        cell = melody("D5:1 | A5:3 | G5:1.5 A5:.5 G5:1 | E5:4", first)
        mix.play(
            flute,
            sing(cell, arch(0.45, 0.7, 0.3)),
            -10,
            0.3,
            0.75,
            attack=0.2,
            release=1.6,
        )
    return mix.sound(impulse(np.random.default_rng(5), 5.5, dark=0.4))


def speed(seed=33):
    """Motion without drums: light bows on every half beat that breathe like a swell, and harp."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    voices = ground()
    bows = [
        Player("cello", rng, layer=2, rank=k, vibrato=0, late=0.012) for k in range(3)
    ]
    for bar in range(BARS):
        now = [next(n for at, b, n in v if at <= 3 * bar < at + b) for v in voices]
        root, fifth, low, high = now
        pattern = [low, high, low + 12, high, low, high]
        for k, note in enumerate(pattern):
            swell = 0.5 + 0.22 * np.sin(2 * np.pi * (bar + k / 6) / 4 - 1.2)
            loud = float(
                np.clip(swell + (0.12 if k == 0 else 0) + rng.normal(0, 0.04), 0, 1)
            )
            for j, bow in enumerate(bows):
                at = (3 * bar + k / 2) * BEAT + rng.normal(0, 0.009)
                how = {"attack": 0.05, "release": 0.16}
                mix.play(bow, [(at, 0.36, note, loud)], -7, -0.5 + 0.5 * j, 0.42, **how)
        ladder = sorted({low, high, low + 12, high + 12, fifth + 24, root + 36})
        for k, note in enumerate(ladder if bar % 4 != 3 else ladder[:3]):
            at = (3 * bar + (0.5 * k if bar % 2 else 1 + 0.25 * k)) * BEAT + rng.normal(
                0, 0.012
            )
            x = struck(["harp"], note, 0.45 + 0.04 * k, rng, 3.6, ring=4, tone=6000)
            mix.add(at, x, -7, -0.4 + 0.16 * k, 0.45, 0.8)
    return mix.sound(impulse(np.random.default_rng(6), 3.8))


def cliff(seed=34):
    """Rock at arm's length: the lowest strings and winds swell slowly and rub against each other."""
    rng = np.random.default_rng(seed)
    mix = Mix(LOOP, loop=True)
    held(mix, rng, "bass", 38, 2, -7, 0.4, 0.55, vibrato=2, layer=1)
    parts = [
        ("bassoon", "D2:6 F2:6 E2:6 C2:6 D2:6 F2:6 G2:6 E2:6", -7, 0.35),
        ("horn", "-:3 A2:6 C3:6 B2:6 A2:6 A2:6 C3:6 D3:6 -:3", -8, -0.35),
        ("cellos", "-:4 D3:7 -:1 E3:7 -:5 D3:7 -:1 F3:7 -:1 E3:7 -:1", -7, 0.1),
    ]
    for name, text, gain, pan in parts:
        one = Player(name, rng, layer=1, breath=7, vibrato=2, slide=0.2, late=0.08)
        for at, beats, note in melody(text):
            swell = [
                (at * BEAT, beats * BEAT * 0.55, note, (0.25, 0.85)),
                ((at + beats * 0.55) * BEAT, beats * BEAT * 0.4, note, (0.85, 0.25)),
            ]
            mix.play(one, swell, gain, pan, 0.5, attack=1.3, release=1.4)
    return mix.sound(impulse(np.random.default_rng(7), 4.2, dark=0.2), low=36)


def whole_theme(seed=35):
    """The theme out of the water: a cello alone, then everyone, and at last the F sharp."""
    rng = np.random.default_rng(seed)
    mix = Mix(THEME_SECONDS)
    first = 1  # the first full bar comes after the pickup
    text = theme.THEME.strip().splitlines()[:3] + theme.BRIGHT.strip().splitlines()[3:]
    tune = phrases("\n".join(text), first - 1, octave=-1)
    shapes = [
        arch(0.72, 0.85, 0.3),
        arch(0.7, 0.88),
        arch(0.85, 1.0, 0.25),
        arch(0.75, 0.85, 0.2),
    ]
    lead = Player("cello", rng, layer=3, breath=5.2, vibrato=27, slide=0.12)
    horn = Player("horn", rng, layer=2, breath=7, vibrato=3, slide=0.07)
    violins = [
        Player("violins", rng, 1 + k, k, 6, vibrato=3, slide=0.14) for k in range(2)
    ]
    for i, (line, shape) in enumerate(zip(tune, shapes, strict=True)):
        turned = ornament(line, (first + 3, first + 18))
        mix.play(lead, sing(turned, shape), 0, -0.08, 0.36, attack=0.09, release=0.9)
        if i >= 2:
            up = [(at, beats, n + 12) for at, beats, n in line]
            mix.play(horn, sing(line, shape), -7, 0.3, 0.6, attack=0.15, release=1)
            for k, violin in enumerate(violins):
                mix.play(violin, sing(up, shape), -7 - 2 * k, -0.5 + 0.3 * k, 0.6)
    for note in (38, 45):
        for k in range(3):
            cello = Player("cello", rng, layer=2, rank=k, breath=5.5, vibrato=5)
            long = [(rng.uniform(0, 0.3), (24 + first) * BEAT, note, 0.6)]
            mix.play(cello, long, -12, -0.5 + 0.5 * k, 0.55, attack=1.2, release=3)
    dark = (
        theme.DARK_CHORDS.strip().splitlines()[:3]
        + theme.BRIGHT_CHORDS.strip().splitlines()[3:]
    )
    names = [
        ("bass", -5, 0.35),
        ("cellos", -8, 0.4),
        ("violas", -6, 0.2),
        ("violas", -7, -0.25),
    ]
    for k, line in enumerate(chords("\n".join(dark), first)):
        name, gain, pan = names[k]
        one = Player(
            name, rng, layer=1, rank=k // 3, breath=7, vibrato=2, slide=0.2, late=0.05
        )
        shape = arch(0.45, 0.9, 0.62)
        mix.play(one, sing(line, shape), gain, pan, 0.55, attack=1.0, release=2.4)
        if k >= 2:
            late = [n for n in line if n[0] >= first + 24]
            choir(mix, rng, late, -9, 0.8, shape=arch(0.35, 0.75, 0.3))
    return mix.sound(impulse(np.random.default_rng(3), 5.0))


# Loudness of each file, so that the calm layer and two more add up to about -20 LUFS.
LOOPS = {
    "calm": (calm, -24),
    "height": (height, -24),
    "speed": (speed, -25),
    "cliff": (cliff, -25),
}
