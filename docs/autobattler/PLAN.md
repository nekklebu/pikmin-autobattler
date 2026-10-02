# Autobattler plan

A TFT-style autobattler inside Pikmin 2. Eight players (you and seven bots) draft Pikmin 2
enemies from a shared shop, place them on a hex board, and watch them fight on their own. Olimar
is your tactician on the board.

## 1. What runs where

| Where | What it can do | What it can't |
| --- | --- | --- |
| Cloud session | Write code, run native tests and headless simulations with host g++, compile-check with the real Metrowerks compiler (`tools/autobattler/mwcc_check.py`) | Link the game (needs `main.dol` from the disc), run Dolphin |
| Owner's PC | Full build, install into `disc/`, boot in Dolphin, read Dolphin's log | Nothing is committed from here except code |
| Owner | Playtest: visuals, animation, camera, menus, balance feel | |

Nothing from the disc is ever committed (see CLAUDE.md).

## 2. Architecture

```
include/autobattler/ab_core.h    the contract: every type and function of the rules core
src/autobattler/ab_*.cpp         the rules core (no GameCube code, integers only)
src/autobattler/game/*.cpp       engine glue (later): arena, puppets, controls, menus
tests/autobattler/               native tests (test_*.cpp), the whole-game simulator (sim.cpp)
tools/autobattler/               mwcc_check.py, PC helper scripts
```

- **The rules core decides everything.** Combat, shop, economy, traits and bots live in plain
  C++98 with integers only, so the same seed gives the same result natively and on the
  GameCube. That makes the native simulator a faithful model of the game.
- **The engine only shows it.** In a fight, the core is stepped at 30 ticks per second; each tick
  it emits events (move, attack, damage, cast, die). The glue turns those into Pikmin 2 enemy
  models walking, playing attack animations and dying. Pikmin 2's own enemy AI is switched off
  for our units: they are puppets.
- **Determinism is a test.** The in-game self-play mode prints `AB RESULT ...` lines to the log;
  the native `sim fight <seed>` prints the same line for the same seed. They must match.

Module ownership (one owner per file; add to `ab_core.h` only inside your own section):

| File | Owns |
| --- | --- |
| `ab_rng.cpp`, `ab_hex.cpp` | Done (verified). RNG and the hex board |
| `ab_combat.cpp` | Fighter setup, the tick loop, targeting, movement, attacks, abilities, events |
| `ab_traits.cpp` | Trait counting, tiers, applying bonuses to fighters |
| `ab_data.cpp` | The roster (`UnitType` table) and trait table (`TraitDef`), `defaultData()` |
| `ab_shop.cpp` | Pool, shop odds, buying, selling, star-ups, XP and levels, income |
| `ab_bot.cpp` | The sim's test players (greedy, scripted); see `ROGUELITE.md` |
| `ab_game.cpp` | The roguelite run: acts, enemy comps, lives, relics, shop phase; the self-play presets |

## 3. Game rules

The multiplayer rules in this section (rounds, pairings, bots, balance targets) are being
replaced by `ROGUELITE.md`. The combat, shop, traits and data rules below still apply.

### Board and units
- Combat board 7 columns x 8 rows of hexes, "odd-r" layout. Side 0 holds rows 0-3, side 1 rows
  4-7. Each player places on their own 7x4 half (own row 3 is the front); side 1 is turned 180
  degrees onto the combat board with `hexMirror`.
- A player may field as many units as their level (1-9). The bench holds 9.
- Three copies of a unit at the same star level merge into one of the next level (max 3 stars).
  Stat scaling per star: HP x1.72 at 2 stars and x3.12 at 3 stars; attack x1.5 and x2.3;
  ability power x1.5 and x2.2.

### Combat (ab_combat)
One tick = 1/30 s. The limit is `COMBAT_TICK_LIMIT` (45 s); reaching it is a draw (`winner = 2`).
Each tick, for every alive fighter in index order:
1. **Burn** deals `burnPerTick` (fire, ignores armor) while `burnTicks > 0`.
2. **Shield** expires when `shieldTicks` reaches 0.
3. **Stunned** fighters only count down `stunTicks`.
4. **Moving** fighters (`moveCd > 0`) only count down; they act when they arrive.
5. **Target**: keep the current target while it lives and is in range; otherwise take the
   nearest alive enemy by hex distance (ties: lowest index).
6. **Cast** when `mana >= manaMax` and the unit has an ability: resolve it, emit `EV_CAST`, mana to 0.
7. **Attack** when the target is in range and `attackCd == 0`: damage = attack, then
   `attackCd = attackTicks`, +10 mana. `attackCd` counts down every tick.
8. **Move** otherwise: `hexStepToward` around every other living fighter's hex, emit `EV_MOVE`,
   `moveCd = moveTicks`. The fighter holds its new hex at once; the engine animates the walk.

Damage: `amount * 100 / (100 + armor)`, then `* (100 - resist[element]) / 100` (resist capped at 80),
shields absorb first, the target gains 5 mana (capped at `manaMax`), lifesteal heals the
attacker. At 0 HP: `EV_DIE`. After every fighter has acted, a side with no fighters left loses
(both empty is a draw), and `EV_END` is emitted.

Conventions the list above leaves open (all in `ab_combat.cpp`):
- A hit never does less than 1 damage, however high the armor or resist.
- A cast ends the fighter's turn. Strike, breath, blast, stun, heal, shield and burn wait (mana
  stays full) until the target is in attack range; slam waits for an enemy within its radius;
  leap waits for an enemy within its radius and a free hex beside it.
- `attackCd` counts down at the start of every turn, including stunned and moving ones. A move of
  N ticks puts the fighter back to work N ticks later; a stun of N ticks skips N turns.
- Events carry the index of the tick that made them (the first step is tick 0). A draw by the
  tick limit ends with `Combat::tick == COMBAT_TICK_LIMIT`.
- The combat never draws from `Combat::rng`: ties break by index or neighbour order.
- Shields refresh rather than stack: a new shield only replaces a smaller one.
- Shield and heal teams can out-heal a weak attacker for the full 45 s (the draws `sim` counts).
  That is a balance matter for the data, not a stuck fight: nobody ends up unable to reach a target.

Abilities are described in `ab_core.h` (`AbilityKind`). Breath walks `radius` hexes from the caster
toward the target, each step taking the neighbour closest to the target (first in order on ties).
Leap lands on the free neighbour of the chosen enemy that is closest to the caster.

### Traits (ab_traits)
Count distinct unit types per trait on a side. The highest reached tier applies: tier values
are totals, not cumulative. `teamWide` bonuses go to the whole side, others only to units with
the trait. HP bonuses raise current HP too; haste never takes `attackTicks` below 5.

Two kinds of trait share the table (`TraitDef`):
- **Roles** (Chomper, Bruiser, Spitter, Bomber, Guardian) give a stat bonus: `bonus` and
  `values[tier]`, as before.
- **Families** give a mechanic: `effect` (an `EffectKind`) and `params[tier][4]`, whose meaning
  depends on the effect. `combatApplyTraits` copies the tier's numbers into `Fighter::fx`
  (`FamilyFx`) and `ab_combat.cpp` plays them through a few hooks (on hit, on kill, on death,
  below half hp, on cast, first attack, start of fight). The combat stays free of rng and
  deterministic. Death explosions nest at most 3 deep, so nothing can loop.

Family mechanics (`params`; all percents are integers; tiers are by distinct unit types):

| Family | Tiers | Mechanic |
| --- | --- | --- |
| Grub-dog | 2 / 4 / 6 | DEVOUR: a kill heals 12 / 18 / 26% of max hp and gives +6 / 9 / 13% attack (of the current attack) for the rest of the fight, at most 5 / 8 / 10 kills stack (the heal always works). |
| Bulbear | 1 / 2 / 3 | RAGE: once, below 50% hp the attack cooldown is cut by 25 / 40 / 55% and damage taken by 16 / 30 / 42%. |
| Dweevil | 1 / 2 / 3 | VOLATILE: on death it explodes for 120 / 200 / 320% of its attack (its own element, armor and resist apply) to every enemy within 1 / 1 / 2 hexes. Explosions that kill a volatile enemy chain, at most 3 deep. |
| Blowhog | 1 / 2 / 3 | BREATH: its ability reaches +1 / +1 / +2 hexes (a breath line runs straight on past its target; slam, blast, shield and leap radii grow), and each enemy a damaging ability hits burns for 30 / 60 / 90% of the ability power over 60 / 75 / 90 ticks and is slowed 15 / 25 / 35% (attack and move cooldowns) for the same time. |
| Amphituber | 1 / 2 | BOUNCE: slam, blast and strike repeat 1 / 2 times at 60 / 70% power on the nearest enemy not yet hit (measured from the last centre); slam and blast hit every unhit enemy within their radius of the new centre. |
| Mandiblard | 1 / 2 / 3 | SWARM: +6% attack, plus 20 / 26 / 32% for every other Mandiblard type on the board; at 3 types the first attack also gets +60% (ambush). |
| Beetle | 1 / 2 / 3 | SHELL: ignores the first 1 / 2 / 3 hits (attacks, abilities and explosions; burn passes through), then the shell is gone. A swallowed hit gives no mana. |
| Arachnorb | 1 / 2 / 3 | STOMP: an attack also hits the hexes around its target for 20 / 32 / 45% of the attack; from tier 2 it also pushes the target and those enemies one hex straight back (onto the free neighbour that is farthest from the attacker) and they lose 3 ticks. |
| Snagret | 1 / 2 | AMBUSH: a hit that leaves an enemy under 10 / 16% of its max hp kills it; the first attack gets +40 / 80%. |
| Crustacean | 1 / 2 / 3 | PINCH: every hit strips 2 / 3 / 4 armor (never below 0) from the target, at most 8 / 15 / 22 per target. |
| Breadbug | 1 / 2 / 3 | HOARD (economy, run layer only): +1 / 2 / 2 gold for each combat won and +1 / 2 / 3 on the interest cap, counted on the units on the board. There is no combat effect. |

The in-combat mechanics add two event kinds (appended to `EventKind`): `EV_EXPLODE` (a dead
Dweevil blows up) and `EV_PROC` (a mechanic fired; `value` is a `ProcKind`). A viewer may ignore
them: hp, positions and deaths still arrive through the old events (a push is an `EV_MOVE`).

### Shop and economy (ab_shop)
- Copies per unit type by cost: 29 / 22 / 18 / 12 / 10.
- Shop odds per level, costs 1-5 (percent): L1 100/0/0/0/0, L2 100/0/0/0/0, L3 75/25/0/0/0,
  L4 55/30/15/0/0, L5 45/33/20/2/0, L6 30/40/25/5/0, L7 19/30/40/10/1, L8 18/25/32/22/3,
  L9 10/20/25/35/10. A slot rolls a cost by odds, then a unit of that cost weighted by copies
  left; if that cost is empty, it falls back to the nearest cheaper cost with copies left.
- Reroll 2 gold. XP: 4 gold for 4 XP, plus 2 free XP every planning phase from round 1-2 on.
  XP to next level from L1: 2, 2, 6, 10, 20, 36, 48, 72.
- Income: base 2/3/4 for rounds 1-1/1-2/1-3, then 5. Interest 1 per 10 gold held, max 5. Streak
  bonus (wins or losses): 2-3 in a row +1, 4 +2, 5 or more +3.
- Selling refunds `cost * 3^(stars-1)` gold and returns that many copies to the pool. A locked
  shop is kept for one round.

### Rounds (ab_game)
- Stage 1: rounds 1-1 to 1-3 are PvE against Bulborb creeps. Every player starts with a random
  free 1-cost unit on the bench.
- Stage 2 onward: rounds 1-6 are PvP, round 7 is PvE (creeps grow each stage). No carousel yet.
- Winning a PvE round gives 2 gold and a random 1 or 2 cost unit (if the bench has room); losing
  one costs 2 HP.
- PvP loser loses `stageDamage[stage] + sum of stars of the winner's survivors` HP, where
  stageDamage is 0, 2, 5, 8, 10, 12, 17 for stages 1-7 and 150 from stage 8 on. A draw hurts both.
- Pairings are a seeded shuffle of living players that avoids last round's opponent when
  possible. With an odd count, one player fights a ghost copy of another (the ghost takes no damage).
- Each combat's seed mixes the game seed, round number and both players. A pairing's combat
  runs once and both players get its result.
- At 0 HP a player is out: placement is the number of players still alive plus one, their units
  go back to the pool. Last one standing is first. The game ends at the latest by stage 9.

### Bots (ab_bot)
Every bot uses `Game::rng` only, so games replay exactly.
- **Buying:** pairs and triples first, then units that grow its two strongest traits.
- **Money:** keeps the 10/20/30/40/50 interest breakpoints unless HP is under 50 (every style; see
  the thresholds below).
- **Levelling by style:**
  - STANDARD: L4 at 2-1, L5 at 2-5, L6 at 3-2, L7 at 4-1, L8 at 5-1, L9 at 6-1. Rolls down to 50
    gold each round. Spends everything below 50 HP, and from 4-1 below 60 HP.
  - REROLL: the same levels as STANDARD but no L4 step. From level 5 it rolls down to 50 gold each
    round, keeping 30 gold when buying units that only grow a trait at level 5-6, and buys 1 and 2
    costs for three-stars.
  - FAST8: saves to 50, levels with the surplus, L8 at 4-2, then rolls at L8.
- **Placing:** fields its strongest units up to the cap. Melee units go in the front row, range 2
  in row 2, longer range in the back row, filling from the centre out.

### Balance targets (checked with `sim`)
Over 2000 eight-bot games:
- **Game length:** a game lasts 28-42 rounds.
- **Fight length:** the average fight lasts 12-25 s; under 5% of fights are draws.
- **Bot styles:** each style's average placement is between 4.0 and 5.0.
- **Traits:** each trait that is active on a final board reaches the top 4 36-64% of the time.
- **Units:** no unit sits on more than 60% of the top-4 final boards.
- **Star levels:** a 3-star 1-cost beats a 1-star 4-cost of similar role 35-65% of the time.

## 4. Roster (ab_data)

34 units drawn from Pikmin 2's enemies. Each has a family trait and a role trait, and some a third
trait (a second family or Breadbug). An element is set where it fits. `enemyId` is its
`EEnemyTypeID` (`include/Game/enemyInfo.h`). The balance pass moved some units between costs, so
this is the shipped spread (names and stats are in `ab_data.cpp`):

- **1 cost (6):** Dwarf Red Bulborb, Dwarf Orange Bulborb, Dwarf Bulbear, Female Sheargrub,
  Anode Beetle, Hermit Crawmad
- **2 cost (8):** Breadbug, Red Bulborb, Fiery Dweevil, Caustic Dweevil, Fiery Blowhog, Antenna
  Beetle, Gatling Groink, Burrowing Snagret
- **3 cost (8):** Snow Bulborb, Shearwig, Yellow Wollywog, Anode Dweevil, Watery Blowhog, Beady
  Long Legs, Man-at-Legs, Pileated Snagret
- **4 cost (7):** Male Sheargrub, Wollywog, Orange Bulborb, Hairy Bulborb, Munge Dweevil,
  Armored Cannon Beetle Larva, Spotty Bulbear
- **5 cost (5):** Decorated Cannon Beetle, Withering Blowhog, Segmented Crawbster, Emperor
  Bulblax, Raging Long Legs

Families (11 traits), each with a mechanic (section 3, "Traits"): Grub-dog (the Bulborbs; devour),
Bulbear (rage), Dweevil (volatile explosion), Blowhog (breath reach and burn/slow), Amphituber (Wollywogs;
bounce), Mandiblard (Sheargrubs, Shearwig; swarm), Beetle (shell), Arachnorb (Long Legs, Man-at-Legs, Groink;
stomp), Snagret (ambush execute), Crustacean (Crawmad, Crawbster, Larva, Antenna Beetle; pinch), Breadbug
(Breadbug, plus Shearwig and Fiery Blowhog as a third trait; hoard, a run-layer economy bonus).
Bulbear is its own trait: Dwarf Bulbear, Spotty Bulbear, Emperor Bulblax and Dwarf Orange Bulborb
carry it. Some units carry a third trait: Dwarf Orange Bulborb (Bulbear), Shearwig and Fiery
Blowhog (Breadbug), Armored Cannon Beetle Larva and Antenna Beetle (Crustacean).

Roles (5 traits): Chomper (melee damage, attack), Bruiser (tank, HP), Spitter (ranged, haste),
Bomber (area abilities, ability power), Guardian (shields and heals, team-wide armor).

Stat scale at 1 star: 1-cost HP about 590-775 (Grub-dog units about 10% more HP and attack), attack 53-75. Each cost step multiplies HP by about
x1.42 and attack by about x1.38, so a 3-star 1-cost roughly matches a 1-star 4-cost. Stars scale HP
x1.72 and x3.12, attack x1.5 and x2.3, ability power x1.5 and x2.2. Attack every 26-44 ticks, move
10-15 ticks per hex, mana 60-105. `tests/autobattler/test_traits.cpp` checks these ratios and the
per-cost counts.

Units whose spawning is doubtful are left out on purpose: hazards, plants, eggs, Candypop Buds,
stationary bosses (Empress Bulblax), and anything marked "crashes" in `enemyInfo.h`. Big models
(Emperor Bulblax, Long Legs) may need scaling down to fit a hex; the arena phase checks.

## 5. Engine glue milestones

1. **Self-play arena (this cloud session writes it).** A debug mode, enabled at build time,
   that loads an arena, spawns two teams of puppeted enemies from a core `Combat`, animates
   them from its events, and prints `AB RESULT` lines to the log. No controller needed.
2. **Olimar as tactician (later).** Walk the board and bench, throw to place, whistle to recall.
3. **Shop, bench and trait menus (later).** Built from Pikmin 2's own screens and counters.
4. **Units from other games (later).** One source game at a time, with a model converter.

## 6. Cloud session runbook

Work on one branch and commit and push to `origin` after each phase. Keep a running cost log in
`docs/autobattler/COSTS.md`: tokens per workflow from each workflow's result.

**Phase 0 (main loop, no agents).** Check the tools:
- `make -C tests/autobattler test_hex && tests/autobattler/test_hex` must pass.
- `python tools/autobattler/mwcc_check.py` compiles every file.

If the compiler download is blocked, carry on with native tests only and say so in the handoff.

**Phase 1: the `ab-map` and `ab-core` workflows.** They are independent, so run both at once.
- `ab-map` (4 read-only Sonnet researchers and a Haiku writer) produces
  `docs/autobattler/engine_map.md`: how to spawn and puppet enemies, sections and arenas, input
  and HUD, logging, heaps.
- `ab-core` builds the whole rules core:
  - Three Sonnet agents in parallel write combat, shop, and traits plus data.
  - Then one agent writes the bots, the game rounds and the simulator.
  - Then one balance agent tunes the data against the targets.
  - Then one reviewer checks it.
- The gate: `make test` passes, `sim` runs 2000 games without trouble, and `mwcc_check.py`
  compiles everything.

**Phase 2: the `ab-arena` workflow**, after both of the above:
- One Sonnet agent at high effort writes the self-play arena from `engine_map.md`.
- A second agent reviews it and writes `docs/autobattler/pc_checklist.md`: the exact build and
  boot steps on the PC, and the `AB RESULT` lines to expect.

**Stop there.** The arena must be booted on the PC before any controls or menus are built on
top of it. Finish with a handoff at the end of this file:
- what works,
- what was measured,
- what the PC session has to check,
- what it cost.

Cost rules:
- Sonnet for all writing; Haiku for pure merging.
- Run agents in parallel only when they own different files (the workflows already do this).
- One agent per file owner, with no worktrees.
- If a workflow fails, read its journal and resume rather than re-running it.

## 7. Handoff

Status at the end of the cloud session (see `TODO.md` for what to do next):

- **Built and tested natively:** the rules core (combat, shop, traits with real family mechanics, the
  34-unit roster), and the single-player roguelite run layer (`ROGUELITE.md`). 5 test programs,
  about 510,000 checks, 0 failures; the sim (`tests/autobattler/sim 2000 1 3`) is in band.
- **Self-play arena:** booted and checked on the owner's PC; results match `selfplay_expected.txt`;
  puppet scaling and size classes work. Music, sounds and effects were added last and have not been
  run. The Metrowerks compiler never ran on the core in the cloud; a local `mwcc_check.py` run is the
  first thing to do.
- **Owner tooling:** `tools/autobattler/build_arena.py` (build and install in one command),
  `tools/autobattler/tune.py` and `include/autobattler/game/abTuning.h` (values to tweak), and
  `OWNER_GUIDE.md`.
- **Docs:** `ROGUELITE.md` (design), `TACTICIAN.md` (placement, previews, audio), `TODO.md` (next steps),
  `engine_map.md`, `audio_fx_map.md`, `arena_notes.md`, `pc_checklist.md`, `COSTS.md`.
- **Cost:** about 4.4 million subagent tokens (Opus 1.4 M, Sonnet 2.8 M, Haiku 0.1 M); per-run numbers
  in `COSTS.md`. The saved workflows in `.claude/workflows/` were never run by a workflow runner: each was
  followed by hand with subagents.
