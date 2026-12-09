import {el, Panel, ListRow} from "./components.js";

export function tideView(ctx) {
  const data=ctx.conditions?.tide;
  if(!data || ctx.conditionsStatus!=="live")return {text:"Tides unavailable",location:"No fresh tide data",phase:null};
  return {text:typeof data.text==="string"?data.text.slice(0,160):"Tides unavailable",
    location:typeof data.loc==="string"?data.loc.slice(0,100):"Station not specified",
    phase:Number.isFinite(data.phase)&&data.phase>=0&&data.phase<=1?data.phase:null};
}
// One tide cycle across the widget: phase 0 = the last low, 0.5 = high water, 1 = the next low
// (lumenos-conditions maps a rising tide to 0..0.5 and a falling tide to 0.5..1).
// The curve and the dot are both drawn from this, so the dot is always on the line.
export function tidePoint(phase) {
  return {x:8+184*phase,y:18+11*Math.cos(phase*Math.PI*2)};
}
export function tideCurve(steps=48) {
  return Array.from({length:steps+1},(_,i)=>{const p=tidePoint(i/steps);return `${i?"L":"M"}${p.x.toFixed(1)} ${p.y.toFixed(1)}`;}).join("");
}
function create() {
  let host,text,location,dot,open,keys;
  return {
    mount(element,ctx){
      host=element;text=el("div");location=el("small");
      const svg=document.createElementNS("http://www.w3.org/2000/svg","svg");svg.setAttribute("viewBox","0 0 200 36");svg.setAttribute("aria-hidden","true");
      const path=document.createElementNS(svg.namespaceURI,"path");
      for(const[k,v]of Object.entries({d:tideCurve(),fill:"none","stroke-linecap":"round",stroke:"currentColor","stroke-width":"1.5"}))path.setAttribute(k,v);
      dot=document.createElementNS(svg.namespaceURI,"circle");dot.setAttribute("r","3.5");dot.setAttribute("fill","currentColor");svg.append(path,dot);
      if(ctx.surface==="home-glance"){
        open=()=>ctx.emit("app.open",{id:"tides",surface:"full"});keys=(event)=>{if(event.key==="Enter"||event.key===" "){event.preventDefault();open();}};
        host.setAttribute("role","button");host.setAttribute("tabindex","0");host.setAttribute("aria-label","Open Tides");
        host.addEventListener("click",open);host.addEventListener("keydown",keys);host.replaceChildren(svg,text,location);
      }else host.replaceChildren(Panel("Tides",[svg,ListRow("Next extreme","",text),ListRow("Location","",location),
        ListRow("NOAA predictions","Curve position is illustrative, not a measured water level or navigation advice.")]));
      this.update(ctx);
    },
    update(ctx){
      const view=tideView(ctx);
      if(text.textContent!==view.text)text.textContent=view.text;
      if(location.textContent!==view.location)location.textContent=view.location;
      const attributes={visibility:view.phase===null?"hidden":"visible"};
      if(view.phase!==null){const point=tidePoint(view.phase);attributes.cx=point.x.toFixed(1);attributes.cy=point.y.toFixed(1);}
      for(const[name,value]of Object.entries(attributes))if(dot.getAttribute(name)!==value)dot.setAttribute(name,value);
    },
    unmount(){if(open){host.removeEventListener("click",open);host.removeEventListener("keydown",keys);host.removeAttribute("role");host.removeAttribute("tabindex");host.removeAttribute("aria-label");}},
  };
}
export default {id:"tides",title:"Tides",icon:"waves",surfaces:["home-glance","full"],create};
