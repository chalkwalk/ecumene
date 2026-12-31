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
  `clouds` and `emission`, and on a rocky world `detail_mask`. A ringed world also has
  `NAME_ring.png`, one image (no faces); a rocky world also has its detail tiles,
  `NAME_detail_MATERIAL_{albedo,normal}.png` (no faces; see Detail tiles below)
- `FACE` is `px`, `nx`, `py`, `ny`, `pz` or `nz`, or `equirect` for the
  equirectangular view
- `EXT` is `png` (always) or `exr` (linear half float, on by default)

Beside them, `NAME_world.json`: generator, conventions version, look version, seed,
name, layout, face size, face order, warp, north, and each map's encoding and scale;
and the world's description, as the bake used it, whether the file set it or it was derived:

| Entry | Holds |
|---|---|
| `kind` | `rocky`, `giant` or `empty` |
| `body` | radius (km), gravity (m/s^2), age (Gyr), the share of a hydrogen envelope |
| `spin` | the day (sidereal) and solar day in hours (`null`: none), tilt, year in days, `tidally_locked`; for a locked world `star_direction`, always `[1, 0, 0]`: noon stands at **+X** |
| `star` | light received (Earth = 1), temperature, its colour against sunlight's (linear, brightest channel 1) |
| `mean_albedo` | linear RGB over the sphere, the air's layer included; not the separate `clouds` |
| `surface` | a rocky world's mean temperature, day-to-night swing, wind, water; `sea_level_m` in `height`'s datum and the sea's share, where there is a sea |
| `cloud_tops` | a giant's temperature there |
| `atmosphere` | pressure, optical depth, haze's share of it, how much of the surface shows, gas, molar mass, scale height |
| `knobs` | every `rock.*` or `giant.*` value the bake used |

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

![Six maps of one world laid flat](../website/static/img/manual/maps.jpg)

| Map | PNG | EXR | Values |
|---|---|---|---|
| `albedo` | 8-bit sRGB RGB | linear RGB | Diffuse reflectance, no lighting or occlusion baked in |
| `normal` | 8-bit RGB, `n * 0.5 + 0.5`, dithered: a step is 0.45 degrees, so gentler slopes are spread over neighbouring texels (level ground has no grain) | linear XYZ in [-1, 1] | Tangent space, see below |
| `height` | 16-bit grey | linear Y, metres | PNG: `min_m + v / 65535 * (max_m - min_m)`, the range in `_world.json` |
| `orm` | 8-bit linear RGB | linear RGB | R occlusion, G roughness, B metallic |
| `coat` | 8-bit linear RGBA | linear RGBA | Optional, only where something is glossy: a smooth clear layer over the ground, as glTF's `KHR_materials_clearcoat` and `_iridescence` (and SNIS's `u_ExtMap`) hold it. R clear coat (clear ice, lava glass, standing water in rivers and marsh), G the coat's roughness, B iridescence (0 unless `rock.film` is set), A the film's thickness, micrometres. Open sea has none: its surface is its own, in `orm` |
| `clouds` | 8-bit linear RGBA | linear RGBA | Optional, only where a world has high cloud: RGB its colour (not premultiplied), A its cover, drawn above the surface |
| `emission` | 16-bit sRGB RGB, over `scale` (8 bits hold too few steps for a dim glow beside a bright one) | linear RGB | Optional, only where something glows (lava, hot giants): radiance in units of a white surface lit face-on by the Sun at Earth, so add it to the lit colour as it is. The PNG holds it divided by `scale` in `_world.json`; rock under ~900 K is left out. Under air it already holds what the air does to its colour (blue scattered out, one crossing), so dim it by 1 - `cover` like the rest |
| `ring` | 8-bit sRGB RGB, cover in A | 512 x 512, radius across, azimuth down | Optional, a ringed world's: particle albedo in RGB, cover 1 - exp(-tau) in A. Columns run from `inner_r` to `outer_r` planet radii (`_world.json`), rows round the ring from -pi; the ring's own edges, its Roche limit and ice fraction are there too. Every row alike but for arcs and spokes |
| `air_*` | as the surface's maps | as the surface's maps | Optional, a rocky world under air (a veil, or a giant's deck over a sub-Neptune): the air as its own layer, `NAME_air_albedo_FACE` and so on (albedo, normal, orm, and height, clouds, emission where it has them). `_world.json`'s `air` entry gives its `cover`, 1 - the surface's visibility: seen = surface x (1 - cover) + air x cover, the surface's clouds thinned by 1 - cover. `--bake-down` composes it into the surface maps instead and writes no `air_*` |

| `detail_mask` | 8-bit linear RGBA | linear RGBA | Rocky worlds: how much of each texel each detail tile continues, R rock, G soil (regolith, desert sand), B ice and snow, A grass (steppe, savanna, tundra) |
| `detail_mask2` | 8-bit linear RGBA | linear RGBA | Rocky worlds: continuation of `detail_mask`, R forest, G open water, B clearcoat (smooth bare ice, liquid water, lava glass; snowy ice stays 0), A how much of `detail_mask`'s rock lies in beds (sediment, and about half of a mountain belt: the `strata` tile; the rest, broken lava and crystalline rock, the `rock` tile). A shader that ignores A draws all rock as `rock`. The six material channels sum to 1 everywhere except open lava |
| `state` | 8-bit sRGB RGB | sRGB RGB | Optional, only with `--state`, a rocky world whose history ran; for review, not for renderers: RGB the rock's kind (basement 0.55 0.45 0.45, highland 0.85 0.85 0.8, basalt 0.2 0.2 0.25, arc 0.8 0.35 0.15, metamorphic 0.55 0.3 0.6, sedimentary 0.85 0.7 0.4, ice 0.7 0.85 1), times 0.6 + 0.4 exp(-age / 1 Gyr) |

**Detail tiles** carry a world below its base map's texel, for close range
(`DESIGN.md §8`). Each surface material (`rock`, `soil`, `ice`, `grass`, `forest`, `water`),
`strata` (bedded rock) and the `cloud` layer has a tileable `1024 x 1024` tile: `albedo` RGBA, the base colour times `2 x rgb` (0.5 changes
nothing; each tile's mean is 0.5), A the roughness likewise (the cloud tile's RGB is a
density, mean 0.5); `normal` RGB as `n * 0.5 + 0.5`, in the tile's own frame. The tile is
laid over each cube face in layers of 2, 3, 4, 6, 9, 13, 19, 28, 41, 60, 88, 129, 190, 279
and 410 repeats a face edge (x1.47 a step, so no two share a period; `_world.json`'s
`detail_tiles.repeats`), and the two or three
layers whose texels are nearest the pixel are crossfaded, so there is structure at every
range and no one repeat shows. Layers coarser than a quarter of a base texel are left out;
the base map holds there. The blend:

    p = the surface's direction (object space, unit sphere); foot = its change a pixel
    for each layer i:   tp = foot * reps[i] / 2 * 1024     (tile texels a pixel)
                        g[i] = exp(-(log2 tp / 1.3)^2), 0 if reps[i] < 4 * base_size / 1024;
                        the finest stays 1 once magnified
    for each layer:     a = g[i] / max(sum g, 1)
                        P = p * reps[i] / 2, turned by 1.1 + 2.399 i radians and shifted in each plane
                        t = sum over materials 0..5 of mask[m] * triplanar(tile[m], P), plus (1 - sum mask) * 0.5,
                            with mask[rock] times (1 - mask2.a) where strata is used
                        s = g[i]^4 / max(sum g^4, 1)       (strata's own, sharper crossfade: beds averaged
                                                            over several turned layers stop being beds)
                        t += mask[rock] * mask2.a * mix(0.5, triplanar(strata, P), s / a), its slopes by s / a too
                        albedo *= mix(1, 2 * t.rgb, a); roughness *= mix(1, 2 * t.a, a)
                        normal bends by a * the tiles' slopes, laid along the ground
    clouds:             cover -= a * 1.4 * (0.5 - density) * (1 - 0.75 cover), tops bent likewise

Triplanar: the x plane reads (P.y, P.z), y reads (P.x, P.z), z reads (P.x, P.y), weighted by
|normal|^8. SNIS's `--snis` export writes `detail` premultiplied (RGB rock, soil and ice as
shares of A = rock + soil + ice + grass) and `detail2` unpremultiplied RGB (R forest, G water,
B clearcoat); it has no strata yet.

**Normals** are in a tangent space tied to the globe, not to faces, so they are
the same in every layout: X east, Y north, Z up (out of the surface). This is the
OpenGL (+Y) convention; flip green for DirectX-style engines. At the poles, east is
undefined; within a texel of a pole the normal is written flat. Object-space normals may
become an export option when an engine asks for them.

**Height** is relative to the world's mean radius, in metres, positive outward. The
normals are made from it, so an engine without height or displacement loses only the
parallax and the shadows. Those are the engine's to cast: near the terminator a hill's
shadow is many times its height, and normals alone leave the ground there evenly dim.
Marching the height map a few steps toward the star does it (`tools/globe.py`, `sunlit()`);
over seas take the sea's level.

## One file

`ecumene bake WORLD.toml --glb` also writes `NAME.glb`, binary glTF 2.0: the planet as a mesh
with its maps inside, which game engines and viewers open as it is. A sphere of radius 1
(north +Y, longitude 0 toward +Z; the scene's `extras.radius_km` is the true radius), with shells
over it at 1.004 for `clouds` and 1.008 for the air, blended by their cover, and a disc for a ring.
Maps are 8-bit equirectangular PNGs, four faces wide. `coat` becomes `KHR_materials_clearcoat`, a film
`KHR_materials_iridescence`, the glow's `scale` `KHR_materials_emissive_strength`; a viewer that
lacks one ignores it. Heights (the normals hold them) and the detail tiles (glTF has no such thing)
are left out: take those from the loose maps. The air is an even veil: an engine that scatters
light itself should drop that shell and use `_world.json`'s `atmosphere`.

`tools/glb_preview.py` draws a `.glb` in Blender, so a picture shows what a game would get. Run it with
`BLENDER_HIP_DEVICES=CPU`: on the Vega iGPU, whole tiles of layered or glowing worlds come out wrong.

## Export profiles

`ecumene bake WORLD.toml --profile FILE.toml` writes the maps as one target wants
them. Everything above is what is written without one. `profiles/` holds examples.

| Key | Says | Default |
|---|---|---|
| `name` | the profile's name, for `_world.json` | the file's name |
| `files` | a map's file name, without its extension; may hold folders | `{world}_{map}_{face}` |
| `layout` | `faces`, `equirect`, `cross` (4 x 3, +Z in the middle, +Y over it) or `all` | `faces` |
| `faces` | six names, for +X -X +Y -Y +Z -Z | `px nx py ny pz nz` |
| `normal_y` | `up` (OpenGL) or `down` (DirectX) | `up` |
| `exr`, `detail_tiles` | whether to write them | `false` |
| `[maps]` | the maps the target takes: our name = its name | all, by our names |

What the target has no map for is folded into what it has: clouds are laid over the
albedo (and flatten the normals, dull the ORM and hide the glow under them), the air is
composed into the surface (as `--bake-down`), a coat goes partly into the roughness, and heights need nothing, since the normals
are made from them. What can't be folded (a glow with no `emission` map) is listed in
`_world.json`'s `profile.left_out`; `profile.map_names` gives each map's name.

## Versioning

A change to anything above that a game could notice is a new conventions version,
recorded in `_world.json` and in this file's header.
