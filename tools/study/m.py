# m.py 'REGEX' : messages (selectors, class names, strings) inside each matching method, in order; m.py -d 'REGEX' [N]: disassembly
import sys,json,re,subprocess,bisect
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
d=json.load(open(HOME+'/blockheads/objc.json'))
dis=sys.argv[1]=='-d'; pat=sys.argv[2 if dis else 1]
inv=sorted(set(v for v in d.values() if isinstance(v,int)))
for k in sorted(d):
    if re.search(pat,k):
        a=d[k]; i=bisect.bisect_right(inv,a); e=inv[i] if i<len(inv) else a+0x400
        print('###',k,hex(a),e-a,'bytes')
        if dis: print('\n'.join(subprocess.run(['python3',HOME+'/tools/bhdis.py','libApplication.so',hex(a),hex(e)],capture_output=True,text=True).stdout.split('\n')[:int(sys.argv[3]) if len(sys.argv)>3 else 80]))
        else:
            o=subprocess.run(['python3',HOME+'/tools/sels.py','libApplication.so',hex(a),hex(e)],capture_output=True,text=True).stdout
            print('   ',' | '.join(re.sub(r"^0x\w+ ",'',l).strip("'\"") for l in o.splitlines())[:1500])
