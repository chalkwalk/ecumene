---
sidebar_position: 1
slug: /intro
---

# Ecumene

**Worlds for space games, grown from physics and baked into maps.**

Ecumene makes planets, moons and dwarf planets: gas giants with settled bands and
storms, cratered and flooded airless worlds, dusty deserts, living worlds, ice shells,
lava worlds. Each grows from a seed and a description in physical terms (size, spin,
warmth, composition, age) and comes out as the maps a physically based renderer draws a
planet with.

![Twelve worlds made by Ecumene, each a lit globe](/img/hero.jpg)

:::note Status
It works, from the command line, and is unfinished. Every kind of world here bakes from
start to finish. It has been used on Linux. On GitHub's Macs it passes the quick tests and
bakes a small world; the Windows program builds and has baked a world under Wine. Nobody has used
either on a machine of their own yet.
What is weak is listed in the
[roadmap](https://github.com/chalkwalk/ecumene/blob/main/ROADMAP.md).
:::

## What you say, and what follows

You describe a world as an astronomer might: this large, this far from that star, this
much water, this old. Ecumene works out the rest and then runs it:

- **The ground**: drifting plates or one still shell, mountains, lava plains, impacts in
  the order they fell, rivers, glaciers and dunes.
- **The climate**: warmth and rain by place, seas and ice, winds, storms, dust; plants
  where it is warm and wet enough, coloured for their star.
- **Giants**: jets, bands and storms from a flow that has been left to settle, coloured by
  what their clouds are made of, with rings where there are rings.

Real planets are world files too. They are how the model is tested, not where its
textures come from: no photograph or map of a real planet is in anything it makes.

## What you get

Colour, normals, height, occlusion, roughness and metal, glow, clouds, air and a clear
coat, as six cube faces and as flat maps, with tiles for close-up detail; or the whole
planet as one `.glb` file. [The maps](./maps.md) describes them, and the
[gallery](./gallery.md) shows worlds with the files that make them again.

**What you make with it is yours.** Ecumene is free software under the GPLv3. That
licence covers the program and its code, not the maps you bake with it: use those in any
game, open or closed.

## Its companions

[StarCanopy](https://canopy.chalkwalkmusic.com) bakes skies: nebulae, the galaxy and its
stars. Together with a generator of asteroids, they make the places of a space game.
Each works alone.
