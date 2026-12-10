#!/usr/bin/env python3
"""tasm-nx (2026-12-10, the user: "coba analisa cara optimasi dari port TASM Wii U"): read a Wii U RPX / RPL (big-endian
ELF, sections zlib-compressed with flag 0x08000000).

  wiiu_rpl.py <file> sections
  wiiu_rpl.py <file> symbols [regex]          functions and objects by name (address, size, section)
  wiiu_rpl.py <file> dump <out dir>            every section, decompressed, as <index>_<name>.bin

The files are game code: keep what this writes out of the repository (out/ is ignored)."""
import os
import re
import struct
import sys
import zlib

RPL_ZLIB = 0x08000000


class Rpl:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        d = self.d
        assert d[2:4] == b'LF' and d[5] == 2, 'not a big-endian ELF'  # (the extract reads 7F 4D: one bit off)
        (self.shoff,) = struct.unpack_from('>I', d, 0x20)
        self.shentsize, self.shnum, self.shstrndx = struct.unpack_from('>HHH', d, 0x2E)
        self.sh = []
        for i in range(self.shnum):
            name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from(
                '>10I', d, self.shoff + i * self.shentsize)
            self.sh.append(dict(name=name, type=typ, flags=flags, addr=addr, off=off, size=size, link=link, info=info,
                                entsize=entsize))
        names = self.data(self.shstrndx)
        for s in self.sh:
            s['sname'] = names[s['name']:names.index(b'\0', s['name'])].decode('latin-1') if s['size'] or True else ''

    def data(self, i):
        s = self.sh[i]
        if s['type'] == 8 or not s['size']:  # NOBITS
            return b''
        raw = self.d[s['off']:s['off'] + s['size']]
        if s['flags'] & RPL_ZLIB:
            return zlib.decompress(raw[4:])
        return raw

    def symbols(self):
        out = []
        for i, s in enumerate(self.sh):
            if s['type'] != 2:  # SYMTAB
                continue
            syms, strs = self.data(i), self.data(s['link'])
            for k in range(0, len(syms), 16):
                name, value, size, info, other, shndx = struct.unpack_from('>IIIBBH', syms, k)
                if not name:
                    continue
                n = strs[name:strs.index(b'\0', name)].decode('latin-1')
                out.append((value, size, info & 15, shndx, n))
        return out


def main():
    r = Rpl(sys.argv[1])
    cmd = sys.argv[2]
    if cmd == 'sections':
        for i, s in enumerate(r.sh):
            print('%3d %-24s type %08X flags %08X addr %08X size %8d' % (i, s['sname'], s['type'], s['flags'], s['addr'],
                                                                         s['size']))
    elif cmd == 'symbols':
        rx = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
        syms = r.symbols()
        print('%d symbols' % len(syms), file=sys.stderr)
        for value, size, typ, shndx, n in sorted(syms):
            if rx and not rx.search(n):
                continue
            print('%08X %6d %s %s' % (value, size, {1: 'obj', 2: 'fn'}.get(typ, str(typ)), n))
    elif cmd == 'dump':
        os.makedirs(sys.argv[3], exist_ok=True)
        for i, s in enumerate(r.sh):
            b = r.data(i)
            if b:
                with open(os.path.join(sys.argv[3], '%02d_%s.bin' % (i, s['sname'].strip('.') or 'x')), 'wb') as f:
                    f.write(b)


if __name__ == '__main__':
    main()
