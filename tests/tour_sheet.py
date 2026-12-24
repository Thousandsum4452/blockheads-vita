import sys
from PIL import Image, ImageDraw
import os
sel=[int(x) for x in sys.argv[2].split(',')] if len(sys.argv)>2 else list(range(37))
S=[]
for k in sel:
    f='/tmp/bh-gl/shot-%d.png'%(700+60*k+50)
    if os.path.exists(f): S.append((k,Image.open(f).convert('RGB').resize((480,272))))
c=4; r=(len(S)+c-1)//c
o=Image.new('RGB',(480*c,272*r)); d=ImageDraw.Draw(o)
for i,(k,im) in enumerate(S): o.paste(im,((i%c)*480,i//c*272)); d.text(((i%c)*480+200,i//c*272+2),str(k),fill=(255,0,255))
o.save(sys.argv[1])
