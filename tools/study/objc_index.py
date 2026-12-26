#!/usr/bin/env python3
"""objc_index.py LIBRARY OUTPUT_FOLDER: makes objc.json (every Objective-C method and its address) and supers.json (every class and
the class it comes from) out of the player's own copy of the game. The study tools and the profiler need them."""
import json, struct, sys
d = open(sys.argv[1], 'rb').read(); out = sys.argv[2]
shoff = struct.unpack_from('<I', d, 32)[0]; es, n, sx = struct.unpack_from('<HHH', d, 46)
secs = [struct.unpack_from('<10I', d, shoff + i * es) for i in range(n)]
phoff = struct.unpack_from('<I', d, 28)[0]; pes, pn = struct.unpack_from('<HH', d, 42)
segs = [struct.unpack_from('<8I', d, phoff + i * pes) for i in range(pn)]; segs = [(p[2], p[1], p[4]) for p in segs if p[0] == 1]
def off(v):
    for a, o, l in segs:
        if a <= v < a + l: return o + v - a
def u32(v): o = off(v); return struct.unpack_from('<I', d, o)[0] if o is not None else 0
def cstr(v): o = off(v); return d[o:d.index(b'\0', o)].decode('latin1') if o is not None else ''
syms, rel, byname = [], {}, {}
for s in secs:
    if s[1] == 11:                                              # .dynsym
        strs = secs[s[6]][4]
        for i in range(s[5] // 16):
            nm, val, size, info, oth, shn = struct.unpack_from('<IIIBBH', d, s[4] + 16 * i)
            name = d[strs + nm:d.index(b'\0', strs + nm)].decode('latin1'); syms.append((name, val, shn)); byname[name] = val if shn else 0
for s in secs:
    if s[1] == 9:                                               # .rel.*
        for i in range(s[5] // 8):
            o, info = struct.unpack_from('<II', d, s[4] + 8 * i); rel[o] = syms[info >> 8] if info >> 8 and info >> 8 < len(syms) else None
def ptr(v):
    r = rel.get(v); return (r[1] + u32(v) if r[2] else 0) if r else u32(v)
def symbol(v): r = rel.get(v); return r[0] if r else ''
methods, supers = {}, {}
def add(lst, sign, cls):
    if not lst: return
    size, count = u32(lst) & ~3, u32(lst + 4)
    if size != 12 or count > 5000: return
    for i in range(count):
        m = lst + 8 + 12 * i; methods.setdefault('%s[%s %s]' % (sign, cls, cstr(ptr(m))), ptr(m + 8))
P = 'OBJC_CLASS_$_'; name_at = {v: k[len(P):] for k, v, s in syms if s and k.startswith(P)}
for name, cls, shn in syms:
    if not shn or not name.startswith(P): continue
    name = name[len(P):]; sup = symbol(cls + 4)
    supers[name] = sup[len(P):] if sup.startswith(P) else name_at.get(ptr(cls + 4)) or None
    add(ptr((ptr(cls + 16) & ~3) + 20), '-', name); meta = ptr(cls); add(ptr((ptr(meta + 16) & ~3) + 20), '+', name)
json.dump(methods, open(out + '/objc.json', 'w')); json.dump(supers, open(out + '/supers.json', 'w'))
print(len(methods), 'methods,', len(supers), 'classes')
