<img src="website/static/img/logo.svg" alt="" width="140" align="right">

# Ecumene

[![Build](https://github.com/chalkwalk/ecumene/actions/workflows/build.yml/badge.svg)](https://github.com/chalkwalk/ecumene/actions/workflows/build.yml)
[![Manual](https://img.shields.io/badge/manual-ecumene.chalkwalkmusic.com-9c4a22)](https://ecumene.chalkwalkmusic.com)

**Worlds for space games, grown from physics and baked into maps.**

![Twelve worlds made by Ecumene, each a lit globe](website/static/img/hero.jpg)

Ecumene makes planets, moons and dwarf planets: gas giants with settled bands and
storms, cratered and flooded airless worlds, dusty deserts, ocean worlds, icy
dwarfs. Each grows from a seed and a description in physical terms -- size, spin,
warmth, composition, age -- and comes out as the maps a physically based renderer
draws a planet with: albedo, normal, height, ORM, emission, a cloud layer, detail
tiles and a ring texture.

> **Status: works, unfinished.** All its kinds of world bake end to end on the GPU,
> from a physical description or from a seed alone, from the command line. What is
> still weak is listed in `ROADMAP.md`; `PRINCIPLES.md` and `DESIGN.md` say how it is
> meant to work.
>
> **Used on Linux.** On GitHub's Macs it passes the quick tests and bakes a small world, through
> MoltenVK; nobody has used it on their own Mac yet. The Windows program builds and has baked a
> world under Wine, never yet on Windows itself.

The [gallery](https://ecumene.chalkwalkmusic.com/docs/gallery) shows more, each with the
file that makes it again.

## A world in three commands

```sh
build/ecumene draw 17 -o my_world.toml        # a whole world from a seed: star, body, composition
build/ecumene derive my_world.toml            # what that implies: temperatures, climate, craters, clouds
build/ecumene bake my_world.toml --size 512 --glb -o out/my_world
```

The last writes cube faces and flat maps, a `_world.json` that says how each is
stored, and the planet as one `.glb` file that Blender, Godot, Unity and Unreal
(with their glTF importers) are meant to open; only Blender has been tried. To see it at once
(needs numpy and Pillow; NAME is the world's name, which its files begin with):

```sh
python3 tools/globe.py out/my_world NAME globe.png    # a lit globe, as in the pictures here
```

`worlds/` holds real bodies (`rocky/`, `giants/`) and invented ones (`catalogue/`:
ocean, jungle, desert, snowball, lava, eyeball worlds, a hot Jupiter). To make your
own, `ecumene presets` lists starting points, `docs/parameters.md` every key, and
`ecumene sweep` shows what one key does. `--profile` writes the maps under another
engine's names and layout (`profiles/`).

One world under more and more sunlight, nothing else in its file changed:

![Four globes of one world: frozen over, two with land and sea, and one hidden in steam](website/static/img/manual/light.jpg)

What a bake writes, some of it: colour, normals, height, occlusion with roughness and metal,
cloud cover, and where each close-up detail tile goes.

![Six maps of one world laid flat](website/static/img/manual/maps.jpg)

The height map casts no shadows by itself, and at the edge of night a planet looks
flat without them: use it in your shader if you can (`docs/conventions.md`).

## Building

Needs CMake 3.24+, a C++17 compiler, Ninja, `glslc` (from shaderc or the Vulkan
SDK) and a Vulkan driver; on Linux also
[SDL's own packages](https://wiki.libsdl.org/SDL3/README-linux). On Windows, build in
MSYS2's UCRT64 shell; on macOS, `brew install molten-vk` and see the
[manual](https://ecumene.chalkwalkmusic.com/docs/getting-started). Every build on `main` also leaves each system's `ecumene` on the
[Actions page](https://github.com/chalkwalk/ecumene/actions/workflows/build.yml).

```sh
git clone --recurse-submodules https://github.com/chalkwalk/ecumene.git && cd ecumene
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build -L quick     # a minute or two; without -L quick, most of an hour
build/ecumene bake worlds/grey.toml --size 256      # maps into out/grey/
build/ecumene params                                # every world file key
```

Maps are written as described in `docs/conventions.md`.

## The triad

Ecumene is one of three tools that together make a universe for a space game:

- **[StarCanopy](https://canopy.chalkwalkmusic.com)** bakes the sky: nebulae, the
  galaxy and its stars.
- **Ecumene** bakes the round worlds: planets, large moons, dwarf planets and
  their rings.
- **asteroid-generator** makes the small bodies too irregular to be round, as
  meshes with baked maps.

Each works alone. Together they share one set of map conventions, and Ecumene's
viewer shows a world against a StarCanopy sky with asteroids beside it.

## Licence

GPLv3. That covers the program and its code, not the maps you bake with it: use those in
any game, open or closed. `THIRDPARTY.md` credits what others made, and
`docs/references/SOURCES.md` the papers and data the physics comes from. `CONTRIBUTING.md`
says how to help.

Built by ChalkWalk with Claude (Anthropic).
