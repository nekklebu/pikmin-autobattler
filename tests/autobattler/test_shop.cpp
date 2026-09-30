// Tests for ab_shop.cpp: odds, pool, shop rolls, buying, merging, selling,
// moving, XP and income. Uses a fixture Data, not defaultData().

#include "ab_test.h"
#include "autobattler/ab_core.h"

using namespace ab;

// Two unit types per cost: type t has cost t / 2 + 1.
enum { FIXTURE_TYPES = 10 };

static UnitType gUnits[FIXTURE_TYPES];
static Data gData;

static void setupFixture()
{
	for (int i = 0; i < FIXTURE_TYPES; i++) {
		gUnits[i].name  = "fixture";
		gUnits[i].cost  = (unsigned char)(i / 2 + 1);
		gUnits[i].range = 1;
		for (int t = 0; t < MAX_UNIT_TRAITS; t++) {
			gUnits[i].traits[t] = TRAIT_NONE;
		}
	}
	gData.units     = gUnits;
	gData.unitCount = FIXTURE_TYPES;
	gData.traits    = 0;
	gData.traitCount = 0;
}

static int costOfType(int type) { return type / 2 + 1; }

static int copiesOfStars(int stars) { return stars == 3 ? 9 : (stars == 2 ? 3 : 1); }

// Every copy of every type is in the pool, a shop, or owned (a star stands for 3^(stars-1) copies).
static int conserved(const Pool* pool, const Player* ps, int n)
{
	for (int t = 0; t < FIXTURE_TYPES; t++) {
		int total = pool->left[t];
		for (int k = 0; k < n; k++) {
			for (int i = 0; i < SHOP_SLOTS; i++) {
				if (ps[k].shop[i] == t) {
					total++;
				}
			}
			for (int i = 0; i < SIDE_HEXES; i++) {
				if (ps[k].board[i].type == t) {
					total += copiesOfStars(ps[k].board[i].stars);
				}
			}
			for (int i = 0; i < BENCH_SLOTS; i++) {
				if (ps[k].bench[i].type == t) {
					total += copiesOfStars(ps[k].bench[i].stars);
				}
			}
		}
		if (total != kPoolSize[costOfType(t) - 1]) {
			return 0;
		}
	}
	return 1;
}

// Puts a unit straight into a slot, taking its copies out of the pool.
static void give(Player* p, Pool* pool, int type, int where, int slot, int stars)
{
	UnitInst* u = where == WHERE_BOARD ? &p->board[slot] : &p->bench[slot];
	u->type     = (signed char)type;
	u->stars    = (unsigned char)stars;
	pool->left[type] = (unsigned char)(pool->left[type] - copiesOfStars(stars));
}

// Puts a fresh copy into the shop slot, taking it out of the pool.
static void stock(Player* p, Pool* pool, int slot, int type)
{
	p->shop[slot] = (signed char)type;
	pool->left[type]--;
}

static int benchUsed(const Player* p)
{
	int n = 0;
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type != NONE) {
			n++;
		}
	}
	return n;
}

static void testTables()
{
	for (int l = 0; l < MAX_LEVEL; l++) {
		int sum = 0;
		for (int c = 0; c < MAX_COST; c++) {
			sum += kShopOdds[l][c];
		}
		CHECK_EQ(sum, 100);
	}
	CHECK_EQ(kShopOdds[0][0], 100);
	CHECK_EQ(kShopOdds[2][1], 25);
	CHECK_EQ(kShopOdds[4][3], 2);
	CHECK_EQ(kShopOdds[8][4], 10);
	CHECK_EQ(kPoolSize[0], 29);
	CHECK_EQ(kPoolSize[1], 22);
	CHECK_EQ(kPoolSize[2], 18);
	CHECK_EQ(kPoolSize[3], 12);
	CHECK_EQ(kPoolSize[4], 10);
	const int xp[MAX_LEVEL] = { 2, 2, 6, 10, 20, 36, 48, 72, 0 };
	for (int l = 0; l < MAX_LEVEL; l++) {
		CHECK_EQ(kXpToNext[l], xp[l]);
	}
}

static void testPoolInit()
{
	Pool pool;
	for (int i = 0; i < MAX_UNIT_TYPES; i++) {
		pool.left[i] = 99;
	}
	poolInit(&pool, &gData);
	for (int t = 0; t < FIXTURE_TYPES; t++) {
		CHECK_EQ(pool.left[t], kPoolSize[costOfType(t) - 1]);
	}
	for (int t = FIXTURE_TYPES; t < MAX_UNIT_TYPES; t++) {
		CHECK_EQ(pool.left[t], 0);
	}
}

static void testPlayerInit()
{
	Player p;
	for (int i = 0; i < (int)sizeof(p); i++) {
		((unsigned char*)&p)[i] = 0x5A;
	}
	playerInit(&p, 1, BOT_REROLL);
	CHECK_EQ(p.hp, 100);
	CHECK_EQ(p.gold, 0);
	CHECK_EQ(p.level, 1);
	CHECK_EQ(p.xp, 0);
	CHECK_EQ(p.streak, 0);
	CHECK_EQ(p.alive, 1);
	CHECK_EQ(p.isBot, 1);
	CHECK_EQ(p.botStyle, BOT_REROLL);
	CHECK_EQ(p.shopLocked, 0);
	CHECK_EQ(boardCount(&p), 0);
	CHECK_EQ(benchUsed(&p), 0);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK_EQ(p.shop[i], NONE);
	}
	for (int i = 0; i < SIDE_HEXES; i++) {
		CHECK_EQ(p.board[i].stars, 0);
	}
	playerInit(&p, 0, 0);
	CHECK_EQ(p.isBot, 0);
}

static void testRoll()
{
	Pool pool;
	Player p;
	Rng rng;
	rngSeed(&rng, 11);
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);

	// Level 1 only ever offers 1 costs.
	shopRoll(&p, &pool, &gData, &rng);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK(p.shop[i] >= 0);
		CHECK_EQ(costOfType(p.shop[i]), 1);
	}
	CHECK(conserved(&pool, &p, 1));

	// Rolling again returns the old units: no copies leak over many rolls.
	p.level = 9;
	int seen[MAX_COST + 1] = { 0, 0, 0, 0, 0, 0 };
	for (int n = 0; n < 500; n++) {
		shopRoll(&p, &pool, &gData, &rng);
		for (int i = 0; i < SHOP_SLOTS; i++) {
			CHECK(p.shop[i] >= 0);
			seen[costOfType(p.shop[i])]++;
		}
		CHECK(conserved(&pool, &p, 1));
	}
	// Level 9 odds are 10/20/25/35/10: every cost shows up, and roughly in that order.
	for (int c = 1; c <= MAX_COST; c++) {
		CHECK(seen[c] > 0);
	}
	CHECK(seen[4] > seen[1]);
	CHECK(seen[3] > seen[5]);

	// Same seed, same shop.
	Pool pool2;
	Player p2;
	Rng rng2;
	rngSeed(&rng, 77);
	rngSeed(&rng2, 77);
	poolInit(&pool, &gData);
	poolInit(&pool2, &gData);
	playerInit(&p, 0, 0);
	playerInit(&p2, 0, 0);
	p.level = p2.level = 7;
	shopRoll(&p, &pool, &gData, &rng);
	shopRoll(&p2, &pool2, &gData, &rng2);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK_EQ(p.shop[i], p2.shop[i]);
	}
}

static void testRollWeights()
{
	// Within a cost, a unit is drawn in proportion to the copies left.
	Pool pool;
	Player p;
	Rng rng;
	rngSeed(&rng, 5);
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	pool.left[1] = 3; // type 0 has 29 copies, type 1 has 3
	int count[2] = { 0, 0 };
	for (int n = 0; n < 400; n++) {
		shopRoll(&p, &pool, &gData, &rng);
		for (int i = 0; i < SHOP_SLOTS; i++) {
			count[(int)p.shop[i]]++;
		}
	}
	CHECK(count[0] > count[1] * 4);
	CHECK(count[1] > 0);
}

static void testFallback()
{
	Pool pool;
	Player p;
	Rng rng;
	rngSeed(&rng, 3);
	playerInit(&p, 0, 0);
	p.level = 9;

	// No 4 or 5 costs left: those rolls fall back to 3, never up.
	poolInit(&pool, &gData);
	for (int t = 6; t < FIXTURE_TYPES; t++) {
		pool.left[t] = 0;
	}
	int seen3 = 0;
	for (int n = 0; n < 200; n++) {
		shopRoll(&p, &pool, &gData, &rng);
		for (int i = 0; i < SHOP_SLOTS; i++) {
			CHECK(p.shop[i] >= 0);
			CHECK(costOfType(p.shop[i]) <= 3);
			if (costOfType(p.shop[i]) == 3) {
				seen3++;
			}
		}
	}
	// 25% native 3 costs plus the 45% that fell back.
	CHECK(seen3 > 200 * SHOP_SLOTS / 2);

	// No 3 costs either: the fallback walks down to 2.
	poolInit(&pool, &gData);
	for (int t = 4; t < FIXTURE_TYPES; t++) {
		pool.left[t] = 0;
	}
	playerInit(&p, 0, 0);
	p.level = 9;
	for (int n = 0; n < 100; n++) {
		shopRoll(&p, &pool, &gData, &rng);
		for (int i = 0; i < SHOP_SLOTS; i++) {
			CHECK(p.shop[i] >= 0);
			CHECK(costOfType(p.shop[i]) <= 2);
		}
	}

	// Only expensive units left and a 1 cost roll: nothing cheaper exists, so the slot stays empty.
	poolInit(&pool, &gData);
	for (int t = 0; t < 8; t++) {
		pool.left[t] = 0;
	}
	playerInit(&p, 0, 0);
	shopRoll(&p, &pool, &gData, &rng);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK_EQ(p.shop[i], NONE);
	}

	// A nearly empty pool: slots run out one by one, the pool never goes below zero.
	poolInit(&pool, &gData);
	for (int t = 0; t < FIXTURE_TYPES; t++) {
		pool.left[t] = 0;
	}
	pool.left[0] = 3;
	playerInit(&p, 0, 0);
	shopRoll(&p, &pool, &gData, &rng);
	int filled = 0;
	for (int i = 0; i < SHOP_SLOTS; i++) {
		if (p.shop[i] != NONE) {
			filled++;
		}
	}
	CHECK_EQ(filled, 3);
	CHECK_EQ(pool.left[0], 0);
	// A reroll gives the copies back first, so it can fill three slots again.
	p.gold = 10;
	CHECK_EQ(shopReroll(&p, &pool, &gData, &rng), 1);
	filled = 0;
	for (int i = 0; i < SHOP_SLOTS; i++) {
		if (p.shop[i] != NONE) {
			filled++;
		}
	}
	CHECK_EQ(filled, 3);
}

static void testLock()
{
	Pool pool;
	Player p;
	Rng rng;
	rngSeed(&rng, 21);
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	shopRoll(&p, &pool, &gData, &rng);
	signed char before[SHOP_SLOTS];
	for (int i = 0; i < SHOP_SLOTS; i++) {
		before[i] = p.shop[i];
	}
	// Locked: the next roll keeps the shop and uses up the lock.
	p.shopLocked = 1;
	shopRoll(&p, &pool, &gData, &rng);
	CHECK_EQ(p.shopLocked, 0);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK_EQ(p.shop[i], before[i]);
	}
	CHECK(conserved(&pool, &p, 1));
	// The round after, it rolls again (copies come back, new ones are drawn).
	shopRoll(&p, &pool, &gData, &rng);
	CHECK(conserved(&pool, &p, 1));
	// A locked but empty shop rolls anyway.
	for (int i = 0; i < SHOP_SLOTS; i++) {
		pool.left[(int)p.shop[i]]++;
		p.shop[i] = NONE;
	}
	p.shopLocked = 1;
	shopRoll(&p, &pool, &gData, &rng);
	CHECK(p.shop[0] != NONE);
	CHECK_EQ(p.shopLocked, 0);
}

static void testReroll()
{
	Pool pool;
	Player p;
	Rng rng;
	rngSeed(&rng, 9);
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	shopRoll(&p, &pool, &gData, &rng);

	p.gold = 1;
	signed char before[SHOP_SLOTS];
	for (int i = 0; i < SHOP_SLOTS; i++) {
		before[i] = p.shop[i];
	}
	CHECK_EQ(shopReroll(&p, &pool, &gData, &rng), 0);
	CHECK_EQ(p.gold, 1);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK_EQ(p.shop[i], before[i]);
	}

	p.gold = 5;
	CHECK_EQ(shopReroll(&p, &pool, &gData, &rng), 1);
	CHECK_EQ(p.gold, 3);
	CHECK(conserved(&pool, &p, 1));
	CHECK_EQ(shopReroll(&p, &pool, &gData, &rng), 1);
	CHECK_EQ(p.gold, 1);
	CHECK_EQ(shopReroll(&p, &pool, &gData, &rng), 0);
	CHECK_EQ(p.gold, 1);
	CHECK(conserved(&pool, &p, 1));
}

static void testBuy()
{
	Pool pool;
	Player p;
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);

	stock(&p, &pool, 0, 0); // a 1 cost
	stock(&p, &pool, 1, 4); // a 3 cost
	stock(&p, &pool, 2, 8); // a 5 cost

	// Not enough gold changes nothing.
	p.gold = 2;
	CHECK_EQ(shopBuy(&p, &pool, &gData, 1), 0);
	CHECK_EQ(p.gold, 2);
	CHECK_EQ(p.shop[1], 4);
	CHECK_EQ(benchUsed(&p), 0);

	// Buying costs the unit's cost and lands on the first free bench slot.
	p.gold = 10;
	CHECK_EQ(shopBuy(&p, &pool, &gData, 1), 1);
	CHECK_EQ(p.gold, 7);
	CHECK_EQ(p.shop[1], NONE);
	CHECK_EQ(p.bench[0].type, 4);
	CHECK_EQ(p.bench[0].stars, 1);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 2), 1);
	CHECK_EQ(p.gold, 2);
	CHECK_EQ(p.bench[1].type, 8);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(p.gold, 1);
	CHECK_EQ(p.bench[2].type, 0);

	// Empty slot, bad slot.
	CHECK_EQ(shopBuy(&p, &pool, &gData, 1), 0);
	CHECK_EQ(shopBuy(&p, &pool, &gData, -1), 0);
	CHECK_EQ(shopBuy(&p, &pool, &gData, SHOP_SLOTS), 0);
	CHECK(conserved(&pool, &p, 1));

	// A full bench can't take a new unit that doesn't merge.
	for (int i = 3; i < BENCH_SLOTS; i++) {
		give(&p, &pool, 9, WHERE_BENCH, i, 1);
	}
	CHECK_EQ(benchUsed(&p), BENCH_SLOTS);
	stock(&p, &pool, 3, 2);
	p.gold = 20;
	CHECK_EQ(shopBuy(&p, &pool, &gData, 3), 0);
	CHECK_EQ(p.gold, 20);
	CHECK_EQ(p.shop[3], 2);
	CHECK(conserved(&pool, &p, 1));
}

static void testMerge()
{
	Pool pool;
	Player p;
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	p.gold = 100;

	// Three 1 stars of one type make a 2 star; the two extra bench slots are freed.
	for (int n = 0; n < 3; n++) {
		stock(&p, &pool, n, 0);
	}
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 1), 1);
	CHECK_EQ(benchUsed(&p), 2);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 2), 1);
	CHECK_EQ(benchUsed(&p), 1);
	CHECK_EQ(p.bench[0].type, 0);
	CHECK_EQ(p.bench[0].stars, 2);
	CHECK_EQ(p.gold, 97);
	CHECK(conserved(&pool, &p, 1));

	// Different types never merge together.
	stock(&p, &pool, 0, 0);
	stock(&p, &pool, 1, 1);
	stock(&p, &pool, 2, 1);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 1), 1);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 2), 1);
	CHECK_EQ(benchUsed(&p), 4);
	CHECK(conserved(&pool, &p, 1));

	// Different star levels never merge together.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	give(&p, &pool, 2, WHERE_BENCH, 0, 2);
	give(&p, &pool, 2, WHERE_BENCH, 1, 1);
	stock(&p, &pool, 0, 2);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(benchUsed(&p), 3);
	CHECK(conserved(&pool, &p, 1));

	// The merged unit keeps the board copy's place, and the freed bench slots are empty.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	p.level = 5;
	give(&p, &pool, 3, WHERE_BOARD, 10, 1);
	give(&p, &pool, 3, WHERE_BENCH, 4, 1);
	stock(&p, &pool, 0, 3);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(p.board[10].type, 3);
	CHECK_EQ(p.board[10].stars, 2);
	CHECK_EQ(benchUsed(&p), 0);
	CHECK_EQ(boardCount(&p), 1);
	CHECK(conserved(&pool, &p, 1));

	// A full bench still merges: the bought copy needs no slot.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	give(&p, &pool, 0, WHERE_BENCH, 0, 1);
	give(&p, &pool, 0, WHERE_BENCH, 1, 1);
	for (int i = 2; i < BENCH_SLOTS; i++) {
		give(&p, &pool, 9, WHERE_BENCH, i, 1);
	}
	stock(&p, &pool, 0, 0);
	CHECK_EQ(benchUsed(&p), BENCH_SLOTS);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(p.gold, 99);
	CHECK_EQ(p.bench[0].type, 0);
	CHECK_EQ(p.bench[0].stars, 2);
	CHECK_EQ(p.bench[1].type, NONE);
	CHECK_EQ(benchUsed(&p), BENCH_SLOTS - 1);
	CHECK(conserved(&pool, &p, 1));

	// A full bench with the merge copies on the board and bench.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	p.level = 3;
	give(&p, &pool, 0, WHERE_BOARD, 7, 1);
	give(&p, &pool, 0, WHERE_BENCH, 8, 1);
	for (int i = 0; i < 8; i++) {
		give(&p, &pool, 9, WHERE_BENCH, i, 1);
	}
	stock(&p, &pool, 0, 0);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(p.board[7].stars, 2);
	CHECK_EQ(p.bench[8].type, NONE);
	CHECK(conserved(&pool, &p, 1));

	// Cascade: two 2 stars plus a new pair completing a third 2 star makes a 3 star.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	give(&p, &pool, 2, WHERE_BENCH, 0, 2);
	give(&p, &pool, 2, WHERE_BENCH, 1, 2);
	give(&p, &pool, 2, WHERE_BENCH, 2, 1);
	give(&p, &pool, 2, WHERE_BENCH, 3, 1);
	stock(&p, &pool, 0, 2);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(benchUsed(&p), 1);
	CHECK_EQ(p.bench[0].type, 2);
	CHECK_EQ(p.bench[0].stars, 3);
	CHECK(conserved(&pool, &p, 1));

	// Cascade with a full bench.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	give(&p, &pool, 2, WHERE_BENCH, 0, 2);
	give(&p, &pool, 2, WHERE_BENCH, 1, 2);
	give(&p, &pool, 2, WHERE_BENCH, 2, 1);
	give(&p, &pool, 2, WHERE_BENCH, 3, 1);
	for (int i = 4; i < BENCH_SLOTS; i++) {
		give(&p, &pool, 9, WHERE_BENCH, i, 1);
	}
	stock(&p, &pool, 0, 2);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(benchUsed(&p), BENCH_SLOTS - 3);
	CHECK_EQ(p.bench[0].stars, 3);
	CHECK(conserved(&pool, &p, 1));

	// Buying nine copies one by one walks all the way to a 3 star.
	playerInit(&p, 0, 0);
	poolInit(&pool, &gData);
	p.gold = 100;
	Rng rng;
	rngSeed(&rng, 1);
	for (int n = 0; n < 9; n++) {
		stock(&p, &pool, 0, 6);
		CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
		CHECK(conserved(&pool, &p, 1));
	}
	CHECK_EQ(benchUsed(&p), 1);
	CHECK_EQ(p.bench[0].stars, 3);
	CHECK_EQ(p.gold, 100 - 9 * 4);

	// A 3 star never merges further: a tenth copy just sits beside it.
	stock(&p, &pool, 0, 6);
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK_EQ(benchUsed(&p), 2);
	CHECK(conserved(&pool, &p, 1));
}

static void testSell()
{
	Pool pool;
	Player p;
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	p.level = 4;

	// A 1 star refunds its cost and returns one copy.
	give(&p, &pool, 4, WHERE_BENCH, 0, 1); // 3 cost
	CHECK_EQ(pool.left[4], kPoolSize[2] - 1);
	CHECK(unitSell(&p, &pool, &gData, WHERE_BENCH, 0) > 0);
	CHECK_EQ(p.gold, 3);
	CHECK_EQ(pool.left[4], kPoolSize[2]);
	CHECK_EQ(p.bench[0].type, NONE);
	CHECK_EQ(p.bench[0].stars, 0);

	// A 2 star refunds cost * 3 and returns 3 copies.
	give(&p, &pool, 6, WHERE_BOARD, 5, 2); // 4 cost
	CHECK(unitSell(&p, &pool, &gData, WHERE_BOARD, 5) > 0);
	CHECK_EQ(p.gold, 3 + 12);
	CHECK_EQ(pool.left[6], kPoolSize[3]);
	CHECK_EQ(boardCount(&p), 0);

	// A 3 star refunds cost * 9 and returns 9 copies.
	give(&p, &pool, 0, WHERE_BENCH, 8, 3); // 1 cost
	CHECK_EQ(pool.left[0], kPoolSize[0] - 9);
	CHECK(unitSell(&p, &pool, &gData, WHERE_BENCH, 8) > 0);
	CHECK_EQ(p.gold, 15 + 9);
	CHECK_EQ(pool.left[0], kPoolSize[0]);
	CHECK(conserved(&pool, &p, 1));

	// Empty and out of range slots do nothing.
	CHECK_EQ(unitSell(&p, &pool, &gData, WHERE_BENCH, 0), 0);
	CHECK_EQ(unitSell(&p, &pool, &gData, WHERE_BENCH, BENCH_SLOTS), 0);
	CHECK_EQ(unitSell(&p, &pool, &gData, WHERE_BOARD, -1), 0);
	CHECK_EQ(unitSell(&p, &pool, &gData, WHERE_BOARD, SIDE_HEXES), 0);
	CHECK_EQ(p.gold, 24);
	CHECK(conserved(&pool, &p, 1));

	// Buy then sell a 1 star costs nothing net.
	stock(&p, &pool, 0, 8); // 5 cost
	int gold = p.gold;
	CHECK_EQ(shopBuy(&p, &pool, &gData, 0), 1);
	CHECK(unitSell(&p, &pool, &gData, WHERE_BENCH, 0) > 0);
	CHECK_EQ(p.gold, gold);
	CHECK(conserved(&pool, &p, 1));
}

static void testReturnUnits()
{
	Pool pool;
	Player p;
	Rng rng;
	rngSeed(&rng, 4);
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	give(&p, &pool, 1, WHERE_BOARD, 0, 2);
	give(&p, &pool, 3, WHERE_BENCH, 0, 1);
	give(&p, &pool, 5, WHERE_BENCH, 1, 3);
	shopRoll(&p, &pool, &gData, &rng);
	CHECK(conserved(&pool, &p, 1));
	playerReturnUnits(&p, &pool);
	CHECK_EQ(boardCount(&p), 0);
	CHECK_EQ(benchUsed(&p), 0);
	for (int i = 0; i < SHOP_SLOTS; i++) {
		CHECK_EQ(p.shop[i], NONE);
	}
	for (int t = 0; t < FIXTURE_TYPES; t++) {
		CHECK_EQ(pool.left[t], kPoolSize[costOfType(t) - 1]);
	}
}

static void testMove()
{
	Pool pool;
	Player p;
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	p.level = 2;
	give(&p, &pool, 0, WHERE_BENCH, 0, 1);
	give(&p, &pool, 1, WHERE_BENCH, 1, 1);
	give(&p, &pool, 2, WHERE_BENCH, 2, 1);

	// Bench to an empty board hex.
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 0, WHERE_BOARD, 12), 1);
	CHECK_EQ(p.board[12].type, 0);
	CHECK_EQ(p.bench[0].type, NONE);
	CHECK_EQ(boardCount(&p), 1);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 1, WHERE_BOARD, 20), 1);
	CHECK_EQ(boardCount(&p), 2);

	// At the cap a third unit can't step on, but a swap is fine.
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 2, WHERE_BOARD, 3), 0);
	CHECK_EQ(p.bench[2].type, 2);
	CHECK_EQ(p.board[3].type, NONE);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 2, WHERE_BOARD, 12), 1);
	CHECK_EQ(p.board[12].type, 2);
	CHECK_EQ(p.bench[2].type, 0);
	CHECK_EQ(boardCount(&p), 2);

	// Moving within the board is always fine at the cap.
	CHECK_EQ(unitMove(&p, WHERE_BOARD, 12, WHERE_BOARD, 27), 1);
	CHECK_EQ(p.board[27].type, 2);
	CHECK_EQ(p.board[12].type, NONE);
	CHECK_EQ(boardCount(&p), 2);

	// Board to an empty bench slot, and swapping two bench slots.
	CHECK_EQ(unitMove(&p, WHERE_BOARD, 27, WHERE_BENCH, 5), 1);
	CHECK_EQ(p.bench[5].type, 2);
	CHECK_EQ(boardCount(&p), 1);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 5, WHERE_BENCH, 2), 1);
	CHECK_EQ(p.bench[5].type, 0);
	CHECK_EQ(p.bench[2].type, 2);

	// With room again, a bench unit can step on.
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 2, WHERE_BOARD, 3), 1);
	CHECK_EQ(boardCount(&p), 2);

	// Stars travel with the unit.
	give(&p, &pool, 7, WHERE_BOARD, 0, 2);
	p.level = 3;
	CHECK_EQ(unitMove(&p, WHERE_BOARD, 0, WHERE_BENCH, 8), 1);
	CHECK_EQ(p.bench[8].type, 7);
	CHECK_EQ(p.bench[8].stars, 2);

	// Nothing to move, same slot, out of range.
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 7, WHERE_BOARD, 6), 0);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 8, WHERE_BENCH, 8), 0);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, BENCH_SLOTS, WHERE_BOARD, 0), 0);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 8, WHERE_BOARD, SIDE_HEXES), 0);
	CHECK_EQ(unitMove(&p, WHERE_BOARD, -1, WHERE_BENCH, 0), 0);
	CHECK_EQ(unitMove(&p, WHERE_BENCH, 8, 7, 0), 0);
	CHECK(conserved(&pool, &p, 1));
}

static void testXp()
{
	Player p;
	playerInit(&p, 0, 0);
	CHECK_EQ(p.level, 1);
	addXp(&p, 1);
	CHECK_EQ(p.level, 1);
	CHECK_EQ(p.xp, 1);
	addXp(&p, 1);
	CHECK_EQ(p.level, 2);
	CHECK_EQ(p.xp, 0);

	// Leftover XP carries over, and several levels can go at once.
	addXp(&p, 3); // 2 -> 3 needs 2
	CHECK_EQ(p.level, 3);
	CHECK_EQ(p.xp, 1);
	addXp(&p, 20); // 3 needs 6, 4 needs 10: 21 - 16 = 5 left, level 5
	CHECK_EQ(p.level, 5);
	CHECK_EQ(p.xp, 5);
	addXp(&p, 0);
	addXp(&p, -5);
	CHECK_EQ(p.level, 5);
	CHECK_EQ(p.xp, 5);

	// The curve from level 1 to 9 costs 2+2+6+10+20+36+48+72 = 196 XP.
	playerInit(&p, 0, 0);
	addXp(&p, 195);
	CHECK_EQ(p.level, 8);
	CHECK_EQ(p.xp, 71);
	addXp(&p, 1);
	CHECK_EQ(p.level, 9);
	CHECK_EQ(p.xp, 0);
	addXp(&p, 500);
	CHECK_EQ(p.level, MAX_LEVEL);
	CHECK_EQ(p.xp, 0);

	// Buying XP: 4 gold for 4 XP.
	playerInit(&p, 0, 0);
	p.gold = 3;
	CHECK_EQ(buyXp(&p), 0);
	CHECK_EQ(p.gold, 3);
	CHECK_EQ(p.xp, 0);
	p.gold = 10;
	CHECK_EQ(buyXp(&p), 1);
	CHECK_EQ(p.gold, 6);
	CHECK_EQ(p.level, 3); // 4 XP: 2 + 2
	CHECK_EQ(p.xp, 0);
	CHECK_EQ(buyXp(&p), 1);
	CHECK_EQ(p.gold, 2);
	CHECK_EQ(p.level, 3);
	CHECK_EQ(p.xp, 4);
	CHECK_EQ(buyXp(&p), 0);

	// A level below 1 is repaired instead of indexing kXpToNext[-1].
	playerInit(&p, 0, 0);
	p.level = 0;
	addXp(&p, 1);
	CHECK_EQ(p.level, 1);
	CHECK_EQ(p.xp, 1);

	// At max level it refuses and keeps the gold.
	p.level = MAX_LEVEL;
	p.xp    = 0;
	p.gold  = 50;
	CHECK_EQ(buyXp(&p), 0);
	CHECK_EQ(p.gold, 50);
}

static void testIncome()
{
	Player p;
	playerInit(&p, 0, 0);

	// Base income by round.
	CHECK_EQ(baseIncome(1, 1), 2);
	CHECK_EQ(baseIncome(1, 2), 3);
	CHECK_EQ(baseIncome(1, 3), 4);
	CHECK_EQ(baseIncome(1, 4), 5);
	CHECK_EQ(baseIncome(2, 1), 5);
	CHECK_EQ(baseIncome(2, 2), 5);
	CHECK_EQ(baseIncome(7, 7), 5);
	CHECK_EQ(roundIncomeAt(&p, 1, 1), 2);
	CHECK_EQ(roundIncomeAt(&p, 1, 2), 3);
	CHECK_EQ(roundIncomeAt(&p, 1, 3), 4);
	CHECK_EQ(roundIncomeAt(&p, 2, 1), 5);
	CHECK_EQ(roundIncome(&p), 5);

	// Interest: 1 per 10 gold, capped at 5.
	const int gold[] = { 0, 9, 10, 19, 20, 49, 50, 51, 99, 500 };
	const int want[] = { 0, 0, 1, 1, 2, 4, 5, 5, 5, 5 };
	for (int i = 0; i < 10; i++) {
		p.gold = gold[i];
		CHECK_EQ(roundIncome(&p), 5 + want[i]);
		CHECK_EQ(roundIncomeAt(&p, 1, 1), 2 + want[i]);
	}

	// Streak bonus, for wins and losses alike.
	p.gold = 0;
	const int streak[] = { 0, 1, 2, 3, 4, 5, 6, 9 };
	const int bonus[]  = { 0, 0, 1, 1, 2, 3, 3, 3 };
	for (int i = 0; i < 8; i++) {
		p.streak = streak[i];
		CHECK_EQ(roundIncome(&p), 5 + bonus[i]);
		p.streak = -streak[i];
		CHECK_EQ(roundIncome(&p), 5 + bonus[i]);
	}

	// All three parts together.
	p.gold   = 37;
	p.streak = -4;
	CHECK_EQ(roundIncome(&p), 5 + 3 + 2);
	p.streak = 7;
	p.gold   = 120;
	CHECK_EQ(roundIncomeAt(&p, 1, 3), 4 + 5 + 3);

	// Negative gold never happens, but it must not divide a negative.
	p.gold   = -5;
	p.streak = 0;
	CHECK_EQ(roundIncome(&p), 5);
}

static void testBoardCap()
{
	Pool pool;
	Player p;
	poolInit(&pool, &gData);
	playerInit(&p, 0, 0);
	// Level 1 fields one unit, level 3 fields three.
	for (int i = 0; i < 4; i++) {
		give(&p, &pool, i, WHERE_BENCH, i, 1);
	}
	int ok = 0;
	for (int i = 0; i < 4; i++) {
		ok += unitMove(&p, WHERE_BENCH, i, WHERE_BOARD, i);
	}
	CHECK_EQ(ok, 1);
	CHECK_EQ(boardCount(&p), 1);
	addXp(&p, 4); // level 3
	ok = 0;
	for (int i = 0; i < 4; i++) {
		ok += unitMove(&p, WHERE_BENCH, i, WHERE_BOARD, 10 + i);
	}
	CHECK_EQ(p.level, 3);
	CHECK_EQ(boardCount(&p), 3);
	CHECK_EQ(ok, 2);
}

// Random play by two players over one pool: copies are never created or lost.
static void testFuzz()
{
	for (unsigned int seed = 1; seed <= 20; seed++) {
		Pool pool;
		Player ps[2];
		Rng rng;
		rngSeed(&rng, seed);
		poolInit(&pool, &gData);
		playerInit(&ps[0], 0, 0);
		playerInit(&ps[1], 1, BOT_STANDARD);
		for (int step = 0; step < 600; step++) {
			Player* p = &ps[rngRange(&rng, 2)];
			p->gold += rngRange(&rng, 6);
			switch (rngRange(&rng, 9)) {
			case 0:
				shopRoll(p, &pool, &gData, &rng);
				break;
			case 1:
				shopReroll(p, &pool, &gData, &rng);
				break;
			case 2:
			case 3:
				shopBuy(p, &pool, &gData, rngRange(&rng, SHOP_SLOTS));
				break;
			case 4:
				unitSell(p, &pool, &gData, rngRange(&rng, 2), rngRange(&rng, SIDE_HEXES));
				break;
			case 5:
				unitMove(p, rngRange(&rng, 2), rngRange(&rng, SIDE_HEXES), rngRange(&rng, 2), rngRange(&rng, SIDE_HEXES));
				break;
			case 6:
				buyXp(p);
				break;
			case 7:
				p->shopLocked = (unsigned char)rngRange(&rng, 2);
				break;
			default:
				if (rngRange(&rng, 10) == 0) {
					playerReturnUnits(p, &pool);
				}
				break;
			}
			CHECK(conserved(&pool, ps, 2));
			CHECK(p->gold >= 0);
			for (int t = 0; t < FIXTURE_TYPES; t++) {
				CHECK(pool.left[t] <= kPoolSize[costOfType(t) - 1]);
			}
		}
	}
}

int main()
{
	setupFixture();
	testTables();
	testPoolInit();
	testPlayerInit();
	testRoll();
	testRollWeights();
	testFallback();
	testLock();
	testReroll();
	testBuy();
	testMerge();
	testSell();
	testReturnUnits();
	testMove();
	testXp();
	testIncome();
	testBoardCap();
	testFuzz();
	return ab_test_result();
}
