#!/usr/bin/env python3
"""tasm-nx (2026-12-10, the city's frame rate): fewer people and cars in the city, and a shorter detail distance of its
tiles. The calls of app/src/cpu/tasm_city_life.cpp (which says what and why) in the generated code.

  python tools/tasm_city_life.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. Each call sits on an existing line,
which ends in the mark: no line is added, so the PGO profile (each function keyed by its line) still fits the file."""
import argparse
import sys

from tasm_job_queue import edit

MARK = ' // tasm-nx city life\n'
# (function, the existing line the call is put on, the call)
SPOTS = [
    ('sub_823B2C78', 'loc_823B3474:',
     ' { extern void TasmCityLifeLimits(uint8_t*, uint32_t); TasmCityLifeLimits(base, r31.u32); }'),
    # The city tiles' detail distances (squared), loaded from the tile manager before they are copied to every tile.
    ('sub_8298F190', '\tcr6.compare<int32_t>(l_r7.s32, 4, xer);',
     ' { extern void TasmCityDetail(uint8_t*, uint32_t, double*, double*, double*, double*); '
     'TasmCityDetail(base, l_r3.u32, &l_f9.f64, &l_f13.f64, &l_f12.f64, &l_f11.f64); }'),
    # The renderer's reads of the camera's post effect switches (src/cpu/tasm_gpu_test.cpp TasmPostFxFlags).
    ('sub_8282E378', '\tr11.u64 = REX_LOAD_D_U32(ctx.r4.u32, 392);',
     ' { extern uint32_t TasmPostFxFlags(uint32_t); r11.u64 = TasmPostFxFlags(r11.u32); }'),
    ('sub_8282C428', '\tr11.u64 = REX_LOAD_D_U32(ctx.r4.u32, 392);',
     ' { extern uint32_t TasmPostFxFlags(uint32_t); r11.u64 = TasmPostFxFlags(r11.u32); }'),
    ('sub_82843338', '\tr29.u64 = REX_LOAD_D_U32(r25.u32, 392);',
     ' { extern uint32_t TasmPostFxFlags(uint32_t); r29.u64 = TasmPostFxFlags(r29.u32); }'),
    # The renderer's copy of the camera's post block for the frame (its switches at +16), which the opaque post effects
    # (sub_8282DA90: SSAO when 0x10000) and the composite read.
    ('sub_8283C228', '\tctx.r10.u64 = REX_LOAD_D_U32(ctx.r9.u32, 892);',
     ' { extern uint32_t TasmPostFxFlags(uint32_t); ctx.r10.u64 = TasmPostFxFlags(ctx.r10.u32); }'),
    ('sub_82840B58', '\tctx.r10.u64 = REX_LOAD_D_U32(r11.u32, 892);',
     ' { extern uint32_t TasmPostFxFlags(uint32_t); ctx.r10.u64 = TasmPostFxFlags(ctx.r10.u32); }'),
]


def strip(t, line, call):
    return t.replace(line + call + MARK, line + '\n')


def put(t, line, call):
    anchor = '\n' + line + '\n'
    if t.count(anchor) != 1:
        sys.exit('tasm_city_life: not found once: %r' % anchor)
    return t.replace(anchor, '\n' + line + call + MARK)


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--guard', action='store_true')
    mode.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    for name, line, call in SPOTS:
        if a.guard:
            edit(a.gen, name, lambda t, l=line, c=call: put(strip(t, l, c), l, c))
        else:
            edit(a.gen, name, lambda t, l=line, c=call: strip(t, l, c))
