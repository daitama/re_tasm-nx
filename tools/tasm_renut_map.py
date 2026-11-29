#!/usr/bin/env python3
"""tasm-nx (2026-11-29): the first part of moving Renut's Direct3D hooks to The Amazing Spider-Man (XDK 2.0.21076).

The template is deadpool-nx (github.com/BanhMi93P/deadpool-nx, XDK 2.0.21173, its DEADPOOL_RENUT_HOOK blocks at the end of
app/src/renut_engine/gpu/d3d/hooks/*.cpp and its d3d.h device layout), not the base's Katamari hooks (XDK 2.0.5632):
TASM's Direct3D code uses Deadpool's device offsets (the 0x6080 allocation at 0x827DD924; IndexBuffer 12812,
RenderTargets 12816, DepthStencil 12832, strides 12904, CreationThreadId 11016, BehaviorFlags 24392 all present in
TASM's D3D code, Katamari's offsets for the same fields absent; docs/tasm-notes.md).

What this places, with its evidence:
  - TASM's render and sampler state tables ({getter, setter, default} records, 12 bytes): 0x82C68690 (101 records) and
    0x82C68B50 (20 records), the only runs of exactly N&B's / Katamari's / Deadpool's counts whose getters and setters
    are all function starts in TASM's Direct3D code (0x827DDDD8-0x827E1768); render states 44 / 45 default to 1.0f
    (PointSize / PointSizeMin), as in the other games.
  - every Deadpool SetRenderStateHook<N> / GetRenderStateHook<N> / SetSamplerStateHook<N> / GetSamplerStateHook<N> at
    TASM's table record N. Deadpool -> TASM address differences over these anchors change only five times (0x5B72A8 ..
    0x5B6CA8): the same function order with a few size changes, which supports the index pairing.
  - the other hooks are listed with no TASM address: neither the anchors' differences nor local alignment nor the base's
    signature tables (xdk_sigmatch.py, XDK 5632 / 6534: "not found") place them; each needs its function found by what
    it does (docs/tasm-notes.md, "Renut hooks").

  python tools/tasm_renut_map.py [--deadpool <deadpool-nx checkout>] [--out out/renut_map/tasm_hook_map.txt]
"""
import argparse
import os
import re
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = 0x82000000
RENDER_TABLE, RENDER_N = 0x82C68690, 101
SAMPLER_TABLE, SAMPLER_N = 0x82C68B50, 20
HOOK = re.compile(r'DEADPOOL_RENUT_HOOK(?:_RAW)?\(sub_([0-9A-F]{8})(?:,\s*([^)]*\)?[^;)]*))?')
STATE = re.compile(r'(Set|Get)(Render|Sampler)StateHook<(\d+)>')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--deadpool', default=os.path.join(ROOT, '..', 'refs', 'deadpool-nx'))
    ap.add_argument('--image', default=os.path.join(ROOT, 'out', 'renut_image.bin'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'renut_map', 'tasm_hook_map.txt'))
    args = ap.parse_args()
    img = open(args.image, 'rb').read()

    def record(table, i):
        return struct.unpack_from('>III', img, table - BASE + 12 * i)

    hooks_dir = os.path.join(args.deadpool, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
    placed, open_ = [], []
    for fn in sorted(os.listdir(hooks_dir)):
        for line in open(os.path.join(hooks_dir, fn), encoding='utf-8', errors='replace'):
            m = HOOK.search(line)
            if not m:
                continue
            dp = int(m.group(1), 16)
            note = line.split('//', 1)[1].strip() if '//' in line else ''
            s = STATE.search(line)
            if s:
                table, n = (RENDER_TABLE, RENDER_N) if s.group(2) == 'Render' else (SAMPLER_TABLE, SAMPLER_N)
                i = int(s.group(3))
                assert i < n, line
                tasm = record(table, i)[0 if s.group(1) == 'Get' else 1]
                placed.append((fn, dp, tasm, f'{s.group(2).lower()} state {i} {s.group(1).lower()}ter', note))
            else:
                open_.append((fn, dp, (m.group(2) or 'RAW').strip(), note))

    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, 'w', encoding='utf-8') as f:
        f.write(f'# tools/tasm_renut_map.py: {len(placed)} placed by the state tables, {len(open_)} open\n')
        f.write('# file deadpool_addr tasm_addr evidence // deadpool note\n')
        for fn, dp, tasm, ev, note in placed:
            f.write(f'{fn} {dp:08X} {tasm:08X} {ev} // {note}\n')
        f.write('# open: file deadpool_addr handler // note\n')
        for fn, dp, h, note in open_:
            f.write(f'{fn} {dp:08X} ? {h} // {note}\n')
    print(f'{len(placed)} hooks placed by the state tables, {len(open_)} open -> {args.out}')


if __name__ == '__main__':
    main()
