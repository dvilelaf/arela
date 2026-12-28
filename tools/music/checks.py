"""Loudness, peaks, clicks and spectrum: the checks a finished piece must pass."""

import re
import subprocess

import numpy as np
from PIL import Image
from scipy.ndimage import maximum_filter1d, median_filter, uniform_filter1d
from scipy.signal import butter, resample_poly, sosfilt, spectrogram, welch

SR = 48000


def loudness(x):
    """(integrated LUFS, true peak dBTP) as ffmpeg's ebur128 measures them."""
    log = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-nostats",
            "-f",
            "f32le",
            "-ac",
            "2",
            "-ar",
            str(SR),
            "-i",
            "-",
        ]
        + ["-af", "ebur128=peak=true", "-f", "null", "-"],
        input=x.astype(np.float32).tobytes(),
        capture_output=True,
        check=True,
    ).stderr.decode()
    found = [re.findall(rf"{key}:\s+(-?[\d.]+|-inf)", log)[-1] for key in ("I", "Peak")]
    return float(found[0]), float(found[1])


# K-weighting of ITU-R BS.1770 at 48 kHz: how loud each part of the spectrum seems.
K = np.array(
    [
        [1.53512485958697, -2.69169618940638, 1.19839281085285]
        + [1, -1.69065929318241, 0.73248077421585],
        [1, -2, 1, 1, -1.99004745483398, 0.99007225036621],
    ]
)


def short_term(x, seconds=3):
    """Loudness (LUFS) of three seconds of sound, once a second."""
    power = (sosfilt(K, x, axis=0) ** 2).sum(axis=1)
    per_second = power[: len(x) // SR * SR].reshape(-1, SR).mean(axis=1)
    smooth = np.convolve(per_second, np.ones(seconds) / seconds, "valid")
    return 10 * np.log10(smooth + 1e-12) - 0.691


def balance(wind, music, gains):
    """Music against wind and sea, in LU, while there is music; over 0 the music is louder."""
    under, over = short_term(wind), short_term(music)
    heard = over > -60
    apart = (over - under)[heard]
    return {
        "wind_10_50_90": [
            round(float(v), 1) for v in np.percentile(under, [10, 50, 90])
        ],
        "music_10_50_90": [
            round(float(v), 1) for v in np.percentile(over[heard], [10, 50, 90])
        ],
        "over_wind_10_50_90_max": [
            round(float(v), 1) for v in np.percentile(apart, [10, 50, 90, 100])
        ],
        "silent%": round(100 * float((gains[:, 1:].sum(axis=1) < 0.03).mean())),
        "clicks": round(clicks(music), 1),
    }


# Where the strings live, and where the noise of the wind covers them.
BAND = butter(4, [200, 4000], "bandpass", fs=SR, output="sos")


def in_band(x, seconds=3):
    """Level (dB) between 200 Hz and 4 kHz of three seconds of sound, once a second."""
    power = (sosfilt(BAND, x, axis=0) ** 2).sum(axis=1)
    per_second = power[: len(x) // SR * SR].reshape(-1, SR).mean(axis=1)
    smooth = np.convolve(per_second, np.ones(seconds) / seconds, "valid")
    return 10 * np.log10(smooth + 1e-12)


def true_peak(x):
    return float(np.abs(resample_poly(x, 4, 1, axis=0)).max())


def limit(x, ceiling_db=-1.5):
    """Turns down the few moments above the ceiling, smoothly and before they arrive."""
    ceiling = 10 ** (ceiling_db / 20)
    over = np.abs(resample_poly(x, 4, 1, axis=0)).max(axis=1).reshape(-1, 4).max(axis=1)
    wide = SR // 20
    need = np.minimum(
        1, ceiling / np.maximum(maximum_filter1d(over, 2 * wide + 1), 1e-9)
    )
    return x * uniform_filter1d(need, wide)[:, None].astype(np.float32)


def master(x, lufs=-20.0):
    """To the wanted loudness with a true peak under -1 dBTP."""
    for _ in range(3):
        x = limit(x * 10 ** ((lufs - loudness(x)[0]) / 20))
    return x


def clicks(x):
    """How far the sharpest single-sample edge stands out from the second around it."""
    edge = np.abs(np.diff(x.mean(axis=1), 2))
    blocks = edge[: len(edge) // 256 * 256].reshape(-1, 256)
    peak, usual = blocks.max(axis=1), np.sqrt(np.mean(blocks**2, axis=1))
    around = uniform_filter1d(usual, 187) + 2e-5
    return float((peak / around).max())


def seam(x):
    """The jump at the loop point against the usual sample-to-sample step nearby."""
    joined = np.concatenate([x[-4800:], x[:4800]]).mean(axis=1)
    step = np.abs(np.diff(joined, 2))
    return float(step[4796:4802].max() / (np.percentile(step, 99.5) + 1e-9))


def harshness(x):
    """(share of energy in 2-5 kHz, share over 8 kHz, tallest narrow peak over 1.5 kHz in dB).

    The peak is taken against the loudest part of the spectrum: under about -20 dB nothing whistles.
    """
    f, p = welch(x.mean(axis=1), SR, nperseg=8192)
    whole = p.sum()
    smooth = median_filter(p, 5)
    high = smooth[(f > 1500)].max() / smooth.max()
    ear, top = p[(f > 2000) & (f < 5000)].sum(), p[f > 8000].sum()
    return float(ear / whole), float(top / whole), float(10 * np.log10(high))


def save(x, path):
    """Writes wav (24 bit), flac (16 bit, dithered) or ogg, by the file's ending."""
    how = {
        ".wav": ["-c:a", "pcm_s24le"],
        ".flac": ["-sample_fmt", "s16", "-dither_method", "triangular", "-c:a", "flac"],
        ".ogg": ["-c:a", "libvorbis", "-q:a", "6"],
    }[path.suffix]
    path.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "f32le",
            "-ac",
            "2",
            "-ar",
            str(SR),
            "-i",
            "-",
        ]
        + ["-bitexact", *how, str(path)],
        input=x.astype(np.float32).tobytes(),
        check=True,
    )


def picture(x, path):
    """Spectrogram to be looked at: 40 Hz to 14 kHz, 80 dB, a white tick every ten seconds."""
    path.parent.mkdir(parents=True, exist_ok=True)
    f, _, p = spectrogram(x.mean(axis=1), SR, nperseg=8192, noverlap=8192 - 2400)
    rows = np.searchsorted(f, np.geomspace(14000, 40, 560))
    level = 10 * np.log10(p[rows] + 1e-14)
    shade = np.clip((level - level.max() + 80) / 80, 0, 1)
    shade[-12:, :: SR * 10 // 2400] = 1
    Image.fromarray((255 * shade).astype(np.uint8)).save(path)


def report(x):
    lufs, peak = loudness(x)
    ear, top, tall = harshness(x)
    level = np.sqrt(np.mean(x[: len(x) // SR * SR].reshape(-1, 2 * SR) ** 2, axis=1))
    return {
        "seconds": round(len(x) / SR, 1),
        "lufs": lufs,
        "true_peak": peak,
        "clicks": round(clicks(x), 1),
        "2-5k%": round(100 * ear, 2),
        "8k+%": round(100 * top, 3),
        "high_peak_db": round(tall, 1),
        "level_db_by_5s": [round(float(v)) for v in 20 * np.log10(level[2::5] + 1e-6)],
    }
