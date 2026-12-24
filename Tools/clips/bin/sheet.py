#!/usr/bin/env python3
"""sheet.py <dir with f_%06d.png> <out.jpg> <cols> <w> f1 f2 ... : contact sheet of recorded frames."""
import subprocess, sys
C, out, cols, w = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
frames = [int(x) for x in sys.argv[5:]]
h = w * 9 // 16
args = []
for f in frames:
    args += ['-i', '%s/f_%06d.png' % (C, f)]
n = len(frames)
fc = ''.join('[%d:v]scale=%d:%d[s%d];' % (i, w, h, i) for i in range(n))
fc += ''.join('[s%d]' % i for i in range(n)) + 'xstack=inputs=%d:layout=' % n + '|'.join('%d_%d' % ((i % cols) * w, (i // cols) * h) for i in range(n)) + ':fill=black'
subprocess.run(['ffmpeg', '-v', 'error', '-y'] + args + ['-filter_complex', fc, '-frames:v', '1', out], check=True)
