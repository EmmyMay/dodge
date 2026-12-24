#!/usr/bin/env python3
"""build.py <trailer.json> : the Dodge trailer. Shots at fixed trailer times (cut on the 100 bpm grid), the game's own
effects from each take's mix_sfx stem under them, the score (music.py) and trailer hits laid over, a near-lossless
master (edit.py), then the caption layers (captions.swift) composited for 16:9 and 4:5."""
import json, os, subprocess, sys
J = json.load(open(sys.argv[1]))
FPS = 60
ROOT = J['root']
BIN = '@DODGE_ROOT@/Tools/clips/bin'
TOOLS = os.path.dirname(os.path.abspath(__file__))
work = os.path.join(ROOT, 'build')
os.makedirs(work, exist_ok=True)
shots = J['shots']
end = J['length']
F = lambda t: int(round(t * FPS))

segs = []
for i, s in enumerate(shots):
    t0 = s['at']
    t1 = shots[i + 1]['at'] if i + 1 < len(shots) else end
    n = F(t1) - F(t0) + int(s.get('fade', 0))  # A crossfade into the next shot overlaps: this one runs on under it.
    vf = []
    if s.get('zoom', 1.0) != 1.0:
        z = s['zoom']
        cx, cy = s.get('cx', 0.5), s.get('cy', 0.5)
        vf.append('scale=%d:%d:flags=lanczos,crop=1920:1080:%d:%d' % (round(1920 * z / 2) * 2, round(1080 * z / 2) * 2,
                  round((1920 * z - 1920) * cx), round((1080 * z - 1080) * cy)))
    if s.get('speed'):
        pass
    # Whip: a sideways smear over the last/first few frames (a whip pan between sections).
    if s.get('whip_out'):
        for k, size in ((4, 18), (3, 40), (2, 80)):
            vf.append("avgblur=sizeX=%d:sizeY=1:enable='gte(n,%d)'" % (size, n - k))
    if s.get('whip_in'):
        for k, size in ((4, 18), (3, 40), (2, 80)):
            vf.append("avgblur=sizeX=%d:sizeY=1:enable='lt(n,%d)'" % (size, 5 - k))
    if s.get('vf'):
        vf.append(s['vf'])
    seg = {'take': os.path.join(ROOT, s['take']), 'in': s['in'], 'out': s['in'] + n, 'fade': s.get('fade', 0),
           'audio': s.get('audio', 'mix_sfx.wav'), 'af': 'volume=%.1fdB' % s.get('sfx_db', -3.0)}
    if vf:
        seg['vf'] = ','.join(vf)
    segs.append(seg)

# The score, then the hits.
music = os.path.join(work, 'music.wav')
m = J['music']
subprocess.run(['python3', os.path.join(TOOLS, 'music.py'), music, str(end + 0.5), str(m['downbeat']), str(m['hook_end']), str(m['end_hit'])], check=True)
under = [{'file': music, 'start': 0.0, 'dur': end + 0.5, 'at': 0.0, 'gain': m.get('gain', 0.0), 'fade_in': 0.01, 'fade_out': 0.6}]
for h in J.get('hits', []):
    at = h['at'] - h.get('onset', 0.0)
    start = 0.0
    if at < 0:
        start, at = -at, 0.0
    under.append({'file': h['file'], 'start': start, 'dur': h.get('dur', 2.0), 'at': at, 'gain': h.get('gain', 0.0),
                  'fade_in': 0.005, 'fade_out': h.get('fade_out', 0.4)})
edl = {'segments': segs, 'underlay': under, 'crf': 9, 'fade_out': J.get('fade_out_frames', 30)}
edl_path = os.path.join(work, 'edl.json')
json.dump(edl, open(edl_path, 'w'), indent=1)
master = os.path.join(work, 'master.mp4')
if not J.get('skip_master'):
    subprocess.run(['python3', os.path.join(BIN, 'edit.py'), edl_path, master], check=True)

def caps(key, w, h, out):
    spec = {'w': w, 'h': h, 'frames': F(end) + 2, 'out': out, 'captions': []}
    for c in J[key]:
        c = dict(c)
        c['start'] = F(c.pop('t0'))
        c['end'] = F(c.pop('t1'))
        spec['captions'].append(c)
    p = out + '.json'
    json.dump(spec, open(p, 'w'), indent=1)
    subprocess.run([os.path.join(TOOLS, 'captions'), p], check=True)

ENC = ['-c:v', 'libx264', '-profile:v', 'high', '-level', '4.2', '-preset', 'slow', '-b:v', '14M', '-maxrate', '16M', '-bufsize', '28M',
       '-pix_fmt', 'yuv420p', '-r', '60', '-g', '60', '-bf', '2', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-colorspace', 'bt709',
       '-c:a', 'copy', '-movflags', '+faststart']
c16 = os.path.join(work, 'cap16')
caps('captions16', 1920, 1080, c16)
out16 = J['out16']
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', master, '-framerate', '60', '-i', c16 + '/c_%05d.png', '-filter_complex',
                '[0:v][1:v]overlay=0:0:eof_action=pass:shortest=0,format=yuv420p[v]', '-map', '[v]', '-map', '0:a'] + ENC + [out16], check=True)
c45 = os.path.join(work, 'cap45')
caps('captions45', 1080, 1350, c45)
out45 = J['out45']
# 4:5: the footage 1080x760 (a centre crop of the 16:9 frame, 10% off each side, moved per shot by "cx45") between
# two ink bands that hold the captions (0..295 and 1055..1350).
xs = []
for i, s in enumerate(shots):
    t1 = shots[i + 1]['at'] if i + 1 < len(shots) else end + 1
    xs.append((t1, round((1351 - 1080) * s.get('cx45', 0.5))))
expr = str(xs[-1][1])
for t1, x in reversed(xs[:-1]):
    expr = 'if(lt(t,%.4f),%d,%s)' % (t1, x, expr)
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', master, '-framerate', '60', '-i', c45 + '/c_%05d.png', '-f', 'lavfi', '-i',
                'color=c=0x0B0A0C:s=1080x1350:r=60', '-filter_complex',
                "[0:v]scale=1351:760:flags=lanczos,crop=1080:760:x='%s':y=0[fg];[2:v][fg]overlay=0:295:shortest=1[base];"
                "[base][1:v]overlay=0:0:eof_action=pass,format=yuv420p[v]" % expr,
                '-map', '[v]', '-map', '0:a'] + ENC + [out45], check=True)
print('done', out16, out45)
