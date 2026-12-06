import {el, Panel, ListRow} from "./components.js";

export function tideView(ctx) {
  const data=ctx.conditions?.tide;
  if(!data || ctx.conditionsStatus!=="live")return {text:"Tides unavailable",location:"No fresh tide data",phase:null};
  return {text:typeof data.text==="string"?data.text.slice(0,160):"Tides unavailable",
    location:typeof data.loc==="string"?data.loc.slice(0,100):"Station not specified",
    phase:Number.isFinite(data.phase)&&data.phase>=0&&data.phase<=1?data.phase:null};
}
function create() {
  let host,text,location,dot,open,keys;
  return {
    mount(element,ctx){
      host=element;text=el("div");location=el("small");
      const svg=document.createElementNS("http://www.w3.org/2000/svg","svg");svg.setAttribute("viewBox","0 0 200 36");svg.setAttribute("aria-hidden","true");
      const path=document.createElementNS(svg.namespaceURI,"path");
      for(const[k,v]of Object.entries({d:"M0 27C31 27 41 6 74 6S121 30 152 30 179 16 200 12",fill:"none",stroke:"currentColor","stroke-width":"1.5"}))path.setAttribute(k,v);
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
      if(view.phase!==null){attributes.cx=(view.phase*200).toFixed(1);attributes.cy=(20-14*Math.sin(view.phase*Math.PI*2-.4)).toFixed(1);}
      for(const[name,value]of Object.entries(attributes))if(dot.getAttribute(name)!==value)dot.setAttribute(name,value);
    },
    unmount(){if(open){host.removeEventListener("click",open);host.removeEventListener("keydown",keys);host.removeAttribute("role");host.removeAttribute("tabindex");host.removeAttribute("aria-label");}},
  };
}
export default {id:"tides",title:"Tides",icon:"waves",surfaces:["home-glance","full"],create};
