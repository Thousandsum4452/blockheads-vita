import sys
from PIL import Image, ImageChops
shots=[int(a) for a in sys.argv[2:]]
rows=[]
for n in shots:
    try: a,b,c=[Image.open('/tmp/bh-gl/shot-%d.png'%(n+k)).convert('RGB') for k in range(3)]
    except Exception as e: print(n,e); continue
    d=ImageChops.difference(a,b).convert('L').point(lambda v:255 if v>12 else 0)
    same=ImageChops.difference(a,c).convert('L').point(lambda v:255 if v>12 else 0)    # what moved by itself
    d=ImageChops.subtract(d,same)
    print(n, 'pixels', d.histogram()[255], d.getbbox())
    r=Image.new('RGB',(1440,272)); 
    for k,i in enumerate((a,b,d.convert('RGB'))): r.paste(i.resize((480,272)),(k*480,0))
    rows.append(r)
o=Image.new('RGB',(1440,272*len(rows)))
for k,r in enumerate(rows): o.paste(r,(0,272*k))
o.save(sys.argv[1])
