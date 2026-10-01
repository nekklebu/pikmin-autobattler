# Roguelite mode (rules core built, menus not)

Direction from the owner: a single-player, act-based roguelite against AI team comps, in the
spirit of Slay the Spire or a guild runner, instead of the 8-player TFT lobby that `PLAN.md`
section 3 describes. This file records the design so far. Items marked **Assumption** are my
reading of what was said and need the owner's yes or no. Items marked **Open** are undecided.

Status: the rules core is built and tested natively; the menus and the arena glue are not. `ab_game.cpp`
(the run, enemy generation, presets), `ab_bot.cpp` (two test players), the relic, augment and enemy-template
tables in `ab_data.cpp`, `sim.cpp` and `test_game.cpp` now implement this design and replace the 8-player game.
`PLAN.md` section 3 "Rounds" and "Bots" no longer describe the code. The decisions below are implemented as
written; "Deviations and additions" at the end lists where the build differs or chose something this draft left open.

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

## Deviations and additions (as built)

Numbers live in `ab_data.cpp` (`kTuning`, relic, augment and template tables), so a retune is a data edit.

- **Start.** The run starts in a shop (phase `RUN_SHOP`) with 10 gold, level 3 and one random free 1-cost unit, so the
  first combat isn't fought with one unit. Level 3 at the start is an addition; the design only asked for gold.
- **Income.** Flat base per act 5 / 6 / 7 gold, plus interest (1 per 10 gold, cap 5), no streak bonus. Paid when a combat
  ends, won or lost. A win adds 2 gold and a random 1 or 2 cost unit if the bench has room. Both pay 2 free XP. The
  loss payout has no win bonus; a retry that is won pays the full win payout.
- **Shop.** Units as before (reroll 2 gold, locks keep the shop for one visit), plus 2 relics for sale with a price of 7 to 21
  gold, rerolled for 3 gold. The relic reroll cost is settled at 3 for now.
- **After the final boss** the run ends at once (`RUN_WON`): no shop. After any other boss there is a reward pick, the shop,
  then the next act.
- **Rewards.** Elite win: choose one of three relics. Boss win (not the last): choose one of three strong units (cost act + 2
  and up). Normal win: one time in four, choose one of three units. All rewards are choose-one-of-three.
- **Encounters** in the first build: relic choice, unit gift, gamble and training. Every act has one of each and a fifth
  when it has five. Training is one of three traits, whose units get +6% health and attack for the rest of the run
  (up to 5 levels). A gamble offers a safe sum, a stake on a bigger sum (50%) or a bigger stake on a relic (40%).
  An encounter leads back to the map; only combats lead to a shop. There is still no rest node.
- **Acts.** 9 nodes with 5 combats, 10 with 5 or 10 with 6 (9 nodes with 6 combats would leave 3 encounters, which the
  design excludes). The first node of act 1 is always a plain combat, no three encounters come in a row, there are one or
  two elites per act and the boss is the last node. A full map is generated from the run seed and the act alone, so
  a 2-act and a 3-act run share their first two acts.
- **Enemies.** 24 templates: 5 normal, 2 elite and 1 boss per act, each with slots (front, mid, back) and candidate units
  by enemyId. Points per unit are `10 / 20 / 38 / 75 / 145` by cost times `1 / 2.6 / 7.2` by stars (roughly combat power).
  A combat's budget is the act's base plus a step per combat of the act, x1.10 for an elite and x1.15 for a boss. Slots are
  filled in order with a random candidate whose cost is at most 45% of the budget, then leftover points buy star-ups.
  Each unit's column is jittered by one. The boss template has one fixed unit and one rule built from an ability kind (a
  shield on every enemy, a stun on the two foremost player units, a burn on every player unit); elites carry a milder one.
  The comp depends on (seed, act, node) only, so a retry is the same fight; the combat seed also mixes the attempt.
- **Pool.** Per run. Gifts and rewards are drawn from it; enemies never are. A gift or reward that can't be placed (full bench,
  no merge) is paid as its cost in gold and the copy stays in the pool.
- **Players of the sim.** `greedy` is the stronger: pairs and triples, top traits, interest, a level curve, relics, strongest
  units on the board. `scripted` is the weaker: best-value unit each visit, a late level curve, no saving, no relic buying, and
  the first option of every relic, augment and training pick. The balance targets above list greedy at 10 to 20% and scripted
  at 50 to 70%; greedy as specified is the stronger player, so the bands are applied by strength: greedy 50-70%, scripted 10-20%.
- **Trait and unit checks** are measured on the final board of a run (the board of its last combat). A trait's win rate is scaled
  so that a trait changing nothing reads 50 (the player's own clear rate is the baseline), then held to the old 36-64% band.
  Units use the share of winning final boards. Both are judged on the player with the most clears (greedy).
- **Relics.** `sim relics` starts a run with each relic and reports the change in clear rate (2000 runs, 3 acts). Most move
  the greedy player by 2 to 8 points and the scripted one by 1 to 7. Two are outliers and should be cut back: Study Notes
  (+1 XP after every combat) adds 16 points for greedy and Haggler's Badge (rerolls cost 1) adds 11. Not yet retuned.
- **Known open.** Combat length sits at 12.0 s against a target of 12 to 25, and Breadbug (the team-wide starting-mana
  trait with a threshold of 1) is on 60% of winning boards, right at the cap: both are margins of a few percent.

## Pikmin squad (design agreed, not built)

Pikmin are the tactician's tools. Olimar carries a **squad** of Pikmin, each with its own effect, and
throws them into a fight. This is the "Olimar is the tactician" idea from `PLAN.md`.

- **A squad:** a limited number of Pikmin carried through the run, each of a color. Colors do
  different things when thrown at a hex, for example: Red sets enemies on fire, Yellow chains
  electricity, Blue shields or heals, Purple stuns, White poisons. Exact numbers are for the build.
- **Throws:** each Pikmin is a throw per combat. **Pikmin return after the fight**, with a
  cooldown inside a fight. The squad grows, not the number of charges per fight.
- **Star-ups:** Pikmin star up like units do, so duplicates of a color merge into a stronger one.
- **Where they come from:**
  - **Sprouts (encounter node):** a new non-combat node. Pluck Pikmin and **choose one of three**.
    This is the main source.
  - **Shop pellets:** the shop sells Pikmin pellets, **capped at 1 or 2 purchases per shop**, so the
    shop can fix a color gap but can't buy the whole squad.
  - **Squad size** is a run-long upgrade, through treasure relics.
- **Flavor, cheap:** relics are Pikmin 2 treasures; an act is a cave and its boss is the floor boss.

Open: the exact effect of each color per star level; how a throw is aimed in the first (menu-less)
version; squad size at the start of a run.
