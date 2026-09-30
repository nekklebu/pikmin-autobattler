# Roguelite mode (draft, not built)

Direction from the owner: a single-player, stage-based roguelite against AI team comps, in the
spirit of Slay the Spire or a guild runner, instead of the 8-player TFT lobby that `PLAN.md`
section 3 describes. This file records the design so far. Items marked **Assumption** are my
reading of what was said and need the owner's yes or no. Items marked **Open** are undecided.

Status: nothing here is implemented. `ab_game.cpp`, `ab_bot.cpp`, `sim.cpp` and `test_game.cpp`
still implement the 8-player game. When this is approved it replaces `PLAN.md` section 3
"Rounds" and "Bots" and most of "Balance targets".

## What stays and what changes

| Part | Fate |
| --- | --- |
| `ab_hex`, `ab_rng`, `ab_combat`, `ab_traits`, `ab_data` | Stay. Nothing in them knows about other players |
| `ab_shop` | Stays. Buying, selling, star-ups, XP, levels and rerolls all still apply. Income rules change (below) |
| `ab_game`, `ab_bot` | Replaced by a run layer: stages, nodes, enemy comps, lives, relics |
| `sim` | Reworked: plays scripted or greedy runs and reports win rate per stage |
| Self-play arena | Unaffected, as long as `selfplaySetup`, `AB_RESULT_FORMAT` and the combat API keep their signatures |

## Run shape

- A run is a chain of **stages**. A stage is 5 or 6 **nodes**. Most nodes are combats. The rest are
  events and encounters (a choice, a shop, a rest, a gamble, an elite fight, and a boss at the end).
- **Lives: 2.** Losing a combat costs one life and the run continues to the next node. The run ends
  when lives reach 0. **Assumption:** this means the second lost combat ends the run. If the owner
  means "2 losses are survivable and the third ends it", lives start at 3.
- **Consolation:** each lost combat grants a pick of one augment, a power boost or an income boost,
  so a loss is a setback and not a spiral. **Open:** choose one of three, or a fixed reward per stage.
- Winning a combat pays gold and sometimes an item or unit, as in the current PvE rule (2 gold plus a
  random 1 or 2 cost unit when the bench has room).
- The owner's unit cap by level (1-9) and the 9-slot bench carry over.
- Stage count: **Open**. A first target is 5 stages (about 28 nodes), sized so a run takes 25 to 40
  minutes. The stage-7 and 150-damage rules from the multiplayer game go away.

## Between stages: the shop

- A menu-style shop between stages offers **units and relics**, with a reroll that costs gold.
- Relics are run-long passives (for example "+10% attack for Chompers", "first cast starts at full
  mana", "gain 1 gold per win"). Units are bought exactly as today.
- Post-round income is a tuning knob. The owner trusts me to balance it. Starting point: a flat
  base per combat won, interest kept (1 per 10 gold, max 5) so saving still matters, no streak bonus
  (there is no lobby to race).
- A reroll costs 2 gold as now. Relic rerolls can cost more. **Open.**

## Enemy comps

My recommendation is a hybrid of hand-authored and generated, because each alone has a problem.
Pure hand-authoring is slow to write and to rebalance. Pure generation produces comps the player
cannot read.

- **Templates, hand-authored.** Each stage has a list of archetype templates: "Grub-dog rush",
  "Dweevil bombers behind a tank", "Sniper line". A template names roles and slots (front, mid,
  back), a trait theme, and which units fit each slot.
- **Power budget, generated.** A stage's budget is a number of "power points" per combat,
  computed from unit cost and stars. The generator fills a template's slots until the budget is
  spent. This is what makes stage 3 combat 4 harder than combat 1 without hand-tuning 30 comps.
- **Positioning variance.** The generator jitters each unit within its slot (same row, a few
  columns) from the run's seed. The same template looks slightly different each run but stays legible.
- **Elites and bosses.** Hand-authored one-offs with their own rules, for example a boss with a
  shield on the first cast, using abilities that already exist (`AbilityKind`).
- The player sees the enemy comp, or a preview of it, before each combat, so building against it is a
  decision and not luck.

## Pool

My recommendation is a **per-run pool with no opponents drawing from it.**

- Each run starts a fresh pool with the current copy counts (29/22/18/12/10). Enemy comps do not
  take from it. `Pool`, `shopRoll`, `shopBuy` and `unitSell` work unchanged.
- The pool's job shrinks to one thing: making a triple take some luck. That is enough for
  star-ups to feel earned. If it feels too stingy or too loose, the copy counts are the knob.
- Relics could later add "guaranteed copy of a unit you own" style effects as a pity system.
- Open question the owner raised: is a shared pool worth keeping at all? With no opponents, the answer
  is mostly no. A pool with infinite copies makes star-ups trivial, and no pool at all needs some other
  limit on duplicates.

## Code impact

- `ab_game.cpp`: a `Run` struct (stage, node, lives, gold, relics, the seed) replacing `Game`.
  Functions for starting a run, generating a stage's nodes, resolving a combat and its rewards, and
  the shop and relic menus. Enemy comp generation lives here or in a new `ab_enemy.cpp`.
- `ab_data.cpp`: gains a relic table and the enemy template table. The unit and trait tables stay.
- `ab_bot.cpp`: mostly goes away. A small greedy player remains, used only by `sim` to play runs.
- `sim.cpp`: `sim [runs] [seed]` reports clear rate, death stage histogram, and win rate per
  node type, replacing the 8-bot report. The unit and trait checks stay: no unit on more than 60%
  of winning boards, traits active and useful in their intended band.
- `selfplaySetup` and `AB_RESULT_FORMAT` keep their signatures, so the arena and the PC checklist
  need no changes.

## Balance targets (draft, replace the multiplayer list when approved)

- A greedy player clears stage 1 nearly always, and clears the whole run 10 to 20% of the time. A
  good scripted player clears it 50 to 70% of the time.
- A combat lasts 12 to 25 seconds on average, under 5% draws (unchanged).
- No unit appears on more than 60% of winning final boards, and each trait that is active on a final
  board is on a winning board 36 to 64% of the time (unchanged, now measured on winners).
- A 3-star 1-cost beats a 1-star 4-cost of similar role 35 to 65% of the time (unchanged).
- Each relic changes the clear rate of a fixed scripted run by a small, measurable amount. No relic is
  mandatory.

## Decisions needed from the owner

1. Lives: is 2 lives "the second loss ends the run"? (assumed) or "a third loss ends it"?
2. Enemy comps: hybrid templates plus a power budget, as above?
3. Pool: per-run, enemies never draw from it, as above?
4. Stage and node counts: 5 stages of 5 to 6 nodes as a first target?
