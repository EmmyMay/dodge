"""
Prints where the events are in a recording, so they can be cut out without listening: a loudness envelope and,
for each event (a stretch louder than the floor), its start, length, peak, how bright it is (zero crossings) and
how voiced it is (autocorrelation: breath ~0.2, a voiced grunt 0.6+).

Run with the recordings treated as data:  python3 -I Tools/probe_sound.py <file.wav> [threshold_db] [start] [length]
"""

import array
import math
import subprocess
import sys

RATE = 16000


def decode(path, start=None, length=None):
    command = ["ffmpeg", "-v", "error"]
    if start is not None:
        command += ["-ss", str(start)]
    if length is not None:
        command += ["-t", str(length)]
    command += ["-i", path, "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"]
    raw = subprocess.run(command, check=True, capture_output=True).stdout
    return array.array("h", raw)


def db(value):
    return 20.0 * math.log10(max(value, 1e-9))


def voicing(chunk):
    """Best normalised autocorrelation for pitches 70-400 Hz."""
    if len(chunk) < 800:
        return 0.0
    chunk = chunk[:2400]
    energy = sum(s * s for s in chunk) or 1
    best = 0.0
    for lag in range(RATE // 400, RATE // 70, 2):
        acc = sum(chunk[i] * chunk[i + lag] for i in range(0, len(chunk) - lag, 2)) * 2
        best = max(best, acc / energy)
    return best


def main():
    path = sys.argv[1]
    threshold = float(sys.argv[2]) if len(sys.argv) > 2 else -38.0
    start = float(sys.argv[3]) if len(sys.argv) > 3 else None
    length = float(sys.argv[4]) if len(sys.argv) > 4 else None
    samples = decode(path, start, length)
    offset = start or 0.0
    hop = RATE // 50  # 20 ms
    levels = []
    for i in range(0, len(samples) - hop, hop):
        chunk = samples[i:i + hop]
        rms = math.sqrt(sum(s * s for s in chunk) / hop) / 32768.0
        levels.append(db(rms))
    print("%s: %.2f s, loudest 20 ms %.1f dB" % (path.split("/")[-1], len(samples) / RATE, max(levels) if levels else -99))
    # Envelope, one character per 100 ms.
    line = ""
    for i in range(0, len(levels), 5):
        level = max(levels[i:i + 5])
        line += " .:-=+*#%@"[max(0, min(9, int((level + 60) / 6)))]
    for i in range(0, len(line), 100):
        print("  %6.1f s |%s|" % (offset + i / 10.0, line[i:i + 100]))
    # Events.
    events = []
    current = None
    for i, level in enumerate(levels):
        if level > threshold:
            if current is None:
                current = [i, i]
            current[1] = i
        elif current is not None and i - current[1] > 4:
            events.append(current)
            current = None
    if current is not None:
        events.append(current)
    for first, last in events:
        a, b = first * hop, (last + 1) * hop
        chunk = samples[a:b]
        peak = max(abs(s) for s in chunk) / 32768.0
        crossings = sum(1 for j in range(1, len(chunk)) if (chunk[j - 1] < 0) != (chunk[j] < 0))
        zcr = crossings / max(1e-6, len(chunk) / RATE) / 2.0
        loud = max(range(first, last + 1), key=lambda k: levels[k])
        v = voicing(samples[loud * hop - hop: loud * hop + 3 * hop])
        print("  event %6.2f s  len %.2f  peak %5.1f dB  loudest at %+.2f  bright %5.0f Hz  voiced %.2f" % (
            offset + a / RATE, (b - a) / RATE, db(peak), (loud - first) * hop / RATE, zcr, v))


if __name__ == "__main__":
    main()
