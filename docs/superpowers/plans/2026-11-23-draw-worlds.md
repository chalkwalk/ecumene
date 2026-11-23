# Draw whole worlds (step 3) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `ecumene draw SEED [-o FILE]` writes a world file of physical keys only, drawn from a plausible population in formation order, so a seed gives a world nobody wrote. `tools/sheet.py --draw N` sheets N of them.

**Architecture:** `src/core/draw.cpp` holds a seeded draw (SplitMix64, as `src/rock/rocky.cpp`'s `Rng`) and a TOML writer. Step 2's derivation turns the physical keys into knobs at bake time, so drawn worlds pick up every later improvement to derivation. The class (airless, icy, dusty, wet, volcanic, veiled, giant) only stratifies the draw; it is written as a comment, never as a key.

**Tech Stack:** C++17; the CTest `world` test; Python `tools/sheet.py` with its unittest.

**Spec:** `docs/superpowers/specs/2026-11-22-random-world-diversity-design.md` (§Steps 3). Step 2: `docs/superpowers/plans/2026-11-22-physics-drives-knobs.md`.

## Global Constraints

- Physical keys only: `star.*`, `body.*`, `composition.*` (and `look`, `seed`, `name`). No `rock.*`, `giant.*` or `history.*`.
- Reproducible: the same SEED gives the same text, byte for byte, on any machine. No `std::` distributions; draws use the explicit SplitMix64 and formulas below.
- Every drawn value lies inside its key's range in `params.cpp`, so `ecumene check` passes.
- The draw is conditioned in formation order: star, class, size and gravity, insolation, ices, air (kept or lost by escape), water, age, tidal heating, locking, rotation, obliquity.
- Classes are stratified with equal weights; the population is for variety, not exoplanet statistics (spec non-goal).
- Anti-goal: incoherent worlds (spec, approach B). Every drawn world must read as a place that formed.

## Review Focus

- **Seeds at the edges.** SEED 0 and 4294967295, and every seed in 1..2000: each must parse with no warnings. Test: `draw_parses_clean`.
- **Escape.** Air must never be kept on a body too small or hot to hold it, except where the class forces air, and there the size is redrawn. Test: `draw_air_kept_by_escape`.
- **Wet worlds out of the liquid range.** A wet world whose mean temperature isn't between 260 and 330 K is a contradiction. Test: `draw_wet_is_temperate`.
- **Kinds.** A giant draw must bake as a giant and every other class as rocky (`is_giant`, `is_rocky`). Test: `draw_kinds`.
- **`-o` onto an existing file.** It overwrites, as `bake -o` does. Unwritable paths give an error naming the path. Test: by hand in Task 1 step 4.

---

## The population

Notation: `U(a,b)` is uniform; `L(a,b)` is log-uniform; `p(x)` is a chance. `rho` is the bulk density in g/cm³, and `g = 2.796e-4 · rho · R` (m/s²; R in km).

| Draw | Rule |
|---|---|
| star | M 40%, K 25%, G 20%, F 15%; subclass `U(0,9)` rounded; text e.g. `"M4"` |
| class | one of 7, equal weights |
| airless | R `L(300, 4000)`, rho `U(2.5, 5.5)`, S `L(0.02, 40)`, P 0 |
| icy | R `L(200, 3000)`, rho `U(1.4, 2.4)`, S `L(1e-4, 0.03)`, `composition.ice` `U(0.3, 0.9)`; p(0.5) tidal heating `U(0.05, 0.8)` |
| dusty | R `L(1500, 7000)`, rho `U(3.5, 5.5)`, S `L(0.15, 3)`, P `L(0.002, 0.3)`, W `p(0.5)·L(0.001, 0.08)`, gas co2 70% / n2 |
| wet | R `L(4000, 9000)`, rho `U(4.5, 6)`, P `L(0.3, 4)`, W `L(0.15, 8)`, gas n2 60% / co2; S solved so `mean_surface_k(S, P)` = a target `U(265, 320)` K |
| volcanic | p(0.5) a tidal moon: R `L(1000, 3000)`, rho `U(2.8, 3.8)`, S `L(0.005, 0.1)`, H `U(0.6, 1.6)`; else young and hot: R `L(4000, 8000)`, rho `U(4.5, 6)`, age `L(0.03, 0.8)`, S `L(0.5, 2000)` |
| veiled | R `L(2500, 9000)`, rho `U(1.8, 5.5)`, P `L(5, 150)`, S `L(0.005, 3)`; p(0.5) haze `L(0.5, 6)`; gas co2 50% / n2 |
| giant | mass `L(0.03, 8)` Jupiters; R = 71492 · (0.35 + 0.65·s(log10(M/0.03)/1.2)) · (1 + 0.3·s(log10(S/30)/2)); g = 24.79 · M · (71492/R)²; S `L(1e-4, 3000)` |
| age | `U(0.5, 10)` Gyr unless the class set it |
| air kept | for the classes that may have air (airless has none; icy and volcanic draw it): escape index `q = v_esc² / T0` with `v_esc² = 2·g·R/1000` (km²/s²) and `T0 = mean_surface_k(S, 0)`. The air is kept with chance `s((q − 0.03)/0.08)`; icy keeps `L(1e-5, 2)` bar, volcanic `L(1e-4, 0.05)`. Classes that require air (dusty, wet, veiled) redraw R, up to 20 times, until `q > 0.06`; then they force it. |
| tidally locked | M with S > 0.2: 0.8; K with S > 0.5: 0.3; otherwise 0.03; never a giant above S 100 without it (hot Jupiters lock: always) |
| rotation | locked: `L(100, 2000)` h; giant `U(8, 20)`; else `L(8, 200)` |
| obliquity | p(0.9) `|N(0, 12)|`; else `U(0, 180)` |
| seed | the bake's seed is SEED itself |

The class goes in a comment on the file's second line: `# drawn: class icy, star M4 (ecumene draw 17)`.

---

### Task 1: `ecumene draw`

**Files:**
- Create: `src/core/draw.hpp`, `src/core/draw.cpp` (added to `ecumene_core` in `CMakeLists.txt`)
- Modify: `src/cli/main.cpp` (`cmd_draw`, USAGE: `ecumene draw SEED [-o FILE]`, with stdout when there is no `-o`)
- Test: `tests/test_world.cpp` (`draws()`)

**Interfaces:**
- Produces:
  - `enum class DrawClass { Airless, Icy, Dusty, Wet, Volcanic, Veiled, Giant }`
  - `struct Drawn { DrawClass cls; std::string text; }`
  - `Drawn draw_world(uint32_t seed)`
  - `const char *class_name(DrawClass)`

- [ ] **Step 1:** Write the failing tests in `draws()`:
  - `draw_same_seed_same_text`: `draw_world(7).text == draw_world(7).text`, and seed 8 differs.
  - `draw_parses_clean`: for seeds 0, 4294967295 and 1..2000, `parse_world(text)` has no warnings and no `rock.`, `giant.` or `history.` in the text.
  - `draw_classes_balanced`: over 1..2000, each class appears between 200 and 380 times.
  - `draw_kinds`: Giant gives `is_giant`; every other class gives `is_rocky && !is_giant`.
  - `draw_air_kept_by_escape`: for non-forced classes with `composition.atmosphere_bar > 0`, `q > 0.005`. Dusty, wet and veiled have `q > 0.06`, or else were forced (count those: under 5%).
  - `draw_wet_is_temperate`: for Wet, `260 <= mean_surface_k(S, P) <= 330`.
  - `draw_icy_is_cold`: for Icy, `mean_surface_k(S, 0) < 190`.
- [ ] **Step 2:** Build and run `test_world`. Expected: FAIL to compile (`draw_world` undeclared).
- [ ] **Step 3:** Implement as tabled. `Rng` is SplitMix64 with `uniform()` from the top 53 bits; `normal()` is Box-Muller. One `Rng` per seed, draws in the order of the table, so adding a later draw doesn't move the earlier ones. The wet class's S is solved by bisection on `mean_surface_k`.
- [ ] **Step 4:** Run `test_world`; expected PASS. Then check by hand:
  - `ecumene draw 17` prints a file, and `ecumene draw 17 -o /tmp/x.toml && ecumene check /tmp/x.toml` is clean.
  - `-o /nonexistent/x.toml` errors with the path.
- [ ] **Step 5:** Commit: "ecumene draw: a world of physical keys from a seed".

### Task 2: `tools/sheet.py --draw N`

**Files:**
- Modify: `tools/sheet.py`
  - `drawn_worlds(binary, n, first=1) -> [(name, text)]`, running `ecumene draw k` for k in first..first+n−1
  - `--draw N`, with `--first K` (default 1)
  - novelty of drawn worlds is against all of `worlds/**`
- Test: `tests/test_sheet.py`

- [ ] **Step 1:** Test `test_drawn_worlds` with a fake binary: a shell script in a temp directory that prints `look = 1\nseed = $2\nname = "drawn_$2"\n`. Expect `drawn_worlds(fake, 3, first=5)` to give names `drawn_5..drawn_7`, each text containing its seed.
- [ ] **Step 2:** Run it; expected FAIL.
- [ ] **Step 3:** Implement. The draw's name line is `name = "drawn_SEED"`. Labels on the sheet add the class from the comment (`drawn_17 icy`).
- [ ] **Step 4:** Run `python3 -m unittest tests.test_sheet`; expected PASS.
- [ ] **Step 5:** Commit: "sheet.py --draw: sheets of drawn worlds".

### Task 3: The drawn sheets, tuning, a scoring round

- [ ] **Step 1:** Run `tools/sheet.py step3-draw --draw 42` (six of each class, more or less).
- [ ] **Step 2:** Look at the sheet and the grey. Expected:
  - every world reads as a place that formed (anti-goal 1)
  - the classes look different from each other in grey
  - the spread is at or above the known worlds' (2.95)
  - median novelty is well above the seed variants' (0.67)
  
  Tune population constants where a class reads wrong. Each change is a ledgered ruling naming the cells that motivated it.
- [ ] **Step 3:** Make a scoring round (`make_round.py`, `sheets` form, columns `["formed? [0-10]", "note"]`): 12 drawn globes (`tools/globe.py`, bakes at 256), two per class except giants, asking "Does this read as a place that formed?". Write it to `/home/programming/ecumene-blind/2026-11-23-drawn`.
- [ ] **Step 4:** Add a "Step 3" section to `docs/diversity-baseline.md` with the numbers and what reads alike. Add a `DESIGN.md §5` paragraph on the draw. Copy the sheets to `out/gallery/diversity/`. Commit: "Step 3: drawn worlds; sheets and a scoring round".
