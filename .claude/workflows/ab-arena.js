export const meta = {
  name: 'ab-arena',
  description: 'Write the in-game self-play arena: puppeted Pikmin 2 enemies acting out rules-core fights, logging AB RESULT lines',
  whenToUse: 'After ab-map and ab-core are done (see docs/autobattler/PLAN.md, milestone 1)',
  phases: [
    { title: 'Build', detail: 'one engineer writes the arena and its hooks', model: 'sonnet' },
    { title: 'Review', detail: 'crash review and the PC checklist', model: 'sonnet' },
  ],
}

const RESULT = {
  type: 'object',
  properties: {
    files: { type: 'array', items: { type: 'string' } },
    mwccOk: { type: 'boolean' },
    risks: { type: 'string', description: 'what might fail on the first boot, most likely first' },
    notes: { type: 'string' },
  },
  required: ['files', 'mwccOk', 'risks', 'notes'],
}

const CONTEXT = `You are writing engine glue for a TFT-style autobattler inside the Pikmin 2 decomp (C++, Metrowerks, GameCube). Read, in this order:
- CLAUDE.md
- docs/autobattler/PLAN.md, sections 2 and 5
- docs/autobattler/engine_map.md, which says how the engine works
- include/autobattler/ab_core.h, the rules core: already written and tested, so don't change its rules

Nobody can run the game here: there is no disc and no Dolphin. The first boot happens on the owner's PC. So:
- Build only from what engine_map.md and the code show.
- Prefer the simplest, least invasive hooks.
- Never crash on a problem you can detect: log it with OSReport and skip that unit.
- Compile-check every new or changed file with python tools/autobattler/mwcc_check.py <files>. It uses the autobattler library's flags; for a hook in an existing game file that's still a good syntax and type check.`

phase('Build')
const build = await agent(`${CONTEXT}

Build milestone 1, the self-play arena, enabled only when the game is built with python configure.py --non-matching --ab-selfplay.

1. configure.py:
   - Add the --ab-selfplay option. It adds -DAB_SELFPLAY to the autobattlerU library and to any library whose file you hook.
   - Add your new files to the autobattlerU library's objects and to link_order_callback.
   - Without the option, the build must be exactly what it is today.
2. Hooks: the smallest hooks, all inside #ifdef AB_SELFPLAY, that boot straight into a suitable arena from engine_map.md (a VS stage or an open cave floor) and call our code at setup and every frame.
3. The arena itself goes in src/autobattler/game/abArena.cpp, plus any other files you need, with headers in include/autobattler/game/. For each preset 0 .. selfplayPresetCount()-1, with seed 1:
   a. Call selfplaySetup(&combat, defaultData(), preset, 1).
   b. Make sure every unit type's enemy manager and resources are available. Spawn one puppet per fighter at its hex's centre, with a hex size that fits the arena, on the ground. Spawn side 1 facing side 0. Turn off the enemies' own AI, attacks and physics.
   c. Step the combat at 30 ticks per second from the frame loop. Turn its events into motion:
      - EV_MOVE: walk animation, gliding between hex centres over the event's ticks;
      - EV_ATTACK and EV_CAST: attack animation, facing the target;
      - EV_DAMAGE: a hit flash;
      - EV_DIE: the normal death.
   d. On EV_END, OSReport AB_RESULT_FORMAT. hp0 and hp1 are each side's total surviving HP.
   e. Hold for 3 seconds, remove the puppets and go to the next preset. After the last one, OSReport "AB SELFPLAY DONE\\n".
   Log every step that could fail, for example "AB SPAWN FAIL preset=%d type=%d enemyId=%d\\n", so the PC log shows exactly where a boot went wrong.
4. Fix the camera over the board so the whole fight is visible.
5. Leave out Olimar controls and menus: that's a later milestone.

Reply with the structured result. In risks, list what is most likely to break on the first boot, most likely first.`,
  { label: 'arena', phase: 'Build', model: 'sonnet', effort: 'high', schema: RESULT })
if (!build) return { stoppedAt: 'Build' }

phase('Review')
const review = await agent(`${CONTEXT}

You are the reviewer. The self-play arena has just been written. Its engineer's report:
${JSON.stringify(build, null, 2)}

1. Review every file in that report against engine_map.md and the engine code it calls. Look for:
   - null managers and missing resources;
   - wrong animation indices;
   - state-machine misuse;
   - heap exhaustion;
   - use after free when puppets are removed;
   - hooks that also run in normal builds (everything must be inside AB_SELFPLAY);
   - the game's own RNG being advanced.
   Fix real problems, then run mwcc_check.py on every changed file.
2. Write docs/autobattler/pc_checklist.md for the session on the owner's PC:
   - the exact commands to configure, build and install (see CLAUDE.md);
   - that Dolphin's log must capture OSReport (the Logger window, or Logger.ini with OSREPORT on, writing to the log file);
   - what should appear on screen;
   - the log lines to expect, and that the AB RESULT lines must match docs/autobattler/selfplay_expected.txt.
3. Write tools/autobattler/compare_selfplay.py <dolphin.log>. It pulls the AB lines out of the log, compares the AB RESULT lines with selfplay_expected.txt, and prints any spawn failures. Python standard library only.

Reply with the structured result. In risks, put what the PC session should check first.`,
  { label: 'arena review', phase: 'Review', model: 'sonnet', effort: 'medium', schema: RESULT })

return { build, review }
