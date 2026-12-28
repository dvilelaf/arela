[![Watch the trailer](docs/pictures/trailer.webp)](../../releases/download/v0.1.0/Arela-0.1.0-trailer.mp4)

# Arela

[Galego](README.gl.md) · [Español](README.es.md)

Fly along the real coast of Galicia, from Vilarrube to Cabo Ortegal: the cliffs of A Capelada, some of the highest in
Europe, Cedeira and its ria. You are Nor, a gannet; or Rai, a peregrine falcon; or Bris, a gull. There is nothing to win.
Drop from the top of the cliff, enter the sea like an arrow, wait on a rock for the sun to set.

It is free, and it has no ads, accounts or purchases.

![Nor passing the beacon of Pedras de Media Mar](docs/pictures/start.jpg)

![Nor diving by the cliffs](docs/pictures/dive.jpg)

![Rai over Cedeira](docs/pictures/cedeira.jpg)

![Bris in a storm](docs/pictures/storm.jpg)

## Download and play

The files are in [Releases](../../releases).

**Windows** (10 or 11, 64 bits): download `Arela-0.1.0-windows-setup.exe` and open it. It takes a little
over a minute, only for your user and without asking for an administrator, and you uninstall it like any other program.

The game is not signed, so Windows may say that it «protected your PC»: click *More info*, then *Run anyway*. Do it only if you took the file from
this page. To check it, compare what `certutil -hashfile <file> SHA256` says with `SHA256SUMS`.

**Windows, portable**, without installing anything: `Arela-0.1.0-windows-x64-portable.7z`. Extract all of it and open `Arela.exe`.
A recent Windows 11 can extract it; if yours cannot, use [7-Zip](https://www.7-zip.org), which is free.

**Linux** (64 bits, glibc 2.28 or later). Unpack it and open `Arela.sh`:

```sh
tar xf Arela-0.1.0-linux-x86_64.tar.xz
Arela-0.1.0/Arela.sh
```

It needs the Vulkan driver of your graphics card; most desktops already have it. `./add-to-menu.sh` puts the game in the
menu of your desktop, and `./add-to-menu.sh remove` takes it out.

**Linux with Flatpak**. Download `Arela-0.1.0.flatpak` (2.06 GB) and open it, or in a terminal:

```sh
flatpak install --user Arela-0.1.0.flatpak
```

The first time it asks for Flathub and downloads the freedesktop runtime (about 300 MB), and then Arela is in the
menu of your desktop. `flatpak uninstall --delete-data io.github.dvilelaf.Arela` takes it out, with its settings.

The first start is slow: 47 seconds on our modest PC with Windows, and it may be more on yours. Then, about 24.

## Controls

|  | Gamepad | Keyboard and mouse |
|---|---|---|
| Fly | Left stick | Mouse, `A` and `D` |
| Flap | `RT` | `W` |
| Dive | `LT` | Space |
| Slow down | `LB` | `S` |
| Acrobatics | `RB` | Shift |
| Land and take off | `A` | Click |
| Look around | Right stick | Right click, held |
| Move the view in or out | Press the right stick | Mouse wheel |
| Gaze | `Y` | `C` |
| Rewind | `B` | `R` |
| Change the hour | D-pad up or down | `Q` |
| Change the weather | D-pad left or right | `E` |
| Place names | View | `N` |
| Change bird | In the pause | `B` |
| Music |  | `M` |
| Pause | Start | Esc |

## What computer it needs

We have tried it on two computers:

| | Recommended | Modest |
|---|---|---|
| Graphics card | Radeon RX 6800 XT, 16 GB | GeForce GTX 1660, 6 GB |
| Processor and memory | Ryzen 7 7700X, 30 GB | Core i5-9600K, 16 GB |
| System | Linux | Windows 10 |
| Screen | 4K | 1920x1080 |
| Frames a second | 60 nearly all the time | 62 over the sea and 61 along the coast, both at night; over Cedeira, 54 by day and 53 at night |
| It has taken up to | 6.1 GB of video memory | 5.0 GB of video memory, 6.1 GB of memory |

On the modest one the slowest moments are between 39 and 52. With less
than that we do not know. You also need:

- Vulkan (Linux) or Direct3D 12 with Shader Model 6.6 (Windows).
- With a 6 GB card, 1920x1080 is recommended: at 4K a GTX 1660 gives about 30 frames a second, with stutters.
- About 3 GB of disk; an SSD if you can.

The game draws 1080 lines inside at most, and fewer when the card is late, so there is no quality to choose. A card with
less than 7 GB of its own also gets somewhat simpler light and effects, by itself.
If you try it on another computer, tell us how it goes.

## Known faults

- In some places close to the sea there are short stutters.
- In storms, the spray against some islets can look like a hard white block.
- The water changes colour abruptly under the bridge of Cedeira.
- The rock of A Herbeira has patches with hard edges.
- The end of a quay goes into the road on the new bridge of Cedeira.
- We have not reviewed the rivers near Ortigueira.
- On Windows only gamepads of the Xbox type work by themselves; for the others, use Steam Input.
- The houses have the plan and the height of the real ones, but walls, roofs and windows are invented. It is not a map: do not navigate with it.

## Build it

It is made with Unreal Engine 5.9, and nearly everything you see is made by scripts. See [docs/building.md](docs/building.md).

## Credits and licences

A game by David, of Toxolabs, written with Claude. The code is MIT; our models, music and pictures, CC BY 4.0. Some things
have other licences: [LICENSE-ASSETS.md](LICENSE-ASSETS.md). The ground is that of the Instituto Geográfico Nacional, and the
statue of Cedeira, a work of Guillermo Feal Otero. Everybody else, with our thanks, in [NOTICES.md](NOTICES.md).

Arela uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of
America and elsewhere.
