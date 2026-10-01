// Tests for ab_game.cpp, ab_bot.cpp and the run tables of ab_data.cpp: the roguelite
// run (docs/autobattler/ROGUELITE.md). Whole runs, acts, enemy comps, lives, the shop
// phase, relics and augments, determinism and the self-play presets. Uses defaultData().

#include "ab_test.h"

#include "autobattler/ab_core.h"

#include <stdio.h>
#include <string.h>

using namespace ab;

namespace {

const Data* data() { return defaultData(); }

const RunData* rdata() { return defaultRunData(); }

// Finds a unit type by its Pikmin 2 enemyId.
int typeOf(int enemyId)
{
	for (int i = 0; i < data()->unitCount; i++) {
		if (data()->units[i].enemyId == enemyId) {
			return i;
		}
	}
	return NONE;
}

int copiesOf(int stars)
{
	int n = 1;
	for (int s = 1; s < stars; s++) {
		n *= 3;
	}
	return n;
}

// Copies of every unit type in the pool and in the player's hands, as 1 star copies.
void copiesHeld(const Run* r, int held[MAX_UNIT_TYPES])
{
	for (int t = 0; t < MAX_UNIT_TYPES; t++) {
		held[t] = r->pool.left[t];
	}
	const Player* p = &r->player;
	for (int h = 0; h < SIDE_HEXES; h++) {
		if (p->board[h].type >= 0) {
			held[(int)p->board[h].type] += copiesOf(p->board[h].stars);
		}
	}
	for (int b = 0; b < BENCH_SLOTS; b++) {
		if (p->bench[b].type >= 0) {
			held[(int)p->bench[b].type] += copiesOf(p->bench[b].stars);
		}
	}
	for (int k = 0; k < SHOP_SLOTS; k++) {
		if (p->shop[k] >= 0) {
			held[(int)p->shop[k]]++;
		}
	}
}

int conserved(const Run* r)
{
	int held[MAX_UNIT_TYPES];
	copiesHeld(r, held);
	for (int t = 0; t < r->data->unitCount; t++) {
		if (held[t] != kPoolSize[r->data->units[t].cost - 1]) {
			return 0;
		}
	}
	return 1;
}

int benchCount(const Player* p)
{
	int n = 0;
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type >= 0) {
			n++;
		}
	}
	return n;
}

void clearUnits(Player* p)
{
	for (int i = 0; i < SIDE_HEXES; i++) {
		p->board[i].type  = NONE;
		p->board[i].stars = 0;
	}
	for (int i = 0; i < BENCH_SLOTS; i++) {
		p->bench[i].type  = NONE;
		p->bench[i].stars = 0;
	}
}

// Empties board, bench and shop, returning the copies to the pool so the books still balance.
void returnUnits(Run* r) { playerReturnUnits(&r->player, &r->pool); }

// Every unit type at 3 stars on the board: beats anything the tables can field. The copies
// come from nowhere, so the pool's books don't balance after this.
void giveMightyBoard(Run* r)
{
	clearUnits(&r->player);
	r->player.level = MAX_LEVEL;
	static const int kIds[MAX_LEVEL] = { 53, 94, 69, 95, 55, 53, 94, 69, 95 };
	for (int i = 0; i < MAX_LEVEL; i++) {
		r->player.board[21 + i % 7 + (i / 7) * -7].type  = (signed char)typeOf(kIds[i]);
		r->player.board[21 + i % 7 + (i / 7) * -7].stars = 3;
	}
}

// The invariants that hold at every step of a run.
int sane(const Run* r)
{
	const Player* p = &r->player;
	int ok = 1;
	ok &= p->gold >= 0;
	ok &= p->level >= 1 && p->level <= MAX_LEVEL;
	ok &= boardCount(p) <= p->level;
	ok &= r->lives >= 0 && r->lives <= 2;
	ok &= r->relicCount >= 0 && r->relicCount <= MAX_RELICS;
	ok &= r->augmentCount >= 0 && r->augmentCount <= MAX_AUGMENTS;
	ok &= r->act >= 0 && r->act < r->actCount;
	ok &= r->node >= 0 && r->node <= r->nodeCount;
	ok &= conserved(r) ? 1 : 0;
	for (int i = 0; i < r->relicCount; i++) {
		for (int j = i + 1; j < r->relicCount; j++) {
			ok &= r->relics[i] != r->relics[j];
		}
	}
	return ok;
}

// ---------------------------------------------------------------------------
// Tables
// ---------------------------------------------------------------------------

void testTables()
{
	const RunData* rd = rdata();
	CHECK(rd->relicCount >= 12 && rd->relicCount <= MAX_RELICS);
	CHECK(rd->augmentCount >= 8 && rd->augmentCount <= 2 * MAX_RELICS); // Run::augments only holds what was taken
	for (int i = 0; i < rd->relicCount; i++) {
		const PerkDef* p = &rd->relics[i];
		CHECK(p->name != 0 && p->text != 0);
		CHECK(p->price > 0);
		CHECK(p->bonus != BONUS_NONE || p->econ != ECON_NONE || p->instantGold > 0 || p->instantXp > 0);
		CHECK(p->bonus < BONUS_COUNT && p->econ < ECON_COUNT);
		CHECK(p->trait == TRAIT_NONE || p->trait < data()->traitCount);
		if (p->bonus == BONUS_RESIST_ELEM) {
			CHECK(p->element > ELEM_NONE && p->element < ELEM_COUNT);
		}
	}
	for (int i = 0; i < rd->augmentCount; i++) {
		const PerkDef* p = &rd->augments[i];
		CHECK(p->name != 0 && p->text != 0);
		CHECK_EQ(p->price, 0);
		CHECK(p->bonus != BONUS_NONE || p->econ != ECON_NONE || p->instantGold > 0 || p->instantXp > 0);
	}
	// A power boost and an income boost both exist among the augments.
	int power = 0;
	int income = 0;
	for (int i = 0; i < rd->augmentCount; i++) {
		power += rd->augments[i].bonus != BONUS_NONE;
		income += rd->augments[i].econ != ECON_NONE || rd->augments[i].instantGold > 0 || rd->augments[i].instantXp > 0;
	}
	CHECK(power >= 4 && income >= 2);

	// Templates: 4-6 normal ones per act, one boss per act, at least one elite per act.
	int normal[MAX_ACTS] = { 0, 0, 0 };
	int elite[MAX_ACTS]  = { 0, 0, 0 };
	int boss[MAX_ACTS]   = { 0, 0, 0 };
	for (int t = 0; t < rd->templateCount; t++) {
		const EnemyTemplate* tp = &rd->templates[t];
		CHECK(tp->name != 0);
		CHECK(tp->act < MAX_ACTS);
		CHECK(tp->kind <= COMBAT_BOSS);
		CHECK(tp->theme < data()->traitCount);
		CHECK(tp->slotCount >= 4 && tp->slotCount <= MAX_TEMPLATE_SLOTS);
		if (tp->kind == COMBAT_NORMAL) {
			normal[tp->act]++;
		} else if (tp->kind == COMBAT_ELITE) {
			elite[tp->act]++;
		} else {
			boss[tp->act]++;
		}
		int fixed = 0;
		for (int s = 0; s < tp->slotCount; s++) {
			const TemplateSlot* sl = &tp->slots[s];
			CHECK(sl->role <= SLOT_BACK);
			CHECK(sl->col < BOARD_COLS);
			CHECK(sl->count >= 1 && sl->count <= SLOT_CANDIDATES);
			fixed += sl->fixed;
			if (sl->fixed) {
				CHECK(sl->stars >= 1 && sl->stars <= MAX_STARS);
				CHECK_EQ(sl->count, 1);
			}
			for (int k = 0; k < SLOT_CANDIDATES; k++) {
				if (k < sl->count) {
					CHECK(typeOf(sl->candidates[k]) != NONE); // the unit exists in the data
					// no duplicate candidates in a slot
					for (int j = 0; j < k; j++) {
						CHECK(sl->candidates[j] != sl->candidates[k]);
					}
				} else {
					CHECK_EQ(sl->candidates[k], 0); // a wrong count would hide a candidate
				}
			}
		}
		CHECK_EQ(fixed, tp->kind == COMBAT_BOSS ? 1 : 0);
		CHECK(tp->rule.kind == ABIL_NONE || tp->rule.kind == ABIL_SHIELD || tp->rule.kind == ABIL_STUN || tp->rule.kind == ABIL_BURN);
		if (tp->kind == COMBAT_BOSS) {
			CHECK(tp->rule.kind != ABIL_NONE);
		}
	}
	for (int a = 0; a < MAX_ACTS; a++) {
		CHECK(normal[a] >= 4 && normal[a] <= 6);
		CHECK(elite[a] >= 1);
		CHECK_EQ(boss[a], 1);
	}

	const RunTuning* tu = rd->tuning;
	CHECK_EQ(tu->lives, 2);
	CHECK(tu->startGold > 0 && tu->startLevel >= 1);
	for (int a = 0; a + 1 < MAX_ACTS; a++) {
		CHECK(tu->acts[a + 1].income >= tu->acts[a].income);
		CHECK(tu->acts[a + 1].budgetBase > tu->acts[a].budgetBase + 4 * tu->acts[a].budgetStep); // each act starts above the last one's normal combats
	}

	// Points rise with cost and stars.
	for (int c = 1; c < MAX_COST; c++) {
		CHECK(unitPoints(c + 1, 1) > unitPoints(c, 1));
	}
	for (int c = 1; c <= MAX_COST; c++) {
		CHECK(unitPoints(c, 2) > unitPoints(c, 1));
		CHECK(unitPoints(c, 3) > unitPoints(c, 2));
	}
}

// ---------------------------------------------------------------------------
// Act maps
// ---------------------------------------------------------------------------

void testMaps()
{
	int shapes[3]   = { 0, 0, 0 }; // (9 nodes, 5 combats), (10, 5), (10, 6)
	int elites[3]   = { 0, 0, 0 };
	int kindSeen[NODE_KIND_COUNT];
	memset(kindSeen, 0, sizeof(kindSeen));
	for (unsigned int seed = 1; seed <= 400; seed++) {
		for (int act = 0; act < MAX_ACTS; act++) {
			Node nodes[MAX_NODES];
			int n = actMapGenerate(seed, act, nodes);
			CHECK(n == 9 || n == 10);
			int combats = 0;
			int enc     = 0;
			int has[NODE_KIND_COUNT];
			memset(has, 0, sizeof(has));
			int eliteCount = 0;
			int ordinal    = 0;
			int inRow      = 0;
			for (int i = 0; i < n; i++) {
				CHECK(nodes[i].kind < NODE_KIND_COUNT);
				has[nodes[i].kind]++;
				kindSeen[nodes[i].kind]++;
				if (nodes[i].kind <= NODE_BOSS) {
					combats++;
					CHECK_EQ(nodes[i].combat, ordinal);
					ordinal++;
					eliteCount += nodes[i].kind == NODE_ELITE;
					inRow = 0;
				} else {
					enc++;
					inRow++;
					CHECK(inRow <= 2);
				}
			}
			CHECK(combats == 5 || combats == 6);
			CHECK(enc == 4 || enc == 5);
			CHECK_EQ(combats + enc, n);
			CHECK_EQ(nodes[n - 1].kind, NODE_BOSS);
			CHECK_EQ(has[NODE_BOSS], 1);
			CHECK(has[NODE_RELIC] >= 1 && has[NODE_GIFT] >= 1 && has[NODE_GAMBLE] >= 1 && has[NODE_TRAINING] >= 1);
			CHECK(eliteCount >= 1 && eliteCount <= 2);
			CHECK(nodes[0].kind == NODE_COMBAT || act > 0); // the first node of the first act is a plain combat
			CHECK(nodes[0].kind != NODE_ELITE);
			shapes[combats == 6 ? 2 : (n == 10 ? 1 : 0)]++;
			elites[eliteCount]++;

			// The same seed gives the same map.
			Node again[MAX_NODES];
			CHECK_EQ(actMapGenerate(seed, act, again), n);
			for (int i = 0; i < n; i++) {
				CHECK(again[i].kind == nodes[i].kind && again[i].combat == nodes[i].combat);
			}
		}
	}
	CHECK(shapes[0] > 100 && shapes[1] > 100 && shapes[2] > 100);
	for (int k = 0; k < NODE_KIND_COUNT; k++) {
		CHECK(kindSeen[k] > 0);
	}
	CHECK(elites[2] > 0); // later acts with six combats have two elites
}

// ---------------------------------------------------------------------------
// Enemy comps
// ---------------------------------------------------------------------------

void checkComp(const EnemyComp* e, int kind, int act)
{
	const RunTuning* tu = rdata()->tuning;
	CHECK(e->count >= 1 && e->count <= MAX_ENEMY_UNITS);
	CHECK(e->count <= tu->acts[act].maxUnits);
	CHECK_EQ(e->kind, kind);
	CHECK(e->templateIndex >= 0 && e->templateIndex < rdata()->templateCount);
	CHECK_EQ(rdata()->templates[e->templateIndex].kind, kind);
	CHECK_EQ(rdata()->templates[e->templateIndex].act, act);
	unsigned char used[HEXES];
	memset(used, 0, sizeof(used));
	int points = 0;
	int bosses = 0;
	for (int i = 0; i < e->count; i++) {
		const EnemyUnit* u = &e->units[i];
		CHECK(u->type >= 0 && u->type < data()->unitCount); // exists in the data
		CHECK(u->stars >= 1 && u->stars <= MAX_STARS);
		CHECK(u->hex >= 0 && u->hex < SIDE_HEXES);
		CHECK(hexRow(u->hex) >= 1 && hexRow(u->hex) <= 3); // the enemy's own rows 1-3, never row 0
		int combatHex = hexMirror(u->hex);
		CHECK(combatHex >= SIDE_HEXES && combatHex < HEXES); // side 1's half
		CHECK_EQ(used[combatHex], 0); // unique
		used[combatHex] = 1;
		points += unitPoints(data()->units[u->type].cost, u->stars);
		bosses += u->boss;
	}
	CHECK_EQ(points, e->points);
	CHECK_EQ(bosses, kind == COMBAT_BOSS ? 1 : 0);
	if (kind != COMBAT_BOSS) {
		CHECK(e->points <= e->budget);
	}
}

void testEnemies()
{
	const RunData* rd = rdata();
	long pointsSum[MAX_ACTS][6];
	long pointsN[MAX_ACTS][6];
	memset(pointsSum, 0, sizeof(pointsSum));
	memset(pointsN, 0, sizeof(pointsN));
	int templatesSeen[64];
	memset(templatesSeen, 0, sizeof(templatesSeen));

	for (unsigned int seed = 1; seed <= 300; seed++) {
		for (int act = 0; act < MAX_ACTS; act++) {
			Node nodes[MAX_NODES];
			int n = actMapGenerate(seed, act, nodes);
			int bossSeen = 0;
			for (int i = 0; i < n; i++) {
				if (nodes[i].kind > NODE_BOSS) {
					continue;
				}
				EnemyComp a;
				EnemyComp b;
				enemyGenerate(data(), rd, seed, act, i, nodes[i].kind, &a);
				enemyGenerate(data(), rd, seed, act, i, nodes[i].kind, &b);
				checkComp(&a, nodes[i].kind, act);
				// Generating twice gives the same comp, byte for byte in what matters.
				CHECK_EQ(a.count, b.count);
				CHECK_EQ(a.templateIndex, b.templateIndex);
				CHECK_EQ(a.points, b.points);
				for (int u = 0; u < a.count; u++) {
					CHECK(a.units[u].type == b.units[u].type && a.units[u].stars == b.units[u].stars && a.units[u].hex == b.units[u].hex);
				}
				CHECK_EQ(a.budget, enemyBudget(rd, act, nodes[i].combat, nodes[i].kind));
				templatesSeen[a.templateIndex]++;
				if (nodes[i].kind == COMBAT_BOSS) {
					bossSeen++;
				}
				if (nodes[i].kind == COMBAT_NORMAL && nodes[i].combat < 6) {
					pointsSum[act][nodes[i].combat] += a.points;
					pointsN[act][nodes[i].combat]++;
				}
			}
			CHECK_EQ(bossSeen, 1);
		}
	}

	// Budgets grow within an act and from act to act: the same holds for what is spent, on average.
	for (int act = 0; act < MAX_ACTS; act++) {
		for (int o = 0; o + 1 < 4; o++) {
			CHECK(pointsN[act][o] > 0 && pointsN[act][o + 1] > 0);
			CHECK(pointsSum[act][o] * pointsN[act][o + 1] < pointsSum[act][o + 1] * pointsN[act][o]);
		}
	}
	for (int act = 0; act + 1 < MAX_ACTS; act++) {
		CHECK(pointsSum[act][3] * pointsN[act + 1][0] < pointsSum[act + 1][0] * pointsN[act][3]);
	}
	for (int t = 0; t < rd->templateCount; t++) {
		CHECK(templatesSeen[t] > 0); // every template shows up
	}
	CHECK_EQ(enemyBudget(rd, 0, 0, COMBAT_NORMAL), rd->tuning->acts[0].budgetBase);
	CHECK(enemyBudget(rd, 1, 2, COMBAT_ELITE) > enemyBudget(rd, 1, 2, COMBAT_NORMAL));
	CHECK(enemyBudget(rd, 1, 2, COMBAT_BOSS) > enemyBudget(rd, 1, 2, COMBAT_NORMAL));

	// The act's combats take different normal templates (no repeats within an act).
	for (unsigned int seed = 1; seed <= 50; seed++) {
		Node nodes[MAX_NODES];
		int n = actMapGenerate(seed, 1, nodes);
		int seen[64];
		memset(seen, 0, sizeof(seen));
		for (int i = 0; i < n; i++) {
			if (nodes[i].kind == NODE_COMBAT) {
				EnemyComp e;
				enemyGenerate(data(), rd, seed, 1, i, NODE_COMBAT, &e);
				CHECK_EQ(seen[e.templateIndex], 0);
				seen[e.templateIndex] = 1;
			}
		}
	}

	// A comp doesn't depend on the run's act count or on anything but (seed, act, node).
	for (unsigned int seed = 1; seed <= 20; seed++) {
		static Run r2;
		static Run r3;
		runStart(&r2, data(), seed, 2);
		runStart(&r3, data(), seed, 3);
		CHECK_EQ(r2.nodeCount, r3.nodeCount);
		for (int i = 0; i < r2.nodeCount; i++) {
			CHECK(r2.nodes[i].kind == r3.nodes[i].kind);
		}
	}
}

// ---------------------------------------------------------------------------
// Starting a run
// ---------------------------------------------------------------------------

void testStart()
{
	static Run r;
	for (int acts = 2; acts <= 3; acts++) {
		runStart(&r, data(), 7, acts);
		CHECK_EQ(r.actCount, acts);
		CHECK_EQ(r.phase, RUN_SHOP);
		CHECK_EQ(r.lives, 2);
		CHECK_EQ(r.act, 0);
		CHECK_EQ(r.node, 0);
		CHECK_EQ(r.attempt, 0);
		CHECK_EQ(r.player.gold, rdata()->tuning->startGold);
		CHECK_EQ(r.player.level, rdata()->tuning->startLevel);
		CHECK_EQ(benchCount(&r.player), 1);
		CHECK_EQ(boardCount(&r.player), 0);
		CHECK_EQ(data()->units[(int)r.player.bench[0].type].cost, 1); // the free 1-cost unit
		CHECK_EQ(r.relicCount, 0);
		CHECK_EQ(r.augmentCount, 0);
		CHECK_EQ(r.lastWinner, NONE);
		CHECK(conserved(&r));
		CHECK(sane(&r));
		int shopUnits = 0;
		for (int k = 0; k < SHOP_SLOTS; k++) {
			shopUnits += r.player.shop[k] >= 0;
		}
		CHECK_EQ(shopUnits, SHOP_SLOTS);
		CHECK(r.relicOffer[0] != NONE && r.relicOffer[1] != NONE && r.relicOffer[0] != r.relicOffer[1]);
		CHECK(runCurrentNode(&r) != 0);
		CHECK_EQ(runCurrentNode(&r)->kind, NODE_COMBAT);
	}
	// Out-of-range act counts are clamped.
	runStart(&r, data(), 7, 1);
	CHECK_EQ(r.actCount, 2);
	runStart(&r, data(), 7, 9);
	CHECK_EQ(r.actCount, 3);

	// Phase guards: only the right calls work in a phase.
	runStart(&r, data(), 7, 2);
	CHECK_EQ(runEnterNode(&r), 0);    // still in the shop
	CHECK_EQ(runChoose(&r, 0), 0);
	Combat idle;
	CHECK_EQ(runStartCombat(&r, &idle), 0); // not in RUN_COMBAT
	CHECK_EQ(runLeaveShop(&r), 1);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);
	CHECK_EQ(runLeaveShop(&r), 0);
	CHECK_EQ(runShopBuy(&r, 0), 0);
	CHECK_EQ(runShopReroll(&r), 0);
	CHECK_EQ(runShopBuyXp(&r), 0);
	CHECK_EQ(runShopBuyRelic(&r, 0), 0);
	CHECK_EQ(runShopRerollRelics(&r), 0);
	EnemyComp e;
	CHECK_EQ(runPreviewEnemy(&r, &e), 1); // a combat node can be previewed before it is entered
	checkComp(&e, COMBAT_NORMAL, 0);
	CHECK_EQ(runEnterNode(&r), 1);
	CHECK_EQ(r.phase, RUN_COMBAT);
	CHECK_EQ(runEnterNode(&r), 0);
	CHECK_EQ(runLeaveShop(&r), 0);
}

// ---------------------------------------------------------------------------
// Shop phase
// ---------------------------------------------------------------------------

void testShop()
{
	static Run r;
	runStart(&r, data(), 11, 2);
	r.player.gold = 100;

	// Buy: the unit goes to the bench for its cost.
	int slot = NONE;
	for (int k = 0; k < SHOP_SLOTS; k++) {
		if (r.player.shop[k] >= 0) {
			slot = k;
			break;
		}
	}
	int type = r.player.shop[slot];
	int cost = data()->units[type].cost;
	int bench = benchCount(&r.player);
	CHECK_EQ(runShopBuy(&r, slot), 1);
	CHECK_EQ(r.player.gold, 100 - cost);
	CHECK_EQ(benchCount(&r.player), bench + 1);
	CHECK_EQ(r.player.shop[slot], NONE);
	CHECK(conserved(&r));

	// Sell: refund and copies back to the pool.
	int left = r.pool.left[type];
	int gold = r.player.gold;
	int where = NONE;
	for (int b = 0; b < BENCH_SLOTS; b++) {
		if (r.player.bench[b].type == type) {
			where = b;
		}
	}
	CHECK(where != NONE);
	CHECK_EQ(runShopSell(&r, WHERE_BENCH, where), cost);
	CHECK_EQ(r.player.gold, gold + cost);
	CHECK_EQ(r.pool.left[type], left + 1);
	CHECK(conserved(&r));

	// Buy XP: 4 gold for 4 XP.
	int xp = r.player.xp;
	int level = r.player.level;
	gold = r.player.gold;
	CHECK_EQ(runShopBuyXp(&r), 1);
	CHECK_EQ(r.player.gold, gold - 4);
	CHECK(r.player.level > level || r.player.xp == xp + 4);

	// Reroll costs 2, or 1 with the Haggler's Badge, and works on the last gold then.
	gold = r.player.gold;
	CHECK_EQ(runRerollCost(&r), 2);
	CHECK_EQ(runShopReroll(&r), 1);
	CHECK_EQ(r.player.gold, gold - 2);
	CHECK(conserved(&r));
	int badge = NONE;
	for (int i = 0; i < rdata()->relicCount; i++) {
		if (rdata()->relics[i].econ == ECON_REROLL_DISCOUNT) {
			badge = i;
		}
	}
	CHECK(badge != NONE);
	r.relics[0]  = (short)badge;
	r.relicCount = 1;
	CHECK_EQ(runRerollCost(&r), 1);
	gold = r.player.gold;
	CHECK_EQ(runShopReroll(&r), 1);
	CHECK_EQ(r.player.gold, gold - 1);
	r.player.gold = 1;
	CHECK_EQ(runShopReroll(&r), 1);
	CHECK_EQ(r.player.gold, 0);
	CHECK_EQ(runShopReroll(&r), 0); // no gold
	CHECK_EQ(r.player.gold, 0);
	CHECK(conserved(&r));
	r.relicCount = 0;

	// Relic offers: two different relics the run doesn't own; buying one costs its price and owns it.
	runStart(&r, data(), 12, 2);
	r.player.gold = 100;
	int o0 = r.relicOffer[0];
	int o1 = r.relicOffer[1];
	CHECK(o0 != NONE && o1 != NONE && o0 != o1);
	int price = rdata()->relics[o0].price;
	CHECK_EQ(runShopBuyRelic(&r, 0), 1);
	CHECK_EQ(r.player.gold, 100 - price + rdata()->relics[o0].instantGold);
	CHECK_EQ(runHasRelic(&r, o0), 1);
	CHECK_EQ(r.relicCount, 1);
	CHECK_EQ(r.relicOffer[0], NONE);
	CHECK_EQ(runShopBuyRelic(&r, 0), 0); // sold
	CHECK_EQ(runShopBuyRelic(&r, 5), 0);
	gold = r.player.gold;
	CHECK_EQ(runShopRerollRelics(&r), 1);
	CHECK_EQ(r.player.gold, gold - rdata()->tuning->relicRerollCost);
	for (int i = 0; i < RELIC_OFFERS; i++) {
		CHECK(r.relicOffer[i] != o0); // an owned relic is never offered again
	}
	r.player.gold = 0;
	CHECK_EQ(runShopBuyRelic(&r, 1), 0);
	CHECK_EQ(runShopRerollRelics(&r), 0);
	CHECK_EQ(r.relicCount, 1);

	// Relic effects that are pure economy, through the shop calls.
	runStart(&r, data(), 13, 2);
	CHECK_EQ(runInterestCap(&r), 5);
	int piggy = NONE;
	for (int i = 0; i < rdata()->relicCount; i++) {
		if (rdata()->relics[i].econ == ECON_INTEREST_CAP) {
			piggy = i;
		}
	}
	r.relics[0]  = (short)piggy;
	r.relicCount = 1;
	CHECK_EQ(runInterestCap(&r), 5 + rdata()->relics[piggy].econValue);
	r.player.gold = 100;
	CHECK_EQ(runIncomeNow(&r, 0), rdata()->tuning->acts[0].income + 5 + rdata()->relics[piggy].econValue);
	r.relicCount = 0;
	CHECK_EQ(runIncomeNow(&r, 0), rdata()->tuning->acts[0].income + 5);
	CHECK_EQ(runIncomeNow(&r, 1), rdata()->tuning->acts[0].income + 5 + rdata()->tuning->winGold);
	r.player.gold = 9;
	CHECK_EQ(runIncomeNow(&r, 0), rdata()->tuning->acts[0].income);
	r.player.gold = 19;
	CHECK_EQ(runIncomeNow(&r, 0), rdata()->tuning->acts[0].income + 1);

	// Lock keeps the shop over a re-entry.
	runStart(&r, data(), 14, 2);
	signed char before[SHOP_SLOTS];
	for (int k = 0; k < SHOP_SLOTS; k++) {
		before[k] = r.player.shop[k];
	}
	runShopToggleLock(&r);
	CHECK_EQ(r.player.shopLocked, 1);
	runEnterShop(&r);
	for (int k = 0; k < SHOP_SLOTS; k++) {
		CHECK_EQ(r.player.shop[k], before[k]);
	}
	CHECK(conserved(&r));
	CHECK_EQ(r.player.shopLocked, 0); // the lock holds for one visit only
	runShopToggleLock(&r);
	CHECK_EQ(r.player.shopLocked, 1);
	runShopToggleLock(&r);
	CHECK_EQ(r.player.shopLocked, 0);
}

// ---------------------------------------------------------------------------
// Breadbug hoard: the family's mechanic lives in the run layer, not in combat
// ---------------------------------------------------------------------------

void testHoard()
{
	const Data* d = data();
	int hoard     = NONE;
	for (int t = 0; t < d->traitCount; t++) {
		if (d->traits[t].effect == EFFECT_HOARD) {
			hoard = t;
		}
	}
	CHECK(hoard != NONE);
	const TraitDef& tr = d->traits[hoard];
	CHECK_EQ(strcmp(tr.name, "Breadbug"), 0);
	CHECK_EQ(tr.bonus, BONUS_NONE); // the old team-wide starting mana is gone

	int types[MAX_UNIT_TYPES];
	int n = 0;
	for (int i = 0; i < d->unitCount; i++) {
		for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
			if (d->units[i].traits[k] == hoard) {
				types[n++] = i;
			}
		}
	}
	CHECK(n >= tr.thresholds[tr.tierCount - 1]);

	static Run r;
	const int act0 = rdata()->tuning->acts[0].income;
	runStart(&r, d, 31, 2);
	for (int h = 0; h < SIDE_HEXES; h++) {
		r.player.board[h].type  = NONE;
		r.player.board[h].stars = 0;
	}
	r.player.gold = 100; // interest 10, over the base cap of 5

	// No unit with the trait on the board: the base rules.
	CHECK_EQ(runInterestCap(&r), 5);
	CHECK_EQ(runIncomeNow(&r, 0), act0 + 5);
	CHECK_EQ(runIncomeNow(&r, 1), act0 + 5 + rdata()->tuning->winGold);

	// One to all of the types: the highest tier reached applies; copies of a type count once.
	for (int count = 1; count <= n; count++) {
		for (int h = 0; h < SIDE_HEXES; h++) {
			r.player.board[h].type  = NONE;
			r.player.board[h].stars = 0;
		}
		for (int i = 0; i < count; i++) {
			r.player.board[i].type       = (signed char)types[i];
			r.player.board[i].stars      = 1;
			r.player.board[10 + i].type  = (signed char)types[i]; // a second copy of each
			r.player.board[10 + i].stars = 1;
		}
		int tier  = traitTier(&tr, count);
		int gold  = tier == NONE ? 0 : tr.params[tier][0];
		int cap   = tier == NONE ? 0 : tr.params[tier][1];
		CHECK_EQ(runInterestCap(&r), 5 + cap);
		CHECK_EQ(runIncomeNow(&r, 0), act0 + 5 + cap);
		CHECK_EQ(runIncomeNow(&r, 1), act0 + 5 + cap + rdata()->tuning->winGold + gold);
	}

	// The top tier is worth something real, and a unit on the bench does not count.
	int topGold = tr.params[tr.tierCount - 1][0];
	int topCap  = tr.params[tr.tierCount - 1][1];
	CHECK(topGold + topCap > 0);
	CHECK(tr.params[tr.tierCount - 1][0] >= tr.params[0][0] && tr.params[tr.tierCount - 1][1] >= tr.params[0][1]);
	for (int h = 0; h < SIDE_HEXES; h++) {
		r.player.board[h].type = NONE;
	}
	r.player.bench[0].type  = (signed char)types[0];
	r.player.bench[0].stars = 1;
	CHECK_EQ(runInterestCap(&r), 5);

	// The payout after a combat matches the preview, with the board that fought it.
	runStart(&r, d, 33, 2);
	runLeaveShop(&r);
	runEnterNode(&r);
	for (int h = 0; h < SIDE_HEXES; h++) {
		r.player.board[h].type = NONE;
	}
	for (int i = 0; i < n && i < 3; i++) {
		r.player.board[21 + i].type  = (signed char)types[i];
		r.player.board[21 + i].stars = 3;
	}
	r.player.gold = 100;
	int winPay    = runIncomeNow(&r, 1);
	int lossPay   = runIncomeNow(&r, 0);
	int winner    = runResolveCombat(&r);
	CHECK_EQ(r.lastIncome, winner == 0 ? winPay : lossPay);
}

// ---------------------------------------------------------------------------
// Combat and the loss rules
// ---------------------------------------------------------------------------

// Leaves the start shop and enters the first node, which is a combat.
void toFirstCombat(Run* r, unsigned int seed, int acts)
{
	runStart(r, data(), seed, acts);
	runLeaveShop(r);
	runEnterNode(r);
}

void testLossRules()
{
	static Run r;
	toFirstCombat(&r, 21, 2);
	CHECK_EQ(r.phase, RUN_COMBAT);
	returnUnits(&r); // nothing on the board: a sure loss
	r.player.gold = 25;
	unsigned int seed0 = runCombatSeed(&r);
	EnemyComp first    = r.enemy;
	int xp             = r.player.xp;
	int level          = r.player.level;
	int winner         = runResolveCombat(&r);
	CHECK_EQ(winner, 1);
	CHECK_EQ(r.lives, 1);
	CHECK_EQ(r.attempt, 1);
	CHECK_EQ(r.stats.losses, 1);
	CHECK_EQ(r.lastWinner, 1);
	CHECK_EQ(r.lastKind, COMBAT_NORMAL);
	// A lost combat pays the full income (flat + interest), no win bonus, and the free XP.
	CHECK_EQ(r.lastIncome, rdata()->tuning->acts[0].income + 2);
	CHECK_EQ(r.lastInterest, 2);
	CHECK_EQ(r.player.gold, 25 + rdata()->tuning->acts[0].income + 2);
	CHECK(r.player.level > level || r.player.xp == xp + rdata()->tuning->freeXp);
	// The consolation pick: one of three augments.
	CHECK_EQ(r.phase, RUN_CHOICE);
	CHECK_EQ(r.choice.kind, CHOICE_AUGMENT);
	CHECK_EQ(r.choice.source, FROM_LOSS);
	CHECK_EQ(r.choice.count, 3);
	CHECK(r.choice.id[0] != r.choice.id[1] && r.choice.id[1] != r.choice.id[2] && r.choice.id[0] != r.choice.id[2]);
	CHECK_EQ(runChoose(&r, 3), 0);
	CHECK_EQ(runChoose(&r, -1), 0);
	CHECK_EQ(runLeaveShop(&r), 0); // the pick comes first
	int picked = r.choice.id[1];
	CHECK_EQ(runChoose(&r, 1), 1);
	CHECK_EQ(r.augmentCount, 1);
	CHECK_EQ(r.augments[0], picked);
	// Then the shop phase, with a fresh shop and the relic offers.
	CHECK_EQ(r.phase, RUN_SHOP);
	int shopUnits = 0;
	for (int k = 0; k < SHOP_SLOTS; k++) {
		shopUnits += r.player.shop[k] >= 0;
	}
	CHECK_EQ(shopUnits, SHOP_SLOTS);
	CHECK(conserved(&r));
	CHECK_EQ(runLeaveShop(&r), 1);
	// The same node again: same comp, a different combat seed.
	CHECK_EQ(r.node, 0);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);
	CHECK_EQ(runEnterNode(&r), 1);
	CHECK_EQ(r.enemy.count, first.count);
	CHECK_EQ(r.enemy.points, first.points);
	CHECK_EQ(r.enemy.templateIndex, first.templateIndex);
	for (int i = 0; i < first.count; i++) {
		CHECK(r.enemy.units[i].type == first.units[i].type && r.enemy.units[i].stars == first.units[i].stars && r.enemy.units[i].hex == first.units[i].hex);
	}
	CHECK(runCombatSeed(&r) != seed0);

	// The second lost combat ends the run.
	returnUnits(&r);
	CHECK_EQ(runResolveCombat(&r), 1);
	CHECK_EQ(r.lives, 0);
	CHECK_EQ(r.phase, RUN_LOST);
	CHECK_EQ(r.stats.losses, 2);
	CHECK(runCurrentNode(&r) == 0);
	CHECK_EQ(runEnterNode(&r), 0);
	CHECK_EQ(runLeaveShop(&r), 0);
	CHECK_EQ(runChoose(&r, 0), 0);
	CHECK_EQ(runResolveCombat(&r), NONE);

	// Finishing a combat that was never stepped plays it out on a copy.
	toFirstCombat(&r, 22, 2);
	giveMightyBoard(&r);
	Combat c;
	CHECK_EQ(runStartCombat(&r, &c), 1);
	CHECK_EQ(c.winner, NONE);
	runFinishCombat(&r, &c); // not stepped at all: run to its end on a copy
	CHECK_EQ(r.stats.combats, 1);
	CHECK_EQ(r.lastWinner, 0);
	CHECK_EQ(r.stats.wins, 1);
}

void testWinRules()
{
	static Run r;
	toFirstCombat(&r, 31, 2);
	giveMightyBoard(&r);
	r.player.gold = 30;
	int bench = benchCount(&r.player);
	unsigned int seed0 = runCombatSeed(&r);
	Combat c;
	CHECK_EQ(runStartCombat(&r, &c), 1);
	// Stepping by hand, then finishing, matches the headless helper.
	int guard = 0;
	while (c.winner == NONE && guard++ < COMBAT_TICK_LIMIT) {
		combatStep(&c);
	}
	CHECK_EQ(c.winner, 0);
	runFinishCombat(&r, &c);
	CHECK_EQ(r.stats.wins, 1);
	CHECK_EQ(r.lives, 2);
	CHECK_EQ(r.lastWinner, 0);
	CHECK_EQ(r.lastTicks, c.tick);
	CHECK_EQ(r.attempt, 0);
	CHECK_EQ(r.node, 1);
	// Income: flat + interest + the old PvE reward's 2 gold.
	CHECK_EQ(r.lastIncome, rdata()->tuning->acts[0].income + 3 + rdata()->tuning->winGold);
	CHECK_EQ(r.player.gold, 30 + r.lastIncome);
	CHECK(benchCount(&r.player) >= bench || benchCount(&r.player) > bench - 2); // a unit came (or merged)
	// A shop follows, after the optional unit pick of a normal win.
	if (r.phase == RUN_CHOICE) {
		CHECK_EQ(r.choice.kind, CHOICE_UNIT);
		CHECK_EQ(r.choice.source, FROM_WIN);
		CHECK_EQ(runChoose(&r, 0), 1);
	}
	CHECK_EQ(r.phase, RUN_SHOP);
	CHECK_EQ(runLeaveShop(&r), 1);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);
	CHECK(runCombatSeed(&r) != seed0); // another node, another seed

	// The free reward unit comes when the bench has room: one more unit on the bench.
	toFirstCombat(&r, 32, 2);
	giveMightyBoard(&r);
	bench = benchCount(&r.player);
	runResolveCombat(&r);
	CHECK_EQ(benchCount(&r.player), bench + 1);

	// A full bench gets none.
	toFirstCombat(&r, 33, 2);
	giveMightyBoard(&r);
	static const int benchTypes[BENCH_SLOTS] = { 1, 2, 12, 28, 38, 59, 60, 63, 76 };
	for (int b2 = 0; b2 < BENCH_SLOTS; b2++) {
		r.player.bench[b2].type  = (signed char)typeOf(benchTypes[b2]);
		r.player.bench[b2].stars = 1;
	}
	runResolveCombat(&r);
	CHECK_EQ(benchCount(&r.player), BENCH_SLOTS);
}

// Walks a boss win through the end of an act, and the last boss through the end of the run.
void testActEnds()
{
	static Run r;
	for (int acts = 2; acts <= 3; acts++) {
		runStart(&r, data(), 41, acts);
		runLeaveShop(&r);
		for (int act = 0; act < acts; act++) {
			CHECK_EQ(r.act, act);
			CHECK_EQ(r.phase, RUN_NODE_PENDING);
			CHECK_EQ(r.node, 0);
			r.node = r.nodeCount - 1; // straight to the boss
			EnemyComp preview;
			CHECK_EQ(runPreviewEnemy(&r, &preview), 1);
			CHECK_EQ(preview.kind, COMBAT_BOSS);
			CHECK_EQ(runEnterNode(&r), 1);
			CHECK_EQ(r.enemy.kind, COMBAT_BOSS);
			giveMightyBoard(&r);
			CHECK_EQ(runResolveCombat(&r), 0);
			if (act + 1 == acts) {
				CHECK_EQ(r.phase, RUN_WON);
				CHECK(runCurrentNode(&r) == 0);
				CHECK_EQ(r.stats.wins, act + 1);
				break;
			}
			CHECK_EQ(r.actDone, 1);
			CHECK_EQ(r.node, r.nodeCount);
			CHECK(runCurrentNode(&r) == 0);
			// The boss reward: one of three strong units, then the shop, then the next act.
			CHECK_EQ(r.phase, RUN_CHOICE);
			CHECK_EQ(r.choice.kind, CHOICE_UNIT);
			for (int i = 0; i < r.choice.count; i++) {
				CHECK(data()->units[r.choice.id[i]].cost >= act + 2);
			}
			clearUnits(&r.player); // make room
			CHECK_EQ(runChoose(&r, 0), 1);
			CHECK_EQ(r.phase, RUN_SHOP);
			CHECK_EQ(runLeaveShop(&r), 1);
			CHECK_EQ(r.actDone, 0);
		}
		CHECK_EQ(r.phase, RUN_WON);
	}
}

// ---------------------------------------------------------------------------
// Encounters
// ---------------------------------------------------------------------------

void enterEncounter(Run* r, int nodeKind)
{
	r->nodes[r->node].kind = (unsigned char)nodeKind;
	runEnterNode(r);
}

void testEncounters()
{
	static Run r;
	// Relic choice: three different relics not owned, one is taken.
	runStart(&r, data(), 51, 2);
	runLeaveShop(&r);
	r.relics[0]  = 0;
	r.relicCount = 1;
	enterEncounter(&r, NODE_RELIC);
	CHECK_EQ(r.phase, RUN_CHOICE);
	CHECK_EQ(r.choice.kind, CHOICE_RELIC);
	CHECK_EQ(r.choice.source, FROM_NODE);
	CHECK_EQ(r.choice.count, 3);
	for (int i = 0; i < 3; i++) {
		CHECK(r.choice.id[i] != 0); // owned relic 0 is not offered
		for (int j = i + 1; j < 3; j++) {
			CHECK(r.choice.id[i] != r.choice.id[j]);
		}
	}
	int pick = r.choice.id[2];
	CHECK_EQ(runChoose(&r, 2), 1);
	CHECK_EQ(runHasRelic(&r, pick), 1);
	CHECK_EQ(r.relicCount, 2);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);
	CHECK_EQ(r.node, 1); // an encounter moves on to the next node and has no shop after it

	// Every relic owned: the pick pays gold and the run goes on.
	runStart(&r, data(), 52, 2);
	runLeaveShop(&r);
	for (int i = 0; i < rdata()->relicCount; i++) {
		r.relics[i] = (short)i;
	}
	r.relicCount = rdata()->relicCount;
	int gold     = r.player.gold;
	enterEncounter(&r, NODE_RELIC);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);
	CHECK_EQ(r.node, 1);
	CHECK_EQ(r.player.gold, gold + rdata()->tuning->relicChoiceGold);

	// Unit gift: a unit of the act's band joins the bench and leaves the pool.
	runStart(&r, data(), 53, 2);
	runLeaveShop(&r);
	enterEncounter(&r, NODE_GIFT);
	CHECK_EQ(r.phase, RUN_CHOICE);
	CHECK_EQ(r.choice.kind, CHOICE_UNIT);
	CHECK_EQ(r.choice.count, 3);
	for (int i = 0; i < 3; i++) {
		CHECK(data()->units[r.choice.id[i]].cost >= 2 && data()->units[r.choice.id[i]].cost <= 3);
		for (int j = i + 1; j < 3; j++) {
			CHECK(r.choice.id[i] != r.choice.id[j]);
		}
	}
	int type  = r.choice.id[1];
	int bench = benchCount(&r.player);
	int left  = r.pool.left[type];
	CHECK_EQ(runChoose(&r, 1), 1);
	CHECK_EQ(benchCount(&r.player), bench + 1);
	CHECK_EQ(r.pool.left[type], left - 1);
	CHECK(conserved(&r));
	CHECK_EQ(r.phase, RUN_NODE_PENDING);

	// A gift with a full bench is paid in gold and the pool stays whole.
	runStart(&r, data(), 54, 2);
	runLeaveShop(&r);
	int fullIds[BENCH_SLOTS] = { 1, 2, 12, 28, 38, 59, 60, 63, 76 };
	returnUnits(&r);
	for (int b = 0; b < BENCH_SLOTS; b++) {
		int t = typeOf(fullIds[b]);
		r.player.bench[b].type  = (signed char)t;
		r.player.bench[b].stars = 1;
		r.pool.left[t]--;
	}
	CHECK(conserved(&r));
	enterEncounter(&r, NODE_GIFT);
	type = r.choice.id[0];
	gold = r.player.gold;
	int poolBefore[MAX_UNIT_TYPES];
	for (int t = 0; t < MAX_UNIT_TYPES; t++) {
		poolBefore[t] = r.pool.left[t];
	}
	CHECK_EQ(runChoose(&r, 0), 1);
	CHECK(conserved(&r));
	CHECK_EQ(benchCount(&r.player), BENCH_SLOTS);
	bool unchanged = true;
	for (int t = 0; t < MAX_UNIT_TYPES; t++) {
		unchanged = unchanged && poolBefore[t] == r.pool.left[t];
	}
	CHECK(unchanged);
	CHECK_EQ(r.player.gold, gold + data()->units[type].cost);

	// Training: a trait gets +6% hp and attack per level, once.
	runStart(&r, data(), 55, 2);
	runLeaveShop(&r);
	enterEncounter(&r, NODE_TRAINING);
	CHECK_EQ(r.phase, RUN_CHOICE);
	CHECK_EQ(r.choice.kind, CHOICE_TRAINING);
	CHECK_EQ(r.choice.count, 3);
	int trait = r.choice.id[0];
	CHECK_EQ(runChoose(&r, 0), 1);
	CHECK_EQ(r.trained[trait], 1);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);

	// Gamble: safe pays, risk needs the stake and pays or loses it, both outcomes happen.
	int wins = 0;
	int losses = 0;
	for (unsigned int seed = 60; seed < 120; seed++) {
		runStart(&r, data(), seed, 2);
		runLeaveShop(&r);
		r.player.gold = 50;
		enterEncounter(&r, NODE_GAMBLE);
		CHECK_EQ(r.choice.kind, CHOICE_GAMBLE);
		CHECK_EQ(r.choice.count, 3);
		CHECK_EQ(r.choice.id[0], GAMBLE_SAFE);
		CHECK_EQ(r.choice.id[1], GAMBLE_RISK);
		CHECK_EQ(r.choice.id[2], GAMBLE_JACKPOT);
		CHECK_EQ(r.choice.price[0], 0);
		CHECK(r.choice.price[1] > 0 && r.choice.price[2] > r.choice.price[1]);
		int stake = r.choice.price[1];
		CHECK_EQ(runChoose(&r, 1), 1);
		CHECK(r.lastGamble == 0 || r.lastGamble == 1);
		if (r.lastGamble == 1) {
			wins++;
			CHECK(r.player.gold > 50);
		} else {
			losses++;
			CHECK_EQ(r.player.gold, 50 - stake);
		}
		CHECK_EQ(r.phase, RUN_NODE_PENDING);
	}
	CHECK(wins > 10 && losses > 10);
	runStart(&r, data(), 61, 2);
	runLeaveShop(&r);
	r.player.gold = 50;
	enterEncounter(&r, NODE_GAMBLE);
	CHECK_EQ(runChoose(&r, 0), 1);
	CHECK_EQ(r.player.gold, 55); // safe: 5 gold in act 1
	runStart(&r, data(), 62, 2);
	runLeaveShop(&r);
	r.player.gold = 2;
	enterEncounter(&r, NODE_GAMBLE);
	CHECK_EQ(runChoose(&r, 1), 0); // can't cover the stake: still choosing
	CHECK_EQ(runChoose(&r, 2), 0);
	CHECK_EQ(r.phase, RUN_CHOICE);
	CHECK_EQ(r.player.gold, 2);
	CHECK_EQ(runChoose(&r, 0), 1);
	CHECK_EQ(r.phase, RUN_NODE_PENDING);
	// The jackpot gamble can win a relic.
	int relics = 0;
	for (unsigned int seed = 70; seed < 150; seed++) {
		runStart(&r, data(), seed, 2);
		runLeaveShop(&r);
		r.player.gold = 50;
		enterEncounter(&r, NODE_GAMBLE);
		runChoose(&r, 2);
		relics += r.relicCount;
		CHECK(r.player.gold >= 0);
	}
	CHECK(relics > 10 && relics < 60);
}

// ---------------------------------------------------------------------------
// Relics, augments, training: combat effects apply once
// ---------------------------------------------------------------------------

struct Stat {
	int hp, attack, ability, armor, attackTicks, mana, manaMax, lifesteal;
	int resist[ELEM_COUNT];
	int type;
};

void snapshot(const Combat* c, Stat* out, int* count)
{
	*count = 0;
	for (int i = 0; i < c->fighterCount; i++) {
		const Fighter* f = &c->fighters[i];
		if (f->side != 0) {
			continue;
		}
		Stat* s      = &out[(*count)++];
		s->hp        = f->maxHp;
		s->attack    = f->attack;
		s->ability   = f->abilityPower;
		s->armor     = f->armor;
		s->attackTicks = f->attackTicks;
		s->mana      = f->mana;
		s->manaMax   = f->manaMax;
		s->lifesteal = f->lifestealPct;
		for (int e = 0; e < ELEM_COUNT; e++) {
			s->resist[e] = f->resist[e];
		}
		s->type = f->type;
		CHECK_EQ(f->hp, f->maxHp);
	}
}

bool hasTrait(int type, int trait)
{
	for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
		if (data()->units[type].traits[k] == trait) {
			return true;
		}
	}
	return false;
}

// A board with every role and several families on it.
void variedBoard(Run* r)
{
	clearUnits(&r->player);
	r->player.level = 6;
	static const int kIds[6] = { 1, 76, 28, 25, 17, 59 }; // Chomper, Bruiser, Spitter, Guardian, Bomber, Bomber (Dweevil)
	for (int i = 0; i < 6; i++) {
		r->player.board[21 + i].type  = (signed char)typeOf(kIds[i]);
		r->player.board[21 + i].stars = 1;
	}
}

void checkPerk(const Run* r, const PerkDef* perk, const Stat* base, const Stat* with, int count, int times)
{
	for (int i = 0; i < count; i++) {
		bool applies = perk->bonus != BONUS_NONE && (perk->trait == TRAIT_NONE || hasTrait(base[i].type, perk->trait));
		int pct      = applies ? perk->value * times : 0;
		CHECK_EQ(with[i].type, base[i].type);
		switch (perk->bonus) {
		case BONUS_HP_PCT:
			CHECK_EQ(with[i].hp, base[i].hp + base[i].hp * pct / 100);
			break;
		default:
			CHECK_EQ(with[i].hp, base[i].hp);
			break;
		}
		CHECK_EQ(with[i].attack, perk->bonus == BONUS_ATTACK_PCT ? base[i].attack + base[i].attack * pct / 100 : base[i].attack);
		CHECK_EQ(with[i].ability, perk->bonus == BONUS_ABILITY_PCT ? base[i].ability + base[i].ability * pct / 100 : base[i].ability);
		CHECK_EQ(with[i].armor, perk->bonus == BONUS_ARMOR && applies ? base[i].armor + perk->value * times : base[i].armor);
		CHECK_EQ(with[i].lifesteal, perk->bonus == BONUS_LIFESTEAL_PCT && applies ? base[i].lifesteal + perk->value * times : base[i].lifesteal);
		int mana = base[i].mana;
		if (perk->bonus == BONUS_MANA_START && applies) {
			mana += perk->value * times;
			if (mana > base[i].manaMax) {
				mana = base[i].manaMax;
			}
		}
		CHECK_EQ(with[i].mana, mana);
		int ticks = base[i].attackTicks;
		if (perk->bonus == BONUS_HASTE_PCT && applies) {
			int t = base[i].attackTicks * (100 - pct) / 100;
			ticks = t < 5 ? 5 : t;
		}
		CHECK_EQ(with[i].attackTicks, ticks);
		for (int e = 0; e < ELEM_COUNT; e++) {
			int want = base[i].resist[e];
			if (perk->bonus == BONUS_RESIST_ELEM && applies && e == perk->element) {
				want += perk->value * times;
				if (want > 80) {
					want = 80;
				}
			}
			CHECK_EQ(with[i].resist[e], want);
		}
	}
	(void)r;
}

void testPerks()
{
	static Run r;
	static Combat c;
	Stat base[MAX_FIGHTERS];
	Stat with[MAX_FIGHTERS];
	int nb = 0;
	int nw = 0;

	toFirstCombat(&r, 71, 2);
	variedBoard(&r);
	CHECK_EQ(runStartCombat(&r, &c), 1);
	snapshot(&c, base, &nb);
	CHECK_EQ(nb, 6);
	// Building the combat again changes nothing: nothing accumulates.
	CHECK_EQ(runStartCombat(&r, &c), 1);
	snapshot(&c, with, &nw);
	CHECK_EQ(nw, nb);
	checkPerk(&r, &rdata()->relics[0], base, with, nb, 0); // times 0: nothing differs

	for (int i = 0; i < rdata()->relicCount; i++) {
		r.relics[0]  = (short)i;
		r.relicCount = 1;
		r.augmentCount = 0;
		CHECK_EQ(runStartCombat(&r, &c), 1);
		snapshot(&c, with, &nw);
		checkPerk(&r, &rdata()->relics[i], base, with, nb, 1);
		// And once more: still once.
		CHECK_EQ(runStartCombat(&r, &c), 1);
		snapshot(&c, with, &nw);
		checkPerk(&r, &rdata()->relics[i], base, with, nb, 1);
	}
	r.relicCount = 0;
	for (int i = 0; i < rdata()->augmentCount; i++) {
		r.augments[0]  = (short)i;
		r.augmentCount = 1;
		CHECK_EQ(runStartCombat(&r, &c), 1);
		snapshot(&c, with, &nw);
		checkPerk(&r, &rdata()->augments[i], base, with, nb, 1);
	}
	// Two perks of one kind add up: Hardy Mushroom and Fortify.
	int hardy = NONE;
	int fortify = NONE;
	for (int i = 0; i < rdata()->relicCount; i++) {
		if (strcmp(rdata()->relics[i].name, "Hardy Mushroom") == 0) {
			hardy = i;
		}
	}
	for (int i = 0; i < rdata()->augmentCount; i++) {
		if (strcmp(rdata()->augments[i].name, "Fortify") == 0) {
			fortify = i;
		}
	}
	CHECK(hardy != NONE && fortify != NONE);
	r.relics[0]  = (short)hardy;
	r.relicCount = 1;
	r.augments[0]  = (short)fortify;
	r.augmentCount = 1;
	CHECK_EQ(runStartCombat(&r, &c), 1);
	snapshot(&c, with, &nw);
	int pct = rdata()->relics[hardy].value + rdata()->augments[fortify].value;
	for (int i = 0; i < nb; i++) {
		CHECK_EQ(with[i].hp, base[i].hp + base[i].hp * pct / 100);
	}
	// The perks only touch the player's side: the enemy's stats don't move.
	r.relicCount   = 0;
	r.augmentCount = 0;
	CHECK_EQ(runStartCombat(&r, &c), 1);
	Combat plain = c;
	r.relics[0]  = (short)hardy;
	r.relicCount = 1;
	CHECK_EQ(runStartCombat(&r, &c), 1);
	for (int i = 0; i < c.fighterCount; i++) {
		if (c.fighters[i].side == 1) {
			CHECK_EQ(c.fighters[i].maxHp, plain.fighters[i].maxHp);
			CHECK_EQ(c.fighters[i].attack, plain.fighters[i].attack);
		}
	}

	// Training: +6% hp and attack per level on the trait's units.
	r.relicCount = 0;
	int chomper  = NONE;
	for (int t = 0; t < data()->traitCount; t++) {
		if (strcmp(data()->traits[t].name, "Chomper") == 0) {
			chomper = t;
		}
	}
	r.trained[chomper] = 2;
	CHECK_EQ(runStartCombat(&r, &c), 1);
	snapshot(&c, with, &nw);
	for (int i = 0; i < nb; i++) {
		bool has = hasTrait(base[i].type, chomper);
		CHECK_EQ(with[i].hp, has ? base[i].hp + base[i].hp * 12 / 100 : base[i].hp);
		CHECK_EQ(with[i].attack, has ? base[i].attack + base[i].attack * 12 / 100 : base[i].attack);
	}
	r.trained[chomper] = 0;

	// Economy perks: gold per win and XP after a combat, each once.
	int lucky = NONE;
	int study = NONE;
	for (int i = 0; i < rdata()->relicCount; i++) {
		lucky = rdata()->relics[i].econ == ECON_GOLD_PER_WIN ? i : lucky;
		study = rdata()->relics[i].econ == ECON_XP_PER_COMBAT ? i : study;
	}
	CHECK(lucky != NONE && study != NONE);
	for (int pass = 0; pass < 3; pass++) {
		toFirstCombat(&r, 72, 2);
		giveMightyBoard(&r);
		r.player.level = 5; // XP to the next level is 20: a few XP show up whole
		r.player.xp    = 0;
		r.player.gold  = 10;
		if (pass == 1) {
			r.relics[0]  = (short)lucky;
			r.relicCount = 1;
		} else if (pass == 2) {
			r.relics[0]  = (short)study;
			r.relicCount = 1;
		}
		CHECK_EQ(runResolveCombat(&r), 0);
		int want = 10 + rdata()->tuning->acts[0].income + 1 + rdata()->tuning->winGold;
		if (pass == 1) {
			want += rdata()->relics[lucky].econValue;
		}
		CHECK_EQ(r.player.gold, want);
		CHECK_EQ(r.player.level, 5);
		CHECK_EQ(r.player.xp, rdata()->tuning->freeXp + (pass == 2 ? rdata()->relics[study].econValue : 0));
	}
}

// ---------------------------------------------------------------------------
// Enemy rules
// ---------------------------------------------------------------------------

void testRules()
{
	static Run r;
	static Combat c;
	for (int act = 0; act < MAX_ACTS; act++) {
		runStart(&r, data(), 81, 3);
		runLeaveShop(&r);
		r.act       = act;
		r.nodeCount = actMapGenerate(r.seed, act, r.nodes);
		r.node      = r.nodeCount - 1;
		CHECK_EQ(runEnterNode(&r), 1);
		variedBoard(&r);
		CHECK_EQ(runStartCombat(&r, &c), 1);
		const EnemyRule* rule = &r.enemy.rule;
		CHECK(rule->kind != ABIL_NONE);
		int bossFighters = 0;
		int stunned      = 0;
		for (int i = 0; i < c.fighterCount; i++) {
			const Fighter* f = &c.fighters[i];
			if (f->side == 1) {
				CHECK(hexRow(f->hex) >= 4);
				if (rule->kind == ABIL_SHIELD) {
					CHECK_EQ(f->shield, f->maxHp * rule->pct / 100);
					CHECK_EQ(f->shieldTicks, rule->ticks);
				} else {
					CHECK_EQ(f->shield, 0);
				}
			} else {
				CHECK(hexRow(f->hex) <= 3);
				CHECK_EQ(f->shield, 0); // the player's side gets no shield
				stunned += f->stunTicks > 0;
				if (rule->kind == ABIL_STUN) {
					CHECK(f->stunTicks == 0 || f->stunTicks == rule->ticks);
				} else {
					CHECK_EQ(f->stunTicks, 0);
				}
			}
		}
		for (int i = 0; i < r.enemy.count; i++) {
			if (r.enemy.units[i].boss) {
				// The fixed unit starts with full mana when the rule says so.
				for (int k = 0; k < c.fighterCount; k++) {
					if (c.fighters[k].side == 1 && c.fighters[k].hex == hexMirror(r.enemy.units[i].hex)) {
						bossFighters++;
						CHECK(rule->bossMana ? c.fighters[k].mana == c.fighters[k].manaMax : true);
					}
				}
			}
		}
		CHECK_EQ(bossFighters, 1);
		if (rule->kind == ABIL_STUN) {
			CHECK_EQ(stunned, rule->count);
			// It is the foremost units that are stunned: the ones in row 3.
			for (int i = 0; i < c.fighterCount; i++) {
				if (c.fighters[i].side == 0 && c.fighters[i].stunTicks > 0) {
					CHECK_EQ(hexRow(c.fighters[i].hex), 3);
				}
			}
		} else {
			CHECK_EQ(stunned, 0);
		}
	}

	// A burn rule (an elite of act 2 and act 3): every player unit burns; the enemy doesn't.
	int found = 0;
	for (unsigned int seed = 1; seed <= 200 && found < 2; seed++) {
		runStart(&r, data(), seed, 3);
		runLeaveShop(&r);
		r.act       = 1;
		r.nodeCount = actMapGenerate(seed, 1, r.nodes);
		for (int i = 0; i < r.nodeCount; i++) {
			if (r.nodes[i].kind != NODE_ELITE) {
				continue;
			}
			r.node = i;
			runEnterNode(&r);
			if (r.enemy.rule.kind != ABIL_BURN) {
				continue;
			}
			variedBoard(&r);
			CHECK_EQ(runStartCombat(&r, &c), 1);
			for (int k = 0; k < c.fighterCount; k++) {
				const Fighter* f = &c.fighters[k];
				if (f->side == 0) {
					CHECK_EQ(f->burnTicks, r.enemy.rule.ticks);
					CHECK(f->burnPerTick >= 1);
					CHECK(f->burnPerTick * f->burnTicks <= f->maxHp * r.enemy.rule.pct / 100 + f->burnTicks);
				} else {
					CHECK_EQ(f->burnTicks, 0);
				}
			}
			found++;
			break;
		}
	}
	CHECK(found >= 1);

	// Fighters built for the combat: every enemy comp unit is there, on side 1, in distinct hexes.
	toFirstCombat(&r, 82, 2);
	variedBoard(&r);
	CHECK_EQ(runStartCombat(&r, &c), 1);
	CHECK_EQ(c.fighterCount, 6 + r.enemy.count);
	unsigned char used[HEXES];
	memset(used, 0, sizeof(used));
	for (int i = 0; i < c.fighterCount; i++) {
		CHECK_EQ(used[(int)c.fighters[i].hex], 0);
		used[(int)c.fighters[i].hex] = 1;
		CHECK_EQ(c.fighters[i].side, i < 6 ? 0 : 1);
		CHECK(c.fighters[i].side == 1 ? c.fighters[i].hex >= SIDE_HEXES : c.fighters[i].hex < SIDE_HEXES);
	}
	CHECK_EQ(c.winner, NONE);
	CHECK_EQ(c.tick, 0);
}

// ---------------------------------------------------------------------------
// Auto placement
// ---------------------------------------------------------------------------

void testAutoPlace()
{
	Player p;
	playerInit(&p, 0, 0);
	p.level = 4;
	int ids[6] = { 1, 76, 28, 25, 17, 59 };
	for (int i = 0; i < 6; i++) {
		p.bench[i].type  = (signed char)typeOf(ids[i]);
		p.bench[i].stars = (unsigned char)(i % 2 + 1);
	}
	playerAutoPlace(&p, data());
	CHECK_EQ(boardCount(&p), 4);
	CHECK_EQ(benchCount(&p), 2);
	// Melee takes the front row (row 3), long range goes behind.
	for (int h = 0; h < SIDE_HEXES; h++) {
		if (p.board[h].type >= 0 && data()->units[(int)p.board[h].type].range <= 1) {
			CHECK(hexRow(h) >= 2);
		}
	}
	int total = 0;
	for (int h = 0; h < SIDE_HEXES; h++) {
		total += p.board[h].type >= 0 ? copiesOf(p.board[h].stars) : 0;
	}
	for (int b = 0; b < BENCH_SLOTS; b++) {
		total += p.bench[b].type >= 0 ? copiesOf(p.bench[b].stars) : 0;
	}
	CHECK_EQ(total, 1 + 3 + 1 + 3 + 1 + 3); // nothing lost, nothing made
}

// ---------------------------------------------------------------------------
// Whole runs with the test players
// ---------------------------------------------------------------------------

struct RunLog {
	unsigned int hash;
	int steps;
	int combats;
	int shopsAfterCombat;
	int endedPhase;
	int acts;
	int kindsEntered[NODE_KIND_COUNT];
	int choicesSeen[6];
	int lostShop; // shops that followed a lost combat
	int ok;
};

unsigned int mix(unsigned int h, unsigned int v)
{
	h = (h ^ v) * 16777619u;
	h ^= h >> 13;
	return h;
}

// Plays a run to the end one step at a time and checks the rules at every step.
void playChecked(Run* r, unsigned int seed, int acts, int skill, RunLog* log)
{
	memset(log, 0, sizeof(*log));
	log->hash = 2166136261u;
	log->ok   = 1;
	log->acts = acts;
	runStart(r, data(), seed, acts);
	int owed        = 0; // a combat was fought and its shop hasn't happened yet
	int owedAfterLoss = 0;
	int lastCombats = 0;
	int lastLives   = r->lives;
	int guard       = 0;
	int act         = 0;
	while (r->phase != RUN_WON && r->phase != RUN_LOST && guard++ < 3000) {
		int phase = r->phase;
		if (phase == RUN_NODE_PENDING || phase == RUN_COMBAT) {
			if (owed) {
				log->ok = 0; // a shop was owed before the next node or combat
			}
			if (phase == RUN_NODE_PENDING) {
				const Node* n = runCurrentNode(r);
				if (n == 0) {
					log->ok = 0;
					break;
				}
				log->kindsEntered[n->kind]++;
				EnemyComp e;
				if (n->kind <= NODE_BOSS) {
					CHECK_EQ(runPreviewEnemy(r, &e), 1);
				} else {
					CHECK_EQ(runPreviewEnemy(r, &e), 0);
				}
			}
		}
		if (phase == RUN_SHOP) {
			if (owed) {
				log->shopsAfterCombat++;
				if (owedAfterLoss) {
					log->lostShop++;
				}
				owed = 0;
				owedAfterLoss = 0;
			}
		}
		if (phase == RUN_CHOICE) {
			log->choicesSeen[r->choice.kind]++;
		}
		botStep(r, skill);
		log->steps++;
		if (!sane(r)) {
			log->ok = 0;
			break;
		}
		if (r->act != act) {
			CHECK_EQ(r->act, act + 1);
			act = r->act;
		}
		if (r->stats.combats != lastCombats) {
			CHECK_EQ(r->stats.combats, lastCombats + 1);
			lastCombats = r->stats.combats;
			log->hash   = mix(mix(mix(log->hash, (unsigned int)r->lastWinner), (unsigned int)r->lastTicks), (unsigned int)r->player.gold);
			if (r->phase != RUN_WON && r->phase != RUN_LOST) {
				owed = 1;
				owedAfterLoss = r->lastWinner != 0;
				// After a loss one life is gone and the pick comes before the shop.
				if (r->lastWinner != 0) {
					CHECK_EQ(r->lives, lastLives - 1);
					CHECK_EQ(r->phase, RUN_CHOICE);
					CHECK_EQ(r->choice.kind, CHOICE_AUGMENT);
				} else {
					CHECK_EQ(r->lives, lastLives);
				}
			}
			lastLives = r->lives;
		}
	}
	log->combats    = r->stats.combats;
	log->endedPhase = r->phase;
	CHECK(guard < 3000);
	CHECK(r->phase == RUN_WON || r->phase == RUN_LOST);
	CHECK_EQ(r->stats.combats, r->stats.wins + r->stats.losses);
	if (r->phase == RUN_LOST) {
		CHECK_EQ(r->lives, 0);
		CHECK_EQ(r->stats.losses, 2); // the second lost combat ended it
	} else {
		CHECK(r->stats.losses <= 1);
		CHECK_EQ(r->lives, 2 - r->stats.losses);
		CHECK_EQ(r->act, acts - 1); // won only after the last act's boss
		CHECK_EQ(r->actCount, acts);
	}
	CHECK_EQ(r->augmentCount, r->stats.losses >= 1 ? 1 : 0); // one pick per lost combat that didn't end the run
	if (r->phase == RUN_WON) {
		CHECK(r->stats.combats >= acts * 5);
	}
	log->hash = mix(log->hash, (unsigned int)r->phase);
	CHECK(log->ok);
}

void testRuns()
{
	static Run r;
	int won[2][BOT_SKILL_COUNT];
	int played[2][BOT_SKILL_COUNT];
	memset(won, 0, sizeof(won));
	memset(played, 0, sizeof(played));
	int kinds[NODE_KIND_COUNT];
	memset(kinds, 0, sizeof(kinds));
	int choices[6];
	memset(choices, 0, sizeof(choices));
	int lostShops = 0;
	int shops     = 0;
	for (unsigned int seed = 1; seed <= 60; seed++) {
		for (int acts = 2; acts <= 3; acts++) {
			for (int skill = 0; skill < BOT_SKILL_COUNT; skill++) {
				RunLog log;
				playChecked(&r, seed, acts, skill, &log);
				played[acts - 2][skill]++;
				won[acts - 2][skill] += log.endedPhase == RUN_WON;
				for (int k = 0; k < NODE_KIND_COUNT; k++) {
					kinds[k] += log.kindsEntered[k];
				}
				for (int k = 0; k < 6; k++) {
					choices[k] += log.choicesSeen[k];
				}
				lostShops += log.lostShop;
				shops += log.shopsAfterCombat;
			}
		}
	}
	for (int k = 0; k < NODE_KIND_COUNT; k++) {
		CHECK(kinds[k] > 0); // every kind of node was played
	}
	for (int k = CHOICE_RELIC; k <= CHOICE_GAMBLE; k++) {
		CHECK(choices[k] > 0); // and every kind of choice was made
	}
	CHECK(lostShops > 0); // a shop followed a lost combat
	CHECK(shops > lostShops);
	// Both act counts finish with clears and with deaths.
	for (int a = 0; a < 2; a++) {
		CHECK(won[a][BOT_SKILL_GREEDY] > 0);
		CHECK(won[a][BOT_SKILL_GREEDY] < played[a][BOT_SKILL_GREEDY]);
	}
}

void testDeterminism()
{
	static Run a;
	static Run b;
	for (unsigned int seed = 1; seed <= 12; seed++) {
		for (int skill = 0; skill < BOT_SKILL_COUNT; skill++) {
			RunLog la;
			RunLog lb;
			playChecked(&a, seed, 3, skill, &la);
			playChecked(&b, seed, 3, skill, &lb);
			CHECK_EQ(la.hash, lb.hash);
			CHECK_EQ(la.steps, lb.steps);
			CHECK_EQ(a.phase, b.phase);
			CHECK_EQ(a.player.gold, b.player.gold);
			CHECK_EQ(a.relicCount, b.relicCount);
			CHECK_EQ(a.stats.ticks, b.stats.ticks);
			CHECK(memcmp(a.player.board, b.player.board, sizeof(a.player.board)) == 0);
			CHECK(memcmp(a.pool.left, b.pool.left, sizeof(a.pool.left)) == 0);
		}
	}
	// Different seeds give different runs.
	RunLog l1;
	RunLog l2;
	int different = 0;
	for (unsigned int seed = 1; seed <= 10; seed++) {
		playChecked(&a, seed, 3, BOT_SKILL_GREEDY, &l1);
		playChecked(&b, seed + 100, 3, BOT_SKILL_GREEDY, &l2);
		different += l1.hash != l2.hash;
	}
	CHECK(different >= 8);

	// The act map and the enemy comps only depend on the seed, whoever plays: two players, one
	// comp per (act, node). Played runs meet the comps the generator promised.
	for (unsigned int seed = 1; seed <= 6; seed++) {
		runStart(&a, data(), seed, 3);
		runLeaveShop(&a);
		for (int i = 0; i < a.nodeCount; i++) {
			if (a.nodes[i].kind > NODE_BOSS) {
				continue;
			}
			a.node = i;
			EnemyComp preview;
			CHECK_EQ(runPreviewEnemy(&a, &preview), 1);
			a.phase = RUN_NODE_PENDING;
			runEnterNode(&a);
			CHECK_EQ(a.enemy.points, preview.points);
			CHECK_EQ(a.enemy.count, preview.count);
			CHECK_EQ(a.enemy.templateIndex, preview.templateIndex);
		}
	}
}

// ---------------------------------------------------------------------------
// The test players themselves
// ---------------------------------------------------------------------------

void testBots()
{
	static Run r;
	// A greedy shop phase spends gold sensibly, never goes negative and keeps the board within the level.
	for (unsigned int seed = 1; seed <= 30; seed++) {
		for (int skill = 0; skill < BOT_SKILL_COUNT; skill++) {
			runStart(&r, data(), seed, 2);
			botShop(&r, skill);
			CHECK(r.player.gold >= 0);
			CHECK(boardCount(&r.player) <= r.player.level);
			CHECK(boardCount(&r.player) >= 1); // the free unit is fielded
			CHECK(conserved(&r));
			CHECK_EQ(r.phase, RUN_SHOP); // botShop doesn't leave the shop
		}
	}
	// botShop outside a shop does nothing.
	runStart(&r, data(), 5, 2);
	runLeaveShop(&r);
	int gold = r.player.gold;
	botShop(&r, BOT_SKILL_GREEDY);
	CHECK_EQ(r.player.gold, gold);

	// botStep finishes: over and over it ends the run, then returns 0.
	runStart(&r, data(), 6, 2);
	int guard = 0;
	while (botStep(&r, BOT_SKILL_SCRIPTED) && guard++ < 3000) {
	}
	CHECK(guard < 3000);
	CHECK(r.phase == RUN_WON || r.phase == RUN_LOST);
	CHECK_EQ(botStep(&r, BOT_SKILL_SCRIPTED), 0);

	// botChoose always picks an option it can take.
	for (unsigned int seed = 1; seed <= 20; seed++) {
		for (int nodeKind = NODE_RELIC; nodeKind <= NODE_TRAINING; nodeKind++) {
			runStart(&r, data(), seed, 2);
			runLeaveShop(&r);
			r.player.gold = seed % 4 * 6;
			enterEncounter(&r, nodeKind);
			int pick = botChoose(&r, (int)(seed % 2));
			CHECK(pick >= 0 && pick < r.choice.count);
			CHECK(r.choice.price[pick] <= r.player.gold);
			CHECK_EQ(runChoose(&r, pick), 1);
		}
	}
}

// ---------------------------------------------------------------------------
// Self-play presets: unchanged
// ---------------------------------------------------------------------------

void testPresets()
{
	CHECK_EQ(selfplayPresetCount(), 7);
	// docs/autobattler/selfplay_expected.txt (seed 1): winner, ticks, alive0, alive1, hp0, hp1.
	static const int kWant[7][6] = {
		{ 0, 213, 1, 0, 577, 0 },   { 0, 442, 1, 0, 75, 0 },    { 1, 241, 0, 1, 0, 984 },
		{ 1, 888, 0, 1, 0, 2506 },  { 0, 201, 2, 0, 2459, 0 },  { 1, 221, 0, 6, 0, 6348 },
		{ 1, 353, 0, 1, 0, 99 },
	};
	for (int preset = 0; preset < 7; preset++) {
		Combat c;
		selfplaySetup(&c, data(), preset, 1);
		combatRun(&c);
		int alive[2] = { 0, 0 };
		int hp[2]    = { 0, 0 };
		for (int i = 0; i < c.fighterCount; i++) {
			if (c.fighters[i].alive) {
				alive[c.fighters[i].side]++;
				hp[c.fighters[i].side] += c.fighters[i].hp;
			}
		}
		CHECK_EQ(c.winner, kWant[preset][0]);
		CHECK_EQ(c.tick, kWant[preset][1]);
		CHECK_EQ(alive[0], kWant[preset][2]);
		CHECK_EQ(alive[1], kWant[preset][3]);
		CHECK_EQ(hp[0], kWant[preset][4]);
		CHECK_EQ(hp[1], kWant[preset][5]);
	}
	// An unknown preset gives an empty combat, not a crash.
	Combat c;
	selfplaySetup(&c, data(), 99, 1);
	CHECK_EQ(c.fighterCount, 0);
	char line[128];
	sprintf(line, AB_RESULT_FORMAT, 0, 1u, 0, 213, 1, 0, 577, 0);
	CHECK(strcmp(line, "AB RESULT preset=0 seed=1 winner=0 ticks=213 alive0=1 alive1=0 hp0=577 hp1=0\n") == 0);
}

} // namespace

int main()
{
	testTables();
	testMaps();
	testEnemies();
	testStart();
	testShop();
	testHoard();
	testLossRules();
	testWinRules();
	testActEnds();
	testEncounters();
	testPerks();
	testRules();
	testAutoPlace();
	testRuns();
	testDeterminism();
	testBots();
	testPresets();
	return ab_test_result();
}
