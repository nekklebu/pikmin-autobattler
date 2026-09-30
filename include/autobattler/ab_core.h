#ifndef _AUTOBATTLER_AB_CORE_H
#define _AUTOBATTLER_AB_CORE_H

// Autobattler rules core.
//
// Plain C++98 subset: integers only, no allocation, no standard library, no
// exceptions or RTTI. It builds with Metrowerks for the GameCube and with a
// host g++ for tests, and a given seed must give the same result on both, so
// never use floats here and never divide a negative number.
//
// The engine glue (drawing, animation, controller, menus) only reads this
// state and the per-tick combat events; it never decides game rules.
//
// Each .cpp owns one section below. Add private helpers in your .cpp; add to
// this header only inside your own section, and never change another
// section's declarations.

namespace ab {

enum {
	BOARD_COLS  = 7,
	BOARD_ROWS  = 8,                       // combat board: side 0 rows 0-3, side 1 rows 4-7
	SIDE_ROWS   = 4,
	HEXES       = BOARD_COLS * BOARD_ROWS, // hex index = row * BOARD_COLS + col
	SIDE_HEXES  = BOARD_COLS * SIDE_ROWS,  // one player's half; own row 3 is the front row
	BENCH_SLOTS = 9,
	SHOP_SLOTS  = 5,
	MAX_PLAYERS = 8,
	MAX_LEVEL   = 9,
	MAX_STARS   = 3,
	MAX_COST    = 5,

	MAX_UNIT_TYPES  = 64,
	MAX_TRAITS      = 24,
	MAX_UNIT_TRAITS = 3,
	MAX_TRAIT_TIERS = 4,

	MAX_FIGHTERS = 24, // both sides; a board holds at most MAX_LEVEL units
	MAX_EVENTS   = 128, // per combat tick

	TICKS_PER_SECOND  = 30,
	COMBAT_TICK_LIMIT = 45 * TICKS_PER_SECOND,

	NONE       = -1,
	TRAIT_NONE = 255,
};

// ---------------------------------------------------------------------------
// ab_rng.cpp: deterministic xorshift32
// ---------------------------------------------------------------------------

struct Rng {
	unsigned int state;
};

void rngSeed(Rng* rng, unsigned int seed); // seed 0 is remapped, never stuck at 0
unsigned int rngNext(Rng* rng);
int rngRange(Rng* rng, int n); // uniform in [0, n); returns 0 when n <= 0

// ---------------------------------------------------------------------------
// ab_hex.cpp: the 7x8 hex board ("odd-r" offset rows: odd rows shifted right)
// ---------------------------------------------------------------------------

int hexIndex(int col, int row); // NONE when off the board
int hexCol(int hex);
int hexRow(int hex);
int hexDistance(int a, int b);
int hexNeighbors(int hex, int out[6]); // on-board neighbours in a fixed order, returns the count
int hexMirror(int hex);                // side 1 places units by its own board: combat hex = hexMirror(own hex)
// Next hex on a shortest path from `from` to any free hex within `range` of
// `target`, never entering hexes where blocked[hex] != 0. Returns `from` when
// already in range and NONE when no path exists. Ties break by neighbour order.
int hexStepToward(int from, int target, int range, const unsigned char blocked[HEXES]);

// ---------------------------------------------------------------------------
// ab_data.cpp: units and traits. Tables are data, the rules read them.
// ---------------------------------------------------------------------------

enum Element {
	ELEM_NONE,
	ELEM_FIRE,
	ELEM_WATER,
	ELEM_ELECTRIC,
	ELEM_POISON,
	ELEM_COUNT,
};

enum AbilityKind {
	ABIL_NONE,
	ABIL_STRIKE, // power damage to the current target
	ABIL_SLAM,   // power damage to every enemy within radius of the caster
	ABIL_BREATH, // power damage to every enemy on the line of `radius` hexes toward the target
	ABIL_BLAST,  // power damage to the target and every enemy within radius of it
	ABIL_STUN,   // power damage to the target and stun it for `ticks`
	ABIL_HEAL,   // heal the caster by power
	ABIL_SHIELD, // shield of power on the caster and allies within radius for `ticks`
	ABIL_BURN,   // power damage spread over `ticks` on the target
	ABIL_LEAP,   // jump next to the farthest enemy within radius, then power damage to it
	ABIL_COUNT,
};

struct UnitType {
	const char* name;
	short enemyId;         // Pikmin 2 EEnemyTypeID used for the model, NONE for units from other games
	unsigned char cost;    // 1..MAX_COST
	unsigned char range;   // attack range in hexes, 1 = melee
	unsigned char element; // Element of its attacks and ability
	unsigned char traits[MAX_UNIT_TRAITS]; // TRAIT_NONE when unused
	int hp[MAX_STARS];
	int attack[MAX_STARS];
	short armor;       // damage taken = damage * 100 / (100 + armor)
	short attackTicks; // ticks between attacks
	short moveTicks;   // ticks to move one hex
	short manaMax;
	short manaStart;
	unsigned char ability; // AbilityKind
	unsigned char abilityRadius;
	short abilityTicks; // duration for stun, shield and burn
	int abilityPower[MAX_STARS];
};

enum BonusKind {
	BONUS_NONE,
	BONUS_HP_PCT,        // +value% max hp
	BONUS_ATTACK_PCT,    // +value% attack
	BONUS_ARMOR,         // +value armor
	BONUS_HASTE_PCT,     // attackTicks cut by value%
	BONUS_MANA_START,    // +value starting mana
	BONUS_ABILITY_PCT,   // +value% ability power
	BONUS_RESIST_ELEM,   // value% less damage from the trait's element
	BONUS_LIFESTEAL_PCT, // heal value% of damage dealt
	BONUS_COUNT,
};

struct TraitDef {
	const char* name;
	unsigned char element;  // for BONUS_RESIST_ELEM, else ELEM_NONE
	unsigned char bonus;    // BonusKind
	unsigned char teamWide; // 1: every unit on the side gets it, 0: only units with the trait
	unsigned char tierCount;
	unsigned char thresholds[MAX_TRAIT_TIERS]; // distinct unit types needed per tier, ascending
	short values[MAX_TRAIT_TIERS];             // bonus value per tier
};

struct Data {
	const UnitType* units;
	int unitCount;
	const TraitDef* traits;
	int traitCount;
};

const Data* defaultData(); // the shipped roster

// ---------------------------------------------------------------------------
// ab_combat.cpp: one fight between two sides, stepped tick by tick
// ---------------------------------------------------------------------------

struct Fighter {
	signed char type; // index into Data::units
	unsigned char stars;
	unsigned char side;
	unsigned char alive;
	signed char hex;
	signed char target; // fighter index or NONE
	int hp;
	int maxHp;
	int attack;
	int shield;
	int abilityPower;
	short armor;
	short attackTicks;
	short moveTicks;
	short manaMax;
	short mana;
	short attackCd;
	short moveCd;
	short stunTicks;
	short shieldTicks;
	short burnTicks;
	int burnPerTick;
	short resist[ELEM_COUNT]; // percent less damage taken, by element
	short lifestealPct;
	int damageDealt; // stats for balance runs
	int damageTaken;
};

enum EventKind {
	EV_MOVE,   // a: fighter, hexFrom -> hexTo, value: ticks the move takes
	EV_ATTACK, // a attacks b
	EV_DAMAGE, // b takes value damage from a (element set)
	EV_CAST,   // a casts ability kind `value` at b / hexTo
	EV_HEAL,   // a heals value (shields too)
	EV_STUN,   // b is stunned for value ticks
	EV_DIE,    // a dies
	EV_END,    // combat over, value: winner
};

struct Event {
	unsigned short tick;
	unsigned char kind;
	unsigned char element;
	signed char a;
	signed char b;
	signed char hexFrom;
	signed char hexTo;
	int value;
};

struct Combat {
	const Data* data;
	Fighter fighters[MAX_FIGHTERS];
	int fighterCount;
	Rng rng;
	int tick;
	int winner; // NONE while running; 0 or 1; 2 for a draw at COMBAT_TICK_LIMIT
	Event events[MAX_EVENTS]; // this tick's events only
	int eventCount;
};

void combatInit(Combat* c, const Data* data, unsigned int seed);
// Adds a fighter at a combat-board hex with its stats from the unit type and
// star level. Returns its index, or NONE if the hex is taken or the board is full.
int combatAdd(Combat* c, int side, int type, int stars, int hex);
void combatStep(Combat* c); // advance one tick, filling c->events
int combatRun(Combat* c);   // step to the end, returns the winner
int combatSurvivors(const Combat* c, int side, int* starSum); // alive count, optional star sum

// ---------------------------------------------------------------------------
// ab_traits.cpp: synergies
// ---------------------------------------------------------------------------

// Counts distinct unit types per trait for one side's fighters. Returns the
// number of traits with a non-zero count.
int traitCounts(const Combat* c, int side, unsigned char counts[MAX_TRAITS]);
int traitTier(const TraitDef* trait, int count); // active tier index, NONE if below the first threshold
void combatApplyTraits(Combat* c); // call once after adding every fighter, before the first step

// ---------------------------------------------------------------------------
// ab_shop.cpp: units owned by a player, the shared pool, shop and economy
// ---------------------------------------------------------------------------

struct UnitInst {
	signed char type; // NONE when the slot is empty
	unsigned char stars;
};

enum Where {
	WHERE_BENCH,
	WHERE_BOARD,
};

struct Player {
	int hp;
	int gold;
	int level;
	int xp;
	int streak; // > 0 wins in a row, < 0 losses in a row
	unsigned char alive;
	unsigned char isBot;
	unsigned char botStyle;
	unsigned char shopLocked;
	UnitInst board[SIDE_HEXES]; // by own-board hex
	UnitInst bench[BENCH_SLOTS];
	signed char shop[SHOP_SLOTS]; // unit type or NONE
};

struct Pool {
	unsigned char left[MAX_UNIT_TYPES];
};

extern const unsigned char kShopOdds[MAX_LEVEL][MAX_COST]; // percent per cost, by level - 1
extern const unsigned char kPoolSize[MAX_COST];
extern const unsigned char kXpToNext[MAX_LEVEL]; // XP to reach the next level, 0 at max

void poolInit(Pool* pool, const Data* data);
void playerInit(Player* p, int isBot, int botStyle);
void shopRoll(Player* p, Pool* pool, const Data* data, Rng* rng); // returns unbought units to the pool, draws SHOP_SLOTS
int shopReroll(Player* p, Pool* pool, const Data* data, Rng* rng); // pays 2 gold; 0 if it can't
int shopBuy(Player* p, Pool* pool, const Data* data, int slot); // to the bench, merging stars; 0 if it can't
int unitSell(Player* p, Pool* pool, const Data* data, int where, int slot);
int unitMove(Player* p, int fromWhere, int fromSlot, int toWhere, int toSlot); // swaps; respects the board cap
int buyXp(Player* p); // pays 4 gold for 4 XP; 0 if it can't
void addXp(Player* p, int xp);
int boardCount(const Player* p);
int roundIncome(const Player* p); // base + interest + streak bonus
// Additions by ab_shop.cpp (the Player carries no round, so the early-round base income needs the stage):
int baseIncome(int stage, int round);                        // 2 / 3 / 4 for 1-1 / 1-2 / 1-3, then 5
int roundIncomeAt(const Player* p, int stage, int round);    // baseIncome + interest + streak bonus; roundIncome(p) is this at 2-1
void playerReturnUnits(Player* p, Pool* pool);               // board, bench and shop copies back to the pool (elimination)

// ---------------------------------------------------------------------------
// ab_bot.cpp: AI players
// ---------------------------------------------------------------------------

enum BotStyle {
	BOT_STANDARD, // levels on curve, keeps interest, builds its strongest traits
	BOT_REROLL,   // rolls at level 5-6 for three-star 1 and 2 costs
	BOT_FAST8,    // saves, rushes level 8, buys 4 and 5 costs
	BOT_STYLE_COUNT,
};

struct Game;
void botPlan(Game* g, int player); // one whole planning phase: buy, sell, level, place

// ---------------------------------------------------------------------------
// ab_game.cpp: rounds, pairings, damage, elimination
// ---------------------------------------------------------------------------

enum Phase {
	PHASE_PLANNING,
	PHASE_COMBAT,
	PHASE_GAMEOVER,
};

struct Game {
	const Data* data;
	Player players[MAX_PLAYERS];
	int playerCount;
	Pool pool;
	Rng rng;
	int stage; // TFT-style stage-round, starting at 1-1
	int round;
	int phase;
	signed char opponent[MAX_PLAYERS]; // this round's opponent, NONE in a PvE round
	signed char ghost[MAX_PLAYERS];    // 1 when the opponent is a ghost copy (odd player count)
	signed char placement[MAX_PLAYERS]; // finishing place, 0 while alive
	int roundCount;
	// Additions by ab_game.cpp, appended after the original fields: state carried
	// between gameStartCombats and gameFinishCombats, and the pairing history.
	unsigned int seed;                  // the game seed, mixed into every combat seed
	int shownPlayer;                    // the player whose combat the engine steps, NONE when headless
	signed char lastOpponent[MAX_PLAYERS]; // last round's opponent, NONE after a PvE round
	signed char outcome[MAX_PLAYERS];   // this round's RoundOutcome, NONE for players not in it
	int damage[MAX_PLAYERS];            // PvP hp this player loses this round (decided when the combat ends)
};

enum RoundOutcome {
	OUTCOME_LOSS,
	OUTCOME_WIN,
	OUTCOME_DRAW,
};

// Humans take player slots 0..humans-1; the rest are bots with mixed styles.
void gameInit(Game* g, const Data* data, unsigned int seed, int players, int humans);
int isPveRound(int stage, int round);
void gameBeginPlanning(Game* g); // income, shop refresh, bots plan
// Pairs players and plays every combat. The combat for `shownPlayer` (NONE for
// all headless) is only set up in `shown`, for the engine to step and draw.
void gameStartCombats(Game* g, int shownPlayer, Combat* shown);
void gameFinishCombats(Game* g, const Combat* shown); // damage, streaks, eliminations, next round
int gameOver(const Game* g);
// Additions by ab_game.cpp:
// Puts one unit on the first free bench slot and merges triples. The copy must
// already have left the pool. Returns 0 when the bench is full.
int playerGiveUnit(Player* p, int type);

// Self-play presets for the in-game arena and `sim fight`. Each preset is a
// fixed board per side built from defaultData(), traits applied, nothing stepped.
int selfplayPresetCount();
void selfplaySetup(Combat* c, const Data* data, int preset, unsigned int seed);
// One line per finished preset. alive0/alive1 count survivors per side and
// hp0/hp1 sum the hp of those survivors; ticks is Combat::tick.
#define AB_RESULT_FORMAT "AB RESULT preset=%d seed=%u winner=%d ticks=%d alive0=%d alive1=%d hp0=%d hp1=%d\n"

} // namespace ab

#endif
