"""Players, room and mix: turns written notes into sound with the recordings of `bank`.

A sustained note is never one sample held down. Each player bows or breathes it again from
another take, slides into it, drifts in pitch and adds a vibrato that wakes up late.
"""

import bank
import numpy as np
from scipy.fft import irfft, next_fast_len, rfft
from scipy.ndimage import gaussian_filter1d
from scipy.signal import butter, resample_poly, sosfilt, sosfiltfilt

SR = bank.SR
LEVEL = 0.05  # RMS every recording is brought to before dynamics


def db(x):
    return 10 ** (x / 20)


def wander(n, seconds, rng):
    """Smooth random curve of n samples with unit deviation, changing about every `seconds`."""
    knots = rng.standard_normal(int(n / SR / seconds) + 5)
    at = np.arange(n) / SR / seconds + rng.random()
    smooth = gaussian_filter1d(np.repeat(knots, 16), 9)
    curve = np.interp(at * 16, np.arange(len(smooth)), smooth)
    return (curve * 1.35).astype(np.float32)


def fades(n, attack, release):
    """Raised-cosine envelope; attack and release in seconds."""
    env = np.ones(n, np.float32)
    a = min(int(attack * SR), n // 2)
    r = min(int(release * SR), n // 2)
    if a:
        env[:a] = 0.5 - 0.5 * np.cos(np.pi * np.arange(a) / a)
    if r:
        env[n - r :] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(r) / r)
    return env


def read(x2, start, ratio):
    """Reads `x2` (already at twice SR) from `start` (samples at SR) with a varying speed."""
    at = 2 * (start + np.concatenate([[0.0], np.cumsum(ratio[:-1], dtype=np.float64)]))
    i = np.clip(at.astype(np.int64), 1, len(x2) - 3)
    t = np.clip(at - i, 0, 1).astype(np.float32)[:, None]
    a, b, c, d = x2[i - 1], x2[i], x2[i + 1], x2[i + 2]
    return b + 0.5 * t * (
        c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))
    )


_double = {}


def take(entry):
    """A recording at twice the rate, its slow swells and odd tone colour mostly evened out."""
    if entry["file"] not in _double:
        x = bank.audio(entry["file"])[: entry["end"] + SR // 4]
        power = np.mean(x**2, axis=1)
        level = np.sqrt(gaussian_filter1d(power[:: SR // 100], 25)) + 1e-6
        even = np.clip((entry["rms"] / level) ** 0.6, 0.3, 1.7)
        gain = np.interp(np.arange(len(x)), np.arange(len(even)) * (SR // 100), even)
        x = x * (gain * LEVEL / entry["rms"])[:, None]
        n = next_fast_len(len(x))
        octave = np.log2(np.maximum(np.fft.rfftfreq(n, 1 / SR), 1))
        tone = db(np.interp(octave, np.log2(bank.BANDS), bank.evening(entry)))
        x = irfft(rfft(x, n, axis=0) * tone[:, None], n, axis=0)[: len(x)]
        if len(_double) > 60:
            _double.clear()
        _double[entry["file"]] = resample_poly(x, 2, 1, axis=0).astype(np.float32)
    return _double[entry["file"]]


def prolong(x2, start, end, need):
    """Repeats the steady part of a take, crossfaded, until it lasts `need` samples (at twice SR)."""
    fade, stop = int(0.6 * SR), int(2 * end - 0.5 * SR)
    body = x2[int(2 * start + 0.4 * (stop - 2 * start)) : stop]
    fade = min(fade, len(body) // 3)
    turn = np.sin(np.linspace(0, np.pi / 2, fade, dtype=np.float32))[:, None]
    out = x2[:stop]
    while len(out) < need + 8:
        joint = out[-fade:] * turn[::-1] + body[:fade] * turn
        out = np.concatenate([out[:-fade], joint, body[fade:]])
    return out


def soften(x, loud):
    """Darker when quieter: `loud` is a 0..1 curve, 1 leaves the sound as recorded."""
    sos = butter(1, 900, fs=SR, output="sos")
    dark = sosfilt(sos, x, axis=0).astype(np.float32)
    return dark + (x - dark) * (0.3 + 0.7 * loud)[:, None]


class Player:
    """One player of a sustained instrument.

    rank: which of the nearest takes this player prefers. breath: longest bow or breath in seconds.
    vibrato: depth in cents. slide: seconds spent joining one note to the next.
    """

    def __init__(
        self,
        name,
        rng,
        layer=None,
        rank=0,
        breath=5.0,
        vibrato=14,
        slide=0.09,
        late=0.03,
    ):
        self.takes = bank.index()[name]
        self.rng, self.layer, self.rank, self.breath = rng, layer, rank, breath
        self.vibrato, self.slide, self.late = vibrato, slide, late
        self.rate = rng.uniform(4.7, 5.5)
        self.detune = rng.normal(0, 2.5)

    def stroke(self, midi, n, loud, attack, release, before=None):
        """One bow or breath: n samples of a note, sliding from `before` when joined to it."""
        rng = self.rng
        e = bank.choose(
            self.takes, midi, self.layer, self.rank + int(rng.random() < 0.3)
        )
        t = np.arange(n) / SR
        wake = np.clip((t - 0.35) / 0.9, 0, 1) ** 1.5
        speed = self.rate * (1 + 0.05 * wander(n, 0.8, rng))
        phase = 2 * np.pi * np.cumsum(speed) / SR + rng.uniform(0, 6.28)
        depth = (
            self.vibrato * wake * (0.55 + 0.6 * loud) * (1 + 0.25 * wander(n, 1.1, rng))
        )
        cents = self.detune + 3 * wander(n, 1.4, rng) + depth * np.sin(phase)
        if before is not None and abs(before - midi) <= 7:
            glide = 0.5 + 0.5 * np.cos(np.pi * np.clip(t / (self.slide * 1.3), 0, 1))
            cents += 100 * (before - midi) * glide * 0.8
        ratio = 2 ** ((midi - e["midi"] + cents / 100) / 12)
        x2 = take(e)
        skip = e["start"] + (rng.uniform(0.12, 0.3) * SR if before is not None else 0)
        room = e["end"] - 0.25 * SR - skip - np.sum(ratio)
        if room > 0 and before is not None:
            skip += rng.uniform(0, min(room, 0.6 * SR))
        need = 2 * (skip + np.sum(ratio))
        if need > 2 * e["end"] - 0.4 * SR:
            x2 = prolong(x2, e["start"], e["end"], need)
        out = read(x2, skip, ratio)
        swell = 1 + 0.035 * wander(n, 0.7, rng) + 0.0025 * depth * np.sin(phase + 0.6)
        return out * (fades(n, attack, release) * swell)[:, None]

    def longest(self, midi):
        """Seconds a stroke can last with every take this player may pick."""
        spans = []
        for extra in (0, 1):
            e = bank.choose(self.takes, midi, self.layer, self.rank + extra)
            spans.append((e["end"] - e["start"]) / SR / 2 ** ((midi - e["midi"]) / 12))
        return max(min(min(spans) - 0.9, self.breath), 0.8)

    def line(self, notes, attack=0.25, release=0.5):
        """Plays [(start s, seconds, midi, loudness 0..1 or (from, to))] as one phrase.

        Notes that touch are joined: the old one leaves while the new one arrives. Every note
        opens and gives way a little, as an arm or a breath does. Yields (start s, stereo sound).
        """
        notes = list(notes)
        before = None
        for i, (start, seconds, midi, loud) in enumerate(notes):
            follows = i + 1 < len(notes) and notes[i + 1][0] - (start + seconds) < 0.05
            late = self.rng.normal(0, self.late if before is None else 0.012)
            lo, hi = loud if isinstance(loud, tuple) else (loud, loud)
            pieces = max(int(np.ceil(seconds / self.longest(midi))), 1)
            cuts = np.cumsum([0, *self.rng.uniform(0.8, 1.2, pieces)])
            cuts = cuts / cuts[-1] * seconds
            for k in range(pieces):
                last = k == pieces - 1
                tail = 0.16 if not last else self.slide * 1.2 if follows else release
                n = int((cuts[k + 1] - cuts[k] + tail) * SR)
                ramp = np.linspace(cuts[k], cuts[k + 1], n) / seconds
                curve = np.clip(lo + (hi - lo) * ramp, 0, 1).astype(np.float32)
                first = attack if before is None else (self.slide if k == 0 else 0.14)
                x = self.stroke(midi, n, curve, first, tail, before)
                opening = min(0.6 + seconds, 4.0) * (np.sin(np.pi * ramp**0.8) - 1)
                loudness = -22 * (1 - curve) + opening
                x = soften(x, curve) * db(loudness)[:, None]
                yield start + cuts[k] + (late if k == 0 else 0), x.astype(np.float32)
                before = midi
            before = midi if follows else None


def struck(names, midi, loud, rng, layer=1, ring=None, tone=6000.0, clear=0.0):
    """One plucked or hammered note, ringing `ring` seconds (or as long as it was recorded).

    `names` are the microphones to add. Most of the unevenness between recordings is removed.
    `clear` lifts what is above the body of the sound.
    """
    first = bank.choose(bank.index()[names[0]], midi, layer)
    stem = first["file"].split("Mic")[-1][1:]
    total = 0
    ratio = 2 ** ((midi - first["midi"] + rng.normal(0, 0.012)) / 12)
    seconds = (len(bank.audio(first["file"])) - first["start"]) / SR / ratio - 0.05
    n = int(min(seconds, ring or seconds) * SR)
    for other in names:
        e = first
        if other != names[0]:
            e = next(v for v in bank.index()[other] if v["file"].endswith(stem))
        x2 = resample_poly(bank.audio(e["file"]), 2, 1, axis=0)
        total = total + read(x2, first["start"], np.full(n, ratio)) / len(names)
    total = total * (LEVEL / np.sqrt(np.mean(total[: SR // 2] ** 2))) ** 0.75
    body = sosfilt(butter(1, 700, fs=SR, output="sos"), total, axis=0)
    total = total + clear * (total - body)
    sos = butter(1, tone * 2 ** (1.5 * (loud - 0.5)), fs=SR, output="sos")
    total = (
        sosfilt(sos, total, axis=0) * fades(n, 0.001, min(1.2, 0.3 * n / SR))[:, None]
    )
    return (total * db(-18 * (1 - loud))).astype(np.float32)


def air(n, rng, midi=(62, 69), tuned=0.5):
    """Breath and distance: soft noise that comes in slow swells, faintly tuned to a few notes."""
    out = np.zeros((n, 2), np.float32)
    for c in range(2):
        noise = rng.standard_normal(n)
        band = (
            sosfilt(butter(2, [220, 1100], "band", fs=SR, output="sos"), noise) * 0.35
        )
        for m in midi:
            f = 440 * 2 ** ((m - 69) / 12)
            ring = butter(1, [f * 0.988, f * 1.012], "band", fs=SR, output="sos")
            band += tuned * 5 * sosfilt(ring, noise) * (1 + 0.5 * wander(n, 2.3, rng))
        out[:, c] = band
    swell = np.exp(0.55 * wander(n, 4.5, rng))
    return out * swell[:, None] * 0.05


def impulse(rng, seconds=5.5, dark=0.32, gap=0.028):
    """Our own room: a large stone bay. Dense noise whose bands die away at different speeds."""
    n = int(seconds * 1.1 * SR)
    t = np.arange(n) / SR
    out = np.zeros((n, 2))
    edges = [60, 180, 400, 800, 1600, 3200, 6400, 12000]
    share = [0.75, 1.0, 1.0, 0.85, 0.62, 0.42, dark * 0.8, dark * 0.5]
    for c in range(2):
        noise = rng.standard_normal(n)
        for lo, hi, part in zip([30, *edges], edges, share, strict=False):
            sos = butter(2, [lo, hi], "band", fs=SR, output="sos")
            out[:, c] += sosfiltfilt(sos, noise) * 10 ** (-3 * t / (seconds * part))
        out[:, c] *= 1 - np.exp(-t / 0.045)  # it opens instead of slapping
        for _ in range(9):
            at = int(rng.uniform(0.007, 0.11) * SR)
            out[at, c] += rng.choice([-1, 1]) * 2.2 * np.exp(-at / SR / 0.05)
    out = np.concatenate([np.zeros((int(gap * SR), 2)), out])
    out = out @ np.array([[0.9, 0.44], [0.44, 0.9]])  # wide, but still there in mono
    out = sosfilt(butter(1, 5200, fs=SR, output="sos"), out, axis=0)
    return out / np.sqrt(np.sum(out**2, axis=0))


class Mix:
    """A stereo canvas. With `loop` everything that passes the end comes back at the start."""

    def __init__(self, seconds, loop=False):
        self.n, self.loop = round(seconds * SR), loop
        self.dry = np.zeros((self.n, 2), np.float32)
        self.send = np.zeros((self.n, 2), np.float32)

    def _place(self, where, x, start):
        i = round(start * SR)
        if self.loop:
            while len(x):
                i %= self.n
                part = x[: self.n - i]
                where[i : i + len(part)] += part
                x, i = x[len(part) :], 0
            return
        if i < 0:
            x, i = x[-i:], 0
        x = x[: max(self.n - i, 0)]
        where[i : i + len(x)] += x

    def add(self, start, x, gain=0.0, pan=0.0, wet=0.5, width=0.6):
        """gain in dB; pan -1..1; wet 0..1 is distance; width narrows the recording's own stereo."""
        mid, side = x.mean(axis=1), (x[:, 0] - x[:, 1]) / 2 * width
        angle = (pan + 1) * np.pi / 4
        y = np.stack(
            [mid * np.cos(angle) + side * 0.7, mid * np.sin(angle) - side * 0.7], axis=1
        )
        y = (y * db(gain) * 1.414).astype(np.float32)
        self._place(self.dry, y * np.float32(np.sqrt(1 - wet)), start)
        self._place(self.send, y * np.float32(np.sqrt(wet)), start)

    def play(self, player, notes, gain=0.0, pan=0.0, wet=0.5, width=0.6, **how):
        for start, x in player.line(notes, **how):
            self.add(start, x, gain, pan, wet, width)

    def sound(self, room, low=32.0):
        """Dry plus room. A looped mix is convolved in a circle, so its tail is already inside."""
        n = self.n if self.loop else next_fast_len(self.n + len(room))
        out = np.empty((self.n, 2), np.float32)
        f = np.fft.rfftfreq(n, 1 / SR)
        rumble = 1 / np.sqrt(1 + (low / np.maximum(f, 1e-3)) ** 6)
        for c in range(2):
            ir = np.zeros(n)
            for i in range(0, len(room), n):
                part = room[i : i + n, c]
                ir[: len(part)] += part
            total = rfft(self.dry[:, c], n) + rfft(self.send[:, c], n) * rfft(ir)
            out[:, c] = irfft(total * rumble, n)[: self.n]
        side = np.sqrt(np.mean(out**2, axis=0))
        return out * (side.mean() / side).astype(
            np.float32
        )  # neither ear louder on the whole
