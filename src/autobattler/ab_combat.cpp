#include "autobattler/ab_core.h"

// One fight between two sides, stepped tick by tick (PLAN.md section 3, "Combat").
//
// Conventions the plan leaves open:
// - Events carry the index of the tick that produced them (the first step is
//   tick 0). After a step, Combat::tick is the number of ticks stepped so far,
//   so a draw by the tick limit ends with tick == COMBAT_TICK_LIMIT.
// - attackCd counts down at the start of every turn, including stunned and
//   moving turns. A move of N ticks puts the fighter back to work N ticks
//   later, and a stun of N ticks skips N of the victim's turns.
// - A cast ends the fighter's turn (no attack or move on the same tick).
// - The combat never draws from Combat::rng: every tie breaks by index or
//   neighbour order, so the fight is fully decided by the boards.
// - Family mechanics (EffectKind) live in Fighter::fx and are played by the hooks in
//   dealDamage (shell, rage, pinch, execute, devour, explosion), tryCast (breath
//   status, bounce) and actFighter (first-hit bonus, stomp, slow). Death explosions
//   nest at most MAX_CHAIN deep; every other hook is a single pass over the fighters.

namespace ab {

namespace {

enum {
	ATTACK_MANA = 10, // the attacker's gain per attack
	HIT_MANA    = 5,  // the target's gain per hit
	RESIST_CAP  = 80,
	MAX_CHAIN   = 3, // death explosions inside death explosions
	MAX_BOUNCES = 6,
	PUSH_STAGGER = 3, // ticks a pushed fighter loses
	MIN_ATTACK_TICKS = 5, // what rage can cut an attack cooldown to
};

const UnitType* unitOf(const Combat* c, const Fighter* f) { return &c->data->units[f->type]; }

void emit(Combat* c, int kind, int element, int a, int b, int hexFrom, int hexTo, int value)
{
	// The last slot is kept free so that EV_END always fits.
	int limit = kind == EV_END ? MAX_EVENTS : MAX_EVENTS - 1;
	if (c->eventCount >= limit) {
		return;
	}
	Event* e   = &c->events[c->eventCount++];
	e->tick    = (unsigned short)c->tick;
	e->kind    = (unsigned char)kind;
	e->element = (unsigned char)element;
	e->a       = (signed char)a;
	e->b       = (signed char)b;
	e->hexFrom = (signed char)hexFrom;
	e->hexTo   = (signed char)hexTo;
	e->value   = value;
}

int hexOfFighter(const Combat* c, int i) { return i == NONE ? (int)NONE : (int)c->fighters[i].hex; }

void addMana(Fighter* f, int amount)
{
	int mana = f->mana + amount;
	if (mana > f->manaMax) {
		mana = f->manaMax;
	}
	f->mana = (short)mana;
}

// Heals dst by up to `amount` and reports it. Returns the hp actually restored.
int healFighter(Combat* c, int src, int dst, int amount)
{
	Fighter* t = &c->fighters[dst];
	if (!t->alive || amount <= 0) {
		return 0;
	}
	int room = t->maxHp - t->hp;
	if (amount > room) {
		amount = room;
	}
	if (amount <= 0) {
		return 0;
	}
	t->hp += amount;
	emit(c, EV_HEAL, ELEM_NONE, src, dst, hexOfFighter(c, src), t->hex, amount);
	return amount;
}

int dealDamage(Combat* c, int src, int dst, int amount, int element, int ignoreArmor);

// What a kill does: the killer devours, and a volatile victim explodes.
void onKill(Combat* c, int killer, int dead)
{
	Fighter* d = &c->fighters[dead];

	if (killer != NONE && killer != dead) {
		Fighter* k = &c->fighters[killer];
		if (k->alive && k->side != d->side && k->fx.devourHealPct > 0) {
			healFighter(c, killer, killer, k->maxHp * k->fx.devourHealPct / 100);
			int gain = 0;
			if (k->fx.devourStacks < k->fx.devourCap) {
				gain = k->attack * k->fx.devourAtkPct / 100;
				if (gain < 1 && k->fx.devourAtkPct > 0) {
					gain = 1;
				}
				k->attack += gain;
				k->fx.devourStacks++;
			}
			emit(c, EV_PROC, ELEM_NONE, killer, dead, k->hex, d->hex, PROC_DEVOUR);
		}
	}

	if (d->fx.volatilePct > 0 && c->chainDepth < MAX_CHAIN) {
		int dmg = d->attack * d->fx.volatilePct / 100;
		if (dmg < 1) {
			dmg = 1;
		}
		int element = unitOf(c, d)->element;
		c->chainDepth++;
		emit(c, EV_EXPLODE, element, dead, NONE, d->hex, d->hex, dmg);
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (e->alive && e->side != d->side && hexDistance(d->hex, e->hex) <= d->fx.volatileRadius) {
				dealDamage(c, dead, j, dmg, element, 0);
			}
		}
		c->chainDepth--;
	}
}

// Armor, resist, shield, mana and lifesteal in one place, then the family hooks.
// `src` is NONE for burn, which gives nobody mana or lifesteal and passes through a
// shell. Returns the damage dealt (shield and hp lost; overkill is not counted).
int dealDamage(Combat* c, int src, int dst, int amount, int element, int ignoreArmor)
{
	Fighter* t = &c->fighters[dst];
	if (!t->alive || amount <= 0) {
		return 0;
	}

	if (src != NONE && t->fx.shellHits > 0) {
		t->fx.shellHits--;
		emit(c, EV_PROC, ELEM_NONE, src, dst, hexOfFighter(c, src), t->hex, PROC_SHELL);
		return 0;
	}

	int n = amount;
	if (!ignoreArmor) {
		int divisor = 100 + t->armor;
		if (divisor < 1) {
			divisor = 1;
		}
		n = n * 100 / divisor;
	}
	int resist = 0;
	if (element >= 0 && element < ELEM_COUNT) {
		resist = t->resist[element];
	}
	if (resist > RESIST_CAP) {
		resist = RESIST_CAP;
	}
	n = n * (100 - resist) / 100;
	if (t->fx.raging && t->fx.rageResistPct > 0) {
		int cut = t->fx.rageResistPct > (int)RESIST_CAP ? (int)RESIST_CAP : (int)t->fx.rageResistPct;
		n       = n * (100 - cut) / 100;
	}
	if (n < 1) {
		n = 1; // armor and resist thin a hit down, they never make a unit immune
	}

	int absorbed = 0;
	if (t->shield > 0) {
		absorbed = n < t->shield ? n : t->shield;
		t->shield -= absorbed;
		if (t->shield == 0) {
			t->shieldTicks = 0;
		}
	}
	int lost = n - absorbed;
	if (lost > t->hp) {
		lost = t->hp;
	}
	t->hp -= lost;
	int dealt = absorbed + lost;
	t->damageTaken += dealt;

	emit(c, EV_DAMAGE, element, src, dst, hexOfFighter(c, src), t->hex, dealt);

	if (src != NONE) {
		Fighter* s = &c->fighters[src];
		s->damageDealt += dealt;
		addMana(t, HIT_MANA);
		if (s->alive && s->lifestealPct > 0) {
			healFighter(c, src, src, dealt * s->lifestealPct / 100);
		}

		// Pinch: strip armor, up to the attacker's cap per target.
		if (t->hp > 0 && s->fx.pinchArmor > 0 && t->armor > 0) {
			int strip = s->fx.pinchArmor;
			int room  = s->fx.pinchCap - t->fx.armorStripped;
			if (strip > room) {
				strip = room;
			}
			if (strip > t->armor) {
				strip = t->armor;
			}
			if (strip > 0) {
				t->armor = (short)(t->armor - strip);
				t->fx.armorStripped = (short)(t->fx.armorStripped + strip);
				emit(c, EV_PROC, ELEM_NONE, src, dst, hexOfFighter(c, src), t->hex, PROC_PINCH);
			}
		}

		// Ambush: a hit that leaves the target under the threshold finishes it.
		if (t->hp > 0 && s->fx.executePct > 0 && t->hp * 100 < t->maxHp * s->fx.executePct) {
			emit(c, EV_PROC, ELEM_NONE, src, dst, hexOfFighter(c, src), t->hex, PROC_EXECUTE);
			s->damageDealt += t->hp;
			t->damageTaken += t->hp;
			t->hp = 0;
		}
	}

	// Rage: once, when the hp first falls under the line.
	if (t->hp > 0 && t->fx.rageBelowPct > 0 && !t->fx.raging && t->hp * 100 < t->maxHp * t->fx.rageBelowPct) {
		t->fx.raging = 1;
		int base     = t->attackTicks;
		int haste    = t->fx.rageHastePct > 95 ? 95 : t->fx.rageHastePct;
		int ticks    = base * (100 - haste) / 100;
		int minTicks = base < (int)MIN_ATTACK_TICKS ? base : (int)MIN_ATTACK_TICKS;
		t->attackTicks = (short)(ticks < minTicks ? minTicks : ticks);
		emit(c, EV_PROC, ELEM_NONE, dst, NONE, t->hex, t->hex, PROC_RAGE);
	}

	if (t->hp <= 0) {
		t->hp    = 0;
		t->alive = 0;
		emit(c, EV_DIE, ELEM_NONE, dst, NONE, t->hex, t->hex, 0);
		onKill(c, src, dst);
	}
	return dealt;
}

// Nearest alive enemy by hex distance, ties to the lowest index. `skip` marks
// fighters that must not be chosen (may be null).
int nearestEnemy(const Combat* c, int i, const unsigned char* skip)
{
	const Fighter* f = &c->fighters[i];
	int best         = NONE;
	int bestDist     = 0;
	for (int j = 0; j < c->fighterCount; j++) {
		const Fighter* e = &c->fighters[j];
		if (!e->alive || e->side == f->side || (skip && skip[j])) {
			continue;
		}
		int d = hexDistance(f->hex, e->hex);
		if (best == NONE || d < bestDist) {
			best     = j;
			bestDist = d;
		}
	}
	return best;
}

int hexIsFree(const Combat* c, int hex, int ignoreFighter)
{
	for (int j = 0; j < c->fighterCount; j++) {
		if (j != ignoreFighter && c->fighters[j].alive && c->fighters[j].hex == hex) {
			return 0;
		}
	}
	return 1;
}

// Leap: the enemy farthest from the caster within `radius` (ties to the lowest
// index), landing on the free neighbour of it closest to the caster (ties by
// neighbour order; the caster's own hex counts as free). When the farthest
// enemy has no free neighbour, the next farthest is tried. Returns the enemy
// and sets *landing, or NONE.
int leapPlan(const Combat* c, int i, int radius, int* landing)
{
	const Fighter* f = &c->fighters[i];
	unsigned char tried[MAX_FIGHTERS];
	for (int j = 0; j < MAX_FIGHTERS; j++) {
		tried[j] = 0;
	}
	for (;;) {
		int pick     = NONE;
		int pickDist = 0;
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (!e->alive || e->side == f->side || tried[j]) {
				continue;
			}
			int d = hexDistance(f->hex, e->hex);
			if (d > radius) {
				continue;
			}
			if (pick == NONE || d > pickDist) {
				pick     = j;
				pickDist = d;
			}
		}
		if (pick == NONE) {
			return NONE;
		}
		tried[pick] = 1;

		int nb[6];
		int n        = hexNeighbors(c->fighters[pick].hex, nb);
		int bestHex  = NONE;
		int bestDist = 0;
		for (int k = 0; k < n; k++) {
			if (!hexIsFree(c, nb[k], i)) {
				continue;
			}
			int d = hexDistance(f->hex, nb[k]);
			if (bestHex == NONE || d < bestDist) {
				bestHex  = nb[k];
				bestDist = d;
			}
		}
		if (bestHex != NONE) {
			*landing = bestHex;
			return pick;
		}
	}
}

// The hex one step past `cur` when walking from `prev` to `cur` (odd-r offset layout: the
// offsets of a direction depend on the parity of the row), or NONE off the board.
int hexAhead(int prev, int cur)
{
	int pc = hexCol(prev);
	int pr = hexRow(prev);
	int cc = hexCol(cur);
	int cr = hexRow(cur);
	int dr = cr - pr;
	int dc = cc - pc;
	if (dr != 0) {
		int east = (pr & 1) ? (cc > pc) : (cc >= pc);
		if (cr & 1) {
			dc = east ? 1 : 0;
		} else {
			dc = east ? 0 : -1;
		}
	}
	return hexIndex(cc + dc, cr + dr);
}

// Marks the hexes of a breath line: `radius` steps from `from` toward `target`, each to the
// neighbour closest to the target (first in order on ties). `extra` more hexes continue
// straight on past the target, the way the line came in (the Blowhog bonus).
void breathLine(int from, int target, int radius, int extra, unsigned char line[HEXES], int* lastHex)
{
	for (int h = 0; h < HEXES; h++) {
		line[h] = 0;
	}
	if (radius > HEXES) {
		radius = HEXES;
	}
	int cur      = from;
	int prev     = from;
	int enterPrev = from; // the hex before the target on the way in
	int reached  = 0;
	for (int step = 0; step < radius; step++) {
		int nb[6];
		int n        = hexNeighbors(cur, nb);
		int best     = NONE;
		int bestDist = 0;
		for (int k = 0; k < n; k++) {
			int d = hexDistance(nb[k], target);
			if (best == NONE || d < bestDist) {
				best     = nb[k];
				bestDist = d;
			}
		}
		if (best == NONE) {
			break;
		}
		prev      = cur;
		cur       = best;
		line[cur] = 1;
		if (!reached && cur == target) {
			reached   = 1;
			enterPrev = prev;
		}
	}
	*lastHex = cur;
	if (extra > 0) {
		int p = reached ? enterPrev : prev;
		int q = reached ? target : cur;
		for (int step = 0; step < extra && p != q; step++) {
			int next = hexAhead(p, q);
			if (next == NONE) {
				break;
			}
			line[next] = 1;
			p          = q;
			q          = next;
			*lastHex   = next;
		}
	}
}

// Slow: attack and move cooldowns grow by pct for `ticks` of the victim's turns. A longer
// or stronger slow replaces a shorter one.
void slowFighter(Combat* c, int src, int dst, int pct, int ticks)
{
	Fighter* t = &c->fighters[dst];
	if (!t->alive || pct <= 0 || ticks <= 0) {
		return;
	}
	if (ticks > t->fx.slowTicks) {
		t->fx.slowTicks = (short)ticks;
	}
	if (pct > t->fx.slowPct) {
		t->fx.slowPct = (short)pct;
	}
	emit(c, EV_PROC, ELEM_NONE, src, dst, hexOfFighter(c, src), t->hex, PROC_SLOW);
}

// `ticks` lengthened by the fighter's slow.
int slowedTicks(const Fighter* f, int ticks)
{
	if (f->fx.slowTicks > 0 && f->fx.slowPct > 0) {
		ticks += ticks * f->fx.slowPct / 100;
	}
	return ticks;
}

// One hit of an ability: the damage, then the breath status of a Blowhog caster.
void castHit(Combat* c, int i, int j, int power, int element)
{
	dealDamage(c, i, j, power, element, 0);
	const Fighter* f = &c->fighters[i];
	Fighter* t       = &c->fighters[j];
	if (!t->alive) {
		return;
	}
	if (f->fx.castBurnPct > 0 && f->fx.castStatusTicks > 0) {
		int ticks   = f->fx.castStatusTicks;
		int perTick = power * f->fx.castBurnPct / 100 / ticks;
		if (perTick < 1) {
			perTick = 1;
		}
		if (perTick * ticks >= t->burnPerTick * t->burnTicks) {
			t->burnTicks   = (short)ticks;
			t->burnPerTick = perTick;
		}
		emit(c, EV_PROC, ELEM_NONE, i, j, f->hex, t->hex, PROC_BURN);
	}
	slowFighter(c, i, j, f->fx.castSlowPct, f->fx.castStatusTicks);
}

// Bounce: the cast repeats on the nearest enemy that it has not hit yet (measured from the
// last centre, ties to the lowest index), at bouncePct of the power. Slam and blast hit
// every unhit enemy within `radius` of the new centre, strike only the new target.
void bounceCast(Combat* c, int i, int kind, int power, int element, int radius, unsigned char hit[MAX_FIGHTERS], int fromHex)
{
	const Fighter* f = &c->fighters[i];
	int bounces      = f->fx.bounces > (int)MAX_BOUNCES ? (int)MAX_BOUNCES : (int)f->fx.bounces;
	int bouncePower  = power * f->fx.bouncePct / 100;
	if (bouncePower < 1) {
		return;
	}
	for (int b = 0; b < bounces; b++) {
		int pick     = NONE;
		int pickDist = 0;
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (!e->alive || e->side == f->side || hit[j]) {
				continue;
			}
			int d = hexDistance(fromHex, e->hex);
			if (pick == NONE || d < pickDist) {
				pick     = j;
				pickDist = d;
			}
		}
		if (pick == NONE) {
			return;
		}
		int center = c->fighters[pick].hex;
		emit(c, EV_PROC, element, i, pick, fromHex, center, PROC_BOUNCE);
		if (kind == ABIL_STRIKE) {
			hit[pick] = 1;
			castHit(c, i, pick, bouncePower, element);
		} else {
			for (int j = 0; j < c->fighterCount; j++) {
				const Fighter* e = &c->fighters[j];
				if (e->alive && e->side != f->side && !hit[j] && hexDistance(center, e->hex) <= radius) {
					hit[j] = 1;
					castHit(c, i, j, bouncePower, element);
				}
			}
		}
		fromHex = center;
	}
}

// Tries to cast the fighter's ability this turn. Returns 1 if it did (the
// turn is then over). Abilities that need an engaged target wait until the
// target is in attack range; slam waits for an enemy within its radius; leap
// waits for an enemy within its radius and room to land.
int tryCast(Combat* c, int i)
{
	Fighter* f        = &c->fighters[i];
	const UnitType* u = unitOf(c, f);
	int kind          = u->ability;
	int radius        = u->abilityRadius + f->fx.castRadius;
	int power         = f->abilityPower;
	int element       = u->element;
	int target        = f->target;
	int inRange       = target != NONE && hexDistance(f->hex, c->fighters[target].hex) <= u->range;
	int casterHex     = f->hex;
	unsigned char hit[MAX_FIGHTERS];
	for (int j = 0; j < MAX_FIGHTERS; j++) {
		hit[j] = 0;
	}

	switch (kind) {
	case ABIL_STRIKE:
	case ABIL_BREATH:
	case ABIL_BLAST:
	case ABIL_STUN:
	case ABIL_HEAL:
	case ABIL_SHIELD:
	case ABIL_BURN:
		if (!inRange) {
			return 0;
		}
		break;
	case ABIL_SLAM: {
		int any = 0;
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (e->alive && e->side != f->side && hexDistance(casterHex, e->hex) <= radius) {
				any = 1;
				break;
			}
		}
		if (!any) {
			return 0;
		}
		break;
	}
	case ABIL_LEAP: {
		int landing = NONE;
		int enemy   = leapPlan(c, i, radius, &landing);
		if (enemy == NONE) {
			return 0;
		}
		f->mana   = 0;
		f->hex    = (signed char)landing;
		f->moveCd = 0;
		f->target = (signed char)enemy;
		emit(c, EV_CAST, element, i, enemy, casterHex, landing, kind);
		castHit(c, i, enemy, power, element);
		return 1;
	}
	default:
		return 0;
	}

	f->mana = 0;

	switch (kind) {
	case ABIL_STRIKE:
		emit(c, EV_CAST, element, i, target, casterHex, c->fighters[target].hex, kind);
		hit[target] = 1;
		castHit(c, i, target, power, element);
		bounceCast(c, i, kind, power, element, radius, hit, c->fighters[target].hex);
		break;

	case ABIL_SLAM:
		emit(c, EV_CAST, element, i, NONE, casterHex, casterHex, kind);
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (e->alive && e->side != f->side && hexDistance(casterHex, e->hex) <= radius) {
				hit[j] = 1;
				castHit(c, i, j, power, element);
			}
		}
		bounceCast(c, i, kind, power, element, radius, hit, casterHex);
		break;

	case ABIL_BREATH: {
		unsigned char line[HEXES];
		int lastHex = casterHex;
		breathLine(casterHex, c->fighters[target].hex, u->abilityRadius, f->fx.castRadius, line, &lastHex);
		emit(c, EV_CAST, element, i, target, casterHex, lastHex, kind);
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (e->alive && e->side != f->side && line[e->hex]) {
				castHit(c, i, j, power, element);
			}
		}
		break;
	}

	case ABIL_BLAST: {
		int center = c->fighters[target].hex;
		emit(c, EV_CAST, element, i, target, casterHex, center, kind);
		for (int j = 0; j < c->fighterCount; j++) {
			const Fighter* e = &c->fighters[j];
			if (e->alive && e->side != f->side && hexDistance(center, e->hex) <= radius) {
				hit[j] = 1;
				castHit(c, i, j, power, element);
			}
		}
		bounceCast(c, i, kind, power, element, radius, hit, center);
		break;
	}

	case ABIL_STUN: {
		Fighter* t = &c->fighters[target];
		emit(c, EV_CAST, element, i, target, casterHex, t->hex, kind);
		castHit(c, i, target, power, element);
		if (t->alive) {
			int ticks = u->abilityTicks;
			if (ticks > t->stunTicks) {
				t->stunTicks = (short)ticks;
			}
			emit(c, EV_STUN, element, i, target, casterHex, t->hex, ticks);
		}
		break;
	}

	case ABIL_HEAL:
		emit(c, EV_CAST, element, i, NONE, casterHex, casterHex, kind);
		healFighter(c, i, i, power);
		break;

	case ABIL_SHIELD: {
		int ticks = u->abilityTicks > 0 ? u->abilityTicks : 1;
		emit(c, EV_CAST, element, i, NONE, casterHex, casterHex, kind);
		for (int j = 0; j < c->fighterCount; j++) {
			Fighter* a = &c->fighters[j];
			if (!a->alive || a->side != f->side || hexDistance(casterHex, a->hex) > radius) {
				continue;
			}
			if (power > a->shield) {
				a->shield = power;
			}
			if (ticks > a->shieldTicks) {
				a->shieldTicks = (short)ticks;
			}
			emit(c, EV_HEAL, element, i, j, casterHex, a->hex, power);
		}
		break;
	}

	case ABIL_BURN: {
		Fighter* t = &c->fighters[target];
		int ticks  = u->abilityTicks > 0 ? u->abilityTicks : 1;
		int perTick = power / ticks;
		if (perTick < 1 && power > 0) {
			perTick = 1;
		}
		emit(c, EV_CAST, element, i, target, casterHex, t->hex, kind);
		// A weaker burn never replaces a stronger one that is still running.
		if (perTick * ticks >= t->burnPerTick * t->burnTicks) {
			t->burnTicks   = (short)ticks;
			t->burnPerTick = perTick;
		}
		break;
	}

	default:
		break;
	}
	return 1;
}

// Moves one hex toward the target, or toward the nearest other enemy when the
// target can't be reached.
void moveFighter(Combat* c, int i)
{
	Fighter* f        = &c->fighters[i];
	const UnitType* u = unitOf(c, f);

	unsigned char blocked[HEXES];
	for (int h = 0; h < HEXES; h++) {
		blocked[h] = 0;
	}
	for (int j = 0; j < c->fighterCount; j++) {
		if (j != i && c->fighters[j].alive) {
			blocked[c->fighters[j].hex] = 1;
		}
	}

	unsigned char tried[MAX_FIGHTERS];
	for (int j = 0; j < MAX_FIGHTERS; j++) {
		tried[j] = 0;
	}

	int target = f->target;
	int step   = NONE;
	while (target != NONE) {
		step = hexStepToward(f->hex, c->fighters[target].hex, u->range, blocked);
		if (step != NONE) {
			break;
		}
		tried[target] = 1;
		target        = nearestEnemy(c, i, tried);
	}
	if (step == NONE || step == f->hex) {
		return;
	}

	f->target      = (signed char)target;
	int from       = f->hex;
	f->hex         = (signed char)step;
	int moveTicks  = f->moveTicks > 0 ? slowedTicks(f, f->moveTicks) : 0;
	f->moveCd      = (short)moveTicks;
	emit(c, EV_MOVE, ELEM_NONE, i, NONE, from, step, moveTicks);
}

// Pushes enemy j one hex away from fighter `from`, onto the free neighbour that ends up
// farthest from it (first in order on ties); nothing happens when no hex is farther. The
// victim loses PUSH_STAGGER ticks.
void pushBack(Combat* c, int from, int j)
{
	Fighter* v = &c->fighters[j];
	int away   = c->fighters[from].hex;
	int nb[6];
	int n        = hexNeighbors(v->hex, nb);
	int best     = NONE;
	int bestDist = hexDistance(away, v->hex);
	for (int k = 0; k < n; k++) {
		if (!hexIsFree(c, nb[k], NONE)) {
			continue;
		}
		int d = hexDistance(away, nb[k]);
		if (d > bestDist) {
			best     = nb[k];
			bestDist = d;
		}
	}
	if (best == NONE) {
		return;
	}
	int old = v->hex;
	v->hex  = (signed char)best;
	if (v->moveCd < PUSH_STAGGER) {
		v->moveCd = PUSH_STAGGER;
	}
	emit(c, EV_MOVE, ELEM_NONE, j, NONE, old, best, PUSH_STAGGER);
}

// Stomp: the neighbours of the struck hex take stompPct of the attack, then everything
// still standing there, the target included, is pushed back (index order).
void stomp(Combat* c, int i, int target, int targetHex)
{
	const Fighter* f = &c->fighters[i];
	if (!f->alive) {
		return;
	}
	int element = unitOf(c, f)->element;
	int dmg     = f->attack * f->fx.stompPct / 100;
	if (dmg < 1) {
		dmg = 1;
	}
	unsigned char hit[MAX_FIGHTERS];
	for (int j = 0; j < MAX_FIGHTERS; j++) {
		hit[j] = 0;
	}
	int nb[6];
	int n = hexNeighbors(targetHex, nb);
	emit(c, EV_PROC, element, i, target, f->hex, targetHex, PROC_STOMP);
	for (int j = 0; j < c->fighterCount; j++) {
		const Fighter* e = &c->fighters[j];
		if (!e->alive || e->side == f->side) {
			continue;
		}
		for (int k = 0; k < n; k++) {
			if (e->hex == nb[k]) {
				hit[j] = 1;
				dealDamage(c, i, j, dmg, element, 0);
				break;
			}
		}
	}
	if (f->fx.stompPush) {
		hit[target] = 1;
		for (int j = 0; j < c->fighterCount; j++) {
			if (hit[j] && c->fighters[j].alive && f->alive) {
				pushBack(c, i, j);
			}
		}
	}
}

void actFighter(Combat* c, int i)
{
	Fighter* f        = &c->fighters[i];
	const UnitType* u = unitOf(c, f);

	if (f->attackCd > 0) {
		f->attackCd--;
	}
	if (f->fx.slowTicks > 0) {
		f->fx.slowTicks--;
		if (f->fx.slowTicks == 0) {
			f->fx.slowPct = 0;
		}
	}

	// 1. Burn
	if (f->burnTicks > 0) {
		f->burnTicks--;
		dealDamage(c, NONE, i, f->burnPerTick, ELEM_FIRE, 1);
		if (f->burnTicks == 0) {
			f->burnPerTick = 0;
		}
		if (!f->alive) {
			return;
		}
	}

	// 2. Shield expiry
	if (f->shieldTicks > 0) {
		f->shieldTicks--;
		if (f->shieldTicks == 0) {
			f->shield = 0;
		}
	}

	// 3. Stunned
	if (f->stunTicks > 0) {
		f->stunTicks--;
		return;
	}

	// 4. Moving
	if (f->moveCd > 0) {
		f->moveCd--;
		if (f->moveCd > 0) {
			return;
		}
	}

	// 5. Target
	int t = f->target;
	if (t < 0 || t >= c->fighterCount || !c->fighters[t].alive || c->fighters[t].side == f->side
	    || hexDistance(f->hex, c->fighters[t].hex) > u->range) {
		t         = nearestEnemy(c, i, 0);
		f->target = (signed char)t;
	}
	if (t == NONE) {
		return;
	}

	// 6. Cast
	if (f->manaMax > 0 && f->mana >= f->manaMax && u->ability != ABIL_NONE) {
		if (tryCast(c, i)) {
			return;
		}
	}

	// 7. Attack, or wait for the cooldown while in range
	if (hexDistance(f->hex, c->fighters[t].hex) <= u->range) {
		if (f->attackCd == 0) {
			int damage    = f->attack;
			int targetHex = c->fighters[t].hex;
			if (f->fx.firstHitPct > 0) {
				damage += damage * f->fx.firstHitPct / 100;
				f->fx.firstHitPct = 0;
				emit(c, EV_PROC, u->element, i, t, f->hex, targetHex, PROC_AMBUSH);
			}
			emit(c, EV_ATTACK, u->element, i, t, f->hex, targetHex, 0);
			dealDamage(c, i, t, damage, u->element, 0);
			if (f->fx.stompPct > 0) {
				stomp(c, i, t, targetHex);
			}
			f->attackCd = f->attackTicks > 0 ? (short)slowedTicks(f, f->attackTicks) : 0;
			addMana(f, ATTACK_MANA);
		}
		return;
	}

	// 8. Move
	moveFighter(c, i);
}

} // namespace

void combatInit(Combat* c, const Data* data, unsigned int seed)
{
	// Zero everything, padding included, so two runs compare byte for byte.
	unsigned char* bytes = (unsigned char*)c;
	for (unsigned int i = 0; i < sizeof(Combat); i++) {
		bytes[i] = 0;
	}
	c->data         = data;
	c->fighterCount = 0;
	c->tick         = 0;
	c->winner       = NONE;
	c->eventCount   = 0;
	c->chainDepth   = 0;
	rngSeed(&c->rng, seed);
}

int combatAdd(Combat* c, int side, int type, int stars, int hex)
{
	if (side < 0 || side > 1 || type < 0 || type >= c->data->unitCount || stars < 1 || stars > MAX_STARS
	    || hex < 0 || hex >= HEXES) {
		return NONE;
	}
	if (c->fighterCount >= MAX_FIGHTERS || !hexIsFree(c, hex, NONE)) {
		return NONE;
	}

	const UnitType* u = &c->data->units[type];
	int index         = c->fighterCount++;
	Fighter* f        = &c->fighters[index];

	f->type         = (signed char)type;
	f->stars        = (unsigned char)stars;
	f->side         = (unsigned char)side;
	f->alive        = 1;
	f->hex          = (signed char)hex;
	f->target       = NONE;
	f->hp           = u->hp[stars - 1];
	f->maxHp        = u->hp[stars - 1];
	f->attack       = u->attack[stars - 1];
	f->shield       = 0;
	f->abilityPower = u->abilityPower[stars - 1];
	f->armor        = u->armor;
	f->attackTicks  = u->attackTicks;
	f->moveTicks    = u->moveTicks;
	f->manaMax      = u->manaMax;
	f->mana         = u->manaStart;
	f->attackCd     = 0;
	f->moveCd       = 0;
	f->stunTicks    = 0;
	f->shieldTicks  = 0;
	f->burnTicks    = 0;
	f->burnPerTick  = 0;
	for (int e = 0; e < ELEM_COUNT; e++) {
		f->resist[e] = 0;
	}
	f->lifestealPct = 0;
	f->damageDealt  = 0;
	f->damageTaken  = 0;
	unsigned char* fx = (unsigned char*)&f->fx;
	for (unsigned int k = 0; k < sizeof(FamilyFx); k++) {
		fx[k] = 0;
	}
	return index;
}

void combatStep(Combat* c)
{
	c->eventCount = 0;
	c->chainDepth = 0;
	if (c->winner != NONE) {
		return;
	}

	// Fighters killed earlier in the tick don't act; indices are fixed.
	for (int i = 0; i < c->fighterCount; i++) {
		if (c->fighters[i].alive) {
			actFighter(c, i);
		}
	}

	int left0 = combatSurvivors(c, 0, 0);
	int left1 = combatSurvivors(c, 1, 0);
	int winner = NONE;
	if (left0 == 0 && left1 == 0) {
		winner = 2;
	} else if (left0 == 0) {
		winner = 1;
	} else if (left1 == 0) {
		winner = 0;
	} else if (c->tick + 1 >= COMBAT_TICK_LIMIT) {
		winner = 2;
	}
	if (winner != NONE) {
		c->winner = winner;
		emit(c, EV_END, ELEM_NONE, NONE, NONE, NONE, NONE, winner);
	}
	c->tick++;
}

int combatRun(Combat* c)
{
	while (c->winner == NONE) {
		combatStep(c);
	}
	return c->winner;
}

int combatSurvivors(const Combat* c, int side, int* starSum)
{
	int count = 0;
	int stars = 0;
	for (int i = 0; i < c->fighterCount; i++) {
		const Fighter* f = &c->fighters[i];
		if (f->alive && f->side == side) {
			count++;
			stars += f->stars;
		}
	}
	if (starSum) {
		*starSum = stars;
	}
	return count;
}

} // namespace ab
