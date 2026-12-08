#!/usr/bin/env python3
"""tasm-nx (2026-12-09, title update 2): every guest address of one image of the game (the disc's program, 0.0.0.6) to another's
(the title update's, 0.0.2.6), from the two decrypted images alone (the generator's REXGLUE_DUMP_IMAGE).

The code: both .text sections as instruction words with branch targets and lis / D-form immediates blanked, aligned function by
function (.pdata's starts) with difflib, then inside each pair that is not equal. The data: each aligned pair of instructions
that builds an address (lis + addi / ori / a load or store) votes for old -> new; then .rdata and .data aligned as bytes between
the voted points.
  python tools/tu_image_map.py <old image> <new image> <out.pkl>
As a module: Map(path).code(address), .data(address) -> (new, how) or (None, why)."""
import bisect
import collections
import difflib
import pickle
import struct
import sys

BASE = 0x82000000


def sections(d):
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    n = struct.unpack_from('<H', d, pe + 6)[0]
    o = pe + 24 + struct.unpack_from('<H', d, pe + 20)[0]
    return {d[o + 40 * i:o + 40 * i + 8].rstrip(b'\0').decode(): struct.unpack_from('<II', d, o + 40 * i + 8)[::-1] for i in range(n)}


DFORM = set(range(32, 56)) | {14, 12, 13, 24, 25, 58, 62, 7, 8}


def blank(w):
    op = w >> 26
    if op == 18:
        return w & 0xFC000003
    if op == 15:
        return w & 0xFFE00000 if (w >> 16) & 31 == 0 else w & 0xFFFF0000
    if op in DFORM and (w >> 16) & 31 not in (1,):
        return w & 0xFFFF0000
    return w


class Image:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        self.s = sections(self.d)
        self.text = self.s['.text']
        a, n = self.text
        self.w = struct.unpack_from('>%dI' % (n // 4), self.d, a)
        self.b = [blank(w) for w in self.w]
        p, size = self.s['.pdata']
        starts = []
        for i in range(size // 8):
            x = struct.unpack_from('>I', self.d, p + 8 * i)[0] - BASE
            if a <= x < a + n and not x & 3:
                starts.append((x - a) // 4)
        self.starts = sorted(set(starts) | {0})

    def spans(self):
        return list(zip(self.starts, self.starts[1:] + [len(self.w)]))


def align(pairs, A, B, a0, a1, b0, b1):
    """Instruction pairs of two spans."""
    x, y = A[a0:a1], B[b0:b1]
    if x == y:
        for i in range(a1 - a0):
            pairs[a0 + i] = b0 + i
        return
    for i, j, n in difflib.SequenceMatcher(None, x, y, False).get_matching_blocks():
        for k in range(n):
            pairs[a0 + i + k] = b0 + j + k


def main(old, new, out):
    A, B = Image(old), Image(new)
    sa, sb = A.spans(), B.spans()
    ha = [hash(tuple(A.b[x:y])) for x, y in sa]
    hb = [hash(tuple(B.b[x:y])) for x, y in sb]
    pairs = {}
    fpair = {}
    # functions whose content occurs once in each, in an increasing order: the frame of the alignment
    ca, cb = collections.Counter(ha), collections.Counter(hb)
    ib = {h: i for i, h in enumerate(hb) if cb[h] == 1}
    cand = [(i, ib[h]) for i, h in enumerate(ha) if ca[h] == 1 and h in ib]
    tails, prev, idx = [], {}, []
    for k, (_, j) in enumerate(cand):
        p = bisect.bisect_left(tails, j)
        prev[k] = idx[p - 1] if p else None
        if p == len(tails):
            tails.append(j), idx.append(k)
        else:
            tails[p], idx[p] = j, k
    chain, k = [], idx[-1]
    while k is not None:
        chain.append(cand[k])
        k = prev[k]
    chain = [(-1, -1)] + chain[::-1] + [(len(sa), len(sb))]
    print('functions %d -> %d; unique equal %d, in order %d' % (len(sa), len(sb), len(cand), len(chain) - 2))
    gaps = 0
    for (i0, j0), (i1, j1) in zip(chain, chain[1:]):
        if i0 >= 0:
            fpair[i0] = j0
            align(pairs, A.b, B.b, *sa[i0], *sb[j0])
        if i1 - i0 > 1 and j1 - j0 > 1:
            gaps += 1
            a0, a1, b0, b1 = sa[i0 + 1][0], sa[i1 - 1][1], sb[j0 + 1][0], sb[j1 - 1][1]
            if (a1 - a0) * (b1 - b0) > 4e9:
                print('a large gap', i0, i1, j0, j1)
            align(pairs, A.b, B.b, a0, a1, b0, b1)
    print('%d gaps; instructions paired %d of %d (new %d)' % (gaps, len(pairs), len(A.w), len(B.w)))
    # data votes
    votes = collections.defaultdict(collections.Counter)
    for x, y in sa:
        ra, rb = {}, {}
        for i in range(x, y):
            j = pairs.get(i)
            w = A.w[i]
            op, d, r = w >> 26, (w >> 21) & 31, (w >> 16) & 31
            if j is None:
                if op in (14, 15, 24, 32):
                    ra.pop(d, None)
                continue
            v = B.w[j]
            if op == 15 and r == 0:
                ra[d], rb[d] = (w & 0xFFFF) << 16, (v & 0xFFFF) << 16
                continue
            if r in ra and (op == 14 or 32 <= op < 56 or op in (58, 62)):
                sx = lambda q: (q & 0xFFFF) - ((q & 0x8000) << 1)
                a, b = (ra[r] + sx(w)) & 0xFFFFFFFF, (rb[r] + sx(v)) & 0xFFFFFFFF
                if op in (58, 62):
                    a, b = a & ~3, b & ~3
                votes[a][b] += 1
            if op == 14 or 32 <= op < 48 and op not in (36, 37, 38, 39, 44, 45, 47):
                ra.pop(d, None)
    vote = {a: (c.most_common(1)[0][0], c.most_common(1)[0][1], sum(c.values())) for a, c in votes.items()
            if BASE <= a < BASE + len(A.d)}
    bad = sum(1 for v in vote.values() if v[1] * 2 <= v[2])
    print('data addresses voted %d, without a majority %d' % (len(vote), bad))
    pickle.dump({'pairs': pairs, 'vote': vote, 'old': old, 'new': new, 'ta': A.text, 'tb': B.text, 'sa': A.s, 'sb': B.s}, open(out, 'wb'))


class Map:
    def __init__(self, path):
        m = pickle.load(open(path, 'rb'))
        self.__dict__.update(m)
        self.votes = sorted(a for a, v in self.vote.items() if v[1] * 2 > v[2])
        self.A, self.B = open(self.old, 'rb').read(), open(self.new, 'rb').read()

    def code(self, a):
        i = (a - BASE - self.ta[0]) // 4
        if i in self.pairs:
            return BASE + self.tb[0] + 4 * self.pairs[i] + (a & 3), 'exact'
        # an end: the address after a paired instruction
        if i - 1 in self.pairs:
            return BASE + self.tb[0] + 4 * self.pairs[i - 1] + 4, 'after'
        return None, 'no pair'

    def data(self, a):
        v = self.vote.get(a)
        if v and v[1] * 2 > v[2]:
            return v[0], 'voted %d/%d' % v[1:]
        k = bisect.bisect_left(self.votes, a)
        lo = self.votes[k - 1] if k else None
        hi = self.votes[k] if k < len(self.votes) else None
        dl = self.vote[lo][0] - lo if lo else None
        dh = self.vote[hi][0] - hi if hi else None
        o = a - BASE
        if dl is not None and dl == dh:
            return a + dl, 'between'
        for d in (dl, dh):
            if d is not None and any(self.A[o:o + 16]) and self.A[o - 8:o + 16] == self.B[o + d - 8:o + d + 16]:
                return a + d, 'bytes'
        return None, 'between %s %s' % (dl, dh)

    def any(self, a):
        o = a - BASE
        for s in ('PSFD00',):  # code of the same size in both, moved as a whole
            (x, n), (y, m) = self.sa[s], self.sb[s]
            if x <= o < x + n and n == m:
                return a + y - x, 'section'
        return self.code(a) if self.ta[0] <= o < self.ta[0] + self.ta[1] else self.data(a)


if __name__ == '__main__':
    main(*sys.argv[1:4])
