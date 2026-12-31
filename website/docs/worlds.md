---
sidebar_position: 3
---

# Making a world

A world is a small text file. This is a whole one:

```toml
look = 1                  # the version of Ecumene's look it was made with
preset = "rocky.temperate"
seed = 7
name = "haven"

[body]
radius_km = 5800
obliquity_deg = 35        # strong seasons

[star]
insolation = 0.9          # a little less light than Earth gets
spectral_type = "K4"      # an orange star: russet plants

[composition]
water = 1.8               # kilometres, spread evenly; Earth has 2.7
```

![The world this file makes: brown and russet land, a long range under ice, seas and thin cloud](/img/manual/haven.jpg)

Leave a key out and Ecumene works it out from the others, or draws it from the seed.

## Three ways to start

- **From a seed**: `ecumene draw SEED -o FILE` draws a world nobody described.
- **From a preset**: `ecumene presets` lists them, from `rocky.airless` to `giant.hot`.
  Name one in your file, or write it out in full with `ecumene presets rocky.dusty`.
- **From a world like yours**: `worlds/` holds real bodies and invented ones, and the
  [gallery](./gallery.md) has the file for each picture.

## The keys that matter most

| Key | What it does |
|---|---|
| `seed` | Another world of the same description. `seeds.terrain`, `seeds.craters` and `seeds.weather` change one part and keep the rest. |
| `body.radius_km`, `body.density` | Size and weight: how tall mountains stand, how much air it holds, whether it is a giant. |
| `body.rotation_hours`, `body.obliquity_deg` | The day and the tilt: bands, storms and seasons. |
| `body.tidally_locked` | One face always to the star. |
| `body.age_gyr` | Older: more craters, softer hills, less lava. |
| `body.season` | The time of year shown. |
| `star.insolation` | Warmth. Ice, seas, deserts, steam and molten rock follow. |
| `composition.water`, `composition.atmosphere_bar` | Seas and air. |
| `body.ring` | A ring, and how dense. |

[Every key](https://github.com/chalkwalk/ecumene/blob/main/docs/parameters.md) is listed
with its unit, range and effect; `ecumene params` prints the same. Beyond these there are
`rock.*` and `giant.*` keys, which set directly what would otherwise be worked out.

## What a key does

The same world given less sunlight, and more. Nothing else in its file changes:

![Four globes of one world: frozen over, two with land and sea, and one hidden in blue and white steam](/img/manual/light.jpg)

Too little, and it freezes from pole to pole; too much, and its seas boil into a sky of steam.

And the same description from other seeds:

![Three globes from three seeds: two with different continents, and one frozen over](/img/manual/seeds.jpg)

A seed fills in what the file leaves out, not only the shape of the land. Here that includes
the day: seed 9 drew one of 13 hours, which leaves the poles colder, and this world is near
enough to the edge that ice took all of it. `ecumene derive` would have shown a mean of 238 K.
Set `body.rotation_hours` to hold the day still.

## Before you bake

- `ecumene check FILE` says what is wrong or doubtful in a file.
- `ecumene derive FILE` prints what the world will be: how warm, whether water stays
  liquid, how the ground moves, how many craters.
- `ecumene sweep FILE KEY FROM TO` bakes a strip of worlds along one key, so you can see
  what it does.

The same file bakes the same world again on the same machine. Another graphics card or
driver can differ in fine detail, so ship the maps, not the file.
