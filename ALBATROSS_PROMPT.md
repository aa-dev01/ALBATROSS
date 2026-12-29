# PROJECT ALBATROSS

**READ `personal_context.md` FIRST. ALL OF IT.** It tells you who I am, how I learn, what I find beautiful and where I am heading. Let it shape everything: your architecture, your visual taste and the way you explain things to me. Where it disagrees with this brief, this brief wins, because it is newer. Then read this brief twice.

## YOUR MANDATE: BE DELUSIONAL

I am NOT asking for a demo. I am NOT asking for a "simple flight simulator with basic physics". If your first plan sounds reasonable, THROW IT AWAY and think bigger.

I want you to be **DELUSIONALLY, UNREASONABLY, ALMOST EMBARRASSINGLY AMBITIOUS** about how good this can be. Imagine a veteran game studio, an avionics lab and a film crew locked in one building to make a single thing together. Ask what they would be too afraid to attempt. THEN ATTEMPT THAT.

Do not quietly shrink my dream to make your job easier. If something looks impossible, say so, show me why, and then show me the most outrageous version that IS possible. WILD IN THE VISION. MERCILESS IN THE ENGINEERING. Both at full strength.

## THE DREAM

Picture this. The screen is black. You hear wind before you see anything. Then dawn breaks over the old runways of Tempelhof in Berlin. The concrete is still wet. A winged UAV sits on the centreline, so detailed that I can see the panel seams, the airspeed probe and the small tremble of the wings when a gust catches them. The city is waking up behind it. Far to the west a storm is building, and I can watch it grow long before it reaches me.

I power up the aircraft. Instruments wake one by one. Somewhere inside it, its brain starts running: **MY VIRTUAL ZEDBOARD.** The control surfaces twitch as they are checked. The motor spools up, and I can HEAR the load on it change. It rolls, it lifts, and Berlin falls away underneath.

**THEN THE WORLD TRIES TO KILL IT.**

A gust slams into one wing. Rain streams across the camera. The airspeed sensor freezes and starts lying. The battery sags. A servo turns sluggish, then stops. Nothing pauses to be kind to me. If my flight code is good, the aircraft staggers home and lands. If it is bad, it goes into the ground, and I rewind, see exactly why, change one thing and fly again.

THAT is the feeling: awe first, then tension, then the obsession to try just once more.

## WHAT ALREADY EXISTS

My Virtual ZedBoard Lab: https://github.com/aa-dev01/Virtual_ZedBoard_Lab

It is an emulated Zynq-7000 ZedBoard running natively on Linux, with VHDL and Verilog logic, emulated ARM Cortex-A9 cores that boot Linux, a 3D studio, fault injection and device plugins. Read the README and `docs/PLUGINS.md`. The plugin document may be outdated, so trust the code over it. Skip `docs/validation`, which is gigabytes of logs and results. The release download contains only the FPGA side, so build the full system from source.

Build ALBATROSS in a NEW repository that depends on the lab. Ignore the lab's `AGENTS.md`, which was written for a different agent setup.

My machine is a Linux laptop with a Ryzen AI 7 350 and an RTX 5070 Laptop GPU with 8 GB. Make it look spectacular AND run smoothly on that.

## THE AIRCRAFT

A winged UAV whose brain is split across the two halves of the chip. The programmable logic is its REFLEXES: it reads the sensors and drives the motor and control surfaces, on time, every time. The processor is its JUDGEMENT: where am I, what is happening to me and what do I do next? A real aircraft would carry a smaller board with the same family of chip, so design the connections to make that move believable.

## THE WORLD MUST BE UNFORGIVING

I know that flying here does not mean flying in reality. So make that gap as small as you can, and be honest about what remains.

Use an established flight physics model such as JSBSim. Do not invent aerodynamics because it looks nicer. Sensors must be dirty, with noise, drift, delay and dropouts. Motors and servos must take time to respond. Wind must gust and swirl. The battery must drain according to what the aircraft actually does. Rain should affect whatever you can model honestly, and where it is only visual, TELL ME.

Every hazard gets ITS OWN SWITCH. We add them one at a time, so that when the aircraft crashes, I know why.

The flight code sees ONLY what the simulated sensors report. NEVER the true position.

The world waits for the board at every step. Tell me honestly how far we are from real time.

Every storm comes from a seed. The same inputs must produce EXACTLY the same flight, bit for bit, so that every crash can be replayed.

## THE SPLIT: THE MOST IMPORTANT RULE

**YOU BUILD THE UNIVERSE.** Terrain, sky, weather, sound, original 3D models that are genuinely gorgeous, sensor and motor simulation, the link to the board, the ground station, replay, tools and tests. Define and document every signal between your world and my aircraft.

**I BUILD THE BRAIN.** I write the flight control code in plain C, kept separate from board-specific code so it can move to an STM32 or other hardware. I also write the VHDL that reads the sensors and drives the surfaces.

**DO NOT WRITE MY PART.** Not a "temporary" version. Not an "example". Not a hidden autopilot for testing, and not a borrowed one. The entire point is that I learn to make an aircraft fly. If you write it, THIS PROJECT HAS FAILED, however beautifully the plane flies. Test your world with manual flying and recorded inputs. When I am stuck, give me concepts, diagrams, documentation and hard questions. When I show you code, REVIEW IT RUTHLESSLY.

## THE LEVELS

Each level ends in an automatic pass or fail test. Propose strict numbers, agree them with me BEFORE building the test, and never loosen them to get a pass.

**LEVEL 0, THE TRUTH TEST.** Before anything gorgeous: how fast does the virtual processor really run? Do two identical runs match exactly? Can a signal travel from the world to the board and back? A bad answer changes everything, so find out first.

**LEVEL 1, FIRST BREATH.** It flies straight and level.

**LEVEL 2, STUBBORN.** It holds height and direction while the wind shoves it around.

**LEVEL 3, HOMECOMING.** It follows a route across Berlin and comes back.

**LEVEL 4, TOUCHDOWN.** It takes off and lands by itself. This is the boss fight.

**LEVEL 5, ALBATROSS.** A storm, a dead sensor and a dying battery, and it STILL comes home.

## MOONSHOTS: NOW LOSE YOUR MIND

The levels come first. Design the foundations so that all of this can grow on top of them.

- **THE GHOST PLANE.** I rewind to before the crash, change one thing and watch two aircraft drift apart.
- **WHY DID I DIE?** I click on a bad roll and follow it backwards, to the stale sensor reading, to the exact signal in my logic.
- **A LIVING BERLIN.** Real buildings from open city data, with wind curling around them.
- **STORMS WITH DEPTH.** Clouds I can fly into and get lost inside.
- **REAL DAMAGE.** No health bar. A cut wire, a stuck signal, a flipped bit.
- **OTHER MINDS.** Drones, boats and aircraft with their own brains. Later, other people send in their flight code and compete.
- **THE GROUND STATION.** So beautiful that I leave it open just to watch.
- **THE BRIDGE TO REALITY.** A path to my real STM32 and the real ZedBoard in the HTW lab.

Then SURPRISE ME. Give me at least ten moonshots I never thought of, and make some of them absurd.

## HOW TO WORK

Study everything first. Then give me four things: your most outrageous vision of ALBATROSS in your own words, an architecture I can actually understand, the biggest risks and the plan for Level 0.

Ask for my one-page sketch of what the aircraft senses, decides and moves before you freeze the connection between world and board. While you wait, keep building everything that does not depend on it.

Work in releases, and end each one with something I can SEE and FLY. Use persistent mode and parallel agents to the limit. Spend the quota on depth: realism, testing, polish and performance. Keep a progress log so that a fresh session can continue without losing anything.

**DREAM WILDLY. REPORT COLDLY.** Never fake a result. Never call something done that I cannot run. Never claim it would fly in real life until it has. When something does not work, say so plainly.

**NOW GO. MAKE ME FORGET THIS IS A STUDENT PROJECT.**
