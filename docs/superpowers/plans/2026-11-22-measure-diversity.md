# Measure diversity (step 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A contact sheet of many baked worlds, its greyscale twin, and two numbers (spread, novelty), so every later step's gain in diversity is seen and measured.

**Architecture:** `tools/sheet.py` bakes world files with `build-$USER/ecumene` (cached by the file's hash), renders each with `tools/globe.py` at two phases, computes structure features from the greyscale globes, and writes the sheets and a JSON report. Pure functions (features, spread, novelty, grey matching) are unit-tested without baking.

**Tech Stack:** Python 3, numpy, Pillow (as `globe.py`); `unittest`; CTest runs it.

**Spec:** `docs/superpowers/specs/2026-11-22-random-world-diversity-design.md` (§Steps 1). Steps 2 to 5 get their own plans after the baseline sheet.

## Global Constraints

- Builds `-j4` in `build-$USER/`; bakes for sheets at `--size 128` unless asked.
- Reproducible: same world files, same sheet and numbers.
- Metrics explain, eyes decide (`PRINCIPLES §2`): the report prints numbers beside the sheet, never alone.
- Outputs under `out/sheets/NAME/` (ignored by git); bake cache under `out/sheet-cache/`.

## Review Focus

- A world whose bake fails (bad key, GPU lost): the sheet still renders, with that cell marked and the failure in the report. Test: `test_failed_bake_cell`.
- A ringed world: rendered with `globe.ringed` at the same globe size, so rings don't shrink the planet and skew features (features read the globe only). Test: `test_features_ignore_outside_disc`.
- A uniform world (`grey.toml`): features finite (no divide by zero), novelty 0 to itself. Test: `test_uniform_world_features_finite`.
- Duplicate world names from seed variants: cells keyed by file, names suffixed with the seed. Test: `test_seed_variants_named_apart`.
- A changed world file re-bakes (cache keyed by content and the binary's mtime). Test: `test_cache_key_changes_with_content`.

---

### Task 1: Light from any direction in `globe.py`

**Files:**
- Modify: `tools/globe.py` (`globe`, `ringed`: add `light=LIGHT`)
- Test: `tests/test_sheet.py`

**Interfaces:**
- Produces: `globe(bake_dir, name, n=480, ..., light=LIGHT)`, `ringed(..., light=LIGHT)`; `light` is a unit 3-vector in view space (+z toward the viewer).

- [ ] **Step 1:** Test `test_globe_light_moves_terminator`: bake-free; build a tiny fake bake dir in a temp folder (`NAME_world.json` with `{"maps": {}}`, a flat grey 64x32 albedo and a flat (0.5,0.5,1) normal equirect), render with light `(1,0,0)` and `(-1,0,0)`; assert the right half is brighter in the first and the left half in the second.
- [ ] **Step 2:** Run `python3 -m unittest tests.test_sheet -v`; expect FAIL (unexpected keyword `light`).
- [ ] **Step 3:** Thread `light` through `globe` (replacing the global in its body) and `ringed` (its shadow test and ring lighting).
- [ ] **Step 4:** Run the test; expect PASS. Render `out/fix/b-giants-jupiter` with `tools/globe.py` defaults; it must be byte-identical to before (default unchanged).
- [ ] **Step 5:** Commit "globe.py: light from any direction".

### Task 2: Structure features, grey matching, spread and novelty

**Files:**
- Create: `tools/diversity.py`
- Test: `tests/test_sheet.py`

**Interfaces:**
- Produces:
  - `grey_matched(rgba: np.ndarray) -> np.ndarray` (float HxW, disc only; luminance, then mean 0.5 and std 0.18 inside the disc; NaN outside)
  - `features(grey: np.ndarray) -> dict[str, float]` with keys `contrast` (std before matching, from the luminance), `slope` (log-log power spectrum slope of the disc's central square), `edges` (share of pixels with gradient > 0.08), `banding` (energy of latitude-only variation over total), `blobs` (local extrema per 1000 px at 3 px blur)
  - `normalise(rows: list[dict]) -> np.ndarray` (z-scores over the set; a constant column gives 0)
  - `spread(x: np.ndarray) -> float` (mean pairwise Euclidean distance)
  - `novelty(x: np.ndarray, known: np.ndarray) -> np.ndarray` (each row's distance to its nearest row of `known`)

- [ ] **Step 1:** Tests: `test_banding_separates_bands_from_noise` (horizontal stripes > 0.8, white noise < 0.2); `test_grey_matched_moments` (mean 0.5 ± 0.01, std 0.18 ± 0.01 in the disc); `test_uniform_world_features_finite`; `test_spread_zero_for_identical`; `test_novelty_nearest` (`novelty([[0,0],[3,4]], [[0,0],[10,0]]) == [0, 5]`); `test_features_ignore_outside_disc` (same disc, different border pixels: equal features).
- [ ] **Step 2:** Run; expect FAIL (no module `diversity`).
- [ ] **Step 3:** Implement the five functions in `tools/diversity.py` (numpy only).
- [ ] **Step 4:** Run; expect PASS.
- [ ] **Step 5:** Commit "diversity.py: structure features, spread and novelty".

### Task 3: `tools/sheet.py`, baking, sheets and report

**Files:**
- Create: `tools/sheet.py`
- Modify: `CMakeLists.txt` (`add_test(NAME sheet COMMAND python3 -m unittest tests.test_sheet WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})`), `tests/test_sheet.py`
- Modify: `DESIGN.md §10` (one paragraph: the sheet, the grey sheet, spread and novelty)

**Interfaces:**
- Consumes: `globe`, `ringed` (Task 1); `grey_matched`, `features`, `normalise`, `spread`, `novelty` (Task 2).
- Produces: CLI `tools/sheet.py NAME WORLD.toml... [--seeds N] [--size 128] [--ecumene PATH] [--known worlds]`, writing `out/sheets/NAME/{sheet.png, grey.png, report.json, report.md}`. `--seeds N` turns each file into N files with `seed = 1..N` (names `NAME_sK`). `report.json`: `{"spread": f, "worlds": [{"file", "name", "novelty", "features", "error"}]}`; novelty against all `worlds/**/*.toml` except the sheet's own files.
- `cache_key(toml_text: str, binary: Path) -> str` (sha1 of the text and the binary's mtime).

- [ ] **Step 1:** Tests: `test_cache_key_changes_with_content`; `test_seed_variants_named_apart` (`seed_variants(text, 3)` gives three texts with `seed = 1..3` and names `x_s1..x_s3`); `test_failed_bake_cell` (`cell_image(None, n)` returns an n-by-2n image with a red cross, and the report row has `error`).
- [ ] **Step 2:** Run; expect FAIL.
- [ ] **Step 3:** Implement: bake with `subprocess.run([ecumene, "bake", file, "-o", dir, "--size", size, "--no-exr"])`, cached in `out/sheet-cache/KEY/`; each cell is the globe lit by `LIGHT` (phase 1) beside it lit from the side `(0.95, 0.2, 0.25)` normalised (phase 2), 192 px each; grid 6 columns, names under each cell; grey sheet from `grey_matched` of phase 1; features from phase 1's grey globe; spread over the sheet; `report.md` a table sorted by novelty, the spread on top.
- [ ] **Step 4:** Run tests; expect PASS. Then `ctest --test-dir build-$USER -R sheet`; expect PASS.
- [ ] **Step 5:** Commit "sheet.py: contact sheets, greyscale test, spread and novelty".

### Task 4: The baseline

**Files:**
- Create: `out/sheets/baseline-known/`, `out/sheets/baseline-seeds/` (outputs, not committed); `docs/diversity-baseline.md` (committed: the numbers and what the sheets show)

- [ ] **Step 1:** `tools/sheet.py baseline-known worlds/rocky/*.toml worlds/giants/*.toml worlds/veiled/*.toml worlds/catalogue/*.toml` (every known world; novelty is then against the others).
- [ ] **Step 2:** `tools/sheet.py baseline-seeds worlds/rocky/moon.toml worlds/rocky/mars.toml worlds/rocky/earth.toml worlds/giants/jupiter.toml --seeds 6`: what a seed alone gives today. (Not `grey.toml`: it is the empty world; the spec's "24 seeds of grey.toml" is corrected here.)
- [ ] **Step 3:** Look at both sheets and greys; write `docs/diversity-baseline.md`: spread of each, the median novelty of seed variants, and a few lines on what reads alike in grey. Expect seed variants' novelty near 0 (the finding that motivated the design).
- [ ] **Step 4:** Copy the four sheet images to `out/gallery/diversity/` (browse set `ecumene`), commit the doc.
