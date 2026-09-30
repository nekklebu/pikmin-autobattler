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
| `ab_bot.cpp` | AI players |
| `ab_game.cpp` | Rounds, PvE creeps, pairings, damage, elimination |

## 3. Game rules

### Board and units
- Combat board 7 columns x 8 rows of hexes, "odd-r" layout. Side 0 holds rows 0-3, side 1 rows
  4-7. Each player places on their own 7x4 half (own row 3 is the front); side 1 is turned 180
  degrees onto the combat board with `hexMirror`.
- A player may field as many units as their level (1-9). The bench holds 9.
- Three copies of a unit at the same star level merge into one of the next level (max 3 stars).
  Rough stat scaling per star: HP and attack x1.8 at 2 stars and x3.24 at 3 stars; ability power
  x1.5 and x2.25.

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

Abilities are described in `ab_core.h` (`AbilityKind`). Breath walks `radius` hexes from the caster
toward the target, each step taking the neighbour closest to the target (first in order on ties).
Leap lands on the free neighbour of the chosen enemy that is closest to the caster.

### Traits (ab_traits)
Count distinct unit types per trait on a side. The highest reached tier applies: tier values
are totals, not cumulative. `teamWide` bonuses go to the whole side, others only to units with
the trait. HP bonuses raise current HP too; haste never takes `attackTicks` below 5.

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
- **Money:** keeps the 10/20/30/40/50 interest breakpoints unless HP is under 40.
- **Levelling by style:**
  - STANDARD: L4 at 2-1, L5 at 2-5, L6 at 3-2, L7 at 4-1, L8 at 5-1; spends everything at 4-1 when HP is under 50.
  - REROLL: L5 by 2-5, then rolls down to 50 gold each round for three-star 1 and 2 costs.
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

About 34 units drawn from Pikmin 2's enemies. Each has one family and one role trait, and an
element where it fits. `enemyId` is its `EEnemyTypeID` (`include/Game/enemyInfo.h`). Suggested
spread; the data author finalises names, stats and abilities:

- **1 cost (8):** Dwarf Red Bulborb, Dwarf Orange Bulborb, Snow Bulborb, Dwarf Bulbear,
  Female Sheargrub, Shearwig, Anode Beetle, Breadbug
- **2 cost (8):** Red Bulborb, Male Sheargrub, Yellow Wollywog, Wollywog, Fiery Dweevil,
  Caustic Dweevil, Anode Dweevil, Hermit Crawmad
- **3 cost (7):** Orange Bulborb, Hairy Bulborb, Fiery Blowhog, Watery Blowhog, Munge Dweevil,
  Armored Cannon Beetle Larva, Antenna Beetle
- **4 cost (6):** Spotty Bulbear, Gatling Groink, Decorated Cannon Beetle, Withering Blowhog,
  Burrowing Snagret, Segmented Crawbster
- **5 cost (5):** Emperor Bulblax, Beady Long Legs, Raging Long Legs, Man-at-Legs, Pileated Snagret

Families: Grub-dog (Bulborbs, Bulbears, Bulblax), Dweevil, Blowhog, Amphituber (Wollywogs),
Mandiblard (Sheargrubs, Shearwig), Beetle, Arachnorb (Long Legs, Man-at-Legs), Snagret,
Crustacean (Crawmad, Crawbster), Breadbug.

Roles: Chomper (melee damage), Bruiser (tank), Spitter (ranged), Bomber (area abilities),
Guardian (shields and heals, team-wide).

Stat scale at 1 star: 1-cost HP about 500-650, attack 40-55; each cost step adds about 15-20%.
Attack every 25-50 ticks, move 10-15 ticks per hex, mana 50-120.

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

_Filled in by the cloud session when it stops: what works, what was measured, what the PC session must check, what it cost._
