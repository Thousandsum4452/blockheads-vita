# signs.py : makes src/ui/signs.h from the pictures in own-look/signs (30 by 30, white, one point of room around them). Run it in the project's folder.
from PIL import Image
N=['cross','circle','square','triangle','l','r','left-stick','right-stick']
o='''#pragma once
// The signs of the Vita's buttons: white, 28 by 28 pixels, with the shape cut out. Made from the pictures in own-look/signs by tools/signs.py, a bit for each pixel.
#include <stdint.h>
#define SIGN_SIZE 28
#define SIGNS %d
static const uint32_t g_signs[SIGNS][SIGN_SIZE] = {                        // %s
'''%(len(N),', '.join(N))
for n in N:
    a=Image.open('own-look/signs/%s.png'%n).convert('RGBA').getchannel('A').crop((1,1,29,29))
    o+='    { '+', '.join('0x%07x'%sum(1<<x for x in range(28) if a.getpixel((x,y))>128) for y in range(28))+' },\n'
open('src/ui/signs.h','w').write(o+'};\n')
