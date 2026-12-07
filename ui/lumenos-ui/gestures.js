/* LumenOS hand-swipe gestures + camera presence (browser side).
 *
 * The mirror has NO touch, so on the device (kiosk) this auto-starts the camera
 * (no tap). ONE getUserMedia stream drives two things, because the camera is a
 * single-consumer device:
 *   1. hand gestures  — open palm, swipe left = next scene, right = previous
 *      (MediaPipe tasks-vision HandLandmarker; optional, needs the CDN);
 *   2. presence/motion — cheap 64x48 frame-differencing.
 *
 * SCOPE / CONTRACT (per codex-mirror-2 proof of 8b61dc3):
 *   - This is NOT the authoritative wake/backlight source. The real path is the
 *     native camhub(/dev/video10) -> presence feeder -> shared dim policy that
 *     owns UI awake + root lumenos-dim. This file only sets html[data-presence]
 *     as a LOCAL CSS stand-in and emits a well-formed `lumenos:presence` event
 *     {present, fresh, ts, source} for that policy to consume if it chooses.
 *   - Fail-bright: on stale/unknown input we publish present=null and DROP the
 *     dim attribute (never strand the panel dark from this stand-in).
 *   - The motion threshold is PROVISIONAL and unqualified for exposure/noise/CSI.
 *   - `window.lumenos.cameraPresence` is a mutable advisory snapshot (latest
 *     sample), never a wake/backlight input.
 *
 * Requirements: a secure context (localhost under cog qualifies), a camera, and
 * (for swipe only) internet to the MediaPipe CDN. Desktop preview (has a pointer,
 * not kiosk) keeps the opt-in pill unchanged.
 */
"use strict";
(function () {
  const pill = document.getElementById("gesturePill");
  const label = document.getElementById("gestureLabel");
  const camera = document.getElementById("camera");
  const root = document.documentElement;
  if (!camera) return;

  // Advisory snapshot for the on-glass debug overlay (debug.js). Never an input.
  const debugState = { mode: "preview", active: false, model: "none", hand: false, open: false, label: "", error: null, swipe: null };
  function dbg(patch) {
    Object.assign(debugState, patch);
    window.lumenosGestureDebug = debugState;
    try { window.dispatchEvent(new CustomEvent("lumenos:gesture-debug", { detail: { ...debugState } })); } catch {}
    debugState.swipe = null;   // a swipe is an event, not a state
  }

  const KIOSK = document.body.classList.contains("kiosk") ||
    new URLSearchParams(location.search).get("kiosk") === "1";

  // The generic image uses native camhub scalar/input hooks. Browser capture is
  // a separate preview path; never seize a camera or fetch a model on image boot.
  if (KIOSK && new URLSearchParams(location.search).get("input") === "native") {
    root.setAttribute("data-input-source", "native");
    dbg({ mode: "native" });
    if (pill) pill.hidden = true;
    return;
  }

  const visionBase = "https://cdn.jsdelivr.net/npm/@mediapipe/tasks-vision@0.10.22-rc.20250304";
  const modelUrl = "https://storage.googleapis.com/mediapipe-models/hand_landmarker/hand_landmarker/float16/1/hand_landmarker.task";
  const LIVENESS_MS = 2000;   // no fresh sample within this -> publish unknown (fail-bright)

  const readSettings = () => { try { return JSON.parse(localStorage.getItem("lumenos.settings") || "{}"); } catch { return {}; } };
  const gestureOn = () => readSettings().gesture !== false;
  const idleSleepMs = () => Math.max(10, Number(readSettings().idleSleepSec) || 60) * 1000;
  const secure = window.isSecureContext && !!(navigator.mediaDevices && navigator.mediaDevices.getUserMedia);

  let tracker, stream, frame, origin, locked, absentSince, previousTime;
  let gen = 0;   // lifecycle generation: bumped by stop()/pagehide to cancel in-flight start()
  let sessionActive = false;   // a capture session is INTENDED (pending OR running) until stop();
                               // tracks intent across async gaps where `stream` is still undefined
  let cameraBlocked = false;   // getUserMedia reported no/denied device -> stop auto-retrying it

  // A model can finish after cancellation, or be retired by stop(). Release it
  // once and keep teardown failures from skipping camera/fail-bright cleanup.
  const releasedModels = new WeakSet();
  function releaseModel(model) {
    if (!model || (typeof model !== "object" && typeof model !== "function") || releasedModels.has(model)) return;
    releasedModels.add(model);
    try { if (typeof model.close === "function") model.close(); }
    catch (error) { console.warn("[gestures] model cleanup failed", error); }
  }

  /* ---------- presence (motion) from the same stream ---------- */
  const mcanvas = document.createElement("canvas"); mcanvas.width = 64; mcanvas.height = 48;
  const mctx = mcanvas.getContext("2d", { willReadFrequently: true });
  let prevPixels = null, lastMotionAt = 0, lastSampleAt = 0, present, fresh, motionCheckedAt = 0;

  // present: true | false | null(unknown). fresh: did we sample recently?
  function publishPresence(p, isFresh) {
    if (p === present && isFresh === fresh) return;
    present = p; fresh = isFresh;
    if (p === null || !isFresh) root.removeAttribute("data-presence");            // unknown/stale -> fail-bright (no dim)
    else root.setAttribute("data-presence", p ? "present" : "absent");
    const detail = { present: p, fresh: isFresh, ts: Date.now(), source: "browser-cam" };
    if (window.lumenos) window.lumenos.cameraPresence = detail;                     // latest advisory snapshot (mutable), NOT a wake input
    try { window.dispatchEvent(new CustomEvent("lumenos:presence", { detail })); } catch {}
  }
  function detectMotion(now) {
    if (now - motionCheckedAt < 120) return;   // ~8 Hz is plenty
    motionCheckedAt = now;
    try {
      mctx.drawImage(camera, 0, 0, mcanvas.width, mcanvas.height);
      const cur = mctx.getImageData(0, 0, mcanvas.width, mcanvas.height).data;
      if (prevPixels) {
        let diff = 0;
        for (let i = 0; i < cur.length; i += 4)
          diff += Math.abs(cur[i] - prevPixels[i]) + Math.abs(cur[i + 1] - prevPixels[i + 1]) + Math.abs(cur[i + 2] - prevPixels[i + 2]);
        if (diff / (cur.length / 4) > 14) lastMotionAt = now;   // PROVISIONAL threshold
      }
      prevPixels = cur.slice(0);
      lastSampleAt = now;
      publishPresence(now - lastMotionAt < idleSleepMs(), true);
    } catch { /* canvas not ready; liveness check below will mark stale */ }
  }

  function setLabel(t) { if (label) label.textContent = t; dbg({ label: t }); }
  function setActive(on) { if (pill) pill.setAttribute("aria-pressed", on ? "true" : "false"); dbg({ active: on, ...(on ? { error: null } : { model: "none", hand: false, open: false }) }); }

  function stop(msg) {
    gen++;                                   // cancel any in-flight start()
    sessionActive = false;                   // no intended session until a fresh start()
    cancelAnimationFrame(frame);
    if (stream) stream.getTracks().forEach((t) => t.stop());
    camera.srcObject = null;
    stream = undefined;
    const retired = tracker; tracker = undefined; releaseModel(retired);
    origin = undefined; prevPixels = null;
    present = undefined; fresh = undefined;  // reset cache so a restart re-publishes
    root.removeAttribute("data-presence");
    setActive(false);
    setLabel(msg || "Enable gestures");
  }

  /* ---------- hand swipe ---------- */
  function swipe(hand, now) {
    if (debugState.hand !== !!hand) dbg({ hand: !!hand, open: false });
    if (!hand) { origin = undefined; absentSince = absentSince ?? now; if (now - absentSince > 240) locked = false; return; }
    const dist = (p) => Math.hypot(p.x - hand[0].x, p.y - hand[0].y);
    const open = [8, 12, 16, 20].every((tip) => dist(hand[tip]) > dist(hand[tip - 2]) * 1.08);
    if (debugState.open !== open) dbg({ open });
    if (!open) { origin = undefined; absentSince = absentSince ?? now; if (now - absentSince > 240) locked = false; return; }
    absentSince = undefined;
    if (locked) return;
    const point = { x: 1 - hand[9].x, y: hand[9].y, time: now };   // flip X so it matches the user facing the mirror
    if (!origin || now - origin.time > 650 || Math.abs(origin.y - point.y) > 0.12) origin = point;
    const delta = point.x - origin.x;
    if (Math.abs(delta) < 0.18) return;
    (window.lumenos && window.lumenos.cycle) && window.lumenos.cycle(delta < 0 ? 1 : -1);
    dbg({ swipe: delta < 0 ? "next" : "prev" });
    locked = true;
    setLabel("Scene changed — lower your hand");
  }

  function loop(now) {
    try {
      if (camera.currentTime !== previousTime) {
        previousTime = camera.currentTime;
        if (camera.readyState >= 2) {
          detectMotion(now);
          if (tracker) { const res = tracker.detectForVideo(camera, now); swipe(res.landmarks && res.landmarks[0], now); }
        }
      }
      if (now - lastSampleAt > LIVENESS_MS) publishPresence(null, false);   // frozen/failed stream -> unknown, fail-bright
      frame = requestAnimationFrame(loop);
    } catch (e) {
      console.error("[gestures]", e);
      publishPresence(null, false);
      stop("Gestures stopped — arrows/drag still work");
    }
  }

  async function start() {
    if (!secure) { setLabel("Gestures need HTTPS or localhost"); return; }
    const myGen = ++gen;                     // this run's generation
    const cancelled = () => myGen !== gen;
    sessionActive = true;                    // claim the session synchronously, before any await,
                                             // so a disable during a pending getUserMedia still cancels us
    if (pill) pill.disabled = true;
    setLabel("Allow camera…");
    let s, t;                                // LOCAL handles — a cancelled run must touch only these,
                                             // never the global stream/srcObject a newer run may own
    try {
      s = await navigator.mediaDevices.getUserMedia({ video: { width: { ideal: 640 }, height: { ideal: 480 }, facingMode: "user" }, audio: false });
      if (cancelled()) { s.getTracks().forEach((x) => x.stop()); return; }   // stopped during await -> stop OUR stream, install nothing
      stream = s;
      camera.srcObject = s;
      await camera.play();
      if (cancelled()) {                      // a newer start() may already own the globals — only clear what is still ours
        s.getTracks().forEach((x) => x.stop());
        if (stream === s) stream = undefined;
        if (camera.srcObject === s) camera.srcObject = null;
        return;
      }
      // presence runs IMMEDIATELY, independent of the (optional) hand model
      lastMotionAt = lastSampleAt = performance.now();
      previousTime = -1; locked = false; absentSince = undefined;
      publishPresence(true, true);
      setActive(true);
      frame = requestAnimationFrame(loop);
      dbg({ model: "loading" });
      setLabel("Presence active — loading swipe model…");
      // optional hand model; its failure or slowness must NOT stall presence
      try {
        const { FilesetResolver, HandLandmarker } = await import(visionBase + "/vision_bundle.mjs");
        if (cancelled()) return;
        const fileset = await FilesetResolver.forVisionTasks(visionBase + "/wasm");
        if (cancelled()) return;
        t = await HandLandmarker.createFromOptions(fileset, { baseOptions: { modelAssetPath: modelUrl }, runningMode: "VIDEO", numHands: 1 });
        if (cancelled()) { releaseModel(t); return; }   // release the model we just built for a dead run
        tracker = t;
        dbg({ model: "ready" });
        setLabel("Swipe to change scene");
      } catch (e) {
        releaseModel(t);                                // release a partially-built/cancelled model
        console.warn("[gestures] hand model unavailable (presence still active):", e);
        if (!cancelled()) { dbg({ model: "offline" }); setLabel("Presence active (swipe offline)"); }
      }
    } catch (e) {
      console.error("[gestures]", e);
      if (s) s.getTracks().forEach((x) => x.stop());    // stop OUR stream only
      if (cancelled()) return;                           // a newer session owns the globals; leave them alone
      // a missing/denied/busy device will not recover on a 3s retry loop -> stop hammering it
      if (e && (e.name === "NotFoundError" || e.name === "NotReadableError" || e.name === "NotAllowedError" || e.name === "OverconstrainedError" || e.name === "SecurityError")) cameraBlocked = true;
      stop("Camera/model unavailable — check permissions & internet");
      dbg({ error: (e && e.name) || "camera error" });
    } finally {
      if (pill) pill.disabled = false;
    }
  }

  window.addEventListener("pagehide", () => stop());

  dbg({ mode: KIOSK ? "kiosk" : "preview" });
  if (KIOSK) {
    // Touchless: no pill, no tap. Auto-start and keep honoring the Settings toggle
    // (a periodic re-check, since there is no pill to click). NOTE: hiding the tap
    // Settings route leaves remote (SSH / settings.json) as the operator recovery
    // path until qualified gesture navigation exists — see docs; codex-mirror-2
    // owns the native nav design.
    const syncKiosk = () => {
      const on = gestureOn() && secure;
      // key off sessionActive, not `stream`: a start() pending on getUserMedia has no
      // stream yet but must still be cancellable, and must not be double-started.
      if (on && !sessionActive && !cameraBlocked) start();
      else if (!on && sessionActive) stop("gestures disabled");
    };
    syncKiosk();
    setInterval(syncKiosk, 3000);
    return;
  }

  /* ---------- preview (desktop, has a pointer): opt-in pill ---------- */
  if (!pill) return;
  pill.addEventListener("click", () => { if (sessionActive) stop(); else start(); });
  function sync() {
    const on = gestureOn();
    pill.hidden = !on;
    if (!on && sessionActive) stop();
    if (on && !sessionActive && !secure) setLabel("Gestures need HTTPS or localhost");
  }
  sync();
  setInterval(sync, 3000);
})();
