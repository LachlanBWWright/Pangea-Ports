# Playable scripting samples

Enable **Settings → Sample scripting levels**. Each game card then offers a
stock-map variant with editable Lua. Opening one enables scripting and selects
its native base level automatically. The original terrain is preserved.

Open **Scripts → Level events → Edit source** to change the encounter settings
and callbacks. `Data/Scripts/src/helpers/sample.lua` contains shared placement,
resource ownership, movement and HUD helpers. Export a script package to keep
the sources and required model assets together. Sample objects reuse bundled
models; their encounter rules live in Lua.

- **Bugdom / Training — Ant alarm:** approach the nut-shaped alarm with a clear
  line of sight to alert native ants. Roll into it to break it and cancel future
  reinforcements. The encounter limits both living ants and total spawns.
- **Bugdom 2 / Garden — Platform checkpoint course:** touch the start marker,
  then ride the bottle-cap platforms to three checkpoint markers. Platforms use
  native moving-platform collision and publish their actual movement velocity.
  Progress survives respawn through a versioned sample-specific persistence key.
- **Nanosaur / Valley — Nest defence:** pick up the newly placed nearby egg to
  start three timed waves. A shared living-enemy budget bounds native enemies;
  native egg carrying and recovery rules remain active.
- **Nanosaur 2 / Forest — Aerial interception:** fly into the first marker, evade
  two Lua-controlled orb drones, then pass three airborne checkpoints within
  45 seconds. Checkpoints include altitude. Completion and timeout remove owned
  drones and markers. These are scripted drones, not native spline Ramphors.
- **Cro-Mag / Desert — Branching bonus gates:** choose either gate at each of
  three stages. Left gates add three seconds; right gates add six. This is a
  separate 45-second challenge with per-player progress, leaving native lap and
  race rules active. Gates are placed ahead using the vehicle's current heading.
  Network scripting remains disabled.
- **Billy Frontier / Swamp Shootout — Reactive gallery:** shoot crate targets,
  spare flashing friendly crates, and hit moving bonus crates for extra time.
  A fixed sequence makes retries repeatable. Native weapon-hit callbacks award
  score; friendly hits and missed rounds break the combo.
- **Mighty Mike / Prehistoric Plaza — Lockdown:** touch two coin switches in
  sequence, defeat each bounded caveman wave and open the solid exit marker.
  A moving obstacle exercises planar collision without unsupported opacity.

The two Otto Matic Earth Farm samples remain available: a destructible Brain
Port and level-scoped saucer deployments.

All samples release owned objects and objectives on unload. Respawn-enabled
games reset their encounters; Bugdom 2 retains checkpoint progress. Unsupported
operations pause the sample with a HUD message rather than silently substituting
a different mechanic. Settings are ordinary Lua tables near each source's top.

The behavior tests execute the real Lua with a controlled engine boundary;
runtime acceptance tests separately load stock maps, package assets and execute
the scripts in each actual WASM game. They do not constitute full playthroughs.
