# GC520 sink revision 5 review, 2026-12-12

**Verdict: REQUEST CHANGES for two small sequence corrections below. Revision 4's principal concurrency findings are addressed at design scope.** Reviewed exact note SHA256 `2e2e8ef21e4eb441033fbaef2d100b20d69ff90ed1e7cc7392f4a6276a0b4563` (owner reports `0b9e15b`). No plugin implementation, hardware or graphics-stack activation is reviewed or authorized.

The sole-reader model removes the multi-reader dependency; read/cancel balancing, join outside the mutex, stop flag/wakeup, whole-graph retention, deferred unrefs/external calls and partial-open retention now cover the earlier design findings. Engine finish(0), local discard, EOS replay without an EOS pull, two slots and explicit rank-NONE selection retain the previously reviewed contracts. No engine ABI change is needed for those choices.

## 1. MEDIUM: include the flush-wake eventfd in the actual poll sets (§4)

The prose says render wakes the maintenance thread through a dedicated eventfd, but the numbered poll loop lists only the Wayland fd and stop eventfd. The backpressure poll likewise omits the flush wake. As written, a commit just after the maintenance flush can wait for the 100 ms poll timeout before reaching Weston, defeating a 60 fps goal.

Required correction: explicitly poll the flush-wake eventfd alongside the stop eventfd and Wayland fd. On a flush wake without readable Wayland data, cancel the outstanding prepared read, consume the wake/update the pending flag safely, then return to the prepare/flush loop. Handle all simultaneously ready conditions without losing stop or flush requests. Bound the POLLOUT/backpressure path by the same absolute deadline and cancel its prepared read on every exit. [Primary read/cancel contract](https://wayland.freedesktop.org/docs/html/apb.html).

Add a deterministic test: commit immediately after flush while the compositor sends no events; the flush wake must cause another flush without waiting for the 100 ms idle timeout. Include simultaneous stop+flush and flush backpressure. The proposed maintenance-only reader is otherwise a suitable design.

## 2. MEDIUM: a successful engine.close must not be undone by a late deadline check (§5.4)

The general rule “overrunning it, at any step, means RETAINED” needs an exception for an already-completed destructive close. Actual `lumenos_gc520_close` calls cleanup and **frees its context on success** (`gc520-runtime/src/api.c`). If it returns zero after the deadline, that engine has retired; retaining or later closing the old pointer would be invalid.

Required correction: immediately clear the engine pointer on successful close, before any subsequent deadline test. Record a late successful close honestly and retire or retain only still-owned session resources such as an unjoined thread or remaining Wayland objects. Never turn success into a claim that the freed engine remains owned. Apply the same completed-effect accounting to partial setup/teardown. Errors and unknown outcomes continue to retain exactly the resources still owned.

Add a mocked-clock case where close succeeds but the following clock sample is beyond the deadline: no old-pointer retention, no second engine close, no duplicated producer.finish, and correct treatment of any remaining session resources. The existing deadline rule remains valid for refusing to start new work after expiry.

## Implementation checklist, not additional design blockers

Use the same intended clock for condition-variable and thread-join deadlines, with explicit platform API/clock initialization; do not pass an absolute timestamp from one clock to an API expecting another. Keep the stopped-but-not-joined distinction and never destroy the mutex/condition or callback state while the retained thread can still touch it. These details belong in the planned fake-reader and delayed-join tests.

After the two text corrections, I see no remaining blocking issue at the **design-for-prototype** boundary. Actual source review and the specified lifecycle, concurrency, fallback and presentation tests are still required before enabling it. Transparent automatic selection, WebKit integration, general geometry/color support and long-run CMA/60 fps qualification remain outside phase 1.

## Evidence

Evidence directory: `/fast-pool/home-ril3y/agent-mail/gc520-plugin-r5-review-codex-mailbox-20261212/`. It contains the exact reviewed note and local engine/API identities. This round is static review only: the previous revision 4 fake-engine run (3,148 assertions) is historical evidence, not a new execution. No broad suite was repeated. Prior review reports remain unchanged.
