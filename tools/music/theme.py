"""The theme of Arela and its harmony, as text.

Three notes, D A G: a leap that opens and a step that does not arrive. The third of the chord is
held back; the theme only finds it near its end. Everything is in D and in 3/4, 56.25 beats a
minute, so that one beat is exactly 51200 samples.
"""

import re

SR = 48000
BEAT = 51200 / SR  # seconds
BAR = 3 * BEAT
STEPS = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}

# note:beats, "-" is silence. Sixteen bars plus a pickup of one beat.
THEME = """
D4:1 | A4:3 | G4:1.5 A4:.5 G4:1 | E4:4 -:1
D4:1 | A4:2 C5:1 | B4:2 G4:1 | A4:4 -:1
A4:1 | D5:3 | C5:1 B4:1 A4:1 | G4:3 | E4:2
D4:1 | A4:2 G4:1 | F4:2 E4:1 | D4:6
"""
BRIGHT = THEME.replace("F4", "F#4")  # the same theme with the light on

# One chord a bar, four voices from the bass up, written so that each voice moves little.
DARK_CHORDS = """
D2 A2 -  -  | D2 A2 -  -  | D2 A2 -  A4 | D2 A2 -  G4
D2 A2 E3 E4 | D2 G2 D3 G4 | D2 A2 E3 E4 | C2 G2 E3 D4
F2 C3 A3 F4 | E2 C3 G3 E4 | G2 D3 B3 D4 | A1 A2 C4 E4
F2 C3 C4 E4 | G2 D3 B3 D4 | D2 A2 A3 D4 | D2 A2 A3 D4
"""
BRIGHT_CHORDS = """
D2 A3 D4 F#4 | D2 B3 D4 G4 | C3 G3 D4 G4 | C3 G3 C4 E4
A2 G3 C4 E4  | G2 G3 B3 D4 | D2 F#3 A3 D4 | F#2 A3 D4 F#4
G2 B3 D4 G4  | C3 C4 E4 G4 | E2 B3 E4 G4 | A2 A3 D4 E4
B2 A3 D4 F#4 | G2 B3 D4 D4 | D2 A3 D4 F#4 | D2 A3 D4 F#4
"""
# The ground shared by every game layer: eight bars with no third in the home chord.
LAYER_CHORDS = """
D2 A2 D3 A3 | D2 A2 E3 A3 | D2 G2 D3 B3 | D2 A2 E3 A3
C2 G2 E3 G3 | D2 A2 D3 A3 | G2 G2 D3 B3 | A1 A2 E3 A3
"""


def midi(name):
    letter, sharp, octave = re.fullmatch(r"([A-G])(#?)(-?\d)", name).groups()
    return 12 * (int(octave) + 1) + STEPS[letter] + bool(sharp)


def melody(text, first_beat=0.0, octave=0):
    """[(beat, beats, midi)] of a line written as `note:beats`."""
    out, at = [], first_beat
    for word in text.replace("|", " ").split():
        name, beats = word.split(":")
        if name != "-":
            out.append((at, float(beats), midi(name) + 12 * octave))
        at += float(beats)
    return out


def phrases(text, first_beat=0.0, octave=0):
    """The four phrases of a theme, one per line of its text."""
    out, at = [], first_beat
    for row in text.strip().splitlines():
        out.append(melody(row, at, octave))
        at += sum(float(w.split(":")[1]) for w in row.replace("|", " ").split())
    return out


def ornament(line, beats, above=2, short=0.14):
    """A quick turn from the note above on the notes that start at those beats."""
    out = []
    for at, long, note in line:
        if at in beats:
            out.append((at, short, note + above))
            at, long = at + short, long - short
        out.append((at, long, note))
    return out


def chords(text, first_beat=0.0):
    """One line per voice; a voice that keeps its note holds it instead of repeating it."""
    bars = [bar.split() for bar in text.strip().replace("\n", "|").split("|")]
    voices = [[] for _ in bars[0]]
    for i, bar in enumerate(bars):
        for line, name in zip(voices, bar, strict=True):
            if name == "-":
                continue
            at, note = first_beat + 3 * i, midi(name)
            if line and line[-1][2] == note and line[-1][0] + line[-1][1] == at:
                line[-1] = (line[-1][0], line[-1][1] + 3, note)
            else:
                line.append((at, 3.0, note))
    return voices
