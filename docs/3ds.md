# A Nintendo 3DS port: what it would need

Not built. This note is the survey for one. Dustbowl is a good candidate on
paper: it is a 320x240 point-and-click game, which is exactly the 3DS's
bottom screen, and it is played with a pointer, which is the stylus's job.

## Why not the PC build's way

Rogue's 3DS build (rogue-recomp `src/port3ds.c`, `tools/build3ds.sh`) is the
same lifted C as the PC build with a small host for the screens, the pad and
the files. That works for Rogue because its lift is DOS code that talks to a
PC model pcrecomp already has on the 3DS. Dustbowl's lift is a Win32 program
on native32, and native32 is MSVC x86 inline assembly (its bridge, its callback
trampoline) over Windows' own DLLs: the engine calls about 270 Windows
functions, DirectDraw, DirectInput, DirectSound, the registry, threads, and a
plugin DLL. None of that exists on the 3DS, and a Win32 layer for an ARM11 is
far more work than the game deserves.

## The route: AGS script to C

The port should come from the other route, [ags-to-c.md](ags-to-c.md): the
game's compiled scripts translated to C and run on a small portable AGS host.
That host is written once for SDL (PC) and once more for citro2d (3DS), and it
would carry every other AGS game of this size too.

What the 3DS host needs, beyond the PC host:

- **The picture.** The game is 320x240, 32-bit: the bottom screen 1:1, with no
  scaling. The top screen (400x240) can show the inventory and the action menu,
  or the same picture with the bottom screen used only for the stylus. Sprites
  and room backgrounds are converted at build time to 16-bit textures (RGBA5551
  or RGB565 with a separate alpha), power-of-two padded.
- **The stylus is the mouse.** A tap is a left click at that pixel. Right
  click (the next cursor mode, in AGS's default interface; Dustbowl's own action
  menu) goes on L or a long press; the D-pad and circle pad move a cursor for
  play without the stylus.
- **The data.** acsprset.spr is 16 MB of sprites, the 332 rooms are 30 MB
  together (their backgrounds compressed), audio.vox 61 MB. Converted at build
  time (16-bit sprites, rooms' backgrounds as textures, music to 22 kHz mono
  OGG or ADPCM), and loaded per room, it fits a New 3DS's 124 MB; an old 3DS's
  64 MB is tight.
- **Sound.** NDSP channels for the AGS audio channels; the music decoded with
  stb_vorbis or a hardware-friendly format chosen at build time.
- **Saves** in the SD card's `3ds/dustbowl/`, in the host's own format (an AGS
  save is the engine's memory, not portable between engines).
- **Steam** (agsteam.dll) has no part on the 3DS: its script calls answer
  "not initialized", as on a PC without Steam.

## Size of the job

The 3DS-specific part is small (a few hundred lines, like rogue-recomp's
port3ds.c). The AGS host under it is the bulk of the AGS-script-to-C toolkit:
see the milestones in [ags-to-c.md](ags-to-c.md). Step 6 there is this port.
