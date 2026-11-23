# Diversity baseline

2026-11-22, before any of steps 2 to 5 of
`docs/superpowers/specs/2026-11-22-random-world-diversity-design.md`. Made with
`tools/sheet.py` at bake size 128; rerun these two commands after each step and
compare:

    tools/sheet.py baseline-known worlds/rocky/*.toml worlds/giants/*.toml worlds/veiled/*.toml worlds/catalogue/*.toml
    tools/sheet.py baseline-seeds worlds/rocky/moon.toml worlds/rocky/mars.toml worlds/rocky/earth.toml worlds/giants/jupiter.toml --seeds 6

The sheets are in `out/sheets/baseline-*/` and the blindweb browse set `ecumene`
(`diversity/`). Numbers are distances in z-scored feature space (contrast, spectrum
slope, edges, banding, blobs), measured on the surface: each globe lit from the viewer
with the sphere's shading divided out, grey and contrast-matched. Metrics explain,
eyes decide (`PRINCIPLES §2`).

## Numbers

| | spread | novelty, median |
|---|---|---|
| the 29 known worlds | 2.95 | 0.86 (each to its nearest other) |
| 24 seed variants of 4 worlds | 2.66 | 0.67 (to the 25 other known worlds) |

Normalised together, the known worlds spread 3.06 and the seed variants 2.68. Within
one file the six seeds spread far less than the known worlds do:

| file | spread of its 6 seeds | median novelty |
|---|---|---|
| moon | 0.46 | 0.49 |
| mars | 0.66 | 0.68 |
| earth | 0.90 | 0.63 |
| jupiter | 0.85 | 1.11 |

The seed variants' spread over the sheet is almost all between the four files, not
between seeds: a seed moves the features about inside one world's kind. (Jupiter's
seeds score high novelty because its own file is left out of the known set and the
nearest other giant is about one unit off; that is distance between files too.)

## What reads alike in grey

- Seeds of one file are the same world rearranged: moon seeds are craters and a few
  dark maria, Mars seeds two tones of blotch, Earth seeds clouds over two tones of land
  and sea, Jupiter seeds latitude bands with a spot or none.
- Earth, ocean, jungle and ringed_ocean are one picture in grey (nearest distances
  0.41 to 0.43): white cloud over mid-grey, the cloud doing all the work.
- Moon, Ceres, Callisto and Mercury are one family (0.47 to 0.86): craters on a
  quiet ground, told apart mostly by maria and rays.
- The two Venus files (giants/ and veiled/) are the same deck (0.08), as intended:
  the veiled file only adds the hidden surface.
- Veiled Titan is flat (a haze with no structure seen) and so the most novel by
  default; that is a blank, not novelty.
- Already apart: Europa and Enceladus (lineae), Pluto (one bright basin), Io (dark
  paterae), the snowball's broken cloud, and the giants' banding.

So today variety lives in hand-written files. A seed gives a new map of the same
world, not a new world: the case for steps 2 to 4.
