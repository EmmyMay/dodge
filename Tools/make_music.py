"""
Dodge's score, synthesized from scratch (no samples, so no licence questions), as looping layers that the game fades
in and out as a round gets harder (ADodgeMusic, Source/Dodge/DodgeMusic.cpp).

The sound: a temple at dusk. A low drone and a breathy bamboo flute (a shakuhachi-like tone: a soft fundamental,
breath noise, a slide up into each note, vibrato late in the note), a plucked koto (Karplus-Strong strings, plucked
near the bridge), and taiko drums (a pitch-dropping membrane, a slap of skin noise, a rim "ka"). Everything is in the
Japanese "in" scale on D (D Eb G A Bb), at 100 bpm, through a synthetic hall.

Layers (M_<Layer>_L<level>.wav in SoundSource/Music, imported to /Game/Dodge/Music by Tools/import_music.py):
  Bed      48 s, free time: drone and flute phrases (the title, the breathers, under everything)
  Pulse    38.4 s (16 bars): a soft odaiko heartbeat
  Koto     38.4 s: the koto ostinato and its bass
  Drums    38.4 s: chu-daiko patterns with fills, odaiko accents
  Tension  38.4 s: shime-daiko sixteenths swelling every four bars, a fluttering high flute, a low rumble
  Calm     38.4 s: slow koto arpeggios over the drone (after a game over)
Pulse, Koto, Drums and Tension share one length and start together, so they stay in time. Each loop is rendered
twice through the reverb and the second pass kept, so its tail wraps round to the start: no seam.

Level 2 (the frozen pass) gets colder takes: glassy bell tones on the koto, a longer, brighter hall, a breathier
flute an octave up, and darker drums.

Needs ffmpeg. Run:  python3 Tools/make_music.py [--level 1|2] [--only Bed,Koto]
"""

import array
import math
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "SoundSource", "Music")
SR = 44100
BPM = 100.0
BEAT = 60.0 / BPM
STEP = BEAT / 4.0           # a sixteenth
BAR = BEAT * 4.0
BARS = 16
LOOP = BAR * BARS           # 38.4 s
TWO_PI = 2.0 * math.pi


def midi(note):
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def zeros(seconds):
    return array.array("f", bytes(4 * int(seconds * SR)))


def mix_into(target, source, at_seconds, gain=1.0, wrap=True):
    """Adds source into target from at_seconds; past the end it wraps round (for loops)."""
    start = int(at_seconds * SR)
    size = len(target)
    for i, value in enumerate(source):
        j = start + i
        if j >= size:
            if not wrap:
                break
            j %= size
        target[j] += value * gain


class OnePole:
    def __init__(self, cutoff):
        self.a = math.exp(-TWO_PI * cutoff / SR)
        self.y = 0.0

    def __call__(self, x):
        self.y = x + self.a * (self.y - x)
        return self.y


class BandPass:
    """RBJ band-pass (constant 0 dB peak gain)."""

    def __init__(self, freq, q):
        w = TWO_PI * freq / SR
        alpha = math.sin(w) / (2.0 * q)
        a0 = 1.0 + alpha
        self.b0, self.b2 = alpha / a0, -alpha / a0
        self.a1, self.a2 = -2.0 * math.cos(w) / a0, (1.0 - alpha) / a0
        self.x1 = self.x2 = self.y1 = self.y2 = 0.0

    def __call__(self, x):
        y = self.b0 * x + self.b2 * self.x2 - self.a1 * self.y1 - self.a2 * self.y2
        self.x2, self.x1, self.y2, self.y1 = self.x1, x, self.y1, y
        return y


# ---- Instruments ----------------------------------------------------------------------------------------------


TAIKO_CACHE = {}


def taiko(rng, f0=62.0, decay=0.45, velocity=1.0, skin=0.5, wood=None):
    """
    A drum: the membrane's pitch drops from about 1.8x as it settles, a second mode, a slap of skin noise. Three
    takes of each drum are made and reused (scaled by velocity), so a pattern doesn't cost a render per hit.
    """
    key = (round(f0), decay, skin, id(wood), rng.randrange(3))
    if key not in TAIKO_CACHE:
        TAIKO_CACHE[key] = taiko_hit(rng, f0, decay, 0.9, skin, wood)
    hit = TAIKO_CACHE[key]
    return array.array("f", (v * velocity for v in hit))


def taiko_hit(rng, f0, decay, velocity, skin, wood):
    length = int(min(decay * 5.0, 2.2) * SR)
    out = array.array("f", bytes(4 * length))
    phase1 = phase2 = 0.0
    # The body rings in two stages: most of the strike's energy goes in the first moments, then a long, quieter ring.
    body_env, ring_env, mode_env, slap_env = 1.0, 1.0, 1.0, 1.0
    body_k = math.exp(-1.0 / (decay * 0.22 * SR))
    ring_k = math.exp(-1.0 / (decay * SR))
    mode_k = math.exp(-1.0 / (decay * 0.35 * SR))
    slap_k = math.exp(-1.0 / (0.018 * SR))
    sweep_k = math.exp(-1.0 / (0.035 * SR))
    sweep = 0.8
    noise_filter = OnePole(1400.0 if skin < 0.6 else 2400.0)
    drive = 0.7
    norm = math.tanh(drive)
    attack = int(0.0015 * SR)
    # The bachi (a wooden stick) meeting the skin: a sharp, bright click over the first few milliseconds.
    click_env = 1.0
    click_k = math.exp(-1.0 / (0.0025 * SR))
    click_low = OnePole(900.0)
    slap_band = BandPass(700.0 if f0 < 200 else 1600.0, 0.9)
    for i in range(length):
        f = f0 * (1.0 + sweep)
        sweep *= sweep_k
        phase1 += TWO_PI * f / SR
        phase2 += TWO_PI * f * 1.51 / SR
        value = math.sin(phase1) * (0.62 * body_env + 0.38 * ring_env) + 0.3 * math.sin(phase2) * mode_env
        white = rng.uniform(-1.0, 1.0)
        value += (noise_filter(white) * 1.2 + slap_band(white) * 2.4) * slap_env * skin
        if click_env > 0.001:
            value += (white - click_low(white)) * click_env * 0.9
            click_env *= click_k
        body_env *= body_k
        ring_env *= ring_k
        mode_env *= mode_k
        slap_env *= slap_k
        if i < attack:
            value *= i / attack
        out[i] = math.tanh(drive * value) / norm * velocity
    if wood:
        # A real heavy wooden knock under the synthesized skin, for the wood of the barrel.
        mix_into(out, wood, 0.0, 0.5 * velocity, wrap=False)
    return out


def rim(rng, velocity=1.0):
    """The "ka": a stick on the rim, a short bright knock."""
    length = int(0.06 * SR)
    out = array.array("f", bytes(4 * length))
    band = BandPass(2300.0, 4.0)
    tone = 0.0
    env = 1.0
    k = math.exp(-1.0 / (0.009 * SR))
    for i in range(length):
        tone += TWO_PI * 1250.0 / SR
        out[i] = (band(rng.uniform(-1.0, 1.0)) * 3.0 + 0.5 * math.sin(tone)) * env * velocity
        env *= k
    return out


SHIME_CACHE = {}


def shime(rng, velocity=1.0, f0=430.0):
    """Shime-daiko: a small, tightly laced drum, high and short."""
    key = (f0, rng.randrange(4))
    if key not in SHIME_CACHE:
        hit = taiko_hit(rng, f0, 0.06, 1.0, 0.9, None)
        mix_into(hit, rim(rng, 0.35), 0.0, 1.0, wrap=False)
        SHIME_CACHE[key] = hit
    return array.array("f", (v * velocity for v in SHIME_CACHE[key]))


KOTO_CACHE = {}


def koto(rng, note, velocity=1.0, length=2.6, cold=False):
    """A koto string (Karplus-Strong): plucked near the bridge with a pick, so bright and twangy at first."""
    key = (note, cold, round(length, 2))
    if key not in KOTO_CACHE:
        freq = midi(note)
        # The loop filter (an average of two samples) adds half a sample of delay: take it off, or every string is flat.
        period = max(2, int(round(SR / freq - 0.5)))
        samples = int(length * SR)
        out = array.array("f", bytes(4 * samples))
        line = [0.0] * period
        # Excitation: noise, filtered for the pick, minus a delayed copy (plucked a sixth of the way along).
        bright = OnePole(5200.0 if not cold else 3800.0)
        burst = [bright(rng.uniform(-1.0, 1.0)) for _ in range(period)]
        pick = max(1, period // 6)
        for i in range(period):
            line[i] = burst[i] - 0.8 * burst[i - pick]
        feedback = 0.9965 if not cold else 0.9982
        prev = 0.0
        index = 0
        for i in range(samples):
            current = line[index]
            line[index] = feedback * 0.5 * (current + prev)
            prev = current
            out[i] = current
            index += 1
            if index >= period:
                index = 0
        if cold:
            # Glassy bell partials over the string: two inharmonic sines ringing on.
            p1 = p2 = 0.0
            env = 1.0
            k = math.exp(-1.0 / (1.4 * SR))
            for i in range(samples):
                p1 += TWO_PI * freq * 2.0 / SR
                p2 += TWO_PI * freq * 5.43 / SR
                out[i] += (0.22 * math.sin(p1) + 0.08 * math.sin(p2) * env) * env
                env *= k
        fade = int(0.15 * SR)
        for i in range(fade):
            out[samples - 1 - i] *= i / fade
        KOTO_CACHE[key] = out
    note_out = KOTO_CACHE[key]
    return array.array("f", (v * velocity for v in note_out))


def flute(rng, notes, breath=0.22, cold=False):
    """
    A phrase on a shakuhachi-like flute: notes is [(midi note, seconds), ...] played legato. Each note slides up into
    pitch from a little below, swells in, and gets a slow vibrato in its second half. Breath noise rides on top.
    """
    total = sum(seconds for _, seconds in notes) + 0.6
    out = zeros(total)
    phase = 0.0
    t_note = 0.0
    position = 0
    band = BandPass(900.0, 2.0)
    air = OnePole(3000.0)
    for n, (note, seconds) in enumerate(notes):
        freq = midi(note + (12 if cold else 0))
        band = BandPass(freq * 2.2, 2.5)
        count = int(seconds * SR)
        release = n == len(notes) - 1
        for i in range(count + (int(0.5 * SR) if release else 0)):
            t = i / SR
            # Slide in from 60 cents under; vibrato (5.2 Hz, up to 0.7%) in the note's second half.
            bend = 2.0 ** (-0.6 / 12.0 * math.exp(-t / 0.07))
            vib_depth = 0.007 * max(0.0, min(1.0, (t - 0.45 * seconds) / (0.4 * seconds + 1e-6)))
            vib = 1.0 + vib_depth * math.sin(TWO_PI * 5.2 * t)
            phase += TWO_PI * freq * bend * vib / SR
            # Each note swells in (the first more slowly); the last dies away.
            attack = 0.22 if n == 0 else 0.08
            env = min(1.0, t / attack)
            env *= 0.85 + 0.15 * math.sin(math.pi * min(1.0, t / max(seconds, 0.1)))
            if release and t > seconds:
                env *= max(0.0, 1.0 - (t - seconds) / 0.5)
            tone = math.sin(phase) + 0.38 * math.sin(2.0 * phase) + 0.14 * math.sin(3.0 * phase) + 0.05 * math.sin(4.0 * phase)
            chiff = 1.0 + 2.5 * math.exp(-t / 0.05)
            noise = band(rng.uniform(-1.0, 1.0)) * 2.4 + air(rng.uniform(-1.0, 1.0)) * 0.25
            value = (tone * (1.0 - breath) + noise * breath * chiff) * env
            if position < len(out):
                out[position] = value
            position += 1
        t_note += seconds
    return out


def flutter_tone(rng, note, seconds, rate=11.0, cold=False):
    """A long fluttering high note (tamane: the player rolls the tongue), for the final wave."""
    tone = flute(rng, [(note, seconds)], breath=0.35, cold=cold)
    for i in range(len(tone)):
        t = i / SR
        tone[i] *= 0.62 + 0.38 * math.sin(TWO_PI * rate * t)
    return tone


# ---- Rendering --------------------------------------------------------------------------------------------------


def write_raw(path, samples):
    with open(path, "wb") as f:
        f.write(samples.tobytes())


def make_ir(path, seconds, rt60, cold, seed):
    """A stereo hall: decaying noise per ear, darker as it fades, after a 25 ms gap and a few early reflections."""
    rng = random.Random(seed)
    count = int(seconds * SR)
    left = array.array("f", bytes(4 * count))
    right = array.array("f", bytes(4 * count))
    decay = math.exp(math.log(0.001) / (rt60 * SR))
    pre = int(0.025 * SR)
    for channel in (left, right):
        env = 1.0
        filt = OnePole(9000.0 if cold else 6500.0)
        for i in range(pre, count):
            # Gradually darker: the cutoff drops as the tail goes on.
            if i % 512 == 0:
                cutoff = (9000.0 if cold else 6500.0) * (0.15 + 0.85 * env ** 0.6)
                filt.a = math.exp(-TWO_PI * cutoff / SR)
            channel[i] = filt(rng.uniform(-1.0, 1.0)) * env
            env *= decay
        for ms, gain in ((31, 0.5), (47, 0.35), (63, 0.3), (89, 0.2)):
            j = int((ms + rng.uniform(-4, 4)) * SR / 1000.0)
            channel[j] += gain
        # Unit energy, so the hall comes out about as loud as what goes in; the wet level sets the mix.
        energy = math.sqrt(sum(v * v for v in channel)) or 1.0
        for i in range(count):
            channel[i] /= energy
    stereo = array.array("f", bytes(8 * count))
    stereo[0::2] = left
    stereo[1::2] = right
    write_raw(path, stereo)


def render(name, stems, loop_seconds, ir, wet, target_lufs, work, highpass=40, lowpass=None, seamless=True):
    """
    stems: [(mono float array, gain, pan -1..1)]. The loop is played twice through the hall and the second pass kept,
    so the reverb tail of the end runs on into the start. Levelled to target_lufs (integrated), peaks under -1.5 dB.
    """
    count = int(loop_seconds * SR)
    inputs, chains = [], []
    for index, (samples, gain, pan) in enumerate(stems):
        if len(samples) != count:
            samples = samples[:count] + array.array("f", bytes(4 * max(0, count - len(samples))))
        raw = os.path.join(work, "%s_%d.f32" % (name, index))
        doubled = samples + samples if seamless else samples
        write_raw(raw, doubled)
        inputs += ["-f", "f32le", "-ar", str(SR), "-ac", "1", "-i", raw]
        left = math.cos((pan + 1.0) * math.pi / 4.0) * gain * 1.414
        right = math.sin((pan + 1.0) * math.pi / 4.0) * gain * 1.414
        chains.append("[%d:a]pan=stereo|c0=%.4f*c0|c1=%.4f*c0[s%d]" % (index, left, right, index))
    inputs += ["-f", "f32le", "-ar", str(SR), "-ac", "2", "-i", ir]
    ir_index = len(stems)
    mix = "".join("[s%d]" % i for i in range(len(stems)))
    graph = ";".join(chains)
    graph += ";%samix=inputs=%d:normalize=0,asplit=2[dry][send]" % (mix, len(stems))
    # The hall gets no deep bass (it would only muddy the drums and the drone).
    graph += ";[send]highpass=f=170[sendhp];[sendhp][%d:a]afir=irnorm=2[wetraw]" % ir_index
    graph += ";[wetraw]volume=%.3f[wet]" % wet
    graph += ";[dry][wet]amix=inputs=2:normalize=0:duration=first,highpass=f=%d" % highpass
    if lowpass:
        graph += ",lowpass=f=%d" % lowpass
    graph += "[out]"
    mixed = os.path.join(work, name + "_mix.wav")
    subprocess.run(["ffmpeg", "-v", "error", "-y"] + inputs + ["-filter_complex", graph, "-map", "[out]",
                    "-c:a", "pcm_f32le", mixed], check=True)
    # The second pass is the loop (its start already has the end's reverb ringing into it).
    keep = "atrim=start_sample=%d:end_sample=%d,asetpts=PTS-STARTPTS" % ((count, 2 * count) if seamless else (0, count))
    # Level it: measure the loop's loudness, then a plain gain and a gentle limiter for the peaks. The limiter runs
    # over both passes (delay-compensated) before the cut, so it is settled and seamless at the loop point too.
    probe = subprocess.run(["ffmpeg", "-v", "info", "-i", mixed, "-af", keep + ",ebur128=peak=true", "-f", "null", "-"],
                           capture_output=True, text=True).stderr
    lufs = None
    for line in probe.splitlines()[::-1]:
        if line.strip().startswith("I:"):
            lufs = float(line.split()[1])
            break
    if lufs is None:
        sys.exit("No loudness for " + name)
    gain = target_lufs - lufs
    final = os.path.join(OUT, name + ".wav")
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", mixed, "-af",
                    "volume=%.2fdB,alimiter=limit=0.84:attack=5:release=80:level=0:latency=1,%s" % (gain, keep),
                    "-ar", str(SR), "-c:a", "pcm_s16le", final], check=True)
    print("  %-14s %5.1f s  %5.1f LUFS -> %5.1f" % (name, loop_seconds, lufs, target_lufs))


# ---- The parts --------------------------------------------------------------------------------------------------

IN_SCALE = [50, 51, 55, 57, 58, 62, 63, 67, 69, 70, 74]  # D3 Eb3 G3 A3 Bb3 D4 Eb4 G4 A4 Bb4 D5


def humanise(rng, at, amount=0.006):
    return max(0.0, at + rng.uniform(-amount, amount))


def koto_part(rng, cold):
    """The ostinato: eighth notes over a D pedal, four four-bar phrases, the last a cadence."""
    a = [[62, 57, 62, 63, 62, 57, 58, 57], [62, 57, 62, 63, 67, 63, 62, 57],
         [62, 57, 62, 63, 62, 57, 58, 57], [58, 57, 55, 57, 58, 62, 63, 62]]
    b = [[62, 69, 67, 63, 62, 69, 70, 69], [74, 70, 69, 67, 63, 62, 58, 57],
         [62, 69, 67, 63, 62, 69, 70, 69], [67, 63, 62, 58, 57, 58, 62, 0]]
    c = [[62, 57, 62, 63, 62, 57, 58, 57], [62, 57, 62, 63, 67, 63, 62, 57],
         [70, 69, 67, 63, 62, 63, 67, 69], [70, 69, 67, 63, 62, 0, 0, 0]]
    bars = a + b + a + c
    bass = [50, 50, 45, 50, 50, 50, 43, 45, 50, 50, 45, 50, 50, 43, 45, 50]  # D3, A2, G2
    out = zeros(LOOP)
    for bar, notes in enumerate(bars):
        for eighth, note in enumerate(notes):
            if not note:
                continue
            at = bar * BAR + eighth * BEAT / 2.0
            accent = 1.0 if eighth % 4 == 0 else (0.8 if eighth % 2 == 0 else 0.66)
            mix_into(out, koto(rng, note, accent * rng.uniform(0.9, 1.05), 1.8, cold), humanise(rng, at), 0.55)
        mix_into(out, koto(rng, bass[bar], 0.9, 3.0, cold), humanise(rng, bar * BAR, 0.003), 0.6)
    return out


def drum_parts(rng, wood_hits, cold):
    """The taiko ensemble (Drums) and the heartbeat (Pulse), on the same sixteenth grid."""
    pattern_a = {0: 1.0, 4: 0.7, 6: 0.55, 8: 0.95, 11: 0.5, 12: 0.8, 14: 0.6, 15: 0.45}
    pattern_b = {0: 1.0, 3: 0.6, 4: 0.8, 7: 0.5, 8: 1.0, 10: 0.6, 11: 0.6, 12: 0.9, 13: 0.55, 14: 0.75, 15: 0.6}
    fill = {s: 0.55 + 0.45 * s / 15.0 for s in range(16)}
    ka_a = {2: 0.45, 10: 0.45}
    drums = zeros(LOOP)
    pulse = zeros(LOOP)
    chu_f = 104.0 if not cold else 96.0
    for bar in range(BARS):
        kind = bar % 4
        pattern = fill if kind == 3 else (pattern_b if kind == 1 else pattern_a)
        for step, velocity in pattern.items():
            at = humanise(rng, bar * BAR + step * STEP, 0.005)
            velocity *= rng.uniform(0.92, 1.05)
            mix_into(drums, taiko(rng, chu_f * rng.uniform(0.98, 1.02), 0.2, velocity, 0.6), at, 0.7)
        if kind != 3:
            for step, velocity in ka_a.items():
                mix_into(drums, rim(rng, velocity), humanise(rng, bar * BAR + step * STEP), 0.5)
        # The big drum under it: the top of each bar, and the half-bar of every other.
        wood = wood_hits[bar % len(wood_hits)] if wood_hits else None
        mix_into(drums, taiko(rng, 58.0, 0.7, 1.0, 0.35, wood), humanise(rng, bar * BAR, 0.003), 0.9)
        if bar % 2 == 1:
            mix_into(drums, taiko(rng, 58.0, 0.6, 0.7, 0.35), humanise(rng, bar * BAR + 8 * STEP, 0.003), 0.8)
        # The heartbeat: lub-dub on the big drum, softer on the half-bar; a stronger beat every four bars.
        strong = 1.0 if bar % 4 == 0 else 0.8
        mix_into(pulse, taiko(rng, 55.0, 0.6, strong, 0.25, wood if bar % 4 == 0 else None), humanise(rng, bar * BAR, 0.003), 0.9)
        mix_into(pulse, taiko(rng, 55.0, 0.45, 0.45, 0.2), humanise(rng, bar * BAR + 3 * STEP, 0.003), 0.9)
        mix_into(pulse, taiko(rng, 55.0, 0.5, 0.55, 0.2), humanise(rng, bar * BAR + 8 * STEP, 0.003), 0.9)
        mix_into(pulse, taiko(rng, 55.0, 0.4, 0.3, 0.2), humanise(rng, bar * BAR + 11 * STEP, 0.003), 0.9)
    return drums, pulse


def tension_part(rng, cold):
    """Shime sixteenths that swell over every four bars, a fluttering high flute, a low rumble every eight."""
    shimes = zeros(LOOP)
    for bar in range(BARS):
        swell = (0.5, 0.65, 0.82, 1.0)[bar % 4]
        for step in range(16):
            accent = 1.0 if step % 4 == 0 else (0.7 if step % 2 == 0 else 0.48)
            mix_into(shimes, shime(rng, accent * swell * rng.uniform(0.9, 1.05)), humanise(rng, bar * BAR + step * STEP, 0.004), 0.5)
    high = zeros(LOOP)
    for start_bar, note in ((0, 69), (4, 70), (8, 69), (12, 70)):  # A4, then the half-step above: unease
        mix_into(high, flutter_tone(rng, note, BAR * 4 - 0.4, cold=cold), start_bar * BAR + 0.05, 0.45)
    rumble = zeros(LOOP)
    for start_bar in (0, 8):
        count = int(BAR * 8 * SR)
        phase = 0.0
        low = OnePole(120.0)
        seg = array.array("f", bytes(4 * count))
        for i in range(count):
            t = i / SR
            swell = math.sin(math.pi * t / (BAR * 8)) ** 2
            phase += TWO_PI * 36.7 / SR
            seg[i] = (0.7 * math.sin(phase) + 2.0 * low(rng.uniform(-1.0, 1.0))) * swell
        mix_into(rumble, seg, start_bar * BAR, 0.6)
    return shimes, high, rumble


def drone(rng, seconds, cold):
    """D2 with its fifth and octave, each partial breathing slowly at its own rate; darker for the pass."""
    out = zeros(seconds)
    partials = [(36.71 if cold else 73.42, 1.0), (110.0, 0.45), (146.83, 0.35), (220.0, 0.16), (293.66, 0.1)]
    if cold:
        partials = [(36.71, 0.9), (73.42, 0.8), (110.0, 0.35), (146.83, 0.25), (440.0, 0.04), (587.33, 0.03)]
    count = len(out)
    loop_hz = 1.0 / seconds  # LFOs at whole cycles per loop, so the loop is seamless
    for index, (freq, amp) in enumerate(partials):
        cycles = 1 + index % 3
        offset = rng.uniform(0.0, TWO_PI)
        step = TWO_PI * freq / SR
        lfo_step = TWO_PI * loop_hz * cycles / SR
        # Whole cycles per loop for the partial too.
        cycles_per_loop = round(freq * seconds)
        step = TWO_PI * cycles_per_loop / count
        phase = rng.uniform(0.0, TWO_PI)
        lfo = offset
        for i in range(count):
            out[i] += math.sin(phase) * amp * (0.65 + 0.35 * math.sin(lfo))
            phase += step
            lfo += lfo_step
    return out


def bed_part(rng, cold):
    seconds = 48.0
    hum = drone(rng, seconds, cold)
    phrases = zeros(seconds)
    lines = [
        (3.0, [(57, 2.4), (55, 1.2), (57, 0.7), (62, 3.4)]),
        (19.0, [(58, 1.6), (57, 2.6), (55, 0.8), (51, 0.7), (50, 3.6)]),
        (34.0, [(62, 1.3), (63, 2.3), (62, 3.2)]),
    ]
    for at, notes in lines:
        mix_into(phrases, flute(rng, notes, breath=0.3 if cold else 0.22, cold=cold), at, 0.5)
    plucks = zeros(seconds)
    for at, note in ((13.5, 62), (14.1, 57), (29.0, 55), (29.6, 50), (44.5, 63)):
        mix_into(plucks, koto(rng, note, 0.7, 3.0, cold), at, 0.4)
    return seconds, [(hum, 0.2, 0.0), (phrases, 0.6, 0.25), (plucks, 0.45, -0.3)]


def calm_part(rng, cold):
    """After a game over: slow broken chords on the koto, a breath of flute, the drone."""
    hum = drone(rng, LOOP, cold)
    plucks = zeros(LOOP)
    chords = [[50, 57, 62, 63], [43, 55, 58, 62], [45, 57, 62, 64 - 1], [50, 57, 62, 69]]
    for index in range(8):
        chord = chords[index % 4]
        at = index * 4.8
        for k, note in enumerate(chord):
            mix_into(plucks, koto(rng, note, 0.75 - 0.08 * k, 3.2, cold), humanise(rng, at + k * 0.32, 0.02), 0.45)
    line = flute(rng, [(62, 3.0), (63, 1.5), (62, 4.0)], breath=0.28, cold=cold)
    phrases = zeros(LOOP)
    mix_into(phrases, line, 20.0, 0.4)
    return [(hum, 0.16, 0.0), (plucks, 0.7, -0.15), (phrases, 0.45, 0.25)]


def load_wood_hits():
    """Heavy dark wooden knocks (Sonniss GDC 2026, 344 Audio "Haunting Ambiences Vol. 3"), for the big drum's barrel."""
    hits = []
    folder = os.path.join(ROOT, "SoundDownloads", "sonniss")
    found = None
    for base, _, files in os.walk(folder):
        for name in files:
            if "Vampire's Prison" in name and name.endswith(".wav") and not name.startswith("._"):
                found = os.path.join(base, name)
    if not found:
        return hits
    for start in (2.26, 13.30, 20.86, 27.28):
        raw = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(start - 0.005), "-t", "0.35", "-i", found,
                              "-af", "lowpass=f=1800,afade=t=out:st=0.2:d=0.15", "-ac", "1", "-ar", str(SR),
                              "-f", "f32le", "-"], check=True, capture_output=True).stdout
        samples = array.array("f", raw)
        peak = max(abs(v) for v in samples) or 1.0
        hits.append(array.array("f", (v / peak for v in samples)))
    return hits


def main():
    level = 1
    only = None
    args = sys.argv[1:]
    for i, arg in enumerate(args):
        if arg == "--level":
            level = int(args[i + 1])
        if arg == "--only":
            only = set(args[i + 1].split(","))
    cold = level == 2
    os.makedirs(OUT, exist_ok=True)
    rng = random.Random(1225 + level)
    suffix = "_L%d" % level
    print("Level %d score%s:" % (level, " (cold)" if cold else ""))
    with tempfile.TemporaryDirectory() as work:
        ir = os.path.join(work, "hall.f32")
        make_ir(ir, 4.5 if cold else 3.2, 3.6 if cold else 2.4, cold, 7 + level)

        def want(name):
            return only is None or name in only

        if want("Bed"):
            seconds, stems = bed_part(rng, cold)
            render("M_Bed" + suffix, stems, seconds, ir, 0.5 if cold else 0.42, -25.0, work, lowpass=9000)
        if want("Koto"):
            render("M_Koto" + suffix, [(koto_part(rng, cold), 0.8, -0.2)], LOOP, ir, 0.4 if cold else 0.3, -26.0, work)
        if want("Drums") or want("Pulse"):
            drums, pulse = drum_parts(rng, load_wood_hits(), cold)
            if want("Drums"):
                render("M_Drums" + suffix, [(drums, 0.8, 0.0)], LOOP, ir, 0.3 if cold else 0.22, -22.0, work,
                       lowpass=5000 if cold else 9000)
            if want("Pulse"):
                render("M_Pulse" + suffix, [(pulse, 0.8, 0.0)], LOOP, ir, 0.3 if cold else 0.25, -25.0, work, lowpass=4000)
        if want("Tension"):
            shimes, high, rumble = tension_part(rng, cold)
            render("M_Tension" + suffix, [(shimes, 1.0, 0.25), (high, 0.4, -0.25), (rumble, 0.45, 0.0)], LOOP, ir,
                   0.35 if cold else 0.28, -25.0, work, highpass=30)
        if want("Calm"):
            render("M_Calm" + suffix, calm_part(rng, cold), LOOP, ir, 0.5 if cold else 0.42, -25.0, work, lowpass=8000)


if __name__ == "__main__":
    main()
