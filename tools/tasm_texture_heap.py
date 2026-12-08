#!/usr/bin/env python3
"""tasm-nx (2026-12-08, the random console crashes of tests 4, 9 and 10: swinging in the city and in cutscenes).

Their dumps have texture data in the first MB of guest memory (the store cards), so the game had written a texture to a
null pointer: its movable texture heap was full. Two defects of the game's own, both timing dependent:

1. The heap is kept in one piece by a defragmenter. Its copy thread (sub_827864E8) does ResetEvent, then Wait, on a manual
   reset event. The thread that asks for a copy (sub_82787AA0's tick) may see the last one done and ask for the next
   before the copy thread got to its ResetEvent: the request is lost and the tick waits for it for ever, so nothing is
   moved again until the game is restarted. Here: a request (done flag 0, set before the event) is taken whether the
   event is still set or not, and a wake without one is not a copy. Also the order the Xbox 360's in-order CPU gave: the
   block is written before the flag (lwsync), the request before its flag (lwsync), the flag read before the rest.
2. When the texture heap and then the main heap have no room, sub_82787570 goes on with a null block and returns the word
   at guest address 0x14 as the texture's memory. Here: the function's own failure return (0). sub_8271E760 copied into a
   null destination when the data was in its buffer (its other path skips it): skipped too. sub_828A9910 (the sharp
   mips of a streamed texture) leaves the texture as it is.

Both say so in the log (app/src/cpu/tasm_texture_heap.cpp), and the heap's state is logged now and then.

3. (2026-12-08, the two crashes of free roam at night) A city tile's medium and high detail need a buffer each from the
   main heap (the loader's sub_82A87370 and sub_82A88308: the tile's +40 and +44). When the heap refused it, Main's
   sub_82A886B0 / sub_82A887B8 left out the tables' making and then read the tables. Here: the buffer is asked for again,
   and without it the tile stays at the detail it has (the low 7 bits of +17: 0 high, 1 medium, 2 low), which the two
   functions that take the detail back (sub_82A87E38 high, sub_82A87B80 medium) look at. Refused requests are logged.

4. (the same crashes) A loader thread picks a city tile to finish (sub_82978ED0) under the lock at manager+688, waits for
   its textures without it, then marks the tile loaded (sub_8297B780 high, sub_8297B558 medium, sub_8297B3D8). Meanwhile
   Main may have taken the tile out of that queue and asked for its unload, which another thread does: all the pointers
   the marking looks at are 0 by then, so it passes, and Main activates a tile whose memory is gone. Here: the tile must
   still be in the queue, and Main (sub_8297F1D8) leaves a detail alone that it has itself asked to unload.

  python tools/tasm_texture_heap.py --gen app/generated --guard | --restore
--guard is one of the last steps of post_codegen.py, --restore one of the first. Every added line ends in the mark."""
import argparse
import sys

from tasm_job_queue import edit

MARK = ' // tasm-nx texture heap\n'


def strip(t):
    return ''.join(l for l in t.splitlines(True) if not l.endswith(MARK))


def put(t, anchor, text, after=False, start=0):
    at = t.find(anchor, start)
    if at < 0 or t.find(anchor, at + 1) >= 0 and not start:
        sys.exit('tasm_texture_heap: not found once: %r' % anchor)
    if after:
        at += len(anchor)
    return t[:at] + ''.join(l + MARK for l in text) + t[at:]


def worker(t):
    wait = '\t// bl 0x826fc068\n\t__imp__sub_826FC068(ctx, base); REX_R1_ASSUMED();\n'
    t = put(t, wait, ['tasm_requested:;'], after=True)
    t = put(t, wait, ['\tREX_GUEST_SYNC(); if (REX_LOAD_D_U8(r31.u32, 29) == 0 && REX_LOAD_D_U32(r31.u32, 24) != 0) goto tasm_requested;'])
    t = put(t, '\t// lwz r11,24(r31)\n',
            ['\tif (REX_LOAD_D_U8(r31.u32, 29) != 0 || REX_LOAD_D_U32(r31.u32, 24) == 0) goto loc_8278650C;', '\tREX_GUEST_LWSYNC();'])
    return put(t, '\t// stb r30,29(r31)\n', ['\tREX_GUEST_LWSYNC();'])


def request(reg):
    return lambda t: put(t, '\t// stb %s,141(' % reg, ['\tREX_GUEST_LWSYNC();'])


def allocate(t):
    return put(t, '\nloc_82787664:\n',
               ['\tif (r25.u32 == 0) { extern void TasmHeapFull(uint8_t*, uint32_t, uint32_t, uint32_t); '
                'TasmHeapFull(base, r30.u32, ctx.r29_, r31.u32); goto loc_82787740; }'.replace('ctx.r29_', 'r29_size.u32')],
               after=True)


EDITS = {
    'sub_827864E8': worker,
    'sub_827872D0': lambda t: put(t, '\nloc_82787308:\n', ['\tREX_GUEST_LWSYNC();'], after=True),
    'sub_82786D20': request('r11'),
    'sub_82786C38': request('r10'),
    'sub_82787760': request('r22'),
    'sub_82787AA0': lambda t: put(t, '\t// lwz r11,148(r31)\n', [
        '\t{ extern void TasmHeapTick(uint8_t*, uint32_t); TasmHeapTick(base, r31.u32); }'], start=1),
    # r29 is the size until the main heap's answer replaces it (0 here): the size is in the frame's copy (stw r29,88(r1)).
    'sub_82787570': lambda t: allocate(t).replace('r29_size.u32', 'REX_LOAD_D_U32(r1l.u32, 88)'),
    'sub_8271E760': lambda t: put(t, '\tsub_82BF07E0(ctx, base); REX_R1_ASSUMED();\n', ['\tif (ctx.r3.u32 >= 0x10000u)']),
    'sub_828A9910': lambda t: put(t, '\t// mr r4,r28\n', [
        '\tif (r28.u32 == 0) { extern void TasmNoMips(uint8_t*, uint32_t); TasmNoMips(base, r31.u32); goto loc_828A9BB4; }']),
}


def tile(buffer, ask, level):
    return lambda t: put(t, '\tPPCRegister r31{};\n\tuint32_t ea{};\n', [
        '\t{ extern void TasmTileRetry(bool); extern REX_FUNC(__imp__%s); if (REX_LOAD_D_U8(ctx.r3.u32, 16) != 0) {' % ask,
        '\tif (%s) return;' % level,
        '\tif (REX_LOAD_D_U32(ctx.r3.u32, %d) == 0) { const auto tasm_tile = ctx.r3; __imp__%s(ctx, base); '
        'ctx.r3 = tasm_tile; const bool came = REX_LOAD_D_U32(ctx.r3.u32, %d) != 0; TasmTileRetry(came); '
        'if (!came) return; }' % (buffer, ask, buffer), '\t} }'], after=True)


LEVEL = '(REX_LOAD_D_U8(%s.u32, 17) & 0x7F)'
EDITS.update({
    'sub_82A886B0': tile(40, 'sub_82A87370', 'false'),
    'sub_82A887B8': tile(44, 'sub_82A88308', LEVEL % 'ctx.r3' + ' != 1'),
    'sub_82A87E38': lambda t: put(t, '\t// std r30,-16(r1)\n', [
        '\tif (REX_LOAD_D_U8(l_r3.u32, 16) != 0 && %s != 0) return;' % (LEVEL % 'l_r3')]),
    'sub_82A87B80': lambda t: put(t, '\t// lwz r10,4(r3)\n', [
        '\tif (REX_LOAD_D_U8(ctx.r3.u32, 16) != 0 && %s == 2) return;' % (LEVEL % 'ctx.r3')]),
    'sub_82708A08': lambda t: put(t, '\tREX_LR_READ(r12);\n', [
        '\t{ extern void TasmMainFull(uint8_t*, uint32_t); TasmMainFull(base, ctx.r4.u32); }']),
    'sub_82702378': lambda t: put(t, '\tr26.s64 = ctx.r10.s64 + -4718592;\n', [
        '\t{ extern uint32_t TasmHeapLess(); r26.s64 -= TasmHeapLess(); }'], after=True),
})

EDITS.update({
    'sub_82978ED0': lambda t: put(t, '\tif (!cr6.eq) goto loc_8297997C;\n', [
        '\t{ extern bool TasmTileQueued(uint8_t*, uint32_t, uint32_t, uint32_t); '
        'if (!TasmTileQueued(base, r18.u32, r20.u32, r16.u32)) goto loc_829799B0; }']),
    'sub_8297F1D8': lambda t: put(t, '\tr31.u64 = REX_LOAD_D_U32(ctx.r10.u32, 36);\n', [
        '\t{ extern uint32_t TasmTileLoaded(uint8_t*, uint32_t, uint32_t); '
        'r31.u64 = TasmTileLoaded(base, ctx.r10.u32, r31.u32); }'], after=True),
})

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--guard', action='store_true')
    mode.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    for name, change in EDITS.items():
        edit(a.gen, name, (lambda t, c=change: c(strip(t))) if a.guard else strip)
