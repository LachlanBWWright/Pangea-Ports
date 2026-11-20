# Shared runtime module boundaries

The native adapters call the public `pangea_script.h` API. They should not
depend on the Lua VM, registry references, or scheduler records. The shared
runtime uses the following implementation boundaries.

| Module | Owns | Does not own |
| --- | --- | --- |
| `pangea_script.c` | Adapter coordination, registered native objects, lifecycle dispatch and reload transaction | Lua stack or callback implementation |
| `pangea_script_backend_lua.c` | VM allocation, protected callback execution, Lua binding arguments and callback contexts | Native object storage or timer scheduling policy |
| `pangea_script_timers.c` | Timer identities, deadlines, callback registry references, owner cleanup and cancellation | Instruction budgets, diagnostics attribution or gameplay mutations |
| `pangea_script_events.c` | Subscription identities, callback references, once delivery, nested dispatch snapshot and owner cleanup | Lua instruction budgets, owner context restoration or diagnostics |
| `pangea_script_trace.c` | Command/lifecycle trace storage, hashing, ordered comparison and normalized comparison | Native mutations or Lua execution |
| `pangea_script_native_cost.c` | Native operation timing, measured frame totals and operation attribution | Lua instruction counting or native gameplay implementation |
| `pangea_script_config.c` | Configuration parsing and normalized level definitions | Live object lifetime |
| `pangea_geometry.c`, `pangea_triangle.c` | Geometric query algorithms | Game object registration or Lua arguments |
| `pangea_presentation.c`, `pangea_dialogue.c` | Presentation resource ownership and dialogue state | Gameplay object state |

The inspector and diagnostic include files currently share their containing
translation unit's private state. They are implementation sections rather
than independently compiled modules. Coroutine tasks remain in the backend:
resume/close and yielding participate directly in protected-call and
instruction-budget state. Events use an explicit execution callback that
pins each Lua function and payload before entering the backend's protected
execution path on the originating Lua thread. The backend restores owner
context after execution and applies the same nested instruction budgets.

## Event dispatch contract

Each emit snapshots the newest subscription identity. Subscriptions created
while dispatching wait for a later emit; cancellation takes effect immediately.
Once subscriptions are removed before invoking their pinned callback, so a
nested emit cannot call them again. Owner cleanup compares both ID and
generation. Queue clears preserve identity counters and exhausted counters
reject new subscriptions rather than overflowing or reusing stale tokens.
The inspector reads the same entries through a const accessor.

`PangeaScriptEventTests` isolates nested once delivery, replacing subscriptions
during dispatch, failure cleanup, stale cancellation, generation cleanup and
identity exhaustion. The full scheduler suite also exercises Lua callbacks
through the backend execution interface.

## Timer dispatch contract

`PangeaScriptTimers` stores one VM's timer state. The backend passes validated
Lua callbacks and a snapshot of the current object owner when scheduling.
Timer identities increase across clears, so an old cancellation token cannot
cancel a later occupant of the same slot. Identity exhaustion rejects new
timers instead of overflowing a signed integer.

The timer module pins each due callback on the Lua stack before releasing a
one-shot's registry reference. Its dispatch callback consumes that function
through the backend's protected execution path, which restores owner context
and applies the existing instruction budget and diagnostics. Keeping that
execution policy outside the queue prevents alternate timer invocation paths
from bypassing the sandbox.

Repeating timers advance beyond the current time before executing. A long
frame therefore triggers one callback rather than replaying every missed
interval. Callbacks may cancel timers, clear the queue, or reuse slots. Error
cleanup checks the original timer identity before canceling a repeating slot,
so a replacement created by the callback survives.

Object destruction releases timers by both object ID and generation. Level
unload, checkpoint reset and reload retirement use the same queue cleanup
operation, keeping registry references and active counts consistent. VM
replacement resets the whole queue after closing the old VM; ordinary queue
clears preserve the identity counter.

## Verification

`PangeaScriptTimerTests` isolates missed intervals, cancellation during failing
dispatch, slot reuse, generation-specific cleanup and exhausted identities.
The existing Lua, scheduler, checkpoint, reload and soak tests exercise the
same module through public runtime behavior. Run the complete native suite
using the commands in `scripting-runtime.md` when changing these boundaries.
