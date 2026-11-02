# Ecumene -- Non-Goals

> **Draft, 2026-11-02.** The long form of what Ecumene refuses. Each fence names
> what **prompted** it, the **principle that rejects it**, and **what we offer
> instead**. A non-goal is not a gap; it is a decision. Fences are cited as
> `fence #N`, and the numbers are stable anchors.

## The three fences

Almost every refusal traces to one of three costs:

- **It lays the look on top instead of growing it** (`PRINCIPLES §3`).
- **It is the game's job, or another tool's.** Ecumene bakes a world's maps.
  What moves, what orbits and what is drawn every frame belong to the game. Skies
  belong to StarCanopy, and small irregular bodies to the asteroid generator.
- **It makes the tool about its parameters, not its worlds** (`PRINCIPLES §12`).

## The catalogue

| # | Non-goal | Prompted by | Rejected by | What we offer instead |
|---|---|---|---|---|
| 1 | **Runtime or in-engine generation** -- an engine plugin, a shader to ship, a bake at load time | The bake is GPU code and could run anywhere a game runs | §10 | Baked maps in standard formats. A game wanting variety ships several worlds, or bakes offline in its own pipeline with the command line. |
| 2 | **Animated worlds** -- rotating cloud decks, evolving storms | The flow simulation runs in time | §5, §10 | A still world in a settled state. A game can rotate the cloud layer itself; it is a separate map for that reason. |
| 3 | **AI image generation or learned models** | The obvious modern route to "make me a planet" | §3, §13 | A procedural model whose every term is documented, seeded and reproducible. |
| 4 | **Real planets' imagery in the output** -- NASA maps as base textures, photo-sourced colour | The fastest route to a convincing Mars | §13, §6 | Real planets as world files that the generator reaches from parameters; references measured, fitted as numbers, recorded. |
| 5 | **Decals, stamps and painted features** -- bump stamps, hand-placed storms, overlay images | Common game planet code; quick fixes for a dull world | §3, §5 | A process that makes the feature and lets it interact with what is around it. |
| 6 | **Irregular bodies and meshes** -- asteroids, small moons, comets | Ring moonlets; Phobos | §11 | The asteroid generator, which is mesh-based by design. Ecumene covers round worlds, and ellipsoids such as Haumea as a stretched sphere. |
| 7 | **Skies, stars and systems** -- the background, the star, orbits | A planet needs a scene | Fence 2 of the three | StarCanopy for skies; the game for orbits. The viewer shows a world against a stand-in sky and sun, but bakes neither. |
| 8 | **Scientific fidelity for its own sake** -- a full climate model, true tectonic simulation, spectra beyond visible light | Physics keeps giving | §4 | Physics where it earns the look, at the depth that does. A deeper model competes blind like anything else. |
| 9 | **An advanced mode of raw parameters** in the interface | The model has many parameters | §12 | Physical description and macros in the interface; raw overrides on the command line only. |
