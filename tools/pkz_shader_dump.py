#!/usr/bin/env python3
"""tasm-nx (2026-12-01): every shader container in the game's .pkz packages, for Renut's shader cache.

The Amazing Spider-Man (Beenox's Goliath engine, as Edge of Time) keeps its shader containers inside each .pkz package
(docs/tasm-notes.md, "Perbandingan dengan Spider-Man: Edge of Time"); out/renut_shader_dump had only the executable's
245 and the runs' captures, so every area a run had not reached yet drew without its shaders (the console's second
test: 2,468 captured in the rest of Chapter 1). This reads the packages directly:

  .pkz: big-endian header, magic 0xBABEB1B0, u32 sector size (+4), u32 total header size (+8), u32 big chunk size
  (+12), u32 sector count (+16), u32 compressed size (+20), u32 uncompressed size (+24), then the sectors' end offsets
  (u32 each, from +28, relative to the end of the header). Each sector is one zlib stream (or stored as it is).

The decompressed bytes are scanned with tools/renut_shader_dump.py's find_shader_headers (unaligned) and each container
is written as <out>/{vs,ps}_<xxh3_64 of the container>.bin, the name Renut's renderer looks shaders up by. The format
was read from PKZLib (refs/, no licence: read only); no code of it is used here.

  python tools/pkz_shader_dump.py --data ../game/disc/Data --out out/renut_shader_dump [--jobs 8]
"""
import argparse
import os
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xxhash  # noqa: E402
from renut_shader_dump import find_shader_headers  # noqa: E402

MAGIC = 0xBABEB1B0


def inflate_sector(chunk, want, step):
    """A sector's bytes: it ends with a sync flush, not a final block, and the padding after it is not deflate data,
    so it is fed `step` bytes at a time with max_length (zlib parses no further than needed); an error in the padding
    loses only that call's output."""
    d = zlib.decompressobj()
    parts, got, pos = [], 0, 0
    try:
        while got < want and pos < len(chunk):
            data = chunk[pos:pos + step]
            pos += step
            while data and got < want:
                p = d.decompress(data, want - got)
                parts.append(p)
                got += len(p)
                data = d.unconsumed_tail
                if not p:
                    break
    except zlib.error:
        pass
    return b''.join(parts)[:want]


def unpack(raw):
    """The decompressed bytes of a .pkz (or the file itself when it is not compressed)."""
    if len(raw) < 28 or struct.unpack_from('>I', raw, 0)[0] != MAGIC:
        return raw
    sector_size, header = struct.unpack_from('>II', raw, 4)
    sectors, compressed, uncompressed = struct.unpack_from('>III', raw, 16)
    if sectors != (compressed + sector_size - 1) // sector_size:
        raise ValueError('unexpected .pkz header')
    # The table: each sector's end in the UNCOMPRESSED data (from +28; the sector lookup follows it). Compressed sector
    # i is one zlib stream at header + i * sector_size (a whole sector each, padded).
    ends = struct.unpack_from('>%dI' % sectors, raw, 28)
    if ends[-1] != uncompressed:
        raise ValueError('unexpected .pkz sector table')
    out = []
    start = 0
    for i, end in enumerate(ends):
        chunk = raw[header + i * sector_size:header + (i + 1) * sector_size]
        # Each sector ends with a sync flush, not a final block, and the padding after it is not deflate data: fed a
        # little at a time, it stops as soon as the sector's bytes are out.
        want = end - start
        piece = inflate_sector(chunk, want, 4096)
        if len(piece) != want:
            piece = inflate_sector(chunk, want, 1)  # the last sector: an error in its padding drops a call's output
        if len(piece) != want:
            raise ValueError('sector %d: %d bytes, %d expected' % (i, len(piece), end - start))
        out.append(piece)
        start = end
    return b''.join(out)


def dump_file(args):
    path, out_dir = args
    data = unpack(open(path, 'rb').read())
    found = {}
    for h in find_shader_headers(data, aligned=False):
        virt, phys = struct.unpack_from('>II', data, h + 4)
        blob = data[h:h + virt + phys]
        if len(blob) != virt + phys:
            continue
        kind = 'vs' if struct.unpack_from('>I', data, h)[0] & 1 else 'ps'
        name = '%s_%s.bin' % (kind, xxhash.xxh3_64_hexdigest(blob))
        found[name] = blob
    new = 0
    for name, blob in found.items():
        dst = os.path.join(out_dir, name)
        if not os.path.exists(dst):
            with open(dst, 'wb') as f:
                f.write(blob)
            new += 1
    return os.path.basename(path), len(data), len(found), new, sorted(found)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--list', help='write every container name found (one per line) to this file')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    files = sorted(os.path.join(a.data, n) for n in os.listdir(a.data)
                   if n.lower().endswith(('.pkz', '.dat')))
    names = set()
    total_new = 0
    with ProcessPoolExecutor(a.jobs) as ex:
        for name, size, found, new, listed in ex.map(dump_file, [(f, a.out) for f in files]):
            names.update(listed)
            total_new += new
            if found:
                print('%-40s %8.1f MB  %5d containers, %5d new' % (name, size / 1e6, found, new), flush=True)
    if a.list:
        open(a.list, 'w').write('\n'.join(sorted(names)) + '\n')
    vs = sum(1 for n in names if n.startswith('vs_'))
    print('pkz_shader_dump: %d files, %d distinct containers (%d vs, %d ps), %d new in %s'
          % (len(files), len(names), vs, len(names) - vs, total_new, a.out))


if __name__ == '__main__':
    sys.exit(main())
