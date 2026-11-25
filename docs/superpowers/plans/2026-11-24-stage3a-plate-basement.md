# Stage 3a: The Regime and the Plate Basement Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every rocky world knows its tectonic regime in each epoch. Plate worlds get an older epoch of their own plates that leaves worn belts, sutures and cratons inside today's continents, and ocean floors that deepen with age away from their ridges. Together these end the bland continental interiors and the flat ocean floors.

**Architecture:**
- `derive` gains `Regime` and `regime_basement` / `regime_now`, from the heat, the water and the surface temperature. `history.tectonics` still overrides.
- A new pass 1, `run_basement` (`src/rock/basement.{hpp,cpp}`), runs at 128 a face before the history. It uses older plates (another seed stream) over the same continental field, and the same uplift-and-erosion loop as pass 2.
  - It returns relief and a rock state, carried up to 256.
  - Pass 2 starts from them: they are added to its height, and they replace `initial_rock`'s continental part.
- In pass 2 the ocean crust's depth comes from its age. The age is the distance to the nearest opening boundary on its own plate over the half spreading rate. The depth follows Stein & Stein's GDH1, rescaled so the ocean's mean depth is unchanged, and the same age goes into the basalt's `formed_myr`.

**Tech Stack:** C++17, CMake/Ninja, the CPU history (`src/rock/history.cpp`, `plates.cpp`, `state.cpp`, `landscape.cpp`), `tests/check.hpp`.

**Spec:** `docs/superpowers/specs/2026-11-23-three-passes-design.md`: The tectonic regime; Pass 1 (plate worlds); Pass 2 (ridges); Stages, row 3. Stage 3 is split with the user's agreement (2026-11-24):
- 3a is this plan: the regime, the plate basement and ocean floors.
- 3b is the basements for stagnant and episodic lids.

## Global Constraints

- Deterministic (`PRINCIPLES §9`); serial or at most 4 threads.
- Time: an Earth-like world at 512 within 60 s on this machine. Measure before and after; pass 1 may add at most 5 s.
- Pass 1 runs at 128 a face; pass 2 runs at 256.
- "Each epoch runs one regime, not a blend". `history.tectonics` "still sets plate strength and, at 0, forbids the plate regime."
- "What pass 1 leaves must be reworked by pass 2 wherever pass 2 is active; it shows only where nothing later reached it."
- Anti-goal: "A baseline that survives to the final surface unchanged".
- This stage adds no world-file key. If one appears, it goes in `src/core/params.cpp` with its unit, range and effect (`PRINCIPLES §4`).
- Builds use `-j4` in `build-$USER/`. The suite is `ctest --test-dir build-$USER -j4`.

## Review Focus

1. A plate world whose basement epoch had no plates: water too low then, or `history.tectonics` 0. Expect no older plates; pass 2 runs exactly as before this stage. Test: Task 2's `basement_off`.
2. A world with no opening boundary active at the end (every pair converging). Expect the ocean age capped at `OLD_FLOOR_MYR` everywhere and the depth mean unchanged, with nothing NaN. Test: Task 3's `floor_no_ridge`.
3. An icy crust (`ice` >= 0.5) on a plate world. Expect the basement to leave ice as the rock (as `initial_rock` does) and the relief still finite. Test: Task 2's `basement_icy`.
4. Bakes at sizes 128 doesn't divide into 256 (`history_n` other than 256 in tests, such as 64 or 96). Expect the basement resampled to `history_n` whatever it is, with kinds never blended. Test: Task 2's `basement_any_n`.
5. A world all ocean (`continents` > 0, land share 0 after the threshold). Expect no cratons and no sutures, while the floor's age and depth still apply. Test: Task 3's `floor_all_ocean`.

---

### Task 1: The regime, per epoch

**Files:**
- Modify: `src/core/derive.hpp`, `src/core/derive.cpp` (beside `tectonics()`; the report lines after "air lost")
- Test: `tests/test_world.cpp` (new `regimes()`)

**Interfaces:**
- Produces, in `namespace ecumene`:

```cpp
enum class Regime { Plates, Stagnant, Episodic };
const char *regime_name(Regime r);            // "plates", "stagnant lid", "episodic lid"
double tectonics_basement(const World &w);    // as tectonics(), with heat_past and water + water_lost_km
Regime regime_basement(const World &w);
Regime regime_now(const World &w);
```

The rules (named constants beside `PLATES_FROM`):
- **Plates:** the epoch's plate strength is at least `PLATES_REGIME` = 0.15, the old `SHIELDS_LID`, which now uses this constant.
- **Episodic lid:** not plates, the epoch's heat is at least `EPISODIC_HEAT` = 0.75, and the mean surface is at least `EPISODIC_K` = 450 K. For the basement epoch the surface test is skipped, since that era's air isn't known.
- **Stagnant lid:** everything else.
- **`history.tectonics` set:** it is both epochs' plate strength, and at 0 neither epoch is plates.

`derive_report` adds `regime then` and `regime now` lines, each followed by "(derived)" or "(set)".

- [ ] **Step 1: Write `regimes()`.** Each case loads the world from its file under `worlds/twins/` and checks it against these expectations:
  - Earth: plates both then and now.
  - Mars: then plates (its water_lost makes it wet early), now stagnant.
  - Venus: now episodic.
  - Mercury and the Moon: both epochs stagnant.
  - Earth with `history.tectonics = 0`: stagnant now and stagnant then.

  If Mars's "then" doesn't come out as plates under these rules, record the actual result in the test, with a comment that it's the rules' result, not a target, and say so in the stage's journal entry. Don't tune the rules for one twin (`PRINCIPLES §6`).
- [ ] **Step 2: Run it.** `cmake --build build-$USER -j4 && ctest --test-dir build-$USER -R world`. Expected: FAIL, because nothing is defined yet.
- [ ] **Step 3: Implement the regime functions and the report lines.**
- [ ] **Step 4: Run it again.** Expected: PASS. Also check `build-$USER/ecumene derive worlds/twins/venus_twin.toml | grep regime`.
- [ ] **Step 5: Commit:** "derive: the tectonic regime, then and now".

### Task 2: Pass 1, the plate basement

**Files:**
- Create: `src/rock/basement.hpp`, `src/rock/basement.cpp` (add them to `ecumene_core` in `CMakeLists.txt`)
- Modify:
  - `src/rock/history.cpp`: move `run()`, `rework_by_plates()`, `Tectonics` and the constants they use into `src/rock/evolve.hpp`/`evolve.cpp` (namespace `ecumene::rock::evolve`), so both passes use them. This is a pure move, so the history test's output must not change.
  - `src/rock/history.hpp`: `HistoryInput` gains `bool basement = false`.
  - `src/rock/rocky.cpp`: sets `in.basement = regime_basement(world) == Regime::Plates && d("continents") > 0`. The world reaches it as `desc`; use what the bake already has.
- Test: `tests/test_landscape.cpp` (new `basement_relief()`, `basement_off()`, `basement_icy()`, `basement_any_n()`)

**Interfaces:**
- Consumes `make_plates`, `belts`, `crust_km`, `tectonic_uplift`, `initial_rock`, `resample_state`, `upsample_faces`, and `evolve::run`.
- Produces:

```cpp
namespace ecumene::rock {
constexpr int BASEMENT_N = 128;
constexpr double BASEMENT_SPAN_MYR = 400;   // belts active in the first 250, then quiet wearing
struct Basement {
    std::vector<float> relief_km;   // at the asked n: height left over the crust's standing height
    RockState state;                // at the asked n, on the history's clock (formed_myr < 0: before it)
};
// The older epoch: plates from seed ^ 0x6F6C6431 ("old1"), carrying `land`
// (pass 2's continental field, at BASEMENT_N); belts and arcs uplift, rivers wear,
// rock reworks, as pass 2 does; ends at clock -BASEMENT_GAP_MYR (300) before pass 2 begins.
Basement run_basement(const HistoryInput &in, const std::vector<float> &land_at_basement_n, int out_n);
}
```

Decisions the tests can't make:
- The older plates' `land` is pass 2's field: the same continents, met by different boundaries. Their sutures then cross today's interiors, which is the point. The older plates' own fractal land field is not used.
- `relief_km` is pass 1's final height minus `crust_km` at 128, so only what pass 1 built gets carried.
- Pass 1 uses 120 steps, at `rain_strength` as pass 2 does. The early wet epoch from `water_lost` belongs to stage 5.
- In `run_history`, when `in.basement`:
  - `h += upsample(relief)` before `standing = broad_height(...)`, so isostasy holds the old belts' broad roots.
  - The state is `initial_rock` with every texel where `land > 0.5` replaced by the basement's state.
  - The ocean stays `initial_rock`'s, because old ocean floor is gone.

Tests, each at `history_n` 64 on an Earth-like input (continents 0.8, rain 1, water 2.5 km) unless stated otherwise:
- `basement_relief`: over continental texels more than 500 km from any pass-2 boundary, the std of the final height with `basement` on must exceed the std with it off by 1.5x. Metamorphic rock must be at least 3% of continental texels at the end.
- `basement_off`: `basement = false`; the output equals today's `run_history` byte for byte. Keep the pre-change result as a golden hash in the test.
- `basement_icy`: with ice 0.6, every texel's `rock` is Ice and all heights are finite.
- `basement_any_n`: `history_n` 96. Every `rock` value is below `Count`, and the kinds present at 96 are a subset of those present at 128.

- [ ] **Step 1: Move `run` and its helpers into `evolve.{hpp,cpp}`.** Build and run `ctest -R landscape`. Expected: PASS, unchanged. Commit: "rock: the evolution loop in its own file, for both passes".
- [ ] **Step 2: Write the four tests, including the golden hash taken before Step 4.** Run them: they fail with `run_basement` undefined.
- [ ] **Step 3: Implement `run_basement` and wire it into `run_history` and `rocky.cpp`.**
- [ ] **Step 4: Run `ctest --test-dir build-$USER -j4`.** Expected: PASS, every test.
- [ ] **Step 5: Time the Earth twin.** Run `time build-$USER/ecumene bake worlds/twins/earth_twin.toml --size 512` before and after this task. The increase must be 5 s or less; record both times in the commit.
- [ ] **Step 6: Commit:** "rock: pass 1, an older epoch of plates under today's continents".

### Task 3: Ocean floors that deepen with age

**Files:**
- Modify: `src/rock/plates.hpp`/`plates.cpp`: new `floor_age_myr`; `crust_km` takes the age.
- Modify: `src/rock/history.cpp`: the age feeds `crust_km` and `initial_rock`.
- Modify: `src/rock/state.cpp`: `initial_rock` takes an optional age.
- Test: `tests/test_landscape.cpp` (new `floor_depth()`, `floor_no_ridge()`, `floor_all_ocean()`)

**Interfaces:**

```cpp
constexpr double OLD_FLOOR_MYR = 180;   // floor older than this has gone down a trench
// Ocean crust's age, Myr: distance within its own plate to the nearest texel on a
// boundary opening (convergence < 0) between two oceanic sides, active at `t_myr`,
// over half that boundary's opening speed; capped at OLD_FLOOR_MYR. Continental texels: 0.
std::vector<float> floor_age_myr(const Plates &p, const std::vector<Belt> &b, const Grid &g, double t_myr);
// GDH1 (Stein & Stein 1992), km below the ridge's 2.6 km:
// t < 20: 2.6 + 0.365 sqrt(t); else 5.651 - 2.473 exp(-0.0278 t).
double floor_depth_km(double age_myr);
std::vector<float> crust_km(const Plates &p, const Grid &g, double continents,
                            const std::vector<float> *floor_age = nullptr);
RockState initial_rock(const Plates &p, std::size_t texels, double ice,
                       const std::vector<float> *floor_age = nullptr);
```

Decisions:
- With an age, the oceanic −4.5 becomes −`floor_depth_km(age)`, shifted so the area mean over oceanic texels stays at −4.5, which leaves the sea level where it was.
- The basalt's `formed_myr` becomes `SPAN_MYR - age`.
- The age is taken at the end of pass 2's span. This uses a multi-source Dijkstra like `assign_plates`', restricted to the plate, with straight distance to the source texel so the result has no octagon contours.

Tests:
- `floor_depth`: `floor_depth_km(0)` = 2.6; `floor_depth_km(100)` = 5.651 − 2.473e^(−2.78) ± 0.01. On the Earth-like input, ocean texels within 100 km of an active ridge stand at least 1.5 km above those of age `OLD_FLOOR_MYR`.
- `floor_no_ridge`: a hand-made `Plates` (two oceanic plates converging). Every age is `OLD_FLOOR_MYR`, the depth mean is −4.5 ± 1e-3, and all values are finite.
- `floor_all_ocean`: continents 0.01. The mean is preserved and no texel is Basement or Metamorphic at the start.

- [ ] **Step 1: Write the three tests.** Run them: FAIL.
- [ ] **Step 2: Implement.** Run the suite: PASS. Then re-run Task 2's golden-hash test. It will now differ; regenerate the golden with this task's change, and say so in the commit.
- [ ] **Step 3: Commit:** "rock: ocean floors deepen with their age from the ridge".

### Task 4: Renders, the measure, and a blind round

**Files:**
- Create: `/home/programming/ecumene-blind/2026-11-24-stage3a/` (via blindweb's `make_round.py`)
- Modify:
  - `ROADMAP.md`: stage 3 splits into 3a and 3b.
  - `JOURNAL.md`, or the docs' current equivalent: the stage's entry.

- [ ] **Step 1: Bake the before and after set.** Use the twins (Earth, Mars, Venus, Mercury) and the drawn sheet's seeds as `tools/sheet.py` uses them, with "before" built from the commit preceding Task 2. Run `tools/terrain.py` on the Earth twin, then `tools/diversity.py` on the sheet. The spread must not fall below 2.396.
- [ ] **Step 2: Make the round.** It should have lit globes and `tools/oblique.py` views of continental interiors and of one ocean basin with bathymetry. Hand it to the user to score.
- [ ] **Step 3: Commit the docs:** "Docs: stage 3a built; its round decides".
