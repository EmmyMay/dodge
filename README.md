# DODGE

Ninjas throw. You don't get hit.

Dodge is an acrobatic dodging game made in Unreal Engine 5. Ninjas stand on
pedestals around a temple courtyard and throw kunai and shuriken at you. You
can't fight back: you flip, twist, slide and weave out of the way, and bullet
time kicks in on every close call.

Solo project, work in progress.

## What's in it

- Two levels: **The Courtyard** (cherry-blossom temple) and **The Frozen Pass**
  (moonlit snow shrine with falling icicles, slippery ice and snow physics).
- Motion-captured acrobatics, combos, perfect dodges and bullet time.
- Standing dodges: hold L2 / Left Alt to lean, duck and weave without moving.
- Power-ups: Shadow Clone, Super Speed, Kick Back, Shield, Still Water,
  Thunder Clap, Cloud Step, Ice Skates and more, with XP perks that grow as you
  level up.
- Practice mode: pick the threats, the level and the power-ups, with training
  aids and move drills.
- Scoring with chains, multipliers, grades, badges, profiles and a local
  leaderboard.
- Keyboard and mouse, or PS5 / Xbox controller.

Everything is written in C++ (no Blueprints). The source is in `Source/Dodge`.

## Building

- Unreal Engine 5.9 (developed on macOS, Apple Silicon).
- Open `Dodge.uproject`, or build from the command line:

```bash
"<UE_5.9>/Engine/Build/BatchFiles/Mac/Build.sh" DodgeEditor Mac Development -Project="$PWD/Dodge.uproject" -WaitMutex
```

### Assets that are not in this repo

The game uses licensed third-party assets whose licenses don't allow
redistributing the files. They are **not** included, so the project won't run
as-is from a fresh clone. To rebuild them you need your own copies, imported
with the scripts in `Tools/`:

| Folder (ignored) | What | Source |
|---|---|---|
| `Content/Dodge/Fab/` | Temple, torii, lanterns, stone, roofs, boulders, snow props | [Fab](https://www.fab.com) (incl. Quixel Megascans) |
| `Content/Dodge/Mixamo/`, `Player/`, `Ninja/` | The player character, the ninja and their animations | [Adobe Mixamo](https://www.mixamo.com) |
| `Content/Dodge/Heroes/` | The selectable heroes Kaede (Mixamo "Kachujin G Rosales") and Tsuki (Mixamo "Akai E Espiritu", recoloured with a fox mask and tail by `Tools/make_tsuki_outfit.py`); import with `Tools/import_hero.py` | [Adobe Mixamo](https://www.mixamo.com) |
| `Content/Characters/`, `Content/Dodge/Animations/` | Unreal mannequin and retarget animations | Epic Games sample content |
| `Content/Dodge/Sounds/`, `Music/`, `Level2/Sounds/`, `SoundSource/` | Sound effects and music stems built from sample libraries | Sonniss GDC 2026 bundle, Kenney (CC0) |

Everything else (code, tools, materials, generated meshes such as the
courtyard, pedestals, weapons, Kaede's katana and saya in `Content/Dodge/HeroProps/`, and the snow level) is original to this project.

## Credits

- Cherry tree by Flynn's Garage (CC BY 4.0)
- Quixel Megascans via Fab
- Sounds: Sonniss GDC 2026 bundle, Kenney (CC0)
- Characters and animations: Adobe Mixamo
- Built with Unreal Engine 5
