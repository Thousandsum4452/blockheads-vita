#!/usr/bin/env python3
# monkey.py FIFO LOG SECONDS SEED: random buttons, taps and drags everywhere, menus above all. What it did last is in LOG.monkey
import random,sys,time,re
fifo,log,secs,seed=sys.argv[1],sys.argv[2],float(sys.argv[3]),int(sys.argv[4])
R=random.Random(seed); hist=open(log+'.monkey','w')
B=dict(X=1,O=2,Sq=4,Tr=8,L=16,R=32,St=64,Se=128,up=256,down=512,left=1024,right=2048)
PAD=float(__import__('os').environ.get('MONKEY_PAD','0'))                # so often a gesture (only where the bench knows them)
def pad():
    g=R.choices([1,2,3,4,5,6,7,8,9],[4,3,3,1,8,4,3,2,1])[0]
    if g in (5,6): return f"0:g{g},{R.uniform(-.3,.3):.2f},{R.uniform(-.5,.5):.2f},{R.choice([5,12,30])}"
    if g==7: return f"0:g7,{R.choice([.3,.5,2,3])}"
    if g==8: return f"0:g8,{R.random():.2f},{R.random():.2f}"
    if g==9: return f"0:g9,{R.random():.2f},{R.random():.2f},{R.choice([20,90])}"
    return f"0:g{g}"
def step():
    if PAD and R.random()<PAD: return pad()+f";0:w{R.choice([1,4,10])}"
    k=R.random()
    if k<.62:
        b=R.choices(list(B),[14,7,2,5,3,3,3,2,12,14,8,8])[0]; m=B[b]
        if R.random()<.04: m|=B[R.choice(['Se','L','R','Tr'])]
        return f"0:b{m},{R.choice([2,3,3,4,20 if R.random()<.1 else 3])};0:w{R.choice([2,4,8,15])}"
    if k<.82:
        x,y=R.randrange(5,955),R.randrange(5,540)
        if R.random()<.35: x,y=R.choice([(31,31),(580,403),(480,110),(480,183),(480,255),(480,328),(480,480),(480,490),(730,490),(230,490),(40,440),(925,45),(480,243),(690,260),(250,250)])
        if y<70 and 60<x<240: return "0:w3"          # CLOSE GAME
        if y>370 and x<460 and x>290 and R.random()<.8: return "0:w3"
        return f"0:t{x},{y};0:w{R.choice([3,6,12])}"
    if k<.92:
        x,y,u,v=R.randrange(20,940),R.randrange(20,520),R.randrange(20,940),R.randrange(20,520)
        return f"0:d0,{x},{y};0:w2;0:m0,{(x+u)//2},{(y+v)//2};0:w2;0:m0,{u},{v};0:w2;0:u0,{u},{v};0:w4"
    return f"0:{R.choice('lr')}{R.choice([-1,-0.5,0,0.4,1])},{R.choice([-1,0,0,0.6,1])},{R.choice([10,40])}"
end=time.time()+secs
def done():
    try: return open(log,'rb').read().count(b'LIVE done')
    except OSError: return 0
n=0
while time.time()<end:
    s=";".join(step() for _ in range(6)); hist.write(s+'\n'); hist.flush()
    was=done(); open(fifo,'w').write(s+'\n'); n+=1
    t=time.time()
    while done()<=was:
        time.sleep(.05)
        if time.time()-t>4 and b'game called exit' in open(log,'rb').read()[-20000:]: print('he left the game after',n,'rounds'); sys.exit(0)
        if time.time()-t>90: print('HANGS after',n,'rounds:',s); sys.exit(1)
print('monkey:',n,'rounds, alive')
