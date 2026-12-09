#!/usr/bin/env python3
"""tasm-nx (2026-12-10, the city's frame rate): fewer people and cars in the city. The call of
app/src/cpu/tasm_city_life.cpp (which says what and why) in the generated code.

  python tools/tasm_city_life.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. The call sits on the label's own line,
which ends in the mark: no line is added, so the PGO profile (each function keyed by its line) still fits the file."""
import argparse
import sys

from tasm_job_queue import edit

MARK = ' // tasm-nx city life\n'
LABEL = 'loc_823B3474:'
CALL = ' { extern void TasmCityLifeLimits(uint8_t*, uint32_t); TasmCityLifeLimits(base, r31.u32); }'


def strip(t):
    return t.replace(LABEL + CALL + MARK, LABEL + '\n')


def put(t):
    anchor = '\n' + LABEL + '\n'
    if t.count(anchor) != 1:
        sys.exit('tasm_city_life: not found once: %r' % anchor)
    return t.replace(anchor, '\n' + LABEL + CALL + MARK)


EDITS = {'sub_823B2C78': put}

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--guard', action='store_true')
    mode.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    for name, change in EDITS.items():
        edit(a.gen, name, (lambda t, c=change: c(strip(t))) if a.guard else strip)
