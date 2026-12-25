"""
Level 2's sounds, as 16-bit mono WAVs in SoundSource/Level2, from real recordings (sound pass, 25 Dec 2026; until then
they were synthesized: a patter of noise clicks for the snow, resonators for the creak, sine pings for the shatter):

  S_SnowStep_0..7   footsteps in snow (Kenney "Impact Sounds" footstep_snow, CC0), with a little of the sneaker's
                    thud (the wood steps, muffled) under them
  S_SnowLand_0..3   a landing in snow: two heavy crunches a moment apart over a soft body thump
  S_IceCreak_0..3   ice under strain before an icicle drops: the creak of an ice field (Sonniss) and a crack at the end
  S_IceShatter_0..4 an icicle bursting on stone: a block of ice crushed and snapping (Sonniss), Kenney glass on top

Every take is mastered by Tools/make_real_sounds.py master() (its MIX table sets the levels). The game picks the
snow takes up to _7 (ADodgeGameMode::StartPlay) and the ice ones by count (DodgeIcicle.cpp IcicleSounds).
Needs ffmpeg and SoundDownloads/ (sonniss, impact). Run:  python3 Tools/make_snow_sounds.py
Then import them with Tools/import_snow_sounds.py (into /Game/Dodge/Level2/Sounds), or Tools/import_sounds.py (all).
"""

import glob
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_real_sounds as real  # noqa: E402
from make_real_sounds import impact, layer, son  # noqa: E402

real.OUT = os.path.join(real.DODGE, "SoundSource", "Level2")
real.rng = random.Random(29)
jitter = real.jitter


def main():
    os.makedirs(real.OUT, exist_ok=True)
    for old in glob.glob(os.path.join(real.OUT, "S_*.wav")):
        os.remove(old)

    def make(sound, takes):
        for take, layers in enumerate(takes):
            real.render("S_%s_%d" % (sound, take), layers)
        print("%s x%d" % (sound, len(takes)))

    snow = [impact("footstep_snow_%03d" % i) for i in range(5)]
    wood = [impact("footstep_wood_%03d" % i) for i in range(5)]
    soft = [impact("impactSoft_heavy_%03d" % i) for i in range(5)]
    drift = son("ice, movement, ice drift")  # 83 s of an ice field creaking and cracking up
    fissure = son("ice, surface cracking, fissure")
    snap = son("ice, crack, ice block snapping")
    crushed = son("ice, block of ice crushed")

    # Steps: the five recordings, then three more from other pairings and pitches (eight in all: every step plays one).
    pairs = [(0, 0, 1.0), (1, 1, 1.0), (2, 2, 1.0), (3, 3, 1.0), (4, 4, 1.0), (0, 2, 0.9), (2, 4, 1.08), (4, 1, 0.95)]
    make("SnowStep", [[layer(snow[s], 0, pitch=p * jitter(0.97, 1.03), lowpass=7000, highpass=60),
                       layer(wood[w], -10, pitch=0.85, lowpass=900)] for s, w, p in pairs])
    # Landing in snow: both feet crunching in a moment apart, pitched down for the weight, and a soft thump.
    make("SnowLand", [[layer(snow[i], 0, pitch=0.72, lowpass=6000),
                       layer(snow[(i + 2) % 5], -3, delay=0.035, pitch=0.66, lowpass=5000),
                       layer(soft[i], -5, pitch=0.9, lowpass=900)] for i in range(4)])
    # The icicle's warning: the ice creaking (a different stretch of the field each take), and a crack as it lets go.
    creaks = [(20.0, 1), (31.5, 2), (46.2, 3), (62.4, 4)]
    make("IceCreak", [[layer(drift, 0, trim=(start, 0.9), fade_in=0.3, highpass=250, pitch=jitter(1.0, 1.15)),
                       layer(fissure, -3, delay=0.62, trim=(0.25 + 0.2 * k, 0.3), fade_in=0.005, highpass=600)]
                      for start, k in creaks])
    # The shatter: a block of ice crushed (its first crunch), a snap of cracking ice, a glassy break and a low thump.
    crushes = [(0.42, 0.75), (0.95, 0.6), (0.5, 0.7), (1.0, 0.55), (0.45, 0.6)]
    snaps = [(0.5, 0.45), (1.0, 0.4), (1.85, 0.35), (0.55, 0.4), (1.05, 0.35)]
    make("IceShatter", [[layer(crushed, 0, trim=crushes[i], fade_in=0.004, pitch=jitter(1.0, 1.12)),
                         layer(snap, -3, trim=snaps[i], fade_in=0.003, pitch=jitter(1.05, 1.2), highpass=500),
                         layer(impact("impactGlass_heavy_%03d" % i), -6, highpass=1500),
                         layer(soft[i], -8, pitch=0.7, lowpass=500)] for i in range(5)])
    real.master_dir(real.OUT)


if __name__ == "__main__":
    main()
