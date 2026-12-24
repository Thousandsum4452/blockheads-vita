# sheet.py OUT COLUMNS WIDTH [l,t,r,b]: all pictures of the last run on one sheet
from PIL import Image
import glob,re,sys
f=sorted(glob.glob('/tmp/bh-gl/shot-*.png'),key=lambda x:int(re.findall(r'\d+',x)[-1])); n=int(sys.argv[2]); w=int(sys.argv[3])
print([re.findall(r'\d+',x)[-1] for x in f])
a=[Image.open(x) for x in f]
if len(sys.argv)>4: a=[x.crop(tuple(map(int,sys.argv[4].split(',')))) for x in a]
h=w*a[0].height//a[0].width
o=Image.new('RGB',(n*w,h*((len(a)+n-1)//n))); [o.paste(x.resize((w,h)),((k%n)*w,(k//n)*h)) for k,x in enumerate(a)]; o.save(sys.argv[1])
