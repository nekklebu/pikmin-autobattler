// Tests for ab_bot.cpp and ab_game.cpp: whole games, rounds, pairings, damage,
// elimination, determinism and the self-play presets. Uses defaultData().

#include "ab_test.h"

#include "autobattler/ab_core.h"

#include <stdio.h>
#include <string.h>

using namespace ab;

namespace {

const Data* data() { return defaultData(); }

// Copies of every unit type in the pool and in every player's hands, as
// "1 star copies": a 2 star counts 3, a 3 star counts 9.
void copiesHeld(const Game* g, int held[MAX_UNIT_TYPES])
{
	for (int t = 0; t < MAX_UNIT_TYPES; t++) {
		held[t] = g->pool.left[t];
	}
	for (int i = 0; i < g->playerCount; i++) {
		const Player* p = &g->players[i];
		for (int h = 0; h < SIDE_HEXES; h++) {
			if (p->board[h].type >= 0) {
				int n = 1;
				for (int s = 1; s < p->board[h].stars; s++) {
					n *= 3;
				}
				held[(int)p->board[h].type] += n;
			}
		}
		for (int b = 0; b < BENCH_SLOTS; b++) {
			if (p->bench[b].type >= 0) {
				int n = 1;
				for (int s = 1; s < p->bench[b].stars; s++) {
					n *= 3;
				}
				held[(int)p->bench[b].type] += n;
			}
		}
		for (int k = 0; k < SHOP_SLOTS; k++) {
			if (p->shop[k] >= 0) {
				held[(int)p->shop[k]]++;
			}
		}
	}
}

int conserved(const Game* g)
{
	int held[MAX_UNIT_TYPES];
	copiesHeld(g, held);
	for (int t = 0; t < g->data->unitCount; t++) {
		if (held[t] != kPoolSize[g->data->units[t].cost - 1]) {
			return 0;
		}
	}
	return 1;
}

int invariantsHold(const Game* g)
{
	if (!conserved(g)) {
		return 0;
	}
	for (int i = 0; i < g->playerCount; i++) {
		const Player* p = &g->players[i];
		if (p->gold < 0 || p->level < 1 || p->level > MAX_LEVEL || boardCount(p) > p->level) {
			return 0;
		}
		for (int b = 0; b < BENCH_SLOTS; b++) {
			if (p->bench[b].type >= 0 && (p->bench[b].stars < 1 || p->bench[b].stars > MAX_STARS)) {
				return 0;
			}
		}
		if (!p->alive) {
			if (boardCount(p) != 0) {
				return 0;
			}
		}
	}
	return 1;
}

struct Result {
	int rounds;
	int placement[MAX_PLAYERS];
	int hp[MAX_PLAYERS];
	int gold[MAX_PLAYERS];
};

// Plays a whole game headless, checking the invariants every round.
Result playGame(unsigned int seed, int players, int shown, int* invariantsOk)
{
	Game g;
	gameInit(&g, data(), seed, players, 0);
	*invariantsOk = invariantsHold(&g);
	int guard = 0;
	Combat c;
	while (!gameOver(&g) && guard++ < 200) {
		gameBeginPlanning(&g);
		*invariantsOk &= invariantsHold(&g);
		if (shown) {
			int p = g.roundCount % players;
			while (!g.players[p].alive) {
				p = (p + 1) % players;
			}
			gameStartCombats(&g, p, &c);
			combatRun(&c);
			gameFinishCombats(&g, &c);
		} else {
			gameStartCombats(&g, NONE, 0);
			gameFinishCombats(&g, 0);
		}
		*invariantsOk &= invariantsHold(&g);
	}
	Result r;
	r.rounds = g.roundCount;
	for (int i = 0; i < MAX_PLAYERS; i++) {
		r.placement[i] = g.placement[i];
		r.hp[i]        = g.players[i].hp;
		r.gold[i]      = g.players[i].gold;
	}
	if (!gameOver(&g)) {
		*invariantsOk = 0;
	}
	return r;
}

int samePlacements(const Result* a, const Result* b)
{
	if (a->rounds != b->rounds) {
		return 0;
	}
	for (int i = 0; i < MAX_PLAYERS; i++) {
		if (a->placement[i] != b->placement[i] || a->hp[i] != b->hp[i] || a->gold[i] != b->gold[i]) {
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

int typeByName(const char* name)
{
	for (int i = 0; i < data()->unitCount; i++) {
		if (strcmp(data()->units[i].name, name) == 0) {
			return i;
		}
	}
	return NONE;
}

void testRoundStructure()
{
	CHECK(isPveRound(1, 1));
	CHECK(isPveRound(1, 2));
	CHECK(isPveRound(1, 3));
	for (int r = 1; r <= 6; r++) {
		CHECK(!isPveRound(2, r));
		CHECK(!isPveRound(8, r));
	}
	CHECK(isPveRound(2, 7));
	CHECK(isPveRound(5, 7));
}

void testInit()
{
	Game g;
	gameInit(&g, data(), 5, 8, 2);
	CHECK_EQ(g.playerCount, 8);
	CHECK_EQ(g.stage, 1);
	CHECK_EQ(g.round, 1);
	CHECK_EQ(g.phase, PHASE_PLANNING);
	CHECK(!gameOver(&g));
	int styles[BOT_STYLE_COUNT] = { 0, 0, 0 };
	for (int i = 0; i < 8; i++) {
		const Player* p = &g.players[i];
		CHECK_EQ(p->isBot, i >= 2 ? 1 : 0);
		CHECK_EQ(p->alive, 1);
		CHECK_EQ(p->hp, 100);
		CHECK_EQ(benchCount(p), 1);
		CHECK_EQ(boardCount(p), 0);
		int type = -1;
		for (int b = 0; b < BENCH_SLOTS; b++) {
			if (p->bench[b].type >= 0) {
				type = p->bench[b].type;
				CHECK_EQ(p->bench[b].stars, 1);
			}
		}
		CHECK_EQ(data()->units[type].cost, 1);
		CHECK_EQ(g.placement[i], 0);
		if (p->isBot) {
			CHECK(p->botStyle < BOT_STYLE_COUNT);
			styles[p->botStyle]++;
		}
	}
	// Six bots rotate through the three styles, two each.
	CHECK_EQ(styles[0], 2);
	CHECK_EQ(styles[1], 2);
	CHECK_EQ(styles[2], 2);
	CHECK(conserved(&g));

	gameInit(&g, data(), 5, 100, 100);
	CHECK_EQ(g.playerCount, MAX_PLAYERS);
}

// Humans with untouched benches: the economy is exact.
void testPlanningEconomy()
{
	Game g;
	gameInit(&g, data(), 11, 2, 2);
	gameBeginPlanning(&g);
	CHECK_EQ(g.players[0].gold, 2); // 1-1 base income
	CHECK_EQ(g.players[0].level, 1);
	CHECK_EQ(g.players[0].xp, 0);
	int shopUnits = 0;
	for (int k = 0; k < SHOP_SLOTS; k++) {
		if (g.players[0].shop[k] != NONE) {
			shopUnits++;
		}
	}
	CHECK_EQ(shopUnits, SHOP_SLOTS);
	CHECK(conserved(&g));

	// Empty boards lose the creep round: 2 hp each, no streak change.
	gameStartCombats(&g, NONE, 0);
	CHECK_EQ(g.phase, PHASE_COMBAT);
	CHECK_EQ(g.opponent[0], NONE);
	gameFinishCombats(&g, 0);
	CHECK_EQ(g.players[0].hp, 98);
	CHECK_EQ(g.players[1].hp, 98);
	CHECK_EQ(g.players[0].streak, 0);
	CHECK_EQ(g.round, 2);
	CHECK_EQ(g.stage, 1);
	CHECK_EQ(g.roundCount, 1);
	CHECK_EQ(g.phase, PHASE_PLANNING);

	gameBeginPlanning(&g);
	CHECK_EQ(g.players[0].gold, 5); // 2 + base 3, nothing to earn interest on
	CHECK_EQ(g.players[0].level, 2); // the free 2 XP
	gameStartCombats(&g, NONE, 0);
	gameFinishCombats(&g, 0);
	gameBeginPlanning(&g);
	CHECK_EQ(g.players[0].gold, 9);  // + base 4
	CHECK_EQ(g.players[0].level, 3);
	gameStartCombats(&g, NONE, 0);
	gameFinishCombats(&g, 0);
	CHECK_EQ(g.stage, 2);
	CHECK_EQ(g.round, 1);
	gameBeginPlanning(&g);
	CHECK_EQ(g.players[0].gold, 9 + 5); // base 5 from stage 2, interest on 9 is 0
}

void testStageAdvance()
{
	Game g;
	gameInit(&g, data(), 3, 2, 2);
	for (int i = 0; i < 2; i++) {
		g.players[i].hp = 100000; // nobody dies in this test
	}
	int stageAt[60];
	int roundAt[60];
	int pveAt[60];
	int n = 0;
	while (!gameOver(&g) && n < 60) {
		gameBeginPlanning(&g);
		stageAt[n] = g.stage;
		roundAt[n] = g.round;
		pveAt[n]   = isPveRound(g.stage, g.round);
		n++;
		gameStartCombats(&g, NONE, 0);
		if (pveAt[n - 1]) {
			CHECK_EQ(g.opponent[0], NONE);
		} else {
			CHECK_EQ(g.opponent[0], 1);
			CHECK_EQ(g.opponent[1], 0);
		}
		gameFinishCombats(&g, 0);
		for (int i = 0; i < 2; i++) {
			g.players[i].hp = 100000;
		}
	}
	// Stage 1: three rounds. Stages 2-9: seven rounds each, so 3 + 8 * 7 = 59 rounds.
	CHECK_EQ(n, 59);
	CHECK(gameOver(&g));
	CHECK_EQ(g.phase, PHASE_GAMEOVER);
	CHECK_EQ(stageAt[0], 1);
	CHECK_EQ(roundAt[2], 3);
	CHECK_EQ(stageAt[3], 2);
	CHECK_EQ(roundAt[3], 1);
	CHECK_EQ(stageAt[9], 2);
	CHECK_EQ(roundAt[9], 7);
	CHECK_EQ(stageAt[10], 3);
	CHECK_EQ(stageAt[58], 9);
	CHECK_EQ(roundAt[58], 7);
	CHECK_EQ(g.roundCount, 59);
	// Both alive at the end: placed by hp, then by lower index.
	CHECK_EQ(g.placement[0] + g.placement[1], 3);
}

// Stage 3 PvP with player 1 empty-handed: stage damage 5 plus the winner's survivor stars.
void testPvpDamageAndStreaks()
{
	Game g;
	gameInit(&g, data(), 21, 2, 2);
	g.stage = 3;
	g.round = 1;
	int bulborb = typeByName("Emperor Bulblax");
	CHECK(bulborb != NONE);
	g.players[0].board[24].type  = (signed char)bulborb;
	g.players[0].board[24].stars = 2;
	g.players[0].level           = 3;
	gameBeginPlanning(&g);
	gameStartCombats(&g, NONE, 0);
	CHECK_EQ(g.opponent[0], 1);
	CHECK_EQ(g.opponent[1], 0);
	CHECK_EQ(g.ghost[0], 0);
	gameFinishCombats(&g, 0);
	CHECK_EQ(g.players[0].hp, 100);
	CHECK_EQ(g.players[1].hp, 100 - 5 - 2);
	CHECK_EQ(g.players[0].streak, 1);
	CHECK_EQ(g.players[1].streak, -1);
	CHECK_EQ(g.lastOpponent[0], 1);

	// Another round: win again, streak 2; the loser's streak goes to -2.
	gameBeginPlanning(&g);
	gameStartCombats(&g, NONE, 0);
	gameFinishCombats(&g, 0);
	CHECK_EQ(g.players[0].streak, 2);
	CHECK_EQ(g.players[1].streak, -2);
	CHECK_EQ(g.players[1].hp, 100 - 2 * 7);

	// Two empty boards draw, which hurts both by the stage damage alone.
	Game d;
	gameInit(&d, data(), 22, 2, 2);
	d.stage = 4;
	d.round = 2;
	gameStartCombats(&d, NONE, 0);
	gameFinishCombats(&d, 0);
	CHECK_EQ(d.players[0].hp, 100 - 8);
	CHECK_EQ(d.players[1].hp, 100 - 8);
	CHECK_EQ(d.players[0].streak, 0);
}

void testPveReward()
{
	Game g;
	gameInit(&g, data(), 31, 2, 2);
	int bulblax = typeByName("Emperor Bulblax");
	g.players[0].board[24].type  = (signed char)bulblax;
	g.players[0].board[24].stars = 3;
	g.players[0].level           = 3;
	// Borrowing the unit from the pool keeps copies conserved.
	g.pool.left[bulblax] = (unsigned char)(g.pool.left[bulblax] - 9);
	gameBeginPlanning(&g);
	int goldBefore = g.players[0].gold;
	int benchBefore = benchCount(&g.players[0]);
	gameStartCombats(&g, NONE, 0);
	gameFinishCombats(&g, 0);
	CHECK_EQ(g.players[0].hp, 100);
	CHECK_EQ(g.players[0].gold, goldBefore + 2);
	CHECK_EQ(benchCount(&g.players[0]), benchBefore + 1);
	CHECK_EQ(g.players[1].hp, 98);
	CHECK_EQ(g.players[1].gold, 2);
	CHECK(conserved(&g));

	// A full bench still gets the gold, just no unit.
	Game f;
	gameInit(&f, data(), 32, 2, 2);
	f.players[0].board[24].type  = (signed char)bulblax;
	f.players[0].board[24].stars = 3;
	f.players[0].level           = 3;
	f.pool.left[bulblax] = (unsigned char)(f.pool.left[bulblax] - 9);
	int shearwig = typeByName("Shearwig");
	for (int b = 0; b < BENCH_SLOTS; b++) {
		if (f.players[0].bench[b].type == NONE) {
			f.players[0].bench[b].type  = (signed char)shearwig;
			f.players[0].bench[b].stars = (unsigned char)(b % 2 + 2); // never a triple
			f.pool.left[shearwig] = (unsigned char)(f.pool.left[shearwig] - (b % 2 ? 9 : 3));
		}
	}
	gameBeginPlanning(&f);
	int gold = f.players[0].gold;
	gameStartCombats(&f, NONE, 0);
	gameFinishCombats(&f, 0);
	CHECK_EQ(f.players[0].gold, gold + 2);
	CHECK_EQ(benchCount(&f.players[0]), BENCH_SLOTS);
}

void testGiveUnit()
{
	Player p;
	playerInit(&p, 0, 0);
	CHECK(playerGiveUnit(&p, 3));
	CHECK(playerGiveUnit(&p, 3));
	CHECK_EQ(benchCount(&p), 2);
	CHECK(playerGiveUnit(&p, 3));
	CHECK_EQ(benchCount(&p), 1);
	CHECK_EQ(p.bench[0].type, 3);
	CHECK_EQ(p.bench[0].stars, 2);
	// Full bench refuses.
	for (int b = 0; b < BENCH_SLOTS; b++) {
		p.bench[b].type  = (signed char)(b + 10);
		p.bench[b].stars = 1;
	}
	CHECK(!playerGiveUnit(&p, 3));
}

void testElimination()
{
	Game g;
	gameInit(&g, data(), 41, 3, 3);
	g.stage = 2;
	g.round = 1;
	int bulblax = typeByName("Emperor Bulblax");
	// Players 0 and 1 have a unit each; player 2 has nothing and 1 hp, so it is out.
	for (int i = 0; i < 2; i++) {
		g.players[i].board[24].type  = (signed char)bulblax;
		g.players[i].board[24].stars = 1;
		g.players[i].level           = 3;
		g.pool.left[bulblax]--;
	}
	g.players[2].hp = 1;
	gameBeginPlanning(&g);
	gameStartCombats(&g, NONE, 0);
	// Odd count: exactly one ghost fight.
	int ghosts = 0;
	for (int i = 0; i < 3; i++) {
		ghosts += g.ghost[i];
		CHECK(g.opponent[i] != NONE);
		CHECK(g.opponent[i] != i);
	}
	CHECK_EQ(ghosts, 1);
	gameFinishCombats(&g, 0);
	// Player 2 either fought (and lost, taking damage) or was the ghost target.
	if (g.players[2].alive) {
		CHECK(g.players[2].hp > 0);
		CHECK_EQ(g.placement[2], 0);
	} else {
		CHECK_EQ(g.placement[2], 3);
		CHECK_EQ(boardCount(&g.players[2]), 0);
		CHECK_EQ(benchCount(&g.players[2]), 0);
	}
	CHECK(conserved(&g));

	// Direct case: two players, one empty and at 1 hp.
	Game h;
	gameInit(&h, data(), 42, 2, 2);
	h.stage = 2;
	h.round = 1;
	h.players[0].board[24].type  = (signed char)bulblax;
	h.players[0].board[24].stars = 1;
	h.players[0].level           = 3;
	h.pool.left[bulblax]--;
	h.players[1].hp = 1;
	gameBeginPlanning(&h);
	gameStartCombats(&h, NONE, 0);
	gameFinishCombats(&h, 0);
	CHECK_EQ(h.players[1].alive, 0);
	CHECK_EQ(h.players[1].hp, 0);
	CHECK_EQ(h.placement[1], 2);
	CHECK_EQ(h.placement[0], 1);
	CHECK_EQ(h.players[0].alive, 1);
	CHECK(gameOver(&h));
	CHECK_EQ(boardCount(&h.players[1]), 0);
	CHECK_EQ(benchCount(&h.players[1]), 0);
	CHECK(conserved(&h));
	// Nothing happens after the end.
	int rounds = h.roundCount;
	gameBeginPlanning(&h);
	gameStartCombats(&h, NONE, 0);
	gameFinishCombats(&h, 0);
	CHECK_EQ(h.roundCount, rounds);

	// Both die together: the lower hp is placed last, and someone still wins.
	Game k;
	gameInit(&k, data(), 43, 2, 2);
	k.stage = 8;
	k.round = 1;
	gameBeginPlanning(&k);
	k.players[0].hp = 5;
	k.players[1].hp = 3;
	gameStartCombats(&k, NONE, 0);
	gameFinishCombats(&k, 0); // two empty boards draw for 150 each
	CHECK(gameOver(&k));
	CHECK_EQ(k.placement[1], 2);
	CHECK_EQ(k.placement[0], 1);
	CHECK(conserved(&k));

	// After stage 9 survivors are placed by hp.
	Game e;
	gameInit(&e, data(), 44, 2, 2);
	e.stage = 9;
	e.round = 7;
	e.players[0].hp = 40;
	e.players[1].hp = 60;
	gameBeginPlanning(&e);
	gameStartCombats(&e, NONE, 0);
	gameFinishCombats(&e, 0); // PvE: both lose 2 hp
	CHECK_EQ(e.stage, 10);
	CHECK(gameOver(&e));
	CHECK_EQ(e.placement[1], 1);
	CHECK_EQ(e.placement[0], 2);
}

void testPairings()
{
	for (unsigned int seed = 1; seed <= 20; seed++) {
		for (int players = 2; players <= 8; players++) {
			Game g;
			gameInit(&g, data(), seed, players, 0);
			g.stage = 3;
			g.round = 2;
			gameStartCombats(&g, NONE, 0);
			int ghosts = 0;
			for (int i = 0; i < players; i++) {
				int o = g.opponent[i];
				CHECK(o >= 0 && o < players && o != i);
				if (g.ghost[i]) {
					ghosts++;
				} else {
					CHECK_EQ(g.opponent[o], i);
					CHECK_EQ(g.ghost[o], 0);
				}
			}
			CHECK_EQ(ghosts, players & 1);
		}
	}

	// Across rounds with 8 players, repeating last round's opponent is avoided.
	int repeats = 0;
	int rounds  = 0;
	for (unsigned int seed = 1; seed <= 10; seed++) {
		Game g;
		gameInit(&g, data(), seed, 8, 0);
		g.stage = 3;
		g.round = 1;
		signed char last[MAX_PLAYERS];
		for (int r = 0; r < 6; r++) {
			gameStartCombats(&g, NONE, 0);
			if (r > 0) {
				for (int i = 0; i < 8; i++) {
					rounds++;
					if (g.opponent[i] == last[i]) {
						repeats++;
					}
				}
			}
			for (int i = 0; i < 8; i++) {
				last[i] = g.opponent[i];
				g.players[i].hp = 100;
			}
			gameFinishCombats(&g, 0);
			if (gameOver(&g)) {
				break;
			}
			g.round = r + 2 > 6 ? 6 : r + 2;
			g.stage = 3;
			g.phase = PHASE_PLANNING;
		}
	}
	CHECK(rounds > 0);
	CHECK_EQ(repeats, 0);
}

void testShownCombat()
{
	for (unsigned int seed = 1; seed <= 6; seed++) {
		int ok1 = 0, ok2 = 0;
		Result a = playGame(seed, 8, 0, &ok1);
		Result b = playGame(seed, 8, 1, &ok2);
		CHECK(ok1);
		CHECK(ok2);
		CHECK(samePlacements(&a, &b));
	}

	// Odd tables include ghost fights; shown or not they agree too.
	for (int players = 5; players <= 7; players += 2) {
		for (unsigned int seed = 1; seed <= 4; seed++) {
			int ok1 = 0, ok2 = 0;
			Result a = playGame(seed, players, 0, &ok1);
			Result b = playGame(seed, players, 1, &ok2);
			CHECK(ok1 && ok2);
			CHECK(samePlacements(&a, &b));
		}
	}

	// The engine may stop stepping early; finishing still works and matches.
	Game g;
	gameInit(&g, data(), 9, 2, 2);
	g.stage = 2;
	g.round = 1;
	int bulblax = typeByName("Emperor Bulblax");
	g.players[0].board[24].type  = (signed char)bulblax;
	g.players[0].board[24].stars = 1;
	g.players[0].level           = 3;
	g.pool.left[bulblax]--;
	gameBeginPlanning(&g);
	Combat c;
	gameStartCombats(&g, 1, &c); // player 1 is shown; the lower index still takes side 0
	CHECK_EQ(c.winner, NONE);
	CHECK_EQ(c.fighterCount, 1); // player 0's Bulblax; player 1 has no units
	CHECK_EQ(c.fighters[0].side, 0);
	CHECK_EQ(c.fighters[0].hex, 24);
	combatStep(&c);
	gameFinishCombats(&g, &c);
	CHECK_EQ(g.players[0].streak, 1);
	CHECK_EQ(g.players[1].streak, -1);
}

void testWholeGames()
{
	int totalRounds = 0;
	Result first[8];
	for (unsigned int seed = 1; seed <= 8; seed++) {
		int ok = 0;
		Result r = playGame(seed, 8, 0, &ok);
		first[seed - 1] = r;
		CHECK(ok);
		CHECK(r.rounds >= 10);
		CHECK(r.rounds <= 59);
		totalRounds += r.rounds;
		// Placements are a permutation of 1..8.
		int seen[MAX_PLAYERS + 1];
		for (int i = 0; i <= MAX_PLAYERS; i++) {
			seen[i] = 0;
		}
		for (int i = 0; i < MAX_PLAYERS; i++) {
			CHECK(r.placement[i] >= 1 && r.placement[i] <= MAX_PLAYERS);
			seen[r.placement[i]]++;
		}
		for (int i = 1; i <= MAX_PLAYERS; i++) {
			CHECK_EQ(seen[i], 1);
		}
	}
	CHECK(totalRounds > 0);

	// Same seed twice: the same placements and round count.
	for (unsigned int seed = 1; seed <= 8; seed++) {
		int ok = 0;
		Result r = playGame(seed, 8, 0, &ok);
		CHECK(samePlacements(&r, &first[seed - 1]));
	}

	// Different seeds don't all end the same way.
	int different = 0;
	for (int i = 1; i < 8; i++) {
		if (!samePlacements(&first[0], &first[i])) {
			different++;
		}
	}
	CHECK(different > 0);

	// Smaller tables, odd and even, with a human who never acts.
	for (int players = 2; players <= 7; players++) {
		int ok = 0;
		Result r = playGame(100 + (unsigned int)players, players, 0, &ok);
		CHECK(ok);
		int winners = 0;
		for (int i = 0; i < players; i++) {
			if (r.placement[i] == 1) {
				winners++;
			}
		}
		CHECK_EQ(winners, 1);
	}
}

// Every bot style buys, levels and fields units within the rules.
void testBotPlanning()
{
	Game g;
	gameInit(&g, data(), 77, 8, 0);
	g.stage = 3;
	g.round = 4;
	for (int i = 0; i < 8; i++) {
		g.players[i].gold = 60;
		g.players[i].level = 6;
		g.players[i].botStyle = (unsigned char)(i % BOT_STYLE_COUNT);
	}
	gameBeginPlanning(&g);
	CHECK(invariantsHold(&g));
	for (int i = 0; i < 8; i++) {
		const Player* p = &g.players[i];
		CHECK(boardCount(p) <= p->level);
		CHECK(boardCount(p) >= 1);
		// With plenty of gold a bot fills its board.
		CHECK(boardCount(p) + benchCount(p) >= 2);
		CHECK(p->gold < 60 + 5 + 5 + 5);
	}

	// A bot under 40 hp spends down to almost nothing.
	Game h;
	gameInit(&h, data(), 78, 2, 0);
	h.stage = 4;
	h.round = 2;
	h.players[0].hp   = 30;
	h.players[0].gold = 80;
	h.players[0].level = 7;
	h.players[0].botStyle = BOT_STANDARD;
	gameBeginPlanning(&h);
	CHECK(h.players[0].gold < 10);
	CHECK(invariantsHold(&h));

	// The front row holds melee units; a dead bot is left alone.
	h.players[1].alive = 0;
	int gold = h.players[1].gold;
	botPlan(&h, 1);
	CHECK_EQ(h.players[1].gold, gold);
}

void testSelfplay()
{
	CHECK(selfplayPresetCount() >= 6);
	CHECK(selfplayPresetCount() <= 8);
	for (int preset = 0; preset < selfplayPresetCount(); preset++) {
		Combat a;
		Combat b;
		selfplaySetup(&a, data(), preset, 7);
		selfplaySetup(&b, data(), preset, 7);
		int n0 = combatSurvivors(&a, 0, 0);
		int n1 = combatSurvivors(&a, 1, 0);
		CHECK(n0 >= 3 && n0 <= 6);
		CHECK(n1 >= 3 && n1 <= 6);
		CHECK_EQ(a.tick, 0);
		CHECK_EQ(a.winner, NONE);
		// Side 1 stands on rows 4-7, side 0 on rows 0-3.
		for (int i = 0; i < a.fighterCount; i++) {
			int row = hexRow(a.fighters[i].hex);
			CHECK(a.fighters[i].side == 0 ? row < SIDE_ROWS : row >= SIDE_ROWS);
		}
		int wa = combatRun(&a);
		int wb = combatRun(&b);
		CHECK_EQ(wa, wb);
		CHECK_EQ(a.tick, b.tick);
		CHECK(wa == 0 || wa == 1 || wa == 2);
		CHECK(memcmp(a.fighters, b.fighters, sizeof(a.fighters)) == 0);
	}
	// The format prints the eight fields the PC compares.
	char line[200];
	snprintf(line, sizeof(line), AB_RESULT_FORMAT, 1, 2u, 0, 300, 2, 0, 500, 0);
	CHECK(strcmp(line, "AB RESULT preset=1 seed=2 winner=0 ticks=300 alive0=2 alive1=0 hp0=500 hp1=0\n") == 0);

	// A bad preset is an empty combat rather than a crash.
	Combat c;
	selfplaySetup(&c, data(), 999, 1);
	CHECK_EQ(c.fighterCount, 0);
}

} // namespace

int main()
{
	testRoundStructure();
	testInit();
	testPlanningEconomy();
	testStageAdvance();
	testPvpDamageAndStreaks();
	testPveReward();
	testGiveUnit();
	testElimination();
	testPairings();
	testShownCombat();
	testWholeGames();
	testBotPlanning();
	testSelfplay();
	return ab_test_result();
}
