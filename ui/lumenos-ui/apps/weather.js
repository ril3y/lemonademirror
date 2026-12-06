import {el, Panel, Stat, ListRow, Button} from "./components.js";

export function weatherView(ctx) {
  const data = ctx.conditions?.weather;
  if (!data || ctx.conditionsStatus !== "live") return {temperature:"—", description:"Weather unavailable", source:"No fresh weather data"};
  // The existing conditions producer requests Fahrenheit. Prefer numeric fields
  // when its next schema supplies them; do not infer another producer's units.
  let value = Number.isFinite(data.tempF) ? data.tempF : null;
  if (value === null && typeof data.temp === "string" && /^-?\d+(?:\.\d+)?°$/.test(data.temp) && ctx.conditions.temperatureUnit === "F")
    value = Number(data.temp.slice(0,-1));
  const units = ctx.settings.units === "C" ? "C" : "F";
  return {temperature:value === null ? "—" : Math.round(units === "C" ? (value-32)*5/9 : value) + "°" + units,
    description:typeof data.desc === "string" ? data.desc.slice(0,120) : "Weather unavailable",
    source:"Open-Meteo · updated " + new Date(ctx.conditions.ts*1000).toLocaleTimeString([], {hour:"numeric",minute:"2-digit"})};
}

function create() {
  let host, temp, description, source, open, keys;
  return {
    mount(element, ctx) {
      host = element; temp = el("span",{class:"temp platform-stat-value"});description=el("span");source=el("small",{class:"sub"});
      if (ctx.surface === "home-glance") {
        open=()=>ctx.emit("app.open",{id:"weather",surface:"full"});
        keys=(event)=>{if(event.key==="Enter"||event.key===" "){event.preventDefault();open();}};
        host.setAttribute("role","button");host.setAttribute("tabindex","0");host.setAttribute("aria-label","Open Weather");
        host.addEventListener("click",open);host.addEventListener("keydown",keys);
        host.replaceChildren(temp,el("br"),description);
      } else host.replaceChildren(Panel("Weather",[Stat("", "Current temperature"),ListRow("Conditions","",description),ListRow("Source","",source),Button("Settings",()=>ctx.emit("app.open",{id:"settings",surface:"full"}))]));
      if(ctx.surface!=="home-glance")host.querySelector(".platform-stat-value").replaceWith(temp);
      this.update(ctx);
    },
    update(ctx) { const view=weatherView(ctx);for(const [node,value]of [[temp,view.temperature],[description,view.description],[source,view.source]])if(node.textContent!==value)node.textContent=value; },
    unmount() { if(open){host.removeEventListener("click",open);host.removeEventListener("keydown",keys);host.removeAttribute("role");host.removeAttribute("tabindex");host.removeAttribute("aria-label");} },
  };
}
export default {id:"weather",title:"Weather",icon:"cloud-sun",surfaces:["home-glance","full"],create};
