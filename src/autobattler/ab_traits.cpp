#include "autobattler/ab_core.h"

namespace ab {

namespace {

// Percent of a base value. Negative percents are handled without dividing a
// negative number.
int pctOf(int base, int pct)
{
	if (pct < 0) {
		return -((base * -pct) / 100);
	}
	return (base * pct) / 100;
}

// True when the unit type carries the trait.
bool hasTrait(const UnitType& u, int trait)
{
	for (int i = 0; i < MAX_UNIT_TRAITS; i++) {
		if (u.traits[i] == trait) {
			return true;
		}
	}
	return false;
}

int fighterTotal(const Combat* c)
{
	int n = c->fighterCount;
	if (n < 0) {
		return 0;
	}
	return n > MAX_FIGHTERS ? MAX_FIGHTERS : n;
}

int maxInt(int a, int b) { return a > b ? a : b; }

// Copies the tier's family mechanic into the fighter. `count` is the number of distinct
// types of the trait on the side; swarm adds to the attack percent.
void applyEffect(Fighter& f, const TraitDef& trait, int tier, int count, int* attackPct)
{
	const short* p = trait.params[tier];
	FamilyFx& fx   = f.fx;
	switch (trait.effect) {
	case EFFECT_DEVOUR:
		fx.devourHealPct = p[0];
		fx.devourAtkPct  = p[1];
		fx.devourCap     = p[2];
		break;
	case EFFECT_RAGE:
		fx.rageBelowPct   = p[0];
		fx.rageHastePct   = p[1];
		fx.rageResistPct  = p[2];
		break;
	case EFFECT_VOLATILE:
		fx.volatilePct    = p[0];
		fx.volatileRadius = p[1];
		break;
	case EFFECT_BREATH:
		fx.castRadius      = p[0];
		fx.castBurnPct     = p[1];
		fx.castSlowPct     = p[2];
		fx.castStatusTicks = p[3];
		break;
	case EFFECT_BOUNCE:
		fx.bounces   = p[0];
		fx.bouncePct = p[1];
		break;
	case EFFECT_SWARM:
		*attackPct += p[2];
		if (count > 1) {
			*attackPct += p[0] * (count - 1);
		}
		fx.firstHitPct = (short)maxInt(fx.firstHitPct, p[1]);
		break;
	case EFFECT_SHELL:
		fx.shellHits = p[0];
		break;
	case EFFECT_STOMP:
		fx.stompPct  = p[0];
		fx.stompPush = p[1];
		break;
	case EFFECT_AMBUSH:
		fx.executePct  = p[0];
		fx.firstHitPct = (short)maxInt(fx.firstHitPct, p[1]);
		break;
	case EFFECT_PINCH:
		fx.pinchArmor = p[0];
		fx.pinchCap   = p[1];
		break;
	default: // EFFECT_HOARD is the run layer's
		break;
	}
}

bool validType(const Data* data, int type) { return type >= 0 && type < data->unitCount && type < MAX_UNIT_TYPES; }

} // namespace

int traitCounts(const Combat* c, int side, unsigned char counts[MAX_TRAITS])
{
	for (int i = 0; i < MAX_TRAITS; i++) {
		counts[i] = 0;
	}

	const Data* data = c->data;
	unsigned char seen[MAX_UNIT_TYPES];
	for (int i = 0; i < MAX_UNIT_TYPES; i++) {
		seen[i] = 0;
	}

	int total = fighterTotal(c);
	for (int i = 0; i < total; i++) {
		const Fighter& f = c->fighters[i];
		if (f.side != side || !validType(data, f.type) || seen[f.type]) {
			continue;
		}
		seen[f.type] = 1;

		const UnitType& u = data->units[f.type];
		for (int t = 0; t < MAX_UNIT_TRAITS; t++) {
			int id = u.traits[t];
			if (id >= MAX_TRAITS || id >= data->traitCount) { // also skips TRAIT_NONE
				continue;
			}
			bool repeated = false;
			for (int p = 0; p < t; p++) {
				if (u.traits[p] == id) {
					repeated = true;
				}
			}
			if (!repeated) {
				counts[id]++;
			}
		}
	}

	int active = 0;
	for (int i = 0; i < MAX_TRAITS; i++) {
		if (counts[i] > 0) {
			active++;
		}
	}
	return active;
}

int traitTier(const TraitDef* trait, int count)
{
	int tier = NONE;
	int tiers = trait->tierCount;
	if (tiers > MAX_TRAIT_TIERS) {
		tiers = MAX_TRAIT_TIERS;
	}
	for (int i = 0; i < tiers; i++) {
		if (count >= trait->thresholds[i]) {
			tier = i;
		}
	}
	return tier;
}

void combatApplyTraits(Combat* c)
{
	const Data* data = c->data;
	int total        = fighterTotal(c);

	// Percent bonuses add up per fighter and are applied to the base stat once.
	int hpPct[MAX_FIGHTERS];
	int attackPct[MAX_FIGHTERS];
	int abilityPct[MAX_FIGHTERS];
	int hastePct[MAX_FIGHTERS];
	for (int i = 0; i < MAX_FIGHTERS; i++) {
		hpPct[i]      = 0;
		attackPct[i]  = 0;
		abilityPct[i] = 0;
		hastePct[i]   = 0;
	}

	for (int side = 0; side < 2; side++) {
		unsigned char counts[MAX_TRAITS];
		traitCounts(c, side, counts);

		for (int t = 0; t < MAX_TRAITS && t < data->traitCount; t++) {
			if (counts[t] == 0) {
				continue;
			}
			const TraitDef& trait = data->traits[t];
			int tier              = traitTier(&trait, counts[t]);
			if (tier == NONE) {
				continue;
			}
			int value = trait.values[tier];

			for (int i = 0; i < total; i++) {
				Fighter& f = c->fighters[i];
				if (f.side != side || !validType(data, f.type)) {
					continue;
				}
				if (!trait.teamWide && !hasTrait(data->units[f.type], t)) {
					continue;
				}

				switch (trait.bonus) {
				case BONUS_HP_PCT:
					hpPct[i] += value;
					break;
				case BONUS_ATTACK_PCT:
					attackPct[i] += value;
					break;
				case BONUS_ARMOR:
					f.armor = (short)(f.armor + value);
					break;
				case BONUS_HASTE_PCT:
					hastePct[i] += value;
					break;
				case BONUS_MANA_START:
					f.mana = (short)(f.mana + value);
					if (f.mana > f.manaMax) {
						f.mana = f.manaMax;
					}
					if (f.mana < 0) {
						f.mana = 0;
					}
					break;
				case BONUS_ABILITY_PCT:
					abilityPct[i] += value;
					break;
				case BONUS_RESIST_ELEM:
					if (trait.element > ELEM_NONE && trait.element < ELEM_COUNT) {
						int r = f.resist[trait.element] + value;
						if (r > 80) {
							r = 80;
						}
						if (r < 0) {
							r = 0;
						}
						f.resist[trait.element] = (short)r;
					}
					break;
				case BONUS_LIFESTEAL_PCT:
					f.lifestealPct = (short)(f.lifestealPct + value);
					break;
				default:
					break;
				}
				if (trait.effect != EFFECT_NONE) {
					applyEffect(f, trait, tier, counts[t], &attackPct[i]);
				}
			}
		}
	}

	for (int i = 0; i < total; i++) {
		Fighter& f = c->fighters[i];
		if (hpPct[i] != 0) {
			int delta = pctOf(f.maxHp, hpPct[i]);
			f.maxHp += delta;
			f.hp += delta;
			if (f.maxHp < 1) {
				f.maxHp = 1;
			}
			if (f.hp < 1) {
				f.hp = 1;
			}
		}
		if (attackPct[i] != 0) {
			f.attack += pctOf(f.attack, attackPct[i]);
			if (f.attack < 0) {
				f.attack = 0;
			}
		}
		if (abilityPct[i] != 0) {
			f.abilityPower += pctOf(f.abilityPower, abilityPct[i]);
			if (f.abilityPower < 0) {
				f.abilityPower = 0;
			}
		}
		if (hastePct[i] > 0) {
			int haste = hastePct[i] > 95 ? 95 : hastePct[i];
			int base  = f.attackTicks;
			int ticks = (base * (100 - haste)) / 100;
			int minTicks = base < 5 ? base : 5;
			f.attackTicks = (short)(ticks < minTicks ? minTicks : ticks);
		}
	}
}

} // namespace ab
