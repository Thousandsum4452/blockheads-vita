# callers.py LIB ADDR...: who calls (bl/b/plt-less) these addresses
import struct,sys,subprocess,bisect
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
lib=sys.argv[1]; T={int(x,16) for x in sys.argv[2:]}
P=HOME+'/blockheads/apk/lib/armeabi-v7a/'+lib; d=open(P,'rb').read()
RE=HOME+'/vitasdk/bin/arm-vita-eabi-readelf'
F=[]
for l in subprocess.run([RE,'-Ws','--dyn-syms',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>7 and p[3]=='FUNC' and p[6]!='UND': F.append((int(p[1],16),p[7]))
F=sorted(set(F)); A=[a for a,_ in F]
for l in subprocess.run([RE,'-lW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if p[:1]==['LOAD'] and 'E' in p[6:-1]:
        o,v,n=int(p[1],16),int(p[2],16),int(p[4],16)
        for i in range(0,n-3,4):
            w=struct.unpack_from('<I',d,o+i)[0]
            if (w>>25)&7==5 and w>>28<15:
                k=w&0xffffff; k-= (1<<24) if k&0x800000 else 0
                t=v+i+8+k*4
                if t in T:
                    j=bisect.bisect(A,v+i)-1; print(hex(t),'<-',hex(v+i),F[j][1]+'+%#x'%(v+i-F[j][0]))
