---
sidebar_position: 8
---

# Developers

Ecumene is C++17 with CMake, SDL3's GPU interface and GLSL compute shaders. The command
line is in `src/cli/`, what all worlds share in `src/core/`, giants in `src/flow/`, rocky
and icy worlds in `src/rock/`, the shaders in `shaders/`, the tests in `tests/`.

```bash
cmake -B build -G Ninja
cmake --build build -j4
ctest --test-dir build -L quick --output-on-failure   # a minute or two
ctest --test-dir build --output-on-failure -j4        # all of it: most of an hour
```

Bakes need no display. Mesa's software driver will do for the tests, slowly.

Before a change, read the project's documents, in this order:

- [PRINCIPLES.md](https://github.com/chalkwalk/ecumene/blob/main/PRINCIPLES.md): why, and
  the gate every proposal passes;
- [NON-GOALS.md](https://github.com/chalkwalk/ecumene/blob/main/NON-GOALS.md): what it
  refuses, and what it offers instead;
- [DESIGN.md](https://github.com/chalkwalk/ecumene/blob/main/DESIGN.md): the model and the
  architecture;
- [SOURCES.md](https://github.com/chalkwalk/ecumene/blob/main/docs/references/SOURCES.md):
  the papers and data its physics comes from, and which numbers are guesses;
- [ROADMAP.md](https://github.com/chalkwalk/ecumene/blob/main/ROADMAP.md): what is weak, and
  what is next.

Contributions are welcome: see
[CONTRIBUTING.md](https://github.com/chalkwalk/ecumene/blob/main/CONTRIBUTING.md).

Ecumene is built by ChalkWalk with Claude (Anthropic), and is free software under the GPLv3.
