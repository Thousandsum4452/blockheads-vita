# commits.py DATA [LABEL]: the databases on the card against what they were in memory after each save (tests/kill.sh)
import sys, os, glob, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mdb32 import DB
def content(path):
    d = DB(path); o = {}
    for k, r in d.dbs():
        if isinstance(r, bytes): o[k] = hashlib.md5(r).digest(); continue
        for kk, v, f in d.walk(r[7]): o[k, kk] = hashlib.md5(v).digest()
    return o, d.txn
data = sys.argv[1]; label = sys.argv[2] if len(sys.argv) > 2 else ''
def number(path):                              # path_inode() in libc_fs.c: the name a file has in the copies
    h = 2166136261
    for b in path.encode(): h = (h ^ b) * 16777619 & 0xffffffff
    return h | 1
def copies(path):
    kept = {}
    for p in glob.glob(data + '/commits/commit-%08x-*.mdb' % number(path)):
        c, t = content(p); kept.setdefault(t, []).append(c)
    return kept
bad = 0; said = []; many = 0
for p in glob.glob(data + '/app/files/Library/Application Support/saves/*/world_db/data.mdb') + glob.glob(data + '/app/files/Library/Application Support/game_db/data.mdb'):
    try: c, t = content(p)
    except Exception as x: print('BROKEN', p[-60:], x); bad += 1; continue
    kept = copies(p); many = max(many, len(kept))
    if not kept: continue                        # not open in this run
    if t not in kept: said.append('save %d (%d keys): before the first' % (t, len(c)) if kept and t < min(kept) else 'save %d: newer than %d, not kept' % (t, max(kept))); continue
    ok = any(c == k for k in kept[t])
    said.append('save %d of %d (%d keys): %s' % (t, max(kept), len(c), 'the same as in memory' if ok else 'DIFFERENT'))
    if not ok:
        bad += 1; k = max(kept[t], key=lambda q: sum(q.get(a) == c[a] for a in c))
        print('  different keys:', [a for a in set(c) | set(k) if c.get(a) != k.get(a)][:6])
print('stopped after %s s; %d saves kept; %s' % (label, many, '; '.join(said)))
sys.exit(bad != 0)
