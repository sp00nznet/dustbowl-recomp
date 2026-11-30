# Survey: Dustbowl (Steam, app 367110)

Dustbowl is a post-apocalyptic adventure game by Vagabond Dog, made with
Adventure Game Studio (AGS). This is what the Steam release is made of, read
from the files and from the recompiled engine's own log. Nothing here comes
from the AGS engine's source.

## The files

| File | Size | What it is |
|---|---|---|
| `Dustbowl.exe` | 63,365,026 | the AGS engine (PE32, 2,144,256 bytes) with the game's data appended from 0x20B800 |
| `audio.vox` | 61,333,219 | the game's music and sound clips: an AGS library (CLIB version 6, not obfuscated) |
| `agsteam.dll` | 29,184 | AGSteam 3.1 (MonkeyMoto Productions), the engine plugin for Steam |
| `steam_api.dll` | 187,584 | Valve's Steamworks client library, used by agsteam.dll only |
| `acsetup.cfg` | 348 | the engine's settings, written by winsetup.exe |
| `winsetup.exe` | 53,273 | the engine's setup program (driver, resolution, filter) |
| `Soundtrack/` | 35 MB | the soundtrack as 15 MP3s, a bonus for the player: the game never reads it |

## The engine

- **AGS 3.3.3.0** ("Adventure Game Studio v3.3 Interpreter"), built with MSVC,
  PE timestamp 2014-12-31. Allegro 4 underneath (its DirectX detection, its
  window thread, its DirectInput mouse and keyboard).
- One image at 0x00400000; it imports only Windows' own DLLs: DirectDraw
  (`DirectDrawCreate`), DirectInput (`DirectInputCreateA`), DirectSound (by
  ordinal), OpenGL32, winmm, quartz (`AMGetErrorTextA`, for video). Direct3D 9
  is loaded at run time by its D3D9 driver.
- **Lift:** 15,643 dispatch entries (7,918 bodies, 7,725 alias stubs), 0
  errors, 96.7% of the code range cataloged, in 19 seconds. Nine stray
  instructions (`lcall`, `arpl`, `lldt`...) are data read as code.

## The game data

The appended data is an AGS CLIB library, version 21 (its table of contents
obfuscated with a seeded byte stream). `tools/clib.py` lists it: 441 files.

- `game28.dta`: the game, data version 43 (AGS 3.3.x), 2.6 MB: 77 GUIs,
  7 fonts, 17 compiled scripts (SCOM3).
- `acsprset.spr` (16 MB) and `sprindex.dat`: the sprites.
- 332 rooms (`room*.crm`), from 59 KB to 1.4 MB.
- 99 sound clips (`au*.wav`); the music (`au*.mp3`) is in audio.vox.
- Fonts: three WFN bitmap fonts and four TTFs.

## Picture

- **320x240, 32-bit color** (the engine's log: "Game native resolution: 320 x
  240 (32 bit)").
- Three drivers in the engine: Direct3D 9 (the Steam default in acsetup.cfg),
  OpenGL, and Allegro/DX5 (DirectDraw, software drawing). The recompiled game
  uses **DX5**: its frames are DirectDraw blits, which native32 hands to the
  shared presenter. Setup sets `gfxdriver=DX5`, `gfxfilter=None` and
  `windowed=1` in the copy of acsetup.cfg it makes in `game\`.
- The game runs at 40 frames a second (AGS's default game speed).

## Sound

- Music and most sound are AGS audio clips in audio.vox (MP3 and OGG), some
  sound effects are WAVs in the main library. The engine plays them through
  Allegro's DirectSound driver ("Audio is processed on the main thread").
- Every recompiled run is muted (`PCRECOMP_MUTE=1`) unless `--sound` is
  given. Sound by ear has not been checked yet.

## Input

Allegro reads the mouse buttons and the keyboard through DirectInput, and the
cursor's place with `GetCursorPos`. Its window belongs to a thread of its own.
The host feeds native32's synthetic DirectInput from that window's real input
messages (see the README's "How it was brought up").

## Saves

The engine keeps its saves in `<Documents>\My Saved Games\Dustbowl\` (asked of
the shell with `SHGetSpecialFolderPathW`). The host answers with `saves\`
beside the program, so the recompiled game's saves are its own: `saves\My
Saved Games\Dustbowl\agssave.NNN`. A new game writes slot 999 at once (the
game's own autosave).

## Steam

agsteam.dll is AGSteam 3.1, the usual AGS Steam plugin: achievements, stats,
leaderboards, the user's name and the game's language. Dustbowl's scripts
import `get_Initialized`, `Set`/`IsAchievementAchieved`, `Set`/`GetIntStat` and,
in the Hub's room, `GetUserName` (the name box starts with your Steam name). There is no DRM:
the game runs without Steam, and the name box then starts at "Blair".

The plugin loads natively in the recompiled game. Without the Steam client
running it reports "not initialized" and the game carries on; achievements are
not recorded then.

## How it was brought up

1. **Allegro's window thread.** Hand shims run holding native32's machine
   lock; Allegro's main thread moved its window (`MoveWindow`) while its
   window thread, whose procedure is lifted code, needed the lock. The host's
   `MoveWindow` and `SetWindowPos` give the lock up.
2. **No frames.** Allegro makes its primary surface through
   `IDirectDraw2::CreateSurface`, which returns a version 1 surface, and blits
   through the `IDirectDrawSurface2` it queries from it. native32 primed that
   primary under the Surface2 slot, so the queried interface was never hooked.
   Fixed in pcrecomp (the primary is primed by the surface's version).
3. **A deadlock on the first frame.** Allegro blits holding its graphics lock;
   the presenter's first frame takes the window over, which sends messages to
   the window thread, whose procedure wants that lock. Frames are now shown on
   the window's own thread.
4. **Clicks.** DirectInput's devices deliver only to the foreground window;
   the host feeds native32's synthetic DirectInput from the window's messages
   instead. AGS acts on a press only for the control it found under the mouse
   on the frame before, so a press waits until the cursor has been still for
   100 ms.
5. **The game pauses in the background** (AGS's default): a netlab run brings
   the window to the front first.
