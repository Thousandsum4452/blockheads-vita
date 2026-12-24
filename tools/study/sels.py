# sels.py LIB START END: messages and calls a piece of Apportable code makes, in order (selector references are GOT-relative)
import sys,subprocess,struct,re
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
sys.argv=[sys.argv[0]]+sys.argv[1:]
lib,s0,e0=sys.argv[1],int(sys.argv[2],16),int(sys.argv[3],16)
from capstone import *
P=HOME+'/blockheads/apk/lib/armeabi-v7a/'+lib; d=open(P,'rb').read(); RE=HOME+'/vitasdk/bin/arm-vita-eabi-readelf'
segs=[]
for l in subprocess.run([RE,'-lW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if p[:1]==['LOAD']: segs.append((int(p[2],16),int(p[1],16),int(p[4],16)))
def off(v):
    for a,o,n in segs:
        if a<=v<a+n: return o+v-a
def w(v):
    o=off(v); return struct.unpack_from('<I',d,o)[0] if o is not None else 0
def cs(v):
    o=off(v)
    if o is None: return ''
    t=d[o:d.find(b'\0',o)]; return t.decode() if 0<len(t)<120 and all(31<c<127 for c in t) else ''
G=0x105faf4 if 'Application' in lib else 0
for l in subprocess.run([RE,'-Ws',P],capture_output=True,text=True).stdout.splitlines():
    if '_GLOBAL_OFFSET_TABLE_' in l: G=int(l.split()[1],16)
md=Cs(CS_ARCH_ARM,CS_MODE_ARM); md.skipdata=True
for a in range(s0,e0,4):
    x=w(a)
    if (x&0x0f7f0000)==0x051f0000 and x>>28==0xe:   # ldr rN,[pc,#off]
        off_=x&0xfff; lit=w(a+8+(off_ if x&0x800000 else -off_))
        if G:
            v=(G+lit)&0xffffffff; t=cs(w(v)) or cs(v)
            if t: print(hex(a),repr(t))
