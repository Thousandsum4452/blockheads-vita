# ann.py START END : disassembly of libApplication with fields, selectors and floats named; stack shuffling left out
import sys,struct,subprocess
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
from capstone import *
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
    return t.decode() if 0<len(t)<160 and all(31<c<127 for c in t) else None
sy={}
for l in subprocess.run([RE,'-Ws','--dyn-syms',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>7 and p[0]!='Num:' and p[6]!='UND': sy[int(p[1],16)]=p[7]
got={}
for l in subprocess.run([RE,'-rW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>=5 and p[0][0]=='0': got[int(p[0],16)]=p[4]
G=0x105faf4
dem={}
import json,re
O={v:k for k,v in json.load(open(HOME+'/blockheads/objc.json')).items() if isinstance(v,int)}
def callee(a):
    if a in O: return O[a]
    if a in sy: return sy[a]
    r=subprocess.run(['python3',HOME+'/tools/bhdis.py','libApplication.so',hex(a-4),hex(a)],capture_output=True,text=True).stdout
    return ''
md=Cs(CS_ARCH_ARM,CS_MODE_ARM); md.skipdata=True
full='-f' in sys.argv; a=[x for x in sys.argv[1:] if x!='-f']
s,e=int(a[0],16),int(a[1],16)
raw=subprocess.run(['python3',HOME+'/tools/bhdis.py','libApplication.so',a[0],a[1]],capture_output=True,text=True).stdout.splitlines()
for l in raw:
    m=re.match(r'(0x\w+) (.*)',l)
    if not m: print(l); continue
    at=int(m[1],16); t=m[2].strip()
    lit=re.search(r'\[pc, #(-?0x\w+|-?\d+)\]',t)
    if lit:
        v=w(at+8+int(lit[1],0))
        if t.startswith('v'): 
            t+='   ; %g'%struct.unpack('<f',struct.pack('<I',v))[0]
        else:
            g=(G+v)&0xffffffff; n=sy.get(w(g)) or got.get(g) or sy.get(g); st=cs(w(g)) or cs(g)
            t=t.split(' =')[0]+'   ; '+(n or (st and '"'+st+'"') or hex(v))
    elif not full and re.match(r'(str|ldr)\s+\w+, \[(sp|r1|r0|r3|ip|lr), #',t) and not full: 
        if 'sp' in t or re.match(r'str',t): continue
    print(m[1][2:],t)
