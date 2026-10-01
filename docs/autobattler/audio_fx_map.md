# Audio and effects map for the arena

Read-only research from the decomp source. "(?)" marks anything inferred, not read. Nothing here was
built or run. Line numbers are for the current tree.

## Headline findings

1. **The world sound gate is closed in the arena.** `Scene_Objects::getSeSceneGate` returns `_30`
   (`src/utilityU/PSMainSide_Scene.cpp:296`). `_30` starts 0 (ctor, line 210-218) and becomes 1 only in
   `onStartMainSeq()` (line 283), reached through `Scene::startMainSeq`. The stock VS game does that from
   `VsGameSection::startMainBgm()` (`vsGameSection.cpp:162`, called by `khReadyGo.cpp:194`), and the arena
   never calls it. `Creature::startSoundInner` (`PSMainSide_ObjSound.cpp:174`) and `PSStartSoundVec`
   (`PSMainSide_Se.cpp:366`) both return null while the gate is shut. So the arena's death SE
   (`PSStartEnemyFatalHitSE` in `deathProcedure`, `enemyBase.cpp:2527`) is probably silent today (?).
   `playSystemSe` skips the gate.
2. **One call fixes both the gate and the music:** `PSSystem::getSceneMgr()->doStartMainSeq();`
   (`PSScene.h:105`, same as `VsGameSection::startMainBgm()`).
3. **Anim-driven enemy sounds (footsteps, roars from the .bas) never run for puppets.** They are pumped by
   `enemy->mSoundObj->exec()` from `LivingState::update` (`enemyBase.cpp:490`). The arena swaps
   `mCurrentLifecycleState` for an empty state (`abArena.cpp:356-360`), so `exec` is never called.

## PART 1: AUDIO

### 1a. Background music

- **Scene creation (already happens).** `VsGameSection::onSetSoundScene` (`vsGameSection.cpp:331`) builds a
  `CaveFloorInfo` with `mSceneType = TWO_PLAYER_BATTLE` (non-challenge mode), calls `PSMSetSceneInfo` then
  `PSSystem::getSceneMgr()->doFirstLoad()` (blocking wave load). It runs from
  `BaseGameSection::setupFloatMemory` (`baseGameSection.cpp:2386`), so on every floor load. No music is
  started there.
- **Which track.** `PikSceneMgr::initMainBgm` (`PSGame.cpp:852-854`): `newDirectedBgm("battle_t.bms", ...)`,
  wave scene `WSCENE6_2P_Battle` (`WaveScene.h:24`). `newGameScene` (`PSMainSide_Factory.cpp:282`) makes a
  `Scene_Challenge` for it. It is a *directed* BGM whose layers (`DirectorMgr_2PBattle`, `Director.h`:
  Working, EnemyNear, Battle, ...) are driven by navi and enemy proximity and `mSfxEmotion == 2`
  (`EnemyBase::updateBattle`, `PSMainSide_ObjSound.cpp:643`). The arena sets `setEmotionNone`, so expect only
  the base layers (?). Layer mix with no Pikmin is not verified.
- **Start.** `PSSystem::getSceneMgr()->doStartMainSeq();` -> `Scene_Cave::startMainSeq` (889) ->
  `Scene_Game::startMainSeq` (418) -> `Scene::startMainSeq` (`PSScene.cpp:110`, starts first seq) +
  `onStartMainSeq()` (opens the gate). The scene must exist (`getChildScene` asserts). Call it after the
  floor loaded: in `ArenaState::init` (`abArena.cpp:1254`) or the `PHASE_START` case (1166). Needed again
  after every floor reload, since the scene is rebuilt.
- **Stop.** Nothing needed on reload: `clearHeap` -> `SceneMgr::deleteCurrentScene` -> `deleteScene`
  (`PSScene.cpp:263`) does `stopAllSound(10)`, stops all SE and blocks until the seqs end. For a fade at
  `AB SELFPLAY DONE` or a pause: `PSSystem::getSceneMgr()->doStopMainSeq(u32 frames)` (`PSScene.h:111`).
  Stock VS calls `PSMCancelToPauseOffMainBgm()` in `GameState::cleanup` (`vsGS_Game.cpp:536`); only needed if
  we pause/resume BGM.
- **Other BGM ids.** Seqs (`PSGame.cpp`): caves `cavesoil/cavemetal/caveconc/cavetile/caveglass/cavetsumiki.bms`
  (133-211), rest floor `caverelax.bms` (218), boss `m_boss.bms` (754) and `l_boss.bms` (750), challenge
  `cavekeyget.bms` (802). Streams (`SoundID.h:1077+`, play with `P2_STREAM_SOUND_ID(id)`): `PSSTR_VS_MENU`
  0x100F, `PSSTR_TITLE`, `PSSTR_FINAL_FLOOR` 0x1025, `PSSTR_READY_GO_2P` 0x1022. Using another seq needs its
  wave scene and a different `SceneInfo`; not worth it. `PSSQ_*` (`SoundID.h:1055`) are sequence ids.
- **Loading screen sound:** none found. The only sound in `LoadState` is `PSSE_SY_FLOOR_COMPLETE` 0x1886 when
  A is pressed after load (`vsGS_Load.cpp:104`). `ogObjFloor.cpp` has no PSSE calls.

### 1b. One-shot sounds

| Need | Call |
| --- | --- |
| Global, no position, no gate | `PSSystem::spSysIF->playSystemSe(u32 id, 0)` -> `JAISe*` (`PSSystemIF.cpp:84`). Used in boot/title/VS menus (`khReadyGo.cpp:35`). |
| At a world position | `PSM::SeSound* PSStartSoundVec(u32 id, Vec* pos)` (`PS.h:34`, `PSMainSide_Se.cpp:366`). Needs the gate open and `ObjCalcBase` (made by the scene). Pass persistent storage, e.g. `(Vec*)&puppet->enemy->mPosition` or a static `Vec`: whether JAI copies it is unverified. |
| From an enemy | `e->mSoundObj->startSound(u32 id, 0)` (`CreatureAnime::startSound`, line 326). Gated, and null when `sound_culling()`; `EB_CullSound` is off by default (`EnemyBase.h:266`). |
| Jingle stream | `PSStart2DStream(P2_STREAM_SOUND_ID(PSSTR_x))` (`PSMainSide_Scene.cpp:1112`); `PSStop2DStream()`. Uses the root `Scene_Global` stream slot; stock code calls it mid-game (`khReadyGo.cpp:78`). |

Id rule (inferred from names and `startSoundInner` line 188): ids with bit `0x800` (for example `0x58xx`,
`0x18xx`, `0x28xx`) are one-shots; ids without it (`PSSE_EN_BOMB_LOOP` 0x5009, `PSSE_EN_ELEC_HIBA_SPARK`
0x50AD, `PSSE_EN_HIBA_FIRE` 0x50AB, `PSSE_EN_FIRE_CHAPPY_FLAME` 0x50B4, `PSSE_SY_2PSLOT_ROLL` 0x103B) look like
loops. Do not start loops without keeping the handle and stopping it.

Candidates (names only; timbre unheard):

| Event | Sound |
| --- | --- |
| Melee hit | `PSSE_PK_SE_ATTACKHIT` 0x2808 (`PSM::Creature` `startSound`/`PSStartSoundVec`), or `PSSE_PL_ORIMA_PUNCH_HIT` 0x801 |
| Cast / ability | `PSSE_EN_BOMB_START` 0x5808 (`PSSE_EN_BOMB_BIGENEMY` 0x589C is the big blast); per-enemy `PSSE_EN_*` (for example `PSSE_EN_CHAPPY_BITE1` 0x5815) |
| Shield gained | not found. Closest by name: `PSSE_SY_EQUIP_SPLAY` 0x1880, `PSSE_PL_PICKUP_BOMB` 0x8A9 (guesses) |
| Heal | `PSSE_PL_DRINK` 0x80C or `PSSE_SY_PIKI_INCREMENT` 0x1828 (the counter-up blip, `vsSelect2D.cpp:1243`) |
| Stun | `PSSE_EN_DOPING_FLICK_LAST` 0x58B2 or `PSSE_EN_BABY_PRESSED` 0x580F (guesses) |
| Explosion | `PSSE_PK_SE_BOMB` 0x5800, `PSSE_EN_BIGTAKARA_BOMB` 0x595F, `PSSE_EN_HOUDAI_DEAD_BOMB` 0x5933 |
| Shell crack | `PSSE_EN_ROCK_BREAK` 0x586B, `PSSE_EN_DOPING_ROCK_BREAK` 0x58B3 |
| Unit dies | already: `PSStartEnemyFatalHitSE(e, 0.0f)` (0x580B, scaled by size) and `PSStartEnemyGhostSE(e, 0.0f)` (`PS.h:33`, ghost) |
| Star-up | `PSSE_SY_WMAP_ITEM_GET` 0x183E, `PSSE_SY_WORK_FINISH` 0x181C, `PSSE_DOKUTSU_COMPLETE` 0x1833; stream `PSSTR_TREASURE_GET` 0x1001 |
| Fight start | `playSystemSe(PSSE_READYGO_BATTLE_COME, 0)` 0x1826 (what stock does) and/or `PSStart2DStream(P2_STREAM_SOUND_ID(PSSTR_READY_GO_2P))` |
| Victory | `PSStart2DStream(P2_STREAM_SOUND_ID(PSSTR_WIN_ORIMER_2PGAME))` 0x101A; or `PSSE_CHALLENGE_COURSECLEAR` 0x1834 |
| Defeat | `PSSTR_PLAYERDOWN_2PGAME` 0x1018, `PSSTR_ZENMETSU_2PGAME` 0x1019, `PSSTR_DRAW_2PGAME` 0x101C |

For streams, stock result code also does `PSMuteSE_on2D()` and `scene->stopAllSound(2)` to cut the BGM
(`khWinLoseReason.cpp:195-200`); do the same, or `doStopMainSeq(30)`.

### 1c. Safety

- `playSystemSe` is the safest: no creature, no camera, no gate; used on the title screen. SE waves for
  `0x18xx` system sounds must be loaded, and VS menus use them (?).
- Positioned sounds take distance and pan from `JAIBasic::msBasic->mCameras[n].mMtx` (`loopCalc`, line
  ~170), which `setDefaultPSSceneInfo` points at the *PlayCamera* (`baseGameSection.cpp:1262-1267`), not the
  arena `LookAtCamera`. Volume falls with distance from the navi/PlayCamera. Park the navi at the board
  centre or prefer `playSystemSe`. Not verified.
- Needs: a live `SceneMgr` child scene (exists after `setupFloatMemory`), `GAMESYS_IsPlaying` (set in
  `ArenaState::init`) for some item/plant sounds only, `spSysIF`, and the gate open for anything but
  `playSystemSe` and streams.
- `deathProcedure` of a mid/big boss also calls `onDeathMotionTop` -> `jumpRequest` -> `PSMGetMiddleBossSeq`,
  which is null-checked (`PSMainSide_ObjSound.cpp:1002`, `Scene.h:343`).

### 1d. Enemy sounds from outside

- **Anim sounds (roar, step):** call `e->mSoundObj->exec()` once per frame for each live puppet, after the
  motion started with `startMotion` (`playMotion`, `abArena.cpp:347`, which calls `setPSEnemyBaseAnime`,
  `enemyBase.cpp:2244`, to bind the .bas). `exec` -> `onCalcOn` (`PSMainSide_ObjSound.cpp:458`) plays keyed
  sounds. Side effects: `EnemyBase::onCalcOn` also runs `updateBattle` and `updateKehai` (adds the enemy to
  the battle/kehai music directors near a navi with a controller, `calcKehai`, line ~655), which can bring
  in music layers. Test with it off for the BGM first. Mid and big bosses add `calcDistance` and the
  `mAppearFlag` path (`PSMainSide_ObjSound.cpp:973`), so skip bosses at first.
- **Fixed ids:** `e->mSoundObj->startSound(PSSE_EN_xxx, 0)` as game code does (`kingChappyState.cpp:371`,
  `enemyBase.cpp:3318`). Per-enemy ids are in `SoundID.h:650-1043`. Whether each enemy's own wave bank is in
  memory when the enemy is only born (not played) is unverified (?). The `.bas` are connected in
  `EnemyMgrBase::setupSoundViewerAndBas` (`enemyMgrBase.cpp:301`).
- **Boss-only API:** `PSM::EnemyBoss::postPikiAttack(bool)` and `jumpRequest(u16)` (`ObjSound.h`) drive the
  boss BGM seq (`BossBgm_Attack`...), not SEs. Skip.

## PART 2: EFFECTS

### 2a. How efx work

`particleMgr->create(u16 pid, Vector3f& pos, u8 flag)` (`particleMgr.cpp:232`) makes an emitter from
`game.jpc` (loaded in `baseGameSection.cpp:2084`, 2000 particles, 300 emitters, rebuilt each floor load).
Everything below is in `game.jpc`, so no extra resource. Two traps:
- `create` returns null for layer-0 effects when `mActiveViewportCount >= 2` (`particleMgr.cpp:243`), and
  `drawParticle` skips layer 0 in multiplayer mode (`baseGameSection.cpp:1436`). VS is multiplayer, so some
  effects may be invisible (?). A null return just makes `create` return false.
- Two families. **TSimple\*** (fire-and-forget): `mEmitters[]` get a static clipping callback, `fade` and
  `forceKill` are empty, the emitter ends itself. Safe to declare on the stack, as the game does
  (`pikiState.cpp:1275`, `enemyBase.cpp:2547`). **TSync\*/TChasePos/TForever** (`TSync.h`,
  `efxBase.cpp:434`): emitter flagged `JPAEMIT_Immortal` with `mEmitterCallback = this`. They live until
  `fade()` (soft) or `forceKill()`, and the object must outlive the emitter or the callback dangles. Keep
  them in a static array, never on the stack. On floor reload the particle heap is rebuilt: zero the
  array, do not call `fade` on stale emitters.

Existing game uses: death `EnemyBase::createDeadBombEffect` (`enemyBase.cpp:2539`, `efx::TEnemyBomb`),
ghost `efx::TEnemyDead` in `onKill` (1293), `createDropEffect` (1920, `TEnemyDownSmoke`), spawn smoke
`TEnemyApsmoke` (337), poison `TEnemyPoisonL/S` (3302), stun `TEnemyPiyo` (`FitState`, 557-583).

### 2b. Effects we can create

All headers under `include/efx/`; `Arg` types in `efx/Arg.h`. Scale: hex radius is 20-40 units
(`arena_notes.md`), these default to Pikmin-world sizes, so pass scale about 1.0-3.0 and look.

| Effect | Class (header) | Arg / setup | Life / cleanup |
| --- | --- | --- | --- |
| Explosion at a hex | `efx::TEnemyBombM` (or `S`) (`TEnemyBomb.h`; `create` at `efxEnemyGeneral.cpp:1309`) | `ArgScale a(pos, scale)` (`Arg.h:70`) | self-ending. Also `efx::TBombrock` (`TBombrock.h`, `Arg(pos)`, no scale hook) for a bigger blast; set `fx.mEmitters[i]->setScale(s)` after create on `TBombrockABCD/EFGH` parts |
| Hit spark | `TEnemyBombS` at scale 0.2-0.4 on the target (guess) | `ArgScale` | self-ending |
| Electric zap (one-shot) | `efx::TPkKanden` (`TPk.h:124`) | `efx::Arg a(pos)` | self-ending; proven stack use |
| Electric bolt between two units | `efx::TDnkmsThunderA` + `TDnkmsThunderB` (`TDnkms.h`) | `setupEffect(Vector3f* from, Vector3f* to)`, then `create(&arg)` | TSync: `fade()` after ~10-20 frames; keep in a static array |
| Poison cloud | `efx::TEnemyPoisonL` / `S` (`TEnemyPoison.h`) | `ArgScale` | self-ending (1 emitter, id 0x22E/0x22F) |
| Stun stars | `efx::TEnemyPiyo` (`TEnemyPiyo.h`) | `fx.mPosition = e->getFitEffectPos();` `ArgEnemyType a(e->mPosition, e->getEnemyTypeID(), e->mScaleModifier)`; `fx.create(&a)`. Returns false for enemy types without a scale case (`efxEnemyGeneral.cpp:~60-225`) | TSync: `fx.fade()` when the stun ends. Static array |
| Burn flame on a unit | `efx::TChasePos fx(PID_PkMoeA, &firePos)` (`TChasePos.h:21`, `TPk.h:134` `TPkMoeA`) or `efx::THibaFire` (`THibaFire.h`, TForever4, big geyser) at `Arg(pos)` | keep `Vector3f firePos` per puppet and update it each frame; after create `fx.mEmitter->setScaleOnly(s)` | TSync: `fade()`. `TPkMoeA` is never used in the shipped code (unproven) |
| Heal sparkle | `efx::TOnyonPuffKira` (`TOnyon.h:40`) one-shot, or `efx::TKurageKira(Vector3f*)` (`TKurage.h:80`, chases a position) | `Arg(pos)`; then `fx.mEmitters[0]->setScale(s)` | one-shot self-ends; Kurage is TSync |
| Spawn / star-up puff | `efx::TEnemyApsmokeM/S` (`TEnemyApsmoke.h`) | `ArgScale` | self-ending |
| Ghost on death | already done by `kill()` | | |
| Shield bubble | not found as a particle. Use a wireframe sphere (2c) | | |
| Rage aura | no tint API found. `TChasePos(PID_PkGlow1, &pos)` is a sprout glow (guess) | | TSync |
| Shell crack | `PSSE_EN_ROCK_BREAK` plus a `TEnemyBombS` puff; `efx::TRock` exists (`TRock.h`, unread) | | |

### 2c. Simple drawing

- **Pattern that works today:** `drawLabels` (`abArena.cpp:1058`) in `pre2dDraw`: `gfx.initPrimDraw(nullptr)`,
  `gfx.initPerspPrintf(vp)` (= `initPrimDraw(vp->getMatrix(false))` + `vp->setProjection()`, Z test on, Z
  write off, `graphics.cpp:1013`). After that, world-space GX lines work.
- **Lines and spheres:** set `gfx.mDrawColor = Color4(r, g, b, a)` (`Graphics.h:429`), then
  `gfx.drawLine(Vector3f& a, Vector3f& b)` (`graphics.cpp:463`) or `gfx.drawSphere(Vector3f& center, f32 r)`
  (505: three rings of 16 line segments, wireframe). `initPrimDraw` sets blend off, so alpha does nothing.
  `perspPrintf` overwrites position matrix 0, so do primitives *before* the labels, or call
  `GXLoadPosMtxImm(gfx.mMatrix.mMatrix.mtxView, 0)` again. In the game these are called from
  `doDirectDraw`/`doDebugDraw` (`aiTeki.cpp:246`, `farm.cpp:83`); our `pre2dDraw` is the same GX state (?).
- **Do not use:** `drawRect`, `drawBox`, `drawCylinder`, `drawTube`, `drawPoint`, `drawRectangle` are empty
  `UNUSED FUNCTION` stubs (`graphics.cpp:445-700`).
- **Screen flash (2D):** in `pre2dDraw`, after `gfx.mOrthoGraph.setPort();` call
  `J2DFillBox(0.0f, 0.0f, fbWidth, efbHeight, JUtility::TColor(r, g, b, a))` (`J2DGrafContext.h:118`; use as
  `dvdStatus.cpp:101` with `JUTVideo::sManager->mRenderModeObj->fbWidth/efbHeight`). Alpha blending is
  expected (the fade wipe does it) (?). Text: `J2DPrint` as the arena does, or `perspPrintf` for floating
  numbers at a unit.

## What to build first

**Sounds (least likely to crash, in order)**
1. `PSSystem::getSceneMgr()->doStartMainSeq();` in `ArenaState::init` after the floor loaded: BGM plus the SE gate.
2. `PSSystem::spSysIF->playSystemSe(PSSE_READYGO_BATTLE_COME, 0);` at fight start (`PHASE_INTRO` -> first step).
3. `PSSystem::spSysIF->playSystemSe(PSSE_SY_WMAP_ITEM_GET, 0);` for star-up (the star-up event is in the shop layer, later).
4. On `EV_END`: `PSStart2DStream(P2_STREAM_SOUND_ID(PSSTR_WIN_ORIMER_2PGAME))` for side-0 win, `PSSTR_PLAYERDOWN_2PGAME` for a loss, then `doStopMainSeq(30)`.
5. `EV_DAMAGE` / `EV_ATTACK`: `PSStartSoundVec(PSSE_PK_SE_ATTACKHIT, (Vec*)&target->enemy->mPosition)` (gate open, so works; throttle to 1 per 3 frames).
6. `EV_EXPLODE`: `PSStartSoundVec(PSSE_PK_SE_BOMB, (Vec*)&puppetPos)`. Fall back to `playSystemSe(PSSE_SY_MENU_DECIDE, 0)` as a test beep if world sounds are quiet.

**Effects**
1. `EV_EXPLODE`: `efx::ArgScale a(pos, 2.0f); efx::TEnemyBombM fx; fx.create(&a);` (stack, self-ending).
2. Hit spark: `efx::ArgScale a(pos, 0.3f); efx::TEnemyBombS fx; fx.create(&a);`.
3. Zap: `efx::TPkKanden fx; efx::Arg a(pos); fx.create(&a);`.
4. Poison cloud: `efx::TEnemyPoisonL fx; efx::ArgScale a(pos, 1.0f); fx.create(&a);`.
5. Heal sparkle: `efx::TOnyonPuffKira fx; efx::Arg a(pos); if (fx.create(&a)) fx.mEmitters[0]->setScale(1.5f);`.
6. Shield: in `pre2dDraw` before the labels, `gfx.initPrimDraw(nullptr); gfx.initPerspPrintf(vp); gfx.mDrawColor = Color4(80, 200, 255, 255); gfx.drawSphere(center, hexRadius * 0.7f);` for each shielded puppet (zero resources, no lifetime). Stun (`TEnemyPiyo`) and burn (`TChasePos`) come next because they need static `TSync` storage and `fade`.
