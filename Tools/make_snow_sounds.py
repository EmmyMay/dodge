"""
Level 2's sounds, as 16-bit mono WAVs in SoundSource/Level2 (plain python3; the seed is fixed):

  S_SnowStep_0..4   the recorded footsteps (S_Footstep_N) muffled, with the crunch of packed snow under them
  S_SnowLand_0..2   the recorded landings (S_Land_N) muffled, with a longer, heavier crunch
  S_IceCreak_0..1   ice under strain: a stick-slip creak, slowing and rising, and a crack at the end
  S_IceShatter_0..2 an icicle bursting on stone: a thump, a bright crash and glassy tinkles dying away

Then import them with Tools/import_snow_sounds.py (into /Game/Dodge/Level2/Sounds).
"""

import math
import os
import random
import struct
import wave

RATE = 44100
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "SoundSource")
OUT = os.path.join(SOURCE, "Level2")
rng = random.Random(29)


def read(name):
    with wave.open(os.path.join(SOURCE, name), "rb") as f:
        n = f.getnframes()
        data = f.readframes(n)
        width, channels = f.getsampwidth(), f.getnchannels()
    samples = struct.unpack("<%dh" % (len(data) // 2), data)
    if channels == 2:
        samples = [(samples[i] + samples[i + 1]) * 0.5 for i in range(0, len(samples), 2)]
    return [s / 32768.0 for s in samples]


def write(name, samples, peak=0.85):
    os.makedirs(OUT, exist_ok=True)
    top = max(1e-6, max(abs(s) for s in samples))
    k = peak / top
    # A short fade at each end so nothing clicks.
    fade = int(0.004 * RATE)
    out = []
    for i, s in enumerate(samples):
        g = min(1.0, i / fade, (len(samples) - 1 - i) / fade)
        out.append(int(max(-1.0, min(1.0, s * k * g)) * 32767))
    with wave.open(os.path.join(OUT, name + ".wav"), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(struct.pack("<%dh" % len(out), *out))
    print("wrote", name, "%.2fs" % (len(samples) / RATE))


def lowpass(samples, cutoff):
    a = 1.0 - math.exp(-2.0 * math.pi * cutoff / RATE)
    y, out = 0.0, []
    for x in samples:
        y += a * (x - y)
        out.append(y)
    return out


def highpass(samples, cutoff):
    return [x - l for x, l in zip(samples, lowpass(samples, cutoff))]


def resonator(samples, freq, q):
    """A two-pole band-pass ringing at freq."""
    w = 2 * math.pi * freq / RATE
    r = math.exp(-w / (2 * q))
    a1, a2 = 2 * r * math.cos(w), -r * r
    y1 = y2 = 0.0
    out = []
    for x in samples:
        y = x * (1 - r) + a1 * y1 + a2 * y2
        y2, y1 = y1, y
        out.append(y)
    return out


def mix_into(dest, src, at, gain=1.0):
    start = int(at * RATE)
    if len(dest) < start + len(src):
        dest.extend([0.0] * (start + len(src) - len(dest)))
    for i, s in enumerate(src):
        dest[start + i] += s * gain


def crunch(seconds, density, bright=4200.0):
    """Packed snow giving way: a dense patter of tiny clicks, swelling then dying away."""
    n = int(seconds * RATE)
    out = [0.0] * n
    t = 0.0
    while t < seconds:
        env = math.sin(math.pi * min(1.0, t / seconds)) ** 0.7
        t += rng.expovariate(density * (0.3 + env))
        i = int(t * RATE)
        if i >= n - 200:
            break
        amp = rng.uniform(0.2, 1.0) * env
        length = rng.randint(20, 140)
        for k in range(length):
            out[i + k] += amp * rng.uniform(-1, 1) * (1 - k / length) ** 2
    out = highpass(out, 900.0)
    return lowpass(out, bright)


def snow_steps():
    for n in range(5):
        base = lowpass(read("S_Footstep_%d.wav" % n), 900.0)
        sound = [s * 0.55 for s in base]
        mix_into(sound, crunch(rng.uniform(0.16, 0.24), 900.0), 0.004, 0.9)
        write("S_SnowStep_%d" % n, sound)
    for n in range(3):
        base = lowpass(read("S_Land_%d.wav" % n), 700.0)
        sound = [s * 0.7 for s in base]
        mix_into(sound, crunch(rng.uniform(0.28, 0.36), 1300.0, 3600.0), 0.0, 1.0)
        write("S_SnowLand_%d" % n, sound)


def creak(seed):
    """Stick-slip: pulses through a couple of wooden-icy resonances, their rate slowing and pitch rising."""
    r = random.Random(seed)
    seconds = 0.85
    pulses = [0.0] * int(seconds * RATE)
    t = 0.02
    while t < seconds - 0.12:
        f = t / seconds
        rate = 70.0 - 40.0 * f + r.uniform(-8, 8)
        i = int(t * RATE)
        pulses[i] += r.uniform(0.6, 1.0) * (0.4 + 0.6 * math.sin(math.pi * f))
        t += 1.0 / rate
    body = [0.0] * len(pulses)
    for freq, q, g in ((420.0 * r.uniform(0.9, 1.1), 18.0, 1.0), (1150.0 * r.uniform(0.9, 1.1), 22.0, 0.6), (2900.0, 14.0, 0.25)):
        ring = resonator(pulses, freq, q)
        body = [b + s * g for b, s in zip(body, ring)]
    # The crack at the end: a sharp broadband snap.
    snap = [r.uniform(-1, 1) * math.exp(-k / (0.006 * RATE)) for k in range(int(0.05 * RATE))]
    snap = highpass(snap, 1500.0)
    mix_into(body, [s * 3.0 for s in snap], seconds - 0.1, 1.0)
    return body


def shatter(seed):
    r = random.Random(seed)
    seconds = 1.1
    n = int(seconds * RATE)
    out = [0.0] * n
    # The thump of a heavy piece hitting stone.
    for i in range(int(0.18 * RATE)):
        t = i / RATE
        out[i] += 0.9 * math.sin(2 * math.pi * (95 - 120 * t) * t) * math.exp(-t / 0.05)
    # The crash: bright noise, quick.
    crash = [r.uniform(-1, 1) * math.exp(-(i / RATE) / 0.07) for i in range(int(0.4 * RATE))]
    crash = highpass(crash, 2200.0)
    mix_into(out, crash, 0.0, 0.9)
    # Tinkles: glassy pings scattering after it, each a sine with a fast decay.
    for k in range(60):
        at = r.expovariate(9.0)
        if at > seconds - 0.1:
            continue
        freq = r.uniform(2600, 9500)
        decay = r.uniform(0.015, 0.06)
        amp = r.uniform(0.08, 0.35) * math.exp(-at / 0.35)
        ping = [amp * math.sin(2 * math.pi * freq * (i / RATE)) * math.exp(-(i / RATE) / decay) for i in range(int(decay * 6 * RATE))]
        mix_into(out, ping, at, 1.0)
    return out[:n]


snow_steps()
for k in range(2):
    write("S_IceCreak_%d" % k, creak(100 + k), peak=0.7)
for k in range(3):
    write("S_IceShatter_%d" % k, shatter(200 + k))
