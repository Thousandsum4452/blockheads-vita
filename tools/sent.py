#!/usr/bin/env python3
"""sent.py OUTPUT [draws]: adds up what BH_SENT=PICTURE listed: which method of the game sent how much geometry, in how many draws. With "draws":
by the number of draws. The nearest three callers, the drawing one first."""
import bisect, collections, json, re, sys
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
J = sorted((v & ~1, k) for k, v in json.load(open(HOME+'/blockheads/objc.json')).items() if isinstance(v, int))
def name(m, a):
    if not m.startswith('Applicat') and not m.startswith('libAppli'): return f'{m}+{a:#x}'
    i = bisect.bisect(J, (a, '~')) - 1
    return re.sub(r':.*', '', J[i][1]).rstrip(']') + f'+{a - J[i][0]:#x}' if i >= 0 else hex(a)
kb = collections.Counter(); n = collections.Counter(); draws = collections.Counter(); corners = collections.Counter()
for l in open(sys.argv[1], errors='replace'):
    w = re.match(r'SENT +(\d+) (\w+)', l); d = re.match(r'DRAW (\d+)', l)
    if not w and not d: continue
    who = ' < '.join(name(m, int(a, 16)) for m, a in re.findall(r'< (\S+)\+0x([0-9a-f]+)', l)[:3])
    if w: kb[who] += int(w[1]); n[who] += 1
    else: draws[who] += 1; corners[who] += int(d[1])
print(f'{sum(kb.values()) / 1024:.0f} KB in {sum(n.values())} pieces, {sum(draws.values())} draws')
for who, v in (draws if 'draws' in sys.argv else kb).most_common(60): print(f'{kb[who] / 1024:8.1f} KB {n[who]:4d} pieces {draws[who]:4d} draws {corners[who]:7d} corners  {who[:300]}')
