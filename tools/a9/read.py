#!/usr/bin/env python3
"""read.py [-n N] [self|incl|tree REGEX|callers REGEX|hot REGEX] : what a9.c counted, per picture, in thousands of cycles (444 = 1 ms on the Vita).
A9_TXT, A9_MAP: other files; A9_EXE: the bench program (built with BH_CFLAGS=-no-pie)."""
import bisect, collections, json, os, re, subprocess, sys
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
LIBS = HOME+'/blockheads/apk/lib/armeabi-v7a'
pics = None; mods = []
for i, l in enumerate(open(os.environ.get('A9_MAP', '/tmp/h1/a9-map.txt'))):
    if i == 0: pics = int(l); continue
    a, s, n = l.split(); mods.append((int(a, 16), int(s, 16), n))
if os.environ.get('A9_PICS'): pics = int(os.environ['A9_PICS'])
mods.sort()
def syms(path):
    out = {}
    for l in subprocess.run([HOME+'/vitasdk/bin/arm-vita-eabi-readelf', '-sW', path], capture_output=True, text=True).stdout.splitlines():
        p = l.split()
        if len(p) >= 8 and p[3] == 'FUNC' and p[6] != 'UND': out.setdefault(int(p[1], 16) & ~1, p[7].split('@')[0])
    return out
T = {}
for b, s, n in mods:
    t = syms(f'{LIBS}/{n}')
    if n == 'libApplication.so':
        t.update({v & ~1: k for k, v in json.load(open(HOME+'/blockheads/objc.json')).items()})
    T[n] = sorted(t.items())
exe = os.environ.get('A9_EXE', '/tmp/h1/bh-070/run_game'); E = sorted(syms(exe).items())
C = []                                           # the C library and its mathematics
try:
    seen = {}
    for l in open(os.environ.get('A9_LIBS', '/tmp/h1/a9-libs.txt')):
        p = l.split()
        if len(p) > 5 and '.so' in p[5] and p[5] not in seen: seen[p[5]] = int(p[0].split('-')[0], 16) - int(p[2], 16)
    for f, base in seen.items(): C += [(a + base, n) for a, n in syms(f if os.path.exists(f) else '/usr/arm-linux-gnueabihf' + f).items()]
    C.sort()
except OSError: pass
names = {}
def look(t, x):
    i = bisect.bisect(t, (x, '~')) - 1
    return (t[i][1], x - t[i][0]) if i >= 0 else ('?', x)
def name(x, exact=True):
    k = (x, exact)
    if k in names: return names[k]
    r = None
    for b, s, n in mods:
        if b <= x < b + s:
            f, o = look(T[n], x - b); short = n[3:-3]
            r = f if o == 0 else f'{short}+{x - b:#x}' + (f' ({f}+{o:#x})' if o < 0x4000 else '')
            if not exact: r = f
    if r is None:
        f, o = look(E, x); r = ('ours:' + f if x < 0x3000000 else f'libc:{look(C, x)[0]}' if C else f'libc:{x:#x}') + ('' if o == 0 or not exact or x >= 0x3000000 else f'+{o:#x}')
    names[k] = r
    return r
N = {}; kids = collections.defaultdict(list); tbs = []
for l in open(os.environ.get('A9_TXT', '/tmp/h1/a9.txt')):
    p = l.split()
    if p[0] == 'N': i, par, e, t, n, c, w, m1, m2 = int(p[1]), int(p[2]), int(p[3], 16), *map(int, p[4:10]); N[i] = [par, e, t, n, c, w, m1, m2]; kids[par].append(i) if i else None
    else: tbs.append((int(p[1], 16), int(p[2], 16), int(p[3]), int(p[4])))
K = 1000 * pics
order = sorted(N); incl = {i: N[i][4] for i in order}
for i in reversed(order):
    if i: incl[N[i][0]] += incl[i]
def shown(sel): return name(N[sel][1]) if sel else '(top)'
args = sys.argv[1:]; top = 60
if args and args[0] == '-n': top = int(args[1]); args = args[2:]
mode = args[0] if args else 'self'; rx = re.compile(args[1]) if len(args) > 1 else None
tot = sum(v[4] for v in N.values()); print(f'{pics} pictures, {tot / K:.0f} thousand cycles each = {tot / K / 444:.1f} ms, {sum(v[3] for v in N.values()) / K:.0f} thousand instructions, waiting for memory {sum(v[5] for v in N.values()) / K:.0f}')
if mode == 'self':
    c = collections.defaultdict(lambda: [0] * 6)
    for i, v in N.items():
        for k in range(6): c[shown(i)][k] += v[2 + k]
    print('  kcycles  waiting    calls   miss1   miss2')
    for k, v in sorted(c.items(), key=lambda x: -x[1][2])[:top]: print(f'{v[2] / K:9.1f}{v[3] / K:9.1f}{v[0] / pics:9.1f}{v[4] / pics:8.0f}{v[5] / pics:8.0f}  {k[:150]}')
elif mode == 'incl':
    c = collections.Counter(); t = collections.Counter()
    stack = [(0, frozenset())]
    while stack:
        i, seen = stack.pop(); k = shown(i)
        t[k] += N[i][2]
        if k not in seen: c[k] += incl[i]; seen = seen | {k}
        stack += [(j, seen) for j in kids[i]]
    for k, v in c.most_common(top): print(f'{v / K:9.1f}{t[k] / pics:9.1f}  {k[:150]}')
elif mode in ('tree', 'callers'):
    d = collections.Counter(); t = collections.Counter(); whole = [0, 0]
    for i in N:
        if i and rx.search(shown(i)):
            whole[0] += incl[i]; whole[1] += N[i][2]
            if mode == 'tree':
                d['(itself)'] += N[i][4]
                for j in kids[i]: d[shown(j)] += incl[j]; t[shown(j)] += N[j][2]
            else: d[shown(N[i][0])] += incl[i]; t[shown(N[i][0])] += N[i][2]
    print(f'{whole[0] / K:9.1f}{whole[1] / pics:9.1f}  all of it')
    for k, v in d.most_common(top): print(f'{v / K:9.1f}{t[k] / pics:9.1f}  {k[:150]}')
elif mode == 'hot':                                                   # the busiest pieces of code inside a function
    c = collections.Counter(); t = collections.Counter()
    for a, e, n, s in tbs:
        if rx.search(name(a, False)): c[a, e] += s; t[a, e] += n
    for (a, e), v in c.most_common(top): print(f'{v / K:9.1f}{t[a, e] / pics:9.1f}  {a:x}..{e:x} {name(a)}')
