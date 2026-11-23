# Evolving terrain (phases 0 and 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Earth-like worlds get terrain that has evolved, in place of smoothed noise:
- plates raise mountain belts;
- rivers cut networks that branch down to the texel;
- sediment fills basins;
- slopes wear back.

A measure checks the structure against Earth's real elevation map. Review renders stay readable on bright worlds.

**Architecture:**
- `src/rock/landscape.cpp`: one implicit time step on the cube grid (drainage tree, stream power with deposition, hillslope diffusion). It grows out of `erosion.cpp`.
- `src/rock/plates.cpp`: plates and the uplift they cause.
- `src/rock/history.cpp`: runs the epochs on a fixed 256-texel history grid, then carries the result to the output size and refines it there.
- `bake_rocky` uses the history in place of the continents formula and the old `erode`.
- Python: `tools/terrain.py` measures any height map; `tools/globe.py` gains an exposure.

**Tech Stack:** C++17 (CPU, serial or at most 4 threads); CTest; Python 3 with numpy and Pillow.

**Spec:** `docs/superpowers/specs/2026-11-23-worlds-with-history-design.md` (phases 0 and 1).

## Global Constraints

- Deterministic: the same world file gives the same pixels on the same machine (`PRINCIPLES §9`). No unseeded randomness; sums in a fixed order.
- Bake time: an Earth-like world at 512 within 60 s on this machine (25 s today).
- The history runs at a fixed 256 texels a face whatever the output size. A preview and an export agree on everything the preview can show.
- Builds `-j4` in `build-$USER/`; at most 4 threads.
- No backward compatibility: existing worlds may change.
- Noise never stands in for a process (`fence #5`). Every new world-file key goes in `src/rock/rocky.cpp`'s PARAMS with its range (`PRINCIPLES §4`); then regenerate `docs/parameters.md`.

## Review Focus

- **Plate worlds with no sea** (`water_km` 0 but plates on): drainage needs an outlet. Expect the lowest texel to be the outlet, with lakes filled and spilling. Test: `drain_without_sea` (Task 3).
- **Small and large worlds** (radius 1000 and 9000 km) on the same steps: the implicit step must stay stable and reach a steady state. Test: `steady_at_any_radius` (Task 3).
- **Bake sizes below the history grid** (32 to 128): the history is downsampled and not refined; it must be the same world as at 512. Test: `history_same_world_any_size` (Task 5).
- **Cube face edges:** water must drain across them with no seam or trap. Test: `drain_across_faces` (Task 3).
- **Export sizes** (1024 and 2048): the refine step's cost grows with the texels. Expect 1024 within 180 s; measured and recorded in Task 6. A miss is a ledgered ruling (fewer refine steps, or receivers reused between steps).

---

### Task 1: Review renders that stay readable (phase 0)

**Files:**
- Modify: `tools/globe.py` (`globe`), `tools/sheet.py` (cells and labels)
- Test: `tests/test_sheet.py`

**Interfaces:**
- Produces: `globe(..., exposure='auto')`. A float fixes the factor. `'auto'` lowers it, never raises it, so the 99.5th percentile of the lit disc's brightest channel (linear, before sRGB) is 0.95. The returned image carries `img.info['exposure']`, the factor used.

- [ ] **Step 1:** Write the tests in `tests/test_sheet.py`, reusing the existing bright-flat-world helper:
  - `test_auto_exposure_unclips_bright`: with `exposure='auto'`, under 1% of the disc's pixels have any channel at 255, and `info['exposure'] < 1`.
  - `test_auto_exposure_leaves_dark`: for a grey world of albedo 0.1, the `'auto'` and `1.0` images are identical, and `info['exposure'] == 1.0`.
- [ ] **Step 2:** Run `python3 -m unittest tests.test_sheet -v`. Expected: the two new tests FAIL.
- [ ] **Step 3:** Implement. Scale every lit term (ground, clouds, air, specular and glow) by one factor before `srgb`. In `sheet.py`, render cells with `'auto'` and add `×0.62` (the factor) to a cell's label when it is under 1.
- [ ] **Step 4:** Run the tests again. Expected: PASS.
- [ ] **Step 5:** Commit: "globe: an exposure that keeps bright worlds readable".

### Task 2: `tools/terrain.py`, the structure measure (phase 0)

**Files:**
- Create: `tools/terrain.py`, `tests/test_terrain.py`, `docs/terrain-measure.md`
- Modify: `CMakeLists.txt`: add a test `terrain`, run like `sheet` (`python -m unittest tests.test_terrain`); `docs/references/SOURCES.md`

**Interfaces:**
- Produces: `measure(height: np.ndarray, land: np.ndarray | None = None) -> dict` with keys `tau`, `rough`, `drainage`, `flat`.
  - `height` is an equirectangular map, H × 2H.
  - `land` defaults to `height > height.min() + 1e-3·ptp`, because Ecumene's height map flattens the sea to its surface.
- Produces the CLI:
  - `tools/terrain.py BAKE_DIR NAME` reads `NAME_height_equirect.png` (16-bit);
  - `tools/terrain.py --image PATH --width 1024` reads any greyscale map, resampled to 1024 × 512 (the history grid's equator resolution);
  - each prints one line of the four numbers, `--json` for JSON.

**The four numbers** (all on land; texel areas weighted by cos(latitude); longitude wraps):
- `tau`:
  - D8 flow on the pit-filled map (a priority flood from the ocean, or from the lowest texel);
  - `A` is drained area in texel areas;
  - the least-squares slope of `log P(A > a)` against `log a`, for `a` from 10 to 1000, negated.
- `rough`: the slope of `log S(l)` against `log l`, where `S(l)` is the mean `|h(x + l) − h(x)|` along rows, for `l` = 1, 2, 4 … 64. This is the Hurst exponent: about 0.5 to 0.8 for real relief, near 1 for smooth.
- `drainage`: the share of land texels with `A > 100`.
- `flat`: the share of land whose gradient is under 0.1 × the median land gradient. It is scale-free, so it works on the 8-bit reference.

- [ ] **Step 1:** Write the tests in `tests/test_terrain.py`:
  - `test_rough_recovers_hurst`: a 512 × 1024 fBm, made by spectral synthesis with Hurst 0.7 (seeded), gives `abs(rough − 0.7) < 0.1`.
  - `test_rough_smooth_is_one`: the same map blurred by a 16-texel Gaussian gives `rough > 0.9`.
  - `test_cone_drains_to_one_outlet`: a cone on a sea, where land is the cone. The largest `A` equals the land's texel count to within 1%.
  - `test_flat_counts_plains`: a map half flat at 1 and half fBm gives `0.4 < flat < 0.6`.
  - `test_cli_on_image`: the CLI with `--image` on a small PNG prints four finite numbers.
- [ ] **Step 2:** Run `python3 -m unittest tests.test_terrain -v`. Expected: FAIL (no module).
- [ ] **Step 3:** Implement with numpy, using `heapq` for the priority flood.
- [ ] **Step 4:** Run. Expected: PASS.
- [ ] **Step 5:** Measure and record in `docs/terrain-measure.md`:
  - the reference: the user's map, downloaded to `out/reference/` (git-ignored), `--width 1024`. Its source goes in `SOURCES.md`;
  - today's 512 bakes of `worlds/rocky/earth.toml`, `worlds/twins/earth_twin.toml`, `worlds/catalogue/desert.toml` and drawn wet worlds 1, 13, 18, 34 and 39.

  Expected: today's worlds sit away from the reference on `tau` and `rough`. These are the "before" numbers.
- [ ] **Step 6:** Commit: "terrain.py: a structure measure, and Earth's reference numbers".

### Task 3: One time step on the cube (phase 1)

**Files:**
- Create: `src/rock/landscape.hpp`, `src/rock/landscape.cpp`, `tests/test_landscape.cpp`
- Modify:
  - `src/rock/erosion.cpp`: `erode` keeps its signature for now, rewritten on `drain` and `step` with `G = 0` and no uplift, so wet worlds are unchanged until Task 5;
  - `CMakeLists.txt`: add `test_landscape`, ctest `landscape`, CPU only.

**Interfaces:**
- Produces:
  ```cpp
  struct Grid { int n; double radius_km; std::vector<Vec3> dir; std::vector<float> area_km2;
                std::vector<uint32_t> nb; };   // 8 neighbours a texel, across face edges
  Grid make_grid(int n, double radius_km);
  struct Drainage { std::vector<uint32_t> receiver, order; std::vector<float> wet_km2; };
  // order: outlets first, then every texel after its receiver
  Drainage drain(const Grid &, const std::vector<float> &h, const std::vector<float> &rain, double sea_km);
  struct Rates { double dt_myr, K, m = 0.5, G, D_km2_myr, sea_km; };
  void step(const Grid &, std::vector<float> &h, std::vector<float> &sediment,
            const std::vector<float> &uplift_km_myr, const std::vector<float> &rain, const Rates &, Drainage &);
  ```
- The step's three parts:
  - **Rivers:** the implicit stream power with deposition of Yuan et al. 2019 (their eqs. 9–10). It is solved by Gauss-Seidel sweeps over `order` until the largest height change is under 1e-4 km, at most 5 sweeps. Uplift applies to land only.
  - **Hillslopes:** explicit diffusion, with substeps so that `D·dt/dx² ≤ 0.2`.
  - **Sediment:** `sediment` gains what is laid down and loses what is cut first, then the bedrock is cut.
- Outlets: texels below `sea_km`. With none, the lowest texel. Lakes fill and spill, as `erode`'s priority flood does today.

- [ ] **Step 1:** Write the tests in `tests/test_landscape.cpp` (n = 32 unless stated; seeded noise for heights):
  - `drain_reaches_outlet`: every texel's receiver chain reaches an outlet in fewer than `texels` hops.
  - `drain_conserves_rain`: the summed `wet_km2` at the outlets equals Σ rain·area, within relative 1e-5.
  - `drain_without_sea`: with `sea_km` below every height, there is exactly one outlet, the lowest texel, and `drain_reaches_outlet` holds.
  - `drain_across_faces`: heights falling steadily along +x from face 1 into face 0, sea on face 0 only. No land texel on face 1 is an outlet.
  - `steady_at_any_radius`: uniform uplift of 1e-3 km/Myr, sea on a polar cap held at −1 km, at radii 1000 and 9000 km. After 2000 steps the largest land height differs by under 1% between steps 1500 and 2000, and every value is finite.
  - `deposition_makes_plains`: the same run with `G = 1` against `G = 0`. The share of land whose gradient is under 0.1 × the median is larger with `G = 1`, and `sediment` is over 0 somewhere.
  - `diffusion_keeps_bounds`: a single spike with a large `D`. After one step nothing is above the spike's height or below the floor.
  - `step_deterministic`: two runs give byte-identical heights.
- [ ] **Step 2:** Run `ctest --test-dir build-$USER -R landscape --output-on-failure`. Expected: FAIL (does not compile).
- [ ] **Step 3:** Implement. `erosion.cpp`'s neighbour building and priority flood move into `make_grid` and `drain`.
- [ ] **Step 4:** Run `ctest -R "landscape|rocky|bake"`. Expected: PASS. Bake `worlds/rocky/earth.toml` at 512 before and after this task: `terrain.py`'s four numbers move by under 0.05: `erode` behaves nearly the same, though its old neighbour-mean creep becomes diffusion.
- [ ] **Step 5:** Commit: "landscape: one implicit step, rivers with deposition and hillslopes".

### Task 4: Plates and uplift (phase 1)

**Files:**
- Create: `src/rock/plates.hpp`, `src/rock/plates.cpp`
- Test: `tests/test_landscape.cpp`

**Interfaces:**
- Consumes: `Grid` (Task 3).
- Produces:
  ```cpp
  struct Plate { Vec3 centre, euler_pole; double rate_rad_myr; bool continental; };
  struct Plates { std::vector<Plate> plate; std::vector<uint16_t> id;
                  std::vector<float> to_boundary_km, convergence_km_myr; };
  // convergence: relative speed across the nearest boundary; positive where plates meet
  Plates assign_plates(const Grid &, std::vector<Plate>, double warp, uint32_t seed);
  Plates make_plates(const Grid &, uint32_t seed, double continents);
  std::vector<float> crust_km(const Plates &, const Grid &);
  std::vector<float> uplift_km_myr(const Plates &, const Grid &);
  ```
- Values:
  - `make_plates` draws 8 to 14 plates (SplitMix64 from the seed). The continental share is `clamp(0.3·continents, 0.1, 0.45)`, filled by whole plates in a seeded order. Voronoi boundaries are warped by fBm of 0.15 rad.
  - `crust_km`: +0.8 continental, −4.5 oceanic, with a 150 km shelf ramp across continental edges.
  - `uplift_km_myr` is `convergence × exp(−(to_boundary/w)²)`:
    - continent meeting continent: w = 400 km, on both sides;
    - ocean under a continent: w = 200 km, on the continental side;
    - ocean meeting ocean: w = 100 km, an island arc;
    - divergence: −0.3 × that on continents (rifts), +0.2 on ocean (ridges).

- [ ] **Step 1:** Write the tests:
  - `plates_cover`: every texel's id names a plate, and every plate has a texel.
  - `plates_deterministic`.
  - `convergence_sign`: two plates assigned by hand, rotating toward each other, give `convergence > 0` at their boundary; reversed, `< 0`.
  - `uplift_at_meeting`: for that converging pair, the largest uplift lies within 1 w of the boundary, and it is under 1% of that beyond 3 w.
  - `continents_stand_high`: the mean continental `crust_km` is above the oceanic by more than 3 km.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run. Expected: PASS.
- [ ] **Step 5:** Commit: "plates: crust and uplift from moving plates".

### Task 5: The history, and the bake (phase 1)

**Files:**
- Create: `src/rock/history.hpp`, `src/rock/history.cpp`
- Modify:
  - `src/core/cube.hpp/.cpp`: add `resample_faces`;
  - `src/rock/rocky.cpp`: the crust stage and stage 7;
  - `shaders/rock_crust.comp`: its continents term is unused when the history runs;
  - `src/rock/erosion.cpp`, `.hpp`: removed once nothing calls them.
- Test: `tests/test_landscape.cpp`, `tests/test_rocky.cpp`

**Interfaces:**
- Consumes: `make_grid`, `drain`, `step` (Task 3); `make_plates`, `crust_km`, `uplift_km_myr` (Task 4); `detail::level_holding` (rocky.hpp).
- Produces:
  ```cpp
  std::vector<float> resample_faces(const std::vector<float> &v, int from_n, int to_n);   // bilinear across faces
  struct HistoryInput { uint32_t seed; double radius_km, water_km, continents, rain, hadley_deg;
                        int out_n, history_n = 256; };
  struct History { std::vector<float> height, sediment, river; double sea_km; };   // at out_n; river 0..1
  History run_history(const HistoryInput &);
  ```
- The run:
  - The starting height is `crust_km` plus the crust shader's height (run with `uContinents = 0`), resampled to `history_n`: no new noise.
  - Before refining at `out_n`, the crust shader's detail finer than the history grid is added back. That is its `out_n` height minus that height resampled down to `history_n` and up again: the same crust, at a finer scale.
  - Four epochs of 50 Myr each, with uplift weights 1, 0.6, 0.3 and 0.1.
  - 300 steps on the history grid in all; the sea level comes from `level_holding` every 20 steps.
  - Rain is `belts(lat, hadley)` from `erosion.cpp`, moved here. Moisture from the sea comes in phase 2.
  - Then `resample_faces` to `out_n`:
    - when `out_n > history_n`: 40 more steps at `out_n` with the last epoch's rates and no uplift;
    - otherwise: downsample only.
  - `river` uses `RIVER_AREA_KM2`'s rule from `erosion.cpp`.
- In `bake_rocky`, the history runs where `d("continents") > 0`:
  - its height replaces the crust's, before the craters;
  - the crust shader gets `uContinents = 0`;
  - stage 7 skips `erode` and writes the history's `river` into the flood buffer's `y`.
  - `rain` is `d("erosion") × climate`, as today.

- [ ] **Step 1:** Write the tests:
  - `resample_round_trip` (in `test_landscape`): 32 → 64 → 32 keeps a smooth field within 1e-3.
  - `history_deterministic`: `history_n` 32, `out_n` 32, run twice, byte-identical.
  - `history_same_world_any_size`: `history_n` 32 at `out_n` 32 and 64. The 64 result box-downsampled to 32 correlates with the 32 one above 0.95.
  - `history_land_share`: an Earth-like input (R 6371, `water_km` 2.7, continents 1) gives land on 15% to 50% of the world.
  - `history_drains`: every land texel of the result drains to the sea, by `drain` on the result.
  - In `test_rocky` (GPU), `earthlike_bakes`: `worlds/twins/earth_twin.toml` at 64 bakes, has a sea, and its land share is within 15% to 50%.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run the full suite: `ctest --test-dir build-$USER -j4`. Expected: PASS. A test failing because Earth-like worlds now look different is a ledgered ruling, with the test changed to check the new behaviour.
- [ ] **Step 5:** Commit: "history: plates, rivers and sediment over four epochs make Earth-like terrain".

### Task 6: Measure, tune, and the user's round (phase 1)

**Files:**
- Modify:
  - `docs/terrain-measure.md` ("after");
  - `DESIGN.md §6.1`: the history replaces "real hydraulic erosion" as planned;
  - `ROADMAP.md`: tick *Erosion*'s first two items; mark the "Materials from the world's story" item as superseded by the spec;
  - `docs/diversity-baseline.md`.

- [ ] **Step 1:** Bake the Task 2 set at 512 and run `terrain.py`. Record the bake time per world, plus `earth_twin` at 1024. Expected:
  - `tau` within 0.07 of the reference;
  - `rough` within 0.15;
  - `drainage` within a factor of 2;
  - 512 within 60 s, and 1024 within 180 s.

  Tune `K`, `G`, `D`, the steps and the epoch rates where the numbers say so. Each change is a ledgered ruling, and no change is made only for Earth: drawn wet worlds 1, 13, 18, 34 and 39 must move with it.
- [ ] **Step 2:** Look at the height maps close up, beside the reference crops (`out/reference/`): branching down to the texel, flat filled basins, and mountain belts along plate boundaries.
- [ ] **Step 3:** Run `tools/sheet.py phase1-draw --draw 42` and compare it with `step5-draw`. Expected: the wet worlds' novelty and spread hold or rise.
- [ ] **Step 4:** Make a blind round, `/home/programming/ecumene-blind/2026-11-2X-terrain`, in the pairs form: before and after for `earth_twin`, `desert` and drawn wet worlds 1, 13 and 18. Lit globes at 512, auto exposure. Question: "Which reads more like a place that formed over a long history?" Add a `globe`-free pair of height-map crops, before and after, beside the reference.
- [ ] **Step 5:** Update the documents; run the full suite; commit and push: "Phase 1: evolving terrain; measure, sheets and a round".
