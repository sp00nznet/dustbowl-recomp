# Dustbowl — Static Recompilation

Static recompilation of **Dustbowl** (Vagabond Dog, 2015), the Steam
release, from its shipping Win32 executable to native C. Dustbowl is an
Adventure Game Studio game: `Dustbowl.exe` is the AGS 3.3.3 engine with the
game's data appended. The engine's x86 code is lifted function by function on
[pcrecomp](https://github.com/sp00nznet/pcrecomp)'s native32 host and runs as
a 32-bit Windows program; the game's own data and compiled scripts are read
from your copy, as the original reads them. It's not an emulator, and not a
reimplementation.

![In the game: West's room, day 1](docs/screenshots/in-game.png)

## What the remaster adds

- **Its own window**: pcrecomp's shared presenter (Direct3D 11). It is
  resizable and remembers its place, and the 320x240 picture is scaled to any
  size, sharp on high-DPI screens. F11 or Alt+Enter gives borderless
  fullscreen on the window's monitor.
- **Scaling** (F12): sharp-bilinear by default, smooth, CRT, nearest, or whole
  multiples only. F9 switches the color between natural and vivid.
- **A settings menu** (F10, or a right-click on the bars), kept in
  `dustbowl.ini` beside the program.
- **An Xbox controller as a pointer**: either stick moves the cursor, A is the
  left button, B the right, Y the middle, Start is Esc and Back is Tab.
- **Its own saves**: `saves\` beside the program. Your original Dustbowl's
  saves are never touched.

`--classic` gives the engine's own 320x240 window, exactly as it draws it.

## Getting Started

You need **your own copy** of *Dustbowl* from Steam (app 367110).
- Nothing from the game is in this repository or downloaded for you.
- Everything is built on your machine from your copy.
- Setup finds the game in your Steam libraries by itself.

### The installer

1. Download `Dustbowl-Recomp-Installer-windows-x64.exe` from the
   [latest release](https://github.com/sp00nznet/dustbowl-recomp/releases). It isn't
   signed: if Windows SmartScreen asks, click **More info**, **Run anyway**.
2. It finds Dustbowl in your Steam libraries (or choose its folder), then
   **Build**. It downloads this repository and pcrecomp, installs Python, Git
   and the Visual Studio Build Tools if they are missing, and runs the setup
   script below with a progress bar. The first build takes 5 to 20 minutes.
3. Click **Play**.

It is [recomp-launcher](https://github.com/sp00nznet/recomp-launcher) with
this repository's `launcher/launcher.json`; nothing of the game is in it.

### The setup script

1. Download this repository (the green **Code** button, then **Download ZIP**)
   and unzip it somewhere with 2 GB free.
2. Double-click **`Setup.cmd`**.
3. Play with **`Dustbowl (recomp).cmd`** in that folder.

The script:
- asks before installing anything that is missing: Python 3 with `pefile` and
  `capstone`, Git, and the Visual Studio 2022 Build Tools (about 3 GB);
- finds the game, copies it into `game\` (its `acsetup.cfg` there set to the
  engine's DirectDraw driver; your installed copy is not changed), and cuts the
  engine's image out of `Dustbowl.exe` into `work\Dustbowl.exe`;
- catalogs and lifts it (one to three minutes), then builds (5 to 20 minutes
  the first time).

A rerun skips the finished steps. `Setup.cmd -Game "D:\Games\Dustbowl"`
points it at a folder; `-Force` does everything again.

Windows only for now: native32 is x86 inline assembly over Windows' own
DirectDraw. `setup.sh` says so. [docs/ags-to-c.md](docs/ags-to-c.md) is the
plan for a portable route.

### Step by step

Prerequisites: Windows 10 or 11; Python 3.8+ with `pip install pefile capstone`;
Visual Studio 2022 (or its Build Tools) with *Desktop development with C++*
(the x86 tools, CMake and Ninja come with it); Git.

```
git clone https://github.com/sp00nznet/pcrecomp ..\pcrecomp
mkdir game work
copy "C:\...\steamapps\common\Dustbowl\*.*" game
rem in game\acsetup.cfg: gfxdriver=DX5, gfxfilter=None, windowed=1
py -3 tools\clib.py --engine game\Dustbowl.exe work\Dustbowl.exe
py -3 ..\pcrecomp\tools\disasm\disasm32.py work\Dustbowl.exe -o work\functions.json
py -3 run_lift.py
set CMAKE_ARGS=-DPCRECOMP_GEN_OPT=ON
build.cmd
build\dustbowl.exe --run --game game --exe work\Dustbowl.exe --saves saves
```

What each step prints:
- clib.py: `engine: 2144256 bytes of game\Dustbowl.exe -> work\Dustbowl.exe`
- disasm32: `Functions: 15643`, `Byte coverage: ... (96.7% of code range)`
- run_lift: `15643 functions in the dispatch table, lift errors 0`

Trip-ups:
- `py` and `python` can be different Pythons; use the one that has `pefile`.
- The Microsoft Store's `python` alias opens the Store instead of running.
- `build.cmd` needs Visual Studio's *x86* tools: it runs `vcvarsall amd64_x86`.
- The game pauses while its window is not in front (AGS's own behavior).

## Usage

```
build\dustbowl.exe --run --game game --exe work\Dustbowl.exe --saves saves
                   [--fullscreen|--windowed] [--scale sharp|smooth|crt|nearest|integer]
                   [--classic] [--no-pad] [--sound]
```

| Key | |
|---|---|
| F10, right-click on the bars | settings: scaling, color, fullscreen (the pad: `pad=0` in `dustbowl.ini`, or `--no-pad`) |
| F11, Alt+Enter | borderless fullscreen and back |
| F12 / F9 | scaling / color |
| mouse, keyboard | the game's own |

The command line also has test switches (`--headless`, `--shot S FILE.bmp`,
`--record FILE.mp4`, `--click X,Y@S`, `--key VK@S`, `--close S`, `--stats`,
`--watchdog S`, `--env K=V`); `dustbowl.exe --help` lists them. Runs without
`--sound` are muted.

## Status

**v0.1.0, early: playable from the title into the first room, on Windows.**

| | |
|---|---|
| Game | `Dustbowl.exe` from the Steam release (AGS 3.3.3.0, 2014-12-31; game version 1.4.3) |
| Lifted to C | 15,643 functions, 0 errors (96.7% of the code cataloged) |
| Reaches | the publisher's splash, the title, a new game, the Hub (name, class, difficulty), the intro, the opening cutscene, West's room: walking, and a crate opened |
| Speed | 40 frames a second (the game's own speed), unoptimized C |
| Checked with | real mouse and keyboard on a test VM (netlab) |
| Not checked yet | sound by ear, the pad on a real controller, Steam achievements, a saved game loaded |

## Screenshots

Captured from the recompiled game on a test VM, driven with real mouse input.

| | |
|---|---|
| ![The title](docs/screenshots/title.png) | ![The Hub: name, class, difficulty](docs/screenshots/hub.png) |
| ![The intro](docs/screenshots/intro.png) | ![The opening cutscene](docs/screenshots/first-room-cutscene.png) |
| ![West walks to the click](docs/screenshots/walking.png) | ![The crate, opened](docs/screenshots/crate.png) |
| ![F11: borderless fullscreen](docs/screenshots/fullscreen-f11.png) | ![F12: CRT scaling](docs/screenshots/scaling-crt.png) |

## Documentation

- [docs/survey.md](docs/survey.md): the engine, the game data, the picture,
  sound, input, saves, Steam, and how the game was brought up
- [docs/ags-to-c.md](docs/ags-to-c.md): the other route, AGS script to C, as a
  toolkit for every AGS game
- [docs/3ds.md](docs/3ds.md): what a Nintendo 3DS port would need
- [ROADMAP.md](ROADMAP.md), [CHANGELOG.md](CHANGELOG.md), [NOTICE.md](NOTICE.md)

Built on pcrecomp; the toolkit change this game needed is pcrecomp's
IDirectDraw2 primary fix, pcrecomp #232.

## License

MIT for this repository's own code ([LICENSE](LICENSE)). Dustbowl is © Vagabond
Dog. Adventure Game Studio is © Chris Jones and others (Artistic License 2.0);
none of its source is in this repository. None of the game's files, and
nothing generated from them, is in this repository ([NOTICE.md](NOTICE.md)).
