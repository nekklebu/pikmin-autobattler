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

// name, element (resist traits only), bonus, teamWide, tierCount, thresholds, values
const TraitDef kTraits[T_COUNT] = {
	// Families
	{ "Grub-dog", ELEM_NONE, BONUS_LIFESTEAL_PCT, 0, 3, { 2, 4, 6, 0 }, { 8, 15, 25, 0 } },
	{ "Bulbear", ELEM_NONE, BONUS_ARMOR, 0, 3, { 1, 2, 3, 0 }, { 8, 18, 32, 0 } },
	{ "Dweevil", ELEM_NONE, BONUS_MANA_START, 0, 3, { 1, 2, 3, 0 }, { 10, 25, 45, 0 } },
	{ "Blowhog", ELEM_NONE, BONUS_ABILITY_PCT, 0, 3, { 1, 2, 3, 0 }, { 15, 30, 50, 0 } },
	{ "Amphituber", ELEM_NONE, BONUS_HP_PCT, 0, 2, { 1, 2, 0, 0 }, { 12, 28, 0, 0 } },
	{ "Mandiblard", ELEM_NONE, BONUS_HASTE_PCT, 0, 3, { 1, 2, 3, 0 }, { 10, 22, 38, 0 } },
	{ "Beetle", ELEM_NONE, BONUS_ARMOR, 0, 3, { 1, 2, 3, 0 }, { 8, 20, 40, 0 } },
	{ "Arachnorb", ELEM_NONE, BONUS_HP_PCT, 0, 3, { 1, 2, 3, 0 }, { 8, 20, 35, 0 } },
	{ "Snagret", ELEM_NONE, BONUS_ATTACK_PCT, 0, 2, { 1, 2, 0, 0 }, { 12, 30, 0, 0 } },
	{ "Crustacean", ELEM_FIRE, BONUS_RESIST_ELEM, 0, 3, { 1, 2, 3, 0 }, { 15, 30, 45, 0 } },
	{ "Breadbug", ELEM_NONE, BONUS_MANA_START, 1, 1, { 1, 0, 0, 0 }, { 30, 0, 0, 0 } },
	// Roles
	{ "Chomper", ELEM_NONE, BONUS_ATTACK_PCT, 0, 3, { 2, 4, 6, 0 }, { 12, 28, 50, 0 } },
	{ "Bruiser", ELEM_NONE, BONUS_HP_PCT, 0, 3, { 2, 4, 6, 0 }, { 15, 35, 60, 0 } },
	{ "Spitter", ELEM_NONE, BONUS_HASTE_PCT, 0, 3, { 1, 2, 4, 0 }, { 6, 14, 28, 0 } },
	{ "Bomber", ELEM_NONE, BONUS_ABILITY_PCT, 0, 3, { 1, 2, 4, 0 }, { 10, 25, 50, 0 } },
	{ "Guardian", ELEM_NONE, BONUS_ARMOR, 1, 3, { 2, 3, 4, 0 }, { 12, 24, 40, 0 } },
};

// name, enemyId (EEnemyTypeID, enum name in the comment), cost, range, element,
// traits, hp[3], attack[3], armor, attackTicks, moveTicks, manaMax, manaStart,
// ability, abilityRadius, abilityTicks, abilityPower[3]
const UnitType kUnits[] = {
	{ "Dwarf Red Bulborb", 1, 1, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 530, 910, 1650 }, { 68, 101, 155 },
	  10, 28, 10, 70, 20, ABIL_LEAP, 3, 0, { 200, 300, 445 } }, // EnemyID_Kochappy
	{ "Dwarf Orange Bulborb", 44, 1, 1, ELEM_NONE, { T_GRUBDOG, T_GUARDIAN, T_BULBEAR },
	  { 585, 1010, 1830 }, { 53, 80, 123 },
	  20, 40, 11, 70, 10, ABIL_HEAL, 0, 0, { 175, 260, 385 } }, // EnemyID_BlueKochappy
	{ "Snow Bulborb", 45, 3, 1, ELEM_WATER, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 1045, 1795, 3260 }, { 129, 193, 296 },
	  10, 30, 11, 80, 20, ABIL_STUN, 0, 45, { 250, 375, 545 } }, // EnemyID_YellowKochappy
	{ "Dwarf Bulbear", 76, 1, 1, ELEM_NONE, { T_BULBEAR, T_BRUISER, TRAIT_NONE },
	  { 645, 1110, 2010 }, { 55, 82, 126 },
	  30, 38, 11, 60, 10, ABIL_STRIKE, 0, 0, { 190, 285, 415 } }, // EnemyID_KumaKochappy
	{ "Female Sheargrub", 12, 1, 1, ELEM_NONE, { T_MANDIBLARD, T_GUARDIAN, TRAIT_NONE },
	  { 560, 965, 1755 }, { 53, 80, 123 },
	  20, 42, 10, 75, 20, ABIL_SHIELD, 1, 90, { 155, 230, 340 } }, // EnemyID_UjiA
	{ "Shearwig", 14, 3, 1, ELEM_NONE, { T_MANDIBLARD, T_CHOMPER, T_BREADBUG },
	  { 1000, 1725, 3125 }, { 134, 201, 307 },
	  10, 26, 10, 65, 25, ABIL_LEAP, 4, 0, { 380, 570, 835 } }, // EnemyID_Tobi
	{ "Anode Beetle", 28, 1, 2, ELEM_ELECTRIC, { T_BEETLE, T_SPITTER, TRAIT_NONE },
	  { 490, 840, 1525 }, { 65, 98, 150 },
	  5, 38, 12, 85, 30, ABIL_STUN, 0, 40, { 130, 195, 285 } }, // EnemyID_ElecBug
	{ "Breadbug", 38, 2, 1, ELEM_NONE, { T_BREADBUG, T_GUARDIAN, TRAIT_NONE },
	  { 920, 1580, 2865 }, { 87, 131, 201 },
	  20, 40, 10, 80, 20, ABIL_SHIELD, 1, 120, { 275, 415, 605 } }, // EnemyID_PanModoki
	{ "Red Bulborb", 2, 2, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 735, 1265, 2295 }, { 95, 143, 219 },
	  13, 30, 12, 70, 20, ABIL_STRIKE, 0, 0, { 340, 510, 750 } }, // EnemyID_Chappy
	{ "Male Sheargrub", 13, 4, 1, ELEM_NONE, { T_MANDIBLARD, T_BRUISER, TRAIT_NONE },
	  { 1735, 2980, 5405 }, { 143, 214, 328 },
	  33, 40, 11, 90, 20, ABIL_SLAM, 1, 0, { 365, 545, 800 } }, // EnemyID_UjiB
	{ "Yellow Wollywog", 17, 3, 1, ELEM_NONE, { T_AMPHITUBER, T_BOMBER, TRAIT_NONE },
	  { 1020, 1760, 3190 }, { 108, 162, 248 },
	  13, 44, 13, 90, 25, ABIL_SLAM, 1, 0, { 320, 480, 705 } }, // EnemyID_Frog
	{ "Wollywog", 18, 4, 1, ELEM_NONE, { T_AMPHITUBER, T_BRUISER, TRAIT_NONE },
	  { 1875, 3230, 5855 }, { 143, 214, 328 },
	  33, 44, 14, 100, 30, ABIL_SLAM, 2, 0, { 350, 525, 770 } }, // EnemyID_MaroFrog
	{ "Fiery Dweevil", 59, 2, 2, ELEM_FIRE, { T_DWEEVIL, T_BOMBER, TRAIT_NONE },
	  { 735, 1265, 2295 }, { 78, 117, 180 },
	  13, 44, 13, 90, 25, ABIL_BREATH, 2, 0, { 245, 365, 540 } }, // EnemyID_FireOtakara
	{ "Caustic Dweevil", 60, 2, 2, ELEM_WATER, { T_DWEEVIL, T_SPITTER, TRAIT_NONE },
	  { 610, 1050, 1910 }, { 85, 127, 195 },
	  8, 38, 13, 85, 20, ABIL_BLAST, 1, 0, { 255, 380, 555 } }, // EnemyID_WaterOtakara
	{ "Anode Dweevil", 62, 3, 1, ELEM_ELECTRIC, { T_DWEEVIL, T_SPITTER, TRAIT_NONE },
	  { 960, 1650, 2995 }, { 121, 181, 278 },
	  13, 32, 12, 80, 20, ABIL_STUN, 0, 50, { 260, 390, 575 } }, // EnemyID_ElecOtakara
	{ "Hermit Crawmad", 63, 1, 1, ELEM_NONE, { T_CRUSTACEAN, T_BRUISER, TRAIT_NONE },
	  { 595, 1025, 1860 }, { 55, 83, 128 },
	  23, 42, 13, 80, 20, ABIL_SHIELD, 1, 100, { 190, 285, 420 } }, // EnemyID_Jigumo
	{ "Orange Bulborb", 42, 4, 1, ELEM_NONE, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 1765, 3035, 5505 }, { 148, 223, 341 },
	  36, 40, 12, 85, 20, ABIL_STUN, 0, 55, { 255, 385, 560 } }, // EnemyID_BlueChappy
	{ "Hairy Bulborb", 43, 4, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 1450, 2495, 4525 }, { 187, 281, 431 },
	  16, 28, 11, 70, 25, ABIL_LEAP, 4, 0, { 435, 650, 955 } }, // EnemyID_YellowChappy
	{ "Fiery Blowhog", 24, 2, 3, ELEM_FIRE, { T_BLOWHOG, T_SPITTER, T_BREADBUG },
	  { 665, 1145, 2075 }, { 96, 144, 220 },
	  11, 40, 14, 95, 25, ABIL_BREATH, 3, 0, { 250, 375, 550 } }, // EnemyID_Tank
	{ "Watery Blowhog", 25, 3, 3, ELEM_WATER, { T_BLOWHOG, T_GUARDIAN, TRAIT_NONE },
	  { 1245, 2140, 3885 }, { 118, 177, 272 },
	  26, 42, 14, 90, 20, ABIL_SHIELD, 2, 110, { 320, 480, 705 } }, // EnemyID_Wtank
	{ "Munge Dweevil", 61, 4, 2, ELEM_POISON, { T_DWEEVIL, T_BOMBER, TRAIT_NONE },
	  { 1305, 2245, 4070 }, { 138, 207, 318 },
	  16, 44, 13, 90, 25, ABIL_BURN, 0, 90, { 485, 725, 1065 } }, // EnemyID_GasOtakara
	{ "Armored Cannon Beetle Larva", 75, 4, 1, ELEM_NONE, { T_BEETLE, T_GUARDIAN, T_CRUSTACEAN },
	  { 1835, 3155, 5725 }, { 141, 211, 323 },
	  36, 44, 15, 75, 10, ABIL_SHIELD, 0, 120, { 465, 700, 1025 } }, // EnemyID_Kabuto
	{ "Antenna Beetle", 41, 2, 2, ELEM_ELECTRIC, { T_BEETLE, T_GUARDIAN, T_CRUSTACEAN },
	  { 855, 1475, 2675 }, { 87, 131, 201 },
	  26, 40, 12, 90, 30, ABIL_SHIELD, 2, 120, { 225, 335, 495 } }, // EnemyID_Fuefuki
	{ "Spotty Bulbear", 35, 4, 1, ELEM_NONE, { T_BULBEAR, T_CHOMPER, TRAIT_NONE },
	  { 1835, 3155, 5725 }, { 144, 215, 330 },
	  39, 40, 13, 95, 20, ABIL_SLAM, 1, 0, { 375, 565, 825 } }, // EnemyID_KumaChappy
	{ "Gatling Groink", 78, 2, 4, ELEM_NONE, { T_ARACHNORB, T_SPITTER, TRAIT_NONE },
	  { 595, 1030, 1865 }, { 86, 129, 198 },
	  14, 34, 15, 100, 30, ABIL_BREATH, 4, 0, { 275, 410, 600 } }, // EnemyID_MiniHoudai
	{ "Decorated Cannon Beetle", 95, 5, 3, ELEM_NONE, { T_BEETLE, T_BOMBER, TRAIT_NONE },
	  { 2100, 3610, 6550 }, { 207, 311, 476 },
	  19, 44, 15, 100, 25, ABIL_BLAST, 2, 0, { 660, 990, 1450 } }, // EnemyID_Rkabuto
	{ "Withering Blowhog", 55, 5, 3, ELEM_POISON, { T_BLOWHOG, T_BOMBER, TRAIT_NONE },
	  { 2055, 3535, 6415 }, { 207, 311, 476 },
	  19, 44, 14, 95, 25, ABIL_BREATH, 3, 0, { 635, 950, 1395 } }, // EnemyID_Hanachirashi
	{ "Burrowing Snagret", 34, 2, 2, ELEM_NONE, { T_SNAGRET, T_CHOMPER, TRAIT_NONE },
	  { 735, 1260, 2285 }, { 97, 146, 223 },
	  19, 30, 12, 75, 25, ABIL_LEAP, 4, 0, { 305, 455, 670 } }, // EnemyID_SnakeCrow
	{ "Segmented Crawbster", 94, 5, 1, ELEM_NONE, { T_CRUSTACEAN, T_BOMBER, TRAIT_NONE },
	  { 2655, 4565, 8285 }, { 198, 297, 456 },
	  39, 44, 14, 100, 25, ABIL_SLAM, 2, 0, { 480, 720, 1060 } }, // EnemyID_DangoMushi
	{ "Emperor Bulblax", 53, 5, 1, ELEM_NONE, { T_BULBEAR, T_BRUISER, TRAIT_NONE },
	  { 2795, 4805, 8720 }, { 194, 291, 446 },
	  42, 44, 15, 100, 25, ABIL_SLAM, 2, 0, { 470, 705, 1030 } }, // EnemyID_KingChappy
	{ "Beady Long Legs", 56, 3, 1, ELEM_NONE, { T_ARACHNORB, T_BOMBER, TRAIT_NONE },
	  { 950, 1635, 2960 }, { 92, 137, 211 },
	  22, 44, 15, 100, 30, ABIL_SLAM, 2, 0, { 285, 425, 620 } }, // EnemyID_Damagumo
	{ "Raging Long Legs", 69, 5, 1, ELEM_NONE, { T_ARACHNORB, T_CHOMPER, TRAIT_NONE },
	  { 2125, 3660, 6635 }, { 239, 359, 550 },
	  22, 30, 14, 90, 30, ABIL_STUN, 0, 60, { 490, 730, 1075 } }, // EnemyID_BigFoot
	{ "Man-at-Legs", 66, 3, 5, ELEM_FIRE, { T_ARACHNORB, T_SPITTER, TRAIT_NONE },
	  { 825, 1415, 2565 }, { 106, 159, 244 },
	  17, 36, 15, 105, 30, ABIL_BLAST, 2, 0, { 335, 505, 740 } }, // EnemyID_Houdai
	{ "Pileated Snagret", 70, 3, 2, ELEM_NONE, { T_SNAGRET, T_SPITTER, TRAIT_NONE },
	  { 985, 1700, 3080 }, { 112, 168, 257 },
	  22, 30, 13, 75, 20, ABIL_STRIKE, 0, 0, { 440, 660, 970 } }, // EnemyID_SnakeWhole
};

const Data kData = {
	kUnits,
	(int)(sizeof(kUnits) / sizeof(kUnits[0])),
	kTraits,
	(int)(sizeof(kTraits) / sizeof(kTraits[0])),
};

} // namespace

const Data* defaultData() { return &kData; }

} // namespace ab
