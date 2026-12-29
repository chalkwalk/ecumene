# Lakes, rain and dark sand on cold, hazy worlds: design

The user's choice, 2026-12-28: Titan's polar lakes and dark dunes next. Titan is the test, not the target.

## Why

`worlds/veiled/titan.toml` has no methane. Given some, it floods one level's lowest ground anywhere, rains
most at the equator, and has little sand. The real one's lakes are polar and its equator is dark with dunes.

## How

1. **Rain follows the sun where the ground turns slowly.** Turning holds Earth's rain belt within ~10 degrees of
   the equator; a world turning eight times slower gets summer rain at its pole (Faulk, Mitchell and Bordoni
   2017, a moist GCM). Between the two the year's rain goes from the belts' shape to one that falls where each
   season's daily sunlight is strongest. A world's size counts with its spin. A slow, upright world rains at its equator.
2. **A sea too small to join up lies in lakes.** Under a tenth of the world, water passes between basins only by
   air. Each closed basin fills until its lake loses what its catchment and its neighbours' overflow bring; how
   wet the air is, one number, is set so the lakes hold the world's water. It scales the land's rain too: a
   world with little water is dry (`src/rock/pools.*`).
3. **Haze falls out as dark sand**, 3.5 m over the world (Titan's dunes hold 206,000 to 427,000 km3). The winds
   of `sand.*` carry it from dry ground; damp ground holds it.
4. **Methane in the air is weather** however little lies on the ground.
5. **An ice age's ice is no more than the world's water.**

Other ways: put lakes at the poles and dunes at the equator by latitude (stamping, PRINCIPLES 3); or run the
vapour budget (`run_rain_map`) on every world, which has yet to win against today's rain on Earth.

## Checks

- Lakes hold the water given; each balances; a wetter catchment has a bigger lake; a full basin spills to the next.
- Earth's rain is unchanged to the bit.
- Titan, reported and not tuned to: lakes over ~1 % of it, past 50 degrees; dunes over ~13 %, within 30.

Ours, and marked so: the tenth, how strong the sunlight must be to draw the rain, the runoff's curve.

## As built (2026-12-28)

What the first bakes showed, and what was added for it:

- **The lakes avoided the poles.** Their basins are where the terrain's are, and one seed's deepest are at its
  equator. Rain also dissolves ground of organics into closed hollows (`dissolve_hollows`), as Cornet et al. 2015
  propose for Titan: up to 0.3 km deep, by how much a place's ground sheds. Only on worlds with organics and methane.
- **Sunlight dries lakes as well as warmth.** Under thick air a pole is as warm as the equator and half as sunny.
- **The wind was 4.7 m/s, and blew the sand away into the lakes.** A wind can't spend more than sunlight gives it
  (`SUN_WIND_MS`): 1.5 m/s on Titan. No other world here changes but dim or thick-aired ones (the jungle 8.9 to 8.6).
- **Gusts go up to the storm in a thousand hours**, which alone move Titan's sand. Earth's sand cover changes from
  0.0089 to 0.0088 of it, Mars's from 0.0183 to 0.0185.
- **Fallout is plain ground until wind has worked it** (`SandInput::fallout`).
- **Glaciers lay over 72 % of a world with metres of methane**: the climate's heights counted from the floor of its
  deepest pit. They count from the ground's usual level now, where the sea is under a tenth of the world.

| Titan, methane 0.0008 km | lakes | past 50 degrees | dunes | within 30 degrees |
|---|---|---|---|---|
| seed 1 (`titan.toml`), at 128 | 1.3 % | 50 % | 11.7 % | - |
| seed 3, at 128 | 2.4 % | 73 % | 14.7 % | 67 % |
| the real one | ~1 % | nearly all | ~13 % | nearly all |

Left: only half of its own seed's lakes are past 50 degrees; dunes reach the middle latitudes; they are blotches at
this scale, without the lines of real dune fields; the lakes don't favour one pole.
