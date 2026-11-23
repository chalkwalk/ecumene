# Random worlds that differ -- design

2026-11-22. Approved approach: A (below), in the order of §Steps.

## Intent

A random seed should give a wide spread of believable worlds, including ones nobody has
written a file for: "a new world we've never seen before" (the user). Work is ordered by
how much it widens the spread of random worlds, then of worlds beyond them.

Today a seed only moves features about. Every rocky and giant key has a realistic range
written down (`src/rock/rocky.cpp` PARAMS, `src/flow/giant.cpp` giant_params), but an
unset key takes its default; nothing draws from the ranges. The physical keys that should
shape a world (`body.age_gyr`, `history.*`, `composition.atmosphere`) are accepted and
unused. A world's character comes from 15 to 30 hand-set `rock.*` / `giant.*` knobs, and
several of those are one real world each (`sulfur`/`paterae` Io, `lineae`/`chaos` Europa,
`nitrogen`/`tholins` Pluto).

## Goals

1. Diversity is measured: a contact sheet of N random worlds, the greyscale test
   (`PRINCIPLES §7`), a spread number and a novelty number.
2. The physical description drives the look: what a world is (size, heat, age, tidal
   heating, ices, air, water, star) sets the low-level knobs, through documented
   relations (`PRINCIPLES §4`, `DESIGN.md §5`).
3. A seed draws a whole physical description from a plausible population, so
   `ecumene draw SEED` gives a world file for a world nobody wrote.
4. One-world switches become processes that appear wherever their conditions hold.
5. New processes are added in the order they widen the measured spread.

## Non-goals

- Realistic frequencies of exoplanets. The population is for variety; a sheet of
  mostly airless grey rocks would be true and useless.
- Backward compatibility: existing worlds may change (see below).
- A new renderer. Sheets use `tools/globe.py` (lit globes from the equirects); pbr_lab
  stays for close-ups and blind rounds.

## Anti-goals (a failure even if it runs)

- Variety as noise: knobs drawn independently, so lineae on a hot desert or lava seas on
  a snowball (approach B). Every drawn world must read as a place that formed.
- Variety in colour only: worlds that differ hue-wise but fail the greyscale test.
- Stamped novelty: a new kind as an overlay, not a process (`fence #5`).
- Tuning to one world: a relation that only makes Mars right (`PRINCIPLES §6`).

## Constraints

- One pipeline (`PRINCIPLES §11`); every new key in `src/core/params.cpp` with unit,
  range, effect (`§4`); `docs/parameters.md` regenerated.
- Reproducible from the world file alone (`§9`).
- Look changes judged on lit spheres (`§1`), blind where a pair can be made (`§2`).
- Shared machine: builds `-j4` in `build-$USER/`; sheets baked small (128) by default.
- Claude quota: work in the main session; no sub-agents unless a broad search pays.

## Approaches

- **A. Derive from physics (picked).** A seed draws a short physical description;
  derivation sets the knobs; one-world switches become conditioned processes. Most work
  up front; each later process multiplies variety instead of adding one preset.
- **B. Shuffle the knobs.** Draw each `rock.*` from its range. Runs today, but the
  variety is incoherent noise (anti-goal 1). Rejected.
- **C. New kinds first.** Striking showpieces, but random seeds never reach them
  unless authored. Kept as step 5, inside A, so new kinds appear in random worlds.

## Existing worlds may change

Decided by the user, 2026-11-22: there is no consumer yet, so no backward compatibility.
Derivation applies to every world file; an explicit low-level key still wins, as an
override. The real-world files keep their explicit knobs for now; step 2 adds twins with
physical keys only, as tests of how near derivation gets. Existing worlds whose look
moves are shown on sheets, and blind where it matters, like any look change. `look`
stays 1.

## Steps

### 1. Measure diversity

- `tools/sheet.py` (Python, beside `globe.py`): bakes a list of world files (or N drawn
  seeds once step 3 exists) at `--size 128`, renders each as a lit globe at two phases,
  and writes a contact sheet; `--grey` writes the greyscale, contrast-matched version.
- Structure features per world, from the greyscale globe and the height map: contrast,
  fine-texture spectrum slope, feature density (edges per area), relief range,
  banding (zonal vs. isotropic energy), lit-limb profile. Normalised over the sheet.
- Two numbers: **spread** (mean pairwise distance in feature space) and **novelty**
  (each world's distance to its nearest neighbour among `worlds/**`, the known worlds).
  Metrics explain, eyes decide (`§2`): every step's change is shown as a sheet.
- Baseline today: a sheet of 24 seeds of `worlds/grey.toml` plus the catalogue.

### 2. The physical description drives the look

Lift into derivation, each relation in `params.cpp` and `DESIGN.md §5`:

| Physical | Drives |
|---|---|
| `body.age_gyr`, `history.crater_density` | `craters`, `degradation`, `rays`, `flood_time` |
| internal heat (radius, age) + `body.tidal_heating` (new; Io = 1) | `volcanism`, `shields`, `paterae`, `flood_time` |
| `history.tectonics` (default from heat and water) | `continents`, `rift`, `roughness` |
| `composition.ice` (new; 0 rock to 1 ice; default from insolation, the ice line) | `ice`, `albedo`, shell processes |
| air, water, temperature | `dust`, `rust`, `caps`, `clouds`, `dust_storms`, `valleys`, `erosion` |
| `composition.atmosphere` | `rust` (oxidising), haze tint, the lab's air |
| giants: insolation, internal heat, age | `turbulence`, `storms`, `activity`, `haze`, rings' chance and age |

Explicit history keys override their defaults. Twins of Moon, Mars, Mercury,
Callisto (physical keys only) are baked beside their hand-tuned files: how near derivation
gets is a test, not a target (`§6`).

### 3. Draw whole worlds

`ecumene draw SEED [-o FILE]` writes a world file of physical keys only.
The draw, in formation order: star type, then the body's class (stratified, equal
weights: airless, icy, dusty, wet, volcanic, veiled, giant), then size and gravity within
the class, insolation, ices from the ice line, air kept or lost (escape: gravity against
temperature), water, age, tidal heating (a chance of being a moon of a giant), tidal
locking (likely for close orbits of M dwarfs), rotation, obliquity. Each draw is
conditioned on the earlier ones, so a world is coherent. `tools/sheet.py --draw N`
sheets N seeds.

### 4. One-world switches as processes

Conditions replace the switches, the switches stay as overrides:
- tidal heating -> volcanism, paterae; sulfur where dry and sulfur-rich (Io-like)
- ice shell over an ocean (ice, tidal heating, mid temperature) -> lineae, chaos
- cold enough for nitrogen ice (< ~60 K) -> the convecting sheet in the deepest basin;
  tholins where a haze falls out
So a tidally heated, ice-shelled, ringed moon with thin CO2 air can be drawn.

### 5. New processes, by measured gain

Candidates, ordered by how far each moves the sheet's spread and novelty when tried:
methane and ethane seas under a haze; sand seas (ergs) on dry worlds with air; glacial
carving and fjord coasts; hycean worlds (an ocean under hydrogen); cryovolcanism; salt
and evaporite flats; carbon and iron worlds. Each is a process in an existing layer
(`§11`), with its blind round.

## Decided by the user

- Approach A, steps in the order above; diversity of random worlds first, then beyond.
- No backward compatibility while there is no consumer: existing worlds may change.

## Calls made in this design (check these)

- The population is stratified by class, not realistic frequencies.
- Sheets use `tools/globe.py`, not pbr_lab; pbr_lab for close-ups and blind rounds.
- Novelty is distance to the nearest known world in `worlds/**`.
- New physical keys: `body.tidal_heating` (Io = 1) and `composition.ice` (0 to 1).
- `ecumene draw` writes physical keys only, so later derivation improvements reach
  drawn worlds.

## Left to the builder

The relations' constants, the population's distributions, the feature set's details,
all tuned on sheets; where in the code derivation lives (a `derive` step before
`rocky_description` and the giant derivation is the natural place).
