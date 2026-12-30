# The terrain measure

`tools/terrain.py` measures a height map's structure, the same way for a bake and for
real elevation data. It explains the terrain; the user's blind rounds judge it
(`PRINCIPLES §2`). The design: `docs/superpowers/specs/2026-11-23-worlds-with-history-design.md`.

Every map is measured at 1024 × 512 (equirectangular), the history grid's resolution at the
equator. The numbers move with resolution: the reference's `tau` is 0.71 at 1024 and 1.04
at 512. Bakes are area-averaged down to that width.

| Measure | What it is | Separates |
|---|---|---|
| `tau` | flow accumulation, `P(A > a) ~ a^-tau`, `a` from 10 to 1000 texels | large basins against only small ones; *not* rivers against noise at this resolution |
| `concavity` | Flint's law, `S ~ A^-θ` on channels | rivers (0.26 to 0.31) against noise (0.03) |
| `rough` | slope of the mean `|Δh|` against the lag (km), lags of 1 to 64 texels | smooth (about 1) against rough |
| `skew` | skewness of land heights | carved and filled (2.6 to 2.8) against noise (0.7) |
| `drainage` | share of land draining over 100 texels | |
| `flat` | share of land under 0.1 × the median sloping gradient | sediment plains (0.04 to 0.06) against noise (0.01) |

## The reference and the control

ETOPO 2022 (`docs/references/SOURCES.md`), at 5 arc-minutes and then 1024 wide. Land
is above 0 m. `--max-lat 60` leaves out the ice sheets, which no river shaped. The control
is a pit-filled fBm (Hurst 0.7, its top third as land): it shows which numbers tell
noise from rivers.

| Map | tau | concavity | rough | skew | drainage | flat |
|---|---|---|---|---|---|---|
| ETOPO 2022 | 0.712 | 0.258 | 0.464 | 2.578 | 0.036 | 0.062 |
| ETOPO 2022, within 60° | 0.720 | 0.309 | 0.480 | 2.849 | 0.038 | 0.041 |
| fBm control | 0.647 | 0.033 | 0.631 | 0.702 | 0.044 | 0.011 |

## Before evolving terrain (2026-11-23)

Bakes at 512 (about 25 s each), measured at 1024.

| World | tau | concavity | rough | skew | drainage | flat |
|---|---|---|---|---|---|---|
| `rocky/earth` | 1.171 | 0.191 | 0.365 | 1.177 | 0.017 | 0.019 |
| `twins/earth_twin` | 1.058 | 0.226 | 0.374 | 1.152 | 0.019 | 0.017 |
| `catalogue/desert` | 0.668 | 0.095 | 0.686 | 1.512 | 0.079 | 0.020 |
| `catalogue/ocean` | (one small island) | | | | | |
| drawn 13 | 0.684 | 0.158 | 0.624 | 0.477 | 0.080 | 0.243 |
| drawn 34 | 0.836 | 0.361 | 0.706 | 5.152 | 0.042 | 0.006 |
| drawn 39 | 0.815 | 0.044 | 0.524 | 4.370 | 0.024 | 0.022 |
| drawn 1, 18 | (no land) | | | | | |

**What this says:**
- Earth's rivers already have a concavity, from the six erosion passes.
- It has too few large basins: `tau` 1.1 to 1.2 against 0.71, and half the drainage.
- It has a third of the sediment plains (`flat`) and half the skew.
- The desert and drawn 39 sit near the noise control on concavity.

## After evolving terrain (2026-11-23)

The history (`src/rock/history.cpp`): plates and belts, rivers with deposition, lakes,
hillslopes, isostasy, 200 Myr on a 256 grid, cascaded to the output. Bakes at 512, measured
at 1024.

| World | tau | concavity | rough | skew | drainage | flat |
|---|---|---|---|---|---|---|
| `rocky/earth` | 0.766 | 0.381 | 0.445 | 4.774 | 0.029 | 0.042 |
| `twins/earth_twin` | 0.774 | 0.440 | 0.451 | 4.542 | 0.029 | 0.047 |
| `catalogue/desert` | 0.737 | 0.078 | 0.621 | 2.209 | 0.087 | 0.032 |
| drawn 13 | 0.822 | 0.003 | 0.613 | 1.199 | 0.125 | 0.224 |
| drawn 34 | 0.882 | 0.046 | 0.727 | 5.038 | 0.041 | 0.006 |
| drawn 39 | 0.879 | 0.126 | 0.582 | 2.737 | 0.023 | 0.027 |

**What this says:**
- The Earth-like worlds now sit near the reference on `tau`, `rough`, `drainage` and
  `flat`; their sediment plains came from loads sinking (isostasy), not from more deposition.
- Their rivers are more concave than ETOPO's (0.38 to 0.44 against 0.26 to 0.31).
- The desert and drawn 34 are too dry for the history to run; they are unchanged.
- Drawn 13, a plate world with a shallow sea, fills its dry ocean basins flat.
- Earth is one reference for what grown terrain looks like, not a target: worlds should
  differ (`PRINCIPLES §6`).
- Seen close up, valleys still run along the grid's axes (steepest descent on a square
  grid): the next thing to fix.

## After finer relief, and rivers kept in grade (2026-12-30)

Land was too smooth at 20 to 40 km, so the finer levels were given ranges and longer
valleys (`DESIGN.md`, 6.1). Measured 2048 wide, at the bakes' own texels: 1024 averages
away valleys a texel or two wide.

| Map | tau | concavity | rough | flat |
|---|---|---|---|---|
| ETOPO 2022 | 0.627 | 0.380 | 0.472 | 0.070 |
| ETOPO 2022, within 60 degrees | 0.625 | 0.337 | 0.476 | 0.054 |
| `twins/earth_twin` before | 0.587 | 0.299 | 0.608 | 0.009 |
| finer relief, means put back at the end | 0.722 | 0.046 | 0.488 | 0.034 |
| finer relief, means held as it runs | 0.709 | 0.375 | 0.491 | 0.024 |

**What this says:**
- `rough` is Earth's now; `flat` is nearer, still half of Earth's.
- Means put back at a stroke bent the largest rivers out of grade: slopes of 1.81, 0.72
  and 1.48 m/km in the largest of three worlds, 0.24, 0.24 and 0.73 with them held as the
  history runs. Smaller rivers were in grade both ways, and so were the bare histories of
  `test_landscape`: no test catches this, only this measure on whole bakes.
- `concavity` weighs every bin of area alike, and the last may hold a dozen texels: weighed
  by their number, the three Earth twin rows read 0.351, 0.273 and 0.392, ETOPO 0.329.
