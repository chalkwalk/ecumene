# Ecumene

**Worlds for space games, grown from physics and baked into maps.**

Ecumene makes planets, moons and dwarf planets: gas giants with settled bands and
storms, cratered and flooded airless worlds, dusty deserts, ocean worlds, icy
dwarfs. Each grows from a seed and a description in physical terms -- size, spin,
warmth, composition, age -- and comes out as the maps a physically based renderer
draws a planet with: albedo, normal, height, ORM, emission, a cloud layer, detail
tiles and a ring texture.

> **Status: kick-start.** The pipeline runs end to end on the GPU but bakes only
> a smooth grey world: no layers yet. See `PRINCIPLES.md`, `DESIGN.md` and
> `ROADMAP.md`. The models it starts from were developed and judged blind in
> `fluid_advect`.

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
