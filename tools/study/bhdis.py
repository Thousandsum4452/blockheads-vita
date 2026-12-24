# dis.py LIB START [END]: ARM disassembly with symbol names (exports, PLT) for blockheads libs
import sys,struct,subprocess,re
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
from capstone import *
lib,start=sys.argv[1],int(sys.argv[2],16)
P=HOME+'/blockheads/apk/lib/armeabi-v7a/'+lib
d=open(P,'rb').read(); RE=HOME+'/vitasdk/bin/arm-vita-eabi-readelf'
sy={};end=0
for l in subprocess.run([RE,'-Ws','--dyn-syms',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>=8 and p[0].endswith(':') and p[0]!='Num:' and p[6]!='UND' and p[3]=='FUNC':
        a=int(p[1],16); sy[a]=p[7]
        if a==start: end=start+int(p[2],0)
got={}
for l in subprocess.run([RE,'-rW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>=5 and p[2] in('R_ARM_JUMP_SLOT','R_ARM_GLOB_DAT','R_ARM_ABS32'): got[int(p[0],16)]=p[4]
segs=[]
for l in subprocess.run([RE,'-lW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if p[:1]==['LOAD']: segs.append((int(p[2],16),int(p[1],16),int(p[4],16)))
def off(v):
    for a,o,n in segs:
        if a<=v<a+n: return o+v-a
def w(v):
    o=off(v); return struct.unpack_from('<I',d,o)[0] if o is not None and o+4<=len(d) else None
def plt(a):
    try:
        x,y,z=w(a),w(a+4),w(a+8)
        if (x&0xfffff000)!=0xe28fc000: return None
        rot=lambda i:((i&255)>>(2*((i>>8)&15))|(i&255)<<(32-2*((i>>8)&15)))&0xffffffff
        g=a+8+rot(x&0xfff)+rot(y&0xfff)+(z&0xfff); return got.get(g)
    except Exception: return None
def s(v):
    o=off(v)
    if o is None: return None
    e=d.find(b'\0',o); t=d[o:e]
    return t.decode() if 2<len(t)<200 and all(31<c<127 for c in t) else None
if len(sys.argv)>3: end=int(sys.argv[3],16)
md=Cs(CS_ARCH_ARM,CS_MODE_ARM); md.skipdata=True
lit={}
for x in md.disasm(d[off(start):off(start)+end-start],start):
    n=''
    if x.mnemonic in('bl','b','blx') and x.op_str.startswith('#'):
        t=int(x.op_str[1:],16); n=sy.get(t) or plt(t) or ''
        if n: n='<'+n+'>'
    m=re.match(r'(\w+), \[pc(?:, #(-?0x[0-9a-f]+|-?\d+))?\]$',x.op_str)
    if x.mnemonic=='ldr' and m:
        lit[m[1]]=w(x.address+8+int(m[2] or '0',0)); n='='+hex(lit[m[1]] or 0)
    m=re.match(r'(\w+), pc, (\w+)$',x.op_str)
    if x.mnemonic=='add' and m and m[2] in lit:
        v=(x.address+8+(lit[m[2]] or 0))&0xffffffff; n='-> %#x %s %s'%(v,sy.get(v,''),repr(s(v)) if s(v) else ''); lit[m[1]]=v
    m=re.match(r'(\w+), \[pc, (\w+)\]$',x.op_str)
    if x.mnemonic=='ldr' and m and m[2] in lit: 
        v=(x.address+8+(lit[m[2]] or 0))&0xffffffff; n='-> *%#x %s'%(v,got.get(v,''))
    print('%#x %s %s  %s'%(x.address,x.mnemonic,x.op_str,n))
