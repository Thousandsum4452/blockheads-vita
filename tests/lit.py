# lit.py WORLD_DB LIT.TXT: are the explored squares that were in memory also on the card? (BH_LIT=50 writes data/lit.txt)
import sys, zlib, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mdb32 import DB
def lit(path):
    d = DB(path); o = {}
    for k, r in d.dbs():
        if not k.startswith(b'blocks'): continue
        for kk, v, f in d.walk(r[7]):
            b = zlib.decompress(v, 47)
            o[tuple(int(q) for q in kk.decode().rstrip('\0').split('_'))] = sum(1 for i in range(1024) if b[i * 64 + 6])
    return o, d.txn
if __name__ == '__main__':
    a, t = lit(sys.argv[1])
    print('on the card: save %d, %d pieces, %d squares explored' % (t, len(a), sum(a.values())))
    if len(sys.argv) > 2:
        m = {(int(x), int(y)): int(n) for x, y, n in (l.split() for l in open(sys.argv[2]))}
        bad = [(k, m[k], a.get(k)) for k in m if m[k] != a.get(k, 0)]
        print('in memory: %d pieces, %d squares explored; different: %d' % (len(m), sum(m.values()), len(bad)))
        for b in bad: print('  piece %s: %d in memory, %s on the card' % b)
