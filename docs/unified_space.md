# One continuous space of worlds

> **Draft, 2026-11-02, for review.** How Ecumene's descriptions and layers become one
> space in which every body (Mercury to Jupiter, the Moon to Pluto, and the
> unusual worlds between them) is a point, and nearby points look alike. It
> refines `DESIGN.md §4-6`; once agreed it folds into them.

## The problem

Today there are two separate models and gaps between them:

- **Gas giants** (`src/flow/`): continuous in their own knobs, except that the
  cloud family is picked from temperature with fixed palettes, so a temperature
  sweep jumps colour at 100, 200, 350, 900 and 1400 K.
- **Rocky worlds** (fluid_advect's `rocky_planet.py`, not yet lifted): their own
  description, airless or thin-aired, no seas, no ice convection.
- **Nothing in between**: a world whose surface fades out under a thickening
  haze, a warm ice moon, a sub-Neptune, a lava world.

`DESIGN.md §5` derives a *world class* (surface or cloud tops) and runs that
class's layers. A class is a switch, and a switch is a seam.

## The idea: weights, not classes

1. **Physical keys first.** A world is described by what it is: size, gravity,
   rotation, insolation (or temperature), atmosphere pressure and gas, water and
   ices, internal and tidal heating, age, crater density, volcanism, tectonics.
   The style keys that exist now (`giant.*`, later `rock.*`) stay, as optional
   overrides of what the physics derives, the way `new_planet.py`'s knobs are.
2. **The derivation outputs continuous weights**, never a class:
   - *Surface visibility*: the optical depth of atmosphere and haze, so the
     surface fades smoothly under cloud from Mercury to Mars to Venus.
   - *Materials*: fractions of rock, regolith, lava, ice (by species: water,
     CO2, N2, CH4), liquid water and tholins, from temperature, volatile stock,
     heating and age.
   - *Cloud species*: blended across each condensation boundary over a
     temperature band, so a family blends into the next one rather than
     switching (the giants' seam goes away).
   - *Process rates*: cratering (by age, with small craters screened by a thick
     atmosphere), resurfacing (volcanism, tidal heating, ice convection),
     erosion (only where liquids exist), and flow strength.
3. **Every layer always runs, scaled by its weight.** A weight near zero skips the
   layer for speed and changes nothing visible. The surface history, the flow,
   the veil, water and materials are composed by their weights, so moving a key
   moves the world gradually.

## Paths through the space

Each is a sweep of one or two keys with the rest held, and a check that the
space is continuous along it:

| Path | Keys | From, through, to |
|---|---|---|
| Atmosphere | `composition.atmosphere_bar` 0 to 100 | Mercury, Mars, a dusty world, Venus |
| Cold to hot | `star.insolation` | Pluto, Europa-like ice, Mars, Mercury, a lava world |
| Tidal heating | `body.tidal_heating` | Callisto, Ganymede, Europa, Io |
| Size | `body.radius_km`, mass | rocky, super-Earth, sub-Neptune, Neptune, Jupiter |
| Giant temperature | `star.insolation` for a giant | Uranus, Neptune, Saturn, Jupiter, hot Jupiter |
| Haze | haze production | Titan with a visible surface, Titan, fully veiled |

## How continuity is checked

- `ecumene sweep WORLD KEY FROM TO N` bakes N small previews along a key and lays
  them in a strip (previews are cheap and match the full bake).
- An automatic check: the difference between neighbouring previews, measured at
  large scale, must stay below a bound that scales with the step. A jump means a
  seam to find.
- **Anchors**: every solar-system body gets a world file with physical numbers
  only, and the derivation must reproduce its look (as `new_planet.py` did for
  Jupiter). The space is continuous *and* passes through the real worlds.

## Order of work

1. The derivation as weights, and `ecumene sweep`, on the giants first: cloud
   families blended, the temperature seam measured before and after. Small and
   visible.
2. Rocky worlds on the GPU (the lift of `rocky_planet.py`), written against the
   weights: craters, lava, rays, shields, rifts, dust, caps, tidal resurfacing.
3. Surface under atmosphere: the rocky surface and the flow composed by surface
   visibility (Mars, Venus and Titan become one path).
4. Ices: crack networks and chaos (Europa), nitrogen-ice convection and tholins
   (Pluto).
5. Water and climate (Earth-like), then erosion (`ROADMAP.md`).
6. The bridges: sub-Neptunes, lava worlds, hot giants.

## Decided (2026-11-02)

- **Physical keys first**, with style keys as optional overrides.
- **Every threshold blends** over a physically sensible band: no seams anywhere.
- **First step**: the derivation as weights and `ecumene sweep` on the giants,
  with the cloud-family seam measured and then removed.

## Done so far

- **Giants** (2026-11-02, 01bf4ec): cloud families blend over +-10% in
  temperature, jets are fractional, the equator's sign blends; no seam along
  any continuous `giant.*` key (test_giant). `ecumene sweep` bakes a key's
  path and bakes a large step's midpoint again: a seam is a step one half of
  which still holds over 85% of the change.
- **Rocky worlds** (1f15e49, 1f2f262): rocky_planet.py on the GPU, `rock.*`
  keys (style keys); the physical keys (`star.*`, `composition.*`,
  `body.*`) drive temperature, climate, heat and veils over them.
- **Surface visibility** (0a81315): `composition.atmosphere_bar` and
  `composition.haze` give the air's optical depth tau = bar x (0.1 + haze);
  the surface is seen by exp(-2 tau) and the rest is the deck: the flow's
  cloud tops if the world has `giant.*` keys, otherwise a plain veil, blue
  for clear gas, orange for haze. A deck is not baked while more than 99% of
  the surface shows. Mars to Venus at 0.006 to 100 bar sweeps with no seam;
  `worlds/veiled/` holds Venus and Titan with their surfaces underneath.
- **Ices** (ee75045): Pluto's nitrogen sheet (a priority flood into the
  deepest basin, convection cells) and tholins.
- **Water and climate** (6c16138, 4afe340, b379808): `composition.water`
  fills a sea by volume; moisture from the sea around and upwind, rain belts
  placed by a Hadley edge that follows `body.rotation_hours` and
  `star.insolation`, rain shadows, biomes by temperature and rain, sea ice;
  `rock.erosion` cuts rivers and valleys down a drainage tree. Water 0 to
  6 km sweeps with no seam; seas boil away from ~340 to ~380 K mean.
- **Heat** (45e08c4): an `emission` map; rock darkens from ~500 K and melts
  into a glowing lava crust from ~1150 K (`rock.albedo` is the unheated
  ground's, so the darkening stays: 0c49140); a giant's temperature comes from
  `star.insolation` when not stated, and a hot giant glows. Insolation 1 to
  3000x on Mercury sweeps with no seam.
- **Size** (647dd0e): a world keeps a hydrogen envelope from ~1.5 to ~2.3
  Earth radii (smoothly); the surface is seen through 1 - e of it and the
  world's shape blends to its cloud deck's, so a rocky world past ~2.3 Earth
  radii is the giant with the same keys (tested exactly). A world with no
  `rock.*` or `giant.*` keys that large is a giant. Mars's radius 7000 to
  17000 km sweeps with no seam.
- **Temperature** (0999d11, 56c64b3): the shipped worlds carry their real
  `star.insolation`, and the air warms the surface by a greenhouse,
  T = 255 S^1/4 (1 + 0.75 tau_ir)^1/4 with tau_ir growing as bar^0.9,
  calibrated to Earth's 288 K at 1 bar (Venus ~745 K, Titan 97 K, Mars
  207 K). An Earth-like world freezes under thin air and boils under thick;
  0.01 to 10 bar sweeps with no seam.
- **The formulas in one place** (e0fc248): `src/core/derive.cpp` holds every
  shared physical formula, and `ecumene derive WORLD.toml` prints what they
  give for a world.
- **Rings** (fce0c5e): rings.py lifted byte for byte; `giant.rings = 1`
  writes `NAME_ring.png` with its radii. The ring's extent (the Roche
  limit) and ice follow the planet's density and temperature smoothly; a
  ring fades out from 1200 to 1400 K, where rings.py drops it at 1300.
