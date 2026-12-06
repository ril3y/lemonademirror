/* LumenOS UI — portrait mirror display.
 *
 * Scene (day/sunset/night) and wake/sleep are driven by the sensors via two
 * small JSON files the UI polls (written by lumenos-ui-state.py and the
 * conditions fetcher). Everything degrades gracefully: no files -> time-of-day
 * scene, sample conditions, always awake. Arrow keys / horizontal drag give a
 * manual override for preview and for a person standing at the mirror.
 *
 *   ./state.json       {scene, awake, auto, light}   <- lumenos-ui-state.py
 *   ./conditions.json  {weather:{temp,desc,icon}, tide:{text,phase,loc}}  <- conditions fetcher
 */
"use strict";
const byId = (id) => document.getElementById(id);
const root = document.documentElement;
const screen = byId("screen");

const SCENES = ["day", "sunset", "night"];
const LOGO = {
  day: "../../design/design-kit/logos/LumenOS-daybreak.svg",
  sunset: "../../design/design-kit/logos/LumenOS-sunwash.svg",
  night: "../../design/design-kit/logos/LumenOS-quiet-white.svg",
};
// Fallback sample conditions (used until the fetcher writes real data).
const SAMPLE = {
  day:    { temp: "76°", desc: "Mostly sunny",  tide: "Rising · High 11:36 AM", phase: 0.18 },
  sunset: { temp: "71°", desc: "Clear",          tide: "Falling · Low 7:02 PM",  phase: 0.62 },
  night:  { temp: "68°", desc: "Clear",          tide: "Low · Rising 1:14 AM",   phase: 0.90 },
};

let current = "day";
let auto = true;            // follow the ambient-light sensor
let manualUntil = 0;        // epoch ms: suspend auto after a manual action
let conditions = null;      // last fetched real conditions

/* Quiet hours (downtime) — read from Settings (localStorage in preview). During
   the window the display stays dark and motion must not wake it. On the real
   mirror lumenos-dim enforces the backlight; here we darken the UI. */
function parseHM(s) { const [h, m] = (s || "0:0").split(":").map(Number); return h * 60 + (m || 0); }
function inWindow(now, start, end) { return start <= end ? (now >= start && now < end) : (now >= start || now < end); }
function readSettings() { try { return JSON.parse(localStorage.getItem("lumenos.settings") || "{}"); } catch { return {}; } }
function quietState() {
  const q = (readSettings().quietHours) || {};
  if (!q.enabled) return { active: false };
  const d = new Date(), now = d.getHours() * 60 + d.getMinutes();
  return { active: inWindow(now, parseHM(q.start || "22:00"), parseHM(q.end || "06:30")),
           nightClock: q.nightClock === true, until: q.end || "06:30" };
}

/* ---------- clock ---------- */
function greetingFor(h) {
  if (h < 5) return "Good night";
  if (h < 12) return "Good morning";
  if (h < 17) return "Good afternoon";
  if (h < 21) return "Good evening";
  return "Good night";
}
function tick() {
  const d = new Date();
  const h = d.getHours();
  const m = String(d.getMinutes()).padStart(2, "0");
  const t = `${(h % 12) || 12}:${m}`;
  byId("clock").textContent = t;
  byId("sleepClock").textContent = t;
  byId("greeting").textContent = greetingFor(h);
  byId("date").textContent = d.toLocaleDateString(undefined, { weekday: "long", month: "long", day: "numeric" });
}

/* ---------- ambient AI briefing (local LLM via lumenos-brief.py) ---------- */
async function pollBrief() {
  const b = await getJSON("brief.json");
  const el = byId("brief");
  if (b && b.ok && b.text) { el.textContent = b.text; el.classList.add("show"); }
  else { el.classList.remove("show"); }
}

/* ---------- scene ---------- */
function timeOfDayScene() {
  const h = new Date().getHours();
  if (h >= 7 && h < 17) return "day";
  if (h >= 17 && h < 20) return "sunset";
  return "night";
}

function tideDotAt(phase) {
  // Slide the dot along the static tide curve by phase (0..1).
  const x = Math.max(0, Math.min(1, phase)) * 200;
  // crude height sample of the demo curve so the dot tracks it
  const y = 20 - 14 * Math.sin(phase * Math.PI * 2 - 0.4);
  return [x.toFixed(1), y.toFixed(1)];
}

function applyScene(name) {
  if (!SCENES.includes(name)) return;
  current = name;
  root.setAttribute("data-scene", name);
  screen.setAttribute("data-scene", name);
  byId("logo").src = LOGO[name];

  const c = conditions || {};
  const wx = c.weather || {};
  const td = c.tide || {};
  const s = SAMPLE[name];

  byId("weather").innerHTML =
    `<span class="temp">${wx.temp || s.temp}</span><br>` +
    `<span id="wx-desc">${wx.desc || s.desc}</span>`;
  byId("tide").textContent = td.text || s.tide;
  if (td.loc) byId("tide-loc").textContent = td.loc;
  const [x, y] = tideDotAt(typeof td.phase === "number" ? td.phase : s.phase);
  const dot = byId("tideDot");
  dot.setAttribute("cx", x);
  dot.setAttribute("cy", y);
}

let wasAwake = true, greetTimer = null;
function setAwake(awake) {
  screen.classList.toggle("asleep", !awake);
  if (awake && !wasAwake) greetWordmark();   // show the wordmark briefly on wake
  wasAwake = awake;
}
function greetWordmark() {
  if ((readSettings().wordmark || "onwake") !== "onwake") return;
  root.classList.add("greet");
  clearTimeout(greetTimer);
  greetTimer = setTimeout(() => root.classList.remove("greet"), 3500);
}

/* ---------- manual override (preview / at-mirror) ---------- */
function cycle(dir) {
  const i = (SCENES.indexOf(current) + dir + SCENES.length) % SCENES.length;
  manualUntil = Date.now() + 60_000;   // hold manual choice for 60s, then resume auto
  applyScene(SCENES[i]);
  updateChip();
}
// hook for gestures.js (in-browser hand-swipe) and any external controller
window.lumenos = { cycle, scenes: SCENES, get current() { return current; } };
window.addEventListener("keydown", (e) => {
  if (e.key === "ArrowRight") cycle(1);
  else if (e.key === "ArrowLeft") cycle(-1);
});
let dragX = null;
screen.addEventListener("pointerdown", (e) => { dragX = e.clientX; });
window.addEventListener("pointerup", (e) => {
  if (dragX === null) return;
  const dx = e.clientX - dragX; dragX = null;
  if (Math.abs(dx) > 55) cycle(dx < 0 ? 1 : -1);
});

/* ---------- sensor + conditions polling ---------- */
async function getJSON(url) {
  try {
    const r = await fetch(url + "?_=" + Date.now(), { cache: "no-store" });
    if (!r.ok) return null;
    return await r.json();
  } catch { return null; }
}

async function pollState() {
  const st = await getJSON("state.json");
  let awake = st && typeof st.awake === "boolean" ? st.awake : true;
  if (st) {
    auto = st.auto !== false;
    if (auto && Date.now() > manualUntil && st.scene) applyScene(st.scene);
  } else if (Date.now() > manualUntil && auto) {
    applyScene(timeOfDayScene());   // no sensor -> follow the clock
  }
  const q = quietState();
  if (q.active) awake = false;                               // downtime beats presence
  document.body.classList.toggle("quiet-dark", q.active && !q.nightClock);
  const set = readSettings();
  root.setAttribute("data-layout", set.displayStyle || "mirror");  // mirror (sparse/transparent) vs immersive
  root.setAttribute("data-wordmark", set.wordmark || "onwake");
  setAwake(awake);
  updateChip(st, q);
}

async function pollConditions() {
  const c = await getJSON("conditions.json");
  if (c) { conditions = c; applyScene(current); }
}

function updateChip(st, q) {
  const chip = byId("chip");
  const light = st && st.light != null ? ` · light ${st.light}` : "";
  const mode = Date.now() < manualUntil ? "manual" : (auto ? "auto" : "manual");
  const quiet = q && q.active ? ` · quiet→${q.until}` : "";
  chip.textContent = `${current}${light} · ${mode}${screen.classList.contains("asleep") ? " · asleep" : ""}${quiet}`;
}

/* ---------- boot ---------- */
function boot() {
  if (new URLSearchParams(location.search).get("kiosk") === "1")
    document.body.classList.add("kiosk");
  tick(); setInterval(tick, 1000);
  applyScene(timeOfDayScene());
  root.setAttribute("data-wordmark", readSettings().wordmark || "onwake");
  greetWordmark();                       // one greeting on boot
  pollState(); setInterval(pollState, 2000);
  pollConditions(); setInterval(pollConditions, 60_000);
  pollBrief(); setInterval(pollBrief, 60_000);
}
boot();
