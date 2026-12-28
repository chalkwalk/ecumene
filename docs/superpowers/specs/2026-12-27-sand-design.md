# Wind and sand: design

The user's choice, 2026-12-27: wind and sand before ice. Approved the same day, and built; what came out differently is at the end.

## Why

Dry worlds are most worlds, and nothing on them moves. Dark sand and bright dust are placed
by noise, height and slope (`rock_surface.comp`, `uDust`), and a wet world's desert is one
even tan. From orbit the wind shows as sand seas in basins, bare swept rock upwind of them,
streaks behind craters, and Mars's dark ring of dunes round its north cap.

## Goals

- Sand is made where dry ground wears, carried by the climate's winds, and lies where they
  drop it. Any world with air and dry ground gets it, by its own air, gravity and winds.
- Every bake size and view shows the same sand.
- Not goals: single dunes in the maps (under a texel; the detail tiles have them), dust
  storms, a changing surface. Not to do: tune until Mars or the Sahara comes out right.

## Approaches

1. **Carry sand on a cube grid (picked).** A sand budget per cell, moved by the winds until
   it settles; the surface reads how much lies there. Sand seas, swept ground and the polar
   ring come from one rule. Costs a new step, a few seconds a world at most.
2. **Place it by rule in the shader** (basins, low wind, dry). Cheap, but it is what we have
   now, better drawn: stamping (PRINCIPLES §3, §5).
3. **Carry it inside the 200 Myr history.** The history's grid and clock are wrong for it: sand
   moves in thousands of years, and a warm past would leave its sand under today's climate.

## How

- **Grid**: a cube of 6 x 128 x 128 (~80 km on Earth) on the CPU, `src/rock/sand.*`, after the climate.
- **Winds near the ground**: the belts the clouds use (`steering_wind`, trades and all), at two
  opposite seasons; on a locked world, in toward noon. Turned aside by relief, weaker in hollows and
  behind walls. Strength from `conditions.cpp`'s typical wind.
- **What moves**: flux rises as the wind's cube past a threshold set by gravity, grain and
  the air's density (Bagnold 1941). Thin air needs strong wind; no air, no sand.
- **Source**: loose ground that is dry and bare: the history's sediment, dry river beds and
  lake floors, freshly worn rock. Dark where the rock is basalt, pale where it is granite;
  organics under a haze like Titan's.
- **What stops it**: plants, wet ground, ice and frost hold it; the sea and lakes swallow it.
- **Out**: how much of each place is under sand, and how swept its rock is.
- **Drawn**: sand takes its own colour, flat normals and its share of the soil's detail tile;
  swept ground shows its rock. Crater streaks, under a cell, stay the shader's, along these same winds.
  It replaces the noise that places Mars's dark sand; bright dust keeps its height rule.

## Checks

- Tests: sand is neither made nor lost but to the sea; it gathers where winds meet, not where
  they part; wet and airless worlds have none; the same at 64 and 128.
- Against measured, reported and not tuned to: sand seas and dune fields cover 7 to 10 million km2 of
  Earth, about 7 % of its land (Lancaster, GSA 2019; the Cambridge chapter "Desert dune systems", ISBN 9781108420884); Mars's dunes 975,000 km2,
  0.7 % of it, 845,000 of that round the north cap (Hayward et al. 2014).
  The test Earth: do the Sahara, Arabia and Australia get theirs?
- Before and after pictures of the Mars twin, the desert, the Earth twin and drawn worlds, then a blind round.

## My calls

The two seasons, the 128 grid, the source's rates and how relief turns the wind are ours,
and will be marked so in the code.

## As built

- The wind's strength over open ground is the one measured thing set: Earth's middling deserts carry
  16 to 31 m2 of sand a year (Fryberger 1978); ours 30. Mars then gets 4, and has ~3 or more (Bridges et al. 2012).
- Steps are solved for their ends. Timed steps ran a tenth of the million years on the fine grid.
- Relief steers sand by its broad shape (100 km). By its every valley, sand piled 150 m deep in threads.
- Relief blocks the wind uphill, and so along itself; it isn't turned aside otherwise.
- Sand lies in fields some 8 m deep with bare ground between, so a little sand is a few dunes, not a thin wash.
- Where there is water the sand is pale whatever the rock: basalt's grains rot, quartz outlives them.
- The bands of dust on dry worlds still follow noise too; how swept the ground is replaces only part of it.

Measured, 2026-12-27: the Mars twin has dunes over 1.6 % of it, a fifth past 60 degrees, not most: no ring
round its cap, whose own cold wind and sand source aren't modelled. The Earth on real plates has them over
0.3 % of the world against ~1.5 to 2: its dry ground is 2.7 % of the world, too little, though 12 % of that is
sand; the Sahara, the Kalahari, Australia and the Gobi have theirs, Arabia next to none.
