#include "autobattler/game/abArena.h"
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
	ARENA_STAGE = 0, // index in /user/abe/vs/stages.txt
	ARENA_EDIT  = 0, // layout edit used when that stage has a layout file, so the map is the same every boot
	ARENA_SEED  = 1, // the seed of every preset, as in docs/autobattler/selfplay_expected.txt

	// First preset to play; the arena plays from here to the last preset. 0: all of them
	// (otherwise the compare script reports the earlier ones missing).
	ARENA_FIRST_PRESET = 5,

	// 1: puppets are DISPLAYED as 1, 2 and 3 stars in turn (fighter index modulo 3), whatever the preset
	// says, to check the star scaling on a preset that is all 1-star. Visual only: the fight is unchanged.
	ARENA_DEMO_STARS = 1,

	// 1: a text label over every puppet: fighter number, enemy name, side (A/B) and the scale in percent
	// read back from the model matrix the next draw uses.
	ARENA_LABELS = 1,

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
const f32 kStarScale        = 0.15f; // a puppet grows by this much per star above the first
const f32 kModelFill        = 0.85f; // footprint radius as a share of the hex radius: 0.85 x 40 = 34, so about 68 across, the hex width (69)
const f32 kSkelPad          = 1.25f; // the mesh reaches past the outermost joint by about this factor
const f32 kMaxHeightInHex   = 4.0f;  // a puppet stands at most this many hex radii tall (long-legged bosses)
const f32 kModelScaleMin    = 0.03f;
const f32 kModelScaleMax    = 2.0f; // small enemies are scaled up to fill the hex, but not beyond this
const f32 kHitWobble        = 0.12f; // squash-and-stretch amplitude on a hit, relative to the puppet's own scale
const f32 kGroundSearch     = 200.0f; // ground heights further than this from the board centre are ignored
const f32 kCamDistPerHex    = 26.0f;  // camera distance in hex radii
const f32 kCamDistMin       = 300.0f;
const f32 kCamDistMax       = 2000.0f;
const f32 kCamPitch         = 0.96f; // radians above the horizon (55 degrees)
const f32 kCamFov           = 30.0f; // degrees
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
const SizeTune kSizeTune[] = {
	{ ::Game::EnemyTypeID::EnemyID_KingChappy, 200 },    // Emperor Bulblax
	{ ::Game::EnemyTypeID::EnemyID_Damagumo, 220 },      // Beady Long Legs
	{ ::Game::EnemyTypeID::EnemyID_BigFoot, 220 },       // Raging Long Legs
	{ ::Game::EnemyTypeID::EnemyID_Houdai, 190 },        // Man-at-Legs
	{ ::Game::EnemyTypeID::EnemyID_SnakeWhole, 180 },    // Pileated Snagret
	{ ::Game::EnemyTypeID::EnemyID_DangoMushi, 180 },    // Segmented Crawbster
	{ ::Game::EnemyTypeID::EnemyID_SnakeCrow, 150 },     // Burrowing Snagret
	{ ::Game::EnemyTypeID::EnemyID_Hanachirashi, 150 },  // Withering Blowhog
	{ NONE, 100 }
};

// Footprint percent by cost 1..5 for units without an explicit entry.
const short kCostTune[6] = { 100, 80, 95, 110, 130, 150 };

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

void setupPreset()
{
	Combat* c = &sArena.combat;
	selfplaySetup(c, defaultData(), sArena.preset, ARENA_SEED);
	sArena.spawned    = 0;
	sArena.spawnFails = 0;
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		sArena.puppets[i].enemy = nullptr;
	}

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

// World-space text over each puppet, the way the game labels generators and cave items.
void drawLabels(Graphics& gfx)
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
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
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
		if (++sArena.frame >= INTRO_FRAMES) {
			sArena.phase = PHASE_FIGHT;
			OSReport("AB PRESET %d fight\n", sArena.preset);
		}
		break;

	case PHASE_FIGHT:
		stepFight();
		animatePuppets();
		if (sArena.phase == PHASE_FIGHT && sArena.combat.tick == FIGHT_LOG_TICK) {
			logPuppets(INTRO_FRAMES + FIGHT_LOG_TICK);
		}
		break;

	case PHASE_HOLD:
		animatePuppets();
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
		if (ARENA_LABELS && sArena.phase != PHASE_IDLE) {
			drawLabels(gfx);
		}
		if (!JFWSystem::systemFont || sArena.phase == PHASE_IDLE) {
			return;
		}
		gfx.mOrthoGraph.setPort();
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
