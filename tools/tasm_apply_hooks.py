#!/usr/bin/env python3
"""tasm-nx (2026-11-29): moves the Deadpool (XDK 2.0.21173) Renut hooks merged into app/src/renut_engine/gpu/d3d/hooks to
The Amazing Spider-Man's functions.

Map: out/renut_map/tasm_hook_map.txt (tools/tasm_renut_map.py: the state tables) and tools/tasm_hook_map_hand.txt (by
hand, with evidence). For every DEADPOOL_RENUT_HOOK / DEADPOOL_RENUT_HOOK_RAW(sub_<Deadpool address>):
  - placed: the address becomes TASM's, the line keeps a `// TASM: Deadpool sub_X` note (idempotent: a line that has it
    is left alone);
  - a Deadpool address the hand map lists twice (EndVertices / EndIndexedVertices: TASM keeps two copies of the function
    Deadpool's linker folded) gets a second hook line with the same handler;
  - not placed (no TASM address, or a "?" candidate): the hook is compiled out (#if 0 ... #endif around the macro line,
    and around a RAW hook's body), with the reason.
Prints what it did; --check changes nothing and fails when a Deadpool address is still bound.

  python tools/tasm_apply_hooks.py [--check]
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
HOOK = re.compile(r'^(\s*)DEADPOOL_RENUT_HOOK(_RAW)?\(sub_([0-9A-F]{8})')
NOTE = '// TASM: Deadpool sub_'


def load_map():
    m, why = {}, {}
    for line in open(os.path.join(ROOT, 'out', 'renut_map', 'tasm_hook_map.txt'), encoding='utf-8'):
        if line.startswith('#'):
            continue
        p = line.split()
        if len(p) >= 3 and p[2] != '?':
            m.setdefault(p[1].upper(), []).append(p[2].upper())
    for line in open(os.path.join(ROOT, 'tools', 'tasm_hook_map_hand.txt'), encoding='utf-8'):
        if line.startswith('#') or not line.strip():
            continue
        p = line.split()
        dp, tasm, name = p[0].upper(), p[1].upper(), p[2]
        if name.endswith('?'):
            why[dp] = f'{name} is only a candidate (tools/tasm_hook_map_hand.txt)'
            continue
        if tasm not in m.get(dp, []):
            m.setdefault(dp, []).append(tasm)
    return m, why


def raw_body_end(lines, i):
    """Index of the line closing the RAW hook body that opens on line i."""
    depth, started = 0, False
    for j in range(i, len(lines)):
        for ch in lines[j]:
            if ch == '{':
                depth += 1
                started = True
            elif ch == '}':
                depth -= 1
        if started and depth == 0:
            return j
    raise SystemExit(f'unbalanced RAW hook at line {i + 1}')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    m, why = load_map()
    bad = 0
    for fn in sorted(os.listdir(HOOKS)):
        if not fn.endswith('.cpp'):
            continue
        path = os.path.join(HOOKS, fn)
        raw = open(path, 'rb').read().decode('utf-8')
        crlf = '\r\n' in raw
        lines = raw.replace('\r\n', '\n').split('\n')
        out, i, moved, dup, off = [], 0, 0, 0, 0
        while i < len(lines):
            line = lines[i]
            h = HOOK.match(line)
            if not h or NOTE in line or line.lstrip().startswith('//') or (out and out[-1].startswith('#if 0  // tasm-nx')):
                out.append(line)
                i += 1
                continue
            indent, is_raw, dp = h.group(1), bool(h.group(2)), h.group(3)
            targets = m.get(dp, [])
            if not targets:
                reason = why.get(dp, 'no TASM address (tools/tasm_hook_map_hand.txt, "Open")')
                end = raw_body_end(lines, i) if is_raw else i
                out.append(f'#if 0  // tasm-nx: Deadpool sub_{dp} not bound: {reason}')
                out.extend(lines[i:end + 1])
                out.append('#endif')
                off += 1
                i = end + 1
                continue
            if a.check:
                bad += 1
            first = line.replace(f'sub_{dp}', f'sub_{targets[0]}', 1).rstrip() + f'  {NOTE}{dp}'
            out.append(first)
            moved += 1
            if len(targets) > 1:
                if is_raw:
                    raise SystemExit(f'{fn}: a RAW hook with two TASM addresses (sub_{dp}): handle by hand')
                for t in targets[1:]:
                    out.append(line.replace(f'sub_{dp}', f'sub_{t}', 1).rstrip() + f'  {NOTE}{dp} (second copy)')
                    dup += 1
            i += 1
        text = '\n'.join(out)
        # A RAW hook's body calls the original through __imp__sub_<address>: moved with its hook (single TASM address).
        for dp, targets in m.items():
            if len(targets) == 1 and f'__imp__sub_{dp}' in text:
                text = text.replace(f'__imp__sub_{dp}', f'__imp__sub_{targets[0]}')
                moved += 0
        if crlf:
            text = text.replace('\n', '\r\n')
        if not a.check and text != raw:
            open(path, 'wb').write(text.encode('utf-8'))
        if moved or dup or off:
            print(f'{fn}: {moved} moved, {dup} second copies, {off} compiled out')
    if a.check and bad:
        print(f'{bad} hooks still at Deadpool addresses')
        sys.exit(1)


if __name__ == '__main__':
    main()
