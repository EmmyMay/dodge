#!/usr/bin/env python3
"""msheet.py <take.mp4> <out.jpg> <cols> <w> f1 f2 ... : contact sheet straight from a take's mp4 (frame numbers)."""
import subprocess, sys
src, out, cols, w = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
fr = [int(x) for x in sys.argv[5:]]
h = w * 9 // 16
sel = '+'.join('eq(n\\,%d)' % f for f in fr)
rows = (len(fr) + cols - 1) // cols
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-vf', "select='%s',scale=%d:%d,tile=%dx%d:padding=2" % (sel, w, h, cols, rows),
                '-fps_mode', 'vfr', '-frames:v', '1', out], check=True)
