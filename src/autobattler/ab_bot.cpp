#include "autobattler/ab_core.h"

// AI players (docs/autobattler/PLAN.md section 3, "Bots"). A bot only ever
// draws randomness from Game::rng, so a game replays exactly.
//
// One planning phase: buy what completes or grows a unit, level on the style's
// curve, roll with the money the style can spare, then field the strongest
// units. Conventions the plan leaves open:
// - Buying pairs and triples comes first; other buys must grow one of the
//   bot's two strongest traits (most distinct unit types owned), unless the
//   bot owns fewer units than its level, which it fills with the best buy.
// - Interest breakpoints (10/20/.../50 gold) are kept by every style except
//   when hp is under 50. Star-ups and filling the board may dip below them.
// - Rolling: STANDARD and REROLL (from level 5) roll down to 50 gold, FAST8 rolls down
//   to 20 from level 8, and a bot under 50 hp spends it all.

namespace ab {

namespace {

enum {
	MAX_OWNED       = SIDE_HEXES + BENCH_SLOTS,
	INTEREST_CAP    = 50,
	REROLL_RESERVE  = 30, // a reroll bot at level 5-6 keeps this much when buying units that only grow a trait
	LOW_HP          = 50, // under this hp a bot spends everything
	LOW_HP_STANDARD = 60, // the same for STANDARD from 4-1 on
	REROLL_COST     = 2,
	XP_COST         = 4,
	MAX_BUY_PASSES  = 24,
	MAX_ROLLS       = 30,
	SELL_MARGIN     = 400,
	SCORE_COMPLETE  = 10000,
	SCORE_PAIR      = 4000,
	SCORE_TOP_TRAIT = 800,
	SCORE_LIKE      = 150,
};

struct Owned {
	signed char type;
	unsigned char stars;
};

struct Ctx {
	Game* g;
	Player* p;
	int index;
	int sr;      // stage * 10 + round
	int allIn;   // spends everything, interest or not
	int top[2];  // the two strongest traits, NONE when the bot owns fewer
	unsigned char counts[MAX_TRAITS]; // distinct unit types owned per trait
};

int validType(const Data* data, int type) { return type >= 0 && type < data->unitCount && type < MAX_UNIT_TYPES; }

int validTrait(const Data* data, int trait) { return trait >= 0 && trait < data->traitCount && trait < MAX_TRAITS; }

int ownedUnits(const Player* p, Owned* out)
{
	int n = 0;
	for (int i = 0; i < SIDE_HEXES; i++) {
		if (p->board[i].type >= 0) {
			out[n].type    = p->board[i].type;
			out[n].stars   = p->board[i].stars;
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

int copiesOwned(const Player* p, int type, int stars)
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

int benchFree(const Player* p)
{
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type == NONE) {
			return i;
		}
	}
	return NONE;
}

// A fixed per-bot preference so equal traits break differently from bot to bot.
int taste(int player, int trait)
{
	unsigned int h = (unsigned int)trait * 2654435761u + (unsigned int)player * 40503u;
	return (int)((h >> 16) & 255);
}

void analyse(Ctx* x)
{
	const Data* data = x->g->data;
	for (int t = 0; t < MAX_TRAITS; t++) {
		x->counts[t] = 0;
	}
	Owned owned[MAX_OWNED];
	int n = ownedUnits(x->p, owned);
	unsigned char seen[MAX_UNIT_TYPES];
	for (int i = 0; i < MAX_UNIT_TYPES; i++) {
		seen[i] = 0;
	}
	for (int i = 0; i < n; i++) {
		int type = owned[i].type;
		if (!validType(data, type) || seen[type]) {
			continue;
		}
		seen[type] = 1;
		for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
			int t = data->units[type].traits[k];
			if (t != TRAIT_NONE && validTrait(data, t)) {
				x->counts[t]++;
			}
		}
	}
	x->top[0] = NONE;
	x->top[1] = NONE;
	for (int slot = 0; slot < 2; slot++) {
		int best = NONE;
		for (int t = 0; t < data->traitCount && t < MAX_TRAITS; t++) {
			if (x->counts[t] == 0 || t == x->top[0]) {
				continue;
			}
			if (best == NONE || x->counts[t] > x->counts[best]
			    || (x->counts[t] == x->counts[best] && taste(x->index, t) > taste(x->index, best))) {
				best = t;
			}
		}
		x->top[slot] = best;
	}
}

int isTop(const Ctx* x, int trait) { return trait != NONE && (trait == x->top[0] || trait == x->top[1]); }

// The level a style wants by this stage-round (stage * 10 + round).
int levelTarget(int style, int sr)
{
	switch (style) {
	case BOT_REROLL:
		return sr >= 51 ? 8 : (sr >= 41 ? 7 : (sr >= 32 ? 6 : (sr >= 25 ? 5 : 0)));
	case BOT_FAST8:
		return sr >= 62 ? 9 : (sr >= 42 ? 8 : 0);
	default:
		return sr >= 61 ? 9 : (sr >= 51 ? 8 : (sr >= 41 ? 7 : (sr >= 32 ? 6 : (sr >= 25 ? 5 : (sr >= 21 ? 4 : 0)))));
	}
}

// Gold the bot keeps back when buying units that only grow a trait.
int reserveFor(const Ctx* x)
{
	if (x->allIn) {
		return 0;
	}
	int interest = (x->p->gold / 10) * 10;
	if (interest > INTEREST_CAP) {
		interest = INTEREST_CAP;
	}
	switch (x->p->botStyle) {
	case BOT_REROLL:
		return x->p->level >= 7 ? interest : (x->p->level >= 5 ? REROLL_RESERVE : interest);
	case BOT_FAST8:
		return x->p->level >= 8 ? 20 : INTEREST_CAP;
	default:
		return interest;
	}
}

// Gold the bot keeps when rolling; rolls only while gold - 2 is at least this.
int rollFloor(const Ctx* x)
{
	if (x->allIn) {
		return 0;
	}
	switch (x->p->botStyle) {
	case BOT_REROLL:
		return x->p->level >= 5 ? INTEREST_CAP : 100000;
	case BOT_FAST8:
		return x->p->level >= 8 ? 20 : 100000;
	default:
		return INTEREST_CAP;
	}
}

int fillNeeded(const Ctx* x)
{
	Owned owned[MAX_OWNED];
	return ownedUnits(x->p, owned) < x->p->level;
}

// How much the bot wants this unit from the shop: -1 not at all. Sets whether it
// finishes a star-up or pairs a copy already owned.
int scoreType(const Ctx* x, int type, int* completes, int* pairs)
{
	const Data* data    = x->g->data;
	const UnitType* u   = &data->units[type];
	const Player* p     = x->p;
	int c1              = copiesOwned(p, type, 1);
	int any             = c1 + copiesOwned(p, type, 2) + copiesOwned(p, type, 3);
	int cost            = u->cost;
	*completes          = c1 >= 2 ? 1 : 0;
	*pairs              = c1 >= 1 ? 1 : 0;
	int fill            = fillNeeded(x);

	int score = cost * 30;
	if (*completes) {
		score = SCORE_COMPLETE + cost * 50;
	} else if (*pairs) {
		score = SCORE_PAIR + cost * 20;
	}
	int traitScore = 0;
	for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
		int t = u->traits[k];
		if (t == TRAIT_NONE || !validTrait(data, t) || any) {
			continue;
		}
		if (isTop(x, t)) {
			traitScore += SCORE_TOP_TRAIT;
		} else if (x->counts[t] > 0) {
			traitScore += SCORE_LIKE;
		}
	}
	score += traitScore;

	int useful = *completes || *pairs || traitScore >= SCORE_TOP_TRAIT || fill;
	if (!useful) {
		return -1;
	}
	// Reroll bots chase three-star cheap units until level 6.
	if (p->botStyle == BOT_REROLL && p->level <= 5 && cost > 2 && !*completes && !fill) {
		return -1;
	}
	return score;
}

// What the bot would lose by selling a bench unit.
int keepScore(const Ctx* x, int type, int stars)
{
	const Data* data  = x->g->data;
	const UnitType* u = &data->units[type];
	int score         = u->cost * 100 + stars * 300;
	if (copiesOwned(x->p, type, stars) >= 2) {
		score += 500;
	}
	for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
		if (u->traits[k] != TRAIT_NONE && isTop(x, u->traits[k])) {
			score += 200;
		}
	}
	return score;
}

// Sells the least useful 1 star bench unit if the candidate is clearly better.
int sellWorst(const Ctx* x, int candidate)
{
	int worst      = NONE;
	int worstScore = 0;
	for (int i = 0; i < BENCH_SLOTS; i++) {
		const UnitInst* u = &x->p->bench[i];
		if (u->type < 0 || u->stars != 1 || !validType(x->g->data, u->type)) {
			continue;
		}
		int s = keepScore(x, u->type, u->stars);
		if (worst == NONE || s < worstScore) {
			worst      = i;
			worstScore = s;
		}
	}
	if (worst == NONE || candidate < worstScore + SELL_MARGIN) {
		return 0;
	}
	return unitSell(x->p, &x->g->pool, x->g->data, WHERE_BENCH, worst) > 0 ? 1 : 0;
}

// Buys from the current shop until nothing it wants and can afford is left.
void buyPass(Ctx* x)
{
	Game* g    = x->g;
	Player* p  = x->p;
	int skip   = 0;
	for (int pass = 0; pass < MAX_BUY_PASSES; pass++) {
		analyse(x);
		int reserve = reserveFor(x);
		int fill    = fillNeeded(x);
		int best    = NONE;
		int bestScore = -1;
		int bestCompletes = 0;
		for (int slot = 0; slot < SHOP_SLOTS; slot++) {
			int type = p->shop[slot];
			if ((skip & (1 << slot)) || !validType(g->data, type)) {
				continue;
			}
			int cost = g->data->units[type].cost;
			if (p->gold < cost) {
				continue;
			}
			int completes = 0;
			int pairs     = 0;
			int score     = scoreType(x, type, &completes, &pairs);
			if (score < 0) {
				continue;
			}
			int ignoresReserve = completes || fill || (p->botStyle == BOT_REROLL && pairs && cost <= 2);
			if (!ignoresReserve && p->gold - cost < reserve) {
				continue;
			}
			score += rngRange(&g->rng, 50);
			if (score > bestScore) {
				best          = slot;
				bestScore     = score;
				bestCompletes = completes;
			}
		}
		if (best == NONE) {
			return;
		}
		if (benchFree(p) == NONE && !bestCompletes && !sellWorst(x, bestScore)) {
			skip |= 1 << best;
			continue;
		}
		if (!shopBuy(p, &g->pool, g->data, best)) {
			skip |= 1 << best;
		}
	}
}

// Buys XP up to the level the style wants by now.
void levelUp(Ctx* x)
{
	Player* p = x->p;
	int target = levelTarget(p->botStyle, x->sr);
	while (p->level < target && p->level < MAX_LEVEL && p->gold >= XP_COST) {
		if (!buyXp(p)) {
			break;
		}
	}
	if (p->botStyle == BOT_FAST8) {
		// Saving to 50: only the surplus goes into levels.
		while (p->level < 8 && p->gold - XP_COST >= INTEREST_CAP) {
			if (!buyXp(p)) {
				break;
			}
		}
	}
}

// ---------------------------------------------------------------------------
// Placing
// ---------------------------------------------------------------------------

int strengthOf(const Ctx* x, const Owned* u)
{
	const UnitType* t = &x->g->data->units[u->type];
	int s             = u->stars - 1;
	int perSecond     = t->attackTicks > 0 ? t->attack[s] * TICKS_PER_SECOND / t->attackTicks : t->attack[s];
	int strength      = (t->hp[s] / 4) * (perSecond / 4 + 1);
	for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
		if (t->traits[k] != TRAIT_NONE && isTop(x, t->traits[k])) {
			strength += strength / 4;
		}
	}
	return strength;
}

// Free hex of the preferred row, else the nearest row, filling from the centre out.
int freeHex(const Player* p, int prefRow)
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

void place(Ctx* x)
{
	Player* p = x->p;
	analyse(x);
	Owned owned[MAX_OWNED];
	int strength[MAX_OWNED];
	int n = ownedUnits(p, owned);
	for (int i = 0; i < n; i++) {
		strength[i] = validType(x->g->data, owned[i].type) ? strengthOf(x, &owned[i]) : 0;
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
			int range = x->g->data->units[owned[i].type].range;
			hex       = freeHex(p, range <= 1 ? 3 : (range == 2 ? 2 : 0));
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

} // namespace

void botPlan(Game* g, int player)
{
	if (player < 0 || player >= g->playerCount || !g->players[player].alive) {
		return;
	}
	Ctx x;
	x.g      = g;
	x.p      = &g->players[player];
	x.index  = player;
	x.sr     = g->stage * 10 + g->round;
	x.top[0] = NONE;
	x.top[1] = NONE;
	for (int t = 0; t < MAX_TRAITS; t++) {
		x.counts[t] = 0;
	}
	Player* p = x.p;
	x.allIn   = (p->hp < LOW_HP || (p->botStyle == BOT_STANDARD && x.sr >= 41 && p->hp < LOW_HP_STANDARD)) ? 1 : 0;
	p->shopLocked = 0;

	buyPass(&x);
	levelUp(&x);
	buyPass(&x);

	for (int rolls = 0; rolls < MAX_ROLLS; rolls++) {
		if (p->gold - REROLL_COST < rollFloor(&x) || p->gold < REROLL_COST) {
			break;
		}
		if (!shopReroll(p, &g->pool, g->data, &g->rng)) {
			break;
		}
		buyPass(&x);
	}
	place(&x);
}

} // namespace ab
