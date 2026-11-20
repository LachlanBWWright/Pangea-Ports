# Audio

Audio is optional: SDL opens an output device lazily when playing a voice. A missing
device returns a failed result without stopping the game. Browser playback follows
the browser's user activation policy; start playback from a menu action.

```lua
local engine = require("engine")
local chime = engine.tone(660, 0.15, "sine")
if chime.ok then
    local voice = engine.playSound(chime.id, 0.4, false)
end
```

- `sound(path)` loads a package-relative PCM or IEEE float RIFF WAV.
- `tone(frequency, seconds, waveform?)` synthesizes an original mono sound.
  Frequency is 20–20000 Hz, duration 0.01–10 seconds, and waveform is `sine`,
  `square`, or `triangle`. Tones have a short edge envelope to reduce clicks.
- `playSound(soundId, volume?, loop?)` returns a distinct voice ID. Defaults are
  volume 1 and looping false. Concurrent voices share immutable decoded sound data.
- `soundVolume(voiceId, volume)` accepts 0–1.
- `soundPlaying(voiceId)` returns a boolean, false for expired handles.
- `stopSound(voiceId)` stops and invalidates that voice.
- `releaseSound(soundId)` stops all voices using the sound and frees it.

All commands except `soundPlaying` require a lifecycle callback and return the
engine's `{ok, message}` result, with an `id` on successful creation. Handles carry
slot generations and distinguish sound IDs from voice IDs. IDs remain invalid
after release, scene transitions, and slot reuse. Scene cleanup frees all sounds
and voices. Pausing suspends device output without losing playback position.

There are 32 sound slots and 32 concurrent voices. A WAV source is at most 16 MiB,
decoded sound data at most 32 MiB per sound and 64 MiB total. RIFF chunk lengths
are checked before SDL decoding. Compressed WAV codecs are deliberately rejected;
convert those files to PCM for predictable memory and cross-platform playback.
Samples may have 1–8 channels and sample rates through 192 kHz; SDL converts to
the device format. One-shot streams flush their conversion tail, and looping
streams refill on SDL demand rather than accumulating queued buffers each frame.

The host calls `Sandbox_AudioUpdate` every frame, `Sandbox_AudioPause` when game
pause changes, and `Sandbox_AudioClear` during scene teardown and before SDL quit.
The module uses SDL3 streams on native and Emscripten builds; it has no OS-specific
backend or game-specific gameplay rules.
