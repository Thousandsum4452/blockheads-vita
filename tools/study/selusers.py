# selusers.py SELECTOR... : methods of the game that send each message
import sys,json,bisect,struct,subprocess
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
from collections import defaultdict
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
G=0x105faf4; objc=json.load(open(HOME+'/blockheads/objc.json')); inv=sorted((v,k) for k,v in objc.items() if isinstance(v,int)); keys=[v for v,_ in inv]
want={s.encode():s for s in sys.argv[1:]}; strs={}
for s in want:
    i=d.find(b'\0'+s+b'\0')
    while i!=-1:
        for a,o,n in segs:
            if o<=i+1<o+n: strs[a+i+1-o]=want[s]
        i=d.find(b'\0'+s+b'\0',i+1)
a0,o0,n0=segs[0]; out=defaultdict(dict)
end=keys[-1]+0x4000
for i in range(o0+keys[0]-a0-keys[0]%4,min(o0+n0,o0+end-a0)-3,4):
    lit=struct.unpack_from('<i',d,i)[0]
    if -0x1000000<lit<0x400000 and lit:
        v=(G+lit)&0xffffffff; s=strs.get(w(v)) or strs.get(v)
        if s:
            a=i-o0+a0; k=inv[bisect.bisect_right(keys,a)-1][1]; out[s][k]=out[s].get(k,0)+1
for s in sys.argv[1:]: print('**',s,'<-',', '.join(out[s])[:1500])
