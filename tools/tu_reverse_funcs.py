# tasm-nx (2026-12-13): which of the port's code addresses (TU2) sit in functions the disc's program has differently (notes 84).
# Needs out/tu/map_rev.pkl: python tools/tu_image_map.py out/tu/tu_image.bin out/tu/disc_image.bin out/tu/map_rev.pkl
import sys, re, bisect, collections, subprocess
sys.path.insert(0, 'tools')
from tu_image_map import Map, Image, BASE
exec(open('tools/tu_rewrite.py', encoding='utf-8').read().split('m = Map(sys.argv[1])')[0].split('from tu_image_map import Map')[1])
m = Map('out/tu/map_rev.pkl'); A = Image('out/tu/tu_image.bin'); B = Image('out/tu/disc_image.bin')
run = lambda *a: subprocess.run(a, capture_output=True, text=True, encoding='utf-8', errors='replace').stdout
first = run('git', 'rev-list', '--max-parents=0', 'HEAD').split()[0]
files = [f for f in run('git', 'diff', '--name-only', '--diff-filter=d', first, 'HEAD', '--', 'app', 'sdk', 'tools').splitlines() if f not in SKIP]
refs = collections.defaultdict(set)
for f in files:
    if f.startswith('app/generated') or not re.search(r'\.(cpp|h|inc|txt|toml|py|cmake|ps1|json|hlsl|hlsli)$', f): continue
    raw = open(f, encoding='utf-8', errors='surrogateescape').read()
    if not TOKEN.search(raw): continue
    lines = raw.splitlines()
    if WHOLE.match(f): ours = range(len(lines))
    else:
        bl = run('git', 'blame', '-s', '-l', '--root', 'HEAD', '--', f).splitlines()
        ours = [i for i, l in enumerate(bl) if not l.lstrip('^').startswith(first[:39])]
    for i in ours:
        if i >= len(lines): continue
        for k in TOKEN.finditer(lines[i]):
            if OTHER.search(lines[i][:k.start()]): continue
            a = int(k[2], 16); o = a - BASE
            if A.text[0] <= o < A.text[0] + A.text[1]: refs[a].add(f)
starts = [A.text[0] + 4 * s for s in A.starts]; bstart = {s: i for i, s in enumerate(B.starts)}
sa, sb = A.spans(), B.spans()
same = diff = nopair = 0; changed = collections.defaultdict(set)
for a, fs in refs.items():
    i = bisect.bisect_right(starts, a - BASE) - 1
    x, y = sa[i]
    j = m.pairs.get(x)
    if j is None or j not in bstart:
        nopair += 1; changed['(no paired function) %08X' % (BASE + starts[i])] |= fs; continue
    bx, by = sb[bstart[j]]
    if A.b[x:y] == B.b[bx:by]: same += 1
    else:
        diff += 1; changed['%08X -> disc %08X (%d vs %d instr)' % (BASE + starts[i], BASE + B.text[0] + 4 * bx, y - x, by - bx)] |= fs
print('code addresses the port names:', len(refs), 'in identical functions:', same, 'in changed functions:', diff, 'no paired function:', nopair)
print('changed functions:', len(changed))
for k, fs in sorted(changed.items()): print(' ', k, sorted(fs)[:4])
