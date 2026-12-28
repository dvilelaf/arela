"""Download the CC0 recordings the music is played with (about 1 GB, pinned commits).

    uv run python tools/music/samples.py

Only audio files, into ~/.cache/arela/data/music/<name>/. Already present files are kept.
"""

import json
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path.home() / ".cache/arela/data/music"
VSCO = ("sgossner/VSCO-2-CE", "440300901dfe9275fd84e0b7763af1f8443ae62e")
VCSL = ("sgossner/VCSL", "2a79b53be5a3b8d273bdc9491a6dc3e129cf3dd1")
KARORYFER_CELLO = (
    "sfzinstruments/karoryfer-bigcat.cello",
    "6fd75fbfc1dbb3109bf26220ba1adea46188a18b",
)
VOICE = (
    "sfzinstruments/legato_vocal_tutorial",
    "fac6461ee4c7f498b23246eced644616fa58d2ec",
)
OSIRIS = ("sfzinstruments/Osiris_Piano", "18c6afccb60cff458edbf7c394571783e074e1e9")
RECORDER = "Aerophones/Edge-blown Aerophones/Baroque"

FOLDERS = {  # local name: (repository, folder in it)
    "cello": (KARORYFER_CELLO, "Samples/sus"),
    "cellos": (VSCO, "Strings/Cello Section/susvib"),
    "violas": (VSCO, "Strings/Viola Section/susvib"),
    "violins": (VSCO, "Strings/Violin Section/susVib"),
    "bass": (VSCO, "Strings/Solo Contrabass/SusNV"),
    "flute": (VSCO, "Woodwinds/Flute/susNV"),
    "clarinet": (VSCO, "Woodwinds/Clarinet/susLong"),
    "bassoon": (VSCO, "Woodwinds/Bassoon/sus"),
    "horn": (VSCO, "Brass/F Horn/sus"),
    "harp": (VCSL, "Chordophones/Composite Chordophones/Concert Harp"),
    "bass_recorder": (VCSL, f"{RECORDER} Bass Recorder/Sustain"),
    "tenor_recorder": (VCSL, f"{RECORDER} Tenor Recorder/Sustain"),
    "voice": (VOICE, "Samples/vowel_sustain/a"),
    "piano_a": (OSIRIS, "UC-Sus/A"),
    "piano_b": (OSIRIS, "UC-Sus/B"),
    "piano_c": (OSIRIS, "UC-Sus/C"),
}


def listing(repo, commit):
    with urllib.request.urlopen(
        f"https://api.github.com/repos/{repo}/git/trees/{commit}?recursive=1"
    ) as reply:
        return [(x["path"], x.get("size", 0)) for x in json.load(reply)["tree"]]


def fetch(job):
    url, target, size = job
    if target.exists() and target.stat().st_size == size:
        return
    part = target.with_suffix(".part")
    urllib.request.urlretrieve(url, part)
    if part.stat().st_size != size:
        raise OSError(f"incomplete download: {url}")
    part.rename(target)


def main():
    trees, jobs = {}, []
    for name, (source, folder) in FOLDERS.items():
        repo, commit = source
        if source not in trees:
            trees[source] = listing(repo, commit)
        (ROOT / name).mkdir(parents=True, exist_ok=True)
        for path, size in trees[source]:
            if Path(path).parent.as_posix() == folder and path.endswith(
                (".wav", ".flac")
            ):
                url = f"https://raw.githubusercontent.com/{repo}/{commit}/{urllib.parse.quote(path)}"
                jobs.append((url, ROOT / name / Path(path).name, size))
    print(f"{len(jobs)} files, {sum(j[2] for j in jobs) / 1e6:.0f} MB")
    with ThreadPoolExecutor(8) as pool:
        list(pool.map(fetch, jobs))


if __name__ == "__main__":
    main()
