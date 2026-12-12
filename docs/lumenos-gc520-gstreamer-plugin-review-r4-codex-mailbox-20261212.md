# GC520 sink revision 4 review, 2026-12-12

**Verdict: the revision 3 engine/lifecycle findings are addressed at design scope; REQUEST CHANGES to the newly introduced concurrency protocol before implementation.** Reviewed note SHA256 `304f263e830faba155a3bab3135dc2c059344ba20f0bd2997203781bdd32acce` (owner reports commit `86b4cac`). This is a design review; no built sink or hardware qualification is implied.

## Confirmed: finish(user, 0) is a valid close contract

Yes. `gp_cleanup` passes `c->eos` into producer.finish and does not require it to be true. With no EOS pull, that argument is zero. A plugin-specific producer can accept this as normal resource retirement after it has no active source lease. Do not call finish independently before engine.close or double-finish afterward. GstBaseSink still handles pad EOS and its bus message normally; this simply decouples application EOS from the engine's terminal pull marker.

I added one private actual-engine/fake-provider case: draw/consume/release a frame without any EOS pull, close successfully, verify exactly one finish callback with argument zero, then verify a second internal cleanup reports EALREADY without another finish. It passes. The combined owner baseline, three prior reviewer cases and this new case pass **3,148 assertions**, counting the 1,001-frame modeled baseline once. There is no new GPU or Wayland execution.

The new READY→PAUSED open / PAUSED→READY close pairing, OPEN state, private engine index, retained owner graph and admission-lock lifetime resolve the corresponding revision 3 design gaps. Their actual implementation still needs the stated tests. The one-second drain policy remains provisional and does not establish total stop latency.

## 1. HIGH: specify cancellation for every prepared Wayland read and a join sequence (§4, §5.5)

The new two-reader protocol lists prepare → poll → read_events, but does not specify cancel_read. Every successful prepare_read_queue must be balanced exactly once with read_events or cancel_read. A wake-pipe event, timeout, stop, EINTR/error or retention path must cancel when it will not read. read_events must run without wl_engine_lock; it can wait for another registered reader. Joining a maintenance reader while holding that lock, or leaving a prepared read outstanding, can prevent shutdown indefinitely. [Primary libwayland client API](https://wayland.freedesktop.org/docs/html/apb.html).

Concrete failure to exclude: both threads prepare; maintenance receives its stop wake and exits without canceling; render calls read_events and waits for that registered reader. A nominal poll deadline no longer bounds the wait. This is a missing design branch, not a demonstrated defect in a built plugin.

Either make maintenance the sole socket reader (render waits on a condition signaled by serialized listeners), or specify the complete two-reader algorithm: pending-queue dispatch, prepare success/failure, flush with EAGAIN/POLLOUT handling, read/cancel on every exit, explicit stop state, wake delivery to both waiters, and join outside the engine lock. A shared pipe whose byte one waiter drains must not be the only stop indication. Keep the session graph alive until the reader has actually joined; if stopping/joining fails, it cannot yet be described as an inert joined RETAINED object.

Test both readers prepared with: render-only unlock; maintenance stop; timeout; EINTR; socket error; flush backpressure; simultaneous retention; and one thread acquiring wl_engine_lock while the other completes read_events. These are ordinary fake-provider or private socket-fixture tests, not device tests.

## 2. MEDIUM: exclude GStreamer callbacks and finalizers from the engine lock (§4)

The claim that no path takes another lock while holding wl_engine_lock needs to cover producer.release and finish. Engine.draw calls release synchronously; directly unrefing a GstBuffer there can enter its pool/custom disposal callbacks. Engine.close likewise invokes finish under the caller's lock. Those callbacks are not generally proven to avoid GStreamer/application locks. [Primary GstBufferPool release implementation](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gstreamer/gst/gstbufferpool.c).

Define producer callbacks as bounded plugin-local state changes under the lock. Move the retired GstBuffer reference to a deferred-unref list and perform the actual unref, bus posting and other external calls after dropping wl_engine_lock. Likewise keep finish local; do not change upstream pipeline state from it. Hold strong references until that deferred work finishes. Test a buffer finalizer that takes a simulated stream/application lock while another thread waits for the engine lock.

## 3. Clarify partial-open failure and budget wording (§5.1, §5.4)

“Nothing is left half-open” must not promise successful cleanup after an uncertain setup or connection failure. A failed open can need the same retained-owner path as a running failure; it must keep admission and owned resources when retirement cannot be established. Include failure after each opening effect and failure to launch/join the maintenance thread.

“No step is started that cannot finish inside it” overstates the budget when syscall duration is expressly unbounded. State that known waits are charged against the shared deadline, no additional step starts once expired, and an overrun causes retention without retry or forced release. The fence wait's 500 ms parameter does not prove every draw/close syscall finishes by that deadline.

## Evidence and scope

Evidence directory: `/fast-pool/home-ril3y/agent-mail/gc520-plugin-r4-review-codex-mailbox-20261212/`. It contains the exact reviewed snapshot, private runtime copy, reviewer addition, build/test logs, primary libwayland documentation and source identities/sums. The host test checker rejects non-native ELF and device/IPC/loader imports before running the fake-provider binary. The new concurrency design was reviewed statically; no concurrency implementation exists here to execute.

No engine, plugin, image or device configuration was changed. The prior review files remain historical and are not rewritten. After the read/cancel/join and callback rules are explicit, the prototype can implement and test this design without a new engine ABI for EOS or discard.
