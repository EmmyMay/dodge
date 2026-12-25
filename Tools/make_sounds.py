"""
Makes Dodge's sound effects from scratch (noise, tones and filters; no samples), as 16-bit mono WAV files in
Dodge/SoundSource/. Tools/import_sounds.py then brings them into the project as /Game/Dodge/Sounds/S_*.

Run with any Python 3:  python3 Tools/make_sounds.py
The random seed is fixed, so the same files come out every time.
"""

import math
import os
import random
import struct
import wave

RATE = 44100
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "SoundSource")
rng = random.Random(7)


# ---- Building blocks ------------------------------------------------------------------------

def silence(seconds):
    return [0.0] * int(seconds * RATE)


def noise(seconds):
    return [rng.uniform(-1.0, 1.0) for _ in range(int(seconds * RATE))]


def tone(seconds, freq, freq_end=None, phase=0.0):
    """A sine wave, gliding from freq to freq_end."""
    freq_end = freq if freq_end is None else freq_end
    count = int(seconds * RATE)
    out = []
    for i in range(count):
        f = freq + (freq_end - freq) * (i / max(1, count - 1))
        phase += 2.0 * math.pi * f / RATE
        out.append(math.sin(phase))
    return out


def lowpass(samples, cutoff, cutoff_end=None):
    """One-pole low-pass, its cutoff (Hz) gliding from cutoff to cutoff_end."""
    cutoff_end = cutoff if cutoff_end is None else cutoff_end
    out, y, count = [], 0.0, len(samples)
    for i, x in enumerate(samples):
        c = cutoff + (cutoff_end - cutoff) * (i / max(1, count - 1))
        a = 1.0 - math.exp(-2.0 * math.pi * c / RATE)
        y += a * (x - y)
        out.append(y)
    return out


def highpass(samples, cutoff):
    low = lowpass(samples, cutoff)
    return [x - l for x, l in zip(samples, low)]


def bandpass(samples, low, high, low_end=None, high_end=None):
    return highpass(lowpass(samples, high, high_end), low if low_end is None else (low + low_end) * 0.5)


def envelope(samples, attack, decay, curve=3.0):
    """Rises over attack seconds, then falls away over decay seconds (curve: how fast it falls)."""
    out, count = [], len(samples)
    attack_n, decay_n = max(1, int(attack * RATE)), max(1, int(decay * RATE))
    for i, x in enumerate(samples):
        if i < attack_n:
            g = i / attack_n
        else:
            g = max(0.0, 1.0 - (i - attack_n) / decay_n) ** curve
        out.append(x * g)
    return out


def swell(samples, peak=0.5, curve=2.0):
    """Rises to its loudest at peak (0..1 of the length), then fades: the shape of a whoosh."""
    out, count = [], len(samples)
    for i, x in enumerate(samples):
        t = i / max(1, count - 1)
        g = (t / peak) if t < peak else (1.0 - (t - peak) / (1.0 - peak))
        out.append(x * max(0.0, g) ** curve)
    return out


def mix(*tracks):
    length = max(len(t) for t, _ in tracks)
    out = [0.0] * length
    for track, gain in tracks:
        for i, x in enumerate(track):
            out[i] += x * gain
    return out


def ring(seconds, partials, decay):
    """A struck-metal sound: several inharmonic partials (freq, gain), each dying away."""
    count = int(seconds * RATE)
    out = [0.0] * count
    for freq, gain in partials:
        phase = rng.uniform(0, 2 * math.pi)
        for i in range(count):
            t = i / RATE
            out[i] += gain * math.sin(phase + 2 * math.pi * freq * t) * math.exp(-t * decay * (1.0 + freq / 3000.0))
    return out


WRITTEN = []


def save(name, samples, peak=0.89):
    """Normalises to peak, adds 3 ms fades so nothing clicks, and writes SoundSource/name.wav."""
    fade = int(0.003 * RATE)
    for i in range(min(fade, len(samples))):
        samples[i] *= i / fade
        samples[-1 - i] *= i / fade
    top = max(1e-9, max(abs(x) for x in samples))
    os.makedirs(OUT, exist_ok=True)
    with wave.open(os.path.join(OUT, name + ".wav"), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(b"".join(struct.pack("<h", int(32767 * x * peak / top)) for x in samples))
    print("%-16s %.2f s" % (name, len(samples) / RATE))
    WRITTEN.append(name)


# ---- The sounds -----------------------------------------------------------------------------

# A thrower lets a weapon go: a short, bright swish.
save("S_Throw", swell(bandpass(noise(0.28), 900, 5200, 1800, 2400), peak=0.25, curve=1.6))

# A thrower winds up: a quick blade-draw shing.
save("S_Draw", mix(
    (envelope(bandpass(noise(0.32), 3000, 9000), 0.02, 0.3, 2.0), 0.6),
    (envelope(ring(0.32, [(2630, 0.5), (4210, 0.3), (5870, 0.2)], 9.0), 0.005, 0.32, 1.0), 0.4)))

# A weapon flies past close by: a fast zip that drops in pitch as it passes.
save("S_NearMiss", swell(lowpass(highpass(noise(0.34), 700), 7000, 1400), peak=0.45, curve=2.2))

# The player jumps: a soft, short cloth swish.
save("S_Jump", swell(bandpass(noise(0.22), 300, 2600), peak=0.3, curve=1.8))

# Flips, the corkscrew and the cartwheel: a big body whoosh.
save("S_Whoosh", swell(lowpass(highpass(noise(0.5), 180), 900, 3200), peak=0.55, curve=2.0))

# Feet back on the floor: a low thud with a little grit.
save("S_Land", mix(
    (envelope(tone(0.2, 95, 55), 0.002, 0.18, 2.5), 1.0),
    (envelope(lowpass(noise(0.2), 2200), 0.001, 0.07, 2.0), 0.35)))

# A dive roll: shoulder hits the floor, then a short tumble.
save("S_Roll", mix(
    (envelope(tone(0.5, 85, 50), 0.003, 0.25, 2.5), 0.9),
    (envelope(lowpass(noise(0.5), 1300), 0.04, 0.45, 1.5), 0.45),
    (silence(0.18) + envelope(tone(0.32, 70, 45), 0.003, 0.2, 2.5), 0.6)))

# A slide: rough scrape along the floor that fades as it slows.
grit = [x * (1.0 if rng.random() < 0.3 else 0.35) for x in noise(0.85)]
save("S_Slide", envelope(bandpass(grit, 500, 4200, 400, 1800), 0.03, 0.82, 1.4))

# A weapon hits the player: heavy thump plus a metallic bite.
save("S_Hit", mix(
    (envelope(tone(0.45, 120, 45), 0.002, 0.4, 2.2), 1.0),
    (envelope(lowpass(noise(0.45), 3500), 0.001, 0.12, 2.0), 0.6),
    (ring(0.45, [(523, 0.5), (1371, 0.4), (2211, 0.3), (3307, 0.2)], 7.0), 0.35)))

# A weapon strikes a wall: a bright clang.
save("S_Clang", mix(
    (ring(0.42, [(1180, 0.5), (2730, 0.45), (4130, 0.3), (6050, 0.15)], 8.0), 1.0),
    (envelope(highpass(noise(0.42), 2500), 0.001, 0.03, 2.0), 0.5)))

# Style points: a two-note chime (the game raises its pitch with the combo).
save("S_Style", mix(
    (envelope(tone(0.5, 1319), 0.003, 0.45, 2.2), 0.6),
    (silence(0.06) + envelope(tone(0.44, 1976), 0.003, 0.4, 2.2), 0.5),
    (envelope(tone(0.5, 2637), 0.003, 0.2, 2.5), 0.15)))

# Focus on: time sinks. Focus off: time snaps back.
save("S_FocusIn", mix(
    (envelope(tone(0.6, 420, 70), 0.01, 0.58, 1.2), 0.8),
    (swell(lowpass(noise(0.6), 1400, 200), peak=0.2, curve=1.5), 0.4)))
save("S_FocusOut", mix(
    (envelope(tone(0.35, 90, 380), 0.01, 0.33, 1.4), 0.7),
    (swell(lowpass(noise(0.35), 300, 2400), peak=0.6, curve=1.5), 0.4)))

# Out of lives: a deep boom with a falling tone.
save("S_GameOver", mix(
    (envelope(tone(1.6, 70, 32), 0.005, 1.5, 2.0), 1.0),
    (envelope(lowpass(noise(1.6), 900, 150), 0.002, 0.9, 2.0), 0.5),
    (envelope(tone(1.6, 330, 165), 0.05, 1.5, 1.6), 0.35)))

# Start or restart a round: a quick rising blip.
save("S_Start", mix(
    (envelope(tone(0.18, 660, 990), 0.003, 0.17, 1.8), 0.7),
    (silence(0.09) + envelope(tone(0.2, 1320), 0.003, 0.19, 2.0), 0.5)))


# Clean and level what was written: Tools/make_real_sounds.py master() (silence, clicks, and the loudness from its MIX
# table, the one place every sound's level is set).
import sys  # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_real_sounds  # noqa: E402
for written in WRITTEN:
    make_real_sounds.master(os.path.join(OUT, written + ".wav"), True)
