# Ecumene -- Design

> **Draft, 2026-11-02.** Architecture and the reasoning behind it. `PRINCIPLES.md`
> says what this project believes; this file says how those beliefs are built.
> Sections are cited as `DESIGN.md §N`.
>
> Where a decision was made against a plausible alternative, the alternative is
> recorded with it. Decisions still open are collected in §14.
>
> **Status.** The kick-start is built: the core, the GPU layer, the cube sphere
> (§3), world files (§4) and an empty bake to every output (§7). No layer yet. The
> models it starts from exist in `fluid_advect`
> (not published; branch `storm-variety`): a GPU flow simulation
> in C++ and OpenGL compute, and Python prototypes of the rest (§12).

## 1. Vision

A seed and a physical description go in; a world's maps come out, ready for a
physically based renderer: albedo, normal, height, ORM, emission where something
glows, a cloud layer, detail tiles, a ring texture, and the atmosphere's
parameters for the game's own shader.

The workflow is StarCanopy's ladder of resolutions over one pipeline
(`PRINCIPLES §8`):

| Stage | Size per face | What you do |
|---|---|---|
| Explore | 128 | A grid of small worlds from one description. **Reroll** for new seeds; **Vary** to scatter the macros. Pick one. |
| Steer | 256 | Turn it in the viewer; change the description and macros; every change re-bakes. |
| Approve | 1024 | Look again, close up, at a size that shows detail honestly. |
| Export | 2048 or chosen | The full bake, in the chosen formats and export profile. |

## 2. Architecture

As StarCanopy, three layers, so the command line and the interface cannot drift
apart:

- **The core** (`src/core/`), C++17: world files, derivation, the layers, the
  bake and the writers. It takes a world file and gives a set of maps. It owns a
  GPU device but no window.
- **The command line** (`ecumene`): `ecumene bake world.toml`, `ecumene view`,
  `ecumene sheet` (a review sheet, §10), `ecumene derive` (prints what the
  description implies, §5). Headless.
- **The interface**: SDL3 for window and input, Dear ImGui over it. The grid, the
  viewer, the description and the macros.
- **The viewer** (`src/view/`): a world shown as a physically based engine would
  draw it (§9). A library, so the interface, the command line and the review tools
  draw the same frame.

**The GPU API: SDL3's GPU API** (Vulkan, Metal, D3D12), decided 2026-11-02. The
flow solver, erosion and most layers are compute work, and SDL3 GPU gives compute
on every desktop platform, macOS included. `jupiter` already uses it, and Dear
ImGui has a backend for it. Shaders are GLSL compute (450), compiled to SPIR-V by
`glslc` at build time and embedded in the binary, which is all Vulkan needs.
For Metal and D3D12, SDL_shadercross translates that SPIR-V to MSL and DXIL; it
joins the build when those platforms do. GLSL rather than HLSL because
`fluid_advect`'s shaders are GLSL, and they move across with the least change. Headless bakes create the device with no
window. The core still keeps the API behind a small layer of its own (buffers,
images, dispatch, readback), so layers never call SDL directly.

*Against OpenGL 4.3 compute*, which StarCanopy's GL 3.3 core could grow into:
`fluid_advect`'s shaders would port almost unchanged, but Apple's OpenGL stops at
4.1, with no compute, so macOS would be lost for good. Porting the shaders once
costs less than that.

**Why the GPU.** The flow needs thousands of steps on a cube sphere at export
size; erosion and climate need many passes over the whole surface. On a CPU,
one world at export size is tens of minutes to hours; the Python prototypes
already strain at modest sizes.

## 3. The sphere

Worlds live on a **cube sphere**: six square faces, each a grid, with the
equi-angular warp, so texels are close to the same size everywhere: their areas
differ by at most 1.42, where a plain cube map's differ by 5.2. Every layer reads
and writes cube maps.

*Against an equirectangular grid*, which `fluid_advect` uses: it crowds texels at
the poles and stretches them at the equator, so polar detail is wasted and polar
features smear -- and its maps had to be resampled to a game's cube faces in the
end anyway.

*Against a geodesic (icosahedral) grid*, which `jupiter` uses: it is the best grid
for a fluid solver, but every output is a cube map, so it costs a resample on
export and makes every image-space pass (blur, jump flooding, detail synthesis)
harder to write. Kept as an option for the flow layer alone, if the cube's corners
ever show in the flow.

Neighbours across face edges are handled once, in the core, so no layer writes its
own seam code.

The warp is internal. Games sample plain cube maps, so outputs are resampled to
unwarped faces, and `--warped` writes the internal layout for tools that want it
(`docs/conventions.md`). The faces' orientation and order are OpenGL's and
Vulkan's, +Y is north, and longitude 0 is at +Z, growing eastward toward +X.

## 4. The world description

A world is a TOML file:

```toml
look = 1
seed = 4127                     # [seeds] terrain, craters, weather: a seed of their own
preset = "rocky.dusty"          # a starting description (§11); every key below overrides it

[body]
radius_km = 3390
gravity = 3.71                  # m/s^2
rotation_hours = 24.6
obliquity_deg = 25.2
tidally_locked = false
age_gyr = 4.5

[star]
insolation = 0.43               # relative to Earth's
spectral_type = "G2"            # sets the light's colour, and with it vegetation colour

[composition]
water = 0.002                   # global equivalent layer, km
atmosphere_bar = 0.006
atmosphere = "co2"
volatiles = ["co2_ice", "water_ice"]

[history]
crater_density = 0.6            # 0 young surface, 1 saturated
volcanism = 0.7
tectonics = 0.1

[macros]
dustier = 0.3
```

Each key has a unit, a range and a documented effect (`PRINCIPLES §4`), listed in
`docs/parameters.md` and checked on load. A value outside its range is accepted
with a warning, because out-there worlds are welcome, but it is reported.

## 5. Derivation

Before any layer runs, the description is turned into the quantities the layers
use, and `ecumene derive` prints them:

| Derived | From | Used by |
|---|---|---|
| World class: surface or cloud tops | atmosphere pressure, composition | which layers run |
| Mean surface temperature | insolation; the gas, its pressure, gravity (`src/core/air.cpp`) | clouds, ice lines, climate, seas or steam |
| Cloud species (Sudarsky class for giants) | temperature | flow palette, albedo |
| Jet count and width (Rhines scale) | rotation, radius, wind speed | flow |
| Storm size (deformation radius) | rotation, stratification | flow |
| Sea level | water budget, hypsometry | water |
| Ice lines and caps | temperature by latitude, obliquity | climate |
| Ring extent (Roche limit), ice fraction | density, temperature | rings |
| Moon kinds | tidal heating | moons |

Derivation is `fluid_advect`'s `new_planet.py` and `rings.py`, generalised.

The low-level knobs follow from the physical keys too (`src/core/derive.cpp`,
`derive_rock_knobs` and `derive_giant_knobs`, 2026-11-23). A world file sets only the
knobs it means to override, and `ecumene derive` shows each one as derived or set:

| From | Drives |
|---|---|
| internal heat: size and `body.tidal_heating` over the world's life, size and `body.age_gyr` now | `history.volcanism` and `history.tectonics` defaults; `volcanism`, `flood_time`, `shields`, `rift`, `continents` |
| `body.age_gyr`, `history.crater_density` (a multiplier), `history.impact_rate`, resurfacing (as an age), tides | `age_gyr`, `surface_age_gyr`, `craters`, `impact_rate`, `degradation`, `rays` (an age); the air's and the sea's filter, and wear, come from the bake |
| `composition.ice` (default: the ice line, from the airless temperature; tides drive it out) | `ice`, `albedo`; no silicate lava in an icy crust; smoother relief |
| how fresh the ice is: tides, cold, warmth | `albedo` (a young shell is frost, warm old ice hides under its own dark lag) |
| gravity (`body.gravity`, else `body.density`, else what a world of its size, ice and envelope weighs) | `roughness`, and everything that reads gravity |
| radius and mass (how much larger the world is than bare rock of its mass; without a mass, its radius and light) | the hydrogen envelope's share, 0 to 1 (`composition.envelope` sets it). A world partly enveloped is a rocky one under a deck; only a full envelope makes a giant (2026-12-24: it was any body over 9500 km) |
| `body.age_gyr`, or `history.life` | how far life covers the land and seas: none before 0.5 Gyr, full by 2 |
| air, water, temperature, `composition.atmosphere` | `dust`, `rust` (oxidising gas), `caps`, `clouds`, `dust_storms`, `valleys`, `erosion` |
| a giant's light, mass and age | its cloud-top temperature: absorbed light and heat from inside, together (a young massive one glows far from any star) |
| a giant's cloud-top temperature, mass, gravity and age | `turbulence` (what it emits), `activity` (the share from inside), `haze` (cold tops, weak gravity, thinned by convection), `cirrus`, `plume_bright`, `oval_white` (white ice cloud: none above ~400 K) |
| thick clear air on a rocky world (the air's own depth; not a haze, not an envelope) | the flow's cloud deck instead of a plain veil, fading in: tops at a bright deck's temperature, sulfuric over warm CO2 or SO2 |
| tides on a dry crust | `sulfur`, `paterae` (the lava under the sulfur) |
| tides flexing an ice shell, not too warm | `lineae` (more on a larger world; widths by a power law in km, each along the tidal stress of its own time), `chaos` |
| the cold (airless below ~60 K, on an icy world) | `nitrogen` (convecting in the deepest basin); with any air, `tholins` |
| water that once ran on a world dry now (the same conditions as `valleys`) | `salt`, `dried_gyr`: the bed of its old sea (`salt` × 0.08 km of water, one body in the broadest low), laid when it dried over the ground of that time, crusted pale with a mud fringe; what lands or erupts later covers it, and dust buries it with age |
| the crust's iron, and a magma ocean floating bright highlands on a small world | `mare_dark`: strong maria on the Moon, plains that barely show on Mercury |
| `body.age_gyr` again | `dust`, `rust`, `salt`, `valleys` take ~0.5 Gyr to grow: a newborn world shows its rock |

`ecumene draw SEED` (`src/core/draw.cpp`) writes a whole world of physical keys only,
drawn in formation order: the star, a class (airless, icy, dusty, wet, volcanic, veiled,
mid-size, giant; equal weights, for variety, not exoplanet statistics), size and density, light,
ices, air kept or lost by escape, water, age, tides, locking, spin and tilt. The class
is a comment, never a key, so derivation makes the look and drawn worlds take every
later improvement to it. `tools/sheet.py --draw N` sheets them. A mid-size world (2026-12-24)
is a core of 2 to 20 Earths with the hydrogen its star's light has left it, so it may come
out bare, under a deck, or all gas (Lopez and Fortney 2014 for its size). About a third of
drawn giants have a ring (`body.ring`, a depth; its other features come from the seed).

The inputs the three passes read (`docs/superpowers/specs/2026-11-23-three-passes-design.md`;
`src/core/star.cpp`, `src/core/conditions.cpp`, 2026-11-23). Each is its key where a file
sets it, else derived, and `ecumene derive` says which:

- **Spin and orbit.** `body.rotation_hours`, `body.obliquity_deg` and `body.tidally_locked`
  are drawn from the seed when a file leaves them out (a fixed order, so setting one never
  moves another): the lock by the year (tides act as its fourth power; as `draw` does), the day
  log-uniform 8 to 200 h (8 to 20 for a giant, the year when locked), the tilt mostly
  small, one in ten anything. The shipped files pin theirs. `body.year_days` comes from
  Kepler's law: the star's mass and luminosity from its spectral type, and the distance
  that gives the world its insolation.
- **The crust's iron**, `composition.crust_iron` (FeO wt%), from where the world formed:
  Mercury 2, Earth and Venus 8, Mars 18.
- **What was lost**, `history.water_lost` and `history.air_lost`: what a world its size
  could have held early, less what escaped to space (the escape index) or, water only,
  boiled off in a runaway greenhouse, less what it still has. Mars lost 0.5 km of water
  and 1 bar of air; Venus its water and none of its air.
- **The surface's conditions**: the mean temperature and its fall with latitude, the solar
  day (the year folded in; retrograde past 90 degrees of tilt), the day-to-night swing
  (the airless subsolar heat, less for a short day, damped by air), the seasons' swing
  (tilt, latitude, the year's length, softened by a sea), a typical wind (no more than the
  sunlight can keep blowing: Titan 1.5 m/s), and where water
  is liquid or ice (none liquid below its triple point). Earth swings 8 K a day and 20 K
  through the year at 60 degrees; Mars 50 K a day with 13 m/s winds; Mercury 475 K.

**The air is a table of gases** (`src/core/air.cpp`, 2026-12-24), one row of measured
properties each (n2, o2, co2, h2o, ch4, nh3, so2, h2; a file that names none has Earth's
mix). A row gives how well the gas holds heat, how it scatters (a kilogram overhead, so
pressure over gravity), its veil's colour, its lapse rate (g / cp), whether it rusts iron,
and where it freezes or condenses. The greenhouse is anchored to Earth (288 K), Mars
(~208), Venus (~740) and Titan (~94), and to published models for more nitrogen, thick
hydrogen and steam. Seas a hot world can't keep go up as steam, adding their weight and
greenhouse to the air (`settled`): where the mean passes ~340 to 380 K, or the light passes
the runaway limit (`runaway_insolation`), 1.3 Suns for a spinning sea world and more for a
dry or slow one. What goes up heats the rest, so all of it goes. Steam's cloud is white and
its clear gas deep blue: a turning world shows blue gaps in its belts, a locked one a clear
day side with cloud banked over the night, and one too hot for cloud is plain blue.
Clouds take the colour of the gas they are in (`SpectrumAir`): white in steam or CO2,
where no organic haze can form, blue-green under methane, a giant's own under hydrogen.
`check`, `bake` and `derive` say what can't last: air that would freeze onto the ground,
rain out or escape. They never correct it.

**A giant's bands are remade as fast as they are stirred** (2026-12-30). Rising air makes a
zone's cloud afresh and sinking air clears a belt's, so eddies fold the edges but don't wipe
the bands out. The rate (`relax`, giant.cpp) is set by Jupiter: within 50 degrees of its
equator 0.77 of the variation in brightness goes by latitude alone (Cassini, 2000; OPAL).
Belts over water cloud carry three quarters of the stain of Jupiter's, by how much brown
the world's sunlight makes. From about 1150 to 2200 K the clouds are of rock, their tops near
1100 K: dark by night, with the gas below glowing through the gaps (bake.cpp).

**One temperature field.** `temperature()` in `rock_surface.comp` places everything that
heat decides: ice, life, frost, the ground's glow. On a locked world it runs from noon to
midnight, by the air: with hardly any, each place has its own sun's heat and the night is
near dead cold; thick air evens the two out. Its frost and its cloud hood lie about
midnight, not the poles. `locked_k` (`src/core/conditions.cpp`) is the same field for
derivation. Weather systems have the deformation radius's size (`eddy_size`): many small
ones on a large or fast-spinning world, a few broad ones on a small or slow one.

Twins with physical keys only (`worlds/twins/`) are baked beside the hand-written files;
how near they come is a test, not a target (`PRINCIPLES §6`).

## 6. Layers

Each layer is a set of GPU passes over the cube sphere. A world runs the layers
its class needs, in this order.

### 6.1 Surface history

The surface is built in the order it formed (`PRINCIPLES §3`): crust and
large-scale relief, ancient impact basins, lava flooding the low ground, younger
craters with rays that fade with age, then volcanoes, canyons and tectonic cracks,
erosion, dust and ice.

- **Craters** follow a power-law size distribution up to saturation, with
  depth-to-diameter ratios, central peaks and rings by size, as
  `rocky_planet.py` and the asteroid generator's `geology.py` already do.
  **Impacts in time** (2026-11-26, `src/rock/impacts.cpp`; the design is
  `docs/superpowers/specs/2026-11-25-impacts-in-time-design.md`):
  - the count comes from the lunar chronology (Neukum et al. 2001) over each
    surface's exposure, capped at saturation, times `history.impact_rate`; every
    crater has an age in Myr, and a place holds only craters younger than its
    ground (young sea floor, a lid's last overturn, a flood's lava);
  - the air (and the sea, as a column of water) sets the smallest crater (Venus
    ~3 km) and breaks up those just above it into clusters of shallow pits;
  - craters about four history pixels across and more are carved into the
    terrain history at their time, melt-sheet floors and breccia rims, and from
    then the history's rain, rivers, sediment, sea and belts shape them;
  - the rest land after it, each worn by its place: the bedrock the history
    lowered there and the sediment it laid down, over the crater's age, against
    its depth; plus gardening by age on airless worlds. Soft targets make
    shallower bowls; an icy crust's old, warm craters relax;
  - a closed crater holds a lake to its spill point where its band's rain beats
    open water's evaporation.
- **Volcanism**: shields, calderas and plume deposits (Io); flood lavas.
- **Lava plains** rise through the great basins until they cover `volcanism` of the world
  (Mercury's 0.27): level, and wherever lava can run over passes lower than that, so the
  ground draws their shores (`rocky.cpp`, `flood`). They roll in low swells and buckle into wrinkle ridges some 150 m high, 0.3
  degrees over a few km, as LOLA measures the maria (`rock_crust.comp`).
- **Io's plumes** drop dark ash about a vent and pale frost in a ring 100 to 300 km out,
  where the gas comes down (`stamps.cpp`, `calderas`).
- **Ice shells**: crack networks and chaos terrain (Europa); convection cells in
  nitrogen ice (Pluto's Sputnik Planitia).
- **Plates and rivers in time** (2026-11-23, `src/rock/plates.cpp`,
  `landscape.cpp`, `history.cpp`; the design is
  `docs/superpowers/specs/2026-11-23-worlds-with-history-design.md`):
  - seeded plates carry a fractal field of continental crust, each octave 0.68 of the last:
    halving them gave coasts smoother than Earth's at every size (a fractal dimension of
    1.1 against 1.25);
  - a plate's edge kinks at every size from 1000 km down, as cracks follow what is weak,
    and each plate is one piece;
  - each boundary raises a belt in its own window of 200 Myr, so old worn ranges sit
    beside young ones; the uplift bends over about 100 km, so it never jumps where a
    place's nearest boundary changes;
  - where ocean meets ocean, one plate goes under and the other carries a volcanic
    arc behind the trench, which surfaces as a chain of islands, not a ridge;
  - rivers cut by the stream-power law with deposition, solved exactly on the drainage
    tree, and lakes fill to their passes;
  - slopes diffuse; worn crust floats back up, and deposits sink under their load.
  - hotspots burn volcanoes through the plate passing over them: chains, the young ones
    islands, the old sunk and worn away;
  - rivers and slopes fall to the sea's surface, never to the floor under it;
  - where plates have stopped, their continents still float over the old floor, on a
    world with the water that made them.

  Nothing in it may follow the grid (2026-11-24, `out/gallery/grid-bias.md` and
  `grid-fixed.md`). A boundary's direction is that of its edge averaged over about
  650 km, so how fast it closes or opens changes along it only as the boundary bends.
  Taken from the neighbours across a staircase, it flipped texel to texel and striped the
  belts; from the bends that chose the plates, it flipped wherever they folded back
  (2026-12-30). What kind of belt it raises goes by the crust averaged over 200 km, not by
  each bay. Each octave of the value
  noise behind continents and plate outlines reads its lattice through its own seeded
  rotation, so its slight grain along the lattice's axes lies along none of the grid's.

  It runs on a fixed grid of 256 a face, then each doubling to the output (the last
  landing on the output's size) adds ranges and valleys of its own size, and holds the
  history's mean over four of its texels, by uplift as it runs, so rivers stay in grade. (Over one, it undid relief 20 to 40 km wide; land
  was as smooth at 20 km as at 80, where Earth's is 2.5 times as steep.) There a belt
  rises as ranges 25 to 80 km apart along the plate's edge, not one swell. Rivers are found
  again on the final height. Giant shields (Tharsis) and the canyons cracked off their
  bulge need a lid that stays put, so a world with plates derives none (lid
  basements, below).
- **The rock it is made of** (2026-11-23, `src/rock/state.cpp`; stage 2 of
  `docs/superpowers/specs/2026-11-23-three-passes-design.md`). Each place keeps the kind
  of rock at its bedrock's surface over the kind beneath it (basement, highland, basalt,
  arc volcanic, metamorphic, sedimentary, ice), when it formed, and the regolith
  weathered from it. The history changes it as it runs:
  - sediment buried past 0.3 km becomes sedimentary rock;
  - belts turn what they have squeezed 3 km metamorphic; arcs lay volcanic rock;
    opening boundaries under the sea make new basalt;
  - erosion wears through the layers, so a worn cover shows the rock beneath;
  - rain weathers bedrock to regolith (soil production, slower under its own cover).

  How hard the ground is comes from it: each kind its own erodibility (basement 0.5 to
  young sedimentary 3), more where weathered, four times under loose sediment, the old
  noise now the variation within a kind. It is normalised each step so the land's mean
  stays the same: hardness moves where the world wears, not how fast. `ecumene bake
  --state` writes the state as a map for review.
- **The regime and the basement** (2026-11-24, stage 3a of the three-passes design;
  `derive.cpp`, `history.cpp`, `basement.hpp`). Each epoch has one tectonic regime,
  derived and reported by `ecumene derive`: plates where the epoch's plate strength
  reaches 0.15 (the basement's from the heat over the world's life and the water it
  had then, lost water included); else an episodic lid where the heat reaches 0.75 of
  Earth's (and now, the surface 450 K); else a stagnant lid. A world whose basement
  epoch was plates, and which has continents, first runs pass 1: 400 Myr of older
  plates (another seed stream) at 128 a face over today's continental field, ending
  300 Myr before the history starts. Its belts rise and wear, its sutures turn
  metamorphic; its relief (mean 0 over the continents, its old rifts filled with
  sediment to within 1 km) goes in before the crust's standing height is taken, so
  isostasy holds the old roots, and its rock replaces the starting basement on the
  continents. Belts 500 Myr and more old are worn nearly flat, as on real cratons: it
  leaves an old rock record more than relief (interior relief +4% on the test world);
  relief at the texel's scale is pass 3's. Ocean floors take an age, the straight distance
  in their plate to the nearest opening oceanic boundary over half its opening speed
  (at most 180 Myr; continental margins take it too, so their ramp meets the floor
  without a step), and a depth from it (GDH1, Stein & Stein 1992), shifted so the
  ocean's mean stays put; the basalt takes the same age.
- **Lid basements** (2026-11-27, stage 3b; `src/rock/lid.cpp`,
  `docs/superpowers/specs/2026-11-27-lid-basements-design.md`). A lid world
  (`rock.continents` 0) runs the history when it has plumes, contraction or tessera.
  Plumes (`rock.shields` their vigour, derived from the heat over the world's life)
  grow swells and volcanoes as rates from 700 Myr before the history, fast early and
  slow later, under what rock holds up; their lava lays plains over the inner swell,
  dated from the plume's start at the edge to its last eruptions by the summits, so
  the rise is lightly cratered. The swell's load cracks the lid (elastic thickness
  from the heat): grabens radiating from it and in a ring beyond it, and, with
  `rock.rift`, a canyon on its flank where the stretching is strong. A cooling lid
  shrinks (`rock.contraction`, from the core's share of the mass and the world's age):
  arcuate thrust scarps, their number set by the strain, each only on crust older
  than itself. An episodic lid (`rock.tessera`) overturns: its old crust's top share
  stands as tessera with two sets of folds; the rest becomes one-age basalt. A world
  with plates then and a lid now first runs the plate basement (stage 3a), its plumes
  from the history's start. Everything is a fracture record (graben, thrust, fold: a
  path, width, throw and age), which the bake draws at its own size between the
  crater runs, in two batches about the flood, so craters older lie cut and younger
  lie over; fractures wear by gardening as craters do. The old shield and rift
  stamps are gone. A dry world's history takes its broad height every 8 steps.
- **Still to come**: aeolian smoothing and dune fields, glacial carving, impacts
  interleaved with the epochs, and once-wet worlds (phases 2 to 5 of the design above).

**A sea frozen for good** (`ice_cracks`, derived from the mean temperature, size and
water) is not a white sheet: where it is warmest and windiest ice goes off faster than
snow falls and bare blue ice shows (albedo ~0.57 against snow's 0.80), long cracks
cross it, and plates meet in ridges and hummocks (`pack_relief`). Along any sea ice's
edge it lies in floes, whole ones, fewer and with wider gaps the farther out.

Outputs: height, and material fractions (fresh rock, weathered rock, regolith,
lava, sand, ice, salt) that the materials layer reads (§6.7).

Two of a dry world's covers already follow the ground (`rock_surface.comp`,
`lava_flows`). **Dust** stays on high ground, where the air is too thin to lift
it again, and in tails downwind of craters' rims and hills (`wind_at`, looking upwind a
texel at a time so no rim is missed); dark sand gathers in hollows; slopes shed both; the great winds favour some regions. **Lava** of the last few hundred
Myr runs down from the volcanoes and from fissures, as many flows as the world's
heat makes (its cube), later ones round earlier; on a hot young lid it is the
whole surface. The old floods on a sea's floor sink it until the sea stands where
the rivers have cut to it since (`settle_sea_lava`). Each young flow runs in fingers from its vent down the steepest way, and what
they can't carry ponds, so every eruption lays all its lava.

**Crust on a melt** (ground past ~1150 K, `rock_surface.comp`) is rafts, great and
small. A raft stands as high as it is thick and shines as warm as it is young; gaps
between rafts that still move are open cracks, and where the crust has been pushed
together they have closed under ridges. Volcanoes stand over the hottest melt, their
ash thrown as far as gas boiling into no air throws it (v^2 / g, v 1.2 to 2 km/s).
What the melt boils off settles, pale, on the crust that has stood still and coolest
longest. The ridges' height and the share of pale ground are ours.

### 6.2 Water and climate

- **Sea level** from the water budget over the terrain's hypsometry: a world can
  be dry, have lakes, seas, or a global ocean. Light fades within
  ~200 m of water, so past the shelves the sea's colour is its plankton's (blue where
  warm and starved, greener where cold or fed by upwelling), not its floor's. Waves
  plane the rims of craters that struck the sea and, where no plates rebuild them,
  any islet in deep water but a volcano.
- **Dry ground under air is soil**, however little water the world has: sand, red
  earth or dark rock from ~0.3 bar; airless ground stays grey. Under ~240 K, where
  nothing thaws, it is dust and stones and never peat.
- **Scarce water gathers.** On a nearly dry world snow lies whole on the coldest ground
  and nowhere else, as Mars's does, never as a film over everything; a frozen sea is
  buried in patches under what dust there is.
- **Sea level** falls by the water the climate locks in land ice (ice sheets by
  Nye's profile, reaching past the snow line as far as their snow can feed the melting
  edge), and the model runs again on the coasts that exposes.
- **Coasts**: what rivers bring settles offshore up to the waves' base, and past a full
  stretch it moves on to the nearest room, so shelves build outward; the deep floor
  takes the rest down. For the last 2.6 Myr the rivers cut to the sea of an ice age (the
  climate model again, 6 W/m2 colder, as Earth's last), and its return drowns their
  valleys. A world too warm for ice, or with ice that never changes, keeps clean coasts.
- **A dry world's caps** are domes of ice as thick as their width allows (Nye), over the
  craters they bury, with troughs cut across the wind that drains off them: it turns with
  the world's spin, so they wind out from the pole.
- **Climate** (`src/rock/climate.*`; the design in
  `docs/superpowers/specs/2026-11-25-climate-design.md`): a seasonal diffusive
  energy-balance model, 90 bands of latitude through 48 steps of the year, each
  band a land column and a sea column that trade heat (continents swing more).
  Sunlight from the tilt (daily means, so 98 degrees and retrograde work);
  transport that thick air and slow days strengthen; ice and clouds that
  reflect, so ice spreads where it is cold enough and cools further, with
  snowballs and small-cap instability as Budyko and Sellers found. How much
  sunlight goes back follows the sun's height over cloud, water, land and ice, and
  how much land lies under ice follows the year's mean, not the day's (EOS-ESTM);
  the sea freezes at its own freezing point and, iced, cools as fast as land. On
  Earth's own coasts it is 1.6 K off the measured year by latitude. The bands
  start a **map** (6 x 32 x 32, the ground under a layer of air the winds carry,
  with the gyres' currents): it sets the surface's temperatures, seasons, summer
  warmth and ice sheets, so interiors swing and coasts don't. An ice sheet lasts
  where its snow outlasts the melt at the height a sheet stands. The bands' table
  still sets rain and evaporation's demand. Tidally
  locked worlds keep their own day side and night side -- an eyeball world's
  open sea under its star, round on a slow spinner and stretched on a fast one
  (a tongue east along the equator, lobes to the west: Matsuno-Gill waves), its
  surface winds blowing toward noon.
- **Across longitude**, the map's currents warm the western side of a basin in
  the subtropics and chill the eastern; eddies fray the fronts and the sea-ice
  edge; coasts upwind, cold currents, rain shadows and the monsoon
  (`rock_moisture.comp`) move the rain off its band's.
- **Rain and biomes**: rain's belts from the circulation, its total limited by
  energy and by what the air holds (a cold world is dry, a hot one wet in the
  tropics and dry beyond); wetness is rain against evaporation's demand at the place's own temperature, so cool
  land needs less rain for its forest; summer brings the warm sea's air to continents' eastern sides.
  Where the model runs the rain's pattern is squared, its total kept, so dry air
  makes deserts; plants' cover is whole from ~650 mm a year.
  Rain and temperature set biomes; biomes set surface colour, with
  vegetation's colour following the star's light. Life is tuned to its world:
  its forms follow the regime (sparse and pale past ~40 C, low dark mats below
  0 C, crusts below -20 C), but it needs liquid water and covers the ground by
  how warm the summer is (the Arctic's CAVM subzones), which no adapting changes.
- **Clouds and storms** from the climate: cover is tau / (tau + 13) of a steeply
  varying optical depth, so most cloud is part-clear, under thin cirrus. Its detail runs
  down to the texel, each octave 0.79 of the last (the k^-5/3 of real cloud fields),
  which is what makes it crisp. How
  much a belt has follows the model's rain; where in it the cloud lies is one
  moment of simulated weather (`src/rock/weather.*`): the giants' vorticity
  solver, with this world's trades, westerlies, spin and eddy size, carries
  vapour for a month; sea and deep convection moisten it, slow sinking dries it,
  and what a place is too cold to hold is cloud (advection and condensation,
  `shaders/weather_step.comp`); air on its way poleward in the storm belts rises, and
  holds less. Fronts, commas and dry slots come of that; none is drawn. How cloudy a
  place is goes half by its own surroundings, a storm's reach about it, so each storm's
  arms show against its own clear air. In the tropics' rising belt cloud is the showers' own
  water, not the damp air's: their towers and tops in clumps, with scattered cumulus and mostly clear sea between, as from
  orbit (VIIRS over the Pacific; test look clouds). High ice cloud is carried too: deep cloud's tops
  give it out, it thins away over some days, and its fibres are drawn along the wind that
  bore it, so it trails from storms and bends round the lows. Wet tropical land raises
  cumulus over nearly all of it, twice the sea's cloud. Easterly waves bend the rain belt, which stands where the season has
  it: the seed's, where none is given. Over open sea under the highs lies low
  cloud, decks and scattered cumulus, still from noise: the weather's seed's, not the ground's. The world's cloud in all
  follows its mean rain. Tropical cyclones only over sea warmer than 26.5 C at
  5-20 degrees, a wind that winds the showers round it (too small for the weather's cells, so its bands are
  cloud noise carried round by that wind for six hours), with an eye 15-30 km across.
  Cloud gathers into long bands, as Earth's does (VIIRS; test look cloud_systems). Waves thousands of km long run
  along the storm belts; the wind carries the air's warmth as well as its vapour, and where that squeezes warm and cold together
  the warm air rises all along the line: a front. In the tropics showers stand where both sides' trades meet, a line
  some 10 degrees across over the sea, broader over land. How much a front's lift wrings out is ours.
  A locked world's rain is that same steady wind's: what the sunlight evaporates and what the air gathers where it rises,
  as much in all at any spin, carried toward evening by a fast one. It wears the land, feeds the rivers and grows the plants,
  and the sea's damp comes inland on the wind along the ground (`rock_moisture.comp`).
  A locked world has no such belts. The steady wind its noon heat drives is solved first
  (`src/rock/locked_air.*`: damped shallow water on the turning sphere, heated as its star stands; Matsuno 1966, Gill
  1980): air rises by day, blows out aloft to the night and sinks there. Showers stand where it rises, and it carries
  their ice and some of their vapour, besides the eddies and an eastward equator. So a slow spinner has a broad
  shield of cloud under its star, and a fast one storms, its cloud blown toward evening (Yang et al. 2014); cold night
  air holds little water, so its cloud is thin (test look locked_clouds). How fast its eddies and equator blow is ours.
- **Later**: a 2-D model (the user's choice after this one), a runaway or moist
  greenhouse past ~340 K (with the composition stage), and the sea's own
  circulation in place of the gyres' parametrisation.

### 6.3 Atmospheric flow

`fluid_advect`'s solver: an incompressible flow on the sphere, with zonal jets, a
population of vortices, outbreaks and wave trains, carrying tracers that become
cloud colour and optical depth.

- For **giants** it is the visible surface: the bands and storms.
  An ice giant colder than about 90 K and stirred from inside, as Neptune is and Uranus
  is hardly, has white methane clouds over its deck: threads along its latitudes,
  gathered in a few belts (`look.cpp`, `methane_streaks`).
- For **terrestrial worlds** it draws the cloud layer and dust storms, carried
  along winds set by the climate layer.
- For **hot, tidally locked giants**, the flow is day-to-night rather than banded.

Every feature is placed early and spun up, and the flow runs on until it has
settled (`PRINCIPLES §5`).

### 6.4 Haze and veil

High haze over cloud tops: Titan's orange, Venus's sulfuric veil, a sub-Neptune's
murk. A haze that is both strong and wide is limited, as in `fluid_advect` (one
world went entirely blurry without the limit). Venus's ultraviolet Y is an
optional enhanced view, not the visible-light default.

### 6.5 Rings

`rings.py` generalised: ring extent inside the Roche limit, gaps carved by moons
at their resonances, ringlets, density waves, arcs, and spokes near the
synchronous orbit when it falls inside the ring. Output: a radial ring texture
(colour, optical depth, forward scattering) and its radii.

### 6.6 Moons

A ring's moons and a planet's large moons are worlds in their own right: each gets
a description from its orbit and tidal heating (`moons.py`), and Ecumene can bake
it as its own world. Moons too small to be round are handed to the asteroid
generator (`fence #6`).

### 6.7 Materials

Turns the layers into PBR maps: albedo by material and its weathering, roughness
by material (a sea is rough as its waves, from the wind: Cox and Munk 1954, about 0.45),
metallic for exposed metal (`rock.metal`: a stripped core, by its density), a clear coat for ice,
lava glass and standing water, a thin film where an artist asks for one (`rock.film`),
occlusion from relief, emission for lava and hot giants. Physical albedos are
anchored to measured values per material (sea about 0.05, land 0.1 to 0.35, fresh
ice about 0.6), each cited in `docs/references/SOURCES.md`. `rock.albedo` is the dry
ground's own brightness: seas, plants, ice, salt and lava keep theirs whatever it is and
however much of the world they cover (2026-12-24; before, the whole map was scaled to
one mean, so an ocean world's sea came out five times brighter than a continental one's).

## 7. Outputs and conventions

One conventions document, `docs/conventions.md`, shared across the triad (§13),
so a game loads every asset the same way:

| Map | Encoding | Notes |
|---|---|---|
| albedo | sRGB (PNG), linear (EXR) | no lighting or occlusion baked in |
| normal | linear | tangent space, OpenGL (+Y), relative to the sphere |
| height | 16-bit | scale and offset in the metadata |
| ORM | linear | R occlusion, G roughness, B metallic |
| coat | linear | clear coat, its roughness, iridescence, film thickness; only where glossy |
| emission | linear HDR | lava, hot giants' night sides |
| clouds | RGBA | colour and cover; a separate layer that casts shadows |
| detail tiles | linear | per material; §8 |
| ring | RGBA strip | radial; radii in the metadata |
| `world.json` | | look version, seed, derived values, scales, mean albedo, atmosphere parameters |

**Layouts**: six cube faces (native), equirectangular, cross. **Formats**:
OpenEXR, KTX2, PNG.

**Export profiles** adapt the full set of maps to a target renderer, without the
model knowing about any target. A profile is a small data file that says:

- names, face order and layout
- which maps the target supports

What a target doesn't support is **folded into what it does**, not dropped:

- no height or displacement: nothing to do, the normals are made from the height
- no separate cloud layer: clouds are composited over the albedo
- no emission map: the glow is left out and listed in the metadata

So Ecumene always bakes everything, and a target that later gains a feature only
needs its profile updated. A game's profile lives with Ecumene as an example, or
with the game; it never shapes the model.

## 8. Detail tiles

From the asteroid generator: a base map spread over a whole world runs out of
resolution up close. Each world also writes small tileable tiles per material,
continuing the same models a few octaves below the base map's texel, and a mask in
the base layout saying which material is where. A game samples the tiles at a
multiple of the base coordinates, blends them by the mask, and fades them with
distance. The blend is a few lines in any engine, given in `docs/conventions.md`.

Rock has two tiles, broken rock and bedded rock, mixed where the world's history
laid sediment down or folded it into mountains.

## 9. The viewer

Every review is a render in the viewer (`PRINCIPLES §1`), so the viewer is
built early. It is written for Ecumene from published methods, with exactly what
reviewing a world needs and nothing more. No code is ported from other
renderers, decided 2026-11-02. Any engine can give a second opinion by loading
the same maps through an export profile (§7).

What it draws:

- atmospheres that light what is under them, scattering more than once
  (Hillaire 2020), with Earth's measured air and ozone as the reference
- a cloud layer with relief, casting shadows on the ground
- limb darkening for giants (Minnaert)
- regolith shading for airless worlds (Lommel-Seeliger with an opposition surge),
  as the asteroid generator documents
- optionally, a StarCanopy sky behind and asteroid-generator meshes beside (§13)
- rings at their true radii, with shadows both ways
- a camera balanced to the star's light, and physically dark night sides

Its job is to show the maps as a game would; it never changes them.

## 10. Review tools

`fluid_advect`'s review workflow, built in:

- `ecumene sheet`: two discs at two phases, a close-up, both poles and the map,
  in one image
- contact sheets of many worlds, and the **greyscale test** (`PRINCIPLES §7`)
- metrics: RMS contrast, fine-texture spectrum slope, feature counts
- blind rounds written in the format our own review server (`blindweb`, not published) serves

`tools/sheet.py` (2026-11-22) is the contact sheet and the greyscale test: it bakes
a list of world files, or seeds of them, small and cached, draws each as a lit globe
at two phases (`tools/globe.py`), and writes the sheet, its grey twin (the surface:
the globe lit from the viewer with the sphere's shading divided out, matched to one
mean and contrast, so only structure is left), and two numbers from
`tools/diversity.py`: **spread**, the mean distance between the sheet's worlds in a
few structure features (contrast, spectrum slope, edges, banding, blobs), and
**novelty**, each world's distance to the nearest known world in `worlds/` (on a
sheet of known worlds alone, to the nearest other). The baseline is
`docs/diversity-baseline.md`. They
measure the random-world work (`docs/superpowers/specs/2026-11-22-random-world-diversity-design.md`);
they explain what the sheets show and never replace them (`PRINCIPLES §2`).

`tools/oblique.py` (2026-11-24) shows a window of a bake's land as landforms: a 3D view
looking north at 35 degrees down, heights exaggerated (40x by default, the same for all
compared), grey clay and a flat sea, under a low sun with cast shadows that turns once
round (a video) or stands in the four quarters (a still sheet, for marking in a round).
Close-ups for judging land are lit this way, not by one fixed light: a single light makes
the ridges running across it stand out and hides those along it, which reads as a
direction the land doesn't have (the round `2026-11-24-grid` saw south-west to
north-east lines from a north-west light).

## 11. Worlds

A preset is a starting description, of physical keys only (`src/core/presets.cpp`;
`ecumene presets` lists the ones there are). The families, by the layers they use:

| Family | Presets | Layers that matter |
|---|---|---|
| Giants | Sudarsky I-V (ammonia, water, clear, alkali, silicate), ice giants, sub-Neptunes, hot Jupiters, brown dwarfs | flow, haze, rings |
| Veiled | Venus-like, Titan-like, steam worlds | flow, haze |
| Airless | Moon, Mercury, Callisto-like, iron worlds, carbon worlds | surface history |
| Dusty | Mars-like, desert worlds | surface, flow (dust and cloud) |
| Wet | Earth-like, ocean worlds, hycean, eyeball, snowball | surface, water and climate, flow |
| Icy | Europa, Enceladus, Pluto, Ceres, Eris, Makemake, Haumea (ellipsoid) | surface history |
| Volcanic | Io-like, lava worlds (molten day side, emission) | surface, materials |

The real worlds among these are world files under `worlds/`: tests, not defaults
(`PRINCIPLES §6`).

## 12. Starting from `fluid_advect`

`fluid_advect` stays as it is, as the reference. What moves:

| From | To | How it is checked |
|---|---|---|
| Flow solver, advection, relief, veil (C++, GLSL compute) | §6.3, §6.4 | Deterministic parts (the analytic flow, one advection step, the multigrid inversion) match `fluid_advect` to float precision. Whole runs are chaotic, and the grid changes from plain to equi-angular faces, so they match in their statistics (`image_stats.py`) and side by side, not texel for texel |
| `new_planet.py`, `rings.py`, `moons.py` | §5, §6.5, §6.6 | Same derived values for every world file in `planets/desc/` |
| `rocky_planet.py` (numpy) | §6.1 on the GPU | Side by side with the Python output for the same seeds, judged as alike in the viewer |
| `pbr_maps.py` | §6.7, §7 | Same maps for the same inputs |
| `lab_review.py`, `grey_pass.py`, `image_stats.py`, `make_blind_round.py` | §10 | Same sheets |

The viewer is not on this list: it is written fresh (§9).

## 13. The triad

Ecumene is one of three tools that together make a universe for a space game:

| Tool | Makes | Built as |
|---|---|---|
| **StarCanopy** | The sky: nebulae, the galaxy, the stars | C++, OpenGL 3.3, baked cube maps |
| **Ecumene** | Round worlds: planets, large moons, dwarf planets, rings | C++, SDL3 GPU, baked cube maps |
| **asteroid-generator** | Small bodies: asteroids, small moons, ring moonlets | Python in Blender, meshes and baked maps |

Each stays a separate program with its own principles, stack and release, and each
is useful alone. They work together through things that are cheap to agree on, not
through shared code:

- **Conventions.** One document of map conventions -- encodings, normal
  convention, ORM packing, height scale, the metadata file -- that all three
  write to, so a game loads every asset the same way (§7).
- **Hand-offs.** Ecumene hands moons too small to be round to the asteroid
  generator as a description (size, kind, albedo, crater density) it can bake
  (§6.6). A world's star and its light colour can come from the same place in the
  galaxy StarCanopy's sky is seen from.
- **Context.** Ecumene's viewer shows a world against a StarCanopy sky, lit by a
  stand-in sun, and can place asteroid-generator meshes beside it, so each tool's
  work is judged in the company it will be seen in. It reads their outputs; it
  never bakes them (`fence #7`).

A shared system description -- a star, its worlds, their moons and rings, the sky
it is seen against -- that drives all three is a possible later step, recorded
here so the conventions leave room for it. It is not planned yet.

## 14. Open questions

None at present. What a particular game supports is that game's concern, met by
its export profile (§7), not an open question here.

Settled 2026-11-02: the GPU API (SDL3 GPU, §2), the licence (GPLv3), erosion
(real, as its own planned step, §6.1), and the viewer (written fresh, nothing
ported from other renderers, §9), and export profiles that fold unsupported maps
into supported ones (§7).
