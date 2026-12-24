"""
Builds Dodge's world sounds from real recordings (22 Dec 2026), replacing the synthesized ones for everything the
body, the weapons and the arena make. The interface sounds (Start, Style, Focus, GameOver) still come from
Tools/make_sounds.py.

Each sound is a mix of layers (a recording, its level, its delay, and how it is pitched or stretched), and each has
several takes: the game picks one at random each time, so repeats don't sound copied. Every take is levelled to the
same loudness; the game's calls set the mix.

Sources, unpacked into Dodge/SoundDownloads/ (one folder each, not in git):
  sonniss/  Sonniss "GDC 2026 Game Audio Bundle" (royalty-free, no attribution required)  https://gdc.sonniss.com
            Body punches, blade swings and impacts, sword cuts, wood impacts, cloth foley, breaths, meadow wind.
  impact/   Kenney "Impact Sounds" (CC0)           https://kenney.nl/assets/impact-sounds
  rpg/      Kenney "RPG Audio" (CC0)                https://kenney.nl/assets/rpg-audio
Nothing here needs a credit; the title screen thanks Sonniss and Kenney anyway.

Needs ffmpeg. Run:  python3 Tools/make_real_sounds.py
Writes Dodge/SoundSource/S_<Sound>_<take>.wav (and S_Wind.wav); then run Tools/import_sounds.py.
"""

import array
import glob
import math
import os
import random
import subprocess
import sys
import tempfile
import wave

DODGE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(DODGE, "SoundDownloads")
OUT = os.path.join(DODGE, "SoundSource")
RATE = 44100
rng = random.Random(11)


def path(pack, name):
    """A file in one of the packs, wherever its zip put it."""
    hits = [p for p in glob.glob(os.path.join(SRC, pack, "**", name), recursive=True) if "/._" not in p]
    if not hits:
        sys.exit("Missing " + pack + "/" + name)
    return hits[0]


def impact(name):
    return path("impact", name + ".ogg")


def rpg(name):
    return path("rpg", name + ".ogg")


def son(key):
    """A file in the Sonniss bundle, by a unique part of its name."""
    hits = [p for p in glob.glob(os.path.join(SRC, "sonniss", "**", "*.wav"), recursive=True) if key in p and "/._" not in p]
    if len(hits) != 1:
        sys.exit("Sonniss %s: %d matches" % (key, len(hits)))
    return hits[0]


def layer(file, gain_db=0.0, delay=0.0, pitch=1.0, stretch=1.0, lowpass=None, highpass=None, fade_out=None, trim=None,
          fade_in=None):
    """
    One recording in a mix. pitch changes pitch and length together (like a tape sped up); stretch changes length only.
    trim is (start, length) in seconds: one event cut out of a longer recording. fade_in (seconds) softens a cut that
    starts mid-sound.
    """
    return dict(file=file, gain_db=gain_db, delay=delay, pitch=pitch, stretch=stretch, lowpass=lowpass,
                highpass=highpass, fade_out=fade_out, trim=trim, fade_in=fade_in)


def render(name, layers, target_db=-18.0, tail=0.05):
    inputs, chains = [], []
    for index, item in enumerate(layers):
        inputs += ["-i", item["file"]]
        filters = []
        if item["trim"]:
            start, length = item["trim"]
            filters.append("atrim=start=%.3f:duration=%.3f,asetpts=PTS-STARTPTS" % (start, length))
            filters.append("afade=t=out:st=%.3f:d=0.04" % max(0.0, length - 0.04))
        if item.get("fade_in"):
            filters.append("afade=t=in:st=0:d=%.3f" % item["fade_in"])
        filters.append("aformat=sample_rates=%d:channel_layouts=mono" % RATE)
        if item["pitch"] != 1.0:
            filters.append("asetrate=%d,aresample=%d" % (int(RATE * item["pitch"]), RATE))
        stretch = item["stretch"]  # length factor: atempo is its inverse, 0.5 to 2 per filter
        while stretch > 2.0:
            filters.append("atempo=0.5")
            stretch /= 2.0
        if stretch != 1.0:
            filters.append("atempo=%.4f" % (1.0 / stretch))
        if item["highpass"]:
            filters.append("highpass=f=%d" % item["highpass"])
        if item["lowpass"]:
            filters.append("lowpass=f=%d" % item["lowpass"])
        if item["fade_out"]:
            filters.append("afade=t=out:st=0:d=%.3f" % item["fade_out"])
        filters.append("volume=%.2fdB" % item["gain_db"])
        if item["delay"] > 0:
            filters.append("adelay=%d" % int(item["delay"] * 1000))
        chains.append("[%d:a]%s[l%d]" % (index, ",".join(filters), index))
    mix = "".join("[l%d]" % i for i in range(len(layers)))
    graph = ";".join(chains) + ";%samix=inputs=%d:duration=longest:normalize=0,apad=pad_dur=%.2f[out]" % (
        mix, len(layers), tail)
    with tempfile.TemporaryDirectory() as work:
        raw = os.path.join(work, "raw.wav")
        subprocess.run(["ffmpeg", "-v", "error", "-y"] + inputs + ["-filter_complex", graph, "-map", "[out]",
                        "-ac", "1", "-ar", str(RATE), "-c:a", "pcm_s16le", raw], check=True)
        level(raw, os.path.join(OUT, name + ".wav"), target_db)


def level(source, destination, target_db, peak_db=-1.0):
    """Sets the loudness of the loud part (RMS over the loudest 100 ms windows) to target_db, peaks no higher than peak_db."""
    with wave.open(source) as w:
        samples = array.array("h", w.readframes(w.getnframes()))
    if not samples:
        sys.exit("Empty mix for " + destination)
    window = RATE // 10
    energies = []
    for start in range(0, max(1, len(samples) - window + 1), window // 2):
        chunk = samples[start:start + window]
        energies.append(sum(s * s for s in chunk) / max(1, len(chunk)))
    energies.sort(reverse=True)
    loud = energies[:max(1, len(energies) // 4)]
    rms = math.sqrt(sum(loud) / len(loud)) / 32768.0
    peak = max(abs(s) for s in samples) / 32768.0
    gain = min(10 ** (target_db / 20.0) / max(rms, 1e-6), 10 ** (peak_db / 20.0) / max(peak, 1e-6))
    out = array.array("h", (max(-32767, min(32767, int(s * gain))) for s in samples))
    with wave.open(destination, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(out.tobytes())


def jitter(low, high):
    return rng.uniform(low, high)


def main():
    os.makedirs(OUT, exist_ok=True)
    for old in glob.glob(os.path.join(OUT, "S_*_*.wav")):
        os.remove(old)
    made = []

    def make(sound, takes):
        for take, layers in enumerate(takes):
            render("S_%s_%d" % (sound, take), layers)
        made.append("%s x%d" % (sound, len(takes)))

    steps = [impact("footstep_wood_%03d" % i) for i in range(5)]

    # Sonniss recordings, and where each single event sits in them (start, length in seconds).
    punch = son("4 x Punch, Body")
    punches = [(0.17, 0.45), (1.14, 0.5), (2.18, 0.45), (3.18, 0.5)]
    blade_hit = son("SWING IMPACTS Quick Heavy")  # 20 takes of a heavy weapon swung into a body: the thud part
    blade_hits = [(s + 0.12, 0.7) for s in (0.0, 3.02, 6.07, 9.06, 12.07, 15.05, 18.05, 21.01, 24.03, 27.0)]
    cut = son("Sword Slide Cuts")
    cuts = [(0.15, 0.5), (2.26, 0.5), (4.34, 0.5), (6.35, 0.5), (8.49, 0.55), (10.82, 0.6)]
    wood = son("Spear And Stick Impact")  # wooden knocks: the wooden arena floor
    woods = [(s, 0.35) for s in (0.0, 0.65, 1.32, 1.99, 2.58, 3.47, 4.38, 5.06, 6.48, 7.06, 7.90, 8.59)]
    breath = son("Panting Male 02 04")
    breaths = [(0.0, 0.4), (0.57, 0.33), (2.50, 0.5), (3.15, 0.33), (3.89, 0.5), (4.61, 0.4), (5.42, 0.45),
               (6.06, 0.33), (6.82, 0.45), (7.50, 0.32), (8.29, 0.48)]
    long_breath = (1.18, 0.95)
    scrape = son("SWING SCRAPE Swift Melee Weapon Swing")  # a long blade swung fast
    whip = son("WHIP Snap Crack 05")
    whips = [(0.12, 0.3), (0.42, 0.3)]
    metal_tap = son("Metal Old File Impact Tap")
    cloth = [(son("ClothMovement24"), (0.0, 0.92)), (son("ClothMovement24"), (1.42, 0.56)),
             (son("ClothMovement29"), (0.0, 1.28))]
    pat = son("SinglePats04")

    def cloth_layer(i, gain, **kw):
        file, span = cloth[i % len(cloth)]
        return layer(file, gain, trim=span, **kw)

    # Footsteps on the wooden floor (sneakers): a little duller and quieter than the raw steps.
    make("Footstep", [[layer(f, lowpass=5200, pitch=jitter(0.92, 1.02))] for f in steps])

    # Jump: the push-off on the boards and a flick of clothing. (No breath: the game breathes for him now, with
    # effort on the big moves and panting when he tires; see DodgeCharacterFeel.cpp.)
    make("Jump", [[layer(steps[i], 0, pitch=0.85, lowpass=4500),
                   layer(wood, -7, trim=woods[i], pitch=0.6, lowpass=2200),
                   cloth_layer(i, -5, delay=0.02, highpass=200)] for i in range(4)])

    # Whoosh, for flips and aerials: a long blade swing slowed right down to the size of a body turning in the air,
    # with clothes flapping.
    make("Whoosh", [[layer(scrape, 0, trim=(0.0, 0.72), pitch=jitter(0.5, 0.62), stretch=1.5, lowpass=3200, highpass=90),
                     cloth_layer(i, -3, delay=0.05, stretch=1.2)]
                    for i in range(6)])

    # Landing: both feet thumping onto the wooden boards a moment apart, and the clothes settling.
    make("Land", [[layer(wood, 0, trim=woods[i], pitch=0.5, lowpass=2400),
                   layer(wood, -3, delay=0.035, trim=woods[(i + 5) % 12], pitch=0.55, lowpass=2200),
                   layer(steps[i], -4, pitch=0.75, lowpass=3500),
                   layer(pat, -7, delay=0.02)] for i in range(5)])

    # Roll: a shoulder, then the back and hips going over the boards, with clothing.
    make("Roll", [[layer(wood, 0, trim=woods[i + 2], pitch=0.45, lowpass=1900),
                   layer(wood, -4, delay=0.28, trim=woods[(i + 6) % 12], pitch=0.45, lowpass=1800),
                   layer(wood, -8, delay=0.55, trim=woods[(i + 9) % 12], pitch=0.5, lowpass=1700),
                   cloth_layer(i, -2, delay=0.05, stretch=1.3)] for i in range(4)])

    # Slide: a thump down, then sneakers and joggers rubbing along the boards.
    make("Slide", [[layer(wood, -2, trim=woods[i], pitch=0.5, lowpass=2000),
                    layer(rpg("clothBelt" if i % 2 else "clothBelt2"), 0, delay=0.04, stretch=1.5, pitch=0.8,
                          lowpass=3000),
                    cloth_layer(i, -2, delay=0.15, stretch=1.3, pitch=0.85, fade_out=0.9),
                    layer(steps[i], -8, delay=0.02, stretch=2.0, pitch=0.6, lowpass=1800)] for i in range(4)])

    # A ninja draws a blade: steel sliding, then the small metal knock as it clears the sheath.
    make("Draw", [[layer(cut, 0, trim=cuts[i], pitch=1.25, highpass=900),
                   layer(rpg("drawKnife%d" % (i % 3 + 1)), -6, highpass=400),
                   layer(metal_tap, -14, delay=0.12, pitch=1.3)] for i in range(4)])

    # The throw: the arm and a blade cutting the air, quick and sharp, with a snap at the release.
    make("Throw", [[layer(scrape, 0, trim=(0.0, 0.72), pitch=jitter(1.1, 1.3), highpass=350),
                    layer(whip, -12, delay=0.06, trim=whips[i % 2], pitch=1.2, highpass=1500),
                    layer(pat, -14, highpass=600)] for i in range(5)])

    # A weapon flying close past: a thin, fast whizz.
    make("NearMiss", [[layer(scrape, 0, trim=(0.05, 0.6), pitch=jitter(1.55, 1.85), highpass=1000),
                       layer(whip, -16, delay=0.04, trim=whips[i % 2], pitch=1.5, highpass=2500)] for i in range(5)])

    # Steel striking the wooden floor or the stone wall: a sharp metal impact over a knock.
    make("Clang", [[layer(cut, 0, trim=cuts[i]),
                    layer(metal_tap, -7, pitch=jitter(0.9, 1.15)),
                    layer(wood, -8, trim=woods[i + 3], pitch=0.8, lowpass=3500)] for i in range(5)])

    # Getting hit: the blade striking the body, a meaty thud, and the breath knocked out.
    make("Hit", [[layer(punch, 0, trim=punches[i % 4]),
                  layer(blade_hit, -4, trim=blade_hits[i], lowpass=5000),
                  layer(cut, -12, trim=cuts[i % 6], highpass=1800),
                  layer(breath, -5, delay=0.05, trim=breaths[(i * 3) % len(breaths)], pitch=0.88)] for i in range(8)])

    # The last hit: harder, and a long breath going out.
    make("Death", [[layer(punch, 0, trim=punches[i]),
                    layer(blade_hit, -1, trim=blade_hits[i + 7], lowpass=4000),
                    layer(cut, -10, trim=cuts[i + 2], highpass=1500),
                    layer(breath, -3, delay=0.08, trim=long_breath, pitch=0.85 + 0.04 * i)] for i in range(3)])

    # The body hitting the floor after the death fall: heavy wood thumps and clothes.
    make("BodyFall", [[layer(wood, 0, trim=woods[i], pitch=0.4, lowpass=1600),
                       layer(wood, -2, delay=0.07, trim=woods[i + 4], pitch=0.42, lowpass=1500),
                       layer(impact("impactSoft_heavy_%03d" % i), -4, lowpass=2000),
                       cloth_layer(i, -6, delay=0.03)] for i in range(3)])

    # ---- Body foley (feel pass, 23 Dec 2026), played from DodgeCharacterFeel.cpp ----
    # Sources (all Sonniss GDC 2026): InMotionAudio "Foley T-Shirt" (cloth movement, pats), Epic Stock Media "Fantasy
    # Game 2" (a canvas cloth flip), 344 Audio "Elemental Palette Designed" (a soft air rush), SoundBits "Vox Hominis"
    # (the male panting already used for Hit and Death).
    flip = son("CLOTHFlp_Action Inventory Open Flip Cloth")
    flip_span = (0.04, 0.4)
    rush = son("Wind, Rush, Whoosh, Long x5")
    shirt24 = son("ClothMovement24")
    shirt29 = son("ClothMovement29")

    # A light move (roll, slide, cartwheel, duck): a quick flick of the hoodie, sometimes with a breath of air.
    make("ClothLight", [
        [layer(flip, 0, trim=flip_span, highpass=250, lowpass=7000)],
        [layer(flip, 0, trim=flip_span, pitch=1.15, highpass=300),
         layer(shirt24, -6, trim=(0.62, 0.3), fade_in=0.05, highpass=200)],
        [layer(shirt24, 0, trim=(1.58, 0.32), fade_in=0.06, highpass=200),
         layer(rush, -12, trim=(0.08, 0.3), pitch=1.4, highpass=900)],
        [layer(shirt29, 0, trim=(0.84, 0.32), fade_in=0.08, highpass=220),
         layer(flip, -8, delay=0.08, trim=flip_span, pitch=1.25, highpass=400)],
        [layer(flip, 0, trim=flip_span, pitch=0.88, stretch=1.1, highpass=200),
         layer(pat, -12, delay=0.03)],
        [layer(shirt24, 0, trim=(0.5, 0.4), fade_in=0.06, pitch=1.1, highpass=250),
         layer(rush, -14, trim=(0.1, 0.35), pitch=1.6, highpass=1200)],
    ])
    # A big move (flips, somersaults, combos): the whole outfit whipping round, air and a flap of fabric at the end.
    make("ClothHeavy", [
        [layer(shirt24, 0, trim=(0.3, 0.62), fade_in=0.08, pitch=0.85, highpass=120),
         layer(rush, -7, trim=(0.08, 0.6), pitch=0.7, lowpass=2600, highpass=120),
         layer(flip, -4, delay=0.36, trim=flip_span, pitch=0.85, highpass=200)],
        [layer(shirt29, 0, trim=(0.5, 0.66), fade_in=0.1, pitch=0.8, highpass=120),
         layer(rush, -8, trim=(0.1, 0.6), pitch=0.62, lowpass=2400, highpass=100),
         layer(flip, -5, delay=0.4, trim=flip_span, pitch=0.8)],
        [layer(shirt24, 0, trim=(1.42, 0.52), stretch=1.2, pitch=0.9, highpass=120),
         layer(rush, -9, trim=(0.15, 0.55), pitch=0.75, lowpass=2800, highpass=120),
         layer(pat, -9, delay=0.42)],
        [layer(flip, -2, trim=flip_span, pitch=0.7, stretch=1.3, highpass=120),
         layer(shirt29, -3, delay=0.08, trim=(0.7, 0.46), fade_in=0.08, pitch=0.85, highpass=150),
         layer(rush, -9, trim=(0.08, 0.5), pitch=0.66, lowpass=2400, highpass=100)],
        [layer(shirt24, 0, trim=(0.4, 0.52), fade_in=0.06, pitch=0.78, highpass=120),
         layer(flip, -3, delay=0.3, trim=flip_span, pitch=0.92, highpass=200),
         layer(rush, -10, trim=(0.2, 0.5), pitch=0.8, lowpass=3000, highpass=120)],
        [layer(shirt29, 0, trim=(0.2, 0.7), fade_in=0.1, pitch=0.75, stretch=1.1, highpass=100),
         layer(flip, -6, delay=0.45, trim=flip_span, pitch=0.75)],
    ])
    # A breath of effort on a big move: one quick panting exhale, its start sharp.
    exhales = [0.0, 1.18, 2.50, 3.88, 5.42, 6.82, 8.28]
    make("Effort", [[layer(breath, 0, trim=(max(0.0, start - 0.01), 0.32), pitch=jitter(0.98, 1.06), highpass=150,
                           lowpass=9000)] for start in exhales[:6]])
    # Panting when tired: one breath out and the next in, so they can be strung together at any pace.
    make("Breath", [[layer(breath, 0, trim=(start, length), highpass=120, lowpass=7000)]
                    for start, length in ((0.0, 0.9), (1.18, 0.96), (2.50, 0.96), (3.88, 1.04), (5.42, 0.96), (6.82, 0.98))])
    # A hard landing knocks the air out of him: the front of an exhale, short and a little lower, with the clothes.
    make("LandGrunt", [[layer(breath, 0, trim=(start, 0.22), pitch=jitter(0.86, 0.92), highpass=110, lowpass=6000),
                        layer(pat, -10)] for start in exhales[1:6]])

    # Wind and birds over an open meadow: one long loop, quiet under everything (the game loops it). The end
    # crossfades into the start, so the loop has no seam.
    wind = os.path.join(OUT, "S_Wind.wav")
    meadow = son("Wind blowing through Grass")
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", meadow, "-i", meadow, "-filter_complex",
                    "[0:a]atrim=start=6:end=80,asetpts=PTS-STARTPTS[mid];[1:a]atrim=start=0:end=6,asetpts=PTS-STARTPTS[head];"
                    "[mid][head]acrossfade=d=5:c1=tri:c2=tri,highpass=f=60,volume=26dB[out]", "-map", "[out]",
                    "-ac", "1", "-ar", str(RATE), "-c:a", "pcm_s16le", wind], check=True)
    made.append("Wind (loop)")
    print("Made: " + ", ".join(made))


if __name__ == "__main__":
    main()
