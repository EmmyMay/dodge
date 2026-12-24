#!/usr/bin/env python3
"""gen.py <shots.json> <trailer.json>: the trailer's fixed parts (captions, hits, music) around a shot list."""
import json, sys
S = json.load(open('/private/tmp/claude-501/s/353066570780/scratchpad/trailer/sfx.json'))
shots = json.load(open(sys.argv[1]))
L = 40.0
C16, C45 = [], []
def cap(t0, t1, text, kind='slam', label=None, sub=None, size=150, pos='bl', stroke=True, band=0.0, exit=6):
    # 16:9: bottom-left (bl), top-right (tr), centre-low (cl).
    x, y, al = {'bl': (0.055, 0.80, 'left'), 'tl': (0.055, 0.17, 'left'), 'tr': (0.945, 0.17, 'right'), 'br': (0.945, 0.80, 'right'),
                'cl': (0.5, 0.74, 'center'), 'cc': (0.5, 0.5, 'center')}[pos]
    c = dict(kind=kind, t0=t0, t1=t1, text=text, size=size, x=x, y=y, align=al, stroke=stroke, band=band, exit=exit)
    if label: c['label'] = label
    if sub: c['sub'] = sub
    C16.append(c)
    # 4:5: the footage sits at y 371..979; captions go in the top band (and labels above them), centred.
    c2 = dict(c)
    c2.update(x=0.5, align='center', y=0.14 if not sub else 0.115, size=min(size * 0.62, 96))
    if pos == 'cl':
        c2['y'] = 0.87
    C45.append(c2)
def flash(t0, frames=10, peak=0.8, color='FFFFFF'):
    for L_ in (C16, C45):
        L_.append(dict(kind='flash', t0=t0, t1=t0 + frames / 60.0, peak=peak, color=color))

cap(0.0, 1.5, 'NINJAS THROW.', size=165, exit=1)
cap(1.5, 3.0, "YOU DON'T GET HIT.", size=165, exit=4)
flash(3.0, 12, 0.9)
cap(3.25, 5.3, 'AN ACROBATIC DODGING GAME', kind='slide', size=56, pos='cl', stroke=False, exit=8)
cap(5.4, 9.0, 'MOTION-CAPTURED ACROBATICS', kind='slide', label='FLIPS  \u00B7  TWISTS  \u00B7  KICKS', size=110)
flash(12.6, 8, 0.6)
cap(12.6, 16.8, 'BULLET TIME', kind='slam', sub='ON EVERY CLOSE CALL', size=150, exit=8)
cap(17.4, 19.7, "OR DON'T MOVE AT ALL.", size=140)
powers = ['SHADOW CLONE', 'KICK BACK', 'THUNDER CLAP', 'SUPER SPEED', 'CLOUD STEP', 'ICE SKATES']
for i, p in enumerate(powers):
    cap(19.8 + 1.2 * i, 19.8 + 1.2 * (i + 1) - 0.02, p, kind='slam', label='POWER-UPS' if True else None, size=128, exit=3)
flash(27.0, 10, 0.7)
cap(27.0, 29.35, 'TWO WORLDS', kind='slam', label='LEVEL 1  \u00B7  THE COURTYARD', size=140, exit=4)
cap(29.4, 31.75, 'TWO WORLDS', kind='slam', label='LEVEL 2  \u00B7  THE FROZEN PASS', size=140, exit=4)
cap(31.8, 34.1, 'SURVIVE THE FINAL WAVE.', kind='slam', size=140, exit=4)
flash(36.6, 14, 0.9)
# 4:5 only: a small wordmark in the lower band while the footage runs (the name stays on screen in a feed).
C45.append(dict(kind='slide', t0=5.4, t1=36.5, text='DODGE', size=46, x=0.5, y=0.885, align='center', stroke=True, tracking=10,
                font='Roboto-BoldCondensedItalic.ttf', exit=8))
C45.append(dict(kind='slide', t0=5.6, t1=36.5, text='SOLO DEV  ·  UNREAL ENGINE 5  ·  WORK IN PROGRESS', size=24, x=0.5, y=0.94,
                align='center', stroke=False, font='Roboto-BoldCondensed.ttf', exit=8))
# End card lines under the in-engine logo.
for L_, y1, y2, y3, s1 in ((C16, 0.80, 0.885, 0.965, 52), (C45, 0.835, 0.905, 0.975, 40)):
    L_.append(dict(kind='slide', t0=37.1, t1=40.0, text='SOLO DEV  \u00B7  UNREAL ENGINE 5  \u00B7  WORK IN PROGRESS', size=s1, x=0.5, y=y1, align='center',
                   stroke=False, font='Roboto-BoldCondensed.ttf', exit=1))
    L_.append(dict(kind='slam', t0=37.6, t1=40.0, text='FOLLOW FOR UPDATES', size=s1 * 1.5, x=0.5, y=y2, align='center', stroke=True, exit=1))
    L_.append(dict(kind='slide', t0=37.1, t1=40.0, text="Cherry tree by Flynn's Garage (CC BY 4.0)  \u00B7  Quixel Megascans via Fab  \u00B7  Sounds: Sonniss GDC 2026 bundle, Kenney (CC0)",
                   size=19 if L_ is C16 else 15, x=0.5, y=y3, align='center', stroke=False, font='Roboto-Medium.ttf', exit=1))
hits = [
    dict(file=S['boom75'], at=0.0, onset=0.27, dur=3.0, gain=-2),
    dict(file=S['braam'], at=0.0, onset=4.6, dur=1.6, gain=-4, fade_out=0.25),
    dict(file=S['cut'], at=1.5, onset=1.06, dur=1.7, gain=-3),
    dict(file=S['boom214'], at=3.0, onset=0.27, dur=3.5, gain=-1),
    dict(file=S['woosh'], at=5.4, onset=0.06, dur=0.5, gain=-6),
    dict(file=S['debris'], at=12.6, onset=0.43, dur=1.9, gain=-5),
    dict(file=S['snap'], at=17.4, onset=0.47, dur=1.0, gain=-6),
    dict(file=S['cut'], at=19.8, onset=1.06, dur=1.7, gain=-5),
    dict(file=S['debris'], at=27.0, onset=0.43, dur=1.9, gain=-6),
    dict(file=S['chord'], at=31.8, onset=0.86, dur=2.3, gain=-6),
    dict(file=S['boom75'], at=36.6, onset=0.27, dur=3.4, gain=-2, fade_out=1.5),
    dict(file=S['braam'], at=36.6, onset=4.6, dur=3.4, gain=-7, fade_out=2.0),
]
J = dict(root='/private/tmp/claude-501/s/353066570780/scratchpad/trailer', length=L, shots=shots, captions16=C16, captions45=C45, hits=hits,
         music=dict(downbeat=3.0, hook_end=1.5, end_hit=36.6, gain=0.0), fade_out_frames=40,
         out16='/private/tmp/claude-501/s/353066570780/scratchpad/trailer/out/dodge_trailer.mp4',
         out45='/private/tmp/claude-501/s/353066570780/scratchpad/trailer/out/dodge_trailer_4x5.mp4')
json.dump(J, open(sys.argv[2], 'w'), indent=1)
print('captions', len(C16), 'hits', len(hits), 'shots', len(shots))
