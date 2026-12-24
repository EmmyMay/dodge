"""
Renders what a round of Level 1 (or 2) sounds like as the music builds, without running the game: the title, get
ready, the waves and breathers, the victory duck, the results, then a game over. The layer levels follow the same
rules as ADodgeMusic::Tick (DodgeMusic.cpp: intensity from the wave's difficulty, weapons in the air and the
multiplier; the same fades), at the same master level (ADodgeMusic::BaseVolume x the default music volume 0.8). A
sparse track of the game's own throws, clangs and whooshes at their in-game volumes is mixed in, to show the score
sits under the action.

Run:  python3 Tools/preview_music.py <out.wav> [--level 2] [--no-sfx]
"""

import array
import math
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MUSIC = os.path.join(ROOT, "SoundSource", "Music")
SOUNDS = os.path.join(ROOT, "SoundSource")
RATE = 100  # control rate for the fades
SR = 44100
LAYERS = ["Bed", "Pulse", "Koto", "Drums", "Tension", "Calm"]
MASTER = 0.62 * 0.8
WAVES = {1: [(25.0, 0.0, 0.3), (30.0, 0.25, 0.55), (35.0, 0.5, 0.8)],
         2: [(28.0, 0.15, 0.4), (32.0, 0.4, 0.62), (34.0, 0.52, 0.75), (42.0, 0.68, 0.95)]}


def smoothstep(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)


def timeline(level):
    """[(seconds, phase, wave index, wave seconds, start difficulty, end difficulty)] for one round, then a loss."""
    parts = [(12.0, "title", -1, 0, 0, 0), (2.5, "ready", -1, 0, 0, 0)]
    waves = WAVES[level]
    for index, (seconds, start, end) in enumerate(waves):
        parts.append((seconds, "wave", index, seconds, start, end))
        if index < len(waves) - 1:
            parts.append((4.0, "break", index, 0, 0, 0))
    parts += [(5.6, "victory", -1, 0, 0, 0), (8.0, "results", -1, 0, 0, 0), (16.0, "lost", -1, 0, 0, 0)]
    return parts, len(waves)


def automation(level):
    parts, wave_count = timeline(level)
    volume = [0.0] * len(LAYERS)
    intensity = 0.0
    curves = [array.array("f") for _ in LAYERS]
    events = []
    rhythm_start = None
    calm_start = None
    t_total = 0.0
    rng = random.Random(3)
    dt = 1.0 / RATE
    for seconds, phase, wave, wave_seconds, start, end in parts:
        steps = int(seconds * RATE)
        for step in range(steps):
            t = step * dt
            if phase in ("ready", "wave", "break") and rhythm_start is None:
                rhythm_start = t_total
            wanted = 0.0
            progress = 0.0
            if phase == "wave":
                progress = t / wave_seconds
                difficulty = start + (end - start) * progress
                in_air = int(1 + 4 * difficulty)
                multiplier = 1 + int(3 * progress)
                wanted = 0.1 + 0.85 * difficulty + min(0.12, 0.03 * in_air) + min(0.1, 0.025 * (multiplier - 1))
                # The game's throws and the odd acrobatic whoosh, for scale.
                if rng.random() < dt * (0.6 + 1.4 * difficulty):
                    events.append((t_total + t, "S_Throw_%d" % rng.randrange(5), 0.8 * 0.6))
                if rng.random() < dt * 0.35:
                    events.append((t_total + t, "S_Whoosh_%d" % rng.randrange(6), 0.8 * 0.9))
                if rng.random() < dt * 0.2:
                    events.append((t_total + t, "S_Clang_%d" % rng.randrange(5), 0.8 * 0.5))
            elif phase in ("ready", "break"):
                wanted = 0.12
            wanted = max(0.0, min(1.0, wanted))
            rise = 1.2 if wanted > intensity else 2.0
            intensity += (wanted - intensity) * (1.0 - math.exp(-dt / rise))
            in_round = phase in ("ready", "wave", "break")
            final = phase == "wave" and wave == wave_count - 1
            target = [0.0] * len(LAYERS)
            if phase == "title":
                target[0] = 1.0
            elif phase == "lost":
                target[5] = 1.0
                if calm_start is None:
                    calm_start = t_total
            elif phase == "results":
                target[0] = 0.75
            else:
                target[0] = 0.85 + (0.5 - 0.85) * intensity
                target[1] = max(0.3, smoothstep(0.05, 0.25, intensity)) if in_round else 0.0
                target[2] = smoothstep(0.28, 0.5, intensity) if in_round else 0.0
                target[3] = smoothstep(0.48, 0.72, intensity) if in_round else 0.0
                target[4] = smoothstep(0.0, 0.2, progress) * (0.6 + 0.4 * intensity) if final else 0.0
            if phase == "victory":
                target = [0.25, 0.0, 0.0, 0.0, 0.0, 0.0]
            for layer in range(len(LAYERS)):
                rising = target[layer] > volume[layer]
                tau = (2.5 if layer == 5 else 1.4) if rising else (0.5 if phase in ("lost", "victory") else 1.1)
                volume[layer] += (target[layer] - volume[layer]) * (1.0 - math.exp(-dt / tau))
                curves[layer].append(volume[layer] * MASTER)
        t_total += seconds
    return curves, t_total, rhythm_start, calm_start, events


def main():
    out = sys.argv[1]
    level = 2 if "--level" in sys.argv and sys.argv[sys.argv.index("--level") + 1] == "2" else 1
    sfx = "--no-sfx" not in sys.argv
    curves, total, rhythm_start, calm_start, events = automation(level)
    with tempfile.TemporaryDirectory() as work:
        inputs, chains = [], []
        n = 0
        for layer, name in enumerate(LAYERS):
            path = os.path.join(MUSIC, "M_%s_L%d.wav" % (name, level))
            if not os.path.exists(path):
                continue
            env = os.path.join(work, name + ".f32")
            with open(env, "wb") as f:
                f.write(curves[layer].tobytes())
            start = 0.0 if name == "Bed" else (calm_start if name == "Calm" else rhythm_start)
            inputs += ["-stream_loop", "-1", "-i", path, "-f", "f32le", "-ar", str(RATE), "-ac", "1", "-i", env]
            a, e = n, n + 1
            n += 2
            chains.append("[%d:a]atrim=duration=%.3f,adelay=%d:all=1,apad=whole_dur=%.3f,atrim=duration=%.3f[m%d]"
                          % (a, total - start, int(start * 1000), total, total, layer))
            chains.append("[%d:a]aresample=%d,pan=stereo|c0=c0|c1=c0,atrim=duration=%.3f[e%d]" % (e, SR, total, layer))
            chains.append("[m%d][e%d]amultiply[v%d]" % (layer, layer, layer))
        voices = ["[v%d]" % layer for layer in range(len(LAYERS)) if ("[v%d]" % layer) in "".join(chains)]
        if sfx:
            for index, (at, name, volume) in enumerate(events):
                inputs += ["-i", os.path.join(SOUNDS, name + ".wav")]
                chains.append("[%d:a]volume=%.3f,adelay=%d:all=1,pan=stereo|c0=c0|c1=c0[x%d]" % (n, volume, int(at * 1000), index))
                voices.append("[x%d]" % index)
                n += 1
        graph = ";".join(chains) + ";%samix=inputs=%d:normalize=0:duration=longest,atrim=duration=%.3f[out]" % (
            "".join(voices), len(voices), total)
        subprocess.run(["ffmpeg", "-v", "error", "-y"] + inputs + ["-filter_complex", graph, "-map", "[out]",
                        "-ar", str(SR), "-c:a", "pcm_s16le", out], check=True)
    parts, _ = timeline(level)
    clock = 0.0
    for seconds, phase, wave, *_ in parts:
        print("  %6.1f s  %s%s" % (clock, phase, " %d" % (wave + 1) if phase in ("wave", "break") else ""))
        clock += seconds
    print("Wrote %s (%.0f s)" % (out, total))


if __name__ == "__main__":
    main()
