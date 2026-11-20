# SIGNAL

The Workshop package is a complete small Lua action game. Recover amber signals,
disable the sentinels, and reach the green beacon through three escalating stages.
The first stage teaches traversal and pulsing; the relay adds multiple guards;
the final stage has four tougher sentinels and four signals. The campaign ends
with a victory screen and a saved best score.

WASD moves, Space jumps, J pulses, and Escape pauses. A pulse reaches 125 world
units, requires a fresh button press, and recharges in 0.55 seconds. Sentinels
approach within detection range, turn amber while preparing an attack, and deal
damage after a visible windup. Move away or pulse to interrupt. Damage briefly
grants invulnerability. Options offers reduced damage; it persists independently
of the campaign. Death freezes gameplay and offers restart or the main menu.

The native host contains no SIGNAL rules. `game/levels.lua` declares encounters;
`player.lua` owns input and pulse timing; `enemies.lua` owns pursuit and attacks;
`state.lua` owns progression and persistence; `hud.lua` declares the UI; `sound.lua`
creates original procedural sound effects. `scenes/arena.lua` orchestrates these
modules; `effects.lua` reuses bounded emitters for pulse, collection and damage
feedback. Sentinels use shared swept collision and line-of-sight queries, so
neither their bodies nor attacks pass through the authored separating wall.
Scene IDs `menu`, `arena` and `results` remain stable for editor packages
and existing scene-navigation integrations. Stage progression reuses the arena
with different authored encounter data, rather than copying controller code.

`Tests/game_playthrough.lua` executes the production controllers with deterministic
input and a minimal service harness. It covers assist persistence, pause, enemy
windup damage, death/restart, pulse cooldown combat, collection, all stages,
victory, and saved continue. It deliberately does not substitute for native
physics coverage. `Tests/game_native.cpp` runs the same controllers in the real
headless host with real handles, body integration, Lua callbacks and disk saves.
It drives movement through keys, stages isolated combat positions, then verifies
actual attacks, collection requirements and transitions. Rendering and physical
controller acceptance remain platform integration checks.
