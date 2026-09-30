#include "autobattler/ab_core.h"

// The shipped roster and trait tables (docs/autobattler/PLAN.md section 4).
// Each unit is one family plus one role. Stats are for 1 star; 2 and 3 stars
// scale HP and attack by x1.8 and x3.24 and ability power by x1.5 and x2.25.

namespace ab {

namespace {

// Indices into kTraits: ten families, then five roles.
enum {
	T_GRUBDOG,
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
	{ "Dweevil", ELEM_NONE, BONUS_MANA_START, 0, 3, { 2, 3, 4, 0 }, { 15, 30, 50, 0 } },
	{ "Blowhog", ELEM_NONE, BONUS_ABILITY_PCT, 0, 2, { 2, 3, 0, 0 }, { 25, 50, 0, 0 } },
	{ "Amphituber", ELEM_WATER, BONUS_RESIST_ELEM, 0, 1, { 2, 0, 0, 0 }, { 30, 0, 0, 0 } },
	{ "Mandiblard", ELEM_NONE, BONUS_HASTE_PCT, 0, 2, { 2, 3, 0, 0 }, { 15, 30, 0, 0 } },
	{ "Beetle", ELEM_NONE, BONUS_ARMOR, 0, 3, { 2, 3, 4, 0 }, { 15, 30, 50, 0 } },
	{ "Arachnorb", ELEM_NONE, BONUS_HP_PCT, 0, 3, { 2, 3, 4, 0 }, { 15, 30, 50, 0 } },
	{ "Snagret", ELEM_NONE, BONUS_ATTACK_PCT, 0, 1, { 2, 0, 0, 0 }, { 35, 0, 0, 0 } },
	{ "Crustacean", ELEM_FIRE, BONUS_RESIST_ELEM, 0, 1, { 2, 0, 0, 0 }, { 30, 0, 0, 0 } },
	{ "Breadbug", ELEM_NONE, BONUS_MANA_START, 1, 1, { 1, 0, 0, 0 }, { 10, 0, 0, 0 } },
	// Roles
	{ "Chomper", ELEM_NONE, BONUS_ATTACK_PCT, 0, 3, { 2, 4, 6, 0 }, { 15, 35, 60, 0 } },
	{ "Bruiser", ELEM_NONE, BONUS_HP_PCT, 0, 3, { 2, 4, 6, 0 }, { 20, 40, 70, 0 } },
	{ "Spitter", ELEM_NONE, BONUS_HASTE_PCT, 0, 3, { 2, 3, 4, 0 }, { 10, 20, 35, 0 } },
	{ "Bomber", ELEM_NONE, BONUS_ABILITY_PCT, 0, 3, { 2, 4, 6, 0 }, { 25, 50, 90, 0 } },
	{ "Guardian", ELEM_NONE, BONUS_ARMOR, 1, 3, { 2, 3, 4, 0 }, { 10, 20, 35, 0 } },
};

// name, enemyId (EEnemyTypeID, enum name in the comment), cost, range, element,
// traits, hp[3], attack[3], armor, attackTicks, moveTicks, manaMax, manaStart,
// ability, abilityRadius, abilityTicks, abilityPower[3]
const UnitType kUnits[] = {
	{ "Dwarf Red Bulborb", 1, 1, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 529, 952, 1713 }, { 52, 93, 168 },
	  10, 28, 10, 70, 20, ABIL_LEAP, 3, 0, { 155, 230, 350 } }, // EnemyID_Kochappy
	{ "Dwarf Orange Bulborb", 44, 1, 1, ELEM_NONE, { T_GRUBDOG, T_GUARDIAN, TRAIT_NONE },
	  { 586, 1054, 1898 }, { 41, 73, 132 },
	  20, 40, 11, 70, 10, ABIL_HEAL, 0, 0, { 175, 260, 395 } }, // EnemyID_BlueKochappy
	{ "Snow Bulborb", 45, 1, 1, ELEM_WATER, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 518, 932, 1678 }, { 52, 93, 168 },
	  10, 30, 11, 80, 20, ABIL_STUN, 0, 45, { 105, 155, 235 } }, // EnemyID_YellowKochappy
	{ "Dwarf Bulbear", 76, 1, 1, ELEM_NONE, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 644, 1159, 2086 }, { 42, 75, 136 },
	  30, 38, 11, 60, 10, ABIL_STRIKE, 0, 0, { 145, 215, 325 } }, // EnemyID_KumaKochappy
	{ "Female Sheargrub", 12, 1, 1, ELEM_NONE, { T_MANDIBLARD, T_GUARDIAN, TRAIT_NONE },
	  { 562, 1011, 1820 }, { 41, 73, 132 },
	  20, 42, 10, 75, 20, ABIL_SHIELD, 1, 90, { 155, 230, 350 } }, // EnemyID_UjiA
	{ "Shearwig", 14, 1, 1, ELEM_NONE, { T_MANDIBLARD, T_CHOMPER, TRAIT_NONE },
	  { 497, 894, 1610 }, { 54, 97, 174 },
	  10, 26, 10, 65, 25, ABIL_LEAP, 4, 0, { 160, 240, 360 } }, // EnemyID_Tobi
	{ "Anode Beetle", 28, 1, 2, ELEM_ELECTRIC, { T_BEETLE, T_SPITTER, TRAIT_NONE },
	  { 488, 878, 1581 }, { 50, 90, 162 },
	  5, 38, 12, 85, 30, ABIL_STUN, 0, 40, { 100, 150, 225 } }, // EnemyID_ElecBug
	{ "Breadbug", 38, 1, 1, ELEM_NONE, { T_BREADBUG, T_GUARDIAN, TRAIT_NONE },
	  { 562, 1011, 1820 }, { 39, 70, 126 },
	  20, 40, 10, 80, 20, ABIL_SHIELD, 1, 120, { 170, 255, 380 } }, // EnemyID_PanModoki
	{ "Red Bulborb", 2, 2, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 616, 1108, 1995 }, { 61, 109, 197 },
	  13, 30, 12, 70, 20, ABIL_STRIKE, 0, 0, { 230, 345, 515 } }, // EnemyID_Chappy
	{ "Male Sheargrub", 13, 2, 1, ELEM_NONE, { T_MANDIBLARD, T_BRUISER, TRAIT_NONE },
	  { 720, 1296, 2332 }, { 48, 86, 155 },
	  33, 40, 11, 90, 20, ABIL_SLAM, 1, 0, { 135, 200, 305 } }, // EnemyID_UjiB
	{ "Yellow Wollywog", 17, 2, 1, ELEM_NONE, { T_AMPHITUBER, T_BOMBER, TRAIT_NONE },
	  { 603, 1085, 1953 }, { 50, 90, 162 },
	  13, 44, 13, 90, 25, ABIL_SLAM, 1, 0, { 160, 240, 360 } }, // EnemyID_Frog
	{ "Wollywog", 18, 2, 1, ELEM_NONE, { T_AMPHITUBER, T_BRUISER, TRAIT_NONE },
	  { 780, 1404, 2527 }, { 48, 86, 155 },
	  33, 44, 14, 100, 30, ABIL_SLAM, 2, 0, { 130, 195, 290 } }, // EnemyID_MaroFrog
	{ "Fiery Dweevil", 59, 2, 2, ELEM_FIRE, { T_DWEEVIL, T_BOMBER, TRAIT_NONE },
	  { 616, 1108, 1995 }, { 50, 90, 162 },
	  13, 44, 13, 90, 25, ABIL_BREATH, 2, 0, { 165, 245, 370 } }, // EnemyID_FireOtakara
	{ "Caustic Dweevil", 60, 2, 2, ELEM_WATER, { T_DWEEVIL, T_SPITTER, TRAIT_NONE },
	  { 557, 1002, 1804 }, { 59, 106, 191 },
	  8, 38, 13, 85, 20, ABIL_BLAST, 1, 0, { 190, 285, 425 } }, // EnemyID_WaterOtakara
	{ "Anode Dweevil", 62, 2, 1, ELEM_ELECTRIC, { T_DWEEVIL, T_CHOMPER, TRAIT_NONE },
	  { 616, 1108, 1995 }, { 61, 109, 197 },
	  13, 32, 12, 80, 20, ABIL_STUN, 0, 50, { 145, 215, 325 } }, // EnemyID_ElecOtakara
	{ "Hermit Crawmad", 63, 2, 1, ELEM_NONE, { T_CRUSTACEAN, T_GUARDIAN, TRAIT_NONE },
	  { 710, 1278, 2300 }, { 49, 88, 158 },
	  23, 42, 13, 80, 20, ABIL_SHIELD, 1, 100, { 225, 335, 505 } }, // EnemyID_Jigumo
	{ "Orange Bulborb", 42, 3, 1, ELEM_NONE, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 879, 1582, 2847 }, { 57, 102, 184 },
	  36, 40, 12, 85, 20, ABIL_STUN, 0, 55, { 135, 200, 305 } }, // EnemyID_BlueChappy
	{ "Hairy Bulborb", 43, 3, 1, ELEM_NONE, { T_GRUBDOG, T_CHOMPER, TRAIT_NONE },
	  { 722, 1299, 2339 }, { 72, 129, 233 },
	  16, 28, 11, 70, 25, ABIL_LEAP, 4, 0, { 230, 345, 515 } }, // EnemyID_YellowChappy
	{ "Fiery Blowhog", 24, 3, 3, ELEM_FIRE, { T_BLOWHOG, T_SPITTER, TRAIT_NONE },
	  { 667, 1200, 2161 }, { 70, 126, 226 },
	  11, 40, 14, 95, 25, ABIL_BREATH, 3, 0, { 240, 360, 540 } }, // EnemyID_Tank
	{ "Watery Blowhog", 25, 3, 3, ELEM_WATER, { T_BLOWHOG, T_GUARDIAN, TRAIT_NONE },
	  { 800, 1440, 2592 }, { 57, 102, 184 },
	  26, 42, 14, 90, 20, ABIL_SHIELD, 2, 110, { 270, 405, 605 } }, // EnemyID_Wtank
	{ "Munge Dweevil", 61, 3, 2, ELEM_POISON, { T_DWEEVIL, T_BOMBER, TRAIT_NONE },
	  { 722, 1299, 2339 }, { 59, 106, 191 },
	  16, 44, 13, 90, 25, ABIL_BURN, 0, 90, { 285, 425, 640 } }, // EnemyID_GasOtakara
	{ "Armored Cannon Beetle Larva", 75, 3, 1, ELEM_NONE, { T_BEETLE, T_BRUISER, TRAIT_NONE },
	  { 914, 1645, 2961 }, { 54, 97, 174 },
	  36, 44, 15, 75, 10, ABIL_SHIELD, 0, 120, { 320, 480, 720 } }, // EnemyID_Kabuto
	{ "Antenna Beetle", 41, 3, 2, ELEM_ELECTRIC, { T_BEETLE, T_GUARDIAN, TRAIT_NONE },
	  { 768, 1382, 2488 }, { 57, 102, 184 },
	  26, 40, 12, 90, 30, ABIL_SHIELD, 2, 120, { 245, 365, 550 } }, // EnemyID_Fuefuki
	{ "Spotty Bulbear", 35, 4, 1, ELEM_NONE, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 1044, 1879, 3382 }, { 66, 118, 213 },
	  39, 40, 13, 95, 20, ABIL_SLAM, 1, 0, { 200, 300, 450 } }, // EnemyID_KumaChappy
	{ "Gatling Groink", 78, 4, 4, ELEM_NONE, { T_ARACHNORB, T_SPITTER, TRAIT_NONE },
	  { 745, 1341, 2413 }, { 82, 147, 265 },
	  14, 34, 15, 100, 30, ABIL_BREATH, 4, 0, { 295, 440, 665 } }, // EnemyID_MiniHoudai
	{ "Decorated Cannon Beetle", 95, 4, 3, ELEM_NONE, { T_BEETLE, T_BOMBER, TRAIT_NONE },
	  { 841, 1513, 2724 }, { 69, 124, 223 },
	  19, 44, 15, 100, 25, ABIL_BLAST, 2, 0, { 260, 390, 585 } }, // EnemyID_Rkabuto
	{ "Withering Blowhog", 55, 4, 3, ELEM_POISON, { T_BLOWHOG, T_BOMBER, TRAIT_NONE },
	  { 824, 1483, 2669 }, { 69, 124, 223 },
	  19, 44, 14, 95, 25, ABIL_BREATH, 3, 0, { 250, 375, 560 } }, // EnemyID_Hanachirashi
	{ "Burrowing Snagret", 34, 4, 2, ELEM_NONE, { T_SNAGRET, T_CHOMPER, TRAIT_NONE },
	  { 841, 1513, 2724 }, { 85, 153, 275 },
	  19, 30, 12, 75, 25, ABIL_LEAP, 4, 0, { 295, 440, 665 } }, // EnemyID_SnakeCrow
	{ "Segmented Crawbster", 94, 4, 1, ELEM_NONE, { T_CRUSTACEAN, T_BRUISER, TRAIT_NONE },
	  { 1064, 1915, 3447 }, { 66, 118, 213 },
	  39, 44, 14, 100, 25, ABIL_SLAM, 2, 0, { 190, 285, 425 } }, // EnemyID_DangoMushi
	{ "Emperor Bulblax", 53, 5, 1, ELEM_NONE, { T_GRUBDOG, T_BRUISER, TRAIT_NONE },
	  { 1293, 2327, 4189 }, { 81, 145, 262 },
	  42, 44, 15, 100, 25, ABIL_SLAM, 2, 0, { 250, 375, 560 } }, // EnemyID_KingChappy
	{ "Beady Long Legs", 56, 5, 1, ELEM_NONE, { T_ARACHNORB, T_BOMBER, TRAIT_NONE },
	  { 984, 1771, 3188 }, { 81, 145, 262 },
	  22, 44, 15, 100, 30, ABIL_SLAM, 2, 0, { 305, 455, 685 } }, // EnemyID_Damagumo
	{ "Raging Long Legs", 69, 5, 1, ELEM_NONE, { T_ARACHNORB, T_CHOMPER, TRAIT_NONE },
	  { 984, 1771, 3188 }, { 100, 180, 324 },
	  22, 30, 14, 90, 30, ABIL_STUN, 0, 60, { 260, 390, 585 } }, // EnemyID_BigFoot
	{ "Man-at-Legs", 66, 5, 5, ELEM_FIRE, { T_ARACHNORB, T_SPITTER, TRAIT_NONE },
	  { 872, 1569, 2825 }, { 96, 172, 311 },
	  17, 36, 15, 105, 30, ABIL_BLAST, 2, 0, { 385, 575, 865 } }, // EnemyID_Houdai
	{ "Pileated Snagret", 70, 5, 2, ELEM_NONE, { T_SNAGRET, T_CHOMPER, TRAIT_NONE },
	  { 1023, 1841, 3314 }, { 99, 178, 320 },
	  22, 30, 13, 75, 20, ABIL_STRIKE, 0, 0, { 475, 710, 1070 } }, // EnemyID_SnakeWhole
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
