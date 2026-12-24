# names.py FILE: adds Objective-C method names to the libApplication addresses in crash/where reports
import json,bisect,re,sys
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
M=json.load(open(HOME+'/blockheads/objc.json')); A=sorted((v,k) for k,v in M.items())
def nm(m):
    x=int(m[1],16); i=bisect.bisect(A,(x,'~'))-1
    return m[0]+(' {%s+%#x}'%(A[i][1],x-A[i][0]) if x-A[i][0]<0x3000 else '')
for l in open(sys.argv[1]):
    if 'crash]' in l: print(re.sub(r'\(.*?\)$','',re.sub(r'libApplication.so\+(0x[0-9a-f]+)',nm,l.rstrip()))[:170])
