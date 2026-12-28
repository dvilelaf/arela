# Arela 0.1.0

**Windows:** `Arela-0.1.0-windows-setup.exe`. Open it, and that is all.
**Windows:** `Arela-0.1.0-windows-setup.exe`. Ábreo, e xa está.
**Windows:** `Arela-0.1.0-windows-setup.exe`. Ábrelo, y ya está.

The first one. Fly along the real coast of Galicia, from Vilarrube to Cabo Ortegal, as a gannet, a falcon or a gull. Free,
and with nothing to win.

**Windows** (10 or 11): the installer, or `Arela-0.1.0-windows-x64-portable.7z` if you would rather not install
anything: extract all of it (a recent Windows 11 can; if yours cannot, 7-Zip) and open `Arela.exe`. The game is not signed, so
Windows may warn you: *More info*, then *Run anyway*.

**Linux** (glibc 2.28 or later, Vulkan): the `.tar.xz`. Unpack it and open `Arela.sh`.

**Linux with Flatpak**: `Arela-0.1.0.flatpak` (2.06 GB). Open it, or in a terminal:

    flatpak install --user Arela-0.1.0.flatpak

The first time it asks for Flathub and downloads the freedesktop runtime (about 300 MB). Arela is then in the menu of
your desktop, and `flatpak uninstall --delete-data io.github.dvilelaf.Arela` takes it out with its settings.

`SHA256SUMS` is there to check the files. The first start is
slow: 47 seconds on our modest PC, then about 24.

## What we know that is not right

- In some places close to the sea there are short stutters.
- In storms, the spray against some islets can look like a hard white block.
- The water changes colour abruptly under the bridge of Cedeira, the rock of A Herbeira has patches with hard
  edges, and the end of a quay goes into the road on the new bridge of Cedeira.
- We have not reviewed the rivers near Ortigueira.
- With a GeForce GTX 1660 it goes at 53 to 62 frames a second at 1920x1080, and at 4K it stutters. With less than that we do
  not know.
- On Windows only gamepads of the Xbox type work by themselves; for the others, use Steam Input.
- It is not a map: do not navigate with it.

Tell us how it goes on your computer. Boa voaxe!

*Arela uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and
elsewhere.*
