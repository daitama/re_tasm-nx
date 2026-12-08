#!/usr/bin/env python3
"""tasm-nx (2026-12-08, the Lizard Rampage DLC: a call through a null object while it loads).

The disc's program (version 6) lacks HUD classes the pack's level uses (HUDDLCLizardComboGauge, HUDDLCHealthMeter, ...:
they came with a title update), so those components have no object (+8 is 0). The engine's own rule for that is "not
handled" (sub_8278A920 returns 0), but an event sent to a whole object (sub_827290A0) reaches sub_82789F98 without the
look and calls through address 0. Here: sub_82789F98 returns 0 for a component without an object, in the generated
function and in its machine copy (app/generated/hot/n_82789F98.h).

Also (2026-12-09): the packs' button prompts. sub_8248BA90 gives the text system the game's 70 named buttons (a table of 60
bytes an entry at 82C76228); the packs' texts also name DASH, SNAKEZOOM, LIZARDJUMP, LIZARDATTACK and LIZARDNEXTANTENNA,
which came with the same title update, so their prompts showed no button. Its loop runs a second time over a table of
those five (TasmDlcPrompts in app/src/cpu/tasm_texture_heap.cpp).

  python tools/tasm_dlc.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. Every added line ends in the mark."""
import argparse
import os
import sys

from tasm_job_queue import edit

MARK = ' // tasm-nx dlc\n'
LOOK = ('\tif (REX_LOAD_D_U32(%s.u32, 8) == 0) [[unlikely]] { %s'
        'TasmNoObject(base, %s.u32, %s.u32); ctx.r3.u64 = 0; return; }')


def strip(t):
    return ''.join(l for l in t.splitlines(True) if not l.endswith(MARK))


def put(t, anchor, regs, declare):
    at = t.find(anchor)
    if at < 0 or t.find(anchor, at + 1) >= 0:
        sys.exit('tasm_dlc: not found once: %r' % anchor)
    return t[:at] + LOOK % (regs[0], declare, regs[0], regs[1]) + MARK + t[at:]


def prompts(t):
    anchor = '\t// addi r1,r1,128\n'
    if t.count(anchor) != 1 or t.count('loc_8248BAB4:') != 1 or '\tr30.s64 = 70;' not in t:
        sys.exit('tasm_dlc: sub_8248BA90 is not as expected')
    # 0x82C76228 + 44 + 70 * 60: where r31 stands after the game's own table, and only then.
    return t.replace(anchor, '\tif (r31.u32 == 0x%08Xu) { extern uint32_t TasmDlcPrompts(uint8_t*); '
                             'if (const uint32_t more = TasmDlcPrompts(base)) '
                             '{ r31.u64 = more + 44; r30.s64 = 5; goto loc_8248BAB4; } }' % (0x82C76228 + 44 + 70 * 60) + MARK + anchor)


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--guard', action='store_true')
    mode.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    edit(a.gen, 'sub_82789F98', (lambda t: put(strip(t), '\t// mflr r12\n', ('ctx.r3', 'ctx.r4'),
                                                    'extern void TasmNoObject(uint8_t*, uint32_t, uint32_t); ')) if a.guard else strip)
    edit(a.gen, 'sub_8248BA90', (lambda t: prompts(strip(t))) if a.guard else strip)
    copy = os.path.join(a.gen, 'hot', 'n_82789F98.h')
    if os.path.exists(copy):
        with open(copy, encoding='utf-8', newline='') as f:
            old = f.read()
        new = strip(old)
        if a.guard:
            # The working form only (f_): the logged one (o_) is the guard build's reference.
            head = new.index('static void f_sub_82789F98', new.index('static void o_sub_82789F98'))
            tail = new.index('\n}\n', head)
            new = new[:head] + put(new[head:tail], '\tr12.u64 = ctx.lr;\n', ('l_r3', 'l_r4'), '::') + new[tail:]
            at = new.index('namespace banjo::hot::n_82789F98 {')
            new = new[:at] + 'extern "C" void TasmNoObject(uint8_t*, uint32_t, uint32_t);' + MARK + new[at:]
        if new != old:
            with open(copy, 'w', encoding='utf-8', newline='') as f:
                f.write(new)
        print('n_82789F98.h: %s' % ('written' if new != old else 'unchanged'))
