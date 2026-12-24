# trace.py PATTERN...: BH_TRACE text for the methods whose name matches any pattern (regular expressions)
import json, re, sys
import os; HOME = os.environ.get('BH_HOME', os.path.expanduser('~/blockheads-dev'))      # see docs/DEVELOPING.md
M = json.load(open(HOME+'/blockheads/objc.json'))
print(';'.join([a for a in sys.argv[1:] if re.match(r'[SCFV]:[\w$]+=', a)] + ['%s=%#x' % (k, v) for k, v in M.items() if any(re.search(p, k) for p in sys.argv[1:] if not re.match(r'[SCFV]:', p))]))
