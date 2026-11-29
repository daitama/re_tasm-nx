#!/usr/bin/env python3
"""tasm-nx (2026-11-29): a small database of the generated functions in an address range (default: TASM's Direct3D
library, 0x827C0000-0x82800000), for finding Renut's hook functions by what they do.

For each function: its size in guest instructions, the imports it calls (kernel / XAM by name), the functions it calls,
its callers, and the aligned D-form displacements it uses with a non-r1 base (device field offsets show up here).
Read from app/generated (the `// insn` comments and the calls in each function body) and out/renut_image.bin.

  python tools/tasm_d3d_db.py [--lo 827C0000 --hi 82800000] [--out out/renut_map/d3d_db.json]
  python tools/tasm_d3d_db.py --query sub_827EA2C0          one function, readable
  python tools/tasm_d3d_db.py --imports VdSwap              functions calling an import
  python tools/tasm_d3d_db.py --field 12812                 functions using a displacement
"""
import argparse
import glob
import json
import os
import re
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = 0x82000000
FUNC = re.compile(r'^\s*(?:PPC_FUNC_IMPL|DEFINE_REX_FUNC|REX_FUNC_IMPL)\(\s*(?:__imp__)?(sub_[0-9A-F]{8})')
CALL = re.compile(r'\b(?:__imp__)?(sub_[0-9A-F]{8}|__imp__[A-Za-z]\w*)\(ctx')
IMP = re.compile(r'\b__imp__([A-Za-z]\w*)\(')
INSN = re.compile(r'//\s*(?:0x)?([0-9A-Fa-f]{8})[: ]')


def build(lo, hi, gen, image):
    img = open(image, 'rb').read()
    funcs = {}
    cur = None
    for path in sorted(glob.glob(os.path.join(gen, '*_recomp.*.cpp'))):
        for line in open(path, encoding='utf-8', errors='replace'):
            m = FUNC.match(line)
            if m:
                cur = m.group(1)
                funcs[cur] = {'calls': set(), 'imports': set()}
                continue
            if cur is None:
                continue
            for c in CALL.findall(line):
                if c.startswith('sub_'):
                    funcs[cur]['calls'].add(c)
            for c in IMP.findall(line):
                if not c.startswith('sub_'):
                    funcs[cur]['imports'].add(c)
    starts = sorted(int(k[4:], 16) for k in funcs)
    callers = {}
    for k, v in funcs.items():
        for c in v['calls']:
            callers.setdefault(c, set()).add(k)
    db = {}
    for i, s in enumerate(starts):
        if not lo <= s < hi:
            continue
        end = starts[i + 1] if i + 1 < len(starts) else s + 4
        end = min(end, s + 0x4000)
        disp = {}
        for a in range(s, end, 4):
            w = struct.unpack_from('>I', img, a - BASE)[0]
            op = w >> 26
            if op in (32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 44, 45, 48, 49, 50, 51, 52, 53, 54, 55, 58, 62) \
                    and (w >> 16) & 31 not in (1,):
                d = w & 0xFFFF
                if d >= 0x8000:
                    continue
                if d % 4 == 0 and d >= 64:
                    disp[d] = disp.get(d, 0) + 1
            if op == 14 and (w >> 16) & 31 == 0:  # li
                pass
        name = 'sub_%08X' % s
        f = funcs[name]
        db[name] = {'size': (end - s) // 4, 'imports': sorted(f['imports']), 'calls': sorted(f['calls']),
                    'callers': sorted(callers.get(name, ())), 'disp': {str(k): v for k, v in sorted(disp.items())}}
    return db


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--lo', default='827C0000')
    ap.add_argument('--hi', default='82800000')
    ap.add_argument('--gen', default=os.path.join(ROOT, 'app', 'generated'))
    ap.add_argument('--image', default=os.path.join(ROOT, 'out', 'renut_image.bin'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'renut_map', 'd3d_db.json'))
    ap.add_argument('--query')
    ap.add_argument('--imports')
    ap.add_argument('--field', type=int)
    ap.add_argument('--rebuild', action='store_true')
    a = ap.parse_args()
    if a.rebuild or not os.path.exists(a.out):
        db = build(int(a.lo, 16), int(a.hi, 16), a.gen, a.image)
        os.makedirs(os.path.dirname(a.out), exist_ok=True)
        json.dump(db, open(a.out, 'w'), indent=0)
        print(f'{len(db)} functions -> {a.out}')
    db = json.load(open(a.out))
    if a.query:
        f = db[a.query]
        print(a.query, 'size', f['size'], 'insns')
        print('  imports:', ', '.join(f['imports']))
        print('  calls:  ', ', '.join(f['calls']))
        print('  callers:', len(f['callers']), ', '.join(f['callers'][:12]))
        print('  fields: ', ', '.join(f'{k}x{v}' for k, v in f['disp'].items()))
    if a.imports:
        for k, f in db.items():
            if a.imports in f['imports']:
                print(k, 'size', f['size'], 'callers', len(f['callers']))
    if a.field is not None:
        for k, f in db.items():
            if str(a.field) in f['disp']:
                print(k, 'size', f['size'], 'uses', f['disp'][str(a.field)], 'callers', len(f['callers']))


if __name__ == '__main__':
    main()
