"""Give a saved world another name, ID and starting view (same lengths, so the database stays valid)."""
import os, shutil, sys
src, out, new_id, new_name, x, y = sys.argv[1:7]
old_id = os.path.basename(src.rstrip("/"))
assert len(new_id) == len(old_id)
dst = os.path.join(out, new_id)
os.makedirs(out, exist_ok=True)
shutil.copytree(src, dst)
p = os.path.join(dst, "world_db", "data.mdb")
d = open(p, "rb").read(); n = len(d)
def number(text, value):
    s = "%.12f" % float(value)
    return (s + "0" * 40)[:len(text)]
import re
names = set(re.findall(rb"<key>worldName</key>\s*<string>([^<]*)</string>", d))
for name in names:
    assert len(name) == len(new_name), (name, new_name)
    d = d.replace(b"<string>" + name + b"</string>", b"<string>" + new_name.encode() + b"</string>")
d = d.replace(old_id.encode(), new_id.encode())
def view(m):
    return m.group(1) + number(m.group(2), x).encode() + m.group(3) + number(m.group(4), y).encode() + m.group(5)
d, k = re.subn(rb"(<key>translation</key>\s*<array>\s*<real>)([^<]*)(</real>\s*<real>)([^<]*)(</real>)", view, d)
assert len(d) == n and k
open(p, "wb").write(d)
print("names", names, "views", k, "size", n)
