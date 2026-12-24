# ivars.py CLASS... : instance variables (name, type, offset) of the game's classes, read from the class's ivar list
import sys,struct,subprocess
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
P=HOME+'/blockheads/apk/lib/armeabi-v7a/libApplication.so'; d=open(P,'rb').read()
RE=HOME+'/vitasdk/bin/arm-vita-eabi-readelf'; segs=[]
for l in subprocess.run([RE,'-lW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if p[:1]==['LOAD']: segs.append((int(p[2],16),int(p[1],16),int(p[4],16)))
def off(v):
    for a,o,n in segs:
        if a<=v<a+n: return o+v-a
def w(v):
    o=off(v); return struct.unpack_from('<I',d,o)[0] if o is not None and o+4<=len(d) else 0
def cs(v):
    o=off(v)
    if o is None: return None
    t=d[o:d.find(b'\0',o)]
    return t.decode() if len(t)<200 and all(31<c<127 for c in t) else None
syms={}
for l in subprocess.run([RE,'-Ws','--dyn-syms',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>7 and 'OBJC' in p[7]: syms[p[7]]=int(p[1],16)
print(len(syms),'objc symbols', list(syms)[:3],file=sys.stderr)
G=0x105faf4
# without symbols: find class_ro by name pointer
for c in sys.argv[1:]:
    b=b'\0'+c.encode()+b'\0'; i=d.find(b); names=[]
    while i!=-1:
        for a,o,n in segs:
            if o<=i+1<o+n: names.append(a+i+1-o)
        i=d.find(b,i+1)
    for a,o,n in segs:
        for k in range(o,min(o+n,len(d))-40,4):
            if struct.unpack_from('<I',d,k)[0] in names:
                ro=a+k-o-16; iv=w(ro+28); size=w(ro+8)
                if off(iv) is None or w(iv)!=20 or w(iv+4)>600 or size>100000: continue
                print('##',c,'ro',hex(ro),'size',size)
                for j in range(w(iv+4)):
                    e=iv+8+j*20; op=w(e); print('  ',w(op),cs(w(e+4)),cs(w(e+8)),'got-rel',hex((op-G)&0xffffffff))
