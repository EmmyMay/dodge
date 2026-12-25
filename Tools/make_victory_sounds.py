"""
Makes the level-clear sounds from scratch (no samples), as 16-bit mono WAV files in Dodge/SoundSource/Victory/:
  S_Victory  the sting as the last wave ends: a taiko hit, a rising koto run and a ringing bell over a shimmer.
  S_Star     the chime of one star landing on the celebration screen.
Tools/import_victory_sounds.py brings just these two into /Game/Dodge/Sounds (EDodgeSound::Victory and ::Star).

Run with any Python 3:  python3 Tools/make_victory_sounds.py
The random seed is fixed, so the same files come out every time.
"""

import math
import os
import random
import struct
import wave

RATE = 44100
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "SoundSource", "Victory")
rng = random.Random(11)


def noise(seconds):
    return [rng.uniform(-1.0, 1.0) for _ in range(int(seconds * RATE))]


def lowpass(samples, cutoff, cutoff_end=None):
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


def pluck(seconds, freq, brightness=0.5, decay=0.996):
    """A plucked string (Karplus-Strong): a koto note."""
    period = max(2, int(RATE / freq))
    buf = [rng.uniform(-1.0, 1.0) for _ in range(period)]
    buf = lowpass(buf, 1200 + 9000 * brightness)
    out = []
    for i in range(int(seconds * RATE)):
        j = i % period
        nxt = buf[(j + 1) % period]
        value = buf[j]
        buf[j] = decay * 0.5 * (value + nxt)
        out.append(value)
    return out


def bell(seconds, freq, decay=2.2):
    """A small temple bell: inharmonic partials, the high ones dying first."""
    partials = [(1.0, 1.0), (2.76, 0.45), (5.4, 0.25), (8.93, 0.12), (1.003, 0.6)]
    out = [0.0] * int(seconds * RATE)
    for ratio, gain in partials:
        f = freq * ratio
        phase = rng.uniform(0, 2 * math.pi)
        rate = decay * (1.0 + ratio * 0.35)
        for i in range(len(out)):
            t = i / RATE
            out[i] += gain * math.sin(phase + 2 * math.pi * f * t) * math.exp(-t * rate)
    return out


def taiko(seconds):
    """A big drum: a low thump that falls in pitch, and the slap of the skin."""
    out = []
    phase = 0.0
    for i in range(int(seconds * RATE)):
        t = i / RATE
        f = 52.0 + 70.0 * math.exp(-t * 18.0)
        phase += 2 * math.pi * f / RATE
        out.append(math.sin(phase) * math.exp(-t * 4.5))
    slap = lowpass(noise(0.08), 1800)
    for i, x in enumerate(slap):
        out[i] += 0.5 * x * math.exp(-i / RATE * 40.0)
    return out


def shimmer(seconds):
    """Airy high noise swelling up and away, like light."""
    hiss = highpass(noise(seconds), 5000)
    count = len(hiss)
    return [x * math.sin(math.pi * i / count) ** 2 for i, x in enumerate(hiss)]


def place(track, sound, at, gain):
    start = int(at * RATE)
    for i, x in enumerate(sound):
        if start + i < len(track):
            track[start + i] += x * gain


WRITTEN = []


def save(name, samples, peak=0.89):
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
    print("%-12s %.2f s" % (name, len(samples) / RATE))
    WRITTEN.append(name)


# The sting: the drum lands, the koto runs up a pentatonic scale (D, E, A, B, D), and a bell rings out on top of it.
length = 2.6
sting = [0.0] * int(length * RATE)
place(sting, taiko(1.2), 0.0, 0.9)
place(sting, taiko(1.0), 0.16, 0.45)
for index, freq in enumerate([587.3, 659.3, 880.0, 987.8, 1174.7]):
    place(sting, pluck(1.8 - index * 0.15, freq, 0.55 + 0.08 * index), 0.05 + 0.075 * index, 0.42)
place(sting, pluck(1.6, 587.3 * 0.5, 0.4), 0.43, 0.35)
place(sting, bell(2.1, 1174.7, 1.6), 0.43, 0.32)
place(sting, bell(2.0, 1760.0, 2.2), 0.45, 0.14)
place(sting, shimmer(2.0), 0.3, 0.07)
save("S_Victory", sting)

# A star landing: one bright bell note with a touch of sparkle.
chime = [0.0] * int(0.9 * RATE)
place(chime, bell(0.9, 1567.98, 3.4), 0.0, 0.7)
place(chime, bell(0.6, 2349.3, 5.0), 0.0, 0.2)
place(chime, shimmer(0.35), 0.0, 0.05)
save("S_Star", chime)


# Clean and level what was written: Tools/make_real_sounds.py master() (silence, clicks, and the loudness from its MIX
# table, the one place every sound's level is set).
import sys  # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_real_sounds  # noqa: E402
for written in WRITTEN:
    make_real_sounds.master(os.path.join(OUT, written + ".wav"), True)
