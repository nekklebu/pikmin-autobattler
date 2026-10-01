#ifndef _AUTOBATTLER_GAME_ABARENA_H
#define _AUTOBATTLER_GAME_ABARENA_H

// Self-play arena (milestone 1, docs/autobattler/PLAN.md section 5).
//
// Built only with `python configure.py --non-matching --ab-selfplay`, which
// defines AB_SELFPLAY for this library and for the four hooked game files:
//   sysGCU/gameflow.cpp                     every section after the boot logos is the VS section
//   sysGCU/system.cpp                       a crash prints its log at once, without the button sequence
//   plugProjectKandoU/vsGameSection.cpp     boots straight into VGS_Load and swaps VSState for the arena
//   plugProjectYamashitaU/generalEnemyMgr.cpp  registers the preset enemy types and sizes the enemy heap
//
// The arena plays every self-play preset of the rules core with puppeted
// Pikmin 2 enemies and writes AB lines to the log with OSReport. See
// docs/autobattler/arena_notes.md.

namespace Game {
struct GeneralEnemyMgr;
struct VsGameSection;
namespace VsGame {
struct State;
} // namespace VsGame
} // namespace Game

namespace ab {

// VsGameSection::onInit: picks the VS stage and starts the section's FSM in
// VGS_Load with a load type that makes LoadState transit to the arena.
void arenaBoot(::Game::VsGameSection* section);

// VsGame::FSM::init: the arena state. It takes the id VGS_VS, the slot of the
// VSState that the stock game never enters.
::Game::VsGame::State* arenaCreateState();

// GeneralEnemyMgr::allocateEnemys, before the heap is made: replaces the VS
// enemy counts with the enemy types of the self-play preset about to be played
// (each preset gets its own floor load) and returns the heap size to use
// (heapSize when nothing changes).
int arenaPrepareEnemies(::Game::GeneralEnemyMgr* mgr, int heapSize);

// GeneralEnemyMgr::allocateEnemys, after every enemy manager is made: logs
// the heap use and gives the unused part of the enemy heap back.
void arenaEnemiesAllocated(::Game::GeneralEnemyMgr* mgr);

} // namespace ab

#endif
