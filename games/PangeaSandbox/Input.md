# Action input

Register scene actions in `onLevelStart`. Both keyboard and mapped SDL gamepads feed the same action, including gamepads exposed by browser SDL builds.

```lua
assert(engine.bindInput('moveX', {
  keys={'D','Right'}, negativeKeys={'A','Left'}, axis='leftx', deadzone=0.15,
}).ok)
assert(engine.bindInput('jump', {keys={'Space'}, buttons={'south'}}).ok)
-- During onFrame:
local horizontal = engine.input('moveX').value
if engine.input('jump').pressed then jump() end
```

`engine.bindInput(name, config)` returns the normal `{ok,message}` result. Names must contain 1–63 bytes. A scene can register 64 actions with at most eight entries in each `keys`, `negativeKeys`, and `buttons` list. Bindings replace an existing name. Unknown scancodes, buttons and axes are rejected; button and axis names use SDL names (`south`, `start`, `leftx`, `lefty`, `lefttrigger`). At least one source is required. `deadzone` defaults to 0.15 and must be in 0..<1. Optional `scale` defaults to 1 and is nonzero in -1..1; use -1 to invert an axis.

`engine.input(name)` returns `{value,held,pressed,released}`. Value is -1..1. Opposing keys cancel; the strongest gamepad axis or digital source wins. Analog deadzones are rescaled to preserve the full range. `held` means a nonzero value. Direction changes while held do not count as another press. An unbound action returns zero/false fields.

Edges are accumulated between simulation ticks, then exposed for one logical tick. A quick press and release between ticks reports both edges even though held is false. Repeated reads in the same tick are stable; catch-up ticks do not repeat an edge. Input polling continues while simulation is paused. Scene replacement removes bindings, so each scene declares its own controls.

Focus loss and modal UI capture clear gameplay state. Closing UI never resurrects a held key: it must receive fresh input. Gamepad removal releases its controls. Up to eight connected pads are combined; actions do not yet distinguish individual players. `engine.key` remains available for existing scripts.

Native tests inject SDL events for keyboard, analog deadzones, controller removal, capture, focus loss, short taps and binding limits. Real controller hardware has not been physically verified.
