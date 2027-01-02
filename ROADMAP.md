# Ecumene -- Roadmap

> **Draft, 2026-11-02.** Named work areas, not numbered ones. For architecture see
> `DESIGN.md`; for the principles every piece of work must satisfy, `PRINCIPLES.md`,
> and for the standing refusals, `NON-GOALS.md`. Ordering for any new work:
> **PRINCIPLES -> DESIGN -> ROADMAP**.

## Active focus

*(2026-12-25)*

The breadth work below, on branch `breadth`: different descriptions should give
different-looking worlds. Its planned items are done; what is open is marked there.
Rounds of 2026-12-25, scored the same day: `giants-weather` 5 new, 2 old, 1 tie;
`ground-and-skies` 5 new, 1 old, 1 tie. The old was preferred for a dry deep nitrogen
sky (banded cream over plain blue: kept blue, since nothing there can make cloud), a
white water-cloud giant, and a Saturn-like one for the fault below.
The glow map's PNG is 16-bit now.
Next:
- [x] Storms no longer show neat rings ("the concentric circles are what make me question
      R's reality"). The wind was not to blame: a two-armed spiral was painted into every
      great storm, from `fluid_advect`. Now eddies rise inside, ride the storm's own turning
      and are torn apart within about one turn (`stormEddies`, `shaders/advect.comp`).
      Round `2026-12-25-storm-insides`: new 7 of 7 (its questions did say to expect streaks).
- [x] Ammonia-water worlds.
- [x] Detail tiles by rock kind: a `strata` tile for bedded rock beside `rock`, mixed by
      `detail_mask2`'s alpha.
- [ ] SNIS's lab reads no strata: its export and shader want it (another session works there).

---

## The line-up against photographs (2026-12-28)

The user's question: how do we know it is done? Twenty worlds (`out/lineup-2026-12-28/`), judged by eye and against
photographs: real ones for real bodies, Nano Banana's for invented ones. Research that shows in no picture waits.

- [x] Io, by Galileo's mosaic and the published counts: 425 paterae of three kinds, flows, ash, red and white fallout
      (`out/lineup-2026-12-28/io_match.py` measures tones and contrast against the photograph)
- [x] Lava margins from crisp to broken; ground between flows of every age; only the youngest fifth of craters bright
- [x] A giant's stripes keep one hue; Neptune's bands fainter
- [x] Game-ready maps: clear coat, its roughness and film (`coat`), bare metal, the sea as rough as its waves; the planet
      as one `.glb` file, and `tools/glb_preview.py` to see it as a game would
- [x] Neptune's white methane clouds: threads along its latitudes, in a few belts; hardly any on Uranus
- [x] Craters on airless worlds: lava keeps to the great basins (a lone deep crater stays dry); scalloped rims,
      terraces, peak rings, streaked blankets; a floor of worn-out craters under the counted ones (`rock_worn.comp`),
      its slopes set by LOLA's map of the Moon's (4.5 degrees in the far side's highlands; ours were nine times too smooth)
- [x] The maria were too flat (0.02 degrees; LOLA 0.3 to 0.6): swells and wrinkle ridges, 0.32 now
- [x] Mercury's lava plains ended on round shores: lava rises until it covers the share its world asks for, drowning
      rims into broad plains (it stopped in the craters' bowls, over 0.6 of it), and runs out over the lowest passes
- [x] A locked airless world's night frost ran 30 degrees into the day and was cut off in straight lines: it stops
      about the line, but for deep craters' floors (drawn world 532; test look night_frost)
- [x] Giants' bands outlast their eddies: stirred cloud is its band's again in 1.5 time units, set by Jupiter's
  maps (0.77 of its variation goes by latitude; we had 0.65), and a water giant's belts carry a stain (Gemini 20)
- [x] A hot giant's night side is dark rock cloud, glowing where it parts (Gemini 16)
- [ ] `tools/globe.py` shows a hot world's glow by day as if it had Earth's sunlight: far too bright
- [x] A dry cold world's snow and bare ice lay in patches everywhere: one ragged cap where it is coldest (Gemini 18)
- [x] That world kept specks of open water at 190 K, and the snowball sooty pools: the noise that frays a sea ice edge
  opened them in seas frozen all year
- [x] The snowball was a blank ball: wind-swept blue ice, long cracks, ridges and hummocks (Gemini 11; `ice_cracks`)
- [x] Dust lies in tails behind craters' rims: the look upwind stepped over the rims (Gemini 18; test look streaks)
- [x] A wet world's coasts were spidery (2.6 times Earth's share of sea in arms under 100 km): old lava laid on the sea
  floor after the rivers had run lifted the sea 0.5 km into their valleys (Gemini 17; test look mare)
- [x] Clouds were crumbs: the simulated storms' arms were drawn flat grey against one spread for the whole world. Now
  each belt and storm by its own; sizes in the storm belts match NASA's cloud map to 0.03 (test look weather)
- [x] The tropics' clouds were one broad sheet: drawn by how damp the air was, they covered 0.38 of the warm sea and
  0.37 of its middling place, where Earth turns back 0.18 of the light, 0.06 in the middling place (VIIRS, three days).
  Now by the showers' own cloud water, with fields of small cumulus between: 0.15 and 0.05 (test look clouds). Of their
  variation 0.34 is over 1500 km across (0.41 before, by the same measure, four seeds); VIIRS's days have 0.2 to 0.4.
  The old target, 0.27, came from a map with its thin cloud cut away
- [x] High ice cloud was noise stretched east to west wherever the air was damp, which read as a stretched picture: now the
  weather carries it off deep cloud's tops, its fibres along the wind (test look weather)
- [x] Rain forests were no cloudier than the sea beside them, a typical place clear: wet, sunlit tropical ground now
  raises cumulus over nearly all of it (about 0.3 covered, 0.14 before; VIIRS 0.37 over four forests; test look clouds)
- [x] Tropical cyclones were neat discs with a pinhole eye, too small for the weather's cells: their own wind now winds
  their showers into bands, clear air wound in between (test rocky_cyclones)
- [x] A world's tropical cyclones lay elsewhere at another bake size, drawn from a list of its warm sea texels: they are
  drawn on the globe now, over open sea. Most of the sea had been taken for land, by the rounding of its level; now that
  it counts, one storm to 5e7 km2 of it, as Earth has (test rocky_cyclones)
- [x] Low cloud over the highs lay in the same places whatever the weather's seed, its noise the ground's: the clouds'
  noise is drawn from the weather's seed now (places there alike by 0.05 from seed to seed, 0.57 before; test look weather_seed)
- [x] Cumulus over land was cut off dead straight at the rain belt's edge where the noise ran high: it thins out before
  it (test look cloud_edges)
- [x] Chequered false islands in shallow seas on maps finer than 256: land and deep floor were put back by one mean
  (test landscape coasts_hold)
- [x] Sea ice breaks into floes along its edge (Gemini 21; test look floes)
- [ ] The snowball's climate takes over 80 s of CPU even at size 128
- [x] Io's vents lie in what their plumes threw: dark ash close in, a ring of pale frost 100 to 300 km out (test look plumes)
- [x] Lava flows were round puddles: now fingers running downhill from their vents, busy vents building fields
- [x] Clear air was 1.6 times too bright (it now sends back what Rayleigh scattering does: Earth's 7%), and a dry
      world's sea half transparent
- [x] The lava world's cracks: rafts of crust, great and small, some gaps skinned over and dark
- [x] Low light picks out hills at the terminator: `tools/globe.py` shades the ground behind them by the height map
- [x] Dry worlds' land the colour of soil: it was laid on by the world's water, over an airless world's grey rock
- [x] From Gemini's second pictures: relief, volcanoes, ash and old pale ground on the lava world's crust;
      crisper clouds (detail falling as k^-5/3, drawn out along the weather); the dusty world's greys (an
      even film of snow: scarce ice now gathers where it is coldest)
- [x] Land too smooth under 80 km (all of it, the desert's too; `tests/test_landscape.cpp` fine_relief): the finer levels keep
      their valleys, and belts rise in ranges. Steepest tenth of an Earth's 20 km slopes 0.46 to 0.68 degrees; ETOPO has 1.62
- [x] Straight coasts: continents cut off along plate edges looked like rectangles. Coasts baked 1.08 to 1.18 in fractal
      dimension, Earth's 1.22 to 1.28 (tests coasts_rough, edges_wander)
- [x] 8-bit normals step by 0.45 degrees, more than half the slopes of a gentle world: dithered
- [x] A straight-edged corner in Mars's dark ground: its canyon, which now tapers, its walls bitten by landslides
- [x] Lava world: lines of even width, blank crust between
- [ ] The rest of the real bodies measured against photographs

## Breadth (the review of 2026-12-24)

An outside review baked 113 worlds and asked what keeps different descriptions from
looking different (`out/review-2026-12-24/REVIEW.md`). In its order, on branch `breadth`:

- [x] Quick fixes: no switch at 9500 km (kind follows from the envelope, and that from mass
      and size); giants heated from inside; `history.life`; evaporation's demand and the
      world's rain both level off with heat; `jungle` at 299 K; gravity from size or
      `body.density`; the world's description in `_world.json`; SNIS exports derived dust;
      a key nothing reads warns
- [x] Each material at its own brightness: `rock.albedo` scales the dry ground only
- [x] A table of gases: greenhouse, veil, lapse rate and export read the gas; air that
      would freeze out or escape warns
- [x] One temperature field for every layer, locked or not
      Round `2026-12-24-foundations` scored 2026-12-24: the new preferred in 5 of 8 (steam,
      hydrogen and CO2 airs, the ocean world, the Earth-like one; the scorer was unsure of
      the physics in several). The old in two: a half-sea world, kept all the same (20 K
      warmer only because nitrogen was counted a strong greenhouse gas), and a hot airless
      locked world, for a ruler-straight band at its terminator, since broken up. A locked
      Mars: "R seems too frosty, and L not enough"; its night frost now thins and patches.
- [x] Draws between 9000 and 25000 km; rings on drawn giants; locking by the year
- [ ] Giants' weather from heat, spin and depth. Done: mass, heat and haze lean it, the seed
      draws the rest (`giant_weather`, derive.cpp); the real planets' files pin their earlier
      values; haze hides the plumes under it. White water-cloud giants and ~700 K clear ones
      stay quiet worlds, with gaps in their belts and thin salt cloud. Judge giants at --size 256
      or more: small bakes are grainy.
- [x] Surface colour from the rock state: crust iron, rust, space weathering on airless ground; limestone and
      dark rock under air where the history laid them, and in the detail tiles.
- [x] Methane seas, rain, rivers, frost and brown fallout (`composition.methane`)
- [x] Nearly dry worlds no longer freeze over: snow and cloud need a sea to come from
- [x] Caps of the air's own frost (N2, CO2, SO2); drawn airs settle to what can stay up
- [x] No seas without air: a hot airless world's water lies on a locked world's night, or is gone
- [x] Ice only where a world's weight leaves room for it; sulfur moons as pale as Io
- [x] No cloud deck where the upper air is too hot for one
- [x] Ammonia-water seas (`composition.ammonia`): liquid down to 176 K, on grey or icy ground with no life; one drawn
      wet world in six
- [x] Steam worlds (round `2026-12-25-steam-worlds`: the new preferred in 6 of 6): seas run away past ~1.3 Suns (more for dry or slow worlds), all of them; clear steam
      is blue, so belts open onto blue and a locked world has a clear day side and a cloudy night
- [x] Night of 2026-12-26, from 68 drawn worlds looked over (round `2026-12-26-ground-ice-haze`: new 5 of 7; blue preferred for deep clear air, kept white by the physics; a lime warm giant preferred to a pale blue one, the seed draws either): recent
      lava gathers in provinces; old salt and old flows fade; icy cracks taper; tide-repaved moons
      keep no craters; warm hydrogen worlds' haze colour by the seed; plain haze has Titan's seasons;
      deep clear air is nearly white
- [x] Dusty worlds with a young lid read as a patchwork of flows (draw 900024): dust now hides a flow in
      some tens of Myr, not a hundred
- [ ] Day-to-night flow on hot locked giants. Done: `giant.day_night` heats the flow, clears
      clouds by day and gathers them by night, and swings the glow, hottest east of noon.
      The cooler ones (~700 K) barely show it, as expected.
- [x] Separate seeds for terrain, craters and weather (`seeds.*`); 24 presets (`ecumene presets`); export
      profiles (`--profile`, `profiles/`)

## Foundations

### Kick-start

- [x] Decide the GPU API (SDL3 GPU), the licence (GPLv3), erosion (real, its own
      step) and the viewer (written fresh) -- 2026-11-02
- [ ] `PRINCIPLES.md`, `NON-GOALS.md`, `DESIGN.md`, `ROADMAP.md` reviewed and
      accepted
- [x] `README.md`, `AGENTS.md` (with `CLAUDE.md` and `GEMINI.md` symlinks),
      `THIRDPARTY.md`, GPLv3 `LICENSE`
- [x] CMake build for Linux: SDL3 submodule, toml++ and tinyexr vendored, GLSL
      compiled by `glslc` and embedded. Dear ImGui joins with the interface;
      SDL_shadercross with macOS and Windows
- [x] The GPU layer over SDL3 GPU: cube-face images, per-face compute kernels,
      readback; headless through SDL's offscreen driver (RADV and llvmpipe)
- [ ] The GPU layer's next pieces as layers need them: storage buffers, sampled
      reads across faces, a choice of GPU (`--driver` today picks a backend only)
- [x] The cube sphere: equi-angular faces (texel areas within 1.42), the same
      code on CPU and GPU, checked against each other; resampling to plain cube
      map faces and equirectangular (`DESIGN.md §3`)
- [ ] Cross-face neighbours for kernels (today only the CPU sampler crosses
      faces, by clamping at the edge)
- [x] An empty bake that writes a grey world: four maps, cube faces and
      equirectangular, PNG and EXR, and `_world.json` (`ecumene bake`)
- [ ] KTX2 and cross layouts
- [x] `docs/conventions.md`, version 1 draft (`DESIGN.md §13`)
- [x] Conventions accepted by the user, 2026-11-02; tangent-space normals as
      written, object-space normals left for when an engine asks
- [ ] `docs/references/SOURCES.md`: every published method and measured value
      used, with its citation
- [x] `docs/parameters.md`, generated from `src/core/params.cpp` by `ecumene params
      --markdown`; world files checked against it (`ecumene check`)

### The lift

- [x] GPU layer for the flow: cube textures written per face and sampled as
      `samplerCube` through the warp (`cube_sampler_dir`), mip levels, storage
      buffers, batched submissions; tested on RADV and llvmpipe
- [x] The analytic flow: jets, meanders, vortices, turbulence, belt eddies
      (`flow_model.*`, `flow.glsl`), checked against `fluid_advect` point by point
      (`tests/test_flow.cpp`: tables and parameters bit for bit, velocities bit for
      bit on RADV)
- [x] Particles: RK4 advection with stretched cells, species, anomaly, events
      (`advect.comp`)
      (`src/flow/sim.*`, `tests/test_advect.cpp`: bit for bit on RADV; the paths
      that read the surface back are checked with the Voronoi)
- [x] The Voronoi surface: seed, jump flood (integer grids as buffers), shade
      (`src/flow/surface.*`, `tests/test_surface.cpp`: flood 99.9% exact against
      brute force; region means within 0.4/255 of fluid_advect's)
- [x] The barotropic solver: multigrid on equi-angular faces (the
      Laplace-Beltrami operator re-derived for the warp), checked against
      analytic answers as `--solver-test` does (`tests/test_solver.cpp`: as
      accurate as fluid_advect's or more; a whole run within 1% of the
      solver's effect)
- [x] Relief and normals; veil; blur (`Sim::finish`, `tests/test_finish.cpp`:
      within fluid_advect's own half-texel variation; normals in tangent space,
      the cavity term as occlusion, cast shadows left to the renderer)
- [x] Derivation (`new_planet.py`, `src/flow/giant.*`, a Python-compatible
      Mersenne Twister): all 75 of fluid_advect's descriptions give
      `new_planet.py`'s options character for character (`tests/test_giant.cpp`);
      `ecumene bake` runs the flow for any world with `giant.*` keys
- [x] `ecumene derive`: what a world's keys imply before any layer runs (kind, visibility,
      temperatures, climate, craters, glow, a giant's family, jets and options); the shared
      formulas live in `src/core/derive.cpp`
- [x] The PBR lab's finish (`src/flow/look.*`): Bond albedo, contrast floor,
      Y wave, cirrus as a `clouds` map, normal and occlusion strengths, flat
      veiled worlds; bakes draw from a native generator (Python's kept for the test)
- [ ] Fast previews: a small bake already looks like the big one downscaled
      (Jupiter at 256: 32 s against 82 s at 1024, latitude profiles 1.15/255
      apart), because the flow and solver don't depend on the bake size. The
      floor is the 4000 flow steps: 7.6 ms each, now 4.6 (7ed6d87: all faces
      in one dispatch, the coarse level in one kernel). What is left is the
      solver's own arithmetic and memory traffic (flow sampled at every cell
      1.45 ms, V-cycle 2.4 ms). Precomputed stencil coefficients were tried
      and were slower (5.2 ms): the V-cycle is bound by memory, not trig.
      Next candidate: the solver at 128 cells a face (changes the look)
- [x] Particle density tested (Jupiter at 1024, 250k / 500k / 1M / 2M:
      46 / 66 / 119 / 210 s). The flow is the same at every count, so only
      the capture differs: bands, storms and swirls are the same at all four
      (blurred at 8 px, 1.05/255 from 2M at 500k); fewer particles add a
      little grain (fine-scale energy 1.1x at 500k) and soften the thinnest
      filaments slightly. Auto stays at 500k a 1024 bake, scaled by area
- [x] `fluid_advect`'s world descriptions (`planets/desc/`, and r303) as world
      files (`worlds/giants/`, `tools/planet_to_world.py`); rings and moons not
      lifted yet
- [x] One planet side by side: Jupiter (`docs/images/jupiter_fluid_advect_vs_ecumene.jpg`;
      latitude profile correlation 0.995, 1.3/255 apart, against 3.5/255 for
      fluid_advect's profile shifted two rows)
- [ ] Each of `fluid_advect`'s gallery planets reproduced, side by side
- [ ] The two open gas-giant notes: storms that settle instead of reading as
      paint spills, and soft worlds (r302, w403)

### The viewer

- [ ] Written from published methods, nothing ported: atmosphere
      with multiple scattering, cloud shadows, limb darkening, rings
      (`DESIGN.md §9`)
- [ ] Regolith shading for airless worlds
- [ ] `ecumene sheet` and contact sheets; the greyscale test; metrics
- [ ] Blind rounds in `blindweb`'s format
- [ ] The same world rendered in Ecumene and in another engine through an export
      profile, side by side

## Worlds

### Rocky worlds on the GPU

- [x] `rocky_planet.py`'s airless history on the GPU (`src/rock/`): crust,
      lowlands, craters stamped in levels (each level's craters share no
      texel, so the result is the serial one exactly), the lava flood, bright
      floors and rays, the surface's colours (iron, mare, ice lag, dust, rust,
      sulfur, shell, caps). Craters drawn in size shells, so every bake size
      has the same basins. Moon, Mercury and Callisto world files.
- [x] The rest of its history: shields, rift, valleys, calderas and plume
      fall, lineae (on the CPU, src/rock/stamps.cpp: serial paths), clouds
      and dust storms (GPU). Mars, Io and Europa world files. All six bake
      at 512 in 3 to 7 s.
- [ ] Lineae and valleys on the GPU, if export sizes make them slow
- [ ] Polar caps with feathered, process-made edges (the cut-edged caps of
      `fluid_advect`'s last pass)
- [x] Io's volcanic craters and plume deposits less flat
- [x] Ice shells: cracks and chaos terrain (rocky_planet.py's, lifted)
- [x] Nitrogen ice (Pluto): a convecting sheet of Worley cells, filled into
      one basin by a priority flood; tholins over the low latitudes
      (`rock.nitrogen`, `rock.cell_km`, `rock.tholins`; worlds/rocky/pluto.toml)
- [ ] Moons as worlds (`moons.py`)
- [ ] Materials from the world's story (superseded by phase 2 of
      `docs/superpowers/specs/2026-11-23-worlds-with-history-design.md`; raised 2026-11-23 from the blind rounds
      `2026-11-23-step2` and `2026-11-23-drawn`; waiting for the `step4` and
      `step5` rounds to be scored before any design):
      - Today's surfaces read as disjoint layers painted on: blurred, "scribbly"
        on the desert, smooth between the craters.
      - Wanted: each place mostly one material, transitions as patch density
        (dithering), not blur, and each material reading as itself at every scale.
      - DESIGN §6.1 promises material fractions in formation order for §6.7 to
        colour; `rock_surface.comp`'s `albedo()` paints from settings instead.
      - A throwaway Pluto spike (sharp, bistable tholin edges) is in
        `out/spikes/2026-11-23-pluto-tholin-edges.patch`.

### Detail tiles

- [x] Tiles per material, continuing the surface models below the base texel
- [x] The mask and the blend, documented in `docs/conventions.md`
- [ ] The viewer blends them, and the close-up on review sheets uses them

### Wet worlds

- [x] Sea level from the water budget, drawn down by the water in land ice
- [x] Energy-balance climate: ice, rain, biomes, vegetation colour by star
      (`src/rock/climate.*`, seasonal, by latitude; DESIGN §6.2); the
      `2026-11-25-climate` round judges its look
- [x] Gyres and eddies across longitude: tilted, frayed sea-ice edges
- [x] Life adapted to its world's climate: forms by regime, cover by summer warmth
- [x] Clouds' cover from the model's rain; cyclones on warm seas only; comma storms
- [x] Clouds from the flow, driven by the climate's winds (`src/rock/weather.*`; round
      `2026-12-26-clouds-and-dust`: new 5 of 7, the old for Earth and its 10 h
      day, whose fronts low cloud hid; since sharpened, and the total follows the
      rain again. The judge had no real worlds to go by: weak votes)
- [x] Since the tropics' sheet was broken up, cloud was tufts strewn evenly, with no rain band, and the storm belts
      never had fronts (the user's eye, 2027-01-01; then VIIRS beside it). Long waves, fronts and a narrow meeting of
      the trades: how banded, tropics 0.28 to 0.38 (Earth 0.40), storm belts 0.39 to 0.43 (Earth 0.50)
- [ ] Cloud still varies less than Earth's under 80 km, and the subtropics' low decks are a little few (0.14 to 0.19)
- [x] A locked world's clouds from the flow too: they were one round patch of noise about noon at any spin. Noon's own
      wind (`src/rock/locked_air.*`) and the eddies carry them now: a shield on a slow spinner, storms and cloud blown
      toward evening on a fast one (test look locked_clouds)
- [x] A locked world's rain falls where its own air rises (`LockedAir::rain`), for its rivers, its land and its plants alike;
      the sea's damp comes in on the same wind, and cool land needs less of it
- [ ] A locked world's sand still blows straight toward noon (`src/rock/sand.cpp`), not along that wind
- [ ] Snow on a mountain range at low bake sizes is a ruled zigzag (earth_twin, lon 4.8)
- [ ] A climate on a map, heat and rain (user's choice, 2026-12-26;
      `docs/superpowers/specs/2026-12-26-climate-map-design.md`):
  - [x] heat (`run_climate_map`): worlds read it for temperature, seasons, summer
        warmth and ice sheets. Against measured Earth, every land cell: the year off
        by 3.8 K (8.3 before), January 5.5 (10.5), July 4.1 (7.2), the summer-winter
        swing 6.3 (11.4)
    - [ ] west coasts swing too much: an interior swings 1.7 times as far as they
          do, on Earth about 3
  - [ ] rain (`run_rain_map`), tested on its own; on Earth's real coasts and
        heights it finds the deserts and rain forests (r 0.48 against 44 known
        places), but subtropical west coasts are too wet and east coasts too
        dry: summer brings no moist southerlies to east coasts. Tried and no
        cure: planetary waves in the air (kept), rain's own heat drawing air
        in (0.34, it feeds whichever pattern is there already; dropped). Measured
        2026-12-26 on real Earth, 44 places: today's rules (rock_moisture.comp)
        do better, r 0.65 against 0.48. So by the user's choice worlds keep
        today's rain, and run_rain_map is parked
  - [x] today's rain left no deserts dry enough: against GPCP hardly any land got
        under 250 mm a year (Earth 18 %). Measured 2026-12-26: lowering the driest
        interior's share is no cure (it dries the Amazon with the Gobi, r 0.55 to 0.37);
        squaring the pattern, its total kept, is (21 %, Sahara 406 to 132 mm, r the same),
        as rain climbs steeply with the column's moisture. Done, in the surface. Plants'
        cover had been set on the even rain (half at ~580 mm) and fell to 0.46 of the
        Earth twin's land; now whole from ~650 mm (Sankaran et al. 2005), it is 0.59
    - [x] the gyres' warm and cold currents in the heat (Stommel 1948, driven by the winds)
    - [ ] the highs over the cold ones
    - [x] the latitudes' heat: heat spread too weakly (0.35 for 0.66), ice followed the
          day's temperature for the year's, an ice-free pole was too dark, the sea froze by
          the air's rule and not its own, and solving a band's heat and its spread in
          two steps hid part of it. Now 1.6 K off measured Earth over the year
          (6.1 before), January 1.6 (6.5), July 2.0 (5.6); land ice 0.10 km of water (Earth 0.066)
  - [x] a test Earth (asked for by the user, 2026-12-26; `HistoryInput::plates_given`,
        script in `out/real-earth-2026-12-26/`): today's real plates (Bird 2003), their
        motions, rough dates for 35 boundaries and the continents' outlines went in, no
        heights. One seed, at 128. A test only, never a thing to tune to (PRINCIPLES 6).
        Right: Himalaya and Tibet (2.6 km, Earth 4.8), Andes (2.3, 2.3), the Sahara, the
        Amazon, Congo and Borneo forests; bare desert finds 0.54 of the land under 250 mm
        (0.18 of the rest is bare). Ground over 2.5 km finds 0.35 of Earth's (chance 0.08),
        but it is twice as common as Earth's; heights over all land only r 0.19. Wrong:
    - [x] the wet middle latitudes' east sides were dry and bare, and Europe: summer's flow
          round the ocean highs now wets the east (US east 474 to 831 mm, measured 1262),
          and rain is set against evaporation at the place's own temperature (forest on
          the Alps 0.30 to 0.69, Urals 0.01 to 0.54, Europe 0.13 to 0.27)
    - [ ] SE China is still 0.35 bare; southern Brazil and Japan too dry (338 mm for 1830,
          785 for 1837)
    - [ ] the Gobi gets four times its rain and is part forest. Tried: inland air outside the
          tropics recycling less rain. No cure: it dries Siberia as much (r 0.556 to 0.565,
          the typical factor off 1.88 to 1.93)
    - [ ] no Rockies, Alps or Ethiopian highland: ranges of boundaries gone or
          moved since, and a plume under a plate, which plates don't have
    - [ ] too much high ground (Iran and Arabia, SE China, India)
  - [x] the surface, snow, ice sheets and the clouds' air read the map
  - [ ] rivers, lakes and tropical storms read it too
- [x] Worlds with short years no longer come out too warm (13 K at 12 days):
      the climate stopped before their seas had settled
- [x] Runaway greenhouse (steam worlds, above)
- [ ] Earth-like, with Earth itself as a reference world file
- [ ] Ocean worlds, hycean worlds, eyeball worlds, snowball worlds

### Erosion

The real simulation, as its own step after wet worlds first work (`DESIGN.md
§6.1`).

- [x] Rivers that cut and fill over a history (on the CPU, `src/rock/history.cpp`):
      flow accumulation, sediment carried and laid down, lakes, plates raising belts
- [x] Its rain from the climate's belts (or the star, on a locked world)
- [x] Valleys free of the grid's axes: each step drains to a downhill neighbour drawn
      by slope (seeded); the `2026-11-23-terrain2` round preferred the new crops
- [x] Sand on the wind: worn, carried and gathered (2026-12-27; docs/superpowers/specs/2026-12-27-sand-design.md).
      Left: the ring of dunes round a polar cap (its own cold wind); Arabia; streaks along the wind.
- [x] Glaciers: the ice ages' troughs, scoured plains, drift and lakes (2026-12-27;
      docs/superpowers/specs/2026-12-27-glaciers-design.md). Left: locked worlds; lakes under a texel.
- [x] Worlds on the edge of freezing over: the climate, the ice on land and the sea's level now settle
      together (`grow_ice`, 2026-12-28). A thin-sea world no longer gets a dry world's climate under a
      full sea; sheets that would freeze a world stop just short; a world whose full sea freezes is a
      snowball, and keeps its water in its sea.
- [ ] Mars's ancient valley networks from the same model, run on an earlier,
      wetter Mars

### Worlds made in three passes

A basement, then tectonics with slow erosion, then the fast agents (water, ice, wind,
frost), with rock that plates and water change and that changes how they shape it;
one model for Mercury, Venus, Earth and Mars
(`docs/superpowers/specs/2026-11-23-three-passes-design.md`). Each stage is its own
plan, ending with the twins' and the drawn sheet's renders and a blind round.

- [x] 1. Inputs: `body.year_days`, `composition.crust_iron`, `history.water_lost` and
      `history.air_lost`, seed-drawn spin and orbit, the shared surface conditions;
      the shipped files' spin pinned, the real bodies' set
- [x] 2. Rock state: `rock`, `regolith`, `hardness` through the history; hardness
      replaces random erodibility (`--state` shows it). The round `2026-11-23-stage2`
      split 4-4; kept as groundwork (the user, 2026-11-24)
- [x] 3a. The regime per epoch, pass 1 for plate worlds, ocean floors deepening with
      age (`docs/superpowers/plans/2026-11-24-stage3a-plate-basement.md`). Merged; the
      round `2026-11-24-stage3a` went 6 to the new, 1 to the old, 1 even
- [x] 3b. Pass 1 for stagnant and episodic lids, and for worlds with plates then and a
      lid now (Venus, drawn worlds that lost their water): an old plate-made crust under
      the lid's resurfacing (the user, 2026-11-24). Built 2026-11-27
      (`docs/superpowers/plans/2026-11-27-lid-basements.md`): plumes grow bulges,
      volcanoes and lava plains; the load cracks the lid (grabens, a canyon); a
      shrinking lid raises scarps; an overturned lid leaves tessera; the shield and
      rift stamps are gone. The round `2026-11-27-lid` went 7 to the new, 3 to the old, 1
      even (scored twice; the first scoring 7-2-2); the old was preferred on Mercury's clay
      view and an airless drawn world. Its split is aesthetic, so geology decides (the
      user, 2026-11-28). Open:
      - The globe renders show relief faintly on Mars: the bulge reads only in oblique views.
      - Big carves on a swell keep some relief under its lava plains.
      - Venus's 512 bake is at the 60 s budget (59.7 s); Earth's is 61 s on main too.
      - The Moon now runs a history (its slight contraction), so its basins are carved there.
      - Traced 2026-12-23: the "seam" on drawn 18, 34 and 39 was the round sea-ice edge of
        locked worlds; drawn 57's right-angled coast is chance. Both real faults found on the
        way (that edge, and the monsoon's vertical step) are fixed below.
- [ ] The inspection's fixes (2026-12-24, branch `inspect-fixes`; round `2026-12-24-inspect`):
      salt laid in its time, the monsoon's fan, an opaque deep sea, locked worlds' heat and
      winds, dust by wind and ground, lava flows, plains by iron, maria at one level against the ground, clouds by optical depth,
      icy worlds by their frost, waves planing crater rims, no ice cloud on hot giants. Open:
      - Hot locked giants still show bands, not day-to-night flow (the catalogue).
      - Cold giants (drawn 7) are short grainy streaks; veiled worlds (drawn 8) a blank ball.
      Scored 2026-12-24: the fixes preferred in all 11 pairs decided; the twelfth (Mars's other
      side) left open, its question unclear. From the notes:
      - Done: Europa's lines were too few and too bold (Juno's Perijove 45 image); now a mesh of
        fine ones along the tides' stress, with a few broad ones, and finer chaos ground.
      - Done: the drowned world's odd islands were the tops of an old continent lying as deep as
        the sea's floor. Where plates have stopped the continents' light crust still floats now
        (only on a world with water, which makes it), and rivers no longer cut below the sea.
      - Done: chains of islands trail off hotspots on worlds with plates; Mercury's plains stand
        out by ~15 % (Denevi et al. 2009); ice lasts in deep craters short of Mars's caps.
      - Done: an old sea's salt, 80 times too much on Mars, is covered with age to its real
        ~1e-4 (Osterloo et al. 2010); a sea lately dried still leaves its white bed.
      Round `2026-12-24-notes` scored 2026-12-24: the notes' changes preferred in 5 of 7 (Europa
      twice, Mercury, Mars's pole and salt), the old continent a tie, the Earth-like world lost. Open:
      - Done: coasts with shelves, gulfs and drowned river mouths, by the sediment past the
        mouths and by the climate's own ice ages. The Earth twin has 65-66 % of sea (Earth 71 %)
        and a mean of 284.2 K, barely inside its test's 288 +- 4. Its sea falls ~60 m in an ice
        age and another drawn Earth's ~20 m (Earth: ~120 m): the model's sheets stay near the poles.
      - Done: polar caps are domes with dark winding troughs and patchy edges. No dunes round them.
      - Done: the comb along the sea ice's edge (the currents' search for land stepped over islands).
      Round `2026-12-24-coasts` scored 2026-12-24, no notes: the new preferred in 4 of 6 (both
      Earth twin views, the old continent, Mars's north pole); the old in the Earth-like world
      with mild ice ages and Mars's south pole, whose small cap looks broken up.
- [x] Impacts in time (the user, 2026-11-24): an impact flux that falls over the
      system's life, a heavy early bombardment decaying roughly exponentially as the
      debris is swept up, then a low near-steady rate (the lunar chronology's shape),
      in place of today's fixed age curve. It sets how many craters a surface has and
      how old they are from when that surface formed: an old one saturated with
      basins, one remade 1 Gyr ago only the recent few. Craters land through the
      passes and are worn by them (early basins in pass 1, the rest in pass 3's
      impacts agent), so where the world wears, small and old craters go and large
      early basins linger as subdued rings; with no erosion, all stay. The air
      filters them (the user, 2026-11-25): thick air stops small impactors and
      breaks up middling ones (Venus has no craters under ~3 km, and clusters of
      small ones), thin air (Mars) little; the scenarios showed fresh, water-filled
      craters on a wet plate world (drawn 39) and none on Mars younger than 4.5 Gyr
      Built 2026-11-26 (`docs/superpowers/specs/2026-11-25-impacts-in-time-design.md`;
      its blind round `2026-11-26-impacts` decided: physics dictates). Open:
      - Mars has ~23k craters over 20 km (real ~5-6k): its Noachian wet epoch
        should wear them (item 5).
      - Maria fill round basins, not the irregular lowlands; small craters read
        lower in contrast than before; rays only on craters under ~1.1 Gyr.
      - No strong river breaches a big old basin's rim on an Earth: none did at six
        inland spots, 150 Myr after a 300 km crater, though the relief wears by 20-40 %.
        (The test had passed by its one spot's luck; it checks the wear now.)
      - Crater lakes show only where craters are a few texels wide (wet worlds
        with big old basins); Earth's are below the bake's scale.
- [ ] 4. Pass 3's framework and Earth's agents: water and soil, ice
- [ ] 5. Mars: lid tectonics by process, wind, frost, an early wet epoch
- [ ] 6. Venus: episodic overturn, coronae, hot relaxation, gas weathering
- [ ] 7. Mercury: contraction, thermal cracking, impact gardening, a low-iron crust
- [ ] 8. Materials from the state; then cold moons (frost, tidal cracks) and lava flows

### The catalogue

- [ ] Dwarf planets: Pluto (nitrogen-ice convection cells, tholins), Ceres (salt
      spots), Eris, Makemake, Haumea as an ellipsoid
- [ ] Giants by Sudarsky class; sub-Neptunes; hot Jupiters with day-to-night flow
- [x] Lava worlds, with emission (`worlds/catalogue/lava.toml`, `lava_eyeball.toml`)
- [x] Veiled worlds with something showing through: Titan's surface, with lakes toward its poles and dark dunes
      about its equator (2026-12-28; docs/superpowers/specs/2026-12-28-cold-hazy-worlds-design.md). Left: only
      half of seed 1's lakes are past 50 degrees; dunes reach the middle latitudes and lack lines; no lopsided poles.

### Rings

- [x] `rings.py` ported: Roche limit, moon gaps, ringlets, arcs, spokes
      (`src/flow/rings.cpp`, Python's random stream in `pyrandom.hpp`; the
      texture byte for byte and the radii exactly as rings.py gives them for
      every ringed fluid_advect description, `tests/test_rings.cpp`)
- [~] The ring texture and its radii in every export layout (`NAME_ring.png` and
      `_world.json` radii; not yet ring_atlas.py's game rows)
- [ ] A backlit ring's glow, checked against photographs of Saturn from behind (the
      dense B ring dark, the thin rings bright). A first try in pbr_lab (Henyey-Greenstein
      phases, pbr-lab 90ecc5d6) made the whole ring glow, lost the blind round
      `ecumene-blind/2026-11-22-review-fixes` and was reverted (pbr-lab 474d0d42). Render
      single planets with `--control moon-distance=0 --control ring-polar=on`.

## The triad

Ecumene with StarCanopy and the asteroid generator (`DESIGN.md §13`).

- [ ] Shared conventions document, written to by all three (kick-start)
- [ ] The viewer shows a world against a StarCanopy sky
- [ ] The viewer places asteroid-generator meshes beside a world
- [ ] Moons too small to be round handed to the asteroid generator as a
      description it can bake
- [ ] A world's star light from the place StarCanopy's sky is seen from

## The application

### Export profiles

- [x] Generic: cube faces, equirectangular, cross; EXR, PNG
- [ ] KTX2
- [x] Profiles as data files: names, layout, supported maps
- [x] Folding unsupported maps into supported ones: clouds over albedo (`DESIGN.md §7`)
- [ ] One example profile for a real game, to prove the format

### Preview ladder

- [ ] 128 / 256 / 1024 / export over one pipeline, each a faithful smaller world

### Interface

- [ ] The grid: reroll and vary
- [ ] The description and macros, with derived values shown live
- [ ] The viewer in the window: turn, zoom, change phase
