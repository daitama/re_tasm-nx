#!/usr/bin/env python3
"""tasm-nx (2026-12-08): list or extract files of a Wii U disc image (.wux / .wud) with the owner's keys.txt, Windows only
(AES from bcrypt.dll, nothing to install).

  wiiu_extract.py <image> <keys.txt> list [regex]
  wiiu_extract.py <image> <keys.txt> extract <out dir> <regex>

Every key of keys.txt is tried on the disc's partition table; keys are never printed. The files are game data: keep them
out of the repository (out/ is ignored)."""
import ctypes, hashlib, os, re, struct, sys

SECTOR = 0x8000


class Aes:
    """AES-128-CBC decryption (no padding)."""
    _b = ctypes.WinDLL('bcrypt')

    def __init__(self, key):
        self.alg, self.h = ctypes.c_void_p(), ctypes.c_void_p()
        assert not self._b.BCryptOpenAlgorithmProvider(ctypes.byref(self.alg), 'AES', None, 0)
        mode = ctypes.create_unicode_buffer('ChainingModeCBC')
        assert not self._b.BCryptSetProperty(self.alg, 'ChainingMode', mode, ctypes.sizeof(mode), 0)
        assert not self._b.BCryptGenerateSymmetricKey(self.alg, ctypes.byref(self.h), None, 0, key, len(key), 0)

    def dec(self, data, iv=b'\0' * 16):
        out, n = ctypes.create_string_buffer(len(data)), ctypes.c_ulong()
        ivb = ctypes.create_string_buffer(iv, 16)
        r = self._b.BCryptDecrypt(self.h, data, len(data), None, ivb, 16, out, len(data), ctypes.byref(n), 0)
        assert not r, hex(r & 0xFFFFFFFF)
        return out.raw


class Image:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(0x20)
        self.map = None
        if head[:4] == b'WUX0':
            self.ss, _, size = struct.unpack('<IIQ', head[8:24])
            n = (size + self.ss - 1) // self.ss
            self.f.seek(0x20)
            self.map = struct.unpack('<%dI' % n, self.f.read(4 * n))
            self.base = (0x20 + 4 * n + self.ss - 1) // self.ss * self.ss

    def read(self, off, size):
        if self.map is None:
            self.f.seek(off)
            return self.f.read(size)
        out = []
        while size:
            s, o = divmod(off, self.ss)
            n = min(size, self.ss - o)
            self.f.seek(self.base + self.map[s] * self.ss + o)
            out.append(self.f.read(n))
            off += n
            size -= n
        return b''.join(out)


be32 = lambda b, o: struct.unpack_from('>I', b, o)[0]


class Fst:
    def __init__(self, img, base, key, fst_off, fst_size):
        self.img, self.base, self.aes = img, base, Aes(key)
        size = (fst_size + SECTOR - 1) // SECTOR * SECTOR
        d = self.aes.dec(img.read(base + fst_off, size))
        assert d[:4] == b'FST\0', 'not an FST (wrong key?)'
        self.factor, n = be32(d, 4), be32(d, 8)
        self.clusters = [(be32(d, 0x20 + 0x20 * i), be32(d, 0x24 + 0x20 * i), d[0x20 + 0x20 * i + 0x14]) for i in range(n)]
        e = 0x20 + 0x20 * n
        count = be32(d, e + 8)
        names = e + 16 * count
        self.files, stack = [], []
        for i in range(1, count):
            while stack and stack[-1][1] <= i:
                stack.pop()
            t, off, sz, _, cl = struct.unpack_from('>IIIHH', d, e + 16 * i)
            no = names + (t & 0xFFFFFF)
            name = d[no:d.index(b'\0', no)].decode('latin1')
            path = '/'.join([s[0] for s in stack] + [name])
            if (t >> 24) & 1:
                stack.append((name, sz))
            elif not (t >> 24) & 0x80:
                self.files.append((path, off * self.factor, sz, cl))

    def read(self, off, size, cl):
        start, _, mode = self.clusters[cl]
        pos = self.base + start * SECTOR
        if mode == 2:  # hashed: 0x10000 blocks, 0x400 of hashes and 0xFC00 of data
            out, block, skip = [], off // 0xFC00, off % 0xFC00
            while size > 0:
                raw = self.img.read(pos + block * 0x10000, 0x10000)
                h = self.aes.dec(raw[:0x400])
                k = (block % 16) * 20
                data = self.aes.dec(raw[0x400:], h[k:k + 16])
                if hashlib.sha1(data).digest() != h[k:k + 20]:
                    raise IOError('hash mismatch, cluster %d block %d' % (cl, block))
                out.append(data[skip:skip + size])
                size -= len(out[-1])
                skip = 0
                block += 1
            return b''.join(out)
        n = (size + SECTOR - 1) // SECTOR * SECTOR
        return self.aes.dec(self.img.read(pos + off, n), b'\0' * 8 + struct.pack('>Q', off >> 16))[:size]


def open_game(image, keys_path):
    img = Image(image)
    keys = [bytes.fromhex(m.group(1)) for l in open(keys_path, encoding='utf-8', errors='replace')
            if (m := re.match(r'\s*([0-9A-Fa-f]{32})\b', l))]
    toc = img.read(0x18000, SECTOR)
    disc = next((k for k in keys if Aes(k).dec(toc[:16])[:4] == b'\xCC\xA6\xE6\x7B'), None)
    if not disc:
        sys.exit('no key of the file opens this disc')
    t = Aes(disc).dec(toc)
    parts = []
    for i in range(be32(t, 0x1C)):
        e = t[0x800 + 0x80 * i:0x880 + 0x80 * i]
        parts.append((e[:0x19].split(b'\0')[0].decode('latin1'), be32(e, 0x20) * SECTOR))

    def header(base):
        h = img.read(base, 0x40)
        assert h[:4] == b'\xCC\x93\xA4\xF5', 'partition header'
        return be32(h, 4), be32(h, 0x14)  # header size (the FST follows it), FST size

    si = next(b for n, b in parts if n.startswith('SI'))
    hs, fs = header(si)
    sfst = Fst(img, si, disc, hs, fs)
    out = []
    tiks = [f for f in sfst.files if f[0].lower().endswith('title.tik')]
    for path, off, size, cl in tiks:
        tik = sfst.read(off, size, cl)
        tid, enc = tik[0x1DC:0x1E4], tik[0x1BF:0x1CF]
        name = 'GM' + tid.hex().upper()
        base = next((b for n, b in parts if n.upper().startswith(name)), None)
        if base is None:
            continue
        hs, fs = header(base)
        for k in keys:  # the common key is one of the file's
            tk = Aes(k).dec(enc, tid + b'\0' * 8)
            if Aes(tk).dec(img.read(base + hs, 16))[:4] == b'FST\0':
                out.append((name, Fst(img, base, tk, hs, fs)))
                break
        else:
            print(name, ': no common key fits')
    return parts, out


if __name__ == '__main__':
    parts, games = open_game(sys.argv[1], sys.argv[2])
    print('partitions:', [p[0] for p in parts])
    cmd = sys.argv[3]
    rx = re.compile((sys.argv[4] if cmd == 'list' and len(sys.argv) > 4 else sys.argv[5] if cmd == 'extract' else '.'), re.I)
    for name, g in games:
        print(name, len(g.files), 'files')
        for path, off, size, cl in g.files:
            if not rx.search(path):
                continue
            if cmd == 'list':
                print(size, path)
            else:
                p = os.path.join(sys.argv[4], path)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, 'wb') as f:
                    for o in range(0, max(size, 1), 0xFC00 * 512):
                        f.write(g.read(off + o, min(size - o, 0xFC00 * 512), cl) if size else b'')
                print('extracted', size, path)
