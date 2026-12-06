/* Original local outline icons and DOM components using the shared widgets.css.
 * Never interprets remote weather/settings text as HTML. No remote icon/font CDN.
 */
export function el(tag, attributes = {}, children = []) {
  const node = document.createElement(tag);
  for (const [name, value] of Object.entries(attributes)) {
    if (name === "class") node.className = value;
    else if (name.startsWith("on") && typeof value === "function") node.addEventListener(name.slice(2), value);
    else if (value !== null && value !== false) node.setAttribute(name, value === true ? "" : String(value));
  }
  for (const child of [children].flat(Infinity)) if (child !== null && child !== undefined) node.append(child);
  return node;
}
export function Icon(name) {
  const paths = {
    "cloud-sun": ["M8 17H6a4 4 0 1 1 2-7 5 5 0 0 1 9 3h1a2 2 0 0 1 0 4H8", "M15 3v2m5 1-2 2M9 4l1 2"],
    waves: ["M3 7q3-3 6 0t6 0 6 0M3 12q3-3 6 0t6 0 6 0M3 17q3-3 6 0t6 0 6 0"],
    settings: ["M8 4h8l4 8-4 8H8l-4-8Z", "M12 9a3 3 0 1 0 0 6 3 3 0 0 0 0-6"],
    back: ["m14 5-7 7 7 7"],
  };
  if (!paths[name]) throw new TypeError("Unknown icon: " + name);
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  for (const [key, value] of Object.entries({viewBox:"0 0 24 24",fill:"none",stroke:"currentColor",
    "stroke-width":"1.6","stroke-linecap":"round","stroke-linejoin":"round","aria-hidden":"true",width:"24",height:"24"})) svg.setAttribute(key,value);
  for (const d of paths[name]) { const path=document.createElementNS(svg.namespaceURI,"path");path.setAttribute("d",d);svg.append(path); }
  return svg;
}
export const Panel = (title, children = []) => el("section", {class:"panel"}, [el("div", {class:"panel-title"}, title), children]);
export const Card = (title, children = []) => Panel(title, children);
export const ListRow = (label, detail, control = null) => el("div", {class:"row"}, [
  el("div", {class:"label"}, [el("span", {class:"name"},label), el("span",{class:"sub"},detail)]),
  control ? el("div",{class:"control"},control) : null,
]);
export const Button = (label, action, attributes = {}) => el("button", {type:"button",class:"platform-button",onclick:action,...attributes},label);
export function Toggle(label, checked, change) {
  return el("label",{class:"toggle"},[
    el("input",{type:"checkbox",role:"switch","aria-label":label,checked,onchange:(event)=>change(event.target.checked)}),
    el("span",{class:"track"}),el("span",{class:"knob"}),
  ]);
}
export function Segmented(label, options, value, change) {
  const group=el("div",{class:"segmented",role:"group","aria-label":label});
  for (const [id,title] of options) group.append(Button(title,()=>change(id),{"aria-pressed":id===value?"true":"false"}));
  return group;
}
export const Stat = (value, label) => el("div",{class:"platform-stat"},[
  el("strong",{class:"platform-stat-value"},value),el("small",{class:"sub"},label),
]);
