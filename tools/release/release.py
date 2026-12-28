"""release.py <new folder> <package of Linux | finished file>...: what a player downloads, and SHA256SUMS.
See scripts/release.

Out go the debug files, the saved data and what the game does not read, and the paths of this computer that the
engine leaves in its programs become others of the same length."""

import getpass
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
LIMIT = 2**31 - 1  # GitHub: each file, under 2 GiB
OUT = re.compile(
    r"Manifest_\w+\.txt$|\.(debug|sym|pdb)$|/Saved/|/libVkLayer_|/VkLayer_|/Extras/GPUDumpViewer/|CrashReportClient"
)
TEXTS = ("README.md", "README.gl.md", "README.es.md", "CHANGELOG.md")
TEXTS += ("LICENSE", "LICENSE-ASSETS.md", "NOTICES.md")
PUBLIC = "https://github.com/dvilelaf/arela"


def version():
    ini = (REPO / "unreal/Arela/Config/DefaultGame.ini").read_text()
    return re.search(r"^ProjectVersion=(\S+)", ini, re.MULTILINE)[1]


def private():
    """Paths that say whose computer it was -> the same without the name, and as long."""
    user = getpass.getuser()
    other = ("build" * len(user))[: len(user)]
    paths = [f"{start}/{user}" for start in ("/home", "/media")]
    pairs = [(p, p.removesuffix(user) + other) for p in paths]
    return [
        (a.encode(c), b.encode(c)) for a, b in pairs for c in ("utf-8", "utf-16-le")
    ]


def ground(derived):
    """What the game takes from Content/Derived. It walks on the *_footing rasters if they are not older than their
    ground: the dates are looked at here, once, for the unpacking may change them."""
    unread = [derived / "strip/tiles/heights.f32"]
    pairs = [(derived / "strip/tiles/footing.u16", unread[0])]
    unread += [
        f for f in derived.glob("*_coastdist.*") if not f.name.startswith("coast_16m")
    ]
    moves = []
    for footing in derived.glob("*_footing.f32"):
        name = str(footing).removesuffix("_footing.f32")
        detail = Path(name + "_detail.f32")
        pairs.append((footing, detail))
        moves.append((footing, Path(name + ".f32")))
        unread += [detail, detail.with_suffix(".json"), footing.with_suffix(".json")]
    for footing, source in pairs:
        if footing.stat().st_mtime < source.stat().st_mtime:
            sys.exit(f"{footing} is older than {source.name}: tools/rock/finish.py")
    for f in unread:
        f.unlink()
    for footing, plain in moves:
        footing.replace(plain)


def unwanted(name):
    return OUT.search(f"/{name.as_posix()}")


def inside(text):
    """A text as it goes in the package: without pictures, trailer or notes, and what is not there, in the public
    repository. The same as in windows/prepare.ps1."""
    text = re.sub(
        r"(?m)^(<!--|\[?!\[|https://github\.com/user-attachments).*\n", "", text
    )
    text = text.replace("](../../releases)", f"]({PUBLIC}/releases)")
    text = text.replace("](docs/", f"]({PUBLIC}/blob/main/docs/")
    return re.sub(r"\n{3,}", "\n\n", text).lstrip("\n")


def link(f, to):
    try:
        os.link(f, to)
    except OSError:
        shutil.copy2(f, to)


def finished(f, out):
    """A file made elsewhere: the installer and the portable of Windows, the Flatpak."""
    if not f.name.startswith((f"Arela-{version()}-", f"Arela-{version()}.")):
        sys.exit(f"{f.name}: not of version {version()}")
    if f.stat().st_size > LIMIT:
        sys.exit(f"{f.name}: {f.stat().st_size} bytes, too big for GitHub")
    link(f, out / f.name)
    return out / f.name


def prepare(package, to):
    """A clean copy of the package. Hard links where nothing changes."""
    for f in sorted(package.rglob("*")):
        name = f.relative_to(package)
        if f.is_dir() or unwanted(name):
            continue
        (to / name).parent.mkdir(parents=True, exist_ok=True)
        link(f, to / name)
    ground(to / "Arela/Content/Derived")
    for name in TEXTS:
        text = (REPO / name).read_text(encoding="utf-8")
        (to / name).write_text(inside(text), encoding="utf-8")
    shutil.copytree(REPO / "licenses", to / "licenses")
    shutil.copy2(
        REPO / "unreal/Arela/Content/Fonts/OFL.txt", to / "licenses/OFL-1.1-font.txt"
    )
    shutil.copy2(REPO / "tools/release/add-to-menu.sh", to)
    shutil.copy2(REPO / "assets/logo/icon.svg", to / "arela.svg")
    for f in to.rglob("*"):
        if f.is_file():
            clean(f)


def clean(f):
    data = f.read_bytes()
    new = data
    for a, b in private():
        new = new.replace(a, b)
    if new != data:
        print(f"paths of this computer taken out of {f.name}")
        mode = f.stat().st_mode
        f.unlink()  # not in the package, that shares it
        f.write_bytes(new)
        f.chmod(mode)


def note(stem, end):
    """What part 1 says for whoever has only that one."""
    other = f"{stem}-part2of2{end}"
    return f"""Arela needs its two files, extracted in the SAME folder. If it does not start, {other} is missing.
Arela precisa os seus dous ficheiros, extraídos no MESMO cartafol. Se non arranca, falta {other}.
Arela necesita sus dos ficheros, extraídos en la MISMA carpeta. Si no arranca, falta {other}.
"""


def pack(folder, files, to):
    names = [str(f.relative_to(folder.parent)) for f in files]
    tar = ["tar", "-C", str(folder.parent), "--owner=0", "--group=0", "--numeric-owner"]
    tar += ["--hard-dereference", "--null", "-T", "-", "-c"]
    with to.open("wb") as out:
        first = subprocess.Popen(tar, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        xz = subprocess.Popen(["xz", "-6", "-T4", "-c"], stdin=first.stdout, stdout=out)
        first.stdout.close()
        first.stdin.write("\0".join(names).encode())
        first.stdin.close()
        if first.wait() or xz.wait():
            sys.exit(f"{to.name}: tar or xz failed")


def archives(folder, stem, end):
    """One file, or two that unpack into the same folder if GitHub does not take it."""
    files = sorted(f for f in folder.rglob("*") if f.is_file())
    whole = folder.parent / (stem + end)
    pack(folder, files, whole)
    if whole.stat().st_size <= LIMIT:
        return [whole]
    print(f"{whole.name}: {whole.stat().st_size} bytes, too big: in two parts")
    whole.unlink()
    files.append(folder / "LEEME-README-part2.txt")
    files[-1].write_text(note(stem, end), encoding="utf-8-sig", newline="\r\n")
    out = []
    for part, paks in ((1, False), (2, True)):
        out.append(folder.parent / f"{stem}-part{part}of2{end}")
        pack(folder, [f for f in files if (f.parent.name == "Paks") == paks], out[-1])
        if out[-1].stat().st_size > LIMIT:
            sys.exit(f"{out[-1].name} does not fit either")
    return out


def main(out, *packages):
    out = Path(out)
    out.mkdir(parents=True)
    made = []
    for package in map(Path, packages):
        if package.is_file():
            made.append(finished(package, out))
            continue
        if not (package / "Arela.sh").exists():
            sys.exit(
                f"{package}: not a package of Linux. Windows: tools/release/windows"
            )
        name = f"Arela-{version()}"
        folder = out / "linux" / name
        prepare(package, folder)
        for f in archives(folder, f"{name}-linux-x86_64", ".tar.xz"):
            made.append(f.replace(out / f.name))
    with (out / "SHA256SUMS").open("w") as sums:
        for f in made:
            with f.open("rb") as data:
                sums.write(
                    f"{hashlib.file_digest(data, 'sha256').hexdigest()}  {f.name}\n"
                )
            print(f"{f.stat().st_size:>12,} bytes  {f.name}")


if __name__ == "__main__":
    main(*sys.argv[1:])
