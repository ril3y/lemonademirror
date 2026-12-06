/* LumenOS hand-swipe gestures + camera presence.
 *
 * The mirror has NO touch input, so on the device (kiosk) this auto-starts the
 * camera — no tap, no button. ONE getUserMedia stream drives two things, because
 * the camera is a single-consumer device and nothing else may open it:
 *   1. hand gestures  — open palm, swipe left = next scene, right = previous
 *      (MediaPipe tasks-vision HandLandmarker);
 *   2. presence/motion — cheap 64x48 frame-differencing. Motion within the idle
 *      window => present; otherwise absent. Presence is published, never enforced
 *      here: it sets html[data-presence] (CSS stand-in dim) and fires a
 *      "lumenos:presence" event + window.lumenos.present for app.js / lumenos-dim
 *      to turn into real wake/sleep + backlight. This file owns the camera only.
 *
 * Requirements: a SECURE CONTEXT (localhost under cog qualifies; a plain-http LAN
 * IP does not), a camera, and internet to the MediaPipe CDN. In a desktop preview
 * (pointer present, not kiosk) it stays opt-in via the pill, unchanged.
 */
"use strict";
(function () {
  const pill = document.getElementById("gesturePill");
  const label = document.getElementById("gestureLabel");
  const camera = document.getElementById("camera");
  const root = document.documentElement;
  if (!camera) return;

  const KIOSK = document.body.classList.contains("kiosk") ||
    new URLSearchParams(location.search).get("kiosk") === "1";

  const visionBase = "https://cdn.jsdelivr.net/npm/@mediapipe/tasks-vision@0.10.22-rc.20250304";
  const modelUrl = "https://storage.googleapis.com/mediapipe-models/hand_landmarker/hand_landmarker/float16/1/hand_landmarker.task";

  const readSettings = () => { try { return JSON.parse(localStorage.getItem("lumenos.settings") || "{}"); } catch { return {}; } };
  const gestureOn = () => readSettings().gesture !== false;
  const idleSleepMs = () => Math.max(10, Number(readSettings().idleSleepSec) || 60) * 1000;
  const secure = window.isSecureContext && !!(navigator.mediaDevices && navigator.mediaDevices.getUserMedia);

  let tracker, stream, frame, origin, locked, absentSince, previousTime;

  /* ---------- presence (motion) from the same stream ---------- */
  const mcanvas = document.createElement("canvas"); mcanvas.width = 64; mcanvas.height = 48;
  const mctx = mcanvas.getContext("2d", { willReadFrequently: true });
  let prevPixels = null, lastMotionAt = 0, present = null, motionCheckedAt = 0;

  function publishPresence(p) {
    if (p === present) return;
    present = p;
    root.setAttribute("data-presence", p ? "present" : "absent");
    try { window.dispatchEvent(new CustomEvent("lumenos:presence", { detail: { present: p } })); } catch {}
  }
  function detectMotion(now) {
    if (now - motionCheckedAt < 120) return;   // ~8 Hz is plenty for presence
    motionCheckedAt = now;
    try {
      mctx.drawImage(camera, 0, 0, mcanvas.width, mcanvas.height);
      const cur = mctx.getImageData(0, 0, mcanvas.width, mcanvas.height).data;
      if (prevPixels) {
        let diff = 0;
        for (let i = 0; i < cur.length; i += 4)
          diff += Math.abs(cur[i] - prevPixels[i]) + Math.abs(cur[i + 1] - prevPixels[i + 1]) + Math.abs(cur[i + 2] - prevPixels[i + 2]);
        if (diff / (cur.length / 4) > 14) lastMotionAt = now;   // per-pixel mean delta threshold
      }
      prevPixels = cur.slice(0);
      publishPresence(now - lastMotionAt < idleSleepMs());
    } catch { /* frame not ready */ }
  }

  function setLabel(t) { if (label) label.textContent = t; }
  function setActive(on) { if (pill) pill.setAttribute("aria-pressed", on ? "true" : "false"); }

  function stop(msg) {
    cancelAnimationFrame(frame);
    if (stream) stream.getTracks().forEach((t) => t.stop());
    camera.srcObject = null;
    stream = undefined; origin = undefined; prevPixels = null;
    root.removeAttribute("data-presence");
    setActive(false);
    setLabel(msg || "Enable gestures");
  }

  /* ---------- hand swipe ---------- */
  function swipe(hand, now) {
    if (!hand) { origin = undefined; absentSince = absentSince ?? now; if (now - absentSince > 240) locked = false; return; }
    const dist = (p) => Math.hypot(p.x - hand[0].x, p.y - hand[0].y);
    const open = [8, 12, 16, 20].every((tip) => dist(hand[tip]) > dist(hand[tip - 2]) * 1.08);
    if (!open) { origin = undefined; absentSince = absentSince ?? now; if (now - absentSince > 240) locked = false; return; }
    absentSince = undefined;
    if (locked) return;
    const point = { x: 1 - hand[9].x, y: hand[9].y, time: now };   // flip X so it matches the user facing the mirror
    if (!origin || now - origin.time > 650 || Math.abs(origin.y - point.y) > 0.12) origin = point;
    const delta = point.x - origin.x;
    if (Math.abs(delta) < 0.18) return;
    (window.lumenos && window.lumenos.cycle) && window.lumenos.cycle(delta < 0 ? 1 : -1);
    locked = true;
    setLabel("Scene changed — lower your hand");
  }

  function loop(now) {
    try {
      if (camera.readyState >= 2 && camera.currentTime !== previousTime) {
        previousTime = camera.currentTime;
        detectMotion(now);
        if (tracker) { const res = tracker.detectForVideo(camera, now); swipe(res.landmarks && res.landmarks[0], now); }
      }
      frame = requestAnimationFrame(loop);
    } catch (e) {
      console.error("[gestures]", e);
      stop("Gestures stopped — arrows/drag still work");
    }
  }

  async function start() {
    if (!secure) { setLabel("Gestures need HTTPS or localhost"); return; }
    if (pill) pill.disabled = true;
    setLabel("Allow camera…");
    try {
      stream = await navigator.mediaDevices.getUserMedia({ video: { width: { ideal: 640 }, height: { ideal: 480 }, facingMode: "user" }, audio: false });
      camera.srcObject = stream;
      await camera.play();
      lastMotionAt = performance.now();      // start awake; require real stillness to sleep
      publishPresence(true);
      setLabel("Loading hand model…");
      try {
        const { FilesetResolver, HandLandmarker } = await import(visionBase + "/vision_bundle.mjs");
        const fileset = await FilesetResolver.forVisionTasks(visionBase + "/wasm");
        tracker = await HandLandmarker.createFromOptions(fileset, { baseOptions: { modelAssetPath: modelUrl }, runningMode: "VIDEO", numHands: 1 });
      } catch (e) {
        console.warn("[gestures] hand model unavailable (presence still active):", e);   // presence works offline; swipe needs the CDN
      }
      locked = false; absentSince = undefined; previousTime = -1;
      setActive(true);
      setLabel(tracker ? "Swipe to change scene" : "Presence active (no swipe: CDN offline)");
      frame = requestAnimationFrame(loop);
    } catch (e) {
      console.error("[gestures]", e);
      stop("Camera/model unavailable — check permissions & internet");
    } finally {
      if (pill) pill.disabled = false;
    }
  }

  window.addEventListener("pagehide", () => stop());

  if (KIOSK) {
    // Touchless mirror: no pill, no tap. Auto-start when gestures are enabled.
    if (gestureOn() && secure) start();
    return;
  }

  /* ---------- preview (desktop, has a pointer): opt-in pill ---------- */
  if (!pill) return;
  pill.addEventListener("click", () => { if (stream) stop(); else start(); });
  function sync() {
    const on = gestureOn();
    pill.hidden = !on;
    if (!on && stream) stop();
    if (on && !stream && !secure) setLabel("Gestures need HTTPS or localhost");
  }
  sync();
  setInterval(sync, 3000);
})();
