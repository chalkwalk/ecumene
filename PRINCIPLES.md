# Ecumene -- Principles

> **Draft, 2026-11-02.** Written before any code, from what `fluid_advect` learned
> over its blind rounds. Open to revision until the kick-start is done; after that,
> revised deliberately, not silently.
>
> The principles below are the touchstones for every decision in this project.
> When a proposal conflicts with one of them, the proposal is the thing that has
> to bend.
>
> Read this file before adding a work area to `ROADMAP.md`, before opening a
> section in `DESIGN.md`, and before approving a feature idea.
>
> **Citing principles.** Principles are referenced by number (`PRINCIPLES §N`)
> across `DESIGN.md`, `ROADMAP.md`, `NON-GOALS.md` and source comments, and the
> `NON-GOALS.md` fences as `fence #N`. The numbers are **stable anchors**: do not
> renumber casually. If a renumber is ever unavoidable, sweep every reference in
> the docs **and** in `src/` in the same change.

## North Star

Ecumene makes worlds for space games: gas giants, rocky planets, ocean worlds,
moons and dwarf planets, each grown from a physical description and baked into
the maps a physically based renderer draws a planet with. A world should read as
a real place -- something that formed, and whose weather has settled into its
long-lived pattern -- and it should look right **where a player will see it**: a
lit sphere in a game, from orbit down to a close pass.

You get there from a seed and a description in physical terms -- how big, how
warm, how fast it spins, what it is made of, how old -- steered with controls that
say what they do. What you take away is the maps.

The name is the design. The *ecumene* is the whole known world. Ecumene makes the
worlds of a game's known space, every kind of them, through one pipeline: a new
kind of world is a new description, not a new program (§11).

Ecumene is one of a triad. StarCanopy makes the sky a world is seen against, and
the asteroid generator makes the bodies too small to be round. Ecumene makes the
round worlds, and only those (`fence #6`, `fence #7`); the three meet in shared
conventions and in Ecumene's viewer, not in shared code.

Where two principles are in tension, the North Star is the tie-breaker: the
reading that gives a game a more believable world, sooner, with less to
understand, wins.

## How to use this document

Run a proposal through this gate **before** it reaches `DESIGN.md`. If any answer
is "no" or "well, except...", the proposal bends, not the principle.

1. **Looking** -- Is it judged on a lit sphere in the viewer, at game distances? (§1)
2. **Evidence** -- If it changes the look, what blind comparison or measurement
   says it is better, and how noisy is that? (§2)
3. **Growth** -- Does the feature come from a process, or is it stamped on? (§3)
4. **Physics** -- Is every new parameter physical, with a documented range and
   effect -- or a named, documented choice? (§4)
5. **Settled** -- Would it look like a long-lived state in a still image? (§5)
6. **General** -- Does it work across worlds, not only for the one it was tuned on?
   (§6)
7. **Variety** -- Does it make worlds more different in structure, not only in
   colour? (§7)
8. **Detail** -- Does it hold up close, and does the preview run the same
   pipeline? (§8)
9. **Seed** -- Is the result a function of the world file alone? (§9)
10. **Output** -- Does it survive into the maps, in the shared conventions? (§10)
11. **One pipeline** -- Is it a layer or a description, not a separate generator?
    (§11)
12. **Controls** -- Would a user understand the control it adds? (§12)
13. **Provenance** -- Are references kept out of the tree, fitted only as numbers?
    (§13)
14. **Fences** -- Does it clear the `NON-GOALS.md` catalogue?

---

## 1. A world is judged where it is seen

A planet map is never seen as a map. A player sees a lit sphere: a disc at a
distance, a limb and a terminator on approach, a stretch of surface on a close
pass. Crops of an equirectangular map were hard to judge in `fluid_advect`, and
rated features that vanished or changed character once projected and lit.

**Consequence.** Every review is a render in Ecumene's own physically based
viewer (`DESIGN.md §9`): whole discs at two phases, a close-up, both poles. The
flat map is shown beside them for reference only; it never settles a question.

**Consequence.** Lighting suits the world. Airless worlds are reviewed lit from
the side as well, because craters vanish under a high sun; compare like with like.

**Consequence.** Looking has to be cheap: review sheets, contact sheets of many
worlds and blind rounds are core tools, not polish.

## 2. Judged by eye, blind; measured to explain

There is no correctness bar to compute against. Real planets are tests (§6), and
taste decides the rest.

**Consequence.** A change to the look is decided by a **blind comparison** where
one can be made, with the key opened only after scoring.

**Consequence.** Blind scores on whole worlds are a **noisy signal**: worlds of
different kinds are hard to rate against each other, and the user has said so.
Weigh them lightly, read the notes beside them more closely than the numbers, and
prefer pairwise comparisons of one change to absolute scores of many worlds.

**Consequence.** Metrics explain; they don't decide. RMS contrast, the slope of
the fine-texture spectrum, counts of strong features and the greyscale test (§7)
are instruments, kept while they agree with what is seen. A metric that was
gamed -- a contrast floor that lifts a bland world to a passing number -- is a
symptom to report, not a fix.

**Consequence.** Measure before theorising. In `fluid_advect` the flat white
spots were first blamed on the small ovals; softening them changed nothing, and
the cause was the cirrus layer.

## 3. Grown, not painted

A world's features come from processes, run in the order they happened: crust,
then ancient impacts, then lava flooding the basins, then young craters with
rays, then volcanoes, canyons, dust and ice. Later events erase and bury earlier
ones, so every world has a history you can read.

**Consequence.** No decals and no stamps: a feature is the result of a process,
and it interacts with what is around it. Bumps stamped onto a sphere, as much game
planet code does, are the thing this replaces (`fence #5`).

**Consequence.** Where a feature reads as stuck on -- a hard white shape, a flat
dark patch, a polar cap with a cut edge -- treat it as a missing process, not a
missing blur.

## 4. Physical parameters, with known ranges

A world is described in physical terms: radius, gravity, rotation period,
insolation, age, composition, tidal heating, whether it is tidally locked. Its
look follows from those: jet count from rotation and size, storm size from the
deformation radius, cloud species from temperature, sea level from the water
budget, ring extent from the Roche limit.

**Consequence.** Every parameter in a world file has a documented unit, a range
that real or plausible worlds span, and a statement of what it does to the look.
A parameter without these is not ready to ship.

**Consequence.** Physics is a means. Where a non-physical term gives the better
look, it is used, named for what it does, and documented as a choice, so nobody
later "corrects" it toward physics and loses the look.

**Consequence.** Derived values are computed and reported, never asked for twice:
a user who sets rotation and radius does not also set the jet count.

## 5. Every world is a settled state

Planets don't animate in a game; a baked world is a still image of weather that
lasts. A storm dropped in late, without time to be sheared and wound into its
band, reads as a paint spill -- the note that came back on two `fluid_advect`
gas giants.

**Consequence.** Flow runs long enough after every feature appears for that
feature to settle. Storms, waves and outbreaks are placed early or spun up, then
carried by the flow; nothing is composited in after the flow has stopped.

**Consequence.** What exists must be long-lived on that world: a short-lived
transient is rare, and earns its place by being typical of that kind of world.

## 6. General, not Jupiter

Ecumene makes any world. Jupiter, Saturn, Mars, the Moon, Venus and Pluto are
test cases: a good check that the generator can reach a real world from its
parameters, never the target.

**Consequence.** Facts about real worlds live in their world files
(`worlds/jupiter.world`), never in defaults. A default that only makes sense for
one planet is a bug.

**Consequence.** Every change is checked on random worlds as well as reference
ones. A score against one planet's photographs is a distance from that planet,
not a measure of quality.

## 7. Variety in structure, not only colour

Turned to greyscale and with their curves matched, the first generated gas giants
looked almost the same. Colour is the cheapest kind of variety, and the least
convincing.

**Consequence.** The **greyscale test** is standing practice: a set of random
worlds of one kind, greyscale and contrast-matched, should still be told apart by
structure -- band count and width, storm populations, wave trains, polar style,
crater density, flooding, relief.

**Consequence.** New kinds of world come with the processes that make them look
different, not a new palette over the old ones.

## 8. Honest at every distance

A single map over a whole planet runs out of resolution up close; soft close-ups
were the most common complaint in `fluid_advect`'s last rounds.

**Consequence.** Worlds ship with **detail tiles**: tileable maps per material
(regolith, rock, ice, sand, cloud) that continue the same models below the base
map's texel, blended by a mask and faded with distance (`DESIGN.md §8`), following
the asteroid generator's convention.

**Consequence.** A preview ladder of sizes runs one pipeline: what is approved
small is what is exported large, at more detail, not a different world.

## 9. The world file makes it again

What a user takes away is a set of maps. A world file -- look version, seed,
description, overrides -- is how those maps are made again, and is cheap to keep,
share and diff.

**Consequence.** The same version on the same machine renders a world file to the
same pixels; on another GPU, the same world. Nothing depends on time, machine or
unseeded randomness.

**Consequence.** The look is versioned. Improving a model must not silently change
an existing world; a world file records its look version, and a newer Ecumene
renders that look or says plainly that it cannot.

> **Suspended, 2026-11-22 (user):** while Ecumene has no consumer, improvements may
> change existing worlds and `look` stays 1; no backward compatibility is kept. Same
> world file, same version, same pixels still holds. Restore versioning when a game
> depends on the maps.

## 10. The maps are the product

Ecumene bakes textures in formats and conventions every engine already loads, with
no lighting in them: the game adds its own sun.

**Consequence.** Maps follow one written set of conventions, shared across the
triad with StarCanopy and the asteroid generator: linear data maps, OpenGL (+Y) normals, packed ORM, 16-bit
height with its scale in the metadata, and a metadata file beside them
(`DESIGN.md §7`).

**Consequence.** A game's quirks are an **export profile**, not the model. Ecumene
is not built for any one game: a profile adapts names, layout and the maps a
renderer supports.

**Consequence.** Ecumene always bakes everything, and a profile folds what its
target can't use into what it can: height into normals, clouds over albedo.
A world never loses its relief because a renderer lacks displacement.

**Consequence.** HDR first; 8-bit outputs are derived from it.

## 11. One pipeline for every world

Gas giants, veiled worlds, rocky worlds, ocean worlds and icy dwarfs are one
pipeline of layers -- surface history, water and climate, atmospheric flow, haze,
rings and moons, materials -- with each world using the layers it needs.

**Consequence.** A new kind of world is a **preset**: a starting description and,
if needed, a new process in an existing layer. It is never a second generator
with its own outputs, review path and conventions.

**Consequence.** Layers share their tools: the flow that draws a giant's bands
also draws a rocky world's dust storms and an ocean world's clouds.

## 12. Controls a user can understand

The model underneath has many parameters. A user should not need to understand
them all to make a good world.

**Consequence.** Two levels of control. The **description** is physical and
documented (§4): it is what a world *is*. **Macros** with plain names
("stormier", "older", "wetter") steer the look within what the description
allows, each moving the world in the direction its name says.

**Consequence.** A proposal that adds a control must first fail to be expressed as
a description parameter or a macro.

## 13. Provenance

Everything in the tree is first-party or compatibly licensed, under GPLv3.
Ecumene writes exactly the code it needs, from published methods cited in
`docs/references/SOURCES.md`; it does not port code from other projects, even
compatible ones, where writing it fresh gives a smaller and clearer piece. The
exception is `fluid_advect`, Ecumene's own predecessor: its models move across,
checked against their old output (`DESIGN.md §12`). Photographs and maps
of real planets are references: they may be looked at and measured, and fitted as
numbers with that fitting recorded, but never copied into the tree or the output
(`fence #4`).
