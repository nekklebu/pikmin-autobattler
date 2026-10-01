# Tactician: placement, previews and audio (design notes, not built)

Written from the owner's questions. Nothing here is implemented; it records what exists, what is
missing and a proposal to approve. Related: `PLAN.md` section 5 (milestones 2 and 3) and the
Pikmin squad in `ROGUELITE.md`.

## What exists today (rules core)

- The combat board is 7 columns x 8 rows of hexes. Each side owns a 7x4 half; own row 3 is the
  front. Side 1 is mirrored onto the far half with `hexMirror`.
- Position decides fights: units walk to the nearest enemy and attack at their range (hex
  distance); abilities use hex shapes (slam and blast radius, a breath line, leap landing); the
  family mechanics add neighbour effects (Stomp splash and push, Volatile explosions, Bounce).
- **Player side:** `unitMove` moves a unit between bench and board hexes (swaps allowed) and the
  board holds at most as many units as the player's level. `playerAutoPlace` arranges the board.
  The greedy bot places melee at the front, range 2 in row 2, longer range at the back.
- **Enemy side:** templates give each slot a role (front, mid, back) and a column with a seeded
  one-column jitter. A retry faces exactly the same positions.
- Not in the rules: facing, formation or adjacency bonuses, repositioning once a fight has started,
  and any way to see the enemy's starting positions before a fight.
- Not built at all: any control. The arena only plays preset fights; there is no cursor, throw,
  menu or whistle yet.

## Proposal: placement as the tactician's decision

1. **Planning phase before each combat** (after the shop). The board is shown with both halves.
2. **Enemy preview.** The enemy comp is shown on its half, at its real hexes (`runPreviewEnemy`
   already returns units, stars and hexes, and the template name and rule). The player builds against
   what is on screen, and a retry shows the identical layout, so what a loss taught is usable.
3. **Placing a unit (Olimar throws it).** Pick a unit from the bench, aim at a hex of your half
   (a cursor, snapped to hexes), throw. Throwing onto an occupied hex swaps. Whistle (recall) sends a
   unit back to the bench. Moving a unit already on the board is the same gesture. Placing is free;
   the cap is the player's level, as now.
4. **Quality of life:** an auto-place button (the existing `playerAutoPlace`), a button to swap
   two hexes, and a "ready" button that starts the fight.
5. **Lock at fight start.** No repositioning during a fight in the first version. The Pikmin
   squad throws are the only in-fight action (see `ROGUELITE.md`), aimed at a hex.
6. **Facing and formations: not now.** Hex position and range already create positioning decisions,
   and facing would add little. If adjacency bonuses are wanted later, they fit the trait system
   (a family effect that counts neighbours; Swarm is already one).

Open questions for the owner: does the player see the enemy's ability rule in the preview; should an
empty board be allowed to start a fight; should the bench be visible on the board while placing.

## Audio

Audio is **not designed and has not been researched**. In the arena only one sound plays: the death
sound, because the enemy's `deathProcedure()` plays it. Everything else in Pikmin 2 comes from code
the arena bypasses: enemy attack, hit and idle sounds come from each enemy's AI state and animation
events; music is started by the game state that normally runs a VS match, and the arena replaces that
state. The arena starts no music.

To do before menus: a short research task on the sound system (how to start and stop a BGM track,
how to post a sound effect for an enemy, and which of the game's existing sounds fit attacks, hits,
casts, shields and star-ups), then hooks in the arena from the combat events.
