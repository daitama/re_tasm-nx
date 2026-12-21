#!/usr/bin/env python3
"""tasm-nx (2026-12-21, the web installer): where each shader container sits in the game's .pkz packages, for
tasm-nx-installer's tools/make_release.py --records (its lib/sources.js reads them with the "pkz" coding).

A .pkz (tools/pkz_shader_dump.py has the format) is a run of sectors of `sector_size` bytes, each one zlib stream cut
off at the sector's end (no final block, no checksum). A record is a run of consecutive sectors of one file:

  offset    the first sector's start in the file; stored: up to the last sector's end (or the end of the file)
  sectors   each sector's decoded size: the page (lib/pkz.js) inflates each sector until it has that many bytes
  containers  {at, length, sha256} in the record's decoded bytes (the sectors' joined)

An uncompressed package (no 0xBABEB1B0 header) gets "raw" records of its plain bytes.

Each container of the dump is listed once (its first file in name order). The disc default.xex's 245 (the dump has
the disc's: the renderer maps title update 2's hashes to them, tu2_shader_hashes.inc) are left to make_release.py
--image, which lists them by SHA-256 for the page's scan of default.xex. The rest are listed as "nro_shaders" (the
release NRO carries them: tools/renut_release_shaders.py --keep): the DLC's and any the game makes at run time.

  python tools/tasm_shader_records.py --data ../game/disc/Data --dump out/renut_shader_dump --image <the disc default.xex's image>
      --dlc-list out/dlc_shaders.txt --out out/tasm_shader_records.json
"""
import argparse
import hashlib
import json
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xxhash  # noqa: E402
from pkz_shader_dump import MAGIC, inflate_sector  # noqa: E402
from renut_shader_dump import find_shader_headers  # noqa: E402

def find(data, names):
    """The dump's containers in data, each name once: (name, offset, length, sha256) in offset order."""
    found, seen = [], set()
    for h in find_shader_headers(data, aligned=False):
        virt, phys = struct.unpack_from('>II', data, h + 4)
        blob = data[h:h + virt + phys]
        if len(blob) != virt + phys:
            continue
        kind = 'vs' if struct.unpack_from('>I', data, h)[0] & 1 else 'ps'
        name = '%s_%s' % (kind, xxhash.xxh3_64_hexdigest(blob))
        if name in names and name not in seen:
            seen.add(name)
            found.append((name, h, len(blob), hashlib.sha256(blob).hexdigest()))
    return sorted(found, key=lambda f: f[1])


RAW_GAP = 1 << 16  # containers of an uncompressed package closer than this share a record


def raw_records(raw, rel, names):
    """A package stored without compression (50 of the disc's .pkz): records of the plain bytes."""
    records = []
    for name, h, n, sha in find(raw, names):
        if records and h - (records[-1]['offset'] + records[-1]['stored']) <= RAW_GAP:
            r = records[-1]
            r['stored'] = r['size'] = max(r['stored'], h + n - r['offset'])
        else:
            r = {'file': rel, 'offset': h, 'stored': n, 'size': n, 'codec': 'raw', 'containers': []}
            records.append(r)
        r['containers'].append({'name': name, 'at': h - r['offset'], 'length': n, 'sha256': sha})
    return records, 'not compressed: %d containers, %d records' % (sum(len(r['containers']) for r in records),
                                                                   len(records))


def scan(args):
    path, rel, names = args
    raw = open(path, 'rb').read()
    if len(raw) < 28 or struct.unpack_from('>I', raw, 0)[0] != MAGIC:
        return (rel, *raw_records(raw, rel, names))
    sector_size, header = struct.unpack_from('>II', raw, 4)
    count, _compressed, uncompressed = struct.unpack_from('>III', raw, 16)
    ends = struct.unpack_from('>%dI' % count, raw, 28)
    starts = (0,) + ends[:-1]
    pieces = []
    for i in range(count):
        chunk = raw[header + i * sector_size:header + (i + 1) * sector_size]
        want = ends[i] - starts[i]
        piece = inflate_sector(chunk, want, 4096)
        if len(piece) != want:
            piece = inflate_sector(chunk, want, 1)
        if len(piece) != want:
            return rel, None, 'sector %d: %d of %d bytes' % (i, len(piece), want)
        pieces.append(piece)
    found = find(b''.join(pieces), names)
    # the sectors each container covers, merged into runs
    runs = []
    for name, h, n, sha in found:
        first = next(i for i in range(count) if ends[i] > h)
        last = next(i for i in range(first, count) if ends[i] >= h + n)
        if runs and first <= runs[-1]['last'] + 1:
            runs[-1]['last'] = max(runs[-1]['last'], last)
        else:
            runs.append({'first': first, 'last': last, 'items': []})
        runs[-1]['items'].append((name, h, n, sha))
    records = []
    for run in runs:
        first, last = run['first'], run['last']
        offset = header + first * sector_size
        base = starts[first]
        records.append({
            'file': rel, 'offset': offset, 'stored': min(len(raw), header + (last + 1) * sector_size) - offset,
            'size': ends[last] - base, 'codec': 'pkz', 'sector_size': sector_size,
            'sectors': [ends[i] - starts[i] for i in range(first, last + 1)],
            'containers': [{'name': nm, 'at': h - base, 'length': n, 'sha256': sha} for nm, h, n, sha in run['items']],
        })
    return rel, records, '%d containers, %d records, %d sectors' % (
        len(found), len(records), sum(len(r['sectors']) for r in records))


def image_names(path):
    data = open(path, 'rb').read()
    out = set()
    for h in find_shader_headers(data):
        virt, phys = struct.unpack_from('>II', data, h + 4)
        blob = data[h:h + virt + phys]
        kind = 'vs' if struct.unpack_from('>I', data, h)[0] & 1 else 'ps'
        out.add('%s_%s' % (kind, xxhash.xxh3_64_hexdigest(blob)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', required=True, help="the game's Data folder")
    ap.add_argument('--dump', required=True, help='out/renut_shader_dump')
    ap.add_argument('--image', help="the disc default.xex's decoded image (tasm-nx-installer out/disc_image.bin): its shaders are not the NRO's")
    ap.add_argument('--dlc-list', help="the DLC's shader names, one a line (tools/pkz_shader_dump.py --list)")
    ap.add_argument('--out', required=True)
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    a = ap.parse_args()
    names = {n[:-4].lower() for n in os.listdir(a.dump) if n.endswith('.bin')}
    files = sorted(n for n in os.listdir(a.data) if n.lower().endswith('.pkz'))
    data_dir_name = os.path.basename(os.path.normpath(a.data))
    jobs = [(os.path.join(a.data, n), '%s/%s' % (data_dir_name, n), names) for n in files]
    records, listed, bad = [], set(), []
    with ProcessPoolExecutor(a.jobs) as ex:
        for rel, recs, what in ex.map(scan, jobs):
            if recs is None:
                bad.append('%s: %s' % (rel, what))
                continue
            for r in recs:
                # each container once: drop the ones an earlier file listed, and a record left with none
                r['containers'] = [c for c in r['containers'] if c['name'] not in listed]
                for c in r['containers']:
                    listed.add(c.pop('name'))
                if r['containers']:
                    records.append(r)
            print('%-44s %s' % (rel, what), flush=True)
    if bad:
        sys.exit('tasm_shader_records: ' + '; '.join(bad))
    rest = names - listed
    image = image_names(a.image) & rest if a.image else set()
    dlc = (set(open(a.dlc_list).read().split()) & rest) - image if a.dlc_list else set()
    other = rest - image - dlc
    nro = {}
    if dlc:
        nro['DLC packages'] = sorted(dlc)
    if other:
        nro['made at run time (in no game file)'] = sorted(other)
    json.dump({'records': records, 'nro_shaders': nro}, open(a.out, 'w', encoding='utf-8'), separators=(',', ':'))
    print('tasm_shader_records: %d shaders: %d in %d records of %d files, %d in default.xex, %d in the NRO (%s)' % (
        len(names), len(listed), len(records), len({r['file'] for r in records}), len(image), len(rest - image),
        ', '.join('%s %d' % (k.split(' (')[0], len(v)) for k, v in nro.items())))


if __name__ == '__main__':
    sys.exit(main())
