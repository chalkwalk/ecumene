---
sidebar_position: 5
---

# In an engine

:::note What has been tried
Blender opens the `.glb`, and Space Nerds in Space's planet lab draws the cube maps. Godot,
Unity and Unreal **have not been tried**. If you load a world into one, please
[say how it went](https://github.com/chalkwalk/ecumene/issues).
:::

Six worlds' `.glb` files opened in Blender, just as they were written:

![Blender's renders of an Earth-like world, a moon, an ice shell, a lava world, a ringed giant and a world of bare iron](/img/manual/blender-glb.jpg)

## The short way: one file

```bash
ecumene bake my_world.toml --size 1024 --glb
```

Import `NAME.glb` as you would any model. Its sphere has a radius of 1, north is +Y, and its
clouds and air are two shells just above the ground.

## The full way: the maps

Use the cube faces on a sphere with a cube map material, or the flat maps on one with
ordinary texture coordinates. A **profile** writes the maps under the names and layout your
engine wants, and folds in what it can't use (clouds onto the colour, for one):

```bash
ecumene bake my_world.toml --profile profiles/albedo-normal.toml
```

`profiles/` holds examples to copy, and
[docs/conventions.md](https://github.com/chalkwalk/ecumene/blob/main/docs/conventions.md)
lists what one can say.

## Three things that make the difference

1. **Let hills cast shadows.** Near the edge of night a hill's shadow is many times its
   height, and a normal map casts none. A few steps through the height map toward the sun is
   enough; `sunlit()` in `tools/globe.py` shows how.
2. **Clouds are a layer.** Draw them a little above the ground, let them shade it, and
   turn them slowly.
3. **The air is yours to scatter.** Colours are the ground's own. If your engine draws an
   atmosphere, take its pressure and scale height from `NAME_world.json` and leave out the
   `.glb`'s air shell.
