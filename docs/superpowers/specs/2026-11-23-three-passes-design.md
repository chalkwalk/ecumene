# Worlds made in three passes: design

*2026-11-23. Revises `2026-11-23-worlds-with-history-design.md`: its phases 0 and 1
are done and stand (the measure, plates, rivers, the history grid); its phases 2 to 5
are replaced by the stages below. Approach chosen with the user: three passes by
timescale, one model for every rocky world, driven by the world's physics and
chemistry.*

## Intent

After the terrain rounds (`ecumene-blind/2026-11-23-terrain`, `-terrain2`), the user:
- "We need the final form to be driven by geology (tectonics, erosion etc), but we
  don't need to require starting at a blank slate, a hybrid method may be what works
  best."
- "I think we need 3 passes: baseline structure (ancient history), tectonic and slow
  geologic processes (scrolling plates and crushing crust up, while growing new crust),
  then finally fast erosion by water and weather ... trying to capture them all in one
  pass is a losing game because of the differing timescales."
- "Perhaps the rock types get changed too, based on the plates and water presence,
  which also changes how erosion and geology shape them."
- "This all needs to be sensitive to the physics and chemistry of the planet ... In
  the best case, one model could do Mercury, Venus, Earth and Mars."
- Day, year, tilt and season: entered by the user, or drawn from the seed.

What the work so far showed:
- The 200 Myr history (phase 1) makes ranges, rivers and basins that the user prefers
  (4 of 7 pairs in `-terrain2`), but where no belt passes, 200 Myr of erosion wears the
  starting noise smooth: bland continental interiors and ocean floors.
- Features that only make sense on one kind of world were applied to others (a Tharsis
  shield on a plate world, the canyon stamp on a desert). A world's processes must
  follow from its physics, not from a list of features.

**Why passes split where they do.** Relief is the balance of uplift and erosion.
Rivers cut bedrock at about 0.01 to 1 mm a year, the pace of uplift, so a range's
shape is set by both together over 1 to 10 Myr: tectonics and bedrock incision stay in
one pass. Soil, hillslope creep, glaciers (the last few Myr), dunes, frost and thermal
cracking act fast and small: they are the third pass, at full resolution.

## Goals

1. One model for every rocky world. Mercury, Venus, Earth and Mars twins each read as
   themselves, with no per-planet code path; random drawn worlds fall between them.
2. Three passes, each the right timescale and resolution for its processes:
   - **pass 1, basement:** the world's ancient structure, made by the same kinds of
     process, cheaply;
   - **pass 2, tectonics with slow erosion:** the current 200 Myr history, extended to
     every tectonic regime;
   - **pass 3, fast agents:** water and soil, ice, wind, frost, heat, chemistry and
     impacts, over the recent past at the output's resolution.
3. A rock-type state carried through the passes: made by tectonics, changed by
   weathering, deposition and metamorphism, and read back by erosion (hardness) and by
   the materials layer (colour, texture).
4. Every process switched on and scaled by the world's physics: heat, water, gravity,
   air, temperature and its swings, chemistry. Never by the world's name or class.
5. The orbit and spin inputs complete: day, year, tilt, season, tidal lock; set in the
   file or drawn from the seed.

## Non-goals

- Giants (their flow already settles), and icy moons' cracks and Pluto's frost until
  the four rocky planets work (they come after, on the same passes).
- Reproducing any real planet's geography: twins are tests (`PRINCIPLES §6`).
- A climate model beyond what the agents need: the existing climate (latitude belts,
  seasons, rain belts) is extended, not replaced.
- Interior convection simulated: the tectonic regime and heat flow are derived.

## Anti-goals

- A per-planet pipeline ("if Venus-like, do this") or features keyed to a world class.
- A stamp where a process should be (`fence #5`); today's shield and rift stamps are
  retired on worlds whose regime makes them by process.
- A baseline that survives to the final surface unchanged: if the basement shows as
  noise at the end, pass 2 or 3 is not acting.
- Tuning to one twin until the others or the drawn worlds suffer.
- Different worlds at different bake sizes (`PRINCIPLES §8`).

## Constraints

- Deterministic (`PRINCIPLES §9`); serial or at most 4 threads.
- Time: an Earth-like world at 512 within 60 s on this machine (52 s today), whatever
  passes run. Pass 1 at 128 a face; pass 2 at 256; pass 3 at the output's size, with a
  fixed number of steps per doubling.
- Every new world-file key in `src/core/params.cpp` with unit, range and effect
  (`PRINCIPLES §4`).
- No backward compatibility for looks; but catalogue and twin files get today's values
  pinned for any key whose default changes, so nothing moves unchosen.

## Approaches considered

- **A. One coupled run over all timescales:** rejected. Its step would be set by the
  fastest process (soil, frost) and its grid by the smallest (gullies, dunes), across
  hundreds of Myr: far over the time budget, and the fast agents would be averaged away.
- **B. Three passes by timescale and scale, each coupled inside (chosen):** slow
  processes that balance each other (uplift and incision) share a pass; fast ones run
  last, briefly, at full resolution, on what the slow ones left.
- **C. A pipeline per planet type:** rejected. It would make the four twins and nothing
  between them, and it is the per-class splatting the user rejected.

## The design

### Inputs

Existing keys, read by more of the passes:
- `body.rotation_hours`, `body.obliquity_deg`, `body.tidally_locked`, `body.season`
  (a snapshot: what the maps show; the passes use the year's mean and its swing);
- `star.insolation`, `star.spectral_type`; `composition.water`, `.atmosphere_bar`,
  `.atmosphere`, `.ice`; `body.age_gyr`, `.tidal_heating`, `.gravity`, `.radius_km`;
  `history.tectonics`, `.volcanism`.

New keys:
- **`body.year_days`** (Earth days, 0.1 to 1e6): the orbital period. Unset: from the star's luminosity (its spectral type), the
  insolation (giving the distance) and Kepler's third law with the star's mass.
- **`composition.crust_iron`** (FeO in the crust, weight %, 0 to 25; Mercury ~2, Moon
  highlands ~4, Earth's ocean crust ~10, Mars ~18): unset, from the world's size and how
  differentiated it is. It sets basalt against feldspathic highland rock, the dark
  minerals, and with an oxidising atmosphere, rust.

- **`history.water_lost`** (km of water as a global layer, 0 to 500) and
  **`history.air_lost`** (bar): what the world has lost since its early epochs. Unset,
  derived from size, gravity, insolation, the star's type and age (small, close-in, old
  worlds lose more; the user's choice, 2026-11-23). The early passes run with today's
  amounts plus these, so a Mars twin gets an early wet epoch unasked, and a world file
  can set it explicitly.

Drawn from the seed when a file leaves them unset (as `ecumene draw` does today), and
shown as "(derived)" by `ecumene derive`: day, tilt, year, tidal lock (near-certain
under strong tides or close to a dim star).

Derived physical conditions the passes share:
- **heat flow now and in the past** (`heat_now`, `heat_past`, as today);
- **surface temperature**: its mean by latitude, its daily swing (from the solar day,
  which combines rotation and year, and the air's damping), its seasonal swing (tilt,
  year length, thermal inertia);
- **where liquid water and where ice are stable**, by latitude and height;
- **wind strength**: from temperature contrasts (pole to equator, day to night), air
  density and gravity;
- **oxidising or reducing** air (as today).

### The tectonic regime

Derived, not keyed (`history.tectonics` still overrides): from heat flow, water and
surface temperature.
- **Plates:** heat with water to weaken the lithosphere (Earth).
- **Stagnant lid:** a single rigid shell; plumes raise bulges, cooling contracts the
  whole crust (Mars, Mercury, the Moon).
- **Episodic lid:** hot, dry and stiff at the top; stress builds and the lid
  overturns, flooding most of the surface in one era (Venus).

A world may change regime over its history (plates early, a lid later), so pass 1 and
pass 2 can differ. *(Builder's call, settled:)* each epoch runs one regime, not a blend;
within it, strength is continuous (plate activity scales the belts, heat scales the
plumes). A world between regimes gets them in sequence, not mixed, which avoids
artefacts where two drivers would overlap. `history.tectonics` still sets plate
strength and, at 0, forbids the plate regime.

### State fields

As phase 1 (`height`, `sediment`), plus:
- **`rock`**: the bedrock's kind, one per texel, from a fixed list: crystalline
  basement, feldspathic highland, basalt, arc volcanic, metamorphic, sedimentary rock,
  ice; with its **age** (when it formed or was last reworked);
- **`regolith`**: thickness of broken, weathered cover (soil on wet worlds, impact and
  thermal regolith on dry ones), distinct from transported `sediment`;
- **`hardness`**: derived from `rock`, its age and its weathering; it replaces today's
  random erodibility field (the noise stays, as variation within one rock kind).

### Pass 1: the basement

At 128 a face, before the main history.
- **Plate worlds:** an older epoch with its own plates (another seed stream): belts
  raised and worn, sutures and cratons left as rock kinds and as worn relief; the
  continental field it leaves is where pass 2's continents start.
- **Lid worlds:** plume bulges grown over time (not stamped), with radial and
  concentric fracturing from their load; global contraction leaves lobate scarps on
  old surfaces; the early heavy bombardment as impact basins in the rock record.
- **Episodic worlds:** an old deformed crust (tessera), then the overturn's flooding.
- Every regime: an early crust of the composition's kind (`crust_iron`).

What pass 1 leaves must be reworked by pass 2 wherever pass 2 is active; it shows only
where nothing later reached it (old shields, highlands, interiors).

### Pass 2: tectonics with slow erosion

At 256 a face over the regime's span (200 Myr on plate worlds, as today).
- **Plates** (phase 1, kept): belts in time windows, arcs as volcanic chains, bent
  uplift, isostasy; new ocean crust grows at ridges as basalt with a spreading fabric
  (abyssal hills across the spreading direction, from the plates' motion).
- **Lids:** bulges keep growing over plumes; wrinkle ridges on flooded plains; rifts
  and canyons where the bulge's load cracks the lid (Valles Marineris by process).
- **Episodic:** volcanic plains of nearly one age; coronae over plumes; wrinkle ridges.
- **Slow erosion** with it, where liquid exists: bedrock incision and deposition
  (phase 1's model), with hardness from `rock`.
- **Hot relaxation:** at high surface temperature, long-wavelength relief sinks back
  over time (Venus).
- Rock kinds change: sediment laid down becomes sedimentary rock with burial; collisions
  metamorphose; volcanism lays basalt or arc volcanics.

### Pass 3: the fast agents

At the output's size, over the recent past (a few Myr), on pass 2's result. Each agent
is switched on and scaled by the shared conditions, never by world class:

| Agent | On when | What it does |
|---|---|---|
| Water and soil | liquid stable, rain | fine channels, soil from weathering, hillslope creep, deltas, lakes |
| Ice | ice stable over land, a volatile to freeze | glaciers above the snow line: U-valleys, cirques, fjords; caps peak heights |
| Wind | an atmosphere, loose grains | dunes and sand seas where sediment and wind meet; deflation; smoothing |
| Frost and volatiles | a volatile near its frost point | polar caps and layered deposits following tilt; sublimation landforms |
| Thermal cracking | large daily swings, thin or no air | rock broken to regolith; boulders worn down; fastest on slow, airless worlds |
| Chemical weathering | by temperature, water, air chemistry | soil and clay where wet and warm; rust with oxygen and iron; gas-rock reactions on hot dry worlds |
| Impacts | always, scaled by age and air | young craters; impact gardening of regolith on airless worlds |

Agents read and write the state fields; the materials layer reads the result.

*(Builder's call, settled:)* pass 3 replaces phase 1's cascade (`run_history`'s
refinement from 256 to the output). The GPU crater stage stays: it is the impacts
agent's engine, and pass 1's record of the early bombardment. Flood lava moves into
passes 1 and 2 as volcanism in time. `rock_surface.comp` keeps colour, read from the
state fields rather than from noise and settings.

### Materials

`rock`, `regolith`, `sediment` and the agents' deposits give each texel's material
fractions, mostly one material a place, transitions as patch density (the old
phase 2's materials layer, now fed by real state).

### Acceptance

Each twin, by its signature processes:
- **Earth:** branching rivers to the texel; ranges along plate boundaries with old worn
  belts inland; sediment-filled basins; glacial troughs at high latitude; ocean floors
  with ridges, fabric and arcs. The measure in Earth's range.
- **Mars:** a highland-lowland split; a plume bulge with its radial cracks and a canyon
  system by process; ancient valley networks on old highlands; dunes in basins and
  craters; polar layered caps; rusted dust.
- **Venus:** no water erosion; volcanic plains of nearly one age with few, fresh
  craters; tessera highlands; coronae; wrinkle ridges; relaxed long-wavelength relief.
- **Mercury:** heavily cratered; intercrater and smooth volcanic plains; lobate scarps
  crossing craters; dark, low-iron crust; thermal regolith.

Judged by the user's blind rounds on lit globes (`PRINCIPLES §1, §2`), the terrain
measure where it applies, and the drawn-worlds sheet: its spread must not fall (2.396
on `phase1d-draw`), and drawn worlds must not collapse onto the four twins.

## Stages, each its own plan

| Stage | What | Judged through |
|---|---|---|
| 1 | Inputs: `year_days`, `crust_iron`, seed-drawn spin and orbit, the shared conditions; catalogue values pinned | derive reports; tests |
| 2 | Rock state: `rock`, `regolith`, `hardness` through phase 1's history; hardness replaces random erodibility | the Earth twin unchanged or better; a blind round |
| 3 | Pass 1 and the regime: basement for plates, lids, episodic | Earth twin interiors and ocean floors; a blind round |
| 4 | Pass 3's framework and Earth's agents: water and soil, ice | the Earth twin and wet drawn worlds |
| 5 | Mars: lid tectonics by process, wind, frost, an early wet epoch | the Mars twin and dusty drawn worlds |
| 6 | Venus: episodic overturn, coronae, hot relaxation, gas weathering | the Venus twin and veiled drawn worlds |
| 7 | Mercury: contraction, thermal cracking, impact gardening, low-iron crust | the Mercury and Moon twins, airless drawn worlds |
| 8 | Materials from the state; then cold moons (frost, tidal cracks) and lava flows | Pluto, Europa, Enceladus, Io |

Each stage ends with the twins' and the drawn sheet's renders, and a blind round
before the next begins.

## Left to the builder

- Every rate and threshold (regime boundaries, agents' gates and rates, epoch spans),
  tuned on sheets and rounds with ledgered rulings.
- How many steps each pass takes within the time budget, and whether pass 3 or any
  part of it runs on the GPU.
- The rock kinds' hardness values, and how weathering moves between them.
- How pass 1's older plates are drawn so they differ from pass 2's.
