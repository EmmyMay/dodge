import csv, json, sys, subprocess
shots = json.load(open(sys.argv[1])); L = 40.0
cache = {}
def rows(t):
    if t not in cache:
        cache[t] = {int(r['rec']): r for r in csv.DictReader(open(t + '/frames.csv')) if int(r['rec']) >= 0}
    return cache[t]
ev = {}
for i, s in enumerate(shots):
    end = shots[i + 1]['at'] if i + 1 < len(shots) else L
    n = int(round((end - s['at']) * 60)) + s.get('fade', 0)
    R = rows(s['take']); a = s['in']; b = a + n
    st = [k for k in range(a, b) if k in R and R[k]['move'] == '8']
    lives = sorted(set(R[k]['lives'] for k in range(a, b) if k in R))
    if s['take'] not in ev:
        out = subprocess.run(['python3', '@DODGE_ROOT@/Tools/clips/bin/events.py', s['take']], capture_output=True, text=True).stdout
        ev[s['take']] = [int(l.split()[2]) for l in out.splitlines() if ('HIT' in l or 'touch' in l) and l.split()[1] == 'rec']
    hits = [h for h in ev[s['take']] if a - 20 <= h < b]
    flag = 'BAD' if st or hits or len(lives) > 1 else ''
    print('%5.1f %-4s %5d-%5d stagger %s lives %s hits %s %s' % (s['at'], s['take'], a, b, (st[0], len(st)) if st else '-', lives, hits, flag))
