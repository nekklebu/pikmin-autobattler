#include "autobattler/ab_core.h"

// Rounds, pairings, damage and elimination (docs/autobattler/PLAN.md section 3,
// "Rounds"), plus the self-play presets.
//
// Conventions the plan leaves open:
// - Round numbers: stage 1 has 3 rounds (all PvE), every later stage has 7
//   (rounds 1-6 PvP, round 7 PvE). Game::round counts from 1 inside the stage.
// - gameBeginPlanning pays income on every round, 1-1 included, and gives the
//   free 2 XP from 1-2 on.
// - A PvE round does not change streaks. A drawn PvE round counts as a loss.
// - A drawn PvP round leaves streaks alone; each side takes the damage the
//   other side's survivors would have dealt.
// - In a PvP pairing the lower player index takes side 0, shown or not, so a
//   shown round plays out exactly like a headless one. A ghost fight and a PvE
//   round always put the player on side 0.
// - Players who die in the same round are placed worst first (lowest hp, then
//   highest index). The last player left is never eliminated, only placed 1st.
// - After stage 9 every survivor is placed by hp, then by lower index.

namespace ab {

namespace {

enum {
	LAST_PVE_ROUND_STAGE1 = 3,
	ROUNDS_PER_STAGE      = 7,
	LAST_STAGE            = 9,
	PVE_LOSS_HP           = 2,
	PVE_WIN_GOLD          = 2,
	PAIR_ATTEMPTS         = 8,
};

const short kStageDamage[7] = { 0, 2, 5, 8, 10, 12, 17 };

int stageDamage(int stage)
{
	if (stage < 1) {
		return 0;
	}
	if (stage > 7) {
		return 150;
	}
	return kStageDamage[stage - 1];
}

unsigned int mixSeed(unsigned int h, unsigned int v)
{
	h = (h ^ v) * 16777619u;
	h ^= h >> 15;
	return h;
}

unsigned int combatSeed(const Game* g, int a, int b)
{
	unsigned int h = g->seed;
	h              = mixSeed(h, (unsigned int)g->roundCount);
	h              = mixSeed(h, (unsigned int)(g->stage * 16 + g->round));
	h              = mixSeed(h, (unsigned int)(a + 1));
	h              = mixSeed(h, (unsigned int)(b + 2));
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

int aliveCount(const Game* g)
{
	int n = 0;
	for (int i = 0; i < g->playerCount; i++) {
		if (g->players[i].alive) {
			n++;
		}
	}
	return n;
}

// Draws a unit of exactly this cost out of the pool, weighted by copies left.
int drawOfCost(Game* g, int cost)
{
	int n     = typeCount(g->data);
	int total = 0;
	for (int i = 0; i < n; i++) {
		if (costOf(g->data, i) == cost) {
			total += g->pool.left[i];
		}
	}
	if (total <= 0) {
		return NONE;
	}
	int r = rngRange(&g->rng, total);
	for (int i = 0; i < n; i++) {
		if (costOf(g->data, i) != cost) {
			continue;
		}
		if (r < g->pool.left[i]) {
			g->pool.left[i]--;
			return i;
		}
		r -= g->pool.left[i];
	}
	return NONE;
}

// Board hexes for creeps and presets: front row first, centre out.
const signed char kCentreOut[BOARD_COLS] = { 3, 2, 4, 1, 5, 0, 6 };

// ---------------------------------------------------------------------------
// Creeps
// ---------------------------------------------------------------------------

int typeByEnemy(const Data* data, int enemyId, int fallbackCost)
{
	int n = typeCount(data);
	for (int i = 0; i < n; i++) {
		if (data->units[i].enemyId == enemyId) {
			return i;
		}
	}
	for (int i = 0; i < n; i++) {
		if (data->units[i].cost == fallbackCost) {
			return i;
		}
	}
	return 0;
}

// EEnemyTypeID numbers of the Bulborb line: 1 EnemyID_Kochappy, 44 EnemyID_BlueKochappy,
// 2 EnemyID_Chappy, 42 EnemyID_BlueChappy, 43 EnemyID_YellowChappy,
// 35 EnemyID_KumaChappy, 53 EnemyID_KingChappy.
const short kCreepLine[5] = { 2, 42, 43, 35, 53 };

// Fills creep type and stars for this round and returns how many there are.
int creepWave(const Data* data, int stage, int round, int types[MAX_LEVEL], int stars[MAX_LEVEL])
{
	int count = 0;
	if (stage <= 1) {
		int dwarf = typeByEnemy(data, 1, 1);
		int blue  = typeByEnemy(data, 44, 1);
		count     = round <= 1 ? 1 : (round == 2 ? 2 : 3);
		for (int i = 0; i < count; i++) {
			types[i] = (round >= 3 && i == 2) ? blue : dwarf;
			stars[i] = 1;
		}
		return count;
	}
	int line = stage - 2;
	if (line > 4) {
		line = 4;
	}
	int type = typeByEnemy(data, kCreepLine[line], 2);
	int star = stage >= 6 ? 3 : (stage >= 4 ? 2 : 1);
	count    = stage + 2;
	if (count > MAX_LEVEL - 1) {
		count = MAX_LEVEL - 1;
	}
	for (int i = 0; i < count; i++) {
		types[i] = type;
		stars[i] = star;
	}
	return count;
}

// ---------------------------------------------------------------------------
// Combat setup
// ---------------------------------------------------------------------------

// Side 0 uses its own hexes as they are, side 1 is turned 180 degrees.
int combatHex(int side, int ownHex) { return side == 0 ? ownHex : hexMirror(ownHex); }

void addBoard(Combat* c, const Player* p, int side)
{
	for (int h = 0; h < SIDE_HEXES; h++) {
		const UnitInst* u = &p->board[h];
		if (u->type >= 0) {
			combatAdd(c, side, u->type, u->stars, combatHex(side, h));
		}
	}
}

void addCreeps(Combat* c, const Game* g)
{
	int types[MAX_LEVEL];
	int stars[MAX_LEVEL];
	int n = creepWave(g->data, g->stage, g->round, types, stars);
	for (int i = 0; i < n; i++) {
		// Row 3 (the front) centre out, then row 2.
		int row = 3 - i / BOARD_COLS;
		int col = kCentreOut[i % BOARD_COLS];
		combatAdd(c, 1, types[i], stars[i], combatHex(1, row * BOARD_COLS + col));
	}
}

void setupPvp(Game* g, Combat* c, int a, int b)
{
	combatInit(c, g->data, combatSeed(g, a, b));
	addBoard(c, &g->players[a], 0);
	addBoard(c, &g->players[b], 1);
	combatApplyTraits(c);
}

void setupPve(Game* g, Combat* c, int p)
{
	combatInit(c, g->data, combatSeed(g, p, MAX_PLAYERS));
	addBoard(c, &g->players[p], 0);
	addCreeps(c, g);
	combatApplyTraits(c);
}

// Records who won and what it costs, from a finished combat. `a` fought on
// side 0, `b` on side 1 (NONE against creeps, `ghost` when b only lent a copy).
void resolve(Game* g, const Combat* c, int a, int b, int ghost)
{
	int w = c->winner;
	int stars0 = 0;
	int stars1 = 0;
	combatSurvivors(c, 0, &stars0);
	combatSurvivors(c, 1, &stars1);

	if (b == NONE) {
		g->outcome[a] = (signed char)(w == 0 ? OUTCOME_WIN : (w == 1 ? OUTCOME_LOSS : OUTCOME_DRAW));
		return;
	}
	// A ghost only lends a copy of its board: b's own result is left alone.
	int base = stageDamage(g->stage);
	int hurtA = 0;
	int hurtB = 0;
	if (w == 0) {
		g->outcome[a] = OUTCOME_WIN;
		hurtB         = base + stars0;
	} else if (w == 1) {
		g->outcome[a] = OUTCOME_LOSS;
		hurtA         = base + stars1;
	} else {
		g->outcome[a] = OUTCOME_DRAW;
		hurtA         = base + stars1;
		hurtB         = base + stars0;
	}
	g->damage[a] = hurtA;
	if (!ghost) {
		g->outcome[b] = (signed char)(w == 0 ? OUTCOME_LOSS : (w == 1 ? OUTCOME_WIN : OUTCOME_DRAW));
		g->damage[b]  = hurtB;
	}
}

// ---------------------------------------------------------------------------
// Pairings
// ---------------------------------------------------------------------------

void shuffle(Rng* rng, int* list, int n)
{
	for (int i = n - 1; i > 0; i--) {
		int j    = rngRange(rng, i + 1);
		int tmp  = list[i];
		list[i]  = list[j];
		list[j]  = tmp;
	}
}

int repeats(const Game* g, const int* list, int n)
{
	int r = 0;
	for (int i = 0; i + 1 < n; i += 2) {
		if (g->lastOpponent[list[i]] == list[i + 1] || g->lastOpponent[list[i + 1]] == list[i]) {
			r++;
		}
	}
	return r;
}

void makePairs(Game* g)
{
	int alive[MAX_PLAYERS];
	int n = 0;
	for (int i = 0; i < g->playerCount; i++) {
		if (g->players[i].alive) {
			alive[n++] = i;
		}
	}

	int best[MAX_PLAYERS];
	int bestRepeats = MAX_PLAYERS + 1;
	for (int i = 0; i < MAX_PLAYERS; i++) {
		best[i] = 0;
	}
	for (int attempt = 0; attempt < PAIR_ATTEMPTS; attempt++) {
		int list[MAX_PLAYERS];
		for (int i = 0; i < MAX_PLAYERS; i++) {
			list[i] = i < n ? alive[i] : 0;
		}
		shuffle(&g->rng, list, n);
		int r = repeats(g, list, n);
		if (r < bestRepeats) {
			bestRepeats = r;
			for (int i = 0; i < n; i++) {
				best[i] = list[i];
			}
		}
		if (r == 0) {
			break;
		}
	}

	for (int i = 0; i + 1 < n; i += 2) {
		g->opponent[best[i]]     = (signed char)best[i + 1];
		g->opponent[best[i + 1]] = (signed char)best[i];
	}
	if (n & 1) {
		// The odd one out fights a ghost copy of someone else's board.
		int x = best[n - 1];
		int cand[MAX_PLAYERS];
		int nc = 0;
		for (int i = 0; i < n; i++) {
			if (alive[i] != x) {
				cand[nc++] = alive[i];
			}
		}
		if (nc > 1) {
			for (int i = 0; i < nc; i++) {
				if (cand[i] == g->lastOpponent[x]) {
					cand[i] = cand[nc - 1];
					nc--;
					break;
				}
			}
		}
		g->opponent[x] = (signed char)cand[rngRange(&g->rng, nc)];
		g->ghost[x]    = 1;
	}
}

// ---------------------------------------------------------------------------
// End of round
// ---------------------------------------------------------------------------

void giveStreak(Player* p, int outcome)
{
	if (outcome == OUTCOME_WIN) {
		p->streak = p->streak > 0 ? p->streak + 1 : 1;
	} else if (outcome == OUTCOME_LOSS) {
		p->streak = p->streak < 0 ? p->streak - 1 : -1;
	}
}

void pveReward(Game* g, int pl)
{
	Player* p = &g->players[pl];
	p->gold += PVE_WIN_GOLD;
	int room = 0;
	for (int i = 0; i < BENCH_SLOTS; i++) {
		if (p->bench[i].type == NONE) {
			room = 1;
		}
	}
	if (!room) {
		return;
	}
	int cost = 1 + rngRange(&g->rng, 2);
	int type = drawOfCost(g, cost);
	if (type == NONE) {
		type = drawOfCost(g, 3 - cost);
	}
	if (type != NONE) {
		playerGiveUnit(p, type);
	}
}

void eliminate(Game* g, int pl, int place)
{
	Player* p       = &g->players[pl];
	p->alive        = 0;
	g->placement[pl] = (signed char)place;
	playerReturnUnits(p, &g->pool);
}

// Eliminates every player at 0 hp, worst first, until one player is left.
void eliminateDead(Game* g)
{
	for (;;) {
		int left = aliveCount(g);
		if (left <= 1) {
			return;
		}
		int worst = NONE;
		for (int i = 0; i < g->playerCount; i++) {
			const Player* p = &g->players[i];
			if (!p->alive || p->hp > 0) {
				continue;
			}
			if (worst == NONE || p->hp <= g->players[worst].hp) {
				worst = i;
			}
		}
		if (worst == NONE) {
			return;
		}
		eliminate(g, worst, left);
	}
}

// After the last stage: survivors are placed by hp, then by lower index.
void placeSurvivors(Game* g)
{
	int rank = 1;
	for (;;) {
		int best = NONE;
		for (int i = 0; i < g->playerCount; i++) {
			if (g->placement[i] == 0 && (best == NONE || g->players[i].hp > g->players[best].hp)) {
				best = i;
			}
		}
		if (best == NONE) {
			return;
		}
		g->placement[best] = (signed char)rank++;
	}
}

// The combat that the engine stepped, finished if the engine stopped early.
const Combat* finishedShown(const Combat* shown, Combat* scratch)
{
	if (shown->winner != NONE) {
		return shown;
	}
	*scratch = *shown;
	combatRun(scratch);
	return scratch;
}

} // namespace

int isPveRound(int stage, int round)
{
	if (stage <= 1) {
		return 1;
	}
	return round >= ROUNDS_PER_STAGE ? 1 : 0;
}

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

	// Three copies at one star level become one at the next, board before bench.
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
	return 1;
}

void gameInit(Game* g, const Data* data, unsigned int seed, int players, int humans)
{
	if (players < 1) {
		players = 1;
	}
	if (players > MAX_PLAYERS) {
		players = MAX_PLAYERS;
	}
	if (humans < 0) {
		humans = 0;
	}
	if (humans > players) {
		humans = players;
	}

	g->data        = data;
	g->playerCount = players;
	g->seed        = seed;
	g->stage       = 1;
	g->round       = 1;
	g->phase       = PHASE_PLANNING;
	g->roundCount  = 0;
	g->shownPlayer = NONE;
	rngSeed(&g->rng, seed);
	poolInit(&g->pool, data);

	int styleOffset = (int)(seed % (unsigned int)BOT_STYLE_COUNT);
	for (int i = 0; i < MAX_PLAYERS; i++) {
		g->opponent[i]     = NONE;
		g->ghost[i]        = 0;
		g->placement[i]    = 0;
		g->lastOpponent[i] = NONE;
		g->outcome[i]      = NONE;
		g->damage[i]       = 0;
		if (i < players) {
			int isBot = i >= humans ? 1 : 0;
			playerInit(&g->players[i], isBot, isBot ? (styleOffset + i - humans) % BOT_STYLE_COUNT : BOT_STANDARD);
		} else {
			playerInit(&g->players[i], 1, BOT_STANDARD);
			g->players[i].alive = 0;
		}
	}

	// Everyone starts with a random free 1-cost unit on the bench.
	for (int i = 0; i < players; i++) {
		int type = drawOfCost(g, 1);
		if (type != NONE) {
			playerGiveUnit(&g->players[i], type);
		}
	}

	if (players <= 1) {
		g->placement[0] = 1;
		g->phase        = PHASE_GAMEOVER;
	}
}

void gameBeginPlanning(Game* g)
{
	if (g->phase == PHASE_GAMEOVER) {
		return;
	}
	g->phase = PHASE_PLANNING;
	for (int i = 0; i < g->playerCount; i++) {
		Player* p = &g->players[i];
		if (!p->alive) {
			continue;
		}
		p->gold += roundIncomeAt(p, g->stage, g->round);
		if (g->stage > 1 || g->round > 1) {
			addXp(p, 2);
		}
		shopRoll(p, &g->pool, g->data, &g->rng);
	}
	for (int i = 0; i < g->playerCount; i++) {
		if (g->players[i].alive && g->players[i].isBot) {
			botPlan(g, i);
		}
	}
}

void gameStartCombats(Game* g, int shownPlayer, Combat* shown)
{
	if (g->phase == PHASE_GAMEOVER) {
		return;
	}
	g->phase = PHASE_COMBAT;
	if (shown == 0 || shownPlayer < 0 || shownPlayer >= g->playerCount || !g->players[shownPlayer].alive) {
		shownPlayer = NONE;
	}
	g->shownPlayer = shownPlayer;
	for (int i = 0; i < MAX_PLAYERS; i++) {
		g->opponent[i] = NONE;
		g->ghost[i]    = 0;
		g->outcome[i]  = NONE;
		g->damage[i]   = 0;
	}

	Combat local;
	combatInit(&local, g->data, 1);

	if (isPveRound(g->stage, g->round)) {
		for (int i = 0; i < g->playerCount; i++) {
			if (!g->players[i].alive) {
				continue;
			}
			if (i == shownPlayer) {
				setupPve(g, shown, i);
				continue;
			}
			setupPve(g, &local, i);
			combatRun(&local);
			resolve(g, &local, i, NONE, 0);
		}
		return;
	}

	makePairs(g);
	for (int i = 0; i < g->playerCount; i++) {
		int o = g->opponent[i];
		if (!g->players[i].alive || o == NONE) {
			continue;
		}
		if (g->ghost[i]) {
			// Fights a copy of o's board, which o never notices.
			if (i == shownPlayer) {
				setupPvp(g, shown, i, o);
			} else {
				setupPvp(g, &local, i, o);
				combatRun(&local);
				resolve(g, &local, i, o, 1);
			}
			continue;
		}
		if (o < i) {
			continue; // the pair is played once, from its lower index
		}
		// The lower index takes side 0, whoever is shown, so a headless round and a
		// shown one play out identically.
		if (i == shownPlayer || o == shownPlayer) {
			setupPvp(g, shown, i, o);
		} else {
			setupPvp(g, &local, i, o);
			combatRun(&local);
			resolve(g, &local, i, o, 0);
		}
	}
}

void gameFinishCombats(Game* g, const Combat* shown)
{
	if (g->phase != PHASE_COMBAT) {
		return;
	}
	int pve = isPveRound(g->stage, g->round);

	if (g->shownPlayer != NONE && shown != 0) {
		Combat scratch;
		combatInit(&scratch, shown->data, 1);
		const Combat* done = finishedShown(shown, &scratch);
		int p              = g->shownPlayer;
		int o              = g->opponent[p];
		if (pve) {
			resolve(g, done, p, NONE, 0);
		} else if (g->ghost[p] || p < o) {
			resolve(g, done, p, o, g->ghost[p]);
		} else {
			resolve(g, done, o, p, 0);
		}
	}

	for (int i = 0; i < g->playerCount; i++) {
		Player* p = &g->players[i];
		if (!p->alive || g->outcome[i] == NONE) {
			continue;
		}
		if (pve) {
			if (g->outcome[i] == OUTCOME_WIN) {
				pveReward(g, i);
			} else {
				p->hp -= PVE_LOSS_HP;
			}
		} else {
			p->hp -= g->damage[i];
			giveStreak(p, g->outcome[i]);
		}
	}

	// Remember who fought whom for the next pairing.
	for (int i = 0; i < MAX_PLAYERS; i++) {
		g->lastOpponent[i] = pve ? (signed char)NONE : g->opponent[i];
	}

	eliminateDead(g);
	for (int i = 0; i < g->playerCount; i++) {
		if (g->players[i].hp < 0) {
			g->players[i].hp = 0;
		}
	}

	g->shownPlayer = NONE;
	g->roundCount++;
	g->round++;
	int lastRound = g->stage <= 1 ? LAST_PVE_ROUND_STAGE1 : ROUNDS_PER_STAGE;
	if (g->round > lastRound) {
		g->stage++;
		g->round = 1;
	}

	if (aliveCount(g) <= 1 || g->stage > LAST_STAGE) {
		placeSurvivors(g);
		g->phase = PHASE_GAMEOVER;
	} else {
		g->phase = PHASE_PLANNING;
	}
}

int gameOver(const Game* g) { return g->phase == PHASE_GAMEOVER ? 1 : 0; }

// ---------------------------------------------------------------------------
// Self-play presets
// ---------------------------------------------------------------------------

namespace {

struct PresetUnit {
	short enemyId; // EEnemyTypeID, looked up in the data so a retune can't break the preset
	unsigned char stars;
	unsigned char hex; // own-board hex: row * 7 + col, row 3 is the front
};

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
};

enum { PRESET_COUNT = (int)(sizeof(kPresets) / sizeof(kPresets[0])) };

void addPresetSide(Combat* c, const Data* data, const PresetUnit* units, int count, int side)
{
	for (int i = 0; i < count; i++) {
		int n = typeCount(data);
		for (int t = 0; t < n; t++) {
			if (data->units[t].enemyId == units[i].enemyId) {
				combatAdd(c, side, t, units[i].stars, combatHex(side, units[i].hex));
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
