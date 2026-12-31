## What this changes

<!-- The effect, not the mechanism. One or two sentences. -->

## Why

<!-- The problem it solves. Link the issue if there is one. -->

## Checks

- [ ] `cmake --build build` is clean and `ctest --test-dir build -L quick --output-on-failure`
      passes -- output quoted below -- and so do the longer tests of what I changed
- [ ] Tests added or extended for the behaviour I changed, and I saw them fail
      without the change
- [ ] **If it changes the look:** pictures of lit globes before and after, of more
      than one world (PRINCIPLES §1, §6)
- [ ] **If it adds a key:** its unit, range and effect are in `src/core/params.cpp`,
      and `docs/parameters.md` was generated again (PRINCIPLES §4)
- [ ] **If it uses a paper or data:** it is cited in `docs/references/SOURCES.md`,
      with what was taken and what is a guess of ours (PRINCIPLES §13)
- [ ] Documentation updated in the same commit, if this changed behaviour

If any box is unticked, say why here rather than removing it.

## Environment tested

<!-- Platform and GPU. If you tested on Windows or macOS, or in a game engine, say
     so prominently -- those are the gaps this project most needs closed. -->
