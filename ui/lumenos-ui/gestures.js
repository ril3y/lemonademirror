/* LumenOS hand-swipe gestures (preview / in-browser).
 *
 * Open palm, swipe left = next scene, right = previous — ported from the design
 * kit demo (MediaPipe tasks-vision HandLandmarker). This is the PREVIEW path; on
 * the real mirror the gesture signal comes from the device camera capability hook
 * feeding /run/lumenos, not from this browser code.
 *
 * Requirements the UI is honest about:
 *   - a SECURE CONTEXT (https or localhost) — getUserMedia is blocked on plain
 *     http at a LAN IP, so the pill says so instead of silently failing;
 *   - the viewing device needs a camera and internet reach to the MediaPipe CDN.
 * Controlled by Settings → gesture. Fully opt-in: the camera only starts on a tap.
 */
"use strict";
(function () {
  const pill = document.getElementById("gesturePill");
  const label = document.getElementById("gestureLabel");
  const dot = pill ? pill.querySelector(".dot") : null;
  const camera = document.getElementById("camera");
  if (!pill || !camera) return;

  const visionBase = "https://cdn.jsdelivr.net/npm/@mediapipe/tasks-vision@0.10.22-rc.20250304";
  const modelUrl = "https://storage.googleapis.com/mediapipe-models/hand_landmarker/hand_landmarker/float16/1/hand_landmarker.task";

  const readSettings = () => { try { return JSON.parse(localStorage.getItem("lumenos.settings") || "{}"); } catch { return {}; } };
  const gestureOn = () => readSettings().gesture !== false;
  const secure = window.isSecureContext && !!(navigator.mediaDevices && navigator.mediaDevices.getUserMedia);

  let tracker, stream, frame, origin, locked, absentSince, previousTime;

  function setLabel(t) { if (label) label.textContent = t; }
  function setActive(on) { pill.setAttribute("aria-pressed", on ? "true" : "false"); }

  function stop(msg) {
    cancelAnimationFrame(frame);
    if (stream) stream.getTracks().forEach((t) => t.stop());
    camera.srcObject = null;
    stream = undefined; origin = undefined;
    setActive(false);
    setLabel(msg || "Enable gestures");
  }

  // Detect an open palm and a horizontal swipe, then cycle the scene once.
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
        const res = tracker.detectForVideo(camera, now);
        swipe(res.landmarks && res.landmarks[0], now);
      }
      frame = requestAnimationFrame(loop);
    } catch (e) {
      console.error("[gestures]", e);
      stop("Gestures stopped — arrows/drag still work");
    }
  }

  async function start() {
    if (!secure) { setLabel("Gestures need HTTPS or localhost"); return; }
    pill.disabled = true;
    setLabel("Allow camera…");
    try {
      stream = await navigator.mediaDevices.getUserMedia({ video: { width: { ideal: 640 }, height: { ideal: 480 }, facingMode: "user" }, audio: false });
      camera.srcObject = stream;
      await camera.play();
      setLabel("Loading hand model…");
      if (!tracker) {
        const { FilesetResolver, HandLandmarker } = await import(visionBase + "/vision_bundle.mjs");
        const fileset = await FilesetResolver.forVisionTasks(visionBase + "/wasm");
        tracker = await HandLandmarker.createFromOptions(fileset, { baseOptions: { modelAssetPath: modelUrl }, runningMode: "VIDEO", numHands: 1 });
      }
      locked = false; absentSince = undefined; previousTime = -1;
      setActive(true);
      setLabel("Swipe to change scene");
      frame = requestAnimationFrame(loop);
    } catch (e) {
      console.error("[gestures]", e);
      stop("Camera/model unavailable — check permissions & internet");
    } finally {
      pill.disabled = false;
    }
  }

  pill.addEventListener("click", () => { if (stream) stop(); else start(); });
  window.addEventListener("pagehide", () => stop());

  // Show the pill only when gestures are enabled in Settings; re-check live.
  function sync() {
    const on = gestureOn();
    pill.hidden = !on;
    if (!on && stream) stop();
    if (on && !stream && !secure) setLabel("Gestures need HTTPS or localhost");
  }
  sync();
  setInterval(sync, 3000);
})();
