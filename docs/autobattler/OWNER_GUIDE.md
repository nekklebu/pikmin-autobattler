# Owner guide: build, boot and tune the arena yourself

For the person at the PC. No Claude session needed for any of this. Everything runs from the
repository folder (the one that contains `configure.py`), in a terminal (cmd or PowerShell).

## What you have

The arena is a debug build of Pikmin 2 that skips the menus and plays a few fixed autobattler
fights on its own. It is not the game yet (no controls or menus). You use it to look at
things: unit sizes, the camera, how fights play out.

## One-time setup (you have most of this already)

1. The repository, on the branch `claude/jolly-ptolemy-qfczmo`.
2. Python and ninja working (`python -m ninja --version` prints a version).
3. The game's original `main.dol` at `orig\GPVE01\sys\main.dol`, and the extracted game disc in `disc\`
   (so `disc\sys\main.dol` exists). **Never commit anything from `orig\` or `disc\`.**
4. Dolphin set up to log `OSReport` to a file (see `docs/autobattler/pc_checklist.md`, section 3).

## Every time: get the latest, build, run

```
git pull
python tools/autobattler/build_arena.py
```

That one script configures, builds and copies the result over `disc\sys\main.dol`. The first time
it also saves your original as `disc\sys\main.dol.orig`. Then boot `disc\sys\main.dol` in Dolphin.
The arena starts by itself after the boot logos (about a minute) and plays the presets.

If a step fails, the script stops and tells you; nothing is installed. Copy the error to me.

Other options:

```
python tools/autobattler/build_arena.py --no-install     build only
python tools/autobattler/build_arena.py --normal         build the normal game, no arena
python tools/autobattler/build_arena.py --restore        put the original main.dol back
python tools/autobattler/build_arena.py --dry-run        show what it would do, change nothing
```

## Changing sizes and other values (the part you asked for)

Every value you are meant to tweak is in one file: `include/autobattler/game/abTuning.h`. Each has
a comment saying what it does. Two ways to change one:

**With the helper** (no editor needed):

```
python tools/autobattler/tune.py list                  show every value
python tools/autobattler/tune.py set MODEL_FILL 0.7    change one
python tools/autobattler/tune.py size 56 300           make enemy id 56 (a boss giant) 300%
python tools/autobattler/tune.py preset 6              start from preset 6
```

Or change and build in one go:

```
python tools/autobattler/build_arena.py --set MODEL_FILL=0.7 --size 56=300
```

**Or** open `abTuning.h` in any editor, change the number, save, and run the build script.

`git diff include/autobattler/game/abTuning.h` shows what you changed. To throw changes away:
`git checkout include/autobattler/game/abTuning.h`.

### The values that matter most right now

| Value | What it does |
| --- | --- |
| `MODEL_FILL` | Size of every unit relative to its hex (0.85 = about one hex wide). Smaller shrinks everything |
| `COST_SIZE_1` to `COST_SIZE_5` | Percent size by cost for ordinary units (80 to 150). Expensive units read bigger |
| the boss table (`size ID PERCENT`) | Size of boss-fight giants. Bigger number, bigger enemy. Ids: 53 Emperor Bulblax, 56 Beady Long Legs, 69 Raging Long Legs, 66 Man-at-Legs, 70 Pileated Snagret, 94 Segmented Crawbster, 34 Burrowing Snagret, 55 Withering Blowhog |
| `STAR_SCALE` | How much a unit grows per star (0.15 = +15% per star) |
| `FIRST_PRESET` | Which fights to play. 5 is the six-giants stress test, 6 is the boss against a team, 0 plays all seven |
| `DEMO_STARS` | 1 shows units as 1, 2 and 3 stars in turn; 0 shows the real star levels |
| `LABELS` | 1 shows the name and size over each unit; 0 hides them |
| `CAM_DIST_HEXES`, `CAM_PITCH`, `CAM_FOV` | Camera distance, tilt and zoom |

### Sound and effects

All switches: 1 = on, 0 = off. If a boot crashes or hangs right after a sound or effect line in the
log (`AB MUSIC`, `AB SFX`, `AB FX`), turn that group off and send me the log.

| Value | What it does |
| --- | --- |
| `MUSIC` | The VS battle music from each fight's start to its end. Also lets the enemies' own death and ghost sounds through |
| `JINGLES` | The win / defeat / draw jingle when a fight ends (side A winning plays the win jingle) |
| `SFX` | A sound for each event: fight start, hits, abilities, heals, shields, stuns, explosions, deaths, shells, other family mechanics |
| `SFX_2D` | 1: event sounds are flat and always audible. 0: placed at the unit (panned, quieter with distance) |
| `SFX_VOLUME` | Loudness of the event sounds, 0.0 to 1.0 (music not affected) |
| `SFX_GAP` | Frames between two hit sounds (bigger = calmer in big fights) |
| `SE_START`, `SE_HIT`, `SE_CAST`, `SE_HEAL`, `SE_SHIELD`, `SE_STUN`, `SE_EXPLODE`, `SE_DIE`, `SE_SHELL`, `SE_PROC` | Which sound each event plays: a sound id from `include/SoundID.h`, written in decimal (the comment in `abTuning.h` shows the current one). 0 silences that event. Only short sounds work (hex id with `0x800` in it, such as `0x18xx`, `0x28xx`, `0x58xx`) |
| `ENEMY_SOUNDS` | Experimental, starts at 0: the enemies' own footsteps and roars (not bosses). May add music layers |
| `FX` | Particle effects: explosions, hit sparks, electric zaps, poison puffs, heal sparkles |
| `FX_SCALE` | Size of every particle effect (1.0 normal, 2.0 twice as big) |
| `FX_STATIC` | Experimental, starts at 0: stun stars and burn flames that follow a unit while it is stunned or burning |
| `SHIELD_RINGS` | A blue wire ball around each unit holding a shield |
| `PROC_LABELS` | A word pops up over a unit when something happens to it: SHELL, DEVOUR, RAGE, STUN, BURN, EXECUTE, ... |
| `END_FLASH` | A short white flash when a fight ends |

The giant sizes only apply to units the rules mark as boss-fight giants (the boss of a boss fight,
the most expensive unit of an elite fight, and preset 6's boss). Everyone else follows the cost sizes.

**Tuning loop:** change a number, build, boot, look. A good habit is one or two changes per build, and
the label over each unit shows its fight number, name and current size in percent so you can say
"unit 3 is too big" or "enemy 56 should be 300".

## Reading the results

The log is in Dolphin's user folder, `Logs\dolphin.log`. Check it against the expected results with:

```
python tools/autobattler/compare_selfplay.py "C:\path\to\dolphin.log"
```

It prints a pass or a difference for each preset, spawn failures, and whether the run finished
(`AB SELFPLAY DONE`). When you start from preset 5 it will say presets 0 to 4 are missing: that is
expected. `AB SCALE` lines show how each unit was sized, which helps when a size looks wrong.

## If something goes wrong

- **The build fails:** copy the last 30 lines of the output to me.
- **Black screen or crash:** `python tools/autobattler/build_arena.py --restore` puts the original
  game back. Then send me `dolphin.log`; the last `AB` lines show where it stopped.
- **No `AB` lines in the log:** Dolphin is not logging `OSReport`; see `pc_checklist.md`, section 3.
- **A value change had no effect:** check the build script finished without errors, and that you booted
  `disc\sys\main.dol` (not an old copy).
