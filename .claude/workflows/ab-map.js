export const meta = {
  name: 'ab-map',
  description: 'Map the Pikmin 2 engine systems the autobattler needs into docs/autobattler/engine_map.md',
  whenToUse: 'Once, before writing any engine glue for the autobattler (see docs/autobattler/PLAN.md)',
  phases: [
    { title: 'Research', detail: 'four read-only researchers, one topic each', model: 'sonnet' },
    { title: 'Write', detail: 'merge the notes into engine_map.md', model: 'haiku' },
  ],
}

const COMMON = `You are researching the Pikmin 2 decomp (C++, Metrowerks, GameCube) for a mod that turns it into a TFT-style autobattler. Our own rules code decides every fight; the game only has to show it: Pikmin 2 enemies are spawned as puppets whose position, facing and animation our code sets each frame. Read docs/autobattler/PLAN.md sections 2 and 5 for context.

Answer from the code only. Cite file paths (line numbers where useful), class and function names with their signatures. Be concise and factual. Write "not found" rather than guessing, and mark anything you are unsure of. Stay under about 1500 words. Your answer is merged into docs/autobattler/engine_map.md for the engineer who writes the arena.`

const TOPICS = [
  {
    key: 'Enemies',
    effort: 'medium',
    ask: `How enemies work, for driving them as puppets.
1. Spawning at runtime: generalEnemyMgr->birth(enemyID, EnemyBirthArg&). Which EnemyBirthArg fields matter. What must already exist for a type: its per-type EnemyMgr and loaded resources. How GeneralEnemyMgr creates per-type managers, where a map or cave floor's list of enemy types comes from, how many objects each manager holds, and when resources load.
2. Memory: what one enemy type's resources cost if the code shows it, and what limits loading many types at once.
3. Puppeting: the cleanest way to stop an enemy's own AI and physics so our code sets its position, facing and animation each frame. Cover the state machine (EnemyStateMachine, state ids), the EnemyBase update flow (doUpdate and friends), the EB_ flags or similar (collision, gravity, events, life gauge), whether writing the position and parking the state machine works, how to make it ignore Pikmin and Navis, and how to turn off its attacks and collision with other enemies.
4. Animations: how enemies play motions (EnemyAnimatorBase, startMotion(int, listener), per-enemy animation enums or lists). How to find idle, move, attack and death animation indices per type. List them for as many of these as you can: Kochappy, Chappy, BlueChappy, YellowChappy, KumaChappy, UjiA, Tobi, ElecBug, Frog, MaroFrog, FireOtakara, Tank, Kabuto, KingChappy, Damagumo.
5. Hits and death: how to show a hit (flick, damage flash), kill it with its normal death effect, and remove it cleanly. How health and the life gauge work.
6. Scale: how to scale an enemy's model so big ones fit a small area.`,
  },
  {
    key: 'Sections and arenas',
    effort: 'medium',
    ask: `How the game boots and runs sections and maps, so a debug build can go straight into an arena and run our code every frame.
1. The section flow from boot (sysBootupU, Game::BaseGameSection, SingleGameSection, VsGameSection, ChallengeGameSection, the section manager). How the game decides which section starts, and the least invasive way to boot straight into 2-player battle (VS) mode or a specific cave floor or map for testing.
2. VsGameSection: how it loads its stage (which stages exist and their files), what it spawns (Pikmin, marbles, enemies; VsGame's birth(int, Vector3f&, bool)), its per-frame update and draw hooks, and where our code could run at setup and every frame.
3. Which existing maps or cave floors are flat and open enough for a 7x8 hex board about the size of a VS arena, and how to get the ground height at a point (map collision, getMinY or similar).
4. How to switch off what we don't want in the arena: VS timers and win rules, Pikmin spawning, the second navi.
5. The camera: how to fix it over a point at a chosen distance and angle (PlayCamera, CameraMgr) for watching the fight.`,
  },
  {
    key: 'Controls and HUD',
    effort: 'low',
    ask: `Player control and on-screen display, for later milestones (Olimar as tactician, shop menus).
1. Reading the controller: JUTGamePad use in game code (buttons, sticks, pressed vs held), how Navi reads input, and where A/B/X/Y/Z/L/R/D-pad could be intercepted without breaking the navi.
2. Navi movement and throwing: the navi states for walking, throwing (how the throw target is chosen, the arc) and whistling. How to get the navi's position and the cursor position.
3. Drawing on screen: the simplest way to draw debug text every frame (J2DPrint, JUTFont, a game debug print, Graphics, J2DPerspGraph), and how existing HUDs are built (og::Screen, kh::Screen, P2DScreen .blo layouts, the counters in VS mode). List reusable pieces (number counters, panels, icons) and where their layouts load from.
4. The VS results and win screens and their code, which a round-results display could reuse.`,
  },
  {
    key: 'Infrastructure',
    effort: 'low',
    ask: `Build, memory and runtime basics for adding our code.
1. Logging: OSReport use in game code, how our code prints, and how it reaches Dolphin's log.
2. Heaps: JKRHeap and JKRExpHeap use, which heap a section allocates from, how much memory is free in VS mode or a cave floor if the code shows it, and how our structs should live (static globals are fine; our core allocates nothing).
3. Frame timing: the game's frame rate (30 or 60), sys->m_deltaTime or its equivalent, and how to run a fixed 30 Hz tick from the frame loop.
4. Randomness: the game's own RNG, which our code must never advance.
5. Build switches: how configure.py passes defines (-D) to a library, so a --ab-selfplay option could add -DAB_SELFPLAY to the libraries that need it. Which library and file a hook in VsGameSection would live in, and that library's cflags.
6. Anything in docs/*.md or the modding notes that matters for adding a new game mode.`,
  },
]

phase('Research')
const notes = await parallel(TOPICS.map(t => () =>
  agent(`${COMMON}\n\nYour topic: ${t.ask}`, {
    label: `map: ${t.key}`,
    phase: 'Research',
    agentType: 'Explore',
    model: 'sonnet',
    effort: t.effort,
  })))

const missing = TOPICS.filter((t, i) => !notes[i]).map(t => t.key)
if (missing.length) log(`No notes for: ${missing.join(', ')}. Rerun those before writing the arena.`)

phase('Write')
const sections = TOPICS.map((t, i) => `## ${t.key}\n\n${notes[i] || '_Not researched: the researcher failed._'}`).join('\n\n')
const written = await agent(`Write the file docs/autobattler/engine_map.md. Start it with this title and paragraph:

# Pikmin 2 engine map

What the autobattler's engine glue needs to know about Pikmin 2, from the decomp's code. Written by the ab-map workflow; check anything marked uncertain before relying on it.

Then add these sections exactly as given. Keep every file path, name, signature and "uncertain" mark. Only fix markdown formatting; don't summarise or drop anything. When done, reply with the number of lines written.

${sections}`, { label: 'write engine_map.md', phase: 'Write', model: 'haiku', effort: 'low' })

return { written, missing }
