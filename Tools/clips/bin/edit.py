#!/usr/bin/env python3
"""Cut a clip from recorded takes.

edit.py <edl.json> <out.mp4>

edl.json: {"segments": [{"take": "<dir>", "in": rec, "out": rec, "fade": frames_into_next}, ...],
           "level_audio": optional, "duck_end": optional}
Each take dir holds take.mp4 (60 fps intermediate, frame N = f_N.png) and mix.wav (time 0 = frame 0).
"fade" is the crossfade (frames) from this segment into the next; 0 or 1 is a hard cut.
Optional: "vf"/"af" per segment, "underlay" (sounds laid over the joined cut), "final_vf", "fade_out", and "crf" (encode
a near-lossless master at that CRF instead of the posting bitrate).
"""
import json, subprocess, sys, os

edl = json.load(open(sys.argv[1]))
OUT = sys.argv[2]
work = OUT + '.work'
os.makedirs(work, exist_ok=True)
segs = edl['segments']
FPS = 60.0

# 1) Each segment to its own near-lossless piece (video + float audio), frame exact.
pieces = []
for i, s in enumerate(segs):
    v = os.path.join(work, 'p%02d.mp4' % i)
    a = os.path.join(work, 'p%02d.wav' % i)
    n = s['out'] - s['in']
    vf = 'trim=start_frame=%d:end_frame=%d,setpts=PTS-STARTPTS' % (s['in'], s['out'])
    if s.get('vf'):
        vf += ',' + s['vf']
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(s['take'], 'take.mp4'), '-vf', vf,
                    '-c:v', 'libx264', '-crf', '8', '-preset', 'fast', '-pix_fmt', 'yuv420p', '-r', '60', v], check=True)
    af = 'atrim=start=%.6f:end=%.6f,asetpts=PTS-STARTPTS' % (s['in'] / FPS, s['out'] / FPS)
    if s.get('af'):
        af += ',' + s['af']
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(s['take'], s.get('audio', 'mix.wav')), '-af', af,
                    '-c:a', 'pcm_f32le', '-ar', '48000', '-ac', '2', a], check=True)
    pieces.append((v, a, n, max(int(s.get('fade', 0)), 0)))

# 2) Join: xfade/acrossfade where asked, otherwise a hard cut (concat).
inputs = []
for v, a, _, _ in pieces:
    inputs += ['-i', v]
for v, a, _, _ in pieces:
    inputs += ['-i', a]
k = len(pieces)
fc = ['[%d:v]settb=1/60,setpts=N,format=yuv420p[n%d]' % (i, i) for i in range(k)]
vlast, alast = '[n0]', '[%d:a]' % k
length = pieces[0][2]
for i in range(1, k):
    fade = pieces[i - 1][3]
    vin, ain = '[n%d]' % i, '[%d:a]' % (k + i)
    vo, ao = '[v%d]' % i, '[a%d]' % i
    if fade >= 2:
        off = (length - fade) / FPS
        fc.append('%s%sxfade=transition=fade:duration=%.4f:offset=%.4f,settb=1/60,setpts=N%s' % (vlast, vin, fade / FPS, off, vo))
        fc.append('%s%sacrossfade=d=%.4f:c1=tri:c2=tri%s' % (alast, ain, fade / FPS, ao))
        length = length - fade + pieces[i][2]
    else:
        fc.append('%s%sconcat=n=2:v=1:a=0,settb=1/60,setpts=N%s' % (vlast, vin, vo))
        fc.append('%s%sconcat=n=2:v=0:a=1%s' % (alast, ain, ao))
        length = length + pieces[i][2]
    vlast, alast = vo, ao
graph = os.path.join(work, 'graph.txt')
if k == 1:
    fc.append('[1:a]anull[ax]')
    alast = '[ax]'
open(graph, 'w').write(';\n'.join(fc))
joined = os.path.join(work, 'joined.mkv')
subprocess.run(['ffmpeg', '-v', 'error', '-y'] + inputs + ['-/filter_complex', graph, '-map', vlast, '-map', alast,
                '-c:v', 'libx264', '-crf', '8', '-preset', 'fast', '-pix_fmt', 'yuv420p', '-r', '60', '-c:a', 'pcm_f32le', joined],
               check=True)
print('video frames', length, 'seconds', round(length / FPS, 3))

# 2b) Optional underlays (a continuous score under a montage of effects-only pieces).
if edl.get('underlay'):
    ins, fl, labels = ['-i', joined], [], ['[0:a]']
    for i, u in enumerate(edl['underlay']):
        ins += ['-i', u['file']]
        d = u['dur']
        f = '[%d:a]atrim=start=%.4f:end=%.4f,asetpts=PTS-STARTPTS,afade=t=in:d=%.3f,afade=t=out:st=%.4f:d=%.3f,volume=%.2fdB' % (
            i + 1, u['start'], u['start'] + d, u.get('fade_in', 0.05), d - u.get('fade_out', 0.3), u.get('fade_out', 0.3), u.get('gain', 0.0))
        ms = int(round(u['at'] * 1000))
        f += ',adelay=%d|%d[u%d]' % (ms, ms, i)
        fl.append(f)
        labels.append('[u%d]' % i)
    fl.append(''.join(labels) + 'amix=inputs=%d:normalize=0:duration=first[ax]' % len(labels))
    joined2 = os.path.join(work, 'joined2.mkv')
    subprocess.run(['ffmpeg', '-v', 'error', '-y'] + ins + ['-filter_complex', ';'.join(fl), '-map', '0:v', '-map', '[ax]',
                    '-c:v', 'copy', '-c:a', 'pcm_f32le', joined2], check=True)
    joined = joined2

# 3) Loudness: a gain to -14 LUFS integrated, then a limiter so the true peak stays under -1 dBTP (checked, and the
# gain corrected once for what the limiter took off). Final encode to spec.
import re


def measure(path, af=None):
    cmd = ['ffmpeg', '-hide_banner', '-nostats', '-i', path, '-map', '0:a']
    cmd += ['-af', (af + ',' if af else '') + 'ebur128=peak=true', '-f', 'null', '-']
    r = subprocess.run(cmd, capture_output=True, text=True).stderr
    return float(re.findall(r'I:\s+(-?[\d.]+) LUFS', r)[-1]), float(re.findall(r'Peak:\s+(-?[\d.]+) dBFS', r)[-1])


tail = ''
if edl.get('fade_out', 0):
    fo = edl['fade_out'] / FPS
    tail += ',afade=t=out:st=%.4f:d=%.4f' % (length / FPS - fo, fo)
tail += ',afade=t=in:d=0.02'
I0, P0 = measure(joined)
gain = -14.0 - I0
for _ in range(3):
    af = 'volume=%.2fdB,alimiter=limit=0.76:attack=2:release=60:level=0:asc=1%s' % (gain, tail)
    I1, P1 = measure(joined, af)
    if abs(I1 + 14.0) < 0.3:
        break
    gain += -14.0 - I1
vf = edl.get('final_vf', 'null')
# "crf": a near-lossless master instead of the posting bitrate (for a second pass that adds captions).
rate = ['-crf', str(edl['crf'])] if edl.get('crf') is not None else ['-b:v', '14M', '-maxrate', '16M', '-bufsize', '28M']
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', joined, '-map', '0:v', '-map', '0:a', '-vf', vf, '-af', af,
                '-c:v', 'libx264', '-profile:v', 'high', '-level', '4.2', '-preset', 'slow'] + rate + [
                '-pix_fmt', 'yuv420p', '-r', '60', '-g', '60', '-bf', '2', '-color_primaries', 'bt709',
                '-color_trc', 'bt709', '-colorspace', 'bt709',
                '-c:a', 'aac', '-b:a', '256k', '-ar', '48000', '-ac', '2', '-movflags', '+faststart', OUT], check=True)
I2, P2 = measure(OUT)
print('mix in %.1f LUFS, gain %+.1f dB; final %.1f LUFS integrated, true peak %.1f dBTP' % (I0, gain, I2, P2))
