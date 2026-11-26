# Impacts in Time Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Craters from an impact flux in time: real ages, counts set by when each surface formed, the big old ones carved into the terrain history and shaped by it, the rest worn by the rock they hit, filtered by the air.

**Architecture:** A CPU module (`src/rock/impacts.*`) holds the lunar chronology, age sampling, saturation and the air filter. `crater_record` draws craters with ages in Myr; the big ones go to `run_history` as carves (before pass 2, or at their step), the rest are kept by surface age and worn per place before the existing `rock_crater` kernel draws them. Stats report survivors over 20 km from a CPU record that reaches below the drawable size.

**Tech Stack:** C++17, GLSL compute (SDL3 GPU), CMake/Ninja, ctest.

**Spec:** `docs/superpowers/specs/2026-11-25-impacts-in-time-design.md`

## Global Constraints

- Keys live in `src/core/params.cpp` with unit, range and effect; regenerate `docs/parameters.md` with `ecumene params --markdown > docs/parameters.md`.
- `history.crater_density` stays, as a multiplier on the flux's count (1: as the flux gives).
- Deterministic by seed; `MAX_CRATERS` stays (raising the smallest drawn crater as today).
- `CLIMATE_OFF_GOLDEN` changes once; re-pin it in the task that changes the Moon's record, with the new value in the ledger.
- History at 256 stays 256; the carve adds no steps.
- Earth at 512 bakes within 60 s (today 58–59 s).
- Builds `cmake --build build-mounty -j4`; never more than 4 jobs; check `uptime` before heavy runs.
- No stamping (`fence #5`): after its fresh shape, a crater changes only by the world's processes or by wear computed from its place and age.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **The Moon and other airless, historyless worlds** (the commonest path): still a saturated, lunar-looking record with maria and rays. Pinned by `moon_like` (Task 2).
2. **Ages at the edges** (`body.age_gyr` 0.01 and 10): the exponential term must not overflow or give a count past saturation. Pinned by `age_edges` (Task 1).
3. **Large worlds** (radius 20000 km): the CPU record that reaches 20 km must stay bounded in size and time. Pinned by `record_bounded` (Task 2).
4. **Held histories in sweeps**: carves are part of the history, so the held-history key must include the impact keys (age, rate, density) or a sweep of age reuses the wrong craters. Pinned by `held_key_impacts` (Task 3).
5. **Air at the edges** (0 bar and 300 bar): no NaN, smallest crater 0 with no air and below the planet's size with thick air. Pinned by `air_edges` (Task 1).

---

### Task 1: The chronology and the air filter (CPU)

**Files:**
- Create: `src/rock/impacts.hpp`, `src/rock/impacts.cpp`
- Create: `tests/test_impacts.cpp`
- Modify: `CMakeLists.txt` (add `impacts.cpp` to the core library; `add_executable(test_impacts …)`, `add_test(NAME impacts COMMAND test_impacts)`, as `test_climate` is)

**Interfaces:**
- Produces (namespace `ecumene::rock`):
  - `double n1_per_km2(double exposure_gyr)` — Neukum et al. 2001: `a (exp(b t) - 1) + c t`, a = 5.44e-14, b = 6.93, c = 8.38e-4; t clamped to [0, 4.5].
  - `double saturation_n1_per_km2()` — the equilibrium cap at D = 1 km, `SATURATION_N1 = 0.1` per km² (cite the source used in the code; Gault 1970 / Hartmann 1984 equilibrium at a few % of geometric).
  - `double craters_per_km2(double d_km, double exposure_gyr, double rate, double slope)` — `min(rate * n1(t), SAT) * d^-slope`.
  - `double sample_age_myr(double u, double exposure_gyr)` — inverse of the cumulative flux over [0, exposure] back from the present (u in [0,1): the share of the surface's craters younger than the result); bisection, 50 iterations.
  - `double smallest_crater_km(double bar, double gravity)` — `3 * (bar / gravity) / (92 / 8.87)` (Venus's ~3 km floor, linear in column mass); 0 for bar ≤ 0.
  - `constexpr double BREAKUP_SPAN = 3` — impactors whose crater would be between the smallest and 3× it break up (Task 2 makes clusters of them).

- [ ] **Step 1: Write the failing tests** in `tests/test_impacts.cpp`:
  - `flux_shape`: `n1_per_km2(4.0)` within 20% of 0.058; `n1_per_km2(3.0) / n1_per_km2(1.0)` between 2 and 5 (near-steady late); `n1_per_km2(4.2) / n1_per_km2(3.8) > 5` (steep early).
  - `age_monotone`: for t = 0.1 … 4.5 by 0.1, `craters_per_km2(10, t, 1, 2)` never falls.
  - `ages_early`: of 10000 `sample_age_myr((k + 0.5) / 10000, 4.5)`, more than 80% are older than 3500 Myr; all lie in [0, 4500].
  - `age_edges`: exposures 0.01 and 10: finite, ≥ 0, and ≤ `saturation_n1_per_km2() * 10^-2` at D = 10 km.
  - `air_edges`: `smallest_crater_km(92, 8.87)` within 5% of 3; `smallest_crater_km(1, 9.81)` between 0.01 and 0.1; `smallest_crater_km(0.006, 3.71) < 0.001`; `smallest_crater_km(0, 9.81) == 0`; `smallest_crater_km(300, 9.81)` finite and < 15.

- [ ] **Step 2: Run, expect fail**
  Run: `cmake --build build-mounty -j4` — Expected: build fails (`rock/impacts.hpp` missing). Create a header with the declarations and stub bodies returning 0; rebuild; `build-mounty/test_impacts` — Expected: `flux_shape`, `ages_early`, `air_edges` fail.

- [ ] **Step 3: Implement** the functions in `src/rock/impacts.cpp` with the constants above.

- [ ] **Step 4: Run, expect pass**
  Run: `build-mounty/test_impacts` — Expected: `impacts: passed`.

- [ ] **Step 5: Commit** — `rock: the lunar impact chronology and the air's smallest crater`.

---

### Task 2: Craters with real ages, kept by surface age, filtered by air

**Files:**
- Modify: `src/rock/rocky.cpp` (`Crater`, `crater_record`, the runs from line ~604, the crater packing ~632, `PARAMS`), `src/rock/rocky.hpp` (`RockyStats`)
- Modify: `src/core/derive.cpp` (the `craters`, `rays`, new `surface_age_gyr` and `impact_rate` keys), `src/core/params.cpp` (`history.impact_rate`), `docs/parameters.md`
- Modify: `shaders/rock_crater.comp` (reads wear, not age)
- Test: `tests/test_rocky.cpp` (new `impacts_tests`, mode `test_rocky worlds impacts`), `tests/test_world.cpp`

**Interfaces:**
- Consumes: Task 1's functions.
- Produces:
  - `struct Crater { Vec3 c; double radius, age_myr, wear, keep_draw; uint64_t id; bool cluster; }`. `wear` is in [0, 1] (0 fresh, 1 gone); Task 4 sets it per place. Until then, `wear = degradation * age_myr / 4500`.
  - `std::vector<Crater> crater_record(const CraterInputs &in, double rmin_drawn, double rmin_record, double *smallest)` with `struct CraterInputs { double R, rate, density, slope, largest_km, exposure_gyr, smallest_air_km; uint32_t seed; }`. It returns every crater down to `rmin_record`. The drawn subset is those ≥ the drawn smallest, with `MAX_CRATERS` applying only to the drawn subset. The CPU record is capped at `MAX_RECORD = 400000` by raising `rmin_record`.
  - RockParams: `impact_rate` (default 1, range 0–10), `surface_age_gyr` (default -1: the body's age), with `craters` now the count's multiplier (default 1).
  - `RockyStats`: `int craters_20km` (survivors ≥ 20 km across with wear < 0.75), `double surface_age_gyr`, `double smallest_air_km`.
  - `rock_crater.comp`: the second vec4 is `(wear, softness, relax, 0)`. `softness` and `relax` are 0 until Task 4. The `uDegrade` uniform goes.

- [ ] **Step 1: Write the failing tests** (`impacts_tests`, bakes at 256 — the CPU record reaches 20 km at any bake size — run through `rocky_description(load_world(...))` of the twins):
  - `moon_like`:
    - Moon twin `craters_20km` within a factor 2 of the expected highland count. That count is `craters_per_km2(20, 4.5, 1, slope) × 0.83 × area`, where 0.83 is the share outside `more`'s lowland channel.
    - Crater density over 20 km on the lowland channel is at most 1/3 of the highlands'.
    - `st.bright > 0`.
  - `venus_count`: Venus twin, expected count of craters ≥ 3 km over the whole sphere between 600 and 1500 (from the record before the drawn cut); `smallest_air_km` within 10% of 3; no record crater below it.
  - `earth_seafloor`: Earth twin (needs history): no surviving record crater ≥ 20 km whose centre's `formed_myr` age is under 200 Myr and below the final sea.
  - `age_monotone_bake`: Mercury twin at `body.age_gyr` 1, 2, 3, 4.5: `craters_20km` never falls.
  - `record_bounded`: radius 20000 km, a world file's `body.radius_km`: `crater_record` returns ≤ 400000 craters, in under 2 s of CPU.
  - `test_world.cpp` `derive_impacts`:
    - Venus twin's derived `surface_age_gyr` lies between 0.3 and 0.8.
    - Moon twin's is 4.5.
    - Earth twin's `craters` is 1 (it is no longer cut by plates).

- [ ] **Step 2: Run, expect fail.** Run: `build-mounty/test_rocky worlds impacts; build-mounty/test_world` — Expected: build fails on the missing stats fields; with them stubbed, `venus_count`, `earth_seafloor` and `derive_impacts` fail.

- [ ] **Step 3: Implement.**
  - **`crater_record`:**
    - Shells as today, each shell's expected count from `craters_per_km2` over the sphere's area × `density`.
    - Each crater's `age_myr = sample_age_myr(u, exposure)`.
    - Drop the "great basins are all old" rule; the flux does it.
    - Below `smallest_air_km` × 1/2 in radius: none.
    - Between that and `BREAKUP_SPAN`×: the crater becomes a cluster. It is replaced by 3–6 craters, each of radius `r / sqrt(k)`, scattered within 2 r, marked `cluster` (shallower, in Task 4).
  - **Surface age:**
    - Per texel, from `History::state.formed_myr` when the history runs. Otherwise `surface_age_gyr` everywhere: its default is the body's age, and `derive` sets it for resurfaced lid worlds.
    - The derive mapping is `mix(age, LID_OVERTURN_GYR = 0.5, resurfaced)`, times `1 - smooth01(tidal / TIDAL_HEAT)` (Io → ~0).
    - A crater is kept only if `age_myr <` the surface age at its centre.
  - **Rays:** for craters younger than `rays × 4500` Myr, so `rock.rays` keeps its meaning as a share of the record's span.
  - **Flood:** happens between runs at `flood_time × exposure`. Craters older than that come before it, as today.
  - **`derive`:** no longer folds plates, resurfacing, air or water into `craters`.
  - **Golden:** re-pin `CLIMATE_OFF_GOLDEN` and note the old and new values in the ledger.

- [ ] **Step 4: Run, expect pass.** Same command — Expected: `rocky impacts: passed`, `world: passed`. Then the full `ctest --test-dir build-mounty` minus `rocky` (run `rocky` in Task 6): `ctest --test-dir build-mounty -E rocky` — all pass.

- [ ] **Step 5: Commit** — `rock: craters from the flux, by surface age, through the air`.

---

### Task 3: The big craters carved into the history

**Files:**
- Modify: `src/rock/history.hpp`, `src/rock/history.cpp` (`HistoryInput`, `History`, `run`, `run_basement`, `run_history`), `src/rock/rocky.cpp` (split the record; the held-history key), `src/rock/state.cpp/.hpp` if a helper is needed
- Test: `tests/test_rocky.cpp` (in `impacts_tests`)

**Interfaces:**
- Consumes: Task 2's `Crater`, `crater_record`.
- Produces:
  - `struct Carve { Vec3 c; double radius_km, depth_km, clock_myr; uint32_t index; }` (clock: the history's, pass 2 from 0 to 200 Myr, the basement's negative); `HistoryInput::carves` (vector).
  - `History::carved`: a vector of `{ uint32_t index; double fresh_depth_km, end_relief_km; }`, with each carve's relief at the history's end measured as its rim's mean height minus its floor's mean height.
  - In `bake_rocky`, a crater with `2 * radius ≥ 4 * (R π/2 / 256)` goes to the carves and not to the drawn record. Its `wear` for stats is `1 - end_relief / fresh_depth`.
  - The held-history key also hashes `d("age_gyr")`, `impact_rate`, `craters` (density) and `slope`.

- [ ] **Step 1: Write the failing tests:**
  - `basin_fill`:
    - Setup: Earth twin with a world-file seed. Inject one test carve through a `RockyDescription` field `test_carve` (radius 300 km, at the largest continent's centroid, clock -500 Myr).
    - Check: the mean sediment inside 0.8 r is more than twice the mean in the annulus 1.5–2.5 r.
  - `basin_breached`: same bake: at least one river texel (`History::river > 0.3`) crosses the rim circle.
  - `basin_fresh_dry`: the same carve with `rock.erosion = 0`: `end_relief / fresh_depth > 0.9`.
  - `held_key_impacts`: a held history from `body.age_gyr` 4.5 then a bake at 2.0: its land differs from its own free bake by < 1e-3 m (it re-ran).

- [ ] **Step 2: Run, expect fail.** `build-mounty/test_rocky worlds impacts` — Expected: `basin_fill`, `basin_breached` and `held_key_impacts` fail.

- [ ] **Step 3: Implement.**
  - **The carve profile:** the bowl and rim from `rock_crater.comp`'s fresh complex-crater profile, ported to CPU at history resolution. Depth is `deepest_crater_km(g)` capped by the profile's d/D.
  - **Wear before the run:** carves with clock < -(BASEMENT_SPAN + GAP) are applied to pass 2's `h` after the basement relief is added and after `standing` is taken. Their depth is first reduced by `exp(-(age beyond the run in Myr) × erosion × PRE_WEAR)`. The builder sets `PRE_WEAR` so that `earth_count` (Task 6) holds, and records it.
  - **Carves landing during a run:** carves at clock ≥ the basement's start land at their step inside `run` (an extra parameter `const std::vector<Carve> *carves`, applied when `now` passes their clock). Basement carves count only on continents, as the basement's relief does.
  - **The state:** inside 0.7 r, `rework(state, t, Rock::Basalt, now)` (the melt sheet). Between 0.9 r and 1.2 r, `regolith_km += 0.05 × depth`.

- [ ] **Step 4: Run, expect pass.** Same — Expected: `rocky impacts: passed`. Earth 512 bake time: `/usr/bin/time build-mounty/ecumene bake worlds/twins/earth_twin.toml --size 512 --no-exr -o /tmp/claude-1000/...scratchpad/e` ≤ 60 s.

- [ ] **Step 5: Commit** — `rock: the big old craters carved into the history, and shaped by it`.

---

### Task 4: Wear per place, and the target's material

**Files:**
- Modify: `src/rock/history.hpp/.cpp` (`History::lowered_km`), `src/rock/rocky.cpp` (wear per crater), `shaders/rock_crater.comp` (softness, relax, cluster)
- Test: `tests/test_rocky.cpp` (in `impacts_tests`)

**Interfaces:**
- Consumes: `History::state` (rock, regolith), Task 2's `Crater::wear`, `rock_erodibility`.
- Produces:
  - `History::lowered_km`: bedrock lowering per texel over pass 2, in km. It is accumulated in `run` from the worn amount passed to `wear()`.
  - **Wear per crater:**
    - `wear = 1 - exp(-(rate × k_rock × age_myr + GARDEN × age_myr) / depth_km)`, where `rate = lowered_km / 200 Myr` at the crater's centre and `k_rock = rock_erodibility(kind, age) × (1 + 2 s(regolith / 0.002))`.
    - `GARDEN` is the airless gardening rate: today's `degradation` per 4500 Myr, mapped so the Moon's look holds (`moon_like`).
    - Without a history, `rate = 0`.
  - **Packed into `rock_crater.comp`'s second vec4:**
    - `softness` = 1 on sedimentary or regolith-thick targets, 0 on hard ones. It makes bowls 1.3× wider and 0.7× as deep.
    - `relax` = icy crust (`ice ≥ 0.5`) × `smooth01(age_myr / 1000)` × warmth. It flattens the bowl and rim toward a palimpsest.
    - `cluster` craters are 0.5× as deep and irregular, with the profile's noise doubled.

- [ ] **Step 1: Write the failing tests:**
  - `wet_wears`: Earth twin against the same world with `rock.erosion` 0. The mean wear of the surviving record craters is higher on the wet one by at least 0.3.
  - `hard_keeps`: on the Earth twin, record craters on `Rock::Basement` keep lower wear (mean) than those on `Sedimentary`.
  - `ice_relaxes`: Europa twin (or Callisto) at 4.5 Gyr: the mean drawn crater depth over its fresh depth is under 0.6 for craters older than 2000 Myr. Measure it from the height map at the craters' centres against rims.

- [ ] **Step 2: Run, expect fail** — `build-mounty/test_rocky worlds impacts`: `wet_wears`, `hard_keeps` and `ice_relaxes` fail.

- [ ] **Step 3: Implement** as above.

- [ ] **Step 4: Run, expect pass**, plus `moon_like` still passing.

- [ ] **Step 5: Commit** — `rock: craters worn by the rock and weather they landed on`.

---

### Task 5: Crater lakes

**Files:**
- Modify: `src/rock/rocky.cpp` (a lake fill after the crater runs), `shaders/rock_surface.comp` (water over a lake), `src/rock/rocky.hpp` (`RockyStats::lake_share`)
- Test: `tests/test_rocky.cpp`

**Interfaces:**
- Consumes: the climate model's per-band rain and evaporation (`ClimateBands`, as `rock_surface.comp` reads them through the climate table), the final height, the crater record.
- Produces:
  - `std::vector<float> crater_lakes(const std::vector<float> &h, int n, const std::vector<Crater> &drawn, const std::vector<float> &wet, double sea_km)`. It returns a lake surface height per texel, NaN where there is no lake.
  - The fill is a spill-point (priority-flood) fill restricted to the inside of drawn craters whose band has rain > evaporation (`wet` > 0). It is uploaded as one more read buffer to `rock_surface` and drawn as the sea's water where the lake surface is above the ground.

- [ ] **Step 1: Write the failing test** `crater_lakes_wet_only`:
  - Earth twin: `lake_share > 0`, and every lake texel lies in a band with rain > evaporation.
  - Earth twin at insolation 1.4: lake share in the desert bands is 0.
  - The Moon: `lake_share == 0`.

- [ ] **Step 2: Run, expect fail.** **Step 3: Implement.** **Step 4: Run, expect pass**; bake time ≤ 60 s.

- [ ] **Step 5: Commit** — `rock: lakes in closed craters where it rains more than it dries`.

---

### Task 6: Acceptance on the twins, the report, docs, and the round

**Files:**
- Modify: `src/core/derive.cpp` (report lines), `tests/test_world.cpp`, `tests/test_rocky.cpp`, `DESIGN.md` (the craters section, ~line 217), `ROADMAP.md` (tick "Impacts in time"; open items), `docs/parameters.md`
- Create: `out/rounds/2026-11-2X-impacts.json` (out/ is not tracked)

- [ ] **Step 1: Write the failing tests:**
  - `derive_reports_impacts`: the Venus twin's `ecumene derive` output contains `surface ~0.5 Gyr`, `smallest crater 3 km (air)` and `craters over 20 km`.
  - `mars_dichotomy`: Mars twin `craters_20km` density on the highlands ≥ 3× the lowland channel's.
  - `earth_count`: the Earth twin's survivors over 20 km (`craters_20km` plus carves with relief > 0.25) lie between 10 and 100.

- [ ] **Step 2: Run, expect fail.** **Step 3: Implement** the report lines and any calibration (`PRE_WEAR`, `GARDEN`), each constant with its source or the test that pins it.
- [ ] **Step 4: Run the full suite:** `ctest --test-dir build-mounty --output-on-failure` → 100% passed. Bake time: Earth 512 ≤ 60 s.
- [ ] **Step 5: Renders:**
  - Rebake the scenarios into `bakes-impacts/` and `renders-impacts/`, with `out/scenarios-mounty/bake-climate.sh` copied to `bake-impacts.sh`. Also bake the twins: Moon, Mercury, Mars, Venus, Earth, Callisto.
  - Build the blind round (old main against new): the twins plus a drawn wet world, globe and bare.
  - **Every question carries a line on what physics predicts.** For example, "Venus: ~1000 craters, none under ~3 km, evenly spread"; "Earth: a few dozen large, worn structures on old continents, none on the sea floor".
  - Build it with `python3 /home/programming/blindweb/make_round.py <spec> /home/programming/ecumene-blind/<round>`.
- [ ] **Step 6: Commit** — `Docs: impacts in time built; its round decides`.
