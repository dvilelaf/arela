import os
import shutil
import subprocess
import tarfile

import pytest

import flatpak as bundle


def make_archive(tmp_path, when=1700000000):
    """What release.py gives: Arela-0.1.0/ with Arela.sh and the game inside."""
    root = tmp_path / "out"
    game = root / "Arela-0.1.0"
    (game / "Arela/Content/Derived").mkdir(parents=True)
    (game / "Arela.sh").write_text('#!/bin/sh\necho RAN "$@" home=$HOME\n')
    (game / "Arela.sh").chmod(0o755)
    rock = game / "Arela/Content/Derived/limo_1m.f32"
    rock.write_bytes(b"rock")
    os.utime(rock, (when, when))
    archive = root / "Arela-0.1.0-linux-x86_64.tar.xz"
    with tarfile.open(archive, "w:xz") as tar:
        tar.add(game, "Arela-0.1.0")
    return archive


def runtime_here():
    if not shutil.which("flatpak"):
        return False
    return (
        subprocess.run(
            ["flatpak", "info", bundle.PLATFORM.replace("//", "/x86_64/")], check=False
        ).returncode
        == 0
    )


needs_flatpak = pytest.mark.skipif(
    not runtime_here(), reason="flatpak or the Platform runtime is not here"
)


@pytest.fixture
def installed(tmp_path, monkeypatch):
    monkeypatch.setattr(bundle, "CACHE", tmp_path / "cache")
    user = tmp_path / "user"
    env = dict(os.environ, FLATPAK_USER_DIR=str(user))
    out = tmp_path / "Arela-0.1.0.flatpak"
    bundle.build(make_archive(tmp_path), out)
    subprocess.run(
        ["flatpak", "install", "--user", "--noninteractive", str(out)],
        env=env,
        check=True,
    )
    yield user, env
    subprocess.run(
        ["flatpak", "uninstall", "--user", "-y", bundle.APP], env=env, check=True
    )


@needs_flatpak
def test_the_bundle_installs_and_plays_the_release(installed):
    user, env = installed
    ran = subprocess.run(
        ["flatpak", "run", "--user", bundle.APP, "a", "b"],
        env=env,
        check=True,
        capture_output=True,
        text=True,
    )
    # The launcher goes through Arela.sh, and Saved goes to the app's own config folder, not the fresh $HOME.
    first = ran.stdout.splitlines()[0]
    assert first.startswith("RAN -UserDir=") and "/config/arela a b " in first
    assert "home=/home/" in first  # the private home flatpak gives the app
    deploy = next((user / "app" / bundle.APP / "x86_64/stable").glob("*/files"))
    assert (deploy / "Arela.sh").is_file()
    metadata = (deploy.parent / "metadata").read_text()
    context = metadata.split("[Context]")[1]
    assert "shared=ipc;" in context
    assert "sockets=pulseaudio;x11;" in context
    assert "devices=all;" in context
    assert "network" not in metadata and "filesystems" not in metadata

    saved = (user / "exports/share/applications" / f"{bundle.APP}.desktop").read_text()
    assert (
        "Exec=/usr/bin/flatpak run" in saved
        and "Icon=io.github.dvilelaf.Arela" in saved
    )


@pytest.mark.skipif(not shutil.which("appstreamcli"), reason="no appstreamcli")
def test_the_metainfo_is_valid_and_in_three_languages():
    meta = bundle.FILES / f"{bundle.APP}.metainfo.xml"
    done = subprocess.run(
        ["appstreamcli", "validate", "--no-net", str(meta)],
        check=False,
        capture_output=True,
        text=True,
    )
    assert done.returncode == 0, done.stdout + done.stderr
    text = meta.read_text()
    assert '<p xml:lang="es">' in text and '<p xml:lang="gl">' in text
    assert '<release version="0.1.0"' in text


@pytest.mark.skipif(
    not shutil.which("desktop-file-validate"), reason="no desktop-file-validate"
)
def test_the_desktop_entry_is_valid():
    entry = bundle.FILES / f"{bundle.APP}.desktop"
    done = subprocess.run(
        ["desktop-file-validate", str(entry)],
        check=False,
        capture_output=True,
        text=True,
    )
    assert done.returncode == 0, done.stdout + done.stderr
    assert "Exec=arela" in entry.read_text()
