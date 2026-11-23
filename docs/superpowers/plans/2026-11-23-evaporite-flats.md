# Evaporite flats (step 5, first process) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Dry worlds whose air once ran water show the beds of their dried seas as bright salt flats in the lowest basins. Today every drawn dusty world is the same Mars.

**Architecture:**
- A new rocky knob, `salt` (0 to 1), in `src/rock/rocky.cpp`'s PARAMS.
- On the CPU, the vanished sea's level: the level that would hold `salt · 0.3 km` of water over the height map. This is the same bisection as today's sea, factored into `level_holding`.
- `rock_surface.comp` crusts the dry ground below that level with salt. It takes the two spare uniform slots (`uSalt`, `uPaleoSea`).
- `derive_rock_knobs` sets `salt` where old valleys say water ran and the world is now dry.

**Spec:** `docs/superpowers/specs/2026-11-22-random-world-diversity-design.md` (§Steps 5: "salt and evaporite flats"). Chosen first because the step 4 sheets show dusty worlds, a seventh of every draw, all alike.

## Global Constraints

- A process, not a stamp (`fence #5`): the flats are where water would pool on this height map, so they follow the basins.
- `rock.salt` goes in PARAMS with unit, range and effect; regenerate `docs/parameters.md`.
- Explicit `rock.salt` overrides. Mars, which has no visible flats, pins `salt = 0` in its file.

## Review Focus

- **Wet worlds (Earth):** no salt. Test: `salt_none_wet`.
- **Airless worlds:** no salt. Test: `salt_none_airless`.
- **The level:** it holds exactly the water asked, on a synthetic height map. Test: `level_holding_flat` and `level_holding_bowl`.
- **The ranges and smoothness sweeps** (step 2) cover the new knob automatically.

### Task 1: The knob, the level, the derivation

- [ ] **Step 1:** Write the tests:
  - `level_holding` (in `test_rocky`, CPU only): on a flat map of heights 0, holding 0.3 km gives a level within 1e-6 of 0.3.
  - On a map half at 0 and half at 10, holding 0.3 km gives 0.6.
  - In `test_world`: a dusty Mars-like world (as `MARS`, with water 0) has `salt > 0.3`; Earth and the Moon have `salt == 0`.
- [ ] **Step 2:** Run them; expected: FAIL.
- [ ] **Step 3:** Implement:
  - `double level_holding(const std::vector<float> &h, const std::vector<double> &area, double water_km)` in `rocky.cpp`, used by the sea too
  - PARAMS entry `{"salt", 0, 0, 0, 0, 1, ..., "Evaporite flats: the dried beds of old seas in the lowest basins, crusted with salt."}`
  - in derive: `salt = valleys_factor` (the same factors as `valleys`, without its 0.6)
- [ ] **Step 4:** Run; expected: PASS. Commit.

### Task 2: The shader, and the sheet

- [ ] **Step 1:** Pass `uSalt` and `uPaleoSea` (km). In `rock_surface.comp`, after the dust: where the ground is above the sea and below the paleo level, mix toward a salt crust (bright cream, mottled with polygons by noise) with weight `smooth01((uPaleoSea − h)/0.15) · uSalt`; a darker mud fringe sits just inside the old shore.
- [ ] **Step 2:** Run the full ctest. Bake `drawn_20` (dusty) at 256 and view it: flats in the low basins, following them.
- [ ] **Step 3:** Run `tools/sheet.py step5-draw --draw 42`. Compare spread and novelty with `step4-draw` (the measured gain), and look at the dusty cells.
- [ ] **Step 4:** Document (DESIGN §5 row, `docs/diversity-baseline.md` Step 5). Commit and push.
