/* LumenOS Settings — first app on the reusable component library (widgets.css).
 * Starts with QUIET HOURS (downtime): a window where the mirror stays dark and
 * motion does NOT wake it. Settings persist to localStorage for the preview and
 * are POSTed to an on-device settings writer (best-effort; 404 in preview is OK).
 *
 * Shared contract -> /etc/lumenos/settings.json (read by lumenos-ui-state.py and
 * enforced by lumenos-dim):
 *   { quietHours:{enabled,start:"HH:MM",end:"HH:MM",allowManualWake},
 *     sceneMode, idleSleepSec, units, gesture }
 */
"use strict";
const KEY = "lumenos.settings";
const DEFAULTS = {
  quietHours: { enabled: false, start: "22:00", end: "06:30", allowManualWake: false, nightClock: false },
  sceneMode: "auto",      // auto | day | sunset | night
  displayStyle: "mirror", // mirror (sparse widgets on black, max reflection) | immersive (full scene)
  wordmark: "onwake",     // onwake (brief greeting) | always | never
  idleSleepSec: 60,
  units: "F",             // F | C
  gesture: true,
};

function load() {
  try { return deepMerge(structuredClone(DEFAULTS), JSON.parse(localStorage.getItem(KEY) || "{}")); }
  catch { return structuredClone(DEFAULTS); }
}
function deepMerge(base, over) {
  for (const k in over) {
    if (over[k] && typeof over[k] === "object" && !Array.isArray(over[k])) deepMerge(base[k] = base[k] || {}, over[k]);
    else base[k] = over[k];
  }
  return base;
}
let S = load();

function save() {
  localStorage.setItem(KEY, JSON.stringify(S));
  // on-device persistence (a small local writer owns /etc/lumenos/settings.json)
  fetch("save", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify(S) })
    .catch(() => {});   // preview has no writer; localStorage is the source of truth there
  applyPreviewScene();
}

/* reflect sceneMode immediately in the preview via the same data-scene hook */
function applyPreviewScene() {
  if (S.sceneMode !== "auto") document.documentElement.setAttribute("data-scene", S.sceneMode);
}

function quietSummary() {
  if (!S.quietHours.enabled) return "Off — the mirror wakes normally";
  const wake = S.quietHours.allowManualWake ? " · manual tap can wake" : " · stays dark";
  return `Dark ${S.quietHours.start}–${S.quietHours.end}${wake}`;
}

/* ---------- render helpers (the reusable interface) ---------- */
const el = (tag, attrs = {}, kids = []) => {
  const n = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k === "class") n.className = v;
    else if (k.startsWith("on") && typeof v === "function") n.addEventListener(k.slice(2), v);
    else if (v !== null && v !== false) n.setAttribute(k, v === true ? "" : v);
  }
  for (const c of [].concat(kids)) n.append(c);
  return n;
};
function toggle(checked, onChange) {
  const input = el("input", { type: "checkbox", role: "switch", ...(checked ? { checked: true } : {}), onchange: (e) => onChange(e.target.checked) });
  return el("label", { class: "toggle" }, [input, el("span", { class: "track" }), el("span", { class: "knob" })]);
}
function timeField(value, onChange) {
  return el("input", { class: "field", type: "time", value, onchange: (e) => onChange(e.target.value) });
}
function segmented(options, value, onChange) {
  const wrap = el("div", { class: "segmented", role: "group" });
  for (const [val, label] of options)
    wrap.append(el("button", { type: "button", "aria-pressed": val === value, onclick: () => onChange(val) }, [label]));
  return wrap;
}
function row(name, sub, control) {
  return el("div", { class: "row" }, [
    el("div", { class: "label" }, [el("span", { class: "name" }, [name]), ...(sub ? [el("span", { class: "sub" }, [sub])] : [])]),
    el("div", { class: "control" }, [control]),
  ]);
}
function panel(title, rows) {
  return el("div", { class: "panel" }, [el("div", { class: "panel-title" }, [title]), ...rows]);
}

/* ---------- build the page ---------- */
function render() {
  const body = document.getElementById("body");
  body.replaceChildren(
    panel("Quiet hours", [
      row("Downtime", quietSummary(), toggle(S.quietHours.enabled, (v) => { S.quietHours.enabled = v; save(); render(); })),
      ...(S.quietHours.enabled ? [
        row("Sleep at", "mirror goes dark", timeField(S.quietHours.start, (v) => { S.quietHours.start = v; save(); render(); })),
        row("Wake at", "mirror resumes", timeField(S.quietHours.end, (v) => { S.quietHours.end = v; save(); render(); })),
        row("Allow manual wake", "motion never wakes it; a tap would — but no tap input is wired yet (unavailable)", toggle(S.quietHours.allowManualWake, (v) => { S.quietHours.allowManualWake = v; save(); render(); })),
        row("Night clock", "dim clock vs full dark (LCD backlight is global, not per-pixel) · preview only, not yet enforced", toggle(S.quietHours.nightClock, (v) => { S.quietHours.nightClock = v; save(); render(); })),
      ] : []),
    ]),
    panel("Display", [
      row("Style", "Mirror = sparse glowing widgets on black (max reflection); Immersive = full scene/photo", segmented(
        [["mirror", "Mirror"], ["immersive", "Immersive"]],
        S.displayStyle, (v) => { S.displayStyle = v; save(); render(); })),
      row("Scene", "auto follows the light sensor", segmented(
        [["auto", "Auto"], ["day", "Day"], ["sunset", "Sunset"], ["night", "Night"]],
        S.sceneMode, (v) => { S.sceneMode = v; save(); render(); })),
      row("Sleep after", "seconds of no motion", el("input", { class: "field", type: "number", min: "10", max: "3600", value: S.idleSleepSec, onchange: (e) => { S.idleSleepSec = Math.max(10, +e.target.value || 60); save(); } })),
    ]),
    panel("General", [
      row("Units", null, segmented([["F", "°F"], ["C", "°C"]], S.units, (v) => { S.units = v; save(); render(); })),
      row("Camera gestures", "swipe to change scene (gesture input not wired yet)", toggle(S.gesture, (v) => { S.gesture = v; save(); render(); })),
    ]),
    panel("Note", [
      el("div", { class: "row" }, [el("div", { class: "label" }, [
        el("span", { class: "sub" }, ["Saved on this device / preview only until the on-mirror settings writer exists. Night clock, manual wake and gesture appear here but are not yet enforced on the panel."])])]),
    ]),
  );
}
render();
applyPreviewScene();
