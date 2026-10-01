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
#include "JSystem/JFramework/JFWSystem.h"
#include "JSystem/JKernel/JKRHeap.h"
#include "JSystem/JUtility/TColor.h"
#include "Screen/Game2DMgr.h"
#include "SysShape/AnimMgr.h"
#include "SysShape/Animator.h"
#include "Sys/Sphere.h"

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

	// 1: a text label over every puppet: fighter number, enemy name, side (A/B) and scale in percent.
	ARENA_LABELS = 1,

	// 1: scale experiment, ignores the normal sizing. Fighters 0-3 are shrunk to 2% with mScale only,
	// fighters 4-7 with the J3D model's base scale only, fighters 8-11 with both. Whichever group
	// is tiny on screen shows which method really changes the drawn size.
	ARENA_SCALE_TEST = 0,

	// 1: scale sweep. Every puppet's scale is multiplied by 100%, 50%, 25%, 10% in turn (one second each,
	// repeating), every frame, so a model that never changes size on screen ignores mScale.
	ARENA_SCALE_SWEEP = 1,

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
const f32 kModelFill        = 0.3f;  // a puppet's collision radius fills this share of the hex radius
const f32 kModelScaleMin    = 0.04f; // low on purpose: some giants have collision spheres 5x the hex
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
	f32 baseScale;    // the fitted scale, for the sweep (0: not read yet)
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
	e->enableEvent(0, ::Game::EB_Animating | ::Game::EB_LifegaugeVisible | ::Game::EB_DamageAnimEnabled | ::Game::EB_DeathEffectEnabled
	                      | ::Game::EB_BitterImmune);
	e->disableEvent(1, ::Game::EB2_Earthquake | ::Game::EB2_Stunned | ::Game::EB2_Dropping | ::Game::EB2_DroppingMassZero);
	e->mTargetVelocity  = Vector3f(0.0f);
	e->mCurrentVelocity = Vector3f(0.0f);
	e->mTargetCreature  = nullptr;
	e->resetAnimSpeed();
}

// Extra shrink for models whose visible size is far beyond their root collision sphere (long
// legs, long necks, tails). Tune by eye: smaller number, smaller model. Everything else is 1.0.
f32 extraShrink(int enemyId)
{
	switch (enemyId) {
	default: // sizing now uses the LOD radius (the whole model), so no unit needs a correction yet
		return 1.0f;
	}
}

// Scales the model so its collision sphere fits the hex. Returns the scale.
f32 fitToHex(::Game::EnemyBase* e, int stars)
{
	f32 scale = 1.0f;
	if (e->mCollTree && e->mCollTree->mPart) {
		// Pool objects keep the scale of their last use, so measure at scale 1.
		// The root part is a sphere for every enemy (EnemyBase::setParameters reads it the same way).
		CollPart* part = e->mCollTree->mPart;
		part->setScale(1.0f);
		Sys::Sphere sphere;
		part->getSphere(sphere);
		// The LOD radius (parms "mOffCameraRadius") is meant to enclose the whole model; the root
		// collision sphere is often several times smaller than the model (giants: 5x). Size from the larger.
		f32 modelR = e->mCurLodSphere.mRadius;
		if (modelR < sphere.mRadius) {
			modelR = sphere.mRadius;
		}
		if (modelR > 0.0f) {
			scale = clampf(kModelFill * extraShrink((int)e->getEnemyTypeID()) * sArena.board.radius / modelR, kModelScaleMin, 1.0f);
		}
		part->setScale(scale);
		e->mBoundingSphere.mRadius = sphere.mRadius * scale;
		OSReport("AB SCALE enemyId=%d sphereR=%d lodR=%d hexR=%d shrink=%d%% scale=%d%%\n", (int)e->getEnemyTypeID(), (int)sphere.mRadius,
		         (int)e->mCurLodSphere.mRadius, (int)sArena.board.radius, (int)(extraShrink((int)e->getEnemyTypeID()) * 100.0f), (int)(scale * 100.0f));
	}
	// Stars make a puppet bigger; applied after the fit, so a 3-star may be a little larger than its hex.
	scale *= 1.0f + kStarScale * (f32)(stars > 1 ? stars - 1 : 0);
	if (e->mCollTree && e->mCollTree->mPart) {
		e->mCollTree->mPart->setScale(scale);
	}
	e->mScaleModifier = scale;
	e->mScale         = Vector3f(scale);
	return scale;
}

// The leg-walking bosses build their leg joints from unit-length axes, so their legs ignore the
// body's mScale. IKSystemMgr::checkJointScaleOn keeps the legs' scale (the game uses it for the
// scalable BigTreasure); the three bosses never switch it on themselves.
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
	p->baseScale    = 0.0f;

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
	int shownStars = ARENA_DEMO_STARS ? 1 + (fighter % 3) : (int)f->stars;
	f32 scale      = fitToHex(e, shownStars);
	scaleIkLegs(e, enemyId);
	if (ARENA_SCALE_TEST) {
		int group = fighter / 4;
		f32 tiny  = 0.02f;
		f32 sc    = (group == 1) ? 1.0f : tiny; // mScale for groups 0 and 2
		e->mScaleModifier = sc;
		e->mScale         = Vector3f(sc);
		if (e->mCollTree && e->mCollTree->mPart) {
			e->mCollTree->mPart->setScale(sc);
		}
		if (group >= 1 && e->mModel && e->mModel->mJ3dModel) {
			e->mModel->mJ3dModel->setBaseScale(tiny, tiny, tiny);
		}
		OSReport("AB SCALE TEST fighter=%d group=%d mScale=%d%% baseScale=%s\n", fighter, group, (int)(sc * 100.0f), group >= 1 ? "2%" : "100%");
	}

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

	e->updateFaceDir(dir);
	e->setPosition(pos, false);
	e->mMaxHealth = (f32)f->maxHp;
	e->mHealth    = (f32)f->hp;
	playMotion(p, p->anims->idle);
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
			p->enemy->addDamage(0.0f, 0.0f); // the squash-and-stretch hit wobble; health comes from the core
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

// Where each puppet should be (our target) against where the engine has it, and the scale the
// engine holds, to see whether something overwrites the position or the scale. All in whole units.
void logPuppets(int frame)
{
	Combat* c = &sArena.combat;
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (!p->enemy) {
			continue;
		}
		::Game::EnemyBase* e = p->enemy;
		OSReport("AB PUPPET frame=%d fighter=%d enemyId=%d want=%d,%d,%d got=%d,%d,%d scaleXYZ=%d,%d,%d%% modifier=%d%% bound=%d\n", frame, i,
		         p->enemyId, (int)p->x, (int)p->y, (int)p->z, (int)e->mPosition.x, (int)e->mPosition.y, (int)e->mPosition.z,
		         (int)(e->mScale.x * 100.0f), (int)(e->mScale.y * 100.0f), (int)(e->mScale.z * 100.0f), (int)(e->mScaleModifier * 100.0f),
		         (int)e->mBoundingSphere.mRadius);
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
		gfx.perspPrintf(info, pos, "%d %s %c %d%%", i, enemyName(p->enemyId), c->fighters[i].side ? 'B' : 'A', (int)(p->enemy->mScale.x * 100.0f));
	}
}

void sweepScales()
{
	static int sweepFrame = 0;
	static const f32 kSteps[4] = { 1.0f, 0.5f, 0.25f, 0.1f };
	int step = (sweepFrame / TICKS_PER_SECOND) % 4;
	if (sweepFrame % TICKS_PER_SECOND == 0) {
		OSReport("AB SWEEP frame=%d factor=%d%%\n", sweepFrame, (int)(kSteps[step] * 100.0f));
	}
	sweepFrame++;
	Combat* c = &sArena.combat;
	for (int i = 0; i < c->fighterCount && i < MAX_FIGHTERS; i++) {
		Puppet* p = &sArena.puppets[i];
		if (!p->enemy) {
			continue;
		}
		if (p->baseScale <= 0.0f) {
			p->baseScale = p->enemy->mScaleModifier;
		}
		f32 sc                    = p->baseScale * kSteps[step];
		p->enemy->mScaleModifier = sc;
		p->enemy->mScale         = Vector3f(sc);
		if (p->enemy->mCollTree && p->enemy->mCollTree->mPart) {
			p->enemy->mCollTree->mPart->setScale(sc);
		}
	}
}

void animatePuppets()
{
	if (ARENA_SCALE_SWEEP) {
		sweepScales();
	}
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

		Vector3f pos(p->x, p->y, p->z);
		e->updateFaceDir(p->faceDir);
		e->setPosition(pos, false);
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
