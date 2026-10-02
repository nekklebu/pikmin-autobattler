# TODO / next steps for the local session

Written at the end of the cloud session (branch `claude/jolly-ptolemy-qfczmo`, last commit
`1fb727d`). This session can run the real compiler and the full build, which the cloud session
never could. Read `CLAUDE.md`, then `PLAN.md` (sections 2-3, and 7 for the status), then this file.
Owner instructions for building and tuning are in `OWNER_GUIDE.md`.

## Where things stand

- **Rules core + roguelite run layer:** built, 5 native test programs pass (~510k checks), sim bands
  all in range (`make -C tests/autobattler sim && tests/autobattler/sim 2000 1 3`). Design in
  `ROGUELITE.md`, tactician/placement/audio notes in `TACTICIAN.md`.
- **Self-play arena** (`src/autobattler/game/abArena.cpp`, tuning in `include/autobattler/game/abTuning.h`):
  boots on the owner's PC, plays presets, matches `selfplay_expected.txt`, **puppet scaling works**
  (owner confirmed), size classes and boss-giant sizes work.
- **Never run on the PC yet (the last commit `1fb727d`):** music, jingles, event sounds, particle
  effects, shield spheres, pop-up words, end flash. They type-check against the decomp headers but have
  not been compiled with Metrowerks or booted. Defaults: everything on except `ENEMY_SOUNDS` and `FX_STATIC`.
- The Metrowerks compiler was **never** run on any autobattler code in the cloud (the host
  `files.decomp.dev` is blocked there). The owner has built the arena successfully on the PC, so the
  arena file compiled at the commit they tested, but `1fb727d` has not been built.

## Do first (cheap, high value)

1. **Build and boot `1fb727d`.** `git pull`, then `python tools/autobattler/build_arena.py`, boot in
   Dolphin. Check the log with `python tools/autobattler/compare_selfplay.py <dolphin.log>`.
   - The music call is the only new one that can stop the game: look for `AB MUSIC start` then
     `AB MUSIC started`. If it crashes after `start`, `python tools/autobattler/tune.py set MUSIC 0`.
     If it dies on a jingle line, `set JINGLES 0`.
   - Then confirm `AB SFX preset=N played=...` and `AB FX preset=N made=...` are not zero.
   - Ask the owner what they hear and see. Sound ids are plain numbers in `abTuning.h` (`SE_*`).
2. **Run the Metrowerks check on everything:** `python tools/autobattler/mwcc_check.py` (it downloads
   the compiler on a machine with access). It compiles every `src/autobattler` file and has never run
   on the core after the family mechanics. Watch the known suspects: nested aggregate init of
   `TraitDef`/`PerkDef`/template tables in `ab_data.cpp`, the recursion in `ab_combat.cpp`
   (`dealDamage` -> `onKill`), `const signed char(*d)[2]` in `ab_hex.cpp`, array-parameter decay in
   `bounceCast`, enumerators used in later enumerators.
3. **Run all 7 presets once** with `python tools/autobattler/tune.py preset 0` and compare
   (`FIRST_PRESET` defaults to 5): all `AB RESULT` lines must match `selfplay_expected.txt` (it was
   regenerated after the family mechanics and the rebalance).
4. **Tune sizes with the owner** (they want to iterate themselves): the preset 6 boss was a bit small
   (id 56 is now 260%). Everything is in `abTuning.h`.

## Next features, in the owner's order of priority

1. **Placement sandbox (the step from demo to game).** `TACTICIAN.md` has the design: a controller
   cursor on a hex board, place bench units on your half, see the enemy comp on the other half
   (`runPreviewEnemy` already returns it), start button. Use `Run`/`unitMove`/`playerAutoPlace`.
   Needs the controller research in `engine_map.md` ("Controls and HUD": read a separate
   `Controller(PORT_0)`, buttons the navi doesn't use are Z, L, R; draw with `J2DPrint`/`perspPrintf`).
   Blind work: prefer small steps, log every branch, keep the arena as the test bed.
2. **Menus and the run flow on screen:** shop, relic and one-of-three choices, the act map, the
   Sprouts encounter. The `Run` API is step-based (see "Deviations and additions" in `ROGUELITE.md`).
   Reuse the game's own counters and panels (see `engine_map.md`, `audio_fx_map.md`).
3. **Pikmin squad** (design agreed, `ROGUELITE.md` "Pikmin squad"): color effects thrown at a hex,
   Pikmin return after the fight, star up, from Sprouts encounters, pellets in the shop (1-2 per shop),
   squad size from treasure relics. Not started in code.
4. **Showing more of the rules in the arena:** star-up effect, trait icons, enemy intro cards.
5. **Caves as acts and treasures as relics:** flavor, cheap. An act is a cave, relics are Pikmin 2
   treasures.
6. **Boss design:** the three bosses share two tricks (opening shield, one stun). Giants as set pieces
   with a phase change (Emperor summoning Dwarf Bulborbs at half HP, etc.) is a small combat-hook addition.

## Balance notes (sim margins are thin)

- Greedy clear 64% (band 50-70), scripted 16.7% (10-20), combat 12.7 s (12-25). Beetle, Crustacean,
  Guardian scaled win rates sit near the 64 ceiling; the levers that moved clear rates most were the
  Grub-dog unit multiplier and the act 3 budget (`kTuning` in `ab_data.cpp`).
- **2-act runs are far too easy** (greedy ~97%): raise the act 2 rows and the act 2 boss if 2 acts ship first.
- Known outliers from the first balance pass, not yet fixed: the Study Notes relic (+1 XP per combat)
  and Haggler's Badge (reroll costs 1) moved the greedy clear rate by +16 and +11 points; Breadbug was
  at the unit cap. Re-measure after any change: `sim 2000 1 3` must end in band, then
  `./sim fight 1 > docs/autobattler/selfplay_expected.txt` and say so in the commit.

## Open design questions (owner decisions, see the docs)

- Does the enemy preview show the boss's special rule; may an empty board start a fight; is the bench
  visible while placing (`TACTICIAN.md`).
- Thrown Pikmin: consumed or returning (agreed: return after the fight, cooldown inside it); exact effect
  per color and star level; starting squad size.
- Size classes in the rules (a giant occupying two hexes) for real play, since players can field cost-5
  giants. Currently giants are shown big only in boss and elite fights (`Combat::bossMask`).
- Which non-combat encounters ship first (relic choice, unit gift, gamble, Sprouts).

## Rules of the road (from `CLAUDE.md`, repeated because they matter)

- Never commit anything from `orig/`, `disc/` or converted game files. Never push to `upstream`.
- Keep the rules core free of GameCube code (plain C++98, integers, no allocation). The arena and any
  game glue only show what the core decides. Frozen interfaces the arena depends on:
  `selfplayPresetCount()`, `selfplaySetup()`, `AB_RESULT_FORMAT`, `defaultData()` and the existing
  `Combat`/`Fighter`/`Event` fields. `test_combat.cpp` has layout (`sizeof`) tests: update them
  deliberately when you append fields.
- Dolphin can't be driven by a session; the owner playtests visuals, sound and balance feel.
- Mind the cost: pilot one small piece and measure before fanning out. `COSTS.md` has the measured
  numbers (about 4.4M subagent tokens for the whole cloud session: Opus 1.4M for the arena build and
  review, the scaling root cause and the audio/effects work; Sonnet 2.8M; Haiku 0.1M).

## Lessons from this session (worth keeping)

- **Do not call `setPosition(pos, false)` on an enemy each frame.** It rebuilds the model matrix
  without scale and recalculates the model after the game's own scaled calc, so the model is drawn at
  scale 1. Use `setPosition(pos, true)` and let the enemy's own animation build the matrix.
- Collision spheres and LOD radii are not reliable measures of how big an enemy looks; the arena sizes
  puppets from their joint positions (`measureModel`).
- Floor generators birth any enemy type that has a manager, so the arena clears strays
  (`killAll`) before it spawns a preset's puppets.
- Models' own sounds are gated: `PSSystem` scene `startMainSeq` opens the gate; the arena calls it.
- A cloud session can't compile for the GameCube. Type-check arena changes against the real headers with
  host g++ (the exact flags are in `arena_notes.md`), and never trust a screenshot comparison across builds
  for something that changed a little: log the number that is drawn (`AB SCALE`, `AB PUPPET`).

## Which model or agent for which task (what worked in the cloud session)

| Task | Use | Why, from this session |
| --- | --- | --- |
| Pure merging or reformatting of notes into a doc | Haiku | The map writer did it for about 105k tokens with no fixes |
| Read-only research of the decomp ("how does X work", file and line citations) | Sonnet, `Explore` or general-purpose | The four map researchers and the audio/effects research were accurate, with uncertain points marked |
| A well-specified module in the rules core, with tests and a sim to check it (combat, shop, traits, data, run layer, rebalancing numbers) | Sonnet, one agent per file owner | Every core module passed first time; rebalancing cost about 100k tokens when the leads were given |
| Engine glue that cannot be tested here and where a mistake costs the owner a PC round trip (arena hooks, drawing, sound, particle effects, anything touching the decomp) | **Opus** | The arena build and review, the scaling root cause and the audio/effects work all landed on Opus |
| A bug that has survived two guesses | **Opus**, given the full evidence | Sonnet-level reading of screenshots misdiagnosed the scaling bug several times; Opus traced the real cause (the arena overwrote the matrix every frame) in one pass |
| Small tuning and one-line fixes | Do it yourself in the main session | Spawning an agent costs a cold start; `tune.py` and `abTuning.h` make most visual changes a value edit |
| Verifying an agent's result | Always the main session, independently | Re-run `make -C tests/autobattler test`, `sim 2000 1 3`, `sim fight 1 | diff` yourself. Two agents reported results that needed a re-check, and one shipped a balance config it had never measured |

Rules that held up:

- Give each agent a brief that names the files it owns and the interfaces that are frozen; run agents in
  parallel only when their files are disjoint. Commit each agent's files only when it reports back,
  never mid-run.
- Always require a final re-measure of the exact state that is committed (sim bands, tests), and the
  agent's own list of risks, most likely first.
- For blind work give the agent the exact type-check recipe from `arena_notes.md` and ask for logs that
  say *what the engine actually holds* (`AB SCALE`, `AB PUPPET`), not only what the code intended.
- Put the owner's one next action at the end of every report ("owner first look").
- Now that a session on the PC can build, a quick fix is usually better done directly in that session;
  spend agents on research and on large features.
