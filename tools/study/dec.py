# dec.py '-[Class selector]' | START END : the game's unoptimised code as rough C. Follows registers and stack slots by symbols.
import sys,struct,subprocess,json,re,bisect
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
from capstone import *
from capstone.arm import *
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
    return t.decode() if 0<len(t)<200 and all(31<c<127 for c in t) else None
sy={}
for l in subprocess.run([RE,'-Ws','--dyn-syms',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>7 and p[0]!='Num:' and p[6]!='UND': sy[int(p[1],16)]=p[7]
got={}
for l in subprocess.run([RE,'-rW',P],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)>=5 and p[0][0]=='0': got[int(p[0],16)]=p[4]
G=0x105faf4
J=json.load(open(HOME+'/blockheads/objc.json')); O={v:k for k,v in J.items() if isinstance(v,int)}
starts=sorted(set(list(O)+[a for a,n in sy.items()]))
def func_end(a):
    i=bisect.bisect_right(starts,a); return starts[i]
if sys.argv[1][0] in '-+':
    A=[v for k,v in J.items() if k==sys.argv[1]] or [v for k,v in J.items() if k.startswith(sys.argv[1])]
    if not A: sys.exit('no such method')
    s=A[0]; e=func_end(s)
else: s=int(sys.argv[1],16); e=int(sys.argv[2],16) if len(sys.argv)>2 else func_end(s)
def dem(n):
    if not n: return n
    n=n.split('@')[0]
    m=re.match(r'_Z(\d+)(\w+)',n)
    return m[2][:int(m[1])] if m else n
md=Cs(CS_ARCH_ARM,CS_MODE_ARM); md.detail=True; md.skipdata=True
code=d[off(s):off(s)+(e-s)]
ins=[i for i in md.disasm(code,s)]
# block starts
lead={s}; tab=[]
for k,i in enumerate(ins):
    if i.id and i.group(CS_GRP_JUMP) and i.operands and i.operands[0].type==ARM_OP_IMM: lead.add(i.operands[0].imm); lead.add(i.address+4)
    if i.id==ARM_INS_ADD and i.operands[0].type==ARM_OP_REG and i.operands[0].reg==ARM_REG_PC:
        t=i.address+4                                    # add pc, r1, r2 : jump table follows
        for j in range(400):
            v=struct.unpack('<i',struct.pack('<I',w(t+4*j)))[0]; to=t+v
            if not(s<=to<e) or to%4: break
            if any(to<=t+4*q for q in range(j)) and to<t+4*j and to>=t: break
            lead.add(to); tab.append((i.address,j,to))
class E:                                                 # expression: text, kind, extra
    __slots__=('t','k','v')
    def __init__(x,t,k='x',v=None): x.t=t; x.k=k; x.v=v
def num(v): v&=0xffffffff; return E(str(v) if v<0x80000000 and v<4096 else (str(v-(1<<32)) if v>0xfffff000 else hex(v)),'n',v)
R=lambda r: md.reg_name(r)
slots={}   # name -> set of blocks reading
wrote={}   # name -> kinds and texts of what is stored
known={}   # name -> expression, for slots that always hold the same simple thing
def fl(v):
    f=struct.unpack('<f',struct.pack('<I',v))[0]; return '%gf'%f
out=[]
def run(emit,xread):
    regs={}; st={}; cur=s; sp0=0; frame={}
    if emit:
        for k,n in (('r0','self'),('r2','a1'),('r3','a2')): regs[k]=E(n)
    else:
        for k,n in (('r0','self'),('r2','a1'),('r3','a2')): regs[k]=E(n,'arg')
    def g(r):
        n=R(r); 
        if n in ('sp',): return E('sp','sp',0+regs.get('_sp',0))
        if n in ('fp','r11'): return regs.get('fp',E('fp','fp',0))
        if n=='pc': return E('pc','pc')
        return regs.get(n) or E(n)
    def put(r,x): regs[R(r)]=x
    def slot(b,o):
        if b.k in('sp','fp'): return '%s%+d'%(b.k,b.v+o)
        return None
    def sname(x): return 'v'+x.replace('sp+','').replace('fp-','_').replace('fp+','arg').replace('sp-','m')
    def paren(t): return t if re.fullmatch(r'[\w.\->&*\[\]@" :]+',t) else '('+t+')'
    def addr(m,i):                                       # memory operand -> (slot or None, expr text)
        b=g(m.base); o=m.disp
        if m.index:
            x=g(m.index)
            if b.k=='lit' and x.k=='G': return None,E(b.t,'got',b.v)
            if x.k=='lit' and b.k=='G': return None,E(x.t,'got',x.v)
            sh=' << %d'%i.operands[1].shift.value if i.operands[1].shift.type else ''
            return None,E('*(%s + %s%s%s)'%(paren(b.t),paren(x.t),sh,' + %d'%o if o else ''))
        q=slot(b,o)
        if q: return q,None
        if b.k=='got' and not o: # value of the symbol
            n=b.t
            if n.startswith('OBJC_IVAR'): return None,E(n.split('$_')[1],'ivar')
            return None,E(n if n[0] in '"@' else '*'+n,'x')
        if b.k=='lit+G' and not o:
            n=b.t
            return None,E(n if n[0] in '"@' else n.replace('OBJC_CLASS_$_',''),'sel' if n[0] in '"@' else 'x')
        if b.k=='field': 
            return None,E(b.t+('' if not o else '{+%d}'%o),'val')
        return None,E('*(%s%s)'%(b.t,' + %d'%o if o else '') if o else '*'+paren(b.t))
    def bl(k): 
        a=k
        return bisect.bisect_right(sorted(lead),a)-1
    order=sorted(lead); bi=0; last=None
    for i in ins:
        a=i.address
        if a in lead:
            if emit: out.append('%x:'%a)
            keep={k:v for k,v in regs.items() if k in('fp','_sp') or (a==s and k in('r0','r2','r3'))}; regs.clear(); regs.update(keep); st={}
            cur=a
        if not i.id: 
            continue
        m=i.mnemonic; o=i.operands
        cond='' if i.cc in (ARM_CC_AL,ARM_CC_INVALID) else i.cc
        try:
            base=re.sub(r'\.(w|n)$','',m)
            def ev(op):
                if op.type==ARM_OP_IMM: return num(op.imm)
                x=g(op.reg)
                if op.shift.type and op.shift.value:
                    x=E('(%s %s %d)'%(paren(x.t),{1:'>>s',2:'<<',3:'>>'}.get(op.shift.type,'sh'),op.shift.value))
                return x
            if i.id in(ARM_INS_PUSH,ARM_INS_VPUSH):
                if 'fp' not in regs: regs['_sp']=regs.get('_sp',0)
                continue
            if i.id in(ARM_INS_POP,ARM_INS_VPOP): continue
            if i.id==ARM_INS_SUB and R(o[0].reg)=='sp': continue
            if i.id==ARM_INS_BIC and R(o[0].reg)=='sp': continue
            if i.id==ARM_INS_ADD and R(o[0].reg) in('fp',) : regs['fp']=E('fp','fp',0); continue
            if i.id==ARM_INS_MOV and R(o[0].reg)=='sp': continue
            if i.id==ARM_INS_MOV and R(o[0].reg)=='fp': regs['fp']=E('fp','fp',0); continue
            if i.id in(ARM_INS_LDR,ARM_INS_LDRB,ARM_INS_LDRSB,ARM_INS_LDRH,ARM_INS_LDRSH,ARM_INS_VLDR,ARM_INS_LDRD):
                M=o[1].mem if o[1].type==ARM_OP_MEM else (o[2].mem if len(o)>2 and o[2].type==ARM_OP_MEM else None)
                if M is None: continue
                if R(M.base)=='pc' and not M.index:
                    v=w(a+8+M.disp)
                    if i.id==ARM_INS_VLDR:
                        if R(o[0].reg)[0]=='d': put(o[0].reg,E('%g'%struct.unpack('<d',struct.pack('<II',v,w(a+12+M.disp)))[0],'x'))
                        else: put(o[0].reg,E(fl(v),'x'))
                        continue
                    q=(G+v)&0xffffffff; n=sy.get(w(q)) or got.get(q) or sy.get(q); c=cs(w(q)) or cs(q)
                    if n=='__CFConstantStringClassReference' and cs(w(q+8)) is not None: n='@"'+cs(w(q+8))+'"'
                    if n and not(v<0x10000 and v>0 and not n): put(o[0].reg,E(n,'lit',v))
                    elif c: put(o[0].reg,E('"'+c+'"','lit',v))
                    else: put(o[0].reg,E(hex(v),'lit',v))
                    continue
                q,x=addr(M,i)
                if q:
                    slots.setdefault(q,set()).add(cur) if q not in st else None
                    x=st.get(q) or known.get(q) or E(sname(q))
                put(o[0].reg,x); continue
            if i.id in(ARM_INS_STR,ARM_INS_STRB,ARM_INS_STRH,ARM_INS_VSTR,ARM_INS_STRD):
                M=o[1].mem if o[1].type==ARM_OP_MEM else (o[2].mem if len(o)>2 and o[2].type==ARM_OP_MEM else None)
                x=g(o[0].reg)
                if M is None: continue
                q,y=addr(M,i)
                if q:
                    st[q]=x
                    if not emit: wrote.setdefault(q,[]).append((x.k,x.t))
                    if q in known: continue
                    if emit and q in xread and x.k not in('lit',) : out.append('    %s = %s'%(sname(q),x.t))
                elif emit: out.append('    %s = %s'%(y.t,x.t))
                continue
            if i.id in(ARM_INS_MOV,ARM_INS_MOVW,ARM_INS_VMOV,ARM_INS_UXTB,ARM_INS_UXTH,ARM_INS_SXTB,ARM_INS_SXTH) and len(o)==2:
                if o[1].type==ARM_OP_FP: x=E('%gf'%o[1].fp)
                else: x=ev(o[1])
                if cond: x=E('(%s ? %s : %s)'%(regs.get('_c',E('?')).t.replace('??',{ARM_CC_EQ:'==',ARM_CC_NE:'!=',ARM_CC_LT:'<',ARM_CC_LE:'<=',ARM_CC_GT:'>',ARM_CC_GE:'>=',ARM_CC_HI:'>u',ARM_CC_LO:'<u',ARM_CC_HS:'>=u',ARM_CC_LS:'<=u',ARM_CC_MI:'<',ARM_CC_PL:'>='}.get(cond,'?')),x.t,g(o[0].reg).t))
                put(o[0].reg,x); continue
            if i.id==ARM_INS_VMOV and len(o)==3:
                if R(o[0].reg)[0]=='d': put(o[0].reg,E(g(o[1].reg).t))
                else: put(o[0].reg,E(g(o[2].reg).t)); put(o[1].reg,E('hi('+g(o[2].reg).t+')'))
                continue
            if i.id==ARM_INS_MOVT:
                x=g(o[0].reg); v=(x.v if x.k=='n' else 0)&0xffff|(o[1].imm<<16)
                y=num(v); f=struct.unpack('<f',struct.pack('<I',v&0xffffffff))[0]
                if 0.001<abs(f)<1e6: y.t=fl(v)
                put(o[0].reg,y); continue
            if i.id==ARM_INS_MVN: put(o[0].reg,num(~o[1].imm) if o[1].type==ARM_OP_IMM else E('~'+g(o[1].reg).t)); continue
            if i.id==ARM_INS_ADD and len(o)>=2:
                x=g(o[1].reg) if o[1].type==ARM_OP_REG else num(o[1].imm); y=ev(o[2]) if len(o)>2 else ev(o[1])
                if len(o)==2: x=g(o[0].reg)
                if R(o[0].reg)=='pc': 
                    if emit: out.append('    switch by table')
                    continue
                if x.k=='pc' or y.k=='pc':
                    z=y if x.k=='pc' else x
                    put(o[0].reg,E('G','G') if z.k=='lit' and ((a+8+z.v)&0xffffffff)==G else E('pc+'+z.t,'tab')); continue
                if x.k=='G' and y.k=='lit' or y.k=='G' and x.k=='lit': z=x if x.k=='lit' else y; put(o[0].reg,E(z.t,'lit+G',z.v)); continue
                if x.k in('sp','fp') and y.k=='n': put(o[0].reg,E('&'+sname('%s%+d'%(x.k,x.v+y.v)) ,x.k,x.v+y.v)); continue
                if y.k=='ivar' or x.k=='ivar':
                    z,b=(y,x) if y.k=='ivar' else (x,y); put(o[0].reg,E(paren(b.t)+'->'+z.t.split('.')[1],'field')); continue
                put(o[0].reg,E('%s + %s'%(x.t,y.t))); continue
            if i.id==ARM_INS_SUB and len(o)>2:
                x=g(o[1].reg); y=ev(o[2])
                if x.k in('sp','fp') and y.k=='n': put(o[0].reg,E('&'+sname('%s%+d'%(x.k,x.v-y.v)),x.k,x.v-y.v)); continue
                put(o[0].reg,E('%s - %s'%(paren(x.t),paren(y.t)))); continue
            two={ARM_INS_AND:'&',ARM_INS_ORR:'|',ARM_INS_EOR:'^',ARM_INS_MUL:'*',ARM_INS_LSL:'<<',ARM_INS_LSR:'>>',ARM_INS_ASR:'>>s',ARM_INS_VADD:'+',ARM_INS_VSUB:'-',ARM_INS_VMUL:'*',ARM_INS_VDIV:'/',ARM_INS_BIC:'&~',ARM_INS_RSB:'rsb'}
            if i.id in two and len(o)>=3:
                x=g(o[1].reg); y=ev(o[2])
                put(o[0].reg,E('%s %s %s'%(paren(x.t),two[i.id],paren(y.t)) if i.id!=ARM_INS_RSB else '%s - %s'%(y.t,x.t))); continue
            if i.id in(ARM_INS_VCVT,): put(o[0].reg,E(('(int)' if '.s32.' in m else '(uint)' if '.u32.' in m else '')+paren(g(o[1].reg).t) if ('.s32.' in m or '.u32.' in m) else g(o[1].reg).t)); continue
            if i.id in(ARM_INS_VNEG,ARM_INS_VABS,ARM_INS_VSQRT): put(o[0].reg,E({ARM_INS_VNEG:'-',ARM_INS_VABS:'abs ',ARM_INS_VSQRT:'sqrt '}[i.id]+paren(g(o[1].reg).t))); continue
            if i.id in(ARM_INS_CMP,ARM_INS_CMN,ARM_INS_VCMP,ARM_INS_VCMPE,ARM_INS_TST):
                y=ev(o[1]) if o[1].type in(ARM_OP_IMM,ARM_OP_REG) else E('0')
                t={ARM_INS_TST:'&'}.get(i.id,'??')
                if i.id==ARM_INS_CMN: y=num(-y.v) if y.k=='n' else y
                regs['_c']=E('%s ?? %s'%(paren(g(o[0].reg).t),paren(y.t)) if t=='??' else '(%s & %s) ?? 0'%(g(o[0].reg).t,y.t)); continue
            if i.id==ARM_INS_VMRS: continue
            if i.id==ARM_INS_B:
                if emit:
                    t=o[0].imm
                    if cond: out.append('    if (%s) goto %x'%(regs.get('_c',E('? ?? ?')).t.replace('??',{ARM_CC_EQ:'==',ARM_CC_NE:'!=',ARM_CC_LT:'<',ARM_CC_LE:'<=',ARM_CC_GT:'>',ARM_CC_GE:'>=',ARM_CC_HI:'>u',ARM_CC_LO:'<u',ARM_CC_HS:'>=u',ARM_CC_LS:'<=u',ARM_CC_MI:'<',ARM_CC_PL:'>='}.get(cond,'?')),t))
                    elif t!=a+4: out.append('    goto %x'%t)
                continue
            if i.id in(ARM_INS_BL,ARM_INS_BLX,ARM_INS_BX):
                if i.id==ARM_INS_BX or (i.id==ARM_INS_BLX and R(o[0].reg)=='lr' and False): 
                    if emit: out.append('    return %s'%g(ARM_REG_R0).t)
                    continue
                if o[0].type==ARM_OP_IMM:
                    t=o[0].imm; f=O.get(t) or dem(sy.get(t)) or None
                    if f is None:                            # plt
                        x=[w(t+4*j) for j in range(4)]
                        n=None
                        try:
                            # add ip,pc,#..; add ip,ip,#..; ldr pc,[ip,#..]!
                            def im(v): r=(v>>8&15)*2; z=v&255; return ((z>>r)|(z<<(32-r)))&0xffffffff if r else z
                            if (x[0]&0xfffff000)==0xe28fc000: q=t+8+im(x[0])+im(x[1])+(x[2]&0xfff); n=got.get(q)
                        except Exception: pass
                        f=dem(n) or 'f_%x'%t
                else: f=g(o[0].reg).t
                r=[g(x) for x in(ARM_REG_R0,ARM_REG_R1,ARM_REG_R2,ARM_REG_R3)]
                rest=[st[q].t for q in ('sp+0','sp+4','sp+8','sp+12','sp+16') if q in st]
                if 'objc_msgSend' in f:
                    sel=r[1].t.strip('"'); n=sel.count(':'); stret='stret' in f; sup='Super' in f
                    if stret: sel=r[2].t.strip('"'); n=sel.count(':'); args=[r[3].t]+rest; who=r[1].t
                    else: args=[r[2].t,r[3].t]+rest; who=r[0].t
                    if n: parts=sel.split(':')[:n]; body=' '.join('%s:%s'%(q,args[j] if j<len(args) else '?') for j,q in enumerate(parts)); body+='' if len(args)<=n or n<2 else ''
                    else: body=sel
                    call='[%s %s]'%('super' if sup else who,body)
                    if stret: call='%s = %s'%(r[0].t,call)
                else:
                    call='%s(%s)'%(f,', '.join(x.t for x in r[:4] if not re.fullmatch(r'r[0-3]',x.t))+(', '+', '.join(rest) if rest and f.startswith(('f_','_')) else ''))
                nm='c%x'%a
                if emit: out.append('    %s = %s'%(nm,call))
                for q in('r0','r1','r2','r3','ip'): regs.pop(q,None)
                regs['r0']=E(nm); regs['s0']=E(nm); continue
            if o and o[0].type==ARM_OP_REG and m not in('nop',):
                put(o[0].reg,E('%s(%s)'%(m,', '.join(g(x.reg).t if x.type==ARM_OP_REG else str(x.imm) if x.type==ARM_OP_IMM else '?' for x in o[1:]))))
        except Exception as ex:
            if emit: out.append('    ? %s %s (%s)'%(m,i.op_str,ex))
run(False,set())
for q,l in wrote.items():
    if all(k=='G' for k,t in l): known[q]=E('G','G')
    elif len(l)==1 and l[0][0]=='arg': known[q]=E(l[0][1])
    elif len(l)==1 and l[0][1]=='objc_msgSend': known[q]=E('objc_msgSend')
xr={q for q,b in slots.items()}
run(True,xr)
# drop stores to slots that nobody reads in another block and unused call names
txt='\n'.join(out)
res=[]
for l in out:
    m=re.match(r'    (c[0-9a-f]+) = (.*)',l)
    if m and len(re.findall(r'\b%s\b'%m[1],txt))==1: l='    '+m[2]
    res.append(l)
for t in tab: res.append('table %x[%d] -> %x'%t)
print('\n'.join(res))
