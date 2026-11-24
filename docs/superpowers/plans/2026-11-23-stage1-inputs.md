# Stage 1, inputs: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every world carries a complete spin and orbit (day, tilt, year, tidal lock), its crust's iron, what water and air it has lost, and the shared surface conditions the three passes will read, set in the file or derived from physics and the seed.

**Architecture:** Two new modules in `src/core/`: `star` (a star's temperature, mass and luminosity from its spectral type, and Kepler's year) and `conditions` (spin and orbit with seed-drawn defaults; surface temperature by latitude, daily and seasonal swing, where water is liquid or frozen, wind). `derive.cpp` gains the crust and loss functions; `bake.cpp`'s descriptions and `derive_report` read the completed spin. World files get today's effective values pinned first, so nothing changes look unasked; real bodies then get their real spin in a separate task.

**Tech Stack:** C++17, CMake/Ninja, the project's `CHECK` tests (`tests/check.hpp`).

**Spec:** `docs/superpowers/specs/2026-11-23-three-passes-design.md` (stage 1: "Inputs").

## Global Constraints

- Deterministic: the same world file gives the same values (`PRINCIPLES §9`); seed-drawn values come from the world's `seed` through their own stream.
- Every new world-file key in `src/core/params.cpp` with unit, range and effect (`PRINCIPLES §4`); regenerate `docs/parameters.md` with `ecumene params --markdown > docs/parameters.md`.
- Catalogue and twin files get today's values pinned for any key whose default changes, so nothing moves unchosen.
- Builds `cmake --build build-$USER -j4`; tests `ctest --test-dir build-$USER -j4`.
- New keys no layer reads yet are marked not yet used (`Param`'s last field `false`) until a stage reads them.

## Review Focus

1. `ecumene draw N` worlds must not change: draw writes `tidally_locked = true` only when locked, so an unlocked drawn world would now get a seed-drawn lock. Draw must write the key either way (Task 1's test).
2. Retrograde spin (tilt past 90°, Venus): the solar day is `1 / (1/rot + 1/year)`, not the prograde formula (Task 4's test).
3. A locked world with no `rotation_hours`: its day is its year, and its tilt 0 (Task 3's test).
4. Stars at the edges: no `spectral_type` (the Sun), white dwarfs, brown dwarfs, insolation 1e-4 and 5000: year, mass and luminosity stay finite and positive (Task 2's test).
5. Airless worlds and air below water's triple point (611 Pa): no wind, no liquid water anywhere (Task 4's test).

## Rulings made while planning

- The spec lists the year among seed-drawn values and also derives it by Kepler; the year is set by the star and the insolation, so it is **derived, not drawn**.
- `composition.crust_iron`'s default follows insolation (how oxidised the building blocks were where the world formed): Mercury ~2, Venus and Earth ~8, Mars ~18. The Moon (a giant-impact body) comes out ~8, not its highlands' ~4; a twin may set the key.
- Moons locked to their planet are **not** `tidally_locked` (that key means locked to the star); their `rotation_hours` is their day under the star.

---

### Task 1: Pin today's spin into every world file; draw writes the lock either way

**Files:**
- Modify: every `worlds/**/*.toml` lacking `body.rotation_hours`, `body.obliquity_deg` or `body.tidally_locked`
- Modify: `src/core/draw.cpp:203-204` (the lock line)
- Test: `tests/test_world.cpp` (`shipped_worlds`, `draws`)

**Interfaces:**
- Produces: every shipped world file sets all three spin keys; every drawn world's text has a `tidally_locked =` line.

- [ ] **Step 1: Write the failing tests.** In `shipped_worlds(dir)`, iterate recursively (`std::filesystem::recursive_directory_iterator`) and, besides the warnings check:

```cpp
// spin_pinned: no shipped world leaves its spin to the seed (stage 1 pinned
// today's values, so no world changed look when the seed began to draw them).
CHECK(w.numbers.count("body.rotation_hours") && w.numbers.count("body.obliquity_deg") &&
      w.flags.count("body.tidally_locked"));
```

In `draws()`, inside the seed loop: `CHECK(d.text.find("tidally_locked = ") != std::string::npos);   // draw_sets_lock`

- [ ] **Step 2: Run, expect FAIL.** `cmake --build build-$USER -j4 --target test_world && build-$USER/test_world worlds` — FAIL at both new checks.

- [ ] **Step 3: Pin the files.** For each file lacking a key, add it under `[body]` (creating the table if absent) with today's effective value: `rotation_hours = 24.0` (giants' files: `10.0`, the giant default, `src/flow/giant.cpp:28`), `obliquity_deg = 23.44`, `tidally_locked = false`. A short Python script, run once, not committed; check `git diff --stat` touches only `worlds/`. Do not change any value a file already sets.

- [ ] **Step 4: Draw writes the lock.** In `draw.cpp`, write `tidally_locked = true` or `= false` always.

- [ ] **Step 5: Run, expect PASS**, then the whole suite: `ctest --test-dir build-$USER -j4` — 17/17.

- [ ] **Step 6: Commit** `worlds/ src/core/draw.cpp tests/test_world.cpp`: "worlds: pin today's spin, so the seed can draw what files leave out".

### Task 2: The star, and Kepler's year

**Files:**
- Create: `src/core/star.hpp`, `src/core/star.cpp` (add to `ecumene_core` in `CMakeLists.txt`)
- Modify: `src/core/bake.cpp:286-318` (move `star_temperature_k` out; call the new one)
- Test: `tests/test_world.cpp` (new `stars()`)

**Interfaces:**
- Produces, in `namespace ecumene`:
  - `double star_temperature_k(const std::string &type, const std::string &world_name);` (moved unchanged; empty type: 5778)
  - `double star_mass_suns(const std::string &type);`
  - `double star_luminosity_suns(const std::string &type);`
  - `double year_days(const World &world);` — `body.year_days` if set, else Kepler.

- [ ] **Step 1: Write the failing test** `stars()`:

```cpp
// kepler_year: a year from the star and the light received.
auto year = [](const char *body) { return year_days(parse_world(body, "y")); };
CHECK(std::abs(year("[star]\nspectral_type = \"G2\"\ninsolation = 1\n") - 365.25) < 15);
CHECK(std::abs(year("[star]\nspectral_type = \"G2\"\ninsolation = 0.431\n") - 687) < 40);   // Mars
CHECK(std::abs(year("[star]\nspectral_type = \"G2\"\ninsolation = 6.67\n") - 88) < 6);      // Mercury
CHECK(std::abs(year("[star]\ninsolation = 1\n") - 365.25) < 15);                           // no type: the Sun
CHECK(year("[star]\nspectral_type = \"M5\"\ninsolation = 1\n") < 30);                        // close in, dim star
CHECK(year("[body]\nyear_days = 1000\n") == 1000);                                         // set wins
for (const char *t : {"O5", "A0", "F5", "K5", "M9", "L5", "T5", "DA2"})                    // star_edges
    for (double s : {1e-4, 1.0, 5000.0}) {
        char b[96];
        std::snprintf(b, sizeof b, "[star]\nspectral_type = \"%s\"\ninsolation = %g\n", t, s);
        const double y = year(b);
        CHECK(std::isfinite(y) && y > 0);
    }
```

Add `stars();` to `main`.

- [ ] **Step 2: Run, expect FAIL** (does not compile: `year_days` undeclared).

- [ ] **Step 3: Implement.** Mass from temperature on the main sequence, `M = (T/5778)^2` suns; brown dwarfs (L, T, Y) 0.05; white dwarfs (D) 0.6. Luminosity `M^4` for `M >= 0.43`, `0.23 M^2.3` below; white dwarfs `(0.012)^2 (T/5778)^4`; brown dwarfs `1e-4`. Distance `a = sqrt(L / S)` AU; period `sqrt(a^3 / M)` years, times 365.25. Add `body.year_days` to `world_params()`: Number, "d" (Earth days), 0.1 to 1e6, "The year. Unset: from the star (its spectral type) and the light received, by Kepler's law. Sets how deep the seasons go and, with the day, the solar day.", not yet used.

- [ ] **Step 4: Run, expect PASS**; whole suite 17/17.

- [ ] **Step 5: Commit**: "star: mass, luminosity and Kepler's year from the spectral type".

### Task 3: Spin and orbit, with the seed drawing what files leave out

**Files:**
- Create: `src/core/conditions.hpp`, `src/core/conditions.cpp`
- Modify: `src/core/draw.cpp` (lock chance from the shared function), `src/core/bake.cpp:322-352` and the giant description (`:385-400`), `src/core/derive.cpp` (`derive_report`, and `hadley_edge_deg`'s callers' rotation)
- Test: `tests/test_world.cpp` (new `spin()`)

**Interfaces:**
- Produces:

```cpp
struct Spin {
    double rotation_h, obliquity_deg, year_days;
    bool locked;
    bool rotation_set, obliquity_set, locked_set;   // from the file, else drawn
};
Spin spin(const World &world);
double lock_chance(char star_class, double insolation, bool giant);   // draw.cpp's rule, shared
```

- [ ] **Step 1: Write the failing test** `spin()`:

```cpp
const std::string BARE = "seed = %u\n[body]\nradius_km = 6000\ngravity = 9\n[star]\nspectral_type = \"G2\"\ninsolation = 1\n";
auto at = [&](uint32_t seed) { char b[256]; std::snprintf(b, sizeof b, BARE.c_str(), seed); return spin(parse_world(b, "s")); };
CHECK(at(5).rotation_h == at(5).rotation_h && at(5).obliquity_deg == at(5).obliquity_deg);   // seeded
int differ = 0, steep = 0, small = 0;
for (uint32_t s = 1; s <= 200; s++) {
    Spin p = at(s);
    differ += p.rotation_h != at(s + 1000).rotation_h;
    steep += p.obliquity_deg > 90;
    small += p.obliquity_deg < 20;
    CHECK(!p.rotation_set && !p.obliquity_set && !p.locked_set);
    CHECK(p.rotation_h >= 8 && (p.locked || p.rotation_h <= 200));
}
CHECK(differ > 190 && steep > 0 && small > 120);   // mostly small tilts, some on their side
Spin set = spin(parse_world("[body]\nrotation_hours = 30\nobliquity_deg = 10\ntidally_locked = false\n", "s"));
CHECK(set.rotation_h == 30 && set.obliquity_deg == 10 && !set.locked && set.rotation_set);   // file wins
Spin lk = spin(parse_world("[body]\ntidally_locked = true\n[star]\nspectral_type = \"M5\"\ninsolation = 1\n", "s"));
CHECK(lk.locked && std::abs(lk.rotation_h - lk.year_days * 24) < 1e-6 && lk.obliquity_deg == 0);   // locked: day is year
```

- [ ] **Step 2: Run, expect FAIL** (no `spin`).

- [ ] **Step 3: Implement `spin`.** A SplitMix64 stream from `mix(seed ^ 0x7370696Eu)` ("spin"), drawn in a fixed order (lock, rotation, tilt) whether or not each is set, so setting one key never changes another's draw. Lock: `lock_chance` (M with S > 0.2: 0.8; K with S > 0.5: 0.3; else 0.03; a giant with S > 100: 1). Rotation: locked, `year_days * 24`; a giant, uniform 8 to 20 h; else log-uniform 8 to 200 h. Tilt: locked, 0; else with chance 0.9 `min(180, |N(0, 12)|)`, otherwise uniform 0 to 180. `year_days` from Task 2. `draw.cpp` calls `lock_chance` for its own rule (same numbers, no output change). `rocky_description` and the giant description set `rotation_h`, `obliquity_deg`, `tidally_locked` from `spin()`; `derive_report` prints the four, "(set)" or "(derived)", in its existing style.

- [ ] **Step 4: Run, expect PASS**; whole suite 17/17 (Task 1's pins keep every shipped world's spin).

- [ ] **Step 5: Commit**: "spin: day, tilt and lock drawn from the seed when a file leaves them out".

### Task 4: Real bodies get their real spin

**Files:**
- Modify: `worlds/twins/*.toml`, `worlds/rocky/*.toml`, `worlds/veiled/titan.toml`
- Test: `tests/test_world.cpp` (`shipped_worlds`)

**Interfaces:**
- Consumes: Task 3's `spin()`.

- [ ] **Step 1: Write the failing test.** In `shipped_worlds`, for files whose name begins `mercury`: `CHECK(spin(w).rotation_h > 1000);` (Mercury turns once in 58.6 days); for `moon`: `CHECK(spin(w).rotation_h > 600 && !spin(w).locked);` (locked to Earth, not to the Sun).

- [ ] **Step 2: Run, expect FAIL** (both pinned at 24).

- [ ] **Step 3: Set real values**, replacing Task 1's pins (`rotation_hours`, `obliquity_deg`, and `tidally_locked = false` for all; moons' day under the Sun is their orbital period about the planet):

| Body | rotation_hours | obliquity_deg |
|---|---|---|
| Mercury | 1407.6 | 0.03 |
| Earth | 23.93 | 23.44 |
| Mars | 24.62 | 25.19 |
| Moon | 708.7 | 1.54 |
| Io | 42.46 | 3.1 |
| Europa | 85.23 | 3.1 |
| Callisto | 400.5 | 3.1 |
| Enceladus | 32.89 | 26.7 |
| Titan | 382.7 | 26.7 |
| Ceres | 9.07 | 4.0 |
| Pluto | 153.3 | 122.5 |

Venus's twin keeps its 96 h (the deck's super-rotation, which its flow uses) and its 177.36°.

- [ ] **Step 4: Run, expect PASS**; whole suite. Rebake the twins whose climate reads spin (`earth_twin`, `mars_twin`, `pluto_twin`) at 256 and look at the globes beside their previous bakes; ledger what changed.

- [ ] **Step 5: Commit**: "worlds: real bodies' real day and tilt".

### Task 5: The crust's iron, and what water and air were lost

**Files:**
- Modify: `src/core/derive.hpp`, `src/core/derive.cpp`, `src/core/params.cpp`
- Test: `tests/test_world.cpp` (new `losses()`, reading twins from the worlds dir)

**Interfaces:**
- Produces: `double crust_iron(const World &w);` (FeO wt %), `double water_lost_km(const World &w);`, `double air_lost_bar(const World &w);` — each the key if set, else derived.

- [ ] **Step 1: Write the failing test** `losses(dir)` (called from `main` with `argv[1]`), loading `twins/{mercury,venus,earth,mars,moon}_twin.toml`:

```cpp
CHECK(crust_iron(mercury) < 4 && crust_iron(mars) > 15);
CHECK(crust_iron(earth) > 6 && crust_iron(earth) < 10 && crust_iron(venus) > 6 && crust_iron(venus) < 10);
CHECK(water_lost_km(mars) >= 0.1 && air_lost_bar(mars) >= 0.3);    // an early wet Mars
CHECK(water_lost_km(earth) < 0.02 && air_lost_bar(earth) < 0.02);
CHECK(water_lost_km(venus) >= 0.05 && air_lost_bar(venus) < 0.1);   // its water boiled off; it kept its air
CHECK(water_lost_km(mercury) < 0.02 && water_lost_km(moon) < 0.05);   // never wet
CHECK(water_lost_km(parse_world("[history]\nwater_lost = 0.7\n", "w")) == 0.7);   // set wins
```

- [ ] **Step 2: Run, expect FAIL** (undeclared).

- [ ] **Step 3: Implement**, with `L = log10(insolation)`, `q = escape_q`-style `2 g R/1000 / mean_surface_k(S, 0)` (move `draw.cpp`'s `escape_q` into `derive.cpp` and share it):

```
crust_iron   = clamp(8 - 6 s((L - 0.3)/0.5) + 10 s((-L - 0.1)/0.3), 0, 25)      s = smooth01
early_water  = 0.5 km x s((2.5 - S)/1.5) x s((R - 1500)/1500)                     what it could have had
early_air    = 1 bar  x s((R - 1500)/1500)
lost_by_escape = 1 - s((q - 0.15)/0.2)                                           q: Moon 0.02, Mercury 0.04, Mars 0.12, Venus 0.36, Earth 0.49
boiled       = s((mean_surface_k(S, bar) - 340)/40)                               a runaway greenhouse loses its water, not its air
water_lost   = max(0, early_water x max(lost_by_escape, boiled) x s(age/1) - water)
air_lost     = max(0, early_air x lost_by_escape x s(age/1) - bar)
```

Keys in `world_params()`, not yet used: `composition.crust_iron` (FeO, weight %, 0 to 25: "The crust's iron: Mercury ~2, Earth ~8, Mars ~18. Unset: from where the world formed (the light it gets). Sets basalt against pale highland rock, and with oxidising air, rust."); `history.water_lost` (km, 0 to 500: "Water lost since the world's early epochs, as a global layer. Unset: from size, gravity, light and age. The early passes run with it: an early wet Mars."); `history.air_lost` (bar, 0 to 100, likewise). `derive_report` prints the three.

- [ ] **Step 4: Run, expect PASS**; whole suite. (Worked by hand: Mars water 0.5, air 0.99; Venus water 0.18, air 0; Moon water 0.034.)

- [ ] **Step 5: Commit**: "derive: the crust's iron, and the water and air a world has lost".

### Task 6: The shared surface conditions

**Files:**
- Modify: `src/core/conditions.hpp`, `src/core/conditions.cpp`, `src/core/derive.cpp` (report)
- Test: `tests/test_world.cpp` (new `conditions_test(dir)`, twins as in Task 5)

**Interfaces:**
- Consumes: `spin()`, `year_days()`, `mean_surface_k`, `surface_k_at`, `hadley_edge_deg`.
- Produces:

```cpp
struct Conditions {
    double mean_k;          // the world's mean surface temperature
    double solar_day_h;     // infinity when locked
    double daily_swing_k;   // day to night, at the equator
    double wind_ms;         // a typical surface wind; 0 airless
    double boiling_k;       // water's boiling point at the surface pressure; 0 below its triple point
};
Conditions conditions(const World &world);
double surface_k(const World &w, const Conditions &c, double lat_deg);        // the year's mean
double seasonal_swing_k(const World &w, const Conditions &c, double lat_deg); // summer to winter
bool liquid_water(const Conditions &c, double t_k);                           // 273.15 <= t < boiling
bool water_ice(double t_k);                                                   // t < 273.15
```

- [ ] **Step 1: Write the failing test** `conditions_test(dir)`:

```cpp
CHECK(conditions(mercury).daily_swing_k > 300 && conditions(moon).daily_swing_k > 200);
CHECK(conditions(mars).daily_swing_k > 40 && conditions(mars).daily_swing_k < 150);
CHECK(conditions(earth).daily_swing_k < 25 && conditions(venus).daily_swing_k < 5);
CHECK(conditions(mars).wind_ms >= conditions(earth).wind_ms && conditions(earth).wind_ms > conditions(venus).wind_ms);
CHECK(conditions(mercury).wind_ms == 0 && conditions(moon).wind_ms == 0);   // airless
const Conditions ce = conditions(earth), cm = conditions(mars), cv = conditions(venus);
CHECK(liquid_water(ce, surface_k(earth, ce, 0)));                     // Earth's equator
CHECK(!liquid_water(cm, surface_k(mars, cm, 0)) && cm.boiling_k == 0); // below the triple point
CHECK(!liquid_water(cv, surface_k(venus, cv, 0)));                    // past boiling
CHECK(water_ice(surface_k(mars, cm, 80)) && !water_ice(surface_k(earth, ce, 0)));
CHECK(seasonal_swing_k(earth, ce, 60) > 10 && seasonal_swing_k(earth, ce, 60) < 50);
CHECK(seasonal_swing_k(earth, ce, 60) > seasonal_swing_k(earth, ce, 5));
CHECK(std::isinf(conditions(parse_world("[body]\ntidally_locked = true\n", "l")).solar_day_h));
CHECK(std::abs(cv.solar_day_h) > 0);   // retrograde: 1/(1/rot + 1/year)
```

- [ ] **Step 2: Run, expect FAIL.**

- [ ] **Step 3: Implement**, with `T_sub = 394 K x S^(1/4)` (the airless subsolar point), `damp(bar) = 1 / (1 + bar / 0.15)`:

```
solar_day_h  = locked ? inf : 1 / |1/rot ± 1/(24 year)|     (+ when tilt > 90: retrograde)
daily_swing  = 0.75 T_sub x (1 - exp(-solar_day_h / 100)) x damp(bar)      locked: 0.75 T_sub x damp(bar)
surface_k    = surface_k_at(mean_k, hadley_edge_deg(rot, S), sin(lat))     (as the climate does)
dT           = (surface_k(0) - surface_k(90)) x (1 + damp(bar))           thin air carries less heat poleward
seasonal     = 2 dT x sin(tilt) x |sin lat| x (1 - exp(-year / 60 d)) / (1 + water_km / 5)
               (Earth: ~18 K at 60 deg, ~2 K at 5 deg)
boiling_k    = bar x 1e5 Pa < 611 ? 0 : 1 / (1/373.15 - 8.314 ln(bar/1.01325) / 40700)
wind_ms      = bar > 0 ? 12 sqrt(dT / 50) / sqrt(1 + bar / 3) : 0           locked: dT is the daily swing
               (Mars ~13, Earth ~10, Venus ~2.7 m/s)
```

`derive_report` prints mean, solar day, daily swing, wind, boiling point, and seasonal swing at 45°.

- [ ] **Step 4: Run, expect PASS**; whole suite 17/17.

- [ ] **Step 5: Commit**: "conditions: the surface's temperatures, swings, water and wind, for the passes".

### Task 7: Documents

**Files:**
- Modify: `docs/parameters.md` (regenerated), `DESIGN.md` §5 (the inputs the passes read), `ROADMAP.md` (a stage 1 item, checked; stages 2 to 8 as open items)

- [ ] **Step 1:** `build-$USER/ecumene params --markdown > docs/parameters.md`; check `git diff` shows the four new keys and nothing else changed.
- [ ] **Step 2:** DESIGN §5: a short paragraph on spin and orbit (set or seed-drawn), the crust's iron, losses and the conditions, citing the spec.
- [ ] **Step 3:** ROADMAP: an area "Worlds made in three passes" with stages 1 to 8 from the spec, stage 1 checked.
- [ ] **Step 4:** Commit: "Docs: stage 1's inputs".
