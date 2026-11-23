# Worlds with a history: design

*2026-11-23. Approved approach: an evolving landscape first, judged through one kind of
world end to end, then generalised. Supersedes the parked ROADMAP item "Materials from
the world's story".*

## Intent

The user's verdict across four blind rounds (`ecumene-blind/2026-11-23-step2`,
`-drawn`, `-step4`, `-step5`), in their words:
- "a painted ball", "layered paint", "pasted on", "scribbly", "too soft";
- "not the accumulation of 100 million years of geology and biology";
- "what is lacking is a story of how the planet came to be. We just splat on what it is."

What their references show:
- **Earth's elevation map:** branching structure at every scale (rivers, mountain edges),
  jagged in detail even where smooth from afar. Basins are flat because sediment filled
  them.
- **Pluto:** each region mostly one material. A "soft" transition is a change in the
  density of patches, not a blend.
- **Europa:** the lines come in coherent families shaped by one stress field, not as
  independent strokes.
- **Enceladus:** deep texture, with colour following that texture.

Today (`src/rock/`), every world without plates starts from noise (`rock_crust.comp`),
and plate worlds' continents are a noise formula too. Features are stamped
(`stamps.cpp`), and `rock_surface.comp`'s `albedo()` paints colour from settings and
more noise, one layer over another. Erosion (`erosion.cpp`, the implicit stream-power
method of Braun and Willett 2013) is real but runs six passes, only on wet worlds, with
no uplift and no deposition. Nothing has time to happen, so nothing reads as grown
(`PRINCIPLES §3`).

**The principle this design adds:** the cause comes first, as a shared field. Every
feature and colour follows from it, at every scale. Time runs: terrain is raised,
worn down and filled in, and materials come out of the same run.

## Goals

1. Terrain that has evolved:
   - uplift from plates;
   - rivers that cut, branching down to the texel;
   - slopes that wear back;
   - sediment laid down in basins and at mountain feet.
2. Its structure, measured against Earth's real elevation data, falls in the real range,
   not the smoothed-noise range.
3. Materials come from the history (bedrock where it was cut, sediment where it
   settled, and later regolith, ejecta, salt, frost and lava), and colour follows the
   materials. Each place is mostly one material, and transitions are patch density.
4. The order of events is readable on the surface (`PRINCIPLES §3`).
5. Review renders that stay readable on bright worlds.

## Non-goals

- Giants. Their flow already spins up and settles (`PRINCIPLES §5`).
- Reproducing Earth's geography. Earth is a test, not a target (`PRINCIPLES §6`).
- Real-time or interactive editing.
- New world-file keys beyond what the processes need, each with its range
  (`PRINCIPLES §4`).

## Anti-goals

- Noise standing in for a process: materials painted from noise, terrain left as
  smoothed noise, or a stamp where a process should be (`fence #5`).
- A framework that never lands on a world the user rates higher.
- Tuning to Earth until other worlds look like it.
- A different world at a different bake size (`PRINCIPLES §8`, the preview ladder).

## Constraints

- Deterministic: the same world file gives the same pixels on the same machine
  (`PRINCIPLES §9`). No unseeded randomness; parallel sums in a fixed order.
- Bake time: an Earth-like world at 512 within 60 s on this machine (25 s today). The
  history runs at a fixed resolution whatever the output size, so the time is bounded
  and the world is the same at every size.
- Shared machine: builds with `-j4`; CPU work is serial or uses at most 4 threads.
- No backward compatibility: existing worlds may change (the user, 2026-11-22).

## Approaches considered

- **A. Terrain that evolves first (chosen):** a landscape-evolution model, then
  materials on top. It is the foundation everything else needs; nothing new shows
  until the terrain works.
- **B. A materials layer first:** quicker on Pluto and on airless and icy worlds.
  On wet and dusty worlds it would paint coherently over terrain that is still smoothed
  noise, so the user's main complaint would stay. Rejected as the first step; it
  becomes phase 2, on evolved terrain.
- **C. One world end to end:** adopted as the way to run A. Each phase is judged
  through a world the user can score before the next phase generalises it.

## The design

### The history

A world's surface is the result of a sequence of **epochs**, each with its own rates:
uplift, rain, impact flux, volcanism, cold. The sequence follows from the physical
keys (`derive.cpp`):
- a wet world has wet epochs throughout;
- a once-wet world has wet epochs early and dry ones late;
- an airless world has impacts and an early lava epoch.

Processes act on shared **state fields**, one value a texel:
- `height` (km);
- `sediment`: thickness of loose material over bedrock;
- `bedrock`: crust, lava or ice;
- `exposure`: the time since the surface was last renewed (fresh against weathered);
- `flow`: drained area, which gives rivers;
- deposit fields added by later phases: ejecta, salt, dust, frost.

Each process reads them and writes them, in time order. Later processes bury, cut
and expose what earlier ones left.

### Resolution: a fixed history, refined

- The history runs on a fixed **history grid** of 256 texels a face, about 390,000.
- It is then carried to the output size, where the same laws run for fewer steps.
  This adds structure below the history grid's texel without moving what is above it.
- A preview and an export of one world agree on everything the preview can show.

### Processes, by phase

1. **Plates and uplift** (phase 1):
   - Plates on the sphere: seeded, with warped boundaries and an Euler-pole rotation each.
   - Continental or oceanic crust, standing at its isostatic height.
   - Convergent boundaries raise mountain belts; divergent ones open rifts and ridges.
   - Each belt is active in its own window of time, so one world has old worn ranges
     beside young sharp ones.
   - Rock strength (erodibility) varies at every scale. It is a property, not relief:
     the rivers find it and carve structure from it, below the history grid too.
   - It replaces the continents formula. The rift stamp gives way to a divergent boundary
     in phase 3.
2. **Rivers** (phase 1): the implicit stream-power law (Braun and Willett 2013), with
   deposition (Yuan et al. 2019), so sediment fills basins and spreads as fans. Rain comes
   from the climate's belts, as today. The sea level is held by the water budget
   (`level_holding`).
3. **Hillslopes** (phase 1): diffusion, so slopes wear back between channels.
4. **Materials** (phase 2):
   - Material fractions from the state fields.
   - A materials layer (`DESIGN §6.7`): materials compete for each texel. Each texel's
     scores come from the shared fields plus noise at the material's own scale, so it is
     mostly one material, and transitions are patch density.
   - Each material carries its own texture, in roughness and in the fine normal.
   - Vegetation reads moisture, temperature and the soil on the evolved terrain.
5. **Impacts in time** (phase 3):
   - The crater runs (today's levels) are interleaved with the epochs, so old craters
     are eroded and filled, and young ones are sharp.
   - Ejecta is a deposit with its own material.
   - A once-wet Mars: wet epochs, then dry, then dust and salt as deposits.
6. **Cold** (phase 4):
   - Volatile frost that is bistable (bright frost stays cold), so its edges are sharp
     and follow height and latitude.
   - Ice shells cracked along a tidal stress field, so cracks come in families, with
     cycloids from its daily rotation and colour along the cracks.
7. **Lava** (phase 5): flows that run downhill from vents and lay down their own
   material, with plume deposits around them.

### The measure

`tools/terrain.py` measures a height map's structure, the same way for a bake and for
a real elevation map:
- **The flow-accumulation exponent τ:** `P(A > a) ~ a^-τ` on land. Real fluvial
  landscapes give about 0.43; smooth noise gives a different value.
- **Roughness by scale:** the structure function's slope over lags of 1 to 64 texels.
- **Concavity (Flint's law θ):** how slope falls with drained area along rivers. Real rivers give 0.4 to 0.6; noise gives about 0.
- **Skew:** the skewness of land heights. Carved valleys and filled basins make it positive.
- **Drainage density:** channel texels over land, at a fixed drained area.
- **Flat share:** land with a slope under 1°, which sediment-filled basins raise.

Its reference values come from ETOPO 2022, a public-domain float elevation model, at the
history grid's resolution. Only the numbers are kept in the repository
(`docs/references/SOURCES.md`). The user's 8-bit map is used for visual crops: its
quantisation corrupts flatness and drainage. A pit-filled noise control must fail the
measure, or the measure can't tell rivers from noise.
The measure explains; the user's blind rounds judge (`PRINCIPLES §2`).

### Review renders

`tools/globe.py` gains an exposure that keeps the lit disc readable. Bright decks and
ice no longer clip. The sheets and rounds use it, with the factor noted on each image.

## Phases, each its own plan

| Phase | What | Judged through |
|---|---|---|
| 0 | Review exposure; `tools/terrain.py` and its reference numbers | the measure on Earth's map and today's bakes |
| 1 | Plates, uplift, rivers with deposition, hillslopes, the history grid | Earth-like worlds: the measure, then a blind round |
| 2 | Materials from the history; the materials layer; vegetation on evolved terrain | the same worlds and a desert |
| 3 | Impacts in time; once-wet Mars; dust and salt as deposits | Mars-like and airless worlds |
| 4 | Frost; tidal cracks | Pluto, Europa, Enceladus |
| 5 | Lava flows and deposits | Io-like and volcanic worlds |

## Left to the builder

- Plate count and boundary warping, epoch counts and rates: these are tuned on sheets
  against the measure, with ledgered rulings.
- Threading (at most 4) if the serial history misses the time budget.
- Whether the refine step runs on the GPU.
