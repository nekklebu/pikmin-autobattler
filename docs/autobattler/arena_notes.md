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
  animating, life gauge on, the engine's hit wobble off. Sized to about one hex (see "Puppet
  scale" below). Position (`setPosition(pos, true)`, never `false`), facing and health are
  written every frame from the core.
- **Events**: `EV_MOVE` glides between hex centres over the event's ticks with the walk
  anim; `EV_ATTACK` and `EV_CAST` face the target and play the attack anim; `EV_CAST` leap and
  any other hex change glide over 8 ticks; `EV_DAMAGE` plays the arena's own squash-and-stretch
  wobble, relative to the puppet's scale (not `addDamage(0, 0)`: the engine's wobble adds fixed
  amounts made for scale 1, `enemyBase.cpp:2483-2493`); `EV_DIE` plays the dead
  anim with `deathProcedure()` and, when it ends (at most 75 frames),
  `kill(EnemyKillArg(NotKilledByPlayer | LeaveNoCarcass))`, which gives the ghost and no
  carcass. Teardown kills quietly (`DisableDeathEffects`).
- **Anim indices**: a table per `enemyId` from the AnimID enums in
  `include/Game/Entities/*.h`. Every index is checked with `AnimMgr::getAnimByID` first; a
  missing one is logged once (`AB ANIM MISSING`) and skipped instead of panicking.
- **RNG**: the arena never calls `rand()`. The enemies' own code still may (effects).

## Puppet scale

### Why the size never changed (fixed)

For many builds the puppets were drawn at their natural size whatever scale was logged. The cause
was the arena's own per-frame `e->setPosition(pos, false)`:

1. The enemy's draw is the J3D model's joint world matrices from the **last** `J3DModel::calc()`
   before the draw. Enemy models load with `J3DMLF_UseImmediateMtx`
   (`enemyMgrBase.cpp:589`; the per-type `doLoadBmd` flags `0x...30` include it too), so their
   shapes are `J3DShapeMtxConcatView` (`J3DShapeFactory.cpp:67-79`), which read the world
   matrices at draw time (`J3DShapeMtx.cpp:307-312`, `:483`). `J3DModel::calc` builds them from
   `mPosMtx` (`J3DModel.cpp:615`).
2. The enemy's own `doAnimationCullingOff` builds `mPosMtx` from `makeSRT(mScale, rotation,
   position)` and calls `calc()` (`enemyBase.cpp:1710-1715`; Damagumo, BigFoot, Houdai do the
   same with their IK centre: `Damagumo.cpp:132-139, 413-418`). So `mScale` does reach the model.
3. But `Creature::setPosition(pos, false)` (`creature.cpp:108-127`) calls `updateTrMatrix()`,
   which for enemies is `makeTR(mPosition, rotation)`, **no scale** (`enemyBase.cpp:1524-1528`),
   copies it into `mPosMtx` and calls `calc()` again.
4. Frame order: `Section::main` draws, then updates (`section.cpp:184-189`); in the update the
   arena state runs `BaseGameSection::doUpdate()` (enemies animate with their scale) and **then**
   `arenaUpdate`, whose `animatePuppets` called `setPosition(pos, false)` on every live puppet
   (`abArena.cpp`, `ArenaState::exec`). So the last calc before every draw was the unscaled one.
   `mScale` itself was never touched, which is why the `AB SCALE` and `AB PUPPET` values looked right.

Consequences that match what was seen: every scale from 4% to 100% looked the same; the
leg-walking bosses were not special (their IK never runs on puppets: `startProgramedIK` is only
called from their Land state's cleanup, `DamagumoState.cpp:200`, `BigFootState.cpp:189`,
`HoudaiState.cpp:223`, and `IKSystemBase::makeMatrix` returns at once without it,
`IKSystemBase.cpp:169`); a dying puppet (which skips the position write) would snap to its real
scale. The J3D base scale (`setBaseScale`) is used by every calc, including the unscaled one
(`J3DModel.cpp:615`, `J3DJoint.cpp:19-21`); the 281dd16 experiment's report (base scale did
nothing, mScale 2% hid most models) does not fit this code in either direction, so treat that
report as unreliable rather than as evidence.

The fix: positions are written with `setPosition(pos, true)` (mPosition only), and the enemy's
own animation builds the scaled matrix the next frame. Never call `setPosition(pos, false)`,
`J3DModel::calc()` or anything else that rebuilds `mPosMtx` on a puppet after the enemies animate.

The engine's hit wobble (`scaleDamageAnim`, `enemyBase.cpp:2483-2493`) adds fixed amounts
(0.2 XZ, 0.25 Y by default) to `mScaleModifier`: on a 10% puppet that turns the model inside out.
The arena turns `EB_DamageAnimEnabled` off and plays its own wobble relative to the puppet's scale.

### How the size is chosen

`fitToHex` at spawn, after `init`, `puppetize`, the position and the idle motion:

- Sets scale 1 and runs the enemy's own `doAnimationCullingOff` (the same path the per-frame
  draw uses, IK bosses included), then reads every joint's world matrix: **reach** is the largest
  horizontal distance of a joint from the model origin, **height** the highest joint.
- Footprint radius = max(reach x 1.25 for the mesh past the joints, root collision sphere radius).
  The LOD radius is logged only (it is a culling radius, not the model's size).
- scale = 0.85 x hex radius x tune / footprint, capped so the model is at most 2.5 hex radii tall,
  clamped to 3%-150%, then x (1 + 0.15 per star above the first).
- `kSizeTune` (per enemy id, percent) adjusts single models by eye; it starts empty.
- Sets `mScaleModifier`, `mScale`, the root collision part scale, and bakes the scaled matrix.

Log: `AB SCALE enemyId=.. sphereR=.. lodR=.. reach=.. height=.. joints=.. jointR=.. hexR=..
tune=..% fit=..% stars=.. scale=..% drawn=..%`. `drawn` (also in `AB PUPPET`, with `drawnAt`,
and in the labels) is read back from the model matrix the next draw uses; it must equal the scale.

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

Sound and effects (switches in `abTuning.h`, research in `audio_fx_map.md`):

```
AB FX setup fx=1 static=off sfx=1 2d=1 music=1 jingles=1 enemySounds=0   once, when the arena state is made
AB MUSIC start preset=0 / AB MUSIC started   at the fight start, once per floor load (opens the sound gate)
AB SFX hit id=0x2808 preset=0 tick=..        first 3 of each kind per preset
AB FX bomb preset=0 tick=.. at=x,y,z         first 3 of each kind per preset
AB MUSIC stop preset=0 / AB MUSIC jingle win preset=0   at EV_END
AB SFX preset=0 played=.. failed=..          at teardown
AB FX preset=0 made=.. failed=.. skipped=..  at teardown (skipped: over 3 new effects in one frame)
AB SFX FAIL ... / AB FX FAIL ... / AB MUSIC FAIL ...   a guarded failure, skipped (first 5 per preset)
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
