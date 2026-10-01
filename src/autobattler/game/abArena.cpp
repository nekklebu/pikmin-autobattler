#include "autobattler/game/abArena.h"
#include "autobattler/game/abTuning.h"
#include "autobattler/ab_core.h"

#include "types.h"
#include "string.h"
#include "BuildSettings.h"
#include "Camera.h"
#include "CollInfo.h"
#include "Graphics.h"
#include "System.h"
#include "Viewport.h"
#include "sysMath.h"
#include "trig.h"
#include "Dolphin/os.h"
#include "Game/EnemyAnimatorBase.h"
#include "Game/EnemyBase.h"
#include "Game/Entities/BigFoot.h"
#include "Game/Entities/Damagumo.h"
#include "Game/Entities/Houdai.h"
#include "Game/EnemyMgrBase.h"
#include "Game/EnemyStateMachine.h"
#include "Game/GameSystem.h"
#include "Game/MapMgr.h"
#include "Game/Navi.h"
#include "Game/VsGame.h"
#include "Game/VsGameSection.h"
#include "Game/enemyInfo.h"
#include "Game/generalEnemyMgr.h"
#include "JSystem/J2D/J2DPrint.h"
#include "JSystem/J3D/J3DJoint.h"
#include "JSystem/J3D/J3DModel.h"
#include "JSystem/JFramework/JFWSystem.h"
#include "JSystem/JKernel/JKRHeap.h"
#include "JSystem/JUtility/TColor.h"
#include "Screen/Game2DMgr.h"
#include "SysShape/AnimMgr.h"
#include "SysShape/Animator.h"
#include "SysShape/Joint.h"
#include "SysShape/Model.h"
#include "Sys/Sphere.h"
#include "Matrixf.h"
#include "Color4.h"
#include "ParticleMgr.h"
#include "PS.h"
#include "SoundID.h"
#include "PSSystem/PSScene.h"
#include "PSSystem/PSSeq.h"
#include "PSSystem/PSSystemIF.h"
#include "PSM/ObjCalc.h"
#include "PSM/Se.h"
#include "efx/Arg.h"
#include "efx/TChasePos.h"
#include "efx/TEnemyBomb.h"
#include "efx/TEnemyPoison.h"
#include "efx/TOnyon.h"
#include "efx/TPk.h"
#include "JSystem/J2D/J2DGrafContext.h"
#include "JSystem/JParticle/JPAEmitter.h"
#include "JSystem/JUtility/JUTVideo.h"

// Self-play arena: plays every self-play preset of the rules core with
// puppeted Pikmin 2 enemies on a VS stage, one core tick per game frame, and
// logs AB lines with OSReport. The rules core decides everything; this file
// only shows it. It never calls rand() or the rand* helpers.
//
// Hooks and flow: docs/autobattler/arena_notes.md.

namespace ab {

namespace {

// ---------------------------------------------------------------------------
// Tuning
// ---------------------------------------------------------------------------

enum {
	ARENA_STAGE = AB_STAGE, // index in /user/abe/vs/stages.txt (abTuning.h)
	ARENA_EDIT  = AB_EDIT,  // layout edit used when that stage has a layout file, so the map is the same every boot
	ARENA_SEED  = 1, // the seed of every preset, as in docs/autobattler/selfplay_expected.txt

	// First preset to play; the arena plays from here to the last preset. 0: all of them
	// (otherwise the compare script reports the earlier ones missing).
	ARENA_FIRST_PRESET = AB_FIRST_PRESET,

	// 1: puppets are DISPLAYED as 1, 2 and 3 stars in turn (fighter index modulo 3), whatever the preset
	// says, to check the star scaling on a preset that is all 1-star. Visual only: the fight is unchanged.
	ARENA_DEMO_STARS = AB_DEMO_STARS,

	// 1: a text label over every puppet: fighter number, enemy name, side (A/B) and the scale in percent
	// read back from the model matrix the next draw uses.
	ARENA_LABELS = AB_LABELS,

	// 0: every preset gets its own floor load with only its own enemy types (the default).
	// 1: one floor load registers every preset's enemy types and the presets play on it
	//    in turn. Fallback if the floor reload between presets misbehaves; needs the
	//    enemy heap to hold the whole roster.
	ARENA_ONE_LOAD = 0,

	INTRO_FRAMES      = TICKS_PER_SECOND,     // puppets stand still for a second before the first tick
	HOLD_FRAMES       = 3 * TICKS_PER_SECOND, // after EV_END
	DEATH_MAX_FRAMES  = 75,                   // the carcass is removed at the end of the dead anim or after this
	ATTACK_MAX_FRAMES = 90,                   // an attack anim stops blocking walk and idle after this
	LEAP_TICKS        = 8,                    // glide for hex changes without EV_MOVE (leap)
	HIT_FRAMES        = 8,                    // length of the squash-and-stretch wobble on EV_DAMAGE
	FIGHT_LOG_TICK    = 90,                   // one AB PUPPET read-back in the fight, at this core tick

	ENEMY_HEAP_RESERVE = 0x180000, // left in the section heap while the enemy heap is filled
	ENEMY_HEAP_MAX     = 0xC00000, // upper bound of the enemy heap request; the unused part is given back
	ENEMY_HEAP_MIN     = 0x100000, // below this the stock size is kept

	ENEMY_ID_COUNT = ::Game::EnemyTypeID::EnemyID_COUNT,
	RESULT_SLOTS   = 8, // finished presets shown on screen
};

const f32 kHexRadiusDefault = 30.0f; // world units, centre to corner, when the onyons can't be found
const f32 kHexRadiusMin     = 20.0f;
const f32 kHexRadiusMax     = 40.0f;
const f32 kBoardShare       = 0.45f; // board depth as a share of the distance between the two onyons
const f32 kBoardDepthInHex  = 12.5f; // 8 rows of pointy hexes are 12.5 radii deep
const f32 kStarScale        = AB_STAR_SCALE; // a puppet grows by this much per star above the first
const f32 kModelFill        = AB_MODEL_FILL; // footprint radius as a share of the hex radius: 0.85 x 40 = 34, so about 68 across, the hex width (69)
const f32 kSkelPad          = 1.25f; // the mesh reaches past the outermost joint by about this factor
const f32 kMaxHeightInHex   = AB_MAX_HEIGHT_HEXES;  // a puppet stands at most this many hex radii tall (long-legged bosses)
const f32 kModelScaleMin    = AB_SCALE_MIN;
const f32 kModelScaleMax    = AB_SCALE_MAX; // small enemies are scaled up to fill the hex, but not beyond this
const f32 kHitWobble        = AB_HIT_WOBBLE; // squash-and-stretch amplitude on a hit, relative to the puppet's own scale
const f32 kGroundSearch     = 200.0f; // ground heights further than this from the board centre are ignored
const f32 kCamDistPerHex    = AB_CAM_DIST_HEXES;  // camera distance in hex radii
const f32 kCamDistMin       = 300.0f;
const f32 kCamDistMax       = 2000.0f;
const f32 kCamPitch         = AB_CAM_PITCH; // radians above the horizon (55 degrees)
const f32 kCamFov           = AB_CAM_FOV; // degrees
const f32 kCamNear          = 1.0f;
const f32 kCamFar           = 12800.0f;
const f32 kSqrt3            = 1.7320508f;

// ---------------------------------------------------------------------------
// Animation indices per enemy type, from the AnimID enums in
// include/Game/Entities/*.h. Every index is checked against the loaded anim
// list before use, so a wrong one is logged and skipped rather than panicking.
// -1: no such animation (the puppet keeps its current one).
// ---------------------------------------------------------------------------

struct AnimSet {
	short enemyId;
	signed char idle;
	signed char walk;
	signed char attack;
	signed char dead;
};

const AnimSet kAnimSets[] = {
	{ 1, 6, 3, 0, 1 },    // Kochappy (KochappyBase.h)
	{ 44, 6, 3, 0, 1 },   // BlueKochappy
	{ 45, 6, 3, 0, 1 },   // YellowKochappy
	{ 76, 6, 3, 0, 1 },   // KumaKochappy (KumaKochappy.h)
	{ 2, 6, 3, 0, 1 },    // Chappy (ChappyBase.h, idle Wait2)
	{ 42, 6, 3, 0, 1 },   // BlueChappy
	{ 43, 6, 3, 0, 1 },   // YellowChappy
	{ 35, 5, 3, 0, 1 },   // KumaChappy: no plain wait, Lost ('wait2')
	{ 12, 4, 4, 5, 0 },   // UjiA: no idle, Move
	{ 13, 4, 4, 5, 0 },   // UjiB
	{ 14, 4, 4, 6, 0 },   // Tobi
	{ 28, 2, 1, 4, 0 },   // ElecBug: attack Discharge
	{ 38, 8, 1, -1, 0 },  // PanModoki: no attack anim
	{ 17, 1, 3, 8, 0 },   // Frog
	{ 18, 1, 3, 8, 0 },   // MaroFrog: Frog indices, unverified
	{ 59, 0, 1, 3, 10 },  // FireOtakara (OtakaraBase.h)
	{ 60, 0, 1, 3, 10 },  // WaterOtakara
	{ 61, 0, 1, 3, 10 },  // GasOtakara
	{ 62, 0, 1, 3, 10 },  // ElecOtakara
	{ 63, 15, 10, 1, 4 }, // Jigumo: walk RunAway
	{ 24, 5, 1, 3, 0 },   // Tank
	{ 25, 5, 1, 3, 0 },   // Wtank
	{ 41, 5, 3, 6, 0 },   // Fuefuki: attack Whisle
	{ 75, 5, 1, 3, 0 },   // Kabuto
	{ 95, 5, 1, 3, 0 },   // Rkabuto (Kabuto.h)
	{ 78, 1, 0, 3, 5 },   // MiniHoudai: idle Search
	{ 55, 5, 5, 9, 0 },   // Hanachirashi: flying anims, kept on the ground
	{ 34, 9, 9, 5, 0 },   // SnakeCrow: no walk
	{ 70, 9, 12, 5, 0 },  // SnakeWhole: walk Jump ('run1')
	{ 94, 1, 2, 3, 7 },   // DangoMushi
	{ 53, 12, 6, 0, 3 },  // KingChappy: idle Caution ('waitact2')
	{ 56, 2, 2, 3, 0 },   // Damagumo: walks by IK, attack Flick
	{ 69, 2, 2, 3, 0 },   // BigFoot
	{ 66, 2, 2, 4, 0 },   // Houdai
};

const AnimSet kNoAnims = { -1, -1, -1, -1, -1 };

// Enemy types the arena never loads or spawns (spawnPuppet logs SPAWN FAIL
// reason=skip-list). The fight and its AB RESULT line don't depend on the
// puppets, so this is the quick way around an enemy that crashes or doesn't
// fit in the enemy heap. Ends with NONE, e.g. { 56, 69, NONE } skips
// Damagumo and BigFoot.
const short kSkipEnemyIds[] = { NONE };

bool skippedEnemy(int enemyId)
{
	for (int i = 0; kSkipEnemyIds[i] != NONE; i++) {
		if (kSkipEnemyIds[i] == enemyId) {
			return true;
		}
	}
	return false;
}

const AnimSet* findAnimSet(int enemyId)
{
	for (int i = 0; i < (int)(sizeof(kAnimSets) / sizeof(kAnimSets[0])); i++) {
		if (kAnimSets[i].enemyId == enemyId) {
			return &kAnimSets[i];
		}
	}
	return &kNoAnims;
}

// ---------------------------------------------------------------------------
// State. Plain data only: no static constructors.
// ---------------------------------------------------------------------------

enum ArenaPhase {
	PHASE_IDLE,     // before the arena state is entered
	PHASE_START,    // lay out the board, fix the camera
	PHASE_SETUP,    // set up the preset, spawn puppets
	PHASE_INTRO,    // stand still
	PHASE_FIGHT,    // one core tick per frame
	PHASE_HOLD,     // three seconds after EV_END
	PHASE_TEARDOWN, // remove the puppets, reload the floor for the next preset
	PHASE_DONE,     // every preset played
};

// One finished preset, shown on screen in case OSReport never reaches the log.
struct Result {
	int done;
	int winner;
	int ticks;
	int alive0, alive1;
	int hp0, hp1;
};

struct Puppet {
	::Game::EnemyBase* enemy; // nullptr when there is none (spawn failed, removed)
	const AnimSet* anims;
	int enemyId;
	int hexTo; // the hex the puppet stands on or glides to
	int glideTicks;
	int glideElapsed;
	f32 fromX, fromY, fromZ;
	f32 x, y, z;
	f32 faceDir;
	int anim;         // current anim index, -1 before the first
	int attackFrames; // > 0 while an attack anim plays
	int deathFrames;  // >= 0 once dying
	int hitFrames;    // > 0 while the hit wobble plays
	f32 scale;        // the fitted scale, stars included (mScaleModifier)
	// Sound and effects (all set by spawnPuppet)
	bool placed;          // x, y, z hold a real position (the spawn worked), also after the death
	const char* popText;  // word popping up over the unit (AB_PROC_LABELS), a string literal
	int popFrames;        // > 0 while it shows
	int popColor;         // PopColor
	int fxCooldown;       // frames until the next hit spark on this unit
	bool starsTried;      // AB_FX_STATIC: stun stars tried for the current stun
	bool flameTried;      // AB_FX_STATIC: burn flame tried for the current burn
};

struct Board {
	f32 cx, cy, cz; // centre
	f32 fx, fz;     // unit vector from side 0 to side 1
	f32 rx, rz;     // unit vector along a row
	f32 radius;     // hex radius
	f32 hx[HEXES];
	f32 hy[HEXES];
	f32 hz[HEXES];
};

// Sound and effect kinds, for the rate limits and the logs.
enum SfxKind {
	SFX_START,
	SFX_HIT,
	SFX_CAST,
	SFX_HEAL,
	SFX_SHIELD,
	SFX_STUN,
	SFX_EXPLODE,
	SFX_DIE,
	SFX_SHELL,
	SFX_PROC,
	SFX_COUNT,
};

enum FxKind {
	FX_BOMB,    // TEnemyBombM
	FX_SPARK,   // TEnemyBombS
	FX_ZAP,     // TPkKanden
	FX_POISON,  // TEnemyPoisonS
	FX_SPARKLE, // TOnyonPuffKira
	FX_STARS,   // TChasePos PID_EnemyPiyo (AB_FX_STATIC)
	FX_FLAME,   // TChasePos PID_PkMoeA (AB_FX_STATIC)
	FX_COUNT,
};

enum PopColor {
	POP_RED,
	POP_GREEN,
	POP_BLUE,
	POP_YELLOW,
	POP_ORANGE,
	POP_WHITE,
};

enum {
	SFX_POS_SLOTS  = 32, // positional sound sources (AB_SFX_2D 0), reused in turn
	SFX_MIN_GAP    = 2,  // frames between two sounds of the same kind (hits: AB_SFX_GAP)
	FX_PER_FRAME   = 3,  // particle effects started per frame at most
	FX_HIT_COOL    = 6,  // frames between two hit sparks on one unit
	POP_FRAMES     = 45, // how long a pop-up word shows
	FLASH_FRAMES   = 10, // the end-of-fight flash
	SHIELDS_DRAWN  = 8,  // wire balls drawn per frame at most
	LOG_FIRST      = 3,  // per preset, only the first few AB SFX / AB FX lines of each kind
	LOG_FAIL_FIRST = 5,  // per preset, only the first few failures of each kind
};

// Sound, music and effect state. Plain data: the two TChasePos arrays (AB_FX_STATIC) are made on the
// section heap by the ArenaState constructor, like the camera.
struct FxState {
	int clock;          // arena frames, for the rate limits
	int budget;         // effects that may still start this frame
	bool musicStarted;  // the main seq was started on this floor (once per floor, like the stock VS game)
	int flashFrames;    // > 0 while the end flash shows
	int lastAction;     // EV_ATTACK, EV_CAST or EV_EXPLODE: the last one this tick, NONE before any
	int lastCastKind;   // AbilityKind of the last EV_CAST this tick
	int sfxLast[SFX_COUNT];
	int sfxLogged[SFX_COUNT];
	int fxLogged[FX_COUNT];
	int sfxPlayed, sfxFailed, fxMade, fxFailed, fxSkipped;
	int failLogged;
	int sfxPosNext;
	Vec sfxPos[SFX_POS_SLOTS];  // sound sources stay valid for as long as the sound plays
	Vec starPos[MAX_FIGHTERS];  // where the stun stars of each fighter are drawn (AB_FX_STATIC)
	Vec flamePos[MAX_FIGHTERS]; // where the burn flame of each fighter is drawn (AB_FX_STATIC)
	efx::TChasePos* stars;      // [MAX_FIGHTERS] or nullptr
	efx::TChasePos* flames;     // [MAX_FIGHTERS] or nullptr
};

struct Arena {
	int phase;
	int preset;
	int presetCount;
	int frame;
	int spawned;
	int spawnFails;
	int offFloor; // hexes with no floor found near the board height
	bool cameraReady;
	LookAtCamera* camera;
	::Game::EnemyFSMState* puppetState;
	Board board;
	Combat combat;
	Puppet puppets[MAX_FIGHTERS];
	unsigned char animWarned[ENEMY_ID_COUNT];
	Result results[RESULT_SLOTS];
	FxState fx;
};

Arena sArena;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

f32 clampf(f32 v, f32 lo, f32 hi)
{
	if (v < lo) {
		return lo;
	}
	if (v > hi) {
		return hi;
	}
	return v;
}

f32 heading(f32 dx, f32 dz)
{
	return roundAng(JMAAtan2Radian(dx, dz));
}

bool validHex(int hex)
{
	return hex >= 0 && hex < HEXES;
}

Vector3f hexPos(int hex)
{
	const Board& b = sArena.board;
	return Vector3f(b.hx[hex], b.hy[hex], b.hz[hex]);
}

// Floor height under (x, z), or the fallback when the map has nothing sensible there.
f32 groundY(f32 x, f32 z, f32 fallback, bool* found)
{
	*found = false;
	if (!::Game::mapMgr) {
		return fallback;
	}
	Vector3f pos(x, fallback + 50.0f, z);
	f32 y = ::Game::mapMgr->getMinY(pos);
	if (y < fallback - kGroundSearch || y > fallback + kGroundSearch) {
		return fallback;
	}
	*found = true;
	return y;
}

const char* enemyName(int enemyId)
{
	char* name = ::Game::EnemyInfoFunc::getEnemyName(enemyId, 0xFFFF);
	return name ? name : "?";
}

bool animCompleted(::Game::EnemyBase* e)
{
	return e->mAnimator->getAnimator().isFlag(SysShape::Animator::AnimCompleted);
}

// Starts an animation after checking the index exists in the loaded anim list
// (an unknown index panics in SysShape::Animator::startAnim).
bool playMotion(Puppet* p, int anim)
{
	if (anim < 0 || !p->enemy) {
		return false;
	}
	::Game::EnemyBase* e    = p->enemy;
	SysShape::Animator& ani = e->mAnimator->getAnimator(0);
	if (!ani.mAnimMgr || !ani.mAnimMgr->getAnimByID(anim)) {
		if (p->enemyId >= 0 && p->enemyId < ENEMY_ID_COUNT && !sArena.animWarned[p->enemyId]) {
			sArena.animWarned[p->enemyId] = 1;
			OSReport("AB ANIM MISSING enemyId=%d anim=%d\n", p->enemyId, anim);
		}
		return false;
	}
	e->endBlend();
	e->startMotion(anim, nullptr);
	p->anim = anim;
	return true;
}

// Turns a freshly born enemy into a puppet: its own AI never runs again, it
// has no physics or collision, and it stays animated and visible off camera.
void puppetize(::Game::EnemyBase* e)
{
	::Game::EnemyFSMState* start = e->mCurrentLifecycleState;
	if (start && start != sArena.puppetState) {
		start->cleanup(e); // undoes start-state flags (Stay, HideWait, ...)
	}
	e->mCurrentLifecycleState = sArena.puppetState; // per-type doUpdate runs mFsm->exec, which now does nothing

	e->endBlend();
	e->hardConstraintOn();
	e->setAtari(false);
	e->setEmotionNone();
	e->disableEvent(0, ::Game::EB_Cullable | ::Game::EB_ModelHidden | ::Game::EB_Invulnerable | ::Game::EB_FlickEnabled
	                       | ::Game::EB_LeaveCarcass | ::Game::EB_NoInterrupt | ::Game::EB_BitterQueued | ::Game::EB_Constrained);
	e->enableEvent(0, ::Game::EB_Animating | ::Game::EB_LifegaugeVisible | ::Game::EB_DeathEffectEnabled | ::Game::EB_BitterImmune);
	// The engine's hit wobble (EnemyBase::scaleDamageAnim) adds fixed amounts (0.2 XZ, 0.25 Y) to
	// mScaleModifier, made for scale 1: on a 10% puppet it would flip the model inside out. The arena
	// plays its own wobble relative to the puppet's scale (applyPuppetScale), so the engine's is off.
	e->disableEvent(0, ::Game::EB_DamageAnimEnabled | ::Game::EB_TakingDamage | ::Game::EB_SquashOnDamageAnim);
	e->mDamageAnimTimer = 0.0f;
	e->disableEvent(1, ::Game::EB2_Earthquake | ::Game::EB2_Stunned | ::Game::EB2_Dropping | ::Game::EB2_DroppingMassZero);
	e->mTargetVelocity  = Vector3f(0.0f);
	e->mCurrentVelocity = Vector3f(0.0f);
	e->mTargetCreature  = nullptr;
	e->resetAnimSpeed();
}

// ---------------------------------------------------------------------------
// Puppet size
//
// What is drawn is the J3D model's joint world matrices from the last J3DModel::calc() before the
// draw (the enemy models use immediate matrices, J3DShapeMtxConcatView reads them at draw time).
// The enemy's own doAnimationCullingOff builds that calc from makeSRT(mScale, rotation, position),
// so mScale is the drawn size AS LONG AS NOTHING CALCS THE MODEL AGAIN AFTER IT. Creature::setPosition
// with skipPostProc false does: it rebuilds the matrix with EnemyBase::updateTrMatrix (makeTR, no
// scale) and calls calc(). The arena used to call it every frame after the enemies animated, so
// every puppet was drawn at scale 1 whatever mScale said. Positions are now written with
// setPosition(pos, true) (mPosition only) and the enemy's own animation builds the scaled matrix.
// docs/autobattler/arena_notes.md, "Puppet scale", has the code references.
// ---------------------------------------------------------------------------

// Size classes. A puppet's footprint is a share of its hex, set by the unit's cost (cheap units a
// bit under a hex, expensive ones bigger), and the bosses and giants get explicit numbers. The
// percent multiplies the base fit (kModelFill of the hex radius). Tune from a screenshot: a unit that
// looks too big gets a smaller number. Ends with NONE.
struct SizeTune {
	short enemyId;
	short percent;
};
const SizeTune kSizeTune[] = { AB_SIZE_BOSS_TABLE }; // abTuning.h; ends with enemyId -1

// Footprint percent by cost 1..5 for units that are not boss giants (abTuning.h).
const short kCostTune[6] = { 100, AB_COST_SIZE_1, AB_COST_SIZE_2, AB_COST_SIZE_3, AB_COST_SIZE_4, AB_COST_SIZE_5 };

f32 sizeTune(int enemyId, bool boss)
{
	// Giant sizes only for a unit the core marks as a boss-fight giant (Combat::bossMask): in a
	// normal fight the same enemy is sized by cost like everyone else.
	for (int i = 0; boss && kSizeTune[i].enemyId != NONE; i++) {
		if (kSizeTune[i].enemyId == enemyId) {
			return (f32)kSizeTune[i].percent * 0.01f;
		}
	}
	const Data* data = defaultData();
	for (int i = 0; i < data->unitCount; i++) {
		if (data->units[i].enemyId == enemyId) {
			int cost = data->units[i].cost;
			return (f32)kCostTune[(cost >= 1 && cost <= 5) ? cost : 0 + 3] * 0.01f;
		}
	}
	return 1.0f;
}

// The model's extent at its current mScale, from its joints' world positions, relative to the model origin.
struct ModelSize {
	f32 reach;  // largest horizontal distance of a joint from the origin
	f32 height; // highest joint above the origin
	f32 jointR; // largest J3D joint bounding radius (logged only: its space is not documented)
	int joints;
};

// Runs the enemy's own matrix build (the per-frame one, so IK bosses use their own path) and reads
// the joint world matrices it produced.
void measureModel(::Game::EnemyBase* e, ModelSize* out)
{
	out->reach  = 0.0f;
	out->height = 0.0f;
	out->jointR = 0.0f;
	out->joints = 0;
	SysShape::Model* model = e->mModel;
	if (!model || !model->mJ3dModel || !model->mJoints) {
		return;
	}
	e->doAnimationCullingOff();
	J3DModel* j3d = model->mJ3dModel;
	f32 ox        = j3d->mPosMtx[0][3];
	f32 oy        = j3d->mPosMtx[1][3];
	f32 oz        = j3d->mPosMtx[2][3];
	for (int i = 0; i < model->mJointCount; i++) {
		Matrixf* m = model->mJoints[i].getWorldMatrix();
		if (!m) {
			continue;
		}
		f32 dx = m->mMatrix.mtxView[0][3] - ox;
		f32 dy = m->mMatrix.mtxView[1][3] - oy;
		f32 dz = m->mMatrix.mtxView[2][3] - oz;
		f32 r  = pikmin2_sqrtf(dx * dx + dz * dz);
		if (r > out->reach) {
			out->reach = r;
		}
		if (dy > out->height) {
			out->height = dy;
		}
		J3DJoint* jnt = model->mJoints[i].mJ3d;
		if (jnt && jnt->mBoundingSphereRadius > out->jointR) {
			out->jointR = jnt->mBoundingSphereRadius;
		}
		out->joints++;
	}
}

// The scale in the model matrix the next draw uses (length of its x axis).
f32 drawnScale(::Game::EnemyBase* e)
{
	if (!e->mModel || !e->mModel->mJ3dModel) {
		return 0.0f;
	}
	J3DModel* j3d = e->mModel->mJ3dModel;
	f32 x         = j3d->mPosMtx[0][0];
	f32 y         = j3d->mPosMtx[1][0];
	f32 z         = j3d->mPosMtx[2][0];
	return pikmin2_sqrtf(x * x + y * y + z * z);
}

// Sets the puppet's scale everywhere the engine keeps one.
void setPuppetScale(::Game::EnemyBase* e, f32 scale)
{
	e->mScaleModifier = scale; // scaleDamageAnim, KingChappy::doUpdate and the death effects read this
	e->mScale         = Vector3f(scale);
	if (e->mCollTree && e->mCollTree->mPart) {
		e->mCollTree->mPart->setScale(scale);
	}
}

// Sizes the puppet so its footprint (joint reach, padded for the mesh) fills about one hex, then
// applies the stars. Measures at scale 1 (pool objects keep the scale of their last use) and leaves
// the scaled matrix built, so the first drawn frame already has the right size. Returns the scale.
f32 fitToHex(::Game::EnemyBase* e, int stars, bool boss)
{
	int enemyId = (int)e->getEnemyTypeID();
	setPuppetScale(e, 1.0f);

	f32 sphereR = 0.0f;
	if (e->mCollTree && e->mCollTree->mPart) {
		// The root part is a sphere for every enemy (EnemyBase::setParameters reads it the same way);
		// it is usually the bounding sphere of the collision tree.
		Sys::Sphere sphere;
		e->mCollTree->mPart->getSphere(sphere);
		sphereR = sphere.mRadius;
	}
	ModelSize size;
	measureModel(e, &size);

	// Footprint radius: the padded joint reach, or the collision sphere when that is larger (few
	// joints, or a mesh far past its joints).
	f32 modelR = size.reach * kSkelPad;
	if (modelR < sphereR) {
		modelR = sphereR;
	}
	f32 hexR  = sArena.board.radius;
	f32 tune  = sizeTune(enemyId, boss);
	f32 scale = 1.0f;
	if (modelR > 1.0f) {
		scale = kModelFill * hexR * tune / modelR;
	}
	if (size.height * scale > kMaxHeightInHex * hexR && size.height > 1.0f) {
		scale = kMaxHeightInHex * hexR / size.height;
	}
	f32 fit = clampf(scale, kModelScaleMin, kModelScaleMax);

	// Stars make a puppet bigger; applied after the fit, so a 3-star may be a little larger than its hex.
	scale = fit * (1.0f + kStarScale * (f32)(stars > 1 ? stars - 1 : 0));
	setPuppetScale(e, scale);
	e->mBoundingSphere.mRadius = sphereR * scale;
	e->doAnimationCullingOff(); // bake the scaled matrix now

	OSReport("AB SCALE enemyId=%d sphereR=%d lodR=%d reach=%d height=%d joints=%d jointR=%d hexR=%d tune=%d%% fit=%d%% stars=%d "
	         "scale=%d%% drawn=%d%%\n",
	         enemyId, (int)sphereR, (int)e->mCurLodSphere.mRadius, (int)size.reach, (int)size.height, size.joints, (int)size.jointR,
	         (int)hexR, (int)(tune * 100.0f), (int)(fit * 100.0f), stars, (int)(scale * 100.0f), (int)(drawnScale(e) * 100.0f));
	return scale;
}

// Each frame: the fitted scale, with the hit wobble on top (relative to the puppet's own scale).
// Written after the enemies animated, so their next doAnimationCullingOff draws it.
void applyPuppetScale(Puppet* p)
{
	::Game::EnemyBase* e = p->enemy;
	f32 sx               = p->scale;
	f32 sy               = p->scale;
	if (p->hitFrames > 0) {
		f32 t = (f32)(HIT_FRAMES - p->hitFrames) / (f32)HIT_FRAMES;
		f32 w = kHitWobble * sinf(TAU * t) * (1.0f - t);
		sx    = p->scale * (1.0f - w);
		sy    = p->scale * (1.0f + 1.25f * w);
		p->hitFrames--;
	}
	e->mScaleModifier = p->scale;
	e->mScale         = Vector3f(sx, sy, sx);
}

// The leg-walking bosses only rebuild their leg joints by IK (from unit-length axes, ignoring the
// body's mScale) once IKSystemBase::mIsIKEnabled is set by startProgramedIK, which only their
// Land state calls. Puppets never enter it, so their legs are plain animated joints and scale with
// the body. Kept as insurance: IKSystemMgr::checkJointScaleOn makes the IK keep the joints' scale
// (the game uses it for the scalable BigTreasure) should IK ever be switched on.
void scaleIkLegs(::Game::EnemyBase* e, int enemyId)
{
	::Game::IKSystemMgr* ik = nullptr;
	switch (enemyId) {
	case ::Game::EnemyTypeID::EnemyID_Damagumo:
		ik = static_cast< ::Game::Damagumo::Obj*>(e)->mIkSystemMgr;
		break;
	case ::Game::EnemyTypeID::EnemyID_BigFoot:
		ik = static_cast< ::Game::BigFoot::Obj*>(e)->mIkSystemMgr;
		break;
	case ::Game::EnemyTypeID::EnemyID_Houdai:
		ik = static_cast< ::Game::Houdai::Obj*>(e)->mIkSystemMgr;
		break;
	default:
		return;
	}
	OSReport("AB LEGSCALE enemyId=%d ikMgr=%s\n", enemyId, ik ? "yes" : "NO");
	if (ik) {
		ik->checkJointScaleOn();
	}
}

void startGlide(Puppet* p, int hexTo, int ticks)
{
	if (!validHex(hexTo)) {
		return;
	}
	p->fromX        = p->x;
	p->fromY        = p->y;
	p->fromZ        = p->z;
	p->hexTo        = hexTo;
	p->glideTicks   = ticks > 0 ? ticks : 1;
	p->glideElapsed = 0;

	f32 dx = sArena.board.hx[hexTo] - p->x;
	f32 dz = sArena.board.hz[hexTo] - p->z;
	if (dx * dx + dz * dz > 1.0f) {
		p->faceDir = heading(dx, dz);
	}
}

void faceToward(Puppet* p, f32 x, f32 z)
{
	f32 dx = x - p->x;
	f32 dz = z - p->z;
	if (dx * dx + dz * dz > 1.0f) {
		p->faceDir = heading(dx, dz);
	}
}

void killPuppet(Puppet* p, bool quiet)
{
	::Game::EnemyBase* e = p->enemy;
	p->enemy             = nullptr;
	if (!e || !e->isEvent(0, ::Game::EB_Alive)) {
		return;
	}
	int flags = ::Game::CKILL_NotKilledByPlayer | ::Game::CKILL_LeaveNoCarcass;
	if (quiet) {
		flags |= ::Game::CKILL_DisableDeathEffects;
	}
	::Game::EnemyKillArg arg(flags);
	e->kill(&arg);
}

void startDeath(Puppet* p, int fighter)
{
	if (!p->enemy || p->deathFrames >= 0) {
		return;
	}
	::Game::EnemyBase* e = p->enemy;
	p->deathFrames       = 0;
	p->attackFrames      = 0;
	p->glideTicks        = 0;
	e->mHealth           = 0.0f;
	e->disableEvent(0, ::Game::EB_LifegaugeVisible);
	playMotion(p, p->anims->dead);
	e->deathProcedure(); // death bomb effect and sound, as the AI's dead state does
	OSReport("AB DIE preset=%d fighter=%d tick=%d\n", sArena.preset, fighter, sArena.combat.tick);
}

// ---------------------------------------------------------------------------
// Board and camera
// ---------------------------------------------------------------------------

void setupBoard()
{
	Board& b        = sArena.board;
	sArena.offFloor = 0;

	Vector3f a(0.0f);
	Vector3f c(0.0f);
	if (::Game::mapMgr) {
		::Game::mapMgr->getStartPosition(a, 0);
		::Game::mapMgr->getStartPosition(c, 1);
	}
	f32 dx   = c.x - a.x;
	f32 dz   = c.z - a.z;
	f32 dist = pikmin2_sqrtf(dx * dx + dz * dz);

	if (dist < 100.0f && ::Game::naviMgr) {
		::Game::Navi* n0 = ::Game::naviMgr->getAt(0);
		::Game::Navi* n1 = ::Game::naviMgr->getAt(1);
		if (n0 && n1) {
			OSReport("AB BOARD start positions too close (%d), using the navis\n", (int)dist);
			a    = n0->getPosition();
			c    = n1->getPosition();
			dx   = c.x - a.x;
			dz   = c.z - a.z;
			dist = pikmin2_sqrtf(dx * dx + dz * dz);
		}
	}

	if (dist < 100.0f) {
		OSReport("AB BOARD no onyon pair found (dist=%d), board faces +z at the first start position\n", (int)dist);
		b.fx     = 0.0f;
		b.fz     = 1.0f;
		b.cx     = a.x;
		b.cz     = a.z;
		b.radius = kHexRadiusDefault;
	} else {
		b.fx     = dx / dist;
		b.fz     = dz / dist;
		b.cx     = (a.x + c.x) * 0.5f;
		b.cz     = (a.z + c.z) * 0.5f;
		b.radius = clampf(dist * kBoardShare / kBoardDepthInHex, kHexRadiusMin, kHexRadiusMax);
	}
	b.rx = b.fz;
	b.rz = -b.fx;
	bool found;
	b.cy = groundY(b.cx, b.cz, (a.y + c.y) * 0.5f, &found);
	if (!found) {
		OSReport("AB BOARD WARN no floor under the board centre, using the onyon height\n");
	}

	// Odd-r layout (ab_hex.cpp): odd rows shifted half a hex along the row.
	f32 w = kSqrt3 * b.radius;
	for (int hex = 0; hex < HEXES; hex++) {
		int col   = hexCol(hex);
		int row   = hexRow(hex);
		f32 along = ((f32)col + ((row & 1) ? 0.5f : 0.0f) - 3.25f) * w;
		f32 depth = ((f32)row - 3.5f) * 1.5f * b.radius;
		b.hx[hex] = b.cx + b.rx * along + b.fx * depth;
		b.hz[hex] = b.cz + b.rz * along + b.fz * depth;
		b.hy[hex] = groundY(b.hx[hex], b.hz[hex], b.cy, &found);
		if (!found) {
			sArena.offFloor++;
		}
	}

	OSReport("AB BOARD centre=%d,%d,%d forward=%d,%d/1000 hexRadius=%d onyonDist=%d offFloor=%d\n", (int)b.cx, (int)b.cy, (int)b.cz,
	         (int)(b.fx * 1000.0f), (int)(b.fz * 1000.0f), (int)b.radius, (int)dist, sArena.offFloor);
}

// Our own LookAtCamera on viewport 0, behind side 0 and above the board. The
// section's PlayCameras keep updating but are no longer drawn from.
void setupCamera()
{
	sArena.cameraReady = false;
	LookAtCamera* cam  = sArena.camera;
	if (!cam || !sys || !sys->mGfx) {
		OSReport("AB CAMERA FAIL no camera or graphics\n");
		return;
	}
	Viewport* vp = sys->mGfx->getViewport(0);
	if (!vp) {
		OSReport("AB CAMERA FAIL no viewport 0\n");
		return;
	}

	const Board& b = sArena.board;
	f32 dist       = clampf(kCamDistPerHex * b.radius, kCamDistMin, kCamDistMax);
	f32 back       = dist * cosf(kCamPitch);
	f32 up         = dist * sinf(kCamPitch);

	cam->mViewAngle = kCamFov;
	cam->setFixNearFar(true, kCamNear, kCamFar);
	cam->setProjectionNearFar(kCamNear, kCamFar);
	cam->mLookAtPosition = Vector3f(b.cx, b.cy, b.cz);
	cam->mPosition       = Vector3f(b.cx - b.fx * back, b.cy + up, b.cz - b.fz * back);
	cam->mLookAtRotation = Vector3f(0.0f, 1.0f, 0.0f); // the up vector for C_MTXLookAt

	vp->setCamera(cam); // also sets the aspect ratio from the viewport
	cam->update();
	sArena.cameraReady = true;
	OSReport("AB CAMERA distance=%d\n", (int)dist);
}

// ---------------------------------------------------------------------------
// Presets
// ---------------------------------------------------------------------------

void spawnPuppet(int fighter)
{
	Combat* c  = &sArena.combat;
	Puppet* p  = &sArena.puppets[fighter];
	Fighter* f = &c->fighters[fighter];

	p->enemy        = nullptr;
	p->anims        = &kNoAnims;
	p->enemyId      = NONE;
	p->hexTo        = f->hex;
	p->glideTicks   = 0;
	p->glideElapsed = 0;
	p->anim         = -1;
	p->attackFrames = 0;
	p->deathFrames  = -1;
	p->hitFrames    = 0;
	p->scale        = 1.0f;
	p->placed       = false;
	p->popText      = nullptr;
	p->popFrames    = 0;
	p->popColor     = POP_WHITE;
	p->fxCooldown   = 0;
	p->starsTried   = false;
	p->flameTried   = false;

	const Data* data = c->data;
	if (!data || f->type < 0 || f->type >= data->unitCount) {
		OSReport("AB SPAWN FAIL preset=%d type=%d enemyId=%d reason=type\n", sArena.preset, (int)f->type, -1);
		sArena.spawnFails++;
		return;
	}
	int enemyId = data->units[f->type].enemyId;
	if (enemyId < 0 || enemyId >= ENEMY_ID_COUNT || !validHex(f->hex)) {
		OSReport("AB SPAWN FAIL preset=%d type=%d enemyId=%d reason=id-or-hex hex=%d\n", sArena.preset, (int)f->type, enemyId, (int)f->hex);
		sArena.spawnFails++;
		return;
	}
	if (skippedEnemy(enemyId)) {
		OSReport("AB SPAWN FAIL preset=%d type=%d enemyId=%d reason=skip-list\n", sArena.preset, (int)f->type, enemyId);
		sArena.spawnFails++;
		return;
	}

	const Board& b = sArena.board;
	Vector3f pos   = hexPos(f->hex);
	f32 dir        = f->side == 0 ? heading(b.fx, b.fz) : heading(-b.fx, -b.fz);

	// Logged before the enemy's own code runs (birth, init), so a crash there names the enemy.
	OSReport("AB SPAWN preset=%d fighter=%d side=%d type=%d enemyId=%d (%s) hex=%d\n", sArena.preset, fighter, (int)f->side, (int)f->type,
	         enemyId, enemyName(enemyId), (int)f->hex);

	::Game::EnemyBirthArg arg;
	arg.mPosition        = pos;
	arg.mFaceDir         = dir;
	arg.mIsInPiklopedia  = false;
	::Game::EnemyBase* e = ::Game::generalEnemyMgr ? ::Game::generalEnemyMgr->birth(enemyId, arg) : nullptr;
	if (!e) {
		OSReport("AB SPAWN FAIL preset=%d type=%d enemyId=%d reason=birth (%s)\n", sArena.preset, (int)f->type, enemyId,
		         enemyName(enemyId));
		// Why: no manager for the id, or no free pool object of that type. Both show up here.
		int origId                    = ::Game::EnemyNumInfo::getOriginalEnemyID(enemyId);
		::Game::EnemyMgrBase* failMgr = ::Game::generalEnemyMgr ? ::Game::generalEnemyMgr->getIEnemyMgrBase(origId) : nullptr;
		OSReport("AB SPAWN DIAG enemyId=%d origId=%d mgr=%s registered=%d limit=%d inUse=%d\n", enemyId, origId, failMgr ? "yes" : "NO",
		         (int)::Game::generalEnemyMgr->getEnemyNum(enemyId, true), failMgr ? failMgr->mObjLimit : -1,
		         failMgr ? failMgr->mNumObjects : -1);
		sArena.spawnFails++;
		return;
	}
	e->init(nullptr);
	puppetize(e);

	p->enemy   = e;
	p->anims   = findAnimSet(enemyId);
	p->enemyId = enemyId;
	p->x       = pos.x;
	p->y       = pos.y;
	p->z       = pos.z;
	p->fromX   = pos.x;
	p->fromY   = pos.y;
	p->fromZ   = pos.z;
	p->faceDir = dir;
	p->placed  = true;

	// Position only (skipPostProc): setPosition(pos, false) would rebuild the model matrix without
	// the scale (EnemyBase::updateTrMatrix is makeTR). fitToHex builds the scaled one.
	e->updateFaceDir(dir);
	e->setPosition(pos, true);
	e->mMaxHealth = (f32)f->maxHp;
	e->mHealth    = (f32)f->hp;
	playMotion(p, p->anims->idle);

	int shownStars = ARENA_DEMO_STARS ? 1 + (fighter % 3) : (int)f->stars;
	f32 scale      = fitToHex(e, shownStars, (c->bossMask >> fighter) & 1u);
	p->scale       = scale;
	scaleIkLegs(e, enemyId);
	sArena.spawned++;

	OSReport("AB SPAWN OK preset=%d fighter=%d stars=%d scale=%d%%\n", sArena.preset, fighter, shownStars, (int)(scale * 100.0f));
}

void resetFxCounters(); // sound and effects section below

void setupPreset()
{
	Combat* c = &sArena.combat;
	selfplaySetup(c, defaultData(), sArena.preset, ARENA_SEED);
	sArena.spawned    = 0;
	sArena.spawnFails = 0;
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		sArena.puppets[i].enemy = nullptr;
	}
	resetFxCounters();

	OSReport("AB PRESET %d setup fighters=%d\n", sArena.preset, c->fighterCount);
	// The floor's own enemy generators birth any type that has a manager, and the arena registered
	// exactly the preset's types with exactly its fighter counts, so a stray Kochappy or UjiA from a
	// generator would take the pool's only object and fail the spawn (AB SPAWN DIAG inUse=limit).
	// Clear them first. Once our puppets fill every pool nothing else can be born.
	if (::Game::generalEnemyMgr) {
		OSReport("AB PRESET %d clearing stray enemies\n", sArena.preset);
		::Game::generalEnemyMgr->killAll();
	}
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		spawnPuppet(i);
	}
	OSReport("AB PRESET %d spawned=%d failed=%d heapFree=%dKB\n", sArena.preset, sArena.spawned, sArena.spawnFails,
	         (int)(JKRGetCurrentHeap()->getTotalFreeSize() >> 10));
}

// Forgets every puppet. Before a floor reload they are left alive, as the stock
// game leaves a floor's enemies when it goes down a hole: clearHeap frees them
// with the whole floor heap. After the last preset they are killed quietly.
void teardownPreset(bool reload)
{
	int removed = 0;
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (p->enemy) {
			if (reload) {
				p->enemy = nullptr;
			} else {
				killPuppet(p, true);
			}
			removed++;
		}
	}
	OSReport("AB PRESET %d teardown removed=%d%s\n", sArena.preset, removed, reload ? " (floor reload)" : "");
}

void logResult()
{
	const Combat* c = &sArena.combat;
	int hp[2]       = { 0, 0 };
	int alive[2]    = { 0, 0 };
	for (int i = 0; i < c->fighterCount; i++) {
		const Fighter* f = &c->fighters[i];
		if (f->alive && f->side < 2) {
			alive[f->side]++;
			hp[f->side] += f->hp;
		}
	}
	OSReport(AB_RESULT_FORMAT, sArena.preset, (unsigned int)ARENA_SEED, c->winner, c->tick, alive[0], alive[1], hp[0], hp[1]);

	if (sArena.preset >= 0 && sArena.preset < RESULT_SLOTS) {
		Result* r = &sArena.results[sArena.preset];
		r->done   = 1;
		r->winner = c->winner;
		r->ticks  = c->tick;
		r->alive0 = alive[0];
		r->alive1 = alive[1];
		r->hp0    = hp[0];
		r->hp1    = hp[1];
	}
}

void endFight()
{
	logResult();
	sArena.phase = PHASE_HOLD;
	sArena.frame = 0;
}

Puppet* puppetOf(int fighter)
{
	if (fighter < 0 || fighter >= sArena.combat.fighterCount || fighter >= MAX_FIGHTERS) {
		return nullptr;
	}
	Puppet* p = &sArena.puppets[fighter];
	return p->enemy ? p : nullptr;
}

// ---------------------------------------------------------------------------
// Sound, music and effects (abTuning.h: AB_MUSIC, AB_SFX, AB_FX, ...)
//
// Everything here is guarded: a missing manager or a failed effect is logged
// (rate-limited) and skipped. Research: docs/autobattler/audio_fx_map.md.
// ---------------------------------------------------------------------------

const f32 kSfxVolume = AB_SFX_VOLUME;
const f32 kFxScale   = AB_FX_SCALE;

const char* const kSfxNames[SFX_COUNT] = { "start", "hit", "cast", "heal", "shield", "stun", "explode", "die", "shell", "proc" };
const u32 kSfxIds[SFX_COUNT]           = { AB_SE_START, AB_SE_HIT,     AB_SE_CAST, AB_SE_HEAL,  AB_SE_SHIELD,
                                           AB_SE_STUN,  AB_SE_EXPLODE, AB_SE_DIE,  AB_SE_SHELL, AB_SE_PROC };
const char* const kFxNames[FX_COUNT]   = { "bomb", "spark", "zap", "poison", "sparkle", "stars", "flame" };

// Per preset: the first few failures are logged, then only counted (AB SFX / AB FX summary at teardown).
void logFail(const char* fmt, const char* what)
{
	if (sArena.fx.failLogged < LOG_FAIL_FIRST) {
		sArena.fx.failLogged++;
		OSReport(fmt, what, sArena.preset);
	}
}

// Called by setupPreset: fresh counters and rate limits for each preset.
void resetFxCounters()
{
	FxState& fx = sArena.fx;
	for (int i = 0; i < SFX_COUNT; i++) {
		fx.sfxLast[i]   = -1000;
		fx.sfxLogged[i] = 0;
	}
	for (int i = 0; i < FX_COUNT; i++) {
		fx.fxLogged[i] = 0;
	}
	fx.sfxPlayed    = 0;
	fx.sfxFailed    = 0;
	fx.fxMade       = 0;
	fx.fxFailed     = 0;
	fx.fxSkipped    = 0;
	fx.failLogged   = 0;
	fx.flashFrames  = 0;
	fx.lastAction   = NONE;
	fx.lastCastKind = ABIL_NONE;
}

void logFxSummary()
{
	const FxState& fx = sArena.fx;
	OSReport("AB SFX preset=%d played=%d failed=%d\n", sArena.preset, fx.sfxPlayed, fx.sfxFailed);
	OSReport("AB FX preset=%d made=%d failed=%d skipped=%d\n", sArena.preset, fx.fxMade, fx.fxFailed, fx.fxSkipped);
}

// The game scene under the root sound scene (the VS battle scene), or nullptr. Same object as
// PSSystem::getSceneMgr()->doStartMainSeq() uses, without its asserts.
PSSystem::Scene* soundGameScene()
{
	PSSystem::SceneMgr* mgr = PSSystem::spSceneMgr;
	if (!mgr || !mgr->mScenes) {
		return nullptr;
	}
	return mgr->mScenes->mChild;
}

// The battle music, once per floor (the scene is rebuilt by every floor load), as the stock VS game
// does after its Ready-Go (VsGameSection::startMainBgm). Also opens the world-sound gate
// (Scene_Objects::onStartMainSeq), which the enemies' own death and ghost sounds need.
void startMusic()
{
	if (!AB_MUSIC || sArena.fx.musicStarted) {
		return;
	}
	PSSystem::Scene* scene = soundGameScene();
	if (!scene) {
		OSReport("AB MUSIC FAIL preset=%d no sound scene (sceneMgr=%s), no music\n", sArena.preset, PSSystem::spSceneMgr ? "yes" : "NO");
		return;
	}
	sArena.fx.musicStarted = true;
	OSReport("AB MUSIC start preset=%d\n", sArena.preset);
	scene->startMainSeq();
	OSReport("AB MUSIC started\n");
}

void stopMusic(u32 frames)
{
	if (!AB_MUSIC || !sArena.fx.musicStarted) {
		return;
	}
	PSSystem::Scene* scene = soundGameScene();
	if (!scene) {
		OSReport("AB MUSIC FAIL preset=%d no sound scene to stop\n", sArena.preset);
		return;
	}
	scene->stopMainSeq(frames);
	OSReport("AB MUSIC stop preset=%d\n", sArena.preset);
}

// A jingle on the root scene's stream slot (PSStart2DStream), as the stock VS result screen does.
void playJingle(u32 streamId, const char* name)
{
	if (!AB_JINGLES) {
		return;
	}
	PSSystem::SceneMgr* mgr = PSSystem::spSceneMgr;
	if (!mgr || !mgr->mScenes) {
		OSReport("AB MUSIC FAIL jingle %s: no sound scene\n", name);
		return;
	}
	PSSystem::SeqBase* seq = mgr->mScenes->mSeqMgr.getSeq(1); // what Scene_Global::getGlobalStream asserts on
	if (!seq || seq->getCastType() != PSSystem::SeqBase::TYPE_StreamBgm) {
		OSReport("AB MUSIC FAIL jingle %s: no stream slot\n", name);
		return;
	}
	JAISound** handle = seq->getHandleP();
	if (handle && *handle) {
		OSReport("AB MUSIC jingle %s skipped: the stream slot is still playing\n", name);
		return;
	}
	OSReport("AB MUSIC jingle %s preset=%d\n", name, sArena.preset);
	PSStart2DStream(P2_STREAM_SOUND_ID(streamId));
}

// One event sound. Flat (playSystemSe: no position, no sound gate) with AB_SFX_2D, else at the
// position (PSStartSoundVec: needs the gate AB_MUSIC opens, fades with distance from the PlayCamera).
void playSfx(int kind, const Vector3f& at)
{
	if (!AB_SFX || kind < 0 || kind >= SFX_COUNT) {
		return;
	}
	FxState& fx = sArena.fx;
	u32 id      = kSfxIds[kind];
	if (id == 0) {
		return;
	}
	if (!(id & 0x800)) {
		fx.sfxFailed++;
		logFail("AB SFX FAIL %s: not a one-shot sound id (no 0x800 bit), skipped preset=%d\n", kSfxNames[kind]);
		return;
	}
	int gap = kind == SFX_HIT ? AB_SFX_GAP : SFX_MIN_GAP;
	if (fx.clock - fx.sfxLast[kind] < gap) {
		return;
	}
	fx.sfxLast[kind] = fx.clock;

	JAISound* se = nullptr;
	if (AB_SFX_2D) {
		if (!PSSystem::spSysIF) {
			fx.sfxFailed++;
			logFail("AB SFX FAIL %s: no PSSystem::spSysIF preset=%d\n", kSfxNames[kind]);
			return;
		}
		se = PSSystem::spSysIF->playSystemSe(id, 0);
	} else {
		PSSystem::SceneMgr* mgr = PSSystem::spSceneMgr;
		// PSStartSoundVec asks the end scene for the gate; the root scene would panic there.
		if (!mgr || !mgr->mScenes || !mgr->mEndScene || mgr->mEndScene == mgr->mScenes || !PSSystem::spSysIF
		    || !PSSystem::SingletonBase<PSM::ObjCalcBase>::sInstance) {
			fx.sfxFailed++;
			logFail("AB SFX FAIL %s: no game sound scene for a placed sound preset=%d\n", kSfxNames[kind]);
			return;
		}
		Vec* pos       = &fx.sfxPos[fx.sfxPosNext];
		fx.sfxPosNext  = (fx.sfxPosNext + 1) % SFX_POS_SLOTS;
		pos->x         = at.x;
		pos->y         = at.y;
		pos->z         = at.z;
		PSM::SeSound* s = PSStartSoundVec(id, pos);
		se              = s;
	}
	if (!se) {
		fx.sfxFailed++;
		logFail("AB SFX FAIL %s: no sound handle (sound gate shut or no free channel) preset=%d\n", kSfxNames[kind]);
		return;
	}
	if (kSfxVolume < 0.99f) {
		se->setVolume(kSfxVolume < 0.0f ? 0.0f : kSfxVolume, 0, SOUNDPARAM_Unk0);
	}
	fx.sfxPlayed++;
	if (fx.sfxLogged[kind] < LOG_FIRST) {
		fx.sfxLogged[kind]++;
		OSReport("AB SFX %s id=0x%x preset=%d tick=%d%s\n", kSfxNames[kind], id, sArena.preset, sArena.combat.tick, AB_SFX_2D ? "" : " placed");
	}
}

// Effect sizes are made for Pikmin-sized things; scale them with the hex (30 = the default hex radius).
f32 fxSize(f32 base)
{
	return base * kFxScale * sArena.board.radius / kHexRadiusDefault;
}

// Whether an effect may start now: AB_FX on, a particle manager, and this frame's budget not spent.
bool fxAllowed(int kind)
{
	if (!AB_FX) {
		return false;
	}
	FxState& fx = sArena.fx;
	if (!particleMgr) {
		fx.fxFailed++;
		logFail("AB FX FAIL %s: no particleMgr preset=%d\n", kFxNames[kind]);
		return false;
	}
	if (fx.budget <= 0) {
		fx.fxSkipped++;
		return false;
	}
	fx.budget--;
	return true;
}

void fxDone(int kind, bool ok, const Vector3f& at)
{
	FxState& fx = sArena.fx;
	if (!ok) {
		// Not fatal: the emitter pool was full, or the effect is one the split-screen VS mode doesn't create.
		fx.fxFailed++;
		logFail("AB FX FAIL %s: create returned false preset=%d\n", kFxNames[kind]);
		return;
	}
	fx.fxMade++;
	if (fx.fxLogged[kind] < LOG_FIRST) {
		fx.fxLogged[kind]++;
		OSReport("AB FX %s preset=%d tick=%d at=%d,%d,%d\n", kFxNames[kind], sArena.preset, sArena.combat.tick, (int)at.x, (int)at.y,
		         (int)at.z);
	}
}

// One-shot effects (TSimple*): they end themselves, so a stack object is enough (as the game does).
void fxBomb(const Vector3f& at, f32 size, bool big)
{
	int kind = big ? FX_BOMB : FX_SPARK;
	if (!fxAllowed(kind)) {
		return;
	}
	efx::ArgScale arg(at, size);
	bool ok;
	if (big) {
		efx::TEnemyBombM bomb;
		ok = bomb.create(&arg);
	} else {
		efx::TEnemyBombS bomb;
		ok = bomb.create(&arg);
	}
	fxDone(kind, ok, at);
}

void fxZap(const Vector3f& at)
{
	if (!fxAllowed(FX_ZAP)) {
		return;
	}
	efx::Arg arg(at);
	efx::TPkKanden zap;
	fxDone(FX_ZAP, zap.create(&arg), at);
}

void fxPoison(const Vector3f& at, f32 size)
{
	if (!fxAllowed(FX_POISON)) {
		return;
	}
	efx::ArgScale arg(at, size);
	efx::TEnemyPoisonS poison;
	fxDone(FX_POISON, poison.create(&arg), at);
}

void fxSparkle(const Vector3f& at, f32 size)
{
	if (!fxAllowed(FX_SPARKLE)) {
		return;
	}
	efx::Arg arg(at);
	efx::TOnyonPuffKira kira;
	bool ok = kira.create(&arg);
	if (ok && kira.mEmitters[0]) {
		kira.mEmitters[0]->setScale(size);
	}
	fxDone(FX_SPARKLE, ok, at);
}

// The hit effect for an element: a zap for electric, a puff for poison, a small blast otherwise.
void fxHit(const Vector3f& at, int element, f32 size)
{
	if (element == ELEM_ELECTRIC) {
		fxZap(at);
	} else if (element == ELEM_POISON) {
		fxPoison(at, size);
	} else {
		fxBomb(at, size, false);
	}
}

// Where to show something for a fighter: its puppet (also while dying), else the hex, else the board centre.
Vector3f fighterPos(int fighter, int fallbackHex)
{
	if (fighter >= 0 && fighter < sArena.combat.fighterCount && fighter < MAX_FIGHTERS && sArena.puppets[fighter].placed) {
		const Puppet* p = &sArena.puppets[fighter];
		return Vector3f(p->x, p->y, p->z);
	}
	if (validHex(fallbackHex)) {
		return hexPos(fallbackHex);
	}
	return Vector3f(sArena.board.cx, sArena.board.cy, sArena.board.cz);
}

// Raised a little off the ground, roughly at body height.
Vector3f bodyPos(int fighter, int fallbackHex)
{
	Vector3f pos = fighterPos(fighter, fallbackHex);
	pos.y += sArena.board.radius * 0.6f;
	return pos;
}

Vector3f hexBodyPos(int hex)
{
	Vector3f pos = validHex(hex) ? hexPos(hex) : Vector3f(sArena.board.cx, sArena.board.cy, sArena.board.cz);
	pos.y += sArena.board.radius * 0.4f;
	return pos;
}

// A word over a unit (AB_PROC_LABELS), drawn by drawOverlay.
void popLabel(int fighter, const char* text, int color)
{
	if (!AB_PROC_LABELS || fighter < 0 || fighter >= sArena.combat.fighterCount || fighter >= MAX_FIGHTERS) {
		return;
	}
	Puppet* p = &sArena.puppets[fighter];
	if (!p->placed) {
		return;
	}
	p->popText   = text;
	p->popFrames = POP_FRAMES;
	p->popColor  = color;
}

int abilityRadiusOf(int fighter)
{
	const Combat* c = &sArena.combat;
	if (fighter < 0 || fighter >= c->fighterCount || !c->data) {
		return 1;
	}
	const Fighter* f = &c->fighters[fighter];
	if (f->type < 0 || f->type >= c->data->unitCount) {
		return 1;
	}
	return c->data->units[f->type].abilityRadius + f->fx.castRadius;
}

// A hit spark on a unit, at most one per FX_HIT_COOL frames per unit.
void hitSpark(int fighter, int hex, int element)
{
	if (fighter >= 0 && fighter < MAX_FIGHTERS && fighter < sArena.combat.fighterCount) {
		Puppet* p = &sArena.puppets[fighter];
		if (p->fxCooldown > 0) {
			return;
		}
		p->fxCooldown = FX_HIT_COOL;
	}
	fxHit(bodyPos(fighter, hex), element, fxSize(0.35f));
}

void castFx(const Event& ev)
{
	f32 radius = (f32)abilityRadiusOf(ev.a);
	switch (ev.value) {
	case ABIL_SLAM:
		fxBomb(hexBodyPos(ev.hexFrom), fxSize(0.5f + 0.3f * radius), false);
		break;
	case ABIL_BLAST:
		fxBomb(hexBodyPos(ev.hexTo), fxSize(0.5f + 0.3f * radius), true);
		break;
	case ABIL_BREATH:
		fxHit(hexBodyPos(ev.hexTo), ev.element, fxSize(0.6f));
		break;
	case ABIL_STUN:
		fxZap(bodyPos(ev.b, ev.hexTo));
		break;
	case ABIL_HEAL:
	case ABIL_SHIELD:
		fxSparkle(bodyPos(ev.a, ev.hexFrom), fxSize(1.5f));
		break;
	case ABIL_STRIKE:
	case ABIL_LEAP:
	case ABIL_BURN:
	default:
		fxHit(bodyPos(ev.b, ev.hexTo), ev.element, fxSize(0.45f));
		break;
	}
}

void procFx(const Event& ev)
{
	switch (ev.value) {
	case PROC_DEVOUR:
		popLabel(ev.a, "DEVOUR", POP_GREEN);
		fxSparkle(bodyPos(ev.a, ev.hexFrom), fxSize(1.2f));
		playSfx(SFX_PROC, fighterPos(ev.a, ev.hexFrom));
		break;
	case PROC_RAGE:
		popLabel(ev.a, "RAGE", POP_RED);
		playSfx(SFX_PROC, fighterPos(ev.a, ev.hexFrom));
		break;
	case PROC_SHELL:
		popLabel(ev.b, "SHELL", POP_BLUE);
		hitSpark(ev.b, ev.hexTo, ELEM_NONE);
		playSfx(SFX_SHELL, fighterPos(ev.b, ev.hexTo));
		break;
	case PROC_BOUNCE:
		popLabel(ev.b, "BOUNCE", POP_YELLOW);
		fxHit(bodyPos(ev.b, ev.hexTo), ev.element, fxSize(0.45f));
		playSfx(SFX_PROC, fighterPos(ev.b, ev.hexTo));
		break;
	case PROC_STOMP:
		popLabel(ev.a, "STOMP", POP_ORANGE);
		fxBomb(hexBodyPos(ev.hexTo), fxSize(0.7f), false);
		playSfx(SFX_PROC, fighterPos(ev.a, ev.hexFrom));
		break;
	case PROC_EXECUTE:
		popLabel(ev.b, "EXECUTE", POP_RED);
		playSfx(SFX_PROC, fighterPos(ev.b, ev.hexTo));
		break;
	case PROC_AMBUSH:
		popLabel(ev.a, "AMBUSH", POP_ORANGE);
		playSfx(SFX_PROC, fighterPos(ev.a, ev.hexFrom));
		break;
	case PROC_PINCH:
		popLabel(ev.b, "PINCH", POP_YELLOW);
		break;
	case PROC_SLOW:
		popLabel(ev.b, "SLOW", POP_BLUE);
		break;
	case PROC_BURN:
		popLabel(ev.b, "BURN", POP_ORANGE);
		playSfx(SFX_PROC, fighterPos(ev.b, ev.hexTo));
		break;
	default:
		break;
	}
}

// Sounds, effects and pop-ups for one combat event. Runs before the event moves the puppets.
void eventFx(const Event& ev)
{
	FxState& fx = sArena.fx;
	switch (ev.kind) {
	case EV_ATTACK:
		fx.lastAction = EV_ATTACK;
		break;
	case EV_CAST:
		fx.lastAction   = EV_CAST;
		fx.lastCastKind = ev.value;
		if (ev.value != ABIL_HEAL && ev.value != ABIL_SHIELD) {
			playSfx(SFX_CAST, fighterPos(ev.a, ev.hexFrom)); // heal and shield sound on their EV_HEAL
		}
		castFx(ev);
		break;
	case EV_DAMAGE:
		if (ev.value <= 0) {
			break;
		}
		if (ev.a == NONE) {
			break; // a burn tick: the burn shows as a pop-up (and a flame with AB_FX_STATIC)
		}
		if (fx.lastAction == EV_ATTACK) {
			playSfx(SFX_HIT, fighterPos(ev.b, ev.hexTo));
		}
		hitSpark(ev.b, ev.hexTo, ev.element);
		break;
	case EV_HEAL:
		if (fx.lastAction == EV_CAST && fx.lastCastKind == ABIL_SHIELD) {
			playSfx(SFX_SHIELD, fighterPos(ev.b, ev.hexTo));
			popLabel(ev.b, "SHIELD", POP_BLUE);
		} else {
			playSfx(SFX_HEAL, fighterPos(ev.b, ev.hexTo));
			if (fx.lastAction == EV_CAST && fx.lastCastKind == ABIL_HEAL) {
				popLabel(ev.b, "HEAL", POP_GREEN);
			} else if (ev.b >= 0 && ev.b < MAX_FIGHTERS && ev.b < sArena.combat.fighterCount
			           && sArena.puppets[ev.b].fxCooldown <= 0) {
				// Lifesteal and devour heal often: a sparkle at most every FX_HIT_COOL frames.
				sArena.puppets[ev.b].fxCooldown = FX_HIT_COOL;
				fxSparkle(bodyPos(ev.b, ev.hexTo), fxSize(1.0f));
			}
		}
		break;
	case EV_STUN:
		playSfx(SFX_STUN, fighterPos(ev.b, ev.hexTo));
		popLabel(ev.b, "STUN", POP_YELLOW);
		break;
	case EV_DIE:
		// The game's own death sound comes from deathProcedure (positional, needs the gate AB_MUSIC
		// opens). The flat copy makes sure it is heard; with placed sounds it would only double it.
		if (AB_SFX_2D) {
			playSfx(SFX_DIE, fighterPos(ev.a, ev.hexFrom));
		}
		break;
	case EV_EXPLODE: {
		fx.lastAction = EV_EXPLODE;
		int radius    = 1;
		if (ev.a >= 0 && ev.a < sArena.combat.fighterCount) {
			radius = sArena.combat.fighters[ev.a].fx.volatileRadius;
		}
		playSfx(SFX_EXPLODE, fighterPos(ev.a, ev.hexFrom));
		// The blast covers `radius` hexes around the unit (1.5 hex radii apart): size by that.
		fxBomb(hexBodyPos(ev.hexFrom), fxSize(0.6f + 0.5f * (f32)radius), true);
		popLabel(ev.a, "BOOM", POP_ORANGE);
		break;
	}
	case EV_PROC:
		procFx(ev);
		break;
	case EV_END:
		if (AB_END_FLASH) {
			fx.flashFrames = FLASH_FRAMES;
		}
		if (AB_JINGLES) {
			stopMusic(30);
			if (ev.value == 0) {
				playJingle(PSSTR_WIN_ORIMER_2PGAME, "win");
			} else if (ev.value == 1) {
				playJingle(PSSTR_PLAYERDOWN_2PGAME, "lose");
			} else {
				playJingle(PSSTR_DRAW_2PGAME, "draw");
			}
		}
		break;
	default:
		break;
	}
}

// Ends a following effect softly (TSync::fade hands the emitter back to the particle manager).
void fadeOne(efx::TChasePos* fx)
{
	if (!particleMgr) {
		OSReport("AB FX FAIL fade: no particleMgr, emitter forgotten\n");
		fx->mEmitter = nullptr;
		return;
	}
	fx->fade();
}

// AB_FX_STATIC: stun stars and burn flames that follow a unit while the core says the status lasts.
// The emitters are immortal until fade(), and call back into the TChasePos object, so those live in
// arrays made once on the section heap.
void updateStatusFx(Puppet* p, int i)
{
	FxState& fx = sArena.fx;
	if (!fx.stars || !fx.flames) {
		return;
	}
	const Fighter* f = &sArena.combat.fighters[i];
	bool live        = p->enemy && p->deathFrames < 0 && f->alive;
	f32 hexR         = sArena.board.radius;
	fx.starPos[i].x  = p->x;
	fx.starPos[i].y  = p->y + hexR * 1.6f;
	fx.starPos[i].z  = p->z;
	fx.flamePos[i].x = p->x;
	fx.flamePos[i].y = p->y + hexR * 0.4f;
	fx.flamePos[i].z = p->z;

	efx::TChasePos* stars = &fx.stars[i];
	if (live && f->stunTicks > 0) {
		if (!stars->mEmitter && !p->starsTried && AB_FX && particleMgr) {
			p->starsTried = true;
			Vector3f at(fx.starPos[i].x, fx.starPos[i].y, fx.starPos[i].z);
			efx::Arg arg(at);
			bool ok = stars->create(&arg);
			if (ok && stars->mEmitter) {
				stars->mEmitter->setScaleOnly(fxSize(1.0f));
			}
			fxDone(FX_STARS, ok, at);
		}
	} else {
		p->starsTried = false;
		if (stars->mEmitter) {
			fadeOne(stars);
		}
	}

	efx::TChasePos* flame = &fx.flames[i];
	if (live && f->burnTicks > 0) {
		if (!flame->mEmitter && !p->flameTried && AB_FX && particleMgr) {
			p->flameTried = true;
			Vector3f at(fx.flamePos[i].x, fx.flamePos[i].y, fx.flamePos[i].z);
			efx::Arg arg(at);
			bool ok = flame->create(&arg);
			if (ok && flame->mEmitter) {
				flame->mEmitter->setScaleOnly(fxSize(1.5f));
			}
			fxDone(FX_FLAME, ok, at);
		}
	} else {
		p->flameTried = false;
		if (flame->mEmitter) {
			fadeOne(flame);
		}
	}
}

// Before the floor goes away (teardown): let every following effect fade while its emitter is valid.
void fadeStatusFx()
{
	FxState& fx = sArena.fx;
	if (!fx.stars || !fx.flames) {
		return;
	}
	int faded = 0;
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		if (fx.stars[i].mEmitter) {
			fadeOne(&fx.stars[i]);
			faded++;
		}
		if (fx.flames[i].mEmitter) {
			fadeOne(&fx.flames[i]);
			faded++;
		}
	}
	if (faded) {
		OSReport("AB FX faded %d following effects\n", faded);
	}
}

// After a floor load: the particle heap was rebuilt, so any emitter pointer left is stale. Forget it
// without calling fade().
void forgetStatusFx()
{
	FxState& fx = sArena.fx;
	if (!fx.stars || !fx.flames) {
		return;
	}
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		fx.stars[i].mEmitter  = nullptr;
		fx.stars[i].mFlags    = 0;
		fx.flames[i].mEmitter = nullptr;
		fx.flames[i].mFlags   = 0;
	}
}

// Once per frame while puppets are shown: pop-up and cooldown timers, following effects, and with
// AB_ENEMY_SOUNDS the enemies' own animation sounds.
void updateFx()
{
	Combat* c = &sArena.combat;
	if (sArena.fx.flashFrames > 0) {
		sArena.fx.flashFrames--;
	}
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (p->popFrames > 0) {
			p->popFrames--;
		}
		if (p->fxCooldown > 0) {
			p->fxCooldown--;
		}
		if (!p->placed) {
			continue;
		}
		updateStatusFx(p, i);

		// LivingState::update pumps mSoundObj->exec() every frame; puppets run an empty state instead.
		// Ordinary enemies only: bosses also drive the boss music from there.
		if (AB_ENEMY_SOUNDS && p->enemy && p->deathFrames < 0 && p->enemy->mSoundObj) {
			PSM::EnemyBase* so = p->enemy->mSoundObj;
			int type           = so->getCastType();
			if (type == PSM::CCT_Enemy || type == PSM::CCT_EnemyHekoi || type == PSM::CCT_EnemyNotAggressive) {
				so->exec();
			}
		}
	}
}

void playAttack(Puppet* p, const Event& ev)
{
	Puppet* target = puppetOf(ev.b);
	if (target) {
		faceToward(p, target->x, target->z);
	} else if (validHex(ev.hexTo) && ev.hexTo != ev.hexFrom) {
		faceToward(p, sArena.board.hx[ev.hexTo], sArena.board.hz[ev.hexTo]);
	}
	if (p->deathFrames < 0 && playMotion(p, p->anims->attack)) {
		p->attackFrames = 1;
	}
}

void handleEvent(const Event& ev)
{
	eventFx(ev); // sounds, effects, pop-ups; never moves a puppet or changes the phase
	switch (ev.kind) {
	case EV_MOVE: {
		Puppet* p = puppetOf(ev.a);
		if (p && p->deathFrames < 0) {
			startGlide(p, ev.hexTo, ev.value);
		}
		break;
	}
	case EV_ATTACK: {
		Puppet* p = puppetOf(ev.a);
		if (p) {
			playAttack(p, ev);
		}
		break;
	}
	case EV_CAST: {
		Puppet* p = puppetOf(ev.a);
		if (p) {
			playAttack(p, ev);
			if (ev.value == ABIL_LEAP && validHex(ev.hexTo) && p->deathFrames < 0) {
				startGlide(p, ev.hexTo, LEAP_TICKS);
			}
		}
		break;
	}
	case EV_DAMAGE: {
		Puppet* p = puppetOf(ev.b);
		if (p && p->deathFrames < 0) {
			p->hitFrames = HIT_FRAMES; // the squash-and-stretch hit wobble (applyPuppetScale); health comes from the core
		}
		break;
	}
	case EV_DIE: {
		Puppet* p = puppetOf(ev.a);
		if (p) {
			startDeath(p, ev.a);
		}
		break;
	}
	case EV_END:
		endFight();
		break;
	default: // EV_HEAL, EV_STUN: the health sync and the idle anim show them
		break;
	}
}

void stepFight()
{
	Combat* c = &sArena.combat;
	if (c->winner != NONE) {
		endFight(); // already over (for example an empty preset)
		return;
	}

	combatStep(c);
	sArena.fx.lastAction   = NONE; // what an EV_DAMAGE belongs to (eventFx), within this tick only
	sArena.fx.lastCastKind = ABIL_NONE;
	for (int i = 0; i < c->eventCount; i++) {
		handleEvent(c->events[i]);
		if (sArena.phase != PHASE_FIGHT) {
			return;
		}
	}

	if (c->winner != NONE) {
		OSReport("AB WARN preset=%d ended without EV_END\n", sArena.preset);
		endFight();
	} else if (c->tick > COMBAT_TICK_LIMIT + TICKS_PER_SECOND) {
		OSReport("AB WARN preset=%d still running at tick %d\n", sArena.preset, c->tick);
		endFight();
	}
}

// Where each puppet should be (our target) against where the engine has it, the scale the engine
// holds, and the scale and position in the model matrix the next draw uses (drawn, drawnAt), to see
// whether something overwrites the position or the scale. All in whole units.
void logPuppets(int frame)
{
	Combat* c = &sArena.combat;
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (!p->enemy) {
			continue;
		}
		::Game::EnemyBase* e = p->enemy;
		f32 dx = 0.0f;
		f32 dy = 0.0f;
		f32 dz = 0.0f;
		if (e->mModel && e->mModel->mJ3dModel) {
			dx = e->mModel->mJ3dModel->mPosMtx[0][3];
			dy = e->mModel->mJ3dModel->mPosMtx[1][3];
			dz = e->mModel->mJ3dModel->mPosMtx[2][3];
		}
		OSReport("AB PUPPET frame=%d fighter=%d enemyId=%d want=%d,%d,%d got=%d,%d,%d scaleXYZ=%d,%d,%d%% modifier=%d%% bound=%d drawn=%d%% "
		         "drawnAt=%d,%d,%d\n",
		         frame, i, p->enemyId, (int)p->x, (int)p->y, (int)p->z, (int)e->mPosition.x, (int)e->mPosition.y, (int)e->mPosition.z,
		         (int)(e->mScale.x * 100.0f), (int)(e->mScale.y * 100.0f), (int)(e->mScale.z * 100.0f), (int)(e->mScaleModifier * 100.0f),
		         (int)e->mBoundingSphere.mRadius, (int)(drawnScale(e) * 100.0f), (int)dx, (int)dy, (int)dz);
	}
}

// AB_SHIELD_RINGS: a wireframe ball (Graphics::drawSphere, GX lines, no resources) around every
// shielded unit. Needs initPerspPrintf's matrices; returns whether it drew anything.
bool drawShields(Graphics& gfx)
{
	Combat* c   = &sArena.combat;
	f32 hexR    = sArena.board.radius;
	int drawn   = 0;
	gfx.mDrawColor = Color4(80, 200, 255, 255);
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS && drawn < SHIELDS_DRAWN; i++) {
		Puppet* p        = &sArena.puppets[i];
		const Fighter* f = &c->fighters[i];
		if (!p->enemy || p->deathFrames >= 0 || !f->alive || f->shield <= 0) {
			continue;
		}
		f32 r = clampf(p->enemy->mBoundingSphere.mRadius * 1.1f, hexR * 0.7f, hexR * 2.5f);
		Vector3f centre(p->x, p->y + r * 0.6f, p->z);
		gfx.drawSphere(centre, r);
		drawn++;
	}
	return drawn > 0;
}

// World-space text over each puppet, the way the game labels generators and cave items: the fixed
// label (AB_LABELS) and the pop-up words (AB_PROC_LABELS). The shield balls are drawn first, since
// perspPrintf overwrites the position matrix.
void drawOverlay(Graphics& gfx)
{
	Combat* c = &sArena.combat;
	Viewport* vp = gfx.getViewport(PLAYER1_VIEWPORT);
	if (!vp) {
		return;
	}
	gfx.initPrimDraw(nullptr);
	PerspPrintfInfo info;
	info.mScale = 1.2f;
	info.mColorA.set(255, 255, 80, 255);
	info.mColorB.set(255, 160, 0, 255);
	gfx.initPerspPrintf(vp);
	if (AB_SHIELD_RINGS && sArena.phase != PHASE_DONE && drawShields(gfx)) {
		gfx.initPerspPrintf(vp); // back to the exact state the labels were drawn with
	}
	for (int i = 0; ARENA_LABELS && i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (!p->enemy) {
			continue;
		}
		Vector3f pos = p->enemy->mPosition;
		pos.y += 40.0f;
		// The scale in the model matrix the next draw uses, not just mScale.
		gfx.perspPrintf(info, pos, "%d %s %c %d%%", i, enemyName(p->enemyId), c->fighters[i].side ? 'B' : 'A',
		                (int)(drawnScale(p->enemy) * 100.0f));
	}
	// Pop-ups only while a preset is on screen (their timers run in updateFx).
	if (!AB_PROC_LABELS || (sArena.phase != PHASE_INTRO && sArena.phase != PHASE_FIGHT && sArena.phase != PHASE_HOLD)) {
		return;
	}
	PerspPrintfInfo pop;
	pop.mScale = 1.5f;
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (!p->placed || p->popFrames <= 0 || !p->popText) {
			continue;
		}
		switch (p->popColor) {
		case POP_RED:
			pop.mColorA.set(255, 90, 70, 255);
			pop.mColorB.set(200, 20, 20, 255);
			break;
		case POP_GREEN:
			pop.mColorA.set(140, 255, 120, 255);
			pop.mColorB.set(30, 180, 40, 255);
			break;
		case POP_BLUE:
			pop.mColorA.set(150, 220, 255, 255);
			pop.mColorB.set(40, 120, 255, 255);
			break;
		case POP_YELLOW:
			pop.mColorA.set(255, 255, 120, 255);
			pop.mColorB.set(230, 200, 0, 255);
			break;
		case POP_ORANGE:
			pop.mColorA.set(255, 200, 90, 255);
			pop.mColorB.set(255, 110, 0, 255);
			break;
		default:
			pop.mColorA.set(255, 255, 255, 255);
			pop.mColorB.set(200, 200, 200, 255);
			break;
		}
		// Rises above the fixed label while it shows.
		Vector3f pos(p->x, p->y + (ARENA_LABELS ? 60.0f : 40.0f) + (f32)(POP_FRAMES - p->popFrames) * 0.6f, p->z);
		gfx.perspPrintf(pop, pos, "%s", p->popText);
	}
}

// AB_END_FLASH: a white box over the whole screen, fading out (after mOrthoGraph.setPort()).
void drawFlash()
{
	int frames = sArena.fx.flashFrames;
	if (!AB_END_FLASH || frames <= 0 || !JUTVideo::sManager || !JUTVideo::sManager->mRenderModeObj) {
		return;
	}
	u8 alpha = (u8)(160 * frames / FLASH_FRAMES);
	J2DFillBox(0.0f, 0.0f, (f32)JUTVideo::sManager->mRenderModeObj->fbWidth, (f32)JUTVideo::sManager->mRenderModeObj->efbHeight,
	           JUtility::TColor(255, 255, 255, alpha));
}

void animatePuppets()
{
	Combat* c = &sArena.combat;
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (!p->enemy) {
			continue;
		}
		::Game::EnemyBase* e = p->enemy;
		if (!e->isEvent(0, ::Game::EB_Alive)) {
			// Something else removed it (for example the fall-out-of-map check).
			OSReport("AB PUPPET LOST preset=%d fighter=%d enemyId=%d\n", sArena.preset, i, p->enemyId);
			p->enemy = nullptr;
			continue;
		}

		applyPuppetScale(p);

		if (p->deathFrames >= 0) {
			p->deathFrames++;
			bool animDone = p->anims->dead < 0 || animCompleted(e);
			if (p->deathFrames > DEATH_MAX_FRAMES || (p->deathFrames > 5 && animDone)) {
				killPuppet(p, false); // the ghost effect, no carcass
			}
			continue;
		}

		const Fighter* f = &c->fighters[i];
		if (p->glideTicks == 0 && f->alive && validHex(f->hex) && f->hex != p->hexTo) {
			startGlide(p, f->hex, LEAP_TICKS); // hex changes without EV_MOVE
		}

		if (p->glideTicks > 0) {
			p->glideElapsed++;
			f32 t   = (f32)p->glideElapsed / (f32)p->glideTicks;
			int hex = p->hexTo;
			if (t >= 1.0f) {
				t             = 1.0f;
				p->glideTicks = 0;
			}
			p->x = p->fromX + (sArena.board.hx[hex] - p->fromX) * t;
			p->y = p->fromY + (sArena.board.hy[hex] - p->fromY) * t;
			p->z = p->fromZ + (sArena.board.hz[hex] - p->fromZ) * t;
		}

		// Position only. setPosition(pos, false) would rebuild the model matrix here, after the enemy's
		// own animation, with makeTR and no scale, and that unscaled calc is what the next draw shows.
		// The enemy's doAnimationCullingOff next frame builds the matrix from mPosition and mScale.
		Vector3f pos(p->x, p->y, p->z);
		e->updateFaceDir(p->faceDir);
		e->setPosition(pos, true);
		e->mTargetVelocity  = Vector3f(0.0f);
		e->mCurrentVelocity = Vector3f(0.0f);

		// Health comes from the core every frame (the game regenerates it otherwise).
		e->mMaxHealth = (f32)(f->maxHp > 0 ? f->maxHp : 1);
		e->mHealth    = (f32)(f->hp > 0 ? f->hp : 0);

		if (p->attackFrames > 0) {
			p->attackFrames++;
			if (animCompleted(e) || p->attackFrames > ATTACK_MAX_FRAMES) {
				p->attackFrames = 0;
			}
		}
		if (p->attackFrames == 0) {
			int want = p->glideTicks > 0 ? p->anims->walk : p->anims->idle;
			if (want >= 0 && want != p->anim) {
				playMotion(p, want);
			}
		}
	}
}

void finishAll()
{
	OSReport("AB SELFPLAY DONE\n");
	sArena.phase = PHASE_DONE;
}

void arenaUpdate(::Game::VsGameSection* section)
{
	sArena.fx.clock++;
	sArena.fx.budget = FX_PER_FRAME;
	switch (sArena.phase) {
	case PHASE_START:
		setupBoard();
		setupCamera();
		OSReport("AB ARENA start preset=%d of %d\n", sArena.preset, sArena.presetCount);
		if (sArena.preset < sArena.presetCount) {
			sArena.phase = PHASE_SETUP;
		} else {
			finishAll();
		}
		break;

	case PHASE_SETUP:
		setupPreset();
		sArena.phase = PHASE_INTRO;
		sArena.frame = 0;
		break;

	case PHASE_INTRO:
		animatePuppets();
		if (sArena.frame == 1 || sArena.frame == 14 || sArena.frame == 28) {
			logPuppets(sArena.frame);
		}
		updateFx();
		if (++sArena.frame >= INTRO_FRAMES) {
			sArena.phase = PHASE_FIGHT;
			OSReport("AB PRESET %d fight\n", sArena.preset);
			// As the stock VS game after its Ready-Go: the start sound and the battle music.
			playSfx(SFX_START, Vector3f(sArena.board.cx, sArena.board.cy, sArena.board.cz));
			startMusic();
		}
		break;

	case PHASE_FIGHT:
		stepFight();
		animatePuppets();
		updateFx();
		if (sArena.phase == PHASE_FIGHT && sArena.combat.tick == FIGHT_LOG_TICK) {
			logPuppets(INTRO_FRAMES + FIGHT_LOG_TICK);
		}
		break;

	case PHASE_HOLD:
		animatePuppets();
		updateFx();
		if (++sArena.frame >= HOLD_FRAMES) {
			sArena.phase = PHASE_TEARDOWN;
		}
		break;

	case PHASE_TEARDOWN: {
		// Each preset gets a fresh floor that loads only its own enemy types
		// (arenaPrepareEnemies), so the enemy heap never holds every roster
		// model at once. The reload is the stock one: LoadState with
		// mNeedClearHeap, as when the game goes down a hole, then the 15 s VS
		// load countdown, then this state again.
		bool more   = sArena.preset + 1 < sArena.presetCount;
		bool reload = more && !ARENA_ONE_LOAD;
		fadeStatusFx(); // while the floor's particle manager still owns the emitters
		logFxSummary();
		teardownPreset(reload);
		sArena.preset++;
		if (!more) {
			finishAll();
			break;
		}
		if (!reload) {
			sArena.phase = PHASE_SETUP; // ARENA_ONE_LOAD: the next preset on the same floor
			break;
		}
		OSReport("AB PRESET %d reload floor\n", sArena.preset);
		sArena.phase = PHASE_IDLE;
		::Game::VsGame::LoadArg load(0, 1, true); // load type 1: LoadState transits back to VGS_VS
		section->mFsm->transit(section, ::Game::VsGame::VGS_Load, &load);
		break;
	}

	default: // PHASE_IDLE, PHASE_DONE
		break;
	}
}

// ---------------------------------------------------------------------------
// The VsGame state
// ---------------------------------------------------------------------------

struct ArenaState : public ::Game::VsGame::State {
	ArenaState()
	    : ::Game::VsGame::State(::Game::VsGame::VGS_VS)
	{
		// Made here, on the section heap, so they live as long as the section.
		sArena.camera      = new LookAtCamera;
		sArena.puppetState = new ::Game::EnemyFSMState(-1, "abPuppet");
		sArena.phase       = PHASE_IDLE;
		sArena.cameraReady = false;

		// AB_FX_STATIC: the following effects call back into these objects every frame while their
		// emitter lives, so they are made once here and never freed (like the camera).
		sArena.fx.stars  = nullptr;
		sArena.fx.flames = nullptr;
		if (AB_FX_STATIC) {
			sArena.fx.stars  = new efx::TChasePos[MAX_FIGHTERS];
			sArena.fx.flames = new efx::TChasePos[MAX_FIGHTERS];
			if (!sArena.fx.stars || !sArena.fx.flames) {
				OSReport("AB FX FAIL no memory for the following effects, AB_FX_STATIC off\n");
				sArena.fx.stars  = nullptr;
				sArena.fx.flames = nullptr;
			} else {
				for (int i = 0; i < MAX_FIGHTERS; i++) {
					sArena.fx.starPos[i].x = sArena.fx.starPos[i].y = sArena.fx.starPos[i].z = 0.0f;
					sArena.fx.flamePos[i].x = sArena.fx.flamePos[i].y = sArena.fx.flamePos[i].z = 0.0f;
					sArena.fx.stars[i].mEffectID  = PID_EnemyPiyo;
					sArena.fx.stars[i].mPosition  = reinterpret_cast<Vector3f*>(&sArena.fx.starPos[i]);
					sArena.fx.flames[i].mEffectID = PID_PkMoeA;
					sArena.fx.flames[i].mPosition = reinterpret_cast<Vector3f*>(&sArena.fx.flamePos[i]);
				}
			}
		}
		OSReport("AB FX setup fx=%d static=%s sfx=%d 2d=%d music=%d jingles=%d enemySounds=%d\n", (int)AB_FX,
		         sArena.fx.stars ? "on" : "off", (int)AB_SFX, (int)AB_SFX_2D, (int)AB_MUSIC, (int)AB_JINGLES, (int)AB_ENEMY_SOUNDS);
	}

	virtual void init(::Game::VsGameSection* section, ::Game::StateArg* arg)
	{
		::Game::gameSystem->setFlag(::Game::GAMESYS_IsGameWorldActive);
		::Game::gameSystem->setFlag(::Game::GAMESYS_IsPlaying);
		// The VS loading screen. startFadeBG_Floor only fades its black backdrop (ObjFloor::drawBG);
		// the name and rules panels stay at full alpha until the scene ends. The stock VS GameState
		// replaces the scene by opening the HUD, which we never do, so end it with its fade-out.
		Screen::gGame2DMgr->startFadeBG_Floor();
		Screen::gGame2DMgr->close_Floor();
		for (int i = 0; i < ENEMY_ID_COUNT; i++) {
			sArena.animWarned[i] = 0;
		}
		for (int i = 0; i < MAX_FIGHTERS; i++) {
			sArena.puppets[i].enemy = nullptr; // the floor heap was cleared: no enemy from an earlier preset survives
		}
		sArena.cameraReady = false;
		sArena.phase       = PHASE_START;
		// A new floor: a new sound scene (music not started yet) and a new particle heap.
		sArena.fx.musicStarted = false;
		sArena.fx.flashFrames  = 0;
		forgetStatusFx();
		OSReport("AB ARENA enter preset=%d heapFree=%dKB\n", sArena.preset, (int)(JKRGetCurrentHeap()->getTotalFreeSize() >> 10));
	}

	virtual void exec(::Game::VsGameSection* section)
	{
		section->BaseGameSection::doUpdate();
		if (::Game::gameSystem->paused()) {
			return;
		}
		arenaUpdate(section); // may transit to VGS_Load: nothing after this may touch the state
	}

	virtual void cleanup(::Game::VsGameSection* section)
	{
		::Game::gameSystem->resetFlag(::Game::GAMESYS_IsPlaying); // as GameState::cleanup
		sArena.cameraReady = false;                               // the floor reload gives viewport 0 back to the PlayCamera
		OSReport("AB ARENA leave\n");
	}

	virtual void draw(::Game::VsGameSection* section, Graphics& gfx)
	{
		if (sArena.cameraReady) {
			sArena.camera->update();
		}
		section->BaseGameSection::doDraw(gfx);
	}

	virtual void pre2dDraw(Graphics& gfx, ::Game::VsGameSection* section)
	{
		if (sArena.phase == PHASE_IDLE) {
			return;
		}
		if (ARENA_LABELS || AB_PROC_LABELS || AB_SHIELD_RINGS) {
			drawOverlay(gfx);
		}
		gfx.mOrthoGraph.setPort();
		drawFlash();
		if (!JFWSystem::systemFont) {
			return;
		}
		J2DPrint print(JFWSystem::systemFont, 0.0f);
		print.initiate();
		print.mCharColor.set(JUtility::TColor(255, 255, 255, 255));
		print.mGradientColor.set(JUtility::TColor(255, 255, 255, 255));
		print.mGlyphWidth  = 14.0f;
		print.mGlyphHeight = 14.0f;
		if (sArena.phase == PHASE_DONE) {
			print.print(40.0f, 40.0f, "AB SELFPLAY DONE");
		} else {
			print.print(40.0f, 40.0f, "AB preset %d of %d  tick %d", sArena.preset, sArena.presetCount, sArena.combat.tick);
		}
		// Every finished preset, so a screenshot can stand in for the log.
		f32 y = 60.0f;
		for (int i = 0; i < RESULT_SLOTS; i++) {
			const Result* r = &sArena.results[i];
			if (!r->done) {
				continue;
			}
			print.print(40.0f, y, "%d: winner=%d ticks=%d alive=%d/%d hp=%d/%d", i, r->winner, r->ticks, r->alive0, r->alive1, r->hp0,
			            r->hp1);
			y += 16.0f;
		}
	}
};

} // namespace

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------

void arenaBoot(::Game::VsGameSection* section)
{
	OSReport("AB BOOT selfplay presets=%d units=%d heapFree=%dKB\n", selfplayPresetCount(), defaultData()->unitCount,
	         (int)(JKRGetCurrentHeap()->getTotalFreeSize() >> 10));

	// Set once per boot: the floor reloads between presets keep these.
	sArena.preset      = 0;
	sArena.presetCount = selfplayPresetCount();
	if (ARENA_FIRST_PRESET > 0 && ARENA_FIRST_PRESET < sArena.presetCount) {
		sArena.preset = ARENA_FIRST_PRESET; // skip the earlier presets
	}
	for (int i = 0; i < RESULT_SLOTS; i++) {
		sArena.results[i].done = 0;
	}
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		sArena.puppets[i].enemy = nullptr;
	}

	int stage                       = ARENA_STAGE;
	int stageCount                  = section->mVsStageList ? section->mVsStageList->mStageData.getChildCount() : 0;
	::Game::VsGame::StageData* data = nullptr;
	if (stage >= 0 && stage < stageCount) {
		data = section->mVsStageList->getStageData(stage);
	}
	if (!data) {
		OSReport("AB BOOT stage %d not in stages.txt (%d stages), using the default stage data\n", stage, stageCount);
		data  = new ::Game::VsGame::StageData;
		stage = 0;
	}

	section->mVsStageData = data;
	section->mVsStageNum  = stage;
	strcpy(section->mCaveInfoFilename, data->mCaveInfoFilename);
	strcpy(section->mEditFilename, data->mStageLayoutFilePath);
	section->mEditNumber = ARENA_EDIT;
	section->mTimeLimit  = 0.999f + data->mTimeLimit;
	OSReport("AB BOOT stage=%d caveinfo=%s layout=%s edit=%d\n", stage, section->mCaveInfoFilename, section->mEditFilename,
	         section->mEditNumber);

	// Load type 1 makes LoadState transit to VGS_VS, the arena's slot.
	::Game::VsGame::LoadArg load(0, 1, false);
	section->mFsm->start(section, ::Game::VsGame::VGS_Load, &load);
}

::Game::VsGame::State* arenaCreateState()
{
	return new ArenaState;
}

int arenaPrepareEnemies(::Game::GeneralEnemyMgr* mgr, int heapSize)
{
	if (!mgr || !::Game::gameSystem || !::Game::gameSystem->isVersusMode()) {
		return heapSize;
	}

	// Only the preset about to be played: every preset gets its own floor load
	// (see PHASE_TEARDOWN), so the enemy heap holds one preset's models at a
	// time. With ARENA_ONE_LOAD, every preset: the most copies of each type that
	// any one preset fields, since the pool objects are reused between presets.
	unsigned char counts[ENEMY_ID_COUNT];
	unsigned char inPreset[ENEMY_ID_COUNT];
	for (int id = 0; id < ENEMY_ID_COUNT; id++) {
		counts[id] = 0;
	}
	const Data* data = defaultData();
	Combat* c        = &sArena.combat;                      // scratch: PHASE_SETUP sets it up again
	int preset       = ARENA_ONE_LOAD ? -1 : sArena.preset; // -1 in the log: all presets
	int first        = ARENA_ONE_LOAD ? 0 : sArena.preset;
	int last         = ARENA_ONE_LOAD ? selfplayPresetCount() - 1 : sArena.preset;
	if (first < 0 || last >= selfplayPresetCount() || first > last) {
		OSReport("AB ENEMY SKIP preset=%d out of range, no enemy types\n", sArena.preset);
	}
	for (int pr = first; pr >= 0 && pr <= last && pr < selfplayPresetCount(); pr++) {
		selfplaySetup(c, data, pr, ARENA_SEED);
		for (int id = 0; id < ENEMY_ID_COUNT; id++) {
			inPreset[id] = 0;
		}
		for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
			int type = c->fighters[i].type;
			int id   = (type >= 0 && type < data->unitCount) ? (int)data->units[type].enemyId : (int)NONE;
			if (id < 0 || id >= ENEMY_ID_COUNT) {
				OSReport("AB ENEMY SKIP preset=%d type=%d enemyId=%d\n", pr, type, id);
				continue;
			}
			if (inPreset[id] < 255) {
				inPreset[id]++;
			}
			if (inPreset[id] > counts[id]) {
				counts[id] = inPreset[id];
			}
		}
	}

	// Only the arena's types: the stock VS types (cherry-card enemies) and any
	// enemies in the stage's caveinfo are dropped to save the enemy heap.
	mgr->resetEnemyNum();
	int types = 0;
	for (int id = 0; id < ENEMY_ID_COUNT; id++) {
		if (!counts[id]) {
			continue;
		}
		if (skippedEnemy(id)) {
			OSReport("AB ENEMY SKIP enemyId=%d reason=skip-list\n", id);
			continue;
		}
		if (!::Game::EnemyInfoFunc::getEnemyInfo(id, 0xFFFF)) {
			OSReport("AB ENEMY SKIP enemyId=%d reason=no-info\n", id);
			continue;
		}
		mgr->addEnemyNum(id, counts[id], nullptr);
		OSReport("AB ENEMY REGISTER preset=%d enemyId=%d (%s) count=%d\n", preset, id, enemyName(id), (int)counts[id]);
		types++;
	}

	if (heapSize >= 0) {
		OSReport("AB ENEMY HEAP types=%d size given by caller=%dKB\n", types, heapSize >> 10);
		return heapSize;
	}
	JKRHeap* current = JKRGetCurrentHeap();
	int freeSize     = current ? (int)current->getFreeSize() : 0;
	int want         = freeSize - ENEMY_HEAP_RESERVE;
	if (want > ENEMY_HEAP_MAX) {
		want = ENEMY_HEAP_MAX;
	}
	if (want < ENEMY_HEAP_MIN) {
		OSReport("AB ENEMY HEAP types=%d free=%dKB too small, keeping the stock VS size %dKB\n", types, freeSize >> 10,
		         ENEMY_HEAP_SIZE_VS >> 10);
		return heapSize;
	}
	want &= ~0x1F;
	OSReport("AB ENEMY HEAP types=%d free=%dKB request=%dKB\n", types, freeSize >> 10, want >> 10);
	return want;
}

void arenaEnemiesAllocated(::Game::GeneralEnemyMgr* mgr)
{
	if (!mgr || !mgr->mHeap || !::Game::gameSystem || !::Game::gameSystem->isVersusMode()) {
		return;
	}
	JKRHeap* heap = mgr->mHeap;
	u32 size      = heap->getSize();
	u32 unused    = heap->getFreeSize();
	OSReport("AB ENEMY HEAP size=%dKB used=%dKB\n", (int)(size >> 10), (int)((size - unused) >> 10));

	if (heap->getHeapType() != 'SLID') {
		return;
	}
	JKRSolidHeap* solid = static_cast<JKRSolidHeap*>(heap);
	if (solid->mSolidTail != solid->mEndAddress) {
		OSReport("AB ENEMY HEAP tail in use, not shrinking\n");
		return;
	}
	solid->adjustSize(); // gives the unused part back to the section heap
	OSReport("AB ENEMY HEAP shrunk to %dKB, section heap free=%dKB\n", (int)(solid->getSize() >> 10),
	         (int)(JKRGetCurrentHeap()->getFreeSize() >> 10));
}

} // namespace ab
