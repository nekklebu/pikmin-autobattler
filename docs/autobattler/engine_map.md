# Pikmin 2 engine map

What the autobattler's engine glue needs to know about Pikmin 2, from the decomp's code. Written by the ab-map workflow; check anything marked uncertain before relying on it.

## Enemies

All paths are under the repo root. "Y/" means `src/plugProjectYamashitaU/`, "N/" means `src/plugProjectNishimuraU/`, "M/" means `src/plugProjectMorimuraU/`. Headers are in `include/Game/` and `include/Game/Entities/`.

### 1. Spawning at runtime
- `EnemyBase* GeneralEnemyMgr::birth(int enemyID, EnemyBirthArg&)` is at `Y/generalEnemyMgr.cpp:688`.
  - It maps the ID to the owning manager with `EnemyNumInfo::getOriginalEnemyID` and `getIEnemyMgrBase`, sets `arg.mTypeID`, and calls `EnemyMgrBase::birth` (`Y/enemyMgrBase.cpp:202`).
  - It returns nullptr if the type has no manager or its pool is full. Pool lookup is `getEnemyByID`, which takes the first non-`EB_Alive` object of that type.
- The working spawn pattern is `VsGame::TekiMgr::birth` (`src/plugProjectKandoU/vsTekiMgr.cpp:45`) and the Piklopedia (`src/plugProjectKandoU/singleGS_Zukan.cpp`, about line 1590):
  - `EnemyBirthArg a; a.mPosition=...; a.mFaceDir=...; EnemyBase* e = generalEnemyMgr->birth(id, a); e->init(nullptr);`
  - `init(nullptr)` (Creature::init, which calls `onInit` and `onInitPost`) is mandatory.
- `EnemyBirthArg` fields (`include/Game/EnemyMgrBase.h:31`):
  - `mPosition` and `mFaceDir` (radians) are the ones that matter.
  - `mTekiBirthType` becomes `mDropGroup`. Leave it at 0 (EDG_None), which goes straight to the Living state. Nonzero values start in drop or wait-for-Pikmin/Navi states.
  - `mExistenceLength` should stay 0. A value above 0 auto-kills the enemy.
  - `mIsInPiklopedia`: set it to false so the kill does not touch kill stats and Piklopedia (`setZukanVisible`, `enemyBase.cpp:1432`).
  - `mGenerator` can be nullptr. `mTypeID` is filled in by birth.
- `EnemyBase::birth` (`Y/enemyBase.cpp:1475`) calls `shadowMgr->addShadow` unconditionally, so `shadowMgr` must exist. It uses `lifeGaugeMgr` only if non-null, but gauges are created at enemy construction, so `lifeGaugeMgr` must exist before `allocateEnemys`. `BaseGameSection` creates it at `baseGameSection.cpp:2189`, before the enemy allocation.
- Each type needs its own `EnemyMgrBase`, created only in `GeneralEnemyMgr::allocateEnemys(u8 playerMode, int heapSize)` (`generalEnemyMgr.cpp:751`).
  - It loops over `gEnemyInfo[]`. For every type with `EFlag_UseOwnID` and a registered count above 0, it calls `createEnemyMgr(viewNum, id, count)` (line 207).
  - `createEnemyMgr` is a big switch from ID to `new X::Mgr(limit, viewNum)`. There is no default case, so an unknown ID leaves `mgr` uninitialised and crashes.
  - It then calls `mgr->alloc()`, which does `createObj(limit)`, runs each `constructor()`, and then `doAlloc()`. `doAlloc()` calls `EnemyMgrBase::init`, which runs `loadResource`, `initParms`, `initObjects` and `initGenerator`.
  - Pool size (`mObjLimit`) equals the registered count. Every object is built up front (model, collision tree, stone object).
- Registering which types a floor needs: `generalEnemyMgr->addEnemyNum(id, count, nullptr)` (line 816).
  - It adds `count * members` for the type, plus child types from `gEnemyInfo` (`mChildID`/`mChildNum`). Kabuto adds 5 Stone per larva. Damagumo adds 25 ShijimiChou. DangoMushi adds Egg and Rock.
  - Sources in the game:
    - Generator files: `GenObjectEnemy::doRead` (`Y/genEnemy.cpp:369-435`).
    - Cave map parts: `src/plugProjectKandoU/gameMapParts.cpp:435`.
    - VS mode: `GameMessageVsAddEnemy` leads to `VsGameSection`'s `mTekiMgr->entry(id,count)` (`vsGameSection.cpp:898`, `vsTekiMgr.cpp:24`), which calls `addEnemyNum`. The cave branch of `BaseGameSection::initGenerators` sends seven of these at `baseGameSection.cpp:2279-2297`: Hanachirashi 4, Sarai 4, Rock 12, BombOtakara 2, Tank 4, Wtank 4, Tobi 20.
  - For the arena, call `addEnemyNum` for every type you will ever use.
    - Timing: after `generalEnemyMgr` is created and before `allocateEnemys` (`baseGameSection.cpp:2321` in the cave path, `:818` in the mapMgr path). `VsGameSection::onSetupFloatMemory` (`vsGameSection.cpp:365`) runs in that window.
    - Sharing: `EnemyTypeID`s without `EFlag_UseOwnID` (Pom colours, Stone, UmiMushi/UmiMushiBlind) share the parent's manager.
    - Late additions: types added after `allocateEnemys` have no manager, and `birth` returns nullptr.
- Resources load synchronously inside `createEnemyMgr`: `/enemy/data/<name>/model.szs` and `anim.szs` (`Y/enemyMgrBase.cpp:519-569`). Parameters come from `/enemy/parm/enemyParms.szs` (mounted as `gParmArc`, then freed). The `Kochappy` and `Chappy` base managers reuse the model data and anim manager already loaded for a sibling type (`Y/KochappyBase*.cpp`, `ChappyBaseMgr`).

### 2. Memory
- Enemies live in one `JKRSolidHeap` created in `allocateEnemys`, which is never freed piecemeal. Sizes are in `include/BuildSettings.h:29-32`: STORY 0x200800, CM 0x177000, **VS 0x1C2000**, ZUKAN 0xFA000. The mode picks the size, and a non-negative `heapSize` argument overrides it.
- The heap is carved out of the section's current heap, so it is also limited by free memory there.
- `GeneralEnemyMgr::useHeap()` (line 874) calls `killAll()`, frees the solid heap and clears the managers, which allows a re-allocation.
- No per-type cost is stated in the code. `sys->heapStatusStart/End` (`sysGCU/system.cpp:1000`) are empty stubs.
  - To measure, log `generalEnemyMgr->mHeap->getFreeSize()` around each `createEnemyMgr`.
- Cost scales as a fixed per-type part (model, anims, parms, collision text) plus a per-object part (`SysShape::Model`, collision tree, `EnemyStone::Obj`). The Kochappy and Chappy bases use `J3DMODEL_ShareDL`; the default `EnemyMgrBase::createModel` uses `CreateNewDL`. Textures may go to ARAM (`LoadResource::ArgAramOnly`).
- Limits on loading many types: the solid heap size, plus children (Stone, ShijimiChou) inflating pools. The VS heap is sized for the 7 VS types, so raise `ENEMY_HEAP_SIZE_VS` or pass a larger `heapSize`.

### 3. Puppeting
Frame order (`src/plugProjectKandoU/baseGameSection.cpp:289`): `doAnimation` (enemy `update()`, which runs the AI, then enemy `doAnimation`), then `doEntry`, then collision and `doSimulation`, then the virtual `onUpdate()` (line ~354). Write puppet state in `onUpdate` and it applies next frame.

There are two state machines per enemy:
- `mLifecycleFSM` (`EnemyBaseFSM::StateMachine`; ids `EBS_Drop..EBS_Fit`, `EnemyBase.h:702`). `Living::update` calls `doUpdate()` (which runs the AI), then `doUpdateCommon()`, `lifeRecover()` and `injure()`.
- Per-type `mFsm` (for example `KochappyBase::FSM`, states `KOCHAPPY_Wait`..). Its current state is stored in `EnemyBase::mCurrentLifecycleState` (a misleading name). Every per-type `doUpdate()` does `mFsm->exec(this)`, which calls `mCurrentLifecycleState->exec(enemy)`. Attacks happen only inside those state `exec` methods (keyed off animation events).

Recommended puppeting:
1. After `init(nullptr)`, call `e->mCurrentLifecycleState->cleanup(e)`. This undoes start-state flags; it is needed for states like Ujia/Tobi Stay.
2. Assign `e->mCurrentLifecycleState` to our own `EnemyFSMState` subclass (`include/Game/EnemyStateMachine.h:62`) whose `exec`, `init` and `cleanup` are empty. The AI is then frozen but the lifecycle still animates, draws, and runs the life gauge. Do not leave `mCurrentLifecycleState` null, because `exec` would crash.
3. Set `e->hardConstraintOn()`, which sets `EB_HardConstrained` and mass 0 (`enemyBase.cpp:3343`). `LivingState::simulation` (line 410) then skips `collisionMapAndPlat`, so nothing moves the position. `onInit` calls `resetEvents()`, so apply flags after `init`.
4. `e->setAtari(false)` (virtual on Creature). `Creature::checkCollision` (`src/plugProjectKandoU/creature.cpp:616`) returns early if either side is not atari. This stops enemy-enemy, Pikmin and Navi collisions. Ujia and Tobi Stay states do the same.
5. Also `e->setEmotionNone()` (avoids battle BGM and Navi bitter auto-targeting), `disableEvent(0, EB_Cullable)` (keeps update and animation running off-camera; Ujia does this), and `enableEvent(0, EB_Animating)`. Without `EB_Animating`, `State::animation` (`enemyBase.cpp:72`) takes `doAnimationCullingOn` and the model does not animate.
6. Each frame write `e->mPosition` with `setPosition(p, true)` and `e->updateFaceDir(rad)` (sets `mFaceDir` and `mRotation.y`). `doAnimationCullingOff` (line 1689) rebuilds the model matrix from `mScale`, `mRotation + mDamageAnimRotation + mStunAnimRotation` and `mPosition`. Do NOT use `setPosition(p, false)` after the enemies animate: it rebuilds the matrix with `updateTrMatrix` (`makeTR`, no scale) and recalculates the model, and that unscaled calc is what gets drawn (`docs/autobattler/arena_notes.md`, "Puppet scale").
7. Keep y at or above -500. `Creature::checkHell` (`creature.cpp:523`) silently kills anything lower, through `gotoHell`.

Per-type bring-up problems:
- Start states after `init`: Kochappy Wait, Chappy Sleep, Frog/Tank/Kabuto Wait, and KumaChappy/ElecBug Turn.
- Hidden or burrowed at start: Ujia and Tobi (Stay), Damagumo (Stay), KingChappy (HideWait), Fix-Kabuto (FixStay). Stay sets `EB_ModelHidden`, `EB_Invulnerable` and `hardConstraintOn`, and clears `EB_Animating` and `EB_LifegaugeVisible` (`N/UjiaState.cpp:96`). The Stay `cleanup` restores these except the life gauge, so re-enable `EB_LifegaugeVisible`.
- Extra per-type `doUpdate` work still runs after our state is in place: Damagumo IK, KumaChappy `updateTargetDistance`, Tobi mouth slots.
- KingChappy `doUpdate` has `P2ASSERTLINE(235, mapMgr->mSeaMgr)` (`M/kingChappy.cpp:226`). The arena map may need a `mSeaMgr` (unsure).
- Pikmin and Navi: a parked AI never targets anything. Pikmin would only hurt puppets through collision (off via `setAtari(false)`). A global alternative is `GAMESYS_DisableCollision`.
- Pausing every enemy at once: clear `GeneralEnemyMgr::GEM_DoSimulate` in `generalEnemyMgr->mFlags`.

### 4. Animations
- `EnemyBase::startMotion(int animIdx, SysShape::MotionListener* l)` (`enemyBase.cpp:2325`). Pass nullptr and the enemy itself becomes the listener.
  - It restarts at frame 0, so call it only on change.
  - An invalid index hits `JUT_PANIC "go to hell !"` (`src/sysGCU/sysShape.cpp:45`). Validate against the enum's `AnimCount`.
- Control helpers: `setAnimSpeed(f32)`, `setMotionFrame`, `getMotionFrame`, `getMotionFrameMax`, `getCurrAnimIndex`, `stopMotion`.
  - The default speed is 30 frames per second of `sys->mDeltaTime` (`Y/enemyAnimatorBase.cpp:4`, and `doAnimationUpdateAnimator`).
- Animations loop only if the anim data has LOOP_START/LOOP_END keys (`sysShape.cpp:133`). Those keys are on the disc, not in the repo.
  - Otherwise the animation clamps on its last frame and fires `KEYEVENT_END` (1000) once.
  - Poll `e->mCurAnim->mIsPlaying && e->mCurAnim->mType == KEYEVENT_END`. `mIsPlaying` is reset at the start of each `doAnimationCullingOff`, so poll between frames.
  - Hit frames are key events. For Kochappy, KEYEVENT_2 is the bite and KEYEVENT_3 is the swallow (`Y/kochappyState.cpp:410`).
- Index to anim by type (enum names from the headers). "Idle" means the state-machine wait anim.
  - Kochappy (1), BlueKochappy (44), YellowKochappy (45), all `KochappyBase.h`: Wait 6, Move 3, Attack 0, Dead 1, Flick 2, Turn 7, Eat 8, Press 4.
  - Chappy (2), BlueChappy (42), YellowChappy (43), `ChappyBase.h`: idle Wait2 6, Sleep 4, Move1 3, Attack 0, Dead 1, Flick 2, WaitAct1 7 (turn), WaitAct2 8 (chew).
  - KumaChappy (35): Move 3, Attack 0, Dead 1, Flick 2, Turn 6, Eat 7, Lost 5. It has no plain idle; Lost is the nearest.
  - UjiA (12): Move 4, Attack1 5, Dead 0, Appear 2, Dive 3. No idle.
  - Tobi (14): Move 4, Fly 5, Attack1 6, Attack2 7, Dead 0, Eat 8. No idle.
  - ElecBug (28): Wait 2, Move 1, Charge 3, Discharge 4 (the attack), Dead 0, Turn 5.
  - Frog (17): Wait1 1, Wait2 2, Move 3, Turn 4, Jump 5, Attack 8, Dead 0.
  - MaroFrog (18) derives from `Frog::Obj`, so presumably the same indices. The real order is in `enemyAnimMgr.txt` on disc, so this is unverified. Uncertain.
  - FireOtakara (59), `OtakaraBase.h`: Wait 0, Move 1, Turn 2, Attack 3, Dead 10.
  - Tank (24): Wait 5, Move 1, Attack 3, Dead 0, Flick 2, Turn 4.
  - Kabuto (75): Wait 5, Move 1, Attack 3, Dead 0, Flick 2, Pivot 4. The Fix variants use 6-12.
  - KingChappy (53): Move 6, Attack 0, Dead 3, Flick 5, Caution 12, Turn 11, HideWait 10.
    - It uses a blend animator. Use `Obj::startMotionSelf(idx, nullptr)` (`M/kingChappy.cpp:1079`); plain `startMotion` may also work (unsure).
  - Damagumo (56): Wait 2, Landing 1, Flick 3, Dead 0. There is no walk or attack anim; it walks through IK in `updateIKSystem` (unsure how that looks when parked).

### 5. Hits and death
- Hit: `e->addDamage(dmg, flickSpeed)` (`enemyBase.cpp:2748`) sets `mInstantDamage` and `EB_TakingDamage`.
  - `scaleDamageAnim()` runs in `doUpdateCommon` and does a squash/stretch wobble (timing from the parms' `mDamageScaleDuration`).
  - `injure()` then subtracts the damage from `mHealth`. `addDamage(0,0)` gives the wobble only.
  - It does nothing if `EB_Invulnerable` is set.
  - No generic colour flash was found (not found).
- Health: `mHealth` and `mMaxHealth` come from parms in `setParameters`. `lifeRecover()` regenerates each frame by `mRegenerationRate`, so overwrite `mHealth` and `mMaxHealth` from the core each frame.
  - Nothing in the lifecycle state kills on 0 HP; death is the AI's job.
  - The life gauge is a 32-segment pie (`include/LifeGaugeMgr.h`, `Y/lifeGaugeMgr.cpp`). It shows `mHealth/mMaxHealth`, is shown only while `EB_LifegaugeVisible` is set and the enemy is on screen (`AILOD_IsVisible`), and sits `mLifeMeterHeight` above the origin.
- Death with the normal effect, following the AI's `StateDead`:
  - `e->startMotion(DEAD, nullptr); e->deathProcedure();`. This plays the bomb effect and SE and clears `CF_IsAlive`.
  - When END fires: `EnemyKillArg k(CKILL_NotKilledByPlayer | CKILL_LeaveNoCarcass); e->kill(&k);`. It must be `EnemyKillArg`, because `onKill` checks the name string.
  - This gives the ghost effect and skips the carcass pellet, bitter drops and kill stats. It ends in `becomeCarcass`, `mMgr->kill`, and the pool object becomes reusable.
- Avoid `kill(nullptr)`, which is what the AI does. It turns the enemy into a carried carcass pellet.
- Round teardown: `generalEnemyMgr->killAll()` (line 533) uses `DisableDeathEffects | LeaveNoCarcass | NotKilledByPlayer`. `EnemyMgrBase::killAll` panics if `mNumObjects != 0` afterwards.
- Re-birth reuses the same object. Re-apply scale and the puppet setup on every birth.

### 6. Scale
- Copy the precedents in `M/kingChappy.cpp:61` and `M/blackMan.cpp:119`, after `init`:
  - `e->mScaleModifier = s; e->mScale = Vector3f(s); e->mCollTree->mPart->setScale(s);`
  - Optionally `e->mCurLodSphere.mRadius = s * parms.mOffCameraRadius`.
- `EnemyBase::setScale(f32)` (`EnemyBase.h:575`) sets only the first two lines.
- `scaleDamageAnim` and KingChappy's `doUpdate` (line 236) rebuild `mScale` from `mScaleModifier`, so always set `mScaleModifier`.
- `AppearState::cleanup` resets `mScale` to 1, but that state is never entered with birth type 0.
- Per-type shadow sizes are fixed (for example Kochappy 10), so shadows likely do not scale (unsure).
- For hex sizing, read `e->mBoundingSphere.mRadius` (set in `setParameters`, before any scaling) and multiply by the scale.
- The drawn size is the scale in `mModel->mJ3dModel->mPosMtx` after the last `calc()` before the draw, not `mScale` itself. Anything that recalculates the model after the enemy's own animation (`Creature::setPosition(p, false)`, a direct `calc()`) without the scale wins. Sizing from the joints: run `doAnimationCullingOff()` at scale 1 and read `mModel->mJoints[i].getWorldMatrix()` (the arena's `fitToHex`).
- `scaleDamageAnim` adds fixed amounts (parms `fp02`/`fp03`, 0.2/0.25) to `mScaleModifier`, so `addDamage` wobbles a small enemy far out of proportion.

## Sections and arenas

All paths are under the repo root. `orig/` is empty in the cloud session, so anything that lives in disc files is marked "not found".

### 1. Section flow from boot

- **Entry point.** `src/sysBootupU/sysBootup.cpp` `main()` runs `System::initialize()`, then `(new System())->run()`.
  - `src/sysGCU/system.cpp:460` creates `new GameFlow`.
  - `system.cpp:481` loads `Game::gGameConfig.load("gameConfig.ini")`.
  - `system.cpp:736` calls `mGameFlow->run()`.
- **`GameFlow::run()`** (`src/sysGCU/gameflow.cpp:78-99`) loops forever. Each pass it makes an exp heap, calls `setSection()`, then `mSection->init()`, `run()`, `exit()`, then frees the heap.
- **`GameFlow::setSection()`** (`gameflow.cpp:105-122`) only handles two flag values.
  - `SN_Boot` creates `BootSection` and sets the flag to `SN_RootMenu`.
  - `SN_RootMenu` creates `RootMenuSection` and sets the flag to `SN_MainTitle`.
  - The flag is `static u32 GameFlow::mActiveSectionFlag`. The `GameFlow::SectionNames` enum is in `include/GameFlow.h`, and `SN_VSGame` = 30.
- **`RootMenuSection`** (`src/sysGCU/rootMenuSection.cpp`) is a `MenuSection`.
  - `MenuSection::run()` (`src/sysGCU/menuSection.cpp:24`) loops `runChildSection()` until `mIsDone`. Nothing in the code read sets `mIsDone`.
  - `runChildSection()` (`menuSection.cpp:34`) makes a child exp heap and calls `setChildSection(heap)`.
  - `RootMenuSection::setChildSection` (`rootMenuSection.cpp:24`) returns `GameFlow::createSection(heap)`.
  - It then runs `init()`, `run()`, `exit()` on the child and deletes it.
- **`GameFlow::createSection`** (`gameflow.cpp:148-174`) switches on `mActiveSectionFlag`.

| Flag | Section created |
| --- | --- |
| `SN_Demo` | `Demo::Section` |
| `SN_MainTitle` | `Title::Section` |
| `SN_SingleGame` | `Game::SingleGameSection` |
| `SN_ChallengeGame` | `Game::VsGameSection(heap, false)` |
| `SN_VSGame` | `Game::VsGameSection(heap, true)` |
| anything else | `Title::Section` |

  - At the end it resets the flag to `SN_MainTitle`. After a section exits, the loop returns to the title.
- **How VS is normally chosen.** `src/sysGCU/titleSection.cpp:384-390` (`doUpdateMainTitle`) maps the title menu choices (Story, Challenge, Vs) to `SN_SingleGame`, `SN_ChallengeGame` and `SN_VSGame`.
  - The debug D-pad shortcuts (`gGameConfig.mParms.mShortCutUp/Down/Left/Right`, default -1) are gated by `mDoCheckShortCut`, which is set false at `titleSection.cpp:56`.
  - No code turns `mDoCheckShortCut` on (not found).
- **Boot cost.** `BootSection` (`src/sysGCU/bootSection.cpp`) shows the progressive-scan prompt, the Nintendo logo and the Dolphin logo.
  - The US path at `bootSection.cpp:~1600` (`SID_InitNintendoLogo`) waits for any button press (after 1.5 s) or 60 s.
  - The progressive prompt auto-decides after 10 s (`updateProgressive`, line 1090).
  - So a headless boot has up to about a minute of dead time. The exact US `#if` path was not verified. Uncertain.
- **Least invasive direct boot into VS.** Add an `#ifdef AB_SELFPLAY` in `GameFlow::createSection`, or at the `SN_RootMenu` case of `setSection`. Force `mActiveSectionFlag = SN_VSGame` before the switch. This skips Title and the main menu.
  - The second `VsGameSection` state also needs to skip `VGS_Title` (next section).
  - `SingleGameSection` is a poor target. `onInit` (`src/plugProjectKandoU/singleGameSection.cpp:279`) starts in `SGS_File` (file select and memory card), and the state flow is much heavier.

### 2. VsGameSection

Files: `include/Game/VsGameSection.h`, `include/Game/VsGame.h`, `src/plugProjectKandoU/vsGameSection.cpp`, `vsGS_Title.cpp`, `vsGS_Load.cpp`, `vsGS_Game.cpp`, `vsGS_VSGame.cpp`, `vsStageData.cpp`, `vsTekiMgr.cpp`.

**Class layout**
- `VsGameSection : BaseGameSection : BaseHIOSection : Section`.
- The same class serves VS (`mIsVersusMode == true`) and Challenge (`false`).
- `onInit` sets `gameSystem->mMode` to `GSM_VERSUS_MODE` or `GSM_ONE_PLAYER_CHALLENGE`.

**Startup order**
1. `Section::run` (`src/sysGCU/section.cpp:~300`) runs `loading()`, `fadeIn()`, `main()`, `fadeOut()`.
2. `main()` loops `draw(gfx)` then `update()`. `update()` calls the virtual `doUpdate()` and `draw()` calls `doDraw()`.
3. `BaseGameSection::init` (`baseGameSection.cpp:225`) loads the GameSystem over DVD, creates the movie player, J3D, Lib2D and Game2DMgr, and calls `sys->setFrameRate(2)`. That makes `sys->mDeltaTime = 2/60`, about 30 Hz. Then it calls `onInit()`.
4. `VsGameSection::onInit` (`vsGameSection.cpp:164-236`) does these in order:
   - sets the mode;
   - calls `setupFixMemory()` (creates NaviMgr, PikiMgr, PelletMgr and particle managers);
   - loads the stage lists;
   - creates `VsGame::FSM` (states Title, Load, Game, VS, Result, registered in `FSM::init`, lines 44-52);
   - calls `mFsm->start(this, VsGame::VGS_Title, nullptr)` at line 211.
5. A JP-only block at lines 200-209 (`mE3version`) already does the skip we want. It builds a `VsGame::LoadArg`, fills `mCaveInfoFilename` and `mContainer1`, and calls `mFsm->start(this, VGS_Load, &load)`. It is the template for the self-play boot.

**Stage selection.** `vsGS_Title.cpp:330-352` (`TitleState::execVs`, `ExitFinished`) is what must be replicated when Title is skipped.
- `gameSystem->mMode = GSM_VERSUS_MODE`.
- `section->mVsStageData = VsGameStageList->getStageData(n)` and `section->mVsStageNum = n`.
- `strcpy(section->mCaveInfoFilename, data->mCaveInfoFilename)` and `strcpy(section->mEditFilename, data->mStageLayoutFilePath)`.
- `section->mContainer1 = data->mPikiContainer`.
- `playData->setDopeCount(...)` and `section->mTimeLimit = 0.999f + data->mTimeLimit`.
- `section->mEditNumber` (-2 random, -1 none, 0..2 a layout edit).
- Then `transit(section, VGS_Load, &LoadArg(0,0,0))`.
- `mVsStageData` must be non-null. `LoadState::exec` (`vsGS_Load.cpp:~80`) reads `mVsStageData->mIndex2D` to build the `"vs%02d"` floor-title id. `createVsPikmins` (`vsGameSection.cpp:739`) reads `mVsStageData->mStartNumSpicy` and `mStartNumBitter`. `createYellowBedamas` reads `mStartNumYellowMarbles`.
- A locally built `VsGame::StageData` also works (default constructor: `"caveinfo.txt"`, layout `"random"`, 7 yellow marbles).

**Stages that exist.**
- `loadVsStageList` (`vsGameSection.cpp:454`) reads `/user/abe/vs/stages.txt` from the disc into `VsGame::StageList`. That is a list of `VsGame::StageData` (`VsGame.h`): caveinfo filename, `PikiContainer`, time limit, dope counts, `mIndex2D`, `mStageLayoutFilePath`, `mStartNumYellowMarbles`.
- The list contents (names, count, which files) are **not found** in the repo.
- Challenge stages come from `/user/Matoba/challenge/stages.txt`.
- `vsGS_Title.cpp:24` has `cMaps[4]`: `caveinfo.txt`, `caveinfo_metal.txt`, `caveinfo_conc.txt`, `caveinfo_tsuchi.txt`. These look like the four VS map families. They are only used as an initial default, and `execVs` overwrites them from `stages.txt`.
- Arenas are cave floor 0. `BaseGameSection::setupFloatMemory` has no `mapMgr` in a cave, so it takes the cave branch (`baseGameSection.cpp:2254-2299`).
  - It loads `user/Mukki/mapunits/caveinfo/<getCaveFilename()>` via `Cave::CaveInfo::load`.
  - In VS, if `mEditFilename != "random"`, it reads `user/Abe/vs/<mEditFilename>` into `Cave::EditMapUnit` and calls `setEditNumber(getVsEditNumber())`.
  - Then `new RoomMapMgr(info)` and `createRandomMap(getCurrFloor(), mapunit)` (`gameMapParts.cpp:898`).
  - The layout is **random unless an edit layout applies**. The game RNG builds it, so it differs every boot.
  - `MapUnitGenerator::createEditMapInfo` (`src/plugProjectNishimuraU/MapUnitGenerator.cpp:58`) uses the edit layout only if `mEditNum >= 0`, or if `mEditNum < -1` with probability `mChanceOfUse`. `-1` means always fully random.

**Spawns**
- Enemies: `setupFloatMemory` lines 2278-2299 send `GameMessageVsAddEnemy` for Hanachirashi 4, Sarai 4, Rock 12, BombOtakara 2, Tank 4, Wtank 4 and Tobi 20.
  - `GameMessageVsAddEnemy::actVs` calls `VsGame::TekiMgr::entry(id, count)`, which calls `generalEnemyMgr->addEnemyNum(id, count, nullptr)`. `allocateEnemys(mPlayerMode, -1)` follows at line 2321.
  - `VsGame::TekiMgr::birth(int nodeIdx, Vector3f&, bool setTimeLimit)` (`vsTekiMgr.cpp:~55`) builds an `EnemyBirthArg` (random `mFaceDir`, `mPosition`, optional `mExistenceLength = 50`) and calls `generalEnemyMgr->birth(id, arg)`, then `teki->init(nullptr)`.
  - It is hard-wired to VS card and treasure logic.
- Pikmin: `GameState::do_init` (`vsGS_Game.cpp:~84`) calls `createVsPikmins()` (5 x handicap red and blue leaves at the onyons) and `initCardGeneration()`.
  - `VSState::do_init` (`vsGS_VSGame.cpp:~20`) instead calls `createFallPikmins(mContainer1, 0)`.
- Marbles and cards: `postSetupFloatMemory` (`vsGameSection.cpp:397`) calls `createRedBlueBedamas`, `createYellowBedamas(7)` and `initCardPellets()` unconditionally in VS.
  - `onSetupFloatMemory` (line 365) creates `VsGame::TekiMgr` and `CardMgr` and registers the marble pellet configs.
- Navis: `BaseGameSection::initGenerators` (`baseGameSection.cpp:~850-950`) births both navis at the red and blue onyon positions in VS mode.
  - It has a `P2ASSERT` that both onyons exist, so the VS map must contain onyons.
  - `calcVsScores` dereferences `ItemOnyon::mgr->getOnyon` every frame.

**Per-frame hooks**
- **Update chain.** `VsGameSection::doUpdate` (`vsGameSection.cpp:251`) calls `mFsm->exec(this)`, which calls the current state's `exec`. `GameState::exec` (`vsGS_Game.cpp:296`) calls `section->BaseGameSection::doUpdate()` first (`baseGameSection.cpp:291`).
  - That runs `mapMgr->update`, animation, entry, collision and `doSimulation(rate)`, then calls the virtual `onUpdate()` at line 361. `onUpdate()` (`BaseGameSection.h:157`, slot `_F4`) is empty and not overridden by `VsGameSection`.
  - Title and Load states call `BaseHIOSection::doUpdate()` instead, so `onUpdate` fires only in the Game and VS states.
- **Draw chain.** `VsGameSection::doDraw` calls `mCurrentState->draw`. `GameState::draw` calls `BaseGameSection::doDraw` (`baseGameSection.cpp:380`).
  - `doDraw` runs `cameraMgr->update()`, then `draw3D`, `pre2dDraw`, `draw2D`. `VsGameSection::pre2dDraw` forwards to `State::pre2dDraw`.
- **Setup hooks.**
  - `onSetupFloatMemory` runs before the map exists.
  - `postSetupFloatMemory` runs after the map and navis exist, called from `LoadState::exec` when the DVD thread completes.
  - `GameState::init` and `do_init` run on entering the Game state.
- **Cleanest option.** Add a new `VsGame::StateID` (for example `VGS_Arena`) and an `ArenaState : State` registered in `FSM::init`, with `VGS_StateCount` raised.
  - `exec` would call `section->BaseGameSection::doUpdate()` and then our tick, and `draw` would call `BaseGameSection::doDraw`.
  - It would skip all the VS rules and UI. `StateMachine::registerState` indexes by `state->mId`, so any id below the limit works.
  - `LoadState::exec` transits to `VGS_Game` if `mGameStartType == 0`, else `VGS_VS`. The Arena state would be selected there.

### 3. Flat and open maps, ground height

- **Which maps are flat.** Not found in code. The cave layouts (`user/Mukki/mapunits/units/*`, caveinfo files, `user/Abe/vs/*`) are disc data, not in the repo.
  - The VS stage names, sizes and flatness cannot be checked here. The board size needs a runtime check against `mapMgr->getBoundBox2d(BoundBox2d&)`.
  - One fact from code: map-unit cells and the map-room cell grid are 170.0f world units (`gameMapParts.cpp:144` and 1881, `baseGameSection.cpp:2314`).
  - Suggested test: boot VS, log `getBoundBox2d` and `getMinY` over a grid, and pick the flattest stage and layout number. A fixed edit layout (`mEditNumber` 0 to 2) gives a repeatable arena.
- **Ground height.** `MapMgr::getMinY(Vector3f&)` (`include/Game/MapMgr.h:76`, pure virtual).
  - `RoomMapMgr::getMinY` (`gameMapParts.cpp:1706`) builds a `CurrTriInfo` with `mPosition = pos` and `mUpdateOnNewMaxY = 0`, calls `getCurrTri`, and returns `info.mMinY`.
  - `ShapeMapMgr::getMinY` (`mapMgr.cpp:533`) is the same. The game uses it, for example `createFallPikmins`: `start.y = mapMgr->getMinY(start)`.
  - What it returns with no floor under the point was not verified. `CurrTriInfo` initialises `mMinY` to `FLOAT_DIST_MIN`, so test for that. Uncertain.
  - Full triangle info is `mapMgr->getCurrTri(CurrTriInfo&)` (`mGetFullInfo` gives the normal).
  - `Cave::randMapMgr->getItemDropPosition(Vector3f&, minDist, maxDist)` (`RandMapMgr.cpp:201`) gives random floor positions.
  - `RoomMapMgr::getStartPosition` / `RandMapMgr::getStartPosition` (`RandMapMgr.cpp:182`) gives the red or blue onyon position (plus 50 in y) for navi 0 or 1.

### 4. Switching off what we do not want (VS)

- **Timer.** In VS mode nothing counts `mTimeLimit` down. The decrement is in the `else` (non-VS) branch of `GameState::exec` (`vsGS_Game.cpp:~265-300`).
- **Win and lose rules.** They are in `GameState::exec`.
  - Each frame, `if (!mSubState)` it sets `VSLOSE_Extinction` for a colour when `GameStat::getAllPikmins(color) == 0` (lines ~256-263). **With no Pikmin spawned, the game opens the win/lose screen on frame 1 and transits to `VGS_Title`.** This is the main reason to use a custom state or to guard this block.
  - Other lose paths: `onOrimaDown` sets `VSLOSE_NaviDown`; `onBattleFinished`; `onRedOrBlueSuckStart` (marble delivered to an onyon); `GameMessageVsGetOtakara` (4 yellow marbles gives a win).
  - `checkSMenu` opens the START menu, and "Quit" transits to Title.
- **Pikmin spawning.** `do_init` (`createVsPikmins`) and `VSState::do_init` (`createFallPikmins`). An empty `mContainer1` spawns none. There is no respawn loop. `mDeadPikiCount` is a counter.
- **Cards and marbles.** `updateCardGeneration`, `mCardMgr->update()`, `calcVsScores` (per frame in `GameState::exec` when VS), plus the `postSetupFloatMemory` marble and cherry creation.
  - `createYellowBedamas` returns early if `mVsStageData->mStartNumYellowMarbles == 0`.
  - Pellet plants are not disabled in VS (`challengeDisablePelplant()` is false) (`baseGameSection.cpp:2269`).
- **Second navi.** Both navis always exist (`naviMgr->alloc(2)`), at the red and blue onyons. There is no VS switch for the second one (`player2enabled()` has no callers). Options:
  - `Navi::disableController()`;
  - `BaseGameSection::setPlayerMode(NAVIID_Olimar)` (`baseGameSection.cpp:1047`), which gives one full-screen viewport (`mSplitter->split2(1.0f)`), whereas VS uses `NAVIID_Multiplayer` split-screen;
  - `setPosition` to park them.
  - Not verified: whether `setAlive(false)` on a navi is safe. Uncertain.
- **`VSState` shortcut.** `LoadArg::mGameLoadType != 0` makes `LoadState` transit to `VGS_VS` (`VSState`, `vsGS_VSGame.cpp`). Vanilla never does this. It has no ReadyGo pause, no `createVsPikmins`, no HUD open, but inherits the rest of `GameState::exec` including the extinction check.
- **Load pause.** In VS, `LoadState` waits for A or START or a 15 s countdown before `postSetupFloatMemory` (`vsGS_Load.cpp`, `mAutoStartTime`). Set `mAutoStartTime = 0` (or skip) for headless.

### 5. Camera

- `BaseGameSection` owns `PlayCamera* mOlimarCamera` (`_104`) and `mLouieCamera` (`_108`). `initViewports` (`baseGameSection.cpp:555`) attaches them to viewports 0 and 1 and calls `cameraMgr->setViewport`.
- `PlayCamera` (`include/Game/CameraMgr.h`, `src/plugProjectNishimuraU/playCamera.cpp`) is a navi-follow camera.
  - `doUpdate` (line 187) recomputes the look-at goal from the navi and its squad every frame (`changeTargetAtPosition`, line 589), then eases distance, vertical angle, FOV, near/far, look-at and angle toward the `mGoal*` fields (`updateParms`, line 623), then `updateMatrix` (line 222).
  - Writing `mGoal*` alone is overridden for the look-at position.
- **`CameraMgr::update`** (`src/plugProjectNishimuraU/CameraMgr.cpp:115`) updates the active navi's camera (or both). It runs at the start of `BaseGameSection::doDraw`, before `draw3D`.
- **`PlayCamera::getCameraData/setCameraData(CameraData&)`** (lines 122 and 139) read and write `mTargetDistance`, `mCameraAngle`, `mVerticalAngle`, `mFieldofView`, `mNearZ`, `mFarZ`, `mLookAtPosition`.
- **Ways to fix the camera** (all untested):
  - (a) Park the navi at the arena centre, call `cameraMgr->controllerLock(CAMNAVI_Both)` (sets `mCanInput = false`), and tune `mGoalTargetDistance`, `mGoalVerticalAngle`, `mGoalFOV`, `mCameraAngleTarget` each frame. The navi position then sets the look-at, with `mDetachedWeight` and `mYOffset` as tweaks.
  - (b) After `cameraMgr->update()` each frame, call `mOlimarCamera->setCameraData(...)` and `updateMatrix()`. The hook must run between `cameraMgr->update()` and `draw3D`, for example in `draw3D` or `pre2dDraw`.
  - (c) Install a `LookAtCamera` subclass on the viewport with `gfx.getViewport(PLAYER1_VIEWPORT)->setCamera(cam)`, the way `BaseGameSection::ZoomCamera` does for the treasure view.
    - It sets `mPosition`, `mLookAtPosition`, `mLookAtRotation` in `makeLookAt` (`baseGameSectionKantei.cpp:196`).
    - It needs its own `update()` call per frame and probably `setProjection()`.
- **Existing CameraParms.** Zoom-level distances and angles are in `CameraParms` (`CameraMgr.h`), loaded from `/user/Nishimura/Camera/caveCameraParms.txt` (cave) or `groundCameraParms.txt`. Far-High is 1200 distance at 60 degrees, FOV 30. The VS GameState sets `setFixNearFar(true, 1.0f, 12800.0f)` (`vsGS_Game.cpp`).
- **Map rotation.** The game applies `mapMgr->getMapRotation()` to the initial camera angle (`baseGameSection.cpp:2373`).

### Not found or uncertain
- The VS stage list, layout file names and arena dimensions (disc data).
- Which maps are flat (needs a runtime probe).
- The exact US path at the Nintendo logo (an `#if` chain).
- `getMinY` return value when no triangle is under the point.
- Whether the camera approaches (b) and (c) behave correctly, and whether parking or killing a navi is safe.

## Controls and HUD

### 1. Reading the controller

**JUTGamePad** (`include/JSystem/JUtility/JUTGamePad.h`, `src/JSystem/JUtility/JUTGamePad.cpp`)
- `System::beginFrame()` (`src/sysGCU/system.cpp:~885`) calls static `JUTGamePad::read()` once per frame.
  - `read()` calls `PADRead`, updates the per-port statics `mPadButton[4]`, `mPadMStick[4]` and `mPadSStick[4]`, then walks `JUTGamePad::mPadList` and calls `pad->update()` on every pad.
  - `update()` copies the static per-port state into the instance: `mButton`, `mMStick`, `mSStick`.
- Constructing `new JUTGamePad(EPadPort)` appends it to `mPadList` (ctor at `JUTGamePad.cpp:40`). Several pad objects can share one port and all see the same input. The game already does this: `BaseGameSection` makes `mControllerP1` on PORT_0, and `vsGS_Game.cpp:39` makes another `Controller(PORT_0)` in `GameState::GameState`.
- **Safe way to read input without touching the navi:** create our own `Controller(JUTGamePad::PORT_0)`, or reuse `BaseGameSection::mControllerP1` (`include/Game/BaseGameSection.h:286`, created at `baseGameSection.cpp:2209`, deleted at `:1968`).
  - `Controller` (`include/Controller.h`) is an empty subclass of `JUTGamePad`, ctor `Controller(JUTGamePad::EPadPort)`.
  - The ctor and dtor manage the `mPadAssign` bookkeeping, so the object must be deleted with its owner.

**Buttons and sticks**
- `enum JUTGamePad::EButton`: `PRESS_A=0x100, B=0x200, X=0x400, Y=0x800, START=0x1000, Z=0x10, R=0x20, L=0x40`, `PRESS_DPAD_LEFT/RIGHT/DOWN/UP = 1/2/4/8`. Also `PRESS_DPAD`, `PRESS_ABX`, `PRESS_ABXY`, `PRESS_ABXYLRZ`, `PRESS_ANY`.
- `ANALOG_LEFT/RIGHT/DOWN/UP` (main stick as buttons) are `0x1000000` to `0x8000000`. `CSTICK_LEFT/RIGHT/DOWN/UP` are `0x10000` to `0x80000`.
- Held: `bool isButtonHeld(u32)` or `u32 getButton()`. Pressed this frame: `bool isButtonDown(u32)` or `u32 getButtonDown()`. Released this frame: `u32 getButtonUp()`.
- Sticks: `getMainStickX()`, `getMainStickY()` and `getMainStickValue()` (magnitude, 0 to 1). Substick (C-stick): `getSubStickX()`, `getSubStickY()`, `getSubStickValue()`, `getSubStickAngle()`. Raw structs: `mMStick` and `mSStick` (`CStick{mXPos, mYPos, mStickMag, mAngle}`).
- Triggers: `mButton.mAnalogL` and `mButton.mAnalogR`. Convenience: `isMoveLeft/Right/Up/Down()` (d-pad held or stick beyond 0.5).
- Direction-edge detection, used by the game at `naviState.cpp:2485` and `bootSection.cpp:1266`: `getButtonDown() & ANALOG_*`.

**How Navi reads input**
- `Navi` has `Controller* mController1` and `mController2` (`include/Game/Navi.h:274-275`). They are assigned in `BaseGameSection::setCamController()` (`baseGameSection.cpp:1155-1219`) from `mControllerP1` and `mControllerP2`, via `Navi::setController(Controller*)` (`Navi.h:233`).
  - In single-player the captain gets P1's pad. In `NAVIID_Multiplayer` (VS), Olimar gets P1's pad and Louie gets P2's.
- `Navi::disableController()` (`navi.cpp:1423`) only sets `mController1 = nullptr`.
  - Caution: with a null controller, `NaviWalkState::exec` (`naviState.cpp:382`) runs `execAI()`, so the navi wanders and plays idle animations. A null pad is not a clean "freeze".
- **Input consumption is centralised in the navi state `exec` functions and `Navi::update()`, all through `mController1`.**
  - `NaviWalkState::exec` (`naviState.cpp:382-515`):
    - B pressed goes to `NSID_Gather` (whistle).
    - A pressed first tries Onyon container, then `Navi::procActionButton()` (sprout pluck), then `NSID_ThrowWait` if `Navi::throwable()`.
    - D-pad up or down goes to `NSID_Dope` (spray).
    - X goes to `releasePikis()` (dismiss), or a held X goes to `NSID_Pellet` (nap).
    - Y switches captain (not in multiplayer).
  - `Navi::update()` (`navi.cpp:887`) checks A near a hole, cave or geyser (opens menus), and Y in VS mode (`vsUsableY()` sends `GameMessageVsUseCard`).
  - `NaviThrowWaitState::exec` (`naviState.cpp:3203`): D-pad left/right cycles Pikmin colour, up/down cycles growth stage. Releasing A throws.
  - `VsGame::GameState` (`vsGS_Game.cpp:475-497`): START on `section->mControllerP1` (or `mControllerP2` in multiplayer) opens the pause menu via `Screen::gGame2DMgr->open_SMenu()`.
- **Where A/B/X/Y/Z/L/R/D-pad could be intercepted without breaking the navi:**
  - Polling our own `Controller(PORT_0)` (or `mControllerP1`) each frame from our hook is non-destructive, because every `JUTGamePad` gets its own copy of the port state.
  - Buttons the navi does not use in VS/walk: Z, L and R. `makeVelocity` (`navi.cpp:1482`) only reads them to reset `mSceneAnimationTimer`. The C-stick goes to `Navi::makeCStick` (`navi.cpp:2078`, camera/cursor, not verified in detail).
  - Buttons the navi uses: A, B, X, Y, D-pad and the main stick.
  - Suppressing the navi's reaction to a button is only possible by nulling `mController1` (AI wander, see above) or by editing the states. Not found: any input-mask or filter layer in `JUTGamePad` itself.

### 2. Navi movement, throwing, whistle

- **Navi states** (`enum` in `include/Game/NaviState.h:13-41`): `NSID_Walk=0, Follow=1, Punch=2, Change=3, Gather=4, Throw=5, ThrowWait=6, Dope=7, Nuku=8, NukuAdjust=9, Container=10, Absorb=11, Flick=12, Damaged=13, Pressed=14, FallMeck=15, KokeDamage=16, Sarai=17, SaraiExit=18, Dead=19, Stuck=20, Demo_Ufo, Demo_HoleIn, Pellet=23, CarryBomb, Climb=25, PathMove=26`.
  - Transition: `navi->mFsm->transit(navi, NSID_x, arg)` or `Navi::transit(int, StateArg*)` (`navi.cpp:506`). Current state: `navi->getStateID()`.
- **Walking:** `Navi::control()` (`navi.cpp:1450`) calls `makeVelocity()` (`:1482`), which builds `mTargetVelocity` from `-getMainStickX()` and `getMainStickY()`. `reviseController(Vector3f&)` (`:1565`) snaps the angle into bins and applies a dead zone. The input is rotated by the camera's side and view vectors (`mCamera->getSideVector()` etc.), so the **camera orientation defines "up"**. Speed comes from `naviMgr->mNaviParms->mNaviParms.mMoveSpeed()` (default 160).
- **Whistle state:** `NSID_Gather` (`naviState.cpp:2989-3060`). `NaviGatherState::init` starts `navi->mWhistle->start()`. `exec` calls `navi->callPikis()` (`navi.cpp:1602`) each frame. It returns to `NSID_Walk` on B release (`getButtonUp() & PRESS_B`) or on `mWhistle->timeout()`.
  - The `NaviGatherInitArg` flag `_10` makes the whistle AI-driven with no pad.
- **Throw flow:**
  - `NSID_ThrowWait` (`NaviThrowWaitState`, `naviState.cpp:3058-3470`): on entry it finds the nearest throwable Pikmin. Within `mGrabPikiRange` it is held, otherwise it is called over via `PIKISTATE_GoHang`.
  - A held gives `NSID_ThrowWait`. On release of A it goes to `NSID_Throw` with `NaviThrowInitArg(mHeldPiki)`.
  - `NaviThrowState::onKeyEvent` (`:3498`): on `KEYEVENT_2` it calls `mNavi->throwPiki(mPiki, mNavi->mWhistle->getPosition())` and sets the Piki state to `PIKISTATE_Flying`.
  - **The throw target is the whistle cursor position, `Navi::mWhistle->getPosition()` (`NaviWhistle::mPosition`).**
- **Throw arc:** `void Navi::throwPiki(Piki*, Vector3f& cursorPos)` (`navi.cpp:2298`).
  - Start = navi position + 15 units behind the facing direction, +10 in y.
  - Flight time = `mLandingTime` (default 1.0s). It computes a ballistic velocity from `piki->getThrowHeight()` and `_aiConstants->mGravity`, with constant XZ speed. Purple Pikmin use half time.
  - Navi velocity is added as momentum.
- `Navi::findNextThrowPiki()` (`navi.cpp:2262`) sets `mNextThrowPiki`.
- **Cursor (whistle):** `struct NaviWhistle` (`include/Game/Navi.h:78-105`, `src/plugProjectKandoU/naviWhistle.cpp`).
  - Fields: `mNaviOffsetVec` (offset from navi), `mPosition` (world position, y snapped to ground via `mapMgr->getCurrTri` and `platMgr`), `mNormal`, `mRadius`, `mState` (`WS_Idle/Blowing/Ended`).
  - `update(Vector3f& stick, bool active)` moves the offset at `mCursorMovementSpeed` (300), clamped to `mMaxCursorMoveRadius` (100).
  - `Navi::updateCursor()` (`navi.cpp:750`) places `mMarkerModel` and `mCursorModel` at `mWhistle->mPosition`.
  - The cursor moves with the main stick only when the stick is pushed past `mCursorMovementStick` (0.65) or after `mCursorLookTime` (0.85s) without input. See `makeVelocity` (`navi.cpp:1540-1560`). **Uncertain** about the exact stick-to-cursor mapping; the code path is `makeVelocity` then `mWhistle->update(result, false)`.
- **Getting positions:**
  - Navi: `naviMgr->getAt(NAVIID_Olimar)->getPosition()` (`Navi::getPosition()`, `navi.cpp:233`; uses the joint matrix during movies, otherwise `mPosition`). `NAVIID_Olimar=0, NAVIID_Louie=1, NAVIID_Multiplayer=2` (`Navi.h:29-32`). Also `naviMgr->getActiveNavi()`.
  - Facing: `navi->mFaceDir` (and `getFaceDir()`).
  - Cursor: `navi->mWhistle->mPosition`.
  - Navi speed parameters live in `NaviParms` (`include/Game/NaviParms.h`).

### 3. Drawing on screen

**Simplest per-frame debug text: `J2DPrint` in the 2D pass (screen space, 640x480-ish ortho)**
- Existing in-game pattern is `BaseGameSection::draw2D` (`baseGameSection.cpp:1484-1508`). It sets `gfx.mOrthoGraph.setPort()`, then builds `J2DPrint print(JFWSystem::systemFont, 0.0f); print.initiate(); print.setCharColor(...)`. Its author left the actual `print` call out.
- Working example with output: `singleGS_WorldMap.cpp:291-303`:
  ```
  gfx.mOrthoGraph.setPort();
  J2DPrint print(JFWSystem::systemFont, 0.0f);
  print.initiate();
  print.mCharColor.set(JUtility::TColor(255,19,55,255));
  print.mGradientColor.set(JUtility::TColor(0,0,0,255));
  print.mGlyphWidth = 16.0f; print.mGlyphHeight = 16.0f;
  print.print(60.0f, 120.0f, "* %d %d %d", a, b, c);
  ```
  - `J2DPrint::print(f32 x, f32 y, const char* fmt, ...)` and `print(x, y, u8 alpha, fmt, ...)` are in `include/JSystem/J2D/J2DPrint.h`. `getWidth(fmt, ...)` measures text. The font is `JFWSystem::systemFont` (`include/JSystem/JFramework/JFWSystem.h:48`).
  - Same pattern in `titleSection.cpp:273` and `dvdStatus.cpp:103`.
- **Where to hook it in VS:**
  - `VsGameSection::pre2dDraw(Graphics&)` (`vsGameSection.cpp:298`, virtual `BaseGameSection::pre2dDraw`, `BaseGameSection.h:117`). It is called by `BaseGameSection::doDraw` (`baseGameSection.cpp:380`) right before `draw2D`.
  - `VsGameSection::doDraw` (`vsGameSection.cpp:1618`) forwards to `mCurrentState->draw(this, gfx)`.
  - Or override `draw2D` (`BaseGameSection.h:164`, virtual).
  - Not found: a per-state override that draws our text after the game's own 2D. `VsGame::GameState::drawStatus` (`vsGS_Game.cpp:1062`) is an empty stub (not verified whether it is called anywhere).
- **World-space text (over a unit's head):** `Graphics::initPerspPrintf(Viewport*)` then `Graphics::perspPrintf(PerspPrintfInfo&, Vector3f& pos, char* fmt, ...)` (`graphics.cpp:1013` and `:1028`, `include/Graphics.h:30-40`). `PerspPrintfInfo` has `mScale`, `mColorA`, `mColorB`, `mPrintType` (0 centred, 1 left, 2 right).
  - It is meant for the direct-draw pass, `Creature::doDirectDraw(Graphics&)` or `gfx.initPrimDraw(nullptr)` first. Examples: `itemCave.cpp:360-379`, `genEnemy.cpp:665-682`, `creatureLOD.cpp:140`.
  - Buffer is 256 chars.
- **`JUTDbPrint`** (`JFWSystem::debugPrint`, flushed in `JFWDisplay.cpp:325` every frame): only `flush`, `drawString` and `changeFont` are implemented in this decomp. `print(...)` and `enter(...)` are "unused/inlined" with no body in `JUTDbPrint.cpp`. Do not rely on them.
- **`JUTConsole`** (`JUTReportConsole(const char*)`, `JUTReportConsole_f(const char*, ...)` in `include/JSystem/JUtility/JUTConsole.h:173-174`): drawn by `JFWDisplay` if a manager exists. Not verified that a console is created in this build.

**Existing HUD construction (og::Screen, P2DScreen .blo layouts)**
- A scene is a `::Screen::SceneBase` subclass. `getResName()` names an `.szs`. `SceneBase::create` (`src/sysGCU/screenScene.cpp:55`) turns it into `/new_screen/<lang>/<name>` via `og::newScreen::makeLanguageResName` (`ogUtil.cpp:73`; a leading `/` in the name skips the language dir). `doCreateObj(JKRArchive*)` then creates an `ObjBase` subclass, `registObj(obj, archive)`. The obj's `doCreate(arc)` loads `.blo` files into `P2DScreen::Mgr_tuning`: `mScreen->set("file.blo", 0x1040000, arc)`.
- Data flows in through a `DispMemberBase` subclass, pushed each frame with `Screen::gGame2DMgr->setDispMember(&disp)` (`include/Screen/Game2DMgr.h`). The obj reads it via `getDispMember()`.
- **VS HUD** = `og::newScreen::Vs` (`include/og/newScreen/Vs.h`, `ogSceneVs.cpp`; scene `SCENE_VS`, res `res_vs.szs`) with `ObjVs` (`src/plugProjectOgawaU/ogObjVs.cpp`).
  - Layouts `challenge_1P.blo` and `challenge_2P.blo`, plus `b_dama.blo` (marble icons) and `obake_icon.blo`.
  - Data struct `og::Screen::DispMemberVs` (`include/og/Screen/DispMember.h:698`): `mOlimarData` and `mLouieData` (`DataNavi`: `mFollowPikis`, `mNextThrowPiki`, `mDope0Count`, `mDope1Count`, `mNaviLifeRatio`, `mActiveNaviID`), `mRedPikminCount`, `mBluePikminCount`, `mMarbleCountP1/P2`, `mFlags[4]`, ghost-icon timers.
  - Opened with `gGame2DMgr->open_GameVs(disp, in)` (`vsGS_Game.cpp:907`), updated each frame by `GameState::update_GameChallenge` (`vsGS_Game.cpp:~982`).
- **Reusable pieces:**
  - **Number counter:** `og::Screen::CallBack_CounterRV` (`include/og/Screen/callbackNodes.h:75`, `ogCounterRV.cpp`). It reads a `u32*` each frame and has a puyo (squash) animation and up/down sounds. Factories in `include/og/Screen/ogScreen.h`: `setCallBack_CounterRV(Mgr*, tag1, tag2, tag3, u32* count, maxDigits, minDigits, isPuyo, arc)`, and `setCallBack_CounterRV(Mgr*, tag, u32* count, maxDigits, isPuyo, hasMother, arc)`. The tag-prefix form auto-detects digit panes via `maskTag`.
    - Digit textures `0_32.bti` to `9_32.bti` (`og::Screen::SujiTex32`, `ogCounter.cpp:7`) are loaded from the passed archive.
    - Other counters: `CallBack_CounterDay`, `setCallBack_CounterMap` (`0_28.bti` digits, `SujiTexMap`), `setCallBack_CounterSlot`, `setCallBack_CounterRV2`.
  - Pikmin icon: `og::Screen::CallBack_CatchPiki` (`ObjVs::ScreenSet::init`, `ogObjVs.cpp:357`).
  - Life gauge: `CallBack_LifeGauge` (`include/og/Screen/NaviLifeGauge.h`).
  - Doping/spray: `DopingCheck` (`DopingScreen.h`).
  - Generic helpers (`ogScreen.h`): `CopyPictureToPane(J2DPictureEx*, J2DPane*, x, y, tag)` clones an icon into another layout, `CopyPicture`, `TagSearch`, `setCallBack_Picture`, `setCallBack_DrawAfter`, `setAnimTextScreen`, `setMenuScreen`. Also `og::Screen::ScaleMgr`, `AlphaMgr`, `AngleMgr`.
  - Menu-style widgets: `og::Screen::MenuMgr`, the `SMenu`, `Contena` and `UfoMenu` scenes (`include/og/newScreen/`). The pause menu `res_s_menu_pause_VS.szs` is the VS pause menu.
- The ogawa scene archives preloaded to ARAM are listed in `src/sysGCU/pikmin2AramMgr.cpp:18-21`: `res_ground`, `res_cave`, `res_s_menu_*`, `res_challenge_1p/2p`, `res_vs`, `res_ana_demo`, `res_contena`, `res_ufo`.
- `.blo` and `.szs` files come from the disc and are not in the repo. Their contents (pane tags) can only be inferred from the code (`search('c_mr')` etc.). Not found: any tool or doc in the repo that lists pane tags.
- Drawing order: `Screen::gGame2DMgr->drawIndirect(gfx)` is called in `BaseGameSection::draw2D`. Kh/Morimura scenes (`kh::Screen`, `Morimura`) are registered the same way.
- **Free-form custom panes:** not found. All HUD goes through `.blo` layouts; the only code-only text path is `J2DPrint`. J2D classes available: `J2DPane`, `J2DPicture`, `J2DTextBox`, `J2DWindow`, `J2DScreen`, `J2DPerspGraph`, `J2DOrthoGraph` (`gfx.mOrthoGraph`, `gfx.mPerspGraph`). Also `J2DFillBox(x, y, w, h, TColor)` (used in `dvdStatus.cpp:~97`) for solid rectangles.

### 4. VS results and win screens

- **Flow (`vsGS_Game.cpp:195-310`, `VsGame::GameState::exec`):**
  - A round end sets lose causes (`setLoseCause(player, VSLOSE_Finished/NaviDown/Extinction)`; `onBattleFinished` at `:~826`).
  - `open_WinLoseReason(kh::Screen::DispWinLoseReason&)` first (`:~380`; fields `mOutcomeP1`, `mOutcomeP2`; scene `win_lose_reason.szs`).
  - Then `check_WinLoseReason()` leads to `kh::Screen::DispWinLose winLose(outcome, CHECK2D_WinLose_Opened); gGame2DMgr->open_WinLose(winLose);`. `outcome` is one of `WinPlayer1=1, WinPlayer2=2, Draw=3, Timeup1P=4, Timeup2P=5` (`enum WinLoseCondition`, `include/kh/khWinLose.h:10`).
  - Poll `gGame2DMgr->check_WinLose()`. Values `CHECK2D_WinLose_NotOpened=0, Opened=1, AnimDone=2, Finished=3` (`Game2DMgr.h:~143`). On `Finished` the game does `transit(section, VGS_Title, &TitleArg)`.
  - Running win tallies: statics `VsGameSection::mRedWinCount`, `mBlueWinCount`, `mDrawCount` (`include/Game/VsGameSection.h:119-121`). `section->mVsWinner` is 0, 1 or -1.
- **Win/lose screen code:** `include/kh/khWinLose.h` and `src/plugProjectKonoU/khWinLose.cpp`. `ObjWinLose` loads `win.blo/.bck/.bpk`, `lose.*`, `time_up.*` and `*_wait.*`, `draw.*` from `win_lose.szs`. Two `P2DScreen::Mgr_tuning` halves (top and bottom, one per player, `msVal.mYOffsetP1 = -120`, `mYOffsetP2 = 120`).
  - `ObjWinLose::updateAnimation` sets `disp->mStatus` to AnimDone and then Finished after `mFinishFrame` (60).
  - This is a fixed two-player split-screen display. Reuse for a round result would need a per-player outcome (win/lose) and works as-is for 1 vs 1. The text `win.blo` is baked into the layout. Not found: any way to show custom text or numbers.
- **`open_TimeUp1P()` and `open_TimeUp2P()`** show the time-up banner (`vsGS_Game.cpp:304-307`).
- **Challenge-mode results** (`vsGS_Result.cpp`, `VsGame::ResultState`): builds `Game::Challenge2D_ResultInfo` (fields `mTimeLeft`, `mPokos`, `mPikminLeft`, `mScore`, `mHighScore`, `mDisplayIndex`, `mStageIndex`, display flags `CHAL2D_*`). Shows it via `gGame2DMgr->open_ChallengeResult(Morimura::DispMemberChallengeResult)` and polls `isEndChallengeResult()`. Layout `res_challengeResult.szs` (language dir). `include/Morimura/challengeResult2d.h`. This is a score table with time/pokos/Pikmin, which fits a "round results" list better than win/lose, but it is a fixed layout.
- **Pre-game VS select screen:** `vsGS_Title.cpp` (`TitleState::execVs`, `Morimura::DispMemberVsSelect`, `open_VsSelect`, `check_VsSelect(stageNumber, olimarHandicap, louieHandicap)`), `include/Morimura/VsSelect.h`, `vsSelect2D.cpp`. It uses the substick (`mPlayer1Controller->mSStick`, `vsGS_Title.cpp:295`).
- Other result scenes: `kh::Screen::DispCaveResult`, `DispDayEndResult`, `DispFinalResult` (`include/kh/`). These are story-mode, list-style, and unlikely to be reused directly.

### Caveats and uncertain points
- The Metrowerks decomp's `.blo` layouts are not in the repo, so pane tags and sizes are unknown. Any new HUD layout would need a new `.blo` in an archive, or we stay on `J2DPrint`.
- `Navi::makeCStick` and the camera's use of the C-stick were not read.
- Whether `JUTConsole` exists at runtime was not checked.
- Line numbers are approximate where written with `~`.

## Infrastructure

### 1. Logging (OSReport)

- **Declaration:** `include/Dolphin/os.h:49`: `void OSReport(const char* message, ...);`. `OSPanic(const char* file, int line, const char* message, ...)` is at line 50.
- **Implementation:** `src/Dolphin/os/OSError.c:17`. It is `WEAKFUNC void OSReport(const char* msg, ...)` and just calls `vprintf(msg, marker)`. `OSVReport(const char*, va_list)` is the same without the varargs.
- **Use in game code:** plain calls such as `OSReport("GameSystemHeap Free %dKB\n", ...)` in `src/sysGCU/titleSection.cpp:359-362`. `src/sysBootupU/sysBootup.cpp` prints `"bootup -----------------------\n"` from `main()`. Include `Dolphin/os.h` and call it directly. Always end with `\n`.
- **No other print macros:** `JUT_LOG(...)` in `include/JSystem/JUtility/JUTException.h:172-174` is `JUT_PANIC` or a no-op, so don't use it.
- **Where the text goes in this code:**
  - `vprintf` (`src/Dolphin/MSL_C/MSL_Common/printf.c:1240`) writes to MSL stdout.
  - Stdout writes through `__write_console` in `src/Dolphin/MSL_C/PPC_EABI/uart_console_io_gcn.c`.
  - `__write_console` calls `InitializeUART(0xE100)` and then `WriteUARTN`, which sends to EXI channel 0, device 1 (`src/Dolphin/exi/EXIUart.c`).
  - `InitializeUART` returns 2 and disables output unless `OSGetConsoleType()` has the `OS_CONSOLE_DEVELOPMENT` bit (`0x10000000`, `os.h:74`). On that path the text is silently dropped.
  - If `WriteUARTN` fails, the text falls back to `__TRK_write_console` (`src/Dolphin/TRK_MINNOW_DOLPHIN/mslsupp.c:25`). That path only writes if `GetUseSerialIO()` is non-zero.
  - `OSGetConsoleType()` (`src/Dolphin/os/OS.c:212`) returns `BootInfo->consoleType`, or `0x10000002` if that is null or 0.
- **How it reaches Dolphin's log: not found in the repo. Uncertain.** From memory of Dolphin, not from code:
  - Dolphin patches `OSReport` by symbol name and prints it under its OSREPORT log type.
  - That probably needs the log type enabled in Dolphin's Log Configuration, and probably a loaded symbol map or signature match.
  - Whether the UART path above is ever taken depends on the console type Dolphin puts in `BootInfo`.
  - A cheap check: `OSInit` (`OS.c` ~line 388-420) prints `"Retail %d"`, or a development-hardware line, then `"Memory %d MB"` and `"Arena : 0x%x - 0x%x"`. If those lines appear in the log, OSReport works. Add one unconditional `OSReport("AB BOOT\n")` first.
- **Crash output:** `kando_panic_f_va` (`src/sysGCU/system.cpp:~123-158`) prints `"%s in \"%s\" on line %d\n"` through `OSReport`. `OSPanic` prints a stack crawl, then `PPCHalt`.
- **Crash screen:** `preUserCallback` (`system.cpp:~205`) makes the crash screen wait for a button sequence on the pad (A B X R L, D-pad left/down/up/right, Z) before it shows. A headless run will hang there. The comment in the code says to disable it for an instant crash log.
- **Formatting:** `OSReport` is varargs MSL `vprintf`. Float formatting works elsewhere, but our core is integer-only anyway, so print ints (`%d`, `%u`, `%08x`).
- **Buffering:** stdout uses a 0x100-byte buffer (`ansi_files.c:6`, `stdout_buff`). Whether it flushes on every `\n` is not verified. Uncertain.

### 2. Heaps and memory

- **Heap types:** `JKRHeap` (`include/JSystem/JKernel/JKRHeap.h`) has these relevant members:
  - `getFreeSize()` and `getTotalFreeSize()`.
  - `static getCurrentHeap()`, `getRootHeap()`, `getSystemHeap()`.
  - `becomeCurrentHeap()`, `destroy()`.
  - `alloc(u32, int)`.
  - `JKRGetCurrentHeap()` at line 413.
- **Allocation:** plain `new` goes to `JKRHeap::sCurrentHeap`. Placement forms are `new (JKRHeap*, int align) T`, declared at `JKRHeap.h:369-372`.
- **Global sizes (`include/BuildSettings.h`, for the US build):**

| Constant | Value |
| --- | --- |
| `SYSTEM_HEAP_SIZE` | 0x428000 (`System::System` creates `mSysHeap` as a `JKRExpHeap`, `system.cpp:391`) |
| `PARTICLE_MGR_HEAP_SIZE` | 0x180000 |
| `ENEMY_HEAP_SIZE_VS` | 0x1C2000 |
| `ENEMY_HEAP_SIZE_CM` | 0x177000 |
| `ENEMY_HEAP_SIZE_STORY` | 0x200800 |

  - JFW config in `system.cpp:687-693`: `maxStdHeaps = 1`, `sysHeapSize = 0xa0000`, `fifoBufSize = 0x70800`, `aramAudioBufSize = 0x900000`.
  - The "some of these defines are used in unlinked files" warning in `BuildSettings.h` does not apply to `ENEMY_HEAP_SIZE_VS`. It is used in `generalEnemyMgr.cpp:759`.
- **Which heap a section allocates from:**
  - `Section::Section(JFWDisplay*, JKRHeap*, bool)` (`src/sysGCU/section.cpp:~36`) creates `mDisplayHeap`, a `JKRExpHeap` sized to all free space of the parent heap, and makes it current.
  - `BaseGameSection::setupFloatMemory()` (`baseGameSection.cpp:~2182`) creates `mTheExpHeap = JKRExpHeap::create(JKRGetCurrentHeap()->getFreeSize(), JKRGetCurrentHeap(), true)` and makes it current. It then calls the `onStartHeap()` hook.
  - `BaseGameSection::clearHeap()` (~1921-1990) calls `onClearHeap()`, then `destroy()`s that heap. Anything we `new` while it is current is released when the floor or arena ends, and no destructors run.
  - `VsGameSection::onSetupFloatMemory()` is at `vsGameSection.cpp:365`. `onClearHeap()` is at 422.
- **The enemy heap is separate and fixed-size:** `GeneralEnemyMgr::allocateEnemys(u8 viewNum, int heapSize)` (`src/plugProjectYamashitaU/generalEnemyMgr.cpp:~748`) creates a `JKRSolidHeap` (`mHeapSize`). It is `ENEMY_HEAP_SIZE_VS` (0x1C2000, about 1.76 MB) in versus mode when `heapSize < 0`. All per-type enemy managers and resources are allocated there, and a solid heap can't free individual blocks. This is the hard limit on how many enemy types can be loaded. It is a call argument, so it can be overridden.
- **Free memory in VS or a cave:** not derivable from the code. The `System::heapStatus*` functions are empty stubs (`system.cpp:~1000-1030`). To measure, print `(int)JKRHeap::getCurrentHeap()->getTotalFreeSize() >> 10` from our hook, following the pattern at `titleSection.cpp:359`. Total RAM is read at runtime from `BootInfo->memorySize`; 24 MB is assumed, not shown in the code.
- **Our structs:** static globals and statics land in the DOL's `.bss`, `.data` and `.sbss`, which sit below the arena. `JKRHeap` builds the root heap from `OSGetArenaLo/Hi` (`JKRHeap.cpp:~91`), so large globals reduce the heap size automatically. Static constructors are supported, since `.ctors` is split per object (`config/GPVE01/splits.txt`; `ldscript.lcf:10`). Prefer zero-initialised POD globals anyway. The link-order placement of `.ctors` for our appended objects is unverified. Uncertain.
- **Compiler limits:** `-Cpp_exceptions off`, `-RTTI off`, no STL beyond `include/stl`. This matches the C++98, integer-only core in `include/autobattler/ab_core.h`.

### 3. Frame timing

- **Gameplay runs at 30 fps.** `BaseGameSection::init()` calls `sys->setFrameRate(2)` (`baseGameSection.cpp:257`). `VsGameSection` does not change it: no `setFrameRate` call appears in any `vsGS_*.cpp`. Menus, title and file select use factor 1 (60 fps): `titleSection.cpp:171`, `singleGS_FileSelect.cpp:46`, `singleGS_WorldMap.cpp:61`.
- **Mechanism:** `System::setFrameRate(int factor)` (`system.cpp:1183`) does `mFrameRate = (f32)factor; mDeltaTime = mFrameRate / 60.0f;`. It also sets `display->mFrameRate = factor`, so the display waits `factor` vertical retraces per frame.
- **Delta time:** `sys->mDeltaTime` (`include/System.h:251`, f32 at offset 0x54; no `m_deltaTime`). Accessors are `sys->getDeltaTime()`, and `sys->getFrameRate(f32 timeScale)`, which returns `mDeltaTime / timeScale`. The default in the constructor is `SINGLE_FRAME_LENGTH = 1/60` (`System.h:75`). In gameplay it is 2/60 = 1/30 s.
- **Per-frame flow:** `BaseGameSection::doUpdate()` (`baseGameSection.cpp:291`) runs once per displayed frame. It computes `f32 frameRate = sys->getFrameRate(1.0f)` and calls `doSimulation(frameRate)` when not paused. `VsGameSection::doUpdate()` (`vsGameSection.cpp:251`) runs the state machine `mFsm->exec(this)`. `onUpdate()` is a hook at the end of `BaseGameSection::doUpdate`.
- **Fixed 30 Hz tick:** at factor 2, one `doUpdate` equals exactly one 30 Hz core tick. So step the core once per `doUpdate` and ignore `mDeltaTime`. As a guard, assert `sys->mFrameRate == 2.0f`. The game can drop below 30 fps under load, because the display just waits longer. Even then `mDeltaTime` stays 1/30, so one-tick-per-update stays deterministic with respect to game time. If wall-clock independence is wanted, no accumulator is needed.
- **Pause:** `gameSystem->paused()` gates the simulation, and so would any hook placed inside it.

### 4. Randomness (must never be advanced by our code)

- **Game RNG:** `rand()` and `srand(u32)` in `src/Dolphin/MSL_C/MSL_Common/rand.c`. It is an LCG: `next = next*1103515245 + 12345; return (next>>16)&0x7fff`, one global `static u32 next`.
- **Seeding:** `srand(OSGetTick())` in `System::construct()` (`system.cpp:421`), so it is time-seeded and non-deterministic.
- **Helpers:** `include/Dolphin/rand.h` has `randFloat()`, `randInt(int)`, `randWeightFloat(f32)`, `randEbisawaFloat()`, `RAND_FLOAT_RANGE`, `RAND_FLOAT_BETWEEN`. All of them call `rand()`.
- **Extent of use:** about 139 files under `src` call rand or these helpers, including enemy AI, effects and particles. Anything we call that touches these helpers advances the same state. Puppet enemies will therefore advance it anyway, and our core must not depend on it.
- **Other RNGs:** `JMath::TRandom_fast_` (`include/JSystem/JMath.h:314`, `value = value*0x19660d + 0x3c6ef35f`) has its own state (for example `PSSystem::oRandom`, `JAI random`). It is separate from `rand()`.
- **Rule for us:** never call `rand`, `srand` or the `rand*` helpers from glue code. Use our own `Rng` (`ab_core.h:52`, `rngSeed`, `rngNext`, `rngRange`). If glue needs visual randomness, use a separate `Rng` instance.

### 5. Build switches

- **Flags for game code:** `cflags_pikmin = [*cflags_base, "-use_lmw_stmw on", "-str reuse,readonly", "-common on"]` (`configure.py:224`). `cflags_base` (line 184) is:
  - `-nodefaults -proc gekko -align powerpc -enum int -fp hardware -Cpp_exceptions off -w off -O4,p -inline auto`
  - `-pragma "cats off" -pragma "warn_notinlined off" -maxerrors 1 -nosyspath -RTTI off -fp_contract on -str reuse -multibyte`
  - `-i include -i include/stl -i build/<ver>/include -DVERSION_<ver>`
- **Existing -D usage:** only `-DVERSION_{config.version}` (`configure.py:205`). No `--ab-selfplay` option exists yet.
- **Argparse:** `configure.py:40-130` uses `parser.add_argument` with `store_true` flags such as `--debug`, `--non-matching`, `--map`. Add `--ab-selfplay` the same way.
- **Library and file for a VsGameSection hook:** `src/plugProjectKandoU/vsGameSection.cpp`, registered at `configure.py:1235` as `Object(Matching, "plugProjectKandoU/vsGameSection.cpp")` in lib `plugProjectKandoU` (`configure.py:1181`). That lib uses `"cflags": cflags_pikmin`, which is the shared list object. `-lang=c++` is added per file by `tools/project.py:1012-1021`, because the lib cflags have no `-lang`. Almost every game object is `Matching`, meaning compiled from source, so hook files can be edited freely. Only two `Equivalent` objects exist, both J2D/J3D.
- **How to add the define without changing every object:**
  - Per object: `Object(Matching, "plugProjectKandoU/vsGameSection.cpp", extra_cflags=["-DAB_SELFPLAY"])`. `tools/project.py:1007-1024` concatenates `cflags + extra_cflags`, and `extra_cflags` is used the same way at `configure.py:714`.
  - Per library: build a new list, for example `cflags_ab = [*cflags_pikmin, "-DAB_SELFPLAY"]`, and use it only for the libs that need it. Do not append to `cflags_pikmin` or `cflags_base`, because the list is shared by nearly all libs.
  - Conditional: `ab_defs = ["-DAB_SELFPLAY"] if args.ab_selfplay else []`.
  - Any files that include the hook's header must get the define too.
- **Files the glue will touch:**
  - The `vsGameSection.cpp` hook (`onInit`, `doUpdate`, `onSetupFloatMemory`, and also `VsGameSection::pre2dDraw` at line ~290).
  - New files under `src/autobattler/game/*.cpp`. These would be added to the `autobattlerU` lib (`configure.py:2038`, which uses `cflags_pikmin` plus `-lang=c++`).
  - They must also be added to `link_order_callback` (`configure.py:2067`, module 0). That callback only appends objects when `config.non_matching` is true (`--non-matching`), and the lib must list them as `Matching`.
- **Dev-machine checker:** `tools/autobattler/mwcc_check.py` has its own hard-coded `FLAGS` (lines 14-22): same as `cflags_pikmin` plus `-lang=c++`, with `-DVERSION_GPVE01`. It has no `-DAB_SELFPLAY` and does not include `-i build/GPVE01/include`. To check glue that uses `#ifdef AB_SELFPLAY`, add the flag there, or the code inside the ifdef never compiles.
- **Native tests:** `tests/autobattler/Makefile` builds with host `g++ -std=c++98 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -iquote ../../include`. The core must stay clean under those flags.
- **Ninja dependency:** changing cflags changes the compile command, so ninja rebuilds those objects. Re-run `python configure.py --non-matching`. `config.reconfig_deps` is empty.
- **Sdata, floats:** `-O4,p`, `-fp hardware`, `-fp_contract on`. Keep the core integer-only so results match the host build.

### 6. Docs and modding notes relevant to a new game mode

- **`docs/modding_cheat_sheet.md`:** covers only enemy callbacks (`EnemyBase::damageCallBack`, `addDamage`, and so on), Radar and WaterBox. Nothing on game modes or sections.
- **`docs/writing_code.md`:** macros (`CG_PARMS`, `C_PARMS`, `CI_LOOP`, `IS_WITHIN_CIRCLE`, `SET_FLAG`, `RESET_FLAG`, `P2ASSERT`, `randFloat()`). It says to see `JSystem/JUT`, `types.h`, `trig.h`, `BuildSettings.h` and `Dolphin/Math.h`.
- **`docs/recommended_todo.md`:** a per-file progress table, not useful for us.
- **`include/BuildSettings.h`:** `FOR_MODDING false`, `MATCHING true`, `BUGFIX false`, plus the heap constants above. The comment says heap sizes "often need to be adjusted with modding". Raise `ENEMY_HEAP_SIZE_VS` here if many enemy types are loaded at once, but total RAM is the ceiling (not known from the code).
- **`CLAUDE.md`:**
  - Build: `python configure.py --non-matching`, then `python -m ninja`.
  - Cloud sessions can't run ninja, because there is no `orig/GPVE01/sys/main.dol`, so they use `mwcc_check.py` instead.
  - `orig/`, `disc/` and anything extracted from the disc must never be committed.
  - Install: copy `build/GPVE01/main.dol` over `disc/sys/main.dol`.
  - Match code style (`.clang-format`, tabs).
- **`docs/autobattler/PLAN.md`:** section 1 (what runs where), section 2 (rules core is C++98, integers only) and section 5 (milestone 1 is the self-play arena, which prints `AB RESULT` lines to the log).
- **Mode-selection code is not in the docs.** It is covered by the Sections topic.

### Open items and risks

- Does Dolphin show `OSReport` output for this build? Check with a boot-time print. Uncertain.
- Is the free heap in VS large enough? It is measured only at runtime. Print `getTotalFreeSize()` at the hook.
- Enemy heap: fixed solid heap of 0x1C2000 in VS. Adjust it if we load many types.
- Static-constructor ordering for appended objects is unverified. Prefer POD globals.
- The `mwcc_check.py` flag list must be updated when `-DAB_SELFPLAY` is added.
- The crash screen's button-sequence wait (`preUserCallback`) can hang a headless run.
