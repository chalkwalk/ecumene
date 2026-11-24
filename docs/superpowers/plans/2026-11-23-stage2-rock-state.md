# Stage 2: Rock State Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The history carries what the ground is made of (`rock` with its age, `regolith`) and how hard it is (`hardness`), and hardness, not random noise, sets how fast rock wears.

**Architecture:** A new `src/rock/state.{hpp,cpp}` holds the rock kinds, a two-layer column per texel (the surface kind over the kind beneath it), and the small operations that change it (lay down, wear, bury, weather, resample). `run_history`'s loop (`src/rock/history.cpp`) applies them every step: sediment buried past a depth becomes sedimentary rock, belts metamorphose what they squeeze, arcs lay volcanics, ridges make young basalt, erosion wears through layers, rain weathers bedrock to regolith. Erodibility becomes the old noise (now variation within a kind) times the kind's own factor, normalised so the land's mean is unchanged at the start. The bake can write the state as a map for review.

**Tech Stack:** C++17, CMake/Ninja, the existing CPU history (`src/rock/history.cpp`, `landscape.cpp`, `plates.cpp`), `tests/check.hpp`.

**Spec:** `docs/superpowers/specs/2026-11-23-three-passes-design.md` (State fields; Stages, row 2).

## Global Constraints

- Deterministic (`PRINCIPLES §9`); serial or at most 4 threads.
- Time: an Earth-like world at 512 within 60 s on this machine (52 s today).
- Every new world-file key in `src/core/params.cpp` with unit, range and effect (`PRINCIPLES §4`). This stage adds none.
- No backward compatibility for looks; nothing moves unchosen (the Earth twin "unchanged or better", judged by a blind round).
- Rock kinds, from the spec: crystalline basement, feldspathic highland, basalt, arc volcanic, metamorphic, sedimentary rock, ice.
- `hardness` "derived from `rock`, its age and its weathering; it replaces today's random erodibility field (the noise stays, as variation within one rock kind)."
- Builds `-j4` in `build-$USER/`; `ctest --test-dir build-$USER -j4` is the suite (17 tests today).

## Review Focus

1. Output sizes the history grid doesn't divide, or smaller than it (24, 48, 96, 384): the state comes back at the output's size, kinds never blended into a kind that isn't there. Test: Task 2's `state_any_size`.
2. A wet world with no plates (`continents` 0, rain > 0): no plates to read; the state starts all basalt and runs. Test: Task 2's `state_no_plates`.
3. A dry plate world (rain 0): no regolith, no burial, belts still metamorphose; nothing NaN. Test: Task 2's `state_dry_plates`.
4. An icy crust (`ice` >= 0.5) with rain or plates: ice everywhere at the start, finite hardness. Test: Task 1's `rock_start` and Task 3's `hardness_finite`.
5. A world all under the sea at the start: the land mean used to normalise is empty; fall back to the whole world's mean. Test: Task 3's `hardness_all_sea`.

---

### Task 1: The rock column and its operations

**Files:**
- Create: `src/rock/state.hpp`, `src/rock/state.cpp` (add to `ecumene_core` in `CMakeLists.txt`)
- Test: `tests/test_landscape.cpp` (new `rock_layers()`, `rock_start()`)

**Interfaces:**
- Consumes: `Plates` (`land`, `id`) from `src/rock/plates.hpp`.
- Produces, in `namespace ecumene::rock`:

```cpp
enum class Rock : uint8_t { Basement, Highland, Basalt, Arc, Metamorphic, Sedimentary, Ice, Count };
constexpr float ALL_THE_WAY = 1e9f;   // a surface kind with nothing else beneath it

struct RockState {
    std::vector<uint8_t> rock, below;   // the kind at the bedrock's surface, and the kind beneath it
    std::vector<float> top_km;          // the surface kind's thickness over `below`
    std::vector<float> formed_myr;      // when the surface kind formed or was last reworked, on the history's clock
    std::vector<float> regolith_km;     // weathered bedrock in place (part of the bedrock's column, not sediment)
    std::vector<float> strain_km;       // belt uplift gathered since the kind last changed
    std::vector<float> arc_km;          // arc uplift gathered likewise
};

// Continental crust (land > 0.5) basement formed at -2000 Myr; the rest basalt
// at -100 Myr; ice >= 0.5: all ice at -4000 Myr. An empty Plates: all basalt.
RockState initial_rock(const Plates &p, std::size_t texels, double ice);
// A new kind `km` thick on top: the surface kind goes beneath (a sedimentary
// cover over sedimentary rock thickens it instead).
void lay_down(RockState &s, std::size_t t, Rock r, double km, double now_myr);
// The surface kind remade where it stands (metamorphism, new ocean crust): no layer beneath.
void rework(RockState &s, std::size_t t, Rock r, double now_myr);
// The bedrock lowered by `km`: regolith goes first, then the surface kind; worn
// through, the kind beneath shows, all the way down.
void wear(RockState &s, std::size_t t, double km);
// Sediment past BURY_KM (0.3) becomes sedimentary rock (the height is unchanged).
void bury(RockState &s, std::vector<float> &sediment, double now_myr);
// Rain weathers bedrock on land to regolith: P0 rain_rel exp(-regolith / H0) per Myr,
// P0 = 0.1 km/Myr, H0 = 0.0005 km. rain_rel: rain over the world's mean rain (0 with none).
void weather(RockState &s, const std::vector<float> &rain_rel, const std::vector<float> &h, double sea_km, double dt_myr);
// To another face size: kinds by the nearest texel (never blended), the rest bilinear.
RockState resample_state(const RockState &s, int from_n, int to_n);
```

- [ ] **Step 1: Write the failing tests.**

```cpp
void rock_layers()
{
    RockState s;   // one texel: basement all the way down
    s.rock = {uint8_t(Rock::Basement)}; s.below = s.rock; s.top_km = {ALL_THE_WAY};
    s.formed_myr = {-2000}; s.regolith_km = {0}; s.strain_km = {0}; s.arc_km = {0};
    lay_down(s, 0, Rock::Sedimentary, 0.1, 50);
    CHECK(s.rock[0] == uint8_t(Rock::Sedimentary) && s.below[0] == uint8_t(Rock::Basement) && s.top_km[0] == 0.1f);
    lay_down(s, 0, Rock::Sedimentary, 0.1, 60);   // more of the same thickens it
    CHECK(std::abs(s.top_km[0] - 0.2f) < 1e-6 && s.below[0] == uint8_t(Rock::Basement));
    s.regolith_km[0] = 0.01f;
    wear(s, 0, 0.05);                              // regolith first, then rock
    CHECK(s.regolith_km[0] == 0 && std::abs(s.top_km[0] - 0.15f) < 1e-6);
    wear(s, 0, 0.3);                               // worn through: the basement shows
    CHECK(s.rock[0] == uint8_t(Rock::Basement) && s.top_km[0] == ALL_THE_WAY);
    rework(s, 0, Rock::Metamorphic, 80);
    CHECK(s.rock[0] == uint8_t(Rock::Metamorphic) && s.below[0] == uint8_t(Rock::Metamorphic) && s.formed_myr[0] == 80);
    // bury: only the excess over 0.3 km turns to rock
    std::vector<float> sed = {0.5f};
    bury(s, sed, 90);
    CHECK(std::abs(sed[0] - 0.3f) < 1e-6 && s.rock[0] == uint8_t(Rock::Sedimentary) && std::abs(s.top_km[0] - 0.2f) < 1e-6);
    // weather: none without rain or under the sea; less the thicker it is
    std::vector<float> h = {1.0f}, none = {0.0f}, rain = {1.0f};
    weather(s, none, h, 0, 1);
    CHECK(s.regolith_km[0] == 0);
    weather(s, rain, h, 2.0, 1);   // under the sea
    CHECK(s.regolith_km[0] == 0);
    weather(s, rain, h, 0, 0.001);
    const float first = s.regolith_km[0];
    weather(s, rain, h, 0, 0.001);
    CHECK(first > 0 && s.regolith_km[0] - first < first);
}

void rock_start()
{
    const Grid g = make_grid(32, 6371);
    const Plates p = make_plates(g, 7, 1.0);
    const RockState s = initial_rock(p, g.dir.size(), 0);
    int basement = 0, basalt = 0;
    for (std::size_t t = 0; t < g.dir.size(); t++) {
        const Rock want = p.land[t] > 0.5f ? Rock::Basement : Rock::Basalt;
        CHECK(s.rock[t] == uint8_t(want) && s.top_km[t] == ALL_THE_WAY);
        basement += want == Rock::Basement, basalt += want == Rock::Basalt;
    }
    CHECK(basement > 0 && basalt > 0);
    const RockState icy = initial_rock(p, g.dir.size(), 0.6);
    CHECK(std::all_of(icy.rock.begin(), icy.rock.end(), [](uint8_t r) { return r == uint8_t(Rock::Ice); }));
    const RockState lid = initial_rock(Plates{}, g.dir.size(), 0);   // no plates
    CHECK(std::all_of(lid.rock.begin(), lid.rock.end(), [](uint8_t r) { return r == uint8_t(Rock::Basalt); }));
    // resample: kinds by the nearest texel, only kinds that were there
    const RockState up = resample_state(s, 32, 48);
    CHECK(up.rock.size() == std::size_t(6) * 48 * 48 && up.regolith_km.size() == up.rock.size());
    CHECK(std::all_of(up.rock.begin(), up.rock.end(),
                      [](uint8_t r) { return r == uint8_t(Rock::Basement) || r == uint8_t(Rock::Basalt); }));
}
```

Add both to `main`.

- [ ] **Step 2: Run, expect FAIL** (`rock/state.hpp` missing). `cmake --build build-$USER -j4 --target test_landscape`.

- [ ] **Step 3: Implement** `state.hpp`/`state.cpp` to the interfaces above. `resample_state` uses `upsample_faces`/`downsample_faces` for the float fields, and for the kinds the texel of the source grid nearest each target texel's direction (`cube_texel_direction`, then the source face texel it falls in).

- [ ] **Step 4: Run, expect PASS**: `build-$USER/test_landscape`; then the whole suite.

- [ ] **Step 5: Commit**: "rock: the rock column, two layers deep, and the ways it changes".

---

### Task 2: The history carries the state

**Files:**
- Modify: `src/rock/history.hpp`, `src/rock/history.cpp` (`tectonic_uplift`, `run`, `run_history`)
- Test: `tests/test_landscape.cpp` (new `state_history()`, extend `history()`'s `any_output_size`)

**Interfaces:**
- Consumes: Task 1's `RockState` and operations.
- Produces:
  - `std::vector<float> tectonic_uplift(const Plates&, const std::vector<Belt>&, const Grid&, double t_myr, std::vector<float> *arc_out = nullptr);` — `arc_out`, when given, receives the arc's part of the result (envelope times `volcanic`).
  - `HistoryInput::ice` (double, default 0).
  - `History::state` (`RockState` at `out_n`), with `formed_myr` turned into an age before present: `age_myr = SPAN_MYR - formed_myr` (stored back in `formed_myr`; documented on the field).

Each step of the main run, after `advance()` and the load sink, in this order:
1. `wear` by the bedrock's lowering, `max(0, (b_before + up·dt) - b_after)` with `b = h - sediment`;
2. `bury`;
3. belts: `strain_km += max(0, (tect - arc)·dt)`; past `META_KM = 3`, `rework(Metamorphic)` and reset `strain_km`; not on `Ice`;
4. arcs: `arc_km += max(0, arc·dt)`; past `ARC_KM = 0.5`, `lay_down(Arc, arc_km)` and reset;
5. ridges: where the boundary opens (`convergence_km_myr < 0`), its belt is active at `t`, `to_boundary_km < 60` and `land < 0.5`: `rework(Basalt)`;
6. `weather` with the step's rain over its mean.

The cascade levels carry the state (`resample_state` with `h`) and apply 1, 2 and 6 only: their uplift is the last moment's, held. The `out_n < n` path resamples it too.

- [ ] **Step 1: Write the failing tests.**

```cpp
void state_history()
{
    auto earthlike = [](double continents, double rain, double water) {
        HistoryInput in;
        in.seed = 5; in.radius_km = 3000; in.continents = continents; in.water_km = water;
        in.rain_strength = rain; in.history_n = 32; in.out_n = 32;
        in.crust_256.assign(std::size_t(6) * 32 * 32, 0.0f);
        return run_history(in);
    };
    const History wet = earthlike(1, 1, 2);
    std::array<int, int(Rock::Count)> n{};
    for (uint8_t r : wet.state.rock) n[r]++;
    CHECK(n[int(Rock::Sedimentary)] > 0 && n[int(Rock::Metamorphic)] > 0 && n[int(Rock::Arc)] > 0);   // belts_rework
    bool young_basalt = false, regolith = false;
    for (std::size_t t = 0; t < wet.state.rock.size(); t++) {
        young_basalt |= wet.state.rock[t] == uint8_t(Rock::Basalt) && wet.state.formed_myr[t] < 20;   // a ridge's
        regolith |= wet.state.regolith_km[t] > 0;
        CHECK(wet.sediment[t] <= 0.3f + 1e-4f);                                                      // buried past 0.3
        CHECK(std::isfinite(wet.state.top_km[t]) && wet.state.top_km[t] > 0);
    }
    CHECK(young_basalt && regolith);
    // determinism: the same input, the same state
    const History again = earthlike(1, 1, 2);
    CHECK(again.state.rock == wet.state.rock && again.state.formed_myr == wet.state.formed_myr);
    // state_dry_plates: no rain, no regolith, no burial; belts still squeeze
    const History dry = earthlike(1, 0, 0);
    CHECK(std::all_of(dry.state.regolith_km.begin(), dry.state.regolith_km.end(), [](float v) { return v == 0; }));
    CHECK(std::count(dry.state.rock.begin(), dry.state.rock.end(), uint8_t(Rock::Metamorphic)) > 0);
    // state_no_plates: rain and no plates: basalt, worn and weathered, nothing NaN
    const History lid = earthlike(0, 1, 0.5);
    for (std::size_t t = 0; t < lid.state.rock.size(); t++)
        CHECK(std::isfinite(lid.height[t]) && lid.state.rock[t] != uint8_t(Rock::Metamorphic));
}
```

In `history()`'s `any_output_size` loop (sizes 24 and 48, `history_n = 32`), add:

```cpp
        CHECK(hs.state.rock.size() == hs.height.size() && hs.state.formed_myr.size() == hs.height.size());   // state_any_size
```

- [ ] **Step 2: Run, expect FAIL** (no `History::state`).

- [ ] **Step 3: Implement** as the order above. `run()` gains `RockState &state`, the step's clock (`t0_myr`, each step at `t0 + s·dt`), and an optional tectonics bundle (`const Plates *`, `const std::vector<Belt> *`, `double active`; null in the cascade). `tectonic_uplift` fills `arc_out` before adding the arc in, scaled by `active` as the uplift is.

- [ ] **Step 4: Run, expect PASS**; the whole suite. The bake does not read the state yet, so `test_rocky` and the twins are unchanged: check `build-$USER/ecumene bake worlds/twins/earth_twin.toml --size 256 --no-exr` gives the same `height` PNG as before (`cmp`).

- [ ] **Step 5: Commit**: "history: the rock state through the history: burial, belts, arcs, ridges, wear and weathering".

---

### Task 3: Hardness replaces random erodibility

**Files:**
- Modify: `src/rock/state.hpp`, `src/rock/state.cpp`, `src/rock/history.cpp`
- Test: `tests/test_landscape.cpp` (new `hardness()`)

**Interfaces:**
- Produces:

```cpp
// The kind's erodibility, relative (builder's values, a ledgered ruling if changed):
// Basement 0.5, Highland 0.8, Basalt 0.7, Arc 1.2, Metamorphic 0.6, Ice 1.5,
// Sedimentary 1.5 + 1.5 exp(-age / 30 Myr) (young beds are less compacted).
double rock_erodibility(Rock r, double age_myr);
// Each texel's erodibility: the noise (variation within a kind) times its
// kind's, times 1 + 0.5 s(regolith / 0.001 km) (weathered), times 1 + 3 s(sediment / 0.05 km)
// (loose cover), over `norm`.
std::vector<float> erodibility_from_state(const RockState &s, const std::vector<float> &sediment,
                                          const std::vector<float> &noise, double now_myr, double norm);
// The norm that makes the land's mean (above `sea_km`; the whole world if none
// is) equal the noise's mean there, at the run's start.
double erodibility_norm(const RockState &s, const std::vector<float> &sediment, const std::vector<float> &noise,
                        const std::vector<float> &h, double sea_km, double now_myr);
```

`run()` computes `erodibility_from_state` each step (the norm once, at the main run's start, and kept through the cascade) in place of the fixed `erod`.

- [ ] **Step 1: Write the failing tests.**

```cpp
void hardness()
{
    CHECK(rock_erodibility(Rock::Sedimentary, 0) > rock_erodibility(Rock::Sedimentary, 200));   // compaction
    CHECK(rock_erodibility(Rock::Sedimentary, 200) > rock_erodibility(Rock::Arc, 0));
    CHECK(rock_erodibility(Rock::Arc, 0) > rock_erodibility(Rock::Basalt, 0) &&
          rock_erodibility(Rock::Basalt, 0) > rock_erodibility(Rock::Metamorphic, 0) &&
          rock_erodibility(Rock::Metamorphic, 0) > rock_erodibility(Rock::Basement, 0));
    // hard_stands: half basement, half young sedimentary rock, the same uplift and rain:
    // after the run the basement half stands higher.
    const Grid g = make_grid(24, 1000);
    const std::size_t T = g.dir.size();
    RockState s = initial_rock(Plates{}, T, 0);
    for (std::size_t t = 0; t < T; t++)
        if (g.dir[t].x > 0)
            s.rock[t] = s.below[t] = uint8_t(Rock::Basement);
        else
            lay_down(s, t, Rock::Sedimentary, 50, 0);
    std::vector<float> h(T, 1.0f), sed(T, 0), up(T, 0.2f), rain(T, 1.0f), noise(T, 1.0f);
    Rates k; k.dt_myr = 1; k.sea_km = -1e9;
    const double norm = erodibility_norm(s, sed, noise, h, k.sea_km, 0);
    for (int i = 0; i < 40; i++)
        advance(g, h, sed, up, erodibility_from_state(s, sed, noise, i, norm), rain, k, uint32_t(i + 1));
    double hard = 0, soft = 0;
    for (std::size_t t = 0; t < T; t++) (g.dir[t].x > 0 ? hard : soft) += h[t];
    CHECK(hard > soft);
    // hardness_all_sea: no land at the start: the whole world's mean, finite
    std::vector<float> deep(T, -5.0f);
    const double n2 = erodibility_norm(s, sed, noise, deep, 0.0, 0);
    CHECK(std::isfinite(n2) && n2 > 0);
    // hardness_finite: an icy crust, loose cover, thick regolith
    RockState icy = initial_rock(Plates{}, T, 0.6);
    std::fill(icy.regolith_km.begin(), icy.regolith_km.end(), 0.01f);
    std::vector<float> loose(T, 0.2f);
    for (float e : erodibility_from_state(icy, loose, noise, 0, 1.0))
        CHECK(std::isfinite(e) && e > 0);
}
```

- [ ] **Step 2: Run, expect FAIL** (undeclared).

- [ ] **Step 3: Implement**, and switch `run()` to it.

- [ ] **Step 4: Run, expect PASS**; the whole suite. Time an Earth-like 512 bake (`/usr/bin/time build-$USER/ecumene bake worlds/twins/earth_twin.toml --size 512 --no-exr`): within 60 s on a quiet machine (`tools/machine-load`), ledger the time.

- [ ] **Step 5: Commit**: "history: hardness from the rock replaces random erodibility".

---

### Task 4: The state as a map, for review

**Files:**
- Modify: `src/core/bake.hpp` (`BakeOptions::state`, `BakedWorld::state`), `src/rock/rocky.cpp` (pass `ice`; keep `past.state`), `src/core/outputs.cpp` (write `NAME_state` when non-empty), `src/cli/main.cpp` (`--state`), `docs/conventions.md`
- Test: `tests/test_rocky.cpp` (new check in the history block)

**Interfaces:**
- Consumes: `History::state`.
- Produces: `BakedWorld::state`, RGBA float at the bake's size: RGB the kind's colour (Basement 0.55 0.45 0.45, Highland 0.85 0.85 0.8, Basalt 0.2 0.2 0.25, Arc 0.8 0.35 0.15, Metamorphic 0.55 0.3 0.6, Sedimentary 0.85 0.7 0.4, Ice 0.7 0.85 1.0), darkened by `0.6 + 0.4 exp(-age / 1000 Myr)` (younger reads brighter); A the regolith, `s(regolith / 0.002 km)`. Written as `NAME_state` (faces and equirect, PNG only) when `--state` is given; empty otherwise, so bakes without it are unchanged.

- [ ] **Step 1: Write the failing test.** In `test_rocky.cpp`, bake an Earth-like world at 64 with `BakeOptions o; o.state = true;`: `CHECK(w.state.size() == w.albedo.size())`, and at least three distinct kind colours among its texels; without `o.state`, `CHECK(w.state.empty())`.

- [ ] **Step 2: Run, expect FAIL.**

- [ ] **Step 3: Implement.** `HistoryInput::ice = d("ice")`. A world whose history doesn't run gets no state map (stays empty).

- [ ] **Step 4: Run, expect PASS**; the whole suite.

- [ ] **Step 5: Commit**: "bake: --state writes the rock state as a map".

---

### Task 5: Look, measure, round, documents

**Files:**
- Modify: `DESIGN.md` §6.1, `ROADMAP.md` (stage 2), `JOURNAL.md` if present

- [ ] **Step 1:** Bake before (the commit before Task 1) and after (HEAD) at 512: `earth_twin`, `catalogue/jungle`, `catalogue/ocean`, `rocky/earth`, and the drawn sheet's wet and plate worlds; render with `tools/globe.py`; `--state` maps for the after set. Look at them beside each other.
- [ ] **Step 2:** The measure: `tools/terrain.py` on the Earth twin, before and after; Earth's range holds. The sheet: `tools/sheet.py --draw` spread must not fall below 2.396.
- [ ] **Step 3:** A blind round with `make_round.py` (blindweb), named `2026-11-2x-stage2`: before against after, lit globes and crops of the same worlds.
- [ ] **Step 4:** DESIGN §6.1: the rock column, the transitions, hardness. ROADMAP: stage 2 "built; the round decides".
- [ ] **Step 5: Commit**: "Docs: stage 2, the rock state".
