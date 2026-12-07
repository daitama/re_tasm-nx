#!/usr/bin/env python3
"""tasm-nx (2026-12-07): the other half of the audit for non_volatile_as_local. tools/read_before_write.py finds the
functions that READ a non-volatile register their caller set up; this one finds those that WRITE one (r14-r31, f14-f31,
v14-v31) without saving it first: a value handed back to the caller in a register that, as a C++ local, dies with the
callee (Katamari's movie codec, docs/codegen-crash-fixes.md). Run it on code generated WITHOUT the option.

  python tools/clobber_audit.py <generated folder>

A register counts as saved when its first mention is a store of it (std / stw / stfd / stfs / stvx and their kin), or a
bl of __savegprlr_N / __savefpr_N / __savevmx_N covers it.
"""
import glob
import re
import sys

FN = re.compile(r'^DEFINE_REX_FUNC\((\w+)\) \{')
ASM = re.compile(r'^\t// ([a-z0-9.]+) ?(.*)$')
SAVE = re.compile(r'^\t__save(gprlr|fpr|vmx)_(\d+)\(ctx')
REG = re.compile(r'^([rfv])(\d+)$')
STORES = re.compile(r'^(st|dcb|cmp|fcmp|tw|td|b|mt|sync|lwsync|eieio|isync|nop|icbi|crx?or|cror|crand|mcr)')


def name(op, reg):
    m = REG.match(reg)
    if not m:
        return None
    kind, n = m[1], int(m[2])
    return (kind, n) if 14 <= n <= 31 else None


total = 0
for path in sorted(glob.glob(sys.argv[1] + '/*_recomp.*.cpp')):
    fn, saved, bad = None, set(), {}

    def done():
        global total
        if fn and bad and not fn.startswith('__'):
            total += 1
            print(fn, ' '.join(f'{k}{n}' for k, n in sorted(bad)), '|', next(iter(bad.values())))

    for line in open(path, encoding='utf-8', errors='replace'):
        m = FN.match(line)
        if m:
            done()
            fn, saved, bad = m[1], set(), {}
            continue
        m = SAVE.match(line)
        if m:
            kind = {'gprlr': 'r', 'fpr': 'f', 'vmx': 'v'}[m[1]]
            saved |= {(kind, i) for i in range(int(m[2]), 32)}
            continue
        m = ASM.match(line)
        if not m:
            continue
        op, args = m[1], re.split(r'[,\s]+', m[2])
        if op.startswith('st'):
            r = name(op, args[0])
            if r:
                saved.add(r)
        if STORES.match(op):
            continue
        r = name(op, args[0])
        if r and r not in saved:
            bad.setdefault(r, f'{op} {m[2]}')
    done()
print('TOTAL', total)
