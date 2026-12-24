#!/usr/bin/env python3
"""List the editable moments of a recorded take, in recorded-frame numbers (f_%06d.png index).

events.py <takedir>
"""
import csv, sys, os

T = sys.argv[1]
frames = list(csv.DictReader(open(os.path.join(T, 'frames.csv'))))
rec = {int(r['frame']): int(r['rec']) for r in frames}
recs = [r for r in frames if int(r['rec']) >= 0]
f0 = int(recs[0]['frame'])
def R(fr):
    return int(fr) - f0

print('recorded', len(recs), 'frames, survival', recs[0]['survival'], '->', recs[-1]['survival'])
# Wave and phase changes.
prev = None
for r in recs:
    k = (r['phase'], r['wave'])
    if k != prev:
        print('rec %5d  phase %s wave %s  surv %s' % (int(r['rec']), r['phase'], r['wave'], r['survival']))
        prev = k
va = [r for r in recs if float(r['victoryage']) >= 0]
if va:
    print('victory starts rec', va[0]['rec'])
# Bullet time windows.
on = None
bts = []
for r in recs:
    c = float(r['dodgecam']) > 0
    if c and on is None:
        on = int(r['rec'])
    if not c and on is not None:
        bts.append((on, int(r['rec'])))
        on = None
print('bullet time', len(bts), ':', ' '.join('%d-%d' % b for b in bts))
rows = list(csv.reader(open(os.path.join(T, 'autopilot.csv'))))[1:]
bad = []
for r in rows:
    if r[3] == 'pass':
        g = float(r[5])
        bf = int(r[6]) if r[6].lstrip('-').isdigit() else int(r[0])
        if g < 0:
            bad.append(R(bf))
        tag = 'HIT' if g < -12 else 'touch' if g < 0 else 'perfect' if g < 45 else ''
        if r[7] == '1':
            tag += ' RETURNED'
        if tag:
            print('pass  rec %5d  type %s gap %6.1f %s' % (R(bf), r[4], g, tag))
    elif r[3] in ('drop', 'move', 'refused', 'stuck'):
        if r[3] != 'move' or r[5] == 'clone':
            print('%-6s rec %5d  %s' % (r[3], R(r[0]), ','.join(r[4:])))
    elif r[3] == 'icicle':
        g = float(r[4])
        if g < 0:
            bad.append(R(r[0]))
        print('icicle rec %5d  gap %6.1f%s' % (R(r[0]), g, ' HIT' if g < 0 else ''))
print('BAD (gap<0) recs:', bad)
