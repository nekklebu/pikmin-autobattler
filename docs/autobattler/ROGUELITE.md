# Roguelite mode (draft, not built)

Direction from the owner: a single-player, act-based roguelite against AI team comps, in the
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
| `ab_game`, `ab_bot` | Replaced by a run layer: acts, nodes, enemy comps, lives, relics |
| `sim` | Reworked: plays scripted or greedy runs and reports win rate per act |
| Self-play arena | Unaffected, as long as `selfplaySetup`, `AB_RESULT_FORMAT` and the combat API keep their signatures |

## Run shape

Words used here:

- **Node:** one step on an act's map. A node is a combat, an elite combat, the boss, or a non-combat
  encounter (a choice, a shop, a rest, a gamble).
- **Act:** a chain of 9 or 10 nodes ending in a boss. 5 or 6 of the nodes are combats (the boss counts as
  the last of them) and the rest are encounters.
- **Run:** a sequence of acts. The first target is 2 acts (about 18 to 20 nodes). 3 acts is the goal.
  Act 3 is the longest lever for difficulty, so build the act structure to take a third one.
- The earlier draft used "stage" for this. In the code `Game::stage` means a multiplayer round group
  and goes away with the multiplayer game.

**Lives and losing.** The run starts with **2 lives**. The second lost combat ends the run.

- Losing a combat costs one life and you **fight the same combat again**, not the next one. Between
  the loss and the retry you get:
  - the **on-loss boost** (a pick of one augment, power boost or income boost),
  - **another round of income**, and
  - **another visit to the shop**, with the usual reroll, so you can rebuild against what just beat you.
- The retry faces the **same enemy comp**, with the same positions, so what you learned from the loss
  is usable. Losing the retry costs the second life and ends the run.
- This applies to every combat, bosses included. The boost is per loss, so a run that loses once
  carries one boost.
- The income on a retry is the full normal post-combat payout.
- **Consolation pick:** choose one of three offered boosts (augment, power boost or income boost).

**Rewards.** Winning a combat pays gold and sometimes an item or unit, as in the current PvE rule
(2 gold plus a random 1 or 2 cost unit when the bench has room). The level cap on units (1-9) and the
9-slot bench carry over.

## The shop phase

- **A shop follows every combat**, won or lost, so it is a phase of the run and not a node type. After
  a loss it comes before the retry. The act's node count is unchanged: a 9 or 10 node act has 5 or 6
  combats and 4 or 5 encounters, and every combat is followed by a shop.
- The shop is menu-style and offers **units and relics**, with a reroll that costs gold.
- Units are bought exactly as today. Relics are run-long passives (for example "+10% attack for
  Chompers", "first cast starts at full mana", "gain 1 gold per win").
- Post-combat income is a tuning knob. The owner trusts me to balance it. Starting point: a flat base
  per combat won, interest kept (1 per 10 gold, max 5) so saving still matters, no streak bonus (there
  is no lobby to race). A retry pays the same.
- A unit reroll costs 2 gold as now. Relic rerolls can cost more. **Open**, tune in the sim.
- "Choose one of three" is the house style for every reward: consolation boosts, relic rewards, unit
  gifts and elite rewards all offer three options and take one.

## Encounters (non-combat nodes)

There is no rest node. Units keep no HP between fights, so a rest has nothing to restore, and the
shop after every combat already covers "spend to get stronger". Candidates for the 4 or 5
non-combat nodes of an act, all choose-one-of-three where a choice applies:

- **Relic choice:** pick one of three relics.
- **Unit gift:** pick one of three units, placed on the bench.
- **Training:** pick one of your units and give it a permanent small bonus or half a star.
- **Gamble:** risk gold for a larger reward, or take a safe smaller reward.
- **Elite combat:** a harder combat with a better reward (counts as one of the 5 or 6 combats).
- **Open:** whether the first build needs all of these. A minimum is relic choice, unit gift and gamble.

## Enemy comps

My recommendation is a hybrid of hand-authored and generated, because each alone has a problem.
Pure hand-authoring is slow to write and to rebalance. Pure generation produces comps the player
cannot read.

- **Templates, hand-authored.** Each act has a list of archetype templates: "Grub-dog rush",
  "Dweevil bombers behind a tank", "Sniper line". A template names roles and slots (front, mid,
  back), a trait theme, and which units fit each slot.
- **Power budget, generated.** An act's budget is a number of "power points" per combat,
  computed from unit cost and stars. The generator fills a template's slots until the budget is
  spent. This is what makes act 3 combat 4 harder than combat 1 without hand-tuning 30 comps.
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

- `ab_game.cpp`: a `Run` struct (act, node, lives, gold, relics, the seed) replacing `Game`.
  Functions for starting a run, generating an act's nodes, resolving a combat and its rewards, and
  the shop and relic menus. Enemy comp generation lives here or in a new `ab_enemy.cpp`.
- `ab_data.cpp`: gains a relic table and the enemy template table. The unit and trait tables stay.
- `ab_bot.cpp`: mostly goes away. A small greedy player remains, used only by `sim` to play runs.
- `sim.cpp`: `sim [runs] [seed]` reports clear rate, death-act-and-node histogram, and win rate per
  node type, replacing the 8-bot report. The unit and trait checks stay: no unit on more than 60%
  of winning boards, traits active and useful in their intended band.
- `selfplaySetup` and `AB_RESULT_FORMAT` keep their signatures, so the arena and the PC checklist
  need no changes.

## Balance targets (draft, replace the multiplayer list when approved)

- A greedy player clears act 1 nearly always, and clears the whole run 10 to 20% of the time. A
  good scripted player clears it 50 to 70% of the time.
- A combat lasts 12 to 25 seconds on average, under 5% draws (unchanged).
- No unit appears on more than 60% of winning final boards, and each trait that is active on a final
  board is on a winning board 36 to 64% of the time (unchanged, now measured on winners).
- A 3-star 1-cost beats a 1-star 4-cost of similar role 35 to 65% of the time (unchanged).
- Each relic changes the clear rate of a fixed scripted run by a small, measurable amount. No relic is
  mandatory.

## Decisions

Settled by the owner:

1. Lives: 2. The second lost combat ends the run.
2. A lost combat is fought again, with the loss boost and another income and shop phase first.
3. Enemy comps: hybrid templates plus a power budget.
4. Pool: per-run, enemies never draw from it.
5. Shape: acts of 9 or 10 nodes, 5 or 6 of them combats, ending in a boss. 2 acts first, 3 acts ideal.
6. The consolation pick is choose one of three.
7. A retry pays the full income.
8. A shop follows every combat.

Still open (small, can be tuned later):

- Which non-combat encounters exist in the first build, and what a "rest" would do if it comes back.
- Relic reroll cost.
