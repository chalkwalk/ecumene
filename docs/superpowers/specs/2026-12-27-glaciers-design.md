# Ice shaping the ground: design

The user, 2026-12-27: "go ahead with dunes and glaciers", after the sand design.

## Why

Cold coasts and high ranges on Earth are the work of ice: fjords, broad troughs, and the thousands of
lakes where ice sheets lay. Ours are cut by rivers alone, right to the pole.

## Approaches

1. **One pass at the end of the history (picked).** Ice is routed down the finished land as water is; what
   it carries sets its width, thickness and speed, and its speed what it wears. The ice ages are the last
   2.6 Myr of 200, so last is where they belong, and rivers have had no time to undo them.
2. Ice in every step of the ice ages, trading with the rivers. Truer to 100,000-year cycles, but the steps
   are 670,000 years: it would pretend to detail it doesn't have, at several times the cost.
3. A full ice flow model (shallow ice). Days of computing at the bake's sizes.

## How (`src/rock/glacier.*`)

- **Where**: the climate model's ice age (`ICE_AGE_COOLING_K`) gives each latitude the height where a
  year's snow outlasts its melt. Above it ice gathers, at most as fast as it snows; below, it melts.
- **Flow**: gathered down `route`'s tree, less the melt, until it is gone or afloat.
- **Size**: width 2.4 km x (flux in km3 a year)^0.25, a fifth as thick. That puts Aletsch's ~0.1 km3 a year in
  1.3 km by 270 m at 270 m a year, and Jakobshavn's ~30 in 5.6 by 1.1 km at 4.8 km a year (ours, between the two).
- **Wear**: 1e-4 x speed^0.65, m a year (Cook et al. 2020, 38 glaciers), for the third of the ice ages
  that ice stood at its full reach (ours), slowing as the trough nears twice its ice's depth. Ice frozen to its bed
  doesn't slide, so it wears nothing: a snowball's land stays as it was.
- **Laid down**: what it dug drops where the ice melts, in step with the melt; at sea it is gone.
- **Lakes**: hollows the ice dug, over the sea's level and wet enough, hold water up to their spill.
- A trough narrower than a texel lowers it by its share.

## Checks

- Tests: rock dug is laid down or gone to sea; none dug on a warm world or under frozen beds; troughs reach
  below the sea at cold coasts; no trough deeper than twice its ice; land below the snow's reach untouched.
- The Earth twin and the Earth on real plates before and after, from the north; how much of the land is
  lakes, against Earth's (~2 to 3 %, mostly where ice lay); then pictures.

## As built, 2026-12-27

- What ice drops spreads over some 80 km, and its meltwater carries 70 % off to the sea (both ours). Dropped where
  each glacier ran, it stood in walls 2.5 km high.
- Ice between walls about its own height cuts a trough; over lower ground it is a sheet, and scours broadly,
  soft rock deeper. Without that, troughs ran below the sea right across the plains.
- Lakes and gulfs inside a continent are drawn open over the year: they thaw each summer.

Measured: in its ice age the Earth on real plates has ice over 34 % of its land, and loses 140 m
under it on average; the Earth twin, with little land in the cold, 10 %. Lakes above the sea's level
cover far less than Earth's 2 to 3 % of land: most of Earth's are smaller than a texel (~20 km here),
and the biggest hollows lie below the sea's level and are drawn as gulfs.

Left: an inland sea at the foot of the Himalaya on the Earth of real plates, too big; the drift isn't
drawn as ground of its own; no worn valleys on worlds the climate model doesn't run (locked ones).

Found on cool worlds with thin seas, after the Earths looked right:

- An ice age's full push froze them over, and a frozen bed digs nothing. An ice age now goes only as deep as
  leaves a world its seas, if it has them today (`ice_age_climate`).
- Where the ice held all the water there was no sea for the glaciers to end in, and all their drift piled into
  one peak 120 km and more high. They now end where the sea stands without that ice.
