import getpass
import os
import re
import subprocess
import tarfile
from pathlib import Path, PureWindowsPath

import pytest
import release


def write(path, data=b"x", when=1000):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    os.utime(path, (when, when))


@pytest.fixture
def package(tmp_path):
    root = tmp_path / "Linux"
    write(root / "Arela.sh")
    write(
        root / "Arela/Binaries/Linux/Arela",
        b"\x7fELF " + f"/home/{getpass.getuser()}/engine".encode(),
    )
    for name in ("Arela.debug", "Arela.sym"):
        write(root / "Arela/Binaries/Linux" / name)
    write(root / "Manifest_UFSFiles_Linux.txt")
    write(root / "Arela/Saved/Logs/Arela.log")
    write(root / "Arela/Content/Paks/Arela-Linux.ucas", b"rocks")
    derived = root / "Arela/Content/Derived"
    for name in ("limo_1m", "limo_1m_detail", "limo_1m_footing", "limo_1m_coastdist"):
        write(derived / f"{name}.f32", name.encode())
        write(derived / f"{name}.json", b"{}")
    for name in ("coast_16m", "coast_16m_coastdist"):
        write(derived / f"{name}.f32")
        write(derived / f"{name}.json")
    write(derived / "strip/tiles/heights.f32")
    write(derived / "strip/tiles/footing.u16", when=2000)
    return root


@pytest.fixture(autouse=True)
def texts(tmp_path, monkeypatch):
    monkeypatch.setattr(release, "version", lambda: "0.1.0")


def names(archive):
    with tarfile.open(archive) as tar:
        return {n.removeprefix("Arela-0.1.0/") for n in tar.getnames()}


def test_a_player_gets_the_game_and_nothing_of_this_computer(package, tmp_path):
    out = tmp_path / "out"
    release.main(out, package)
    got = names(out / "Arela-0.1.0-linux-x86_64.tar.xz")
    assert {"Arela.sh", "LICENSE", "NOTICES.md", "add-to-menu.sh"} <= got
    assert not [n for n in got if "Saved" in n or "debug" in n or "Manifest" in n]
    user = getpass.getuser().encode()
    program = out / "linux/Arela-0.1.0/Arela/Binaries/Linux/Arela"
    before = package / "Arela/Binaries/Linux/Arela"
    assert user not in program.read_bytes() and user in before.read_bytes()
    assert program.stat().st_size == before.stat().st_size
    done = subprocess.run(["sha256sum", "-c", "SHA256SUMS"], cwd=out, check=False)
    assert done.returncode == 0


@pytest.mark.parametrize(
    ("name", "out"),
    [
        (r"Arela\Saved\Logs\Arela.log", True),
        (r"Arela\Binaries\Win64\Arela-Win64-Shipping.pdb", True),
        (
            r"Engine\Binaries\ThirdParty\Vulkan\Win64\VkLayer_khronos_validation.dll",
            True,
        ),
        (
            r"Engine\Binaries\ThirdParty\Vulkan\Win64\VkLayer_khronos_validation.json",
            True,
        ),
        (r"Manifest_UFSFiles_Win64.txt", True),
        (r"Arela\Binaries\Win64\Arela-Win64-Shipping.exe", False),
        (r"Engine\Extras\Redist\en-us\vc_redist.x64.exe", False),
    ],
)
def test_the_same_stays_out_on_windows(name, out):
    assert bool(release.unwanted(PureWindowsPath(name))) == out


def test_the_ground_it_walks_on_does_not_depend_on_the_dates(package, tmp_path):
    release.main(tmp_path / "out", package)
    derived = tmp_path / "out/linux/Arela-0.1.0/Arela/Content/Derived"
    assert (derived / "limo_1m.f32").read_bytes() == b"limo_1m_footing"
    left = {str(f.relative_to(derived)) for f in derived.rglob("*") if f.is_file()}
    assert left == {
        "limo_1m.f32",
        "limo_1m.json",
        "coast_16m.f32",
        "coast_16m.json",
        "coast_16m_coastdist.f32",
        "coast_16m_coastdist.json",
        "strip/tiles/footing.u16",
    }


def test_the_texts_inside_stand_alone(package, tmp_path):
    release.main(tmp_path / "out", package)
    folder = tmp_path / "out/linux/Arela-0.1.0"
    texts = sorted(folder.glob("*.md"))
    assert "README.gl.md" in [f.name for f in texts]
    for f in texts:
        text = f.read_text(encoding="utf-8")
        assert text.startswith("# ") and "\n\n\n" not in text
        assert "<!--" not in text and "![" not in text
        for to in re.findall(r"\]\(([^)]+)\)", text):
            assert to.startswith("https://") or (folder / to).is_file(), (f.name, to)


def test_an_old_footing_stops_the_release(package, tmp_path):
    os.utime(package / "Arela/Content/Derived/strip/tiles/heights.f32", (3000, 3000))
    with pytest.raises(SystemExit, match="older"):
        release.main(tmp_path / "out", package)


def test_too_big_for_one_file_it_goes_in_two_for_the_same_folder(
    package, tmp_path, monkeypatch
):
    pack = release.pack
    whole = "Arela-0.1.0-linux-x86_64.tar.xz"

    def heavy(folder, files, to):
        pack(folder, files, to)
        if to.name == whole:
            os.truncate(to, release.LIMIT + 1)

    monkeypatch.setattr(release, "pack", heavy)
    out = tmp_path / "out"
    release.main(out, package)
    one, two = (out / f"Arela-0.1.0-linux-x86_64-part{i}of2.tar.xz" for i in (1, 2))
    assert names(two) == {"Arela/Content/Paks/Arela-Linux.ucas"}
    assert {"Arela.sh", "LEEME-README-part2.txt"} <= names(one)
    said = out / "linux/Arela-0.1.0/LEEME-README-part2.txt"
    assert two.name in said.read_text(encoding="utf-8-sig")
    assert not names(one) & names(two)
    assert not (out / whole).exists()


def test_finished_files_are_summed_as_they_are(tmp_path):
    names = ["Arela-0.1.0-windows-setup.exe", "Arela-0.1.0-windows-x64-portable.7z"]
    names.append("Arela-0.1.0.flatpak")
    for name in names:
        write(tmp_path / name, name.encode())
    out = tmp_path / "out"
    release.main(out, *(tmp_path / name for name in names))
    assert [(out / name).read_bytes() for name in names] == [n.encode() for n in names]
    sums = (out / "SHA256SUMS").read_text().splitlines()
    assert [line.split("  ")[1] for line in sums] == names
    done = subprocess.run(["sha256sum", "-c", "SHA256SUMS"], cwd=out, check=False)
    assert done.returncode == 0


def test_a_finished_file_of_another_version_or_too_big_stops_the_release(tmp_path):
    old, big = (tmp_path / f"Arela-0.{n}.0-windows-setup.exe" for n in (0, 1))
    write(old)
    with pytest.raises(SystemExit, match="version"):
        release.main(tmp_path / "one", old)
    write(big)
    os.truncate(big, release.LIMIT + 1)
    with pytest.raises(SystemExit, match="too big"):
        release.main(tmp_path / "two", big)


def test_the_menu_entry_opens_this_copy(tmp_path):
    here = tmp_path / "my games"
    here.mkdir()
    script = here / "add-to-menu.sh"
    source = Path(release.__file__).with_name("add-to-menu.sh")
    script.write_text(source.read_text())
    (here / "arela.svg").write_text("<svg/>")
    env = {"HOME": str(tmp_path), "PATH": os.environ["PATH"]}
    subprocess.run(["sh", script], env=env, check=True)
    entry = tmp_path / ".local/share/applications/arela.desktop"
    assert f'Exec="{here}/Arela.sh"' in entry.read_text()
    subprocess.run(["sh", script, "remove"], env=env, check=True)
    assert not entry.exists()
