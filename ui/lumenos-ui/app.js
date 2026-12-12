/* LumenOS UI — portrait mirror display.
 *
 * Scene (day/sunset/night) and wake/sleep are driven by the sensors via two
 * small JSON files the UI polls (written by lumenos-ui-state.py and the
 * conditions fetcher). Everything degrades gracefully: no files -> time-of-day
 * scene, unavailable conditions, always awake. Arrow keys / horizontal drag give a
 * manual override for preview and for a person standing at the mirror.
 *
 *   ./state.json       {scene, awake, auto, light}   <- lumenos-ui-state.py
 *   ./conditions.json  {weather:{temp,desc,icon}, tide:{text,phase,loc}}  <- conditions fetcher
 *   ./cards.json       {cards:[{id,title,markdown,expires}]}  <- lumenos-push.py (other services push text)
 */
"use strict";
import {createAppShell} from "./apps/shell.js";
import {Icon, el} from "./apps/components.js";
import {renderMarkdown, liveCards} from "./apps/markdown.js";
import {forecastView} from "./apps/weather.js";
const byId = (id) => document.getElementById(id);
const root = document.documentElement;
const screen = byId("screen");

const SCENES = ["day", "sunset", "night"];
const LOGO = {
  day: "../../design/design-kit/logos/LumenOS-daybreak.svg",
  sunset: "../../design/design-kit/logos/LumenOS-sunwash.svg",
  night: "../../design/design-kit/logos/LumenOS-quiet-white.svg",
};
let current = "day";
let auto = true;            // follow the ambient-light sensor
let manualUntil = 0;        // epoch ms: suspend auto after a manual action
const apps = createAppShell({fullHost:byId("fullApp"),onScene:cycle,
  onSettings:()=>{ location.href="settings.html"; }});
apps.mountHome({weather:byId("weather"),tides:byId("tideWidget")});

/* Quiet hours (downtime) — read from Settings (localStorage in preview). During
   the window the display stays dark and motion must not wake it. On the real
   mirror lumenos-dim enforces the backlight; here we darken the UI. */
function readSettings() { try { const value=JSON.parse(localStorage.getItem("lumenos.settings") || "{}");return value&&typeof value==="object"&&!Array.isArray(value)?value:{}; } catch { return {}; } }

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
  for(const [id,text] of [["clock",t],["sleepClock",t],["greeting",greetingFor(h)],
    ["date",d.toLocaleDateString(undefined,{weekday:"long",month:"long",day:"numeric"})]]){
    const node=byId(id);if(node.textContent!==text)node.textContent=text;
  }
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

function applyScene(name) {
  if (!SCENES.includes(name)) return;
  current = name;
  if(root.getAttribute("data-scene")!==name)root.setAttribute("data-scene", name);
  if(screen.getAttribute("data-scene")!==name)screen.setAttribute("data-scene", name);
  if(byId("logo").getAttribute("src")!==LOGO[name])byId("logo").src = LOGO[name];
  if(apps.store.snapshot().scene!==name)apps.store.set({scene:name});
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
  const state=apps.store.snapshot();
  if(!state.awake||state.quiet)return false;
  if(apps.navigateApp(dir))return true;
  if(turnPage(dir))return true;                // pages first; scenes only when there is nothing to turn
  const i = (SCENES.indexOf(current) + dir + SCENES.length) % SCENES.length;
  manualUntil = Date.now() + 60_000;   // hold manual choice for 60s, then resume auto
  applyScene(SCENES[i]);
  updateChip();
}
// hook for gestures.js (in-browser hand-swipe) and any external controller
window.lumenos = { cycle, apps, scenes: SCENES, get current() { return current; } };
window.addEventListener("keydown", (e) => {
  if(e.target.closest?.("input,textarea,select,button,[contenteditable=true]"))return;
  if (e.key === "ArrowRight") cycle(1);
  else if (e.key === "ArrowLeft") cycle(-1);
});
let dragX = null;
screen.addEventListener("pointerdown", (e) => { dragX = e.target.closest?.("input,textarea,select,button,[contenteditable=true]")?null:e.clientX; });
window.addEventListener("pointerup", (e) => {
  if (dragX === null) return;
  const dx = e.clientX - dragX; dragX = null;
  if (Math.abs(dx) > 55) cycle(dx < 0 ? 1 : -1);
});

/* ---------- sensor + conditions polling ---------- */
async function getJSON(url) {
  try {
    const r = await fetch(url + "?_=" + Date.now(), { cache: "no-store", signal:AbortSignal.timeout(4000) });
    if (!r.ok) return null;
    return await r.json();
  } catch { return null; }
}

async function pollState() {
  const st = await getJSON("state.json");
  const set = readSettings();
  apps.updateSettings(set);apps.updateState(st);
  const state=apps.store.snapshot();
  auto = !SCENES.includes(set.sceneMode) && (state.sensors.status==="unavailable" || st.auto!==false);
  if(SCENES.includes(set.sceneMode))applyScene(set.sceneMode);
  else if(auto && Date.now()>manualUntil)applyScene(state.sensors.status==="unavailable"?timeOfDayScene():state.scene);
  else if(state.scene!==current)apps.store.set({scene:current});
  const q={active:state.quiet,nightClock:set.quietHours?.nightClock===true,until:set.quietHours?.end};
  document.body.classList.toggle("quiet-dark", q.active && !q.nightClock);
  root.setAttribute("data-layout", set.displayStyle || "mirror");  // mirror (sparse/transparent) vs immersive
  root.setAttribute("data-wordmark", set.wordmark || "onwake");
  setAwake(state.awake);
  updateChip(st, q);
}

async function pollConditions() {
  const c = await getJSON("conditions.json");
  apps.updateConditions(c);
  refreshPages();
}

function updateChip(st, q) {
  const chip = byId("chip");
  const light = st && st.light != null ? ` · light ${st.light}` : "";
  const mode = Date.now() < manualUntil ? "manual" : (auto ? "auto" : "manual");
  const quiet = q && q.active ? ` · quiet→${q.until}` : "";
  chip.textContent = `${current}${light} · ${mode}${screen.classList.contains("asleep") ? " · asleep" : ""}${quiet}`;
}

/* ---------- pages: pushed cards (lumenos-push.py) plus a built-in weather page ----------
   One page shows at a time in the middle of the glass, starting with the first pushed card.
   Pages turn by themselves every PAGE_SECONDS. A left/right swipe, arrow key or drag turns
   the page at once (see cycle) and holds it for PAGE_HOLD_SECONDS before the timer resumes. */
const PAGE_SECONDS = 20, PAGE_HOLD_SECONDS = 60;
let cards = [], pages = [], pageId = null, pageKey = "", pageHeldUntil = 0;
function weatherPage() {
  const days = forecastView(apps.store.snapshot());
  if (!days.length) return null;
  return {id: "builtin:weather", title: "Weather", image: null, markdown: ["| Day | High | Low | Conditions | Rain |", "|:--|--:|--:|:--|--:|",
    ...days.map((d) => `| ${d.day} | ${d.high} | ${d.low} | ${[d.icon, d.description.replace(/[|\\[\]*_`~]/g, " ")].filter(Boolean).join(" ")} | ${d.rain} |`)].join("\n")};
}
function pageIndex() { return Math.max(0, pages.findIndex((page) => page.id === pageId)); }
function showPage() {
  const host = byId("cards");
  if (!pages.length) { host.hidden = true; host.replaceChildren(); return; }
  const index = pageIndex(), page = pages[index];
  host.replaceChildren(...[
    page.title || page.image ? el("div", {class:"card-title"}, [page.image ? el("img", {src:page.image, alt:""}) : null, page.title]) : null,
    el("div", {class:"card-body"}, renderMarkdown(page.markdown, page.thumbs)),
    pages.length > 1 ? el("div", {class:"card-count"}, pages.map((_, i) => el("span", {class: i === index ? "on" : null}))) : null,
  ].filter(Boolean));
  host.hidden = false;
}
function refreshPages() {
  const next = [...cards, weatherPage()].filter(Boolean), key = JSON.stringify(next);
  if (key === pageKey) return;
  pageKey = key; pages = next; showPage();
}
async function pollCards() { cards = liveCards(await getJSON("cards.json")); refreshPages(); }
function turnPage(dir, manual = true) {
  if (pages.length < 2) return false;
  if (manual) pageHeldUntil = Date.now() + PAGE_HOLD_SECONDS * 1000;
  pageId = pages[(pageIndex() + (dir < 0 ? -1 : 1) + pages.length) % pages.length].id;
  showPage();
  return true;
}

/* ---------- boot ---------- */
function boot() {
  if (new URLSearchParams(location.search).get("kiosk") === "1")
    document.body.classList.add("kiosk");
  // Development-only on-glass debug overlay (see debug.js). The packaged image
  // server redirects any query but kiosk=1&input=native, so it cannot load there.
  if (new URLSearchParams(location.search).get("debug") === "1")
    import("./debug.js").catch((error) => console.warn("[debug] overlay unavailable", error));
  tick(); setInterval(tick, 1000);
  applyScene(timeOfDayScene());
  root.setAttribute("data-wordmark", readSettings().wordmark || "onwake");
  greetWordmark();                       // one greeting on boot
  byId("appsButton").append(Icon("settings"));
  byId("appsButton").addEventListener("click",()=>apps.open("settings"));
  window.addEventListener("pagehide",()=>apps.dispose(),{once:true});
  pollState(); setInterval(pollState, 2000);
  pollConditions(); setInterval(pollConditions, 60_000);
  pollBrief(); setInterval(pollBrief, 60_000);
  pollCards(); setInterval(pollCards, 5000);
  setInterval(() => { if (Date.now() >= pageHeldUntil && apps.store.snapshot().awake) turnPage(1, false); }, PAGE_SECONDS * 1000);
}
boot();
