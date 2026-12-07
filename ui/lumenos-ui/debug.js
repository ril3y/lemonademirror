/* LumenOS on-glass debug overlay.
 *
 * Loaded only when the page URL carries ?debug=1 (see app.js). The packaged
 * image server redirects every query except kiosk=1&input=native, so this can
 * never activate on a production image; it is a development-deploy tool.
 *
 * It draws ./debug.json, published by services/lumenos-debug/lumenos-debug-probe.py,
 * so a person standing at the mirror gets feedback while testing dimming,
 * presence and gestures: an upright camera preview with the changed cells
 * highlighted, both motion scores against their thresholds, the presence files,
 * the dim policy with a countdown, the measured backlight, service states, the
 * browser gesture state and a timestamped event log. Big centre banners flash on
 * motion, policy changes and swipes so they are readable from across the room.
 *
 * No probe running -> no debug.json -> the overlay stays hidden and this idles.
 */
"use strict";

const FAST_MS = 100, IDLE_MS = 3000, STALE_S = 3;
const CSS = `
#dbg { position: fixed; left: 24px; right: 24px; bottom: 24px; z-index: 2147483000;
  font: 500 26px/1.3 ui-monospace, "DejaVu Sans Mono", monospace; color: #d8ffe4;
  background: rgba(0,14,8,.88); border: 2px solid #2bd66f; border-radius: 18px; padding: 18px 20px; }
#dbg[hidden] { display: none; }
#dbg h1 { margin: 0 0 12px; font-size: 28px; letter-spacing: .12em; color: #2bd66f; display: flex; justify-content: space-between; align-items: baseline; }
#dbg h1 .fps { font-size: 40px; font-weight: 800; letter-spacing: 0; color: #fff; }
#dbg h1 .fps.hot { color: #ffd34d; }
#dbg .cols { display: flex; gap: 20px; align-items: flex-start; }
#dbg .cam { flex: none; text-align: center; font-size: 20px; color: #8fc7a4; }
#dbg canvas { display: block; width: 315px; height: 560px; background: #000; border: 1px solid #2bd66f; image-rendering: pixelated; }
#dbg .palm { margin-top: 10px; display: flex; gap: 10px; align-items: center; text-align: left; font-size: 22px; }
#dbg .palm canvas { width: 115px; height: 166px; flex: none; }
#dbg .side { flex: 1; min-width: 0; }
#dbg .row { margin: 0 0 10px; }
#dbg .k { color: #8fc7a4; font-size: 20px; letter-spacing: .1em; text-transform: uppercase; }
#dbg .v { font-size: 30px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#dbg .big { font-size: 54px; font-weight: 700; line-height: 1.1; }
#dbg .bar { position: relative; height: 22px; background: #0d2a1b; border-radius: 6px; overflow: hidden; margin-top: 4px; }
#dbg .bar i { position: absolute; left: 0; top: 0; bottom: 0; background: #2bd66f; }
#dbg .bar b { position: absolute; top: 0; bottom: 0; width: 3px; background: #fff; }
#dbg .hot { color: #ffd34d; } #dbg .bad { color: #ff6b5e; } #dbg .ok { color: #2bd66f; } #dbg .dimtxt { color: #8fc7a4; }
#dbg .bar i.hot { background: #ffd34d; }
#dbg .log { margin-top: 12px; border-top: 1px solid #1e6b3f; padding-top: 10px; font-size: 21px; color: #b9e8c9; }
#dbg .log div { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#dbgWiz { position: fixed; left: 24px; right: 24px; top: 24px; z-index: 2147483002; text-align: center;
  font: 600 30px/1.25 system-ui, sans-serif; color: #fff; background: rgba(0,0,0,.9);
  border: 4px solid #ffd34d; border-radius: 22px; padding: 22px 24px; }
#dbgWiz[hidden] { display: none; }
#dbgWiz.go { border-color: #2bd66f; } #dbgWiz.done { border-color: #8fc7a4; }
#dbgWiz .wt { font-size: 26px; letter-spacing: .1em; text-transform: uppercase; color: #8fc7a4; }
#dbgWiz .ws { font-size: 72px; font-weight: 800; line-height: 1.1; margin: 14px 0; }
#dbgWiz .wp { font-size: 54px; font-weight: 800; color: #ffd34d; }
#dbgWiz.go .wp { color: #2bd66f; }
#dbgWiz .wb { height: 16px; background: #222; border-radius: 8px; overflow: hidden; margin: 12px 0; }
#dbgWiz .wb i { display: block; height: 100%; background: currentColor; color: #ffd34d; }
#dbgWiz.go .wb i { color: #2bd66f; }
#dbgWiz .wl { font-size: 26px; color: #b9e8c9; min-height: 34px; }
#dbgWiz .wl.bad { color: #ff6b5e; }
#dbgFlash { position: fixed; left: 0; right: 0; top: 30%; z-index: 2147483001; text-align: center;
  font: 800 120px/1 system-ui, sans-serif; color: #ffd34d; text-shadow: 0 0 40px rgba(255,211,77,.7);
  opacity: 0; transition: opacity 500ms; pointer-events: none; }
#dbgFlash.on { opacity: 1; transition: none; }
`;

const el = (tag, attrs = {}, kids = []) => {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) k === "text" ? (node.textContent = v) : node.setAttribute(k, v);
  for (const kid of kids) node.append(kid);
  return node;
};
const fmt = (v, unit = "", digits = 1) => (v === null || v === undefined) ? "—" : `${Number(v).toFixed(digits)}${unit}`;
const clock = (ts) => new Date(ts * 1000).toLocaleTimeString([], { hour12: false });

function build() {
  document.head.append(el("style", { text: CSS }));
  const f = {};
  const row = (key, label, extra = []) => {
    f[key] = el("div", { class: "v" });
    return el("div", { class: "row" }, [el("div", { class: "k", text: label }), f[key], ...extra]);
  };
  const bar = (key) => { f[key] = el("i"); f[key + "Mark"] = el("b"); return el("div", { class: "bar" }, [f[key], f[key + "Mark"]]); };
  f.canvas = el("canvas", { width: "90", height: "160" });
  f.camNote = el("div", { text: "camera" });
  f.head = el("span", { text: "" });
  f.log = el("div", { class: "log" });
  f.dimBig = el("div", { class: "big" });
  const panel = el("div", { id: "dbg", hidden: "" }, [
    el("h1", {}, [el("span", { text: "DEBUG" }), (f.fpsUi = el("span", { class: "fps" })), (f.fpsCam = el("span", { class: "fps" })), f.head]),
    el("div", { class: "cols" }, [
      el("div", { class: "cam" }, [el("div", { text: "▲ up · mirror view" }), f.canvas, f.camNote,
        el("div", { class: "palm" }, [(f.palmCanvas = el("canvas", { width: "115", height: "166" })), (f.palmNote = el("div", { text: "hand shape: —" }))])]),
      el("div", { class: "side" }, [
        el("div", { class: "row" }, [el("div", { class: "k", text: "dimmer" }), f.dimBig]),
        row("dim", "policy / countdown"),
        row("rates", "camera fps"),
        row("screen", "screen fps"),
        row("bl", "backlight (measured)"),
        row("changed", "motion · changed cells", [bar("changedBar")]),
        row("mean", "motion · mean abs diff", [bar("meanBar")]),
        row("presence", "presence feeder"),
        row("feeder", "feeder score (what the dimmer acts on)", [bar("feederBar")]),
        row("units", "services"),
        row("signal", "hand signals (native · experimental)"),
        row("gesture", "gestures (browser)"),
      ]),
    ]),
    f.log,
  ]);
  f.panel = panel;
  f.flash = el("div", { id: "dbgFlash" });
  f.wizTitle = el("div", { class: "wt" }); f.wizSay = el("div", { class: "ws" });
  f.wizPhase = el("div", { class: "wp" }); f.wizBar = el("i"); f.wizLast = el("div", { class: "wl" });
  f.wiz = el("div", { id: "dbgWiz", hidden: "" }, [f.wizTitle, f.wizSay, f.wizPhase, el("div", { class: "wb" }, [f.wizBar]), f.wizLast]);
  document.body.append(panel, f.flash, f.wiz);
  return f;
}

const f = build();
const ctx = f.canvas.getContext("2d");
let flashTimer = null, lastEventTs = 0, primed = false, lastMode = null, lastSignalTs = 0;
const ARROW = { left: "◀ LEFT", right: "RIGHT ▶", up: "▲ UP", down: "▼ DOWN" };

function flash(text, ms = 1200) {
  f.flash.textContent = text;
  f.flash.classList.add("on");
  clearTimeout(flashTimer);
  flashTimer = setTimeout(() => f.flash.classList.remove("on"), ms);
}

function setBar(key, value, threshold, max) {
  const pct = (v) => `${Math.max(0, Math.min(100, 100 * (v || 0) / max))}%`;
  f[key].style.width = pct(value);
  f[key].classList.toggle("hot", value !== null && value >= threshold);
  f[key + "Mark"].style.left = pct(threshold);
}

function drawCamera(d) {
  const cam = d.camera, m = d.motion;
  if (f.canvas.width !== cam.w || f.canvas.height !== cam.h) { f.canvas.width = cam.w; f.canvas.height = cam.h; }
  if (d.frame) {
    const raw = atob(d.frame);
    if (raw.length === cam.w * cam.h) {
      const image = ctx.createImageData(cam.w, cam.h);
      for (let i = 0, o = 0; i < raw.length; i++, o += 4) {
        const y = raw.charCodeAt(i);
        image.data[o] = image.data[o + 1] = image.data[o + 2] = y; image.data[o + 3] = 255;
      }
      ctx.putImageData(image, 0, 0);
    }
  } else {
    ctx.fillStyle = "#000"; ctx.fillRect(0, 0, cam.w, cam.h);
  }
  if (m.mask && m.mask.length === m.gx * m.gy) {
    const cw = cam.w / m.gx, ch = cam.h / m.gy;
    ctx.fillStyle = "rgba(255,60,40,.55)";
    for (let i = 0; i < m.mask.length; i++)
      if (m.mask[i] === "1") ctx.fillRect((i % m.gx) * cw, Math.floor(i / m.gx) * ch, cw, ch);
  }
  const g = d.gesture;
  if (g && g.trail && g.trail.length > 1) {          // where the moving thing went
    ctx.strokeStyle = "#ffd34d"; ctx.lineWidth = 2; ctx.beginPath();
    g.trail.forEach(([x, y], i) => i ? ctx.lineTo(x * cam.w, y * cam.h) : ctx.moveTo(x * cam.w, y * cam.h));
    ctx.stroke();
  }
  if (g && g.armed && g.armedAt) {                   // green ring: armed here, swipe now
    ctx.strokeStyle = "#2bd66f"; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.arc(g.armedAt[0] * cam.w, g.armedAt[1] * cam.h, 9, 0, 7); ctx.stroke();
  }
  if (g && g.centroid) {
    ctx.fillStyle = g.locked ? "#ff6b5e" : "#ffd34d";
    ctx.beginPath(); ctx.arc(g.centroid[0] * cam.w, g.centroid[1] * cam.h, 4, 0, 7); ctx.fill();
  }
  f.camNote.textContent = cam.ok
    ? `luma ${fmt(cam.luma, "", 0)} · rot ${cam.rotate}°${d.frame ? "" : " · preview off"}`
    : `NO CAMERA${cam.error ? " · " + cam.error : ""}`;
  f.camNote.className = cam.ok ? "" : "bad";
}

// Screen rate: how often the browser actually paints (requestAnimationFrame),
// plus the worst gap in the window, which is what a dropped frame looks like.
const screenRate = { fps: null, worst: null, frames: 0, since: performance.now(), last: 0, gap: 0 };
function countFrame(now) {
  if (screenRate.last) screenRate.gap = Math.max(screenRate.gap, now - screenRate.last);
  screenRate.last = now; screenRate.frames++;
  if (now - screenRate.since >= 1000) {
    window.lumenosUiFps = { fps: Math.round(1000 * screenRate.frames / (now - screenRate.since)), worstMs: Math.round(screenRate.gap) };
    screenRate.fps = Math.round(1000 * screenRate.frames / (now - screenRate.since));
    screenRate.worst = Math.round(screenRate.gap);
    screenRate.frames = 0; screenRate.gap = 0; screenRate.since = now;
  }
  requestAnimationFrame(countFrame);
}
requestAnimationFrame(countFrame);

// Wizard: scripted instructions from the probe (services/lumenos-debug/wizards/*.json).
// Large enough to read from where the person is standing.
function renderWizard(w) {
  f.wiz.hidden = !w;
  if (!w) return;
  const mark = (ok) => ok === true ? "✓" : ok === false ? "✗" : "•";
  const last = w.last ? `${mark(w.last.ok)} ${w.last.id}${w.last.checks.filter((c) => !c.ok).map((c) => ` — ${c.label}: got ${JSON.stringify(c.got)}`).join("")}` : "";
  f.wizLast.textContent = last; f.wizLast.className = "wl" + (w.last && w.last.ok === false ? " bad" : "");
  if (w.done) {
    f.wiz.className = "done";
    f.wizTitle.textContent = w.title;
    f.wizSay.textContent = w.cancelled ? "CANCELLED" : "DONE — you can step away";
    f.wizPhase.textContent = w.passed + w.failed ? `${w.passed} passed · ${w.failed} failed` : "captured";
    f.wizBar.style.width = "100%";
    return;
  }
  f.wiz.className = w.phase === "go" ? "go" : "";
  f.wizSay.textContent = w.say;
  if (w.phase === "waiting") {                     // sits here until a raised, held hand starts it
    f.wizTitle.textContent = `${w.title} · ${w.total} steps`;
    f.wizPhase.textContent = "WAITING FOR YOU";
    f.wizBar.style.width = "0%";
    return;
  }
  f.wizTitle.textContent = `${w.title} · step ${w.step} of ${w.total}`;
  f.wizPhase.textContent = w.phase === "go" ? `GO  ${Math.ceil(w.remaining)}` : `GET READY  ${Math.ceil(w.remaining)}`;
  f.wizBar.style.width = `${w.length ? 100 * (1 - w.remaining / w.length) : 100}%`;
}

// Hand-shape view: the silhouette the palm check judged, with its finger band.
let palmDrawn = 0;
function renderPalm(g, ts) {
  const p = g && g.palm;
  if (!g || !g.palmEnabled) { f.palmNote.textContent = "hand shape: off"; return; }
  if (!p) { f.palmNote.textContent = "hand shape: raise a hand and hold"; f.palmNote.className = "dimtxt"; return; }
  const age = ts - p.ts;
  f.palmNote.textContent = `${p.open ? "OPEN PALM" : "not a palm"} · ${p.fingers} finger${p.fingers === 1 ? "" : "s"}${p.why ? " · " + p.why : ""} · ${fmt(age, "s", 0)} ago${g.palmGate ? "" : " · not gating"}`;
  f.palmNote.className = p.open ? "ok" : "bad";
  if (!p.mask || p.ts === palmDrawn) return;
  const raw = atob(p.mask);
  if (raw.length !== p.w * p.h) return;
  palmDrawn = p.ts;
  const c = f.palmCanvas, pc = c.getContext("2d");
  c.width = p.w; c.height = p.h;
  const image = pc.createImageData(p.w, p.h);
  for (let i = 0, o = 0; i < raw.length; i++, o += 4) {
    const on = raw.charCodeAt(i) ? 255 : 0;
    image.data[o] = on; image.data[o + 1] = on; image.data[o + 2] = on; image.data[o + 3] = 255;
  }
  pc.putImageData(image, 0, 0);
  if (p.top !== null) {                               // the rows where fingers were counted
    pc.strokeStyle = p.open ? "#2bd66f" : "#ff6b5e"; pc.lineWidth = 2;
    pc.strokeRect(1, p.top, p.w - 2, p.band);
  }
}

function gestureText() {
  const g = window.lumenosGestureDebug;
  if (!g) return ["not loaded", "dimtxt"];
  if (g.mode === "native") return ["native input mode — browser capture off", "dimtxt"];
  if (g.error) return [`${g.error} — ${g.label || ""}`, "bad"];
  const hand = g.model === "ready" ? (g.hand ? (g.open ? " · OPEN HAND" : " · hand (closed)") : " · no hand") : "";
  return [`${g.label || "idle"} · model ${g.model || "none"}${hand}`, g.hand ? "hot" : (g.active ? "ok" : "dimtxt")];
}

function render(d) {
  const p = d.policy || {}, bl = d.backlight, m = d.motion, pr = d.presence;
  renderWizard(d.wizard);
  f.head.textContent = `${clock(d.ts)} · probe ${fmt(d.uptime, "s", 0)}`;
  drawCamera(d);

  // dimmer: the one line to watch during a dim test
  let big = "—", cls = "dimtxt", detail = p.error || "policy unavailable";
  if (p.ok) {
    if (p.quiet) { big = "QUIET HOURS"; cls = "hot"; }
    else if (p.status !== "fresh") { big = "NO SOURCE → FULL"; cls = "dimtxt"; }
    else if (p.mode === "off") { big = "OFF"; cls = "bad"; }
    else if (p.mode === "predim") { big = `OFF IN ${fmt(p.offIn, "s", 0)}`; cls = "bad"; }
    else { big = (p.predimIn ?? p.offIn) > 0 ? `DIM IN ${fmt(p.predimIn ?? p.offIn, "s", 0)}` : "FULL"; cls = "ok"; }
    detail = `${p.mode} · ${p.status} · idle ${fmt(p.presenceAge, "s", 0)} / ${fmt(p.idleTimeout, "s", 0)} (lead ${fmt(p.predimLead, "s", 0)})`;
  }
  f.dimBig.textContent = big; f.dimBig.className = "big " + cls;
  f.dim.textContent = detail;
  const camera = d.camera;
  f.rates.textContent = `${fmt(camera.sourceFps, "", 0)} fps · analysed ${fmt(camera.fps, "", 0)}`;
  f.rates.className = "v " + (camera.ok && camera.sourceFps >= 20 ? "ok" : "hot");
  f.fpsUi.textContent = `UI ${screenRate.fps ?? "—"} fps`;
  f.fpsUi.className = "fps" + ((screenRate.fps ?? 0) >= 30 ? "" : " hot");
  f.fpsCam.textContent = `CAM ${fmt(camera.sourceFps, "", 0)} fps`;
  f.fpsCam.className = "fps" + (camera.ok && camera.sourceFps >= 20 ? "" : " hot");
  f.screen.textContent = `${screenRate.fps ?? "—"} fps · worst gap ${screenRate.worst ?? "—"} ms`;
  f.screen.className = "v " + ((screenRate.fps ?? 0) >= 30 ? "ok" : "hot");
  f.bl.textContent = bl ? `${bl.brightness}/${bl.max_brightness} · power ${bl.bl_power === 0 ? "on" : "OFF"}` : "no backlight device";
  f.bl.className = "v " + (bl && bl.lit ? "ok" : "bad");

  f.changed.textContent = `${fmt(m.changedPct, "%")}  (thr ${m.changedThreshold}% · 10s max ${fmt(m.recentMax, "%")} med ${fmt(m.recentMedian, "%")})`;
  f.changed.className = "v " + (m.moving ? "hot" : "");
  setBar("changedBar", m.changedPct, m.changedThreshold, 50);
  f.mean.textContent = `${fmt(m.meanAbs, "", 2)}  (thr ${m.meanThreshold} · exposure shift ${fmt(m.shift, "", 1)})`;
  f.mean.className = "v " + (m.meanAbs !== null && m.meanAbs >= m.meanThreshold ? "hot" : "");
  setBar("meanBar", m.meanAbs, m.meanThreshold, 20);

  const feederAlive = pr.heartbeatAge !== null && p.ok && pr.heartbeatAge <= p.heartbeatMaxAge;
  f.presence.textContent = pr.lastMotionAge === null && pr.heartbeatAge === null
    ? "no presence files (no feeder running)"
    : `last motion ${fmt(pr.lastMotionAge, "s", 0)} ago · heartbeat ${fmt(pr.heartbeatAge, "s")} ${feederAlive ? "alive" : "STALE"}`;
  f.presence.className = "v " + (feederAlive ? "ok" : "dimtxt");
  // what the REAL feeder scored (the bars above are the probe's own comparators)
  const fd = pr.feeder && Math.abs(d.ts - pr.feeder.ts) < 3 ? pr.feeder : null;
  f.feeder.textContent = fd ? `${fmt(fd.score, "%")}  (thr ${fd.threshold}%)${fd.motion ? "  MOTION" : ""}` : "feeder not publishing a score";
  f.feeder.className = "v " + (fd ? (fd.motion ? "hot" : "") : "dimtxt");
  setBar("feederBar", fd ? fd.score : null, fd ? fd.threshold : 0, 50);

  f.units.textContent = Object.entries(d.units || {}).map(([u, s]) => `${s === "active" ? "●" : "○"}${u.replace("lumenos-", "")}`).join(" ");
  const sig = d.gesture || {}, last = sig.last;
  renderPalm(d.gesture, d.ts);
  const tracking = sig.restFor > 0 && !sig.armed ? `resting ${fmt(sig.restFor, "s")}` : sig.armed ? `ARMED ${fmt(sig.armedFor, "s")} — swipe now`
    : sig.centroid ? `moving${sig.locked ? " · locked until still" : (sig.gate ? " · hold still to arm" : "")}`
    : (sig.gate ? "raise hand, hold still" : "nothing moving");
  f.signal.textContent = `${tracking} · last: ${last ? `${ARROW[last.dir]} ${fmt(d.ts - last.ts, "s", 0)} ago` : "none"}`;
  f.signal.className = "v " + (sig.armed ? "ok" : (sig.centroid ? "hot" : "dimtxt"));
  if (last && last.ts > lastSignalTs) {
    if (primed) {
      flash(ARROW[last.dir], 1500);
      // Debug-only: let a left/right signal drive the UI so the test feels real.
      if (last.dir === "left" || last.dir === "right") window.lumenos?.cycle?.(last.dir === "left" ? 1 : -1);
    }
    lastSignalTs = last.ts;
  }
  const [gtext, gcls] = gestureText();
  f.gesture.textContent = gtext; f.gesture.className = "v " + gcls;

  f.log.replaceChildren(...(d.events || []).slice(-7).map((e) => el("div", { text: `${clock(e.ts)}  ${e.msg}` })));

  // banners: only for things that happen after the overlay first appears
  for (const e of d.events || []) {
    if (e.ts <= lastEventTs) continue;
    lastEventTs = e.ts;
    if (!primed) continue;
    if (e.msg.startsWith("OPEN PALM")) flash("✋ PALM", 900);
    else if (e.msg.startsWith("held, but not")) flash("NOT A PALM", 900);
    else if (e.msg.startsWith("hand held still")) flash("✋ READY", 900);
    else if (e.msg.startsWith("motion:") && !(d.gesture && d.gesture.gate)) flash("MOTION", 700);
    else if (e.msg.startsWith("dim policy ->")) flash(e.msg.split("-> ")[1].split(" ")[0], 1500);
  }
  if (primed && p.ok && lastMode === "off" && p.mode !== "off") flash("WAKE", 1500);
  lastMode = p.ok ? p.mode : lastMode;
  primed = true;
}

window.addEventListener("lumenos:gesture-debug", (event) => {
  const g = event.detail || {};
  if (g.swipe && !f.panel.hidden) flash(g.swipe === "next" ? "SWIPE ◀ NEXT" : "SWIPE ▶ PREV", 1500);
});

async function poll() {
  let data = null;
  try {
    const r = await fetch("debug.json?_=" + Date.now(), { cache: "no-store", signal: AbortSignal.timeout(2000) });
    if (r.ok) data = await r.json();
  } catch { /* probe not running */ }
  const live = !!data && data.api === 1 && Math.abs(Date.now() / 1000 - data.ts) < STALE_S;
  f.panel.hidden = !live;
  if (!live) f.wiz.hidden = true;
  if (live) { try { render(data); } catch (error) { console.error("[debug]", error); } }
  else primed = false;
  setTimeout(poll, live ? FAST_MS : IDLE_MS);
}
poll();
