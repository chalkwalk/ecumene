# Ecumene: where things stand

2026-12-30. The live list of work is `ROADMAP.md`; the model is `DESIGN.md`. This page is
only what a new session needs first.

- **It works end to end.** Rocky, icy, wet, volcanic and molten worlds, giants, veiled
  worlds and rings bake from a world file or a seed; out come cube and flat maps, a
  `.glb`, SNIS's files, or another engine's by profile.
- **What "done" means** (proposed 2026-12-28; not yet confirmed by the user): a fixed line-up of about 20 worlds
  looks real beside photographs; drawn worlds hold up; it works in a real engine (SNIS);
  somebody else can roll, view and export a planet.
- **How looks are judged:** renders of lit globes beside photographs of real bodies, and
  beside Gemini's repainting of invented ones (`out/lineup-2026-12-28/`, not in git);
  blind rounds on our own review server (not in git). Geology decides matters of taste.

## Being published

Public since 2026-12-30 at https://github.com/chalkwalk/ecumene, as StarCanopy is: builds on three systems, the
site (`website/`, for https://ecumene.chalkwalkmusic.com, live), the
wiki made from it, issue forms, `CONTRIBUTING.md`. `tools/gallery.py` makes the gallery again.
The Windows program is cross-built here with MinGW and run under Wine; its maps of a plain
world are byte for byte Linux's. GitHub's Macs run the quick tests on Metal, with slightly
wider limits in three of them (`kLooseGpu`). Remotes: `origin` is the Pi, `github` the public one.

## Commands

```bash
cmake --build build-$USER -j4
ctest --test-dir build-$USER -L quick                  # a minute or two
ctest --test-dir build-$USER -E rocky_craters -j4     # long (40 minutes or more on a busy machine)
build-$USER/test_look worlds PART                     # one part, quick: see CMakeLists.txt for their names
build-$USER/ecumene params --markdown > docs/parameters.md   # after editing src/core/params.cpp
```

## In SNIS's planet lab

`ecumene bake WORLD.toml --size 512 --snis -o out/NAME`, then in the `pbr-lab` worktree's `labs/`:

```bash
bin/pbr_lab-pbr --width 640 --height 640 --no-hud --fixed-dt \
  --planet-maps ECUMENE/out/NAME/snis/NAME \
  --control exposure=incident --control fov=38 --pos 3570,250,2500 --look 3570,0,0 \
  --shot-from 60 --shot-every 1 --frames 240 --video out.mp4 --video-fps 30
```

`exposure=incident` keeps planets' brightness true to one another; `exposure=frame` suits
night sides and glow. On the shared machine that worktree is other sessions' too: ask before building in it.
