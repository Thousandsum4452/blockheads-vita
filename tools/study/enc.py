# enc.py 'REGEX' : type encodings and addresses of the game's methods
import json,struct,re,sys,subprocess
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
P=HOME+'/blockheads/apk/lib/armeabi-v7a/libApplication.so'; d=open(P,'rb').read()
RE=HOME+'/vitasdk/bin/arm-vita-eabi-readelf'; segs=[]
for l in subprocess.run([RE,'-lW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if p[:1]==['LOAD']: segs.append((int(p[2],16),int(p[1],16),int(p[4],16)))
def off(v):
    for a,o,n in segs:
        if a<=v<a+n: return o+v-a
def cs(v):
    o=off(v)
    return None if o is None else d[o:d.find(b'\0',o)].decode('latin1')
J=json.load(open(HOME+'/blockheads/objc.json'))
for k in sorted(J):
    if not re.search(sys.argv[1],k): continue
    i=d.find(struct.pack('<I',J[k]))
    while i!=-1:
        s,t,_=struct.unpack_from('<III',d,i-8); n=cs(s) if off(s) else None
        if n and n==re.sub(r'^[-+]\[\w+ |\]$','',k): print(k,hex(J[k]),re.sub(r'\{([^=}]*)=[^}]*\}',r'{\1}',cs(t))[:200])
        i=d.find(struct.pack('<I',J[k]),i+1)
