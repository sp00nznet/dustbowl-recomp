# Roadmap

## Next

- **Play it through.** The splash, the title, a new game, the Hub, the intro, the opening
  cutscene and West's room (walking, a crate) are checked. Next: the action menu, leaving the
  Hub, combat, crafting, a save and a load.
- **Sound by ear.** Every test run so far was muted.
- **The pad on a real controller.** The mapping is written (`remaster.c`) and untested on
  hardware: the test VMs have no controller.
- **The C optimized** (`-DPCRECOMP_GEN_OPT=ON`), and a timed Setup from a clean folder with
  Visual Studio's own compiler.
- **Steam.** agsteam.dll loads natively; with the Steam client running, check that
  achievements are recorded and the Hub's name box takes the Steam name.

## Later

- **AGS script to C** ([docs/ags-to-c.md](docs/ags-to-c.md)): a toolkit for every AGS game,
  and the route to Linux, macOS and the 3DS.
- **Mute in the F10 menu** (the presenter's `mute` hook).

## Out of scope for now

- **A higher resolution.** The game is drawn at 320x240 by the engine; more pixels come from
  the presenter's scaling.
