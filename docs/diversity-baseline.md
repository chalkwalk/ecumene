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

## After step 2 (2026-11-23)

The physical keys now set every knob a file leaves out (`DESIGN.md §5`). The hand-written
worlds keep their explicit knobs, so they barely move: spread 2.95 (2.95 before), median
nearest-other 0.85. The ones that moved most, by feature distance from their baseline:
Uranus 0.55 (calmer eddies; its activity pinned, as it has almost no internal heat),
desert 0.39 (a derived shield, so its canyon sits beside it), Pluto 0.39 (an icy crust),
Neptune 0.35 (more haze, thinned by its convection). Shown blind in
`ecumene-blind/2026-11-23-step2`.

Twins (`worlds/twins/`, physical keys only) against their hand-written files: Mars 0.18,
Earth 0.24, Moon 0.42, Mercury 0.42, Callisto 0.44, Jupiter 0.84: all under the known
worlds' median nearest-other distance (0.85), so each reads as its own kind of world.
Venus is 4.9 away: a rocky world under thick clear air gets a plain veil, not a cloud
deck; deriving the deck is for step 4.

Seeds of the twins stay inside their kind (spread within a file 0.0 to 0.94, median
novelty 0.36). Variety between worlds is still what the files say: a description only
reaches new worlds once step 3 draws the physical keys themselves.

## Step 3: drawn worlds (2026-11-23)

`tools/sheet.py step3-draw --draw 42`: 42 worlds from `ecumene draw 1..42`, about six a
class. Spread 2.55, median novelty against the 36 known worlds 0.62 (max 1.25). Every
world reads as a place, and a seed now gives a different kind of world, not the same one
rearranged; but in structure the drawn set is still less spread than the hand-written one
(2.95). What holds it back, in grey:
- the six veiled worlds are blank: thick clear air gets a plain veil, not a cloud deck
  (Venus's twin showed the same). A deck from the conditions is step 4's first process.
- the cold giants (methane tops at 50 to 65 K) are nearly blank, as Uranus is: right,
  but alike.
- volcanic moons have lava but no sulfur or calderas, and dusty worlds are all Mars:
  the one-world switches (step 4) are what would set them apart.
Scored in `ecumene-blind/2026-11-23-drawn` (does each read as a place that formed?).

## Step 4: processes from conditions (2026-11-23)

The one-world switches now follow from conditions: a cloud deck under thick clear air,
sulfur and calderas from tides on a dry crust, cracks and chaos in a tidally flexed ice
shell, nitrogen ice and tholins in the cold. The hand-written worlds set these knobs
themselves and don't move (distance 0.00 from step 2). New twins, physical keys plus
their tides: Io 0.80, Europa 1.02, Pluto 1.44, Enceladus 1.56 from their files. Each
reads as its kind (sulfur and calderas, a cracked shell, a tholin band); the distances
are of degree (crack density, colour), Venus's twin now shows a deck (2.95, was 4.9).

Drawn (`step4-draw --draw 42`, the population retuned so a third of veiled worlds are
hazy Titans and icy moons have tides six times in ten): spread 2.44, median novelty
0.70 (max 1.28), against 40 known worlds now (twins included), so not directly comparable
with step 3's 0.62. In grey, four of six veiled worlds now carry a deck's structure,
volcanic moons are Io-like, one icy moon is cracked. Still alike: the cold giants, the
dusty worlds (all Mars), and the volcanic moons with each other. Those are step 5's:
new processes (sand seas, glaciers, methane seas, evaporite flats) by measured gain.
Scored in `ecumene-blind/2026-11-23-step4`.

## Step 5: evaporite flats (2026-11-23)

The first new process, chosen because every drawn dusty world was the same Mars. A dry
world whose air once let water run (the conditions that carve `valleys`) keeps the beds
of its old seas: the level that would hold `rock.salt` × 0.08 km of water over its height
map, crusted with smooth pale salt and fringed with darker mud at the old shore. Mars pins
`salt = 0` (no wide flats seen there).

Drawn (`step5-draw --draw 42`): spread 2.39 (step 4 2.44), median novelty 0.745 (0.70).
The dusty worlds now differ from one another: some have one pale lowland sea bed, some
scattered playas, some none. Novelty rose on drawn_12, 17, 20, 25, 38 and 42 and fell on
16 and 21. A first pass with 0.15 km and a mottled crust (`step5a-draw`) drowned four
dusty worlds in grey that read as cratered moons (median 0.70); the sheet ruled the
shallower, smoother flats.

Tried and reverted: impact history from the seed (largest basin, crater slope, dichotomy;
`step5b-draw`): median novelty fell to 0.67 and the airless worlds still read alike. See
`docs/superpowers/plans/2026-11-23-impact-history.md`. The airless look-alikes differ
mostly in colour and albedo, which the grey-matched measure can't see.
