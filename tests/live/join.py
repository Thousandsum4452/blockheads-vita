import sys
from PIL import Image
n=sys.argv[2:]; c=int(sys.argv[1]); a=[Image.open('/tmp/b/%s.png'%x).convert('RGB') for x in n]; w=Image.new('RGB',(c*970,-(-len(a)//c)*552),(90,90,90))
for i,x in enumerate(a): w.paste(x,((i%c)*970,(i//c)*552))
w.save('/tmp/b/j.png')
