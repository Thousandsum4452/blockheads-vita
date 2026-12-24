# prof.py [M|o] [N]: the busiest functions of the last profile (M: drawing thread, o: other threads), with method names
import re, sys, json, bisect, collections, subprocess, os
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
which = sys.argv[1] if len(sys.argv) > 1 else 'M'; top = int(sys.argv[2]) if len(sys.argv) > 2 else 40
M = json.load(open(HOME+'/blockheads/objc.json')); A = sorted((v, k) for k, v in M.items())
syms = {}
def load(lib):
    s = []
    for l in subprocess.run([HOME+'/vitasdk/bin/arm-vita-eabi-readelf', '-Ws', '--dyn-syms', HOME+'/blockheads/apk/lib/armeabi-v7a/' + lib], capture_output=True, text=True).stdout.splitlines():
        p = l.split()
        if len(p) > 7 and p[3] == 'FUNC' and p[6] != 'UND': s.append((int(p[1], 16), int(p[2], 0), p[7]))
    if lib == 'libApplication.so': s += [(v, 0, k) for v, k in A]
    return sorted(set(s))
def name(t):
    m = re.match(r'(lib\w+\.so)\+(0x[0-9a-f]+)', t)
    if not m: return t
    lib, x = m.group(1), int(m.group(2), 16)
    if lib not in syms: syms[lib] = load(lib)
    s = syms[lib]; i = bisect.bisect(s, (x, 1 << 30, '~')) - 1
    if i < 0: return lib
    a, n, k = s[i]
    if n and x >= a + n: return '%s:%#x (after %s)' % (lib, x & ~0xff, k)
    return '%s %s' % (lib[3:-3], k)
c = collections.Counter(); by = collections.defaultdict(collections.Counter); libs = collections.Counter(); n = 0
for l in open('/tmp/bh-prof.txt'):
    t, l = l.split(' ', 1)
    if not int(os.environ.get('BH_FROM', 0)) <= int(t) <= int(os.environ.get('BH_TO', 10**9)): continue
    if l[0] != which: continue
    n += 1; a, b = l[2:].rstrip().split(' < ', 1); k = name(a); c[k] += 1; by[k][name(b)] += 1; libs[a.split('+')[0]] += 1
print(n, 'notes;', ', '.join('%s %.0f%%' % (k, 100 * v / n) for k, v in libs.most_common(8)))
for k, v in c.most_common(top): print('%5.1f%%  %-70s %s' % (100 * v / n, k[:70], '; '.join('%s %d%%' % (q[:45], 100 * w / v) for q, w in by[k].most_common(2))))
