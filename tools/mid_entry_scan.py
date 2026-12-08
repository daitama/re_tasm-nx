#!/usr/bin/env python3
"""tasm-nx (2026-12-01): code pointers stored in data that land INSIDE a generated function, right after a terminator
(blr / bctr / unconditional b). Such an address is almost always a function the analysis absorbed into the one before
it (the console's "Call to invalid or unregistered function at guest address 0x829419B8": a vtable slot pointing past
sub_82941900's tail bctr). tools/pointer_fixpoint.py only looks at pointers into unclaimed gaps, so it never saw them.

  python tools/mid_entry_scan.py [--image out/renut_image.bin]

Prints one line per candidate: address, the function it is inside, the terminator before it, data references (and
how many of the neighbouring words are function starts too: a vtable)."""
import argparse, bisect, glob, os, re, struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(ROOT, 'app', 'generated')
BASE = 0x82000000


def code_range():
    for path in glob.glob(os.path.join(GEN, '*pch.h')) + glob.glob(os.path.join(GEN, '*init.cpp')):
        text = open(path, errors='replace').read()
        b = re.search(r'(?:REX_CODE_BASE|code_base\s*=)\s*0x([0-9A-Fa-f]+)', text)
        s = re.search(r'(?:REX_CODE_SIZE|code_size\s*=)\s*0x([0-9A-Fa-f]+)', text)
        if b and s:
            return int(b.group(1), 16), int(b.group(1), 16) + int(s.group(1), 16)
    raise SystemExit('no code range in app/generated')


def starts():
    out = set()
    for path in glob.glob(os.path.join(GEN, '*recomp*.cpp')):
        out.update(int(m, 16) for m in re.findall(r'^DEFINE_REX_FUNC\(sub_([0-9A-F]+)\)', open(path, errors='replace').read(), re.M))
    return sorted(out)


def terminator(w):
    if w in (0x4E800020, 0x4E800420):
        return 'blr' if w == 0x4E800020 else 'bctr'
    if (w >> 26) == 18 and (w & 3) == 0:
        return 'b'
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--image', default=os.path.join(ROOT, 'out', 'renut_image.bin'))
    a = ap.parse_args()
    img = open(a.image, 'rb').read()
    lo, hi = code_range()
    fs = starts()
    fset = set(fs)
    word = lambda addr: struct.unpack_from('>I', img, addr - BASE)[0]
    refs = {}
    for off in range(0, len(img) - 3, 4):
        addr = BASE + off
        if lo <= addr < hi:
            continue
        v = struct.unpack_from('>I', img, off)[0]
        if lo <= v < hi and not (v & 3) and v not in fset:
            refs.setdefault(v, []).append(addr)
    rows = []
    for v, where in refs.items():
        i = bisect.bisect_right(fs, v) - 1
        if i < 0:
            continue
        t = terminator(word(v - 4))
        if not t or word(v) == 0:
            continue
        neighbours = sum(1 for w in where for d in (-4, 4)
                         if 0 <= w + d - BASE < len(img) - 3 and word(w + d) in fset)
        rows.append((v, fs[i], t, where, neighbours))
    for v, f, t, where, n in sorted(rows):
        print(f'0x{v:08X} inside sub_{f:08X} after {t:4s} refs {len(where)} '
              f'({", ".join(f"0x{w:08X}" for w in where[:3])}) vtable-neighbours {n}')
    print(f'{len(rows)} candidates')


if __name__ == '__main__':
    main()
