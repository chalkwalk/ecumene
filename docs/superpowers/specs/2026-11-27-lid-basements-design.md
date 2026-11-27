# Stage 3b, lid basements: design

*2026-11-27. Implements the roadmap's stage 3b (Worlds made in three passes): pass 1
for stagnant and episodic lids, and for worlds with plates then and a lid now. Scope
and approach chosen with the user: the bulges replace the volcano and canyon stamps,
and the build is a hybrid, as impacts in time was (approach C below).*

## Intent

Stage 3a gave plate worlds a basement: an older epoch of plates under today's
continents. Worlds without plates have none. Today a dry lid world (Mars, Mercury,
Venus, the Moon) runs no history at all (`history_on` needs a climate's rain or
continents), and its biggest landforms are stamps pressed onto finished terrain:
`rock.shields` drops a Gaussian bulge and cones (`src/rock/stamps.cpp`, `shields`),
`rock.rift` cuts a canyon by walking trenches east of them (`rift`). Both break
`fence #5` (stamping instead of growing).

The roadmap (the user, 2026-11-24): "Pass 1 for stagnant and episodic lids, and for
worlds with plates then and a lid now (Venus, drawn worlds that lost their water):
an old plate-made crust under the lid's resurfacing." The three-passes spec's pass 1
for lids: "plume bulges grown over time (not stamped), with radial and concentric
fracturing from their load; global contraction leaves lobate scarps on old surfaces;
the early heavy bombardment as impact basins in the rock record" (the basins are
done: impacts in time). For episodic worlds: "an old deformed crust (tessera), then
the overturn's flooding".

The user (2026-11-27) chose to go further than pass 1 alone: **the bulges replace the
stamps**, so Mars's volcanoes grow from its plume and its canyon opens where the
bulge's load cracks the lid, now, not in stage 5.

Success, judged on lit globes (`PRINCIPLES §1`) against the real bodies
(`PRINCIPLES §6`: twins are tests, not targets):
- Mars: a broad bulge thousands of km across and several km high, with volcanoes on
  it whose surfaces are young (few craters); grabens radial to it and some concentric
  around it; a canyon system on its flank, opened by its own stress.
- Mercury: lobate scarps hundreds of km long and up to ~1-3 km high, spread over the
  whole old surface in many orientations, cutting across craters older than them.
- The Moon: a few small, young scarps; nothing else new.
- Venus: tessera highlands (old, crumpled crust, ~8-10 % of the surface) standing
  above volcanic plains of nearly one age.
- Earth and other plate worlds: unchanged.

## Goals

1. **A history on every lid world.** A world whose regime (`regime_basement`,
   `regime_now` in `src/core/derive.cpp`) is a lid in either epoch runs the history,
   dry or not. Its pass 1 runs at `BASEMENT_N` (128) as 3a's does; pass 2 at 256.
   On a dry world the history has no rain: erosion and creep are nil (as already
   ruled in 3a), and what moves the ground is the lid processes below and the carves.
2. **Plumes that grow bulges.** Under a stagnant lid, plumes stay put. Each plume
   lifts a broad swell that grows over the epochs, and erupts: lava piles up at its
   vents as shield volcanoes (basalt, formed at its time, so young surfaces with few
   craters). Their count and vigour come from the world's heat (today's derivation of
   `shields` from heat, and `SHIELDS_LID`: none on plate worlds, whose plates would
   carry a volcano off as a chain). The bulge and its volcanoes load the lid, which
   flexes: a moat and a peripheral rise around the load.
3. **Fractures from the load.** The flexure's stresses crack the lid: grabens radial
   to the load on and beyond its flanks, concentric ones where the stress turns
   (Banerdt et al. 1992; Phillips et al. 2001 for Tharsis). Each crack is recorded as
   a **fracture**: a dated line (its path, width, throw, kind) in the history's
   output.
4. **A canyon by process.** Where the radial extension on the bulge's flank is
   greatest, grabens open further and the floor collapses into a trough system with
   side canyons (Valles Marineris's tectonic origin; its widening by wall collapse
   where the history wears walls). The broad trough is in the history's terrain
   (it is tens to hundreds of km wide); its fine walls are drawn by the bake.
5. **Contraction.** A cooling world shrinks (Mercury's radius by ~5-7 km,
   Byrne et al. 2014; the Moon's by ~0.1 km recently, Watters et al. 2010; Mars by
   ~1-3 km). The strain is released as thrust faults: lobate scarps, recorded as
   fractures of the thrust kind, with a throw from the strain and a length from the
   lid's thickness. They form late on old crust, so they cut the craters made before
   them; craters after them land on them.
6. **Episodic lids.** An old crust deformed into tessera (folds crossed by later
   extension), then the overturn floods the lows: the existing lava flood
   (`flood()` in `src/rock/rocky.cpp`), now dated by the overturn's age, leaves the
   tessera as highlands standing above the plains.
7. **Plates then, a lid now.** A world whose basement regime is plates and whose
   present is a lid (Venus, drawn worlds that lost their water) runs 3a's plate
   basement first; the lid's processes and resurfacing come after, and the tessera is
   that old plate-made crust, deformed, where the flood left it standing.
8. **The bake draws the fractures.** Grabens and scarps are drawn at the bake's size
   from the history's fracture record, worn by their age and the ground they cross
   (as post-history craters are: `wear` from gardening and the history's measured
   lowering), and erased where a younger surface (lava, the flood) formed after them.
9. **Rock state.** Volcanoes and flood lava are basalt dated by when they formed;
   tessera keeps its old crust's kind and age; the canyon's floor exposes older rock
   (it cuts down, it does not lay down).
10. **`ecumene derive` reports** each epoch's plumes, the contraction (km of radius),
    and the expected scarps.

## Non-goals

- Coronae, wrinkle ridges on flooded plains, hot relaxation of long-wavelength
  relief, gas weathering (stages 5 and 6).
- Mars's early wet epoch and its valley networks (stage 5); the dichotomy, which keeps
  its own key (`rock.dichotomy`).
- Mercury's low-iron crust and thermal regolith (stage 7).
- Plates moving the surface sideways; a plume track under a moving lid.
- Icy moons' tectonics (lineae, chaos), which keep their own models (stage 8).

## Anti-goals

- **Stamping** (`fence #5`): a bulge, volcano, canyon or scarp that does not grow
  from its cause and change with the world's heat, size, gravity and age.
- **Tuning to Mars** (`PRINCIPLES §6`): one bulge with five volcanoes and a canyon to
  its east is Mars's outcome, not a default. Random lid worlds must differ: several
  small plumes, or none; scarps where a world has shrunk.
- **A per-planet pipeline** ("if Mars-like, do this"): one model, its strength from
  heat, size and regime.
- **Plate worlds changed**: Earth's twin and golden stay as they are.
- **Slow lid bakes**: each lid twin at 512 within 60 s, as Earth's (today the Moon
  takes ~23 s, with no history).

## Constraints

- Keys in `src/core/params.cpp` with unit, range and effect (`PRINCIPLES §4`);
  `docs/parameters.md` regenerated.
- Existing world files keep working: `rock.shields` and `rock.rift` keep their meaning
  of "how much" — `shields` as the volcanoes' count or vigour, `rift` as the canyon's
  strength (0: no canyon even where the stress allows one) — mapped onto the process
  so a file that set them keeps its intent.
- Deterministic by seed; the fracture record the same at every bake size (it is the
  history's, like the carves).
- The held-history key covers every new input.
- History at 256 stays 256, pass 1 at 128; the moon golden hash (`CLIMATE_OFF_GOLDEN`)
  will change once and is re-pinned with the new value recorded.
- Builds `-j4`; bakes and tests on the shared machine at its load.

## Approaches

- **A. All in the CPU history.** Bulges, volcanoes, fractures, canyon, scarps and
  flood at the history's grid. Simplest and fully coupled, but a texel there is
  ~21 km on Mars and ~15 km on the Moon: grabens a few km wide and Mercury's scarps
  blur into bands.
- **B. GPU kernels at the bake's size.** Sharp everywhere, but separate from the
  history: no wear by it, no dating of the ground for craters; the most new code, and
  closest to stamping again.
- **C. Hybrid (chosen, 2026-11-27).** The history grows the broad things at their
  times (bulges, volcanoes, the canyon's trough, tessera, the flood's age) and records
  each crack and scarp as a dated line; the bake draws the lines at its size, worn by
  their age, as it draws post-history craters. Keeps the processes in the history and
  the fine features sharp; costs a new record (fractures) carried from the history to
  the bake, and a history run on every lid world.

## Decided

- Scope: pass 1 for all three lid cases, and the bulges replace the `shields` and
  `rift` stamps (the user, 2026-11-27). The other stamps (`valleys`, `calderas`,
  `lineae`) are not touched.
- Approach C (the user, 2026-11-27).
- A stagnant lid's processes run through both epochs (pass 1 and pass 2): its plumes
  and contraction do not change with the epoch, only with the heat.
- The flood stays the existing `flood()`, at the bake's size; the history gives it
  its age and, on episodic worlds, the tessera it leaves standing.

## Decided after the builder check (Claude's calls, for the user to check)

1. **Order in the bake.** The history's terrain (bulges, volcanoes, the canyon's
   trough, tessera) is upsampled first, as on plate worlds; the flood then runs at
   the bake's size on that terrain, as today, filling broad lows only. Bulges and
   volcanoes stand above it; the tessera is what the flood leaves standing. The
   flood's level keeps today's rule (`rock.volcanism`'s share), its age the
   overturn's on episodic worlds.
2. **What switches on for a dry lid world.** Everything a history brings on a wet
   world: the carves, exposure from the body's age, surface ages by place, the
   held-history key. Wear on a dry world is gardening plus the history's measured
   lowering, which is nil without rain (impacts in time's rule, unchanged).
3. **The stamps go.** `shields()` and `rift()` are removed. `rock.shields` sets the
   plumes' vigour: 0 means no plumes at all (a file that said "no shields" keeps
   no bulge); its value scales the eruptions, so a file's "5" means about Mars's
   volcanic load, not five stamped cones. `rock.rift` scales the canyon's opening;
   0 means none, and it never forces a canyon where the stress does not crack.
4. **One time axis.** Fractures, carves and post-history craters all carry ages in
   Myr before the present. A crater older than a fracture is cut by it; a younger
   one lies over it. The fracture record is the history's own output, so it is
   bit-identical at every bake size (as the carves' are).
5. **When the lid begins.** A stagnant lid runs its plumes and contraction through
   pass 1 and pass 2. On a plates-then-lid world the switch is at pass 2's start:
   pass 1 is 3a's plate basement, its crust is deformed into tessera at the switch,
   and the lid's processes and the overturn follow in pass 2.
6. **The budget.** If a lid twin's 512 bake misses 60 s, the builder may coarsen
   (pass 1 at 64, fewer flexure solves, scarps on a coarser grid) and ledgers the
   ruling; a miss that remains is reported, not hidden.
7. **Goldens.** `CLIMATE_OFF_GOLDEN` (the Moon) changes and is re-pinned with the
   value recorded; `BASEMENT_OFF_GOLDEN` (a plate world's history) must not change.

## Left to the builder

- The plume model: count and placement from heat and size (`shields`'s derivation as
  the start), swell height and width, growth over time, eruption volume and vent
  spacing; cited sources for the scales (Tharsis ~10 km over ~5000 km; Elysium
  smaller; Venus's volcanic rises).
- The flexure: elastic lid thickness from heat and gravity, the moat and rise, and
  the stress field that decides where and which way it cracks; a cheap form that
  fits the 60 s budget (an axisymmetric thin-plate solution per load is enough).
- The canyon's trigger (an extension threshold) and how far its trough widens.
- Contraction's strain from heat and size, the scarps' spacing, length and throw,
  and their age range.
- The tessera's fabric (two crossing sets) and its area share from the regime.
- The fracture record's form, how the bake draws it (a kernel, or the stamp
  machinery's paths), and its wear.
- New keys, if any, and how `shields` and `rift` map onto the process.
- Tests and their thresholds within the ranges below.

## Acceptance

- **Grown, not stamped:** a lid world's bulge at the middle of its history is lower
  than at its end, and its volcanoes' surface age is younger than the plains around.
- **Fractures follow the stress:** around a bulge, the grabens' directions are mostly
  radial to its centre (most within ~20°), with a concentric set farther out.
- **Contraction:** a sweep of the contraction (or of heat) gives a scarp count that
  never falls; Mercury's twin shows scarps over its whole surface, the Moon's few.
- **Scarps cut craters:** a crater older than a scarp is offset by it; one younger
  lies on it unbroken.
- **The record is the history's:** the fracture record is identical at bake sizes
  128 and 512, and a held history over a sweep of the air keeps it.
- **Episodic:** Venus's twin keeps tessera highlands over ~5-15 % of its surface,
  older than its plains, and the plains of nearly one age.
- **Plate worlds unchanged:** Earth's twin bakes as before (its tests and golden
  pass unchanged).
- **Bake time:** each lid twin (Mars, Mercury, Venus, the Moon) at 512 within 60 s;
  Earth within its 60 s.
- **Drawn worlds:** the drawn sheet's spread does not fall, and drawn lid worlds do
  not all show one Tharsis.
- A blind round (old against new) of the Mars, Mercury, Venus and Moon twins and a few
  drawn lid worlds, each question with a line on what physics predicts.
