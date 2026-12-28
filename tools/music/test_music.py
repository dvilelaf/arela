"""The music tools, tried on made-up recordings: no downloads needed."""

import json
from functools import lru_cache
from itertools import pairwise

import bank
import checks
import layers
import make
import numpy as np
import pieces
import player
import pytest
import recorded
import samples
import strings
import theme
from bowing import Bowed
from player import SR, Mix, Player


@lru_cache
def tone(f, seconds, level=0.1):
    t = np.arange(int(seconds * SR)) / SR
    x = sum(np.sin(2 * np.pi * f * k * t) / k for k in range(1, 5)) * level
    return np.stack([x, x], axis=1).astype(np.float32)


@pytest.fixture
def band(monkeypatch):
    """Every instrument, with a take every three semitones."""
    table, sounds = {}, {}
    for name in samples.FOLDERS:
        table[name] = []
        for midi in range(26, 100, 3):
            file = f"{name}/Mic_{midi}.wav"
            entry = {
                "file": file,
                "midi": midi + 0.1,
                "layer": 1,
                "start": 0,
                "end": 4 * SR,
            }
            table[name].append({**entry, "rms": 0.084, "colour": [-9.0] * 7})
            sounds[file] = midi + 0.1
    monkeypatch.setattr(bank, "index", lambda: table)
    monkeypatch.setattr(
        bank, "audio", lambda f: tone(440 * 2 ** ((sounds[f] - 69) / 12), 4)
    )
    monkeypatch.setattr(player, "_double", {})


def test_names_and_layers_of_the_libraries():
    assert bank.label("susvib_A2_v3_1.wav") == (45, 3)
    assert bank.label("BKCtbss_SusNV_F#0_v1_rr1.wav") == (18, 1)
    assert bank.label("Eb2_mp_g.wav") == (39, 2)
    assert bank.label("Piano_UC-Sus_MicA_A-1_vl2.flac") == (9, 2)
    assert bank.label("vowel_a_bb3.wav")[0] == 58


def test_a_recording_is_measured(tmp_path, monkeypatch):
    monkeypatch.setattr(bank, "ROOT", tmp_path)
    x = np.concatenate([np.zeros((SR // 2, 2), np.float32), tone(446, 2)])
    checks.save(x, tmp_path / "cello/A3_mf_d.wav")
    bank.index.cache_clear()
    entry = bank.index()["cello"][0]
    bank.index.cache_clear()
    assert entry["midi"] == pytest.approx(69 + 12 * np.log2(446 / 440), abs=0.03)
    assert entry["start"] == pytest.approx(SR / 2, abs=SR / 50)
    assert entry["layer"] == 3


def test_theme_is_sixteen_bars_and_keeps_its_three_notes():
    tune = theme.melody(theme.THEME, -1)
    assert [n for _, _, n in tune[:3]] == [theme.midi(n) for n in ("D4", "A4", "G4")]
    assert tune[1][0] == 0  # the leap lands on the first bar line
    assert tune[-1][0] + tune[-1][1] == 48
    assert [n for p in theme.phrases(theme.THEME, -1) for n in p] == tune
    assert theme.BEAT * SR == 51200


@pytest.mark.parametrize("text", [theme.DARK_CHORDS, theme.BRIGHT_CHORDS])
def test_voices_move_little_and_reach_the_end(text):
    for line in theme.chords(text)[1:]:
        assert line[-1][0] + line[-1][1] == 48
        steps = [abs(b[2] - a[2]) for a, b in pairwise(line)]
        assert max(steps) <= 9
        assert np.mean(steps) < 4


def test_a_long_note_stays_in_tune_and_never_drops_out(band):
    mix = Mix(20)
    one = Player("cello", np.random.default_rng(1), vibrato=5)
    mix.play(one, [(0, 18, 57, 0.8)], release=1.5)
    x = mix.dry.mean(axis=1)
    assert bank.pitch(x[5 * SR : 7 * SR], 57) == pytest.approx(220, rel=0.006)
    level = np.sqrt(np.mean(x[SR : 17 * SR].reshape(-1, SR // 5) ** 2, axis=1))
    assert level.min() > 0.25 * level.max()


def test_joined_notes_do_not_smear(band):
    mix = Mix(8)
    one = Player("horn", np.random.default_rng(1), vibrato=0)
    mix.play(one, [(0, 2, 50, 0.8), (2, 2, 57, 0.8)])
    after = mix.dry[int(2.4 * SR) : int(3.4 * SR)].mean(axis=1)
    spectrum = np.abs(np.fft.rfft(after * np.hanning(len(after))))
    assert spectrum[140:155].max() < 0.02 * spectrum[210:230].max()


def test_a_loop_closes_on_itself():
    mix = Mix(2, loop=True)
    mix.add(1.8, tone(220, 0.5) * player.fades(SR // 2, 0.05, 0.05)[:, None])
    x = mix.sound(player.impulse(np.random.default_rng(1), 1.0))
    assert np.abs(x[: SR // 5]).max() > 0.01  # what passed the end is at the start
    assert checks.seam(x) < 1.5


def test_checks_notice_clicks_seams_and_loudness():
    x = tone(220, 10)
    clean = checks.clicks(x)
    broken = x.copy()
    broken[SR * 3] += 0.3
    assert checks.clicks(broken) > 5 * clean
    assert checks.seam(x[: SR * 5]) < 1.5 < checks.seam(x[: SR * 5 + 60])
    loud = checks.master(x * 5)
    lufs, peak = checks.loudness(loud)
    assert lufs == pytest.approx(-20, abs=0.3)
    assert checks.true_peak(checks.limit(x * 20)) < 10 ** (-1 / 20)
    assert peak < -1


def test_all_the_music_can_be_played(band, tmp_path, monkeypatch):
    monkeypatch.setattr(make, "SHOTS", tmp_path / "shots")
    monkeypatch.setattr(make, "ASSETS", tmp_path / "assets")
    monkeypatch.setattr(pieces, "impulse", lambda *a, **k: np.eye(2)[[0, 1]])
    monkeypatch.setattr(layers, "impulse", lambda *a, **k: np.eye(2)[[0, 1]])
    monkeypatch.setattr(strings, "impulse", lambda *a, **k: np.eye(2)[[0, 1]])
    # Only the notes matter here; how one is played has its own tests.
    monkeypatch.setattr(
        Player, "stroke", lambda self, midi, n, *a: np.full((n, 2), 0.01)
    )
    for compose in pieces.ALL.values():
        x = compose()
        assert np.isfinite(x).all()
        assert len(x) / SR > 85
    make.main("game")
    make.main("mixed")
    make.main("first")
    for folder in ("assets/strings", "assets/strings_first", "assets"):
        files = [bank.decode(tmp_path / folder / f"{n}.flac") for n in make.MUSIC]
        assert {len(x) for x in files[:4]} == {round(layers.LOOP * SR)}
    monkeypatch.setattr(make, "GAME", tmp_path / "game")
    make.main("flights")
    dive = bank.decode(tmp_path / "shots/d_signature_dive.wav")
    assert len(dive) == 40 * SR


def test_the_dive_is_silent_and_the_theme_waits_outside(tmp_path):
    for name in make.MUSIC:
        (tone(220, 2) * 32767).astype("<i2").tofile(tmp_path / f"{name}.s16")
    _, sound, gains = make.simulate(make.SIGNATURE, tmp_path, tmp_path)
    music = gains[:, 1:].sum(axis=1)
    fold = 9 * 120
    assert music[fold - 1] > 1
    assert music[fold + 32 : int(16.3 * 120)].max() == 0
    assert gains[17 * 120, 5] == 1
    assert np.abs(sound[round(9.2 * SR) : 16 * SR]).max() < 1e-4
    assert np.abs(sound[17 * SR : 18 * SR]).max() > 1e-3


def test_a_recorded_flight_becomes_keys(tmp_path):
    """A square of rock 100 m high at the origin, and sea around it."""
    relief = np.full((41, 41), -9999, "<f4")
    relief[15:26, 15:26] = 100
    meta = {"width": 41, "height": 41, "cell_m": 10, "east0_m": -200, "north0_m": 200}
    for name in recorded.RELIEF:
        relief.tofile(tmp_path / f"{name}.f32")
        (tmp_path / f"{name}.json").write_text(json.dumps(meta))
    csv = "t,east,north,up,airspeed,load,fold,stroke,mode,step\n"
    csv += "0.0,0,0,130,30,1,0,0.5,0,0\n0.1,110,0,20,31,1,0,0,3,12\n0.2,5,"
    (tmp_path / "telemetry.csv").write_text(csv)
    keys = recorded.keys(tmp_path / "telemetry.csv", tmp_path).split("\n")
    over, beside = (list(map(float, line.split())) for line in keys)
    assert over == [0, 30, 0, 130, 30, 1, 0.5, 0]
    assert beside[4] == 60  # looked for at 0, 4, 10, 25 and 60 m
    assert beside[7] == 2  # floating


def test_loudness_apart():
    """Music 6 dB under the wind is measured so, and silence does not count."""
    wind, music = tone(440, 10), tone(440, 10) / 2
    music[5 * SR :] = 0
    gains = np.array([[0, 1, 0, 0, 0, 0], [0, 0, 0, 0, 0, 0]])
    found = checks.balance(wind, music, gains)
    assert found["over_wind_10_50_90_max"][3] == pytest.approx(-6, abs=0.2)
    assert found["silent%"] == 50


def test_a_bowed_line_keeps_its_notes_and_its_level(band):
    """A slow leap and a step: in tune, and no hole where one note becomes the next."""
    notes = [(0, 2, 50, 0.8), (2, 2, 57, 0.8), (4, 2, 55, 0.8)]
    one = Bowed("cello", np.random.default_rng(2), breath=5, vibrato=5)
    ((start, sound),) = one.line(notes)
    assert abs(start) < 0.12
    x = sound.mean(axis=1)
    for at, _, midi, _ in notes:
        heard = bank.pitch(x[int((at + 0.6) * SR) : int((at + 1.7) * SR)], midi)
        assert abs(1200 * np.log2(heard / 440) - 100 * (midi - 69)) < 15
    level = np.sqrt(
        np.mean(x[SR // 2 : 11 * SR // 2].reshape(-1, SR // 20) ** 2, axis=1)
    )
    assert level.min() > 0.5 * np.median(level)
