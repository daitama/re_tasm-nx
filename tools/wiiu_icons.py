#!/usr/bin/env python3
"""tasm-nx (2026-12-08): the Wii U version's button icons and controller picture in the Xbox 360 version's packages.

Both versions draw button prompts as glyphs of two fonts in Main.pkz (Font_Text_01 and Font_Title_01): code points
0x300-0x320 on the Xbox 360 and 0x900-0x91A on the Wii U. The texts name actions (\\JUMP\\), and the game turns an action
into a code point, so it is enough to give the Xbox code points the Wii U pictures. The loading screen's controller
picture is one texture in Common.pkz (CRC 20276B82, one a language; the Wii U disc has English, French and Spanish, and
German and Italian get the English one).

This reads YOUR OWN two copies (tools/wiiu_extract.py takes the Wii U files out of the disc image) and writes new
Main.pkz and Common.pkz; nothing of either game is in this repository, and the results must not be shared.

  python tools/wiiu_extract.py <disc.wux> <keys.txt> extract out/wiiu "Data/(Main|Common).pkz"
  python tools/wiiu_icons.py --xbox ../game/disc/Data --wiiu out/wiiu/content/Data --out out/icons [--letters] [--preview out]

--letters: for `input_xbox_layout = false` (A is A); without it the icons are by position (Xbox A = bottom = Nintendo B),
which is the port's default and also the Wii U version's own layout.

Formats (read from the files; PKZLib in refs/ has no licence, none of its code is here): docs/tasm-notes.md 42.
"""
import argparse
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

MAGIC = 0xBABEB1B0
EMPTY_BLOCK = bytes([0, 0, 0, 255, 255])  # deflate: a stored block of 0 bytes
FONTS = {'Font_Text_01': 0xED0C3A55, 'Font_Title_01': 0x76C454EA}
LOADING = 0x20276B82
ENGLISH = 1

# Xbox code point -> Wii U code point; a tuple adds the arrow of that D-pad icon to a stick (the Wii U font has none).
ICONS = {
    0x304: 0x908, 0x305: 0x909, 0x306: 0x90A, 0x307: 0x90B,  # LB RB LT RT -> L R ZL ZR
    0x308: 0x905, 0x309: 0x904,                              # back, start -> -, +
    0x30A: 0x90F, 0x30B: 0x910, 0x30C: 0x911, 0x30D: 0x912, 0x30E: 0x913,  # D-pad: plain, up, left, down, right
    0x30F: 0x90D, 0x310: 0x90E, 0x311: 0x90D, 0x312: 0x90E,  # left / right stick; the same from the side
    0x313: 0x919, 0x314: 0x91A,                              # pressed
    0x315: (0x90D, 'up'), 0x316: (0x90D, 'left'), 0x317: (0x90D, 'down'), 0x318: (0x90D, 'right'),
    0x319: (0x90E, 'up'), 0x31A: (0x90E, 'left'), 0x31B: (0x90E, 'down'), 0x31C: (0x90E, 'right'),
}
ARROWS = {'up': 0x910, 'left': 0x911, 'down': 0x912, 'right': 0x913}
WITH_ARROW = (0x910, 0x911, 0x912, 0x913, 0x919, 0x91A)
# X A B Y: 0x300-0x303 in colour, 0x31D-0x320 in grey. Wii U: 0x900 A, 0x901 B, 0x902 X, 0x903 Y.
BY_POSITION = (0x903, 0x901, 0x900, 0x902)
BY_LETTER = (0x902, 0x900, 0x901, 0x903)


def be(fmt, d, o):
    return struct.unpack_from('>' + fmt, d, o)


# ---- packages ------------------------------------------------------------------------------------------------------

class Package:
    """A .pkz: 7 header words (magic, sector size, header size, largest sector's data, sectors, compressed size, data
    size), each sector's end in the data, then for each `sector size` of data the sector that holds its last byte (so no
    sector may hold less than that). Each sector is its own zlib stream, ended by a sync flush and padded to the
    sector size."""

    def __init__(self, path):
        self.raw = raw = open(path, 'rb').read()
        magic, self.sector, self.header, self.largest, n, self.compressed, self.size = be('7I', raw, 0)
        if magic != MAGIC:
            raise SystemExit('%s: not a .pkz package' % path)
        self.ends = list(be('%dI' % n, raw, 28))
        self.chunks = [raw[self.header + i * self.sector:self.header + (i + 1) * self.sector] for i in range(n)]
        starts = [0] + self.ends[:-1]
        self.data = bytearray(b''.join(self._inflate(c, e - s) for c, s, e in zip(self.chunks, starts, self.ends)))
        if self._tables() != raw[:len(self._tables())]:
            raise SystemExit('%s: unexpected header' % path)
        self.original = bytes(self.data)

    @staticmethod
    def _inflate(chunk, want):
        for step in (4096, 1):  # the padding is not deflate data: an error there loses only that call's output
            d, out, pos = zlib.decompressobj(), b'', 0
            try:
                while len(out) < want and pos < len(chunk):
                    data = chunk[pos:pos + step]
                    pos += step
                    while data and len(out) < want:
                        p = d.decompress(data, want - len(out))
                        out += p
                        data = d.unconsumed_tail
                        if not p:
                            break
            except zlib.error:
                pass
            if len(out) == want:
                return out
        raise SystemExit('a sector does not decompress')

    def _tables(self):
        pages = (self.size + self.sector - 1) // self.sector
        lookup, s = [], 0
        for p in range(pages):
            while s < len(self.ends) - 1 and self.ends[s] < (p + 1) * self.sector:
                s += 1
            lookup.append(s)
        return struct.pack('>7I', MAGIC, self.sector, self.header, self.largest, len(self.ends), self.compressed,
                           self.size) + struct.pack('>%dI' % len(self.ends), *self.ends) + \
            struct.pack('>%dI' % pages, *lookup)

    def _deflate(self, start, end):
        """The longest piece from `start` that fits a sector: (its end, its bytes)."""
        def pack(stop):
            c = zlib.compressobj(9)
            return c.compress(bytes(self.data[start:stop])) + c.flush(zlib.Z_SYNC_FLUSH)
        hi = min(end, start + self.largest)
        z = pack(hi)
        if len(z) <= self.sector:
            return hi, z
        lo, best = start, None
        while hi - lo > 64:
            mid = (lo + hi) // 2
            z = pack(mid)
            if len(z) <= self.sector:
                lo, best = mid, z
            else:
                hi = mid
        return lo, best

    def save(self, path):
        """Only the sectors whose data changed are compressed again."""
        ends, chunks, start, i, last = [], [], 0, 0, None
        while i < len(self.ends):
            e = self.ends[i]
            if self.data[start:e] == self.original[start:e]:
                ends.append(e)
                chunks.append(self.chunks[i])
                last = None
                start, i = e, i + 1
                continue
            j = i
            s = start
            while j < len(self.ends) and self.data[s:self.ends[j]] != self.original[s:self.ends[j]]:
                s = self.ends[j]
                j += 1
            while start < s:
                stop, z = self._deflate(start, s)
                if 0 < s - stop < self.sector:  # (the rest would be too small a sector)
                    stop, z = self._deflate(start, s - self.sector)
                if stop - start < self.sector and stop != self.size:
                    raise SystemExit('data that does not compress: not supported')
                ends.append(stop)
                # The game inflates the whole sector, so the rest must be valid too: zeros are an error ("dirty disc").
                chunks.append((z + EMPTY_BLOCK * (self.sector // 5))[:self.sector])
                last = len(z)
                start = stop
            i = j
        tail = last if last is not None else self.compressed - (len(self.chunks) - 1) * self.sector
        self.compressed = (len(chunks) - 1) * self.sector + tail
        self.ends, self.chunks = ends, chunks
        t = self._tables()
        while len(t) > self.header:
            self.header += self.sector
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(self._tables().ljust(self.header, b'\0'))
            f.write(b''.join(chunks))


def walk(d, o, e):
    """The chunks of a span: (id, has children, payload offset, payload length)."""
    while o + 12 <= e:
        i, kids, _ = be('IHH', d, o)
        if i >> 31:
            n, head = be('Q', d, o + 8)[0], 16
        else:
            n, head = be('I', d, o + 8)[0], 12
        if o + head + n > e:
            return
        yield i & 0xFFFFFF, kids, o + head, n
        o += head + n


def resources(d):
    """Every resource header: (crc, type, languages, data offset, name, the span it is in)."""
    out = []

    def go(o, e):
        for i, kids, p, n in walk(d, o, e):
            if i == 0x138E:
                crc, kind, lang, off = be('4I', d, p)
                out.append((crc, kind, lang, off, d[p + 24:p + 88].split(b'\0')[0].decode('latin1'), (o, e)))
            elif kids:
                go(p, p + n)
    go(0, len(d))
    return out


# ---- textures ------------------------------------------------------------------------------------------------------

def xbox_tiled(bx, by, pitch, bpb):
    """The Xbox 360's 2D tiled address of a block."""
    lb = {8: 3, 16: 4}[bpb]
    mac = ((bx >> 5) + (by >> 5) * (((pitch + 31) & ~31) >> 5)) << (lb + 7)
    mic = ((bx & 7) + ((by & 6) << 2)) << lb
    off = mac + ((mic & ~0xF) << 1) + (mic & 0xF) + ((by & 8) << (3 + lb)) + ((by & 1) << 4)
    return ((off & ~0x1FF) << 3) + ((off & 0x1C0) << 2) + (off & 0x3F) + ((by & 16) << 7) + \
        (((((by & 8) >> 2) + (bx >> 3)) & 3) << 6)


def gx2_tiled(x, y, pitch, bpb, mode, swizzle):
    """The Wii U's address of a block: tile mode 2 (1D thin) or 4 (2D thin: 2 pipes, 4 banks)."""
    def b(v, n):
        return (v >> n) & 1
    bits = (b(y, 0), b(x, 0)) if bpb == 16 else (b(x, 0), b(y, 0))
    bits += (b(x, 1), b(x, 2), b(y, 1), b(y, 2))
    elem = sum(v << i for i, v in enumerate(bits)) * bpb
    if mode == 2:
        return ((x >> 3) + (y >> 3) * (pitch >> 3)) * 64 * bpb + elem
    pipe = b(y, 3) ^ b(x, 3)
    bank = (b(y, 5) ^ b(x, 3)) | ((b(y, 4) ^ b(x, 4)) << 1)
    pipe ^= b(swizzle, 8)
    bank ^= (swizzle >> 9) & 3
    total = elem + ((((x >> 5) + (pitch >> 5) * (y >> 4)) * 512 * bpb) >> 3)
    return ((total & ~0xFF) << 3) | (bank << 9) | (pipe << 8) | (total & 0xFF)


def swap16(b):
    return np.frombuffer(b, np.uint8).reshape(-1, 2)[:, ::-1].tobytes()


def untile(src, bw, bh, bpb, address):
    out = np.zeros((bh, bw, bpb), np.uint8)
    s = np.frombuffer(src, np.uint8)
    for y in range(bh):
        for x in range(bw):
            a = address(x, y)
            out[y, x] = s[a:a + bpb]
    return out


def rgb565(c):
    r = np.stack([c >> 11, (c >> 5) & 63, c & 31], -1).astype(int)
    return r * 255 // np.array([31, 63, 31])


def decode_bc3(b):
    """Blocks (h, w, 16) -> RGBA (4h, 4w, 4)."""
    bh, bw = b.shape[:2]
    i = b.astype(int)
    c0, c1 = i[..., 8] | i[..., 9] << 8, i[..., 10] | i[..., 11] << 8
    p0, p1 = rgb565(c0), rgb565(c1)
    pal = np.stack([p0, p1, (2 * p0 + p1) // 3, (p0 + 2 * p1) // 3], -2)
    idx = np.stack([(i[..., 12 + k // 4] >> (2 * (k & 3))) & 3 for k in range(16)], -1)
    rgb = np.take_along_axis(pal, idx[..., None], -2)
    a0, a1 = i[..., 0], i[..., 1]
    ramp = [a0, a1]
    for k in range(1, 7):
        ramp.append(np.where(a0 > a1, ((7 - k) * a0 + k * a1) // 7,
                             ((5 - k) * a0 + k * a1) // 5 if k <= 4 else (0 if k == 5 else 255)))
    bits = sum(i[..., 2 + k] << (8 * k) for k in range(6))
    alpha = np.take_along_axis(np.stack(ramp, -1), np.stack([(bits >> (3 * k)) & 7 for k in range(16)], -1), -1)
    o = np.concatenate([rgb, alpha[..., None]], -1).reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4)
    return o.reshape(bh * 4, bw * 4, 4).astype(np.uint8)


def encode_bc3_block(px):
    """One 4x4 RGBA block: the colours along their main axis, weighted by alpha, with a search around its ends."""
    px = px.reshape(16, 4).astype(float)
    al = px[:, 3]
    a0, a1 = int(al.max()), int(al.min())
    if a0 == a1:
        head = bytes([a0, a1]) + bytes(6)
    else:
        ramp = np.array([a0, a1] + [((7 - k) * a0 + k * a1) // 7 for k in range(1, 7)])
        idx = np.abs(al[:, None] - ramp).argmin(1)
        head = bytes([a0, a1]) + sum(int(v) << (3 * k) for k, v in enumerate(idx)).to_bytes(6, 'little')
    w = al / 255 + 0.02
    rgb = px[:, :3]
    mean = (rgb * w[:, None]).sum(0) / w.sum()
    d = rgb - mean
    axis = np.linalg.eigh((d * w[:, None]).T @ d)[1][:, -1]
    t = d @ axis
    seen = t[al > 8] if (al > 8).any() else t
    best = None
    for shrink in (0.0, 0.04, 0.1):
        lo, hi = seen.min(), seen.max()
        lo, hi = lo + (hi - lo) * shrink, hi - (hi - lo) * shrink
        ends = []
        for v in (hi, lo):
            q = np.clip(np.rint((mean + axis * v) * np.array([31, 63, 31]) / 255), 0, [31, 63, 31]).astype(int)
            ends.append(int(q[0]) << 11 | int(q[1]) << 5 | int(q[2]))
        c0, c1 = max(ends), min(ends)
        p0, p1 = rgb565(np.array(c0)), rgb565(np.array(c1))
        pal = np.stack([p0, p1, (2 * p0 + p1) // 3, (p0 + 2 * p1) // 3])
        e = ((rgb[:, None] - pal) ** 2).sum(-1)
        idx = e.argmin(1)
        err = (e.min(1) * w).sum()
        if best is None or err < best[0]:
            best = (err, c0, c1, idx)
    _, c0, c1, idx = best
    return head + struct.pack('<HHI', c0, c1, sum(int(v) << (2 * k) for k, v in enumerate(idx)))


def xbox_texture(d, off):
    """(GPU data offset, width, height, mips) of an Xbox texture's data."""
    n = be('I', d, off + 8)[0]
    p = next(p for i, _, p, _ in walk(d, off + 12, off + 12 + n) if i == 0x195)
    w, h, mips = be('3I', d, p + 24)
    return p + 64, w, h, mips, be('I', d, p + 40)[0] & 63


def wiiu_texture(d, res):
    """A Wii U texture's base level as BC blocks (h, w, 16), and its size."""
    off, span = res[3], res[5]
    top = next((p, n) for i, _, p, n in walk(d, *span) if i == 0x191)
    s = next(p for i, _, p, _ in walk(d, top[0], sum(top)) if i == 0x197)
    v = be('12I', d, s)
    w, h, fmt, mode, swizzle, pitch = v[0] >> 16, v[0] & 0xFFFF, v[2] >> 16, (v[2] >> 8) & 0xFF, v[6], v[9]
    if fmt & 63 != 0x33 or mode not in (2, 4):
        raise SystemExit('%s: format %x, tile mode %d not expected' % (res[4], fmt, mode))
    n = be('I', d, off + 8)[0]
    p = next(p for i, _, p, _ in walk(d, off + 12, off + 12 + n) if i == 0x195) + 4
    return untile(d[p:p + v[4]], (w + 3) // 4, (h + 3) // 4, 16,
                  lambda x, y: gx2_tiled(x, y, pitch, 16, mode, swizzle)), w, h


# ---- the fonts -----------------------------------------------------------------------------------------------------

def glyphs(d, res):
    """(offset, [flags, u0, v0, u1, v1, code point, ascent, width, height]) of a font's glyphs. Width is in 1/640ths and
    ascent and height in 1/480ths of the screen at scale 1; a glyph turned 90 degrees in the texture has u0 > u1."""
    def find(o, e):
        for i, kids, p, n in walk(d, o, e):
            if i == 0x2BE:
                return p, n
            if kids or i == 0x2BC:
                r = find(p, p + n)
                if r:
                    return r
    p, n = find(*res[5])
    return [(o, list(be('I4fI3f', d, o))) for o in range(p + n % 36, p + n, 36)]


def rect(g, w, h):
    u0, v0, u1, v1 = (round(v) for v in (g[1] * w, g[2] * h, g[3] * w, g[4] * h))
    return min(u0, u1), min(v0, v1), max(u0, u1), max(v0, v1)


def icon(atlas, g):
    h, w = atlas.shape[:2]
    x0, y0, x1, y1 = rect(g, w, h)
    im = atlas[y0:y1, x0:x1]
    return np.rot90(im) if g[1] > g[3] else im


def trim(im):
    a = im[..., 3] > 16
    ys, xs = np.where(a.any(1))[0], np.where(a.any(0))[0]
    return im[ys[0]:ys[-1] + 1, xs[0]:xs[-1] + 1]


def arrow_of(atlas, table, side):
    """The arrow of a Wii U D-pad icon: what sticks out of the cross on that side, found by its colour."""
    im = icon(atlas, table[ARROWS[side]])
    red = (im[..., 0].astype(int) - im[..., 1] > 40) & (im[..., 3] > 64)
    ys, xs = np.where(red)
    # Its outline too, but on the cross's side not the cross's.
    m = {k: 0 if k == side else 2 for k in ('down', 'right', 'up', 'left')}
    y0, y1 = max(ys.min() - m['down'], 0), ys.max() + 1 + m['up']
    x0, x1 = max(xs.min() - m['right'], 0), xs.max() + 1 + m['left']
    return im[y0:y1, x0:x1]


def make_icon(atlas, table, what):
    """(RGBA, ascent, width, height in the font's units) of one new icon."""
    if not isinstance(what, tuple):
        g = table[what]
        return icon(atlas, g), g[6], g[7], g[8]
    g, side = table[what[0]], what[1]
    im, arrow = icon(atlas, g), arrow_of(atlas, table, side)
    ah, aw = arrow.shape[:2]
    h, w = im.shape[:2]
    asc = g[6]
    if side in ('left', 'right'):
        o = np.zeros((h, w + aw - 2, 4), np.uint8)
        x, ax = (aw - 2, 0) if side == 'left' else (0, w - 2)
        y, ay = 0, (h - ah) // 2 - 3  # (the stick's top is above the middle of the icon)
    else:
        o = np.zeros((h + ah - 2, w, 4), np.uint8)
        y, ay = (ah - 2, 0) if side == 'up' else (0, h - 2)
        x, ax = 0, (w - aw) // 2
        if side == 'up':
            asc += (ah - 2) / 480
    o[y:y + h, x:x + w] = im
    part = o[ay:ay + ah, ax:ax + aw]
    part[:] = np.where(arrow[..., 3:] > part[..., 3:], arrow, part)
    return o, asc, g[7] * o.shape[1] / w, g[8] * o.shape[0] / h


def shrink(im, scale):
    if scale == 1.0:
        return im
    h, w = (round(v * scale) for v in im.shape[:2])
    f = im.astype(np.float32)
    f[..., :3] *= f[..., 3:] / 255
    f = np.stack([np.asarray(Image.fromarray(f[..., c]).resize((w, h), Image.BICUBIC))
                  for c in range(4)], -1)
    f[..., :3] *= 255 / np.maximum(f[..., 3:], 1)
    return np.clip(np.rint(f), 0, 255).astype(np.uint8)


def pack(free, sizes):
    """A place in the free blocks for each picture (with a pixel around it), turned or not: largest first, where it leaves
    the fewest free blocks beside it; when one does not fit it goes first in the next try."""
    order = sorted(sizes, key=lambda k: (-sizes[k][0] * sizes[k][1], str(k)))
    for _ in range(60):
        left, spots = free.copy(), {}
        for what in order:
            best = None
            for turned in (False, True):
                ph, pw = sizes[what][::-1] if turned else sizes[what]
                nh, nw = (ph + 5) // 4, (pw + 5) // 4
                sums = np.pad(np.cumsum(np.cumsum(left, 0), 1), ((1, 0), (1, 0)))
                full = sums[nh:, nw:] - sums[:-nh, nw:] - sums[nh:, :-nw] + sums[:-nh, :-nw] == nh * nw
                grow = np.pad(left, 1)
                for y, x in zip(*np.where(full)):
                    cost = grow[y:y + nh + 2, x:x + nw + 2].sum() - nh * nw
                    if best is None or cost < best[0]:
                        best = (cost, y, x, nh, nw, turned)
            if best is None:
                order.remove(what)
                order.insert(0, what)
                break
            spots[what] = best[1:]
            left[best[1]:best[1] + best[3], best[2]:best[2] + best[4]] = False
        else:
            return spots
    return None


def patch_font(xd, xres, wd, wres, name, icons, art, preview):
    """`art`: the atlas and glyphs of the Wii U text font (both fonts have the same pictures); the metrics are each
    font's own."""
    atlas, art_table = art
    own = {g[5]: g for _, g in glyphs(wd, wres[name])}
    gpu, w, h, mips, fmt = xbox_texture(xd, xres[name + '_texture_0'][3])
    if fmt != 0x14 or mips != 2:
        raise SystemExit('%s: unexpected texture' % name)
    bw, bh = (w + 3) // 4, (h + 3) // 4
    pw, ph = (bw + 31) & ~31, (bh + 31) & ~31
    mip = gpu + pw * ph * 16
    mp = 1 << (max(w, h) - 1).bit_length() - 3  # level 1: the size rounded up to a power of two, halved, in blocks
    level0 = untile(swap16(xd[gpu:mip]), bw, bh, 16, lambda x, y: xbox_tiled(x, y, bw, 16))
    level1 = untile(swap16(xd[mip:mip + mp * mp * 16]), mp, mp, 16, lambda x, y: xbox_tiled(x, y, mp, 16))
    rgba = decode_bc3(level0)
    table = glyphs(xd, xres[name])

    # The blocks no remaining glyph touches (with a pixel around it) are free.
    free = np.ones((bh, bw), bool)
    for _, g in table:
        if g[5] not in icons:
            x0, y0, x1, y1 = rect(g, w, h)
            free[max(y0 - 1, 0) // 4:(y1 + 4) // 4, max(x0 - 1, 0) // 4:(x1 + 4) // 4] = False
    changed = np.zeros((bh, bw), bool)
    for _, g in table:
        if g[5] in icons:
            x0, y0, x1, y1 = rect(g, w, h)
            changed[y0 // 4:(y1 + 3) // 4, x0 // 4:(x1 + 3) // 4] = True
    changed &= free
    rgba[np.kron(changed, np.ones((4, 4), bool)).astype(bool)] = 0

    made = {}
    for what in set(icons.values()):
        im, asc, width, height = make_icon(atlas, art_table, what)
        base = what[0] if isinstance(what, tuple) else what
        asc += own[base][6] - art_table[base][6]
        made[what] = (im, asc, width, height)
    # The Wii U pictures are larger than the Xbox ones: those with an arrow (the rarest) are stored smaller if needed
    # (the size on the screen stays).
    for scale in (1.0, 0.95, 0.9, 0.85, 0.8, 0.75, 0.7):
        art_now = {k: shrink(v[0], scale) if isinstance(k, tuple) or k in WITH_ARROW else v[0] for k, v in made.items()}
        spots = pack(free, {k: v.shape[:2] for k, v in art_now.items()})
        if spots:
            break
    else:
        raise SystemExit('%s: no room for the icons' % name)
    placed = {}
    for what, (y, x, nh, nw, turned) in spots.items():
        im = art_now[what]
        pic = np.rot90(im, -1) if turned else im
        changed[y:y + nh, x:x + nw] = True
        rgba[y * 4:(y + nh) * 4, x * 4:(x + nw) * 4] = 0
        py, px = y * 4 + 1, x * 4 + 1
        rgba[py:py + pic.shape[0], px:px + pic.shape[1]] = pic
        x0, x1 = px, px + pic.shape[1]
        placed[what] = (x1, py, x0, py + pic.shape[0]) if turned else (x0, py, x1, py + pic.shape[0])

    for o, g in table:
        if g[5] in icons:
            what = icons[g[5]]
            u0, v0, u1, v1 = placed[what]
            _, asc, width, height = made[what]
            struct.pack_into('>I4fI3f', xd, o, g[0], u0 / w, v0 / h, u1 / w, v1 / h, g[5], asc, width, height)

    def put(at, pitch, y, x, block):
        a = at + xbox_tiled(x, y, pitch, 16)
        xd[a:a + 16] = swap16(block)
    for y, x in zip(*np.where(changed)):
        put(gpu, bw, y, x, encode_bc3_block(rgba[y * 4:y * 4 + 4, x * 4:x * 4 + 4]))
    # Level 1: the changed part halved (colours weighted by alpha), the rest of each of its blocks as it was.
    small = decode_bc3(level1)
    f = rgba.astype(float).reshape(bh * 2, 2, bw * 2, 2, 4)
    a = f[..., 3:]
    half = np.concatenate([(f[..., :3] * (a + 0.01)).sum((1, 3)) / (a + 0.01).sum((1, 3)), a.mean((1, 3))], -1)
    mask = np.kron(changed, np.ones((2, 2), bool)).astype(bool)
    small[:bh * 2, :bw * 2][mask] = np.rint(half[mask]).astype(np.uint8)
    for y, x in sorted({(y // 2, x // 2) for y, x in zip(*np.where(changed))}):
        put(mip, mp, y, x, encode_bc3_block(small[y * 4:y * 4 + 4, x * 4:x * 4 + 4]))
    print('%s: %d code points, %d pictures, %d blocks, those with an arrow at %.2f' % (
        name, len(icons), len(made), changed.sum(), scale))
    if preview:
        check = decode_bc3(untile(swap16(xd[gpu:mip]), bw, bh, 16, lambda x, y: xbox_tiled(x, y, bw, 16)))
        sheet = Image.new('RGBA', (1000, 480), (60, 60, 90, 255))
        for k, (_, g) in enumerate((o, g) for o, g in glyphs(xd, xres[name]) if g[5] in icons):
            sheet.alpha_composite(Image.fromarray(icon(check, g).copy()), (k % 10 * 100 + 4, k // 10 * 110 + 4))
        sheet.convert('RGB').save(os.path.join(preview, 'icons_%s.png' % name))
        back = Image.new('RGBA', (w, h), (60, 60, 90, 255))
        back.alpha_composite(Image.fromarray(check[:h, :w].copy()))
        back.convert('RGB').save(os.path.join(preview, 'atlas_%s.png' % name))


# ---- the loading screen's controller picture ------------------------------------------------------------------------

def patch_loading(xd, wd):
    """BC3 to BC1: the colour half of each block as it is (its endpoints in four-colour order)."""
    wii = {r[2]: r for r in reversed(resources(wd)) if r[0] == LOADING and r[1] == 4}
    done = {}
    for r in resources(xd):
        if r[0] != LOADING or r[1] != 4 or r[3] in done:
            continue
        src = next((wii[m] for m in wii if m & r[2]), None) or next(wii[m] for m in wii if m & ENGLISH)
        gpu, w, h, _, fmt = xbox_texture(xd, r[3])
        b, ww, wh = wiiu_texture(wd, src)
        if (w, h) != (ww, wh) or fmt != 0x12:
            raise SystemExit('%s: unexpected texture' % r[4])
        bw = (w + 3) // 4
        for y in range(b.shape[0]):
            for x in range(b.shape[1]):
                c0, c1, idx = struct.unpack('<HHI', b[y, x, 8:].tobytes())
                if c0 < c1:
                    c0, c1, idx = c1, c0, idx ^ 0x55555555
                elif c0 == c1:
                    idx = 0
                a = gpu + xbox_tiled(x, y, bw, 8)
                xd[a:a + 8] = swap16(struct.pack('<HHI', c0, c1, idx))
        done[r[3]] = src[4]
        print('%s <- %s' % (r[4], src[4]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--xbox', required=True, help="the Xbox 360 disc's Data folder (read only)")
    ap.add_argument('--wiiu', required=True, help="the Wii U version's Data folder (Main.pkz, Common.pkz)")
    ap.add_argument('--out', required=True, help='where the new Main.pkz and Common.pkz go')
    ap.add_argument('--letters', action='store_true', help='for input_xbox_layout = false')
    ap.add_argument('--preview', help='also write pictures of the result to this folder')
    a = ap.parse_args()
    if os.path.abspath(a.out) in (os.path.abspath(a.xbox), os.path.abspath(a.wiiu)):
        raise SystemExit('--out must be another folder: the originals stay as they are')
    icons = dict(ICONS)
    for k, v in enumerate(BY_LETTER if a.letters else BY_POSITION):
        icons[0x300 + k] = icons[0x31D + k] = v
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)

    x, w = Package(os.path.join(a.xbox, 'Main.pkz')), Package(os.path.join(a.wiiu, 'Main.pkz'))
    xres, wres = ({r[4]: r for r in reversed(resources(p.data))} for p in (x, w))
    blocks, _, _ = wiiu_texture(w.data, wres['Font_Text_01_texture_0'])
    art = decode_bc3(blocks), {g[5]: g for _, g in glyphs(w.data, wres['Font_Text_01'])}
    # (a texture's size is a multiple of 8: the decoded atlas is exactly its size)
    for name in FONTS:
        patch_font(x.data, xres, w.data, wres, name, icons, art, a.preview)
    x.save(os.path.join(a.out, 'Main.pkz'))

    x, w = Package(os.path.join(a.xbox, 'Common.pkz')), Package(os.path.join(a.wiiu, 'Common.pkz'))
    patch_loading(x.data, w.data)
    x.save(os.path.join(a.out, 'Common.pkz'))

    for n in ('Main.pkz', 'Common.pkz'):  # read back as the game will
        p = os.path.join(a.out, n)
        old, new = Package(os.path.join(a.xbox, n)), Package(p)
        if len(old.data) != len(new.data):
            raise SystemExit('%s: wrong size' % n)
        print('%s: %d sectors (were %d), %d bytes, reads back' % (n, len(new.ends), len(old.ends), os.path.getsize(p)))


if __name__ == '__main__':
    sys.exit(main())
