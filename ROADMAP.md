# Ecumene -- Roadmap

> **Draft, 2026-11-02.** Named work areas, not numbered ones. For architecture see
> `DESIGN.md`; for the principles every piece of work must satisfy, `PRINCIPLES.md`,
> and for the standing refusals, `NON-GOALS.md`. Ordering for any new work:
> **PRINCIPLES -> DESIGN -> ROADMAP**.

## Active focus

*(2026-11-02)*

Nothing is built. Order from here:

Decided: SDL3 GPU, GPLv3, real erosion as its own step, and a viewer written
fresh rather than ported from another renderer (`DESIGN.md §14`). Order from
here:

1. **Kick-start** -- the build, the GPU layer, the cube sphere and an empty bake.
2. **The lift** -- the flow solver from `fluid_advect`, reproducing its planets.
3. **The viewer** -- so every later step is reviewed in Ecumene itself.
4. **Rocky worlds on the GPU**, then **detail tiles**.
5. **Wet worlds** -- Earth-like first, then **erosion**.
6. **The catalogue** -- dwarf planets, exotic giants, volcanic and lava worlds.
7. **The triad** -- shared conventions early (kick-start); skies, meshes and
   hand-offs in the viewer once it exists.
8. **The interface.**

---

## Foundations

### Kick-start

- [x] Decide the GPU API (SDL3 GPU), the licence (GPLv3), erosion (real, its own
      step) and the viewer (written fresh) -- 2026-11-02
- [ ] `PRINCIPLES.md`, `NON-GOALS.md`, `DESIGN.md`, `ROADMAP.md` reviewed and
      accepted
- [ ] `README.md`, `AGENTS.md` (with `CLAUDE.md` and `GEMINI.md` symlinks),
      `THIRDPARTY.md`, GPLv3 `LICENSE`
- [ ] CMake build for Linux, the extern layout taken from StarCanopy (toml++,
      tinyexr, stb, SDL3, Dear ImGui), plus SDL_shadercross
- [ ] The GPU layer over SDL3 GPU: buffers, images, compute dispatch, readback;
      headless, with no window
- [ ] The cube sphere: equal-area faces, cross-face neighbours, resampling to
      equirectangular (`DESIGN.md §3`)
- [ ] An empty bake that writes a grey world in every layout and format
- [ ] `docs/conventions.md` for the triad, starting from the asteroid generator's
      outputs and StarCanopy's (`DESIGN.md §13`)
- [ ] `docs/references/SOURCES.md`: every published method and measured value
      used, with its citation
- [ ] `docs/parameters.md`: every description key, its unit, range and effect

### The lift

- [ ] The flow solver, advection, relief and veil from `fluid_advect`, moved onto
      the cube sphere
- [ ] Derivation (`new_planet.py`) and `ecumene derive`
- [ ] `fluid_advect`'s world descriptions (`planets/desc/`) as world files
- [ ] Each of `fluid_advect`'s gallery planets reproduced, side by side
- [ ] The two open gas-giant notes: storms that settle instead of reading as
      paint spills, and soft worlds (r302, w403)

### The viewer

- [ ] Written from published methods, nothing ported: atmosphere
      with multiple scattering, cloud shadows, limb darkening, rings
      (`DESIGN.md §9`)
- [ ] Regolith shading for airless worlds
- [ ] `ecumene sheet` and contact sheets; the greyscale test; metrics
- [ ] Blind rounds in `blindweb`'s format
- [ ] The same world rendered in Ecumene and in another engine through an export
      profile, side by side

## Worlds

### Rocky worlds on the GPU

- [ ] `rocky_planet.py` ported: crust, basins, flooding, craters with rays,
      volcanoes, canyons, dust, caps
- [ ] Polar caps with feathered, process-made edges (the cut-edged caps of
      `fluid_advect`'s last pass)
- [ ] Io's volcanic craters and plume deposits less flat
- [ ] Ice shells: cracks and chaos terrain
- [ ] Moons as worlds (`moons.py`)

### Detail tiles

- [ ] Tiles per material, continuing the surface models below the base texel
- [ ] The mask and the blend, documented in `docs/conventions.md`
- [ ] The viewer blends them, and the close-up on review sheets uses them

### Wet worlds

- [ ] Sea level from the water budget
- [ ] Energy-balance climate: ice, rain, biomes, vegetation colour by star
- [ ] Clouds from the flow, driven by the climate's winds
- [ ] Earth-like, with Earth itself as a reference world file
- [ ] Ocean worlds, hycean worlds, eyeball worlds, snowball worlds

### Erosion

The real simulation, as its own step after wet worlds first work (`DESIGN.md
§6.1`).

- [ ] Hydraulic erosion on the GPU: rain, flow accumulation, sediment carried and
      laid down, so rivers, valleys and deltas come from the terrain
- [ ] Its rain from the climate layer, not uniform
- [ ] Aeolian smoothing and dune fields for dry worlds
- [ ] Glacial carving under ice
- [ ] Mars's ancient valley networks from the same model, run on an earlier,
      wetter Mars

### The catalogue

- [ ] Dwarf planets: Pluto (nitrogen-ice convection cells, tholins), Ceres (salt
      spots), Eris, Makemake, Haumea as an ellipsoid
- [ ] Giants by Sudarsky class; sub-Neptunes; hot Jupiters with day-to-night flow
- [ ] Lava worlds, with emission
- [ ] Veiled worlds with something showing through: Titan's surface

### Rings

- [ ] `rings.py` ported: Roche limit, moon gaps, ringlets, arcs, spokes
- [ ] The ring texture and its radii in every export layout

## The triad

Ecumene with StarCanopy and the asteroid generator (`DESIGN.md §13`).

- [ ] Shared conventions document, written to by all three (kick-start)
- [ ] The viewer shows a world against a StarCanopy sky
- [ ] The viewer places asteroid-generator meshes beside a world
- [ ] Moons too small to be round handed to the asteroid generator as a
      description it can bake
- [ ] A world's star light from the place StarCanopy's sky is seen from

## The application

### Export profiles

- [ ] Generic: cube faces, equirectangular, cross; EXR, KTX2, PNG
- [ ] Profiles as data files: names, face order, layout, supported maps
- [ ] Folding unsupported maps into supported ones: height into normals, clouds
      over albedo (`DESIGN.md §7`)
- [ ] One example profile for a real game, to prove the format

### Preview ladder

- [ ] 128 / 256 / 1024 / export over one pipeline, each a faithful smaller world

### Interface

- [ ] The grid: reroll and vary
- [ ] The description and macros, with derived values shown live
- [ ] The viewer in the window: turn, zoom, change phase
