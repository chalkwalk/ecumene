# A climate on a map: design

*2026-12-26. Follows `2026-11-25-climate-design.md`, whose approach C ("the user
may move to it later") this is. Scope chosen by the user, 2026-12-26: heat and
rain both on a map, rather than rain alone or neither.*

*Changed the same day, once measured on real Earth: today's rain rules did better
than the map's (goals 2 and 4), so by the user's choice they stay, and only the heat
map (goals 1 and 3) is read by worlds. `run_rain_map` is parked.*

## Intent

Temperature is worked out by latitude only. What differs along a latitude is
put on afterwards by `rock_moisture.comp`: straight lines looked along upwind,
fixed offsets for mild west coasts and harsh interiors. Those lines leave ruled
dry streaks behind islands, and the offsets don't know a continent's size.

Success: on lit globes, interiors have hot summers and cold winters, snow and
sea ice follow coasts and continents rather than circles of latitude, deserts
and wet coasts lie where wind and mountains put them, with no ruled edge; and
Earth's twin stays Earth.

## Goals

1. Temperature through the year at every place: 48 steps, on a coarse cube grid.
2. Rain at every place, from vapour the winds carry off the sea, rained out by
   rising air, cold and mountains, given back by wet ground.
3. The surface, clouds, snow, ice sheets, rivers and lakes read the map.
4. `rock_moisture.comp`'s upwind lines and its interior and west-coast offsets
   go; its gyres stay.

## Non-goals

- Tidally locked worlds: they keep their own climate.
- An ocean circulation; daily weather (`weather.*` draws one moment).

## Anti-goals

- Tuning to Earth's map (`PRINCIPLES §6`): drawn worlds are checked beside it.
- Losing the band model's behaviour: its tests on snowballs, tilt, spin and dry
  worlds hold for the map's means by latitude too.

## Approaches

- **Heat and rain on a map (chosen).**
- Rain only: fixes the streaks; interiors stay fixed offsets.
- Full atmospheric dynamics: far slower, hard to keep steady over all worlds.

## The design

- **Heat**: North, Mengel and Short (1983)'s seasonal energy balance on the
  sphere, land and sea told apart by heat capacity, with an air layer over the
  ground. The ground takes sunlight, radiates A + BT and trades heat with the
  air; the air is mixed by diffusion and carried by the prevailing winds, which
  is what makes a coast with the sea upwind mild. Constants are the band
  model's. It starts from the band model's answer, so a world lands on the same
  side of the snowball's tipping point.
- **Rain**: a steady budget of vapour over the year's mean winds (trades in
  toward the rain belt, westerlies beyond). Evaporation from sea and wet ground;
  rain where the circulation rises, where the air is too cold for its load, and
  where the wind climbs. The world's total stays the band model's `total_rain`.
- **Out**: per cell what the table has per band now. Shaders sample it smoothly
  across cube faces; the by-latitude table stays for locked worlds.

## Order of work

1. Heat, on the CPU, with tests; nothing wired in.
2. Rain, the same way.
3. The surface, snow, ice and sea level read the map; the old lines go.
4. Clouds, rivers and lakes; retune; the full suite; a round with real
   photographs of Earth beside its twin.

## Tests

- Earth-like land: a large continent's interior at 50-60 degrees swings at least
  twice its west coast; the west coast's winter is milder than the east's.
- By latitude it agrees with the band model within a few kelvin; an all-sea
  world varies along a latitude by nearly nothing.
- Snowball, sideways and thick-air worlds behave as the band tests say.
- A range across the wind is wet to windward and dry to leeward; the dry air
  behind an island fades, with no straight edge.
- The model takes at most a few seconds; the same seed gives the same map.
