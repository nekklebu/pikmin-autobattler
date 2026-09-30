export const meta = {
  name: 'ab-core',
  description: 'Write and test the autobattler rules core: combat, shop, traits and data, bots and rounds, simulator, balance, review',
  whenToUse: 'Once, to write src/autobattler/ab_*.cpp against include/autobattler/ab_core.h (see docs/autobattler/PLAN.md)',
  phases: [
    { title: 'Modules', detail: 'combat, shop, traits and data in parallel', model: 'sonnet' },
    { title: 'Game', detail: 'bots, rounds, whole-game simulator', model: 'sonnet' },
    { title: 'Balance', detail: 'tune the data against the targets with sim', model: 'sonnet' },
    { title: 'Review', detail: 'determinism, spec and compiler check', model: 'sonnet' },
  ],
}

// args: { mwcc: false } when Phase 0 found the Metrowerks compiler can't be downloaded here.
const MWCC = !(args && args.mwcc === false)

const RESULT = {
  type: 'object',
  properties: {
    files: { type: 'array', items: { type: 'string' } },
    testsPass: { type: 'boolean' },
    mwccOk: { type: 'boolean' },
    headerChanges: { type: 'string', description: 'additions to ab_core.h, or "none"' },
    notes: { type: 'string', description: 'deviations from PLAN.md, open problems, anything the next engineer must know' },
  },
  required: ['files', 'testsPass', 'mwccOk', 'headerChanges', 'notes'],
}

const COMMON = `You are one engineer on the rules core of a TFT-style autobattler inside the Pikmin 2 decomp. Before writing anything, read CLAUDE.md, docs/autobattler/PLAN.md (the rules are section 3) and include/autobattler/ab_core.h (the contract every module shares).

Rules:
- Write only the files you own (listed below). Other engineers may be writing other modules in this same checkout at the same time: never edit their files, and never run git commands that change the tree (no checkout, stash, reset, commit).
- ab_core.h: add declarations only inside your own module's section. Never change existing declarations; if one is truly unworkable, work around it and explain it in headerChanges.
- Plain C++98, integers only (no float or double), no allocation, no standard library in src/ (tests may use <stdio.h> and <string.h>). Never divide a negative number. Initialise everything.
- Match the decomp's style: tabs and braces as in src/autobattler/ab_hex.cpp.
- Tests are plain programs using tests/autobattler/ab_test.h. Build and run with: make -C tests/autobattler <test> && tests/autobattler/<test>. The Makefile already lists the sources each test links. Change only your own test's line, and only if it truly needs another source.
- Before finishing: your tests pass, and python tools/autobattler/mwcc_check.py <your .cpp files> compiles them with the GameCube compiler. If the compiler can't be downloaded, say so in notes and set mwccOk to false.

Reply with the structured result only.`

const MODULES = [
  {
    key: 'combat',
    own: 'src/autobattler/ab_combat.cpp, tests/autobattler/test_combat.cpp',
    task: `Implement the ab_combat.cpp section of ab_core.h exactly as PLAN.md section 3 "Combat" describes, including every AbilityKind and the per-tick event stream. Tests use fixture UnitType tables defined in the test (not defaultData()). Cover:
- targeting and retargeting;
- moving toward targets around blockers;
- attack timing and the armor math;
- mana and every ability;
- shields, burn, stun and lifesteal;
- both win conditions and the tick-limit draw;
- the events emitted each tick;
- determinism: the same seed twice gives identical fighter states and event streams.`,
  },
  {
    key: 'shop',
    own: 'src/autobattler/ab_shop.cpp, tests/autobattler/test_shop.cpp',
    task: `Implement the ab_shop.cpp section:
- the kShopOdds, kPoolSize and kXpToNext tables;
- the pool, and shop rolls with the fallback rule;
- reroll;
- buying with 2-star and 3-star merges (a merge can happen even with a full bench);
- selling;
- moving units within the board cap;
- XP and levels;
- round income.
Tests use a fixture Data. Cover:
- each level's odds add up to 100;
- pool accounting: copies are never created or lost across buy, sell and roll;
- merges;
- costs and refunds;
- the board cap;
- every income case.`,
  },
  {
    key: 'traits+data',
    own: 'src/autobattler/ab_traits.cpp, src/autobattler/ab_data.cpp, tests/autobattler/test_traits.cpp',
    task: `Implement the ab_traits.cpp section (traitCounts, traitTier, combatApplyTraits). Write ab_data.cpp: the roster and trait tables from PLAN.md section 4, and defaultData().
- Every enemyId must be a real EEnemyTypeID from include/Game/enemyInfo.h. Write the number, with the enum name in a comment; don't include that header.
- Give each unit an ability that suits what that enemy does in Pikmin 2.
Tests build Combat structs by hand, because ab_combat.cpp is being written in parallel, so don't call combat functions. Cover:
- counting by distinct unit type;
- tiers;
- teamWide versus own-trait bonuses;
- every BonusKind;
- sanity checks over defaultData(): costs are 1-5, traits are valid, thresholds ascend, and stats grow with stars and cost.`,
  },
]

const moduleAgent = m => agent(`${COMMON}\n\nYou own: ${m.own}\n\n${m.task}`,
  { label: `module: ${m.key}`, phase: 'Modules', model: 'sonnet', effort: 'medium', schema: RESULT })

const fixAgent = (m, r, phaseName) => agent(`${COMMON}\n\nYou own: ${m.own}\n\nThe previous engineer on this module finished with failing checks. Their report:\n${JSON.stringify(r, null, 2)}\n\nMake its tests pass and its files compile with mwcc_check.py, changing as little as possible.`,
  { label: `fix: ${m.key}`, phase: phaseName, model: 'sonnet', effort: 'medium', schema: RESULT })

phase('Modules')
const modules = await parallel(MODULES.map(m => async () => {
  let r = await moduleAgent(m)
  if (r && (!r.testsPass || (MWCC && !r.mwccOk))) r = await fixAgent(m, r, 'Modules')
  return r
}))
MODULES.forEach((m, i) => log(`${m.key}: ${modules[i] ? `tests ${modules[i].testsPass ? 'pass' : 'FAIL'}, mwcc ${modules[i].mwccOk ? 'ok' : 'FAIL'}` : 'agent failed'}`))
const broken = MODULES.filter((m, i) => !modules[i] || !modules[i].testsPass)
if (broken.length) {
  return { stoppedAt: 'Modules', broken: broken.map(m => m.key), modules }
}

phase('Game')
const game = await agent(`${COMMON}

You own: src/autobattler/ab_bot.cpp, src/autobattler/ab_game.cpp, tests/autobattler/test_game.cpp, tests/autobattler/sim.cpp

The combat, shop, traits and data modules are done. Their engineers' notes:
${JSON.stringify(modules.map((r, i) => ({ module: MODULES[i].key, headerChanges: r.headerChanges, notes: r.notes })), null, 2)}

1. Implement the ab_bot.cpp and ab_game.cpp sections as PLAN.md section 3 "Rounds" and "Bots" describe.
2. Add to the ab_game.cpp section of ab_core.h the self-play presets, which the in-game arena will use:
   - int selfplayPresetCount();
   - void selfplaySetup(Combat* c, const Data* data, int preset, unsigned int seed); this calls combatInit, adds both sides and applies traits.
   - #define AB_RESULT_FORMAT "AB RESULT preset=%d seed=%u winner=%d ticks=%d alive0=%d alive1=%d hp0=%d hp1=%d\\n"
   Make about 6 presets with 3 to 6 units a side from defaultData(). Start small (3v3 of 1 and 2 costs), then add a few that use abilities, bigger units and traits.
3. Write tests/autobattler/test_game.cpp. Cover:
   - full 8-bot games run to the end for several seeds;
   - the same seed twice gives the same placements and round count;
   - the pool never goes negative and copies are conserved;
   - gold is never negative and the board never exceeds the level.
4. Write tests/autobattler/sim.cpp:
   - "./sim [games] [seed]" plays eight-bot games and prints every metric in PLAN.md "Balance targets", plus per-unit pick and top-4 rates.
   - "./sim fight [seed]" prints one AB_RESULT_FORMAT line per preset (using printf).
5. Run ./sim fight 1 and save its output to docs/autobattler/selfplay_expected.txt. The PC compares the in-game log against this file.`,
  { label: 'game: bots, rounds, sim', phase: 'Game', model: 'sonnet', effort: 'medium', schema: RESULT })
if (!game || !game.testsPass) {
  return { stoppedAt: 'Game', modules, game }
}

phase('Balance')
const BALANCE = {
  type: 'object',
  properties: {
    runs: { type: 'number' },
    metrics: { type: 'string', description: 'the final sim report, trimmed to the target metrics' },
    withinTargets: { type: 'boolean' },
    changes: { type: 'string' },
    testsPass: { type: 'boolean' },
  },
  required: ['runs', 'metrics', 'withinTargets', 'changes', 'testsPass'],
}
const balance = await agent(`${COMMON}

You own the numbers in src/autobattler/ab_data.cpp. You may also make small changes to the bot heuristics in src/autobattler/ab_bot.cpp, and to the presets, if a target can't be reached through the data. Keep the roster's identity: don't remove units or traits.

Tune toward PLAN.md "Balance targets":
- Loop: make -C tests/autobattler sim && tests/autobattler/sim 2000 1, read the report, adjust stats, costs and trait values, repeat. Use at most 8 sim runs. Change a few things at a time and note why.
- Finish with make -C tests/autobattler test passing, and mwcc_check.py passing on the files you changed.
- If you changed anything that affects the presets, regenerate docs/autobattler/selfplay_expected.txt with ./sim fight 1.`,
  { label: 'balance', phase: 'Balance', model: 'sonnet', effort: 'medium', schema: BALANCE })

phase('Review')
const review = await agent(`${COMMON}

You are the reviewer. You own every file under src/autobattler/, include/autobattler/ab_core.h and tests/autobattler/. Every other engineer has finished.

Read the whole core and check:
1. Determinism hazards: floats, uninitialised memory, reads out of bounds, overflow of signed char or short fields, dividing negatives, anything that depends on the compiler or the platform.
2. Spec conformance with PLAN.md section 3. Fix real deviations; for a deliberate improvement, note it in PLAN.md where it applies.
3. Metrowerks compatibility: python tools/autobattler/mwcc_check.py (all files).
4. Test gaps that hide real bugs: add tests for them.
Fix what you find. Finish with make -C tests/autobattler test passing, tests/autobattler/sim 200 7 running cleanly, and mwcc_check.py passing. Put each problem you found and fixed in notes.`,
  { label: 'review', phase: 'Review', model: 'sonnet', effort: 'medium', schema: RESULT })

return { modules, game, balance, review }
