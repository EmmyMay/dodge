"""
Builds the sounds of the four power-ups added on 23 Dec 2026 (Super Speed, Still Water, Thunder Clap, Cloud Step)
from real recordings in the Sonniss "GDC 2026 Game Audio Bundle" (royalty-free, no attribution required), with the
same layer-and-level helpers as Tools/make_real_sounds.py.

  S_SpeedRush_<n>   Super Speed starts: a long rush of wind with a bright shimmer on top.
  S_Freeze_<n>      Still Water starts: a frosty whoosh that locks into ice.
  S_Thaw_<n>        Still Water ends: ice snapping and a splash as time runs on.
  S_Thunder_<n>     Thunder Clap: an electric crack and the thunder's boom.
  S_CloudStep_<n>   Cloud Step: a soft, airy puff under his feet.
  S_SkatesOn_<n>    Ice Skates starts (level 2): a blade drawn sharp over ice, a glassy ring on top.
  S_SkateCarve_<n>  On the skates: the blades carving and the hockey stop's scrape of ice.
  S_SnowSkid_<n>    Level 2: a skid to a stop in the snow (a crunchy hiss of powder).

Needs ffmpeg and SoundDownloads/sonniss. Run:  python3 Tools/make_power_sounds.py
Writes SoundSource/Powers/*.wav (mastered by make_real_sounds.master(): its MIX table sets each one's level); then run
Tools/import_power_sounds.py (or Tools/import_sounds.py, which imports every folder).
"""

import glob
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_real_sounds as real  # noqa: E402
from make_real_sounds import layer, son, jitter  # noqa: E402

real.OUT = os.path.join(real.DODGE, "SoundSource", "Powers")


def main():
    os.makedirs(real.OUT, exist_ok=True)
    for old in glob.glob(os.path.join(real.OUT, "S_*.wav")):
        os.remove(old)

    def make(sound, takes, target_db=-18.0):
        for take, layers in enumerate(takes):
            real.render("S_%s_%d" % (sound, take), layers, target_db)
        print("%s x%d" % (sound, len(takes)))

    wind = son("WINDDsgn_Wind, Rush, Whoosh, Long x5 01")
    shimmer = son("Power Up Bright Positive Successful Light Saturation Crash Shimmer 05")
    freeze = son("ICEBrk_Skill Freeze Whoosh Break Impact Layered Movement Shatter 03")
    glass = son("GLASMvmt_Whoosh Glass Crystal Fragments Sharp Shards Dry 05")
    crack = son("ice, crack, ice block snapping-001")
    water = son("WATRMisc_Water, Liquid Impact, Bubble, Sci Fi, Hit 04")
    thunder = son("STORM_Texas Rain Thunder Initial Crash Boom Storm 01 Clap Lightning")
    zap = son("ELECMisc_Impact Electric Tonal Deep Movement Motion Hiss Glitch 01")

    # (fade_out fades a layer from its start to silence over that many seconds: about each layer's own length.)
    # Super Speed: the wind rushing past, a touch faster than life, and a bright shimmer as it takes hold.
    make("SpeedRush", [[layer(wind, 0, pitch=p, highpass=120, fade_out=1.0),
                        layer(shimmer, -10, pitch=p * 1.05, highpass=400, trim=(0.0, 1.2), fade_out=1.2)] for p in (1.12, 1.22)])
    # Still Water: frost whooshing in and locking hard into ice; a glassy shimmer over it.
    make("Freeze", [[layer(freeze, 0, trim=(0.0, 1.8), pitch=p, fade_out=1.9),
                     layer(glass, -8, delay=0.05, pitch=p * 1.1, highpass=900, trim=(0.0, 0.9), fade_out=0.9)] for p in (1.0, 0.92)])
    # And time running on: the ice snaps, a splash of water, the shards whooshing away.
    make("Thaw", [[layer(crack, 0, pitch=p, trim=(0.17, 1.1), fade_out=1.2),
                   layer(water, -5, delay=0.04, pitch=p * 0.9, lowpass=6000, trim=(0.0, 1.0), fade_out=1.1),
                   layer(glass, -6, delay=0.02, pitch=p * 1.2, highpass=700, trim=(0.0, 0.8), fade_out=0.8)] for p in (1.0, 1.1)])
    # Thunder Clap: the electric snap of the strike, then the thunder's crash and rolling boom.
    make("Thunder", [[layer(zap, -2, pitch=p * 1.4, highpass=300, trim=(0.0, 0.7), fade_out=0.6),
                      layer(thunder, 0, trim=(3.22, 3.4), pitch=p, fade_in=0.01, fade_out=3.8)] for p in (1.0, 0.9)])
    # Cloud Step: a short soft puff of air under his feet, light and high.
    make("CloudStep", [[layer(wind, 0, trim=(0.18 + 0.2 * i, 0.42), pitch=jitter(1.5, 1.75), lowpass=7000, highpass=300,
                              fade_in=0.03, fade_out=0.4),
                        layer(shimmer, -16, pitch=1.4, highpass=1500, trim=(0.0, 0.5), fade_out=0.45)]
                       for i in range(3)], target_db=-20.0)
    # ---- Ice Skates and level 2's skids (23 Dec 2026). Made last, so the takes above (and their random jitter) are
    # unchanged. ----
    blade = son("WEAPSwrd_Sword Slide Cuts")
    squeal = son("ICEFric_Dry Ice High Metal Squeal")
    scrape = son("METLFric_SWING SCRAPE")
    gravel = son("VEHSkid_Tire Skids on Gravel")
    crushed = son("ice, block of ice crushed")
    # Ice Skates: a blade drawn sharp over ice (one of the sword slides, bright), a glassy shimmer, a hint of squeal.
    make("SkatesOn", [[layer(blade, 0, trim=(start, 1.1), pitch=p, highpass=500, fade_out=1.1),
                       layer(glass, -7, delay=0.04, pitch=p * 1.15, highpass=1200, trim=(0.0, 0.8), fade_out=0.8),
                       layer(squeal, -16, delay=0.08, trim=(0.4, 0.5), pitch=1.3, highpass=1800, fade_in=0.05, fade_out=0.5)]
                      for start, p in ((2.15, 1.1), (4.25, 1.0))])
    # Carving: the blade's hiss over ice (the scrape, bright and thin) on a breath of chipped powder.
    make("SkateCarve", [[layer(scrape, 0, trim=(0.0, 0.8), pitch=jitter(0.75, 0.9), highpass=1600, lowpass=11000, fade_out=0.8),
                         layer(gravel, -7, trim=(start, 0.5), pitch=1.35, highpass=2600, fade_in=0.03, fade_out=0.5)]
                        for start in (1.5, 16.1, 25.2)], target_db=-21.0)
    # A skid in the snow: gravel's crunchy hiss, softened and lifted, with a little crushed ice for the bite.
    make("SnowSkid", [[layer(gravel, 0, trim=(start, 0.55), pitch=jitter(1.05, 1.2), highpass=250, lowpass=6000, fade_in=0.04,
                             fade_out=0.55),
                       layer(crushed, -12, trim=(0.0, 0.3), pitch=1.2, highpass=1500, fade_out=0.3)]
                      for start in (1.75, 16.2, 25.4)], target_db=-22.0)
    for wav in glob.glob(os.path.join(real.OUT, "S_*.wav")):
        trim_silence(wav)
    real.master_dir(real.OUT)  # clicks, silence and the level from make_real_sounds.MIX


def trim_silence(file, floor_db=-60.0):
    """Cuts the silent tail a mix of trimmed layers leaves behind."""
    import array
    import wave
    with wave.open(file) as w:
        rate = w.getframerate()
        samples = array.array("h", w.readframes(w.getnframes()))
    floor = 32768.0 * 10 ** (floor_db / 20.0)
    end = len(samples)
    while end > 0 and abs(samples[end - 1]) < floor:
        end -= 1
    end = min(len(samples), end + rate // 50)
    with wave.open(file, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples[:end].tobytes())

if __name__ == "__main__":
    main()
