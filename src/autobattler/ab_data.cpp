#include "autobattler/ab_core.h"

// The shipped roster and trait tables (docs/autobattler/PLAN.md section 4).
// Each unit is one family plus one role. Stats are for 1 star. HP steps up about
// x1.42 per cost and attack about x1.38, so a 3 star 1-cost matches a 1 star 4-cost.
// Stars scale HP by x1.72 and x3.12, attack by x1.50 and x2.30 and ability power by
// x1.50 and x2.20. Rebalanced with tests/autobattler/sim (docs/autobattler/PLAN.md).

namespace ab {

namespace {

// Indices into kTraits: 11 families, then 5 roles.
enum {
	T_GRUBDOG,
	T_BULBEAR,
	T_DWEEVIL,
	T_BLOWHOG,
	T_AMPHITUBER,
	T_MANDIBLARD,
	T_BEETLE,
	T_ARACHNORB,
	T_SNAGRET,
	T_CRUSTACEAN,
	T_BREADBUG,
	T_CHOMPER,
	T_BRUISER,
	T_SPITTER,
	T_BOMBER,
	T_GUARDIAN,
	T_COUNT,
};

// name, element (resist traits only), bonus, teamWide, tierCount, thresholds, values,
// effect, params[tier][4]. Families have a mechanic (effect, params as listed at EffectKind)
// and no stat bonus; roles have a stat bonus and no effect.
#define NO_PARAMS { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } }
const TraitDef kTraits[T_COUNT] = {
	// Families
	{ "Grub-dog", ELEM_NONE, BONUS_NONE, 0, 3, { 2, 4, 6, 0 }, { 0, 0, 0, 0 }, EFFECT_DEVOUR,
	  { { 12, 6, 5, 0 }, { 18, 9, 8, 0 }, { 26, 13, 10, 0 }, { 0, 0, 0, 0 } } },
	{ "Bulbear", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_RAGE,
	  { { 50, 25, 16, 0 }, { 50, 40, 30, 0 }, { 50, 55, 42, 0 }, { 0, 0, 0, 0 } } },
	{ "Dweevil", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_VOLATILE,
	  { { 120, 1, 0, 0 }, { 200, 1, 0, 0 }, { 320, 2, 0, 0 }, { 0, 0, 0, 0 } } },
	{ "Blowhog", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_BREATH,
	  { { 1, 30, 15, 60 }, { 1, 60, 25, 75 }, { 2, 90, 35, 90 }, { 0, 0, 0, 0 } } },
	{ "Amphituber", ELEM_NONE, BONUS_NONE, 0, 2, { 1, 2, 0, 0 }, { 0, 0, 0, 0 }, EFFECT_BOUNCE,
	  { { 1, 60, 0, 0 }, { 2, 70, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } } },
	{ "Mandiblard", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_SWARM,
	  { { 20, 0, 6, 0 }, { 26, 0, 6, 0 }, { 32, 60, 6, 0 }, { 0, 0, 0, 0 } } },
	{ "Beetle", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_SHELL,
	  { { 1, 0, 0, 0 }, { 2, 0, 0, 0 }, { 3, 0, 0, 0 }, { 0, 0, 0, 0 } } },
	{ "Arachnorb", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_STOMP,
	  { { 20, 0, 0, 0 }, { 32, 1, 0, 0 }, { 45, 1, 0, 0 }, { 0, 0, 0, 0 } } },
	{ "Snagret", ELEM_NONE, BONUS_NONE, 0, 2, { 1, 2, 0, 0 }, { 0, 0, 0, 0 }, EFFECT_AMBUSH,
	  { { 10, 40, 0, 0 }, { 16, 80, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } } },
	{ "Crustacean", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_PINCH,
	  { { 2, 8, 0, 0 }, { 3, 15, 0, 0 }, { 4, 22, 0, 0 }, { 0, 0, 0, 0 } } },
	{ "Breadbug", ELEM_NONE, BONUS_NONE, 0, 3, { 1, 2, 3, 0 }, { 0, 0, 0, 0 }, EFFECT_HOARD,
	  { { 1, 1, 0, 0 }, { 2, 2, 0, 0 }, { 2, 3, 0, 0 }, { 0, 0, 0, 0 } } },
	// Roles
	{ "Chomper", ELEM_NONE, BONUS_ATTACK_PCT, 0, 3, { 2, 4, 6, 0 }, { 12, 28, 50, 0 }, EFFECT_NONE, NO_PARAMS },
	{ "Bruiser", ELEM_NONE, BONUS_HP_PCT, 0, 3, { 2, 4, 6, 0 }, { 15, 35, 60, 0 }, EFFECT_NONE, NO_PARAMS },
	{ "Spitter", ELEM_NONE, BONUS_HASTE_PCT, 0, 3, { 1, 2, 4, 0 }, { 6, 14, 28, 0 }, EFFECT_NONE, NO_PARAMS },
	{ "Bomber", ELEM_NONE, BONUS_ABILITY_PCT, 0, 3, { 1, 2, 4, 0 }, { 10, 25, 50, 0 }, EFFECT_NONE, NO_PARAMS },
	{ "Guardian", ELEM_NONE, BONUS_ARMOR, 1, 3, { 2, 3, 4, 0 }, { 10, 20, 32, 0 }, EFFECT_NONE, NO_PARAMS },
};
#undef NO_PARAMS

// name, enemyId (EEnemyTypeID, enum name in the comment), cost, range, element,
// traits, hp[3], attack[3], armor, attackTicks, moveTicks, manaMax, manaStart,
// ability, abilityRadius, abilityTicks, abilityPower[3]
const UnitType kUnits[] = {
	{ "Dwarf Red Bulborb", 1, 1, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 698, 1199, 2178 }, { 75, 111, 170 },
	  10, 28, 10, 70, 20, ABIL_LEAP, 3, 0, { 200, 300, 445 } }, // EnemyID_Kochappy
	{ "Dwarf Orange Bulborb", 44, 1, 1, ELEM_NONE, { T_GRUBDOG, T_GUARDIAN, T_BULBEAR },
	  { 770, 1331, 2414 }, { 58, 88, 135 },
	  20, 40, 11, 70, 10, ABIL_HEAL, 0, 0, { 175, 260, 385 } }, // EnemyID_BlueKochappy
	{ "Snow Bulborb", 45, 3, 1, ELEM_WATER, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 1380, 2370, 4301 }, { 142, 212, 326 },
	  10, 30, 11, 80, 20, ABIL_STUN, 0, 45, { 250, 375, 545 } }, // EnemyID_YellowKochappy
	{ "Dwarf Bulbear", 76, 1, 1, ELEM_NONE, { T_BULBEAR, T_BRUISER, TRAIT_NONE },
	  { 775, 1330, 2410 }, { 55, 82, 126 },
	  30, 38, 11, 60, 10, ABIL_STRIKE, 0, 0, { 190, 285, 415 } }, // EnemyID_KumaKochappy
	{ "Female Sheargrub", 12, 1, 1, ELEM_NONE, { T_MANDIBLARD, T_GUARDIAN, TRAIT_NONE },
	  { 670, 1160, 2105 }, { 53, 80, 123 },
	  20, 42, 10, 75, 20, ABIL_SHIELD, 1, 90, { 155, 230, 340 } }, // EnemyID_UjiA
	{ "Shearwig", 14, 3, 1, ELEM_NONE, { T_MANDIBLARD, T_CHOMPER, T_BREADBUG },
	  { 1200, 2070, 3750 }, { 134, 201, 307 },
	  10, 26, 10, 65, 25, ABIL_LEAP, 4, 0, { 380, 570, 835 } }, // EnemyID_Tobi
	{ "Anode Beetle", 28, 1, 2, ELEM_ELECTRIC, { T_BEETLE, T_SPITTER, TRAIT_NONE },
	  { 590, 1010, 1830 }, { 65, 98, 150 },
	  5, 38, 12, 85, 30, ABIL_STUN, 0, 40, { 130, 195, 285 } }, // EnemyID_ElecBug
	{ "Breadbug", 38, 2, 1, ELEM_NONE, { T_BREADBUG, T_GUARDIAN, TRAIT_NONE },
	  { 1070, 1835, 3335 }, { 84, 126, 193 },
	  20, 40, 10, 80, 20, ABIL_SHIELD, 1, 120, { 265, 398, 583 } }, // EnemyID_PanModoki
	{ "Red Bulborb", 2, 2, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 968, 1672, 3031 }, { 105, 157, 241 },
	  13, 30, 12, 70, 20, ABIL_STRIKE, 0, 0, { 340, 510, 750 } }, // EnemyID_Chappy
	{ "Male Sheargrub", 13, 4, 1, ELEM_NONE, { T_MANDIBLARD, T_BRUISER, TRAIT_NONE },
	  { 2080, 3575, 6485 }, { 143, 214, 328 },
	  33, 40, 11, 90, 20, ABIL_SLAM, 1, 0, { 365, 545, 800 } }, // EnemyID_UjiB
	{ "Yellow Wollywog", 17, 3, 1, ELEM_NONE, { T_AMPHITUBER, T_BOMBER, TRAIT_NONE },
	  { 1225, 2110, 3830 }, { 108, 162, 248 },
	  13, 44, 13, 90, 25, ABIL_SLAM, 1, 0, { 320, 480, 705 } }, // EnemyID_Frog
	{ "Wollywog", 18, 4, 1, ELEM_NONE, { T_AMPHITUBER, T_BRUISER, TRAIT_NONE },
	  { 2250, 3875, 7025 }, { 143, 214, 328 },
	  33, 44, 14, 100, 30, ABIL_SLAM, 2, 0, { 350, 525, 770 } }, // EnemyID_MaroFrog
	{ "Fiery Dweevil", 59, 2, 2, ELEM_FIRE, { T_DWEEVIL, T_BOMBER, TRAIT_NONE },
	  { 880, 1520, 2755 }, { 78, 117, 180 },
	  13, 44, 13, 90, 25, ABIL_BREATH, 2, 0, { 245, 365, 540 } }, // EnemyID_FireOtakara
	{ "Caustic Dweevil", 60, 2, 2, ELEM_WATER, { T_DWEEVIL, T_SPITTER, TRAIT_NONE },
	  { 730, 1260, 2290 }, { 85, 127, 195 },
	  8, 38, 13, 85, 20, ABIL_BLAST, 1, 0, { 255, 380, 555 } }, // EnemyID_WaterOtakara
	{ "Anode Dweevil", 62, 3, 1, ELEM_ELECTRIC, { T_DWEEVIL, T_SPITTER, TRAIT_NONE },
	  { 1150, 1980, 3595 }, { 121, 181, 278 },
	  13, 32, 12, 80, 20, ABIL_STUN, 0, 50, { 260, 390, 575 } }, // EnemyID_ElecOtakara
	{ "Hermit Crawmad", 63, 1, 1, ELEM_NONE, { T_CRUSTACEAN, T_BRUISER, TRAIT_NONE },
	  { 715, 1230, 2230 }, { 55, 83, 128 },
	  23, 42, 13, 80, 20, ABIL_SHIELD, 1, 100, { 190, 285, 420 } }, // EnemyID_Jigumo
	{ "Orange Bulborb", 42, 4, 1, ELEM_NONE, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 2332, 4004, 7266 }, { 163, 245, 375 },
	  36, 40, 12, 85, 20, ABIL_STUN, 0, 55, { 255, 385, 560 } }, // EnemyID_BlueChappy
	{ "Hairy Bulborb", 43, 4, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 1914, 3295, 5973 }, { 206, 309, 474 },
	  16, 28, 11, 70, 25, ABIL_LEAP, 4, 0, { 435, 650, 955 } }, // EnemyID_YellowChappy
	{ "Fiery Blowhog", 24, 2, 3, ELEM_FIRE, { T_BLOWHOG, T_SPITTER, T_BREADBUG },
	  { 800, 1375, 2490 }, { 96, 144, 220 },
	  11, 40, 14, 95, 25, ABIL_BREATH, 3, 0, { 250, 375, 550 } }, // EnemyID_Tank
	{ "Watery Blowhog", 25, 3, 3, ELEM_WATER, { T_BLOWHOG, T_GUARDIAN, TRAIT_NONE },
	  { 1495, 2570, 4660 }, { 118, 177, 272 },
	  26, 42, 14, 90, 20, ABIL_SHIELD, 2, 110, { 320, 480, 705 } }, // EnemyID_Wtank
	{ "Munge Dweevil", 61, 4, 2, ELEM_POISON, { T_DWEEVIL, T_BOMBER, TRAIT_NONE },
	  { 1565, 2695, 4885 }, { 138, 207, 318 },
	  16, 44, 13, 90, 25, ABIL_BURN, 0, 90, { 485, 725, 1065 } }, // EnemyID_GasOtakara
	{ "Armored Cannon Beetle Larva", 75, 4, 1, ELEM_NONE, { T_BEETLE, T_GUARDIAN, T_CRUSTACEAN },
	  { 2200, 3785, 6870 }, { 141, 211, 323 },
	  36, 44, 15, 75, 10, ABIL_SHIELD, 0, 120, { 465, 700, 1025 } }, // EnemyID_Kabuto
	{ "Antenna Beetle", 41, 2, 2, ELEM_ELECTRIC, { T_BEETLE, T_GUARDIAN, T_CRUSTACEAN },
	  { 984, 1699, 3082 }, { 84, 126, 193 },
	  26, 40, 12, 90, 30, ABIL_SHIELD, 2, 120, { 225, 335, 495 } }, // EnemyID_Fuefuki
	{ "Spotty Bulbear", 35, 4, 1, ELEM_NONE, { T_BULBEAR, T_CHOMPER, TRAIT_NONE },
	  { 2200, 3785, 6870 }, { 144, 215, 330 },
	  39, 40, 13, 95, 20, ABIL_SLAM, 1, 0, { 375, 565, 825 } }, // EnemyID_KumaChappy
	{ "Gatling Groink", 78, 2, 4, ELEM_NONE, { T_ARACHNORB, T_SPITTER, TRAIT_NONE },
	  { 715, 1235, 2240 }, { 86, 129, 198 },
	  14, 34, 15, 100, 30, ABIL_BREATH, 4, 0, { 275, 410, 600 } }, // EnemyID_MiniHoudai
	{ "Decorated Cannon Beetle", 95, 5, 3, ELEM_NONE, { T_BEETLE, T_BOMBER, TRAIT_NONE },
	  { 2520, 4330, 7860 }, { 207, 311, 476 },
	  19, 44, 15, 100, 25, ABIL_BLAST, 2, 0, { 660, 990, 1450 } }, // EnemyID_Rkabuto
	{ "Withering Blowhog", 55, 5, 3, ELEM_POISON, { T_BLOWHOG, T_BOMBER, TRAIT_NONE },
	  { 2465, 4240, 7700 }, { 207, 311, 476 },
	  19, 44, 14, 95, 25, ABIL_BREATH, 3, 0, { 635, 950, 1395 } }, // EnemyID_Hanachirashi
	{ "Burrowing Snagret", 34, 2, 2, ELEM_NONE, { T_SNAGRET, T_CHOMPER, TRAIT_NONE },
	  { 880, 1510, 2740 }, { 97, 146, 223 },
	  19, 30, 12, 75, 25, ABIL_LEAP, 4, 0, { 305, 455, 670 } }, // EnemyID_SnakeCrow
	{ "Segmented Crawbster", 94, 5, 1, ELEM_NONE, { T_CRUSTACEAN, T_BOMBER, TRAIT_NONE },
	  { 3185, 5480, 9940 }, { 198, 297, 456 },
	  39, 44, 14, 100, 25, ABIL_SLAM, 2, 0, { 480, 720, 1060 } }, // EnemyID_DangoMushi
	{ "Emperor Bulblax", 53, 5, 1, ELEM_NONE, { T_BULBEAR, T_BRUISER, TRAIT_NONE },
	  { 3355, 5765, 10465 }, { 194, 291, 446 },
	  42, 44, 15, 100, 25, ABIL_SLAM, 2, 0, { 470, 705, 1030 } }, // EnemyID_KingChappy
	{ "Beady Long Legs", 56, 3, 1, ELEM_NONE, { T_ARACHNORB, T_BOMBER, TRAIT_NONE },
	  { 1140, 1960, 3550 }, { 92, 137, 211 },
	  22, 44, 15, 100, 30, ABIL_SLAM, 2, 0, { 285, 425, 620 } }, // EnemyID_Damagumo
	{ "Raging Long Legs", 69, 5, 1, ELEM_NONE, { T_ARACHNORB, T_CHOMPER, TRAIT_NONE },
	  { 2550, 4390, 7960 }, { 239, 359, 550 },
	  22, 30, 14, 90, 30, ABIL_STUN, 0, 60, { 490, 730, 1075 } }, // EnemyID_BigFoot
	{ "Man-at-Legs", 66, 3, 5, ELEM_FIRE, { T_ARACHNORB, T_SPITTER, TRAIT_NONE },
	  { 990, 1700, 3080 }, { 106, 159, 244 },
	  17, 36, 15, 105, 30, ABIL_BLAST, 2, 0, { 335, 505, 740 } }, // EnemyID_Houdai
	{ "Pileated Snagret", 70, 3, 2, ELEM_NONE, { T_SNAGRET, T_SPITTER, TRAIT_NONE },
	  { 1180, 2040, 3695 }, { 112, 168, 257 },
	  22, 30, 13, 75, 20, ABIL_STRIKE, 0, 0, { 440, 660, 970 } }, // EnemyID_SnakeWhole
};

const Data kData = {
	kUnits,
	(int)(sizeof(kUnits) / sizeof(kUnits[0])),
	kTraits,
	(int)(sizeof(kTraits) / sizeof(kTraits[0])),
};


// ---------------------------------------------------------------------------
// Roguelite run tables (docs/autobattler/ROGUELITE.md): relics, augments, enemy
// templates and the numbers the run is tuned with. Enemy units are named by
// enemyId so a retune of the roster can't break a template.
// ---------------------------------------------------------------------------

// Relics: bought in the shop or found. name, bonus, trait, element, value, econ,
// econValue, instantGold, instantXp, price, text
const PerkDef kRelics[] = {
	{ "Chomper Whetstone", BONUS_ATTACK_PCT, T_CHOMPER, ELEM_NONE, 14, ECON_NONE, 0, 0, 0, 16, "Chompers hit 14% harder" },
	{ "Bruiser Plating", BONUS_HP_PCT, T_BRUISER, ELEM_NONE, 14, ECON_NONE, 0, 0, 0, 16, "Bruisers have 14% more health" },
	{ "Bomber Fuse", BONUS_ABILITY_PCT, T_BOMBER, ELEM_NONE, 18, ECON_NONE, 0, 0, 0, 16, "Bombers' abilities are 18% stronger" },
	{ "Spitter Sights", BONUS_HASTE_PCT, T_SPITTER, ELEM_NONE, 10, ECON_NONE, 0, 0, 0, 16, "Spitters attack 10% faster" },
	{ "Guardian Bark", BONUS_ARMOR, T_GUARDIAN, ELEM_NONE, 14, ECON_NONE, 0, 0, 0, 16, "Guardians take less damage (+14 armor)" },
	{ "Charged Bulb", BONUS_MANA_START, TRAIT_NONE, ELEM_NONE, 20, ECON_NONE, 0, 0, 0, 19, "Every unit starts with 20 more mana" },
	{ "Iron Hide", BONUS_ARMOR, TRAIT_NONE, ELEM_NONE, 8, ECON_NONE, 0, 0, 0, 19, "Every unit has 8 more armor" },
	{ "Hardy Mushroom", BONUS_HP_PCT, TRAIT_NONE, ELEM_NONE, 8, ECON_NONE, 0, 0, 0, 21, "Every unit has 8% more health" },
	{ "Sharp Sprouts", BONUS_ATTACK_PCT, TRAIT_NONE, ELEM_NONE, 7, ECON_NONE, 0, 0, 0, 21, "Every unit hits 7% harder" },
	{ "Hungry Maw", BONUS_LIFESTEAL_PCT, TRAIT_NONE, ELEM_NONE, 6, ECON_NONE, 0, 0, 0, 19, "Every unit heals 6% of the damage it deals" },
	{ "Flameproof Cap", BONUS_RESIST_ELEM, TRAIT_NONE, ELEM_FIRE, 25, ECON_NONE, 0, 0, 0, 10, "Every unit takes 25% less fire damage" },
	{ "Lucky Coin", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_GOLD_PER_WIN, 1, 0, 0, 16, "+1 gold for every combat won" },
	{ "Haggler's Badge", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_REROLL_DISCOUNT, 1, 0, 0, 13, "Rerolls cost 1 gold" },
	{ "Piggy Bank", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_INTEREST_CAP, 3, 0, 0, 16, "Interest caps at 8 gold" },
	{ "Study Notes", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_XP_PER_COMBAT, 1, 0, 0, 18, "+1 XP after every combat" },
};

// Augments: the consolation pick after a lost combat.
const PerkDef kAugments[] = {
	{ "Adrenaline", BONUS_ATTACK_PCT, TRAIT_NONE, ELEM_NONE, 12, ECON_NONE, 0, 0, 0, 0, "Every unit hits 12% harder" },
	{ "Fortify", BONUS_HP_PCT, TRAIT_NONE, ELEM_NONE, 14, ECON_NONE, 0, 0, 0, 0, "Every unit has 14% more health" },
	{ "Quick Claws", BONUS_HASTE_PCT, TRAIT_NONE, ELEM_NONE, 10, ECON_NONE, 0, 0, 0, 0, "Every unit attacks 10% faster" },
	{ "Thick Skin", BONUS_ARMOR, TRAIT_NONE, ELEM_NONE, 14, ECON_NONE, 0, 0, 0, 0, "Every unit has 14 more armor" },
	{ "Second Wind", BONUS_ABILITY_PCT, TRAIT_NONE, ELEM_NONE, 20, ECON_NONE, 0, 0, 0, 0, "Every ability is 20% stronger" },
	{ "Fight Spirit", BONUS_MANA_START, TRAIT_NONE, ELEM_NONE, 25, ECON_NONE, 0, 0, 0, 0, "Every unit starts with 25 more mana" },
	{ "Bloodlust", BONUS_LIFESTEAL_PCT, TRAIT_NONE, ELEM_NONE, 8, ECON_NONE, 0, 0, 0, 0, "Every unit heals 8% of the damage it deals" },
	{ "War Chest", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_NONE, 0, 12, 0, 0, "+12 gold now" },
	{ "Crash Course", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_NONE, 0, 0, 12, 0, "+12 XP now" },
	{ "Steady Hands", BONUS_NONE, TRAIT_NONE, ELEM_NONE, 0, ECON_GOLD_PER_WIN, 3, 4, 0, 0, "+4 gold now, +3 gold for every combat won" },
};

// Enemy templates. Slots are in filling order: a small budget keeps the first
// slots. name, act, kind, theme, slotCount, slots, rule.
// slot: role, col, fixed, stars, count, candidates (enemyIds, any cost; the
// budget decides which of them can be afforded).
const EnemyTemplate kTemplates[] = {
	// ---- Act 1 ----
	{ "Grub-dog Rush", 0, COMBAT_NORMAL, T_GRUBDOG, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 1, 2, 44 } }, { SLOT_FRONT, 2, 0, 0, 2, { 1, 2 } }, { SLOT_MID, 4, 0, 0, 3, { 1, 44, 2 } },
	    { SLOT_FRONT, 4, 0, 0, 2, { 1, 2 } }, { SLOT_FRONT, 1, 0, 0, 2, { 1, 44 } }, { SLOT_MID, 2, 0, 0, 3, { 2, 45, 1 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 1, 44 } }, { SLOT_MID, 3, 0, 0, 3, { 45, 42, 43 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Bulbear Wall", 0, COMBAT_NORMAL, T_BULBEAR, 8,
	  { { SLOT_FRONT, 3, 0, 0, 2, { 76, 35 } }, { SLOT_FRONT, 2, 0, 0, 2, { 76, 63 } }, { SLOT_BACK, 3, 0, 0, 2, { 28, 78 } },
	    { SLOT_FRONT, 4, 0, 0, 3, { 76, 63, 44 } }, { SLOT_MID, 3, 0, 0, 3, { 34, 35, 45 } }, { SLOT_FRONT, 1, 0, 0, 2, { 76, 63 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 76, 63 } }, { SLOT_MID, 5, 0, 0, 2, { 28, 41 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Sheargrub Swarm", 0, COMBAT_NORMAL, T_MANDIBLARD, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 12, 14, 13 } }, { SLOT_FRONT, 2, 0, 0, 2, { 12, 14 } }, { SLOT_FRONT, 4, 0, 0, 2, { 12, 14 } },
	    { SLOT_MID, 3, 0, 0, 2, { 12, 63 } }, { SLOT_FRONT, 1, 0, 0, 3, { 12, 14, 13 } }, { SLOT_MID, 2, 0, 0, 2, { 12, 14 } },
	    { SLOT_FRONT, 5, 0, 0, 3, { 12, 14, 13 } }, { SLOT_MID, 4, 0, 0, 2, { 12, 14 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Dweevil Bombers", 0, COMBAT_NORMAL, T_DWEEVIL, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 76, 63, 44 } }, { SLOT_MID, 2, 0, 0, 2, { 59, 60 } }, { SLOT_MID, 4, 0, 0, 2, { 59, 60 } },
	    { SLOT_BACK, 3, 0, 0, 3, { 62, 60, 61 } }, { SLOT_FRONT, 2, 0, 0, 2, { 76, 63 } }, { SLOT_FRONT, 4, 0, 0, 2, { 76, 63 } },
	    { SLOT_BACK, 1, 0, 0, 3, { 59, 60, 62 } }, { SLOT_BACK, 5, 0, 0, 3, { 59, 60, 61 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Sniper Line", 0, COMBAT_NORMAL, T_SPITTER, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 76, 63, 44 } }, { SLOT_BACK, 2, 0, 0, 2, { 28, 78 } }, { SLOT_BACK, 4, 0, 0, 2, { 28, 78 } },
	    { SLOT_BACK, 3, 0, 0, 3, { 78, 24, 66 } }, { SLOT_FRONT, 2, 0, 0, 2, { 63, 44 } }, { SLOT_FRONT, 4, 0, 0, 2, { 63, 44 } },
	    { SLOT_MID, 3, 0, 0, 2, { 34, 70 } }, { SLOT_MID, 1, 0, 0, 2, { 28, 34 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Snagret Ambush", 0, COMBAT_ELITE, T_SNAGRET, 8,
	  { { SLOT_FRONT, 3, 0, 0, 2, { 34, 1 } }, { SLOT_FRONT, 2, 0, 0, 2, { 34, 1 } }, { SLOT_MID, 4, 0, 0, 2, { 70, 34 } },
	    { SLOT_FRONT, 4, 0, 0, 2, { 34, 1 } }, { SLOT_MID, 2, 0, 0, 2, { 70, 34 } }, { SLOT_BACK, 3, 0, 0, 2, { 70, 78 } },
	    { SLOT_FRONT, 1, 0, 0, 2, { 34, 1 } }, { SLOT_FRONT, 5, 0, 0, 2, { 34, 1 } } },
	  { ABIL_SHIELD, 20, 90, 0, 0 } },
	{ "Crawmad Shell", 0, COMBAT_ELITE, T_CRUSTACEAN, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 63, 75, 94 } }, { SLOT_FRONT, 2, 0, 0, 2, { 63, 41 } }, { SLOT_FRONT, 4, 0, 0, 2, { 63, 41 } },
	    { SLOT_MID, 3, 0, 0, 2, { 41, 75 } }, { SLOT_BACK, 3, 0, 0, 2, { 28, 41 } }, { SLOT_FRONT, 1, 0, 0, 2, { 63, 41 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 63, 41 } }, { SLOT_MID, 2, 0, 0, 2, { 28, 41 } } },
	  { ABIL_SHIELD, 25, 120, 0, 0 } },
	{ "Bulborb Pack Leader", 0, COMBAT_BOSS, T_GRUBDOG, 8,
	  { { SLOT_FRONT, 3, 1, 1, 1, { 42 } }, { SLOT_FRONT, 2, 0, 0, 3, { 1, 44, 2 } }, { SLOT_FRONT, 4, 0, 0, 3, { 1, 44, 2 } },
	    { SLOT_MID, 3, 0, 0, 2, { 2, 45 } }, { SLOT_FRONT, 1, 0, 0, 2, { 1, 44 } }, { SLOT_FRONT, 5, 0, 0, 2, { 1, 44 } },
	    { SLOT_MID, 2, 0, 0, 2, { 2, 45 } }, { SLOT_MID, 4, 0, 0, 2, { 2, 45 } } },
	  { ABIL_SHIELD, 30, 120, 0, 1 } },

	// ---- Act 2 ----
	{ "Arachnorb Artillery", 1, COMBAT_NORMAL, T_ARACHNORB, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 18, 75, 76 } }, { SLOT_BACK, 3, 0, 0, 2, { 78, 66 } }, { SLOT_BACK, 2, 0, 0, 2, { 78, 66 } },
	    { SLOT_BACK, 4, 0, 0, 2, { 78, 66 } }, { SLOT_MID, 3, 0, 0, 2, { 56, 69 } }, { SLOT_FRONT, 2, 0, 0, 3, { 76, 63, 18 } },
	    { SLOT_FRONT, 4, 0, 0, 3, { 76, 63, 18 } }, { SLOT_MID, 2, 0, 0, 2, { 56, 78 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Dweevil Barrage", 1, COMBAT_NORMAL, T_DWEEVIL, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 75, 42, 18 } }, { SLOT_MID, 2, 0, 0, 3, { 59, 60, 62 } }, { SLOT_MID, 4, 0, 0, 3, { 59, 60, 62 } },
	    { SLOT_BACK, 3, 0, 0, 2, { 61, 62 } }, { SLOT_FRONT, 2, 0, 0, 2, { 42, 18 } }, { SLOT_FRONT, 4, 0, 0, 2, { 42, 18 } },
	    { SLOT_BACK, 2, 0, 0, 2, { 60, 62 } }, { SLOT_BACK, 4, 0, 0, 2, { 60, 62 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Blowhog Fog", 1, COMBAT_NORMAL, T_BLOWHOG, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 75, 18, 25 } }, { SLOT_BACK, 3, 0, 0, 3, { 24, 55, 25 } }, { SLOT_BACK, 2, 0, 0, 2, { 24, 25 } },
	    { SLOT_BACK, 4, 0, 0, 2, { 24, 25 } }, { SLOT_MID, 3, 0, 0, 2, { 25, 24 } }, { SLOT_FRONT, 2, 0, 0, 2, { 75, 42 } },
	    { SLOT_FRONT, 4, 0, 0, 2, { 75, 42 } }, { SLOT_MID, 1, 0, 0, 2, { 24, 25 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Beetle Bulwark", 1, COMBAT_NORMAL, T_BEETLE, 8,
	  { { SLOT_FRONT, 3, 0, 0, 2, { 75, 41 } }, { SLOT_FRONT, 2, 0, 0, 3, { 41, 75, 63 } }, { SLOT_FRONT, 4, 0, 0, 3, { 41, 75, 63 } },
	    { SLOT_MID, 3, 0, 0, 2, { 28, 41 } }, { SLOT_BACK, 3, 0, 0, 2, { 28, 95 } }, { SLOT_BACK, 2, 0, 0, 2, { 28, 41 } },
	    { SLOT_BACK, 4, 0, 0, 2, { 28, 41 } }, { SLOT_FRONT, 1, 0, 0, 2, { 41, 63 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Bulborb Stampede", 1, COMBAT_NORMAL, T_GRUBDOG, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 42, 43, 45 } }, { SLOT_FRONT, 2, 0, 0, 3, { 2, 45, 42 } }, { SLOT_FRONT, 4, 0, 0, 3, { 2, 45, 42 } },
	    { SLOT_MID, 3, 0, 0, 2, { 43, 2 } }, { SLOT_FRONT, 1, 0, 0, 2, { 2, 45 } }, { SLOT_FRONT, 5, 0, 0, 2, { 2, 45 } },
	    { SLOT_MID, 2, 0, 0, 2, { 45, 43 } }, { SLOT_MID, 4, 0, 0, 2, { 45, 43 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Hairy Charge", 1, COMBAT_ELITE, T_CHOMPER, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 43, 35, 14 } }, { SLOT_FRONT, 2, 0, 0, 3, { 43, 14, 2 } }, { SLOT_FRONT, 4, 0, 0, 3, { 43, 35, 14 } },
	    { SLOT_MID, 3, 0, 0, 2, { 34, 43 } }, { SLOT_FRONT, 1, 0, 0, 2, { 14, 2 } }, { SLOT_FRONT, 5, 0, 0, 2, { 14, 2 } },
	    { SLOT_MID, 2, 0, 0, 2, { 34, 70 } }, { SLOT_MID, 4, 0, 0, 2, { 34, 70 } } },
	  { ABIL_SHIELD, 20, 90, 0, 0 } },
	{ "Munge Haze", 1, COMBAT_ELITE, T_DWEEVIL, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 75, 18, 42 } }, { SLOT_MID, 3, 0, 0, 2, { 61, 59 } }, { SLOT_FRONT, 2, 0, 0, 2, { 42, 18 } },
	    { SLOT_FRONT, 4, 0, 0, 2, { 42, 18 } }, { SLOT_BACK, 3, 0, 0, 2, { 61, 62 } }, { SLOT_MID, 2, 0, 0, 2, { 59, 60 } },
	    { SLOT_MID, 4, 0, 0, 2, { 59, 60 } }, { SLOT_BACK, 2, 0, 0, 2, { 60, 62 } } },
	  { ABIL_BURN, 12, 90, 0, 0 } },
	{ "Big Foot", 1, COMBAT_BOSS, T_ARACHNORB, 8,
	  { { SLOT_FRONT, 3, 1, 1, 1, { 69 } }, { SLOT_FRONT, 2, 0, 0, 3, { 18, 75, 76 } }, { SLOT_FRONT, 4, 0, 0, 3, { 18, 75, 76 } },
	    { SLOT_BACK, 3, 0, 0, 2, { 66, 78 } }, { SLOT_MID, 3, 0, 0, 2, { 56, 66 } }, { SLOT_BACK, 2, 0, 0, 2, { 78, 66 } },
	    { SLOT_BACK, 4, 0, 0, 2, { 78, 66 } }, { SLOT_MID, 2, 0, 0, 2, { 56, 78 } } },
	  { ABIL_STUN, 0, 45, 2, 1 } },

	// ---- Act 3 ----
	{ "Crawbster Line", 2, COMBAT_NORMAL, T_CRUSTACEAN, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 94, 75, 41 } }, { SLOT_FRONT, 2, 0, 0, 3, { 75, 41, 63 } }, { SLOT_FRONT, 4, 0, 0, 3, { 75, 41, 63 } },
	    { SLOT_MID, 3, 0, 0, 2, { 41, 94 } }, { SLOT_BACK, 3, 0, 0, 2, { 95, 28 } }, { SLOT_FRONT, 1, 0, 0, 2, { 41, 63 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 41, 63 } }, { SLOT_BACK, 2, 0, 0, 2, { 95, 28 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Long Legs Legion", 2, COMBAT_NORMAL, T_ARACHNORB, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 69, 18, 75 } }, { SLOT_MID, 3, 0, 0, 2, { 56, 69 } }, { SLOT_BACK, 3, 0, 0, 2, { 66, 78 } },
	    { SLOT_BACK, 2, 0, 0, 2, { 66, 78 } }, { SLOT_BACK, 4, 0, 0, 2, { 66, 78 } }, { SLOT_MID, 2, 0, 0, 2, { 56, 69 } },
	    { SLOT_MID, 4, 0, 0, 2, { 56, 69 } }, { SLOT_FRONT, 2, 0, 0, 2, { 18, 75 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Blowhog Bloom", 2, COMBAT_NORMAL, T_BLOWHOG, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 75, 18, 25 } }, { SLOT_BACK, 3, 0, 0, 2, { 55, 25 } }, { SLOT_BACK, 2, 0, 0, 3, { 55, 24, 25 } },
	    { SLOT_BACK, 4, 0, 0, 3, { 55, 24, 25 } }, { SLOT_MID, 3, 0, 0, 2, { 95, 25 } }, { SLOT_FRONT, 2, 0, 0, 2, { 75, 42 } },
	    { SLOT_FRONT, 4, 0, 0, 2, { 75, 42 } }, { SLOT_MID, 2, 0, 0, 2, { 55, 95 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Emperor's Court", 2, COMBAT_NORMAL, T_BULBEAR, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 53, 35, 76 } }, { SLOT_FRONT, 2, 0, 0, 2, { 35, 76 } }, { SLOT_FRONT, 4, 0, 0, 2, { 35, 76 } },
	    { SLOT_MID, 3, 0, 0, 3, { 35, 53, 28 } }, { SLOT_BACK, 3, 0, 0, 2, { 28, 95 } }, { SLOT_FRONT, 1, 0, 0, 2, { 76, 63 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 76, 63 } }, { SLOT_MID, 2, 0, 0, 2, { 28, 41 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Dweevil Storm", 2, COMBAT_NORMAL, T_DWEEVIL, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 75, 42, 18 } }, { SLOT_MID, 2, 0, 0, 2, { 61, 59 } }, { SLOT_MID, 4, 0, 0, 2, { 61, 59 } },
	    { SLOT_BACK, 3, 0, 0, 3, { 61, 62, 60 } }, { SLOT_BACK, 2, 0, 0, 2, { 62, 60 } }, { SLOT_BACK, 4, 0, 0, 2, { 62, 60 } },
	    { SLOT_FRONT, 2, 0, 0, 2, { 42, 18 } }, { SLOT_FRONT, 4, 0, 0, 2, { 42, 18 } } },
	  { ABIL_NONE, 0, 0, 0, 0 } },
	{ "Wollywog Wave", 2, COMBAT_ELITE, T_AMPHITUBER, 8,
	  { { SLOT_FRONT, 3, 0, 0, 2, { 18, 17 } }, { SLOT_FRONT, 2, 0, 0, 2, { 18, 17 } }, { SLOT_FRONT, 4, 0, 0, 2, { 18, 17 } },
	    { SLOT_MID, 3, 0, 0, 3, { 17, 56, 59 } }, { SLOT_BACK, 3, 0, 0, 2, { 55, 66 } }, { SLOT_FRONT, 1, 0, 0, 2, { 17, 18 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 17, 18 } }, { SLOT_MID, 2, 0, 0, 2, { 17, 56 } } },
	  { ABIL_SHIELD, 25, 120, 0, 0 } },
	{ "Cannon Beetle Battery", 2, COMBAT_ELITE, T_BEETLE, 8,
	  { { SLOT_FRONT, 3, 0, 0, 3, { 75, 41, 94 } }, { SLOT_BACK, 3, 0, 0, 2, { 95, 55 } }, { SLOT_FRONT, 2, 0, 0, 2, { 75, 41 } },
	    { SLOT_FRONT, 4, 0, 0, 2, { 75, 41 } }, { SLOT_BACK, 2, 0, 0, 2, { 95, 28 } }, { SLOT_BACK, 4, 0, 0, 2, { 95, 28 } },
	    { SLOT_MID, 3, 0, 0, 2, { 41, 95 } }, { SLOT_MID, 2, 0, 0, 2, { 41, 28 } } },
	  { ABIL_BURN, 14, 90, 0, 0 } },
	{ "Emperor Bulblax", 2, COMBAT_BOSS, T_BULBEAR, 8,
	  { { SLOT_FRONT, 3, 1, 2, 1, { 53 } }, { SLOT_FRONT, 2, 0, 0, 3, { 35, 76, 75 } }, { SLOT_FRONT, 4, 0, 0, 3, { 35, 76, 75 } },
	    { SLOT_MID, 3, 0, 0, 3, { 35, 28, 94 } }, { SLOT_BACK, 3, 0, 0, 2, { 95, 55 } }, { SLOT_FRONT, 1, 0, 0, 2, { 76, 63 } },
	    { SLOT_FRONT, 5, 0, 0, 2, { 76, 63 } }, { SLOT_BACK, 2, 0, 0, 2, { 28, 95 } } },
	  { ABIL_SHIELD, 35, 180, 0, 1 } },
};

// startGold, startLevel, lives, winGold, freeXp, elite %, boss %, unit share %,
// relic reroll, relic choice gold, then per act: income, budget base, budget step, max units
const RunTuning kTuning = {
	10, 3, 2, 2, 2, 110, 115, 45, 3, 10,
	{ { 5, 32, 15, 6 }, { 6, 125, 27, 8 }, { 7, 290, 43, 9 } },
};

const RunData kRunData = {
	kRelics,
	(int)(sizeof(kRelics) / sizeof(kRelics[0])),
	kAugments,
	(int)(sizeof(kAugments) / sizeof(kAugments[0])),
	kTemplates,
	(int)(sizeof(kTemplates) / sizeof(kTemplates[0])),
	&kTuning,
};

} // namespace

const Data* defaultData() { return &kData; }

const RunData* defaultRunData() { return &kRunData; }

} // namespace ab
