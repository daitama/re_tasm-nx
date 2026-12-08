#!/usr/bin/env python3
"""tasm-nx (2026-12-09, title update 2): this port's own guest addresses rewritten from the disc's program to the title update's
(tools/tu_image_map.py's map). Only on lines this port wrote: those git blame gives to a commit after the port's first (the base's
addresses are other games'). Run once; docs/tasm-notes.md item 53.
  python tools/tu_rewrite.py <map.pkl> [--write]"""
import collections
import os
import re
import subprocess
import sys

from tu_image_map import Map

TOKEN = re.compile(r'(?<![0-9A-Za-z])((?:0x|(?:__imp__|f_|o_)?sub_|TasmCull|n_|loc_|@)?)(8[23][0-9A-Fa-f]{6})(?![0-9A-Fa-f])')
OTHER = re.compile(r"(?:Deadpool|N&B|Katamari|katamari-nx: N&B|EoT|Edge of Time)(?:'s)? (?:sub_|0x)?$")
WHOLE = re.compile(r'^(tools/tasm_|app/src/cpu/tasm_|app/src/cpu/hot/localized_bulk\.txt|app/overrides\.toml|app/renut_config\.toml|app/config/renut_funcs\.toml)')
SKIP = {'tools/tu_image_map.py', 'tools/tu_rewrite.py', 'tools/tasm_hook_map_hand.txt', 'tools/tasm_renut_map.py', 'tools/tasm_d3d_db.py'}
m = Map(sys.argv[1])
write = '--write' in sys.argv
run = lambda *a: subprocess.run(a, capture_output=True, text=True, encoding='utf-8', errors='replace').stdout
first = run('git', 'rev-list', '--max-parents=0', 'HEAD').split()[0]
files = [f for f in run('git', 'diff', '--name-only', '--diff-filter=d', first, 'HEAD', '--', 'app', 'sdk', 'tools').splitlines() if f not in SKIP]
total = collections.Counter()
for f in files:
    if f.startswith('app/generated') or not re.search(r'\.(cpp|h|inc|txt|toml|py|cmake|ps1|json|hlsl|hlsli)$', f):
        continue
    raw = open(f, encoding='utf-8', errors='surrogateescape', newline='').read()
    if not TOKEN.search(raw):
        continue
    lines = raw.splitlines(True)
    if WHOLE.match(f):
        ours = set(range(len(lines)))
    else:
        blame = run('git', 'blame', '-s', '-l', '--root', 'HEAD', '--', f).splitlines()
        ours = {i for i, l in enumerate(blame) if not l.lstrip('^').startswith(first[:39])}
    c = collections.Counter()
    for i in sorted(ours):
        if i >= len(lines):
            continue

        def sub(k):
            if OTHER.search(lines[i][:k.start()]):
                c['another game'] += 1
                return k[0]
            a = int(k[2], 16)
            if a >= 0x83090000 or a < 0x82000400:
                return k[0]
            n, how = m.any(a)
            if n is None:
                c['NONE'] += 1
                print('  NONE %s:%d %s (%s): %s' % (f, i + 1, k[2], how, lines[i].strip()[:150]))
                return k[0]
            if how not in ('exact', 'section') and '--all' in sys.argv:
                print('  %s %s:%d %s -> %08X: %s' % (how, f, i + 1, k[2], n, lines[i].strip()[:110]))
            c[how.split()[0]] += 1
            s = '%08X' % n
            return k[1] + (s.lower() if k[2] != k[2].upper() else s)
        lines[i] = TOKEN.sub(sub, lines[i])
    if c:
        print(f, dict(c))
    total += c
    if write and c:
        open(f, 'w', encoding='utf-8', errors='surrogateescape', newline='').write(''.join(lines))
print('total', dict(total))
