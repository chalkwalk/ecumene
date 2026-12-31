---
sidebar_position: 2
---

# Getting started

## Build it

You need CMake 3.24 or later, a C++17 compiler, Ninja, `glslc` (from shaderc or the Vulkan
SDK) and a graphics card with a Vulkan driver.

```bash
git clone --recurse-submodules https://github.com/chalkwalk/ecumene.git
cd ecumene
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build -L quick
```

On Ubuntu, `glslc` and Ninja are packages (`glslc`, `ninja-build`), and SDL, which is built
along with it, lists
[what it needs](https://wiki.libsdl.org/SDL3/README-linux). On Windows, build in
[MSYS2](https://www.msys2.org)'s UCRT64 shell with its `gcc`, `cmake`, `ninja` and
`shaderc` packages; Microsoft's own compiler has not been tried.

macOS has no Vulkan of its own, so Ecumene runs there on MoltenVK. Install it with Homebrew, and
tell Ecumene where it is before you bake:

```bash
brew install ninja shaderc molten-vk
export SDL_VULKAN_LIBRARY=$(brew --prefix)/lib/libMoltenVK.dylib
```

Each build on `main` also leaves the program for three systems on the
[Actions page](https://github.com/chalkwalk/ecumene/actions/workflows/build.yml): open the
newest green run and take yours (GitHub asks you to sign in).

## A world in three commands

```bash
build/ecumene draw 12 -o my_world.toml        # a whole world from a seed
build/ecumene derive my_world.toml            # what that implies, before anything is baked
build/ecumene bake my_world.toml --size 512 --glb -o out/my_world
```

`draw` picks a star, a body and what it is made of, and writes them as a small file you
can edit. `bake` runs the world and writes its maps. Open `out/my_world/`'s `.glb` in
Blender, or load the maps as [In an engine](./engines.md) says.

This is what those commands make:

![The world drawn from seed 12: seas, storms, and continents dry in the middle](/img/gallery/wet.jpg)

How long a bake takes depends on the world: seconds for a bare rock, minutes for one with
seas, weather and a long history. Try a world at `--size 128`, then bake it large.

## See it

With Python, NumPy and Pillow, this draws the lit globe the gallery's pictures are:

```bash
python3 tools/globe.py out/my_world NAME globe.png --size 900
```

`NAME` is the world's `name`, which its files begin with. `--lon` and `--tilt` turn it,
`--night` shows the dark side by its own glow, and `--bare` takes off clouds and air.
Judge a world this way, not as a flat map.
