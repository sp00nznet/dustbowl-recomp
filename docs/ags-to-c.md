# The other route: AGS script to C (agsrecomp)

This repo lifts the engine (route **a**): Dustbowl.exe's x86 code becomes C on
pcrecomp's native32, and the game's compiled script still runs in the
engine's own bytecode interpreter. That was the fastest way to a playable
game, and it reached one in an afternoon. It stays a Windows program,
though, because native32 is x86 and calls Windows' DirectDraw and
DirectInput.

Route **b** translates the game's compiled script to C, the way zrecomp does
for Z-code (G:/recomp/pc/zork-recomp), and runs it on a small portable
host. It would be a new toolkit, **agsrecomp**, for every AGS game rather
than for this one. This note is its plan. Nothing below is built yet.

## Why not now

The script is the small part of an AGS game. Dustbowl's 17 compiled scripts
(SCOM3: the global script, the dialog script, room scripts) call several
hundred engine functions (`Character::Walk`, `Room::...`, `Display`,
`DynamicSprite::...`, `Game::...`), and those functions *are* the engine:
room drawing with walk-behinds and scaling areas, path finding over the walk
mask, character views and loops, the GUI system, dialogs, overlays, speech,
audio channels, saves. A host that runs translated script needs all of them.
That is months of work. The lifted engine already has them.

## The pieces

| Piece | What it does | Size |
|---|---|---|
| `clib.py` | the CLIB v21 library: list and extract (in this repo now, `tools/clib.py`) | done |
| `dta.py` | game28.dta: the game setup (resolution, colour depth, options), characters, inventory, views, GUIs, dialogs, the global script, the dialog script, plugins | M |
| `crm.py` | room files: backgrounds (LZW or RLE), masks (walkable, walk-behind, hotspots, regions), objects, the room script | M |
| `spr.py` | acsprset.spr and sprindex.dat: sprites (RLE, 32-bit) | S |
| `scom.py` | SCOM3 reader: code, string table, fixups, imports, exports, sections | S |
| `scom2c.py` | the translator: each exported function and each local function to C; the VM's registers (AX, BX, CX, OP, SP, MAR) become C locals; jumps become gotos; fixups become references into the host's data and string tables; imports become calls into the host's API table | M |
| `agsrt/` | the host: rooms, characters, walking, GUIs, dialogs, overlays, text, audio, saves, on SDL2 (PC) and on citro2d (3DS) | **L**: the bulk |

The formats are documented outside the engine: the AGS wiki's file format
pages, the agsunpack and agsutils tools' notes, and the "AGS file formats"
write-ups in the AGS forums. **None of the engine's source (Artistic License
2.0) may be copied into an MIT repo.** Reading its documentation is fine; the
host's behaviour comes from that, the manual's description of each script
function, and comparison against this repo's lifted engine running the same
game (a black-box oracle, the same way pcrecomp's difftest compares against
real hardware).

## The translator

SCOM3's VM is small: about 75 opcodes over a few registers and a byte
stack. Most code is the compiler's stock sequences (load a literal into AX,
push, call), so the C comes out regular, and a peephole pass that folds the
pushes and pops into C expressions makes it readable. The hard parts:

- **Pointers.** Script memory mixes the globals, the stack, managed objects
  (`String`, dynamic arrays, `DynamicSprite`) and the engine's own structures
  (`character[]`, `object[]`, `gui[]`), all addressed through one 32-bit
  memory address register. The host needs one address space with tagged
  regions, as the engine does, or the translator has to type each access.
- **Blocking calls.** `Wait`, `Character.Walk(eBlock)`, `Display` and
  dialogs return only after frames have passed. The engine runs script on its
  own stack and yields to the game loop. Translated C needs either a fiber
  per script thread (SDL and the 3DS both have them) or a translation that
  splits each function at its blocking calls into a state machine. Fibers are
  much less work.
- **Dialog scripts** are compiled to the same bytecode with their own entry
  points; they translate the same way.

## The oracle

This repo is the reference. A run of the lifted engine can record each
script call into the engine (its name and arguments, from the import table
the engine binds) and each frame; the same run on the agsrecomp host must
make the same calls and draw the same frames. That is the A==B transcript
check zrecomp uses for Zork.

## Milestones

1. Readers: `dta.py`, `crm.py`, `spr.py`, `scom.py`; dump Dustbowl's game and
   a room.
2. `scom2c.py`: all 17 scripts translate and compile, against a stub host
   that logs each engine call.
3. The host draws a room with its objects and walk-behinds, and the title
   screen's GUIs; matches the lifted engine's frame.
4. Characters walk (the path finder) and the cursor modes act on hotspots:
   the first room plays.
5. Dialogs, inventory, saves, audio: the game plays through.
6. The 3DS: the same host on citro2d (docs/3ds.md).
7. A second AGS game, to prove it is a toolkit.
