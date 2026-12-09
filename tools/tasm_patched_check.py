#!/usr/bin/env python3
"""tasm-nx (2026-12-09): stops when a function the tasm_*.py tools patch has a machine copy, which would not have the patch
(app/src/cpu/tasm_patched.h says why), or when a tool patches a function the header does not name.
  python tools/tasm_patched_check.py --gen app/generated"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser()
ap.add_argument('--gen', required=True)
a = ap.parse_args()
with open(os.path.join(ROOT, 'app', 'src', 'cpu', 'tasm_patched.h'), encoding='utf-8') as f:
    named = set(re.findall(r'0x(82[0-9A-F]{6})', f.read()))
for tool in ('tasm_texture_heap.py', 'tasm_shadows.py', 'tasm_city_life.py'):
    with open(os.path.join(ROOT, 'tools', tool), encoding='utf-8') as f:
        missing = set(re.findall(r"^\s*'sub_(82[0-9A-F]{6})'\s*:", f.read(), re.M)) - named
    if missing:
        sys.exit('tasm_patched_check: %s patches %s, not in app/src/cpu/tasm_patched.h' % (tool, ', '.join(sorted(missing))))
bad = []
for path in glob.glob(os.path.join(a.gen, 'hot', 'n_*.h')):
    with open(path, encoding='utf-8') as f:
        for x in set(re.findall(r'f_sub_(82[0-9A-F]{6})\(', f.read())) & named:
            bad.append('sub_%s in %s' % (x, os.path.basename(path)))
if bad:
    sys.exit('tasm_patched_check: copies without their patch: ' + ', '.join(sorted(bad)))
print('tasm_patched_check: %d patched functions, none in a machine copy' % len(named))
