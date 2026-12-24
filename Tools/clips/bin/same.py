#!/usr/bin/env python3
"""same.py <scoutdir> <takedir> : does a recorded take replay its scout run (-FixedSeed)? Compares the autopilot's
moves and power-up events by game frame (the recording shifts nothing in game time when the run is deterministic)."""
import csv, sys
def ev(d):
    out = []
    for r in list(csv.reader(open(d + '/autopilot.csv')))[1:]:
        if r[3] in ('move', 'drop', 'skates on', 'skates off', 'hockey'):
            out.append((int(r[0]), r[3], r[4]))
    return out
a, b = ev(sys.argv[1]), ev(sys.argv[2])
last = max(x[0] for x in b)
a = [x for x in a if x[0] <= last]
n = 0
for x, y in zip(a, b):
    if x != y:
        print('differs from', x, 'vs', y)
        break
    n += 1
print('matching events', n, 'of', len(a), '(take', len(b), ')')
