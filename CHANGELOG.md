# Changelog

All notable changes. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/);
versions follow [SemVer](https://semver.org/).

## [Unreleased]

## [0.1.0] - 2026-12-04

### Added

- Dustbowl (the Steam release) recompiled on pcrecomp's native32: the AGS 3.3.3 engine, cut
  from `Dustbowl.exe` (`tools/clib.py --engine`), lifts with drive32 to 15,643 functions with
  0 errors. The game's data and scripts are read from your copy as the original reads them.
- It runs: the publisher's splash, the title, a new game, the Hub (name, class, difficulty),
  the intro, the opening cutscene and West's room (walking, a crate opened), at 40 frames a
  second, checked with real mouse and keyboard input on a test
  VM.
- The remaster (`--classic` leaves it out): pcrecomp's shared presenter (resizable window,
  F11, F10, F12 scalings, F9 color, `dustbowl.ini`); an Xbox controller as a pointer (the
  sticks move it, A/B/Y are the buttons, Start is Esc, Back is Tab); saves in `saves\`, apart
  from the original's.
- Allegro's window thread: frames are shown on it (the presenter takes its window over
  there), `MoveWindow` and `SetWindowPos` give native32's machine lock up, and its
  `PeekMessageA`/`GetMessageA` (the machine given up while they wait or deliver sent messages:
  a change of focus ran Allegro's procedure inside them and deadlocked on an AGS mutex) feed
  native32's synthetic DirectInput from the window's real
  input messages. A press waits until the cursor has settled for 100 ms (AGS acts on the
  control it found under the mouse the frame before).
- `tools/clib.py`: lists and extracts AGS CLIB libraries (version 21's obfuscated table of
  contents), and cuts the engine's image.
- Test switches: `--headless`, `--shot`, `--record`, `--click`, `--key`, `--move`, `--close`,
  `--stats`, `--watchdog`, `--native-trace-at`, `--args`, `--env`. In a trace build
  (`-DDUSTBOWL_TRACE=ON`), `DUSTBOWL_SCRIPT_TRACE=1` logs every game script function the engine
  queues or calls, by name.
- `Setup.cmd` / `tools/setup.ps1` (finds the game in the Steam libraries, copies it, sets the
  copy's driver, cuts the engine, catalogs, lifts, builds, makes the shortcut), `setup.sh`
  (Windows only for now), `launcher/launcher.json` and the installer workflow (an installer on
  every push to `main`, a release file on a `v*` tag).
- Setup checked the way the launcher runs it (`RECOMP_LAUNCHER=1`, `-Yes`, `-Game`) from a fresh
  clone on a test VM with Visual Studio's Build Tools: 12 minutes; `Dustbowl (recomp).cmd` then
  starts the game to the publisher's splash.
- `docs/survey.md`, `docs/ags-to-c.md` (the script-to-C route as a toolkit) and `docs/3ds.md`.

Needs pcrecomp #232 (native32: a primary made through IDirectDraw2 is primed as the version 1
surface it is).
