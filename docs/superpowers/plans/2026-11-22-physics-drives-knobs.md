# The physical description drives the look (step 2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A world described only by what it is (size, age, heat, tidal heating, ices, air, water, light) bakes to a coherent look, with every low-level `rock.*` and the giants' weather knobs it doesn't set derived from those physical keys.

**Architecture:** `src/core/derive.cpp` gains two functions that map a `World` to knob values: `derive_rock_knobs` and `derive_giant_knobs`. `rocky_description` and `giant_description` (in `src/core/bake.cpp`) lay them down first; any explicit `rock.*` / `giant.*` key then overrides. A world with a body but no `rock.*` or `giant.*` keys becomes rocky (or a giant, by its envelope as today). `ecumene derive` prints each knob, derived or set.

**Tech Stack:** C++17 (CPU only; no shader changes); the CTest `world` test (`tests/test_world.cpp`); `tools/sheet.py` for the look.

**Spec:** `docs/superpowers/specs/2026-11-22-random-world-diversity-design.md` (§Steps 2). Baseline: `docs/diversity-baseline.md`.

## Global Constraints

- Every new key goes in `src/core/params.cpp` with its unit, range and effect (`PRINCIPLES §4`). Regenerate with `ecumene params --markdown > docs/parameters.md`.
- Reproducible from the world file alone (`§9`). Derivation is a pure function of the `World`, with no randomness.
- An explicit low-level key always wins over a derived one. Explicit `history.*` keys override their own defaults.
- No backward compatibility. Existing worlds may change; the changes are shown on sheets, and blind where it matters.
- Look changes are judged on lit spheres (`§1`).
- Anti-goals: knobs drawn independently; colour-only variety; stamped overlays; a relation tuned so Mars comes out right (`§6`).
- The one-world switches (`sulfur`, `paterae`, `lineae`, `chaos`, `nitrogen`, `tholins`) are step 4's. This plan derives none of them.
- Builds use `-j4` in `build-$USER/`. Bake sheets at `--size 128`.

## Review Focus

- **Extreme or sparse descriptions.** Examples: only `body.radius_km`; insolation 5000 or 0.0001; radius 200 or 9000 km; age 0.01 or 13. Every derived knob must be finite and inside its `RockParam` wild range. Test: `knobs_in_range` (a sweep over the whole space).
- **Smoothness (`docs/unified_space.md`).** A derived knob must not jump as one physical key moves a little. Test: `knobs_smooth` (a sweep in steps of 1%; the largest step stays under 0.1 of the knob's wild span, integer knobs excepted).
- **An explicit key next to a derived one.** The explicit key wins; derivation still sets the others. Tests: `explicit_rock_key_wins`, `explicit_history_key_wins`.
- **The empty world stays empty.** `grey.toml` has no body keys. Test: `grey_stays_empty`.
- **The giant port check (`tests/test_giant.cpp`).** It compares world files to fluid_advect's options. It must compare the model, not the derived defaults, so it calls `giant_description(w, false)`. Test: that the ctest `giant` passes unchanged.

---

## The relations

Below, `R` is radius in km and `g` is gravity. `A` is `body.age_gyr` (default 4.5) and `S` is insolation. `P` is `composition.atmosphere_bar`, `W` is `composition.water` (km) and `H` is `body.tidal_heating` (default 0). `s(x)` is `smooth01`. `T0 = mean_surface_k(S, 0)` (airless) and `Tm = mean_surface_k(S, P)`. These are the starting constants; Task 5 tunes them on sheets. Each one lives in a named `constexpr` in `derive.cpp`, with a comment giving its anchor.

| Quantity | Relation | Anchors (hand-written files) |
|---|---|---|
| `heat_past` | `R/6371 + 3H` | Moon 0.27, Mars 0.53, Earth 1, Io 3.3 |
| `heat_now` (radiogenic) | `R/6371 · exp((4.5 − A)/3)` | equals `R/6371` at 4.5 Gyr |
| `composition.ice` default | `0.6 · s((190 − T0)/50) · (1 − s(H/0.6))` | Callisto 0.6, Ceres ~0.5, Mars 0, Io 0 |
| `history.tectonics` default `Tc` | `s((heat_now − 0.6)/0.4) · s(W/0.1)` | Earth 1, Venus 0, Mars 0 |
| `history.volcanism` default `V` | `s((heat_past − 0.1)/0.6)` | Moon 0.19, Venus 1 |
| `history.crater_density` default `C` | `1 − exp(−A/1.5)` | 4.5 Gyr: 0.95 |
| resurfacing `Rs` | `max(Tc, s((heat_now + 3H − 0.5)/0.5))` | Venus 0.97, Io 1, Moon 0 |
| `craters` | `C · (1 − Rs) · (1 − 0.4·s(P/0.005)) · (1 − 0.5·s(W/0.5))` | Moon 0.95, Mars ~0.57, Earth 0 |
| `degradation` | `clamp(0.6·(A/4.5)^0.3 + 0.2·ice + 0.2·s(P/0.01), 0, 1)` | Moon 0.6, Callisto ~0.72 |
| `rays` | `min(0.5, 0.05·(4.5/A)^0.5 · (1 + ice) · (1 − s(P/0.001)))` | Moon 0.05, Mars 0 |
| `volcanism` (lava share) | `0.6 · V · (1 − Tc) · (1 − s(ice/0.4))` | Moon 0.11, Venus 0.6, Earth 0, Callisto 0 |
| `flood_time` | `0.6 + 0.3·s((heat_now − 0.1)/0.9)` | Venus 0.9, Moon ~0.65 |
| `shields` (integer) | `round(6 · s((heat_now − 0.3)/0.5) · (1 − Tc) · (1 − s(ice/0.4)))` | Mars 3, Venus 6, Moon 0 |
| `rift` | `s((heat_now − 0.3)/0.3) · (1 − Tc)` | Mars 0.85, Moon 0 |
| `continents` | `Tc` | Earth 1 |
| `roughness` | `(1.62/g)^0.2 · (1 − 0.6·ice)` | Moon 1, Earth ~0.7 |
| `ice` | `composition.ice` | |
| `dust` | `0.9 · s(P/0.003) · (1 − s(W/0.3)) · (1 − s((P − 1)/2))` | Mars 0.9, Earth 0, Venus 0 |
| `rust` | `dust · ox`, where `ox` comes from `composition.atmosphere`: co2, o2, h2o or so2 give 1; n2 or unset gives 0.5; h2, ch4 or nh3 give 0 | Mars 0.9 |
| `albedo` | `0.12 + 0.1·ice + 0.12·dust` | Moon 0.12, Mars ~0.23 |
| `caps` (deg) | For a volatile, dry world (`P > 0.001` and `W < 0.2`) with `Tp < 200 K`: `90 − 30·s((200 − Tp)/40)`. Otherwise 0. `Tp` is `surface_k_at(Tm, hadley, 1)`. | Mars ~85 |
| `clouds` | `0.6 · s(W/0.5) · s(P/0.3)` | Earth 0.6, Mars 0 |
| `dust_storms` (integer) | `round(2 · dust · (1 − s(P/0.5)))` | Mars 2 |
| `valleys` | `0.6 · s(P/0.003) · (1 − s(W/0.3)) · s((T0 − 150)/50) · (1 − s((Tm − 400)/100))` | Mars 0.6, Venus 0 |
| `erosion` | `s(W/0.2) · s(P/0.3)` | Earth 1 |

Giants. `M = g·R² / (24.79 · 71492²)` is mass in Jupiters. `T` is the cloud-top temperature: `giant.temperature`, else `giant_top_k(S)`.

| Quantity | Relation | Anchors |
|---|---|---|
| `P_tot` (emitted, Jupiter = 1) | `(T/165)^4` | Saturn 0.45, Neptune 0.036 |
| `F_int` (Jupiter = 1) | `M^0.6 · (4.5/A)^1.25` | Saturn 0.49, Neptune 0.17 |
| `turbulence` | `clamp(0.78 + 0.12·log10(P_tot), 0.2, 0.95)` | Jupiter 0.78 |
| `activity` | `clamp(0.5 + 0.2·log2(F_int/P_tot), 0.1, 0.9)` | Jupiter 0.5, Neptune 0.9 |
| `haze` | `clamp(0.2 + 0.4·s((165 − T)/70) + 0.2·s((20 − g)/12), 0, 0.9)` | Jupiter 0.2, Saturn ~0.52 |

These are deliberately left alone:
- `largest_basin`, `iron`, `mare_dark`, `crater_slope` and `dichotomy`: composition and chance, which step 3 draws.
- The ring keys: their chance and age are step 3's draw too.
- The giants' `storms` and `vortices`: counts no physical key here predicts well.
- `rock.atmosphere`: the lab's air, not used by Ecumene yet. `composition.haze` already tints the veil.

---

### Task 1: The physical keys, the kind, and the derivation hook

**Files:**
- Modify: `src/core/params.cpp`
  - add `body.tidal_heating` (number, Io = 1, 0 to 3)
  - add `composition.ice` (number, 0 rock to 1 ice; default from the ice line)
  - mark `body.age_gyr` and `history.*` in use, with effects that name what they drive
- Modify: `src/core/derive.hpp`, `src/core/derive.cpp`
- Modify: `src/core/bake.cpp`:
  - `is_rocky`: true with `rock.*` keys, or when the world is not a giant and has `body.radius_km`
  - `rocky_description`: derived knobs first, then the existing mapping
  - `giant_description(const World &, bool derive = true)`
- Modify: `src/core/bake.hpp` (`giant_description`'s new parameter)
- Modify: `tests/test_world.cpp` (a new `knobs()` called from `main`; the existing `derived()` check "no rock.*: not rocky" becomes rocky)
- Modify: `tests/test_giant.cpp:246` (`giant_description(w, false)`)

**Interfaces:**
- Produces:
  - `std::map<std::string, double> derive_rock_knobs(const World &world)`: keys are `rock_params()` keys without the `rock.` prefix. In this task it returns only `ice` (from `composition.ice` or its default). Tasks 2 and 3 fill in the rest.
  - `std::map<std::string, double> derive_giant_knobs(const World &world)`: keys are `giant_params()` keys. Empty in this task.
  - `double physical(const World &, const char *key)`: a physical key's value or its default (`body.age_gyr` 4.5, `body.tidal_heating` 0, `composition.water` 0, `composition.atmosphere_bar` 0, `star.insolation` 1, `body.gravity` 1.62, `body.radius_km` 1737).
  - `derive_report` prints a `knobs` block: one line per derived knob, `rock.KEY  VALUE  (derived)` or `(set)`.

- [ ] **Step 1:** Write the failing tests in `knobs()`:
  - `grey_stays_empty`: `parse_world("look = 1\n", "g")` gives `!is_rocky(w) && !is_giant(w)`.
  - `physical_only_is_rocky`: `[body] radius_km = 3390` gives `is_rocky`. The same body at 71492 km gives `is_giant && !is_rocky`.
  - `explicit_rock_key_wins`: `[body] radius_km = 2410` plus `[star] insolation = 0.0369`. `rocky_description` gives `values["ice"]` within 0.05 of 0.6. Adding `[rock] ice = 0.1` gives exactly 0.1.
  - Update the existing `derived()` line to expect `"surface seen"` in the report.
- [ ] **Step 2:** Build and run: `cmake --build build-$USER -j4 && ctest --test-dir build-$USER -R world --output-on-failure`. Expected: FAIL (`derive_rock_knobs` undeclared).
- [ ] **Step 3:** Implement the keys, `physical`, the two functions (`ice` only), `is_rocky`, and the description hooks. Add the `knobs` block to `derive_report`. Make the `giant_description` change in the giant test.
- [ ] **Step 4:** Run `ctest --test-dir build-$USER -R "world|giant|bake" --output-on-failure`. Expected: PASS.
- [ ] **Step 5:** Run `build-$USER/ecumene params --markdown > docs/parameters.md`. Commit: "derive.cpp: physical keys drive knobs; a body alone is a rocky world".

### Task 2: Heat and age: craters, lava, tectonics

**Files:**
- Modify: `src/core/derive.cpp` (`derive_rock_knobs`: the heat, age and impact rows of the table, and the `history.*` defaults)
- Test: `tests/test_world.cpp` (`knobs()`)

**Interfaces:**
- Consumes: `derive_rock_knobs`, `physical` (Task 1).
- Produces: in `derive.hpp`, `double heat_past(const World &)`, `double heat_now(const World &)` and `double tectonics(const World &)` (the default of `history.tectonics`, or the explicit value). Task 3 uses `tectonics`.

- [ ] **Step 1:** Write the failing tests. Each world has physical keys only; `K(w)` is `derive_rock_knobs(w)`.
  - `moon_like`: R 1737, g 1.62, S 1. Expect `craters > 0.85` and `0.05 <= volcanism <= 0.25`. Expect `degradation` within 0.05 of 0.6.
  - `earth_like`: R 6371, g 9.81, S 1, P 1, W 2.7. Expect `continents > 0.9` and `craters < 0.05`.
  - `venus_like`: R 6052, g 8.87, S 1.91, P 92. Expect `0.01 <= craters <= 0.3`, `volcanism > 0.4`, `continents < 0.1` and `shields >= 3`.
  - `io_like`: R 1822, g 1.8, S 0.0369, H 1. Expect `craters < 0.05`, `volcanism > 0.4` and `ice == 0`.
  - `older_more_craters`: the Moon at A 1, then 4.5. Expect fewer craters at 1.
  - `tidal_resurfaces`: the Moon with H 0 then H 1. Expect `craters` to fall.
  - `explicit_history_key_wins`: Earth with `history.tectonics = 0`. Expect `continents == 0`.
- [ ] **Step 2:** Run `ctest -R world`. Expected: FAIL on the first assertion.
- [ ] **Step 3:** Implement the heat and age rows as tabled, with named constants.
- [ ] **Step 4:** Run `ctest -R world`. Expected: PASS.
- [ ] **Step 5:** Commit: "derive.cpp: heat and age set craters, lava and tectonics".

### Task 3: Ice, air and water

**Files:**
- Modify: `src/core/derive.cpp` (the ice, air and water rows: `albedo`, `dust`, `rust`, `caps`, `clouds`, `dust_storms`, `valleys`, `erosion`, `roughness`; `caps` uses `surface_k_at` and `hadley_edge_deg`, already in `derive.cpp`)
- Test: `tests/test_world.cpp`

**Interfaces:**
- Consumes: `tectonics`, `physical` (Tasks 1 and 2).

- [ ] **Step 1:** Write the failing tests.
  - `mars_like`: R 3390, g 3.71, S 0.431, P 0.006, `atmosphere = "co2"`. Expect:
    - `dust > 0.6` and `rust > 0.6`
    - `60 <= caps <= 88`
    - `rift > 0.5` and `valleys > 0.3`
    - `dust_storms >= 1`
  - `callisto_like`: R 2410, g 1.24, S 0.0369. Expect `0.4 <= ice <= 0.7`, `volcanism < 0.02` and `dust == 0`.
  - `reducing_air_no_rust`: Mars with `atmosphere = "ch4"`. Expect `rust == 0`.
  - `wet_world_no_caps`: the Earth of Task 2. Expect `caps == 0`, `dust < 0.05` and `erosion > 0.9`.
  - `knobs_in_range`: sweep the grid below. Every value must be finite and within its `RockParam`'s `[wild_low, wild_high]`.
    - R in {200, 1000, 3000, 6371, 9000}
    - S in {1e-4, 0.01, 0.4, 1, 30, 5000}
    - P in {0, 0.001, 0.01, 1, 90}
    - W in {0, 0.1, 3}
    - A in {0.01, 4.5, 13}
    - H in {0, 1}
    - g = 9.81·(R/6371)
  - `knobs_smooth`: along each axis from Mars (S, P, W, A, H, R), in 200 steps of 1%. The largest change between neighbours stays under 0.1 of the wild span, integer knobs excepted.
- [ ] **Step 2:** Run `ctest -R world`. Expected: FAIL.
- [ ] **Step 3:** Implement the rows as tabled.
- [ ] **Step 4:** Run `ctest -R world`. Expected: PASS.
- [ ] **Step 5:** Commit: "derive.cpp: ices, air and water set dust, caps, clouds and erosion".

### Task 4: Giants' weather from heat and light

**Files:**
- Modify: `src/core/derive.cpp` (`derive_giant_knobs`: `turbulence`, `activity`, `haze`)
- Modify: `src/core/bake.cpp` (`giant_description`: when `derive`, the derived knobs go in before the `giant.*` keys)
- Test: `tests/test_world.cpp`

**Interfaces:**
- Consumes: `derive_giant_knobs`, `giant_description(w, derive)` (Task 1).

- [ ] **Step 1:** Write the failing tests.
  - `jupiter_like`: R 71492, g 24.79, S 0.0369. Expect `0.7 <= turbulence <= 0.85` and `0.4 <= activity <= 0.6`.
  - `cold_light_giant_hazier`: Saturn (R 60268, g 10.44, S 0.011) has more `haze` than the Jupiter above, which has more than one at T 1650.
  - `young_giant_more_active`: Jupiter at A 0.5 has more `activity` than at 4.5.
  - `explicit_giant_key_wins`: `giant.turbulence = 0.3` gives 0.3 in `giant_description(w).values`.
  - `no_derive_keeps_defaults`: `giant_description(w, false)` has no `turbulence` entry.
- [ ] **Step 2:** Run `ctest -R "world|giant"`. Expected: `world` FAILs; `giant` PASSes.
- [ ] **Step 3:** Implement as tabled.
- [ ] **Step 4:** Run `ctest -R "world|giant"`. Expected: PASS.
- [ ] **Step 5:** Commit: "derive.cpp: a giant's heat and light set its turbulence, activity and haze".

### Task 5: Twins, sheets, tuning and the documents

**Files:**
- Create: `worlds/twins/{moon,mars,mercury,callisto,earth,venus,jupiter}_twin.toml`. Each holds only the physical keys of its hand-written file (`star`, `body`, `composition`; no `rock.*` or `giant.*`), with `name = "X_twin"`.
- Modify: `src/core/derive.cpp` (constants, if the sheets say so)
- Modify: `DESIGN.md §5` (a row per derived knob group: From → Drives, citing `derive.cpp`)
- Modify: `docs/diversity-baseline.md` (a "After step 2" section)
- Modify: hand-written worlds: an explicit pin, with a comment, only where derivation knowingly moves a real body away from itself (expected: Uranus's `activity` and `haze`, since Uranus has no internal heat)

- [ ] **Step 1:** Rebuild. Run `tools/sheet.py step2-known` on the same files as `baseline-known`. Then run `tools/sheet.py step2-twins worlds/twins/*.toml`.
- [ ] **Step 2:** View `step2-known` beside `baseline-known` (colour and grey), and each twin beside its hand file. Expected:
  - every twin reads as the same kind of world as its original
  - the novelty of each twin against its original (in `report.json`) is under the median nearest-neighbour distance of the known worlds (0.86)
  - no known world turns incoherent (anti-goal 1)
  
  Any change of constant is a ledgered ruling naming the sheet that motivated it. Check other worlds too, not only the anchor bodies (`§6`): add `--seeds 3` of the twins.
- [ ] **Step 3:** Pin the hand-written files where the sheet shows a real body pulled off itself. Rerun `ctest --test-dir build-$USER` (all of it). Expected: PASS, apart from known GPU-only failures, each named.
- [ ] **Step 4:** Make a blind round: old bake against new for up to four hand-written worlds whose features moved most between `baseline-known` and `step2-known`. Render with pbr_lab as in earlier rounds; build it with `make_round.py` into `/home/programming/ecumene-blind/`.
- [ ] **Step 5:** Update `DESIGN.md §5` and `docs/diversity-baseline.md` (spread, novelty, twin distances). Copy the sheets to `out/gallery/diversity/`. Commit: "Step 2: physical keys drive the look; twins and sheets".
