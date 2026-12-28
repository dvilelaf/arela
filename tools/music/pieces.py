"""The three sketches: the same theme for strings, for piano and air, and for winds, voices and harp."""

import numpy as np
import theme
from player import Mix, Player, air, impulse, struck
from theme import BAR, BEAT, chords, melody, midi, ornament, phrases

PIANO = ["piano_a", "piano_b", "piano_c"]


def rubato(beat, bars=4, depth=0.18):
    """Beat to seconds: every phrase starts a little late, flows and gives way at its end."""
    phrase = 3 * bars
    turn = (beat % phrase) / phrase
    return (beat - depth * np.sin(2 * np.pi * turn) * 1.6) * BEAT


def sing(line, shape, time=lambda beat: beat * BEAT, breathe=0.35):
    """Notes in beats to notes in seconds. `shape(position 0..1)` gives the loudness of the phrase."""
    first, last = line[0][0], line[-1][0] + line[-1][1]
    out = []
    for i, (at, beats, note) in enumerate(line):
        start, end = time(at), time(at + beats)
        alone = i + 1 == len(line) or line[i + 1][0] > at + beats
        curve = tuple(
            float(np.clip(shape((b - first) / (last - first)), 0, 1))
            for b in (at, at + beats)
        )
        out.append((start, end - start - (breathe if alone else 0), note, curve))
    return out


def arch(low, high, top=0.6):
    """Loudness that grows to `top` of the phrase and falls back."""
    return lambda p: low + (high - low) * (np.sin(np.pi * min(p / top, 1) / 2) if p < top else
                                           np.cos(np.pi * (p - top) / (1 - top) / 2))  # fmt: skip


def bowed_drone(
    mix, rng, notes, seconds, players=3, gain=-14.0, loud=(0.35, 0.5), start=0.0
):
    """Solo cellos holding open strings; their bow changes never fall together."""
    for note in notes:
        for k in range(players):
            cello = Player("cello", rng, layer=2 + k % 2, rank=k, breath=5.5, vibrato=5)
            held = [
                (start + rng.uniform(0, 1.8), seconds - 2 * rng.random(), note, loud)
            ]
            mix.play(
                cello, held, gain, rng.uniform(-0.6, 0.6), 0.55, attack=4.0, release=4.5
            )


def strings(seed=11):
    """(a) Low bowed strings over a drone. One long theme, a solo cello, then the others arrive."""
    rng = np.random.default_rng(seed)
    mix = Mix(28 * BAR + 7)
    begin = 5 * 3  # beat where the theme's first full bar starts
    tune = phrases(theme.THEME, begin - 1, octave=-1)
    lead = Player("cello", rng, layer=3, breath=5.2, vibrato=27, slide=0.12)
    bowed_drone(mix, rng, (38, 45), 27 * BAR, loud=(0.62, 0.62), gain=-10)

    shapes = [
        arch(0.55, 0.72, 0.3),
        arch(0.6, 0.8),
        arch(0.75, 1.0, 0.25),
        arch(0.7, 0.8, 0.2),
    ]
    for line, shape in zip(tune, shapes, strict=True):
        turned = ornament(line, (begin + 3, begin + 18))
        mix.play(
            lead,
            sing(turned, shape, rubato),
            0.0,
            -0.08,
            0.34,
            attack=0.22,
            release=0.9,
        )
    # The others join the tune an octave above for the climax, barely louder than the room.
    for k in range(2):
        violin = Player(
            "violins", rng, layer=1 + k, rank=k, breath=6, vibrato=3, slide=0.14
        )
        high = [(at, beats, note + 12) for at, beats, note in tune[2] + tune[3]]
        mix.play(
            violin,
            sing(high, arch(0.5, 0.8, 0.3), rubato),
            -7 - 2 * k,
            -0.45 + 0.3 * k,
            0.62,
        )

    bass, tenor, alto, soprano = chords(theme.DARK_CHORDS, begin)
    parts = [
        ("bass", bass, -5, 0.35, 0.45, 0),
        ("cellos", tenor, -8, 0.4, 0.5, 0),
        ("violas", alto, -6, 0.2, 0.55, 0),
        ("violas", soprano, -7, -0.2, 0.6, 1),
        ("violins", soprano, -12, -0.5, 0.7, 0),
    ]
    for name, line, gain, pan, wet, rank in parts:
        player = Player(
            name, rng, layer=1, rank=rank, breath=7, vibrato=2, slide=0.2, late=0.06
        )
        shape = arch(0.35, 0.85, 0.62)
        mix.play(
            player, sing(line, shape, rubato), gain, pan, wet, attack=1.4, release=2.2
        )

    # Coda: the three notes again, far and high, and they stay open.
    far = melody("D5:1 | A5:3 | G5:1.5 A5:.5 G5:1 | E5:6", begin + 48 + 5)
    for k in range(2):
        violin = Player(
            "violins", rng, layer=1, rank=k, breath=8, vibrato=2, slide=0.16
        )
        mix.play(
            violin,
            sing(far, arch(0.45, 0.7, 0.35), rubato),
            -8,
            0.3 - 0.5 * k,
            0.75,
            release=4.0,
        )
    return mix.sound(impulse(np.random.default_rng(3), 5.2))


FELT = """
2 D4:.42 | 3 A4:.5 D2:.4 A2:.25 | 6 G4:.42 | 7.5 A4:.3 | 8 G4:.33 | 9 E4:.36
17 D4:.4 | 18 A4:.5 D2:.42 E3:.25 | 20 C5:.52 | 21 B4:.45 G2:.38 D3:.27 | 23 G4:.36
24 A4:.4 D2:.36 A2:.22
34 A4:.45 | 35 D5:.6 F2:.46 C3:.32 A3:.33 | 38 C5:.5 E2:.4 G3:.3 | 39 B4:.42 | 40 A4:.4
41 G4:.42 G2:.4 D3:.28 B3:.27 | 44 E4:.36 A1:.38 E3:.24 C4:.24
52 D4:.36 | 53 A4:.46 F2:.4 E3:.26 | 55 G4:.36 | 56 F4:.4 G2:.36 B2:.24 | 58 E4:.33
59 D4:.34 D2:.36 A2:.2
70 D5:.3 | 71 A5:.36 D3:.24 | 74 G5:.3
80 D2:.34 A2:.2 E3:.2 A3:.24 | 80.5 G4:.26
"""


def piano(seed=5):
    """(b) A soft piano close by, breath behind it, and long silences where only the room is left."""
    rng = np.random.default_rng(seed)
    mix = Mix(28 * BAR + 5)
    events = []
    for part in FELT.replace("|", "\n").split("\n"):
        words = part.split()
        for word in words[1:]:
            note, loud = word.split(":")
            events.append((float(words[0]) + 1, midi(note), float(loud)))
    # The pedal changes with every new bass, or the harmonies would pile up into mud.
    basses = sorted({at for at, note, _ in events if note < 50})
    drift = 0.0
    for beat in sorted({e[0] for e in events}):
        drift = 0.7 * drift + rng.normal(0, 0.035)
        pedal = next((at for at in basses if at > beat), 200)
        ring = max((pedal - beat) * BEAT, 0.6) + 0.5
        together = sorted((note, loud) for at, note, loud in events if at == beat)
        for k, (note, loud) in enumerate(together):
            loud *= 0.8 if note < 60 and k + 1 < len(together) else 1.12
            # Hands never land at once: the bass a little before, the tune last.
            spread = (k - len(together) + 1) * rng.uniform(0.022, 0.05)
            x = struck(
                PIANO, note, loud + rng.normal(0, 0.02), rng, ring=ring, clear=2.0
            )
            pan = np.clip((note - 62) / 60, -0.4, 0.4)
            mix.add(rubato(beat, 6, 0.12) + drift + spread, x, 0, pan, 0.2, width=0.9)
    seconds = mix.n / 48000
    breath = air(mix.n, rng, midi=(62, 69, 74), tuned=0.25)
    slow = np.interp(
        np.arange(mix.n) / 48000 / BAR,
        [0, 1.5, 4, 6, 9, 11, 14, 17, 21, 24, 27, seconds / BAR],
        [0, 0.6, 0.9, 0.4, 0.8, 0.45, 0.85, 0.4, 0.9, 0.5, 0.5, 0],
    )
    mix.add(0, breath * slow[:, None].astype(np.float32), -20, 0, 0.45, 1.0)
    # A recorder that is more breath than tone answers from far away, three times.
    for beat, note, beats in ((11, 69, 6), (27, 76, 6), (63, 74, 7), (76, 69, 6)):
        far = Player("tenor_recorder", rng, breath=9, vibrato=6)
        mix.play(
            far, [(beat * BEAT, beats * BEAT, note, (0.15, 0.4))], -14, 0.45, 0.88,
            attack=2.6, release=3.0,
        )  # fmt: skip
    return mix.sound(impulse(np.random.default_rng(8), 4.6, dark=0.25))


def harp_waves(mix, rng, bars, first_bar, gain, loud=0.5):
    """Broken chords that rise and fall like a swell: never the same wave twice."""
    voices = chords(theme.BRIGHT_CHORDS)
    for bar in bars:
        now = [
            next(n for at, b, n in v if at <= max(3 * bar, 0) < at + b) for v in voices
        ]
        ladder = sorted({*now, *[n + 12 for n in now[1:]]})
        size = rng.integers(4, 7)
        shape = [*range(size), *range(size - 2, 0, -1)]
        step = 3 * BEAT / 8
        for k, i in enumerate(shape[: rng.integers(6, 9)]):
            if k and rng.random() < 0.12:
                continue
            at = (first_bar + bar) * BAR + k * step + rng.normal(0, 0.014)
            hit = loud * (0.62 + 0.38 * np.sin(np.pi * k / 7)) + rng.normal(0, 0.04)
            note = ladder[min(i, len(ladder) - 1)]
            x = struck(
                ["harp"], note, float(np.clip(hit, 0.1, 1)), rng, 3.6, ring=5, tone=6000
            )
            mix.add(at, x, gain, np.clip((note - 60) / 45, -0.5, 0.5), 0.42, 0.8)


def choir(mix, rng, line, gain, wet=0.8, singers=4, shape=None):
    """Distant voices without words. They are low men's voices: what lies too high goes down."""
    line = [(at, beats, note - 12 if note > 60 else note) for at, beats, note in line]
    for k in range(singers):
        one = Player(
            "voice", rng, rank=k % 3, breath=6.5, vibrato=7, slide=0.2, late=0.12
        )
        one.detune = rng.normal(0, 7)
        notes = sing(line, shape or arch(0.1, 0.55))
        mix.play(
            one,
            notes,
            gain,
            -0.7 + 1.4 * k / (singers - 1),
            wet,
            0.3,
            attack=1.2,
            release=2,
        )


def winds(seed=23):
    """(c) Horn and low winds, far voices and harp: the same theme in a wider and brighter light."""
    rng = np.random.default_rng(seed)
    mix = Mix(27 * BAR + 6)
    first = 3
    tune = phrases(theme.BRIGHT, 3 * first - 1, octave=-1)
    horn = Player("horn", rng, layer=2, breath=7, vibrato=3, slide=0.07)
    clarinet = Player("clarinet", rng, layer=2, breath=8, vibrato=3, slide=0.06)
    flute = Player("flute", rng, layer=1, breath=8, vibrato=8, slide=0.06)

    harp_waves(mix, rng, range(-3, 0), first, -5, 0.5)
    harp_waves(mix, rng, [b for b in range(16) if b not in (3, 7, 12)], first, -5, 0.62)
    harp_waves(mix, rng, range(14, 16), first + 5, -4, 0.45)

    bass, tenor, alto, soprano = chords(theme.BRIGHT_CHORDS, 3 * first)
    swell = arch(0.4, 0.85, 0.6)
    chorale = [
        ("bassoon", bass, -13, 0.3, 0.5),
        ("bass", bass, -10, 0.4, 0.5),
        ("bass_recorder", tenor, -10, -0.35, 0.55),
        ("clarinet", alto, -13, 0.15, 0.55),
        ("bass_recorder", soprano, -12, -0.1, 0.6),
    ]
    for name, line, gain, pan, wet in chorale:
        one = Player(name, rng, layer=1, breath=7, vibrato=3, slide=0.1, late=0.06)
        mix.play(one, sing(line, swell), gain, pan, wet, attack=0.9, release=1.6)
    for line in (tenor, alto):
        choir(mix, rng, [(at, b, n) for at, b, n in line if at >= 3 * (first + 4)], -8)

    mix.play(
        horn, sing(tune[0], arch(0.6, 0.75)), -4, -0.2, 0.55, attack=0.12, release=0.8
    )
    up = phrases(theme.BRIGHT, 3 * first - 1)
    mix.play(
        clarinet, sing(up[1], arch(0.6, 0.85)), -6, 0.15, 0.42, attack=0.1, release=0.7
    )
    for player, line, gain, pan in ((horn, tune, -3, -0.2), (flute, up, -7, 0.25)):
        mix.play(player, sing(line[2], arch(0.75, 1, 0.3)), gain, pan, 0.5, attack=0.1)
        mix.play(
            player, sing(line[3], arch(0.65, 0.8, 0.2)), gain, pan, 0.5, release=1.4
        )

    # Coda: the leap comes back and this time the G finds its F sharp.
    home = melody("D3:1 | A3:3 | G3:3 | F#3:6", 3 * (first + 16) + 5)
    choir(mix, rng, home, -9, 0.75, singers=5, shape=arch(0.4, 0.75, 0.4))
    mix.play(horn, sing(home, arch(0.4, 0.55)), -8, -0.2, 0.7, attack=0.2, release=2.5)
    for note, gain in ((38, -11), (45, -14), (50, -14)):
        low = Player(
            "bass" if note < 40 else "bassoon", rng, layer=1, breath=8, vibrato=2
        )
        held = [(3 * (first + 16) * BEAT, 6.5 * BAR, note, (0.5, 0.35))]
        mix.play(low, held, gain, 0.2, 0.6, attack=1.0, release=4)
    return mix.sound(impulse(np.random.default_rng(5), 5.0, dark=0.45))


ALL = {"a_strings": strings, "b_piano_air": piano, "c_winds_voices_harp": winds}
