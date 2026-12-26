#!/usr/bin/env python3
"""Unpack the player's own Road Rash image (.cue or .iso) into a folder, as Windows sees the disc.

The disc is one data track of raw 2352-byte sectors (MODE2/2352, form 1: the
2048 user bytes start at 24; MODE1/2352 discs, at 16, work too). Every file the
ISO 9660 directory lists is written from its sectors.

    py -3 tools/disc.py "Road Rash.cue" work\\disc
"""
import os
import re
import struct
import sys


class Disc:
    def __init__(self, cue):
        self.sector = 2352
        if cue.lower().endswith('.iso'):               # 2048-byte sectors, nothing around them
            self.sector, self.user, self.f = 2048, 0, open(cue, 'rb')
            return
        m = re.search(r'FILE\s+"([^"]+)"\s+BINARY\s+TRACK\s+01\s+MODE([12])/2352', open(cue, encoding='latin-1').read())
        if not m:
            sys.exit('%s: a first track of MODE1/2352 or MODE2/2352 is expected' % cue)
        path = os.path.join(os.path.dirname(os.path.abspath(cue)), m.group(1))
        self.user = 16 if m.group(2) == '1' else 24
        self.f = open(path, 'rb')

    def read(self, lba, size):
        out = []
        for i in range((size + 2047) // 2048):
            self.f.seek((lba + i) * self.sector + self.user)
            out.append(self.f.read(2048))
        return b''.join(out)[:size]


def walk(disc, lba, size, rel):
    """(path, first sector, bytes) of every file; a directory has bytes None."""
    data = disc.read(lba, size)
    i = 0
    while i < len(data):
        n = data[i]
        if n == 0:                                     # records never cross a sector
            i = (i // 2048 + 1) * 2048
            continue
        r = data[i:i + n]
        i += n
        ext, sz = struct.unpack('<I', r[2:6])[0], struct.unpack('<I', r[10:14])[0]
        name = r[33:33 + r[32]]
        if name in (b'\0', b'\1'):
            continue
        name = name.decode('latin-1').split(';')[0]
        if name in ('.', '..') or re.search(r'[\\/:]', name):   # never outside the folder
            sys.exit('bad file name on the disc: %r' % name)
        path = os.path.join(rel, name)
        if r[25] & 2:
            yield path, ext, None
            yield from walk(disc, ext, sz, path)
        else:
            yield path, ext, sz


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    disc, out = Disc(sys.argv[1]), sys.argv[2]
    pvd = disc.read(16, 2048)
    if pvd[1:6] != b'CD001':
        sys.exit('no ISO 9660 volume in the first track')
    os.makedirs(out, exist_ok=True)
    n = 0
    for rel, ext, size in walk(disc, struct.unpack('<I', pvd[158:162])[0], struct.unpack('<I', pvd[166:170])[0], ''):
        path = os.path.join(out, rel)
        if size is None:
            os.makedirs(path, exist_ok=True)
            continue
        with open(path, 'wb') as f:
            f.write(disc.read(ext, size))
        n += 1
    print('%d files -> %s' % (n, out))


if __name__ == '__main__':
    main()
