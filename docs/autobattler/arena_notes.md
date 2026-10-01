# Self-play arena: hooks and flow

Milestone 1 (PLAN.md section 5). Built only with
`python configure.py --non-matching --ab-selfplay`, then `python -m ninja`. Without
`--ab-selfplay` the build is unchanged: same objects, same flags, same link order.

## Files

| File | What it does |
| --- | --- |
| `configure.py` | `--ab-selfplay` (refuses to run without `--non-matching`). Adds `-DAB_SELFPLAY` to the `autobattlerU` library and, through `extra_cflags`, to the four hooked files below. Adds `autobattler/game/abArena.cpp` to `autobattlerU` and to `link_order_callback`. |
| `tools/autobattler/mwcc_check.py` | Always passes `-DAB_SELFPLAY`, so the arena and the hooks are compile-checked in their self-play form. |
| `include/autobattler/game/abArena.h` | The four entry points the hooks call. |
| `src/autobattler/game/abArena.cpp` | The arena: VsGame state, puppets, board, camera, enemy registration, logging. Uses only `selfplayPresetCount`, `selfplaySetup`, `defaultData`, `AB_RESULT_FORMAT`, the Combat/Fighter/Event API and `UnitType::enemyId` from `ab_core.h`. |

## Hooks in game files (all inside `#ifdef AB_SELFPLAY`)

1. **`src/sysGCU/gameflow.cpp`, `GameFlow::createSection`**: forces
   `mActiveSectionFlag = SN_VSGame`. Boot logos still run (up to about a minute headless: the
   Nintendo logo waits for a button or 60 s), then the root menu creates the VS section
   instead of the title, every time.
2. **`src/plugProjectKandoU/vsGameSection.cpp`**:
   - `VsGame::FSM::init`: registers `ab::arenaCreateState()` instead of `new VSState`. The
     arena state has the id `VGS_VS`, which the stock game never enters, so no enum or
     state count changes.
   - `VsGameSection::onInit`: `ab::arenaBoot(this)` instead of starting in `VGS_Title`
     (same pattern as the JP `mE3version` block). It takes stage `ARENA_STAGE` (0) from
     `stages.txt` (or a default `StageData` if the list is empty), copies caveinfo and layout
     names like `TitleState::execVs`, sets `mEditNumber = 0` (a fixed layout when the stage
     has one), and starts `VGS_Load` with load type 1. After the stock 15 s VS load countdown,
     `LoadState` calls `postSetupFloatMemory` and transits to `VGS_VS`, the arena.
3. **`src/plugProjectYamashitaU/generalEnemyMgr.cpp`, `GeneralEnemyMgr::allocateEnemys`**:
   - At the top, `ab::arenaPrepareEnemies`: runs `selfplaySetup` for the preset about to be
     played (`sArena.preset`), counts the copies of each `enemyId` in it, calls
     `resetEnemyNum()` (drops the stock VS card enemies and any caveinfo enemies) and
     `addEnemyNum` for those types. It returns a larger heap size: largest free block of the
     floor heap minus 1.5 MB, capped at 12 MB. Only in VS mode.
   - At the end, `ab::arenaEnemiesAllocated`: logs the enemy heap use and calls
     `JKRSolidHeap::adjustSize()` to give the unused part back (skipped if the heap's tail
     was used).

4. **`src/sysGCU/system.cpp`, `preUserCallback`**: skips the crash screen's button sequence
   (A B X R L, d-pad, Z) and logs `AB CRASH the crash log follows`, so a crash prints its
   registers and stack trace to the OSReport log at once instead of waiting for a controller.

## One floor load per preset

Review change: the first version registered the enemy types of all six presets in one enemy
heap (about 32 types with Egg x10 and Rock x30 for DangoMushi, ShijimiChou for Damagumo and
seven bosses), so one heap overflow would stop the boot before any fight. Now each preset gets
its own floor load that registers only its own types. After a preset's 3 s hold the arena
transits to `VGS_Load` with `LoadArg(0, 1, true)` (clear the heap, load type 1), the stock
path the game takes when it goes down a hole: `clearHeap()` frees the floor with the
puppets in it, `setupFloatMemory()` loads it again, and after the 15 s VS countdown
`LoadState` returns to the arena. `arenaBoot` sets the preset counter once; the arena state
keeps it across reloads. Only the last preset's puppets are killed (quietly).

## The arena state (`abArena.cpp`)

- `exec`: `BaseGameSection::doUpdate()` (map, enemies, collision, particles) then one arena
  update. `draw`: updates our camera, then `BaseGameSection::doDraw()`. `pre2dDraw`: one
  J2DPrint status line. No VS rules, HUD, Pikmin, cards or win/lose screens run.
- **Board**: centred between the two VS start positions (onyons), rows running from side 0
  (Olimar's onyon) to side 1. Hex radius = 45% of the onyon distance / 12.5, clamped
  20-40. Hex heights from `mapMgr->getMinY`, ignored if more than 200 units off the centre.
- **Camera**: our own `LookAtCamera` on viewport 0, behind side 0, 55 degrees up,
  26 hex radii away, FOV 30, near/far 1/12800. The PlayCameras keep running but are not drawn.
- **Per preset**: `selfplaySetup(&combat, defaultData(), preset, 1)`, one puppet per fighter
  (`generalEnemyMgr->birth` + `init(nullptr)`), 1 s standing still, then one `combatStep` per
  frame (30 Hz), `AB RESULT` on `EV_END`, 3 s hold, floor reload, next preset. After the last
  one, `AB SELFPLAY DONE` and the arena idles. Finished results are also drawn on screen
  (J2DPrint), so a screenshot can stand in for the log.
- **Puppet**: the start state's `cleanup` runs, then `mCurrentLifecycleState` becomes an
  empty `EnemyFSMState` (id -1), so every per-type `mFsm->exec` does nothing. Also
  `hardConstraintOn`, `setAtari(false)`, `setEmotionNone`, not cullable, model shown,
  animating, life gauge on. Scaled so its collision sphere is 90% of the hex radius (15-100%).
  Position, facing and health are written every frame from the core.
- **Events**: `EV_MOVE` glides between hex centres over the event's ticks with the walk
  anim; `EV_ATTACK` and `EV_CAST` face the target and play the attack anim; `EV_CAST` leap and
  any other hex change glide over 8 ticks; `EV_DAMAGE` is `addDamage(0, 0)` (the game's
  squash-and-stretch wobble; there is no colour flash in the engine); `EV_DIE` plays the dead
  anim with `deathProcedure()` and, when it ends (at most 75 frames),
  `kill(EnemyKillArg(NotKilledByPlayer | LeaveNoCarcass))`, which gives the ghost and no
  carcass. Teardown kills quietly (`DisableDeathEffects`).
- **Anim indices**: a table per `enemyId` from the AnimID enums in
  `include/Game/Entities/*.h`. Every index is checked with `AnimMgr::getAnimByID` first; a
  missing one is logged once (`AB ANIM MISSING`) and skipped instead of panicking.
- **RNG**: the arena never calls `rand()`. The enemies' own code still may (effects).

## Log lines (OSReport)

```
AB BOOT selfplay presets=6 units=.. heapFree=..KB
AB BOOT stage=0 caveinfo=... layout=... edit=0
AB ENEMY REGISTER preset=0 enemyId=1 (...) count=1    one per type in this preset
AB ENEMY HEAP types=.. free=..KB request=..KB
AB ENEMY HEAP size=..KB used=..KB
AB ENEMY HEAP shrunk to ..KB, section heap free=..KB
AB ARENA enter preset=0 heapFree=..KB
AB BOARD centre=x,y,z forward=fx,fz/1000 hexRadius=.. onyonDist=.. offFloor=0
AB CAMERA distance=..
AB ARENA start preset=0 of 6
AB PRESET 0 setup fighters=6
AB SPAWN preset=0 fighter=0 side=0 type=.. enemyId=1 (...) hex=24   before birth
AB SPAWN OK preset=0 fighter=0 scale=..%                            after init and puppetize
AB SPAWN FAIL preset=%d type=%d enemyId=%d reason=...                when a birth fails
AB PRESET 0 spawned=6 failed=0 heapFree=..KB
AB PRESET 0 fight
AB DIE preset=0 fighter=4 tick=..
AB RESULT preset=0 seed=1 winner=0 ticks=211 alive0=2 alive1=0 hp0=924 hp1=0
AB PRESET 0 teardown removed=.. (floor reload)
AB PRESET 1 reload floor
AB ARENA leave
AB ENEMY REGISTER preset=1 ...                         the next floor load
...
AB PRESET 5 teardown removed=..
AB SELFPLAY DONE
```

The `AB RESULT` lines must match `docs/autobattler/selfplay_expected.txt` (the native
`sim fight 1`). Warnings: `AB ANIM MISSING`, `AB PUPPET LOST`, `AB WARN`, `AB CAMERA FAIL`,
`AB ENEMY SKIP`, `AB BOARD WARN`. `AB CRASH` precedes a crash log.
`tools/autobattler/compare_selfplay.py <dolphin.log>` checks a log; the PC runbook is
`docs/autobattler/pc_checklist.md`.

## Tuning (top of `abArena.cpp`)

`ARENA_STAGE`, `ARENA_EDIT`, hex radius limits and board share, model fill, camera distance,
pitch and FOV, intro/hold/death frame counts, enemy heap reserve and cap. Two fallbacks for
the first boots:

- `kSkipEnemyIds`: enemy ids the arena never registers or spawns (`AB SPAWN FAIL ...
  reason=skip-list`). The fights and their `AB RESULT` lines don't depend on the puppets.
- `ARENA_ONE_LOAD = 1`: one floor load registers every preset's enemy types and all presets
  play on it (the original design), for when the floor reload misbehaves.
