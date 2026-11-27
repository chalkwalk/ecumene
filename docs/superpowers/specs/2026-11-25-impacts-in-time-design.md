# Impacts in time: design

*2026-11-25. Implements the roadmap's "Impacts in time" (Worlds made in three
passes). Approach chosen with the user: C, a hybrid — the big old craters go into
the terrain history, the rest land after it, worn by the rock they hit.*

## Intent

Today a rocky world's craters come from one number. `derive` turns the body's age
into a crater density (`1 - exp(-age / 1.5 Gyr)`), cuts it by tectonics,
resurfacing, air and water, and the bake draws a power-law record whose ages are
abstract (0 to 1). A plate world gets none at all; the crater record never meets
the terrain history, whose rain, rivers, sea and mountain belts shape everything
else.

The user (2026-11-24): an impact flux that falls over the system's life, a heavy
early bombardment decaying roughly exponentially as the debris is swept up, then a
low near-steady rate (the lunar chronology's shape). "It sets how many craters a
surface has and how old they are from when that surface formed: an old one
saturated with basins, one remade 1 Gyr ago only the recent few." Craters are worn
by the world: where it wears, small and old craters go and large early basins
linger as subdued rings; with no erosion, all stay. And (2026-11-25): "the air
filters them: thick air stops small impactors and breaks up middling ones (Venus
has no craters under ~3 km, and clusters of small ones), thin air (Mars) little."

On the approach (2026-11-25), the user worried that wearing craters by age alone
"will miss the structure that the craters interacting with tectonic and water
geology would yield, especially with differing materials". Hence the hybrid: the
craters large enough to matter to the landscape are carved into the history and
shaped by it.

Success, judged on lit globes (`PRINCIPLES §1`) and against real bodies'
counts (`PRINCIPLES §6`: twins are tests, not targets):
- the Moon's highlands saturated, its maria with a few times fewer craters;
- Mars's southern highlands heavily cratered, its northern plains far less;
- Venus with about a thousand craters, none small, spread evenly;
- Earth with a few dozen large worn structures, mostly on its old continental
  crust; its sea floor keeps what the water lets through (amended 2026-11-26,
  the user: the deep sea filters small impactors only, so a 20 km crater can
  form under 4 km of water, as Eltanin and Mjølnir did; Davison & Collins 2007);
- old basins on a wet world that read as part of its landscape: filled with
  sediment, rims breached by rivers, flooded by the sea, lifted by belts.

## Goals

1. **An impact flux in time.** The cumulative number of craters at least 1 km
   across per km², over time t (Gyr) since the system formed, follows the lunar
   chronology (Neukum, Ivanov & Hartmann 2001):
   `N1(t) = a (exp(b t) - 1) + c t` run backward from the present, with
   a = 5.44e-14, b = 6.93, c = 8.38e-4, for exposure ages up to the body's age.
   Its size distribution stays the existing power law (`rock.crater_slope`).
   A world's rate relative to the Moon's is a new key, `history.impact_rate`
   (default 1: the inner system's; see "Decided").
2. **Craters from when each surface formed.** A crater can exist at a place only
   if it is younger than the surface there. The surface's age comes from the rock
   state's `formed_myr` where there is a history (young ocean floor, old cratons,
   new sediment, belts reworked), and from the world's resurfacing where there is
   none (a lid world's global lava age; the flood's age where it flooded).
3. **Each crater has a real age** in Myr before the present, drawn from the flux
   over the surface's exposure. Rays, bright floors and freshness follow the age
   (rays fade over ~1 Gyr on an airless world) in place of `rock.rays`'s share.
4. **The big old craters go into the history** (approach C). Every crater about
   four history pixels across or more (history_n 256: ~160 km on Earth, ~45 km on
   the Moon) is carved into the crust at its time: before the run if it is older
   than the run's start, or at its step if it lands during the basement epoch or
   pass 2. From then the history's own processes shape it — rain wears its rim,
   sediment fills its floor, rivers breach it, the sea floods it, belts lift and
   warp it, new ocean floor erases it. Their state is set too: the floor's rock
   becomes melt sheet (basalt-like, `Rock::Basalt`, formed at its time), the rim
   breccia (regolith).
5. **The rest land after the history**, as today's crater runs do, but each worn
   by its own place: the erosion the history measured there (lowering per Myr),
   the rock's hardness and loose cover, over the crater's age. Soft sediment and
   rainy land lose craters fast; hard, old, dry crust keeps them. Airless worlds
   wear by impact gardening alone (today's `degradation`, now per Myr of age).
6. **Material shapes the crater**: an icy crust relaxes (old large craters flatten
   to palimpsests, faster when warmer); a soft target (sediment, regolith) makes
   wider, shallower bowls; a crater whose floor lies below the sea is part of the
   sea; on a wet world a closed crater holds a lake where the climate's rain
   exceeds its evaporation (filled to its spill point).
7. **The air filters impactors**: below a smallest crater set by the air's column
   mass (Venus ~3 km, Earth ~tens of metres to ~1 km for stony bodies, Mars a few
   metres), no craters; just above it, impactors break up into clusters of small,
   shallow, irregular craters; thick air also adds dark radar-like parabolas only
   if a renderer can use them (not now).
8. **`ecumene derive` reports it**: the surface's age, craters over 20 km
   expected, the smallest crater the air allows.

## Non-goals

- Plates carrying terrain sideways (craters sheared by faults); our plates lift
  and sink, they don't move the surface. Pass 3's work.
- Rivers carrying small post-history craters' rims away in the simulation; their
  wear is by rate, not simulated. Pass 3's impacts agent may take over the recent
  end later.
- Ejecta blankets as layers in the rock state, central-peak mineralogy, impact
  melt chemistry beyond the floor's kind.
- Secondary-crater fields and crater chains (tidal breakup); later.
- Giant impacts that reshape a hemisphere (the dichotomy keeps its own key).

## Anti-goals

- **Stamping** (`fence #5`): a crater pressed onto finished terrain that ignores
  what it landed on and what came after. The crater's fresh shape is an event;
  everything after is wear by the world's own processes.
- **Tuning to the Moon** (`PRINCIPLES §6`): the chronology is lunar because it is
  the one measured; worlds differ by their surface ages, air, rock and wear.
- **A plate world with fresh lunar craters**, or a Venus with small ones.
- **A slower bake**: Earth at 512 stays within its 60 s (today 58–59 s).

## Constraints

- Keys live in `src/core/params.cpp` with unit, range and effect (`PRINCIPLES
  §4`); `docs/parameters.md` regenerated.
- Existing world files keep working: `history.crater_density` stays, as a
  multiplier on the flux's count (1: as the flux gives) — a world file that set
  it keeps its intent of "more" or "fewer".
- Deterministic by seed; the crater cap (`MAX_CRATERS`) stays, raising the
  smallest crater as today.
- The moon golden hash (`CLIMATE_OFF_GOLDEN`) will change; that is expected and
  re-pinned once, with the new value recorded.
- History at 256 stays 256; the carve adds no steps.
- Builds -j4; bakes and tests on the shared machine at its load.

## Approaches

- **A. Wear from time.** Every crater placed after the history, worn by its age
  times a world-wide erosion rate. Cheapest; ready now. Rejected on its own: it
  misses how craters meet the landscape — sediment fill, breached rims, belts,
  the sea, different rock (the user's worry).
- **B. Craters inside the simulation.** Every impact lands during the run.
  Most faithful for the recent part, but the run covers only the last ~900 Myr
  (basement epoch, gap, pass 2) of ~4.5 Gyr, and small craters are below its
  grid; it waits on pass 3.
- **C. Hybrid (chosen).** B for what the history can resolve (the big craters,
  at their times), A for the rest but worn per place by what the history measured
  and the rock's own hardness. Keeps the interactions that shape landscapes, costs
  little (a few hundred carves at most), and leaves pass 3 to take over later.

## Decided

- **Chronology**: Neukum et al. 2001 lunar N(1 km), as above; the size
  distribution stays the existing power law (a production function with its
  bends is later).
- **`history.impact_rate`**: a world's flux relative to the Moon's. Default from
  the world's place: 1 for inner-system bodies; the builder sets the derivation
  only if a cited scaling is at hand (Mercury ~1.5–2, Mars ~1–2 per Ivanov 2001),
  else 1 everywhere and the key alone.
- **Surface ages without a history**: a lid world's resurfacing (today's
  `resurfaced` in `derive`) becomes an age: fully resurfaced now → its last
  overturn's age (Venus ~0.5 Gyr); the flood's area gets `flood_time` as an age.
- **The carve's size cut**: about four history pixels across.
- **Materials**: melt sheet floors as basalt, rims as regolith in the state; ice
  relaxation by age and warmth; soft targets wider and shallower.

## Decided after the builder check (Claude's calls, for the user to check)

1. **Old crust's age.** The state's start ages stand as surface ages: crust
   older than the history formed at the body's age, or at `initial_rock`'s
   -2000 Myr for continental basement (both before the history's clock starts).
   Exposure alone would give Earth's cratons a dense record; wear (5) removes it,
   so Earth keeps only big worn structures. Pre-run craters are carved into the
   crust before the basement epoch (or before pass 2 on worlds without one), so
   the whole run wears them; craters landing during an epoch are carved at their
   step.
2. **One record per crater.** A crater carved into the history is not drawn
   again by the bake: its shape at the bake's size is the history's, upsampled,
   with the bake's usual fine detail. Rays and bright floors apply only to
   post-history craters (a carved crater is old by construction). The bake's
   record is the post-history craters only, so nothing doubles.
3. **Counting.** Tests count from the crater records, which come back in the
   bake's stats: each carved crater with its relief at the history's end against
   its fresh depth (it counts while it keeps more than a quarter), each
   post-history crater with its wear. Regions: the existing lowland channel
   (`more`'s z: maria, the dichotomy's north) against the rest; the sea floor by
   the state's `formed_myr` and the final sea.
4. **Per place.** Post-history craters are drawn for the whole sphere at the
   oldest surface's exposure, then each is kept only if it is younger than the
   surface at its centre (rejection); `MAX_CRATERS` caps the draw before
   rejection, raising the smallest crater as today. Earth's young sea floor
   empties by this rule.
5. **Wear over time.** The history's measured lowering rate at a place is
   extrapolated over a crater's whole age (the climate assumed as now). Wet old
   highlands lose their small craters, which is Earth's case.
6. **Keys.** `rock.craters` stays as the count's multiplier (1: as the flux
   gives); `derive` sets it from `history.crater_density` when a world file gives
   one, else 1, and no longer folds in tectonics, resurfacing, air or water —
   surface ages, the air filter and wear now do that. `rock.rays` and
   `rock.flood_time` are read as ages (rays: younger than `rays` × 4.5 Gyr …
   the builder maps them so existing files keep their look's intent).
7. **The sea.** The final sea level decides which craters are under water; a
   post-history crater lands on the final terrain.

## Left to the builder

- The exact air filter curve (column mass to smallest crater) and the breakup
  band's width, calibrated to Venus's ~3 km floor and its cluster craters, Earth's
  and Mars's records, with sources cited in the code.
- How a crater is carved into the history's crust (reuse the crater profile the
  stamping kernel already draws, at history resolution) and how a step's carve is
  scheduled.
- The per-texel erosion rate measured from the history (lowering over its span)
  and how hardness and regolith scale wear.
- The lake fill (a spill-point fill of closed crater floors) and where its water
  shows in the surface maps.
- Tests (below) and their thresholds within the stated ranges.

## Acceptance

- **Counts** (a 512 bake; craters over 20 km): the Moon twin's highlands
  saturated and its maria several times fewer; Mercury like the Moon's
  highlands; Mars's south several times its north; Venus 600–1500 in all, none
  under ~3 km, spread evenly; Earth 10–100, the sea filtering a real share
  of those on sea floor younger than 200 Myr (amended 2026-11-26).
- **Monotone in age**: a sweep of `body.age_gyr` gives a crater count that never
  falls, rising steeply in the first Gyr.
- **Wear**: on a wet world, an old big basin's floor holds more sediment than
  its surroundings, and a river leaves it through its rim; with erosion off the
  same basin is fresh.
- **Air**: a sweep of `composition.atmosphere_bar` raises the smallest crater.
- **Bake time**: Earth 512 within 60 s.
- A blind round (old against new) of the twins and a drawn wet world, each
  question with a line on what physics predicts.
