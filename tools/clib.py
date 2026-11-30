#!/usr/bin/env python3
"""List (or pull one file out of) an AGS CLIB multi-file library: the game data
appended to Dustbowl.exe, and audio.vox. Version 21 only (AGS 3.x): its table
of contents is obfuscated with a seeded pseudo-random byte stream.

    py -3 tools/clib.py <game>/Dustbowl.exe              # the table of contents
    py -3 tools/clib.py <game>/Dustbowl.exe game28.dta out.dta
    py -3 tools/clib.py --engine <game>/Dustbowl.exe work/Dustbowl.exe   # the PE part alone (setup)
"""
import struct
import sys


class Toc:
    def __init__(self, data, base):
        self.d, self.p, self.base = data, base + 7, base
        self.seed = (self.raw32() + 9338638) & 0xFFFFFFFF

    def raw32(self):
        v = struct.unpack_from('<I', self.d, self.p)[0]
        self.p += 4
        return v

    def rand(self):
        self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
        return (self.seed >> 16) & 0x7FFF

    def byte(self):
        b = (self.d[self.p] - self.rand()) & 0xFF
        self.p += 1
        return b

    def i32(self):
        return struct.unpack('<i', bytes(self.byte() for _ in range(4)))[0]

    def string(self):
        s = bytearray()
        while True:
            c = self.byte()
            if not c:
                return s.decode('latin-1')
            s.append(c)


def read(path):
    d = open(path, 'rb').read()
    base = 0
    if d[-12:] == b'CLIB\x01\x02\x03\x04SIGE':   # appended to an exe: the footer says where
        base = struct.unpack_from('<I', d, len(d) - 16)[0]
    if d[base:base + 5] != b'CLIB\x1a' or d[base + 5] != 21:
        sys.exit('%s: not a version 21 CLIB at 0x%X' % (path, base))
    t = Toc(d, base)
    libs = [t.string() for _ in range(t.i32())]
    n = t.i32()
    names = [t.string() for _ in range(n)]
    offs = [t.i32() for _ in range(n)]
    lens = [t.i32() for _ in range(n)]
    which = [t.byte() for _ in range(n)]
    return d, base, libs, list(zip(names, offs, lens, which))


def engine(src, out):
    """The engine's image: Dustbowl.exe up to where its appended library starts."""
    d = open(src, 'rb').read()
    if d[:2] != b'MZ' or d[-12:] != b'CLIB\x01\x02\x03\x04SIGE':
        sys.exit('%s: not an AGS game exe (no CLIB footer)' % src)
    base = struct.unpack_from('<I', d, len(d) - 16)[0]
    open(out, 'wb').write(d[:base])
    print('engine: %d bytes of %s -> %s' % (base, src, out))


if __name__ == '__main__':
    if sys.argv[1] == '--engine':
        engine(sys.argv[2], sys.argv[3])
        sys.exit(0)
    d, base, libs, files = read(sys.argv[1])
    if len(sys.argv) == 4:
        for name, off, ln, w in files:
            if name.lower() == sys.argv[2].lower():
                open(sys.argv[3], 'wb').write(d[base + off:base + off + ln])
                sys.exit(0)
        sys.exit('no %s' % sys.argv[2])
    print('libraries:', libs)
    for name, off, ln, w in files:
        print('%-24s %10d  at 0x%08X  lib %d' % (name, ln, base + off, w))
