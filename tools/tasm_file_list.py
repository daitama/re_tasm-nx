#!/usr/bin/env python3
"""tasm-nx (2026-12-08): app/src/tasm_file_list.h, the disc's files the game needs, for the start menu's check: names and
sizes only, nothing of their contents. $SystemUpdate and nxeart are the Xbox 360's own, not read by the game.

  python tools/tasm_file_list.py ../game/disc app/src/tasm_file_list.h"""
import os
import sys

root, out = sys.argv[1], sys.argv[2]
rows = []
for base, dirs, files in os.walk(root):
    rel = os.path.relpath(base, root).replace(os.sep, '/')
    if rel == '.':
        rel = ''
        dirs[:] = [d for d in dirs if d.lower() in ('data', 'video')]
        files = [f for f in files if f.lower() == 'default.xex']
    rows += [(rel, f, os.path.getsize(os.path.join(base, f))) for f in files]
rows.sort(key=lambda r: (r[0].lower(), r[1].lower()))
with open(out, 'w', encoding='utf-8', newline='\n') as f:
    f.write('// Made by tools/tasm_file_list.py: the disc\'s files (folder, name, size), sorted by folder.\n#pragma once\n\n'
            '#include <cstdint>\n\nstruct TasmDiscFile {\n  const char* folder;\n  const char* name;\n  uint32_t size;\n};\n\n'
            'inline constexpr TasmDiscFile kTasmDiscFiles[] = {\n')
    for r in rows:
        f.write('    {"%s", "%s", %du},\n' % r)
    f.write('};\n')
print(len(rows), 'files,', sum(r[2] for r in rows), 'bytes')
