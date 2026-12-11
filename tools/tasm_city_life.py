#!/usr/bin/env python3
"""tasm-nx (2026-12-10, the city's frame rate): fewer people and cars in the city, a shorter detail distance of its
tiles, and the options for the game's post effects. The calls of app/src/cpu/tasm_city_life.cpp and tasm_gpu_test.cpp
(which say what and why) in the generated code.

  python tools/tasm_city_life.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. Each call sits on an existing line,
which ends in the mark: no line is added, so the PGO profile (each function keyed by its line) still fits the file."""
import argparse
import glob
import os
import re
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
    # The menus' buttons (src/cpu/tasm_menu_buttons.cpp): A selects and B goes back. The input API's readers of a logic
    # input (r3: the input; GetInput, IsInputDown, IsInputUp, the delta), at their first line.
    ('sub_827AB890', '\tr11.s64 = -2100035584;',
     ' { extern uint32_t TasmMenuInputAt(uint32_t, uint32_t, uint32_t); ctx.r3.u64 = TasmMenuInputAt(ctx.r3.u32, 0, uint32_t(ctx.lr)); }'),
    ('sub_827AB8C8', '\tr11.s64 = -2100035584;',
     ' { extern uint32_t TasmMenuInputAt(uint32_t, uint32_t, uint32_t); ctx.r3.u64 = TasmMenuInputAt(ctx.r3.u32, 1, uint32_t(ctx.lr)); }'),
    ('sub_827ABCC0', '\tr11.s64 = -2100035584;',
     ' { extern uint32_t TasmMenuInputAt(uint32_t, uint32_t, uint32_t); ctx.r3.u64 = TasmMenuInputAt(ctx.r3.u32, 2, uint32_t(ctx.lr)); }'),
    ('sub_827ABD20', '\tr11.s64 = -2100035584;',
     ' { extern uint32_t TasmMenuInputAt(uint32_t, uint32_t, uint32_t); ctx.r3.u64 = TasmMenuInputAt(ctx.r3.u32, 3, uint32_t(ctx.lr)); }'),
    # Two more readers of a logic input in the same table (slots 128 and 144): pressed this frame (the current value
    # set, the last frame's not) and the change since the last frame. The apartment's choices read these.
    ('sub_827AB928', '\tr11.s64 = -2100035584;',
     ' { extern uint32_t TasmMenuInputAt(uint32_t, uint32_t, uint32_t); ctx.r3.u64 = TasmMenuInputAt(ctx.r3.u32, 4, uint32_t(ctx.lr)); }'),
    ('sub_827AB988', '\tr11.s64 = -2100035584;',
     ' { extern uint32_t TasmMenuInputAt(uint32_t, uint32_t, uint32_t); ctx.r3.u64 = TasmMenuInputAt(ctx.r3.u32, 5, uint32_t(ctx.lr)); }'),
    # Their icons: the input manager's tag refresh reads each prompt tag's input (r5) and asks for its button's icon.
    ('sub_8249E528', '\tctx.r5.u64 = REX_LOAD_D_U32(r31.u32, -4);',
     ' { extern uint32_t TasmMenuInput(uint32_t); ctx.r5.u64 = TasmMenuInput(ctx.r5.u32); }'),
    ('sub_8249E528', 'loc_8249E578:',
     ' { extern void TasmMenuTagSeen(uint8_t*, uint32_t); TasmMenuTagSeen(base, r31.u32); }'),
]

# The renderer's reads of the camera's post effect switches (src/cpu/tasm_gpu_test.cpp TasmPostFxFlags): every 32-bit
# load of the word in these functions (the camera +892, or +392 of its post block), in the generated function and in
# its machine copies (app/generated/hot: the f_ and o_ bodies, also where a copy sits inside another function's copy).
# sub_8283C228 makes the frame's copy of the post block (the switches at +16) that the opaque post effects read
# (sub_8282DA90: SSAO only with 0x10000). The copies lose the calls when they are made again: tasm_patched.h names
# these functions, so the next copies leave them out.
PFX_FUNCS = {'sub_8282E378': 392, 'sub_8282C428': 392, 'sub_82843338': 392, 'sub_82840B58': 892,
             'sub_8283C228': 892}
PFX_TAIL = ' { extern uint32_t TasmPostFxFlags(uint32_t); %s.u64 = TasmPostFxFlags(%s.u32); }' + MARK.rstrip('\n')
# In a machine copy (inside its namespace) the call names the global function, declared once above the namespace.
PFX_HOT_TAIL = ' { %s.u64 = ::TasmPostFxFlags(%s.u32); }' + MARK.rstrip('\n')
PFX_HOT_DECL = 'extern "C" uint32_t TasmPostFxFlags(uint32_t);' + MARK


def pfx(t, off, on, hot=False):
    rx = re.compile(r'^(\t(\S+)\.u64 = REX_LOAD_D_U32\([^,()]+, %d\);)(.*)$' % off, re.M)

    def one(m):
        tail = (PFX_HOT_TAIL if hot else PFX_TAIL) % (m.group(2), m.group(2))
        if m.group(3) not in ('', tail):
            sys.exit('tasm_city_life: unexpected text after a load: %r' % m.group(0))
        return m.group(1) + (tail if on else '')
    return rx.sub(one, t)


def pfx_hot(gen, on):
    for path in sorted(glob.glob(os.path.join(gen, 'hot', 'n_*.h'))):
        with open(path, encoding='utf-8', newline='') as f:
            text = f.read()
        new = text.replace(PFX_HOT_DECL, '')
        for name, off in PFX_FUNCS.items():
            head = re.compile(r'^[^\n;]*\b[fo]_%s\(PPCContext[^\n;]*\{\n' % name, re.M)
            pos = 0
            while True:
                m = head.search(new, pos)
                if not m:
                    break
                end = new.index('\n}\n', m.end())
                new = new[:m.end()] + pfx(new[m.end():end], off, on, True) + new[end:]
                pos = new.index('\n}\n', m.end()) + 3
        if '::TasmPostFxFlags(' in new:
            at = new.index('namespace banjo::hot::')
            new = new[:at] + PFX_HOT_DECL + new[at:]
        if new != text:
            with open(path, 'w', encoding='utf-8', newline='') as f:
                f.write(new)
            print('post effects in %s: %s' % (os.path.basename(path), 'written' if on else 'restored'))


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
    for name, off in PFX_FUNCS.items():
        edit(a.gen, name, lambda t, o=off: pfx(t, o, a.guard))
    pfx_hot(a.gen, a.guard)
