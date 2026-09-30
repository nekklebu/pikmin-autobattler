# Pikmin 2 autobattler

A TFT-style autobattler mod built on the Pikmin 2 decomp (projectPiki/pikmin2, USA `GPVE01`).
Olimar is the tactician: throwing a unit places it on the board and the whistle returns it to
the bench. Pikmin 2's own enemies make up the first roster. Units from other games come later.

Start with `docs/autobattler/PLAN.md`: the game rules, the architecture and the runbook.

## Rules

- **Never commit game files.** `orig/`, `disc/`, and anything extracted or converted from a
  disc (models, textures, audio, text) stay on the owner's PC. They are gitignored; keep it that way.
- **Never push to the public decomp.** `upstream` is projectPiki/pikmin2 and its push URL is
  disabled on purpose. Only `origin` (the private nekklebu/pikmin-autobattler) gets pushes.
- **Mind the cost.** The owner has limited usage. Pilot one small piece and measure it before
  fanning out to many agents.
- Match the decomp's code style (`.clang-format`, `docs/writing_code.md`).

## Building

The modding build is `python configure.py --non-matching` then `python -m ninja`.

- **Cloud sessions** have no `orig/GPVE01/sys/main.dol`. The build only writes its compile
  rules after splitting that file, so `ninja` can't compile anything there. Use
  `python tools/autobattler/mwcc_check.py [files]` instead: the same Metrowerks compiler and
  flags, no disc needed (it downloads the compiler and, on Linux, wibo). Native tests:
  `make -C tests/autobattler test`.
- **The owner's PC** has the disc files and does the full build. Install by copying
  `build/GPVE01/main.dol` over `disc/sys/main.dol`, then boot `disc/sys/main.dol` in Dolphin.

## Testing without a controller

Dolphin ignores simulated key presses, so nobody but the owner can play the game.

- **Game rules** (shop odds, gold and interest, star-ups, traits, targeting, mana, combat
  resolution) live in plain C with no GameCube dependencies, so they build and run on any
  machine. Test them there with native unit tests and headless simulated fights.
- **Engine glue** (drawing, animation, controller, menus) stays a thin layer over those rules.
- **A self-play debug mode** sets up a preset board, runs the fight with no input, and writes
  results and crashes to the log (OSReport). A session on the owner's PC boots it and reads the log.
- **The owner playtests** the things only a person can judge: visuals, animation, camera,
  menus and balance.

## Visuals

Reuse what Pikmin 2 already has before designing anything new: 2-player battle arenas and cave
floors for the board, and the game's own counters, panels and results screens for the shop,
bench and trait menus.
