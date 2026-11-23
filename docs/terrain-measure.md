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
