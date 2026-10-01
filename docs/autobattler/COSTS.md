# Measured costs

One line per workflow or agent run, so later plans can be priced from real numbers.

| Date | Run | Model | Agents | Tokens | Notes |
| --- | --- | --- | --- | --- | --- |
| 2026-09-30 | Phase 0 (main loop) | Sonnet | 0 | not measured | `test_hex` passes (7724 checks). `mwcc_check.py` fails: network policy denies `files.decomp.dev` (403), so the compiler can't be downloaded. Phase 1 runs `ab-core` with `{mwcc: false}`; compile checks are native only. |
| 2026-09-30 | ab-map: researchers | Sonnet (Explore) | 4 | 807,434 | Enemies 279k, Sections and arenas 243k, Controls and HUD 168k, Infrastructure 117k. Wall time 3.3-8.2 min each, run in parallel. Run by hand with the Agent tool: this session has no workflow runner, so the scripts in `.claude/workflows/` were followed step by step. |
| 2026-09-30 | ab-map: writer | Haiku | 1 | 104,936 | Wrote `engine_map.md` (557 lines) from the four notes. Most of the tokens went into reading and re-emitting ~540 lines of notes. |
| 2026-09-30 | ab-core: modules | Sonnet | 3 | 375,338 | combat 158.5k (10.9 min), shop 102.2k (3.8 min), traits+data 114.6k (4.8 min). All passed first time, no fix agents. |
| 2026-09-30 | ab-core: game | Sonnet | 1 | 170,327 | Bots, rounds, sim, presets (9.5 min). 5 tests pass, sim 2000 games runs in seconds. First sim: most balance targets OUT (handed to the balance agent). |
| 2026-09-30 | ab-core: balance | Sonnet | 1 | 257,074 | 8 sim runs (19 min). Measured by me afterwards on the committed config (`sim 2000 1`): traits, bot styles, units and star check in band; game length 26.4 (target 28-42) and draws 5.7% (target under 5%) still out. The agent never simulated its final config, so the re-measure was needed. Game length is a multiplayer-only target and goes away with the roguelite rework. |
| 2026-09-30 | ab-core: review | Sonnet | 1 | 163,035 | Scoped to the modules that survive the roguelite rework (6.0 min). Fixed negative-division and out-of-bounds cases in `ab_hex`/`ab_shop`, added layout and off-board tests, refreshed PLAN.md. Draws (5.7%) traced to heal/shield attrition, not a combat bug: a data matter. mwcc not run. |
| 2026-09-30 | ab-arena: build | Opus | 1 | 489,857 | Arena (1037 lines) plus hooks in gameflow, vsGameSection, generalEnemyMgr, configure.py (27 min, 170 tool calls). mwcc not run: type-checked against the real decomp headers with host g++ instead. Default (non `--ab-selfplay`) configure data verified identical to HEAD. |
| 2026-09-30 | roguelite rework | Sonnet | 1 | 394,251 | Replaced the 8-player game layer with the single-player run layer: data tables, enemy generation, Run API, greedy and scripted players, sim, 306k-check test (30 min, 62 tool calls). 8 tuning runs. I re-measured the committed tree: all sim targets in band at 3 acts. |
| 2026-10-01 | ab-arena: review | Opus | 1 | 330,259 | Reworked enemy loading to one preset at a time (floor reload between presets), crash-screen bypass and diagnostics under AB_SELFPLAY, wrote `pc_checklist.md` and `compare_selfplay.py` (20 min, 129 tool calls). Re-checked against the rework's HEAD. |

Totals (subagent tokens only, from each agent's result; the main loop is not counted): 3,092,511 tokens across 12 agents. Opus 820,116 (arena build and review), Sonnet 2,167,459 (7 modules and later stages, 4 map researchers), Haiku 104,936 (map writer).
| 2026-10-01 | family mechanics | Sonnet | 1 | 304,101 | 11 families rebuilt as data-driven mechanics (devour, rage, volatile, breath, bounce, swarm, shell, stomp, ambush, pinch, hoard), 18.8 min. Tests pass (307k game checks). Balance NOT in band when shipped (greedy 40.6%, scripted 7.0%, combat 11.6 s, 5 traits out): follow-up rebalance pass. |
| 2026-10-01 | rebalance after families | Sonnet | 1 | 102,953 | 3 sim runs (2.5 min): global unit HP x1.2, Grub-dog units +10%, Guardian values and Antenna Beetle trimmed, act 2-3 budgets -4%. I re-measured: all bands in (greedy 64.0%, scripted 16.7%, combat 12.7 s, draws 0.4%). |
