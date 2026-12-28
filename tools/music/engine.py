"""A flight in the running game, as its audio device receives it: recorded, never played.

    uv run python tools/music/engine.py run <folder>       the test Arela.Sound, through scripts/heavy
    uv run python tools/music/engine.py measure <folder>   flight.wav, its picture and its numbers

SDL's own disk driver writes to a file, in real time, what would go to the sound card.
"""

import json
import os
import re
import subprocess
import sys
from pathlib import Path

import checks
import numpy as np
from scipy.ndimage import median_filter
from scipy.signal import resample_poly, stft

SR = checks.SR
REPO = Path(__file__).parents[2]


def run(folder):
    folder.mkdir(parents=True, exist_ok=True)
    engine = (
        Path(os.environ.get("UE_ROOT", Path.home() / "UnrealEngine/5.9")) / "Engine"
    )
    here = {
        "SDL_AUDIO_DRIVER": "disk",
        "SDL_AUDIO_DISK_OUTPUT_FILE": str(folder / "device.raw"),
        "UE-LocalDataCachePath": str(Path.home() / ".cache/arela/ue/ddc"),
    }
    command = [REPO / "scripts/heavy", "12", "ue-sound", "env"]
    command += [f"{k}={v}" for k, v in here.items()]
    command += [
        engine / "Binaries/Linux/UnrealEditor",
        REPO / "unreal/Arela/Arela.uproject",
    ]
    command += ["-game", "-nullrhi", "-unattended", "-nosplash", "-stdout"]
    # A game without a window would be muted as if it were behind another.
    command += ["-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0"]
    command += ["-ExecCmds=Automation RunTests Arela.Sound;Quit"]
    with (folder / "log.txt").open("w") as log:
        subprocess.run(command, stdout=log, stderr=log, check=False)


def tones(x):
    """How much of the sound is notes, in dB over the noise around them, ten times a second."""
    f, _, z = stft(x.mean(axis=1), SR, nperseg=16384, noverlap=16384 - 4800)
    p = np.abs(z[(f > 130) & (f < 900)]) ** 2 + 1e-14
    over = p / median_filter(p, (31, 1))
    return 10 * np.log10(np.sort(over, axis=0)[-6:].mean(axis=0))


def measure(folder):
    log = (folder / "log.txt").read_text(errors="replace")
    for line in re.findall(r"LogAudioMixerSDL.*|.*Test Completed.*|.*Error: .*", log)[
        :20
    ]:
        print(line[:200])
    channels = int(re.search(r"format=F32LE channels=(\d+) freq=48000", log)[1])
    # The front pair; the rest of a surround device stays silent.
    raw = np.fromfile(folder / "device.raw", "<f4").reshape(-1, channels)[:, :2]
    x = raw[np.flatnonzero(np.abs(raw).max(axis=1))[0] :]
    marks = [(n, int(at) / SR) for n, at in re.findall(r"mark (\w+) (\d+)", log)]
    checks.save(x, folder / "flight.wav")
    checks.picture(x, folder / "flight.png")
    print(json.dumps(checks.report(x)))
    note, loud = tones(x), checks.short_term(x, 1)
    for (name, at), (_, end) in zip(
        marks, [*marks[1:], ("", len(x) / SR)], strict=True
    ):
        a, b = int(at * 10), int(end * 10)
        inside = loud[int(at) : max(int(end), int(at) + 1)]
        print(
            f"{name:8s} {at:6.1f} s  {np.median(inside):6.1f} LUFS  notes {np.median(note[a:b]):5.1f} dB"
        )
    edge = np.abs(resample_poly(x, 2, 1, axis=0)).max()
    print("peak dBFS", round(float(20 * np.log10(edge)), 1), "clicks", checks.clicks(x))


if __name__ == "__main__":
    {"run": run, "measure": measure}[sys.argv[1]](Path(sys.argv[2]).resolve())
