# Evolving terrain (phases 0 and 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Wet worlds, and Earth-like ones first, get terrain that has evolved in place of smoothed noise:
- plates raise mountain belts, some old and worn, some young;
- rivers cut networks that branch down to the texel;
- sediment fills basins and lakes;
- slopes wear back.

A measure checks the structure against Earth's real elevation data. Review renders stay readable on bright worlds.

**Architecture:**
- `src/rock/landscape.cpp`: the cube grid, flow routing (steepest descent, with lakes joined by a basin graph), and one implicit time step: stream power with deposition, solved exactly on the drainage tree, and implicit hillslope diffusion.
- `src/rock/plates.cpp`: plates, their boundaries and the uplift they cause, each belt active in its own window of time.
- `src/rock/history.cpp`: runs the epochs on a fixed 256-texel grid, then cascades to the output size (256, 512, 1024), with time steps scaled to the texel.
- An erodibility field (rock strength) at every scale gives the process structure to find, below the history grid too.
- `bake_rocky` uses the history for every world with rain, in place of the continents formula and the old `erode`.
- Python: `tools/terrain.py` measures any height map; `tools/globe.py` gains an exposure.

**Tech Stack:** C++17 (CPU, at most 4 threads, deterministic); CTest; Python 3 with numpy and Pillow.

**Spec:** `docs/superpowers/specs/2026-11-23-worlds-with-history-design.md` (phases 0 and 1).

**Review:** this is the second version. It takes in an Antigravity review (Gemini, Argon orchestrator, 2026-11-23, conversation 637cbaa7). Its findings, and what was done with each, are in the appendix.

## Global Constraints

- Deterministic: the same world file gives the same pixels on the same machine (`PRINCIPLES §9`). No unseeded randomness. Threaded work writes disjoint texels, and sums run in a fixed order.
- Bake time on this machine, at 512: an Earth-like world within 60 s (25 s today), any world within 90 s. At 1024: within 180 s.
- The history runs at 256 texels a face whatever the output size. Its starting crust is computed at 256, never resampled from the output. A preview and an export agree on everything the preview can show.
- Builds `-j4` in `build-$USER/`; at most 4 threads.
- No backward compatibility: existing worlds may change.
- Noise never stands in for relief or colour (`fence #5`). Noise may set a material property (erodibility), which a process then acts on. Every new world-file key goes in PARAMS with its range (`PRINCIPLES §4`); regenerate `docs/parameters.md` with `ecumene params --markdown`.

## Units and starting rates

These are the starting values, and Task 6 tunes them:
- Heights in km, time in Myr. `A` is the wet drained area in km² (area × rain, with rain 0 to about 1.5).
- Stream power: `E = K · A^m · S`, with `m = 0.5` and `n = 1`. The starting `K` is 2e-3 Myr⁻¹ km^(1−2m), chosen so the fluvial response time over a 4000 km continent is about 10 Myr. Task 3's `response_time` test checks it.
- Deposition `G = 1` (Yuan et al. 2019, dimensionless).
- Hillslope `D = 20` km²/Myr. Diffusion here stands for every process below the texel, not soil creep alone.
- Uplift at a belt's peak is 0.5 to 2 km/Myr: the plates' convergence times an efficiency of 0.02 (shortening into height). Plate rates are 0.003 to 0.015 rad/Myr.
- The history spans 200 Myr in 300 steps (`dt` ≈ 0.67 Myr). A cascade level of `n` texels uses `dt × 256/n`, for 3 Myr in total.

## Review Focus

- **Wet worlds without plates** (`continents` 0, `erosion` > 0, `climate` > 0): the history still runs, with rivers and no uplift, so `flood.y` always holds rivers when `uRivers` is 1. Test: `history_without_plates` (Task 5).
- **Dry plate worlds** (`water_km` 0, `continents` > 0): no rain, so only diffusion wears the belts. The uplift is bounded, so no spikes. Test: `dry_plates_bounded` (Task 5).
- **Tidally locked worlds** (`eyeball.toml`): rain falls by the angle from the sub-stellar point, not by latitude belts. Test: `locked_rain_follows_star` (Task 5).
- **Cube corners and rotated face edges:** water drains across them with no seam or trap. Test: `drain_across_corners` (Task 3).
- **Small continent shares** (`desert.toml`, continents 0.35): no cliff of exposed oceanic crust. The crustal step and the share fade smoothly to 0. Test: `crust_fades_with_continents` (Task 4).

---

### Task 1: Review renders that stay readable (phase 0)

**Files:**
- Modify: `tools/globe.py` (`globe`, `ringed`), `tools/sheet.py`
- Test: `tests/test_sheet.py`

**Interfaces:**
- Produces: `globe(..., exposure='auto')`.
  - A float fixes the factor.
  - `'auto'` lowers the factor, never raises it, so the 99.5th percentile of the lit disc's brightest channel (linear, before sRGB) is 0.95.
  - The image carries `img.info['exposure']`.
  - `ringed` applies the globe's factor to the ring too, and passes it on.
  - In `sheet.py`, a cell's second view (`SIDE_LIGHT`) uses the first view's factor, and `surface_rgba` uses `exposure=1.0`.

- [ ] **Step 1:** Write the tests (reuse the bright-flat-world helper):
  - `test_auto_exposure_unclips_bright`: under 1% of the disc's pixels have a channel at 255, and `info['exposure'] < 1`.
  - `test_auto_exposure_leaves_dark`: albedo 0.1 gives identical `'auto'` and `1.0` images.
  - `test_ring_shares_exposure`: in `ringed`, the ring's brightest lit texel is scaled by the same factor as the globe.
- [ ] **Step 2:** Run `python3 -m unittest tests.test_sheet -v`. Expected: the new tests FAIL.
- [ ] **Step 3:** Implement. One factor scales every lit term (ground, clouds, air, specular, glow, ring). A cell's label gets `×0.62` (the factor) when it is under 1.
- [ ] **Step 4:** Run. Expected: PASS.
- [ ] **Step 5:** Commit: "globe: an exposure that keeps bright worlds readable".

### Task 2: `tools/terrain.py`, the structure measure (phase 0)

**Files:**
- Create: `tools/terrain.py`, `tests/test_terrain.py`, `docs/terrain-measure.md`
- Modify: `CMakeLists.txt` (test `terrain`, run like `sheet`), `docs/references/SOURCES.md`

**Interfaces:**
- Produces: `measure(height_km: np.ndarray, land: np.ndarray, radius_km: float) -> dict`, with keys `tau`, `rough`, `concavity`, `skew`, `drainage`, `flat`.
  - `height_km` is an equirectangular map, H × 2H, in km.
- The CLI:
  - `tools/terrain.py BAKE_DIR NAME` reads `NAME_height_equirect.png` (16-bit, with `min_m` and `max_m` from `NAME_world.json`). Land is above the map's minimum plus 1 m, since the bake flattens the sea to its surface.
  - `tools/terrain.py --dem PATH --width 1024` reads a float GeoTIFF in metres. Land is `h > 0`. It is area-downsampled to 1024 × 512.
  - Both print one line, `--json` for JSON.

**The measures** (on land; areas weighted by cos(latitude); longitude wraps; lags and gradients in km, not pixels):
- `tau`: D8 steepest descent (by distance) on the pit-filled map. The slope of `log P(A > a)` against `log a`, for `a` from 10 to 1000 texel areas, negated. Real: about 0.43.
- `concavity` (Flint's law θ): the slope of `log S` against `log A` on channel texels (`A > 100`), negated. Real rivers: 0.4 to 0.6; fBm: near 0.
- `rough`: the slope of `log S(l)` against `log l`, where `S(l)` is the mean `|Δh|` at a lag of `l` km along a row. The lags are 1, 2, 4 … 64 texel widths at the equator, so fewer columns toward the poles. Real: 0.5 to 0.8; smooth: near 1.
- `skew`: the skewness of land heights. Carved valleys and filled basins make it positive; symmetric noise sits near 0.
- `drainage`: the share of land texels with `A > 100`.
- `flat`: the share of land whose gradient is under 0.1 × the median land gradient.

**The reference:** ETOPO 2022, 60 arc-second surface elevation, float GeoTIFF, public domain (NOAA NCEI). It is downloaded once to `out/reference/` (git-ignored); the source goes in `SOURCES.md`. The user's 8-bit Wikimedia map is used only for the visual crops in Task 6, because its quantisation corrupts `flat` and `tau`.

If NOAA's server is down (it returned 503 on 2026-11-23), the first fallback is GEBCO 2024 (also public). If neither can be had, use the 8-bit map with `flat` dropped and `tau` marked provisional, as a ledgered ruling. The file is read with Pillow (float32 TIFF). If Pillow can't decode its compression, `tifffile` is the one new Python dependency allowed.

- [ ] **Step 1:** Write the tests in `tests/test_terrain.py`:
  - `test_rough_recovers_hurst`: a seeded spectral fBm with Hurst 0.7 gives `abs(rough − 0.7) < 0.1`.
  - `test_rough_smooth_is_one`: the same map blurred by a 16-texel Gaussian gives `rough > 0.9`.
  - `test_funnel_one_outlet`: an inverted cone (a bowl) with one notch cut to the sea. The largest `A` equals the land's count to within 1%.
  - `test_fbm_has_no_concavity`: pit-filled fBm gives `abs(concavity) < 0.15`.
  - `test_flint_on_synthetic_river`: a landscape built so that `S = A^−0.5` along a branching tree gives `0.4 < concavity < 0.6`.
  - `test_flat_counts_plains`: a map half flat and half fBm gives `0.4 < flat < 0.6`.
  - `test_cli_on_dem`: the `--dem` CLI on a small float TIFF prints six finite numbers.
- [ ] **Step 2:** Run `python3 -m unittest tests.test_terrain -v`. Expected: FAIL.
- [ ] **Step 3:** Implement with numpy, using `heapq` for the pit filling.
- [ ] **Step 4:** Run. Expected: PASS.
- [ ] **Step 5:** Measure and record in `docs/terrain-measure.md`. The numbers are the "before":
  - the ETOPO reference;
  - today's 512 bakes of `worlds/rocky/earth.toml`, `worlds/twins/earth_twin.toml`, `worlds/catalogue/desert.toml` and `ocean.toml`, plus drawn wet worlds 1, 13, 18, 34 and 39.

  Also run `fbm_pitfilled`, a pit-filled fBm control, to show which numbers separate noise from rivers.
- [ ] **Step 6:** Commit: "terrain.py: a structure measure, and Earth's reference numbers".

### Task 3: The grid, flow routing and one time step (phase 1)

**Files:**
- Create: `src/rock/landscape.hpp`, `src/rock/landscape.cpp`, `tests/test_landscape.cpp`
- Modify: `CMakeLists.txt` (`test_landscape`, ctest `landscape`, CPU only)

**Interfaces:**
- Produces:
  ```cpp
  struct Grid { int n; double radius_km; std::vector<Vec3> dir; std::vector<double> area_km2; };
  Grid make_grid(int n, double radius_km);
  // neighbours: inside a face by index; across an edge or a corner by a small table
  // (a corner texel has 7 distinct neighbours)
  int neighbours(const Grid &, uint32_t t, uint32_t out[8]);
  double chord_km(const Grid &, uint32_t a, uint32_t b);   // |da - db| * R, no acos
  struct Routing { std::vector<uint32_t> receiver, order; std::vector<double> wet_km2;
                   std::vector<double> lake_level; };   // lake_level: -inf outside lakes
  Routing route(const Grid &, const std::vector<float> &h, const std::vector<float> &rain, double sea_km);
  struct Rates { double dt_myr, K, m = 0.5, G, D_km2_myr, sea_km; };
  void step(const Grid &, std::vector<float> &h, std::vector<float> &sediment,
            const std::vector<float> &uplift_km_myr, const std::vector<float> &erodibility,
            const std::vector<float> &rain, const Rates &, Routing &);
  ```
- **Routing** (after Cordonnier et al. 2019):
  - every texel drains to its steepest-descent neighbour, by `chord_km`;
  - local minima other than the sea start basins;
  - basins are joined by a minimum spanning tree over their spill passes, and each lake drains through its pass;
  - `lake_level` is the pass height;
  - with no sea, the lowest basin is the outlet;
  - heights compare in `double`.
- **The step:**
  1. Uplift everywhere, the sea floor included.
  2. Stream power with deposition, above the sea and outside lakes. With `n = 1` it is solved exactly in two passes over `order`, with no iteration:
     - upstream to downstream, each texel's height and sediment flux as linear functions of its receiver's height, `h_i = c_i + d_i·h_r`;
     - then back-substitution from the outlets.

     `K` is multiplied by `erodibility`. A texel with no rain has `E = 0`.
  3. Sediment reaching a lake, or the sea, settles there, raising the floor toward `lake_level` (or the sea's level), with volume conserved. The rest is carried on.
  4. Implicit hillslope diffusion: 3 Gauss-Seidel sweeps, stable for any `D`, `dt` and texel. It moves sediment and bedrock alike.
  5. `sediment` gains what is laid down and loses what is cut first, before bedrock.
- Threads: `route`'s steepest descent and the diffusion sweeps (red-black) may use 4 threads. The tree solve is serial.

- [ ] **Step 1:** Write the tests in `tests/test_landscape.cpp` (n = 32 unless stated; seeded heights):
  - `route_reaches_outlet`: every receiver chain reaches the sea, or the one outlet, in fewer than `texels` hops.
  - `route_conserves_rain`: the summed `wet_km2` at the outlets equals Σ rain·area, within relative 1e-9.
  - `route_without_sea`: with the sea below every height, there is one outlet, at the lowest basin.
  - `drain_across_corners`: a bowl centred on a cube corner, its rim cut to the sea on one face. Every texel of the bowl drains through the cut.
  - `no_diagonal_bias`: a cone on a sea, n = 64. The share of texels draining diagonally is within 0.15 of the 8-direction expectation (0.5).
  - `sediment_conserved`: one step with `G = 1` and no uplift. Volume cut equals volume laid down plus the flux into the sea, within relative 1e-6.
  - `closed_basin_fills`: a crater-like pit with a mountain beside it and rain. After 100 steps the pit's floor has risen, and its sediment is over 0.
  - `response_time` (n = 64, R 6371 km): a 1 km block raised at once. Its relief falls to 1/e in 5 to 20 Myr at the starting rates.
  - `steady_at_any_radius`: uniform uplift of 0.5 km/Myr with the sea on a polar cap, at radii 1000 and 9000 km. After 1000 steps the largest land height differs by under 1% between steps 800 and 1000, and everything is finite.
  - `deposition_makes_plains`: `G = 1` against `G = 0` on the same run. The `flat` share (as `terrain.py` defines it) is larger with `G = 1`.
  - `diffusion_keeps_bounds`: a spike with `D = 1e4`. Nothing ends above the spike or below the floor.
  - `step_deterministic`: two runs, with 4 threads, give byte-identical heights.
- [ ] **Step 2:** Run `ctest --test-dir build-$USER -R landscape --output-on-failure`. Expected: FAIL (does not compile).
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run. Expected: PASS. Time one step at n = 256 on the Earth twin's heights; expected under 80 ms.
- [ ] **Step 5:** Commit: "landscape: routing with lakes, and an exact implicit step with deposition".

### Task 4: Plates, belts and uplift (phase 1)

**Files:**
- Create: `src/rock/plates.hpp`, `src/rock/plates.cpp`
- Test: `tests/test_landscape.cpp`

**Interfaces:**
- Consumes: `Grid`, `neighbours`, `chord_km` (Task 3).
- Produces:
  ```cpp
  struct Plate { Vec3 centre, euler_pole; double rate_rad_myr; bool continental; };
  struct Belt { double start_myr, end_myr; };   // when a boundary is active
  struct Plates { std::vector<Plate> plate; std::vector<uint16_t> id;
                  std::vector<float> to_boundary_km, convergence_km_myr; std::vector<uint16_t> boundary; };
  std::vector<float> warp_noise(const Grid &, uint32_t seed, double scale_rad);   // CPU value noise, seeded
  Plates assign_plates(const Grid &, std::vector<Plate>, double warp_rad, uint32_t seed);
  Plates make_plates(const Grid &, uint32_t seed, double continents);
  std::vector<Belt> belts(const Plates &, uint32_t seed, double span_myr);
  std::vector<float> crust_km(const Plates &, const Grid &, double continents);
  std::vector<float> uplift_km_myr(const Plates &, const std::vector<Belt> &, const Grid &, double t_myr);
  ```
- **Plates:**
  - 8 to 14 (SplitMix64).
  - The continental share is `0.35 · s(continents / 0.8)`, filled by whole plates in a seeded order. At `continents` 0 there are no continents and no plates.
  - Boundaries are Voronoi, warped by `warp_noise` of 0.15 rad.
  - `to_boundary_km` comes from a multi-source Dijkstra from the boundary texels, over `chord_km`.
  - `convergence` is the relative velocity of the two plates at the nearest boundary, along its normal.
- **Crust** (`crust_km`): +0.8 continental and −4.5 oceanic, scaled by `s(continents / 0.8)`, with a 150 km shelf ramp at continental edges.
- **Belts:** each boundary is active in its own window inside the history's span.
  - The windows are seeded, so old belts have stopped by the end and wear down, while one boundary in three is still active at the end.
  - That gives old worn ranges and young sharp ones on one world.
- **Uplift** (`uplift_km_myr` at time `t`, over active belts): `0.02 · convergence · exp(−(to_boundary/w)²)`.
  - continent meeting continent: w = 400 km, on both sides;
  - ocean under a continent: w = 200 km, on the continental side;
  - ocean meeting ocean: w = 100 km;
  - divergence: −0.3 of that on continents (rifts), +0.2 on ocean floor (ridges).

- [ ] **Step 1:** Write the tests:
  - `plates_cover`: every texel's id names a plate, and every plate has a texel.
  - `plates_deterministic`.
  - `convergence_sign`: two hand-made plates rotating toward each other give `convergence > 0` at the boundary; reversed, `< 0`.
  - `uplift_peak_in_range`: for that pair at 0.01 rad/Myr, the peak uplift is 0.5 to 2 km/Myr, within 1 w of the boundary, and under 1% of the peak beyond 3 w.
  - `belts_old_and_young`: over seeds 1 to 50, every world has a belt ended before half the span and a belt active at the end.
  - `crust_fades_with_continents`: over `continents` 0 to 1.5 in steps of 0.05, the mean `|crust_km|` rises smoothly (no step over 0.5 km), and it is 0 at 0.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run. Expected: PASS.
- [ ] **Step 5:** Commit: "plates: crust, and belts that rise and die in their own time".

### Task 5: The history, the cascade, and the bake (phase 1)

**Files:**
- Create: `src/rock/history.hpp`, `src/rock/history.cpp`
- Modify:
  - `src/core/cube.hpp/.cpp`: resampling;
  - `src/rock/rocky.cpp`: the crust stage, stage 7, and a crust run at 256;
  - `shaders/rock_crust.comp`: its continents term goes;
  - `src/rock/erosion.cpp/.hpp`: removed; `belts()` moves to `history.cpp`;
  - `src/rock/rocky.cpp` PARAMS: `erodibility_contrast` (0 to 1, default 0.5: how much rock strength varies).
- Test: `tests/test_landscape.cpp`, `tests/test_rocky.cpp`

**Interfaces:**
- Consumes: Tasks 3 and 4; `detail::level_holding` (rocky.hpp).
- Produces:
  ```cpp
  std::vector<float> downsample_faces(const std::vector<float> &v, int from_n, int to_n);   // area-weighted
  std::vector<float> upsample_faces(const std::vector<float> &v, int from_n, int to_n);     // bilinear, across edges
  std::vector<float> erodibility(int n, uint32_t seed, double contrast);   // rock strength, every scale
  struct HistoryInput { uint32_t seed; double radius_km, water_km, continents, rain_strength, hadley_deg;
                        bool locked; std::vector<float> crust_256; int out_n, history_n = 256; };
  struct History { std::vector<float> height, sediment, river; double sea_km; };   // at out_n
  History run_history(const HistoryInput &);
  std::vector<float> rivers(const Grid &, const std::vector<float> &h, const std::vector<float> &rain, double sea_km);
  ```
- **The crust:** `crust_256` is the crust shader run at 256 texels with no continents term. The bake runs it at 256, whatever the output size.
- **Erodibility:** seeded fBm from the crust lattice, multiplied as `exp(contrast · fbm)`, at every scale down to the finest output texel. It is sampled at each cascade level's own resolution: rock strength is a property, the relief is the process's.
- **The run:**
  - Heights start at `crust_km + crust_256`.
  - 300 steps over 200 Myr, with the belts' uplift at each step's time.
  - The sea level comes from `level_holding` every 20 steps.
  - Rain is `rain_strength × belts(lat, hadley)`. For a locked world, it is `rain_strength × (0.3 + 0.7·max(0, cos θ))`, with θ the angle from the sub-stellar point.
- **The cascade:** for `out_n > 256`, `upsample_faces` to each doubling, up to `out_n`.
  - At each level: 15 steps, `dt × 256/n`, the final belts' uplift kept on, and the level's own erodibility.
  - For `out_n < 256`: `downsample_faces` only.
- **In `bake_rocky`:**
  - The history runs where `d("erosion") > 0 && climate > 0`, or `d("continents") > 0`. With `continents` 0, there are no plates and no uplift: rivers only.
  - Its height replaces the crust's before the craters.
  - After stages 2 to 5 (craters, lava, stamps), `rivers()` runs once on the final height and writes `flood.y`. `uRivers` is 1 only then.
  - `tmean`, `climate` and `hadley` are computed before stage 1.

- [ ] **Step 1:** Write the tests:
  - `resample_round_trip`: 32 → 64 → 32 keeps a smooth field within 1e-3, and `downsample_faces` keeps the mean exactly.
  - `history_deterministic`: `history_n` 32, `out_n` 32, run twice: byte-identical.
  - `history_same_world_any_size`: `history_n` 32 at `out_n` 16, 32 and 64. Each, brought to 16, compared with the 32 run brought to 16:
    - land-only correlation above 0.9;
    - land RMS height within 10%;
    - the same land mask on over 95% of texels.
  - `history_land_share`: Earth-like (R 6371, `water_km` 2.7, continents 1) gives land on 15% to 50% of the world.
  - `history_no_pits`: on the result, under plain steepest descent with no filling, under 0.5% of land texels are local minima outside lakes. Noise fails this.
  - `history_without_plates`: `continents` 0 with rain gives `river` above 0.5 somewhere, and no texel of `crust_km` above 0.
  - `dry_plates_bounded`: `water_km` 0 with continents 1. The highest point is under 12 km, and everything is finite.
  - `locked_rain_follows_star`: a locked world. The mean rain within 30° of the sub-stellar point is over twice that beyond 120°.
  - In `test_rocky` (GPU), `earthlike_bakes`: `worlds/twins/earth_twin.toml` at 64 has a sea, land on 15% to 50%, and `flood.y` above 0.5 somewhere.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run the full suite (`ctest --test-dir build-$USER -j4`). Expected: PASS. The tests that pinned the old terrain (`test_rocky`: `earth`, `slow`, `cut`, `dry`) get rulings, each changed to check the new behaviour and named in the ledger.
- [ ] **Step 5:** Commit: "history: plates, rivers, lakes and sediment over 200 Myr, cascaded to the output".

### Task 6: Measure, tune, and the user's round (phase 1)

**Files:**
- Modify:
  - `docs/terrain-measure.md` ("after");
  - `DESIGN.md §6.1`;
  - `ROADMAP.md`: *Erosion*'s first two items; the "Materials from the world's story" item superseded;
  - `docs/diversity-baseline.md`.

- [ ] **Step 1:** Bake Task 2's set at 512 and run `terrain.py`. Record the time per world, `earth_twin` at 1024, and a 128 sheet's total time. Expected:
  - `tau` within 0.07 of the reference;
  - `concavity` within 0.15;
  - `rough` within 0.15;
  - `skew` of the same sign;
  - `drainage` and `flat` within a factor of 2;
  - the fBm control fails at least two of these;
  - the times within the Global Constraints.

  Tune the rates in "Units and starting rates" where the numbers say so. Each change is a ledgered ruling, and drawn wet worlds 1, 13, 18, 34 and 39 must move with Earth, not against it. A missed time budget is a ruling: threads first, then fewer cascade steps, then the refine on the GPU, which is a new plan.
- [ ] **Step 2:** Look at the height maps close up beside crops of the user's Wikimedia map (`out/reference/`): branching down to the texel, flat filled basins and lakes, old worn ranges beside young sharp ones.
- [ ] **Step 3:** Run `tools/sheet.py phase1-draw --draw 42` and compare it with `step5-draw`. Expected: the wet worlds' novelty and spread hold or rise.
- [ ] **Step 4:** Make a blind round, `/home/programming/ecumene-blind/2026-11-2X-terrain`, in the pairs form:
  - before and after for `earth_twin`, `desert`, `ocean` and drawn wet worlds 1, 13 and 18, as lit globes at 512 with auto exposure;
  - a pair of height-map crops, before and after, beside a reference crop.

  The question: "Which reads more like a place that formed over a long history?"
- [ ] **Step 5:** Update the documents; run the full suite; commit and push: "Phase 1: evolving terrain; measure, sheets and a round".

---

## Appendix: the review, and what was done

| Finding (severity) | Done |
|---|---|
| Uplift units unspecified; test rate 1000× too small (must) | "Units and starting rates"; efficiency 0.02; tests at 0.5 km/Myr |
| Uplift on land only contradicts ridges and arcs (must) | Uplift everywhere; rivers above the sea only |
| Priority-flood receivers biased to diagonals; float fill stalls (must) | Steepest descent by chord distance; lakes by a basin graph (Cordonnier 2019); doubles; `no_diagonal_bias` |
| Lakes never fill; Gauss-Seidel unstable and not conservative (must) | Exact two-pass tree solve; lake and sea settling; `sediment_conserved`, `closed_basin_fills` |
| Fading epochs flatten every range (must) | Belts with their own windows; one in three active at the end |
| The refine adds no sub-texel structure (must) | Erodibility at every scale; a cascade with scaled `dt`, uplift kept on |
| `continents` 0 wet worlds lose rivers; `flood.y` would be noise (must) | The history runs for any world with rain; `rivers()` after stage 5 |
| Stale rivers after craters and lava; crust resampled from the output (must) | `rivers()` on the final height; crust run at 256 |
| Bilinear downsampling aliases (must) | Area-weighted downsample, bilinear upsample |
| Tests that can't fail: cone, `history_drains`, correlation (must) | Funnel; `history_no_pits`; land-only correlation, RMS and mask, both directions |
| The 8-bit reference corrupts `flat` and `tau`; pixel lags (must) | ETOPO 2022 float DEM; lags in km; the 8-bit map for crops only |
| `tau` and `rough` can be matched by noise (must) | `concavity` and `skew` added; an fBm control must fail |
| Explicit diffusion needs about 75 substeps (should) | Implicit, 3 sweeps |
| Time budget at its edge; deserts over (should) | Budget 60 s Earth, 90 s any, at 512; chord distance; 4 threads; Task 3 times a step |
| Rings and the two views get different exposures (should) | `test_ring_shares_exposure`; the side view uses the first view's factor |
| Old tests pin the old terrain; desert cliff (should) | Rulings in Task 5; `crust_fades_with_continents` |
| Locked worlds rain by latitude (note) | Rain by the sub-stellar angle; `locked_rain_follows_star` |
| `area` float against double; Dijkstra and warp unspecified (note) | `area_km2` double; `warp_noise`; Dijkstra over `chord_km` |
| GPU refine (Schott 2023) (should) | Deferred: the fallback in Task 6 if the time budget is missed |
| Spreading fans, MFD in deposition (note) | Deferred to phase 2, with sediment's materials |
