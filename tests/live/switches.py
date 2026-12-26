# switches.py FIFO LOG SECONDS SEED: the look and the frame rate on and off, in a world and in the main menu, also while it is busy
import random,sys,time
fifo,log,secs,seed=sys.argv[1],sys.argv[2],float(sys.argv[3]),int(sys.argv[4]); R=random.Random(seed)
def done(): return open(log,'rb').read().count(b'LIVE done')
def go(s):
    w=done(); open(fifo,'w').write(s+'\n'); t=time.time()
    while done()==w:
        time.sleep(.1)
        if time.time()-t>90: print('NO ANSWER to',s); sys.exit(1)
W=lambda a,b:f"0:w{R.randrange(a,b)}"
def video(n): return ';'.join(f"0:t{R.choice(['630,91','630,91','513,191','621,191'])};{W(1,40)}" for _ in range(n))
end=time.time()+secs; k=0
go("0:b2,3;0:w60")
while time.time()<end:
    k+=1
    go(f"0:t32,32;0:w60;0:t581,403;0:w30;0:t480,182;0:w30;{video(R.randrange(1,6))}")
    if R.random()<.5: go(f"0:t480,488;{W(5,30)};0:t480,448;{W(5,30)};0:b64,3;0:w60;0:l{R.choice([-1,1])},0,40")   # back into the world
    go("0:b2,3;0:w20;0:b2,3;0:w20;0:b2,3;0:w40;0:t348,330;0:w40")
    if R.random()<.4:
        go("0:t32,32;0:w60;0:t480,109;"+W(5,300)); go(f"0:w200;0:t32,35;0:w60;0:t480,182;0:w40;{video(R.randrange(1,5))};0:t480,488;0:w30;0:t480,480;0:w30;0:t730,490;0:w400")
print('rounds',k)
