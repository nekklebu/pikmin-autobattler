#include "autobattler/ab_core.h"

// Test players for the roguelite run (docs/autobattler/ROGUELITE.md). Used by sim
// and the tests only: the game has a human. They draw randomness from Run::rng
// only, so a run replays exactly.
//
// GREEDY: buys pairs and triples first, then units that grow its two strongest
// traits; keeps interest breakpoints unless the next fight is an elite, a boss or a
// retry; levels on a curve of combats won; buys the best relic it can afford; fields
// its strongest units up to the level cap.
// SCRIPTED: spends everything every phase on the best-value shop unit (a star-up
// first, then the highest cost), buys XP with leftover gold on the greedy level curve until its sixth win and one level below it after,
// never rerolls, buys no relics, never saves, and takes the first option of every
// relic, augment and training pick (it still takes the best unit of a unit pick).

namespace ab {

namespace {

enum {
	MAX_OWNED       = SIDE_HEXES + BENCH_SLOTS,
	INTEREST_KEEP   = 10, // the greedy player keeps at most this much for interest
	MAX_BUY_PASSES  = 24,
	MAX_ROLLS       = 30,
	SELL_MARGIN     = 400,
	SCORE_COMPLETE  = 10000,
	SCORE_PAIR      = 4000,
	SCORE_TOP_TRAIT = 800,
	SCORE_LIKE      = 150,
	XP_COST         = 4,
};

struct Owned {
	signed char type;
	unsigned char stars;
};

struct Ctx {
	Run* r;
	Player* p;
	int greedy;
	int allIn;  // spends everything, interest or not
	int top[2]; // the two strongest traits, NONE when the player owns fewer
	unsigned char counts[MAX_TRAITS]; // distinct unit types owned per trait
};

int validType(const Data* data, int type) { return type >= 0 && type < data->unitCount && type < MAX_UNIT_TYPES; }

int validTrait(const Data* data, int trait) { return trait >= 0 && trait < data->traitCount && trait < MAX_TRAITS; }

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

// A fixed per-run preference so equal traits break differently from run to run.
int taste(const Run* r, int trait)
{
	unsigned int h = (unsigned int)trait * 2654435761u + r->seed * 40503u;
	return (int)((h >> 16) & 255);
}

void analyse(Ctx* x)
{
	const Data* data = x->r->data;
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
			    || (x->counts[t] == x->counts[best] && taste(x->r, t) > taste(x->r, best))) {
				best = t;
			}
		}
		x->top[slot] = best;
	}
}

int isTop(const Ctx* x, int trait) { return trait != NONE && (trait == x->top[0] || trait == x->top[1]); }

// The level the greedy player wants after this many combats won.
int levelTarget(int wins)
{
	static const signed char kTarget[12] = { 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 7, 8 };
	return kTarget[wins < 0 ? 0 : (wins > 11 ? 11 : wins)];
}

// True when the next fight is worth everything: a retry, an elite or a boss.
int nextIsBig(const Run* r)
{
	const Node* n = runCurrentNode(r);
	if (r->attempt > 0) {
		return 1;
	}
	return n != 0 && (n->kind == NODE_ELITE || n->kind == NODE_BOSS);
}

// Gold the greedy player keeps back when buying units that only grow a trait.
int reserveFor(const Ctx* x)
{
	if (!x->greedy || x->allIn) {
		return 0;
	}
	int interest = (x->p->gold / 10) * 10;
	return interest > INTEREST_KEEP ? INTEREST_KEEP : interest;
}

int fillNeeded(const Ctx* x)
{
	Owned owned[MAX_OWNED];
	return ownedUnits(x->p, owned) < x->p->level;
}

// How much the player wants this unit from the shop: -1 not at all.
int scoreType(const Ctx* x, int type, int* completes, int* pairs)
{
	const Data* data  = x->r->data;
	const UnitType* u = &data->units[type];
	const Player* p   = x->p;
	int c1            = copiesOwned(p, type, 1);
	int any           = c1 + copiesOwned(p, type, 2) + copiesOwned(p, type, 3);
	int cost          = u->cost;
	*completes        = c1 >= 2 ? 1 : 0;
	*pairs            = c1 >= 1 ? 1 : 0;

	if (!x->greedy) {
		int score = cost * 100;
		if (*completes) {
			score += SCORE_COMPLETE;
		} else if (*pairs) {
			score += SCORE_PAIR;
		}
		return score;
	}

	int fill  = fillNeeded(x);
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
	return useful ? score : -1;
}

// What the player would lose by selling a bench unit.
int keepScore(const Ctx* x, int type, int stars)
{
	const UnitType* u = &x->r->data->units[type];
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
		if (u->type < 0 || u->stars != 1 || !validType(x->r->data, u->type)) {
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
	return unitSell(x->p, &x->r->pool, x->r->data, WHERE_BENCH, worst) > 0 ? 1 : 0;
}

// Buys from the current shop until nothing it wants and can afford is left.
void buyPass(Ctx* x)
{
	Run* r    = x->r;
	Player* p = x->p;
	int skip  = 0;
	for (int pass = 0; pass < MAX_BUY_PASSES; pass++) {
		analyse(x);
		int reserve       = reserveFor(x);
		int fill          = fillNeeded(x);
		int best          = NONE;
		int bestScore     = -1;
		int bestCompletes = 0;
		for (int slot = 0; slot < SHOP_SLOTS; slot++) {
			int type = p->shop[slot];
			if ((skip & (1 << slot)) || !validType(r->data, type)) {
				continue;
			}
			int cost = r->data->units[type].cost;
			if (p->gold < cost) {
				continue;
			}
			int completes = 0;
			int pairs     = 0;
			int score     = scoreType(x, type, &completes, &pairs);
			if (score < 0) {
				continue;
			}
			int ignoresReserve = completes || fill;
			if (!ignoresReserve && p->gold - cost < reserve) {
				continue;
			}
			score += rngRange(&r->rng, 50);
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
		if (!shopBuy(p, &r->pool, r->data, best)) {
			skip |= 1 << best;
		}
	}
}

// How good a relic or augment is for this player, roughly in "gold worth".
int perkScore(const Ctx* x, const PerkDef* perk)
{
	const Data* data = x->r->data;
	Owned owned[MAX_OWNED];
	int n        = ownedUnits(x->p, owned);
	int withTrait = 0;
	for (int i = 0; i < n; i++) {
		if (perk->trait != TRAIT_NONE && validType(data, owned[i].type)) {
			for (int k = 0; k < MAX_UNIT_TRAITS; k++) {
				if (data->units[owned[i].type].traits[k] == perk->trait) {
					withTrait++;
				}
			}
		}
	}
	int per = 0; // worth of the combat bonus for a whole team
	switch (perk->bonus) {
	case BONUS_HP_PCT:
	case BONUS_ATTACK_PCT:
	case BONUS_HASTE_PCT:
		per = perk->value * 10;
		break;
	case BONUS_ARMOR:
		per = perk->value * 8;
		break;
	case BONUS_MANA_START:
		per = perk->value * 4;
		break;
	case BONUS_ABILITY_PCT:
		per = perk->value * 6;
		break;
	case BONUS_RESIST_ELEM:
		per = perk->value * 2;
		break;
	case BONUS_LIFESTEAL_PCT:
		per = perk->value * 12;
		break;
	default:
		break;
	}
	if (perk->trait != TRAIT_NONE) {
		per = n > 0 ? per * withTrait / n : 0;
	}
	int score = per;
	switch (perk->econ) {
	case ECON_GOLD_PER_WIN:
		score += perk->econValue * 60;
		break;
	case ECON_REROLL_DISCOUNT:
		score += 120;
		break;
	case ECON_INTEREST_CAP:
		score += perk->econValue * 50;
		break;
	case ECON_XP_PER_COMBAT:
		score += perk->econValue * 40;
		break;
	default:
		break;
	}
	return score + perk->instantGold * 15 + perk->instantXp * 12;
}

// Buys the best relic on offer that it can pay for and keep its reserve behind.
void buyRelics(Ctx* x)
{
	Run* r = x->r;
	for (int round = 0; round < RELIC_OFFERS; round++) {
		int best      = NONE;
		int bestScore = 0;
		for (int i = 0; i < RELIC_OFFERS; i++) {
			int relic = r->relicOffer[i];
			if (relic == NONE) {
				continue;
			}
			const PerkDef* perk = &r->rdata->relics[relic];
			if (x->p->gold < perk->price) {
				continue;
			}
			int score = perkScore(x, perk);
			if (score > bestScore) {
				best      = i;
				bestScore = score;
			}
		}
		if (best == NONE || !runShopBuyRelic(r, best)) {
			return;
		}
	}
}

// Buys XP up to the level the player wants by now.
void levelUp(Ctx* x)
{
	Player* p = x->p;
	if (x->greedy) {
		int target = levelTarget(x->r->stats.wins);
		if (x->allIn && target < p->level + 1 && x->r->stats.wins >= 2) {
			target = p->level + 1;
		}
		int keep = x->allIn ? 0 : reserveFor(x);
		while (p->level < target && p->level < MAX_LEVEL && p->gold - XP_COST >= keep) {
			if (!runShopBuyXp(x->r)) {
				break;
			}
		}
		return;
	}
	// Scripted: on the greedy curve through the first act, a level behind it after, paid from what the units left over.
	int target = levelTarget(x->r->stats.wins) - (x->r->stats.wins >= 6 ? 1 : 0);
	while (p->level < target && p->level < MAX_LEVEL && p->gold >= XP_COST) {
		if (!runShopBuyXp(x->r)) {
			break;
		}
	}
}

// ---------------------------------------------------------------------------
// Placing
// ---------------------------------------------------------------------------

int strengthOf(const Ctx* x, const Owned* u)
{
	const UnitType* t = &x->r->data->units[u->type];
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
	if (!x->greedy) {
		playerAutoPlace(x->p, x->r->data);
		return;
	}
	Player* p = x->p;
	analyse(x);
	Owned owned[MAX_OWNED];
	int strength[MAX_OWNED];
	int n = ownedUnits(p, owned);
	for (int i = 0; i < n; i++) {
		strength[i] = validType(x->r->data, owned[i].type) ? strengthOf(x, &owned[i]) : 0;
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
			int range = x->r->data->units[owned[i].type].range;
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

void initCtx(Ctx* x, Run* r, int skill)
{
	x->r      = r;
	x->p      = &r->player;
	x->greedy = skill == BOT_SKILL_GREEDY ? 1 : 0;
	x->allIn  = (!x->greedy || nextIsBig(r)) ? 1 : 0;
	x->top[0] = NONE;
	x->top[1] = NONE;
	for (int t = 0; t < MAX_TRAITS; t++) {
		x->counts[t] = 0;
	}
}

// Rolls while the gold left stays at or above the floor.
int rollFloor(const Ctx* x)
{
	if (!x->greedy) {
		return 100000; // never rerolls
	}
	if (x->allIn) {
		return 0;
	}
	// Holding a pair, it rolls on for the third copy; otherwise it keeps its interest.
	Owned owned[MAX_OWNED];
	int n = ownedUnits(x->p, owned);
	for (int i = 0; i < n; i++) {
		if (owned[i].stars < MAX_STARS && copiesOwned(x->p, owned[i].type, owned[i].stars) == 2) {
			return 0;
		}
	}
	return reserveFor(x);
}

} // namespace

void botShop(Run* r, int skill)
{
	if (r->phase != RUN_SHOP) {
		return;
	}
	Ctx x;
	initCtx(&x, r, skill);
	Player* p     = x.p;
	p->shopLocked = 0;

	buyPass(&x);
	if (x.greedy) {
		buyRelics(&x);
	}
	levelUp(&x);
	buyPass(&x);

	for (int rolls = 0; rolls < MAX_ROLLS; rolls++) {
		int cost = runRerollCost(r);
		if (p->gold - cost < rollFloor(&x) || p->gold < cost) {
			break;
		}
		if (!runShopReroll(r)) {
			break;
		}
		buyPass(&x);
	}
	if (x.greedy) {
		levelUp(&x);
	}
	place(&x);
}

int botChoose(const Run* r, int skill)
{
	if (skill == BOT_SKILL_SCRIPTED && r->choice.kind != CHOICE_GAMBLE && r->choice.kind != CHOICE_UNIT) {
		return 0; // the script takes the first relic, augment or training on offer
	}
	Ctx x;
	initCtx(&x, const_cast<Run*>(r), skill);
	analyse(&x);
	const Choice* ch = &r->choice;
	int best         = 0;
	int bestScore    = -1000000;
	for (int i = 0; i < ch->count; i++) {
		int score = 0;
		switch (ch->kind) {
		case CHOICE_RELIC:
			score = perkScore(&x, &r->rdata->relics[ch->id[i]]);
			break;
		case CHOICE_AUGMENT:
			score = perkScore(&x, &r->rdata->augments[ch->id[i]]);
			break;
		case CHOICE_UNIT: {
			int completes = 0;
			int pairs     = 0;
			score         = scoreType(&x, ch->id[i], &completes, &pairs);
			if (score < 0) {
				score = r->data->units[ch->id[i]].cost * 30;
			}
			break;
		}
		case CHOICE_TRAINING:
			score = ch->id[i] < MAX_TRAITS ? x.counts[ch->id[i]] * 100 + (skill == BOT_SKILL_GREEDY ? (isTop(&x, ch->id[i]) ? 50 : 0) : 0) : 0;
			break;
		case CHOICE_GAMBLE:
			// Greedy gambles when it can afford to lose the stake and still buy; scripted never.
			score = ch->id[i] == GAMBLE_SAFE ? 1 : (skill == BOT_SKILL_GREEDY && ch->id[i] == GAMBLE_RISK && r->player.gold >= ch->price[i] + 10 ? 2 : -1);
			break;
		default:
			break;
		}
		if (ch->price[i] > r->player.gold) {
			continue;
		}
		if (score > bestScore) {
			best      = i;
			bestScore = score;
		}
	}
	return best;
}

int botStep(Run* r, int skill)
{
	switch (r->phase) {
	case RUN_SHOP:
		botShop(r, skill);
		runLeaveShop(r);
		return 1;
	case RUN_NODE_PENDING: {
		// Re-field the board: a gift or reward may have added a unit since the shop.
		Ctx x;
		initCtx(&x, r, skill);
		place(&x);
		return runEnterNode(r) ? 1 : 0;
	}
	case RUN_CHOICE: {
		int pick = botChoose(r, skill);
		if (!runChoose(r, pick)) {
			for (int i = 0; i < r->choice.count; i++) {
				if (runChoose(r, i)) {
					break;
				}
			}
		}
		return 1;
	}
	case RUN_COMBAT:
		runResolveCombat(r);
		return 1;
	default:
		return 0;
	}
}

} // namespace ab
