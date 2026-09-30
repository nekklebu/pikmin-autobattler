// Headless simulator for balance work.
//   ./sim [games] [seed]   plays eight-bot games and prints the balance metrics
//   ./sim fight [seed]     prints one AB RESULT line per self-play preset
//
// Fights are measured by showing one player's combat each round (a different
// player every round), so every number comes through the same public calls the
// game uses.

#include "autobattler/ab_core.h"

#include <stdio.h>
#include <string.h>

using namespace ab;

namespace {

enum {
	PLAYERS     = 8,
	MAX_SECONDS = 50, // fight length histogram bound
};

struct Stats {
	int games;
	// game length
	long roundsTotal;
	int roundsMin, roundsMax, roundsInRange;
	// fights (PvP only)
	long fights, fightTicks, draws;
	long pveFights, pveWins;
	// bot styles
	long placeSum[BOT_STYLE_COUNT];
	long placeCount[BOT_STYLE_COUNT];
	// traits on final boards
	long traitActive[MAX_TRAITS], traitTop4[MAX_TRAITS];
	// units on final boards
	long unitBoards[MAX_UNIT_TYPES], unitTop4[MAX_UNIT_TYPES];
	long boardTotal, top4Total;
	long styleTop4[BOT_STYLE_COUNT];
};

struct Snapshot {
	UnitInst board[SIDE_HEXES];
};

void playGame(const Data* data, unsigned int seed, Stats* s)
{
	Game g;
	gameInit(&g, data, seed, PLAYERS, 0);
	Snapshot snap[PLAYERS];
	unsigned char style[PLAYERS];
	for (int i = 0; i < PLAYERS; i++) {
		style[i] = g.players[i].botStyle;
		for (int h = 0; h < SIDE_HEXES; h++) {
			snap[i].board[h].type  = NONE;
			snap[i].board[h].stars = 0;
		}
	}

	Combat shown;
	while (!gameOver(&g)) {
		gameBeginPlanning(&g);
		for (int i = 0; i < PLAYERS; i++) {
			if (g.players[i].alive) {
				for (int h = 0; h < SIDE_HEXES; h++) {
					snap[i].board[h] = g.players[i].board[h];
				}
			}
		}
		int pick = g.roundCount % PLAYERS;
		while (!g.players[pick].alive) {
			pick = (pick + 1) % PLAYERS;
		}
		gameStartCombats(&g, pick, &shown);
		combatRun(&shown);
		if (g.opponent[pick] != NONE) {
			s->fights++;
			s->fightTicks += shown.tick;
			if (shown.winner == 2) {
				s->draws++;
			}
		} else {
			s->pveFights++;
			if (shown.winner == 0) {
				s->pveWins++;
			}
		}
		gameFinishCombats(&g, &shown);
	}

	s->games++;
	s->roundsTotal += g.roundCount;
	if (g.roundCount < s->roundsMin) {
		s->roundsMin = g.roundCount;
	}
	if (g.roundCount > s->roundsMax) {
		s->roundsMax = g.roundCount;
	}
	if (g.roundCount >= 28 && g.roundCount <= 42) {
		s->roundsInRange++;
	}

	for (int i = 0; i < PLAYERS; i++) {
		int place = g.placement[i];
		s->placeSum[style[i]] += place;
		s->placeCount[style[i]]++;
		int top4 = place >= 1 && place <= 4;
		s->boardTotal++;
		if (top4) {
			s->top4Total++;
			s->styleTop4[style[i]]++;
		}

		Combat c;
		combatInit(&c, data, 1);
		unsigned char seen[MAX_UNIT_TYPES];
		memset(seen, 0, sizeof(seen));
		for (int h = 0; h < SIDE_HEXES; h++) {
			const UnitInst* u = &snap[i].board[h];
			if (u->type >= 0) {
				combatAdd(&c, 0, u->type, u->stars, h);
				if (!seen[(int)u->type]) {
					seen[(int)u->type] = 1;
					s->unitBoards[(int)u->type]++;
					if (top4) {
						s->unitTop4[(int)u->type]++;
					}
				}
			}
		}
		unsigned char counts[MAX_TRAITS];
		traitCounts(&c, 0, counts);
		for (int t = 0; t < data->traitCount; t++) {
			if (traitTier(&data->traits[t], counts[t]) != NONE) {
				s->traitActive[t]++;
				if (top4) {
					s->traitTop4[t]++;
				}
			}
		}
	}
}

// Win rate in percent of a 3 star unit of `lowCost` against a 1 star unit of
// `highCost` that shares a trait with it, one against one, from both sides.
// Returns -1 when there is no such pair.
int starMatchup(const Data* data, int lowCost, int highCost, int* pairs)
{
	long score = 0; // half points
	long games = 0;
	*pairs     = 0;
	for (int a = 0; a < data->unitCount; a++) {
		for (int b = 0; b < data->unitCount; b++) {
			const UnitType* ua = &data->units[a];
			const UnitType* ub = &data->units[b];
			if (ua->cost != lowCost || ub->cost != highCost) {
				continue;
			}
			int shares = 0;
			for (int i = 0; i < MAX_UNIT_TRAITS; i++) {
				for (int j = 0; j < MAX_UNIT_TRAITS; j++) {
					if (ua->traits[i] != TRAIT_NONE && ua->traits[i] == ub->traits[j]) {
						shares = 1;
					}
				}
			}
			if (!shares) {
				continue;
			}
			(*pairs)++;
			for (int swap = 0; swap < 2; swap++) {
				Combat c;
				combatInit(&c, data, 1);
				int ownHex = 24;
				combatAdd(&c, swap, a, MAX_STARS, swap ? hexMirror(ownHex) : ownHex);
				combatAdd(&c, 1 - swap, b, 1, swap ? ownHex : hexMirror(ownHex));
				int w = combatRun(&c);
				if (w == swap) {
					score += 2;
				} else if (w == 2) {
					score += 1;
				}
				games++;
			}
		}
	}
	if (games == 0) {
		return -1;
	}
	return (int)(score * 100 / (games * 2));
}

const char* mark(int ok) { return ok ? "ok " : "OUT"; }

void report(const Data* data, const Stats* s, unsigned int seed)
{
	printf("sim: %d games, seed %u, %d bots per game\n\n", s->games, seed, PLAYERS);
	printf("== Balance targets ==\n");

	long avg10 = s->roundsTotal * 10 / s->games;
	printf("[%s] game length: avg %ld.%ld rounds (min %d, max %d), %d%% within 28-42; target avg 28-42\n",
	       mark(avg10 >= 280 && avg10 <= 420), avg10 / 10, avg10 % 10, s->roundsMin, s->roundsMax,
	       (int)(s->roundsInRange * 100 / s->games));

	if (s->fights > 0) {
		long sec10 = s->fightTicks * 10 / TICKS_PER_SECOND / s->fights;
		long draw10 = s->draws * 1000 / s->fights;
		printf("[%s] fight length: avg %ld.%ld s over %ld PvP fights; target 12-25 s\n", mark(sec10 >= 120 && sec10 <= 250),
		       sec10 / 10, sec10 % 10, s->fights);
		printf("[%s] draws: %ld.%ld%% of PvP fights; target under 5%%\n", mark(draw10 < 50), draw10 / 10, draw10 % 10);
	}
	if (s->pveFights > 0) {
		printf("     PvE win rate of the shown player: %ld%% over %ld fights\n", s->pveWins * 100 / s->pveFights, s->pveFights);
	}

	static const char* kStyleNames[BOT_STYLE_COUNT] = { "STANDARD", "REROLL", "FAST8" };
	for (int k = 0; k < BOT_STYLE_COUNT; k++) {
		if (s->placeCount[k] == 0) {
			continue;
		}
		long avg100 = s->placeSum[k] * 100 / s->placeCount[k];
		printf("[%s] bot style %-8s: avg placement %ld.%02ld over %ld bots, top 4 in %ld%%; target 4.0-5.0\n",
		       mark(avg100 >= 400 && avg100 <= 500), kStyleNames[k], avg100 / 100, avg100 % 100, s->placeCount[k],
		       s->styleTop4[k] * 100 / s->placeCount[k]);
	}

	printf("\ntraits active on final boards (top-4 rate target 36-64%%):\n");
	for (int t = 0; t < data->traitCount; t++) {
		if (s->traitActive[t] == 0) {
			printf("[OUT] %-12s never active\n", data->traits[t].name);
			continue;
		}
		long rate = s->traitTop4[t] * 100 / s->traitActive[t];
		printf("[%s] %-12s active on %5ld boards (%2ld%% of all), top 4 in %ld%%\n", mark(rate >= 36 && rate <= 64),
		       data->traits[t].name, s->traitActive[t], s->traitActive[t] * 100 / s->boardTotal, rate);
	}

	printf("\nunits on final boards (target: at most 60%% of top-4 boards):\n");
	for (int u = 0; u < data->unitCount; u++) {
		long pick = s->unitBoards[u] * 100 / s->boardTotal;
		long top4 = s->unitBoards[u] > 0 ? s->unitTop4[u] * 100 / s->unitBoards[u] : 0;
		long share = s->top4Total > 0 ? s->unitTop4[u] * 100 / s->top4Total : 0;
		printf("[%s] %-28s cost %d  pick %3ld%%  top-4 rate %3ld%%  on %3ld%% of top-4 boards\n", mark(share <= 60),
		       data->units[u].name, data->units[u].cost, pick, top4, share);
	}

	printf("\nstar levels (3 star 1-cost against 1 star 4-cost sharing a trait, one against one; target 35-65%%):\n");
	int pairs = 0;
	int win   = starMatchup(data, 1, 4, &pairs);
	if (win < 0) {
		printf("[OUT] no pair found\n");
	} else {
		printf("[%s] 3-star 1-cost wins %d%% over %d pairs\n", mark(win >= 35 && win <= 65), win, pairs);
	}
}

int fight(unsigned int seed)
{
	const Data* data = defaultData();
	for (int preset = 0; preset < selfplayPresetCount(); preset++) {
		Combat c;
		selfplaySetup(&c, data, preset, seed);
		combatRun(&c);
		int hp[2]    = { 0, 0 };
		int alive[2] = { 0, 0 };
		for (int i = 0; i < c.fighterCount; i++) {
			if (c.fighters[i].alive) {
				alive[c.fighters[i].side]++;
				hp[c.fighters[i].side] += c.fighters[i].hp;
			}
		}
		printf(AB_RESULT_FORMAT, preset, seed, c.winner, c.tick, alive[0], alive[1], hp[0], hp[1]);
	}
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	if (argc >= 2 && strcmp(argv[1], "fight") == 0) {
		unsigned int seed = 1;
		if (argc >= 3) {
			sscanf(argv[2], "%u", &seed);
		}
		return fight(seed);
	}

	int games         = 200;
	unsigned int seed = 1;
	if (argc >= 2) {
		sscanf(argv[1], "%d", &games);
	}
	if (argc >= 3) {
		sscanf(argv[2], "%u", &seed);
	}
	if (games < 1) {
		games = 1;
	}

	const Data* data = defaultData();
	static Stats stats;
	memset(&stats, 0, sizeof(stats));
	stats.roundsMin = 1 << 30;
	for (int i = 0; i < games; i++) {
		playGame(data, seed + (unsigned int)i, &stats);
	}
	report(data, &stats, seed);
	return 0;
}
