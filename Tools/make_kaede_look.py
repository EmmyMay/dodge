#!/usr/bin/env python3
"""
Kaede, "the Still Blade": her maps, from her Mixamo download (pure Python 3; needs ffmpeg on the PATH).

Kaede keeps her own look (the red robe over dark blue, the topknot, the bound forearms); the Mixamo character
carries no sword, so the game gives her ours (Tools/make_hero_props.py). This only tones her maps so she reads in
the stone courtyard and on snow, and makes the roughness map the game's skin material wants:

  * the colour maps get a little more saturation and their darkest tones lifted a touch (gamma), so the deep red
    and the dark blue keep their colour against bright snow instead of going black;
  * roughness = 1 - 0.65 x the specular map (cloth about 0.85, the lacquered and metal bits about 0.4).

Run it from the Dodge folder, then import the heroes with Tools/import_hero.py:
  python3 -I Tools/make_kaede_look.py

Reads   MixamoDownloads/kaede/Kachujin G Rosales.fbx (its maps are embedded in it)
Writes  MixamoDownloads/kaede/look/ (git-ignored):
          Kaede.fbx                     a copy of the character (the import reads it from here)
          Kaede_Body_Diffuse.png        body and robe (opaque material kachujin_MAT)
          Kaede_Fringe_Diffuse.png      the same map with its alpha, for the cut-out tassels (kachujin_MAT_)
          Kaede_Body_Rough.png, Kaede_Body_Normal.png
"""

import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_player_outfit import read_fbx  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "MixamoDownloads", "kaede", "Kachujin G Rosales.fbx")
OUT = os.path.join(ROOT, "MixamoDownloads", "kaede", "look")
TONE = "eq=saturation=1.1:gamma=1.06:contrast=1.03"


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y"] + list(args), check=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    header, version, root, footer = read_fbx(SOURCE)
    embedded = {}
    for video in root.find("Objects").findall("Video"):
        content = video.find("Content")
        name = video.find("RelativeFilename")
        if content is None or not content.props or len(content.value()) == 0 or name is None:
            continue
        base = os.path.basename(name.value().decode("latin1").replace("\\", "/"))
        path = os.path.join(OUT, "src_" + base)
        with open(path, "wb") as f:
            f.write(bytes(content.value()))
        embedded[base.lower()] = path
    print("embedded maps:", ", ".join(sorted(embedded)))
    body = embedded["kachujin_diffuse_body.png"]
    fringe = embedded["kachujin_diffuse.png"]
    ffmpeg("-i", body, "-vf", TONE + ",format=rgb24", os.path.join(OUT, "Kaede_Body_Diffuse.png"))
    ffmpeg("-i", fringe, "-filter_complex",
           "[0:v]split[a][b];[a]format=rgb24," + TONE + "[c];[b]alphaextract[al];[c][al]alphamerge,format=rgba",
           os.path.join(OUT, "Kaede_Fringe_Diffuse.png"))
    ffmpeg("-i", embedded["kachujin_specular.png"], "-vf", "format=gray,lut=y='255-val*0.65',format=rgb24",
           os.path.join(OUT, "Kaede_Body_Rough.png"))
    shutil.copyfile(embedded["kachujin_normal.png"], os.path.join(OUT, "Kaede_Body_Normal.png"))
    shutil.copyfile(SOURCE, os.path.join(OUT, "Kaede.fbx"))
    for path in embedded.values():
        os.remove(path)
    print("wrote", OUT)


if __name__ == "__main__":
    main()
