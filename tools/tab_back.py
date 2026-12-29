# tab_back.py : makes src/ui/tab_back.h from own-look/signs/button.png, for the clock and battery at the top of the player menu. Run it in the project's folder.
from PIL import Image
W,H,K=196,29,.27
s=Image.open('own-look/signs/button.png').convert('RGBA'); s=s.crop(s.getbbox()); S=4; c=42; e=min(max(1,round(c*K*S)),H*S//2); o=Image.new('RGBA',(W*S,H*S))
for a,b,x0,x1 in ((0,c,0,e),(c,s.width-c,e,W*S-e),(s.width-c,s.width,W*S-e,W*S)):          # the corners keep their shape, only the middle is stretched
    for p,q,y0,y1 in ((0,c,0,e),(c,s.height-c,e,H*S-e),(s.height-c,s.height,H*S-e,H*S)): o.paste(s.crop((a,p,b,q)).resize((x1-x0,y1-y0),Image.LANCZOS),(x0,y0))
L=o.convert('RGBa').resize((W,H),Image.LANCZOS).convert('RGBA'); cap=14
f=lambda p:'0x%02x%02x%02x%02xu'%(p[3],p[0],p[1],p[2])
t='''#pragma once
// The frame of the clock and the battery at the top of the player menu (own-look/signs/button.png): the two ends; in between every column is the same. Made by tools/tab_back.py.
#include <stdint.h>
#define TAB_H %d
#define TAB_CAP %d
'''%(H,cap)
for n,x0 in(('left',0),('right',W-cap)): t+='static const uint32_t g_tab_%s[TAB_H][TAB_CAP] = {\n'%n+''.join('    { '+', '.join(f(L.getpixel((x0+x,y))) for x in range(cap))+' },\n' for y in range(H))+'};\n'
t+='static const uint32_t g_tab_mid[TAB_H] = {\n    '+',\n    '.join(', '.join(f(L.getpixel((W//2,y))) for y in range(r,min(r+12,H))) for r in range(0,H,12))+'\n};\n'
open('src/ui/tab_back.h','w').write(t)
