#!/usr/bin/env python3
"""cost.py LOG SHADERS: adds up the COST lines of the bench (BH_COST=PICTURE) by shader; SHADERS: folder with the .fsh files of the player's APK."""
import re, sys, glob, os, collections
names = {}
for f in glob.glob(sys.argv[2] + '/*.fsh'):
    h = 0
    for c in open(f, 'rb').read(): h = (h * 31 + c) & 0xffffffff
    names[h] = os.path.basename(f)[:-4]
A = collections.OrderedDict(); order = []
for l in open(sys.argv[1], errors='replace'):
    m = re.search(r'COST (\d+) us, (\d+) corners, program (\d+) (\w+), blend (\d) (\S+) (\S+), depth (\d) (\S+) write (\d), fbo (\d+), (\w+)', l)
    if not m: continue
    us, n, prog, h, b, s, d, z, zf, zw, fbo, mem = m.groups()
    k = (names.get(int(h, 16), 'program ' + prog), 'blend ' + s + ',' + d if b == '1' else 'solid', 'z' + z + zf[-1] + ('w' if zw == '1' else ''))
    e = A.setdefault(k, [0, 0, 0]); e[0] += int(us); e[1] += 1; e[2] += int(n)
    if order and order[-1][0] == k[0]: order[-1][1] += 1; order[-1][2] += int(us)
    else: order.append([k[0], 1, int(us)])
all_ = sum(e[0] for e in A.values()) or 1
for k, e in sorted(A.items(), key=lambda q: -q[1][0]): print('%5.1f%% %7d us %4d draws %7d corners  %-32s %-22s %s' % (100 * e[0] / all_, *e, *k))
print('in order:', ' '.join('%s*%d(%d)' % tuple(o) for o in order))
