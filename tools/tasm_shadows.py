#!/usr/bin/env python3
"""tasm-nx (2026-12-08, the city's frame rate): the sun's two far shadow cascades drawn in turns. The calls of
app/src/cpu/tasm_shadows.cpp (which says what and why) in the generated code.

  python tools/tasm_shadows.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. Every added line ends in the mark."""
import argparse
import sys

from tasm_job_queue import edit

MARK = ' // tasm-nx shadows\n'


def strip(t):
    return ''.join(l for l in t.splitlines(True) if not l.endswith(MARK))


def put(t, anchor, line, after=False):
    if t.count(anchor) != 1:
        sys.exit('tasm_shadows: not found once: %r' % anchor)
    at = t.index(anchor) + (len(anchor) if after else 0)
    return t[:at] + line + MARK + t[at:]


EDITS = {
    'sub_82904C40': lambda t: put(t, '\nloc_82905230:\n', '\t{ extern void TasmShadowSetup(uint8_t*, uint32_t, uint32_t); '
                                  'TasmShadowSetup(base, r27.u32, r25.u32); }', after=True),
    'sub_82A676A8': lambda t: put(t, '\t// bl 0x829c6dc8\n', '\textern bool TasmShadowDraws(uint8_t*, uint32_t); '
                                  'if (TasmShadowDraws(base, r30.u32))', after=True),
    'sub_827F6B98': lambda t: put(t, '\t// mflr r12\n', '\t{ extern bool TasmShadowBegin(uint8_t*, uint32_t); '
                                  'if (TasmShadowBegin(base, ctx.r4.u32)) return; }'),
    'sub_827F6458': lambda t: put(t, '\t// mflr r12\n', '\t{ extern bool TasmShadowEnd(); if (TasmShadowEnd()) return; }'),
}

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--guard', action='store_true')
    mode.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    for name, change in EDITS.items():
        edit(a.gen, name, (lambda t, c=change: c(strip(t))) if a.guard else strip)
