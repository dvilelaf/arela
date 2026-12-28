"""flatpak.py <Arela-0.1.0-linux-x86_64.tar.xz> [<Arela-0.1.0.flatpak>]: the single file that installs Arela with
Flatpak. See scripts/flatpak.

The bundle carries the release itself, unpacked, so installing needs no network but the runtime. A bundle cannot
use extra-data (a small bundle that downloads the tar.xz when installed): flatpak fetches extra-data only from a
repository, never from a bundle, and installing one fails with "Extra data missing in detached metadata".
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

APP = "io.github.dvilelaf.Arela"
PLATFORM = "org.freedesktop.Platform//25.08"
SDK = "org.freedesktop.Sdk/x86_64/25.08"
FLATHUB = "https://dl.flathub.org/repo/flathub.flatpakrepo"
LIMIT = 2**31 - 1  # GitHub: each file, under 2 GiB
# --device=all is Vulkan's /dev/dri and the gamepad's /dev/input: flatpak before 1.15.6 (Ubuntu 24.04, Mint 22)
# does not know --device=input, so narrow it to `dri;input` when those old flatpaks no longer matter. x11: the
# game draws with SDL over X11 (its Wayland driver is untested). No network, no home, no D-Bus.
PERMISSIONS = (
    "--share=ipc",
    "--socket=x11",
    "--socket=pulseaudio",
    "--device=all",
)

REPO = Path(__file__).resolve().parents[2]
FILES = REPO / "flatpak"
CACHE = Path.home() / ".cache/arela/flatpak"
# scripts/heavy puts a `flatpak` in front that only lets Blender run: scripts/flatpak names the real one.
FLATPAK = os.environ.get("FLATPAK") or shutil.which("flatpak") or "flatpak"


def run(*cmd):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True)


def fresh(d):
    """An empty folder d, even if an old build left links or read-only files in it."""
    if d.exists():
        for p in sorted(d.rglob("*"), key=lambda p: len(p.parts), reverse=True):
            if p.is_symlink() or not p.is_dir():
                p.unlink()
            else:
                p.rmdir()
        d.rmdir()
    d.mkdir(parents=True)


def build(archive, out):
    """A bundle from the release archive, built in the cache; returns the path of the bundle."""
    archive, out = Path(archive).resolve(), Path(out).resolve()
    body, repo = CACHE / "build", CACHE / "repo"
    fresh(body)
    fresh(repo)
    run(FLATPAK, "build-init", body, APP, PLATFORM, PLATFORM)
    files = body / "files"
    run("tar", "-xJf", archive, "-C", files, "--strip-components=1")
    if not (files / "Arela.sh").is_file():
        sys.exit(
            f"{archive.name}: not the Linux release archive, Arela.sh is not at its top"
        )
    for src, dst in (
        (FILES / "arela.sh", "bin/arela"),
        (FILES / f"{APP}.desktop", f"share/applications/{APP}.desktop"),
        (FILES / f"{APP}.metainfo.xml", f"share/metainfo/{APP}.metainfo.xml"),
        (REPO / "assets/logo/icon.svg", f"share/icons/hicolor/scalable/apps/{APP}.svg"),
    ):
        (files / dst).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, files / dst)
    (files / "bin/arela").chmod(0o755)
    for icon in sorted((FILES / "icons").glob("*.png")):
        dst = files / "share/icons/hicolor" / icon.stem / "apps" / f"{APP}.png"
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(icon, dst)
    run(FLATPAK, "build-finish", body, "--command=arela", f"--sdk={SDK}", *PERMISSIONS)
    run(FLATPAK, "build-export", "--arch=x86_64", repo, body, "stable")
    out.parent.mkdir(parents=True, exist_ok=True)
    run(
        FLATPAK,
        "build-bundle",
        "--arch=x86_64",
        f"--runtime-repo={FLATHUB}",
        repo,
        out,
        APP,
        "stable",
    )
    size = out.stat().st_size
    print(f"{out}: {size:,} bytes ({size / 2**30:.2f} GiB)")
    if size > LIMIT:
        sys.exit(f"{out.name} passes the {LIMIT:,} bytes that GitHub takes in one file")
    return out


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    archive = Path(sys.argv[1])
    out = (
        Path(sys.argv[2])
        if len(sys.argv) > 2
        else archive.with_name(f"Arela-{archive.name.split('-')[1]}.flatpak")
    )
    build(archive, out)
