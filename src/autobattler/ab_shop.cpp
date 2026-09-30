#include "autobattler/ab_core.h"

namespace ab {

const unsigned char kShopOdds[MAX_LEVEL][MAX_COST] = {
	{ 100, 0, 0, 0, 0 },  // level 1
	{ 100, 0, 0, 0, 0 },  // level 2
	{ 75, 25, 0, 0, 0 },  // level 3
	{ 55, 30, 15, 0, 0 }, // level 4
	{ 45, 33, 20, 2, 0 }, // level 5
	{ 30, 40, 25, 5, 0 }, // level 6
	{ 19, 30, 40, 10, 1 }, // level 7
	{ 18, 25, 32, 22, 3 }, // level 8
	{ 10, 20, 25, 35, 10 }, // level 9
};

const unsigned char kPoolSize[MAX_COST] = { 29, 22, 18, 12, 10 };

const unsigned char kXpToNext[MAX_LEVEL] = { 2, 2, 6, 10, 20, 36, 48, 72, 0 };

namespace {

enum {
	REROLL_COST = 2,
	XP_COST     = 4,
	XP_PER_BUY  = 4,
};

int typeCount(const Data* data)
{
	int n = data->unitCount;
	if (n > MAX_UNIT_TYPES) {
		n = MAX_UNIT_TYPES;
	}
	return n < 0 ? 0 : n;
}

// Cost of a unit type, clamped so a bad table can't index outside kPoolSize.
int costOf(const Data* data, int type)
{
	int cost = data->units[type].cost;
	if (cost < 1) {
		cost = 1;
	}
	if (cost > MAX_COST) {
		cost = MAX_COST;
	}
	return cost;
}

// Copies of one unit type that a unit at this star level stands for.
int copiesOf(int stars)
{
	int copies = 1;
	for (int i = 1; i < stars; i++) {
		copies *= 3;
	}
	return copies;
}

UnitInst* slotRef(Player* p, int where, int slot)
{
	if (where == WHERE_BOARD) {
		return (slot >= 0 && slot < SIDE_HEXES) ? &p->board[slot] : 0;
	}
	if (where == WHERE_BENCH) {
		return (slot >= 0 && slot < BENCH_SLOTS) ? &p->bench[slot] : 0;
	}
	return 0;
}

void clearUnit(UnitInst* u)
{
	u->type  = NONE;
	u->stars = 0;
}

int findEmptyBench(const Player* p)
{
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type == NONE) {
			return i;
		}
	}
	return NONE;
}

// Copies of (type, stars) on the board and bench.
int countUnits(const Player* p, int type, int stars)
{
	int n = 0;
	for (int i = 0; i < SIDE_HEXES; i++) {
		if (p->board[i].type == type && p->board[i].stars == stars) {
			n++;
		}
	}
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type == type && p->bench[i].stars == stars) {
			n++;
		}
	}
	return n;
}

// Finds up to `max` units of (type, stars), board first (by hex), then bench.
int findUnits(Player* p, int type, int stars, UnitInst** out, int max)
{
	int n = 0;
	for (int i = 0; i < SIDE_HEXES && n < max; i++) {
		if (p->board[i].type == type && p->board[i].stars == stars) {
			out[n++] = &p->board[i];
		}
	}
	for (int i = 0; i < BENCH_SLOTS && n < max; i++) {
		if (p->bench[i].type == type && p->bench[i].stars == stars) {
			out[n++] = &p->bench[i];
		}
	}
	return n;
}

// Three copies at one star level become one at the next. The merged unit
// takes the place of the first copy found (board before bench).
int tryMerge(Player* p, int type, int stars)
{
	UnitInst* found[3];
	if (stars >= MAX_STARS || findUnits(p, type, stars, found, 3) < 3) {
		return 0;
	}
	found[0]->stars = (unsigned char)(stars + 1);
	clearUnit(found[1]);
	clearUnit(found[2]);
	return 1;
}

void mergeUp(Player* p, int type)
{
	for (int stars = 1; stars < MAX_STARS; stars++) {
		tryMerge(p, type, stars);
	}
}

// Picks a unit of `cost` weighted by copies left. When none of that cost is
// left, falls back to the nearest cheaper cost that has copies. NONE if there
// is nothing at all.
int drawUnit(Pool* pool, const Data* data, int cost, Rng* rng)
{
	int n = typeCount(data);
	for (int c = cost; c >= 1; c--) {
		int total = 0;
		for (int i = 0; i < n; i++) {
			if (costOf(data, i) == c) {
				total += pool->left[i];
			}
		}
		if (total <= 0) {
			continue;
		}
		int r = rngRange(rng, total);
		for (int i = 0; i < n; i++) {
			if (costOf(data, i) != c) {
				continue;
			}
			if (r < pool->left[i]) {
				return i;
			}
			r -= pool->left[i];
		}
	}
	return NONE;
}

void returnShop(Player* p, Pool* pool)
{
	for (int i = 0; i < SHOP_SLOTS; i++) {
		if (p->shop[i] != NONE) {
			pool->left[(int)p->shop[i]]++;
			p->shop[i] = NONE;
		}
	}
}

void rollSlots(Player* p, Pool* pool, const Data* data, Rng* rng)
{
	returnShop(p, pool);
	int level = p->level;
	if (level < 1) {
		level = 1;
	}
	if (level > MAX_LEVEL) {
		level = MAX_LEVEL;
	}
	for (int i = 0; i < SHOP_SLOTS; i++) {
		int roll = rngRange(rng, 100);
		int cost = 1;
		int acc  = 0;
		for (int c = 0; c < MAX_COST; c++) {
			acc += kShopOdds[level - 1][c];
			if (roll < acc) {
				cost = c + 1;
				break;
			}
		}
		int type = drawUnit(pool, data, cost, rng);
		if (type != NONE) {
			pool->left[type]--;
		}
		p->shop[i] = (signed char)type;
	}
}

int shopHasUnits(const Player* p)
{
	for (int i = 0; i < SHOP_SLOTS; i++) {
		if (p->shop[i] != NONE) {
			return 1;
		}
	}
	return 0;
}

} // namespace

void poolInit(Pool* pool, const Data* data)
{
	for (int i = 0; i < MAX_UNIT_TYPES; i++) {
		pool->left[i] = 0;
	}
	int n = typeCount(data);
	for (int i = 0; i < n; i++) {
		pool->left[i] = kPoolSize[costOf(data, i) - 1];
	}
}

void playerInit(Player* p, int isBot, int botStyle)
{
	p->hp         = 100;
	p->gold       = 0;
	p->level      = 1;
	p->xp         = 0;
	p->streak     = 0;
	p->alive      = 1;
	p->isBot      = (unsigned char)(isBot ? 1 : 0);
	p->botStyle   = (unsigned char)botStyle;
	p->shopLocked = 0;
	for (int i = 0; i < SIDE_HEXES; i++) {
		clearUnit(&p->board[i]);
	}
	for (int i = 0; i < BENCH_SLOTS; i++) {
		clearUnit(&p->bench[i]);
	}
	for (int i = 0; i < SHOP_SLOTS; i++) {
		p->shop[i] = NONE;
	}
}

void shopRoll(Player* p, Pool* pool, const Data* data, Rng* rng)
{
	// A locked shop with something left in it is kept for this one round.
	if (p->shopLocked) {
		p->shopLocked = 0;
		if (shopHasUnits(p)) {
			return;
		}
	}
	rollSlots(p, pool, data, rng);
}

int shopReroll(Player* p, Pool* pool, const Data* data, Rng* rng)
{
	if (p->gold < REROLL_COST) {
		return 0;
	}
	p->gold -= REROLL_COST;
	rollSlots(p, pool, data, rng);
	return 1;
}

int shopBuy(Player* p, Pool* pool, const Data* data, int slot)
{
	(void)pool; // the copy already left the pool when it entered the shop
	if (slot < 0 || slot >= SHOP_SLOTS) {
		return 0;
	}
	int type = p->shop[slot];
	if (type < 0 || type >= typeCount(data)) {
		return 0;
	}
	int cost = costOf(data, type);
	if (p->gold < cost) {
		return 0;
	}
	int empty     = findEmptyBench(p);
	int mergeable = countUnits(p, type, 1) >= 2;
	if (empty == NONE && !mergeable) {
		return 0;
	}
	p->gold -= cost;
	p->shop[slot] = NONE;
	if (empty != NONE) {
		p->bench[empty].type  = (signed char)type;
		p->bench[empty].stars = 1;
	} else {
		// Full bench: the new copy and two owned ones become a 2 star in place.
		UnitInst* found[2];
		findUnits(p, type, 1, found, 2);
		found[0]->stars = 2;
		clearUnit(found[1]);
	}
	mergeUp(p, type);
	return 1;
}

int unitSell(Player* p, Pool* pool, const Data* data, int where, int slot)
{
	UnitInst* u = slotRef(p, where, slot);
	if (u == 0 || u->type < 0 || u->type >= typeCount(data)) {
		return 0;
	}
	int copies = copiesOf(u->stars);
	int refund = costOf(data, u->type) * copies;
	p->gold += refund;
	pool->left[(int)u->type] = (unsigned char)(pool->left[(int)u->type] + copies);
	clearUnit(u);
	return refund;
}

void playerReturnUnits(Player* p, Pool* pool)
{
	returnShop(p, pool);
	for (int i = 0; i < SIDE_HEXES; i++) {
		if (p->board[i].type >= 0) {
			pool->left[(int)p->board[i].type] = (unsigned char)(pool->left[(int)p->board[i].type] + copiesOf(p->board[i].stars));
		}
		clearUnit(&p->board[i]);
	}
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type >= 0) {
			pool->left[(int)p->bench[i].type] = (unsigned char)(pool->left[(int)p->bench[i].type] + copiesOf(p->bench[i].stars));
		}
		clearUnit(&p->bench[i]);
	}
}

int unitMove(Player* p, int fromWhere, int fromSlot, int toWhere, int toSlot)
{
	UnitInst* from = slotRef(p, fromWhere, fromSlot);
	UnitInst* to   = slotRef(p, toWhere, toSlot);
	if (from == 0 || to == 0 || from == to || from->type < 0) {
		return 0;
	}
	// Only a bench unit stepping onto an empty hex adds to the board.
	if (fromWhere == WHERE_BENCH && toWhere == WHERE_BOARD && to->type < 0 && boardCount(p) >= p->level) {
		return 0;
	}
	UnitInst tmp = *from;
	*from        = *to;
	*to          = tmp;
	return 1;
}

int buyXp(Player* p)
{
	if (p->gold < XP_COST || p->level >= MAX_LEVEL) {
		return 0;
	}
	p->gold -= XP_COST;
	addXp(p, XP_PER_BUY);
	return 1;
}

void addXp(Player* p, int xp)
{
	if (p->level < 1) {
		p->level = 1; // kXpToNext is indexed by level - 1
	}
	if (xp <= 0 || p->level >= MAX_LEVEL) {
		return;
	}
	p->xp += xp;
	while (p->level < MAX_LEVEL && p->xp >= kXpToNext[p->level - 1]) {
		p->xp -= kXpToNext[p->level - 1];
		p->level++;
	}
	if (p->level >= MAX_LEVEL) {
		p->xp = 0;
	}
}

int boardCount(const Player* p)
{
	int n = 0;
	for (int i = 0; i < SIDE_HEXES; i++) {
		if (p->board[i].type >= 0) {
			n++;
		}
	}
	return n;
}

int baseIncome(int stage, int round)
{
	if (stage == 1) {
		if (round <= 1) {
			return 2;
		}
		if (round == 2) {
			return 3;
		}
		if (round == 3) {
			return 4;
		}
	}
	return 5;
}

int roundIncomeAt(const Player* p, int stage, int round)
{
	int interest = p->gold > 0 ? p->gold / 10 : 0;
	if (interest > 5) {
		interest = 5;
	}
	int run    = p->streak < 0 ? -p->streak : p->streak;
	int streak = 0;
	if (run >= 5) {
		streak = 3;
	} else if (run == 4) {
		streak = 2;
	} else if (run >= 2) {
		streak = 1;
	}
	return baseIncome(stage, round) + interest + streak;
}

int roundIncome(const Player* p)
{
	return roundIncomeAt(p, 2, 1);
}

} // namespace ab
