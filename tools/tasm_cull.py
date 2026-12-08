#!/usr/bin/env python3
"""tasm-nx (2026-12-08, the city's frame rate): the calls of app/src/cpu/tasm_cull.cpp (which says what and why) at the head
of the game's four culling tests, in the generated functions, in their machine copies and in the copies inside another
function's machine copy (app/generated/hot).

  python tools/tasm_cull.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. Every added line ends in the mark."""
import argparse
import glob
import os
import re
import sys

from tasm_job_queue import edit

MARK = ' // tasm-nx cull\n'
TESTS = ('82A20E50', '82A229A8', '82985FE0', '82924E50')
ARGS = '(PPCContext&, uint8_t*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t&);'


def strip(t):
    return ''.join(l for l in t.splitlines(True) if not l.endswith(MARK))


def call(name, reg, declare):
    r = [reg + str(i) for i in (3, 4, 5, 6)]
    return ('\t{ %suint32_t cull; if (%sTasmCull%s(ctx, base, %s, cull)) { %s.u64 = uint64_t(int64_t(int32_t(cull))); return; } }'
            % (declare, '' if declare else '::', name, ', '.join(x + '.u32' for x in r), r[0]))


def generated(name):
    anchor = '\tREX_FUNC_PROLOGUE();\n'

    def change(t):
        t = strip(t)
        if t.count(anchor) != 1:
            sys.exit('tasm_cull: sub_%s: its head not found once' % name)
        at = t.index(anchor) + len(anchor)
        return t[:at] + call(name, 'ctx.r', 'extern bool TasmCull%s%s ' % (name, ARGS)) + MARK + t[at:]
    return change


def copies(gen, guard):
    """The working forms only (f_): the logged ones (o_) are the guard build's reference."""
    done = set()
    for path in sorted(glob.glob(os.path.join(gen, 'hot', 'n_*.h'))):
        with open(path, encoding='utf-8', newline='') as f:
            old = f.read()
        new = strip(old)
        used = []
        for name in TESTS if guard else ():
            # The definition's line (the declaration ends in ';'); its registers: references given, or locals it loads.
            m = re.search(r'static (?:inline )?void f_sub_%s\(([^\n]*)\) \{\n' % name, new)
            if not m:
                continue
            given = 'PPCRegister& l_r3' in m[1]
            if given and not all('PPCRegister& l_r%d' % i in m[1] for i in (4, 5, 6)[:3 if name == '82985FE0' else 2]):
                sys.exit('tasm_cull: %s: sub_%s takes its registers another way' % (path, name))
            line = call(name, 'l_r' if given else 'ctx.r', '')
            if given and 'PPCRegister& l_r6' not in m[1]:
                line = line.replace('l_r6.u32', '0')
            new = new[:m.end()] + line + MARK + new[m.end():]
            used.append(name)
        if used:
            at = new.index('namespace banjo::hot::n_')
            new = new[:at] + ''.join('extern "C" bool TasmCull%s%s%s' % (n, ARGS, MARK) for n in used) + new[at:]
        done.update(used)
        if new != old:
            with open(path, 'w', encoding='utf-8', newline='') as f:
                f.write(new)
            print('%s: %s' % (os.path.basename(path), ', '.join(used) or 'restored'))


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--guard', action='store_true')
    mode.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    for n in TESTS:
        edit(a.gen, 'sub_' + n, generated(n) if a.guard else strip)
    copies(a.gen, a.guard)
