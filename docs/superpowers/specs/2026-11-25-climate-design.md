# A climate that drives the surface: design

*2026-11-25. Implements `DESIGN.md §6.2`'s climate (an energy-balance model by
latitude) and the roadmap's "Wet worlds" items for ice, sea level and biomes.
Approach chosen with the user: B, a seasonal energy-balance model by latitude; a
2-D weather model (C) may follow later.*

## Intent

A parameter study (`out/scenarios-mounty/`, sweeps in `out/sweeps-mounty/`) showed
that the climate keys barely change a rocky world:
- an Earth at 0.8 and at 1.4 times Earth's sunlight (272 K and 313 K mean) has
  the same forests, deserts and sea; only the cold one grows polar caps, with
  blurred edges;
- an Earth tilted 98° looks like Earth;
- the clouds, and their hurricanes, are the same on every variant.

The user: "I want to be sure that parameters we talked about have a tangible
effect on the resulting planet." "Cold and hot earth all have the same foliage
and desert distribution. I guess we need those elements to be driven by the
climate too." And on life: "on a planet that is cold, the flora and fauna would
evolve to match ... imagine what life looks like at a planet with a median
temperature of 50C vs 20C vs -10C vs -40C (and if anything might exist beyond
those ranges, with and without water)." On the hurricane: "very wispy vs the main
cloud cover: is that a hurricane and is it accurate?"

Success: on lit globes (not maps, `PRINCIPLES §1`), sunlight, tilt, day length
and air visibly change a wet world's ice, sea, vegetation, deserts and clouds,
in the directions physics says, and Earth's twin stays Earth.

## Goals

1. **A seasonal energy-balance model (EBM) by latitude**, run on the CPU before
   the surface maps: temperature by latitude and time of year from the
   insolation, tilt, day length, air, and the world's own land and sea.
2. **Ice from it**: sea ice and land ice sheets where the model's ice spreads,
   with the ice-albedo feedback inside the model (a cold enough world can tip
   into a snowball, a warm one lose its caps). Sheet edges follow the terrain
   (higher ground holds ice; the existing lapse rate) rather than a latitude band.
3. **Sea level from the water budget with ice**: water locked in ice sheets
   lowers the sea.
4. **Rain against evaporation**: rain by latitude from the circulation, scaled
   with temperature; evaporative demand rising steeply with temperature; the
   wetness biomes read is their ratio. A hotter world dries, its subtropical
   deserts widen poleward; a colder one is drier in absolute rain but wetter
   in ratio.
5. **Life adapted to its world**: vegetation's thresholds move with the
   world's climate, inside the range where its water is liquid; its form and
   colour change with the regime (below).
6. **Clouds and storms from the climate**: cloud cover follows the model's rain
   and humidity; tropical cyclones only over sea warm enough, at real sizes with
   a dense core and a small eye; extratropical storms as comma clouds in the
   storm tracks.
7. **The day–night swing** (`Conditions::daily_swing_k`) enters: a long day
   gives hot days and freezing nights, which limit plants and spread frost.

## Non-goals

- Winds and moisture carried around the sphere (that is the 2-D model, C).
- Tidally locked worlds: their radial day-to-night climate in `rock_surface.comp`
  stays as it is (a zonal model cannot describe it).
- Airless and dry worlds: their look is unchanged this stage (the model runs
  where `climate_weight` > 0).
- Life in other solvents (methane, ammonia): none by default; a later skew key
  if wanted.
- Impacts and air (screening of small impactors): the impact-flux stage.
- Iron and water lost: the composition stage after the impact stage.

## Anti-goals

- Earth's twin drifting from Earth: its ice edge, desert belts and forests stay
  where they are now or move toward the real ones.
- Stamps: no feature placed without a process deciding where (`PRINCIPLES §3`).
- Tuning to Earth (`PRINCIPLES §6`): the model takes only physical inputs; drawn
  worlds are checked alongside.

## Constraints

- Physics first: published models with their sources noted (North, Cahalan and
  Coakley 1981 for the diffusive EBM; Ward 1974 for insolation by tilt;
  Clausius–Clapeyron for humidity; Held and Soden 2006 for rain's ~2%/K and
  "wet gets wetter"; Lu, Vecchi and Reichler 2007 for Hadley widening; Emanuel
  for the 26.5 °C cyclone threshold; Whittaker/Holdridge for biomes).
- Every new world key in `src/core/params.cpp` with unit, range and effect.
- Earth's 512 bake stays within 60 s; the model itself well under a second.
- Builds at -j4; deterministic for a seed.

## Approaches

- **A, shader rework**: rain against evaporation and temperature-scaled rain in
  `rock_surface.comp` alone. Cheap, but tilt still only stretches one latitude
  curve: no ice-albedo feedback, no equatorial ice on a sideways world, no
  seasons worth the name.
- **B, a seasonal EBM by latitude (chosen)**: what `DESIGN.md §6.2` names; makes
  every climate key count, gives seasons and tipping points, cheap on the CPU.
- **C, a 2-D weather model on the sphere**: moisture carried by winds; far
  bigger; little gain at globe scale over B. The user may move to it later.

## The design

### The model

- Latitude bands (about 90) × time steps through the year (about 48 a year),
  stepped to a repeating seasonal cycle.
- Sunlight: the daily mean by latitude and day of the year for the tilt.
- Each band has a heat capacity from its share of sea (a mixed layer) and land,
  taken from the history's height and sea level, so continents swing more
  than oceans. Run once on that sea level, the sea lowered for the land ice it
  makes, then run again on the new coasts; two passes, no further iteration
  *(my call)*.
- Outgoing heat linear in temperature (A + BT). B is Earth's measured
  sensitivity, ~2.1 W m⁻² K⁻¹ (North, Cahalan and Coakley 1981). A comes from
  the greenhouse once, at a reference albedo: it is set so a world with that
  albedo would have `mean_surface_k`'s temperature for its air. Ice and clouds
  then move the mean away from it, so a world can cool into a snowball or warm
  out of its caps; `mean_surface_k` becomes a check on Earth's twin, not a pin
  *(my call)*.
- Heat carried poleward by diffusion whose strength grows with the air's mass
  and with a slower spin (the Hadley cell's reach; the same `hadley_edge_deg`
  scaling), so Venus-thick air evens the latitudes and a thin one does not.
- Albedo by band from ice (sea ice and snow), land and sea, and the clouds'
  share (from the rain, below), so ice feeds back.
- Started warm and stepped to a steady cycle: a world tips into a snowball
  only if it must.
- Rain by band: today's circulation curve in `rock_surface.comp` (rising air
  at the equator, dry highs near the Hadley edge, storm tracks near 1.6 times
  it), moved to the model, its belts widened with warming. Its total is the
  smaller of two limits: the energy the surface can spend evaporating (~2%/K
  near Earth's temperature, Held and Soden 2006) and the water the air can hold
  (Clausius–Clapeyron, ~7%/K), so a cold world is very dry. Warming sharpens the
  pattern ("wet gets wetter, dry gets drier"): the rising air's rain grows, the
  sinking air's falls *(my call; the user, 2026-11-25: "a hot earth might have
  ... very wet tropics and very dry elsewhere? cold earth has basically no
  precipitation so water is almost exclusively ice in a desert")*.
- Out: temperature by band and season (mean, warmest, coldest), ice share, rain,
  evaporative demand, sea temperature.

### Into the surface

- `rock_surface.comp`'s `temperature()` reads the model's table (a small buffer
  by latitude and season) in place of its fixed curve; lapse with height,
  `climate[]`'s coast terms and the noise stay.
- Snow and ice: from the model's ice share and the local temperature, so the
  sheet's edge follows height and coasts.
- Wetness = rain × the local moisture (`rock_moisture.comp`, unchanged) ÷
  evaporative demand.
- Land ice where snow outlasts the melt through the year (from the model's
  seasonal temperatures and snowfall), not wherever the mean is below a
  threshold. A sheet's thickness follows a plastic ice sheet's profile,
  h ≈ √(2 τ₀ L / (ρ g)) for its half-width L (Nye 1951; τ₀ ~100 kPa), so wide
  sheets are kilometres thick and gravity matters.
- Sea level: `level_holding` of the water minus the water in land ice. A cold
  world locks much of its water in sheets and its sea falls; a hot one has none
  locked and its sea rises. The land between cold sheets is cold desert (bare,
  frost), as dry as its rain says.
- A sea's own water does not boil off with warming in this stage: the air holds
  little of it. Past a moist greenhouse (~340 K mean, Kasting 1988) a world loses
  water to space over time; that is the composition stage's `history.water_lost`,
  not this one.

### Life

Life tunes to its world, inside the range where water is liquid at least part of
the year: between about −20 °C (brines) and the world's own boiling point
(`derive`'s "water boils at"). Outside that range: bare ground. Inside it, the
vegetation's thresholds are measured from the world's own mean temperature, so a
cold world is not all tundra and a hot one not all scorched; its form follows the
regime (chosen by the user, 2026-11-25):

| world's mean | life |
|---|---|
| hotter than ~40 °C | sparse, low, waxy and pale (reflecting heat), green-grey to silvery, tinted by the star's pigment |
| ~0–40 °C | as now: grass, forest, rain forest by wetness |
| ~−20–0 °C | low and dark (absorbing heat): moss and lichen mats, dark green to black-brown, mostly in the warm season's lowlands |
| colder than −20 °C | only crusts in the warmest places (equatorial lowlands, near volcanoes): dark patches, no forests |
| no liquid water | none |

### Clouds and storms

- Cloud share from the model's rain by band and humidity (more on a warm wet
  world, thin and dry on a cold one).
- Tropical cyclones where the sea is above ~26.5 °C, at 5–20° latitude, cloud
  radius ~300–600 km, a dense central overcast, rain bands, an eye of 15–30 km
  radius; count from the warm sea's area.
- Extratropical storms in the storm tracks: comma clouds, no eye.

### Tests

- Earth twin: equator ~300 K, poles ~250 K annual mean; sea ice edge at about
  60–70°; seasonal swing at 45° larger over land than sea; sea level within a
  few metres of today's.
- Monotone and seamless sweeps (`ecumene sweep`) of insolation, tilt and day
  length on Earth's twin: ice grows as sunlight falls; desert share grows as it
  rises; tilt past ~55° moves ice toward the equator; no step jumps.
- A cold enough Earth tips to a snowball; a warm one has no ice.
- Life: none where no liquid water is possible; plants on a −10 °C world.
- Cyclones: none on the cold Earth; none at 45° latitude; eye radius under
  40 km at any bake size.
- Budget: Earth 512 ≤ 60 s.
- A blind round of before/after globes (cold, Earth, hot, sideways, long day,
  a drawn wet world) and a browse set of the life regimes.

## Left to the builder

The number of bands and steps, the mixed layer's depth, diffusion constants,
the ice thickness law, the exact colours (inside the table's intent), and how the
table is laid out for the shader.
