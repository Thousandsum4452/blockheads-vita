# hint_back.py HEIGHT : makes src/ui/hint_back.h from own-look/signs/background.png, for hints of that height. Run it in the project's folder.
import sys
from PIL import Image
H=int(sys.argv[1])
b=Image.open('own-look/signs/background.png').convert('RGBA'); k=b.height/H; cap=round(38/k)+4
L=b.convert('RGBa').resize((round(b.width/k),H),Image.LANCZOS).convert('RGBA')
f=lambda p:'0x%02x%02x%02x%02xu'%(p[3],p[0],p[1],p[2])
o='''#pragma once
// What lies behind the hints: the blue picture (own-look/signs/background.png) at the height of the line. The two ends as they are; in between every column is the same.
// Made by tools/hint_back.py.
#include <stdint.h>
#define BACK_H %d
#define BACK_CAP %d
'''%(H,cap)
for n,x0 in(('left',0),('right',L.width-cap)):
    o+='static const uint32_t g_back_%s[BACK_H][BACK_CAP] = {\n'%n+''.join('    { '+', '.join(f(L.getpixel((x0+x,y))) for x in range(cap))+' },\n' for y in range(H))+'};\n'
o+='static const uint32_t g_back_mid[BACK_H] = {\n    '+',\n    '.join(', '.join(f(L.getpixel((L.width//2,y))) for y in range(r,min(r+12,H))) for r in range(0,H,12))+'\n};\n'
open('src/ui/hint_back.h','w').write(o)
