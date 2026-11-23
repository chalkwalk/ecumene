# One-world switches as conditioned processes (step 4) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The processes that only hand-written worlds reach today appear in any world whose conditions call for them:
- a cloud deck under thick clear air (Venus)
- sulfur and calderas from tides (Io)
- an ice shell's cracks and chaos (Europa, Enceladus)
- nitrogen ice and tholins in the cold (Pluto)

**Architecture:** All four are derivations in `src/core/derive.cpp`, keyed like step 2's knobs and overridden by any explicit key. The deck also needs one change in `src/core/bake.cpp`: a rocky world under thick clear air bakes the flow's deck rather than a plain veil, with a deck temperature and cloud family derived from its light and gas.

**Tech Stack:** C++17; the CTest `world` test; `tools/sheet.py`.

**Spec:** `docs/superpowers/specs/2026-11-22-random-world-diversity-design.md` (§Steps 4). The step 3 finding that ordered this plan: `docs/diversity-baseline.md` (Step 3).

## Global Constraints

- Conditions replace the switches; the switches stay as overrides (an explicit `rock.*` or `giant.*` key wins).
- Every derived value is inside its key's wild range, and smooth along each physical axis (step 2's `knobs_in_range` and `knobs_smooth` sweeps cover the new rock knobs automatically).
- No stamping (`fence #5`). These knobs drive the existing processes in `src/rock/`; nothing new is overlaid.
- Ordered by measured gain: the deck first (six of 42 drawn worlds were blank veils), then the others.

## Review Focus

- **Earth must not get a deck.** 1 bar of clear air leaves 82% of the surface visible. Test: `earth_no_deck`.
- **Titan keeps its orange haze veil.** A haze-dominated veil isn't a deck. Test: `titan_no_deck`.
- **The deck fades in,** rather than switching on, as pressure rises. Test: `deck_fades_in` (`deck_weight` is continuous and 0 at 1 bar).
- **Io-likes don't also get a Europa shell,** and Europa-likes no sulfur. Test: `io_not_shelled`, `europa_no_sulfur`.
- **The hand-written Io, Europa, Enceladus and Pluto stay as they are,** because they set these knobs explicitly. Test: the sheet's known worlds barely move (Task 5).

---

## The relations

Notation as in step 2: `T0` is `mean_surface_k(S, 0)`, `H` is `body.tidal_heating`, `ice` is the derived or explicit crust ice, `vis` is `surface_visibility(world)`, `s` is `smooth01`.

| Knob | Relation | Anchor |
|---|---|---|
| deck weight `w` | for a rocky world without `giant.*` keys: `s((0.3 − vis.visible)/0.25) · (1 − s((vis.haze_share − 0.4)/0.2))` | Venus 1, Earth 0, Titan 0 |
| deck: `giant.temperature` | `196.6 · S^0.25` (a bright deck's effective temperature) | Venus ~231 K |
| deck: family | `sulfuric` when the gas is co2 or so2 and the top is above 180 K; otherwise the model's own choice from the temperature | Venus sulfuric |
| deck: `band_contrast`, `detail` | the model's defaults × `w`; `haze` is `max(derived, 0.9·(1 − w))` | near plain at small `w` |
| `sulfur` | `s((H − 0.3)/0.4) · (1 − s(ice/0.2))` | Io 1, Europa 0 |
| `paterae` (integer) | `round(150 · (R/1822)^1 · s((H − 0.3)/0.5))` | Io ~150 |
| lava share | step 2's, × `(1 − 0.8·sulfur)` | Io's surface is sulfur, not basalt |
| shell `sh` | `s((ice − 0.15)/0.25) · s(H/0.15) · (1 − s((T0 − 170)/30))` | Europa, Enceladus 1; Callisto 0 (no tides) |
| `lineae` (integer) | `round(400 · (R/1561)^0.6 · sh)` | Europa 400, Enceladus ~140 |
| `chaos` | `0.5 · sh · s(H/0.4)` | Europa ~0.5 |
| `nitrogen` | `0.05 · s((60 − T0)/15) · s(ice/0.4) · s(R/800)` | Pluto 0.05; Callisto 0 |
| `tholins` | `0.8 · s((80 − T0)/30) · s(P/2e-6)` | Pluto 0.8; airless 0 |

---

### Task 1: The deck under thick clear air

**Files:**
- Modify: `src/core/derive.hpp`, `src/core/derive.cpp`:
  - `double deck_weight(const World &)`
  - `std::string derive_giant_family(const World &)`; "" means the model chooses
  - in `derive_giant_knobs`, when `deck_weight > 0`: temperature, band_contrast, detail, haze
- Modify: `src/core/bake.cpp`:
  - in `bake_world`, `flow` is also true when `deck_weight(world) > 0`
  - `giant_description` uses `derive_giant_family` when there's no `giant.family` and `derive` is on
- Test: `tests/test_world.cpp` (`processes()`)

- [ ] **Step 1:** Write the failing tests:
  - `venus_deck`: `deck_weight(VENUS) > 0.95`; `derive_giant_family(VENUS) == "sulfuric"`; derived `temperature` within 10 K of 231.
  - `earth_no_deck`: `deck_weight(EARTH) == 0`.
  - `titan_no_deck`: R 2575, S 0.011, P 1.5, haze 4 gives 0.
  - `deck_fades_in`: Venus's body from 1 to 100 bar in 1% steps. `deck_weight` rises monotonically, with no step over 0.05.
- [ ] **Step 2:** Run `test_world`. Expected: compile FAIL.
- [ ] **Step 3:** Implement as tabled.
- [ ] **Step 4:** Run `ctest -R "world|bake|rocky|giant"`. Expected: PASS. Then bake `worlds/twins/venus_twin.toml` at 128 and view it as a globe: a banded deck, not a plain veil.
- [ ] **Step 5:** Commit: "derive: a deck under thick clear air".

### Task 2: Tides: sulfur and calderas

- [ ] **Step 1:** Tests:
  - `io_like` (step 2's IO): `sulfur > 0.9`, `100 <= paterae <= 200`, `volcanism < 0.2`.
  - `europa_no_sulfur`: R 1561, g 1.31, S 0.0369, H 0.3. Expect `sulfur < 0.05`.
  - The Moon has `paterae == 0`.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run. Expected: PASS.
- [ ] **Step 5:** Commit: "derive: tides make sulfur and calderas".

### Task 3: An ice shell: lineae and chaos

- [ ] **Step 1:** Tests:
  - `europa_like`: `lineae` within 300 to 500, `chaos > 0.3`.
  - `enceladus_like`: R 252, g 0.113, S 0.011, H 0.3. Expect `lineae` within 80 to 220.
  - `io_not_shelled`: `lineae == 0`.
  - `callisto` (H 0): `lineae == 0`.
- [ ] **Steps 2-5:** As Task 2. Commit: "derive: a tidally flexed ice shell cracks".

### Task 4: The cold: nitrogen and tholins

- [ ] **Step 1:** Tests:
  - `pluto_like`: R 1188, g 0.62, S 0.000642, P 1e-5. Expect `0.03 <= nitrogen <= 0.05` and `tholins > 0.6`.
  - Callisto: `nitrogen < 0.005` and `tholins == 0`.
- [ ] **Steps 2-5:** As Task 2. Commit: "derive: nitrogen ice and tholins in the cold".

### Task 5: Twins, sheets and the documents

- [ ] **Step 1:** Add `worlds/twins/{io,europa,enceladus,pluto}_twin.toml`: physical keys, plus `body.tidal_heating` (Io 1, Europa 0.3, Enceladus 0.3).
- [ ] **Step 2:** Rerun `step4-known` (as baseline-known), `step4-twins` and `step4-draw --draw 42`. Compare with step 3:
  - the veiled drawn worlds now have decks
  - each twin is near its original
  - the known worlds barely move
  - spread and novelty are up
  
  Tune where the sheet says so, with ledgered rulings.
- [ ] **Step 3:** Run the full ctest. Add a scoring round: the six drawn veiled worlds and the four new twins.
- [ ] **Step 4:** Update `DESIGN.md §5` (a row per process) and `docs/diversity-baseline.md` (Step 4). Copy the sheets to the gallery. Commit and push.
