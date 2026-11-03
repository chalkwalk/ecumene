# Map conventions

> **Conventions version 1, accepted 2026-11-02.** How Ecumene writes a world, so a
> game can load it without guessing. Written to be shared across the triad
> (`DESIGN.md §13`): StarCanopy and the asteroid generator write the same kinds of
> maps the same way where their outputs overlap. Every output's `_world.json` names
> the conventions version it follows.

## Files

`NAME_MAP_FACE.EXT`, where:

- `NAME` is the world's name (`name` in its world file, or the file's name)
- `MAP` is `albedo`, `normal`, `height`, `orm`, and where a world has them
  `clouds` and `emission`; later `detail_*`. A ringed world also has
  `NAME_ring.png`, one image (no faces)
- `FACE` is `px`, `nx`, `py`, `ny`, `pz` or `nz`, or `equirect` for the
  equirectangular view
- `EXT` is `png` (always) or `exr` (linear half float, on by default)

Beside them, `NAME_world.json`: generator, conventions version, look version, seed,
name, layout, face size, face order, warp, north, and each map's encoding and scale.

## Axes

- **+Y is north.** The rotation axis; the north pole is where the world turns
  counter-clockwise seen from above.
- **Longitude 0 is at +Z**, and longitude grows eastward, toward +X:
  `longitude = atan2(x, z)`, `latitude = asin(y)`.
- Right-handed.

## Cube faces

Six faces in the order +X, -X, +Y, -Y, +Z, -Z, each oriented as a cube map face in
OpenGL and Vulkan (OpenGL 4.6 specification, table 8.19): load them into a cube map
in that order and sample with the direction from the world's centre. Each face is
stored top row first.

| Face | File | Centre | Top-left corner points toward |
|---|---|---|---|
| +X | `px` | (1, 0, 0) | (1, 1, 1) |
| -X | `nx` | (-1, 0, 0) | (-1, 1, -1) |
| +Y | `py` | (0, 1, 0) | (-1, 1, -1) |
| -Y | `ny` | (0, -1, 0) | (-1, -1, 1) |
| +Z | `pz` | (0, 0, 1) | (-1, 1, 1) |
| -Z | `nz` | (0, 0, -1) | (1, 1, -1) |

**Warp.** Faces are written as plain cube map faces (`"warp": "none"`), which is
what every engine's cube map sampler expects. Inside Ecumene, faces use the
equi-angular warp, so texels are near-equal in size: their areas differ by at most
1.42 over the sphere, where a plain cube map's differ by 5.2. The outputs are
resampled from it. `ecumene bake --warped` writes the internal layout instead
(`"warp": "equi-angular"`): texel coordinate `a` in [-1, 1] lies on the face at
`tan(a * pi / 4)`.

## Equirectangular

Twice as wide as high (4 x 2 face sizes). Columns run from longitude -180 degrees
on the left to +180 on the right, so east is to the right; rows from the north pole
at the top to the south pole at the bottom. Sampled at texel centres. For previews
and for engines that want it; the cube faces are the primary output.

## Maps

| Map | PNG | EXR | Values |
|---|---|---|---|
| `albedo` | 8-bit sRGB RGB | linear RGB | Diffuse reflectance, no lighting or occlusion baked in |
| `normal` | 8-bit RGB, `n * 0.5 + 0.5` | linear XYZ in [-1, 1] | Tangent space, see below |
| `height` | 16-bit grey | linear Y, metres | PNG: `min_m + v / 65535 * (max_m - min_m)`, the range in `_world.json` |
| `orm` | 8-bit linear RGB | linear RGB | R occlusion, G roughness, B metallic |
| `clouds` | 8-bit linear RGBA | linear RGBA | Optional, only where a world has high cloud: RGB its colour (not premultiplied), A its cover, drawn above the surface |
| `emission` | 8-bit sRGB RGB, over `scale` | linear RGB | Optional, only where something glows (lava, hot giants): radiance in units of a white surface lit face-on by the Sun at Earth, so add it to the lit colour as it is. The PNG holds it divided by `scale` in `_world.json`; rock under ~900 K is left out |
| `ring` | 8-bit sRGB RGB, cover in A | 512 x 512, radius across, azimuth down | Optional, a ringed world's: particle albedo in RGB, cover 1 - exp(-tau) in A. Columns run from `inner_r` to `outer_r` planet radii (`_world.json`), rows round the ring from -pi; the ring's own edges, its Roche limit and ice fraction are there too. Every row alike but for arcs and spokes |
| `air_*` | as the surface's maps | as the surface's maps | Optional, a rocky world under air (a veil, or a giant's deck over a sub-Neptune): the air as its own layer, `NAME_air_albedo_FACE` and so on (albedo, normal, orm, and height, clouds, emission where it has them). `_world.json`'s `air` entry gives its `cover`, 1 - the surface's visibility: seen = surface x (1 - cover) + air x cover, the surface's clouds thinned by 1 - cover. `--bake-down` composes it into the surface maps instead and writes no `air_*` |

**Normals** are in a tangent space tied to the globe, not to faces, so they are
the same in every layout: X east, Y north, Z up (out of the surface). This is the
OpenGL (+Y) convention; flip green for DirectX-style engines. At the poles, east is
undefined; within a texel of a pole the normal is written flat. Object-space normals may
become an export option when an engine asks for them.

**Height** is relative to the world's mean radius, in metres, positive outward. An
export profile can fold it into the normal map for engines without height or
displacement (`DESIGN.md §7`).

## Versioning

A change to anything above that a game could notice is a new conventions version,
recorded in `_world.json` and in this file's header.
