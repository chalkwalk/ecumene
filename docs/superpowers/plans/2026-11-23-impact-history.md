# Impact history from the seed (step 5, second process) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Airless and cratered worlds stop being one grey Moon. Each world's largest basin, crater size distribution and crustal dichotomy are an accident of its history. The world's seed draws them, scaled by its size and kind. Today every world without explicit keys gets the same 1500 km basin, slope 2 and no dichotomy.

**Architecture:**
- `derive_rock_knobs` sets `largest_basin`, `crater_slope` and `dichotomy`.
- It uses uniforms drawn from `world.seed`: SplitMix64, one stream per knob, so the same seed always gives the same history.
- Explicit keys override as before. The hand-written worlds set these keys and don't move.

**Spec:** `docs/superpowers/specs/2026-11-22-random-world-diversity-design.md` (§Steps 5, new processes by measured gain). Chosen because the step 5 sheet's largest look-alike group is the airless worlds (8 of 42 grey moons).

## Global Constraints

- The seed picks the instance, never the kind. Each knob's range follows from the physics: `R`, the ice and the plates.
- Smooth along the physical axes for a fixed seed: the step 2 sweeps cover it.

## Relations

`u1..u4` are uniforms in [0, 1) drawn from the seed.

| Knob | Relation | Anchors |
|---|---|---|
| `largest_basin` | `clamp(R · (0.6 + 0.9·u1), 100, 4000)` km | Caloris 0.64 R, South Pole–Aitken 1.44 R, Herschel 0.7 R |
| `crater_slope` | `1.8 + 0.4·u2` | the realistic range |
| `dichotomy` | `(u3 < 0.35 ? 0.3 + 0.7·u4 : 0) · s((R − 800)/400) · (1 − s(ice/0.2)) · (1 − plates)` | Mars, the Moon's lopsided crust; a third of worlds |

## Review Focus

- **Determinism:** the same seed gives the same knobs.
- **Small worlds and icy crusts** get no dichotomy.
- **The basin** scales with the radius.

### Task 1: The derivation

- [ ] **Step 1:** Write `impacts()` in `test_world`:
  - over seeds 1..300 of a Moon-like body, `largest_basin / R` lies within 0.6 to 1.5, and max/min > 2;
  - `1.8 <= crater_slope <= 2.2`;
  - the share with `dichotomy > 0` lies between 0.25 and 0.45;
  - an R 400 body and an icy body (`composition.ice = 0.6`) have `dichotomy == 0` on every seed;
  - the same seed gives the same knobs.
- [ ] **Step 2:** Run it. Expected: FAIL.
- [ ] **Step 3:** Implement as tabled.
- [ ] **Step 4:** Run the full ctest; expected: PASS. Commit.

### Task 2: The sheet

- [ ] **Step 1:** Run `tools/sheet.py step5b-draw --draw 42`. Compare with `step5-draw` (spread 2.39, median novelty 0.745), especially the airless cells.
- [ ] **Step 2:** Add a DESIGN §5 row and a baseline section. Commit and push.

## Outcome (2026-11-23 04:27): reverted

The sheet (`step5b-draw`) measured a loss: median novelty 0.745 to 0.67, and the airless worlds' mean 0.52 to 0.48. The spread was flat at 2.40. In the renders the airless worlds still read as one grey Moon. The basin and slope barely show at sheet scale, and no dichotomy is visible. What tells real airless worlds apart is mostly colour and albedo: dark carbonaceous, bright basaltic (Vesta), Mercury's grey. The sheet's grey-matched features can't see those, so a gain there needs a colour feature in the measure first.
