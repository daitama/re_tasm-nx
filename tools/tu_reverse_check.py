# tasm-nx (2026-12-13): the reverse map (TU2 -> disc) checked against the real disc -> TU2 rewrite, commit 875139e2 (notes 84).
import sys, re, subprocess, collections
sys.path.insert(0, 'tools')
from tu_image_map import Map
m = Map('out/tu/map_rev.pkl')
TOKEN = re.compile(r'(?<![0-9A-Za-z])((?:0x|(?:__imp__|f_|o_)?sub_|TasmCull|n_|loc_|@)?)(8[23][0-9A-Fa-f]{6})(?![0-9A-Fa-f])')
d = subprocess.run(['git', 'diff', '-U0', '9fffba4e', '875139e2', '--', 'app', 'sdk', 'tools'], capture_output=True, text=True, encoding='utf-8', errors='replace').stdout
pairs = collections.Counter(); bad = collections.Counter(); ex = []
minus, plus = [], []
def flush():
    old = collections.Counter(int(x, 16) for a in minus for _, x in TOKEN.findall(a))
    for b in plus:
        for _, y in TOKEN.findall(b):
            y = int(y, 16)
            if old.get(y):
                old[y] -= 1; continue
            n, how = m.any(y)
            k = how.split()[0]
            pairs[k] += 1
            if n is not None and old.get(n):
                old[n] -= 1
            else:
                bad[k] += 1
                if len(ex) < 15: ex.append('%08X -> %s (%s): %s' % (y, '%08X' % n if n else None, how, b.strip()[:100]))
    minus.clear(); plus.clear()
for l in d.splitlines():
    if l.startswith('-') and not l.startswith('---'): minus.append(l[1:])
    elif l.startswith('+') and not l.startswith('+++'): plus.append(l[1:])
    else: flush()
flush()
print('checked', dict(pairs)); print('wrong', dict(bad))
print('\n'.join(ex))
