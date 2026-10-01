#include "autobattler/ab_core.h"

// The roguelite run (docs/autobattler/ROGUELITE.md): acts of nodes, enemy comps
// from templates and a power budget, lives, relics, the shop phase after every
// combat, and the self-play presets.
//
// Conventions the design leaves open:
// - The run starts in a shop (RUN_SHOP) so the player can spend the starting
//   gold before the first combat. The start level and gold are in RunTuning.
// - Every combat pays income when it ends, won or lost: the act's flat income plus
//   interest (1 per 10 gold, cap 5 plus relics). A win adds winGold, the relic
//   gold and a random 1 or 2 cost unit if the bench has room. Both pay the free XP.
// - A win goes on to the next node; a loss costs a life and opens the augment pick.
//   A drawn combat counts as a loss. Both lead to the shop, then the same node again
//   after a loss. The second lost combat (lives 0) ends the run.
// - A win over an elite opens a relic pick (FROM_WIN), a win over a boss a pick of one
//   of three strong units, a normal win a unit pick one time in four. The last boss
//   ends the run at once (RUN_WON).
// - Encounters don't lead to a shop, only combats do.
// - A unit that can't be placed (full bench, no merge) is paid out in gold instead.
// - Everything random but combats and enemy comps uses Run::rng. An enemy comp
//   depends on (seed, act, node) only, a combat seed also on the attempt.

namespace ab {

namespace {

enum {
	REROLL_BASE       = 2, // what ab_shop's shopReroll charges
	INTEREST_CAP_BASE = 5,
	WIN_REWARD_PCT    = 25, // chance of a unit pick after a normal win
	TRAIN_PCT         = 6,  // per training level, to hp and attack of the trait's units
	TRAIN_MAX         = 5,
	ENEMY_RNG_SALT    = 0xE11E,
	MAP_RNG_SALT      = 0x4D41,
	PERM_RNG_SALT     = 0x7E57,
	RUN_RNG_SALT      = 0x52554E,
	MAX_TEMPLATE_LIST = 16,
};

unsigned int mixSeed(unsigned int h, unsigned int v)
{
	h = (h ^ v) * 16777619u;
	h ^= h >> 15;
	return h;
}

int typeCount(const Data* data)
{
	int n = data->unitCount;
	if (n > MAX_UNIT_TYPES) {
		n = MAX_UNIT_TYPES;
	}
	return n < 0 ? 0 : n;
}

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

// The unit type with this enemyId, NONE when the data has none.
int typeByEnemy(const Data* data, int enemyId)
{
	int n = typeCount(data);
	for (int i = 0; i < n; i++) {
		if (data->units[i].enemyId == enemyId) {
			return i;
		}
	}
	return NONE;
}

bool hasTrait(const UnitType& u, int trait)
{
	for (int i = 0; i < MAX_UNIT_TRAITS; i++) {
		if (u.traits[i] == trait) {
			return true;
		}
	}
	return false;
}

bool validType(const Data* data, int type) { return type >= 0 && type < typeCount(data); }

int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Moves `want` random entries of list[0..n) to the front.
void shufflePrefix(Rng* rng, int* list, int n, int want)
{
	for (int i = 0; i < want && i < n; i++) {
		int j   = i + rngRange(rng, n - i);
		int tmp = list[i];
		list[i] = list[j];
		list[j] = tmp;
	}
}

void shuffle(Rng* rng, int* list, int n) { shufflePrefix(rng, list, n, n); }

// Side 0 uses its own hexes as they are, side 1 is turned 180 degrees.
int combatHex(int side, int ownHex) { return side == 0 ? ownHex : hexMirror(ownHex); }

// ---------------------------------------------------------------------------
// Units of the player
// ---------------------------------------------------------------------------

// Three copies at one star level become one at the next, board before bench.
void mergeUp(Player* p, int type)
{
	for (int stars = 1; stars < MAX_STARS; stars++) {
		UnitInst* found[3];
		int n = 0;
		for (int i = 0; i < SIDE_HEXES && n < 3; i++) {
			if (p->board[i].type == type && p->board[i].stars == stars) {
				found[n++] = &p->board[i];
			}
		}
		for (int i = 0; i < BENCH_SLOTS && n < 3; i++) {
			if (p->bench[i].type == type && p->bench[i].stars == stars) {
				found[n++] = &p->bench[i];
			}
		}
		if (n < 3) {
			continue;
		}
		found[0]->stars = (unsigned char)(stars + 1);
		for (int k = 1; k < 3; k++) {
			found[k]->type  = NONE;
			found[k]->stars = 0;
		}
	}
}

// Gives a unit, even to a full bench when it completes a 2 star. 0 if there is no room.
int giveUnit(Player* p, int type)
{
	if (playerGiveUnit(p, type)) {
		return 1;
	}
	UnitInst* found[2];
	int n = 0;
	for (int i = 0; i < SIDE_HEXES && n < 2; i++) {
		if (p->board[i].type == type && p->board[i].stars == 1) {
			found[n++] = &p->board[i];
		}
	}
	for (int i = 0; i < BENCH_SLOTS && n < 2; i++) {
		if (p->bench[i].type == type && p->bench[i].stars == 1) {
			found[n++] = &p->bench[i];
		}
	}
	if (n < 2) {
		return 0;
	}
	found[0]->stars = 2;
	found[1]->type  = NONE;
	found[1]->stars = 0;
	mergeUp(p, type);
	return 1;
}

int benchHasRoom(const Player* p)
{
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type == NONE) {
			return 1;
		}
	}
	return 0;
}

// Draws a unit of exactly this cost out of the run's pool, weighted by copies left.
int drawOfCost(Run* r, int cost)
{
	int n     = typeCount(r->data);
	int total = 0;
	for (int i = 0; i < n; i++) {
		if (costOf(r->data, i) == cost) {
			total += r->pool.left[i];
		}
	}
	if (total <= 0) {
		return NONE;
	}
	int pick = rngRange(&r->rng, total);
	for (int i = 0; i < n; i++) {
		if (costOf(r->data, i) != cost) {
			continue;
		}
		if (pick < r->pool.left[i]) {
			r->pool.left[i]--;
			return i;
		}
		pick -= r->pool.left[i];
	}
	return NONE;
}

// A unit of this cost that isn't in `taken`, weighted by copies left. The pool
// is only looked at, nothing leaves it. NONE if there is none.
int pickOfCost(Run* r, int cost, const short* taken, int takenCount)
{
	int n = typeCount(r->data);
	int weight[MAX_UNIT_TYPES];
	int total = 0;
	for (int i = 0; i < n; i++) {
		weight[i] = 0;
		if (costOf(r->data, i) != cost || r->pool.left[i] == 0) {
			continue;
		}
		bool skip = false;
		for (int k = 0; k < takenCount; k++) {
			if (taken[k] == i) {
				skip = true;
			}
		}
		if (!skip) {
			weight[i] = r->pool.left[i];
			total += weight[i];
		}
	}
	if (total <= 0) {
		return NONE;
	}
	int pick = rngRange(&r->rng, total);
	for (int i = 0; i < n; i++) {
		if (pick < weight[i]) {
			return i;
		}
		pick -= weight[i];
	}
	return NONE;
}

// ---------------------------------------------------------------------------
// Relics, augments and economy
// ---------------------------------------------------------------------------

const PerkDef* relicAt(const Run* r, int i) { return &r->rdata->relics[r->relics[i]]; }

const PerkDef* augmentAt(const Run* r, int i) { return &r->rdata->augments[r->augments[i]]; }

int econSum(const Run* r, int econ)
{
	int sum = 0;
	for (int i = 0; i < r->relicCount; i++) {
		if (relicAt(r, i)->econ == econ) {
			sum += relicAt(r, i)->econValue;
		}
	}
	for (int i = 0; i < r->augmentCount; i++) {
		if (augmentAt(r, i)->econ == econ) {
			sum += augmentAt(r, i)->econValue;
		}
	}
	return sum;
}

// Breadbug hoard: the active tier of the first EFFECT_HOARD trait for the units on the player's
// board (distinct types, as in combat). Returns the tier's params, or null when none is active.
const short* hoardParams(const Run* r)
{
	const Data* data = r->data;
	for (int t = 0; t < data->traitCount && t < MAX_TRAITS; t++) {
		if (data->traits[t].effect != EFFECT_HOARD) {
			continue;
		}
		unsigned char seen[MAX_UNIT_TYPES];
		for (int k = 0; k < MAX_UNIT_TYPES; k++) {
			seen[k] = 0;
		}
		int count = 0;
		for (int h = 0; h < SIDE_HEXES; h++) {
			int type = r->player.board[h].type;
			if (type >= 0 && type < data->unitCount && type < MAX_UNIT_TYPES && !seen[type] && hasTrait(data->units[type], t)) {
				seen[type] = 1;
				count++;
			}
		}
		int tier = traitTier(&data->traits[t], count);
		return tier == NONE ? 0 : data->traits[t].params[tier];
	}
	return 0;
}

int hoardGold(const Run* r)
{
	const short* p = hoardParams(r);
	return p ? p[0] : 0;
}

int hoardInterestCap(const Run* r)
{
	const short* p = hoardParams(r);
	return p ? p[1] : 0;
}

int interestNow(const Run* r)
{
	int interest = r->player.gold > 0 ? r->player.gold / 10 : 0;
	int cap      = runInterestCap(r);
	return interest > cap ? cap : interest;
}

const ActTuning* actTuning(const Run* r) { return &r->rdata->tuning->acts[clampInt(r->act, 0, MAX_ACTS - 1)]; }

void takeInstant(Run* r, const PerkDef* perk)
{
	r->player.gold += perk->instantGold;
	addXp(&r->player, perk->instantXp);
}

int takeRelic(Run* r, int relic)
{
	if (relic < 0 || relic >= r->rdata->relicCount || r->relicCount >= MAX_RELICS || runHasRelic(r, relic)) {
		return 0;
	}
	r->relics[r->relicCount++] = (short)relic;
	takeInstant(r, &r->rdata->relics[relic]);
	return 1;
}

int hasAugment(const Run* r, int augment)
{
	for (int i = 0; i < r->augmentCount; i++) {
		if (r->augments[i] == augment) {
			return 1;
		}
	}
	return 0;
}

int takeAugment(Run* r, int augment)
{
	if (augment < 0 || augment >= r->rdata->augmentCount || r->augmentCount >= MAX_AUGMENTS || hasAugment(r, augment)) {
		return 0;
	}
	r->augments[r->augmentCount++] = (short)augment;
	takeInstant(r, &r->rdata->augments[augment]);
	return 1;
}

// A relic the run doesn't own, or NONE.
int randomFreeRelic(Run* r)
{
	int cand[MAX_RELICS * 2];
	int n = 0;
	for (int i = 0; i < r->rdata->relicCount && n < MAX_RELICS * 2; i++) {
		if (!runHasRelic(r, i)) {
			cand[n++] = i;
		}
	}
	if (n == 0) {
		return NONE;
	}
	return cand[rngRange(&r->rng, n)];
}

// ---------------------------------------------------------------------------
// Choose one of three
// ---------------------------------------------------------------------------

void enterAfterChoice(Run* r, int source)
{
	if (source == FROM_NODE) {
		r->node++;
		r->phase = RUN_NODE_PENDING;
	} else {
		runEnterShop(r);
	}
}

void clearChoice(Choice* c)
{
	c->kind   = CHOICE_NONE;
	c->source = FROM_NODE;
	c->count  = 0;
	for (int i = 0; i < MAX_CHOICES; i++) {
		c->id[i]    = NONE;
		c->price[i] = 0;
	}
}

// Fills a choice from the indices in `cand` (n of them). Returns the option count.
int fillFromList(Run* r, const int* cand, int n)
{
	int list[MAX_RELICS * 2];
	for (int i = 0; i < n && i < MAX_RELICS * 2; i++) {
		list[i] = cand[i];
	}
	int want = n < MAX_CHOICES ? n : MAX_CHOICES;
	shufflePrefix(&r->rng, list, n, want);
	for (int i = 0; i < want; i++) {
		r->choice.id[i] = (short)list[i];
	}
	return want;
}

// Opens a choice of `kind`. Some can't be filled (every relic owned): those pay
// gold and the run goes straight on.
void openChoice(Run* r, int kind, int source)
{
	clearChoice(&r->choice);
	r->choice.kind   = (unsigned char)kind;
	r->choice.source = (unsigned char)source;
	int cand[MAX_RELICS * 2];
	int n = 0;
	int count = 0;

	if (kind == CHOICE_RELIC) {
		for (int i = 0; i < r->rdata->relicCount && n < MAX_RELICS * 2; i++) {
			if (!runHasRelic(r, i)) {
				cand[n++] = i;
			}
		}
		count = fillFromList(r, cand, n);
	} else if (kind == CHOICE_AUGMENT) {
		for (int i = 0; i < r->rdata->augmentCount && n < MAX_RELICS * 2; i++) {
			if (!hasAugment(r, i)) {
				cand[n++] = i;
			}
		}
		count = fillFromList(r, cand, n);
	} else if (kind == CHOICE_UNIT) {
		// A gift is worth more than the reward after a normal win.
		int act = clampInt(r->act, 0, MAX_ACTS - 1);
		int lo  = (source == FROM_NODE || r->enemy.kind == COMBAT_BOSS) ? act + 2 : act + 1;
		int hi  = lo + 1;
		for (int i = 0; i < MAX_CHOICES; i++) {
			int cost = clampInt(lo + rngRange(&r->rng, hi - lo + 1), 1, MAX_COST);
			int type = pickOfCost(r, cost, r->choice.id, count);
			for (int c = cost - 1; type == NONE && c >= 1; c--) {
				type = pickOfCost(r, c, r->choice.id, count);
			}
			if (type != NONE) {
				r->choice.id[count++] = (short)type;
			}
		}
	} else if (kind == CHOICE_TRAINING) {
		// Traits of the units the player owns first, then any.
		unsigned char owned[MAX_TRAITS];
		for (int t = 0; t < MAX_TRAITS; t++) {
			owned[t] = 0;
		}
		for (int i = 0; i < SIDE_HEXES + BENCH_SLOTS; i++) {
			const UnitInst* u = i < SIDE_HEXES ? &r->player.board[i] : &r->player.bench[i - SIDE_HEXES];
			if (!validType(r->data, u->type)) {
				continue;
			}
			for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
				int t = r->data->units[(int)u->type].traits[k];
				if (t < MAX_TRAITS && t < r->data->traitCount) {
					owned[t] = 1;
				}
			}
		}
		int own[MAX_TRAITS];
		int other[MAX_TRAITS];
		int no = 0;
		int nx = 0;
		for (int t = 0; t < r->data->traitCount && t < MAX_TRAITS; t++) {
			if (r->trained[t] >= TRAIN_MAX) {
				continue;
			}
			if (owned[t]) {
				own[no++] = t;
			} else {
				other[nx++] = t;
			}
		}
		shuffle(&r->rng, own, no);
		shuffle(&r->rng, other, nx);
		for (int i = 0; i < no && count < MAX_CHOICES; i++) {
			r->choice.id[count++] = (short)own[i];
		}
		for (int i = 0; i < nx && count < MAX_CHOICES; i++) {
			r->choice.id[count++] = (short)other[i];
		}
	} else if (kind == CHOICE_GAMBLE) {
		int act = clampInt(r->act, 0, MAX_ACTS - 1);
		r->choice.id[0]    = GAMBLE_SAFE;
		r->choice.price[0] = 0;
		r->choice.id[1]    = GAMBLE_RISK;
		r->choice.price[1] = (short)(6 + 2 * act);
		r->choice.id[2]    = GAMBLE_JACKPOT;
		r->choice.price[2] = (short)(10 + 3 * act);
		count              = 3;
	}

	r->choice.count = (unsigned char)count;
	if (count == 0) {
		// Nothing to offer: a relic pick with every relic owned pays gold instead.
		r->player.gold += r->rdata->tuning->relicChoiceGold;
		clearChoice(&r->choice);
		enterAfterChoice(r, source);
		return;
	}
	r->phase = RUN_CHOICE;
}

// Gold of a gamble, by act.
int safeGold(int act) { return 5 + 2 * act; }
int riskPrize(int act) { return 3 * (6 + 2 * act) + 3 + act; }

// ---------------------------------------------------------------------------
// Enemy comps
// ---------------------------------------------------------------------------

const short kUnitPower[MAX_COST]    = { 10, 20, 38, 75, 145 };
const short kStarPower[MAX_STARS]   = { 100, 260, 720 };

// A free hex for a unit of this role near `col`, same row first, then the rows behind.
int freeEnemyHex(const unsigned char* used, int role, int col)
{
	static const signed char kRowOrder[3][4] = {
		{ 3, 2, 1, 0 }, // front
		{ 2, 3, 1, 0 }, // mid
		{ 1, 2, 0, 3 }, // back
	};
	int r = role < 0 || role > 2 ? 0 : role;
	for (int k = 0; k < 4; k++) {
		int row = kRowOrder[r][k];
		for (int d = 0; d < BOARD_COLS; d++) {
			for (int s = 0; s < 2; s++) {
				int c = s == 0 ? col - d : col + d;
				if (c < 0 || c >= BOARD_COLS) {
					continue;
				}
				int hex = row * BOARD_COLS + c;
				if (!used[hex]) {
					return hex;
				}
			}
		}
	}
	return NONE;
}

struct Filling {
	int slot;
	int type;
	int stars;
	int boss;
};

// ---------------------------------------------------------------------------
// Combat setup
// ---------------------------------------------------------------------------

void applyEnemyRule(const Run* r, Combat* c, const int* bossFighter, int bossCount)
{
	const EnemyRule* rule = &r->enemy.rule;
	if (rule->bossMana) {
		for (int i = 0; i < bossCount; i++) {
			Fighter* f = &c->fighters[bossFighter[i]];
			f->mana    = f->manaMax;
		}
	}
	if (rule->kind == ABIL_SHIELD) {
		for (int i = 0; i < c->fighterCount; i++) {
			Fighter* f = &c->fighters[i];
			if (f->side == 1) {
				int shield = f->maxHp * rule->pct / 100;
				if (shield > f->shield) {
					f->shield = shield;
				}
				if (rule->ticks > f->shieldTicks) {
					f->shieldTicks = rule->ticks;
				}
			}
		}
	} else if (rule->kind == ABIL_BURN && rule->ticks > 0) {
		for (int i = 0; i < c->fighterCount; i++) {
			Fighter* f = &c->fighters[i];
			if (f->side == 0) {
				int perTick = f->maxHp * rule->pct / 100 / rule->ticks;
				f->burnTicks   = rule->ticks;
				f->burnPerTick = perTick < 1 ? 1 : perTick;
			}
		}
	} else if (rule->kind == ABIL_STUN) {
		// The `count` foremost player units: highest own row first, then lowest index.
		unsigned char taken[MAX_FIGHTERS];
		for (int i = 0; i < MAX_FIGHTERS; i++) {
			taken[i] = 0;
		}
		for (int k = 0; k < rule->count; k++) {
			int best = NONE;
			for (int i = 0; i < c->fighterCount; i++) {
				const Fighter* f = &c->fighters[i];
				if (f->side != 0 || taken[i]) {
					continue;
				}
				if (best == NONE || hexRow(f->hex) > hexRow(c->fighters[best].hex)) {
					best = i;
				}
			}
			if (best == NONE) {
				break;
			}
			taken[best]                   = 1;
			c->fighters[best].stunTicks = rule->ticks;
		}
	}
}

// ---------------------------------------------------------------------------
// The run
// ---------------------------------------------------------------------------

void clearEnemy(EnemyComp* e)
{
	e->templateIndex = NONE;
	e->kind          = COMBAT_NORMAL;
	e->budget        = 0;
	e->points        = 0;
	e->count         = 0;
	for (int i = 0; i < MAX_ENEMY_UNITS; i++) {
		e->units[i].type  = NONE;
		e->units[i].stars = 0;
		e->units[i].hex   = NONE;
		e->units[i].boss  = 0;
	}
	e->rule.kind     = ABIL_NONE;
	e->rule.pct      = 0;
	e->rule.ticks    = 0;
	e->rule.count    = 0;
	e->rule.bossMana = 0;
}

void beginAct(Run* r)
{
	r->nodeCount = actMapGenerate(r->seed, r->act, r->nodes);
	r->node      = 0;
	r->actDone   = 0;
	r->attempt   = 0;
}

// Pays the end of a combat: income, interest, free XP (and the win extras).
void payOut(Run* r, int win)
{
	const RunTuning* tu = r->rdata->tuning;
	int interest        = interestNow(r);
	int income          = actTuning(r)->income + interest;
	if (win) {
		income += tu->winGold + econSum(r, ECON_GOLD_PER_WIN) + hoardGold(r);
	}
	r->player.gold += income;
	r->lastIncome   = income;
	r->lastInterest = interest;
	addXp(&r->player, tu->freeXp + econSum(r, ECON_XP_PER_COMBAT));
}

} // namespace

// ---------------------------------------------------------------------------
// Player helpers
// ---------------------------------------------------------------------------

int playerGiveUnit(Player* p, int type)
{
	int slot = NONE;
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type == NONE) {
			slot = i;
			break;
		}
	}
	if (slot == NONE) {
		return 0;
	}
	p->bench[slot].type  = (signed char)type;
	p->bench[slot].stars = 1;
	mergeUp(p, type);
	return 1;
}

namespace {

struct Owned {
	signed char type;
	unsigned char stars;
};

int ownedUnits(const Player* p, Owned* out)
{
	int n = 0;
	for (int i = 0; i < SIDE_HEXES; i++) {
		if (p->board[i].type >= 0) {
			out[n].type  = p->board[i].type;
			out[n].stars = p->board[i].stars;
			n++;
		}
	}
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type >= 0) {
			out[n].type  = p->bench[i].type;
			out[n].stars = p->bench[i].stars;
			n++;
		}
	}
	return n;
}

int strengthOf(const Data* data, const Owned* u)
{
	const UnitType* t = &data->units[u->type];
	int s             = u->stars - 1;
	int perSecond     = t->attackTicks > 0 ? t->attack[s] * TICKS_PER_SECOND / t->attackTicks : t->attack[s];
	return (t->hp[s] / 4) * (perSecond / 4 + 1);
}

// Free hex of the preferred row, else the nearest row, filling from the centre out.
int freePlayerHex(const Player* p, int prefRow)
{
	static const signed char kRowOrder[SIDE_ROWS][SIDE_ROWS] = {
		{ 0, 1, 2, 3 }, { 1, 0, 2, 3 }, { 2, 3, 1, 0 }, { 3, 2, 1, 0 },
	};
	static const signed char kCentreOut[BOARD_COLS] = { 3, 2, 4, 1, 5, 0, 6 };
	for (int r = 0; r < SIDE_ROWS; r++) {
		int row = kRowOrder[prefRow][r];
		for (int c = 0; c < BOARD_COLS; c++) {
			int hex = row * BOARD_COLS + kCentreOut[c];
			if (p->board[hex].type < 0) {
				return hex;
			}
		}
	}
	return NONE;
}

} // namespace

void playerAutoPlace(Player* p, const Data* data)
{
	Owned owned[SIDE_HEXES + BENCH_SLOTS];
	int strength[SIDE_HEXES + BENCH_SLOTS];
	int n = ownedUnits(p, owned);
	for (int i = 0; i < n; i++) {
		strength[i] = validType(data, owned[i].type) ? strengthOf(data, &owned[i]) : 0;
	}
	// Insertion sort, strongest first, stable.
	for (int i = 1; i < n; i++) {
		Owned u = owned[i];
		int s   = strength[i];
		int j   = i - 1;
		while (j >= 0 && strength[j] < s) {
			owned[j + 1]    = owned[j];
			strength[j + 1] = strength[j];
			j--;
		}
		owned[j + 1]    = u;
		strength[j + 1] = s;
	}
	for (int i = 0; i < SIDE_HEXES; i++) {
		p->board[i].type  = NONE;
		p->board[i].stars = 0;
	}
	for (int i = 0; i < BENCH_SLOTS; i++) {
		p->bench[i].type  = NONE;
		p->bench[i].stars = 0;
	}
	int onBoard = 0;
	int onBench = 0;
	for (int i = 0; i < n; i++) {
		int hex = NONE;
		if (onBoard < p->level && onBoard < SIDE_HEXES) {
			int range = data->units[owned[i].type].range;
			hex       = freePlayerHex(p, range <= 1 ? 3 : (range == 2 ? 2 : 0));
		}
		if (hex != NONE) {
			p->board[hex].type  = owned[i].type;
			p->board[hex].stars = owned[i].stars;
			onBoard++;
		} else if (onBench < BENCH_SLOTS) {
			p->bench[onBench].type  = owned[i].type;
			p->bench[onBench].stars = owned[i].stars;
			onBench++;
		}
	}
}

// ---------------------------------------------------------------------------
// Act map
// ---------------------------------------------------------------------------

int actMapGenerate(unsigned int seed, int act, Node out[MAX_NODES])
{
	Rng rng;
	rngSeed(&rng, mixSeed(mixSeed(seed, MAP_RNG_SALT), (unsigned int)act + 1));

	// 9 nodes with 5 combats, 10 with 5, or 10 with 6; the boss is one of the combats and last.
	int shape   = rngRange(&rng, 3);
	int combats = shape == 2 ? 6 : 5;
	int total   = shape == 0 ? 9 : 10;
	int enc     = total - combats;
	int body    = total - 1; // nodes before the boss
	int fights  = combats - 1; // combats before the boss

	// Elite ordinals: never the first combat. Later acts with six combats have two.
	int elites = (act >= 1 && combats == 6) ? 2 : 1;
	int ord[8];
	int nord = 0;
	for (int i = 1; i < fights; i++) {
		ord[nord++] = i;
	}
	shufflePrefix(&rng, ord, nord, elites);
	unsigned char isElite[8];
	for (int i = 0; i < 8; i++) {
		isElite[i] = 0;
	}
	for (int i = 0; i < elites && i < nord; i++) {
		isElite[ord[i]] = 1;
	}

	// Which of the body positions are encounters: random, but the first node of the
	// first act is a combat and no three encounters come in a row.
	unsigned char isEnc[MAX_NODES];
	for (int attempt = 0; attempt < 64; attempt++) {
		int pos[MAX_NODES];
		for (int i = 0; i < body; i++) {
			pos[i]   = i;
			isEnc[i] = 0;
		}
		shufflePrefix(&rng, pos, body, enc);
		for (int i = 0; i < enc; i++) {
			isEnc[pos[i]] = 1;
		}
		bool ok = !(act == 0 && isEnc[0]);
		for (int i = 0; i + 2 < body; i++) {
			if (isEnc[i] && isEnc[i + 1] && isEnc[i + 2]) {
				ok = false;
			}
		}
		if (ok) {
			break;
		}
		if (attempt == 63) {
			for (int i = 0; i < body; i++) {
				isEnc[i] = 0;
			}
			for (int k = 0; k < enc; k++) {
				isEnc[1 + k * (body - 1) / enc] = 1;
			}
		}
	}

	// Encounter kinds: one each of relic, gift, gamble and training, plus a fifth when there are five.
	int kinds[5];
	kinds[0] = NODE_RELIC;
	kinds[1] = NODE_GIFT;
	kinds[2] = NODE_GAMBLE;
	kinds[3] = NODE_TRAINING;
	static const int kExtra[3] = { NODE_RELIC, NODE_GIFT, NODE_TRAINING };
	kinds[4]                   = kExtra[rngRange(&rng, 3)];
	shuffle(&rng, kinds, enc >= 5 ? 5 : 4);

	int ordinal = 0;
	int ek      = 0;
	for (int i = 0; i < body; i++) {
		out[i].combat = 0;
		if (isEnc[i]) {
			out[i].kind = (unsigned char)kinds[ek < 5 ? ek : 4];
			ek++;
		} else {
			out[i].kind   = (unsigned char)(isElite[ordinal] ? NODE_ELITE : NODE_COMBAT);
			out[i].combat = (unsigned char)ordinal;
			ordinal++;
		}
	}
	out[body].kind   = NODE_BOSS;
	out[body].combat = (unsigned char)ordinal;
	return total;
}

// ---------------------------------------------------------------------------
// Enemy generation
// ---------------------------------------------------------------------------

int unitPoints(int cost, int stars)
{
	cost  = clampInt(cost, 1, MAX_COST);
	stars = clampInt(stars, 1, MAX_STARS);
	return kUnitPower[cost - 1] * kStarPower[stars - 1] / 100;
}

int enemyBudget(const RunData* rdata, int act, int combat, int kind)
{
	const ActTuning* at = &rdata->tuning->acts[clampInt(act, 0, MAX_ACTS - 1)];
	int budget          = at->budgetBase + at->budgetStep * (combat < 0 ? 0 : combat);
	if (kind == COMBAT_ELITE) {
		budget = budget * rdata->tuning->eliteBudgetPct / 100;
	} else if (kind == COMBAT_BOSS) {
		budget = budget * rdata->tuning->bossBudgetPct / 100;
	}
	return budget;
}

void enemyGenerate(const Data* data, const RunData* rdata, unsigned int seed, int act, int node, int kind, EnemyComp* out)
{
	clearEnemy(out);
	act  = clampInt(act, 0, MAX_ACTS - 1);
	kind = clampInt(kind, COMBAT_NORMAL, COMBAT_BOSS);
	const RunTuning* tu = rdata->tuning;
	const ActTuning* at = &tu->acts[act];

	Node nodes[MAX_NODES];
	int nodeCount = actMapGenerate(seed, act, nodes);
	int ordinal   = 0;
	int eliteIdx  = 0;
	for (int i = 0; i < node && i < nodeCount; i++) {
		if (nodes[i].kind == NODE_ELITE) {
			eliteIdx++;
		}
	}
	if (node >= 0 && node < nodeCount && nodes[node].kind <= NODE_BOSS) {
		ordinal = nodes[node].combat;
	}
	out->kind   = kind;
	out->budget = enemyBudget(rdata, act, ordinal, kind);

	// The act's templates of this kind, in an order shuffled by the act's seed, so the
	// combats of an act take different ones.
	int list[MAX_TEMPLATE_LIST];
	int listCount = 0;
	for (int pass = 0; pass < 2 && listCount == 0; pass++) {
		for (int t = 0; t < rdata->templateCount && listCount < MAX_TEMPLATE_LIST; t++) {
			const EnemyTemplate* tp = &rdata->templates[t];
			if (tp->kind == kind && (pass == 1 || tp->act == act)) {
				list[listCount++] = t;
			}
		}
	}
	if (listCount == 0) {
		list[listCount++] = 0;
	}
	Rng perm;
	rngSeed(&perm, mixSeed(mixSeed(seed, PERM_RNG_SALT), (unsigned int)act * 4 + (unsigned int)kind));
	shuffle(&perm, list, listCount);
	int pick = kind == COMBAT_ELITE ? eliteIdx : (kind == COMBAT_BOSS ? 0 : ordinal);
	int tIdx = list[pick % listCount];
	const EnemyTemplate* tp = &rdata->templates[tIdx];
	out->templateIndex = tIdx;
	out->rule          = tp->rule;

	Rng rng;
	rngSeed(&rng, mixSeed(mixSeed(seed, ENEMY_RNG_SALT), (unsigned int)(act * 32 + node)));

	int remaining = out->budget;
	Filling fill[MAX_ENEMY_UNITS];
	int count   = 0;
	int maxUnits = at->maxUnits;
	if (maxUnits > MAX_ENEMY_UNITS) {
		maxUnits = MAX_ENEMY_UNITS;
	}

	// Fixed units first (the boss), whatever they cost.
	for (int s = 0; s < tp->slotCount && s < MAX_TEMPLATE_SLOTS; s++) {
		const TemplateSlot* sl = &tp->slots[s];
		if (!sl->fixed || sl->count == 0 || count >= MAX_ENEMY_UNITS) {
			continue;
		}
		int type = typeByEnemy(data, sl->candidates[0]);
		if (type == NONE) {
			continue;
		}
		fill[count].slot  = s;
		fill[count].type  = type;
		fill[count].stars = clampInt(sl->stars, 1, MAX_STARS);
		fill[count].boss  = 1;
		remaining -= unitPoints(costOf(data, type), fill[count].stars);
		count++;
	}

	// Then the slots in order: a random candidate that fits the budget and isn't too
	// large a share of it, heavier units more likely.
	for (int s = 0; s < tp->slotCount && s < MAX_TEMPLATE_SLOTS && count < maxUnits; s++) {
		const TemplateSlot* sl = &tp->slots[s];
		if (sl->fixed) {
			continue;
		}
		int types[SLOT_CANDIDATES];
		int weights[SLOT_CANDIDATES];
		int total    = 0;
		int cheapest = NONE;
		int cheapestPts = 0;
		for (int k = 0; k < sl->count && k < SLOT_CANDIDATES; k++) {
			int type = typeByEnemy(data, sl->candidates[k]);
			types[k]   = type;
			weights[k] = 0;
			if (type == NONE) {
				continue;
			}
			int cost = costOf(data, type);
			int pts  = unitPoints(cost, 1);
			if (pts > remaining) {
				continue;
			}
			if (cheapest == NONE || pts < cheapestPts) {
				cheapest    = k;
				cheapestPts = pts;
			}
			if (pts * 100 <= out->budget * tu->unitSharePct) {
				weights[k] = cost;
				total += cost;
			}
		}
		int chosen = NONE;
		if (total > 0) {
			int r = rngRange(&rng, total);
			for (int k = 0; k < sl->count && k < SLOT_CANDIDATES; k++) {
				if (r < weights[k]) {
					chosen = k;
					break;
				}
				r -= weights[k];
			}
		} else if (cheapest != NONE) {
			chosen = cheapest;
		}
		if (chosen == NONE) {
			continue;
		}
		fill[count].slot  = s;
		fill[count].type  = types[chosen];
		fill[count].stars = 1;
		fill[count].boss  = 0;
		remaining -= unitPoints(costOf(data, types[chosen]), 1);
		count++;
	}

	// A budget too small for any candidate still fields the cheapest unit of the first slot.
	if (count == 0) {
		for (int s = 0; s < tp->slotCount && s < MAX_TEMPLATE_SLOTS && count == 0; s++) {
			const TemplateSlot* sl = &tp->slots[s];
			int bestPts = 0;
			for (int k = 0; k < sl->count && k < SLOT_CANDIDATES; k++) {
				int type = typeByEnemy(data, sl->candidates[k]);
				if (type == NONE) {
					continue;
				}
				int pts = unitPoints(costOf(data, type), 1);
				if (count == 0 || pts < bestPts) {
					fill[0].slot  = s;
					fill[0].type  = type;
					fill[0].stars = 1;
					fill[0].boss  = 0;
					bestPts       = pts;
					count         = 1;
				}
			}
		}
	}

	// Spend what is left on star-ups of random non-boss units.
	for (int iter = 0; iter < 24; iter++) {
		int cand[MAX_ENEMY_UNITS];
		int nc = 0;
		for (int i = 0; i < count; i++) {
			if (fill[i].boss || fill[i].stars >= MAX_STARS) {
				continue;
			}
			int cost  = costOf(data, fill[i].type);
			int delta = unitPoints(cost, fill[i].stars + 1) - unitPoints(cost, fill[i].stars);
			if (delta <= remaining) {
				cand[nc++] = i;
			}
		}
		if (nc == 0) {
			break;
		}
		int i     = cand[rngRange(&rng, nc)];
		int cost  = costOf(data, fill[i].type);
		remaining -= unitPoints(cost, fill[i].stars + 1) - unitPoints(cost, fill[i].stars);
		fill[i].stars++;
	}

	// Hexes: the slot's row, its column jittered by one (the boss stays put).
	unsigned char used[SIDE_HEXES];
	for (int i = 0; i < SIDE_HEXES; i++) {
		used[i] = 0;
	}
	int points = 0;
	for (int i = 0; i < count; i++) {
		const TemplateSlot* sl = &tp->slots[fill[i].slot];
		int jitter = fill[i].boss ? 0 : rngRange(&rng, 3) - 1;
		int col    = clampInt((int)sl->col + jitter, 0, BOARD_COLS - 1);
		int hex    = freeEnemyHex(used, sl->role, col);
		if (hex == NONE) {
			continue;
		}
		used[hex] = 1;
		EnemyUnit* u = &out->units[out->count++];
		u->type  = (signed char)fill[i].type;
		u->stars = (unsigned char)fill[i].stars;
		u->hex   = (signed char)hex;
		u->boss  = (unsigned char)fill[i].boss;
		points += unitPoints(costOf(data, fill[i].type), fill[i].stars);
	}
	out->points = points;
}

// ---------------------------------------------------------------------------
// Perks
// ---------------------------------------------------------------------------

int runHasRelic(const Run* r, int relic)
{
	for (int i = 0; i < r->relicCount; i++) {
		if (r->relics[i] == relic) {
			return 1;
		}
	}
	return 0;
}

int runInterestCap(const Run* r) { return INTEREST_CAP_BASE + econSum(r, ECON_INTEREST_CAP) + hoardInterestCap(r); }

int runRerollCost(const Run* r)
{
	int cost = REROLL_BASE - econSum(r, ECON_REROLL_DISCOUNT);
	return cost < 1 ? 1 : cost;
}

int runIncomeNow(const Run* r, int win)
{
	int income = actTuning(r)->income + interestNow(r);
	if (win) {
		income += r->rdata->tuning->winGold + econSum(r, ECON_GOLD_PER_WIN) + hoardGold(r);
	}
	return income;
}

void runApplyPerks(const Run* r, Combat* c)
{
	const Data* data = c->data;
	const PerkDef* perks[MAX_RELICS + MAX_AUGMENTS];
	int np = 0;
	for (int i = 0; i < r->relicCount && np < MAX_RELICS + MAX_AUGMENTS; i++) {
		perks[np++] = relicAt(r, i);
	}
	for (int i = 0; i < r->augmentCount && np < MAX_RELICS + MAX_AUGMENTS; i++) {
		perks[np++] = augmentAt(r, i);
	}

	for (int i = 0; i < c->fighterCount; i++) {
		Fighter* f = &c->fighters[i];
		if (f->side != 0 || !validType(data, f->type)) {
			continue;
		}
		const UnitType& u = data->units[(int)f->type];
		int hpPct         = 0;
		int attackPct     = 0;
		int abilityPct    = 0;
		int hastePct      = 0;
		for (int k = 0; k < np; k++) {
			const PerkDef* p = perks[k];
			if (p->bonus == BONUS_NONE || (p->trait != TRAIT_NONE && !hasTrait(u, p->trait))) {
				continue;
			}
			switch (p->bonus) {
			case BONUS_HP_PCT:
				hpPct += p->value;
				break;
			case BONUS_ATTACK_PCT:
				attackPct += p->value;
				break;
			case BONUS_ARMOR:
				f->armor = (short)(f->armor + p->value);
				break;
			case BONUS_HASTE_PCT:
				hastePct += p->value;
				break;
			case BONUS_MANA_START:
				f->mana = (short)(f->mana + p->value);
				if (f->mana > f->manaMax) {
					f->mana = f->manaMax;
				}
				break;
			case BONUS_ABILITY_PCT:
				abilityPct += p->value;
				break;
			case BONUS_RESIST_ELEM:
				if (p->element > ELEM_NONE && p->element < ELEM_COUNT) {
					f->resist[p->element] = (short)clampInt(f->resist[p->element] + p->value, 0, 80);
				}
				break;
			case BONUS_LIFESTEAL_PCT:
				f->lifestealPct = (short)(f->lifestealPct + p->value);
				break;
			default:
				break;
			}
		}
		for (int t = 0; t < data->traitCount && t < MAX_TRAITS; t++) {
			if (r->trained[t] > 0 && hasTrait(u, t)) {
				hpPct += TRAIN_PCT * r->trained[t];
				attackPct += TRAIN_PCT * r->trained[t];
			}
		}
		if (hpPct > 0) {
			int delta = f->maxHp * hpPct / 100;
			f->maxHp += delta;
			f->hp += delta;
		}
		if (attackPct > 0) {
			f->attack += f->attack * attackPct / 100;
		}
		if (abilityPct > 0) {
			f->abilityPower += f->abilityPower * abilityPct / 100;
		}
		if (hastePct > 0) {
			int haste    = hastePct > 95 ? 95 : hastePct;
			int base     = f->attackTicks;
			int ticks    = base * (100 - haste) / 100;
			int minTicks = base < 5 ? base : 5;
			f->attackTicks = (short)(ticks < minTicks ? minTicks : ticks);
		}
	}
}

// ---------------------------------------------------------------------------
// Run lifecycle
// ---------------------------------------------------------------------------

void runStart(Run* r, const Data* data, unsigned int seed, int actCount)
{
	r->data  = data;
	r->rdata = defaultRunData();
	r->seed  = seed;
	rngSeed(&r->rng, mixSeed(seed, RUN_RNG_SALT));
	r->actCount = clampInt(actCount, 2, MAX_ACTS);
	r->act      = 0;
	r->lives    = r->rdata->tuning->lives;
	r->phase    = RUN_NODE_PENDING;
	beginAct(r);

	poolInit(&r->pool, data);
	playerInit(&r->player, 0, BOT_STANDARD);
	r->player.hp    = 1;
	r->player.gold  = r->rdata->tuning->startGold;
	r->player.level = clampInt(r->rdata->tuning->startLevel, 1, MAX_LEVEL);

	r->relicCount   = 0;
	r->augmentCount = 0;
	for (int i = 0; i < MAX_RELICS; i++) {
		r->relics[i] = NONE;
	}
	for (int i = 0; i < MAX_AUGMENTS; i++) {
		r->augments[i] = NONE;
	}
	for (int t = 0; t < MAX_TRAITS; t++) {
		r->trained[t] = 0;
	}
	clearChoice(&r->choice);
	for (int i = 0; i < RELIC_OFFERS; i++) {
		r->relicOffer[i] = NONE;
	}
	clearEnemy(&r->enemy);
	r->stats.combats = 0;
	r->stats.wins    = 0;
	r->stats.losses  = 0;
	r->stats.draws   = 0;
	r->stats.ticks   = 0;
	r->lastWinner    = NONE;
	r->lastTicks     = 0;
	r->lastKind      = COMBAT_NORMAL;
	r->lastAct       = 0;
	r->lastNode      = 0;
	r->lastIncome    = 0;
	r->lastInterest  = 0;
	r->lastGamble    = NONE;

	// Everyone starts with a random free 1-cost unit on the bench.
	int type = drawOfCost(r, 1);
	if (type != NONE) {
		playerGiveUnit(&r->player, type);
	}
	runEnterShop(r);
}

const Node* runCurrentNode(const Run* r)
{
	if (r->phase == RUN_WON || r->phase == RUN_LOST || r->node < 0 || r->node >= r->nodeCount) {
		return 0;
	}
	return &r->nodes[r->node];
}

int runPreviewEnemy(const Run* r, EnemyComp* out)
{
	const Node* n = runCurrentNode(r);
	if (n == 0 || n->kind > NODE_BOSS) {
		return 0;
	}
	enemyGenerate(r->data, r->rdata, r->seed, r->act, r->node, n->kind, out);
	return 1;
}

int runEnterNode(Run* r)
{
	const Node* n = runCurrentNode(r);
	if (r->phase != RUN_NODE_PENDING || n == 0) {
		return 0;
	}
	if (n->kind <= NODE_BOSS) {
		enemyGenerate(r->data, r->rdata, r->seed, r->act, r->node, n->kind, &r->enemy);
		r->phase = RUN_COMBAT;
		return 1;
	}
	int kind = CHOICE_RELIC;
	if (n->kind == NODE_GIFT) {
		kind = CHOICE_UNIT;
	} else if (n->kind == NODE_GAMBLE) {
		kind = CHOICE_GAMBLE;
	} else if (n->kind == NODE_TRAINING) {
		kind = CHOICE_TRAINING;
	}
	openChoice(r, kind, FROM_NODE);
	return 1;
}

int runChoose(Run* r, int index)
{
	if (r->phase != RUN_CHOICE || index < 0 || index >= r->choice.count) {
		return 0;
	}
	int id     = r->choice.id[index];
	int source = r->choice.source;
	int act    = clampInt(r->act, 0, MAX_ACTS - 1);

	switch (r->choice.kind) {
	case CHOICE_RELIC:
		if (!takeRelic(r, id)) {
			return 0;
		}
		break;
	case CHOICE_AUGMENT:
		if (!takeAugment(r, id)) {
			return 0;
		}
		break;
	case CHOICE_TRAINING:
		if (id < 0 || id >= MAX_TRAITS || r->trained[id] >= TRAIN_MAX) {
			return 0;
		}
		r->trained[id]++;
		break;
	case CHOICE_UNIT: {
		if (!validType(r->data, id)) {
			return 0;
		}
		int type = id;
		if (r->pool.left[type] == 0) {
			// Someone took the last copy since it was offered: any unit of that cost will do.
			type = drawOfCost(r, costOf(r->data, id));
		} else {
			r->pool.left[type]--;
		}
		if (type == NONE) {
			r->player.gold += costOf(r->data, id);
		} else if (!giveUnit(&r->player, type)) {
			r->pool.left[type]++; // no room: paid out in gold instead
			r->player.gold += costOf(r->data, type);
		}
		break;
	}
	case CHOICE_GAMBLE: {
		int stake = r->choice.price[index];
		if (stake > r->player.gold) {
			return 0;
		}
		r->lastGamble = NONE;
		if (id == GAMBLE_SAFE) {
			r->player.gold += safeGold(act);
		} else if (id == GAMBLE_RISK) {
			r->player.gold -= stake;
			int win        = rngRange(&r->rng, 100) < 50;
			r->lastGamble  = win;
			if (win) {
				r->player.gold += riskPrize(act);
			}
		} else {
			r->player.gold -= stake;
			int win       = rngRange(&r->rng, 100) < 40;
			r->lastGamble = win;
			if (win) {
				int relic = randomFreeRelic(r);
				if (relic == NONE || !takeRelic(r, relic)) {
					r->player.gold += 2 * stake;
				}
			}
		}
		break;
	}
	default:
		return 0;
	}

	clearChoice(&r->choice);
	enterAfterChoice(r, source);
	return 1;
}

unsigned int runCombatSeed(const Run* r)
{
	unsigned int h = r->seed;
	h              = mixSeed(h, (unsigned int)r->act + 1);
	h              = mixSeed(h, (unsigned int)r->node + 7);
	h              = mixSeed(h, (unsigned int)r->attempt + 13);
	return h;
}

int runStartCombat(Run* r, Combat* c)
{
	if (r->phase != RUN_COMBAT) {
		return 0;
	}
	combatInit(c, r->data, runCombatSeed(r));
	for (int h = 0; h < SIDE_HEXES; h++) {
		const UnitInst* u = &r->player.board[h];
		if (u->type >= 0) {
			combatAdd(c, 0, u->type, u->stars, combatHex(0, h));
		}
	}
	int boss[MAX_ENEMY_UNITS];
	int bossCount = 0;
	int topIndex  = NONE; // elite fights: the dearest unit is shown at boss size
	int topCost   = 0;
	for (int i = 0; i < r->enemy.count; i++) {
		const EnemyUnit* u = &r->enemy.units[i];
		int index          = combatAdd(c, 1, u->type, u->stars, combatHex(1, u->hex));
		if (index != NONE && u->boss) {
			boss[bossCount++] = index;
			c->bossMask |= 1u << index;
		}
		if (index != NONE && u->type >= 0 && r->data->units[u->type].cost > topCost) {
			topCost  = r->data->units[u->type].cost;
			topIndex = index;
		}
	}
	if (r->enemy.kind == COMBAT_ELITE && topIndex != NONE) {
		c->bossMask |= 1u << topIndex;
	}
	combatApplyTraits(c);
	runApplyPerks(r, c);
	applyEnemyRule(r, c, boss, bossCount);
	return 1;
}

void runFinishCombat(Run* r, const Combat* done)
{
	if (r->phase != RUN_COMBAT) {
		return;
	}
	Combat scratch;
	const Combat* result = done;
	if (done->winner == NONE) {
		scratch = *done;
		combatRun(&scratch);
		result = &scratch;
	}
	int win = result->winner == 0 ? 1 : 0;

	r->lastWinner = result->winner;
	r->lastTicks  = result->tick;
	r->lastKind   = r->enemy.kind;
	r->lastAct    = r->act;
	r->lastNode   = r->node;
	r->stats.combats++;
	r->stats.ticks += result->tick;
	if (result->winner == 2) {
		r->stats.draws++;
	}
	payOut(r, win);

	if (!win) {
		r->stats.losses++;
		r->lives--;
		r->attempt++;
		if (r->lives <= 0) {
			r->phase = RUN_LOST;
			return;
		}
		openChoice(r, CHOICE_AUGMENT, FROM_LOSS);
		return;
	}

	r->stats.wins++;
	// The old PvE reward: a random 1 or 2 cost unit if the bench has room.
	if (benchHasRoom(&r->player)) {
		int cost = 1 + rngRange(&r->rng, 2);
		int type = drawOfCost(r, cost);
		if (type == NONE) {
			type = drawOfCost(r, 3 - cost);
		}
		if (type != NONE) {
			playerGiveUnit(&r->player, type);
		}
	}
	r->attempt = 0;
	r->node++;
	if (r->enemy.kind == COMBAT_BOSS) {
		if (r->act + 1 >= r->actCount) {
			r->phase = RUN_WON;
			return;
		}
		r->actDone = 1;
	}
	if (r->enemy.kind == COMBAT_ELITE) {
		openChoice(r, CHOICE_RELIC, FROM_WIN);
	} else if (r->enemy.kind == COMBAT_BOSS || rngRange(&r->rng, 100) < WIN_REWARD_PCT) {
		openChoice(r, CHOICE_UNIT, FROM_WIN);
	} else {
		runEnterShop(r);
	}
}

int runResolveCombat(Run* r)
{
	Combat c;
	if (!runStartCombat(r, &c)) {
		return NONE;
	}
	combatRun(&c);
	int winner = c.winner;
	runFinishCombat(r, &c);
	return winner;
}

// ---------------------------------------------------------------------------
// Shop phase
// ---------------------------------------------------------------------------

namespace {

void rollRelicOffers(Run* r)
{
	int cand[MAX_RELICS * 2];
	int n = 0;
	for (int i = 0; i < r->rdata->relicCount && n < MAX_RELICS * 2; i++) {
		if (!runHasRelic(r, i)) {
			cand[n++] = i;
		}
	}
	shufflePrefix(&r->rng, cand, n, RELIC_OFFERS);
	for (int i = 0; i < RELIC_OFFERS; i++) {
		r->relicOffer[i] = (signed char)(i < n ? cand[i] : NONE);
	}
}

} // namespace

void runEnterShop(Run* r)
{
	r->phase = RUN_SHOP;
	shopRoll(&r->player, &r->pool, r->data, &r->rng);
	rollRelicOffers(r);
}

int runShopBuy(Run* r, int slot)
{
	if (r->phase != RUN_SHOP) {
		return 0;
	}
	return shopBuy(&r->player, &r->pool, r->data, slot);
}

int runShopSell(Run* r, int where, int slot)
{
	if (r->phase == RUN_COMBAT || r->phase == RUN_WON || r->phase == RUN_LOST) {
		return 0;
	}
	return unitSell(&r->player, &r->pool, r->data, where, slot);
}

int runShopReroll(Run* r)
{
	if (r->phase != RUN_SHOP) {
		return 0;
	}
	int cost = runRerollCost(r);
	if (r->player.gold < cost) {
		return 0;
	}
	// shopReroll charges REROLL_BASE: lend it the difference and take the cost.
	int lent = REROLL_BASE - cost;
	r->player.gold += lent;
	if (!shopReroll(&r->player, &r->pool, r->data, &r->rng)) {
		r->player.gold -= lent;
		return 0;
	}
	return 1;
}

int runShopBuyXp(Run* r)
{
	if (r->phase != RUN_SHOP) {
		return 0;
	}
	return buyXp(&r->player);
}

int runShopBuyRelic(Run* r, int offer)
{
	if (r->phase != RUN_SHOP || offer < 0 || offer >= RELIC_OFFERS || r->relicOffer[offer] == NONE) {
		return 0;
	}
	int relic = r->relicOffer[offer];
	int price = r->rdata->relics[relic].price;
	if (r->player.gold < price || !takeRelic(r, relic)) {
		return 0;
	}
	r->player.gold -= price;
	r->relicOffer[offer] = NONE;
	return 1;
}

int runShopRerollRelics(Run* r)
{
	int cost = r->rdata->tuning->relicRerollCost;
	if (r->phase != RUN_SHOP || r->player.gold < cost) {
		return 0;
	}
	r->player.gold -= cost;
	rollRelicOffers(r);
	return 1;
}

void runShopToggleLock(Run* r)
{
	if (r->phase == RUN_SHOP) {
		r->player.shopLocked = r->player.shopLocked ? 0 : 1;
	}
}

int runLeaveShop(Run* r)
{
	if (r->phase != RUN_SHOP) {
		return 0;
	}
	if (r->actDone) {
		r->act++;
		beginAct(r);
	}
	r->phase = RUN_NODE_PENDING;
	return 1;
}

// ---------------------------------------------------------------------------
// Self-play presets
// ---------------------------------------------------------------------------

namespace {

struct PresetUnit {
	short enemyId; // EEnemyTypeID, looked up in the data so a retune can't break the preset
	unsigned char stars; // 1-3, plus PRESET_BOSS: shown at boss size by a viewer (see Combat::bossMask)
	unsigned char hex;   // own-board hex: row * 7 + col, row 3 is the front
};

enum { PRESET_BOSS = 0x80 };

enum { PRESET_MAX_UNITS = 6 };

struct Preset {
	int count0;
	int count1;
	PresetUnit side0[PRESET_MAX_UNITS];
	PresetUnit side1[PRESET_MAX_UNITS];
};

// Front row is hexes 21-27, row 2 is 14-20, row 1 is 7-13, row 0 is 0-6.
const Preset kPresets[] = {
	// 0: 3v3 of cheap units: Kochappy (1), Tobi (3), UjiA (1) against BlueKochappy (1), ElecBug (1), YellowKochappy (3).
	{ 3, 3, { { 1, 1, 24 }, { 14, 1, 22 }, { 12, 1, 26 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
	        { { 44, 1, 24 }, { 28, 1, 17 }, { 45, 1, 22 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } },
	// 1: 3v3 of mid units: Chappy (2), UjiB (4), Frog (3) against MaroFrog (4), FireOtakara (2), Jigumo (1).
	{ 3, 3, { { 2, 1, 24 }, { 13, 1, 22 }, { 17, 1, 26 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
	        { { 18, 1, 24 }, { 59, 1, 17 }, { 63, 1, 22 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } },
	// 2: 4v4 with abilities: Frog (3, slam), FireOtakara (2, breath), ElecOtakara (3, stun), Jigumo (1, shield)
	//    against Chappy (2, strike), WaterOtakara (2, blast), UjiB (4, slam), UjiA (1, shield).
	{ 4, 4, { { 17, 1, 24 }, { 59, 1, 17 }, { 62, 1, 22 }, { 63, 1, 26 }, { 0, 0, 0 }, { 0, 0, 0 } },
	        { { 2, 1, 24 }, { 60, 1, 17 }, { 13, 1, 22 }, { 12, 1, 26 }, { 0, 0, 0 }, { 0, 0, 0 } } },
	// 3: 4v4 of 2, 3 and 4 costs, two of them 2 star: BlueChappy (4), Tank (2, 2 star), Kabuto (4), Fuefuki (2)
	//    against YellowChappy (4), GasOtakara (4), KumaChappy (4, 2 star), Wtank (3).
	{ 4, 4, { { 42, 1, 24 }, { 24, 2, 17 }, { 75, 1, 22 }, { 41, 1, 26 }, { 0, 0, 0 }, { 0, 0, 0 } },
	        { { 43, 1, 24 }, { 61, 1, 17 }, { 35, 2, 22 }, { 25, 1, 26 }, { 0, 0, 0 }, { 0, 0, 0 } } },
	// 4: 5v5 traits: five Grub-dogs (costs 1, 3, 2, 4, 4) against four Dweevils (costs 2, 2, 3, 4) and a Crustacean (1).
	{ 5, 5, { { 1, 1, 24 }, { 45, 1, 22 }, { 2, 1, 26 }, { 42, 1, 23 }, { 43, 1, 25 }, { 0, 0, 0 } },
	        { { 59, 1, 17 }, { 60, 1, 18 }, { 62, 1, 24 }, { 61, 1, 16 }, { 63, 1, 22 }, { 0, 0, 0 } } },
	// 5: 6v6 of costs 2 to 5: Emperor Bulblax (5), Damagumo (3), Houdai (3), SnakeWhole (3), SnakeCrow (2),
	//    MiniHoudai (2) against BigFoot (5), KumaChappy (4), Rkabuto (5), Hanachirashi (5), DangoMushi (5), Wtank (3).
	{ 6, 6, { { 53, 1, 24 }, { 56, 1, 22 }, { 66, 1, 17 }, { 70, 1, 26 }, { 34, 1, 23 }, { 78, 1, 10 } },
	        { { 69, 1, 24 }, { 35, 1, 22 }, { 95, 1, 17 }, { 55, 1, 18 }, { 94, 1, 26 }, { 25, 1, 14 } } },
	// 6: a boss against a team: Beady Long Legs (Damagumo, 56, 3 star, alone in the front) against
	//    Red Bulborb (2), Male Sheargrub (13), Yellow Wollywog (17) and Breadbug (38).
	{ 4, 1, { { 2, 1, 24 }, { 13, 1, 22 }, { 17, 1, 26 }, { 38, 1, 17 }, { 0, 0, 0 }, { 0, 0, 0 } },
	        { { 56, 3 | PRESET_BOSS, 24 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } },
};

enum { PRESET_COUNT = (int)(sizeof(kPresets) / sizeof(kPresets[0])) };

void addPresetSide(Combat* c, const Data* data, const PresetUnit* units, int count, int side)
{
	for (int i = 0; i < count; i++) {
		int n = typeCount(data);
		for (int t = 0; t < n; t++) {
			if (data->units[t].enemyId == units[i].enemyId) {
				int index = combatAdd(c, side, t, units[i].stars & ~PRESET_BOSS, combatHex(side, units[i].hex));
				if (index != NONE && (units[i].stars & PRESET_BOSS)) {
					c->bossMask |= 1u << index;
				}
				break;
			}
		}
	}
}

} // namespace

int selfplayPresetCount() { return PRESET_COUNT; }

void selfplaySetup(Combat* c, const Data* data, int preset, unsigned int seed)
{
	combatInit(c, data, seed);
	if (preset < 0 || preset >= PRESET_COUNT) {
		return;
	}
	const Preset* pr = &kPresets[preset];
	addPresetSide(c, data, pr->side0, pr->count0, 0);
	addPresetSide(c, data, pr->side1, pr->count1, 1);
	combatApplyTraits(c);
}

} // namespace ab
