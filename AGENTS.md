# AGENTS.md -- Ecumene orientation notes

## What this project is

**Ecumene** grows round worlds -- gas giants, rocky planets, ocean worlds, moons,
dwarf planets -- from a seed and a physical description, on the GPU, and bakes them
into PBR maps for space games. C++17, CMake, SDL3's GPU API (Vulkan, Metal, D3D12),
GLSL compute shaders compiled to SPIR-V. GPLv3. One of a triad with StarCanopy
(skies) and asteroid-generator (small bodies); they share conventions, not code.

Authoritative docs (read these before designing anything new):

- **`PRINCIPLES.md`** -- the principles every change must satisfy, with a proposal
  gate at the top. Cited as `PRINCIPLES §N`; the numbers are stable anchors.
- **`NON-GOALS.md`** -- the standing refusals, and what we offer instead. Cited as
  `fence #N`.
- **`DESIGN.md`** -- the model and the architecture.
- **`ROADMAP.md`** -- named work areas with checkboxes; the live status.
- **`docs/conventions.md`** -- how maps are written: files, axes, faces, encodings.
- **`docs/parameters.md`** -- every world file key. Generated; edit
  `src/core/params.cpp` and run `ecumene params --markdown > docs/parameters.md`.

Ordering for any new work: **PRINCIPLES -> DESIGN -> ROADMAP**.

## Build and test

    git submodule update --init
    cmake -S . -B build -G Ninja        # build-$USER/ if build/ is someone else's
    cmake --build build -j4             # never more than 4 jobs on the shared machine
    ctest --test-dir build -L quick --output-on-failure   # a minute or two; without -L quick, most of an hour
    build/ecumene bake worlds/grey.toml --size 128

Bakes are headless (SDL's offscreen video driver), so they run without a display.
Tests run on any Vulkan device, including llvmpipe:
`VK_LOADER_DRIVERS_SELECT='*lvp*' ctest --test-dir build`.

## The things most easily got wrong

**1. Judging a world as a flat map (`PRINCIPLES §1`).** Reviews are renders of a
lit sphere. A crop of an equirectangular map settles nothing.

**2. Tuning to Jupiter (`PRINCIPLES §6`).** Real planets are world files under
`worlds/`, used as tests. A default that only makes sense for one planet is a bug.
Check random worlds as well.

**3. Stamping instead of growing (`PRINCIPLES §3`, `fence #5`).** A feature that
reads as stuck on is a missing process.

**4. Weather that hasn't settled (`PRINCIPLES §5`).** Nothing is composited in
after the flow stops.

**5. Parameters without ranges (`PRINCIPLES §4`).** Every world file key lives in
`src/core/params.cpp` with its unit, range and effect, or it does not exist.

**6. Coupling to one game (`PRINCIPLES §10`).** Game quirks are export profiles.
What a renderer can't use is folded into what it can (height into normals), never
designed around.

**7. Porting code instead of writing what is needed (`PRINCIPLES §13`).** The one
exception is `fluid_advect` (not published), Ecumene's
predecessor, whose models move across checked against their old output.

**8. Blind scores taken as precise (`PRINCIPLES §2`).** They are a noisy signal;
read the notes beside them.

## Commits

Commit messages: a short summary line, then what and why. End with the
co-author line the session's instructions give.
