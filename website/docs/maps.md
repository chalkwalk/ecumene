---
sidebar_position: 4
---

# The maps

`ecumene bake` writes these for each world, as six cube faces (`px nx py ny pz nz`) and one
flat map (`equirect`), in 8- or 16-bit PNG and, unless you say `--no-exr`, OpenEXR.

![Six maps of one world laid flat: colour, normals, height, occlusion with roughness and metal, cloud cover, and where each close-up tile goes](/img/manual/maps.jpg)

| Map | Holds |
|---|---|
| `albedo` | Colour, sRGB, with no light or shadow in it |
| `normal` | Tangent space, green up (OpenGL); a profile can flip it |
| `height` | 16-bit; the range in metres is in `NAME_world.json` |
| `orm` | Occlusion, roughness, metal, in red, green and blue |
| `coat` | Where something is glossy: clear ice, glassy lava, wet ground. Clear coat, its roughness, iridescence, film thickness |
| `emission` | Where something glows: lava, a hot giant's night |
| `clouds` | High cloud, colour and cover, to draw above the ground and turn if you like |
| `air_*` | A thick sky as a layer of its own |
| `ring` | One image, radius across: colour and cover |
| `detail_mask`, `detail_mask2` | Which close-up tile continues each place: rock, soil, ice, grass, forest, water |
| `detail_*` | Those tiles, seamless, for when the camera comes close |

Only the maps a world needs are written: a dry rock has no clouds or glow.

`NAME_world.json` says how each is stored, and holds the world's facts too: radius, gravity,
day, year, temperature, pressure, sea level, the star's colour. A game can read them for
its own use.

Exact encodings, axes and face orientations are in
[docs/conventions.md](https://github.com/chalkwalk/ecumene/blob/main/docs/conventions.md).

## One file

`--glb` also writes the planet as a single glTF 2.0 file: a sphere with its maps, clouds,
air and ring. Height and the close-up tiles have no place in glTF and stay in the loose
maps.

## Sizes

`--size` is the width of a cube face; the flat map is four times as wide. At 512 a planet
about 700 pixels wide on screen shows all its maps hold; use 1024 or 2048 to come closer,
and the detail tiles beyond that.
