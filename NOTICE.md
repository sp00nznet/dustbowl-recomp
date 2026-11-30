# Notice

The MIT license in [LICENSE](LICENSE) covers what is ours in this repository:
the host, the tools, the setup scripts and the documentation. It does not cover
the game or its engine.

*Dustbowl* is © 2015 Vagabond Dog, and is not ours to license. Its executable,
game data, `audio.vox`, soundtrack, `agsteam.dll` (MonkeyMoto Productions) and
`steam_api.dll` (Valve) are not in this repository and are excluded by
`.gitignore`.

*Adventure Game Studio* is © Chris Jones and others, under the Artistic License
2.0. None of its source code is in this repository: the host works from the
engine's shipping binary, and `tools/clib.py` and the docs from the published
descriptions of AGS's file formats.

- You need your own copy of the game (the Steam release) to use any of this.
  Setup copies your install into `game/`; the pipeline reads it from there.
- Setup cuts the engine's image out of `Dustbowl.exe` into `work/`. That file,
  the catalog and the lifted C (`work/`, `src/recomp/gen/`) are derived from
  the game's binary: they carry whatever license it carries, not this one, and
  are never committed or shared. Nor is anything extracted from the game data.
- The screenshots in `docs/screenshots/` are of the recompiled game running.
