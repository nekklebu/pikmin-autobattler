#include "autobattler/ab_core.h"
#include "ab_test.h"

#include <stddef.h>
#include <string.h>

using namespace ab;

// Fixture roster: the tests never read defaultData(). Each star level is the
// 1-star number times the star count, so stat lookups are easy to predict.
enum {
	T_FIGHTER, // melee, attacks every 10 ticks, walks 5 ticks per hex
	T_POST,    // inert punching bag: range 20, never moves, attack 0, huge hp
	T_RANGED,  // range 3, attack 0
	T_STRIKE,
	T_SLAM,
	T_BREATH,
	T_BLAST,
	T_STUN,
	T_HEAL,
	T_SHIELD,
	T_BURN,
	T_LEAP,
	T_COUNT,
};

static UnitType g_types[T_COUNT];
static Data g_data;

static void setType(int i, int range, int hp, int attack, int armor, int attackTicks, int moveTicks, int manaMax,
                    int manaStart, int ability, int radius, int ticks, int power)
{
	UnitType* u = &g_types[i];
	memset(u, 0, sizeof(*u));
	u->name    = "fixture";
	u->enemyId = NONE;
	u->cost    = 1;
	u->range   = (unsigned char)range;
	u->element = ELEM_NONE;
	for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
		u->traits[k] = TRAIT_NONE;
	}
	for (int s = 0; s < MAX_STARS; s++) {
		u->hp[s]           = hp * (s + 1);
		u->attack[s]       = attack * (s + 1);
		u->abilityPower[s] = power * (s + 1);
	}
	u->armor         = (short)armor;
	u->attackTicks   = (short)attackTicks;
	u->moveTicks     = (short)moveTicks;
	u->manaMax       = (short)manaMax;
	u->manaStart     = (short)manaStart;
	u->ability       = (unsigned char)ability;
	u->abilityRadius = (unsigned char)radius;
	u->abilityTicks  = (short)ticks;
}

static void setAttack(int type, int attack)
{
	for (int s = 0; s < MAX_STARS; s++) {
		g_types[type].attack[s] = attack * (s + 1);
	}
}

static void initTypes()
{
	//       idx        range hp     atk armor atkT  mvT mana start ability      rad ticks power
	setType(T_FIGHTER, 1, 1000, 100, 0, 10, 5, 100, 0, ABIL_NONE, 0, 0, 0);
	setType(T_POST, 20, 100000, 0, 0, 10000, 10000, 1000, 0, ABIL_NONE, 0, 0, 0);
	setType(T_RANGED, 3, 1000, 0, 0, 1000, 5, 100, 0, ABIL_NONE, 0, 0, 0);
	// Casters attack for nothing and start with full mana, so they cast on tick 0.
	setType(T_STRIKE, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_STRIKE, 0, 0, 250);
	setType(T_SLAM, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_SLAM, 1, 0, 250);
	setType(T_BREATH, 3, 1000, 0, 0, 1000, 5, 50, 50, ABIL_BREATH, 3, 0, 250);
	setType(T_BLAST, 3, 1000, 0, 0, 1000, 5, 50, 50, ABIL_BLAST, 1, 0, 250);
	setType(T_STUN, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_STUN, 0, 5, 250);
	setType(T_HEAL, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_HEAL, 0, 0, 300);
	setType(T_SHIELD, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_SHIELD, 1, 10, 200);
	setType(T_BURN, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_BURN, 0, 10, 100);
	setType(T_LEAP, 1, 1000, 0, 0, 1000, 5, 50, 50, ABIL_LEAP, 5, 0, 250);

	g_data.units     = g_types;
	g_data.unitCount = T_COUNT;
	g_data.traits    = 0;
	g_data.traitCount = 0;
}

enum {
	LOG_MAX = 16384,
	ANY     = -100,
};

static Event g_log[LOG_MAX];
static int g_logCount = 0;

static void stepLogged(Combat* c)
{
	combatStep(c);
	for (int k = 0; k < c->eventCount && g_logCount < LOG_MAX; k++) {
		g_log[g_logCount++] = c->events[k];
	}
}

static void stepN(Combat* c, int n)
{
	g_logCount = 0;
	for (int i = 0; i < n; i++) {
		stepLogged(c);
	}
}

// Index in the log of the nth event matching kind, a and b (ANY matches all), or -1.
static int findEv(int kind, int a, int b, int nth)
{
	for (int k = 0; k < g_logCount; k++) {
		const Event* e = &g_log[k];
		if (e->kind == kind && (a == ANY || e->a == a) && (b == ANY || e->b == b)) {
			if (nth-- == 0) {
				return k;
			}
		}
	}
	return -1;
}

static int countEv(int kind, int a, int b)
{
	int n = 0;
	while (findEv(kind, a, b, n) >= 0) {
		n++;
	}
	return n;
}

static int hx(int col, int row) { return hexIndex(col, row); }

static int put(Combat* c, int side, int type, int stars, int col, int row)
{
	return combatAdd(c, side, type, stars, hx(col, row));
}

// Keeps a fighter from attacking (and so from gaining mana) for the whole test.
static void mute(Combat* c, int i) { c->fighters[i].attackCd = 30000; }

static void fresh(Combat* c)
{
	initTypes();
	combatInit(c, &g_data, 1);
}

// ---------------------------------------------------------------------------

static void testAdd()
{
	Combat c;
	fresh(&c);
	CHECK_EQ(c.winner, NONE);
	CHECK_EQ(c.fighterCount, 0);
	CHECK_EQ(c.tick, 0);

	g_types[T_FIGHTER].armor        = 7;
	g_types[T_FIGHTER].manaStart    = 20;
	g_types[T_FIGHTER].manaMax      = 90;
	g_types[T_FIGHTER].attackTicks  = 13;
	g_types[T_FIGHTER].moveTicks    = 11;
	g_types[T_FIGHTER].abilityPower[1] = 77;
	int a = put(&c, 0, T_FIGHTER, 2, 3, 2);
	CHECK_EQ(a, 0);
	const Fighter* f = &c.fighters[a];
	CHECK_EQ(f->type, T_FIGHTER);
	CHECK_EQ(f->stars, 2);
	CHECK_EQ(f->side, 0);
	CHECK_EQ(f->alive, 1);
	CHECK_EQ(f->hex, hx(3, 2));
	CHECK_EQ(f->target, NONE);
	CHECK_EQ(f->hp, 2000);
	CHECK_EQ(f->maxHp, 2000);
	CHECK_EQ(f->attack, 200);
	CHECK_EQ(f->abilityPower, 77);
	CHECK_EQ(f->armor, 7);
	CHECK_EQ(f->attackTicks, 13);
	CHECK_EQ(f->moveTicks, 11);
	CHECK_EQ(f->manaMax, 90);
	CHECK_EQ(f->mana, 20);
	CHECK_EQ(f->shield, 0);
	CHECK_EQ(f->attackCd, 0);
	CHECK_EQ(f->moveCd, 0);
	CHECK_EQ(f->stunTicks, 0);
	CHECK_EQ(f->burnTicks, 0);
	CHECK_EQ(f->lifestealPct, 0);
	for (int e = 0; e < ELEM_COUNT; e++) {
		CHECK_EQ(f->resist[e], 0);
	}

	int b = put(&c, 1, T_POST, 3, 0, 7);
	CHECK_EQ(b, 1);
	CHECK_EQ(c.fighters[b].hp, 300000);
	CHECK_EQ(c.fighters[b].side, 1);

	// Rejected adds leave the combat untouched.
	CHECK_EQ(put(&c, 0, T_FIGHTER, 1, 3, 2), NONE); // hex taken
	CHECK_EQ(put(&c, 1, T_FIGHTER, 1, 3, 2), NONE); // taken, other side
	CHECK_EQ(combatAdd(&c, 0, T_FIGHTER, 1, NONE), NONE);
	CHECK_EQ(combatAdd(&c, 0, T_FIGHTER, 1, HEXES), NONE);
	CHECK_EQ(combatAdd(&c, 0, T_COUNT, 1, hx(0, 0)), NONE);
	CHECK_EQ(combatAdd(&c, 0, NONE, 1, hx(0, 0)), NONE);
	CHECK_EQ(combatAdd(&c, 0, T_FIGHTER, 0, hx(0, 0)), NONE);
	CHECK_EQ(combatAdd(&c, 0, T_FIGHTER, MAX_STARS + 1, hx(0, 0)), NONE);
	CHECK_EQ(combatAdd(&c, 2, T_FIGHTER, 1, hx(0, 0)), NONE);
	CHECK_EQ(c.fighterCount, 2);

	// The board is full at MAX_FIGHTERS.
	fresh(&c);
	int placed = 0;
	for (int h = 0; h < HEXES && placed < MAX_FIGHTERS; h++) {
		CHECK_EQ(combatAdd(&c, h < HEXES / 2 ? 0 : 1, T_POST, 1, h), placed);
		placed++;
	}
	CHECK_EQ(c.fighterCount, MAX_FIGHTERS);
	CHECK_EQ(combatAdd(&c, 0, T_POST, 1, HEXES - 1), NONE);
	CHECK_EQ(c.fighterCount, MAX_FIGHTERS);
}

static void testInitIsClean()
{
	Combat c;
	memset(&c, 0xAB, sizeof(c));
	initTypes();
	combatInit(&c, &g_data, 5);
	CHECK(c.data == &g_data);
	CHECK_EQ(c.fighterCount, 0);
	CHECK_EQ(c.eventCount, 0);
	CHECK_EQ(c.tick, 0);
	CHECK_EQ(c.winner, NONE);
	CHECK(c.rng.state != 0);

	Combat d;
	memset(&d, 0x55, sizeof(d));
	combatInit(&d, &g_data, 5);
	CHECK(memcmp(&c, &d, sizeof(c)) == 0); // byte for byte, padding included
}

static void testTargeting()
{
	Combat c;
	fresh(&c);

	// Nearest enemy, ties to the lowest index: (5,0) and (1,0) are both 2 from (3,0),
	// (0,0) is 3 away. (5,0) is added first and so wins.
	int a  = put(&c, 0, T_RANGED, 1, 3, 0);
	int e1 = put(&c, 1, T_POST, 1, 5, 0);
	int e2 = put(&c, 1, T_POST, 1, 1, 0);
	int e3 = put(&c, 1, T_POST, 1, 0, 0);
	CHECK_EQ(hexDistance(c.fighters[a].hex, c.fighters[e1].hex), 2);
	CHECK_EQ(hexDistance(c.fighters[a].hex, c.fighters[e2].hex), 2);
	combatStep(&c);
	CHECK_EQ(c.fighters[a].target, e1);
	// Posts target the nearest enemy too, and their only enemy is a.
	CHECK_EQ(c.fighters[e1].target, a);
	CHECK_EQ(c.fighters[e3].target, a);

	// A nearer enemy does not steal the target while it is alive and in range.
	fresh(&c);
	a  = put(&c, 0, T_RANGED, 1, 0, 0);
	e1 = put(&c, 1, T_POST, 1, 3, 0);
	e2 = put(&c, 1, T_POST, 1, 5, 0);
	combatStep(&c);
	CHECK_EQ(c.fighters[a].target, e1);
	c.fighters[e2].hex = (signed char)hx(1, 0);
	combatStep(&c);
	CHECK_EQ(c.fighters[a].target, e1);

	// Out of range: the nearest enemy is taken.
	c.fighters[e1].hex = (signed char)hx(6, 0);
	combatStep(&c);
	CHECK_EQ(c.fighters[a].target, e2);

	// A dead target is dropped.
	c.fighters[a].target = (signed char)e1;
	c.fighters[e1].hex   = (signed char)hx(2, 0); // in range again, but dead
	c.fighters[e1].alive = 0;
	combatStep(&c);
	CHECK_EQ(c.fighters[a].target, e2);

	// An allied fighter is never a target, and with no enemy there is none.
	fresh(&c);
	a = put(&c, 0, T_RANGED, 1, 0, 0);
	put(&c, 0, T_POST, 1, 1, 0);
	put(&c, 1, T_POST, 1, 6, 7);
	combatStep(&c);
	CHECK_EQ(c.fighters[a].target, 2);
}

static void testMoveTiming()
{
	Combat c;
	fresh(&c);
	int m = put(&c, 0, T_FIGHTER, 1, 0, 0);
	int p = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 40);

	// 3 hexes to close, 5 ticks each: moves on ticks 0, 5 and 10, first attack on 15.
	CHECK_EQ(countEv(EV_MOVE, m, ANY), 3);
	for (int k = 0; k < 3; k++) {
		int i = findEv(EV_MOVE, m, ANY, k);
		CHECK(i >= 0);
		if (i >= 0) {
			CHECK_EQ(g_log[i].tick, 5 * k);
			CHECK_EQ(g_log[i].value, 5);
			CHECK_EQ(hexDistance(g_log[i].hexFrom, g_log[i].hexTo), 1);
			if (k == 0) {
				CHECK_EQ(g_log[i].hexFrom, hx(0, 0));
			}
		}
	}
	int first = findEv(EV_ATTACK, m, p, 0);
	CHECK(first >= 0);
	if (first >= 0) {
		CHECK_EQ(g_log[first].tick, 15);
	}
	CHECK_EQ(hexDistance(c.fighters[m].hex, c.fighters[p].hex), 1);
	// The move is booked at once: the fighter holds its new hex right away.
	CHECK_EQ(g_log[findEv(EV_MOVE, m, ANY, 0)].hexTo, g_log[findEv(EV_MOVE, m, ANY, 1)].hexFrom);
	// A post never moves.
	CHECK_EQ(countEv(EV_MOVE, p, ANY), 0);
	CHECK_EQ(c.fighters[p].hex, hx(4, 0));
}

static void testMoveAroundBlockers()
{
	Combat c;
	fresh(&c);
	g_types[T_FIGHTER].moveTicks = 1;

	// Allies fill row 3 except (6,3); the enemy is behind the wall.
	int m = put(&c, 0, T_FIGHTER, 1, 0, 0);
	unsigned char wall[HEXES] = { 0 };
	for (int col = 0; col < 6; col++) {
		put(&c, 0, T_POST, 1, col, 3);
		wall[hx(col, 3)] = 1;
	}
	int t = put(&c, 1, T_POST, 1, 0, 7);
	stepN(&c, 200);

	int moves = countEv(EV_MOVE, m, ANY);
	CHECK(moves > 8);
	bool through = false;
	for (int k = 0; k < moves; k++) {
		const Event* e = &g_log[findEv(EV_MOVE, m, ANY, k)];
		CHECK(!wall[e->hexTo]);
		if (e->hexTo == hx(6, 3)) {
			through = true;
		}
	}
	CHECK(through);
	CHECK(countEv(EV_ATTACK, m, t) > 0);
	CHECK_EQ(hexDistance(c.fighters[m].hex, c.fighters[t].hex), 1);

	// Two fighters never share a hex.
	for (int i = 0; i < c.fighterCount; i++) {
		for (int j = i + 1; j < c.fighterCount; j++) {
			CHECK(c.fighters[i].hex != c.fighters[j].hex);
		}
	}
}

static void testUnreachableTarget()
{
	Combat c;
	fresh(&c);
	g_types[T_FIGHTER].moveTicks = 1;

	// The nearest enemy is walled off, a farther one is reachable: go for that one.
	int m = put(&c, 0, T_FIGHTER, 1, 0, 2);
	for (int col = 0; col < BOARD_COLS; col++) {
		put(&c, 0, T_POST, 1, col, 3);
	}
	int t1 = put(&c, 1, T_POST, 1, 0, 4);
	int t2 = put(&c, 1, T_POST, 1, 6, 0);
	stepN(&c, 100);
	CHECK(countEv(EV_MOVE, m, ANY) > 0);
	CHECK(countEv(EV_ATTACK, m, t2) > 0);
	CHECK_EQ(countEv(EV_ATTACK, m, t1), 0);

	// Nothing reachable at all: the fighter stays put and the fight draws.
	fresh(&c);
	g_types[T_FIGHTER].moveTicks = 1;
	m = put(&c, 0, T_FIGHTER, 1, 0, 2);
	for (int col = 0; col < BOARD_COLS; col++) {
		put(&c, 0, T_POST, 1, col, 3);
	}
	put(&c, 1, T_POST, 1, 0, 4);
	stepN(&c, 60);
	CHECK_EQ(countEv(EV_MOVE, m, ANY), 0);
	CHECK_EQ(c.fighters[m].hex, hx(0, 2));
}

static void testAttackTiming()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	int d = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 35);

	// Attack at 0, 10, 20, 30.
	CHECK_EQ(countEv(EV_ATTACK, a, d), 4);
	for (int k = 0; k < 4; k++) {
		int i = findEv(EV_ATTACK, a, d, k);
		if (i >= 0) {
			CHECK_EQ(g_log[i].tick, 10 * k);
			CHECK_EQ(g_log[i].hexFrom, hx(3, 0));
			CHECK_EQ(g_log[i].hexTo, hx(4, 0));
		}
	}
	CHECK_EQ(c.fighters[d].hp, 100000 - 400);
	CHECK_EQ(c.fighters[a].damageDealt, 400);
	CHECK_EQ(c.fighters[d].damageTaken, 400);
	CHECK_EQ(c.fighters[a].attackCd, 6); // attacked on tick 30 (cd 10), then ticks 31-34 counted down

	// Faster attacker: attackTicks 1 attacks every tick.
	fresh(&c);
	g_types[T_FIGHTER].attackTicks = 1;
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 6);
	CHECK_EQ(countEv(EV_ATTACK, a, d), 6);

	// Ticks stamp each event, in order.
	for (int k = 1; k < g_logCount; k++) {
		CHECK(g_log[k].tick >= g_log[k - 1].tick);
	}
}

// One hit of `attack` on a target with the given armor and resist: the damage it took.
static int hitFor(int attack, int attackerElem, int armor, int resistElem, int resist)
{
	Combat c;
	fresh(&c);
	g_types[T_FIGHTER].element = (unsigned char)attackerElem;
	int a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	int d = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].attack           = attack;
	c.fighters[d].armor            = (short)armor;
	c.fighters[d].resist[resistElem] = (short)resist;
	stepN(&c, 1);
	int i = findEv(EV_DAMAGE, a, d, 0);
	if (i < 0) {
		return -1;
	}
	CHECK_EQ(c.fighters[d].hp, 100000 - g_log[i].value);
	CHECK_EQ(g_log[i].element, attackerElem);
	return g_log[i].value;
}

static void testDamageMath()
{
	CHECK_EQ(hitFor(100, ELEM_NONE, 0, ELEM_NONE, 0), 100);
	CHECK_EQ(hitFor(100, ELEM_NONE, 100, ELEM_NONE, 0), 50);
	CHECK_EQ(hitFor(100, ELEM_NONE, 50, ELEM_NONE, 0), 66); // 100 * 100 / 150, rounded down
	CHECK_EQ(hitFor(100, ELEM_NONE, 300, ELEM_NONE, 0), 25);
	CHECK_EQ(hitFor(123, ELEM_NONE, 20, ELEM_NONE, 0), 102); // 12300 / 120
	// Resist applies to the attacker's element only.
	CHECK_EQ(hitFor(100, ELEM_FIRE, 0, ELEM_FIRE, 50), 50);
	CHECK_EQ(hitFor(100, ELEM_FIRE, 0, ELEM_WATER, 50), 100);
	CHECK_EQ(hitFor(100, ELEM_POISON, 0, ELEM_POISON, 10), 90);
	// Resist is capped at 80.
	CHECK_EQ(hitFor(100, ELEM_FIRE, 0, ELEM_FIRE, 80), 20);
	CHECK_EQ(hitFor(100, ELEM_FIRE, 0, ELEM_FIRE, 95), 20);
	// Armor first, then resist, each rounding down.
	CHECK_EQ(hitFor(100, ELEM_FIRE, 100, ELEM_FIRE, 50), 25);
	CHECK_EQ(hitFor(99, ELEM_FIRE, 100, ELEM_FIRE, 50), 24); // 99*100/200 = 49, 49*50/100 = 24
	// A hit always does at least 1.
	CHECK_EQ(hitFor(1, ELEM_NONE, 1000, ELEM_NONE, 0), 1);
	CHECK_EQ(hitFor(1, ELEM_FIRE, 0, ELEM_FIRE, 80), 1);
	// Zero attack does no damage at all.
	CHECK_EQ(hitFor(0, ELEM_NONE, 0, ELEM_NONE, 0), -1);
}

static void testShieldAbsorbs()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 80);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	int d = put(&c, 1, T_POST, 1, 4, 0);

	// Shield smaller than the hit: it soaks what it can, hp takes the rest.
	c.fighters[d].shield      = 50;
	c.fighters[d].shieldTicks = 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[d].shield, 0);
	CHECK_EQ(c.fighters[d].hp, 100000 - 30);
	CHECK_EQ(g_log[findEv(EV_DAMAGE, a, d, 0)].value, 80);
	CHECK_EQ(c.fighters[d].damageTaken, 80);

	// Shield bigger than the hit: hp is untouched.
	fresh(&c);
	setAttack(T_FIGHTER, 80);
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[d].shield      = 200;
	c.fighters[d].shieldTicks = 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[d].shield, 120);
	CHECK_EQ(c.fighters[d].hp, 100000);
	CHECK_EQ(g_log[findEv(EV_DAMAGE, a, d, 0)].value, 80);

	// A shield expires when its ticks reach 0.
	fresh(&c);
	setAttack(T_FIGHTER, 0);
	put(&c, 0, T_POST, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[d].shield      = 99;
	c.fighters[d].shieldTicks = 3;
	stepN(&c, 2);
	CHECK_EQ(c.fighters[d].shield, 99);
	CHECK_EQ(c.fighters[d].shieldTicks, 1);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[d].shield, 0);
	CHECK_EQ(c.fighters[d].shieldTicks, 0);
}

static void testMana()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	int d = put(&c, 1, T_POST, 1, 4, 0);
	mute(&c, d);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].mana, 10); // +10 for attacking
	CHECK_EQ(c.fighters[d].mana, 5);  // +5 for being hit
	stepN(&c, 20);
	CHECK_EQ(c.fighters[a].mana, 30); // attacks on ticks 0, 10, 20

	// Both gains stop at manaMax.
	fresh(&c);
	g_types[T_FIGHTER].manaMax = 25;
	g_types[T_POST].manaMax    = 7;
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	mute(&c, d);
	stepN(&c, 21);
	CHECK_EQ(c.fighters[a].mana, 25);
	CHECK_EQ(c.fighters[d].mana, 7);

	// A unit with an ability casts once its mana is full, and mana drops to 0.
	fresh(&c);
	g_types[T_STRIKE].manaStart   = 30;
	g_types[T_STRIKE].attack[0]   = 1;
	g_types[T_STRIKE].attackTicks = 10;
	a = put(&c, 0, T_STRIKE, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 21);
	// Attacks on ticks 0 and 10 bring mana from 30 to 50, so tick 11 casts. The cast takes
	// the place of that tick's attack only; the cooldown runs out on tick 20 as usual.
	CHECK_EQ(countEv(EV_ATTACK, a, d), 3);
	int cast = findEv(EV_CAST, a, d, 0);
	CHECK(cast >= 0);
	if (cast >= 0) {
		CHECK_EQ(g_log[cast].tick, 11);
		CHECK_EQ(g_log[cast].value, ABIL_STRIKE);
	}
	CHECK_EQ(c.fighters[a].mana, 10); // emptied on tick 11, then +10 for the attack on tick 20
	CHECK_EQ(countEv(EV_CAST, a, ANY), 1);

	// No ability: a full mana bar does nothing.
	fresh(&c);
	g_types[T_FIGHTER].manaMax = 10;
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 30);
	CHECK_EQ(countEv(EV_CAST, ANY, ANY), 0);

	// An ability with manaMax 0 never casts.
	fresh(&c);
	g_types[T_STRIKE].manaMax   = 0;
	g_types[T_STRIKE].manaStart = 0;
	put(&c, 0, T_STRIKE, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 30);
	CHECK_EQ(countEv(EV_CAST, ANY, ANY), 0);
}

// ---------------------------------------------------------------------------
// Abilities. Every caster has full mana and casts on tick 0.

static void testStrike()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_STRIKE, 1, 3, 0);
	int p = put(&c, 1, T_POST, 1, 4, 0);
	mute(&c, p);
	stepN(&c, 1);

	int cast = findEv(EV_CAST, a, p, 0);
	int dmg  = findEv(EV_DAMAGE, a, p, 0);
	CHECK(cast >= 0 && dmg >= 0);
	CHECK(cast < dmg); // cast first, then its damage
	CHECK_EQ(g_log[cast].value, ABIL_STRIKE);
	CHECK_EQ(g_log[cast].hexFrom, hx(3, 0));
	CHECK_EQ(g_log[cast].hexTo, hx(4, 0));
	CHECK_EQ(g_log[dmg].value, 250);
	CHECK_EQ(c.fighters[p].hp, 100000 - 250);
	CHECK_EQ(c.fighters[a].mana, 0);
	CHECK_EQ(c.fighters[p].mana, 5);
	// Casting takes the turn: no basic attack on the same tick.
	CHECK_EQ(countEv(EV_ATTACK, a, ANY), 0);

	// Ability power follows the star level; armor applies to it.
	fresh(&c);
	a = put(&c, 0, T_STRIKE, 3, 3, 0);
	p = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[p].armor = 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[p].hp, 100000 - 750 / 2);

	// Not in range yet: the caster walks and keeps its mana.
	fresh(&c);
	a = put(&c, 0, T_STRIKE, 1, 0, 0);
	p = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 1);
	CHECK_EQ(countEv(EV_CAST, ANY, ANY), 0);
	CHECK_EQ(countEv(EV_MOVE, a, ANY), 1);
	CHECK_EQ(c.fighters[a].mana, 50);
	stepN(&c, 30);
	CHECK(countEv(EV_CAST, a, p) >= 1);
}

static void testSlam()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_SLAM, 1, 3, 3);
	int nb[6];
	int n = hexNeighbors(hx(3, 3), nb);
	CHECK_EQ(n, 6);
	int e1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	int e2 = combatAdd(&c, 1, T_POST, 1, nb[3]);
	int al = combatAdd(&c, 0, T_POST, 1, nb[4]);
	int far = put(&c, 1, T_POST, 1, 3, 5);
	CHECK_EQ(hexDistance(hx(3, 3), hx(3, 5)), 2);
	stepN(&c, 1);

	CHECK_EQ(countEv(EV_CAST, a, ANY), 1);
	CHECK_EQ(g_log[findEv(EV_CAST, a, ANY, 0)].value, ABIL_SLAM);
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e2].hp, 100000 - 250);
	CHECK_EQ(c.fighters[al].hp, 100000); // allies are safe
	CHECK_EQ(c.fighters[far].hp, 100000); // outside the radius
	CHECK_EQ(countEv(EV_DAMAGE, a, ANY), 2);
	CHECK_EQ(c.fighters[a].mana, 0);

	// With nobody in reach it waits (mana stays full) and the caster walks.
	fresh(&c);
	a = put(&c, 0, T_SLAM, 1, 0, 0);
	put(&c, 1, T_POST, 1, 5, 0);
	stepN(&c, 1);
	CHECK_EQ(countEv(EV_CAST, ANY, ANY), 0);
	CHECK_EQ(c.fighters[a].mana, 50);
	CHECK_EQ(countEv(EV_MOVE, a, ANY), 1);
}

static void testBreath()
{
	Combat c;
	fresh(&c);
	// From (0,0) toward (2,0): the line is (1,0), (2,0), (3,0).
	int a  = put(&c, 0, T_BREATH, 1, 0, 0);
	int e1 = put(&c, 1, T_POST, 1, 2, 0);
	int e2 = put(&c, 1, T_POST, 1, 3, 0);
	int e3 = put(&c, 1, T_POST, 1, 4, 0); // past the line
	int e4 = put(&c, 1, T_POST, 1, 2, 1); // beside the line
	int al = put(&c, 0, T_POST, 1, 1, 0); // an ally on the line is spared
	stepN(&c, 1);

	int cast = findEv(EV_CAST, a, e1, 0);
	CHECK(cast >= 0);
	if (cast >= 0) {
		CHECK_EQ(g_log[cast].value, ABIL_BREATH);
		CHECK_EQ(g_log[cast].hexTo, hx(3, 0)); // where the line ends
	}
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e2].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e3].hp, 100000);
	CHECK_EQ(c.fighters[e4].hp, 100000);
	CHECK_EQ(c.fighters[al].hp, 100000);
	CHECK_EQ(countEv(EV_DAMAGE, a, ANY), 2);

	// A straight line down a row reaches exactly `radius` hexes.
	fresh(&c);
	g_types[T_BREATH].range = 6;
	a  = put(&c, 0, T_BREATH, 1, 0, 0);
	e1 = put(&c, 1, T_POST, 1, 3, 0);
	e2 = put(&c, 1, T_POST, 1, 4, 0);
	e3 = put(&c, 1, T_POST, 1, 5, 0);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250); // (3,0) is the third hex of the line
	CHECK_EQ(c.fighters[e2].hp, 100000);
	CHECK_EQ(c.fighters[e3].hp, 100000);
}

static void testBlast()
{
	Combat c;
	fresh(&c);
	int a  = put(&c, 0, T_BLAST, 1, 0, 0);
	int e1 = put(&c, 1, T_POST, 1, 2, 0); // the target (nearest)
	int e2 = put(&c, 1, T_POST, 1, 3, 0); // next to it
	int e3 = put(&c, 1, T_POST, 1, 2, 1); // next to it
	int e4 = put(&c, 1, T_POST, 1, 4, 0); // two away
	CHECK_EQ(hexDistance(hx(2, 0), hx(3, 0)), 1);
	CHECK_EQ(hexDistance(hx(2, 0), hx(2, 1)), 1);
	CHECK_EQ(hexDistance(hx(2, 0), hx(4, 0)), 2);
	stepN(&c, 1);

	CHECK(findEv(EV_CAST, a, e1, 0) >= 0);
	CHECK_EQ(g_log[findEv(EV_CAST, a, e1, 0)].value, ABIL_BLAST);
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e2].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e3].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e4].hp, 100000);
	CHECK_EQ(countEv(EV_DAMAGE, a, ANY), 3);
}

static void testStun()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_STUN, 1, 3, 0);
	int v = put(&c, 1, T_FIGHTER, 1, 4, 0);
	stepN(&c, 1);

	CHECK_EQ(c.fighters[v].hp, 1000 - 250);
	int st = findEv(EV_STUN, a, v, 0);
	CHECK(st >= 0);
	if (st >= 0) {
		CHECK_EQ(g_log[st].value, 5);
		CHECK_EQ(g_log[st].b, v);
	}
	CHECK_EQ(c.fighters[v].stunTicks, 4); // one tick already counted off on tick 0
	CHECK_EQ(countEv(EV_ATTACK, v, ANY), 0);
	stepN(&c, 10);
	// Stunned for ticks 0-4, first attack on tick 5.
	int first = findEv(EV_ATTACK, v, a, 0);
	CHECK(first >= 0);
	if (first >= 0) {
		CHECK_EQ(g_log[first].tick, 5);
	}
	CHECK_EQ(c.fighters[v].stunTicks, 0);

	// A stunned fighter does not move either, and a bigger stun is not shortened.
	fresh(&c);
	int m = put(&c, 0, T_FIGHTER, 1, 0, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[m].stunTicks = 8;
	stepN(&c, 8);
	CHECK_EQ(countEv(EV_MOVE, m, ANY), 0);
	stepN(&c, 1);
	CHECK_EQ(countEv(EV_MOVE, m, ANY), 1);
	CHECK_EQ(g_log[findEv(EV_MOVE, m, ANY, 0)].tick, 8);

	fresh(&c);
	a = put(&c, 0, T_STUN, 1, 3, 0);
	v = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[v].stunTicks = 50;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[v].stunTicks, 49);

	// Attack cooldown keeps counting while stunned.
	fresh(&c);
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].attackCd   = 3;
	c.fighters[a].stunTicks = 10;
	stepN(&c, 11);
	int first2 = findEv(EV_ATTACK, a, ANY, 0);
	CHECK(first2 >= 0);
	if (first2 >= 0) {
		CHECK_EQ(g_log[first2].tick, 10); // cooldown ran out long ago, the stun was the only delay
	}
}

static void testHeal()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_HEAL, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].hp = c.fighters[a].maxHp - 500;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hp, 800); // 500 + the heal's 300
	int h = findEv(EV_HEAL, a, a, 0);
	CHECK(h >= 0);
	if (h >= 0) {
		CHECK_EQ(g_log[h].value, 300);
	}
	CHECK_EQ(c.fighters[a].mana, 0);

	// Healing stops at max hp and only the hp actually restored is reported.
	fresh(&c);
	a = put(&c, 0, T_HEAL, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].hp = c.fighters[a].maxHp - 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hp, c.fighters[a].maxHp);
	CHECK_EQ(g_log[findEv(EV_HEAL, a, a, 0)].value, 100);
	CHECK_EQ(countEv(EV_CAST, a, ANY), 1);

	// At full hp the spell is cast and nothing is reported healed.
	fresh(&c);
	a = put(&c, 0, T_HEAL, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 1);
	CHECK_EQ(countEv(EV_CAST, a, ANY), 1);
	CHECK_EQ(countEv(EV_HEAL, ANY, ANY), 0);
}

static void testShieldAbility()
{
	Combat c;
	fresh(&c);
	int a    = put(&c, 0, T_SHIELD, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int near = combatAdd(&c, 0, T_POST, 1, nb[1]);
	int far  = put(&c, 0, T_POST, 1, 3, 5);
	int foe  = combatAdd(&c, 1, T_POST, 1, nb[2]);
	stepN(&c, 1);

	CHECK_EQ(c.fighters[a].shield, 200);
	CHECK_EQ(c.fighters[near].shield, 200);
	CHECK_EQ(c.fighters[far].shield, 0);
	CHECK_EQ(c.fighters[foe].shield, 0);
	CHECK_EQ(c.fighters[a].shieldTicks, 10);
	CHECK_EQ(c.fighters[a].mana, 0);
	CHECK_EQ(countEv(EV_HEAL, a, a), 1);
	CHECK_EQ(countEv(EV_HEAL, a, near), 1);
	CHECK_EQ(g_log[findEv(EV_HEAL, a, near, 0)].value, 200);
	CHECK_EQ(countEv(EV_HEAL, a, far), 0);
	CHECK_EQ(g_log[findEv(EV_CAST, a, ANY, 0)].value, ABIL_SHIELD);

	// Cast on tick 0 with 10 ticks: it is gone when tick 10 has been stepped.
	stepN(&c, 9);
	CHECK_EQ(c.fighters[a].shield, 200);
	CHECK_EQ(c.fighters[a].shieldTicks, 1);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].shield, 0);
	CHECK_EQ(c.fighters[a].shieldTicks, 0);

	// A bigger shield already up is not replaced by a smaller one.
	fresh(&c);
	a = put(&c, 0, T_SHIELD, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].shield      = 900;
	c.fighters[a].shieldTicks = 50;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].shield, 900);
	CHECK_EQ(c.fighters[a].shieldTicks, 49); // kept, and already one tick older
}

static void testBurn()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_BURN, 1, 3, 0);
	int p = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[p].armor = 100; // burn ignores armor
	stepN(&c, 1);

	CHECK_EQ(g_log[findEv(EV_CAST, a, p, 0)].value, ABIL_BURN);
	// The post acts after the caster, so the first burn tick lands on tick 0.
	CHECK_EQ(c.fighters[p].burnTicks, 9);
	CHECK_EQ(c.fighters[p].burnPerTick, 10);
	CHECK_EQ(c.fighters[p].hp, 100000 - 10);
	int d = findEv(EV_DAMAGE, NONE, p, 0);
	CHECK(d >= 0);
	if (d >= 0) {
		CHECK_EQ(g_log[d].value, 10);
		CHECK_EQ(g_log[d].element, ELEM_FIRE);
	}
	stepN(&c, 20);
	CHECK_EQ(c.fighters[p].hp, 100000 - 100); // 100 over 10 ticks, then it stops
	CHECK_EQ(c.fighters[p].burnTicks, 0);
	CHECK_EQ(c.fighters[p].burnPerTick, 0);

	// Fire resist thins burn; burn gives the victim no mana and the source no credit.
	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 0);
	p = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[p].resist[ELEM_FIRE] = 50;
	mute(&c, p);
	stepN(&c, 40);
	CHECK_EQ(c.fighters[p].hp, 100000 - 50);
	CHECK_EQ(c.fighters[a].damageDealt, 0);
	CHECK_EQ(c.fighters[p].mana, 0);

	// Burn can kill, and a dead fighter stops burning.
	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 0);
	p = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[p].hp = 15;
	stepN(&c, 3);
	CHECK_EQ(c.fighters[p].alive, 0);
	CHECK_EQ(c.fighters[p].hp, 0);
	CHECK_EQ(countEv(EV_DIE, p, ANY), 1);
	CHECK_EQ(c.winner, 0);

	// A burn burns at least 1 a tick, and a weaker burn does not replace a stronger one.
	fresh(&c);
	g_types[T_BURN].abilityPower[0] = 3;
	a = put(&c, 0, T_BURN, 1, 3, 0);
	p = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[p].burnPerTick, 1);

	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 0);
	p = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[p].burnTicks   = 10;
	c.fighters[p].burnPerTick = 40;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[p].burnPerTick, 40);
	CHECK_EQ(c.fighters[p].burnTicks, 9);
}

static void testLeap()
{
	Combat c;
	fresh(&c);
	// Enemies at distance 1, 4 and 6; the radius is 5, so the one at 4 is the farthest in reach.
	int a  = put(&c, 0, T_LEAP, 1, 0, 0);
	int e1 = put(&c, 1, T_POST, 1, 1, 0);
	int e2 = put(&c, 1, T_POST, 1, 4, 0);
	int e3 = put(&c, 1, T_POST, 1, 6, 0);
	CHECK_EQ(hexDistance(hx(0, 0), hx(6, 0)), 6);
	stepN(&c, 1);

	int cast = findEv(EV_CAST, a, e2, 0);
	CHECK(cast >= 0);
	if (cast >= 0) {
		CHECK_EQ(g_log[cast].value, ABIL_LEAP);
		CHECK_EQ(g_log[cast].hexFrom, hx(0, 0));
		CHECK_EQ(g_log[cast].hexTo, hx(3, 0)); // the free neighbour of (4,0) closest to the caster
	}
	CHECK_EQ(c.fighters[a].hex, hx(3, 0));
	CHECK_EQ(c.fighters[a].target, e2);
	CHECK_EQ(c.fighters[a].mana, 0);
	CHECK_EQ(c.fighters[e2].hp, 100000 - 250);
	CHECK_EQ(c.fighters[e1].hp, 100000);
	CHECK_EQ(c.fighters[e3].hp, 100000);
	CHECK_EQ(countEv(EV_MOVE, a, ANY), 0); // a leap is a cast, not a walk
	CHECK_EQ(countEv(EV_ATTACK, a, ANY), 0);

	// The landing hex must be free: with an ally on (3,0) the caster lands on (3,1).
	fresh(&c);
	a = put(&c, 0, T_LEAP, 1, 0, 0);
	put(&c, 1, T_POST, 1, 1, 0);
	e2 = put(&c, 1, T_POST, 1, 4, 0);
	put(&c, 0, T_POST, 1, 3, 0);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hex, hx(3, 1));
	CHECK_EQ(c.fighters[a].target, e2);

	// Nobody within the radius: no cast, mana stays full, the caster walks.
	fresh(&c);
	a = put(&c, 0, T_LEAP, 1, 0, 0);
	put(&c, 1, T_POST, 1, 6, 0);
	stepN(&c, 1);
	CHECK_EQ(countEv(EV_CAST, ANY, ANY), 0);
	CHECK_EQ(c.fighters[a].mana, 50);
	CHECK_EQ(countEv(EV_MOVE, a, ANY), 1);

	// A leap may land where the caster already stands: a hex next to the enemy it is on.
	fresh(&c);
	a = put(&c, 0, T_LEAP, 1, 3, 0);
	e1 = put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hex, hx(3, 0));
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(countEv(EV_CAST, a, e1), 1);
}

static void testLifesteal()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 200);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	int d = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].lifestealPct = 50;
	c.fighters[a].hp           = 500;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hp, 600);
	int h = findEv(EV_HEAL, a, a, 0);
	CHECK(h >= 0);
	if (h >= 0) {
		CHECK_EQ(g_log[h].value, 100);
	}
	int dmg = findEv(EV_DAMAGE, a, d, 0);
	CHECK(dmg >= 0 && h > dmg);

	// Lifesteal is capped at max hp and reports only what was restored.
	fresh(&c);
	setAttack(T_FIGHTER, 200);
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[a].lifestealPct = 100;
	c.fighters[a].hp           = c.fighters[a].maxHp - 30;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hp, c.fighters[a].maxHp);
	CHECK_EQ(g_log[findEv(EV_HEAL, a, a, 0)].value, 30);

	// Lifesteal works on ability damage too, and is worked out from the damage after armor.
	fresh(&c);
	a = put(&c, 0, T_STRIKE, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[d].armor        = 100;
	c.fighters[a].lifestealPct = 40;
	c.fighters[a].hp           = 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hp, 100 + 125 * 40 / 100);

	// Lifesteal from the last hit still counts when it kills the target.
	fresh(&c);
	setAttack(T_FIGHTER, 200);
	a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	d = put(&c, 1, T_POST, 1, 4, 0);
	c.fighters[d].hp           = 50;
	c.fighters[a].lifestealPct = 100;
	c.fighters[a].hp           = 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[a].hp, 150); // overkill is not counted
}

// ---------------------------------------------------------------------------
// Endings

static void testWinKill()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 1000);
	g_types[T_POST].hp[0]     = 500;
	int a = put(&c, 0, T_FIGHTER, 2, 3, 0);
	int p = put(&c, 1, T_POST, 1, 4, 0);
	CHECK_EQ(c.fighters[a].attack, 2000);
	stepN(&c, 1);

	CHECK_EQ(c.winner, 0);
	CHECK_EQ(c.tick, 1);
	CHECK_EQ(c.fighters[p].alive, 0);
	CHECK_EQ(c.fighters[p].hp, 0);
	CHECK_EQ(c.eventCount, 4);
	// In order: attack, damage, die, end (the damage counts hp actually lost).
	CHECK_EQ(c.events[0].kind, EV_ATTACK);
	CHECK_EQ(c.events[1].kind, EV_DAMAGE);
	CHECK_EQ(c.events[1].value, 500);
	CHECK_EQ(c.events[2].kind, EV_DIE);
	CHECK_EQ(c.events[2].a, p);
	CHECK_EQ(c.events[3].kind, EV_END);
	CHECK_EQ(c.events[3].value, 0);
	CHECK_EQ(c.events[3].tick, 0);
	int stars = -1;
	CHECK_EQ(combatSurvivors(&c, 0, &stars), 1);
	CHECK_EQ(stars, 2);
	CHECK_EQ(combatSurvivors(&c, 1, &stars), 0);
	CHECK_EQ(stars, 0);
	CHECK_EQ(combatSurvivors(&c, 0, 0), 1);

	// A finished fight stays finished: stepping does nothing and emits nothing.
	combatStep(&c);
	CHECK_EQ(c.eventCount, 0);
	CHECK_EQ(c.tick, 1);
	CHECK_EQ(c.winner, 0);

	// Side 1 can win too, and combatRun reports the winner.
	fresh(&c);
	setAttack(T_FIGHTER, 1000);
	g_types[T_POST].hp[0]     = 500;
	int q = put(&c, 0, T_POST, 1, 3, 0);
	int b = put(&c, 1, T_FIGHTER, 1, 4, 0);
	CHECK_EQ(combatRun(&c), 1);
	CHECK_EQ(c.winner, 1);
	CHECK_EQ(c.fighters[q].alive, 0);
	CHECK_EQ(c.fighters[b].alive, 1);
	CHECK_EQ(c.events[c.eventCount - 1].kind, EV_END);
	CHECK_EQ(c.events[c.eventCount - 1].value, 1);
	CHECK_EQ(combatRun(&c), 1); // already over

	// A fighter killed early in the tick does not act later in it.
	fresh(&c);
	setAttack(T_FIGHTER, 1000);
	g_types[T_FIGHTER].hp[0]  = 500;
	put(&c, 0, T_FIGHTER, 1, 3, 0);
	int y = put(&c, 1, T_FIGHTER, 1, 4, 0);
	stepN(&c, 1);
	CHECK_EQ(c.fighters[y].alive, 0);
	CHECK_EQ(countEv(EV_ATTACK, y, ANY), 0);
	CHECK_EQ(c.winner, 0);
}

static void testWinWithFightersLeft()
{
	// The fight goes on while both sides have someone; it ends on the tick the last one falls.
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 400);
	g_types[T_FIGHTER].hp[0]  = 1000;
	put(&c, 0, T_FIGHTER, 2, 3, 0); // hp 2000, attack 800
	put(&c, 0, T_POST, 1, 2, 0);
	put(&c, 1, T_FIGHTER, 1, 4, 0);
	put(&c, 1, T_POST, 1, 5, 0);
	combatRun(&c);
	CHECK(c.winner == 0 || c.winner == 1 || c.winner == 2);
	CHECK(c.tick > 1);
	CHECK(c.tick <= COMBAT_TICK_LIMIT);
}

static void testDrawBothDie()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 0);
	int b = put(&c, 1, T_FIGHTER, 1, 4, 0);
	c.fighters[a].hp = 1;
	c.fighters[b].hp = 1;
	c.fighters[a].burnTicks = 1;
	c.fighters[a].burnPerTick = 5;
	c.fighters[b].burnTicks = 1;
	c.fighters[b].burnPerTick = 5;
	stepN(&c, 1);
	CHECK_EQ(c.winner, 2);
	CHECK_EQ(c.tick, 1);
	CHECK_EQ(countEv(EV_DIE, ANY, ANY), 2);
	CHECK_EQ(g_log[g_logCount - 1].kind, EV_END);
	CHECK_EQ(g_log[g_logCount - 1].value, 2);

	// Fighters that hit each other in the same tick: the first one to act wins the race.
	fresh(&c);
	setAttack(T_FIGHTER, 5000);
	put(&c, 0, T_FIGHTER, 1, 3, 0);
	put(&c, 1, T_FIGHTER, 1, 4, 0);
	CHECK_EQ(combatRun(&c), 0);

	// No fighters on either side: a draw at once. One side empty: the other wins.
	fresh(&c);
	stepN(&c, 1);
	CHECK_EQ(c.winner, 2);
	CHECK_EQ(g_log[g_logCount - 1].kind, EV_END);

	fresh(&c);
	put(&c, 1, T_POST, 1, 3, 3);
	CHECK_EQ(combatRun(&c), 1);
	CHECK_EQ(c.tick, 1);
	fresh(&c);
	put(&c, 0, T_POST, 1, 3, 3);
	CHECK_EQ(combatRun(&c), 0);
}

static void testTickLimit()
{
	Combat c;
	fresh(&c);
	put(&c, 0, T_POST, 1, 3, 3);
	put(&c, 1, T_POST, 1, 3, 4);
	CHECK_EQ(combatRun(&c), 2);
	CHECK_EQ(c.winner, 2);
	CHECK_EQ(c.tick, COMBAT_TICK_LIMIT);
	CHECK_EQ(c.eventCount, 1); // only the last tick's events are kept
	CHECK_EQ(c.events[0].kind, EV_END);
	CHECK_EQ(c.events[0].value, 2);
	CHECK_EQ(c.events[0].tick, COMBAT_TICK_LIMIT - 1);
	CHECK_EQ(combatSurvivors(&c, 0, 0), 1);
	CHECK_EQ(combatSurvivors(&c, 1, 0), 1);

	// One tick before the limit, nobody has won: still running.
	fresh(&c);
	put(&c, 0, T_POST, 1, 3, 3);
	put(&c, 1, T_POST, 1, 3, 4);
	for (int i = 0; i < COMBAT_TICK_LIMIT - 1; i++) {
		combatStep(&c);
	}
	CHECK_EQ(c.winner, NONE);
	CHECK_EQ(c.tick, COMBAT_TICK_LIMIT - 1);
	combatStep(&c);
	CHECK_EQ(c.winner, 2);

	// A kill on the very last tick is a win, not a draw.
	fresh(&c);
	setAttack(T_FIGHTER, 1000);
	g_types[T_POST].hp[0]     = 500;
	put(&c, 0, T_FIGHTER, 1, 3, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	c.tick = COMBAT_TICK_LIMIT - 1;
	combatStep(&c);
	CHECK_EQ(c.winner, 0);
	CHECK_EQ(c.tick, COMBAT_TICK_LIMIT);
}

static void testEventsPerTick()
{
	Combat c;
	fresh(&c);
	put(&c, 0, T_POST, 1, 3, 3);
	put(&c, 1, T_POST, 1, 3, 4);
	combatStep(&c);
	CHECK_EQ(c.eventCount, 2); // both posts throw a zero-damage attack on tick 0
	CHECK_EQ(c.events[0].kind, EV_ATTACK);
	CHECK_EQ(c.events[0].a, 0);
	CHECK_EQ(c.events[0].b, 1);
	CHECK_EQ(c.events[1].a, 1);
	CHECK_EQ(c.events[1].b, 0);
	combatStep(&c);
	CHECK_EQ(c.eventCount, 0); // the events are this tick's only
	CHECK_EQ(c.tick, 2);

	// Events carry the tick that made them.
	fresh(&c);
	put(&c, 0, T_FIGHTER, 1, 0, 0);
	put(&c, 1, T_POST, 1, 4, 0);
	stepN(&c, 6);
	int mv = findEv(EV_MOVE, 0, ANY, 1);
	CHECK(mv >= 0);
	if (mv >= 0) {
		CHECK_EQ(g_log[mv].tick, 5);
	}

	// Six slams on a crowd make more events than fit: the extras are dropped, EV_END is kept.
	fresh(&c);
	g_types[T_SLAM].abilityPower[0] = 100;
	g_types[T_SLAM].abilityRadius   = 12;
	g_types[T_POST].hp[0]           = 550;
	for (int s = 0; s < 6; s++) {
		put(&c, 0, T_SLAM, 1, s, 0);
	}
	for (int col = 0; col < 7; col++) {
		put(&c, 1, T_POST, 1, col, 7);
		put(&c, 1, T_POST, 1, col, 6);
	}
	for (int col = 0; col < 4; col++) {
		put(&c, 1, T_POST, 1, col, 5);
	}
	combatStep(&c);
	CHECK_EQ(c.eventCount, MAX_EVENTS);
	CHECK_EQ(c.winner, 0);
	CHECK_EQ(c.events[c.eventCount - 1].kind, EV_END);
	CHECK_EQ(combatSurvivors(&c, 1, 0), 0);
}

// ---------------------------------------------------------------------------
// Determinism and invariants

static void buildMixed(Combat* c, unsigned int seed)
{
	combatInit(c, &g_data, seed);
	// Side 0
	put(c, 0, T_FIGHTER, 2, 3, 3);
	put(c, 0, T_FIGHTER, 1, 2, 3);
	put(c, 0, T_STRIKE, 1, 4, 3);
	put(c, 0, T_SLAM, 1, 3, 2);
	put(c, 0, T_BREATH, 2, 2, 1);
	put(c, 0, T_HEAL, 1, 4, 1);
	put(c, 0, T_SHIELD, 1, 3, 1);
	// Side 1 (combat board, turned around)
	put(c, 1, T_FIGHTER, 3, 3, 4);
	put(c, 1, T_BLAST, 1, 2, 5);
	put(c, 1, T_STUN, 1, 4, 4);
	put(c, 1, T_BURN, 2, 3, 6);
	put(c, 1, T_LEAP, 1, 5, 6);
	put(c, 1, T_RANGED, 1, 1, 7);
	for (int i = 0; i < c->fighterCount; i++) {
		// Give everyone a real attack so fights resolve.
		c->fighters[i].attack = c->fighters[i].attack > 0 ? c->fighters[i].attack : 60;
		c->fighters[i].attackTicks = c->fighters[i].attackTicks < 40 ? c->fighters[i].attackTicks : 40;
	}
}

static void checkInvariants(const Combat* c)
{
	for (int i = 0; i < c->fighterCount; i++) {
		const Fighter* f = &c->fighters[i];
		CHECK(f->hp >= 0 && f->hp <= f->maxHp);
		CHECK_EQ(f->alive != 0, f->hp > 0);
		CHECK(f->mana >= 0 && f->mana <= f->manaMax);
		CHECK(f->shield >= 0);
		CHECK(f->stunTicks >= 0 && f->moveCd >= 0 && f->attackCd >= 0 && f->burnTicks >= 0);
		CHECK(f->hex >= 0 && f->hex < HEXES);
		CHECK(f->damageDealt >= 0 && f->damageTaken >= 0);
		if (f->alive) {
			for (int j = i + 1; j < c->fighterCount; j++) {
				CHECK(!c->fighters[j].alive || c->fighters[j].hex != f->hex);
			}
		}
	}
}

static void testDeterminism()
{
	initTypes();
	Combat a, b;
	buildMixed(&a, 99);
	buildMixed(&b, 99);
	CHECK(memcmp(&a, &b, sizeof(a)) == 0);

	int ticks = 0;
	while (a.winner == NONE && b.winner == NONE) {
		combatStep(&a);
		combatStep(&b);
		ticks++;
		CHECK_EQ(a.eventCount, b.eventCount);
		CHECK(memcmp(a.events, b.events, sizeof(Event) * a.eventCount) == 0);
		CHECK(memcmp(a.fighters, b.fighters, sizeof(Fighter) * a.fighterCount) == 0);
		checkInvariants(&a);
		for (int k = 0; k < a.eventCount; k++) {
			CHECK_EQ(a.events[k].tick, a.tick - 1);
		}
		if (ticks > COMBAT_TICK_LIMIT + 5) {
			break;
		}
	}
	CHECK_EQ(a.winner, b.winner);
	CHECK(a.winner != NONE);
	CHECK_EQ(a.tick, b.tick);
	CHECK(memcmp(&a, &b, sizeof(a)) == 0);

	// combatRun gives the same ending as stepping by hand.
	Combat r;
	buildMixed(&r, 99);
	CHECK_EQ(combatRun(&r), a.winner);
	CHECK_EQ(r.tick, a.tick);
	CHECK(memcmp(r.fighters, a.fighters, sizeof(Fighter) * a.fighterCount) == 0);

	// The fight is lively: damage was traded and casts happened.
	int dealt = 0;
	for (int i = 0; i < r.fighterCount; i++) {
		dealt += r.fighters[i].damageDealt;
	}
	CHECK(dealt > 0);

	// The same board built in another order ends the same way only if the order matches;
	// what must hold is that every seed replays itself.
	for (unsigned int seed = 1; seed <= 5; seed++) {
		Combat x, y;
		buildMixed(&x, seed);
		buildMixed(&y, seed);
		CHECK_EQ(combatRun(&x), combatRun(&y));
		CHECK(memcmp(&x, &y, sizeof(x)) == 0);
	}
}

static void testSurvivorsAndStats()
{
	Combat c;
	fresh(&c);
	put(&c, 0, T_POST, 3, 0, 0);
	put(&c, 0, T_POST, 1, 1, 0);
	put(&c, 0, T_POST, 2, 2, 0);
	put(&c, 1, T_POST, 2, 0, 7);
	int stars = 0;
	CHECK_EQ(combatSurvivors(&c, 0, &stars), 3);
	CHECK_EQ(stars, 6);
	c.fighters[1].alive = 0;
	CHECK_EQ(combatSurvivors(&c, 0, &stars), 2);
	CHECK_EQ(stars, 5);
	CHECK_EQ(combatSurvivors(&c, 1, &stars), 1);
	CHECK_EQ(stars, 2);
}

// ---------------------------------------------------------------------------
// Family mechanics (Fighter::fx). The traits module fills them from TraitDef; here
// the fixtures set them by hand so each hook is checked alone.

static int tickOf(int logIndex) { return logIndex >= 0 ? g_log[logIndex].tick : -1; }

static void testDevour()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	int v2 = combatAdd(&c, 1, T_POST, 1, nb[1]);
	int v3 = combatAdd(&c, 1, T_POST, 1, nb[2]);
	int v4 = combatAdd(&c, 1, T_POST, 1, nb[3]);
	c.fighters[v1].hp = 50;
	c.fighters[v2].hp = 50;
	c.fighters[v3].hp = 50;
	c.fighters[a].hp  = 500;
	c.fighters[a].fx.devourHealPct = 20; // of max hp (1000)
	c.fighters[a].fx.devourAtkPct  = 10;
	c.fighters[a].fx.devourCap     = 2;

	stepN(&c, 1); // the first kill
	CHECK(!c.fighters[v1].alive);
	CHECK_EQ(c.fighters[a].hp, 700);
	CHECK_EQ(c.fighters[a].attack, 110);
	CHECK_EQ(c.fighters[a].fx.devourStacks, 1);
	int proc = findEv(EV_PROC, a, v1, 0);
	CHECK(proc >= 0 && g_log[proc].value == PROC_DEVOUR);
	CHECK(findEv(EV_DIE, v1, ANY, 0) < proc); // the heal follows the death

	stepN(&c, 10); // the second kill, at tick 10, with the new attack
	CHECK(!c.fighters[v2].alive);
	CHECK_EQ(c.fighters[a].hp, 900);
	CHECK_EQ(c.fighters[a].attack, 121);
	CHECK_EQ(c.fighters[a].fx.devourStacks, 2);

	stepN(&c, 10); // the third kill: the stacks are capped, the heal is not, and overheal is dropped
	CHECK(!c.fighters[v3].alive);
	CHECK_EQ(c.fighters[a].hp, 1000);
	CHECK_EQ(c.fighters[a].attack, 121);
	CHECK_EQ(c.fighters[a].fx.devourStacks, 2);
	CHECK_EQ(g_log[findEv(EV_HEAL, a, a, 0)].value, 100);

	stepN(&c, 10); // a hit that does not kill gives nothing
	CHECK(c.fighters[v4].alive);
	CHECK_EQ(c.fighters[a].fx.devourStacks, 2);

	// Only the killer eats.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a     = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int b = put(&c, 0, T_FIGHTER, 1, 2, 3);
	hexNeighbors(hx(3, 3), nb);
	int v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[v].hp               = 50;
	c.fighters[b].fx.devourHealPct = 50;
	c.fighters[b].fx.devourCap     = 3;
	c.fighters[b].hp               = 100;
	c.fighters[a].fx.devourHealPct = 50;
	c.fighters[a].fx.devourCap     = 3;
	c.fighters[a].hp               = 100;
	mute(&c, b);
	stepN(&c, 1);
	CHECK(!c.fighters[v].alive);
	CHECK_EQ(c.fighters[a].hp, 600);
	CHECK_EQ(c.fighters[b].hp, 100);

	// A burn kill has no killer, so nobody eats.
	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[a].fx.devourHealPct = 50;
	c.fighters[a].fx.devourCap     = 3;
	c.fighters[a].hp               = 100;
	c.fighters[v].hp               = 30;
	stepN(&c, 6);
	CHECK(!c.fighters[v].alive);
	CHECK_EQ(c.fighters[a].hp, 100);
}

static void testRage()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v = combatAdd(&c, 1, T_RANGED, 1, nb[0]); // attack 0, attackTicks 1000
	c.fighters[v].fx.rageBelowPct  = 50;
	c.fighters[v].fx.rageHastePct  = 50;
	c.fighters[v].fx.rageResistPct = 50;

	stepN(&c, 51); // hits at ticks 0, 10, ..., 50: hp 1000 -> 400 (500 is not below half)
	CHECK_EQ(c.fighters[v].hp, 400);
	CHECK_EQ(c.fighters[v].fx.raging, 1);
	CHECK_EQ(c.fighters[v].attackTicks, 500);
	CHECK_EQ(countEv(EV_PROC, v, ANY), 1);
	CHECK_EQ(g_log[findEv(EV_PROC, v, ANY, 0)].value, PROC_RAGE);
	stepN(&c, 10); // the next hit is cut in half
	CHECK_EQ(c.fighters[v].hp, 350);
	CHECK_EQ(countEv(EV_PROC, v, ANY), 0); // it only triggers once
	CHECK(a >= 0);

	// Healing back over the line does not end it.
	c.fighters[v].hp = 900;
	stepN(&c, 10);
	CHECK_EQ(c.fighters[v].fx.raging, 1);
	CHECK_EQ(c.fighters[v].hp, 850);

	// Burn can trigger it.
	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[v].fx.rageBelowPct = 50;
	c.fighters[v].fx.rageHastePct = 80;
	c.fighters[v].hp              = 50050;
	stepN(&c, 20); // burn 10 a tick
	CHECK_EQ(c.fighters[v].fx.raging, 1);
	CHECK_EQ(c.fighters[v].attackTicks, 2000);
	CHECK(a >= 0);
}

static void testVolatile()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v = combatAdd(&c, 1, T_FIGHTER, 1, nb[0]);
	// Neighbours of the victim: one enemy of it (hit), one friend (spared), one far away (spared).
	int vn[6];
	hexNeighbors(c.fighters[v].hex, vn);
	int victimNb = NONE;
	int friendNb = NONE;
	for (int k = 0; k < 6; k++) {
		if (vn[k] == c.fighters[a].hex) {
			continue;
		}
		if (victimNb == NONE) {
			victimNb = vn[k];
		} else if (friendNb == NONE) {
			friendNb = vn[k];
		}
	}
	int near    = combatAdd(&c, 0, T_POST, 1, victimNb);
	int friend_ = combatAdd(&c, 1, T_POST, 1, friendNb);
	int far     = put(&c, 0, T_POST, 1, 3, 0);
	CHECK(hexDistance(c.fighters[v].hex, c.fighters[far].hex) >= 3);
	c.fighters[v].hp                = 50;
	c.fighters[v].fx.volatilePct    = 200; // 200% of its attack of 100
	c.fighters[v].fx.volatileRadius = 1;
	c.fighters[near].armor          = 100; // armor applies to the blast: 200 -> 100
	stepN(&c, 1);

	CHECK(!c.fighters[v].alive);
	int ex = findEv(EV_EXPLODE, v, ANY, 0);
	CHECK(ex >= 0);
	if (ex >= 0) {
		CHECK_EQ(g_log[ex].value, 200);
		CHECK_EQ(g_log[ex].hexFrom, c.fighters[v].hex);
		CHECK(findEv(EV_DIE, v, ANY, 0) < ex); // dies, then explodes
	}
	CHECK_EQ(c.fighters[near].hp, 100000 - 100);
	CHECK_EQ(c.fighters[a].hp, 1000 - 200);   // the attacker stands next to it
	CHECK_EQ(c.fighters[friend_].hp, 100000); // its own side is spared
	CHECK_EQ(c.fighters[far].hp, 100000);     // out of radius
	CHECK_EQ(countEv(EV_EXPLODE, ANY, ANY), 1);

	// The explosion element is the unit's own.
	fresh(&c);
	g_types[T_FIGHTER].element = ELEM_FIRE;
	a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v = combatAdd(&c, 1, T_FIGHTER, 1, nb[0]);
	c.fighters[v].hp                = 50;
	c.fighters[v].fx.volatilePct    = 100;
	c.fighters[v].fx.volatileRadius = 1;
	c.fighters[a].resist[ELEM_FIRE] = 50;
	stepN(&c, 1);
	CHECK_EQ(g_log[findEv(EV_EXPLODE, v, ANY, 0)].element, ELEM_FIRE);
	CHECK_EQ(c.fighters[a].hp, 1000 - 50);
	g_types[T_FIGHTER].element = ELEM_NONE;

	// A line of volatile fighters of alternating sides: each death sets off the next, but the
	// nesting stops after MAX_CHAIN explosions, so the fight never loops.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int f[7];
	for (int i = 0; i < 7; i++) {
		f[i] = put(&c, i % 2, T_FIGHTER, 1, i, 3);
		c.fighters[f[i]].hp                = 50;
		c.fighters[f[i]].fx.volatilePct    = 200;
		c.fighters[f[i]].fx.volatileRadius = 1;
	}
	mute(&c, f[5]); // the survivors would kill each other later in the same tick
	mute(&c, f[6]);
	stepN(&c, 1);
	// f0 kills f1; f1's blast kills f0 and f2; f2's kills f3; f3's kills f4, which is the fourth
	// nested blast and does not go off, so f5 lives. f0's blast has nobody left to hit.
	for (int i = 0; i <= 4; i++) {
		CHECK(!c.fighters[f[i]].alive);
	}
	CHECK(c.fighters[f[5]].alive);
	CHECK(c.fighters[f[6]].alive);
	CHECK_EQ(countEv(EV_EXPLODE, ANY, ANY), 4);
	CHECK(findEv(EV_EXPLODE, f[4], ANY, 0) < 0);
	CHECK_EQ(c.chainDepth, 0);

	// A burn death explodes too.
	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v = combatAdd(&c, 1, T_FIGHTER, 1, nb[0]);
	c.fighters[v].hp                = 15;
	c.fighters[v].fx.volatilePct    = 100;
	c.fighters[v].fx.volatileRadius = 1;
	stepN(&c, 3);
	CHECK(!c.fighters[v].alive);
	CHECK_EQ(countEv(EV_EXPLODE, v, ANY), 1);
	CHECK(a >= 0);
}

static void testShell()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[v].fx.shellHits = 3;
	mute(&c, v); // its own (empty) attacks would give it mana

	stepN(&c, 21); // hits at ticks 0, 10 and 20: all eaten
	CHECK_EQ(c.fighters[v].hp, 100000);
	CHECK_EQ(c.fighters[v].fx.shellHits, 0);
	CHECK_EQ(c.fighters[v].damageTaken, 0);
	CHECK_EQ(countEv(EV_PROC, a, v), 3);
	CHECK_EQ(g_log[findEv(EV_PROC, a, v, 0)].value, PROC_SHELL);
	CHECK_EQ(countEv(EV_DAMAGE, a, v), 0);
	CHECK_EQ(countEv(EV_ATTACK, a, v), 3);
	CHECK_EQ(c.fighters[v].mana, 0); // a swallowed hit gives the target no mana

	stepN(&c, 10); // the fourth hit lands
	CHECK_EQ(c.fighters[v].hp, 100000 - 100);
	CHECK_EQ(countEv(EV_PROC, a, v), 0);

	// An ability hit eats one too, and every unit in the slam has its own shell.
	fresh(&c);
	a = put(&c, 0, T_SLAM, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	int e1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	int e2 = combatAdd(&c, 1, T_POST, 1, nb[1]);
	c.fighters[e1].fx.shellHits = 1;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[e1].hp, 100000);
	CHECK_EQ(c.fighters[e1].fx.shellHits, 0);
	CHECK_EQ(c.fighters[e2].hp, 100000 - 250);

	// Burn passes through a shell without using it.
	fresh(&c);
	a = put(&c, 0, T_BURN, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[v].fx.shellHits = 2;
	stepN(&c, 6);
	CHECK(c.fighters[v].hp < 100000);
	CHECK_EQ(c.fighters[v].fx.shellHits, 2);
}

static void testAmbush()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	int v2 = combatAdd(&c, 1, T_POST, 1, nb[1]);
	c.fighters[a].fx.executePct = 20;
	c.fighters[v1].hp = 20150; // after one hit 20050: not under 20%
	c.fighters[v2].hp = 25000;
	stepN(&c, 1);
	CHECK(c.fighters[v1].alive);
	CHECK_EQ(c.fighters[v1].hp, 20050);
	stepN(&c, 10); // 19950 is under 20% of 100000: executed
	CHECK(!c.fighters[v1].alive);
	int ex = findEv(EV_PROC, a, v1, 0);
	CHECK(ex >= 0 && g_log[ex].value == PROC_EXECUTE);
	CHECK(findEv(EV_DIE, v1, ANY, 0) > ex);
	CHECK(c.fighters[v2].alive); // another enemy above the line is untouched
	CHECK_EQ(c.fighters[a].damageDealt, 100 + 100 + 19950);

	// Executes work on ability hits, and a shield in the way keeps the hp above the line.
	fresh(&c);
	a = put(&c, 0, T_STRIKE, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[a].fx.executePct = 50;
	c.fighters[v1].hp           = 50200;
	stepN(&c, 1);
	CHECK(!c.fighters[v1].alive);

	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[a].fx.executePct = 50;
	c.fighters[v1].hp           = 50200;
	c.fighters[v1].shield       = 500;
	c.fighters[v1].shieldTicks  = 100;
	stepN(&c, 1);
	CHECK(c.fighters[v1].alive);
	CHECK_EQ(c.fighters[v1].hp, 50200);

	// The first attack gets its bonus once.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[a].fx.firstHitPct = 50;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[v1].hp, 100000 - 150);
	CHECK_EQ(c.fighters[a].fx.firstHitPct, 0);
	int amb = findEv(EV_PROC, a, v1, 0);
	CHECK(amb >= 0 && g_log[amb].value == PROC_AMBUSH);
	CHECK_EQ(tickOf(amb), 0);
	stepN(&c, 10);
	CHECK_EQ(c.fighters[v1].hp, 100000 - 150 - 100);
	CHECK_EQ(countEv(EV_PROC, a, ANY), 0);
}

static void testPinch()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[v].armor         = 20;
	c.fighters[a].fx.pinchArmor = 3;
	c.fighters[a].fx.pinchCap   = 10;

	stepN(&c, 1);
	CHECK_EQ(g_log[findEv(EV_DAMAGE, a, v, 0)].value, 100 * 100 / 120); // the strip comes after the hit
	CHECK_EQ(c.fighters[v].armor, 17);
	stepN(&c, 10);
	CHECK_EQ(g_log[findEv(EV_DAMAGE, a, v, 0)].value, 100 * 100 / 117);
	CHECK_EQ(c.fighters[v].armor, 14);
	stepN(&c, 10);
	CHECK_EQ(c.fighters[v].armor, 11);
	stepN(&c, 10); // the cap: only 1 more can go
	CHECK_EQ(c.fighters[v].armor, 10);
	CHECK_EQ(c.fighters[v].fx.armorStripped, 10);
	stepN(&c, 30);
	CHECK_EQ(c.fighters[v].armor, 10); // and it stays there
	CHECK_EQ(countEv(EV_PROC, a, v), 0);

	// Armor never goes below zero.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[v].armor         = 2;
	c.fighters[a].fx.pinchArmor = 3;
	c.fighters[a].fx.pinchCap   = 10;
	stepN(&c, 21);
	CHECK_EQ(c.fighters[v].armor, 0);
	CHECK_EQ(c.fighters[v].fx.armorStripped, 2);

	// Each target has its own cap, and abilities pinch too.
	fresh(&c);
	a = put(&c, 0, T_SLAM, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	int e1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	int e2 = combatAdd(&c, 1, T_POST, 1, nb[1]);
	c.fighters[e1].armor        = 10;
	c.fighters[e2].armor        = 10;
	c.fighters[a].fx.pinchArmor = 4;
	c.fighters[a].fx.pinchCap   = 6;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[e1].armor, 6);
	CHECK_EQ(c.fighters[e2].armor, 6);
}

static void testStomp()
{
	Combat c;
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	int a    = put(&c, 0, T_FIGHTER, 1, 3, 2);
	int t    = put(&c, 1, T_POST, 1, 3, 3);
	int v    = put(&c, 1, T_POST, 1, 4, 3);    // next to the target, not to the attacker
	int ally = put(&c, 0, T_POST, 1, 2, 3);    // next to both
	int far  = put(&c, 1, T_POST, 1, 5, 5);
	CHECK_EQ(hexDistance(hx(3, 2), hx(3, 3)), 1);
	CHECK_EQ(hexDistance(hx(3, 3), hx(4, 3)), 1);
	CHECK(hexDistance(hx(3, 2), hx(4, 3)) > 1);
	c.fighters[a].fx.stompPct  = 50;
	c.fighters[a].fx.stompPush = 1;
	int tHex = c.fighters[t].hex;
	int vHex = c.fighters[v].hex;
	stepN(&c, 1);

	CHECK_EQ(c.fighters[t].hp, 100000 - 100);
	CHECK_EQ(c.fighters[v].hp, 100000 - 50);
	CHECK_EQ(c.fighters[ally].hp, 100000);
	CHECK_EQ(c.fighters[far].hp, 100000);
	int st = findEv(EV_PROC, a, t, 0);
	CHECK(st >= 0 && g_log[st].value == PROC_STOMP);
	// Pushed one hex directly away from the attacker, each onto a free hex.
	CHECK(c.fighters[t].hex != tHex);
	CHECK_EQ(hexDistance(c.fighters[t].hex, tHex), 1);
	CHECK_EQ(hexDistance(c.fighters[a].hex, c.fighters[t].hex), 2);
	CHECK(c.fighters[v].hex != vHex);
	CHECK_EQ(hexDistance(c.fighters[a].hex, c.fighters[v].hex), hexDistance(c.fighters[a].hex, vHex) + 1);
	CHECK(c.fighters[ally].hex == hx(2, 3));
	CHECK(c.fighters[t].moveCd > 0);
	int mv = findEv(EV_MOVE, t, ANY, 0);
	CHECK(mv >= 0 && g_log[mv].hexFrom == tHex && g_log[mv].hexTo == c.fighters[t].hex);
	CHECK(countEv(EV_MOVE, v, ANY) == 1);
	for (int i = 0; i < c.fighterCount; i++) {
		for (int j = i + 1; j < c.fighterCount; j++) {
			CHECK(c.fighters[i].hex != c.fighters[j].hex);
		}
	}

	// No push when pushing is off: the splash alone.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 2);
	t = put(&c, 1, T_POST, 1, 3, 3);
	v = put(&c, 1, T_POST, 1, 4, 3);
	c.fighters[a].fx.stompPct = 50;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[v].hp, 100000 - 50);
	CHECK_EQ(c.fighters[t].hex, hx(3, 3));
	CHECK_EQ(c.fighters[v].hex, hx(4, 3));
	CHECK_EQ(countEv(EV_MOVE, ANY, ANY), 0);

	// No free hex farther away: the target stays (the edge of the board and a neighbour box it in).
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 6);
	t = put(&c, 1, T_POST, 1, 3, 7);
	put(&c, 1, T_POST, 1, 4, 7); // fills the only hex along the edge that is farther away
	c.fighters[a].fx.stompPct  = 50;
	c.fighters[a].fx.stompPush = 1;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[t].hp, 100000 - 100);
	CHECK_EQ(c.fighters[t].hex, hx(3, 7));
	CHECK_EQ(c.fighters[t].moveCd, 0);

	// A kill still splashes (the struck hex is remembered) and a dead target is not pushed.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 2);
	t = put(&c, 1, T_POST, 1, 3, 3);
	v = put(&c, 1, T_POST, 1, 4, 3);
	c.fighters[t].hp           = 10;
	c.fighters[a].fx.stompPct  = 50;
	c.fighters[a].fx.stompPush = 1;
	stepN(&c, 1);
	CHECK(!c.fighters[t].alive);
	CHECK_EQ(c.fighters[v].hp, 100000 - 50);
	CHECK_EQ(countEv(EV_MOVE, t, ANY), 0);
}

static void testBreathStatus()
{
	Combat c;
	fresh(&c);
	// From (0,0) toward (2,0) the breath of radius 3 runs (1,0), (2,0), (3,0); the bonus carries
	// it straight on, two hexes past the target to (4,0).
	int a  = put(&c, 0, T_BREATH, 1, 0, 0);
	int e1 = put(&c, 1, T_POST, 1, 2, 0);
	int e2 = put(&c, 1, T_POST, 1, 4, 0); // only the bonus radius reaches it
	int e3 = put(&c, 1, T_POST, 1, 5, 0); // past the end
	int e4 = put(&c, 1, T_POST, 1, 6, 0);
	int al = put(&c, 0, T_POST, 1, 1, 0);
	c.fighters[a].fx.castRadius      = 2;
	c.fighters[a].fx.castBurnPct     = 40;
	c.fighters[a].fx.castSlowPct     = 50;
	c.fighters[a].fx.castStatusTicks = 20;
	stepN(&c, 1);
	CHECK_EQ(countEv(EV_DAMAGE, a, e1), 1);
	CHECK_EQ(countEv(EV_DAMAGE, a, e2), 1);
	CHECK_EQ(countEv(EV_DAMAGE, a, e3), 0);
	CHECK_EQ(countEv(EV_DAMAGE, a, e4), 0);
	CHECK_EQ(countEv(EV_DAMAGE, a, al), 0);
	CHECK_EQ(g_log[findEv(EV_CAST, a, e1, 0)].hexTo, hx(4, 0));
	const int hit[2] = { e1, e2 };
	for (int k = 0; k < 2; k++) {
		const Fighter& e = c.fighters[hit[k]];
		// they act after the caster in the same tick, so one tick of each is already gone
		CHECK_EQ(e.burnTicks, 19);
		CHECK_EQ(e.burnPerTick, 250 * 40 / 100 / 20); // 5
		CHECK_EQ(e.fx.slowTicks, 19);
		CHECK_EQ(e.fx.slowPct, 50);
	}
	CHECK_EQ(c.fighters[e3].burnTicks, 0);
	CHECK_EQ(c.fighters[al].fx.slowTicks, 0);
	CHECK_EQ(countEv(EV_PROC, a, ANY), 4); // a burn and a slow for each of the two
	stepN(&c, 20);
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250 - 5 * 20);
	CHECK_EQ(c.fighters[e1].fx.slowPct, 0); // it wears off

	// A slowed fighter attacks and walks slower.
	fresh(&c);
	setAttack(T_FIGHTER, 100);
	a = put(&c, 0, T_FIGHTER, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int v = combatAdd(&c, 1, T_POST, 1, nb[0]);
	c.fighters[a].fx.slowTicks = 100;
	c.fighters[a].fx.slowPct   = 100;
	stepN(&c, 30);
	CHECK(v >= 0);
	CHECK_EQ(countEv(EV_ATTACK, a, ANY), 2); // ticks 0 and 20, not 0, 10 and 20
	CHECK_EQ(tickOf(findEv(EV_ATTACK, a, ANY, 1)), 20);

	fresh(&c);
	a = put(&c, 0, T_FIGHTER, 1, 0, 0);
	put(&c, 1, T_POST, 1, 5, 0);
	c.fighters[a].fx.slowTicks = 100;
	c.fighters[a].fx.slowPct   = 100;
	stepN(&c, 1);
	CHECK_EQ(g_log[findEv(EV_MOVE, a, ANY, 0)].value, 10); // 5 ticks per hex, doubled
	CHECK_EQ(c.fighters[a].moveCd, 10);
}

static void testBounce()
{
	Combat c;
	fresh(&c);
	int a = put(&c, 0, T_SLAM, 1, 3, 3);
	int nb[6];
	hexNeighbors(hx(3, 3), nb);
	int e1 = combatAdd(&c, 1, T_POST, 1, nb[0]); // the slam itself
	int f1 = put(&c, 1, T_POST, 1, 3, 5);        // first bounce
	int g1 = put(&c, 1, T_POST, 1, 4, 5);        // next to f1: caught by the same bounce
	int f2 = put(&c, 1, T_POST, 1, 3, 7);        // second bounce
	int f3 = put(&c, 1, T_POST, 1, 0, 7);        // never reached with two bounces
	CHECK_EQ(hexDistance(hx(3, 5), hx(4, 5)), 1);
	CHECK_EQ(hexDistance(hx(3, 5), hx(3, 7)), 2);
	c.fighters[a].fx.bounces   = 2;
	c.fighters[a].fx.bouncePct = 60;
	stepN(&c, 1);

	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[f1].hp, 100000 - 150);
	CHECK_EQ(c.fighters[g1].hp, 100000 - 150);
	CHECK_EQ(c.fighters[f2].hp, 100000 - 150);
	CHECK_EQ(c.fighters[f3].hp, 100000);
	CHECK_EQ(countEv(EV_PROC, a, ANY), 2);
	int b1 = findEv(EV_PROC, a, f1, 0);
	int b2 = findEv(EV_PROC, a, f2, 0);
	CHECK(b1 >= 0 && b2 > b1);
	if (b1 >= 0 && b2 >= 0) {
		CHECK_EQ(g_log[b1].value, PROC_BOUNCE);
		CHECK_EQ(g_log[b1].hexFrom, hx(3, 3));
		CHECK_EQ(g_log[b1].hexTo, hx(3, 5));
		CHECK_EQ(g_log[b2].hexFrom, hx(3, 5));
		CHECK_EQ(g_log[b2].hexTo, hx(3, 7));
	}
	CHECK_EQ(countEv(EV_CAST, a, ANY), 1); // one cast, bounces are procs

	// Each bounce reaches one more place.
	for (int bounces = 0; bounces <= 3; bounces++) {
		fresh(&c);
		a  = put(&c, 0, T_SLAM, 1, 3, 3);
		hexNeighbors(hx(3, 3), nb);
		e1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
		f1 = put(&c, 1, T_POST, 1, 3, 5);
		g1 = put(&c, 1, T_POST, 1, 4, 5);
		f2 = put(&c, 1, T_POST, 1, 3, 7);
		f3 = put(&c, 1, T_POST, 1, 0, 7);
		c.fighters[a].fx.bounces   = (short)bounces;
		c.fighters[a].fx.bouncePct = 60;
		stepN(&c, 1);
		CHECK_EQ(countEv(EV_PROC, a, ANY), bounces);
		CHECK_EQ(c.fighters[f1].hp < 100000, bounces >= 1);
		CHECK_EQ(c.fighters[f2].hp < 100000, bounces >= 2);
		CHECK_EQ(c.fighters[f3].hp < 100000, bounces >= 3);
	}

	// Strike bounces to single targets; nothing left ends it.
	fresh(&c);
	a  = put(&c, 0, T_STRIKE, 1, 3, 3);
	hexNeighbors(hx(3, 3), nb);
	e1 = combatAdd(&c, 1, T_POST, 1, nb[0]);
	f1 = put(&c, 1, T_POST, 1, 3, 5);
	g1 = put(&c, 1, T_POST, 1, 4, 5); // next to f1, but a strike hits one unit only
	c.fighters[a].fx.bounces   = 5;
	c.fighters[a].fx.bouncePct = 50;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[f1].hp, 100000 - 125);
	CHECK_EQ(c.fighters[g1].hp, 100000 - 125);
	CHECK_EQ(countEv(EV_PROC, a, ANY), 2); // two enemies left, five bounces allowed

	// A blast bounces as a blast.
	fresh(&c);
	a  = put(&c, 0, T_BLAST, 1, 0, 0);
	e1 = put(&c, 1, T_POST, 1, 2, 0);
	f1 = put(&c, 1, T_POST, 1, 5, 0);
	f2 = put(&c, 1, T_POST, 1, 6, 0); // next to f1
	c.fighters[a].fx.bounces   = 1;
	c.fighters[a].fx.bouncePct = 100;
	stepN(&c, 1);
	CHECK_EQ(c.fighters[e1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[f1].hp, 100000 - 250);
	CHECK_EQ(c.fighters[f2].hp, 100000 - 250);
}

// Everything on at once: the same seed replays byte for byte, events included, the
// invariants hold every tick, and the fight ends.
static void buildFx(Combat* c, unsigned int seed)
{
	combatInit(c, &g_data, seed);
	static const int kTypes[12] = { T_FIGHTER, T_FIGHTER, T_SLAM, T_BREATH, T_BLAST, T_STRIKE,
	                                T_FIGHTER, T_FIGHTER, T_SLAM, T_STUN,   T_BURN,  T_LEAP };
	for (int i = 0; i < 12; i++) {
		int side = i < 6 ? 0 : 1;
		int col  = i % 6;
		int row  = side == 0 ? 3 - (col % 2) : 4 + (col % 2);
		int idx  = put(c, side, kTypes[i], 1 + (int)((seed + (unsigned int)i) % 2), col, row);
		if (idx < 0) {
			continue;
		}
		Fighter* f     = &c->fighters[idx];
		f->attack      = f->attack > 0 ? f->attack : 70;
		f->attackTicks = 12;
		f->hp = f->maxHp = 700;
		switch ((i + (int)seed) % 6) {
		case 0:
			f->fx.devourHealPct = 20;
			f->fx.devourAtkPct  = 10;
			f->fx.devourCap     = 4;
			break;
		case 1:
			f->fx.rageBelowPct   = 50;
			f->fx.rageHastePct   = 40;
			f->fx.rageResistPct  = 30;
			f->fx.volatilePct    = 150;
			f->fx.volatileRadius = 2;
			break;
		case 2:
			f->fx.castRadius      = 1;
			f->fx.castBurnPct     = 50;
			f->fx.castSlowPct     = 30;
			f->fx.castStatusTicks = 30;
			f->fx.bounces         = 2;
			f->fx.bouncePct       = 60;
			break;
		case 3:
			f->fx.shellHits = 2;
			f->fx.stompPct  = 40;
			f->fx.stompPush = 1;
			break;
		case 4:
			f->fx.executePct  = 15;
			f->fx.firstHitPct = 60;
			f->fx.pinchArmor  = 3;
			f->fx.pinchCap    = 12;
			break;
		default:
			f->fx.volatilePct    = 100;
			f->fx.volatileRadius = 1;
			f->fx.stompPct       = 30;
			f->fx.stompPush      = 1;
			break;
		}
	}
}

static void testFamilyDeterminism()
{
	initTypes();
	int ended = 0;
	for (unsigned int seed = 1; seed <= 12; seed++) {
		Combat a, b;
		buildFx(&a, seed);
		buildFx(&b, seed);
		CHECK(memcmp(&a, &b, sizeof(a)) == 0);
		CHECK(a.fighterCount >= 10);
		int ticks = 0;
		while (a.winner == NONE && b.winner == NONE && ticks <= COMBAT_TICK_LIMIT + 5) {
			combatStep(&a);
			combatStep(&b);
			ticks++;
			CHECK_EQ(a.eventCount, b.eventCount);
			CHECK(memcmp(a.events, b.events, sizeof(Event) * a.eventCount) == 0);
			CHECK(memcmp(a.fighters, b.fighters, sizeof(Fighter) * a.fighterCount) == 0);
			checkInvariants(&a);
			CHECK_EQ(a.chainDepth, 0);
			CHECK(a.eventCount <= MAX_EVENTS);
		}
		CHECK_EQ(a.winner, b.winner);
		CHECK(a.winner != NONE);
		ended += a.winner != NONE;
		CHECK(memcmp(&a, &b, sizeof(a)) == 0);
	}
	CHECK_EQ(ended, 12);
}

// The engine glue reads these structs field by field, and the determinism check
// compares them byte for byte. Sizes that hold on the host must hold on the GameCube
// (4-byte int, 2-byte short), so no compiler may add or drop padding here. Structs
// with pointers (Data, Combat, Run) only need aligned members.
static void testLayout()
{
	CHECK_EQ(sizeof(Rng), 4);
	CHECK_EQ(sizeof(UnitInst), 2);
	CHECK_EQ(sizeof(Event), 12);
	CHECK_EQ(sizeof(Fighter), 124);
	CHECK_EQ(sizeof(FamilyFx), 52);
	CHECK_EQ(offsetof(Fighter, fx) % 2, 0);
	CHECK_EQ(sizeof(Pool), MAX_UNIT_TYPES);
	CHECK_EQ(sizeof(Player), 104);
	CHECK_EQ(offsetof(Fighter, hp) % 4, 0);
	CHECK_EQ(offsetof(Fighter, armor) % 2, 0);
	CHECK_EQ(offsetof(Event, value) % 4, 0);
	CHECK_EQ(offsetof(Player, board) % 2, 0);
	CHECK_EQ(offsetof(Run, seed) % 4, 0);
	CHECK_EQ(offsetof(Run, nodes) % 2, 0);
	CHECK_EQ(offsetof(Run, player) % 4, 0);
	CHECK_EQ(offsetof(Run, relics) % 2, 0);
	CHECK_EQ(offsetof(Run, enemy) % 4, 0);
	CHECK_EQ(offsetof(Run, lastWinner) % 4, 0);
	CHECK_EQ(offsetof(Combat, fighterCount) % 4, 0);
	CHECK_EQ(offsetof(Combat, events) % 4, 0);
	// Every index the glue stores in a signed char fits.
	CHECK(MAX_FIGHTERS <= 127 && HEXES <= 127 && MAX_UNIT_TYPES <= 127);
	CHECK(COMBAT_TICK_LIMIT <= 65535); // Event::tick is an unsigned short
}

int main()
{
	testLayout();
	testAdd();
	testInitIsClean();
	testTargeting();
	testMoveTiming();
	testMoveAroundBlockers();
	testUnreachableTarget();
	testAttackTiming();
	testDamageMath();
	testShieldAbsorbs();
	testMana();
	testStrike();
	testSlam();
	testBreath();
	testBlast();
	testStun();
	testHeal();
	testShieldAbility();
	testBurn();
	testLeap();
	testLifesteal();
	testWinKill();
	testWinWithFightersLeft();
	testDrawBothDie();
	testTickLimit();
	testEventsPerTick();
	testDeterminism();
	testSurvivorsAndStats();
	testDevour();
	testRage();
	testVolatile();
	testShell();
	testAmbush();
	testPinch();
	testStomp();
	testBreathStatus();
	testBounce();
	testFamilyDeterminism();
	return ab_test_result();
}
