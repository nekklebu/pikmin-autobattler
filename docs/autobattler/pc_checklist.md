# Self-play arena: first boot on the owner's PC

For a Claude session on the owner's Windows PC that has never seen this repo. It builds the
self-play arena (milestone 1 in `docs/autobattler/PLAN.md`), boots it in Dolphin, checks the
log and writes a report that a fix session can act on without any other context.

What the arena is: a debug build of Pikmin 2 (USA, `GPVE01`) that skips the title screen,
loads a 2-player battle (VS) cave floor and plays six fixed autobattler fights ("presets")
with no input. The fights are decided by the rules core (`src/autobattler/`, plain C++), the
same code the native tests run, so every fight must end exactly as in
`docs/autobattler/selfplay_expected.txt`. Pikmin 2 enemies stand in for the units as
"puppets": their own AI is switched off and the arena moves and animates them. Every step is
logged with OSReport as a line starting with `AB `. How it hooks into the game, file by file:
`docs/autobattler/arena_notes.md`.

Nobody could run the game or the Metrowerks compiler where this was written, so this is
the first time this code meets the real compiler and the real game. Expect something to
break; the point of this run is a precise report.

## 1. Before you start

- Read `CLAUDE.md`. Never commit anything from `orig/` or `disc/` (game files), never push
  to `upstream`.
- `git status` should be clean and `git log -1` should be the commit you were asked to test.
- The disc files must be there: `orig\GPVE01\sys\main.dol` (the build splits it) and the
  extracted disc in `disc\` (`disc\sys\main.dol` plus `disc\files\`).
- Back up the original game executable once, if there is no backup yet:
  `copy disc\sys\main.dol disc\sys\main.dol.orig`

## 2. Build and install

From the repo root (cmd or PowerShell):

```
python configure.py --non-matching --ab-selfplay
python -m ninja
copy /Y build\GPVE01\main.dol disc\sys\main.dol
```

(PowerShell: `Copy-Item build\GPVE01\main.dol disc\sys\main.dol -Force`.)

- Add `--map` to the configure line if you can: it only writes a linker map,
  `build\GPVE01\main.elf.MAP`, which turns crash addresses into function names. The
  `main.dol` is the same. Optional: copying that map to `disc\files\pikmin2UP.map` makes the
  game's own crash log name functions too (delete the copy if a crash log then stalls).
- `configure.py` refuses `--ab-selfplay` without `--non-matching`.
- If the build fails, stop here and report the full compiler or linker error (section 7).
  The likely suspects are in section 6, item 1.
- Back to the normal game later: `python configure.py --non-matching`, `python -m ninja`,
  copy again (or restore `main.dol.orig`).

## 3. Make Dolphin log OSReport to a file

The arena talks only through OSReport, so this matters more than anything else.

1. Find Dolphin's user folder: in Dolphin, File > Open User Folder. It is usually
   `%APPDATA%\Dolphin Emulator`, older installs use `Documents\Dolphin Emulator`, and a
   portable Dolphin uses the `User` folder next to `Dolphin.exe`.
2. View > Show Log Configuration (and View > Show Log). In Log Configuration:
   - Verbosity: Info.
   - Logger Outputs: tick Write to File (and Write to Window to watch it live).
   - Log Types: tick every type whose name starts with "OSReport" (recent Dolphin has
     "OSReport EXI" and "OSReport HLE"; older ones have a single "OSReport").
3. Or close Dolphin and put this in `<user folder>\Config\Logger.ini`:

   ```
   [Options]
   Verbosity = 4
   WriteToFile = True
   WriteToWindow = True
   [Logs]
   OSREPORT = True
   OSREPORT_HLE = True
   ```

4. The log file is `<user folder>\Logs\dolphin.log`. Delete or rename the old one before
   each run so the report covers one boot (the checker also only looks at the last boot).

If no `AB` line ever shows up, the run is still useful: the arena draws its results on
screen too. Take screenshots (section 4).

## 4. Boot and watch

Boot `disc\sys\main.dol` in Dolphin (File > Open, pick that file; Dolphin treats the
folder as an extracted disc). Controller input isn't needed. What you should see:

1. The usual boot logos. They may wait for a button for up to about a minute; pressing A on
   controller 1 is fine but not needed.
2. No title screen: the 2-player battle loading screen appears straight away, with a 15
   second countdown (A or Start on controller 1 skips it).
3. A cave floor seen from above and behind at about 55 degrees. Between the two onyons, two
   groups of enemies face each other on an invisible 7x8 hex board. Olimar and Louie stand
   by their onyons doing nothing; battle marbles may lie around. White text at the top left:
   `AB preset 0 of 6  tick N`.
4. The enemies stand still for one second, then walk between hexes, turn to their targets,
   play attack animations, wobble when hit (squash and stretch, there is no colour flash),
   lose health on their life gauges, play their death animation and vanish with the usual
   ghost puff.
5. When one side is gone, a 3 second pause, then a result line appears under the status
   text, for example `0: winner=0 ticks=211 alive=2/0 hp=924/0`.
6. The loading screen and 15 s countdown again: every preset gets a fresh floor load with
   only its own enemy types. Six presets in all. Fight lengths: 7, 19, 14, 32, 8 and 9
   seconds. Preset 5 has the big ones (Emperor Bulblax, Beady Long Legs, Man-at-Legs,
   Pileated Snagret, Raging Long Legs, Segmented Crawbster and others), shrunk to fit a hex.
7. At the end the text reads `AB SELFPLAY DONE` with all six result lines under it. The
   floor stays up; close Dolphin.

The whole run takes about 4 to 6 minutes. Take a screenshot during preset 0, during
preset 5 and of the final screen (Dolphin: Emulation > Take Screenshot, saved under
`<user folder>\ScreenShots`). Note anything odd per preset: enemies missing, invisible,
underground, floating, frozen in one pose, legs stretched, wrong animation, inside a wall,
camera looking at a wall, heavy fog. Only a person can judge the visuals, so if the owner is
watching, ask them.

It is hung, not slow, if the screen and the log show nothing new for 2 minutes.

## 5. Check the log

```
python tools\autobattler\compare_selfplay.py "%APPDATA%\Dolphin Emulator\Logs\dolphin.log"
python tools\autobattler\compare_selfplay.py "%APPDATA%\Dolphin Emulator\Logs\dolphin.log" --strict
```

(Use your real log path. Python standard library only; a second argument picks another
expected file.) It pulls the `AB` lines out of the log, compares every `AB RESULT` line
with `docs\autobattler\selfplay_expected.txt` field by field (PASS, DIFF, MISSING or EXTRA
per preset), says whether `AB BOOT` and `AB SELFPLAY DONE` appeared, lists `SPAWN FAIL`,
`ANIM MISSING`, `ENEMY HEAP` and warning lines, and prints the crash log after `AB CRASH`.
Exit code 0: every preset matches and the run finished. `--strict` also fails on any spawn
failure, missing animation or warning.

The expected file must come from the same commit as the build. If `git log -1 --
docs/autobattler/selfplay_expected.txt` is older than the last change to
`src/autobattler/` or `include/autobattler/ab_core.h`, the file may be stale: regenerate it
where g++ and make exist (WSL, MSYS2 or a cloud session) with
`make -C tests/autobattler sim` and `cd tests/autobattler && ./sim fight 1`, and say so in
the report.

The `AB` lines in order (values after `=` vary, except in `AB RESULT`):

```
AB BOOT selfplay presets=6 units=.. heapFree=..KB
AB BOOT stage=0 caveinfo=... layout=... edit=0
AB ENEMY REGISTER preset=0 enemyId=1 (...) count=1       one line per enemy type of preset 0
AB ENEMY HEAP types=.. free=..KB request=..KB
AB ENEMY HEAP size=..KB used=..KB
AB ENEMY HEAP shrunk to ..KB, section heap free=..KB
AB ARENA enter preset=0 heapFree=..KB                    after the 15 s countdown
AB BOARD centre=x,y,z forward=..,../1000 hexRadius=.. onyonDist=.. offFloor=0
AB CAMERA distance=..
AB ARENA start preset=0 of 6
AB PRESET 0 setup fighters=6
AB SPAWN preset=0 fighter=0 side=0 type=.. enemyId=1 (...) hex=..   before the enemy is made
AB SPAWN OK preset=0 fighter=0 scale=..%                            after it is made
...                                                       one pair per fighter
AB PRESET 0 spawned=6 failed=0 heapFree=..KB
AB PRESET 0 fight
AB DIE preset=0 fighter=.. tick=..                        one per death
AB RESULT preset=0 seed=1 winner=0 ticks=211 alive0=2 alive1=0 hp0=924 hp1=0
AB PRESET 0 teardown removed=.. (floor reload)
AB PRESET 1 reload floor
AB ARENA leave
AB ENEMY REGISTER preset=1 ...                            the same again for presets 1 to 5
...
AB RESULT preset=5 seed=1 winner=1 ticks=266 alive0=0 alive1=4 hp0=0 hp1=5539
AB PRESET 5 teardown removed=..
AB SELFPLAY DONE
```

Fighters per preset: 6, 6, 8, 8, 10, 12. The six `AB RESULT` lines must equal
`docs/autobattler/selfplay_expected.txt` exactly.

Problem lines: `AB SPAWN FAIL` (an enemy could not be made; the fight still runs without
it), `AB ANIM MISSING` (an animation index that doesn't exist for that enemy; skipped),
`AB PUPPET LOST` (something else removed a puppet), `AB WARN`, `AB CAMERA FAIL`,
`AB ENEMY SKIP`, `AB BOARD WARN`, `AB BOARD no onyon pair`. `AB CRASH the crash log follows`
means the game crashed; in this build the crash log (registers, stack trace) goes straight
to the log instead of waiting for the crash screen's button sequence.

## 6. Likely first-boot failures, most likely first

Each with what the log shows and what to try. Knobs are at the top of
`src/autobattler/game/abArena.cpp`; rebuild and reinstall after any change (section 2).

1. **The build fails.** The Metrowerks compiler never ran on the new code in the cloud;
   it was only type-checked with g++ against the decomp headers. Shows: a compiler error
   in `src/autobattler/game/abArena.cpp` or in a hook (`src/sysGCU/gameflow.cpp`,
   `src/sysGCU/system.cpp`, `src/plugProjectKandoU/vsGameSection.cpp`,
   `src/plugProjectYamashitaU/generalEnemyMgr.cpp`, all inside `#ifdef AB_SELFPLAY`), or a
   linker error about an undefined symbol. Suspects: a declaration that starts with
   `::Game::`, the classes in an anonymous namespace (`ArenaState` has virtual functions),
   the multi-character constant `'SLID'`, the J2DPrint varargs calls, or a function that a
   header declares but the decomp never defines. Fix the line in the simplest way (for
   example drop the anonymous namespace around `ArenaState`, or use `static` instead) and
   say what you changed.
2. **No `AB` lines in the log.** OSReport isn't reaching the log. Check section 3 again
   (OSReport types ticked, Write to File on, the right `dolphin.log`). The game's OSReport
   goes out through the dev-kit UART, which Dolphin logs as "OSReport EXI"; "OSReport HLE"
   only works when Dolphin knows the symbols. If nothing works, report from the screenshots
   and the on-screen result lines.
3. **Out of memory while a floor loads.** Most likely at preset 5 (seven bosses). Shows: the
   log stops after `AB ENEMY REGISTER preset=N ...` or `AB ENEMY HEAP ... request=..KB`,
   then `AB CRASH` and a panic line with `Memory Alloc Error`; or
   `AB ENEMY HEAP ... too small, keeping the stock VS size`. Try: put the biggest enemy ids
   of that preset in `kSkipEnemyIds` (for example `{ 56, 69, NONE }` skips Beady Long Legs
   and Raging Long Legs; enemy ids are in `include/Game/enemyInfo.h`). Skipped enemies get
   `AB SPAWN FAIL ... reason=skip-list` and the fight and its result stay the same. Report
   the `AB ENEMY HEAP` numbers of every preset that loaded.
4. **A crash inside one enemy's own code.** Shows: the last lines are
   `AB SPAWN preset=P fighter=F ... enemyId=E (Name)` with no `AB SPAWN OK` after it (the
   crash was in making it), or `AB PRESET P spawned=..` or `AB PRESET P fight` followed by
   `AB CRASH` (the crash was in an enemy's per-frame update; the stack trace says which).
   Try: add that enemy id to `kSkipEnemyIds` and run again, so the remaining presets still
   report; report the crash log.
5. **A crash or hang at the floor reload between presets.** This path (the arena going back
   to the VS load state with a heap clear, as the game does when it goes down a hole) is
   new. Shows: `AB PRESET N reload floor`, `AB ARENA leave`, then `AB CRASH` or nothing,
   before the next `AB ENEMY REGISTER`. Try: set `ARENA_ONE_LOAD = 1`, which loads every
   preset's enemies once and plays all presets on one floor (needs the enemy heap to hold
   the whole roster; combine with `kSkipEnemyIds` for the bosses if memory runs out).
6. **Puppets that look wrong.** Some enemies start hidden or underground (snagrets,
   Hermit Crawmad, the Sheargrubs, Emperor Bulblax), some walk with IK legs that don't follow a
   moved body (Beady Long Legs, Raging Long Legs, Man-at-Legs), some keep doing their own
   per-frame things. Shows: usually nothing in the log, maybe `AB PUPPET LOST`. Report
   which enemy (the `AB SPAWN` lines give names and ids) and what it looks like.
7. **Wrong or missing animations.** The indices come from the enums in
   `include/Game/Entities/*.h`, not from the disc's animation lists. Shows:
   `AB ANIM MISSING enemyId=E anim=A`, or the owner sees the wrong motion (a walk that is a
   dig, an attack that is a death). The table is `kAnimSets` in `abArena.cpp` (idle, walk,
   attack, dead per enemy id); report the enemy and what plays.
8. **The board is in a wall, over a hole or off camera.** The board sits halfway between
   the two onyons of VS stage 0. Shows: `offFloor=` above 0, `AB BOARD WARN`, `AB BOARD no
   onyon pair`, or `AB CAMERA FAIL`; on screen, enemies floating or inside rock, or the
   camera facing a wall. Try: `ARENA_STAGE` 1, 2, ... (the order of
   `/user/abe/vs/stages.txt`), or the camera numbers `kCamDistPerHex`, `kCamPitch`,
   `kCamFov`. Heavy fog: the cave light and fog still follow Olimar's camera.
9. **A crash when a boss dies.** `deathProcedure()` also tells the boss music system the
   boss died. Shows: `AB DIE preset=5 ...` then `AB CRASH`. Try: put that boss in
   `kSkipEnemyIds`; report it.
10. **It looks hung but isn't.** The boot logos can wait up to about a minute and every
    preset waits 15 s at the loading screen. Only call it hung after 2 minutes with nothing
    new on screen or in the log; then report the last `AB` line.
11. **A RESULT line differs.** Should not happen: the rules core is integer-only and
    deterministic, and the arena only steps it. Check the expected file is current
    (section 5). If it is, the Metrowerks build of the core disagrees with g++ (signedness
    of `char`, a negative division, an uninitialised field): report the DIFF lines; the
    fix belongs in `src/autobattler/`, not in the arena.
12. **Louie or Olimar wander onto the board** (the owner pressed something). Cosmetic.

## 7. What to report back

Write the report as a file or message the owner can pass to the next session:

```
Commit: <git rev-parse HEAD>   Dolphin version: <Help > About>
Configure: python configure.py --non-matching --ab-selfplay [--map]
Build: OK | FAILED (paste the full error)
Boot reached: <logos | loading screen | arena | preset N | AB SELFPLAY DONE>
compare_selfplay.py output: <paste it all, and the --strict exit code>
Crash: none | <the AB CRASH section of the output, plus function names from
       build\GPVE01\main.elf.MAP for the SRR0 and stack addresses if you built with --map>
Per preset, what it looked like: <0: ... 1: ... 5: ...>
Screenshots: <paths>
Changes made to get this far: <none, or the exact edits and why>
```

Attach the `AB` lines of the run (or `dolphin.log` cut from the last `AB BOOT selfplay`
line on). Do not attach or commit anything from `orig\` or `disc\`, and do not commit the
build. If you changed code to get further, commit those changes on a branch only if the
owner asks, and push only to `origin`.
