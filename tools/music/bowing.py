"""Bowed lines played as one gesture: the arm and the hand go on while the notes change.

`Player` starts every note again: its level gives way, its vibrato falls asleep, and pitch slides
under a crossfade. Here pitch, vibrato and level are single curves over the whole phrase, and the
recordings only lend them their tone. Notes are slurred while the bow lasts; at a bow change the
other direction of the bow takes over, close to its real attack.
"""

import numpy as np
from player import LEVEL, SR, Player, db, fades, prolong, read, soften, take, wander
from scipy.ndimage import gaussian_filter1d

STEP = SR // 200  # samples between the points in which the slow curves are drawn


class Bowed(Player):
    """slur: how likely a note joins the one before in the same bow. slide: seconds of a wide shift."""

    def __init__(self, *args, slur=0.6, **how):
        super().__init__(*args, **how)
        self.slur, self.down, self.recent = slur, True, []
        self.solo = any("_g." in e["file"] for e in self.takes)  # both ways of the bow

    def pick(self, midi):
        """A near recording that was not just heard, in the direction of the bow if it has one."""
        layers = sorted({e["layer"] for e in self.takes})
        layer = min(layers, key=lambda v: abs(v - (self.layer or 1)))
        if self.solo:
            near = [e for e in self.takes if e["layer"] == layer]
        else:  # a section, with one recording per note: the other strength is another take
            near = self.takes
        closest = min(abs(e["midi"] - midi) for e in near)
        near = [e for e in near if abs(e["midi"] - midi) < closest + 3.2]
        away = "_g." if self.down else "_d."

        def cost(e):
            far = 0.5 * abs(e["midi"] - midi) + 3 * (away in e["file"])
            heard = 4 * (e["file"] in self.recent[-1:]) + 2 * (e["file"] in self.recent)
            return far + heard + self.rng.random()

        e = min(near, key=cost)
        self.recent = [*self.recent[-2:], e["file"]]
        return e

    def bows(self, notes):
        """[(start, end, midi, change)]: pieces of one recording; change is start, slur or bow."""
        out, spent = [], 0.0
        for i, (start, seconds, midi, _) in enumerate(notes):
            joined = i > 0 and start - sum(notes[i - 1][:2]) < 0.05
            if not joined:
                change, spent = "start", 0.0
            else:
                fits = spent + seconds < 1.15 * self.breath
                change = "slur" if fits and self.rng.random() < self.slur else "bow"
            longest = self.longest(midi)
            count = max(int(np.ceil(seconds / longest)), 1)
            cuts = np.cumsum([0, *self.rng.uniform(0.75, 1.25, count)])
            cuts = start + cuts / cuts[-1] * seconds
            for k in range(count):
                kind = change if k == 0 else "bow"
                spent = cuts[k + 1] - cuts[k] + (spent if kind == "slur" else 0)
                out.append((cuts[k], cuts[k + 1], midi, kind))
        return out

    def line(self, notes, attack=0.25, release=0.5):
        phrase = []
        for note in notes:
            if phrase and note[0] - sum(phrase[-1][:2]) > 0.05:
                yield self.phrase(phrase, attack, release)
                phrase = []
            phrase.append(note)
        yield self.phrase(phrase, attack, release)

    def phrase(self, notes, attack, release):
        """(start s, stereo sound) of notes that touch each other."""
        rng = self.rng
        zero = notes[0][0]
        n = int((sum(notes[-1][:2]) - zero + release) * SR)
        t = np.arange(0, n + STEP, STEP) / SR
        pitch = np.full(len(t), float(notes[0][2]))
        level = np.full(
            len(t), -3.5 if self.solo else -0.5
        )  # as loud as Player on the whole
        wake = np.zeros(len(t))
        curve = np.interp(
            t,
            [s for a, b, _, _ in notes for s in (a - zero, a + 0.98 * b - zero)],
            [v for *_, loud in notes for v in np.broadcast_to(loud, 2)],
        )
        curve = np.clip(gaussian_filter1d(curve, 0.05 * SR / STEP), 0, 1)

        joints, pieces = [], self.bows(notes)
        for i, (a, b, midi, change) in enumerate(pieces):
            a, b = a - zero, b - zero
            half = min(0.06 if change == "slur" else 0.045, 0.3 * (b - a))
            if change == "start":
                joints.append((0.0, 0.0))
                rest = np.clip((t - a - 0.25) / 0.7, 0, 1) ** 1.5
            else:
                leap = midi - pieces[i - 1][2]
                a += rng.normal(0, 0.01)
                glide = 0.05 + 0.006 * abs(leap)
                if change == "slur" and 3 <= abs(leap) <= 9 and rng.random() < 0.6:
                    glide = self.slide * rng.uniform(1.0, 1.6)  # a shift that is heard
                glide = min(glide, 0.5 * (b - a))
                # The finger leaves early and arrives with the beat.
                shift = np.clip((t - (a - 0.75 * glide)) / glide, 0, 1)
                pitch += leap * (0.5 - 0.5 * np.cos(np.pi * shift))
                joints.append((a - 0.25 * glide, half))
                dip = (
                    rng.uniform(1.0, 2.0) if change == "bow" else rng.uniform(0.0, 0.5)
                )
                level -= dip * np.exp(-(((t - a) / 0.05) ** 2))
                rest = np.clip(0.45 + (t - a) / 0.6, 0.45, 1)
            # The bow leans a little on the middle of a long note, and no two weigh the same.
            inside = np.clip((t - a) / (b - a), 0, 1)
            level += min(b - a, 3) * 0.45 * (np.sin(np.pi * inside**0.8))
            level += rng.normal(0, 0.45) * ((t >= a) & (t < b))
            asleep = 0.25 if b - a < 0.4 else 1.0
            wake = np.where(t >= a, rest * asleep, wake)
        level = gaussian_filter1d(level, 0.025 * SR / STEP)
        wake = gaussian_filter1d(wake, 0.04 * SR / STEP)

        slow = max(len(t) * STEP, 1)
        speed = self.rate * (1 + 0.05 * wander(slow, 0.8, rng)[::STEP][: len(t)])
        beat = 2 * np.pi * np.cumsum(speed) * STEP / SR + rng.uniform(0, 6.28)
        deep = 1 + 0.25 * wander(slow, 1.1, rng)[::STEP][: len(t)]
        depth = self.vibrato * wake * (0.55 + 0.6 * curve) * deep
        cents = self.detune + 3 * wander(slow, 1.4, rng)[::STEP][: len(t)]
        pitch = pitch + (cents + depth * np.sin(beat)) / 100
        level += 0.022 * depth * np.sin(beat + 0.6)
        level += 0.3 * wander(slow, 0.7, rng)[::STEP][: len(t)]

        at = np.arange(n) / SR
        out = np.zeros((n, 2), np.float32)
        for i, (_, b, midi, change) in enumerate(pieces):
            if change == "bow":
                self.down = not self.down
            elif change == "start":
                self.down = True
            centre, half = joints[i]
            last = i + 1 == len(pieces)
            stop, tail = (n / SR, 0.0) if last else joints[i + 1]
            lo = max(int((centre - half) * SR), 0)
            hi = min(int((stop + tail) * SR), n)
            e = self.pick(midi)
            own = np.interp(at[lo:hi], t, pitch)
            ratio = 2 ** ((own - e["midi"]) / 12)
            skip = e["start"]
            spare = (e["end"] - e["start"]) / SR - 0.3 - np.sum(ratio) / SR
            if change == "slur":  # no new attack: the string already sounds
                skip += min(0.3 + max(rng.uniform(0, 1) * (spare - 0.3), 0), 1.6) * SR
            elif change == "bow":
                skip += min(rng.uniform(0.12, 0.22), max(spare, 0)) * SR
            x2, need = take(e), 2 * (skip + np.sum(ratio))
            if need > 2 * e["end"] - 0.4 * SR:
                x2 = prolong(x2, e["start"], e["end"], need)
            x = read(x2, skip, ratio)
            # Equal power: two different recordings do not add up like one.
            for width, end in (
                (2 * half, slice(None)),
                (2 * tail, slice(None, None, -1)),
            ):
                m = min(int(width * SR), len(x))
                if m > 1:
                    turn = np.sin(np.linspace(0, np.pi / 2, m, dtype=np.float32))
                    x[end][:m] *= turn[:, None]
            out[lo:hi] += x
        # What the recordings still swell and sag by themselves, most of it, is taken away.
        power = gaussian_filter1d(np.mean(out**2, axis=1)[::STEP], 0.03 * SR / STEP)
        even = np.clip((LEVEL / np.sqrt(power + 1e-9)) ** 0.7, 0.5, 2.0)
        out *= np.interp(np.arange(n), np.arange(len(even)) * STEP, even)[:, None]
        loud = np.interp(at, t, curve).astype(np.float32)
        out = (
            soften(out, loud) * db(np.interp(at, t, level - 22 * (1 - curve)))[:, None]
        )
        out *= fades(n, attack, release)[:, None]
        return zero + max(rng.normal(0, self.late), -0.1), out.astype(np.float32)
