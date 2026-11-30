#!/bin/sh
# Linux and macOS: not possible yet. The host runs on pcrecomp's native32, which
# is Windows-only (x86 inline assembly, and the real DirectDraw, DirectInput and
# DirectSound the engine calls). Wine is the likely route; untried. The Steam
# library search, the engine cut (tools/clib.py --engine), the catalog and the
# lift are plain Python and would run here; the build and the game would not.
# docs/ags-to-c.md is the portable route (the game's script to C on a small host).
echo "The Dustbowl recomp builds and runs on Windows only for now: use Setup.cmd there." >&2
exit 1
