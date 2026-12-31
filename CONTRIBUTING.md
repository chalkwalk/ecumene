# Contributing to Ecumene

Ecumene is licensed **GPLv3**; contributions are accepted on those terms.

## Read these first

1. **`PRINCIPLES.md`**, and the proposal gate at the top. If an idea cannot be
   expressed within the principles, say so in the issue; that is a useful
   conversation, not a rejection.
2. **`NON-GOALS.md`**. If a proposal matches a fence, the answer is already
   written, and the reply is the alternative rather than "no".
3. **`AGENTS.md`**: commands, and the things most easily got wrong.

`DESIGN.md` says how it works, `docs/references/SOURCES.md` where its physics comes
from, and `ROADMAP.md` what is weak or next.

## Most wanted

- Somebody to try it on **Windows or macOS**, and say what happened.
- Somebody to load a world into **a game engine** (Godot, Unity, Unreal) and show
  what it looks like there. Only Blender and Space Nerds in Space's planet lab have
  been tried.
- Worlds that look wrong, with the file that makes them.

## Issues before pull requests

The issue forms ask for what each kind needs: **Bug report** for something that
fails, **This world looks wrong** for a world that bakes but looks wrong, and
**Feature request**.

- **Changes to the look, new keys, architecture:** open an issue first. A change to
  the look is judged on lit globes of several worlds, not on flat maps and not on one
  planet, so bring pictures.
- **Bug fixes, build fixes, documentation:** just open the pull request.

## Rules that are not optional

- **No real planets' imagery** in the tree or the output (`fence #4`). Photographs may
  be measured and fitted as numbers, recorded in `docs/references/SOURCES.md`.
- **Physics has a source.** Cite what a formula or number came from, and mark what is a
  guess of ours.
- **Licences are checked before code depends on them.** Third-party components must be
  GPLv3-compatible and are listed in `THIRDPARTY.md` in the same change.

## Before opening a change

```bash
cmake -B build -G Ninja && cmake --build build -j4
ctest --test-dir build -L quick --output-on-failure    # a minute or two
ctest --test-dir build --output-on-failure -j4         # all of it: most of an hour, on a GPU
```

**Quote the output.** "Tests pass" is not evidence; the output is. Run the longer tests
of what you changed too: continuous integration only runs the quick ones.

## What CI checks

Every push and pull request to `main` builds on Linux, Windows and macOS and runs the
quick tests. Linux also bakes a world, on Mesa's software Vulkan driver, and macOS one
through MoltenVK. The Windows runner has no Vulkan driver, so the tests that need one are
skipped and nothing has shown a bake made there to be right.

The manual lives in `website/docs/` and is copied to the wiki; never edit the wiki.
