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

// Family mechanics. A trait with an effect other than EFFECT_NONE gives its units a
// mechanic instead of (or besides) a stat bonus; `params[tier]` are its numbers, in
// the order listed here. ab_traits.cpp copies them into Fighter::fx at the start of a
// fight and ab_combat.cpp plays them. Roles keep EFFECT_NONE and their `bonus`.
enum EffectKind {
	EFFECT_NONE,
	EFFECT_DEVOUR,   // a kill heals p0% of max hp and adds p1% attack for the fight, at most p2 stacks
	EFFECT_RAGE,     // below p0% hp (once): attack cooldown cut by p1%, damage taken cut by p2%
	EFFECT_VOLATILE, // on death, p0% of its attack as damage to every enemy within p1 hexes (chains are capped)
	EFFECT_BREATH,   // ability radius +p0; enemies it hits burn for p1% of its power and are slowed p2% for p3 ticks
	EFFECT_BOUNCE,   // slam, blast and strike repeat p0 times on the nearest enemy not yet hit, at p1% power
	EFFECT_SWARM,    // +p0% attack per other trait type on the board and +p2% flat; the first attack gets +p1%
	EFFECT_SHELL,    // ignores the first p0 hits (burn excepted), then the shell is gone
	EFFECT_STOMP,    // an attack also hits the neighbours of its target for p0% attack; p1 = 1 pushes them back a hex
	EFFECT_AMBUSH,   // hits that leave an enemy under p0% hp kill it; the first attack gets +p1%
	EFFECT_PINCH,    // each hit strips p0 armor from the target, at most p1 per target
	EFFECT_HOARD,    // run layer only: +p0 gold for each combat won, +p1 to the interest cap
	EFFECT_COUNT,
};

enum {
	EFFECT_PARAMS = 4,
};

struct TraitDef {
	const char* name;
	unsigned char element;  // for BONUS_RESIST_ELEM, else ELEM_NONE
	unsigned char bonus;    // BonusKind
	unsigned char teamWide; // 1: every unit on the side gets it, 0: only units with the trait
	unsigned char tierCount;
	unsigned char thresholds[MAX_TRAIT_TIERS]; // distinct unit types needed per tier, ascending
	short values[MAX_TRAIT_TIERS];             // bonus value per tier
	// Appended: the family mechanic (see EffectKind). A trait may have both a bonus and an effect.
	unsigned char effect;                      // EffectKind
	short params[MAX_TRAIT_TIERS][EFFECT_PARAMS];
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

// One fighter's family mechanics, filled by combatApplyTraits (all zero = none).
// The fields ending in Stacks, Hits, Stripped, Ticks and `raging` are fight state.
struct FamilyFx {
	short devourHealPct, devourAtkPct, devourCap, devourStacks;
	short rageBelowPct, rageHastePct, rageResistPct, raging;
	short volatilePct, volatileRadius;
	short castRadius, castBurnPct, castSlowPct, castStatusTicks;
	short bounces, bouncePct;
	short shellHits;
	short stompPct, stompPush;
	short executePct, firstHitPct; // firstHitPct is spent by the first attack
	short pinchArmor, pinchCap, armorStripped; // armorStripped: taken from this fighter so far
	short slowTicks, slowPct;                  // this fighter is slowed
};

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
	FamilyFx fx;     // appended: family mechanics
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
	// Appended kinds. A viewer that doesn't know them can ignore them: hp, positions and
	// deaths all reach it through the events above.
	EV_EXPLODE, // a (already dead) explodes at hexFrom, value: damage per enemy hit, element set
	EV_PROC,    // a family mechanic fired, value: a ProcKind; see ProcKind for a, b and the hexes
};

enum ProcKind {
	PROC_DEVOUR,  // a ate b: healed and gained attack
	PROC_RAGE,    // a enraged
	PROC_SHELL,   // b's shell ate a hit from a
	PROC_BOUNCE,  // a's ability bounced from hexFrom to hexTo, b is the new target
	PROC_STOMP,   // a's attack stomped around b at hexTo
	PROC_EXECUTE, // a executed b
	PROC_AMBUSH,  // a's first attack got its bonus
	PROC_PINCH,   // a stripped armor from b
	PROC_SLOW,    // a slowed b
	PROC_BURN,    // a set b alight with its breath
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
	int chainDepth; // appended: nesting of death explosions while one resolves, capped
	unsigned int bossMask; // appended: bit i set = fighter i is a boss-fight giant; only the viewer reads it (sizing)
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
// Roguelite run layer (docs/autobattler/ROGUELITE.md). It replaces the
// multiplayer Game: the tables live in ab_data.cpp, the run in ab_game.cpp, the
// test players in ab_bot.cpp. The player is always side 0, the enemy side 1.
// ---------------------------------------------------------------------------

enum BotStyle { // kept because playerInit still takes a style; the run layer doesn't use it
	BOT_STANDARD,
	BOT_REROLL,
	BOT_FAST8,
	BOT_STYLE_COUNT,
};

enum {
	MAX_ACTS        = 3,
	MAX_NODES       = 12, // an act has 9 or 10
	MAX_RELICS      = 16,
	MAX_AUGMENTS    = 8,
	MAX_CHOICES     = 3,
	RELIC_OFFERS    = 2, // relics for sale in each shop phase
	MAX_ENEMY_UNITS = 9,

	MAX_TEMPLATE_SLOTS = 9,
	SLOT_CANDIDATES    = 6,
};

// --- Relics and augments (ab_data.cpp) --------------------------------------

enum EconKind {
	ECON_NONE,
	ECON_GOLD_PER_WIN,     // +value gold for every combat won
	ECON_REROLL_DISCOUNT,  // a unit reroll costs value less (never under 1)
	ECON_INTEREST_CAP,     // the interest cap rises by value
	ECON_XP_PER_COMBAT,    // +value free XP after every combat
	ECON_COUNT,
};

// A run-long passive. Relics and augments share this shape. The combat part
// reuses BonusKind and is applied once, after the traits, to the player's side.
struct PerkDef {
	const char* name;
	unsigned char bonus;    // BonusKind, BONUS_NONE when the perk is economy only
	unsigned char trait;    // only units with this trait get it, TRAIT_NONE: every unit
	unsigned char element;  // for BONUS_RESIST_ELEM
	short value;            // bonus value, as in TraitDef::values
	unsigned char econ;     // EconKind
	short econValue;
	short instantGold;      // paid once, when taken
	short instantXp;        // likewise
	unsigned char price;    // gold in the shop (relics), 0 for augments
	const char* text;       // one line for the menu
};

// --- Enemy templates (ab_data.cpp) ------------------------------------------

enum CombatKind {
	COMBAT_NORMAL,
	COMBAT_ELITE,
	COMBAT_BOSS,
};

enum SlotRole {
	SLOT_FRONT, // own row 3
	SLOT_MID,   // own row 2
	SLOT_BACK,  // own row 1
};

struct TemplateSlot {
	unsigned char role;  // SlotRole
	unsigned char col;   // base column 0-6, jittered by one column in either direction
	unsigned char fixed; // 1: always present (the boss), as candidates[0] at `stars`
	unsigned char stars; // for a fixed slot
	unsigned char count; // candidates in use
	short candidates[SLOT_CANDIDATES]; // enemyIds (Pikmin 2 EEnemyTypeID), any cost
};

// A rule the enemy side plays when the fight starts, built from an ability kind:
// ABIL_SHIELD shields every enemy (pct of its max hp, for `ticks`), ABIL_STUN
// stuns the `count` foremost player units for `ticks`, ABIL_BURN burns every player
// unit for pct of its max hp over `ticks`. bossMana: the fixed unit starts with full
// mana, so its first cast comes at once.
struct EnemyRule {
	unsigned char kind; // AbilityKind, ABIL_NONE for no rule
	short pct;
	short ticks;
	unsigned char count;
	unsigned char bossMana;
};

struct EnemyTemplate {
	const char* name;
	unsigned char act;   // 0-2: the act it appears in
	unsigned char kind;  // CombatKind
	unsigned char theme; // trait the comp is built around
	unsigned char slotCount;
	TemplateSlot slots[MAX_TEMPLATE_SLOTS]; // in filling order: the first slots are kept when the budget is small
	EnemyRule rule;
};

// Numbers the run is tuned with.
struct ActTuning {
	short income;           // flat gold paid after every combat
	short budgetBase;       // power points of the act's first combat
	short budgetStep;       // added for every later combat of the act
	unsigned char maxUnits; // enemy unit cap
};

struct RunTuning {
	short startGold;
	unsigned char startLevel;
	unsigned char lives;
	short winGold;          // extra gold for a win (the old PvE reward)
	short freeXp;           // XP after every combat
	short eliteBudgetPct;   // budget of an elite, percent of the normal one
	short bossBudgetPct;
	short unitSharePct;     // one unit may cost at most this percent of the budget
	short relicRerollCost;
	short relicChoiceGold;  // paid instead when every relic is owned
	ActTuning acts[MAX_ACTS];
};

struct RunData {
	const PerkDef* relics;
	int relicCount;
	const PerkDef* augments;
	int augmentCount;
	const EnemyTemplate* templates;
	int templateCount;
	const RunTuning* tuning;
};

const RunData* defaultRunData();

// --- The run (ab_game.cpp) --------------------------------------------------

enum NodeKind {
	NODE_COMBAT,
	NODE_ELITE,
	NODE_BOSS,    // the last node of every act
	NODE_RELIC,   // pick one of three relics
	NODE_GIFT,    // pick one of three units
	NODE_GAMBLE,  // risk gold for a bigger reward, or take a safe smaller one
	NODE_TRAINING, // pick one of three traits, its units get a permanent bonus
	NODE_KIND_COUNT,
};

struct Node {
	unsigned char kind;   // NodeKind
	unsigned char combat; // for combats: the ordinal among the act's combats (0..), else 0
};

enum RunPhase {
	RUN_NODE_PENDING, // standing at runCurrentNode, not entered yet; arrange the board freely
	RUN_SHOP,         // shop phase: after every combat, and once at the start
	RUN_CHOICE,       // a choose-one-of-three is open in Run::choice
	RUN_COMBAT,       // a combat node was entered: runStartCombat, step it, runFinishCombat
	RUN_WON,
	RUN_LOST,
};

enum ChoiceKind {
	CHOICE_NONE,
	CHOICE_RELIC,    // id = relic index
	CHOICE_UNIT,     // id = unit type
	CHOICE_AUGMENT,  // id = augment index
	CHOICE_TRAINING, // id = trait
	CHOICE_GAMBLE,   // id = GambleOption, price = the gold it stakes
};

enum ChoiceSource {
	FROM_NODE, // an encounter: the run goes back to NODE_PENDING
	FROM_WIN,  // a reward after a won combat: the shop follows
	FROM_LOSS, // the consolation pick after a lost combat: the shop follows
};

enum GambleOption {
	GAMBLE_SAFE,    // a small sure gain
	GAMBLE_RISK,    // stake gold, win a bigger sum or lose the stake
	GAMBLE_JACKPOT, // stake more gold for a chance at a relic
};

struct Choice {
	unsigned char kind;   // ChoiceKind
	unsigned char source; // ChoiceSource
	unsigned char count;  // options in use, at most MAX_CHOICES
	short id[MAX_CHOICES];
	short price[MAX_CHOICES]; // gold staked or needed, 0 for most
};

struct EnemyUnit {
	signed char type;
	unsigned char stars;
	signed char hex;  // on the enemy's own board like a player's: row 3 is the front; combat hex = hexMirror(hex)
	unsigned char boss; // the fixed unit of a boss template
};

// What the enemy side of one combat looks like. Identical for every attempt.
struct EnemyComp {
	int templateIndex; // into RunData::templates
	int kind;          // CombatKind
	int budget;        // power points it was allowed
	int points;        // power points it spent
	int count;
	EnemyUnit units[MAX_ENEMY_UNITS];
	EnemyRule rule;
};

struct RunStats {
	int combats; // fought, retries included
	int wins;
	int losses;
	int draws;   // counted in losses too
	long ticks;  // summed over all combats
};

struct Run {
	const Data* data;
	const RunData* rdata;
	unsigned int seed;
	Rng rng;            // everything random that isn't a combat or an enemy
	int actCount;       // 2 or 3
	int act;            // 0-based
	int node;           // the node to play next; == nodeCount once the boss is down
	int nodeCount;
	Node nodes[MAX_NODES];
	int actDone;        // the boss is down and the act changes when the shop is left
	int lives;
	int attempt;        // losses at the current node, 0 on the first try
	int phase;          // RunPhase
	Player player;      // gold, level, xp, board and bench; hp and streak are unused
	Pool pool;          // per run; enemies never draw from it
	short relics[MAX_RELICS];
	int relicCount;
	short augments[MAX_AUGMENTS];
	int augmentCount;
	unsigned char trained[MAX_TRAITS]; // training levels per trait
	Choice choice;
	signed char relicOffer[RELIC_OFFERS]; // relic index for sale or NONE
	EnemyComp enemy;    // the combat entered (valid in RUN_COMBAT)
	RunStats stats;
	// The last finished combat and payout, for results screens and the sim.
	int lastWinner;     // NONE before the first combat, else 0, 1 or 2
	int lastTicks;
	int lastKind;       // CombatKind
	int lastAct;
	int lastNode;
	int lastIncome;     // gold paid after it, interest included
	int lastInterest;
	int lastGamble;     // 1 won, 0 lost, NONE when no gamble has been played
};

// Builds the node list of an act from the run seed alone: 9 or 10 nodes, 5 or 6
// combats with the boss last, the rest encounters. Returns the node count.
int actMapGenerate(unsigned int seed, int act, Node out[MAX_NODES]);
// The enemy side of the combat at (act, node). Depends on the seed, act, node
// and kind only, never on the attempt.
void enemyGenerate(const Data* data, const RunData* rdata, unsigned int seed, int act, int node, int kind, EnemyComp* out);
int unitPoints(int cost, int stars); // the power points a unit is worth to the budget
int enemyBudget(const RunData* rdata, int act, int combat, int kind);

// actCount 2 or 3. Leaves the run in the start shop (RUN_SHOP) with the free 1-cost unit on the bench.
void runStart(Run* r, const Data* data, unsigned int seed, int actCount);
const Node* runCurrentNode(const Run* r); // 0 when the run is over or the act is done
int runPreviewEnemy(const Run* r, EnemyComp* out); // the comp of the current combat node; 0 for an encounter
int runEnterNode(Run* r);                 // RUN_NODE_PENDING only: a combat goes to RUN_COMBAT, an encounter opens a choice
int runChoose(Run* r, int index);         // RUN_CHOICE only; 0 if the option can't be taken
unsigned int runCombatSeed(const Run* r); // mixes seed, act, node and attempt
// Sets `c` up for the current combat: board, enemy comp, traits, relics, augments and the enemy rule.
int runStartCombat(Run* r, Combat* c);
// Applies the result: income, rewards, lives, then the next phase. A combat that
// the engine didn't finish is run to its end on a copy first.
void runFinishCombat(Run* r, const Combat* done);
int runResolveCombat(Run* r); // headless: start, run to the end, finish; returns the winner

// Shop phase. The shop follows every combat, won or lost. Board and bench moves
// (unitMove) are free in every phase but RUN_COMBAT and go straight to r->player.
void runEnterShop(Run* r); // called by the run itself; rolls the unit shop and the relic offers
int runShopBuy(Run* r, int slot);
int runShopSell(Run* r, int where, int slot); // returns the gold refunded
int runShopReroll(Run* r);
int runShopBuyXp(Run* r);
int runShopBuyRelic(Run* r, int offer);
int runShopRerollRelics(Run* r);
void runShopToggleLock(Run* r);
int runLeaveShop(Run* r); // to the next node, or to the next act after a boss
int runRerollCost(const Run* r);
int runInterestCap(const Run* r);
int runHasRelic(const Run* r, int relic);
// What the next combat pays, `win` 1 or 0: flat income + interest + relics (+ winGold on a win).
int runIncomeNow(const Run* r, int win);
// Adds the relics, augments and training to the side-0 fighters of `c`. Called once by runStartCombat.
void runApplyPerks(const Run* r, Combat* c);
// Fields the strongest units up to the level cap (melee in front, long range behind).
void playerAutoPlace(Player* p, const Data* data);

// Puts one unit on the first free bench slot and merges triples. The copy must
// already have left the pool. Returns 0 when the bench is full.
int playerGiveUnit(Player* p, int type);

// --- Test players (ab_bot.cpp, used by sim and tests only) ------------------

enum BotSkill {
	BOT_SKILL_GREEDY,   // pairs and triples, grows its strongest traits, keeps interest, levels on a curve
	BOT_SKILL_SCRIPTED, // spends everything on the best-value shop unit each phase
	BOT_SKILL_COUNT,
};

void botShop(Run* r, int skill);        // one whole shop phase: buy, sell, level, relics, place. Does not leave the shop
int botChoose(const Run* r, int skill); // the option to take in the open choice
int botStep(Run* r, int skill);         // one step of whatever phase the run is in; 0 when the run is over

// --- Self-play presets (ab_game.cpp) -----------------------------------------

// Self-play presets for the in-game arena and `sim fight`. Each preset is a
// fixed board per side built from defaultData(), traits applied, nothing stepped.
int selfplayPresetCount();
void selfplaySetup(Combat* c, const Data* data, int preset, unsigned int seed);
// One line per finished preset. alive0/alive1 count survivors per side and
// hp0/hp1 sum the hp of those survivors; ticks is Combat::tick.
#define AB_RESULT_FORMAT "AB RESULT preset=%d seed=%u winner=%d ticks=%d alive0=%d alive1=%d hp0=%d hp1=%d\n"

} // namespace ab

#endif
