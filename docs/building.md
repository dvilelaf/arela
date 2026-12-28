# Building Arela

It has only been done on one computer with Linux (16 threads, 30 GB of memory) and, from what that one made, on one with
Windows. Be patient with it, and tell us where it fails.

## The core, without Unreal

The flight, the wind, the sea and the sound are plain C++17 with their tests. Only a compiler and CMake:

    cmake -S core -B build/core && cmake --build build/core -j4 && ctest --test-dir build/core --output-on-failure

Those that need the shapes of David's models say that they are skipped.

## The game, on Linux

You need [uv](https://docs.astral.sh/uv/), Blender from Flathub (`org.blender.Blender`), GDAL and Unreal Engine 5.9 for
Linux in `~/UnrealEngine/5.9`, or its folder in `UE_ROOT`. What is made goes to `~/.cache/arela`, some tens of GB.

    tools/geo/run          # downloads the ground of the IGN and makes the coast; the LiDAR is taken by hand: docs/data.md
    tools/rock/run         # the cliffs
    tools/rock/run coast   # woods, houses, harbour and roads
    scripts/ue-build       # compiles, and makes the content of the game inside the editor
    scripts/ue-package     # the game that runs by itself
    scripts/play

It is hours of work for the computer. `scripts/heavy` runs the long jobs one at a time and inside a limit of memory, so that
the desktop goes on; it needs systemd.

**Without David's models** (`assets/landmarks`, that are not here: see [LICENSE-ASSETS.md](../LICENSE-ASSETS.md)) the
scripts say so and go on. Those places stay empty, the light where the game begins too.

## The game, on Windows

The content is made on Linux: copy `~/.cache/arela/ue/<folder>/Content/Generated` to `unreal/Arela/Content/Generated`, and to
`unreal/Arela/Content/Derived` what `scripts/ue-package` takes from `~/.cache/arela/derived`, with their dates. Then, with
Visual Studio 2022 (MSVC 14.44.35211 or later) and Unreal Engine 5.9:

    powershell -ExecutionPolicy Bypass -File scripts\windows\ue-package.ps1
    scripts\windows\play.cmd

It only draws with Direct3D 12 and Shader Model 6.6: the rocks are Nanite, that has no other way.

## A release

`scripts/release <new folder> <package of Linux> <package of Windows>` makes the files and their `SHA256SUMS`.
