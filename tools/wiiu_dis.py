#!/usr/bin/env python3
"""tasm-nx (2026-12-10): disassemble one function of a Wii U RPX / RPL by its symbol (devkitPPC's powerpc-eabi-objdump),
with each relocated load or address shown as its target: the symbol's name, or the float / word it points at.

  wiiu_dis.py <file> <symbol regex> [max functions]

What it prints is game code: read it, keep it out of the repository."""
import os
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wiiu_rpl import Rpl  # noqa: E402

OBJDUMP = r'C:\devkitPro\devkitPPC\bin\powerpc-eabi-objdump.exe'


def main():
    r = Rpl(sys.argv[1])
    rx = re.compile(sys.argv[2])
    limit = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    syms = r.symbols()
    # every section's address range and data (for the targets)
    secs = []
    for i, s in enumerate(r.sh):
        if s['addr'] and s['type'] in (1, 8) and s['addr'] < 0xC0000000:
            dd = r.data(i)
            secs.append((s['addr'], s['addr'] + max(len(dd), s['size']), i, dd))

    def at(addr):
        for lo, hi, i, d in secs:
            if lo <= addr < hi:
                return i, d, addr - lo
        return None, None, None

    names = {}
    for value, size, typ, shndx, n in syms:
        if typ in (1, 2) and value:
            names.setdefault(value, n)
    sym_by_index = []
    for i, s in enumerate(r.sh):
        if s['type'] == 2:
            d = r.data(i)
            strs = r.data(s['link'])
            for k in range(0, len(d), 16):
                name, value, size, info, other, shndx = struct.unpack_from('>IIIBBH', d, k)
                n = strs[name:strs.index(b'\0', name)].decode('latin-1') if name else ''
                sym_by_index.append((value, n))
    text = [i for i, s in enumerate(r.sh) if s['sname'] == '.text'][0]
    rela = {}
    for i, s in enumerate(r.sh):
        if s['type'] == 4 and s['info'] == text:
            d = r.data(i)
            for k in range(0, len(d), 12):
                off, info, add = struct.unpack_from('>IIi', d, k)
                rela[off] = (info >> 8, info & 0xFF, add)
    tlo = r.sh[text]['addr']
    tdata = r.data(text)
    shown = 0
    for value, size, typ, shndx, n in sorted(syms):
        if typ != 2 or not size or not rx.search(n):
            continue
        shown += 1
        if shown > limit:
            break
        code = tdata[value - tlo:value - tlo + size]
        with tempfile.NamedTemporaryFile(delete=False, suffix='.bin') as f:
            f.write(code)
        out = subprocess.run([OBJDUMP, '-D', '-b', 'binary', '-m', 'powerpc:750', '-EB',
                              '--adjust-vma=0x%X' % value, f.name], capture_output=True, text=True).stdout
        os.unlink(f.name)
        print('=== %08X %d %s' % (value, size, n))
        for line in out.splitlines():
            m = re.match(r'\s*([0-9a-f]+):\s+(?:[0-9a-f]{2} ){4}\s*(.*)', line)
            if not m:
                continue
            addr = int(m.group(1), 16)
            ins = m.group(2)
            note = ''
            for o in (addr, addr + 2):
                if o in rela:
                    si, typ_, add = rela[o]
                    sv, sn = sym_by_index[si]
                    tgt = sv + add
                    note = ' ; %s @%08X' % (names.get(tgt) or sn or '', tgt)
                    if True:
                        _, d, off = at(tgt)
                        if d is not None and off + 4 <= len(d):
                            w = struct.unpack_from('>I', d, off)[0]
                            fl = struct.unpack_from('>f', d, off)[0]
                            note += ' [%08X = %g]' % (tgt, fl) if 1e-6 < abs(fl) < 1e9 or w == 0 else \
                                ' [%08X word %08X]' % (tgt, w)
                        if not sn:
                            pass
                    break
            if 'bl ' in ins or ins.startswith('b '):
                mm = re.search(r'0x([0-9a-f]+)', ins)
                if mm and int(mm.group(1), 16) in names:
                    note += ' ; ' + names[int(mm.group(1), 16)]
            print('  %08X  %s%s' % (addr, ins, note))


if __name__ == '__main__':
    main()
