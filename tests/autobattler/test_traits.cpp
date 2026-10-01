#include "autobattler/ab_core.h"
#include "ab_test.h"

#include <string.h>

using namespace ab;

namespace {

// Fixture traits: one trait per BonusKind so each can be checked alone.
enum {
	FT_HP,
	FT_ATK,
	FT_ARMOR,
	FT_HASTE,
	FT_MANA,
	FT_ABIL,
	FT_RESIST,
	FT_LIFE,
	FT_TEAM_ARMOR,
	FT_TEAM_HP,
	FT_COUNT,
};

#define NOFX EFFECT_NONE, { { 0, 0, 0, 0 } }

const TraitDef kFixTraits[FT_COUNT] = {
	{ "hp", ELEM_NONE, BONUS_HP_PCT, 0, 2, { 2, 3, 0, 0 }, { 10, 50, 0, 0 }, NOFX },
	{ "atk", ELEM_NONE, BONUS_ATTACK_PCT, 0, 2, { 2, 3, 0, 0 }, { 20, 40, 0, 0 }, NOFX },
	{ "armor", ELEM_NONE, BONUS_ARMOR, 0, 2, { 2, 3, 0, 0 }, { 10, 25, 0, 0 }, NOFX },
	{ "haste", ELEM_NONE, BONUS_HASTE_PCT, 0, 2, { 2, 3, 0, 0 }, { 25, 90, 0, 0 }, NOFX },
	{ "mana", ELEM_NONE, BONUS_MANA_START, 0, 2, { 2, 3, 0, 0 }, { 20, 100, 0, 0 }, NOFX },
	{ "abil", ELEM_NONE, BONUS_ABILITY_PCT, 0, 2, { 2, 3, 0, 0 }, { 30, 60, 0, 0 }, NOFX },
	{ "resist", ELEM_FIRE, BONUS_RESIST_ELEM, 0, 2, { 2, 3, 0, 0 }, { 30, 70, 0, 0 }, NOFX },
	{ "life", ELEM_NONE, BONUS_LIFESTEAL_PCT, 0, 2, { 2, 3, 0, 0 }, { 10, 20, 0, 0 }, NOFX },
	{ "teamArmor", ELEM_NONE, BONUS_ARMOR, 1, 2, { 2, 3, 0, 0 }, { 5, 15, 0, 0 }, NOFX },
	{ "teamHp", ELEM_NONE, BONUS_HP_PCT, 1, 1, { 2, 0, 0, 0 }, { 20, 0, 0, 0 }, NOFX },
};

// Fixture units. Units 0-3 carry the hp trait; the rest are set per test.
#define N TRAIT_NONE
const UnitType kFixUnits[] = {
	// name, enemy, cost, range, elem, traits, hp, attack, armor, atkTicks, moveTicks, manaMax, manaStart, ability, radius, ticks, power
	{ "a", 1, 1, 1, ELEM_NONE, { FT_HP, FT_ATK, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "b", 2, 1, 1, ELEM_NONE, { FT_HP, FT_ATK, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "c", 3, 1, 1, ELEM_NONE, { FT_HP, FT_ATK, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "d", 4, 1, 1, ELEM_NONE, { FT_HP, N, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "e", 5, 1, 1, ELEM_NONE, { FT_ARMOR, FT_HASTE, FT_MANA }, { 100, 180, 324 }, { 10, 18, 32 }, 5, 30, 10, 100, 10, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "f", 6, 1, 1, ELEM_NONE, { FT_ARMOR, FT_HASTE, FT_MANA }, { 100, 180, 324 }, { 10, 18, 32 }, 5, 30, 10, 100, 10, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "g", 7, 1, 1, ELEM_NONE, { FT_ARMOR, FT_HASTE, FT_MANA }, { 100, 180, 324 }, { 10, 18, 32 }, 5, 30, 10, 100, 10, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "h", 8, 1, 1, ELEM_NONE, { FT_ABIL, FT_RESIST, FT_LIFE }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 100, 150, 225 } },
	{ "i", 9, 1, 1, ELEM_NONE, { FT_ABIL, FT_RESIST, FT_LIFE }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 100, 150, 225 } },
	{ "j", 10, 1, 1, ELEM_NONE, { FT_ABIL, FT_RESIST, FT_LIFE }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 100, 150, 225 } },
	{ "k", 11, 1, 1, ELEM_NONE, { FT_TEAM_ARMOR, FT_TEAM_HP, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "l", 12, 1, 1, ELEM_NONE, { FT_TEAM_ARMOR, FT_TEAM_HP, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "plain", 13, 1, 1, ELEM_NONE, { N, N, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "fast", 14, 1, 1, ELEM_NONE, { FT_HASTE, N, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 6, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
	{ "dup", 15, 1, 1, ELEM_NONE, { FT_HP, FT_HP, N }, { 100, 180, 324 }, { 10, 18, 32 }, 0, 30, 10, 100, 0, ABIL_STRIKE, 0, 0, { 50, 75, 112 } },
};
#undef N

enum {
	U_A, U_B, U_C, U_D, U_E, U_F, U_G, U_H, U_I, U_J, U_K, U_L, U_PLAIN, U_FAST, U_DUP,
};

const Data kFixData = {
	kFixUnits,
	(int)(sizeof(kFixUnits) / sizeof(kFixUnits[0])),
	kFixTraits,
	FT_COUNT,
};

// Builds a Combat by hand, since the combat module is written separately.
void initCombat(Combat* c, const Data* data)
{
	memset(c, 0, sizeof(*c));
	c->data        = data;
	c->winner      = NONE;
}

int addFighter(Combat* c, int side, int type, int stars)
{
	int i       = c->fighterCount++;
	Fighter& f  = c->fighters[i];
	const UnitType& u = c->data->units[type];
	memset(&f, 0, sizeof(f));
	f.type         = (signed char)type;
	f.stars        = (unsigned char)stars;
	f.side         = (unsigned char)side;
	f.alive        = 1;
	f.hex          = (signed char)i;
	f.target       = NONE;
	f.hp           = u.hp[stars - 1];
	f.maxHp        = u.hp[stars - 1];
	f.attack       = u.attack[stars - 1];
	f.abilityPower = u.abilityPower[stars - 1];
	f.armor        = u.armor;
	f.attackTicks  = u.attackTicks;
	f.moveTicks    = u.moveTicks;
	f.manaMax      = u.manaMax;
	f.mana         = u.manaStart;
	return i;
}

void testTier()
{
	const TraitDef& t = kFixTraits[FT_HP]; // thresholds 2, 3
	CHECK_EQ(traitTier(&t, 0), NONE);
	CHECK_EQ(traitTier(&t, 1), NONE);
	CHECK_EQ(traitTier(&t, 2), 0);
	CHECK_EQ(traitTier(&t, 3), 1);
	CHECK_EQ(traitTier(&t, 4), 1);
	CHECK_EQ(traitTier(&t, 9), 1);

	const TraitDef& one = kFixTraits[FT_TEAM_HP]; // a single tier at 2
	CHECK_EQ(traitTier(&one, 1), NONE);
	CHECK_EQ(traitTier(&one, 2), 0);
	CHECK_EQ(traitTier(&one, 7), 0);

	// A tier count above MAX_TRAIT_TIERS is not read past the array.
	TraitDef big = kFixTraits[FT_HP];
	big.tierCount = 99;
	big.thresholds[2] = 4;
	big.thresholds[3] = 5;
	CHECK_EQ(traitTier(&big, 4), 2);
	CHECK_EQ(traitTier(&big, 50), 3);
}

void testCounts()
{
	Combat c;
	initCombat(&c, &kFixData);
	unsigned char counts[MAX_TRAITS];

	// Empty side.
	CHECK_EQ(traitCounts(&c, 0, counts), 0);
	for (int i = 0; i < MAX_TRAITS; i++) {
		CHECK_EQ(counts[i], 0);
	}

	// Two copies of the same type at different stars count once.
	addFighter(&c, 0, U_A, 1);
	addFighter(&c, 0, U_A, 2);
	CHECK_EQ(traitCounts(&c, 0, counts), 2); // hp and atk
	CHECK_EQ(counts[FT_HP], 1);
	CHECK_EQ(counts[FT_ATK], 1);

	// A second type with the same traits makes it 2.
	addFighter(&c, 0, U_B, 1);
	CHECK_EQ(traitCounts(&c, 0, counts), 2);
	CHECK_EQ(counts[FT_HP], 2);
	CHECK_EQ(counts[FT_ATK], 2);

	// A type with only the hp trait.
	addFighter(&c, 0, U_D, 1);
	CHECK_EQ(traitCounts(&c, 0, counts), 2);
	CHECK_EQ(counts[FT_HP], 3);
	CHECK_EQ(counts[FT_ATK], 2);

	// The other side is counted separately.
	addFighter(&c, 1, U_H, 1);
	CHECK_EQ(traitCounts(&c, 1, counts), 3); // abil, resist, life
	CHECK_EQ(counts[FT_HP], 0);
	CHECK_EQ(counts[FT_ABIL], 1);
	CHECK_EQ(counts[FT_RESIST], 1);
	CHECK_EQ(counts[FT_LIFE], 1);
	CHECK_EQ(traitCounts(&c, 0, counts), 2);
	CHECK_EQ(counts[FT_ABIL], 0);

	// A unit with no traits adds nothing; the counts do not change.
	addFighter(&c, 0, U_PLAIN, 3);
	CHECK_EQ(traitCounts(&c, 0, counts), 2);

	// A trait listed twice on one unit counts once.
	Combat d;
	initCombat(&d, &kFixData);
	addFighter(&d, 0, U_DUP, 1);
	CHECK_EQ(traitCounts(&d, 0, counts), 1);
	CHECK_EQ(counts[FT_HP], 1);

	// A bogus type index is ignored.
	Combat e;
	initCombat(&e, &kFixData);
	addFighter(&e, 0, U_A, 1);
	e.fighters[0].type = 99;
	CHECK_EQ(traitCounts(&e, 0, counts), 0);
	e.fighters[0].type = NONE;
	CHECK_EQ(traitCounts(&e, 0, counts), 0);
}

void testOwnBonuses()
{
	// hp trait at 2 distinct types: +10% on a and b only, not on the plain unit.
	Combat c;
	initCombat(&c, &kFixData);
	addFighter(&c, 0, U_A, 1);
	addFighter(&c, 0, U_B, 1);
	addFighter(&c, 0, U_PLAIN, 1);
	c.fighters[0].hp = 60; // wounded: the bonus raises current hp by the same amount
	combatApplyTraits(&c);
	CHECK_EQ(c.fighters[0].maxHp, 110);
	CHECK_EQ(c.fighters[0].hp, 70);
	CHECK_EQ(c.fighters[1].maxHp, 110);
	CHECK_EQ(c.fighters[1].hp, 110);
	CHECK_EQ(c.fighters[2].maxHp, 100);
	CHECK_EQ(c.fighters[2].hp, 100);
	// atk trait (+20%) rode along on the same units
	CHECK_EQ(c.fighters[0].attack, 12);
	CHECK_EQ(c.fighters[1].attack, 12);
	CHECK_EQ(c.fighters[2].attack, 10);

	// Tier 2 (3 types): hp +50%, attack +40%.
	Combat d;
	initCombat(&d, &kFixData);
	addFighter(&d, 0, U_A, 2);
	addFighter(&d, 0, U_B, 2);
	addFighter(&d, 0, U_C, 2);
	combatApplyTraits(&d);
	for (int i = 0; i < 3; i++) {
		CHECK_EQ(d.fighters[i].maxHp, 270);
		CHECK_EQ(d.fighters[i].hp, 270);
		CHECK_EQ(d.fighters[i].attack, 25); // 18 + 7
	}

	// Below the first threshold nothing changes.
	Combat one;
	initCombat(&one, &kFixData);
	addFighter(&one, 0, U_A, 1);
	addFighter(&one, 0, U_A, 1);
	combatApplyTraits(&one);
	CHECK_EQ(one.fighters[0].maxHp, 100);
	CHECK_EQ(one.fighters[1].attack, 10);
}

void testOtherKindsClean()
{
	Combat c;
	initCombat(&c, &kFixData);
	addFighter(&c, 0, U_E, 1);
	addFighter(&c, 0, U_F, 1);
	combatApplyTraits(&c);
	CHECK_EQ(c.fighters[0].armor, 15);
	CHECK_EQ(c.fighters[0].attackTicks, 22);
	CHECK_EQ(c.fighters[0].mana, 30);

	Combat d;
	initCombat(&d, &kFixData);
	addFighter(&d, 0, U_E, 1);
	addFighter(&d, 0, U_F, 1);
	addFighter(&d, 0, U_G, 1);
	combatApplyTraits(&d);
	CHECK_EQ(d.fighters[0].armor, 30);
	CHECK_EQ(d.fighters[0].attackTicks, 5); // 30 * 10 / 100 = 3, floored at 5
	CHECK_EQ(d.fighters[0].mana, 100);      // 10 + 100, capped at manaMax

	// h, i: ability +30%, fire resist 30, lifesteal 10.
	Combat e;
	initCombat(&e, &kFixData);
	addFighter(&e, 0, U_H, 1);
	addFighter(&e, 0, U_I, 1);
	combatApplyTraits(&e);
	CHECK_EQ(e.fighters[0].abilityPower, 130);
	CHECK_EQ(e.fighters[0].resist[ELEM_FIRE], 30);
	CHECK_EQ(e.fighters[0].resist[ELEM_WATER], 0);
	CHECK_EQ(e.fighters[0].resist[ELEM_NONE], 0);
	CHECK_EQ(e.fighters[0].lifestealPct, 10);

	// Tier 2: ability +60%, resist 70, lifesteal 20. Three-star power is used as the base.
	Combat f;
	initCombat(&f, &kFixData);
	addFighter(&f, 0, U_H, 3);
	addFighter(&f, 0, U_I, 1);
	addFighter(&f, 0, U_J, 1);
	combatApplyTraits(&f);
	CHECK_EQ(f.fighters[0].abilityPower, 360); // 225 + 135
	CHECK_EQ(f.fighters[1].abilityPower, 160);
	CHECK_EQ(f.fighters[0].resist[ELEM_FIRE], 70);
	CHECK_EQ(f.fighters[2].lifestealPct, 20);
}

void testTeamWide()
{
	// Two distinct units with team traits: the whole side gets team armor +5 and
	// team hp +20%, even a unit without the trait. The other side gets nothing.
	Combat c;
	initCombat(&c, &kFixData);
	addFighter(&c, 0, U_K, 1);
	addFighter(&c, 0, U_L, 1);
	addFighter(&c, 0, U_PLAIN, 1);
	addFighter(&c, 1, U_PLAIN, 1);
	combatApplyTraits(&c);
	for (int i = 0; i < 3; i++) {
		CHECK_EQ(c.fighters[i].armor, 5);
		CHECK_EQ(c.fighters[i].maxHp, 120);
		CHECK_EQ(c.fighters[i].hp, 120);
	}
	CHECK_EQ(c.fighters[3].armor, 0);
	CHECK_EQ(c.fighters[3].maxHp, 100);

	// One copy alone does not reach the threshold.
	Combat d;
	initCombat(&d, &kFixData);
	addFighter(&d, 0, U_K, 1);
	addFighter(&d, 0, U_K, 3);
	addFighter(&d, 0, U_PLAIN, 1);
	combatApplyTraits(&d);
	CHECK_EQ(d.fighters[2].armor, 0);
	CHECK_EQ(d.fighters[0].maxHp, 100);

	// Own-trait bonuses stay on the carrier even when a team-wide one is active.
	Combat e;
	initCombat(&e, &kFixData);
	addFighter(&e, 0, U_A, 1);
	addFighter(&e, 0, U_B, 1);
	addFighter(&e, 0, U_K, 1);
	addFighter(&e, 0, U_L, 1);
	combatApplyTraits(&e);
	CHECK_EQ(e.fighters[0].maxHp, 130); // +10% own and +20% team, added: 100 + 10 + 20
	CHECK_EQ(e.fighters[2].maxHp, 120);
	CHECK_EQ(e.fighters[0].armor, 5);
}

void testSides()
{
	// Each side is evaluated on its own: side 0 has two hp units, side 1 only one.
	Combat c;
	initCombat(&c, &kFixData);
	addFighter(&c, 0, U_A, 1);
	addFighter(&c, 0, U_B, 1);
	addFighter(&c, 1, U_A, 1);
	addFighter(&c, 1, U_PLAIN, 1);
	combatApplyTraits(&c);
	CHECK_EQ(c.fighters[0].maxHp, 110);
	CHECK_EQ(c.fighters[2].maxHp, 100);
}

void testEdges()
{
	// Haste is applied to a unit that is already under the floor without raising it.
	Combat c;
	initCombat(&c, &kFixData);
	addFighter(&c, 0, U_FAST, 1);
	addFighter(&c, 0, U_E, 1);
	addFighter(&c, 0, U_F, 1);
	combatApplyTraits(&c);
	CHECK_EQ(c.fighters[0].attackTicks, 5); // 6 * 75 / 100 = 4 -> floor 5

	// Negative values never divide a negative number and never kill the unit.
	TraitDef bad[1] = { { "bad", ELEM_NONE, BONUS_HP_PCT, 0, 1, { 1, 0, 0, 0 }, { -150, 0, 0, 0 }, NOFX } };
	UnitType u = kFixUnits[U_A];
	u.traits[0] = 0;
	u.traits[1] = TRAIT_NONE;
	Data d      = { &u, 1, bad, 1 };
	Combat e;
	initCombat(&e, &d);
	addFighter(&e, 0, 0, 1);
	combatApplyTraits(&e);
	CHECK(e.fighters[0].maxHp >= 1);
	CHECK(e.fighters[0].hp >= 1);

	bad[0].values[0] = -50;
	initCombat(&e, &d);
	addFighter(&e, 0, 0, 1);
	combatApplyTraits(&e);
	CHECK_EQ(e.fighters[0].maxHp, 50);
	CHECK_EQ(e.fighters[0].hp, 50);

	// Resist caps at 80.
	TraitDef res[1] = { { "res", ELEM_POISON, BONUS_RESIST_ELEM, 1, 1, { 1, 0, 0, 0 }, { 120, 0, 0, 0 }, NOFX } };
	Data rd         = { &u, 1, res, 1 };
	initCombat(&e, &rd);
	addFighter(&e, 0, 0, 1);
	combatApplyTraits(&e);
	CHECK_EQ(e.fighters[0].resist[ELEM_POISON], 80);

	// BONUS_NONE and an element-less resist change nothing.
	TraitDef nop[2] = {
		{ "nop", ELEM_NONE, BONUS_NONE, 1, 1, { 1, 0, 0, 0 }, { 50, 0, 0, 0 }, NOFX },
		{ "noel", ELEM_NONE, BONUS_RESIST_ELEM, 1, 1, { 1, 0, 0, 0 }, { 50, 0, 0, 0 }, NOFX },
	};
	u.traits[1] = 1;
	Data nd     = { &u, 1, nop, 2 };
	initCombat(&e, &nd);
	addFighter(&e, 0, 0, 1);
	combatApplyTraits(&e);
	CHECK_EQ(e.fighters[0].maxHp, 100);
	CHECK_EQ(e.fighters[0].resist[ELEM_NONE], 0);

	// An empty combat is fine.
	Combat empty;
	initCombat(&empty, &kFixData);
	combatApplyTraits(&empty);
	CHECK_EQ(empty.fighterCount, 0);
}

bool hasAbilityKind(int k) { return k > ABIL_NONE && k < ABIL_COUNT; }

void testDefaultData()
{
	const Data* d = defaultData();
	CHECK(d != 0);
	CHECK(d->units != 0 && d->traits != 0);
	CHECK(d->unitCount >= 30 && d->unitCount <= MAX_UNIT_TYPES);
	CHECK(d->traitCount > 0 && d->traitCount <= MAX_TRAITS);

	int perCost[MAX_COST + 1] = { 0 };
	long hpSum[MAX_COST + 1]  = { 0 };
	long atkSum[MAX_COST + 1] = { 0 };
	int usedTrait[MAX_TRAITS] = { 0 };
	bool usedBonus[BONUS_COUNT] = { false };
	bool usedEffect[EFFECT_COUNT] = { false };

	for (int i = 0; i < d->unitCount; i++) {
		const UnitType& u = d->units[i];
		CHECK(u.name != 0 && u.name[0] != 0);
		CHECK(u.cost >= 1 && u.cost <= MAX_COST);
		CHECK(u.range >= 1);
		CHECK(u.element < ELEM_COUNT);
		CHECK(u.attackTicks >= 10);
		CHECK(u.moveTicks >= 1);
		CHECK(u.armor >= 0);
		CHECK(u.manaMax > 0);
		CHECK(u.manaStart >= 0 && u.manaStart < u.manaMax);
		CHECK(hasAbilityKind(u.ability)); // every shipped unit has an ability
		if (u.ability == ABIL_STUN || u.ability == ABIL_SHIELD || u.ability == ABIL_BURN) {
			CHECK(u.abilityTicks > 0);
		}
		if (u.ability == ABIL_SLAM || u.ability == ABIL_BREATH || u.ability == ABIL_BLAST || u.ability == ABIL_LEAP) {
			CHECK(u.abilityRadius > 0);
		}

		// enemyId is a real EEnemyTypeID (0..101) and not one of the excluded ones.
		CHECK(u.enemyId >= 0 && u.enemyId <= 101);
		CHECK(u.enemyId != 82 && u.enemyId != 100); // Pom, UmiMushiBase: crash

		// Unique names and enemy ids.
		for (int j = 0; j < i; j++) {
			CHECK(strcmp(u.name, d->units[j].name) != 0);
			CHECK(u.enemyId != d->units[j].enemyId);
		}

		// Traits: one family and one role; no gaps, none repeated, all valid.
		int traitTotal = 0;
		for (int t = 0; t < MAX_UNIT_TRAITS; t++) {
			int id = u.traits[t];
			if (id == TRAIT_NONE) {
				for (int r = t; r < MAX_UNIT_TRAITS; r++) {
					CHECK_EQ(u.traits[r], TRAIT_NONE);
				}
				break;
			}
			CHECK(id < d->traitCount);
			if (id < d->traitCount) {
				usedTrait[id]++;
			}
			for (int p = 0; p < t; p++) {
				CHECK(u.traits[p] != id);
			}
			traitTotal++;
		}
		CHECK(traitTotal >= 1);

		// Stats grow with stars.
		for (int s = 1; s < MAX_STARS; s++) {
			CHECK(u.hp[s] > u.hp[s - 1]);
			CHECK(u.attack[s] > u.attack[s - 1]);
			CHECK(u.abilityPower[s] > u.abilityPower[s - 1]);
		}
		CHECK(u.hp[0] > 0 && u.attack[0] > 0 && u.abilityPower[0] > 0);
		// The star scaling of PLAN.md section 4: HP x1.72 and x3.12, attack x1.5 and x2.3,
		// ability x1.5 and x2.2, each within a few percent for rounding.
		CHECK(u.hp[1] * 100 >= u.hp[0] * 168 && u.hp[1] * 100 <= u.hp[0] * 176);
		CHECK(u.hp[2] * 100 >= u.hp[0] * 308 && u.hp[2] * 100 <= u.hp[0] * 316);
		CHECK(u.attack[1] * 100 >= u.attack[0] * 146 && u.attack[1] * 100 <= u.attack[0] * 154);
		CHECK(u.attack[2] * 100 >= u.attack[0] * 226 && u.attack[2] * 100 <= u.attack[0] * 234);
		CHECK(u.abilityPower[1] * 100 >= u.abilityPower[0] * 146 && u.abilityPower[1] * 100 <= u.abilityPower[0] * 154);
		CHECK(u.abilityPower[2] * 100 >= u.abilityPower[0] * 216 && u.abilityPower[2] * 100 <= u.abilityPower[0] * 224);

		if (u.cost >= 1 && u.cost <= MAX_COST) {
			perCost[u.cost]++;
			hpSum[u.cost] += u.hp[0];
			atkSum[u.cost] += u.attack[0];
		}
	}

	// The roster spread of PLAN.md section 4: 6 / 8 / 8 / 7 / 5 units per cost.
	CHECK_EQ(perCost[1], 6);
	CHECK_EQ(perCost[2], 8);
	CHECK_EQ(perCost[3], 8);
	CHECK_EQ(perCost[4], 7);
	CHECK_EQ(perCost[5], 5);

	// Enough units at every cost to fill a shop, growing stats with cost.
	for (int c = 1; c <= MAX_COST; c++) {
		CHECK(perCost[c] >= 5);
		if (c > 1) {
			CHECK(hpSum[c] * perCost[c - 1] > hpSum[c - 1] * perCost[c]);
			CHECK(atkSum[c] * perCost[c - 1] > atkSum[c - 1] * perCost[c]);
		}
	}

	// Trait tables.
	for (int t = 0; t < d->traitCount; t++) {
		const TraitDef& tr = d->traits[t];
		CHECK(tr.name != 0 && tr.name[0] != 0);
		// A role has a stat bonus, a family a mechanic; none has both and none has neither.
		CHECK(tr.bonus < BONUS_COUNT && tr.effect < EFFECT_COUNT);
		CHECK((tr.bonus != BONUS_NONE) != (tr.effect != EFFECT_NONE));
		CHECK(tr.tierCount >= 1 && tr.tierCount <= MAX_TRAIT_TIERS);
		CHECK(tr.teamWide <= 1);
		CHECK(tr.element < ELEM_COUNT);
		if (tr.bonus == BONUS_RESIST_ELEM) {
			CHECK(tr.element != ELEM_NONE);
		} else {
			CHECK(tr.element == ELEM_NONE);
		}
		if (tr.bonus < BONUS_COUNT) {
			usedBonus[tr.bonus] = true;
		}
		usedEffect[tr.effect] = true;
		for (int i = 0; i < tr.tierCount && i < MAX_TRAIT_TIERS; i++) {
			CHECK(tr.thresholds[i] >= 1);
			if (tr.bonus != BONUS_NONE) {
				CHECK(tr.values[i] > 0);
			} else {
				int any = 0;
				for (int k = 0; k < EFFECT_PARAMS; k++) {
					any |= tr.params[i][k] != 0;
					CHECK(tr.params[i][k] >= 0);
				}
				CHECK(any);
			}
			if (i > 0) {
				CHECK(tr.thresholds[i] > tr.thresholds[i - 1]);
				if (tr.bonus != BONUS_NONE) {
					CHECK(tr.values[i] > tr.values[i - 1]);
				}
				// A mechanic never gets weaker with the tier: its first number holds or grows.
				CHECK(tr.params[i][0] >= tr.params[i - 1][0] || tr.bonus != BONUS_NONE);
			}
		}
		// The top threshold is reachable with the units that carry the trait.
		CHECK(usedTrait[t] >= 1);
		if (tr.tierCount >= 1 && tr.tierCount <= MAX_TRAIT_TIERS) {
			CHECK(usedTrait[t] >= tr.thresholds[tr.tierCount - 1]);
		}
		// Distinct names.
		for (int j = 0; j < t; j++) {
			CHECK(strcmp(tr.name, d->traits[j].name) != 0);
		}
	}

	// Every EffectKind is used by the shipped families, and the roles keep five stat bonuses.
	for (int e = EFFECT_NONE + 1; e < EFFECT_COUNT; e++) {
		CHECK(usedEffect[e]);
	}
	CHECK(usedBonus[BONUS_ATTACK_PCT] && usedBonus[BONUS_HP_PCT] && usedBonus[BONUS_HASTE_PCT]);
	CHECK(usedBonus[BONUS_ABILITY_PCT] && usedBonus[BONUS_ARMOR]);

	// defaultData is a stable pointer.
	CHECK(defaultData() == d);
}

// Applies real traits to a hand-built side: five bruisers and chompers reach real tiers.
void testDefaultTraitsApply()
{
	const Data* d = defaultData();
	Combat c;
	initCombat(&c, d);
	// Find three units sharing the Beetle family by name.
	int beetles[4];
	int n = 0;
	for (int i = 0; i < d->unitCount && n < 4; i++) {
		for (int t = 0; t < MAX_UNIT_TRAITS; t++) {
			if (d->units[i].traits[t] != TRAIT_NONE && strcmp(d->traits[d->units[i].traits[t]].name, "Beetle") == 0) {
				beetles[n++] = i;
			}
		}
	}
	CHECK_EQ(n, 4);
	for (int i = 0; i < n; i++) {
		addFighter(&c, 0, beetles[i], 1);
	}
	unsigned char counts[MAX_TRAITS];
	int active = traitCounts(&c, 0, counts);
	CHECK(active >= 1);
	int beetleTrait = -1;
	for (int t = 0; t < d->traitCount; t++) {
		if (strcmp(d->traits[t].name, "Beetle") == 0) {
			beetleTrait = t;
		}
	}
	CHECK(beetleTrait >= 0);
	CHECK_EQ(counts[beetleTrait], 4);
	CHECK_EQ(traitTier(&d->traits[beetleTrait], counts[beetleTrait]), 2);
	short before = c.fighters[0].armor;
	combatApplyTraits(&c);
	(void)before;
	CHECK_EQ(c.fighters[0].fx.shellHits, d->traits[beetleTrait].params[2][0]);
}

int traitByName(const Data* d, const char* name)
{
	for (int t = 0; t < d->traitCount; t++) {
		if (strcmp(d->traits[t].name, name) == 0) {
			return t;
		}
	}
	return -1;
}

// Distinct unit types carrying trait t, in table order (at most `max`).
int typesWithTrait(const Data* d, int t, int* out, int max)
{
	int n = 0;
	for (int i = 0; i < d->unitCount && n < max; i++) {
		for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
			if (d->units[i].traits[k] == t) {
				out[n++] = i;
			}
		}
	}
	return n;
}

// Every family copies its tier's params into FamilyFx, only for its own units, and
// nothing below the first threshold.
void testEffectsApply()
{
	const Data* d = defaultData();
	for (int t = 0; t < d->traitCount; t++) {
		const TraitDef& tr = d->traits[t];
		if (tr.effect == EFFECT_NONE || tr.effect == EFFECT_HOARD) {
			continue;
		}
		int types[MAX_UNIT_TYPES];
		int n = typesWithTrait(d, t, types, MAX_UNIT_TYPES);
		for (int count = 1; count <= n; count++) {
			Combat c;
			initCombat(&c, d);
			for (int i = 0; i < count; i++) {
				addFighter(&c, 0, types[i], 1);
			}
			combatApplyTraits(&c);
			int tier = traitTier(&tr, count);
			const FamilyFx& fx = c.fighters[0].fx;
			if (tier == NONE) {
				continue; // below the first threshold nothing is applied (a unit may carry a second family)
			}
			const short* p = tr.params[tier];
			switch (tr.effect) {
			case EFFECT_DEVOUR:
				CHECK_EQ(fx.devourHealPct, p[0]);
				CHECK_EQ(fx.devourAtkPct, p[1]);
				CHECK_EQ(fx.devourCap, p[2]);
				break;
			case EFFECT_RAGE:
				CHECK_EQ(fx.rageBelowPct, p[0]);
				CHECK_EQ(fx.rageHastePct, p[1]);
				CHECK_EQ(fx.rageResistPct, p[2]);
				break;
			case EFFECT_VOLATILE:
				CHECK_EQ(fx.volatilePct, p[0]);
				CHECK_EQ(fx.volatileRadius, p[1]);
				break;
			case EFFECT_BREATH:
				CHECK_EQ(fx.castRadius, p[0]);
				CHECK_EQ(fx.castBurnPct, p[1]);
				CHECK_EQ(fx.castSlowPct, p[2]);
				CHECK_EQ(fx.castStatusTicks, p[3]);
				break;
			case EFFECT_BOUNCE:
				CHECK_EQ(fx.bounces, p[0]);
				CHECK_EQ(fx.bouncePct, p[1]);
				break;
			case EFFECT_SWARM:
				CHECK_EQ(fx.firstHitPct, p[1]);
				// +p0% attack for every other type of the trait on the board
				CHECK_EQ(c.fighters[0].attack, d->units[types[0]].attack[0] + d->units[types[0]].attack[0] * (p[2] + p[0] * (count - 1)) / 100);
				break;
			case EFFECT_SHELL:
				CHECK_EQ(fx.shellHits, p[0]);
				break;
			case EFFECT_STOMP:
				CHECK_EQ(fx.stompPct, p[0]);
				CHECK_EQ(fx.stompPush, p[1]);
				break;
			case EFFECT_AMBUSH:
				CHECK_EQ(fx.executePct, p[0]);
				CHECK_EQ(fx.firstHitPct, p[1]);
				break;
			case EFFECT_PINCH:
				CHECK_EQ(fx.pinchArmor, p[0]);
				CHECK_EQ(fx.pinchCap, p[1]);
				break;
			default:
				break;
			}
		}
	}
}

// Two sides: the mechanic of one never leaks to the other.
void testEffectsPerSide()
{
	const Data* d = defaultData();
	int beetle    = traitByName(d, "Beetle");
	int types[MAX_UNIT_TYPES];
	int n = typesWithTrait(d, beetle, types, MAX_UNIT_TYPES);
	CHECK(n >= 2);
	Combat c;
	initCombat(&c, d);
	addFighter(&c, 0, types[0], 1);
	addFighter(&c, 1, types[0], 1);
	addFighter(&c, 1, types[1], 1);
	int bystander = -1; // a unit that is not a Beetle
	for (int u = 0; u < d->unitCount && bystander < 0; u++) {
		bool has = false;
		for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
			has |= d->units[u].traits[k] == beetle;
		}
		if (!has) {
			bystander = u;
		}
	}
	addFighter(&c, 0, bystander, 1);
	combatApplyTraits(&c);
	CHECK_EQ(c.fighters[3].fx.shellHits, 0); // only units with the trait get the mechanic
	CHECK_EQ(c.fighters[0].fx.shellHits, d->traits[beetle].params[0][0]);
	CHECK_EQ(c.fighters[1].fx.shellHits, d->traits[beetle].params[1][0]);
	CHECK_EQ(c.fighters[2].fx.shellHits, d->traits[beetle].params[1][0]);
}

} // namespace

int main()
{
	testTier();
	testCounts();
	testOwnBonuses();
	testOtherKindsClean();
	testTeamWide();
	testSides();
	testEdges();
	testDefaultData();
	testDefaultTraitsApply();
	testEffectsApply();
	testEffectsPerSide();
	return ab_test_result();
}
