# Reads a database of the game (LMDB as 32-bit programs write it).
import struct,sys,re,collections
P=4096
class DB:
    def __init__(s,path):
        s.d=open(path,'rb').read()
        m=[]
        for i in (0,1):
            o=i*P+12
            magic,ver,addr,mapsize=struct.unpack_from('<IIII',s.d,o)
            # MDB_db: pad u32, flags u16, depth u16, branch,leaf,overflow,entries,root (5 x u32)
            free=struct.unpack_from('<IHHIIIII',s.d,o+16); main=struct.unpack_from('<IHHIIIII',s.d,o+16+28)
            last,txn=struct.unpack_from('<II',s.d,o+16+56)
            m.append((txn,main,last,magic))
        s.metas=m; s.txn,s.main,s.last,_=max(m)
    def walk(s,root):
        if root==0xffffffff: return
        o=root*P; flags,lower,upper=struct.unpack_from('<HHH',s.d,o+6)
        n=(lower-12)//2
        for i in range(n):
            at=o+struct.unpack_from('<H',s.d,o+12+2*i)[0]
            lo,hi,fl,ks=struct.unpack_from('<HHHH',s.d,at)
            if flags&1: yield from s.walk(lo|hi<<16)
            else:
                k=s.d[at+8:at+8+ks]; size=lo|hi<<16
                if fl&1:
                    pg=struct.unpack_from('<I',s.d,at+8+ks)[0]; v=s.d[pg*P+12:pg*P+12+size]
                else: v=s.d[at+8+ks:at+8+ks+size]
                yield k,v,fl
    def dbs(s):
        for k,v,f in s.walk(s.main[7]):
            if f&2: yield k,struct.unpack_from('<IHHIIIII',v)
            else: yield k,v
if __name__=='__main__':
    for path in sys.argv[1:]:
        try: d=DB(path)
        except Exception as x: print(path[-90:],x); continue
        print('...'+path[-95:],'txn',[m[0] for m in d.metas],len(d.d)>>10,'KB')
        for k,r in d.dbs():
            if isinstance(r,bytes): print('  key',k[:40],len(r)); continue
            c=collections.Counter(); b=collections.Counter(); lit=collections.Counter()
            for kk,v,f in d.walk(r[7]):
                g=re.sub(r'-?\d+_-?\d+','X_Y',kk.decode('latin1').rstrip('\0')); c[g]+=1; b[g]+=len(v)
                if k.startswith(b'light'): lit[g]+=sum(1 for q in v if q)
            print('  ',k,[(g,c[g],b[g]>>10,lit[g]) for g,_ in c.most_common(7)])
