#ifndef AB_TUNING_H
#define AB_TUNING_H

// ===========================================================================
// Self-play arena: every value you are meant to change by hand lives here.
//
// Edit a value, then rebuild (python tools/autobattler/build_arena.py) and boot.
// Or use the helper: python tools/autobattler/tune.py list / set / size.
// Keep each line in the same shape ("#define NAME value" and "{ id, percent },") so the helper
// can edit it. Numbers with a decimal point keep the trailing f.
// Full guide: docs/autobattler/OWNER_GUIDE.md
// ===========================================================================

// ---- What to play ----------------------------------------------------------

// First preset to play; the arena plays from here to the last one. 0 plays all of them
// (otherwise compare_selfplay.py reports the earlier presets as missing). 5 is the six-giants
// stress test, 6 is the boss against a team.
#define AB_FIRST_PRESET 5

// 1: puppets are shown as 1, 2 and 3 stars in turn (by fighter number), whatever the preset says.
// For looking at the star scaling only; the fight itself is unchanged.
#define AB_DEMO_STARS 1

// 1: a text label over each puppet: fighter number, name, side (A/B), drawn scale in percent.
#define AB_LABELS 1

// Which VS stage and layout the arena uses (index into /user/abe/vs/stages.txt, layout edit number).
#define AB_STAGE 0
#define AB_EDIT 0

// ---- Unit size -------------------------------------------------------------

// How much of its hex a unit fills: 1.0f is a footprint as wide as the hex. Smaller shrinks every
// unit; per-unit changes go in the tables below instead.
#define AB_MODEL_FILL 0.85f

// How much a unit grows per star above the first (0.15f: 2 stars +15%, 3 stars +30%).
#define AB_STAR_SCALE 0.15f

// Smallest and largest scale any unit may get (1.0f = the enemy's natural size).
#define AB_SCALE_MIN 0.03f
#define AB_SCALE_MAX 2.0f

// A unit stands at most this many hexes tall (stops long-legged bosses towering).
#define AB_MAX_HEIGHT_HEXES 4.0f

// Squash-and-stretch size on a hit (relative to the unit's own size). 0.0f turns it off.
#define AB_HIT_WOBBLE 0.12f

// ---- Per-unit size: bosses and giants --------------------------------------
// These apply ONLY to a unit the rules mark as a boss-fight giant (the boss, and the most
// expensive unit of an elite fight, and preset 6's boss). Percent of the base fit above:
// 100 = one hex, 200 = twice as wide as a hex. Make a number bigger to enlarge that enemy.
// Ends with the -1 line; add new lines above it.
#define AB_SIZE_BOSS_TABLE                                                                                                         \
	{ 53, 200 },  /* Emperor Bulblax */                                                                                            \
	{ 56, 260 },  /* Beady Long Legs */                                                                                            \
	{ 69, 220 },  /* Raging Long Legs */                                                                                           \
	{ 66, 190 },  /* Man-at-Legs */                                                                                                \
	{ 70, 180 },  /* Pileated Snagret */                                                                                           \
	{ 94, 180 },  /* Segmented Crawbster */                                                                                        \
	{ 34, 150 },  /* Burrowing Snagret */                                                                                          \
	{ 55, 150 },  /* Withering Blowhog */                                                                                          \
	{ -1, 100 }

// ---- Size by cost: everyone else -------------------------------------------
// Percent of the base fit for units of cost 1, 2, 3, 4, 5 (in that order). Cheap units are
// a little smaller than a hex, expensive ones bigger. Used for every unit that is not a boss giant.
#define AB_COST_SIZE_1 80
#define AB_COST_SIZE_2 95
#define AB_COST_SIZE_3 110
#define AB_COST_SIZE_4 130
#define AB_COST_SIZE_5 150

// ---- Camera ----------------------------------------------------------------

// Camera distance from the board centre in hex radii (bigger = farther away, more of the cave).
#define AB_CAM_DIST_HEXES 26.0f

// Camera angle above the horizon, in radians (0.96f is about 55 degrees; 1.57f looks straight down).
#define AB_CAM_PITCH 0.96f

// Field of view in degrees (smaller = more zoomed in).
#define AB_CAM_FOV 30.0f

#endif
