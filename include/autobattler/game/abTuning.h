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

// ---- Sound -----------------------------------------------------------------
// Every switch is 1 = on, 0 = off. The log shows what played: AB MUSIC, AB SFX lines.

// 1: the VS battle music from the start of every fight until it ends. Starting it also opens the
// game's world-sound gate, which the enemies' own death and ghost sounds need to be heard.
#define AB_MUSIC 1

// 1: the win / defeat / draw jingle at the end of each fight (stops the music first).
#define AB_JINGLES 1

// 1: a sound for each combat event (fight start, hit, ability, heal, shield, stun, explosion, death,
// shell, family mechanics). The sounds themselves are the AB_SE_ numbers below.
#define AB_SFX 1

// 1: event sounds are flat (no position, always the same loudness). 0: placed at the unit, panned and
// fainter with distance from the game's own camera (needs AB_MUSIC for the sound gate).
#define AB_SFX_2D 1

// Loudness of the event sounds, 0.0f (silent) to 1.0f (normal). Music is not affected.
#define AB_SFX_VOLUME 1.0f

// At least this many frames (30 per second) between two hit sounds, so a big fight doesn't rattle.
#define AB_SFX_GAP 3

// Experimental, 0 = off: the enemies' own animation sounds (footsteps, roars) for ordinary
// enemies (bosses never). May also bring in extra music layers.
#define AB_ENEMY_SOUNDS 0

// Which sound each event plays: decimal sound ids from include/SoundID.h (the hex value written in
// decimal; the comment says which one it is now). 0 = no sound for that event. Only short one-shot
// sounds work (their hex id has 0x800 set, e.g. 0x18xx, 0x28xx, 0x58xx); others are skipped and logged.
#define AB_SE_START 6182    // 0x1826 PSSE_READYGO_BATTLE_COME (fight start)
#define AB_SE_HIT 10248     // 0x2808 PSSE_PK_SE_ATTACKHIT (an attack lands)
#define AB_SE_CAST 22536    // 0x5808 PSSE_EN_BOMB_START (an ability is cast)
#define AB_SE_HEAL 6184     // 0x1828 PSSE_SY_PIKI_INCREMENT (a heal)
#define AB_SE_SHIELD 6272   // 0x1880 PSSE_SY_EQUIP_SPLAY (a shield)
#define AB_SE_STUN 22706    // 0x58B2 PSSE_EN_DOPING_FLICK_LAST (a stun)
#define AB_SE_EXPLODE 22528 // 0x5800 PSSE_PK_SE_BOMB (a death explosion)
#define AB_SE_DIE 22539     // 0x580B PSSE_EN_ENEMY_FATAL_HIT (a death; flat copy of the game's own, only with AB_SFX_2D 1)
#define AB_SE_SHELL 22635   // 0x586B PSSE_EN_ROCK_BREAK (a shell eats a hit)
#define AB_SE_PROC 6146     // 0x1802 PSSE_SY_MENU_CURSOR (any other family mechanic)

// ---- Effects ---------------------------------------------------------------

// 1: particle effects at the units: explosions, hit sparks, electric zaps, poison puffs, heal sparkles.
#define AB_FX 1

// Size of every particle effect (1.0f = normal for the hex size, 2.0f = twice as big).
#define AB_FX_SCALE 1.0f

// Experimental, 0 = off: stun stars and burn flames that follow a unit while the status lasts.
#define AB_FX_STATIC 0

// 1: a blue wire ball around every unit that holds a shield.
#define AB_SHIELD_RINGS 1

// 1: a word pops up over a unit when something happens to it (SHELL, DEVOUR, RAGE, STUN, ...).
#define AB_PROC_LABELS 1

// 1: a short white flash over the screen when a fight ends.
#define AB_END_FLASH 1

#endif
