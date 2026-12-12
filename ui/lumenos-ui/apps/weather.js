import {el, Panel, Stat, ListRow, Button} from "./components.js";

// One symbol per producer description (lumenos-conditions.py WMO table). The glyphs come from
// fonts/weather-emoji.ttf, a weather-only cut of Noto Color Emoji, so they show in colour without
// an emoji font on the mirror. No U+FE0F: the font draws these code points in colour already.
const ICONS = [
  [/thunder/i, "\u26C8"], [/snow/i, "\u{1F328}"], [/heavy (rain|showers)|^rain$|freezing/i, "\u{1F327}"],
  [/drizzle|light rain|showers/i, "\u{1F326}"], [/fog/i, "\u{1F32B}"], [/overcast/i, "\u2601"],
  [/partly/i, "\u26C5"], [/mostly clear/i, "\u{1F324}"], [/^clear$/i, "\u2600"],
];
const NIGHT = "\u{1F319}";
export function weatherIcon(description, night = false) {
  const icon = ICONS.find(([test]) => test.test(String(description ?? "")))?.[1] ?? "";
  return night && (icon === "\u2600" || icon === "\u{1F324}") ? NIGHT : icon;
}
const isNight = (now) => now.getHours() < 6 || now.getHours() >= 19;

export function weatherView(ctx, now = new Date()) {
  const data = ctx.conditions?.weather;
  if (!data || ctx.conditionsStatus !== "live") return {temperature:"—", icon:"", description:"Weather unavailable", source:"No fresh weather data"};
  // The existing conditions producer requests Fahrenheit. Prefer numeric fields
  // when its next schema supplies them; do not infer another producer's units.
  let value = Number.isFinite(data.tempF) ? data.tempF : null;
  if (value === null && typeof data.temp === "string" && /^-?\d+(?:\.\d+)?°$/.test(data.temp) && ctx.conditions.temperatureUnit === "F")
    value = Number(data.temp.slice(0,-1));
  const units = ctx.settings.units === "C" ? "C" : "F";
  return {temperature:value === null ? "—" : Math.round(units === "C" ? (value-32)*5/9 : value) + "°" + units,
    icon:typeof data.desc === "string" ? weatherIcon(data.desc, isNight(now)) : "",
    description:typeof data.desc === "string" ? data.desc.slice(0,120) : "Weather unavailable",
    source:"Open-Meteo · updated " + new Date(ctx.conditions.ts*1000).toLocaleTimeString([], {hour:"numeric",minute:"2-digit"})};
}

// Up to five days from the producer's weather.forecast ([{date:"YYYY-MM-DD",hiF,loF,desc,rainPct}]).
// Days already past are dropped; anything malformed is skipped, never guessed.
export function forecastView(ctx, today = new Date()) {
  const list = ctx.conditions?.weather?.forecast;
  if (!Array.isArray(list) || ctx.conditionsStatus !== "live" || ctx.conditions.temperatureUnit !== "F") return [];
  const units = ctx.settings.units === "C" ? "C" : "F";
  const show = (value) => Math.round(units === "C" ? (value-32)*5/9 : value) + "°";
  const stamp = (d) => d.getFullYear()*10000 + (d.getMonth()+1)*100 + d.getDate();
  const out = [];
  for (const day of list) {
    const match = typeof day?.date === "string" && /^(\d{4})-(\d{2})-(\d{2})$/.exec(day.date);
    if (!match || !Number.isFinite(day.hiF) || !Number.isFinite(day.loF)) continue;
    const date = new Date(+match[1], +match[2]-1, +match[3]);
    if (stamp(date) < stamp(today)) continue;
    out.push({day: stamp(date) === stamp(today) ? "Today" : date.toLocaleDateString("en-US", {weekday:"short"}),
      high: show(day.hiF), low: show(day.loF),
      icon: typeof day.desc === "string" ? weatherIcon(day.desc) : "",
      description: typeof day.desc === "string" ? day.desc.slice(0,40) : "",
      rain: Number.isFinite(day.rainPct) && day.rainPct >= 0 && day.rainPct <= 100 ? Math.round(day.rainPct) + "%" : ""});
    if (out.length === 5) break;
  }
  return out;
}

function create() {
  let host, temp, icon, description, source, forecast, shown, open, keys;
  return {
    mount(element, ctx) {
      host = element; temp = el("span",{class:"temp platform-stat-value"});icon=el("span",{class:"wx-icon","aria-hidden":"true"});description=el("span");source=el("small",{class:"sub"});
      forecast=el("div",{class:"forecast","aria-label":"Five day forecast"});shown="";
      if (ctx.surface === "home-glance") {
        open=()=>ctx.emit("app.open",{id:"weather",surface:"full"});
        keys=(event)=>{if(event.key==="Enter"||event.key===" "){event.preventDefault();open();}};
        host.setAttribute("role","button");host.setAttribute("tabindex","0");host.setAttribute("aria-label","Open Weather");
        host.addEventListener("click",open);host.addEventListener("keydown",keys);
        host.replaceChildren(temp,el("br"),icon,description,forecast);
      } else host.replaceChildren(Panel("Weather",[Stat("", "Current temperature"),ListRow("Conditions","",el("span",{},[icon,description])),forecast,ListRow("Source","",source),Button("Settings",()=>ctx.emit("app.open",{id:"settings",surface:"full"}))]));
      if(ctx.surface!=="home-glance")host.querySelector(".platform-stat-value").replaceWith(temp);
      this.update(ctx);
    },
    update(ctx) {
      const view=weatherView(ctx);for(const [node,value]of [[temp,view.temperature],[icon,view.icon],[description,view.description],[source,view.source]])if(node.textContent!==value)node.textContent=value;
      const days=forecastView(ctx),key=JSON.stringify(days);
      if(key===shown)return;
      shown=key;
      forecast.replaceChildren(...days.map(day=>ctx.surface==="home-glance"
        ? el("div",{class:"forecast-day"},[el("span",{class:"day"},day.day),el("span",{class:"wx-icon","aria-hidden":"true"},day.icon),el("span",{class:"high"},day.high),el("span",{class:"low"},day.low)])
        : ListRow(day.day,[[day.icon,day.description].filter(Boolean).join(" "),day.rain&&day.rain+" rain"].filter(Boolean).join(" · "),el("span",{},day.high+" / "+day.low))));
    },
    unmount() { if(open){host.removeEventListener("click",open);host.removeEventListener("keydown",keys);host.removeAttribute("role");host.removeAttribute("tabindex");host.removeAttribute("aria-label");} },
  };
}
export default {id:"weather",title:"Weather",icon:"cloud-sun",surfaces:["home-glance","full"],create};
