"""re_tasm-nx (2026-12-22): the start menu's QR codes (app/src/tasm_qr_codes.h), with no QR library.

A byte-mode QR encoder after ISO/IEC 18004 (versions 1-6, error correction M, the mask with the lowest penalty), and a
reader written apart from it (format from the symbol, its own zigzag, the Reed-Solomon syndromes) that each symbol must
pass before the header is written.

  py -3.14 tools/make_qr.py                 writes app/src/tasm_qr_codes.h
  py -3.14 tools/make_qr.py --png <folder>  also writes one PNG per code (to scan with a phone)
"""
import argparse
import os
import sys

CODES = [  # (C++ name, text)
    ('kQrSource', 'https://github.com/daitama/re_tasm-nx'),
    ('kQrSupport', 'https://dnds.carrd.co/'),
]

# Error correction M, versions 1-6: EC codewords per block, number of blocks (ISO/IEC 18004 table 9).
ECC_PER_BLOCK = [None, 10, 16, 26, 18, 24, 16]
NUM_BLOCKS = [None, 1, 1, 1, 2, 2, 4]
FORMAT_M = 0  # the two format bits of level M

# GF(256), polynomial 0x11D.
EXP = [0] * 512
LOG = [0] * 256
_x = 1
for _i in range(255):
    EXP[_i] = _x
    LOG[_x] = _i
    _x <<= 1
    if _x & 0x100:
        _x ^= 0x11D
for _i in range(255, 512):
    EXP[_i] = EXP[_i - 255]


def gmul(a, b):
    return 0 if a == 0 or b == 0 else EXP[LOG[a] + LOG[b]]


def rs_divisor(degree):
    # The generator (x - a^0)(x - a^1)...(x - a^(degree-1)), highest power first, the leading 1 left out.
    r = [0] * (degree - 1) + [1]
    root = 1
    for _ in range(degree):
        for j in range(degree):
            r[j] = gmul(r[j], root)
            if j + 1 < degree:
                r[j] ^= r[j + 1]
        root = gmul(root, 2)
    return r


def rs_remainder(data, divisor):
    r = [0] * len(divisor)
    for b in data:
        f = b ^ r.pop(0)
        r.append(0)
        for i, c in enumerate(divisor):
            r[i] ^= gmul(c, f)
    return r


def raw_modules(ver):
    n = (16 * ver + 128) * ver + 64
    if ver >= 2:
        k = ver // 7 + 2
        n -= (25 * k - 10) * k - 55
        if ver >= 7:
            n -= 36
    return n


def alignment_positions(ver):
    if ver == 1:
        return []
    k = ver // 7 + 2
    size = ver * 4 + 17
    step = (ver * 4 + k * 2 + 1) // (k * 2 - 2) * 2
    out = [6]
    pos = size - 7
    rest = []
    for _ in range(k - 1):
        rest.insert(0, pos)
        pos -= step
    return out + rest


def format_bits(mask):
    data = FORMAT_M << 3 | mask
    rem = data
    for _ in range(10):
        rem = (rem << 1) ^ ((rem >> 9) * 0x537)
    return (data << 10 | (rem & 0x3FF)) ^ 0x5412


MASKS = [
    lambda x, y: (x + y) % 2 == 0,
    lambda x, y: y % 2 == 0,
    lambda x, y: x % 3 == 0,
    lambda x, y: (x + y) % 3 == 0,
    lambda x, y: (x // 3 + y // 2) % 2 == 0,
    lambda x, y: x * y % 2 + x * y % 3 == 0,
    lambda x, y: (x * y % 2 + x * y % 3) % 2 == 0,
    lambda x, y: ((x + y) % 2 + x * y % 3) % 2 == 0,
]


class Symbol:
    def __init__(self, ver):
        self.ver = ver
        self.size = ver * 4 + 17
        self.m = [[False] * self.size for _ in range(self.size)]  # [y][x], True = dark
        self.fn = [[False] * self.size for _ in range(self.size)]

    def set_fn(self, x, y, dark):
        self.m[y][x] = dark
        self.fn[y][x] = True

    def draw_functions(self):
        n = self.size
        for i in range(n):
            self.set_fn(6, i, i % 2 == 0)
            self.set_fn(i, 6, i % 2 == 0)
        for cx, cy in ((3, 3), (n - 4, 3), (3, n - 4)):
            for dy in range(-4, 5):
                for dx in range(-4, 5):
                    x, y = cx + dx, cy + dy
                    if 0 <= x < n and 0 <= y < n:
                        d = max(abs(dx), abs(dy))
                        self.set_fn(x, y, d != 2 and d != 4)
        pos = alignment_positions(self.ver)
        last = len(pos) - 1
        for i, px in enumerate(pos):
            for j, py in enumerate(pos):
                if (i, j) in ((0, 0), (0, last), (last, 0)):
                    continue
                for dy in range(-2, 3):
                    for dx in range(-2, 3):
                        self.set_fn(px + dx, py + dy, max(abs(dx), abs(dy)) != 1)
        self.draw_format(0)  # reserved; written again with the chosen mask

    def draw_format(self, mask):
        n = self.size
        bits = format_bits(mask)
        b = lambda i: (bits >> i) & 1 == 1
        for i in range(6):
            self.set_fn(8, i, b(i))
        self.set_fn(8, 7, b(6))
        self.set_fn(8, 8, b(7))
        self.set_fn(7, 8, b(8))
        for i in range(9, 15):
            self.set_fn(14 - i, 8, b(i))
        for i in range(8):
            self.set_fn(n - 1 - i, 8, b(i))
        for i in range(8, 15):
            self.set_fn(8, n - 15 + i, b(i))
        self.set_fn(8, n - 8, True)  # the dark module

    def draw_codewords(self, data):
        n = self.size
        i = 0
        right = n - 1
        while right >= 1:
            if right == 6:
                right = 5
            for vert in range(n):
                for j in range(2):
                    x = right - j
                    upward = ((right + 1) & 2) == 0
                    y = n - 1 - vert if upward else vert
                    if not self.fn[y][x] and i < len(data) * 8:
                        self.m[y][x] = (data[i >> 3] >> (7 - (i & 7))) & 1 == 1
                        i += 1
            right -= 2
        assert i == len(data) * 8

    def apply_mask(self, mask):
        f = MASKS[mask]
        for y in range(self.size):
            for x in range(self.size):
                if not self.fn[y][x] and f(x, y):
                    self.m[y][x] = not self.m[y][x]

    def penalty(self):
        n, m, p = self.size, self.m, 0
        lines = [m[y] for y in range(n)] + [[m[y][x] for y in range(n)] for x in range(n)]
        for line in lines:  # runs of five or more, and the finder-like pattern
            run = 1
            for k in range(1, n + 1):
                if k < n and line[k] == line[k - 1]:
                    run += 1
                else:
                    if run >= 5:
                        p += 3 + run - 5
                    run = 1
            pat = [True, False, True, True, True, False, True]
            for k in range(n - 6):
                if line[k:k + 7] == pat:
                    before = line[max(0, k - 4):k]
                    after = line[k + 7:k + 11]
                    if (k < 4 or not any(before)) or (k + 11 > n or not any(after)):
                        p += 40
        for y in range(n - 1):  # 2x2 blocks
            for x in range(n - 1):
                c = m[y][x]
                if c == m[y][x + 1] == m[y + 1][x] == m[y + 1][x + 1]:
                    p += 3
        dark = sum(sum(r) for r in m)
        p += abs(dark * 20 - n * n * 10) // (n * n) * 10
        return p


def encode(text):
    data = text.encode('utf-8')
    for ver in range(1, len(ECC_PER_BLOCK)):
        total = raw_modules(ver) // 8
        cap = total - ECC_PER_BLOCK[ver] * NUM_BLOCKS[ver]
        if 4 + 8 + 8 * len(data) <= cap * 8:
            break
    else:
        raise SystemExit(f'too long for versions 1-6: {text}')
    bits = [0, 1, 0, 0] + [(len(data) >> (7 - i)) & 1 for i in range(8)]
    for c in data:
        bits += [(c >> (7 - i)) & 1 for i in range(8)]
    bits += [0] * min(4, cap * 8 - len(bits))
    bits += [0] * (-len(bits) % 8)
    words = [int(''.join(map(str, bits[i:i + 8])), 2) for i in range(0, len(bits), 8)]
    pad = 0xEC
    while len(words) < cap:
        words.append(pad)
        pad ^= 0xEC ^ 0x11
    # The blocks and their interleaving.
    nb, ecl = NUM_BLOCKS[ver], ECC_PER_BLOCK[ver]
    short_count = nb - total % nb
    short_len = total // nb
    div = rs_divisor(ecl)
    blocks, k = [], 0
    for i in range(nb):
        dl = short_len - ecl + (0 if i < short_count else 1)
        dat = words[k:k + dl]
        k += dl
        ecc = rs_remainder(dat, div)
        if i < short_count:
            dat = dat + [0]
        blocks.append(dat + ecc)
    out = []
    for i in range(len(blocks[0])):
        for j, b in enumerate(blocks):
            if i != short_len - ecl or j >= short_count:
                out.append(b[i])
    assert len(out) == total
    best = None
    for mask in range(8):
        s = Symbol(ver)
        s.draw_functions()
        s.draw_codewords(out)
        s.apply_mask(mask)
        s.draw_format(mask)
        pen = s.penalty()
        if best is None or pen < best[0]:
            best = (pen, s, mask)
    return best[1], best[2]


# ---- The reader: written from the standard, not from the code above. ----

def read_back(sym):
    m, n = sym.m, sym.size
    ver = (n - 17) // 4
    # Format: the first copy, bits 14..0 around the top-left finder.
    seq = [(8, 0), (8, 1), (8, 2), (8, 3), (8, 4), (8, 5), (8, 7), (8, 8), (7, 8), (5, 8), (4, 8), (3, 8), (2, 8),
           (1, 8), (0, 8)]  # (x, y) of bit 0 .. bit 14
    raw = sum((1 << i) for i, (x, y) in enumerate(seq) if m[y][x])
    fmt = None
    for cand in range(32):
        d = cand
        r = d
        for _ in range(10):
            r = (r << 1) ^ ((r >> 9) * 0x537)
        if ((d << 10 | (r & 0x3FF)) ^ 0x5412) == raw:
            fmt = cand
    assert fmt is not None, 'format bits do not decode'
    level, mask = fmt >> 3, fmt & 7
    assert level == FORMAT_M
    # The function modules, marked again here.
    func = [[False] * n for _ in range(n)]
    for y in range(n):
        for x in range(n):
            if x == 6 or y == 6:
                func[y][x] = True
            if (x < 9 and y < 9) or (x >= n - 8 and y < 9) or (x < 9 and y >= n - 8):
                func[y][x] = True
    if ver >= 2:
        al = alignment_positions(ver)
        for ay in al:
            for ax in al:
                if func[ay][ax]:
                    continue
                for y in range(ay - 2, ay + 3):
                    for x in range(ax - 2, ax + 3):
                        func[y][x] = True
    # Read upwards and downwards in two-column strips from the right, skipping column 6.
    bits = []
    col = n - 1
    up = True
    while col > 0:
        if col == 6:
            col -= 1
        rows = range(n - 1, -1, -1) if up else range(n)
        for y in rows:
            for x in (col, col - 1):
                if not func[y][x]:
                    v = m[y][x] ^ MASKS[mask](x, y)
                    bits.append(1 if v else 0)
        up = not up
        col -= 2
    total = raw_modules(ver) // 8
    words = [int(''.join(map(str, bits[i * 8:i * 8 + 8])), 2) for i in range(total)]
    nb, ecl = NUM_BLOCKS[ver], ECC_PER_BLOCK[ver]
    short_count = nb - total % nb
    short_len = total // nb
    data_lens = [short_len - ecl + (0 if i < short_count else 1) for i in range(nb)]
    blocks = [[] for _ in range(nb)]
    it = iter(words)
    for i in range(max(data_lens)):
        for b in range(nb):
            if i < data_lens[b]:
                blocks[b].append(next(it))
    for i in range(ecl):
        for b in range(nb):
            blocks[b].append(next(it))
    data = []
    for b in range(nb):
        cw = blocks[b]
        # Syndromes: the codeword polynomial at a^0..a^(ecl-1) must be 0.
        for k in range(ecl):
            s = 0
            for c in cw:
                s = gmul(s, EXP[k]) ^ c
            assert s == 0, f'block {b}: syndrome {k} is {s}'
        data += cw[:data_lens[b]]
    bitstr = ''.join(f'{w:08b}' for w in data)
    assert bitstr[:4] == '0100', 'not byte mode'
    count = int(bitstr[4:12], 2)
    return bytes(int(bitstr[12 + 8 * i:20 + 8 * i], 2) for i in range(count)).decode('utf-8')


def self_test():
    # Reed-Solomon: the 1-M "HELLO WORLD" example (thonky.com's QR tutorial).
    d = [32, 91, 11, 120, 209, 114, 220, 77, 67, 64, 236, 17, 236, 17, 236, 17]
    assert rs_remainder(d, rs_divisor(10)) == [196, 35, 39, 119, 235, 215, 231, 226, 93, 23], 'RS'
    # Format bits: M with mask 0 is 101010000010010, L (01) with mask 4 is 110011000101111.
    assert format_bits(0) == 0b101010000010010
    global FORMAT_M
    keep, FORMAT_M = FORMAT_M, 1
    assert format_bits(4) == 0b110011000101111
    FORMAT_M = keep
    assert alignment_positions(2) == [6, 18] and alignment_positions(6) == [6, 34]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--png')
    a = ap.parse_args()
    self_test()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = ['// Written by tools/make_qr.py (re_tasm-nx): the start menu\'s QR codes. Do not edit; run the script.',
           '#pragma once', '#include <cstdint>', '', 'namespace tasm {', '',
           'struct QrCode {', '  int size;                 // modules per side',
           '  const char* text;', '  const std::uint64_t* rows;  // one row per module line, bit x = column x (1 = dark)',
           '};', '']
    for name, text in CODES:
        sym, mask = encode(text)
        assert read_back(sym) == text
        print(f'{name}: version {sym.ver} ({sym.size}x{sym.size}), mask {mask}, {text}')
        rows = [sum(1 << x for x in range(sym.size) if sym.m[y][x]) for y in range(sym.size)]
        out.append(f'inline constexpr std::uint64_t {name}Rows[{sym.size}] = {{')
        for i in range(0, len(rows), 4):
            out.append('    ' + ', '.join(f'0x{r:016x}ull' for r in rows[i:i + 4]) + ',')
        out.append('};')
        out.append(f'inline constexpr QrCode {name}{{{sym.size}, "{text}", {name}Rows}};')
        out.append('')
        if a.png:
            from PIL import Image
            q, px = 4, 10
            img = Image.new('L', ((sym.size + 2 * q) * px,) * 2, 255)
            for y in range(sym.size):
                for x in range(sym.size):
                    if sym.m[y][x]:
                        img.paste(0, ((x + q) * px, (y + q) * px, (x + q + 1) * px, (y + q + 1) * px))
            os.makedirs(a.png, exist_ok=True)
            img.save(os.path.join(a.png, name + '.png'))
    out.append('}  // namespace tasm')
    path = os.path.join(root, 'app', 'src', 'tasm_qr_codes.h')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out) + '\n')
    print('wrote', path)


if __name__ == '__main__':
    sys.exit(main())
