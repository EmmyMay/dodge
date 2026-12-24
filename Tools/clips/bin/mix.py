#!/usr/bin/env python3
"""Offline soundtrack for a recorded Dodge take, rebuilt from the autopilot logs (the game ran with -nosound).

mix.py <takedir> <level 1|2> <out.wav>

Time 0 of the output is recorded frame 0 (f_000000.png). 48 kHz stereo float WAV, not normalised.
"""
import array, csv, math, os, subprocess, sys, wave, struct

TAKE, LEVEL, OUT = sys.argv[1], int(sys.argv[2]), sys.argv[3]
ROOT = '@DODGE_ROOT@/SoundSource'
SR = 48000
FPS = 60.0
TMP = os.path.join(TAKE, 'mixtmp')
os.makedirs(TMP, exist_ok=True)

frames = list(csv.DictReader(open(os.path.join(TAKE, 'frames.csv'))))
rec_frames = [r for r in frames if int(r['rec']) >= 0]
if len(sys.argv) > 5:  # Test on an unrecorded run: mix.py take level out startframe count
    sf, cnt = int(sys.argv[4]), int(sys.argv[5])
    rec_frames = [dict(r, rec=str(int(r['frame']) - sf)) for r in frames if sf <= int(r['frame']) < sf + cnt]
start_frame = int(rec_frames[0]['frame']) - int(rec_frames[0]['rec'])
n_rec = int(rec_frames[-1]['rec']) + 1
dur = n_rec / FPS + 1.0
N = int(dur * SR)
by_frame = {int(r['frame']): r for r in frames}


def t_of(frame):
    return (frame - start_frame) / FPS


def decode(path, af, seconds=None):
    """Decode to mono-or-stereo float32 interleaved stereo at 48k with an ffmpeg filter chain."""
    cmd = ['ffmpeg', '-v', 'error', '-i', path, '-af', af + ',aformat=sample_fmts=flt:channel_layouts=stereo', '-ar', str(SR)]
    if seconds:
        cmd += ['-t', '%.3f' % seconds]
    cmd += ['-f', 'f32le', '-']
    data = subprocess.run(cmd, capture_output=True, check=True).stdout
    a = array.array('f')
    a.frombytes(data)
    return a


def asset_path(asset):
    p = asset.split('.')[0].replace('/Game/Dodge/', '')
    name = p.split('/')[-1]
    if name in ('S_Victory', 'S_Star'):
        return os.path.join(ROOT, 'Victory', name + '.wav')
    if p.startswith('Level2/Sounds/'):
        return os.path.join(ROOT, 'Level2', name + '.wav')
    if not os.path.exists(os.path.join(ROOT, name + '.wav')) and os.path.exists(os.path.join(ROOT, 'Powers', name + '.wav')):
        return os.path.join(ROOT, 'Powers', name + '.wav')  # The power-up sounds (Tools/make_power_sounds.py).
    return os.path.join(ROOT, name + '.wav')


def src_rate(path, cache={}):
    if path not in cache:
        with wave.open(path) as w:
            cache[path] = w.getframerate()
    return cache[path]


def muffled_at(frame):
    r = by_frame.get(frame)
    if not r:
        return False
    va = float(r['victoryage'])
    return float(r['dodgecam']) > 0.0 or (0.0 <= va < 0.6)


sfx = array.array('f', bytes(4 * 2 * N))
missing = set()
count = 0
for r in csv.DictReader(open(os.path.join(TAKE, 'sounds.csv'))):
    fr = int(r['frame'])
    t = t_of(fr)
    if t < -3.0 or t > dur:
        continue
    path = asset_path(r['asset'])
    if not os.path.exists(path):
        missing.add(r['asset'])
        continue
    vol = float(r['volume'])
    pitch = float(r['pitch'])
    gl = gr = math.sqrt(0.5)
    if r['is3d'] == '1':
        dx = float(r['x']) - float(r['camx'])
        dy = float(r['y']) - float(r['camy'])
        dz = float(r['z']) - float(r['camz'])
        d = math.sqrt(dx * dx + dy * dy + dz * dz)
        # The game's attenuation: full inside 1400 cm, then down to -24 dB over 4500 cm.
        frac = min(max((d - 1400.0) / 4500.0, 0.0), 1.0)
        vol *= 10 ** (-24.0 * frac / 20.0)
        yaw = math.radians(float(r['camyaw']))
        right = (-math.sin(yaw) * dx + math.cos(yaw) * dy) / max(math.hypot(dx, dy), 1.0)
        p = 0.6 * right  # A gentle stereo spread, kinder on phones and earbuds.
        ang = (p + 1.0) * math.pi / 4.0
        gl, gr = math.cos(ang), math.sin(ang)
    af = []
    if muffled_at(fr):
        pitch *= 0.78
        vol *= 0.85
    rate = src_rate(path)
    af.append('asetrate=%d' % int(rate * pitch))
    af.append('aresample=%d' % SR)
    if muffled_at(fr):
        af.append('lowpass=f=1000')
    a = decode(path, ','.join(af))
    s0 = int(round(t * SR)) * 2
    gL, gR = vol * gl * math.sqrt(2.0), vol * gr * math.sqrt(2.0)
    for i in range(0, len(a), 2):
        j = s0 + i
        if j < 0:
            continue
        if j >= len(sfx) - 1:
            break
        sfx[j] += a[i] * gL
        sfx[j + 1] += a[i + 1] * gR
    count += 1

# Music: the six looping layers, each with its logged per-frame volume; a low-passed copy is blended in by the
# logged muffle amount.
CLEAN = bool(os.environ.get('CLEAN_MUSIC'))
MUSIC_GAIN = 1.4  # +3 dB over the in-game balance: a clip has no other score.
names = ['Bed', 'Pulse', 'Koto', 'Drums', 'Tension', 'Calm']
cols = ['bed', 'pulse', 'koto', 'drums', 'tension', 'calm']
starts = {}
for r in csv.reader(open(os.path.join(TAKE, 'autopilot.csv'))):
    if len(r) > 4 and r[3] == 'musicstart':
        starts.setdefault(int(r[4]), int(r[0]))
music = array.array('f', bytes(4 * 2 * N))
music_lp = array.array('f', bytes(4 * 2 * N))
# Per-sample envelope from the per-frame log (linear between frames).
rec_by_index = {int(r['rec']): r for r in rec_frames}


def frame_row(k):
    return rec_by_index.get(min(max(k, 0), n_rec - 1))


for layer, name in enumerate(names):
    if layer not in starts:
        continue
    path = os.path.join(ROOT, 'Music', 'M_%s_L%d.wav' % (name, LEVEL))
    if not os.path.exists(path):
        path = os.path.join(ROOT, 'Music', 'M_%s_L1.wav' % name)
    offset = -t_of(starts[layer])  # Seconds already played at output time 0.
    with wave.open(path) as w:
        length = w.getnframes() / w.getframerate()
    seek = offset % length if offset > 0 else 0.0
    lead = max(-offset, 0.0)
    loop = 'aloop=loop=-1:size=%d' % int(length * src_rate(path))
    for target, extra in ((music, ''), (music_lp, ',lowpass=f=900,lowpass=f=900')):
        a = decode(path, loop + ',atrim=start=%.4f,asetpts=N/SR/TB,aresample=%d%s' % (seek, SR, extra), seconds=dur)
        s0 = int(lead * SR) * 2
        col = cols[layer]
        for k in range(n_rec + 60):
            v0 = float(frame_row(k)[col])
            v1 = float(frame_row(k + 1)[col])
            m = float(frame_row(k)['muffle'])
            if CLEAN:
                # Undo the bullet-time dip and filter: a steady score for montage edits.
                v0 /= 1.0 - 0.4 * min(max(m, 0.0), 1.0)
                v1 /= 1.0 - 0.4 * min(max(float(frame_row(k + 1)['muffle']), 0.0), 1.0)
                m = 0.0
            w_lp = min(max(m, 0.0), 1.0) if target is music_lp else 1.0 - min(max(m, 0.0), 1.0)
            a0 = int(k * SR / FPS) * 2
            a1 = int((k + 1) * SR / FPS) * 2
            span = max(a1 - a0, 2)
            for j in range(a0, a1):
                src = j - s0
                if src < 0 or src >= len(a) or j >= len(target):
                    continue
                f = (j - a0) / span
                target[j] += a[src] * (v0 + (v1 - v0) * f) * w_lp

# Wind ambience (constant, looping).
wpath = os.path.join(ROOT, 'S_Wind.wav')
wvol = 0.22 * 0.8 * (1.6 if LEVEL == 2 else 1.0)
wpitch = 0.8 if LEVEL == 2 else 1.0
wrate = src_rate(wpath)
with wave.open(wpath) as w:
    wlen = w.getnframes()
wind = decode(wpath, 'aloop=loop=-1:size=%d,asetrate=%d,aresample=%d' % (wlen, int(wrate * wpitch), SR), seconds=dur)

out = array.array('f', bytes(4 * 2 * N))
for j in range(len(out)):
    out[j] = sfx[j] + MUSIC_GAIN * (music[j] + music_lp[j]) + (wind[j] * wvol if j < len(wind) else 0.0)

def write(a, path):
    with open(path + '.raw', 'wb') as f:
        a.tofile(f)
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', str(SR), '-ac', '2', '-i', path + '.raw', '-c:a', 'pcm_f32le',
                    path], check=True)
    os.remove(path + '.raw')


write(out, OUT)
# Stems for montage edits: effects plus wind, and the score on its own.
stem = array.array('f', bytes(4 * 2 * N))
for j in range(len(stem)):
    stem[j] = sfx[j] + (wind[j] * wvol if j < len(wind) else 0.0)
write(stem, OUT.replace('.wav', '_sfx.wav'))
for j in range(len(stem)):
    stem[j] = MUSIC_GAIN * (music[j] + music_lp[j])
write(stem, OUT.replace('.wav', '_music.wav'))
def rms_db(a, g=1.0):
    acc = sum(x * x for x in a[::7]) / max(len(a[::7]), 1)
    return round(10 * math.log10(max(acc * g * g, 1e-12)), 1)
print('stem rms dBFS: sfx', rms_db(sfx), 'music', rms_db(music), 'music_lp', rms_db(music_lp), 'wind', rms_db(wind, wvol))
print('sfx events', count, 'missing', sorted(missing), 'seconds', round(dur, 2), 'music layers', sorted(starts))
