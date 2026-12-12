import test from "node:test";
import assert from "node:assert/strict";
import {AppRegistry,createContextStore,freshRecord,sensorSnapshot} from "../apps/framework.js";
import {weatherView,forecastView,weatherIcon} from "../apps/weather.js";
import {parseMarkdown,parseInline,liveCards,spanStyle} from "../apps/markdown.js";
import {tideView,tidePoint,tideCurve} from "../apps/tides.js";
import {SwipeDetector,GestureRouter,LocalHandAdapter} from "../apps/gestures.js";
import {createAppShell,quietHoursActive} from "../apps/shell.js";

const element=()=>({textContent:"",replaceChildren(){this.textContent="";}});
const handAt=(x,y=.6)=>{
  const hand=Array.from({length:21},()=>({x,y:.6}));hand[0].y=.9;hand[9].y=y;
  for(const tip of [8,12,16,20]){hand[tip].y=.2;hand[tip-2].y=.5;}
  return hand;
};

test("app instances are independent and hooks are cleaned after unmount",()=>{
  const store=createContextStore(),registry=new AppRegistry(store);let mounts=0,updates=0,signals=0,unmounts=0;
  registry.register({id:"test",title:"Test",surfaces:["home-glance","full"],create:()=>({
    mount(_el,ctx){mounts++;ctx.hooks.light.subscribe(()=>signals++);},update(){updates++;},unmount(){unmounts++;},
  })});
  const a=registry.mount("test","home-glance",element()),b=registry.mount("test","full",element());
  store.publish("light",{level:.3});assert.equal(signals,2);store.set({scene:"night"});assert.equal(updates,2);
  a.unmount();a.unmount();store.publish("light",{level:.8});assert.equal(signals,3);
  registry.unmountAll();store.set({scene:"day"});store.publish("light",{});
  assert.equal(mounts,2);assert.equal(unmounts,2);assert.equal(updates,2);b.unmount();
});

test("registry rejects duplicates, unsupported surfaces and unqualified PiP",()=>{
  const registry=new AppRegistry(createContextStore());
  const app={id:"video",surfaces:["pip"],create:()=>({mount(){},update(){},unmount(){}})};
  registry.register(app);assert.throws(()=>registry.register(app),/duplicate/);
  assert.throws(()=>registry.mount("video","pip",element()),/unavailable/);
  assert.throws(()=>registry.mount("video","full",element()),/Unsupported/);
  assert.throws(()=>registry.register({id:"bad",surfaces:["native"],create(){}}),/Invalid/);
});

test("contexts are snapshots, hooks reject unknown topics and broken listeners are isolated",()=>{
  const store=createContextStore({settings:{units:"F"}});const value=store.snapshot();
  assert.throws(()=>{value.settings.units="C";},TypeError);assert.equal(store.snapshot().settings.units,"F");
  assert.throws(()=>store.subscribe("camera",()=>{}),/Unknown/);
  let good=0;store.subscribe("presence",()=>{throw new Error("app failed");});store.subscribe("presence",()=>good++);
  const error=console.error;try{console.error=()=>{};store.publish("presence",{});}finally{console.error=error;}
  assert.equal(good,1);
});

test("failed app mount unsubscribes and clears its partial DOM",()=>{
  const store=createContextStore(),registry=new AppRegistry(store);let signals=0;
  registry.register({id:"broken",surfaces:["full"],create:()=>({
    mount(host,ctx){host.textContent="partial";ctx.hooks.light.subscribe(()=>signals++);throw Error("failed");},update(){},unmount(){},
  })});
  const host=element();assert.throws(()=>registry.mount("broken","full",host),/failed/);
  store.publish("light",{});assert.equal(signals,0);assert.equal(host.textContent,"");
});

test("stale/future/invalid sensor records cannot strand the display asleep",()=>{
  for(const record of [null,{ts:1,awake:false},{ts:50,awake:false},{ts:10,light:".4"}]){
    const result=sensorSnapshot(record,40_000);assert.equal(result.awake,true);assert.equal(result.light,null);
  }
  assert.equal(freshRecord({ts:40},40_000),true);
  const live=sensorSnapshot({ts:40,awake:false,light:.4,scene:"sunset",source:"sim"},40_000);
  assert.deepEqual(live,{awake:false,scene:"sunset",light:.4,presenceAge:null,status:"preview"});
});

test("Weather converts only known producer Fahrenheit data and never invents live conditions",()=>{
  const ctx={conditionsStatus:"live",settings:{units:"C"},conditions:{ts:10,temperatureUnit:"F",weather:{temp:"68°",desc:"<img onerror=alert(1)>"}}};
  assert.equal(weatherView(ctx).temperature,"20°C");assert.equal(weatherView(ctx).description,"<img onerror=alert(1)>");
  delete ctx.conditions.temperatureUnit;assert.equal(weatherView(ctx).temperature,"—");
  ctx.conditionsStatus="unavailable";assert.equal(weatherView(ctx).description,"Weather unavailable");
  assert.equal(tideView(ctx).phase,null);
});

test("Tide dot sits on the drawn curve: low at the ends, high in the middle",()=>{
  const low=tidePoint(0),high=tidePoint(.5),next=tidePoint(1);
  assert.ok(high.y<low.y&&low.y===next.y);assert.ok(low.x<high.x&&high.x<next.x);
  assert.ok(tidePoint(.25).y>high.y&&tidePoint(.25).y<low.y);
  for(const p of [0,.1,.25,.5,.528,.75,1]){const point=tidePoint(p);
    assert.ok(tideCurve(200).includes(`${point.x.toFixed(1)} ${point.y.toFixed(1)}`)||
      tideCurve(1000).includes(`${point.x.toFixed(1)} ${point.y.toFixed(1)}`),`phase ${p} on curve`);
    assert.ok(point.x>=4&&point.x<=196&&point.y>=4&&point.y<=32);}
});
test("Tides requires fresh feed and phase in bounds",()=>{
  const ctx={conditionsStatus:"live",conditions:{tide:{text:"Rising",loc:"Station",phase:.5}}};
  assert.equal(tideView(ctx).phase,.5);ctx.conditions.tide.phase=2;assert.equal(tideView(ctx).phase,null);
  ctx.conditionsStatus="unavailable";assert.equal(tideView(ctx).text,"Tides unavailable");
});

test("open-palm swipe emits once, mirrors direction once and requires lowering to rearm",()=>{
  const detector=new SwipeDetector();assert.equal(detector.update(handAt(.3),0),null);
  assert.equal(detector.update(handAt(.55),200),"left");assert.equal(detector.update(handAt(.8),300),null);
  detector.update(null,400);detector.update(null,650);
  detector.update(handAt(.7),700);assert.equal(detector.update(handAt(.4),900),"right");
});

test("slow, diagonal, malformed and closed-hand samples cannot become swipes",()=>{
  const detector=new SwipeDetector();detector.update(handAt(.3),0);
  assert.equal(detector.update(handAt(.6),700),null);assert.equal(detector.update(handAt(.8,.8),750),null);
  assert.equal(detector.update([{x:NaN,y:.5}],800),null);
  const closed=handAt(.3);for(const tip of [8,12,16,20])closed[tip].y=.7;
  assert.equal(detector.update(closed,850),null);
});

test("gesture ingress refuses old/replayed/unknown events and consumes disabled sequences",()=>{
  let enabled=true,blocked=false,swipes=0;
  const router=new GestureRouter({enabled:()=>enabled,blocked:()=>blocked,onSwipe:()=>swipes++,now:()=>1000});
  const stop=router.registerSource("bridge");const event={v:1,producer:"bridge",seq:1,type:"swipe",direction:"left",sentAt:1000};
  assert.equal(router.accept({...event,producer:"unknown"}),false);assert.equal(router.accept({...event,sentAt:-1}),false);
  assert.equal(router.accept(event),true);assert.equal(router.accept(event),false);
  enabled=false;assert.equal(router.accept({...event,seq:2}),false);
  enabled=true;assert.equal(router.accept({...event,seq:2}),false);
  blocked=true;assert.equal(router.accept({...event,seq:3}),false);assert.equal(swipes,1);
  stop();assert.equal(router.accept({...event,seq:4}),false);
});

test("local hand adapter is inert without explicit source/model opt-in and processes only new frames",()=>{
  let hits=0,x=.3;const router=new GestureRouter({enabled:()=>true,onSwipe:()=>hits++,now:()=>1000});
  const adapter=new LocalHandAdapter({router,session:"test",now:()=>1000});
  assert.equal(adapter.active,false);assert.throws(()=>adapter.start(),/unavailable/);
  const video={readyState:2,currentTime:0};const tracker={detectForVideo:()=>({landmarks:[handAt(x)]})};
  adapter.start({tracker,video,sourceKind:"approved-shared-source",explicitOptIn:true});
  adapter.frame(0);x=.6;assert.equal(adapter.frame(100),false);video.currentTime=1;assert.equal(adapter.frame(200),true);
  assert.equal(hits,1);adapter.stop();assert.equal(router.sources.size,0);assert.equal(adapter.frame(300),false);
});

test("model failure releases gesture registration without affecting other app inputs",()=>{
  const router=new GestureRouter();const adapter=new LocalHandAdapter({router,session:"failure"});
  adapter.start({tracker:{detectForVideo(){throw Error("model error");}},video:{readyState:2,currentTime:1},sourceKind:"approved-shared-source",explicitOptIn:true});
  assert.throws(()=>adapter.frame(1),/model error/);assert.equal(adapter.active,false);assert.equal(router.sources.size,0);
});

test("adapter restart binds a fresh generation so a prior session swipe cannot replay",()=>{
  const router=new GestureRouter({enabled:()=>true,now:()=>1000});const adapter=new LocalHandAdapter({router,session:"restart"});
  const inputs={tracker:{detectForVideo:()=>({landmarks:[]})},video:{readyState:2,currentTime:1},sourceKind:"approved-shared-source",explicitOptIn:true};
  adapter.start(inputs);const old=adapter.producer;adapter.stop();adapter.start(inputs);
  assert.notEqual(adapter.producer,old);
  assert.equal(router.accept({v:1,producer:old,seq:1,type:"swipe",direction:"left",sentAt:1000}),false);adapter.stop();
});

test("quiet-hours UI policy agrees with overnight and exclusive-end dim contract",()=>{
  const settings={quietHours:{enabled:true,start:"22:00",end:"06:30"}};
  for(const [clock,want]of [["21:59",false],["22:00",true],["00:00",true],["06:29",true],["06:30",false]])
    assert.equal(quietHoursActive(settings,new Date("2026-12-06T"+clock)),want);
  settings.quietHours.end="22:00";assert.equal(quietHoursActive(settings,new Date("2026-12-06T22:00")),false);
  settings.quietHours.start="25:00";assert.equal(quietHoursActive(settings),false);
});

test("shell hooks publish typed input; missing native bridges remain explicitly unavailable",()=>{
  const shell=createAppShell({now:()=>40_000});let presence,light,scenes=0;
  shell.store.subscribe("presence",value=>{presence=value;});shell.store.subscribe("light",value=>{light=value;});
  shell.updateState({ts:40,awake:true,scene:"day",light:.3});assert.equal(presence.awake,true);assert.equal(light.level,.3);
  shell.updateConditions({ts:40,ok:true,weather:{temp:"68°",desc:"Clear"}});assert.equal(shell.store.snapshot().conditionsStatus,"live");
  shell.updateConditions({ts:0,ok:false});assert.equal(shell.store.snapshot().conditionsStatus,"unavailable");
  assert.equal(shell.open("weather").ok,false);assert.equal(shell.open("weather","pip").ok,false);
  assert.equal(shell.store.snapshot().capabilities.settingsPersistence,false);assert.equal(shell.store.snapshot().capabilities.nativePip,false);
  shell.updateSettings(null);assert.deepEqual(shell.store.snapshot().settings,{});
  const release=shell.gestures.registerSource("native-bridge");assert.equal(shell.store.snapshot().capabilities.gesture,true);
  release();assert.equal(shell.store.snapshot().capabilities.gesture,false);shell.dispose();shell.dispose();
  assert.throws(()=>shell.gestures.registerSource("late"),/disposed/);assert.equal(scenes,0);
});

test("Every producer weather description has a symbol the bundled font draws",()=>{
  const fontHas=new Set([0x2600,0x2601,0x26c5,0x26c8,0x1f319,0x1f324,0x1f326,0x1f327,0x1f328,0x1f32b]);   // fonts/weather-emoji.ttf cmap
  const all=["Clear","Mostly clear","Partly cloudy","Overcast","Fog","Rime fog","Light drizzle","Drizzle","Heavy drizzle","Light rain","Rain",
    "Heavy rain","Freezing rain","Light snow","Snow","Heavy snow","Snow grains","Light showers","Showers","Heavy showers","Thunderstorm","Severe thunderstorm"];
  for(const d of all){const icon=weatherIcon(d);assert.ok(icon&&fontHas.has(icon.codePointAt(0))&&[...icon].length===1,d);}
  assert.deepEqual(["Clear","Partly cloudy","Rain","Snow","Thunderstorm","Fog","Overcast"].map(d=>weatherIcon(d)),["☀","⛅","🌧","🌨","⛈","🌫","☁"]);
  assert.equal(weatherIcon("Clear",true),"🌙");assert.equal(weatherIcon("Mostly clear",true),"🌙");assert.equal(weatherIcon("Rain",true),"🌧");
  assert.equal(weatherIcon("—"),"");assert.equal(weatherIcon(undefined),"");assert.equal(weatherIcon("<img>"),"");
});
test("Forecast shows five clean days from today in the chosen units",()=>{
  const day=(date,hiF,loF,extra={})=>({date,hiF,loF,desc:"Clear",rainPct:20,...extra});
  const ctx={conditionsStatus:"live",settings:{units:"F"},conditions:{ts:10,temperatureUnit:"F",weather:{forecast:[
    day("2026-12-07",70,50),day("2026-12-08",78.4,61),day("2026-12-09",77,60,{rainPct:null}),{date:"2026-12-10",hiF:"80",loF:60},
    day("bad",1,1),day("2026-12-11",80,62),day("2026-12-12",81,63),day("2026-12-13",82,64),day("2026-12-14",83,65)]}}};
  const today=new Date(2026,11,8,19,0),view=forecastView(ctx,today);
  assert.deepEqual(view.map(d=>d.day),["Today","Wed","Fri","Sat","Sun"]);
  assert.deepEqual(view[0],{day:"Today",high:"78°",low:"61°",icon:"\u2600",description:"Clear",rain:"20%"});
  assert.equal(view[1].rain,"");
  ctx.settings.units="C";assert.equal(forecastView(ctx,today)[0].high,"26°");
  ctx.conditionsStatus="unavailable";assert.deepEqual(forecastView(ctx,today),[]);
  ctx.conditionsStatus="live";delete ctx.conditions.weather.forecast;assert.deepEqual(forecastView(ctx,today),[]);
});

test("Markdown parses headings, lists, tables, code and inline styles without touching HTML",()=>{
  const text=parseInline("a **bold _both_** `x*y` ~~old~~ [link](http://example.invalid) 2 * 3 snake_case <b>&amp;</b> \\*lit\\*");
  assert.deepEqual(text.filter(s=>s.bold).map(s=>[s.text,!!s.italic]),[["bold ",false],["both",true]]);
  assert.deepEqual(text.find(s=>s.code),{text:"x*y",code:true});
  assert.equal(text.find(s=>s.strike).text,"old");
  const plain=text.filter(s=>!s.bold&&!s.code&&!s.strike).map(s=>s.text).join("");
  assert.equal(plain,"a    link 2 * 3 snake_case <b>&amp;</b> *lit*");
  const blocks=parseMarkdown(["# Title","","para one","still one","","- a","  - b","- [x] done","- [ ] todo","","1. first","2) second","",
    "| Name | Qty | Note |","|:-----|----:|:----:|","| nut | 12 | a \\| b |","| bolt | 3 |","","```","<script>x</script>","**raw**","```","","> quoted","> more","","---"].join("\n"));
  assert.deepEqual(blocks.map(b=>b.type),["heading","paragraph","list","list","table","code","quote","rule"]);
  assert.equal(blocks[0].level,1);assert.equal(blocks[1].inline[0].text,"para one still one");
  assert.deepEqual(blocks[2].items.map(i=>[i.depth,i.checked,i.inline[0].text]),[[0,null,"a"],[1,null,"b"],[0,true,"done"],[0,false,"todo"]]);
  assert.equal(blocks[2].ordered,false);assert.equal(blocks[3].ordered,true);assert.equal(blocks[3].items.length,2);
  const table=blocks[4];
  assert.deepEqual(table.align,["left","right","center"]);assert.deepEqual(table.head.map(c=>c[0].text),["Name","Qty","Note"]);
  assert.equal(table.rows[0][2][0].text,"a | b");assert.deepEqual(table.rows[1].map(c=>c.length),[1,1,0]);
  assert.equal(blocks[5].text,"<script>x</script>\n**raw**");assert.equal(blocks[6].inline[0].text,"quoted more");
  assert.equal(parseMarkdown("x\n\n".repeat(500)).length,200);
  assert.deepEqual(parseMarkdown("a | b\nplain"),[{type:"paragraph",inline:[{text:"a | b plain"}]}]);
});
test("Only fresh, unexpired, well-formed cards are shown",()=>{
  const now=1_000_000_000,card=(id,expires,extra={})=>({id,title:"T",markdown:"m",expires,...extra});
  const record={ok:true,ts:now/1000-5,cards:[card("keep",null),card("live",now/1000+10),card("gone",now/1000-1),card("bad",null,{markdown:5}),null]};
  assert.deepEqual(liveCards(record,now).map(c=>c.id),["keep","live"]);
  const image=(value)=>liveCards({ok:true,ts:now/1000,cards:[card("c",null,{image:value})]},now)[0].image;
  assert.equal(image("card-assets/team.png?v=1000"),"card-assets/team.png?v=1000");
  for(const bad of ["http://example.invalid/a.png","data:image/png;base64,AAAA","card-assets/../state.json?v=1","card-assets/a.svg?v=1","/etc/a.png?v=1",5,undefined])
    assert.equal(image(bad),null);
  assert.deepEqual(liveCards({...record,ts:now/1000-600},now),[]);
  assert.deepEqual(liveCards({...record,ok:false},now),[]);assert.deepEqual(liveCards(null,now),[]);
});

test("Pictures come only from the card's own folder, by number",()=>{
  const spans=parseInline("![](thumb:3) Story ![x](https://example.invalid/a.png) \\!\\[\\]\\(thumb:0\\)");
  assert.deepEqual(spans[0],{text:"",thumb:3});
  assert.equal(spans.filter(s=>s.thumb!==undefined).length,1);
  const now=1_000_000_000,thumbs=(id,list)=>liveCards({ok:true,ts:now/1000,cards:[{id,title:"",markdown:"m",expires:null,thumbs:list}]},now)[0].thumbs;
  assert.deepEqual(thumbs("news",["card-assets/news.thumbs/0.webp?v=1","card-assets/other.thumbs/1.png?v=1","https://example.invalid/a.png",
    "card-assets/news.thumbs/../../state.json?v=1","card-assets/news.thumbs/2.svg?v=1",5]),["card-assets/news.thumbs/0.webp?v=1",null,null,null,null,null]);
  assert.deepEqual(thumbs("news",undefined),[]);assert.equal(thumbs("news",Array(30).fill("card-assets/news.thumbs/0.png?v=1")).length,16);
});

test("Styled spans take one effect and two hex colours, nothing else",()=>{
  assert.deepEqual(spanStyle("pulse #F47B20 #0a9"),{fx:"pulse",colors:["#f47b20","#0a9"]});
  assert.deepEqual(spanStyle("glow pulse red #12 #123456 #abc #def url(x) color:red;"),{fx:"glow",colors:["#123456","#abc"]});
  assert.deepEqual(spanStyle("nonsense"),{});
  const spans=parseInline("home: [vs **Venice**]{pulse #f47b20 #00a79d} and [link](http://example.invalid) [plain]{}");
  assert.deepEqual(spans.map(s=>s.text),["home: ","vs ","Venice"," and ","link"," ","plain"]);
  assert.deepEqual(spans[2],{text:"Venice",fx:"pulse",colors:["#f47b20","#00a79d"],bold:true});
  assert.equal(spans[1].fx,"pulse");assert.equal(spans[4].fx,undefined);assert.equal(spans[6].fx,undefined);
});
