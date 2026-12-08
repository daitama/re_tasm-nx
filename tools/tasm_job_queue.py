#!/usr/bin/env python3
"""tasm-nx (2026-12-07, the console crash of test 8: a read of guest 0x00480077 in sub_8243AA30, swinging in the city).

--barrier: the job manager's lock-free pop (sub_82734588) loads the queue's head and then its tail with nothing between
them. The Xbox 360's CPU is in order, so the tail is never older than the head. The Switch's A57 (and GCC) may take the
tail first: a worker that then sees a newer head than its tail finds "tail < head", reads it as a wrapped queue, and takes
nearly a whole ring of old jobs, which its compare-and-swap of the (unchanged) head accepts. Jobs run twice write the same
lists from two threads. An lwsync between the two loads (`dmb ishld; dmb ishst`) gives the console's order back. Runs
right after guest_fences.py, so the machine copy (app/generated/hot) has it too.

--guard (the last step) / --restore (the first): sub_8243AA30 walks the list of removed objects such a job fills. An
entry that is no guest pointer ends the walk (TasmBadRemovedObject, app/src/cpu/tasm_job_queue.cpp: says which entry in
the log) instead of the crash.

  python tools/tasm_job_queue.py --gen app/generated --barrier | --guard | --restore
Idempotent; a missing pattern is an error (the code changed: look again)."""
import argparse
import glob
import os
import sys

# As guest_fences.py writes one (localize_native.py takes a function with anything else for no copy).
BARRIER = '\t// lwsync \n\tREX_GUEST_LWSYNC();\n'
TAIL = '\t// lhz r9,86(r10)\n'
GUARD = ('\tif (r31.u32 < 0x40000000u || (r31.u32 & 3u)) [[unlikely]] { extern void TasmBadRemovedObject(const uint8_t*, uint32_t, '
         'uint32_t, uint32_t); TasmBadRemovedObject((const uint8_t*)REX_RAW_ADDR(r25.u32), r25.u32, r23.u32, REX_LOAD_D_U32(r1l.u32, 80)); '
         'goto loc_8243AB3C; } // tasm-nx guard\n')


def body(text, name):
    for head in ('DEFINE_REX_FUNC(%s)' % name, '__imp__%s)' % name, '%s(' % name):
        at = -1
        while True:
            at = text.find(head, at + 1)
            if at < 0:
                break
            line_end = text.find('\n', at)
            if text[at:line_end].rstrip().endswith('{'):
                return at, text.find('\n}\n', at)
    return None


def edit(gen, name, change):
    for path in sorted(glob.glob(os.path.join(gen, 'renut_recomp.*.cpp'))):
        with open(path, encoding='utf-8', newline='') as f:
            text = f.read()
        span = body(text, name)
        if not span:
            continue
        old = text[span[0]:span[1]]
        new = change(old)
        if new != old:
            with open(path, 'w', encoding='utf-8', newline='') as f:
                f.write(text[:span[0]] + new + text[span[1]:])
        print('%s in %s: %s' % (name, os.path.basename(path), 'written' if new != old else 'unchanged'))
        return
    sys.exit('tasm_job_queue: %s not found' % name)


def barrier(t):
    if BARRIER + TAIL in t:
        return t
    tail = t.find(TAIL)
    if tail < 0 or t.count(TAIL) != 1 or t.rfind('// lwz r11,0(r22)', 0, tail) < tail - 400:
        sys.exit('tasm_job_queue: the pop is not as expected')
    return t[:tail] + BARRIER + t[tail:]


def guard(t):
    t = t.replace(GUARD, '')
    at = t.find('\t// lhz r11,14(r31)\n', t.find('loc_8243AA84:'))
    if at < 0 or '// lwz r31,0(r25)' not in t[at - 120:at]:
        sys.exit('tasm_job_queue: the list walk is not as expected')
    return t[:at] + GUARD + t[at:]


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    for m in ('--barrier', '--guard', '--restore'):
        mode.add_argument(m, action='store_true')
    a = ap.parse_args()
    if a.barrier:
        edit(a.gen, 'sub_82734588', barrier)
    elif a.guard:
        edit(a.gen, 'sub_8243AA30', guard)
    else:
        edit(a.gen, 'sub_8243AA30', lambda t: t.replace(GUARD, ''))
