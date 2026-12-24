# prof_tree.py [N] [REGEX]: which functions the drawing thread's time belongs to, with everything they call (from BH_PROF);
# with REGEX: only the notes that pass through a function of that name, and what is called there directly
import re, sys, json, bisect, collections
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
# BH_FROM, BH_TO: only between these milliseconds of the log
import os
since, until = int(os.environ.get('BH_FROM', 0)), int(os.environ.get('BH_TO', 10**9))
top = int(sys.argv[1]) if len(sys.argv) > 1 else 60
want = re.compile(sys.argv[2]) if len(sys.argv) > 2 else None
M = json.load(open(HOME+'/blockheads/objc.json')); A = sorted((v, k) for k, v in M.items())
def name(t):
    m = re.match(r'libApplication.so\+(0x[0-9a-f]+)', t)
    if m:
        x = int(m.group(1), 16); i = bisect.bisect(A, (x, '~')) - 1
        if i >= 0 and (x - A[i][0] < 0x9000 or A[i][1].startswith("-[World render") or A[i][1].startswith("-[GameView render") or A[i][1].startswith("-[DynamicWorld update")): return A[i][1]
        return 'App ' + t.split('(')[-1].rstrip(')') if '(' in t else 'App'
    return t.split('+')[0]
n = 0; c = collections.Counter(); d = collections.Counter()
for l in open('/tmp/bh-stacks.txt'):
    l = l.split(); t = int(l[0])
    if not since <= t <= until: continue
    f = [name(t) for t in l[1:]]
    n += 1
    if want:
        k = [i for i, x in enumerate(f) if want.search(x)]
        if not k: continue
        d[f[k[0] - 1] if k[0] else '(itself)'] += 1; f = f[:k[0] + 1]
    for x in set(f): c[x] += 1
print(n, 'notes')
for k, v in c.most_common(top): print('%5.1f%% %s' % (100 * v / n, k))
if want:
    print('directly called:')
    for k, v in d.most_common(25): print('  %5.1f%% %s' % (100 * v / n, k))
