# Ecumene

**Worlds for space games, grown from physics and baked into maps.**

Ecumene makes planets, moons and dwarf planets: gas giants with settled bands and
storms, cratered and flooded airless worlds, dusty deserts, ocean worlds, icy
dwarfs. Each grows from a seed and a description in physical terms -- size, spin,
warmth, composition, age -- and comes out as the maps a physically based renderer
draws a planet with: albedo, normal, height, ORM, emission, a cloud layer, detail
tiles and a ring texture.

> **Status: works, unfinished.** All its kinds of world bake end to end on the GPU,
> from a physical description or from a seed alone. What is still weak is listed in
> `ROADMAP.md`; `PRINCIPLES.md` and `DESIGN.md` say how it is meant to work.

## A world in three commands

```sh
build/ecumene draw 17 -o my_world.toml        # a whole world from a seed: star, body, composition
build/ecumene derive my_world.toml            # what that implies: temperatures, climate, craters, clouds
build/ecumene bake my_world.toml --size 512 --glb -o out/my_world
```

The last writes cube faces and flat maps, a `_world.json` that says how each is
stored, and the planet as one `.glb` file that Blender, Godot, Unity and Unreal
(with their glTF importers) are meant to open; only Blender has been tried. To see it at once:

```sh
python3 tools/sheet.py --help                 # contact sheets of lit globes (needs numpy and Pillow)
```

`worlds/` holds real bodies (`rocky/`, `giants/`) and invented ones (`catalogue/`:
ocean, jungle, desert, snowball, lava, eyeball worlds, a hot Jupiter). To make your
own, `ecumene presets` lists starting points, `docs/parameters.md` every key, and
`ecumene sweep` shows what one key does. `--profile` writes the maps under another
engine's names and layout (`profiles/`).

The height map casts no shadows by itself, and at the edge of night a planet looks
flat without them: use it in your shader if you can (`docs/conventions.md`).

## Building

Needs CMake 3.24+, a C++17 compiler, Ninja, `glslc` (from shaderc or the Vulkan
SDK) and a Vulkan driver.

```sh
git submodule update --init
cmake -S . -B build -G Ninja
cmake --build build -j4
ctest --test-dir build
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

GPLv3.
